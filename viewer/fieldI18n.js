/* fieldI18n.js -- the names and help of fields in each language
 *
 * Copyright Andy Wick
 * SPDX-License-Identifier: Apache-2.0
 *
 * A parser or plugin ships a <name>.i18n.json next to its <name>.detail.jade,
 * in parsersDir or pluginsDir, and db/fields.i18n.json covers the base fields.
 * A viewer plugin, like the WISE one, can hand over the same shape from its
 * makeFieldI18n event. The shape, by language (en, de, pt-BR, ...):
 *
 *   { "en": {
 *       "groups": { "smb": "SMB" },
 *       "fields": { "smb.fn": { "name": "Filename", "help": "...", "selector": "..." } },
 *       "strings": { "smb.title": "SMB" }
 *   } }
 *
 * name is the field's short name, shown in the session detail; the page
 * builds the name shown in pull-downs and columns as {group} {name} unless a
 * selector is given. Anything a file doesn't give falls back to the field's
 * friendlyName and help in the fields db, which v6 keeps using.
 * strings is the text a session detail view shows that isn't a field's name,
 * by the key the view gives +viewText or +sectionTitle (views/mixins.pug), the
 * English is the view's own.
 *
 * Merged a key at a time, the first one found wins: pluginsDir, then
 * parsersDir, then the base file, then viewer plugins. So a site can drop a
 * file in pluginsDir that renames only the fields it lists.
 */
'use strict';

const fs = require('fs');
const path = require('path');
const async = require('async');
const Config = require('./config.js');
const ArkimeUtil = require('../common/arkimeUtil');
const version = require('../common/version');

const SUFFIX = '.i18n.json';
const LANGUAGE_RE = /^[a-z]{1,8}(-[a-z0-9]{1,8}){0,3}$/i;
const MAX_FILE_BYTES = 1024 * 1024;
const MAX_LANGUAGES = 50;
const MAX_NAME = 200;
const MAX_HELP = 2000;

class FieldI18n {
  // language -> { groups: { group: name }, fields: { exp: { name, help, selector } }, strings: { key: text } }
  static #files = Object.create(null);
  static #plugins = Object.create(null);

  // --------------------------------------------------------------------------
  /** The directories to scan, the same ones the parser and plugin views come from. */
  static dirs () {
    return [
      ...Config.getArray('pluginsDir', `${version.config_prefix}/plugins`),
      ...Config.getArray('parsersDir', `${version.config_prefix}/parsers`)
    ];
  }

  // --------------------------------------------------------------------------
  /**
   * Copy what is usable from one file's object into the merged one, leaving
   * any key an earlier file gave. Files come from the viewer host and plugins
   * from another server, so everything is checked and capped the same way.
   * @returns {number} how many strings were taken
   */
  static merge (into, data, where) {
    if (typeof data !== 'object' || data === null || Array.isArray(data)) {
      console.log(`WARNING - ${where} isn't an object of languages, ignoring`);
      return 0;
    }
    let count = 0;
    const langs = Object.keys(data);
    if (langs.length > MAX_LANGUAGES) {
      console.log(`WARNING - ${where} has more than ${MAX_LANGUAGES} languages, ignoring the rest`);
    }
    for (const lang of langs.slice(0, MAX_LANGUAGES)) {
      const src = data[lang];
      if (!LANGUAGE_RE.test(lang) || typeof src !== 'object' || src === null) {
        console.log(`WARNING - ${where} language '${ArkimeUtil.sanitizeStr(lang)}' isn't usable, ignoring`);
        continue;
      }
      const dst = into[lang] ??= { groups: Object.create(null), fields: Object.create(null), strings: Object.create(null) };
      for (const [kind, max] of [['groups', MAX_NAME], ['strings', MAX_HELP]]) {
        for (const [key, text] of Object.entries(src[kind] ?? {})) {
          if (ArkimeUtil.isProtoKey(key) || key.length > 256 || typeof text !== 'string' || text.length > max) { continue; }
          if (dst[kind][key] === undefined) { dst[kind][key] = text; count++; }
        }
      }
      for (const [exp, strs] of Object.entries(src.fields ?? {})) {
        if (ArkimeUtil.isProtoKey(exp) || exp.length > 256 || typeof strs !== 'object' || strs === null) { continue; }
        const field = dst.fields[exp] ??= {};
        for (const [prop, max] of [['name', MAX_NAME], ['selector', MAX_NAME], ['help', MAX_HELP]]) {
          const value = strs[prop];
          if (typeof value === 'string' && value && value.length <= max && field[prop] === undefined) {
            field[prop] = value;
            count++;
          }
        }
      }
    }
    return count;
  }

