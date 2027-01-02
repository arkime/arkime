/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests for how multies reads multiESNodes. Run with `npm run test:unit`.

These run the real viewer/multies.js in front of fake databases that say what they were asked: which one got each
request, with what prefix and credentials, is what an entry's settings mean.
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

const Auth = createRequire(import.meta.url)('../common/auth.js');
const VIEWER = path.join(path.dirname(fileURLToPath(import.meta.url)), '..', 'viewer');
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'multies-settings-unit-'));

// Every request the fake databases got: { db, method, path, auth, token, body }
const asked = [];

// Answers like an OpenSearch, each search with one hit from the index it was for
function fakeDb (db) {
  const server = http.createServer((req, res) => {
    let body = '';
    req.on('data', (c) => { body += c; });
    req.on('end', () => {
      const [urlPath] = req.url.split('?');
      asked.push({ db, method: req.method, path: decodeURIComponent(urlPath), auth: req.headers.authorization, token: req.headers['x-arkime-auth'], body });
      res.setHeader('content-type', 'application/json');
      if (req.method === 'HEAD') { return res.end(); }
      if (urlPath === '/' && req.method === 'GET') { return res.end(JSON.stringify({ version: { distribution: 'opensearch', number: '2.19.0' } })); }
      if (urlPath.endsWith('/_search')) {
        return res.end(JSON.stringify({ hits: { total: body.includes('toomany') ? 20000 : 1, hits: [{ _index: decodeURIComponent(urlPath.split('/')[1]), _id: '1', _source: { node: 'n', num: 7 } }] } }));
      }
      if (urlPath.endsWith('/_msearch')) {
        const index = JSON.parse(body.split('\n')[0]).index;
        return res.end(JSON.stringify({ responses: [{ hits: { total: 1, hits: [{ _index: index, _id: '1' }] } }] }));
      }
      return res.end('{"result":"updated"}');
    });
  });
  return new Promise((resolve) => server.listen(0, '127.0.0.1', () => resolve(server)));
}

function freePort () {
  const server = http.createServer();
  return new Promise((resolve) => server.listen(0, '127.0.0.1', () => {
    const { port } = server.address();
    server.close(() => resolve(port));
  }));
}

let inis = 0;

// Runs multies with the entries, resolves once it listens or has exited
async function run (entries, port = 1, lines = []) {
  const m = { out: '', url: `http://127.0.0.1:${port}` };
  const ini = path.join(tmp, `${inis++}.ini`);
  fs.writeFileSync(ini, ['[default]', 'multiES=true', 'multiESHost=127.0.0.1', `multiESPort=${port}`, `multiESNodes=${entries.join(';')}`, ...lines, ''].join('\n'));
  m.child = spawn(process.execPath, [path.join(VIEWER, 'multies.js'), '-c', ini, '-n', 'multi'], { cwd: VIEWER, stdio: ['ignore', 'pipe', 'pipe'] });
  m.child.stdout.on('data', (d) => { m.out += d; });
  m.child.stderr.on('data', (d) => { m.out += d; });
  const ended = new Promise((resolve) => m.child.once('close', resolve));
  m.stop = () => { m.child.kill('SIGKILL'); return ended; };
  const began = Date.now();
  while (!m.out.includes('listening on') && m.child.exitCode === null) {
    if (Date.now() - began > 30000) { await m.stop(); throw new Error(`multies did not start:\n${m.out}`); }
    await new Promise((resolve) => setTimeout(resolve, 50));
  }
  if (m.child.exitCode !== null) { await ended; }
  return m;
}

// At startup it asks each database its version and more, resolves when that is over so a test only sees its own requests
async function settled () {
  for (let seen = -1; seen !== asked.length;) {
    seen = asked.length;
    await new Promise((resolve) => setTimeout(resolve, 500));
  }
}

// The other test files take ports too, so when the free one is gone by then it gets another
async function start (entries, lines) {
  for (let tries = 0; ; tries++) {
    const m = await run(entries, await freePort(), lines);
    if (m.child.exitCode === null) { await settled(); return m; }
    if (tries === 5 || !m.out.includes("couldn't listen on host")) { assert.fail(`multies did not start:\n${m.out}`); }
  }
}

const basic = (userPass) => `Basic ${Buffer.from(userPass).toString('base64')}`;

