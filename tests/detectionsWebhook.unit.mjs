/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests for the detections forwarder's webhook when it refuses records or fails. Run with `npm run test:unit`.
*/
import { test, describe, beforeEach, afterEach } from 'node:test';
import assert from 'node:assert/strict';
import http from 'node:http';
import { createRequire } from 'node:module';

const cjsRequire = createRequire(import.meta.url);
const Config = cjsRequire('../viewer/config.js');
const Db = cjsRequire('../viewer/db.js');
const DetectionAPIs = cjsRequire('../viewer/apiDetections.js');

describe('detections webhook', () => {
  let server, answer, got, posts, cursor;

  const makeRecords = (n) => Array.from({ length: n }, (_, i) => ({
    id: `r${String(i).padStart(4, '0')}`,
    doc: { event: { id: `r${String(i).padStart(4, '0')}`, severity: 1 }, seen: { updated: 1000 + i }, n: i }
  }));

  beforeEach(async (t) => {
    got = [];
    posts = 0;
    cursor = { time: 0, id: null };
    server = http.createServer(async (req, res) => {
      let body = '';
      for await (const chunk of req) { body += chunk; }
      const ns = JSON.parse(body).map(r => r.n);
      posts++;
      res.statusCode = answer(ns);
      if (res.statusCode === 200) { got.push(...ns); }
      res.end();
    });
    await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
    const settings = { detectionsForwardWebhook: `http://127.0.0.1:${server.address().port}/`, detectionsForwardFormat: 'ecs' };
    t.mock.method(Config, 'get', (key, def) => settings[key] ?? def);
    t.mock.method(Config, 'getInt', (key, def) => def);
    t.mock.method(Config, 'getBool', (key, def) => def);
    t.mock.method(DetectionAPIs, 'dbVersion', async () => DetectionAPIs.DB_VERSION);
    t.mock.method(Db, 'getDetectionsCursor', async () => cursor);
    t.mock.method(Db, 'setDetectionsCursor', async (kind, c) => { cursor = c; });
    t.mock.method(console, 'log', () => {});
  });
  afterEach(() => server.close());

  // Runs the forwarder over records, they are found until the cursor passes them
  const run = async (t, records) => {
    t.mock.method(Db, 'detections', () => ({ find: async () => ({ data: cursor.time === 0 ? records : [] }) }));
    await DetectionAPIs.forward();
  };
  const sorted = () => [...got].sort((a, b) => a - b);
  const range = (from, to) => Array.from({ length: to - from }, (_, i) => from + i);

  test('the first records being refused does not stop the others', async (t) => {
    answer = ns => ns.some(n => n < 30) ? 400 : 200;
    await run(t, makeRecords(100));
    assert.deepEqual(sorted(), range(30, 100));
    assert.notEqual(cursor.time, 0);
  });

  test('one good record in a page is found in the end', async (t) => {
    const records = makeRecords(100);
    answer = ns => ns.some(n => n !== 77) ? 400 : 200;
    for (let i = 0; i < 12 && cursor.time === 0; i++) { await run(t, records); }
    assert.deepEqual(got, [77]);
    assert.notEqual(cursor.time, 0);
  });

  test('a webhook that refuses everything gets few posts and the records are kept', async (t) => {
    const records = makeRecords(1000);
    answer = () => 400;
    await run(t, records);
    assert.ok(posts < 70, `${posts} posts`);
    assert.equal(cursor.time, 0);
    answer = () => 200;
    await run(t, records);
    assert.deepEqual(sorted(), range(0, 1000));
  });

  test('a failure while a page is split does not send what was taken again', async (t) => {
    const records = makeRecords(100);
    answer = ns => ns.includes(10) ? 400 : ns.includes(80) ? 503 : 200;
    await run(t, records);
    assert.ok(got.length > 0 && got.length < 99);
    assert.equal(cursor.time, 0);
    await run(t, records);
    assert.equal(cursor.time, 0);
    answer = ns => ns.includes(10) ? 400 : 200;
    await run(t, records);
    assert.deepEqual(sorted(), range(0, 100).filter(n => n !== 10));
    assert.notEqual(cursor.time, 0);
  });

  test('only a refused record being left after a failure is skipped', async (t) => {
    const records = makeRecords(2);
    answer = ns => ns.length > 1 ? 400 : ns[0] === 0 ? 200 : 503;
    await run(t, records);
    assert.equal(cursor.time, 0);
    answer = () => 400;
    await run(t, records);
    assert.deepEqual(got, [0]);
    assert.notEqual(cursor.time, 0);
  });
});
