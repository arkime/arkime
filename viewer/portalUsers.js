/******************************************************************************/
/* portalUsers.js -- The users db of the viewer a packet portal goes to, for the
 *                   viewers that dial it and have no users db of their own
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */

'use strict';

const { randomUUID } = require('crypto');
const Auth = require('../common/auth');
const ArkimeDb = require('../common/arkimeDb');
const ArkimeUtil = require('../common/arkimeUtil');
const Notifier = require('../common/notifier');
const User = require('../common/user');
const Config = require('./config');
const PacketPortal = require('./packetPortal');

// No user can have this userId, see User.isReservedUserId, so no user's token is good for this
const USER = 'packetPortal:users';
const MAX_BODY = 1024 * 1024;
const MAX_TERMS = 1000; // in one search
const FREE_TERMS = 50; // more than that has a time limit, like a search a user typed
const MAX_ALERT = 20000;
const ALERTS_PER_MINUTE = 60; // from one node
const ALERT_RETRY_MS = [2000, 10000, 30000];
const ALERT_REPEAT_MS = 5 * 60 * 1000; // longer than a node tries for
// Worth another try. One that was reset may have got there, its key keeps it from being sent twice
const NOT_CONNECTED = new Set(['ECONNREFUSED', 'ECONNRESET', 'ENOTFOUND', 'EAI_AGAIN', 'EHOSTUNREACH', 'ENETUNREACH']);

// Everything else stays with the viewer that has the users db. It sends the alerts too, so a node never has a notifier's passwords
const OPS = {
  users: new Set(['get', 'find']),
  views: new Set(['get', 'find']),
  shortcuts: new Set(['get', 'find', 'getMeta'])
};
// The same as esProxy leaves out
const USER_SECRETS = ['passStore', 'totpSecret', 'cont3xt'];
// Searching or sorting by a secret would be a way to guess it
const USER_FIELDS = new Set(['id', 'userId', 'userName', 'roles', 'roleAssigners', 'enabled', 'webEnabled', 'headerAuthEnabled', 'createEnabled', 'removeEnabled', 'lastUsed']);

const refuse = (msg) => Object.assign(new Error(msg), { statusCode: 400 });

function withoutSecrets (doc) {
  if (!doc) { return doc; }
  const copy = { ...doc };
  for (const key of USER_SECRETS) { delete copy[key]; }
  // So the node can refuse what needs the code, instead of taking them for someone without one
  if (doc.totpSecret) { copy.totpElsewhere = true; } else { delete copy.totpElsewhere; }
  return copy;
}

// Calls fn with each field of a where and its condition
function eachField (where, fn) {
  if (where === undefined || where === null) { return; }
  if (!ArkimeUtil.isPlainObject(where)) { throw refuse('Bad where'); }
  for (const [key, value] of Object.entries(where)) {
    if (key === '$and' || key === '$or') {
      if (!Array.isArray(value)) { throw refuse(`Bad ${key}`); }
      value.forEach(item => eachField(item, fn));
    } else if (key === '$not') {
      eachField(value, fn);
    } else {
      fn(key, value);
    }
  }
}

// How much work a where is, each condition and each value of a list
function countTerms (where) {
  let count = 0;
  const waiting = [where];
  while (waiting.length && count <= MAX_TERMS) {
    const item = waiting.pop();
    count++;
    if (item !== null && typeof item === 'object') { for (const value of Object.values(item)) { waiting.push(value); } }
  }
  return count;
}

// ----------------------------------------------------------------------------
// The viewer with the users db
// ----------------------------------------------------------------------------
class PortalUsers {
  static #alerts = new Map(); // node -> { start, count } of its current minute
  static #sent = new Map(); // node:key -> the promise of a notification it may ask for again

