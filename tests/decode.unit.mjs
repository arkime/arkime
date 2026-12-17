/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests for viewer/decode.js body decoding. Run with `npm run test:unit`.
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import zlib from 'node:zlib';
import { createRequire } from 'node:module';

const cjsRequire = createRequire(import.meta.url);
const decode = cjsRequire('../viewer/decode.js');

const MB = 1024 * 1024;

// One http request, then the responses with the given bodies, each gzipped unless plain
function httpItems (bodies, { plain = false, cutLast = 0 } = {}) {
  const responses = bodies.map((body, i) => {
    let data = plain ? body : zlib.gzipSync(body, { level: 9 });
    const len = data.length;
    if (i === bodies.length - 1 && cutLast) {
      data = data.subarray(0, data.length - cutLast);
    }
    const encoding = plain ? '' : 'Content-Encoding: gzip\r\n';
    return Buffer.concat([Buffer.from(`HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n${encoding}Content-Length: ${len}\r\n\r\n`), data]);
  });
  // Pcap2ItemStream makes the even items the client's
  return [
    { data: Buffer.from('GET /z HTTP/1.1\r\nHost: example.com\r\n\r\n'), ts: 1 },
    { data: Buffer.concat(responses), ts: 2 }
  ];
}

// Decode the way the session packets page does, resolves with the bodies and whether the
// decode called back at all
function run (items, { hex = false, gzipTwice = false } = {}) {
  return new Promise((resolve) => {
    const order = ['BODY-UNCOMPRESS'];
    if (gzipTwice) { order.push('BODY-UNCOMPRESS'); }
    const options = {
      order: ['ITEM-HTTP', 'ITEM-SMTP', 'ITEM-BYTES', 'ITEM-SORTER', 'ITEM-CB'],
      'ITEM-HTTP': { order },
      'ITEM-SMTP': { order: [] },
      'ITEM-CB': { cb: (err, out) => { clearTimeout(timer); resolve({ called: true, bodies: out.filter(i => i.bodyNum !== undefined) }); } }
    };
    // The hex page has ITEM-HEX in the order, after ITEM-CB it gets no items so the test doesn't
    // spend time formatting
    if (hex) { options.order.push('ITEM-HEX'); }
    const timer = setTimeout(() => resolve({ called: false }), 10000);
    decode.createPipeline(options, options.order, new decode.Pcap2ItemStream(options, items));
  });
}

const total = (bodies) => bodies.reduce((sum, b) => sum + b.data.length, 0);

describe('decode uncompressed body limits', () => {
  test('a small gzip body is uncompressed whole', async () => {
    const body = Buffer.from('hello world '.repeat(1000));
    const { called, bodies } = await run(httpItems([body]));
    assert.ok(called);
    assert.equal(bodies.length, 1);
    assert.deepEqual(bodies[0].data, body);
    assert.ok(!bodies[0].truncated);
  });

  test('gzip bodies stop at 64MB in all, each still ends', async () => {
    const { called, bodies } = await run(httpItems(Array(4).fill(Buffer.alloc(30 * MB))));
    assert.ok(called, 'the decode called back');
    assert.equal(bodies.length, 4, 'every body ended');
    assert.ok(total(bodies) <= 64 * MB, `kept ${total(bodies)}`);
    assert.ok(bodies.some(b => b.truncated));
  });

  test('hex pages stop at 8MB in all', async () => {
    const { called, bodies } = await run(httpItems(Array(2).fill(Buffer.alloc(30 * MB))), { hex: true });
    assert.ok(called);
    assert.equal(bodies.length, 2);
    assert.ok(total(bodies) <= 8 * MB, `kept ${total(bodies)}`);
    assert.ok(bodies.some(b => b.truncated));
  });

  test('a gzip inside a gzip is limited too', async () => {
    const inner = zlib.gzipSync(Buffer.alloc(100 * MB), { level: 9 });
    const { called, bodies } = await run(httpItems([inner]), { gzipTwice: true });
    assert.ok(called);
    assert.equal(bodies.length, 1);
    assert.ok(total(bodies) <= 32 * MB, `kept ${total(bodies)}`);
    assert.ok(bodies[0].truncated);
  });

  test('plain bodies are not counted against the uncompressed limit', async () => {
    const body = Buffer.alloc(20 * MB, 0x41);
    const { called, bodies } = await run(httpItems([body], { plain: true }), { hex: true });
    assert.ok(called);
    assert.equal(bodies[0].data.length, 20 * MB);
    assert.ok(!bodies[0].truncated);
  });

  test('a gzip body cut short still ends with what was uncompressed', async () => {
    const body = Buffer.from('hello world '.repeat(100000));
    const { called, bodies } = await run(httpItems([body], { cutLast: 200 }));
    assert.ok(called, 'the decode called back, before it waited forever');
    assert.equal(bodies.length, 1);
    assert.ok(bodies[0].data.length > 0 && bodies[0].data.length < body.length);
    assert.deepEqual(bodies[0].data, body.subarray(0, bodies[0].data.length));
  });
});
