/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests for who sees what the ES tasks are searching for. Run with `npm run test:unit`.
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';

const cjsRequire = createRequire(import.meta.url);
const Db = cjsRequire('../viewer/db.js');
const StatsAPIs = cjsRequire('../viewer/apiStats.js');

describe('estasks', () => {
  const getTasks = async (t, roles) => {
    t.mock.method(Db, 'tasks', async () => ({
      body: { tasks: { 'n:1': { action: 'search', description: 'the query', headers: { 'X-Opaque-Id': 'bob::1' } } } }
    }));
    let sent;
    await StatsAPIs.getESTasks({ query: {}, user: { hasRole: role => roles.includes(role) } }, { send: (data) => { sent = data; } });
    return sent.data[0];
  };

  test('a dbAdmin has the description', async (t) => {
    const task = await getTasks(t, ['dbAdmin']);
    assert.equal(task.description, 'the query');
    assert.equal(task.user, 'bob');
  });

  test('others only have who runs it', async (t) => {
    const task = await getTasks(t, ['arkimeAdmin']);
    assert.equal(task.description, undefined);
    assert.equal(task.headers, undefined);
    assert.equal(task.user, 'bob');
  });
});