describe('multiESNodes settings', () => {
  const servers = {};
  const ports = {};
  let m;

  // Each entry's name is the cluster it is asked for with, main, second and third are the fake databases
  const entries = ({ main, second, third }) => [
    // the url
    `127.0.0.1:${main},name:bare`,
    `http://127.0.0.1:${main},name:http`,
    `http://127.0.0.1:${main}/,name:slash`,
    ` 127.0.0.1:${main},name:spaces`,
    // the prefix
    `127.0.0.1:${main},name:prefix,prefix:p`,
    `127.0.0.1:${main},prefix:p_,name:underscore`,
    `127.0.0.1:${main},name:empty,prefix:`,
    `127.0.0.1:${main},name:regexp,prefix:p.*x`,
    `127.0.0.1:${main},name:twice,prefix:one,prefix:two`,
    // the name
    `127.0.0.1:${main}, name: padded ,prefix:p`,
    `127.0.0.1:${main},name:colon:more,prefix:p`,
    // separate prefixes
    `127.0.0.1:${main},name:dbprefix,prefix:p,dbPrefix:c`,
    `127.0.0.1:${main},name:dbprefixonly,dbPrefix:c`,
    `127.0.0.1:${main},name:dbprefixempty,prefix:p,dbPrefix:`,
    `127.0.0.1:${main},name:sessionsprefix,prefix:p,sessionsDbPrefix:s`,
    `127.0.0.1:${main},name:bothprefixes,prefix:p,sessionsDbPrefix:s_,dbPrefix:c_`,
    // separate databases
    `127.0.0.1:${main},name:dburl,prefix:p,dbUrl:http://127.0.0.1:${second}`,
    `127.0.0.1:${main},name:sessionsurl,prefix:p,sessionsDbUrl:http://127.0.0.1:${second}`,
    `127.0.0.1:${main},name:bothurls,prefix:p,sessionsDbUrl:http://127.0.0.1:${second},dbUrl:http://127.0.0.1:${third}/`,
    `127.0.0.1:${main},name:sameurls,prefix:p,sessionsDbUrl:http://127.0.0.1:${second},dbUrl:opensearch://127.0.0.1:${second}/`,
    `127.0.0.1:${main},name:schemes,prefix:p,sessionsDbUrl:elasticsearch://127.0.0.1:${second},dbUrl:OpenSearch://127.0.0.1:${third}`,
    `127.0.0.1:${main},name:everything,prefix:p,dbPrefix:c,sessionsDbUrl:http://127.0.0.1:${second},dbUrl:http://127.0.0.1:${third},elasticsearchAPIKey:key`,
    `127.0.0.1:${main},name:allprefixes,prefix:p,dbPrefix:c,sessionsDbPrefix:s,sessionsDbUrl:http://127.0.0.1:${second}`,
    `127.0.0.1:${main}, name:spacedurls, sessionsDbPrefix:s, dbPrefix:c, sessionsDbUrl:http://127.0.0.1:${second}, dbUrl:http://127.0.0.1:${third}`,
    // sessions that aren't in OpenSearch/Elasticsearch
    `127.0.0.1:${main},name:clickhouse,prefix:p,sessionsDbUrl:clickhouse://127.0.0.1:${second}`,
    `127.0.0.1:${main},name:clickhousedb,prefix:p,sessionsDbPrefix:s,sessionsDbUrl:clickhouse://127.0.0.1:${second},dbUrl:http://127.0.0.1:${third},dbPrefix:c`,
    `127.0.0.1:${main},name:sqlite,prefix:p,sessionsDbUrl:clickhouse://127.0.0.1:${second},dbUrl:sqlite://${tmp}/cluster.db`,
    `127.0.0.1:${main},name:emptysessionsurl,prefix:p,sessionsDbUrl:,dbUrl:sqlite://${tmp}/cluster2.db`,
    // credentials
    `127.0.0.1:${main},name:apikey,elasticsearchAPIKey:a2V5`,
    `127.0.0.1:${main},name:apikeyspaces, elasticsearchAPIKey: a2V5 `,
    `127.0.0.1:${main},name:basic,elasticsearchBasicAuth:bob:pass`,
    `127.0.0.1:${main},name:basiccolons, elasticsearchBasicAuth:bob:pa:ss`,
    `127.0.0.1:${main},name:basic64,elasticsearchBasicAuth:${Buffer.from('bob:pa:ss').toString('base64')}`,
    `127.0.0.1:${main},name:keyandbasic,elasticsearchBasicAuth:bob:pass,elasticsearchAPIKey:a2V5`,
    // the last one with a name is the one it means
    `127.0.0.1:${main},name:same,prefix:first`,
    `127.0.0.1:${main},name:same,prefix:last`
  ];

  before(async () => {
    for (const db of ['main', 'second', 'third']) {
      servers[db] = await fakeDb(db);
      ports[db] = servers[db].address().port;
    }
    m = await start(entries(ports));
  });
  after(async () => {
    await m?.stop();
    await Promise.all(Object.values(servers).map(s => new Promise((resolve) => { s.closeAllConnections(); s.close(resolve); })));
  });

  const send = async (method, urlPath, body) => {
    const res = await fetch(`${m.url}${urlPath}`, {
      method,
      headers: { 'content-type': 'application/json' },
      body: body === undefined || typeof body === 'string' ? body : JSON.stringify(body),
      signal: AbortSignal.timeout(10000)
    });
    return res.json();
  };

  // What the databases were asked for one request, as `<database> <path>`
  const asks = async (...args) => {
    asked.length = 0;
    const answer = await send(...args);
    return { answer, got: asked.map(a => `${a.db} ${a.path}`), auth: asked.map(a => a.auth), body: asked.map(a => a.body) };
  };

  // Where each kind of request of a cluster ends up: sessions, its cluster db, and both again as an update through the client
  const where = async (cluster) => {
    const q = `cluster=${encodeURIComponent(cluster)}`;
    const sessions = await asks('POST', `/MULTIPREFIX_sessions3-1/_search?${q}`, { size: 1 });
    const files = await asks('POST', `/MULTIPREFIX_files/_search?${q}`, { size: 1 });
    const sessionsUpdate = await asks('POST', `/MULTIPREFIX_sessions3-1/_update/x?${q}`, { doc: { a: 1 } });
    const huntsUpdate = await asks('POST', `/MULTIPREFIX_hunts/_update/x?${q}`, { doc: { a: 1 } });
    // whatever the prefix is the multi viewer sees MULTIPREFIX_
    assert.deepEqual([sessions, files].map(r => r.answer.hits.hits.map(h => [h._index, h.cluster])),
      [[['MULTIPREFIX_sessions3-1', cluster]], [['MULTIPREFIX_files', cluster]]], cluster);
    assert.deepEqual(sessionsUpdate.got, sessions.got.map(g => g.replace('/_search', '/_update/x')), `${cluster} sessions update`);
    assert.deepEqual(huntsUpdate.got, files.got.map(g => g.replace('files/_search', 'hunts/_update/x')), `${cluster} hunts update`);
    return [...sessions.got, ...files.got].map(g => g.replace(/(sessions3-1|files)\/_search$/, ''));
  };

  const check = (what, expected) => test(what, async () => {
    for (const [cluster, dbs] of Object.entries(expected)) { assert.deepEqual(await where(cluster), dbs, cluster); }
  });

  check('the url', {
    bare: ['main /arkime_', 'main /arkime_'],
    http: ['main /arkime_', 'main /arkime_'],
    slash: ['main /arkime_', 'main /arkime_'],
    spaces: ['main /arkime_', 'main /arkime_']
  });

  check('prefix', {
    prefix: ['main /p_', 'main /p_'],
    underscore: ['main /p_', 'main /p_'],
    regexp: ['main /p.*x_', 'main /p.*x_'],
    twice: ['main /one_', 'main /one_']
  });

  test('an empty prefix', async () => {
    const { got, answer } = await asks('POST', '/MULTIPREFIX_sessions3-1/_search?cluster=empty', { size: 1 });
    assert.deepEqual(got, ['main /sessions3-1/_search']);
    assert.equal(answer.hits.hits[0]._index, 'MULTIPREFIX_sessions3-1');
    assert.deepEqual((await asks('POST', '/MULTIPREFIX_files/_search?cluster=empty', { size: 1 })).got, ['main /files/_search']);
  });

  check('name', {
    padded: ['main /p_', 'main /p_'],
    colon: ['main /p_', 'main /p_']
  });

  check('dbPrefix and sessionsDbPrefix', {
    dbprefix: ['main /c_', 'main /c_'],
    dbprefixonly: ['main /c_', 'main /c_'],
    dbprefixempty: ['main /', 'main /'],
    sessionsprefix: ['main /s_', 'main /p_'],
    bothprefixes: ['main /s_', 'main /c_']
  });

  check('dbUrl and sessionsDbUrl', {
    dburl: ['second /p_', 'second /p_'],
    sessionsurl: ['second /p_', 'second /p_'],
    bothurls: ['second /p_', 'third /p_'],
    sameurls: ['second /p_', 'second /p_'],
    schemes: ['second /p_', 'third /p_'],
    everything: ['second /p_', 'third /c_'],
    allprefixes: ['second /s_', 'second /c_'],
    spacedurls: ['second /s_', 'third /c_']
  });

  test('sessions in ClickHouse, the cluster db in the entry\'s url or its dbUrl', async () => {
    for (const [cluster, table, clusterDb] of [['clickhouse', 'p_sessions3', 'main /p_files/_search'], ['clickhousedb', 's_sessions3', 'third /c_files/_search'], ['sqlite', 'p_sessions3', undefined]]) {
      const sessions = await asks('POST', `/MULTIPREFIX_sessions3-1/_search?cluster=${cluster}`, { size: 1 });
      assert.deepEqual([...new Set(sessions.got)], ['second /'], cluster);
      assert.ok(sessions.body.some(b => b.includes(table)), `${cluster} ${sessions.body}`);
      const inFiles = await asks('POST', `/MULTIPREFIX_files/_search?rest_total_hits_as_int=true&cluster=${cluster}`, { size: 1 });
      assert.deepEqual(inFiles.got, clusterDb ? [clusterDb] : [], cluster);
      assert.equal(inFiles.answer.hits.total, clusterDb ? 1 : 0, cluster);
    }
    // nothing of sqlite's is in OpenSearch/Elasticsearch
    assert.deepEqual((await asks('GET', '/_nodes/stats?cluster=sqlite')).got, []);
    assert.deepEqual((await asks('GET', '/_nodes/stats?cluster=clickhouse')).got, ['main /_nodes/stats']);
    assert.deepEqual((await asks('GET', '/_nodes/stats?cluster=clickhousedb')).got, ['third /_nodes/stats']);
  });

  test('an empty sessionsDbUrl is the entry\'s url, with the cluster db elsewhere too', async () => {
    assert.deepEqual((await asks('POST', '/MULTIPREFIX_sessions3-1/_search?cluster=emptysessionsurl', { size: 1 })).got, ['main /p_sessions3-1/_search']);
    assert.deepEqual((await asks('POST', '/MULTIPREFIX_files/_search?cluster=emptysessionsurl', { size: 1 })).got, []);
    assert.deepEqual((await asks('GET', '/_nodes/stats?cluster=emptysessionsurl')).got, ['main /_nodes/stats']);
  });

  test('credentials, the same for a request passed on and one through the client', async () => {
    const expected = {
      bare: undefined,
      apikey: 'ApiKey a2V5',
      apikeyspaces: 'ApiKey a2V5',
      basic: basic('bob:pass'),
      basiccolons: basic('bob:pa:ss'),
      basic64: basic('bob:pa:ss'),
      keyandbasic: 'ApiKey a2V5'
    };
    for (const [cluster, auth] of Object.entries(expected)) {
      assert.deepEqual((await asks('POST', `/MULTIPREFIX_sessions3-1/_search?cluster=${cluster}`, { size: 1 })).auth, [auth], cluster);
      assert.deepEqual((await asks('POST', `/MULTIPREFIX_sessions3-1/_update/x?cluster=${cluster}`, { doc: { a: 1 } })).auth, [auth], cluster);
    }
    // the separate dbs get them too
    assert.deepEqual((await asks('POST', '/MULTIPREFIX_files/_search?cluster=everything', { size: 1 })).auth, ['ApiKey key']);
    assert.deepEqual((await asks('POST', '/MULTIPREFIX_hunts/_update/x?cluster=everything', { doc: { a: 1 } })).auth, ['ApiKey key']);
  });

  test('file== looks in the cluster db', async () => {
    for (const [cluster, lookup, search] of [['prefix', 'main /p_files/_search', 'main /p_sessions3-1/_search'], ['everything', 'third /c_files/_search', 'second /p_sessions3-1/_search']]) {
      const { got, body } = await asks('POST', `/MULTIPREFIX_sessions3-1/_search?cluster=${cluster}`, { size: 1, query: { fileand: 'x.pcap' } });
      assert.deepEqual(got, [lookup, search]);
      assert.deepEqual(JSON.parse(body[1]).query, { bool: { should: [{ bool: { filter: [{ term: { node: 'n' } }, { terms: { fileId: [7] } }] } }] } });
    }
  });

  test('more files than can be searched is an error, not a search of some of them', async () => {
    const { got, answer } = await asks('POST', '/MULTIPREFIX_sessions3-1/_search?cluster=prefix', { size: 1, query: { bool: { must_not: { fileand: 'toomany*' } } } });
    assert.deepEqual(got, ['main /p_files/_search']);
    assert.equal(answer.hits?.hits?.length ?? 0, 0);
  });

  test('the shortcuts of a query have the entry\'s prefix', async () => {
    for (const [cluster, index] of [['prefix', 'p_lookups'], ['bare', 'arkime_lookups'], ['empty', 'lookups']]) {
      const { body } = await asks('POST', `/MULTIPREFIX_sessions3-1/_search?cluster=${cluster}`, { size: 1, query: { terms: { ip: { index: 'arkime_lookups', id: 'x', path: 'ip' } } } });
      assert.equal(JSON.parse(body[0]).query.terms.ip.index, index, cluster);
    }
  });

  test('an msearch goes to every cluster with its own prefix and credentials', async () => {
    const { got, answer } = await asks('POST', '/_msearch', '{"index":"MULTIPREFIX_sessions3-1"}\n{"size":100}\n');
    const names = entries(ports).length;
    // the three in ClickHouse aren't asked with an msearch, and their fake one's answer isn't sessions
    assert.equal(got.filter(g => g.endsWith('/_msearch')).length, names - 3);
    assert.equal(answer.responses[0].hits.total, names - 3);
    assert.deepEqual([...new Set(answer.responses[0].hits.hits.map(h => h._index))], ['MULTIPREFIX_sessions3-1']);
    const indices = asked.filter(a => a.path === '/_msearch').map(a => JSON.parse(a.body.split('\n')[0]).index);
    for (const index of ['arkime_sessions3-1', 'p_sessions3-1', 's_sessions3-1', 'c_sessions3-1', 'sessions3-1']) { assert.ok(indices.includes(index), index); }
  });

  test('a flush or refresh of everything also goes to the separate cluster dbs', async () => {
    // clickhousedb's dbUrl is the only OpenSearch/Elasticsearch it has, so not a separate one
    const { got } = await asks('GET', '/MULTIPREFIX_*/_refresh?cluster=bare');
    assert.deepEqual(got.sort(), ['main /arkime_*/_refresh', ...['c', 'c', 'p', 'p'].map(p => `third /${p}_*/_refresh`)]);
  });

  test('the clusters, with the sessions prefix of each', async () => {
    const details = await send('GET', '/_cluster/_doc/details');
    const names = ['bare', 'http', 'slash', 'spaces', 'prefix', 'underscore', 'empty', 'regexp', 'twice', 'padded', 'colon', 'dbprefix', 'dbprefixonly', 'dbprefixempty', 'sessionsprefix', 'bothprefixes',
      'dburl', 'sessionsurl', 'bothurls', 'sameurls', 'schemes', 'everything', 'allprefixes', 'spacedurls', 'clickhouse', 'clickhousedb', 'sqlite', 'emptysessionsurl', 'apikey', 'apikeyspaces', 'basic', 'basiccolons', 'basic64', 'keyandbasic', 'same', 'same'];
    assert.deepEqual(details.available, names);
    assert.deepEqual(details.active, names);
    assert.deepEqual(details.inactive, []);
    const { bare, underscore, empty, dbprefix, sessionsprefix, everything, clickhousedb, same } = details.prefix;
    assert.deepEqual({ bare, underscore, empty, dbprefix, sessionsprefix, everything, clickhousedb, same },
      { bare: 'arkime_', underscore: 'p_', empty: '', dbprefix: 'c_', sessionsprefix: 's_', everything: 'p_', clickhousedb: 's_', same: 'last_' });
  });

  test('cluster= picks one, some or the last with a name', async () => {
    const got = async (qs, body = { size: 1 }) => (await asks('POST', `/MULTIPREFIX_sessions3-1/_search${qs}`, body)).got.map(g => g.split('/')[1]).sort();
    assert.deepEqual(await got('?cluster=prefix,sessionsprefix'), ['p_sessions3-1', 's_sessions3-1']);
    assert.deepEqual(await got('?cluster=prefix&cluster=bare'), ['arkime_sessions3-1', 'p_sessions3-1']);
    assert.deepEqual(await got('', { size: 1, cluster: ['prefix', 'bare'] }), ['arkime_sessions3-1', 'p_sessions3-1']);
    assert.deepEqual(await got('?cluster=same'), ['last_sessions3-1']);
    assert.deepEqual(await got('?cluster=prefix,nosuch'), ['p_sessions3-1']);
    // not one of the settings, or what every object has
    for (const cluster of ['nosuch', 'constructor', '__proto__', `127.0.0.1:${ports.main}`]) { assert.deepEqual(await got(`?cluster=${encodeURIComponent(cluster)}`), [], cluster); }
  });

  test('the users of the first cluster', async () => {
    assert.deepEqual((await asks('GET', '/users/_doc/bob')).got, ['main /users/_doc/bob']);
  });

  test('the log has what each cluster uses, without credentials', () => {
    assert.match(m.out, /multies: clickhouse sessions backend for cluster 'clickhouse'/);
    assert.match(m.out, /multies: sqlite cluster db for cluster 'sqlite'/);
    assert.match(m.out, /multies: http cluster db for cluster 'bothurls'/);
    assert.doesNotMatch(m.out, /cluster db for cluster 'sameurls'/);
    assert.match(m.out, /name:basic,elasticsearchBasicAuth:\*\*\*/);
    assert.match(m.out, /name:apikey,elasticsearchAPIKey:\*\*\*/);
    assert.doesNotMatch(m.out, /a2V5|pa:ss|bob:/);
  });
});

