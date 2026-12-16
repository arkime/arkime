// Copyright Andy Wick
// SPDX-License-Identifier: Apache-2.0
import { test, describe, beforeEach, afterEach } from 'node:test';
import assert from 'node:assert/strict';
import { rangeTimes, rangeCronStart } from '../viewer/vueapp/src/components/hunt/range.js';

const NOW = 1797450000; // seconds

describe('hunt box time ranges', () => {
  let realNow;
  beforeEach(() => {
    realNow = Date.now;
    Date.now = () => NOW * 1000;
  });
  afterEach(() => { Date.now = realNow; });

  test('a preset is hours back from now', () => {
    assert.deepEqual(rangeTimes({ range: '24' }), { startTime: NOW - 86400, stopTime: NOW });
    assert.deepEqual(rangeTimes({ range: '0.25' }), { startTime: NOW - 900, stopTime: NOW });
  });

  test('all starts at 0, now starts and stops now', () => {
    assert.deepEqual(rangeTimes({ range: '-1' }), { startTime: 0, stopTime: NOW });
    assert.deepEqual(rangeTimes({ range: 'now' }), { startTime: NOW, stopTime: NOW });
  });

  test('a custom range keeps its times, a watch\'s custom start stops now', () => {
    assert.deepEqual(rangeTimes({ range: 'custom', startTime: 100, stopTime: 200 }), { startTime: 100, stopTime: 200 });
    assert.deepEqual(rangeTimes({ range: 'custom', startTime: 100 }), { startTime: 100, stopTime: NOW });
  });

  test('a periodic query gets an exact startTime only for a typed start', () => {
    assert.deepEqual(rangeCronStart({ range: 'custom', startTime: 12345.6 }), { startTime: 12345 });
    assert.deepEqual(rangeCronStart({ range: 'now' }), { since: 0 });
    assert.deepEqual(rangeCronStart({ range: '-1' }), { since: -1 });
    assert.deepEqual(rangeCronStart({ range: '168' }), { since: 168 });
  });
});
