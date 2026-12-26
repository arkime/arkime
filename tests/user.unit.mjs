/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests for writing only some fields of a user, against a SQLite users db.
Run with `npm run test:unit`.
*/
import { test, describe, before } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';

const cjsRequire = createRequire(import.meta.url);
const User = cjsRequire('../common/user.js');
const Auth = cjsRequire('../common/auth.js');
const ArkimeDb = cjsRequire('../common/arkimeDb.js');
const ArkimeConfig = cjsRequire('../common/arkimeConfig.js');

const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'user-unit-'));

const getUser = (userId) => new Promise((resolve, reject) => {
  User.getUser(userId, (err, user) => err ? reject(err) : resolve(user));
});
const stored = async (userId) => (await User.getAllUsers()).find(u => u.userId === userId);

describe('user field updates', () => {
  before(async () => {
    const file = path.join(tmp, 'config.ini');
    fs.writeFileSync(file, '[default]\nauthMode=digest\npasswordSecret=unit\n');
    await ArkimeConfig.initialize({ defaultConfigFile: file, defaultSections: 'default' });
    await Auth.initialize({});
    User.initialize({ url: `sqlite://${tmp}/users.db`, noUsersCheck: true });
    await User.setUser('bob', { userId: 'bob', userName: 'Bob', enabled: true, expression: 'port == 80', emailSearch: true, roles: ['arkimeUser'], settings: { theme: 'dark', logo: 'x' } });
  });

  test('UNSET_FIELD is the collection UNSET', () => {
    assert.equal(User.UNSET_FIELD, ArkimeDb.UNSET);
  });

  test('undefined leaves a field alone and UNSET_FIELD removes it', async () => {
    assert.equal(await User.updateUser('bob', { enabled: false, expression: undefined, emailSearch: User.UNSET_FIELD }), true);
    const doc = await stored('bob');
    assert.equal(doc.enabled, false);
    assert.equal(doc.expression, 'port == 80');
    assert.equal('emailSearch' in doc, false);
  });

  test('an object field is replaced whole', async () => {
    await User.updateUser('bob', { settings: { theme: 'light' } });
    assert.deepEqual((await stored('bob')).settings, { theme: 'light' });
  });

  test('roles keep createEnabled in step', async () => {
    await User.updateUser('bob', { roles: ['arkimeUser', 'usersAdmin'] });
    assert.equal((await stored('bob')).createEnabled, true);
    await User.updateUser('bob', { roles: ['arkimeUser'] });
    assert.equal((await stored('bob')).createEnabled, false);
    await User.updateUser('bob', { createEnabled: true });
    await User.updateUser('bob', { roles: User.UNSET_FIELD });
    const doc = await stored('bob');
    assert.equal('roles' in doc, false);
    assert.equal('createEnabled' in doc, false, 'a stale createEnabled would bring back usersAdmin');
    await User.updateUser('bob', { roles: ['arkimeUser'] });
  });

  test('saveFields sets the object and the db', async () => {
    const user = await getUser('bob');
    assert.equal(await User.saveFields(user, { userName: 'Robert', expression: User.UNSET_FIELD, hidePcap: undefined }), true);
    assert.equal(user.userName, 'Robert');
    assert.equal('expression' in user, false);
    const doc = await stored('bob');
    assert.equal(doc.userName, 'Robert');
    assert.equal('expression' in doc, false);
    assert.equal('hidePcap' in doc, false);
  });

  test('saveFields never recreates a deleted user', async () => {
    await User.setUser('gone', { userId: 'gone', userName: 'Gone', enabled: true });
    const user = await getUser('gone');
    await User.deleteUser('gone');
    assert.equal(await User.saveFields(user, { enabled: false }), false);
    assert.equal(await stored('gone'), undefined);

    const mode = Auth.mode;
    Auth.mode = 'anonymous';
    try {
      assert.equal(await User.saveFields(user, { enabled: false }), false, 'only the anonymous user is saved whole');
      assert.equal(await stored('gone'), undefined);

      const anon = Object.assign(new User(), { userId: 'anonymous', enabled: true, settings: {} });
      assert.equal(await User.saveFields(anon, { settings: { theme: 'dark' } }), true);
      assert.deepEqual((await stored('anonymous')).settings, { theme: 'dark' });
    } finally {
      Auth.mode = mode;
    }
  });
});

