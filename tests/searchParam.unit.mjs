/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

The b query parameter of the Cont3xt search page.
Run with `npm run test:unit`.
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { decodeSearch, encodeSearch } from '../cont3xt/vueapp/src/utils/searchParam.js';

describe('cont3xt search parameter', () => {
  test('latin1 text is plain base64, as in links made before', () => {
    assert.equal(encodeSearch('8.8.8.8'), 'OC44LjguOA==');
    assert.equal(encodeSearch('bücher.de'), 'YvxjaGVyLmRl');
    assert.equal(decodeSearch('YvxjaGVyLmRl'), 'bücher.de');
  });

  test('any other text round trips', () => {
    for (const text of ['hello 👍 💯', '👯', '例え.jp', 'ü 👍']) {
      assert.equal(decodeSearch(encodeSearch(text)), text);
    }
    assert.equal(encodeSearch('👍'), 'u.8J+RjQ==');
  });
});
