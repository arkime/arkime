/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests for what gets a login session. Run with `npm run test:unit`.
*/
import { test, describe, before, after } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
import fs from 'node:fs';
import http from 'node:http';
import os from 'node:os';
import path from 'node:path';

const cjsRequire = createRequire(import.meta.url);
const Auth = cjsRequire('../common/auth.js');
const User = cjsRequire('../common/user.js');
const ArkimeConfig = cjsRequire('../common/arkimeConfig.js');
const ArkimeDb = cjsRequire('../common/arkimeDb.js');
const ArkimeUtil = cjsRequire('../common/arkimeUtil.js');
const express = createRequire(cjsRequire.resolve('../common/auth.js'))('express');

const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'authsession-unit-'));

describe('form authMode', () => {
  let server;
  const get = (url, headers, body) => new Promise((resolve, reject) => {
    const req = http.request({ host: '127.0.0.1', port: server.address().port, path: url, method: body ? 'POST' : 'GET', headers, agent: false }, (res) => {
      let text = '';
      res.on('data', c => { text += c; });
      res.on('end', () => resolve({ code: res.statusCode, text, cookie: res.headers['set-cookie']?.map(c => c.split(';')[0]).join('; ') }));
    });
    req.on('error', reject);
    req.end(body);
  });

  before(async () => {
    const file = path.join(tmp, 'config.ini');
    fs.writeFileSync(file, `[default]\nauthMode=form\npasswordSecret=pw\nserverSecret=srv\nauthCookieSecure=false\nusersDbUrl=sqlite://${tmp}/users.db\n`);
    await ArkimeConfig.initialize({ defaultConfigFile: file, defaultSections: 'default' });
    const app = express();
    Auth.app(app);
    await Auth.initialize({ s2s: true, basePath: '/' });
    User.initialize({ url: `sqlite://${tmp}/users.db`, noUsersCheck: true });
    await User.setUser('boss', { userId: 'boss', userName: 'Boss', enabled: true, webEnabled: true, passStore: Auth.pass2store('boss', 'long-pass-1'), roles: ['superAdmin'] });
    app.post('/api/whose', ArkimeUtil.jsonParser, async (req, res) => res.json({ user: ArkimeDb.currentUser() }));
    app.use((req, res) => res.json({ user: req.user.userId }));
    server = http.createServer(app);
    await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
  });

  after(() => {
    server?.close();
    fs.rmSync(tmp, { recursive: true, force: true });
    setImmediate(() => process.exit());
  });

  test('a server to server token is good for its request and nothing after it', async () => {
    const options = {};
    Auth.addS2SAuth(options, { userId: 'boss' }, 'node1', '/api/node1/stats');
    const token = options.headers['x-arkime-auth'];

    const first = await get('/api/node1/stats', { 'x-arkime-auth': token });
    assert.equal(first.code, 200);
    assert.deepEqual(JSON.parse(first.text), { user: 'boss' });

    assert.equal((await get('/api/users', first.cookie ? { cookie: first.cookie } : {})).code, 302, 'its cookie is not logged in');
  });

  test('logging in still gets a session', async () => {
    const login = await get('/api/login', { 'content-type': 'application/x-www-form-urlencoded' }, 'username=boss&password=long-pass-1');
    assert.ok(login.cookie, `${login.code} ${login.text}`);
    const res = await get('/api/users', { cookie: login.cookie });
    assert.equal(res.code, 200);
    assert.deepEqual(JSON.parse(res.text), { user: 'boss' });

    // Slow searches take turns by user, which reading a body must not lose
    const whose = await get('/api/whose', { cookie: login.cookie, 'content-type': 'application/json' }, JSON.stringify({ a: 'x'.repeat(200000) }));
    assert.deepEqual(JSON.parse(whose.text), { user: 'boss' });
  });
});
