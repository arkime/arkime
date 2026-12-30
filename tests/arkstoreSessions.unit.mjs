/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

arkstore/arkstore.sessions.js, the viewer's arkstore sessions db, on a scratch directory. Skipped when arkstore.node isn't built.
*/
import { test, describe, before, after } from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { createRequire } from 'node:module';
import { DatabaseSync } from 'node:sqlite';

const cjsRequire = createRequire(import.meta.url);
const built = fs.existsSync(new URL('../arkstore/arkstore.node', import.meta.url));

describe('arkstore sessions', { skip: !built && 'arkstore.node not built' }, () => {
  let tmp, S, make, all;
  const opened = [];
  const fieldsMap = {
    'source.ip': { type: 'ip', dbField: 'source.ip' },
    'cert.notAfter': { type: 'date', dbField: 'cert.notAfter' }
  };
  const IDX = 'u_sessions3-*';
  const DAY = 'u_sessions3-261221';
  const T = Date.UTC(2026, 11, 21);
  const doc = (n, extra = {}) => ({ index: DAY, _id: `id${n}`, firstPacket: T + n * 3600000, lastPacket: T + n * 3600000, node: 'test', n, 'source.ip': `10.9.0.${n}`, ...extra });

  before(async () => {
    const { arkstore, openDir, closeDir } = cjsRequire('../arkstore/arkstore.js');
    const EsQuery = cjsRequire('../common/esQuery.js');
    const { defineSessions } = cjsRequire('../arkstore/arkstore.sessions.js');
    tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'arkstore-sessions-unit-'));
    S = defineSessions({ arkstore, openDir, closeDir, QueryLog: cjsRequire('../common/queryLog.js'), ArkimeConfig: { get: (k, d) => k === 'arkstoreRefreshInterval' ? 0 : d } });
    make = (dir = 'db') => {
      const s = new S({ sessionsDbUrl: `arkstore://${tmp}/${dir}`, prefix: 'u_', fieldsMap: () => fieldsMap, EsQuery });
      opened.push(s);
      return s;
    };
    all = make();
    await all.writeSessions([
      doc(1, { http: { host: ['a.example.com'], hostTokens: ['a', 'example', 'com'] }, 'network.bytes': 100 }),
      doc(2, { 'network.bytes': 100, cert: { notAfter: 9e15 } }),
      doc(3, { 'network.bytes': 600 }),
      doc(4, { 'network.bytes': 600 }),
      doc(5, { 'network.bytes': 2600 })
    ], { refresh: true });
  });

  after(async () => {
    for (const s of opened) { await s.close(); }
    fs.rmSync(tmp, { recursive: true, force: true });
  });

  const count = async (query, s = all) => (await s.searchSessions(IDX, { query, size: 0 })).hits.total;
  const aggs = async (a) => (await all.searchSessions(IDX, { query: { match_all: {} }, size: 0, aggs: { a } })).aggregations.a;

  test('a shortcut changed by another instance reaches one that never synced', async () => {
    const lk = { terms: { 'source.ip': { index: 'u_lookups', id: 'sc1', path: 'ip' } } };
    const other = make();
    await all.syncShortcuts([{ _id: 'sc1', _source: { ip: ['10.9.0.1', '10.9.0.2'] } }]);
    assert.equal(await count(lk, other), 2);
    await new Promise(resolve => setTimeout(resolve, 5));
    await all.syncShortcuts([{ _id: 'sc1', _source: { ip: ['10.9.0.3'] } }]);
    assert.equal(await count(lk, all), 1);
    assert.equal(await count(lk, other), 1);
  });

  test('expireSessions deletes only this prefix\'s indices whose newest session is older than days', async () => {
    const s = make('expire');
    const old = Date.UTC(2025, 0, 1);
    const other = new S({ sessionsDbUrl: `arkstore://${tmp}/expire`, prefix: 'v_', fieldsMap: () => fieldsMap, EsQuery: cjsRequire('../common/esQuery.js') });
    opened.push(other);
    await s.writeSessions([
      { index: 'u_sessions3-250101', _id: 'old', firstPacket: old, lastPacket: old, node: 'test' },
      { index: 'u_sessions3-261220', _id: 'new', firstPacket: T - 86400000, lastPacket: T - 86400000, node: 'test' }
    ], { refresh: true });
    await other.writeSessions([{ index: 'v_sessions3-250101', _id: 'otherold', firstPacket: old, lastPacket: old, node: 'test' }], { refresh: true });
    assert.deepEqual(await s.expireSessions({ days: -1, now: T }), []);
    assert.deepEqual(await s.expireSessions({ days: 0, now: T }), []);
    assert.deepEqual(await s.expireSessions({ days: NaN, now: T }), []);
    assert.deepEqual(await s.expireSessions({ days: 365, now: T }), ['u_sessions3-250101']);
    assert.equal((await s.searchSessions(IDX, { query: { match_all: {} }, size: 0 })).hits.total, 1);
    assert.equal((await other.searchSessions('v_sessions3-*', { query: { match_all: {} }, size: 0 })).hits.total, 1);
    assert.deepEqual(await s.expireSessions({ days: 365, now: T }), []);
  });

  test('two viewers on one directory expiring at once delete each index once, without an error', async () => {
    const a = make('race');
    const b = make('race');
    const old = Date.UTC(2025, 0, 1);
    await a.writeSessions([1, 2, 3, 4].map(d => ({ index: `u_sessions3-25010${d}`, _id: `r${d}`, firstPacket: old, lastPacket: old, node: 'test' })), { refresh: true });
    const [x, y] = await Promise.all([a.expireSessions({ days: 365, now: T }), b.expireSessions({ days: 365, now: T })]);
    assert.deepEqual([...x, ...y].sort(), ['u_sessions3-250101', 'u_sessions3-250102', 'u_sessions3-250103', 'u_sessions3-250104']);
  });

  test('a doc with an index the library can\'t make is skipped and later writes still work', async () => {
    const s = make('badidx');
    const long = `u_sessions3-${'a'.repeat(200)}`;
    const start = s.droppedSessions();
    await s.writeSessions([doc(1), { ...doc(2), index: long }, { ...doc(3), index: 'other_sessions3-261221' }, doc(4)], { refresh: true });
    assert.equal(s.droppedSessions() - start, 2);
    await s.writeSessions([doc(5)], { refresh: true });
    assert.equal(await count({ match_all: {} }, s), 3);
    // a batch of only bad docs is thrown back, so they aren't counted as dropped too
    await assert.rejects(s.writeSessions([{ ...doc(6), index: long }]), err => err.statusCode === 400);
    assert.equal(s.droppedSessions() - start, 2);
    // the library refuses one at ingest as well, for capture's writes
    const { arkstore, openDir, closeDir } = cjsRequire('../arkstore/arkstore.js');
    const h = openDir(`arkstore://${tmp}/badidx`);
    await assert.rejects(arkstore().ingest(h.db, JSON.stringify({ ...doc(7), index: long }) + '\n'), /bad index name/);
    await arkstore().flush(h.db);
    closeDir(h);
  });

  test('a date field that no date can hold stays a number', async () => {
    const hit = (await all.searchSessions(IDX, { query: { term: { n: 2 } }, size: 1 })).hits.hits[0];
    assert.deepEqual(hit.fields['cert.notAfter'], [9e15]);
  });

  test('hits leave out the *Tokens fields like ES', async () => {
    const hit = (await all.searchSessions(IDX, { query: { term: { n: 1 } }, size: 1 })).hits.hits[0];
    assert.deepEqual(hit._source.http, { host: ['a.example.com'] });
    assert.equal(hit.fields['http.hostTokens'], undefined);
    // still searchable
    assert.equal(await count({ match: { 'http.hostTokens': 'example' } }), 1);
  });

  test('a histogram orders by every key of its order', async () => {
    const a = await aggs({ histogram: { field: 'network.bytes', interval: 500, min_doc_count: 1, order: [{ s: 'desc' }, { _count: 'desc' }] }, aggs: { s: { min: { field: 'n' } } } });
    assert.deepEqual(a.buckets.map(b => b.key), [2500, 500, 0]);
    const byCount = await aggs({ histogram: { field: 'network.bytes', interval: 500, min_doc_count: 1, order: [{ u: 'desc' }, { _count: 'desc' }] }, aggs: { u: { cardinality: { field: 'node' } } } });
    assert.deepEqual(byCount.buckets.map(x => [x.key, x.doc_count]), [[0, 2], [500, 2], [2500, 1]]);
  });

  test('terms ordered by a distinct count give the same counts alone and beside another metric', async () => {
    const s = make('distinct');
    const docs = Array.from({ length: 300 }, (_, i) => ({
      index: `u_sessions3-2612${21 + i % 3}`,
      _id: `d${i}`,
      firstPacket: T,
      lastPacket: T,
      node: `n${i % 7}`,
      source: { ip: `10.0.0.${i % (3 + i % 7)}` },
      tags: [`t${i % 5}`, `t${i % 11}`]
    }));
    for (let i = 0; i < 3; i++) { await s.writeSessions(docs.filter((_, n) => n % 3 === i), { refresh: true }); }
    const expected = (values, field) => {
      const sets = {};
      for (const d of docs) { for (const v of new Set(values(d))) { sets[v] ??= new Set(); for (const x of field(d)) { sets[v].add(x); } } }
      return Object.fromEntries(Object.entries(sets).map(([k, v]) => [k, v.size]));
    };
    const cases = [
      ['node', 'source.ip', d => [d.node], d => [d.source.ip]],
      ['tags', 'node', d => d.tags, d => [d.node]],
      ['node', 'tags', d => [d.node], d => d.tags],
      ['source.ip', 'tags', d => [d.source.ip], d => d.tags]
    ];
    for (const [field, of, values, counted] of cases) {
      const ask = async (more) => (await s.searchSessions(IDX, { query: { match_all: {} }, size: 0, aggs: { a: { terms: { field, size: 50, order: [{ u: 'desc' }, { _count: 'desc' }] }, aggs: { u: { cardinality: { field: of } }, ...more } } } })).aggregations.a.buckets;
      const alone = await ask({});
      assert.deepEqual(Object.fromEntries(alone.map(b => [b.key, b.u.value])), expected(values, counted), `${field} by ${of}`);
      const beside = await ask({ m: { max: { field: 'lastPacket' } } });
      assert.deepEqual(beside.map(b => [b.key, b.doc_count, b.u.value]), alone.map(b => [b.key, b.doc_count, b.u.value]));
    }
    const none = (await s.searchSessions(IDX, { query: { match_all: {} }, size: 0, aggs: { a: { terms: { field: 'node', order: { u: 'desc' } }, aggs: { u: { cardinality: { field: 'http.host' } } } } } })).aggregations.a.buckets;
    assert.deepEqual(new Set(none.map(b => b.u.value)), new Set([0]));
  });

  test('checkWriteSessions fails on a directory that can\'t be written', { skip: process.getuid?.() === 0 && 'root writes anywhere' }, async () => {
    const s = make('ro');
    await s.checkWriteSessions();
    fs.chmodSync(`${tmp}/ro`, 0o555);
    try {
      await assert.rejects(s.checkWriteSessions(), /can't write/);
    } finally {
      fs.chmodSync(`${tmp}/ro`, 0o755);
    }
  });

  test('histograms answer ES options like ES or refuse them', async () => {
    // min_doc_count defaults to 0, empty buckets have null metrics like ES
    const filled = await aggs({ histogram: { field: 'network.bytes', interval: 500 }, aggs: { mn: { min: { field: 'n' } }, sm: { sum: { field: 'n' } } } });
    assert.deepEqual(filled.buckets.map(b => b.key), [0, 500, 1000, 1500, 2000, 2500]);
    assert.deepEqual(filled.buckets[2], { key: 1000, doc_count: 0, mn: { value: null }, sm: { value: 0 } });
    const hard = await aggs({ histogram: { field: 'network.bytes', interval: 500, hard_bounds: { min: 500, max: 1000 } } });
    assert.deepEqual(hard.buckets.map(b => b.key), [500, 1000]);
    const off = await aggs({ date_histogram: { field: 'firstPacket', fixed_interval: '1d', offset: '6h', min_doc_count: 1 } });
    assert.deepEqual(off.buckets.map(b => b.key), [T - 18 * 3600000]);
    // ES weeks start on Monday, Dec 21 2026 is one
    const week = await aggs({ date_histogram: { field: 'firstPacket', calendar_interval: 'week', min_doc_count: 1 } });
    assert.deepEqual(week.buckets.map(b => b.key), [T]);
    await assert.rejects(aggs({ date_histogram: { field: 'firstPacket', fixed_interval: '1d', time_zone: 'America/New_York' } }), /time_zone/);
    await assert.rejects(aggs({ terms: { field: 'node', missing: 'none' } }), /terms missing/);
    await assert.rejects(all.searchScroll(IDX, { query: { match_all: {} }, aggs: { a: { terms: { field: 'node' } } } }, { scroll: '1m' }), /aggregations in a scroll/);
    // the old interval: 'week' is a calendar week too
    const oldWeek = await aggs({ date_histogram: { field: 'firstPacket', interval: 'week', min_doc_count: 1 } });
    assert.deepEqual(oldWeek.buckets.map(b => b.key), [T]);
    // a date offset is a duration, a numeric string is refused like ES
    await assert.rejects(aggs({ date_histogram: { field: 'firstPacket', fixed_interval: '1d', offset: '3600000' } }), /offset/);
    // too many empty buckets to fill is refused rather than answered without them
    await assert.rejects(aggs({ histogram: { field: 'network.bytes', interval: 0.01 } }), /too many buckets/);
  });

  test('hard_bounds keeps the buckets ES does', async () => {
    const hour = 3600000;
    const keys = async (h) => (await aggs(h)).buckets.map(b => b.key);
    // a numeric histogram keeps min <= key <= max
    assert.deepEqual(await keys({ histogram: { field: 'network.bytes', interval: 500, min_doc_count: 1, hard_bounds: { min: 250, max: 2600 } } }), [500, 2500]);
    assert.deepEqual(await keys({ histogram: { field: 'network.bytes', interval: 500, hard_bounds: { min: 500, max: 1000 } } }), [500, 1000]);
    // a date one rounds the bounds down to their buckets and keeps min <= key < max
    for (const max of [T + 3 * hour, T + 3.5 * hour]) {
      assert.deepEqual(await keys({ date_histogram: { field: 'firstPacket', fixed_interval: '1h', min_doc_count: 1, hard_bounds: { min: T + 1.5 * hour, max } } }), [T + hour, T + 2 * hour]);
    }
    await assert.rejects(aggs({ histogram: { field: 'network.bytes', interval: 500, hard_bounds: { min: 500, max: 1000 }, extended_bounds: { min: 0, max: 1000 } } }), /inside hard bounds/);
  });

  test('an empty bucket has ES\'s empty sub aggs and percentile keys print like ES', async () => {
    const a = await aggs({
      histogram: { field: 'network.bytes', interval: 500 },
      aggs: {
        t: { terms: { field: 'node' } },
        f: { filter: { term: { node: 'test' } }, aggs: { c: { value_count: { field: 'n' } } } },
        p: { percentiles: { field: 'n', percents: [50, 99.9, 99.99] } }
      }
    });
    const empty = a.buckets.find(b => b.key === 1000);
    assert.deepEqual(empty.t, { doc_count_error_upper_bound: 0, sum_other_doc_count: 0, buckets: [] });
    assert.deepEqual(empty.f, { doc_count: 0, c: { value: 0 } });
    assert.deepEqual(empty.p, { values: { '50.0': null, 99.9: null, 99.99: null } });
    assert.deepEqual(Object.keys(a.buckets[0].p.values), ['50.0', '99.9', '99.99']);
  });

  test('a _source of only *Tokens fields leaves nothing behind', async () => {
    const hit = (await all.searchSessions(IDX, { query: { term: { n: 1 } }, size: 1, _source: ['http.hostTokens', 'n'] })).hits.hits[0];
    assert.deepEqual(hit._source, { n: 1 });
  });

  test('a deeply nested session answers at once', async () => {
    const s = make('deep');
    const x = {};
    let at = x;
    for (let i = 0; i < 60; i++) { at.a = {}; at = at.a; }
    at.v = 1;
    at.vTokens = ['1'];
    await s.writeSessions([doc(1, { x })], { refresh: true });
    const t = Date.now();
    const hit = (await s.searchSessions(IDX, { query: { match_all: {} }, size: 1 })).hits.hits[0];
    assert.ok(Date.now() - t < 2000, `${Date.now() - t} ms`);
    let got = hit._source.x;
    for (let i = 0; i < 60; i++) { got = got.a; }
    assert.deepEqual(got, { v: 1 });
  });

  test('names a search can\'t ask for are refused, and a thrown batch isn\'t counted as dropped', async () => {
    const s = make('names');
    const start = s.droppedSessions();
    for (const index of ['u_sessions3-*', 'u_sessions3-261221,u_sessions3-261222', 'u_sessions3-26 1221', 'u_sessions3-é']) {
      await s.writeSessions([doc(1), { ...doc(2), index }], { refresh: true });
    }
    assert.deepEqual(await s.listIndices('u_sessions3-*'), [DAY]);
    assert.equal(s.droppedSessions() - start, 4);
    // a refused name and a doc the library refuses, nothing good: thrown, so neither counts
    const deep = {};
    let at = deep;
    for (let i = 0; i < 2000; i++) { at.x = {}; at = at.x; }
    await assert.rejects(s.writeSessions([{ ...doc(3), index: '../x' }, { ...doc(4), deep }]));
    assert.equal(s.droppedSessions() - start, 4);
  });

  test('a sort given as an object or a string keeps hit.sort', async () => {
    for (const sort of [{ n: { order: 'desc' } }, 'n', [{ n: 'desc' }]]) {
      const hits = (await all.searchSessions(IDX, { query: { match_all: {} }, size: 1, sort })).hits.hits;
      assert.ok(Array.isArray(hits[0].sort), JSON.stringify(sort));
    }
  });

  test('a sorted page has the same sessions whichever segments it reads', async () => {
    const s = make('sorted');
    const dayMs = 86400000;
    let seed = 7;
    const rnd = (n) => { seed = (seed * 48271) % 2147483647; return seed % n; };
    const docs = [];
    // two segments a day, sessions that began days before they ended, and fields that some sessions or whole days don't have
    for (let part = 0; part < 16; part++) {
      const d = part >> 1;
      const batch = Array.from({ length: 40 }, (_, i) => {
        const last = T + d * dayMs + rnd(dayMs);
        return {
          index: `u_sessions3-2612${21 + d}`,
          _id: `p${String(part).padStart(2, '0')}-${i}`,
          firstPacket: last - (rnd(10) ? rnd(60000) : rnd(4 * dayMs)),
          lastPacket: last,
          node: `n${rnd(3)}`,
          few: rnd(4) + (d >> 1),
          ...(d !== 3 && rnd(5) ? { mixed: d % 2 ? rnd(900) / 8 + d * 20 : rnd(100) + d * 20 } : {}),
          ...(rnd(3) ? { list: Array.from({ length: 1 + rnd(3) }, () => rnd(500) - d * 60) } : {})
        };
      });
      docs.push(...batch);
      await s.writeSessions(batch, { refresh: true });
    }
    // the newest start of the newest day, deleted
    const gone = docs.filter(x => x.index === 'u_sessions3-261228').sort((a, b) => b.firstPacket - a.firstPacket)[0]._id;
    await s.deleteDocument('u_sessions3-261228', gone);

    const queries = [
      [{ match_all: {} }, () => true],
      [{ range: { lastPacket: { gte: T + 1.5 * dayMs, lte: T + 5.2 * dayMs } } }, x => x.lastPacket >= T + 1.5 * dayMs && x.lastPacket <= T + 5.2 * dayMs],
      [{ bool: { filter: [{ range: { firstPacket: { gte: T } } }, { term: { node: 'n1' } }] } }, x => x.firstPacket >= T && x.node === 'n1'],
      [{ range: { few: { gte: 6 } } }, x => x.few >= 6]
    ];
    for (const field of ['firstPacket', 'lastPacket', 'few', 'mixed', 'list', 'node', 'nothere']) {
      for (const order of ['asc', 'desc']) {
        const pick = order === 'asc' ? Math.min : Math.max;
        const value = (x) => Array.isArray(x[field]) ? pick(...x[field]) : x[field];
        const cmp = (a, b) => {
          const [x, y] = [value(a), value(b)];
          if (x === y) { return a._id < b._id ? -1 : 1; }
          if (x === undefined || y === undefined) { return x === undefined ? 1 : -1; }
          return (x < y ? -1 : 1) * (order === 'asc' ? 1 : -1);
        };
        for (const [q, match] of queries) {
          const want = docs.filter(x => x._id !== gone && match(x)).sort(cmp);
          for (const [from, size] of [[0, 1], [0, 10], [35, 50], [0, 1000]]) {
            const what = JSON.stringify({ field, order, q, from, size });
            const page = await s.searchSessions(IDX, { query: q, from, size, sort: [{ [field]: order }, { _id: 'asc' }] });
            assert.equal(page.hits.total, want.length, what);
            assert.deepEqual(page.hits.hits.map(h => h._id), want.slice(from, from + size).map(x => x._id), what);
            // equal values can be in any order without the _id
            const alone = await s.searchSessions(IDX, { query: q, from, size, sort: [{ [field]: order }] });
            assert.deepEqual(alone.hits.hits.map(h => h.sort[0] ?? undefined), want.slice(from, from + size).map(value), what);
          }
        }
      }
    }
  });

  test('a page sorted by time reads only the days that can be on it', async () => {
    const w = make('sortreads');
    const dayMs = 86400000;
    for (let d = 0; d < 6; d++) {
      await w.writeSessions(Array.from({ length: 20 }, (_, i) => {
        const t = T + d * dayMs + i * 60000;
        return { index: `u_sessions3-2612${21 + d}`, _id: `d${d}-${i}`, firstPacket: t - 1000, lastPacket: t, node: 'test' };
      }), { refresh: true });
    }
    await w.close();

    const days = (from, to) => Array.from({ length: to - from + 1 }, (_, i) => `u_sessions3-2612${21 + from + i}`);
    for (const [sort, size, query, read] of [
      [{ firstPacket: 'desc' }, 10, { match_all: {} }, days(5, 5)],
      [{ lastPacket: 'desc' }, 10, { match_all: {} }, days(5, 5)],
      [{ firstPacket: 'desc' }, 30, { match_all: {} }, days(4, 5)],
      [{ firstPacket: 'asc' }, 10, { match_all: {} }, days(0, 0)],
      [{ lastPacket: 'asc' }, 30, { match_all: {} }, days(0, 1)],
      [{ firstPacket: 'desc' }, 10, { range: { lastPacket: { lt: T + 3 * dayMs } } }, days(2, 2)],
      [{ firstPacket: 'desc' }, 1000, { match_all: {} }, days(0, 5)]
    ]) {
      // opened again, with no column read yet
      const s = make('sortreads');
      const { hits } = await s.searchSessions(IDX, { query, size, sort, _source: ['node'] });
      assert.ok(hits.hits.length === Math.min(size, hits.total));
      const held = (await s.adminTables()).filter(t => t.memory > 0).map(t => t.id).sort();
      assert.deepEqual(held, read, JSON.stringify({ sort, size, query }));
      await s.close();
    }
  });

  test('searches answered together say what each does by itself', async () => {
    const dayMs = 86400000;
    let seed = 11;
    const rnd = (n) => { seed = (seed * 48271) % 2147483647; return seed % n; };
    const docs = [];
    for (let part = 0; part < 9; part++) {
      const d = Math.floor(part / 2);
      docs.push(Array.from({ length: 60 }, (_, i) => {
        const last = T + d * dayMs + rnd(dayMs);
        return {
          index: `u_sessions3-2612${21 + d}`,
          _id: `p${part}-${i}`,
          firstPacket: last - rnd(3 * 3600000),
          lastPacket: last,
          node: `n${rnd(3)}`,
          'source.ip': rnd(4) ? `10.0.0.${rnd(6)}` : `fd00::${1 + rnd(3)}`,
          'destination.ip': `10.0.1.${rnd(3)}`,
          'destination.port': [53, 80, 443][rnd(3)],
          'network.bytes': rnd(5000),
          'source.packets': rnd(40),
          // a metric some sessions, and one segment, don't have
          ...(part !== 4 && rnd(5) ? { initRTT: rnd(300) } : {}),
          ...(rnd(3) ? { tags: Array.from({ length: 1 + rnd(3) }, () => `t${rnd(5)}`) } : {})
        };
      }));
    }
    // the same sessions in two stores, as a store's caches would answer one way with what the other left. One is searched
    // together and the other one at a time
    const stores = [make('together'), make('apart')];
    for (const s of stores) {
      for (const batch of docs) { await s.writeSessions(batch, { refresh: true }); }
      // changed by the viewer after it was written
      for (const id of ['p0-1', 'p5-2']) { await s.addTagsToSession(docs[Number(id[1])][Number(id[3])].index, id, ['t0', 'late']); }
      await s.deleteDocument(docs[2][3].index, docs[2][3]._id);
    }
    const [together, apart] = stores;
    const finished = async () => (await together.adminStats()).searches.finished;
    const live = docs.flat().filter(d => d._id !== docs[2][3]._id);

    const sums = { 'network.bytes': { sum: { field: 'network.bytes' } }, 'source.packets': { sum: { field: 'source.packets' } } };
    const allAggs = {
      graph: { dbHisto: { histogram: { field: 'lastPacket', interval: 3600000, min_doc_count: 1 }, aggregations: sums } },
      packets: { dbHisto: { histogram: { field: 'packetRange', interval: 3600000, min_doc_count: 1 }, aggregations: sums } },
      map: { mapG1: { terms: { field: 'node', size: 10 } }, ips: { cardinality: { field: 'destination.ip' } }, rtt: { avg: { field: 'initRTT' } } },
      filled: { dbHisto: { histogram: { field: 'lastPacket', interval: 6 * 3600000 } } },
      percentile: { dbHisto: { histogram: { field: 'lastPacket', interval: 3600000, min_doc_count: 1 }, aggregations: { ...sums, p: { percentiles: { field: 'network.bytes', percents: [95] } } } }, p: { percentiles: { field: 'initRTT', percents: [50, 95] } } },
      // not one the segment cache does for several, so these are searched one at a time
      apart: { dbHisto: { histogram: { field: 'lastPacket', interval: 3600000, min_doc_count: 1 } }, p: { terms: { field: 'node' }, aggregations: { p: { percentiles: { field: 'network.bytes', percents: [95] } } } } }
    };
    const values = {
      'source.ip': ['10.0.0.1', '10.0.0.2', 'fd00::1', '10.0.0.5', '192.0.2.1'],
      node: ['n0', 'n1', 'n2', 'nothere'],
      tags: ['t0', 't1', 'late'],
      'destination.port': [53, 443]
    };
    const ranges = [
      [{ match_all: {} }, () => true],
      [{ range: { lastPacket: { gte: T + dayMs * 0.3, lte: T + dayMs * 3.4 } } }, d => d.lastPacket >= T + dayMs * 0.3 && d.lastPacket <= T + dayMs * 3.4]
    ];
    for (const [kind, aggregations] of Object.entries(allAggs)) {
      for (const [range, inRange] of ranges) {
        for (const [field, list] of Object.entries(values)) {
          const queries = list.map(v => ({ size: 0, query: { bool: { filter: [range, { term: { [field]: v } }] } }, aggregations }));
          const what = `${kind} ${field} ${JSON.stringify(range)}`;
          const searched = await finished();
          const { responses } = (await together.msearchSessions(IDX, queries.map(q => JSON.stringify(q)))).body;
          assert.equal(await finished() - searched, kind === 'apart' ? list.length : 1, what);
          for (let i = 0; i < list.length; i++) {
            const want = await apart.searchSessions(IDX, queries[i]);
            assert.deepEqual(responses[i], want, `${what} ${list[i]}`);
            if (field === 'tags') { continue; }
            assert.equal(want.hits.total, live.filter(d => inRange(d) && d[field] === list[i]).length, `${what} ${list[i]}`);
          }
          // again, from what was kept
          assert.deepEqual((await together.msearchSessions(IDX, queries)).body.responses, responses, what);
        }
      }
    }

    // two filters a value, as ip.dst:port has, and more values than are answered at once
    const pairs = [0, 1, 2].flatMap(ip => [53, 80, 443].map(port => ({ size: 0, query: { bool: { filter: [{ term: { 'destination.ip': `10.0.1.${ip}` } }, { term: { 'destination.port': port } }] } }, aggregations: allAggs.graph })));
    const many = [...pairs, ...Array.from({ length: 230 }, (_, i) => ({ size: 0, query: { bool: { filter: [{ range: { 'network.bytes': { gte: i * 20 } } }] } }, aggregations: allAggs.graph }))];
    const got = (await together.msearchSessions(IDX, many)).body.responses;
    assert.equal(got.length, many.length);
    for (let i = 0; i < many.length; i += i < pairs.length ? 1 : 23) { assert.deepEqual(got[i], await apart.searchSessions(IDX, many[i]), JSON.stringify(many[i].query)); }

    // different aggregations, or ones that want sessions, aren't put together
    const mixed = [{ size: 0, aggregations: allAggs.graph }, { size: 0, aggregations: allAggs.map }];
    const hits = [{ size: 2, sort: [{ lastPacket: 'desc' }], query: { term: { node: 'n0' } }, aggregations: allAggs.map }, { size: 2, sort: [{ lastPacket: 'desc' }], query: { term: { node: 'n1' } }, aggregations: allAggs.map }];
    for (const queries of [mixed, hits]) {
      const { responses } = (await together.msearchSessions(IDX, queries)).body;
      for (let i = 0; i < 2; i++) { assert.deepEqual(responses[i], await apart.searchSessions(IDX, queries[i])); }
    }
    await assert.rejects(together.msearchSessions(IDX, [1, 2].map(() => ({ size: 0, query: { regexp: { node: 'x'.repeat(2000) } }, aggregations: allAggs.graph }))), /regexp/);
  });

  test('a segment file in another format fails the search instead of leaving its sessions out', async () => {
    const w = make('oldseg');
    await w.writeSessions([doc(1), doc(2)], { refresh: true });
    await w.close();
    const segs = fs.readdirSync(`${tmp}/oldseg`, { recursive: true }).filter(f => f.endsWith('.seg')).map(f => `${tmp}/oldseg/${f}`);
    assert.ok(segs.length > 0);
    const mark = (marker) => {
      for (const f of segs) {
        const fd = fs.openSync(f, 'r+');
        const size = fs.fstatSync(fd).size;
        fs.writeSync(fd, Buffer.from(marker), 0, 8, 0);
        fs.writeSync(fd, Buffer.from(marker), 0, 8, size - 8);
        fs.closeSync(fd);
      }
    };
    mark('CDBSEG01');
    const r = make('oldseg');
    await assert.rejects(count({ match_all: {} }, r), /aren't arkstore format 01 segments/);
    // put right, the next search reads them
    mark('ARKSEG01');
    assert.equal(await count({ match_all: {} }, r), 2);
  });

  test('a damaged segment is a failed shard, the search still answers', async () => {
    const w = make('cutseg');
    await w.writeSessions([doc(1), { ...doc(2), index: 'u_sessions3-261222' }], { refresh: true });
    await w.close();
    const segs = fs.readdirSync(`${tmp}/cutseg`, { recursive: true }).filter(f => f.endsWith('.seg') && f.includes('261222'));
    assert.equal(segs.length, 1);
    const file = `${tmp}/cutseg/${segs[0]}`;
    fs.truncateSync(file, fs.statSync(file).size - 10);
    const r = make('cutseg');
    const out = await r.searchSessions(IDX, { query: { match_all: {} }, size: 0 });
    assert.equal(out.hits.total, 1);
    assert.equal(out._shards?.failed, 1);
  });

  test('a field no longer typed ip is written as text again', async () => {
    const map = { 'weird.addr': { type: 'ip', dbField: 'weird.addr' } };
    const s = new S({ sessionsDbUrl: `arkstore://${tmp}/retype`, prefix: 'u_', fieldsMap: () => map, EsQuery: cjsRequire('../common/esQuery.js') });
    opened.push(s);
    await s.writeSessions([{ ...doc(1), weird: { addr: ['10.1.0.1'] } }], { refresh: true });
    delete map['weird.addr'];
    await s.writeSessions([{ ...doc(2), index: 'u_sessions3-261222', weird: { addr: ['10.1.0.2'] } }], { refresh: true });
    // only the column written as addresses matches a cidr
    const hits = (await s.searchSessions(IDX, { query: { term: { 'weird.addr': '10.1.0.0/16' } }, size: 5 })).hits.hits;
    assert.deepEqual(hits.map(h => h._id), ['id1']);
  });

  test('an empty query clause is a 400', async () => {
    await assert.rejects(all.searchSessions(IDX, { query: { bool: { must: [{}] } } }), err => err.statusCode === 400);
  });

  test('a changed byte in a segment footer is a failed shard', async () => {
    const w = make('footsum');
    await w.writeSessions([doc(1), { ...doc(2), index: 'u_sessions3-261222' }], { refresh: true });
    await w.close();
    const segs = fs.readdirSync(`${tmp}/footsum`, { recursive: true }).filter(f => f.endsWith('.seg') && f.includes('261222'));
    const file = `${tmp}/footsum/${segs[0]}`;
    const b = fs.readFileSync(file);
    const flen = Number(b.readBigUInt64LE(b.length - 16));
    const at = b.indexOf('"rows":1', b.length - 16 - flen) + 7;
    b[at] = '2'.charCodeAt(0);
    fs.writeFileSync(file, b);
    const out = await make('footsum').searchSessions(IDX, { query: { match_all: {} }, size: 0 });
    assert.equal(out.hits.total, 1);
    assert.equal(out._shards?.failed, 1);
  });

  test('a value of an ip field that isn\'t an ip is left out, the column stays ips', async () => {
    const s = make('badip');
    await s.writeSessions([doc(1, { 'source.ip': '' }), doc(2, { 'source.ip': '2001:DB8::1' }), doc(3)], { refresh: true });
    assert.equal(await count({ term: { 'source.ip': '10.9.0.0/16' } }, s), 1);
    assert.equal(await count({ term: { 'source.ip': '2001:db8::1' } }, s), 1);
  });

  test('a non-string _id and a lastPacket that isn\'t a time are refused', async () => {
    const s = make('baddocs');
    await s.writeSessions([doc(1, { _id: 5 }), doc(2, { lastPacket: 'abc' }), doc(3, { lastPacket: true }), doc(4)], { refresh: true }).catch(() => {});
    const hits = (await s.searchSessions(IDX, { query: { match_all: {} }, size: 5 })).hits.hits;
    assert.deepEqual(hits.map(h => h._id), ['id4']);
  });

  test('two numbers summing past a double still make a readable segment', async () => {
    const s = make('bigsum');
    await s.writeSessions([doc(1, { score: 1.7e308 }), doc(2, { score: 1.7e308 })], { refresh: true });
    const out = await s.searchSessions(IDX, { query: { match_all: {} }, size: 0, aggs: { m: { max: { field: 'score' } } } });
    assert.equal(out.hits.total, 2);
    assert.equal(out._shards?.failed ?? 0, 0);
    assert.equal(out.aggregations.m.value, 1.7e308);
  });

  test('a plain object keeps its fields in _source beside an array of objects', async () => {
    const s = make('mixobj');
    await s.writeSessions([doc(1, { x: [{ y: 1, z: 'q' }] }), doc(2, { x: { y: 2, z: 'r' } })], { refresh: true });
    const hits = (await s.searchSessions(IDX, { query: { match_all: {} }, size: 5, sort: [{ lastPacket: 'asc' }] })).hits.hits;
    assert.deepEqual(hits.map(h => h._source.x), [[{ y: 1, z: 'q' }], { y: 2, z: 'r' }]);
  });

  test('buckets with no value for the order metric sort like ES', async () => {
    const s = make('emptyorder');
    await s.writeSessions([doc(1, { p: 'arp' }), doc(2, { p: 'icmp', m: 0 }), doc(3, { p: 'mdns', m: 5353 })], { refresh: true });
    const keys = async (op, dir) => (await s.searchSessions(IDX, { query: { match_all: {} }, size: 0, aggs: { t: { terms: { field: 'p', order: { m: dir } }, aggs: { m: { [op]: { field: 'm' } } } } } })).aggregations.t.buckets.map(b => b.key);
    assert.deepEqual(await keys('avg', 'asc'), ['icmp', 'mdns', 'arp']);
    assert.deepEqual(await keys('avg', 'desc'), ['mdns', 'icmp', 'arp']);
    assert.deepEqual(await keys('min', 'asc'), ['icmp', 'mdns', 'arp']);
    assert.deepEqual(await keys('max', 'asc'), ['arp', 'icmp', 'mdns']);
  });

  test('a histogram orders by a percentile', async () => {
    const order = async (dir) => (await aggs({ histogram: { field: 'network.bytes', interval: 500, min_doc_count: 1, order: { 'p[50.0]': dir } }, aggs: { p: { percentiles: { field: 'n', percents: [50] } } } })).buckets.map(b => b.key);
    assert.deepEqual(await order('asc'), [0, 500, 2500]);
    assert.deepEqual(await order('desc'), [2500, 500, 0]);
  });

  test('a scroll pages on into the sessions without a lastPacket', async () => {
    const s = make('nolast');
    const docs = [];
    for (let i = 0; i < 2010; i++) { docs.push(i % 201 === 0 ? { index: DAY, _id: `x${i}`, node: 'test' } : doc(i)); }
    await s.writeSessions(docs, { refresh: true });
    const ids = new Set();
    for await (const page of s.searchScrollIterator(IDX, { query: { match_all: {} }, size: 5000 })) {
      for (const h of page.hits.hits) { ids.add(h._id); }
    }
    assert.equal(ids.size, 2010);
    assert.ok(ids.has('x0') && ids.has('x2010') === false && ids.has('x201'));
  });

  test('a merge keeps one copy of an id written twice, so a delete holds', async () => {
    const s = make('dupids');
    await s.writeSessions([doc(1), doc(2)], { refresh: true });
    await s.writeSessions([doc(1), doc(2)], { refresh: true });
    await s.deleteDocument(DAY, 'id2');
    await s.close();
    const { arkstore, openDir, closeDir } = cjsRequire('../arkstore/arkstore.js');
    const h = openDir(`arkstore://${tmp}/dupids`);
    await arkstore().merge(h.db, null, 1000000);
    closeDir(h);
    const r = make('dupids');
    const hits = (await r.searchSessions(IDX, { query: { match_all: {} }, size: 10 })).hits.hits;
    assert.deepEqual(hits.map(x => x._id), ['id1']);
  });

  test('a merge keeps the latest write of an id, even from a segment of earlier sessions', async () => {
    const s = make('latest');
    await s.writeSessions([doc(1, { v: 'old' }), doc(9)], { refresh: true });
    await s.writeSessions([doc(1, { v: 'new', tags: ['fromES'] }), doc(5)], { refresh: true });
    await s.close();
    const { arkstore, openDir, closeDir } = cjsRequire('../arkstore/arkstore.js');
    const h = openDir(`arkstore://${tmp}/latest`);
    await arkstore().merge(h.db, null, 1000000);
    closeDir(h);
    const hits = (await make('latest').searchSessions(IDX, { query: { term: { _id: 'id1' } }, size: 10 })).hits.hits;
    assert.deepEqual(hits.map(x => [x._source.v, x._source.tags]), [['new', ['fromES']]]);
  });

  const tool = new URL('../arkstore/arkstoretool', import.meta.url).pathname;
  test('a merge holds one column of its sessions in memory, not all of them', { skip: !fs.existsSync(tool) && 'arkstoretool not built' }, async () => {
    const s = make('mergemem');
    const COLS = 400, ROWS = 6000;
    // 2 segments of 6000 sessions with 400 numbers each, 115 MB as a merge holds them and under 1 MB a column
    const wide = n => ({ index: DAY, _id: `id${n}`, firstPacket: T + n, lastPacket: T + n, node: 'test', w: Object.fromEntries(Array.from({ length: COLS }, (_, c) => [`c${c}`, (n * (c + 1)) % 50])) });
    for (let from = 0; from < 2 * ROWS; from += ROWS) {
      await s.writeSessions(Array.from({ length: ROWS }, (_, i) => wide(from + i)), { refresh: true });
    }
    await s.close();
    // run by a shell that forks it: on Linux a program's maxrss starts at that of the process that execs it, node's here
    const out = execFileSync('/bin/sh', ['-c', '"$0" "$1" merge 1000000; exit $?', tool, `${tmp}/mergemem`], { encoding: 'utf8' });
    const mb = +/maxrss (\d+) MB/.exec(out)[1];
    assert.ok(mb < 70, `the merge took ${mb} MB`);
    const r = make('mergemem');
    for (const n of [0, ROWS - 1, ROWS, 2 * ROWS - 1]) {
      const hits = (await r.searchSessions(IDX, { query: { term: { _id: `id${n}` } }, size: 2 })).hits.hits;
      assert.deepEqual(hits.map(h => h._source.w), [wide(n).w]);
    }
    assert.equal(await count({ match_all: {} }, r), 2 * ROWS);
  });

  test('a merge leaves out a segment with a damaged column and merges the rest', async () => {
    const s = make('mergebad');
    const pad = n => Array.from({ length: 200 }, (_, i) => `${n}-${(i * 7919 * (n + 1)).toString(36)}`);
    for (let n = 1; n <= 3; n++) { await s.writeSessions([doc(n, { zpad: pad(n) })], { refresh: true }); }
    await s.close();
    const dir = `${tmp}/mergebad/${DAY}`;
    const segs = () => fs.readdirSync(dir).filter(f => f.endsWith('.seg')).sort();
    const file = `${dir}/${segs()[1]}`;
    // zpad is the last column written and most of the file, so its data is just before the footer
    const buf = fs.readFileSync(file);
    const footer = buf.length - 16 - Number(buf.readBigUInt64LE(buf.length - 16));
    buf.fill(0x58, footer - 60, footer - 40);
    fs.writeFileSync(file, buf);
    const { arkstore, openDir, closeDir } = cjsRequire('../arkstore/arkstore.js');
    const h = openDir(`arkstore://${tmp}/mergebad`);
    await assert.rejects(arkstore().merge(h.db, null, 1000000), /column zpad is damaged/);
    const rows = JSON.parse(await arkstore().indices(h.db)).indices[0];
    closeDir(h);
    assert.equal(rows.segments, 2);
    assert.deepEqual(fs.readdirSync(dir).filter(f => f.endsWith('.tmp')), []);
    const hits = (await make('mergebad').searchSessions(IDX, { query: { terms: { _id: ['id1', 'id3'] } }, size: 5, sort: [{ firstPacket: { order: 'asc' } }] })).hits.hits;
    assert.deepEqual(hits.map(x => x._source.zpad), [pad(1), pad(3)]);
  });

  test('a merge as sessions come in leaves a big segment until the others have a quarter of its sessions', async () => {
    const { arkstore, openDir, closeDir } = cjsRequire('../arkstore/arkstore.js');
    const h = openDir(`arkstore://${tmp}/tiered`);
    const db = h.db;
    let n = 0;
    const add = async (howMany) => {
      await arkstore().ingest(db, Array.from({ length: howMany }, () => JSON.stringify({ index: DAY, _id: `t${n}`, firstPacket: T + n, lastPacket: T + n, node: 'test', n: n++ })).join('\n') + '\n');
      await arkstore().flush(db);
    };
    const dir = `${tmp}/tiered/${DAY}`;
    // read by another process: node has its own SQLite, and closing a file in one SQLite drops the locks another one in the same process has on it
    const readRows = `const c = new (require('node:sqlite').DatabaseSync)(process.argv[1]);
      console.log(JSON.stringify(c.prepare('SELECT rows FROM segs ORDER BY maxLast').all().map(x => x.rows)));`;
    const rows = () => JSON.parse(execFileSync(process.execPath, ['--no-warnings', '-e', readRows, `${dir}/catalog.sqlite`], { encoding: 'utf8' }));
    const merge = async (tiered) => { await arkstore().merge(db, null, 1000000, tiered); return rows(); };

    await add(1000);
    await add(100);
    await add(20);
    assert.deepEqual(await merge(true), [1000, 100, 20]);
    await add(30);
    assert.deepEqual(await merge(true), [1000, 150]);
    await add(99);
    assert.deepEqual(await merge(true), [1000, 249]);
    // one more makes a quarter
    await add(1);
    assert.deepEqual(await merge(true), [1250]);

    // one written later, without the flag it's merged whatever its size
    await add(2);
    assert.deepEqual(await merge(true), [1250, 2]);
    assert.deepEqual(await merge(false), [1252]);

    // an index nothing was written to for an hour is merged whole
    await add(3);
    assert.deepEqual(await merge(true), [1252, 3]);
    closeDir(h);
    const c = new DatabaseSync(`${dir}/catalog.sqlite`);
    for (const seg of c.prepare('SELECT name FROM segs').all()) {
      const old = `s${(parseInt(seg.name.slice(1, 14), 16) - 61 * 60000).toString(16).padStart(13, '0')}${seg.name.slice(14)}`;
      fs.renameSync(`${dir}/${seg.name}`, `${dir}/${old}`);
      c.prepare('UPDATE segs SET name = ? WHERE name = ?').run(old, seg.name);
    }
    c.close();
    const h2 = openDir(`arkstore://${tmp}/tiered`);
    await arkstore().merge(h2.db, null, 1000000, true);
    closeDir(h2);
    assert.deepEqual(rows(), [1255]);
    const out = await make('tiered').searchSessions(IDX, { query: { match_all: {} }, size: 0, aggs: { s: { sum: { field: 'n' } }, u: { cardinality: { field: '_id' } } } });
    assert.equal(out.hits.total, 1255);
    assert.equal(out.aggregations.s.value, 1255 * 1254 / 2);
  });

  test('an id twice in one write keeps only the last, nothing of the first left', async () => {
    const s = make('dupone');
    await s.writeSessions([doc(1), doc(2, { v: 'old', n: 99, tags: ['gone'] }), doc(2, { v: 'new' }), doc(3)], { refresh: true });
    const out = await s.searchSessions(IDX, { query: { match_all: {} }, size: 10, aggs: { t: { terms: { field: 'tags' } }, m: { max: { field: 'n' } } } });
    assert.equal(out.hits.total, 3);
    assert.deepEqual(out.hits.hits.filter(x => x._id === 'id2').map(x => x._source.v), ['new']);
    assert.deepEqual(out.aggregations.t.buckets, []);
    assert.equal(out.aggregations.m.value, 3);
    await s.deleteDocument(DAY, 'id2');
    assert.equal(await count({ match_all: {} }, s), 2);
  });

  test('a cleanly closed store on read-only files still searches', { skip: process.getuid?.() === 0 && 'root writes anywhere' }, async () => {
    const s = make('rofiles');
    await s.writeSessions([doc(1), doc(2)], { refresh: true });
    await s.close();
    const dir = `${tmp}/rofiles`;
    const files = fs.readdirSync(dir, { recursive: true }).map(f => `${dir}/${f}`);
    // a clean close leaves the -wal empty, some SQLite builds leave it and the -shm behind
    for (const f of files.filter(x => x.endsWith('-wal'))) { assert.equal(fs.statSync(f).size, 0); }
    for (const f of files) { fs.chmodSync(f, fs.statSync(f).isDirectory() ? 0o555 : 0o444); }
    try {
      const { arkstore, openDir, closeDir } = cjsRequire('../arkstore/arkstore.js');
      const h = openDir(`arkstore://${dir}`, true);
      const out = JSON.parse(await arkstore().search(h.db, JSON.stringify({ indices: [DAY], query: { all: true }, size: 0 }), new Int32Array(1)));
      closeDir(h);
      assert.equal(out.hits.total, 2);
    } finally {
      for (const f of files) { fs.chmodSync(f, fs.statSync(f).isDirectory() ? 0o755 : 0o644); }
    }
  });

  test('a search with deleted: true counts deleted sessions as there, for migrate\'s fill', async () => {
    const s = make('withdel');
    await s.writeSessions([doc(1), doc(2), doc(3)], { refresh: true });
    await s.deleteDocument(DAY, 'id2');
    await s.close();
    const { arkstore, openDir, closeDir } = cjsRequire('../arkstore/arkstore.js');
    const h = openDir(`arkstore://${tmp}/withdel`);
    const ids = async (deleted) => JSON.parse(await arkstore().search(h.db, JSON.stringify({ indices: [DAY], query: { field: 'id', op: 'in', value: ['id1', 'id2', 'id9'] }, size: 10, _source: false, deleted }), new Int32Array(1))).hits.hits.map(x => x._id).sort();
    assert.deepEqual(await ids(false), ['id1']);
    assert.deepEqual(await ids(true), ['id1', 'id2']);
    closeDir(h);
  });

  test('time values OpenSearch\'s date mapping takes are stored as ms', async () => {
    const s = make('times');
    await s.writeSessions([
      doc(1, { lastPacket: String(T + 1) }),
      doc(2, { lastPacket: T + 2.7 }),
      doc(3, { lastPacket: '2026-12-21T00:00:03Z' }),
      doc(4, { lastPacket: '2026-12-21T01:00:04+01:00' }),
      doc(5, { lastPacket: '2026-12-21' }),
      doc(6, { lastPacket: '2026-02-29' })
    ], { refresh: true }).catch(() => {});
    const hits = (await s.searchSessions(IDX, { query: { match_all: {} }, size: 10, sort: [{ _id: 'asc' }], _source: ['lastPacket'] })).hits.hits;
    assert.deepEqual(hits.map(x => x._source.lastPacket), [T + 1, T + 2, T + 3000, T + 4000, T]);
  });

  test('a ranges\'s from and to, and a date with no zone, read like ES', async () => {
    assert.equal(await count({ range: { lastPacket: { from: T + 3600000, to: T + 2 * 3600000 } } }), 2);
    assert.equal(await count({ range: { lastPacket: { from: T + 3600000, to: T + 2 * 3600000, include_upper: false } } }), 1);
    assert.equal(await count({ range: { lastPacket: { gte: '2026-12-21T01:00:00', lte: '2026-12-21T02:00:00' } } }), 2);
  });

  test('a doc past the field and value limits, or with a NUL in its id or node, isn\'t stored', async () => {
    const s = make('limits');
    const many = Object.fromEntries(Array.from({ length: 10001 }, (_, i) => [`f${i}`, i]));
    const bad = [doc(1, many), doc(2, { big: Array.from({ length: 70000 }, (_, i) => i) }), doc(3, { _id: 'id3\u0000x' }), doc(4, { node: 'a\u0000b' })];
    for (const d of bad) { await assert.rejects(s.writeSessions([d], { refresh: true })); }
    await s.writeSessions([doc(5, Object.fromEntries(Array.from({ length: 9000 }, (_, i) => [`f${i}`, i])))], { refresh: true });
    assert.equal(await count({ match_all: {} }, s), 1);
    // db.pl's names for its own copies of a day
    await assert.rejects(s.writeSessions([{ ...doc(6), index: `${DAY}-shrink` }]), err => err.statusCode === 400);
  });

  test('a search past the pattern, word and list limits is refused, not run', async () => {
    await assert.rejects(count({ regexp: { 'http.host': 'a'.repeat(1001) } }), /longer than 1000/);
    await assert.rejects(count({ wildcard: { 'http.host': 'a'.repeat(1001) + '*' } }), /longer than 1000/);
    // a run of * is one
    assert.equal(await count({ wildcard: { 'http.host': 'a' + '*'.repeat(5000) + 'com' } }), 1);
    await assert.rejects(count({ match: { 'http.hostTokens': Array.from({ length: 1025 }, (_, i) => `w${i}`).join(' ') } }), /more than 1024 words/);
    assert.equal(await count({ match: { 'http.hostTokens': Array.from({ length: 1000 }, (_, i) => `w${i}`).join(' ') + ' example' } }), 1);
    await assert.rejects(count({ terms: { 'source.ip': Array.from({ length: 65537 }, () => '10.0.0.0/8') } }), /more than 65536 values/);
    assert.equal(await count({ terms: { 'source.ip': Array.from({ length: 5000 }, () => '10.9.0.0/24').concat(['10.9.0.1/32']) } }), 5);
    // a backtracking regexp is still answered, by the DFA
    assert.equal(await count({ regexp: { 'http.host': '(.*)(.*)(.*)(.*)[0-9]' } }), 0);
    assert.equal(await count({ regexp: { 'http.host': '(.*)(.*)(.*)(.*)m' } }), 1);
    await assert.rejects(all.searchSessions(IDX, { query: { match_all: {} }, size: 1, _source: Array.from({ length: 1025 }, (_, i) => `f${i}`) }), /more than 1,024 patterns/);
  });

  test('tags: a request or field past the limits is refused, many adds and removes replay as one', async () => {
    const s = make('tags');
    await s.writeSessions([doc(1, { tags: ['orig'] })], { refresh: true });
    const tags = (n, p = 't') => Array.from({ length: n }, (_, i) => `${p}${i}`);
    await assert.rejects(s.addTagsToSession(DAY, 'id1', tags(1001)), /more than 1,000 values/);
    for (let i = 0; i < 9; i++) { await s.addTagsToSession(DAY, 'id1', tags(1000, `p${i}-`)); }
    await assert.rejects(s.addTagsToSession(DAY, 'id1', tags(1000, 'last-')), /more than 10,000 values/);
    await s.removeTagsFromSession(DAY, 'id1', [...tags(998, 'p0-'), 'orig', 'never']);
    await s.addTagsToSession(DAY, 'id1', ['p1-0', 'new']);
    await s.refresh?.();
    const hit = (await s.searchSessions(IDX, { query: { match_all: {} }, size: 1, _source: ['tags'] })).hits.hits[0];
    assert.equal(hit._source.tags.length, 8003);
    assert.equal(hit._source.tags.at(-1), 'new');
    assert.ok(!hit._source.tags.includes('orig') && !hit._source.tags.includes('p0-5'));
  });

  // The Stats page's tabs. Searches are held in the library until release() so there is one to look at
  const heldStore = (dir, users = []) => {
    const { arkstore, openDir, closeDir } = cjsRequire('../arkstore/arkstore.js');
    const { defineSessions } = cjsRequire('../arkstore/arkstore.sessions.js');
    const EsQuery = cjsRequire('../common/esQuery.js');
    let release;
    const gate = new Promise(resolve => { release = resolve; });
    let started = 0;
    const search = async (...args) => {
      if (started++ === 0) { args.find(arg => arg instanceof Int32Array)[1] = 1; } // the first gets a thread
      await gate;
      return arkstore().search(...args);
    };
    const lib = new Proxy({}, { get: (_, fn) => fn === 'search' ? search : arkstore()[fn] });
    const Held = defineSessions({ arkstore: () => lib, openDir, closeDir, QueryLog: cjsRequire('../common/queryLog.js'), ArkimeConfig: { get: (k, d) => k === 'arkstoreRefreshInterval' ? 0 : d } });
    const s = new Held({ sessionsDbUrl: `arkstore://${tmp}/${dir}`, prefix: 'u_', fieldsMap: () => fieldsMap, EsQuery, requestUser: () => users.shift() });
    opened.push(s);
    return { s, release };
  };

  test('adminQueries lists the searches, which can be killed or cancelled', async () => {
    const { s, release } = heldStore('db', ['amy']);
    const search = (n, options) => s.searchSessions(IDX, { query: { term: { 'network.bytes': n } }, size: 0 }, options).then(r => r.hits.total, err => err.statusCode);
    const results = [];
    let queries = [];
    for (const args of [[100, { cancelId: 'amy::1' }], [600, { cancelId: 'bob::2' }], [2600], [600, { cancelId: 'cat::3' }]]) {
      results.push(search(...args));
      while (queries.length < results.length) {
        await new Promise(setImmediate);
        queries = await s.adminQueries();
      }
    }
    assert.deepEqual(queries.map(q => [q.user, q.state, q.indices, q.cancelled]), [['amy', 'running', 1, false], ['bob', 'queued', 1, false], ['', 'queued', 1, false], ['cat', 'queued', 1, false]]);
    assert.match(queries[1].query, /network\.bytes.*600/);
    assert.ok(queries[0].elapsed >= 0 && queries[0].elapsed < 60);
    for (const q of queries) { assert.deepEqual(Object.keys(q).sort(), [...s.adminFields].sort()); }

    let { searches } = await s.adminStats();
    assert.deepEqual([searches.running, searches.queued, searches.finished, searches.avgMs], [1, 3, 0, null]);

    assert.equal(await s.adminKillQuery('nosuch'), false);
    assert.equal(await s.adminKillQuery(queries[1].id), true);
    assert.equal(await s.cancelByOpaqueId('cat::4'), false);
    assert.equal(await s.cancelByOpaqueId('cat::3'), true);
    assert.deepEqual((await s.adminQueries()).map(q => q.cancelled), [false, true, false, true]);
    release();
    assert.deepEqual(await Promise.all(results), [2, 499, 1, 499]);
    assert.deepEqual(await s.adminQueries(), []);
    ({ searches } = await s.adminStats());
    assert.deepEqual([searches.running, searches.queued, searches.finished, searches.failed, searches.cancelled], [0, 0, 2, 0, 2]);
    assert.ok(searches.maxMs >= searches.avgMs && searches.avgMs > 0);

    const log = s.adminQueryLog('recent');
    assert.deepEqual(log.map(q => [q.user, q.state]).sort(), [['', 'finished'], ['amy', 'finished'], ['bob', 'cancelled'], ['cat', 'cancelled']]);
    const amy = log.find(q => q.user === 'amy');
    assert.match(amy.query, /network\.bytes.*100/);
    assert.ok(amy.responseBytes > 0 && amy.time <= Date.now() && amy.elapsed > 0);
    for (const q of log) {
      assert.equal(q.error !== '', q.state !== 'finished');
      for (const field of Object.keys(q)) { assert.ok(s.adminLogFields.includes(field), field); }
    }
  });

  test('adminTables lists every index, an unreadable one with its error, and drops one', async () => {
    const w = make('admin');
    await w.writeSessions([doc(1), doc(2), { ...doc(3), index: 'u_sessions3-261222' }, { ...doc(4), index: 'u_sessions3-261223' }], { refresh: true });
    await w.deleteDocument(DAY, 'id1');
    await w.close();
    fs.writeFileSync(`${tmp}/admin/u_sessions3-261223/catalog.sqlite`, 'not a catalog');

    const s = make('admin');
    const tables = Object.fromEntries((await s.adminTables()).map(t => [t.id, t]));
    assert.deepEqual(Object.keys(tables).sort(), [DAY, 'u_sessions3-261222', 'u_sessions3-261223']);
    const day = tables[DAY];
    assert.deepEqual([day.index, day.sessions, day.deleted, day.segments, day.error], [DAY, 1, 1, 1, undefined]);
    assert.ok(day.bytes > 0 && day.bytesPerSession === day.bytes / 2);
    assert.equal(day.last, T + 2 * 3600000);
    assert.ok(tables['u_sessions3-261223'].error);
    for (const field of Object.keys(day)) { assert.ok(field === 'id' || field === 'table' || s.adminTableFields.includes(field), field); }

    let { storage } = await s.adminStats();
    assert.deepEqual([storage.indices, storage.badIndices, storage.sessions, storage.segments], [3, 1, 2, 2]);
    assert.equal(storage.last, T + 3 * 3600000);
    assert.ok(storage.diskTotal > storage.diskFree && storage.diskFree > 0);

    assert.equal(await s.adminTableAction(DAY, 'optimize'), false);
    assert.equal(await s.adminTableAction('../db', 'drop'), false);
    assert.equal(await s.adminTableAction('u_sessions3-261299', 'drop'), false);
    assert.equal(await s.adminTableAction(DAY, 'drop'), true);
    assert.equal(fs.existsSync(`${tmp}/admin/${DAY}`), false);
    // one that can't be read can still be dropped
    assert.equal(await s.adminTableAction('u_sessions3-261223', 'drop'), true);
    ({ storage } = await s.adminStats());
    assert.deepEqual([storage.indices, storage.badIndices, storage.sessions], [1, 0, 1]);
  });

  test('adminStats of a store with nothing in it', async () => {
    const { storage, searches } = await make('nothing').adminStats();
    assert.deepEqual([storage.indices, storage.bytes, storage.sessions, storage.first, storage.last], [0, 0, 0, null, null]);
    assert.deepEqual([searches.finished, searches.avgMs, searches.maxMs], [0, null, null]);
  });

  test('adminStats counts what each cache answers', async () => {
    const s = make('caches');
    await s.writeSessions([doc(1), doc(2)], { refresh: true });
    const answers = async () => (await s.adminStats()).caches.find(c => c.name === 'answers');
    const ask = () => s.searchSessions(IDX, { query: { term: { node: 'test' } }, size: 0, aggs: { a: { terms: { field: 'n' } } } });
    const start = await answers();
    await ask();
    const missed = await answers();
    assert.deepEqual([missed.hits - start.hits, missed.misses - start.misses], [0, 1]);
    await ask();
    const hit = await answers();
    assert.deepEqual([hit.hits - start.hits, hit.misses - start.misses], [1, 1]);
    assert.ok(hit.bytes > 0 && hit.bytes <= hit.max);

    const { caches: all5, memory } = await s.adminStats();
    assert.deepEqual(all5.map(c => c.name), ['columns', 'segments', 'answers', 'dictionaries', 'filters']);
    assert.equal(memory.cachesMax, all5.reduce((total, c) => total + c.max, 0));
    assert.ok(memory.rss > 0 && memory.limit > 0);
  });

  test('arkstoreCacheMB is split between the caches', () => {
    const { defineSessions } = cjsRequire('../arkstore/arkstore.sessions.js');
    const split = (value, readOnly) => {
      const mb = {};
      const lib = new Proxy({}, { get: (_, set) => (n) => { if (set.endsWith('Cache')) { mb[set] = n / 1024 / 1024; } } });
      const Sessions = defineSessions({ arkstore: () => lib, openDir: () => ({}), ArkimeConfig: { get: (k, d) => k === 'arkstoreCacheMB' ? value ?? d : d } });
      assert.ok(new Sessions({ readOnly, EsQuery: {} }));
      return mb;
    };
    const byDefault = { setColumnCache: 1024, setSegmentCache: 384, setSearchCache: 256, setOrdinalCache: 256, setFilterCache: 128 };
    assert.deepEqual(split(), byDefault);
    assert.deepEqual(split('lots'), byDefault);
    assert.deepEqual(split('4096'), Object.fromEntries(Object.entries(byDefault).map(([k, v]) => [k, v * 2])));
    // a column cache of 0 would be one without a limit
    for (const small of ['0', '-1', '10']) { assert.equal(split(small).setColumnCache, 32); }
    // Cont3xt and WISE start smaller, the setting is the same
    assert.equal(split(undefined, true).setColumnCache, 128);
    assert.deepEqual(split('4096', true), split('4096'));
  });

  test('openSessions searches a store without making or writing one, and finds one made later', async () => {
    const ArkimeDb = cjsRequire('../common/arkimeDb.js');
    cjsRequire('../common/arkimeConfig.js').replace({ x: {} });
    const dir = `${tmp}/reader`;
    const reader = ArkimeDb.openSessions(`arkstore://${dir}`, { section: 'x', prefix: 'u_' });
    const query = { query: { term: { 'source.ip': '10.9.0.1' } }, _source: true };
    await assert.rejects(reader.searchSessions(IDX, query), /doesn't exist/);
    assert.equal(fs.existsSync(dir), false);

    // what capture does, in another process
    execFileSync(process.execPath, ['../arkstore/testSessions.mjs', `arkstore://${dir}`, 'wipe', 'u_'], { cwd: import.meta.dirname });
    assert.ok(fs.existsSync(dir));
    execFileSync(process.execPath, ['../arkstore/testSessions.mjs', `arkstore://${dir}`, 'post', DAY, 'id1', JSON.stringify(doc(1))], { cwd: import.meta.dirname });
    const hits = (await reader.searchSessions(IDX, query)).hits;
    assert.equal(hits.total, 1);
    assert.equal(hits.hits[0]._id, 'id1');
    await assert.rejects(reader.addTagsToSession(DAY, 'id1', ['no']));
    await reader.close();

    assert.equal(ArkimeDb.openSessions('http://localhost:9200', { section: 'x', prefix: 'u_' }), undefined);
    assert.throws(() => ArkimeDb.openSessions('sqlite:///tmp/x', { section: 'x', prefix: 'u_' }), /sessionsDbUrl can't be 'sqlite'/);
  });

  test('hourly indices from before are still searched once rotateIndex is daily', async () => {
    const s = make('hourly');
    const t = Date.UTC(2026, 11, 1, 5, 30);
    const sess = (index, _id, lastPacket) => ({ index, _id, firstPacket: lastPacket, lastPacket, node: 'n1' });
    await s.writeSessions([
      sess('u_sessions3-261201h05', 'h', t), sess('u_sessions3-261202', 'd', t + 86400000), sess('u_sessions3-261120h05', 'old', t - 11 * 86400000)
    ], { refresh: true });
    const names = await s.getIndices(t / 1000 - 600, t / 1000 + 2 * 86400, 'last', 'daily');
    assert.equal(names, 'u_sessions3-261201h05,u_sessions3-261202');
    assert.equal((await s.searchSessions(names, { query: { match_all: {} }, size: 0 })).hits.total, 2);
  });

  // monthly and weekly indices hold old and new segments together
  for (const rotate of ['daily', 'weekly', 'monthly']) {
    test(`the segment cache: answers from kept parts are the same as working every segment out, ${rotate} indices`, async () => {
      const { arkstore } = cjsRequire('../arkstore/arkstore.js');
      const lib = arkstore();
      const s = make(`segments-${rotate}`);
      const dayMs = 86400000;
      const today = Math.floor(Date.now() / dayMs) * dayMs;
      const start = today - 5 * dayMs;
      const index = (t) => {
        const [y, m, d] = new Date(t).toISOString().slice(2, 10).split('-');
        if (rotate === 'monthly') { return `u_sessions3-${y}m${m}`; }
        const yday = Math.floor((t - Date.UTC(2000 + +y, 0, 1)) / dayMs);
        if (rotate === 'weekly') { return `u_sessions3-${y}w${String(Math.floor(yday / 7)).padStart(2, '0')}`; }
        return `u_sessions3-${y}${m}${d}`;
      };
      const sess = (d, n) => {
        const t = start + d * dayMs + n * 600000;
        return {
          index: index(t),
          _id: `d${d}-${n}`,
          firstPacket: t,
          lastPacket: t + n * 100000,
          node: `n${n % 2}`,
          'source.ip': `10.${d % 2}.0.${n % 7}`,
          'destination.ip': n % 5 ? `10.0.0.${n % 11}` : `2001:db8::${n % 3}`,
          'destination.port': n % 3 ? 443 : 53,
          ...(n % 4 ? { 'network.bytes': n * 1000 + d } : {}),
          'network.packets': n + 1,
          ...(n % 6 ? {} : { tags: ['a', `t${d}`] }),
          ...(n % 3 ? { vlan: n % 2 ? [n, n + d, 500] : [n] } : {})
        };
      };
      const add = (d, from, to) => s.writeSessions(Array.from({ length: to - from }, (_, i) => sess(d, from + i)), { refresh: true });
      for (let d = 0; d <= 5; d++) { await add(d, 0, 40); }

      const sums = { b: { sum: { field: 'network.bytes' } }, lo: { min: { field: 'network.bytes' } }, hi: { max: { field: 'network.bytes' } }, av: { avg: { field: 'network.bytes' } }, vc: { value_count: { field: 'network.bytes' } } };
      const shapes = {
        node: { terms: { field: 'node' }, aggs: sums },
        tags: { terms: { field: 'tags', size: 3 }, aggs: { p: { sum: { field: 'network.packets' } } } },
        byBytes: { terms: { field: 'source.ip', size: 4, order: { b: 'desc' } }, aggs: sums },
        byAvg: { terms: { field: 'source.ip', size: 4, order: { av: 'asc' } }, aggs: sums },
        byKey: { terms: { field: 'destination.port', order: { _key: 'asc' } } },
        hours: { histogram: { field: 'lastPacket', interval: 3600000 }, aggs: { b: sums.b, lo: sums.lo } },
        bytes: sums.b,
        first: { min: { field: 'firstPacket' } },
        last: { max: { field: 'lastPacket' } },
        manyLo: { min: { field: 'vlan' } },
        manyHi: { max: { field: 'vlan' } },
        manySum: { sum: { field: 'vlan' } },
        manyCount: { value_count: { field: 'vlan' } },
        many: { histogram: { field: 'vlan', interval: 10 }, aggs: { b: sums.b } },
        manyBy: { terms: { field: 'node' }, aggs: { lo: { min: { field: 'vlan' } }, hi: { max: { field: 'vlan' } }, av: { avg: { field: 'vlan' } } } },
        days: { histogram: { field: 'lastPacket', interval: 86400000 }, aggs: { b: sums.b } },
        ips: { cardinality: { field: 'destination.ip' } },
        nested: { terms: { field: 'node' }, aggs: { t: { terms: { field: 'tags' } } } },
        pairs: { terms: { field: 'source.ip', size: 5 }, aggs: { port: { terms: { field: 'destination.ip', size: 3 }, aggs: { ...sums, first: { min: { field: 'firstPacket' } }, last: { max: { field: 'lastPacket' } } } } } },
        pairsBy: { terms: { field: 'source.ip', size: 5, order: { b: 'desc' } }, aggs: { b: sums.b, port: { terms: { field: 'destination.ip', size: 3, order: { b: 'desc' } }, aggs: { b: sums.b } } } },
        pairsLow: { terms: { field: 'source.ip', size: 5, order: { av: 'asc' } }, aggs: { port: { terms: { field: 'destination.port', order: { _key: 'desc' } } }, av: sums.av } },
        pairsOf: { terms: { field: 'source.ip', size: 2, include: ['10.1.0.3', '10.0.0.2'] }, aggs: { port: { terms: { field: 'destination.ip', size: 3 } } } },
        three: { terms: { field: 'source.ip', size: 4 }, aggs: { a: { terms: { field: 'destination.port', size: 2 }, aggs: { a: { terms: { field: 'destination.ip', size: 3 }, aggs: { b: sums.b } } } } } },
        // sessions with several values at any level, and values of a number or that most don't have
        threeMany: { terms: { field: 'vlan', size: 30 }, aggs: { a: { terms: { field: 'node' }, aggs: { a: { terms: { field: 'vlan', size: 4 }, aggs: { b: sums.b } } } } } },
        manyIn: { terms: { field: 'vlan', size: 6 }, aggs: { a: { terms: { field: 'source.ip', size: 3 } } } },
        manyUnder: { terms: { field: 'source.ip', size: 6 }, aggs: { a: { terms: { field: 'vlan', size: 3 }, aggs: { lo: sums.lo } } } },
        noneUnder: { terms: { field: 'node' }, aggs: { a: { terms: { field: 'http.uri' } } } },
        noneOver: { terms: { field: 'http.uri' }, aggs: { a: { terms: { field: 'node' } } } },
        nestedTwo: { terms: { field: 'node' }, aggs: { a: { terms: { field: 'destination.port' } }, c: { terms: { field: 'source.ip', size: 3 } } } },
        // percentiles, alone, under values and in a histogram, of a field some sessions don't have
        p95: { percentiles: { field: 'network.bytes', percents: [95] } },
        pMany: { percentiles: { field: 'network.packets', percents: [0, 25, 50, 99.9, 100] } },
        pNone: { percentiles: { field: 'http.none', percents: [50] } },
        pUnder: { terms: { field: 'destination.ip', size: 12 }, aggs: { ...sums, p: { percentiles: { field: 'network.bytes', percents: [5, 95] } }, q: { percentiles: { field: 'network.packets', percents: [50] } } } },
        pUnderBy: { terms: { field: 'source.ip', size: 5, order: { b: 'desc' } }, aggs: { ...sums, p: { percentiles: { field: 'network.bytes', percents: [95] } } } },
        pUnderMany: { terms: { field: 'vlan', size: 9 }, aggs: { p: { percentiles: { field: 'network.bytes', percents: [50] } } } },
        pUnderTwo: { terms: { field: 'source.ip', size: 4 }, aggs: { p: { percentiles: { field: 'network.bytes', percents: [95] } }, a: { terms: { field: 'node' }, aggs: { b: sums.b, p: { percentiles: { field: 'network.packets', percents: [95] } } } } } },
        pHours: { histogram: { field: 'lastPacket', interval: 3600000 }, aggs: { ...sums, p: { percentiles: { field: 'network.bytes', percents: [95] } }, q: { percentiles: { field: 'network.packets', percents: [25, 75] } } } },
        pDays: { histogram: { field: 'firstPacket', interval: 86400000 }, aggs: { p: { percentiles: { field: 'network.bytes', percents: [95] } } } },
        pRange: { histogram: { field: 'packetRange', interval: 1800000 }, aggs: { p: { percentiles: { field: 'network.bytes', percents: [50] } } } },
        // not ones it keeps
        pSessionsMany: { percentiles: { field: 'vlan', percents: [50, 95] } },
        pHistMany: { histogram: { field: 'vlan', interval: 10 }, aggs: { p: { percentiles: { field: 'network.bytes', percents: [50] } } } },
        pOrder: { terms: { field: 'node', order: { 'p[95.0]': 'desc' } }, aggs: { p: { percentiles: { field: 'network.bytes', percents: [95] } } } },
        nestedCard: { terms: { field: 'node' }, aggs: { a: { terms: { field: 'destination.port' }, aggs: { c: { cardinality: { field: 'source.ip' } } } } } }
      };
      const queries = [
        () => ({ match_all: {} }),
        // the start and end move from one search to the next, as the last week's do
        (i) => ({ range: { lastPacket: { gte: start + dayMs + 7200000 + i, lte: today + 2 * dayMs + i } } }),
        () => ({ bool: { filter: [{ range: { firstPacket: { gte: start } } }, { term: { node: 'n1' } }] } }),
        () => ({ range: { lastPacket: { gte: today + 9 * dayMs } } }),
        () => ({ term: { tags: 'late' } })
      ];
      let shift = 0;
      const same = async (what) => {
        for (const q of queries) {
          const body = { query: q(shift++), size: 0, aggs: shapes };
          const kept = await s.searchSessions(IDX, body);
          const each = {};
          for (const [key, a] of Object.entries(shapes)) {
            each[key] = (await s.searchSessions(IDX, { ...body, aggs: { [key]: a } })).aggregations[key];
          }
          const total = (await s.searchSessions(IDX, { query: body.query, size: 0 })).hits.total;
          lib.setSegmentCache(0);
          const fresh = await s.searchSessions(IDX, body);
          lib.setSegmentCache(256 * 1024 * 1024);
          assert.deepEqual(kept.aggregations, fresh.aggregations, what);
          assert.deepEqual(each, fresh.aggregations, what);
          assert.equal(kept.hits.total, fresh.hits.total, what);
          assert.equal(total, fresh.hits.total, what);
          // kept again for the next change
          await s.searchSessions(IDX, body);
        }
      };
      lib.setSearchCache(0);
      try {
        await same('first');
        await add(5, 40, 60);
        await same('new sessions today');
        await add(1, 40, 45);
        await same('new sessions on an old day');
        await s.addTagsToSession(index(start), 'd0-1', ['late']);
        await s.removeTagsFromSession(index(today), 'd5-0', ['a']);
        await same('tags changed');
        const tags = (await s.searchSessions(IDX, { query: { match_all: {} }, size: 0, aggs: { a: { terms: { field: 'tags', size: 50 } } } })).aggregations.a.buckets;
        assert.equal(tags.find(b => b.key === 'late').doc_count, 1);
        await assert.rejects(s.searchSessions(IDX, { query: { match_all: {} }, size: 0, aggs: { a: { histogram: { field: 'lastPacket', interval: 1 } }, b: { histogram: { field: 'packetRange', interval: 1 } } } }), /too many buckets/);
      } finally {
        lib.setSearchCache(256 * 1024 * 1024);
      }
    });
  }

  // Old segments' totals of a field with very many values keep only its top ones
  test('the segment cache: the top of a field with very many values is the same as working every segment out', async () => {
    const { arkstore } = cjsRequire('../arkstore/arkstore.js');
    const lib = arkstore();
    const s = make('segments-many');
    const dayMs = 86400000;
    const start = Math.floor(Date.now() / dayMs) * dayMs - 5 * dayMs;
    const PER_DAY = 30000;
    for (let d = 0; d < 4; d++) {
      const index = `u_sessions3-${new Date(start + d * dayMs).toISOString().slice(2, 10).replaceAll('-', '')}`;
      await s.writeSessions(Array.from({ length: PER_DAY }, (_, n) => {
        const t = start + d * dayMs + n * 2000;
        return {
          index,
          _id: `m${d}-${n}`,
          firstPacket: t,
          lastPacket: t,
          node: 'test',
          // a third of the sessions are of a few hosts, the rest each of its own
          host: n % 3 ? `h${d}-${n}` : `top${(n / 3) % 40 % (1 + n % 41)}`,
          serial: `s${d}-${n}`,
          'network.bytes': n % 7 ? n % 1000 : 50000 + n
        };
      }), { refresh: true });
    }
    const b = { sum: { field: 'network.bytes' } };
    const shapes = {
      count: { terms: { field: 'host', size: 20 } },
      sum: { terms: { field: 'host', size: 20, order: { b: 'desc' } }, aggs: { b } },
      both: { terms: { field: 'host', size: 20 }, aggs: { b } },
      // the last of these ties with thousands that aren't kept
      ties: { terms: { field: 'host', size: 100 } },
      unique: { terms: { field: 'serial', size: 10 } },
      fewest: { terms: { field: 'host', size: 10, order: { _count: 'asc' } } },
      distinct: { cardinality: { field: 'serial' } }
    };
    const queries = [
      { match_all: {} },
      { range: { lastPacket: { gte: start + 7200000, lte: start + 3 * dayMs + 7200000 } } }
    ];
    const same = async (what) => {
      for (const query of queries) {
        for (const [key, a] of Object.entries(shapes)) {
          const body = { query, size: 0, aggs: { a } };
          lib.setSegmentCache(0);
          const fresh = await s.searchSessions(IDX, body);
          lib.setSegmentCache(256 * 1024 * 1024);
          for (const pass of ['first', 'again']) {
            const kept = await s.searchSessions(IDX, body);
            assert.deepEqual(kept.aggregations, fresh.aggregations, `${what}: ${key} ${pass} ${JSON.stringify(query)}`);
            assert.equal(kept.hits.total, fresh.hits.total);
          }
        }
      }
    };
    lib.setSearchCache(0);
    try {
      await same('old days');
      // new sessions of values that were among the least of the old ones
      const now = Date.now();
      await s.writeSessions(Array.from({ length: 9000 }, (_, n) => ({
        index: `u_sessions3-${new Date(now).toISOString().slice(2, 10).replaceAll('-', '')}`,
        _id: `today-${n}`,
        firstPacket: now - 1000,
        lastPacket: now - 1000,
        node: 'test',
        host: `h${n % 4}-${n % 3 + 1}`,
        serial: `s1-${n % 5}`,
        'network.bytes': 5000000
      })), { refresh: true });
      await same('and today');
    } finally {
      lib.setSearchCache(256 * 1024 * 1024);
    }
  });

  // columns leave the cache while other searches are running
  test('searches at once with little column cache say what each does by itself', async () => {
    const { arkstore } = cjsRequire('../arkstore/arkstore.js');
    const lib = arkstore();
    const s = make('segments-evict');
    const day = Date.UTC(2026, 11, 1);
    for (let d = 0; d < 4; d++) {
      await s.writeSessions(Array.from({ length: 8000 }, (_, n) => {
        const t = day + d * 86400000 + n * 1000;
        const more = Object.fromEntries(Array.from({ length: 6 }, (__, f) => [`f${f}`, `v${(n * (f + 7)) % (900 + f)}-${d}`]));
        return { index: `u_sessions3-26120${d + 1}`, _id: `e${d}-${n}`, firstPacket: t, lastPacket: t, node: 'test', nums: [n % 50, n % 9], 'network.bytes': n, ...more };
      }), { refresh: true });
    }
    const searches = Array.from({ length: 6 }, (_, f) => ({
      query: { bool: { filter: [{ range: { 'network.bytes': { gte: f * 100 } } }] } },
      size: 0,
      aggs: { a: { terms: { field: `f${f}`, size: 15 }, aggs: { n: { max: { field: 'nums' } }, b: { sum: { field: 'network.bytes' } } } } }
    }));
    const alone = [];
    for (const body of searches) { alone.push((await s.searchSessions(IDX, body)).aggregations); }
    lib.setSearchCache(0);
    lib.setSegmentCache(0);
    lib.setColumnCache(256 * 1024);
    try {
      for (let i = 0; i < 5; i++) {
        const got = await Promise.all([...searches, ...searches].map(body => s.searchSessions(IDX, structuredClone(body))));
        got.forEach((r, k) => assert.deepEqual(r.aggregations, alone[k % searches.length], `round ${i} search ${k}`));
      }
    } finally {
      lib.setColumnCache(256 * 1024 * 1024);
      lib.setSegmentCache(256 * 1024 * 1024);
      lib.setSearchCache(256 * 1024 * 1024);
    }
  });
});
