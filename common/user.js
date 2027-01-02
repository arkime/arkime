/******************************************************************************/
/* user.js  -- common User interface and DB implementations
 *
 * Copyright Yahoo Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';
const util = require('util');
const cryptoLib = require('crypto');
const { LRUCache } = require('lru-cache');
const { AsyncLocalStorage } = require('async_hooks');
const otplib = require('otplib');
const QRCode = require('qrcode');

// Use map for security
const systemRolesMapping = new Map([
  ['superAdmin', ['usersAdmin', 'arkimeAdmin', 'arkimeUser', 'parliamentAdmin', 'parliamentUser', 'wiseAdmin', 'wiseUser', 'cont3xtAdmin', 'cont3xtUser', 'dbAdmin', 'mcpUser']],
  ['usersAdmin', []],
  ['arkimeAdmin', ['arkimeUser']],
  ['arkimeUser', []],
  ['mcpUser', []],
  ['parliamentAdmin', ['parliamentUser']],
  ['parliamentUser', []],
  ['wiseAdmin', ['wiseUser']],
  ['wiseUser', []],
  ['cont3xtAdmin', ['cont3xtUser']],
  ['cont3xtUser', []],
  ['dbAdmin', []]
]);

const adminRoles = ['usersAdmin', 'arkimeAdmin', 'parliamentAdmin', 'wiseAdmin', 'cont3xtAdmin', 'dbAdmin'];
const adminRolesWithSuper = ['superAdmin', 'usersAdmin', 'arkimeAdmin', 'parliamentAdmin', 'wiseAdmin', 'cont3xtAdmin', 'dbAdmin'];

const searchColumns = [
  'userId', 'userName', 'expression', 'enabled',
  'webEnabled', 'headerAuthEnabled', 'emailSearch', 'removeEnabled', 'packetSearch',
  'hideStats', 'hideFiles', 'hidePcap', 'disablePcapDownload', 'disableCron', 'hideDetections', 'hideFeatherprint', 'welcomeMsgNum',
  'lastUsed', 'timeLimit', 'roles', 'roleAssigners'
];

const allSettingColumns = [ 'emailSearch', 'removeEnabled', 'packetSearch', 'hideStats', 'hideFiles', 'hidePcap', 'disablePcapDownload', 'disableCron', 'hideDetections', 'hideFeatherprint'];

// What the Users page gives a new user, and what a superAdmin gets for anything its own record leaves unset
const DEFAULT_PERMISSIONS = Object.freeze({
  emailSearch: false,
  removeEnabled: false,
  packetSearch: true,
  hideStats: false,
  hideFiles: false,
  hidePcap: false,
  disablePcapDownload: false,
  disableCron: false,
  hideDetections: false,
  hideFeatherprint: false
});

let readOnly = false;
let getCurrentUserCB;

const userIdRegexp = /[^@\w.-]/;

/******************************************************************************/
// User class
/******************************************************************************/
// Who the viewers' own tokens are from, see multiesViewer.js and portalUsers.js
const VIEWER_USERS = new Set(['multies:', 'packetPortal:users']);

class User {
  static lastUsedMinInterval = 60 * 1000;
  static #noLastUsed = new AsyncLocalStorage();

