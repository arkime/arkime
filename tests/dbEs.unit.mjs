/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

The OpenSearch/Elasticsearch sessions backend's query rewrites
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';

const cjsRequire = createRequire(import.meta.url);
const DbESImpl = cjsRequire('../viewer/db.es.js');

describe('rankEmptyMetricsLast', () => {
  const rank = (aggs) => { DbESImpl.rankEmptyMetricsLast(aggs); return aggs; };
  const has = (field) => ({ max: { script: { source: 'doc.containsKey(params.f) && doc[params.f].size() > 0 ? 1 : 0', params: { f: field } } } });

  test('orders first by whether an avg, min, max or percentiles field has a value', () => {
    for (const op of ['avg', 'min', 'max']) {
      const got = rank({ a: { terms: { field: 'source.ip', order: { m: 'desc' } }, aggs: { m: { [op]: { field: 'network.bytes' } } } } });
      assert.deepEqual(got.a.terms.order, [{ m_has: 'desc' }, { m: 'desc' }], op);
      assert.deepEqual(got.a.aggs.m_has, has('network.bytes'), op);
    }

    const aggs = rank({ a: { histogram: { field: 'source.port', interval: 1024, order: { 'm[95.0]': 'asc' } }, aggregations: { m: { percentiles: { field: 'network.bytes', percents: [95] } } } } });
    assert.deepEqual(aggs.a.histogram.order, [{ m_has: 'desc' }, { 'm[95.0]': 'asc' }], 'empty buckets last when ascending too');
    assert.deepEqual(aggs.a.aggregations.m_has, has('network.bytes'));
  });

  test('goes just before the metric in an order list', () => {
    const aggs = rank({ a: { date_histogram: { field: 'firstPacket', fixed_interval: '1h', order: [{ _count: 'desc' }, { m: 'asc' }] }, aggs: { m: { min: { field: 'network.bytes' } } } } });
    assert.deepEqual(aggs.a.date_histogram.order, [{ _count: 'desc' }, { m_has: 'desc' }, { m: 'asc' }]);
  });

  test('rewrites nested bucket aggregations and only once', () => {
    const aggs = { a: { terms: { field: 'source.ip', order: { _count: 'desc' } }, aggs: { b: { terms: { field: 'protocol', order: { m: 'desc' } }, aggs: { m: { avg: { field: 'network.bytes' } } } } } } };
    const once = structuredClone(rank(aggs));
    assert.deepEqual(once.a.terms.order, { _count: 'desc' });
    assert.deepEqual(once.a.aggs.b.terms.order, [{ m_has: 'desc' }, { m: 'desc' }]);
    assert.deepEqual(rank(aggs), once, 'a second pass changes nothing');
  });

  test('leaves orders that have no empty case alone', () => {
    const cases = {
      count: { a: { terms: { field: 'source.ip', order: { _count: 'desc' } }, aggs: { m: { avg: { field: 'network.bytes' } } } } },
      key: { a: { terms: { field: 'source.ip', order: { _key: 'asc' } }, aggs: { m: { max: { field: 'network.bytes' } } } } },
      sum: { a: { terms: { field: 'source.ip', order: { m: 'desc' } }, aggs: { m: { sum: { field: 'network.bytes' } } } } },
      cardinality: { a: { terms: { field: 'source.ip', order: { m: 'desc' } }, aggs: { m: { cardinality: { field: 'destination.ip' } } } } },
      noOrder: { a: { terms: { field: 'source.ip' }, aggs: { m: { avg: { field: 'network.bytes' } } } } },
      noSubAggs: { a: { terms: { field: 'source.ip', order: { _count: 'desc' } } } }
    };
    for (const [label, aggs] of Object.entries(cases)) {
      assert.deepEqual(rank(structuredClone(aggs)), aggs, label);
    }
    for (const odd of [undefined, null, 'x', {}]) {
      assert.doesNotThrow(() => DbESImpl.rankEmptyMetricsLast(odd));
    }
  });
});

