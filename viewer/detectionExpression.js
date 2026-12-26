/******************************************************************************/
/* detectionExpression.js -- turns a detections search expression into a db where
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const WhereExpression = require('../common/whereExpression');

const SEVERITIES = ['high', 'medium', 'low', 'info'];
const STATUSES = ['new', 'escalated', 'tuning', 'archived'];

function severityValue (v) {
  const i = SEVERITIES.indexOf(v.toLowerCase());
  if (i >= 0) { return i + 1; }
  if (/^[1-4]$/.test(v)) { return +v; }
  throw Object.assign(new Error(`${v} is not a severity, use high, medium, low or info`), { status: 400 });
}

function countValue (v) {
  if (!/^\d+$/.test(v)) { throw Object.assign(new Error(`${v} is not a number`), { status: 400 }); }
  return +v;
}

// The field types are in common/whereExpression.js
const FIELDS = {
  id: { db: ['id'], type: 'str', exact: true },
  'detection.id': { db: ['id'], type: 'str', exact: true },
  rule: { db: ['rule.id'], type: 'str' },
  'rule.name': { db: ['rule.name'], type: 'text' },
  ruleset: { db: ['rule.ruleset'], type: 'str' },
  category: { db: ['rule.category'], type: 'str' },
  message: { db: ['message'], type: 'text' },
  // severity 1 is high, so more severe is a smaller number
  severity: { db: ['event.severity'], type: 'int', value: severityValue, reverse: true },
  status: { db: ['triage.status'], type: 'str', values: STATUSES },
  'triage.user': { db: ['triage.user'], type: 'str' },
  ip: { db: ['source.ip', 'destination.ip'], type: 'ip' },
  'ip.src': { db: ['source.ip'], type: 'ip' },
  'ip.dst': { db: ['destination.ip'], type: 'ip' },
  port: { db: ['source.port', 'destination.port'], type: 'int', value: countValue },
  'port.src': { db: ['source.port'], type: 'int', value: countValue },
  'port.dst': { db: ['destination.port'], type: 'int', value: countValue },
  protocol: { db: ['network.transport'], type: 'str' },
  community_id: { db: ['network.community_id'], type: 'str' },
  node: { db: ['observer.name'], type: 'str' },
  scope: { db: ['arkime.scope'], type: 'str' },
  vulnerability: { db: ['vulnerability.id'], type: 'str' },
  mitre: { db: ['threat.technique.id'], type: 'str' },
  count: { db: ['seen.count'], type: 'int', value: countValue }
};

/**
 * Parse a detections expression like: severity >= medium && ip == 10.0.0.0/8 && rule != [a,b]
 * @returns {object} a db where, or undefined when the expression is empty
 * @ignore
 */
function parse (expression) {
  return WhereExpression.parse(expression, FIELDS);
}

module.exports = { parse, FIELDS };
