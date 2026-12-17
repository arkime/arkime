/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests for common/whereExpression.js and the detections and history field
tables that use it. Run with `npm run test:unit`.
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';

const cjsRequire = createRequire(import.meta.url);
const WhereExpression = cjsRequire('../common/whereExpression.js');
const DetectionExpression = cjsRequire('../viewer/detectionExpression.js');
const HistoryAPIs = cjsRequire('../viewer/apiHistory.js');

const FIELDS = {
  name: { db: ['name'], type: 'str' },
  msg: { db: ['msg'], type: 'text' },
  id: { db: ['id'], type: 'str', exact: true },
  state: { db: ['state'], type: 'str', values: ['on', 'off'] },
  n: { db: ['n'], type: 'int' },
  level: { db: ['level'], type: 'int', value: v => ({ high: 1, low: 2 })[v] ?? Number(v), reverse: true },
  ip: { db: ['src', 'dst'], type: 'ip' }
};

const parse = (e) => WhereExpression.parse(e, FIELDS);

describe('WhereExpression.parse', () => {
  test('empty is no where', () => {
    assert.equal(parse(''), undefined);
    assert.equal(parse('   '), undefined);
  });

  test('values and operators', () => {
    for (const [expression, where] of [
      ['name == bob', { name: 'bob' }],
      ['NAME == bob', { name: 'bob' }],
      ['name == "a b"', { name: 'a b' }],
      ['name == "a \\"b\\""', { name: 'a "b"' }],
      ['name == b*', { name: { $wildcard: 'b*' } }],
      ['name == *b*', { name: { $wildcard: '*b*' } }],
      ['msg == *b*', { msg: { $icontains: 'b' } }],
      ['msg == *b?*', { msg: { $wildcard: '*b?*' } }],
      ['name == /b.*/', { name: { $regex: 'b.*' } }],
      ['name == /a\\/b/', { name: { $regex: 'a/b' } }],
      ['name == [a,"b",c]', { name: { $in: ['a', 'b', 'c'] } }],
      ['name == [a,b*]', { $or: [{ name: 'a' }, { name: { $wildcard: 'b*' } }] }],
      ['name != bob', { $not: { name: 'bob' } }],
      ['name == EXISTS!', { name: { $exists: true } }],
      ['name == "EXISTS!"', { name: 'EXISTS!' }],
      ['n > 5', { n: { $gt: 5 } }],
      ['n<=-5', { n: { $lte: -5 } }],
      ['n == [1,2]', { n: { $in: [1, 2] } }],
      ['level >= high', { level: { $lte: 1 } }],
      ['level < low', { level: { $gt: 2 } }],
      ['ip == 10.0.0.0/8', { $or: [{ src: { $cidr: '10.0.0.0/8' } }, { dst: { $cidr: '10.0.0.0/8' } }] }],
      ['ip != ::1', { $not: { $or: [{ src: { $cidr: '::1' } }, { dst: { $cidr: '::1' } }] } }],
      ['state == on', { state: 'on' }]
    ]) {
      assert.deepEqual(parse(expression), where, expression);
    }
  });

  test('a value that starts with / is a regex only when its closing / ends it', () => {
    assert.deepEqual(parse('name == /api/sessions'), { name: '/api/sessions' });
    assert.deepEqual(parse('name == /api/sessions/'), { name: '/api/sessions/' });
    assert.deepEqual(parse('name == /api'), { name: '/api' });
    assert.deepEqual(parse('name == /api/&&n == 1'), { $and: [{ name: { $regex: 'api' } }, { n: 1 }] });
    assert.deepEqual(parse('(name == /a/)'), { name: { $regex: 'a' } });
    assert.deepEqual(parse('name == [/api/a,/api/b]'), { name: { $in: ['/api/a', '/api/b'] } });
  });

  test('and, or, not and parentheses', () => {
    assert.deepEqual(parse('name == a && n == 1 || n == 2'), { $or: [{ $and: [{ name: 'a' }, { n: 1 }] }, { n: 2 }] });
    assert.deepEqual(parse('name == a && (n == 1 || n == 2)'), { $and: [{ name: 'a' }, { $or: [{ n: 1 }, { n: 2 }] }] });
    assert.deepEqual(parse('!name == a'), { $not: { name: 'a' } });
    assert.deepEqual(parse('!(name == a || !n == 1)'), { $not: { $or: [{ name: 'a' }, { $not: { n: 1 } }] } });
  });

  test('errors are 400s that say what is wrong', () => {
    for (const [expression, msg] of [
      ['nope == 1', /Unknown field nope, the fields are name, msg/],
      ['constructor == 1', /Unknown field constructor/],
      ['__proto__ == 1', /Unknown field __proto__/],
      ['name', /Expected an operator after name/],
      ['name ==', /Expected a value after name ==/],
      ['== a', /Expected a field name/],
      ['"name" == a', /Expected a field name/],
      ['name == a b', /Unexpected b/],
      ['(name == a', /Missing \)/],
      ['name == "a', /Missing closing "/],
      ['name == [a', /Missing closing \]/],
      ['name == []', /A list needs 1 to 1000 items/],
      ['name > a', /name only takes == and !=/],
      ['n == abc', /abc is not a number/],
      ['n == 1.5', /1.5 is not a number/],
      ['n > 99999999999999999999', /99999999999999999999 is out of range/],
      ['n > [1,2]', /> takes one value/],
      ['n == /1/', /n doesn't take a regex/],
      ['ip == 10.0.0.0/33', /not an ip or cidr/],
      ['ip == fe80::1%en0', /not an ip or cidr/],
      ['ip == bob', /not an ip or cidr/],
      ['id == a*', /id only matches whole values/],
      ['id == /a/', /id only matches whole values/],
      ['state == maybe', /state is one of on, off/]
    ]) {
      assert.throws(() => parse(expression), (err) => err.status === 400 && msg.test(err.message), expression);
    }
  });

  test('limits', () => {
    assert.throws(() => parse(5), /must be a string/);
    assert.throws(() => parse('n == 1 && '.repeat(2000) + 'n == 1'), /too long/);
    assert.throws(() => parse(Array.from({ length: 201 }, () => 'n == 1').join(' && ')), /too many terms/);
    assert.ok(parse(Array.from({ length: 200 }, () => 'n == 1').join(' && ')));
    assert.throws(() => parse(`name == [${Array.from({ length: 1001 }, (v, i) => i).join(',')}]`), /A list needs/);
  });
});

