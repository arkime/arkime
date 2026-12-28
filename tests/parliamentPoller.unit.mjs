/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Parliament's poller and alerting, run from parliament.js itself against a local
cluster. A cluster's response is remote data, so the node, issue and alert counts
it can cause are capped. Run with `npm run test:unit`.
*/
import { test, describe, before, after } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';
import fs from 'node:fs';
import http from 'node:http';
import https from 'node:https';
import path from 'node:path';

const cjsRequire = createRequire(import.meta.url);
const repo = path.join(path.dirname(fileURLToPath(import.meta.url)), '..');

const ISSUE_TYPES = {
  esRed: { on: true, name: 'ES Red', text: 'ES is red', severity: 'red' },
  esDown: { on: true, name: 'ES Down', text: 'ES is down', severity: 'red' },
  esDropped: { on: true, name: 'ES Dropped', text: 'ES is dropping bulk inserts', severity: 'yellow' },
  outOfDate: { on: true, name: 'Out of Date', text: 'has not checked in since', severity: 'red' },
  noPackets: { on: true, name: 'Low Packets', text: 'is not receiving many packets', severity: 'red' },
  lowDiskSpace: { on: true, name: 'Low Disk Space', text: 'has low disk space', severity: 'yellow' },
  lowDiskSpaceES: { on: true, name: 'ES Low Disk Space', text: 'ES node has low disk space', severity: 'yellow' }
};
const SETTINGS = {
  noPackets: 0, noPacketsLength: 10, outOfDate: 30, esQueryTimeout: 5, removeIssuesAfter: 60,
  removeAcknowledgedAfter: 15, lowDiskSpace: 4, lowDiskSpaceES: 15, lowDiskSpaceType: 'percentage', lowDiskSpaceESType: 'percentage'
};

// The poller section of parliament.js, with its module level dependencies passed in
function loadPoller (notifiers, lookups) {
  const src = fs.readFileSync(path.join(repo, 'parliament/parliament.js'), 'utf8');
  const start = src.indexOf('// list of alerts that will be sent at every 10 seconds');
  const end = src.indexOf('// One db doc per parliament + cluster + type + node');
  assert.ok(start > 0 && end > start, 'poller markers found in parliament.js');
  const deps = {
    issueTypes: ISSUE_TYPES,
    Parliament: { name: 'parliament', getGeneralSetting: (k) => SETTINGS[k] },
    Notifier: {
      notifierTypes: { slack: { fields: [{ name: 'slackWebhookUrl', required: true }], sendAlert: () => {} } },
      searchNotifiers: async () => { lookups.count++; return notifiers; }
    },
    ArkimeUtil: cjsRequire(path.join(repo, 'common/arkimeUtil')),
    ArkimeConfig: { debug: 0 },
    ViewConfig: cjsRequire(path.join(repo, 'common/viewConfig')),
    axios: cjsRequire(path.join(repo, 'node_modules/axios')),
    internals: { httpsAgent: new https.Agent(), issuesDirty: false, stats: new Map(), bsqErrs: new Map(), tooManyNodes: new Set(), clusterAlerts: new Map(), deferredAlerts: 0 },
    MAX_CLUSTER_RESPONSE_SIZE: 10 * 1024 * 1024
  };
  const names = Object.keys(deps);
  const fn = new Function(...names, 'let issues = []; const noPacketsMap = new Map();\n' + src.slice(start, end) +
    '\nreturn { setIssue, getStats, getHealth, processAlerts, getAlerts: () => alerts, getIssues: () => issues, internals };');
  return fn(...names.map(n => deps[n]));
}

const slack = (id, alerts) => ({ id, name: id, on: true, type: 'slack', alerts, fields: [{ name: 'slackWebhookUrl', value: 'https://hooks.example/x' }] });
const settle = () => new Promise(resolve => setImmediate(resolve));

