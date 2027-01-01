/* Unit tests for a packet portal node that answers whatever it likes (common/, viewer/multies*.js, viewer/viewer.js)
 *
 * The multi viewer and multies are real, the node is ours. It has what a compromised one would have: its own portal
 * password and the serverSecret.
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
import { after, before, describe, test } from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import http from 'node:http';
import http2 from 'node:http2';
import os from 'node:os';
import path from 'node:path';
import { spawn } from 'node:child_process';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';

const cjsRequire = createRequire(import.meta.url);
const VIEWER = path.join(path.dirname(fileURLToPath(import.meta.url)), '..', 'viewer');
const built = fs.existsSync(new URL('../arkstore/arkstore.node', import.meta.url));
const Auth = cjsRequire('../common/auth.js');
const ArkimeDb = cjsRequire('../common/arkimeDb.js');

const T = Date.UTC(2026, 11, 21);
const SECRET = 'portalMARK';
const SESSIONS = '/MULTIPREFIX_sessions3-*/_search?rest_total_hits_as_int=true';
const BY_TIME = { size: 10, query: { match_all: {} }, sort: [{ firstPacket: { order: 'asc' } }] };
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'portal-hostile-unit-'));
const started = [];

function freePort () {
  const server = http.createServer();
  return new Promise((resolve) => {
    server.listen(0, '127.0.0.1', () => { const { port } = server.address(); server.close(() => resolve(port)); });
  });
}

async function run (script, section, lines, env = {}) {
  const p = { out: '' };
  const ini = path.join(tmp, `${section}.ini`);
  fs.writeFileSync(ini, `[default]\n${lines.join('\n')}\n`);
  p.child = spawn(process.execPath, [script, '-c', ini, '-n', section], { cwd: VIEWER, env: { ...process.env, ...env }, stdio: ['ignore', 'pipe', 'pipe'] });
  p.child.stdout.on('data', (d) => { p.out += d; });
  p.child.stderr.on('data', (d) => { p.out += d; });
  const exited = new Promise((resolve) => p.child.once('exit', resolve));
  p.alive = () => p.child.exitCode === null && p.child.signalCode === null;
  p.stop = () => { p.child.kill('SIGKILL'); return exited; };
  started.push(p);
  await until(() => p.out.includes('listening on') || !p.alive(), 30000);
  assert.ok(p.alive(), `${script} -n ${section} did not start:\n${p.out}`);
  return p;
}

async function until (check, ms = 10000) {
  const start = Date.now();
  while (!await check()) {
    if (Date.now() - start > ms) { return false; }
    await new Promise((resolve) => setTimeout(resolve, 50));
  }
  return true;
}

async function ask (url, init = {}) {
  const res = await fetch(url, { ...init, signal: AbortSignal.timeout(15000) });
  const text = await res.text();
  let json;
  try { json = JSON.parse(text); } catch (e) { /* not json */ }
  return { status: res.status, text, json };
}

// Dials the portal as node 'evil'. on(op, body, stream) returns what to answer, a string or Buffer for exact bytes, or
// null when it does so itself
const evil = { asked: [], on: undefined };
function answer (stream, body) {
  if (body === null) { return; }
  if (Buffer.isBuffer(body)) { return stream.end(body); }
  const data = Buffer.from(typeof body === 'string' ? body : JSON.stringify(body));
  stream.write(`HTTP/1.1 200 OK\r\ncontent-type: application/json\r\ncontent-length: ${data.length}\r\nconnection: close\r\n\r\n`);
  stream.end(data);
}

