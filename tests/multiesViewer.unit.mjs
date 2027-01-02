/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests for multies reaching clusters through their viewers, multiESNodes type:viewer and multiESEndpoint.
Run with `npm run test:unit`.

These run the real viewer/multies.js in front of two real viewers, each with its sessions in an arkstore and its
cluster db in SQLite, what a node nothing else can read the dbs of has. Skipped when arkstore.node isn't built.
*/
import { test, describe, before, after } from 'node:test';
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import dgram from 'node:dgram';
import fs from 'node:fs';
import http from 'node:http';
import http2 from 'node:http2';
import { createRequire } from 'node:module';
import net from 'node:net';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const cjsRequire = createRequire(import.meta.url);
const VIEWER = path.join(path.dirname(fileURLToPath(import.meta.url)), '..', 'viewer');
const built = fs.existsSync(new URL('../arkstore/arkstore.node', import.meta.url));
const Auth = cjsRequire('../common/auth.js');
const ArkimeDb = cjsRequire('../common/arkimeDb.js');
const MultiesViewer = cjsRequire('../viewer/multiesViewer.js');
const DbESImpl = cjsRequire('../viewer/db.es.js');
const DetectionWriter = cjsRequire('../viewer/detectionWriter.js');

const T = Date.UTC(2026, 11, 21);
const SECRETS = { one: 'secretMARK1', two: 'secretMARK2' };
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'multies-viewer-unit-'));
const started = [];

function freePort () {
  const server = http.createServer();
  return new Promise((resolve) => server.listen(0, '127.0.0.1', () => {
    const { port } = server.address();
    server.close(() => resolve(port));
  }));
}

// Runs a viewer app, resolves once it listens or has exited
async function run (script, section, lines, ...args) {
  const p = { out: '' };
  const ini = path.join(tmp, `${section}.ini`);
  fs.writeFileSync(ini, ['[default]', ...lines, ''].join('\n'));
  p.child = spawn(process.execPath, [path.resolve(VIEWER, script), '-c', ini, '-n', section, ...args], { cwd: VIEWER, stdio: ['ignore', 'pipe', 'pipe'] });
  started.push(p);
  p.child.stdout.on('data', (d) => { p.out += d; });
  p.child.stderr.on('data', (d) => { p.out += d; });
  const exited = new Promise((resolve) => p.child.once('exit', resolve));
  p.stop = () => { p.child.kill('SIGKILL'); return exited; };
  const start = Date.now();
  while (!p.out.includes('listening on') && p.child.exitCode === null) {
    if (Date.now() - start > 30000) { throw new Error(`${script} did not start:\n${p.out}`); }
    await new Promise((resolve) => setTimeout(resolve, 50));
  }
  return p;
}

// Runs one that has to listen. The other test files take ports too, so when its free one is gone by then it gets another
async function listen (script, section, lines, ...args) {
  for (let tries = 0; ; tries++) {
    const port = await freePort();
    const p = await run(script, section, lines(port), ...args);
    if (p.child.exitCode === null) { return Object.assign(p, { port }); }
    if (tries === 5 || !p.out.includes("couldn't listen on host")) { assert.fail(`${script} -n ${section} did not start:\n${p.out}`); }
  }
}

async function until (check) {
  const start = Date.now();
  while (!check() && Date.now() - start < 10000) { await new Promise((resolve) => setTimeout(resolve, 50)); }
}

const nodeLines = (site, port, basePath) => [
  `dbUrl=sqlite://${tmp}/${site}.db`, `usersDbUrl=sqlite://${tmp}/${site}-users.db`, `sessionsDbUrl=arkstore://${tmp}/${site}`,
  'authMode=digest', `viewPort=${port}`, 'viewHost=127.0.0.1', `webBasePath=${basePath}`, 'arkstoreExpireDays=-1', 'arkstoreRefreshInterval=0', `pcapDir=${tmp}`
];

// The sessions and files a node's capture would have written
async function fill (site, sessions, fields = {}) {
  const Sessions = ArkimeDb.sessionsImpl('arkstore:///x');
  const s = new Sessions({ sessionsDbUrl: `arkstore://${tmp}/${site}`, prefix: 'arkime_', fieldsMap: () => ({}), EsQuery: cjsRequire('../common/esQuery.js') });
  await s.writeSessions(sessions.map(([id, hour, protocol, fileId]) => ({
    index: 'arkime_sessions3-261221', _id: `261221-${id}`, firstPacket: T + hour * 3600000, lastPacket: T + hour * 3600000, node: `node${site}`, protocol, fileId: [fileId], 'network.bytes': hour * 100
  })), { refresh: true });
  await s.close();
  const conn = ArkimeDb.connect(`sqlite://${tmp}/${site}.db`, { prefix: 'arkime_', cluster: true });
  for (const exp in fields) { await conn.collection('fields').put(exp, fields[exp]); }
  await conn.collection('files').put(`node${site}-1`, { node: `node${site}`, num: 1, name: `/pcap/${site}-a.pcap`, first: 1 });
  await conn.collection('files').put(`node${site}-2`, { node: `node${site}`, num: 2, name: '/pcap/both.pcap', first: 2 });
  await conn.close();
}

const SESSIONS = '/MULTIPREFIX_sessions3-*';
const DASHBOARDS = fileURLToPath(new URL('../release/dashboards', import.meta.url));
const TOTAL = 'rest_total_hits_as_int=true';

