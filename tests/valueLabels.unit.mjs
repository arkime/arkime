// Copyright Andy Wick
// SPDX-License-Identifier: Apache-2.0
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { createValueLabels } from '../viewer/vueapp/src/components/detections/valueLabels.js';

const FIELD = 'detection.rule';

function setup (opts = {}) {
  const calls = [];
  const retries = [];
  let clock = 0;
  let fail = false;
  let cluster = '';
  const names = opts.names || { a: 'Rule A', b: 'Rule B' };
  const labels = createValueLabels({
    fields: [FIELD],
    scope: () => cluster,
    skip: opts.skip,
    batch: opts.batch,
    retryMs: opts.retryMs,
    maxRetryMs: opts.maxRetryMs,
    setRetry: (fn, ms) => { retries.push({ fn, ms }); return retries.length; },
    missingMs: opts.missingMs,
    maxMissingMs: opts.maxMissingMs,
    now: () => clock,
    lookup: async (ids, s) => {
      calls.push({ ids: [...ids], scope: s });
      if (fail) { throw new Error('down'); }
      return Object.fromEntries(ids.filter(id => names[id]).map(id => [id, `${names[id]}${s ? `@${s}` : ''}`]));
    }
  });
  return {
    ...labels,
    calls,
    retries,
    retry: () => retries.shift().fn(),
    tick: (ms) => { clock += ms; },
    names,
    setFail: (v) => { fail = v; },
    setCluster: (v) => { cluster = v; }
  };
}

