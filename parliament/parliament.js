#!/usr/bin/env node
/******************************************************************************/
/* parliament.js
 *
 * Copyright Yahoo Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const MIN_DB_VERSION = 79;

// Cap the size of responses we accept from monitored clusters so a malicious
// or misbehaving viewer/ES node can't exhaust Parliament's memory. Even very
// large deployments produce health/stats payloads well under this.
const MAX_CLUSTER_RESPONSE_SIZE = 10 * 1024 * 1024; // 10MB

// ----------------------------------------------------------------------------
// DEPENDENCIES
// ----------------------------------------------------------------------------
const express = require('express');
const https = require('https');
const fs = require('fs');
const favicon = require('serve-favicon');
const bp = require('body-parser');
const helmet = require('helmet');
const uuid = require('uuid').v4;
const cryptoLib = require('crypto');
const path = require('path');
const axios = require('axios');
const { LRUCache } = require('lru-cache');
const dayMs = 60000 * 60 * 24;
const User = require('../common/user');
const Auth = require('../common/auth');
const version = require('../common/version');
const Notifier = require('../common/notifier');
const Banner = require('../common/banner');
const ViewConfig = require('../common/viewConfig');
const ArkimeUtil = require('../common/arkimeUtil');
const ArkimeConfig = require('../common/arkimeConfig');
const Locales = require('../common/locales');
const jsonParser = ArkimeUtil.jsonParser;

// ----------------------------------------------------------------------------
// APP SETUP
// ----------------------------------------------------------------------------
const app = express();

const issueTypes = {
  esRed: { on: true, name: 'ES Red', text: 'ES is red', severity: 'red', description: 'ES status is red' },
  esDown: { on: true, name: 'ES Down', text: 'ES is down', severity: 'red', description: 'ES is unreachable' },
  esDropped: { on: true, name: 'ES Dropped', text: 'ES is dropping bulk inserts', severity: 'yellow', description: 'the capture node is overloading ES' },
  outOfDate: { on: true, name: 'Out of Date', text: 'has not checked in since', severity: 'red', description: 'the capture node has not checked in' },
  noPackets: { on: true, name: 'Low Packets', text: 'is not receiving many packets', severity: 'red', description: 'the capture node is not receiving many packets' },
  lowDiskSpace: { on: true, name: 'Low Disk Space', text: 'has low disk space', severity: 'yellow', description: 'the capture node has low disk space' },
  lowDiskSpaceES: { on: true, name: 'ES Low Disk Space', text: 'ES node has low disk space', severity: 'yellow', description: 'the ES node has low disk space' }
};

const internals = {
  stats: new Map(),
  parliamentName: 'parliament',
  httpsAgent: new https.Agent({ rejectUnauthorized: !ArkimeConfig.insecure }),
  updateInProgress: false,
  issuesDirty: false, // issues changed during this poll, updateParliament writes them once
  bsqErrs: new Map(), // last stats error logged per cluster id
  tooManyNodes: new Set(), // cluster ids already logged as over MAX_REMOTE_NODES
  clusterAlerts: new Map(), // alerts per cluster and notifier this alert cycle
  deferredAlerts: 0,
  notifiers: undefined // one notifier lookup per alert cycle
};

// ----------------------------------------------------------------------------
// CONFIG
// ----------------------------------------------------------------------------
(function () {
  for (let i = 0, ilen = process.argv.length; i < ilen; i++) {
    if (process.argv[i] === '-o') {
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
        ArkimeConfig.setOverride('parliament.' + key, value);
      }
    } else if (process.argv[i] === '-n' || process.argv[i] === '--name') {
      internals.parliamentName = process.argv[++i];
    } else if (process.argv[i] === '--help') {
      console.log('parliament.js [<config options>]\n');
      console.log('Config Options:');
      console.log('  -c, --config                Parliament config file to use');
      console.log('  -n, --name <name>           Name of the Parliament for if you have multiple parliaments (defaults to "Parliament")');
      console.log('  -o <section>.<key>=<value>  Override the config file');
      console.log('  --debug                     Increase debug level, multiple are supported');
      console.log('  --insecure                  Disable certificate verification for https calls');

      process.exit(0);
    }
  }
}());

if (ArkimeConfig.regressionTests) {
  app.get('/regressionTests/updateParliament', function (req, res) {
    updateParliament();
    setTimeout(async function checkUpdateFinished () {
      if (internals.updateInProgress) {
        setTimeout(checkUpdateFinished, 500);
      } else {
        res.send('{}');
      }
    }, 500);
  });
  app.get('/regressionTests/savedIssues', async function (req, res) {
    const { data } = await Parliament.issues.find({ where: { parliament: Parliament.name } });
    res.json(data.map(h => h.doc));
  });
  app.get('/regressionTests/loadIssues', async function (req, res) {
    await loadIssues();
    res.send('{}');
  });
  app.post('/regressionTests/shutdown', function (req, res) {
    process.exit(0);
  });
}

// issues object! the working set, saved to the db once per poll and on every api change
let issues = [];
// id -> json of each issue as last saved to the db, so unchanged issues aren't rewritten
// and issues that went away get deleted
let savedIssues = new Map();

// save noPackets issues so that the time of issue can be compared to the
// noPacketsLength user setting (only issue alerts when the time the issue
// was encountered exceeds the noPacketsLength user setting)
// cluster id -> Map of node name -> first seen, only the nodes in the cluster's last stats response
const noPacketsMap = new Map();

// super secret
app.use(helmet.hidePoweredBy());
// the iframe setting, like viewer's: deny, sameorigin, allow or the origin allowed to frame it
let frameguard = helmet.frameguard({ action: 'deny' });
app.use((req, res, next) => frameguard ? frameguard(req, res, next) : next());
app.use(helmet.xssFilter());
app.use(helmet.hsts({
  maxAge: 31536000,
  includeSubDomains: true
}));
// calculate nonce
app.use((req, res, next) => {
  res.locals.nonce = Buffer.from(uuid()).toString('base64');
  next();
});

// set once config is loaded; drives both the CSP connect-src and the
// constants handed to the client
let updateCheck = { mode: 'off', url: '', origin: undefined };

// define csp headers
const cspDirectives = {
  defaultSrc: ["'self'"],
  // 'unsafe-inline' for vuetify/vue inline styles (also needed for hot module replacement in dev)
  styleSrc: ["'self'", "'unsafe-inline'"],
  // need unsafe-eval for vue full build: https://vuejs.org/guide/best-practices/security.html#potential-dangers
  scriptSrc: ["'self'", "'unsafe-eval'", (req, res) => `'nonce-${res.locals.nonce}'`],
  objectSrc: ["'none'"],
  frameAncestors: ["'none'"],
  imgSrc: ["'self'", 'data:']
  // connectSrc is only added when an update check origin is configured, see
  // below. Without it connect-src falls back to default-src 'self', so 'off'
  // means the browser can't reach the update host at all
};
let cspMiddleware = helmet.contentSecurityPolicy({ directives: cspDirectives });
const cspHeader = (process.env.NODE_ENV === 'development')
  ? (_req, _res, next) => { next(); }
  : (req, res, next) => cspMiddleware(req, res, next);

// resolve at config load, so a bad value warns at startup. helmet snapshots
// the directives when it is constructed, so rebuild the header too.
ArkimeConfig.loaded(() => {
  updateCheck = ArkimeUtil.updateCheckConfig(ArkimeConfig.get);
  if (updateCheck.origin) {
    cspDirectives.connectSrc = ["'self'", updateCheck.origin];
  }

  const iframe = ArkimeConfig.get('iframe', 'deny');
  const keyword = String(iframe).toLowerCase();
  if (keyword === 'deny' || keyword === 'none') {
    // the default
  } else if (keyword === 'allow') {
    frameguard = undefined;
    delete cspDirectives.frameAncestors;
  } else if (keyword === 'sameorigin' || keyword === 'self') {
    frameguard = helmet.frameguard({ action: 'sameorigin' });
    cspDirectives.frameAncestors = ["'self'"];
  } else if (/^[^\s;,'"]+$/.test(iframe)) {
    frameguard = helmet.frameguard({ action: 'allow-from', domain: iframe });
    cspDirectives.frameAncestors = [iframe];
  } else {
    console.log(`WARNING - iframe=${ArkimeUtil.sanitizeStr(iframe)} isn't deny, sameorigin, allow or a host that may frame it, using deny`);
  }
  try {
    cspMiddleware = helmet.contentSecurityPolicy({ directives: cspDirectives });
  } catch (err) {
    console.log(`WARNING - iframe=${ArkimeUtil.sanitizeStr(iframe)} isn't a valid frame-ancestors source, using deny`, err.message);
    frameguard = helmet.frameguard({ action: 'deny' });
    cspDirectives.frameAncestors = ["'none'"];
    cspMiddleware = helmet.contentSecurityPolicy({ directives: cspDirectives });
  }
});

function setCookie (req, res, next) {
  const cookieOptions = {
    path: '/',
    sameSite: 'Strict',
    overwrite: true
  };
  // make cookie secure on https
  if (ArkimeConfig.get('keyFile') && ArkimeConfig.get('certFile')) { cookieOptions.secure = true; }

  res.cookie( // send cookie for basic, non admin functions
    'PARLIAMENT-COOKIE',
    Auth.obj2cookie({
      date: Date.now(),
      pid: process.pid,
      userId: req.user.userId
    }, 'PARLIAMENT-COOKIE'),
    cookieOptions
  );

  return next();
}

function checkCookieToken (req, res, next) {
  if (!req.headers['x-parliament-cookie']) {
    return res.serverError(500, 'Missing token', 'api.viewer.missingToken');
  }

  const cookie = req.headers['x-parliament-cookie'];
  try {
    req.token = Auth.cookie2obj(cookie, 'PARLIAMENT-COOKIE');
  } catch (err) { // a page from before an upgrade or a salt change
    return res.serverError(500, 'Timeout - Please try reloading page and repeating the action', 'api.viewer.sessionTimeout');
  }
  const diff = Math.abs(Date.now() - req.token.date);
  if (diff > 2400000 || req.token.userId !== req.user.userId) {
    console.trace('bad token', req.token, diff, req.token.userId, req.user.userId);
    return res.serverError(500, 'Timeout - Please try reloading page and repeating the action', 'api.viewer.sessionTimeout');
  }

  return next();
}

// using fallthrough: false because there is no 404 endpoint (client router
// handles 404s) and sending index.html is confusing
app.use('/parliament/mdi-font', express.static(
  path.join(__dirname, '/../node_modules/@mdi/font'),
  { maxAge: dayMs, fallthrough: false }
), ArkimeUtil.missingResource);

// log requests
ArkimeUtil.logger(app);

// client static files
app.use(favicon(path.join(__dirname, '/favicon.ico')));
// using fallthrough: false because there is no 404 endpoint (client router
// handles 404s) and sending index.html is confusing
app.use('/mdi-font', express.static(
  path.join(__dirname, '/../node_modules/@mdi/font'),
  { maxAge: dayMs, fallthrough: false }
), ArkimeUtil.missingResource);
// PRODUCTION BUNDLE (created by vite) - includes bundled js, css, & assets!
app.use('/parliament/assets', express.static(
  path.join(__dirname, 'vueapp/dist/assets'),
  { maxAge: dayMs, fallthrough: true }
));
app.use(['/parliament/assets', '/logos'], express.static(
  path.join(__dirname, '../assets'),
  { maxAge: dayMs, fallthrough: false }
), ArkimeUtil.missingResource);
app.use('/public', express.static(
  path.join(__dirname, '/public'),
  { maxAge: dayMs, fallthrough: false }
), ArkimeUtil.missingResource);

// Set up auth, all APIs registered below will use passport
Auth.app(app);
app.use(cspHeader);

app.use(ArkimeUtil.jsonParser);
app.use(bp.urlencoded({ extended: true }));

// ----------------------------------------------------------------------------
// PARLIAMENT CLASS
// ----------------------------------------------------------------------------
class Parliament {
  static name;
  static #parliaments;
  static issues;
  static #cache = new LRUCache({ max: 1000, ttl: 1000 * 60 });

  static settingsDefault = {
    general: {
      noPackets: 0,
      noPacketsLength: 10,
      outOfDate: 30,
      esQueryTimeout: 5,
      removeIssuesAfter: 60,
      removeAcknowledgedAfter: 15,
      lowDiskSpace: 4,
      lowDiskSpaceType: 'percentage',
      lowDiskSpaceES: 15,
      lowDiskSpaceESType: 'percentage'
    }
  };

  // allowlist of general settings that can be set via apiUpdateSettings, so
  // clients can't write arbitrary keys into settings.general (mass assignment)
  static generalSettingKeys = new Set([
    'noPackets', 'noPacketsLength', 'outOfDate', 'esQueryTimeout',
    'removeIssuesAfter', 'removeAcknowledgedAfter', 'lowDiskSpace',
    'lowDiskSpaceType', 'lowDiskSpaceES', 'lowDiskSpaceESType',
    'hostname', 'wiseUrl', 'cont3xtUrl', 'includeUrl'
  ]);

  // [min, max, integer] for the number settings, the same ranges the settings page allows
  static #numberSettings = {
    noPackets: [-1, 100000, true],
    noPacketsLength: [1, 100000, true],
    outOfDate: [1, 3600, true],
    esQueryTimeout: [1, 60, true],
    removeIssuesAfter: [1, 10080, true],
    removeAcknowledgedAfter: [1, 10080, true],
    lowDiskSpace: [0, 100000, false],
    lowDiskSpaceES: [0, 100000, false]
  };

  static #parseNumberSetting (key, value) {
    const [min, max, integer] = Parliament.#numberSettings[key];
    return integer ? ArkimeUtil.parseInteger(value, min, max) : ArkimeUtil.parseNumber(value, min, max);
  }

  static async initialize (options) {
    Parliament.name = options.name;

    const conn = User.dbConnect(options.prefix);

    // Names match the layouts each backend used before collections
    Parliament.#parliaments = conn.collection('parliament', {
      sqlite: { idColumn: 'name' }
    });

    const esSettings = { number_of_shards: 1, number_of_replicas: 0, auto_expand_replicas: '0-2' };
    Parliament.issues = conn.collection('parliament_issues', {
      fields: {
        parliament: { type: 'keyword', indexed: true },
        // a message for esDown and a number for the rest, keyword takes both
        value: 'keyword'
      },
      // parliament_issues is the alias, so db.pl backs it up and restores it
      es: { create: { version: 'v70', settings: esSettings, mappings: { dynamic: false } } }
    });
    await Parliament.issues.init();
  }

  // DB INTERACTIONS ---------------------------------------------------------
  static async getParliament () {
    const parliament = await Parliament.#parliaments.get(Parliament.name);

    if (parliament) {
      Parliament.#cache.set('parliament', parliament);
    }

    return parliament;
  }

  static async createParliament (parliament) {
    return Parliament.#parliaments.put(Parliament.name, parliament, { createOnly: true });
  }

  static async setParliament (parliament) {
    try {
      await Parliament.#parliaments.put(Parliament.name, parliament);
      Parliament.#cache.set('parliament', parliament);
    } catch (err) {
      if (ArkimeConfig.debug) {
        console.log('Error setting parliament', err);
      }
      throw err;
    }
  }

  // APIS --------------------------------------------------------------------
  /**
   * The Parliament configuration containing all the settings, groups, and clusters.
   * @typedef Parliament
   * @type {object}
   * @property {string} name - The name of the Parliament.
   * @property {ParliamentSettings} settings - The settings for Parliament.
   * @property {Array.<ArkimeGroup>} groups - The groups for Parliament.
   */

  /**
   * The Parliament settings.
   * @typedef ParliamentSettings
   * @type {object}
   * @property {number} noPackets - The minimum number of packets that the capture node must receive. If the capture node is not receiving enough packets, a Low Packets issue is added to the cluster. You can set this value to -1 to ignore this issue altogether.
   * @property {number} noPacketsLength - The time range for how long the no packets issue must persist before adding an issue to the cluster. The default for this setting is 0 packets for 10 seconds.
   * @property {number} outOfDate - How behind a node's cluster's timestamp can be from the current time. If the timestamp exceeds this time setting, an Out Of Date issue is added to the cluster. The default for this setting is 30 seconds.
   * @property {number} esQueryTimeout - The maximum Elasticsearch status query duration. If the query exceeds this time setting, an ES Down issue is added to the cluster. The default for this setting is 5 seconds.
   * @property {number} removeIssuesAfter - When an issue is removed if it has not occurred again. The issue is removed from the cluster after this time expires as long as the issue has not occurred again. The default for this setting is 60 minutes.
   * @property {number} removeAcknowledgedAfter - When an acknowledged issue is removed. The issue is removed from the cluster after this time expires (so you don't have to remove issues manually with the trashcan button). The default for this setting is 15 minutes.
   * @property {number} lowDiskSpace - The free disk space threshold value for capture nodes. The default for this setting is 4.
   * @property {string} lowDiskSpaceType - The type of threshold for capture node low disk space: 'percentage' or 'gb'. If 'percentage', alerts when free space percentage is at or below the threshold. If 'gb', alerts when free space in GB is at or below the threshold. The default is 'percentage'.
   * @property {number} lowDiskSpaceES - The free disk space threshold value for ES nodes. The default for this setting is 15.
   * @property {string} lowDiskSpaceESType - The type of threshold for ES node low disk space: 'percentage' or 'gb'. If 'percentage', alerts when free space percentage is at or below the threshold. If 'gb', alerts when free space in GB is at or below the threshold. The default is 'percentage'.
   * @property {string} hostname - The hostname of the Parliament instance. Configure the Parliament's hostname to add a link to the Parliament Dashboard to every alert.
   */

  /**
   * The Groups within your Parliament
   * @typedef ArkimeGroup
   * @type {object}
   * @property {string} title - The title of the Group.
   * @property {string} description - The description of the Group.
   * @property {Array.<ArkimeClusters>} clusters - The clusters in the Group.
   */

  /**
   * The Clusters within your Parliament
   * @typedef ArkimeCluster
   * @type {object}
   * @property {string} title - The title of the Cluster.
   * @property {string} description - The description of the Cluster.
   * @property {string} url - The url users open in their browser to reach the Cluster, used for links in the UI.
   * @property {string} localUrl - The url Parliament itself uses to get health/stats directly from the viewer, without a reverse proxy in the middle. Defaults to url if empty.
   * @property {string} type - The type of the Cluster.
   * @property {string} id - The unique ID of the Cluster.
   * @property {string} hideDeltaBPS - Whether to hide the delta bits per second of the Cluster.
   * @property {string} hideDeltaTDPS - Whether to hide the delta packet drops per second of the Cluster.
   * @property {string} hideMonitoring - Whether to hide number of sessions being recorded of the Cluster.
   * @property {string} hideArkimeNodes - Whether to hide the number of Arkime nodes of the Cluster.
   * @property {string} hideDataNodes - Whether to hide the number of data nodes of the Cluster.
   * @property {string} hideTotalNodes - Whether to hide the number of total nodes of the Cluster.
   */

  /**
   * GET - /api/parliament
   *
   * Retrieves a parliament by id (name).
   * @name /parliament
   * @returns {Parliament} parliament - The requested parliament
   */
  static async apiGetParliament (req, res) {
    try {
      const parliament = await Parliament.getParliament();

      const parliamentClone = JSON.parse(JSON.stringify(parliament));

      // localUrl is the admin only polling url, it can hold credentials
      if (!req.user?.hasRole('parliamentAdmin')) {
        for (const group of parliamentClone.groups ?? []) {
          for (const cluster of group.clusters ?? []) { delete cluster.localUrl; }
        }
      }

      return res.json(parliamentClone);
    } catch (err) {
      if (ArkimeConfig.debug) {
        console.log('Error fetching parliament', err);
      }
      return res.serverError(500, 'Error fetching parliament', 'api.parliament.fetchFailed');
    }
  }

  /**
   * PUT - /api/parliament/settings
   *
   * Updates the parliament settings. Requires parliamentAdmin role.
   * @name /parliament/settings
   * @returns {boolean} success - Whether the operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async apiUpdateSettings (req, res, next) {
    if (!req.body.settings?.general) {
      return res.serverError(422, 'You must provide the settings to update.', 'api.parliament.settingsMissing');
    }

    try {
      const parliament = await Parliament.getParliament();

      // save general settings
      for (const s in req.body.settings.general) {
        // ignore any keys that aren't known general settings
        if (!Parliament.generalSettingKeys.has(s)) { continue; }

        let setting = req.body.settings.general[s];

        if (s === 'hostname') { // hostname must be a string
          if (!ArkimeUtil.isString(setting)) {
            return res.serverError(422, 'hostname must be a string.', 'api.parliament.fieldMustBeString', { field: 'hostname' });
          }
        } else if (s === 'wiseUrl' || s === 'cont3xtUrl') { // urls must be strings or empty
          if (setting && !ArkimeUtil.isString(setting)) {
            return res.serverError(422, `${s} must be a string.`, 'api.parliament.fieldMustBeString', { field: s });
          }
        } else if (s === 'lowDiskSpaceType' || s === 'lowDiskSpaceESType') { // low disk space type must be 'percentage' or 'gb'
          if (setting !== 'percentage' && setting !== 'gb') {
            return res.serverError(422, `${s} must be either "percentage" or "gb".`, 'api.parliament.fieldPercentOrGb', { field: s });
          }
        } else if (s === 'includeUrl') { // include url must be a bool
          if (typeof setting !== 'boolean') {
            return res.serverError(422, 'includeUrl must be a boolean.', 'api.parliament.fieldMustBeBoolean', { field: 'includeUrl' });
          }
        } else { // all other settings are numbers
          setting = Parliament.#parseNumberSetting(s, setting);
          if (setting === undefined) {
            const [min, max] = Parliament.#numberSettings[s];
            return res.serverError(422, `${s} must be a number from ${min} to ${max}.`, 'api.parliament.fieldNumberRange', { field: s, min, max });
          }
        }

        parliament.settings.general[s] = setting;
      }

      await Parliament.setParliament(parliament);
      res.json({ success: true, text: 'Successfully updated settings.', i18n: 'api.parliament.settingsUpdated' });
    } catch (e) {
      if (ArkimeConfig.debug) {
        console.log('Error updating settings', e);
      }
      res.serverError(500, 'Unable to update settings.', 'api.parliament.settingsUpdateFailed');
    }
  }

  /**
   * PUT - /api/settings/restoreDefaults
   *
   * Restores the default settings. Requires parliamentAdmin role.
   * @name /settings/restoreDefaults
   * @returns {boolean} success - Whether the operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */

  static async apiRestoreDefaultSettings (req, res, next) {
    try {
      const parliament = await Parliament.getParliament();

      parliament.settings = Parliament.settingsDefault;

      await Parliament.setParliament(parliament);
      res.json({ success: true, text: 'Successfully restored default settings.', i18n: 'api.parliament.settingsRestored', settings: parliament.settings });
    } catch (e) {
      if (ArkimeConfig.debug) {
        console.log('Error restoring default settings', e);
      }
      res.serverError(500, 'Unable to restore default settings.', 'api.parliament.settingsRestoreFailed');
    }
  }

  /**
   * PUT - /api/parliament
   *
   * Updates a parliament's order of groups/clusters. Requires parliamentAdmin role.
   * @name /parliament
   * @returns {boolean} success - Whether the operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   * @returns {Parliament} parliament - The updated parliament.
   */
  static async apiUpdateParliamentOrder (req, res) {
    try {
      const parliament = await Parliament.getParliament();

      if (isNaN(req.body.oldIdx) || isNaN(req.body.newIdx)) {
        return res.serverError(500, 'Error updating parliament order. Need old and new indexes!', 'api.parliament.orderNeedIndexes');
      }

      if (req.body.newGroupId) { // we're rearranging clusters
        if (!ArkimeUtil.isString(req.body.newGroupId) || !ArkimeUtil.isString(req.body.oldGroupId)) {
          return res.serverError(422, 'Error updating parliament order. Old and new group ids must be strings!', 'api.parliament.orderGroupIdsStrings');
        }

        const newGroup = parliament.groups.filter(group => group.id === req.body.newGroupId);
        if (!newGroup.length) { return res.serverError(500, `Error updating parliament order. Can't find group to place cluster.`, 'api.parliament.orderNoGroupToPlace'); }

        const oldGroup = parliament.groups.filter(group => group.id === req.body.oldGroupId);
        if (!oldGroup.length) { return res.serverError(500, `Error updating parliament order. Can't find group to move cluster from.`, 'api.parliament.orderNoGroupFrom'); }

        const cluster = oldGroup[0].clusters[req.body.oldIdx];
        if (!cluster) { return res.serverError(500, `Error updating parliament order. Can't find cluster to move.`, 'api.parliament.orderNoCluster'); }

        oldGroup[0].clusters.splice(req.body.oldIdx, 1);
        newGroup[0].clusters.splice(req.body.newIdx, 0, cluster);
      } else { // we're rearranging groups
        const group = parliament.groups[req.body.oldIdx];
        if (!group) {
          return res.serverError(500, `Error updating parliament order. Can't find group to move.`, 'api.parliament.orderNoGroup');
        }
        parliament.groups.splice(req.body.oldIdx, 1);
        parliament.groups.splice(req.body.newIdx, 0, group);
      }

      await Parliament.setParliament(parliament);
      return res.json({ success: true, text: 'Parliament updated successfully', i18n: 'api.parliament.updated' });
    } catch (err) {
      if (ArkimeConfig.debug) {
        console.log('Error updating parliament', err);
      }
      return res.serverError(500, 'Error updating parliament', 'api.parliament.updateFailed');
    }
  }

  /**
   * POST - /api/groups
   *
   * Creates a new group in the parliament. Requires parliamentAdmin role.
   * @name /groups
   * @returns {boolean} success - Whether the operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   * @returns {Group} group - The new group including its unique id (if successful).
   */
  static async apiCreateGroup (req, res, next) {
    if (!ArkimeUtil.isString(req.body.title)) {
      return res.serverError(422, 'A group must have a title', 'api.parliament.groupNeedsTitle');
    }
    if (!req.body.title.isWellFormed()) {
      return res.serverError(422, 'A group title can\'t have invalid unicode.', 'api.parliament.groupTitleUnicode');
    }

    if (req.body.description && !ArkimeUtil.isString(req.body.description)) {
      return res.serverError(422, 'A group must have a string description.', 'api.parliament.groupDescriptionString');
    }

    const newGroup = { title: req.body.title, description: req.body.description, id: uuid(), clusters: [] };

    try {
      const parliament = await Parliament.getParliament();
      parliament.groups.push(newGroup);

      await Parliament.setParliament(parliament);
      res.json({ success: true, group: newGroup, text: 'Successfully added new group.', i18n: 'api.parliament.groupAdded' });
    } catch (e) {
      if (ArkimeConfig.debug) {
        console.log('Error adding new group', e);
      }
      res.serverError(500, 'Unable to add new group.', 'api.parliament.groupAddFailed');
    }
  }

  /**
   * DELETE - /api/groups/:id
   *
   * Deletes a group from the parliament. Requires parliamentAdmin role.
   * @name /groups/:id
   * @param {string} id - The id of the group to delete.
   * @returns {boolean} success - Whether the operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async apiDeleteGroup (req, res, next) {
    try {
      const parliament = await Parliament.getParliament();

      let index = 0;
      let foundGroup = false;
      for (const group of parliament.groups) {
        if (group.id === req.params.id) {
          parliament.groups.splice(index, 1);
          foundGroup = true;
          break;
        }
        ++index;
      }

      if (!foundGroup) {
        return res.serverError(500, 'Unable to find group to delete.', 'api.parliament.groupDeleteNotFound');
      }

      await Parliament.setParliament(parliament);
      res.json({ success: true, text: 'Successfully removed group.', i18n: 'api.parliament.groupRemoved' });
    } catch (e) {
      if (ArkimeConfig.debug) {
        console.log('Error removing group', e);
      }
      res.serverError(500, 'Unable to remove group.', 'api.parliament.groupRemoveFailed');
    }
  }

  /**
   * PUT - /api/groups/:id
   *
   * Updates a group in the parliament. Requires parliamentAdmin role.
   * @name /groups/:id
   * @param {string} id - The id of the group to update.
   * @param {Group} group - The updated group.
   * @returns {boolean} success - Whether the operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */

  static async apiUpdateGroup (req, res, next) {
    if (!ArkimeUtil.isString(req.body.title)) {
      return res.serverError(422, 'A group must have a title.', 'api.parliament.groupNeedsTitle');
    }

    if (req.body.description && !ArkimeUtil.isString(req.body.description)) {
      return res.serverError(422, 'A group must have a string description.', 'api.parliament.groupDescriptionString');
    }

    try {
      const parliament = await Parliament.getParliament();

      let foundGroup = false;
      for (const group of parliament.groups) {
        if (group.id === req.params.id) {
          // only a changed title is checked, one saved before the check can still be edited
          if (req.body.title !== group.title && !req.body.title.isWellFormed()) {
            return res.serverError(422, 'A group title can\'t have invalid unicode.', 'api.parliament.groupTitleUnicode');
          }
          group.title = req.body.title;
          group.description = req.body.description;
          foundGroup = true;
          break;
        }
      }

      if (!foundGroup) {
        return res.serverError(500, 'Unable to find group to edit.', 'api.parliament.groupEditNotFound');
      }

      await Parliament.setParliament(parliament);
      res.json({ success: true, text: 'Successfully updated the group.', i18n: 'api.parliament.groupUpdated' });
    } catch (e) {
      if (ArkimeConfig.debug) {
        console.log('Error updating group', e);
      }
      res.serverError(500, 'Unable to update group.', 'api.parliament.groupUpdateFailed');
    }
  }

  /**
   * POST /api/groups/:id/clusters
   *
   * Creates a new cluster in the group. Requires parliamentAdmin role.
   * @name /groups/:id/clusters
   * @param {string} id - The id of the group to add the cluster to.
   * @param {Cluster} cluster - The cluster to add to the group.
   * @returns {boolean} success - Whether the operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   * @returns {Cluster} cluster - The new cluster including its unique id (if successful).
   */
  static async apiCreateCluster (req, res, next) {
    if (!ArkimeUtil.isString(req.body.title)) {
      return res.serverError(422, 'A cluster must have a title.', 'api.parliament.clusterNeedsTitle');
    }
    if (!req.body.title.isWellFormed()) {
      return res.serverError(422, 'A cluster title can\'t have invalid unicode.', 'api.parliament.clusterTitleUnicode');
    }

    if (!ArkimeUtil.isString(req.body.url) || !(req.body.url.startsWith('http') || req.body.url.startsWith('/')) || req.body.url.startsWith('//')) {
      return res.serverError(422, 'A cluster must have a url that starts with http or / (and not //).', 'api.parliament.clusterUrl');
    }

    if (req.body.description && !ArkimeUtil.isString(req.body.description)) {
      return res.serverError(422, 'A cluster must have a string description.', 'api.parliament.clusterDescriptionString');
    }

    if (req.body.localUrl && !ArkimeUtil.isString(req.body.localUrl)) {
      return res.serverError(422, 'A cluster must have a string localUrl.', 'api.parliament.clusterLocalUrlString');
    }

    if (req.body.localUrl && (!(req.body.localUrl.startsWith('http') || req.body.localUrl.startsWith('/')) || req.body.localUrl.startsWith('//'))) {
      return res.serverError(422, 'A cluster localUrl must start with http or / (and not //).', 'api.parliament.clusterLocalUrl');
    }

    if (req.body.type && !ArkimeUtil.isString(req.body.type)) {
      return res.serverError(422, 'A cluster must have a string type.', 'api.parliament.clusterTypeString');
    }

    const newCluster = {
      title: req.body.title,
      description: req.body.description,
      url: req.body.url,
      localUrl: req.body.localUrl,
      id: uuid(),
      type: req.body.type,
      hideDeltaBPS: false,
      hideDeltaTDPS: false,
      hideMonitoring: false,
      hideArkimeNodes: false,
      hideDataNodes: false,
      hideTotalNodes: false
    };

    try {
      const parliament = await Parliament.getParliament();

      let foundGroup = false;
      for (const group of parliament.groups) {
        if (group.id === req.params.id) {
          group.clusters.push(newCluster);
          foundGroup = true;
          break;
        }
      }

      if (!foundGroup) {
        return res.serverError(500, 'Unable to find group to place cluster.', 'api.parliament.clusterNoGroup');
      }

      await Parliament.setParliament(parliament);
      res.json({ success: true, cluster: newCluster, text: 'Successfully added the cluster.', i18n: 'api.parliament.clusterAdded' });
    } catch (e) {
      if (ArkimeConfig.debug) {
        console.log('Error creating cluster', e);
      }
      res.serverError(500, 'Unable to create cluster.', 'api.parliament.clusterCreateFailed');
    }
  }

  /**
   * DELETE - /api/groups/:id/clusters/:clusterId
   *
   * Deletes a cluster from the group. Requires parliamentAdmin role.
   * @name /groups/:id/clusters/:clusterId
   * @param {string} id - The id of the group to delete the cluster from.
   * @param {string} clusterId - The id of the cluster to delete.
   * @returns {boolean} success - Whether the operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async apiDeleteCluster (req, res, next) {
    try {
      const parliament = await Parliament.getParliament();

      let clusterIndex = 0;
      let foundCluster = false;
      for (const group of parliament.groups) {
        if (group.id === req.params.groupId) {
          for (const cluster of group.clusters) {
            if (cluster.id === req.params.clusterId) {
              group.clusters.splice(clusterIndex, 1);
              foundCluster = true;
              break;
            }
            ++clusterIndex;
          }
        }
      }

      if (!foundCluster) {
        return res.serverError(500, 'Unable to find cluster to delete.', 'api.parliament.clusterDeleteNotFound');
      }

      await Parliament.setParliament(parliament);
      res.json({ success: true, text: 'Successfully removed the cluster.', i18n: 'api.parliament.clusterRemoved' });
    } catch (e) {
      if (ArkimeConfig.debug) {
        console.log('Error removing cluster', e);
      }
      res.serverError(500, 'Unable to remove cluster.', 'api.parliament.clusterRemoveFailed');
    }
  }

  /**
   * POST - /api/clusters/test
   *
   * Tests that Parliament can get health and stats from a cluster, without saving it. Requires parliamentAdmin role.
   * @name /clusters/test
   * @param {string} url - The url of the cluster, tested when there is no localUrl.
   * @param {string} localUrl - The localUrl of the cluster.
   * @param {string} type - The type of the cluster, stats aren't tested for a multiviewer.
   * @returns {boolean} success - Whether Parliament can poll the cluster.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async apiTestCluster (req, res) {
    const { url, localUrl, type } = req.body;

    if (localUrl && !ArkimeUtil.isString(localUrl)) {
      return res.serverError(422, 'A cluster must have a string localUrl.', 'api.parliament.clusterLocalUrlString');
    }

    if (localUrl && (!(localUrl.startsWith('http') || localUrl.startsWith('/')) || localUrl.startsWith('//'))) {
      return res.serverError(422, 'A cluster localUrl must start with http or / (and not //).', 'api.parliament.clusterLocalUrl');
    }

    if (!localUrl && (!ArkimeUtil.isString(url) || !(url.startsWith('http') || url.startsWith('/')) || url.startsWith('//'))) {
      return res.serverError(422, 'A cluster must have a url that starts with http or / (and not //).', 'api.parliament.clusterUrl');
    }

    // a browser resolves these against the page, a server has nothing to resolve them against
    if ((localUrl || url).startsWith('/')) {
      return res.serverError(422, 'Parliament can\'t connect to a URL that starts with /, set a Local URL that starts with http.', 'api.parliament.clusterTestRelative');
    }

    const timeout = Parliament.getGeneralSetting('esQueryTimeout') * 1000;
    const poll = (endpoint) => axios(pollOptions({ url, localUrl }, endpoint, timeout));

    try {
      const [health, stats] = await Promise.all([
        poll('eshealth.json'),
        type === 'multiviewer' ? undefined : poll('api/parliament')
      ]);

      if (stats?.data?.bsqErr) {
        const error = remoteError(stats.data.bsqErr);
        return res.serverError(500, `The viewer answered with an error: ${error}`, 'api.parliament.clusterTestViewerError', { error });
      }

      // such as a login page
      const dbStatus = remoteString(health.data?.status, 32);
      if (!dbStatus || (stats && !Array.isArray(stats.data?.data))) {
        return res.serverError(500, 'Something answered, but it isn\'t an Arkime viewer. It may be a login page or reverse proxy.', 'api.parliament.clusterTestNotViewer');
      }

      return res.json({
        success: true,
        text: `Parliament can get health and stats from the viewer. Database status: ${dbStatus}`,
        i18n: 'api.parliament.clusterTestOk',
        i18nParams: { status: dbStatus }
      });
    } catch (err) {
      const httpStatus = err.response?.status;
      if (httpStatus >= 300 && httpStatus < 400) {
        return res.serverError(500, `Redirected (HTTP ${httpStatus}), Parliament doesn't follow redirects. A reverse proxy or login page may be in the way, use a Local URL that goes directly to the viewer.`, 'api.parliament.clusterTestRedirect', { status: httpStatus });
      }
      const error = pollErrorMessage(err, timeout);
      return res.serverError(500, `Parliament can't connect: ${error}`, 'api.parliament.clusterTestFailed', { error });
    }
  }

  /**
   * PUT - /api/groups/:groupId/clusters/:clusterId
   *
   * Updates a cluster in the group. Requires parliamentAdmin role.
   * @name /groups/:groupId/clusters/:clusterId
   * @param {string} groupId - The id of the group to update the cluster in.
   * @param {string} clusterId - The id of the cluster to update.
   * @param {Cluster} cluster - The updated cluster.
   * @returns {boolean} success - Whether the operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async apiUpdateCluster (req, res, next) {
    if (!ArkimeUtil.isString(req.body.title)) {
      return res.serverError(422, 'A cluster must have a title.', 'api.parliament.clusterNeedsTitle');
    }

    if (!ArkimeUtil.isString(req.body.url) || !(req.body.url.startsWith('http') || req.body.url.startsWith('/')) || req.body.url.startsWith('//')) {
      return res.serverError(422, 'A cluster must have a url that starts with http or / (and not //).', 'api.parliament.clusterUrl');
    }

    if (req.body.description && !ArkimeUtil.isString(req.body.description)) {
      return res.serverError(422, 'A cluster must have a string description.', 'api.parliament.clusterDescriptionString');
    }

    if (req.body.localUrl && !ArkimeUtil.isString(req.body.localUrl)) {
      return res.serverError(422, 'A cluster must have a string localUrl.', 'api.parliament.clusterLocalUrlString');
    }

    if (req.body.localUrl && (!(req.body.localUrl.startsWith('http') || req.body.localUrl.startsWith('/')) || req.body.localUrl.startsWith('//'))) {
      return res.serverError(422, 'A cluster localUrl must start with http or / (and not //).', 'api.parliament.clusterLocalUrl');
    }

    if (req.body.type && !ArkimeUtil.isString(req.body.type)) {
      return res.serverError(422, 'A cluster must have a string type.', 'api.parliament.clusterTypeString');
    }

    try {
      const parliament = await Parliament.getParliament();

      let foundCluster = false;
      for (const group of parliament.groups) {
        if (group.id === req.params.groupId) {
          for (const cluster of group.clusters) {
            if (cluster.id === req.params.clusterId) {
              if (req.body.title !== cluster.title && !req.body.title.isWellFormed()) {
                return res.serverError(422, 'A cluster title can\'t have invalid unicode.', 'api.parliament.clusterTitleUnicode');
              }
              cluster.url = req.body.url;
              cluster.title = req.body.title;
              cluster.localUrl = req.body.localUrl;
              cluster.description = req.body.description;
              cluster.hideDeltaBPS = typeof req.body.hideDeltaBPS === 'boolean' ? req.body.hideDeltaBPS : undefined;
              cluster.hideDataNodes = typeof req.body.hideDataNodes === 'boolean' ? req.body.hideDataNodes : undefined;
              cluster.hideDeltaTDPS = typeof req.body.hideDeltaTDPS === 'boolean' ? req.body.hideDeltaTDPS : undefined;
              cluster.hideTotalNodes = typeof req.body.hideTotalNodes === 'boolean' ? req.body.hideTotalNodes : undefined;
              cluster.hideMonitoring = typeof req.body.hideMonitoring === 'boolean' ? req.body.hideMonitoring : undefined;
              cluster.hideArkimeNodes = typeof req.body.hideArkimeNodes === 'boolean' ? req.body.hideArkimeNodes : undefined;
              cluster.type = req.body.type;

              foundCluster = true;
              break;
            }
          }
        }
      }

      if (!foundCluster) {
        return res.serverError(500, 'Unable to find cluster to update.', 'api.parliament.clusterUpdateNotFound');
      }

      await Parliament.setParliament(parliament);
      res.json({ success: true, text: 'Successfully updated the cluster.', i18n: 'api.parliament.clusterUpdated' });
    } catch (e) {
      if (ArkimeConfig.debug) {
        console.log('Error updating cluster', e);
      }
      res.serverError(500, 'Unable to update cluster.', 'api.parliament.clusterUpdateFailed');
    }
  }

  // HELPERS -----------------------------------------------------------------
  /**
   * Retrieves a general setting from the parliament
   * Caches it for 1 minute
   * @param {string} type - The type of setting to retrieve.
   */
  static getGeneralSetting (type) {
    const value = Parliament.#cache.get('parliament')?.settings?.general[type];
    // a bad number saved before the checks, such as a negative timeout, gets the default
    if (Object.hasOwn(Parliament.#numberSettings, type) && Parliament.#parseNumberSetting(type, value) === undefined) {
      return Parliament.settingsDefault.general[type];
    }
    return value ?? Parliament.settingsDefault.general[type];
  }
}

