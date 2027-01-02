/******************************************************************************/
/* db.es.js -- Elasticsearch implementation of the viewer DB backend
 *
 * Copyright Yahoo Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

'use strict';

const ArkimeDb = require('../common/arkimeDb');
const ArkimeUtil = require('../common/arkimeUtil');

// Session update scripts, esProxy only lets sensors send addHuntToSession
const SESSION_SCRIPTS = {
  addTagsToSession: `
        if (ctx._source.tags != null) {
          for (int i = 0; i < params.tags.length; i++) {
            if (ctx._source.tags.indexOf(params.tags[i]) == -1) {
              ctx._source.tags.add(params.tags[i]);
            }
          }
          ctx._source.tagsCnt = ctx._source.tags.length;
        } else {
          ctx._source.tags = params.tags;
          ctx._source.tagsCnt = params.tags.length;
        }
      `,
  removeTagsFromSession: `
        if (ctx._source.tags != null) {
          for (int i = 0; i < params.tags.length; i++) {
            int idx = ctx._source.tags.indexOf(params.tags[i]);
            if (idx > -1) { ctx._source.tags.remove(idx); }
          }
          ctx._source.tagsCnt = ctx._source.tags.length;
          if (ctx._source.tagsCnt == 0) {
            ctx._source.remove("tags");
            ctx._source.remove("tagsCnt");
          }
        }
      `,
  addHuntToSession: `
        if (ctx._source.huntId != null) {
          ctx._source.huntId.add(params.huntId);
        } else {
          ctx._source.huntId = [ params.huntId ];
        }
        if (ctx._source.huntName != null) {
          ctx._source.huntName.add(params.huntName);
        } else {
          ctx._source.huntName = [ params.huntName ];
        }
      `,
  addDetectionToSession: `
        if (ctx._source.detection == null) {
          ctx._source.detection = [];
        } else if (!(ctx._source.detection instanceof List)) {
          ctx._source.detection = [ ctx._source.detection ];
        }
        ctx._source.detection.add(params.entry);
        ctx._source.detectionCnt = ctx._source.detection.size();
      `,
  removeHuntFromSession: `
        if (ctx._source.huntId != null) {
          int idx = ctx._source.huntId.indexOf(params.huntId);
          if (idx > -1) { ctx._source.huntId.remove(idx); }
        }
        if (ctx._source.huntName != null) {
          int idx = ctx._source.huntName.indexOf(params.huntName);
          if (idx > -1) { ctx._source.huntName.remove(idx); }
        }
      `
};

// The painless a sessions search can have, multiesAllow.js only lets multies send these
const SEARCH_SCRIPTS = {
  // ip.dst:port in spigraphhierarchy, an ipv6 address has a . before the port
  ipDstPort: 'if (doc["destination.ip"].value.indexOf(".") > 0) {return doc["destination.ip"].value + ":" + doc["destination.port"].value} else {return doc["destination.ip"].value + "." + doc["destination.port"].value}',
  // A dashboard widget's two addresses of a session, and its ip.dst:port
  ipSrcDst: "if (doc['source.ip'].size() == 0) { return []; } return [doc['source.ip'].value, doc['destination.ip'].value];",
  ipDstPortValues: "if (doc['destination.port'].size() == 0) { return []; } return [doc['destination.ip'].value + '_' + doc['destination.port'].value];",
  // Typeahead of a number field, params field and prefix
  fieldStartsWith: 'doc[params.field].size() > 0 && doc[params.field].value.toString().startsWith(params.prefix)'
};

// Elasticsearch ranks a bucket with no values for an avg or percentile (NaN),
// min or max (+-Infinity) ahead of the others, so first order by whether the
// metric's field has a value, ranking those buckets last
const EMPTY_METRICS = ['avg', 'min', 'max', 'percentiles'];
function rankEmptyMetricsLast (aggs) {
  if (!aggs || typeof aggs !== 'object') { return; }
  for (const agg of Object.values(aggs)) {
    const sub = agg?.aggregations ?? agg?.aggs;
    if (!sub) { continue; }
    rankEmptyMetricsLast(sub);
    const bucketAgg = agg.terms ?? agg.histogram ?? agg.date_histogram;
    if (!bucketAgg?.order) { continue; }
    const order = Array.isArray(bucketAgg.order) ? bucketAgg.order : [bucketAgg.order];
    for (let i = 0; i < order.length; i++) {
      const metricName = Object.keys(order[i] ?? {})[0]?.replace(/[[.].*$/, '');
      const field = EMPTY_METRICS.map(m => sub[metricName]?.[m]?.field).find(f => f);
      const hasName = `${metricName}_has`;
      if (!field || sub[hasName]) { continue; }
      sub[hasName] = { max: { script: { source: 'doc.containsKey(params.f) && doc[params.f].size() > 0 ? 1 : 0', params: { f: field } } } };
      bucketAgg.order = [...order.slice(0, i), { [hasName]: 'desc' }, ...order.slice(i)];
      break;
    }
  }
}

// A sum, value_count or avg reads every session's value, and the database reads
// it again for each of them. When a bucket asks for two or more of a field, one
// stats aggregation answers them all (and a min or max of it) in one read, half
// the time or less. min and max alone stay as they are, the database can answer
// those from its index.
const STATS_KEYS = { sum: 'sum', avg: 'avg', value_count: 'count', min: 'min', max: 'max' };
const STATS_READS = ['sum', 'avg', 'value_count'];

// The op and field of an aggregation stats can answer
function statsPart (agg) {
  const [op, ...others] = Object.keys(agg ?? {});
  if (others.length || !Object.hasOwn(STATS_KEYS, op)) { return undefined; }
  const config = agg[op];
  return typeof config?.field === 'string' && Object.keys(config).length === 1 ? { op, field: config.field } : undefined;
}

// aggs with those rewritten, and expand(result) which puts the answers back
// under the names they were asked for. aggs itself isn't changed, a caller may
// use it again. undefined when there is nothing to rewrite.
function shareStats (aggs) {
  if (!aggs || typeof aggs !== 'object') { return undefined; }

  const byField = new Map();
  for (const [aggName, agg] of Object.entries(aggs)) {
    const part = statsPart(agg);
    if (!part) { continue; }
    if (!byField.has(part.field)) { byField.set(part.field, []); }
    byField.get(part.field).push({ aggName, op: part.op });
  }

  const moved = new Map(); // name -> { from: the stats aggregation's name, key: its value }
  const result = {};
  for (const [field, parts] of byField) {
    if (parts.filter(p => STATS_READS.includes(p.op)).length < 2) { continue; }
    let from = `${parts[0].aggName}_stats`;
    while (Object.hasOwn(aggs, from)) { from += '_'; }
    result[from] = { stats: { field } };
    for (const { aggName, op } of parts) { moved.set(aggName, { from, key: STATS_KEYS[op] }); }
  }

  const nested = new Map(); // name -> its sub aggregations' rewrite
  for (const [aggName, agg] of Object.entries(aggs)) {
    if (moved.has(aggName)) { continue; }
    result[aggName] = agg;
    const subKey = agg?.aggregations ? 'aggregations' : 'aggs';
    const sub = shareStats(agg?.[subKey]);
    if (!sub) { continue; }
    nested.set(aggName, sub);
    result[aggName] = { ...agg, [subKey]: sub.aggs };
    for (const type of ['terms', 'histogram', 'date_histogram']) {
      if (!agg[type]?.order) { continue; }
      const rename = (one) => Object.fromEntries(Object.entries(one).map(([by, dir]) => {
        const to = sub.moved.get(by);
        return [to ? `${to.from}.${to.key}` : by, dir];
      }));
      const order = agg[type].order;
      result[aggName][type] = { ...agg[type], order: Array.isArray(order) ? order.map(rename) : rename(order) };
    }
  }
  if (!moved.size && !nested.size) { return undefined; }

  const expand = (answer) => {
    if (!answer) { return; }
    for (const [aggName, { from, key }] of moved) {
      if (answer[from]) { answer[aggName] = { value: answer[from][key] }; }
    }
    for (const { from } of moved.values()) { delete answer[from]; }
    for (const [aggName, sub] of nested) {
      const buckets = answer[aggName]?.buckets;
      for (const bucket of buckets ? Object.values(buckets) : [answer[aggName]]) { sub.expand(bucket); }
    }
  };
  return { aggs: result, moved, expand };
}

// The parts of a search that only matter to its hits, left out of an aggregations only search
const HITS_ONLY_KEYS = ['from', 'sort', '_source', 'fields', 'docvalue_fields', 'stored_fields', 'script_fields', 'search_after', 'highlight'];

function errorText (error) {
  return typeof error === 'string' ? error : error?.root_cause?.[0]?.reason ?? error?.reason ?? error?.type ?? '';
}

class DbESImpl {
  #Db;
  #internals;
  #fixIndex;
  #queryLog = new ArkimeDb.QueryLog({ maxText: 10000 }); // aggregations make for long queries
  #queryLogId = 0;

  constructor ({ Db, internals, fixIndex }) {
    this.#Db = Db;
    this.#internals = internals;
    this.#fixIndex = fixIndex;
  }

  /// /////////////////////////////////////////////////////////////////////////
  /// / SESSIONS - Elasticsearch implementation of the sessions DB backend.
  /// / internals.sessionsImpl in db.js always points at an implementation
  /// / with this surface; non-sessions indices are always served by this
  /// / implementation via internals.esImpl.
  /// /////////////////////////////////////////////////////////////////////////

  // --------------------------------------------------------------------------
  // This viewer's finished session searches for the Stats page, elapsed is how long the viewer waited and took
  // what OpenSearch/Elasticsearch says. A multi viewer doesn't keep them.
  get adminLogFields () { return ['time', 'user', 'state', 'elapsed', 'took', 'hits', 'shards', 'shardsFailed', 'timedOut', 'query', 'error']; }
  adminQueryLog (which) { return this.#queryLog.list(which); }

  /**
   * Make a session search and log it
   * @param {function} request - Makes the search, resolves to the client's response
   * @param {string} cancelId - The <userId>::<id> of the search, if it has one
   * @param {function} text - Returns the query text
   * @param {boolean} page=false - The next page of a scroll, a big export has too many to be in the recent ones
   */
  async logSearch (request, cancelId, text, page = false) {
    if (this.#internals.multiES) { return request(); }

    const user = ArkimeDb.queryUser() ?? (cancelId ? ArkimeUtil.splitRemain(String(cancelId), '::', 1)[0] : '');
    const entry = { id: ++this.#queryLogId, user, time: Date.now(), state: 'finished' };
    const t0 = performance.now();
    try {
      const response = await request();
      const body = response.body;
      const results = body.responses ?? [body]; // a msearch has many
      const sum = (get) => results.reduce((total, r) => total + (get(r) ?? 0), 0);
      entry.took = (body.took ?? 0) / 1000;
      entry.hits = sum(r => r.hits?.total);
      entry.shards = sum(r => r._shards?.total);
      entry.shardsFailed = sum(r => r._shards?.failed);
      entry.timedOut = results.some(r => r.timed_out);
      const failed = results.find(r => r.error);
      if (failed) { entry.state = 'failed'; }
      entry.error = errorText(failed?.error ?? results.find(r => r._shards?.failures?.length)?._shards.failures[0].reason);
      return response;
    } catch (err) {
      const esError = err?.meta?.body?.error;
      entry.state = esError && JSON.stringify(esError).includes('task_cancelled_exception') ? 'cancelled' : 'failed';
      entry.error = errorText(esError) || String(err?.message ?? err);
      throw err;
    } finally {
      this.#queryLog.add({ ...entry, elapsed: (performance.now() - t0) / 1000, query: text() }, !page || entry.state !== 'finished');
    }
  }

  // --------------------------------------------------------------------------
  async searchSessions (index, query, options) {
    return this.#Db.search(index, query, options);
  }

  // --------------------------------------------------------------------------
  // Db.search with the metrics of the same field read once, see shareStats
  async #searchAggs (index, query, options) {
    const aggsKey = query.aggregations ? 'aggregations' : 'aggs';
    const shared = this.#internals.multiES ? undefined : shareStats(query[aggsKey]);
    if (!shared) { return this.#Db.search(index, query, options); }
    const result = await this.#Db.search(index, { ...query, [aggsKey]: shared.aggs }, options);
    shared.expand(result.aggregations);
    return result;
  }

  // --------------------------------------------------------------------------
  // Called by Db.getSession when a session isn't found; refresh the index and
  // return true so the caller retries once.
  async refreshForNotFoundRetry (index) {
    await new Promise((resolve) => {
      this.#internals.client7.indices.refresh({ index: this.#fixIndex(index) }, () => {
        resolve();
      });
    });
    return true;
  }

  // --------------------------------------------------------------------------
  // A search for both hits and aggregations (a sessions list with its graph and map) is sent as
  // a hits search and an aggregations search, at the same time. A shard only keeps a search
  // with no hits in its request cache, so on its own the aggregations are answered from the cache
  // when the same search is repeated (a refresh, the next page, another sort order) by every
  // shard the time range covers whole, and the hits search no longer visits every matching
  // session to feed the aggregations.
  async #searchHitsAndAggs (index, query, options) {
    const hitsQuery = { ...query };
    delete hitsQuery.aggregations;
    delete hitsQuery.aggs;
    const aggsQuery = { ...query, size: 0 };
    for (const key of HITS_ONLY_KEYS) { delete aggsQuery[key]; }

    // Each search gets its own options, Db.search takes the cancelId out of the ones it is given
    const [result, aggsResult] = await Promise.all([
      this.searchScroll(index, hitsQuery, { ...options }),
      this.#searchAggs(index, aggsQuery, { ...options })
    ]);

    result.aggregations = aggsResult.aggregations;
    result.took = Math.max(result.took ?? 0, aggsResult.took ?? 0);
    result.timed_out = !!(result.timed_out || aggsResult.timed_out);
    if ((aggsResult._shards?.failed ?? 0) > (result._shards?.failed ?? 0)) {
      result._shards = aggsResult._shards;
    }
    return result;
  }

  // --------------------------------------------------------------------------
  async searchScroll (index, query, options, cb) {
    const Db = this.#Db;
    const internals = this.#internals;
    if (!internals.multiES) { rankEmptyMetricsLast(query?.aggregations ?? query?.aggs); }

    // external scrolling, or multiES, or no hits wanted (an aggregation only
    // search has nothing to page through, and a scroll holds a context per
    // shard: a few at once over many indices hit search.max_open_scroll_context,
    // and the failed shards silently drop out of the aggregations), or (not
    // regressionTests AND lesseq 10000), do a normal search which does its own Promise conversion
    const wanted = (query.size ?? 0) + (parseInt(query.from ?? 0, 10) || 0);

    // Hits and aggregations are two searches, see #searchHitsAndAggs
    if (wanted > 0 && options?.scroll === undefined && Object.keys(query.aggregations ?? query.aggs ?? {}).length > 0) {
      if (!cb) { return this.#searchHitsAndAggs(index, query, options); }
      // cb is called outside the try, so an error it throws doesn't call it again
      let result;
      try {
        result = await this.#searchHitsAndAggs(index, query, options);
      } catch (err) {
        return cb(err);
      }
      return cb(null, result);
    }

    if (options?.scroll !== undefined || internals.multiES || wanted === 0 || (!internals.regressionTests && wanted <= 10000)) {
      if (!cb) {
        return this.#searchAggs(index, query, options);
      }
      let result;
      try {
        result = await this.#searchAggs(index, query, options);
      } catch (err) {
        return cb(err);
      }
      return cb(null, result);
    }

    // cb is called outside the try here too
    let totalResults;
    try {
      // Now actually do the search scroll
      const from = +query.from || 0;
      const size = +query.size || 0;

      const querySize = from + size;
      delete query.from;

      const params = { scroll: '2m' };
      Db.merge(params, options);
      query.size = 1000; // Get 1000 items per scroll call

      let response = await Db.search(index, query, params);

      while (true) {
        if (totalResults === undefined) {
          totalResults = response;
        } else {
          Array.prototype.push.apply(totalResults.hits.hits, response.hits.hits);
        }

        if (totalResults.hits.total > 0 && totalResults.hits.hits.length < Math.min(response.hits.total, querySize)) {
          try {
            const { body: results } = await Db.scroll({
              scroll: '2m', body: { scroll_id: response._scroll_id }
            });
            response = results;
          } catch (err) {
            console.log('ERROR - issuing scroll', err);
            if (totalResults) {
              totalResults.hits.hits = totalResults.hits.hits.slice(from, querySize);
            }
            if (response._scroll_id) {
              await Db.clearScroll({ body: { scroll_id: response._scroll_id } });
            }
            throw err;
          }
        } else {
          break;
        }
      }

      if (totalResults) {
        totalResults.hits.hits = totalResults.hits.hits.slice(from, querySize);
      }
      if (response._scroll_id) {
        await Db.clearScroll({ body: { scroll_id: response._scroll_id } });
      }
    } catch (err) {
      if (cb) { return cb(err); }
      throw err;
    }

    if (cb) { cb(null, totalResults); }
    return totalResults;
  }

  // --------------------------------------------------------------------------
  async * searchScrollIterator (index, query, options) {
    const Db = this.#Db;
    const internals = this.#internals;

    // external scrolling, or multiES or (not regressionTests AND lesseq 10000), do a normal search which does its own Promise conversion
    if (options?.scroll !== undefined || internals.multiES || (!internals.regressionTests && (query.size ?? 0) + (parseInt(query.from ?? 0, 10)) <= 10000)) {
      const result = await Db.search(index, query, options);
      yield result;
      return;
    }

    let from = +query.from || 0;
    const size = +query.size || 0;
    delete query.from;

    let yielded = 0;
    const params = { scroll: '2m' };
    Db.merge(params, options);
    query.size = internals.regressionTests ? 20 : 2000;

    let response = await Db.search(index, query, params);

    while (true) {
      let hits = response.hits.hits;

      // Stop if no more results
      if (hits.length === 0) {
        break;
      }

      if (from === 0) {
        // Don't do anything
      } else if (from < hits.length) {
        hits = hits.slice(from);
        from = 0;
      } else {
        from -= hits.length;
        hits = [];
      }

      if (hits.length > 0) {
        response.hits.hits = hits.slice(0, size - yielded);
        yielded += response.hits.hits.length;
        yield response;

        if (yielded >= size) {
          break;
        }
      }

      // Fetch next chunk
      try {
        const { body: results } = await Db.scroll({
          scroll: '2m', body: { scroll_id: response._scroll_id }
        });
        response = results;
      } catch (err) {
        console.log('ERROR - issuing scroll', err);
        if (response._scroll_id) {
          await Db.clearScroll({ body: { scroll_id: response._scroll_id } });
        }
        throw err;
      }
    }

    if (response._scroll_id) {
      await Db.clearScroll({ body: { scroll_id: response._scroll_id } });
    }
  }

  // --------------------------------------------------------------------------
  async msearchSessions (index, queries, options) {
    const body = [];

    for (let i = 0, ilen = queries.length; i < ilen; i++) {
      if (!this.#internals.multiES) { rankEmptyMetricsLast(queries[i]?.aggregations ?? queries[i]?.aggs); }
      body.push({ index: this.#fixIndex(index) });
      body.push(queries[i]);
    }

    const params = { body, rest_total_hits_as_int: true };

    let cancelId = null;
    if (options && options.cancelId) {
      // use opaqueId option so the task can be cancelled
      cancelId = { opaqueId: options.cancelId };
    }

    return this.logSearch(() => this.#internals.client7.msearch(params, cancelId), options?.cancelId,
      () => queries.map(q => typeof q === 'string' ? q : JSON.stringify(q)).join('\n'));
  }

  // --------------------------------------------------------------------------
  async deleteDocument (index, id, options) {
    const params = { index: this.#fixIndex(index), id };
    this.#Db.merge(params, options);
    return this.#internals.client7.delete(params);
  }

  // --------------------------------------------------------------------------
  async updateSession (index, id, doc) {
    const params = {
      retry_on_conflict: 3,
      index: this.#fixIndex(index),
      body: doc,
      id,
      timeout: '10m'
    };

    try {
      const { body: data } = await this.#internals.client7.update(params);
      return data;
    } catch (err) {
      if (err.statusCode !== 403) {
        throw err;
      }

      await this.#Db.setIndexSettings(this.#fixIndex(index), { body: { 'index.blocks.write': null } });
      const { body: retryData } = await this.#internals.client7.update(params);
      return retryData;
    }
  }

  // --------------------------------------------------------------------------
  async addTagsToSession (index, id, tags, cluster) {
    const body = {
      script: {
        source: SESSION_SCRIPTS.addTagsToSession,
        lang: 'painless',
        params: { tags }
      }
    };

    if (cluster) { body.cluster = cluster; }

    return this.updateSession(index, id, body);
  }

  // --------------------------------------------------------------------------
  async removeTagsFromSession (index, id, tags, cluster) {
    const body = {
      script: {
        source: SESSION_SCRIPTS.removeTagsFromSession,
        lang: 'painless',
        params: { tags }
      }
    };

    if (cluster) { body.cluster = cluster; }

    return this.updateSession(index, id, body);
  }

  // --------------------------------------------------------------------------
  async addDetectionToSession (index, id, entry) {
    return this.updateSession(index, id, {
      script: { source: SESSION_SCRIPTS.addDetectionToSession, lang: 'painless', params: { entry } }
    });
  }

  // --------------------------------------------------------------------------
  async addHuntToSession (index, id, huntId, huntName) {
    // esProxy's validateUpdate only passes this exact body from sensor viewers
    const body = {
      script: {
        source: SESSION_SCRIPTS.addHuntToSession,
        lang: 'painless',
        params: { huntId, huntName }
      }
    };

    return this.updateSession(index, id, body);
  }

  // --------------------------------------------------------------------------
  async removeHuntFromSession (index, id, huntId, huntName) {
    const body = {
      script: {
        source: SESSION_SCRIPTS.removeHuntFromSession,
        lang: 'painless',
        params: { huntId, huntName }
      }
    };

    return this.updateSession(index, id, body);
  }

  // --------------------------------------------------------------------------
  async numberOfDocuments (index, options) {
    const params = { index: this.#fixIndex(index), ignore_unavailable: true };
    this.#Db.merge(params, options);
    const { body: total } = await this.#internals.client7.count(params);
    return { count: total.count };
  }

  // --------------------------------------------------------------------------
  // Map a time range to the concrete list of session indices to query, by
  // walking the aliases cache and parsing rotate-style date suffixes
  async getIndices (startTime, stopTime, bounding, rotateIndex, extraIndices) {
    try {
      const aliases = await this.#Db.getAliasesCache();
      const indices = [];

      // Guess how long hour indices we find are
      let hlength = 0;
      if (rotateIndex === 'hourly') {
        hlength = 60 * 60;
      } else if (rotateIndex.startsWith('hourly')) {
        hlength = +rotateIndex.substring(6) * 60 * 60;
      } else {
        hlength = 12 * 60 * 60; // Max hourly can be is 12 hours
      }

      // Go thru each index, convert to start/stop range and see if our time range overlaps
      // For hourly and month indices (and user-specified queryExtraIndices) we may search extra
      for (const iname in aliases) {
        let index = iname;
        let isQueryExtraIndex = false;
        if (index.startsWith('partial-')) {
          index = index.substring(8);
        }
        if (index.endsWith('-shrink')) {
          index = index.substring(0, index.length - 7);
        }
        if (index.endsWith('-reindex')) {
          index = index.substring(0, index.length - 8);
        }
        if (this.#internals.queryExtraIndicesRegex.some(re => re.test(index))) {
          // extra user-specified indexes from the queryExtraIndices don't have the prefix
          isQueryExtraIndex = true;
        } else {
          index = index.substring(this.#internals.prefix.length + 10);
        }

        let year; let month; let day = 0; let hour = 0; let len;
        let queryExtraIndexTimeMatched = false; let queryExtraIndexTimeMatch;

        if (isQueryExtraIndex) {
          // the user-specified queryExtraIndices are less under our control, so we
          //   are going to take some regex-based best guesses to figure out if it's hourly, daily, etc.

          // daily 240311                         v year      v month        v day
          queryExtraIndexTimeMatch = iname.match(/([0-9][0-9])(0[1-9]|1[0-2])(0[1-9]|[12][0-9]|3[01])$/);
          if (queryExtraIndexTimeMatch) {
            queryExtraIndexTimeMatched = true;
            index = queryExtraIndexTimeMatch[0];
          }

          if (!queryExtraIndexTimeMatched) {
            // hourly 240311h19                     v year      v month        v day                    h  v hour
            queryExtraIndexTimeMatch = iname.match(/([0-9][0-9])(0[1-9]|1[0-2])(0[1-9]|[12][0-9]|3[01])[Hh]([01][0-9]|2[0-3])$/);
            if (queryExtraIndexTimeMatch) {
              queryExtraIndexTimeMatched = true;
              index = queryExtraIndexTimeMatch[0];
            }
          }

          if (!queryExtraIndexTimeMatched) {
            // weekly 24w10                         v year     w  v week
            queryExtraIndexTimeMatch = iname.match(/([0-9][0-9])[Ww]([0-4][0-9]|5[0-3])$/);
            if (queryExtraIndexTimeMatch) {
              queryExtraIndexTimeMatched = true;
              index = queryExtraIndexTimeMatch[0];
            }
          }

          if (!queryExtraIndexTimeMatched) {
            // monthly 24m10                        v year     m  v month
            queryExtraIndexTimeMatch = iname.match(/([0-9][0-9])[Mm](0[1-9]|1[0-2])$/);
            if (queryExtraIndexTimeMatch) {
              queryExtraIndexTimeMatched = true;
              index = queryExtraIndexTimeMatch[0];
            }
          }
        } // if (isQueryExtraIndex)

        if (!isQueryExtraIndex || queryExtraIndexTimeMatched) {
          if (+index[0] >= 6) {
            year = 1900 + (+index[0]) * 10 + (+index[1]);
          } else {
            year = 2000 + (+index[0]) * 10 + (+index[1]);
          }

          if (index[2] === 'w') {
            // capture's week is tm_yday / 7 and Jan 1 is tm_yday 0, so week 0 starts Jan 1
            len = 7 * 24 * 60 * 60;
            month = 1;
            day = (+index[3] * 10 + (+index[4])) * 7 + 1;
          } else if (index[2] === 'm') {
            month = (+index[3]) * 10 + (+index[4]);
            day = 1;
            len = 31 * 24 * 60 * 60;
          } else if (index.length === 6) {
            month = (+index[2]) * 10 + (+index[3]);
            day = (+index[4]) * 10 + (+index[5]);
            len = 24 * 60 * 60;
          } else {
            month = (+index[2]) * 10 + (+index[3]);
            day = (+index[4]) * 10 + (+index[5]);
            hour = (+index[7]) * 10 + (+index[8]);
            // queryExtraIndices don't really have any way to specify (hourly[23468]|hourly12),
            //   so for those hourly just means "hourly" with regards to length calculation
            len = isQueryExtraIndex ? (60 * 60) : hlength;
          }

          const start = Date.UTC(year, month - 1, day, hour) / 1000;
          const stop = Date.UTC(year, month - 1, day, hour) / 1000 + len;

          switch (bounding) {
          default:
          case 'last':
            if (stop >= startTime && start <= stopTime) {
              indices.push({ iname, start });
            }
            break;
          case 'first':
          case 'both':
          case 'either':
          case 'database':
            if (stop >= (startTime - len) && start <= (stopTime + len)) {
              indices.push({ iname, start });
            }
            break;
          }
        } else if (isQueryExtraIndex) {
          // this is an extra user-specified index pattern from queryExtraIndices, and
          //   we couldn't grok it, so just query the whole thing. It sorts as the oldest, so a
          //   caller keeping the newest (spiDataMaxIndices) keeps the dated indices over it
          indices.push({ iname, start: -Infinity });
        }
      } // for (const iname in aliases)

      if (indices.length === 0) {
        return this.#fixIndex(this.#internals.sessionIndices);
      }

      // Oldest first, the aliases come in no order and a caller that only
      // searches some of the list (spiDataMaxIndices) keeps the newest
      const names = indices.sort((a, b) => (a.start - b.start) || a.iname.localeCompare(b.iname)).map(i => i.iname);

      if (this.#internals.debug > 2) {
        console.log(`getIndices: ${names}`);
      }
      return names.join(',');
    } catch {
      return '';
    }
  }

  // --------------------------------------------------------------------------
  getSessionIndices (excludeExtra) {
    if (excludeExtra) {
      return ['sessions3-*'];
    }
    return this.#internals.sessionIndices;
  }

  // --------------------------------------------------------------------------
  async getMinValue (index, field) {
    const params = {
      index: this.#fixIndex(index),
      body: { size: 0, aggs: { min: { min: { field } } } },
      rest_total_hits_as_int: true
    };
    return this.#internals.client7.search(params);
  }

  // --------------------------------------------------------------------------
  close () {
    // client7 is closed by Db.close itself
  }
}

DbESImpl.SESSION_SCRIPTS = SESSION_SCRIPTS;
DbESImpl.SEARCH_SCRIPTS = SEARCH_SCRIPTS;

DbESImpl.rankEmptyMetricsLast = rankEmptyMetricsLast;
DbESImpl.shareStats = shareStats;

module.exports = DbESImpl;
