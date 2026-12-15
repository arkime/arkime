// Copyright Andy Wick
// SPDX-License-Identifier: Apache-2.0
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { sankey } from 'd3-sankey';
import { hierarchyToSankey, layoutSankey } from '../viewer/vueapp/src/components/utils/sankeyData.js';

describe('hierarchyToSankey', () => {
  test('an Other node keeps its other flag', () => {
    const { nodes, links, rootKept } = hierarchyToSankey({
      name: 'root',
      children: [
        { name: 'a', children: [{ name: 'x', size: 3 }, { name: 'Other', other: true, size: 2 }] },
        { name: 'Other', other: true, children: [{ name: 'y', size: 4 }] }
      ]
    });
    assert.equal(rootKept, false);
    const byId = Object.fromEntries(nodes.map(n => [n.id, n]));
    assert.equal(byId.Other_0.other, true);
    assert.equal(byId.Other_1.other, true);
    assert.equal('other' in byId.a_0, false);
    assert.equal('other' in byId.x_1, false);
    assert.equal(byId.a_0.value, 5);
    assert.equal(links.length, 3);
  });

  test('one level keeps the root', () => {
    const { nodes, links, rootKept } = hierarchyToSankey({
      name: 'root',
      children: [{ name: 'a', size: 2 }, { name: 'Other', other: true, size: 1 }]
    });
    assert.equal(rootKept, true);
    assert.equal(nodes[0].id, 'root_0');
    assert.equal(nodes[0].value, 3);
    assert.equal(nodes.find(n => n.name === 'Other').other, true);
    assert.equal(links.length, 2);
  });

  test('a layout leaves its data as it was, to be drawn again', () => {
    const data = hierarchyToSankey({ name: 'root', children: [{ name: 'a', size: 2 }, { name: 'b', size: 1 }] });
    const before = JSON.stringify(data);
    const layout = sankey().nodeId(d => d.id).extent([[0, 0], [100, 100]]);
    const first = layoutSankey(layout, data);
    assert.equal(first.nodes.length, 3);
    assert.equal(first.links[0].source.id, 'root_0', 'the layout links the copies');
    assert.equal(JSON.stringify(data), before);
    const again = layoutSankey(layout, data);
    assert.equal(again.links.length, 2);
    assert.equal(JSON.stringify(data), before);
  });
});
