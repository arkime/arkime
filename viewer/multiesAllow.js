/******************************************************************************/
/* multiesAllow.js -- What /api/multies (apiMulties.js) lets multies ask for. An
 *                    allow list: what a multi viewer sends, anything else is refused
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */

'use strict';

const { isDeepStrictEqual } = require('util');
const sjson = require('secure-json-parse');
const ArkimeUtil = require('../common/arkimeUtil');
const DbESImpl = require('./db.es.js');
const DetectionWriter = require('./detectionWriter');
const { updateFields } = require('./multiesClusterDb');

const refuse = (msg) => Object.assign(new Error(`Not allowed from multies: ${ArkimeUtil.sanitizeStr(msg)}`), { statusCode: 400 });

const isObject = ArkimeUtil.isPlainObject;
const isScalar = (v) => v === null || ['string', 'number', 'boolean'].includes(typeof v);
const isCount = (v) => (typeof v === 'number' || typeof v === 'string') && /^\d+$/.test(String(v)) && Number.isSafeInteger(Number(v));
const isStrings = (v) => ArkimeUtil.isString(v, 0) || (Array.isArray(v) && v.every(item => ArkimeUtil.isString(item, 0)));
const listOf = (v) => Array.isArray(v) ? v : [v];

function checkKeys (obj, allowed, what) {
  if (!isObject(obj)) { throw refuse(`${what} that isn't an object`); }
  const bad = Object.keys(obj).find(key => !allowed.has(key));
  if (bad !== undefined) { throw refuse(`${what} ${bad}`); }
}

function onlyEntry (obj, what) {
  if (!isObject(obj)) { throw refuse(`${what} that isn't an object`); }
  const entries = Object.entries(obj);
  if (entries.length !== 1) { throw refuse(`${what} with ${entries.length} keys`); }
  return entries[0];
}

// ----------------------------------------------------------------------------
// Scripts run with the viewer's OpenSearch/Elasticsearch credential, so only the viewer's own do. Whitespace is
// ignored, another version may indent them differently, and it's this viewer's copy that runs.
// ----------------------------------------------------------------------------
const normScript = (source) => source.replace(/\s+/g, ' ').trim();
const scriptMap = (names, scripts) => new Map(names.map(key => [normScript(scripts[key]), key]));

const QUERY_SCRIPTS = scriptMap(['fieldStartsWith'], DbESImpl.SEARCH_SCRIPTS);
const TERMS_SCRIPTS = scriptMap(['ipDstPort', 'ipSrcDst', 'ipDstPortValues'], DbESImpl.SEARCH_SCRIPTS);
// Hunts and detections change sessions from the cluster's own viewers, a multi viewer only tags
const UPDATE_SCRIPTS = scriptMap(['addTagsToSession', 'removeTagsFromSession'], DbESImpl.SESSION_SCRIPTS);

const SCRIPT_KEYS = new Set(['source', 'lang', 'params']);
function scriptName (script, known) {
  checkKeys(script, SCRIPT_KEYS, 'script');
  const scriptKey = ArkimeUtil.isString(script.source) ? known.get(normScript(script.source)) : undefined;
  if (scriptKey === undefined || (script.lang ?? 'painless') !== 'painless') { throw refuse('script'); }
  return scriptKey;
}

// ----------------------------------------------------------------------------
// Sessions searches
// ----------------------------------------------------------------------------
const BOOL_KEYS = new Set(['filter', 'must', 'must_not', 'should', 'minimum_should_match']);
const RANGE_KEYS = new Set(['gt', 'gte', 'lt', 'lte', 'from', 'to', 'include_lower', 'include_upper', 'format', 'boost', 'relation', 'time_zone']);
// { clause: { field: value or { these } } }
const FIELD_CLAUSES = {
  term: new Set(['value', 'boost', 'case_insensitive']),
  prefix: new Set(['value', 'boost', 'case_insensitive']),
  wildcard: new Set(['value', 'boost', 'case_insensitive']),
  regexp: new Set(['value', 'boost', 'case_insensitive', 'flags']),
  match: new Set(['query', 'boost', 'operator']),
  match_phrase: new Set(['query', 'boost', 'slop'])
};
const LOOKUP_KEYS = new Set(['index', 'id', 'path']);
const LOOKUP_PATHS = new Set(['ip', 'string', 'number']);
const FIELD_KEY = new Set(['field']);
const VALUES_KEY = new Set(['values']);
const NO_KEYS = new Set();