// What an entry read once at startup does differently from one that was split again for each use
describe('multiESNodes read once', () => {
  let server, m;

  before(async () => {
    server = await fakeDb('once');
    const { port } = server.address();
    m = await start([
      `127.0.0.1:${port}, name:spaced, prefix: p `,
      `127.0.0.1:${port},name:twin,prefix:one,elasticsearchAPIKey:keyone`,
      `127.0.0.1:${port},name:twin,prefix:two,elasticsearchAPIKey:keytwo`
    ]);
  });
  after(async () => {
    await m?.stop();
    await new Promise((resolve) => { server.closeAllConnections(); server.close(resolve); });
  });

  const search = async (qs) => {
    const seen = asked.length;
    const res = await fetch(`${m.url}/MULTIPREFIX_sessions3-1/_search${qs}`, { method: 'POST', body: '{"size":1}', signal: AbortSignal.timeout(10000) });
    assert.equal(res.status, 200);
    return asked.slice(seen);
  };

  test('a prefix can have spaces around it like the other elements', async () => {
    assert.deepEqual((await search('?cluster=spaced')).map(a => a.path), ['/p_sessions3-1/_search']);
  });

  test('clusters with the same name each get their own credentials', async () => {
    const got = (await search('')).filter(a => a.auth).map(a => `${a.path} ${a.auth}`).sort();
    assert.deepEqual(got, ['/one_sessions3-1/_search ApiKey keyone', '/two_sessions3-1/_search ApiKey keytwo']);
  });
});

