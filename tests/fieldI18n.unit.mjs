/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests for the fields' names in each language: the page side
(viewer/vueapp/src/components/search/fieldI18n.js) and how the viewer merges
the *.i18n.json files (viewer/fieldI18n.js). Run with `npm run test:unit`.
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';

const { fieldNames, localizeField, fieldLanguages, groupNames } = await import('../viewer/vueapp/src/components/search/fieldI18n.js');
const FieldI18n = createRequire(import.meta.url)('../viewer/fieldI18n.js');

// the en.json fields.* messages
const MESSAGES = {
  selectorName: '{group} {name}',
  countName: '{name} Cnt',
  countHelp: 'Unique number of {help}',
  geoName: '{name} GEO',
  geoHelp: 'GeoIP country string calculated from the {help}',
  asnName: '{name} ASN',
  asnHelp: 'GeoIP ASN string calculated from the {help}',
  rirName: '{name} RIR',
  rirHelp: 'Regional Internet Registry string calculated from {help}'
};
const t = (key, params) => MESSAGES[key].replace(/\{(\w+)\}/g, (m, p) => params[p]);

const bundle = {
  en: {
    groups: { general: '', smb: 'SMB', email: 'Email', dns: 'DNS' },
    fields: {
      'smb.fn': { name: 'Filename', help: 'SMB file names' },
      'smb.os': { name: 'OS', selector: 'SMB Operating System' },
      'ip.email': { name: 'IP' },
      'ip.dns': { name: 'IP' },
      'ip.src': { name: 'Src IP' }
    }
  },
  de: {
    groups: { smb: 'SMB DE' },
    fields: { 'smb.fn': { name: 'Dateiname' } }
  },
  pt: { fields: { 'smb.fn': { name: 'Nome do arquivo' } } }
};

function makeFields () {
  const list = [
    { exp: 'smb.fn', group: 'smb', type: 'termfield', friendlyName: 'Filename', help: 'SMB files opened' },
    { exp: 'smb.fn.cnt', group: 'smb', type: 'integer', friendlyName: 'Filename Cnt', help: 'Unique number of SMB files opened' },
    { exp: 'smb.os', group: 'smb', type: 'termfield', friendlyName: 'OS', help: 'SMB OS' },
    { exp: 'smb.share', group: 'smb', type: 'termfield', friendlyName: 'Share', help: 'SMB shares' },
    { exp: 'ip.email', group: 'email', type: 'ip', friendlyName: 'IP', help: 'Email IP address' },
    { exp: 'country.email', group: 'email', type: 'uptermfield', friendlyName: ' GEO', help: 'GeoIP country string calculated from the Email IP address' },
    { exp: 'ip.dns', group: 'dns', type: 'ip', friendlyName: 'IP', help: 'IP from DNS result' },
    { exp: 'asn.dns', group: 'dns', type: 'termfield', friendlyName: 'DNS  ASN', help: 'GeoIP ASN string calculated from the IP from DNS result' },
    { exp: 'ip.src', group: 'general', type: 'ip', friendlyName: 'Src IP', help: 'Source IP' },
    { exp: 'ip.src.rir', group: 'general', type: 'uptermfield', friendlyName: 'Src IP RIR', help: 'RIR' },
    { exp: 'smb.fn.country', group: 'smb', type: 'termfield', friendlyName: 'Not GEO', help: 'not derived' }
  ];
  return Object.fromEntries(list.map(f => [f.exp, f]));
}

function names (exp, locale = 'en', fieldsMap = makeFields()) {
  const f = fieldsMap[exp];
  const ctx = { bundle, langs: fieldLanguages(locale), groups: groupNames(bundle, locale), fieldsMap, t };
  return fieldNames(exp, f.group, { friendlyName: f.friendlyName, help: f.help }, ctx);
}

describe('fieldLanguages', () => {
  test('own, base, then English', () => {
    assert.deepEqual(fieldLanguages('pt-BR'), ['pt-BR', 'pt', 'en']);
    assert.deepEqual(fieldLanguages('de'), ['de', 'en']);
    assert.deepEqual(fieldLanguages('en'), ['en']);
    assert.deepEqual(fieldLanguages(undefined), ['en']);
  });
});