  /**
   * On a viewer that dials a portal, packetPortalNotify has the viewer it dials send every notification. Always with
   * usersDbUrl=portal://, that viewer has the notifiers.
   * @ignore
   */
  static #forwardAlerts () {
    // Can be set for every node, the viewer they dial has nowhere to send its own
    if (!PacketPortal.dialTarget() || !(User.dbConnect()?.portal || Config.getBool('packetPortalNotify', false))) { return; }
    Notifier.forwardAlerts(async (id, message) => {
      const key = randomUUID();
      for (let i = 0; ; i++) {
        try {
          return await PacketPortal.usersRequest(USER, { op: 'notify', id, message, key });
        } catch (err) {
          if (!NOT_CONNECTED.has(err.code) || i >= ALERT_RETRY_MS.length) { throw err; }
          await new Promise(resolve => setTimeout(resolve, ALERT_RETRY_MS[i]));
        }
      }
    });
    console.log('packetPortal: notifications are sent by the viewer the portal goes to');
  }

  static #notifyOnce (node, { id, message, key }) {
    if (key === undefined) { return PortalUsers.#notify(node, id, message); }
    if (!ArkimeUtil.isString(key) || key.length > 64) { throw refuse('Bad notification'); }
    const sentKey = `${node}:${key}`;
    let sent = PortalUsers.#sent.get(sentKey);
    if (!sent) {
      sent = PortalUsers.#notify(node, id, message);
      PortalUsers.#sent.set(sentKey, sent);
      const forget = () => PortalUsers.#sent.delete(sentKey);
      sent.then(() => setTimeout(forget, ALERT_REPEAT_MS).unref(), forget);
    }
    return sent;
  }

  static async #notify (node, id, message) {
    if (!ArkimeUtil.isString(id) || !ArkimeUtil.isString(message) || message.length > MAX_ALERT) { throw refuse('Bad notification'); }
    const now = Date.now();
    let minute = PortalUsers.#alerts.get(node);
    if (!minute || now - minute.start >= 60000) {
      minute = { start: now, count: 0 };
      PortalUsers.#alerts.set(node, minute);
    }
    if (++minute.count > ALERTS_PER_MINUTE) { throw Object.assign(new Error('Too many notifications'), { statusCode: 429 }); }

    return new Promise((resolve, reject) => {
      Notifier.issueAlert(id, message, (err, notifierName) => {
        // The error can have a webhook's url in it, which is its password
        if (err) { return reject(Object.assign(new Error('The notifier could not send it, test it in the settings of the viewer that has it'), { statusCode: 422 })); }
        resolve(notifierName ?? '');
      });
    });
  }

  /**
   * Exits when packetPortalUsers is set but can't be used safely
   * @ignore
   */
  static initialize () {
    PortalUsers.#forwardAlerts();
    if (!Config.getBool('packetPortalUsers', false)) { return; }
    if (!Config.get('serverSecret') && !Config.get('passwordSecret')) {
      console.log('ERROR - packetPortalUsers needs serverSecret or passwordSecret set');
      process.exit(1);
    }
    // Without a list any peer with the secret could make up a node name
    if (Object.keys(Config.configMap('packetportal-nodes', 'esproxy-sensors')).length === 0) {
      console.log('ERROR - packetPortalUsers needs a [packetportal-nodes] section with a pass for each node');
      process.exit(1);
    }
    if (User.isReadOnly()) {
      console.log('ERROR - packetPortalUsers needs a users db of this viewer\'s own, set usersDbUrl, for example usersDbUrl=sqlite:///opt/arkime/etc/users.db');
      process.exit(1);
    }
    PacketPortal.usersHandler = PortalUsers.#answer;
  }

  static async #run ({ collection, op, id, key, params }) {
    if (!ArkimeUtil.isString(collection) || !Object.hasOwn(OPS, collection) || !OPS[collection].has(op)) { throw refuse('Not allowed'); }
    // Already made with its options by User or DbUsersImpl, a connection returns the same one
    const coll = User.dbConnect(User.getDbPrefix()).collection(collection);
    const clean = collection === 'users' ? withoutSecrets : (doc) => doc;

    switch (op) {
    case 'get':
      if (!ArkimeUtil.isString(id)) { throw refuse('Missing id'); }
      return clean(await coll.get(id)) ?? null;
    case 'getMeta':
      if (key !== 'version') { throw refuse('Not allowed'); }
      return await coll.getMeta(key) ?? null;
    case 'find': {
      if (!ArkimeUtil.isPlainObject(params)) { throw refuse('Missing params'); }
      const { where, sort, from, size, version, fields } = params;
      const terms = countTerms(where) + countTerms(sort);
      if (terms > MAX_TERMS) { throw refuse('Too many terms'); }
      if (terms > FREE_TERMS) { ArkimeDb.userWhere(where); }
      if (collection === 'users') {
        eachField(where, (field) => { if (!USER_FIELDS.has(field)) { throw refuse('Not allowed to search that field'); } });
        for (const [field] of ArkimeDb.sortList(sort)) { if (!USER_FIELDS.has(field)) { throw refuse('Not allowed to sort by that field'); } }
      }
      const { total, data } = await coll.find({ where, sort, from, size, version, fields });
      return { total, data: data.map(hit => ({ ...hit, doc: clean(hit.doc) })) };
    }
    }
  }

  static async #answer (req, res) {
    const send = (statusCode, answer) => {
      if (res.destroyed) { return; }
      res.writeHead(statusCode, { 'content-type': 'application/json', 'cache-control': 'no-store' });
      res.end(JSON.stringify(answer));
    };

    const { node, obj, error } = PacketPortal.authenticate(req);
    if (error || obj.user !== USER || req.method !== 'POST') {
      console.log('packetPortal: rejecting users request -', error ?? 'not a users token');
      // The body isn't read, so the connection can't be used again
      res.setHeader('connection', 'close');
      return send(401, { error: 'Not allowed, check the serverSecret, the node\'s [packetportal-nodes] entry and that both clocks are right' });
    }

    try {
      const chunks = [];
      let size = 0;
      for await (const chunk of req) {
        size += chunk.length;
        if (size > MAX_BODY) { throw Object.assign(new Error('Too large'), { statusCode: 413 }); }
        chunks.push(chunk);
      }
      const body = Buffer.concat(chunks);
      if (Auth.bodyHash(body) !== obj.bodyHash) { return send(401, { error: 'The token is for another body' }); }
      let request;
      try { request = JSON.parse(body); } catch (err) { throw refuse('Bad json'); }
      if (!ArkimeUtil.isPlainObject(request)) { throw refuse('Bad request'); }
      const result = request.op === 'notify' ? await PortalUsers.#notifyOnce(node, request) : await ArkimeDb.asUser(`(portal:${node})`, () => PortalUsers.#run(request)); // slow searches of one node take turns
      return send(200, { result });
    } catch (err) {
      console.log(`ERROR - packetPortal users request from ${node}`, ArkimeUtil.sanitizeLine(err.message ?? String(err)));
      return send(err.statusCode ?? 500, { error: err.statusCode ? err.message : 'The users db request failed' });
    }
  }
}

