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
import fs from 'node:fs';
import http from 'node:http';
import { createRequire } from 'node:module';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const cjsRequire = createRequire(import.meta.url);
const VIEWER = path.join(path.dirname(fileURLToPath(import.meta.url)), '..', 'viewer');
const built = fs.existsSync(new URL('../arkstore/arkstore.node', import.meta.url));
const Auth = cjsRequire('../common/auth.js');
const ArkimeDb = cjsRequire('../common/arkimeDb.js');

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
  p.child = spawn(process.execPath, [path.join(VIEWER, script), '-c', ini, '-n', section, ...args], { cwd: VIEWER, stdio: ['ignore', 'pipe', 'pipe'] });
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
async function fill (site, sessions) {
  const Sessions = ArkimeDb.sessionsImpl('arkstore:///x');
  const s = new Sessions({ sessionsDbUrl: `arkstore://${tmp}/${site}`, prefix: 'arkime_', fieldsMap: () => ({}), EsQuery: cjsRequire('../common/esQuery.js') });
  await s.writeSessions(sessions.map(([id, hour, protocol, fileId]) => ({
    index: 'arkime_sessions3-261221', _id: `261221-${id}`, firstPacket: T + hour * 3600000, lastPacket: T + hour * 3600000, node: `node${site}`, protocol, fileId: [fileId], 'network.bytes': hour * 100
  })), { refresh: true });
  await s.close();
  const conn = ArkimeDb.connect(`sqlite://${tmp}/${site}.db`, { prefix: 'arkime_', cluster: true });
  await conn.collection('files').put(`node${site}-1`, { node: `node${site}`, num: 1, name: `/pcap/${site}-a.pcap`, first: 1 });
  await conn.collection('files').put(`node${site}-2`, { node: `node${site}`, num: 2, name: '/pcap/both.pcap', first: 2 });
  await conn.close();
}

const SESSIONS = '/MULTIPREFIX_sessions3-*';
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
    const script = { source: 'ctx._source.tags.add(params.tags[i])', lang: 'painless', params: { tags: ['seen'] } };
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

    const { _id } = await call('POST', '/MULTIPREFIX_hunts/_doc?cluster=siteTwo', { name: 'h1', status: 'queued' });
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
  const token = (urlPath, { user = 'multies:', secret = SECRETS.one, date = Date.now(), method = 'POST' } = {}) => ({ 'x-arkime-auth': Auth.obj2auth({ date, user, node: 'siteOne', path: urlPath, method }, secret) });
  const direct = async (urlPath, headers, body = { index: 'MULTIPREFIX_sessions3-*', query: { size: 0 } }) => {
    const res = await fetch(`${url.one}${urlPath}`, { method: 'POST', headers: { 'content-type': 'application/json', ...headers }, body: typeof body === 'string' ? body : JSON.stringify(body), signal: AbortSignal.timeout(10000) });
    return { status: res.status, body: await res.json().catch(() => undefined) };
  };
  const SEARCH = '/api/multies/sessions/search';

  test('only multies\' own token gets in', async () => {
    assert.equal((await direct(SEARCH, token(SEARCH))).body.hits.total, 2);
    const refused = {
      'no token': {},
      'another secret': token(SEARCH, { secret: SECRETS.two }),
      'the passwordSecret when there is a serverSecret': token(SEARCH, { secret: 'notthisone' }),
      'a user\'s': token(SEARCH, { user: 'admin' }),
      'one for another path': token('/api/multies/ping'),
      'an old one': token(SEARCH, { date: Date.now() - 5 * 60 * 1000 }),
      'one for a GET': token(SEARCH, { method: 'GET' })
    };
    for (const [what, headers] of Object.entries(refused)) {
      assert.equal((await direct(SEARCH, headers)).status, 401, what);
    }
    assert.equal((await direct('/API/Multies/sessions/search', {})).status, 401);
    // anyone can send these, so only debug logs them
    assert.doesNotMatch(one.out, /multies request refused/);
  });

  test('a body that can\'t be parsed gets a json error', async () => {
    const deep = await direct(SEARCH, token(SEARCH), `${'['.repeat(1001)}${']'.repeat(1001)}`);
    assert.equal(deep.status, 400);
    assert.match(deep.body.error, /nested deeper than 1000/);
    const bad = await direct(SEARCH, token(SEARCH), '{');
    assert.ok(bad.status >= 400 && bad.status < 500, String(bad.status));
    assert.ok(bad.body.error);
  });

  test('its token is good for nothing else', async () => {
    const r = await direct('/api/sessions/addtags', token('/api/sessions/addtags'), { tags: 'x', ids: '261221-a' });
    assert.ok(r.status === 401 || r.status === 403, String(r.status));
  });

  test('a body is read only with the token, and can be larger than a viewer\'s other ones', async () => {
    const large = JSON.stringify({ index: 'MULTIPREFIX_sessions3-*', query: { size: 0, query: { terms: { protocol: ['http', ...Array.from({ length: 40000 }, (_, i) => `none${i}`.padEnd(32, 'x'))] } } } });
    assert.ok(large.length > 1024 * 1024);
    assert.equal((await direct(SEARCH, {}, large)).status, 401);
    const r = await direct(SEARCH, token(SEARCH), large);
    assert.equal(r.status, 200, JSON.stringify(r.body));
    assert.equal(r.body.hits.total, 1);
  });

  test('nothing but sessions indices and the cluster db collections', async () => {
    for (const index of ['MULTIPREFIX_users', 'users', 'MULTIPREFIX_sessions3-*,MULTIPREFIX_users', '*', 'MULTIPREFIX_*', 'arkime_sessions3-*', undefined, ['MULTIPREFIX_sessions3-*']]) {
      assert.equal((await direct(SEARCH, token(SEARCH), { index, query: { size: 0 } })).status, 400, String(index));
    }
    const cluster = async (op, body) => (await direct(`/api/multies/cluster/${op}`, token(`/api/multies/cluster/${op}`), body)).status;
    assert.equal(await cluster('search', { collection: 'files' }), 200);
    for (const collection of ['users', 'lookups', 'views', 'constructor', undefined]) { assert.equal(await cluster('search', { collection }), 400, String(collection)); }
    assert.equal(await cluster('drop', { collection: 'files' }), 400);
    const unknown = '/api/multies/sessions/constructor';
    assert.equal((await direct(unknown, token(unknown))).status, 400);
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
