/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Conformance tests for ArkimeDb collections. Run with `npm run test:unit`.

SQLite always runs. Set these to also run the other backends:
  ARKIME_TEST_ES_URL=http://localhost:9200
  ARKIME_TEST_PG_URL=postgres://user:pass@localhost:5432/arkime
A dbPlugins backend runs with its module and a url for it:
  ARKIME_TEST_DB_PLUGIN=capture/plugins/mysqldb/mysqldb.js ARKIME_TEST_DB_URL=mysql://user:pass@localhost/arkime
*/
import { test, describe, before, after, beforeEach, afterEach } from 'node:test';
import assert from 'node:assert/strict';
import { execFile } from 'node:child_process';
import { EventEmitter } from 'node:events';
import { createRequire } from 'node:module';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { promisify } from 'node:util';

const cjsRequire = createRequire(import.meta.url);
const ArkimeUtil = cjsRequire('../common/arkimeUtil.js');
const ArkimeDb = cjsRequire('../common/arkimeDb.js');
const ArkimeConfig = cjsRequire('../common/arkimeConfig.js');
const ESConnection = cjsRequire('../common/arkimeDb.es.js');

// New $regex patterns get so many ms of compile time a second, measured by the clock. On a busy
// machine a compile takes long enough to use that up and the next pattern here would be refused.
ArkimeDb.REGEX_COMPILE_MS = Infinity;

const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'arkimedb-unit-'));
const run = Date.now().toString(36);

// Waits for something that has to happen, gives up so a broken one can't hang the run
async function until (check) {
  const from = performance.now();
  while (!await check()) {
    assert.ok(performance.now() - from < 30000, `never happened: ${check}`);
    await new Promise(resolve => setImmediate(resolve));
  }
}

const backends = [
  { name: 'sqlite', url: `sqlite://${tmp}/unit.db` },
  // A cluster db connection, with the tables capture writes
  { name: 'sqlite cluster', url: `sqlite://${tmp}/unit.db`, prefix: `arkimedb_unit_${run}_`, cluster: true }
];
if (process.env.ARKIME_TEST_ES_URL) { backends.push({ name: 'es', url: process.env.ARKIME_TEST_ES_URL, prefix: `arkimedb_unit_${run}_` }); }
if (process.env.ARKIME_TEST_PG_URL) { backends.push({ name: 'pg', url: process.env.ARKIME_TEST_PG_URL, prefix: `arkimedb_unit_${run}_` }); }
if (process.env.ARKIME_TEST_DB_URL) {
  if (process.env.ARKIME_TEST_DB_PLUGIN) { ArkimeDb.loadDbPlugin(path.resolve(process.env.ARKIME_TEST_DB_PLUGIN)); }
  backends.push({ name: process.env.ARKIME_TEST_DB_URL.split(':')[0], url: process.env.ARKIME_TEST_DB_URL, prefix: `arkimedb_unit_${run}_` });
}

const docs = {
  a: { name: 'alpha', creator: 'bob', roles: ['r1', 'r2'], n: 5, tags: ['Foo', 'bar'], issuedAt: 100, flag: true, ip: '10.1.2.3', hosts: [{ name: 'h1', port: 1 }, { name: 'h2' }] },
  b: { name: 'Beta', creator: 'sue', roles: ['r2'], n: 10, tags: [], issuedAt: 200, ip: '10.2.0.1' },
  c: { name: 'gamma', creator: 'bob', roles: 'r3', n: 1, issuedAt: 300, nested: { x: 'y' }, ip: '2001:db8::1', hosts: { name: 'h3' } },
  d: { name: 'delta', creator: 'ann', editRoles: ['r1'], issuedAt: 50 }
};

const whereCases = [
  [{ creator: 'bob' }, 'ac'],
  [{ roles: 'r2' }, 'ab'],
  [{ roles: { $in: ['r3', 'r1'] } }, 'ac'],
  [{ roles: { $in: [] } }, ''],
  [{ $or: [{ creator: 'ann' }, { roles: 'r3' }] }, 'cd'],
  [{ $or: [] }, ''],
  [{ roles: { $ne: 'r2' } }, 'cd'],
  [{ roles: { $nin: ['r2', 'r3'] } }, 'd'],
  [{ roles: { $exists: true } }, 'abc'],
  [{ editRoles: { $exists: false } }, 'abc'],
  [{ tags: { $exists: true } }, 'a'],
  [{ n: { $gte: 5 } }, 'ab'],
  [{ n: { $gt: 5, $lte: 10 } }, 'b'],
  [{ issuedAt: { $lt: 100 } }, 'd'],
  [{ n: { $ne: 5 } }, 'bcd'],
  [{ n: { $exists: false } }, 'd'],
  [{ creator: { $nin: ['bob'] } }, 'bd'],
  [{ name: { $gt: 'b' } }, 'cd'],
  [{ 'nested.x': { $ne: 'y' } }, 'abd'],
  [{ name: { $contains: 'eta' } }, 'b'],
  [{ name: { $icontains: 'BETA' } }, 'b'],
  [{ tags: { $icontains: 'foo' } }, 'a'],
  [{ tags: { $contains: 'foo' } }, ''],
  [{ name: { $prefix: 'ga' } }, 'c'],
  [{ creator: { $wildcard: 'b*' } }, 'ac'],
  [{ creator: { $wildcard: '?u?' } }, 'b'],
  [{ name: { $wildcard: '*eta' } }, 'b'],
  [{ name: { $wildcard: '*ETA' } }, ''],
  [{ tags: { $wildcard: 'F*' } }, 'a'],
  [{ name: { $wildcard: 'al%' } }, ''],
  [{ name: { $wildcard: '[B]eta' } }, ''],
  [{ name: { $regex: 'g.*a' } }, 'c'],
  [{ creator: { $regex: 'b.b' } }, 'ac'],
  [{ name: { $regex: 'eta' } }, ''],
  [{ tags: { $regex: '[Ff]oo' } }, 'a'],
  [{ id: 'a' }, 'a'],
  [{ id: { $in: ['a', 'd'] } }, 'ad'],
  [{ id: { $ne: 'a' }, creator: 'bob' }, 'c'],
  [{ 'nested.x': 'y' }, 'c'],
  [{ $not: { creator: 'bob' } }, 'bd'],
  [{ flag: true }, 'a'],
  [{ $and: [{ creator: 'bob' }, { n: { $lt: 3 } }] }, 'c'],
  [{ 'hosts.name': 'h2' }, 'a'],
  [{ 'hosts.name': { $prefix: 'h' } }, 'ac'],
  [{ 'hosts.name': { $ne: 'h1' } }, 'bcd'],
  [{ 'hosts.port': { $exists: true } }, 'a'],
  [{ ip: { $cidr: '10.1.0.0/16' } }, 'a'],
  [{ ip: { $cidr: '10.0.0.0/8' } }, 'ab'],
  [{ ip: { $cidr: '10.2.0.1' } }, 'b'],
  [{ ip: { $cidr: '2001:db8::/32' } }, 'c'],
  [{ ip: { $cidr: '192.168.0.0/16' } }, ''],
  [null, 'abcd']
];

// Indexed fields hold one value, the where, sort and aggregate tests must match the plain collection
const indexedFields = {
  name: { type: 'keyword', indexed: 'wildcard' },
  creator: { type: 'keyword', indexed: true },
  n: { type: 'long', indexed: 'sort' },
  issuedAt: { type: 'date', indexed: true },
  flag: { type: 'boolean', indexed: true },
  'nested.x': { type: 'keyword', indexed: true },
  roles: 'keyword',
  editRoles: 'keyword',
  tags: 'keyword'
};

const ids = (result) => result.data.map(h => h.id).sort().join('');
const order = (result) => result.data.map(h => h.id).join('');

