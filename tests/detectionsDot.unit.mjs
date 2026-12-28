// Copyright Andy Wick
// SPDX-License-Identifier: Apache-2.0
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { dotSeverity, newestDetection, SEVERITY_COLORS } from '../viewer/vueapp/src/components/detections/detectionsDot.js';

const latest = { 1: 100, 2: 300, 3: 500, 4: 700 };

describe('Detections dot', () => {
  test('the newest detection of any severity', () => {
    assert.equal(newestDetection(latest), 700);
    assert.equal(newestDetection({ 1: 0, 2: 0, 3: 0, 4: 0 }), 0);
    assert.equal(newestDetection(undefined), 0);
  });

  test('the highest severity newer than seen, at or above the setting', () => {
    assert.equal(dotSeverity(latest, 50, 'info'), 1);
    assert.equal(dotSeverity(latest, 200, 'info'), 2);
    assert.equal(dotSeverity(latest, 200, 'high'), 0);
    assert.equal(dotSeverity(latest, 400, 'medium'), 0);
    assert.equal(dotSeverity(latest, 400, 'low'), 3);
    assert.equal(dotSeverity(latest, 700, 'info'), 0);
  });

  test('off never shows, an unknown or missing setting is medium', () => {
    assert.equal(dotSeverity(latest, 0, 'off'), 0);
    assert.equal(dotSeverity(latest, 200, undefined), 2);
    assert.equal(dotSeverity(latest, 400, 'bogus'), 0);
    assert.equal(dotSeverity(undefined, 0, 'info'), 0);
  });

  test('every severity has a color', () => {
    for (const s of [1, 2, 3, 4]) { assert.ok(SEVERITY_COLORS[s], s); }
  });
});
