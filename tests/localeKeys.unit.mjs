/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Checks how tests/localeKeys.mjs decides a locale key is used, mostly the keys
the code builds, which a search for the key itself can't find. #4577 removed
search.lastWeeks and hunts.status.paused as unused because of that.
Run with `npm run test:unit`.
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { findUnused, keyParts, partsPattern, scanSource } from './localeKeys.mjs';

const SECTIONS = new Set(['search', 'hunts', 'files', 'stats', 'sessions', 'parliament', 'help']);

// whether the source uses the key
function uses (source, key) {
  const { exact, built } = scanSource(source, SECTIONS);
  if (exact.has(key)) { return true; }
  for (let i = key.lastIndexOf('.'); i > 0; i = key.lastIndexOf('.', i - 1)) {
    if (exact.has(key.slice(0, i))) { return true; }
  }
  return built.some(b => b.pattern.test(key));
}

describe('locale keys', () => {
  test('key parts', () => {
    assert.deepEqual(keyParts('`search.last${p.unit}s`'), ['search.last', null, 's']);
    assert.deepEqual(keyParts('\'hunts.status.\' + status'), ['hunts.status.', null]);
    assert.deepEqual(keyParts('\'a.\' + fn(\'x\', y) + \'Name\''), ['a.', null, 'Name']);
    assert.deepEqual(keyParts('`a.${b ? `c` : \'d\'}.e`'), ['a.', null, '.e']);
    assert.equal(partsPattern([null]), undefined);
    assert.equal(partsPattern([null, '.']), undefined);
  });

  test('keys written out', () => {
    assert.ok(uses('{{ $t(\'search.lastDays\', 1) }}', 'search.lastDays'));
    assert.ok(uses('<span v-t="\'files.name\'" :title="$t("files.help")">', 'files.help'));
    assert.ok(uses('meta: { title: [\'files.title\'] }', 'files.title'));
    assert.ok(!uses('$t(\'search.lastDays\')', 'search.lastHours'));
  });

  test('a name for part of the locale uses all of it', () => {
    assert.ok(uses('$tm(\'help.notes\')', 'help.notes.first'));
    assert.ok(!uses('$tm(\'help.notes\')', 'help.other'));
  });

  test('keys built in a t() call', () => {
    const time = 'last: this.$t(`search.last${p.unit}s`, p.count)';
    for (const key of ['search.lastWeeks', 'search.lastMonths', 'search.lastYears']) {
      assert.ok(uses(time, key), key);
    }
    assert.ok(!uses(time, 'search.lastWeek'));
    assert.ok(!uses(time, 'search.lastly.ups'), 'what the code fills in has no dot');

    assert.ok(uses('{{ $t(`hunts.status.${status}`) }}', 'hunts.status.paused'));
    assert.ok(uses('t(\'hunts.status.\' + status)', 'hunts.status.paused'));
    assert.ok(uses('translate(req, `files.${id}Name`, params)', 'files.sizeName'));
    assert.ok(uses('ctx.t(`files.${a}.${b}`)', 'files.x.y'));
  });

  test('keys built outside a t() call', () => {
    assert.ok(uses('const key = `files.${opt.id}Help`;', 'files.sizeHelp'));
    assert.ok(uses('v-i18n-value="\'search.timeBounding-\'"', 'search.timeBounding-first'));
    assert.ok(uses('v-i18n-value="\'stats.cstats.\'"', 'stats.cstats.memory'));
    assert.ok(uses('const k = \'hunts.status.\' + s;', 'hunts.status.paused'));
    // a config setting and a file name, not keys
    assert.ok(!uses('setOverride(\'parliament.\' + key, value)', 'parliament.dropsPerSecTip'));
    assert.ok(!uses('const filename = `sessions.${format}`;', 'sessions.title'));
  });

  test('a key built from nothing but a variable matches no key', () => {
    assert.ok(!uses('$t(key)', 'files.name'));
    assert.ok(!uses('$t(`${key}`)', 'files.name'));
  });

  test('the app uses the keys #4577 removed by mistake', () => {
    const { unused } = findUnused();
    for (const key of ['search.lastWeeks', 'search.lastMonths', 'search.lastYears', 'hunts.status.paused']) {
      assert.ok(!unused.includes(key), key);
    }
  });
});