describe('shareStats', () => {
  const field = 'network.bytes';

  test('answers the metrics of one field with one stats aggregation', () => {
    const aggs = {
      m0: { sum: { field } }, m0c: { value_count: { field } }, m0o: { avg: { field } }, lo: { min: { field } }, hi: { max: { field } },
      other: { sum: { field: 'network.packets' } }
    };
    const before = structuredClone(aggs);
    const shared = DbESImpl.shareStats(aggs);
    assert.deepEqual(shared.aggs, { m0_stats: { stats: { field } }, other: { sum: { field: 'network.packets' } } });
    assert.deepEqual(aggs, before, 'the caller keeps its own');

    const answer = { m0_stats: { count: 4, min: 1, max: 9, avg: 5, sum: 20 }, other: { value: 7 } };
    shared.expand(answer);
    assert.deepEqual(answer, { m0: { value: 20 }, m0c: { value: 4 }, m0o: { value: 5 }, lo: { value: 1 }, hi: { value: 9 }, other: { value: 7 } });
  });

  test('renames what nested buckets are ordered by', () => {
    const metrics = { m0: { sum: { field } }, m0c: { value_count: { field } }, m0o: { avg: { field } } };
    const shared = DbESImpl.shareStats({
      a: {
        terms: { field: 'source.ip', order: [{ m0_has: 'desc' }, { m0o: 'desc' }, { _count: 'desc' }] },
        aggs: { ...metrics, split: { terms: { field: 'protocol', order: { m0o: 'desc' } }, aggs: metrics } }
      }
    });
    assert.deepEqual(shared.aggs.a.terms.order, [{ m0_has: 'desc' }, { 'm0_stats.avg': 'desc' }, { _count: 'desc' }]);
    assert.deepEqual(shared.aggs.a.aggs.split.terms.order, { 'm0_stats.avg': 'desc' });

    const stats = { count: 0, min: null, max: null, avg: null, sum: 0 };
    const answer = { a: { buckets: [{ key: 'x', doc_count: 1, m0_stats: { ...stats }, split: { buckets: [{ key: 'y', doc_count: 1, m0_stats: { ...stats } }] } }] } };
    shared.expand(answer);
    const empty = { m0: { value: 0 }, m0c: { value: 0 }, m0o: { value: null } };
    assert.deepEqual(answer.a.buckets, [{ key: 'x', doc_count: 1, ...empty, split: { buckets: [{ key: 'y', doc_count: 1, ...empty }] } }]);
  });

  test('goes into a filter, and an answer with no aggregations is fine', () => {
    const shared = DbESImpl.shareStats({ f: { filter: { exists: { field } }, aggregations: { s: { sum: { field } }, v: { avg: { field } } } } });
    assert.deepEqual(shared.aggs.f.aggregations, { s_stats: { stats: { field } } });
    const answer = { f: { doc_count: 2, s_stats: { count: 2, min: 1, max: 3, avg: 2, sum: 4 } } };
    shared.expand(answer);
    assert.deepEqual(answer, { f: { doc_count: 2, s: { value: 4 }, v: { value: 2 } } });
    assert.doesNotThrow(() => { shared.expand(undefined); shared.expand({}); });
  });

  test('leaves alone what one read answers already', () => {
    for (const aggs of [
      undefined,
      {},
      { s: { sum: { field } } },
      { lo: { min: { field } }, hi: { max: { field } } },
      { s: { sum: { field } }, lo: { min: { field } } },
      { s: { sum: { field } }, a: { avg: { field: 'network.packets' } } },
      { s: { sum: { field } }, a: { avg: { script: { source: '1' } } }, m: { avg: { field, missing: 0 } } }
    ]) {
      assert.equal(DbESImpl.shareStats(aggs), undefined, JSON.stringify(aggs));
    }
  });

  test('does not take a name that is used', () => {
    const shared = DbESImpl.shareStats({ s: { sum: { field } }, a: { avg: { field } }, s_stats: { max: { field: 'source.port' } } });
    assert.deepEqual(Object.keys(shared.aggs).sort(), ['s_stats', 's_stats_']);
  });
});

