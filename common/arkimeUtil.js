/* arkimeUtil.js  -- Shared util functions
 *
 * Copyright Yahoo Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const util = require('util');
const fs = require('fs');
const bodyParser = require('body-parser');
const sjson = require('secure-json-parse');
const http = require('http');
const https = require('https');
const path = require('path');
const ipaddr = require('ipaddr.js');
// eslint-disable-next-line no-shadow
const crypto = require('crypto');
const logger = require('morgan');
const express = require('express');
const ini = require('js-ini');
const acorn = require('acorn');
const RE2 = require('re2');

class ArkimeUtil {
  static adminRole;

  // ----------------------------------------------------------------------------
  // Far deeper than anything Arkime stores, a stored doc past 1000 fails every SQLite json query on its table
  static #MAX_JSON_DEPTH = 32;

  /**
   * A json body parser that doesn't allow anything that looks like "__proto__": or "constructor":,
   * or nesting deeper than maxDepth
   */
  static makeJsonParser (limit, maxDepth = ArkimeUtil.#MAX_JSON_DEPTH, check = undefined) {
    return bodyParser.json({
      limit,
      verify: function (req, res, buf, encoding) {
        check?.(req, buf);
        // The checks below read the raw bytes, which only match what JSON.parse sees for utf-8
        if (encoding !== 'utf-8') {
          throw Object.assign(new Error(`unsupported charset "${encoding}"`), { status: 415, type: 'charset.unsupported' });
        }
        if (buf !== undefined && buf.length) {
          ArkimeUtil.#checkJsonDepth(buf, maxDepth);
          sjson.parse(buf);
        }
      }
    });
  }

  static jsonParser = ArkimeUtil.makeJsonParser('1mb');

  static #checkJsonDepth (buf, maxDepth) {
    let depth = 0;
    let inString = false;
    for (let i = 0; i < buf.length; i++) {
      const c = buf[i];
      if (inString) {
        if (c === 0x5c) { // backslash, skip what it escapes
          i++;
        } else if (c === 0x22) {
          inString = false;
        }
      } else if (c === 0x22) {
        inString = true;
      } else if (c === 0x7b || c === 0x5b) {
        if (++depth > maxDepth) {
          const err = new Error(`JSON body nested deeper than ${maxDepth}`);
          err.status = 400;
          throw err;
        }
      } else if (c === 0x7d || c === 0x5d) {
        depth--;
      }
    }
  }

  // ---------------------------------------------------------------------------
  /**
   * Neutralize CSV/spreadsheet formula injection. A cell that begins with one
   * of = + - @ TAB CR can execute as a formula when the export is opened in
   * Excel/Google Sheets. Since values can come from captured traffic or other
   * untrusted input, prefix risky cells with a single quote.
   */
  static csvSafeStr (str) {
    if (typeof str !== 'string') { str = String(str); }
    if (str.length > 0 && '=+-@\t\r'.includes(str[0])) {
      return "'" + str;
    }
    return str;
  }

  // ---------------------------------------------------------------------------
  /**
   * For both arrays and single values escape entities
   */
  static safeStr (str) {
    if (Array.isArray(str)) { return str.map(x => ArkimeUtil.safeStr(x)); }
    if (typeof str !== 'string') { str = String(str); }

    return str.replace(/&/g, '&amp;')
      .replace(/</g, '&lt;')
      .replace(/>/g, '&gt;')
      .replace(/"/g, '&quot;')
      .replace(/'/g, '&#39;')
      .replace(/\//g, '&#47;');
  }

  // ----------------------------------------------------------------------------
  /**
   * Add thousands separators to a number, linear time even for huge digit
   * strings. Keep in sync with commaString in common/vueapp/vueFilters.js.
   */
  static commaString (input) {
    if (input === null || isNaN(input)) { return 0; }

    const parts = input.toString().split('.');
    const m = /^(-?)(\d+)$/.exec(parts[0]);
    if (m) {
      const digits = m[2];
      const head = digits.length % 3 || 3;
      let out = digits.slice(0, head);
      for (let i = head; i < digits.length; i += 3) {
        out += ',' + digits.slice(i, i + 3);
      }
      parts[0] = m[1] + out;
    }
    return parts.join('.');
  }

  // ----------------------------------------------------------------------------
  /**
   * Replace ESC character with *ESC*. This should be used when console.log of
   * any user input to stop ESC 52 issues
   */
  static sanitizeStr (str) {
    if (!str) { return str; }
    if (typeof str === 'object') { str = util.inspect(str); }
    // A truthy non string, eg a config value the ini parser turned into a
    // boolean, used to throw - out of the helper whose whole job is making
    // untrusted values safe to log
    if (typeof str !== 'string') { str = String(str); }

    return str.replace(/\u001b/g, '*ESC*');
  }

  // sanitizeStr kept to one log line, for text an attacker may have shaped
  static sanitizeLine (str) {
    str = ArkimeUtil.sanitizeStr(str);
    return typeof str === 'string' ? str.replace(/\r/g, '\\r').replace(/\n/g, '\\n') : str;
  }

  // ----------------------------------------------------------------------------
  /**
   * Async yield helper
   */
  static async yield (ms = 0) {
    await new Promise(resolve => setTimeout(resolve, ms));
  }

  // ----------------------------------------------------------------------------
  /**
   * Remove any special characters except ('-', '_', ':', and ' ')
   */
  static removeSpecialChars (str) {
    if (!str) { return str; }
    return str.replace(/[^-a-zA-Z0-9_: ]/g, '');
  }

  // ----------------------------------------------------------------------------
  /**
   * Express middleware to set some common headers for json responses
   */
  static noCacheJson (req, res, next) {
    res.header('Cache-Control', 'no-cache, private, no-store, must-revalidate, max-stale=0, post-check=0, pre-check=0');
    res.header('Content-Type', 'application/json');
    res.header('X-Content-Type-Options', 'nosniff');
    return next();
  }

  // ----------------------------------------------------------------------------
  static noCache (req, res, ct) {
    res.header('Cache-Control', 'no-cache, private, no-store, must-revalidate, max-stale=0, post-check=0, pre-check=0');
    if (ct) {
      res.setHeader('Content-Type', ct);
      res.header('X-Content-Type-Options', 'nosniff');
    }
  }

  // ----------------------------------------------------------------------------
  /**
   * Is there any intersection between the two arrays
   */
  static arrayIncludes (arr1, arr2) {
    return arr2.some(v => arr1.includes(v));
  }

  /**
   * Only split up to limit items and add the remaining as one element at the end of array
   */
  // https://coderwall.com/p/pq0usg/javascript-string-split-that-ll-return-the-remainder
  static splitRemain (str, separator, limit) {
    str = str.split(separator);
    if (str.length <= limit) { return str; }

    const ret = str.splice(0, limit);
    ret.push(str.join(separator));

    return ret;
  }

  // ----------------------------------------------------------------------------
  // Everything on Object.prototype that starts with __
  static #PP_RE = /^__(?:proto|(?:define|lookup)[GS]etter)__/;

  /**
   * Does this string try and do some prototype pollution. Only the names that can, an id the database
   * made can start with __ too.
   */
  static isPP (str) {
    if (Array.isArray(str)) {
      return str.some(s => typeof s === 'string' && ArkimeUtil.isPP(s));
    }
    return typeof str === 'string' && (ArkimeUtil.#PP_RE.test(str) || ArkimeUtil.#DANGEROUS_PROPS.has(str));
  }

  // ----------------------------------------------------------------------------
  /**
   * Would str, used as a key on a plain object, hit something inherited from
   * Object.prototype (toString, valueOf, hasOwnProperty, __proto__, ...)
   * Only for keys, isPP is also used on values so it stays narrower.
   */
  static isProtoKey (str) {
    return typeof str === 'string' && (str.startsWith('__') || str in Object.prototype || ArkimeUtil.#DANGEROUS_PROPS.has(str));
  }

  // ----------------------------------------------------------------------------
  /**
   * Is str a string and a length of at least len
   */
  static isString (str, minLen = 1) {
    return typeof str === 'string' && str.length >= minLen;
  }

  // ----------------------------------------------------------------------------
  /**
   * Parse a number or numeric string, undefined if it isn't one or is outside
   * min/max. Other types aren't converted, an object's own toString or valueOf
   * can throw.
   * @returns {number|undefined}
   */
  static parseNumber (value, min = -Infinity, max = Infinity) {
    if (typeof value === 'string' && value.trim() !== '') { value = Number(value); }
    if (typeof value !== 'number' || !Number.isFinite(value) || value < min || value > max) { return undefined; }
    return value;
  }

  // ----------------------------------------------------------------------------
  /**
   * Like parseNumber, but truncated to an integer before the min/max check, as parseInt would
   * @returns {number|undefined}
   */
  static parseInteger (value, min = -Infinity, max = Infinity) {
    const num = ArkimeUtil.parseNumber(value);
    return num === undefined ? undefined : ArkimeUtil.parseNumber(Math.trunc(num), min, max);
  }

  // ----------------------------------------------------------------------------
  /**
   * Parse a url, undefined if it isn't one. An elasticsearch entry may leave
   * off the scheme, eg localhost:9200, which the callers prepend http:// to.
   * @ignore
   * @param {string} str - the url
   * @returns {URL|undefined}
   */
  static parseUrl (str) {
    if (!ArkimeUtil.isString(str)) { return undefined; }
    try {
      return new URL(/^https?:\/\//.test(str) ? str : `http://${str}`);
    } catch (e) {
      return undefined;
    }
  }

  // ----------------------------------------------------------------------------
  /**
   * Split a CIDR into the address and prefix length arkime-iptrie wants, or
   * undefined if malformed. iptrie asserts and aborts on an out of range
   * prefix, and treats an empty or NaN one as match everything.
   */
  static parseCidr (cidr, { mapV4 = true } = {}) {
    if (!ArkimeUtil.isString(cidr)) { return undefined; }

    const parts = cidr.split('/');
    if (parts.length > 2) { return undefined; }

    let addr = parts[0];
    let ipv6 = addr.includes(':');
    let prefix = parts[1] ?? (ipv6 ? '128' : '32');
    if (!/^[0-9]+$/.test(prefix)) { return undefined; }
    prefix = +prefix;

    // Fast path for the plain v4 rows wise loads by the million, ipaddr.js is
    // 50x slower. The octet ranges are checked here so anything reaching the
    // slow path is genuinely unusual: it validates v6, rejects 010.0.0.1 and
    // 999.1.1.1, and folds ::ffff:10.0.0.0/8 to 10.0.0.0/8 rather than
    // storing it as a v6 /8 that would match every peer.
    if (ipv6 || !/^(25[0-5]|2[0-4][0-9]|1[0-9][0-9]|[1-9]?[0-9])(\.(25[0-5]|2[0-4][0-9]|1[0-9][0-9]|[1-9]?[0-9])){3}$/.test(addr)) {
      let parsed;
      try {
        parsed = ipaddr.parse(addr);
      } catch (e) {
        return undefined;
      }
      // A v4 that failed the strict test above is malformed: ipaddr.js reads
      // 10/8 as 0.0.0.10 and 010.0.0.1 as octal, neither is ever meant
      if (parsed.kind() === 'ipv4') { return undefined; }
      if (parsed.kind() === 'ipv6' && parsed.isIPv4MappedAddress()) {
        parsed = parsed.toIPv4Address();
        if (prefix > 32) { prefix -= 96; }
      }
      ipv6 = parsed.kind() === 'ipv6';
      addr = parsed.toString();
    }

    if (prefix < 0 || prefix > (ipv6 ? 128 : 32)) { return undefined; }

    // A trie must be queried the way it was filled: the allow lists see
    // ::ffff: form, the wise/cont3xt caches are queried with the raw value
    return (ipv6 || !mapV4)
      ? { addr, prefix }
      : { addr: `::ffff:${addr}`, prefix: 96 + prefix };
  }

  // ----------------------------------------------------------------------------
  /**
   * Add one CIDR to an arkime-iptrie, false if the entry is malformed.
   */
  static addCidrToTrie (trie, cidr, value = 1, opts) {
    const parsed = ArkimeUtil.parseCidr(cidr, opts);
    if (parsed === undefined) { return false; }

    try {
      trie.add(parsed.addr, parsed.prefix, value);
    } catch (err) { // iptrie is the only thing that can tell us the address parses
      return false;
    }
    return true;
  }

  // ----------------------------------------------------------------------------
  /**
   * Build an arkime-iptrie from a list of CIDRs. Treat a non empty `bad` as a
   * hard failure, a partial allow list is worse than none.
   * @returns {object} { trie, bad }
   */
  static buildIpTrie (list, opts) {
    const iptrie = require('arkime-iptrie');
    const trie = new iptrie.IPTrie();
    const bad = [];

    for (const cidr of Array.isArray(list) ? list : []) { // a bare string would iterate by character
      if (!ArkimeUtil.addCidrToTrie(trie, cidr, 1, opts)) { bad.push(cidr); }
    }

    return { trie, bad };
  }

  // ----------------------------------------------------------------------------
  /**
   * Is obj a plain object - typeof says 'object' for both null and arrays,
   * which is almost never what a request body validator wants
   */
  static isPlainObject (obj) {
    return typeof obj === 'object' && obj !== null && !Array.isArray(obj);
  }

  // ----------------------------------------------------------------------------
  /**
   * Is arr an array of strings, with each string being at least minLen
   */
  static isStringArray (arr, minLen = 1) {
    if (!Array.isArray(arr)) {
      return false;
    }

    for (const str of arr) {
      if (typeof str !== 'string' || str.length < minLen) {
        return false;
      }
    }
    return true;
  }

  // ----------------------------------------------------------------------------
  /**
   * Is obj an object
   */
  static isObject (obj) {
    return typeof obj === 'object' && obj !== null;
  }

  // ----------------------------------------------------------------------------
  static wildcardToRegexp (wildcard) {
    // https://stackoverflow.com/revisions/57527468/5
    wildcard = wildcard.replace(/[.+^${}()|[\]\\]/g, '\\$&');
    return new RE2(`^${wildcard.replace(/\*/g, '.*').replace(/\?/g, '.')}$`, 'i');
  }

  // ----------------------------------------------------------------------------
  // RE2 since /\/+$/ is quadratic on a long run of slashes that doesn't end the string
  static #trailingSlashes = new RE2('/+$');

  /**
   * str without its trailing slashes, safe on user supplied urls
   */
  static removeTrailingSlashes (str) {
    return str.replace(ArkimeUtil.#trailingSlashes, '');
  }

  // ----------------------------------------------------------------------------
  static parseTimeStr (time) {
    if (typeof time !== 'string') {
      return time;
    }

    switch (time[time.length - 1]) {
    case 'w':
      return parseInt(time.slice(0, -1)) * 60 * 60 * 24 * 7;
    case 'd':
      return parseInt(time.slice(0, -1)) * 60 * 60 * 24;
    case 'h':
      return parseInt(time.slice(0, -1)) * 60 * 60;
    case 'm':
      return parseInt(time.slice(0, -1)) * 60;
    case 's':
      return parseInt(time.slice(0, -1));
    default:
      return parseInt(time);
    }
  }

  // ----------------------------------------------------------------------------
  /**
   * Sends an error from the server by:
   * 1. setting the http content-type header to json
   * 2. setting the response status code (403 default)
   * 3. sending a false success with message text (default "Server Error!")
   * @param {Number} [resStatus=403] - The response status code (optional)
   * @param {String} [text="Server Error!"] - The response text (optional)
   * @param {String} [i18n] - The i18n translation key (optional)
   * @param {Object} [i18nParams] - The i18n translation parameters (optional)
   * @returns {Object} res - The Express.js response object
   */
  static serverError (resStatus, text, i18n, i18nParams) {
    this.status(resStatus || 403);
    this.setHeader('Content-Type', 'application/json');
    const body = { success: false, text: text || 'Server Error!' };
    if (i18n) { body.i18n = i18n; }
    if (i18nParams) { body.i18nParams = i18nParams; }
    return this.send(body);
  }

  // ----------------------------------------------------------------------------
  /**
   * Missing resource error handler for static file endpoints.
   * Sends a missing resource message to the client by:
   * 1. setting the response status code to 404 (not found)
   * 2. sending a message that the resource cannot be found
   * This is so the client receives an understandable message instead of the client index.html
   * @returns {Object} res - The Express.js response object
   */
  static missingResource (err, req, res, next) {
    res.status(404);
    console.log('Cannot locate requested resource', ArkimeUtil.sanitizeStr(req.path));
    return res.send('Cannot locate resource');
  }

  // ----------------------------------------------------------------------------
  /**
   * express error handler
   */
  static expressErrorHandler (err, req, res, next) {
    console.error('Error', ArkimeUtil.sanitizeStr(err.stack));
    if (res.headersSent) {
      return next(err);
    }
    res.status(500).type('text/plain').send(err.toString());
  }

  // ----------------------------------------------------------------------------
  /**
   * Breaks a comma or newline separated string of values into an array of values
   * @param {string} string - The comma or newline separated string of values
   * @returns {Array} The array of values parsed from the string
   */
  static commaOrNewlineStringToArray (string) {
    // split string on commas and newlines
    let values = string.split(/[,\n]+/g);

    // remove any empty values
    values = values.filter(val => val !== '');

    return values;
  }

  // ----------------------------------------------------------------------------
  /**
   * Breaks file of certificates into an array of separate certificates
   * @param {string} certificateFile - Path to the file containing certificates
   * @returns {Array|undefined} The array of certificates read from the file, or undefined if none found
   */
  static certificateFileToArray (certificateFile) {
    if (certificateFile && certificateFile.length > 0) {
      const certs = [];
      const certificateFileLines = fs.readFileSync(certificateFile, 'utf8').split('\n');

      let foundCert = [];

      for (let i = 0, ilen = certificateFileLines.length; i < ilen; i++) {
        const line = certificateFileLines[i];
        if (line.length === 0) {
          continue;
        }
        foundCert.push(line);
        if (line.match(/-END CERTIFICATE-/)) {
          certs.push(foundCert.join('\n'));
          foundCert = [];
        }
      }

      if (certs.length > 0) {
        return certs;
      }
    }

    return undefined;
  }

  // ----------------------------------------------------------------------------
  /**
   * Build the TLS options shared by the OpenSearch/Elasticsearch client ssl
   * setting and https.Agent from config values. The ca/key/cert files are read
   * once, here, so a bad path fails at startup instead of on the first request.
   * @param {object} options
   * @param {boolean} [options.insecure] - skip server certificate verification
   * @param {string} [options.caTrustFile] - PEM file with the CA certificates to trust, replaces the system ones
   * @param {string} [options.clientKey] - PEM private key file presented to the server (mTLS), requires clientCert
   * @param {string} [options.clientCert] - PEM certificate file presented to the server (mTLS), requires clientKey
   * @param {string} [options.clientKeyPass] - passphrase for clientKey
   * @returns {object} options for tls.connect, https.Agent or the ES client ssl setting
   * @throws {Error} when caTrustFile has no certificates, only one of clientKey/clientCert is set or a file can't be read
   */
  static tlsOptions (options = {}) {
    const tls = { rejectUnauthorized: !options.insecure };
    if (options.caTrustFile) {
      tls.ca = ArkimeUtil.certificateFileToArray(options.caTrustFile);
      if (tls.ca === undefined) {
        throw new Error(`caTrustFile ${options.caTrustFile} has no PEM certificates in it`);
      }
    }
    if (options.clientKey || options.clientCert) {
      if (!options.clientKey || !options.clientCert) {
        throw new Error('clientKey and clientCert must both be set to use a client certificate');
      }
      tls.key = fs.readFileSync(options.clientKey);
      tls.cert = fs.readFileSync(options.clientCert);
      if (options.clientKeyPass) { tls.passphrase = options.clientKeyPass; }
    }
    return tls;
  }

  // ----------------------------------------------------------------------------
  /**
   * tlsOptions for a connection the app can't run without, so a bad setting
   * is a one line startup error instead of an unhandled exception.
   * @param {object} options - see tlsOptions
   * @param {string} what - names the connection in the error, eg OpenSearch/Elasticsearch
   * @returns {object} see tlsOptions
   */
  static tlsOptionsOrExit (options, what) {
    try {
      return ArkimeUtil.tlsOptions(options);
    } catch (err) {
      console.log(`ERROR - ${what} TLS settings: ${err.message}`);
      process.exit(1);
    }
  }

  // ----------------------------------------------------------------------------
  /**
   * The TLS options for a config section's outbound https calls, from its
   * insecure, caTrustFile, clientKey, clientCert and clientKeyPass settings.
   * --insecure applies to every section; without it the section's own insecure
   * setting decides, and when that isn't set urls that are all loopback hosts
   * skip verification like the OpenSearch/Elasticsearch connections do (see
   * ArkimeConfig.isInsecure). caTrustFile does not fall back to the default
   * section's, since it replaces the system CAs.
   * @param {string} section - the config section name
   * @param {string|string[]} [urls] - the url(s) the section calls, for the localhost rule
   * @returns {object} see tlsOptions
   * @throws {Error} see tlsOptions
   */
  static sectionTlsOptions (section, urls) {
    if (!Array.isArray(urls)) { urls = [urls]; }
    return ArkimeUtil.tlsOptions({
      insecure: ArkimeConfig.insecure || (ArkimeConfig.getFullBool(section, 'insecure', undefined) ?? ArkimeConfig.isInsecure(urls)),
      caTrustFile: ArkimeConfig.getFull(section, 'caTrustFile'),
      clientKey: ArkimeConfig.getFull(section, 'clientKey'),
      clientCert: ArkimeConfig.getFull(section, 'clientCert'),
      clientKeyPass: ArkimeConfig.getFull(section, 'clientKeyPass')
    });
  }

  // ----------------------------------------------------------------------------
  /**
   * An https.Agent for the tls options, with keepAlive like the global agent,
   * or undefined when they are all the defaults so axios keeps using its global
   * agent.
   * @param {object} tls - from tlsOptions or sectionTlsOptions
   * @returns {https.Agent|undefined}
   */
  static httpsAgent (tls) {
    if (tls.rejectUnauthorized && !tls.ca && !tls.key) { return undefined; }
    return new https.Agent({ keepAlive: true, ...tls });
  }

  // ----------------------------------------------------------------------------
  /**
   * The axios options that use httpsAgent only for url's origin. The agent has
   * the section's client certificate, caTrustFile and insecure settings, so a
   * redirect to another origin gets the default agent and system CAs instead,
   * the same way follow-redirects drops the Authorization header, and a later
   * hop back to url's origin gets the agent again.
   * @param {string} url - the url being requested
   * @param {https.Agent} [httpsAgent] - from httpsAgent()
   * @returns {object} httpsAgent and beforeRedirect to spread into the axios options
   */
  static axiosAgentOptions (url, httpsAgent) {
    if (!httpsAgent) { return {}; }
    const agentOrigin = ArkimeUtil.parseUrl(url)?.origin;
    return {
      httpsAgent,
      beforeRedirect: (options) => {
        if (agentOrigin && ArkimeUtil.parseUrl(options.href)?.origin === agentOrigin) {
          // back on the configured origin, maybe after a hop elsewhere dropped the agent
          if (options.agents && !options.agents.https) { options.agents.https = httpsAgent; }
          return;
        }
        // Behind a proxy axios tunnels with an agent built from httpsAgent's
        // options, which can't be swapped for the default one, so don't follow
        if (options.protocol === 'https:' && options.agents?.https && options.agents.https !== httpsAgent) {
          throw new Error(`Not following redirect to ${ArkimeUtil.parseUrl(options.href)?.origin} through a proxy with the TLS settings for ${agentOrigin}`);
        }
        options.agents = {};
      }
    };
  }

  // ----------------------------------------------------------------------------
  /**
   * Check the Arkime Schema Version and return it. With minVersion it is a
   * fatal startup check; without, failures just return undefined.
   */
  static async checkArkimeSchemaVersion (esClient, prefix, minVersion) {
    prefix = ArkimeUtil.formatPrefix(prefix);

    try {
      const { body: doc } = await esClient.indices.getTemplate({
        name: `${prefix}sessions3_template`,
        filter_path: '**._meta'
      });

      try {
        const molochDbVersion = doc[`${prefix}sessions3_template`].mappings._meta.molochDbVersion;

        if (minVersion !== undefined && molochDbVersion < minVersion) {
          console.log(`ERROR - Current database version (${molochDbVersion}) is less than required version (${minVersion}) use 'db/db.pl <eshost:esport> upgrade' to upgrade`);
          if (doc._node) {
            console.log(`On node ${doc._node}`);
          }
          process.exit(1);
        }
        return molochDbVersion;
      } catch (e) {
        if (minVersion === undefined) { return undefined; }
        console.log("ERROR - Couldn't find database version.  Have you run ./db.pl host:port upgrade?", e);
        process.exit(1);
      }
    } catch (err) {
      if (minVersion === undefined) { return undefined; }
      console.log("ERROR - Couldn't retrieve database version, is OpenSearch/Elasticsearch running?  Have you run ./db.pl host:port init?", err);
      process.exit(1);
    }
  }

  // ----------------------------------------------------------------------------
  static #httpsServer;

  /**
   * Watch a https server's key/cert files and setSecureContext when either
   * changes, so a rotated cert is picked up without a restart. Per server and
   * per file pair, so a service with more than one listener (see the viewer's
   * packet portal port) can watch its own files.
   *
   * @param {object} server The https server to update
   * @param {string} keyFile Path to the key file to watch
   * @param {string} certFile Path to the cert file to watch
   */
  static watchCertFiles (server, keyFile, certFile) {
    let fsWait;

    const changed = () => {
      if (fsWait) { clearTimeout(fsWait); }

      // We wait 10s from last event in case there are more events
      fsWait = setTimeout(() => {
        fsWait = null;
        let keyFileData, certFileData;
        try { // try to get the new cert files
          keyFileData = fs.readFileSync(keyFile);
          certFileData = fs.readFileSync(certFile);
        } catch (err) { // don't continue if we can't read them
          console.log('Missing cert or key files. Cannot reload cert.');
          return;
        }

        console.log('Reloading cert...');

        try {
          server.setSecureContext({
            key: keyFileData,
            cert: certFileData,
            secureOptions: crypto.constants.SSL_OP_NO_TLSv1
          });
        } catch (err) {
          console.log('ERROR cert not reloaded: ', err.toString());
        }
      }, 10000);
    };

    fs.watch(keyFile, { persistent: false }, changed);
    fs.watch(certFile, { persistent: false }, changed);

    if (ArkimeConfig.debug > 1) {
      console.log(`Watching ${keyFile} and ${certFile}. If either is changed, the server will be updated with the new files.`);
    }
  }

  // ----------------------------------------------------------------------------
  /**
   * Create HTTP/HTTPS Server, load cert if HTTPS, listen, drop priv
   */
  static createHttpServer (app, host, port, listenCb) {
    let server;

    if (ArkimeConfig.get('keyFile') && ArkimeConfig.get('certFile')) {
      const keyFileData = fs.readFileSync(ArkimeConfig.get('keyFile'));
      const certFileData = fs.readFileSync(ArkimeConfig.get('certFile'));

      server = ArkimeUtil.#httpsServer = https.createServer({
        key: keyFileData,
        cert: certFileData,
        secureOptions: crypto.constants.SSL_OP_NO_TLSv1
      }, app);

      ArkimeUtil.watchCertFiles(server, ArkimeConfig.get('keyFile'), ArkimeConfig.get('certFile'));
    } else {
      server = http.createServer(app);
    }

    server
      .on('error', (e) => {
        console.log("ERROR - couldn't listen on host %s port %d is %s already running?", host, port, path.basename(process.argv[1]));
        process.exit(1);
      })
      .on('listening', (e) => {
        console.log('%s listening on host %s port %d in %s mode', process.argv[1], server.address().address, server.address().port, app.settings.env);
        const proto = ArkimeUtil.#httpsServer ? 'https' : 'http';
        console.log('Open your web browser to %s://localhost:%d/', proto, server.address().port);
      })
      .listen({ port, host }, listenCb);

    // If root drop priv when dropGroup or dropUser set
    if (process.getuid() === 0) {
      const group = ArkimeConfig.get('dropGroup', null);
      if (group !== null) {
        process.setgid(group);
      }

      const user = ArkimeConfig.get('dropUser', null);
      if (user !== null) {
        process.setuid(user);
      }
    }

    return server;
  }

  // ----------------------------------------------------------------------------
  /**
   * Format the prefix
   */
  static formatPrefix (prefix) {
    if (prefix === undefined) {
      return 'arkime_';
    }

    if (prefix === '') {
      return '';
    }

    if (prefix.endsWith('_')) {
      return prefix;
    }

    return prefix + '_';
  }

  // ----------------------------------------------------------------------------
  /**
   * Resolve the client side update check settings.
   *
   * Returns mode 'off' unless both settings are valid, so a typo fails closed
   * rather than silently enabling off-origin requests. The origin is handed to
   * CSP connect-src, which is what actually permits the browser to make them.
   *
   * @param {function} get a config getter, eg Config.get or ArkimeConfig.get
   * @returns {object} { mode, url, origin }
   */
  static updateCheckConfig (get) {
    const off = { mode: 'off', url: '', origin: undefined };

    const mode = get('checkForUpdates', 'manual');
    if (mode === 'off' || mode === false || mode === 'false') { return off; }

    if (mode !== 'manual' && mode !== 'auto') {
      console.log(`WARNING - unknown checkForUpdates value '${mode}', disabling update checks (expected off, manual, or auto)`);
      return off;
    }

    const url = get('updateCheckUrl', 'https://versions.arkime.com');

    try {
      const parsed = new URL(url);
      if (parsed.protocol !== 'https:' && parsed.protocol !== 'http:') { throw new Error('bad protocol'); }
      return { mode, url, origin: parsed.origin };
    } catch (err) {
      console.log(`WARNING - invalid updateCheckUrl '${url}', disabling update checks`);
      return off;
    }
  }

  // ----------------------------------------------------------------------------
  /**
   * Setup logger
   */
  static logger (app) {
    const loggerApp = express.Router();
    app.use(loggerApp);
    ArkimeConfig.loaded(() => {
      // send req to access log file or stdout
      let stream = process.stdout;
      const accessLogFile = ArkimeConfig.get('accessLogFile');
      if (accessLogFile) {
        // Open now so a bad path is a clear startup error, and keep running if a later write fails, like on a full disk
        let fd;
        try {
          fd = fs.openSync(accessLogFile, 'a');
        } catch (err) {
          console.log(`ERROR - can't open accessLogFile '%s' -`, accessLogFile, err.message);
          process.exit(1);
        }
        stream = fs.createWriteStream(null, { fd });
        stream.on('error', (err) => {
          console.log(`ERROR - writing accessLogFile '%s', access logging stopped -`, accessLogFile, err.message);
        });
      }

      const accessLogFormat = decodeURIComponent(ArkimeConfig.get(
        'accessLogFormat',
        ':date :username %1b[1m:method%1b[0m %1b[33m:url%1b[0m :status :res[content-length] bytes :response-time ms'
      ));

      const accessLogSuppressPaths = ArkimeConfig.getArray('accessLogSuppressPaths', '');

      loggerApp.use(logger(accessLogFormat, {
        stream,
        skip: (req, res) => { return accessLogSuppressPaths.includes(req.path); }
      }));

      logger.token('username', (req, res) => {
        return req.user ? req.user.userId : '-';
      });
    });
  }

  // ----------------------------------------------------------------------------
  /*
   * make sure a string ip is valid by expanding with 0's at the end
   */
  static expandIp (ip) {
    if (ip.includes(':')) {
      if (ip.includes('::')) {
        return ip;
      } else {
        const parts = ip.split(':');
        if (parts.length === 8) {
          return ip;
        }
        return ip + '::0';
      }
    } else {
      const parts = ip.split('.').map((str) => parseInt(str, 10).toString()); // split and remove leading 0
      while (parts.length < 4) { // make sure 4 parts of ip
        parts.push('0');
      }
      return parts.join('.');
    }
  }

  static REDACTED = '[redacted]';

  static #REDIS_SCHEMES = new Set(['redis', 'rediss', 'redis-sentinel', 'redis-cluster']);
  static #SECRET_PAIR_RE = /^\s*[\w.-]*(?:secret|token|api[-_]?key|auth|cookie|pass|pwd)/i;

  /**
   * Redact the password out of every url in a string.
   * `redis://user:pass@host` becomes `redis://user:[redacted]@host`, and a userinfo with no `:` is a
   * bare credential, so all of it goes.
   * @param {string} str - The string
   * @param {function} hide - What to put in a secret's place
   */
  static redactUrls (str, hide = () => ArkimeUtil.REDACTED) {
    const userinfo = (info, whole) => {
      const colon = whole ? -1 : info.indexOf(':');
      return colon === -1 ? hide(info) : `${info.slice(0, colon)}:${hide(info.slice(colon + 1))}`;
    };
    const indexOf = (re, start) => {
      re.lastIndex = start;
      return re.exec(str)?.index ?? str.length;
    };

    let out = '';
    let pos = 0; // what of str is in out already
    let from = 0;
    for (;;) {
      const colon = str.indexOf('://', from);
      if (colon === -1) { return out + str.slice(pos); }
      const start = colon + 3;
      let s = colon;
      while (s > from && /[a-z0-9+.-]/i.test(str[s - 1])) { s--; }
      const scheme = str.slice(s, colon).toLowerCase().replace(/^[^a-z]+/, '');
      from = start;
      if (scheme === '') { continue; }

      // The userinfo can't span a path, query or fragment, which keeps a `?x=a@b` query from looking like
      // one and lets a , or ; joined list of urls redact one by one. What reads the redis urls and the
      // memcached server list does take / ? and # in a password.
      let end;
      if (ArkimeUtil.#REDIS_SCHEMES.has(scheme)) {
        end = indexOf(/redis(?:s|-sentinel|-cluster)?:\/\/|[\t\r\n]/gi, start);
      } else if (scheme === 'memcached') {
        end = indexOf(/memcached:\/\/|[\t\r\n]/gi, start);
      } else {
        end = indexOf(/[/?#\t\r\n]/g, start);
        // What looks like a port but isn't a number is the start of a password with one of those in it, which
        // no url parser takes, but an error saying so shows the url
        if (/^[^@:[\],;]*:(?!\d*$)[^@,;]*$/.test(str.slice(start, end))) {
          const [rest] = str.slice(end, end + 1024).split(/[,;\s]/, 1); // only so far, this runs for every url
          if (rest.includes('@')) { end += rest.length; }
        }
      }

      // In a packed setting like http://u:p@host:80;passwordSecret:x the url ends before its other secrets, whose
      // @ isn't the url's. Until its host is reached a ; or , is part of a password. A redis or memcached url is
      // never in one.
      if (!ArkimeUtil.#REDIS_SCHEMES.has(scheme) && scheme !== 'memcached') {
        const parts = str.slice(start, end).split(/[;,]/);
        let sawHost = /^(?:[^:@]*|\[[^\]@]*\])(?::\d+)?$/.test(parts[0]) || parts[0].includes('@');
        for (let i = 1, len = parts[0].length; i < parts.length; len += parts[i].length + 1, i++) {
          if (sawHost && /[:=]/.test(parts[i]) && ArkimeUtil.#SECRET_PAIR_RE.test(parts[i].split(/[:=]/, 1)[0])) { end = start + len; break; }
          sawHost ||= parts[i].includes('@');
        }
      }

      const region = str.slice(start, end);
      const at = region.lastIndexOf('@'); // a password can have an @ too, the last one ends it
      if (at === -1) { continue; }

      out += str.slice(pos, start);
      if (scheme === 'memcached') { // every server has its own user:pass@
        out += region.split(',').map(server => {
          const serverAt = server.lastIndexOf('@');
          return serverAt === -1 ? server : userinfo(server.slice(0, serverAt)) + server.slice(serverAt);
        }).join(',');
        pos = from = end;
      } else {
        // The user half of redis-sentinel is a password too, so there is nothing safe to keep
        out += userinfo(region.slice(0, at), scheme === 'redis-sentinel');
        pos = from = start + at;
      }
    }
  }

  // ----------------------------------------------------------------------------
  static searchErrorMsg (err, host, msg) {
    console.log('ERROR - OpenSearch/Elasticsearch', util.inspect(err?.meta?.body?.error ?? err, false, 10));
    console.log(msg, '- the above error message might explain why');
    console.log('Common issues:');
    console.log('  * Is OpenSearch/Elasticsearch running and NOT RED?');
    console.log(`  * Have you run 'db/db.pl <host:port> init'?`);
    // The setting can hold a username and password, which don't belong in the log
    // A password can have an @ too, the last one ends it
    const safeHost = String(host).replace(/([a-z][a-z0-9+.-]*:\/\/)[^/\t\r\n?#]+@/gi, '$1***@');
    console.log(`  * Is the 'elasticsearch' setting (${safeHost}) correct in config file (${ArkimeConfig.configFile}) with a username and password if needed? (https://arkime.com/settings#elasticsearch)? These should be the same as used with db.pl init.`);
    if (!ArkimeConfig.insecure) {
      console.log('  * Do you need the --insecure option? (See https://arkime.com/faq#insecure)');
    }
  }

  // ----------------------------------------------------------------------------
  /**
   * Parse INI file synchronously.
   * @param {string} configFile Path to config file.
   * @returns An object with the parsed INI file.
   */
  static parseIniSync (configFile) {
    const file = fs.readFileSync(configFile, { encoding: 'utf-8' });
    const parseResult = ArkimeUtil.parseIniString(file);
    return parseResult;
  }

  // ----------------------------------------------------------------------------
  /**
   * Parses an INI file string.
   * @param {string} str INI file string to parse.
   * @returns An object with the parsed INI file.
   */
  static parseIniString (str) {
    return ini.parse(str, { comment: ['#', ';'], autoTyping: false });
  }

  // ----------------------------------------------------------------------------
  // Whitelisted methods for safeExpression
  static #SAFE_STRING_METHODS = new Set([
    'startsWith', 'endsWith', 'includes', 'indexOf', 'lastIndexOf',
    'toLowerCase', 'toUpperCase', 'trim', 'trimStart', 'trimEnd',
    'split', 'slice', 'substring', 'charAt', 'charCodeAt', 'match', 'replace'
  ]);

  static #SAFE_ARRAY_METHODS = new Set([
    'includes', 'indexOf', 'lastIndexOf', 'some', 'every', 'filter', 'map', 'find', 'findIndex',
    'slice', 'join', 'concat', 'flat', 'flatMap'
  ]);

  static #SAFE_METHODS = new Set([
    ...ArkimeUtil.#SAFE_STRING_METHODS,
    ...ArkimeUtil.#SAFE_ARRAY_METHODS
  ]);

  // Allowed global function calls (object.method format)
  static #SAFE_GLOBAL_CALLS = new Set([
    'JSON.parse', 'JSON.stringify'
  ]);

  static #DANGEROUS_PROPS = new Set([
    'constructor', 'prototype', 'eval', 'Function'
  ]);

  // ----------------------------------------------------------------------------
  /**
   * Validates a JavaScript expression string for safety and returns a compiled Function.
   * Only allows safe operations: property access, comparisons, whitelisted methods, literals.
   * Supports optional chaining (?.) and JSON.parse().
   * @param {string} expr - The expression string to validate (e.g., "vals.foo.startsWith('bar')")
   * @param {string} argName - The argument name to use in the function (default: 'vals')
   * @returns {Function} A compiled function that takes the argName as parameter
   * @throws {Error} If the expression contains unsafe constructs
   */
  static safeExpression (expr, argName = 'vals') {
    // Parse the expression
    let ast;
    try {
      ast = acorn.parse(expr, { ecmaVersion: 2020 });
    } catch (e) {
      throw new Error(`Parse error: ${e.message}`);
    }

    // Base allowed identifiers
    const baseAllowed = new Set([argName, 'undefined', 'true', 'false', 'null', 'NaN', 'Infinity', 'JSON']);

    // Helper to get the full call path (e.g., "JSON.parse")
    const getCallPath = (node) => {
      if (node.type === 'Identifier') {
        return node.name;
      }
      if (node.type === 'MemberExpression' && !node.computed) {
        const obj = getCallPath(node.object);
        const prop = node.property.name;
        return obj ? `${obj}.${prop}` : null;
      }
      return null;
    };

    // Recursive validator with proper scoping
    const validate = (node, allowedIds, theParent = null) => {
      if (!node || typeof node !== 'object') return;

      switch (node.type) {
      case 'Program':
      case 'ExpressionStatement':
        for (const child of Object.values(node)) {
          if (child && typeof child === 'object') {
            validate(child, allowedIds, node);
          }
        }
        return;

      case 'Identifier':
        // Skip if this is a property access (not computed)
        if (theParent?.type === 'MemberExpression' && theParent.property === node && !theParent.computed) {
          return;
        }
        // Skip if this is a key in an object literal
        if (theParent?.type === 'Property' && theParent.key === node) {
          return;
        }
        if (!allowedIds.has(node.name)) {
          throw new Error(`Identifier '${node.name}' is not allowed`);
        }
        return;

      case 'MemberExpression': {
        let propName;
        if (node.computed) {
          if (node.property.type === 'Literal') {
            propName = String(node.property.value);
          } else {
            throw new Error('Computed property access must use string/number literals');
          }
        } else if (node.property.type === 'Identifier') {
          propName = node.property.name;
        }
        if (propName && (ArkimeUtil.#DANGEROUS_PROPS.has(propName) || propName.startsWith('__'))) {
          throw new Error(`Property '${propName}' is not allowed`);
        }
        validate(node.object, allowedIds, node);
        validate(node.property, allowedIds, node);
        return;
      }

      case 'CallExpression': {
        const callPath = getCallPath(node.callee);
        if (callPath && ArkimeUtil.#SAFE_GLOBAL_CALLS.has(callPath)) {
          // Validate arguments only
          for (const arg of node.arguments) {
            validate(arg, allowedIds, node);
          }
          return;
        }

        if (node.callee.type === 'MemberExpression') {
          const methodProp = node.callee.property;
          let methodName;
          if (node.callee.computed && methodProp.type === 'Literal') {
            methodName = String(methodProp.value);
          } else if (!node.callee.computed && methodProp.type === 'Identifier') {
            methodName = methodProp.name;
          }
          if (!methodName || !ArkimeUtil.#SAFE_METHODS.has(methodName)) {
            throw new Error(`Method '${methodName || 'unknown'}' is not allowed`);
          }
          validate(node.callee.object, allowedIds, node);
          for (const arg of node.arguments) {
            validate(arg, allowedIds, node);
          }
          return;
        } else if (node.callee.type === 'Identifier') {
          throw new Error(`Function call '${node.callee.name}' is not allowed; only method calls permitted`);
        }
        throw new Error('Only method calls on objects are allowed');
      }

      case 'ArrowFunctionExpression': {
        // Create new scope with arrow params
        const newAllowed = new Set(allowedIds);
        for (const param of node.params) {
          if (param.type === 'Identifier') {
            newAllowed.add(param.name);
          } else if (param.type === 'RestElement' && param.argument.type === 'Identifier') {
            newAllowed.add(param.argument.name);
          }
        }
        validate(node.body, newAllowed, node);
        return;
      }

      case 'ChainExpression':
        validate(node.expression, allowedIds, node);
        return;

      case 'UnaryExpression':
        if (node.operator === 'delete') {
          throw new Error("'delete' is not allowed");
        }
        validate(node.argument, allowedIds, node);
        return;

      case 'NewExpression':
        throw new Error("'new' expressions are not allowed");

      case 'AssignmentExpression':
      case 'AssignmentPattern':
        throw new Error('Assignments are not allowed');

      case 'UpdateExpression':
        throw new Error('Update expressions (++/--) are not allowed');

      case 'FunctionExpression':
      case 'FunctionDeclaration':
        throw new Error('Function declarations are not allowed');

      case 'ThisExpression':
        // Allow read-only access to 'this' - assignments are already blocked
        return;

      case 'MetaProperty':
        throw new Error('Meta properties are not allowed');

      case 'ImportExpression':
        throw new Error('Import expressions are not allowed');

      case 'AwaitExpression':
        throw new Error('Await expressions are not allowed');

      case 'YieldExpression':
        throw new Error('Yield expressions are not allowed');

      case 'TaggedTemplateExpression':
        throw new Error('Tagged template expressions are not allowed');

      case 'ClassExpression':
      case 'ClassDeclaration':
        throw new Error('Class declarations are not allowed');

      case 'WhileStatement':
      case 'DoWhileStatement':
      case 'ForStatement':
      case 'ForInStatement':
      case 'ForOfStatement':
        throw new Error('Loop statements are not allowed');

      case 'WithStatement':
        throw new Error("'with' statements are not allowed");

      case 'ThrowStatement':
        throw new Error("'throw' statements are not allowed");

      case 'DebuggerStatement':
        throw new Error("'debugger' statements are not allowed");

      case 'TryStatement':
        throw new Error("'try' statements are not allowed");

      default:
        // Recursively validate child nodes
        for (const key of Object.keys(node)) {
          if (key === 'type' || key === 'start' || key === 'end') continue;
          const child = node[key];
          if (Array.isArray(child)) {
            for (const item of child) {
              validate(item, allowedIds, node);
            }
          } else if (child && typeof child === 'object' && child.type) {
            validate(child, allowedIds, node);
          }
        }
      }
    };

    validate(ast, baseAllowed);

    // If we get here, expression is safe - compile it

    // Strict mode so a bare `this` is undefined, not globalThis (avoids this.process.env leak).
    return new Function(argName, `'use strict';\nreturn ${expr};`);
  }

  // ----------------------------------------------------------------------------
  static #evpBytesToKey (password, keyLen, ivLen) {
    let data = Buffer.alloc(0);
    let prev = Buffer.alloc(0);
    while (data.length < keyLen + ivLen) {
      const toHash = Buffer.concat([prev, Buffer.from(password)]);
      prev = crypto.createHash('md5').update(toHash).digest();
      data = Buffer.concat([data, prev]);
    }
    const key = data.slice(0, keyLen);
    const iv = data.slice(keyLen, keyLen + ivLen);
    return { key, iv };
  }

  // ----------------------------------------------------------------------------
  /**
   * Create a decipher object with AES-192-CBC algorithm and no IV like cryptoDecipher did
   */
  static createDecipherAES192NoIV (password) {
    const result = ArkimeUtil.#evpBytesToKey(password, 24, 16);
    return crypto.createDecipheriv('aes-192-cbc', result.key, result.iv);
  }

  // ----------------------------------------------------------------------------
  /**
   * Decrypt DEK using PBKDF2 + AES-256-GCM
   * @param password - The KEK password string
   * @param encryptedDek - The encrypted DEK as a Buffer
   * @param salt - The PBKDF2 salt as a Buffer
   * @param iv - The GCM IV as a Buffer
   * @param tag - The GCM auth tag as a Buffer
   * @returns The decrypted DEK as a Buffer
   */
  static decryptDEKWithGCM (password, encryptedDek, salt, iv, tag) {
    // Derive key using PBKDF2 with SHA-256, 350000 iterations
    const kek = crypto.pbkdf2Sync(password, salt, 350000, 32, 'sha256');

    // Decrypt using AES-256-GCM
    const decipher = crypto.createDecipheriv('aes-256-gcm', kek, iv);
    decipher.setAuthTag(tag);
    return Buffer.concat([decipher.update(encryptedDek), decipher.final()]);
  }
}

module.exports = ArkimeUtil;

// At end because of circular require
const ArkimeConfig = require('./arkimeConfig');
const ArkimeDb = require('./arkimeDb');

// Database helpers live in arkimeDb.js
ArkimeUtil.createRedisClient = ArkimeDb.createRedisClient;
ArkimeUtil.createElasticsearchInfo = ArkimeDb.createElasticsearchInfo;
ArkimeUtil.createMemcachedClient = ArkimeDb.createMemcachedClient;
ArkimeUtil.createSQLiteDB = ArkimeDb.createSQLiteDB;
ArkimeUtil.dbConnect = ArkimeDb.connect;
ArkimeUtil.dbRegister = ArkimeDb.register;
ArkimeUtil.dbCloseAll = ArkimeDb.closeAll;
ArkimeUtil.dbIsES = ArkimeDb.isES;
ArkimeUtil.dbHoldsCluster = ArkimeDb.holdsCluster;
