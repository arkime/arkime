/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

The navbar's Detections dot. eshealth gives the newest detection at each severity,
1 high to 4 info, and the browser keeps the newest one there was when the user last
went to the Detections page.
*/

export const SEVERITY_COLORS = { 1: 'error', 2: 'warning', 3: 'info', 4: 'secondary' };

// The detectionsDot setting, the lowest severity that shows the dot
export const DOT_SETTINGS = ['high', 'medium', 'low', 'info', 'off'];
export const DOT_DEFAULT = 'medium';

/**
 * @param {Object} latest severity 1 to 4 to the ms of its newest detection, 0 for none
 * @returns {number} the newest of them, 0 for none
 */
export function newestDetection (latest) {
  return Math.max(0, ...[1, 2, 3, 4].map(s => Number(latest?.[s]) || 0));
}

/**
 * @param {Object} latest severity 1 to 4 to the ms of its newest detection
 * @param {number} seen the newest detection when the user last went to the page
 * @param {string} setting the detectionsDot setting
 * @returns {number} the highest severity with a detection since seen, 0 for no dot
 */
export function dotSeverity (latest, seen, setting) {
  const min = DOT_SETTINGS.indexOf(setting) + 1 || DOT_SETTINGS.indexOf(DOT_DEFAULT) + 1;
  if (!latest || min > 4) { return 0; }
  for (let s = 1; s <= min; s++) {
    if ((Number(latest[s]) || 0) > seen) { return s; }
  }
  return 0;
}