describe('roles', () => {
  const role = (userId, fields) => User.setUser(userId, { userId, userName: userId, enabled: true, roles: [], ...fields });
  const create = async (userId, roles) => {
    const admin = await getUser('rolesadmin');
    return new Promise((resolve) => {
      const res = { json: resolve, serverError: (code, text, i18n) => resolve({ success: false, text, i18n }) };
      User.apiCreateUser({ user: admin, method: 'POST', body: { userId, userName: userId, enabled: true, roles } }, res);
    });
  };

  before(async () => {
    await User.setUser('rolesadmin', { userId: 'rolesadmin', userName: 'x', enabled: true, roles: ['usersAdmin'] });
  });

  test('a role that would close a circle is refused when the other role was missing', async () => {
    assert.equal((await create('role:c1', ['role:c2'])).success, true, 'c2 does not exist yet');
    assert.equal((await create('role:c2', ['role:c1'])).i18n, 'api.users.circularRoles');
    assert.equal((await create('role:c2', ['role:c3'])).success, true);
    assert.equal((await create('role:c3', ['role:c1'])).i18n, 'api.users.circularRoles', 'through two roles');
  });

  test('users of roles already stored in a circle load with what all of them give', async () => {
    await role('role:r1', { roles: ['role:r2'], expression: 'port == 1', hideStats: true });
    await role('role:r2', { roles: ['role:r1', 'arkimeUser'], expression: 'port == 2', timeLimit: 5, packetSearch: true });
    for (const [userId, roles] of [['inr1', ['role:r1']], ['inr2', ['role:r2']]]) {
      await User.setUser(userId, { userId, userName: userId, enabled: true, roles });
      User.flushCache();
      const user = await getUser(userId);
      assert.deepEqual([...await user.getRoles()].sort(), ['arkimeUser', 'role:r1', 'role:r2']);
      assert.match(user.getExpression(), /port == 1/);
      assert.match(user.getExpression(), /port == 2/);
      assert.equal(user.getPermission('hideStats'), true);
      assert.equal(user.getPermission('packetSearch'), true);
      assert.equal(user.getPermission('emailSearch'), false);
    }
    await User.deleteUser('role:r1');
  });

  test("a role's own setting wins over what its roles have, disabled and missing roles give nothing", async () => {
    await role('role:low', { hidePcap: true, hideFiles: true, emailSearch: true });
    await role('role:mid', { roles: ['role:low'], hidePcap: false });
    await role('role:off', { enabled: false, hideStats: true });
    await User.setUser('nested', { userId: 'nested', userName: 'x', enabled: true, emailSearch: false, roles: ['role:mid', 'role:off', 'role:missing'] });
    let user = await getUser('nested');
    assert.equal(user.getPermission('hidePcap'), false, 'role:mid says no');
    assert.equal(user.getPermission('hideFiles'), true, 'from role:low through role:mid');
    assert.equal(user.getPermission('emailSearch'), false, "the user's own");
    assert.equal(user.getPermission('hideStats'), false);

    // a change to a role is seen, not a cached copy
    await User.updateUser('role:low', { hideFiles: false });
    user = await getUser('nested');
    assert.equal(user.getPermission('hideFiles'), false);
  });
});

describe('TOTP', () => {
  const otplib = createRequire(cjsRequire.resolve('../common/user.js'))('otplib');
  const now = Math.floor(Date.now() / 1000);
  const code = (secret, epoch = now) => otplib.generateSync({ secret, algorithm: 'sha1', digits: 6, period: 30, epoch });
  const totpUser = (userId, secret) => Object.assign(new User(), { userId, enabled: true, totpSecret: Auth.totp2store(secret) });

  test('a code works once, and none from before it', () => {
    const secret = otplib.generateSecret();
    const user = totpUser('totp1', secret);
    assert.equal(user.verifyTotp(code(secret)), true);
    assert.equal(user.verifyTotp(code(secret)), false);
    assert.equal(user.verifyTotp(code(secret, now - 30)), false);
    assert.equal(user.verifyTotp(code(secret, now + 30)), true, 'the next one does');
  });

  test('a used code only counts for its user', () => {
    const secret = otplib.generateSecret();
    assert.equal(totpUser('totp2', secret).verifyTotp(code(secret)), true);
    assert.equal(totpUser('totp3', secret).verifyTotp(code(secret)), true);
  });
});
