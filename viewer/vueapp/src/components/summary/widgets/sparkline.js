/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

A trend line's SVG path: [[time, value], ...] drawn across a 100 x 24 box
(viewBox="0 0 100 24", preserveAspectRatio="none"), the largest value near
the top, 0 at the bottom. Shared by the metric widget's line under its
number and a table's line in each row. Pure JS: no Vue.
*/

export const SPARK_WIDTH = 100;
export const SPARK_HEIGHT = 24;

/**
 * @param {Array} points - [[time, value], ...] in time order
 * @returns {string} the path's d, '' when there are fewer than two points
 */
export function sparkPath (points) {
  if (!Array.isArray(points) || points.length < 2) { return ''; }
  const max = Math.max(...points.map(p => p[1] || 0), 0) || 1;
  const t0 = points[0][0];
  const span = (points[points.length - 1][0] - t0) || 1;
  return points.map(([ts, v], i) =>
    `${i ? 'L' : 'M'}${((ts - t0) / span * SPARK_WIDTH).toFixed(2)},${(SPARK_HEIGHT - ((v || 0) / max) * (SPARK_HEIGHT - 2)).toFixed(2)}`
  ).join(' ');
}

/**
 * A series laid out on its graph's time grid (xmin to xmax, a point every
 * interval seconds), a missing bucket as 0, so every row's line spans the
 * same time and a quiet stretch reads as one.
 * @param {Array} points - [[time ms, value], ...]
 * @param {object} graph - { xmin, xmax (ms), interval (seconds) }
 * @returns {Array} [[time ms, value], ...]
 */
export function onGrid (points, { xmin, xmax, interval } = {}) {
  const step = (interval > 0 ? interval : 60) * 1000;
  if (!Number.isFinite(xmin) || !Number.isFinite(xmax) || xmax < xmin || (xmax - xmin) / step > 5000) { return points || []; }
  const n = Math.floor((xmax - xmin) / step) + 1;
  const values = new Array(n).fill(0);
  for (const [t, v] of (points || [])) {
    const i = Math.floor((t - xmin) / step);
    if (i >= 0 && i < n) { values[i] += v || 0; }
  }
  return values.map((v, i) => [xmin + i * step, v]);
}
