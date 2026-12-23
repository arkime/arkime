/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests for the config page's redaction. Run with `npm run test:unit`.
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';

const cjsRequire = createRequire(import.meta.url);
const ViewConfig = cjsRequire('../common/viewConfig.js');
const ArkimeUtil = cjsRequire('../common/arkimeUtil.js');

describe('ViewConfig unredactValue', () => {
  const url = 'postgres://u:pw1@db1/arkime';

  test('an unchanged value is the stored one', () => {
    const { value } = ViewConfig.redactValue('usersDbUrl', url);
    assert.equal(value, 'postgres://u:[redacted]@db1/arkime');
    assert.equal(ViewConfig.unredactValue('usersDbUrl', value, url), url);
    assert.equal(ViewConfig.unredactValue('apiKey', '[redacted]', 'abc'), 'abc');
  });

  test('an edited value keeps the secrets it still has [redacted]', () => {
    assert.equal(ViewConfig.unredactValue('usersDbUrl', 'postgres://u:[redacted]@db2/arkime', url), 'postgres://u:pw1@db2/arkime');
    const remote = 'url:https://a:p2@h;passwordSecret:sec;name:T';
    assert.equal(ViewConfig.unredactValue('remote', 'url:https://a:[redacted]@h;passwordSecret:[redacted];name:X', remote),
      'url:https://a:p2@h;passwordSecret:sec;name:X');
  });

  test('a retyped secret is saved as typed', () => {
    assert.equal(ViewConfig.unredactValue('usersDbUrl', 'postgres://u:new@db2/arkime', url), 'postgres://u:new@db2/arkime');
  });

  test('a [redacted] that no longer lines up is refused', () => {
    assert.throws(() => ViewConfig.unredactValue('usersDbUrl', 'postgres://u:[redacted]@a,postgres://u:[redacted]@b', url), /can't be matched/);
    assert.throws(() => ViewConfig.unredactValue('apiKey', '[redacted]x', 'abc'), /can't be matched/);
  });

  test('a [redacted] moved to where it would show is refused', () => {
    const es = 'https://user:pw@es:9200';
    assert.throws(() => ViewConfig.unredactValue('elasticsearch', 'https://es:9200/[redacted]', es), /can't be matched/);
    assert.throws(() => ViewConfig.unredactValue('elasticsearch', 'https://user@es:9200/?q=[redacted]', es), /can't be matched/);
    const query = 'search index=x token=abc123';
    assert.throws(() => ViewConfig.unredactValue('query', 'search index=x [redacted]', query), /can't be matched/);
    assert.equal(ViewConfig.unredactValue('query', 'search index=y token=[redacted]', query), 'search index=y token=abc123');
  });
});

describe('isPP', () => {
  test('refuses what is on every object and not an id that only starts with __', () => {
    const names = [...Object.getOwnPropertyNames(Object.prototype).filter(k => k.startsWith('__')), 'constructor', 'prototype'];
    assert.ok(names.includes('__proto__'));
    for (const bad of names) {
      assert.equal(ArkimeUtil.isPP(bad), true, bad);
      assert.equal(ArkimeUtil.isPP(['a', bad]), true, `${bad} in a list`);
    }
    assert.equal(ArkimeUtil.isPP('__proto__.x'), true);
    for (const id of ['__v7fQAAAAAAAAAAAAAA', '__', 'a__proto__', undefined, 5]) {
      assert.equal(ArkimeUtil.isPP(id), false, String(id));
      assert.equal(ArkimeUtil.isPP([id]), false, `${id} in a list`);
    }
  });
});

describe('redactUrls', () => {
  const cases = {
    'https://elastic:p@ssTAIL@db:9200': 'https://elastic:[redacted]@db:9200',
    'https://token@h/x': 'https://[redacted]@h/x',
    'https://u:p 1@h/x': 'https://u:[redacted]@h/x',
    'https://u:p1@h1:9200,https://u:p@2@h2;http://h3': 'https://u:[redacted]@h1:9200,https://u:[redacted]@h2;http://h3',
    'http://h:9200/x?mail=a@b.c': 'http://h:9200/x?mail=a@b.c',
    'redis://:pa/ss@r:6379/0': 'redis://:[redacted]@r:6379/0',
    'redis-sentinel://sent:pa/ss@h:26379/n/0': 'redis-sentinel://[redacted]@h:26379/n/0',
    'redis-cluster://:p?a#s/s@h:6379/0': 'redis-cluster://:[redacted]@h:6379/0',
    'redis://h1/0;redis://:p@h2/0': 'redis://h1/0;redis://:[redacted]@h2/0',
    'memcached://alice:one@m1:11211,bob:t@wo@m2,m3': 'memcached://alice:[redacted]@m1:11211,bob:[redacted]@m2,m3',
    'memcached://m1:11211,m2': 'memcached://m1:11211,m2',
    'url:http://h:8124;passwordSecret:p@ss;name:T': 'url:http://h:8124;passwordSecret:[redacted];name:T',
    'https://u:p;token=x@h/': 'https://u:[redacted]@h/',
    'url:http://us:pw@h:8124;passwordSecret:ab@cd;name:T': 'url:http://us:[redacted]@h:8124;passwordSecret:[redacted];name:T',
    'http://us:pw@h,name:x,elasticsearchBasicAuth:u:ab@cd;http://h2': 'http://us:[redacted]@h,name:x,elasticsearchBasicAuth:[redacted];http://h2',
    'http://h:80,name:x,elasticsearchAPIKey:ab@cd;http://h2': 'http://h:80,name:x,elasticsearchAPIKey:[redacted];http://h2',
    'http://[::1]:80;passwordSecret:ab@cd;name:T': 'http://[::1]:80;passwordSecret:[redacted];name:T',
    'http://u:pa/ss@h:9200/x': 'http://u:[redacted]@h:9200/x',
    'postgres://u:p?q#r@h/db': 'postgres://u:[redacted]@h/db',
    'http://[::1]:9200/a@b': 'http://[::1]:9200/a@b',
    'redis-sentinel://p;auth=w@z:S@h:1/n/0': 'redis-sentinel://[redacted]@h:1/n/0'
  };
  for (const [value, shown] of Object.entries(cases)) {
    test(value, () => {
      assert.equal(ViewConfig.redactValue('setting', value).value, shown);
      if (shown !== value) {
        assert.equal(ViewConfig.unredactValue('setting', `${shown} `, value), `${value} `, 'an edited one gets its secrets back');
      }
    });
  }

  test('a long hostile value is quick', () => {
    const start = Date.now();
    for (const s of ['redis://;', 'a', 'http://a;', 'memcached://', '://', 'http://h;pass:', 'redis://a@', 'http://a:b/', 'http://a:b/@']) { ArkimeUtil.redactUrls(s.repeat(100000)); }
    assert.ok(Date.now() - start < 2000, `took ${Date.now() - start} ms`);
  });

  test('a long plain value is quick', () => {
    const start = Date.now();
    assert.equal(ViewConfig.redactValue('plain', 'c'.repeat(200000)).redacted, false);
    assert.ok(Date.now() - start < 2000, `took ${Date.now() - start} ms`);
  });

  test('the database down message has no part of the password', () => {
    const { log } = console;
    let out = '';
    console.log = (...args) => { out += args.join(' '); };
    try { ArkimeUtil.searchErrorMsg('down', ['http://elastic:p@ssTAIL@h:9200'], 'x'); } finally { console.log = log; }
    assert.match(out, /http:\/\/\*\*\*@h:9200/);
    assert.doesNotMatch(out, /ssTAIL|p@/);
  });
});
