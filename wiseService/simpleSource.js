/******************************************************************************/
/* Middle class for simple sources that can read the entire set of data at once
 * in one of the formats wise can already parse.
 *
 * Copyright 2012-2016 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

'use strict';

const WISESource = require('./wiseSource.js');
const iptrie = require('arkime-iptrie');
const ArkimeUtil = require('../common/arkimeUtil');

/**
 * The SimpleSource base class implements some common functions for
 * sources that only have one type. Sources that extend this
 * class only need to worry about fetching the data, and
 * only need to implement the constructor and simpleSourceLoad.
 *
 * Sources need to
 * * implement WISESource#initSource
 * * implement SimpleSource#simpleSourceLoad
 * * they can optionally call this.load() if they want to force a reload of data
 * @extends WISESource
 */
class SimpleSource extends WISESource {
  /**
   * Create a simple source. The options dontCache, formatSetting, tagsSetting, typeSetting will all be set to true automatically.
   * @param {WISESourceAPI} api - the api when source created passed to initSource
   * @param {string} section - the section name
   * @param {object} options - see WISESource constructor for common options
   * @param {integer} options.reload - If greater than zero, call simpleSourceLoad every options.reload minutes
   */
  constructor (api, section, options) {
    options.typeSetting = true;
    options.tagsSetting = true;
    if (options.formatSetting === undefined) {
      options.formatSetting = 'csv';
    }
    options.dontCache = true;
    super(api, section, options);
    this.reload = options.reload ? parseInt(api.getConfig(section, 'reload', -1)) : -1;
    this.column = parseInt(api.getConfig(section, 'column', 0));
    this.arrayPath = api.getConfig(section, 'arrayPath');
    this.keyPath = api.getConfig(section, 'keyPath', api.getConfig(section, 'keyColumn', 0));
    this.firstLoad = true;

    if (this.type === 'ip') {
      this.cache = { items: new Map(), trie: new iptrie.IPTrie() };
    } else {
      this.cache = new Map();
    }

    if (this.type === 'domain') {
      this.getDomain = function (domain, cb) {
        if (this.cache.get(domain)) {
          return this.sendResult(domain, cb);
        }
        domain = domain.substring(domain.indexOf('.') + 1);
        return this.sendResult(domain, cb);
      };
    } else {
      this[this.api.funcName(this.type)] = this.sendResult;
    }

    setImmediate(this.load.bind(this));
  }

  // ----------------------------------------------------------------------------
  /**
   * Implemented for simple sources
   */
  dump (res) {
    const cache = this.type === 'ip' ? this.cache.items : this.cache;
    cache.forEach((result, key) => {
      const str = `{"key": ${JSON.stringify(key)}, "ops":\n` +
        `${WISESource.result2JSON(WISESource.combineResults([this.tagsResult, result]))}},\n`;
      res.write(str);
    });
    res.end();
  }

  // ----------------------------------------------------------------------------
  /**
   * Implemented for simple sources
   */
  itemCount () {
    return this.type === 'ip' ? this.cache.items.size : this.cache.size;
  }

  // ----------------------------------------------------------------------------
  sendResult (key, cb) {
    const result = this.type === 'ip' ? this.cache.trie.find(key) : this.cache.get(key);

    // Not found, or found but no extra values to add
    if (!result) {
      return cb(null, undefined);
    }

    // The empty result, just return the tags result
    if (result[0] === 0) {
      return cb(null, this.tagsResult);
    }

    // Found, so combine the two results (per item, and per source)
    const newresult = WISESource.combineResults([result, this.tagsResult]);
    return cb(null, newresult);
  }

  // ----------------------------------------------------------------------------
  /**
   * This loads the data for the simple source. SimpleSource will call on creation and on reloads.
   * It can also be called by the source to force a reload of the data.
   */
  load () {
    let setFunc;
    let newCache;
    let count = 0;
    if (this.type === 'ip') {
      newCache = { items: new Map(), trie: new iptrie.IPTrie() };
      setFunc = (key, value) => {
        if (!key) { return; }
        key.split(',').forEach((cidr) => {
          if (!ArkimeUtil.addCidrToTrie(newCache.trie, cidr, value, { mapV4: false })) {
            console.log('ERROR adding', this.section, ArkimeUtil.sanitizeStr(cidr), '- not a usable CIDR');
            return;
          }
          newCache.items.set(cidr, value);
          count++;
        });
      };
    } else {
      newCache = new Map();
      if (this.type === 'url') {
        setFunc = (key, value) => {
          if (!key) { return; }
          if (key.lastIndexOf('http://', 0) === 0) {
            key = key.substring(7);
          }
          newCache.set(key, value);
          count++;
        };
      } else {
        setFunc = function (key, value) {
          if (!key) { return; }
          newCache.set(key, value);
          count++;
        };
      }
    }

    this.simpleSourceLoad((err, body) => {
      if (err) {
        // Not err itself, one from axios has the request with its password and headers
        console.log('ERROR loading', this.section, err?.message ?? err);
        return;
      }

      // First successful load, register the source and schedule reloads if needed
      if (this.firstLoad) {
        this.firstLoad = false;
        if (this.reload > 0) {
          setInterval(this.load.bind(this), this.reload * 1000 * 60);
        }
        this.api.addSource(this.section, this, [this.type]);
      }

      // Treat null like empty response
      if (body === null) {
        this.cache = newCache;
        return;
      }

      // Process results
      this.parse(body, setFunc, (err) => {
        if (err) {
          console.log('ERROR parsing', this.section, err);
          return;
        }
        this.cache = newCache;
        console.log(this.section, '- Done Loading', count, 'elements');
      });
    });
  }
}

/**
 * Each simple source must implement this method.
 * It should call the callback with either the error or the entire body of the text to parse.
 * The SimpleSource class will take care of parsing the data.
 * It will be called after the constructor and periodically if reloading is enabled.
 *
 * @method
 * @name SimpleSource#simpleSourceLoad
 * @param {function} cb - (err, body)
 * @virtual
 */

module.exports = SimpleSource;