function checkTerms (clause, lookupsIndex) {
  const [, value] = onlyEntry(clause, 'terms');
  if (Array.isArray(value)) {
    if (!value.every(isScalar)) { throw refuse('terms value'); }
    return;
  }
  // A $shortcut. A terms lookup reads a doc of the index it names, so it can only be the shortcuts
  checkKeys(value, LOOKUP_KEYS, 'terms lookup');
  if (value.index !== 'MULTIPREFIX_lookups' || !ArkimeUtil.isString(value.id) || !LOOKUP_PATHS.has(value.path)) { throw refuse('terms lookup'); }
  // Where they are in OpenSearch/Elasticsearch, the other sessions dbs go by the id alone
  if (lookupsIndex !== undefined) { value.index = lookupsIndex; }
}

function checkClause (query, lookupsIndex) {
  const [type, clause] = onlyEntry(query, 'query');
  switch (type) {
  case 'match_all':
  case 'match_none':
    return checkKeys(clause, NO_KEYS, type);
  case 'exists':
    checkKeys(clause, FIELD_KEY, type);
    if (!ArkimeUtil.isString(clause.field)) { throw refuse('exists field'); }
    return;
  case 'ids':
    checkKeys(clause, VALUES_KEY, type);
    if (!isStrings(clause.values)) { throw refuse('ids values'); }
    return;
  case 'terms':
    return checkTerms(clause, lookupsIndex);
  case 'bool':
    checkKeys(clause, BOOL_KEYS, type);
    for (const [key, part] of Object.entries(clause)) {
      if (key === 'minimum_should_match') {
        if (!isScalar(part)) { throw refuse(key); }
      } else {
        listOf(part).forEach(item => checkClause(item, lookupsIndex));
      }
    }
    return;
  case 'range': {
    const [, range] = onlyEntry(clause, type);
    checkKeys(range, RANGE_KEYS, type);
    if (!Object.values(range).every(isScalar)) { throw refuse('range value'); }
    return;
  }
  case 'script': {
    checkKeys(clause, new Set(['script']), 'script query');
    const key = scriptName(clause.script, QUERY_SCRIPTS);
    const { field, prefix, ...others } = clause.script.params ?? {};
    if (!ArkimeUtil.isString(field) || !ArkimeUtil.isString(prefix, 0) || Object.keys(others).length) { throw refuse('script params'); }
    clause.script = { source: DbESImpl.SEARCH_SCRIPTS[key], lang: 'painless', params: { field, prefix } };
    return;
  }
  }
  if (!Object.hasOwn(FIELD_CLAUSES, type)) { throw refuse(`query ${type}`); }
  const [, value] = onlyEntry(clause, type);
  if (isScalar(value)) { return; }
  checkKeys(value, FIELD_CLAUSES[type], type);
  if (!Object.values(value).every(isScalar)) { throw refuse(`${type} value`); }
}

const METRIC_KEYS = new Set(['field', 'missing']);
const AGG_KEYS = {
  terms: new Set(['field', 'script', 'size', 'shard_size', 'order', 'min_doc_count', 'include', 'exclude', 'missing']),
  histogram: new Set(['field', 'interval', 'min_doc_count', 'order', 'offset', 'missing']),
  cardinality: new Set(['field', 'precision_threshold']),
  percentiles: new Set(['field', 'percents', 'keyed', 'tdigest', 'hdr']),
  sum: METRIC_KEYS,
  avg: METRIC_KEYS,
  min: METRIC_KEYS,
  max: METRIC_KEYS,
  value_count: METRIC_KEYS,
  stats: METRIC_KEYS
};