// ----------------------------------------------------------------------------
// The viewers that dial it, usersDbUrl=portal://
// ----------------------------------------------------------------------------
class PortalCollection extends ArkimeDb.Collection {
  async #ask (op, args) {
    return PacketPortal.usersRequest(USER, { collection: this.name, op, ...args });
  }

  // One only the other viewer can use is empty here
  #served () { return Object.hasOwn(OPS, this.name); }

  async get (id) { return this.#served() ? this.#ask('get', { id }) : null; }

  async getMeta (key) { return this.#served() ? (await this.#ask('getMeta', { key }) ?? undefined) : undefined; }

  async find (params = {}) {
    if (!this.#served()) { return { total: 0, data: [] }; }
    // JSON leaves out an undefined, which would then match everything
    eachField(params.where, (field, value) => { if (value === undefined) { throw new Error(`Missing value for ${field}`); } });
    return this.#ask('find', { params });
  }
}
for (const op of ['put', 'putIfVersion', 'getVersioned', 'update', 'delete', 'deleteWhere', 'setMeta', 'lease', 'nextSequence', 'aggregate']) {
  PortalCollection.prototype[op] = async function () {
    throw new Error(`Can't change ${this.name} here, usersDbUrl=portal:// is read only, use the viewer the packet portal goes to`);
  };
}

class PortalConnection {
  readOnly = true;
  portal = true;
  prefix = '';
  #collections = new Map();

  constructor (url) {
    if (!/^portal:\/\/\/?$/i.test(url.trim())) {
      console.log('ERROR - usersDbUrl=portal:// can\'t have a host, the users db is the one of the first packetPortalConnect viewer');
      process.exit(1);
    }
    if (!PacketPortal.dialTarget()) {
      console.log('ERROR - usersDbUrl=portal:// needs packetPortalConnect set');
      process.exit(1);
    }
    const target = URL.parse(PacketPortal.dialTarget());
    if (target?.protocol === 'http:' && !/^(localhost|127\.[\d.]+|\[::1\])$/.test(target.hostname)) {
      console.log('WARNING - usersDbUrl=portal:// over http, anyone on the network between could change the users and their roles, use an https packetPortalConnect');
    }
  }

  collection (collName, options) {
    let coll = this.#collections.get(collName);
    if (!coll) {
      coll = new PortalCollection(collName, options);
      this.#collections.set(collName, coll);
    }
    return coll;
  }

  // The other viewer uses its own prefix
  withPrefix () { return this; }

  async close () {}
}

ArkimeDb.register('portal', PortalConnection);

module.exports = PortalUsers;
