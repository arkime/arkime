/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Cookie tokens use PBKDF2(serverSecret, salt) with one salt kept in the sids
store, once v6Compatible=false. Until then they are s2s style tokens that older
versions accept. Each test node is its own process sharing one SQLite users db, like
nodes behind a load balancer. Run with `npm run test:unit`.
*/
import { test, describe, before, after } from 'node:test';
import assert from 'node:assert/strict';
import { execFileSync, spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { createRequire } from 'node:module';

const cjsRequire = createRequire(path.join(path.dirname(fileURLToPath(import.meta.url)), '../common/'));
const common = path.join(path.dirname(fileURLToPath(import.meta.url)), '../common');
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'cookie-unit-'));

// One node: start auth on the shared db, then mint or check a token
const NODE = `
const [common, config, action, cookieName, token] = process.argv.slice(1);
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
  if (action === 'mint') {
    console.log(Auth.obj2cookie({ date: 1, userId: 'bob' }, cookieName));
  } else if (action === 'mintold') {
    // what an older version sends
    console.log(Auth.obj2auth({ date: 1, userId: 'bob' }));
  } else if (action === 'mintiveh') {
    // what a version before 6.4 sends
    const crypto = require('crypto');
    const key = crypto.createHash('sha256').update(ArkimeConfig.get('serverSecret')).digest();
    const iv = crypto.randomBytes(16);
    const c = crypto.createCipheriv('aes-256-cbc', key, iv);
    const e = c.update(JSON.stringify({ date: 1, userId: 'bob' }), 'utf8', 'hex') + c.final('hex');
    console.log(\`\${iv.toString('hex')}.\${e}.\${crypto.createHmac('sha256', key).update(iv.toString('hex') + '.' + e).digest('hex')}\`);
  } else if (action === 'readold') {
    // what an older version reads
    try {
      console.log(JSON.stringify(Auth.auth2obj(token)));
    } catch (e) {
      console.log('ERR');
    }
  } else if (action === 'salts') {
    const docs = (await User.dbConnect().collection('sids', {}).find({})).data.filter(d => d.id.startsWith('cookiesalt'));
    console.log(JSON.stringify(docs.map(d => ({ id: d.id, fields: Object.keys(d.doc).sort() }))));
  } else if (action === 'reload') {
    // the salt is remade while this node runs, then another node mints with the new one
    const sids = User.dbConnect().collection('sids', {});
    await sids.put('cookiesalt', { salt: 'remade' });
    const fresh = require('child_process').execFileSync(process.execPath, ['-e', process.env.COOKIE_NODE, common, config, 'mint', cookieName], { encoding: 'utf8', env: process.env }).trim();
    const tryIt = () => { try { return Auth.cookie2obj(fresh, cookieName).userId; } catch (e) { return 'ERR'; } };
    const first = tryIt();
    await new Promise(resolve => setTimeout(resolve, 1000));
    console.log(first, tryIt());
  } else {
    try {
      console.log(JSON.stringify(Auth.cookie2obj(token, cookieName)));
    } catch (e) {
      console.log('ERR');
    }
  }
  process.exit(0);
})();
`;

function config (nodeName, serverSecret, db = 'users.db', v6Compatible = false, authMode = 'digest') {
  const file = path.join(tmp, `${nodeName}.ini`);
  fs.writeFileSync(file, `[default]\nauthMode=${authMode}\npasswordSecret=pw\nserverSecret=${serverSecret}\nusersElasticsearch=sqlite://${tmp}/${db}\nv6Compatible=${v6Compatible}\n`);
  return file;
}

function node (configFile, action, cookieName = 'ARKIME-COOKIE', token = '') {
  return execFileSync(process.execPath, ['-e', NODE, common, configFile, action, cookieName, token], { encoding: 'utf8', env: { ...process.env, COOKIE_NODE: NODE } }).trim();
}

function nodeStatus (configFile, action) {
  return spawnSync(process.execPath, ['-e', NODE, common, configFile, action, 'ARKIME-COOKIE', ''], { encoding: 'utf8', env: { ...process.env, COOKIE_NODE: NODE } });
}