describe('multies through viewers', { skip: !built && 'arkstore.node not built' }, () => {
  const url = {};
  let one, multies;

  before(async () => {
    await fill('one', [['a', 1, ['tcp', 'http'], 1], ['b', 3, ['udp', 'dns'], 2]]);
    await fill('two', [['c', 2, ['tcp', 'tls'], 1], ['d', 4, ['tcp', 'http'], 1], ['e', 5, ['udp'], 2]]);
    let two;
    [one, two] = await Promise.all([
      listen('viewer.js', 'one', port => [...nodeLines('one', port, '/'), 'multiESEndpoint=true', `serverSecret=${SECRETS.one}`, 'passwordSecret=notthisone']),
      listen('viewer.js', 'two', port => [...nodeLines('two', port, '/arkime/'), 'multiESEndpoint=true', `passwordSecret=${SECRETS.two}`])
    ]);
    url.one = `http://127.0.0.1:${one.port}`;
    url.two = `http://127.0.0.1:${two.port}/arkime`;
    // one's secret from its [remote-clusters] entry, two's from its own
    multies = await listen('multies.js', 'multi', port => [
      'multiES=true', 'multiESHost=127.0.0.1', `multiESPort=${port}`,
      `multiESNodes=${url.one},name:siteOne,type:viewer;${url.two}/, name:siteTwo, type:viewer, serverSecret:${SECRETS.two}`,
      '[remote-clusters]', `siteOne=url:${url.one};serverSecret:${SECRETS.one};name:Site One`
    ], '--debug');
    url.multies = `http://127.0.0.1:${multies.port}`;
  });

  after(async () => {
    await Promise.all(started.map(p => p.stop()));
    fs.rmSync(tmp, { recursive: true, force: true });
  });

  const call = async (method, urlPath, body) => {
    const res = await fetch(`${url.multies}${urlPath}`, {
      method,
      headers: { 'content-type': 'application/json' },
      body: body === undefined || typeof body === 'string' ? body : JSON.stringify(body),
      signal: AbortSignal.timeout(10000)
    });
    return res.json();
  };
  const search = (body, index = SESSIONS) => call('POST', `${index}/_search?${TOTAL}`, body);
  const protocols = { size: 0, query: { match_all: {} }, aggregations: { p: { terms: { field: 'protocol', size: 10 } } } };
  const buckets = (r) => Object.fromEntries(r.aggregations.p.buckets.map(b => [b.key, b.doc_count]));

  test('a search has both clusters\' sessions in order, each with its cluster', async () => {
    const r = await search({ size: 4, query: { match_all: {} }, sort: [{ firstPacket: { order: 'desc' } }], _source: ['node'] });
    assert.equal(r.hits.total, 5);
    assert.deepEqual(r.hits.hits.map(h => [h._id, h.cluster, h._source.node]), [
      ['261221-e', 'siteTwo', 'nodetwo'], ['261221-d', 'siteTwo', 'nodetwo'], ['261221-b', 'siteOne', 'nodeone'], ['261221-c', 'siteTwo', 'nodetwo']
    ]);
    // the viewer's own prefix never gets out
    assert.deepEqual([...new Set(r.hits.hits.map(h => h._index))], ['MULTIPREFIX_sessions3-261221']);
  });

  test('aggregations are merged, and cluster= asks just that one', async () => {
    assert.deepEqual(buckets(await search(protocols)), { tcp: 3, http: 2, udp: 2, dns: 1, tls: 1 });
    assert.deepEqual(buckets(await search({ ...protocols, cluster: 'siteOne' })), { tcp: 1, http: 1, udp: 1, dns: 1 });
  });

  test('msearch', async () => {
    const lines = ['http', 'dns'].map(p => `${JSON.stringify({ index: 'MULTIPREFIX_sessions3-*' })}\n${JSON.stringify({ size: 0, query: { term: { protocol: p } } })}\n`);
    const r = await call('POST', `/_msearch?${TOTAL}`, lines.join(''));
    assert.deepEqual(r.responses.map(x => x.hits.total), [2, 1]);
  });

  test('count, the index list and one session', async () => {
    assert.equal((await call('GET', `${SESSIONS}/_count`)).count, 5);
    assert.deepEqual(Object.keys(await call('GET', `${SESSIONS}/_alias`)), ['MULTIPREFIX_sessions3-261221']);
    const d = await call('GET', '/MULTIPREFIX_sessions3-261221/_doc/261221-d');
    assert.deepEqual([d.found, d._index, d._source.node, d._source.cluster], [true, 'MULTIPREFIX_sessions3-261221', 'nodetwo', 'siteTwo']);
    assert.equal((await call('GET', '/MULTIPREFIX_sessions3-261221/_doc/261221-nope')).found, false);
  });

  test('the multi viewer\'s queryExtraIndices are not asked for', async () => {
    const index = `/partial-MULTIPREFIX_sessions3-*,${SESSIONS.slice(1)},zeek-*`;
    assert.equal((await search({ size: 0, query: { match_all: {} } }, index)).hits.total, 5);
    assert.equal((await call('GET', `${index}/_count`)).count, 5);
    assert.deepEqual(Object.keys(await call('GET', `${index}/_alias`)), ['MULTIPREFIX_sessions3-261221']);
  });

  test('a deeply nested query', async () => {
    let query = { term: { protocol: 'http' } };
    for (let i = 0; i < 40; i++) { query = { bool: i % 2 ? { filter: [query] } : { should: [query] } }; }
    assert.equal((await search({ size: 0, query })).hits.total, 2);
  });

  test('a tag is added to the session in its cluster', async () => {
    const script = { source: DbESImpl.SESSION_SCRIPTS.addTagsToSession, lang: 'painless', params: { tags: ['seen'] } };
    await call('POST', '/MULTIPREFIX_sessions3-261221/_update/261221-c?cluster=siteTwo', { script });
    const r = await search({ size: 5, query: { term: { tags: 'seen' } } });
    assert.deepEqual(r.hits.hits.map(h => [h._id, h.cluster]), [['261221-c', 'siteTwo']]);
  });

  test('file== finds each cluster\'s own files', async () => {
    const byFile = async (fileand) => (await search({ size: 5, sort: [{ firstPacket: { order: 'asc' } }], query: { bool: { filter: [{ fileand }] } } })).hits.hits.map(h => h._id);
    assert.deepEqual(await byFile('/pcap/one-a.pcap'), ['261221-a']);
    assert.deepEqual(await byFile('*both.pcap'), ['261221-b', '261221-e']);
    assert.deepEqual(await byFile('/pcap/none.pcap'), []);
  });

  test('the cluster db: files from both, a hunt in one', async () => {
    const files = await search({ size: 10, query: { match_all: {} } }, '/MULTIPREFIX_files');
    assert.equal(files.hits.total, 4);
    assert.deepEqual([...new Set(files.hits.hits.map(h => h.cluster))].sort(), ['siteOne', 'siteTwo']);

    const { _id } = await call('POST', '/MULTIPREFIX_hunts/_doc?cluster=siteTwo', { name: 'h1', size: 50, search: 'x', searchType: 'ascii', type: 'raw', status: 'queued', userId: 'admin', query: { startTime: 1, stopTime: 2 } });
    const hunts = await search({ query: { match_all: {} } }, '/MULTIPREFIX_hunts');
    assert.deepEqual(hunts.hits.hits.map(h => [h._id, h._source.name, h.cluster]), [[_id, 'h1', 'siteTwo']]);
    assert.equal((await call('DELETE', `/MULTIPREFIX_hunts/_doc/${_id}?cluster=siteTwo`)).result, 'deleted');
  });

  test('health without any OpenSearch/Elasticsearch', async () => {
    const health = await call('GET', '/_cluster/health');
    assert.deepEqual([health.status, health.number_of_nodes], ['green', 2]);
    assert.ok((await call('GET', '/')).version.number);
  });

  // The endpoint itself, on siteOne
  const EMPTY = { index: 'MULTIPREFIX_sessions3-*', query: { size: 0 } };
  const text = (body) => typeof body === 'string' ? body : JSON.stringify(body);
  const token = (urlPath, body = EMPTY, { user = 'multies:', secret = SECRETS.one, date = Date.now(), method = 'POST', bodyHash = Auth.bodyHash(text(body)) } = {}) =>
    ({ 'x-arkime-auth': Auth.obj2auth({ date, user, node: 'siteOne', path: urlPath, method, bodyHash }, secret) });
  const direct = async (urlPath, headers, body = EMPTY) => {
    const res = await fetch(`${url.one}${urlPath}`, { method: 'POST', headers: { 'content-type': 'application/json', ...headers }, body: text(body), signal: AbortSignal.timeout(10000) });
    return { status: res.status, body: await res.json().catch(() => undefined) };
  };
  const SEARCH = '/api/multies/sessions/search';
  const ask = (op, body) => direct(`/api/multies/${op}`, token(`/api/multies/${op}`, body), body);

  test('only multies\' own token gets in', async () => {
    assert.equal((await direct(SEARCH, token(SEARCH))).body.hits.total, 2);
    const refused = {
      'no token': {},
      'another secret': token(SEARCH, EMPTY, { secret: SECRETS.two }),
      'the passwordSecret when there is a serverSecret': token(SEARCH, EMPTY, { secret: 'notthisone' }),
      'a user\'s': token(SEARCH, EMPTY, { user: 'admin' }),
      'one for another path': token('/api/multies/ping'),
      'an old one': token(SEARCH, EMPTY, { date: Date.now() - 5 * 60 * 1000 }),
      'one for a GET': token(SEARCH, EMPTY, { method: 'GET' }),
      'one for another body': token(SEARCH, { index: 'MULTIPREFIX_sessions3-*', query: { size: 1 } }),
      'one that doesn\'t say its body': token(SEARCH, EMPTY, { bodyHash: null }),
      'one for a body that isn\'t sent as json': { ...token(SEARCH), 'content-type': 'text/plain' }
    };
    for (const [what, headers] of Object.entries(refused)) {
      assert.equal((await direct(SEARCH, headers)).status, 401, what);
    }
    assert.equal((await direct('/API/Multies/sessions/search', {})).status, 401);
    // anyone can send these, so only debug logs them
    assert.doesNotMatch(one.out, /multies request refused/);
  });

  test('a body that can\'t be parsed gets a json error', async () => {
    const deep = await ask('sessions/search', `${'['.repeat(1001)}${']'.repeat(1001)}`);
    assert.equal(deep.status, 400);
    assert.match(deep.body.error, /nested deeper than 1000/);
    const bad = await ask('sessions/search', '{');
    assert.ok(bad.status >= 400 && bad.status < 500, String(bad.status));
    assert.ok(bad.body.error);
  });

  test('its token is good for nothing else', async () => {
    const r = await direct('/api/sessions/addtags', token('/api/sessions/addtags', { tags: 'x', ids: '261221-a' }), { tags: 'x', ids: '261221-a' });
    assert.ok(r.status === 401 || r.status === 403, String(r.status));
  });

  test('a body is read only with the token, and can be larger than a viewer\'s other ones', async () => {
    const large = JSON.stringify({ index: 'MULTIPREFIX_sessions3-*', query: { size: 0, query: { terms: { protocol: ['http', ...Array.from({ length: 40000 }, (_, i) => `none${i}`.padEnd(32, 'x'))] } } } });
    assert.ok(large.length > 1024 * 1024);
    assert.equal((await direct(SEARCH, {}, large)).status, 401);
    const r = await ask('sessions/search', large);
    assert.equal(r.status, 200, JSON.stringify(r.body));
    assert.equal(r.body.hits.total, 1);
  });

  test('nothing but sessions indices and the cluster db collections', async () => {
    for (const index of ['MULTIPREFIX_users', 'users', 'MULTIPREFIX_sessions3-*,MULTIPREFIX_users', '*', 'MULTIPREFIX_*', 'arkime_sessions3-*', undefined, ['MULTIPREFIX_sessions3-*']]) {
      assert.equal((await ask('sessions/search', { index, query: { size: 0 } })).status, 400, String(index));
    }
    const cluster = async (op, body) => (await ask(`cluster/${op}`, body)).status;
    assert.equal(await cluster('search', { collection: 'files' }), 200);
    for (const collection of ['users', 'lookups', 'views', 'sequence', 'configs', 'constructor', undefined]) { assert.equal(await cluster('search', { collection }), 400, String(collection)); }
    assert.equal(await cluster('drop', { collection: 'files' }), 400);
    const unknown = '/api/multies/sessions/constructor';
    assert.equal((await direct(unknown, token(unknown))).status, 400);
  });

  test('a search is only what a multi viewer makes', async () => {
    const refused = {
      'a script field': { script_fields: { x: { script: { source: '1' } } } },
      'a runtime field': { runtime_mappings: { x: { type: 'long' } } },
      'a suggester': { suggest: {} },
      'a timeout that isn\'t one': { timeout: { a: 1 } },
      'a scroll slice': { slice: { id: 0, max: 2 } },
      'its own script': { query: { script: { script: { source: 'true' } } } },
      'a stored script': { query: { script: { script: { id: 'x' } } } },
      'a script inside a bool': { query: { bool: { must_not: [{ bool: { filter: { script: { script: { source: 'true' } } } } }] } } },
      'an aggregation\'s script': { aggs: { x: { terms: { script: { source: '1' } } } } },
      'a scripted metric': { aggs: { x: { scripted_metric: {} } } },
      'top hits': { aggs: { x: { terms: { field: 'node' }, aggs: { y: { top_hits: {} } } } } },
      'every index\'s docs': { aggs: { x: { global: {} } } },
      'a script sort': { sort: [{ _script: { script: { source: '1' } } }] },
      'a terms lookup in the users': { query: { terms: { node: { index: 'arkime_users', id: 'admin', path: 'passStore' } } } },
      'a terms lookup in the prefixed users': { query: { terms: { node: { index: 'MULTIPREFIX_users', id: 'admin', path: 'passStore' } } } },
      'a lookup of who can use a shortcut': { query: { terms: { node: { index: 'MULTIPREFIX_lookups', id: 'x', path: 'userId' } } } },
      'another index\'s doc': { query: { more_like_this: { like: [{ _index: 'arkime_users', _id: 'admin' }] } } },
      'a query string': { query: { query_string: { query: '*' } } },
      'two clauses in one': { query: { match_all: {}, script: {} } }
    };
    for (const [what, query] of Object.entries(refused)) {
      const r = await ask('sessions/search', { index: 'MULTIPREFIX_sessions3-*', query: { size: 0, ...query } });
      assert.equal(r.status, 400, what);
      assert.match(r.body.error, /^Not allowed from multies/, what);
    }
    assert.equal((await ask('sessions/search', { index: 'MULTIPREFIX_sessions3-*', query: { size: 0, timeout: '300s', terminate_after: 1000, query: { match_all: {} } } })).status, 200);
  });

  test('a session\'s tags are all that can be changed', async () => {
    const script = { source: DbESImpl.SESSION_SCRIPTS.addTagsToSession, lang: 'painless', params: { tags: ['no'] } };
    const base = { index: 'MULTIPREFIX_sessions3-261221', id: '261221-a' };
    const refused = {
      'its own script': { doc: { script: { ...script, source: 'ctx._source.node = "x"' } } },
      'more after a known script': { doc: { script: { ...script, source: `${script.source} ctx._source.node = "x";` } } },
      'another script language': { doc: { script: { ...script, lang: 'expression' } } },
      'other params': { doc: { script: { ...script, params: { tags: ['no'], x: 1 } } } },
      'tags that aren\'t strings': { doc: { script: { ...script, params: { tags: [{}] } } } },
      'a new doc': { doc: { script, upsert: { node: 'x' } } },
      'the doc itself': { doc: { doc: { node: 'x' } } },
      'nothing': { doc: undefined },
      'every index': { index: 'MULTIPREFIX_sessions3-*', doc: { script } },
      'another index': { index: 'MULTIPREFIX_files', doc: { script } },
      'the hunt script': { doc: { script: { source: DbESImpl.SESSION_SCRIPTS.addHuntToSession ?? 'x', params: {} } } }
    };
    for (const [what, change] of Object.entries(refused)) { assert.equal((await ask('sessions/update', { ...base, ...change })).status, 400, what); }
    assert.equal((await search({ size: 0, query: { term: { tags: 'no' } } })).hits.total, 0);
    // another version may indent its scripts differently
    assert.equal((await ask('sessions/update', { ...base, doc: { script: { ...script, source: `  ${script.source.replace(/\n/g, '\n   ')}`, params: { tags: ['yes'] } } } })).status, 200);
    assert.equal((await search({ size: 0, query: { term: { tags: 'yes' } } })).hits.total, 1);
  });

  test('the cluster db is mostly read only', async () => {
    // as HuntAPIs.createHunt makes one
    const detection = DetectionWriter.parseSettings({ enabled: true, name: 'd', severity: 'high', cve: 'CVE-2020-1,CVE-2020-2' });
    const hunt = {
      name: 'h', size: 50, search: 'x', searchType: 'ascii', type: 'raw', src: true, dst: 'true', totalSessions: 3, created: 1, status: 'queued', userId: 'admin',
      matchedSessions: 0, searchedSessions: 0, query: { expression: 'port == 80', startTime: 1, stopTime: 2 }, description: '', roles: ['arkimeUser'], users: ['sue'],
      live: true, interval: 5, detection, notifier: 'a,b'
    };
    const entry = { userId: 'admin', api: 'sessions', method: 'GET', timestamp: 1 };
    const cluster = async (op, collection, body, docId) => (await ask(`cluster/${op}`, { collection, id: docId, body: body && JSON.stringify(body) })).status;

    for (const collection of ['files', 'fields', 'stats', 'dstats', 'queries', 'sequence', 'users', 'detections', 'history']) {
      assert.equal(await cluster('index', collection, { name: '/etc/passwd' }), 400, `index ${collection}`);
      if (collection !== 'detections') { assert.equal(await cluster('update', collection, { doc: { name: '/etc/passwd' } }, 'nodeone-1'), 400, `update ${collection}`); }
      if (collection !== 'history') { assert.equal(await cluster('delete', collection, undefined, 'nodeone-1'), 400, `delete ${collection}`); }
    }
    const files = await search({ size: 10, query: { match_all: {} } }, '/MULTIPREFIX_files');
    assert.ok(files.hits.hits.every(h => h._source.name.startsWith('/pcap/')));
    assert.equal(files.hits.total, 4);

    assert.equal(await cluster('index', 'hunts', hunt, 'replaces'), 400);
    for (const change of [{ status: 'running' }, { userId: undefined }, { userId: 'role:superAdmin' }, { query: undefined }, { query: { ...hunt.query, bsq: {} } }, { other: 1 },
      { roles: { a: 1 } }, { roles: [1] }, { users: 'sue' }, { size: '50' }, { size: 0 }, { size: undefined }, { interval: 'zz' }, { interval: 0 }, { search: {} }, { searchType: 'x' }, { type: 1 },
      { src: {} }, { description: 5 }, { notifier: ['a'] }, { live: 'yes' }, { detection: { enabled: 'yes' } }, { detection: { ...detection, other: 1 } },
      { query: { ...hunt.query, startTime: 'now' } }, { query: { ...hunt.query, view: {} } }, { query: { ...hunt.query, expression: ['x'] } }, { query: { startTime: 1 } }]) {
      assert.equal(await cluster('index', 'hunts', { ...hunt, ...change }), 400, JSON.stringify(change));
    }
    const made = await ask('cluster/index', { collection: 'hunts', body: JSON.stringify(hunt) });
    assert.equal(made.status, 200, JSON.stringify(made.body));
    const { data: [{ id }] } = await (async () => {
      const conn = ArkimeDb.connect(`sqlite://${tmp}/one.db`, { prefix: 'arkime_', cluster: true, readOnly: true });
      try { return await conn.collection('hunts').find(); } finally { await conn.close(); }
    })();
    assert.equal(await cluster('update', 'hunts', { doc: { status: 'paused' } }, id), 200);
    for (const doc of [{ status: 'queued', caughtUp: 0 }, { status: 'finished', errors: [{ time: 1, value: 'admin canceled hunt.' }] }, { users: ['sue'] }, { description: 'd', roles: null, detection, interval: 10 }]) {
      assert.equal(await cluster('update', 'hunts', { doc }, id), 200, JSON.stringify(doc));
    }
    for (const doc of [{ userId: 'sue' }, { query: { startTime: 0 } }, { search: 'x' }, { status: 'other' }, { status: 'running' }, { status: null }, { roles: { a: 1 } }, { users: 5 }, { interval: 'zz' }, { errors: 'x' }, { errors: [1] }, { detection: 1 }, { removed: 'x' }]) { assert.equal(await cluster('update', 'hunts', { doc }, id), 400, JSON.stringify(doc)); }
    assert.equal(await cluster('update', 'hunts', { doc: { status: 'paused' } }), 400, 'no id');
    assert.equal(await cluster('delete', 'hunts', undefined, id), 200);

    assert.equal(await cluster('update', 'detections', { doc: { rule: 'x' } }, 'd'), 400);
    assert.equal(await cluster('history', 'history', entry), 200);
    for (const change of [{ userId: undefined }, { api: 1 }, { timestamp: 'now' }]) { assert.equal(await cluster('history', 'history', { ...entry, ...change }), 400, JSON.stringify(change)); }
    assert.equal((await ask('cluster/history', { collection: 'history', body: '{"__proto__":{"a":1}}' })).status, 400);
  });

  test('logs have no secrets', () => {
    assert.match(multies.out, /siteTwo, type:viewer, serverSecret:\*\*\*/);
    for (const p of started) { assert.doesNotMatch(p.out, /MARK/); }
  });

  // Last, siteOne doesn't come back
  test('a viewer that is down leaves the others\' sessions', async () => {
    await one.stop();
    assert.equal((await search({ size: 0, query: { match_all: {} } })).hits.total, 3);
  });
});