describe('fieldNames', () => {
  test('selector name is {group} {name}, detail is the name', () => {
    assert.deepEqual(names('smb.fn'), { friendlyName: 'SMB Filename', shortName: 'Filename', help: 'SMB file names' });
  });

  test('general fields get no group', () => {
    assert.equal(names('ip.src').friendlyName, 'Src IP');
  });

  test('a selector override wins', () => {
    assert.equal(names('smb.os').friendlyName, 'SMB Operating System');
    assert.equal(names('smb.os').shortName, 'OS');
  });

  test('an unnamed field keeps the db name and help', () => {
    assert.deepEqual(names('smb.share'), { friendlyName: 'Share', help: 'SMB shares' });
  });

  test('the page language, then its base, then English', () => {
    assert.equal(names('smb.fn', 'de').friendlyName, 'SMB DE Dateiname');
    assert.equal(names('smb.fn', 'pt-BR').shortName, 'Nome do arquivo');
    // English help when the language has none
    assert.equal(names('smb.fn', 'de').help, 'SMB file names');
    // English override isn't used for a translated name
    assert.equal(names('smb.os', 'de').friendlyName, 'SMB Operating System');
  });

  test('.cnt is built from its base field', () => {
    assert.deepEqual(names('smb.fn.cnt'), { friendlyName: 'SMB Filename Cnt', shortName: 'Filename Cnt', help: 'Unique number of SMB file names' });
  });

  test('GEO, ASN and RIR are built from the IP field', () => {
    assert.equal(names('country.email').friendlyName, 'Email IP GEO');
    assert.equal(names('asn.dns').friendlyName, 'DNS IP ASN');
    assert.equal(names('ip.src.rir').friendlyName, 'Src IP RIR');
    // the base's help didn't change, so the db's stays
    assert.equal(names('asn.dns').help, 'GeoIP ASN string calculated from the IP from DNS result');
  });

  test('only an IP field has GEO fields', () => {
    assert.equal(names('smb.fn.country').friendlyName, 'Not GEO');
  });
});

describe('localizeField', () => {
  test('changes in place and goes back to the db names', () => {
    const fieldsMap = makeFields();
    const ctx = (locale, b = bundle) => ({ bundle: b, langs: fieldLanguages(locale), groups: groupNames(b, locale), fieldsMap, t });
    const f = fieldsMap['smb.fn'];
    localizeField(f, ctx('de'));
    assert.equal(f.friendlyName, 'SMB DE Dateiname');
    assert.equal(f.shortName, 'Dateiname');
    localizeField(f, ctx('en', {}));
    assert.equal(f.friendlyName, 'Filename');
    assert.equal(f.shortName, undefined);
    assert.equal(f.help, 'SMB files opened');
  });

  test('ignores junk', () => {
    localizeField(undefined, {});
    localizeField({ friendlyName: 'x' }, {});
  });
});

describe('groupNames', () => {
  test('groups and strings, first language wins', () => {
    const b = { en: { groups: { a: 'A', b: 'B' }, strings: { k: 'K' } }, de: { groups: { a: 'A DE' }, strings: { k: 'K DE' } } };
    assert.deepEqual(groupNames(b, 'de'), { a: 'A DE', b: 'B' });
    assert.deepEqual(groupNames(b, 'de', 'strings'), { k: 'K DE' });
  });
});

describe('FieldI18n.merge', () => {
  const merge = (...datas) => {
    const into = Object.create(null);
    for (const data of datas) { FieldI18n.merge(into, data, 'test'); }
    return JSON.parse(JSON.stringify(into));
  };

  test('the first file to give a string wins, a key at a time', () => {
    const out = merge(
      { en: { groups: { smb: 'Site SMB' }, fields: { 'smb.fn': { name: 'File' } } } },
      { en: { groups: { smb: 'SMB', dns: 'DNS' }, fields: { 'smb.fn': { name: 'Filename', help: 'SMB file names' } }, strings: { 'smb.title': 'SMB' } } }
    );
    assert.deepEqual(out.en.groups, { smb: 'Site SMB', dns: 'DNS' });
    assert.deepEqual(out.en.fields['smb.fn'], { name: 'File', help: 'SMB file names' });
    assert.deepEqual(out.en.strings, { 'smb.title': 'SMB' });
  });

  test('bad languages, keys and values are left out', () => {
    const out = merge({
      'en': {
        groups: { __proto__: 'x', ok: 1, long: 'x'.repeat(201) },
        fields: { 'constructor': { name: 'x' }, 'a': 'notobject', 'b': { name: 2, help: 'x'.repeat(2001), selector: '' }, 'c': { name: 'C' } },
        strings: { k: ['x'] }
      },
      'not a lang': { groups: { a: 'A' } },
      'x-pl': null
    });
    assert.deepEqual(Object.keys(out), ['en']);
    assert.deepEqual(out.en.groups, {});
    assert.deepEqual(out.en.fields.c, { name: 'C' });
    assert.ok(!Object.hasOwn(out.en.fields, 'constructor'));
    assert.deepEqual(out.en.strings, {});
  });

  test('not an object of languages', () => {
    assert.equal(FieldI18n.merge(Object.create(null), [], 'test'), 0);
    assert.equal(FieldI18n.merge(Object.create(null), 'x', 'test'), 0);
  });
});