describe('cookie tokens', () => {
  let a, b, other, otherDb, compat, token;

  before(() => {
    a = config('a', 'shared');
    b = config('b', 'shared');
    other = config('other', 'different');
    otherDb = config('otherdb', 'shared', 'other.db');
    compat = config('compat', 'shared', 'users.db', true);
    token = node(a, 'mint');
  });

  after(() => {
    fs.rmSync(tmp, { recursive: true, force: true });
  });

  test('the token format', () => {
    assert.match(token, /^c1\.[0-9a-f]{24}\.[0-9a-f]+\.[0-9a-f]{32}$/);
  });

  test('a node sharing the db and serverSecret accepts it', () => {
    assert.deepEqual(JSON.parse(node(b, 'check', 'ARKIME-COOKIE', token)), { date: 1, userId: 'bob' });
  });

  test('a node with a different serverSecret rejects it', () => {
    assert.equal(node(other, 'check', 'ARKIME-COOKIE', token), 'ERR');
  });

  test('a node with the same serverSecret and a different db rejects it', () => {
    assert.equal(node(otherDb, 'check', 'ARKIME-COOKIE', token), 'ERR');
  });

  test('a token for another cookie is rejected', () => {
    assert.equal(node(b, 'check', 'PARLIAMENT-COOKIE', token), 'ERR');
  });

  test('a changed token is rejected', () => {
    const parts = token.split('.');
    parts[2] = (parts[2][0] === '0' ? '1' : '0') + parts[2].slice(1);
    assert.equal(node(b, 'check', 'ARKIME-COOKIE', parts.join('.')), 'ERR');
  });

  test('one salt is made, with no _timestamp or _expires so it is never pruned', () => {
    assert.deepEqual(JSON.parse(node(b, 'salts')), [{ id: 'cookiesalt', fields: ['salt'] }]);
  });

  test('while v6Compatible a token is one older versions accept, with the cookie name inside', () => {
    const old = node(compat, 'mint');
    assert.equal(old[0], '{');
    assert.deepEqual(JSON.parse(node(compat, 'readold', 'ARKIME-COOKIE', old)), { date: 1, userId: 'bob', cookie: 'ARKIME-COOKIE' });
    assert.deepEqual(JSON.parse(node(compat, 'check', 'ARKIME-COOKIE', old)), { date: 1, userId: 'bob' });
    assert.equal(node(compat, 'check', 'PARLIAMENT-COOKIE', old), 'ERR');
    assert.equal(node(b, 'check', 'ARKIME-COOKIE', old), 'ERR');
  });

  test('while v6Compatible a token from an older version or a v6Compatible=false node is accepted', () => {
    assert.deepEqual(JSON.parse(node(compat, 'check', 'ARKIME-COOKIE', node(compat, 'mintold'))), { date: 1, userId: 'bob' });
    assert.deepEqual(JSON.parse(node(compat, 'check', 'ARKIME-COOKIE', token)), { date: 1, userId: 'bob' });
  });

  test('while v6Compatible a token from before 6.4 is accepted', () => {
    const iveh = node(compat, 'mintiveh');
    assert.deepEqual(JSON.parse(node(compat, 'check', 'ARKIME-COOKIE', iveh)), { date: 1, userId: 'bob' });
    assert.equal(node(b, 'check', 'ARKIME-COOKIE', iveh), 'ERR');
  });

  test('without a sids store a v6Compatible node warns and still makes cookies, a v6Compatible=false one exits', () => {
    // a view can't be made into the sids table, like a users db account that can't create it
    const Database = cjsRequire('better-sqlite3');
    const db = new Database(path.join(tmp, 'nosids.db'));
    db.exec('CREATE VIEW sids AS SELECT 1 AS id');
    db.close();
    const ok = nodeStatus(config('nosids', 'shared', 'nosids.db', true), 'mint');
    assert.equal(ok.status, 0);
    assert.match(ok.stdout, /WARNING - couldn't create the sids store/);
    assert.equal(ok.stdout.trim().split('\n').at(-1)[0], '{');
    const strict = nodeStatus(config('nosidsstrict', 'shared', 'nosids.db', false), 'mint');
    assert.equal(strict.status, 1);
    assert.match(strict.stdout, /ERROR - creating the sids store/);
    // an anonymous app never needs it
    const anon = nodeStatus(config('nosidsanon', 'shared', 'nosids.db', false, 'anonymous'), 'mint');
    assert.equal(anon.status, 0);
    assert.match(anon.stdout, /WARNING - couldn't create the sids store/);
    assert.match(anon.stdout.trim().split('\n').at(-1), /^c1\./);
  });

  test('a sids store that is made but can\'t be written falls back to the serverSecret for an anonymous app', () => {
    const anon = config('blocked', 'shared', 'blocked.db', false, 'anonymous');
    node(anon, 'mint');
    // like a users db account without write rights, the store is there but the salt can't be saved
    const Database = cjsRequire('better-sqlite3');
    const db = new Database(path.join(tmp, 'blocked.db'));
    db.exec("DELETE FROM sids; CREATE TRIGGER nowrite BEFORE INSERT ON sids BEGIN SELECT RAISE(ABORT, 'denied'); END;");
    db.close();
    const out = nodeStatus(anon, 'mint');
    assert.equal(out.status, 0);
    assert.match(out.stdout, /WARNING - loading the cookie key, using the serverSecret alone/);
    assert.match(out.stdout.trim().split('\n').at(-1), /^c1\./);
  });

  test('a v6Compatible=false node refuses a token from an older version', () => {
    assert.equal(node(b, 'check', 'ARKIME-COOKIE', node(compat, 'mintold')), 'ERR');
  });

  // last, it changes the shared salt
  test('a running node picks up a salt remade in the db after a token fails', () => {
    const out = node(b, 'reload').split('\n');
    assert.match(out[0], /cookie salt in the users db changed/);
    assert.equal(out.at(-1), 'ERR bob');
  });
});
