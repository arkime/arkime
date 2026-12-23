/******************************************************************************/
/* whereExpression.js -- turns a search expression into an ArkimeDb where,
 * for the small collections (detections, history) that have their own fields
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const net = require('net');
const ArkimeDb = require('./arkimeDb');

/*
 * fields: { name: { db: [dbField, ...], type, values, exact, value, reverse, max } }
 *   name    - lower case, what the expression uses
 *   db      - the db fields, a match on any of them matches
 *   type    - str: keyword, text: keyword where *x* is case insensitive contains,
 *             int: a number that also takes < <= > >=, ip: an ip or cidr
 *   values  - the only values a str field takes
 *   exact   - only whole values, no wildcards or regex (ids)
 *   value   - int only, (v) => number, turns a value like "high" into its number
 *   reverse - int only, a bigger number sorts lower, so < and > swap
 *   max     - int only, the biggest number the db field holds (2147483647 for an ES integer),
 *             ES refuses a bigger one even in a range
 */

const MAX_LEN = 16384;
const MAX_TERMS = 200;
const MAX_LIST = 1000;

function bad (msg) {
  return Object.assign(new Error(msg), { status: 400 });
}

// Where the regex that starts at the / at i ends, its first unescaped / when the
// value ends there (end, space, ) or an operator), else -1
function regexEnd (str, i) {
  let j = i + 1;
  while (j < str.length && str[j] !== '/') {
    j += str[j] === '\\' ? 2 : 1;
  }
  if (j >= str.length) { return -1; }
  const next = str[j + 1];
  if (next === undefined || /\s/.test(next) || ')<>'.includes(next) || ['&&', '||', '==', '!='].includes(str.substr(j + 1, 2))) {
    return j;
  }
  return -1;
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
    } else if (c === '/' && tokens.length && tokens[tokens.length - 1].op && regexEnd(str, i) !== -1) {
      // a /regex/, a value like /api/sessions isn't one, the / after api doesn't end it
      const end = regexEnd(str, i);
      let v = '';
      for (let j = i + 1; j < end; j++) {
        if (str[j] === '\\' && str[j + 1] === '/') { j++; } else if (str[j] === '\\' && j + 1 < end) { v += str[j++]; }
        v += str[j];
      }
      tokens.push({ str: v, regex: true });
      i = end + 1;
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

function intValue (info, v) {
  const n = info.value ? info.value(v) : (/^-?\d+$/.test(v) ? +v : NaN);
  if (Number.isNaN(n)) { throw bad(`${v} is not a number`); }
  const max = info.max ?? Number.MAX_SAFE_INTEGER;
  if (!Number.isSafeInteger(n) || n > max || n < -max - 1) { throw bad(`${v} is out of range, the most is ${max}`); }
  return n;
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
  if (info.exact && (regex || /[*?]/.test(value))) { throw bad(`${fieldName} only matches whole values`); }
  if (regex) {
    if (info.type !== 'str' && info.type !== 'text') { throw bad(`${fieldName} doesn't take a regex`); }
    return { [dbField]: { $regex: value } };
  }
  switch (info.type) {
  case 'ip': return { [dbField]: { $cidr: ipValue(value) } };
  case 'int': return { [dbField]: intValue(info, value) };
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

function compare (fields, fieldName, op, tok) {
  const info = Object.hasOwn(fields, fieldName) ? fields[fieldName] : undefined;
  if (!info) {
    throw bad(`Unknown field ${fieldName}, the fields are ${Object.keys(fields).join(', ')}`);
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

  if (info.type !== 'int') { throw bad(`${fieldName} only takes == and !=`); }
  if (tok.list || tok.regex) { throw bad(`${op} takes one value`); }
  const value = intValue(info, tok.str);
  let dbOp = { '<': '$lt', '<=': '$lte', '>': '$gt', '>=': '$gte' }[op];
  if (info.reverse) {
    dbOp = { $lt: '$gt', $lte: '$gte', $gt: '$lt', $gte: '$lte' }[dbOp];
  }
  return anyOf(info.db.map(f => ({ [f]: { [dbOp]: value } })));
}

/**
 * Parse an expression like: severity >= medium && ip == 10.0.0.0/8 && rule != [a,b]
 * @param {string} expression - The expression
 * @param {object} fields - The fields the expression can use, see the top of this file
 * @returns {object} a db where, or undefined when the expression is empty
 */
function parse (expression, fields) {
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
    return compare(fields, field.str.toLowerCase(), op, value);
  }

  const where = or();
  if (pos < tokens.length) {
    const t = tokens[pos];
    throw bad(`Unexpected ${t.op ?? t.str ?? '['}`);
  }
  return ArkimeDb.userWhere(where);
}

module.exports = { parse };
