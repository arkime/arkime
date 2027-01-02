/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests for the flow map widget's pairs and geometry
(viewer/vueapp/src/components/summary/widgets/flowMap.js).
Run with `npm run test:unit`.
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { register } from 'node:module';

const stub = (src) => `data:text/javascript,${encodeURIComponent(src)}`;
// the vueapp's extensionless relative imports
register(stub(`
export async function resolve (specifier, context, next) {
  if (specifier.startsWith('.') && !/\\.[a-z]+$/.test(specifier)) { return next(specifier + '.js', context); }
  return next(specifier, context);
}`));

const { flowPairs, flowTotals, flowArc, flowWidth } = await import('../viewer/vueapp/src/components/summary/widgets/flowMap.js');

// a two level spigraphhierarchy tree: a value with children has its count in sizeValue
const tree = {
  name: 'Top Talkers',
  children: [
    { name: 'US', sizeValue: 300, children: [{ name: 'DE', size: 120 }, { name: 'US', size: 100 }, { name: 'Other', other: true, size: 80 }] },
    { name: 'CN', sizeValue: 90, children: [{ name: 'US', size: 90 }] },
    { name: '---', sizeValue: 50, children: [{ name: 'US', size: 50 }] },
    { name: 'Other', other: true, sizeValue: 40, children: [{ name: 'FR', size: 40 }] },
    { name: 'RU', sizeValue: 60, children: [{ name: 'GB', size: 0 }, { name: 'NL', size: 60 }] }
  ]
};

describe('flowPairs', () => {
  test('lists the country pairs busiest first, without Other or non country values', () => {
    assert.deepEqual(flowPairs(tree), [
      { src: 'US', dst: 'DE', value: 120 },
      { src: 'US', dst: 'US', value: 100 },
      { src: 'CN', dst: 'US', value: 90 },
      { src: 'RU', dst: 'NL', value: 60 }
    ]);
  });

  test('stops at the limit, and has nothing for no tree', () => {
    assert.deepEqual(flowPairs(tree, 2).map(p => p.dst), ['DE', 'US']);
    assert.deepEqual(flowPairs(null), []);
    assert.deepEqual(flowPairs({ children: [] }), []);
  });
});

describe('flowTotals', () => {
  test('counts a pair at both ends, a pair inside one country once', () => {
    assert.deepEqual(flowTotals(flowPairs(tree)), { US: 310, DE: 120, CN: 90, RU: 60, NL: 60 });
  });
});

describe('flowArc', () => {
  test('starts and ends at its points and bends to the left of its direction', () => {
    const { d, mid } = flowArc([0, 100], [200, 100]);
    assert.match(d, /^M 0 100 Q 100 50 200 100$/);
    assert.deepEqual(mid, [100, 75]);
    // the way back bends the other way, so the two don't overlap
    assert.deepEqual(flowArc([200, 100], [0, 100]).mid, [100, 125]);
  });
});

describe('flowWidth', () => {
  test('grows with the square root of its share of the busiest', () => {
    assert.equal(flowWidth(100, 100), 8);
    assert.equal(flowWidth(25, 100), 4.5);
    assert.equal(flowWidth(0, 100), 1);
    assert.equal(flowWidth(5, 0), 1);
    assert.equal(flowWidth(500, 100), 8);
  });
});
