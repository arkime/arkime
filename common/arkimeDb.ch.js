/******************************************************************************/
/* arkimeDb.ch.js -- ClickHouse sessions db, common/arkimeDb.js loads it the first time a ClickHouse url is used
 *
 * SPDX-License-Identifier: Apache-2.0
 */

'use strict';

const fs = require('fs');
const cryptoLib = require('crypto');
const { AsyncLocalStorage } = require('async_hooks');
const http = require('http');
const https = require('https');
const { isIP } = require('net');
const NodeURL = require('url').URL;
const async = require('async');
const ArkimeUtil = require('./arkimeUtil');
const ArkimeConfig = require('./arkimeConfig');
const EsQuery = require('./esQuery');
const QueryLog = require('./queryLog');

// Materialized typed columns (vs. JSON path subcolumns of `fields`).
// Map field name -> { col: <SQL identifier>, type: 'String'|'DateTime64' }.
const MATERIALIZED = {
  _id: { col: '`_id`', type: 'String' },
  id: { col: '`_id`', type: 'String' },
  node: { col: 'node', type: 'String' },
  lastPacket: { col: 'lastPacket', type: 'DateTime64' },
  firstPacket: { col: 'firstPacket', type: 'DateTime64' },
  timestamp: { col: 'timestamp', type: 'DateTime64' },
  '@timestamp': { col: 'timestamp', type: 'DateTime64' },
  'source.ip': { col: '`source.ip`', type: 'String' },
  'destination.ip': { col: '`destination.ip`', type: 'String' }
};

// Most per-bucket sub-agg queries in flight at once for one agg
const BUCKET_QUERY_CONCURRENCY = 8;

// Most msearch searches in flight at once, and most values one batched scan matches
const MSEARCH_CONCURRENCY = 8;
const MAX_BATCH_VALUES = 1000;

// Most buckets one search may create, ES's search.max_buckets default
const MAX_BUCKETS = 65536;
const MAX_SCROLLS = 500;
const SCROLL_ID_PREFIX = 'arkime:ch:';

// Every query's query_id is QUERY_ID_PREFIX, the url encoded cancelId (<userId>::<cancelId>) of the search it is
// part of or nothing, :: and a uuid, so a cancel kills all of a search's queries and the Queries tab knows the user
const QUERY_ID_PREFIX = 'arkime::';
const queryTag = new AsyncLocalStorage();
// OPTIMIZE ... FINAL rewrites a whole partition, only a couple run at once
const MAX_OPTIMIZES = 2;
// How often a search looks at the schema again while no sessions have been seen
const SCHEMA_RETRY_MS = 10000;

// A longer body can't become a string
const MAX_RESPONSE_BYTES = require('buffer').constants.MAX_STRING_LENGTH;
// ClickHouse's default max_query_size, a larger statement is sent with its own size as the limit
const DEFAULT_MAX_QUERY_SIZE = 262144;

const ARRAY_FIELDS = new Set(['protocol', 'tags', 'fileId', 'packetPos', 'packetLen', 'huntId', 'huntName']);
const DATE_FIELDS = new Set(['timestamp', '@timestamp', 'firstPacket', 'lastPacket', 'cert.notBefore', 'cert.notAfter', 'clientCert.notBefore', 'clientCert.notAfter']);
// Termfields capture writes as one true or false. Their columns read as the
// strings 'true' and 'false', and their buckets are keyed like ES's.
const BOOLEAN_FIELDS = new Set(['tcpSynValidated', 'tcpSynAckValidated']);
const NUMERIC_HINTS = new Set([
  'length', 'ipProtocol', 'source.port', 'source.bytes', 'source.packets', 'srcDataBytes',
  'destination.port', 'destination.bytes', 'destination.packets', 'dstDataBytes', 'totDataBytes',
  'network.bytes', 'network.packets', 'segmentCnt', 'protocolCnt', 'tagsCnt', 'partial',
  'client.bytes', 'server.bytes'
]);
const DEFAULT_FIELDS = [
  'id', 'node', 'firstPacket', 'lastPacket', 'ipProtocol', 'source.ip', 'source.port', 'source.bytes',
  'source.packets', 'destination.ip', 'destination.port', 'destination.bytes', 'destination.packets',
  'network.bytes', 'network.packets', 'totDataBytes', 'protocol', 'tags', 'fileId', 'packetPos',
  'packetLen', 'rootId'
];

// Object-array parents in JSON column: `fields.<parent>` is Array(JSON), where
// each element is an object containing the sub-field. Sub-paths like
// `cert.notAfter` cannot be addressed directly via `fields.cert.notAfter` and
// are read as `fields.<parent>[].<sub>` subcolumns.
// Seeds each instance's set, refreshSchema adds the rest per cluster.
const NESTED_OBJECT_ARRAY_PARENTS = ['cert', 'clientCert', 'dns', 'detection'];

// Array-of-objects children inside a nested parent, e.g. each element of
// fields.dns[] carries an answers[] array of objects (dnsOutputAnswers)
const NESTED_OBJECT_SUB_ARRAYS = new Set(['dns.answers']);

const SCHEMA_SAMPLE_ROWS = 500000;
// A grouped query with more than this in memory goes to disk
const GROUPED_MEMORY_BYTES = 2000000000;
const PAIR_FIELD = ':destination.ip:port'; // no field is named this

// Build `seg1.seg2...` quoting segments that aren't bare identifiers.
function identPath (path) {
  return String(path).split('.').map(p => /^[A-Za-z_][A-Za-z0-9_]*$/.test(p) ? p : quoteIdent(p)).join('.');
}

function jsonPath (field) {
  return 'fields.' + identPath(field);
}

// Sub-path inside a nested object element (no `fields.` prefix).
function subPath (sub) {
  return identPath(sub);
}

// An ES keep alive like 5m or 300s, how long an unread scroll stays open
function scrollMs (keepAlive) {
  const m = /^(\d+)(ms|s|m|h)?$/.exec(String(keepAlive ?? ''));
  if (!m) { return 5 * 60 * 1000; }
  return Number(m[1]) * { ms: 1, s: 1000, m: 60000, h: 3600000 }[m[2] ?? 'ms'];
}

function chError (feature) {
  return new Error(`CH backend: ${feature} not yet implemented`);
}

/**
 * A terms order as ORDER BY terms: one { key: dir } or a list of them, each
 * breaking the ties of the one before (a metric, then its ties by count).
 * @param {object|object[]} order - the terms aggregation's order
 * @param {(orderKey: string) => string} exprFor - the column a key orders by
 * @param {string[]} [fallback] - [key, dir] with no order: a terms agg's
 *   _count DESC, a histogram's _key ASC
 * @returns {string} e.g. "`m` ASC, doc_count DESC"
 * @ignore
 */
function termsOrderBy (order, exprFor, fallback = ['_count', 'DESC']) {
  const list = (Array.isArray(order) ? order : (order ? [order] : []))
    .map(o => { const key = Object.keys(o || {})[0]; return key && [key, String(o[key]).toUpperCase() === 'ASC' ? 'ASC' : 'DESC']; })
    .filter(Boolean);
  if (!list.length) { list.push(fallback); }
  return list.map(([key, dir]) => `${exprFor(key)} ${dir}`).join(', ');
}

// the sub-aggregation an order key names: ES orders by one value of a
// multi-value metric (a percentile) as name[95.0]
function metricOrderName (orderKey) {
  return String(orderKey).replace(/\[[^\]]*\]$/, '');
}

// The viewer asks for several percentiles of one field in one aggregation (a
// box plot's quartiles beside its ranking percentile), which metricExpression
// answers one at a time: split such an aggregation into one per percent (and
// an order by one of them, name[95.0], onto its part) before translating, and
// join the answers back into ES's values map after. Returns the query to run
// and the function that fixes up its response (the same query and an identity
// when nothing needs splitting).
function splitPercentiles (query) {
  const parts = new Map(); // part name -> [aggregation name, percent key]
  const percentKey = (p) => Number(p).toFixed(1);

  // returns the split aggregations and, for the level above, which of its
  // percentile aggregations were split into which parts
  const splitWithOrders = (levelAggs) => {
    const out = {};
    const split = new Map();
    if (!levelAggs || typeof levelAggs !== 'object') { return { aggs: levelAggs, split }; }
    for (const [aggName, agg] of Object.entries(levelAggs)) {
      const percents = agg?.percentiles?.percents;
      if (Array.isArray(percents) && percents.length > 1) {
        const byPercent = {};
        [...new Set(percents.map(Number))].forEach((p, i) => {
          const part = `${aggName}__pct${i}`;
          parts.set(part, [aggName, percentKey(p)]);
          byPercent[percentKey(p)] = part;
          out[part] = { percentiles: { ...agg.percentiles, percents: [p] } };
        });
        split.set(aggName, byPercent);
        continue;
      }
      const subKey = agg?.aggregations ? 'aggregations' : (agg?.aggs ? 'aggs' : undefined);
      if (!subKey) { out[aggName] = agg; continue; }
      const { aggs: sub, split: subSplit } = splitWithOrders(agg[subKey]);
      const copy = { ...agg, [subKey]: sub };
      const bucketType = ['terms', 'histogram', 'date_histogram'].find(t => agg[t]?.order);
      if (bucketType && subSplit.size) {
        const fix = (entry) => Object.fromEntries(Object.entries(entry).map(([key, dir]) => {
          const m = /^(.+)\[([^\]]*)\]$/.exec(key);
          const part = m && subSplit.get(m[1])?.[percentKey(m[2])];
          return [part ?? key, dir];
        }));
        const order = agg[bucketType].order;
        copy[bucketType] = { ...agg[bucketType], order: Array.isArray(order) ? order.map(fix) : fix(order) };
      }
      out[aggName] = copy;
    }
    return { aggs: out, split };
  };

  const aggsKey = query?.aggregations ? 'aggregations' : (query?.aggs ? 'aggs' : undefined);
  if (!aggsKey) { return { query, join: (response) => response }; }
  const { aggs } = splitWithOrders(query[aggsKey]);
  if (!parts.size) { return { query, join: (response) => response }; }

  // put each part's value back under its aggregation's values map, in every
  // bucket of every level
  const joinIn = (node) => {
    if (Array.isArray(node)) { node.forEach(joinIn); return; }
    if (!node || typeof node !== 'object') { return; }
    for (const key of Object.keys(node)) {
      const part = parts.get(key);
      if (part) {
        const [aggName, pkey] = part;
        const target = (node[aggName] ??= { values: {} });
        const v = node[key]?.value;
        target.values[pkey] = typeof v === 'number' && Number.isFinite(v) ? v : null;
        delete node[key];
      } else {
        joinIn(node[key]);
      }
    }
  };
  return {
    query: { ...query, [aggsKey]: aggs },
    join: (response) => { joinIn(response?.aggregations); return response; }
  };
}

// A search's time range moves on every reload, so ClickHouse's query condition cache (the parts of the table
// with no match for a filter) never helps when it's in the filter. where carries it between these marks, which
// no user text can hold, and splitTime puts it in a step of its own: PREWHERE the filter WHERE the time.
const TIME_MARK = `/*${cryptoLib.randomUUID()}*/`;
function splitTime (sql) {
  const parts = sql.split(TIME_MARK);
  if (parts.length === 1) { return sql; }
  // a query with the filter in it more than once keeps each time range where it is
  if (parts.length !== 3) { return parts.map((part, i) => i % 2 ? ` AND ${part}` : part).join(''); }
  const time = parts[1];
  sql = parts[0] + parts[2];
  const masked = sql.replace(/'(?:\\.|[^'\\])*'|`(?:\\.|``|[^`\\])*`/g, m => '_'.repeat(m.length));
  const from = masked.search(/ FROM _+\._+ WHERE /);
  const start = masked.indexOf(' WHERE ', from);
  let depth = 0; let end = start + 7;
  for (; end < sql.length; end++) {
    if (masked[end] === '(') { depth++; } else if (masked[end] === ')') { if (--depth < 0) { break; } }
    if (!depth && /^ (GROUP BY|ORDER BY|LIMIT|SETTINGS) /.test(masked.slice(end, end + 10))) { break; }
  }
  const filter = sql.slice(start + 7, end);
  if (/^[(1) ]*$/.test(filter)) { return `${sql.slice(0, start)} WHERE ${time}${sql.slice(end)}`; }
  return `${sql.slice(0, start)} PREWHERE ${filter} WHERE ${time}${sql.slice(end)}`;
}

