/******************************************************************************/
/* apiDetections.js -- the detections capture raises, their triage and the
 *                     central forwarder the primary viewer runs
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const fs = require('fs');
const cryptoLib = require('crypto');
const net = require('net');
const dgram = require('dgram');
const os = require('os');
const Db = require('./db.js');
const Config = require('./config.js');
const Notifier = require('../common/notifier');
const ArkimeUtil = require('../common/arkimeUtil');
const ArkimeConfig = require('../common/arkimeConfig');
const ArkimeDb = require('../common/arkimeDb');
const internals = require('./internals');
const DetectionExpression = require('./detectionExpression');
const DetectionWriter = require('./detectionWriter');

const SEVERITIES = ['high', 'medium', 'low', 'info'];
const STATUSES = ['new', 'escalated', 'tuning', 'archived'];
const SORT_FIELDS = new Set(['seen.last', 'seen.first', 'seen.count', 'event.severity', 'rule.id', '@timestamp']);
const MAX_HISTORY = 50;
const PAGE = 1000;

// high is 1, a name or a number
function severityNum (value, dflt) {
  if (value === undefined || value === null || value === '') { return dflt; }
  const i = SEVERITIES.indexOf(String(value).toLowerCase());
  if (i >= 0) { return i + 1; }
  const n = parseInt(value, 10);
  return n >= 1 && n <= 4 ? n : dflt;
}

function list (value) {
  if (value === undefined || value === null || value === '') { return []; }
  return (Array.isArray(value) ? value : String(value).split(',')).map(v => String(v).trim()).filter(v => v.length > 0 && v.length <= 1024);
}

function ip (d, which) {
  const ep = d[which];
  if (!ep?.ip) { return ''; }
  return ep.port !== undefined ? (ep.ip.includes(':') ? `[${ep.ip}]:${ep.port}` : `${ep.ip}:${ep.port}`) : ep.ip;
}

class DetectionAPIs {
  static #forwarding = false;
  static #warned = new Set();
  static #webhookDone = new Set();
  static #webhookProbe = 0;

  // The db.pl schema version that adds the detections indices
  static DB_VERSION = 91;

  // Cached for 10s inside Db, so an upgrade takes effect without a restart, undefined is too old
  static async dbVersion () {
    try {
      return await Db.clusterSchemaVersion();
    } catch {
      return undefined;
    }
  }

  /**
   * Answers with a 503 when the database is older than the detections indices
   * @ignore
   */
  /**
   * The detection records a session's detail shows, by its detection.id values.
   * undefined when they can't be read and the card shows the session's own fields instead.
   * @ignore
   */
  static async forSession (ids, cluster) {
    ids = [ids ?? []].flat().filter(id => ArkimeUtil.isString(id) && id.length <= 100).slice(0, 100);
    if (!ids.length) { return undefined; }
    try {
      if (!internals.multiES && !((await DetectionAPIs.dbVersion()) >= DetectionAPIs.DB_VERSION)) { return undefined; }
      const found = await Db.detections().find({ where: { id: { $in: ids } }, size: ids.length, cluster });
      return found.data.map(({ id, doc }) => ({
        id,
        ruleId: doc.rule?.id,
        ruleName: doc.rule?.name,
        severity: doc.event?.severity,
        message: doc.message,
        status: STATUSES.includes(doc.triage?.status) ? doc.triage.status : 'new'
      }));
    } catch (err) {
      console.log('ERROR - detections for a session detail', util(err));
      return undefined;
    }
  }

  // --------------------------------------------------------------------------
  static async dbGate (res) {
    // A multiviewer's version is its oldest cluster's, each cluster's own viewer gates it instead
    if (internals.multiES) { return false; }
    if ((await DetectionAPIs.dbVersion()) >= DetectionAPIs.DB_VERSION) { return false; }
    res.serverError(503, `Detections need database version ${DetectionAPIs.DB_VERSION}, run 'db/db.pl <host:port> upgrade'`);
    return true;
  }

  // --------------------------------------------------------------------------
  static #latest = new Map();
  static #seenState;

  // Named from where the detections are kept, so clusters that share a users db each have their own
  static seenState () {
    if (!DetectionAPIs.#seenState) {
      const where = ArkimeConfig.dbUrls().map((u) => {
        try {
          const url = new URL(u);
          url.username = url.password = url.search = '';
          return url.toString();
        } catch {
          return u;
        }
      }).sort().join(',');
      const hash = cryptoLib.createHash('sha256').update(`${where}|${internals.clusterPrefix}`).digest('hex').slice(0, 16);
      DetectionAPIs.#seenState = `detectionsSeen-${hash}`;
    }
    return DetectionAPIs.#seenState;
  }

  /**
   * The newest event.created at each severity, 1 to 4, in the last two weeks, for the navbar dot.
   * Kept a minute for each cluster and only searched when asked for, so an unused viewer never searches.
   * @ignore
   */
  static async latestBySeverity (cluster) {
    if (internals.disableDetectionsUI) { return undefined; }
    const cache = DetectionAPIs.#latest;
    const now = Date.now();
    cluster = String(cluster ?? '');
    const cached = cache.get(cluster);
    if (cached && now - cached.time < 60000) { return cached.latest; }

    // cluster comes from the request, so the expired answers are dropped and the rest capped
    for (const [key, entry] of cache) {
      if (now - entry.time >= 60000 || cache.size >= 100) { cache.delete(key); }
    }

    const latest = (async () => {
      if (!internals.multiES && !((await DetectionAPIs.dbVersion()) >= DetectionAPIs.DB_VERSION)) { return undefined; }
      const since = new Date(now - 14 * 24 * 3600 * 1000).toISOString();
      const coll = Db.detections();
      const found = await Promise.all([1, 2, 3, 4].map(severity => coll.find({
        where: { $and: [{ 'event.severity': severity }, { 'event.created': { $gte: since } }] },
        sort: { 'event.created': 'desc' },
        size: 1,
        cluster: cluster || undefined
      })));
      return Object.fromEntries(found.map((f, i) => [i + 1, Date.parse(f.data[0]?.doc.event?.created) || 0]));
    })().catch((err) => {
      console.log('ERROR - latest detections', util(err));
      return undefined;
    });
    cache.set(cluster, { time: now, latest });
    return latest;
  }

  // --------------------------------------------------------------------------
  /**
   * The where for a detections search from the query string
   * @ignore
   */
  static buildWhere (q, { noSeverity } = {}) {
    const and = [];

    if (q.startTime !== undefined && q.stopTime !== undefined) {
      const start = parseInt(q.startTime, 10) * 1000;
      const stop = parseInt(q.stopTime, 10) * 1000;
      if (!isNaN(start)) { and.push({ 'seen.last': { $gte: start } }); }
      if (!isNaN(stop)) { and.push({ 'seen.first': { $lte: stop } }); }
    } else {
      const hours = parseInt(q.date ?? 24, 10);
      if (!isNaN(hours) && hours > 0) {
        and.push({ 'seen.last': { $gte: Date.now() - hours * 3600 * 1000 } });
      }
    }

    const ids = list(q.id);
    if (ids.length) { and.push({ id: { $in: ids.slice(0, 1000) } }); }

    const keys = list(q.key);
    if (keys.length) { and.push({ 'arkime.key': { $in: keys.slice(0, 1000) } }); }

    const rules = list(q.rule);
    if (rules.length) { and.push({ 'rule.id': { $in: rules.slice(0, 1000) } }); }

    const rulesets = list(q.ruleset);
    if (rulesets.length) { and.push({ 'rule.ruleset': { $in: rulesets.slice(0, 100) } }); }

    const nodes = list(q.node);
    if (nodes.length) { and.push({ 'observer.name': { $in: nodes.slice(0, 100) } }); }

    const statuses = list(q.status).filter(s => STATUSES.includes(s));
    if (statuses.length) { and.push({ 'triage.status': { $in: statuses } }); }

    if (!noSeverity) {
      const severity = severityNum(q.severity, 4);
      if (severity < 4) { and.push({ 'event.severity': { $lte: severity } }); }
    }

    if (q.expression !== undefined && q.expression !== '') {
      const where = DetectionExpression.parse(q.expression);
      if (where) { and.push(where); }
    }

    if (!and.length) { return undefined; }
    // Long lists take a while too
    return ids.length || keys.length || rules.length || rulesets.length || nodes.length ? ArkimeDb.userWhere({ $and: and }) : { $and: and };
  }

  // --------------------------------------------------------------------------
  // APIs
  // --------------------------------------------------------------------------
  /**
   * A detection record capture raised, in ECS field names.
   *
   * Capture keeps seen up to date as repeats are suppressed, the viewer keeps triage.
   * @typedef ArkimeDetection
   * @type {object}
   * @param {string} id - The record id, it starts with the week of the detections_v1 index it is in.
   * @param {string} message - What was found.
   * @param {object} event - kind alert, severity 1 high to 4 info, created.
   * @param {object} rule - id, name, ruleset, category, reference, definition (the rules file rule's expression, fields or bpf), uuid (the eve signature id) and version.
   * @param {object} source - ip and port, which scope the rule raises at decides.
   * @param {object} destination - ip and port.
   * @param {object} observer - name is the capture node that raised it.
   * @param {object} arkime - key (the deduplication key), scope, sid, severity name, identifier, session and evidence.
   * @param {object} seen - first and last (ms), count, updated.
   * @param {object} triage - status (new, escalated, tuning or archived), user, updated and history.
   */

  /**
   * GET - /api/detections
   *
   * The detection records that match, newest first by default.
   * @name /detections
   * @param {number} date=24 - Hours back to look at seen.last, -1 for all, unless startTime and stopTime are given.
   * @param {number} startTime - Seconds since epoch, records last seen after it.
   * @param {number} stopTime - Seconds since epoch, records first seen before it.
   * @param {string} severity - The lowest severity to return, high, medium, low or info, or 1 to 4.
   * @param {string} status - Comma list of triage statuses, new, escalated, tuning, archived.
   * @param {string} rule - Comma list of rule ids.
   * @param {string} ruleset - Comma list of rulesets.
   * @param {string} node - Comma list of capture nodes.
   * @param {string} expression - A search like severity >= medium && ip == 10.0.0.0/8, an unknown field's error lists the fields.
   * @param {string} id - Comma list of record ids, like a session's detection.id.
   * @param {string} key - Comma list of deduplication keys.
   * @param {string} sortField=seen.last - seen.last, seen.first, seen.count, event.severity, rule.id or @timestamp.
   * @param {string} desc=true - Sort descending.
   * @param {number} start=0 - The first record to return.
   * @param {number} length=100 - How many to return, at most 1000.
   * @returns {Array<ArkimeDetection>} data - The records.
   * @returns {number} recordsTotal - How many records there are.
   * @returns {number} recordsFiltered - How many match.
   * @returns {object} severities - How many match at each severity, 1 to 4.
   */
  static async apiGetDetections (req, res) {
    try {
      const where = DetectionAPIs.buildWhere(req.query);
      const sortField = SORT_FIELDS.has(req.query.sortField) ? req.query.sortField : 'seen.last';
      const from = Math.max(0, parseInt(req.query.start, 10) || 0);
      const size = Math.min(1000, Math.max(1, parseInt(req.query.length, 10) || 100));
      const coll = Db.detections();
      const cluster = req.query.cluster;

      const [found, total, severities] = await Promise.all([
        coll.find({ where, sort: { [sortField]: req.query.desc === 'false' ? 'asc' : 'desc' }, from, size, cluster }),
        coll.count(undefined, { cluster }),
        coll.aggregate({ where: DetectionAPIs.buildWhere(req.query, { noSeverity: true }), groupBy: 'event.severity', size: 10, cluster })
      ]);

      res.logCounts?.(found.data.length, found.total, total);
      return res.send({
        success: true,
        recordsTotal: total,
        recordsFiltered: found.total,
        severities: Object.fromEntries(severities.map(b => [b.key, b.count])),
        data: found.data.map(h => ({ id: h.id, ...h.doc }))
      });
    } catch (err) {
      if (err.status === 400) { return res.serverError(400, err.message); }
      console.log('ERROR - /api/detections', util(err));
      return res.serverError(500, `Detections search failed: ${err.message}`);
    }
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/detections/rules
   *
   * The matching records grouped by rule, takes the same filters as /api/detections.
   * @name /detections/rules
   * @returns {Array} data - { rule, name, records, count (with repeats), severity (the highest), first, last } for each rule, most recent first.
   * @returns {object} severities - How many records match at each severity, 1 to 4.
   */
  static async apiGetDetectionRules (req, res) {
    try {
      const coll = Db.detections();
      const [buckets, severities] = await Promise.all([
        coll.aggregate({
          where: DetectionAPIs.buildWhere(req.query),
          groupBy: 'rule.id',
          size: 1000,
          metrics: { total: { sum: 'seen.count' }, severity: { min: 'event.severity' }, first: { min: 'seen.first' }, last: { max: 'seen.last' }, name: { any: 'rule.name' } },
          cluster: req.query.cluster
        }),
        coll.aggregate({ where: DetectionAPIs.buildWhere(req.query, { noSeverity: true }), groupBy: 'event.severity', size: 10, cluster: req.query.cluster })
      ]);
      const data = buckets.map(b => ({ rule: b.key, name: b.name, records: b.count, count: b.total, severity: b.severity, first: b.first, last: b.last }));
      data.sort((a, b) => (b.last ?? 0) - (a.last ?? 0));
      return res.send({ success: true, severities: Object.fromEntries(severities.map(b => [b.key, b.count])), data });
    } catch (err) {
      if (err.status === 400) { return res.serverError(400, err.message); }
      console.log('ERROR - /api/detections/rules', util(err));
      return res.serverError(500, `Detection rules failed: ${err.message}`);
    }
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/detections/values
   *
   * The most common values of a detections expression field, for autocomplete.
   * @name /detections/values
   * @param {string} field - The expression field, like rule, ruleset or node.
   * @param {string} autocomplete - Only values containing this, case ignored.
   * @returns {Array<string>} data - Up to 50 values, most common first.
   */
  static async apiGetDetectionValues (req, res) {
    try {
      const info = Object.hasOwn(DetectionExpression.FIELDS, req.query.field) ? DetectionExpression.FIELDS[req.query.field] : undefined;
      if (!info || info.type !== 'str' || info.exact) {
        return res.serverError(400, 'No values for that field');
      }
      if (info.values) { return res.send({ success: true, data: info.values }); }
      const dbField = info.db[0];
      const and = [];
      const where = DetectionAPIs.buildWhere({ date: req.query.date, startTime: req.query.startTime, stopTime: req.query.stopTime });
      if (where) { and.push(where); }
      if (ArkimeUtil.isString(req.query.autocomplete) && req.query.autocomplete.length <= 256) {
        and.push({ [dbField]: { $icontains: req.query.autocomplete } });
      }
      const buckets = await Db.detections().aggregate({ where: and.length ? { $and: and } : undefined, groupBy: dbField, size: 50, cluster: req.query.cluster });
      return res.send({ success: true, data: buckets.map(b => String(b.key)) });
    } catch (err) {
      console.log('ERROR - /api/detections/values', util(err));
      return res.serverError(500, `Detection values failed: ${err.message}`);
    }
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/detection/:id
   *
   * One detection record.
   * @name /detection/:id
   * @param {string} id - The record id.
   * @returns {ArkimeDetection} detection - The record.
   */
  static async apiGetDetection (req, res) {
    try {
      if (!ArkimeUtil.isString(req.params.id) || req.params.id.length > 100) {
        return res.serverError(400, 'Invalid id');
      }
      const doc = await Db.detections().get(req.params.id, { cluster: req.query.cluster });
      if (!doc) { return res.serverError(404, 'Detection not found'); }
      return res.send({ success: true, detection: { id: req.params.id, ...doc } });
    } catch (err) {
      console.log('ERROR - /api/detection/:id', util(err));
      return res.serverError(500, `Detection lookup failed: ${err.message}`);
    }
  }

  // --------------------------------------------------------------------------
  /**
   * POST - /api/detections/triage
   *
   * Set the triage status of detection records, EveBox's inbox model plus tuning: new, escalated, tuning or archived.
   * With no status only the comment is added to the history.
   * Triage is shared by everyone, so this needs one of the detectionsTriageRoles (default arkimeAdmin).
   * @name /detections/triage
   * @param {Array} ids - The record ids, at most 1000.
   * @param {string} status - new, escalated, tuning or archived, or none to only comment.
   * @param {string} comment - Kept in the record's triage history, needed when there is no status.
   * @param {string} cluster - On a multiviewer, the cluster the records are in, default each record's own.
   * @returns {number} updated - How many records changed.
   * @returns {number} failed - How many weren't found.
   */
  static async apiTriage (req, res) {
    try {
      if (!req.user?.hasRole(internals.detectionsTriageRoles)) {
        req.user?.logRoleFailure(internals.detectionsTriageRoles);
        return res.serverError(403, 'Need permission to triage detections');
      }
      const ids = req.body?.ids;
      if (!ArkimeUtil.isStringArray(ids) || ids.length > 1000) {
        return res.serverError(400, 'ids must be a list of at most 1000 ids');
      }
      const newStatus = req.body?.status || undefined;
      if (newStatus !== undefined && !STATUSES.includes(newStatus)) {
        return res.serverError(400, `status must be one of ${STATUSES.join(', ')}`);
      }
      const comment = req.body?.comment;
      if (comment !== undefined && (typeof comment !== 'string' || comment.length > 1000)) {
        return res.serverError(400, 'comment must be a string of at most 1000 characters');
      }
      if (!newStatus && !comment?.trim()) {
        return res.serverError(400, 'Need a status or a comment');
      }

      const user = req.user.userId;
      const now = Date.now();
      const coll = Db.detections();
      const entry = { user, time: now };
      if (newStatus) { entry.status = newStatus; }
      if (comment) { entry.comment = comment; }
      const triage = (doc) => {
        const past = [...(Array.isArray(doc.triage?.history) ? doc.triage.history : []), entry].slice(-MAX_HISTORY);
        return { status: newStatus ?? doc.triage?.status ?? 'new', user, updated: now, history: past };
      };

      // Written only if nothing else changed the record since it was read, so another triage or capture's count isn't lost
      const triageOne = async (id, refresh) => {
        for (let tries = 0; tries < 10; tries++) {
          if (tries) { await new Promise(resolve => setTimeout(resolve, Math.random() * 25 * tries)); }
          const hit = await coll.getVersioned(id, { cluster: req.body.cluster });
          if (!hit) { return false; }
          try {
            await coll.putIfVersion(id, { ...hit.doc, triage: triage(hit.doc) }, hit.version, { refresh, cluster: req.body.cluster });
            return true;
          } catch (err) {
            if (!(err instanceof ArkimeDb.ConflictError)) { throw err; }
          }
        }
        return false;
      };

      // multies has no versioned writes, and drops an update that doesn't say which cluster, a found record says where it is
      const triageMulti = async (id, refresh) => {
        const doc = await coll.get(id, { cluster: req.body.cluster });
        if (!doc) { return false; }
        const cluster = ArkimeUtil.isString(req.body.cluster) ? req.body.cluster : doc.cluster;
        if (!ArkimeUtil.isString(cluster)) { return false; }
        return coll.update(id, { triage: triage(doc) }, { refresh, cluster });
      };

      let updated = 0;
      let failed = 0;
      for (let i = 0; i < ids.length; i += 20) {
        const refresh = i + 20 >= ids.length;
        await Promise.all(ids.slice(i, i + 20).map(async (id) => {
          const ok = internals.multiES ? await triageMulti(id, refresh) : await triageOne(id, refresh);
          if (ok) { updated++; } else { failed++; }
        }));
      }
      return res.send({ success: true, updated, failed });
    } catch (err) {
      console.log('ERROR - /api/detections/triage', util(err));
      return res.serverError(500, `Detection triage failed: ${err.message}`);
    }
  }

  // --------------------------------------------------------------------------
  // HUNTS AND PERIODIC QUERIES
  // --------------------------------------------------------------------------
  static #oldest = { at: 0 };
  static #warnedOld = new Set();

  /**
   * Hunts and periodic queries can raise detections, the db is new enough and detectionsDb isn't off
   * @ignore
   */
  static async raiseSupported () {
    if (!internals.detectionsDb) { return false; }
    return DetectionAPIs.liveSupported();
  }

  /**
   * Live hunts only need the db to be new enough, not detections
   * @ignore
   */
  static async liveSupported () {
    return (await DetectionAPIs.dbVersion()) >= DetectionWriter.DB_VERSION;
  }

  /**
   * A user can turn on detections for a hunt or periodic query, which shows its search and matches to everyone
   * @ignore
   */
  static canRaise (user) {
    return !!user?.hasRole(internals.detectionsCreateRoles);
  }

  /**
   * The detection settings from a hunt or periodic query request, undefined when there are none.
   * Answers the request with an error and returns false when they aren't allowed.
   * @ignore
   */
  static async raiseSettings (req, res, current) {
    let settings;
    try {
      settings = DetectionWriter.parseSettings(req.body.detection);
    } catch (err) {
      res.serverError(403, err.message);
      return false;
    }
    if (settings === undefined) { return undefined; }
    const supported = await DetectionAPIs.raiseSupported();
    // Turning them off needs no permission, and a db before 92 can't store the settings
    if (!settings.enabled) { return supported ? settings : undefined; }
    if (current?.enabled && canonical(settings) === canonical(current)) { return current; }
    if (!supported) {
      res.serverError(503, `Raising detections needs database version ${DetectionWriter.DB_VERSION}, run 'db/db.pl <host:port> upgrade'`, 'api.detections.raiseNeedsUpgrade', { version: DetectionWriter.DB_VERSION });
      return false;
    }
    if (!DetectionAPIs.canRaise(req.user)) {
      req.user?.logRoleFailure(internals.detectionsCreateRoles);
      res.serverError(403, 'Need permission to raise detections', 'api.detections.raiseNotAllowed');
      return false;
    }
    return settings;
  }

  /**
   * GET - /api/detections/latest
   *
   * The newest detection at each severity, for the navbar dot. Doesn't update the user's last used.
   * @name /detections/latest
   * @param {string} cluster - The cluster to look in, the default one when missing.
   * @returns {object} latest - Severity 1 to 4 to the ms its newest detection was raised, 0 for none in two weeks.
   *                            Missing when detections are off, the database is too old or the search failed.
   * @returns {string} seenState - The user state that keeps the newest detection the user has seen, one per cluster.
   * @ignore
   */
  static async apiLatest (req, res) {
    return res.send({
      latest: await DetectionAPIs.latestBySeverity(req.query.cluster),
      seenState: DetectionAPIs.seenState()
    });
  }

  /**
   * GET - /api/detections/raise
   *
   * Whether hunts and periodic queries can raise detections, for their forms.
   * @name /detections/raise
   * @returns {boolean} supported - The database is new enough.
   * @returns {boolean} live - The database is new enough for live hunts, which don't need detections.
   * @returns {boolean} allowed - The user has one of the detectionsCreateRoles.
   * @ignore
   */
  static async apiRaiseInfo (req, res) {
    return res.send({ success: true, supported: await DetectionAPIs.raiseSupported(), live: await DetectionAPIs.liveSupported(), allowed: DetectionAPIs.canRaise(req.user), severities: DetectionWriter.SEVERITIES, scopes: DetectionWriter.SCOPES });
  }

  // The week of the oldest detections index, a record older than it would remake an expired index
  static async #oldestWeek () {
    if (Date.now() - DetectionAPIs.#oldest.at < 10 * 60 * 1000) { return DetectionAPIs.#oldest.week; }
    let week;
    try {
      const found = await Db.detections().find({ sort: { 'seen.last': 'asc' }, size: 1, fields: ['seen.last'] });
      week = found.data[0]?.id?.split('-')[0];
    } catch (err) {
      console.log('ERROR - finding the oldest detection', util(err));
    }
    DetectionAPIs.#oldest = { at: Date.now(), week };
    DetectionAPIs.#warnedOld.clear();
    return week;
  }

  /**
   * Raise a detection for each session a hunt or periodic query matched
   * @param {string} kind - hunt, query or featherprint
   * @param {string} sourceId - The hunt's or query's id, or the featherprint event kind
   * @param {object} source - The hunt or query
   * @param {object} definition - What it searched
   * @param {object} evidence - What it found
   * @param {Array} hits - [{ sessionId, session, index, idSeed }], session has DetectionWriter.SESSION_FIELDS,
   *   index is the session's index when known (else it comes from sessionId),
   *   a hit with an idSeed that was raised before isn't raised again, its session gets it if it missed it
   * @returns {number} how many were raised
   * @ignore
   */
  static async raise ({ kind, sourceId, source, definition, evidence, hits }) {
    if (!source.detection?.enabled || !hits.length) { return 0; }
    const oldest = await DetectionAPIs.#oldestWeek();
    let raised = 0;
    for (let i = 0; i < hits.length; i += 20) {
      await Promise.all(hits.slice(i, i + 20).map(async ({ sessionId, session, index, idSeed }) => {
        const record = DetectionWriter.buildRecord({ kind, sourceId, source, definition, evidence, sessionId, session, idSeed });
        if (!record) { return; }
        if (oldest && record.id.split('-')[0] < oldest) {
          if (!DetectionAPIs.#warnedOld.has(sourceId)) {
            DetectionAPIs.#warnedOld.add(sourceId);
            console.log(`DETECTIONS - ${kind} ${sourceId} matched sessions older than the oldest detections index (${oldest}), it raises no detections for them`);
          }
          return;
        }
        let sIndex, sId;
        try {
          sIndex = index ?? Db.sid2Index(sessionId);
          sId = index ? sessionId : Db.sid2Id(sessionId);
          await Db.detections().put(record.id, record.doc, { createOnly: true, refresh: false });
        } catch (err) {
          if (!idSeed || !(err instanceof ArkimeDb.ConflictError)) {
            console.log(`ERROR - raising a ${kind} detection for`, sourceId, util(err));
            return;
          }
          // Raised before: finish it if adding it to the session failed then
          try {
            if (!await DetectionAPIs.#sessionHasDetection(sIndex, sId, record.id)) {
              await Db.addDetectionToSession(sIndex, sId, record.entry);
            }
          } catch (err2) {
            console.log(`ERROR - adding a ${kind} detection to its session for`, sourceId, util(err2));
          }
          return;
        }
        try {
          await Db.addDetectionToSession(sIndex, sId, record.entry);
          raised++;
        } catch (err) {
          console.log(`ERROR - adding a ${kind} detection to its session for`, sourceId, util(err));
        }
      }));
    }
    return raised;
  }

  // Whether a session already lists a detection, which the update that adds one doesn't check
  static async #sessionHasDetection (index, id, detectionId) {
    const result = await Db.searchSessions(index, { query: { ids: { values: [id] } }, _source: ['detection'], size: 1 }, {});
    const detection = result?.hits?.hits?.[0]?._source?.detection;
    return [].concat(detection ?? []).some(e => e?.id === detectionId);
  }

  // --------------------------------------------------------------------------
  // CENTRAL FORWARDER
  // --------------------------------------------------------------------------
  /**
   * A record as a Suricata eve alert line, the same layout capture's detectionsFile writes
   * @ignore
   */
  static toEve (id, d) {
    const at = [d['@timestamp'], d.seen?.first].filter(v => v !== null && v !== undefined).map(v => new Date(v)).find(t => Number.isFinite(t.getTime())) ?? new Date();
    const ts = at.toISOString().replace(/\.(\d{3})Z$/, '.$1000+0000');
    const line = { timestamp: ts };
    if (d.arkime?.session?.flowId !== undefined) { line.flow_id = d.arkime.session.flowId; }
    line.event_type = 'alert';
    if (d.source?.ip) {
      line.src_ip = d.source.ip;
      if (d.source.port !== undefined) { line.src_port = d.source.port; }
    }
    if (d.destination?.ip) {
      line.dest_ip = d.destination.ip;
      if (d.destination.port !== undefined) { line.dest_port = d.destination.port; }
    }
    if (d.network?.transport) { line.proto = d.network.transport === 'ipv6-icmp' ? 'IPv6-ICMP' : String(d.network.transport).toUpperCase(); }
    if (d.network?.community_id) { line.community_id = d.network.community_id; }
    line.host = d.observer?.name;

    const metadata = { arkime_rule: [d.rule?.id], ruleset: [d.rule?.ruleset ?? ''] };
    if (d.vulnerability?.id?.length) { metadata.cve = [d.vulnerability.id].flat(); }
    if (d.threat?.technique?.id?.length) { metadata.mitre_technique_id = [d.threat.technique.id].flat(); }
    if (d.rule?.reference) { metadata.reference = [d.rule.reference]; }
    line.alert = {
      action: 'allowed',
      gid: 1,
      signature_id: Number(d.rule?.uuid ?? d.arkime?.sid),
      rev: Number(d.rule?.version ?? 1),
      signature: d.rule?.name,
      category: d.rule?.category,
      severity: Math.min(d.event?.severity ?? 3, 3),
      metadata
    };

    line.arkime = { id, key: d.arkime?.key, rule: d.rule?.id, scope: d.arkime?.scope, severity: d.arkime?.severity, message: d.message };
    if (d.arkime?.evidence) { line.arkime.evidence = d.arkime.evidence; }
    line.arkime.seen = d.seen;
    if (d.triage?.status) { line.arkime.triage = d.triage.status; }
    return line;
  }

  /**
   * The forwarder settings, read each run so a config reload takes effect
   * @ignore
   */
  static forwardConfig () {
    return {
      file: Config.get('detectionsForwardFile'),
      format: Config.get('detectionsForwardFormat', 'eve') === 'ecs' ? 'ecs' : 'eve',
      syslog: Config.get('detectionsForwardSyslog'),
      webhook: Config.get('detectionsForwardWebhook'),
      webhookAuth: Config.get('detectionsForwardWebhookAuthorization'),
      minSeverity: severityNum(Config.get('detectionsForwardMinSeverity', 'info'), 4),
      lag: Math.max(0, Config.getInt('detectionsForwardLag', 60)) * 1000,
      notifier: Config.get('detectionsNotifier'),
      notifierMinSeverity: severityNum(Config.get('detectionsNotifierMinSeverity', 'high'), 1),
      notifierMaxPerRun: Math.max(0, Config.getInt('detectionsNotifierMaxPerRun', 20)),
      fromStart: Config.getBool('detectionsForwardFromStart', false)
    };
  }

  static #warnOnce (key, msg) {
    if (DetectionAPIs.#warned.has(key)) { return; }
    DetectionAPIs.#warned.add(key);
    console.log(msg);
  }

  // A record an output refused, without its evidence and with its long values cut
  static #shorterLine (line) {
    return JSON.parse(JSON.stringify(line), (key, value) => {
      if (key === 'evidence') { return undefined; }
      return typeof value === 'string' && value.length > 500 ? value.slice(0, 500) + '...' : value;
    });
  }

  // RFC 5424 with the record as the message, one per datagram or line
  static async #sendSyslog (url, records) {
    const m = String(url).match(/^(udp|tcp):\/\/(\[[^\]]+\]|[^:/]+)(?::(\d+))?\/?$/);
    if (!m) { throw new Error(`detectionsForwardSyslog '${url}' should be udp://host:port or tcp://host:port`); }
    const [, proto, rawHost, rawPort] = m;
    const host = rawHost.replace(/^\[|\]$/g, '');
    const port = parseInt(rawPort ?? '514', 10);
    const hostname = os.hostname();
    const format = (doc, line) => {
      const pri = 16 * 8 + ({ 1: 3, 2: 4, 3: 5 }[doc.event?.severity] ?? 6);
      return Buffer.from(`<${pri}>1 ${new Date().toISOString()} ${hostname} arkime - detection - ${JSON.stringify(line)}\n`);
    };

    if (proto === 'udp') {
      const sock = dgram.createSocket(net.isIP(host) === 6 ? 'udp6' : 'udp4');
      try {
        const send = buf => new Promise((resolve, reject) => sock.send(buf, port, host, err => err ? reject(err) : resolve()));
        for (const { id, doc, line } of records) {
          try {
            await send(format(doc, line));
          } catch (err) {
            if (err.code !== 'EMSGSIZE') { throw err; }
            // Too big for a datagram, it always will be so it mustn't stop the ones after it
            try {
              await send(format(doc, DetectionAPIs.#shorterLine(line)));
            } catch (err2) {
              if (err2.code !== 'EMSGSIZE') { throw err2; }
              console.log(`WARNING - detections forwarder skipping record ${id}, too big for syslog over udp`);
            }
          }
        }
      } finally {
        sock.close();
      }
      return;
    }

    await new Promise((resolve, reject) => {
      const sock = net.connect({ host, port }, () => {
        sock.end(Buffer.concat(records.map(({ doc, line }) => format(doc, line))), resolve);
      });
      sock.setTimeout(10000, () => sock.destroy(new Error('syslog timed out')));
      sock.on('error', reject);
    });
  }

  static async #sendWebhook (webhook, auth, records) {
    const url = new URL(webhook);
    if (url.protocol !== 'http:' && url.protocol !== 'https:') { throw new Error('detectionsForwardWebhook must be http or https'); }
    const headers = { 'Content-Type': 'application/json' };
    if (auth) { headers.Authorization = auth; }
    // Whether the receiver took the lines, false when it refused what was in them
    let refused;
    const post = async (lines) => {
      const resp = await fetch(url, { method: 'POST', headers, body: JSON.stringify(lines), signal: AbortSignal.timeout(15000) });
      if (resp.ok) { return true; }
      const err = new Error(`webhook answered ${resp.status}`);
      if (![400, 413, 422].includes(resp.status)) { throw err; }
      refused = { err, size: resp.status === 413 };
      return false;
    };

    // What the webhook already took of this page in a run that failed later, so it isn't sent again
    const key = r => JSON.stringify([webhook, r.id, r.doc.seen?.updated]);
    const before = DetectionAPIs.#webhookDone;
    const done = DetectionAPIs.#webhookDone = new Set(records.map(key).filter(k => before.has(k)));
    let works = done.size > 0;
    const tried = new Set();
    let skipped = [];
    const took = (recs) => {
      works = true;
      for (const r of recs) { done.add(key(r)); }
    };
    const skip = () => {
      for (const r of skipped) {
        done.add(key(r));
        console.log(`WARNING - detections forwarder skipping record ${r.id}, the webhook refused it`);
      }
      skipped = [];
    };
    // A refused record is tried once more without its long values
    const sendOne = async (r) => {
      tried.add(r);
      if (await post([r.line]) || await post([DetectionAPIs.#shorterLine(r.line)])) { return took([r]); }
      skipped.push(r);
    };

    // When everything is refused it's the webhook that is wrong, keep the records for when it's fixed.
    // So after 10 in a row try 10 spread over the others, different ones each run.
    const checkWorks = async () => {
      if (works || refused.size || (skipped.length < 10 && tried.size < records.length)) { return; }
      const others = records.filter(r => !tried.has(r));
      for (let i = 0; i < 10 && i < others.length && !works; i++) {
        await sendOne(others[(DetectionAPIs.#webhookProbe + Math.floor(i * others.length / 10)) % others.length]);
      }
      DetectionAPIs.#webhookProbe++;
      if (!works) { throw refused.err; }
    };

    // A page that is refused is split to find the records at fault, so they don't stop the others
    const send = async (page) => {
      const recs = page.filter(r => !tried.has(r) && !done.has(key(r)));
      if (!recs.length) { return; }
      if (recs.length === 1) {
        await sendOne(recs[0]);
        return checkWorks();
      }
      if (await post(recs.map(r => r.line))) { return took(recs); }
      const half = recs.length >> 1;
      await send(recs.slice(0, half));
      await send(recs.slice(half));
    };
    try {
      await send(records);
      works = true;
    } finally {
      if (works) { skip(); }
    }
    DetectionAPIs.#webhookDone = new Set();
  }

  // The outputs a record is forwarded to, each with its own cursor so one failing doesn't resend to the others
  static #outputs (cfg) {
    return [
      cfg.file && ['file', records => fs.promises.appendFile(cfg.file, records.map(r => JSON.stringify(r.line)).join('\n') + '\n')],
      cfg.syslog && ['syslog', records => DetectionAPIs.#sendSyslog(cfg.syslog, records)],
      cfg.webhook && ['webhook', records => DetectionAPIs.#sendWebhook(cfg.webhook, cfg.webhookAuth, records)]
    ].filter(Boolean);
  }

  // Past notifierMaxPerRun alerts in a run the rest are only counted by rule, for one summary alert
  static #notify (cfg, hits, run) {
    for (const { id, doc } of hits) {
      try {
        if (run.sent >= cfg.notifierMaxPerRun) {
          const rule = String(doc.rule?.id ?? '?');
          run.more.set(rule, (run.more.get(rule) ?? 0) + 1);
          continue;
        }
        const text = `Arkime ${doc.arkime?.severity ?? ''} detection ${doc.rule?.name ?? doc.rule?.id}: ${doc.message ?? ''}` +
          `${doc.source?.ip ? ` ${ip(doc, 'source')}` : ''}${doc.destination?.ip ? ` -> ${ip(doc, 'destination')}` : ''}` +
          ` on ${doc.observer?.name ?? '?'} (${id})`;
        run.sent++;
        Notifier.issueAlerts(cfg.notifier, text);
      } catch (err) { // a bad record mustn't stop the ones after it
        console.log(`WARNING - detections forwarder not alerting for record ${id},`, util(err));
      }
    }
  }

  static #notifyMore (cfg, run) {
    if (!run.more.size) { return; }
    const total = [...run.more.values()].reduce((a, b) => a + b, 0);
    const rules = [...run.more].sort((a, b) => b[1] - a[1]);
    const counts = rules.slice(0, 10).map(([rule, n]) => `${rule} (${n})`).join(', ') + (rules.length > 10 ? ', ...' : '');
    Notifier.issueAlerts(cfg.notifier, `Arkime ${total} more detections, over the detectionsNotifierMaxPerRun of ${cfg.notifierMaxPerRun}: ${counts}`);
  }

  /**
   * Hand the records with a time up to upTo, after the cursor, to handle a page at a time, oldest
   * first, saving the cursor after each page. The cursor is the time and event.id of the last
   * record handled, so records with the same time aren't skipped, or null id for all of that time.
   * @ignore
   */
  static async #walk ({ kind, field, toQuery, fromDoc, where = [], upTo, start, handle }) {
    let cursor = await Db.getDetectionsCursor(kind);
    if (!Number.isFinite(cursor?.time)) {
      if (cursor) { console.log(`ERROR - detections forwarder ${kind} cursor was bad, starting again`); }
      cursor = { time: start, id: null };
      await Db.setDetectionsCursor(kind, cursor);
    }
    const coll = Db.detections();

    for (let pages = 0; pages < 100; pages++) {
      const after = cursor.id === null
        ? { [field]: { $gt: toQuery(cursor.time) } }
        : { $or: [{ [field]: { $gt: toQuery(cursor.time) } }, { $and: [{ [field]: toQuery(cursor.time) }, { 'event.id': { $gt: cursor.id } }] }] };
      const range = { $and: [after, { [field]: { $lte: toQuery(upTo) } }, ...where] };
      const { data } = await coll.find({ where: range, sort: { [field]: 'asc', 'event.id': 'asc' }, size: PAGE });
      if (data.length) { await handle(data); }

      if (data.length < PAGE) {
        cursor = { time: Math.max(cursor.time, upTo), id: null };
        await Db.setDetectionsCursor(kind, cursor);
        return;
      }
      // A time that doesn't parse would lose the cursor, the records after the last that does are handled again
      const last = data.findLast(h => Number.isFinite(fromDoc(h)));
      if (!last) { throw new Error(`no ${field} that parses in a page from ${data[0].id}`); }
      cursor = { time: fromDoc(last), id: last.doc.event?.id ?? last.id };
      await Db.setDetectionsCursor(kind, cursor);
    }
  }

  // One forward run now, after any that's running, for the regression tests
  static async forwardNow () {
    while (DetectionAPIs.#forwarding) { await new Promise(resolve => setTimeout(resolve, 50)); }
    await DetectionAPIs.forward();
  }

  /**
   * Send the records created or updated since the last run, the primary viewer calls this each minute.
   * Each output follows seen.updated, the wall time capture last wrote a record, and the notifier
   * follows event.created, each with its own cursor kept in the cluster db, so one failing only
   * retries itself. Records written in the last detectionsForwardLag seconds wait for the next run,
   * so ones the db hasn't made searchable yet aren't skipped. The times are capture's, so a record
   * the db gets more than detectionsForwardLag late, like one capture held through a db outage, is
   * skipped. A record is forwarded again each time its count changes, a notifier alert is once.
   * @ignore
   */
  static async forward () {
    const cfg = DetectionAPIs.forwardConfig();
    const outputs = DetectionAPIs.#outputs(cfg);
    if (!outputs.length && !cfg.notifier) { return; }
    if (internals.multiES) {
      DetectionAPIs.#warnOnce('multies', 'WARNING - the detections forwarder doesn\'t run on a multiES viewer');
      return;
    }
    if (DetectionAPIs.#forwarding) { return; }
    DetectionAPIs.#forwarding = true;

    try {
      const dbVersion = await DetectionAPIs.dbVersion();
      if (!(dbVersion >= DetectionAPIs.DB_VERSION)) {
        DetectionAPIs.#warnOnce(`dbVersion${dbVersion}`, `WARNING - the detections forwarder is idle, database version ${dbVersion ?? 'unknown'} < ${DetectionAPIs.DB_VERSION}, run 'db/db.pl <host:port> upgrade'`);
        return;
      }
      const upTo = Date.now() - cfg.lag;

      // detectionsForwardFromStart is for the forwarder's first run, an output added later starts from now
      let fromStart = cfg.fromStart;
      for (const kind of ['file', 'syslog', 'webhook']) {
        if (fromStart && await Db.getDetectionsCursor(kind)) { fromStart = false; }
      }

      for (const [kind, send] of outputs) {
        try {
          await DetectionAPIs.#walk({
            kind,
            field: 'seen.updated',
            toQuery: ms => ms,
            fromDoc: h => Number(h.doc.seen?.updated),
            where: [{ 'event.severity': { $lte: cfg.minSeverity } }],
            upTo,
            start: fromStart ? 0 : upTo,
            handle: async (hits) => {
              // One bad record is skipped, it mustn't stop the forwarder for every other one
              const records = hits.flatMap(h => {
                try {
                  return [{ id: h.id, doc: h.doc, line: cfg.format === 'ecs' ? { ...h.doc, event: { ...h.doc.event, id: h.id } } : DetectionAPIs.toEve(h.id, h.doc) }];
                } catch (err) {
                  console.log(`WARNING - detections forwarder skipping record ${h.id},`, util(err));
                  return [];
                }
              });
              if (records.length) { await send(records); }
            }
          });
        } catch (err) {
          console.log(`ERROR - detections forwarder ${kind}`, util(err));
        }
      }

      // A notifier alert is once for each new record, event.created never changes so each is in one
      // window. Alerts start from now, even with detectionsForwardFromStart, not for every old record
      if (cfg.notifier) {
        const run = { sent: 0, more: new Map() };
        try {
          await DetectionAPIs.#walk({
            kind: 'notify',
            field: 'event.created',
            toQuery: ms => new Date(ms).toISOString(),
            fromDoc: h => Date.parse(h.doc.event?.created),
            where: [{ 'event.severity': { $lte: cfg.notifierMinSeverity } }],
            upTo,
            start: upTo,
            handle: async (hits) => DetectionAPIs.#notify(cfg, hits, run)
          });
        } catch (err) {
          console.log('ERROR - detections forwarder notify', util(err));
        }
        DetectionAPIs.#notifyMore(cfg, run);
      }
    } catch (err) {
      console.log('ERROR - detections forwarder', util(err));
    } finally {
      DetectionAPIs.#forwarding = false;
    }
  }
}

function canonical (value) {
  if (Array.isArray(value)) { return `[${value.map(canonical).join(',')}]`; }
  if (value !== null && typeof value === 'object') {
    return `{${Object.keys(value).sort().map(k => `${JSON.stringify(k)}:${canonical(value[k])}`).join(',')}}`;
  }
  return JSON.stringify(value);
}

function util (err) {
  return err?.meta?.body?.error?.reason ?? err?.message ?? err;
}

module.exports = DetectionAPIs;
