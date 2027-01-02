/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests for viewer/detectionWriter.js. Run with `npm run test:unit`.
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';

const cjsRequire = createRequire(import.meta.url);
const DetectionWriter = cjsRequire('../viewer/detectionWriter.js');

const session = {
  node: 'test',
  firstPacket: Date.UTC(2026, 0, 9, 10, 0, 0),
  lastPacket: Date.UTC(2026, 0, 9, 10, 5, 0),
  ipProtocol: 6,
  source: { ip: '10.0.0.1', port: 51514 },
  destination: { ip: '10.0.0.2', port: 80 },
  communityId: '1:abc='
};

function build (detection, extra = {}) {
  return DetectionWriter.buildRecord({
    kind: 'hunt',
    sourceId: 'H1',
    source: { name: 'find it', detection },
    sessionId: '3@260109-abc',
    session,
    now: Date.UTC(2026, 5, 1),
    ...extra
  });
}

describe('DetectionWriter.parseSettings', () => {
  test('fills in the defaults', () => {
    assert.deepEqual(DetectionWriter.parseSettings({ enabled: true }), { enabled: true, severity: 'medium', scope: 'session', window: 60 });
    assert.equal(DetectionWriter.parseSettings(undefined), undefined);
  });

  test('keeps the fields a rules file detection has', () => {
    const s = DetectionWriter.parseSettings({ enabled: 'true', name: ' Bad ', severity: 'high', category: 'trojan', ruleset: 'my-set', message: 'm', reference: 'https://x', cve: 'CVE-1, CVE-2', mitre: ['T1190'], scope: 'pair', window: '30' });
    assert.deepEqual(s, { enabled: true, name: 'Bad', severity: 'high', category: 'trojan', ruleset: 'my-set', message: 'm', reference: 'https://x', cve: ['CVE-1', 'CVE-2'], mitre: ['T1190'], scope: 'pair', window: 30 });
  });

  test('refuses bad values', () => {
    for (const bad of [{ severity: 'urgent' }, { scope: 'global' }, { window: 0 }, { window: 1.5 }, { ruleset: 'a b' }, { name: 'x'.repeat(300) }, { cve: 'a b' }, { name: 5 }]) {
      assert.throws(() => DetectionWriter.parseSettings({ enabled: true, ...bad }), /detection /, JSON.stringify(bad));
    }
    assert.throws(() => DetectionWriter.parseSettings([]), /must be an object/);
  });
});

describe('DetectionWriter ids', () => {
  test('the week is capture\'s, the year and the day of the year over 7', () => {
    assert.equal(DetectionWriter.week(Date.UTC(2026, 0, 1)), '26w00');
    assert.equal(DetectionWriter.week(Date.UTC(2026, 0, 7)), '26w00');
    assert.equal(DetectionWriter.week(Date.UTC(2026, 0, 8)), '26w01');
    assert.equal(DetectionWriter.week(Date.UTC(2024, 11, 31, 23, 59)), '24w52');
  });

  test('a new id starts with its week and is unique', () => {
    const a = DetectionWriter.newId(Date.UTC(2026, 0, 9));
    assert.match(a, /^26w01-[A-Za-z0-9_-]{22}$/);
    assert.notEqual(a, DetectionWriter.newId(Date.UTC(2026, 0, 9)));
  });

  test('a seeded id is the same each time, a different seed or week changes it', () => {
    const a = DetectionWriter.newId(Date.UTC(2026, 0, 9), 'featherprint|10.0.0.1|newIp|1');
    assert.match(a, /^26w01-[A-Za-z0-9_-]{22}$/);
    assert.equal(a, DetectionWriter.newId(Date.UTC(2026, 0, 10), 'featherprint|10.0.0.1|newIp|1'));
    assert.notEqual(a, DetectionWriter.newId(Date.UTC(2026, 0, 9), 'featherprint|10.0.0.1|newIp|2'));
    assert.notEqual(a, DetectionWriter.newId(Date.UTC(2026, 0, 16), 'featherprint|10.0.0.1|newIp|1'));
  });

  test('the sid is stable and above public rulesets', () => {
    const sid = DetectionWriter.sid('hunt.H1');
    assert.equal(sid, DetectionWriter.sid('hunt.H1'));
    assert.ok(sid >= 4000000000 && sid < 4200000000);
  });
});

