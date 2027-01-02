/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Each notifier ships its field help in other languages in a <name>.i18n.json
next to its <name>.js (common/notifier.js loadI18n). This checks every shipped
notifier's file covers every field in every language, and that the loader
fills the numbers a help quotes. Run with `npm run test:unit`.
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const cjsRequire = createRequire(import.meta.url);
const COMMON = path.join(path.dirname(fileURLToPath(import.meta.url)), '..', 'common');
const Notifier = cjsRequire('../common/notifier.js');

const LANGS = ['de', 'es', 'et', 'fr', 'ja', 'ko', 'pt-BR', 'zh', 'x-pl'];
const PLACEHOLDER = /\{(\w+)\}/g;

// the types a notifier file registers
function typesOf (file) {
  const types = {};
  cjsRequire(file).init({ register: (type, info) => { types[type] = info; } });
  return types;
}

const files = fs.readdirSync(COMMON).filter(f => /^notifier\..+\.js$/.test(f)).map(f => path.join(COMMON, f));

describe('notifier i18n files', () => {
  for (const file of files) {
    const base = path.basename(file);
    const i18nFile = file.replace(/\.js$/, '.i18n.json');

    test(`${base} has every field's help in every language`, () => {
      const types = typesOf(file);
      const i18n = JSON.parse(fs.readFileSync(i18nFile, 'utf8'));
      assert.deepEqual(Object.keys(i18n).sort(), [...LANGS].sort(), 'its languages');

      for (const lang of LANGS) {
        assert.deepEqual(Object.keys(i18n[lang]).sort(), Object.keys(types).sort(), `${lang} types`);
        for (const [type, info] of Object.entries(types)) {
          const described = info.fields.filter(f => f.description);
          assert.deepEqual(Object.keys(i18n[lang][type].fields).sort(), described.map(f => f.name).sort(), `${lang} ${type} fields`);
          for (const field of described) {
            const help = i18n[lang][type].fields[field.name].help;
            assert.ok(typeof help === 'string' && help.length > 0, `${lang} ${type}.${field.name} help`);
            // what it quotes from the code is what the code can fill
            const used = [...help.matchAll(PLACEHOLDER)].map(m => m[1]);
            assert.deepEqual([...new Set(used)].sort(), Object.keys(field.descriptionParams ?? {}).sort(), `${lang} ${type}.${field.name} placeholders`);
          }
          // what the type's validate refuses, with the same params as the English
          const messages = info.messages ?? {};
          assert.deepEqual(Object.keys(i18n[lang][type].messages ?? {}).sort(), Object.keys(messages).sort(), `${lang} ${type} messages`);
          for (const [key, english] of Object.entries(messages)) {
            const message = i18n[lang][type].messages[key];
            assert.ok(typeof message === 'string' && message.length > 0, `${lang} ${type} message ${key}`);
            const names = (text) => [...new Set([...text.matchAll(PLACEHOLDER)].map(m => m[1]))].sort();
            assert.deepEqual(names(message), names(english), `${lang} ${type} message ${key} placeholders`);
          }
        }
      }
    });
  }

  test('the loader fills the numbers a help quotes from descriptionParams', () => {
    const file = path.join(COMMON, 'notifier.pushover.js');
    Notifier.notifierTypes = typesOf(file);
    Notifier.loadI18n(file, ['pushover']);
    const { i18n, fields } = Notifier.notifierTypes.pushover;
    const retry = fields.find(f => f.name === 'retry');
    for (const lang of LANGS) {
      const help = i18n[lang].fields.retry.help;
      assert.ok(!/[{}]/.test(help), `${lang} has nothing left to fill: ${help}`);
      assert.ok(help.includes(String(retry.descriptionParams.min)) && help.includes(String(retry.descriptionParams.default)), `${lang} quotes the limits: ${help}`);
    }
  });

  test('the loader passes on the messages a type declares', () => {
    const file = path.join(COMMON, 'notifier.snmp.js');
    Notifier.notifierTypes = typesOf(file);
    Notifier.loadI18n(file, ['snmp']);
    const { i18n, messages } = Notifier.notifierTypes.snmp;
    for (const lang of LANGS) {
      assert.deepEqual(Object.keys(i18n[lang].messages).sort(), Object.keys(messages).sort(), lang);
    }
    assert.equal(i18n.de.messages.v3AuthNeedsKey, 'Das SNMPv3-Authentifizierungsprotokoll benötigt einen Authentifizierungsschlüssel');
  });

  test('a notifier with no i18n file keeps what it sets itself, and stays English otherwise', () => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'arkime-notifier-'));
    try {
      Notifier.notifierTypes = {
        mine: {
          name: 'Mine',
          type: 'mine',
          fields: [{ name: 'url', description: 'Where to post, at most 5 a minute', descriptionParams: { max: 5 } }, { name: 'other', description: 'Other' }],
          i18n: { de: { fields: { url: { help: 'Wohin gesendet wird, höchstens {max} pro Minute' }, gone: { help: 'kein Feld' } } } }
        },
        plain: { name: 'Plain', type: 'plain', fields: [{ name: 'url', description: 'Where to post' }] }
      };
      Notifier.loadI18n(path.join(dir, 'notifier.mine.js'), ['mine', 'plain']);
      assert.deepEqual(Notifier.notifierTypes.mine.i18n, { de: { fields: { url: { help: 'Wohin gesendet wird, höchstens 5 pro Minute' } } } });
      assert.deepEqual(Notifier.notifierTypes.plain.i18n, {});
    } finally {
      fs.rmSync(dir, { recursive: true, force: true });
    }
  });

  test('a broken i18n file leaves its notifiers in English', () => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'arkime-notifier-'));
    const log = console.log;
    try {
      fs.writeFileSync(path.join(dir, 'notifier.bad.i18n.json'), '{ not json');
      Notifier.notifierTypes = { bad: { name: 'Bad', type: 'bad', fields: [{ name: 'url', description: 'Where to post' }] } };
      console.log = () => {};
      Notifier.loadI18n(path.join(dir, 'notifier.bad.js'), ['bad']);
      assert.deepEqual(Notifier.notifierTypes.bad.i18n, {});
    } finally {
      console.log = log;
      fs.rmSync(dir, { recursive: true, force: true });
    }
  });
});
