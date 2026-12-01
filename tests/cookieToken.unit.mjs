/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Cookie tokens use PBKDF2(serverSecret, salt) with one salt kept in the sids
store. Each test node is its own process sharing one SQLite users db, like
nodes behind a load balancer. Run with `npm run test:unit`.
*/
import { test, describe, before, after } from 'node:test';
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';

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

function config (nodeName, serverSecret, db = 'users.db') {
  const file = path.join(tmp, `${nodeName}.ini`);
  fs.writeFileSync(file, `[default]\nauthMode=digest\npasswordSecret=pw\nserverSecret=${serverSecret}\nusersElasticsearch=sqlite://${tmp}/${db}\n`);
  return file;
}

function node (configFile, action, cookieName = 'ARKIME-COOKIE', token = '') {
  return execFileSync(process.execPath, ['-e', NODE, common, configFile, action, cookieName, token], { encoding: 'utf8', env: { ...process.env, COOKIE_NODE: NODE } }).trim();
}

describe('cookie tokens', () => {
  let a, b, other, otherDb, token;

  before(() => {
    a = config('a', 'shared');
    b = config('b', 'shared');
    other = config('other', 'different');
    otherDb = config('otherdb', 'shared', 'other.db');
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

  // last, it changes the shared salt
  test('a running node picks up a salt remade in the db after a token fails', () => {
    const out = node(b, 'reload').split('\n');
    assert.match(out[0], /cookie salt in the users db changed/);
    assert.equal(out.at(-1), 'ERR bob');
  });
});
