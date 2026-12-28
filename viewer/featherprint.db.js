/******************************************************************************/
/* featherprint.db.js -- cluster db persistence for featherprint device records,
 *                       history and MAC-keyed tracking. On ES these are the
 *                       `featherprint` and `featherprint_history` aliases db.pl
 *                       creates; its alerts are detections. The devices
 *                       collection holds several doc kinds keyed by id: the device
 *                       record (id = ip), monitor state (`__state__`) and MAC
 *                       tracking (`mac:<addr>`), leaving room for more kinds later.
 *
 * Copyright Yahoo Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const nodeCrypto = require('crypto');
const Db = require('./db.js');
const ArkimeDb = require('../common/arkimeDb');

class FeatherprintDb {
  static MAC_ID_PREFIX = 'mac:';
  static STATE_ID = '__state__';

  static #devices () { return Db.featherprint().devices; }
  static #history () { return Db.featherprint().history; }

  // --------------------------------------------------------------------------
  // Persisted monitor state (single doc, well-known id). Tracks the
  // last-processed @timestamp so restarts resume instead of jumping forward.
  static async getState () {
    return FeatherprintDb.#devices().get(FeatherprintDb.STATE_ID);
  }

  static async saveState (state) {
    const doc = { kind: 'state', ...state, lastUpdated: Date.now() };
    await FeatherprintDb.#devices().put(FeatherprintDb.STATE_ID, doc, { refresh: false });
    return doc;
  }

  // --------------------------------------------------------------------------
  // Get a single device record by IP. Returns the doc (with _id) or null.
  // A get by id reads its own writes, so writes don't force a refresh.
  static async getIp (ip) {
    return FeatherprintDb.#getById(FeatherprintDb.#devices(), ip);
  }

  // Upsert a device record. Used by monitor mode.
  static async upsertDevice (doc) {
    await FeatherprintDb.#devices().put(doc.ip, doc, { refresh: false });
    return doc.ip;
  }

  // Search devices. ip is an exact IP or CIDR, mac/name are substring matches.
  static async searchDevices ({ ip, mac, name: nameQ, limit = 200 } = {}) {
    // Requiring an ip leaves out the state and mac docs
    const where = { ip: ip ? { $cidr: ip } : { $exists: true } };
    if (mac) where['mac.value'] = { $contains: mac.toLowerCase() };
    if (nameQ) where['names.name'] = { $contains: nameQ };

    const { data, total } = await FeatherprintDb.#devices().find({ where, sort: { lastSeen: 'desc' }, size: limit });
    // total is every match, so callers can tell when limit cut the list short
    return { devices: data.map(h => ({ _id: h.id, ...h.doc })), total };
  }

  // --------------------------------------------------------------------------
  // History: append-only, one doc per (ip, kind, ts, seq). seq disambiguates
  // multiple same-kind events from one processing batch; duplicate writes
  // from re-run polling still collapse onto the same id.
  static async appendHistory (entry) {
    // Id keyed on the event content, not a per-batch sequence number: two
    // distinct same-kind events for one IP can share a ts (record.lastSeen
    // only ratchets up, and @timestamp-based chunking lags lastPacket, so a
    // later batch's events can carry an earlier batch's lastSeen). Hashing
    // {kind, before, after} keeps genuine re-runs collapsing onto one doc
    // while letting distinct events coexist. created is false for a re-run,
    // which tells the caller its notifier already heard about the event.
    const id = `${entry.ip}|${entry.kind}|${entry.ts}|${FeatherprintDb.#digest(entry)}`;
    try {
      await FeatherprintDb.#history().put(id, entry, { createOnly: true, refresh: false });
    } catch (e) {
      if (e instanceof ArkimeDb.ConflictError) return { id, created: false };
      throw e;
    }
    return { id, created: true };
  }

  static async listHistory (ip, limit = 50) {
    const { data } = await FeatherprintDb.#history().find({ where: { ip: { $cidr: ip } }, sort: { ts: 'desc' }, size: limit });
    return data.map(h => ({ _id: h.id, ...h.doc }));
  }

  // --------------------------------------------------------------------------
  // MAC-keyed tracking: one doc per MAC, with current IP and history so we
  // can emit changeIp when a known MAC shows up on a new IP (arpwatch-style).
  static async getMac (mac) {
    return FeatherprintDb.#getById(FeatherprintDb.#devices(), `${FeatherprintDb.MAC_ID_PREFIX}${mac}`);
  }

  static async upsertMac (doc) {
    const body = { ...doc };
    delete body._id;
    const value = body.mac?.value;
    await FeatherprintDb.#devices().put(`${FeatherprintDb.MAC_ID_PREFIX}${value}`, body, { refresh: false });
    return value;
  }

  // --------------------------------------------------------------------------
  static async #getById (coll, id) {
    const doc = await coll.get(id);
    return doc ? { _id: id, ...doc } : null;
  }

  static #digest (doc) {
    return nodeCrypto.createHash('sha1')
      .update(JSON.stringify({ kind: doc.kind, before: doc.before ?? null, after: doc.after ?? null }))
      .digest('hex').slice(0, 16);
  }
}

module.exports = FeatherprintDb;
