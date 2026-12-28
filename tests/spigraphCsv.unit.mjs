// Copyright Andy Wick
// SPDX-License-Identifier: Apache-2.0
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { spigraphCsv } from '../viewer/vueapp/src/components/utils/spigraphCsv.js';

describe('spigraphCsv', () => {
  test('one field', () => {
    assert.equal(spigraphCsv(['Detection Rule'], [{ name: 'r1', size: 5 }, { name: 'r2', size: 3 }]),
      'Detection Rule value,Detection Rule count\nr1,5\nr2,3\n');
  });

  test('a row per leaf, its parents first', () => {
    const rows = [
      { name: '10.0.0.1', size: 3, parents: [{ name: 'r1', size: 5 }] },
      { name: '10.0.0.2', size: 2, parents: [{ name: 'r1', size: 5 }] }
    ];
    assert.equal(spigraphCsv(['Detection Rule', 'Dst IP'], rows),
      'Detection Rule value,Detection Rule count,Dst IP value,Dst IP count\nr1,5,10.0.0.1,3\nr1,5,10.0.0.2,2\n');
  });

  test('three fields', () => {
    const rows = [{ name: 'tcp', size: 1, parents: [{ name: 'r1', size: 5 }, { name: '10.0.0.1', size: 3 }] }];
    assert.equal(spigraphCsv(['a', 'b', 'c'], rows).split('\n')[1], 'r1,5,10.0.0.1,3,tcp,1');
  });

  test('a cell with a comma, quote or line break is quoted', () => {
    const rows = [
      { name: 'Mozilla/5.0 (X11, Linux)', size: 2 },
      { name: 'say "hi"', size: 1 },
      { name: 'two\nlines', size: 1 },
      { name: 'plain', size: 1 }
    ];
    assert.equal(spigraphCsv(['User-Agent'], rows),
      'User-Agent value,User-Agent count\n"Mozilla/5.0 (X11, Linux)",2\n"say ""hi""",1\n"two\nlines",1\nplain,1\n');
    assert.equal(spigraphCsv(['a, b'], [{ name: 'x', size: 1 }]).split('\n')[0], '"a, b value","a, b count"');
  });

  test('a missing value is an empty cell', () => {
    assert.equal(spigraphCsv(['a', 'b'], [{ name: 'x', size: 1, parents: [{ name: '', size: '' }] }]).split('\n')[1], ',,x,1');
    assert.equal(spigraphCsv(['a'], [{ name: 'x' }]).split('\n')[1], 'x,');
  });

  test('no rows is empty', () => {
    assert.equal(spigraphCsv(['a'], []), '');
    assert.equal(spigraphCsv(['a'], undefined), '');
  });
});