// ----------------------------------------------------------------------------
// MIDDLEWARE
// ----------------------------------------------------------------------------
app.use((req, res, next) => {
  res.serverError = ArkimeUtil.serverError;
  return next();
});

function isUser (req, res, next) {
  if (req.user.hasRole('parliamentUser')) {
    return next();
  }

  req.user.logRoleFailure('parliamentUser');
  res.status(403).json({
    success: false,
    text: 'Permission Denied: Not a Parliament user',
    i18n: 'api.parliament.notUser'
  });
}

function isAdmin (req, res, next) {
  if (req.user.hasRole('parliamentAdmin')) {
    return next();
  }

  req.user.logRoleFailure('parliamentAdmin');
  res.status(403).json({
    success: false,
    text: 'Permission Denied: Not a Parliament admin',
    i18n: 'api.parliament.notAdmin'
  });
}

// ----------------------------------------------------------------------------
// HELPERS
// ----------------------------------------------------------------------------
// list of alerts that will be sent at every 10 seconds
let alerts = [];
// sent 250ms apart, so more would push the next cycle's alerts back
const MAX_ALERTS = 1000;
// more alerts than this for one cluster and notifier in a cycle become one summary alert
const MAX_CLUSTER_ALERTS = 20;
// sends alerts in the alerts list
async function sendAlerts () {
  const hostname = Parliament.getGeneralSetting('hostname');
  const toSend = alerts;
  alerts = [];
  const promise = new Promise((resolve, reject) => {
    for (let index = 0, len = toSend.length; index < len; index++) {
      (function (i) {
        // timeout so that alerts are alerted in order
        setTimeout(() => {
          const alertToSend = toSend[i];
          try {
            const links = [];
            if (Parliament.getGeneralSetting('includeUrl')) {
              links.push({
                text: 'Parliament Dashboard',
                url: `${hostname}?searchTerm=${encodeURIComponent(String(alertToSend.cluster).toWellFormed())}`
              });
            }
            // the config holds the notifier's secrets
            if (ArkimeConfig.debug > 1) {
              console.log('Sending alert:', alertToSend.message, JSON.stringify(alertToSend.config, null, 2));
            } else if (ArkimeConfig.debug) {
              console.log('Sending alert:', alertToSend.message, 'with', ArkimeUtil.sanitizeLine(alertToSend.name));
            }
            alertToSend.notifier.sendAlert(alertToSend.config, alertToSend.message, links);
          } catch (err) {
            console.log('ERROR - sending alert with', ArkimeUtil.sanitizeLine(alertToSend.name), err.message ?? err);
          } finally {
            if (i === len - 1) { resolve(); }
          }
        }, 250 * i);
      })(index);
    }
  });

  await promise;
}

