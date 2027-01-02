/******************************************************************************/
/* db.cluster.js -- hunts, queries and history in the cluster db
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */

'use strict';

const fs = require('fs');
const path = require('path');

// The stats doc capture writes, a SQL cluster db gives each its own column. ARKIME_DB_STATS_FIELDS in
// capture/db.c has the same list, a new field goes in both and its column is added the next time either starts.
const STATS_FIELDS = Object.fromEntries([
  ...['ver', 'nodeName', 'hostname'].map(f => [f, 'keyword']),
  ['interval', 'short'], ['currentTime', 'date'], ['freeSpaceP', 'float'], ['memoryP', 'float'],
  ...['usedSpaceM', 'freeSpaceM', 'monitoring', 'memory', 'cpu', 'diskQueue', 'esQueue', 'packetQueue', 'fragsQueue',
    'frags', 'needSave', 'closeQueue', 'tcpSessions',
    'udpSessions', 'icmpSessions', 'sctpSessions', 'espSessions', 'otherSessions', 'deltaPackets', 'deltaBytes',
    'deltaWrittenBytes', 'deltaUnwrittenBytes', 'deltaSessions', 'deltaSessionBytes', 'deltaDropped',
    'deltaFragsDropped', 'deltaOverloadDropped', 'deltaESDropped', 'deltaDupDropped', 'esHealthMS', 'deltaMS',
    'startTime'].map(f => [f, 'long'])
]);

// db.pl maps these as epoch_second dates, ES would read a number as epoch millis
const SECONDS = 'epoch_second';

// What expiry, the files and stats pages and capture look up, arkime_db_cluster_tables in capture/db.c is the same layout
const COLLECTION_OPTIONS = {
  stats: { typed: true, fields: STATS_FIELDS, es: { dateFormats: { currentTime: SECONDS } } },
  // ES maps the view object dynamically, text with a .keyword copy that has the whole value
  // The SQL dbs index when and whose, which the history page sorts and filters by and expiry deletes by
  history: {
    fields: { timestamp: { type: 'long', indexed: 'sort' }, userId: { type: 'keyword', indexed: true } },
    es: { dateFormats: { timestamp: SECONDS }, keywordFields: { 'view.name': 'view.name.keyword', 'view.expression': 'view.expression.keyword' } }
  },
  files: {
    fields: {
      node: { type: 'keyword', indexed: true },
      name: { type: 'keyword', indexed: 'wildcard' },
      first: { type: 'long', indexed: 'sort' },
      num: { type: 'long', indexed: 'sort' },
      locked: { type: 'long', indexed: true }
    }
  },
  // Devices (with the mac and state docs) and their history, 100k+ devices on big networks
  featherprint: { fields: { ip: { type: 'ip', indexed: true }, lastSeen: { type: 'long', indexed: 'sort' } } },
  featherprint_history: { fields: { ip: { type: 'ip', indexed: true }, ts: { type: 'long', indexed: 'sort' } } },
  // The system ip shortcuts capture reads by name, a copy of the users db ones
  lookups: { fields: { name: { type: 'keyword', indexed: true }, system: { type: 'boolean', indexed: true } } },
  // What capture's detections, hunts and periodic queries raise, grouped by arkime.key
  detections: {
    fields: {
      'arkime.key': { type: 'keyword', indexed: true },
      'rule.id': { type: 'keyword', indexed: true },
      'event.severity': { type: 'short', indexed: true },
      'seen.last': { type: 'long', indexed: 'sort' },
      'seen.updated': { type: 'long', indexed: 'sort' },
      'triage.status': { type: 'keyword', indexed: true }
    }
  },
  dstats: {
    typed: true,
    fields: {
      ...STATS_FIELDS,
      nodeName: { type: 'keyword', indexed: true },
      interval: { type: 'short', indexed: true },
      currentTime: { type: 'date', indexed: true }
    },
    es: { dateFormats: { currentTime: SECONDS } }
  }
};

function twoDigitString (value) {
  return (value < 10) ? ('0' + value) : value.toString();
}

// Key order independent, Postgres stores jsonb with its own key order
function canonical (value) {
  if (Array.isArray(value)) { return `[${value.map(canonical).join(',')}]`; }
  if (value !== null && typeof value === 'object') {
    return `{${Object.keys(value).sort().map(k => `${JSON.stringify(k)}:${canonical(value[k])}`).join(',')}}`;
  }
  return JSON.stringify(value);
}

class DbClusterImpl {
  #hunts;
  #queries;
  #history;
  detections;
  featherprint = {};
  #sharedES;
  #multiES;
  #conn;

  // capture reads the system shortcuts from it
  lookups;

  // capture writes these, to the cluster db like the rest
  files;
  stats;
  dstats;
  fields;
  sequence;