// Plain data: what an order, a percentile's settings or an include list is made of
function isData (value, depth = 0) {
  if (isScalar(value)) { return true; }
  if (depth === 3 || typeof value !== 'object') { return false; }
  return Object.values(value).every(item => isData(item, depth + 1));
}

function checkAggs (aggs, lookupsIndex) {
  if (!isObject(aggs)) { throw refuse('aggregations that aren\'t an object'); }
  for (const agg of Object.values(aggs)) {
    if (!isObject(agg)) { throw refuse('aggregation that isn\'t an object'); }
    const { aggs: sub, aggregations: sub2, ...rest } = agg;
    for (const item of [sub, sub2]) { if (item !== undefined) { checkAggs(item, lookupsIndex); } }

    const [type, config] = onlyEntry(rest, 'aggregation');
    if (type === 'filter') {
      checkClause(config, lookupsIndex);
      continue;
    }
    if (!Object.hasOwn(AGG_KEYS, type)) { throw refuse(`aggregation ${type}`); }
    checkKeys(config, AGG_KEYS[type], `aggregation ${type}`);
    for (const [key, value] of Object.entries(config)) {
      if (key === 'script') {
        const known = scriptName(value, TERMS_SCRIPTS);
        if (value.params !== undefined) { throw refuse('script params'); }
        config.script = { source: DbESImpl.SEARCH_SCRIPTS[known], lang: 'painless' };
      } else if (key === 'field' ? !ArkimeUtil.isString(value) : !isData(value)) {
        throw refuse(`aggregation ${type} ${key}`);
      }
    }
  }
}

const SORT_KEYS = new Set(['order', 'missing', 'unmapped_type']);
function checkSort (sort) {
  for (const item of listOf(sort)) {
    if (ArkimeUtil.isString(item)) {
      if (item === '_script') { throw refuse('sort _script'); }
      continue;
    }
    if (!isObject(item)) { throw refuse('sort'); }
    for (const [field, spec] of Object.entries(item)) {
      if (field === '_script') { throw refuse('sort _script'); }
      if (ArkimeUtil.isString(spec)) { continue; }
      checkKeys(spec, SORT_KEYS, 'sort');
      if (!Object.values(spec).every(isScalar)) { throw refuse('sort'); }
    }
  }
}

const isBool = (v) => typeof v === 'boolean';
const SEARCH_CHECKS = {
  query: (v, lookupsIndex) => checkClause(v, lookupsIndex),
  aggs: (v, lookupsIndex) => checkAggs(v, lookupsIndex),
  aggregations: (v, lookupsIndex) => checkAggs(v, lookupsIndex),
  sort: checkSort,
  size: isCount,
  timeout: (v) => ArkimeUtil.isString(v) && /^\d{1,9}(ms|s|m)$/.test(v),
  terminate_after: isCount,
  from: isCount,
  _source: (v) => isBool(v) || isStrings(v),
  fields: isStrings,
  docvalue_fields: isStrings,
  track_total_hits: (v) => isBool(v) || isCount(v),
  profile: isBool
};

/**
 * Throws unless a sessions search is one a multi viewer makes. Its scripts and shortcut lookups are changed to this
 * viewer's own.
 * @param {object} body - the search body
 * @param {string} [lookupsIndex] - the OpenSearch/Elasticsearch index with the shortcuts, when the sessions are in one
 * @ignore
 */
function checkSearch (body, lookupsIndex) {
  if (!isObject(body)) { throw refuse('search without a query'); }
  for (const [key, value] of Object.entries(body)) {
    if (!Object.hasOwn(SEARCH_CHECKS, key)) { throw refuse(`search ${key}`); }
    if (SEARCH_CHECKS[key](value, lookupsIndex) === false) { throw refuse(`search ${key} value`); }
  }
}