  // --------------------------------------------------------------------------
  /** Read the *.i18n.json files, then the base file next to db/fields.json. */
  static loadFiles () {
    const files = Object.create(null);
    const seen = new Set();
    const paths = [];
    for (const dir of FieldI18n.dirs()) {
      let names;
      try {
        names = fs.readdirSync(dir);
      } catch (e) {
        if (e.code !== 'ENOENT') { console.log('ERROR - reading %s for field i18n', dir, e); }
        continue;
      }
      for (const file of names.sort()) {
        if (file.endsWith(SUFFIX)) { paths.push(path.join(dir, file)); }
      }
    }
    paths.push(path.join(__dirname, '../db/fields.i18n.json'));

    for (const file of paths) {
      try {
        // the same dir listed twice, or a file linked into both
        const real = fs.realpathSync(file);
        if (seen.has(real)) { continue; }
        seen.add(real);
        const stat = fs.statSync(file);
        if (stat.size > MAX_FILE_BYTES) {
          console.log(`WARNING - ${file} is bigger than ${MAX_FILE_BYTES} bytes, ignoring`);
          continue;
        }
        const count = FieldI18n.merge(files, JSON.parse(fs.readFileSync(file, 'utf8')), file);
        if (Config.debug > 0) { console.log(`FIELD I18N - ${count} strings from ${file}`); }
      } catch (e) {
        if (e.code !== 'ENOENT') { console.log('WARNING - %s isn\'t usable field i18n, ignoring', file, e.message); }
      }
    }
    FieldI18n.#files = files;
  }

  // --------------------------------------------------------------------------
  /** Ask the viewer plugins (WISE) for theirs, swapping them in when all have answered. */
  static loadPlugins (emitter) {
    const plugins = Object.create(null);
    async.each(emitter.listeners('makeFieldI18n'), (cb, nextCb) => {
      cb((err, data) => {
        if (!err && data && Object.keys(data).length) { FieldI18n.merge(plugins, data, 'makeFieldI18n'); }
        return nextCb();
      });
    }, () => {
      FieldI18n.#plugins = plugins;
    });
  }

  // --------------------------------------------------------------------------
  /**
   * Load the files now and the plugins' every 2.5 minutes, like field actions.
   * @param {EventEmitter} emitter - the viewer plugin emitter
   */
  static initialize (emitter) {
    FieldI18n.loadFiles();
    FieldI18n.loadPlugins(emitter);
    setInterval(() => FieldI18n.loadPlugins(emitter), 150 * 1000);
  }

  // --------------------------------------------------------------------------
  /**
   * The strings a page in one language needs: its own, its base language's
   * (pt for pt-BR) and English, each with the files ahead of the plugins.
   * @param {string} lang - the page's language
   * @returns {object} { language: { groups, fields, strings } }
   */
  static forLanguage (lang) {
    const langs = new Set(['en']);
    if (ArkimeUtil.isString(lang) && LANGUAGE_RE.test(lang)) {
      langs.add(lang);
      langs.add(lang.split('-')[0]);
    }
    const result = {};
    for (const l of langs) {
      const merged = Object.create(null);
      for (const src of [FieldI18n.#files, FieldI18n.#plugins]) {
        if (src[l]) { FieldI18n.merge(merged, { [l]: src[l] }, 'merge'); }
      }
      if (merged[l]) { result[l] = merged[l]; }
    }
    return result;
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/fields/i18n
   *
   * The names and help of fields in a language, from the parsers', plugins'
   * and WISE's *.i18n.json files.
   * @name /fields/i18n
   * @param {string} lang - the page's language, eg de or pt-BR
   * @returns {object} { language: { groups: { group: name }, fields: { exp: { name, help, selector } }, strings: { key: text } } }
   */
  static apiGetFieldI18n (req, res) {
    res.send(FieldI18n.forLanguage(req.query.lang));
  }
}

module.exports = FieldI18n;
