/******************************************************************************/
/* detectionExpression.js -- turns a detections search expression into a db where
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const net = require('net');

const SEVERITIES = ['high', 'medium', 'low', 'info'];
const STATUSES = ['new', 'escalated', 'archived'];

// type str: keyword, text: keyword with *x* case insensitive, int, ip, severity
const FIELDS = {
  id: { db: ['id'], type: 'str' },
  'detection.id': { db: ['id'], type: 'str' },
  rule: { db: ['rule.id'], type: 'str' },
  'rule.name': { db: ['rule.name'], type: 'text' },
  ruleset: { db: ['rule.ruleset'], type: 'str' },
  category: { db: ['rule.category'], type: 'str' },
  message: { db: ['message'], type: 'text' },
  severity: { db: ['event.severity'], type: 'severity' },
  status: { db: ['triage.status'], type: 'str', values: STATUSES },
  'triage.user': { db: ['triage.user'], type: 'str' },
  ip: { db: ['source.ip', 'destination.ip'], type: 'ip' },
  'ip.src': { db: ['source.ip'], type: 'ip' },
  'ip.dst': { db: ['destination.ip'], type: 'ip' },
  port: { db: ['source.port', 'destination.port'], type: 'int' },
  'port.src': { db: ['source.port'], type: 'int' },
  'port.dst': { db: ['destination.port'], type: 'int' },
  protocol: { db: ['network.transport'], type: 'str' },
  community_id: { db: ['network.community_id'], type: 'str' },
  node: { db: ['observer.name'], type: 'str' },
  scope: { db: ['arkime.scope'], type: 'str' },
  vulnerability: { db: ['vulnerability.id'], type: 'str' },
  mitre: { db: ['threat.technique.id'], type: 'str' },
  count: { db: ['seen.count'], type: 'int' }
};

const MAX_LEN = 16384;
const MAX_TERMS = 200;
const MAX_LIST = 1000;

function bad (msg) {
  return Object.assign(new Error(msg), { status: 400 });
}

function tokenize (str) {
  const tokens = [];
  let i = 0;
  while (i < str.length) {
    const c = str[i];
    if (/\s/.test(c)) { i++; continue; }
    const two = str.substr(i, 2);
    if (['&&', '||', '==', '!=', '<=', '>='].includes(two)) {
      tokens.push({ op: two });
      i += 2;
    } else if ('()!<>'.includes(c)) {
      tokens.push({ op: c });
      i++;
    } else if (c === '"') {
      let j = i + 1;
      let v = '';
      while (j < str.length && str[j] !== '"') {
        if (str[j] === '\\' && j + 1 < str.length) { j++; }
        v += str[j++];
      }
      if (j >= str.length) { throw bad('Missing closing "'); }
      tokens.push({ str: v, quoted: true });
      i = j + 1;
    } else if (c === '/' && tokens.length && tokens[tokens.length - 1].op) {
      let j = i + 1;
      let v = '';
      while (j < str.length && str[j] !== '/') {
        if (str[j] === '\\' && str[j + 1] === '/') { j++; } else if (str[j] === '\\' && j + 1 < str.length) { v += str[j++]; }
        v += str[j++];
      }
      if (j >= str.length) { throw bad('Missing closing / of the regex'); }
      tokens.push({ str: v, regex: true });
      i = j + 1;
    } else if (c === '[') {
      const j = str.indexOf(']', i);
      if (j === -1) { throw bad('Missing closing ]'); }
      const items = str.slice(i + 1, j).split(',').map(s => s.trim().replace(/^"(.*)"$/, '$1')).filter(s => s.length);
      if (items.length === 0 || items.length > MAX_LIST) { throw bad(`A list needs 1 to ${MAX_LIST} items`); }
      tokens.push({ list: items });
      i = j + 1;
    } else {
      let j = i;
      while (j < str.length && !/\s/.test(str[j]) && !'()'.includes(str[j]) &&
             !['&&', '||', '==', '!=', '<=', '>='].includes(str.substr(j, 2)) && !'<>'.includes(str[j])) {
        j++;
      }
      tokens.push({ str: str.slice(i, j) });
      i = j;
    }
  }
  return tokens;
}

function severityValue (v) {
  const i = SEVERITIES.indexOf(v.toLowerCase());
  if (i >= 0) { return i + 1; }
  if (/^[1-4]$/.test(v)) { return +v; }
  throw bad(`${v} is not a severity, use high, medium, low or info`);
}

function intValue (v) {
  if (!/^\d+$/.test(v)) { throw bad(`${v} is not a number`); }
  return +v;
}

function ipValue (v) {
  const [addr, bits, extra] = v.split('/');
  const family = net.isIP(addr);
  if (!family || addr.includes('%') || extra !== undefined || (bits !== undefined && !(/^\d+$/.test(bits) && +bits <= (family === 6 ? 128 : 32)))) {
    throw bad(`${v} is not an ip or cidr`);
  }
  return v;
}

// One value of a field as a where on one db field
function match (fieldName, info, dbField, value, regex) {
  if (dbField === 'id' && (regex || /[*?]/.test(value))) { throw bad(`${fieldName} only matches whole ids`); }
  if (regex) {
    if (info.type !== 'str' && info.type !== 'text') { throw bad(`${fieldName} doesn't take a regex`); }
    return { [dbField]: { $regex: value } };
  }
  switch (info.type) {
  case 'ip': return { [dbField]: { $cidr: ipValue(value) } };
  case 'int': return { [dbField]: intValue(value) };
  case 'severity': return { [dbField]: severityValue(value) };
  }
  if (info.values && !info.values.includes(value)) { throw bad(`${fieldName} is one of ${info.values.join(', ')}`); }
  if (/[*?]/.test(value)) {
    const inner = value.match(/^\*([^*?]+)\*$/);
    if (info.type === 'text' && inner) { return { [dbField]: { $icontains: inner[1] } }; }
    return { [dbField]: { $wildcard: value } };
  }
  return { [dbField]: value };
}

function anyOf (wheres) {
  return wheres.length === 1 ? wheres[0] : { $or: wheres };
}

function compare (fieldName, op, tok) {
  const info = Object.hasOwn(FIELDS, fieldName) ? FIELDS[fieldName] : undefined;
  if (!info) {
    throw bad(`Unknown field ${fieldName}, the fields are ${Object.keys(FIELDS).join(', ')}`);
  }

  if (op === '==' || op === '!=') {
    let where;
    if (tok.str === 'EXISTS!' && !tok.quoted) {
      where = anyOf(info.db.map(f => ({ [f]: { $exists: true } })));
    } else {
      const values = tok.list ?? [tok.str];
      where = anyOf(info.db.flatMap((f) => {
        const ms = values.map(v => match(fieldName, info, f, v, tok.regex));
        const eq = ms.filter(m => typeof m[f] !== 'object');
        if (eq.length < 2) { return ms; }
        return [{ [f]: { $in: eq.map(m => m[f]) } }, ...ms.filter(m => typeof m[f] === 'object')];
      }));
    }
    return op === '==' ? where : { $not: where };
  }

  if (info.type !== 'int' && info.type !== 'severity') { throw bad(`${fieldName} only takes == and !=`); }
  if (tok.list || tok.regex) { throw bad(`${op} takes one value`); }
  const value = info.type === 'int' ? intValue(tok.str) : severityValue(tok.str);
  // severity 1 is high, so more severe is a smaller number
  let dbOp = { '<': '$lt', '<=': '$lte', '>': '$gt', '>=': '$gte' }[op];
  if (info.type === 'severity') {
    dbOp = { $lt: '$gt', $lte: '$gte', $gt: '$lt', $gte: '$lte' }[dbOp];
  }
  return anyOf(info.db.map(f => ({ [f]: { [dbOp]: value } })));
}

/**
 * Parse a detections expression like: severity >= medium && ip == 10.0.0.0/8 && rule != [a,b]
 * @returns {object} a db where, or undefined when the expression is empty
 */
