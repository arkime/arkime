// Copyright Andy Wick
// SPDX-License-Identifier: Apache-2.0
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { DETECTION_SOURCES, andTerms, setClause } from '../viewer/vueapp/src/components/detections/sources.js';

const source = (id) => DETECTION_SOURCES.find(s => s.id === id).clause;

describe('Detections source chips', () => {
  test('every source has a clause, label and icon', () => {
    for (const src of DETECTION_SOURCES) {
      assert.ok(src.clause && src.label.startsWith('detections.') && src.icon.startsWith('mdi-'), src.id);
    }
  });

  test('a severity replaces the last one with any source between them', () => {
    for (const id of ['capture', 'hunt', 'query']) {
      let expr = setClause('status != archived', 'severity', 'severity == high');
      expr = setClause(expr, 'rule', source(id));
      expr = setClause(expr, 'severity', 'severity == medium');
      assert.equal(expr, `status != archived && ${source(id)} && severity == medium`, id);
    }
  });

  test('a source replaces another source', () => {
    let expr = setClause('a == 1', 'rule', source('hunt'));
    expr = setClause(expr, 'rule', source('capture'));
    assert.equal(expr, `a == 1 && ${source('capture')}`);
    assert.equal(setClause(expr, 'rule', source('query')), `a == 1 && ${source('query')}`);
  });

  test('splits only top-level &&', () => {
    assert.deepEqual(andTerms('message == "a&&b" && rule == [x,"y&&z"]'), ['message == "a&&b"', 'rule == [x,"y&&z"]']);
    assert.deepEqual(andTerms('(a && b) && c'), ['(a && b)', 'c']);
    assert.deepEqual(andTerms('m == /a&&b/ && ip == 10.0.0.0/8 && c'), ['m == /a&&b/', 'ip == 10.0.0.0/8', 'c']);
    assert.deepEqual(andTerms('m == "a\\"&&" && c'), ['m == "a\\"&&"', 'c']);
  });

  test('appends when it cannot tell the terms apart', () => {
    assert.equal(andTerms('a || severity == high'), undefined);
    assert.equal(andTerms('(a && b'), undefined);
    assert.equal(andTerms('m == "open'), undefined);
    assert.equal(setClause('a || severity == high', 'severity', 'severity == low'), '(a || severity == high) && severity == low');
    assert.equal(setClause('(a || b) && severity == high', 'severity', 'severity == low'), '(a || b) && severity == low');
  });

  test('copes with no expression', () => {
    assert.equal(setClause(undefined, 'severity', 'severity == low'), 'severity == low');
    assert.equal(setClause('  ', 'severity', 'severity == low'), 'severity == low');
    assert.deepEqual(andTerms(''), []);
  });
});
