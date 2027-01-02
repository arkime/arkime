/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests for long lists in search expressions. Run with `npm run test:unit`.
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';

const cjsRequire = createRequire(import.meta.url);
const { parser } = cjsRequire('../viewer/arkimeparser.js');

// As many ip fields as Arkime has, two with a port
const fieldsMap = { ip: { dbField: 'ipall', exp: 'ip', type: 'ip' } };
for (let i = 0; i < 30; i++) {
  fieldsMap[`ip.f${i}`] = { dbField: `f${i}.ip`, exp: `ip.f${i}`, type: 'ip', portField: i < 2 ? `f${i}.port` : undefined };
}
fieldsMap['host.http'] = { dbField: 'http.host', exp: 'host.http', type: 'termfield' };
fieldsMap.view = { dbField: 'viewand', exp: 'view', type: 'viewand' };

const parse = (expression, views = {}) => {
  parser.yy = { fieldsMap, dbFieldsMap: {}, views, shortcuts: {}, shortcutTypeMap: { ip: 'ip', termfield: 'string' }, cost: { total: 0 } };
  return parser.parse(expression);
};
const ips = (n) => Array.from({ length: n }, (_, i) => `10.${Math.floor(i / 65536)}.${Math.floor(i / 256) % 256}.${i % 256}`);
const tooMany = (err) => err.i18n === 'api.query.tooManyValues';

describe('expression lists', () => {
  test('a list on ip searches every ip field', () => {
    const { should } = parse('ip == [1.2.3.4, 10.1, 5.6.7.8:80, :90]').bool;
    const terms = should.filter(s => s.terms);
    assert.equal(terms.length, 32);
    for (const t of terms.slice(0, 30)) { assert.deepEqual(Object.values(t.terms)[0], ['1.2.3.4', '10.1.0.0/16']); }
    // the two with a port, only on the fields that have one
    assert.equal(should.filter(s => s.bool).length, 2);
    assert.deepEqual(should.slice(-2), [{ terms: { 'f0.port': [90] } }, { terms: { 'f1.port': [90] } }]);
  });

  test('a bad item is still an error', () => {
    for (const bad of ['1.2.3.400', 'x', '1.2.3.4/33', '1.2.3.4:99999']) {
      assert.throws(() => parse(`ip == [1.2.3.4,${bad}]`), err => /api.query.invalid(Ip|Port)/.test(err.i18n), bad);
    }
  });

  test('65,536 items work', () => {
    const list = ips(65536).join(',');
    assert.equal(parse(`ip == [${list}]`).bool.should.find(s => s.terms['f29.ip']).terms['f29.ip'].length, 65536);
    assert.equal(parse(`ip.f0 == [${list}]`).bool.should[0].terms['f0.ip'].length, 65536);
    assert.equal(parse(`host.http == [${list}]`).terms['http.host'].length, 65536);
  });

  test('too many are refused, however they are written', () => {
    assert.throws(() => parse(`ip == [${'1,'.repeat(500000)}1]`), tooMany);
    assert.throws(() => parse(`ip == ]${'1,'.repeat(50000)}1[`), tooMany);
    assert.throws(() => parse(`ip == [${'1:1,'.repeat(200000)}1:1]`), tooMany);
    assert.throws(() => parse('ip==1||'.repeat(50000) + 'ip==1'), tooMany);
  });

  test('views count with the expression they are in', () => {
    const views = { long: { expression: `ip == [${ips(65536).join(',')}]` } };
    parse('view == long', views);
    assert.throws(() => parse('view == long || view == long || view == long', views), tooMany);
  });
});
