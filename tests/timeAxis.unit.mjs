/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests for a time graph's x axis labels
(viewer/vueapp/src/components/visualizations/timeAxis.js). Run with
`npm run test:unit`.
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';

const { timeAxisLabels } = await import('../viewer/vueapp/src/components/visualizations/timeAxis.js');

const HOUR = 3600;
const DAY = 24 * HOUR;
// local times, as the graph's tzDate gives them
const at = (y, mo, d, h = 0, mi = 0, s = 0) => new Date(y, mo - 1, d, h, mi, s);

describe('time axis labels', () => {
  test('two weeks of 12 hour ticks: the date at midnight, the time between', () => {
    assert.deepEqual(
      timeAxisLabels([at(2026, 11, 20, 12), at(2026, 11, 21), at(2026, 11, 21, 12), at(2026, 11, 22)], 12 * HOUR),
      ['12pm', '11/21', '12pm', '11/22']);
  });

  test('a day of hourly ticks', () => {
    assert.deepEqual(
      timeAxisLabels([at(2026, 11, 21, 22), at(2026, 11, 21, 23), at(2026, 11, 22), at(2026, 11, 22, 1), at(2026, 11, 22, 13)], HOUR),
      ['10pm', '11pm', '11/22', '1am', '1pm']);
  });

  test('minutes and seconds', () => {
    assert.deepEqual(timeAxisLabels([at(2026, 11, 21, 9, 5), at(2026, 11, 21, 9, 10)], 5 * 60), ['9:05am', '9:10am']);
    assert.deepEqual(timeAxisLabels([at(2026, 11, 21, 15, 5, 30), at(2026, 11, 22)], 30), ['3:05:30pm', '11/22']);
  });

  test('daily ticks are dates, the year on the first of January', () => {
    assert.deepEqual(timeAxisLabels([at(2026, 12, 31), at(2027, 1, 1), at(2027, 1, 2)], DAY), ['12/31', '1/1/27', '1/2']);
    assert.deepEqual(timeAxisLabels([at(2026, 12, 31, 12), at(2027, 1, 1)], 12 * HOUR), ['12pm', '1/1/27']);
  });

  test('months, the year in January, and years', () => {
    assert.deepEqual(timeAxisLabels([at(2026, 11, 1), at(2026, 12, 1), at(2027, 1, 1), at(2027, 2, 1)], 30 * DAY), ['Nov', 'Dec', '2027', 'Feb']);
    assert.deepEqual(timeAxisLabels([at(2025, 1, 1), at(2026, 1, 1)], 365 * DAY), ['2025', '2026']);
  });
});
