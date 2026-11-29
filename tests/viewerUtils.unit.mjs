/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests for viewer/viewerUtils.js. Run with `npm run test:unit`.
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';

const cjsRequire = createRequire(import.meta.url);
const ViewerUtils = cjsRequire('../viewer/viewerUtils.js');

describe('ViewerUtils.isSafeSegment', () => {
  test('allows the session ids Db.session2Sid makes', () => {
    for (const sid of [
      '3@191021-abcdefghijklmnopqrstuvwxyz_-AB',
      '3@191021:191021-abcd',
      'x@other_index-2024.01.02:AbC_d-123'
    ]) {
      assert.equal(ViewerUtils.isSafeSegment(sid), true, sid);
    }
  });

  test('allows node names', () => {
    for (const node of ['test', 'sensor-01', 'sensor_01.example.com', 'a']) {
      assert.equal(ViewerUtils.isSafeSegment(node), true, node);
    }
  });

  test('refuses anything that would change the s2s path or ids body', () => {
    for (const bad of [
      '', '.', '..', 'a/b', '../a', 'a\\b', 'a?b=1', 'a#b', 'a&ids=b', 'a,b', 'a%2Fb', 'a b', 'a\nb', 'a\0b', 'é'
    ]) {
      assert.equal(ViewerUtils.isSafeSegment(bad), false, JSON.stringify(bad));
    }
  });

  test('refuses non strings', () => {
    for (const bad of [undefined, null, 1, true, ['a'], { toString: () => 'a' }]) {
      assert.equal(ViewerUtils.isSafeSegment(bad), false);
    }
  });
});

describe('ViewerUtils percentiles', () => {
  test('percentileAgg asks for one HDR digest of every percent, once each', () => {
    assert.deepEqual(ViewerUtils.percentileAgg('length', 95), {
      percentiles: { field: 'length', percents: [95], hdr: { number_of_significant_value_digits: ViewerUtils.PERCENTILE_HDR_DIGITS } }
    });
    assert.deepEqual(ViewerUtils.percentileAgg('length', [50, 25, 50, 75]).percentiles.percents, [50, 25, 75]);
  });

  test('a ranking candidate\'s percentile is a t-digest, not an HDR histogram', () => {
    assert.deepEqual(ViewerUtils.percentileAgg('length', 95, true), {
      percentiles: { field: 'length', percents: [95], tdigest: { compression: ViewerUtils.PERCENTILE_TDIGEST_COMPRESSION } }
    });
    assert.ok(ViewerUtils.PERCENTILE_TDIGEST_COMPRESSION >= 300, 'the default 100 is far off on a long tailed field');
    const aggs = ViewerUtils.percentileAggs('m0', 'length', 95, true);
    assert.deepEqual(Object.keys(aggs), ['m0', 'm0Mn', 'm0Mx']);
    assert.ok(aggs.m0.percentiles.tdigest && !aggs.m0.percentiles.hdr);
    assert.ok(ViewerUtils.percentileAggs('m0', 'length', 95).m0.percentiles.hdr, 'everything else keeps the HDR histogram');
  });

  test('percentileAggs adds the field min and max', () => {
    assert.deepEqual(Object.keys(ViewerUtils.percentileAggs('m0', 'length', 95)), ['m0', 'm0Mn', 'm0Mx']);
    assert.deepEqual(ViewerUtils.percentileAggs('m0', 'length', 95).m0Mx, { max: { field: 'length' } });
  });

  test('percentileValue picks the percent asked for, else the first', () => {
    const result = { values: { '25.0': 10, '50.0': 20, '95.0': 90 } };
    assert.equal(ViewerUtils.percentileValue(result, 50), 20);
    assert.equal(ViewerUtils.percentileValue(result, 95), 90);
    assert.equal(ViewerUtils.percentileValue(result), 10);
    assert.equal(ViewerUtils.percentileValue(result, 99), 10, 'a percent not asked for is the first');
    assert.equal(ViewerUtils.percentileValue({ value: 7 }), 7, 'ClickHouse answers one percent as a value');
    assert.equal(ViewerUtils.percentileValue({ values: { '95.0': null } }, 95), 0, 'a bucket without values');
    assert.equal(ViewerUtils.percentileValue(undefined), 0);
    assert.equal(ViewerUtils.percentileHasValue({ values: { '95.0': null } }, 95), false, 'a bucket without values has none');
    assert.equal(ViewerUtils.percentileHasValue({ values: { '95.0': 0 } }, 95), true, 'a 0 is a value');
    assert.equal(ViewerUtils.percentileHasValue({ value: 7 }, 95), true);
    assert.equal(ViewerUtils.percentileHasValue(undefined, 95), false);
  });

  test('an HDR value outside the min and max is clamped to them', () => {
    // one session of 123969 bytes: HDR at 2 digits says 123904
    assert.equal(ViewerUtils.percentileValue({ values: { '95.0': 123904 } }, 95, 123969, 123969), 123969);
    assert.equal(ViewerUtils.percentileValue({ values: { '95.0': 1200 } }, 95, 0, 1100), 1100);
    assert.equal(ViewerUtils.percentileValue({ values: { '95.0': 500 } }, 95, 100, 1000), 500);
    assert.equal(ViewerUtils.percentileValue({ values: { '95.0': 500 } }, 95, null, undefined), 500, 'no bounds, no clamp');
  });

  test('percentileIn reads an aggregation and its bounds from a bucket', () => {
    const bucket = { m0: { values: { '95.0': 123904, '25.0': 123904 } }, m0Mn: { value: 123969 }, m0Mx: { value: 123969 } };
    assert.equal(ViewerUtils.percentileIn(bucket, 'm0', 95), 123969);
    assert.equal(ViewerUtils.percentileIn(bucket, 'm0', 25), 123969);
    assert.equal(ViewerUtils.percentileIn({}, 'm0', 95), 0);
  });

  // buckets as a terms aggregation ordered by sessions answers them
  const pctBucket = (key, sessions, p95, min, max) => ({
    key, doc_count: sessions, m0: { values: { '95.0': p95 } }, m0Mn: { value: min }, m0Mx: { value: max }
  });
  const keys = (buckets) => buckets.map(b => b.key);

  test('rankByPercentile ranks the candidates by their percentile, whatever their sessions', () => {
    const buckets = [pctBucket('busy', 900, 20, 1, 5000), pctBucket('slow', 50, 800, 1, 900), pctBucket('mid', 10, 300, 1, 400)];
    assert.deepEqual(keys(ViewerUtils.rankByPercentile(buckets, 'm0', 95)), ['slow', 'mid', 'busy']);
    assert.deepEqual(keys(ViewerUtils.rankByPercentile(buckets, 'm0', 95, 'asc')), ['busy', 'mid', 'slow']);
    assert.deepEqual(keys(buckets), ['busy', 'slow', 'mid'], 'the buckets given are left as they were');
  });

  test('rankByPercentile ranks by the clamped value and keeps ties in the order given', () => {
    // HDR says 1200 for a value whose sessions are at most 1000
    const buckets = [pctBucket('a', 9, 1100, 1, 1100), pctBucket('b', 8, 1200, 1, 1000), pctBucket('c', 7, 1100, 1, 1100)];
    assert.deepEqual(keys(ViewerUtils.rankByPercentile(buckets, 'm0', 95)), ['a', 'c', 'b']);
  });

  test('rankByPercentile puts the values with no percentile last, either way', () => {
    const none = { key: 'none', doc_count: 500, m0: { values: { '95.0': null } }, m0Mn: { value: null }, m0Mx: { value: null } };
    const buckets = [none, pctBucket('x', 5, 10, 1, 10), pctBucket('y', 4, 30, 1, 30)];
    assert.deepEqual(keys(ViewerUtils.rankByPercentile(buckets, 'm0', 95)), ['y', 'x', 'none']);
    assert.deepEqual(keys(ViewerUtils.rankByPercentile(buckets, 'm0', 95, 'asc')), ['x', 'y', 'none']);
    assert.deepEqual(ViewerUtils.rankByPercentile(undefined, 'm0', 95), []);
  });

  test('rankByPercentile reads a single value answer (ClickHouse)', () => {
    const buckets = [{ key: 'a', m0: { value: 5 } }, { key: 'b', m0: { value: 9 } }];
    assert.deepEqual(keys(ViewerUtils.rankByPercentile(buckets, 'm0', 95)), ['b', 'a']);
  });
});