// sorts the list of alerts by cluster title then sends them
// assumes that the alert message starts with the cluster title
function processAlerts () {
  internals.clusterAlerts.clear();
  internals.notifiers = undefined;
  if (internals.deferredAlerts) {
    console.log(`WARNING - ${internals.deferredAlerts} alerts wait for the next poll, more than ${MAX_ALERTS} were queued`);
    internals.deferredAlerts = 0;
  }

  if (alerts && alerts.length) {
    alerts.sort((a, b) => {
      return a.message.localeCompare(b.message);
    });

    sendAlerts();
  }
}

// The display strings come from the type and values, so only those are saved and the strings can be localized
const ISSUE_STRINGS = ['text', 'title', 'severity', 'message'];
function addIssueStrings (issue) {
  const issueType = issueTypes[issue.type];
  issue.text = issueType.text;
  issue.title = issueType.name;
  issue.severity = issueType.severity;
  issue.message = formatIssueMessage(issue);
  return issue;
}

function formatIssueMessage (issue) {
  let message = '';

  if (issue.node) { message += `${issue.node} `; }

  message += `${issue.text}`;

  if (issue.value !== undefined) {
    let value = ': ';

    if (issue.type === 'esDropped') {
      value += ArkimeUtil.commaString(issue.value);
    } else if (issue.type === 'outOfDate') {
      value += new Date(issue.value);
    } else if (issue.type === 'lowDiskSpace' || issue.type === 'lowDiskSpaceES') {
      const freeSpaceGB = ((issue.freeSpaceM || 0) / 1000).toFixed(2);
      const percentValue = (typeof issue.value === 'number' && !isNaN(issue.value)) ? issue.value.toFixed(1) : 'N/A';
      if (issue.thresholdType === 'gb') {
        value += `${freeSpaceGB} GB free (${percentValue}%)`;
      } else {
        value += `${percentValue}% (${freeSpaceGB} GB free)`;
      }
    } else {
      value += issue.value;
    }

    message += `${value}`;
  }

  return message;
}