  /**
   * Each collection gets its fields for the other backends plus es options naming the index db.pl made,
   * every backend reads only its own options.
   * @param conn the cluster db connection
   * @param esConn the sessions ES connection
   * @param prefix, fixIndex build the sessions ES index names
   * @param multiES conn goes through multies, which only answers the calls it routes
   * @ignore
   */
  constructor ({ conn, esConn, prefix, fixIndex, multiES }) {
    this.#multiES = !!multiES;
    this.#conn = conn;
    // Only the sessions ES client knows the multi cluster routing
    this.#sharedES = conn === esConn;
    const options = (collName, es = {}) => {
      const base = DbClusterImpl.collectionOptions(collName);
      return { ...base, es: { ...base.es, index: fixIndex(collName), dbpl: true, ...es } };
    };
    for (const collName of ['files', 'stats', 'dstats', 'fields', 'sequence']) {
      this[collName] = conn.collection(collName, options(collName, collName === 'files' ? { checkMapping: true } : {}));
    }

    // capture reads the system shortcuts with the cluster prefix, the sessions prefix lookups is the ES terms lookup copy
    this.lookups = conn.collection('lookups', options('lookups', { index: prefix + 'lookups' }));
    this.#hunts = conn.collection('hunts', options('hunts'));
    this.#queries = conn.collection('queries', options('queries'));
    this.#history = conn.collection('history', options('history', {
      index: fixIndex('history_v1-*'),
      writeIndex: () => {
        const d = new Date(Date.now());
        const jan = new Date(d.getUTCFullYear(), 0, 0);
        return prefix + 'history_v1-' + twoDigitString(d.getUTCFullYear() % 100) + 'w' +
          twoDigitString(Math.floor((d - jan) / 604800000));
      }
    }));

    // Weekly like history, the id starts with its week so capture and the viewer find the index without a search
    this.detections = conn.collection('detections', options('detections', {
      index: fixIndex('detections_v1-*'),
      writeIndex: () => { throw new Error('A detection is written with its id'); },
      indexForId: (id) => prefix + 'detections_v1-' + String(id).split('-')[0]
    }));

    for (const [key, collName] of [['devices', 'featherprint'], ['history', 'featherprint_history']]) {
      this.featherprint[key] = conn.collection(collName, options(collName));
    }
  }

  /**
   * Deletes the history and detections older than the weeks given, 0 keeps them all. Only SQLite and Postgres, which
   * keep each in one table that nothing else expires; db.pl expire and ILM/ISM drop the weekly OpenSearch/Elasticsearch
   * indices. A detection goes by when it was last raised, seen.updated, not its packets' time, so one raised from an old
   * pcap is kept as long as a new one.
   * @returns {object|undefined} history and detections, the rows deleted, undefined when the db isn't one of those
   */
  async expireOld ({ historyWeeks, detectionsWeeks, now = Date.now() }) {
    if (this.#multiES || !DbClusterImpl.EXPIRE_DBS.has(this.#conn.dbName)) { return undefined; }
    const week = 7 * 24 * 60 * 60 * 1000;
    const out = { history: 0, detections: 0 };
    if (historyWeeks > 0) {
      out.history = await this.#history.deleteWhere({ timestamp: { $lt: Math.floor((now - historyWeeks * week) / 1000) } });
    }
    if (detectionsWeeks > 0) {
      out.detections = await this.detections.deleteWhere({ 'seen.updated': { $lt: now - detectionsWeeks * week } });
    }
    return out;
  }

  static EXPIRE_DBS = new Set(['SQLite', 'Postgres']);

  // The index names the cluster db holds, every other index is a sessions or users one
  static INDEX_NAMES = ['files', 'stats', 'dstats', 'fields', 'sequence', 'hunts', 'queries', 'history', 'featherprint', 'detections'];

  static collectionOptions (collName) {
    return COLLECTION_OPTIONS[collName] ?? {};
  }

  async init () {
    await Promise.all([this.lookups.init(), this.#hunts.init(), this.#queries.init(), this.#history.init(), this.detections.init(), ...Object.values(this.featherprint).map(c => c.init())]);
    // Gone in 93, featherprint raises detections, db.pl's upgrade deletes the ES one
    try {
      await this.#conn.dropCollection?.('featherprint_alerts');
    } catch (err) {
      console.log('WARNING - could not drop the old featherprint_alerts table:', err.message);
    }
  }

  /**
   * Throws when what capture writes isn't set up, a multi viewer only checks what multies routes
   */
  async check () {
    for (const coll of [this.stats, this.dstats, this.sequence]) { await coll.check(); }
    if (this.#multiES) { return; }
    await this.files.check();
    try {
      await DbClusterImpl.loadBaseFields(this.fields);
    } catch (err) {
      console.log('WARNING - loading the base fields', err.message);
    }
  }

  /**
   * capture only defines the fields it writes, so the base fields come from db/fields.json.
   * db.pl loads the same file into ES, a db without db.pl gets them the first time a viewer starts.
   * Only a missing or changed doc is written, every viewer start gets here
   * @param fields the cluster db fields collection
   */
  static async loadBaseFields (fields) {
    const docs = JSON.parse(fs.readFileSync(path.join(__dirname, '../db/fields.json'), 'utf8'));
    const { data } = await fields.find({ size: 10000 });
    const have = new Map(data.map(h => [h.id, canonical(h.doc)]));
    await Promise.all(Object.entries(docs)
      .filter(([id, doc]) => have.get(id) !== canonical(doc))
      .map(([id, doc]) => fields.put(id, doc)));
  }

  #cluster (cluster) {
    return this.#sharedES ? cluster : undefined;
  }

  get sharedES () {
    return this.#sharedES;
  }

  /**
   * Make the lookups hold the system shortcuts, capture reads them by name and checks updateTime.
   * Only system docs are written or removed, the lookups can also be the ES copy of every shortcut.
   * @param shortcuts every shortcut from the users db, [{ id, source }]
   */
  async syncSystemShortcuts (shortcuts) {
    const want = new Map(shortcuts.filter(s => s.source.system === true).map(s => [s.id, s.source]));
    const { data } = await this.lookups.find({ where: { system: true }, size: 10000 });
    const have = new Map(data.map(h => [h.id, canonical(h.doc)]));
    await Promise.all([
      ...data.filter(h => !want.has(h.id)).map(h => this.lookups.delete(h.id)),
      ...[...want].filter(([id, doc]) => have.get(id) !== canonical(doc)).map(([id, doc]) => this.lookups.put(id, doc))
    ]);
  }

  // The regression tests clear these wherever the cluster db is
  testCollection (collName) {
    return { hunts: this.#hunts, queries: this.#queries, detections: this.detections }[collName];
  }

  // --------------------------------------------------------------------------
  // HUNTS
  // --------------------------------------------------------------------------
  async createHunt (doc, cluster) {
    return this.#hunts.put(null, doc, { cluster: this.#cluster(cluster) });
  }

  async getHunt (id, cluster) {
    return this.#hunts.get(id, { cluster: this.#cluster(cluster) });
  }

  async updateHunt (id, fields, cluster) {
    return this.#hunts.update(id, fields, { cluster: this.#cluster(cluster) });
  }

  async deleteHunt (id, cluster) {
    return this.#hunts.delete(id, { cluster: this.#cluster(cluster) });
  }

  async searchHunts (params, cluster) {
    return this.#hunts.find({ ...params, cluster: this.#cluster(cluster) });
  }

  async countHunts (where, cluster) {
    return this.#hunts.count(where, { cluster: this.#cluster(cluster) });
  }

  // --------------------------------------------------------------------------
  // QUERIES (crons), the primary-viewer doc is the cron/hunt processing lease
  // --------------------------------------------------------------------------
  async createQuery (doc) {
    return this.#queries.put(null, doc);
  }

  async getQuery (id) {
    return this.#queries.get(id);
  }

  async updateQuery (id, fields) {
    return this.#queries.update(id, fields);
  }

  async deleteQuery (id) {
    return this.#queries.delete(id);
  }

  async searchQueries (params) {
    const { total, data } = await this.#queries.find({ ...params, where: { $and: [{ id: { $ne: 'primary-viewer' } }, params.where ?? {}] } });
    return { total, data };
  }

  async setQueriesNode (node, force) {
    const namePid = `${node}-${process.pid}`;
    // force is true we just rewrite the primary-viewer entry every time
    if (force) {
      await this.#queries.put('primary-viewer', { name: namePid, lastRun: Date.now(), enabled: false }, { refresh: false });
      return true;
    }
    // take it if it is ours or a minute old
    return this.#queries.lease('primary-viewer', namePid, 60000);
  }

  async getQueriesNode () {
    const doc = await this.#queries.get('primary-viewer');
    if (doc) {
      return { node: doc.name, updateTime: doc.lastRun };
    }
    // Older versions kept it in the queries index _meta. multies has no _mapping route, a request there never answers
    if (this.#multiES) { return { node: undefined, updateTime: undefined }; }
    return { node: await this.#queries.getMeta('node'), updateTime: await this.#queries.getMeta('updateTime') };
  }

  // Where the central detections forwarder got to for an output (file, syslog, webhook) or notify,
  // kept with the primary-viewer lease
  async getDetectionsCursor (kind) {
    return this.#queries.getMeta(`detections_${kind}_cursor`);
  }

  async setDetectionsCursor (kind, cursor) {
    return this.#queries.setMeta({ [`detections_${kind}_cursor`]: cursor });
  }

  // --------------------------------------------------------------------------
  // HISTORY
  // --------------------------------------------------------------------------
  async addHistory (doc, cluster) {
    return this.#history.put(null, doc, { cluster: this.#cluster(cluster) });
  }

  async searchHistory (params, cluster) {
    return this.#history.find({ ...params, cluster: this.#cluster(cluster) });
  }

  async countHistory (cluster) {
    return this.#history.count(null, { cluster: this.#cluster(cluster) });
  }

  async aggregateHistory (params, cluster) {
    return this.#history.aggregate({ ...params, cluster: this.#cluster(cluster) });
  }

  async deleteHistory (id, cluster) {
    return this.#history.delete(id, { cluster: this.#cluster(cluster) });
  }

  async deleteAllHistory () {
    return this.#history.deleteAll();
  }
}

module.exports = DbClusterImpl;