describe('multies viewer settings', { skip: !built && 'arkstore.node not built' }, () => {
  after(() => fs.rmSync(tmp, { recursive: true, force: true }));

  const exits = async (script, section, lines, re) => {
    fs.mkdirSync(tmp, { recursive: true });
    const p = await run(script, section, lines);
    await until(() => re.test(p.out));
    await p.stop();
    assert.match(p.out, re);
    assert.doesNotMatch(p.out, /listening on/);
  };
  const multi = (node) => ['multiES=true', 'multiESPort=1', `multiESNodes=${node}`];

  test('what can\'t work or isn\'t safe is refused at startup', async () => {
    await Promise.all([
      exits('viewer.js', 'nosecret', [...nodeLines('nosecret', 1, '/'), 'multiESEndpoint=true'], /ERROR - multiESEndpoint needs serverSecret or passwordSecret/),
      exits('viewer.js', 'multiviewer', ['multiES=true', 'elasticsearch=http://127.0.0.1:1', 'passwordSecret=x', 'multiESEndpoint=true'], /ERROR - multiESEndpoint is for the viewers/),
      exits('multies.js', 'nosecret2', multi('http://127.0.0.1:1,name:a,type:viewer'), /ERROR - multiESNodes cluster 'a' needs its viewer's serverSecret/),
      exits('multies.js', 'both', multi('http://127.0.0.1:1,name:a,type:viewer,serverSecret:x,prefix:arkime'), /ERROR - multiESNodes cluster 'a' can't have prefix with type:viewer/)
    ]);
  });

  test('a viewer that starts after multies is asked right away', async () => {
    fs.mkdirSync(tmp, { recursive: true });
    await fill('late', [['z', 1, ['tcp'], 1]]);
    for (let tries = 0; ; tries++) {
      const port = await freePort();
      const m = await listen('multies.js', 'multilate', mport => ['multiES=true', `multiESPort=${mport}`, `multiESNodes=http://127.0.0.1:${port},name:late,type:viewer,serverSecret:x`]);
      await until(() => /The viewer is down at/.test(m.out));
      assert.match(m.out, /The viewer is down at/);
      const late = await run('viewer.js', 'late', [...nodeLines('late', port, '/'), 'multiESEndpoint=true', 'serverSecret=x']);
      // another test file took the port
      if (late.child.exitCode !== null && tries < 5) { await m.stop(); continue; }
      const res = await fetch(`http://127.0.0.1:${m.port}${SESSIONS}/_search?${TOTAL}`, { method: 'POST', headers: { 'content-type': 'application/json' }, body: '{"size":0,"query":{"match_all":{}}}' });
      assert.equal((await res.json()).hits.total, 1, late.out);
      await Promise.all([late.stop(), m.stop()]);
      return;
    }
  });

  test('off by default, and multies says what is wrong with a viewer', async () => {
    fs.mkdirSync(tmp, { recursive: true });
    const off = await listen('viewer.js', 'off', port => [...nodeLines('off', port, '/'), 'passwordSecret=x']);
    assert.equal((await fetch(`http://127.0.0.1:${off.port}/api/multies/ping`, { method: 'POST' })).status, 404);
    const m = await listen('multies.js', 'multioff', port => ['multiES=true', `multiESPort=${port}`, `multiESNodes=http://127.0.0.1:${off.port},name:a,type:viewer,serverSecret:x`]);
    await until(() => /The viewer is down at/.test(m.out));
    assert.match(m.out, /can't use the viewer of cluster 'a': the viewer answered 404: multiESEndpoint is not set/);
    await Promise.all([off.stop(), m.stop()]);
  });
});

// Two nodes nothing can connect to: each only dials the multi viewer, which has the one users db
describe('multies through packet portals', { skip: !built && 'arkstore.node not built' }, () => {
  const SECRET = 'portalMARK';
  const users = `sqlite://${tmp}/portal-users.db`;
  let multi, multies, p1, syslog;
  const alerts = [];
  const nodes = {};

  const dashboards = fs.readdirSync(DASHBOARDS).filter(f => f.endsWith('.dashboard.json'))
    .map(file => ({ file, widgets: JSON.parse(fs.readFileSync(path.join(DASHBOARDS, file), 'utf8')).data.widgets }));
  // What capture would have defined, each field a dashboard uses
  const field = (exp, type, dbField2) => [exp, { friendlyName: exp, group: 'general', help: exp, type, dbField2 }];
  const widgetsUsed = dashboards.flatMap(d => d.widgets);
  const fields = Object.fromEntries([
    ...widgetsUsed.flatMap(w => [w.field, w.splitField, w.metricAgg === 'cardinality' ? w.metricType : undefined]).filter(Boolean).map(exp => field(exp, 'termfield', `x.${exp}`)),
    ...[...widgetsUsed.filter(w => w.metricAgg !== 'cardinality').map(w => w.metricType), 'session.length'].filter(exp => exp && exp !== 'sessions').map(exp => field(exp, 'integer', `x.${exp}`)),
    field('protocols', 'termfield', 'protocol'), field('bytes', 'integer', 'network.bytes'), field('node', 'termfield', 'node')
  ]);

  const dbUsers = async (fn) => {
    const conn = ArkimeDb.connect(users, { prefix: 'arkime_' });
    try { return await fn(conn); } finally { await conn.close(); ArkimeDb.closeAll(); }
  };
  const node = (site, extra = []) => listen('viewer.js', site, port => [
    ...nodeLines(site, port, '/').filter(l => !l.startsWith('usersDbUrl')), 'usersDbUrl=portal://', `packetPortalConnect=http://${site}:${site}passMARK@127.0.0.1:${multi.port}`,
    'multiESEndpoint=true', `serverSecret=${SECRET}`, 'passwordSecret=x', ...extra
  ]);
  const search = async (body) => (await fetch(`http://127.0.0.1:${multies.port}${SESSIONS}/_search?${TOTAL}`, {
    method: 'POST', headers: { 'content-type': 'application/json' }, body: JSON.stringify(body), signal: AbortSignal.timeout(10000)
  })).json();
  const total = async () => (await search({ size: 0, query: { match_all: {} } })).hits.total;

  const syslogTo = (port) => ({ name: 'Ops', type: 'syslog', fields: [{ name: 'host', value: '127.0.0.1' }, { name: 'port', value: String(port) }, { name: 'protocol', value: 'udp' }, { name: 'tag', value: 'tagMARK' }] });

  before(async () => {
    fs.mkdirSync(tmp, { recursive: true });
    await fill('p1', [['a', 1, ['tcp', 'http'], 1]], fields);
    await fill('p2', [['b', 2, ['udp', 'dns'], 1], ['c', 3, ['tcp'], 1]], fields);
    await dbUsers(conn => conn.collection('users', { fields: { userId: { type: 'keyword', indexed: true }, userName: { type: 'keyword', indexed: true }, lastUsed: { type: 'date', indexed: true } }, sqlite: { idColumn: 'userId' } }).put('sue', {
      userId: 'sue', userName: 'Sue', enabled: true, webEnabled: true, headerAuthEnabled: true, packetSearch: true, roles: ['arkimeUser'], passStore: 'hashMARK', totpSecret: 'totpMARK', settings: {}
    }));
    syslog = dgram.createSocket('udp4');
    syslog.on('message', msg => alerts.push(String(msg)));
    await new Promise(resolve => syslog.bind(0, '127.0.0.1', resolve));
    await dbUsers(async (conn) => {
      await conn.collection('notifiers').put('n1', syslogTo(syslog.address().port));
      await conn.collection('notifiers').put('n2', syslogTo('portMARK'));
    });

    for (let tries = 0; ; tries++) {
      const [viewPort, multiPort] = [await freePort(), await freePort()];
      const lines = [
        'multiES=true', 'multiESHost=127.0.0.1', `multiESPort=${multiPort}`, `viewPort=${viewPort}`, 'viewHost=127.0.0.1', 'webBasePath=/arkime/',
        `elasticsearch=http://127.0.0.1:${multiPort}`, `usersDbUrl=${users}`, 'usersDbPrefix=arkime', `serverSecret=${SECRET}`, 'passwordSecret=x', 'authMode=header', 'userNameHeader=x-user',
        'multiESNodes=portal://p1,name:siteOne;portal://p2,name:siteTwo,type:viewer',
        'packetPortalListen=true', 'packetPortalUsers=true', '[packetportal-nodes]', 'p1=pass:p1passMARK', 'p2=pass:p2passMARK', 'p4=pass:p4passMARK;ip:127.0.0.1', 'p5=pass:p5passMARK;ip:10.9.9.9'
      ];
      multies = Object.assign(await run('multies.js', 'multiportal', lines), { port: multiPort });
      multi = Object.assign(await run('viewer.js', 'multiportal', lines), { port: viewPort });
      if (multies.child.exitCode === null && multi.child.exitCode === null) { break; }
      if (tries === 5) { assert.fail(`did not start:\n${multies.out}\n${multi.out}`); }
      await Promise.all([multies.stop(), multi.stop()]);
    }
    [nodes.p1, nodes.p2] = await Promise.all([node('p1'), node('p2')]);
    p1 = nodes.p1;
    await until(() => /registered inbound portal for node p1/.test(multi.out) && /registered inbound portal for node p2/.test(multi.out));
    // the fields are loaded once the nodes connect, not minutes later
    let known;
    for (let i = 0; i < 50 && !known; i++) {
      await new Promise(resolve => setTimeout(resolve, 100));
      known = !(await summary([{ id: 'w', field: 'protocols', length: 1, metricType: 'sessions' }])).get('w').error;
    }
    assert.ok(known, 'fields are loaded');
  });

  after(async () => {
    await Promise.all(started.map(p => p.stop()));
    syslog?.close();
    fs.rmSync(tmp, { recursive: true, force: true });
  });

  test('a search has the sessions of both nodes', async () => {
    const r = await search({ size: 5, query: { match_all: {} }, sort: [{ firstPacket: { order: 'asc' } }], _source: ['node'] });
    assert.deepEqual(r.hits?.hits.map(h => [h._id, h.cluster]), [['261221-a', 'siteOne'], ['261221-b', 'siteTwo'], ['261221-c', 'siteTwo']], `${JSON.stringify(r)}\n${multies.out}\n${multi.out}\n${p1.out}`);
  });

  test('the multi viewer lists them for its user', async () => {
    const res = await fetch(`http://127.0.0.1:${multi.port}/arkime/api/sessions?date=-1&fields=node`, { headers: { 'x-user': 'sue' }, signal: AbortSignal.timeout(10000) });
    const json = await res.json();
    assert.equal(json.recordsFiltered, 3, JSON.stringify(json));
  });

  const summary = async (widgets, extra = '') => {
    const res = await fetch(`http://127.0.0.1:${multi.port}/arkime/api/sessions/summary?date=-1${extra}`, {
      method: 'POST', headers: { 'x-user': 'sue', 'content-type': 'application/json' }, body: JSON.stringify({ noStats: true, widgets }), signal: AbortSignal.timeout(20000)
    });
    const text = await res.text();
    assert.equal(res.status, 200, text);
    return new Map(JSON.parse(text).filter(c => c.id).map(c => [c.id, c]));
  };

  // tcp is in both nodes, 100 bytes in one and 300 in the other
  test('dashboard widgets combine the nodes\' numbers', async () => {
    const aggs = { sum: 400, avg: 200, min: 100, max: 300 };
    const widgets = Object.keys(aggs).flatMap(metricAgg => [
      { id: metricAgg, field: 'protocols', length: 10, metricType: 'bytes', metricAgg },
      { id: `${metricAgg}All`, total: true, metricType: 'bytes', metricAgg, expression: 'protocols == tcp' }
    ]);
    const chunks = await summary([{ id: 'count', field: 'protocols', length: 10, metricType: 'sessions' }, ...widgets]);
    assert.deepEqual(Object.fromEntries(chunks.get('count').data.map(d => [d.item, d.value])), { tcp: 2, http: 1, udp: 1, dns: 1 });
    for (const [agg, value] of Object.entries(aggs)) {
      assert.equal(chunks.get(agg).data.find(d => d.item === 'tcp')?.value, value, agg);
      assert.equal(chunks.get(`${agg}All`).data[0].value, value, `${agg} of every tcp session`);
    }
  });

  test('every shipped dashboard works, its percentiles with one cluster', async () => {
    const { isStreamMode, needsPercentiles, isBoxMode, boxMetric, boxRank } = await import('../viewer/vueapp/src/components/summary/widgets/viewModes.js');
    let refused = 0;
    for (const { file, widgets: all } of dashboards) {
      const widgets = all.filter(w => isBoxMode(w.viewMode) || ((w.field || w.viewMode === 'metric') && (isStreamMode(w.viewMode) || w.viewMode === 'metric')));
      const request = widgets.map(w => ({
        id: w.id,
        ...(w.field ? { field: w.field } : { total: true }),
        length: w.length,
        metricType: w.metricType,
        metricAgg: w.metricAgg,
        ...(isBoxMode(w.viewMode) ? { metricType: boxMetric(w), metrics: [boxMetric(w)], sortMetric: boxRank(w) === 'sessions' ? 'sessions' : boxMetric(w), metricAgg: boxRank(w) === 'sessions' ? 'sum' : boxRank(w), box: true } : {})
      }));
      const [chunks, one] = await Promise.all([summary(request), summary(request, '&cluster=siteOne')]);
      for (const w of widgets) {
        const error = chunks.get(w.id)?.error;
        const what = `${file} ${w.id} ${w.title}`;
        assert.ok(one.has(w.id) && !one.get(w.id).error, `one cluster: ${what} ${one.get(w.id)?.error}`);
        if (needsPercentiles(w)) {
          refused++;
          assert.match(error ?? '', /Percentiles are not supported across clusters/, what);
        } else {
          assert.ok(chunks.has(w.id), what);
          assert.equal(error, undefined, what);
        }
      }
    }
    assert.ok(refused > 0);
  });

  // siteTwo has 200 and 300 bytes
  test('percentiles work with one cluster', async () => {
    const widgets = [
      { id: 'p', field: 'node', length: 5, metricType: 'bytes', metricAgg: 'p95' },
      { id: 'all', total: true, metricType: 'bytes', metricAgg: 'p95' },
      { id: 'box', field: 'node', length: 5, metricType: 'bytes', metrics: ['bytes'], sortMetric: 'sessions', box: true },
      { id: 'unique', total: true, metricType: 'protocols', metricAgg: 'cardinality' }
    ];
    const two = await summary(widgets, '&cluster=siteTwo');
    for (const id of ['p', 'all']) {
      const { value } = two.get(id).data[0];
      assert.ok(value > 200 && value <= 300, `${id} ${value}`);
    }
    const { box } = two.get('box').data[0];
    assert.deepEqual([box.count, box.min, box.max, box.mean], [2, 200, 300, 250]);
    assert.ok(box.q1 >= 200 && box.q1 <= box.median && box.median <= box.q3 && box.q3 <= 300, JSON.stringify(box));
    assert.equal(two.get('unique').data[0].value, 3);
    assert.equal((await summary(widgets, '&cluster=siteOne')).get('all').data[0].value, 100);
    for (const cluster of ['siteOne,siteTwo', 'none,siteOne', '']) {
      assert.match((await summary(widgets, `&cluster=${cluster}`)).get('p').error, /not supported across clusters/, cluster);
    }
  });

  test('a percentile over time is refused, a sum is not', async () => {
    const graph = async (extra) => {
      const res = await fetch(`http://127.0.0.1:${multi.port}/arkime/api/spigraph?date=-1&exp=node&metric=bytes${extra}`, { headers: { 'x-user': 'sue' }, signal: AbortSignal.timeout(10000) });
      return { status: res.status, text: await res.text() };
    };
    const sum = await graph('');
    assert.equal(sum.status, 200, sum.text);
    assert.equal(JSON.parse(sum.text).recordsFiltered, 3);
    const p95 = await graph('&metricAgg=p95');
    assert.equal(p95.status, 400);
    assert.match(p95.text, /Percentiles are not supported across clusters/);
    const one = await graph('&metricAgg=p95&cluster=siteOne');
    assert.equal(one.status, 200, one.text);
    assert.equal(JSON.parse(one.text).graph['network.bytes:p95Total'], 100, one.text.slice(0, 500));
  });

  test('packets are asked for over the node\'s portal', async () => {
    const res = await fetch(`http://127.0.0.1:${multi.port}/arkime/api/session/p1/261221-a/packets?cluster=siteOne`, { headers: { 'x-user': 'sue' }, signal: AbortSignal.timeout(10000) });
    await res.text();
    await until(() => /api\/session\/p1\/261221-a\/packets/.test(p1.out));
    assert.match(p1.out, /GET.*\/api\/session\/p1\/261221-a\/packets\S* 200/);
  });

  // What the multi viewer sends a node to get packets
  const asUser = (user, port) => {
    const urlPath = '/api/user';
    return fetch(`http://127.0.0.1:${port}${urlPath}`, { headers: { 'x-arkime-auth': Auth.obj2auth({ date: Date.now(), user, node: 'p1', path: urlPath, method: 'GET' }, SECRET) }, signal: AbortSignal.timeout(10000) });
  };

  test('a node knows the multi viewer\'s users', async () => {
    const res = await asUser('sue', p1.port);
    assert.equal(res.status, 200, p1.out);
    assert.equal((await res.json()).userId, 'sue');
    assert.notEqual((await asUser('nobody', p1.port)).status, 200);
  });

  const usersAsk = async (request, { site = 'p1', port = multi.port, pass = `${site}passMARK`, user = 'packetPortal:users', signed = request, tokenNode = site } = {}) => {
    const urlPath = '/packetPortal/users';
    const res = await fetch(`http://127.0.0.1:${port}${urlPath}`, {
      method: 'POST',
      headers: {
        'x-arkime-node': site,
        authorization: `Basic ${Buffer.from(`${site}:${pass}`).toString('base64')}`,
        'x-arkime-auth': Auth.obj2auth({ date: Date.now(), user, node: tokenNode, path: urlPath, method: 'POST', bodyHash: Auth.bodyHash(JSON.stringify(signed)) }, SECRET)
      },
      body: JSON.stringify(request),
      signal: AbortSignal.timeout(10000)
    });
    return { status: res.status, text: await res.text() };
  };
  const SUE = { collection: 'users', op: 'get', id: 'sue' };

  test('a node only gets what it needs of the users db', async () => {
    for (const request of [SUE, { collection: 'users', op: 'find', params: {} }]) {
      const r = await usersAsk(request);
      assert.equal(r.status, 200, r.text);
      assert.match(r.text, /"userId":"sue"/);
      assert.doesNotMatch(r.text, /MARK|passStore|totpSecret/);
    }
    const refused = [
      { collection: 'users', op: 'put', id: 'sue', doc: { roles: ['superAdmin'] } }, { collection: 'users', op: 'update', id: 'sue' }, { collection: 'users', op: 'delete', id: 'sue' },
      { collection: 'notifiers', op: 'find', params: {} }, { collection: 'sids', op: 'find', params: {} }, { collection: 'constructor', op: 'get', id: 'x' }, { collection: 'users', op: 'constructor' },
      { collection: 'users', op: 'find', params: { where: { passStore: { $prefix: 'h' } } } },
      { collection: 'users', op: 'find', params: { where: { $and: [{ $not: { totpSecret: 'x' } }] } } },
      { collection: 'users', op: 'find', params: { sort: { passStore: 'asc' } } }
    ];
    for (const request of refused) { assert.equal((await usersAsk(request)).status, 400, JSON.stringify(request)); }
  });

  test('a node\'s notifications are sent by the multi viewer', async () => {
    assert.match(p1.out, /notifications are sent by the viewer the portal goes to/);
    // A process with only the node's settings, sending as its hunts do
    const script = `${tmp}/alert.js`;
    fs.writeFileSync(script, `
      const need = (f) => require(${JSON.stringify(fileURLToPath(new URL('../', import.meta.url)))} + f);
      const [Config, User, PortalUsers, Notifier] = [need('viewer/config'), need('common/user'), need('viewer/portalUsers'), need('common/notifier')];
      Config.initialize({ initAuth: true }).then(() => {
        User.initialize({ url: 'portal://', prefix: 'arkime' });
        PortalUsers.initialize();
        const send = (id, text) => new Promise(resolve => Notifier.issueAlert(id, text, (err, name) => { console.log('ALERT', id, err ?? 'sent by ' + name); resolve(); }));
        return send('n1', 'hunt job finished').then(() => send('n2', 'x')).then(() => send('nope', 'x'));
      }).then(() => { console.log('ALERTS done'); process.exit(0); });
    `);
    const sender = await run(script, 'p1', nodeLines('p1', 1, '/').filter(l => !l.startsWith('usersDbUrl')).concat(
      ['usersDbUrl=portal://', `packetPortalConnect=http://p1:p1passMARK@127.0.0.1:${multi.port}`, `serverSecret=${SECRET}`, 'passwordSecret=x']));
    await until(() => /ALERTS done/.test(sender.out));
    await sender.stop();
    assert.match(sender.out, /ALERT n1 sent by Ops/, sender.out);
    await until(() => alerts.length > 0);
    assert.equal(alerts.length, 1);
    assert.match(alerts[0], /hunt job finished/);
    for (const id of ['n2', 'nope']) { assert.match(sender.out, new RegExp(`ALERT ${id} ERROR.*could not send it`), sender.out); }
    assert.doesNotMatch(sender.out, /MARK/);
  });

  test('a notification a node asks for again is sent once', async () => {
    const got = [];
    const ops = dgram.createSocket('udp4');
    await new Promise(resolve => ops.bind(0, '127.0.0.1', resolve));
    ops.on('message', m => got.push(String(m)));
    try {
      await dbUsers(conn => conn.collection('notifiers').put('once', syslogTo(ops.address().port)));
      const ask = { op: 'notify', id: 'once', message: 'just once', key: 'k1' };
      const answers = await Promise.all([usersAsk(ask), usersAsk(ask)]);
      answers.push(await usersAsk(ask), await usersAsk({ ...ask, key: 'k2' }));
      assert.deepEqual(answers.map(a => a.status), [200, 200, 200, 200]);
      await new Promise(resolve => setTimeout(resolve, 300));
      assert.equal(got.filter(m => m.includes('just once')).length, 2);
      assert.equal((await usersAsk({ ...ask, key: 5 })).status, 400);
    } finally { ops.close(); }
  });

  test('a node can\'t flood the notifiers', async () => {
    assert.equal((await usersAsk({ op: 'notify', id: 'n1' })).status, 400);
    assert.equal((await usersAsk({ op: 'notify', id: 'n1', message: 'x'.repeat(20001) })).status, 400);
    assert.equal((await usersAsk({ op: 'notify', id: 'n1', message: 'x' }, { user: 'sue' })).status, 401);
    const statuses = [];
    for (let i = 0; i < 61; i++) { statuses.push((await usersAsk({ op: 'notify', id: 'nope', message: 'x' })).status); }
    assert.equal(statuses[0], 422);
    assert.equal(statuses[60], 429);
    assert.equal((await usersAsk({ op: 'notify', id: 'nope', message: 'x' }, { site: 'p2' })).status, 422, 'another node still can');
  });

  test('only a node gets to the users db', async () => {
    const refused = {
      'the wrong password': { pass: 'x' },
      'another node\'s password': { site: 'p2', pass: 'p1passMARK' },
      'a node that isn\'t listed': { site: 'p3' },
      'another node\'s token': { tokenNode: 'p2' },
      'a user\'s token': { user: 'sue' },
      'multies\' token': { user: 'multies:' },
      'a token for another body': { signed: {} }
    };
    for (const [what, options] of Object.entries(refused)) { assert.equal((await usersAsk(SUE, options)).status, 401, what); }
  });

  // What a peer opening a portal gets: 'open', or 'closed'
  const upgrade = ({ site = 'p2', user = `${site}`, pass = `${site}passMARK`, header = site, auth, upgradeTo = 'arkime-portal', urlPath = '/packetPortal', port = multi.port, answer, ...token } = {}) => new Promise((resolve) => {
    const headers = { connection: 'Upgrade', upgrade: upgradeTo };
    if (header !== null) { headers['x-arkime-node'] = header; }
    if (pass !== null) { headers.authorization = `Basic ${Buffer.from(`${user}:${pass}`).toString('base64')}`; }
    const { secret = SECRET, ...claims } = token;
    auth ??= Auth.obj2auth({ date: Date.now(), user: 'packetPortal', node: site, path: urlPath, method: 'GET', ...claims }, secret);
    if (auth !== null && auth !== 'none') { headers['x-arkime-auth'] = auth; }
    const req = http.request({ host: '127.0.0.1', port, path: urlPath, headers, agent: false, createConnection: options => net.connect({ ...options, allowHalfOpen: answer === 'never' }) });
    req.on('upgrade', (res, socket, head) => {
      socket.on('error', () => {});
      // the viewer's first http2 bytes can come with the 101
      if (head.length > 0) { socket.unshift(head); }
      if (!answer) { socket.destroy(); return resolve('open'); }
      if (answer === 'never') { return resolve(socket); }
      // A node of our own: answer(request, stream) writes what it likes, for all but the keepalive
      const server = http2.createServer();
      server.on('session', session => session.on('error', () => {}));
      server.on('stream', (stream) => {
        stream.on('error', () => {});
        stream.respond({ ':status': 200 });
        let request = '';
        stream.on('data', (chunk) => {
          const had = request.includes('\r\n\r\n');
          request += chunk;
          if (!had && request.includes('\r\n\r\n')) { answer(request, stream); }
        });
      });
      server.emit('connection', socket);
      resolve(socket);
    });
    req.on('response', (res) => { res.resume(); resolve('closed'); });
    req.on('error', () => resolve('closed'));
    req.setTimeout(10000, () => { req.destroy(); resolve('timeout'); });
    req.end();
  });

  test('only a listed node with its own password and token opens a portal', async () => {
    const tokenOf = (user) => Auth.obj2auth({ date: Date.now(), user, node: 'p2', path: '/packetPortal', method: 'GET' }, SECRET);
    const refused = {
      'no node name': { header: null },
      'a name that isn\'t listed': { site: 'p3' },
      'a name from Object.prototype': { site: 'constructor' },
      'another name than the token has': { node: 'p1' },
      'no password': { pass: null },
      'the wrong password': { pass: 'x' },
      'an empty password': { pass: '' },
      'another node\'s password': { pass: 'p1passMARK' },
      'another node\'s name and password': { user: 'p1', pass: 'p1passMARK' },
      'no token': { auth: 'none' },
      'a token that is not one': { auth: '{}' },
      'a token made with another secret': { secret: 'not the secret' },
      'an old token': { date: Date.now() - 3 * 60 * 1000 },
      'a token from the future': { date: Date.now() + 3 * 60 * 1000 },
      'a token for another path': { path: '/packetPortal/users' },
      'a token for another method': { method: 'POST' },
      'a token for something else, sent to its own path': { urlPath: '/api/user' },
      'a user\'s token': { auth: tokenOf('sue') },
      'a token for the users db': { auth: tokenOf('packetPortal:users') },
      'the wrong ip': { site: 'p5' },
      'another protocol': { upgradeTo: 'websocket' }
    };
    const seen = multi.out.length;
    for (const [what, options] of Object.entries(refused)) {
      assert.equal(await upgrade(options), 'closed', what);
    }
    // Or the refusals above mean nothing
    assert.equal(await upgrade({ site: 'p4' }), 'open');
    // A node has no portal of its own to give
    assert.equal(await upgrade({ port: p1.port }), 'closed');
    assert.doesNotMatch(multi.out.slice(seen), /registered inbound portal for node (?!p4 )/);
    assert.equal(await total(), 3, 'the real nodes still have theirs');
  });

  // What a request to a node through the multi viewer's /api/multies gets
  const relay = async (user, nodeName, { sent = '{}', secret = SECRET, ...claims } = {}) => {
    const urlPath = '/arkime/api/multies/ping';
    const res = await fetch(`http://127.0.0.1:${multi.port}${urlPath}`, {
      method: 'POST',
      headers: { 'content-type': 'application/json', 'x-arkime-auth': Auth.obj2auth({ date: Date.now(), user, node: nodeName, path: urlPath, method: 'POST', bodyHash: Auth.bodyHash('{}'), ...claims }, secret) },
      body: sent,
      signal: AbortSignal.timeout(5000)
    });
    await res.text();
    return res.status;
  };

  test('only multies\' token is passed on to a node', async () => {
    assert.equal(await relay('multies:', 'p1'), 200);
    assert.equal(await relay('sue', 'p1'), 401);
    assert.equal(await relay('multies:', 'p3'), 503);
    const refused = {
      'an old token': { date: Date.now() - 3 * 60 * 1000 },
      'a token for another path': { path: '/arkime/api/multies/sessions/search' },
      'a token for another method': { method: 'GET' },
      'a token without its body\'s hash': { bodyHash: undefined },
      'a token made with another secret': { secret: 'not the secret' },
      'another body, which the node checks': { sent: '{"a":1}' }
    };
    for (const [what, options] of Object.entries(refused)) { assert.equal(await relay('multies:', 'p1', options), 401, what); }
  });

  test('a hostile node can\'t crash or hang the multi viewer', async () => {
    let raw;
    const socket = await upgrade({ site: 'p4', answer: (request, stream) => (request.includes('/health') ? stream.end('HTTP/1.1 200 OK\r\ncontent-length: 0\r\n\r\n') : raw(stream)) });
    try {
      const line = (statusLine, headers = 'content-length: 0\r\n') => (stream) => stream.end(`HTTP/1.1 ${statusLine}\r\n${headers}\r\n`);
      const answers = {
        'status 0': [line('000 X'), 502],
        'status 99': [line('099 X'), 502],
        'status 999': [line('999 X'), 502],
        'an upgrade': [line('101 X', 'connection: upgrade\r\nupgrade: x\r\n'), 502],
        'not http': [stream => stream.end('\0\0\0junk\r\n\r\n'), 502],
        'nothing': [stream => stream.end(), 502],
        'a reset': [stream => stream.close(2), 502],
        'odd headers': [line('200 OK', 'content-type: a\x7fb\r\ncontent-length: 0\r\n'), 502]
      };
      for (const [what, [answer, expected]] of Object.entries(answers)) {
        raw = answer;
        assert.equal(await relay('multies:', 'p4'), expected, what);
      }
      raw = stream => stream.end('HTTP/1.1 200 OK\r\ncontent-length: 100\r\n\r\n{');
      await assert.rejects(relay('multies:', 'p4'), undefined, 'an answer that is cut off');
      assert.equal(multi.child.exitCode, null, multi.out);
      assert.equal(await relay('multies:', 'p1'), 200, 'the other nodes still work');
    } finally { socket.destroy(); }
  });

  test('a replaced portal is closed even when its node won\'t', async () => {
    const first = await upgrade({ site: 'p4', answer: 'never' });
    const second = await upgrade({ site: 'p4', answer: 'never' });
    // It keeps its side open, so only a socket the multi viewer has let go of refuses what it writes
    const writes = setInterval(() => first.write('x'), 50);
    try {
      await until(() => first.destroyed);
      assert.equal(first.destroyed, true);
      assert.equal(second.destroyed, false);
    } finally {
      clearInterval(writes);
      first.destroy();
      second.destroy();
    }
  });

  test('a peer can\'t write its own log lines', async () => {
    const seen = multi.out.length;
    assert.equal(await upgrade({ user: 'x\npacketPortal FAKE' }), 'closed');
    await until(() => multi.out.slice(seen).includes('FAKE'));
    assert.match(multi.out.slice(seen), /credentials are for 'x\\npacketPortal FAKE'/);
  });

  test('a node can\'t change what an earlier cluster\'s field means', async () => {
    const defs = async () => (await (await fetch(`http://127.0.0.1:${multies.port}/MULTIPREFIX_fields/_search`, {
      method: 'POST', headers: { 'content-type': 'application/json' }, body: '{"size":10000}', signal: AbortSignal.timeout(10000)
    })).json()).hits.hits.find(h => h._id === 'protocols')._source.dbField2;
    assert.equal(await defs(), 'protocol');
    await Promise.all([nodes.p2.stop(), until(() => /portal for node p2 closed/.test(multi.out))]);
    const body = JSON.stringify({ hits: { total: 1, hits: [{ _id: 'protocols', _source: { ...fields.protocols, dbField2: 'x.nothing' } }] } });
    const socket = await upgrade({ answer: (request, stream) => stream.end(`HTTP/1.1 200 OK\r\ncontent-length: ${body.length}\r\n\r\n${body}`) });
    try {
      assert.equal(await defs(), 'protocol');
      assert.match(multies.out, /WARNING - cluster 'siteTwo' field 'protocols' has a different dbField2/);
      // Nor by waiting for that cluster to be down
      await Promise.all([nodes.p1.stop(), until(() => /portal for node p1 closed/.test(multi.out))]);
      assert.equal(await defs(), 'protocol');
    } finally { socket.destroy(); }
    const seen = multi.out.length;
    [nodes.p1, nodes.p2] = await Promise.all([node('p1'), node('p2')]);
    p1 = nodes.p1;
    await until(() => /portal for node p1 from/.test(multi.out.slice(seen)) && /portal for node p2 from/.test(multi.out.slice(seen)));
    assert.equal(await total(), 3);
  });

  test('multies gives up on an answer without an end', async () => {
    let write;
    const server = http.createServer((req, res) => { req.resume(); write = setInterval(() => res.write('x'.repeat(10000)), 1); res.on('close', () => clearInterval(write)); });
    await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
    const viewer = (options) => new MultiesViewer({ clusterName: 'x', url: `http://127.0.0.1:${server.address().port}`, secret: SECRET, httpAgent: new http.Agent(), ...options });
    try {
      await assert.rejects(viewer({ timeout: 10000, maxAnswer: 100000 }).searchSessions('MULTIPREFIX_sessions3-*', {}), /too large/);
      await assert.rejects(viewer({ timeout: 100 }).searchSessions('MULTIPREFIX_sessions3-*', {}), /took too long/);
    } finally { server.closeAllConnections(); server.close(); }
  });

  test('a dedicated port has the portals and the users requests, nothing else', async () => {
    const portalPort = await freePort();
    const central = await listen('viewer.js', 'dedicated', port => [
      ...nodeLines('dedicated', port, '/').filter(l => !l.startsWith('usersDbUrl')), `usersDbUrl=${users}`, 'usersDbPrefix=arkime', `serverSecret=${SECRET}`, 'passwordSecret=x',
      `packetPortalPort=${portalPort}`, 'packetPortalHost=127.0.0.1', 'packetPortalUsers=true', '[packetportal-nodes]', 'p2=pass:p2passMARK', 'typo=password:x;ip:127.0.0.1', 'bare=pass;ip:127.0.0.1'
    ]);
    const get = async (port, urlPath, user = 'sue', method = 'GET') => (await fetch(`http://127.0.0.1:${port}${urlPath}`, {
      method, headers: { 'x-arkime-auth': Auth.obj2auth({ date: Date.now(), user, node: 'p2', path: urlPath, method }, SECRET) }, signal: AbortSignal.timeout(10000)
    })).status;
    assert.equal(await get(central.port, '/api/user'), 200);
    for (const urlPath of ['/api/user', '/api/multies/ping', '/packetPortal/users?x', '/health', '/']) { assert.equal(await get(portalPort, urlPath), 404, urlPath); }
    assert.equal((await usersAsk(SUE, { site: 'p2', port: portalPort })).status, 200);
    assert.equal((await usersAsk(SUE, { site: 'p2', port: portalPort, pass: 'x' })).status, 401);
    assert.notEqual((await usersAsk(SUE, { site: 'p2', port: central.port })).status, 200, 'not on the viewer\'s port');
    assert.equal(await upgrade({ port: portalPort }), 'open');
    assert.equal(await upgrade({ port: portalPort, pass: 'x' }), 'closed');
    assert.equal(await upgrade({ port: central.port }), 'closed');
    // Entries whose password would have been left out
    for (const site of ['typo', 'bare']) {
      assert.match(central.out, new RegExp(`WARNING - packetPortal: ignoring node '${site}'`));
      assert.equal(await upgrade({ site, port: portalPort, pass: 'anything' }), 'closed', site);
    }
    await central.stop();
  });

  test('a node only believes the token of what comes through its portal', async () => {
    let session;
    const central = http.createServer();
    central.on('upgrade', (req, socket) => {
      socket.on('error', () => {});
      socket.write('HTTP/1.1 101 Switching Protocols\r\nUpgrade: arkime-portal\r\nConnection: Upgrade\r\n\r\n', () => {
        session = http2.connect('http://x', { createConnection: () => socket });
        session.on('error', () => {});
      });
    });
    await new Promise(resolve => central.listen(0, '127.0.0.1', resolve));
    const p6 = await listen('viewer.js', 'p6', port => [
      ...nodeLines('p6', port, '/').filter(l => !/^(usersDbUrl|authMode)/.test(l)), `usersDbUrl=${users}`, 'usersDbPrefix=arkime', 'authMode=header', 'userNameHeader=x-user', `serverSecret=${SECRET}`, 'passwordSecret=x',
      `packetPortalConnect=http://p6:x@127.0.0.1:${central.address().port}`
    ]);
    const ask = (headers, urlPath = '/api/user') => new Promise((resolve) => {
      const stream = session.request({ ':method': 'POST', ':path': '/' });
      let out = '';
      stream.on('data', (chunk) => { out += chunk; });
      stream.on('error', () => resolve(out));
      stream.on('end', () => resolve(out));
      stream.write(`GET ${urlPath} HTTP/1.1\r\nhost: x\r\nconnection: close\r\n${headers.map(h => `${h}\r\n`).join('')}\r\n`);
    });
    const token = (claims, secret = SECRET) => `x-arkime-auth: ${Auth.obj2auth({ date: Date.now(), user: 'sue', node: 'p6', path: '/api/user', method: 'GET', ...claims }, secret)}`;
    try {
      await until(() => session);
      assert.match(await ask([token()]), /^HTTP\/1.1 200[^]*"userId":"sue"/);
      // The header works on the viewer's own port, so it is only the portal that refuses it
      assert.equal((await fetch(`http://127.0.0.1:${p6.port}/api/user`, { headers: { 'x-user': 'sue' } })).status, 200);
      const refused = { 'a user header': ['x-user: sue'], 'no token for /health': [], 'an old token': [token({ date: Date.now() - 3 * 60 * 1000 })], 'a token for another path': [token({ path: '/api/users' })], 'another secret': [token({}, 'x')] };
      for (const [what, headers] of Object.entries(refused)) { assert.match(await ask(headers, headers.length ? undefined : '/health'), /^HTTP\/1.1 401/, what); }
      assert.doesNotMatch(await ask([token({ user: 'nobody' }), 'x-user: sue']), /"userId":"sue"/, 'the header doesn\'t replace the token\'s user');
    } finally {
      await p6.stop();
      session?.destroy();
      central.close();
    }
  });

  test('a node that is down leaves the other\'s sessions, and comes back', async () => {
    await nodes.p2.stop();
    await until(() => /portal for node p2 closed/.test(multi.out));
    assert.equal(await total(), 1);
    // or no expression would work while any node is down
    const defs = await (await fetch(`http://127.0.0.1:${multies.port}/MULTIPREFIX_fields/_search`, { method: 'POST', headers: { 'content-type': 'application/json' }, body: '{"size":10000}' })).json();
    assert.ok(defs.hits.hits.some(h => h._id === 'protocols'));
    const seen = multi.out.length;
    nodes.p2 = await node('p2');
    await until(() => /registered inbound portal for node p2/.test(multi.out.slice(seen)));
    assert.equal(await total(), 3);
  });

  test('settings that can\'t work are refused at startup', async () => {
    const exits = async (script, section, lines, re) => {
      const p = await run(script, section, lines);
      await until(() => re.test(p.out));
      await p.stop();
      assert.match(p.out, re);
    };
    const base = (site) => nodeLines(site, 1, '/').filter(l => !l.startsWith('usersDbUrl'));
    const acceptor = (site) => [...nodeLines(site, 1, '/'), 'packetPortalListen=true', 'packetPortalUsers=true'];
    await Promise.all([
      exits('viewer.js', 'px5', [...acceptor('px5'), `serverSecret=${SECRET}`], /ERROR - packetPortalUsers needs a \[packetportal-nodes\] section/),
      exits('viewer.js', 'px1', [...base('px1'), 'usersDbUrl=portal://', 'passwordSecret=x'], /ERROR - usersDbUrl=portal:\/\/ needs packetPortalConnect/),
      exits('viewer.js', 'px2', [...base('px2'), 'usersDbUrl=portal://central', 'packetPortalConnect=http://127.0.0.1:1', 'passwordSecret=x'], /ERROR - usersDbUrl=portal:\/\/ can't have a host/),
      exits('multies.js', 'px3', ['multiES=true', 'multiESPort=1', 'multiESNodes=portal://p1,name:a'], /ERROR - multiESNodes cluster 'a' needs serverSecret/),
      exits('multies.js', 'px4', ['multiES=true', 'multiESPort=1', 'passwordSecret=x', 'multiESNodes=portal://p1:80,name:a'], /ERROR - multiESNodes cluster 'a' has a bad url/)
    ]);
  });

  test('logs have no secrets', () => {
    for (const p of [multi, multies, p1]) { assert.doesNotMatch(p.out, /MARK/); }
  });
});