  static #userCacheTimeout = 5 * 1000;
  static #usersCache = new Map();
  static #unexpandedCache = new Map(); // roles as stored, for expanding the users and roles that have them
  static #rolesCache = { _timeStamp: 0 };
  static #implementation;
  static #dbUrl;
  static #dynamicRolesFuncs;
  static #totpPendingSecrets = new LRUCache({ max: 1000, ttl: 5 * 60 * 1000 });
  static #totpAttempts = new LRUCache({ max: 1000, ttl: 60 * 1000 });
  static #totpMaxAttempts = 5;
  static #totpLastSteps = new LRUCache({ max: 10000, ttl: 5 * 60 * 1000 }); // userId => time step of the last code used
  static #totpOptions = {
    algorithm: 'sha1',
    digits: 6,
    period: 30,
    epochTolerance: 30 // ±1 time step (30s) for clock drift
  };

  /**
   * Initialize the User subsystem
   * @param {string} options.url The url that represents which DB implementation to use
   * @param {boolean} options.readOnly=false If true don't set the last used time
   * @param {function} options.getCurrentUserCB Optional function that can modify a user object when fetching
   * @param {boolean} options.noUsersCheck=false If true don't check if the users DB is empty
   *
   */
  static initialize (options) {
    if (ArkimeConfig.debug > 1) {
      console.log('User.initialize', options);
    }
    readOnly = options.readOnly ?? false;
    getCurrentUserCB = options.getCurrentUserCB;

    const url = options.url ?? (Array.isArray(options.node) ? options.node[0] : options.node);
    User.#dbUrl = url;

    User.#implementation = new UserDbImplementation({ ...options, url });
    // A backend can only be for reading, like the viewer's portal://
    if (User.#implementation.connection().readOnly) { readOnly = true; }

    if (!options.noUsersCheck && !Auth.isAnonymousMode()) {
      setImmediate(async () => {
        try {
          const count = await User.numberOfUsers();
          if (count === 0) {
            console.log('WARNING\nWARNING - No users are defined, use `/opt/arkime/bin/arkime_add_user.sh` to add one\nWARNING');
          }
        } catch (err) {
          console.log('WARNING - Couldn\'t count users', ArkimeUtil.sanitizeStr(err?.message ?? String(err)));
        }
      });
    }

    if (ArkimeConfig.get('demoMode', false) !== false) {
      console.log('WARNING - the demoMode setting has been removed, put a shared instance behind an external identity provider instead');
    }

    const userRoleMappings = ArkimeConfig.getSection('user-role-mappings');
    if (userRoleMappings) {
      User.#dynamicRolesFuncs = new Map();
      for (const [role, func] of Object.entries(userRoleMappings)) {
        if (!systemRolesMapping.has(role) && !role.startsWith('role:')) {
          console.log(`ERROR - user-role-mappings ${role} must start with role: or be a system role`);
          process.exit(1);
        }
        try {
          User.#dynamicRolesFuncs.set(role, ArkimeUtil.safeExpression(func, 'vals'));
        } catch (e) {
          console.log(`ERROR - user-role-mappings '${role}': ${e.message}`);
          process.exit(1);
        }
      }
    }
  }

  /**
   * Copy of a user that is safe to log, without the password hash, TOTP secret or cont3xt keys
   */
  static forLog (user) {
    if (!user || typeof user !== 'object') { return user; }
    const copy = { ...user };
    delete copy.passStore;
    delete copy.totpSecret;
    delete copy.cont3xt;
    return copy;
  }

  /**
   * Flush any in memory data
   */
  static flushCache () {
    User.#usersCache.clear();
    User.#unexpandedCache.clear();
    User.#rolesCache = { _timeStamp: 0 };
  }

  /**
   * Delete userId from cache
   * @param {string} userId to delete from cache
   */
  static deleteCache (userId) {
    User.#usersCache.delete(userId);
    User.#unexpandedCache.delete(userId);
  }

  // Users db schema version, undefined when unknown (non-ES implementations)
  static getSchemaVersion () {
    if (User.#implementation.getSchemaVersion) {
      return User.#implementation.getSchemaVersion();
    }
    return undefined;
  }

  // The same once it has been read at startup
  static async loadedSchemaVersion () {
    return (await User.#implementation.loadedSchemaVersion?.()) ?? User.getSchemaVersion();
  }

  // User fields and the db version that maps them (6.9.3 maps disableCron at 86)
  static #NEW_USER_FIELDS = Object.freeze({ disableCron: 90, hideDetections: 91, hideFeatherprint: 91 });

  // An older db's strict mapping refuses them: drop the ones not turned on, and an error for one
  // that is. One the stored user already has is mapped.
  static #dropNewFields (fields, stored) {
    const version = User.getSchemaVersion();
    if (version === undefined) { return undefined; }
    for (const [f, min] of Object.entries(User.#NEW_USER_FIELDS)) {
      if (version >= min || stored?.[f] !== undefined) { continue; }
      if (fields[f] === true) { return new Error(`${f} needs database version ${min}, run 'db/db.pl <host:port> upgrade' and restart`); }
      delete fields[f];
    }
    return undefined;
  }

  static getDbUrl () {
    return User.#dbUrl;
  }

  /**
   * The prefix the users db tables use
   */
  static getDbPrefix () {
    return User.#implementation?.getPrefix();
  }

  /**
   * True when the users db is read only, like a multi viewer reading it through multies
   */
  static isReadOnly () {
    return readOnly;
  }

  /**
   * A connection to the users db for another module's collections, undefined when there is no users db
   * @param prefix defaults to the users prefix
   */
  static dbConnect (prefix) {
    return User.#implementation?.connection(prefix === undefined ? undefined : ArkimeUtil.formatPrefix(prefix));
  }

  /**
   * Exits when the users db's schema is older than minVersion, a db without a schema version passes
   */
  static async checkSchemaVersion (minVersion) {
    return User.#implementation?.connection().schemaVersion?.(minVersion);
  }

  /**
   * Return a user checking cache first. Supports both promise and cb.
   * @param userId the user to fetch
   * @param cb the callback to use in cb mode
   */
  static async getUserCache (userId, cb) {
    // If we have the cache just cb/return it
    const entry = User.#usersCache.get(userId);
    if (entry && entry._timeStamp > Date.now() - User.#userCacheTimeout) {
      if (cb) {
        return cb(null, entry.user);
      } else {
        return entry.user;
      }
    }

    // Promise version
    if (!cb) {
      return new Promise((resolve, reject) => {
        User.getUser(userId, (err, user) => {
          if (err) { return reject(err); }
          if (!user) { return resolve(user); }

          User.#usersCache.set(userId, { _timeStamp: Date.now(), user });
          return resolve(user);
        });
      });
    }

    // CB version
    User.getUser(userId, (err, user) => {
      if (err || !user) {
        return cb(err, user);
      }

      User.#usersCache.set(userId, { _timeStamp: Date.now(), user });
      cb(null, user);
    });
  }

  // A role without its own roles expanded, so expanding a circular one ends
  static async #getUnexpandedRole (roleId) {
    const entry = User.#unexpandedCache.get(roleId);
    if (entry && entry._timeStamp > Date.now() - User.#userCacheTimeout) { return entry.role; }

    const role = await new Promise((resolve, reject) => {
      User.#loadUser(roleId, (err, user) => err ? reject(err) : resolve(user));
    });
    if (role) {
      cleanUser(role);
      User.#unexpandedCache.set(roleId, { _timeStamp: Date.now(), role });
    }
    return role;
  }

  /******************************************************************************/
  // Static methods the Implementation must have
  /******************************************************************************/

  /**
   * Flush anything to disk and refresh any index
   */
  static flush (cluster) {
    if (User.#implementation.flush) {
      return User.#implementation.flush(cluster);
    }
  }

  /**
   * Close the DB if needed
   */
  static close () {
    if (User.#implementation.close) {
      return User.#implementation.close();
    }
  }

  /**
   * search against user index, promise only
   * @param query.from first index
   * @param query.size number of items
   * @param query.filter search userId userName for; a leading ! excludes users that have a matching role (when "roles" is in searchFields)
   * @param query.sortField the field to sort on, default userId
   * @param query.sortDescending sort descending, default false
   * @param query.noRoles filters out users with ids starting with 'role:', default false
   * @param query.searchFields array of fields (with options "userName", "userId", & "roles") to be used in filter
   * @returns {number} total - The total number of matching users
   * @returns {Promise<{error: Error} | {users: ArkimeUser[], total: number}>} users - The users in the from->size section
   */
  static searchUsers (query) {
    if (query.size > 10000) {
      return { error: 'Max of 10000 users' };
    }
    return User.#implementation.searchUsers(query);
  }

  /**
   * Return ALL users with their full raw data, including sensitive fields such
   * as passStore and cont3xt keys. Unlike searchUsers/getUser this does NOT
   * clean, filter, or expand roles. Intended for admin/maintenance tasks that
   * need the stored document as-is (e.g. re-encrypting after a passwordSecret
   * change). Pair with updateUser to write changes back.
   * @returns {Promise<Array>} every stored user/role document, unmodified
   */
  static getAllUsers () {
    return User.#implementation.getAllUsers();
  }

  /**
   * @private
   * Create a user from thin air!
   */

  static async #makeRegressionUser (userId) {
    if (!Auth.regressionTests) {
      process.exit(1);
    }

    // Skip Auto Create - SAC users. This means when in regression mode we don't
    // auto create these users, this is usually needed for special tests.
    if (userId.startsWith('sac-') || userId.startsWith('role:sac-')) {
      return undefined;
    }

    const user = Object.assign(new User(), {
      userId,
      enabled: true,
      webEnabled: true,
      headerAuthEnabled: false,
      emailSearch: true,
      removeEnabled: true,
      packetSearch: true,
      settings: {},
      welcomeMsgNum: 1
    });

    user.#allSettings = {
      emailSearch: true,
      removeEnabled: true,
      packetSearch: true
    };

    if (userId === 'superAdmin') {
      user.roles = ['superAdmin'];
    } else if (userId === 'anonymous') {
      user.roles = ['arkimeAdmin', 'cont3xtUser', 'dbAdmin', 'parliamentUser', 'usersAdmin', 'wiseUser'];
    } else {
      user.roles = ['arkimeUser', 'cont3xtUser', 'parliamentUser', 'wiseUser'];
    }
    await User.setUser(userId, user);
    return user;
  }

  /**
   * Return a user from DB, callback only
   */
  static getUser (userId, cb) {
    User.#loadUser(userId, async (err, user) => {
      if (err || !user) { return cb(err, undefined); }
      return cb(null, await User.#finishUser(user));
    });
  }

  // The stored user, nothing expanded
  static #loadUser (userId, cb) {
    User.#implementation.getUser(userId, async (err, data) => {
      let user;
      if (err || !data) {
        if (Auth.regressionTests) {
          user = await User.#makeRegressionUser(userId);
          if (!user) {
            console.log(`Not making regression user ${userId}`);
            return cb(undefined, undefined);
          }
        } else {
          return cb(err, undefined);
        }
      } else {
        user = Object.assign(new User(), data);
      }

      return cb(null, user);
    });
  }

  static async #finishUser (user) {
    cleanUser(user);
    user.settings = user.settings ?? {};
    await user.expandFromRoles();
    if (readOnly) {
      user.roles = user.roles.filter(role => role === 'usersAdmin');
    }
    return user;
  }

  /**
   * Number of users we know about
   */
  static numberOfUsers () {
    return User.#implementation.numberOfUsers();
  }

  /**
   * Delete user
   */
  static deleteUser (userId) {
    User.deleteCache(userId);
    return User.#implementation.deleteUser(userId);
  }

  /**
   * Set user, callback only
   */
  static setUser (userId, user, cb) {
    // Save with usersAdmin role if needed
    if (user.createEnabled) {
      if (user.roles === undefined) {
        user.roles = ['usersAdmin'];
      } else if (!user.roles.includes('usersAdmin')) {
        user.roles.push('usersAdmin');
      }
    }

    // Maintain compatibility for now
    if (user.roles !== undefined) {
      user.createEnabled = user.roles.includes('usersAdmin');
    }

    // Make sure views/notifiers are no longer part of user
    // db.pl should have moved already
    delete user.views;
    delete user.notifiers;

    User.deleteCache(userId);
    const tooOld = User.#dropNewFields(user);
    if (tooOld) { return cb ? cb(tooOld) : Promise.reject(tooOld); }
    if (cb) {
      User.#implementation.setUser(userId, user, (err, boo) => {
        cb(err, boo);
      });
    } else {
      return new Promise((resolve, reject) => {
        User.#implementation.setUser(userId, user, (err, boo) => {
          if (err) { return reject(err); }
          resolve(boo);
        });
      });
    }
  }

  /**
   * A field set to this in updateUser or saveFields is removed, an undefined one is left alone
   */
  static get UNSET_FIELD () { return ArkimeDb.UNSET; }

  /**
   * Update some fields of a stored user. Returns false when there is no stored user.
   */
  static async updateUser (userId, fields) {
    if (Array.isArray(fields.roles)) {
      fields = { ...fields, createEnabled: fields.roles.includes('usersAdmin') };
    } else if (fields.roles === User.UNSET_FIELD) {
      fields = { ...fields, createEnabled: User.UNSET_FIELD };
    }
    fields = { ...fields };
    const tooOld = User.#dropNewFields(fields);
    if (tooOld) { throw tooOld; }
    User.deleteCache(userId);
    return User.#implementation.updateUser(userId, fields);
  }

  /**
   * Write only these fields of user and set them on user too. The anonymous user is saved
   * whole the first time. Returns false when there is no stored user.
   */
  static async saveFields (user, fields) {
    // No users db, like an anonymous WISE, so there is nowhere to save
    if (!User.#implementation) { return false; }
    const { set, unset } = ArkimeDb.updateParts(fields);
    Object.assign(user, set);
    for (const k of unset) { delete user[k]; }
    if (await User.updateUser(user.userId, fields)) { return true; }
    if (user.userId !== 'anonymous' || !Auth.isAnonymousMode()) { return false; }
    await User.setUser(user.userId, user);
    return true;
  }

  /**
   * Determines whether each user in the list of users is valid or invalid.
   * @param {Array} userIdList - Array of userIds
   * @returns {Object} - An object containing two lists, one of valid users and one of invalid users.
   *                     A valid user can be found in the user's db based on userId
   */
  static async validateUserIds (userIdList) {
    // don't even bother searching for users if in anonymous mode
    if (Auth.isAnonymousMode()) {
      return { validUsers: [], invalidUsers: [] };
    }

    try {
      const users = await User.searchUsers({});
      // Set, the list comes from the request and can be long
      const usersSet = new Set(users.users.map(user => user.userId));

      const validUsers = [];
      const invalidUsers = [];
      for (const user of userIdList) {
        if (usersSet.has(user)) {
          validUsers.push(user);
        } else {
          invalidUsers.push(user);
        }
      }

      return { validUsers, invalidUsers };
    } catch (err) {
      console.log('ERROR -', err);
      throw new Error('Unable to validate userIds');
    }
  }

  /**
   * Return all available roles using cache
   */
  static async allRolesCache () {
    if (User.#rolesCache.roles && User.#rolesCache._timeStamp > Date.now() - User.#userCacheTimeout) {
      return User.#rolesCache.roles;
    }

    User.#rolesCache._timeStamp = Date.now();
    const userAllRoles = await User.#implementation.allRoles();
    User.#rolesCache.roles = new Set([...systemRolesMapping.keys(), ...userAllRoles]);
    return User.#rolesCache.roles;
  }

  /**
   * An Arkime Role
   *
   * Roles are assigned to users to give them access to Arkime content<br>
   * Default roles include:<br>
   * arkimeAdmin - has administrative access to Arkime (can configure and update Arkime)<br>
   * arkimeUser - has access to Arkime<br>
   * cont3xtAdmin - has administrative access to Cont3xt (can configure and update Cont3xt)<br>
   * cont3xtUser - has access to Cont3xt<br>
   * parliamentAdmin - has administrative access to Parliament (can configure and update Parliament)<br>
   * parliamentUser - has access to Parliament (can view and interact with Parliament Issues)<br>
   * superAdmin - has access to all the applications and can configure anything<br>
   * usersAdmin - has access to configure users<br>
   * wiseAdmin - has administrative access to WISE (can configure and update WISE)<br>
   * wiseUser - has access to WISE<br>
   * dbAdmin - has access to the ES/DB admin page and the ES index, shard, and task actions, pair with arkimeUser for viewer access
   * @typedef ArkimeRole
   * @type {string}
   */

  static async getRoles () {
    let roles = await User.allRolesCache();

    const userDefinedRoles = [];
    roles = [...roles].sort();

    // put user defined roles at the top
    roles = roles.filter((role) => {
      const startsWithRole = role.startsWith('role:');
      if (startsWithRole) { userDefinedRoles.push(role); }
      return !startsWithRole;
    });

    roles = userDefinedRoles.concat(roles);

    return roles;
  }

  /**
   * GET - /api/roles
   *
   * List all available Arkime roles
   * @name /roles
   * @returns {boolean} success - True if the request was successful, false otherwise
   * @returns {ArkimeRole[]} roles - The list of available Arkime roles
   */
  static async apiRoles (req, res, next) {
    const roles = await User.getRoles();
    return res.send({ success: true, roles });
  }

  /**
   * Web API for getting current user
   */
  static async getCurrentUser (req) {
    const userProps = [
      'enabled', 'headerAuthEnabled', 'settings', 'userId', 'userName', 'webEnabled',
      'welcomeMsgNum', 'dismissedHelpNotes', 'lastUsed'
    ];

    const clone = {};

    for (const prop of userProps) {
      if (req.user[prop] !== undefined && req.user[prop] !== null) {
        clone[prop] = req.user[prop];
      }
    }

    for (const setting of allSettingColumns) {
      clone[setting] = req.user.#allSettings[setting];
    }

    clone.roles = [...req.user.#allRoles];

    const assignableRoles = await req.user.getAssignableRoles(req.user.userId);
    clone.assignableRoles = [...assignableRoles];
    clone.canAssignRoles = clone.assignableRoles.length > 0;
    clone.timeLimit = req.user.#allTimeLimit;

    if (getCurrentUserCB) {
      getCurrentUserCB(req.user, clone);
    }

    return clone;
  }

  /**
   * The Arkime user object.
   *
   * @typedef ArkimeUser
   * @type {object}
   * @param {string} userId - The ID of the user.
   * @param {string} userName - The name of the user (to be displayed in the UI).
   * @param {boolean} enabled=true - Whether the user is enabled (or disabled). Disabled users cannot access the UI or APIs.
   * @param {boolean} webEnabled=true - Can access the web interface. When off only APIs can be used.
   * @param {boolean} headerAuthEnabled=false - Can login using the web auth header. This setting doesn't disable the password so it should be scrambled.
   * @param {boolean} emailSearch=false - Can perform searches for fields relating to email.
   * @param {boolean} removeEnabled=false - Can delete tags or delete/scrub pcap data and other deletion operations.
   * @param {boolean} packetSearch=true - Can create a packet search job (hunt).
   * @param {boolean} hideStats=false - Hide the Stats page from this user.
   * @param {boolean} hideFiles=false - Hide the Files page from this user.
   * @param {boolean} hidePcap=false - Hide PCAP (and only show metadata/session detail) for this user when they open a Session.
   * @param {boolean} disablePcapDownload=false - Do not allow this user to download PCAP files.
   * @param {boolean} disableCron=false - Do not allow this user to see, create, or edit periodic queries, and do not run the ones they own.
   * @param {boolean} hideDetections=false - Hide the Detections page and APIs from this user. Detections aren't filtered by the forced expression.
   * @param {boolean} hideFeatherprint=false - Hide the Featherprint page and APIs from this user. Featherprint devices and alerts aren't filtered by the forced expression.
   * @param {string} expression - An Arkime search expression that is silently added to all queries. Useful to limit what data a user can access (e.g. which nodes or IPs).
   * @param {ArkimeSettings} settings - The Arkime application settings.
   * @param {object} columnConfigs - A list of sessions table column configurations that a user has created.
   * @param {object} spiviewFieldConfigs - A list of SPIView page field configurations that a user has created.
   * @param {object} tableStates - A list of table states used to render Arkime tables as the user has configured them.
   * @param {number} welcomeMsgNum=0 - The message number that a user is on. Gets incremented when a user dismisses a message.
   * @param {array} dismissedHelpNotes - The ids of per-page help notes the user has dismissed ('all' silences every note).
   * @param {number} lastUsed - The date that the user last used Arkime. Format is milliseconds since Unix EPOCH.
   * @param {number} timeLimit - Limits the time range a user can query for.
   * @param {array} roles - The list of Arkime roles assigned to this user.
   * @param {array} roleAssigners - The list of userIds that can manage who has this (ROLE)
   */

  /**
   * GET - /api/user
   *
   * Fetches the currently logged in user
   * @name /user
   * @returns {ArkimeUser[]} user - The currently logged in user.
   */
  static async apiGetUser (req, res, next) {
    const clone = await User.getCurrentUser(req);
    return res.send(clone);
  }

  static #apiGetUsersCommon (req) {
    if (typeof req.body !== 'object') { return undefined; }
    if (Array.isArray(req.body.start) || Array.isArray(req.body.length)) {
      return undefined;
    }

    const query = {
      from: ArkimeUtil.parseInteger(req.body.start, 0) ?? 0,
      size: ArkimeUtil.parseInteger(req.body.length, 0) || 10000
    };

    if (ArkimeUtil.isString(req.body.filter)) {
      query.filter = req.body.filter;
    }
    query.noRoles = false;

    query.sortField = req.body.sortField || 'userId';
    query.sortDescending = req.body.desc === true;
    query.searchFields = ['userId', 'userName', 'roles'];

    return query;
  }

  /**
   * POST - /api/users
   *
   * Retrieves a list of users (admin only).
   * @name /users
   * @returns {boolean} success - True if the request was successful, false otherwise
   * @returns {ArkimeUser[]} data - The list of users configured.
   * @returns {number} recordsTotal - The total number of users.
   * @returns {number} recordsFiltered - The number of users returned in this result.
   */
  static apiGetUsers (req, res, next) {
    const query = User.#apiGetUsersCommon(req);
    if (query === undefined) {
      return res.send({
        success: false,
        recordsTotal: 0,
        recordsFiltered: 0,
        data: []
      });
    }

    Promise.all([
      User.searchUsers(query),
      User.numberOfUsers()
    ]).then(([users, total]) => {
      if (users.error) { throw users.error; }
      res.send({
        success: true,
        recordsTotal: total,
        recordsFiltered: users.total,
        data: users.users
      });
    }).catch((err) => {
      console.log(`ERROR - ${req.method} /api/users`, util.inspect(err, false, 50));
      const message = err?.meta?.body?.error?.root_cause?.[0]?.reason
        || err?.message
        || (typeof err === 'string' ? err : 'Failed to load users');
      return res.send({
        success: false,
        text: String(message),
        recordsTotal: 0,
        recordsFiltered: 0,
        data: []
      });
    });
  }

  /**
   * POST - /api/users/csv
   *
   * Retrieves a list of users (admin only).
   * @name /users/csv
   */
  static apiGetUsersCSV (req, res, next) {
    ArkimeUtil.noCache(req, res, 'text/csv');

    const query = User.#apiGetUsersCommon(req);
    if (query === undefined) {
      return res.send({
        success: false,
        recordsTotal: 0,
        recordsFiltered: 0,
        data: []
      });
    }

    Promise.all([
      User.searchUsers(query),
      User.numberOfUsers()
    ]).then(([users, total]) => {
      if (users.error) { throw users.error; }
      const columns = 'userId,userName,enabled,webEnabled,headerAuthEnabled,roles,emailSearch,removeEnabled,packetSearch,hideStats,hideFiles,hidePcap,disablePcapDownload,disableCron,hideDetections,hideFeatherprint,expression,timeLimit'.split(',');
      res.write(columns.join(','));
      res.write('\r\n');
      users = users.users;
      for (let u = 0; u < users.length; u++) {
        const values = [];
        for (let c = 0; c < columns.length; c++) {
          let value = users[u][columns[c]];
          if (value === undefined) {
            value = '';
          } else if (Array.isArray(value)) {
            value = '"' + value.map(v => ArkimeUtil.csvSafeStr(String(v))).join(', ').replace(/"/g, '""') + '"';
          } else if (typeof (value) === 'string') {
            value = ArkimeUtil.csvSafeStr(value);
            if (value.includes(',') || value.includes('"') || value.includes('\n') || value.includes('\r')) {
              value = '"' + value.replace(/"/g, '""') + '"';
            }
          }
          values.push(value);
        }
        res.write(values.join(','));
        res.write('\r\n');
      }
      res.end();
    }).catch((err) => {
      console.log(`ERROR - ${req.method} /api/users`, util.inspect(err, false, 50));
      return res.send('Error');
    });
  }

  /**
   * The Arkime user-info object (information provided to roleAssigners or non-admin users).
   *
   * @typedef ArkimeUserInfo
   * @type {object}
   * @param {string} userId - The ID of the user.
   * @param {string} userName - The name of the user (to be displayed in the UI).
   * @param {boolean | undefined} hasRole - whether the user has the requested role
   *            (only if a role was provided & the requester is a roleAssigner for it)
   */

  /**
   * POST - /api/users/min
   *
   * Retrieves a list of users. Without a roleId the user must be a usersAdmin; roleAssigners must send a roleId
   * they can assign and get the role status back.
   * @name /users/min
   * @param {string} roleId - Optional roleId to match against, required unless the user is a usersAdmin
   * @returns {boolean} success - True if the request was successful, false otherwise
   * @returns {ArkimeUserInfo[]} data - The list of users configured.
   */
  static apiGetUsersMin (req, res, next) {
    // Without a roleId this lists every user, which only the usersAdmin pages need. A roleAssigner
    // always sends a roleId, and checkAssignableRole has already checked they can assign it.
    if (!ArkimeUtil.isString(req.body.roleId) && !req.user.hasRole('usersAdmin')) {
      console.log(`Permission denied to ${req.user.userId} while requesting resource: ${req._parsedUrl.pathname}, no roleId and not usersAdmin`);
      return res.serverError(403, 'You do not have permission to access this resource', 'api.users.noPermission');
    }

    const query = {
      from: 0,
      size: 10000,
      noRoles: true,
      sortField: 'userId',
      sortDescending: false
    };

    if (ArkimeUtil.isString(req.body.filter)) {
      query.filter = req.body.filter;
    }
    query.searchFields = ['userId', 'userName'];

    User.searchUsers(query).then((users) => {
      if (users.error) { throw users.error; }

      // since this is accessible to non-userAdmins (i.e. roleAssigners), minimal user-info is returned
      //   (only ID and whether they have the managed role)
      const userInfo = users.users.map(u => {
        const providedUserInfo = { userId: u.userId, userName: u.userName };
        if (ArkimeUtil.isString(req.body.roleId)) {
          providedUserInfo.hasRole = !!(u.roles?.includes(req.body.roleId));
        }
        return providedUserInfo;
      });

      res.send({
        success: true,
        data: userInfo
      });
    }).catch((err) => {
      console.log(`ERROR - ${req.method} /api/users/min`, util.inspect(err, false, 50));
      return res.send({
        success: false,
        data: []
      });
    });
  }

  /**
   * POST - /api/user
   *
   * Creates a new user (admin only).
   * @name /user
   * @returns {boolean} success - Whether the add user operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async apiCreateUser (req, res) {
    if (!req.body ||
      !ArkimeUtil.isString(req.body.userId) ||
      !ArkimeUtil.isString(req.body.userName)) {
      return res.serverError(403, 'Missing/Empty required fields', 'api.users.missingRequiredFields');
    }

    if (req.body.userName.match(/^\s*$/)) {
      return res.serverError(403, 'Username can not be empty', 'api.users.userNameEmpty');
    }

    if (systemRolesMapping.has(req.body.userId)) {
      return res.serverError(403, `User ID can't be a system role id`, 'api.users.userIdIsSystemRole');
    }

    let userIdTest = req.body.userId;
    const isRole = userIdTest.startsWith('role:');
    if (isRole) {
      userIdTest = userIdTest.slice(5);
      req.body.password = cryptoLib.randomBytes(48); // Reset role password to random
    } else if (!ArkimeUtil.isString(req.body.password, 3)) {
      return res.serverError(403, 'Password needs to be at least 3 characters', 'api.users.passwordTooShort');
    }

    // . and .. would be dot segments in the admin pages' api urls
    if (userIdTest.match(userIdRegexp) || userIdTest === '.' || userIdTest === '..') {
      return res.serverError(403, 'User ID must be word characters', 'api.users.userIdWordChars');
    }

    if (req.body.userId === '_moloch_shared') {
      return res.serverError(403, 'User ID cannot be the same as the shared user', 'api.users.userIdIsSharedUser');
    }

    if (req.body.roles !== undefined && !ArkimeUtil.isStringArray(req.body.roles)) {
      return res.serverError(403, 'Roles field must be an array of strings', 'api.users.rolesMustBeArray');
    }

    req.body.roles ??= [];

    if (!User.validateRoles(req.body.roles)) {
      return res.serverError(403, 'User roles must be system roles or start with "role:"', 'api.users.rolesMustBeSystemOrRole');
    }

    const rolesSet = await User.roles2ExpandedSet(req.body.roles, true);
    const iamSuperAdmin = req.user.hasRole('superAdmin');
    if (isRole && (rolesSet.has(req.body.userId) || req.body.roles.includes(req.body.userId))) {
      return res.serverError(403, `Can't have circular role dependencies`, 'api.users.circularRoles');
    }

    if (isRole && req.body.roles.includes('superAdmin')) {
      return res.serverError(403, `User defined roles can't have superAdmin`, 'api.users.roleNoSuperAdmin');
    }

    if (isRole && ArkimeUtil.arrayIncludes(req.body.roles, adminRoles)) {
      return res.serverError(403, `User defined roles can't have a system Admin role`, 'api.users.roleNoSystemAdmin');
    }

    // Check anything set, not just truthy, a stored false breaks getAssignableRoles for everyone
    if (req.body.roleAssigners !== undefined && req.body.roleAssigners !== null && !ArkimeUtil.isStringArray(req.body.roleAssigners)) {
      return res.serverError(403, 'roleAssigners field must be an array of strings', 'api.users.roleAssignersMustBeArray');
    }

    if (req.body.roles.includes('superAdmin') && !iamSuperAdmin) {
      return res.serverError(403, 'Can not create superAdmin unless you are superAdmin', 'api.users.createSuperAdminDenied');
    }

    if (req.body.expression !== undefined && !ArkimeUtil.isString(req.body.expression, 0)) {
      return res.serverError(403, 'Expression must be a string when present', 'api.users.expressionMustBeString');
    }

    if (!iamSuperAdmin && adminRoles.some(v => rolesSet.has(v))) {
      return res.serverError(403, 'Only superAdmin user can enable Admin roles on a user', 'api.users.adminRolesNeedSuperAdmin');
    }

    for (const setting of allSettingColumns) {
      if (req.body[setting] !== undefined && typeof req.body[setting] !== 'boolean') {
        return res.serverError(403, `${setting} field must be a boolean or undefined`, 'api.users.fieldMustBeBoolean', { field: setting });
      }
    }

    req.body.roleAssigners ??= [];

    // Validate timeLimit same as update path
    let timeLimit;
    if (req.body.timeLimit !== undefined && req.body.timeLimit !== null && req.body.timeLimit !== '') {
      timeLimit = ArkimeUtil.parseInteger(req.body.timeLimit, 0);
      if (timeLimit === undefined) {
        return res.serverError(422, 'timeLimit must be a non-negative integer', 'api.users.timeLimitInvalid');
      }
    }

    User.getUser(req.body.userId, (err, user) => {
      if (user) {
        console.log('Trying to add duplicate user', ArkimeUtil.sanitizeStr(req.body.userId));
        return res.serverError(403, 'User already exists', 'api.users.userExists');
      }

      const nuser = {
        userId: req.body.userId,
        userName: req.body.userName,
        expression: req.body.expression,
        passStore: Auth.pass2store(req.body.userId, req.body.password),
        timeLimit,
        enabled: req.body.enabled === true,
        webEnabled: req.body.webEnabled === true,
        headerAuthEnabled: req.body.headerAuthEnabled === true,

        emailSearch: req.body.emailSearch,
        removeEnabled: req.body.removeEnabled,
        packetSearch: req.body.packetSearch,
        hideStats: req.body.hideStats,
        hideFiles: req.body.hideFiles,
        hidePcap: req.body.hidePcap,
        disablePcapDownload: req.body.disablePcapDownload,
        disableCron: req.body.disableCron,
        hideDetections: req.body.hideDetections,
        hideFeatherprint: req.body.hideFeatherprint,

        roles: req.body.roles,
        welcomeMsgNum: 0,
        roleAssigners: req.body.roleAssigners
      };
      if (User.#dropNewFields(nuser)) {
        return res.serverError(503, 'Users database needs an upgrade, run db.pl upgrade', 'api.users.dbNeedsUpgrade');
      }

      if (ArkimeConfig.debug) {
        console.log('Creating new user', User.forLog(nuser));
      }

      User.setUser(req.body.userId, nuser, (err, info) => {
        if (!err) {
          return res.json({
            success: true,
            text: `${isRole ? 'Role' : 'User'} created successfully`,
            i18n: isRole ? 'api.users.roleCreated' : 'api.users.userCreated'
          });
        } else {
          console.log(`ERROR - ${req.method} /api/user`, util.inspect(err, false, 50), info);
          return res.serverError(403, `Unable to create ${isRole ? 'role' : 'user'}`, isRole ? 'api.users.roleCreateFailed' : 'api.users.userCreateFailed');
        }
      });
    });
  }

  // The first admin role target has that actor doesn't, a superAdmin has them all
  static #missingAdminRole (actor, target) {
    if (actor.hasRole('superAdmin')) { return undefined; }
    return adminRolesWithSuper.find(role => !actor.hasRole(role) && target.hasRole(role));
  }

  // userIds that can't be created or updated through the users api: system roles, the
  // shared user and roles
  static isReservedUserId (userId) {
    return systemRolesMapping.has(userId) || userId === '_moloch_shared' || VIEWER_USERS.has(userId) || userId.startsWith('role:');
  }

  /**
   * DELETE - /api/user/:id
   *
   * Deletes a user (admin only).
   * @name /user/:id
   * @returns {boolean} success - Whether the delete user operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async apiDeleteUser (req, res) {
    const userId = ArkimeUtil.sanitizeStr(req.params.id);

    if (!ArkimeUtil.isString(userId)) {
      return res.serverError(403, 'Missing userId', 'api.users.missingUserId');
    }

    if (userId === req.user.userId) {
      return res.serverError(403, 'Can not delete yourself', 'api.users.cannotDeleteSelf');
    }

    User.getUser(userId, async (err, user) => {
      if (err || !user) {
        console.log(`ERROR - ${req.method} /api/user/%s`, userId, util.inspect(err, false, 50), user);
        return res.serverError(404, 'User not found', 'api.users.userNotFound');
      }
      if (user.hasRole('superAdmin') && !req.user.hasRole('superAdmin')) {
        return res.serverError(403, 'Can not delete superAdmin unless you are superAdmin', 'api.users.deleteSuperAdminDenied');
      }
      // Otherwise the userId could be recreated with a password we picked
      const missingRole = User.#missingAdminRole(req.user, user);
      if (missingRole) {
        return res.serverError(403, `Not allowed to delete ${missingRole}`, 'api.users.notAllowedDelete', { role: missingRole });
      }
      try {
        await User.deleteUser(userId);
        return res.send({ success: true, text: 'User deleted successfully', i18n: 'api.users.userDeleted' });
      } catch (err) {
        console.log(`ERROR - ${req.method} /api/user/%s`, userId, util.inspect(err, false, 50));
        return res.send({ success: false, text: 'User not deleted', i18n: 'api.users.userNotDeleted' });
      }
    });
  }

  /**
   * POST - /api/user/:id
   *
   * Updates a user (admin only).
   * @name /user/:id
   * @returns {boolean} success - Whether the update user operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async apiUpdateUser (req, res) {
    const userId = ArkimeUtil.sanitizeStr(req.params.id);

    delete req.body.userId; // Make sure nothing uses this

    if (!ArkimeUtil.isString(userId)) {
      return res.serverError(403, 'Missing userId', 'api.users.missingUserId');
    }

    const isRole = userId.startsWith('role:');

    if (userId === '_moloch_shared') {
      return res.serverError(403, "_moloch_shared is a shared user. This user's settings cannot be updated", 'api.users.sharedUserNoUpdate');
    }

    if (systemRolesMapping.has(userId)) {
      return res.serverError(403, `User ID can't be a system role id`, 'api.users.userIdIsSystemRole');
    }

    if (req.body.roles !== undefined && !ArkimeUtil.isStringArray(req.body.roles)) {
      return res.serverError(403, 'Roles field must be an array of strings', 'api.users.rolesMustBeArray');
    }

    req.body.roles ??= [];

    if (!User.validateRoles(req.body.roles)) {
      return res.serverError(403, 'User roles must be system roles or start with "role:"', 'api.users.rolesMustBeSystemOrRole');
    }

    const rolesSet = await User.roles2ExpandedSet(req.body.roles, true);
    const iamSuperAdmin = req.user.hasRole('superAdmin');
    if (isRole && (rolesSet.has(userId) || req.body.roles.includes(userId))) {
      return res.serverError(403, `Can't have circular role dependencies`, 'api.users.circularRoles');
    }

    if (isRole && req.body.roles.includes('superAdmin')) {
      return res.serverError(403, `User defined roles can't have superAdmin`, 'api.users.roleNoSuperAdmin');
    }

    if (isRole && ArkimeUtil.arrayIncludes(req.body.roles, adminRoles)) {
      return res.serverError(403, `User defined roles can't have a system Admin role`, 'api.users.roleNoSystemAdmin');
    }

    // Check anything set, not just truthy, a stored false breaks getAssignableRoles for everyone
    if (req.body.roleAssigners !== undefined && req.body.roleAssigners !== null && !ArkimeUtil.isStringArray(req.body.roleAssigners)) {
      return res.serverError(403, 'roleAssigners field must be an array of strings', 'api.users.roleAssignersMustBeArray');
    }

    if (req.body.roles.includes('superAdmin') && !iamSuperAdmin) {
      return res.serverError(403, 'Can not modify superAdmin unless you are superAdmin', 'api.users.modifySuperAdminDenied');
    }

    User.getUser(userId, async (err, user) => {
      if (err || !user) {
        console.log(`ERROR - ${req.method} /api/user/%s`, userId, util.inspect(err, false, 50), user);
        return res.serverError(403, 'User not found', 'api.users.userNotFound');
      }

      const fields = {
        enabled: req.body.enabled === true,
        webEnabled: req.body.webEnabled === true,
        headerAuthEnabled: req.body.headerAuthEnabled === true,

        // missing ones are removed so they inherit
        emailSearch: req.body.emailSearch ?? User.UNSET_FIELD,
        removeEnabled: req.body.removeEnabled ?? User.UNSET_FIELD,
        packetSearch: req.body.packetSearch ?? User.UNSET_FIELD,
        hideStats: req.body.hideStats ?? User.UNSET_FIELD,
        hideFiles: req.body.hideFiles ?? User.UNSET_FIELD,
        hidePcap: req.body.hidePcap ?? User.UNSET_FIELD,
        disablePcapDownload: req.body.disablePcapDownload ?? User.UNSET_FIELD,
        disableCron: req.body.disableCron ?? User.UNSET_FIELD,
        hideDetections: req.body.hideDetections ?? User.UNSET_FIELD,
        hideFeatherprint: req.body.hideFeatherprint ?? User.UNSET_FIELD,

        roles: req.body.roles,
        roleAssigners: req.body.roleAssigners ?? []
      };

      if (ArkimeUtil.isString(req.body.expression, 0)) {
        fields.expression = req.body.expression.match(/^\s*$/) ? User.UNSET_FIELD : req.body.expression;
      }

      if (ArkimeUtil.isString(req.body.userName)) {
        if (req.body.userName.match(/^\s*$/)) {
          return res.serverError(403, 'Username can not be empty', 'api.users.userNameEmpty');
        }
        fields.userName = req.body.userName;
      }

      fields.timeLimit = User.UNSET_FIELD;
      if (req.body.timeLimit !== undefined && req.body.timeLimit !== null && req.body.timeLimit !== '') {
        const tl = ArkimeUtil.parseInteger(req.body.timeLimit, 0);
        if (tl === undefined) {
          return res.serverError(422, 'timeLimit must be a non-negative integer', 'api.users.timeLimitInvalid');
        }
        fields.timeLimit = tl;
      }

      // Checked against the stored user and written only if it is unchanged, so a role
      // change made in between, like a superAdmin removing an Admin role, isn't undone
      for (let tries = 0; ; tries++) {
        let hit;
        try {
          hit = await User.#implementation.getVersioned(userId);
        } catch (e) {
          return res.serverError(500, 'Error updating user', 'api.users.updateFailed');
        }
        const target = hit ? await User.#finishUser(Object.assign(new User(), hit.doc, { userId })) : user;

        if (target.hasRole('superAdmin') && !req.body.roles.includes('superAdmin') && !iamSuperAdmin) {
          return res.serverError(403, 'Can not disable superAdmin unless you are superAdmin', 'api.users.disableSuperAdminDenied');
        }

        // Same rule as delete, password and role changes
        const missingRole = User.#missingAdminRole(req.user, target);
        if (missingRole) {
          return res.serverError(403, `Not allowed to change ${missingRole}`, 'api.users.notAllowedChange', { role: missingRole });
        }

        // usersAdmin can disable Admin roles but cannot enable new ones
        if (!iamSuperAdmin && adminRoles.some(v => rolesSet.has(v) && !target.hasRole(v))) {
          return res.serverError(403, 'Only superAdmin user can enable Admin roles on a user', 'api.users.adminRolesNeedSuperAdmin');
        }

        const toWrite = { ...fields };
        if (User.#dropNewFields(toWrite, hit?.doc)) {
          return res.serverError(503, 'Users database needs an upgrade, run db.pl upgrade', 'api.users.dbNeedsUpgrade');
        }

        try {
          if (!hit) { // an anonymous user that isn't stored yet
            if (!await User.saveFields(user, toWrite)) {
              return res.serverError(403, 'User not found', 'api.users.userNotFound');
            }
          } else {
            const { set, unset } = ArkimeDb.updateParts(toWrite);
            const doc = { ...hit.doc, ...set, createEnabled: fields.roles.includes('usersAdmin') };
            for (const k of unset) { delete doc[k]; }
            await User.#implementation.putIfVersion(userId, doc, hit.version);
          }
          break;
        } catch (err) {
          if (err instanceof ArkimeDb.ConflictError && tries < 5) { continue; }
          console.log(`ERROR - ${req.method} /api/user/%s`, userId, util.inspect(err, false, 50), User.forLog(user));
          return res.serverError(500, 'Error updating user', 'api.users.updateFailed');
        }
      }

      return res.json({
        success: true,
        text: `User ${userId} updated successfully`,
        i18n: 'api.users.userUpdated',
        i18nParams: { userId }
      });
    });
  }

  /**
   * POST - /api/user/:id/assignment
   *
   * Updates whether a user has a certain role (admin & roleAssigners only).
   * @name /user/:id/assignment
   * @returns {boolean} success - Whether the update user operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static apiUpdateUserRole (req, res) {
    const userId = ArkimeUtil.sanitizeStr(req.params.id);
    const roleId = req.body.roleId;
    const newRoleState = req.body.newRoleState;

    if (!ArkimeUtil.isString(userId)) {
      return res.serverError(403, 'Missing userId', 'api.users.missingUserId');
    }

    if (!ArkimeUtil.isString(roleId)) {
      return res.serverError(403, 'Missing roleId', 'api.users.missingRoleId');
    }

    if (typeof newRoleState !== 'boolean') {
      return res.serverError(403, 'Missing boolean newRoleState', 'api.users.missingNewRoleState');
    }

    if (userId === '_moloch_shared') {
      return res.serverError(403, "_moloch_shared is a shared user. This user's settings cannot be updated", 'api.users.sharedUserNoUpdate');
    }

    // A role's roles reach every user holding it, which the admin role check below can't see
    if (userId.startsWith('role:') && !req.user.hasRole('usersAdmin')) {
      return res.serverError(403, 'Only a usersAdmin can change the roles of a role', 'api.users.roleRolesNeedUsersAdmin');
    }

    User.getUser(userId, async (err, user) => {
      if (err || !user) {
        console.log(`ERROR - ${req.method} /api/user/%s/assignment`, userId, util.inspect(err, false, 50), user);
        return res.serverError(403, 'User not found', 'api.users.userNotFound');
      }

      // A role assigner can't change the roles of someone with an admin role they don't have
      const missingRole = User.#missingAdminRole(req.user, user);
      if (missingRole) {
        return res.serverError(403, `Not allowed to change roles for ${missingRole}`, 'api.users.notAllowedChangeRoles', { role: missingRole });
      }

      // The stored roles (a readOnly viewer only sees usersAdmin) written back only if
      // unchanged, so a role change made in between isn't undone
      for (let tries = 0; ; tries++) {
        let hit;
        try {
          hit = await User.#implementation.getVersioned(userId);
        } catch (e) {
          return res.serverError(500, 'Error updating user role', 'api.users.roleUpdateFailed');
        }
        const roles = [...((hit ? hit.doc.roles : user.roles) ?? [])];
        const hasRole = roles.includes(roleId);
        if (newRoleState) {
          if (hasRole) {
            return res.serverError(403, 'Can not add a role that the user already has', 'api.users.roleAlreadyAssigned');
          }
          roles.push(roleId);

          if (userId.startsWith('role:')) {
            let rolesSet;
            try {
              rolesSet = await User.roles2ExpandedSet(roles, true);
            } catch (e) {
              return res.serverError(500, 'Error updating user role', 'api.users.roleUpdateFailed');
            }
            if (roleId === userId || rolesSet.has(userId)) {
              return res.serverError(403, `Can't have circular role dependencies`, 'api.users.circularRoles');
            }
          }
        } else {
          if (!hasRole) {
            return res.serverError(403, 'Can not remove a role that the user does not have', 'api.users.roleNotAssigned');
          }
          roles.splice(roles.indexOf(roleId), 1);
        }

        try {
          if (!hit) { // an anonymous user that isn't stored yet
            if (!await User.saveFields(user, { roles })) {
              return res.serverError(403, 'User not found', 'api.users.userNotFound');
            }
          } else {
            await User.#implementation.putIfVersion(userId, { ...hit.doc, roles, createEnabled: roles.includes('usersAdmin') }, hit.version);
          }
          break;
        } catch (err) {
          if (err instanceof ArkimeDb.ConflictError && tries < 5) { continue; }
          console.log(`ERROR - ${req.method} /api/user/%s/assignment`, userId, util.inspect(err, false, 50), User.forLog(user));
          return res.serverError(500, 'Error updating user role', 'api.users.roleUpdateFailed');
        }
      }

      return res.json({
        success: true,
        text: `User ${userId}'s role ${roleId} updated successfully`,
        i18n: 'api.users.userRoleUpdated',
        i18nParams: { userId, roleId }
      });
    });
  }

  /**
   * POST - /api/user/password
   *
   * Update user password.
   * NOTE: currentPassword is required to change your own password, even for admins, but not
   * for a usersAdmin changing someone else's.
   * @name /user/password
   * @returns {boolean} success - Whether the update password operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async apiUpdateUserPassword (req, res) {
    if (!ArkimeUtil.isString(req.body.newPassword, 3)) {
      return res.serverError(403, 'New password needs to be at least 3 characters', 'api.users.newPasswordTooShort');
    }

    // Otherwise a stolen admin session could lock the real admin out for good
    const isSelf = req.settingUser.userId === req.user.userId;
    if (isSelf || !req.user.hasRole('usersAdmin')) {
      // checked before hashing, pass2store would convert a non string
      if (!ArkimeUtil.isString(req.body.currentPassword) || req.token.userId !== req.user.userId) {
        return res.serverError(403, 'Password mismatch', 'api.users.passwordMismatch');
      }
      const storeHa1 = Auth.store2ha1(req.user.passStore, req.user.userId);
      const reqHa1 = Auth.store2ha1(Auth.pass2store(req.token.userId, req.body.currentPassword), req.token.userId);
      if (storeHa1.length !== reqHa1.length || !cryptoLib.timingSafeEqual(Buffer.from(storeHa1), Buffer.from(reqHa1))) {
        return res.serverError(403, 'Password mismatch', 'api.users.passwordMismatch');
      }
    }

    // Only change the password if we have the same admin role(s)
    const missingRole = User.#missingAdminRole(req.user, req.settingUser);
    if (missingRole) {
      return res.serverError(403, `Not allowed to change ${missingRole} password`, 'api.users.notAllowedChangePassword', { role: missingRole });
    }

    const user = req.settingUser;
    try {
      if (!await User.saveFields(user, { passStore: Auth.pass2store(user.userId, req.body.newPassword) })) {
        return res.serverError(403, 'Unknown user', 'api.users.unknownUser');
      }
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/user/password update error`, util.inspect(err, false, 50));
      return res.serverError(500, 'Password update failed', 'api.users.passwordUpdateFailed');
    }

    // The change ends every login session made with the old password, but not this one
    if (isSelf && req.session?.passTag !== undefined) {
      req.session.passTag = Auth.passwordTag(user.passStore);
    }

    return res.json({
      success: true,
      text: 'Changed password successfully',
      i18n: 'api.users.passwordChanged'
    });
  }

  // User-settings keys shared across every Arkime app. viewer / cont3xt /
  // parliament / wise all read+write these same keys on user.settings via
  // the generic apiGetSettings / apiUpdateSettings handlers, so a value set
  // in one app follows the user into all of them. Today this is just the
  // Vuetify theme, but add a key here to sync any other setting cross-app.
  // Frontend mirror: common/vueapp/themes/customTheme.js.
  static USER_SETTINGS_KEYS = ['vuetifyTheme', 'vuetifyCustomTheme'];
  static USER_SETTINGS_OBJECT_KEYS = ['vuetifyCustomTheme'];

  static #MAX_SETTINGS_SIZE = 64 * 1024;

  // A scalar, a list of strings (field names), or for an object key a theme style
  // record of scalars and one level of nested scalars, `{ dark, colors: {...} }`
  static #validSettingValue (val, isObjectKey) {
    const isScalar = (v) => typeof v === 'string' || typeof v === 'boolean' || (typeof v === 'number' && Number.isFinite(v));
    if (isScalar(val)) { return true; }
    if (Array.isArray(val)) { return val.every(v => typeof v === 'string'); }
    if (!isObjectKey || typeof val !== 'object') { return false; }
    return Object.values(val).every(v => isScalar(v) ||
      (v !== null && typeof v === 'object' && !Array.isArray(v) && Object.values(v).every(isScalar)));
  }

  /**
   * Build an Express settings-update handler shared by viewer / cont3xt /
   * parliament / wise. Each app passes in its own writable key list
   * (`allowlist`) and the subset of those keys whose values may be objects
   * (`objectKeys`), plus keys restricted to a fixed set of values (`enumKeys`).
   *
   * Body semantics, per allowlisted key: a value sets it, an explicit `null`
   * unsets (deletes) it, and an omitted key is left unchanged. The route must
   * set up `req.settingUser` via `Auth.getSettingUserDb`.
   *
   * @param {string[]} allowlist - Settings keys this endpoint may write.
   * @param {string[]} [objectKeys] - Subset of allowlist whose values may be objects.
   * @param {Object<string, string[]>} [enumKeys] - Map of allowlist keys to their allowed values; other values are ignored.
   * @returns {function} Express handler `(req, res) => void`.
   */
  static apiUpdateSettingsHandler (allowlist, objectKeys = [], enumKeys = {}) {
    const allowed = new Set(allowlist);
    const objAllowed = new Set(objectKeys);
    return (req, res) => {
      // Shared handler -- viewer / cont3xt / parliament / wise all mount it.
      // MERGE into the user's existing settings; do NOT rebuild from {}. The
      // non-viewer apps POST a single key at a time and share one user store,
      // so a from-{} rebuild would drop every key not in this body and wipe
      // the user's other settings (logo, columns, ...) on every theme change.
      const merged = { ...(req.settingUser.settings ?? {}) };
      for (const key of allowed) {
        const val = req.body[key];
        // Omitted from the body (JSON can't carry `undefined`): leave it as-is.
        if (val === undefined) { continue; }
        // Explicit null is the unset signal: delete the key, don't store null.
        if (val === null) { delete merged[key]; continue; }
        // Refuse stray object values unless this key may hold one (e.g. the
        // vuetifyCustomTheme `{ dark, colors }` record), saving nothing.
        if (!User.#validSettingValue(val, objAllowed.has(key)) || (key === 'theme' && typeof val !== 'string')) {
          // The viewer sends back every setting, an old stored value shouldn't block every save
          if (util.isDeepStrictEqual(val, merged[key])) { continue; }
          return res.send({ success: false, text: `Bad value for user setting ${key}`, i18n: 'api.users.settingsUpdateFailed' });
        }
        if (Object.hasOwn(enumKeys, key) && !enumKeys[key].includes(val)) { continue; }
        merged[key] = val;
      }

      // One settings record per user is shared by every app, keep it to what a person could set
      // A record already over the cap can still shrink
      const size = JSON.stringify(merged).length;
      if (size > User.#MAX_SETTINGS_SIZE && size >= JSON.stringify(req.settingUser.settings ?? {}).length) {
        return res.send({ success: false, text: 'User settings too large', i18n: 'api.users.settingsUpdateFailed' });
      }

      // res.send, not res.serverError -- wise mounts this handler too and has no res.serverError.
      User.saveFields(req.settingUser, { settings: merged }).then((found) => {
        if (!found) {
          return res.send({ success: false, text: 'User settings update failed', i18n: 'api.users.settingsUpdateFailed' });
        }
        return res.send({ success: true, text: 'Updated user settings successfully', i18n: 'api.users.settingsUpdated' });
      }, (err) => {
        console.log('ERROR - %s %s settings update error', req.method, ArkimeUtil.sanitizeStr(req.originalUrl), util.inspect(err, false, 50));
        return res.send({ success: false, text: 'User settings update failed', i18n: 'api.users.settingsUpdateFailed' });
      });
    };
  }

  /**
   * GET route handler returning just the shared cross-app Vuetify theme
   * keys (`vuetifyTheme` / `vuetifyCustomTheme`) from the logged-in
   * user's settings. Registered directly by wise; cont3xt / parliament
   * read these via /api/user instead. The route sets up `req.settingUser`
   * via `Auth.getSettingUserDb`.
   */
  static apiGetSettings (req, res) {
    const settings = req.settingUser?.settings ?? {};
    return res.send(Object.fromEntries(User.USER_SETTINGS_KEYS.map(k => [k, settings[k]])));
  }

  // POST route handler persisting the shared cross-app user-settings keys.
  // Registered directly by cont3xt / parliament / wise; viewer builds its
  // own handler from apiUpdateSettingsHandler with a wider allowlist.
  static apiUpdateSettings = User.apiUpdateSettingsHandler(User.USER_SETTINGS_KEYS, User.USER_SETTINGS_OBJECT_KEYS);

  /******************************************************************************/
  // TOTP (Two-Factor Authentication) APIs
  /******************************************************************************/

  static #verifyTotp (stored, token, userId) {
    const secret = Auth.store2totp(stored, userId);
    if (!secret) {
      return false;
    }
    try {
      // verifySync throws on malformed tokens (non-digits, wrong length, etc)
      const result = otplib.verifySync({ secret, token, ...User.#totpOptions });
      // Each code works once, one that was seen being typed is no use to anyone else
      if (!result.valid || result.timeStep <= (User.#totpLastSteps.get(userId) ?? -1)) { return false; }
      User.#totpLastSteps.set(userId, result.timeStep);
      return true;
    } catch (err) {
      return false;
    }
  }

  // Verify a TOTP code for this user (with rate limiting)
  verifyTotp (code) {
    if (!this.totpSecret) {
      return false;
    }
    // A missing or malformed code isn't a guess, so don't let it use up the user's attempts
    if (typeof code !== 'string' || !/^\d{6}$/.test(code)) {
      return false;
    }
    if (!this.#checkTotpRateLimit()) {
      return 'rate-limited';
    }
    if (!User.#verifyTotp(this.totpSecret, code, this.userId)) {
      this.#recordTotpFailure();
      return false;
    }
    this.#clearTotpAttempts();
    return true;
  }

  #checkTotpRateLimit () {
    return (User.#totpAttempts.get(this.userId) || 0) < User.#totpMaxAttempts;
  }

  #recordTotpFailure () {
    const attempts = (User.#totpAttempts.get(this.userId) || 0) + 1;
    User.#totpAttempts.set(this.userId, attempts);
  }

  #clearTotpAttempts () {
    User.#totpAttempts.delete(this.userId);
  }

  static #generateTotpSecret () {
    return otplib.generateSecret();
  }

  static #getTotpKeyUri (userId, secret, issuer = 'Arkime') {
    return otplib.generateURI({ issuer, label: userId, secret, type: 'totp', ...User.#totpOptions });
  }

  /**
   * GET - /api/user/totp/status
   *
   * Check if TOTP is enabled for the current user
   * @name /user/totp/status
   * @returns {boolean} success - Whether the request was successful.
   * @returns {boolean} enabled - Whether TOTP is enabled for this user.
   */
  static apiGetTotpStatus (req, res) {
    return res.json({
      success: true,
      enabled: !!req.settingUser.totpSecret
    });
  }

  /**
   * POST - /api/user/totp/setup
   *
   * Start TOTP enrollment - generates a new secret and returns the QR code URI.
   * The secret is not saved until confirmed with a valid code. Fails if TOTP is
   * already enabled, it must be disabled (which needs a code) first.
   * @name /user/totp/setup
   * @returns {boolean} success - Whether the setup initiation was successful.
   * @returns {string} secret - The TOTP secret (Base32 encoded) for manual entry.
   * @returns {string} qrCodeDataUrl - The QR code as a data URL for display.
   */
  static async apiSetupTotp (req, res) {
    // The new secret is returned to the caller, so only enroll yourself
    if (req.settingUser.userId !== req.user.userId) {
      return res.serverError(403, 'Can only set up two-factor authentication for yourself', 'api.users.totpSelfOnly');
    }

    // Replacing a factor must prove the current one, which disable already requires
    if (req.settingUser.totpSecret) {
      return res.serverError(403, 'Two-factor authentication is already enabled, disable it first', 'api.users.totpAlreadyEnabled');
    }

    const secret = User.#generateTotpSecret();
    const qrCodeUri = User.#getTotpKeyUri(req.settingUser.userId, secret);

    // Store encrypted pending secret server-side; overwrites any previous setup
    User.#totpPendingSecrets.set(req.settingUser.userId, Auth.totp2store(secret));
    // Codes of the old secret say nothing about this one's
    User.#totpLastSteps.delete(req.settingUser.userId);

    try {
      const qrCodeDataUrl = await QRCode.toDataURL(qrCodeUri);
      return res.json({
        success: true,
        secret,
        qrCodeDataUrl
      });
    } catch (err) {
      console.log('ERROR - Failed to generate QR code', err);
      User.#totpPendingSecrets.delete(req.settingUser.userId);
      return res.serverError(500, 'Failed to generate QR code', 'api.users.totpQrFailed');
    }
  }

  /**
   * POST - /api/user/totp/confirm
   *
   * Confirm TOTP enrollment by verifying a code from the authenticator app.
   * If valid, the secret is encrypted and saved to the user record.
   * @name /user/totp/confirm
   * @returns {boolean} success - Whether the confirmation was successful.
   * @returns {string} text - The success/error message to display to the user.
   */
  static async apiConfirmTotp (req, res) {
    if (req.settingUser.userId !== req.user.userId) {
      return res.serverError(403, 'Can only set up two-factor authentication for yourself', 'api.users.totpSelfOnly');
    }

    if (!ArkimeUtil.isString(req.body.code)) {
      return res.serverError(403, 'Missing verification code', 'api.users.totpMissingCode');
    }

    if (req.settingUser.totpSecret) {
      User.#totpPendingSecrets.delete(req.settingUser.userId);
      return res.serverError(403, 'Two-factor authentication is already enabled, disable it first', 'api.users.totpAlreadyEnabled');
    }

    if (!req.settingUser.#checkTotpRateLimit()) {
      return res.serverError(429, 'Too many attempts. Try again later.', 'api.users.tooManyAttempts');
    }

    const pendingStore = User.#totpPendingSecrets.get(req.settingUser.userId);
    if (!pendingStore) {
      return res.serverError(403, 'No pending TOTP setup. Please start setup again.', 'api.users.totpNoPendingSetup');
    }

    if (!User.#verifyTotp(pendingStore, req.body.code, req.settingUser.userId)) {
      req.settingUser.#recordTotpFailure();
      return res.serverError(403, 'Invalid verification code', 'api.users.totpInvalidCode');
    }

    req.settingUser.#clearTotpAttempts();
    const user = req.settingUser;
    User.#totpPendingSecrets.delete(user.userId);

    try {
      if (!await User.saveFields(user, { totpSecret: pendingStore })) {
        return res.serverError(403, 'Unknown user', 'api.users.unknownUser');
      }
      return res.json({
        success: true,
        text: 'Two-factor authentication enabled successfully',
        i18n: 'api.users.totpEnabled'
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/user/totp/confirm update error`, util.inspect(err, false, 50));
      return res.serverError(500, 'Failed to enable two-factor authentication', 'api.users.totpEnableFailed');
    }
  }

  /**
   * POST - /api/user/totp/disable
   *
   * Disable TOTP for a user. Admins (usersAdmin) can disable anyone's TOTP.
   * Regular users must provide a valid TOTP code to disable their own.
   * @name /user/totp/disable
   * @returns {boolean} success - Whether the disable operation was successful.
   * @returns {string} text - The success/error message to display to the user.
   */
  static async apiDisableTotp (req, res) {
    const user = req.settingUser;

    if (!user.totpSecret) {
      return res.serverError(403, 'Two-factor authentication is not enabled', 'api.users.totpNotEnabled');
    }

    // Admins can disable OTHER users' TOTP without code, but not their own
    const isAdmin = req.user.hasRole('usersAdmin');
    const isSelf = req.user.userId === user.userId;

    if (isSelf || !isAdmin) {
      // Must provide valid TOTP code to disable your own (even admins)
      if (!ArkimeUtil.isString(req.body.code)) {
        return res.serverError(403, 'TOTP code required', 'api.users.totpCodeRequired');
      }

      const result = user.verifyTotp(req.body.code);
      if (result === 'rate-limited') {
        return res.serverError(429, 'Too many attempts. Try again later.', 'api.users.tooManyAttempts');
      }
      if (!result) {
        return res.serverError(403, 'Invalid verification code', 'api.users.totpInvalidCode');
      }
    }
    // else: admin disabling another user's TOTP - no code required

    // Only disable TOTP if we have the same admin role(s)
    const missingRole = User.#missingAdminRole(req.user, user);
    if (missingRole) {
      return res.serverError(403, `Not allowed to disable TOTP for ${missingRole}`, 'api.users.notAllowedDisableTotp', { role: missingRole });
    }

    try {
      if (!await User.saveFields(user, { totpSecret: User.UNSET_FIELD })) {
        return res.serverError(403, 'Unknown user', 'api.users.unknownUser');
      }
      return res.json({
        success: true,
        text: 'Two-factor authentication disabled successfully',
        i18n: 'api.users.totpDisabled'
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/user/totp/disable update error`, util.inspect(err, false, 50));
      return res.serverError(500, 'Failed to disable two-factor authentication', 'api.users.totpDisableFailed');
    }
  }

  /******************************************************************************/
  // Regression Tests APIs
  /******************************************************************************/

  /**
   * Delete all the users
   */
  static async apiDeleteAllUsers (req, res, next) {
    await User.#implementation.deleteAllUsers();
    User.flushCache();
    return res.send({ success: true });
  }

  /**
   * Convert array of roles to set of fully expanded roles
   */
  static async roles2ExpandedSet (roles, includeDisabled = false) {
    return (await User.#expandFields({ roles }, false, includeDisabled)).allRoles;
  }

  /**
   * Set the cols in allSettings that an enabled role gives. A role's own value wins over what its own
   * roles have, and each role is only looked at once so a circular one ends.
   * @ignore
   */
  static async #roleSettings (roles, cols, allSettings) {
    const colsSeen = new Map(); // role => cols already looked for in it
    const queue = roles.map(r => [r, cols]);
    while (queue.length) {
      const [r, want] = queue.shift();
      if (!r || systemRolesMapping.has(r)) { continue; }

      const seen = colsSeen.get(r) ?? new Set();
      colsSeen.set(r, seen);
      const need = want.filter(col => !seen.has(col));
      if (need.length === 0) { continue; }
      need.forEach(seen.add, seen);

      const role = await User.#getUnexpandedRole(r);
      if (!role || !role.enabled) { continue; }

      const unset = [];
      for (const col of need) {
        if (role[col] === undefined || role[col] === null) {
          unset.push(col);
        } else if (role[col]) {
          allSettings[col] ||= role[col]; // not |=, checkPermissions needs booleans
        }
      }
      if (unset.length === 0) { continue; }

      if (role.roles?.includes('superAdmin')) {
        for (const col of unset) {
          if (DEFAULT_PERMISSIONS[col]) { allSettings[col] ||= true; }
        }
      } else {
        queue.push(...(role.roles ?? []).map(r2 => [r2, unset]));
      }
    }
  }

  /**
   * Compute the expanded roles, settings, expression and timeLimit for a user
   * from itself and the enabled roles it uses. Doesn't modify user, so callers
   * can swap the results in with no await in between.
   * @ignore
   */
  static async #expandFields (user, withSettings = true, includeDisabled = false) {
    const allRoles = new Set();
    const allSettings = {};
    // Kept apart, each is parsed on its own so one can't change how another combines
    const allExpressions = [];
    let allTimeLimit = user.timeLimit;

    // The roles we need to process to see if any subroles
    // Skip empty roles, older addUser.js --roles '' saved them
    const rolesQ = [...user.roles ?? []].filter(r => r);

    // A usersAdmin can edit any role, so roles never grant or restrict a superAdmin,
    // only its own record does, with DEFAULT_PERMISSIONS for anything left unset
    const isSuperAdmin = rolesQ.includes('superAdmin');

    // First do settings, skipped when only the roles are wanted
    const needSettings = [];
    for (const col of withSettings ? allSettingColumns : []) {
      // null means cleared, which has to behave the same as never set or a
      // cleared field would silently mean "denied, ignore my roles". Clearing a
      // field is how db.pl users-update --unset restores role inheritance.
      if (user[col] !== undefined && user[col] !== null) {
        allSettings[col] = user[col];
      } else {
        needSettings.push(col);
      }
    }

    if (needSettings.length > 0 && !isSuperAdmin) {
      await User.#roleSettings(rolesQ, needSettings, allSettings);
    }

    for (const col of needSettings) {
      if (allSettings[col] === undefined) {
        allSettings[col] = isSuperAdmin ? DEFAULT_PERMISSIONS[col] : false;
      }
    }

    // Now do expression and timeLimit
    if (user.expression && user.expression.trim().length > 0) {
      allExpressions.push(user.expression.trim());
    }

    while (rolesQ.length) {
      const r = rolesQ.pop();

      // Deal with system roles first, they are easy
      if (systemRolesMapping.has(r)) {
        allRoles.add(r);
        systemRolesMapping.get(r).forEach(allRoles.add, allRoles);
        continue;
      }

      // Already processed
      if (allRoles.has(r)) { continue; }

      // See if role actually exists. A disabled role still counts for cycle
      // detection, since it can be enabled later
      const role = await User.#getUnexpandedRole(r);
      if (!role && includeDisabled) { allRoles.add(r); } // so does a missing one, it can be created later
      if (!role || (!role.enabled && !includeDisabled)) { continue; }
      allRoles.add(r);

      // A superAdmin is still a member, for sharing, just not restricted by it
      if (!isSuperAdmin && role.expression && role.expression.trim().length > 0) {
        allExpressions.push(role.expression.trim());
      }

      if (role.timeLimit !== undefined && !isSuperAdmin) {
        if (allTimeLimit === undefined) {
          allTimeLimit = role.timeLimit;
        } else {
          allTimeLimit = Math.min(allTimeLimit, role.timeLimit);
        }
      }

      // schedule any sub roles
      if (!role.roles) { continue; }
      role.roles.forEach(r2 => {
        if (!r2 || allRoles.has(r2)) { return; } // Empty or already processed
        rolesQ.push(r2);
      });
    }

    return { allRoles, allSettings, allExpressions, allTimeLimit };
  }

  /**
   * Determines whether the roles are valid.
   * Valid roles are system roles or roles that start with 'role:'
   * @returns {boolean} true if the roles are valid, false otherwise.
   */
  static validateRoles (roles) {
    for (const r of roles) {
      if (!systemRolesMapping.has(r) && !r.startsWith('role:')) {
        return false;
      }
    }

    return true;
  }

  /******************************************************************************/
  // Per User Methods
  /******************************************************************************/
  #allRoles;
  #allExpressions;
  #allTimeLimit;
  #allSettings = {};
  /**
   * Create the combined variables from ourselves and enabled roles we use.
   * force recomputes, the old values stay visible until the new ones are ready.
   */
  async expandFromRoles (force = false) {
    if (this.#allRoles !== undefined && !force) { return; }
    const { allRoles, allSettings, allExpressions, allTimeLimit } = await User.#expandFields(this);
    // No await between these, concurrent requests share this cached user
    this.#allRoles = allRoles;
    this.#allSettings = allSettings;
    this.#allExpressions = allExpressions;
    this.#allTimeLimit = allTimeLimit;
  }

  /**
   * Check if user has ANY of the roles in role2Check. The check can be against a single role or array of roles.
   */
  hasRole (role2Check) {
    if (!Array.isArray(role2Check)) {
      return this.#allRoles.has(role2Check);
    }

    for (const r of role2Check) {
      if (this.#allRoles.has(r)) {
        return true;
      }
    }
    return false;
  }

  /**
   * Check if user has ALL of the roles in role2Check. The check can be against a single role or array of roles.
   */
  hasAllRole (role2Check) {
    if (!Array.isArray(role2Check)) {
      return this.#allRoles.has(role2Check);
    }

    for (const r of role2Check) {
      if (!this.#allRoles.has(r)) {
        return false;
      }
    }
    return true;
  }

  /**
   * Denies access if the requesting user lacks the required role
   */
  static checkRole (role) {
    return async (req, res, next) => {
      if (!req.user.hasAllRole(role)) {
        console.log(`Permission denied to ${req.user.userId} while requesting resource: ${req._parsedUrl.pathname}, using role ${role}`);
        return res.serverError(403, 'You do not have permission to access this resource', 'api.users.noPermission');
      }
      next();
    };
  }

  /**
   * Denies access unless the requesting user has at least one of the required roles (OR logic)
   */
  static checkAnyRole (roles) {
    return async (req, res, next) => {
      if (!req.user.hasRole(roles)) {
        console.log(`Permission denied to ${req.user.userId} while requesting resource: ${req._parsedUrl.pathname}, using any role ${roles}`);
        return res.serverError(403, 'You do not have permission to access this resource', 'api.users.noPermission');
      }
      next();
    };
  }

  /**
   * Denies access if the setting user lacks ANY of the required roles (OR logic)
   */
  static checkSettingUserAnyRole (roles) {
    return async (req, res, next) => {
      if (!req.settingUser.hasRole(roles)) {
        console.log(`Permission denied to ${req.settingUser.userId} while requesting resource: ${req._parsedUrl.pathname}, requires one of roles ${roles}`);
        return res.serverError(403, 'You do not have permission to access this resource', 'api.users.noPermission');
      }
      next();
    };
  }

  /**
   * Fails request if a roleId is given in the body, but the user is not a roleAssigner for the given role
   */
  static async checkAssignableRole (req, res, next) {
    const role = req.body.roleId;

    if (role !== null && role !== undefined && (!ArkimeUtil.isString(role) || !(await req.user.getAssignableRoles(req.user.userId)).includes(role))) {
      console.log(`Permission denied to ${req.user.userId} while requesting resource: ${req._parsedUrl.pathname}, for assignment-access to role ${ArkimeUtil.sanitizeStr(role)}`);
      return res.serverError(403, 'You do not have permission to access this resource', 'api.users.noPermission');
    }
    next();
  }

  /**
   *
   */
  static checkPermissions (permissions) {
    const inversePermissions = {
      hidePcap: true,
      hideFiles: true,
      hideStats: true,
      disablePcapDownload: true,
      disableCron: true,
      hideDetections: true,
      hideFeatherprint: true
    };

    return (req, res, next) => {
      function err(permission) {
        console.log(`Permission denied to ${req.user.userId} while requesting resource: ${req._parsedUrl.pathname}, using permission ${permission}`);
        return res.serverError(403, 'You do not have permission to access this resource', 'api.users.noPermission');
      }

      for (const permission of permissions) {
        if (permission === 'webEnabled' && !req.user.webEnabled) {
          return err(permission);
        }

        if ((req.user.#allSettings[permission] === false && !inversePermissions[permission]) ||
           (req.user.#allSettings[permission] === true && inversePermissions[permission])) {
          return err(permission);
        }
      }
      next();
    };
  }

  /**
   * Transfer ownership of a resource by updating the owner property
   * Only if the resource creator has changed
   * AND the user is an admin or the creator
   * AND the new creator is a valid user
   * If none of the above, sends a server error response
   * @param {Object} req The request object
   * @param {Object} res The response object
   * @param {Object} resource The resource from the client
   * @param {Object} dbResource The resource from the database
   * @param {String} creatorProperty The property name of the creator
   * @returns {boolean} true if the owner was set, false otherwise
   */
  static async setOwner (req, res, resource, dbResource, creatorProperty) {
    if (!resource[creatorProperty]) { // keep same owner
      if (dbResource[creatorProperty]) {
        resource[creatorProperty] = dbResource[creatorProperty];
      }
      return true;
    }

    // reject non-string / empty creator values; otherwise truthy non-strings
    // would silently bypass the isString check below and be persisted,
    // breaking ownership
    if (!ArkimeUtil.isString(resource[creatorProperty])) {
      res.serverError(403, 'Permission denied', 'api.users.permissionDenied');
      return false;
    }

    if ( // if the resource has a new creator
      resource[creatorProperty] !== dbResource[creatorProperty] &&
      ArkimeUtil.isString(resource[creatorProperty])) {
      const settingUser = req.settingUser || req.user;

      if ( // and the user is an admin or the creator of the resource
        settingUser.userId !== dbResource[creatorProperty] &&
        !settingUser.hasRole(Auth.appAdminRole)
      ) {
        res.serverError(403, 'Permission denied', 'api.users.permissionDenied');
        return false;
      }

      // check if user is valid before updating it
      // comma/newline separated value -> array of values
      let user = ArkimeUtil.commaOrNewlineStringToArray(resource[creatorProperty]);
      user = await User.validateUserIds(user);

      // set the valid user as the new owner (there should only be one valid user)
      if (user.validUsers?.length) {
        resource[creatorProperty] = user.validUsers[0];
        return true;
      }

      res.serverError(404, 'User not found', 'api.users.userNotFound');
      return false;
    }

    return true;
  }

  /**
   * Return set of all roles expanded for ourselves
   */
  async getRoles () {
    if (this.#allRoles === undefined) {
      await this.expandFromRoles();
    }

    return this.#allRoles;
  }

  /**
   * Return one of the allSettingColumns permissions, expanded from ourselves
   * and the roles we have. webEnabled isn't one of them, it has no roles.
   */
  getPermission (permission) {
    return this.#allSettings[permission];
  }

  // The forced expressions as one string, for display and logs only. Searches must
  // parse getExpressions() one at a time, user text can unbalance this string.
  getExpression () {
    if (!this.#allExpressions?.length) { return undefined; }
    return this.#allExpressions.map(e => `(${e})`).join(' && ');
  }

  // The user's and each role's forced expression, every one must match
  getExpressions () {
    return this.#allExpressions ?? [];
  }

  getTimeLimit () {
    return this.#allTimeLimit;
  }

  /**
   * Returns all roles that the current user has assignment access to
   */
  async getAssignableRoles (userId) {
    // No users db, like an anonymous WISE, so there are no roles to assign
    if (!User.#implementation) { return []; }
    return await User.#implementation.getAssignableRoles(userId);
  }

  /**
   * Update the roles of a user on login
   */
  async updateDynamicRoles (vals) {
    if (!User.#dynamicRolesFuncs) { return; }

    // Expressions get a curated copy as `this`, not the raw record, so they
    // can't read passStore/totpSecret/cont3xt keys
    const thisView = Object.freeze(Object.fromEntries(searchColumns.map(c => [c, this[c]])));

    const newRoles = [];
    for (const [role, func] of User.#dynamicRolesFuncs) {
      try {
        const result = await func.call(thisView, vals);
        if (result) {
          newRoles.push(role);
        }
      } catch (e) {
        console.log(`ERROR - user-role-mappings function for '${role}' failed:`, e.message);
      }
    }

    // Can't be saved, and #finishUser cut this.roles so it doesn't say what the stored ones give
    if (readOnly) {
      this.roles = newRoles;
      await this.expandFromRoles(true);
      this.roles = newRoles.filter(role => role === 'usersAdmin');
      return;
    }

    if (newRoles.length === this.roles.length && [...newRoles].sort().join() === [...this.roles].sort().join()) {
      return;
    }

    await User.saveFields(this, { roles: newRoles });
    await this.expandFromRoles(true);
  }

  // A background poll runs its request in this, so an open idle tab doesn't count as using Arkime
  static withoutLastUsed (fn) {
    return User.#noLastUsed.run(true, fn);
  }

  // Set last used info for user, should only be used by Auth
  async setLastUsed () {
    if (!readOnly && !User.#noLastUsed.getStore()) {
      try {
        const now = Date.now();
        if (!this.lastUsed || (now - this.lastUsed) > User.lastUsedMinInterval) {
          this.lastUsed = now;
          await User.#implementation.setLastUsed(this.userId, now);
        }
      } catch (err) {
        if (ArkimeConfig.debug) {
          console.log('DEBUG - user lastUsed update error', err);
        }
      }
    }
  }

  async logRoleFailure (role) {
    try {
      const roles = Array.isArray(role) ? role : [role];
      let urm;
      if (!User.#dynamicRolesFuncs) {
        urm = 'not using';
      } else {
        urm = '{' + roles.map(r => `${r}: ${User.#dynamicRolesFuncs.has(r) ? 'set' : 'cleared'}`).join(', ') + '}';
      }
      console.log('Missing %s role - userId: %s roles: %s expanded roles: %s user-role-mappings: %s', roles.join(','), this.userId, this.roles, await this.getRoles(), urm);
    } catch (e) {
      console.log('ERROR - logRoleFailure failed:', e.message);
    }
  }
}

/******************************************************************************/
// Clean User
/******************************************************************************/

function cleanUser (user) {
  user.userName = ArkimeUtil.safeStr(user.userName || '');
  user.lastUsed = user.lastUsed || 0;

  const isRole = user.userId?.startsWith('role:');

  // Do not set defaults on the allSettingColumns
  user.expression = user.expression || '';
  user.timeLimit = user.timeLimit || undefined;

  // By default give access to all user stuff if the user never had roles
  if (user.roles === undefined) {
    user.roles = isRole ? [] : ['arkimeUser', 'cont3xtUser', 'parliamentUser', 'wiseUser'];
  }

  // Convert createEnabled to usersAdmin role
  if (user.createEnabled && !user.roles.includes('usersAdmin')) {
    user.roles.push('usersAdmin');
  }
  delete user.createEnabled;
}

/******************************************************************************/
// Clean Search User
/******************************************************************************/
function cleanSearchUser (iuser) {
  const ouser = {};
  for (const col of searchColumns) {
    ouser[col] = iuser[col];
  }
  cleanUser(ouser);
  return ouser;
}

/******************************************************************************/
// Sort Users
/******************************************************************************/
const allowedSortFields = { userId: 1, userName: 1, enabled: 1, webEnabled: 1, headerAuthEnabled: 1, createEnabled: 1, removeEnabled: 1, lastUsed: 1, roles: 1 };

function sortUsers (users, sortField, sortDescending) {
  if (users.length <= 1) { return; }

  if (!allowedSortFields[sortField]) {
    sortField = 'userId';
  }

  if (typeof users[0][sortField] === 'string') {
    if (sortDescending) {
      users.sort((b, a) => { return a[sortField].localeCompare(b[sortField]); });
    } else {
      users.sort((a, b) => { return a[sortField].localeCompare(b[sortField]); });
    }
  } else {
    if (sortDescending) {
      users.sort((b, a) => { return a[sortField] - b[sortField]; });
    } else {
      users.sort((a, b) => { return a[sortField] - b[sortField]; });
    }
  }
}
/******************************************************************************/
// Users DB, a collection on whatever backend the url picks
/******************************************************************************/
const VERSION_CONFLICT = { meta: { body: { error: { type: 'version_conflict_engine_exception' } } } };

class UserDbImplementation {
  #conn;
  #users;
  #prefix;
  #schemaVersion;
  #schemaVersionLoaded;

  constructor (options) {
    this.#prefix = ArkimeUtil.formatPrefix(options.prefix);
    this.#conn = ArkimeUtil.dbConnect(options.url, { ...options, prefix: this.#prefix });

    // Names match the layouts each backend used before collections
    this.#users = this.#conn.collection('users', {
      fields: {
        userId: { type: 'keyword', indexed: true },
        userName: { type: 'keyword', indexed: true },
        enabled: 'boolean',
        webEnabled: 'boolean',
        headerAuthEnabled: 'boolean',
        createEnabled: 'boolean',
        removeEnabled: 'boolean',
        lastUsed: { type: 'date', indexed: true },
        roles: 'keyword',
        roleAssigners: 'keyword'
      },
      es: { dbpl: true },
      sqlite: { idColumn: 'userId' }
    });

    // soft fetch (no minVersion): the users db may not have the sessions3 template
    this.#schemaVersionLoaded = this.#conn.schemaVersion?.()
      .then((version) => { this.#schemaVersion = version; return version; }, () => undefined);

    if (!Auth.isAnonymousMode()) {
      // Now, a script like addUser.js can have closed the db by the next tick
      const others = this.#conn.otherPrefixTables?.('users') ?? [];
      if (others.length) {
        console.log(`WARNING - There are no users with the prefix '${this.#prefix}' in ${ArkimeUtil.sanitizeStr(this.#conn.db.name)}, but there are in ${others.join(', ')}. Apps that share a SQLite usersDbUrl need the same usersDbPrefix`);
      }
      process.nextTick(async () => {
        try {
          await this.#users.check();
        } catch (err) {
          console.log(`ERROR - ${err.message}`, err.cause?.message ?? '');
          process.exit(1);
        }
      });
    }
  }

  connection (prefix) {
    return prefix === undefined ? this.#conn : (this.#conn.withPrefix?.(prefix) ?? this.#conn);
  }

  getPrefix () {
    return this.#prefix;
  }

  getSchemaVersion () {
    return this.#schemaVersion;
  }

  loadedSchemaVersion () {
    return this.#schemaVersionLoaded;
  }

  async flush (cluster) {
    await this.#users.flush({ cluster });
    await this.#users.refresh({ cluster });
  }

  async close () {
    await this.#conn.close();
  }

  // search against user index, promise only
  async searchUsers (query) {
    const and = [{ userId: { $ne: '_moloch_shared' } }];
    if (query.noRoles) {
      and.push({ $not: { userId: { $prefix: 'role:' } } });
    }

    const searchFields = (query.searchFields ?? []).filter(field => field === 'userId' || field === 'userName' || field === 'roles');
    if (query.filter && searchFields.length) {
      if (query.filter.startsWith('!') && searchFields.includes('roles')) {
        // a leading ! excludes users that have a matching role
        and.push({ $not: { roles: { $wildcard: `*${query.filter.slice(1)}*` } } });
      } else {
        and.push({ $or: searchFields.map(field => ({ [field]: { $wildcard: `*${query.filter}*` } })) });
      }
    }

    const sortField = allowedSortFields[query.sortField] ? query.sortField : 'userId';
    const params = {
      where: { $and: and },
      sort: { [sortField]: query.sortDescending === true ? 'desc' : 'asc' },
      from: query.from ?? 0,
      size: query.size,
      fields: searchColumns
    };

    // If the ES index's mapping has the sort field as `text` (instead of
    // the canonical `keyword`), ES refuses with "Fielddata is disabled
    // on [field]". Retry without sort + do an in-memory sort below.
    let result;
    let sortInMemory = false;
    try {
      result = await this.#users.find(params);
    } catch (err) {
      const isFielddata = err?.meta?.body?.error?.root_cause?.[0]?.type === 'illegal_argument_exception' &&
        /Fielddata is disabled/.test(err?.meta?.body?.error?.root_cause?.[0]?.reason || '');
      if (!isFielddata) { throw err; }
      delete params.sort;
      sortInMemory = true;
      result = await this.#users.find(params);
    }

    const users = result.data.map(({ id, doc }) => {
      const user = cleanSearchUser(doc);
      user.id = id;
      return Object.assign(new User(), user);
    });
    if (sortInMemory) { sortUsers(users, sortField, query.sortDescending === true); }

    return { users, total: result.total };
  }

  // Return ALL users with full raw data (incl passStore/cont3xt), promise only
  async getAllUsers () {
    const { data } = await this.#users.find();
    return data.map(h => h.doc);
  }

  // Return a user from DB, callback only
  getUser (userId, cb) {
    this.#users.get(userId).then(doc => cb(null, doc), err => cb(err, null));
  }

  async numberOfUsers () {
    return this.#users.count({ userId: { $ne: '_moloch_shared' } });
  }

  // Delete user, promise only
  async deleteUser (userId) {
    await this.#users.delete(userId);
    User.deleteCache(userId); // Delete again after db says it's done refreshing
  }

  // Set user, callback only
  setUser (userId, doc, cb) {
    const createOnly = !!doc._createOnly;
    delete doc._createOnly;
    this.#users.put(userId, doc, { createOnly }).then(() => {
      User.deleteCache(userId); // Delete again after db says it's done refreshing
      cb(null);
    }, (err) => {
      cb(err instanceof ArkimeDb.ConflictError ? VERSION_CONFLICT : err);
    });
  }

  async getVersioned (userId) {
    return this.#users.getVersioned(userId);
  }

  async putIfVersion (userId, doc, version) {
    User.deleteCache(userId);
    await this.#users.putIfVersion(userId, doc, version);
    User.deleteCache(userId); // Delete again after db says it's done refreshing
  }

  async updateUser (userId, fields) {
    const found = await this.#users.update(userId, fields);
    User.deleteCache(userId); // Delete again after db says it's done refreshing
    return found;
  }

  async setLastUsed (userId, now) {
    await this.#users.update(userId, { lastUsed: now }, { refresh: false });
  }

  async allRoles () {
    const { data } = await this.#users.find({ where: { userId: { $prefix: 'role:' } }, fields: ['userId'] });
    return data.map(h => h.id);
  }

  async getAssignableRoles (userId) {
    const { data } = await this.#users.find({ where: { userId: { $prefix: 'role:' }, roleAssigners: userId }, fields: ['userId'] });
    return data.map(h => h.id);
  }

  async deleteAllUsers () {
    await this.#users.refresh();
    await this.#users.deleteAll();
  }
}

module.exports = User;

const Auth = require('../common/auth');
const ArkimeUtil = require('../common/arkimeUtil');
const ArkimeDb = require('../common/arkimeDb');
const ArkimeConfig = require('../common/arkimeConfig');
