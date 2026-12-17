/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Each app's Help page is one Vue file per language (Help.<language>.vue next
to Help.en.vue). This checks every language has every app's page and that
each still has the English page's elements, code samples and script, so a
section added to the English page is not silently missing from the others.
Run with `npm run test:unit`; `node tests/helpI18n.mjs check` reports the
same differences, and `node tests/helpI18n.mjs pseudo` rewrites the x-pl pages.
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import { HELP_DIRS, LANGS, checkPage, helpFile, pseudoPage } from './helpI18n.mjs';

describe('help pages', () => {
  for (const app of Object.keys(HELP_DIRS)) {
    for (const lang of LANGS) {
      test(`${app} Help.${lang}.vue is in step with Help.en.vue`, () => {
        assert.deepEqual(checkPage(app, lang), []);
      });
    }

    test(`${app} Help.x-pl.vue is what the English page generates`, () => {
      const generated = pseudoPage(fs.readFileSync(helpFile(app, 'en'), 'utf8'));
      assert.ok(generated === fs.readFileSync(helpFile(app, 'x-pl'), 'utf8'), 'run: node tests/helpI18n.mjs pseudo');
    });
  }

  test('viewer side nav ids all have a heading and a title', () => {
    const dir = path.dirname(helpFile('viewer', 'en'));
    const ids = [...fs.readFileSync(path.join(dir, 'HelpNav.vue'), 'utf8').matchAll(/\bid: '(\w+)'/g)].map(m => m[1]);
    assert.ok(ids.length > 40);
    const page = fs.readFileSync(helpFile('viewer', 'en'), 'utf8');
    // the fields heading is in HelpFields.vue
    const fields = fs.readFileSync(path.join(dir, 'HelpFields.vue'), 'utf8');
    for (const id of ids) {
      assert.ok(page.includes(`id="${id}"`) || fields.includes(`id="${id}"`), `no heading with id="${id}"`);
      assert.match(page, new RegExp(`^\\s+${id}: '`, 'm'), `no navTitles entry for ${id}`);
    }
  });
});