describe('parliament poller', () => {
  let server, port;
  let body = '{}';

  before(async () => {
    server = http.createServer((req, res) => {
      res.setHeader('content-type', 'application/json');
      res.end(body);
    });
    await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
    port = server.address().port;
  });

  after(() => server.close());

  const cluster = (id) => ({ id, title: id, url: `http://127.0.0.1:${port}`, type: 'normal' });

  test('a stats response is capped at 2000 capture and 2000 ES nodes', async () => {
    const P = loadPoller([], { count: 0 });
    const data = Array.from({ length: 2500 }, (_, i) => ({ nodeName: `n${i}`, currentTime: 1, deltaPacketsPerSec: 5, freeSpaceP: 50 }));
    const esNodes = Array.from({ length: 2500 }, (_, i) => ({ nodeName: `es${i}`, roles: ['data'], freeSpaceP: 1 }));
    body = JSON.stringify({ data, esNodes });
    await P.getStats(cluster('c1'));
    const byType = {};
    for (const issue of P.getIssues()) { byType[issue.type] = (byType[issue.type] ?? 0) + 1; }
    assert.deepEqual(byType, { outOfDate: 2000, lowDiskSpaceES: 2000 });
  });

  test('a repeated ES node is one new issue, not one made persistent at once', async () => {
    const P = loadPoller([], { count: 0 });
    const esNodes = Array.from({ length: 300 }, (_, i) => ({ nodeName: `es${i % 100}`, roles: ['data'], freeSpaceP: 1 }));
    body = JSON.stringify({ data: [], esNodes });
    await P.getStats(cluster('c1'));
    assert.equal(P.getIssues().length, 100);
    assert.ok(P.getIssues().every(i => i.provisional));
  });

  test('rotating node names stop at 10000 issues for a cluster', async () => {
    const P = loadPoller([], { count: 0 });
    for (let gen = 0; gen < 4; gen++) {
      const data = Array.from({ length: 2000 }, (_, i) => ({ nodeName: `g${gen}n${i}`, currentTime: 1, deltaPacketsPerSec: 5, freeSpaceP: 1, deltaESDroppedPerSec: 1 }));
      body = JSON.stringify({ data });
      await P.getStats(cluster('c1'));
    }
    assert.equal(P.getIssues().length, 10000);
  });

  test('health keeps only typed values, a database name stays a string', async () => {
    const P = loadPoller([], { count: 0 });
    let deep = {};
    for (let i = 0; i < 1000; i++) { deep = { a: deep }; }
    body = JSON.stringify({ status: deep, number_of_nodes: [5], number_of_data_nodes: '3', version: { x: 1 }, db: 'clickhouse+sqlite' });
    const { cluster: c } = await P.getHealth(cluster('c1'));
    assert.deepEqual({ status: c.status, totalNodes: c.totalNodes, dataNodes: c.dataNodes, esVersion: c.esVersion, db: c.db },
      { status: undefined, totalNodes: undefined, dataNodes: 3, esVersion: undefined, db: 'clickhouse+sqlite' });
  });

  test('each notifier gets 20 node alerts and one summary per cluster, cluster wide and ignored issues use none of that', async () => {
    const lookups = { count: 0 };
    const P = loadPoller([slack('all', { outOfDate: true, esRed: true }), slack('red', { esRed: true })], lookups);
    const c = cluster('c1');
    for (let i = 0; i < 30; i++) {
      P.setIssue(c, { type: 'outOfDate', node: `n${i}`, value: 1 });
      P.setIssue(c, { type: 'outOfDate', node: `n${i}`, value: 1 });
    }
    P.setIssue(c, { type: 'esRed' });
    P.setIssue(c, { type: 'esRed' });
    await settle();
    const alerts = P.getAlerts();
    const to = (notifierName) => alerts.filter(a => a.name === notifierName).map(a => a.message);
    assert.equal(to('all').length, 22);
    assert.match(to('all').at(-2), /more than 20 new issues/);
    assert.equal(to('all').at(-1), 'c1 - ES is red');
    assert.deepEqual(to('red'), ['c1 - ES is red']);
    assert.equal(lookups.count, 1, 'one notifier lookup for the cycle');
  });

  test('a full alert queue leaves the issue to be alerted on the next poll', async () => {
    const P = loadPoller([slack('all', { outOfDate: true })], { count: 0 });
    for (let c = 0; c < 60; c++) {
      for (let i = 0; i < 20; i++) {
        P.setIssue(cluster(`c${c}`), { type: 'outOfDate', node: `n${i}`, value: 1 });
        P.setIssue(cluster(`c${c}`), { type: 'outOfDate', node: `n${i}`, value: 1 });
      }
    }
    await settle();
    assert.equal(P.getAlerts().length, 1000);
    const waiting = P.getIssues().filter(i => !i.alerted);
    assert.equal(waiting.length, 200);
    assert.equal(P.internals.deferredAlerts, 200);
  });

  test('a notifier missing a required field is skipped', async () => {
    const broken = { ...slack('broken', { esRed: true }), fields: [] };
    const P = loadPoller([broken, slack('ok', { esRed: true })], { count: 0 });
    P.setIssue(cluster('c1'), { type: 'esRed' });
    P.setIssue(cluster('c1'), { type: 'esRed' });
    await settle();
    assert.deepEqual(P.getAlerts().map(a => a.name), ['ok']);
  });
});