describe('getIndices', () => {
  const impl = (names) => new DbESImpl({
    Db: { getAliasesCache: async () => Object.fromEntries(names.map(n => [n, {}])) },
    internals: { queryExtraIndicesRegex: [], prefix: 'arkime_', sessionIndices: ['sessions3-*'], debug: 0 },
    fixIndex: (index) => index.join(',')
  });
  const utc = (...args) => Date.UTC(...args) / 1000;

  test('lists the indices oldest first whatever order the aliases come in', async () => {
    // SPI View keeps the last spiDataMaxIndices of this list, they have to be the newest
    const days = ['261128', '261127', '261122', '261121', '261124', '261123', '261126', '261125'];
    const db = impl(days.map(d => 'arkime_sessions3-' + d));
    const got = await db.getIndices(utc(2026, 10, 21, 12), utc(2026, 10, 28, 12), 'last', 'daily');
    assert.equal(got, [...days].sort().map(d => 'arkime_sessions3-' + d).join(','));
  });

  test('an extra index without a date sorts as the oldest', async () => {
    // so SPI View's newest spiDataMaxIndices are the dated ones
    const db = new DbESImpl({
      Db: { getAliasesCache: async () => ({ 'arkime_sessions3-261123': {}, 'otherdata-b': {}, 'arkime_sessions3-261122': {}, 'otherdata-a': {} }) },
      internals: { queryExtraIndicesRegex: [/^otherdata-/], prefix: 'arkime_', sessionIndices: ['sessions3-*'], debug: 0 },
      fixIndex: (index) => index.join(',')
    });
    const got = await db.getIndices(utc(2026, 10, 22, 12), utc(2026, 10, 23, 12), 'last', 'daily');
    assert.equal(got, 'otherdata-a,otherdata-b,arkime_sessions3-261122,arkime_sessions3-261123');
  });

  test('a partial- index sorts with the day it is for', async () => {
    const db = impl(['arkime_sessions3-261123', 'partial-arkime_sessions3-261122', 'arkime_sessions3-261121']);
    const got = await db.getIndices(utc(2026, 10, 21, 12), utc(2026, 10, 23, 12), 'last', 'daily');
    assert.equal(got, 'arkime_sessions3-261121,partial-arkime_sessions3-261122,arkime_sessions3-261123');
  });

  test('a weekly index covers the 7 days capture writes to it', async () => {
    // capture names a weekly index tm_yday / 7 with tm_yday 0 for Jan 1: 26w47 is Nov 26 to Dec 2
    const db = impl(['arkime_sessions3-26w46', 'arkime_sessions3-26w47', 'arkime_sessions3-26w48']);
    assert.equal(await db.getIndices(utc(2026, 11, 2, 6), utc(2026, 11, 2, 18), 'last', 'weekly'), 'arkime_sessions3-26w47', 'its last day');
    assert.equal(await db.getIndices(utc(2026, 10, 26, 6), utc(2026, 10, 26, 18), 'last', 'weekly'), 'arkime_sessions3-26w47', 'its first day');
    assert.equal(await db.getIndices(utc(2026, 10, 25, 6), utc(2026, 10, 25, 18), 'last', 'weekly'), 'arkime_sessions3-26w46', 'the day before');
    assert.equal(await db.getIndices(utc(2026, 0, 1, 6), utc(2026, 0, 1, 18), 'last', 'weekly'), 'sessions3-*', 'no index, every index');

    const first = impl(['arkime_sessions3-26w00', 'arkime_sessions3-26w01']);
    assert.equal(await first.getIndices(utc(2026, 0, 1, 6), utc(2026, 0, 1, 18), 'last', 'weekly'), 'arkime_sessions3-26w00', 'Jan 1 is week 0');
    assert.equal(await first.getIndices(utc(2026, 0, 8, 6), utc(2026, 0, 8, 18), 'last', 'weekly'), 'arkime_sessions3-26w01', 'Jan 8 is week 1');
  });
});

