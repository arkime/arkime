/******************************************************************************/
/* detectionWriter.js -- the detections hunts and periodic queries raise
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const cryptoLib = require('crypto');

const SEVERITIES = ['high', 'medium', 'low', 'info'];
const SCOPES = ['session', 'src', 'dst', 'pair'];
const PROTOCOLS = { 1: 'icmp', 6: 'tcp', 17: 'udp', 58: 'ipv6-icmp', 132: 'sctp', 50: 'esp' };
const PORT_PROTOCOLS = new Set([6, 17, 132]);
const MAX_WINDOW = 7 * 24 * 60;

// The session fields a record is made from
const SESSION_FIELDS = ['node', 'firstPacket', 'lastPacket', 'ipProtocol', 'source.ip', 'source.port', 'destination.ip', 'destination.port', 'communityId'];

// ms, or an ISO date like ClickHouse answers with
function toMs (value) {
  const ms = typeof value === 'string' && !/^\d+$/.test(value) ? Date.parse(value) : Number(value);
  return value !== null && value !== undefined && value !== '' && Number.isFinite(ms) ? ms : undefined;
}

function str (value, max) {
  if (value === undefined || value === null || value === '') { return undefined; }
  if (typeof value !== 'string' || value.length > max) { throw new Error(`must be a string of at most ${max} characters`); }
  return value.trim() || undefined;
}

function strList (value, re) {
  if (value === undefined || value === null || value === '') { return undefined; }
  const items = (Array.isArray(value) ? value : String(value).split(',')).map(v => typeof v === 'string' ? v.trim() : v).filter(v => v !== '');
  if (items.length > 20 || items.some(v => typeof v !== 'string' || v.length > 64 || !re.test(v))) {
    throw new Error('must be a comma separated list of at most 20 ids');
  }
  return items.length ? [...new Set(items)] : undefined;
}

class DetectionWriter {
  static DB_VERSION = 92;
  static toMs = toMs;
  static SEVERITIES = SEVERITIES;
  static SCOPES = SCOPES;
  static SESSION_FIELDS = SESSION_FIELDS;

  /**
   * A hunt's or periodic query's detection settings from a request, undefined when not given.
   * Throws an Error naming the bad setting.
   * @ignore
   */
  static parseSettings (body) {
    if (body === undefined || body === null) { return undefined; }
    if (typeof body !== 'object' || Array.isArray(body)) { throw new Error('detection must be an object'); }
    const field = (key, fn) => {
      try {
        return fn(body[key]);
      } catch (err) {
        throw new Error(`detection ${key} ${err.message}`);
      }
    };

    const settings = { enabled: body.enabled === true || body.enabled === 'true' };
    settings.name = field('name', v => str(v, 256));
    settings.severity = field('severity', v => {
      if (v === undefined || v === null || v === '') { return 'medium'; }
      if (!SEVERITIES.includes(v)) { throw new Error(`must be one of ${SEVERITIES.join(', ')}`); }
      return v;
    });
    settings.category = field('category', v => str(v, 128));
    settings.ruleset = field('ruleset', v => {
      const s = str(v, 64);
      if (s !== undefined && !/^[\w.-]+$/.test(s)) { throw new Error('can only have letters, numbers, _, . and -'); }
      return s;
    });
    settings.message = field('message', v => str(v, 1024));
    settings.reference = field('reference', v => str(v, 1024));
    settings.cve = field('cve', v => strList(v, /^[\w.:-]+$/));
    settings.mitre = field('mitre', v => strList(v, /^[\w.:-]+$/));
    settings.scope = field('scope', v => {
      if (v === undefined || v === null || v === '') { return 'session'; }
      if (!SCOPES.includes(v)) { throw new Error(`must be one of ${SCOPES.join(', ')}`); }
      return v;
    });
    settings.window = field('window', v => {
      if (v === undefined || v === null || v === '') { return 60; }
      const n = Number(v);
      if (!Number.isInteger(n) || n < 1 || n > MAX_WINDOW) { throw new Error(`must be 1 to ${MAX_WINDOW} minutes`); }
      return n;
    });

    for (const key of Object.keys(settings)) {
      if (settings[key] === undefined) { delete settings[key]; }
    }
    return settings;
  }

  /**
   * The week of the year like capture's arkime_detection_week, the start of every detection id
   * @ignore
   */
  static week (ms) {
    const d = new Date(ms);
    const yday = Math.floor((Date.UTC(d.getUTCFullYear(), d.getUTCMonth(), d.getUTCDate()) - Date.UTC(d.getUTCFullYear(), 0, 1)) / 86400000);
    return `${String(d.getUTCFullYear() % 100).padStart(2, '0')}w${String(Math.floor(yday / 7)).padStart(2, '0')}`;
  }

  /**
   * A new record id, the week then a random base64url uuid like capture's.
   * With a seed it is the same id each time, so writing it again with createOnly finds the first one
   * @ignore
   */
  static newId (ms, seed) {
    const bytes = seed === undefined ? cryptoLib.randomBytes(16) : cryptoLib.createHash('sha256').update(seed).digest().subarray(0, 16);
    return `${DetectionWriter.week(ms)}-${bytes.toString('base64url')}`;
  }

  /**
   * A stable sid above what public rulesets use, like capture gives a rule that didn't set one
   * @ignore
   */
  static sid (ruleId) {
    return 4000000000 + (cryptoLib.createHash('sha1').update(ruleId).digest().readUInt32BE(0) % 200000000);
  }

  /**
   * The group id, the same for every record of a rule about the same thing in the same window
   * @ignore
   */
  static key (ruleId, scopeValue, windowStart) {
    return cryptoLib.createHash('sha1').update(`${ruleId}|${scopeValue}|${windowStart}`).digest('hex').slice(0, 24);
  }

  /**
   * The rule id a hunt or periodic query raises detections as
   * @ignore
   */
  static ruleId (kind, id) {
    return `${kind}.${id}`;
  }

  /**
   * The detection record for a matched session and the entry the session gets
   * @param {string} kind - hunt or query
   * @param {string} sourceId - The hunt's or query's id
   * @param {object} source - The hunt or query, its detection settings and name
   * @param {object} definition - What it searched, kept in rule.definition
   * @param {object} evidence - What it found, kept in arkime.evidence
   * @param {string} sessionId - The session's id
   * @param {object} session - The session's SESSION_FIELDS, nested like _source
   * @param {string} idSeed - Makes the id the same each time this record is built, for sources that can raise it again
   * @param {number} now - ms
   * @returns {object} { id, doc, entry }, undefined when the session has no lastPacket
   * @ignore
   */
  static buildRecord ({ kind, sourceId, source, definition, evidence, sessionId, session, idSeed, now = Date.now() }) {
    const settings = source.detection ?? {};
    const lastPacket = toMs(session.lastPacket);
    if (lastPacket === undefined) { return undefined; }
    const firstPacket = toMs(session.firstPacket) ?? lastPacket;

    const ruleId = DetectionWriter.ruleId(kind, sourceId);
    const severity = SEVERITIES.includes(settings.severity) ? settings.severity : 'medium';
    const severityNum = SEVERITIES.indexOf(severity) + 1;
    const scope = SCOPES.includes(settings.scope) ? settings.scope : 'session';
    const windowMs = (settings.window || 60) * 60000;
    const srcIp = session.source?.ip;
    const dstIp = session.destination?.ip;
    const sid = DetectionWriter.sid(ruleId);
    const id = DetectionWriter.newId(lastPacket, idSeed);

    let scopeValue;
    let windowStart = 0;
    switch (scope) {
    case 'src': scopeValue = srcIp; break;
    case 'dst': scopeValue = dstIp; break;
    case 'pair': scopeValue = `${srcIp}>${dstIp}`; break;
    default: scopeValue = `${session.node}|${sessionId}`;
    }
    if (scope !== 'session') { windowStart = Math.floor(lastPacket / windowMs) * windowMs / 1000; }

    const ruleName = settings.name || source.name || ruleId;
    const rule = { id: ruleId, name: ruleName, ruleset: settings.ruleset || kind };
    if (settings.category) { rule.category = settings.category; }
    if (settings.reference) { rule.reference = settings.reference; }
    if (definition) { rule.definition = typeof definition === 'string' ? definition : JSON.stringify(definition); }
    rule.uuid = String(sid);
    rule.version = '1';

    const doc = {
      '@timestamp': new Date(lastPacket).toISOString(),
      event: {
        kind: 'alert',
        category: ['intrusion_detection'],
        type: ['info'],
        module: 'arkime',
        dataset: `arkime.${kind}`,
        id,
        severity: severityNum,
        created: new Date(now).toISOString()
      },
      rule
    };
    if (settings.cve?.length) { doc.vulnerability = { id: settings.cve }; }
    if (settings.mitre?.length) { doc.threat = { framework: 'MITRE ATT&CK', technique: { id: settings.mitre } }; }
    doc.message = settings.message || ruleName;

    const ports = scope === 'session' && PORT_PROTOCOLS.has(session.ipProtocol);
    if (srcIp && scope !== 'dst') {
      doc.source = { ip: srcIp };
      if (ports && session.source?.port !== undefined) { doc.source.port = session.source.port; }
    }
    if (dstIp && scope !== 'src') {
      doc.destination = { ip: dstIp };
      if (ports && session.destination?.port !== undefined) { doc.destination.port = session.destination.port; }
    }
    const transport = PROTOCOLS[session.ipProtocol];
    if (scope === 'session' && (transport || session.communityId)) {
      doc.network = {};
      if (transport) { doc.network.transport = transport; }
      if (session.communityId) { doc.network.community_id = session.communityId; }
    }
    doc.observer = { name: session.node, product: 'Arkime', type: 'sensor' };

    doc.arkime = {
      key: DetectionWriter.key(ruleId, scopeValue, windowStart),
      scope,
      sid,
      severity,
      node: session.node,
      session: { id: sessionId, firstPacket }
    };
    if (session.ipProtocol !== undefined) { doc.arkime.session.ipProtocol = session.ipProtocol; }
    if (evidence && Object.keys(evidence).length) { doc.arkime.evidence = evidence; }

    doc.seen = { first: firstPacket, last: lastPacket, count: 1, updated: now };
    doc.triage = { status: 'new' };

    return { id, doc, entry: { rule: ruleId, id, severity: severityNum } };
  }
}

module.exports = DetectionWriter;