describe('DetectionWriter.buildRecord', () => {
  test('a session scoped record has the session, its ports and the hunt as the rule', () => {
    const { id, doc, entry } = build({ enabled: true, severity: 'high', category: 'c', cve: ['CVE-1'], mitre: ['T1'] }, {
      definition: { expression: 'ip == 10.0.0.1', search: 'evil' },
      evidence: { search: 'evil' }
    });
    assert.match(id, /^26w01-/);
    assert.deepEqual(entry, { rule: 'hunt.H1', id, severity: 1 });
    assert.equal(doc['@timestamp'], new Date(session.lastPacket).toISOString());
    assert.equal(doc.event.id, id);
    assert.equal(doc.event.severity, 1);
    assert.equal(doc.event.dataset, 'arkime.hunt');
    assert.equal(doc.event.created, new Date(Date.UTC(2026, 5, 1)).toISOString());
    assert.equal(doc.rule.id, 'hunt.H1');
    assert.equal(doc.rule.name, 'find it');
    assert.equal(doc.rule.ruleset, 'hunt');
    assert.equal(doc.rule.category, 'c');
    assert.deepEqual(JSON.parse(doc.rule.definition), { expression: 'ip == 10.0.0.1', search: 'evil' });
    assert.equal(doc.message, 'find it');
    assert.deepEqual(doc.vulnerability, { id: ['CVE-1'] });
    assert.deepEqual(doc.threat.technique, { id: ['T1'] });
    assert.deepEqual(doc.source, { ip: '10.0.0.1', port: 51514 });
    assert.deepEqual(doc.destination, { ip: '10.0.0.2', port: 80 });
    assert.deepEqual(doc.network, { transport: 'tcp', community_id: '1:abc=' });
    assert.equal(doc.observer.name, 'test');
    assert.equal(doc.arkime.scope, 'session');
    assert.equal(doc.arkime.severity, 'high');
    assert.deepEqual(doc.arkime.session, { id: '3@260109-abc', firstPacket: session.firstPacket, ipProtocol: 6 });
    assert.deepEqual(doc.arkime.evidence, { search: 'evil' });
    assert.deepEqual(doc.seen, { first: session.firstPacket, last: session.lastPacket, count: 1, updated: Date.UTC(2026, 5, 1) });
    assert.deepEqual(doc.triage, { status: 'new' });
  });

  test('the settings name and message win, a query is its own ruleset', () => {
    const { doc } = DetectionWriter.buildRecord({ kind: 'query', sourceId: 'Q', source: { name: 'q', detection: { enabled: true, name: 'N', message: 'M', ruleset: 'rs' } }, sessionId: 's', session });
    assert.equal(doc.rule.id, 'query.Q');
    assert.equal(doc.rule.name, 'N');
    assert.equal(doc.message, 'M');
    assert.equal(doc.rule.ruleset, 'rs');
    assert.equal(doc.event.dataset, 'arkime.query');
    assert.equal(doc.event.severity, 2);
  });

  test('pair scoped records of one pair share a key within a window', () => {
    const a = build({ enabled: true, scope: 'pair', window: 60 });
    const b = build({ enabled: true, scope: 'pair', window: 60 }, { sessionId: 'other' });
    assert.equal(a.doc.arkime.key, b.doc.arkime.key);
    assert.notEqual(a.id, b.id);
    assert.equal(a.doc.source.port, undefined);
    assert.equal(a.doc.network, undefined);

    const later = DetectionWriter.buildRecord({ kind: 'hunt', sourceId: 'H1', source: { detection: { enabled: true, scope: 'pair', window: 60 } }, sessionId: 's', session: { ...session, lastPacket: session.lastPacket + 3600000 } });
    assert.notEqual(later.doc.arkime.key, a.doc.arkime.key);
  });

  test('session scoped records of different sessions have different keys', () => {
    assert.notEqual(build({ enabled: true }).doc.arkime.key, build({ enabled: true }, { sessionId: 'other' }).doc.arkime.key);
  });

  test('src and dst scopes only have their side', () => {
    const src = build({ enabled: true, scope: 'src' }).doc;
    assert.deepEqual(src.source, { ip: '10.0.0.1' });
    assert.equal(src.destination, undefined);
    const dst = build({ enabled: true, scope: 'dst' }).doc;
    assert.equal(dst.source, undefined);
    assert.deepEqual(dst.destination, { ip: '10.0.0.2' });
  });

  test('icmp has no ports and a session without a lastPacket has no record', () => {
    const { doc } = DetectionWriter.buildRecord({ kind: 'hunt', sourceId: 'H', source: { detection: { enabled: true } }, sessionId: 's', session: { ...session, ipProtocol: 1 } });
    assert.deepEqual(doc.source, { ip: '10.0.0.1' });
    assert.equal(doc.network.transport, 'icmp');
    assert.equal(DetectionWriter.buildRecord({ kind: 'hunt', sourceId: 'H', source: {}, sessionId: 's', session: { node: 'n' } }), undefined);
  });

  test('ClickHouse ISO packet times build the same record as ms', () => {
    const iso = { ...session, firstPacket: new Date(session.firstPacket).toISOString(), lastPacket: new Date(session.lastPacket).toISOString() };
    const a = build({ enabled: true, scope: 'pair' }).doc;
    const b = build({ enabled: true, scope: 'pair' }, { session: iso }).doc;
    assert.equal(b['@timestamp'], a['@timestamp']);
    assert.deepEqual(b.seen, a.seen);
    assert.equal(b.arkime.key, a.arkime.key);
    assert.equal(DetectionWriter.toMs('2026-01-09T10:05:00.000000Z'), session.lastPacket);
    assert.equal(DetectionWriter.toMs(''), undefined);
    assert.equal(DetectionWriter.toMs('nope'), undefined);
  });
});