// A shard only caches a search with no hits, so hits and aggregations asked for together go as two searches
describe('a search for hits and aggregations', () => {
  const newImpl = (opts = {}) => {
    const calls = [];
    const db = new DbESImpl({
      Db: {
        merge: (to, from) => Object.assign(to, from),
        // the rest of the 7 hits, so the scroll loop ends
        scroll: async () => ({ body: { hits: { total: 7, hits: [{ _id: 'c' }, { _id: 'd' }, { _id: 'e' }, { _id: 'f' }, { _id: 'g' }] } } }),
        clearScroll: async () => {},
        search: async (index, query, options) => {
          calls.push({ index, query: structuredClone(query), options: { ...options } });
          // like Db.search, which takes the cancelId out of the options it is given
          if (options) { delete options.cancelId; }
          const isAggs = query.size === 0;
          if (opts.fail === (isAggs ? 'aggs' : 'hits')) { throw new Error(`${opts.fail} failed`); }
          return isAggs
            ? { took: 40, timed_out: false, _shards: { total: 3, failed: opts.aggsFailed ?? 0 }, hits: { total: 7, hits: [] }, aggregations: { dbHisto: { buckets: [{ key: 1, doc_count: 7 }] } } }
            : { took: 5, timed_out: false, _shards: { total: 3, failed: 0 }, hits: { total: 7, hits: [{ _id: 'a' }, { _id: 'b' }] } };
        }
      },
      internals: { multiES: opts.multiES, regressionTests: opts.regressionTests ?? false, debug: 0 },
      fixIndex: (index) => index
    });
    return { db, calls };
  };
  const aggregations = { dbHisto: { histogram: { field: 'lastPacket', interval: 60000 } }, mapG1: { terms: { field: 'source.geo.country_iso_code' } } };
  const sessionsQuery = () => ({
    from: 100,
    size: 50,
    timeout: '300s',
    query: { bool: { filter: [{ term: { protocol: 'tls' } }] } },
    sort: [{ firstPacket: { order: 'desc' } }],
    _source: false,
    fields: ['source.ip'],
    aggregations: structuredClone(aggregations)
  });

  test('is a hits search without the aggregations and an aggregations search without hits', async () => {
    const { db, calls } = newImpl();
    const query = sessionsQuery();
    await db.searchScroll('sessions3-*', query, { cancelId: 'bob::1', preference: 'primaries' });

    assert.equal(calls.length, 2);
    const hits = calls.find(c => c.query.size !== 0).query;
    const aggs = calls.find(c => c.query.size === 0).query;
    assert.deepEqual(hits, { from: 100, size: 50, timeout: '300s', query: query.query, sort: query.sort, _source: false, fields: ['source.ip'] });
    assert.deepEqual(aggs, { size: 0, timeout: '300s', query: query.query, aggregations });
    assert.deepEqual(query, sessionsQuery(), "the caller's query is not changed");
  });

  test('gives both searches the cancelId and options', async () => {
    const { db, calls } = newImpl();
    await db.searchScroll('sessions3-*', sessionsQuery(), { cancelId: 'bob::1', preference: 'primaries', cluster: 'c1' });
    for (const call of calls) {
      assert.deepEqual(call.options, { cancelId: 'bob::1', preference: 'primaries', cluster: 'c1' });
      assert.equal(call.index, 'sessions3-*');
    }
  });

  test('returns the hits with the aggregations, the longer time and the shard failures of either', async () => {
    const { db } = newImpl({ aggsFailed: 2 });
    const result = await db.searchScroll('sessions3-*', sessionsQuery(), {});
    assert.deepEqual(result.hits, { total: 7, hits: [{ _id: 'a' }, { _id: 'b' }] });
    assert.deepEqual(result.aggregations, { dbHisto: { buckets: [{ key: 1, doc_count: 7 }] } });
    assert.equal(result.took, 40);
    assert.equal(result.timed_out, false);
    assert.deepEqual(result._shards, { total: 3, failed: 2 });
  });

  test('aggs works like aggregations, and a multi viewer splits too', async () => {
    const { db, calls } = newImpl({ multiES: true });
    const query = sessionsQuery();
    query.aggs = query.aggregations;
    delete query.aggregations;
    const result = await db.searchScroll('sessions3-*', query, {});
    assert.equal(calls.length, 2);
    assert.deepEqual(calls.find(c => c.query.size === 0).query.aggs, aggregations);
    assert.equal(calls.find(c => c.query.size !== 0).query.aggs, undefined);
    assert.ok(result.aggregations);
  });

  test('stays one search with no hits, no aggregations or a scroll', async () => {
    const one = async (change, options = {}) => {
      const { db, calls } = newImpl();
      const query = sessionsQuery();
      change(query);
      await db.searchScroll('sessions3-*', query, options);
      return calls.length;
    };
    assert.equal(await one(q => { q.size = 0; delete q.from; }), 1, 'no hits');
    assert.equal(await one(q => { delete q.aggregations; }), 1, 'no aggregations');
    assert.equal(await one(q => { q.aggregations = {}; }), 1, 'empty aggregations');
    assert.equal(await one(() => {}, { scroll: '1m' }), 1, 'scroll');
  });

  test('fails when either search fails, and answers a callback', async () => {
    await assert.rejects(newImpl({ fail: 'aggs' }).db.searchScroll('sessions3-*', sessionsQuery(), {}), /aggs failed/);
    await assert.rejects(newImpl({ fail: 'hits' }).db.searchScroll('sessions3-*', sessionsQuery(), {}), /hits failed/);

    const result = await new Promise((resolve, reject) => newImpl().db.searchScroll('sessions3-*', sessionsQuery(), {}, (err, r) => err ? reject(err) : resolve(r)));
    assert.equal(result.hits.hits.length, 2);
    assert.ok(result.aggregations);
    const err = await new Promise((resolve) => newImpl({ fail: 'aggs' }).db.searchScroll('sessions3-*', sessionsQuery(), {}, (e) => resolve(e)));
    assert.match(err.message, /aggs failed/);
  });

  test('calls a callback that throws once', async () => {
    // the scroll loop is how regression tests (and more than 10000 hits) search without aggregations
    for (const [label, change, opts] of [['hits and aggregations', () => {}], ['one search', (q) => { delete q.aggregations; }],
      ['a scroll', (q) => { delete q.aggregations; }, { regressionTests: true }]]) {
      const query = sessionsQuery();
      change(query);
      let calls = 0;
      await assert.rejects(newImpl(opts).db.searchScroll('sessions3-*', query, {}, () => { calls++; throw new Error('cb threw'); }), /cb threw/, label);
      assert.equal(calls, 1, label);
    }
  });
});

