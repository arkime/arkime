/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests for the gauge widget's shapes
(viewer/vueapp/src/components/summary/widgets/gaugeShapes.js).
Run with `npm run test:unit`.
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';

const { gaugeShape } = await import('../viewer/vueapp/src/components/summary/widgets/gaugeShapes.js');
const { GAUGE_SHAPES } = await import('../viewer/vueapp/src/components/summary/widgets/viewModes.js');

// the numbers of an SVG path, in order
const nums = (d) => d.match(/-?\d+(\.\d+)?(e-?\d+)?/g).map(Number);
const near = (a, b, msg) => assert.ok(Math.abs(a - b) < 1e-6, `${msg}: ${a} != ${b}`);
// an arc path's start and end points: after M, and the last two numbers
const ends = (d) => { const n = nums(d); return [[n[0], n[1]], [n[n.length - 2], n[n.length - 1]]]; };
// [x0, y0, x1, y1] of a viewBox
const box = (shape) => shape.viewBox.split(' ').map(Number);

describe('gaugeShape', () => {
  test('every shape has a drawing, an unknown one is the half circle', () => {
    for (const s of GAUGE_SHAPES) {
      const g = gaugeShape(s);
      assert.equal(typeof g.path, 'function', s);
      assert.equal(typeof g.tick, 'function', s);
      assert.ok(g.value && g.label, s);
    }
    assert.equal(gaugeShape('nope'), gaugeShape('arc'));
    assert.equal(gaugeShape(undefined), gaugeShape('arc'));
  });

  test('the half circle runs left to right over the top', () => {
    const [start, end] = ends(gaugeShape('arc').path(1));
    near(start[0], 20, 'start x'); near(start[1], 100, 'start y');
    near(end[0], 180, 'end x'); near(end[1], 100, 'end y');
    const [, half] = ends(gaugeShape('arc').path(0.5));
    near(half[0], 100, 'half x'); near(half[1], 20, 'half y');
  });

  test('the full ring ends where it starts, at the top, and half of it is at the bottom', () => {
    const g = gaugeShape('circle');
    const [start, end] = ends(g.path(1));
    near(start[0], 100, 'start x'); near(start[1], 20, 'start y');
    near(end[0], start[0], 'end x'); near(end[1], start[1], 'end y');
    // two arcs, so the whole ring is not a zero length arc
    assert.equal((g.path(1).match(/A/g) || []).length, 2);
    const [, half] = ends(g.path(0.5));
    near(half[0], 100, 'half x'); near(half[1], 180, 'half y');
  });

  test('the three quarter arc is open at the bottom and passes the top halfway', () => {
    const g = gaugeShape('major');
    const [start, end] = ends(g.path(1));
    assert.ok(start[0] < 100 && start[1] > 100, 'starts bottom left');
    assert.ok(end[0] > 100 && end[1] > 100, 'ends bottom right');
    near(start[1], end[1], 'ends level');
    const [, half] = ends(g.path(0.5));
    near(half[0], 100, 'half x'); near(half[1], 20, 'half y');
  });

  test('the bars grow left to right and bottom to top', () => {
    const h = nums(gaugeShape('horizontal').path(0.5));
    assert.equal(h[1], h[3], 'horizontal stays level');
    near(h[2], (16 + 224) / 2, 'horizontal half');
    const v = nums(gaugeShape('vertical').path(0.25));
    assert.equal(v[0], v[2], 'vertical stays upright');
    near(v[3], 186 - (186 - 14) / 4, 'vertical quarter');
  });

  test('a tick crosses the track where its fraction falls', () => {
    const h = gaugeShape('horizontal').tick(0.5);
    assert.equal(h.x1, h.x2); near(h.x1, 120, 'horizontal x');
    assert.ok(h.y1 < 54 && h.y2 > 54);
    const v = gaugeShape('vertical').tick(0.5);
    assert.equal(v.y1, v.y2); near(v.y1, 100, 'vertical y');
    assert.ok(v.x1 < 40 && v.x2 > 40);
    const a = gaugeShape('arc').tick(0.5);
    near(a.x1, 100, 'arc x1'); near(a.x2, 100, 'arc x2');
    assert.ok(a.y1 > a.y2, 'arc tick runs outward');
  });

  test('a value of 0 still draws a valid path, a value past the maximum stops at the end', () => {
    for (const s of GAUGE_SHAPES) {
      const g = gaugeShape(s);
      assert.ok(nums(g.path(0)).every(Number.isFinite), s);
      assert.equal(g.path(2), g.path(1), s);
    }
  });

  test('the track and text stay inside the box', () => {
    for (const s of GAUGE_SHAPES) {
      const g = gaugeShape(s);
      const [bx, by, bw, bh] = box(g);
      const pts = [];
      for (let f = 0; f <= 1; f += 0.05) { pts.push(ends(g.path(f))[1]); }
      for (const [x, y] of pts) {
        assert.ok(x - 7 >= bx && x + 7 <= bx + bw && y - 7 >= by && y + 7 <= by + bh, `${s} ${x},${y}`);
      }
      for (const t of [g.value, g.label]) { assert.ok(t.y <= by + bh && t.y > by, s); }
    }
  });
});
