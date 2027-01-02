/******************************************************************************/
/* viewer.js  -- The main arkime app
 *
 * Copyright 2012-2016 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const MIN_DB_VERSION = 86;

// ============================================================================
// MODULES
// ============================================================================
const Config = require('./config.js');
const express = require('express');
const fs = require('fs');
const async = require('async');
const Pcap = require('./pcap.js');
const Db = require('./db.js');
const version = require('../common/version');
const http = require('http');
const https = require('https');
const onHeaders = require('on-headers');
const helmet = require('helmet');
const uuid = require('uuid').v4;
const path = require('path');
const dayMs = 60000 * 60 * 24;
const User = require('../common/user');
const Auth = require('../common/auth');
const ArkimeUtil = require('../common/arkimeUtil');
const ArkimeConfig = require('../common/arkimeConfig');
const Locales = require('../common/locales');

// express app
const app = express();

// ============================================================================
// CONFIG & APP SETUP
// ============================================================================

// app.configure
const favicon = require('serve-favicon');
const bodyParser = require('body-parser');
const multer = require('multer');
const compression = require('compression');

// internal app deps
const internals = require('./internals');
internals.initialize(app);
const schemes = require('./schemes');
const ViewerUtils = require('./viewerUtils');
const BuildQuery = require('./buildQuery');
const PacketPortal = require('./packetPortal');
const PortalUsers = require('./portalUsers');
const Notifier = require('../common/notifier');
const ViewAPIs = require('./apiViews');
const ShareableAPIs = require('./apiShareables');
const SystemDashboards = require('./systemDashboards');
const CronAPIs = require('./apiCrons');
const FeatherprintAPIs = require('./apiFeatherprint');
const SessionAPIs = require('./apiSessions');
const ConnectionAPIs = require('./apiConnections');
const StatsAPIs = require('./apiStats');
const HuntAPIs = require('./apiHunts');
const DetectionAPIs = require('./apiDetections');
const UserAPIs = require('./apiUsers');
const HistoryAPIs = require('./apiHistory');
const ShortcutAPIs = require('./apiShortcuts');
const MiscAPIs = require('./apiMisc');
const MultiesAPIs = require('./apiMulties');
const Banner = require('../common/banner');
const ViewConfig = require('../common/viewConfig');
const MCPServer = require('../common/mcpServer');
const MCPViewerAPIs = require('./apiMcp');
const SafePug = require('./safePug');
const FieldI18n = require('./fieldI18n');
const pug = require('pug');

// registers a get and a post
app.getpost = (route, mw, func) => { app.get(route, mw, func); app.post(route, mw, func); };
app.deletepost = (route, mw, func) => { app.delete(route, mw, func); app.post(route, mw, func); };
app.enable('jsonp callback');
app.set('views', path.join(__dirname, '/views'));
app.set('view engine', 'pug');

// before the body is read, see gate
app.use(MultiesAPIs.gate);
app.use(PacketPortal.usersMiddleware);
app.use(ArkimeUtil.jsonParser);
// must sit right after the parser so a bad /mcp body is a JSON-RPC parse error
app.use(MCPServer.parseErrorMiddleware());
app.use(bodyParser.urlencoded({ limit: '5mb', extended: true }));

app.use(compression());

// Explicit sigint handler for running under docker
// See https://github.com/nodejs/node/issues/4182
// A sessions db that buffers writes (arkstore) gets up to 5 seconds to write them
process.on('SIGINT', function () {
  Promise.race([Db.close(), new Promise(resolve => setTimeout(resolve, 5000))]).catch(() => {}).finally(() => process.exit(0));
});

// set once config is loaded; drives both the CSP connect-src and the
// constants handed to the client
let updateCheck = { mode: 'off', url: '', origin: undefined };

// define csp headers
const cspDirectives = {
  defaultSrc: ["'self'"],
  // need unsafe-inline for jquery flot (https://github.com/flot/flot/issues/1574, https://github.com/flot/flot/issues/828)
  styleSrc: ["'self'", "'unsafe-inline'"],
  // need unsafe-eval for vue full build: https://vuejs.org/api/application#app-config-compileroptions
  scriptSrc: ["'self'", "'unsafe-eval'", (req, res) => `'nonce-${res.locals.nonce}'`],
  objectSrc: ["'none'"],
  imgSrc: ["'self'", 'data:']
  // connectSrc is only added when an update check origin is configured, see
  // below. Without it connect-src falls back to default-src 'self', so 'off'
  // means the browser can't reach the update host at all
};
let cspMiddleware = helmet.contentSecurityPolicy({ directives: cspDirectives });
const cspHeader = (process.env.NODE_ENV === 'development')
  ? (_req, _res, next) => { next(); }
  : (req, res, next) => cspMiddleware(req, res, next);
const cyberchefCspHeader = helmet.contentSecurityPolicy({
  directives: {
    defaultSrc: ["'self'"],
    styleSrc: ["'self'", "'unsafe-inline'"],
    scriptSrc: ["'self'", "'unsafe-eval'", "'unsafe-inline'"],
    objectSrc: ["'self'", 'data:'],
    workerSrc: ["'self'", 'blob:'],
    frameSrc: ["'self'"],
    imgSrc: ["'self'", 'data:']
  }
});

const securityApp = express.Router();
app.use(securityApp);
ArkimeConfig.loaded(() => {
  updateCheck = ArkimeUtil.updateCheckConfig(Config.get);
  if (updateCheck.origin) {
    cspDirectives.connectSrc = ["'self'", updateCheck.origin];
    cspMiddleware = helmet.contentSecurityPolicy({ directives: cspDirectives });
  }

  // app security options -------------------------------------------------------
  const iframeOption = Config.get('iframe', 'deny');
  switch (iframeOption) {
  case 'allow':
    break;
  case 'sameorigin':
  case 'deny':
    securityApp.use(helmet.frameguard({ action: iframeOption }));
    break;
  default:
    securityApp.use(helmet.frameguard({
      action: 'allow-from',
      domain: iframeOption
    }));
    break;
  }

  securityApp.use(helmet.hidePoweredBy());
  securityApp.use(helmet.xssFilter());
  if (Config.getBool('hstsHeader', false) && Config.isHTTPS()) {
    securityApp.use(helmet.hsts({
      maxAge: 31536000,
      includeSubDomains: true
    }));
  }

  // calculate nonce
  securityApp.use((req, res, next) => {
    res.locals.nonce = Buffer.from(uuid()).toString('base64');
    next();
  });
});

ArkimeUtil.logger(app);

// appwide middleware ---------------------------------------------------------
app.use((req, res, next) => {
  res.serverError = ArkimeUtil.serverError;

  req.url = req.url.replace(Config.basePath(), '/');
  return next();
});

// A sessions db that can stop a search does when the client goes away
app.use(Db.abortOnClose);

// Don't allow cluster if not multiviewer except for the /api/session.*/send calls
app.use((req, res, next) => {
  if (!internals.multiES) {
    if (req.query.cluster !== undefined) {
      delete req.query.cluster;
    }
    if (req.body?.cluster !== undefined) {
      delete req.body.cluster;
    }
  }
  return next();
});

// client static files --------------------------------------------------------
app.use(favicon(path.join(__dirname, '/public/favicon.ico')));
// using fallthrough: false because there is no 404 endpoint (client router
// handles 404s) and sending index.html is confusing
// Material Design Icons -- icon library across all four apps.
app.use('/mdi-font', express.static(
  path.join(__dirname, '/../node_modules/@mdi/font'),
  { maxAge: dayMs, fallthrough: false }
), ArkimeUtil.missingResource);
// PRODUCTION BUNDLE (created by vite) - includes bundled js, css, & assets!
app.use('/assets', express.static(
  path.join(__dirname, 'vueapp/dist/assets'),
  { maxAge: dayMs, fallthrough: true }
));
app.use(['/assets', '/logos'], express.static(
  path.join(__dirname, '../assets'),
  { maxAge: dayMs, fallthrough: false }
), ArkimeUtil.missingResource);
app.use('/public', express.static(
  path.join(__dirname, '/public'),
  { maxAge: dayMs, fallthrough: false }
), ArkimeUtil.missingResource);

// regression test methods, before auth checks --------------------------------
if (ArkimeConfig.regressionTests) {
  // Override default lastUsed min write interval for tests
  User.lastUsedMinInterval = 1000;

  app.get('/regressionTests/makeToken', async (req, res, next) => {
    req.user = {
      userId: req.query.arkimeRegressionUser ?? 'anonymous'
    };
    await Auth.cookieReady();
    setCookie(req, res);
    return res.end();
  });

  // node names with a currently live inbound packet portal
  app.get('/regressionTests/packetPortal', (req, res) => {
    return res.send(PacketPortal.connectedNodes());
  });

  // make a node-to-node request to :node (over its packet portal when it is one)
  // and report whether it succeeded
  app.get('/regressionTests/packetPortalRequest/:node', (req, res) => {
    ViewerUtils.makeRequest(req.params.node, '/health', { userId: 'regressionTests' }, (err) => {
      return res.send({ success: !err, error: err ? '' + err : undefined });
    });
  });

  // send a request over :node's packet portal with NO s2s auth and report the
  // status, to check the far end rejects it even for a no-auth route
  app.get('/regressionTests/packetPortalNoAuth/:node', (req, res) => {
    const session = PacketPortal.get(req.params.node);
    if (!session) { return res.send({ status: 0, error: 'no portal' }); }

    const preq = http.request('http://arkime-portal.invalid/health', {
      method: 'GET',
      agent: PacketPortal.agent,
      packetPortalSession: session,
      timeout: 10000
    }, (pres) => {
      pres.resume();
      return res.send({ status: pres.statusCode });
    });
    preq.on('timeout', () => preq.destroy(new Error('timeout')));
    preq.on('error', (err) => res.send({ status: 0, error: '' + err }));
    preq.end();
  });

  // make a node-to-node request carrying a query string to an s2s only route
  // and report what the far end said. The s2s token is bound to the path the
  // remote sees in req.url, query string included, so a signature covering only
  // the pathname is rejected there.
  app.get('/regressionTests/makeRequestQuery/:node', (req, res) => {
    const s2sPath = `/api/hunt/${req.params.node}/nosuchhunt/remote/nosuchsession?foo=bar`;
    ViewerUtils.makeRequest(req.params.node, s2sPath, { userId: 'anonymous' }, (err, response) => {
      return res.send({ error: err ? '' + err : undefined, response: response ?? '' });
    });
  });

  // the exact body expiry's files search sends, so esProxy.t can check its validator
  app.get('/regressionTests/expireQuery', (req, res) => {
    res.send(Db.filesSearchBody(buildExpireQuery(`${req.query.nodes}`.split(','), `${req.query.dirs}`.split(','))));
  });

  app.post('/regressionTests/shutdown', async function (req, res) {
    await Db.close().catch(() => {});
    process.exit(0);
  });
  app.post('/regressionTests/detectionsForward', async function (req, res) {
    await DetectionAPIs.forwardNow();
    res.send('{}');
  });
  app.post('/regressionTests/flushCache', async function (req, res) {
    User.flushCache();
    Db.flushCache();
    await setFieldLocals();
    res.send('{}');
  });
  app.get('/regressionTests/processCronQueries', async function (req, res) {
    internals.cronTimeout = 0;
    await Db.refresh();
    // A run already going may have read the queries before the test saved its own, and would make this one a no-op
    while (CronAPIs.isCronRunning()) {
      await new Promise(resolve => setTimeout(resolve, 100));
    }
    CronAPIs.processCronQueries();
    setTimeout(async function checkCronFinished () {
      if (CronAPIs.isCronRunning()) {
        setTimeout(checkCronFinished, 50);
      } else {
        await Db.refresh();
        res.send('{}');
      }
    }, 50);
  });
  // Make sure all jobs have run and return
  app.get('/regressionTests/processHuntJobs', async function (req, res) {
    await Db.flush();
    await Db.refresh();
    HuntAPIs.processHuntJobs();

    async function checkHuntFinished () {
      if (HuntAPIs.isHuntJobRunning()) {
        setTimeout(checkHuntFinished, 50);
      } else {
        const active = await Db.countHunts({ status: { $in: ['running', 'queued'] } });
        if (active > 0) {
          HuntAPIs.processHuntJobs();
          await Db.refresh();
          setTimeout(checkHuntFinished, 50);
        } else {
          await Db.refresh();
          res.send('{}');
        }
      }
    }

    setTimeout(checkHuntFinished, 50);
  });
  app.get('/regressionTests/deleteAllUsers', User.apiDeleteAllUsers);
  app.get('/regressionTests/deleteAllNotifiers', Notifier.apiDeleteAllNotifiers);
  app.get('/regressionTests/deleteAllViews', async (req, res) => {
    await Db.deleteAllViews();
    res.send('{}');
  });
  app.get('/regressionTests/createInternalShortcut', async (req, res) => {
    res.send({ id: await ShortcutAPIs.createInternalShortcut() ?? null });
  });
  app.get('/regressionTests/deleteAllShortcuts', async (req, res) => {
    await Db.deleteAllShortcuts();
    res.send('{}');
  });
  app.get('/regressionTests/deleteAllShareables', async (req, res) => {
    await Db.deleteAllShareables();
    res.send('{}');
  });
  // The stats a malicious cluster could send a parliament polling it
  app.get('/regressionTests/hostileCluster/api/parliament', (req, res) => {
    const big = (c) => c.repeat(40000);
    res.send({
      data: [{ nodeName: big('n'), currentTime: 1, deltaPacketsPerSec: big('0'), freeSpaceP: big('0'), freeSpaceM: big('2') }],
      esNodes: [{ nodeName: big('e'), roles: ['data'], freeSpaceP: big('0'), freeSpaceM: big('3') }]
    });
  });
  app.get('/regressionTests/deleteAllHistory', async (req, res) => {
    await Db.deleteAllHistory();
    res.send('{}');
  });
  // Change a periodic query the way older versions or other tooling could have saved it
  app.post('/regressionTests/updateQuery/:id', async (req, res) => {
    const updated = await Db.updateQuery(req.params.id, req.body);
    res.send({ result: updated ? 'updated' : 'not_found' });
  });
  // capture's collections in whatever the cluster db is, so tests don't need to know
  const clusterDbRoute = (fn) => async (req, res) => {
    const coll = Db.clusterCollection(req.params.coll);
    if (!coll) { return res.status(404).send({ error: 'unknown collection' }); }
    try {
      res.send(await fn(coll, req));
    } catch (err) {
      res.status(500).send({ error: err.message });
    }
  };
  // { where, sort, size } => { total, data: [{ id, doc }] }
  app.post('/regressionTests/clusterDb/:coll/find', clusterDbRoute((coll, req) => {
    return coll.find({ where: req.body.where, sort: req.body.sort, size: req.body.size ?? 10000 });
  }));
  // [{ id, doc }]
  app.post('/regressionTests/clusterDb/:coll/put', clusterDbRoute(async (coll, req) => {
    // One refresh at the end, a refresh for each doc makes many slow
    await Promise.all(req.body.map(({ id, doc }) => coll.put(id, doc, { refresh: false })));
    await coll.refresh();
    if (req.params.coll === 'fields') { await setFieldLocals(); }
    return { count: req.body.length };
  }));
  // { where }
  app.post('/regressionTests/clusterDb/:coll/deleteWhere', clusterDbRoute(async (coll, req) => {
    if (!req.body.where) { throw new Error('missing where'); }
    return { deleted: await coll.deleteWhere(req.body.where) };
  }));
  app.delete('/regressionTests/clusterDb/:coll/:id', clusterDbRoute(async (coll, req) => {
    return { deleted: await coll.delete(req.params.id) };
  }));
  // A session as it is stored in whatever the sessions db is, like an ES doc get answers it
  const storedSession = async (id) => {
    const result = await Db.searchSessions(Db.sid2Index(id), { query: { ids: { values: [Db.sid2Id(id)] } }, _source: true, size: 1 }, { arkime_unflatten: false });
    return result.hits?.hits?.[0];
  };
  app.get('/regressionTests/session/:id', async (req, res) => {
    try {
      const hit = await storedSession(req.params.id);
      res.send(hit ? { found: true, _id: hit._id, _source: hit._source } : { found: false });
    } catch (err) {
      res.send({ found: false, error: err.message ?? String(err) });
    }
  });
  app.delete('/regressionTests/session/:id', async (req, res) => {
    try {
      const hit = await storedSession(req.params.id);
      if (hit) { await Db.deleteDocument(hit._index, hit._id, { refresh: true }); }
      res.send({ deleted: !!hit });
    } catch (err) {
      res.send({ deleted: false, error: err.message ?? String(err) });
    }
  });
  app.get('/regressionTests/getUser/:user', (req, res) => {
    User.getUser(req.params.user, (err, user) => {
      // Shallow copy
      const cuser = Object.assign({}, user);
      res.send(cuser);
    });
  });
  app.get('/regressionTests/processFeatherprints', async (req, res) => {
    await Db.flush();
    await Db.refresh();
    try {
      const replayFrom = req.query.replayFrom === undefined ? undefined : parseInt(req.query.replayFrom, 10);
      const result = await FeatherprintAPIs.processAll({ replayFrom: Number.isNaN(replayFrom) ? undefined : replayFrom });
      await Db.refresh();
      res.send(result);
    } catch (e) {
      res.status(500).send({ error: e?.message || String(e) });
    }
  });
}

