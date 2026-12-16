// Copyright Andy Wick
// SPDX-License-Identifier: Apache-2.0
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { DETECTION_SOURCES, withoutSourceClauses } from '../viewer/vueapp/src/components/detections/sources.js';

describe('Detections source chips', () => {
  test('every source has a clause, label and icon', () => {
    for (const src of DETECTION_SOURCES) {
      assert.ok(src.clause && src.label.startsWith('detections.') && src.icon.startsWith('mdi-'), src.id);
    }
  });

  test('removes a source clause wherever it is in the && list', () => {
    assert.equal(withoutSourceClauses('status != archived && rule == hunt.*'), 'status != archived');
    assert.equal(withoutSourceClauses('rule == query.* && status != archived'), 'status != archived');
    assert.equal(withoutSourceClauses('a == 1 && rule != [hunt.*,query.*] && b == 2'), 'a == 1 && b == 2');
    assert.equal(withoutSourceClauses('rule == hunt.*'), '');
  });

  test('leaves everything else as typed', () => {
    assert.equal(withoutSourceClauses('message == "a&&b" && rule == hunt.*'), 'message == "a&&b"');
    assert.equal(withoutSourceClauses('(a && rule == hunt.*) || b'), '(a && rule == hunt.*) || b');
    assert.equal(withoutSourceClauses('rule == hunt.*x'), 'rule == hunt.*x');
    assert.equal(withoutSourceClauses('x  &&  y'), 'x  &&  y');
  });

  test('copes with no expression', () => {
    assert.equal(withoutSourceClauses(undefined), '');
    assert.equal(withoutSourceClauses(''), '');
  });
});
