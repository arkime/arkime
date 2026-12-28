/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Which timeline graph type a page shows, the request params that ask for only its series, and whether a graph has them
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';

const { selectedGraphType, graphTypeParams, graphHasType } = await import('../viewer/vueapp/src/components/visualizations/metrics.js');

const STORED = ['network.packets', 'network.bytes', 'totDataBytes'];
const FILTERS = [
  { dbField: 'network.packets', exp: 'packets' },
  { dbField: 'network.bytes', exp: 'bytes' },
  { dbField: 'totDataBytes', exp: 'databytes' },
  { dbField: 'http.statuscode', exp: 'http.statuscode' }
];

describe('selectedGraphType', () => {
  test("is the url's type, then the one last picked, when the user still has that filter", () => {
    assert.equal(selectedGraphType('network.bytesHisto', 'network.packetsHisto', STORED), 'network.bytesHisto');
    assert.equal(selectedGraphType(undefined, 'network.packetsHisto', STORED), 'network.packetsHisto');
    assert.equal(selectedGraphType('removedHisto', 'totDataBytesHisto', STORED), 'totDataBytesHisto');
  });

  test('is sessions otherwise', () => {
    assert.equal(selectedGraphType(undefined, undefined, STORED), 'sessionsHisto');
    assert.equal(selectedGraphType('sessionsHisto', 'sessionsHisto', STORED), 'sessionsHisto');
    assert.equal(selectedGraphType('removedHisto', 'goneHisto', STORED), 'sessionsHisto');
    assert.equal(selectedGraphType('network.bytesHisto', 'network.bytesHisto', undefined), 'sessionsHisto');
    assert.equal(selectedGraphType(['network.bytesHisto'], 7, STORED), 'sessionsHisto');
  });
});

describe('graphTypeParams', () => {
  test('sessions asks for no other series', () => {
    assert.deepEqual(graphTypeParams('sessionsHisto', FILTERS), { metricOnly: true });
    assert.deepEqual(graphTypeParams(undefined, FILTERS), { metricOnly: true });
  });

  test("another type asks for its field's series by the field's expression", () => {
    assert.deepEqual(graphTypeParams('network.packetsHisto', FILTERS), { metricOnly: true, metric: 'packets' });
    assert.deepEqual(graphTypeParams('totDataBytesHisto', FILTERS), { metricOnly: true, metric: 'databytes' });
    assert.deepEqual(graphTypeParams('http.statuscodeHisto', FILTERS), { metricOnly: true, metric: 'http.statuscode' });
  });

  test('a type that is not one of the filters asks for everything', () => {
    assert.deepEqual(graphTypeParams('network.bytes:p95Histo', FILTERS), {});
    assert.deepEqual(graphTypeParams('unknownHisto', FILTERS), {});
    assert.deepEqual(graphTypeParams('network.bytesHisto', undefined), {});
    assert.deepEqual(graphTypeParams('network.bytesHisto', [undefined, { dbField: 'network.bytes' }]), {});
  });
});

describe('graphHasType', () => {
  const sessionsOnly = { sessionsHisto: [[1, 2]], sessionsTotal: 2 };
  const packets = { ...sessionsOnly, 'source.packetsHisto': [], 'destination.packetsHisto': [], 'network.packetsTotal': 0 };

  test('a graph fetched for sessions has only the sessions type', () => {
    assert.equal(graphHasType(sessionsOnly, 'sessionsHisto'), true);
    assert.equal(graphHasType(sessionsOnly, 'network.packetsHisto'), false);
    assert.equal(graphHasType(sessionsOnly, 'http.statuscodeHisto'), false);
  });

  test("a type's series can be empty, they have to be there", () => {
    assert.equal(graphHasType(packets, 'network.packetsHisto'), true);
    assert.equal(graphHasType(packets, 'totPacketsHisto'), true, 'the old name is the same series');
    assert.equal(graphHasType(packets, 'network.bytesHisto'), false);
    assert.equal(graphHasType({ ...packets, 'source.packetsHisto': undefined }, 'network.packetsHisto'), false);
  });

  test('nothing to check without a graph or a type', () => {
    assert.equal(graphHasType(undefined, 'network.bytesHisto'), true);
    assert.equal(graphHasType(sessionsOnly, undefined), true);
  });
});
