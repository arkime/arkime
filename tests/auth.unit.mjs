/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests for common/auth.js. Run with `npm run test:unit`.
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';

const cjsRequire = createRequire(import.meta.url);
const Auth = cjsRequire('../common/auth.js');

describe('Auth.isSameSiteRequest', () => {
  const host = 'arkime.example.com:8005';
  for (const [headers, expected] of [
    [{}, true],
    [{ 'sec-fetch-site': 'same-origin' }, true],
    [{ 'sec-fetch-site': 'none' }, true],
    [{ 'sec-fetch-site': 'same-site' }, false],
    [{ 'sec-fetch-site': 'cross-site', origin: `https://${host}` }, false],
    [{ origin: `https://${host}` }, true],
    [{ origin: 'https://proxy.example.com', 'x-forwarded-host': 'proxy.example.com' }, true],
    [{ origin: 'https://other.example.com' }, false],
    [{ origin: 'null' }, false]
  ]) {
    test(JSON.stringify(headers), () => {
      assert.equal(Auth.isSameSiteRequest({ headers: { host, ...headers } }), expected);
    });
  }
});