function getNotifiers () {
  internals.notifiers ??= Notifier.searchNotifiers({ all: true }).catch((err) => {
    internals.notifiers = undefined;
    throw err;
  });
  return internals.notifiers;
}

async function buildAlert (cluster, issue) {
  const notifiers = await getNotifiers();

  // if there are no notifiers set, skip everything, there's nowhere to alert
  if (notifiers.length === 0) {
    issue.alerted = undefined;
    return;
  }

  // checked once, so an issue goes to all of its notifiers or waits for all of them
  const full = alerts.length >= MAX_ALERTS;

  // escape the whole composed message: the cluster title, the remote node
  // name, and any error values come from monitored clusters and must not be
  // able to inject markup into notifier channels (email, etc.)
  const message = ArkimeUtil.safeStr(`${cluster.title} - ${issue.message}`);

  for (const setNotifier of notifiers) {

    // keep looking for notifiers if the notifier is off
    if (!setNotifier || !setNotifier.on) { continue; }

    // quit before sending the alert if the alert is off
    if (!setNotifier.alerts[issue.type]) { continue; }

    const config = {};
    // older notifiers may have a mixed case type
    const notifierDef = Notifier.notifierTypes[setNotifier.type?.toLowerCase()];
    if (!notifierDef) {
      console.log(`Unknown notifier type ${ArkimeUtil.sanitizeStr(setNotifier.type)} for ${ArkimeUtil.sanitizeStr(setNotifier.name)}`);
      continue;
    }

    let usable = true;
    for (const f in notifierDef.fields) {
      const fieldDef = notifierDef.fields[f];
      const field = setNotifier.fields.find(fd => fieldDef.name === fd.name);
      if (!field || (fieldDef.required && !field.value)) {
        // a notifier without a required field can't send, an optional one is just left out
        if (fieldDef.required) {
          console.log(`Missing the ${fieldDef.name} field for ${ArkimeUtil.sanitizeLine(setNotifier.name)} alerting. Add it on the settings page.`);
          usable = false;
          break;
        }
        continue;
      }
      config[fieldDef.name] = field.value;
    }
    if (!usable) { continue; }

    // past a notifier's limit for a cluster this cycle it gets one summary, then the node issues are
    // only on the dashboard. Cluster wide issues, like ES down, are one of each so always sent.
    const counted = issue.node !== undefined;
    const budgetKey = `${cluster.id}\t${setNotifier.id}`;
    const sent = counted ? internals.clusterAlerts.get(budgetKey) ?? 0 : 0;
    if (sent > MAX_CLUSTER_ALERTS) { continue; }

    // a full queue leaves an issue a notifier wants unalerted, so the next poll tries again
    if (full) {
      issue.alerted = undefined;
      internals.deferredAlerts++;
      return;
    }
    if (counted) { internals.clusterAlerts.set(budgetKey, sent + 1); }

    alerts.push({
      config,
      message: sent === MAX_CLUSTER_ALERTS
        ? ArkimeUtil.safeStr(`${cluster.title} - more than ${MAX_CLUSTER_ALERTS} new issues, see the Parliament dashboard`)
        : message,
      notifier: notifierDef,
      name: setNotifier.name,
      cluster: cluster.title
    });
  }
}