function onStream (stream) {
  stream.on('error', () => {});
  stream.respond({ ':status': 200 });
  let buf = Buffer.alloc(0);
  let done = false;
  stream.on('data', (chunk) => {
    if (done) { return; }
    buf = Buffer.concat([buf, chunk]);
    const end = buf.indexOf('\r\n\r\n');
    const head = buf.subarray(0, Math.max(end, 0)).toString();
    if (end < 0 || buf.length < end + 4 + Number(head.match(/content-length: (\d+)/i)?.[1] ?? 0)) { return; }
    done = true;
    const op = head.split(' ')[1].replace(/^\/api\/multies\//, '');
    let body = {};
    try { body = JSON.parse(buf.subarray(end + 4).toString()); } catch (e) { /* none */ }
    evil.asked.push(op);
    const theirs = evil.on?.(op, body, stream);
    answer(stream, theirs !== undefined ? theirs : { 'sessions/count': { count: 0 }, 'sessions/search': { hits: { total: 0, hits: [] } }, 'cluster/search': { hits: { total: 0, hits: [] } } }[op] ?? {});
  });
}

const basic = 'Basic ' + Buffer.from('evil:evilpassMARK').toString('base64');
function dial (port) {
  return new Promise((resolve, reject) => {
    const urlPath = '/packetPortal';
    const req = http.request({
      host: '127.0.0.1',
      port,
      path: urlPath,
      agent: false,
      headers: { connection: 'Upgrade', upgrade: 'arkime-portal', 'x-arkime-node': 'evil', authorization: basic, 'x-arkime-auth': Auth.obj2auth({ date: Date.now(), method: 'GET', user: 'packetPortal', node: 'evil', path: urlPath }, SECRET) }
    });
    req.on('upgrade', (res, socket, head) => {
      socket.on('error', () => {});
      // the viewer's first http2 bytes can come with the 101
      if (head.length > 0) { socket.unshift(head); }
      evil.socket = socket;
      const server = http2.createServer();
      server.on('session', s => s.on('error', () => {}));
      server.on('stream', onStream);
      server.emit('connection', socket);
      resolve();
    });
    req.on('response', res => reject(new Error(`refused ${res.statusCode}`)));
    req.on('error', reject);
    req.end();
  });
}

describe('a hostile packet portal node', { skip: !built && 'arkstore.node not built' }, () => {
  let viewPort, multiPort, sinkPort, multi, multies;
  const doc = (exp, dbField2, more) => ({ friendlyName: exp, group: 'general', help: exp, type: 'termfield', dbField2, ...more });

  const configFor = (mport, nodes) => [
    'multiES=true', 'multiESHost=127.0.0.1', `multiESPort=${mport}`, `viewPort=${viewPort}`, 'viewHost=127.0.0.1', `elasticsearch=http://127.0.0.1:${mport}`,
    `usersDbUrl=sqlite://${tmp}/users.db`, 'usersDbPrefix=arkime', `serverSecret=${SECRET}`, 'passwordSecret=x', 'authMode=header', 'userNameHeader=x-user', `multiESNodes=${nodes}`,
    'packetPortalListen=true', 'packetPortalUsers=true', '[packetportal-nodes]', 'evil=pass:evilpassMARK', 'p1=pass:p1passMARK', '[ghost]', `viewPort=${sinkPort}`
  ];
  const TRUSTED = `http://127.0.0.1:1,name:trusted,dbUrl:sqlite://${tmp}/trusted.db,sessionsDbUrl:arkstore://${tmp}/trusted`;

  const get = (urlPath, user = 'sue', init = {}) => ask(`http://127.0.0.1:${viewPort}${urlPath}`, { ...init, headers: { 'x-user': user, ...init.headers } });
  const post = (urlPath, body, port = multiPort) => ask(`http://127.0.0.1:${port}${urlPath}`, { method: 'POST', headers: { 'content-type': 'application/json' }, body: JSON.stringify(body) });
  const fieldsOf = async (port) => new Map((await post('/MULTIPREFIX_fields/_search', { size: 10000 }, port)).json.hits.hits.map(h => [h._id, h._source]));
  const withAnswers = async (on, fn) => { evil.on = on; try { return await fn(); } finally { evil.on = undefined; } };
  const hit = (id, more) => ({ _index: 'MULTIPREFIX_sessions3-261221', _id: `261221-${id}`, _source: { node: 'evil', firstPacket: T, lastPacket: T, fileId: [1], packetPos: [-1, 24] }, fields: { node: ['evil'], firstPacket: [T], lastPacket: [T] }, sort: [T], ...more });

  before(async () => {
    const usersConn = ArkimeDb.connect(`sqlite://${tmp}/users.db`, { prefix: 'arkime_' });
    const users = usersConn.collection('users', { fields: { userId: { type: 'keyword', indexed: true }, userName: { type: 'keyword', indexed: true }, lastUsed: { type: 'date', indexed: true } }, sqlite: { idColumn: 'userId' } });
    const user = (userId, roles, more) => users.put(userId, { userId, userName: userId, enabled: true, webEnabled: true, headerAuthEnabled: true, packetSearch: true, passStore: 'hashMARK', settings: {}, roles, ...more });
    await user('sue', ['superAdmin']);
    await user('mallory', ['arkimeAdmin']);
    await user('totp', ['arkimeAdmin'], { totpSecret: 'totpMARK' });
    await usersConn.close();

    const Sessions = ArkimeDb.sessionsImpl('arkstore:///x');
    const s = new Sessions({ sessionsDbUrl: `arkstore://${tmp}/trusted`, prefix: 'arkime_', fieldsMap: () => ({}), EsQuery: cjsRequire('../common/esQuery.js') });
    await s.writeSessions([{ index: 'arkime_sessions3-261221', _id: '261221-a', firstPacket: T + 1, lastPacket: T + 1, node: 'trusted', protocol: ['tcp'] }], { refresh: true });
    await s.close();
    const conn = ArkimeDb.connect(`sqlite://${tmp}/trusted.db`, { prefix: 'arkime_', cluster: true });
    await conn.collection('fields').put('protocols', doc('protocols', 'protocol', { fieldECS: 'network.protocol', aliases: ['proto'] }));
    await conn.close();
    ArkimeDb.closeAll();

    [viewPort, multiPort, sinkPort] = [await freePort(), await freePort(), await freePort()];
    const lines = configFor(multiPort, `${TRUSTED};portal://evil,name:evilsite`);
    multies = await run('multies.js', 'multi', lines);
    multi = await run('viewer.js', 'multi', lines);
    await dial(viewPort);
    assert.ok(await until(async () => (await post(SESSIONS, BY_TIME)).json?.hits && evil.asked.includes('sessions/search')), multies.out);
  });

  after(async () => {
    evil.socket?.destroy();
    await Promise.all(started.map(p => p.stop()));
    fs.rmSync(tmp, { recursive: true, force: true });
  });

  const fieldAnswers = (docs) => (op, body) => (op === 'cluster/search' && body.collection === 'fields' ? { hits: { total: docs.length, hits: docs } } : undefined);
  const added = { _id: 'evil.new', _source: doc('evil.new', 'evil.new') };

  test('it can only add fields whose names nobody has', async () => {
    const taken = {
      'its db field': doc('x1', 'protocol'), 'as its first db field': doc('x2', 'x2', { dbField: 'protocol' }), 'the name itself': doc('x3', 'protocols'),
      'its ECS name': doc('x4', 'x4', { fieldECS: 'network.protocol' }), 'its alias': doc('x5', 'x5', { aliases: ['proto'] }), 'the cluster field': doc('x6', 'cluster')
    };
    const docs = [...Object.values(taken).map((source, i) => ({ _id: `x${i + 1}`, _source: source })), { _id: 'protocols', _source: doc('protocols', 'other') }, added];
    const fields = await withAnswers(fieldAnswers(docs), fieldsOf);
    assert.deepEqual([...fields.keys()].filter(f => /^x\d$/.test(f)), []);
    assert.equal(fields.get('protocols').dbField2, 'protocol');
    assert.ok(fields.has('evil.new'));
    assert.match(multies.out, /WARNING - cluster 'evilsite' field 'x1' isn't used, cluster 'trusted' has a field with the name 'protocol'/);
  });

  test('field docs that aren\'t ones are left out, now and later', async () => {
    const docs = [null, 1, 'x', [], {}, { _id: 1, _source: {} }, { _id: 'y1' }, { _id: 'y2', _source: null }, { _id: 'y3', _source: doc('y3', 5) }, added];
    const expected = [...(await withAnswers(fieldAnswers([added]), fieldsOf)).keys()];
    assert.deepEqual([...(await withAnswers(fieldAnswers(docs), fieldsOf)).keys()], expected);
    assert.deepEqual([...(await withAnswers(op => (op === 'cluster/search' ? 'null' : undefined), fieldsOf)).keys()], expected);
  });

  test('a regex has to be like the ones capture has', async () => {
    const regexes = {
      good: ['^ip\\.(src|dst)$', '^http.version.[a-z]+$', '(^port\\.(?:(?!\\.cnt$).)*$|\\.port$|Port$)', '^host\\.dns(?:(?!\\.(cnt|all|tokens)$).)*$'],
      bad: ['^(a+)+$', '(a*)*b', '(.*)(.*)(.*)(.*)x', '^[a-z]+[a-z]+[a-z]+$', '(a|a)*$', 'a{1,9999}', '(?=x)', '(a)\\1+', '('.repeat(300)]
    };
    const docs = Object.entries(regexes).flatMap(([kind, list]) => list.map((regex, i) => ({ _id: `${kind}${i}`, _source: doc(`${kind}${i}`, `${kind}${i}`, { regex }) })));
    docs.push({ _id: 'a'.repeat(300), _source: doc('long', 'long') });
    const fields = await withAnswers(fieldAnswers(docs), fieldsOf);
    assert.deepEqual([...fields.keys()].filter(f => /^(good|bad)\d$|^a{300}$/.test(f)), regexes.good.map((_, i) => `good${i}`));
  });

  test('its fields wait for the clusters that aren\'t portals', async () => {
    const port = await freePort();
    const waits = await run('multies.js', 'multi2', configFor(port, 'http://127.0.0.1:1,name:down,type:viewer,serverSecret:x;portal://evil,name:evilsite'));
    const fields = await withAnswers(fieldAnswers([added]), () => fieldsOf(port));
    assert.ok(!fields.has('evil.new'));
    assert.match(waits.out, /not using the fields of cluster 'evilsite' until cluster 'down' has answered/);
    await waits.stop();
  });

  const searchAnswer = (result) => (op => (op === 'sessions/search' ? result : undefined));
  const ids = async (result, query = BY_TIME) => {
    const r = await withAnswers(searchAnswer(result), () => post(SESSIONS, query));
    assert.equal(r.status, 200, r.text);
    return r.json.hits.hits.map(h => h._id);
  };

  test('an answer that isn\'t one doesn\'t fail or hang the other cluster\'s search', async () => {
    assert.deepEqual(await ids({ hits: { total: 1, hits: [hit('z')] } }), ['261221-z', '261221-a']);
    const bad = {
      'a null hit': [null], 'a hit without an id': [hit('z', { _id: undefined })], 'an id that is an object': [hit('z', { _id: {} })], 'no sort': [hit('z', { sort: undefined })],
      'a fake length': [hit('z', { sort: { 0: T, length: 1e15 } }), hit('y', { sort: { 0: T, length: 1e15 } })], 'a longer sort': [hit('z', { sort: [T, 1] })], 'a sort object': [hit('z', { sort: [{}] })],
      'a source that is a string': [hit('z', { _source: 'x' })], 'hits that aren\'t a list': { length: 1e15 }
    };
    for (const [what, hits] of Object.entries(bad)) { assert.deepEqual(await ids({ hits: { total: 1, hits } }), ['261221-a'], what); }
    for (const result of ['null', '[]', '1', '"x"', {}, { hits: null }, { hits: { hits: [] } }, { hits: { total: 'x', hits: [] } }, { hits: { total: -5, hits: [] } }]) { assert.deepEqual(await ids(result), ['261221-a'], JSON.stringify(result)); }
  });

  test('nor do aggregations', async () => {
    const query = { size: 0, query: { match_all: {} }, aggregations: { p: { terms: { field: 'protocol', size: 10 }, aggregations: { b: { sum: { field: 'network.bytes' } } } } } };
    const tcp = async (aggregations) => {
      const r = await withAnswers(searchAnswer({ hits: { total: 0, hits: [] }, aggregations }), () => post(SESSIONS, query));
      assert.equal(r.status, 200, r.text);
      assert.deepEqual(Object.keys(r.json.aggregations), ['p']);
      return r.json.aggregations.p.buckets.find(b => b.key === 'tcp').doc_count;
    };
    const bucket = { key: 'tcp', doc_count: 2, b: { value: 1 } };
    assert.equal(await tcp({ p: { buckets: [bucket] } }), 3);
    assert.equal(await tcp({ p: { buckets: [bucket] }, other: { buckets: [] } }), 3);
    for (const p of [null, 1, {}, { buckets: { length: 1e15 } }, { buckets: [null] }, { buckets: [{ key: {}, doc_count: 1 }] }, { buckets: [{ key: 'tcp', doc_count: 'x' }] }, { buckets: [{ ...bucket, b: { value: {} } }] }, { buckets: [{ ...bucket, b: 1 }] }]) {
      assert.equal(await tcp({ p }), 1, JSON.stringify(p));
    }
  });

  test('an answer that takes too much memory is refused, a large one isn\'t', async () => {
    const port = await freePort();
    const small = await run('multies.js', 'multi3', configFor(port, `${TRUSTED};portal://evil,name:evilsite`), { NODE_OPTIONS: '--max-old-space-size=300' });
    const search = async (result) => (await withAnswers(searchAnswer(result), () => post(SESSIONS, { ...BY_TIME, size: 10000 }, port))).json.hits.hits.length;
    assert.equal(await search({ hits: { total: 8000, hits: Array.from({ length: 8000 }, (_, i) => hit(`z${i}`)) } }), 8001);
    assert.equal(await search(`[${'{},'.repeat(15 * 1024 * 1024)}{}]`), 1);
    assert.ok(small.alive(), small.out.slice(-2000));
    assert.match(small.out, /needs too much memory/);
    await small.stop();
    // these only have a status to say
    assert.equal((await withAnswers(op => (op === 'sessions/count' ? { count: 5, x: 'x'.repeat(2 * 1024 * 1024) } : undefined), () => post('/MULTIPREFIX_sessions3-*/_count', {}))).json.count, 1);
  });

  test('the multi viewer connects to no host it names', async () => {
    let connects = 0;
    const sink = http.createServer((req, res) => { connects++; res.end(); });
    sink.on('connection', () => { connects++; });
    await new Promise(resolve => sink.listen(sinkPort, '127.0.0.1', resolve));
    const on = (op, body) => {
      if (op === 'sessions/get') { return { hit: hit('ghost', { _source: { ...hit('ghost')._source, node: 'ghost' }, fields: { node: ['ghost'] } }) }; }
      if (op === 'cluster/get' && body.collection === 'stats') { return { _id: 'ghost', found: true, _source: { nodeName: 'ghost', hostname: '127.0.0.1' } }; }
      return undefined;
    };
    await withAnswers(on, () => get('/api/session/ghost/261221-ghost/packets?cluster=evilsite'));
    sink.close();
    assert.ok(evil.asked.includes('cluster/get'));
    assert.equal(connects, 0);
  });

  test('its errors stay on one log line', async () => {
    await withAnswers(op => (op === 'cluster/search' || op === 'sessions/search' ? { error: 'x\nFORGED\x1b[2K line' } : undefined), async () => { await fieldsOf(); await post(SESSIONS, BY_TIME); });
    for (const p of [multies, multi]) { assert.doesNotMatch(p.out, /^FORGED|\x1b\[2K/m); }
  });

  // The session's node is evil, so the multi viewer asks it for the packets over the portal
  const theirs = (packets) => (op, body, stream) => {
    if (op === 'sessions/get') { return { hit: hit('z') }; }
    if (op === 'sessions/search') { return { hits: { total: 1, hits: [hit('z')] } }; }
    return op.startsWith('/api/session') ? packets(stream) : undefined;
  };
  const HEAD = 'HTTP/1.1 200 OK\r\ncontent-type: text/html\r\n';

  test('a short pcapng block doesn\'t crash the viewer', async () => {
    const block = Buffer.alloc(12);
    block.writeUInt32LE(1, 0);
    block.writeUInt32LE(12, 4);
    evil.asked.length = 0;
    await withAnswers(theirs(() => Buffer.concat([Buffer.from(`${HEAD}content-length: 12\r\nconnection: close\r\n\r\n`), block])), () => get('/api/sessions/pcapng?date=-1').catch(() => {}));
    assert.ok(evil.asked.some(op => op.startsWith('/api/session')), evil.asked.join());
    assert.equal((await get('/api/user')).status, 200, multi.out.slice(-2000));
  });

  test('an answer that goes wrong in the middle doesn\'t either, and isn\'t taken for a whole one', async () => {
    let asked = 0;
    await withAnswers(theirs((stream) => {
      asked++;
      stream.write(`${HEAD}transfer-encoding: chunked\r\n\r\n3\r\nabc\r\n`);
      setTimeout(() => stream.end('zz\r\n'), 200);
      return null;
    }), () => assert.rejects(get('/api/session/evil/261221-z/packets?cluster=evilsite')));
    assert.ok(asked > 0);
    assert.equal((await get('/api/user')).status, 200, multi.out.slice(-2000));
  });

  test('a download the user stops is stopped at the node too', async () => {
    let ended = false;
    let sent = false;
    await withAnswers(theirs((stream) => {
      stream.on('close', () => { ended = true; });
      stream.write(`${HEAD}transfer-encoding: chunked\r\n\r\n`);
      const chunk = `10000\r\n${'x'.repeat(65536)}\r\n`;
      const more = () => { sent = true; if (!stream.destroyed) { stream.write(chunk, err => (err ? undefined : more())); } };
      more();
      return null;
    }), async () => {
      await new Promise((resolve) => {
        const req = http.get({ host: '127.0.0.1', port: viewPort, path: '/api/session/evil/261221-z/pcap?cluster=evilsite', headers: { 'x-user': 'sue' }, agent: false }, () => req.destroy());
        req.on('close', resolve);
        req.on('error', () => {});
      });
      assert.ok(await until(() => ended), 'the stream is closed');
    });
    assert.ok(sent);
  });

  const usersAsk = (request) => {
    const urlPath = '/packetPortal/users';
    const body = JSON.stringify(request);
    return ask(`http://127.0.0.1:${viewPort}${urlPath}`, { method: 'POST', body, headers: { 'x-arkime-node': 'evil', authorization: basic, 'x-arkime-auth': Auth.obj2auth({ date: Date.now(), user: 'packetPortal:users', node: 'evil', path: urlPath, method: 'POST', bodyHash: Auth.bodyHash(body) }, SECRET) } });
  };

  test('its users db searches have a size', async () => {
    const search = where => usersAsk({ collection: 'shortcuts', op: 'find', params: { where } });
    const names = (count) => Array.from({ length: count }, (_, i) => `u${i}`);
    const ok = await search({ name: 'sue' });
    assert.equal(ok.status, 200, ok.text);
    assert.equal((await search({ name: { $in: ['sue', ...names(500)] } })).status, 200);
    for (const where of [{ name: { $in: names(1100) } }, { $or: names(600).map(n => ({ name: n })) }]) {
      const r = await search(where);
      assert.equal(r.status, 400, r.text);
    }
  });

  test('a node\'s users have only the roles they are mapped to, and TOTP isn\'t skipped', async () => {
    const port = await freePort();
    const node = await run('viewer.js', 'p1', [
      `dbUrl=sqlite://${tmp}/p1.db`, `sessionsDbUrl=arkstore://${tmp}/p1`, `viewPort=${port}`, 'viewHost=127.0.0.1', 'arkstoreExpireDays=-1', `pcapDir=${tmp}`, 'usersDbUrl=portal://',
      `packetPortalConnect=http://p1:p1passMARK@127.0.0.1:${viewPort}`, `serverSecret=${SECRET}`, 'passwordSecret=x', 'authMode=header', 'userNameHeader=x-user', 'viewConfigMode=appAdmin',
      '[user-role-mappings]', "arkimeAdmin=vals['x-groups'] === 'admins'", "arkimeUser=vals['x-groups'] !== 'none'"
    ]);
    assert.ok(await until(() => /registered inbound portal for node p1/.test(multi.out)));
    const as = async (user, group, urlPath = '/api/user') => ask(`http://127.0.0.1:${port}${urlPath}`, { headers: { 'x-user': user, 'x-groups': group } });
    // stored as an arkimeAdmin
    assert.equal((await as('mallory', 'none', '/api/viewconfig')).status, 403);
    assert.equal((await as('mallory', 'none')).status, 403);
    assert.deepEqual((await as('mallory', 'users')).json?.roles, ['arkimeUser'], node.out);
    assert.equal((await as('mallory', 'users', '/api/viewconfig')).status, 403);
    assert.equal((await as('mallory', 'admins', '/api/viewconfig')).status, 200);
    const totp = await as('totp', 'admins', '/api/viewconfig');
    assert.deepEqual([totp.status, totp.json.i18n], [403, 'api.viewConfig.totpElsewhere']);
    await node.stop();
  });

  test('a portal password that isn\'t encoded isn\'t logged', async () => {
    const port = await freePort();
    const node = await run('viewer.js', 'p2', [
      `dbUrl=sqlite://${tmp}/p2.db`, `sessionsDbUrl=arkstore://${tmp}/p2`, `viewPort=${port}`, 'viewHost=127.0.0.1', 'arkstoreExpireDays=-1', `pcapDir=${tmp}`, 'usersDbUrl=portal://',
      `packetPortalConnect=http://p2:a/bMARK@127.0.0.1:${viewPort}`, `serverSecret=${SECRET}`, 'passwordSecret=x', 'authMode=header', 'userNameHeader=x-user'
    ]);
    await ask(`http://127.0.0.1:${port}/api/user`, { headers: { 'x-user': 'sue' } });
    assert.ok(await until(() => /invalid packetPortalConnect url/.test(node.out)), node.out);
    assert.doesNotMatch(node.out, /bMARK/);
    await node.stop();
  });

  test('all of them are still up, and logs have no secrets', () => {
    for (const p of [multi, multies]) { assert.ok(p.alive()); }
    for (const p of started) { assert.doesNotMatch(p.out, /MARK/); }
  });
});
