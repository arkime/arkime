/******************************************************************************/
/* config.js -- Code dealing with the config file, command line arguments,
 *              and dropping privileges
 *
 * Copyright 2012-2016 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

'use strict';

/// ///////////////////////////////////////////////////////////////////////////////
/// / Command Line Parsing
/// ///////////////////////////////////////////////////////////////////////////////
const os = require('os');
const version = require('../common/version');
const Auth = require('../common/auth');
const ArkimeConfig = require('../common/arkimeConfig');
const ArkimeUtil = require('../common/arkimeUtil');

const internals = {
  hostName: os.hostname(),
  fields: [],
  fieldsMap: {},
  categories: {},
  options: new Map(),
  debugged: new Map()
};

class Config {
  static get debug () {
    return ArkimeConfig.debug;
  }

  static get regressionTests () {
    return ArkimeConfig.regressionTests;
  }

  static esProfile = false;

  static keyFileData;
  static certFileData;

  // ----------------------------------------------------------------------------
  static processArgs () {
    const args = [];
    const doverrides = [];
    for (let i = 0, ilen = process.argv.length; i < ilen; i++) {
      if (process.argv[i] === '--host') {
        i++;
        internals.hostName = process.argv[i];
      } else if (process.argv[i] === '-n' || process.argv[i] === '--node') {
        i++;
        internals.nodeName = process.argv[i];
      } else if (process.argv[i] === '-o' || process.argv[i] === '--option') {
        i++;
        const equal = process.argv[i].indexOf('=');
        if (equal === -1) {
          console.log('Missing equal sign in', process.argv[i]);
          process.exit(1);
        }

        const key = process.argv[i].slice(0, equal);
        const value = process.argv[i].slice(equal + 1);
        if (key.includes('.')) {
          ArkimeConfig.setOverride(key, value);
        } else {
          // Need to do later since nodeName can change
          doverrides.push({ key, value });
        }
      } else if (process.argv[i] === '--esprofile') {
        Config.esProfile = true;
      } else {
        args.push(process.argv[i]);
      }
    }
    process.argv = args;

    if (!internals.nodeName) {
      internals.nodeName = internals.hostName.split('.')[0];
    }

    for (const obj of doverrides) {
      ArkimeConfig.setOverride(`default.${obj.key}`, obj.value);
      ArkimeConfig.setOverride(`${internals.nodeName}.${obj.key}`, obj.value);
    }
  }

  /// ///////////////////////////////////////////////////////////////////////////////
  // Config File & Dropping Privileges
  /// ///////////////////////////////////////////////////////////////////////////////

  // ----------------------------------------------------------------------------
  static sectionGet = ArkimeConfig.getFull;

  // ----------------------------------------------------------------------------
  static getFull (node, key, defaultValue) {
    return ArkimeConfig.getFull([node, ArkimeConfig.getFull([node], 'nodeClass'), 'default'], key, defaultValue);
  }

  // ----------------------------------------------------------------------------
  static get = ArkimeConfig.get;

  static getInt = ArkimeConfig.getInt;

  static getFloat = ArkimeConfig.getFloat;

  static getBool = ArkimeConfig.getBool;

  // ----------------------------------------------------------------------------
  // The command to run for an upload, undefined when uploads are disabled.
  // false or not set disables, true uses the default, anything else is the command
  static uploadCommand () {
    const command = Config.get('uploadCommand');
    if (command === true) {
      // {CONFIG} is quoted since it can be a url with an & in it
      return `${version.config_prefix}/bin/capture --copy -n {NODE} -r {TMPFILE} -c '{CONFIG}' {TAGS}`;
    }
    return command || undefined;
  }

  // ----------------------------------------------------------------------------
  // Return an array split on separator, remove leading/trailing spaces, remove empty elements
  static getArray = ArkimeConfig.getArray;

  // ----------------------------------------------------------------------------
  // Return an array split on separator, remove leading/trailing spaces, remove empty elements given a node
  static getFullArray (node, key, defaultValue, sep) {
    return ArkimeConfig.getFullArray([node, ArkimeConfig.getFull([node], 'nodeClass'), 'default'], key, defaultValue, sep);
  }

  // ----------------------------------------------------------------------------
  static isHTTPS (node) {
    return Config.getFull(node ?? internals.nodeName, 'keyFile') &&
           Config.getFull(node ?? internals.nodeName, 'certFile');
  }

  // ----------------------------------------------------------------------------
  static basePath () {
    return Config.getFull(internals.nodeName, 'webBasePath', '/');
  }

  // ----------------------------------------------------------------------------
  static nodeName () {
    return internals.nodeName;
  }

  // ----------------------------------------------------------------------------
  static hostName () {
    return internals.hostName;
  }

  // ----------------------------------------------------------------------------
  static arkimeWebURL () {
    return ArkimeConfig.webURL(() => `${Config.hostName()}${Config.basePath()}`, Config.isHTTPS());
  }

  // ----------------------------------------------------------------------------
  static keys (section) {
    return Object.keys(ArkimeConfig.getSection(section) ?? {});
  }

  // ----------------------------------------------------------------------------
  static headers (section) {
    const csection = ArkimeConfig.getSection(section);
    if (csection === undefined) { return []; }
    const keys = Object.keys(csection);
    const headers = keys.map((key) => {
      const obj = { name: key };
      for (const element of csection[key].split(';')) {
        const i = element.indexOf(':');
        if (i === -1) {
          continue;
        }

        const parts = [element.slice(0, i), element.slice(i + 1)];
        if (parts[1] === 'true') {
          parts[1] = true;
        } else if (parts[1] === 'false') {
          parts[1] = false;
        }
        obj[parts[0]] = parts[1];
      }
      return obj;
    });

    return headers;
  }

  // ----------------------------------------------------------------------------
  // Both levels are null prototype on purpose. Callers look these maps up by a
  // name that often comes from a request (a sensor, node or cluster name), and a
  // plain {} would answer __proto__ / constructor / toString with an inherited
  // value instead of undefined -- which reads as "this name is configured".
  // It also keeps a literal __proto__ key in the config file an ordinary entry
  // rather than something that silently replaces the map's prototype.
  static configMap (section, dSection, d) {
    const data = ArkimeConfig.getSection(section) ?? ArkimeConfig.getSection(dSection) ?? d;
    if (data === undefined) { return Object.create(null); }
    const keys = Object.keys(data);
    const map = Object.create(null);
    for (const key of keys) {
      const obj = Object.create(null);
      for (const element of data[key].split(';')) {
        const i = element.indexOf(':');
        if (i === -1) {
          continue;
        }

        const parts = [element.slice(0, i), element.slice(i + 1)];
        if (parts[1] === 'true') {
          parts[1] = true;
        } else if (parts[1] === 'false') {
          parts[1] = false;
        }
        obj[parts[0]] = parts[1];
      }
      map[key] = obj;
    }

    return map;
  }

  /// ///////////////////////////////////////////////////////////////////////////////
  // Fields
  /// ///////////////////////////////////////////////////////////////////////////////
  static getFields () {
    return internals.fields;
  }

  // ----------------------------------------------------------------------------
  static getFieldsMap () {
    return internals.fieldsMap;
  }

  // ----------------------------------------------------------------------------
  static getDBFieldsMap () {
    return internals.dbFieldsMap;
  }

  // ----------------------------------------------------------------------------
  static getDBField (field, property) {
    if (internals.dbFieldsMap[field] === undefined) { return undefined; }
    if (property === undefined) { return internals.dbFieldsMap[field]; }
    return internals.dbFieldsMap[field][property];
  }

  // ----------------------------------------------------------------------------
  static getCategories () {
    return internals.categories;
  }

  // ----------------------------------------------------------------------------
  // Field docs can be written by sensors, so one bad doc is skipped instead of
  // throwing halfway and leaving every viewer without fields, and the keys used
  // for the maps can't be anything inherited from Object.prototype.
  // esProxy refuses the same docs before they are stored.
  static isValidFieldDoc (field) {
    return ArkimeUtil.isString(field?._id) && !ArkimeUtil.isProtoKey(field._id) && Config.isValidFieldSource(field._source);
  }

  // ----------------------------------------------------------------------------
  // The definition without its id, which is also what a partial update can have
  static isValidFieldSource (source) {
    if (typeof source !== 'object' || source === null || Array.isArray(source)) { return false; }
    // Used as map or query keys
    const keyProps = ['dbField', 'dbField2', 'fieldECS', 'portField', 'portField2', 'portFieldECS', 'group', 'transform'];
    // The parser and UI call string methods on these
    const stringProps = ['type', 'type2', 'friendlyName', 'help', 'regex', 'requiredRight'];
    for (const prop of [...keyProps, ...stringProps]) {
      if (source[prop] !== undefined && typeof source[prop] !== 'string') { return false; }
    }
    for (const prop of ['dbField', 'dbField2']) {
      if (source[prop] !== undefined && (source[prop].length > 256 || source[prop].split('.').length > 16)) { return false; }
    }
    // db.pl gives some fields a list of categories
    if (source.category !== undefined && typeof source.category !== 'string' &&
        !(Array.isArray(source.category) && source.category.every(cat => typeof cat === 'string'))) { return false; }
    if (source.regex !== undefined) {
      try { RegExp(source.regex); } catch (e) { return false; }
    }
    const keys = keyProps.map(prop => source[prop]).filter(key => key !== undefined);
    if (source.aliases !== undefined) {
      if (!Array.isArray(source.aliases) || !source.aliases.every(alias => typeof alias === 'string')) { return false; }
      keys.push(...source.aliases);
    }
    return !keys.some(key => ArkimeUtil.isProtoKey(key));
  }

  static loadFields (data) {
    const fields = [];
    const fieldsMap = Object.create(null);
    const dbFieldsMap = Object.create(null);
    const categories = Object.create(null);
    const extraNames = [];
    for (const field of data) {
      // ViewerUtils.loadFields already dropped and logged these
      if (!Config.isValidFieldDoc(field)) { continue; }
      const source = field._source;
      source.exp = field._id;

      if ((source.dbField2?.startsWith('http.request-') && !source.exp.startsWith('http.request.')) ||
          (source.dbField2?.startsWith('http.response-') && !source.exp.startsWith('http.response.'))) {
        continue;
      }

      // Add some transforms
      if (!source.transform) {
        if (source.exp === 'http.uri' || source.exp === 'http.uri.tokens') {
          source.transform = 'removeProtocol';
        }
        if (source.exp === 'host' || source.exp.startsWith('host.')) {
          source.transform = 'removeProtocolAndURI';
        }
        if (source.exp === 'ethertype') {
          source.transform = 'ethertypeLookup';
        }
      }

      fieldsMap[field._id] = source;
      if (!source.noFacet) {
        dbFieldsMap[source.dbField] = source;
        if (source.dbField2 !== undefined) {
          dbFieldsMap[source.dbField2] = source;
        }
      }
      if (source.fieldECS !== undefined) {
        extraNames.push([source.fieldECS, source, true]);
      }
      fields.push(source);
      if (!categories[source.group]) {
        categories[source.group] = [];
      }
      categories[source.group].push(source);
      for (const alias of (source.aliases || [])) {
        extraNames.push([alias, source, false]);
      }
    }

    // Field docs can be written by sensors, so an ECS name or alias never takes over
    // a real field, otherwise it could change how users' forced expressions compile
    for (const [extraName, source, ecs] of extraNames) {
      if (fieldsMap[extraName] === undefined) {
        fieldsMap[extraName] = source;
      }
      if (ecs && dbFieldsMap[extraName] === undefined) {
        dbFieldsMap[extraName] = source;
      }
    }

    for (const cat in categories) {
      categories[cat] = categories[cat].sort((a, b) => a.exp.localeCompare(b.exp));
    }

    internals.fields = fields;
    internals.fieldsMap = fieldsMap;
    internals.dbFieldsMap = dbFieldsMap;
    internals.categories = categories;
  }

  /// ///////////////////////////////////////////////////////////////////////////////
  // Initialize Auth
  /// ///////////////////////////////////////////////////////////////////////////////

  static async initialize (options) {
    const sections = [internals.nodeName];
    if (internals.nodeName !== 'cont3xt') {
      sections.push('default');
    }

    ArkimeConfig.loaded(() => {
      // If add user is called with cont3xt/parliament don't need default section, everything else does
      if (internals.nodeName !== 'cont3xt' && internals.nodeName !== 'parliament' && ArkimeConfig.getSection('default') === undefined) {
        console.log('WARNING - [default] section missing from', ArkimeConfig.debug ? ArkimeConfig.configFile : 'config');
        // process.exit(1);
      }

      const nodeClass = ArkimeConfig.getFull([internals.nodeName], 'nodeClass');
      if (nodeClass && ArkimeConfig.getSection(nodeClass) !== undefined) {
        sections.splice(1, 0, nodeClass);
      }
    }, true);

    ArkimeConfig.registerSettings({
      multiESBasicAuth: { secret: true },
      esProxySigV4SecretAccessKey: { secret: true },
      esProxySigV4SessionToken: { secret: true },
      s3SecretAccessKey: { secret: true },
      sqsSecretAccessKey: { secret: true },
      clickhousePassword: { secret: true },
      kafkaSSLKeyPassword: { secret: true },
      uploadFileSizeLimit: { type: 'int', min: 0 },
      maxSessionsQueried: { type: 'int', min: 0 },
      huntLimit: { type: 'int', min: 0 },
      huntAdminLimit: { type: 'int', min: 0 },
      huntWarn: { type: 'int', min: 0 },
      huntThrottleMs: { type: 'int', min: 0 },
      huntLiveMax: { type: 'int', min: 0 },
      huntLiveMaxPerUser: { type: 'int', min: 0 },
      huntLiveMinInterval: { type: 'int', min: 1 },
      huntLiveMaxSessions: { type: 'int', min: 1 },
      huntLiveMaxMinutes: { type: 'int', min: 1 },
      huntLiveMaxBehindHours: { type: 'int', min: 1 },
      maxAggSize: { type: 'int', min: 1 },
      spiDataMaxIndices: { type: 'int', min: 1, unlimited: -1 },
      dashboardMaxQueryDays: { type: 'float', min: 0, unlimited: -1 },
      // db.js only applies this when truthy, so 0 already means "no override"
      esMaxConcurrentShardRequests: { type: 'int', min: 1, unlimited: 0 },
      tsharkMaxConcurrent: { type: 'int', min: 0 },
      tsharkMaxPackets: { type: 'int', min: 1 },
      tsharkMemoryLimitMB: { type: 'int', min: 0, unlimited: -1 },
      tsharkTimeoutMs: { type: 'int', min: 1 },
      summaryChunkDelay: { type: 'int', min: 0 },
      turnOffGraphDays: { type: 'int', min: 0, unlimited: -1 },
      elasticsearchTimeout: { type: 'int', min: 1 },
      elasticsearchScrollTimeout: { type: 'int', min: 1 },
      dbFlushTimeout: { type: 'int', min: 0 },
      viewPort: { type: 'int', min: 1, max: 65535 },
      esProxyPort: { type: 'int', min: 1, max: 65535 },
      multiESPort: { type: 'int', min: 1, max: 65535 },
      // packetPortal.js only starts a dedicated listener when truthy, so 0
      // already means "no dedicated port, fall back to packetPortalListen"
      packetPortalPort: { type: 'int', min: 1, max: 65535, unlimited: 0 },
      // both readers parseFloat it, so '5G' silently becomes 5 and 'five' becomes
      // NaN, which no comparison is ever true for - the disk then never expires
      freeSpaceG: {
        type: 're',
        re: /^-?(\d+(\.\d*)?|\.\d+)%?$/,
        help: 'a number of gigabytes or a percentage of the disk, eg 5 or 5%'
      },
      // capture exits on anything else, viewer would silently guess the index length
      rotateIndex: {
        type: 'enum',
        values: ['hourly', 'hourly2', 'hourly3', 'hourly4', 'hourly6', 'hourly8', 'hourly12', 'daily', 'weekly', 'monthly']
      },
      multiES: { type: 'bool' },
      multiESEndpoint: { type: 'bool' },
      queryAllIndices: { type: 'bool' },
      valueAutoComplete: { type: 'bool' },
      // esProxy.js also reads these under [tee] for the secondary ES output,
      // which isn't part of the default section chain get()/getArray() walk
      esProxySigV4: { type: 'bool', sections: ['tee'] },
      hstsHeader: { type: 'bool' },
      postPcapFetch: { type: 'bool' },
      packetPortalListen: { type: 'bool' },
      packetPortalUsers: { type: 'bool' },
      packetPortalNotify: { type: 'bool' }
    });

    // elasticsearchAPIKey/elasticsearchBasicAuth are secret-only (no type), so
    // there's nothing for #validateSettings to check under [tee] for them
    ArkimeConfig.registerSettings({
      elasticsearch: { sections: ['tee'] }
    });

    await ArkimeConfig.initialize({
      defaultConfigFile: `${version.config_prefix}/etc/config.ini`,
      defaultSections: sections
    });

    if (options?.initAuth) {
      await Auth.initialize({
        appAdminRole: 'arkimeAdmin',
        basePath: Config.basePath(),
        passwordSecretSection: internals.nodeName === 'cont3xt' ? 'cont3xt' : 'default',
        hostVar: 'viewHost',
        s2s: true,
        s2sRegressionTests: !!Config.get('s2sRegressionTests')
      });
    }
  }
}

Config.processArgs();

module.exports = Config;