/**
 * The sessions backend call an update is for, so nothing of the request but the tags reaches the db
 * @param {object} doc - the update body
 * @returns {object} { method, tags }
 * @ignore
 */
function sessionUpdate (doc) {
  checkKeys(doc, new Set(['script']), 'session update');
  const method = scriptName(doc.script, UPDATE_SCRIPTS);
  const { tags, ...others } = doc.script.params ?? {};
  if (!ArkimeUtil.isStringArray(tags) || !tags.length || Object.keys(others).length) { throw refuse('session update params'); }
  return { method, tags };
}

// ----------------------------------------------------------------------------
// The cluster db. capture and the cluster's own viewers write the rest: a files doc says which path on disk a viewer
// reads packets from, a fields one how every viewer builds a query.
// ----------------------------------------------------------------------------
const READ = new Set(['files', 'stats', 'dstats', 'fields', 'hunts', 'queries', 'history', 'detections']);
const CLUSTER_OPS = {
  search: READ,
  count: READ,
  get: READ,
  refresh: READ,
  index: new Set(['hunts']),
  update: new Set(['hunts', 'detections']),
  delete: new Set(['hunts', 'history']),
  history: new Set(['history'])
};
const NEEDS_ID = new Set(['get', 'update', 'delete']);
const CREATES = new Set(['index', 'history']); // never with an id, that would replace a doc

// Only the cluster's own viewer runs a hunt, one that says it is running holds up the others
const HUNT_STATUSES = new Set(['queued', 'paused', 'finished']);
const HUNT_QUERY_KEYS = new Set(['expression', 'startTime', 'stopTime', 'view']);
// What HuntAPIs.createHunt makes, and what a user changes later: never whose it is or what it searches
const HUNT_KEYS = new Set(['name', 'size', 'search', 'searchType', 'type', 'src', 'dst', 'totalSessions', 'created', 'status', 'userId',
  'matchedSessions', 'searchedSessions', 'query', 'description', 'roles', 'users', 'live', 'interval', 'detection', 'notifier']);
const HUNT_UPDATE_KEYS = new Set(['status', 'errors', 'caughtUp', 'description', 'roles', 'users', 'interval', 'detection', 'removed']);
const DETECTION_UPDATE_KEYS = new Set(['triage']);

const isText = (v) => ArkimeUtil.isString(v, 0);
const isNumber = (v) => typeof v === 'number' && Number.isFinite(v);
const isWhole = (v) => Number.isSafeInteger(v) && v >= 0;
const isOneOf = (...values) => (v) => values.includes(v);

// The settings DetectionWriter.parseSettings makes, it changes nothing in ones it made
function isDetection (v) {
  try {
    const settings = DetectionWriter.parseSettings(v);
    return Object.entries(v).every(([key, value]) => Object.hasOwn(settings, key) && isDeepStrictEqual(settings[key], value));
  } catch (err) {
    return false;
  }
}

// The values HuntAPIs.createHunt and updateHunt let a hunt have, any of them can be missing or null but the REQUIRED
const HUNT_CHECKS = {
  name: isText,
  size: (v) => isWhole(v) && v > 0,
  search: (v) => ArkimeUtil.isString(v),
  searchType: isOneOf('ascii', 'asciicase', 'hex', 'regex', 'hexregex'),
  type: isOneOf('raw', 'reassembled'),
  src: isScalar,
  dst: isScalar,
  totalSessions: isWhole,
  created: isWhole,
  status: (v) => HUNT_STATUSES.has(v),
  // The hunt runs as this user
  userId: (v) => ArkimeUtil.isString(v) && !v.startsWith('role:'),
  matchedSessions: isWhole,
  searchedSessions: isWhole,
  query: isObject, // and HUNT_QUERY_CHECKS
  description: isText,
  roles: (v) => ArkimeUtil.isStringArray(v, 0),
  users: (v) => ArkimeUtil.isStringArray(v, 0),
  live: isBool,
  interval: (v) => isWhole(v) && v >= 1 && v <= 1440,
  detection: isDetection,
  notifier: isText,
  errors: (v) => Array.isArray(v) && v.every(err => isObject(err) && Object.values(err).every(isScalar)),
  caughtUp: isWhole,
  removed: isBool
};
const HUNT_QUERY_CHECKS = { expression: isText, startTime: isNumber, stopTime: isNumber, view: isText };
const HUNT_REQUIRED = ['name', 'size', 'search', 'searchType', 'type', 'status', 'userId'];
const HUNT_QUERY_REQUIRED = ['startTime', 'stopTime'];