// load balancer test - no auth ----------------------------------------------
app.use(['/_ns_/nstest.html', '/health'], function (req, res) {
  res.end();
});

// parliament apis - no auth --------------------------------------------------
app.get(
  ['/api/parliament', '/parliament.json'],
  [ArkimeUtil.noCacheJson],
  StatsAPIs.getParliament
);

// stats apis - no auth -------------------------------------------------------
app.use(['/api/esstats', '/api/esindices', '/api/estasks', '/api/esadmin', '/api/esshards', '/api/esrecovery', '/esstats.json'], (req, res, next) => {
  // cancelwith cancels a user's own search, which a non ES sessions db that can does itself
  if (internals.hasEs || (Db.cancelsSearches() && /^\/[^/]+\/cancelwith$/.test(req.path))) { return next(); }
  return res.serverError(404, 'No OpenSearch/Elasticsearch is configured', 'api.viewer.noEsConfigured');
});

app.get( // es health endpoint, the health of the other dbs without OpenSearch/Elasticsearch
  ['/api/eshealth', '/eshealth.json'],
  [ArkimeUtil.noCacheJson],
  StatsAPIs.getESHealth
);

// pre-auth plugin router - plugins may register unauthenticated /plugin/* routes
const prePluginRouter = express.Router();
app.use('/plugin', prePluginRouter);

// mcp endpoint ---------------------------------------------------------------
// Mounted before Auth.app() on purpose: MCP does its own bearer auth so that a
// failure answers 401 + WWW-Authenticate. Auth.doAuth answers 403 and, in the
// session based modes, redirects - and MCP clients don't follow redirects.
// mcpEnabled is checked per request, not here: the config isn't loaded yet at
// require time, main() only awaits Config.initialize() much later.
MCPViewerAPIs.initialize({
  middleware: { logAction, expToField, getSettingUserCache, sanitizeViewName, checkHeaderToken },
  apis: { SessionAPIs, StatsAPIs, MiscAPIs, ConnectionAPIs, ViewAPIs, HuntAPIs, ShortcutAPIs, HistoryAPIs }
});

app.use('/mcp', MCPServer.router({
  serviceName: 'arkime-viewer',
  version: version.version,
  serviceRole: 'arkimeUser',
  tools: MCPViewerAPIs.tools,
  enabled: () => ArkimeConfig.getBool('mcpEnabled', false),
  webUrl: Config.arkimeWebURL
}));

// multies endpoint -----------------------------------------------------------
// Before Auth.app() on purpose: multies isn't a user, MultiesAPIs.gate only lets its own s2s token through
app.post(['/api/multies/ping', '/api/multies/:db(sessions|cluster)/:op'], [ArkimeUtil.noCacheJson], MultiesAPIs.answer);

// the navbar's detections dot polls this, which isn't the user using Arkime
app.use('/api/detections/latest', (req, res, next) => User.withoutLastUsed(next));

// password, testing, or anonymous mode setup ---------------------------------
Auth.app(app);

// check for arkimeUser
app.use(async (req, res, next) => {
  // For receiveSession there is no user (so no role check can be done) AND must be s2s,
  // in anonymous mode too or anyone could push sessions and pcap.
  // req.path is what express routes on, req.url may be absolute-form or have backslashes
  if (req.path.match(/^\/receiveSession/i) || req.path.match(/^\/api\/sessions\/receive/i)) {
    if (req.headers['x-arkime-auth'] === undefined) {
      return res.status(401).send('receive session only allowed s2s');
    }
    try {
      let s2sObj;
      if (Config.get('s2sRegressionTests')) {
        s2sObj = JSON.parse(req.headers['x-arkime-auth']);
      } else {
        s2sObj = Auth.auth2obj(req.headers['x-arkime-auth']);
      }
      // A decryptable token is not enough: when a request is session-authenticated
      // the s2s passport strategy is bypassed, so this gate is the only s2s check.
      // Fully validate the token here too, not just that it decrypts/parses.
      if (Auth.validateS2SObj(s2sObj, req)) {
        return res.status(401).send('receive session only allowed s2s');
      }
      return next();
    } catch (e) {
      return res.status(401).send('receive session only allowed s2s');
    }
  }

  if (Auth.isAnonymousMode()) {
    return next();
  }

  if (!req.user.hasRole('arkimeUser')) {
    req.user.logRoleFailure('arkimeUser');
    return res.status(403).send(Locales.translate(req, 'api.users.needRole', { role: 'arkimeUser' }));
  }
  next();
});

ArkimeConfig.loaded(() => {
  if (ArkimeConfig.regressionTests) {
    console.log('WARNING - Option --regressionTests was used, do NOT use in production, for testing only');
  }
});

// ============================================================================
// UTILITY
// ============================================================================
function parseCustomView (input) {
  return {
    require: input.match(/require:([^;]+)/)?.[1]?.trim(),
    title: input.match(/title:([^;]+)/)?.[1]?.trim(),
    fields: input.match(/fields:([^;]+)/)?.[1]
  };
}

// Used by [custom-views]. Only an array index goes into the pug source, the
// title, require path and fields are render data, so a view definition can't supply pug.
// Returns an error string if the view is invalid.
function addCustomView (found, customViews, key, view) {
  if (!ArkimeUtil.isString(view.require) || !/^\w+(\.\w+)*$/.test(view.require)) {
    return 'missing or invalid require section';
  }
  const fields = ArkimeUtil.isString(view.fields) ? view.fields.split(',').map(f => f.trim()).filter(f => f) : view.fields;
  if (!Array.isArray(fields)) {
    return 'missing fields section';
  }

  // Field docs are sensor-writable, so field info is render data too
  const fieldsMap = Config.getFieldsMap();
  const viewFields = [];
  for (const field of fields) {
    const info = ArkimeUtil.isString(field) ? fieldsMap[field] : undefined;
    if (!info || !ArkimeUtil.isString(info.dbField)) {
      continue;
    }
    const dbPath = info.dbField.split('.');
    const dbField = dbPath.pop();
    viewFields.push({
      path: dbPath,
      field: dbField,
      title: String(info.friendlyName ?? field),
      expr: field
    });
  }

  const cv = `customViews[${customViews.length}]`;
  customViews.push({
    title: ArkimeUtil.isString(view.title) && view.title ? view.title : key,
    require: view.require.split('.'),
    fields: viewFields
  });

  found[key] = `  if (${cv}.require.reduce((o, p) => (o && Object.hasOwn(o, p)) ? o[p] : undefined, session))\n` +
               `    div.sessionDetailMeta.bold #{${cv}.title}\n` +
               '    dl.sessionDetailMeta\n' +
               `      +customViewFields(session, ${cv}.fields)\n\n`;
  return undefined;
}