describe('adminQueryLog', () => {
  const impl = (client7, multiES = false) => new DbESImpl({ Db: {}, internals: { client7, multiES }, fixIndex: (index) => index });

  test('logs a search, a msearch and its failures', async () => {
    const db = impl({ msearch: async () => ({ body: { took: 20, responses: [{ hits: { total: 2 }, _shards: { total: 3, failed: 0 } }, { error: { type: 'x', reason: 'bad agg' } }] } }) });
    await db.logSearch(async () => ({ body: { took: 1500, timed_out: true, hits: { total: 7 }, _shards: { total: 5, failed: 1, failures: [{ reason: { reason: 'shard broke' } }] } } }), 'bob::c1', () => '{"size":0}');
    await db.msearchSessions('sessions3-*', [{ size: 1 }, '{"size":2}'], { cancelId: 'amy::c2' });
    const denied = Object.assign(new Error('denied'), { meta: { body: { error: { type: 'search_phase_execution_exception', root_cause: [{ type: 'task_cancelled_exception', reason: 'cancelled by user' }] } } } });
    await assert.rejects(db.logSearch(async () => { throw denied; }, undefined, () => 'q'), denied);
    await assert.rejects(db.logSearch(async () => { throw new Error('no connection'); }, undefined, () => 'q'));

    const log = db.adminQueryLog('recent');
    assert.deepEqual(log.map(q => [q.user, q.state, q.took, q.hits, q.shards, q.shardsFailed, q.timedOut, q.query, q.error]), [
      ['bob', 'finished', 1.5, 7, 5, 1, true, '{"size":0}', 'shard broke'],
      ['amy', 'failed', 0.02, 2, 3, 0, false, '{"size":1}\n{"size":2}', 'bad agg'],
      ['', 'cancelled', undefined, undefined, undefined, undefined, undefined, 'q', 'cancelled by user'],
      ['', 'failed', undefined, undefined, undefined, undefined, undefined, 'q', 'no connection']]);
    for (const field of Object.keys(log[0])) { assert.ok(field === 'id' || db.adminLogFields.includes(field), field); }
  });

  test('a hunt\'s searches say whose it is', async () => {
    const ArkimeDb = cjsRequire('../common/arkimeDb.js');
    const db = impl({});
    await ArkimeDb.asJob('hunt', 'amy', () => db.logSearch(async () => ({ body: { took: 1, hits: { total: 1 } } }), undefined, () => 'q'));
    assert.equal(db.adminQueryLog('recent')[0].user, '(hunt:amy)');
  });

  test('a scroll page is only recent when it fails, and a multi viewer logs nothing', async () => {
    const db = impl({});
    const page = async () => ({ body: { took: 1, hits: { total: 1 } } });
    await db.logSearch(page, undefined, () => '_search/scroll', true);
    assert.equal(db.adminQueryLog('recent').length, 0);
    assert.equal(db.adminQueryLog('slowest').length, 1);
    await assert.rejects(db.logSearch(async () => { throw new Error('gone'); }, undefined, () => '_search/scroll', true));
    assert.equal(db.adminQueryLog('recent').length, 1);

    const multi = impl({}, true);
    await multi.logSearch(page, undefined, () => 'q');
    assert.equal(multi.adminQueryLog('slowest').length, 0);
  });
});