describe('multiESNodes type:viewer settings', () => {
  let server, m;
  const clusters = ['own', 'padded', 'remote', 'remotepassword', 'remoteboth', 'config'];

  before(async () => {
    server = await fakeDb('viewer');
    const { port } = server.address();
    m = await start([
      `127.0.0.1:${port},name:own,type:viewer,serverSecret:sec:ret`,
      `http://127.0.0.1:${port}/, name:padded, type: viewer , serverSecret:padded`,
      `http://127.0.0.1:${port}/base/,name:remote,type:viewer`,
      `http://127.0.0.1:${port}/base,name:remotepassword,type:viewer`,
      `http://127.0.0.1:${port},name:remoteboth,type:viewer`,
      `http://127.0.0.1:${port},name:config,type:viewer`
    ], [
      'serverSecret=configsecret', 'passwordSecret=notthis',
      '[remote-clusters]', 'own=url:http://x;serverSecret:notthis', 'remote=url:http://x;serverSecret:remotesecret', 'remotepassword=url:http://x;passwordSecret:remotepassword', 'remoteboth=url:http://x;serverSecret:both;passwordSecret:notthis'
    ]);
  });
  after(async () => {
    await m?.stop();
    await new Promise((resolve) => { server.closeAllConnections(); server.close(resolve); });
    fs.rmSync(tmp, { recursive: true, force: true });
  });

  test('the url and secret of each', async () => {
    const expected = {
      own: ['/api/multies/sessions/search', 'sec:ret'],
      padded: ['/api/multies/sessions/search', 'padded'],
      remote: ['/base/api/multies/sessions/search', 'remotesecret'],
      remotepassword: ['/base/api/multies/sessions/search', 'remotepassword'],
      remoteboth: ['/api/multies/sessions/search', 'both'],
      config: ['/api/multies/sessions/search', 'configsecret']
    };
    for (const [cluster, [urlPath, secret]] of Object.entries(expected)) {
      const seen = asked.length;
      await fetch(`${m.url}/MULTIPREFIX_sessions3-1/_search?cluster=${cluster}`, { method: 'POST', body: '{"size":0}', signal: AbortSignal.timeout(10000) });
      const got = asked.slice(seen);
      assert.deepEqual(got.map(a => a.path), [urlPath], cluster);
      const token = Auth.auth2obj(got[0].token, secret);
      assert.deepEqual([token.path, token.node], [urlPath, cluster]);
      assert.equal(JSON.parse(got[0].body).index, 'MULTIPREFIX_sessions3-1');
    }
  });

  test('none has a prefix of its own', async () => {
    const details = await (await fetch(`${m.url}/_cluster/_doc/details`)).json();
    assert.deepEqual(details.prefix, Object.fromEntries(clusters.map(c => [c, 'MULTIPREFIX_'])));
  });
});

