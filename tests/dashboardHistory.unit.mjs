/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests for a dashboard's undo and redo history
(viewer/vueapp/src/components/summary/dashboardHistory.js). Run with
`npm run test:unit`.
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';

const { DashboardHistory, HISTORY_LIMIT } = await import('../viewer/vueapp/src/components/summary/dashboardHistory.js');

describe('DashboardHistory', () => {
  test('starts with nothing to undo or redo', () => {
    const h = new DashboardHistory();
    assert.equal(h.canUndo, false);
    assert.equal(h.canRedo, false);
    assert.equal(h.undo(), null);
    assert.equal(h.redo(), null);
  });

  test('the first record is only where undo stops', () => {
    const h = new DashboardHistory();
    assert.equal(h.record('a'), false);
    assert.equal(h.canUndo, false);
    assert.equal(h.record('b'), true);
    assert.equal(h.canUndo, true);
  });

  test('a save that changed nothing is not a step', () => {
    const h = new DashboardHistory();
    h.reset('a');
    assert.equal(h.record('a'), false);
    assert.equal(h.canUndo, false);
  });

  test('undo and redo walk the steps', () => {
    const h = new DashboardHistory();
    h.reset('a');
    h.record('b');
    h.record('c');
    assert.equal(h.undo(), 'b');
    assert.equal(h.undo(), 'a');
    assert.equal(h.undo(), null);
    assert.equal(h.canRedo, true);
    assert.equal(h.redo(), 'b');
    assert.equal(h.redo(), 'c');
    assert.equal(h.redo(), null);
    assert.equal(h.current, 'c');
  });

  test('an edit after an undo drops what could be redone', () => {
    const h = new DashboardHistory();
    h.reset('a');
    h.record('b');
    h.undo();
    assert.equal(h.record('x'), true);
    assert.equal(h.canRedo, false);
    assert.equal(h.undo(), 'a');
  });

  test('a save of what an undo showed is not a step', () => {
    const h = new DashboardHistory();
    h.reset('a');
    h.record('b');
    h.undo();
    assert.equal(h.record('a'), false);
    assert.equal(h.canRedo, true);
  });

  test('reset starts over', () => {
    const h = new DashboardHistory();
    h.reset('a');
    h.record('b');
    h.undo();
    h.reset('z');
    assert.equal(h.canUndo, false);
    assert.equal(h.canRedo, false);
    assert.equal(h.current, 'z');
  });

  test('keeps only the last limit steps', () => {
    const h = new DashboardHistory(3);
    h.reset('0');
    for (let i = 1; i <= 5; i++) { h.record(String(i)); }
    assert.equal(h.undo(), '4');
    assert.equal(h.undo(), '3');
    assert.equal(h.undo(), '2');
    assert.equal(h.undo(), null);
    assert.equal(HISTORY_LIMIT, 50);
  });
});