describe('detections fields', () => {
  test('severity, ports and ids', () => {
    assert.deepEqual(DetectionExpression.parse('severity >= medium'), { 'event.severity': { $lte: 2 } });
    assert.deepEqual(DetectionExpression.parse('severity == 1'), { 'event.severity': 1 });
    assert.deepEqual(DetectionExpression.parse('port.dst == 53'), { 'destination.port': 53 });
    assert.deepEqual(DetectionExpression.parse('detection.id == abc'), { id: 'abc' });
    assert.deepEqual(DetectionExpression.parse('status != archived'), { $not: { 'triage.status': 'archived' } });
    assert.throws(() => DetectionExpression.parse('severity == bogus'), /bogus is not a severity/);
    assert.throws(() => DetectionExpression.parse('port == -1'), /-1 is not a number/);
    assert.throws(() => DetectionExpression.parse('id == a*'), /only matches whole values/);
    assert.throws(() => DetectionExpression.parse('status == open'), /status is one of new, escalated, tuning, archived/);
  });
});

describe('history fields', () => {
  test('an expression', () => {
    assert.deepEqual(HistoryAPIs.expressionWhere('api == /api/sessions && query.time > 1000', false),
      { $and: [{ api: '/api/sessions' }, { queryTime: { $gt: 1000 } }] });
    assert.deepEqual(HistoryAPIs.expressionWhere('view == *x* || records.filtered == 0', false),
      { $or: [{ 'view.name': { $icontains: 'x' } }, { recordsFiltered: 0 }] });
  });

  test('numbers past an ES integer are refused, records.filtered and total are long', () => {
    for (const field of ['range', 'query.time', 'records.returned']) {
      assert.deepEqual(HistoryAPIs.expressionWhere(`${field} > -2147483648 && ${field} < 2147483647`, false).$and.length, 2, field);
      assert.throws(() => HistoryAPIs.expressionWhere(`${field} > 2147483648`, false), /out of range, the most is 2147483647/, field);
      assert.throws(() => HistoryAPIs.expressionWhere(`${field} > -2147483649`, false), /out of range/, field);
    }
    assert.deepEqual(HistoryAPIs.expressionWhere('records.filtered > 3000000000', false), { recordsFiltered: { $gt: 3000000000 } });
  });

  test('text with no == != < or > is found anywhere', () => {
    const where = HistoryAPIs.expressionWhere('  ip.src ', false);
    assert.deepEqual(where.$or.map(w => Object.keys(w)[0]), ['expression', 'userId', 'api', 'view.name', 'view.expression']);
    assert.ok(where.$or.every(w => Object.values(w)[0].$contains === 'ip.src'));
    assert.equal(HistoryAPIs.expressionWhere('', false), undefined);
    assert.equal(HistoryAPIs.expressionWhere(['a'], false), undefined);
  });

  test('forced.expression is only for admins', () => {
    assert.deepEqual(HistoryAPIs.expressionWhere('forced.expression == EXISTS!', true), { forcedExpression: { $exists: true } });
    assert.throws(() => HistoryAPIs.expressionWhere('forced.expression == EXISTS!', false), /Unknown field forced.expression/);
    assert.throws(() => HistoryAPIs.expressionWhere('user == a || forced.expression == b', false), /Unknown field forced.expression/);
  });
});
