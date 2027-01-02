/******************************************************************************/
/* multiesViewer.js -- A multiESNodes cluster multies reaches through its viewer's
 *                     /api/multies endpoint (apiMulties.js) instead of its dbs
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */

'use strict';

const http = require('http');
const https = require('https');
const v8 = require('v8');
const Auth = require('../common/auth');
const ArkimeUtil = require('../common/arkimeUtil');

const PING_TIMEOUT = 3000;
const MAX_ANSWER = 256 * 1024 * 1024;
const SMALL_ANSWER = 1024 * 1024; // for the operations that only have a number or a status to say
const SMALL_OPS = new Set(['ping', 'sessions/count', 'sessions/update', 'cluster/count', 'cluster/update', 'cluster/delete', 'cluster/index', 'cluster/history', 'cluster/refresh']);
const CHECK_MEMORY = 4 * 1024 * 1024;
const VALUE_MEMORY = 100; // bytes a small value or object can take once parsed, however short its json

const isObject = ArkimeUtil.isPlainObject;

// Would parsing it, and working on the result, leave too little memory. [{},{},...] takes over 20 times its size
function tooBigToParse (data) {
  if (data.length < CHECK_MEMORY) { return false; }
  let values = 0;
  for (let i = 0; i < data.length; i++) {
    const c = data[i];
    if (c === 0x2c || c === 0x7b || c === 0x5b) { values++; } // , { [
  }
  const { heap_size_limit: limit, used_heap_size: used } = v8.getHeapStatistics();
  return used + 2 * (data.length + values * VALUE_MEMORY) > limit * 0.8;
}

const isCount = (n) => Number.isFinite(n) && n >= 0;

function checkAggs (asked, aggs) {
  const result = {};
  for (const [aggName, config] of Object.entries(asked ?? {})) {
    const agg = Object.hasOwn(aggs, aggName) ? aggs[aggName] : undefined;
    if (agg === undefined) { continue; }
    const subs = config.aggregations ?? config.aggs;
    if (!isObject(agg)) { throw new Error('bad aggregation'); }
    if (config.filter) {
      if (!isCount(agg.doc_count)) { throw new Error('bad aggregation'); }
      result[aggName] = { doc_count: agg.doc_count, ...checkAggs(subs, agg) };
      continue;
    }
    if (agg.buckets !== undefined) {
      if (!Array.isArray(agg.buckets) || !agg.buckets.every(b => isObject(b) && ['string', 'number', 'boolean'].includes(typeof b.key) && isCount(b.doc_count))) { throw new Error('bad buckets'); }
      if (subs) { for (const bucket of agg.buckets) { Object.assign(bucket, checkAggs(subs, bucket)); } }
    } else if (config.terms || config.histogram || (agg.value !== undefined && agg.value !== null && typeof agg.value !== 'number')) {
      throw new Error('bad aggregation');
    }
    result[aggName] = agg;
  }
  return result;
}

// What it answers is merged with the other clusters', so it has to look like an answer to query. Anything else would fail
// or hang the searches of them all.
function checkSearch (query, result) {
  const hits = result.hits;
  if (!isObject(hits)) { throw new Error('the viewer\'s answer has no hits'); }
  hits.hits ??= [];
  const sorts = !query.sort ? 0 : Array.isArray(query.sort) ? query.sort.length : 1;
  if (!Array.isArray(hits.hits) || !hits.hits.every(hit => isObject(hit) && ArkimeUtil.isString(hit._id) &&
    (hit._source === undefined || isObject(hit._source)) && (hit.fields === undefined || isObject(hit.fields)) &&
    (!sorts || (Array.isArray(hit.sort) && hit.sort.length === sorts && hit.sort.every(v => v === null || typeof v !== 'object'))))) {
    throw new Error('the viewer\'s answer has a bad hit');
  }
  if (!isCount(hits.total) && !isCount(hits.total?.value)) { throw new Error('the viewer\'s answer has a bad total'); }
  delete result.facets; // not something it is asked for
  if (result.aggregations !== undefined) {
    if (!isObject(result.aggregations)) { throw new Error('the viewer\'s answer has bad aggregations'); }
    try {
      result.aggregations = checkAggs(query.aggregations ?? query.aggs, result.aggregations);
    } catch (err) {
      throw new Error(`the viewer's answer has a ${err.message}`);
    }
  }
  return result;
}

/**
 * The sessions calls are the ones multies makes on a sessions backend (see ArkimeDb.registerSessions), clusterDb answers
 * for MultiesClusterDb.answer. Index names are MULTIPREFIX_ ones both ways, the viewer knows its own prefixes.
 * @ignore
 */
class MultiesViewer {
  // Who multies' tokens are from. No user can have this userId, see User.isReservedUserId, so a token a viewer makes for one of its
  // users is never good for the endpoint, whatever path it was made for
  static USER = 'multies:';

  // One index or pattern of sessions, never another index of the same OpenSearch/Elasticsearch
  static INDEX_RE = /^(partial-)?MULTIPREFIX_(sessions3[\w*-]*)$/;

