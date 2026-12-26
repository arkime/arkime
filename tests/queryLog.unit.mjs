/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';

const QueryLog = createRequire(import.meta.url)('../common/queryLog.js');

describe('QueryLog', () => {
  test('keeps the last 100 and the slowest 25', () => {
    const log = new QueryLog();
    // 37 is coprime with 200, so every elapsed from 0 to 199 once in a mixed order
    for (let i = 0; i < 200; i++) { log.add({ id: i, elapsed: (i * 37) % 200, query: 'q' }); }
    assert.deepEqual(log.list('recent').map(q => q.id), Array.from({ length: 100 }, (_, i) => 100 + i));
    assert.deepEqual(log.list('slowest').map(q => q.elapsed), Array.from({ length: 25 }, (_, i) => 199 - i));
  });

  test('clips long text and lists copies', () => {
    const log = new QueryLog();
    log.add({ id: 1, elapsed: 1, query: 'x'.repeat(5000), error: undefined });
    delete log.list('recent')[0].query;
    const [entry] = log.list('recent');
    assert.equal(entry.query.length, 2000);
    assert.equal(entry.error, '');
  });
});
