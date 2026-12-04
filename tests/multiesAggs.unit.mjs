/*
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0

Unit tests for merging aggregation results across clusters in the multi
viewer. Run with `npm run test:unit`.

These are not part of tests.pl: its multi viewer clusters don't share
sessions, so no bucket there ever comes back from more than one cluster.
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';

const cjsRequire = createRequire(import.meta.url);
const { newAggregations, aggConvert2Obj, aggAdd, aggConvert2Arr, cutToSize } = cjsRequire('../viewer/multiesAggs.js');

// merge cluster responses the way multies.js does for one search
const merge = (aggregations, ...responses) => {
  const merged = newAggregations(aggregations);
  for (const response of responses) {
    const copy = structuredClone(response);
    aggConvert2Obj(copy);
    aggAdd(merged, copy);
  }
  aggConvert2Arr(merged);
  return merged;
};

const terms = (buckets) => ({ doc_count_error_upper_bound: 0, sum_other_doc_count: 0, buckets });

describe('top-level metric aggregations', () => {
  const aggregations = {
    bytes: { sum: { field: 'network.bytes' } },
    m0: { max: { field: 'network.bytes' } },
    m1: { min: { field: 'network.bytes' } },
    m2: { cardinality: { field: 'source.ip' } }
  };

  test('combine per their declared operator, whatever their name', () => {
    const merged = merge(aggregations,
      { bytes: { value: 10 }, m0: { value: 7 }, m1: { value: 3 }, m2: { value: 4 } },
      { bytes: { value: 5 }, m0: { value: 9 }, m1: { value: 1 }, m2: { value: 6 } });
    assert.equal(merged.bytes.value, 15);
    assert.equal(merged.m0.value, 9);
    assert.equal(merged.m1.value, 1);
    assert.equal(merged.m2.value, 6, 'a unique count keeps the larger cluster count');
  });

  test('a cluster with no value leaves the other cluster\'s value', () => {
    const merged = merge(aggregations,
      { bytes: { value: 10 }, m0: { value: 7 }, m1: { value: 3 }, m2: { value: 4 } },
      { bytes: { value: null }, m0: { value: null }, m1: { value: null }, m2: { value: null } });
    assert.deepEqual(merged, { bytes: { value: 10 }, m0: { value: 7 }, m1: { value: 3 }, m2: { value: 4 } });
  });
});

describe('cutToSize', () => {
  const bucket = (key, docCount) => ({ key, doc_count: docCount });

  test('keeps the first size buckets and folds the rest into Other', () => {
    const agg = { sum_other_doc_count: 4, buckets: [bucket('a', 9), bucket('b', 5), bucket('c', 3), bucket('d', 1)] };
    cutToSize(agg, 2);
    assert.deepEqual(agg.buckets.map(b => b.key), ['a', 'b']);
    assert.equal(agg.sum_other_doc_count, 8, 'the cut c and d join the 4 already outside');
  });

  test('a list within its size, or no size, is left alone', () => {
    for (const size of [4, 10, 0, undefined]) {
      const agg = { sum_other_doc_count: 4, buckets: [bucket('a', 9), bucket('b', 5), bucket('c', 3), bucket('d', 1)] };
      cutToSize(agg, size);
      assert.equal(agg.buckets.length, 4, `size ${size}`);
      assert.equal(agg.sum_other_doc_count, 4, `size ${size}`);
    }
  });

  test('without an Other count it still cuts, and odd input is ignored', () => {
    const agg = { buckets: [bucket('a', 9), bucket('b', 5)] };
    cutToSize(agg, 1);
    assert.deepEqual(agg, { buckets: [bucket('a', 9)] });
    for (const odd of [undefined, null, {}, { buckets: 'x' }]) {
      assert.doesNotThrow(() => cutToSize(odd, 1));
    }
  });

  test('cuts a merged first level the way the hierarchy endpoint does', () => {
    // two clusters each return their own top 2, so the merge holds 3 values
    const aggregations = { field: { terms: { field: 'protocol', size: 2 } } };
    const merged = merge(aggregations,
      { field: { doc_count_error_upper_bound: 0, sum_other_doc_count: 1, buckets: [bucket('tcp', 6), bucket('udp', 4)] } },
      { field: { doc_count_error_upper_bound: 0, sum_other_doc_count: 0, buckets: [bucket('tcp', 5), bucket('icmp', 2)] } });
    assert.equal(merged.field.buckets.length, 3, 'the merge alone keeps every value');
    cutToSize(merged.field, 2);
    assert.deepEqual(merged.field.buckets.map(b => [b.key, b.doc_count]), [['tcp', 11], ['udp', 4]]);
    assert.equal(merged.field.sum_other_doc_count, 3, 'icmp joins the first cluster\'s 1');
  });
});

describe('filter aggregations', () => {
  // a summary widget's "Other" total: a sum over the sessions with the field
  const aggregations = { othertotal: { filter: { exists: { field: 'source.ip' } }, aggs: { total: { sum: { field: 'network.bytes' } } } } };

  test('a metric inside a filter merges per its operator', () => {
    const merged = merge(aggregations,
      { othertotal: { doc_count: 3, total: { value: 100 } } },
      { othertotal: { doc_count: 2, total: { value: 50 } } });
    assert.deepEqual(merged, { othertotal: { doc_count: 5, total: { value: 150 } } });
  });
});

describe('terms buckets', () => {
  // a summary widget averaging bytes: sum + count per value, ranked by an avg
  const aggregations = {
    agg0: {
      terms: { field: 'source.ip', size: 5, order: { m0o: 'desc' } },
      aggs: {
        m0: { sum: { field: 'network.bytes' } },
        m0c: { value_count: { field: 'network.bytes' } },
        m0o: { avg: { field: 'network.bytes' } },
        m1: { cardinality: { field: 'destination.ip' } }
      }
    }
  };

  test('merge each metric per its operator and re-rank by the weighted average', () => {
    const merged = merge(aggregations,
      { agg0: terms([
        { key: 'x', doc_count: 1, m0: { value: 10 }, m0c: { value: 1 }, m0o: { value: 10 }, m1: { value: 1 } },
        { key: 'y', doc_count: 2, m0: { value: 10 }, m0c: { value: 2 }, m0o: { value: 5 }, m1: { value: 2 } }
      ]) },
      { agg0: terms([
        { key: 'x', doc_count: 3, m0: { value: 6 }, m0c: { value: 3 }, m0o: { value: 2 }, m1: { value: 3 } }
      ]) });

    const [first, second] = merged.agg0.buckets;
    assert.equal(first.key, 'y', 'y averages 5, x now averages 4');
    assert.equal(second.key, 'x');
    assert.equal(second.doc_count, 4);
    assert.equal(second.m0.value, 16);
    assert.equal(second.m0c.value, 4);
    assert.equal(second.m0o.value, 4, '(10 * 1 + 2 * 3) / 4');
    assert.equal(second.m1.value, 3, 'a unique count keeps the larger cluster count');
    assert.equal(merged.agg0._nested, undefined, 'merge bookkeeping is removed');
  });

  test('keys that are Object.prototype names merge like any other value', () => {
    const plain = { agg0: { terms: { field: 'http.uri', size: 10 } } };
    const cluster = () => ({ agg0: terms(['constructor', '__proto__', 'toString'].map(key => ({ key, doc_count: 1 }))) });
    const merged = merge(plain, cluster(), cluster());
    assert.deepEqual(merged.agg0.buckets.map(b => [b.key, b.doc_count]).sort(), [['__proto__', 2], ['constructor', 2], ['toString', 2]]);
  });
});

describe('buckets with no values for the order metric', () => {
  // ES returns a null max for a bucket whose sessions have no network.bytes
  const query = (dir) => ({ a: { terms: { field: 'source.ip', size: 5, order: { m: dir } }, aggs: { m: { max: { field: 'network.bytes' } } } } });
  const cluster1 = { a: terms([{ key: 'x', doc_count: 1, m: { value: null } }, { key: 'y', doc_count: 1, m: { value: 10 } }]) };
  const cluster2 = { a: terms([{ key: 'x', doc_count: 1, m: { value: 30 } }, { key: 'z', doc_count: 1, m: { value: null } }, { key: 'w', doc_count: 1, m: { value: 0 } }]) };
  const ranked = (dir) => merge(query(dir), cluster1, cluster2).a.buckets.map(b => [b.key, b.m.value]);

  test('rank last whichever way the metric is ordered, a 0 is still a value', () => {
    assert.deepEqual(ranked('desc'), [['x', 30], ['y', 10], ['w', 0], ['z', null]]);
    assert.deepEqual(ranked('asc'), [['w', 0], ['y', 10], ['x', 30], ['z', null]]);
  });

  test('take the value of a cluster that has one', () => {
    assert.deepEqual(merge(query('desc'), cluster2, cluster1).a.buckets.map(b => [b.key, b.m.value]), [['x', 30], ['y', 10], ['w', 0], ['z', null]], 'either cluster first');
  });
});

describe('an order of several keys', () => {
  // a metric first, its ties by count: the summary's rarest values (fewest
  // distinct hosts) with the most used of each tie first
  const query = { a: { terms: { field: 'tls.ja4', size: 5, order: [{ m: 'asc' }, { _count: 'desc' }] }, aggs: { m: { max: { field: 'x' } } } } };
  const cluster1 = { a: terms([{ key: 'p', doc_count: 2, m: { value: 1 } }, { key: 'q', doc_count: 9, m: { value: 1 } }]) };
  const cluster2 = { a: terms([{ key: 'r', doc_count: 5, m: { value: 1 } }, { key: 's', doc_count: 50, m: { value: 3 } }]) };

  test('each key breaks the ties of the one before', () => {
    assert.deepEqual(merge(query, cluster1, cluster2).a.buckets.map(b => b.key), ['q', 'r', 'p', 's']);
  });
});

describe('histogram buckets', () => {
  const bucket = (key, docCount, bytes) => ({ key, doc_count: docCount, bytes: { value: bytes } });
  const histogram = (buckets) => ({ buckets });
  const cluster1 = { ports: histogram([bucket(0, 5, 50), bucket(1024, 2, 900), bucket(3072, 1, 10)]) };
  const cluster2 = { ports: histogram([bucket(0, 1, 5), bucket(2048, 4, 40), bucket(3072, 2, 20)]) };

  test('merge by key and come back in key order with no order asked for', () => {
    const merged = merge({ ports: { histogram: { field: 'destination.port', interval: 1024 }, aggs: { bytes: { sum: { field: 'network.bytes' } } } } }, cluster1, cluster2);
    assert.deepEqual(merged.ports, histogram([bucket(0, 6, 55), bucket(1024, 2, 900), bucket(2048, 4, 40), bucket(3072, 3, 30)]));
  });

  test('rank by the order asked for, as a single cluster does', () => {
    const query = (order) => ({ ports: { histogram: { field: 'destination.port', interval: 1024, min_doc_count: 1, order }, aggs: { bytes: { sum: { field: 'network.bytes' } } } } });
    assert.deepEqual(merge(query({ _count: 'desc' }), cluster1, cluster2).ports.buckets.map(b => b.key), [0, 2048, 3072, 1024], 'by sessions');
    assert.deepEqual(merge(query({ _count: 'asc' }), cluster1, cluster2).ports.buckets.map(b => b.key), [1024, 3072, 2048, 0], 'fewest sessions first');
    assert.deepEqual(merge(query({ bytes: 'desc' }), cluster1, cluster2).ports.buckets.map(b => b.key), [1024, 0, 2048, 3072], 'by a metric sub-aggregation');
    assert.deepEqual(merge(query({ _key: 'desc' }), cluster1, cluster2).ports.buckets.map(b => b.key), [3072, 2048, 1024, 0], 'by key descending');
  });

  test('carry no sum_other_doc_count, as a histogram response has none', () => {
    const merged = merge({ ports: { histogram: { field: 'destination.port', interval: 1024, order: { _count: 'desc' } } } }, cluster1, cluster2);
    assert.equal(merged.ports.sum_other_doc_count, undefined);
    assert.equal(merged.ports.doc_count_error_upper_bound, undefined);
  });
});

describe('nested terms', () => {
  // a summary bar of source.ip split by its top 2 protocols
  const aggregations = {
    agg0: {
      terms: { field: 'source.ip', size: 5, order: { _count: 'desc' } },
      aggs: {
        m0: { sum: { field: 'network.bytes' } },
        split: {
          terms: { field: 'protocol', size: 2, order: { _count: 'desc' } },
          aggs: { m0: { sum: { field: 'network.bytes' } } }
        }
      }
    }
  };

  test('a value in several clusters merges its split, re-ranked and cut to size', () => {
    const merged = merge(aggregations,
      { agg0: terms([{
        key: 'ip1',
        doc_count: 6,
        m0: { value: 60 },
        split: terms([{ key: 'tcp', doc_count: 5, m0: { value: 50 } }, { key: 'udp', doc_count: 1, m0: { value: 10 } }])
      }]) },
      { agg0: terms([{
        key: 'ip1',
        doc_count: 8,
        m0: { value: 80 },
        split: terms([{ key: 'udp', doc_count: 6, m0: { value: 60 } }, { key: 'icmp', doc_count: 2, m0: { value: 20 } }])
      }]) });

    const [ip1] = merged.agg0.buckets;
    assert.equal(ip1.doc_count, 14);
    assert.equal(ip1.m0.value, 140);
    assert.deepEqual(ip1.split.buckets.map(b => [b.key, b.doc_count, b.m0.value]), [['udp', 7, 70], ['tcp', 5, 50]]);
    assert.equal(ip1.split.sum_other_doc_count, 2, 'the cut icmp bucket counts toward Other');
  });

  test('a fractional size cuts like ES does, and an unusable one does not cut', () => {
    const withSplitSize = (size) => {
      const aggs = structuredClone(aggregations);
      aggs.agg0.aggs.split.terms.size = size;
      return aggs;
    };
    const clusters = [
      { agg0: terms([{ key: 'ip1', doc_count: 6, split: terms([{ key: 'tcp', doc_count: 5 }, { key: 'udp', doc_count: 1 }]) }]) },
      { agg0: terms([{ key: 'ip1', doc_count: 8, split: terms([{ key: 'udp', doc_count: 6 }, { key: 'icmp', doc_count: 2 }]) }]) }
    ];
    const splitKeys = (size) => merge(withSplitSize(size), ...clusters).agg0.buckets[0].split.buckets.map(b => b.key);

    assert.deepEqual(splitKeys(1.5), ['udp'], 'floored to 1');
    assert.deepEqual(splitKeys('2'), ['udp', 'tcp']);
    // objects (even ones whose conversion throws) and arrays don't become a size
    for (const size of [-1, 0, 'abc', null, [2], { valueOf: null, toString: null }]) {
      assert.deepEqual(splitKeys(size), ['udp', 'tcp', 'icmp'], `size ${JSON.stringify(size)} leaves the split uncut`);
    }
  });

  test('a value in one cluster keeps that cluster\'s split', () => {
    const split = terms([{ key: 'tcp', doc_count: 2, m0: { value: 20 } }]);
    const merged = merge(aggregations,
      { agg0: terms([{ key: 'ip1', doc_count: 2, m0: { value: 20 }, split }]) },
      { agg0: terms([{ key: 'ip2', doc_count: 1, m0: { value: 5 }, split: terms([]) }]) });
    assert.deepEqual(merged.agg0.buckets.map(b => b.key), ['ip1', 'ip2']);
    assert.deepEqual(merged.agg0.buckets[0].split, split);
  });

  test('every level of a deeper hierarchy merges (spigraphhierarchy)', () => {
    const level = (field, size, aggs) => ({
      terms: { field, size },
      aggregations: { srcip: { cardinality: { field: 'source.ip' } }, ...aggs }
    });
    const hierarchy = { field: level('protocol', 5, { field: level('destination.port', 5, { field: level('host.http', 2) }) }) };
    const leaf = (key, doc_count, srcip) => ({ key, doc_count, srcip: { value: srcip } });
    const cluster = (hosts) => ({
      field: terms([{
        key: 'tcp',
        doc_count: 10,
        srcip: { value: 4 },
        field: terms([{ key: 80, doc_count: 10, srcip: { value: 4 }, field: terms(hosts) }])
      }])
    });

    const merged = merge(hierarchy,
      cluster([leaf('a.com', 6, 2), leaf('b.com', 4, 2)]),
      cluster([leaf('c.com', 9, 5), leaf('b.com', 1, 1)]));

    const [tcp] = merged.field.buckets;
    assert.equal(tcp.doc_count, 20);
    assert.equal(tcp.srcip.value, 4);
    const [port80] = tcp.field.buckets;
    assert.equal(port80.doc_count, 20);
    assert.deepEqual(port80.field.buckets.map(b => [b.key, b.doc_count]), [['c.com', 9], ['a.com', 6]]);
  });
});
