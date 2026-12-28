/******************************************************************************/
/* apiCrons.js -- api calls for periodic queries
 *
 * Copyright Yahoo Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const Config = require('./config');
const util = require('util');
const Db = require('./db');
const Auth = require('../common/auth');
const User = require('../common/user');
const ArkimeUtil = require('../common/arkimeUtil');
const ArkimeConfig = require('../common/arkimeConfig');
const async = require('async');
const internals = require('./internals');
const SessionAPIs = require('./apiSessions');
const ViewerUtils = require('./viewerUtils');
const http = require('http');
const arkimeparser = require('./arkimeparser.js');
const Notifier = require('../common/notifier');
const BuildQuery = require('./buildQuery');
const ShortcutAPIs = require('./apiShortcuts');
const DetectionAPIs = require('./apiDetections');
const DetectionWriter = require('./detectionWriter');

class CronAPIs {

  // --------------------------------------------------------------------------
  static #cronRunning = false;
  static isCronRunning () {
    return CronAPIs.#cronRunning;
  }

  // --------------------------------------------------------------------------
  static #warned = new Set();
  static #warnOnce (key, msg) {
    if (CronAPIs.#warned.has(key)) { return; }
    CronAPIs.#warned.add(key);
    console.log(msg);
  }

  // --------------------------------------------------------------------------
  static #primaryViewer = false;
  static isPrimaryViewer () {
    return CronAPIs.#primaryViewer;
  }

  // --------------------------------------------------------------------------
  static #runPrimaryViewer () {
    if (!CronAPIs.#primaryViewer) { return; }
    CronAPIs.processCronQueries();
    HuntAPIs.processHuntJobs();
    Db.updateLocalShortcuts();
    DetectionAPIs.forward();
    CronAPIs.#expireClusterRows();
  }

  // --------------------------------------------------------------------------
  // Once a day the primary viewer deletes old history and detections from a SQLite or Postgres cluster db, which
  // db.pl expire doesn't reach. historyWeeks and detectionsWeeks default to db.pl's 13, 0 keeps them all.
  static #lastExpire = 0;
  static async #expireClusterRows () {
    // set before the await so a run that is slow isn't started twice, one that fails is tried again in an hour
    if (Date.now() - CronAPIs.#lastExpire < 24 * 60 * 60 * 1000) { return; }
    CronAPIs.#lastExpire = Date.now();
    const weeks = (value) => {
      const n = parseInt(value);
      return Number.isFinite(n) ? Math.max(0, n) : 13;
    };
    try {
      // one setting a line, release/checkSettingsPage.pl finds them
      const historyWeeks = weeks(Config.get('historyWeeks', 13));
      const detectionsWeeks = weeks(Config.get('detectionsWeeks', 13));
      const out = await Db.expireClusterRows({ historyWeeks, detectionsWeeks });
      if (out && (out.history || out.detections)) {
        console.log(`Expired ${out.history} history and ${out.detections} detections rows`);
      }
    } catch (err) {
      CronAPIs.#lastExpire = Date.now() - 23 * 60 * 60 * 1000;
      console.log('ERROR - expiring old history and detections', util.inspect(err));
    }
  }

  // --------------------------------------------------------------------------
  // Once an hour every viewer with an arkstore sessionsDbUrl deletes its sessions indices whose newest session is older
  // than arkstoreExpireDays, 365 by default, a fraction for hourly indices, -1 keeps them all. It doesn't wait for
  // cronQueries: a single host often has no primary viewer, and viewers sharing a store that race for an index are fine.
  // OpenSearch/Elasticsearch has db.pl expire for that.
  static #expiringSessions = false;
  static async #expireSessions () {
    const days = parseFloat(Config.get('arkstoreExpireDays', 365));
    if (!(days > 0) || CronAPIs.#expiringSessions) { return; }
    CronAPIs.#expiringSessions = true;
    try {
      const deleted = await Db.expireSessions({ days });
      if (deleted?.length) {
        console.log(`Expired ${deleted.length} sessions indices older than ${days} days: ${deleted.join(', ')}`);
      }
    } catch (err) {
      console.log('ERROR - expiring old sessions', util.inspect(err));
    } finally {
      CronAPIs.#expiringSessions = false;
    }
  }

  // --------------------------------------------------------------------------
  static async #updatePrimaryViewer (force) {
    const previous = CronAPIs.#primaryViewer;
    CronAPIs.#primaryViewer = await Db.setQueriesNode(Config.nodeName(), force);
    if (previous !== CronAPIs.#primaryViewer) {
      if (!previous) {
        console.log('This node will process Periodic Queries (CRON) & Hunts, delayed by', internals.cronTimeout, 'seconds');
        // $internal for the dashboards, made by one viewer
        ShortcutAPIs.createInternalShortcut();
      } else {
        console.log('This node will no longer process Periodic Queries (CRON) & Hunts');
      }
    }
  }

  // --------------------------------------------------------------------------
  static async initialize (options) {
    setTimeout(CronAPIs.#expireSessions, 60 * 1000);
    setInterval(CronAPIs.#expireSessions, 60 * 60 * 1000);

    if (Config.get('cronQueries') === 'auto') {
      setTimeout(CronAPIs.#updatePrimaryViewer, 1000, false);
      setInterval(CronAPIs.#updatePrimaryViewer, 45 * 1000, false);
      setInterval(CronAPIs.#runPrimaryViewer, 60 * 1000);
    } else if (Config.get('cronQueries') === true) {
      setTimeout(CronAPIs.#updatePrimaryViewer, 1000, true);
      setInterval(CronAPIs.#updatePrimaryViewer, 45 * 1000, true);
      setInterval(CronAPIs.#runPrimaryViewer, 60 * 1000);
    } else if (!Config.getBool('multiES', false)) {
      const info = await Db.getQueriesNode();
      if (info.node === undefined) {
        console.log(`WARNING - No cronQueries=true found in ${Config.debug ? ArkimeConfig.configFile : 'config'}, one and only one node MUST have cronQueries=true set for cron/hunts to work`);
        // no primary viewer to make $internal, so each viewer tries (only
        // the first makes it, and racers keep the same one)
        ShortcutAPIs.createInternalShortcut();
      } else if (Date.now() - info.updateTime > 2 * 60 * 1000) {
        console.log(`WARNING - cronQueries=true node '${info.node}' hasn't checked in lately, cron/hunts might be broken`);
      }
    }
  }

  /**
   * A query to be run periodically that can perform actions on sessions that match the queries. The query runs against sessions delayed by 90 seconds to make sure all updates have been completed for that session.
   *
   * @typedef ArkimeQuery
   * @type {object}
   * @param {string} name - The name of the query
   * @param {boolean} enabled - Whether the query is enabled. If enabled, the query will run every 90 seconds.
   * @param {number} lpValue - The last packet timestamp that was searched. Used to query for the next group of sessions to search. Format is seconds since Unix EPOCH.
   * @param {number} lastRun - The time that the query was last run. Format is seconds since Unix EPOCH.
   * @param {number} count - The count of total sessions that have matched this query.
   * @param {number} lastCount - The count of sessions that have matched this query during its last run.
   * @param {string} query - The search expression to apply when searching for sessions.
   * @param {string} action=tag - The action to perform when sessions have matched. "tag" or "forward:clusterName".
   * @param {string} creator - The id of the user that created this query.
   * @param {string} tags - A comma separated list of tags to add to each session that matches this query.
   * @param {string} notifier - A comma separated list of notifier IDs to alert when there are matches for this query.
   * @param {number} lastNotified - The time that this query last sent a notification to the notifiers. Only notifies every 10 minutes. Format is seconds since Unix EPOCH.
   * @param {number} lastNotifiedCount - The count of sessions that matched since the last notification was sent.
   * @param {string} description - The description of this query.
   * @param {number} created - The time that this query was created. Format is seconds since Unix EPOCH.
   * @param {number} lastToggled - The time that this query was enabled or disabled. Format is seconds since Unix EPOCH.
   * @param {string} lastToggledBy - The user who last enabled or disabled this query.
   * @param {string} users - The list of userIds who have access to use this query.
   * @param {string} roles - The list of roles who have access to use this query.
   * @param {string} editRoles - The list of roles who have access to edit this query.
   */

  // --------------------------------------------------------------------------
  /**
   * GET - /api/crons
   *
   * Retrieves periodic queries a user can view.
   * @name /crons
   * @returns {ArkimeQuery[]} queries - A list of query objects.
   */
  static async getCrons (req, res) {
    if (!req.settingUser) {
      return res.serverError(403, 'Unknown user', 'api.crons.unknownUser');
    }

    const user = req.settingUser;
    if (user.settings === undefined) { user.settings = {}; }

    const roles = [...await user.getRoles()];

    let where = {
      $or: [
        { roles: { $in: roles } }, // shared via user role
        { editRoles: { $in: roles } }, // shared via edit role
        { users: user.userId }, // shared via userId
        { creator: user.userId } // created by this user
      ]
    };

    if (req.query.all && roles.includes('arkimeAdmin')) {
      where = null; // remove sharing restrictions
    }

    try {
      const data = await Db.searchQueries({ where, sort: { created: 'asc' }, size: 1000 });

      let queries = [];

      if (data?.data) {
        queries = data.data.map((item) => {
          const key = item.id;
          const result = item.doc;

          if (user.userId !== result.creator && !user.hasRole('arkimeAdmin')) {
            // remove sensitive information for users this query is shared with (except arkimeAdmin)
            delete result.users;
            delete result.roles;
            delete result.editRoles;
          } else {
            if (result.users) { // client expects a string
              result.users = result.users.join(',');
            }
          }

          // Convert comma-separated notifier string to array for client
          if (ArkimeUtil.isString(result.notifier)) {
            result.notifier = result.notifier.split(',');
          }

          result.key = key;
          return result;
        });
      }

      res.send(queries);
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/crons`, util.inspect(err, false, 50));
      return res.serverError(500, 'Error retrieving periodic queries', 'api.crons.retrieveFailed');
    }
  }

  // --------------------------------------------------------------------------
  /**
   * POST - /api/cron
   *
   * Create a new periodic query.
   * @name /cron
   * @param {number} since - Where the query starts: hours back from now, or -1 for the oldest session.
   * @param {number} startTime - Where the query starts, in seconds since Unix EPOCH. Used instead of since when given.
   * @returns {boolean} success - Whether the create operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   * @returns {ArkimeQuery} query - The new query
   */
  static async createCron (req, res) {
    if (!ArkimeUtil.isString(req.body.name)) {
      return res.serverError(403, 'Missing query name', 'api.crons.missingName');
    }
    if (!ArkimeUtil.isString(req.body.query)) {
      return res.serverError(403, 'Missing query expression', 'api.crons.missingExpression');
    }
    if (!ArkimeUtil.isString(req.body.action)) {
      return res.serverError(403, 'Missing query action', 'api.crons.missingAction');
    }
    if (!ArkimeUtil.isString(req.body.tags, CronAPIs.#raises(req) ? 0 : 1)) {
      return res.serverError(403, 'Missing query tag(s)', 'api.crons.missingTags');
    }

    if (req.body.roles !== undefined && !ArkimeUtil.isStringArray(req.body.roles)) {
      return res.serverError(403, 'Roles field must be an array of strings', 'api.crons.rolesMustBeArray');
    }

    if (req.body.editRoles !== undefined && !ArkimeUtil.isStringArray(req.body.editRoles)) {
      return res.serverError(403, 'Edit roles field must be an array of strings', 'api.crons.editRolesMustBeArray');
    }

    if (req.body.notifier !== undefined && !ArkimeUtil.isStringArray(req.body.notifier)) {
      return res.serverError(403, 'Notifier field must be an array of strings', 'api.crons.notifierMustBeArray');
    }

    if (!await Notifier.canUseNotifiers(req.user, req.body.notifier)) {
      return res.serverError(403, "You don't have access to one or more of these notifiers", 'api.crons.notifierNotAllowed');
    }

    if (req.body.users !== undefined && !ArkimeUtil.isString(req.body.users, 0)) {
      return res.serverError(403, 'Users field must be a string', 'api.crons.usersMustBeString');
    }

    const detection = await DetectionAPIs.raiseSettings(req, res);
    if (detection === false) { return; }

    // comma/newline separated value -> array of values
    let users = ArkimeUtil.commaOrNewlineStringToArray(req.body.users || '');
    users = await User.validateUserIds(users);
    req.body.users = users.validUsers;

    const doc = {
      doc: {
        enabled: true,
        name: req.body.name,
        tags: req.body.tags,
        users: req.body.users,
        roles: req.body.roles,
        query: req.body.query,
        action: req.body.action,
        editRoles: req.body.editRoles,
        created: Math.floor(Date.now() / 1000)
      }
    };
    if (detection) { doc.doc.detection = detection; }

    // Convert notifier array to comma-separated string for storage
    if (req.body.notifier && req.body.notifier.length > 0) {
      doc.doc.notifier = [...new Set(req.body.notifier)].join(',');
    }

    if (ArkimeUtil.isString(req.body.description)) {
      doc.doc.description = req.body.description;
    }

    const userId = req.settingUser.userId;

    let minTimestamp;
    try {
      const { body: data } = await Db.getMinValue(Db.getSessionIndices(true), '@timestamp');
      minTimestamp = Math.floor(data.aggregations.min.value / 1000);
    } catch (err) {
      minTimestamp = Math.floor(Date.now() / 1000);
    }

    // startTime (seconds) is an exact start, since is whole hours back, -1 for all
    // only a number or a string of digits, so a blank or true isn't taken as 0 or 1
    const st = req.body.startTime;
    const startTime = (typeof st === 'number' || (typeof st === 'string' && /^\d+$/.test(st))) ? Number(st) : NaN;
    if (Number.isInteger(startTime) && startTime >= 0) {
      doc.doc.lpValue = doc.doc.lastRun = Math.min(Math.floor(Date.now() / 1000), Math.max(minTimestamp, startTime));
    } else if (+req.body.since === -1) {
      doc.doc.lpValue = doc.doc.lastRun = minTimestamp;
    } else {
      doc.doc.lpValue = doc.doc.lastRun =
         Math.max(minTimestamp, Math.floor(Date.now() / 1000) - 60 * 60 * parseInt(req.body.since || '0', 10));
    }

    doc.doc.count = 0;
    doc.doc.creator = userId || 'anonymous';

    try {
      const id = await Db.createQuery(doc.doc);

      if (CronAPIs.#primaryViewer) { CronAPIs.processCronQueries(); }

      doc.doc.key = id;
      if (doc.doc.users) {
        doc.doc.users = doc.doc.users.join(',');
      }

      // Convert comma-separated notifier string to array for client
      if (ArkimeUtil.isString(doc.doc.notifier)) {
        doc.doc.notifier = doc.doc.notifier.split(',');
      }

      return res.json({
        success: true,
        query: doc.doc,
        text: 'Created query!',
        i18n: 'api.crons.created',
        invalidUsers: users.invalidUsers
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/cron`, util.inspect(err, false, 50));
      return res.serverError(500, 'Create query failed', 'api.crons.createFailed');
    }
  }

  // --------------------------------------------------------------------------
  /**
   * POST - /api/cron/:key
   *
   * Update a periodic query.
   * @name /cron/:key
   * @returns {boolean} success - Whether the update operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   * @returns {ArkimeQuery} query - The updated query object
   */
  static async updateCron (req, res) {
    const key = req.params.key;
    if (key === 'primary-viewer') {
      return res.serverError(403, 'Bad query key', 'api.crons.badKey');
    }
    if (!ArkimeUtil.isString(key)) {
      return res.serverError(403, 'Missing query key', 'api.crons.missingKey');
    }
    if (!ArkimeUtil.isString(req.body.name)) {
      return res.serverError(403, 'Missing query name', 'api.crons.missingName');
    }
    if (!ArkimeUtil.isString(req.body.query)) {
      return res.serverError(403, 'Missing query expression', 'api.crons.missingExpression');
    }
    if (!ArkimeUtil.isString(req.body.action)) {
      return res.serverError(403, 'Missing query action', 'api.crons.missingAction');
    }
    // Empty tags are checked against the query's detection setting once it's read
    if (!ArkimeUtil.isString(req.body.tags, 0)) {
      return res.serverError(403, 'Missing query tag(s)', 'api.crons.missingTags');
    }

    if (req.body.roles !== undefined && !ArkimeUtil.isStringArray(req.body.roles)) {
      return res.serverError(403, 'Roles field must be an array of strings', 'api.crons.rolesMustBeArray');
    }

    if (req.body.editRoles !== undefined && !ArkimeUtil.isStringArray(req.body.editRoles)) {
      return res.serverError(403, 'Edit roles field must be an array of strings', 'api.crons.editRolesMustBeArray');
    }

    if (req.body.notifier !== undefined && !ArkimeUtil.isStringArray(req.body.notifier)) {
      return res.serverError(403, 'Notifier field must be an array of strings', 'api.crons.notifierMustBeArray');
    }

    if (req.body.users !== undefined && !ArkimeUtil.isString(req.body.users, 0)) {
      return res.serverError(403, 'Users field must be a string', 'api.crons.usersMustBeString');
    }

    // comma/newline separated value -> array of values
    let users = ArkimeUtil.commaOrNewlineStringToArray(req.body.users || '');
    users = await User.validateUserIds(users);
    req.body.users = users.validUsers;

    const doc = {
      doc: {
        description: '',
        name: req.body.name,
        tags: req.body.tags,
        users: req.body.users,
        roles: req.body.roles,
        query: req.body.query,
        action: req.body.action,
        enabled: req.body.enabled,
        editRoles: req.body.editRoles
      }
    };

    // Convert notifier array to comma-separated string for storage
    if (req.body.notifier && req.body.notifier.length > 0) {
      doc.doc.notifier = [...new Set(req.body.notifier)].join(',');
    } else {
      doc.doc.notifier = '';
    }

    if (ArkimeUtil.isString(req.body.description)) {
      doc.doc.description = req.body.description;
    }

    try {
      const cron = await Db.getQuery(key);
      if (!cron) {
        return res.serverError(404, 'Unknown resource', 'api.crons.unknownResource');
      }
      if (!req.body.tags && !CronAPIs.#raises(req, cron)) {
        return res.serverError(403, 'Missing query tag(s)', 'api.crons.missingTags');
      }

      // the owner or editRoles may have changed since checkResourceAccess read it
      const settingUser = req.settingUser || req.user;
      if (!req.user.hasRole(Auth.appAdminRole) && !(cron.creator && cron.creator === settingUser.userId) && !settingUser.hasRole(cron.editRoles)) {
        return res.serverError(403, 'Permission denied', 'api.users.permissionDenied');
      }

      const detection = await DetectionAPIs.raiseSettings(req, res, cron.detection);
      if (detection === false) { return; }
      if (detection) { doc.doc.detection = detection; }

      // What a query that raises detections matches is shown to everyone, changing it needs the same permission as turning them on
      if ((detection ?? cron.detection)?.enabled && (req.body.query !== cron.query || req.body.name !== cron.name) && !DetectionAPIs.canRaise(req.user)) {
        req.user?.logRoleFailure(internals.detectionsCreateRoles);
        return res.serverError(403, 'Need permission to raise detections', 'api.detections.raiseNotAllowed');
      }

      // Only notifiers being added, an editor resaving a cron keeps the ones already on it
      const current = Array.isArray(cron.notifier) ? cron.notifier : ArkimeUtil.isString(cron.notifier) ? cron.notifier.split(',') : [];
      if (!await Notifier.canUseNotifiers(req.user, req.body.notifier?.filter(id => !current.includes(id)))) {
        return res.serverError(403, "You don't have access to one or more of these notifiers", 'api.crons.notifierNotAllowed');
      }

      // sets the owner if it has changed
      doc.doc.creator ??= req.body.creator;
      if (!await User.setOwner(req, res, doc.doc, cron, 'creator')) {
        return;
      }

      // new owner must re-enable and re-share edit, so a query can't run with someone else's access unreviewed
      if (doc.doc.creator !== cron.creator) {
        doc.doc.enabled = false;
        doc.doc.editRoles = [];
      }

      if (doc.doc.enabled !== cron.enabled) { // the query was enabled or disabled
        doc.doc.lastToggledBy = req.settingUser.userId;
        doc.doc.lastToggled = Math.floor(Date.now() / 1000);
      }

      const query = { // last object property overwrites the previous one
        ...cron,
        ...doc.doc
      };

      try {
        await Db.updateQuery(key, doc.doc);
      } catch (err) {
        console.log(`ERROR - ${req.method} /api/cron/%s`, ArkimeUtil.sanitizeStr(key), util.inspect(err, false, 50));
      }

      if (CronAPIs.#primaryViewer) { CronAPIs.processCronQueries(); }

      query.key = key;
      if (query.users) {
        query.users = query.users.join(',');
      }

      // Convert comma-separated notifier string to array for client
      if (ArkimeUtil.isString(query.notifier)) {
        query.notifier = query.notifier.split(',');
      }

      return res.json({
        query,
        success: true,
        text: 'Updated periodic query!',
        i18n: 'api.crons.updated',
        invalidUsers: users.invalidUsers
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/cron/%s`, ArkimeUtil.sanitizeStr(key), util.inspect(err, false, 50));
      return res.serverError(403, 'Periodic query update failed', 'api.crons.updateFailed');
    }
  }

  // --------------------------------------------------------------------------
  /**
   * DELETE - /api/cron/:key
   *
   * Delete a periodic query.
   * @name /cron/:key
   * @returns {boolean} success - Whether the delete operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async deleteCron (req, res) {
    const key = req.params.key;

    if (key === 'primary-viewer') {
      return res.serverError(403, 'Bad query key', 'api.crons.badKey');
    }

    if (!ArkimeUtil.isString(key)) {
      return res.serverError(403, 'Missing periodic query key', 'api.crons.missingKey');
    }

    try {
      await Db.deleteQuery(key);
      res.json({
        success: true,
        text: 'Deleted periodic query successfully',
        i18n: 'api.crons.deleted'
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/cron/%s`, ArkimeUtil.sanitizeStr(key), util.inspect(err, false, 50));
      return res.serverError(500, 'Delete periodic query failed', 'api.crons.deleteFailed');
    }
  }

  // --------------------------------------------------------------------------
  static #raises (req, cron) {
    const d = req.body?.detection ?? cron?.detection;
    return d?.enabled === true || d?.enabled === 'true';
  }

  // --------------------------------------------------------------------------
  static #qlworking = {};
  static async #sendSessionsListQL (pOptions, list) {
    if (!list) {
      return;
    }

    // Keyed by session node, which sensors write
    const nodes = Object.create(null);

    for (const item of list) {
      // Both end up in the signed path and ids body sent to the remote node
      if (!ViewerUtils.isSafeSegment(item.node) || !ViewerUtils.isSafeSegment(item.id)) {
        console.log('ERROR - cron send skipping session with a bad node or id');
        continue;
      }
      if (!nodes[item.node]) {
        nodes[item.node] = [];
      }
      nodes[item.node].push(item.id);
    }

    const keys = Object.keys(nodes);

    await async.eachLimit(keys, 15, async (node) => {
      const isLocal = await ViewerUtils.isLocalView(node);

      if (isLocal) {
        // Send from this node
        for (const item of nodes[node]) {
          const options = {
            id: item,
            nodeName: node
          };
          Db.merge(options, pOptions);

          await internals.sendSessionQueue.push(options);
        }
      } else {
        // Send from remote node, over its packet portal when it has one -- a
        // portal node cannot be dialed directly
        let viewUrl, client, reqOptions;
        try {
          const portal = await ViewerUtils.portalRequest(node);
          if (portal) {
            ({ viewUrl, client } = portal);
            reqOptions = { method: 'POST', ...portal.options };
          } else {
            ({ viewUrl, client } = await ViewerUtils.getViewUrl(node));
            reqOptions = {
              method: 'POST',
              agent: client === http ? internals.httpAgent : internals.httpsAgent
            };
            ViewerUtils.addCaTrust(reqOptions, node);
          }
        } catch (err) {
          console.log("ERROR - Couldn't reach node for sendSession node=", node, '\nerror=', err);
          return;
        }

        let sendPath = `api/sessions/${node}/send?saveId=${pOptions.saveId}&remoteCluster=${pOptions.cluster}`;
        if (pOptions.tags) { sendPath += `&tags=${pOptions.tags}`; }
        const url = new URL(sendPath, viewUrl);

        // Sign the path exactly as the remote node will see it in req.url
        Auth.addS2SAuth(reqOptions, pOptions.user, node, url.pathname + (url.search ?? ''));

        await new Promise((resolve) => {
          const preq = client.request(url, reqOptions, (pres) => {
            pres.on('data', (chunk) => {
              CronAPIs.#qlworking[url.pathname] = 'data';
            });
            pres.on('end', () => {
              delete CronAPIs.#qlworking[url.pathname];
              resolve();
            });
          });
          preq.on('error', (e) => {
            delete CronAPIs.#qlworking[url.pathname];
            console.log("ERROR - Couldn't proxy sendSession request=", url, '\nerror=', e);
            resolve();
          });
          preq.setHeader('content-type', 'application/x-www-form-urlencoded');
          preq.write('ids=' + encodeURIComponent(nodes[node].join(',')));
          preq.end();
          CronAPIs.#qlworking[url.pathname] = 'sent';
        });
      }
    });
  }

  // --------------------------------------------------------------------------
  /* Process a single cron query.  At max it will process 24 hours worth of data
   * to give other queries a chance to run.  Because it's timestamp based and not
   * lastPacket based since 1.0 it now searches all indices each time.
   */
  static async #processCronQuery (cq, options, query, endTime) {
    if (Config.debug > 2) {
      console.log('CRON', cq.name, cq.creator, '- processCronQuery(', cq, options, query, endTime, ')');
    }

    let singleEndTime;
    let count = 0;

    // Process at most 24 hours
    singleEndTime = Math.min(endTime, cq.lpValue + 24 * 60 * 60);
    query.query.bool.filter[0] = { range: { '@timestamp': { gte: cq.lpValue * 1000, lt: singleEndTime * 1000 } } };

    if (Config.debug > 2) {
      console.log('CRON', cq.name, cq.creator, '- start:', new Date(cq.lpValue * 1000), 'stop:', new Date(singleEndTime * 1000), 'end:', new Date(endTime * 1000), 'remaining runs:', ((endTime - singleEndTime) / (24 * 60 * 60.0)));
    }

    try {
      for await (const chunk of Db.searchSessionsIterator(Db.getSessionIndices(true), query)) {
        const ids = [];
        const hits = chunk.hits.hits;
        count += hits.length;

        if (hits.length === 0) { continue; }

        let i, ilen;
        if (cq.action.indexOf('forward:') === 0) {
          for (i = 0, ilen = hits.length; i < ilen; i++) {
            ids.push({ id: Db.session2Sid(hits[i]), node: hits[i]._source.node });
          }

          await CronAPIs.#sendSessionsListQL(options, ids);
        } else if (cq.action.indexOf('tag') === 0 && options.tags) {
          for (i = 0, ilen = hits.length; i < ilen; i++) {
            ids.push(Db.session2Sid(hits[i]));
          }

          if (Config.debug > 1) {
            console.log('CRON', cq.name, cq.creator, '- Updating tags:', ids.length);
          }

          const tags = options.tags.split(',');
          await new Promise((resolve) => {
            SessionAPIs.sessionsListFromIds(null, ids, ['tags', 'node'], (err, list) => {
              SessionAPIs.addTagsList(tags, list, resolve);
            });
          });
        } else if (cq.action.indexOf('tag') !== 0) {
          console.log('CRON - Unknown action', cq);
        }

        if (options.detection) {
          await DetectionAPIs.raise({
            kind: 'query',
            sourceId: options.qid,
            source: cq,
            definition: { expression: cq.query },
            hits: hits.map(hit => ({ sessionId: Db.session2Sid(hit), session: hit._source }))
          });
        }

        if (hits.length > 0) {
          const doc = { doc: { count: (cq.count || 0) + count } };
          try {
            await Db.updateQuery(options.qid, doc.doc);
          } catch (err) {
            console.log('ERROR CRON - updating query', err);
          }
        }
      }
    } catch (err) {
      console.log('CRON - cronQuery error', err, 'for', cq);
    }

    Db.refresh('sessions*');
    if (Config.debug > 1) {
      console.log('CRON', cq.name, cq.creator, '- Continue process', singleEndTime, endTime);
    }

    return { count, lpValue: singleEndTime };
  }

  // --------------------------------------------------------------------------
  // Runs outside any request that started it, so a client going away can't stop it
  static processCronQueries () {
    return Db.asApp(() => CronAPIs.#processCronQueries());
  }

  static #processCronQueries () {
    if (CronAPIs.#cronRunning) {
      console.log('CRON - processQueries already running', CronAPIs.#qlworking);
      return;
    }
    CronAPIs.#cronRunning = true;
    if (Config.debug) {
      console.log('CRON - cronRunning set to true');
    }

    let repeat;
    async.doWhilst(async () => {
      repeat = false;
      try {
        const data = await Db.searchQueries({ size: 1000 });

        const queries = {};
        for (const item of data.data) {
          queries[item.id] = item.doc;
        }

        // Delayed by the max Timeout
        const endTime = Math.floor(Date.now() / 1000) - internals.cronTimeout;

        // Go thru the queries, fetch the user, make the query
        for (const qid of Object.keys(queries)) {
          const cq = queries[qid];
          let cluster = null;

          if (Config.debug > 1) {
            console.log('CRON - Running', qid, cq);
          }

          if (!cq.enabled || endTime < cq.lpValue) {
            continue;
          }

          if (cq.action.indexOf('forward:') === 0) {
            cluster = cq.action.substring(8);
          }

          const user = await ViewerUtils.getUserCacheIncAnon(cq.creator);
          if (!user) {
            console.log(`CRON - User ${cq.creator} doesn't exist`);
            continue;
          }
          if (!user.enabled) {
            console.log(`CRON - User '${cq.creator}' has been disabled on users tab, either delete their cron jobs or enable them`);
            continue;
          }
          if (user.getPermission('disableCron') === true) {
            if (Config.debug) {
              console.log(`CRON - User '${cq.creator}' has disableCron set, skipping '${cq.name}', either transfer their cron jobs or clear disableCron`);
            }
            continue;
          }

          const options = {
            user,
            cluster,
            saveId: Config.nodeName() + '-' + new Date().getTime().toString(36),
            tags: (cq.tags ?? '').replace(/[^-a-zA-Z0-9_:,]/g, '').split(',').filter(t => t).join(','),
            qid
          };

          if (cq.detection?.enabled) {
            const instead = options.tags ? 'it only tags' : 'it does nothing';
            if (!await DetectionAPIs.raiseSupported()) {
              CronAPIs.#warnOnce(`raise-${qid}`, `CRON - '${cq.name}' raises detections, which needs database version 92, run 'db/db.pl <host:port> upgrade', ${instead}`);
            } else if (!DetectionAPIs.canRaise(user)) {
              CronAPIs.#warnOnce(`raise-${qid}`, `CRON - '${cq.name}' raises detections but its creator '${cq.creator}' isn't in detectionsCreateRoles, ${instead}`);
            } else {
              CronAPIs.#warned.delete(`raise-${qid}`);
              options.detection = true;
            }
          }

          let shortcuts;
          try { // try to fetch shortcuts
            shortcuts = await Db.getShortcutsCache(user);
          } catch (err) { // don't need to do anything, there will just be no
            // shortcuts sent to the parser. but still log the error.
            console.log('ERROR CRON - fetching shortcuts cache when processing periodic query', err);
          }

          // always complete building the query regardless of shortcuts
          arkimeparser.parser.yy = {
            emailSearch: user.getPermission('emailSearch') === true,
            fieldsMap: Config.getFieldsMap(),
            dbFieldsMap: Config.getDBFieldsMap(),
            prefix: internals.prefix,
            shortcuts,
            defaultShortcuts: internals.defaultShortcuts,
            shortcutTypeMap: internals.shortcutTypeMap
          };

          const query = {
            from: 0,
            size: 10000000, // >10000 forces searchSessionsIterator to scroll ALL hits in the window (2000/chunk)
            query: { bool: { filter: [{}] } },
            _source: options.detection ? ['_id', ...DetectionWriter.SESSION_FIELDS] : ['_id', 'node']
          };

          try {
            query.query.bool.filter.push(arkimeparser.parse(cq.query));
          } catch (e) {
            console.log("CRON - Couldn't compile periodic query expression", cq, e);
            continue;
          }

          if (user.getExpressions().length > 0) {
            try {
              // Expression was set by admin, so assume email search ok
              arkimeparser.parser.yy.emailSearch = true;
              for (const expression of user.getExpressions()) {
                query.query.bool.filter.push(arkimeparser.parse(expression));
              }
            } catch (e) {
              console.log("CRON - Couldn't compile user forced expression", user.getExpression(), e);
              continue;
            }
          }

          await BuildQuery.lookupQueryItems(query.query.bool.filter);
          const { count, lpValue } = await Db.asJob('cron', cq.creator, () => CronAPIs.#processCronQuery(cq, options, query, endTime));

          if (Config.debug > 1) {
            console.log('CRON - setting lpValue', new Date(lpValue * 1000));
          }
          // Do the OpenSearch/Elasticsearch update
          const doc = {
            doc: {
              lpValue,
              lastRun: Math.floor(Date.now() / 1000),
              count: (cq.count || 0) + count,
              lastCount: count
            }
          };

          try {
            await Db.updateQuery(qid, doc.doc);
          } catch (err) {
            console.log('ERROR CRON - updating query', err);
          }
          if (lpValue !== endTime) { repeat = true; }

          // issue alert via notifier(s) if the count has changed and it has been at least 10 minutes
          if (cq.notifier && count && cq.count !== doc.doc.count &&
            (!cq.lastNotified || (Math.floor(Date.now() / 1000) - cq.lastNotified >= 600))) {
            const newMatchCount = cq.lastNotifiedCount ? (doc.doc.count - cq.lastNotifiedCount) : doc.doc.count;
            doc.doc.lastNotifiedCount = doc.doc.count;
            doc.doc.lastNotified = Math.floor(Date.now() / 1000);

            let urlPath = 'sessions?expression=';
            const tags = options.tags ? options.tags.split(',') : []; // sanitized, cq.tags is raw user input
            for (let t = 0, tlen = tags.length; t < tlen; t++) {
              const tag = tags[t];
              urlPath += `tags%20%3D%3D%20${tag}`; // encoded ' == '
              if (t !== tlen - 1) { urlPath += '%20%26%26%20'; } // encoded ' && '
            }
            if (!tags.length) { urlPath += `detection.rule%20%3D%3D%20query.${encodeURIComponent(qid)}`; }

            const message = `
*${ArkimeUtil.safeStr(cq.name)}* periodic query match alert:
*${newMatchCount} new* matches
*${doc.doc.count} total* matches
${Config.arkimeWebURL()}${urlPath}${cq.description ? '\n' + ArkimeUtil.safeStr(cq.description) : ''}
            `;

            Db.refresh('*'); // Before sending alert make sure everything has been refreshed

            Notifier.issueAlerts(cq.notifier, message);

            // persist the notification state so the 10-minute throttle works
            try {
              await Db.updateQuery(qid, {
                lastNotified: doc.doc.lastNotified,
                lastNotifiedCount: doc.doc.lastNotifiedCount
              });
            } catch (err) {
              console.log('ERROR CRON - updating lastNotified', err);
            }
          }
        }

        if (Config.debug > 1) {
          console.log('CRON - Finished one pass of all crons');
        }
      } catch (err) {
        CronAPIs.#cronRunning = false;
        console.log('CRON - processCronQueries', err);
      }
    }, async () => {
      if (Config.debug > 1) {
        console.log('CRON - Process again: ', repeat);
      }
      return repeat;
    }).then(() => {
      if (Config.debug) {
        console.log('CRON - Should be up to date');
      }
      CronAPIs.#cronRunning = false;
    }).catch((err) => {
      console.log('CRON - Error:', err);
      CronAPIs.#cronRunning = false;
    });
  }
}

module.exports = CronAPIs;
const HuntAPIs = require('./apiHunts');