// A request's issues, found with one pass over all the issues
const MAX_REQUEST_ISSUES = 10000;
function issueKey (clusterId, type, node) {
  return JSON.stringify([clusterId, type, node]);
}
function findIssues (reqIssues) {
  const index = new Map();
  for (const issue of issues) {
    const key = issueKey(issue.clusterId, issue.type, issue.node);
    if (!index.has(key)) { index.set(key, issue); }
  }
  return reqIssues.map(i => index.get(issueKey(i?.clusterId, i?.type, i?.node)));
}

// Initializes the parliament, creating it in the DB if it doesn't exist
async function initializeParliament () {
  await User.checkSchemaVersion(MIN_DB_VERSION);
  Notifier.initialize({
    issueTypes,
    prefix: ArkimeConfig.usersPrefix()
  });

  ViewConfig.initialize({ appAdminRole: 'parliamentAdmin' });
  Banner.initialize({ app: 'parliament', prefix: ArkimeConfig.usersPrefix() });

  await Parliament.initialize({
    name: internals.parliamentName,
    prefix: ArkimeConfig.usersPrefix()
  });

  let existing;
  try {
    existing = await Parliament.getParliament();
  } catch (err) {
    console.error('ERROR - Error fetching Parliament', err);
    return;
  }

  if (!existing) {
    // pre Arkime 5 parliaments lived in the file, they must be upgraded with 6.x first
    let oldFile;
    try {
      oldFile = JSON.parse(fs.readFileSync(ArkimeConfig.get('file'), 'utf8'));
    } catch (err) {}

    if (oldFile?.groups && !(oldFile.version >= 7)) {
      console.log(`ERROR - ${ArkimeConfig.get('file')} is an old parliament file, upgrade with Arkime 6.x first so it is copied into the DB`);
      process.exit(1);
    }

    console.log('Parliament does not exist in DB. creating!');
    try {
      await Parliament.createParliament({
        groups: [],
        name: internals.parliamentName,
        settings: Parliament.settingsDefault
      });
    } catch (err) {
      console.error('ERROR - Error creating Parliament', err);
    }
  }

  await loadIssues();

  if (ArkimeConfig.debug) {
    console.log('Parliament initialized!');
  }
}

function cleanUpIssues () {
  let issuesRemoved = false;

  let len = issues.length;
  while (len--) {
    const issue = issues[len];
    const timeSinceLastNoticed = Date.now() - (issue.lastNoticed || issue.firstNoticed);
    const removeIssuesAfter = Parliament.getGeneralSetting('removeIssuesAfter') * 1000 * 60;
    const removeAcknowledgedAfter = Parliament.getGeneralSetting('removeAcknowledgedAfter') * 1000 * 60;

    if (!issue.ignoreUntil) { // don't clean up any ignored issues, wait for the ignore to expire
      // remove issues that are provisional that haven't been seen since the last cycle
      if (issue.provisional && timeSinceLastNoticed >= 10000) {
        issuesRemoved = true;
        issues.splice(len, 1);

      // remove all issues that have not been seen again for the removeIssuesAfter time, and
      // remove all acknowledged issues that have not been seen again for the removeAcknowledgedAfter time
      } else if ((!issue.acknowledged && timeSinceLastNoticed > removeIssuesAfter) ||
          (issue.acknowledged && timeSinceLastNoticed > removeAcknowledgedAfter)) {
        issuesRemoved = true;
        issues.splice(len, 1);
      }

      // if the issue was acknowledged but still persists, unacknowledge and alert again
      if (issue.acknowledged && (Date.now() - issue.acknowledged) > removeAcknowledgedAfter) {
        issue.alerted = undefined;
        issue.acknowledged = undefined;
      }
    }
  }

  return issuesRemoved;
}

// Updates an existing issue or pushes a new issue onto the issue array
// Polled clusters are remote, issues only keep a bounded name and finite numbers from them
const MAX_REMOTE_NAME = 256;
const MAX_REMOTE_ERROR = 1024;
const MAX_IGNORE_MS = 10 * 365 * 24 * 60 * 60 * 1000;
// Counts from a remote cluster can't grow issues, alerts and db writes without bound
const MAX_REMOTE_NODES = 2000;
const MAX_CLUSTER_ISSUES = MAX_REMOTE_NODES * 5;
function remoteName (value) {
  return String(value ?? '').slice(0, MAX_REMOTE_NAME);
}
function remoteNumber (value) {
  if (value !== null && typeof value === 'object') { return undefined; }
  const n = Number(value);
  return Number.isFinite(n) ? n : undefined;
}
function remoteString (value, max = MAX_REMOTE_NAME) {
  return typeof value === 'string' ? value.slice(0, max) : undefined;
}
function remoteError (value) {
  return ArkimeUtil.sanitizeStr(String(value)).slice(0, MAX_REMOTE_ERROR);
}

// cluster urls can hold credentials, only logged in full at debug > 1
function logUrl (url) {
  return ArkimeConfig.debug > 1 ? url : ArkimeUtil.redactUrls(url);
}

// key of an issue within its cluster
function clusterIssueKey (issue) {
  return `${issue.type}\t${issue.node}`;
}

// The cluster's issues by clusterIssueKey, so a stats response with many nodes isn't quadratic
function clusterIssueIndex (cluster) {
  const index = new Map();
  for (const issue of issues) {
    const key = clusterIssueKey(issue);
    if (issue.clusterId === cluster.id && !index.has(key)) { index.set(key, issue); }
  }
  return index;
}

function setIssue (cluster, newIssue, index) {
  // last guard for any issue type, esDown's value is the locally built error message
  if (newIssue.node !== undefined) { newIssue.node = remoteName(newIssue.node); }
  if (newIssue.value !== undefined && newIssue.type !== 'esDown') { newIssue.value = remoteNumber(newIssue.value); }
  if (newIssue.freeSpaceM !== undefined) { newIssue.freeSpaceM = remoteNumber(newIssue.freeSpaceM); }

  // build issue
  newIssue.clusterId = cluster.id;
  newIssue.cluster = cluster.title;
  addIssueStrings(newIssue);
  newIssue.provisional = true;

  // don't duplicate existing issues, update them
  const issue = index
    ? index.get(clusterIssueKey(newIssue))
    : issues.find(i => i.clusterId === newIssue.clusterId && i.type === newIssue.type && i.node === newIssue.node);

  if (issue) {
    // this is at least the second time we've seen this issue
    // so it must be a persistent issue
    issue.provisional = false;

    if (Date.now() > issue.ignoreUntil && issue.ignoreUntil !== -1) {
      // the ignore has expired, so alert!
      issue.ignoreUntil = undefined;
      issue.alerted = undefined;
    }

    issue.lastNoticed = Date.now();

    // if the issue has not been acknowledged, ignored, or alerted, or
    // if the cluster is not a no alert cluster or multiviewer cluster,
    // build and issue an alert
    if (!issue.acknowledged && !issue.ignoreUntil &&
      !issue.alerted && cluster.type !== 'noAlerts' &&
      cluster.type !== 'multiviewer') {
      // marked before buildAlert's db lookup, so the issue is only alerted once
      issue.alerted = Date.now();
      buildAlert(cluster, issue).catch((err) => {
        issue.alerted = undefined;
        console.log('ERROR - building alert', err.message ?? err);
      });
    }
  } else {
    // rotating node names can't grow a cluster's issues past the cap
    if (index && index.size >= MAX_CLUSTER_ISSUES) { return; }

    // this is the first time we've seen this issue
    // don't alert yet, but create the issue
    newIssue.firstNoticed = Date.now();
    newIssue.lastNoticed = Date.now();
    issues.push(newIssue);
    index?.set(clusterIssueKey(newIssue), newIssue);
  }

  if (ArkimeConfig.debug > 1) {
    console.log('Setting issue:', JSON.stringify(newIssue, null, 2));
  }

  internals.issuesDirty = true;
}

// The deadline signal aborts with axios' generic 'canceled', so name it as the timeout it is
function pollErrorMessage (error, timeout) {
  return axios.isCancel(error) ? `timeout of ${timeout}ms exceeded` : remoteError(error.message ?? error);
}

// The request that polls a cluster, testing a cluster makes the same one
function pollOptions (cluster, endpoint, timeout) {
  return {
    url: `${cluster.localUrl || cluster.url}/${endpoint}`,
    method: 'GET',
    httpsAgent: internals.httpsAgent,
    maxContentLength: MAX_CLUSTER_RESPONSE_SIZE,
    maxBodyLength: MAX_CLUSTER_RESPONSE_SIZE,
    maxRedirects: 0, // only ever poll the configured cluster
    timeout,
    signal: AbortSignal.timeout(timeout) // timeout is idle time, a trickled response never hits it
  };
}

function getHealth (cluster) {
  return new Promise((resolve, reject) => {
    const timeout = Parliament.getGeneralSetting('esQueryTimeout') * 1000;

    const options = pollOptions(cluster, 'eshealth.json', timeout);

    axios(options).then((response) => {
      cluster.healthError = undefined;

      const health = response.data;
      // served to every user and rendered by the dashboard, so only typed values are kept
      if (health) {
        cluster.status = remoteString(health.status, 32);
        cluster.totalNodes = remoteNumber(health.number_of_nodes);
        cluster.dataNodes = remoteNumber(health.number_of_data_nodes);
        cluster.esVersion = remoteString(health.version);
        cluster.db = remoteString(health.db, 64);

        if (cluster.status === 'red') { // alert on red es status
          setIssue(cluster, { type: 'esRed' });
        }
      }

      return resolve({ cluster });
    }).catch((error) => {
      const message = pollErrorMessage(error, timeout);

      setIssue(cluster, { type: 'esDown', value: message });

      cluster.healthError = message;

      if (ArkimeConfig.debug) {
        console.log('HEALTH ERROR:', logUrl(options.url), message);
      }

      return resolve({ cluster });
    });
  });
}