for (const backend of backends) {
  describe(`ArkimeDb ${backend.name}`, () => {
    let conn, coll, vcoll, icoll;

    before(async () => {
      conn = ArkimeUtil.dbConnect(backend.url, { prefix: backend.prefix, cluster: backend.cluster });
      const keyword = { dynamic_templates: [{ string_template: { match_mapping_type: 'string', mapping: { type: 'keyword' } } }], properties: { ip: { type: 'ip' } } };
      coll = conn.collection(`items${run}`, { es: { create: { mappings: keyword } } });
      vcoll = conn.collection(`versioned${run}`, { version: true, es: { create: { mappings: keyword } } });
      icoll = conn.collection(`indexed${run}`, { fields: indexedFields, es: { create: { mappings: keyword } } });
      await coll.init();
      await vcoll.init();
      await icoll.init();
      for (const [id, doc] of Object.entries(docs)) {
        await coll.put(id, doc);
        await icoll.put(id, doc);
      }
    });

    after(async () => {
      if (backend.name === 'es') {
        await conn.client.indices.delete({ index: `${backend.prefix}items${run},${backend.prefix}versioned${run},${backend.prefix}indexed${run},${backend.prefix}typedscan${run}`, ignore_unavailable: true });
      } else if (backend.name === 'pg') {
        await conn.pool.query(`DROP TABLE IF EXISTS ${backend.prefix}items${run}, ${backend.prefix}versioned${run}, ${backend.prefix}indexed${run}, ${backend.prefix}typedre${run}, ${backend.prefix}typedscan${run}, ${backend.prefix}arkime_meta`);
        await conn.pool.query(`DROP FUNCTION IF EXISTS ${backend.prefix}arkime_inet(text)`);
      } else {
        await coll.deleteAll();
        await vcoll.deleteAll();
        await icoll.deleteAll();
      }
    });

    test('scan reads every doc a page at a time, and one stopped early frees what it holds', async () => {
      const pages = [];
      for await (const page of coll.scan(3)) { pages.push(page); }
      assert.deepEqual(pages.map(p => p.length), [3, 1]);
      assert.deepEqual(Object.fromEntries(pages.flat().map(h => [h.id, h.doc])), docs);
      for (let i = 0; i < 20; i++) {
        for await (const page of coll.scan(1)) { assert.equal(page.length, 1); break; }
      }
      assert.deepEqual(await coll.get('a'), docs.a);
      const typed = conn.collection(`typedscan${run}`, { typed: true, fields: { nodeName: 'keyword', n: 'long' } });
      for (let i = 0; i < 5; i++) { await typed.put(`t${i}`, { nodeName: `n${i}`, n: i }); }
      await typed.refresh?.();
      const got = [];
      for await (const page of typed.scan(2)) { got.push(...page); }
      assert.deepEqual(got.sort((x, y) => x.id < y.id ? -1 : 1), [0, 1, 2, 3, 4].map(i => ({ id: `t${i}`, doc: { nodeName: `n${i}`, n: i } })));
      await typed.deleteAll();
    });

    test('get, missing get and delete', async () => {
      assert.deepEqual(await coll.get('c'), docs.c);
      assert.equal(await coll.get('nope'), null);
      assert.equal(await coll.delete('nope'), false);
    });

    if (backend.name === 'mongodb') {
      test('an undefined id matches no doc', async () => {
        assert.equal(await coll.get(undefined), null);
        assert.equal(await coll.update(undefined, { n: 1 }), false);
        assert.equal(await coll.delete(undefined), false);
        assert.deepEqual(await coll.get('c'), docs.c);
      });
    }

    for (const [label, c] of [['', () => coll], ['indexed ', () => icoll]]) {
      for (const [where, expected] of whereCases) {
        test(`${label}where ${JSON.stringify(where)}`, async () => {
          assert.equal(ids(await c().find({ where })), expected);
          assert.equal(await c().count(where), expected.length);
        });
        // multies answers the viewer's ES queries from these backends, an ES term can't say it was a $cidr
        if (backend.name !== 'es' && !JSON.stringify(where ?? {}).includes('$cidr')) {
          test(`${label}where from es ${JSON.stringify(where)}`, async () => {
            assert.equal(ids(await c().find({ where: ESConnection.decompile(ESConnection.compile(where)) })), expected);
          });
        }
      }

      test(`${label}sort and page`, async () => {
        assert.equal(order(await c().find({ sort: { issuedAt: 'desc' } })), 'cbad');
        assert.equal(order(await c().find({ sort: { name: 'asc' } })), 'badc');
        assert.equal(order(await c().find({ sort: { n: 'asc' } })), 'cabd');
        assert.equal(order(await c().find({ sort: { n: 'desc' } })), 'bacd');
        assert.equal(order(await c().find({ sort: [['creator', 'asc'], ['issuedAt', 'desc']] })), 'dcab');

        const page = await c().find({ sort: { issuedAt: 'asc' }, from: 1, size: 2 });
        assert.equal(page.total, 4);
        assert.equal(order(page), 'ab');
        assert.deepEqual(page.data[0].doc, docs.a);
        assert.equal(order(await c().find({ sort: { issuedAt: 'asc' }, from: 1 })), 'abc');
      });

      test(`${label}aggregate`, async () => {
        assert.deepEqual(await c().aggregate({ groupBy: 'creator', metrics: { first: { min: 'issuedAt' }, last: { max: 'issuedAt' }, total: { sum: 'n' } } }), [
          { key: 'bob', count: 2, first: 100, last: 300, total: 6 },
          { key: 'ann', count: 1, first: 50, last: 50, total: 0 },
          { key: 'sue', count: 1, first: 200, last: 200, total: 10 }
        ]);
        assert.deepEqual((await c().aggregate({ groupBy: 'roles' })).map(b => `${b.key}:${b.count}`), ['r2:2', 'r1:1', 'r3:1']);
        assert.deepEqual((await c().aggregate({ where: { issuedAt: { $gte: 100 } }, groupBy: 'creator', size: 1 })).map(b => `${b.key}:${b.count}`), ['bob:2']);
        assert.deepEqual((await c().aggregate({ groupBy: 'id', size: 2 })).map(b => `${b.key}:${b.count}`), ['a:1', 'b:1']);
        assert.deepEqual((await c().aggregate({ where: { creator: 'bob' }, groupBy: 'id', metrics: { total: { sum: 'n' } } })), [
          { key: 'a', count: 1, total: 5 },
          { key: 'c', count: 1, total: 1 }
        ]);
        assert.deepEqual((await c().aggregate({ groupBy: 'creator', metrics: { name: { any: 'name' }, none: { any: 'n' } } })).map(b => `${b.key}:${b.name}:${b.none}`),
          ['bob:alpha:null', 'ann:delta:null', 'sue:Beta:null']);
        assert.deepEqual((await c().aggregate({ where: { creator: 'bob' }, groupBy: 'id', metrics: { name: { any: 'name' } } })).map(b => `${b.key}:${b.name}`), ['a:alpha', 'c:gamma']);
        await assert.rejects(c().aggregate({ groupBy: 'creator', metrics: { x: { avg: 'n' } } }), /Unknown db metric/);
      });
    }

    if (backend.name === 'es') {
      test('fields map the index unless es.dbpl', async () => {
        const mapped = conn.collection(`mapped${run}`, { fields: { creator: { type: 'keyword', indexed: true }, n: 'long' } });
        const dbpl = conn.collection(`dbpl${run}`, { fields: { creator: 'keyword' }, es: { dbpl: true } });
        await mapped.init();
        await dbpl.init();
        const { body } = await conn.client.indices.getMapping({ index: mapped.index });
        assert.deepEqual(Object.values(body)[0].mappings.properties, { creator: { type: 'keyword' }, n: { type: 'long' } });
        assert.equal((await conn.client.indices.exists({ index: dbpl.index })).body, false);
        await conn.client.indices.delete({ index: mapped.index });
      });

      test('es.create.version moves a plain index of the same name behind the alias', async () => {
        const plain = `${backend.prefix}moved${run}`;
        await conn.client.index({ index: plain, id: 'a', body: { creator: 'bob', title: 'old' }, refresh: true });
        const moved = conn.collection(`moved${run}`, { fields: { creator: { type: 'keyword', indexed: true } }, es: { create: { version: 'v1', mappings: { dynamic: false } } } });
        await moved.init();
        await moved.init();
        const { body } = await conn.client.indices.getAlias({ name: plain });
        assert.deepEqual(Object.keys(body), [`${plain}_v1`]);
        assert.deepEqual((await moved.get('a')), { creator: 'bob', title: 'old' });
        await conn.client.indices.delete({ index: `${plain}_v1` });
      });

      test('find scrolls when from + size is past 10000', async () => {
        const big = conn.collection(`big${run}`, { fields: { i: 'long' } });
        await big.init();
        const body = [];
        for (let i = 0; i < 10050; i++) { body.push({ index: { _index: big.index, _id: `b${i}` } }, { i }); }
        await conn.client.bulk({ body, refresh: true });
        try {
          const page = await big.find({ sort: { i: 'asc' }, from: 9990, size: 30 });
          assert.equal(page.total, 10050);
          assert.deepEqual(page.data.map(h => h.doc.i), Array.from({ length: 30 }, (_, k) => 9990 + k));
          assert.equal((await big.find({ size: 100000 })).data.length, 10050);
          assert.equal((await big.find({ sort: { i: 'desc' }, size: 10001 })).data.at(-1).doc.i, 49);
        } finally {
          await conn.client.indices.delete({ index: big.index });
        }
      });
    }

    if (backend.name === 'pg') {
      test('typed collections keep each field in its own column', async () => {
        const t = `${backend.prefix}typed${run}`;
        const v1 = { nodeName: { type: 'keyword', indexed: true }, interval: { type: 'short', indexed: true }, currentTime: { type: 'date', indexed: 'sort' }, cpu: 'long', memoryP: 'float', ver: 'text' };
        const old = conn.collection(`typed${run}`, { typed: true, fields: v1 });
        try {
          await old.put('a-5', { nodeName: 'a', interval: 5, currentTime: 100, cpu: 7, memoryP: 1.5, ver: '6.0' });
          await old.put('b-5', { nodeName: 'b', interval: 5, currentTime: 200, cpu: 3 });
          await old.put('a-60', { nodeName: 'a', interval: 60, currentTime: 300, cpu: 9 });
          assert.deepEqual(await old.get('a-5'), { nodeName: 'a', interval: 5, currentTime: 100, cpu: 7, memoryP: 1.5, ver: '6.0' });
          assert.deepEqual(await old.get('b-5'), { nodeName: 'b', interval: 5, currentTime: 200, cpu: 3 }, 'null columns are left out');

          const { rows: cols } = await conn.pool.query(`SELECT column_name, data_type FROM information_schema.columns
            WHERE table_name = $1 ORDER BY column_name`, [t]);
          assert.deepEqual(Object.fromEntries(cols.map(r => [r.column_name, r.data_type])), {
            cpu: 'bigint', currentTime: 'bigint', id: 'text', interval: 'smallint', memoryP: 'real', nodeName: 'text', ver: 'text', version: 'integer'
          });

          assert.deepEqual(ids(await old.find({ where: { interval: 5, currentTime: { $gte: 150 } } })), 'b-5');
          assert.deepEqual(ids(await old.find({ where: { nodeName: { $in: ['a'] }, cpu: { $ne: 7 } } })), 'a-60');
          assert.deepEqual(ids(await old.find({ where: { memoryP: { $exists: false } } })), 'a-60b-5');
          assert.deepEqual(ids(await old.find({ where: { nope: { $exists: false } } })), 'a-5a-60b-5', 'a field with no column is never there');
          assert.equal((await old.find({ where: { nope: 1 } })).total, 0);
          assert.equal((await old.find({ where: { interval: '5' } })).total, 2, 'a numeric string matches a number column');
          assert.equal(order(await old.find({ sort: { currentTime: 'desc' } })), 'a-60b-5a-5');
          assert.deepEqual((await old.find({ where: { nodeName: 'a' }, fields: ['cpu'], sort: { cpu: 'asc' } })).data.map(h => h.doc), [{ cpu: 7 }, { cpu: 9 }]);
          assert.deepEqual(await old.aggregate({ groupBy: 'interval', metrics: { cpu: { sum: 'cpu' }, hi: { max: 'currentTime' } } }),
            [{ key: 5, count: 2, cpu: 10, hi: 200 }, { key: 60, count: 1, cpu: 9, hi: 300 }]);

          assert.equal(await old.update('b-5', { cpu: 4, ver: '6.1' }), true);
          assert.deepEqual(await old.get('b-5'), { nodeName: 'b', interval: 5, currentTime: 200, cpu: 4, ver: '6.1' });
          assert.equal(await old.update('b-5', { ver: ArkimeDb.UNSET, cpu: undefined }), true);
          assert.deepEqual(await old.get('b-5'), { nodeName: 'b', interval: 5, currentTime: 200, cpu: 4 }, 'UNSET removes a typed field, undefined leaves one');
          await old.put('b-5', { nodeName: 'b', interval: 5 });
          assert.deepEqual(await old.get('b-5'), { nodeName: 'b', interval: 5 }, 'a put replaces the whole doc');
          await assert.rejects(old.put('c', { nodeName: 'c', bogus: 1 }), /no column for 'bogus'/);
          await assert.rejects(old.put('a-5', { nodeName: 'a' }, { createOnly: true }), ArkimeDb.ConflictError);

          const read = await old.getVersioned('a-5');
          await old.putIfVersion('a-5', { ...read.doc, cpu: 8 }, read.version);
          await assert.rejects(old.putIfVersion('a-5', read.doc, read.version), ArkimeDb.ConflictError);
          assert.equal((await old.get('a-5')).cpu, 8);

          // A newer version adds a field, the older rows have no value for it and older code still reads it
          const PGConnection = cjsRequire('../common/arkimeDb.pg.js');
          const newer = new PGConnection(backend.url, { prefix: backend.prefix });
          try {
            const upgraded = newer.collection(`typed${run}`, { typed: true, fields: { ...v1, totalK: 'long' } });
            await upgraded.put('d-5', { nodeName: 'd', interval: 5, totalK: 42 });
            assert.deepEqual(await upgraded.get('a-60'), { nodeName: 'a', interval: 60, currentTime: 300, cpu: 9 });
            const again = new PGConnection(backend.url, { prefix: backend.prefix });
            assert.deepEqual(await again.collection(`typed${run}`, { typed: true, fields: v1 }).get('d-5'), { nodeName: 'd', interval: 5, totalK: 42 });
            await again.close();
          } finally {
            await newer.close();
          }

          assert.equal(await old.deleteWhere({ nodeName: 'a' }), 2);
          assert.equal(await old.count(), 2);
          await assert.rejects(old.nextSequence('x'), /isn't supported/);
        } finally {
          await conn.pool.query(`DROP TABLE IF EXISTS ${t}`);
        }
      });

      test('indexed fields are generated columns that queries use the index for', async () => {
        const t = `${backend.prefix}indexed${run}`;
        const { rows: cols } = await conn.pool.query(`SELECT column_name FROM information_schema.columns
          WHERE table_name = $1 AND is_generated = 'ALWAYS' ORDER BY column_name`, [t]);
        assert.deepEqual(cols.map(r => r.column_name), ['f_creator', 'f_flag', 'f_issuedat', 'f_n', 'f_name', 'f_nested__x']);

        const query = conn.pool.query;
        const seen = [];
        conn.pool.query = function (q, p) { seen.push([q, p]); return query.call(this, q, p); };
        try {
          await icoll.find({ where: { creator: 'bob' } });
        } finally {
          conn.pool.query = query;
        }
        const [sql, params] = seen.find(([q]) => q.includes('LIMIT'));
        const client = await conn.pool.connect();
        try {
          await client.query('BEGIN');
          await client.query('SET LOCAL enable_seqscan = off');
          const { rows } = await client.query(`EXPLAIN ${sql}`, params);
          assert.match(rows.map(r => r['QUERY PLAN']).join('\n'), /Index.*f_creator/);
          const { rows: desc } = await client.query(`EXPLAIN SELECT id FROM ${t} ORDER BY f_n DESC NULLS LAST LIMIT 2`);
          assert.match(desc.map(r => r['QUERY PLAN']).join('\n'), /Index.*f_n_desc/);
          // Without pg_trgm (postgresql-contrib) wildcard searches scan, which the backend warns about
          const { rowCount: hasTrgm } = await client.query("SELECT 1 FROM pg_extension WHERE extname = 'pg_trgm'");
          if (hasTrgm) {
            const { rows: trgm } = await client.query(`EXPLAIN SELECT id FROM ${t} WHERE (f_name #>> '{}') LIKE '%eta%'`);
            assert.match(trgm.map(r => r['QUERY PLAN']).join('\n'), /Bitmap Index Scan on .*f_name_trgm/);
          }
        } finally {
          await client.query('ROLLBACK');
          client.release();
        }
      });
    }

    test('rejects bad field names and operators', async () => {
      await assert.rejects(coll.find({ where: { "x') OR 1=1 --": 1 } }), /Invalid db field name/);
      await assert.rejects(coll.find({ where: { name: { $like: '%' } } }), /Unknown db where operator/);
      await assert.rejects(coll.find({ where: { roles: new Set(['r1']) } }), /operator object/);
      await assert.rejects(coll.find({ where: { roles: {} } }), /operator object/);
      await assert.rejects(coll.count({ roles: new Map() }), /operator object/);
      await assert.rejects(coll.find({ sort: { 'bad name': 'asc' } }), /Invalid db field name/);
    });

    if (backend.name !== 'es') {
      test('rejects regexes RE2 can not run', async () => {
        const refused = /invalid escape sequence|invalid perl operator|aren't supported|unexpected \)|missing \)/;
        // an unbalanced ) would close the ^(?: )$ anchoring group and match every value
        for (const pattern of ['(.*)(.*)\\2\\1', 'a(?=b)', 'a(?!b)', '\\mword', 'x)|(.*', '(abc']) {
          const where = { $regex: pattern };
          await assert.rejects(coll.find({ where: { name: where } }), refused, pattern);
          await assert.rejects(coll.find({ where: { id: where } }), refused, pattern);
          await assert.rejects(icoll.find({ where: { creator: where } }), refused, pattern);
          if (backend.name === 'pg') {
            await assert.rejects(conn.collection(`typedre${run}`, { typed: true, fields: { nodeName: 'keyword' } }).find({ where: { nodeName: where } }), refused, pattern);
          }
        }
        // an escaped backslash before a digit is a literal, not a backreference
        assert.equal((await coll.find({ where: { name: { $regex: 'x\\\\1|alpha' } } })).total, 1);
      });

      test('many regex searches at once all answer', async () => {
        const results = await Promise.all(Array.from({ length: 12 }, () => coll.find({ where: { name: { $regex: 'g.*a' } } })));
        for (const { total, data } of results) {
          assert.equal(total, 1);
          assert.equal(data[0].id, 'c');
        }
      });
    }

    if (backend.name === 'sqlite') {
      test('a where with more regexes than the cache holds is refused', async () => {
        const patterns = Array.from({ length: ArkimeDb.MAX_WHERE_REGEXES + 1 }, (v, i) => ({ name: { $regex: `x${i}` } }));
        await assert.rejects(coll.find({ where: { $or: patterns } }), /different \$regex patterns/);
        assert.equal((await coll.find({ where: { $or: patterns.slice(1) } })).total, 0);
      });
    }

    if (backend.name !== 'es') {
      test('dropCollection drops a collection, and does nothing when it is gone', async () => {
        const table = `dropped${run}`;
        const dropped = conn.collection(table);
        await dropped.init();
        await dropped.put('a', { name: 'gone' });
        assert.equal(await dropped.count(), 1);
        await conn.dropCollection(table);
        await conn.dropCollection(table);
        const again = conn.collection(table);
        assert.notEqual(again, dropped);
        await again.init();
        assert.equal(await again.count(), 0);
        await conn.dropCollection(table);
      });
    }

    if (backend.name === 'pg') {
      test('a NUL or lone surrogate is stored as U+FFFD', async () => {
        await coll.put('nul', { name: 'a\u0000b', s: '\ud800', ok: '\\u0000 \ud83d\ude00' });
        assert.deepEqual(await coll.get('nul'), { name: 'a\ufffdb', s: '\ufffd', ok: '\\u0000 \ud83d\ude00' });
        assert.equal((await coll.find({ where: { name: 'a\u0000b' } })).total, 1);
        await coll.delete('nul');
      });
    }

    test('create, versions and meta', async () => {
      const id = await vcoll.create({ name: 'new' });
      assert.equal(typeof id, 'string');
      assert.deepEqual(await vcoll.get(id), { name: 'new' });

      await vcoll.put('v', { name: 'one' });
      await vcoll.put('v', { name: 'two' });
      const { data } = await vcoll.find({ where: { id: 'v' }, version: true });
      assert.equal(data[0].version, 2);
      assert.deepEqual(data[0].doc, { name: 'two' });

      assert.equal(await vcoll.getMeta('version'), undefined);
      await vcoll.setMeta({ version: 3, initSync: true });
      await vcoll.setMeta({ version: 4 });
      assert.equal(await vcoll.getMeta('version'), 4);
      assert.equal(await vcoll.getMeta('initSync'), true);
    });

    test('createOnly conflicts and update', async () => {
      await vcoll.put('co', { name: 'first' }, { createOnly: true });
      await assert.rejects(vcoll.put('co', { name: 'second' }, { createOnly: true }), ArkimeDb.ConflictError);
      assert.deepEqual(await vcoll.get('co'), { name: 'first' });

      assert.equal(await vcoll.update('co', { lastUsed: 5 }), true);
      assert.deepEqual(await vcoll.get('co'), { name: 'first', lastUsed: 5 });
      const { data } = await vcoll.find({ where: { id: 'co' }, version: true });
      assert.equal(data[0].version, 2);

      assert.equal(await vcoll.update('co', { lastUsed: null, tags: { a: 1 } }), true);
      assert.deepEqual(await vcoll.get('co'), { name: 'first', lastUsed: null, tags: { a: 1 } });

      assert.equal(await vcoll.update('missing', { lastUsed: 5 }), false);
      assert.equal(await vcoll.get('missing'), null);

      await vcoll.put('nest', { name: 'n', settings: { a: 1, b: 2 }, gone: 'x', keep: true, skip: undefined, deep: { x: undefined, y: 1 } });
      assert.deepEqual(await vcoll.get('nest'), { name: 'n', settings: { a: 1, b: 2 }, gone: 'x', keep: true, deep: { y: 1 } }, 'put leaves undefined out like JSON');
      assert.equal(await vcoll.update('nest', { settings: { a: 3, z: undefined }, gone: ArkimeDb.UNSET, never: ArkimeDb.UNSET, keep: undefined }), true);
      assert.deepEqual(await vcoll.get('nest'), { name: 'n', settings: { a: 3 }, keep: true, deep: { y: 1 } }, 'objects replace whole, UNSET removes and undefined leaves alone');
      assert.equal(await vcoll.update('nest', { keep: ArkimeDb.UNSET, name: 'm' }), true);
      assert.deepEqual(await vcoll.get('nest'), { name: 'm', settings: { a: 3 }, deep: { y: 1 } });
      assert.equal(await vcoll.update('nest', { name: undefined }), true, 'nothing to change still finds the doc');
      assert.equal(await vcoll.update('missing', { keep: ArkimeDb.UNSET }), false);
    });

    test('a where a user typed matches the same', async () => {
      for (const [plain, expected] of whereCases) {
        if (!plain) { continue; }
        const user = { $and: [ArkimeDb.userWhere({ ...plain })] };
        assert.equal(ids(await coll.find({ where: user })), expected, JSON.stringify(plain));
        assert.equal(ids(await icoll.find({ where: user })), expected, JSON.stringify(plain));
      }
      const where = ArkimeDb.userWhere({ creator: 'bob' });
      assert.equal(order(await coll.find({ where, sort: { n: 'desc' }, size: 1, from: 1 })), 'c');
      assert.equal((await coll.find({ where, size: 0 })).total, 2);
      assert.equal(await coll.count(where), 2);
      assert.deepEqual(await coll.aggregate({ where, groupBy: 'creator' }), [{ key: 'bob', count: 2 }]);
    });

    test('a hostile $wildcard runs in linear time', async () => {
      await vcoll.put('redos', { u: 'a'.repeat(200) }, { refresh: false });
      await vcoll.refresh();
      const start = Date.now();
      const { total } = await vcoll.find({ where: { u: { $wildcard: '*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*b' } } });
      assert.equal(total, 0);
      assert.ok(Date.now() - start < 1000, `took ${Date.now() - start} ms`);
      await vcoll.delete('redos');
    });

    test('nextSequence', async () => {
      assert.equal(await vcoll.nextSequence('seqA'), 1);
      assert.equal(await vcoll.nextSequence('seqA'), 2);
      assert.equal(await vcoll.nextSequence('seqB'), 1);
      assert.equal(await vcoll.nextSequence('seqA'), 3);
      await vcoll.delete('seqA');
      await vcoll.delete('seqB');
    });

    test('lease', async () => {
      assert.equal(await vcoll.lease('pv', 'a', 60000), true);
      assert.equal(await vcoll.lease('pv', 'a', 60000), true, 'owner renews');
      assert.equal(await vcoll.lease('pv', 'b', 60000), false, 'fresh lease is held');
      assert.equal((await vcoll.get('pv')).name, 'a');
      assert.equal(await vcoll.lease('pv', 'b', 0), true, 'stale lease is taken');
      await vcoll.refresh();
      assert.equal((await vcoll.get('pv')).name, 'b');
      assert.equal(await vcoll.delete('pv'), true);
    });

    test('putIfVersion only replaces the doc as it was read', async () => {
      for (const c of [coll, vcoll]) {
        assert.equal(await c.getVersioned('cas'), null);
        await c.put('cas', { n: 1 });
        const first = await c.getVersioned('cas');
        assert.deepEqual(first.doc, { n: 1 });
        await c.putIfVersion('cas', { n: 2 }, first.version);
        assert.deepEqual(await c.get('cas'), { n: 2 });
        await assert.rejects(c.putIfVersion('cas', { n: 3 }, first.version), err => err instanceof ArkimeDb.ConflictError && err.statusCode === 409);
        assert.deepEqual(await c.get('cas'), { n: 2 }, 'a stale version does not write');
        const second = await c.getVersioned('cas');
        await c.delete('cas');
        await assert.rejects(c.putIfVersion('cas', { n: 4 }, second.version), ArkimeDb.ConflictError);
        assert.equal(await c.get('cas'), null, 'a deleted doc is not recreated');

        await c.put('race', { n: 0 });
        const read = await c.getVersioned('race');
        const results = await Promise.allSettled([1, 2, 3, 4].map(n => c.putIfVersion('race', { n }, read.version)));
        assert.equal(results.filter(r => r.status === 'fulfilled').length, 1, 'only one racing write wins');
        const now = await c.getVersioned('race');
        await Promise.allSettled([c.delete('race'), c.putIfVersion('race', { n: 9 }, now.version)]);
        assert.equal(await c.get('race'), null, 'a racing delete is not undone');
      }
    });

    if (backend.name === 'pg') {
      test('pg tables can be created by several processes at once', async () => {
        const PGConnection = cjsRequire('../common/arkimeDb.pg.js');
        const conns = Array.from({ length: 6 }, () => new PGConnection(backend.url, { prefix: backend.prefix }));
        await Promise.all(conns.map(c => c.collection(`race${run}`).init()));
        await conns[0].pool.query(`DROP TABLE ${backend.prefix}race${run}`);
        await Promise.all(conns.map(c => c.close()));
      });

      test('pg survives an idle client losing its connection', async () => {
        const PGConnection = cjsRequire('../common/arkimeDb.pg.js');
        const idle = new PGConnection(backend.url, { prefix: backend.prefix });
        try {
          const { rows } = await idle.pool.query('SELECT pg_backend_pid() AS pid');
          await conn.pool.query('SELECT pg_terminate_backend($1)', [rows[0].pid]);
          await new Promise(resolve => setTimeout(resolve, 200));
          assert.equal((await idle.pool.query('SELECT 1 AS one')).rows[0].one, 1);
        } finally {
          await idle.close();
        }
      });

      test('pg limits every search a user typed and leaves the rest of the pool alone', async () => {
        const PGConnection = cjsRequire('../common/arkimeDb.pg.js');
        const own = new PGConnection(backend.url, { prefix: backend.prefix });
        const { get } = ArkimeConfig;
        const rows = own.collection(`slow${run}`);
        const typed = own.collection(`slowtyped${run}`, { typed: true, fields: { t: 'keyword' } });
        const { query } = own.pool.Client.prototype;
        let running = 0;
        let most = 0;
        try {
          await rows.init();
          await typed.init();
          ArkimeConfig.get = (key, d) => key === 'postgresPatternTimeout' ? 1 : get.call(ArkimeConfig, key, d);
          // Every search takes longer than the limit however fast the machine is
          own.pool.Client.prototype.query = function (sql, ...args) {
            if (typeof sql !== 'string' || !/COUNT/.test(sql)) { return query.call(this, sql, ...args); }
            most = Math.max(most, ++running);
            return query.call(this, 'SELECT pg_sleep(30)').finally(() => { running--; });
          };
          const terms = ArkimeDb.userWhere({ $or: [{ 'v.t': 'a' }, { 'v.t': 'b' }] });
          const stopped = /statement timeout/;
          await Promise.all([
            assert.rejects(rows.count({ 'v.t': { $contains: 'a' } }), stopped),
            assert.rejects(rows.count({ 'v.t': { $icontains: 'a' } }), stopped),
            assert.rejects(typed.count({ t: { $contains: 'a' } }), stopped),
            assert.rejects(rows.count(terms), stopped),
            assert.rejects(rows.count(terms), stopped)
          ]);
          assert.equal(most, 2, 'two at once');
        } finally {
          own.pool.Client.prototype.query = query;
          ArkimeConfig.get = get;
          await own.pool.query(`DROP TABLE IF EXISTS ${backend.prefix}slow${run}, ${backend.prefix}slowtyped${run}`);
          await own.close();
        }
      });

      test('pg survives a search and a scan losing their connection', { timeout: 60000 }, async () => {
        const PGConnection = cjsRequire('../common/arkimeDb.pg.js');
        const own = new PGConnection(backend.url, { prefix: backend.prefix });
        // Waits for the query to be there and for its connection to be gone
        const kill = async () => {
          const mine = "state <> 'idle' AND query ~ 'pg_sleep|arkime_scan' AND pid <> pg_backend_pid()";
          let pids = [];
          await until(async () => {
            pids = (await conn.pool.query(`SELECT pid, pg_terminate_backend(pid) FROM pg_stat_activity WHERE ${mine}`)).rows.map(r => r.pid);
            return pids.length;
          });
          await until(async () => !(await conn.pool.query('SELECT 1 FROM pg_stat_activity WHERE pid = ANY($1)', [pids])).rows.length);
        };
        try {
          const items = own.collection(`items${run}`);
          await items.init();
          const { query } = own.pool.Client.prototype;
          own.pool.Client.prototype.query = function (sql, ...args) {
            return query.call(this, typeof sql === 'string' && /COUNT/.test(sql) ? 'SELECT pg_sleep(30)' : sql, ...(typeof sql === 'string' && /COUNT/.test(sql) ? [] : args));
          };
          try {
            await Promise.all([assert.rejects(items.count({ name: { $contains: 'a' } })), kill()]);
          } finally {
            own.pool.Client.prototype.query = query;
          }

          const scan = items.scan(1);
          await scan.next();
          await kill();
          await assert.rejects((async () => { while (!(await scan.next()).done); })());
          assert.equal(await items.count({ name: { $contains: 'alpha' } }), 1);
        } finally {
          await own.close();
        }
      });

      test('pg meta table and inet helper are per prefix', async () => {
        const PGConnection = cjsRequire('../common/arkimeDb.pg.js');
        const other = new PGConnection(backend.url, { prefix: `${backend.prefix}other_` });
        try {
          const c = other.collection(`items${run}`);
          await c.setMeta({ version: 99 });
          assert.equal(await c.getMeta('version'), 99);
          assert.equal(await vcoll.getMeta('version'), 4);
          const names = [`${backend.prefix}arkime_meta`, `${backend.prefix}other_arkime_meta`, `${backend.prefix}arkime_inet`, `${backend.prefix}other_arkime_inet`];
          const { rows } = await conn.pool.query('SELECT relname AS name FROM pg_class WHERE relname = ANY($1) UNION ALL SELECT proname FROM pg_proc WHERE proname = ANY($1)', [names]);
          assert.deepEqual(rows.map(r => r.name).sort(), names.sort());
        } finally {
          await other.pool.query(`DROP TABLE IF EXISTS ${backend.prefix}other_items${run}, ${backend.prefix}other_arkime_meta`);
          await other.pool.query(`DROP FUNCTION IF EXISTS ${backend.prefix}other_arkime_inet(text)`);
          await other.close();
        }
      });
    }

    if (backend.name === 'es') {
      test('es writeIndex reads a pattern and writes one index', async () => {
        const hist = conn.collection(`hist${run}`, { es: { index: `${backend.prefix}hist${run}_*`, writeIndex: () => `${backend.prefix}hist${run}_a` } });
        const id = await hist.create({ api: '/x' });
        await hist.put('fixed', { api: '/y' });
        await hist.refresh();
        assert.deepEqual(await hist.get(id), { api: '/x' });
        const { data } = await hist.find();
        assert.deepEqual(data.map(h => h.index), [`${backend.prefix}hist${run}_a`, `${backend.prefix}hist${run}_a`]);
        assert.equal(await hist.delete(id), true);
        assert.equal(await hist.get(id), null);
        await conn.client.indices.delete({ index: `${backend.prefix}hist${run}_a` });
      });
    }

    test('find with no size returns every match', async () => {
      for (let i = 0; i < 1200; i++) {
        await vcoll.put(`many${i}`, { many: true, i }, { refresh: false });
      }
      await vcoll.refresh();
      const { total, data } = await vcoll.find({ where: { many: true } });
      assert.equal(total, 1200);
      assert.equal(data.length, 1200);
      assert.equal(new Set(data.map(h => h.doc.i)).size, 1200);
      assert.equal((await vcoll.find({ where: { many: true }, sort: { i: 'desc' }, size: 3 })).data.map(h => h.doc.i).join(), '1199,1198,1197');
    });

    test('deleteWhere and replace', async () => {
      assert.equal(await coll.deleteWhere({ issuedAt: { $lt: 150 } }), 2);
      assert.equal(ids(await coll.find()), 'bc');
      await coll.put('b', { name: 'replaced' });
      assert.deepEqual(await coll.get('b'), { name: 'replaced' });
      assert.equal(await coll.delete('b'), true);
      assert.equal(ids(await coll.find()), 'c');
    });
  });
}

describe('search slots', () => {
  const take = (slots, userId, ran = []) => ArkimeDb.asUser(userId, async () => {
    const done = await slots.take();
    ran.push(userId);
    return done;
  });
  const settle = () => new Promise(resolve => setImmediate(resolve));

  test('a user runs one at a time and others go past their queue', async () => {
    const slots = new ArkimeDb.SearchSlots();
    const ran = [];
    const m1 = await take(slots, 'mallory', ran);
    const m2 = take(slots, 'mallory', ran);
    const b1 = await take(slots, 'bob', ran);
    const c1 = take(slots, 'carol', ran);
    await settle();
    assert.deepEqual(ran, ['mallory', 'bob']);
    b1();
    (await c1)();
    await settle();
    assert.deepEqual(ran, ['mallory', 'bob', 'carol'], 'mallory still waits for her own');
    m1();
    (await m2)();
    assert.deepEqual(ran, ['mallory', 'bob', 'carol', 'mallory']);
  });

  test('a user can only have 20 waiting', async () => {
    const slots = new ArkimeDb.SearchSlots();
    const first = await take(slots, 'mallory');
    const waiting = Array.from({ length: 20 }, () => take(slots, 'mallory').then(done => done()));
    await assert.rejects(take(slots, 'mallory'), /Too many searches/);
    (await take(slots, 'bob'))();
    first();
    await Promise.all(waiting);
    (await take(slots, 'mallory'))();
  });

  test('without a user both slots are used, 100 can wait and anonymous is no user', async () => {
    const slots = new ArkimeDb.SearchSlots();
    const running = [await take(slots, undefined), await take(slots, 'anonymous')];
    const waiting = Array.from({ length: 100 }, () => take(slots, 'anonymous').then(done => done()));
    await assert.rejects(take(slots, 'bob'), /Too many searches/);
    running.forEach(done => done());
    await Promise.all(waiting);
  });
});

describe('who a search is for', () => {
  test('work that outlives its request stays the user\'s, hunts and periodic queries are the app\'s', async () => {
    const Db = cjsRequire('../viewer/db.js');
    const later = async () => { await new Promise(resolve => setImmediate(resolve)); return ArkimeDb.currentUser(); };
    assert.equal(await ArkimeDb.asUser('bob', () => Db.outsideRequest(later)), 'bob');
    assert.equal(await ArkimeDb.asUser('bob', () => Db.asApp(later)), undefined);
  });

  test('a job has a name for the query logs but is still the app\'s', async () => {
    const Db = cjsRequire('../viewer/db.js');
    const later = async () => { await new Promise(resolve => setImmediate(resolve)); return [ArkimeDb.currentUser(), ArkimeDb.queryUser()]; };
    assert.deepEqual(await ArkimeDb.asUser('bob', later), ['bob', 'bob']);
    assert.deepEqual(await ArkimeDb.asUser('bob', () => Db.asJob('hunt', 'amy', later)), [undefined, '(hunt:amy)']);
    assert.deepEqual(await Db.asJob('hunt', 'amy', () => Db.asJob('featherprint', undefined, later)), [undefined, '(featherprint)']);
    assert.deepEqual(await Db.asJob('hunt', 'amy', () => Db.asApp(later)), [undefined, undefined]);
    assert.deepEqual(await ArkimeDb.asUser('anonymous', later), [undefined, undefined]);
  });
});

describe('detections searches', () => {
  test('a list a user typed gets the limits, times and severities do not need them', () => {
    const DetectionAPIs = cjsRequire('../viewer/apiDetections.js');
    for (const key of ['id', 'key', 'rule', 'ruleset', 'node']) {
      assert.equal(ArkimeDb.isUserWhere(DetectionAPIs.buildWhere({ date: '-1', [key]: 'a,b' })), true, key);
    }
    assert.equal(ArkimeDb.isUserWhere(DetectionAPIs.buildWhere({ date: '24', severity: 'high', status: 'new' })), false);
  });
});

// Nothing here depends on how fast a search or the machine is
describe('sqlite search limits', { timeout: 60000 }, () => {
  const workerThreads = cjsRequire('worker_threads');
  const RealWorker = workerThreads.Worker;
  const { get } = ArkimeConfig;
  const { now } = Date;
  const typed = { t: { $wildcard: '*b*' } };
  let conn, coll, workers;
  let files = 0;

  // Answers when the test says so
  class FakeWorker extends EventEmitter {
    asked = 0;
    terminated = false;
    constructor () { super(); workers.push(this); }
    ref () {}
    unref () {}
    postMessage () { this.asked++; }
    answer () { this.emit('message', { error: 'answered' }); }
    terminate () {
      this.terminated = true;
      return new Promise(resolve => { this.ended = resolve; });
    }
  }

  const as = (userId) => ArkimeDb.asUser(userId, () => coll.count(typed));

  before(() => { ArkimeConfig.get = (key, d) => key === 'sqlitePatternTimeout' ? 1 : get.call(ArkimeConfig, key, d); });
  after(() => { ArkimeConfig.get = get; });

  beforeEach(async () => {
    workers = [];
    conn = ArkimeDb.connect(`sqlite://${tmp}/limits${files++}.db`, { cluster: true, prefix: 'limits_' });
    coll = conn.collection('rows');
    for (let i = 0; i < 5; i++) { await coll.put(`${i}`, { t: 'abc', n: i }); }
  });

  afterEach(async () => {
    workerThreads.Worker = RealWorker;
    Date.now = now;
    workers.forEach(w => { w.terminate = async () => {}; });
    await conn.close();
  });

  test('a search past its time limit is stopped by its worker, which still answers the next', async () => {
    Date.now = () => now() - 60000; // the worker has its own clock, so its limit is already over
    await assert.rejects(coll.count(typed), /took too long/);
    Date.now = now;
    assert.equal(await coll.count(typed), 5);
    assert.equal((await coll.find({ where: { t: { $prefix: 'ab' } }, size: 0 })).total, 5);
  });

  test('an in memory db has the time limit too', async () => {
    const mem = ArkimeDb.connect('sqlite://:memory:', { cluster: true, prefix: 'mem_' });
    const rows = mem.collection('rows');
    await rows.put('a', { t: 'abc' });
    let clock = now();
    Date.now = () => { clock += 60000; return clock; }; // a minute goes by between any two looks
    await assert.rejects(rows.count(typed), /took too long/);
    Date.now = now;
    assert.equal(await rows.count(typed), 1);
    await mem.close();
  });

  test('typed searches run in workers and a plain one does not wait for them', async () => {
    workerThreads.Worker = FakeWorker;
    const searches = [1, 2, 3].map(() => assert.rejects(coll.count(typed), /answered/));
    await until(() => workers.length === 2 && workers.every(w => w.asked === 1));
    assert.equal((await coll.find({ where: { n: 3 } })).total, 1);
    assert.equal(workers.length, 2, 'only two at once');
    workers[0].answer();
    await until(() => workers[0].asked === 2);
    workers.forEach(w => w.answer());
    await Promise.all(searches);
  });

  test('one user does not hold up the others', async () => {
    workerThreads.Worker = FakeWorker;
    const mallory = [1, 2].map(() => assert.rejects(as('mallory'), /answered/));
    const bob = assert.rejects(as('bob'), /answered/);
    await until(() => workers.length === 2 && workers.every(w => w.asked === 1));
    workers[1].answer();
    await bob;
    assert.deepEqual(workers.map(w => w.asked), [1, 1], 'mallory runs one at a time');
    workers[0].answer();
    await until(() => workers[0].asked + workers[1].asked === 3);
    workers.forEach(w => w.answer());
    await Promise.all(mallory);
  });

  test('one stuck in a single match is dropped, its place is free once its worker ends', async (t) => {
    workerThreads.Worker = FakeWorker;
    t.mock.timers.enable({ apis: ['setTimeout'] });
    const stuck = assert.rejects(as('mallory'), /took too long/);
    await until(() => workers[0]?.asked === 1);
    t.mock.timers.tick(1999);
    assert.equal(workers[0].terminated, false);
    t.mock.timers.tick(1);
    await stuck;
    assert.equal(workers[0].terminated, true);

    const next = assert.rejects(as('mallory'), /answered/);
    const bob = assert.rejects(as('bob'), /answered/);
    await until(() => workers[1]?.asked === 1);
    workers[1].answer();
    await bob;
    assert.equal(workers[1].asked, 1, 'mallory waits for the stuck one');
    workers[0].ended();
    await until(() => workers[1].asked === 2);
    workers[1].answer();
    await next;
    assert.equal(workers[0].asked, 1, 'the dropped worker is not used again');
  });
});

describe('viewer cluster db', () => {
  test('capture has the same cluster table layout as the viewer', () => {
    const DbClusterImpl = cjsRequire('../viewer/db.cluster.js');
    const src = fs.readFileSync(new URL('../capture/db.c', import.meta.url), 'utf8');
    const between = (from, to) => src.slice(src.indexOf(from), src.indexOf(to, src.indexOf(from)));
    const indexed = { 0: undefined, ARKIME_DB_INDEXED: true, ARKIME_DB_INDEXED_SORT: 'sort', ARKIME_DB_INDEXED_WILDCARD: 'wildcard' };
    const stats = [...between('#define ARKIME_DB_STATS_FIELDS(X)', '#define ARKIME_DB_STATS_FIELD(').matchAll(/X\("(\w+)", "(\w+)", (\w+)\)/g)];
    const files = [...between('filesFields[] = {', '{NULL, NULL, 0}').matchAll(/\{"(\w+)", "(\w+)", (\w+)\}/g)];
    const capture = {
      stats: stats.map(([, f, type]) => [f, type, undefined]),
      dstats: stats.map(([, f, type, i]) => [f, type, indexed[i]]),
      files: files.map(([, f, type, i]) => [f, type, indexed[i]])
    };
    for (const [collName, fields] of Object.entries(capture)) {
      const viewer = Object.entries(DbClusterImpl.collectionOptions(collName).fields).map(([f, spec]) => [f, spec.type ?? spec, spec.indexed]);
      assert.deepEqual(viewer, fields, collName);
      assert.equal(!!DbClusterImpl.collectionOptions(collName).typed, collName !== 'files', collName);
    }
  });

  test('es ranges on epoch_second dates send the format, es reads a bare number as millis', () => {
    const DbClusterImpl = cjsRequire('../viewer/db.cluster.js');
    for (const [collName, field] of [['stats', 'currentTime'], ['dstats', 'currentTime'], ['history', 'timestamp']]) {
      const where = { $or: [{ [field]: { $gte: 1700000000, $lte: 1700000060 } }] };
      const query = ESConnection.compile(where, DbClusterImpl.collectionOptions(collName).es);
      assert.deepEqual(query.bool.filter[0].bool.should[0].bool.filter, [
        { range: { [field]: { gte: 1700000000, format: 'epoch_second' } } },
        { range: { [field]: { lte: 1700000060, format: 'epoch_second' } } }
      ], collName);
      // multies hands the other backends the plain numbers
      assert.deepEqual(ESConnection.decompile(query), { $or: [{ $and: [{ [field]: { $gte: 1700000000 } }, { [field]: { $lte: 1700000060 } }] }] }, collName);
    }
    assert.deepEqual(ESConnection.compile({ n: { $gt: 5 } }), { bool: { filter: [{ range: { n: { gt: 5 } } }] } });
  });

  test('es history view fields match on their keyword copy, multies hands the other backends the field', () => {
    const DbClusterImpl = cjsRequire('../viewer/db.cluster.js');
    const es = DbClusterImpl.collectionOptions('history').es;
    for (const field of ['view.name', 'view.expression']) {
      assert.deepEqual(ESConnection.compile({ [field]: 'a b' }, es), { bool: { filter: [{ term: { [`${field}.keyword`]: 'a b' } }] } }, field);
      assert.deepEqual(ESConnection.compile({ [field]: { $exists: true } }, es), { bool: { filter: [{ exists: { field } }] } }, field);
      for (const where of [{ [field]: 'a b' }, { [field]: { $in: ['a', 'b'] } }, { [field]: { $wildcard: 'a*' } }, { $not: { [field]: 'a' } }]) {
        assert.deepEqual(ESConnection.decompile(ESConnection.compile(where, es)), where, JSON.stringify(where));
      }
      // contains also looks in the text, a value past the keyword's ignore_above isn't in the keyword
      assert.deepEqual(ESConnection.decompile(ESConnection.compile({ [field]: { $icontains: 'a' } }, es)), { $or: [{ [field]: { $icontains: 'a' } }, { [field]: { $icontains: 'a' } }] }, field);
    }
    // only the fields named, and not an Object property
    assert.deepEqual(ESConnection.compile({ api: 'a', constructor: 'b' }, es), { bool: { filter: [{ term: { api: 'a' } }, { term: { constructor: 'b' } }] } });
  });

  test('sqlite expires old history by timestamp and detections by when last raised, es is left to db.pl', async () => {
    const DbClusterImpl = cjsRequire('../viewer/db.cluster.js');
    const conn = ArkimeUtil.dbConnect(`sqlite://${tmp}/expire.db`, { prefix: 'exp_', cluster: true });
    const cluster = new DbClusterImpl({ conn, esConn: {}, prefix: 'exp_', fixIndex: (n) => 'exp_' + n });
    await cluster.init();
    const now = Date.UTC(2026, 11, 20);
    const day = 24 * 60 * 60 * 1000;
    const hist = conn.collection('history', DbClusterImpl.collectionOptions('history'));
    await hist.put('old', { timestamp: (now - 100 * day) / 1000, api: '/a' });
    await hist.put('new', { timestamp: (now - 10 * day) / 1000, api: '/b' });
    // an old pcap's detection raised yesterday is kept, a recent pcap's last raised 100 days ago goes
    await cluster.detections.put('2601-x', { seen: { last: now - 400 * day, updated: now - day } });
    await cluster.detections.put('2647-y', { seen: { last: now - 5 * day, updated: now - 100 * day } });
    assert.deepEqual(await cluster.expireOld({ historyWeeks: 13, detectionsWeeks: 13, now }), { history: 1, detections: 1 });
    assert.deepEqual((await hist.find()).data.map(h => h.id), ['new']);
    assert.deepEqual((await cluster.detections.find()).data.map(h => h.id), ['2601-x']);
    // 0 keeps them all
    assert.deepEqual(await cluster.expireOld({ historyWeeks: 0, detectionsWeeks: 0, now: now + 1000 * day }), { history: 0, detections: 0 });
    assert.equal((await hist.find()).data.length, 1);
    // multies and OpenSearch/Elasticsearch are db.pl's
    const multi = new DbClusterImpl({ conn, esConn: {}, prefix: 'exp_', fixIndex: (n) => 'exp_' + n, multiES: true });
    assert.equal(await multi.expireOld({ historyWeeks: 1, detectionsWeeks: 1, now: now + 1000 * day }), undefined);
    const es = new DbClusterImpl({ conn: { collection: () => ({}) }, esConn: {}, prefix: 'exp_', fixIndex: (n) => 'exp_' + n });
    assert.equal(await es.expireOld({ historyWeeks: 1, detectionsWeeks: 1 }), undefined);
    await conn.close?.();
  });

  test('sqlite deletes in batches, sorts missing values last, and names a bad dbPrefix', async () => {
    const DbClusterImpl = cjsRequire('../viewer/db.cluster.js');
    const conn = ArkimeUtil.dbConnect(`sqlite://${tmp}/batch.db`, { prefix: 'bat_', cluster: true });
    const hist = conn.collection('history', DbClusterImpl.collectionOptions('history'));
    // more than one DELETE_BATCH, each statement lets the event loop run
    const ins = conn.db.prepare('INSERT INTO bat_history (id, json) VALUES (?, ?)');
    conn.db.transaction(() => { for (let i = 0; i < 12345; i++) { ins.run('h' + i, JSON.stringify({ timestamp: i, userId: 'u' + (i % 3) })); } })();
    let ticks = 0;
    const tick = setInterval(() => { ticks++; }, 0);
    assert.equal(await hist.deleteWhere({ timestamp: { $lt: 12000 } }), 12000);
    clearInterval(tick);
    assert.ok(ticks > 0, 'the event loop ran between batches');
    assert.equal(await hist.count(), 345);
    // timestamp and userId are indexed, a descending sort keeps a doc without one last
    await hist.put('none', { userId: 'u1' });
    const newest = await hist.find({ where: { userId: 'u1' }, sort: { timestamp: 'desc' }, size: 200 });
    assert.equal(newest.data[0].doc.timestamp, 12343);
    assert.equal(newest.data.at(-1).id, 'none');
    assert.equal((await hist.find({ sort: { timestamp: 'asc' }, size: 1 })).data[0].doc.timestamp, 12000);
    assert.ok(conn.db.prepare('EXPLAIN QUERY PLAN SELECT id FROM bat_history ORDER BY f_timestamp DESC LIMIT 1').all().some(r => /f_timestamp/.test(r.detail)));
    // a table can't start with a digit, the error says it is dbPrefix
    assert.throws(() => ArkimeUtil.dbConnect(`sqlite://${tmp}/batch.db`, { prefix: '2024_', cluster: true }), /dbPrefix '2024_'/);
    assert.throws(() => conn.withPrefix('my-arkime_'), /dbPrefix 'my-arkime_'/);
    await conn.close?.();
  });

  test('sqlite readOnly reads a db without changing it and refuses one that is not there', async () => {
    const DbClusterImpl = cjsRequire('../viewer/db.cluster.js');
    const file = `${tmp}/ro.db`;
    const rw = ArkimeUtil.dbConnect(`sqlite://${file}`, { prefix: 'ro_', cluster: true });
    await rw.collection('files', DbClusterImpl.collectionOptions('files')).put('n1-1', { node: 'n1', num: 1 });
    rw.db.pragma('wal_checkpoint(TRUNCATE)');
    const bytes = fs.readFileSync(file);
    const ro = ArkimeUtil.dbConnect(`sqlite://${file}`, { prefix: 'ro_', cluster: true, readOnly: true });
    assert.notEqual(ro, rw);
    assert.deepEqual((await ro.collection('files', DbClusterImpl.collectionOptions('files')).find({})).data.map(h => h.id), ['n1-1']);
    // a collection that isn't there isn't made
    assert.equal(await ro.hasCollection('hunts'), false);
    ro.collection('hunts', DbClusterImpl.collectionOptions('hunts'));
    assert.equal(await ro.hasCollection('hunts'), false);
    assert.ok(fs.readFileSync(file).equals(bytes));
    assert.throws(() => ArkimeUtil.dbConnect(`sqlite://${tmp}/ro-missing.db`, { readOnly: true }), /unable to open|does not exist|directory does not exist/i);
    assert.equal(fs.existsSync(`${tmp}/ro-missing.db`), false);
    await ro.close?.();
    await rw.close?.();
  });
});

// es keywordFields: a field ES maps dynamically is text with a .keyword copy, == and wildcards
// match the whole value on that copy and not the text's words, the other backends ignore it
for (const backend of backends) {
  describe(`ArkimeDb ${backend.name} keywordFields`, () => {
    const kwName = `kw${run}`;
    let conn, coll;
    // e is past the keyword copy's ignore_above, ES finds it by a word of its text
    const kwDocs = { a: { v: { name: 'My View' } }, b: { v: { name: 'my test' } }, c: { v: { name: 'test' } }, d: { other: 1 }, e: { v: { name: 'x'.repeat(300) + ' needle' } } };

    before(async () => {
      conn = ArkimeUtil.dbConnect(backend.url, { prefix: backend.prefix, cluster: backend.cluster });
      coll = conn.collection(kwName, { es: { keywordFields: { 'v.name': 'v.name.keyword' } } });
      await coll.init();
      for (const [id, doc] of Object.entries(kwDocs)) { await coll.put(id, doc); }
      if (backend.name === 'es') { await conn.client.indices.refresh({ index: `${backend.prefix}${kwName}` }); }
    });

    after(async () => {
      if (backend.name === 'es') {
        await conn.client.indices.delete({ index: `${backend.prefix}${kwName}` });
      } else if (backend.name === 'pg') {
        await conn.pool.query(`DROP TABLE IF EXISTS ${backend.prefix}${kwName}`);
      } else {
        await coll.deleteAll();
      }
    });

    test('sort and group', async () => {
      const where = { 'v.name': { $in: ['My View', 'my test', 'test'] } };
      assert.equal((await coll.find({ where, sort: { 'v.name': 'desc' } })).data.map(d => d.id).join(''), 'cba');
      assert.deepEqual((await coll.aggregate({ where, groupBy: 'v.name' })).map(b => b.key).sort(), ['My View', 'my test', 'test']);
    });

    for (const [where, expected] of [
      [{ 'v.name': 'test' }, 'c'],
      [{ 'v.name': 'My View' }, 'a'],
      [{ 'v.name': 'my view' }, ''],
      [{ 'v.name': { $in: ['test', 'My View'] } }, 'ac'],
      [{ $not: { 'v.name': 'test' } }, 'abde'],
      [{ 'v.name': { $wildcard: 'v*' } }, ''],
      [{ 'v.name': { $wildcard: 'my *' } }, 'b'],
      [{ 'v.name': { $icontains: 'VIEW' } }, 'a'],
      [{ 'v.name': { $contains: 'y t' } }, 'b'],
      [{ 'v.name': { $contains: 'needle' } }, 'e'],
      [{ 'v.name': { $icontains: 'NEEDLE' } }, 'e'],
      [{ 'v.name': { $prefix: 'My' } }, 'a'],
      [{ 'v.name': { $regex: 'my.*' } }, 'b'],
      [{ 'v.name': { $exists: true } }, 'abce']
    ]) {
      test(`where ${JSON.stringify(where)}`, async () => {
        assert.equal(ids(await coll.find({ where })), expected);
      });
      if (backend.name !== 'es') {
        test(`where from es ${JSON.stringify(where)}`, async () => {
          const query = ESConnection.compile(where, { keywordFields: { 'v.name': 'v.name.keyword' } });
          assert.equal(ids(await coll.find({ where: ESConnection.decompile(query) })), expected);
        });
      }
    }
  });
}

describe('viewer users db', () => {
  test('views are only looked up by a string id or name', async () => {
    const DbUsersImpl = cjsRequire('../viewer/db.users.js');
    const users = new DbUsersImpl(ArkimeUtil.dbConnect(`sqlite://${tmp}/viewerusers.db`));
    await users.init();
    const id = await users.createView({ name: 'mine', user: 'bob', expression: 'ip == 1.2.3.4' });
    assert.equal((await users.getViewByIdOrName(id, 'bob', [])).name, 'mine');
    assert.equal((await users.getViewByIdOrName('mine', 'bob', [])).name, 'mine');
    assert.equal(await users.getViewByIdOrName({ $wildcard: '*' }, 'bob', []), null);
    assert.equal(await users.getViewByIdOrName(['mine'], 'bob', []), null);
  });

  test('a view name shared by more than one other user is ambiguous', async () => {
    const DbUsersImpl = cjsRequire('../viewer/db.users.js');
    const users = new DbUsersImpl(ArkimeUtil.dbConnect(`sqlite://${tmp}/viewershare.db`));
    await users.init();
    await users.createView({ name: 'dup', user: 'alice', users: ['bob'], expression: 'port == 1' });
    assert.equal((await users.getViewByIdOrName('dup', 'bob', [])).expression, 'port == 1');
    await users.createView({ name: 'dup', user: 'carol', users: ['bob'], expression: 'port == 2' });
    assert.equal(await users.getViewByIdOrName('dup', 'bob', []), null);
    await users.createView({ name: 'dup', user: 'bob', expression: 'port == 3' });
    assert.equal((await users.getViewByIdOrName('dup', 'bob', [])).expression, 'port == 3');
    assert.equal(await users.getViewByIdOrName('dup', 'dave', []), null);
  });
});

describe('cont3xt db', () => {
  test('sqlite uses cont3xt_ names and moves the older layout once', async () => {
    const Db = cjsRequire('../cont3xt/db.js');
    const url = `sqlite://${tmp}/cont3xt.db`;
    const conn = ArkimeUtil.dbConnect(url);

    // the older layout, with a viewer view sharing the old views table
    const oldViews = conn.collection('old_views', { sqlite: { table: 'views' } });
    const oldLinks = conn.collection('old_links', { sqlite: { table: 'link_groups' } });
    await oldViews.put('cv1', { name: 'cont3xt view', creator: 'bob', integrations: [] });
    await oldViews.put('vv1', { name: 'viewer view', user: 'sue', expression: 'ip == 1.2.3.4' });
    await oldLinks.put('l1', { name: 'links', creator: 'bob', links: [] });

    await Db.initialize({ url });
    assert.deepEqual((await Db.getMatchingViews(undefined, undefined, true)).map(v => v._id), ['cv1']);
    assert.deepEqual((await Db.getMatchingLinkGroups(undefined, undefined, true)).map(l => l._id), ['l1']);
    assert.deepEqual((await oldViews.find()).data.map(h => h.id), ['vv1'], 'viewer views stay where they were');
    assert.equal(await oldLinks.count(), 0);

    // cont3xt can't see or change a viewer view through its own views
    assert.equal(await Db.getView('vv1'), null);
    assert.equal(await Db.deleteView('vv1'), null);

    const tables = conn.db.prepare("SELECT name FROM sqlite_master WHERE type = 'table' AND name LIKE 'cont3xt_%' ORDER BY name").all().map(r => r.name);
    assert.deepEqual(tables, ['cont3xt_history', 'cont3xt_links', 'cont3xt_overviews', 'cont3xt_views']);

    // a second start copies nothing
    await Db.initialize({ url });
    assert.equal((await Db.getMatchingViews(undefined, undefined, true)).length, 1);
  });

  test('sqlite finds its older views after a viewer put the users prefix on the table', async () => {
    const Db = cjsRequire('../cont3xt/db.js');
    const url = `sqlite://${tmp}/cont3xt-renamed.db`;
    const old = ArkimeUtil.dbConnect(url);
    await old.collection('views').put('cv1', { name: 'cont3xt view', creator: 'bob', integrations: [] });
    await old.collection('views').put('vv1', { name: 'viewer view', user: 'sue', expression: 'ip == 1.2.3.4' });

    const views = ArkimeUtil.dbConnect(url, { prefix: 'arkime_' }).collection('views');
    assert.equal(await views.count(), 2);
    await Db.initialize({ url });
    assert.deepEqual((await Db.getMatchingViews(undefined, undefined, true)).map(v => v._id), ['cv1']);
    assert.deepEqual((await views.find()).data.map(h => h.id), ['vv1']);
  });

  test('sqlite moves all of the older docs or none', async () => {
    const conn = ArkimeUtil.dbConnect(`sqlite://${tmp}/cont3xt-atomic.db`);
    const old = conn.collection('views');
    await old.put('cv1', { creator: 'bob' });
    await old.put('vv1', { user: 'sue' });
    const coll = conn.collection('cont3xt_views');
    conn.db.exec("CREATE TRIGGER stop BEFORE DELETE ON views BEGIN SELECT RAISE(ABORT, 'stopped'); END");
    await assert.rejects(coll.moveFrom(['views'], 'creator'), /stopped/);
    assert.equal(await coll.count(), 0);
    assert.equal(await old.count(), 2);
    conn.db.exec('DROP TRIGGER stop');
    assert.equal(await coll.moveFrom(['missing', 'views'], 'creator'), 1);
    assert.deepEqual((await old.find()).data.map(h => h.id), ['vv1']);
    await old.put('cv2', { creator: 'bob' });
    assert.equal(await coll.moveFrom(['views'], 'creator'), 0, 'only when it has none');
  });
});

describe('ArkimeDb', () => {
  test('es update only sends a script when a plain doc update would be wrong', async () => {
    const bodies = [];
    const client = { update: async (params) => { bodies.push(params.body); return {}; } };
    const coll = ArkimeDb.connect('http://127.0.0.1:1', { client, prefix: 'x_' }).collection('things');
    await coll.update('a', { n: 1, list: [{ a: 1 }], skip: undefined });
    await coll.update('a', { obj: { a: 1 } });
    await coll.update('a', { gone: ArkimeDb.UNSET, n: 2 });
    assert.deepEqual(bodies[0], { doc: { n: 1, list: [{ a: 1 }] } });
    assert.deepEqual(bodies[1].script, { lang: 'painless', source: ESConnection.UPDATE_SCRIPT, params: { set: { obj: { a: 1 } }, unset: [] } });
    assert.deepEqual(bodies[2].script.params, { set: { n: 2 }, unset: ['gone'] });
  });

  test('connections are shared per url and connection options', () => {
    const url = `sqlite://${tmp}/shared.db`;
    assert.equal(ArkimeUtil.dbConnect(url), ArkimeUtil.dbConnect(url));
    assert.equal(ArkimeUtil.dbConnect(url, { section: 'a' }), ArkimeUtil.dbConnect(url, { section: 'b' }));
    assert.notEqual(ArkimeUtil.dbConnect(url), ArkimeUtil.dbConnect(url, { prefix: 'x_' }));
    assert.notEqual(ArkimeUtil.dbConnect(url, { basicAuth: 'a:b' }), ArkimeUtil.dbConnect(url, { basicAuth: 'a:c' }));
  });

  test('table names every sql backend unless overridden', async () => {
    const conn = ArkimeUtil.dbConnect(`sqlite://${tmp}/tables.db`);
    await conn.collection('shared', { table: 'shared_table' }).put('x', { a: 1 });
    await conn.collection('own', { table: 'shared_table2', sqlite: { table: 'own_table' } }).put('y', { b: 2 });
    const tables = conn.db.prepare("SELECT name FROM sqlite_master WHERE type = 'table' ORDER BY name").all().map(r => r.name);
    assert.deepEqual(tables, ['meta', 'own_table', 'shared_table']);
  });

  test('sqlite prefixes every table, other prefixes share the handle', async () => {
    const url = `sqlite://${tmp}/clusterprefix.db`;
    const plain = ArkimeUtil.dbConnect(url, { prefix: 'p_' });
    const cluster = ArkimeUtil.dbConnect(url, { prefix: 'c_', cluster: true });
    assert.notEqual(plain, cluster);
    const other = cluster.withPrefix('d_');
    assert.equal(other.db, cluster.db);
    assert.equal(plain.prefix, 'p_');
    assert.equal(plain.withPrefix('p_'), plain);
    // one a cluster db can't have, which older versions took and ignored
    const odd = plain.withPrefix('2024-x_');
    assert.equal(odd.db, plain.db);
    await odd.collection('users', { fields: { a: { type: 'long', indexed: true } } }).put('o', { a: 9 });
    assert.equal((await odd.collection('users').find({ where: { a: 9 } })).data.length, 1);
    await plain.collection('users').put('u', { a: 1 });
    await cluster.collection('files').put('f', { b: 2 });
    await other.collection('files').put('g', { c: 3 });
    assert.equal((await cluster.collection('files').get('f')).b, 2);
    assert.equal(await other.collection('files').get('f'), null);
    assert.equal(await cluster.hasCollection('files'), true);
    assert.equal(await cluster.hasCollection('users'), false);
    const tables = plain.db.prepare("SELECT name FROM sqlite_master WHERE type = 'table' ORDER BY name").all().map(r => r.name);
    assert.deepEqual(tables, ['2024-x_users', 'c_files', 'd_files', 'meta', 'p_users']);
    assert.equal(await plain.collection('users').get('o'), null);
    await other.dropCollection('files');
    await other.close();
    assert.equal(cluster.db.open, true);
    assert.equal(await other.hasCollection('files'), false);
    assert.equal(await cluster.hasCollection('files'), true);
  });

  describe('sqlite tables older versions made without the prefix', () => {
    const options = { version: true, fields: { role: { type: 'keyword', indexed: true } }, sqlite: { idColumn: 'userId' } };
    const names = (db, type) => db.prepare('SELECT name FROM sqlite_master WHERE type = ? AND sql IS NOT NULL ORDER BY name').pluck().all(type);

    // What a version before the prefix leaves: '' makes the same tables it did
    const older = async (file) => {
      const conn = ArkimeDb.connect(`sqlite://${file}`, {});
      const users = conn.collection('users', options);
      await users.put('bob', { role: 'admin' });
      await users.setMeta({ version: 7 });
      await conn.collection('users_other').setMeta({ version: 8 });
      await conn.close();
    };

    test('are renamed with their docs, indexes and meta', async () => {
      const file = `${tmp}/unprefixed.db`;
      await older(file);
      const conn = ArkimeDb.connect(`sqlite://${file}`, { prefix: 'arkime_' });
      assert.equal(await conn.hasCollection('users', options), true);
      const users = conn.collection('users', options);
      assert.equal((await users.find({ where: { role: 'admin' } })).data[0].id, 'bob');
      assert.equal(await users.getMeta('version'), 7);
      assert.deepEqual(names(conn.db, 'table'), ['arkime_users', 'meta', 'users_other']);
      assert.deepEqual(names(conn.db, 'index'), ['arkime_users_f_role']);
      assert.deepEqual(conn.db.prepare('SELECT key FROM meta ORDER BY key').pluck().all(), ['arkime_users:version', 'users_other:version']);
      await users.put('sue', { role: 'user' });
      await conn.close();

      // the next start finds it as it is
      const next = ArkimeDb.connect(`sqlite://${file}`, { prefix: 'arkime_', basicAuth: 'next:start' });
      assert.equal(await next.collection('users', options).count(), 2);
      await next.close();
    });

    test('are left when there is one with the prefix, or no prefix', async () => {
      const file = `${tmp}/unprefixed-both.db`;
      await older(file);
      const plain = ArkimeDb.connect(`sqlite://${file}`, { prefix: '' });
      assert.equal(await plain.collection('users', options).count(), 1);
      plain.db.exec('CREATE TABLE arkime_users (userId TEXT PRIMARY KEY, json TEXT NOT NULL, version INTEGER NOT NULL DEFAULT 1)');
      const conn = plain.withPrefix('arkime_');
      assert.equal(await conn.collection('users', options).count(), 0);
      assert.equal(await plain.collection('users', options).count(), 1);
      await plain.close();
    });

    test('are found when they are another prefix\'s', async () => {
      const file = `${tmp}/unprefixed-others.db`;
      await older(file);
      const conn = ArkimeDb.connect(`sqlite://${file}`, { prefix: 'arkime_' });
      conn.collection('users', options);
      assert.deepEqual(conn.otherPrefixTables('users'), []);
      const multi = conn.withPrefix('');
      multi.collection('users', options);
      assert.deepEqual(multi.otherPrefixTables('users'), ['arkime_users']);
      await multi.collection('users').put('sue', {});
      assert.deepEqual(multi.otherPrefixTables('users'), []);
      assert.deepEqual(conn.withPrefix('x_').otherPrefixTables('users'), ['arkime_users', 'users']);
      await conn.close();
    });

    test('of another prefix are warned about, even by a script that closes the db at once', async () => {
      const file = `${tmp}/unprefixed-warn.db`;
      await older(file);
      const ini = `${tmp}/unprefixed-warn.ini`;
      fs.writeFileSync(ini, '[default]\n');
      const common = (lib) => `require(${JSON.stringify(cjsRequire.resolve(`../common/${lib}.js`))})`;
      const code = `const User = ${common('user')};
        ${common('arkimeConfig')}.initialize({ defaultConfigFile: ${JSON.stringify(ini)}, defaultSections: 'default' }).then(() => {
          User.initialize({ url: 'sqlite://${file}', prefix: process.argv[1], noUsersCheck: true });
          User.close();
        });`;
      const start = async (prefix) => (await promisify(execFile)(process.execPath, ['-e', code, prefix])).stdout;
      assert.doesNotMatch(await start('arkime'), /WARNING/);
      assert.match(await start('other'), /WARNING - There are no users with the prefix 'other_' .* there are in arkime_users\./);
    });

    test('are never taken for a cluster db', async () => {
      const file = `${tmp}/unprefixed-cluster.db`;
      await older(file);
      const conn = ArkimeDb.connect(`sqlite://${file}`, { prefix: 'arkime_', cluster: true });
      assert.equal(await conn.hasCollection('users'), false);
      assert.equal(await conn.collection('users').count(), 0);
      assert.ok(names(conn.db, 'table').includes('users'));
      await conn.close();
    });

    test('are read as they are when readOnly', async () => {
      const file = `${tmp}/unprefixed-ro.db`;
      await older(file);
      const conn = ArkimeDb.connect(`sqlite://${file}`, { prefix: 'arkime_', readOnly: true });
      assert.equal(await conn.hasCollection('users', options), true);
      assert.equal((await conn.collection('users', options).get('bob')).role, 'admin');
      assert.equal(await conn.collection('users', options).getMeta('version'), 7);
      assert.deepEqual(names(conn.db, 'table'), ['meta', 'users', 'users_other']);
      await conn.close();
    });

    test('are renamed once by apps that start together', async () => {
      const file = `${tmp}/unprefixed-race.db`;
      await older(file);
      const code = `const A = require(${JSON.stringify(cjsRequire.resolve('../common/arkimeDb.js'))});
        const c = A.connect('sqlite://${file}', { prefix: 'arkime_' });
        c.collection('users', ${JSON.stringify(options)}).count().then(async n => { console.log('count=' + n); await c.close(); });`;
      const outs = await Promise.all(Array.from({ length: 6 }, () => promisify(execFile)(process.execPath, ['-e', code])));
      for (const { stdout } of outs) { assert.match(stdout, /count=1\b/); }
      assert.equal(outs.filter(({ stdout }) => /Renamed the users table/.test(stdout)).length, 1);
    });
  });

  test('sqlite aggregate groups by the id and indexed fields', async () => {
    const conn = ArkimeUtil.dbConnect(`sqlite://${tmp}/aggcols.db`);
    const audits = conn.collection('audits', { fields: { issuedAt: { type: 'date', indexed: true } } });
    await audits.put('x', { issuedAt: 1, n: 2 });
    await audits.put('y', { issuedAt: 1, n: 3 });
    await audits.put('z', { issuedAt: 2 });
    assert.deepEqual(await audits.aggregate({ groupBy: 'issuedAt', metrics: { total: { sum: 'n' } } }), [
      { key: 1, count: 2, total: 5 },
      { key: 2, count: 1, total: 0 }
    ]);
    assert.deepEqual((await audits.aggregate({ groupBy: 'id', size: 2 })).map(b => b.key), ['x', 'y']);
    assert.deepEqual((await audits.aggregate({ where: { issuedAt: 2 }, groupBy: 'id' })).map(b => b.key), ['z']);
  });

  test('fields build the es mapping, indexed only marks the sql backends', () => {
    assert.deepEqual(ArkimeDb.esProperties({
      creator: { type: 'keyword', indexed: true },
      integrations: { type: 'keyword', index: false },
      'fields.from': 'keyword',
      'fields.type': 'keyword'
    }), {
      creator: { type: 'keyword' },
      integrations: { type: 'keyword', index: false },
      fields: { properties: { from: { type: 'keyword' }, type: { type: 'keyword' } } }
    });
    assert.deepEqual(ArkimeDb.indexedFields({ fields: { a: 'keyword', b: { type: 'long', indexed: true } } }), ['b']);
    assert.deepEqual(ArkimeDb.sortIndexedFields({ fields: { a: { type: 'keyword', indexed: 'sort' }, b: { type: 'long', indexed: true }, c: { type: 'long', indexed: 'sort' } } }), ['c']);
    assert.deepEqual(ArkimeDb.wildcardIndexedFields({ fields: { a: { type: 'keyword', indexed: 'wildcard' }, b: { type: 'keyword', indexed: true } } }), ['a']);
    assert.deepEqual(ArkimeDb.esProperties({ c: { type: 'long', indexed: 'sort' }, d: { type: 'keyword', indexed: 'wildcard' } }), { c: { type: 'long' }, d: { type: 'keyword' } });
    assert.throws(() => ArkimeDb.indexedFields({ fields: { id: { type: 'keyword', indexed: true } } }), /always indexed/);
    assert.throws(() => ArkimeDb.indexedFields({ fields: { 'bad name': { type: 'keyword', indexed: true } } }), /Invalid db field name/);
  });

  test('sqlite indexed fields are generated columns that queries use the index for', async () => {
    const conn = ArkimeUtil.dbConnect(`sqlite://${tmp}/indexed.db`);
    conn.db.exec('CREATE TABLE history (id TEXT PRIMARY KEY, json TEXT NOT NULL)');
    conn.db.prepare('INSERT INTO history (id, json) VALUES (?, ?)').run('old', JSON.stringify({ userId: 'bob', issuedAt: 5 }));

    const hcoll = conn.collection('history', { fields: { userId: { type: 'keyword', indexed: true }, issuedAt: { type: 'date', indexed: true }, tags: 'keyword' } });
    const cols = conn.db.prepare('PRAGMA table_xinfo(history)').all().map(c => c.name);
    assert.deepEqual(cols, ['id', 'json', 'f_userId', 'f_issuedAt']);
    await hcoll.put('new', { userId: 'sue', issuedAt: 10 });
    assert.equal(ids(await hcoll.find({ where: { userId: 'bob' } })), 'old');
    assert.equal(order(await hcoll.find({ sort: { issuedAt: 'desc' } })), 'newold');

    // the query find runs must search the index
    const prepare = conn.db.prepare;
    const seen = [];
    conn.db.prepare = function (sql) { seen.push(sql); return prepare.call(this, sql); };
    try {
      await hcoll.find({ where: { userId: 'bob', issuedAt: { $gte: 1 } } });
    } finally {
      conn.db.prepare = prepare;
    }
    const select = seen.find(sql => sql.includes('LIMIT'));
    const plan = conn.db.prepare(`EXPLAIN QUERY PLAN ${select}`).all('bob', 1, -1, 0).map(r => r.detail).join('\n');
    assert.match(plan, /USING INDEX history_f_(userId|issuedAt)/);

    // a second open of the same table adds nothing
    const again = ArkimeUtil.dbConnect(`sqlite://${tmp}/indexed.db`, { basicAuth: 'another:connection' });
    assert.notEqual(again, conn);
    again.collection('history', { fields: { userId: { type: 'keyword', indexed: true }, issuedAt: { type: 'date', indexed: true } } });
    assert.equal(again.db.prepare('PRAGMA table_xinfo(history)').all().length, 4);
  });

  test('sqlite legacyMeta moves older meta keys under the table', async () => {
    const conn = ArkimeUtil.dbConnect(`sqlite://${tmp}/legacymeta.db`);
    conn.db.exec('CREATE TABLE meta (key TEXT PRIMARY KEY, value TEXT NOT NULL)');
    conn.db.prepare('INSERT INTO meta (key, value) VALUES (?, ?)').run('shortcutsVersion', '7');
    const shortcuts = conn.collection('shortcuts', { version: true, sqlite: { legacyMeta: { version: 'shortcutsVersion' } } });
    assert.equal(await shortcuts.getMeta('version'), 7);
    assert.equal(conn.db.prepare("SELECT COUNT(*) AS n FROM meta WHERE key = 'shortcutsVersion'").get().n, 0);
  });

  test('sqlite idColumn keeps older tables keyed by another column', async () => {
    const conn = ArkimeUtil.dbConnect(`sqlite://${tmp}/idcol.db`);
    conn.db.exec('CREATE TABLE users (userId TEXT PRIMARY KEY, json TEXT NOT NULL)');
    conn.db.prepare('INSERT INTO users (userId, json) VALUES (?, ?)').run('bob', JSON.stringify({ userId: 'bob' }));
    const users = conn.collection('users', { sqlite: { idColumn: 'userId' } });
    assert.deepEqual(await users.get('bob'), { userId: 'bob' });
    await users.put('sue', { userId: 'sue' });
    assert.equal((await users.find({ where: { id: { $in: ['bob', 'sue'] } }, sort: { id: 'desc' } })).data.map(h => h.id).join(), 'sue,bob');
    await assert.rejects(users.put('bob', {}, { createOnly: true }), ArkimeDb.ConflictError);
    assert.equal(await users.update('bob', { lastUsed: 1 }), true);
    assert.equal(await users.delete('sue'), true);
  });

  test('ipInCidr matches like an ES ip term and bad cidrs throw', () => {
    assert.equal(ArkimeDb.ipInCidr('10.1.2.3', '10.0.0.0/8'), true);
    assert.equal(ArkimeDb.ipInCidr('10.1.2.3', '10.1.2.3'), true);
    assert.equal(ArkimeDb.ipInCidr('11.0.0.1', '10.0.0.0/8'), false);
    assert.equal(ArkimeDb.ipInCidr('2001:db8::5', '2001:db8::/32'), true);
    assert.equal(ArkimeDb.ipInCidr('not an ip', '10.0.0.0/8'), false);
    for (const bad of ['10.0.0.0/33', 'nope', '10.0.0.0/8/1', '::/129']) {
      assert.throws(() => ArkimeDb.condOps({ $cidr: bad }), /Invalid db where \$cidr/, bad);
    }
    assert.deepEqual(ArkimeDb.pathValues({ a: [{ b: 1 }, { b: [2, null] }, { c: 3 }], d: null }, 'a.b'), [1, 2]);
  });

  test('es find takes from and size as query strings', async () => {
    const calls = [];
    const client = { search: async (p) => { calls.push(p); return { body: { hits: { total: 300, hits: [] } } }; } };
    const pages = ArkimeDb.connect('http://127.0.0.1:1', { client, prefix: 'pages_' }).collection('items');
    await pages.find({ from: '100', size: '50' });
    await pages.find({ from: { x: 1 }, size: '10' });
    assert.deepEqual(calls.map(p => [p.scroll, p.body.from, p.body.size]), [[undefined, 100, 50], [undefined, 0, 10]]);
  });

  test('postgres verifies remote servers like OpenSearch/Elasticsearch', async () => {
    const PGConnection = cjsRequire('../common/arkimeDb.pg.js');
    const ssl = async (url, options = {}) => {
      const c = new PGConnection(url, options);
      await c.close();
      return c.pool.options.ssl;
    };
    assert.deepEqual(await ssl('postgres://u@db.example.com/x'), { rejectUnauthorized: true });
    assert.deepEqual(await ssl('postgresql://u@10.1.2.3/x'), { rejectUnauthorized: true });
    // --insecure still requires TLS
    assert.deepEqual(await ssl('postgres://u@db.example.com/x', { insecure: true }), { rejectUnauthorized: false });
    // ssl settings in the url win, loopback and unix sockets are left alone
    for (const url of ['postgres://u@db.example.com/x?sslmode=disable', 'postgres://u@127.0.0.1/x', 'postgres://u@localhost:5432/x', 'postgres://u@[::1]/x', 'postgres://u@/x?host=/tmp']) {
      assert.equal(await ssl(url), undefined, url);
    }
  });

  test('Postgres admin queries list and cancel this db\'s running queries', { skip: !process.env.ARKIME_TEST_PG_URL }, async () => {
    const conn = ArkimeUtil.dbConnect(process.env.ARKIME_TEST_PG_URL, { prefix: `arkimedb_admin_${run}_` });
    assert.equal(conn.adminName, 'PG');
    assert.equal(conn.withPrefix('other_').adminKey, conn.adminKey, 'another prefix on the same url is the same db');
    const sleeper = conn.pool.query('SELECT pg_sleep(30)').then(() => 'finished', err => err.message);
    let running;
    for (let i = 0; i < 50 && !running; i++) {
      await new Promise(resolve => setTimeout(resolve, 100));
      running = (await conn.adminQueries()).find(q => q.query.includes('pg_sleep(30)'));
    }
    assert.ok(running, 'the sleeping query is listed');
    assert.equal(running.app, 'arkime');
    assert.match(running.id, /^\d+$/);
    assert.equal(await conn.adminKillQuery('not a pid'), false);
    assert.equal(await conn.adminKillQuery('9999999999'), false, 'a pid past int4 is not found, not an error');
    assert.equal(await conn.adminKillQuery(running.id), true);
    assert.match(await sleeper, /cancel/i);

    // An idle in transaction connection has no query to cancel, so it is ended
    const client = new conn.pool.Client(conn.pool.options);
    client.on('error', () => {});
    await client.connect();
    await client.query('BEGIN');
    const pid = String((await client.query('SELECT pg_backend_pid() AS pid')).rows[0].pid);
    assert.equal((await conn.adminQueries()).find(q => q.id === pid)?.state, 'idle in transaction');
    assert.equal(await conn.adminKillQuery(pid), true);
    await assert.rejects(client.query('SELECT 1'));
    await client.end().catch(() => {});
    assert.ok(!(await conn.adminQueries()).some(q => q.id === pid), 'the connection is gone');
  });

  test('Postgres admin tables list and vacuum this db\'s tables', { skip: !process.env.ARKIME_TEST_PG_URL }, async () => {
    const prefix = `arkimedb_admintables_${run}_`;
    const conn = ArkimeUtil.dbConnect(process.env.ARKIME_TEST_PG_URL, { prefix });
    const coll = conn.collection('things');
    await coll.put('a', { n: 1 });
    const tables = await conn.adminTables();
    const mine = tables.find(t => t.table === `${prefix}things`);
    assert.ok(mine, 'the collection table is listed');
    assert.ok(mine.tableBytes > 0);
    // Cached is only filled when the optional pg_buffercache extension is installed
    assert.ok(mine.cached === null || mine.cached >= 0);
    assert.equal(mine.lastVacuum, null);
    assert.equal(await conn.adminTableAction(mine.id, 'vacuum'), true);
    // The vacuum is only started
    let vacuumed;
    for (let i = 0; i < 50 && !vacuumed; i++) {
      await new Promise(resolve => setTimeout(resolve, 100));
      vacuumed = (await conn.adminTables()).find(t => t.id === mine.id).lastVacuum;
    }
    assert.ok(vacuumed, 'the vacuum ran');
    assert.equal(await conn.adminTableAction(mine.id, 'drop'), false, 'Postgres tables can only be vacuumed');
    assert.equal(await conn.adminTableAction(JSON.stringify(['public', 'no such table']), 'vacuum'), false);
    assert.equal(await conn.adminTableAction('not json', 'vacuum'), false);
    await conn.pool.query(`DROP TABLE IF EXISTS "${prefix}things"`);
  });

  test('sql backends report their server version for health', async () => {
    const sqlite = ArkimeUtil.dbConnect(`sqlite://${tmp}/version.db`);
    assert.equal(sqlite.dbName, 'SQLite');
    assert.match(await sqlite.serverVersion(), /^\d+\.\d+/);
    if (!process.env.ARKIME_TEST_PG_URL) { return; }
    const pg = ArkimeUtil.dbConnect(process.env.ARKIME_TEST_PG_URL);
    assert.equal(pg.dbName, 'Postgres');
    assert.match(await pg.serverVersion(), /^\d+(\.\d+)?$/);
  });

  test('sqlite adminStats counts the rows and bytes of each table', async () => {
    const url = `sqlite://${tmp}/adminstats.db`;
    const conn = ArkimeUtil.dbConnect(url, { prefix: 'st_', cluster: true });
    const users = ArkimeUtil.dbConnect(url);
    const mem = ArkimeUtil.dbConnect('sqlite://:memory:');
    try {
      const big = conn.collection('big', { fields: { n: { type: 'integer', indexed: true } } });
      for (let i = 0; i < 300; i++) { await big.put(`id${i}`, { n: i, text: 'x'.repeat(i * 40) }); }
      conn.collection('empty');

      const { storage, database, tables, tablesAt } = await conn.adminStats();
      const byName = Object.fromEntries(tables.map(t => [t.name, t]));
      assert.equal(tables[0].name, 'st_big', 'biggest first');
      assert.equal(byName.st_big.rows, 300, 'rows with overflow pages are counted once');
      assert.ok(byName.st_big.tableBytes > 300 * 150 * 40 * 0.9 && byName.st_big.indexBytes > 0);
      assert.equal(byName.st_empty.rows, 0);
      assert.equal(storage.bytes, database.pages * database.pageSize);
      assert.ok(storage.wal > 0 && storage.diskTotal > storage.diskFree && storage.unused === 0);
      assert.equal(storage.file, path.join(tmp, 'adminstats.db'));
      assert.equal(database.journalMode, 'wal');
      assert.ok(Math.abs(database.modified - Date.now()) < 60000);

      // a count is reused, the file's size isn't
      await big.put('more', { n: 1 });
      const again = await conn.adminStats();
      assert.equal(again.tablesAt, tablesAt);
      assert.equal(again.tables, tables);

      assert.equal(users.adminKey, conn.adminKey, 'the same file is one db');
      assert.notEqual(mem.adminKey, conn.adminKey);
      await mem.collection('m').put('a', { b: 1 });
      const memStats = await mem.adminStats();
      assert.equal(memStats.tables.find(t => t.name === 'm').rows, 1);
      assert.equal(memStats.storage.file, undefined);
    } finally {
      await Promise.all([conn.close(), users.close(), mem.close()]);
    }
  });

  test('unknown schemes throw', () => {
    assert.throws(() => ArkimeUtil.dbConnect('nope://x'), /Unknown db url scheme 'nope'/);
    assert.throws(() => ArkimeUtil.dbConnect('lmdb:///tmp/x'), /no longer supported/);
    assert.throws(() => ArkimeUtil.dbConnect('redis://localhost:6379/0'), /no longer supported/);
  });

  after(async () => {
    await ArkimeDb.closeAll();
    fs.rmSync(tmp, { recursive: true, force: true });
  });
});

describe('es.create.version with a plain index', () => {
  // a client where the plain index is there until it is deleted
  const fake = ({ failures, aliasErrors = 0 }) => {
    const calls = [];
    let plain = true;
    const indices = {
      create: async () => { calls.push('create'); },
      putMapping: async () => { calls.push('putMapping'); },
      existsAlias: async () => ({ body: false }),
      exists: async () => ({ body: plain }),
      delete: async () => { calls.push('delete'); plain = false; },
      putAlias: async () => {
        calls.push('putAlias');
        if (aliasErrors-- > 0) { plain = true; throw new Error('an index exists with the same name as the alias'); }
      }
    };
    const client = { indices, reindex: async () => { calls.push('reindex'); return { body: { failures } }; } };
    const coll = new ESConnection(undefined, { client, prefix: 'u_' }).collection('things', { fields: { a: 'keyword' }, es: { create: { version: 'v1' } } });
    return { calls, coll };
  };
  const quiet = async (fn) => {
    const log = console.log;
    console.log = () => {};
    try { return await fn(); } finally { console.log = log; }
  };

  test('is reindexed, deleted, then aliased', async () => {
    const { calls, coll } = fake({ failures: [] });
    await quiet(() => coll.init());
    assert.deepEqual(calls, ['create', 'putMapping', 'reindex', 'delete', 'putAlias']);
  });

  test('is left in place when a doc fails to move', async () => {
    const { calls, coll } = fake({ failures: [{ id: 'a' }] });
    await assert.rejects(quiet(() => coll.init()), /left in place/);
    assert.ok(!calls.includes('delete') && !calls.includes('putAlias'));
  });

  test('is moved again when a write remakes it before the alias', async () => {
    const { calls, coll } = fake({ failures: [], aliasErrors: 1 });
    await quiet(() => coll.init());
    assert.deepEqual(calls.slice(2), ['reindex', 'delete', 'putAlias', 'reindex', 'delete', 'putAlias']);
  });
});
