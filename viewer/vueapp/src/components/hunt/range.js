/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

The time range of a create box (a hunt or a watch), as RangePicker keeps it:
{ range, startTime, stopTime }, range is hours as a string, '-1' for all,
'now' (a watch's start) or 'custom'; times are seconds.
*/

/**
 * The start and stop seconds a range means right now; a preset moves with
 * the clock, so resolve it again just before using it.
 */
export function rangeTimes (value) {
  const now = Math.floor(Date.now() / 1000);
  if (value.range === 'custom') {
    return { startTime: value.startTime, stopTime: value.stopTime ?? now };
  }
  if (value.range === 'now') { return { startTime: now, stopTime: now }; }
  if (value.range === '-1') { return { startTime: 0, stopTime: now }; }
  return { startTime: now - Math.round(parseFloat(value.range) * 3600), stopTime: now };
}

/**
 * Where a periodic query starts, as the cron API takes it: an exact startTime
 * for a typed time, otherwise since in hours back (0 now, -1 the oldest session)
 */
export function rangeCronStart (value) {
  if (value.range === 'custom') { return { startTime: Math.floor(value.startTime) }; }
  if (value.range === 'now') { return { since: 0 }; }
  if (value.range === '-1') { return { since: -1 }; }
  return { since: Math.round(parseFloat(value.range)) };
}
