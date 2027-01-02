/* arkstore.sessions.js  -- arkstore sessions db for the viewer and multies, registered by arkstore.js
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const fs = require('fs');
const path = require('path');
const cryptoLib = require('crypto');
const os = require('os');

// The default for how many sessions a merged segment may have: as many as would
// fit whole, MERGE_ROW_BYTES each, in a quarter of the memory we may use -- a
// cgroup limit when there is one, since os.totalmem() is the host's and a
// container gets far less. A merge itself holds one column at a time, far less. The
// bounds match arkstore.c so capture and the viewer pick the same number.
const MERGE_ROW_BYTES = 4500;
const MERGE_ROWS_MIN = 100000;
const MERGE_ROWS_MAX = 2000000;
const MERGE_NO_MEMORY = 2 * 1024 * 1024 * 1024;

function memoryTotal () {
  for (const file of ['/sys/fs/cgroup/memory.max', '/sys/fs/cgroup/memory/memory.limit_in_bytes']) {
    try {
      // v2 says "max" and v1 a huge sentinel when there is no limit
      const limit = Number(fs.readFileSync(file, 'utf8').trim());
      if (Number.isFinite(limit) && limit > 0 && limit < 2 ** 62) { return limit; }
    } catch (err) { /* no cgroup, or not Linux */ }
  }
  return os.totalmem() || 0;
}

function defaultMergeRows () {
  const total = memoryTotal();
  const rows = Math.floor((total ? total / 4 : MERGE_NO_MEMORY) / MERGE_ROW_BYTES);
  return Math.min(MERGE_ROWS_MAX, Math.max(MERGE_ROWS_MIN, rows));
}

// arkstore/arkstore.c writes each session into a partition named after the ES index it would be in,
// <prefix>sessions3-<period>. common/esQuery.js parses the viewer's ES queries into a tree, which the C library
// runs once the shortcuts, dates and partial ips here are resolved. Its answers are already ES shaped.

const DATE_FIELDS = new Set(['timestamp', '@timestamp', 'firstPacket', 'lastPacket']);
const INDICES_CACHE_MS = 1000;
const MAX_SCROLLS = 500;
const SHARED_SEARCHES = 100; // searches answered together, each holds its part of every segment until they're done
const SCROLL_ID_PREFIX = 'arkime:arkstore:';
// A percentile's key the way ES prints a double, 50.0 and 99.99
const pctKey = (p) => Number.isInteger(p) ? p.toFixed(1) : String(p);
// A percentile's value from a percentiles agg's values, keyed { "99.0": v } or a list of { key, value }
const percentileValue = (values, p) => {
  const v = Array.isArray(values) ? values.find(e => Number(e.key) === p)?.value : Object.entries(values).find(([k]) => Number(k) === p)?.[1];
  return v ?? null;
};
const MAX_FILL_BUCKETS = 65536; // ES's default search.max_buckets
const FLUSH_TRIES = 10; // arkstore/arkstore_db.c's, then a partition's buffered sessions are dropped
const CACHE_MB = 2048;
const READER_CACHE_MB = 256; // the default for Cont3xt and WISE, a few small searches and not the viewer's dashboards
const CACHE_MIN_MB = 64; // a column cache of 0 is one without a limit
const CACHE_SHARES = {
  setColumnCache: 1 / 2, // decompressed columns, the least recently used dropped and loaded again when needed
  setSegmentCache: 3 / 16, // what each segment adds to an aggregation, so a year asked again only works out the new sessions
  setSearchCache: 1 / 8, // answers, by request and the exact segments read
  setOrdinalCache: 1 / 8, // each field's dictionary merged across a search's segments, so terms count by one number per value
  setFilterCache: 1 / 16 // each segment's matching rows for a recent query, a dashboard's widgets share its filter
};