async function getStats (cluster) {
  return new Promise((resolve, reject) => {
    const timeout = Parliament.getGeneralSetting('esQueryTimeout') * 1000;

    const options = pollOptions(cluster, 'api/parliament', timeout);

    // Get now before the query since we don't know how long query/response will take
    const now = Date.now() / 1000;
    axios(options).then((response) => {
      cluster.statsError = undefined;

      const stats = response.data;
      if (stats?.bsqErr) {
        cluster.statsError = remoteError(stats.bsqErr);
        // logged when it changes, not every poll
        if (internals.bsqErrs.get(cluster.id) !== cluster.statsError) {
          console.log('Get stats error', ArkimeUtil.sanitizeLine(cluster.statsError));
        }
        internals.bsqErrs.set(cluster.id, cluster.statsError);
        return resolve({ cluster });
      }
      internals.bsqErrs.delete(cluster.id);

      if (!stats || !stats.data) { return resolve({ cluster }); }

      cluster.deltaBPS = 0;
      cluster.deltaTDPS = 0;
      cluster.arkimeNodes = 0;
      cluster.monitoring = 0;

      const index = clusterIssueIndex(cluster);
      const seen = new Set();
      // only the nodes in this response are kept, so rotating node names can't grow it
      const lastNoPackets = noPacketsMap.get(cluster.id);
      const noPackets = new Map();
      let tooManyNodes = false;

      for (const stat of stats.data) {
        // remote data, checks and issues only see a bounded name and finite numbers
        const nodeName = remoteName(stat.nodeName);
        // a repeated node would count twice and make its new issues persistent at once
        if (seen.has(nodeName)) { continue; }
        if (seen.size >= MAX_REMOTE_NODES) { tooManyNodes = true; break; }
        seen.add(nodeName);
        const statTime = remoteNumber(stat.currentTime);
        const deltaPacketsPerSec = remoteNumber(stat.deltaPacketsPerSec);
        const freeSpaceP = remoteNumber(stat.freeSpaceP);
        const freeSpaceM = remoteNumber(stat.freeSpaceM);

        // sum delta bytes per second
        if (stat.deltaBytesPerSec) {
          cluster.deltaBPS += remoteNumber(stat.deltaBytesPerSec) || 0;
        }

        // sum delta total dropped per second
        if (stat.deltaTotalDroppedPerSec) {
          cluster.deltaTDPS += remoteNumber(stat.deltaTotalDroppedPerSec) || 0;
        }

        if (stat.monitoring) {
          cluster.monitoring += remoteNumber(stat.monitoring) || 0;
        }

        if ((now - statTime) <= Parliament.getGeneralSetting('outOfDate') && deltaPacketsPerSec > 0) {
          cluster.arkimeNodes++;
        }

        // Look for issues
        if ((now - statTime) > Parliament.getGeneralSetting('outOfDate')) {
          setIssue(cluster, {
            type: 'outOfDate',
            node: nodeName,
            value: statTime * 1000
          }, index);
        }

        // look for no packets issue, only set once the node has had no packets
        // for noPacketsLength. A node seeing packets again isn't kept, so a
        // future dip has to persist for noPacketsLength again
        if (deltaPacketsPerSec <= Parliament.getGeneralSetting('noPackets')) {
          const firstSeen = lastNoPackets?.get(nodeName) ?? Date.now();
          noPackets.set(nodeName, firstSeen);
          if (Date.now() - firstSeen >= (Parliament.getGeneralSetting('noPacketsLength') * 1000)) {
            setIssue(cluster, {
              type: 'noPackets',
              node: nodeName,
              value: deltaPacketsPerSec
            }, index);
          }
        }

        const esDropped = remoteNumber(stat.deltaESDroppedPerSec) || 0;
        if (esDropped > 0) {
          setIssue(cluster, {
            type: 'esDropped',
            node: nodeName,
            value: esDropped
          }, index);
        }

        // look for low disk space issue
        const lowDiskSpaceType = Parliament.getGeneralSetting('lowDiskSpaceType') || 'percentage';
        const lowDiskSpaceThreshold = Parliament.getGeneralSetting('lowDiskSpace');
        let shouldCreateIssue = false;

        if (lowDiskSpaceType === 'percentage') {
          shouldCreateIssue = freeSpaceP !== undefined && freeSpaceP <= lowDiskSpaceThreshold;
        } else if (lowDiskSpaceType === 'gb') {
          const freeSpaceGB = (freeSpaceM || 0) / 1000;
          shouldCreateIssue = freeSpaceGB <= lowDiskSpaceThreshold;
        }

        if (shouldCreateIssue) {
          setIssue(cluster, {
            type: 'lowDiskSpace',
            node: nodeName,
            value: freeSpaceP,
            freeSpaceM,
            thresholdType: lowDiskSpaceType
          }, index);
        }
      }
      noPacketsMap.set(cluster.id, noPackets);

      // Check ES node disk space issues
      if (stats.esNodes && stats.esNodes.length > 0) {
        const lowDiskSpaceESType = Parliament.getGeneralSetting('lowDiskSpaceESType') || 'percentage';
        const lowDiskSpaceESThreshold = Parliament.getGeneralSetting('lowDiskSpaceES');

        const esSeen = new Set();
        for (const esNode of stats.esNodes) {
          // Skip non-data nodes
          if (!Array.isArray(esNode.roles) || !esNode.roles.some(r => typeof r === 'string' && r.startsWith('data'))) continue;

          const esNodeName = remoteName(esNode.nodeName);
          if (esSeen.has(esNodeName)) { continue; }
          if (esSeen.size >= MAX_REMOTE_NODES) { tooManyNodes = true; break; }
          esSeen.add(esNodeName);

          const esFreeSpaceP = remoteNumber(esNode.freeSpaceP);
          const esFreeSpaceM = remoteNumber(esNode.freeSpaceM);
          let shouldCreateESIssue = false;

          if (lowDiskSpaceESType === 'percentage') {
            shouldCreateESIssue = esFreeSpaceP !== undefined && esFreeSpaceP <= lowDiskSpaceESThreshold;
          } else if (lowDiskSpaceESType === 'gb') {
            const freeSpaceGB = (esFreeSpaceM || 0) / 1000;
            shouldCreateESIssue = freeSpaceGB <= lowDiskSpaceESThreshold;
          }

          if (shouldCreateESIssue) {
            setIssue(cluster, {
              type: 'lowDiskSpaceES',
              node: esNodeName,
              value: esFreeSpaceP,
              freeSpaceM: esFreeSpaceM,
              thresholdType: lowDiskSpaceESType
            }, index);
          }
        }
      }

      if (!tooManyNodes) {
        internals.tooManyNodes.delete(cluster.id);
      } else if (!internals.tooManyNodes.has(cluster.id)) {
        internals.tooManyNodes.add(cluster.id);
        console.log(`WARNING - ${ArkimeUtil.sanitizeLine(cluster.title)} reported more than ${MAX_REMOTE_NODES} nodes, only the first ${MAX_REMOTE_NODES} are checked`);
      }

      return resolve({ cluster });
    }).catch((error) => {
      const message = pollErrorMessage(error, timeout);

      setIssue(cluster, { type: 'esDown', value: message });

      cluster.statsError = message;

      if (ArkimeConfig.debug) {
        console.log('STATS ERROR:', logUrl(options.url), message);
      }

      return resolve({ cluster });
    });
  });
}

// One db doc per parliament + cluster + type + node, so pollers can't duplicate an issue
function issueId (issue) {
  return cryptoLib.createHash('sha256')
    .update(`${Parliament.name}\t${issue.clusterId}\t${issue.type}\t${issue.node ?? ''}`)
    .digest('hex');
}

// Loads this parliament's issues, importing the old issues file the first time
async function loadIssues () {
  const { data } = await Parliament.issues.find({ where: { parliament: Parliament.name } });
  // an issue type this version doesn't know is left in the db untouched
  const known = data.filter(({ doc }) => Object.hasOwn(issueTypes, doc.type));
  // a doc saved with the display strings doesn't match, so the next save rewrites it without them
  savedIssues = new Map(known.map(({ id, doc }) => [id, ISSUE_STRINGS.some(f => f in doc) ? null : JSON.stringify(issueDoc(doc))]));
  issues = known.map(({ doc }) => { delete doc.parliament; return addIssueStrings(doc); });
  if ([...savedIssues.values()].includes(null)) { internals.issuesDirty = true; }
  if (issues.length > 0) { return; }

  const configFile = ArkimeConfig.get('file');
  const issuesFile = configFile?.endsWith('.json') ? `${configFile.slice(0, -5)}.issues.json` : undefined;
  if (!issuesFile || !fs.existsSync(issuesFile)) { return; }

  try {
    const fileIssues = JSON.parse(fs.readFileSync(issuesFile, 'utf8'));
    if (Array.isArray(fileIssues)) {
      issues = fileIssues.filter(issue => Object.hasOwn(issueTypes, issue?.type ?? '')).map(addIssueStrings);
      await saveIssues();
    }
    fs.renameSync(issuesFile, `${issuesFile}.imported`);
    console.log(`Imported ${issues.length} issues from ${issuesFile} into the db, renamed it to ${issuesFile}.imported`);
  } catch (err) {
    console.log(`ERROR - importing issues from ${issuesFile}`, err.message ?? err);
  }
}

function issueDoc (issue) {
  const doc = { ...issue, parliament: Parliament.name };
  for (const field of ISSUE_STRINGS) { delete doc[field]; }
  return doc;
}

// Saves the issues to the db. The dirty flag is cleared before the async writes so
// a setIssue that lands mid-save stays dirty, and set again if the save fails.
// One save runs at a time, the poll and the api can both ask for one. Asking while
// one runs gets the next save, shared by everyone who asked, so requests can't queue up saves.
let savingIssues = false;
let nextSave;
function saveIssues () {
  if (!savingIssues) { return runSaveIssues(); }
  nextSave ??= Promise.withResolvers();
  return nextSave.promise;
}

// The next save starts before this one's finally returns, so two never overlap
async function runSaveIssues () {
  savingIssues = true;
  try {
    await doSaveIssues();
  } finally {
    const waiting = nextSave;
    nextSave = undefined;
    savingIssues = false;
    if (waiting) { runSaveIssues().then(waiting.resolve, waiting.reject); }
  }
}

// Each doc saves on its own, so one doc the db rejects can't block the rest.
async function doSaveIssues () {
  internals.issuesDirty = false;
  let firstErr;
  const failed = (err) => {
    firstErr ??= err;
    console.log('Unable to save issue:', err.message ?? err);
  };

  // The last of any issues with the same id is the one saved, as when each one was written
  const latest = new Map(issues.map(issue => [issueId(issue), issue]));
  let changed = false;
  for (const [id, issue] of latest) {
    const doc = issueDoc(issue);
    const json = JSON.stringify(doc);
    if (savedIssues.get(id) === json) { continue; }
    try {
      await Parliament.issues.put(id, doc, { refresh: false });
      savedIssues.set(id, json);
      changed = true;
    } catch (err) {
      // it may have landed anyway, so it's tracked for a delete if the issue goes away
      if (!savedIssues.has(id)) { savedIssues.set(id, null); }
      failed(err);
    }
  }
  for (const id of [...savedIssues.keys()]) {
    if (latest.has(id)) { continue; }
    try {
      await Parliament.issues.delete(id, { refresh: false });
      savedIssues.delete(id);
      changed = true;
    } catch (err) {
      failed(err); // tried again next save
    }
  }

  try {
    if (changed) { await Parliament.issues.refresh(); }
  } catch (err) {
    failed(err);
  }

  if (firstErr) {
    internals.issuesDirty = true;
    throw firstErr;
  }
}

// The cluster fields /parliament/api/parliament/stats serves to every user
const STATS_FIELDS = ['id', 'title', 'status', 'totalNodes', 'dataNodes', 'esVersion', 'db', 'healthError',
  'statsError', 'deltaBPS', 'deltaTDPS', 'arkimeNodes', 'monitoring'];

// Chains all promises for requests for health and stats for each cluster in the parliament
// this also saves the issues to the db
async function updateParliament () {
  internals.updateInProgress = true;
  let issuesRemoved = false;

  try {
    const parliament = await Parliament.getParliament();
    if (!parliament) { return; }

    const promises = [];
    const statsIds = new Set();
    for (const group of parliament.groups) {
      if (group.clusters) {
        for (const cluster of group.clusters) {
          // only get health for online clusters
          if (cluster.type !== 'disabled') {
            promises.push(getHealth(cluster));
          }
          // don't get stats for multiviewers or offline clusters
          if (cluster.type !== 'multiviewer' && cluster.type !== 'disabled') {
            statsIds.add(cluster.id);
            promises.push(getStats(cluster));
          }
        }
      }
    }

    // clusters removed or no longer polled for stats don't keep their no packets records
    for (const map of [noPacketsMap, internals.bsqErrs, internals.tooManyNodes]) {
      for (const id of map.keys()) {
        if (!statsIds.has(id)) { map.delete(id); }
      }
    }

    issuesRemoved = cleanUpIssues();

    // rebuilt every poll so deleted and disabled clusters drop out, and only the
    // stats fields are kept, never the cluster's urls
    const results = await Promise.all(promises);
    const stats = new Map();
    for (const { cluster } of results) {
      const entry = stats.get(cluster.id) ?? {};
      for (const field of STATS_FIELDS) {
        if (cluster[field] !== undefined) { entry[field] = cluster[field]; }
      }
      stats.set(cluster.id, entry);
    }
    internals.stats = stats;

    if (ArkimeConfig.debug) {
      console.log('Parliament stats updated!');
      if (issuesRemoved) {
        console.log('Issues updated!');
      }
    }
  } catch (error) {
    console.log('Parliament update error:', error.message ?? error);
  } finally {
    // save the issues once per poll, even a failed one, not on every setIssue
    if (issuesRemoved || internals.issuesDirty) {
      saveIssues().catch(() => {});
    }
    internals.updateInProgress = false;
  }
}

function removeIssue (issueType, clusterId, nodeId) {
  let foundIssue = false;
  let len = issues.length;

  while (len--) {
    const issue = issues[len];
    if (issue.clusterId === clusterId &&
      issue.type === issueType &&
      issue.node === nodeId) {
      foundIssue = true;
      issues.splice(len, 1);
      if (issue.type === 'noPackets') {
        // also remove it from the no packets record
        noPacketsMap.get(clusterId)?.delete(nodeId);
      }
    }
  }

  return foundIssue;
}

