/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests for playing a hunt, how many items a user can save and reading pages ahead. Run with `npm run test:unit`.
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';

const cjsRequire = createRequire(import.meta.url);
const Db = cjsRequire('../viewer/db.js');
const HuntAPIs = cjsRequire('../viewer/apiHunts.js');
const ViewerUtils = cjsRequire('../viewer/viewerUtils.js');

// Plays a hunt that has status, resolves with the answer and what was saved
async function play (huntStatus) {
  const { getHunt, updateHunt } = Db;
  const saved = [];
  Db.getHunt = async () => ({ status: huntStatus });
  Db.updateHunt = async (id, fields) => { saved.push(fields); };
  try {
    const answer = await new Promise(resolve => {
      HuntAPIs.playHunt(
        { params: { id: 'h1' }, query: {} },
        { json: resolve, serverError: (code, text, i18n) => resolve({ code, i18n }) }
      );
    });
    return { answer, saved };
  } finally {
    Object.assign(Db, { getHunt, updateHunt });
  }
}

describe('play a hunt', () => {
  for (const huntStatus of ['running', 'queued']) {
    test(`one that is ${huntStatus} is refused`, async () => {
      const { answer, saved } = await play(huntStatus);
      assert.deepEqual(answer, { code: 403, i18n: 'api.hunts.alreadyRunning' });
      assert.deepEqual(saved, []);
    });
  }

  for (const huntStatus of ['paused', 'waiting']) {
    test(`one that is ${huntStatus} is queued`, async () => {
      const { answer, saved } = await play(huntStatus);
      assert.equal(answer.success, true);
      assert.deepEqual(saved, [{ status: 'queued' }]);
    });
  }
});

describe('saveNew', () => {
  const req = (admin) => ({ user: { hasRole: (role) => admin && role === 'arkimeAdmin' } });

  // Saves 20 at once for a user that has all but 5, returns how many were saved
  async function saveMany (admin) {
    let have = ViewerUtils.MAX_SAVED - 5;
    const ids = await Promise.all(Array.from({ length: 20 }, () => ViewerUtils.saveNew(req(admin), 'view u', async () => have, async () => {
      await new Promise(resolve => setImmediate(resolve));
      return `id${++have}`;
    })));
    return ids.filter(id => id !== undefined).length;
  }

  test('many at once stop at the limit', async () => { assert.equal(await saveMany(false), 5); });
  test('an admin has no limit', async () => { assert.equal(await saveMany(true), 20); });

  test('one that fails does not stop the next', async () => {
    const bad = ViewerUtils.saveNew(req(), 'view v', async () => 0, async () => { throw new Error('no'); });
    const good = ViewerUtils.saveNew(req(), 'view v', async () => 0, async () => 'id');
    await assert.rejects(bad, /no/);
    assert.equal(await good, 'id');
  });
});

test('tooBigToSave lets one that already was too big change when it does not grow', () => {
  const big = { a: 'x'.repeat(ViewerUtils.MAX_SAVED_BYTES) };
  assert.equal(ViewerUtils.tooBigToSave({ a: 1 }), false);
  assert.equal(ViewerUtils.tooBigToSave(big), true);
  assert.equal(ViewerUtils.tooBigToSave(big, big), false);
  assert.equal(ViewerUtils.tooBigToSave({ a: big.a + 'x' }, big), true);
});

describe('saveOwned', () => {
  const req = (admin) => ({ user: { hasRole: (role) => admin && role === 'arkimeAdmin' } });
  const save = async (admin, owner, oldOwner, have) => {
    let saves = 0;
    const saved = await ViewerUtils.saveOwned(req(admin), 'view', owner, oldOwner, async () => have, async () => { saves++; });
    assert.equal(saves, saved ? 1 : 0);
    return saved;
  };

  test('a new owner needs room', async () => {
    assert.equal(await save(false, 'b', 'a', ViewerUtils.MAX_SAVED - 1), true);
    assert.equal(await save(false, 'b', 'a', ViewerUtils.MAX_SAVED), false);
  });
  test('the same owner does not', async () => { assert.equal(await save(false, 'a', 'a', ViewerUtils.MAX_SAVED + 5), true); });
  test('an admin can always', async () => { assert.equal(await save(true, 'b', 'a', ViewerUtils.MAX_SAVED), true); });
});

describe('readAhead', () => {
  // Pages from a scroll that expires when it isn't read for ms
  async function * expiring (pages, ms) {
    let last = Date.now();
    for (let i = 0; i < pages; i++) {
      if (Date.now() - last > ms) { throw new Error('expired'); }
      last = Date.now();
      yield i;
    }
  }
  const sleep = (ms) => new Promise(resolve => setTimeout(resolve, ms));

  test('a slow reader gets every page in order', async () => {
    const got = [];
    for await (const page of ViewerUtils.readAhead(expiring(6, 300), 50)) {
      got.push(page);
      if (page < 2) { await sleep(500); }
    }
    assert.deepEqual(got, [0, 1, 2, 3, 4, 5]);
  });

  test('an error comes after the pages before it', async () => {
    const got = [];
    await assert.rejects(async () => {
      for await (const page of ViewerUtils.readAhead((async function * () { yield 1; yield 2; throw new Error('bad'); })(), 10)) {
        got.push(page);
        await sleep(60);
      }
    }, /bad/);
    assert.deepEqual(got, [1, 2]);
  });
});