describe('multiESNodes that can\'t work', () => {
  before(() => fs.mkdirSync(tmp, { recursive: true }));
  after(() => fs.rmSync(tmp, { recursive: true, force: true }));

  const exits = async (entry, re, lines) => {
    const m = await run([entry], 1, lines);
    await m.stop();
    assert.match(m.out, re, entry);
    assert.doesNotMatch(m.out, /listening on|SECRET/, entry);
  };

  test('are refused at startup', async () => {
    const viewerKeys = { sessionsDbUrl: 'http://x', dbUrl: 'http://x', prefix: 'x', dbPrefix: 'x', sessionsDbPrefix: 'x', elasticsearchAPIKey: 'x', elasticsearchBasicAuth: 'x' };
    await Promise.all([
      exits('', /ERROR - Empty multiESNodes/),
      exits('http://bob:SECRET@x:9200,prefix:a,elasticsearchAPIKey:SECRET', /ERROR - name is missing in multiESNodes for http:\/\/\*\*\*@x:9200,prefix:a,elasticsearchAPIKey:\*\*\* Set node name/),
      exits('x:9200,name:', /ERROR - name is missing in multiESNodes for x:9200/),
      exits('x:9200,name:a,dbUrl:sqlite:///x', /ERROR - multiESNodes sessions db for cluster 'a' can't be 'sqlite'/),
      exits('x:9200,name:a,sessionsDbUrl:nosuch://x', /ERROR - multiESNodes sessions db for cluster 'a' can't be 'nosuch'/),
      exits('x:9200,name:a,sessionsDbUrl:http://x:9200,dbUrl:redis://x', /ERROR - multiESNodes dbUrl for cluster 'a' must be/),
      exits('http://[x,name:a,type:viewer,serverSecret:x', /ERROR - multiESNodes cluster 'a' has a bad url/),
      ...Object.entries(viewerKeys).map(([key, value]) => exits(`x:8005,name:a,type:viewer,serverSecret:x,${key}:${value}`, new RegExp(`ERROR - multiESNodes cluster 'a' can't have ${key} with type:viewer`)))
    ]);
  });

  test('a comma between clusters is only warned about', async () => {
    const m = await start(['http://127.0.0.1:1,http://127.0.0.1:2,name:a']);
    await m.stop();
    assert.match(m.out, /WARNING - multiESNodes may be using a comma as a host delimiter, change to semicolon/);
  });
});