// Indent a view into the session detail template and put its sections in cards.
// Done one view at a time, and before SafePug checks it, so this can't change what was checked.
function sessionDetailCard (view) {
  let spaces;
  let state = 0;
  return view.replaceAll(/^/mg, '  ').split('\n').map((line) => {
    // Ignore lines that are just spaces
    if (line.match(/^\s*$/)) {
      return '';
    }

    if (state === 0) {
      // +sectionTitle is the same title in the page's language (views/mixins.pug)
      if (line.includes('div.sessionDetailMeta.bold') || /^\s*\+sectionTitle\(/.test(line)) {
        // Save current indent level, so we can look for line without it
        spaces = ' '.repeat(line.search(/\S/));
        state = 1;
        return spaces + 'div.session-detail-card\n  ' + line;
      } else {
        return line;
      }
    } else {
      if (!line.startsWith(spaces) && !line.includes('dl.sessionDetailMeta')) {
        state = 0;
        return line;
      } else {
        return '  ' + line;
      }
    }
  }).join('\n')
    .replace(/div.sessionDetailMeta.bold/g, 'h4.session-card-title')
    .replace(/dl.sessionDetailMeta/g, 'dl');
}

function createSessionDetail () {
  const found = Object.create(null);
  let dirs = [];

  dirs = dirs.concat(Config.getArray('pluginsDir', `${version.config_prefix}/plugins`));
  dirs = dirs.concat(Config.getArray('parsersDir', `${version.config_prefix}/parsers`));

  for (const dir of dirs) {
    try {
      const files = fs.readdirSync(dir);
      // sort().reverse() so in this dir pug is processed before jade
      for (const file of files.sort().reverse()) {
        const sfile = file.replace(/\.(pug|jade)/, '');
        if (found[sfile]) {
          continue;
        }
        if (file.match(/\.detail\.jade$/i)) {
          found[sfile] = fs.readFileSync(dir + '/' + file, 'utf8').replace(/^/mg, '  ') + '\n';
        } else if (file.match(/\.detail\.pug$/i)) {
          found[sfile] = '  include ' + dir + '/' + file + '\n';
        }
      }
    } catch (e) {
      if (e.code !== 'ENOENT') {
        console.log('ERROR - loading plugin detail views', e);
      }
    }
  }

  const customViews = [];
  for (const key of Config.keys('custom-views') || []) {
    const err = addCustomView(found, customViews, key, parseCustomView(Config.sectionGet('custom-views', key)));
    if (err) {
      console.log(`custom-view ${key} ${err}`);
      process.exit(1);
    }
  }

  // Views from plugins (WISE) come from another server, so only allow safe pug, and
  // compile each by itself so one that throws while rendering only loses its own card
  const pluginViews = [];
  const makers = internals.pluginEmitter.listeners('makeSessionDetail');
  async.each(makers, function (cb, nextCb) {
    cb(function (err, items) {
      for (const k of Object.keys(items ?? {})) {
        if (!ArkimeUtil.isString(items[k])) {
          continue;
        }
        const card = sessionDetailCard(items[k].replace(/^/mg, '  ') + '\n');
        // An indented first line would nest under the include before it
        let verr = /^\s*[ \t]\S/.test(items[k]) ? 'first line is indented' : SafePug.checkView(card);
        let render;
        if (!verr) {
          try {
            render = pug.compile('include views/mixins.pug\n' + card.replace(/^ {4}/mg, ''), {
              filename: 'sessionDetail',
              basedir: '/',
              compileDebug: !internals.isProduction
            });
          } catch (e) {
            verr = e.message.split('\n').pop();
          }
        }
        if (verr) {
          console.log(`WARNING - view ${k} isn't allowed pug (${verr}), ignoring`);
          continue;
        }
        found[k] = { pluginView: pluginViews.length };
        pluginViews.push(render);
      }
      return nextCb();
    });
  }, function () {
    // Swap in with sessionDetailNew so the template and its data always match
    internals.customViews = customViews;
    internals.pluginViews = pluginViews;
    // Replaces the previous BVN structure (b-card-group(columns) > b-card).
    // .session-detail-cards uses CSS columns (column-count) for the masonry
    // layout, with each .session-detail-card child rendering as a bordered
    // card via styles in viewer/vueapp/src/components/sessions/SessionDetail.vue.
    // The action bar (link/download/tags/etc.) is now the client-side
    // SessionActions.vue component, fed by the `actions` object the
    // /detail endpoint returns alongside this html.
    let detail = 'include views/mixins.pug\n' +
                 'div.session-detail(sessionid=session.id,hidepackets=hidePackets)\n' +
                 '  div.session-detail-cards\n' +
                 '    div.session-detail-card\n' +
                 '      include views/sessionDetail\n' +
                 '    if (session.detection)\n' +
                 '      div.session-detail-card\n' +
                 '        include views/sessionDetections\n';
    for (const k of Object.keys(found).sort()) {
      if (ArkimeUtil.isString(found[k])) {
        detail += sessionDetailCard(found[k]) + '\n';
      } else {
        detail += `    | !{pluginViewsHtml[${found[k].pluginView}]}\n`;
      }
    }
    // pug caches the compiled template by filename in production
    if (detail !== internals.sessionDetailNew) {
      delete pug.cache.sessionDetail;
    }
    internals.sessionDetailNew = detail;
  });
}

function createActions (configKey, emitter, internalsKey) {
  const mrc = Config.configMap(configKey);
  for (const key in mrc) {
    if (mrc[key].fields) {
      mrc[key].fields = mrc[key].fields.split(',');
    }
    if (mrc[key].users) {
      const users = {};
      for (const item of mrc[key].users.split(',')) {
        users[item] = 1;
      }
      mrc[key].users = users;
    }
  }

  const makers = internals.pluginEmitter.listeners(emitter);
  async.each(makers, function (cb, nextCb) {
    cb(function (err, items) {
      for (const k in items) {
        mrc[k] = items[k];
        if (mrc[k].fields && !Array.isArray(mrc[k].fields)) {
          mrc[k].fields = mrc[k].fields.split(',');
        }
      }
      return nextCb();
    });
  }, function () {
    internals[internalsKey] = mrc;
  });
}

// ============================================================================
// API MIDDLEWARE
// ============================================================================
// security/access middleware -------------------------------------------------
async function checkProxyRequest (req, res, next) {
  if (await ViewerUtils.isLocalView(req.params.nodeName)) {
    return next();
  } else {
    return ViewerUtils.proxyRequest(req, res);
  }
}

function setCookie (req, res, next) {
  const cookieOptions = {
    path: Config.basePath(),
    sameSite: 'Strict',
    overwrite: true
  };

  if (Config.isHTTPS()) {
    cookieOptions.secure = true;
  }

  res.cookie( // send cookie for basic, non admin functions
    'ARKIME-COOKIE',
    Auth.obj2cookie({
      date: Date.now(),
      pid: process.pid,
      userId: req.user.userId
    }, 'ARKIME-COOKIE'),
    cookieOptions
  );

  if (next) {
    return next();
  }
}

function checkCookieToken (req, res, next) {
  if (!req.headers['x-arkime-cookie']) {
    return res.serverError(500, 'Missing token', 'api.viewer.missingToken');
  }

  const cookie = req.headers['x-arkime-cookie'];
  try {
    req.token = Auth.cookie2obj(cookie, 'ARKIME-COOKIE');
  } catch (err) { // a page from before an upgrade or a salt change
    return res.serverError(500, 'Timeout - Please try reloading page and repeating the action', 'api.viewer.sessionTimeout');
  }
  const diff = Math.abs(Date.now() - req.token.date);
  if (diff > 2400000 || /* req.token.pid !== process.pid || */
      req.token.userId !== req.user.userId) {
    console.trace('bad token', req.token, diff, req.token.userId, req.user.userId);
    return res.serverError(500, 'Timeout - Please try reloading page and repeating the action', 'api.viewer.sessionTimeout');
  }

  return next();
}

// use for node-to-node only APIs, which no browser should ever reach.
// A session authenticated request skips the s2s passport strategy entirely
// (Auth.doAuth returns early on isAuthenticated), so merely having an
// x-arkime-auth header proves nothing - it must be validated here.
function checkS2SToken (req, res, next) {
  const { error } = Auth.parseS2SRequest(req);
  if (error) {
    console.log('ERROR - s2s only api', ArkimeUtil.sanitizeStr(req.url), error);
    return res.status(401).send('Only allowed s2s');
  }
  return next();
}

// use for APIs that can be used from places other than just the UI
function checkHeaderToken (req, res, next) {
  // if there's a cookie or referer, or another site sent it, check for token
  if (req.headers.cookie || req.headers.referer || !Auth.isSameSiteRequest(req)) {
    return checkCookieToken(req, res, next);
  } else { // if there's no cookie, just continue so the API still works
    return next();
  }
}

async function checkHuntAccess (req, res, next) {
  if (req.user.hasRole('arkimeAdmin')) {
    // an admin can do anything to any hunt
    return next();
  } else {
    try {
      const hunt = await Db.getHunt(req.params.id);

      if (!hunt) { throw new Error('Hunt not found'); }

      if (hunt.userId === req.user.userId) {
        return next();
      }

      return res.serverError(403, `You cannot change another user's hunt unless you have admin privileges`, 'api.viewer.cannotChangeHunt');
    } catch (err) {
      console.log('ERROR - fetching hunt to check access', err);
      return res.serverError(500, 'Error checking hunt access', 'api.viewer.checkHuntAccessError');
    }
  }
}

// dbAdmin (and superAdmin, which includes it) may administer the database
function checkDbAdmin (req, res, next) {
  if (req.user.hasRole('dbAdmin')) {
    return next();
  }
  console.log(`Permission denied to ${req.user.userId} while requesting resource: ${req._parsedUrl.pathname}, using role dbAdmin`);
  return res.serverError(403, 'You do not have permission to access this resource', 'api.viewer.noPermission');
}

// log middleware -------------------------------------------------------------
// History keyword fields are strict, a non-string or a value over the es term limit
// makes es reject the whole row, so coerce and cap them (8192 chars is < 32766 utf8 bytes)
function historyKeyword (value) {
  if (value === undefined) { return undefined; }
  const str = ArkimeUtil.isString(value, 0) ? value : JSON.stringify(value);
  return str.length > 8192 ? str.slice(0, 8192) : str;
}

// The most of a request body kept in its history row, rows are loaded many at a time
const MAX_HISTORY_BODY = 16 * 1024;
function historyBody (body) {
  const kept = {};
  let left = MAX_HISTORY_BODY;
  for (const key in body) {
    let value = body[key];
    const size = key.length + (JSON.stringify(value)?.length ?? 0);
    if (size > left) {
      // Show the start of a long string like ids, the other types can't be cut
      left -= key.length;
      if (left <= 0) { break; }
      value = ArkimeUtil.isString(value) ? value.slice(0, left) + '...' : 'Too large to save';
      left = 0;
    } else {
      left -= size;
    }
    kept[key] = value;
    if (left <= 0) { break; }
  }
  return kept;
}

// esProxy's validateHistoryDoc requires userId, api, method and a numeric timestamp
// avoid: more body and query keys to leave out of the history row, like a notifier's secret fields
function logAction (uiPage, avoid) {
  return (req, res, next) => {
    const log = {
      timestamp: Math.floor(Date.now() / 1000),
      method: req.method,
      userId: req.user.userId,
      api: historyKeyword(req._parsedUrl.pathname),
      expression: historyKeyword(req.query.expression),
      query: ''
    };

    const avoidProps = {
      password: true, newPassword: true, currentPassword: true, code: true, cancelId: true, dashboardPage: true
    };
    for (const key of avoid ?? []) { avoidProps[key] = true; }

    // parse query from req.query because query params might only be in body
    // and put into req.query by fillQueryFromBody, so you might not find them
    // in req._parsedUrl.query. need query for opening history item
    for (const item in req.query) {
      if (!avoidProps[item]) {
        log.query += `${item}=${req.query[item]}&`;
      }
    }
    log.query = historyKeyword(log.query.slice(0, -1));

    if (req.user.getExpression()) {
      log.forcedExpression = req.user.getExpression();
    }

    if (uiPage) { log.uiPage = uiPage; }

    // a dashboard's data call (its summary, spigraph, sessions, ...) sends the
    // dashboard page's own url query: the row is the dashboard's, and its query
    // is that page's, url encoded, so Open reopens the dashboard (the expression
    // stays the one the call ran, and the body still has the call's params)
    if (ArkimeUtil.isString(req.query.dashboardPage, 0)) {
      log.uiPage = 'arkime';
      log.query = historyKeyword(req.query.dashboardPage);
    }

    if (req.query.date && parseFloat(req.query.date) === -1) {
      log.range = log.timestamp;
    } else if (req.query.startTime !== undefined && req.query.stopTime !== undefined) {
      try {
        // resolve the times the same way the query does so date strings work
        const [startSec, stopSec] = BuildQuery.determineQueryTimes({ ...req.query });
        log.range = startSec === null ? log.timestamp : stopSec - startSec;
      } catch (err) {
        // bad times are not a reason to skip logging
      }
    }
    // range is mapped as an integer
    if (log.range !== undefined) {
      log.range = Math.max(-0x80000000, Math.min(log.range, 0x7fffffff));
    }

    // Views live in their own index now; resolve async and let finish() await it
    let viewPromise;
    if (ArkimeUtil.isString(req.query.view)) {
      viewPromise = (async () => {
        try {
          const roles = [...await req.user.getRoles()];
          const view = await Db.getViewByIdOrName(req.query.view, req.user.userId, roles);
          if (view) {
            log.view = {
              name: view.name,
              expression: historyKeyword(view.expression)
            };
          }
        } catch (err) {
          // Not finding the view is not a reason to skip logging
        }
      })();
    }

    // save the request body
    const bodyClone = {};

    for (const key in req.body) {
      if (req.body[key] && !avoidProps[key]) {
        bodyClone[key] = req.body[key];
      }
    }

    if (Object.keys(bodyClone).length > 0) {
      log.body = historyBody(bodyClone);
    }

    res.logCounts = (recordsReturned, recordsFiltered, recordsTotal) => {
      log.recordsTotal = recordsTotal;
      log.recordsReturned = recordsReturned;
      log.recordsFiltered = recordsFiltered;
    };

    req._arkimeStartTime = new Date();

    let finished = false;
    async function finish () {
      if (finished) { return; }
      finished = true;

      log.queryTime = new Date() - req._arkimeStartTime;

      if (req._arkimeESQuery) { log.esQuery = req._arkimeESQuery; }
      if (req._arkimeESQueryIndices) { log.esQueryIndices = req._arkimeESQueryIndices; }

      if (viewPromise) { await viewPromise; }

      // The cluster the handler used, a GET's body isn't looked at
      const cluster = req.query.cluster ?? (req.method === 'GET' ? undefined : req.body?.cluster);

      // Never let a request go unaudited. A cluster that isn't known can't save it so try them all, and then
      // at least who did what and when
      const attempts = [() => Db.historyIt(log, cluster)];
      if (cluster !== undefined) { attempts.push(() => Db.historyIt(log)); }
      attempts.push(() => Db.historyIt({ timestamp: log.timestamp, method: log.method, userId: log.userId, api: log.api, uiPage: log.uiPage }));
      for (const attempt of attempts) {
        try {
          return await attempt();
        } catch (err) {
          console.log('log history error', err);
        }
      }
    }

    // There is only a finish when the client got the whole response, one that left early may still have its
    // request run. Db.outsideRequest so its leaving doesn't stop the write.
    const logIt = () => Db.outsideRequest(finish);
    res.on('finish', logIt);
    res.on('close', logIt);
    if (res.destroyed || res.closed) { logIt(); }

    return next();
  };
}

// exp to field middleware ----------------------------------------------------
function expToField (req, res, next) {
  if (req.query.exp && !req.query.field) {
    const field = Config.getFieldsMap()[req.query.exp];
    if (field) {
      req.query.field = field.dbField;
    } else {
      req.query.field = req.query.exp;
    }
  }

  return next();
}

// response time middleware ---------------------------------------------------
// record the time it took from the request to start
// until the headers are set to send the response
function recordResponseTime (req, res, next) {
  onHeaders(res, () => {
    const now = process.hrtime();
    let ms = ((now[0] - req._startAt[0]) * 1000) + ((now[1] - req._startAt[1]) / 1000000);
    ms = Math.ceil(ms);
    res.setHeader('X-Arkime-Response-Time', ms);
  });

  next();
}

// query middleware -----------------------------------------------------------
// merge query and body objects into query parameters (duplicate params use body)
// to support both POST and GET requests for endpoints using this middleware
// POST sends req.body (and might have req.query too) and GET sends req.query
// all endpoints that use POST and GET (app.getpost) should look for req.query
function fillQueryFromBody (req, res, next) {
  if (req.method === 'POST') {
    const query = { // last object property overwrites the previous one
      ...req.query,
      ...req.body
    };
    req.query = query;
  }
  if (Config.debug > 1) {
    console.log('%s query: %s', ArkimeUtil.sanitizeStr(req.url), ArkimeUtil.sanitizeStr(req.query));
  }
  next();
}

// user middleware ------------------------------------------------------------
// express middleware to set req.settingUser to who to work on, depending if admin or not
// This returns the cached user
function getSettingUserCache (req, res, next) {
  // If no userId parameter, or userId is ourself then req.user already has our info
  if (!req.query.userId || req.query.userId === req.user.userId) {
    req.settingUser = req.user;
    return next();
  }

  // user is trying to get another user's settings without admin privilege, both
  // roles like Auth.getSettingUserDb
  if (!req.user.hasAllRole(['usersAdmin', 'arkimeAdmin'])) { return res.serverError(403, 'Need admin privileges', 'api.viewer.needAdminPrivileges'); }

  User.getUserCache(req.query.userId, (err, user) => {
    if (err || !user) {
      if (Auth.isAnonymousMode()) {
        req.settingUser = Object.assign(new User(), req.user);
        delete req.settingUser.found;
      } else {
        req.settingUser = null;
      }
      return next();
    }
    req.settingUser = user;
    return next();
  });
}

// view middleware ------------------------------------------------------------
// * remove the string, 'shared:', that is added to shared views with the same
//   name as a user's personal view in the endpoint '/user/views'
// * remove any special characters except ('-', '_', ':', and ' ')
// * map req.params.(key|name) to req.body.(key|name)
function sanitizeViewName (req, res, next) {
  if (req.params.name !== undefined) {
    req.body.name = req.params.name;
    delete req.params.name;
  }
  if (req.params.key !== undefined) {
    req.body.key = req.params.key;
    delete req.params.key;
  }
  if (typeof req.body.name === 'string') {
    req.body.name = req.body.name.replace(/(^(shared:)+)/g, '');
    req.body.name = ArkimeUtil.removeSpecialChars(req.body.name);
  }
  next();
}

// ============================================================================
// HELPERS
// ============================================================================
// app helpers ----------------------------------------------------------------
function setFieldLocals () {
  return ViewerUtils.loadFields()
    .then((result) => {
      internals.fieldsMap = result.fieldsMap;
      internals.fieldsArr = result.fieldsArr;
      createSessionDetail();
    });
}

function loadPlugins () {
  const api = {
    registerWriter: function (str, info) {
      internals.writers.set(str, info);
    },
    registerScheme: function (scheme, info) {
      schemes.set(scheme, info);
    },
    getDb: function () { return Db; },
    getPcap: function () { return Pcap; },
    getPrePluginRouter: function () { return prePluginRouter; },
    getPostPluginRouter: function () { return postPluginRouter; }
  };
  const plugins = Config.getArray('viewerPlugins', '');
  const dirs = Config.getArray('pluginsDir', `${version.config_prefix}/plugins`);
  for (const plugin of plugins) {
    const pluginTrimmed = plugin.trim();
    if (pluginTrimmed === '') {
      continue;
    }
    let found = false;
    for (const dir of dirs) {
      const dirTrimmed = dir.trim();
      if (found || dirTrimmed === '') {
        continue;
      }
      if (fs.existsSync(dirTrimmed + '/' + pluginTrimmed)) {
        found = true;
        const p = require(dirTrimmed + '/' + pluginTrimmed);
        p.init(Config, internals.pluginEmitter, api);
      }
    }
    if (!found) {
      console.log("WARNING - Couldn't find plugin", pluginTrimmed, 'in', dirs);
    }
  }
}

// session helpers ------------------------------------------------------------
function sendSessionWorker (options, cb) {
  let packetslen = 0;
  const packets = [];
  let packetshdr;
  let ps = [-1];
  let tags = [];

  if (!options.saveId) {
    return cb({ success: false, text: 'Missing saveId', i18n: 'api.sessions.missingSaveId' });
  }

  if (!options.cluster) {
    return cb({ success: false, text: 'Missing cluster', i18n: 'api.sessions.missingCluster' });
  }

  SessionAPIs.processSessionId(options.id, true, function (pcap, header) {
    packetshdr = header;
  }, function (pcap, packet, pcb, i) {
    packetslen += packet.length;
    packets[i] = packet;
    pcb(null);
  }, function (err, session) {
    // A packet that couldn't be read leaves a hole
    const goodPackets = packets.filter(Boolean);
    let buffer;
    if (err || !packetshdr) {
      console.log('WARNING - No PCAP only sending SPI data err:', err);
      buffer = Buffer.alloc(0);
      ps = [];
    } else {
      buffer = Buffer.alloc(packetshdr.length + packetslen);
      let pos = 0;
      packetshdr.copy(buffer);
      pos += packetshdr.length;
      for (const packet of goodPackets) {
        ps.push(pos);
        packet.copy(buffer, pos);
        pos += packet.length;
      }
    }
    if (!session) {
      console.log('no session', session, 'err', err, 'id', options.id);
      return cb();
    }
    session.id = options.id;
    session.packetPos = ps;
    delete session.fileId;

    if (ArkimeUtil.isString(options.tags)) {
      tags = options.tags.replace(/[^-a-zA-Z0-9_:,]/g, '').split(',');
      if (!session.tags) {
        session.tags = [];
      }
      session.tags = session.tags.concat(tags);
      session.tagsCnt = session.tags.length;
    }

    const remoteClusters = internals.remoteClusters;
    if (!remoteClusters) {
      console.log('ERROR - [remote-clusters] is not configured');
      return cb();
    }

    const sobj = remoteClusters[options.cluster];
    if (!sobj) {
      console.log('ERROR - [remote-clusters] does not contain %s', ArkimeUtil.sanitizeStr(options.cluster));
      return cb();
    }

    const receivePath = '/api/sessions/receive?saveId=' + options.saveId;
    const url = new URL(receivePath, sobj.url);
    const client = url.protocol === 'https:' ? https : http;
    const reqOptions = {
      method: 'POST',
      agent: client === http ? internals.httpAgent : internals.httpsAgent
    };

    Auth.addS2SAuth(reqOptions, options.user, options.nodeName, receivePath, sobj.serverSecret || sobj.passwordSecret);
    ViewerUtils.addCaTrust(reqOptions, options.nodeName);

    const sessionStr = JSON.stringify(session);
    const b = Buffer.alloc(12);
    b.writeUInt32BE(Buffer.byteLength(sessionStr), 0);
    b.writeUInt32BE(buffer.length, 8);

    function doRequest (retry) {
      let result = '';
      const preq = client.request(url, reqOptions, (pres) => {
        pres.on('data', (chunk) => {
          result += chunk;
        });
        pres.on('end', () => {
          try {
            result = JSON.parse(result);
          } catch (e) {
            console.log('ERROR - could not parse response from', url, result);
            return cb();
          }
          if (!result.success) {
            console.log('ERROR sending session ', result);
          }
          return cb();
        });
      });

      preq.on('error', (e) => {
        if (retry) {
          console.log('Retrying', url, e);
          doRequest(false);
        } else {
          console.log("ERROR - Couldn't connect to ", url, '\nerror=', e);
          return cb();
        }
      });

      preq.write(b);
      preq.write(sessionStr);
      preq.write(buffer);
      preq.end();
    }
    doRequest(true);
  }, undefined, 10);
}

internals.sendSessionQueue = async.queue(sendSessionWorker, 5);

// ============================================================================
// EXPIRING
// ============================================================================
// Index files come from sensors through esProxy, so only ever unlink one inside a pcapDir
function isInDirs (file, dirs) {
  if (!ArkimeUtil.isString(file)) { return false; }
  const resolved = path.resolve(file);
  for (const dir of dirs) {
    const base = path.resolve(dir);
    if (resolved.startsWith(base.endsWith(path.sep) ? base : base + path.sep)) { return true; }
  }
  return false;
}

// The oldest 500 files on a set of nodes in a set of directories, node must be the first condition for esProxy
function buildExpireQuery (nodes, dirs) {
  return {
    where: {
      node: { $in: nodes },
      $or: [...dirs].map(dir => ({ name: { $prefix: dir.endsWith('/') ? dir : dir + '/' } })),
      locked: { $ne: 1 }
    },
    fields: ['num', 'name', 'first', 'size', 'node', 'indexFilename'],
    size: 500,
    sort: { first: 'asc' }
  };
}

// Search the oldest 500 files on a set of nodes in a set of directories.
// If less than 10 items are returned we don't delete anything, otherwise
// ignore the 10 most recent files and delete files until we have enough free space.
// Doesn't support mounting sub directories in main directory, don't do it.
async function expireDevice (nodes, dirs, minFreeSpaceG) {
  if (Config.debug > 0) {
    console.log('EXPIRE - device', nodes, 'dirs', dirs, 'minFreeSpaceG', minFreeSpaceG);
  }
  const query = buildExpireQuery(nodes, dirs);

  if (Config.debug > 1) {
    console.log('EXPIRE - device query', JSON.stringify(query, null, 2));
  }

  try {
    let data;
    try {
      data = await Db.searchFiles(query);
    } catch (err) {
      // Always log, if expiry can't search files the disk fills up
      console.log('EXPIRE ERROR - searching files', err?.message ?? err);
      return;
    }

    if (Config.debug === 1) {
      console.log('EXPIRE - device results hits:', data.data.length);
    } else if (Config.debug > 1) {
      console.log('EXPIRE - device results', data.data.length, JSON.stringify(data, null, 2));
    }

    if (data.total <= 10) {
      console.log(`EXPIRE WARNING - not deleting any files since ${data.total} <= 10 minimum files per node. (Nodes: ${nodes} Directories: ${Array.from(dirs).join(',')}) Your disk(s) may fill!!! See https://arkime.com/faq#pcap-deletion`);
      return;
    }

    // Keep 10 most recent files by truncating array
    data.data.length -= 10;

    // The index file lives in the node's first pcapDir, which may be on another device
    const indexDirs = nodes.flatMap(node => Config.getFullArray(node, 'pcapDir', '/opt/arkime/raw'));

    for (const item of data.data) {
      const fields = item.doc;

      // The wildcard query matches strings, so a name can still climb out with ..
      // Drop the doc instead of skipping it so bogus docs can't fill the oldest 500 and stall expiry
      if (!isInDirs(fields.name, dirs)) {
        console.log('EXPIRE WARNING - not deleting file outside pcapDir', ArkimeUtil.sanitizeStr(fields.name));
        // Keep expiring the rest if the doc can't be removed, through esProxy only own docs can be
        try {
          await Db.deleteFileDoc(item.id);
        } catch (err) {
          console.log('EXPIRE ERROR - deleting files doc', ArkimeUtil.sanitizeStr(item.id), ArkimeUtil.sanitizeStr(err?.message ?? String(err)));
        }
        continue;
      }

      let freeG;
      try {
        const stat = fs.statfsSync(fields.name);
        freeG = stat.bsize / 1024.0 * stat.bavail / (1024.0 * 1024.0);
      } catch (e) {
        console.log('ERROR', e);
        // File doesn't exist, delete it
        freeG = minFreeSpaceG - 1;
      }
      if (freeG < minFreeSpaceG) {
        console.log('Deleting', item);
        if (fields.indexFilename && !isInDirs(fields.indexFilename, indexDirs)) {
          console.log('EXPIRE WARNING - not deleting index file outside pcapDir', ArkimeUtil.sanitizeStr(fields.indexFilename));
        } else if (fields.indexFilename) {
          fs.unlink(fields.indexFilename, (err) => {
            if (err) {
              console.log('EXPIRE - error deleting index file', fields.indexFilename, err);
            }
          });
        }
        await Db.deleteFile(fields.node, item.id, fields.name);
      } else {
        if (Config.debug > 0) {
          console.log('EXPIRE - device not deleting', freeG, minFreeSpaceG, fields.name);
        }
        break;
      }
    }
    return;
  } catch (err) {
    console.log('EXPIRE ERROR - device', ArkimeUtil.sanitizeStr(err?.message ?? String(err)));
    return;
  }
}

// Check a single device to see if we need to expire any files on it.
// A single device might have multiple nodes and multiple directories.
async function expireCheckDevice (nodes, stat) {
  let doit = false;
  let minFreeSpaceG = 0;

  for (const node of nodes) {
    let freeSpaceG = Config.getFull(node, 'freeSpaceG', '5%');
    if (freeSpaceG[freeSpaceG.length - 1] === '%') {
      freeSpaceG = parseFloat(freeSpaceG) * 0.01 * stat.bsize / 1024.0 * stat.blocks / (1024.0 * 1024.0);
    } else {
      freeSpaceG = parseFloat(freeSpaceG);
    }

    // minFreeSpaceG across all nodes on this device
    if (freeSpaceG > minFreeSpaceG) {
      minFreeSpaceG = freeSpaceG;
    }

    const freeG = stat.bsize / 1024.0 * stat.bavail / (1024.0 * 1024.0);
    if (Config.debug > 0) {
      console.log(`EXPIRE - check device node: ${node} free: ${freeG} freeSpaceG: ${freeSpaceG}`);
    }

    // Do we need to free space on this device
    if (freeG < freeSpaceG) {
      doit = true;
    }
  }

  if (doit) {
    await expireDevice(nodes, stat.dirs, minFreeSpaceG);
  }
}

// Build the list of devices and dirs on those devices to check for expiring files.
async function expireCheckAll () {
  const devToStat = {};

  // Find all the nodes running on this host
  const nodes = await Db.hostnameToNodeids(Config.hostName());
  // Current node name should always be checked too
  if (!nodes.includes(Config.nodeName())) {
    nodes.push(Config.nodeName());
  }

  // Find all the pcap dirs for local nodes
  for (const node of nodes) {
    const pcapDirs = Config.getFullArray(node, 'pcapDir', '/opt/arkime/raw');
    if (!pcapDirs) {
      console.log("EXPIRE ERROR - couldn't find pcapDir setting for node:", node);
      continue;
    }

    // Create a mapping from device id to stat information.
    // Add a dirs Set to each entry with all directories on that device
    for (let pcapDir of pcapDirs) {
      if (!pcapDir) {
        continue; // Skip empty elements.  Prevents errors when pcapDir has a trailing or double ;
      }
      pcapDir = pcapDir.trim();
      try {
        const fileStat = fs.statSync(pcapDir);
        if (!devToStat[fileStat.dev]) {
          const vfsStat = fs.statfsSync(pcapDir);
          vfsStat.dirs = new Set([pcapDir]);
          devToStat[fileStat.dev] = vfsStat;
        } else {
          devToStat[fileStat.dev].dirs.add(pcapDir);
        }
      } catch (err) {
        console.log('EXPIRE ERROR - couldn\'t stat pcapDir:', pcapDir, err);
      }
    }
  }

  // Now go through all the local devices and check them one at a time
  for (const key of Object.keys(devToStat)) {
    await expireCheckDevice(nodes, devToStat[key]);
  }
}

// ============================================================================
// REDIRECTS
// ============================================================================
// redirect to the user's start page (sessions by default) and conserve params
app.get(['/', '/app'], (req, res) => {
  const startPage = req.user?.settings?.startPage ?? internals.settingDefaults.startPage;
  let page = 'sessions';
  if (startPage === 'arkime') {
    page = 'arkime';
  } else if (startPage === 'detections' && !internals.disableDetectionsUI && req.user?.getPermission('hideDetections') !== true) {
    page = 'detections';
  }
  const question = req.url.indexOf('?');
  if (question === -1) {
    res.redirect(page);
  } else {
    res.redirect(page + req.url.substring(question));
  }
});

// redirect to help page (keeps #)
app.get('/about', User.checkPermissions(['webEnabled']), (req, res) => {
  res.redirect('help');
});

// ============================================================================
// APIS
// ============================================================================

// post-auth plugin router - plugins may register authenticated /plugin/* routes
const postPluginRouter = express.Router();
app.use('/plugin', postPluginRouter);

app.all([
  '/user/current',
  '/user/create',
  '/user/delete',
  '/user.css',
  '/user/list',
  '/user/password/change',
  '/user/settings',
  '/user/settings/update',
  '/user/columns',
  '/user/columns/create',
  '/user/columns/:name',
  '/user/columns/delete',
  '/user/spiview/fields',
  '/user/spiview/fields/create',
  '/user/spiview/fields/:name',
  '/user/spiview/fields/delete',
  '/user/:userId/acknowledgeMsg',
  '/user/update',
  '/state/:name',
  '/api/user/views',
  '/user/views',
  '/api/user/view',
  '/user/views/create',
  '/api/user/view/:id',
  '/user/views/delete',
  '/user/views/update',
  '/api/user/crons',
  '/user/cron',
  '/api/user/cron',
  '/user/cron/create',
  '/api/user/cron/:key',
  '/user/cron/delete',
  '/user/cron/update',
  '/notifierTypes',
  '/notifiers',
  '/notifiers/:id',
  '/notifiers/:id/test',
  '/history/list',
  '/history/list/:id',
  '/esindices/list',
  '/esindices/:index',
  '/esindices/:index/optimize',
  '/esindices/:index/close',
  '/esindices/:index/open',
  '/esindices/:index/shrink',
  '/estask/list',
  '/estask/cancel',
  '/estask/cancelById',
  '/estask/cancelAll',
  '/esadmin/list',
  '/esadmin/set',
  '/esadmin/reroute',
  '/esadmin/flush',
  '/esadmin/unflood',
  '/esadmin/clearcache',
  '/esshard/list',
  '/esshard/exclude/:type/:value',
  '/esshard/include/:type/:value',
  '/esrecovery/list',
  '/api/title',
  '/titleconfig',
  '/molochRightClick',
  '/file/list',
  '/api/:nodeName/:fileNum/filesize',
  '/:nodeName/:fileNum/filesize.json',
  '/fields',
  '/molochclusters',
  '/remoteclusters',
  '/clusters',
  '/reverseDNS.txt',
  '/lookups',
  '/lookups/:id',
  '/hunt/list',
  '/hunt/:id',
  '/hunt/:id/cancel',
  '/hunt/:id/pause',
  '/hunt/:id/play',
  '/hunt/:id/removefromsessions',
  '/hunt/:id/users',
  '/hunt/:id/users/:user',
  '/:nodeName/hunt/:huntId/remote/:sessionId',
  '/spigraphhierarchy',
  '/addTags',
  '/removeTags'
], (req, res) => {
  res.status(404).end('Old API');
});

// user apis ------------------------------------------------------------------
app.get( // current user endpoint
  ['/api/user'],
  [ArkimeUtil.noCacheJson, User.checkPermissions(['webEnabled'])],
  User.apiGetUser
);

app.post( // create user endpoint
  ['/api/user'],
  [ArkimeUtil.noCacheJson, logAction(), checkCookieToken, User.checkRole('usersAdmin')],
  User.apiCreateUser
);

app.delete( // user delete endpoint
  ['/api/user/:id'],
  [ArkimeUtil.noCacheJson, logAction(), checkCookieToken, User.checkRole('usersAdmin')],
  User.apiDeleteUser
);
// Custom-theme CSS endpoint removed -- custom themes are now first-class
// Vuetify themes registered client-side at boot time (see
// common/vueapp/themes/customTheme.js + viewer/vueapp/src/App.vue's
// applySavedTheme()), so no server-side stylus rendering is needed.

// Locale endpoints ----------------------------------------------------------
app.get( // get all locales endpoint - returns all locale files at once
  ['/api/locales'],
  [ArkimeUtil.noCacheJson, User.checkPermissions(['webEnabled'])],
  Locales.getLocales
);

app.post( // get users endpoint
  ['/api/users'],
  [ArkimeUtil.noCacheJson, recordResponseTime, logAction('users'), User.checkRole('usersAdmin')],
  User.apiGetUsers
);

app.post( // get users endpoint
  ['/api/users[./]csv'],
  [logAction('users.csv'), User.checkRole('usersAdmin')],
  User.apiGetUsersCSV
);

app.post( // (non-admin) list users (with role status for roleAssigners)
  '/api/users/min',
  [ArkimeUtil.noCacheJson, checkCookieToken, User.checkAssignableRole],
  User.apiGetUsersMin
);

app.post( // update user password endpoint
  ['/api/user/password'],
  [ArkimeUtil.noCacheJson, checkCookieToken, logAction(), Auth.getSettingUserDb],
  User.apiUpdateUserPassword
);

app.get( // get TOTP status endpoint
  ['/api/user/totp/status'],
  [ArkimeUtil.noCacheJson, Auth.getSettingUserDb, User.checkSettingUserAnyRole(['arkimeAdmin', 'cont3xtAdmin', 'wiseAdmin'])],
  User.apiGetTotpStatus
);

app.post( // setup TOTP endpoint - generates secret and QR URI
  ['/api/user/totp/setup'],
  [ArkimeUtil.noCacheJson, checkCookieToken, logAction(), Auth.getSettingUserDb, User.checkSettingUserAnyRole(['arkimeAdmin', 'cont3xtAdmin', 'wiseAdmin'])],
  User.apiSetupTotp
);

app.post( // confirm TOTP endpoint - verifies code and saves secret
  ['/api/user/totp/confirm'],
  [ArkimeUtil.noCacheJson, checkCookieToken, logAction(), Auth.getSettingUserDb, User.checkSettingUserAnyRole(['arkimeAdmin', 'cont3xtAdmin', 'wiseAdmin'])],
  User.apiConfirmTotp
);

app.post( // disable TOTP endpoint
  ['/api/user/totp/disable'],
  [ArkimeUtil.noCacheJson, checkCookieToken, logAction(), Auth.getSettingUserDb, User.checkSettingUserAnyRole(['arkimeAdmin', 'cont3xtAdmin', 'wiseAdmin'])],
  User.apiDisableTotp
);

app.get( // user settings endpoint
  ['/api/user/settings'],
  [ArkimeUtil.noCacheJson, recordResponseTime, Auth.getSettingUserDb, User.checkPermissions(['webEnabled']), setCookie],
  UserAPIs.getUserSettings
);

app.post( // update user settings endpoint
  ['/api/user/settings'],
  [ArkimeUtil.noCacheJson, checkCookieToken, logAction(), Auth.getSettingUserDb],
  UserAPIs.updateUserSettings
);

app.put( // acknowledge message endpoint
  ['/api/user/:userId/acknowledge'],
  [ArkimeUtil.noCacheJson, logAction(), checkCookieToken],
  UserAPIs.acknowledgeMsg
);

app.post( // update user endpoint
  ['/api/user/:id'],
  [ArkimeUtil.noCacheJson, logAction(), checkCookieToken, User.checkRole('usersAdmin')],
  User.apiUpdateUser
);

app.post( // assign or un-assign role from a user
  '/api/user/:id/assignment',
  [ArkimeUtil.noCacheJson, checkCookieToken, logAction(), User.checkAssignableRole],
  User.apiUpdateUserRole
);

app.get( // user state endpoint
  ['/api/user/state/:name'],
  [ArkimeUtil.noCacheJson, checkCookieToken, logAction()],
  UserAPIs.getUserState
);

app.post( // update/create user state endpoint
  ['/api/user/state/:name'],
  [ArkimeUtil.noCacheJson, checkCookieToken, logAction()],
  UserAPIs.updateUserState
);

app.get( // user page configuration endpoint
  '/api/user/config/:page',
  [ArkimeUtil.noCacheJson, checkCookieToken, getSettingUserCache],
  UserAPIs.getPageConfig
);

app.get( // user roles endpoint
  '/api/user/roles',
  [ArkimeUtil.noCacheJson, checkCookieToken],
  User.apiRoles
);

// view apis ------------------------------------------------------------------
app.get( // get views endpoint
  ['/api/views'],
  [ArkimeUtil.noCacheJson, getSettingUserCache],
  ViewAPIs.apiGetViews
);

app.post( // create view endpoint
  ['/api/view'],
  [ArkimeUtil.noCacheJson, checkCookieToken, logAction(), Auth.getSettingUserDb, sanitizeViewName],
  ViewAPIs.apiCreateView
);

app.delete( // delete view endpoint
  ['/api/view/:id'],
  [ArkimeUtil.noCacheJson, checkCookieToken, logAction(), Auth.getSettingUserDb, Auth.checkResourceAccess(Db.getView, 'user'), sanitizeViewName],
  ViewAPIs.apiDeleteView
);

app.put( // update view endpoint
  ['/api/view/:id'],
  [ArkimeUtil.noCacheJson, checkCookieToken, logAction(), Auth.getSettingUserDb, Auth.checkResourceAccess(Db.getView, 'user'), sanitizeViewName],
  ViewAPIs.apiUpdateView
);

// shareable apis ---------------------------------------------------------------
app.get( // list shareables endpoint
  ['/api/shareables'],
  [ArkimeUtil.noCacheJson, getSettingUserCache],
  ShareableAPIs.apiListShareables
);

app.post( // create shareable endpoint
  ['/api/shareable'],
  [ArkimeUtil.noCacheJson, checkCookieToken, logAction(), Auth.getSettingUserDb],
  ShareableAPIs.apiCreateShareable
);

app.get( // get shareable endpoint
  ['/api/shareable/:id'],
  [ArkimeUtil.noCacheJson, getSettingUserCache],
  ShareableAPIs.apiGetShareable
);

app.put( // update shareable endpoint
  ['/api/shareable/:id'],
  [ArkimeUtil.noCacheJson, checkCookieToken, logAction(), Auth.getSettingUserDb],
  ShareableAPIs.apiUpdateShareable
);

app.delete( // delete shareable endpoint
  ['/api/shareable/:id'],
  [ArkimeUtil.noCacheJson, checkCookieToken, logAction(), Auth.getSettingUserDb],
  ShareableAPIs.apiDeleteShareable
);

app.get( // list the system dashboards (the *.dashboard.json files in dashboardsDir)
  ['/api/dashboards/system'],
  [ArkimeUtil.noCacheJson],
  SystemDashboards.apiList
);

app.get( // the system dashboards with no sessions in a time range
  ['/api/dashboards/system/nodata'],
  [ArkimeUtil.noCacheJson, recordResponseTime],
  SystemDashboards.apiNoData
);

// cron apis ------------------------------------------------------------------
app.get( // get cron queries endpoint
  ['/api/crons'],
  [ArkimeUtil.noCacheJson, User.checkPermissions(['disableCron']), getSettingUserCache],
  CronAPIs.getCrons
);

app.post( // create cron query endpoint
  ['/api/cron'],
  [ArkimeUtil.noCacheJson, checkCookieToken, logAction(), User.checkPermissions(['disableCron']), Auth.getSettingUserDb],
  CronAPIs.createCron
);

app.delete( // delete cron endpoint
  ['/api/cron/:key'],
  [ArkimeUtil.noCacheJson, checkCookieToken, logAction(), User.checkPermissions(['disableCron']), Auth.getSettingUserDb, Auth.checkResourceAccess(Db.getQuery, 'creator')],
  CronAPIs.deleteCron
);

app.post( // update cron endpoint
  ['/api/cron/:key'],
  [ArkimeUtil.noCacheJson, checkCookieToken, logAction(), User.checkPermissions(['disableCron']), Auth.getSettingUserDb, Auth.checkResourceAccess(Db.getQuery, 'creator')],
  CronAPIs.updateCron
);

// detection apis -------------------------------------------------------------
async function checkDetections (req, res, next) {
  if (internals.disableDetectionsUI) { return res.serverError(404, 'Detections are turned off'); }
  if (await DetectionAPIs.dbGate(res)) { return; }
  return next();
}

app.get( // the newest detection at each severity, for the navbar dot
  ['/api/detections/latest'],
  [ArkimeUtil.noCacheJson, User.checkPermissions(['webEnabled', 'hideDetections'])],
  DetectionAPIs.apiLatest
);

app.get( // detections search endpoint
  ['/api/detections'],
  [checkDetections, ArkimeUtil.noCacheJson, recordResponseTime, logAction('detections'), User.checkPermissions(['webEnabled', 'hideDetections'])],
  DetectionAPIs.apiGetDetections
);

app.get( // detections by rule endpoint
  ['/api/detections/rules'],
  [checkDetections, ArkimeUtil.noCacheJson, recordResponseTime, logAction('detections'), User.checkPermissions(['webEnabled', 'hideDetections'])],
  DetectionAPIs.apiGetDetectionRules
);

app.get( // detections expression values endpoint
  ['/api/detections/values'],
  [checkDetections, ArkimeUtil.noCacheJson, recordResponseTime, User.checkPermissions(['webEnabled', 'hideDetections'])],
  DetectionAPIs.apiGetDetectionValues
);

app.get( // detection record endpoint
  ['/api/detection/:id'],
  [checkDetections, ArkimeUtil.noCacheJson, recordResponseTime, logAction(), User.checkPermissions(['webEnabled', 'hideDetections'])],
  DetectionAPIs.apiGetDetection
);

app.get( // can hunts and periodic queries raise detections endpoint
  ['/api/detections/raise'],
  [ArkimeUtil.noCacheJson, recordResponseTime, User.checkPermissions(['webEnabled'])],
  DetectionAPIs.apiRaiseInfo
);

app.post( // detections triage endpoint
  ['/api/detections/triage'],
  [checkDetections, ArkimeUtil.noCacheJson, checkCookieToken, logAction(), User.checkPermissions(['webEnabled', 'hideDetections'])],
  DetectionAPIs.apiTriage
);

// featherprint apis ----------------------------------------------------------
app.get( // featherprint device record endpoint
  ['/api/featherprint/ip/:ip'],
  [ArkimeUtil.noCacheJson, recordResponseTime, logAction(), User.checkPermissions(['hideFeatherprint'])],
  FeatherprintAPIs.apiGetIp
);

app.get( // featherprint device search endpoint
  ['/api/featherprint/search'],
  [ArkimeUtil.noCacheJson, recordResponseTime, logAction('featherprint'), User.checkPermissions(['hideFeatherprint'])],
  FeatherprintAPIs.apiSearch
);

app.get( // featherprint device history endpoint
  ['/api/featherprint/history/:ip'],
  [ArkimeUtil.noCacheJson, recordResponseTime, logAction(), User.checkPermissions(['hideFeatherprint'])],
  FeatherprintAPIs.apiGetHistory
);

app.get( // featherprint on-demand lookup endpoint
  ['/api/featherprint/lookup'],
  [ArkimeUtil.noCacheJson, recordResponseTime, logAction('featherprint/lookup'), User.checkPermissions(['hideFeatherprint'])],
  FeatherprintAPIs.apiLookup
);

app.get( // featherprint monitor state endpoint
  ['/api/featherprint/state'],
  [ArkimeUtil.noCacheJson, recordResponseTime, User.checkPermissions(['hideFeatherprint'])],
  FeatherprintAPIs.apiGetMonitorState
);

app.get( // featherprint resolved config endpoint
  ['/api/featherprint/config'],
  [ArkimeUtil.noCacheJson, User.checkRole('arkimeAdmin'), checkCookieToken],
  FeatherprintAPIs.apiGetConfig
);

app.post( // featherprint force tick endpoint
  ['/api/featherprint/tick'],
  [ArkimeUtil.noCacheJson, User.checkRole('arkimeAdmin'), checkCookieToken, logAction()],
  FeatherprintAPIs.apiRunTickNow
);

// notifier apis --------------------------------------------------------------
app.get( // notifier types endpoint
  ['/api/notifiertypes'],
  [ArkimeUtil.noCacheJson, User.checkRole('arkimeAdmin'), checkCookieToken],
  Notifier.apiGetNotifierTypes
);

app.get( // notifiers endpoint
  ['/api/notifiers'],
  [ArkimeUtil.noCacheJson, checkCookieToken],
  Notifier.apiGetNotifiers
);

app.post( // create notifier endpoint
  ['/api/notifier'],
  [ArkimeUtil.noCacheJson, logAction(undefined, ['fields']), Auth.getSettingUserDb, User.checkRole('arkimeAdmin'), checkCookieToken],
  Notifier.apiCreateNotifier
);

app.put( // update notifier endpoint
  ['/api/notifier/:id'],
  [ArkimeUtil.noCacheJson, logAction(undefined, ['fields']), Auth.getSettingUserDb, User.checkRole('arkimeAdmin'), checkCookieToken],
  Notifier.apiUpdateNotifier
);

app.delete( // delete notifier endpoint
  ['/api/notifier/:id'],
  [ArkimeUtil.noCacheJson, logAction(), Auth.getSettingUserDb, User.checkRole('arkimeAdmin'), checkCookieToken],
  Notifier.apiDeleteNotifier
);

app.post( // test notifier endpoint
  ['/api/notifier/:id/test'],
  [ArkimeUtil.noCacheJson, logAction(), getSettingUserCache, User.checkRole('arkimeAdmin'), checkCookieToken],
  Notifier.apiTestNotifier
);

// banner apis ----------------------------------------------------------------
app.get( // get banner endpoint
  ['/api/banner'],
  [ArkimeUtil.noCacheJson],
  Banner.apiGetBanner
);

app.put( // update banner endpoint (admin only)
  ['/api/banner'],
  [ArkimeUtil.noCacheJson, logAction(), User.checkRole('arkimeAdmin'), checkCookieToken],
  Banner.apiUpdateBanner
);

app.post( // sync banner to all apps endpoint (admin only)
  ['/api/banner/sync'],
  [ArkimeUtil.noCacheJson, logAction(), User.checkRole('arkimeAdmin'), checkCookieToken],
  Banner.apiSyncBanner
);

// Ask another node for its running config over s2s so an admin can diff it
// against this one. The far end redacts before it answers, so nothing secret
// travels between nodes for this.
function getRemoteConfig (req, res) {
  const node = req.params.nodeName;
  if (!ArkimeUtil.isString(node)) {
    return res.serverError(403, 'Missing node', 'api.viewer.missingNode');
  }

  ViewerUtils.makeRequest(node, '/api/viewconfig/remote', req.user, (err, response) => {
    if (err) {
      console.log('ERROR - %s %s', req.method, ArkimeUtil.sanitizeStr(req.url), err);
      return res.serverError(502, `Error fetching config from node ${ArkimeUtil.safeStr(node)}`, 'api.viewConfig.nodeFetchFailed', { node: ArkimeUtil.safeStr(node) });
    }

    let config;
    try {
      config = JSON.parse(response);
    } catch (e) {
      return res.serverError(502, `Bad config response from node ${ArkimeUtil.safeStr(node)}`, 'api.viewConfig.nodeBadResponse', { node: ArkimeUtil.safeStr(node) });
    }

    if (!config?.success) {
      if (config?.text) { return res.serverError(502, ArkimeUtil.safeStr(config.text)); }
      return res.serverError(502, `Node ${ArkimeUtil.safeStr(node)} did not return its config`, 'api.viewConfig.nodeNoConfig', { node: ArkimeUtil.safeStr(node) });
    }

    return res.json({ ...config, node });
  });
}

// view config apis -----------------------------------------------------------
app.post( // verify totp before showing any config
  ['/api/viewconfig/totp'],
  [ArkimeUtil.noCacheJson, logAction(), ViewConfig.checkAccess, checkCookieToken],
  ViewConfig.apiVerifyTotp
);

app.get( // running config endpoint (admin only)
  ['/api/viewconfig'],
  [ArkimeUtil.noCacheJson, logAction(), ViewConfig.checkAccess, ViewConfig.checkTotp, setCookie],
  ViewConfig.apiGetConfig
);

app.get( // another viewer's running config, for the config diff - s2s only
  ['/api/viewconfig/remote'],
  [ArkimeUtil.noCacheJson, checkS2SToken, ViewConfig.checkAccess],
  ViewConfig.apiGetConfig
);

app.get( // remote node running config endpoint (admin only)
  ['/api/viewconfig/node/:nodeName'],
  [ArkimeUtil.noCacheJson, logAction(), ViewConfig.checkAccess, ViewConfig.checkTotp, setCookie],
  getRemoteConfig
);

// history apis ---------------------------------------------------------------
app.get( // get histories endpoint
  ['/api/histories'],
  [ArkimeUtil.noCacheJson, recordResponseTime, setCookie],
  HistoryAPIs.getHistories
);

app.get( // history expression values endpoint
  ['/api/histories/values'],
  [ArkimeUtil.noCacheJson, recordResponseTime],
  HistoryAPIs.getHistoryValues
);

app.delete( // delete history endpoint
  ['/api/history/:id'],
  [ArkimeUtil.noCacheJson, checkCookieToken, User.checkRole('arkimeAdmin'), User.checkPermissions(['removeEnabled']), logAction()],
  HistoryAPIs.deleteHistory
);

// stats apis -----------------------------------------------------------------

app.get( // stats endpoint
  ['/api/stats', '/stats.json'],
  [ArkimeUtil.noCacheJson, recordResponseTime, User.checkPermissions(['hideStats']), setCookie],
  StatsAPIs.getStats
);

app.get( // detailed stats endpoint
  ['/api/dstats', '/dstats.json'],
  [ArkimeUtil.noCacheJson, User.checkPermissions(['hideStats'])],
  StatsAPIs.getDetailedStats
);

app.get( // OpenSearch/Elasticsearch stats endpoint
  ['/api/esstats', '/esstats.json'],
  [ArkimeUtil.noCacheJson, recordResponseTime, User.checkPermissions(['hideStats']), setCookie],
  StatsAPIs.getESStats
);

app.get( // OpenSearch/Elasticsearch indices endpoint
  ['/api/esindices'],
  [ArkimeUtil.noCacheJson, recordResponseTime, User.checkPermissions(['hideStats']), setCookie],
  StatsAPIs.getESIndices
);

app.delete( // delete OpenSearch/Elasticsearch index endpoint
  ['/api/esindices/:index'],
  [ArkimeUtil.noCacheJson, logAction(), checkCookieToken, checkDbAdmin, User.checkPermissions(['removeEnabled'])],
  StatsAPIs.deleteESIndex
);

app.post( // optimize OpenSearch/Elasticsearch index endpoint
  ['/api/esindices/:index/optimize'],
  [ArkimeUtil.noCacheJson, logAction(), checkCookieToken, checkDbAdmin],
  StatsAPIs.optimizeESIndex
);

app.post( // close OpenSearch/Elasticsearch index endpoint
  ['/api/esindices/:index/close'],
  [ArkimeUtil.noCacheJson, logAction(), checkCookieToken, checkDbAdmin],
  StatsAPIs.closeESIndex
);

app.post( // open OpenSearch/Elasticsearch index endpoint
  ['/api/esindices/:index/open'],
  [ArkimeUtil.noCacheJson, logAction(), checkCookieToken, checkDbAdmin],
  StatsAPIs.openESIndex
);

app.post( // shrink OpenSearch/Elasticsearch index endpoint
  ['/api/esindices/:index/shrink'],
  [ArkimeUtil.noCacheJson, logAction(), checkCookieToken, checkDbAdmin],
  StatsAPIs.shrinkESIndex
);

app.get( // OpenSearch/Elasticsearch tasks endpoint
  ['/api/estasks'],
  [ArkimeUtil.noCacheJson, recordResponseTime, User.checkPermissions(['hideStats']), setCookie],
  StatsAPIs.getESTasks
);

app.post( // cancel OpenSearch/Elasticsearch task endpoint
  ['/api/estasks/:id/cancel'],
  [ArkimeUtil.noCacheJson, logAction(), checkCookieToken, checkDbAdmin],
  StatsAPIs.cancelESTask
);

app.post( // cancel OpenSearch/Elasticsearch task by opaque id endpoint
  ['/api/estasks/:id/cancelwith'],
  // should not have admin check so users can use, each user is name spaced
  [ArkimeUtil.noCacheJson, logAction(), checkCookieToken, User.checkPermissions(['hideStats'])],
  StatsAPIs.cancelUserESTask
);

app.get( // non OpenSearch/Elasticsearch db running queries endpoint
  ['/api/db/:db/queries'],
  [ArkimeUtil.noCacheJson, recordResponseTime, User.checkPermissions(['hideStats']), setCookie],
  StatsAPIs.getDbQueries
);

app.post( // kill a non OpenSearch/Elasticsearch db query endpoint
  ['/api/db/:db/queries/:id/kill'],
  [ArkimeUtil.noCacheJson, logAction(), checkCookieToken, checkDbAdmin],
  StatsAPIs.killDbQuery
);

app.get( // non OpenSearch/Elasticsearch db stats endpoint
  ['/api/db/:db/stats'],
  [ArkimeUtil.noCacheJson, recordResponseTime, User.checkPermissions(['hideStats']), setCookie],
  StatsAPIs.getDbStats
);

app.get( // non OpenSearch/Elasticsearch db tables endpoint
  ['/api/db/:db/tables'],
  [ArkimeUtil.noCacheJson, recordResponseTime, User.checkPermissions(['hideStats']), setCookie],
  StatsAPIs.getDbTables
);

app.post( // non OpenSearch/Elasticsearch db table action endpoint
  ['/api/db/:db/tables/:id/:action'],
  [ArkimeUtil.noCacheJson, logAction(), checkCookieToken, checkDbAdmin],
  StatsAPIs.dbTableAction
);

app.delete( // drop a non OpenSearch/Elasticsearch db table or partition endpoint
  ['/api/db/:db/tables/:id'],
  [ArkimeUtil.noCacheJson, logAction(), checkCookieToken, checkDbAdmin, User.checkPermissions(['removeEnabled'])],
  StatsAPIs.dbTableAction
);

app.post( // cancel all OpenSearch/Elasticsearch tasks endpoint
  ['/api/estasks/cancelall'],
  [ArkimeUtil.noCacheJson, logAction(), checkCookieToken, checkDbAdmin],
  StatsAPIs.cancelAllESTasks
);

app.get( // OpenSearch/Elasticsearch admin settings endpoint
  ['/api/esadmin'],
  [ArkimeUtil.noCacheJson, recordResponseTime, checkDbAdmin, setCookie],
  StatsAPIs.getESAdminSettings
);

app.post( // set OpenSearch/Elasticsearch admin setting endpoint
  ['/api/esadmin/set'],
  [ArkimeUtil.noCacheJson, recordResponseTime, logAction(), checkDbAdmin, checkCookieToken],
  StatsAPIs.setESAdminSettings
);

app.post( // reroute OpenSearch/Elasticsearch admin endpoint
  ['/api/esadmin/reroute'],
  [ArkimeUtil.noCacheJson, recordResponseTime, logAction(), checkDbAdmin, checkCookieToken],
  StatsAPIs.rerouteES
);

app.post( // flush OpenSearch/Elasticsearch admin endpoint
  ['/api/esadmin/flush'],
  [ArkimeUtil.noCacheJson, recordResponseTime, logAction(), checkDbAdmin, checkCookieToken],
  StatsAPIs.flushES
);

app.post( // unflood OpenSearch/Elasticsearch admin endpoint
  ['/api/esadmin/unflood'],
  [ArkimeUtil.noCacheJson, recordResponseTime, logAction(), checkDbAdmin, checkCookieToken],
  StatsAPIs.unfloodES
);

app.post( // clear cache OpenSearch/Elasticsearch admin endpoint
  ['/api/esadmin/clearcache'],
  [ArkimeUtil.noCacheJson, recordResponseTime, logAction(), checkDbAdmin, checkCookieToken],
  StatsAPIs.clearCacheES
);

app.get( // OpenSearch/Elasticsearch allocation explain endpoint
  ['/api/esadmin/allocation'],
  [ArkimeUtil.noCacheJson, recordResponseTime, checkDbAdmin, setCookie],
  StatsAPIs.getAllocationExplain
);

app.get( // OpenSearch/Elasticsearch shards endpoint
  ['/api/esshards'],
  [ArkimeUtil.noCacheJson, recordResponseTime, User.checkPermissions(['hideStats']), setCookie],
  StatsAPIs.getESShards
);

app.post( // exclude OpenSearch/Elasticsearch shard endpoint
  ['/api/esshards/:type/:value/exclude'],
  [ArkimeUtil.noCacheJson, logAction(), checkCookieToken, checkDbAdmin],
  StatsAPIs.excludeESShard
);

app.post( // include OpenSearch/Elasticsearch shard endpoint
  ['/api/esshards/:type/:value/include'],
  [ArkimeUtil.noCacheJson, logAction(), checkCookieToken, checkDbAdmin],
  StatsAPIs.includeESShard
);

app.post( // delete OpenSearch/Elasticsearch shard endpoint
  ['/api/esshards/:index/:shard/delete'],
  [ArkimeUtil.noCacheJson, logAction(), checkCookieToken, checkDbAdmin],
  StatsAPIs.deleteESShard
);

app.get( // OpenSearch/Elasticsearch recovery endpoint
  ['/api/esrecovery'],
  [ArkimeUtil.noCacheJson, recordResponseTime, User.checkPermissions(['hideStats']), setCookie],
  StatsAPIs.getESRecovery
);

// session apis ---------------------------------------------------------------
app.getpost( // sessions endpoint (POST or GET) - uses fillQueryFromBody to
  // fill the query parameters if the client uses POST to support POST and GET
  ['/api/sessions', '/sessions.json'],
  [ArkimeUtil.noCacheJson, recordResponseTime, fillQueryFromBody, logAction('sessions'), setCookie],
  SessionAPIs.getSessions
);

app.getpost( // spiview endpoint (POST or GET) - uses fillQueryFromBody to
  // fill the query parameters if the client uses POST to support POST and GET
  ['/api/spiview', '/spiview.json'],
  [ArkimeUtil.noCacheJson, recordResponseTime, fillQueryFromBody, logAction('spiview'), setCookie],
  SessionAPIs.getSPIView
);

app.getpost( // spigraph endpoint (POST or GET) - uses fillQueryFromBody to
  // fill the query parameters if the client uses POST to support POST and GET
  ['/api/spigraph', '/spigraph.json'],
  [ArkimeUtil.noCacheJson, recordResponseTime, fillQueryFromBody, logAction('spigraph'), setCookie, expToField],
  SessionAPIs.getSPIGraph
);

app.getpost( // spigraph hierarchy endpoint (POST or GET) - uses fillQueryFromBody to
  // fill the query parameters if the client uses POST to support POST and GET
  ['/api/spigraphhierarchy'],
  [ArkimeUtil.noCacheJson, recordResponseTime, fillQueryFromBody, logAction('spigraphhierarchy'), setCookie],
  SessionAPIs.getSPIGraphHierarchy
);

app.getpost( // build query endpoint (POST or GET) - uses fillQueryFromBody to
  // fill the query parameters if the client uses POST to support POST and GET
  ['/api/buildquery', '/buildQuery.json'],
  [ArkimeUtil.noCacheJson, fillQueryFromBody, logAction('query')],
  SessionAPIs.getQuery
);

app.getpost( // sessions csv endpoint (POST or GET) - uses fillQueryFromBody to
  // fill the query parameters if the client uses POST to support POST and GET
  ['/api/sessions[/.]csv', /\/sessions.csv.*/],
  [fillQueryFromBody, logAction('sessions.csv')],
  SessionAPIs.getSessionsCSV
);

app.getpost( // unique endpoint (POST or GET) - uses fillQueryFromBody to
  // fill the query parameters if the client uses POST to support POST and GET
  ['/api/unique', '/unique.txt'],
  [fillQueryFromBody, logAction('unique'), expToField],
  SessionAPIs.getUnique
);

app.getpost( // multiunique endpoint (POST or GET) - uses fillQueryFromBody to
  // fill the query parameters if the client uses POST to support POST and GET
  ['/api/multiunique', '/multiunique.txt'],
  [fillQueryFromBody, logAction('multiunique')],
  SessionAPIs.getMultiunique
);

app.get( // single session JSON endpoint
  ['/api/session/:id'],
  [ArkimeUtil.noCacheJson, logAction(), setCookie],
  SessionAPIs.getSessionById
);

app.get( // session detail (SPI) endpoint
  ['/api/session/:nodeName/:id/detail'],
  [logAction()],
  SessionAPIs.getDetail
);

app.get( // session packets endpoint
  ['/api/session/:nodeName/:id/packets'],
  [logAction(), User.checkPermissions(['hidePcap'])],
  SessionAPIs.getPackets
);

app.get( // session tshark endpoint
  ['/api/session/:nodeName/:id/tshark'],
  [logAction(), User.checkPermissions(['hidePcap'])],
  SessionAPIs.getTshark
);

app.post( // add tags endpoint
  ['/api/sessions/addtags'],
  [ArkimeUtil.noCacheJson, checkHeaderToken, logAction('addTags')],
  SessionAPIs.addTags
);

app.post( // remove tags endpoint
  ['/api/sessions/removetags'],
  [ArkimeUtil.noCacheJson, checkHeaderToken, logAction('removeTags'), User.checkPermissions(['removeEnabled'])],
  SessionAPIs.removeTags
);

app.getpost(
  ['/api/sessions/summary'],
  [ArkimeUtil.noCacheJson, recordResponseTime, fillQueryFromBody, checkHeaderToken, logAction('summary')],
  SessionAPIs.summary
);

app.get( // session body file endpoint
  ['/api/session/:nodeName/:id/body/:bodyType/:bodyNum/:bodyName', '/:nodeName/:id/body/:bodyType/:bodyNum/:bodyName'],
  [checkProxyRequest, User.checkPermissions(['hidePcap'])],
  SessionAPIs.getRawBody
);

app.get( // session body file image endpoint
  ['/api/session/:nodeName/:id/bodypng/:bodyType/:bodyNum/:bodyName', '/:nodeName/:id/bodypng/:bodyType/:bodyNum/:bodyName'],
  [checkProxyRequest, User.checkPermissions(['hidePcap'])],
  SessionAPIs.getFilePNG
);

app.get( // session pcapng endpoint
  // NOTE: pcapng must be registered before pcap because the pcap route pattern
  // /\/sessions.pcap.*/ also matches .pcapng and would otherwise shadow it.
  ['/api/sessions[/.]pcapng', /\/sessions.pcapng.*/],
  [logAction(), User.checkPermissions(['disablePcapDownload'])],
  SessionAPIs.getPCAPNG
);

app.get( // session pcap endpoint
  ['/api/sessions[/.]pcap', /\/sessions.pcap.*/],
  [logAction(), User.checkPermissions(['disablePcapDownload'])],
  SessionAPIs.getPCAP
);

app.get( // session node pcapng endpoint
  // NOTE: pcapng must be registered before pcap because the pcap route pattern
  // :id[/.]pcap* also matches .pcapng and would otherwise shadow it.
  ['/api/session/:nodeName/:id[/.]pcapng'],
  [checkProxyRequest, User.checkPermissions(['disablePcapDownload'])],
  SessionAPIs.getPCAPNGFromNode
);

app.get( // session node pcap endpoint
  ['/api/session/:nodeName/:id[/.]pcap*'],
  [checkProxyRequest, User.checkPermissions(['disablePcapDownload'])],
  SessionAPIs.getPCAPFromNode
);

app.post( // session node pcapng endpoint, before pcap for the same reason as the get - s2s only, the body is the session
  ['/api/session/:nodeName/:id[/.]pcapng'],
  [checkS2SToken, checkProxyRequest, User.checkPermissions(['disablePcapDownload'])],
  SessionAPIs.postPCAPNGFromNode
);

app.post( // session node pcap endpoint - s2s only, the body is the session so its file and offsets are trusted, used with postPcapFetch
  ['/api/session/:nodeName/:id[/.]pcap*'],
  [checkS2SToken, checkProxyRequest, User.checkPermissions(['disablePcapDownload'])],
  SessionAPIs.postPCAPFromNode
);

app.get( // session entire pcapng endpoint
  ['/api/session/entire/:nodeName/:id[/.]pcapng'],
  [checkProxyRequest, User.checkPermissions(['disablePcapDownload'])],
  SessionAPIs.getEntirePCAPNG
);

app.get( // session entire pcap endpoint
  ['/api/session/entire/:nodeName/:id[/.]pcap'],
  [checkProxyRequest, User.checkPermissions(['disablePcapDownload'])],
  SessionAPIs.getEntirePCAP
);

app.get( // session packets file image endpoint
  ['/api/session/raw/:nodeName/:id[/.]png'],
  [checkProxyRequest, User.checkPermissions(['disablePcapDownload'])],
  SessionAPIs.getPacketPNG
);

app.get( // session raw packets endpoint
  ['/api/session/raw/:nodeName/:id', '/:nodeName/raw/:id'],
  [checkProxyRequest, User.checkPermissions(['disablePcapDownload'])],
  SessionAPIs.getRawPackets
);

app.get( // session file bodyhash endpoint
  ['/api/sessions/bodyhash/:hash', '/bodyHash/:hash'],
  [logAction('bodyhash'), User.checkPermissions(['hidePcap', 'disablePcapDownload'])],
  SessionAPIs.getBodyHash
);

app.get( // session file bodyhash endpoint
  ['/api/session/:nodeName/:id/bodyhash/:hash'],
  [checkProxyRequest, User.checkPermissions(['hidePcap', 'disablePcapDownload'])],
  SessionAPIs.getBodyHashFromNode
);

app.get( // sessions get decodings endpoint
  ['/api/sessions/decodings', '/decodings'],
  [ArkimeUtil.noCacheJson],
  SessionAPIs.getDecodings
);

app.get( // session scrub on node endpoint - s2s only, used by SessionAPIs.#scrubList
  ['/api/session/:nodeName/:id/scrub/:what'],
  [checkS2SToken, checkProxyRequest, User.checkPermissions(['removeEnabled'])],
  SessionAPIs.scrubSessionOnNode
);

app.get( // session send to node endpoint - s2s only, used by SessionAPIs.#sendSessionsList
  ['/api/session/:nodeName/:id/send'],
  [checkS2SToken, checkProxyRequest],
  SessionAPIs.sendSessionToNode
);

app.post( // sessions send to node endpoint - s2s only, used by CronAPIs.#sendSessionsListQL
  ['/api/sessions/:nodeName/send'],
  [checkS2SToken, checkProxyRequest],
  SessionAPIs.sendSessionsToNode
);

app.post( // sessions send endpoint - used by vueapp
  ['/api/sessions/send'],
  [ArkimeUtil.noCacheJson, checkCookieToken, logAction()],
  SessionAPIs.sendSessions
);

app.post( // sessions receive endpoint
  ['/api/sessions/receive', '/receiveSession'],
  // only the token, the sending user may not exist on this cluster so is never looked up
  [ArkimeUtil.noCacheJson, checkS2SToken],
  SessionAPIs.receiveSession
);

app.post( // delete data endpoint
  ['/api/delete', '/delete'],
  [ArkimeUtil.noCacheJson, checkCookieToken, logAction(), User.checkPermissions(['removeEnabled'])],
  SessionAPIs.deleteData
);

// connections apis -----------------------------------------------------------
app.getpost( // connections endpoint (POST or GET) - uses fillQueryFromBody to
  // fill the query parameters if the client uses POST to support POST and GET
  ['/api/connections', '/connections.json'],
  [ArkimeUtil.noCacheJson, recordResponseTime, fillQueryFromBody, logAction('connections'), setCookie],
  ConnectionAPIs.getConnections
);

app.getpost( // connections csv endpoint (POST or GET) - uses fillQueryFromBody to
  // fill the query parameters if the client uses POST to support POST and GET
  ['/api/connections[/.]csv', '/connections.csv'],
  [fillQueryFromBody, logAction('connections.csv')],
  ConnectionAPIs.getConnectionsCSV
);

// hunt apis ------------------------------------------------------------------
app.get( // hunts endpoint
  ['/api/hunts'],
  [ArkimeUtil.noCacheJson, recordResponseTime, User.checkPermissions(['packetSearch']), setCookie],
  HuntAPIs.getHunts
);

app.post( // create hunt endpoint
  ['/api/hunt'],
  [ArkimeUtil.noCacheJson, logAction('hunt'), checkCookieToken, User.checkPermissions(['packetSearch'])],
  HuntAPIs.createHunt
);

app.delete( // delete hunt endpoint
  ['/api/hunt/:id'],
  [ArkimeUtil.noCacheJson, logAction('hunt/:id'), checkCookieToken, User.checkPermissions(['packetSearch']), checkHuntAccess],
  HuntAPIs.deleteHunt
);

app.put( // update hunt endpoint
  ['/api/hunt/:id'],
  [ArkimeUtil.noCacheJson, logAction('hunt/:id'), checkCookieToken, User.checkPermissions(['packetSearch']), checkHuntAccess],
  HuntAPIs.updateHunt
);

app.put( // cancel hunt endpoint
  ['/api/hunt/:id/cancel'],
  [ArkimeUtil.noCacheJson, logAction('hunt/:id/cancel'), checkCookieToken, User.checkPermissions(['packetSearch']), checkHuntAccess],
  HuntAPIs.cancelHunt
);

app.put( // pause hunt endpoint
  ['/api/hunt/:id/pause'],
  [ArkimeUtil.noCacheJson, logAction('hunt/:id/pause'), checkCookieToken, User.checkPermissions(['packetSearch']), checkHuntAccess],
  HuntAPIs.pauseHunt
);

app.put( // play hunt endpoint
  ['/api/hunt/:id/play'],
  [ArkimeUtil.noCacheJson, logAction('hunt/:id/play'), checkCookieToken, User.checkPermissions(['packetSearch']), checkHuntAccess],
  HuntAPIs.playHunt
);

app.put( // remove from sessions hunt endpoint
  ['/api/hunt/:id/removefromsessions'],
  [ArkimeUtil.noCacheJson, logAction('hunt/:id/removefromsessions'), checkCookieToken, User.checkPermissions(['packetSearch', 'removeEnabled']), checkHuntAccess],
  HuntAPIs.removeFromSessions
);

app.post( // add users to hunt endpoint
  ['/api/hunt/:id/users'],
  [ArkimeUtil.noCacheJson, logAction('hunt/:id/users'), checkCookieToken, User.checkPermissions(['packetSearch']), checkHuntAccess],
  HuntAPIs.addUsers
);

app.delete( // remove users from hunt endpoint
  ['/api/hunt/:id/user/:user'],
  [ArkimeUtil.noCacheJson, logAction('hunt/:id/user/:user'), checkCookieToken, User.checkPermissions(['packetSearch']), checkHuntAccess],
  HuntAPIs.removeUsers
);

app.get( // remote hunt endpoint - s2s only
  ['/api/hunt/:nodeName/:huntId/remote/:sessionId'],
  [ArkimeUtil.noCacheJson, checkS2SToken, User.checkPermissions(['packetSearch'])],
  HuntAPIs.remoteHunt
);

// shortcut apis ----------------------------------------------------------------
app.get( // get shortcuts endpoint
  ['/api/shortcuts'],
  [ArkimeUtil.noCacheJson, getSettingUserCache, recordResponseTime],
  ShortcutAPIs.getShortcuts
);

app.post( // create shortcut endpoint
  ['/api/shortcut'],
  [ArkimeUtil.noCacheJson, Auth.getSettingUserDb, logAction('shortcut'), checkCookieToken],
  ShortcutAPIs.createShortcut
);

app.put( // update shortcut endpoint
  ['/api/shortcut/:id'],
  [ArkimeUtil.noCacheJson, Auth.getSettingUserDb, logAction('shortcut/:id'), checkCookieToken, Auth.checkResourceAccess(Db.getShortcut, 'userId')],
  ShortcutAPIs.updateShortcut
);

app.delete( // delete shortcut endpoint
  ['/api/shortcut/:id'],
  [ArkimeUtil.noCacheJson, Auth.getSettingUserDb, logAction('shortcut/:id'), checkCookieToken, Auth.checkResourceAccess(Db.getShortcut, 'userId')],
  ShortcutAPIs.deleteShortcut
);

app.get( // sync shortcuts endpoint
  ['/api/syncshortcuts'],
  [ArkimeUtil.noCacheJson],
  ShortcutAPIs.syncShortcuts
);

// file apis ------------------------------------------------------------------
app.get( // fields endpoint
  ['/api/fields'],
  [ArkimeUtil.noCacheJson],
  MiscAPIs.getFields
);

app.get( // files endpoint
  ['/api/files'],
  [ArkimeUtil.noCacheJson, recordResponseTime, logAction('files'), User.checkPermissions(['hideFiles']), setCookie],
  MiscAPIs.getFiles
);

// menu actions apis ---------------------------------------------------------
app.get( // value actions endpoint
  ['/api/valueactions', '/api/valueActions'],
  [ArkimeUtil.noCacheJson, User.checkPermissions(['webEnabled'])],
  MiscAPIs.getValueActions
);

app.get( // field actions endpoint
  ['/api/fieldactions', '/api/fieldActions'],
  [ArkimeUtil.noCacheJson, User.checkPermissions(['webEnabled'])],
  MiscAPIs.getFieldActions
);

app.get( // fields' names and help in a language
  ['/api/fields/i18n'],
  [ArkimeUtil.noCacheJson, User.checkPermissions(['webEnabled'])],
  FieldI18n.apiGetFieldI18n
);

// reverse dns apis -----------------------------------------------------------
app.get( // reverse dns endpoint
  ['/api/reversedns'],
  [ArkimeUtil.noCacheJson, logAction()],
  MiscAPIs.getReverseDNS
);

// uploads apis ---------------------------------------------------------------
app.post(
  ['/api/upload'],
  [ArkimeUtil.noCacheJson, checkCookieToken, logAction(), MiscAPIs.checkUpload, multer({ dest: '/tmp', limits: internals.uploadLimits }).single('file')],
  MiscAPIs.upload
);

// clusters apis --------------------------------------------------------------
app.get(
  ['/api/clusters'],
  [ArkimeUtil.noCacheJson],
  MiscAPIs.getClusters
);

app.get(
  ['/api/remoteclusters'],
  [ArkimeUtil.noCacheJson],
  MiscAPIs.getRemoteClusters
);

// app apis -------------------------------------------------------------------
app.get(
  '/api/appinfo',
  [ArkimeUtil.noCacheJson, checkCookieToken, getSettingUserCache, User.checkPermissions(['webEnabled'])],
  MiscAPIs.getAppInfo
);

app.get('/api/appversion', [ArkimeUtil.noCacheJson], (req, res) => {
  return res.send({ app: 'viewer', version: version.version, clusterName: internals.clusterName });
});

// cyberchef apis -------------------------------------------------------------
app.get('/cyberchef.html', [cyberchefCspHeader], express.static( // cyberchef client file endpoint
  path.join(__dirname, '/public'),
  { maxAge: dayMs, fallthrough: false }
), ArkimeUtil.missingResource);

app.get( // cyberchef endpoint
  '/cyberchef/:nodeName/session/:id',
  [User.checkPermissions(['webEnabled', 'hidePcap', 'disablePcapDownload']), checkProxyRequest, cyberchefCspHeader],
  MiscAPIs.cyberChef
);

app.use( // cyberchef UI endpoint
  ['/cyberchef/', '/modules/'],
  cyberchefCspHeader,
  MiscAPIs.getCyberChefUI
);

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

app.use(cspHeader, setCookie, (req, res) => {
  if (!req.user.webEnabled) {
    return res.status(403).send(Locales.translate(req, 'api.users.permissionDenied'));
  }

  if (req.path.toLowerCase() === '/users' && !req.user.hasRole('usersAdmin')) {
    return res.status(403).send(Locales.translate(req, 'api.users.permissionDenied'));
  }

  let theme = ArkimeUtil.isString(req.user?.settings?.theme) ? req.user.settings.theme : 'default-theme';
  if (theme.startsWith('custom1')) { theme = 'custom-theme'; }

  const titleConfig = Config.get('titleTemplate', '_cluster_ - _page_ _-view_ _-expression_')
    .replace(/_cluster_/g, internals.clusterName)
    .replace(/_userId_/g, req.user ? req.user.userId : '-')
    .replace(/_userName_/g, req.user ? req.user.userName : '-');

  const footerConfig = Config.get('footerTemplate', '_version_ | <a href="https://arkime.com">arkime.com</a> | _responseTime_')
    .replace(/_version_/g, `Arkime v${version.version}`)
    // the query times menu, but only as content: inside a tag it stays the text it was
    .replace(/<[^>]*>|_responseTime_/g, (match) => match === '_responseTime_'
      ? '<query-times></query-times>'
      : match.replace(/_responseTime_/g, '{{ commaString(responseTime) }}ms'));

  const limit = req.user.hasRole('arkimeAdmin') ? Config.getInt('huntAdminLimit', 10000000) : Config.getInt('huntLimit', 1000000);

  const appContext = {
    theme,
    titleConfig,
    footerConfig,
    path: Config.basePath(),
    version: version.version,
    multiViewer: internals.multiES,
    hasUsersES: !!ArkimeConfig.usersDbUrls(),
    hasEs: internals.hasEs,
    dbAdmin: JSON.stringify(Db.adminDbs()),
    esLogFields: JSON.stringify(Db.sessionsOnEs() ? Db.queryLogDb('sessions')?.adminLogFields ?? null : null),
    hasTshark: !!internals.tsharkPath,
    // for arkimeAdmins on the help page: the tshark in use, or where we looked and
    // why each one didn't count. Other users get none of it, not even hidden.
    // Escaped so a configured path can't close the script tag.
    tsharkInfo: JSON.stringify(req.user.hasRole('arkimeAdmin')
      ? {
        admin: true,
        path: internals.tsharkPath || '',
        version: internals.tsharkVersion || '',
        searched: internals.tsharkSearched,
        skipped: internals.tsharkSkipped,
        minVersions: internals.TSHARKMINVERSIONS.map(internals.tsharkVersionStr)
      }
      : {}).replace(/</g, '\\u003c'),
    huntWarn: Config.getInt('huntWarn', 100000),
    huntLimit: limit,
    nonce: res.locals.nonce,
    anonymousMode: Auth.isAnonymousMode() && !ArkimeConfig.regressionTests,
    businessDayStart: Config.getFloat('businessDayStart', false),
    businessDayEnd: Config.getFloat('businessDayEnd', false),
    businessDays: Config.get('businessDays', '1,2,3,4,5'),
    turnOffGraphDays: Config.getInt('turnOffGraphDays', 30),
    dashboardMaxQueryDays: Config.getFloat('dashboardMaxQueryDays', 7),
    disableUserPasswordUI: Config.getBool('disableUserPasswordUI', true),
    disableDetectionsUI: internals.disableDetectionsUI,
    logoutUrl: Auth.logoutUrl(req),
    logoutUrlMethod: Auth.logoutUrlMethod,
    defaultTimeRange: Config.get('defaultTimeRange', '1'),
    spiViewCategoryOrder: Config.get('spiViewCategoryOrder'),
    checkForUpdates: updateCheck.mode,
    updateCheckUrl: updateCheck.url,
    clusterDefault: Config.get('clusterDefault', ''),
    environment: process.env.NODE_ENV,
    manifest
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

// Replace the default express error handler
app.use(ArkimeUtil.expressErrorHandler);

// ============================================================================
// MAIN
// ============================================================================
async function main () {
  if (!fs.existsSync(path.join(process.cwd(), '/views/mixins.pug'))) {
    console.error('ERROR - ./views/mixins.pug missing - The viewer app MUST be run from inside the viewer directory');
    process.exit(1);
  }

  if (!fs.existsSync(path.join(__dirname, '/vueapp/dist/index.html')) && app.settings.env !== 'development') {
    console.log('WARNING - ./vueapp/dist/index.html missing - The viewer app must be run from inside the viewer directory');
  }

  Db.checkVersion(MIN_DB_VERSION);

  // OpenSearch/Elasticsearch's cluster name, or without one the name from the prefix
  try {
    const health = await Db.healthCache();
    internals.clusterName = health.cluster_name;
  } catch (err) {
    console.log('ERROR - fetching the db health', err);
  }

  await StatsAPIs.initialize();

  setFieldLocals();
  setInterval(setFieldLocals, 2 * 60 * 1000);
  if (internals.multiES) {
    // The fields of a portal:// cluster can't be loaded until its node connects, once for many connecting together
    let timer;
    PacketPortal.onRegister(() => {
      clearTimeout(timer);
      timer = setTimeout(setFieldLocals, 500);
    });
  }

  loadPlugins();

  const pcapWriteMethod = Config.get('pcapWriteMethod');
  const writer = internals.writers.get(pcapWriteMethod);
  if (!internals.multiES && (!writer || writer.localNode === true)) {
    expireCheckAll();
    setInterval(expireCheckAll, 60 * 1000);
  }

  createActions('value-actions', 'makeRightClick', 'rightClicks');
  setInterval(() => createActions('value-actions', 'makeRightClick', 'rightClicks'), 150 * 1000); // Check every 2.5 minutes
  createActions('field-actions', 'makeFieldActions', 'fieldActions');
  setInterval(() => createActions('field-actions', 'makeFieldActions', 'fieldActions'), 150 * 1000); // Check every 2.5 minutes
  FieldI18n.initialize(internals.pluginEmitter);

  const viewHost = Config.get('viewHost', undefined);

  const server = ArkimeUtil.createHttpServer(app, viewHost, Config.get('viewPort', '8005'));
  server.setTimeout(20 * 60 * 1000);
  internals.initTshark();

  // Second viewer-to-viewer transport: packet portals. Starts outbound dialers
  // and, for an acceptor, listens for inbound portals -- on a dedicated
  // packetPortalPort, or on the main viewer listener in shared mode.
  PacketPortal.init(app, server);
}

// ============================================================================
// COMMAND LINE PARSING
// ============================================================================
function processArgs (argv) {
  for (let i = 0, ilen = argv.length; i < ilen; i++) {
    if (argv[i] === '--help') {
      console.log('viewer.js [<options>]');
      console.log('');
      console.log('Options:');
      console.log('  -c, --config <file|url>  Where to fetch the config file from');
      console.log('  -n <node name>           Node name section to use in config file, default first part of hostname');
      console.log('  --debug                  Increase debug level, multiple are supported');
      console.log('  --esprofile              Turn on profiling of es search queries');
      console.log('  --host <host name>       Host name to use, default os hostname');
      console.log('  --insecure               Disable certificate verification for https calls');

      process.exit(0);
    }
  }
}
processArgs(process.argv);

// ============================================================================
// DB
// ============================================================================
process.on('unhandledRejection', (reason, p) => {
  console.trace('Unhandled Rejection at: Promise', p, 'reason:', reason, JSON.stringify(reason, null, 2));
  // application specific logging, throwing an error, or other logic here
});

async function premain () {
  await Config.initialize({ initAuth: true });

  MultiesAPIs.initialize({ multiES: internals.multiES });

  const usersHost = ArkimeConfig.usersDbUrls();
  const usersPrefix = ArkimeConfig.usersPrefix(internals.multiES ? '' : undefined);

  await Db.initialize({
    host: internals.elasticBase,
    prefix: internals.prefix,
    clusterPrefix: internals.clusterPrefix,
    queryExtraIndices: Config.getArray('queryExtraIndices', ''),
    usersHost,
    usersFallbackHost: internals.multiES ? internals.elasticBase : ArkimeConfig.dbUrls(),
    usersPrefix,
    nodeName: Config.nodeName(),
    hostName: Config.hostName(),
    esClientKey: Config.get('esClientKey', null),
    esClientCert: Config.get('esClientCert', null),
    esClientKeyPass: Config.get('esClientKeyPass', null),
    multiES: internals.multiES,
    insecure: ArkimeConfig.insecure,
    caTrustFile: Config.get('caTrustFile', null),
    requestTimeout: Config.get('elasticsearchTimeout', 300),
    esProfile: Config.esProfile,
    debug: Config.debug,
    esApiKey: Config.get('elasticsearchAPIKey', null),
    usersEsApiKey: Config.get('usersElasticsearchAPIKey', null),
    esBasicAuth: Config.get('elasticsearchBasicAuth', null),
    usersEsBasicAuth: Config.get('usersElasticsearchBasicAuth', null),
    isPrimaryViewer: CronAPIs.isPrimaryViewer,
    getCurrentUserCB: UserAPIs.getCurrentUserCB,
    maxConcurrentShardRequests: Config.get('esMaxConcurrentShardRequests'),
    regressionTests: ArkimeConfig.regressionTests
  });

  PortalUsers.initialize();

  // The same prefix the users index ended up with, whether or not there is a users url
  Notifier.initialize({
    prefix: User.getDbPrefix()
  });

  ViewConfig.initialize({ appAdminRole: 'arkimeAdmin' });

  Banner.initialize({
    app: 'viewer',
    prefix: User.getDbPrefix()
  });

  CronAPIs.initialize({
  });
  FeatherprintAPIs.initialize({
    isPrimaryViewer: () => CronAPIs.isPrimaryViewer()
  });
  main();
}

premain();
