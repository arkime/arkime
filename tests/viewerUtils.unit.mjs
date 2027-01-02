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

describe('ViewerUtils.ipPortPairs', () => {
  // an address bucket with its ports, as a two level terms aggregation answers
  const ip = (key, total, ports) => ({ key, doc_count: total, port: { buckets: ports.map(([port, n]) => ({ key: port, doc_count: n, bytes: { value: n * 10 } })) } });
  const sessions = (bucket) => bucket.doc_count;
  const keys = (buckets) => buckets.map(b => [b.key, b.doc_count]);

  test('the pairs of every address are ranked together, keyed ip_port', () => {
    const ips = [ip('10.0.0.1', 100, [[443, 60], [80, 40]]), ip('10.0.0.2', 70, [[53, 70]]), ip('fe80::1', 5, [[22, 5]])];
    const { buckets, complete } = ViewerUtils.ipPortPairs(ips, 3, 3, sessions);
    assert.deepEqual(keys(buckets), [['10.0.0.2_53', 70], ['10.0.0.1_443', 60], ['10.0.0.1_80', 40]]);
    assert.equal(buckets[0].bytes.value, 700, 'a pair keeps its own sub aggregations');
    assert.equal(complete, true, 'every address was looked at');
  });

  test('ties are broken by key, as a terms aggregation does', () => {
    const ips = [ip('10.0.0.2', 9, [[80, 9]]), ip('10.0.0.1', 9, [[443, 9]]), ip('10.0.0.10', 9, [[25, 9]])];
    assert.deepEqual(keys(ViewerUtils.ipPortPairs(ips, 3, 3, sessions).buckets).map(k => k[0]), ['10.0.0.10_25', '10.0.0.1_443', '10.0.0.2_80']);
  });

  test('complete when the last address looked at has less than the last pair kept', () => {
    const ips = [ip('a', 100, [[1, 90], [2, 10]]), ip('b', 80, [[1, 80]]), ip('c', 30, [[1, 30]])];
    // top 2 pairs are 90 and 80, the addresses not answered have at most 30
    assert.equal(ViewerUtils.ipPortPairs(ips, 3, 2, sessions, true).complete, true);
    // top 3 pairs end at 30: an address not answered could have a pair of 30 too
    assert.equal(ViewerUtils.ipPortPairs(ips, 3, 3, sessions, true).complete, false);
    // the same, when nothing says there are more addresses
    assert.equal(ViewerUtils.ipPortPairs(ips, 3, 3, sessions, false).complete, true);
  });

  test('an address spread over many ports can hide a better pair behind it', () => {
    // each address answered has 50 sessions, 10 a port; one not answered could have 49 on one port
    const spread = (key) => ip(key, 50, [[1, 10], [2, 10], [3, 10]]);
    const res = ViewerUtils.ipPortPairs([spread('a'), spread('b')], 2, 2, sessions, true);
    assert.equal(res.complete, false);
    assert.equal(res.buckets.length, 2);
  });

  test('addresses past ipSize (a multi viewer answers more) are not looked at, and count as more', () => {
    const ips = [ip('a', 100, [[1, 100]]), ip('b', 90, [[1, 90]]), ip('c', 95, [[1, 95]])];
    const res = ViewerUtils.ipPortPairs(ips, 2, 2, sessions);
    assert.deepEqual(keys(res.buckets), [['a_1', 100], ['b_1', 90]]);
    assert.equal(res.complete, false, 'the last address looked at has as much as the last pair');
    assert.equal(ViewerUtils.ipPortPairs(ips, 2, 1, sessions).complete, true);
  });

  test('fewer pairs than wanted is only complete when every address was looked at', () => {
    const ips = [ip('a', 10, [[1, 10]])];
    assert.equal(ViewerUtils.ipPortPairs(ips, 3, 5, sessions, true).complete, false);
    assert.equal(ViewerUtils.ipPortPairs(ips, 3, 5, sessions).complete, true);
    assert.deepEqual(ViewerUtils.ipPortPairs(undefined, 3, 5, sessions), { buckets: [], complete: true });
    assert.equal(ViewerUtils.ipPortPairs([ip('a', 10, [])], 3, 5, sessions).buckets.length, 0, 'an address with no port has no pair');
  });

  test('each address gives at most count ports', () => {
    const ips = [ip('a', 100, [[1, 40], [2, 30], [3, 20], [4, 10]])];
    assert.deepEqual(keys(ViewerUtils.ipPortPairs(ips, 3, 2, sessions).buckets), [['a_1', 40], ['a_2', 30]]);
  });
});

describe('ViewerUtils.addPairSums', () => {
  const ip = (key, ports) => ({ key, port: { buckets: ports } });

  test('two pairs with the same joined key each get their own sums', () => {
    const found = [ip('svc', [{ key: 'app_1', doc_count: 90 }]), ip('svc_app', [{ key: '1', doc_count: 40 }])];
    const { buckets } = ViewerUtils.ipPortPairs(found, 2, 10, b => b.doc_count);
    assert.deepEqual(buckets.map(b => b.key), ['svc_app_1', 'svc_app_1']);
    const sums = [ip('svc_app', [{ key: '1', doc_count: 41, bytes: { value: 400 } }]), ip('svc', [{ key: 'app_1', doc_count: 90, bytes: { value: 900 } }])];
    assert.deepEqual(ViewerUtils.addPairSums(buckets, sums), [
      { key: 'svc_app_1', doc_count: 90, pair: ['svc', 'app_1'], bytes: { value: 900 } },
      { key: 'svc_app_1', doc_count: 41, pair: ['svc_app', '1'], bytes: { value: 400 } }
    ]);
  });

  test('a pair the sums do not have stays as it was', () => {
    const pair = { key: 'a_1', doc_count: 3, pair: ['a', 1] };
    for (const sums of [undefined, [], [ip('a', [])], [{ key: 'a' }], [ip('a', [{ key: 2, doc_count: 9 }])]]) {
      assert.deepEqual(ViewerUtils.addPairSums([pair], sums), [pair]);
    }
  });
});

describe('ViewerUtils.bucketValue', () => {
  test('a boolean is named true or false, anything else by its key', () => {
    assert.equal(ViewerUtils.bucketValue({ key: 1, key_as_string: 'true', doc_count: 2 }), 'true');
    assert.equal(ViewerUtils.bucketValue({ key: 0, key_as_string: 'false', doc_count: 2 }), 'false');
    assert.equal(ViewerUtils.bucketValue({ key: 0, doc_count: 2 }), 0);
    assert.equal(ViewerUtils.bucketValue({ key: '', doc_count: 2 }), '');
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