function parse (expression) {
  if (typeof expression !== 'string') { throw bad('The expression must be a string'); }
  if (expression.length > MAX_LEN) { throw bad('The expression is too long'); }
  if (expression.trim() === '') { return undefined; }

  const tokens = tokenize(expression);
  let pos = 0;
  let terms = 0;
  const peek = () => tokens[pos];
  const isOp = (op) => tokens[pos]?.op === op;

  function or () {
    const parts = [and()];
    while (isOp('||')) { pos++; parts.push(and()); }
    return parts.length === 1 ? parts[0] : { $or: parts };
  }
  function and () {
    const parts = [unary()];
    while (isOp('&&')) { pos++; parts.push(unary()); }
    return parts.length === 1 ? parts[0] : { $and: parts };
  }
  function unary () {
    if (isOp('!')) { pos++; return { $not: unary() }; }
    if (isOp('(')) {
      pos++;
      const e = or();
      if (!isOp(')')) { throw bad('Missing )'); }
      pos++;
      return e;
    }
    const field = peek();
    if (!field || field.str === undefined || field.quoted) { throw bad('Expected a field name'); }
    pos++;
    const op = peek()?.op;
    if (!['==', '!=', '<', '<=', '>', '>='].includes(op)) { throw bad(`Expected an operator after ${field.str}`); }
    pos++;
    const value = peek();
    if (!value || value.op) { throw bad(`Expected a value after ${field.str} ${op}`); }
    pos++;
    if (++terms > MAX_TERMS) { throw bad('The expression has too many terms'); }
    return compare(field.str.toLowerCase(), op, value);
  }

  const where = or();
  if (pos < tokens.length) {
    const t = tokens[pos];
    throw bad(`Unexpected ${t.op ?? t.str ?? '['}`);
  }
  return where;
}

module.exports = { parse, FIELDS };
