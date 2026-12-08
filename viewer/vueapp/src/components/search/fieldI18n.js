/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

The fields' names and help in the page's language. The strings come from the
parsers', plugins' and WISE's *.i18n.json files (viewer/fieldI18n.js), by
language: { lang: { groups: { group: name }, fields: { exp: { name, help, selector } },
strings: { key: text } } }, strings being the session detail views' other text.

A field with a name there gets two:
  - friendlyName, shown in pull-downs, columns and the Help page, is the
    selector override or the language's fields.selectorName pattern, {group} {name}
  - shortName, shown in the session detail, is the name alone
A field with none keeps the friendlyName and help from the fields db, which
is what v6 shows too. A .cnt, GEO, ASN or RIR field's are built from its
base field's.
Pure JS: no Vue.
*/

// each field's friendlyName and help from the fields db, so a language
// switch, or a string a file stops giving, can go back to them
const original = new WeakMap();

function originalOf (field) {
  let orig = original.get(field);
  if (!orig) {
    orig = { friendlyName: field.friendlyName, help: field.help };
    original.set(field, orig);
  }
  return orig;
}

/**
 * The languages to look in for a page's language: its own, its base (pt for
 * pt-BR), then English.
 * @param {string} locale - the page's language
 * @returns {string[]}
 */
export function fieldLanguages (locale) {
  const langs = [];
  for (const lang of [locale, locale?.split('-')[0], 'en']) {
    if (lang && !langs.includes(lang)) { langs.push(lang); }
  }
  return langs;
}

/**
 * The group display names, or the views' strings, for a page's language, the
 * first language that has one wins. general's group name is '', no prefix.
 * @param {object} bundle - the strings by language
 * @param {string} locale - the page's language
 * @param {string} kind - groups or strings
 * @returns {object} { group or key: text }
 */
export function groupNames (bundle, locale, kind = 'groups') {
  const names = {};
  for (const lang of fieldLanguages(locale).reverse()) {
    Object.assign(names, bundle?.[lang]?.[kind]);
  }
  return names;
}

// fields capture builds from another, by expression: an .cnt field, and the
// GEO, ASN and RIR fields of an IP field (capture/field.c), ip.X makes
// country.X, asn.X and rir.X, any other IP field <exp>.country, .asn and .rir
const DERIVED_SUFFIX = { '.cnt': 'count', '.country': 'geo', '.asn': 'asn', '.rir': 'rir' };
const DERIVED_PREFIX = { 'country.': 'geo', 'asn.': 'asn', 'rir.': 'rir' };

/**
 * The field a derived field is built from, and which kind it is.
 * @returns {object|undefined} { base, kind }
 */
function derivedFrom (exp, fieldsMap) {
  // only an IP field has GEO, ASN and RIR fields, eg cert.issuer.country isn't one
  const fits = (base, kind) => base && (kind === 'count' || base.type === 'ip');
  for (const [suffix, kind] of Object.entries(DERIVED_SUFFIX)) {
    const base = exp.endsWith(suffix) && fieldsMap?.[exp.slice(0, -suffix.length)];
    if (fits(base, kind)) { return { base, kind }; }
  }
  for (const [prefix, kind] of Object.entries(DERIVED_PREFIX)) {
    const base = exp.startsWith(prefix) && fieldsMap?.['ip.' + exp.slice(prefix.length)];
    if (fits(base, kind)) { return { base, kind }; }
  }
  return undefined;
}

/**
 * A field's names and help for a page's language.
 * @param {string} exp - the field's expression
 * @param {string} group - the field's group
 * @param {object} orig - { friendlyName, help } from the fields db
 * @param {object} ctx - { bundle, langs, groups, fieldsMap, t (key, params) }, t
 *                       formats the page's fields.<key> message
 * @returns {object} { friendlyName, shortName, help }, shortName is undefined when nothing names the field
 */
export function fieldNames (exp, group, orig, ctx) {
  let short, selector, help;
  for (const lang of ctx.langs) {
    const strs = ctx.bundle?.[lang]?.fields?.[exp];
    if (!strs) { continue; }
    // the override only from the language that gave the name, an English one
    // would otherwise beat a translated name
    if (!short && strs.name) { short = strs.name; selector = strs.selector; }
    help ??= strs.help;
  }

  // a field no file names but capture built from one, is named after it,
  // eg SMB Filename Cnt or DNS IP GEO
  const derived = !short && derivedFrom(exp, ctx.fieldsMap);
  if (derived) {
    const baseOrig = originalOf(derived.base);
    const names = fieldNames(derived.base.exp, derived.base.group, baseOrig, ctx);
    if (names.shortName) {
      return {
        friendlyName: ctx.t(`${derived.kind}Name`, { name: names.friendlyName }),
        shortName: ctx.t(`${derived.kind}Name`, { name: names.shortName }),
        // the db's help says the same in English unless the base's changed
        help: help ?? (names.help !== baseOrig.help ? ctx.t(`${derived.kind}Help`, { help: names.help }) : orig.help)
      };
    }
  }

  help ??= orig.help;
  if (!short) { return { friendlyName: orig.friendlyName, help }; }

  const groupName = ctx.groups[group];
  return {
    friendlyName: selector || (groupName ? ctx.t('selectorName', { group: groupName, name: short }) : short),
    shortName: short,
    help
  };
}

/**
 * Show a field in the page's language, changed in place so every list,
 * column and tooltip that shows it follows.
 * @param {object} field - a field from the fields list or map
 * @param {object} ctx - see fieldNames
 */
export function localizeField (field, ctx) {
  if (!field || typeof field !== 'object' || typeof field.exp !== 'string') { return; }
  const names = fieldNames(field.exp, field.group, originalOf(field), ctx);
  for (const prop of ['friendlyName', 'shortName', 'help']) {
    if (field[prop] !== names[prop]) { field[prop] = names[prop]; }
  }
}