  #clusterName;
  #base;
  #secret;
  #agent;
  #timeout;
  #maxAnswer;

  constructor ({ clusterName, url, secret, httpAgent, httpsAgent, timeout, maxAnswer = MAX_ANSWER }) {
    this.#clusterName = clusterName;
    this.#base = new URL(ArkimeUtil.removeTrailingSlashes(url));
    if (!/^https?:$/.test(this.#base.protocol)) { throw new Error('the viewer url must be http or https'); }
    this.#secret = secret;
    this.#agent = this.#base.protocol === 'https:' ? httpsAgent : httpAgent;
    this.#timeout = timeout;
    this.#maxAnswer = maxAnswer;
  }

  #call (op, body = {}, timeout = this.#timeout) {
    const path = `${ArkimeUtil.removeTrailingSlashes(this.#base.pathname)}/api/multies/${op}`;
    const data = Buffer.from(JSON.stringify(body));
    const maxAnswer = SMALL_OPS.has(op) ? Math.min(SMALL_ANSWER, this.#maxAnswer) : this.#maxAnswer;
    const options = {
      method: 'POST',
      agent: this.#agent,
      headers: { 'content-type': 'application/json', 'content-length': data.length }
    };
    Auth.addS2SAuth(options, { userId: MultiesViewer.USER }, this.#clusterName, path, this.#secret, data);

    return new Promise((resolve, reject) => {
      const client = this.#base.protocol === 'https:' ? https : http;
      const req = client.request(new URL(path, this.#base), options, (res) => {
        const chunks = [];
        let size = 0;
        res.on('data', (chunk) => {
          size += chunk.length;
          if (size > maxAnswer) { return req.destroy(new Error('the viewer\'s answer is too large')); }
          chunks.push(chunk);
        });
        res.on('error', reject);
        res.on('end', () => {
          const answer = Buffer.concat(chunks);
          if (tooBigToParse(answer)) { return reject(new Error('the viewer\'s answer needs too much memory')); }
          const text = answer.toString('utf8');
          let result;
          try {
            result = JSON.parse(text);
          } catch (e) {
            return reject(new Error(`the viewer answered ${res.statusCode}, not json: ${text.slice(0, 100)}`));
          }
          if (res.statusCode !== 200) {
            return reject(Object.assign(new Error(`the viewer answered ${res.statusCode}: ${result?.error ?? result?.text ?? ''}`), { statusCode: res.statusCode }));
          }
          if (!isObject(result)) { return reject(new Error('the viewer\'s answer isn\'t an object')); }
          resolve(result);
        });
      });
      // One that never answers would otherwise hold the request, and an agent socket, forever
      req.setTimeout(timeout, () => req.destroy(new Error('the viewer did not answer in time')));
      // and one that trickles would never be idle
      const deadline = setTimeout(() => req.destroy(new Error('the viewer took too long to answer')), 2 * timeout);
      req.on('close', () => clearTimeout(deadline));
      req.on('error', reject);
      req.end(data);
    });
  }

  async ping () { return this.#call('ping', {}, PING_TIMEOUT); }

  // The indices of a list its viewer answers for, not the multi viewer's queryExtraIndices
  static #sessionsOnly (index) { return index.split(',').filter(item => MultiesViewer.INDEX_RE.test(item)).join(','); }

  async searchSessions (index, query) {
    index = MultiesViewer.#sessionsOnly(index);
    return index ? checkSearch(query, await this.#call('sessions/search', { index, query })) : { hits: { total: 0, hits: [] } };
  }

  async numberOfDocuments (index) {
    index = MultiesViewer.#sessionsOnly(index);
    const result = index ? await this.#call('sessions/count', { index }) : { count: 0 };
    if (!isCount(result.count)) { throw new Error('the viewer\'s answer has a bad count'); }
    return result;
  }

  async getSession (id) {
    const { hit } = await this.#call('sessions/get', { id });
    if (hit !== undefined && hit !== null && (!isObject(hit) || !isObject(hit._source))) { throw new Error('the viewer\'s answer has a bad session'); }
    return hit;
  }

  async updateSession (index, id, doc) { return this.#call('sessions/update', { index, id, doc }); }

  async listIndices (index) {
    index = MultiesViewer.#sessionsOnly(index);
    const indices = index ? (await this.#call('sessions/indices', { index })).indices : [];
    // They go into the index lists every cluster is asked with
    return Array.isArray(indices) ? indices.filter(item => ArkimeUtil.isString(item) && MultiesViewer.INDEX_RE.test(item)) : [];
  }

  async clusterDb (collection, op, id, query, body) {
    const result = await this.#call(`cluster/${op}`, { collection, id, query, body });
    if (op === 'search') { return checkSearch(body ? JSON.parse(body) : {}, result); }
    if (op === 'get' && result._source !== undefined && !isObject(result._source)) { throw new Error('the viewer\'s answer has a bad doc'); }
    return result;
  }
}

module.exports = MultiesViewer;