function quoteIdent (ident) {
  return '`' + String(ident).replace(/\\/g, '\\\\').replace(/`/g, '``') + '`';
}

// The wordSplit tokens next to each other, in order, case-insensitive
function phraseRegex (tokens) {
  return `(?i)(^|[^A-Za-z0-9_])${tokens.join('[^A-Za-z0-9_]+')}([^A-Za-z0-9_]|$)`;
}

function sqlLiteral (value, field) {
  if (value === null || value === undefined) { return 'NULL'; }
  if (Array.isArray(value)) {
    return '[' + value.map(v => sqlLiteral(v, field)).join(', ') + ']';
  }
  if (DATE_FIELDS.has(field)) {
    if (typeof value === 'string') {
      const parsed = Date.parse(value);
      if (!Number.isNaN(parsed)) {
        return `fromUnixTimestamp64Milli(${parsed})`;
      }
    }
    const nvalue = Number(value);
    if (!Number.isNaN(nvalue)) {
      return `fromUnixTimestamp64Milli(${Math.trunc(nvalue)})`;
    }
  }
  if (typeof value === 'number') {
    if (!Number.isFinite(value)) { throw chError('non-finite numeric literal'); }
    return String(value);
  }
  if (typeof value === 'boolean') { return value ? '1' : '0'; }
  return '\'' + String(value).replace(/\\/g, '\\\\').replace(/'/g, "\\'") + '\'';
}

// A terms bucket's key for a value: a boolean's is 1 or 0 with its name beside it, like ES
function bucketKey (field, value) {
  return BOOLEAN_FIELDS.has(field) ? { key: value === 'true' ? 1 : 0, key_as_string: value } : { key: value };
}

function wildcardToLike (value) {
  let out = '';
  const str = String(value);
  for (let i = 0; i < str.length; i++) {
    const c = str[i];
    if (c === '\\' && (str[i + 1] === '*' || str[i + 1] === '?')) {
      out += str[++i]; // user-escaped wildcard is a literal
    } else if (c === '*') { out += '%'; } else if (c === '?') { out += '_'; } else if (c === '%' || c === '_' || c === '\\') { out += '\\' + c; } else { out += c; }
  }
  return out;
}

/* eslint-disable no-bitwise -- IP address math below is inherently bitwise */
const IP6_MAX = (1n << 128n) - 1n;

// Parse an IPv6 address (optionally with an embedded trailing IPv4) into a
// 128-bit BigInt; null if malformed.
function parseIp6 (addr) {
  let head = addr; let tail = '';
  const dc = addr.indexOf('::');
  if (dc !== -1) {
    if (addr.indexOf('::', dc + 1) !== -1) { return null; }
    head = addr.substring(0, dc); tail = addr.substring(dc + 2);
  }
  const expand = (part) => part === '' ? [] : part.split(':');
  const headGroups = expand(head); const tailGroups = expand(tail);
  // Embedded IPv4 in the last group -> two hex groups
  const fixV4 = (gs) => {
    if (gs.length && gs[gs.length - 1].includes('.')) {
      const octets = gs.pop().split('.').map(Number);
      if (octets.length !== 4 || octets.some(o => !(o >= 0 && o <= 255))) { return null; }
      gs.push(((octets[0] << 8) | octets[1]).toString(16), ((octets[2] << 8) | octets[3]).toString(16));
    }
    return gs;
  };
  if (fixV4(headGroups) === null || fixV4(tailGroups) === null) { return null; }
  const missing = 8 - headGroups.length - tailGroups.length;
  if (dc === -1 ? missing !== 0 : missing < 0) { return null; }
  const groups = [...headGroups, ...Array(dc === -1 ? 0 : missing).fill('0'), ...tailGroups];
  let big = 0n;
  for (const g of groups) {
    if (!/^[0-9a-fA-F]{1,4}$/.test(g)) { return null; }
    big = (big << 16n) | BigInt(parseInt(g, 16));
  }
  return big;
}

function formatIp6 (big) {
  const groups = [];
  for (let i = 7; i >= 0; i--) { groups.push(((big >> BigInt(i * 16)) & 0xffffn).toString(16)); }
  return groups.join(':');
}

// Parse an ip query value — full, partial ("192.30.252" = /24), CIDR, or
// IPv6 in any textual form — into a normalized {lo, hi, exact} range.
// Returns null when the value isn't a usable ip expression.
function ipRange (value) {
  const str = String(value).trim();
  const slash = str.indexOf('/');
  const addr = slash === -1 ? str : str.substring(0, slash);
  let prefix = slash === -1 ? null : Number(str.substring(slash + 1));
  if (slash !== -1 && (!/^\d{1,3}$/.test(str.substring(slash + 1)))) { return null; }

  if (addr.includes(':')) {
    const big = parseIp6(addr);
    if (big === null) { return null; }
    prefix ??= 128;
    if (prefix < 0 || prefix > 128) { return null; }
    const mask6 = prefix === 0 ? 0n : (IP6_MAX << BigInt(128 - prefix)) & IP6_MAX;
    const lo6 = big & mask6;
    const hi6 = lo6 | (IP6_MAX & ~mask6);
    return { lo: formatIp6(lo6), hi: formatIp6(hi6), exact: prefix === 128 };
  }

  const parts = addr.split('.').filter(p => p !== '');
  if (parts.length === 0 || parts.length > 4 || parts.some(p => !/^\d{1,3}$/.test(p) || Number(p) > 255)) { return null; }
  prefix ??= parts.length * 8;
  if (prefix < 0 || prefix > 32) { return null; }
  while (parts.length < 4) { parts.push('0'); }
  let n = 0;
  for (const p of parts) { n = n * 256 + Number(p); }
  const mask = prefix === 0 ? 0 : (0xFFFFFFFF << (32 - prefix)) >>> 0;
  const lo = (n & mask) >>> 0;
  const hi = (lo | (~mask >>> 0)) >>> 0;
  const dotted = (x) => [x >>> 24, (x >>> 16) & 255, (x >>> 8) & 255, x & 255].join('.');
  return { lo: dotted(lo), hi: dotted(hi), exact: prefix === 32 && slash === -1 };
}
/* eslint-enable no-bitwise */

// Index names carry a time suffix from capture's rotateIndex setting
// ("sessions3-060220", "-060220h04", "-99w03", "-99m03"). Map it to a
// [startMs, endMs) lastPacket range so id lookups and updates prune to a few
// partitions instead of scanning every day. Returns null when the index has
// no parseable suffix (e.g. bare "sessions3" or wildcard searches).
function timeRangeFromIndexName (index) {
  const str = String(index ?? '');
  // Comma lists and wildcards span an unknown range — never constrain those.
  if (str.includes(',') || str.includes('*')) { return null; }
  const yearOf = (yy) => (yy >= 70 ? 1900 + yy : 2000 + yy);

  let m = str.match(/-(\d{2})(\d{2})(\d{2})(?:h\d{2})?$/); // daily/hourly
  if (m) {
    const start = Date.UTC(yearOf(+m[1]), +m[2] - 1, +m[3]);
    return [start, start + 86400000];
  }
  m = str.match(/-(\d{2})w(\d{2})$/); // weekly: week = yday/7, 0-based
  if (m) {
    const start = Date.UTC(yearOf(+m[1]), 0, 1) + (+m[2]) * 7 * 86400000;
    return [start, start + 7 * 86400000];
  }
  m = str.match(/-(\d{2})m(\d{2})$/); // monthly
  if (m) {
    const year = yearOf(+m[1]); const mon = +m[2];
    return [Date.UTC(year, mon - 1, 1), Date.UTC(year, mon, 1)]; // Date.UTC rolls month 12 into January
  }
  return null;
}

// [startMs, endMs) envelope covering all given index names; null when any
// index has no parseable time suffix.
function timeEnvelopeFromIndex (index) {
  const indexes = Array.isArray(index) ? index : [index];
  let start = Infinity; let end = -Infinity;
  for (const item of indexes) {
    const range = timeRangeFromIndexName(item);
    if (!range) { return null; } // one unparseable index -> no pruning
    start = Math.min(start, range[0]);
    end = Math.max(end, range[1]);
  }
  if (!Number.isFinite(start) || !Number.isFinite(end)) { return null; }
  return [start, end];
}

// Parse the typed paths out of a JSON column type string from system.columns,
// e.g. "JSON(max_dynamic_paths = 4096, `source.port` Nullable(Int64), tags Array(String))"
// -> Map { 'source.port' => 'Nullable(Int64)', 'tags' => 'Array(String)' }.
// Typed paths are real typed subcolumns, so they can be read directly without
// Dynamic-type dispatch.
function parseTypedPaths (typeStr) {
  const map = new Map();
  if (typeof typeStr !== 'string' || !typeStr.startsWith('JSON(') || !typeStr.endsWith(')')) { return map; }
  const inner = typeStr.slice(5, -1);

  // Split on top-level commas, respecting parens and backticks
  const parts = [];
  let depth = 0; let inTick = false; let cur = '';
  for (const ch of inner) {
    if (ch === '`') { inTick = !inTick; }
    if (!inTick) {
      if (ch === '(') { depth++; }
      if (ch === ')') { depth--; }
      if (ch === ',' && depth === 0) { parts.push(cur); cur = ''; continue; }
    }
    cur += ch;
  }
  if (cur.trim()) { parts.push(cur); }

  for (let part of parts) {
    part = part.trim();
    if (/^(max_dynamic_paths|max_dynamic_types)\s*=/.test(part)) { continue; }
    if (/^SKIP\b/.test(part)) { continue; }
    let path, type;
    if (part.startsWith('`')) {
      const end = part.indexOf('`', 1);
      if (end < 0) { continue; }
      path = part.slice(1, end);
      type = part.slice(end + 1).trim();
    } else {
      const sp = part.search(/\s/);
      if (sp < 0) { continue; }
      path = part.slice(0, sp);
      type = part.slice(sp + 1).trim();
    }
    if (path && type) { map.set(path, type); }
  }
  return map;
}

// A LIMIT one past what's left of the budget, so an over budget agg isn't buffered whole before addBuckets fails it
function bucketLimit (budget) {
  return Math.max(1, MAX_BUCKETS - budget.buckets + 1);
}

// Count buckets against one search's budget, erroring like ES once over it
function addBuckets (budget, count) {
  budget.buckets += count;
  if (budget.buckets > MAX_BUCKETS) {
    throw new Error(`Trying to create too many buckets. Must be less than or equal to: [${MAX_BUCKETS}] but was [${budget.buckets}]`);
  }
}

// A date histogram row as an ES bucket
function histogramBucket (row, subNames) {
  const bucket = { key: Number(row.key), doc_count: Number(row.doc_count) };
  for (const subName of subNames) { bucket[subName] = { value: row[subName] ?? 0 }; }
  return bucket;
}

class DbCHImpl {
  static tlsHost (url) {
    return /^(clickhouses|chttps):\/\//i.test(url) ? ArkimeUtil.parseUrl(url.replace(/^[^:]+:/, 'https:'))?.hostname : undefined;
  }

  constructor (info) {
    const dbUrl = info.sessionsDbUrl;
    if (!dbUrl) { throw new Error('CH backend: sessionsDbUrl is required'); }
    this.fieldsMap = () => info.fieldsMap?.() || {};
    this.requestUser = () => info.requestUser?.();
    this.queryLog = new QueryLog();
    // capture reads the same clickhouse settings from the config
    info = { ...info };
    for (const opt of ['clickhouseUser', 'clickhousePassword', 'clickhouseDatabase', 'clickhouseSessionsTable']) {
      info[opt] ??= ArkimeConfig.get(opt);
    }

    let normalized = dbUrl;
    if (normalized.startsWith('clickhouses://') || normalized.startsWith('chttps://')) {
      normalized = normalized.replace(/^[^:]+:\/\//, 'https://');
    } else if (normalized.startsWith('clickhouse://') || normalized.startsWith('chttp://')) {
      normalized = normalized.replace(/^[^:]+:\/\//, 'http://');
    }
    const url = new NodeURL(normalized);

    this.url = url;
    this.prefix = ArkimeUtil.formatPrefix(info.prefix);
    this.database = info.clickhouseDatabase || url.pathname.substring(1) || 'arkime';
    this.table = info.clickhouseSessionsTable || 'sessions3';
    this.index = `${this.prefix}sessions3`;
    this.requestTimeout = (parseInt(info.requestTimeout, 10) + 30) * 1000 || 330000;

    // TLS trust follows the global insecure/caTrustFile settings, same as ES
    const agentOpts = { keepAlive: true, rejectUnauthorized: !info.insecure };
    if (info.caTrustFile) { agentOpts.ca = fs.readFileSync(info.caTrustFile); }
    // Cont3xt's and WISE's sections have their own, which can include a client certificate
    Object.assign(agentOpts, info.tlsOptions);
    this.httpModule = url.protocol === 'https:' ? https : http;
    this.agent = url.protocol === 'https:' ? new https.Agent(agentOpts) : new http.Agent({ keepAlive: true });

    const username = info.clickhouseUser || decodeURIComponent(url.username || '');
    const password = info.clickhousePassword || decodeURIComponent(url.password || '');
    this.headers = {};
    if (username || password) {
      this.headers.Authorization = 'Basic ' + Buffer.from(`${username}:${password}`).toString('base64');
    }
    url.username = '';
    url.password = '';

    // Typed paths declared in the table DDL (populated by refreshSchema).
    this.typedPaths = new Map();
    // Learned from the live schema: paths CH has as Array(...), which capture writes for nearly every
    // non-counter field, and top-level arrays of objects
    this.arrayPaths = new Set();
    this.nestedParents = new Set(NESTED_OBJECT_ARRAY_PARENTS);

    // Auto-discover Array(JSON) parents in the `fields` column. Refresh
    // periodically so newly-seen JSON paths (e.g. from new parsers) become
    // addressable as nested object arrays without code changes.
    // searches wait for it, until then typed paths would be read as Dynamic and fail
    this.schemaAt = Date.now();
    this.schemaReady = this.checkVersion().then(() => this.refreshSchema()).catch((err) => {
      if (ArkimeConfig.debug >= 1) { console.log('CH backend: initial schema refresh failed:', err.message); }
    });
    this.schemaRefreshTimer = setInterval(() => {
      this.refreshSchema().catch(() => {});
    }, 5 * 60 * 1000);
    this.schemaRefreshTimer.unref?.();
    this.scrolls = new Map();
  }

  // The oldest supported LTS, lightweight UPDATEs need 25.8 and only 26.x is tested
  async checkVersion () {
    const res = await this.query('SELECT version() AS v', { log: false });
    const version = String(res?.data?.[0]?.v ?? '');
    const m = version.match(/^(\d+)\.(\d+)/);
    if (m && (+m[1] < 26 || (+m[1] === 26 && +m[2] < 3))) {
      console.log(`ERROR - ClickHouse ${ArkimeUtil.sanitizeStr(version)} is too old, Arkime needs 26.3 or newer`);
      process.exit(1);
    }
  }

  // There is nothing to learn from until the first sessions are written, WISE starts before capture
  async waitForSchema () {
    await this.schemaReady;
    if (this.arrayPaths.size || Date.now() - this.schemaAt < SCHEMA_RETRY_MS) { return; }
    this.schemaAt = Date.now();
    this.schemaReady = this.refreshSchema().catch(() => {});
    await this.schemaReady;
  }

  async refreshSchema () {
    // Typed paths from the DDL are real typed subcolumns; learn them so
    // columnForField can read them directly instead of via Dynamic dispatch.
    try {
      const colRes = await this.query(`SELECT type FROM system.columns WHERE database = ${sqlLiteral(this.database)} AND table = ${sqlLiteral(this.prefix + this.table)} AND name = 'fields'`, { user: '(fields)' });
      const typed = parseTypedPaths(colRes?.data?.[0]?.type);
      if (typed.size) { this.typedPaths = typed; }
    } catch (err) {
      if (ArkimeConfig.debug >= 1) { console.log('CH backend: typed path discovery failed:', err.message); }
    }

    // Only the newest sessions, a whole table scan is far too slow on a big cluster. The sets
    // only grow, so paths seen by earlier refreshes stay known.
    const sql = `SELECT distinctJSONPathsAndTypes(fields) AS p FROM ${this.tableName()} WHERE lastPacket >= (SELECT min(lp) FROM (SELECT lastPacket AS lp FROM ${this.tableName()} ORDER BY lastPacket DESC LIMIT ${SCHEMA_SAMPLE_ROWS}))`;
    const res = await this.query(sql, { user: '(fields)' });
    const map = res?.data?.[0]?.p;
    if (!map || typeof map !== 'object') { return; }
    const objects = new Set(Object.keys(map).filter(p => p.includes('.')).map(p => p.substring(0, p.indexOf('.'))));
    for (const [path, types] of Object.entries(map)) {
      if (!Array.isArray(types)) { continue; }
      const isArr = types.some(t => typeof t === 'string' && t.startsWith('Array('));
      if (!isArr) { continue; }
      this.arrayPaths.add(path);
      // A parent also seen as a plain object stays one, a stray array of objects can't hide its fields
      if (!path.includes('.') && !objects.has(path) && types.some(t => typeof t === 'string' && t.startsWith('Array(JSON'))) {
        this.nestedParents.add(path);
      }
    }
    for (const path of objects) {
      if (!NESTED_OBJECT_ARRAY_PARENTS.includes(path)) { this.nestedParents.delete(path); }
    }
  }

  // user is who to show it is for when that isn't the request's
  // log: false keeps the Stats page's own queries out of the ones it shows
  async query (sql, opts = {}) {
    if (!opts.raw) { sql = splitTime(sql); }
    const requestUser = opts.user ?? this.requestUser();
    const tag = opts.cancelId ?? queryTag.getStore() ?? requestUser;
    const id = `${QUERY_ID_PREFIX}${tag ? encodeURIComponent(tag) : ''}::${cryptoLib.randomUUID()}`;
    opts = { ...opts, queryId: id };
    if (opts.log === false) { return this.timedQuery(sql, opts); }

    const user = requestUser ?? (tag ? ArkimeUtil.splitRemain(String(tag), '::', 1)[0] : '');
    const entry = { id, user, time: Date.now(), state: 'finished' };
    const t0 = performance.now();
    try {
      const result = await this.timedQuery(sql, opts);
      entry.rowsRead = result?.statistics?.rows_read;
      entry.bytesRead = result?.statistics?.bytes_read;
      return result;
    } catch (err) {
      entry.state = err.message.includes('QUERY_WAS_CANCELLED') ? 'cancelled' : 'failed';
      entry.error = err.message;
      throw err;
    } finally {
      // the rows of an insert aren't part of its statement
      this.queryLog.add({ ...entry, elapsed: (performance.now() - t0) / 1000, query: opts.raw ? sql.slice(0, sql.indexOf('\n')) : sql });
    }
  }

  async timedQuery (sql, opts) {
    if (ArkimeConfig.debug >= 1) { console.log('CH SQL:', sql); }
    // Opt-in per-query timing: ARKIME_CH_TIMING=<file> appends "<ms>\t<sql prefix>"
    if (process.env.ARKIME_CH_TIMING) {
      const t0 = process.hrtime.bigint();
      try {
        return await this.queryInternal(sql, opts);
      } finally {
        const ms = Number(process.hrtime.bigint() - t0) / 1e6;
        const flat = sql.replace(/\s+/g, ' ');
        const wi = flat.indexOf('WHERE');
        const stack = new Error().stack.split('\n').slice(3, 8).map(s => s.trim().replace(/^at /, '')).join(' < ');
        const logSql = flat.substring(0, 110) + ' ||| ' + (wi >= 0 ? flat.substring(wi, wi + 200) : '') + ' ||| ' + stack;
        fs.appendFile(process.env.ARKIME_CH_TIMING, `${process.pid}\t${ms.toFixed(2)}\t${logSql}\n`, () => {});
      }
    }
    return this.queryInternal(sql, opts);
  }

  async queryInternal (sql, opts = {}) {
    const reqUrl = new NodeURL(this.url.toString());
    reqUrl.pathname = '/';
    reqUrl.search = '';
    reqUrl.searchParams.set('database', this.database);
    reqUrl.searchParams.set('default_format', opts.format || 'JSON');
    // Int64/UInt64 quote as strings by default; emit real JSON numbers so
    // metric values and field values match the ES response shape
    reqUrl.searchParams.set('output_format_json_quote_64bit_integers', '0');
    if (opts.mutationsSync) { reqUrl.searchParams.set('mutations_sync', '1'); }
    reqUrl.searchParams.set('query_id', opts.queryId);

    const body = opts.raw || opts.text ? sql : (opts.format === 'TabSeparated' ? sql : `${sql}\nFORMAT JSON`);
    // ClickHouse only parses max_query_size bytes of a statement, a long value list (ip == [1000 ips])
    // is more than its default. An insert's rows (raw) aren't parsed as part of the statement
    if (!opts.raw && Buffer.byteLength(body) > DEFAULT_MAX_QUERY_SIZE) {
      reqUrl.searchParams.set('max_query_size', String(Buffer.byteLength(body) + 1024));
    }

    return new Promise((resolve, reject) => {
      const req = this.httpModule.request(reqUrl, {
        method: 'POST',
        agent: this.agent,
        timeout: opts.timeout ?? this.requestTimeout,
        headers: {
          ...this.headers,
          'Content-Type': 'text/plain; charset=UTF-8',
          'Content-Length': Buffer.byteLength(body)
        }
      }, (res) => {
        const chunks = [];
        let bytes = 0;
        res.on('data', (chunk) => {
          bytes += chunk.length;
          if (bytes > MAX_RESPONSE_BYTES) {
            return req.destroy(new Error(`CH backend: response larger than ${MAX_RESPONSE_BYTES} bytes`));
          }
          chunks.push(chunk);
        });
        res.on('error', reject);
        res.on('end', () => {
          if (bytes > MAX_RESPONSE_BYTES) { return; }
          try {
            const text = Buffer.concat(chunks).toString();
            if (res.statusCode < 200 || res.statusCode >= 300) {
              // Users only get the error name or our own throwIf text, the rest has the server version and internals
              console.log(`CH backend: query failed (${res.statusCode}):`, ArkimeUtil.sanitizeLine(text.slice(0, 1000)));
              let reason = text.match(/\(([A-Z][A-Z0-9_]+)\) \(version /)?.[1] ?? 'unknown error';
              if (reason === 'FUNCTION_THROW_IF_VALUE_IS_NON_ZERO') { reason = text.match(/DB::Exception: (CH backend: [^:'\n]+)/)?.[1] ?? reason; }
              return reject(new Error(`CH backend: query failed (${res.statusCode}): ${reason}`));
            }
            if (opts.text) { return resolve(text); }
            try {
              resolve(text.length ? JSON.parse(text) : {});
            } catch (err) {
              err.message = `CH backend: failed to parse JSON response: ${err.message}; body=${text}`;
              reject(err);
            }
          } catch (err) {
            reject(err);
          }
        });
      });
      req.on('timeout', () => req.destroy(new Error('CH backend: query timed out')));
      req.on('error', reject);
      req.end(body);
    });
  }

  nestedArrayParent (field) {
    const dot = field.indexOf('.');
    if (dot < 0) { return null; }
    const parentPath = field.substring(0, dot);
    if (!this.nestedParents.has(parentPath)) { return null; }
    return { parent: parentPath, sub: field.substring(dot + 1) };
  }

  isArrayField (field) {
    if (MATERIALIZED[field] || BOOLEAN_FIELDS.has(field)) { return false; }
    // Typed paths declare their type in the DDL — most authoritative.
    const typed = this.typedPaths.get(field);
    if (typed) { return typed.startsWith('Array'); }
    if (this.arrayPaths.has(field)) { return true; }
    if (ARRAY_FIELDS.has(field)) { return true; }
    if (this.nestedArrayParent(field)) { return true; }
    if (NUMERIC_HINTS.has(field) || DATE_FIELDS.has(field)) { return false; }
    const info = this.fieldsMap()[field];
    if (!info) { return false; }
    // textfield types are the *Tokens fields, which capture writes as arrays
    if (['termfield', 'lotermfield', 'uptermfield', 'textfield', 'lotextfield', 'uptextfield', 'ip'].includes(info.type)) { return true; }
    return false;
  }

  // True if this field lives in the JSON column AND holds an array.
  // Materialized columns are scalar regardless of ES type metadata.
  isJsonArrayField (field) {
    if (MATERIALIZED[field]) { return false; }
    return this.isArrayField(field);
  }

  // Typed expression for use in WHERE / ORDER BY / aggregations.
  // Returns SQL that yields a real (non-Dynamic) typed value.
  columnForField (field) {
    const mat = MATERIALIZED[field];
    if (mat) {
      // Qualify with table to avoid alias-shadowing when SELECT exposes
      // a formatted projection under the same name (e.g. lastPacket).
      if (mat.col.startsWith('`') || mat.col.includes('.')) { return mat.col; }
      return `${quoteIdent(this.prefix + this.table)}.${mat.col}`;
    }
    if (BOOLEAN_FIELDS.has(field)) { return `toString(${jsonPath(field)}.:\`Bool\`)`; }
    const nested = this.nestedArrayParent(field);
    if (nested) {
      const subType = this.scalarTypeForField(field);
      const vals = `arrayFilter(x -> isNotNull(x), ${this.nestedValues(nested)})`;
      const info = this.fieldsMap()[field];
      if (info?.type === 'date' || DATE_FIELDS.has(field)) {
        // ES returns date sub-fields as ISO strings; emit ISO strings so
        // viewer/db.js fixSessionFields' Date.parse() works.
        return `arrayMap(x -> formatDateTime(fromUnixTimestamp64Milli(CAST(x AS Int64), 'UTC'), '%Y-%m-%dT%H:%i:%S.%fZ', 'UTC'), ${vals})`;
      }
      // Sub-values vary in shape per field ({"dns":[{"ASN":["AS4713 ..."],
      // "opcode":"QUERY"}]}), so adapt per element
      return `arrayFlatten(arrayMap(x -> if(dynamicType(x) LIKE 'Array%', CAST(x AS Array(${subType})), [CAST(x AS ${subType})]), ${vals}))`;
    }
    // Typed JSON path: a real typed subcolumn, read it directly — no
    // dynamicType() branching, no `.:` casts.
    if (this.typedPaths.has(field)) {
      return jsonPath(field);
    }
    if (this.isArrayField(field)) {
      let elemType = this.scalarTypeForField(field);
      if (field === 'fileId' || field === 'packetPos' || field === 'packetLen') { elemType = 'Int64'; }
      const path = jsonPath(field);
      // Build an Array(elemType) from a Dynamic path holding Array(T), scalar
      // T, or null — using ONLY `.:` typed-subcolumn reads. dynamicType() and
      // raw Dynamic reads deserialize the whole Dynamic structure in every
      // part and are ~10x slower per part.
      return `arrayMap(x -> assumeNotNull(x), arrayFilter(x -> isNotNull(x), arrayConcat(ifNull(${path}.:\`Array(Nullable(${elemType}))\`, CAST([] AS Array(Nullable(${elemType})))), [${path}.:\`${elemType}\`])))`;
    }
    const t = this.scalarTypeForField(field);
    if (t === 'String') {
      // Use toString() to coerce any underlying scalar (incl. ints) to text.
      return `toString(${jsonPath(field)})`;
    }
    return `${jsonPath(field)}.:\`${t}\``;
  }

  // A list field stored as either a list or one value in the JSON: its two typed subcolumns, for the checks that
  // need no list made (columnForField's costs more than the rest of the query). Undefined for any other field
  listParts (field) {
    if (MATERIALIZED[field] || this.typedPaths.has(field) || this.nestedArrayParent(field) || !this.isJsonArrayField(field)) { return undefined; }
    const elemType = ['fileId', 'packetPos', 'packetLen'].includes(field) ? 'Int64' : this.scalarTypeForField(field);
    const path = jsonPath(field);
    return { list: `${path}.:\`Array(Nullable(${elemType}))\``, one: `${path}.:\`${elemType}\`` };
  }

  // One row per distinct value of a list field, its nulls dropped
  listKeyExpr (field) {
    const parts = this.listParts(field);
    if (!parts) { return `arrayJoin(arrayDistinct(${this.columnForField(field)}))`; }
    return `assumeNotNull(arrayJoin(arrayDistinct(arrayPushBack(${parts.list}, ${parts.one}))))`;
  }

  // A sub-field's values across an Array(JSON) parent, one per element (null where it's missing). The
  // parent[].sub subcolumn reads only that sub-field, a CAST to Array(JSON) reads every object whole.
  nestedValues (nested) {
    const arr = jsonPath(nested.parent);
    const subDot = nested.sub.indexOf('.');
    if (subDot > 0 && NESTED_OBJECT_SUB_ARRAYS.has(`${nested.parent}.${nested.sub.substring(0, subDot)}`)) {
      return `arrayFlatten(${arr}[].${subPath(nested.sub.substring(0, subDot))}[].${subPath(nested.sub.substring(subDot + 1))})`;
    }
    return `${arr}[].${subPath(nested.sub)}`;
  }

  // Expression to use in SELECT projection. Returns native JSON-friendly value.
  selectExpr (field) {
    if (field === 'id') { return `\`_id\` AS \`id\``; }
    if (field === '_id') { return `\`_id\` AS \`_id\``; }
    if (field === '@timestamp') {
      return `formatDateTime(timestamp, '%Y-%m-%dT%H:%i:%S.%fZ', 'UTC') AS \`@timestamp\``;
    }
    const mat = MATERIALIZED[field];
    if (mat && mat.type === 'DateTime64') {
      return `formatDateTime(${mat.col}, '%Y-%m-%dT%H:%i:%S.%fZ', 'UTC') AS ${quoteIdent(field)}`;
    }
    if (mat) { return `${mat.col} AS ${quoteIdent(field)}`; }
    if (this.nestedArrayParent(field)) {
      return `${this.columnForField(field)} AS ${quoteIdent(field)}`;
    }
    const info = this.fieldsMap()[field];
    if (info?.type === 'date') {
      return `formatDateTime(fromUnixTimestamp64Milli(toInt64OrZero(toString(${jsonPath(field)})), 'UTC'), '%Y-%m-%dT%H:%i:%S.%fZ', 'UTC') AS ${quoteIdent(field)}`;
    }
    return `${jsonPath(field)} AS ${quoteIdent(field)}`;
  }

  scalarTypeForField (field) {
    const info = this.fieldsMap()[field];
    if (info?.type === 'integer') { return 'Int64'; }
    if (info?.type === 'seconds' || info?.type === 'float') { return 'Float64'; }
    if (info?.type === 'date') { return 'Int64'; }
    if (DATE_FIELDS.has(field)) { return 'Int64'; }
    if (NUMERIC_HINTS.has(field) || /(?:Cnt|Bytes|Packets|-cnt|-bytes|-packets)$/.test(field)) { return 'Int64'; }
    return 'String';
  }

  predicateForFieldValue (field, op, value) {
    if (op === 'IN' && value.length === 0) { return '0'; }
    if (BOOLEAN_FIELDS.has(field)) { value = Array.isArray(value) ? value.map(String) : String(value); }
    // ES rounds second-resolution date strings up for lte/gt (lte "10:27:57"
    // means through 10:27:57.999); mirror that so sub-second timestamps match.
    if ((op === '<=' || op === '>') && DATE_FIELDS.has(field) && typeof value === 'string') {
      const parsed = Date.parse(value);
      if (!Number.isNaN(parsed) && parsed % 1000 === 0) { value = parsed + 999; }
    }
    return this.nestedDatePredicate(field, op, value) ??
      this.tokensPredicate(field, op, value) ??
      this.ipPredicate(field, op, value) ??
      this.basicPredicate(field, op, value);
  }

  // ES analyzes both sides of a *Tokens query (wordSplit analyzer: split on
  // \W+, lowercase); capture stores these fields pre-tokenized, so tokenize
  // the query value the same way and require every token to be present, then
  // in order within one value of the source field like match_phrase.
  // Returns null for non-tokens fields.
  tokensPredicate (field, op, value) {
    const info = this.fieldsMap()[field];
    if (!info?.type?.endsWith('textfield')) { return null; }
    if (op !== '=' && op !== 'IN') { return null; }
    const col = this.columnForField(field);
    const tokensOf = (v) => String(v).toLowerCase().split(/[^a-z0-9_]+/).filter(Boolean);
    const one = (v) => {
      const toks = tokensOf(v);
      if (toks.length === 0) { return '0'; }
      if (toks.length === 1) { return `has(${col}, ${sqlLiteral(toks[0], field)})`; }
      const all = `hasAll(${col}, [${toks.map(t => sqlLiteral(t, field)).join(', ')}])`;
      const source = field.endsWith('Tokens') ? field.slice(0, -6) : undefined;
      if (!this.fieldsMap()[source]) { return all; }
      const re = sqlLiteral(phraseRegex(toks));
      const src = this.columnForField(source);
      return `(${all} AND ${this.isJsonArrayField(source) ? `arrayExists(x -> match(toString(x), ${re}), ${src})` : `match(toString(${src}), ${re})`})`;
    };
    const parts = (op === 'IN' ? value : [value]).map(one);
    return parts.length === 1 ? parts[0] : `(${parts.join(' OR ')})`;
  }

  // A range with multiple bounds must be satisfied by a SINGLE value (ES
  // point-range semantics) — separate per-bound arrayExists would let
  // different elements of a multi-valued field satisfy different bounds.
  rangePredicate (field, conds) {
    conds = conds.map(([op, value]) => {
      // Same ES second-rounding as predicateForFieldValue
      if ((op === '<=' || op === '>') && DATE_FIELDS.has(field) && typeof value === 'string') {
        const parsed = Date.parse(value);
        if (!Number.isNaN(parsed) && parsed % 1000 === 0) { return [op, parsed + 999]; }
      }
      return [op, value];
    });
    const nested = this.nestedArrayParent(field);
    const info = this.fieldsMap()[field];
    if (nested && (info?.type === 'date' || DATE_FIELDS.has(field))) {
      const msConds = conds.map(([op, v]) => [op, typeof v === 'number' ? v : Date.parse(v)]);
      if (!msConds.some(([, ms]) => Number.isNaN(ms))) {
        const body = msConds.map(([op, ms]) => `CAST(x AS Int64) ${op} ${Math.trunc(ms)}`).join(' AND ');
        return `arrayExists(x -> ${body}, arrayFilter(x -> isNotNull(x), ${this.nestedValues(nested)}))`;
      }
    }
    if (!nested && this.isJsonArrayField(field) && !this.isIpField(field)) {
      const col = this.columnForField(field);
      const body = conds.map(([op, v]) => `x ${op} ${sqlLiteral(v, field)}`).join(' AND ');
      return `arrayExists(x -> ${body}, ${col})`;
    }
    return conds.map(([op, v]) => this.predicateForFieldValue(field, op, v)).join(' AND ');
  }

  lookupsTableName () {
    return `${quoteIdent(this.database)}.${quoteIdent(this.prefix + 'lookups')}`;
  }

  // ClickHouse equivalent of an ES terms-lookup query: shortcut values live in
  // the synced lookups table, matched via IN (subquery). FINAL collapses
  // ReplacingMergeTree updates so edits are visible immediately. A missing
  // row throws, so a negated shortcut can't match everything.
  termsLookupPredicate (field, lookup) {
    const path = ['ip', 'string', 'number'].includes(lookup.path) ? lookup.path : 'string';
    const id = sqlLiteral(String(lookup.id));
    const found = `(SELECT throwIf(count() = 0, 'CH backend: shortcut not found in lookups table') FROM ${this.lookupsTableName()} FINAL WHERE id = ${id})`;
    const sub = (expr) => `(SELECT ${expr}(arrayJoin(${quoteIdent(path)})) FROM ${this.lookupsTableName()} FINAL WHERE id = ${id} AND ${found} = 0)`;
    const col = this.columnForField(field);
    const isArr = this.isJsonArrayField(field);
    // The viewer has the values it synced: a short list of good addresses and networks is spelled out like
    // any other ip query, many times faster than looking each row's address up in the table's ranges
    const known = path === 'ip' ? this.shortcutIps.get(String(lookup.id)) : undefined;
    if (known?.length && known.length <= 100 && known.every(v => isIP(v.split('/')[0]) && ipRange(v))) {
      return `(${this.predicateForFieldValue(field, 'IN', known)})`;
    }
    if (path === 'ip') {
      // Like ES ip terms, a value is an address or a CIDR, compared normalized so
      // IPv6 textual variants match. One that is neither throws, so it can't
      // leave a negated shortcut excluding nothing.
      const table = this.lookupsTableName();
      const isCidr = (v) => `position(${v}, '/') > 0`;
      const addr = (v) => `splitByChar('/', ${v})[1]`;
      const bits = (v) => `toUInt8OrNull(splitByChar('/', ${v})[2])`;
      const valid = (v) => `if(${isCidr(v)}, (isIPv4String(${addr(v)}) AND ${bits(v)} <= 32) OR (isIPv6String(${addr(v)}) AND ${bits(v)} <= 128), isNotNull(toIPv6OrNull(${v})))`;
      const bad = `(SELECT throwIf(arrayExists(v -> NOT ifNull(${valid('v')}, 0), any(ip)), 'CH backend: shortcut ip is not an address or CIDR') FROM ${table} FINAL WHERE id = ${id})`;
      const from = `FROM ${table} FINAL WHERE id = ${id} AND ${found} = 0 AND ${bad} = 0`;
      const exact = `(SELECT toIPv6OrNull(arrayJoin(arrayFilter(v -> NOT ${isCidr('v')}, ip))) ${from})`;
      const bits6 = (v) => `toUInt8(assumeNotNull(${bits(v)}) + if(isIPv4String(${addr(v)}), 96, 0))`;
      const ranges = `(SELECT any(arrayMap(v -> IPv6CIDRToRange(toIPv6(${addr('v')}), ${bits6('v')}), arrayFilter(v -> ${isCidr('v')}, ip))) ${from})`;
      const norm = (x) => `toIPv6OrNull(toString(${x}))`;
      const match = (x) => `(${norm(x)} IN ${exact} OR arrayExists(r -> ${norm(x)} BETWEEN r.1 AND r.2, ${ranges}))`;
      if (isArr) { return `arrayExists(x -> ${match('x')}, ${col})`; }
      return match(col);
    }
    if (path === 'number') {
      const numSet = sub('toFloat64');
      if (isArr) { return `arrayExists(x -> toFloat64(x) IN ${numSet}, ${col})`; }
      return `toFloat64(${col}) IN ${numSet}`;
    }
    const strSet = sub('toString');
    if (isArr) { return `arrayExists(x -> toString(x) IN ${strSet}, ${col})`; }
    return `toString(${col}) IN ${strSet}`;
  }

  shortcutIps = new Map(); // id -> its ip values, as last synced

  // Upsert the given shortcut docs (ES lookups hits) into the lookups table.
  // Called from Db.getShortcutsCache whenever the viewer refreshes its
  // shortcuts, so translated queries always see current values. Deleted
  // shortcuts leave stale rows behind, which is harmless: the expression
  // parser rejects unknown shortcut names before translation.
  async syncShortcuts (shortcuts) {
    if (!shortcuts?.length) { return; }
    const asArray = (v) => v === undefined || v === null ? [] : (Array.isArray(v) ? v : [v]);
    const rows = shortcuts.map((s) => JSON.stringify({
      id: String(s._id),
      ip: asArray(s._source.ip).map(String),
      string: asArray(s._source.string).map(String),
      number: asArray(s._source.number).map(Number)
    })).join('\n');
    if (rows === this.lastShortcutsSync) { return; }
    this.shortcutIps = new Map();
    await this.query(`INSERT INTO ${this.lookupsTableName()} (id, ip, string, number) FORMAT JSONEachRow\n${rows}`, { raw: true, text: true });
    this.shortcutIps = new Map(shortcuts.map((s) => [String(s._id), asArray(s._source.ip).map(String)]));
    this.lastShortcutsSync = rows;
  }

  // Date sub-fields inside object arrays (cert.notBefore/notAfter) are stored
  // as ms integers, but columnForField projects them as ISO strings for
  // display — compare the raw Int64 instead. Returns null when not applicable.
  nestedDatePredicate (field, op, value) {
    const nested = this.nestedArrayParent(field);
    if (!nested) { return null; }
    const info = this.fieldsMap()[field];
    if (info?.type !== 'date' && !DATE_FIELDS.has(field)) { return null; }
    const values = (op === 'IN' ? value : [value]).map(v => typeof v === 'number' ? v : Date.parse(v));
    if (values.some(ms => Number.isNaN(ms))) { return null; }
    const body = op === 'IN'
      ? `has([${values.map(ms => Math.trunc(ms)).join(', ')}], CAST(x AS Int64))`
      : `CAST(x AS Int64) ${op} ${Math.trunc(values[0])}`;
    return `arrayExists(x -> ${body}, arrayFilter(x -> isNotNull(x), ${this.nestedValues(nested)}))`;
  }

  basicPredicate (field, op, value) {
    const col = this.columnForField(field);
    if (this.isJsonArrayField(field)) {
      const parts = op === '=' || op === 'IN' ? this.listParts(field) : undefined;
      if (parts) {
        const list = (op === 'IN' ? value : [value]).map(v => sqlLiteral(v, field)).join(', ');
        return `(hasAny(${parts.list}, [${list}]) OR ifNull(${parts.one} IN (${list}), 0))`;
      }
      if (op === '=') { return `has(${col}, ${sqlLiteral(value, field)})`; }
      if (op === 'IN') { return `hasAny(${col}, [${value.map(v => sqlLiteral(v, field)).join(', ')}])`; }
      if (op === '<' || op === '<=' || op === '>' || op === '>=') {
        return `arrayExists(x -> x ${op} ${sqlLiteral(value, field)}, ${col})`;
      }
    }
    if (op === 'IN') { return `${col} IN (${value.map(v => sqlLiteral(v, field)).join(', ')})`; }
    return `${col} ${op} ${sqlLiteral(value, field)}`;
  }

  isIpField (field) {
    if (this.fieldsMap()[field]?.type === 'ip') { return true; }
    return field === 'ip' || /\.ip$/.test(field) || /Ip$/.test(field);
  }

  // ES ip-type semantics on string-stored addresses: CIDR ("10.0.0.0/24"),
  // partial ("192.30.252" = /24), and any textual IPv6 form all match by
  // normalizing through toIPv6OrNull and comparing binary ranges. Exact IPv4
  // stays on the plain string-equality fast path (usable by bloom indexes).
  // Returns null when the field/value isn't an ip expression.
  ipPredicate (field, op, value) {
    if (!this.isIpField(field)) { return null; }
    const col = this.columnForField(field);
    const isArr = this.isJsonArrayField(field);
    const norm = (x) => `toIPv6OrNull(toString(${x}))`;
    const wrap = (cmpFn) => isArr ? `arrayExists(x -> ${cmpFn('x')}, ${col})` : cmpFn(col);
    const between = (r) => (x) => `(${norm(x)} >= toIPv6OrNull(${sqlLiteral(r.lo)}) AND ${norm(x)} <= toIPv6OrNull(${sqlLiteral(r.hi)}))`;

    if (op === '<' || op === '<=' || op === '>' || op === '>=') {
      if (typeof value !== 'string') { return null; }
      const r = ipRange(value);
      if (!r) { return null; }
      // lte/gt include the whole CIDR block below/above: compare vs its top
      const bound = (op === '<=' || op === '>') ? r.hi : r.lo;
      return wrap((x) => `${norm(x)} ${op} toIPv6OrNull(${sqlLiteral(bound)})`);
    }
    if (op !== '=' && op !== 'IN') { return null; }

    const values = op === 'IN' ? value : [value];
    const parts = []; const plain = []; const exact6 = [];
    for (const v of values) {
      const r = typeof v === 'string' ? ipRange(v) : null;
      if (r && !r.exact) {
        parts.push(wrap(between(r)));
      } else if (r && r.exact && String(v).includes(':')) {
        // Exact IPv6: normalize both sides so textual variants compare equal
        exact6.push(`toIPv6(${sqlLiteral(r.lo)})`);
      } else {
        plain.push(v);
      }
    }
    if (exact6.length) { parts.push(wrap((x) => `(position(toString(${x}), ':') > 0 AND ${norm(x)} IN (${exact6.join(', ')}))`)); }
    if (parts.length === 0) { return null; }
    if (plain.length === 1) { parts.push(this.basicPredicate(field, '=', plain[0])); }
    if (plain.length > 1) { parts.push(this.basicPredicate(field, 'IN', plain)); }
    return parts.length === 1 ? parts[0] : `(${parts.join(' OR ')})`;
  }

  translateClause (clause) {
    return this.compileNode(EsQuery.parse(clause, { unsupported: chError }));
  }

  // A query as a WHERE expression, the time ranges every row must be in marked for splitTime
  #whereOf (clause) {
    const node = EsQuery.parse(clause, { unsupported: chError });
    const all = [];
    const flatten = (n) => { if (n.and) { n.and.forEach(flatten); } else { all.push(n); } };
    flatten(node);
    const isTime = (n) => n.op === 'range' && ['firstPacket', 'lastPacket', 'timestamp', '@timestamp'].includes(n.field);
    const times = all.filter(isTime);
    if (!times.length) { return `(${this.compileNode(node)})`; }
    const rest = all.filter(n => !isTime(n)).map(n => `(${this.compileNode(n)})`).join(' AND ') || '1';
    return `(${rest}${TIME_MARK}${times.map(n => `(${this.compileNode(n)})`).join(' AND ')}${TIME_MARK})`;
  }

  // One node of the EsQuery tree as a WHERE expression
  compileNode (node) {
    if (node.all) { return '1'; }
    if (node.none) { return '0'; }
    if (node.and) { return node.and.length === 1 ? this.compileNode(node.and[0]) : `(${node.and.map(n => `(${this.compileNode(n)})`).join(' AND ')})`; }
    if (node.or) { return node.or.length === 1 ? this.compileNode(node.or[0]) : `(${node.or.map(n => `(${this.compileNode(n)})`).join(' OR ')})`; }
    // ifNull: comparisons on missing Nullable fields yield NULL, and ES's
    // must_not matches docs that lack the field — NULL must negate to true.
    if (node.not) { return `NOT ifNull((${this.compileNode(node.not)}), 0)`; }

    const { field, op, value } = node;
    switch (op) {
    case 'eq': return this.predicateForFieldValue(field, '=', value);
    case 'in': return this.predicateForFieldValue(field, 'IN', value);
    case 'lookup': return this.termsLookupPredicate(field, value);
    case 'range': {
      const conds = value.map(([o, v]) => [{ gt: '>', gte: '>=', lt: '<', lte: '<=' }[o], v]);
      if (conds.length === 1) { return this.predicateForFieldValue(field, conds[0][0], conds[0][1]); }
      return this.rangePredicate(field, conds);
    }
    case 'exists': {
      const mat = MATERIALIZED[field];
      if (mat && mat.type === 'String') { return `${mat.col} != ''`; }
      if (mat) { return `isNotNull(${mat.col})`; }
      if (BOOLEAN_FIELDS.has(field)) { return `isNotNull(${this.columnForField(field)})`; }
      const nested = this.nestedArrayParent(field);
      if (nested) {
        return `arrayExists(x -> isNotNull(x), ${this.nestedValues(nested)})`;
      }
      if (this.isJsonArrayField(field)) {
        // columnForField already yields [] for missing/null paths; a raw
        // isNotNull(path) read of the Dynamic column would be ~10x slower.
        const parts = this.listParts(field);
        if (parts) { return `(notEmpty(${parts.list}) OR isNotNull(${parts.one}))`; }
        return `length(${this.columnForField(field)}) > 0`;
      }
      if (this.typedPaths.has(field)) {
        return `isNotNull(${jsonPath(field)})`;
      }
      // Dynamic scalar: check the typed subcolumns instead of reading the raw
      // Dynamic value (slow). Covers the scalar and array representations of
      // the type this backend assumes for the field everywhere else.
      const t = this.scalarTypeForField(field);
      return `(isNotNull(${jsonPath(field)}.:\`${t}\`) OR notEmpty(ifNull(${jsonPath(field)}.:\`Array(Nullable(${t}))\`, CAST([] AS Array(Nullable(${t}))))))`;
    }
    case 'prefix':
      if (this.isJsonArrayField(field)) {
        return `arrayExists(x -> startsWith(toString(x), ${sqlLiteral(value)}), ${this.columnForField(field)})`;
      }
      return `startsWith(toString(${this.columnForField(field)}), ${sqlLiteral(value)})`;
    case 'wildcard': {
      const pattern = sqlLiteral(wildcardToLike(value));
      if (this.isJsonArrayField(field)) {
        return `arrayExists(x -> toString(x) LIKE ${pattern}, ${this.columnForField(field)})`;
      }
      return `toString(${this.columnForField(field)}) LIKE ${pattern}`;
    }
    case 'match':
      if (this.isJsonArrayField(field)) {
        return `arrayExists(x -> positionCaseInsensitive(toString(x), ${sqlLiteral(value)}) > 0, ${this.columnForField(field)})`;
      }
      return `positionCaseInsensitive(toString(${this.columnForField(field)}), ${sqlLiteral(value)}) > 0`;
    case 'phrase': {
      // *Tokens fields are stored pre-tokenized; phrase ≈ all tokens present
      const tokens = this.tokensPredicate(field, '=', value);
      if (tokens) { return tokens; }
      if (this.isJsonArrayField(field)) {
        return `arrayExists(x -> position(toString(x), ${sqlLiteral(value)}) > 0, ${this.columnForField(field)})`;
      }
      return `position(toString(${this.columnForField(field)}), ${sqlLiteral(value)}) > 0`;
    }
    case 'regexp': {
      // ES regexp queries anchor to the whole value; RE2 match() is substring.
      const pattern = sqlLiteral(`^(?:${value})$`);
      if (this.isJsonArrayField(field)) {
        return `arrayExists(x -> match(toString(x), ${pattern}), ${this.columnForField(field)})`;
      }
      return `match(toString(${this.columnForField(field)}), ${pattern})`;
    }
    }
    throw chError(`query ${op}`);
  }

  projectionFromQuery (query) {
    const wanted = new Set(['id']);
    let wantAll = false;
    if (query._source !== false) {
      for (const field of DEFAULT_FIELDS) { wanted.add(field); }
    }
    if (query.fields === '*') { wantAll = true; }
    const fields = Array.isArray(query.fields) ? query.fields : (query.fields === '*' ? [] : query.fields);
    if (Array.isArray(fields)) {
      for (const item of fields) {
        if (typeof item === 'string') {
          if (item === '*') { wantAll = true; } else { wanted.add(item); }
        } else if (item?.field) {
          if (item.field === '*') { wantAll = true; } else { wanted.add(item.field); }
        }
      }
    }
    if (query._source === true) { wantAll = true; }
    if (Array.isArray(query._source)) {
      for (const field of query._source) {
        if (field === '*') { wantAll = true; } else { wanted.add(field); }
      }
    }
    if (Array.isArray(query.docvalue_fields)) {
      for (const item of query.docvalue_fields) {
        if (typeof item === 'string') { wanted.add(item); } else if (item?.field) { wanted.add(item.field); }
      }
    }
    const projection = [...wanted].filter(field => field !== '_source' && field !== '*');
    projection.wantAll = wantAll;
    return projection;
  }

  translateSort (sort) {
    const order = [];
    if (sort) {
      const sorts = Array.isArray(sort) ? sort : [sort];
      for (const item of sorts) {
        if (item === '_doc') { continue; }
        const field = Object.keys(item)[0];
        if (field === '_doc') { continue; }
        const direction = String(item[field]?.order || item[field] || 'asc').toUpperCase() === 'DESC' ? 'DESC' : 'ASC';
        order.push(`${this.columnForField(field)} ${direction}`);
      }
    }
    if (order.length === 0) { order.push(`${this.lastPacketCol()} DESC`); }
    order.push(`${quoteIdent(this.prefix + this.table)}.${quoteIdent('_id')} ${order[0].includes(' DESC') ? 'DESC' : 'ASC'}`);
    return order.join(', ');
  }

  translateQuery (esQuery, opts = {}) {
    const query = esQuery || {};
    const projection = this.projectionFromQuery(query);
    const select = projection.map(field => this.selectExpr(field));

    const where = this.#whereOf(query.query || { match_all: {} }) + (opts.timeClause || '');
    const order = this.translateSort(query.sort);
    const size = Math.max(0, Number(opts.size ?? query.size ?? 10) || 0);
    const from = Math.max(0, Number(opts.from ?? query.from ?? 0) || 0);
    if (from > 10000 && !opts.keyset && !opts.offsetPaging) { throw chError('from pagination beyond 10000'); }
    let keyset = '';
    if (opts.searchAfter) {
      const idCol = `${quoteIdent(this.prefix + this.table)}.${quoteIdent('_id')}`;
      keyset = ` AND (${this.lastPacketCol()}, ${idCol}) ${opts.searchAfter.asc ? '>' : '<'} (${sqlLiteral(opts.searchAfter.lastPacket, 'lastPacket')}, ${sqlLiteral(opts.searchAfter.id)})`;
    }
    if (opts.keyset && !projection.includes('lastPacket')) {
      // keyset pagination reads searchAfter.lastPacket from the row
      projection.push('lastPacket');
      select.push(this.selectExpr('lastPacket'));
    }
    if (projection.wantAll) {
      select.push(`toJSONString(fields) AS \`__fields_json__\``);
    }
    // A search gets its total from a count() beside it: exact_rows_before_limit reads every match in
    // order instead of stopping at the LIMIT. Keyset paging still uses it for its first page.
    const settings = size > 0 && opts.keyset && !opts.searchAfter ? ' SETTINGS exact_rows_before_limit = 1' : '';
    const sql = `SELECT ${select.join(', ')}, formatDateTime(${quoteIdent(this.prefix + this.table)}.lastPacket, '%y%m%d') AS \`_dayIndex\` FROM ${this.tableName()} WHERE (${where})${keyset} ORDER BY ${order} LIMIT ${size}${from ? ` OFFSET ${from}` : ''}${settings}`;
    return { sql, projection, where, size };
  }

  metricExpression (agg) {
    const op = ['sum', 'min', 'max', 'avg', 'cardinality', 'value_count', 'percentiles'].find(o => agg[o]);
    if (!op) { throw chError(`aggregation ${Object.keys(agg).join(',')}`); }
    const field = agg[op].field;
    const col = this.columnForField(field);
    // one percentile (the viewer asks for one at a time), a t-digest like ES's,
    // answered as a single value rather than ES's values map
    if (op === 'percentiles') {
      const percents = agg.percentiles.percents;
      if (!Array.isArray(percents) || percents.length !== 1 || !(percents[0] >= 0 && percents[0] <= 100)) { throw chError('percentiles: one percent'); }
      const level = Number(percents[0]) / 100;
      return `ifNotFinite(quantileTDigest${this.isJsonArrayField(field) ? 'Array' : ''}(${level})(${col}), 0)`;
    }
    // an array column holds many values per row; aggregate the values, as ES
    // does, not the arrays
    if (this.isJsonArrayField(field)) {
      if (op === 'cardinality') { return `uniqExactArray(${col})`; }
      if (op === 'value_count') { return `sum(length(${col}))`; }
      return op === 'sum' ? `sumArray(${col})` : `${op}ArrayOrNull(${col})`;
    }
    if (op === 'cardinality') { return `uniqExact(${col})`; }
    if (op === 'value_count') { return `count(${col})`; }
    if (op === 'sum') { return `sum(${col})`; }
    // min, max and avg of no values are null like ES, not 0
    return DATE_FIELDS.has(field) ? `toUnixTimestamp64Milli(${op}OrNull(${col}))` : `${op}OrNull(${col})`;
  }

  // ES answers null for these with no values
  static NULLABLE_METRICS = ['min', 'max', 'avg'];

  isMetricAgg (agg) {
    return !!(agg.sum || agg.min || agg.max || agg.avg || agg.cardinality || agg.value_count || agg.percentiles);
  }

  async translateAggs (aggs, where, budget = { buckets: 0 }) {
    if (!aggs) { return undefined; }
    const aggregations = {};
    const entries = Object.entries(aggs);

    // ES computes all aggs in one pass; batch all top-level pure-metric aggs
    // into a single scan instead of one query each.
    const metricEntries = entries.filter(([, agg]) => this.isMetricAgg(agg));
    const otherEntries = entries.filter(([, agg]) => !this.isMetricAgg(agg));

    const work = otherEntries.map(async ([aggName, agg]) => {
      aggregations[aggName] = await this.runAgg(agg, where, budget);
    });
    if (metricEntries.length) {
      const select = metricEntries.map(([aggName, agg]) => `${this.metricExpression(agg)} AS ${quoteIdent(aggName)}`).join(', ');
      work.push(this.query(`SELECT ${select} FROM ${this.tableName()} WHERE ${where}`).then((result) => {
        const row = result.data?.[0] || {};
        for (const [aggName, agg] of metricEntries) {
          const nullable = DbCHImpl.NULLABLE_METRICS.some(op => agg[op]);
          aggregations[aggName] = { value: row[aggName] ?? (nullable ? null : 0) };
        }
      }));
    }
    await Promise.all(work);
    return aggregations;
  }

  async runAgg (agg, where, budget) {
    if (agg.terms) { return this.runTermsAgg(agg, where, budget); }
    if (agg.histogram && this.isNumericHistogram(agg.histogram)) { return this.runNumericHistogramAgg(agg, where, budget); }
    if (agg.histogram || agg.date_histogram) { return this.runHistogramAgg(agg, where, budget); }
    if (agg.filter) { return this.runFilterAgg(agg, where, budget); }
    if (this.isMetricAgg(agg)) {
      const expr = this.metricExpression(agg);
      const result = await this.query(`SELECT ${expr} AS value FROM ${this.tableName()} WHERE ${where}`);
      const nullable = DbCHImpl.NULLABLE_METRICS.some(op => agg[op]);
      return { value: result.data?.[0]?.value ?? (nullable ? null : 0) };
    }
    throw chError(`aggregation ${Object.keys(agg).join(',')}`);
  }

  // One bucket: the rows that also match the filter's clause, with its
  // sub-aggs beside its doc_count like ES
  async runFilterAgg (agg, where, budget) {
    addBuckets(budget, 1);
    const filterWhere = `(${where}) AND (${this.translateClause(agg.filter)})`;
    const [count, subs] = await Promise.all([
      this.query(`SELECT count() AS doc_count FROM ${this.tableName()} WHERE ${filterWhere}`),
      this.translateAggs(agg.aggregations || agg.aggs, filterWhere, budget)
    ]);
    return { doc_count: Number(count.data?.[0]?.doc_count ?? 0), ...subs };
  }

  async runTermsAgg (agg, where, budget) {
    const terms = agg.terms;
    let keyExpr;
    let field = terms.field;
    let bucketWhereFn = null;
    if (terms.script) {
      // Painless quotes vary by caller; normalize before matching
      const src = (terms.script.source || '').replace(/"/g, "'");
      // Painless script for 'ip' summary: union of source.ip and destination.ip
      if (src.includes("doc['source.ip']") && src.includes("doc['destination.ip']") && !src.includes('_')) {
        const sCol = this.columnForField('source.ip');
        const dCol = this.columnForField('destination.ip');
        // a session with one address on both sides counts once, as ES does:
        // its destination is blanked, and a blank key is no bucket (cheaper
        // than arrayDistinct)
        keyExpr = `arrayJoin([${sCol}, if(${dCol} = ${sCol}, '', ${dCol})])`;
        bucketWhereFn = (key) => {
          const lit = sqlLiteral(key, 'source.ip');
          return `(${sCol} = ${lit} OR ${dCol} = ${lit})`;
        };
      // Painless script for 'ip.dst:port'. Two variants exist: sessionsList
      // joins with '_'; spigraphhierarchy joins IPv4 with ':' and IPv6 with
      // '.' (an IPv4 address contains '.', an IPv6 address doesn't).
      } else if (src.includes("doc['destination.ip']") && src.includes("doc['destination.port']")) {
        const ipCol = this.columnForField('destination.ip');
        const portCol = this.columnForField('destination.port');
        const sepExpr = src.includes("'_'") ? "'_'" : `if(position(${ipCol}, '.') > 0, ':', '.')`;
        keyExpr = `concat(${ipCol}, ${sepExpr}, toString(${portCol}))`;
        bucketWhereFn = (key) => {
          const str = String(key);
          // Split at the final separator: '_' when present; otherwise ':'
          // beats '.' only when it comes later (IPv4 'a.b.c.d:port' vs IPv6
          // 'a::b.port', where the address itself contains the other char).
          const idx = str.includes('_') ? str.lastIndexOf('_') : Math.max(str.lastIndexOf(':'), str.lastIndexOf('.'));
          if (idx < 1) { return '0'; }
          const ip = str.slice(0, idx);
          const port = str.slice(idx + 1);
          return `(${ipCol} = ${sqlLiteral(ip, 'destination.ip')} AND ${portCol} = ${sqlLiteral(Number(port), 'destination.port')})`;
        };
      } else {
        throw chError('script terms aggregation');
      }
    } else {
      // ES rejects terms aggs on text fields; match that instead of aggregating tokens
      if (['textfield', 'lotextfield', 'uptextfield'].includes(this.fieldsMap()[field]?.type)) {
        throw new Error(`Fielddata is disabled on text field [${field}]`);
      }
      const baseCol = this.columnForField(field);
      // arrayDistinct matches ES semantics: a doc counts once per bucket even
      // if the value repeats within its array.
      keyExpr = this.isJsonArrayField(field) ? this.listKeyExpr(field) : baseCol;
    }

    // ES include, a list of values: only those are buckets (a field's own IN
    // predicate, which normalizes an address like its ip queries; a script's
    // or an array field's keys after they are made). A pattern isn't done.
    let includeHaving = '';
    if (Array.isArray(terms.include)) {
      if (field && !terms.script && !this.isJsonArrayField(field)) {
        where = `(${where}) AND (${this.predicateForFieldValue(field, 'IN', terms.include)})`;
      } else {
        includeHaving = terms.include.length ? ` AND key IN (${terms.include.map(v => sqlLiteral(v, field)).join(', ')})` : ' AND 0';
      }
    } else if (terms.include !== undefined) {
      throw chError('terms include pattern');
    }

    // Split sub-aggs: metrics fold into the bucket GROUP BY, histograms and
    // terms of listed values run as one grouped query for ALL buckets;
    // anything else falls back to per-bucket.
    const subAggs = agg.aggregations || agg.aggs || {};
    const metricSubs = []; const histoSubs = []; const listedSubs = []; const groupedSubs = []; const otherSubs = [];
    for (const [subName, subAgg] of Object.entries(subAggs)) {
      if (this.isMetricAgg(subAgg)) { metricSubs.push([subName, subAgg]); } else if (subAgg.histogram || subAgg.date_histogram) { histoSubs.push([subName, subAgg]); } else if (this.isListedTermsSub(subAgg)) { listedSubs.push([subName, subAgg]); } else if (this.isGroupedTermsSub(subAgg)) { groupedSubs.push([subName, subAgg]); } else { otherSubs.push([subName, subAgg]); }
    }
    const metricSelect = metricSubs.map(([subName, subAgg]) => `${this.metricExpression(subAgg)} AS ${quoteIdent(subName)}`);

    const size = Math.min(Math.max(1, Math.floor(Number(terms.size) || 10)), bucketLimit(budget));
    // ES tie-breaks equal counts by key; for ip-typed fields the key order is
    // the IP's binary value, not its string form
    const tieExpr = (!terms.script && field && this.isIpField(field)) ? 'toIPv6OrNull(key)' : 'key';
    const orderBy = termsOrderBy(terms.order, (orderKey) => {
      if (orderKey === '_key') { return tieExpr; }
      if (orderKey !== '_count' && metricSubs.some(([subName]) => subName === metricOrderName(orderKey))) { return quoteIdent(metricOrderName(orderKey)); }
      return 'doc_count';
    });
    const select = [`${keyExpr} AS key`, 'count() AS doc_count', ...metricSelect].join(', ');
    // Like ES, rows without the field aren't a bucket: HAVING drops their
    // null/empty key before the LIMIT (so it can't take a top N slot) and
    // keeps them out of the totals behind sum_other_doc_count
    const result = await this.query(`SELECT ${select} FROM ${this.tableName()} WHERE ${where} GROUP BY key WITH TOTALS HAVING isNotNull(key) AND toString(key) != ''${includeHaving} ORDER BY ${orderBy}, ${tieExpr} ASC LIMIT ${size}`);
    const rows = result.data || [];
    const totalDocCount = Number(result.totals?.doc_count ?? 0);
    const buckets = rows
      .map(row => {
        const bucket = { key: row.key, doc_count: Number(row.doc_count) };
        for (const [subName] of metricSubs) { bucket[subName] = { value: row[subName] ?? 0 }; }
        return bucket;
      });
    const returnedSum = buckets.reduce((s, b) => s + b.doc_count, 0);
    const sumOther = Math.max(0, totalDocCount - returnedSum);
    // reserve one bucket per sub-agg query so an over budget fan-out fails before querying
    addBuckets(budget, buckets.length * (1 + otherSubs.length));

    await Promise.all([
      ...histoSubs.map(([subName, subAgg]) =>
        this.runTermsHistogramSub(buckets, keyExpr, bucketWhereFn, field, subName, subAgg, where, budget)),
      ...listedSubs.map(([subName, subAgg]) =>
        this.runTermsListedSub(buckets, keyExpr, bucketWhereFn, field, subName, subAgg, where, budget)),
      ...groupedSubs.map(([subName, subAgg]) =>
        this.runTermsGroupedSub(buckets.map(bucket => ({ bucket, keys: [bucket.key] })), [{ keyExpr, bucketWhereFn, field }], subName, subAgg, where, budget)),
      otherSubs.length === 0
        ? undefined
        : async.eachLimit(buckets, BUCKET_QUERY_CONCURRENCY, async (bucket) => {
          const filter = bucketWhereFn ? bucketWhereFn(bucket.key) : this.predicateForFieldValue(field, '=', bucket.key);
          const bucketWhere = `(${where}) AND (${filter})`;
          for (const [subName, subAgg] of otherSubs) {
            budget.buckets--;
            bucket[subName] = await this.runAgg(subAgg, bucketWhere, budget);
          }
        })
    ]);

    // last, the sub-aggs above find their bucket by the value
    for (const bucket of buckets) { Object.assign(bucket, bucketKey(field, bucket.key)); }
    return { doc_count_error_upper_bound: 0, sum_other_doc_count: sumOther, buckets };
  }

  // Histogram sub-agg under a terms agg (e.g. SPIGraph): one grouped query for
  // all buckets instead of one query per bucket.
  async runTermsHistogramSub (buckets, keyExpr, bucketWhereFn, field, subName, subAgg, where, budget) {
    for (const bucket of buckets) { bucket[subName] = { buckets: [] }; }
    if (buckets.length === 0) { return; }

    const histo = subAgg.histogram || subAgg.date_histogram;
    const intervalMs = typeof histo.interval === 'number' ? histo.interval : this.intervalToMs(histo.fixed_interval || histo.calendar_interval || histo.interval);
    const intervalSeconds = Math.max(1, Math.floor(intervalMs / 1000));
    const hfield = histo.field === '@timestamp' ? 'timestamp' : histo.field;
    const slotExpr = `toUnixTimestamp(${this.histogramKeyExpr(this.columnForField(hfield), intervalSeconds, histo.offset)}) * 1000`;

    const keyFilter = this.bucketsKeyFilter(buckets, bucketWhereFn, field);

    const subSubs = subAgg.aggregations || subAgg.aggs || {};
    const metricSelect = Object.entries(subSubs).map(([subSubName, a]) => `${this.metricExpression(a)} AS ${quoteIdent(subSubName)}`);
    const select = [`${keyExpr} AS key`, `${slotExpr} AS slot`, 'count() AS doc_count', ...metricSelect].join(', ');
    const rows = (await this.query(`SELECT ${select} FROM ${this.tableName()} WHERE (${where}) AND ${keyFilter} GROUP BY key, slot ORDER BY slot ASC LIMIT ${bucketLimit(budget)}`)).data || [];
    addBuckets(budget, rows.length);

    const byKey = new Map(buckets.map(b => [String(b.key), b]));
    for (const row of rows) {
      const bucket = byKey.get(String(row.key));
      if (!bucket) { continue; }
      const hb = { key: Number(row.slot), doc_count: Number(row.doc_count) };
      for (const subSubName of Object.keys(subSubs)) { hb[subSubName] = { value: row[subSubName] ?? 0 }; }
      bucket[subName].buckets.push(hb);
    }
  }

  // The rows in any of a terms agg's buckets
  bucketsKeyFilter (buckets, bucketWhereFn, field) {
    const keys = buckets.map(b => b.key);
    // an address key is the stored text, which needs no normalizing to find its own rows
    if (!bucketWhereFn && this.isIpField(field) && !this.isJsonArrayField(field)) { return this.basicPredicate(field, 'IN', keys); }
    return bucketWhereFn
      ? '(' + keys.map(key => bucketWhereFn(key)).join(' OR ') + ')'
      : this.predicateForFieldValue(field, 'IN', keys);
  }

  // A terms sub-agg that lists its values (include) and has room for them all,
  // over a field with one value a session and with metric sub-aggs only: the
  // summary's Top IPs counting each source's sessions by destination
  isListedTermsSub (subAgg) {
    const terms = subAgg.terms;
    if (!terms || terms.script || !terms.field || !Array.isArray(terms.include)) { return false; }
    if (!(Number(terms.size) >= terms.include.length)) { return false; }
    if (this.isJsonArrayField(terms.field) || this.fieldsMap()[terms.field]?.type?.endsWith('textfield')) { return false; }
    return Object.values(subAgg.aggregations || subAgg.aggs || {}).every(a => this.isMetricAgg(a) && !a.percentiles);
  }

  // Such a sub-agg under a terms agg: one grouped query for all buckets
  // instead of one query per bucket. Every listed value fits, so nothing is
  // left for sum_other_doc_count.
  async runTermsListedSub (buckets, keyExpr, bucketWhereFn, field, subName, subAgg, where, budget) {
    for (const bucket of buckets) { bucket[subName] = { doc_count_error_upper_bound: 0, sum_other_doc_count: 0, buckets: [] }; }
    const terms = subAgg.terms;
    if (buckets.length === 0 || terms.include.length === 0) { return; }

    const subSubs = subAgg.aggregations || subAgg.aggs || {};
    const metricSelect = Object.entries(subSubs).map(([subSubName, a]) => `${this.metricExpression(a)} AS ${quoteIdent(subSubName)}`);
    // ordered as runTermsAgg orders a terms agg of its own
    const tieExpr = this.isIpField(terms.field) ? 'toIPv6OrNull(subkey)' : 'subkey';
    const orderBy = termsOrderBy(terms.order, (orderKey) => {
      if (orderKey === '_key') { return tieExpr; }
      if (orderKey !== '_count' && Object.hasOwn(subSubs, metricOrderName(orderKey))) { return quoteIdent(metricOrderName(orderKey)); }
      return 'doc_count';
    });

    const select = [`${keyExpr} AS key`, `${this.columnForField(terms.field)} AS subkey`, 'count() AS doc_count', ...metricSelect].join(', ');
    const filter = `${this.bucketsKeyFilter(buckets, bucketWhereFn, field)} AND (${this.predicateForFieldValue(terms.field, 'IN', terms.include)})`;
    const rows = (await this.query(`SELECT ${select} FROM ${this.tableName()} WHERE (${where}) AND ${filter} GROUP BY key, subkey HAVING isNotNull(subkey) AND toString(subkey) != '' ORDER BY ${orderBy}, ${tieExpr} ASC LIMIT ${bucketLimit(budget)}`)).data || [];
    addBuckets(budget, rows.length);

    const byKey = new Map(buckets.map(b => [String(b.key), b]));
    for (const row of rows) {
      const bucket = byKey.get(String(row.key));
      if (!bucket) { continue; }
      const sb = { ...bucketKey(terms.field, row.subkey), doc_count: Number(row.doc_count) };
      for (const subSubName of Object.keys(subSubs)) { sb[subSubName] = { value: row[subSubName] ?? 0 }; }
      bucket[subName].buckets.push(sb);
    }
  }

  // A terms sub-agg that one grouped query can answer for every bucket above
  // it: top values of a field, with metrics or more such sub-aggs beside them
  isGroupedTermsSub (subAgg) {
    const terms = subAgg.terms;
    if (!terms || terms.script || !terms.field || terms.include !== undefined || DATE_FIELDS.has(terms.field)) { return false; }
    if (this.fieldsMap()[terms.field]?.type?.endsWith('textfield')) { return false; }
    return Object.values(subAgg.aggregations || subAgg.aggs || {}).every(a => this.isMetricAgg(a) || this.isGroupedTermsSub(a));
  }

  // Such a sub-agg under one or more levels of terms aggs: each level is one
  // query grouped by the keys above it too, keeping the top of each, instead
  // of one query per bucket. parents are the buckets above with their keys,
  // levels how each of those keys is made.
  async runTermsGroupedSub (parents, levels, subName, subAgg, where, budget) {
    for (const { bucket } of parents) { bucket[subName] = { doc_count_error_upper_bound: 0, sum_other_doc_count: 0, buckets: [] }; }
    if (parents.length === 0) { return; }

    const terms = subAgg.terms;
    const metricSubs = []; const termsSubs = [];
    for (const [aggName, a] of Object.entries(subAgg.aggregations || subAgg.aggs || {})) { (this.isMetricAgg(a) ? metricSubs : termsSubs).push([aggName, a]); }
    const baseCol = this.columnForField(terms.field);
    const keyExpr = this.isJsonArrayField(terms.field) ? this.listKeyExpr(terms.field) : baseCol;

    // ordered as runTermsAgg orders a terms agg of its own
    const tieExpr = this.isIpField(terms.field) ? 'toIPv6OrNull(subkey)' : 'subkey';
    const orderBy = termsOrderBy(terms.order, (orderKey) => {
      if (orderKey === '_key') { return tieExpr; }
      if (orderKey !== '_count' && metricSubs.some(([aggName]) => aggName === metricOrderName(orderKey))) { return quoteIdent(metricOrderName(orderKey)); }
      return 'doc_count';
    });

    const upper = levels.map((level, i) => `k${i}`);
    const select = [
      ...levels.map((level, i) => `${level.keyExpr} AS k${i}`), `${keyExpr} AS subkey`, 'count() AS doc_count',
      ...metricSubs.map(([aggName, a]) => `${this.metricExpression(a)} AS ${quoteIdent(aggName)}`)
    ].join(', ');
    // the rows with a wanted key at every level, then only the wanted keys: an
    // array's other values, and pairs of keys that aren't one bucket, go
    const filter = levels.map((level, i) => {
      const keys = [...new Set(parents.map(p => p.keys[i]))].map(key => ({ key }));
      return `(${this.bucketsKeyFilter(keys, level.bucketWhereFn, level.field)})`;
    }).join(' AND ');
    const literals = parents.map(p => `(${p.keys.map((key, i) => sqlLiteral(key, levels[i].field)).join(', ')})`);
    const wanted = `(${upper.join(', ')}) IN (${literals.join(', ')})`;
    const size = Math.min(Math.max(1, Math.floor(Number(terms.size) || 10)), bucketLimit(budget));
    const grouped = `SELECT ${select} FROM ${this.tableName()} WHERE (${where}) AND ${filter} GROUP BY ${upper.join(', ')}, subkey HAVING ${wanted} AND isNotNull(subkey) AND toString(subkey) != ''`;
    const rows = (await this.query(`SELECT *, sum(doc_count) OVER (PARTITION BY ${upper.join(', ')}) AS level_total FROM (${grouped}) ORDER BY ${orderBy}, ${tieExpr} ASC LIMIT ${size} BY ${upper.join(', ')} LIMIT ${bucketLimit(budget)} SETTINGS max_bytes_before_external_group_by = ${GROUPED_MEMORY_BYTES}, max_bytes_before_external_sort = ${GROUPED_MEMORY_BYTES}`)).data || [];
    addBuckets(budget, rows.length);

    const byKeys = new Map(parents.map(p => [JSON.stringify(p.keys.map(String)), p]));
    const made = [];
    for (const row of rows) {
      const above = byKeys.get(JSON.stringify(upper.map(k => String(row[k]))));
      if (!above) { continue; }
      const sub = above.bucket[subName];
      const sb = { key: row.subkey, doc_count: Number(row.doc_count) };
      for (const [aggName] of metricSubs) { sb[aggName] = { value: row[aggName] ?? 0 }; }
      if (!sub.buckets.length) { sub.sum_other_doc_count = Number(row.level_total); }
      sub.sum_other_doc_count -= sb.doc_count;
      sub.buckets.push(sb);
      made.push({ bucket: sb, keys: [...above.keys, row.subkey] });
    }

    const below = [...levels, { keyExpr, field: terms.field }];
    await Promise.all(termsSubs.map(([aggName, a]) => this.runTermsGroupedSub(made, below, aggName, a, where, budget)));
    // last, the level below finds its bucket by the value
    for (const { bucket } of made) { Object.assign(bucket, bucketKey(terms.field, bucket.key)); }
  }

  // The start of the interval a time column falls in, the buckets starting
  // offsetMs (an ES histogram offset, whole seconds) after the multiples
  histogramKeyExpr (column, intervalSeconds, offsetMs) {
    const offsetSeconds = Math.floor((Number(offsetMs) || 0) / 1000);
    if (!offsetSeconds) { return `toStartOfInterval(${column}, INTERVAL ${intervalSeconds} second)`; }
    return `(toStartOfInterval(${column} - INTERVAL ${offsetSeconds} second, INTERVAL ${intervalSeconds} second) + INTERVAL ${offsetSeconds} second)`;
  }

  // A date histogram's field, interval and ES offset (buckets start that many ms after the interval's multiples)
  #histogramParams (agg) {
    const histo = agg.histogram || agg.date_histogram;
    const intervalMs = typeof histo.interval === 'number' ? histo.interval : this.intervalToMs(histo.fixed_interval || histo.calendar_interval || histo.interval);
    return {
      histo,
      intervalMs,
      intervalSeconds: Math.max(1, Math.floor(intervalMs / 1000)),
      field: histo.field === '@timestamp' ? 'timestamp' : histo.field,
      offsetMs: Math.floor(Number(histo.offset) || 0)
    };
  }

  // The bucket key, doc_count and metric sub-aggs of a date histogram
  #histogramSelect (agg, field, intervalSeconds, offsetMs) {
    const keyExpr = this.histogramKeyExpr(this.columnForField(field), intervalSeconds, offsetMs);
    const metricSelect = Object.entries(agg.aggregations || agg.aggs || {}).map(([subName, subAgg]) => `${this.metricExpression(subAgg)} AS ${quoteIdent(subName)}`);
    return [`toUnixTimestamp(${keyExpr}) * 1000 AS key`, 'count() AS doc_count', ...metricSelect].join(', ');
  }

  async runHistogramAgg (agg, where, budget) {
    const { histo, intervalMs, intervalSeconds, field, offsetMs } = this.#histogramParams(agg);
    if (histo.field === 'packetRange') {
      // ES packetRange is a date_range field (firstPacket..lastPacket); a
      // histogram over it counts the session in EVERY interval it spans.
      // Emit one bucket index per spanned interval via arrayJoin(range()).
      // Clamp the start so a missing firstPacket can't explode the range.
      const fp = `toUnixTimestamp64Milli(${quoteIdent(this.prefix + this.table)}.firstPacket)`;
      const lp = `toUnixTimestamp64Milli(${this.lastPacketCol()})`;
      const endSlot = `intDiv(${lp} - ${offsetMs}, ${intervalMs})`;
      const startSlot = `greatest(least(intDiv(${fp} - ${offsetMs}, ${intervalMs}), ${endSlot}), ${endSlot} - 2000000)`;
      const spanKeyExpr = `arrayJoin(range(toUInt64(${startSlot}), toUInt64(${endSlot} + 1))) * ${intervalMs} + ${offsetMs}`;
      const subAggsSpan = agg.aggregations || agg.aggs || {};
      const metricSelectSpan = Object.entries(subAggsSpan).map(([subName, subAgg]) => `${this.metricExpression(subAgg)} AS ${quoteIdent(subName)}`);
      const spanSelect = [`${spanKeyExpr} AS key`, 'count() AS doc_count', ...metricSelectSpan].join(', ');
      const spanRows = (await this.query(`SELECT ${spanSelect} FROM ${this.tableName()} WHERE ${where} GROUP BY key ORDER BY key ASC LIMIT ${bucketLimit(budget)}`)).data || [];
      addBuckets(budget, spanRows.length);
      return {
        buckets: spanRows.map(row => {
          const bucket = { key: Number(row.key), doc_count: Number(row.doc_count) };
          for (const subName of Object.keys(subAggsSpan)) { bucket[subName] = { value: row[subName] ?? 0 }; }
          return bucket;
        })
      };
    }
    const select = this.#histogramSelect(agg, field, intervalSeconds, offsetMs);
    const rows = (await this.query(`SELECT ${select} FROM ${this.tableName()} WHERE ${where} GROUP BY key ORDER BY key ASC LIMIT ${bucketLimit(budget)}`)).data || [];
    addBuckets(budget, rows.length);
    const subNames = Object.keys(agg.aggregations || agg.aggs || {});
    return { buckets: rows.map(row => histogramBucket(row, subNames)) };
  }

  // An ES histogram over a numeric field (the summary's bucketInterval ranges)
  // rather than over time. The viewer's time graphs are date_histogram aggs,
  // so a histogram is numeric unless it is on a date field, packetRange or
  // @timestamp
  isNumericHistogram (histo) {
    const field = histo.field;
    if (!field || field === 'packetRange' || field === '@timestamp' || DATE_FIELDS.has(field)) { return false; }
    return this.fieldsMap()[field]?.type !== 'date';
  }

  // Fixed width ranges of a numeric field, like ES: a bucket's key is the
  // range's floor, a row without the field isn't a bucket, an array column
  // counts a row once per range its values fall in, and the buckets come
  // back in the requested order (_key, _count or a metric sub-agg) with no
  // size. Only populated buckets are returned (ES min_doc_count: 1, which
  // is what the summary asks for). Metric sub-aggs fold into the GROUP BY,
  // any other sub-agg (the summary's split terms) runs once per bucket.
  async runNumericHistogramAgg (agg, where, budget) {
    const histo = agg.histogram;
    const field = histo.field;
    const interval = Number(histo.interval);
    if (!(interval > 0)) { throw chError(`histogram interval ${histo.interval}`); }
    const col = this.columnForField(field);
    // floor, not intDiv: ES rounds a negative value down to the range below it
    const rangeOf = (x) => `toInt64(floor(toFloat64(${x}) / ${interval})) * ${interval}`;
    const keyExpr = this.isJsonArrayField(field)
      ? `arrayJoin(arrayDistinct(arrayMap(x -> ${rangeOf('x')}, ${col})))`
      : rangeOf(col);

    const subAggs = agg.aggregations || agg.aggs || {};
    const metricSubs = []; const otherSubs = [];
    for (const [subName, subAgg] of Object.entries(subAggs)) {
      (this.isMetricAgg(subAgg) ? metricSubs : otherSubs).push([subName, subAgg]);
    }
    const metricSelect = metricSubs.map(([subName, subAgg]) => `${this.metricExpression(subAgg)} AS ${quoteIdent(subName)}`);

    // one order or a list (a metric, then its ties by count), as terms
    const orderBy = termsOrderBy(histo.order, (orderKey) => {
      if (orderKey === '_count') { return 'doc_count'; }
      if (orderKey !== '_key' && metricSubs.some(([subName]) => subName === metricOrderName(orderKey))) { return quoteIdent(metricOrderName(orderKey)); }
      return 'key';
    }, ['_key', 'ASC']);

    // a row without the field isn't a bucket: the exists predicate keeps a
    // default valued column out, isNotNull a Nullable one
    const present = this.translateClause({ exists: { field } });
    const select = [`${keyExpr} AS key`, 'count() AS doc_count', ...metricSelect].join(', ');
    const rows = (await this.query(`SELECT ${select} FROM ${this.tableName()} WHERE (${where}) AND (${present}) GROUP BY key HAVING isNotNull(key) ORDER BY ${orderBy}, key ASC LIMIT ${bucketLimit(budget)}`)).data || [];
    const buckets = rows.map(row => {
      const bucket = { key: Number(row.key), doc_count: Number(row.doc_count) };
      for (const [subName] of metricSubs) { bucket[subName] = { value: row[subName] ?? 0 }; }
      return bucket;
    });

    // reserve one bucket per sub-agg query so an over budget fan-out fails before querying
    addBuckets(budget, buckets.length * (1 + otherSubs.length));
    if (otherSubs.length) {
      await async.eachLimit(buckets, BUCKET_QUERY_CONCURRENCY, async (bucket) => {
        const inRange = this.rangePredicate(field, [['>=', bucket.key], ['<', bucket.key + interval]]);
        const bucketWhere = `(${where}) AND (${inRange})`;
        for (const [subName, subAgg] of otherSubs) {
          budget.buckets--;
          bucket[subName] = await this.runAgg(subAgg, bucketWhere, budget);
        }
      });
    }
    return { buckets };
  }

  intervalToMs (interval) {
    if (typeof interval === 'number') { return interval; }
    const match = String(interval).match(/^(\d+)(ms|s|m|h|d|w)?$/);
    if (!match) { throw chError(`histogram interval ${interval}`); }
    const value = Number(match[1]);
    const unit = match[2] || 'ms';
    return value * ({ ms: 1, s: 1000, m: 60000, h: 3600000, d: 86400000, w: 604800000 }[unit]);
  }

  tableName () {
    return `${quoteIdent(this.database)}.${quoteIdent(this.prefix + this.table)}`;
  }

  // Table-qualified lastPacket: SELECT projections alias `lastPacket` to a
  // formatted string, which would otherwise shadow the raw column in WHERE
  // and ORDER BY of the same query.
  lastPacketCol () {
    return `${quoteIdent(this.prefix + this.table)}.${quoteIdent('lastPacket')}`;
  }

  // SQL clause (starting with " AND ...") constraining lastPacket to the
  // index's time range; '' when the range can't be determined. Mutations
  // (UPDATE/DELETE) have no projections, so they use the bare column name.
  timeClauseFromIndex (index, { qualify = true } = {}) {
    const env = timeEnvelopeFromIndex(index);
    if (!env) { return ''; }
    const col = qualify ? this.lastPacketCol() : quoteIdent('lastPacket');
    return ` AND ${col} >= fromUnixTimestamp64Milli(${env[0]}) AND ${col} < fromUnixTimestamp64Milli(${env[1]})`;
  }

  async getSession (id, options = {}) {
    const query = { query: { ids: { values: [id] } }, _source: options._source, fields: options.fields || ['*'], size: 1 };
    const result = await this.searchSessions(null, query, options);
    return result.hits.hits[0];
  }

  // Runs fn with options.cancelId as the query tag, so every query it makes can be cancelled together
  #tagged (options, fn) {
    return options?.cancelId ? queryTag.run(String(options.cancelId), fn) : fn();
  }

  // How many sessions match: a page's widgets ask for the same one at about the same time, so a user's requests
  // share one that is still running. One that failed or was cancelled for another request is run again
  #counts = new Map();
  async #sharedCount (where) {
    const run = async () => Number((await this.query(`SELECT count() AS count FROM ${this.tableName()} WHERE ${where}`)).data?.[0]?.count ?? 0);
    const key = `${this.requestUser() ?? ''} ${where}`;
    const shared = this.#counts.get(key);
    if (shared) {
      try { return await shared; } catch { return run(); }
    }
    const count = run();
    this.#counts.set(key, count);
    const drop = () => { if (this.#counts.get(key) === count) { this.#counts.delete(key); } };
    count.then(drop, drop);
    return count;
  }

  async searchSessions (index, query, options = {}) {
    const split = splitPercentiles(query);
    return split.join(await this.#tagged(options, () => this.#searchSessions(index, split.query, options)));
  }

  // A search's own time graph, whose buckets hold every match once: they add up to the total
  #timelineAgg (aggs) {
    return Object.keys(aggs ?? {}).find((aggName) => {
      const histo = aggs[aggName].histogram ?? aggs[aggName].date_histogram;
      return ['firstPacket', 'lastPacket'].includes(histo?.field) && !histo.order && (histo.min_doc_count ?? 0) <= 1;
    });
  }

  async #searchSessions (index, query, options) {
    await this.waitForSchema();
    const translated = this.translateQuery(query, { ...options, timeClause: this.timeClauseFromIndex(index) });
    const aggs = query.aggregations || query.aggs;
    const timeline = this.#timelineAgg(aggs);
    const [rowsResult, countResult, aggregations] = await Promise.all([
      translated.size === 0 ? { data: [] } : this.query(translated.sql),
      timeline || query.track_total_hits === false ? 0 : this.#sharedCount(translated.where),
      this.translateAggs(query.aggregations || query.aggs, translated.where)
    ]);
    const total = timeline ? aggregations[timeline].buckets.reduce((sum, b) => sum + b.doc_count, 0) : countResult;
    const hits = this.rowsToHits(rowsResult.data || [], translated.projection);
    this.attachSort(hits, query.sort);
    return { hits: { total, hits }, aggregations };
  }

  // Populate `sort` field on each hit so callers (e.g. multies merging
  // results from multiple clusters) can re-sort. Mirrors the ES response
  // shape where each hit carries an array of sort key values matching the
  // request's `sort` spec.
  attachSort (hits, sort) {
    if (!Array.isArray(sort) || sort.length === 0) { return; }
    const fields = sort.map((s) => Object.keys(s)[0]);
    for (const hit of hits) {
      const arr = [];
      for (const f of fields) {
        let v;
        if (hit.fields && hit.fields[f] !== undefined) {
          v = Array.isArray(hit.fields[f]) ? hit.fields[f][0] : hit.fields[f];
        } else if (f === '_id') {
          v = hit._id;
        } else {
          // Walk dotted path against _source as last resort.
          let cur = hit._source;
          for (const p of f.split('.')) {
            if (cur == null) { cur = undefined; break; }
            cur = cur[p];
          }
          v = Array.isArray(cur) ? cur[0] : cur;
        }
        if (v instanceof Date) { v = v.getTime(); }
        arr.push(v ?? null);
      }
      hit.sort = arr;
    }
  }

  // The rows the ES scroll iterator yields, honoring the caller's from, size and sort: a lastPacket sort pages
  // by keyset with the offset on the first page, any other sort pages by LIMIT/OFFSET
  async * searchSessionsIterator (index, query, options = {}) {
    await this.waitForSchema();
    let remaining = Number(query.size ?? 10000);
    const from = Math.max(0, Number(query.from ?? 0) || 0);
    const sorts = (Array.isArray(query.sort) ? query.sort : (query.sort ? [query.sort] : [])).filter(s => s !== '_doc' && Object.keys(s)[0] !== '_doc');
    const lastPacketSort = sorts.length === 0 || (sorts.length === 1 && sorts[0].lastPacket !== undefined);
    if ((from > 0 || !lastPacketSort) && from + remaining <= 10000) {
      yield await this.searchSessions(index, query, options);
      return;
    }
    const pageSize = Math.min(remaining || 2000, 2000);
    const timeClause = this.timeClauseFromIndex(index);
    let total;
    if (lastPacketSort) {
      const asc = String(sorts[0]?.lastPacket?.order ?? sorts[0]?.lastPacket ?? '').toLowerCase() === 'asc';
      let searchAfter;
      while (remaining > 0) {
        const q = { ...query, size: Math.min(pageSize, remaining), from: searchAfter ? 0 : from, sort: [{ lastPacket: { order: asc ? 'asc' : 'desc' } }] };
        const translated = this.translateQuery(q, { ...options, keyset: true, searchAfter, timeClause });
        const rowsResult = await this.query(translated.sql, { cancelId: options.cancelId });
        const rows = rowsResult.data || [];
        total ??= Number(rowsResult.rows_before_limit_at_least ?? rows.length);
        if (rows.length === 0) { break; }
        remaining -= rows.length;
        yield { hits: { total, hits: this.rowsToHits(rows, translated.projection) } };
        const last = rows[rows.length - 1];
        searchAfter = { lastPacket: last.lastPacket, id: last.id, asc };
        if (rows.length < pageSize) { break; }
      }
      return;
    }
    let offset = from;
    while (remaining > 0) {
      const q = { ...query, size: Math.min(pageSize, remaining), from: offset };
      const translated = this.translateQuery(q, { ...options, offsetPaging: true, timeClause });
      const [rowsResult, countResult] = await Promise.all([
        this.query(translated.sql, { cancelId: options.cancelId }),
        total === undefined ? this.query(`SELECT count() AS count FROM ${this.tableName()} WHERE ${translated.where}`, { cancelId: options.cancelId }) : undefined
      ]);
      total ??= Number(countResult.data?.[0]?.count ?? 0);
      const rows = rowsResult.data || [];
      if (rows.length === 0) { break; }
      remaining -= rows.length;
      offset += rows.length;
      yield { hits: { total, hits: this.rowsToHits(rows, translated.projection) } };
      if (rows.length < pageSize) { break; }
    }
  }

  // spigraph's msearch is one search per top value of a field, run as a single GROUP BY
  // scan when the searches allow it, otherwise each search on its own a few at a time
  async msearchSessions (index, queries, options = {}) {
    const splits = queries.map(query => splitPercentiles(typeof query === 'string' ? JSON.parse(query) : query));
    const parsed = splits.map(split => split.query);
    const batch = this.#termBatch(parsed);
    const responses = batch
      ? await this.#tagged(options, () => this.#batchedSearch(index, batch.query, batch))
      : await async.mapLimit(parsed, MSEARCH_CONCURRENCY, async (query) => this.searchSessions(index, query, options));
    return { body: { responses: responses.map((response, i) => splits[i].join(response)) } };
  }

  // spigraph's ip.dst:port ends each query with an ip term and a port term: put them in one clause for termOf
  #joinPairs (queries) {
    const isPair = (query) => {
      const [ip, port] = (Array.isArray(query.query?.bool?.filter) ? query.query.bool.filter : []).slice(-2).map(c => Object.keys(c?.term ?? {}).join());
      return ip === 'destination.ip' && port === 'destination.port';
    };
    if (!queries.every(isPair)) { return queries; }
    return queries.map((query) => {
      const { filter } = query.query.bool;
      return { ...query, query: { ...query.query, bool: { ...query.query.bool, filter: [...filter.slice(0, -2), { bool: { filter: filter.slice(-2) } }] } } };
    });
  }

  // The field and values when the searches differ only in a last term filter on one field,
  // and their aggregations are ones a GROUP BY on the value answers the same way
  #termBatch (queries) {
    if (queries.length < 2 || queries.length > MAX_BATCH_VALUES) { return undefined; }
    queries = this.#joinPairs(queries);
    const filters = queries[0].query?.bool?.filter;
    if (!Array.isArray(filters) || filters.length === 0) { return undefined; }
    const last = filters.length - 1;
    const termOf = (query) => {
      const filter = query.query?.bool?.filter;
      const clause = Array.isArray(filter) && filter.length === filters.length ? filter[last] : undefined;
      if (clause === null || typeof clause !== 'object' || Object.keys(clause).length !== 1) { return undefined; }
      const term = clause.term;
      if (term !== null && typeof term === 'object' && Object.keys(term).length === 1) { return term; }
      // ip.dst:port's two terms, as one term of both
      const both = clause.bool?.filter ?? clause.bool?.must;
      if (!Array.isArray(both) || both.length !== 2 || Object.keys(clause.bool).length !== 1) { return undefined; }
      const [ip, port] = both.map(c => c?.term);
      if (!ip || !port || Object.keys(ip).join() !== 'destination.ip' || Object.keys(port).join() !== 'destination.port') { return undefined; }
      return { [PAIR_FIELD]: [ip['destination.ip'], Number(port['destination.port'])] };
    };
    const rest = (query) => JSON.stringify({ ...query, query: { ...query.query, bool: { ...query.query.bool, filter: query.query.bool.filter.slice(0, last) } } });

    const first = termOf(queries[0]);
    if (!first || !this.#batchable(queries[0])) { return undefined; }
    const field = Object.keys(first)[0];
    const common = rest(queries[0]);
    if (field === PAIR_FIELD && !this.#pairLookup(queries.map(q => termOf(q)?.[field] ?? []))) { return undefined; }
    const values = [];
    for (const query of queries) {
      const term = termOf(query);
      if (!term || !Object.hasOwn(term, field) || rest(query) !== common) { return undefined; }
      values.push(term[field]);
    }
    return { field, values, query: queries[0] };
  }

  // No hits, and only metric aggs or date histograms of metrics
  #batchable (query) {
    if (Number(query.size ?? 10) !== 0 || query.from) { return false; }
    return Object.values(query.aggregations || query.aggs || {}).every((agg) => {
      if (this.isMetricAgg(agg)) { return !(agg.aggregations || agg.aggs); }
      const histo = agg.histogram || agg.date_histogram;
      if (!histo || histo.field === 'packetRange' || (agg.histogram && this.isNumericHistogram(histo))) { return false; }
      return Object.keys(agg).every(key => ['histogram', 'date_histogram', 'aggregations', 'aggs'].includes(key)) &&
        Object.values(agg.aggregations || agg.aggs || {}).every(sub => this.isMetricAgg(sub));
    });
  }

  // Several destination ip and port pairs, each row's own pair looked up once
  #pairLookup (values) {
    const ranges = values.map(([ip]) => typeof ip === 'string' ? ipRange(ip) : null);
    if (!ranges.every(r => r?.exact) || !values.every(([, port]) => Number.isInteger(port))) { return undefined; }
    const literals = values.map(([, port], i) => `(toIPv6(${sqlLiteral(ranges[i].lo)}), toInt64(${port}))`);
    if (new Set(literals).size !== literals.length) { return undefined; }
    const row = `(toIPv6OrDefault(${this.columnForField('destination.ip')}), toInt64(ifNull(${this.columnForField('destination.port')}, -1)))`;
    const ips = [...new Set(values.map(([ip]) => ip))];
    const ports = [...new Set(values.map(([, port]) => port))];
    return {
      tag: `indexOf([${literals.join(', ')}], ${row}) - 1`,
      match: `(${this.predicateForFieldValue('destination.port', 'IN', ports)}) AND (${this.predicateForFieldValue('destination.ip', 'IN', ips)}) AND has([${literals.join(', ')}], ${row})`
    };
  }

  // Each value's term on its own, every row compared to every value
  #valueMatches (field, values) {
    const matches = values.map(value => `ifNull((${this.translateClause({ term: { [field]: value } })}), 0)`);
    return {
      tag: `arrayJoin(arrayFilter(i -> i >= 0, [${matches.map((match, i) => `if(${match}, ${i}, -1)`).join(', ')}]))`,
      match: `(${matches.join(' OR ')})`
    };
  }

  // One indexOf per row instead, when each value's term is a plain equality on one column whose
  // type the values already have, or an exact address on an ip field
  #valueLookup (field, values) {
    const info = this.fieldsMap()[field];
    if (this.nestedArrayParent(field) || info?.type?.endsWith('textfield') || info?.type === 'date' || DATE_FIELDS.has(field)) { return undefined; }
    const ip = this.isIpField(field);
    const key = ip ? x => `toIPv6OrNull(toString(${x}))` : x => x;
    let literals;
    if (ip) {
      const ranges = values.map(v => typeof v === 'string' ? ipRange(v) : null);
      if (!ranges.every(r => r?.exact)) { return undefined; }
      literals = ranges.map(r => `toIPv6(${sqlLiteral(r.lo)})`);
    } else {
      const type = MATERIALIZED[field]?.type ?? this.typedPaths.get(field) ?? this.scalarTypeForField(field);
      if (/Int|Float/.test(type)) {
        const numbers = values.map(v => typeof v === 'string' && /^-?\d+(\.\d+)?$/.test(v) ? Number(v) : v);
        if (!numbers.every(v => Number.isFinite(v) && Math.abs(v) <= Number.MAX_SAFE_INTEGER)) { return undefined; }
        literals = numbers.map(v => sqlLiteral(v, field));
      } else if (/String/.test(type) && values.every(v => typeof v === 'string')) {
        literals = values.map(v => sqlLiteral(v, field));
      } else {
        return undefined;
      }
    }
    if (new Set(literals).size !== literals.length) { return undefined; }
    const list = `[${literals.join(', ')}]`;
    const col = this.columnForField(field);
    if (this.isJsonArrayField(field)) {
      return {
        tag: `arrayJoin(arrayDistinct(arrayFilter(i -> i >= 0, arrayMap(x -> indexOf(${list}, ${key('x')}) - 1, ${col}))))`,
        match: ip ? `arrayExists(x -> has(${list}, ${key('x')}), ${col})` : `hasAny(${col}, ${list})`
      };
    }
    return { tag: `indexOf(${list}, ${key(col)}) - 1`, match: `${key(col)} IN (${literals.join(', ')})` };
  }

  // Each value's search answered from one scan: a row joins every value whose term it matches,
  // as it would in that value's own search, and the counts, metrics and histograms group by it
  async #batchedSearch (index, query, { field, values }) {
    await this.waitForSchema();
    const filter = query.query.bool.filter.slice(0, -1);
    const common = { ...query, query: { ...query.query, bool: { ...query.query.bool, filter } } };
    const { where } = this.translateQuery(common, { timeClause: this.timeClauseFromIndex(index) });
    const { tag, match } = field === PAIR_FIELD ? this.#pairLookup(values) : (this.#valueLookup(field, values) ?? this.#valueMatches(field, values));
    const scan = `FROM ${this.tableName()} WHERE ${where} AND ${match}`;

    const aggs = Object.entries(common.aggregations || common.aggs || {});
    const metrics = aggs.filter(([, agg]) => this.isMetricAgg(agg));
    const histograms = aggs.filter(([, agg]) => !this.isMetricAgg(agg));
    const responses = values.map(() => ({ hits: { total: 0, hits: [] }, aggregations: {} }));
    const budgets = values.map(() => ({ buckets: 0 }));

    const metricSelect = metrics.map(([aggName, agg]) => `, ${this.metricExpression(agg)} AS ${quoteIdent(aggName)}`).join('');
    // the time graph's buckets add up to each value's count
    const timeline = metrics.length ? undefined : this.#timelineAgg(Object.fromEntries(aggs));
    const counts = timeline ? undefined : this.query(`SELECT ${tag} AS __v, count() AS __count${metricSelect} ${scan} GROUP BY __v`).then((result) => {
      const byValue = new Map((result.data || []).map(row => [Number(row.__v), row]));
      responses.forEach((response, i) => {
        const row = byValue.get(i) ?? {};
        response.hits.total = Number(row.__count ?? 0);
        for (const [aggName, agg] of metrics) {
          const nullable = DbCHImpl.NULLABLE_METRICS.some(op => agg[op]);
          response.aggregations[aggName] = { value: row[aggName] ?? (nullable ? null : 0) };
        }
      });
    });
    const buckets = histograms.map(async ([aggName, agg]) => {
      const { field: histoField, intervalSeconds, offsetMs } = this.#histogramParams(agg);
      const select = this.#histogramSelect(agg, histoField, intervalSeconds, offsetMs);
      const result = await this.query(`SELECT ${tag} AS __v, ${select} ${scan} GROUP BY __v, key ORDER BY __v ASC, key ASC LIMIT ${MAX_BUCKETS + 1} BY __v`);
      const subNames = Object.keys(agg.aggregations || agg.aggs || {});
      const byValue = values.map(() => []);
      for (const row of result.data || []) { byValue[Number(row.__v)]?.push(histogramBucket(row, subNames)); }
      byValue.forEach((valueBuckets, i) => {
        addBuckets(budgets[i], valueBuckets.length);
        responses[i].aggregations[aggName] = { buckets: valueBuckets };
        if (aggName === timeline) { responses[i].hits.total = valueBuckets.reduce((sum, b) => sum + b.doc_count, 0); }
      });
    });
    await Promise.all([counts, ...buckets]);
    return responses;
  }

  tagsAddAssignment (tags) {
    const lit = `[${tags.map(tag => sqlLiteral(tag)).join(', ')}]`;
    const newExpr = `arrayDistinct(arrayConcat(CAST(fields.tags AS Array(String)), ${lit}))`;
    return `fields = CAST(JSONMergePatch(toJSONString(fields), concat('{"tags":', toJSONString(${newExpr}), ',"tagsCnt":', toString(length(${newExpr})), '}')) AS JSON)`;
  }

  tagsRemoveAssignment (tags) {
    const lit = `[${tags.map(tag => sqlLiteral(tag)).join(', ')}]`;
    const newExpr = `arrayFilter(x -> NOT has(${lit}, x), CAST(fields.tags AS Array(String)))`;
    return `fields = CAST(JSONMergePatch(toJSONString(fields), concat('{"tags":', toJSONString(${newExpr}), ',"tagsCnt":', toString(length(${newExpr})), '}')) AS JSON)`;
  }

  huntAddAssignment (huntId, huntName) {
    const newIds = `arrayConcat(CAST(fields.huntId AS Array(String)), [${sqlLiteral(huntId)}])`;
    const newNames = `arrayConcat(CAST(fields.huntName AS Array(String)), [${sqlLiteral(huntName)}])`;
    return `fields = CAST(JSONMergePatch(toJSONString(fields), concat('{"huntId":', toJSONString(${newIds}), ',"huntName":', toJSONString(${newNames}), '}')) AS JSON)`;
  }

  // Appended as json text, fields.detection is an Array(JSON) whose element types vary
  detectionAddAssignment (entry) {
    const old = "JSONExtractRaw(toJSONString(fields), 'detection')";
    const item = sqlLiteral(JSON.stringify(entry));
    const arr = `if(${old} IN ('', 'null', '[]'), concat('[', ${item}, ']'), concat(substring(${old}, 1, length(${old}) - 1), ',', ${item}, ']'))`;
    return `fields = CAST(JSONMergePatch(toJSONString(fields), concat('{"detection":', ${arr}, ',"detectionCnt":', toString(JSONLength(${arr})), '}')) AS JSON)`;
  }

  huntRemoveAssignment (huntId, huntName) {
    const ids = 'CAST(fields.huntId AS Array(String))';
    const names = 'CAST(fields.huntName AS Array(String))';
    // huntId/huntName are parallel arrays; drop both entries at the id's
    // position so two hunts sharing a name don't clobber each other
    const idx = `indexOf(${ids}, ${sqlLiteral(huntId)})`;
    const newIds = `arrayFilter(x -> x != ${sqlLiteral(huntId)}, ${ids})`;
    const newNames = `arrayFilter((x, i) -> i != ${idx}, ${names}, arrayEnumerate(${names}))`;
    return `fields = CAST(JSONMergePatch(toJSONString(fields), concat('{"huntId":', toJSONString(${newIds}), ',"huntName":', toJSONString(${newNames}), '}')) AS JSON)`;
  }

  // Fallback for callers that hand us a raw ES update body. Prefer the named
  // methods below — viewer/db.js dispatches to them directly.
  updateAssignmentsFromDoc (doc) {
    if (doc.doc) {
      // Always merge into the JSON `fields` column.
      return [`fields = CAST(JSONMergePatch(toJSONString(fields), ${sqlLiteral(JSON.stringify(doc.doc))}) AS JSON)`];
    }
    if (!doc.script) { throw chError('updateSession body without doc or script'); }
    const source = doc.script.source || '';
    const params = doc.script.params || {};
    if (params.tags && source.includes('ctx._source.tags.add')) {
      return [this.tagsAddAssignment(params.tags)];
    }
    if (params.tags && source.includes('ctx._source.tags.remove')) {
      return [this.tagsRemoveAssignment(params.tags)];
    }
    if (params.huntId && source.includes('huntId.add')) {
      return [this.huntAddAssignment(params.huntId, params.huntName)];
    }
    if (params.huntId && source.includes('huntId.remove')) {
      return [this.huntRemoveAssignment(params.huntId, params.huntName)];
    }
    throw chError('painless update script');
  }

  // nodes, when set, limits the update to sessions from those nodes
  async applyAssignments (id, assignments, index, nodes) {
    // Constrain by the index's time range so the update only visits a few
    // partitions — a bare `_id = x` predicate would touch every part.
    let where = `\`_id\` = ${sqlLiteral(id)}${this.timeClauseFromIndex(index, { qualify: false })}`;
    if (nodes) { where += ` AND node IN (${nodes.length ? nodes.map(n => sqlLiteral(n)).join(', ') : "''"})`; }

    // A lightweight UPDATE writes a patch part and is visible to the re-search the viewer does after tagging
    this.#counts.clear();
    await this.query(`UPDATE ${this.tableName()} SET ${assignments.join(', ')} WHERE ${where} SETTINGS enable_lightweight_update = 1`, { text: true });
    return { result: 'updated' };
  }

  async updateSession (index, id, doc) {
    return this.applyAssignments(id, this.updateAssignmentsFromDoc(doc), index);
  }

  async addTagsToSession (index, id, tags) {
    return this.applyAssignments(id, [this.tagsAddAssignment(tags)], index);
  }

  async removeTagsFromSession (index, id, tags) {
    return this.applyAssignments(id, [this.tagsRemoveAssignment(tags)], index);
  }

  async addHuntToSession (index, id, huntId, huntName, nodes) {
    return this.applyAssignments(id, [this.huntAddAssignment(huntId, huntName)], index, nodes);
  }

  async addDetectionToSession (index, id, entry) {
    return this.applyAssignments(id, [this.detectionAddAssignment(entry)], index);
  }

  async removeHuntFromSession (index, id, huntId, huntName) {
    return this.applyAssignments(id, [this.huntRemoveAssignment(huntId, huntName)], index);
  }

  // Session docs with index, _id and the *Tokens fields, inserted the way capture's ClickHouse writer does
  async writeSessions (docs) {
    if (!docs.length) { return; }
    const insert = `INSERT INTO ${this.tableName()} (fields, \`_id\`, lastPacket) SELECT data, CAST(data.\`_id\` AS String), ` +
      'fromUnixTimestamp64Milli(toInt64OrZero(toString(data.lastPacket))) FROM input(\'data JSON\') FORMAT JSONAsObject';
    await this.query(`${insert}\n${docs.map(doc => JSON.stringify(doc)).join('\n')}\n`, { raw: true, text: true });
  }

  async checkWriteSessions () {
    await this.query(`SELECT 1 FROM ${this.tableName()} LIMIT 0`);
  }

  async deleteDocument (index, id, options) {
    const where = `\`_id\` = ${sqlLiteral(id)}${this.timeClauseFromIndex(index, { qualify: false })}`;
    try {
      // Lightweight delete: row mask instead of part rewrite.
      await this.query(`DELETE FROM ${this.tableName()} WHERE ${where}`, { text: true });
    } catch (err) {
      await this.query(`ALTER TABLE ${this.tableName()} DELETE WHERE ${where}`, { text: true, mutationsSync: true });
    }
    return { result: 'deleted' };
  }

  // ClickHouse has no scroll context, so a scroll keeps its query and the last (lastPacket, _id) it
  // returned, and each scroll() reads the page after that
  async searchScroll (index, query, options, cb) {
    let result;
    try {
      result = options?.scroll ? await this.startScroll(index, query, options.scroll, options.cancelId) : await this.searchSessions(index, query, options);
    } catch (err) {
      if (cb) { return cb(err); }
      throw err;
    }
    if (cb) { return cb(null, result); }
    return result;
  }

  async * searchScrollIterator (index, query, options) {
    yield * this.searchSessionsIterator(index, query, options);
  }

  ownsScroll (scrollId) {
    return typeof scrollId === 'string' && scrollId.startsWith(SCROLL_ID_PREFIX);
  }

  async scroll (scrollId) {
    return this.readScroll(scrollId);
  }

  async clearScroll (scrollId) {
    const state = this.scrolls.get(scrollId);
    if (!state) { return; }
    this.scrolls.delete(scrollId);
    clearTimeout(state.timer);
  }

  // Pages follow lastPacket, ascending only when the first sort asks for it
  async startScroll (index, query, keepAlive, cancelId) {
    await this.waitForSchema();
    if (this.scrolls.size >= MAX_SCROLLS) {
      throw Object.assign(new Error(`CH backend: more than ${MAX_SCROLLS} open scrolls`), { statusCode: 400 });
    }
    const first = Array.isArray(query.sort) ? query.sort[0] : query.sort;
    const asc = String(first?.lastPacket?.order ?? first?.lastPacket ?? '').toLowerCase() === 'asc';
    const id = SCROLL_ID_PREFIX + cryptoLib.randomUUID();
    this.scrolls.set(id, {
      query: { ...query, sort: [{ lastPacket: { order: asc ? 'asc' : 'desc' } }] },
      size: Math.min(Math.max(1, Number(query.size ?? 10) || 10), 10000),
      asc,
      timeClause: this.timeClauseFromIndex(index),
      keepAliveMs: scrollMs(keepAlive),
      cancelId
    });
    return this.readScroll(id);
  }

  // --------------------------------------------------------------------------
  // Admin: the Stats tab's running queries
  // --------------------------------------------------------------------------
  get adminName () { return 'CH'; }
  get dbName () { return 'ClickHouse'; }
  async serverVersion () {
    const res = await this.query('SELECT version() AS v', { log: false });
    return String(res?.data?.[0]?.v ?? '');
  }
  get adminFields () { return ['user', 'elapsed', 'rowsRead', 'bytesRead', 'memory', 'query', 'dbUser', 'cancelled', 'id']; }

  // Kill every running query of the search with this <userId>::<cancelId>, true when there were any
  async cancelByOpaqueId (cancelId) {
    const prefix = `${QUERY_ID_PREFIX}${encodeURIComponent(cancelId)}::`;
    const result = await this.query(`KILL QUERY WHERE startsWith(query_id, ${sqlLiteral(prefix)}) ASYNC`, { log: false });
    return (result.data?.length ?? 0) > 0;
  }

  // Every query running on the server, ours with the Arkime user that started it
  async adminQueries () {
    const result = await this.query(`SELECT query_id, user, elapsed, read_rows, read_bytes, memory_usage, is_cancelled, substring(query, 1, 2000) AS query
      FROM system.processes WHERE query_id != queryID()`, { log: false });
    return (result.data || []).map((row) => {
      let user = '';
      if (row.query_id.startsWith(QUERY_ID_PREFIX)) {
        const tag = row.query_id.slice(QUERY_ID_PREFIX.length, row.query_id.lastIndexOf('::'));
        try { user = ArkimeUtil.splitRemain(decodeURIComponent(tag), '::', 1)[0] ?? ''; } catch (err) { }
      }
      return {
        id: row.query_id,
        user,
        dbUser: row.user,
        elapsed: Number(row.elapsed),
        rowsRead: Number(row.read_rows),
        bytesRead: Number(row.read_bytes),
        memory: Number(row.memory_usage),
        cancelled: !!row.is_cancelled,
        query: row.query
      };
    });
  }

  // This viewer's finished queries, elapsed includes waiting for the answer
  get adminLogFields () { return ['time', 'user', 'state', 'elapsed', 'rowsRead', 'bytesRead', 'query', 'error', 'id']; }
  adminQueryLog (which) { return this.queryLog.list(which); }

  async adminKillQuery (id) {
    const result = await this.query(`KILL QUERY WHERE query_id = ${sqlLiteral(id)} ASYNC`, { log: false });
    return (result.data?.length ?? 0) > 0;
  }

  // Every partition of every MergeTree table outside the system databases, like ES Indices lists every index.
  // A patch part, which a lightweight UPDATE writes, is counted with the partition it patches. Index bytes are the
  // data skipping indexes on disk, memory is the primary key and granule index each part keeps loaded.
  get adminTablesName () { return 'Partitions'; }
  get adminTableFields () { return ['table', 'partition', 'rows', 'parts', 'patchParts', 'bytes', 'indexBytes', 'memory', 'compressed', 'uncompressed', 'ratio', 'first', 'last', 'modified']; }
  get adminTableActions () { return ['optimize', 'drop']; }

  async adminTables () {
    const result = await this.query(`SELECT database, table, pid, anyIf(partition, NOT patch) AS partition,
        countIf(NOT patch) AS parts, countIf(patch) AS patchParts, sumIf(rows, NOT patch) AS rows,
        sum(bytes_on_disk) AS bytes, sum(data_compressed_bytes) AS compressed, sum(data_uncompressed_bytes) AS uncompressed,
        sum(secondary_indices_compressed_bytes) AS indexBytes,
        sum(primary_key_bytes_in_memory_allocated + index_granularity_bytes_in_memory_allocated) AS memory,
        minIf(toUnixTimestamp(min_time), NOT patch AND toUnixTimestamp(min_time) > 0) AS first,
        maxIf(toUnixTimestamp(max_time), NOT patch) AS last, toUnixTimestamp(max(modification_time)) AS modified
      FROM (SELECT database, table, startsWith(partition_id, 'patch-') AS patch,
          if(patch, substring(partition_id, 40), partition_id) AS pid, partition, rows, bytes_on_disk,
          data_compressed_bytes, data_uncompressed_bytes, secondary_indices_compressed_bytes,
          primary_key_bytes_in_memory_allocated, index_granularity_bytes_in_memory_allocated, min_time, max_time, modification_time
        FROM system.parts WHERE active AND lower(database) NOT IN ('system', 'information_schema'))
      GROUP BY database, table, pid`, { log: false });
    return (result.data || []).map(row => ({
      id: JSON.stringify([row.database, row.table, row.pid]),
      table: `${row.database}.${row.table}`,
      partition: row.partition === 'tuple()' ? '' : row.partition,
      rows: Number(row.rows),
      parts: Number(row.parts),
      patchParts: Number(row.patchParts),
      bytes: Number(row.bytes),
      compressed: Number(row.compressed),
      uncompressed: Number(row.uncompressed),
      indexBytes: Number(row.indexBytes),
      memory: Number(row.memory),
      first: Number(row.first) * 1000 || null,
      last: Number(row.last) * 1000 || null,
      modified: Number(row.modified) * 1000 || null
    }));
  }

  #optimizing = new Set();

  // Optimize merges the partition's parts and folds in its patch parts, it can take a while so it isn't waited for
  // and never times out, ClickHouse keeps optimizing after a dropped request
  async adminTableAction (id, action) {
    let database, table, pid;
    try { [database, table, pid] = JSON.parse(id); } catch (err) { return false; }
    if (![database, table, pid].every(v => typeof v === 'string')) { return false; }
    const found = await this.query(`SELECT 1 FROM system.parts WHERE active AND database = ${sqlLiteral(database)} AND table = ${sqlLiteral(table)}
      AND (partition_id = ${sqlLiteral(pid)} OR (startsWith(partition_id, 'patch-') AND substring(partition_id, 40) = ${sqlLiteral(pid)})) LIMIT 1`, { log: false });
    if (!found.data?.length) { return false; }
    const target = `${quoteIdent(database)}.${quoteIdent(table)}`;
    if (action === 'optimize') {
      const key = `${target} ${pid}`;
      if (this.#optimizing.has(key)) { throw Object.assign(new Error('That partition is already being optimized'), { statusCode: 409, i18n: 'api.stats.alreadyOptimizing' }); }
      if (this.#optimizing.size >= MAX_OPTIMIZES) { throw Object.assign(new Error(`Already optimizing ${MAX_OPTIMIZES} partitions, try again later`), { statusCode: 409, i18n: 'api.stats.tooManyOptimizes', i18nParams: { max: MAX_OPTIMIZES } }); }
      this.#optimizing.add(key);
      this.query(`OPTIMIZE TABLE ${target} PARTITION ID ${sqlLiteral(pid)} FINAL`, { text: true, timeout: 0 }).catch((err) => {
        console.log(`CH backend: optimize ${ArkimeUtil.sanitizeStr(target)} partition ${ArkimeUtil.sanitizeStr(pid)} failed`, ArkimeUtil.sanitizeLine(err.message));
      }).finally(() => { this.#optimizing.delete(key); });
      return true;
    }
    if (action === 'drop') {
      await this.query(`ALTER TABLE ${target} DROP PARTITION ID ${sqlLiteral(pid)}`, { text: true });
      return true;
    }
    return false;
  }

  // A short page is the last one, its id is SCROLL_DONE so the caller's next scroll is empty
  async readScroll (scrollId) {
    const state = this.scrolls.get(scrollId);
    if (!state) {
      throw Object.assign(new Error(`CH backend: scroll ${scrollId} is gone`), { statusCode: 404 });
    }
    clearTimeout(state.timer);
    let rows, translated;
    try {
      const q = state.searchAfter ? { ...state.query, from: 0 } : state.query;
      translated = this.translateQuery(q, { size: state.size, keyset: true, searchAfter: state.searchAfter, timeClause: state.timeClause });
      const result = await this.query(translated.sql, { cancelId: state.cancelId });
      rows = result.data || [];
      state.total ??= Number(result.rows_before_limit_at_least ?? rows.length);
    } catch (err) {
      await this.clearScroll(scrollId);
      throw err;
    }
    let id = scrollId;
    if (rows.length < state.size) {
      await this.clearScroll(scrollId);
      id = EsQuery.SCROLL_DONE;
    } else {
      const last = rows[rows.length - 1];
      state.searchAfter = { lastPacket: last.lastPacket, id: last.id, asc: state.asc };
      state.timer = setTimeout(() => this.clearScroll(scrollId), state.keepAliveMs);
      state.timer.unref?.();
    }
    return { _scroll_id: id, hits: { total: state.total, hits: this.rowsToHits(rows, translated.projection) } };
  }

  // ES refreshes the index and retries a not-found get; CH inserts are
  // visible immediately, so a retry never helps.
  async refreshForNotFoundRetry () {
    return false;
  }

  getSessionIndices () {
    return [`${this.prefix}${this.table}`];
  }

  // Index names are only time hints for CH; the bare table name carries no
  // date suffix so searchSessions applies no index-based time pruning.
  async getIndices () {
    return `${this.prefix}${this.table}`;
  }

  async getMinValue (index, field) {
    const result = await this.searchSessions(index, { size: 0, aggs: { min: { min: { field } } } });
    return { body: result };
  }

  // Only the "of N total" figure, so concurrent requests share one count up to 5s old
  #docCount;
  async numberOfDocuments () {
    if (!this.#docCount || Date.now() - this.#docCount.at > 5000) {
      const count = this.query(`SELECT count() AS count FROM ${this.tableName()}`).then(result => Number(result.data?.[0]?.count ?? 0));
      this.#docCount = { at: Date.now(), count };
      count.catch(() => { if (this.#docCount?.count === count) { this.#docCount = undefined; } });
    }
    return { count: await this.#docCount.count };
  }

  close () {
    clearInterval(this.schemaRefreshTimer);
    for (const state of this.scrolls.values()) { clearTimeout(state.timer); }
    this.scrolls.clear();
    this.agent.destroy();
  }

  flattenJson (obj, prefix, out) {
    for (const key in obj) {
      const v = obj[key];
      if (v === null || v === undefined) { continue; }
      const path = prefix ? prefix + '.' + key : key;
      if (Array.isArray(v)) {
        if (v.length === 0) { continue; }
        out[path] = v;
      } else if (typeof v === 'object') {
        this.flattenJson(v, path, out);
      } else {
        out[path] = [v];
      }
    }
  }

  rowsToHits (rows, projection) {
    return rows.map((row) => {
      const fields = {};
      let source;
      if (row.__fields_json__) {
        try {
          source = typeof row.__fields_json__ === 'string'
            ? JSON.parse(row.__fields_json__)
            : row.__fields_json__;
          this.flattenJson(source, '', fields);
          delete fields._id;
        } catch (e) { /* ignore */ }
      }
      if (!source) { source = {}; }
      for (const field of projection) {
        if (field === 'id') { continue; }
        const value = row[field];
        // Missing nested and typed array paths read as [], ES omits them
        if (value === undefined || value === null || (Array.isArray(value) && value.length === 0)) { continue; }
        fields[field] = Array.isArray(value) ? value : [value];
        const parts = field.split('.');
        if (parts.some(p => p === '__proto__' || p === 'constructor' || p === 'prototype')) { continue; }
        let obj = source;
        for (let i = 0; i < parts.length - 1; i++) {
          if (obj[parts[i]] === undefined || obj[parts[i]] === null || typeof obj[parts[i]] !== 'object') {
            obj[parts[i]] = {};
          }
          obj = obj[parts[i]];
        }
        if (obj[parts[parts.length - 1]] === undefined) {
          obj[parts[parts.length - 1]] = value;
        }
      }
      const day = row._dayIndex || '000000';
      const hit = { _id: row.id, _index: `${this.index}-${day}`, fields, _source: source };
      return hit;
    });
  }
}

module.exports = DbCHImpl;
