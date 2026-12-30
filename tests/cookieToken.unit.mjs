/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Cookie tokens use PBKDF2(serverSecret, salt) with one salt kept in the sids
store, once v6Compatible=false. Until then they are s2s style tokens that older
versions accept. Each test node is its own process sharing one SQLite users db, like
nodes behind a load balancer, and stays up to answer every test that asks it. Run with `npm run test:unit`.
*/
import { test, describe, before, after } from 'node:test';
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { createRequire } from 'node:module';

const cjsRequire = createRequire(path.join(path.dirname(fileURLToPath(import.meta.url)), '../common/'));
const common = path.join(path.dirname(fileURLToPath(import.meta.url)), '../common');
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'cookie-unit-'));

// One node: start auth on the shared db, then mint or check a token for each message
const NODE = `
const [common, config] = process.argv.slice(1);
const path = require('path');
(async () => {
  const ArkimeConfig = require(path.join(common, 'arkimeConfig'));
  await ArkimeConfig.initialize({ defaultConfigFile: config, defaultSections: 'default' });
  const Auth = require(path.join(common, 'auth'));
  const User = require(path.join(common, 'user'));
  User.initialize({ url: ArkimeConfig.get('usersElasticsearch'), noUsersCheck: true });
  await Auth.initialize({ appAdminRole: 'arkimeAdmin' });
  const express = require(require.resolve('express', { paths: [common] }));
  Auth.app(express());
  await Auth.cookieReady();
  const tryIt = (token, cookieName) => { try { return Auth.cookie2obj(token, cookieName).userId; } catch (e) { return 'ERR'; } };
  const actions = {
    mint: ({ cookieName }) => Auth.obj2cookie({ date: 1, userId: 'bob' }, cookieName),
    // what an older version sends
    mintold: () => Auth.obj2auth({ date: 1, userId: 'bob' }),
    // what a version before 6.4 sends
    mintiveh: () => {
      const crypto = require('crypto');
      const key = crypto.createHash('sha256').update(ArkimeConfig.get('serverSecret')).digest();
      const iv = crypto.randomBytes(16);
      const c = crypto.createCipheriv('aes-256-cbc', key, iv);
      const e = c.update(JSON.stringify({ date: 1, userId: 'bob' }), 'utf8', 'hex') + c.final('hex');
      return \`\${iv.toString('hex')}.\${e}.\${crypto.createHmac('sha256', key).update(iv.toString('hex') + '.' + e).digest('hex')}\`;
    },
    // what an older version reads
    readold: ({ token }) => { try { return Auth.auth2obj(token); } catch (e) { return 'ERR'; } },
    check: ({ token, cookieName }) => { try { return Auth.cookie2obj(token, cookieName); } catch (e) { return 'ERR'; } },
    salts: async () => {
      const docs = (await User.dbConnect().collection('sids', {}).find({})).data.filter(d => d.id.startsWith('cookiesalt'));
      return docs.map(d => ({ id: d.id, fields: Object.keys(d.doc).sort() }));
    },
    resalt: async () => { await User.dbConnect().collection('sids', {}).put('cookiesalt', { salt: 'remade' }); return true; },
    // the first try fails and looks for a new salt, resolves with both once a later one works
    retry: async ({ token, cookieName }) => {
      const first = tryIt(token, cookieName);
      let last;
      for (let i = 0; i < 200 && (last === undefined || last === 'ERR'); i++) {
        await new Promise(resolve => setTimeout(resolve, 50));
        last = tryIt(token, cookieName);
      }
      return [first, last];
    }
  };
  process.on('message', async (msg) => { process.send({ result: await actions[msg.action](msg) }); });
  process.on('disconnect', () => process.exit(0));
  process.send({ ready: true });
})();
`;

function config (nodeName, serverSecret, db = 'users.db', v6Compatible = false, authMode = 'digest') {
  const file = path.join(tmp, `${nodeName}.ini`);
  fs.writeFileSync(file, `[default]\nauthMode=${authMode}\npasswordSecret=pw\nserverSecret=${serverSecret}\nusersElasticsearch=sqlite://${tmp}/${db}\nv6Compatible=${v6Compatible}\n`);
  return file;
}

const running = new Set();

// Starts a node, resolves once it answers or has exited. out is what it printed
async function start (configFile) {
  const child = spawn(process.execPath, ['-e', NODE, common, configFile], { stdio: ['ignore', 'pipe', 'inherit', 'ipc'] });
  const n = { out: '', status: undefined };
  child.stdout.setEncoding('utf8').on('data', (d) => { n.out += d; });
  const exited = new Promise(resolve => child.once('close', (code) => { n.status = code; resolve({}); }));
  const answer = () => Promise.race([new Promise(resolve => child.once('message', resolve)), exited]);
  n.stop = () => { running.delete(n); child.kill('SIGKILL'); return exited; };
  n.ask = async (action, cookieName = 'ARKIME-COOKIE', token = '') => {
    assert.equal(n.status, undefined, `the node exited:\n${n.out}`);
    const reply = answer();
    child.send({ action, cookieName, token });
    const msg = await reply;
    assert.ok('result' in msg, `the node exited:\n${n.out}`);
    return msg.result;
  };
  running.add(n);
  await answer();
  return n;
}