// Saves the issues to the db then sends success or error
async function writeIssues (req, res, next, successObj, errorText, sendIssues) {
  try {
    await saveIssues();
  } catch (err) {
    return res.serverError(500, 'Unable to write issue data', 'api.parliament.issueWriteFailed');
  }

  // send the updated issues with the response
  if (sendIssues && successObj.issues) {
    successObj.issues = issues;
  }

  return res.json(successObj);
}

// ----------------------------------------------------------------------------
// APIS
// ----------------------------------------------------------------------------
if (ArkimeConfig.regressionTests) {
  app.get('/parliament/api/regressionTests/makeToken', (req, res, next) => {
    req.user = {
      userId: req.query.arkimeRegressionUser ?? 'anonymous'
    };
    setCookie(req, res, next);
    return res.end();
  });
}

// Get app info
app.get('/api/appversion', (req, res, next) => {
  return res.send({ app: 'parliament', version: version.version });
});

// Get whether authentication is set
app.get('/parliament/api/auth', setCookie, (req, res, next) => {
  return res.json({
    isUser: req.user.hasRole('parliamentUser'),
    isAdmin: req.user.hasRole('parliamentAdmin')
  });
});

// Update the parliament general settings object
app.put('/parliament/api/settings', [isAdmin, checkCookieToken], Parliament.apiUpdateSettings);

// Update the parliament general settings object to the defaults
app.put('/parliament/api/settings/restoreDefaults', [isAdmin, checkCookieToken], Parliament.apiRestoreDefaultSettings);

// Banner
app.get('/parliament/api/banner', [ArkimeUtil.noCacheJson], Banner.apiGetBanner);
app.put('/parliament/api/banner', [ArkimeUtil.noCacheJson, isAdmin, checkCookieToken], Banner.apiUpdateBanner);
app.post('/parliament/api/banner/sync', [ArkimeUtil.noCacheJson, isAdmin, checkCookieToken], Banner.apiSyncBanner);

// View Config
app.post('/parliament/api/viewconfig/totp', [ArkimeUtil.noCacheJson, jsonParser, ViewConfig.checkAccess, checkCookieToken], ViewConfig.apiVerifyTotp);
app.get('/parliament/api/viewconfig', [ArkimeUtil.noCacheJson, ViewConfig.checkAccess, ViewConfig.checkTotp, setCookie], ViewConfig.apiGetConfig);

// user endpoints
app.get('/parliament/api/user', User.apiGetUser);
app.post('/parliament/api/users', [jsonParser, User.checkRole('usersAdmin'), setCookie], User.apiGetUsers);
app.post('/parliament/api/users/csv', [jsonParser, User.checkRole('usersAdmin'), setCookie], User.apiGetUsersCSV);
app.post('/parliament/api/users/min', [jsonParser, checkCookieToken, User.checkAssignableRole], User.apiGetUsersMin);
app.post('/parliament/api/user', [jsonParser, checkCookieToken, User.checkRole('usersAdmin')], User.apiCreateUser);
app.post('/parliament/api/user/password', [jsonParser, checkCookieToken, Auth.getSettingUserDb], User.apiUpdateUserPassword);
/**
 * POST - /parliament/api/settings/update
 *
 * Persists the shared Vuetify theme keys (`vuetifyTheme`,
 * `vuetifyCustomTheme`) onto the logged-in user's `settings`. These
 * are the same keys every Arkime app reads/writes, so a theme picked
 * in any app follows the user into all of them. Other keys posted
 * here are dropped. Lives off `/api/user/` so a userId like `settings`
 * isn't shadowed by the `/api/user/:id` routes.
 * @name /settings/update
 * @returns {boolean} success - Whether the update was successful
 * @returns {string} text - The success/error message
 */
app.post('/parliament/api/settings/update',
  [jsonParser, ArkimeUtil.noCacheJson, checkCookieToken, Auth.getSettingUserDb],
  User.apiUpdateSettings
);

app.delete('/parliament/api/user/:id', [jsonParser, checkCookieToken, User.checkRole('usersAdmin')], User.apiDeleteUser);
app.post('/parliament/api/user/:id', [jsonParser, checkCookieToken, User.checkRole('usersAdmin')], User.apiUpdateUser);
app.post('/parliament/api/user/:id/assignment', [jsonParser, checkCookieToken, User.checkAssignableRole], User.apiUpdateUserRole);

// user roles endpoint
app.get('/parliament/api/user/roles', [ArkimeUtil.noCacheJson, checkCookieToken], User.apiRoles);

// Locale endpoints ----------------------------------------------------------
app.get( // get all locales endpoint - returns all locale files at once
  ['/parliament/api/locales'],
  [ArkimeUtil.noCacheJson, User.checkPermissions(['webEnabled'])],
  Locales.getLocales
);

// fetch notifier types endpoint
app.get('/parliament/api/notifierTypes', [ArkimeUtil.noCacheJson, isAdmin, setCookie], Notifier.apiGetNotifierTypes);

// fetch configured notifiers endpoint
app.get('/parliament/api/notifiers', [ArkimeUtil.noCacheJson, isAdmin, checkCookieToken], Notifier.apiGetNotifiers);

// Create a new notifier endpoint
app.post('/parliament/api/notifier', [ArkimeUtil.noCacheJson, isAdmin, checkCookieToken], Notifier.apiCreateNotifier);

// Update an existing notifier endpoint
app.put('/parliament/api/notifier/:id', [ArkimeUtil.noCacheJson, isAdmin, checkCookieToken], Notifier.apiUpdateNotifier);

// Remove a notifier endpoint
app.delete('/parliament/api/notifier/:id', [ArkimeUtil.noCacheJson, isAdmin, checkCookieToken], Notifier.apiDeleteNotifier);

// issue a test alert to a specified notifier
app.post('/parliament/api/notifier/:id/test', [ArkimeUtil.noCacheJson, isAdmin, checkCookieToken], Notifier.apiTestNotifier);

// fetch the parliament object
app.get('/parliament/api/parliament', Parliament.apiGetParliament);

// get the parliament stats (updated every 10 seconds by updateParliament)
app.get('/parliament/api/parliament/stats', (req, res) => { return res.json({ results: Object.fromEntries(internals.stats) }); });

// updates the parliament order of groups or clusters
app.put('/parliament/api/parliament/order', [isAdmin, checkCookieToken], Parliament.apiUpdateParliamentOrder);

// Create a new group in the parliament
app.post('/parliament/api/groups', [isAdmin, checkCookieToken], Parliament.apiCreateGroup);

// Delete a group in the parliament
app.delete('/parliament/api/groups/:id', [isAdmin, checkCookieToken], Parliament.apiDeleteGroup);

// Update a group in the parliament
app.put('/parliament/api/groups/:id', [isAdmin, checkCookieToken], Parliament.apiUpdateGroup);

// Create a new cluster within an existing group
app.post('/parliament/api/groups/:id/clusters', [isAdmin, checkCookieToken], Parliament.apiCreateCluster);

// Test that a cluster can be polled
app.post('/parliament/api/clusters/test', [isAdmin, checkCookieToken], Parliament.apiTestCluster);

// Delete a cluster
app.delete('/parliament/api/groups/:groupId/clusters/:clusterId', [isAdmin, checkCookieToken], Parliament.apiDeleteCluster);

// Update a cluster
app.put('/parliament/api/groups/:groupId/clusters/:clusterId', [isAdmin, checkCookieToken], Parliament.apiUpdateCluster);

// Get a list of issues
app.get('/parliament/api/issues', (req, res, next) => {
  let issuesClone = JSON.parse(JSON.stringify(issues));

  if (req.query.map) {
    const results = {};
    for (const issue of issuesClone) {
      if (!issue.acknowledged && !issue.ignoreUntil && !issue.provisional) {
        if (!results[issue.clusterId]) {
          results[issue.clusterId] = [];
        }
        results[issue.clusterId].push(issue);
      }
    }
    return res.json({ results });
  }

  issuesClone = issuesClone.filter((issue) => {
    // always filter out provisional issues
    if (issue.provisional) { return false; }

    // filter ack'd issues
    if (req.query.hideAckd && req.query.hideAckd === 'true' && issue.acknowledged) {
      return false;
    }

    // filter ignored issues
    if (req.query.hideIgnored && req.query.hideIgnored === 'true' && issue.ignoreUntil) {
      return false;
    }

    // filter issues by type
    if (req.query.hideEsRed && req.query.hideEsRed === 'true' && issue.type === 'esRed') {
      return false;
    }
    if (req.query.hideEsDown && req.query.hideEsDown === 'true' && issue.type === 'esDown') {
      return false;
    }
    if (req.query.hideEsDropped && req.query.hideEsDropped === 'true' && issue.type === 'esDropped') {
      return false;
    }
    if (req.query.hideOutOfDate && req.query.hideOutOfDate === 'true' && issue.type === 'outOfDate') {
      return false;
    }
    if (req.query.hideNoPackets && req.query.hideNoPackets === 'true' && issue.type === 'noPackets') {
      return false;
    }
    if (req.query.hideLowDiskSpace && req.query.hideLowDiskSpace === 'true' && issue.type === 'lowDiskSpace') {
      return false;
    }
    if (req.query.hideLowDiskSpaceES && req.query.hideLowDiskSpaceES === 'true' && issue.type === 'lowDiskSpaceES') {
      return false;
    }

    // filter by search term
    if (typeof req.query.filter === 'string') {
      const searchTerm = req.query.filter.toLowerCase();
      return issue.severity.toLowerCase().includes(searchTerm) ||
          (issue.node && issue.node.toLowerCase().includes(searchTerm)) ||
          issue.cluster.toLowerCase().includes(searchTerm) ||
          issue.message.toLowerCase().includes(searchTerm) ||
          issue.title.toLowerCase().includes(searchTerm) ||
          issue.text.toLowerCase().includes(searchTerm);
    }

    // we got past all the filters! include this issue in the results
    return true;
  });

  let type = 'string';
  const allowedSortFields = { ignoreUntil: 1, firstNoticed: 1, lastNoticed: 1, acknowledged: 1, title: 1, text: 1, node: 1, cluster: 1, message: 1, severity: 1, type: 1, value: 1 };
  const sortBy = (typeof req.query.sort === 'string' && Object.hasOwn(allowedSortFields, req.query.sort)) ? req.query.sort : undefined;
  if (sortBy === 'ignoreUntil' ||
    sortBy === 'firstNoticed' ||
    sortBy === 'lastNoticed' ||
    sortBy === 'acknowledged') {
    type = 'number';
  }

  if (sortBy) {
    const order = req.query.order ?? 'desc';
    issuesClone.sort((a, b) => {
      if (type === 'number') {
        let aVal = 0;
        let bVal = 0;

        if (b[sortBy] !== undefined) { bVal = b[sortBy]; }
        if (a[sortBy] !== undefined) { aVal = a[sortBy]; }

        return order === 'asc' ? aVal - bVal : bVal - aVal;
      } else { // assume it's a string
        let aVal = '';
        let bVal = '';

        if (b[sortBy] !== undefined) { bVal = b[sortBy]; }
        if (a[sortBy] !== undefined) { aVal = a[sortBy]; }

        return order === 'asc' ? aVal.localeCompare(bVal) : bVal.localeCompare(aVal);
      }
    });
  }

  const recordsFiltered = issuesClone.length;

  if (req.query.length && !isNaN(req.query.length)) { // paging
    const len = parseInt(req.query.length);
    const start = !req.query.start ? 0 : parseInt(req.query.start);

    issuesClone = issuesClone.slice(start, len + start);
  }

  return res.json({
    issues: issuesClone,
    recordsFiltered
  });
});

