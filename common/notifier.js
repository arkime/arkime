/******************************************************************************/
/* notifier.js  -- common notifier code
 *
 * Copyright Yahoo Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

'use strict';

const path = require('path');
const util = require('util');
const fs = require('fs');
const User = require('./user');
const ArkimeUtil = require('./arkimeUtil');
const ArkimeConfig = require('./arkimeConfig');

class Notifier {
  static notifierTypes;

  static #notifiers;
  static #forward;
  static #defaultAlerts = { esRed: false, esDown: false, esDropped: false, outOfDate: false, noPackets: false };

  /**
   * @ignore
   * Have another viewer send every alert, it has the notifiers
   * @param {function} fn - async (id, alertMessage) => the notifier's name, throws when it wasn't sent
   */
  static forwardAlerts (fn) { Notifier.#forward = fn; }

  static initialize (options) {
    // Names match the layouts each backend used before collections
    const conn = User.dbConnect(options.prefix);
    Notifier.#notifiers = conn.collection('notifiers', {
      fields: {
        name: { type: 'keyword', indexed: true },
        users: 'keyword',
        roles: 'keyword'
      },
      es: { dbpl: true }
    });

    Notifier.notifierTypes = {};

    let registered; // the types the file being loaded registers

    const api = {
      register: (str, info) => {
        if (options.issueTypes) { info.alerts = options.issueTypes; }
        Notifier.notifierTypes[str] = info;
        registered.push(str);
      }
    };

    // look for all notifier providers and initialize them
    const files = fs.globSync(path.join(__dirname, 'notifier.*.js'));
    for (const file of files) {
      registered = [];
      const notifier = require(file);
      notifier.init(api);
      Notifier.loadI18n(file, registered);
    }
  }

  /**
   * @ignore
   * A notifier ships its field help in other languages in a <name>.i18n.json
   * next to its <name>.js, so one dropped in brings its own and the shared
   * locale files don't change:
   *   { "<lang>": { "<type>": { "fields": { "<field name>": { "help": "..." } } } } }
   * English is the field's description. A {name} in a help is filled from the
   * field's descriptionParams, so numbers the code defines aren't repeated.
   * What a type's validate refuses is translated beside the fields:
   *   { "<lang>": { "<type>": { "messages": { "<key>": "..." } } } }
   * English is the type's messages, validate returns the key and the page
   * fills a {name} from the params validate returned.
   * Each type the file registers gets its languages as info.i18n, which
   * /api/notifierTypes sends to the page. A type can also set i18n itself.
   */
  static loadI18n (file, types) {
    const i18nFile = file.replace(/\.js$/, '.i18n.json');
    let langs = {};
    if (fs.existsSync(i18nFile)) {
      try {
        langs = JSON.parse(fs.readFileSync(i18nFile, 'utf8'));
      } catch (err) {
        console.log(`ERROR - couldn't read ${i18nFile}, its notifiers stay in English:`, err.message);
      }
    }

    for (const type of types) {
      const info = Notifier.notifierTypes[type];
      const i18n = {};
      for (const lang of new Set([...Object.keys(langs), ...Object.keys(info.i18n ?? {})])) {
        const fields = { ...langs[lang]?.[type]?.fields, ...info.i18n?.[lang]?.fields };
        for (const field of info.fields ?? []) {
          const help = fields[field.name]?.help;
          if (typeof help !== 'string') { continue; }
          const params = field.descriptionParams ?? {};
          const filled = help.replace(/\{(\w+)\}/g, (match, key) => params[key] ?? match);
          i18n[lang] ??= { fields: {} };
          i18n[lang].fields[field.name] = { help: filled };
        }
        const messages = { ...langs[lang]?.[type]?.messages, ...info.i18n?.[lang]?.messages };
        for (const key of Object.keys(info.messages ?? {})) {
          if (typeof messages[key] !== 'string') { continue; }
          i18n[lang] ??= { fields: {} };
          i18n[lang].messages ??= {};
          i18n[lang].messages[key] = messages[key];
        }
      }
      info.i18n = i18n;
    }
  }

  // --------------------------------------------------------------------------
  // DB INTERACTIONS
  // --------------------------------------------------------------------------

  /**
   * @ignore
   * Get a notifier by id
   * @returns {object} { id, ...notifierDoc }
   */
  static async getNotifier (id) {
    const doc = await Notifier.#notifiers.get(id);
    return doc ? Object.assign(doc, { id }) : null;
  }

  /**
   * @ignore
   * Search notifiers with optional filters
   * @param {object} options
   * @param {string} options.name - Filter by exact name
   * @param {string} options.userId - Filter to notifiers accessible by this userId
   * @param {Array} options.roles - Filter to notifiers accessible by these roles
   * @param {boolean} options.all - If true, return all notifiers (admin mode)
   * @returns {Array} Array of { id, ...notifierDoc }
   */
  static async searchNotifiers (options = {}) {
    const and = [];
    if (options.name) { and.push({ name: options.name }); }
    if (!options.all && (options.userId || options.roles)) {
      const or = [];
      if (options.roles) { or.push({ roles: { $in: options.roles } }); }
      if (options.userId) { or.push({ users: options.userId }); }
      and.push({ $or: or });
    }

    const { data } = await Notifier.#notifiers.find({ where: { $and: and } });
    const results = data.map(({ id, doc }) => Object.assign(doc, { id }));
    results.sort((a, b) => (a.created ?? 0) - (b.created ?? 0) || (a.name ?? '').localeCompare(b.name ?? ''));
    return results;
  }

  /**
   * @ignore
   * Can user attach every notifier in ids, the same ones GET /api/notifiers lists for them.
   * Hunts and crons send alerts by id with the notifier's stored config, so check on attach.
   */
  static async canUseNotifiers (user, ids) {
    if (!ids?.length || user.hasRole('arkimeAdmin') || user.hasRole('parliamentAdmin')) { return true; }
    const allRoles = await user.getRoles();
    const notifiers = await Notifier.searchNotifiers({ userId: user.userId, roles: [...allRoles.keys()] });
    const allowed = new Set(notifiers.map(n => n.id));
    return ids.every(id => allowed.has(id));
  }

  /**
   * @ignore
   * Create a notifier document
   * @returns {string} The id of the created notifier
   */
  static async createNotifier (doc) {
    return Notifier.#notifiers.create(doc);
  }

  /**
   * @ignore
   * Delete a notifier by id
   */
  static async deleteNotifier (id) {
    await Notifier.#notifiers.delete(id);
  }

  /**
   * @ignore
   * Update a notifier by id
   */
  static async setNotifier (id, doc) {
    const docToSave = { ...doc };
    delete docToSave.id;
    await Notifier.#notifiers.put(id, docToSave);
  }

  /**
   * @ignore
   * Delete all notifiers (for regression tests)
   */
  static async deleteAllNotifiers () {
    await Notifier.#notifiers.deleteAll();
  }

  static async apiDeleteAllNotifiers (req, res) {
    await Notifier.deleteAllNotifiers();
    return res.send({ success: true });
  }

  // --------------------------------------------------------------------------
  // HELPERS
  // --------------------------------------------------------------------------

  /**
   * @private
   *
   * Checks that the notifier is valid.
   * Mutates the notifier if on/alerts properties are missing or the name has special chars.
   * @param {object} notifier - The notifier object to be checked
   * @returns {object|undefined} - { text, i18n, notifierI18n, params } to describe check error or undefined if all is good
   */
  static #validateNotifier (notifier) {
    if (!ArkimeUtil.isString(notifier.name)) {
      return { text: 'Missing a notifier name', i18n: 'api.notifiers.nameMissing' };
    }

    if (!ArkimeUtil.isString(notifier.type)) {
      return { text: 'Missing notifier type', i18n: 'api.notifiers.typeMissing' };
    }

    if (!notifier.fields) {
      return { text: 'Missing notifier fields', i18n: 'api.notifiers.fieldsMissing' };
    }

    if (!Array.isArray(notifier.fields)) {
      return { text: 'Notifier fields must be an array', i18n: 'api.notifiers.fieldsMustBeArray' };
    }

    notifier.name = notifier.name.replace(/[^-a-zA-Z0-9_: ]/g, '');
    if (notifier.name.length === 0) {
      return { text: 'Notifier name is empty', i18n: 'api.notifiers.nameEmpty' };
    }

    notifier.on ??= false;
    if (typeof notifier.on !== 'boolean') {
      return { text: 'Notifier on state must be true or false', i18n: 'api.notifiers.onMustBeBoolean' };
    }

    const type = notifier.type.toLowerCase();

    let foundNotifier;
    for (const n in Notifier.notifierTypes) {
      if (Notifier.notifierTypes[n].type === type) {
        foundNotifier = Notifier.notifierTypes[n];
      }
    }

    if (!foundNotifier) {
      return { text: 'Unknown notifier type', i18n: 'api.notifiers.unknownType' };
    }
    notifier.type = type; // store lowercase, parliament looks types up case sensitively

    // Senders call string methods on these, so a bad field would throw when an alert fires
    for (const field of notifier.fields) {
      if (typeof field !== 'object' || field === null || !ArkimeUtil.isString(field.name)) {
        return { text: 'Notifier fields must each have a name', i18n: 'api.notifiers.fieldNeedsName' };
      }
      if (field.value !== undefined && typeof field.value !== 'string' && typeof field.value !== 'boolean') {
        return { text: `Notifier field ${field.name} must be a string or true/false`, i18n: 'api.notifiers.fieldValueType', params: { field: field.name } };
      }
      // Senders write some of these straight into a protocol stream, like the syslog tag
      if (typeof field.value === 'string' && /[\u0000-\u001f\u007f]/.test(field.value)) {
        return { text: `Notifier field ${field.name} can not contain control characters`, i18n: 'api.notifiers.fieldControlChars', params: { field: field.name } };
      }
    }

    // check that required notifier fields exist
    for (const field of foundNotifier.fields) {
      if (field.required) {
        const sentField = notifier.fields.find(f => f.name === field.name);
        if (!sentField || !sentField.value) {
          return { text: `Missing a value for ${field.name}`, i18n: 'api.notifiers.fieldValueMissing', params: { field: field.name } };
        }
      }
    }

    // Type specific checks, like SNMPv3 settings that would send unprotected traps
    if (foundNotifier.validate) {
      const typeError = foundNotifier.validate(Object.fromEntries(notifier.fields.map(f => [f.name, f.value])));
      if (typeof typeError === 'string') { return { text: typeError }; }
      if (typeError) { return { text: typeError.text, notifierI18n: typeError.key, params: typeError.params }; }
    }

    notifier.alerts ??= Notifier.#defaultAlerts;
    if (typeof notifier.alerts !== 'object') {
      return { text: 'Alerts must be an object', i18n: 'api.notifiers.alertsMustBeObject' };
    }
    for (const a in notifier.alerts) {
      if (typeof notifier.alerts[a] !== 'boolean') {
        return { text: 'Alert must be true or false', i18n: 'api.notifiers.alertMustBeBoolean' };
      }
    }

    if (notifier.roles !== undefined && !ArkimeUtil.isStringArray(notifier.roles)) {
      return { text: 'Roles field must be an array of strings', i18n: 'api.notifiers.rolesMustBeArray' };
    }

    if (notifier.users !== undefined && !ArkimeUtil.isString(notifier.users, 0)) {
      return { text: 'Users field must be a string', i18n: 'api.notifiers.usersMustBeString' };
    }

    return;
  }

  /**
   * @ignore
   * What to log when saving fails. The db client's error has the request with the notifier's secrets in it,
   * and OpenSearch/Elasticsearch's message can quote a field's value.
   */
  static #saveError (err) {
    const esError = err?.meta?.body?.error;
    return ArkimeUtil.sanitizeStr([err?.statusCode ?? err?.code, esError ? esError.type : err?.message].filter(v => v !== undefined).join(' '));
  }

  /**
   * @private
   *
   * Sends what validateNotifier refused. A shared check names its message in the
   * locale files as i18n. A notifier type's own check names one of its messages
   * as notifierI18n, which the page finds in that type's i18n.
   */
  static #sendInvalid (res, invalid) {
    if (!invalid.notifierI18n) {
      return res.serverError(403, invalid.text, invalid.i18n, invalid.params);
    }
    return res.status(403).send({ success: false, text: invalid.text, notifierI18n: invalid.notifierI18n, i18nParams: invalid.params });
  }

  /**
   * @ignore
   * Send alertMessage to each notifier in a comma separated id list, fire and forget.
   * Once per id, so repeating an id can't fan out into a flood of alerts.
   */
  static issueAlerts (ids, alertMessage) {
    for (const id of new Set(ids.split(','))) {
      Notifier.issueAlert(id, alertMessage, () => {});
    }
  }

  static async issueAlert (id, alertMessage, continueProcess) {
    if (!id) {
      return continueProcess('No id supplied for notifier');
    }

    if (Notifier.#forward) {
      let notifierName;
      try {
        notifierName = await Notifier.#forward(id, alertMessage);
      } catch (err) {
        const msg = `ERROR - alert for notifier (${ArkimeUtil.sanitizeStr(id)}) not sent: ${ArkimeUtil.sanitizeLine(err.message)}`;
        console.log(msg);
        return continueProcess(msg);
      }
      return continueProcess(undefined, notifierName);
    }

    try {
      const notifier = await Notifier.getNotifier(id);

      if (!notifier) {
        const msg = `ERROR - Cannot find notifier (${ArkimeUtil.sanitizeLine(id)}), no alert can be issued`;
        if (ArkimeConfig.debug) { console.log(msg); }
        return continueProcess(msg);
      }

      let notifierDefinition;
      for (const n in Notifier.notifierTypes) {
        if (Notifier.notifierTypes[n].type === notifier.type.toLowerCase()) {
          notifierDefinition = Notifier.notifierTypes[n];
        }
      }
      if (!notifierDefinition) {
        const msg = `Cannot find notifier definition (for ${notifier.type}), no alert can be issued`;
        console.log(msg);
        return continueProcess(msg);
      }

      const config = {};
      for (const field of notifierDefinition.fields) {
        for (const configuredField of notifier.fields) {
          if (configuredField.name === field.name && configuredField.value !== undefined) {
            config[field.name] = configuredField.value;
          }
        }

        // If a field is required and nothing was set, then we have an error
        if (field.required && config[field.name] === undefined) {
          const msg = `Cannot find notifier field value: ${field.name}, no alert can be issued`;
          if (ArkimeConfig.debug) { console.log(msg); }
          return continueProcess(msg);
        }
      }

      notifierDefinition.sendAlert(config, alertMessage, null, (response) => {
        let err;
        // there should only be one error here because only one notifier alert is sent at a time
        if (response.errors) {
          for (const e in response.errors) {
            err = response.errors[e];
          }
        }
        return continueProcess(err, notifier.name);
      });
    } catch (err) {
      console.log('ERROR - Cannot find notifier (%s):', ArkimeUtil.sanitizeStr(id), util.inspect(err, false, 50));
      return continueProcess('Cannot find notifier, no alert can be issued');
    }
  }

  // --------------------------------------------------------------------------
  // APIs
  // --------------------------------------------------------------------------
  /**
   * A service that can be sent a notification.
   * @typedef Notifier
   * @type {object}
   * @property {string} name - The human readable name of the notifier. Must be unique.
   * @property {string} type - The type of notifier (e.g. email, slack, twilio).
   * @property {array} fields - The list of fields that need to be configured to use the notifier.
   * @property {number} created - The time the notifier was created. Format is seconds since the Unix epoch.
   * @property {number} updated - The time the notifier was last updated. Format is seconds since the Unix epoch.
   * @property {string} user - The ID of the user that created the notifier.
   * @property {Array} users - The list of userIds who have access to use this notifier.
   * @property {Array} roles - The list of roles who have access to use this notifier.
   */

  /**
   * GET - /api/notifiertypes
   *
   * Retrieves notifier types (admin only).
   * @name /notifiertypes
   * @returns {object} notifiers - The notifiers that Arkime knows about.
   */
  static apiGetNotifierTypes (req, res) {
    return res.send(Notifier.notifierTypes);
  }

  /**
   * GET - /api/notifiers
   *
   * Retrieves notifiers that have been configured.
   * @name /notifiers
   * @returns {Notifier[]} notifiers - The notifiers that have been created.
   */
  static async apiGetNotifiers (req, res) {
    try {
      const isAdmin = req.user.hasRole('arkimeAdmin') || req.user.hasRole('parliamentAdmin');

      let notifiers;
      if (isAdmin) {
        notifiers = await Notifier.searchNotifiers({ all: true });
      } else {
        const allRoles = await req.user.getRoles();
        const roles = [...allRoles.keys()];
        notifiers = await Notifier.searchNotifiers({ userId: req.user.userId, roles });
      }

      const results = notifiers.map((notifier) => {
        // client expects a string for users
        const users = notifier.users;
        notifier.users = '';
        if (users) {
          notifier.users = (Array.isArray(users) ? users : [users]).join(',') || '';
        }
        if (!isAdmin) {
          return { name: notifier.name, type: notifier.type, id: notifier.id };
        }
        return notifier;
      });

      return res.send(results);
    } catch (err) {
      return res.serverError(500, 'Error retrieving notifiers', 'api.notifiers.retrieveFailed');
    }
  }

  /**
   * POST - /api/notifier
   *
   * Creates a new notifier (admin only).
   * @name /notifier
   * @param {string} name - The name of the new notifier.
   * @param {string} type - The type of notifier.
   * @param {array} fields - The fields to configure the notifier.
   * @returns {boolean} success - Whether the create notifier operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   * @returns {Notifier} notifier - If successful, the notifier with name sanitized and created/user fields added.
   */
  static async apiCreateNotifier (req, res) {
    const invalid = Notifier.#validateNotifier(req.body);
    if (invalid) {
      return Notifier.#sendInvalid(res, invalid);
    }

    // add user and created date
    const doc = {
      name: req.body.name,
      type: req.body.type,
      fields: req.body.fields,
      on: !!req.body.on,
      alerts: req.body.alerts ?? Notifier.#defaultAlerts,
      roles: req.body.roles,
      user: req.user.userId,
      created: Math.floor(Date.now() / 1000)
    };

    // comma/newline separated value -> array of values
    let users = ArkimeUtil.commaOrNewlineStringToArray(req.body.users || '');
    users = await User.validateUserIds(users);
    doc.users = users.validUsers;

    try {
      const id = await Notifier.createNotifier(doc);

      doc.id = id;
      doc.users = doc.users.join(',');
      return res.json({
        success: true,
        notifier: doc,
        text: 'Created notifier!',
        i18n: 'settings.notifiers.successCreate',
        invalidUsers: users.invalidUsers
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/notifier (createNotifier)`, Notifier.#saveError(err));
      return res.serverError(500, 'Error creating notifier', 'api.notifiers.createFailed');
    }
  }

  /**
   * PUT - /api/notifier/:id
   *
   * Updates an existing notifier (admin only).
   * @name /notifier/:id
   * @param {string} id - The id of the notifier to update.
   * @param {string} type - The new type of notifier.
   * @param {array} fields - The new field values to configure the notifier.
   * @returns {boolean} success - Whether the update notifier operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   * @returns {Notifier} notifier - If successful, the updated notifier with name sanitized and updated field added/updated.
   */

  static async apiUpdateNotifier (req, res) {
    const invalid = Notifier.#validateNotifier(req.body);
    if (invalid) {
      return Notifier.#sendInvalid(res, invalid);
    }

    try {
      const notifier = await Notifier.getNotifier(req.params.id);

      if (!notifier) {
        return res.serverError(404, 'Notifier not found', 'api.notifiers.notFound');
      }

      // only on, name, fields, roles, users, alerts can change
      notifier.on = !!req.body.on;
      notifier.name = req.body.name;
      notifier.roles = req.body.roles;
      notifier.fields = req.body.fields;
      notifier.alerts = req.body.alerts ?? Notifier.#defaultAlerts;
      notifier.updated = Math.floor(Date.now() / 1000); // update/add updated time

      // comma/newline separated value -> array of values
      let users = ArkimeUtil.commaOrNewlineStringToArray(req.body.users || '');
      users = await User.validateUserIds(users);
      notifier.users = users.validUsers;

      await Notifier.setNotifier(req.params.id, notifier);
      notifier.id = req.params.id;
      notifier.users = notifier.users.join(',');
      res.json({
        notifier,
        success: true,
        invalidUsers: users.invalidUsers,
        text: 'Updated notifier successfully',
        i18n: 'settings.notifiers.successUpdate'
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/notifier/%s (updateNotifier)`, ArkimeUtil.sanitizeStr(req.params.id), Notifier.#saveError(err));
      return res.serverError(500, 'Error updating notifier', 'api.notifiers.updateFailed');
    }
  }

  /**
   * DELETE - /api/notifier/:id
   *
   * Deletes an existing notifier (admin only).
   * @name /notifier/:id
   * @returns {boolean} success - Whether the delete notifier operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async apiDeleteNotifier (req, res) {
    try {
      const notifier = await Notifier.getNotifier(req.params.id);

      if (!notifier) {
        return res.serverError(404, 'Notifier not found', 'api.notifiers.notFound');
      }

      await Notifier.deleteNotifier(req.params.id);
      res.json({
        success: true,
        text: 'Deleted notifier successfully',
        i18n: 'settings.notifiers.successDelete'
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/notifier/%s (deleteNotifier)`, ArkimeUtil.sanitizeStr(req.params.id), util.inspect(err, false, 50));
      return res.serverError(500, 'Error deleting notifier', 'api.notifiers.deleteFailed');
    }
  }

  /**
   * POST - /api/notifier/:id/test
   *
   * Tests an existing notifier (admin only).
   * @name /notifier/:id/test
   * @returns {boolean} success - Whether the test notifier operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static apiTestNotifier (req, res) {
    function continueProcess (err, notifierName) {
      if (err) {
        return res.serverError(500, `Error testing alert: ${err}`, 'api.notifiers.testFailed', { error: String(err) });
      }

      return res.json({
        success: true,
        text: `Successfully issued alert using the ${notifierName} notifier.`,
        i18n: 'settings.notifiers.successTest'
      });
    }

    Notifier.issueAlert(req.params.id, `Test alert from ${req.user.userId}`, continueProcess);
  }
}

module.exports = Notifier;