describe('valueLabels', () => {
  test('other fields and empty values are left alone', async () => {
    const l = setup();
    assert.equal(l.valueLabel('ip.src', 'a'), 'a');
    assert.equal(l.valueLabel(FIELD, ''), '');
    assert.equal(l.valueLabel(FIELD, undefined), undefined);
    await l.settled();
    assert.equal(l.calls.length, 0);
    assert.equal(l.hasValueLabels(FIELD), true);
    assert.equal(l.hasValueLabels('ip.src'), false);
  });

  test('one lookup for a render, then the names', async () => {
    const l = setup();
    assert.equal(l.valueLabel(FIELD, 'a'), 'a');
    assert.equal(l.valueLabel(FIELD, 'b'), 'b');
    assert.equal(l.valueLabel(FIELD, 'c'), 'c');
    assert.equal(l.valueLabel(FIELD, 'a'), 'a');
    await l.settled();
    assert.deepEqual(l.calls, [{ ids: ['a', 'b', 'c'], scope: '' }]);
    assert.equal(l.valueLabel(FIELD, 'a'), 'Rule A');
    assert.equal(l.valueTitle(FIELD, 'a'), 'a');
    assert.equal(l.valueLabel(FIELD, 'c'), 'c', 'no name shows the id');
    assert.equal(l.valueTitle(FIELD, 'c'), undefined);
    assert.equal(l.valueLabelsVersion.value, 1);
    await l.settled();
    assert.equal(l.calls.length, 1, 'answered ids are not asked again');
  });

  test('values asked for during a lookup get a lookup of their own', async () => {
    const l = setup();
    l.valueLabel(FIELD, 'a');
    await new Promise(resolve => setTimeout(resolve, 0));
    l.valueLabel(FIELD, 'b');
    await l.settled();
    assert.deepEqual(l.calls.map(c => c.ids), [['a'], ['b']]);
    assert.equal(l.valueLabel(FIELD, 'b'), 'Rule B');
  });

  test('lookups are cut into batches', async () => {
    const l = setup({ batch: 2 });
    for (const id of ['a', 'b', 'c', 'd', 'e']) { l.valueLabel(FIELD, id); }
    await l.settled();
    assert.deepEqual(l.calls.map(c => c.ids), [['a', 'b'], ['c', 'd'], ['e']]);
    assert.equal(l.valueLabelsVersion.value, 3);
  });

  test('skip looks nothing up', async () => {
    const l = setup({ skip: () => true });
    assert.equal(l.valueLabel(FIELD, 'a'), 'a');
    await l.settled();
    assert.equal(l.calls.length, 0);
  });

  test('a failed lookup is asked again once the retry redraws', async () => {
    const l = setup();
    l.setFail(true);
    l.valueLabel(FIELD, 'a');
    await l.settled();
    assert.equal(l.calls.length, 1);
    assert.equal(l.valueLabel(FIELD, 'a'), 'a');
    await l.settled();
    assert.equal(l.calls.length, 1, 'not asked again before the retry');
    assert.equal(l.valueLabelsVersion.value, 0);
    assert.equal(l.retries.length, 1);

    l.setFail(false);
    l.retry();
    assert.equal(l.valueLabelsVersion.value, 1, 'the retry bumps the version to redraw');
    assert.equal(l.calls.length, 1, 'nothing is asked until something shows it');
    l.valueLabel(FIELD, 'a');
    await l.settled();
    assert.equal(l.calls.length, 2);
    assert.equal(l.valueLabel(FIELD, 'a'), 'Rule A');
  });

  test('retries back off while lookups keep failing', async () => {
    const l = setup({ retryMs: 10, maxRetryMs: 50 });
    l.setFail(true);
    const waits = [];
    for (let i = 0; i < 5; i++) {
      l.valueLabel(FIELD, 'a');
      await l.settled();
      assert.equal(l.retries.length, 1, 'one retry at a time');
      waits.push(l.retries[0].ms);
      l.retry();
    }
    assert.deepEqual(waits, [10, 20, 40, 50, 50]);

    l.setFail(false);
    l.valueLabel(FIELD, 'b');
    await l.settled();
    l.setFail(true);
    l.valueLabel(FIELD, 'c');
    await l.settled();
    assert.equal(l.retries[0].ms, 10, 'a success starts the wait over');
  });

  test('one retry for a whole failed lookup', async () => {
    const l = setup({ batch: 1 });
    l.setFail(true);
    for (const id of ['a', 'b', 'c']) { l.valueLabel(FIELD, id); }
    await l.settled();
    assert.equal(l.calls.length, 3);
    assert.equal(l.retries.length, 1);
  });

  test('a value with no name is asked again after a growing wait', async () => {
    const l = setup({ missingMs: 100, maxMissingMs: 250 });
    l.valueLabel(FIELD, 'new');
    await l.settled();
    assert.equal(l.calls.length, 1);

    l.tick(99);
    assert.equal(l.valueLabel(FIELD, 'new'), 'new');
    await l.settled();
    assert.equal(l.calls.length, 1, 'not before the wait');

    const asks = [];
    for (const wait of [1, 200, 250, 250]) {
      l.tick(wait);
      l.valueLabel(FIELD, 'new');
      l.valueLabel(FIELD, 'new');
      await l.settled();
      asks.push(l.calls.length);
    }
    assert.deepEqual(asks, [2, 3, 4, 5], 'asked once each time the wait (100, 200, 250, 250) is up');

    l.names.new = 'New rule';
    l.tick(250);
    l.valueLabel(FIELD, 'new');
    await l.settled();
    assert.equal(l.valueLabel(FIELD, 'new'), 'New rule');
    l.tick(10000);
    l.valueLabel(FIELD, 'new');
    await l.settled();
    assert.equal(l.calls.length, 6, 'a found name is not asked again');
  });

  test('names are kept per cluster', async () => {
    const l = setup();
    l.valueLabel(FIELD, 'a');
    await l.settled();
    assert.equal(l.valueLabel(FIELD, 'a'), 'Rule A');

    l.setCluster('east');
    assert.equal(l.valueLabel(FIELD, 'a'), 'a');
    await l.settled();
    assert.deepEqual(l.calls.at(-1), { ids: ['a'], scope: 'east' });
    assert.equal(l.valueLabel(FIELD, 'a'), 'Rule A@east');

    l.setCluster('');
    assert.equal(l.valueLabel(FIELD, 'a'), 'Rule A');
  });
});