// acknowledge one or more issues
app.put('/parliament/api/acknowledgeIssues', [isUser, checkCookieToken], (req, res, next) => {
  if (!Array.isArray(req.body.issues) || !req.body.issues.length) {
    return res.serverError(422, 'Must specify the issue(s) to acknowledge.', 'api.parliament.ackMissing');
  }
  if (req.body.issues.length > MAX_REQUEST_ISSUES) {
    return res.serverError(422, `Can't change more than ${MAX_REQUEST_ISSUES} issues at once.`, 'api.parliament.tooManyIssues', { max: MAX_REQUEST_ISSUES });
  }

  const now = Date.now();
  let count = 0;

  for (const issue of findIssues(req.body.issues)) {
    if (issue) {
      issue.acknowledged = now;
      count++;
    }
  }

  let errorText;
  if (!count) {
    errorText = 'Unable to acknowledge requested issue';
    if (req.body.issues.length > 1) { errorText += 's'; }
    return res.serverError(500, errorText, 'api.parliament.ackFailed', { count: req.body.issues.length });
  }

  let successText = `Successfully acknowledged ${count} requested issue`;
  errorText = 'Unable to acknowledge the requested issue';
  if (count > 1) {
    successText += 's';
    errorText += 's';
  }

  const successObj = { success: true, text: successText, acknowledged: now, i18n: 'api.parliament.acked', i18nParams: { count } };
  writeIssues(req, res, next, successObj, errorText);
});

// ignore one or more issues
app.put('/parliament/api/ignoreIssues', [isUser, checkCookieToken], (req, res, next) => {
  if (!Array.isArray(req.body.issues) || !req.body.issues.length) {
    const message = 'Must specify the issue(s) to ignore.';
    return res.serverError(422, message, 'api.parliament.ignoreMissing');
  }
  if (req.body.issues.length > MAX_REQUEST_ISSUES) {
    return res.serverError(422, `Can't change more than ${MAX_REQUEST_ISSUES} issues at once.`, 'api.parliament.tooManyIssues', { max: MAX_REQUEST_ISSUES });
  }

  const ms = req.body.ms ?? 3600000; // Default to 1 hour
  if (ms !== -1 && !(Number.isSafeInteger(ms) && ms > 0 && ms <= MAX_IGNORE_MS)) {
    return res.serverError(422, 'ms must be -1 or a positive number of milliseconds up to 10 years.', 'api.parliament.ignoreMs');
  }

  let ignoreUntil = Date.now() + ms;
  if (ms === -1) { ignoreUntil = -1; } // -1 means ignore it forever

  let count = 0;

  for (const issue of findIssues(req.body.issues)) {
    if (issue) {
      issue.ignoreUntil = ignoreUntil;
      count++;
    }
  }

  let errorText;
  if (!count) {
    errorText = 'Unable to ignore requested issue';
    if (req.body.issues.length > 1) { errorText += 's'; }
    return res.serverError(500, errorText, 'api.parliament.ignoreFailed', { count: req.body.issues.length });
  }

  let successText = `Successfully ignored ${count} requested issue`;
  errorText = 'Unable to ignore the requested issue';
  if (count > 1) {
    successText += 's';
    errorText += 's';
  }

  const successObj = { success: true, text: successText, ignoreUntil, i18n: 'api.parliament.ignored', i18nParams: { count } };
  writeIssues(req, res, next, successObj, errorText);
});

// unignore one or more issues
app.put('/parliament/api/removeIgnoreIssues', [isUser, checkCookieToken], (req, res, next) => {
  if (!Array.isArray(req.body.issues) || !req.body.issues.length) {
    const message = 'Must specify the issue(s) to unignore.';
    return res.serverError(422, message, 'api.parliament.unignoreMissing');
  }
  if (req.body.issues.length > MAX_REQUEST_ISSUES) {
    return res.serverError(422, `Can't change more than ${MAX_REQUEST_ISSUES} issues at once.`, 'api.parliament.tooManyIssues', { max: MAX_REQUEST_ISSUES });
  }

  let count = 0;

  for (const issue of findIssues(req.body.issues)) {
    if (issue) {
      issue.ignoreUntil = undefined;
      issue.alerted = undefined; // reset alert time so it can alert again
      count++;
    }
  }

  let errorText;
  if (!count) {
    errorText = 'Unable to unignore requested issue';
    if (req.body.issues.length > 1) { errorText += 's'; }
    return res.serverError(500, errorText, 'api.parliament.unignoreFailed', { count: req.body.issues.length });
  }

  let successText = `Successfully unignored ${count} requested issue`;
  errorText = 'Unable to unignore the requested issue';
  if (count > 1) {
    successText += 's';
    errorText += 's';
  }

  const successObj = { success: true, text: successText, i18n: 'api.parliament.unignored', i18nParams: { count } };
  writeIssues(req, res, next, successObj, errorText);
});

// Remove an issue with a cluster
app.put('/parliament/api/groups/:groupId/clusters/:clusterId/removeIssue', [isUser, checkCookieToken], (req, res, next) => {
  if (!ArkimeUtil.isString(req.body.type)) {
    const message = 'Must specify the issue type to remove.';
    return res.serverError(422, message, 'api.parliament.removeTypeMissing');
  }

  const foundIssue = removeIssue(req.body.type, req.params.clusterId, req.body.node);

  if (!foundIssue) {
    return res.serverError(500, 'Unable to find issue to remove. Maybe it was already removed.', 'api.parliament.removeNotFound');
  }

  const successObj = { success: true, text: 'Successfully removed the requested issue.', i18n: 'api.parliament.issueRemoved' };
  const errorText = 'Unable to remove that issue.';
  writeIssues(req, res, next, successObj, errorText);
});

// Remove all acknowledged all issues
app.put('/parliament/api/issues/removeAllAcknowledgedIssues', [isUser, checkCookieToken], (req, res, next) => {
  let count = 0;

  let len = issues.length;
  while (len--) {
    const issue = issues[len];
    if (issue.acknowledged) {
      count++;
      issues.splice(len, 1);
    }
  }

  if (!count) {
    return res.serverError(400, 'There are no acknowledged issues to remove.', 'api.parliament.noAckIssues');
  }

  const successObj = { success: true, text: `Successfully removed ${count} acknowledged issues.`, i18n: 'api.parliament.ackIssuesRemoved', i18nParams: { count } };
  const errorText = 'Unable to remove acknowledged issues.';
  writeIssues(req, res, next, successObj, errorText, true);
});

// remove one or more acknowledged issues
app.put('/parliament/api/removeSelectedAcknowledgedIssues', [isUser, checkCookieToken], (req, res, next) => {
  if (!Array.isArray(req.body.issues) || !req.body.issues.length) {
    const message = 'Must specify the acknowledged issue(s) to remove.';
    return res.serverError(422, message, 'api.parliament.removeAckMissing');
  }
  if (req.body.issues.length > MAX_REQUEST_ISSUES) {
    return res.serverError(422, `Can't change more than ${MAX_REQUEST_ISSUES} issues at once.`, 'api.parliament.tooManyIssues', { max: MAX_REQUEST_ISSUES });
  }

  let count = 0;

  // mark issues to remove
  for (const issue of findIssues(req.body.issues)) {
    if (issue && issue.acknowledged) {
      count++;
      issue.remove = true;
    }
  }

  if (!count) {
    return res.serverError(400, 'There are no acknowledged issues to remove.', 'api.parliament.noAckIssues');
  }

  count = 0;
  let len = issues.length;
  while (len--) {
    const issue = issues[len];
    if (issue.remove) {
      count++;
      issues.splice(len, 1);
    }
  }

  let errorText;
  if (!count) {
    errorText = 'Unable to remove requested issue';
    if (req.body.issues.length > 1) { errorText += 's'; }
    return res.serverError(500, errorText, 'api.parliament.removeFailed', { count: req.body.issues.length });
  }

  let successText = `Successfully removed ${count} requested issue`;
  errorText = 'Unable to remove the requested issue';
  if (count > 1) {
    successText += 's';
    errorText += 's';
  }

  const successObj = { success: true, text: successText, i18n: 'api.parliament.removed', i18nParams: { count } };
  writeIssues(req, res, next, successObj, errorText);
});

// Replace the default express error handler
app.use((err, req, res, next) => {
  console.log(ArkimeUtil.sanitizeStr(err.stack));
  res.status(err.httpStatusCode ?? 500).json({
    success: false,
    text: err.message ?? 'Error'
  });
});

// ----------------------------------------------------------------------------
// INITIALIZE
// ----------------------------------------------------------------------------
async function setupAuth () {
  await Auth.initialize({
    appAdminRole: 'parliamentAdmin',
    passwordSecretSection: 'parliament',
    hostVar: 'parliamentHost'
  });

  User.initialize({
    insecure: ArkimeConfig.isInsecure([ArkimeConfig.usersDbUrls() ?? ArkimeConfig.dbUrls()]),
    node: ArkimeConfig.usersDbUrls() ?? ArkimeConfig.dbUrls(),
    prefix: ArkimeConfig.usersPrefix(),
    apiKey: ArkimeConfig.get('usersElasticsearchAPIKey'),
    basicAuth: ArkimeConfig.get('usersElasticsearchBasicAuth'),
    getCurrentUserCB: (user, clone) => { clone.canViewConfig = ViewConfig.allowed(user); }
  });
}

/* SIGNALS! ----------------------------------------------------------------- */
// Explicit sigint handler for running under docker
// See https://github.com/nodejs/node/issues/4182
process.on('SIGINT', function () {
  process.exit();
});

// Express 4 ignores a rejected async handler, without this one bad request stops Parliament
process.on('unhandledRejection', (reason, p) => {
  console.trace('Unhandled Rejection at: Promise', p, 'reason:', reason);
});

// ============================================================================
// VUE APP
// ============================================================================
// using fallthrough: false because there is no 404 endpoint (client router
// handles 404s) and sending index.html is confusing
// expose vue bundles
app.use('/static', express.static(
  path.join(__dirname, '/vueapp/dist/static'),
  { maxAge: dayMs, fallthrough: false }
), ArkimeUtil.missingResource);

// loads the manifest.json file from dist and inject it in the ejs template
const parseManifest = () => {
  if (process.env.NODE_ENV === 'development') return {};

  const manifestPath = path.join(path.resolve(), 'vueapp/dist/.vite/manifest.json');
  const manifestFile = fs.readFileSync(manifestPath, 'utf-8');

  return JSON.parse(manifestFile);
};
const manifest = parseManifest();

app.use((req, res, next) => {
  const footerConfig = ArkimeConfig.get('footerTemplate', '_version_ | <a href="https://arkime.com/parliament">arkime.com/parliament</a>')
    .replace(/_version_/g, `Parliament v${version.version}`);

  const appContext = {
    logoutUrl: Auth.logoutUrl(req),
    logoutUrlMethod: Auth.logoutUrlMethod,
    nonce: res.locals.nonce,
    version: version.version,
    path: ArkimeConfig.get('webBasePath', '/'),
    environment: process.env.NODE_ENV,
    checkForUpdates: updateCheck.mode,
    updateCheckUrl: updateCheck.url,
    manifest,
    footerConfig
  };

  res.render('index.html.ejs', appContext, (err, html) => {
    if (err) {
      console.log('ERROR - fetching vue index page:', err);
      if (err.code === 404) {
        res.status(404).end(Locales.translate(req, 'api.viewer.pageNotFound'));
      } else {
        res.status(500).end(Locales.translate(req, 'api.viewer.internalError'));
      }
      return;
    }

    res.send(html);
  });
});

// ----------------------------------------------------------------------------
// MAIN
// ----------------------------------------------------------------------------
async function main () {
  try {
    await ArkimeConfig.initialize({
      defaultConfigFile: `${version.config_prefix}/etc/parliament.ini`,
      defaultSections: 'parliament'
    });

    internals.webBasePath = ArkimeConfig.get('webBasePath', '/');
  } catch (err) {
    console.log(err);
    process.exit(1);
  }

  // ERROR OUT if there's no parliament config
  if (!ArkimeConfig.getSection('parliament')) {
    console.error('ERROR - No parliament config file. Please create a parliament config file. See https://arkime.com/settings#parliament\nExiting.\n');
    process.exit(1);
  }

  await setupAuth();

  if (ArkimeConfig.debug) {
    console.log('Parliament file:', ArkimeConfig.get('file'));
  }

  // Before listening, a request that lands first would see no issues and its changes would be lost to loadIssues
  try {
    await initializeParliament();
  } catch (err) {
    console.log(`ERROR - never mind, couldn't initialize Parliament\n`, err);
    process.exit(1);
  }

  const parliamentHost = ArkimeConfig.get('parliamentHost');

  ArkimeUtil.createHttpServer(app, parliamentHost, ArkimeConfig.get('port', 8008), () => {
    setInterval(() => {
      // a slow cluster can make an update outlast the interval, don't stack them
      if (!internals.updateInProgress) {
        updateParliament();
      }
      processAlerts();
    }, 10000);
    updateParliament();
  });
}

main();