function defineSessions ({ arkstore, openDir, closeDir, ArkimeConfig, QueryLog }) {
  // Searches run on arkstore's own threads, as many at once as arkstoreSearchThreads (default all but two cores). A
  // cancelled one still queued stops as soon as it starts.
  const searchThreads = Math.max(1, parseInt(ArkimeConfig?.get('arkstoreSearchThreads', 0)) || Math.max(2, os.cpus().length - 2));
  arkstore().setSearchThreads(searchThreads);
  // arkstoreCacheMB is every cache together, CACHE_SHARES of it each. The library has one set of caches however many
  // stores are open, sized when the first one is
  let cachesSized = false;
  function sizeCaches (defaultMB) {
    if (cachesSized) { return; }
    cachesSized = true;
    const cacheMB = parseFloat(ArkimeConfig?.get('arkstoreCacheMB', defaultMB));
    const cacheBytes = (Number.isFinite(cacheMB) ? Math.max(CACHE_MIN_MB, cacheMB) : defaultMB) * 1024 * 1024;
    for (const [set, share] of Object.entries(CACHE_SHARES)) { arkstore()[set](Math.floor(cacheBytes * share)); }
  }
  // Threads one search spreads its segments over: decompressing columns, the query, ip:port counts
  const loadThreads = parseInt(ArkimeConfig?.get('arkstoreLoadThreads', 0)) || Math.min(8, Math.max(2, os.cpus().length - 2));
  arkstore().setLoadThreads(Math.max(1, loadThreads));
  // Like the sessions indices' refresh_interval (db.pl --refresh, 60 by default), how many seconds a search may be
  // behind capture's writes. Between refreshes the same segments answer, so cached answers last and capture's small
  // segments are merged before anyone reads them. 0 reads the latest on every search.
  const refreshSec = parseFloat(ArkimeConfig?.get('arkstoreRefreshInterval', 60));
  const refreshMs = Number.isFinite(refreshSec) && refreshSec >= 0 ? refreshSec * 1000 : 60000;

  // The indices can be thousands of names, only how many is shown
  function queryText (req) {
    return JSON.stringify({ ...req, indices: undefined });
  }

  function cancelledError () {
    return Object.assign(new Error('arkstore sessions: search cancelled'), { statusCode: 499 });
  }

  function badRequest (msg, statusCode = 400) {
    return Object.assign(new Error(`arkstore sessions: ${msg}`), { statusCode });
  }

  function unsupported (feature) {
    return badRequest(`${feature} isn't supported`);
  }

  function scrollMs (keepAlive) {
    const m = /^(\d+)(ms|s|m|h)?$/.exec(String(keepAlive ?? ''));
    if (!m) { return 5 * 60 * 1000; }
    return Number(m[1]) * { ms: 1, s: 1000, m: 60000, h: 3600000 }[m[2] ?? 'ms'];
  }

  // A partial ipv4 like "192.168" is the /16 ES would match
  function partialIp (v) {
    if (typeof v !== 'string' || v.includes(':') || v.includes('/')) { return null; }
    const parts = v.replace(/\.$/, '').split('.');
    if (parts.length === 0 || parts.length >= 4 || !parts.every(p => /^\d{1,3}$/.test(p) && +p < 256)) { return null; }
    const zeros = Array(4 - parts.length).fill('0');
    const ones = Array(4 - parts.length).fill('255');
    return { cidr: `${[...parts, ...zeros].join('.')}/${parts.length * 8}`, start: [...parts, ...zeros].join('.'), end: [...parts, ...ones].join('.') };
  }

  class ArkstoreSessions {
    #handle;
    #open;
    #prefix;
    #fieldsMap;
    #EsQuery;
    #indices;
    #indicesAt = 0;
    #lookups = new Map();
    #lookupsSig;           // the lookups file's inode, size and mtime when read
    #lastShortcuts;
    #scrolls = new Map();
    #closed = false;
    #requestSignal;
    #requestUser;
    #searches = new Map();   // id -> the searches running or waiting for a thread, for cancelling and the Stats page
    #searchId = 0;
    #queryLog = QueryLog ? new QueryLog() : undefined;
    #searchTotals = { since: Date.now(), finished: 0, failed: 0, cancelled: 0, totalMs: 0, maxMs: 0 };
    // esProxy's tee writes: buffered by the library like capture's arkstore.so, a segment every flushMs or flushDocs
    // sessions, the small segments merged every mergeMs, the library calls one at a time
    #write = { chain: Promise.resolve(), pending: 0 };
    // the library's dropped count includes its bad docs, less those of batches thrown back to the caller, plus
    // the docs refused here from batches that weren't
    #droppedAdjust = 0;

    constructor (info) {
      this.#prefix = info.prefix ?? '';
      sizeCaches(info.readOnly ? READER_CACHE_MB : CACHE_MB);
      this.#open = () => {
        const h = openDir(info.sessionsDbUrl, info.readOnly);
        arkstore().setRefresh(h.db, refreshMs);
        return h;
      };
      try {
        this.#handle = this.#open();
      } catch (err) {
        // WISE starts before capture, which makes the directory the first time it runs
        if (!info.readOnly || err.code !== 'ENOENT') { throw err; }
        console.log(`WARNING - ${err.message} yet, each search looks for it again`);
      }
      this.#fieldsMap = info.fieldsMap ?? (() => ({}));
      if (!info.EsQuery) { throw new Error('arkstore sessions need info.EsQuery, common/esQuery.js'); }
      this.#EsQuery = info.EsQuery;
      // The viewer request's AbortSignal, aborted when its client goes away
      this.#requestSignal = typeof info.requestSignal === 'function' ? info.requestSignal : () => undefined;
      // The userId being served, undefined for the app's own searches
      this.#requestUser = typeof info.requestUser === 'function' ? info.requestUser : () => undefined;
      // esProxy's tee passes its own, the viewer's come from its config like capture's
      const setting = (key, def, min) => Math.max(min, Number(info[key] ?? ArkimeConfig?.get(key, def)) || def);
      Object.assign(this.#write, {
        flushMs: setting('arkstoreFlushSeconds', 2, 1) * 1000,
        flushDocs: setting('arkstoreFlushDocs', 100000, 1000),
        mergeMs: setting('arkstoreMergeSeconds', 30, 1) * 1000,
        mergeRows: setting('arkstoreMergeRows', defaultMergeRows(), 10000)
      });
    }

    get #h () { return this.#handle ??= this.#open(); }
    get #db () { return this.#h.db; }

    #type (field) { return this.#fieldsMap()?.[field]?.type; }
    #isDate (field) { return DATE_FIELDS.has(field) || this.#type(field) === 'date'; }
    #isIp (field) { return this.#type(field) === 'ip' || field === 'ip' || /\.ip$/.test(field) || /Ip$/.test(field); }

    // The library's answer, an { error, status } one thrown like the ES client throws
    async #call (fn, req, flag, info) {
      const t = Date.now();
      const text = await (flag ? fn(this.#db, JSON.stringify(req), flag) : fn(this.#db, JSON.stringify(req)));
      if (process.env.ARKSTORE_DEBUG) { console.log('ARKSTORE', Date.now() - t, 'ms', text.length, 'bytes', JSON.stringify(req).slice(0, +process.env.ARKSTORE_DEBUG > 1 ? 1e6 : 3000)); }
      if (info) { info.responseBytes = Buffer.byteLength(text); }
      const out = JSON.parse(text);
      if (out?.error) {
        const err = new Error(`arkstore sessions: ${out.error.reason ?? out.error.type}`);
        err.statusCode = out.status ?? 500;
        err.meta = { body: out };
        throw err;
      }
      return out;
    }

    // A search that stops when the viewer's client goes away or its cancelId is cancelled, and waits for a slot
    async #search (req, options) {
      // the library stops when the first is set, and sets the second when the search gets a thread
      const flag = new Int32Array(2);
      const cancel = () => { flag[0] = 1; };
      const signal = this.#requestSignal();
      if (signal?.aborted) { throw cancelledError(); }
      signal?.addEventListener('abort', cancel, { once: true });
      const id = String(++this.#searchId);
      const t0 = performance.now();
      // a cancelId is <userId>::<id>, all there is to go by without auth
      const user = this.#requestUser() ?? options?.cancelId?.split('::')[0] ?? '';
      this.#searches.set(id, { cancelId: options?.cancelId, user, flag, req, t0 });
      const entry = { id, user, time: Date.now(), state: 'finished', indices: req.indices.length };
      const totals = this.#searchTotals;
      let searched = true;
      try {
        const result = await this.#call(arkstore().search, req, flag, entry);
        // queries it can't answer together, each is searched next
        searched = result.responses !== null;
        if (!searched) { return result; }
        const ms = performance.now() - t0;
        totals.finished++;
        totals.totalMs += ms;
        totals.maxMs = Math.max(totals.maxMs, ms);
        return result;
      } catch (err) {
        entry.state = flag[0] ? 'cancelled' : 'failed';
        entry.error = err.message;
        totals[entry.state]++;
        throw err;
      } finally {
        if (process.env.ARKSTORE_TRACE) { console.log('ARKSTORE_TRACE', Math.round(performance.now() - t0), 'ms', JSON.stringify({ ...req, indices: req.indices?.length })); }
        signal?.removeEventListener('abort', cancel);
        this.#searches.delete(id);
        if (searched) { this.#queryLog?.add({ ...entry, elapsed: (performance.now() - t0) / 1000, query: queryText(req) }); }
      }
    }

    // The Queries tab and the UI's own cancel, every running or waiting search of <userId>::<cancelId>
    async cancelByOpaqueId (cancelId) {
      let found = false;
      for (const search of this.#searches.values()) {
        if (search.cancelId !== cancelId) { continue; }
        search.flag[0] = 1;
        found = true;
      }
      return found;
    }

    // --------------------------------------------------------------------------
    // Admin: the viewer's Stats page. The searches and caches are this viewer's own, the indices everyone's
    // --------------------------------------------------------------------------
    get adminName () { return 'AS'; }
    get adminFields () { return ['user', 'state', 'elapsed', 'indices', 'query', 'cancelled', 'id']; }

    async adminQueries () {
      const now = performance.now();
      return [...this.#searches].map(([id, s]) => ({
        id,
        user: s.user,
        state: s.flag[1] ? 'running' : 'queued',
        elapsed: (now - s.t0) / 1000,
        indices: s.req.indices.length,
        cancelled: !!s.flag[0],
        query: queryText(s.req).slice(0, 2000)
      }));
    }

    get adminLogFields () { return ['time', 'user', 'state', 'elapsed', 'indices', 'responseBytes', 'query', 'error', 'id']; }
    adminQueryLog (which) { return this.#queryLog?.list(which) ?? []; }

    async adminKillQuery (id) {
      const search = this.#searches.get(id);
      if (!search) { return false; }
      search.flag[0] = 1;
      return true;
    }

    // Every index in the directory, whatever its prefix, like ES Indices. Capture merges segments as it writes, so
    // there is no optimize: merging a whole index at once would hold its biggest column in memory.
    get adminTablesName () { return 'Indices'; }
    get adminTableFields () { return ['index', 'sessions', 'deleted', 'segments', 'bytes', 'bytesPerSession', 'memory', 'first', 'last', 'error']; }
    get adminTableActions () { return ['drop']; }

    async #allIndices () { return JSON.parse(await arkstore().indices(this.#db)).indices ?? []; }

    async adminTables () {
      // the api sorts and filters by table, the tab's column is index
      return (await this.#allIndices()).map(i => i.error
        ? { id: i.index, table: i.index, index: i.index, error: i.error }
        : {
          id: i.index,
          table: i.index,
          index: i.index,
          sessions: i.docs,
          deleted: i.rows - i.docs,
          segments: i.segments,
          bytes: i.bytes,
          bytesPerSession: i.rows ? i.bytes / i.rows : undefined,
          memory: i.memory,
          first: i.minLastPacket || null,
          last: i.maxLastPacket || null
        });
    }

    async adminTableAction (id, action) {
      if (action !== 'drop' || !(await this.#allIndices()).some(i => i.index === id)) { return false; }
      const deleted = await this.#deleteIndex(id);
      await this.#listIndices(true);
      return deleted;
    }

    // Whether this deleted it, false when another viewer on the same directory did first
    async #deleteIndex (index) {
      try {
        await arkstore().deleteIndex(this.#db, index);
        return true;
      } catch (err) {
        if (/No such file or directory/.test(err?.message ?? '')) { return false; }
        throw err;
      }
    }

    async adminStats () {
      const [indices, disk] = await Promise.all([this.#allIndices(), fs.promises.statfs(this.#h.dir)]);
      const lib = JSON.parse(arkstore().stats());
      const good = indices.filter(i => !i.error);
      const sum = (field) => good.reduce((total, i) => total + i[field], 0);
      // a search that has just finished is still in the map until its answer is picked up
      const started = [...this.#searches.values()].filter(s => s.flag[1]).length;
      const running = Math.min(started, searchThreads);
      const { since, finished, failed, cancelled, totalMs, maxMs } = this.#searchTotals;
      const { rss, heapUsed } = process.memoryUsage();
      return {
        since,
        storage: {
          dir: this.#h.dir,
          bytes: sum('bytes'),
          diskFree: disk.bavail * disk.bsize,
          diskTotal: disk.blocks * disk.bsize,
          indices: indices.length,
          badIndices: indices.length - good.length,
          segments: sum('segments'),
          sessions: sum('docs'),
          // 0 is an index with no segments yet, or a session with no time
          first: good.reduce((min, i) => i.minLastPacket && (min === null || i.minLastPacket < min) ? i.minLastPacket : min, null),
          last: good.reduce((max, i) => Math.max(max, i.maxLastPacket), 0) || null
        },
        memory: {
          rss,
          limit: memoryTotal(),
          heapUsed,
          caches: lib.caches.reduce((total, c) => total + c.bytes, 0),
          cachesMax: lib.caches.reduce((total, c) => total + c.max, 0),
          reserved: lib.searches.reserved
        },
        searches: {
          running,
          queued: this.#searches.size - started,
          waiting: lib.searches.waiting,
          threads: searchThreads,
          finished,
          failed,
          cancelled,
          avgMs: finished ? totalMs / finished : null,
          maxMs: finished ? maxMs : null
        },
        caches: lib.caches
      };
    }

    // --------------------------------------------------------------------------
    async #listIndices (force) {
      if (force || !this.#indices || Date.now() - this.#indicesAt > Math.max(INDICES_CACHE_MS, refreshMs)) {
        const all = await this.#allIndices();
        this.#indices = all.filter(i => i.index.startsWith(`${this.#prefix}sessions3-`)).sort((a, b) => a.index < b.index ? 1 : -1);
        this.#indicesAt = Date.now();
      }
      return this.#indices;
    }

    // The partitions an index pattern names, newest first. The viewer leaves the prefix off like the ES client adds it
    async #resolve (index) {
      const names = (await this.#listIndices()).map(i => i.index);
      const items = (Array.isArray(index) ? index : String(index ?? `${this.#prefix}sessions3-*`).split(','))
        .map(s => s.trim().replace(/^partial-/, '').replace(/^sessions3-/, `${this.#prefix}sessions3-`)).filter(Boolean);
      const out = new Set();
      for (const item of items) {
        if (item.includes('*')) {
          const re = new RegExp(`^${item.split('*').map(s => s.replace(/[\\^$.*+?()[\]{}|/-]/g, '\\$&')).join('.*')}$`);
          for (const n of names) { if (re.test(n)) { out.add(n); } }
        } else if (names.includes(item)) {
          out.add(item);
        }
      }
      return [...out];
    }

    // --------------------------------------------------------------------------
    // The query tree with what the library can't know filled in
    async #tree (clause) {
      const tree = this.#EsQuery.parse(clause ?? { match_all: {} }, { unsupported });
      const ids = new Set();
      const walk = (node) => {
        if (node.op === 'lookup') { ids.add(String(node.value.id)); }
        for (const child of [...(node.and ?? []), ...(node.or ?? []), ...(node.not ? [node.not] : [])]) { walk(child); }
      };
      walk(tree);
      // another process, like the viewer for multies, may have changed the shortcuts since they were read
      if (ids.size) { this.#loadLookups(); }
      return this.#fix(tree);
    }

    #fix (node) {
      if (node.all || node.none) { return node; }
      if (node.and) { return { and: node.and.map(n => this.#fix(n)) }; }
      if (node.or) { return { or: node.or.map(n => this.#fix(n)) }; }
      if (node.not) { return { not: this.#fix(node.not) }; }
      const { field, op } = node;
      let value = node.value;
      switch (op) {
      case 'lookup': {
        const lookup = this.#lookups.get(String(value.id));
        // Fails closed, an empty set would let a negation match everything
        if (!lookup) { throw badRequest(`shortcut ${value.id} isn't known`); }
        const kind = ['ip', 'string', 'number'].includes(value.path) ? value.path : 'string';
        const vals = lookup[kind] ?? [];
        return vals.length ? this.#fix({ field, op: 'in', value: vals }) : { none: true };
      }
      case 'eq':
        if (value === null || value === undefined) { return { none: true }; }
        return { field, op, value: this.#value(field, value) };
      case 'in':
        return { field, op, value: value.filter(v => v !== null && v !== undefined).map(v => this.#value(field, v)) };
      case 'range':
        value = value.map(([o, v]) => {
          if (this.#isDate(field)) { return [o, this.#EsQuery.dateBound(o, v)]; }
          if (this.#isIp(field)) {
            const p = partialIp(v);
            if (p) { return [o, o === 'lte' || o === 'gt' ? p.end : p.start]; }
          }
          return [o, v];
        });
        return { field, op, value };
      }
      if (field.endsWith('Tokens') && op === 'eq') { return { field, op: 'match', value }; }
      return node;
    }

    // A query value the way capture stored it
    #value (field, v) {
      if (this.#isDate(field) && typeof v === 'string') {
        const ms = this.#EsQuery.parseDate(v);
        return Number.isNaN(ms) ? v : ms;
      }
      if (this.#isIp(field)) {
        const p = partialIp(v);
        if (p) { return p.cidr; }
      }
      return v;
    }

    // --------------------------------------------------------------------------
    // Shortcut values for the terms lookups, kept in <dir>/<prefix>lookups.json so multies sees them too
    #lookupsFile () { return path.join(this.#h.dir, `${this.#prefix}lookups.json`); }

    // Read again only when the file changed, syncShortcuts replaces it with a rename so it's a new inode
    #loadLookups () {
      try {
        const st = fs.statSync(this.#lookupsFile());
        const sig = `${st.ino}:${st.size}:${st.mtimeMs}`;
        if (sig === this.#lookupsSig) { return; }
        const lookups = new Map();
        for (const d of JSON.parse(fs.readFileSync(this.#lookupsFile(), 'utf8'))) { lookups.set(d._id, d); }
        this.#lookups = lookups;
        this.#lookupsSig = sig;
      } catch (err) {
        if (err.code !== 'ENOENT') { console.log('arkstore sessions: lookups', err.message); }
      }
    }

    async syncShortcuts (shortcuts) {
      if (!shortcuts?.length) { return; }
      const arr = (v) => v === undefined || v === null ? [] : Array.isArray(v) ? v : [v];
      const docs = shortcuts.map(s => ({ _id: String(s._id), ip: arr(s._source.ip).map(String), string: arr(s._source.string).map(String), number: arr(s._source.number).map(Number) }));
      const key = JSON.stringify(docs);
      if (key === this.#lastShortcuts) { return; }
      this.#loadLookups();
      for (const d of docs) { this.#lookups.set(d._id, d); }
      const tmp = `${this.#lookupsFile()}.${process.pid}.tmp`;
      // a new file only (O_EXCL never follows a link put there), not readable by other accounts
      fs.rmSync(tmp, { force: true });
      fs.writeFileSync(tmp, JSON.stringify([...this.#lookups.values()]), { flag: 'wx', mode: 0o640 });
      fs.renameSync(tmp, this.#lookupsFile());
      const st = fs.statSync(this.#lookupsFile());
      this.#lookupsSig = `${st.ino}:${st.size}:${st.mtimeMs}`;
      this.#lastShortcuts = key;
    }

    // --------------------------------------------------------------------------
    #sort (sort) {
      const out = [];
      for (const item of (Array.isArray(sort) ? sort : sort ? [sort] : [])) {
        const field = typeof item === 'string' ? item : Object.keys(item)[0];
        if (!field || field === '_doc' || field === '_score') { continue; }
        const dir = typeof item === 'string' ? 'asc' : String(item[field]?.order ?? item[field] ?? 'asc').toLowerCase();
        out.push({ field: field === 'id' ? '_id' : field, order: dir === 'desc' ? 'desc' : 'asc' });
      }
      return out;
    }

    // _source plus the fields asked for, which come from the source
    #source (query, options) {
      const src = options._source ?? query._source;
      const list = (v) => Array.isArray(v) ? v : v ? [v] : [];
      const want = [...list(options.fields ?? query.fields), ...list(options.docvalue_fields ?? query.docvalue_fields)];
      const names = [...new Set(want.map(f => typeof f === 'string' ? f : f?.field).filter(Boolean))];
      if (!names.length) { return [src ?? true, src === false]; }
      if (src === false) { return [names, true]; }
      if (Array.isArray(src)) { return [[...src, ...names], false]; }
      if (typeof src === 'string') { return [[src, ...names], false]; }
      if (src && typeof src === 'object' && src.includes) { return [{ ...src, includes: [...src.includes, ...names] }, false]; }
      return [true, false];
    }

    #flatten (v, p, out) {
      if (v === null || v === undefined) { return; }
      if (Array.isArray(v)) {
        for (const item of v) { this.#flatten(item, p, out); }
      } else if (typeof v === 'object') {
        for (const key of Object.keys(v)) { this.#flatten(v[key], p ? `${p}.${key}` : key, out); }
      } else {
        (out[p] ??= []).push(v);
      }
    }

    // The *Tokens fields are only for searching, ES makes them with copy_to and never returns them
    // an object left empty by it is dropped too, like ES leaves out what it doesn't return; true when v is now empty
    #dropTokens (v) {
      if (!v || typeof v !== 'object') { return false; }
      if (Array.isArray(v)) {
        for (const item of v) { this.#dropTokens(item); }
        return false;
      }
      // one call per child, a session can be nested as deep as the library takes
      let dropped = false;
      for (const key of Object.keys(v)) {
        if (key.endsWith('Tokens')) {
          delete v[key];
          dropped = true;
        } else if (this.#dropTokens(v[key])) {
          delete v[key];
          dropped = true;
        }
      }
      return dropped && Object.keys(v).length === 0;
    }

    // A hit like ES gives one: fields are arrays by dotted name with dates as ISO strings, a number that isn't a
    // date ES could hold stays a number
    #hit (hit, keepSort, noSource) {
      this.#dropTokens(hit._source);
      const fields = Object.create(null);
      this.#flatten(hit._source ?? {}, '', fields);
      for (const [f, vals] of Object.entries(fields)) {
        if (this.#isDate(f)) { fields[f] = vals.map(v => typeof v === 'number' && Math.abs(v) <= 8.64e15 ? new Date(v).toISOString() : v); }
      }
      hit.fields = fields;
      if (noSource) { delete hit._source; }
      if (!keepSort) { delete hit.sort; }
      return hit;
    }

    // --------------------------------------------------------------------------
    // ES aggs as the library takes them: filter queries as trees, the viewer's terms scripts named, histogram intervals in ms
    async #aggs (aggs) {
      if (!aggs) { return undefined; }
      const out = {};
      for (const [aggName, agg] of Object.entries(aggs)) { out[aggName] = await this.#agg(agg); }
      return out;
    }

    async #agg (agg) {
      const subs = agg.aggregations ?? agg.aggs;
      const out = {};
      if (agg.filter) {
        out.filter = await this.#tree(agg.filter);
      } else if (agg.terms) {
        if (agg.terms.missing !== undefined) { throw unsupported('terms missing'); }
        out.terms = { ...agg.terms };
        if (agg.terms.script) {
          delete out.terms.script;
          out.terms._special = this.#termsScript(agg.terms.script);
        }
      } else if (agg.histogram || agg.date_histogram) {
        const isDate = !!agg.date_histogram;
        const h = agg.histogram ?? agg.date_histogram;
        if (h.time_zone !== undefined && !/^(UTC|Z|GMT|Etc\/UTC|[+-]00:?00)$/i.test(String(h.time_zone))) { throw unsupported(`time_zone ${h.time_zone}`); }
        if (h.hard_bounds && h.extended_bounds) {
          const toNum = (v) => typeof v === 'string' && !/^-?\d+(\.\d+)?$/.test(v) ? this.#EsQuery.parseDate(v) : Number(v);
          const [hb, eb] = [h.hard_bounds, h.extended_bounds];
          if ((hb.min !== undefined && eb.min !== undefined && toNum(eb.min) < toNum(hb.min)) || (hb.max !== undefined && eb.max !== undefined && toNum(eb.max) > toNum(hb.max))) {
            throw badRequest('Extended bounds have to be inside hard bounds');
          }
        }
        out[isDate ? 'date_histogram' : 'histogram'] = { field: h.field, interval: this.#interval(h, isDate), offset: this.#offset(h, isDate) };
      } else {
        const op = ['sum', 'min', 'max', 'avg', 'cardinality', 'value_count', 'percentiles'].find(o => agg[o]);
        if (!op) { throw unsupported(`aggregation ${Object.keys(agg).join(',')}`); }
        if (op === 'percentiles' && (!Array.isArray(agg.percentiles.percents) || !agg.percentiles.percents.length)) { throw unsupported('percentiles without percents'); }
        out[op] = agg[op];
      }
      if (subs) { out.aggs = await this.#aggs(subs); }
      return out;
    }

    // The painless scripts the viewer sends: the ip summary's source.ip and destination.ip, and ip.dst:port
    #termsScript (script) {
      const src = String(script.source ?? script).replace(/"/g, "'");
      if (src.includes("doc['source.ip']") && src.includes("doc['destination.ip']") && !src.includes('_')) { return 'ipBoth'; }
      if (src.includes("doc['destination.ip']") && src.includes("doc['destination.port']")) { return src.includes("'_'") ? 'ipPortU' : 'ipPort'; }
      throw unsupported('script terms aggregation');
    }

    // ES's offset, a number or for a date histogram a duration like '6h' or '-1d'; calendar weeks start on
    // Monday, the epoch was a Thursday
    #offset (histo, isDate) {
      let offset = 0;
      const o = histo.offset;
      // ES takes a numeric string only for a numeric histogram, a date one needs a duration
      if (typeof o === 'number' || (!isDate && typeof o === 'string' && /^-?\d+(\.\d+)?$/.test(o))) {
        offset = Number(o);
      } else if (o !== undefined) {
        const m = isDate && /^([+-]?)(\d+)(ms|s|m|h|d)$/.exec(String(o));
        if (!m) { throw unsupported(`histogram offset ${o}`); }
        offset = (m[1] === '-' ? -1 : 1) * Number(m[2]) * { ms: 1, s: 1000, m: 60000, h: 3600000, d: 86400000 }[m[3]];
      }
      // the old interval: 'week' is the calendar one too
      if (isDate && /^(1?w|week)$/.test(String(histo.calendar_interval ?? histo.interval ?? ''))) { offset += 4 * 86400000; }
      return offset;
    }

    #hardBounds (histo, interval, offset, isDate) {
      const toNum = (v) => typeof v === 'string' && !/^-?\d+(\.\d+)?$/.test(v) ? this.#EsQuery.parseDate(v) : Number(v);
      const round = (v) => isDate ? Math.floor((v - offset) / interval) * interval + offset : v;
      const { min, max } = histo.hard_bounds;
      return { lo: min === undefined ? -Infinity : round(toNum(min)), hi: max === undefined ? Infinity : round(toNum(max)) };
    }

    #interval (histo, isDate) {
      const iv = histo.fixed_interval ?? histo.calendar_interval ?? histo.interval;
      if (typeof iv === 'number') {
        if (!(Number.isFinite(iv) && iv > 0)) { throw badRequest(`histogram interval ${iv}`); }
        return iv;
      }
      const m = String(iv).match(/^(\d+)?(ms|s|m|h|d|w)$/) ?? String(iv).match(/^()(second|minute|hour|day|week)$/);
      if (!m) {
        if (!isDate && Number.isFinite(Number(iv)) && Number(iv) > 0) { return Number(iv); }
        throw unsupported(`histogram interval ${iv}`);
      }
      const unit = { ms: 1, s: 1000, second: 1000, m: 60000, minute: 60000, h: 3600000, hour: 3600000, d: 86400000, day: 86400000, w: 604800000, week: 604800000 }[m[2]];
      return (m[1] ? Number(m[1]) : 1) * unit;
    }

    // What the library leaves to here: min_doc_count 0 fills and histogram ordering
    #finishAggs (result, aggs) {
      if (!result || !aggs) { return; }
      for (const [aggName, agg] of Object.entries(aggs)) {
        const r = result[aggName];
        if (!r) { continue; }
        const subs = agg.aggregations ?? agg.aggs;
        const h = agg.histogram ?? agg.date_histogram;
        if (h && Array.isArray(r.buckets)) {
          const isDate = !!agg.date_histogram;
          const interval = this.#interval(h, isDate);
          const offset = this.#offset(h, isDate);
          // ES's default min_doc_count is 0, the viewer always asks for 1. The empty buckets fill the data's range
          // and extended_bounds, then hard_bounds drops what's outside it
          if (Number(h.min_doc_count ?? 0) === 0) { r.buckets = this.#fill(r.buckets, h, interval, offset, isDate, subs); }
          // like ES: a date histogram rounds the bounds down to their buckets and keeps min <= key < max, a numeric
          // one keeps the buckets whose key is from min to max
          if (h.hard_bounds) {
            const { lo, hi } = this.#hardBounds(h, interval, offset, isDate);
            r.buckets = r.buckets.filter(b => b.key >= lo && (isDate ? b.key < hi : b.key <= hi));
          }
          // every key of the order in turn, then the bucket key
          const keys = (Array.isArray(h.order) ? h.order : h.order ? [h.order] : []).filter(o => o && typeof o === 'object').map(o => {
            const [orderKey, orderDir] = Object.entries(o)[0];
            // m, or a percentile of m as m[99.0] (the viewer's) or m.99
            const pct = orderKey.match(/^(.+)\[([\d.]+)\]$/) ?? orderKey.match(/^(.+)\.(\d+(?:\.\d+)?)$/);
            const dir = String(orderDir?.order ?? orderDir).toLowerCase() === 'asc' ? 1 : -1;
            const val = (b) => {
              if (orderKey === '_key') { return b.key; }
              if (orderKey === '_count') { return b.doc_count; }
              if (pct && b[pct[1]]?.values) { return percentileValue(b[pct[1]].values, Number(pct[2])); }
              return b[orderKey]?.value ?? null;
            };
            return { dir, val };
          });
          if (keys.length) {
            r.buckets.sort((a, b) => {
              for (const { dir, val } of keys) {
                const x = val(a), y = val(b);
                // a bucket with no value for the metric is last either way, like ES
                if (x === null || y === null) {
                  if (x !== y) { return x === null ? 1 : -1; }
                  continue;
                }
                const d = (x - y) * dir;
                if (d) { return d; }
              }
              return a.key - b.key;
            });
          }
        }
        if (subs) {
          if (Array.isArray(r.buckets)) {
            for (const b of r.buckets) { this.#finishAggs(b, subs); }
          } else {
            this.#finishAggs(r, subs);
          }
        }
      }
    }

    // What ES answers for an agg over no docs: 0 for counts and sums, null for the other metrics, no buckets
    #emptyAgg (a) {
      if (a.terms) { return { doc_count_error_upper_bound: 0, sum_other_doc_count: 0, buckets: [] }; }
      if (a.histogram || a.date_histogram) { return { buckets: [] }; }
      if (a.filter) {
        const out = { doc_count: 0 };
        for (const [n, sub] of Object.entries(a.aggregations ?? a.aggs ?? {})) { out[n] = this.#emptyAgg(sub); }
        return out;
      }
      if (a.percentiles) { return { values: Object.fromEntries((a.percentiles.percents ?? []).map(p => [pctKey(Number(p)), null])) }; }
      return { value: a.sum || a.value_count || a.cardinality ? 0 : null };
    }

    #fill (buckets, histo, interval, offset, isDate, subs) {
      const bounds = histo.extended_bounds;
      const floor = (v) => Math.floor((v - offset) / interval) * interval + offset;
      const toNum = (v) => typeof v === 'string' ? this.#EsQuery.parseDate(v) : Number(v);
      let lo = buckets[0]?.key;
      let hi = buckets.at(-1)?.key;
      if (bounds?.min !== undefined) { lo = Math.min(lo ?? Infinity, floor(toNum(bounds.min))); }
      if (bounds?.max !== undefined) { hi = Math.max(hi ?? -Infinity, floor(toNum(bounds.max))); }
      if (lo === undefined || hi === undefined || !Number.isFinite(lo) || !Number.isFinite(hi)) { return buckets; }
      // like ES's search.max_buckets, an answer missing the empty buckets would be a wrong one
      if ((hi - lo) / interval >= MAX_FILL_BUCKETS) {
        throw badRequest(`Trying to create too many buckets. Must be less than or equal to: [${MAX_FILL_BUCKETS}], use a wider interval or min_doc_count 1`);
      }
      const have = new Map(buckets.map(b => [b.key, b]));
      const empty = Object.entries(subs ?? {}).map(([n, a]) => [n, () => this.#emptyAgg(a)]);
      const out = [];
      for (let k = lo; k <= hi; k += interval) {
        let b = have.get(k);
        if (!b) {
          b = { key: k, doc_count: 0 };
          if (isDate) { b.key_as_string = new Date(k).toISOString(); }
          for (const [n, value] of empty) { b[n] = value(); }
        }
        out.push(b);
      }
      return out;
    }

    // --------------------------------------------------------------------------
    async searchSessions (index, query = {}, options = {}) {
      const indices = await this.#resolve(index);
      const size = Math.max(0, Number(options.size ?? query.size ?? 10) || 0);
      const from = Math.max(0, Number(options.from ?? query.from ?? 0) || 0);
      const [source, noSource] = this.#source(query, options);
      const aggs = query.aggregations ?? query.aggs;
      const req = { indices, query: await this.#tree(query.query), sort: this.#sort(query.sort), from, size, _source: source };
      if (aggs) { req.aggs = await this.#aggs(aggs); }
      const result = indices.length ? await this.#search(req, options) : { hits: { total: 0, hits: [] }, aggregations: aggs ? await this.#emptyAggs(req.aggs) : undefined };
      result.hits.hits = result.hits.hits.map(h => this.#hit(h, query.sort !== undefined && query.sort !== null, noSource));
      this.#finishAggs(result.aggregations, aggs);
      return result;
    }

    // An empty search still answers its aggs
    async #emptyAggs (aggs) {
      const all = (await this.#allIndices()).filter(i => !i.error);
      // no aggregations at all, as the viewer's empty-result checks expect, rather than an empty object
      if (!all.length) { return undefined; }
      const out = await this.#call(arkstore().search, { indices: [all[0].index], query: { none: true }, size: 0, aggs });
      return out.aggregations;
    }

    /**
     * Deletes this prefix's sessions indices whose newest session is older than days, like
     * arkstoretool expire. days of 0 or less, or not a number, deletes nothing. Returns the indices deleted.
     */
    async expireSessions ({ days, now = Date.now() }) {
      if (!(days > 0) || !Number.isFinite(days)) { return []; }
      const before = now - days * 24 * 60 * 60 * 1000;
      const all = await this.#allIndices();
      const deleted = [];
      for (const i of all) {
        // an index with no segments yet is one being written
        if (i.error || !i.index.startsWith(`${this.#prefix}sessions3-`) || !(i.segments > 0) || !(i.maxLastPacket < before)) { continue; }
        if (await this.#deleteIndex(i.index)) { deleted.push(i.index); }
      }
      if (deleted.length) { await this.#listIndices(true); }
      return deleted;
    }

    async getSession (id, options = {}) {
      const result = await this.searchSessions(null, { query: { ids: { values: [id] } }, size: 1 }, options);
      return result.hits.hits[0];
    }

    async msearchSessions (index, queries, options = {}) {
      queries = queries.map(q => typeof q === 'string' ? JSON.parse(q) : q);
      const responses = await this.#searchShared(index, queries, options) ??
        await Promise.all(queries.map(q => this.searchSessions(index, q, options)));
      return { body: { responses } };
    }

    // SPIGraph's search for each value: the same aggregations and no sessions, only the query differs. The library
    // answers them together, reading the sessions once. Undefined when they aren't alike or it can't.
    async #searchShared (index, queries, options) {
      const aggs = queries[0]?.aggregations ?? queries[0]?.aggs;
      if (queries.length < 2 || !aggs || Number(options.size ?? 0) || Number(options.from ?? 0)) { return undefined; }
      const like = (q) => JSON.stringify({ ...q, query: undefined });
      const first = like(queries[0]);
      if (Number(queries[0].size ?? 10) !== 0 || Number(queries[0].from ?? 0) || queries.some(q => like(q) !== first)) { return undefined; }
      const indices = await this.#resolve(index);
      if (!indices.length) { return undefined; }
      const trees = await Promise.all(queries.map(q => this.#tree(q.query)));
      const req = { indices, size: 0, aggs: await this.#aggs(aggs) };
      const groups = [];
      for (let i = 0; i < trees.length; i += SHARED_SEARCHES) { groups.push({ ...req, queries: trees.slice(i, i + SHARED_SEARCHES) }); }
      const answers = await Promise.all(groups.map(g => this.#search(g, options)));
      if (answers.some(a => !a.responses)) { return undefined; }
      const responses = answers.flatMap(a => a.responses);
      for (const r of responses) { this.#finishAggs(r.aggregations, aggs); }
      return responses;
    }

    // --------------------------------------------------------------------------
    // An ES style scroll, each page the sessions after the last one read by lastPacket (or firstPacket) and _id
    async searchScroll (index, query, options, cb) {
      try {
        const result = options?.scroll ? await this.#startScroll(index, query, options) : await this.searchSessions(index, query, options);
        return cb ? cb(null, result) : result;
      } catch (err) {
        if (cb) { return cb(err); }
        throw err;
      }
    }

    ownsScroll (scrollId) {
      return typeof scrollId === 'string' && scrollId.startsWith(SCROLL_ID_PREFIX);
    }

    async scroll (scrollId) {
      return this.#readScroll(scrollId);
    }

    async clearScroll (scrollId) {
      const state = this.#scrolls.get(scrollId);
      if (!state) { return; }
      this.#scrolls.delete(scrollId);
      clearTimeout(state.timer);
    }

    // A scroll pages by time and _id, so a scroll sorted by another field comes back newest first instead
    #keyset (sort) {
      const timeSort = sort[0]?.field === 'firstPacket' || sort[0]?.field === 'lastPacket';
      const key = sort[0]?.field === 'firstPacket' ? 'firstPacket' : 'lastPacket';
      const order = timeSort ? (sort[0].order ?? 'desc') : 'desc';
      return [{ field: key, order }, { field: '_id', order }];
    }

    #after (tree, sort, last) {
      if (!last) { return tree; }
      const op = sort[0].order === 'desc' ? 'lt' : 'gt';
      const [k, id] = last;
      const idAfter = { field: 'id', op: 'range', value: [[op, id]] };
      // sessions without the time sort last either way, by _id: after the last one with it come all of them
      const missing = { not: { field: sort[0].field, op: 'exists' } };
      if (k === null || k === undefined) { return { and: [tree, missing, idAfter] }; }
      return { and: [tree, { or: [{ field: sort[0].field, op: 'range', value: [[op, k]] }, { and: [{ field: sort[0].field, op: 'eq', value: k }, idAfter] }, missing] }] };
    }

    // How a scroll pages: by key from the last hit for a time sort or none, the export's usual, skipping from with
    // the first page; any other sort by from and size in that order, with _id to keep equal values in one order
    #paging (sort, from) {
      if (!sort.length || sort[0].field === 'firstPacket' || sort[0].field === 'lastPacket') {
        return { sort: this.#keyset(sort), skip: from };
      }
      const offsetSort = sort.some(s => s.field === '_id') ? sort : [...sort, { field: '_id', order: 'asc' }];
      return { offsetSort, offset: from };
    }

    async #page (state, n) {
      let result;
      if (state.offsetSort) {
        result = await this.#search({ indices: state.indices, query: state.tree, sort: state.offsetSort, from: state.offset, size: n, _source: state.source });
        state.offset += result.hits.hits.length;
        return result;
      }
      if (state.skip) {
        result = await this.#search({ indices: state.indices, query: state.tree, sort: state.sort, from: state.skip, size: n, _source: state.source });
        state.skip = 0;
      } else {
        result = await this.#search({ indices: state.indices, query: this.#after(state.tree, state.sort, state.last), sort: state.sort, size: n, _source: state.source });
      }
      state.last = result.hits.hits.at(-1)?.sort ?? state.last;
      return result;
    }

    async #startScroll (index, query, options) {
      if (this.#scrolls.size >= MAX_SCROLLS) { throw badRequest(`more than ${MAX_SCROLLS} open scrolls`); }
      if (query.aggregations ?? query.aggs) { throw unsupported('aggregations in a scroll'); }
      const indices = await this.#resolve(index);
      if (!indices.length) { return { hits: { total: 0, hits: [] }, _scroll_id: this.#EsQuery.SCROLL_DONE }; }
      const [source, noSource] = this.#source(query, options);
      const id = SCROLL_ID_PREFIX + cryptoLib.randomUUID();
      this.#scrolls.set(id, {
        indices,
        tree: await this.#tree(query.query),
        ...this.#paging(this.#sort(query.sort), Math.max(0, Number(query.from ?? 0) || 0)),
        size: Math.min(Math.max(1, Number(query.size ?? 10) || 10), 10000),
        source,
        noSource,
        keepSort: query.sort !== undefined && query.sort !== null,
        keepAliveMs: scrollMs(options.scroll)
      });
      return this.#readScroll(id);
    }

    async #readScroll (scrollId) {
      const state = this.#scrolls.get(scrollId);
      if (!state) { throw badRequest(`scroll ${scrollId} is gone`, 404); }
      clearTimeout(state.timer);
      let result;
      try {
        result = await this.#page(state, state.size);
      } catch (err) {
        await this.clearScroll(scrollId);
        throw err;
      }
      // the total is counted with the first page
      state.total ??= result.hits.total;
      const hits = result.hits.hits;
      let id = scrollId;
      if (hits.length < state.size) {
        await this.clearScroll(scrollId);
        id = this.#EsQuery.SCROLL_DONE;
      } else {
        state.timer = setTimeout(() => this.clearScroll(scrollId), state.keepAliveMs);
        state.timer.unref?.();
      }
      return { _scroll_id: id, hits: { total: state.total, hits: hits.map(h => this.#hit(h, state.keepSort, state.noSource)) } };
    }

    async * searchScrollIterator (index, query, options = {}) {
      const indices = await this.#resolve(index);
      if (!indices.length) { return; }
      const [source, noSource] = this.#source(query, options);
      // the page's sort and from, so an export of a sorted or later page has the sessions the page shows
      const sort = this.#sort(query.sort);
      const state = { indices, tree: await this.#tree(query.query), source, ...this.#paging(sort, Math.max(0, Number(query.from ?? 0) || 0)) };
      let remaining = Number(query.size ?? 10000);
      const pageSize = Math.min(remaining || 2000, 2000);
      while (remaining > 0) {
        const n = Math.min(pageSize, remaining);
        const hits = (await this.#page(state, n)).hits.hits;
        if (!hits.length) { break; }
        remaining -= hits.length;
        yield { hits: { total: hits.length, hits: hits.map(h => this.#hit(h, false, noSource)) } };
        if (hits.length < n) { break; }
      }
    }

    // --------------------------------------------------------------------------
    // The viewer's changes go to the partition's overlay, the segments never change
    async #update (index, id, ops, nodes) {
      for (const indexName of await this.#resolve(index)) {
        const out = JSON.parse(await arkstore().update(this.#db, JSON.stringify({ index: indexName, id, nodes, ops })));
        if (out.status === 404) { continue; }
        if (out.error) { throw badRequest(out.error.reason ?? out.error.type, out.status ?? 500); }
        return { result: out.result };
      }
      throw badRequest(`Session ${id} not found`, 404);
    }

    // Like the ES painless scripts in viewer/db.es.js
    async addTagsToSession (index, id, tags) {
      return this.#update(index, id, [{ op: 'add', field: 'tags', values: tags }, { op: 'count', field: 'tagsCnt', of: 'tags' }]);
    }

    async removeTagsFromSession (index, id, tags) {
      return this.#update(index, id, [{ op: 'remove', field: 'tags', values: tags }, { op: 'count', field: 'tagsCnt', of: 'tags', dropEmpty: true }]);
    }

    async addHuntToSession (index, id, huntId, huntName, nodes) {
      return this.#update(index, id, [{ op: 'append', field: 'huntId', values: [huntId] }, { op: 'append', field: 'huntName', values: [huntName] }], nodes);
    }

    async removeHuntFromSession (index, id, huntId, huntName) {
      return this.#update(index, id, [{ op: 'remove', field: 'huntId', values: [huntId] }, { op: 'remove', field: 'huntName', values: [huntName] }]);
    }

    async addDetectionToSession (index, id, entry) {
      return this.#update(index, id, [{ op: 'append', field: 'detection', values: [entry] }, { op: 'count', field: 'detectionCnt', of: 'detection' }]);
    }

    async updateSession (index, id, doc) {
      if (doc.doc) { return this.#update(index, id, Object.entries(doc.doc).map(([field, value]) => ({ op: 'set', field, value }))); }
      const source = doc.script?.source ?? '';
      const params = doc.script?.params ?? {};
      if (params.tags && source.includes('ctx._source.tags.add')) { return this.addTagsToSession(index, id, params.tags); }
      if (params.tags && source.includes('ctx._source.tags.remove')) { return this.removeTagsFromSession(index, id, params.tags); }
      if (params.huntId && source.includes('huntId.add')) { return this.addHuntToSession(index, id, params.huntId, params.huntName); }
      if (params.huntId && source.includes('huntId.remove')) { return this.removeHuntFromSession(index, id, params.huntId, params.huntName); }
      if (params.entry && source.includes('detection.add')) { return this.addDetectionToSession(index, id, params.entry); }
      throw unsupported('update script');
    }

    async deleteDocument (index, id) {
      try {
        return await this.#update(index, id, [{ op: 'delete' }]);
      } catch (err) {
        if (err.statusCode === 404) { return { result: 'not_found' }; }
        throw err;
      }
    }

    async numberOfDocuments (index) {
      const names = new Set(await this.#resolve(index ?? `${this.#prefix}sessions3-*`));
      const count = (await this.#listIndices()).filter(i => names.has(i.index)).reduce((a, i) => a + (i.docs ?? 0), 0);
      return { count };
    }

    async getMinValue (index, field) {
      return { body: await this.searchSessions(index, { size: 0, aggs: { min: { min: { field } } } }) };
    }

    // Partitions and segments appear as capture writes, so a miss may be a session written since the last refresh,
    // into a partition already listed as often as a new one: always worth the one retry
    async refreshForNotFoundRetry () {
      arkstore().refresh(this.#db);
      await this.#listIndices(true);
      return true;
    }

    async listIndices (index) {
      return this.#resolve(index);
    }

    // The health check without OpenSearch/Elasticsearch, reading the partitions is the db answering
    get dbName () { return 'arkstore'; }
    async serverVersion () {
      const indices = await this.#listIndices(true);
      return `segment format 01, ${indices.length} partitions`;
    }

    getSessionIndices () {
      return [`${this.#prefix}sessions3-*`];
    }

    // The partitions whose period overlaps the time range, like the ES indices
    async getIndices (startTime, stopTime, bounding, rotateIndex) {
      const names = await this.#resolve(`${this.#prefix}sessions3-*`);
      const out = [];
      let hourLen = 12 * 3600;
      if (rotateIndex === 'hourly') { hourLen = 3600; } else if (rotateIndex?.startsWith('hourly')) { hourLen = +rotateIndex.substring(6) * 3600; }
      for (const indexName of names) {
        const s = indexName.substring(`${this.#prefix}sessions3-`.length);
        const year = (+s[0] >= 6 ? 1900 : 2000) + (+s.substring(0, 2));
        let start; let len;
        if (s[2] === 'w') {
          // week w is day of the year 7w to 7w + 6 like capture names it, Jan 1 is day 1
          start = Date.UTC(year, 0, (+s.substring(3, 5)) * 7 + 1) / 1000; len = 7 * 86400;
        } else if (s[2] === 'm') {
          start = Date.UTC(year, +s.substring(3, 5) - 1, 1) / 1000; len = 31 * 86400;
        } else if (s.length === 6) {
          start = Date.UTC(year, +s.substring(2, 4) - 1, +s.substring(4, 6)) / 1000; len = 86400;
        } else if (/^\d{6}h\d{2}$/.test(s)) {
          start = Date.UTC(year, +s.substring(2, 4) - 1, +s.substring(4, 6), +s.substring(7, 9)) / 1000; len = hourLen;
        } else {
          out.push(indexName);
          continue;
        }
        const slack = bounding === 'last' || !bounding ? 0 : len;
        if (start + len > startTime - slack && start <= stopTime + slack) { out.push(indexName); }
      }
      // oldest first like ES's, the spi view keeps the last spiDataMaxIndices
      out.sort();
      return out.length ? out.join(',') : `${this.#prefix}sessions3-*`;
    }

    // Session docs with index and _id, like capture writes them. The ip fields come from the viewer's fields. Buffered
    // like capture's writes, unless refresh: the viewer's own write, searched for right after.
    async writeSessions (docs, { refresh } = {}) {
      if (!docs.length) { return; }
      if (this.#closed) { throw new Error('arkstore sessions: closed'); }
      // the ip fields, set again when they change, the tee's come once it has asked es
      const types = {};
      for (const [exp, f] of Object.entries(this.#fieldsMap() ?? {})) {
        if (f?.type === 'ip') { types[f.dbField ?? exp] = 'ip'; }
      }
      const typesJson = JSON.stringify(types);
      if (this.#h.typesSet !== typesJson) {
        arkstore().setTypes(this.#db, typesJson);
        this.#h.typesSet = typesJson;
      }
      const w = this.#write;
      // a partition the library can't make would fail every flush from then on, and one outside the sessions
      // indices would never be searched, so those docs are refused like the library's bad docs
      const good = docs.filter(d => this.#writable(d?.index));
      if (good.length < docs.length) {
        const bad = docs.find(d => !this.#writable(d?.index));
        const msg = `${docs.length - good.length} docs with an index that isn't ${this.#prefix}sessions3-<name> skipped, like ${JSON.stringify(String(bad?.index)).slice(0, 100)}`;
        if (!good.length) { throw badRequest(msg); }
        console.log('arkstore sessions:', msg);
      }
      try {
        await this.#writeCall(() => arkstore().ingest(this.#db, good.map(d => JSON.stringify(d)).join('\n') + '\n'));
      } catch (err) {
        // a bad doc is skipped and the rest buffered: thrown only when none were, a caller that retried would write
        // the good ones twice
        const skipped = parseInt(/^(\d+) bad docs skipped, the rest buffered/.exec(err.message)?.[1]);
        if (!(skipped < good.length)) {
          if (skipped > 0) { this.#droppedAdjust -= skipped; }
          throw err;
        }
        console.log('arkstore sessions:', err.message.slice(0, 500));
      }
      // the docs refused here count as dropped only once the batch isn't thrown back
      this.#droppedAdjust += docs.length - good.length;
      w.pending += good.length;
      // the buffer holds other callers' sessions too, and a failed flush keeps them for the next, so its failure is
      // logged instead of failing this batch, which would be written twice
      const logFlush = err => console.log(`arkstore sessions: writing the buffered sessions failed, kept to try again (dropped after ${FLUSH_TRIES} failed flushes, ${this.droppedSessions()} so far)`, err.message);
      if (refresh) {
        await this.#flushWrites();
      } else if (w.pending >= w.flushDocs) {
        await this.#flushWrites().catch(logFlush);
      } else {
        w.flushTimer ??= setTimeout(() => this.#flushWrites().catch(logFlush), w.flushMs);
      }
      // merges run beside the writes like capture's, one at a time
      w.mergeTimer ??= setInterval(() => {
        if (w.merging || this.#closed) { return; }
        // said when it changes, a damaged segment fails every pass the same way
        w.merging = arkstore().merge(this.#db, null, w.mergeRows, true)
          .then(() => { w.mergeError = undefined; }, (err) => {
            if (err.message !== w.mergeError) { console.log('arkstore sessions: merge failed', err.message); }
            w.mergeError = err.message;
          })
          .finally(() => { w.merging = undefined; });
      }, w.mergeMs).unref();
    }

    // What the library names partitions, the rest of an index's name is the period
    #writable (index) {
      const start = `${this.#prefix}sessions3-`;
      // only what an index pattern can name, a *, comma or space would make a partition no search can ask for
      // and not db.pl's -shrink or -reindex, migrate.js folds those into the day's own name going to OpenSearch
      return typeof index === 'string' && index.length <= 200 && index.startsWith(start) && !index.startsWith('.') &&
        /^[A-Za-z0-9_-]+$/.test(index.slice(start.length)) && !/-(shrink|reindex)$/.test(index);
    }

    // The sessions writeSessions took but that were never written: bad docs skipped from a batch it didn't throw for,
    // and those the library gave up on after FLUSH_TRIES failed flushes. Counted since the handle was opened.
    droppedSessions () {
      return (arkstore().dropped?.(this.#db) ?? 0) + this.#droppedAdjust;
    }

    #writeCall (fn) {
      const p = this.#write.chain.then(fn);
      this.#write.chain = p.catch(() => {});
      return p;
    }

    async #flushWrites () {
      const w = this.#write;
      clearTimeout(w.flushTimer);
      w.flushTimer = undefined;
      if (!w.pending) { return; }
      const n = w.pending;
      w.pending = 0;
      try {
        await this.#writeCall(() => arkstore().flush(this.#db));
      } catch (err) {
        // the library keeps what it couldn't write, so the next flush tries again even with no new sessions
        w.pending += n;
        if (!this.#closed) { w.flushTimer ??= setTimeout(() => this.#flushWrites().catch(() => {}), w.flushMs); }
        throw err;
      }
      this.#indices = undefined;
    }

    // esProxy's startup check that the tee can write: the directory has to take a new file, as a partition will
    async checkWriteSessions () {
      await arkstore().indices(this.#db);
      const probe = path.join(this.#h.dir, `.arkstore-write-check.${process.pid}`);
      try {
        fs.rmSync(probe, { force: true });
        fs.writeFileSync(probe, '', { flag: 'wx', mode: 0o600 });
      } catch (err) {
        throw Object.assign(new Error(`arkstore sessions: can't write in ${this.#h.dir}: ${err.message}`), { statusCode: 500 });
      } finally {
        fs.rmSync(probe, { force: true });
      }
    }

    // Everything buffered written now, so an update finds it (the tee's last hunt updates before it closes)
    async flushSessions () {
      await this.#write.chain;
      this.#write.pending ||= 1;
      await this.#flushWrites();
    }

    async close () {
      if (this.#closed) { return; }
      this.#closed = true;
      if (!this.#handle) { return; }
      clearInterval(this.#write.mergeTimer);
      // the ingests already started finish first, then everything buffered is written; searches still out hold the
      // library's handle open until they finish
      await this.#write.chain;
      this.#write.pending ||= 1;
      await this.#flushWrites().catch(err => console.log('arkstore sessions: writing the buffered sessions failed', err.message));
      await this.#write.merging;
      await Promise.all([...this.#scrolls.keys()].map(id => this.clearScroll(id)));
      closeDir(this.#h);
    }
  }

  return ArkstoreSessions;
}

module.exports = { defineSessions };