function checkValues (obj, checks, required, what) {
  for (const key of required) { if (obj[key] === undefined || obj[key] === null) { throw refuse(`${what} without ${key}`); } }
  for (const [key, value] of Object.entries(obj)) {
    if (value !== undefined && value !== null && !checks[key](value)) { throw refuse(`${what} ${key} value`); }
  }
}

function checkHunt (hunt) {
  checkKeys(hunt, HUNT_KEYS, 'hunt');
  checkKeys(hunt.query, HUNT_QUERY_KEYS, 'hunt query');
  checkValues(hunt, HUNT_CHECKS, HUNT_REQUIRED, 'hunt');
  checkValues(hunt.query, HUNT_QUERY_CHECKS, HUNT_QUERY_REQUIRED, 'hunt query');
  if (hunt.status !== 'queued') { throw refuse('hunt status'); }
}

/**
 * Throws unless a cluster db request is one a multi viewer makes
 * @param {string} op - the MultiesClusterDb.answer operation
 * @param {object} request - { collection, id, query, body }, body is the json text of the OpenSearch/Elasticsearch request
 * @ignore
 */
function checkCluster (op, { collection, id, query, body }) {
  if (!Object.hasOwn(CLUSTER_OPS, op)) { throw refuse(`operation ${op}`); }
  if (!CLUSTER_OPS[op].has(collection)) { throw refuse(`${op} of ${collection}`); }
  if (id !== undefined && !ArkimeUtil.isString(id)) { throw refuse('id'); }
  if (NEEDS_ID.has(op) && id === undefined) { throw refuse(`${op} without an id`); }
  if (CREATES.has(op) && id !== undefined) { throw refuse(`${op} with an id`); }
  if (query !== undefined && !isObject(query)) { throw refuse('query'); }
  if (body !== undefined && !ArkimeUtil.isString(body, 0)) { throw refuse('body'); }

  let doc;
  try {
    // Refuses a __proto__, which the db client wouldn't read back
    doc = body ? sjson.parse(body) : {};
  } catch (err) {
    throw refuse('body that isn\'t json');
  }
  if (!isObject(doc)) { throw refuse('body that isn\'t an object'); }

  switch (op) {
  case 'search':
    for (const key of ['size', 'from']) { if (doc[key] !== undefined && !isCount(doc[key])) { throw refuse(`search ${key} value`); } }
    break;
  case 'index':
    checkHunt(doc);
    break;
  case 'history':
    // The same as esProxy asks of a sensor's viewer
    if (!['userId', 'api', 'method'].every(key => ArkimeUtil.isString(doc[key])) || typeof doc.timestamp !== 'number') { throw refuse('history doc'); }
    break;
  case 'update': {
    const fields = updateFields(doc);
    checkKeys(fields, collection === 'hunts' ? HUNT_UPDATE_KEYS : DETECTION_UPDATE_KEYS, `${collection} update`);
    if (collection === 'hunts') { checkValues(fields, HUNT_CHECKS, Object.hasOwn(fields, 'status') ? ['status'] : [], 'hunts update'); }
    if (collection === 'detections' && !isObject(fields.triage)) { throw refuse('detections triage'); }
    break;
  }
  }
}

module.exports = { checkSearch, sessionUpdate, checkCluster };
