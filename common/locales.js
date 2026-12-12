/*
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
*/

const fs = require('fs');
const path = require('path');

let cachedLocales = null;

/**
 * Handler for loading and serving locale files
 * @param {Object} req - Express request object
 * @param {Object} res - Express response object
 * @ignore
 */
function getLocales(req, res) {
  if (cachedLocales !== null) {
    return res.json(cachedLocales);
  }

  const localesPath = path.join(__dirname, 'vueapp/locales');

  try {
    const files = fs.readdirSync(localesPath);
    const localeFiles = files.filter(file => file.endsWith('.json'));
    const locales = {};

    for (const file of localeFiles) {
      const localeCode = file.replace('.json', '');
      const localeFilePath = path.join(localesPath, file);

      try {
        const localeData = JSON.parse(fs.readFileSync(localeFilePath, 'utf8'));

        // Validate that the file has proper structure
        if (localeData.__meta && localeData.__meta.code && localeData.__meta.name) {
          locales[localeCode] = localeData;
        } else {
          console.warn(`Invalid locale file format: ${file}`);
        }
      } catch (error) {
        console.error(`Error parsing locale file ${file}:`, error);
      }
    }

    const result = { success: true, locales };
    if (process.env.NODE_ENV !== 'development') {
      cachedLocales = result;
    }
    res.json(result);
  } catch (error) {
    console.error('Error reading locales directory:', error);
    res.status(500).json({ success: false, error: 'Failed to read locales' });
  }
}

// The locale files, loaded once, for text the server writes itself
let serverLocales;
function loadServerLocales () {
  if (serverLocales) { return serverLocales; }
  serverLocales = {};
  const localesPath = path.join(__dirname, 'vueapp/locales');
  for (const file of fs.readdirSync(localesPath).filter(f => f.endsWith('.json'))) {
    try {
      serverLocales[file.replace('.json', '')] = JSON.parse(fs.readFileSync(path.join(localesPath, file), 'utf8'));
    } catch (error) {
      console.error(`Error parsing locale file ${file}:`, error);
    }
  }
  return serverLocales;
}

/**
 * The language the user picked: the language switcher keeps it in the
 * ARKIME-LANG cookie, a viewer passing a request on to another node sends
 * it as x-arkime-lang, otherwise the browser's own
 * @param {Object} req - Express request object
 * @returns {string} A locale code, en when there is no locale file for it
 * @ignore
 */
function requestLang (req) {
  const locales = loadServerLocales();
  // a locale code needs no decoding, and a bad %escape must not throw
  const cookie = req?.headers?.cookie?.match(/(?:^|;)\s*ARKIME-LANG=([\w-]+)/)?.[1];
  const candidates = [cookie, req?.headers?.['x-arkime-lang']];
  for (const accept of (req?.headers?.['accept-language'] ?? '').split(',')) {
    const code = accept.split(';')[0].trim();
    candidates.push(code, code.split('-')[0]);
  }
  return candidates.find(code => code && code !== '__meta' && Object.hasOwn(locales, code)) ?? 'en';
}

/**
 * Text the server writes itself, like a plain text error, in the user's
 * language. Falls back to English, then to the key.
 * @param {Object} req - Express request object, for its language
 * @param {string} key - The locale key, like api.sessions.packetsLoadFailed
 * @param {Object} [params] - The values for the message's {placeholders}
 * @returns {string} The message
 * @ignore
 */
function translate (req, key, params) {
  const locales = loadServerLocales();
  // only the locale's own keys, so a key like __proto__ finds nothing
  const lookup = (lang) => String(key).split('.').reduce((o, k) => (o && typeof o === 'object' && Object.hasOwn(o, k)) ? o[k] : undefined, locales[lang]);
  let msg = lookup(requestLang(req));
  if (typeof msg !== 'string') { msg = lookup('en'); }
  if (typeof msg !== 'string') { return String(key); }
  // a value is put in as it is, its own {name} is not looked up again
  const values = params ?? {};
  return msg.replace(/\{(\w+)\}/g, (m, param) => Object.hasOwn(values, param) ? String(values[param]) : m);
}

module.exports = {
  getLocales,
  requestLang,
  translate
};
