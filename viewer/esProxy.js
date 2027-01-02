/******************************************************************************/
/* esProxy.js  -- A security ES proxy that sensor nodes can be pointed to that
 *                only allows required ES calls for a sensor only machine. It can
 *                also check ips and passwords. You must be using central viewers
 *                that do NOT talk to the proxy, and talk to ES directly.
 *
 * Copyright 2020 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
const Config = require('./config.js');
const express = require('express');
const cryptoLib = require('crypto');
const http = require('http');
const https = require('https');
const basicAuth = require('basic-auth');
const zlib = require('zlib');
const { LRUCache } = require('lru-cache');
const sjson = require('secure-json-parse');
const { isUtf8 } = require('buffer');
const ArkimeUtil = require('../common/arkimeUtil');
const ArkimeConfig = require('../common/arkimeConfig');
const aws4 = require('aws4');
const EsProxyCredentials = require('./esProxyCredentials');
const DbESImpl = require('./db.es.js');
const ArkimeDb = require('../common/arkimeDb');
const EsQuery = require('../common/esQuery');
const { tokenFields, addAllTokens } = require('./sessionTokens');

// express app
const app = express();

// Largest request body, sent or after gunzip. 2x capture's max dbBulkSize (15MB), a
// bulk can also go a session past it, or be uncompressed when compressES is off.
const MAX_BODY = 32 * 1024 * 1024;
const MAX_INFLATE = MAX_BODY;
// Never let a stuck es request hold one of the shared agent sockets forever
const ES_TIMEOUT_MS = 5 * 60 * 1000;

function gunzipBounded (buf) {
  return zlib.gunzipSync(buf, { maxOutputLength: MAX_INFLATE });
}

// ============================================================================
// Config
// ============================================================================

let elasticsearch;
let sensors;
let oldprefix;
let prefix;
let sessionsIndexRe;
let historyDocRe;
let usersDocRe;
let huntsDocRe;
let detectionsDocRe;
let detectionsIndexRe;
// The detection records a sensor has shown it owns, so its seen updates don't look each one up
const ownDetections = new LRUCache({ max: 100000 });
let esSSLOptions; // set once the config is loaded
let authHeader;
let sigV4Signer = null;
let sigV4Credentials = null;
let sigV4SignerTee = null;
let sigV4CredentialsTee = null;

ArkimeConfig.loaded(() => {
  elasticsearch = Config.get('elasticsearch');
  sensors = Config.configMap('esproxy-sensors');
  prefix = ArkimeUtil.formatPrefix(Config.get('prefix', 'arkime_'));
  // Arkime 6 and older sensor viewers still name sessions2 indices, which had no arkime_ prefix
  oldprefix = prefix === 'arkime_' ? '' : prefix;
  // Sessions indices only, with our configured prefix
  const esc = str => str.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
  sessionsIndexRe = new RegExp(`^(?:${esc(oldprefix)}sessions2-|(?:partial-)?${esc(prefix)}sessions3-)[A-Za-z0-9_*-]+$`);
  // The viewer's weekly history index, only with our prefix
  historyDocRe = new RegExp(`^/${esc(prefix)}history_v1-\\d+w\\d+/_doc$`);
  usersDocRe = new RegExp(`^/${esc(prefix)}users/_doc/([^/]+)$`);
  huntsDocRe = new RegExp(`^/${esc(prefix)}hunts/_doc/([^/]+)$`);
  // A detection record, its id starts with the week of its weekly index
  detectionsDocRe = new RegExp(`^/${esc(prefix)}detections_v1-(\\d\\dw\\d\\d)/(_doc|_update)/(\\1-[A-Za-z0-9_-]{22})$`);
  detectionsIndexRe = new RegExp(`^${esc(prefix)}detections_v1-(\\d\\dw\\d\\d)$`);
  // has the sensor passwords
  if (Config.debug > 1) {
    console.log('sensors', sensors);
  }

  for (const sensor in sensors) {
    const { pass, ip, host } = sensors[sensor];
    // A blank or missing pass/ip turns that check off, refuse to run open
    if ((pass === undefined && ip === undefined) ||
        (pass !== undefined && !ArkimeUtil.isString(pass)) ||
        (ip !== undefined && !ArkimeUtil.isString(ip))) {
      console.log(`ERROR - esproxy-sensors '${sensor}' must set a non empty 'pass' and/or 'ip'`);
      process.exit(1);
    }
    // A blank host would turn the stats hostname check off
    if (host !== undefined && !ArkimeUtil.isString(host)) {
      console.log(`ERROR - esproxy-sensors '${sensor}' must set a non empty 'host' when set`);
      process.exit(1);
    }
    sensors[sensor].node = sensor;
    if (ip) {
      sensors[sensor].ip = ip.split(',');
    }
  }
  console.log(`PREFIX: ${prefix} OLDPREFIX: ${oldprefix}`);

  esSSLOptions = ArkimeUtil.tlsOptionsOrExit({
    insecure: ArkimeConfig.insecure,
    caTrustFile: Config.getFull(Config.nodeName(), 'caTrustFile'),
    clientKey: Config.get('esClientKey'),
    clientCert: Config.get('esClientCert'),
    clientKeyPass: Config.get('esClientKeyPass')
  }, 'OpenSearch/Elasticsearch');

  const esAPIKey = Config.get('elasticsearchAPIKey');
  const esBasicAuth = Config.get('elasticsearchBasicAuth');

  if (esAPIKey) {
    authHeader = `ApiKey ${esAPIKey}`;
  } else if (esBasicAuth) {
    if (!esBasicAuth.includes(':')) {
      authHeader = `Basic ${esBasicAuth}`;
    } else {
      authHeader = `Basic ${Buffer.from(esBasicAuth).toString('base64')}`;
    }
  }

  // getFull turns 'true'/'false' into booleans, anything else stays a string
  const sigV4Enabled = Config.get('esProxySigV4', false) === true;
  if (sigV4Enabled) {
    const region = Config.get('esProxySigV4Region');
    const service = Config.get('esProxySigV4Service', 'es');

    sigV4Credentials = new EsProxyCredentials({
      credentialUrl: Config.get('esProxySigV4CredentialUrl'),
      credentialCert: Config.get('esProxySigV4CredentialCert'),
      credentialKey: Config.get('esProxySigV4CredentialKey'),
      roleArn: Config.get('esProxySigV4RoleArn'),
      accessKeyId: Config.get('esProxySigV4AccessKeyId'),
      secretAccessKey: Config.get('esProxySigV4SecretAccessKey'),
      sessionToken: Config.get('esProxySigV4SessionToken')
    });

    sigV4Signer = { region, service };
    authHeader = null;
    console.log('SigV4 signing enabled for region:', region);
  }
});

// ============================================================================
// Optional tee stuff
let elasticsearchTee;
let authHeaderTee;
let sessionsTees = [];
let shuttingDown = false;

ArkimeConfig.loaded(() => {
  elasticsearchTee = Config.sectionGet('tee', 'elasticsearch');
  const esAPIKeyTee = Config.sectionGet('tee', 'elasticsearchAPIKey');
  const esBasicAuthTee = Config.sectionGet('tee', 'elasticsearchBasicAuth');

  if (esAPIKeyTee) {
    authHeaderTee = `ApiKey ${esAPIKeyTee}`;
  } else if (esBasicAuthTee) {
    if (!esBasicAuthTee.includes(':')) {
      authHeaderTee = `Basic ${esBasicAuthTee}`;
    } else {
      authHeaderTee = `Basic ${Buffer.from(esBasicAuthTee).toString('base64')}`;
    }
  }

  const teeSigV4Enabled = Config.sectionGet('tee', 'esProxySigV4', false) === true;
  if (teeSigV4Enabled) {
    const teeRegion = Config.sectionGet('tee', 'esProxySigV4Region');
    const teeService = Config.sectionGet('tee', 'esProxySigV4Service', 'es');

    sigV4CredentialsTee = new EsProxyCredentials({
      credentialUrl: Config.sectionGet('tee', 'esProxySigV4CredentialUrl'),
      credentialCert: Config.sectionGet('tee', 'esProxySigV4CredentialCert'),
      credentialKey: Config.sectionGet('tee', 'esProxySigV4CredentialKey'),
      roleArn: Config.sectionGet('tee', 'esProxySigV4RoleArn'),
      accessKeyId: Config.sectionGet('tee', 'esProxySigV4AccessKeyId'),
      secretAccessKey: Config.sectionGet('tee', 'esProxySigV4SecretAccessKey'),
      sessionToken: Config.sectionGet('tee', 'esProxySigV4SessionToken')
    });

    sigV4SignerTee = { region: teeRegion, service: teeService };
    authHeaderTee = null;
    console.log('SigV4 signing enabled for tee, region:', teeRegion);
  }

  // The sessions also go to sessions dbs, ; between them (a comma is already several nodes of one db), everything else
  // only es has a place for. Each has its own queue, one that is slow or down doesn't hold up the others; the other
  // [tee] settings are shared, each db takes the ones for its scheme
  const teeSessionsDbUrls = [...new Set((Config.sectionGet('tee', 'sessionsDbUrl') ?? '').split(';').map(url => url.trim()).filter(Boolean))];
  const teeSettings = Object.fromEntries(Config.keys('tee').map(key => [key, Config.sectionGet('tee', key)]));
  const teePrefix = ArkimeUtil.formatPrefix(Config.sectionGet('tee', 'prefix', prefix));
  for (const teeSessionsDbUrl of teeSessionsDbUrls) {
    const SessionsImpl = ArkimeDb.sessionsImpl(teeSessionsDbUrl);
    if (typeof SessionsImpl?.prototype.writeSessions !== 'function') {
      console.log(`ERROR - [tee] sessionsDbUrl '${teeSessionsDbUrl.split(':')[0]}' can't be written to, use arkstore, ClickHouse or a dbPlugins sessions scheme`);
      process.exit(1);
    }
    let db;
    try {
      db = new SessionsImpl({
        ...teeSettings,
        sessionsDbUrl: teeSessionsDbUrl,
        prefix: teePrefix,
        insecure: ArkimeConfig.insecure,
        caTrustFile: Config.getFull(Config.nodeName(), 'caTrustFile'),
        // the ip fields, so a db that keeps them as ips does for fields whose name doesn't say so
        fieldsMap: () => teeFieldsMap,
        EsQuery
      });
    } catch (err) {
      console.log(`ERROR - [tee] sessionsDbUrl ${teeName(teeSessionsDbUrl)} can't be opened`, err.message);
      process.exit(1);
    }
    sessionsTees.push(new SessionsTee(db, {
      prefix: teePrefix,
      maxBatchBytes: parseInt(Config.sectionGet('tee', 'maxBatchBytes'), 10) || undefined,
      label: teeSessionsDbUrls.length > 1 ? teeName(teeSessionsDbUrl) : undefined
    }));
  }
});

// A tee's db for its log lines, without the user and password a url can hold
function teeName (url) {
  try {
    const u = new URL(url);
    return `${u.protocol}//${u.host}${u.pathname}`;
  } catch {
    return url.split(':')[0];
  }
}

// ============================================================================
// [tee] sessionsDbUrl, the bulked sessions written to another sessions db as capture would write them

// exp -> { type: 'ip', dbField } of the ip fields, loaded from es with the *Tokens fields
let teeFieldsMap = {};

// Deeper than any session, a writer serializing it would overflow the stack
function tooDeep (doc, max) {
  const stack = [[doc, 0]];
  while (stack.length > 0) {
    const [obj, depth] = stack.pop();
    if (obj === null || typeof obj !== 'object') { continue; }
    if (depth >= max) { return true; }
    for (const v of Object.values(obj)) { stack.push([v, depth + 1]); }
  }
  return false;
}

class SessionsTee {
  static FLUSH_MS = 1000;
  static MAX_INFLIGHT = 4;
  static MAX_HUNTS = 16;
  // arkstore holds new sessions in its buffer up to arkstoreFlushSeconds, a hunt on one waits that long at most
  static HUNT_RETRY_MS = [2000, 5000, 10000, 30000, 60000];
  // 404s waiting to be tried again, apart from MAX_HUNTS: a hunt over sessions from before the tee started is all 404s
  // and would otherwise hold every slot while the updates for sessions it has are dropped
  static MAX_HUNT_RETRIES = 4096;
  static MAX_DEPTH = 64;
  // a teed session past this is dropped and counted
  static MAX_LINE_BYTES = 16 * 1024 * 1024;
  static FIELDS_WAIT_MS = 30000;

  #db;
  #name;
  #log;
  #prefix;
  #maxBytes;
  #queue = [];
  #queueBytes = 0;
  #inflight = 0;
  #hunts = 0;
  #huntRetries = []; // [{ args, step, due }], due in order
  #huntRetryTimer;
  #huntRetrying = false;
  #dropped = 0; // arkstore's dropped sessions already moved from sent to failed
  #timer;
  #tokens = [];
  // The ip fields are written as ips only once their types are known, so sessions wait for the first load, up to
  // FIELDS_WAIT_MS. A field a sensor creates is known from its bulk, es can't search it until its next refresh.
  #fieldsStale = Date.now();
  #searched = []; // the ip and *Tokens fields from es, [id, dbField2, type]
  // id -> [id, dbField2, type, when] from the bulks, until es's search has them. One a search well after it doesn't
  // have was refused by es (a create of an existing field), and is dropped.
  #created = new Map();
  static CREATED_SEARCHABLE_MS = 60000;
  #fieldsLoading;
  #fieldsAgain = false;
  #closing = false;
  #counts = { rows: 0, sent: 0, failed: 0, dropped: 0 };
  #lastLog = 0;

  constructor (db, { prefix: teePrefix, maxBatchBytes, label }) {
    this.#db = db;
    // what its log lines start with, naming the db when there are several
    this.#name = label ? `Sessions tee ${ArkimeUtil.sanitizeStr(label)}` : 'Sessions tee';
    this.#log = `${this.#name}:`;
    this.#prefix = teePrefix;
    this.#maxBytes = maxBatchBytes || 4 * 1024 * 1024;
    this.#tokens = tokenFields();
  }

  get name () { return this.#name; }

  // An id for a session sent without one, its index's date then random like capture's
  static newId (index) {
    return `${index.slice(index.lastIndexOf('sessions3-') + 'sessions3-'.length)}-${cryptoLib.randomBytes(15).toString('base64url')}`;
  }

  // Once es can be asked for the fields, throws when the sessions db can't be written
  async check () {
    await this.#reloadFields();
    setInterval(() => this.#reloadFields(), 5 * 60 * 1000).unref();
    await this.#db.checkWriteSessions?.();
  }

  // A sensor's bulk created these fields, sources as sent, its sessions after them are written knowing them
  fieldsCreated (fields) {
    let changed = false;
    for (const { id, source } of fields) {
      const dbField = source?.dbField2;
      if (typeof id !== 'string' || typeof dbField !== 'string') { continue; }
      if (source.type === 'ip' || dbField.endsWith('Tokens')) {
        this.#created.set(id, [id, dbField, source.type, Date.now()]);
        changed = true;
      }
    }
    if (changed) { this.#applyFields(); }
  }

  #applyFields () {
    const all = [...this.#searched, ...this.#created.values()];
    const dbFields = all.map(([, dbField]) => dbField).filter(f => f.endsWith('Tokens'));
    if (dbFields.length) { this.#tokens = tokenFields(dbFields); }
    const ips = {};
    for (const [id, dbField, type] of all) {
      if (type === 'ip') { ips[id] = { type: 'ip', dbField }; }
    }
    teeFieldsMap = ips;
  }

  // One load at a time, a change during one loads again after it
  #reloadFields () {
    if (this.#fieldsLoading) {
      this.#fieldsAgain = true;
      return this.#fieldsLoading;
    }
    this.#fieldsLoading = this.#loadTokens().then((loaded) => {
      this.#fieldsLoading = undefined;
      if (this.#fieldsAgain) {
        this.#fieldsAgain = false;
        return this.#reloadFields();
      }
      if (loaded) { this.#fieldsStale = 0; }
      if (this.#queue.length > 0) { this.#flush(); }
    });
    return this.#fieldsLoading;
  }

  // true once es answered
  async #loadTokens () {
    const started = Date.now();
    try {
      const { statusCode, body } = await esRequestJson('POST', `/${prefix}fields/_search`, {
        size: 10000,
        _source: ['dbField2', 'type'],
        query: { bool: { should: [{ wildcard: { dbField2: '*Tokens' } }, { term: { type: 'ip' } }] } }
      });
      if (statusCode !== 200 || !Array.isArray(body?.hits?.hits)) { return false; }
      this.#searched = body.hits.hits.filter(h => typeof h._source?.dbField2 === 'string').map(h => [h._id, h._source.dbField2, h._source.type]);
      const found = new Set(this.#searched.map(([id]) => id));
      for (const [id, , , createdAt] of this.#created.values()) {
        if (found.has(id) || createdAt < started - SessionsTee.CREATED_SEARCHABLE_MS) { this.#created.delete(id); }
      }
      this.#applyFields();
      return true;
    } catch (err) {
      console.log(`${this.#log} loading the *Tokens fields failed, using the defaults`, ArkimeUtil.sanitizeLine(err.message));
      return false;
    }
  }

  // The index with the tee's prefix, like capture with that prefix names it
  #index (index) {
    const at = index.lastIndexOf('sessions3-');
    return at === -1 ? undefined : `${index.startsWith('partial-') ? 'partial-' : ''}${this.#prefix}${index.slice(at)}`;
  }

  /**
   * Queue one session from a bulk, op is the index or create metadata and line its unparsed doc
   */
  addSession (op, line, sensor) {
    const index = this.#index(op._index);
    if (!index) { return; }
    // far past any session capture writes, a db parses each into many times its size
    if (line.length > SessionsTee.MAX_LINE_BYTES) {
      this.#counts.dropped++;
      this.#logCounts();
      return;
    }
    let doc;
    try {
      doc = JSON.parse(line);
    } catch (err) {
      return;
    }
    if (doc === null || typeof doc !== 'object' || Array.isArray(doc) || tooDeep(doc, SessionsTee.MAX_DEPTH)) { return; }
    if (this.#queueBytes + line.length > this.#maxBytes * 16) {
      this.#counts.dropped++;
      this.#logCounts();
      return;
    }
    try {
      addAllTokens(doc, this.#tokens);
      doc.index = index;
      doc._id = String(op._id ?? SessionsTee.newId(index));
    } catch (err) {
      console.log(`${this.#log} dropping a bad session`, ArkimeUtil.sanitizeStr(err?.message ?? String(err)));
      return;
    }

    this.#counts.rows++;
    this.#queue.push({ doc, sensor, bytes: line.length + 1 });
    this.#queueBytes += line.length + 1;
    if (this.#queueBytes >= this.#maxBytes) {
      this.#flush();
    } else if (!this.#timer) {
      this.#timer = setTimeout(() => this.#flush(), SessionsTee.FLUSH_MS);
    }
  }

  /**
   * A sensor's add hunt update, only to its own nodes' sessions like the ES script
   */
  addHunt (index, id, huntId, huntName, nodes) {
    index = this.#index(index);
    // Capture always names a dated index, an undated one would update every partition
    if (!index || !/-(\d{6}(h\d{2})?|\d{2}[wm]\d{2})$/.test(index)) { return; }
    if (this.#hunts >= SessionsTee.MAX_HUNTS) {
      this.#counts.dropped++;
      this.#logCounts();
      return;
    }
    this.#hunts++;
    this.#addHunt([index, id, huntId, huntName, nodes], 0).finally(() => { this.#hunts--; });
  }

  // A hunt can reach the session before the tee has written it, a 404 waits in #huntRetries and is tried again until
  // it would have been
  async #addHunt (args, step) {
    try {
      await this.#db.addHuntToSession(...args);
    } catch (err) {
      if (err.statusCode !== 404) {
        console.log(`${this.#log} hunt update failed`, ArkimeUtil.sanitizeLine(err.message));
        return;
      }
      if (step >= SessionsTee.HUNT_RETRY_MS.length || this.#huntRetries.length >= SessionsTee.MAX_HUNT_RETRIES) {
        this.#counts.failed++;
        return;
      }
      const due = Date.now() + SessionsTee.HUNT_RETRY_MS[step];
      // waits only grow, so a later due goes after; one that doesn't is put in place
      let at = this.#huntRetries.length;
      while (at > 0 && this.#huntRetries[at - 1].due > due) { at--; }
      this.#huntRetries.splice(at, 0, { args, step: step + 1, due });
      // while closing they wait for close's last try, after the final write
      if (this.#closing) { return; }
      this.#huntRetryTimer ??= setTimeout(() => this.#runHuntRetries(), Math.max(0, this.#huntRetries[0].due - Date.now()));
    }
  }

  // The retries that are due, one at a time so they never crowd out new hunt updates
  async #runHuntRetries () {
    this.#huntRetryTimer = undefined;
    if (this.#huntRetrying) { return; }
    this.#huntRetrying = true;
    try {
      while (this.#huntRetries.length && this.#huntRetries[0].due <= Date.now() && !this.#closing) {
        const { args, step } = this.#huntRetries.shift();
        await this.#addHunt(args, step);
      }
    } finally {
      this.#huntRetrying = false;
    }
    if (!this.#closing && this.#huntRetries.length) {
      this.#huntRetryTimer ??= setTimeout(() => this.#runHuntRetries(), Math.max(0, this.#huntRetries[0].due - Date.now()));
    }
  }

  async #write (items) {
    try {
      await this.#db.writeSessions(items.map(item => item.doc));
      this.#counts.sent += items.length;
      // sessions arkstore took but skipped as bad, or buffered and gave up on after its flushes kept failing, were
      // counted as sent
      const dropped = this.#db.droppedSessions?.() ?? 0;
      if (dropped > this.#dropped) {
        this.#counts.sent -= dropped - this.#dropped;
        this.#counts.failed += dropped - this.#dropped;
        console.log(`${this.#log} ${dropped - this.#dropped} sessions weren't written, bad or their writes kept failing`);
        this.#dropped = dropped;
      }
    } catch (err) {
      const bySensor = Map.groupBy(items, item => item.sensor);
      if (bySensor.size === 1) {
        this.#counts.failed += items.length;
        console.log(`${this.#log} writing ${items.length} sessions from ${ArkimeUtil.sanitizeStr(String(items[0].sensor))} failed`, ArkimeUtil.sanitizeLine(err.message.slice(0, 500)));
        return;
      }
      // One sensor's bad session fails the whole insert, retry each sensor's alone
      for (const group of bySensor.values()) { await this.#write(group); }
    }
  }

  #flush () {
    clearTimeout(this.#timer);
    this.#timer = undefined;
    // Waiting for the fields, tried again when they load or on the timer
    if (this.#fieldsStale && !this.#closing && Date.now() - this.#fieldsStale < SessionsTee.FIELDS_WAIT_MS) {
      if (!this.#fieldsLoading) { this.#reloadFields(); }
      this.#timer = setTimeout(() => this.#flush(), SessionsTee.FLUSH_MS);
      return;
    }
    while (this.#queue.length > 0 && this.#inflight < SessionsTee.MAX_INFLIGHT) {
      const items = [];
      let bytes = 0;
      while (this.#queue.length > 0 && (items.length === 0 || bytes + this.#queue[0].bytes < this.#maxBytes)) {
        const item = this.#queue.shift();
        items.push(item);
        bytes += item.bytes;
      }
      this.#queueBytes -= bytes;
      this.#inflight++;
      this.#write(items).catch(() => {}).finally(() => {
        this.#inflight--;
        if (this.#queue.length > 0 && !this.#timer) { this.#flush(); }
      });
    }
    if (this.#queue.length > 0 && !this.#timer) {
      this.#timer = setTimeout(() => this.#flush(), SessionsTee.FLUSH_MS);
    }
  }

  // On shutdown: the queued sessions written and the db closed, a db that buffers (arkstore) writes what it holds
  async close () {
    this.#closing = true;
    clearTimeout(this.#timer);
    this.#timer = undefined;
    // the hunts still waiting for their session get one last try once the queued sessions are written
    clearTimeout(this.#huntRetryTimer);
    this.#huntRetryTimer = undefined;
    const deadline = Date.now() + 30000;
    while ((this.#queue.length > 0 || this.#inflight > 0 || this.#hunts > 0 || this.#huntRetrying) && Date.now() < deadline) {
      if (this.#queue.length > 0) { this.#flush(); }
      await new Promise(resolve => setTimeout(resolve, 50));
    }
    clearTimeout(this.#timer);
    if (this.#huntRetries.length) {
      // a db that buffers (arkstore) has the sessions they wait for only once it writes them
      await this.#db.flushSessions?.().catch(err => console.log(`${this.#log} final write failed`, ArkimeUtil.sanitizeLine(err.message)));
      const waiting = this.#huntRetries;
      this.#huntRetries = [];
      for (const { args } of waiting) {
        if (Date.now() >= deadline) {
          this.#counts.failed++;
          continue;
        }
        await this.#db.addHuntToSession(...args).catch(() => { this.#counts.failed++; });
      }
    }
    await this.#db.close?.();
  }

  #logCounts () {
    if (Date.now() - this.#lastLog < 60000) { return; }
    this.#lastLog = Date.now();
    const c = this.#counts;
    console.log(`${this.#log} queue full, dropping sessions and hunt updates. rows: ${c.rows} sent: ${c.sent} failed: ${c.failed} dropped: ${c.dropped}`);
  }
}

// ============================================================================
// GET calls we can match exactly
const getExact = {
  '/': 1,
  '/_cat/health': 1,
  '/_cluster/health': 1,
  '/_refresh': 1,
  '/_nodes/stats/jvm,process,fs,os,indices,thread_pool': 1
};

// POST calls we can match exactly
const postExact = {
};

// PUT calls we can match exactly
const putExact = {
};

ArkimeConfig.loaded(() => {
  getExact[`/_template/${prefix}sessions3_template`] = 1;
  getExact[`/${prefix}sessions3-*/_alias`] = 1;
  getExact[`/partial-${prefix}sessions3-*,${prefix}sessions3-*/_alias`] = 1;
  // Arkime 6 and older sensor viewers, remove with Arkime 8
  getExact[`/_template/${oldprefix}sessions2_template`] = 1;
  getExact[`/${oldprefix}sessions2-*/_alias`] = 1;
  getExact[`/${oldprefix}sessions2-*,${prefix}sessions3-*/_alias`] = 1;
  getExact[`/${oldprefix}sessions2-*,partial-${prefix}sessions3-*,${prefix}sessions3-*/_alias`] = 1;
  getExact[`/${prefix}*/_refresh`] = 1;
  getExact[`/${prefix}stats/_stats`] = 1;
  getExact[`/${prefix}users/_stats`] = 1;
  getExact[`/${prefix}users/_count`] = 1;
  getExact[`/${prefix}sequence/_stats`] = 1;
  getExact[`/${prefix}dstats/_stats`] = 1;
  getExact[`/${prefix}files/_stats`] = 1;
  getExact[`/${prefix}fields/_search`] = 1;
  getExact[`/${prefix}queries/_mapping`] = 1;
  getExact[`/${prefix}queries/_doc/primary-viewer`] = 1;
  getExact[`/${prefix}files/_mapping`] = 1;
  // capture's $shortcuts for its network sets, no body so no query
  getExact[`/${prefix}lookups/_search`] = 1;

  postExact[`/${prefix}stats/_search`] = 1;
  postExact[`/${prefix}fields/_search`] = 1;
  postExact[`/${prefix}lookups/_search`] = 1;
});

// ============================================================================
// RegressionTests
// ===========================================================================
if (ArkimeConfig.regressionTests) {
  app.post('/regressionTests/shutdown', function (req, res) {
    process.exit(0);
  });
}

// ============================================================================
// Auth
// ===========================================================================

// While the tee writes its last sessions on shutdown, a bulk would reach es and never arkstore: refused, the sensor
// sends it again once esProxy is back
app.use((req, res, next) => {
  if (shuttingDown) { return res.status(503).send('esProxy is shutting down'); }
  next();
});

app.use((req, res, next) => {
  const credentials = basicAuth(req);
  if (!credentials) {
    return res.set('WWW-Authenticate', 'Basic').status(401).send();
  }

  // Own properties only. The name is whatever the client put in Basic auth, and
  // a plain [] lookup with __proto__ or constructor returns something truthy off
  // Object.prototype that has no pass and no ip -- authenticating a sensor that
  // was never configured. configMap now hands back a null prototype map too.
  // isPP is the codebase's usual guard but is not sufficient on its own here:
  // toString, valueOf and hasOwnProperty are not on its list yet resolve just
  // the same, which is what the own property check covers.
  const sensor = !ArkimeUtil.isPP(credentials.name) && Object.hasOwn(sensors, credentials.name)
    ? sensors[credentials.name]
    : undefined;
  if (!sensor) {
    console.log(`Unknown sensor ${ArkimeUtil.sanitizeStr(credentials.name)}`);
    return res.set('WWW-Authenticate', 'Basic').status(401).send();
  }

  if (sensor.pass !== undefined &&
      !cryptoLib.timingSafeEqual(
        cryptoLib.createHmac('sha256', 'compare').update(sensor.pass).digest(),
        cryptoLib.createHmac('sha256', 'compare').update(credentials.pass).digest())) {
    console.log(`Incorrect password for ${ArkimeUtil.sanitizeStr(credentials.name)}`);
    return res.set('WWW-Authenticate', 'Basic').status(401).send();
  }

  req.sensor = sensor;
  if (!sensor.ip) {
    return next();
  }

  let ip = req.socket.remoteAddress;
  if (ip.startsWith('::ffff:')) {
    ip = ip.substring(7);
  }

  if (!req.sensor.ip.includes(ip)) {
    console.log(`Incorrect source ip ${ip} for ${credentials.name}`);
    return res.set('WWW-Authenticate', 'Basic').status(401).send();
  }

  return next();
});

// Params like q= and source= override a validated body, only allow what capture and the sensor viewer send
const allowedQueryParams = new Set([
  '_source', 'filter_path', 'format', 'ignore_unavailable', 'max_concurrent_shard_requests', 'preference',
  'refresh', 'rest_total_hits_as_int', 'retry_on_conflict', 'size', 'timeout', 'version', 'version_type'
]);

// Parse the raw url once, the guard checks req.esPath and doProxyFull forwards
// req.esPath + req.esSearch, so both see the same thing. Don't use req.params,
// Express decodes it and an encoded ?/# then splits it differently.
// The es client encodes the commas in index lists and es decodes them, so do the same.
// Forward the re-serialized params, not the raw search, so es can't split the
// raw string differently (e.g. on ;) and see a param that wasn't checked.
app.use((req, res, next) => {
  // An absolute-form target is parsed with its own scheme here but as http when forwarded,
  // and only http treats a backslash as a slash, so the two would see different paths
  if (!req.url.startsWith('/') || req.url.includes('\\')) {
    console.log(`Bad request target node: ${req.sensor.node} url:>%s<:`, ArkimeUtil.sanitizeStr(req.url));
    return res.status(400).send('Not authorized for API');
  }
  const url = new URL(req.url, 'http://0.0.0.0/');
  req.esPath = url.pathname.replace(/%2C/gi, ',');
  for (const [key, value] of url.searchParams) {
    // docker.sh --wait-for-db, only on cluster health where it can't do anything else
    if (key === 'wait_for_status' && req.esPath === '/_cluster/health' && ['green', 'yellow', 'red'].includes(value)) {
      continue;
    }
    if (!allowedQueryParams.has(key)) {
      console.log(`Query param failed node: ${req.sensor.node} param:>%s<:`, ArkimeUtil.sanitizeStr(key));
      return res.status(400).send('Not authorized for API');
    }
  }
  const search = url.searchParams.toString();
  req.esSearch = search ? '?' + search : '';
  return next();
});

// ============================================================================
// Proxy code to real ES
// ===========================================================================

// Save the post body

function hasBody (req) {
  const encoding = 'transfer-encoding' in req.headers;
  const len = 'content-length' in req.headers && req.headers['content-length'] !== '0';
  return encoding || len;
}

function saveBody (req, res, next) {
  if (req._body) { return next(); }
  req.body = req.body || {};

  if (!hasBody(req)) { return next(); }

  // flag as parsed
  req._body = true;

  // Keep only what was really sent, a too large body is refused rather than truncated
  const chunks = [];
  let size = 0;
  req.on('data', (chunk) => {
    size += chunk.length;
    if (size <= MAX_BODY) { chunks.push(chunk); }
  });
  req.on('end', () => {
    if (size > MAX_BODY) {
      return res.status(413).send('Request body too large');
    }
    req.body = Buffer.concat(chunks, size);
    next();
  });
}

// Proxy

// SigV4 signs the exact bytes es will hash
async function esAuthHeaders (config, url, method, contentType, body) {
  if (config.sigV4Signer && config.sigV4Credentials) {
    const creds = await config.sigV4Credentials.getCredentials();

    const signOpts = aws4.sign({
      host: url.hostname,
      path: url.pathname + (url.search || ''),
      method,
      service: config.sigV4Signer.service,
      region: config.sigV4Signer.region,
      headers: {
        'content-type': contentType
      },
      body
    }, {
      accessKeyId: creds.accessKeyId,
      secretAccessKey: creds.secretAccessKey,
      sessionToken: creds.sessionToken
    });

    return signOpts.headers;
  } else if (config.authHeader) {
    return { Authorization: config.authHeader };
  }
  return undefined;
}

// esProxy's own lookups, always against the primary es
async function esRequestJson (method, path, body) {
  const url = new URL(elasticsearch + path);
  const client = url.protocol === 'https:' ? https : http;
  const data = body ? JSON.stringify(body) : '';
  const headers = Object.assign({ 'content-type': 'application/json' },
    await esAuthHeaders({ authHeader, sigV4Signer, sigV4Credentials }, url, method, 'application/json', data));

  return new Promise((resolve, reject) => {
    const preq = client.request(url, { method, headers, agent: client === https ? httpsAgent : httpAgent }, (pres) => {
      const chunks = [];
      pres.on('data', chunk => chunks.push(chunk));
      pres.on('end', () => {
        let json;
        try { json = JSON.parse(Buffer.concat(chunks).toString('utf8')); } catch (e) { }
        resolve({ statusCode: pres.statusCode, body: json });
      });
    });
    preq.setTimeout(ES_TIMEOUT_MS, () => { preq.destroy(new Error('timeout')); });
    preq.on('error', reject);
    preq.end(data);
  });
}

async function doProxyFull (config, req, res) {
  const esUrl = config.elasticsearch + req.esPath + req.esSearch;
  console.log(`URL ${req.method} "%s"`, ArkimeUtil.sanitizeStr(esUrl));
  const url = new URL(esUrl);
  const options = { method: req.method };
  let client;
  if (esUrl.match(/^https:/)) {
    options.agent = httpsAgent;
    client = https;
  } else {
    options.agent = httpAgent;
    client = http;
  }

  // For SigV4: determine the body bytes to sign and send.
  // Decompress gzip so we sign the same bytes the server will hash.
  let bodyToSend = req._body ? req.body : null;
  if (config.sigV4Signer && bodyToSend && req.headers['content-encoding'] === 'gzip') {
    try {
      bodyToSend = gunzipBounded(bodyToSend);
    } catch (err) {
      console.log('SigV4: failed to decompress gzip body, sending as-is');
    }
  }

  options.headers = await esAuthHeaders(config, url, req.method, req.headers['content-type'] || 'application/json', bodyToSend || '');

  // Stream the response, buffering a large one could exhaust memory. Still always a
  // 200, which is what capture and the sensor viewers have always gotten from esProxy.
  const preq = client.request(url, options, (pres) => {
    if (!res.pipeable || res.headersSent) {
      pres.resume();
      return;
    }
    res.setHeader('content-type', 'application/json');
    pres.pipe(res);
  });

  if (!config.sigV4Signer) {
    preq.setHeader('content-type', req.headers['content-type'] || 'application/json');
    // Copy these headers from original request to new request. Not content-length,
    // node sets it from the body actually sent.
    for (const header of ['x-opaque-id', 'content-encoding']) {
      if (req.headers[header] !== undefined) {
        preq.setHeader(header, req.headers[header]);
      }
    }
  }

  preq.setTimeout(ES_TIMEOUT_MS, () => {
    preq.destroy(new Error('timeout'));
  });
  // Don't keep an es socket busy for a client that went away
  res.on?.('close', () => {
    if (!res.writableFinished) { preq.destroy(); }
  });

  preq.on('error', (e) => {
    console.log('Request error "%s"', ArkimeUtil.sanitizeStr(url), e);
    try { if (!res.headersSent) { res.status(502).send('ES proxy error'); } else { res.destroy(); } } catch (err) { }
  });
  if (bodyToSend) {
    preq.end(bodyToSend);
  } else {
    preq.end('');
  }
}

async function doProxy (req, res) {
  res.pipeable = true;
  await doProxyFull({ elasticsearch, authHeader, sigV4Signer, sigV4Credentials }, req, res);
  if (sessionsTees.length && (req.teeSessions?.length || req.teeHunt || req.teeFieldsCreated)) {
    const tee = () => {
      if (res.statusCode >= 300) { return; }
      // a session sent without an id gets the same one in every sessions db
      const teeSessions = (req.teeSessions ?? []).map(([op, line]) => [op?._id === undefined && typeof op?._index === 'string' ? { ...op, _id: SessionsTee.newId(op._index) } : op, line]);
      for (const sessionsTee of sessionsTees) {
        if (req.teeFieldsCreated) { sessionsTee.fieldsCreated(req.teeFieldsCreated); }
        for (const [op, line] of teeSessions) { sessionsTee.addSession(op, line, req.sensor.node); }
        if (req.teeHunt) { sessionsTee.addHunt(...req.teeHunt); }
      }
    };
    // Only once the sensor has es's answer: a bulk it gets none for it sends again, and both copies would be stored
    if (res.writableFinished || typeof res.once !== 'function') { tee(); } else { res.once('finish', tee); }
  }
  if (elasticsearchTee) {
    // Never let a tee failure become an unhandled rejection, that exits for every sensor
    doProxyFull({ elasticsearch: elasticsearchTee, authHeader: authHeaderTee, sigV4Signer: sigV4SignerTee, sigV4Credentials: sigV4CredentialsTee }, req, {
      setHeader: () => {},
      send: () => {}
    }).catch(e => {
      console.log('Tee error', ArkimeUtil.sanitizeStr(e?.message ?? String(e)));
    });
  }
}

// ============================================================================
// handle the requests from the capture/viewer
// ===========================================================================

// Get requests
app.get('*', (req, res) => {
  const path = req.esPath;

  // Empty IFs since those are allowed requests and will run code at end
  if (getExact[path]) {
  } else if (path === '/tagger/_search' || path.startsWith('/tagger/_source/')) {
  } else if (isDocId(path.match(usersDocRe)?.[1])) {
    // The sensor viewer needs the user for s2s auth, never its secrets
    req.esSearch = '?_source_excludes=passStore,totpSecret,cont3xt';
  } else if (isDocId(path.match(huntsDocRe)?.[1])) {
  } else if (path === `/${prefix}sequence/_doc/fn-${req.sensor.node}`) {
  } else if (path === `/${prefix}stats/_doc/${req.sensor.node}`) {
  } else if (isOwnFilesDoc(path, req.sensor.node)) {
  } else if (isSessionsIndicesPath(path, '_refresh')) {
  } else {
    console.log(`GET failed node: ${req.sensor.node} path:>%s<:`, ArkimeUtil.sanitizeStr(path));
    return res.status(400).send('Not authorized for API');
  }
  doProxy(req, res).catch(e => {
    console.log('Proxy error', e);
    res.status(500).send('Internal proxy error');
  });
});

// Validate Bulk

// Wildcards only for search, es would also resolve one in a bulk _index or _doc path
function isSessionsIndex (_index, wildcard = false) {
  return ArkimeUtil.isString(_index) && sessionsIndexRe.test(_index) && (wildcard || !_index.includes('*'));
}

// The fields alias or a versioned fields index, not just anything starting with fields
function isFieldsIndex (_index) {
  return ArkimeUtil.isString(_index) && (_index === `${prefix}fields` || (_index.startsWith(`${prefix}fields_v`) && /^\d+$/.test(_index.slice(`${prefix}fields_v`.length))));
}

// Only the sensor's own <node>-<num> doc, so node "test" can't match "test2" or "test-x"
function isOwnFilesDoc (path, node, action = '_doc') {
  const docPrefix = `/${prefix}files/${action}/${node}-`;
  const remainder = path.slice(docPrefix.length);
  return path.startsWith(docPrefix) && /^\d+$/.test(remainder);
}

function isOwnDstatsDoc (path, node) {
  const docPrefix = `/${prefix}dstats/_doc/${node}-`;
  const remainder = path.slice(docPrefix.length);
  return path.startsWith(docPrefix) && /^\d+-\d+$/.test(remainder);
}

// On ES 7 and OpenSearch 1 typed routes /<index>/_doc/<x> is an endpoint, not a doc,
// when x is one of these. Those versions are frozen, so the list is complete. Ids are
// otherwise free, user ids can start with _. es matches routes on the raw path, these
// and / are refused decoded too in case one ever doesn't. No real id has a / in it.
const typedEndpoints = new Set([
  '_bulk', '_count', '_create', '_delete_by_query', '_doc', '_explain', '_field_caps', '_graph',
  '_mapping', '_mappings', '_mget', '_msearch', '_mtermvectors', '_rank_eval', '_rollup_search',
  '_search', '_search_shards', '_source', '_termvectors', '_update', '_update_by_query', '_validate', '_xpack'
]);
function isDocId (segment) {
  if (!ArkimeUtil.isString(segment)) { return false; }
  let id;
  try {
    id = decodeURIComponent(segment);
  } catch (e) {
    return false;
  }
  return !id.includes('/') && !typedEndpoints.has(id);
}

// /<sessions index>/<action>/<id>
function isSessionsDocPath (path, action) {
  const m = path.match(/^\/([^/]+)\/([^/]+)\/([^/]+)$/);
  return m !== null && m[2] === action && isSessionsIndex(m[1]) && isDocId(m[3]);
}

// Field definitions control how every viewer compiles queries, including users'
// forced expressions, so a sensor may add new fields but not redefine existing ones:
// index becomes create, and an update may only change these display keys. Not aliases,
// expressions find fields by them too.
const fieldsUpdateKeys = ['category', 'friendlyName', 'help'];

// Capture's session action lines only have _index and _id, others like version,
// version_type, pipeline or routing could pin a session or change it in es.
// The _id ends up in viewer urls, so nothing that could change which url it is.
// Not just capture's base64 characters, autoGenerateId=consistent has the node name in it.
function isSessionMeta (meta) {
  return Object.keys(meta).every(key => key === '_index' || key === '_id') &&
    (meta._id === undefined || (ArkimeUtil.isString(meta._id) && !/[/\\?#%\p{Cc}]/u.test(meta._id)));
}

// Viewers look fields up by these too, a new field can't claim an existing field's
// db name or it changes how that db field is typed, displayed and compiled with db:.
// db.pl defines the fields that legitimately share one and writes to es directly.
const fieldNameProps = ['dbField', 'dbField2', 'fieldECS'];
function fieldNames (source) {
  return fieldNameProps.map(prop => source?.[prop]).filter(dbName => ArkimeUtil.isString(dbName));
}

// Expressions find a field by its id, and then by these. An id wins over them, so a new field can't have
// the ECS name or alias of an existing one as its id or as one of its own.
function fieldAliases (source) {
  return [source?.fieldECS, ...[source?.aliases ?? []].flat()].filter(alias => ArkimeUtil.isString(alias));
}

// What every session has and every sessions db reads and orders by, defined by db.pl and never by a sensor
const sessionsReservedFields = new Set(['_id', 'index', 'node', 'lastPacket', 'firstPacket']);

// All the hits of a fields search, throws when it can't have them all
async function searchFields (search) {
  const { statusCode, body } = await esRequestJson('POST', `/${prefix}fields/_search`, { size: 10000, track_total_hits: true, ...search });
  if (statusCode !== 200 || !Array.isArray(body?.hits?.hits)) { throw new Error(`fields search status ${statusCode}`); }
  const total = body.hits.total?.value ?? body.hits.total;
  if (search.size !== 0 && total > body.hits.hits.length) { throw new Error(`fields search only returned ${body.hits.hits.length} of ${total}`); }
  return { total, hits: body.hits.hits };
}

// Sets create.dropped on the creates with a name an existing field with another id already has
async function dropFieldCollisions (creates) {
  const names = [...new Set(creates.flatMap(create => create.names))];
  const aliases = [...new Set(creates.flatMap(create => create.aliases))];
  const should = [
    ...fieldNameProps.map(prop => ({ terms: { [prop]: names } })),
    ...['fieldECS', 'aliases'].map(prop => ({ terms: { [prop]: aliases } }))
  ];
  const { hits } = await searchFields({ _source: [...fieldNameProps, 'aliases'], query: { bool: { should, minimum_should_match: 1 } } });
  const namesBy = new Map();
  const aliasesBy = new Map();
  const add = (map, key, id) => { (map.get(key) ?? map.set(key, new Set()).get(key)).add(id); };
  for (const hit of hits) {
    for (const dbName of fieldNames(hit._source)) { add(namesBy, dbName, hit._id); }
    for (const alias of fieldAliases(hit._source)) { add(aliasesBy, alias, hit._id); }
  }
  for (const create of creates) {
    const taken = (map, key) => [...(map.get(key) ?? [])].some(id => id !== create.id);
    create.dropped = create.names.some(dbName => taken(namesBy, dbName)) || create.aliases.some(alias => taken(aliasesBy, alias));
  }
}

// Sets create.exists on the creates of a field that is already there, es refuses those
async function findExistingFields (creates) {
  const { statusCode, body } = await esRequestJson('POST', '/_mget', {
    docs: creates.map(create => ({ _index: `${prefix}fields`, _id: create.id, _source: ['type'] }))
  });
  if (statusCode !== 200 || body?.docs?.length !== creates.length) { throw new Error(`fields mget status ${statusCode}`); }
  creates.forEach((create, i) => { create.exists = body.docs[i].found === true; });
}

// Most fields there can be for a sensor to still add one. Viewers and capture load 10000.
const MAX_FIELDS = 5000;
// id => when, the new fields let through that the search for the total may not count yet
const recentFields = new Map();
async function dropFieldsOverLimit (creates) {
  const wanted = creates.filter(create => !create.dropped && !create.exists);
  if (wanted.length === 0) { return 0; }
  const { total } = await searchFields({ size: 0, query: { match_all: {} } });
  const now = Date.now();
  for (const [id, at] of recentFields) {
    if (at < now - 60000) { recentFields.delete(id); }
  }
  let dropped = 0;
  for (const create of wanted) {
    if (recentFields.has(create.id)) { continue; }
    if (total + recentFields.size >= MAX_FIELDS) {
      create.dropped = true;
      dropped++;
    } else {
      recentFields.set(create.id, now);
    }
  }
  return dropped;
}

// A session sent with an _id replaces the one stored with it, like when a pcap is processed again.
// Sets dropped on the ones where that is another node's. Throws when it can't tell.
async function dropOthersSessions (node, items) {
  let docs;
  for (let tries = 3; docs === undefined; tries--) {
    const { statusCode, body } = await esRequestJson('POST', '/_mget', {
      docs: items.map(({ op }) => ({ _index: op._index, _id: op._id, _source: ['node'] }))
    });
    if (statusCode === 200 && body?.docs?.length === items.length) {
      docs = body.docs;
    } else if (tries > 1) { // capture doesn't send the bulk again, so a busy es gets another chance
      await new Promise(resolve => setTimeout(resolve, 1000));
    } else {
      throw new Error(`sessions mget status ${statusCode}`);
    }
  }
  items.forEach((item, i) => {
    const doc = docs[i];
    // No index yet is the same as no session yet, for any other error es won't be able to write it either
    item.dropped = doc.error ? doc.error.type !== 'index_not_found_exception' : doc.found === true && doc._source?.node !== node;
  });
  const dropped = items.filter(item => item.dropped);
  if (dropped.length > 0) {
    console.log(`Bulk dropping ${dropped.length} sessions with an _id it can't replace node: ${node}`, ArkimeUtil.sanitizeStr(dropped[0].op._id));
  }
}

// For anything es will store. The viewer's es client parses replies with this same
// library and refuses the whole reply if any doc in it has a __proto__ key, so one
// stored doc would leave every viewer without fields or stats. Throws on those.
function parseStored (text) {
  return sjson.parse(text);
}

// Decode a body to check. Invalid UTF-8 decodes to replacement characters here but es
// may read it as something else, like an overlong "index", so forward what was checked.
function decodeBody (req, body) {
  const text = body.toString('utf8');
  if (!isUtf8(body)) {
    req.body = Buffer.from(text);
    delete req.headers['content-encoding'];
  }
  return text;
}

async function validateBulk (req) {
  if (!req._body) {
    return true;
  }

  let body;
  if (req.headers['content-encoding'] === undefined) {
    body = req.body;
  } else if (req.headers['content-encoding'] === 'gzip') {
    try {
      body = gunzipBounded(req.body);
    } catch (err) {
      console.log('Error decoding gzip for bulk');
      return false;
    }
  } else {
    console.log('Invalid content-encoding "%s" for bulk', ArkimeUtil.sanitizeStr(req.headers['content-encoding']));
    return false;
  }

  const lines = decodeBody(req, body).split('\n');
  // Strings, or a field create object that may still be dropped
  const out = [];
  const fieldCreates = [];
  const deletedFields = new Set();
  // Detection records created in this bulk and the seen updates, an update must be of the sensor's own
  const detectionCreates = new Set();
  const detectionUpdates = [];
  // [operation, doc line] of the sessions, for the ClickHouse tee
  const sessions = [];
  // The sessions that would replace one with the same _id
  const sessionIndexes = [];
  let rewrote = false;
  for (let i = 0; i < lines.length; i++) {
    // ES allows blank lines between pairs of meta/object
    if (lines[i].trim() === '') { continue; }
    let json;
    // The line an error is about, the body line once the command parsed
    let errLine = i;
    try {
      json = JSON.parse(lines[i]);
      if (Object.keys(json).length !== 1) { throw new Error('More than 1 bulk operation in object'); }
      if (typeof json.index === 'object') {
        if (typeof json.index._index !== 'string') { throw new Error('Missing index _index string'); }

        // Eventually this should only allow fields
        const _index = json.index._index;
        const det = bulkDetection(json.index);
        if (det) {
          // Created only, so it can't replace another's record
          if (lines[i + 1] === undefined) { throw new Error('Missing detection body'); }
          errLine = i + 1;
          const source = parseStored(lines[i + 1]);
          if (!detectionDocOk(source, req.sensor.node, det.id)) { throw new Error('Bad detection'); }
          detectionCreates.add(det.id);
          out.push(JSON.stringify({ create: { _index, _id: det.id } }), JSON.stringify(source));
          rewrote = true;
          i++;
          continue;
        }
        if (isFieldsIndex(_index)) {
          if (lines[i + 1] === undefined) { throw new Error('Missing index body'); }
          const id = json.index._id;
          errLine = i + 1;
          const source = parseStored(lines[i + 1]);
          rewrote = true;
          i++;
          // Viewers skip a bad definition, drop it here so it never gets stored but
          // the rest of capture's batch of new fields still is
          if (!Config.isValidFieldDoc({ _id: id, _source: source })) {
            console.log(`Bulk dropping invalid field definition node: ${req.sensor.node}`, ArkimeUtil.sanitizeStr(lines[i - 1]));
            continue;
          }
          // The columns that name, place and time a session are db.pl's fields, a sensor's new field typing one of
          // them (as an ip, say) would change how every session is written to a sessions db that keeps types
          if ([source.dbField, source.dbField2].some(db => db !== undefined && (sessionsReservedFields.has(db) || db.startsWith('_')))) {
            console.log(`Bulk dropping field definition for a reserved session field node: ${req.sensor.node}`, ArkimeUtil.sanitizeStr(lines[i - 1]));
            continue;
          }
          // A delete then create of the same id would redefine it
          if (deletedFields.has(id)) { continue; }
          const create = { id, source, names: fieldNames(source), aliases: [id, ...fieldAliases(source)], lines: [JSON.stringify({ create: json.index }), lines[i]] };
          fieldCreates.push(create);
          out.push(create);
          continue;
        }
        if (!isSessionsIndex(_index)) { throw new Error(`Bad index ${_index}`); }
        if (!isSessionMeta(json.index)) { throw new Error('Bad session metadata'); }
      } else if (typeof json.create === 'object') {
        const _index = json.create._index;
        if (!isSessionsIndex(_index)) { throw new Error(`Bad index ${_index}`); }
        if (!isSessionMeta(json.create)) { throw new Error('Bad session metadata'); }
      } else if (typeof json.update === 'object') {
        const _index = json.update._index;
        const det = bulkDetection(json.update);
        if (det) {
          if (lines[i + 1] === undefined) { throw new Error('Missing detection update body'); }
          errLine = i + 1;
          const seenUpdate = parseStored(lines[i + 1]);
          if (!detectionSeenUpdateOk(seenUpdate)) { throw new Error('Detection update must only be seen'); }
          const retry = json.update.retry_on_conflict;
          const detUpdate = { lines: [JSON.stringify({ update: { _index, _id: det.id, ...(Number.isSafeInteger(retry) && retry >= 0 && retry <= 10 ? { retry_on_conflict: retry } : {}) } }), JSON.stringify(seenUpdate)], ...det };
          detectionUpdates.push(detUpdate);
          out.push(detUpdate);
          rewrote = true;
          i++;
          continue;
        }
        if (!isFieldsIndex(_index)) { throw new Error(`Bad index ${_index}`); }
        if (lines[i + 1] === undefined) { throw new Error('Missing update body'); }
        errLine = i + 1;
        const update = parseStored(lines[i + 1]);
        if (Object.keys(update).length !== 1 || typeof update.doc !== 'object' || update.doc === null) { throw new Error('Fields update must be a partial doc'); }
        const doc = Object.fromEntries(Object.entries(update.doc).filter(([key]) => fieldsUpdateKeys.includes(key)));
        if (Object.keys(doc).length !== Object.keys(update.doc).length) {
          const dropped = Object.keys(update.doc).filter(key => !fieldsUpdateKeys.includes(key));
          console.log('Bulk dropping field update keys node: %s keys: %s', req.sensor.node, ArkimeUtil.sanitizeStr(dropped.join(',')));
          rewrote = true;
        }
        // Viewers skip a field with a bad value, which would remove an existing field
        if (!Config.isValidFieldSource(doc)) {
          console.log(`Bulk dropping invalid field update node: ${req.sensor.node}`, ArkimeUtil.sanitizeStr(lines[i]));
          rewrote = true;
        } else if (Object.keys(doc).length > 0) {
          out.push(lines[i], JSON.stringify({ doc }));
        }
        i++;
        continue;
      } else if (typeof json.delete === 'object') {
        const _index = json.delete._index;
        if (!isFieldsIndex(_index)) { throw new Error(`Bad index ${_index}`); }
        // A delete then create redefines the field, capture only deletes obsolete
        // http.request-/http.response- fields so dropping it just leaves them.
        // Capture resends those on every start, so only log once per sensor.
        if (!req.sensor.loggedFieldDelete) {
          req.sensor.loggedFieldDelete = true;
          console.log(`Bulk dropping field deletes node: ${req.sensor.node}`, ArkimeUtil.sanitizeStr(lines[i]));
        }
        if (ArkimeUtil.isString(json.delete._id)) { deletedFields.add(json.delete._id); }
        rewrote = true;
        continue;
      } else {
        throw new Error('Missing create, update, delete or index operation');
      }
      // Only a sessions index or create gets here. Like its files, stats and dstats docs a
      // sensor may only write its own node's sessions, or it could forge sessions for
      // another node and viewers would ask that node for their packets.
      if (lines[i + 1] === undefined) { throw new Error('Missing session body'); }
      errLine = i + 1;
      if (parseStored(lines[i + 1])?.node !== req.sensor.node) { throw new Error('Session node is not the sensor'); }
    } catch (err) {
      // Only the failing command's operation, _index and _id, the POST failed debug log has the full body
      let command = 'unparsable';
      if (json !== null && typeof json === 'object' && !Array.isArray(json) && Object.keys(json).length > 0) {
        const operation = Object.keys(json)[0];
        const { _index, _id } = json[operation] ?? {};
        const scalar = (v) => (typeof v === 'string' || typeof v === 'number') ? v : undefined;
        command = JSON.stringify({ [operation]: { _index: scalar(_index), _id: scalar(_id) } });
      }
      // A JSON.parse message quotes the input, which is the body
      const reason = err instanceof SyntaxError ? 'invalid JSON' : err.message;
      console.log('Bulk failed node: %s line: %d %s - %s', req.sensor.node, errLine + 1, ArkimeUtil.sanitizeStr(command), ArkimeUtil.sanitizeStr(reason));
      if (Config.debug) {
        console.log(err);
      }
      return false;
    }
    // delete has no body line, all others do
    if (json.delete) {
      out.push(lines[i]);
    } else {
      const item = { op: json.index ?? json.create, lines: [lines[i], lines[i + 1]] };
      if (sessionsTees.length && lines[i + 1] !== undefined) { sessions.push(item); }
      if (json.index?._id !== undefined) { sessionIndexes.push(item); }
      out.push(item);
      i++;
    }
  }

  if (fieldCreates.length > 0) {
    try {
      await Promise.all([dropFieldCollisions(fieldCreates), findExistingFields(fieldCreates)]);
      for (const create of fieldCreates) {
        if (create.dropped) { console.log(`Bulk dropping field with a db name in use node: ${req.sensor.node}`, ArkimeUtil.sanitizeStr(create.lines[0])); }
      }
      const over = await dropFieldsOverLimit(fieldCreates);
      if (over > 0) { console.log(`Bulk dropping ${over} new fields, there are already ${MAX_FIELDS} node: ${req.sensor.node}`); }
    } catch (err) {
      // Can't tell which are safe, drop the new fields but keep everything else
      console.log(`Bulk dropping new fields, error checking them node: ${req.sensor.node}`, ArkimeUtil.sanitizeStr(err?.message ?? String(err)));
      for (const create of fieldCreates) { create.dropped = true; }
    }
    const created = fieldCreates.filter(create => !create.dropped && !create.exists);
    if (created.length > 0) { req.teeFieldsCreated = created; }
  }

  await checkDetectionUpdates(req.sensor.node, detectionUpdates, detectionCreates);

  if (sessionIndexes.length > 0) {
    await dropOthersSessions(req.sensor.node, sessionIndexes);
    if (sessionIndexes.some(item => item.dropped)) { rewrote = true; }
  }

  if (sessions.length > 0) { req.teeSessions = sessions.filter(item => !item.dropped).map(item => [item.op, item.lines[1]]); }

  if (rewrote) {
    const final = out.flatMap(item => typeof item === 'string' ? [item] : (item.dropped ? [] : item.lines));
    // Everything was dropped, answer success without asking es, capture logs any error
    if (final.length === 0) {
      req.bulkEmpty = true;
      return true;
    }
    req.body = Buffer.from(final.join('\n') + '\n');
    delete req.headers['content-encoding'];
  }

  return true;
}

// Validate Files Search, the shapes capture and the sensor viewer's expiry send.
// Only top level keys that can't widen the node filter, aggs global ignores the query.
// Db.search adds profile when esProfile is set, collection searches add from and track_total_hits.
const filesSearchKeys = ['size', 'sort', 'query', '_source', 'profile', 'from', 'track_total_hits'];
async function validateFilesSearch (req) {
  try {
    const json = parseDocBody(req);
    if (!Object.keys(json).every(key => filesSearchKeys.includes(key))) { return false; }
    if (hasForbiddenSearchKey(json)) { return false; }
    if (json.profile !== undefined && typeof json.profile !== 'boolean') { return false; }
    if (Object.keys(json.query).length !== 1) { return false; }
    const bool = json.query.bool;
    if (!Object.keys(bool).every(key => ['filter', 'must', 'must_not'].includes(key))) { return false; }
    const first = (bool.filter ?? bool.must)[0];
    if (Object.keys(first).length !== 1 || Object.keys(first.terms).length !== 1) { return false; }
    const nodes = first.terms.node;
    if (!ArkimeUtil.isStringArray(nodes) || !nodes.includes(req.sensor.node)) { return false; }
    // The expiry query lists every node on the sensor's host, so only allow those
    const allowed = await hostNodes(req.sensor);
    return nodes.every(node => allowed.includes(node));
  } catch (e) {
    return false;
  }
}

// Db.getSession looks up a single session by id. The filter clauses to keep, or undefined
const searchIdsKeys = ['query', '_source', 'fields', 'profile'];
function searchIdsFilter (json) {
  try {
    if (!Object.keys(json).every(key => searchIdsKeys.includes(key))) { return undefined; }
    if (json.profile !== undefined && typeof json.profile !== 'boolean') { return undefined; }
    if (Object.keys(json.query).length !== 1 || Object.keys(json.query.ids).length !== 1) { return undefined; }
    const values = json.query.ids.values;
    if (!Array.isArray(values) || values.length !== 1 || !ArkimeUtil.isString(values[0])) { return undefined; }
    return [json.query];
  } catch (e) {
    return undefined;
  }
}

// /<sessions index>,<sessions index>/<action>
function isSessionsIndicesPath (path, action, wildcard = false) {
  const m = path.match(/^\/([^/]+)\/([^/]+)$/);
  return m !== null && m[2] === action && m[1].split(',').every(index => isSessionsIndex(index, wildcard));
}

// getEntirePCAP looks up every session sharing a rootId
const searchRootIdKeys = ['size', '_source', 'sort', 'query', 'profile'];
function searchRootIdFilter (json) {
  try {
    if (!Object.keys(json).every(key => searchRootIdKeys.includes(key))) { return undefined; }
    if (json.profile !== undefined && typeof json.profile !== 'boolean') { return undefined; }
    if (Object.keys(json.query).length !== 1) { return undefined; }

    // pre 6.7.1 viewers sent the bare term
    if (json.query.term !== undefined) {
      return Object.keys(json.query.term).length === 1 && ArkimeUtil.isString(json.query.term.rootId) ? [json.query] : undefined;
    }

    // filter only, so the user's forced expression is ANDed with the rootId
    // term and can only narrow what the bare term already allowed
    const bool = json.query.bool;
    return Object.keys(bool).length === 1 &&
      Array.isArray(bool.filter) &&
      Object.keys(bool.filter[0].term).length === 1 &&
      ArkimeUtil.isString(bool.filter[0].term.rootId) ? bool.filter : undefined;
  } catch (e) {
    return undefined;
  }
}

// Both are narrowed to the nodes on the sensor's host, so a sensor viewer can't read
// other hosts' sessions
async function validateSessionsSearch (req) {
  try {
    const json = parseDocBody(req);
    // The forced expression clauses and sort pass through, no scripts or doc lookups there
    if (hasForbiddenSearchKey(json)) { return false; }
    const filter = searchIdsFilter(json) ?? searchRootIdFilter(json);
    if (filter === undefined) { return false; }
    const nodes = await hostNodes(req.sensor, true);
    json.query = { bool: { filter: [...filter, { terms: { node: nodes } }] } };
    req.body = Buffer.from(JSON.stringify(json));
    delete req.headers['content-encoding'];
    return true;
  } catch (e) {
    return false;
  }
}
// Only the hunt script a sensor viewer runs when its remote hunt matches, tagging
// and hunt removal run on central viewers. Any other script could rewrite or delete
// any session. Compared ignoring whitespace since older viewers indent it differently.
// es runs the proxy's copy, which leaves a session from another host alone.
const normScript = (source) => source.replace(/\s+/g, ' ').trim();
const addHuntScript = normScript(DbESImpl.SESSION_SCRIPTS.addHuntToSession);
const addHuntHostScript = `if (params.esproxyNodes.contains(ctx._source.node)) { ${addHuntScript} } else { ctx.op = 'none'; }`;
async function validateUpdate (req) {
  try {
    // es returns the doc when _source is asked for, even when the script makes the
    // update a noop, which would read any session by id. The viewer never asks for it.
    if (new URLSearchParams(req.esSearch).has('_source')) { return false; }
    const json = parseDocBody(req);
    if (Object.keys(json).length !== 1 || typeof json.script !== 'object' || json.script === null) { return false; }
    const { source, lang, params } = json.script;
    if (!Object.keys(json.script).every(key => ['source', 'lang', 'params'].includes(key))) { return false; }
    if ((lang !== undefined && lang !== 'painless') || !ArkimeUtil.isString(source)) { return false; }
    if (normScript(source) !== addHuntScript || typeof params !== 'object' || params === null) { return false; }
    if (Object.keys(params).length !== 2 || !ArkimeUtil.isString(params.huntId) || !ArkimeUtil.isString(params.huntName)) { return false; }
    const esproxyNodes = await hostNodes(req.sensor, true);
    const script = { lang: 'painless', source: addHuntHostScript, params: { huntId: params.huntId, huntName: params.huntName, esproxyNodes } };
    const [, index, , id] = req.esPath.split('/');
    req.teeHunt = [index, id, params.huntId, params.huntName, esproxyNodes];
    req.body = Buffer.from(JSON.stringify({ script }));
    delete req.headers['content-encoding'];
    return true;
  } catch (e) {
    return false;
  }
}

// What the viewer's history logging always sends, so a sensor can't write just any
// audit row. The index mapping is strict, which bounds the other keys.
function validateHistoryDoc (req) {
  try {
    const json = parseDocBody(req);
    return typeof json === 'object' && json !== null && !Array.isArray(json) &&
      ArkimeUtil.isString(json.userId) && ArkimeUtil.isString(json.api) && ArkimeUtil.isString(json.method) &&
      typeof json.timestamp === 'number';
  } catch (e) {
    return false;
  }
}

// Parse a json body, capture gzips bodies over 860 bytes when compressES is set
function parseDocBody (req) {
  let body = req.body;
  if (req.headers['content-encoding'] === 'gzip') {
    body = gunzipBounded(body);
  } else if (req.headers['content-encoding'] !== undefined) {
    throw new Error('Bad content-encoding');
  }
  return parseStored(decodeBody(req, body));
}

// Stats, fields and lookups searches from viewers are plain queries. A script runs
// with es's credential, and naming another index's doc (index or _index next to id,
// _id, path or query: terms lookup, more_like_this, percolate, geo_shape) reads it. A wrapper
// query (base64) or a suggester collate (string template) hides any of those from
// this check. Exact keys, so fields named description or index are fine.
const forbiddenSearchKeys = new Set([
  'script', 'scripts', 'script_fields', 'script_score', 'scripted_metric', '_script', 'bucket_script',
  'bucket_selector', 'moving_fn', 'minimum_should_match_script', 'init_script', 'map_script', 'combine_script',
  'reduce_script', 'runtime_mappings', 'wrapper', 'collate'
]);
const docLookupKeys = ['id', '_id', 'path', 'query'];
function hasForbiddenSearchKey (value) {
  if (Array.isArray(value)) { return value.some(hasForbiddenSearchKey); }
  if (typeof value !== 'object' || value === null) { return false; }
  if ((Object.hasOwn(value, 'index') || Object.hasOwn(value, '_index')) && docLookupKeys.some(key => Object.hasOwn(value, key))) {
    // Except a $shortcut in a forced expression, a terms lookup in the lookups
    // index, which sensors can search anyway. Its other keys are still checked.
    if (value.index !== `${prefix}lookups` || Object.hasOwn(value, '_index')) { return true; }
  }
  return Object.keys(value).some(key => forbiddenSearchKeys.has(key) || hasForbiddenSearchKey(value[key]));
}

function validateSearchBody (req) {
  if (!req._body) { return true; }
  try {
    return !hasForbiddenSearchKey(parseDocBody(req));
  } catch (e) {
    return false;
  }
}

// The configured host, else the hostname pinned from the sensor's first stats doc
function knownHost (sensor) {
  return sensor.host ?? sensor.pinnedHost;
}

// Another esProxy may have pinned the sensor since this one started, so a missing pin
// is looked up from its stats doc (a get by id is realtime) before trusting a new one
async function sensorHost (sensor) {
  const host = knownHost(sensor);
  if (host !== undefined) { return host; }
  sensor.pinLookup ??= lookupPinnedHost(sensor).finally(() => { delete sensor.pinLookup; });
  return sensor.pinLookup;
}

async function lookupPinnedHost (sensor) {
  const { statusCode, body } = await esRequestJson('GET', `/${prefix}stats/_doc/${encodeURIComponent(sensor.node)}?_source=hostname`);
  if (statusCode === 404) { return undefined; }
  if (statusCode !== 200) { throw new Error(`status ${statusCode}`); }
  // A stats doc that exists without a hostname isn't a missing pin, fail closed
  if (!ArkimeUtil.isString(body?._source?.hostname)) {
    if (!sensor.loggedNoHostname) {
      sensor.loggedNoHostname = true;
      console.log(`ERROR - stats doc for sensor ${sensor.node} has no hostname, set 'host' in esproxy-sensors or delete the doc`);
    }
    throw new Error('stats doc without hostname');
  }
  sensor.pinnedHost = body._source.hostname;
  console.log(`Pinning sensor ${sensor.node} to hostname %s`, ArkimeUtil.sanitizeStr(sensor.pinnedHost));
  return sensor.pinnedHost;
}

// The nodes of the sensors on this sensor's host, which is all a sensor viewer handles:
// the central viewer sends it hunts and pcap requests by the session's node. Without a
// stats doc yet a sensor has no host, so only its own node. Only sensors that never
// sent a stats doc are looked up here, in one mget, the rest are pinned.
async function hostNodes (sensor, sessions = false) {
  const host = await sensorHost(sensor);
  if (host === undefined) {
    // A viewer whose node name never sends stats must set host in esproxy-sensors.
    // Capture searches files before its first stats doc, so only warn for sessions.
    if (sessions && !sensor.loggedNoHost) {
      sensor.loggedNoHost = true;
      console.log(`WARNING - sensor ${sensor.node} has no stats doc or 'host' in esproxy-sensors, it only sees its own node's sessions`);
    }
    return [sensor.node];
  }
  const others = Object.values(sensors).filter(other => other !== sensor);
  // Another sensor's stats doc without a hostname only leaves that sensor out
  await pinHostsFromStats(others.filter(other => knownHost(other) === undefined)).catch(() => {});
  return [sensor.node, ...others.filter(other => knownHost(other) === host).map(other => other.node)];
}

// Pin sensors from the hostnames in their stats docs, a mget is realtime
async function pinHostsFromStats (unpinned) {
  if (unpinned.length === 0) { return; }
  const { statusCode, body } = await esRequestJson('POST', `/${prefix}stats/_mget?_source=hostname`, { ids: unpinned.map(sensor => sensor.node) });
  if (statusCode !== 200 || !Array.isArray(body?.docs)) { return; }
  pinFromStatsDocs(body.docs);
}

function pinFromStatsDocs (docs) {
  for (const doc of docs) {
    if (doc.found && ArkimeUtil.isString(doc._source?.hostname) && Object.hasOwn(sensors, doc._id)) {
      sensors[doc._id].pinnedHost = doc._source.hostname;
      console.log(`Pinning sensor ${doc._id} to hostname %s`, ArkimeUtil.sanitizeStr(doc._source.hostname));
    }
  }
}

// Viewers use the stats hostname to decide which nodes are on their host, so
// a sensor can't claim another one. Without a host set the first hostname seen sticks.
async function validateStatsDoc (req) {
  try {
    const json = parseDocBody(req);
    if (typeof json !== 'object' || json === null || !ArkimeUtil.isString(json.hostname)) { return false; }
    const host = await sensorHost(req.sensor);
    // No stats doc yet, this one sets the hostname. Nothing is pinned here since the
    // write can still fail, the next request pins from the doc es has (a get is realtime)
    // which also keeps several esProxy in agreement.
    if (host === undefined) {
      console.log(`First stats doc for sensor ${req.sensor.node} hostname %s`, ArkimeUtil.sanitizeStr(json.hostname));
      return true;
    }
    return json.hostname === host;
  } catch (e) {
    return false;
  }
}

// Pin sensors without a host to the hostname already in their stats doc, so a
// restart doesn't let the next stats doc pick a new one
async function loadPinnedHosts () {
  const ids = Object.keys(sensors).filter(sensor => sensors[sensor].host === undefined);
  if (ids.length === 0) { return; }

  // A bad url or credentials won't fix themselves, exit instead of never listening
  const fatal = (msg) => {
    console.log(`ERROR - loading stats hostnames to pin esproxy-sensors, ${msg}`);
    process.exit(1);
  };
  if (!ArkimeUtil.isString(elasticsearch) || !URL.canParse(elasticsearch)) { fatal('invalid elasticsearch url'); }

  while (true) {
    let res;
    try {
      res = await esRequestJson('POST', `/${prefix}stats/_mget?_source=hostname`, { ids });
    } catch (err) {
      // es not up yet or not reachable
      console.log('ERROR - loading stats hostnames to pin esproxy-sensors, retrying', ArkimeUtil.sanitizeStr(err?.message ?? String(err)));
      await new Promise(resolve => setTimeout(resolve, 5000));
      continue;
    }
    const { statusCode, body } = res;
    // No stats index yet means no stats docs to pin from
    if (statusCode === 404) { return; }
    if (statusCode === 200 && Array.isArray(body?.docs)) {
      pinFromStatsDocs(body.docs);
      return;
    }
    if (statusCode < 500 && statusCode !== 429) { fatal(`status ${statusCode}${body === undefined ? ' with a non JSON response' : ''}`); }
    console.log(`ERROR - loading stats hostnames to pin esproxy-sensors, status ${statusCode}, retrying`);
    await new Promise(resolve => setTimeout(resolve, 5000));
  }
}

// The doc body has to describe the file in the path, the viewer expiring files
// trusts node to decide which host's disk the file is on. Capture only sends a kekId,
// the kek itself has to come from the viewer's config.
function validateFilesDoc (req) {
  try {
    const json = parseDocBody(req);
    const num = req.esPath.slice(`/${prefix}files/_doc/${req.sensor.node}-`.length);
    return typeof json === 'object' && json !== null && json.node === req.sensor.node && json.num === parseInt(num, 10) &&
      !Object.hasOwn(json, 'kek');
  } catch (e) {
    return false;
  }
}

// Viewers key dstats by nodeName, so it must be the sensor's own
function validateDstatsDoc (req) {
  try {
    const json = parseDocBody(req);
    return typeof json === 'object' && json !== null && json.nodeName === req.sensor.node;
  } catch (e) {
    return false;
  }
}

// Partial doc update only, and it can't move the file to another node or change
// the path, location or lock that viewers trust when reading and expiring the file, or set a kek
function validateFilesUpdate (req) {
  try {
    const json = parseDocBody(req);
    return Object.keys(json).length === 1 && typeof json.doc === 'object' && json.doc !== null &&
      (json.doc.node === undefined || json.doc.node === req.sensor.node) &&
      !['name', 'indexFilename', 'locked', 'scheme', 'extra', 'kek'].some(key => Object.hasOwn(json.doc, key));
  } catch (e) {
    return false;
  }
}

const detectionDocKeys = new Set(['@timestamp', 'event', 'rule', 'vulnerability', 'threat', 'message', 'source', 'destination', 'network', 'observer', 'arkime', 'seen', 'triage']);
const isPlainObject = (v) => typeof v === 'object' && v !== null && !Array.isArray(v);

// The index merges "a.b" with {a:{b}}, so a dotted key would get past the checks on the nested one.
// Evidence isn't indexed, so its keys can be anything.
function hasDottedKey (obj, path) {
  if (Array.isArray(obj)) { return obj.some(v => hasDottedKey(v, path)); }
  if (!isPlainObject(obj) || path === 'arkime.evidence') { return false; }
  return Object.entries(obj).some(([k, v]) => k.includes('.') || hasDottedKey(v, path ? `${path}.${k}` : k));
}

// The viewer's db client refuses to read a doc with these anywhere in it, evidence too
function hasProtoKey (obj) {
  if (typeof obj !== 'object' || obj === null) { return false; }
  if (Object.hasOwn(obj, '__proto__')) { return true; }
  if (Object.hasOwn(obj, 'constructor') && typeof obj.constructor === 'object' && obj.constructor !== null && Object.hasOwn(obj.constructor, 'prototype')) { return true; }
  return Object.values(obj).some(hasProtoKey);
}

// The UTC form capture writes, that the db and Date.parse read the same, the notifier's cursor is from it
const detectionCreatedRe = /^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}(\.\d{1,3})?Z$/;

// A new detection record from the sensor itself, created only so it can't replace another's.
// Capture sets triage to new and the viewer owns it after that. Only the fields capture writes,
// typed the way the viewer reads them.
function detectionDocOk (json, node, id) {
  const seen = json?.seen;
  return isPlainObject(json) && Object.keys(json).every(k => detectionDocKeys.has(k)) && !hasDottedKey(json, '') && !hasProtoKey(json) &&
    json.observer?.name === node && json.arkime?.node === node && json.event?.id === id &&
    isPlainObject(json.triage) && Object.keys(json.triage).length === 1 && json.triage.status === 'new' &&
    typeof json['@timestamp'] === 'string' && Number.isFinite(Date.parse(json['@timestamp'])) &&
    typeof json.event.created === 'string' && detectionCreatedRe.test(json.event.created) && Number.isFinite(Date.parse(json.event.created)) &&
    [1, 2, 3, 4].includes(json.event.severity) &&
    isPlainObject(seen) && ['first', 'last', 'count', 'updated'].every(k => Number.isSafeInteger(seen[k]) && seen[k] >= 0) &&
    (json.network === undefined || (isPlainObject(json.network) && Object.values(json.network).every(v => typeof v === 'string')));
}

function validateDetectionDoc (req, match) {
  try {
    const json = parseDocBody(req);
    if (!detectionDocOk(json, req.sensor.node, match[3])) {
      return false;
    }
    req.esPath = `/${prefix}detections_v1-${match[1]}/_create/${match[3]}`;
    req.body = Buffer.from(JSON.stringify(json));
    delete req.headers['content-encoding'];
    return true;
  } catch (e) {
    return false;
  }
}

// Capture only updates when and how often a record was seen, on records it raised
function detectionSeenUpdateOk (json) {
  const seen = json?.doc?.seen;
  return isPlainObject(json) && Object.keys(json).length === 1 && isPlainObject(json.doc) && Object.keys(json.doc).length === 1 &&
    isPlainObject(seen) &&
    Object.entries(seen).every(([k, v]) => ['first', 'last', 'count', 'updated'].includes(k) && Number.isSafeInteger(v) && v >= 0);
}

async function ownsDetection (node, week, id) {
  const key = `${node}\t${id}`;
  if (ownDetections.get(key)) { return true; }
  const { statusCode, body } = await esRequestJson('GET', `/${prefix}detections_v1-${week}/_doc/${id}?_source=observer.name`);
  if (statusCode !== 200 || body?._source?.observer?.name !== node) { return false; }
  ownDetections.set(key, true);
  return true;
}

async function validateDetectionUpdate (req, match) {
  let json;
  try {
    json = parseDocBody(req);
  } catch (e) {
    return false;
  }
  return detectionSeenUpdateOk(json) && await ownsDetection(req.sensor.node, match[1], match[3]);
}

// Drops the bulk's seen updates of records the sensor didn't create. A record still missing
// is only its own when this bulk creates it, a create of another's id fails on the conflict.
async function checkDetectionUpdates (node, updates, creates) {
  const unknown = [...new Map(updates.filter(u => !ownDetections.get(`${node}\t${u.id}`)).map(u => [u.id, u])).values()];
  const owner = new Map();
  if (unknown.length > 0) {
    try {
      const { statusCode, body } = await esRequestJson('POST', '/_mget', {
        docs: unknown.map(u => ({ _index: `${prefix}detections_v1-${u.week}`, _id: u.id, _source: ['observer.name'] }))
      });
      if (statusCode === 200 && Array.isArray(body?.docs)) {
        for (const doc of body.docs) {
          if (typeof doc?._id !== 'string') { continue; }
          owner.set(doc._id, doc.found ? doc._source?.observer?.name ?? null : undefined);
        }
      }
    } catch (err) {}
  }
  for (const update of updates) {
    if (ownDetections.get(`${node}\t${update.id}`)) { continue; }
    const ownerName = owner.get(update.id);
    if (ownerName === node) {
      ownDetections.set(`${node}\t${update.id}`, true);
    } else if (!(owner.has(update.id) && ownerName === undefined && creates.has(update.id))) {
      update.dropped = true;
      console.log(`Bulk dropping update of a detection the sensor didn't create node: ${node}`, ArkimeUtil.sanitizeStr(update.id));
    }
  }
}

// A detection index or update command in a bulk, its index's week starts the id
function bulkDetection (op) {
  const week = typeof op._index === 'string' ? op._index.match(detectionsIndexRe)?.[1] : undefined;
  if (!week) { return undefined; }
  if (typeof op._id !== 'string' || op._id.match(/^(\d\dw\d\d)-[A-Za-z0-9_-]{22}$/)?.[1] !== week) { throw new Error('Bad detection _id'); }
  return { week, id: op._id };
}

// Post requests
// Express 4 doesn't catch a rejected async handler, and an unhandled rejection
// would exit esProxy for every sensor
app.post('*', saveBody, (req, res) => {
  handlePost(req, res).catch(err => {
    console.log('POST error', ArkimeUtil.sanitizeStr(err?.message ?? String(err)));
    if (!res.headersSent) { res.status(500).send('Internal proxy error'); }
  });
});

// The sensor viewer's startup "no users" check. Drop the body, a query would let
// a sensor count users matching guesses about their secrets.
function dropUsersCountBody (req) {
  req.body = {};
  req._body = false;
  delete req.headers['content-encoding'];
  return true;
}

async function handlePost (req, res) {
  const path = req.esPath;

  // These may look up a sensor's pinned host or existing fields in es
  const statsOk = path === `/${prefix}stats/_doc/${req.sensor.node}` && await validateStatsDoc(req);
  const filesSearchOk = path === `/${prefix}files/_search` && await validateFilesSearch(req);
  const bulkOk = path.startsWith('/_bulk') && await validateBulk(req);
  const sessionsSearchOk = isSessionsIndicesPath(path, '_search', true) && await validateSessionsSearch(req);
  const updateOk = isSessionsDocPath(path, '_update') && await validateUpdate(req);
  const detection = path.match(detectionsDocRe);
  const detectionUpdateOk = detection?.[2] === '_update' && await validateDetectionUpdate(req, detection);

  // Empty IFs since those are allowed requests and will run code at end
  if (postExact[path] && validateSearchBody(req)) {
  } else if (path === `/${prefix}users/_count` && dropUsersCountBody(req)) {
  } else if (path === `/${prefix}sequence/_doc/fn-${req.sensor.node}`) {
  } else if (statsOk) {
  } else if (isOwnDstatsDoc(path, req.sensor.node) && validateDstatsDoc(req)) {
  } else if (isOwnFilesDoc(path, req.sensor.node) && validateFilesDoc(req)) {
  } else if (isOwnFilesDoc(path, req.sensor.node, '_update') && validateFilesUpdate(req)) {
  } else if (bulkOk) {
  } else if (filesSearchOk) {
  } else if (sessionsSearchOk) {
  } else if (historyDocRe.test(path) && validateHistoryDoc(req)) {
  } else if (detection?.[2] === '_doc' && validateDetectionDoc(req, detection)) {
  } else if (detectionUpdateOk) {
  } else if (updateOk) {
    console.log(`UPDATE : ${req.sensor.node} path:>%s<:`, ArkimeUtil.sanitizeStr(path));
    if (Config.debug) {
      console.log(req.body.toString('utf8'));
    }
  } else {
    console.log(`POST failed node: ${req.sensor.node} path:>%s<:`, ArkimeUtil.sanitizeStr(path));
    if (Config.debug && Buffer.isBuffer(req.body)) {
      console.log(req.body.toString('utf8'));
    }
    return res.status(400).send('Not authorized for API');
  }
  if (req.bulkEmpty) {
    return res.send({ took: 0, errors: false, items: [] });
  }
  doProxy(req, res).catch(e => {
    console.log('Proxy error', e);
    res.status(500).send('Internal proxy error');
  });
}

// Delete requests
app.delete('*', (req, res) => {
  const path = req.esPath;

  // Empty IFs since those are allowed requests and will run code at end
  if (isOwnFilesDoc(path, req.sensor.node)) {
  } else {
    console.log(`DELETE failed node: ${req.sensor.node} path:>%s<:`, ArkimeUtil.sanitizeStr(path));
    return res.status(400).send('Not authorized for API');
  }
  doProxy(req, res).catch(e => {
    console.log('Proxy error', e);
    res.status(500).send('Internal proxy error');
  });
});

// Put requests
app.put('*', (req, res) => {
  const path = req.esPath;

  // Empty IFs since those are allowed requests and will run code at end
  if (putExact[path]) {
  } else {
    console.log(`PUT failed node: ${req.sensor.node} path:>%s<:`, ArkimeUtil.sanitizeStr(path));
    return res.status(400).send('Not authorized for API');
  }
  doProxy(req, res).catch(e => {
    console.log('Proxy error', e);
    res.status(500).send('Internal proxy error');
  });
});

// Replace the default express error handler
app.use(ArkimeUtil.expressErrorHandler);

// ============================================================================
// MAIN
// ===========================================================================
let httpAgent;
let httpsAgent;

async function main () {
  await Config.initialize();

  httpAgent = new http.Agent({ keepAlive: true, keepAliveMsecs: 5000, maxSockets: 100 });
  httpsAgent = new https.Agent(Object.assign({ keepAlive: true, keepAliveMsecs: 5000, maxSockets: 100 }, esSSLOptions));

  if (sigV4Credentials) {
    await sigV4Credentials.initialize();
  }
  if (sigV4CredentialsTee) {
    await sigV4CredentialsTee.initialize();
  }
  if (sessionsTees.length) {
    // each on its own, one that can't be written yet doesn't stop the others; one that couldn't be opened at all
    // already stopped esProxy
    await Promise.all(sessionsTees.map(sessionsTee => sessionsTee.check().catch((err) => {
      console.log(`ERROR - ${sessionsTee.name}: its [tee] sessionsDbUrl can't be written, for ClickHouse run db/ch.pl init for it`, err.message);
    })));
    // the tee's queue and its db's buffer are written before exiting
    let closing = false;
    for (const signal of ['SIGTERM', 'SIGINT']) {
      process.on(signal, async () => {
        if (closing) { return; }
        closing = true;
        shuttingDown = true;
        console.log(`${signal}, writing the tee's sessions before exiting`);
        await Promise.all(sessionsTees.map(sessionsTee => sessionsTee.close().catch(err => console.log(`${sessionsTee.name}: closing failed`, ArkimeUtil.sanitizeLine(err.message)))));
        process.exit(0);
      });
    }
  }

  // Before listening, otherwise a stats doc could beat the pin
  await loadPinnedHosts();
  const unpinned = Object.values(sensors).filter(sensor => knownHost(sensor) === undefined);
  if (unpinned.length > 0) {
    console.log(`WARNING - ${unpinned.length} esproxy-sensors have no 'host' and no stats doc yet, their first stats doc will set the hostname viewers trust for them and whose sessions they can read through esProxy. Set 'host' to choose it instead.`);
  }

  ArkimeUtil.createHttpServer(app, Config.get('esProxyHost'), Config.get('esProxyPort', '7200'));
}

main();