describe('ViewerUtils.timelineFilters', () => {
  const req = (query, timelineDataFilters) => ({ query, user: { settings: timelineDataFilters ? { timelineDataFilters } : {} } });

  test("the user's filters, old names made new, and the metric field", () => {
    assert.deepEqual(ViewerUtils.timelineFilters(req({}, ['totPackets', 'totBytes', 'totDataBytes'])), ['network.packets', 'network.bytes', 'totDataBytes']);
    assert.deepEqual(ViewerUtils.timelineFilters(req({ metricField: 'tcpflags.syn' }, ['network.packets'])), ['network.packets', 'tcpflags.syn']);
    assert.deepEqual(ViewerUtils.timelineFilters(req({ metricField: 'network.packets' }, ['network.packets'])), ['network.packets']);
  });

  test('the defaults when the user has none', () => {
    assert.deepEqual(ViewerUtils.timelineFilters(req({})), ['network.packets', 'network.bytes', 'totDataBytes']);
  });

  test('metricOnly: just the metric field, or nothing besides sessions', () => {
    for (const metricOnly of [true, 'true']) {
      assert.deepEqual(ViewerUtils.timelineFilters(req({ metricOnly, metricField: 'network.bytes' }, ['network.packets'])), ['network.bytes']);
      assert.deepEqual(ViewerUtils.timelineFilters(req({ metricOnly })), []);
    }
    assert.deepEqual(ViewerUtils.timelineFilters(req({ metricOnly: 'false' })), ['network.packets', 'network.bytes', 'totDataBytes']);
  });

  test('the query it runs, when not the request\'s own', () => {
    const r = req({}, ['network.packets']);
    assert.deepEqual(ViewerUtils.timelineFilters(r, { metricOnly: true, metricField: 'tcpflags.syn' }), ['tcpflags.syn']);
  });
});