describe('cookie tokens', () => {
  let b, other, otherDb, compat, compat2, token;

  before(async () => {
    const a = await start(config('a', 'shared'));
    token = await a.ask('mint');
    [b, other, otherDb, compat, compat2] = await Promise.all([
      start(config('b', 'shared')),
      start(config('other', 'different')),
      start(config('otherdb', 'shared', 'other.db')),
      start(config('compat', 'shared', 'users.db', true)),
      start(config('compat2', 'shared', 'users.db', true))
    ]);
  });

  after(async () => {
    await Promise.all([...running].map(n => n.stop()));
    fs.rmSync(tmp, { recursive: true, force: true });
  });

  test('the token format', () => {
    assert.match(token, /^c1\.[0-9a-f]{24}\.[0-9a-f]+\.[0-9a-f]{32}$/);
  });

  test('a node sharing the db and serverSecret accepts it', async () => {
    assert.deepEqual(await b.ask('check', 'ARKIME-COOKIE', token), { date: 1, userId: 'bob' });
  });

  test('a node with a different serverSecret rejects it', async () => {
    assert.equal(await other.ask('check', 'ARKIME-COOKIE', token), 'ERR');
  });

  test('a node with the same serverSecret and a different db rejects it', async () => {
    assert.equal(await otherDb.ask('check', 'ARKIME-COOKIE', token), 'ERR');
  });

  test('a token for another cookie is rejected', async () => {
    assert.equal(await b.ask('check', 'PARLIAMENT-COOKIE', token), 'ERR');
  });

  test('a changed token is rejected', async () => {
    const parts = token.split('.');
    parts[2] = (parts[2][0] === '0' ? '1' : '0') + parts[2].slice(1);
    assert.equal(await b.ask('check', 'ARKIME-COOKIE', parts.join('.')), 'ERR');
  });

  test('one salt is made, with no _timestamp or _expires so it is never pruned', async () => {
    assert.deepEqual(await b.ask('salts'), [{ id: 'cookiesalt', fields: ['salt'] }]);
  });

  test('while v6Compatible a token is one older versions accept, with the cookie name inside', async () => {
    const old = await compat2.ask('mint');
    assert.equal(old[0], '{');
    assert.deepEqual(await compat.ask('readold', 'ARKIME-COOKIE', old), { date: 1, userId: 'bob', cookie: 'ARKIME-COOKIE' });
    assert.deepEqual(await compat.ask('check', 'ARKIME-COOKIE', old), { date: 1, userId: 'bob' });
    assert.equal(await compat.ask('check', 'PARLIAMENT-COOKIE', old), 'ERR');
    assert.equal(await b.ask('check', 'ARKIME-COOKIE', old), 'ERR');
  });

  test('while v6Compatible a token from an older version or a v6Compatible=false node is accepted', async () => {
    assert.deepEqual(await compat.ask('check', 'ARKIME-COOKIE', await compat2.ask('mintold')), { date: 1, userId: 'bob' });
    assert.deepEqual(await compat.ask('check', 'ARKIME-COOKIE', token), { date: 1, userId: 'bob' });
  });

  test('while v6Compatible a token from before 6.4 is accepted', async () => {
    const iveh = await compat2.ask('mintiveh');
    assert.deepEqual(await compat.ask('check', 'ARKIME-COOKIE', iveh), { date: 1, userId: 'bob' });
    assert.equal(await b.ask('check', 'ARKIME-COOKIE', iveh), 'ERR');
  });

  test('without a sids store a v6Compatible node warns and still makes cookies, a v6Compatible=false one exits', async () => {
    // a view can't be made into the sids table, like a users db account that can't create it
    const Database = cjsRequire('better-sqlite3');
    const db = new Database(path.join(tmp, 'nosids.db'));
    db.exec('CREATE VIEW arkime_sids AS SELECT 1 AS id');
    db.close();
    const [ok, strict, anon] = await Promise.all([
      start(config('nosids', 'shared', 'nosids.db', true)),
      start(config('nosidsstrict', 'shared', 'nosids.db', false)),
      // an anonymous app never needs it
      start(config('nosidsanon', 'shared', 'nosids.db', false, 'anonymous'))
    ]);
    assert.equal((await ok.ask('mint'))[0], '{');
    assert.match(ok.out, /WARNING - couldn't create the sids store/);
    assert.equal(strict.status, 1);
    assert.match(strict.out, /ERROR - creating the sids store/);
    assert.match(await anon.ask('mint'), /^c1\./);
    assert.match(anon.out, /WARNING - couldn't create the sids store/);
  });

  test('a sids store that is made but can\'t be written falls back to the serverSecret for an anonymous app', async () => {
    const anon = config('blocked', 'shared', 'blocked.db', false, 'anonymous');
    await (await start(anon)).stop();
    // like a users db account without write rights, the store is there but the salt can't be saved
    const Database = cjsRequire('better-sqlite3');
    const db = new Database(path.join(tmp, 'blocked.db'));
    db.exec("DELETE FROM arkime_sids; CREATE TRIGGER nowrite BEFORE INSERT ON arkime_sids BEGIN SELECT RAISE(ABORT, 'denied'); END;");
    db.close();
    const blocked = await start(anon);
    assert.match(await blocked.ask('mint'), /^c1\./);
    assert.match(blocked.out, /WARNING - loading the cookie key, using the serverSecret alone/);
  });

  test('a v6Compatible=false node refuses a token from an older version', async () => {
    assert.equal(await b.ask('check', 'ARKIME-COOKIE', await compat2.ask('mintold')), 'ERR');
  });

  // last, it changes the shared salt
  test('a running node picks up a salt remade in the db after a token fails', async () => {
    // b already looked for a new salt when it refused a token, that is at most once a minute
    const old = await start(config('old', 'shared'));
    await b.ask('resalt');
    const fresh = await (await start(config('fresh', 'shared'))).ask('mint');
    assert.deepEqual(await old.ask('retry', 'ARKIME-COOKIE', fresh), ['ERR', 'bob']);
    assert.match(old.out, /cookie salt in the users db changed/);
  });
});
