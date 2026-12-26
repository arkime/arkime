/*
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0

The gauge widget's shapes (viewModes GAUGE_SHAPES): where each draws its
track, its value up to a fraction of the track, its threshold ticks and its
two lines of text, in its own SVG box. Pure JS: no DOM.
*/

// the track's stroke, a threshold tick reaches this far past it on each side
const TICK = 11;

// an arc around (cx, cy) of radius r, starting at angle a0 (radians, counter
// clockwise from 3 o'clock) and sweeping clockwise through `sweep` of them
const arcShape = ({ viewBox, cx, cy, r, a0, sweep, value, label }) => {
  const point = (angle, radius = r) => [cx + radius * Math.cos(angle), cy - radius * Math.sin(angle)];
  const angleAt = (frac) => a0 - frac * sweep;
  return {
    viewBox,
    value,
    label,
    // two arcs of half the sweep each, so a whole ring (start = end) still draws
    path (frac) {
      const f = Math.min(1, Math.max(0.001, frac));
      const [x0, y0] = point(a0);
      const [xm, ym] = point(angleAt(f / 2));
      const [x1, y1] = point(angleAt(f));
      return `M ${x0} ${y0} A ${r} ${r} 0 0 1 ${xm} ${ym} A ${r} ${r} 0 0 1 ${x1} ${y1}`;
    },
    tick (frac) {
      const [x1, y1] = point(angleAt(frac), r - TICK);
      const [x2, y2] = point(angleAt(frac), r + TICK);
      return { x1, y1, x2, y2 };
    }
  };
};

// a straight bar from (x0, y0) to (x1, y1)
const barShape = ({ viewBox, x0, y0, x1, y1, value, label }) => {
  const at = (frac) => [x0 + (x1 - x0) * frac, y0 + (y1 - y0) * frac];
  const across = y0 === y1; // a horizontal bar, its ticks are vertical
  return {
    viewBox,
    value,
    label,
    path (frac) {
      const [x, y] = at(Math.min(1, Math.max(0.001, frac)));
      return `M ${x0} ${y0} L ${x} ${y}`;
    },
    tick (frac) {
      const [x, y] = at(frac);
      return across ? { x1: x, y1: y - TICK, x2: x, y2: y + TICK } : { x1: x - TICK, y1: y, x2: x + TICK, y2: y };
    }
  };
};

const SHAPES = {
  // a half circle, left to right over the top, the number under its middle
  arc: arcShape({
    viewBox: '0 0 200 120', cx: 100, cy: 100, r: 80, a0: Math.PI, sweep: Math.PI,
    value: { x: 100, y: 96, anchor: 'middle' },
    label: { x: 100, y: 114, anchor: 'middle' }
  }),
  // three quarters of a circle, open at the bottom, the label in the gap
  major: arcShape({
    viewBox: '0 0 200 176', cx: 100, cy: 100, r: 80, a0: 1.25 * Math.PI, sweep: 1.5 * Math.PI,
    value: { x: 100, y: 110, anchor: 'middle' },
    label: { x: 100, y: 166, anchor: 'middle' }
  }),
  // a whole ring from the top, clockwise, the text inside it
  circle: arcShape({
    viewBox: '0 0 200 200', cx: 100, cy: 100, r: 80, a0: Math.PI / 2, sweep: 2 * Math.PI,
    value: { x: 100, y: 106, anchor: 'middle' },
    label: { x: 100, y: 126, anchor: 'middle' }
  }),
  // a bar left to right, the number over it and the label under it
  horizontal: barShape({
    viewBox: '0 0 240 92', x0: 16, y0: 54, x1: 224, y1: 54,
    value: { x: 120, y: 34, anchor: 'middle' },
    label: { x: 120, y: 84, anchor: 'middle' }
  }),
  // a bar bottom to top, the text beside it
  vertical: barShape({
    viewBox: '0 0 200 200', x0: 40, y0: 186, x1: 40, y1: 14,
    value: { x: 66, y: 106, anchor: 'start' },
    label: { x: 66, y: 124, anchor: 'start' }
  })
};

/**
 * A gauge shape's drawing: { viewBox, path(frac) (the track's start to frac
 * 0-1 of it, as an SVG path), tick(frac) ({ x1, y1, x2, y2 } across the
 * track there), value and label ({ x, y, anchor } of the text) }. An unknown
 * shape is the half circle arc.
 */
export function gaugeShape (shape) {
  return SHAPES[shape] || SHAPES.arc;
}
