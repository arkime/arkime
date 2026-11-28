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
