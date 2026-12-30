/******************************************************************************/
/* apiMulties.js -- Lets a multies that can't reach this viewer's dbs, like an
 *                  arkstore on this host's disk, ask the viewer instead
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */

'use strict';

const Auth = require('../common/auth');
const ArkimeConfig = require('../common/arkimeConfig');
const ArkimeUtil = require('../common/arkimeUtil');
const Config = require('./config');
const Db = require('./db');
const MultiesAllow = require('./multiesAllow');
const MultiesClusterDb = require('./multiesClusterDb');
const MultiesViewer = require('./multiesViewer');

const PATH_RE = /^\/api\/multies(\/|\?|$)/i;

const badRequest = (msg) => Object.assign(new Error(msg), { statusCode: 400 });

class MultiesAPIs {
  static #enabled = false;
  static #allowed = new WeakSet(); // the requests gate let in
  static #bodyHashes = new WeakMap(); // the body each request's token was made for, gone once a body matched it
  // As much as multies takes, and a built query nests several levels for each parenthesis of its expression
  static #jsonParser = ArkimeUtil.makeJsonParser('32mb', 1000, (req, buf) => {
    if (Auth.bodyHash(buf) !== MultiesAPIs.#bodyHashes.get(req)) { throw Object.assign(new Error('The token is for another body'), { status: 401 }); }
    MultiesAPIs.#bodyHashes.delete(req);
  });

  // --------------------------------------------------------------------------
  /**
   * Exits when multiESEndpoint is set but can't be used safely
   * @ignore
   */
  static initialize ({ multiES }) {
    if (!Config.getBool('multiESEndpoint', false)) { return; }
    if (multiES) {
      console.log('ERROR - multiESEndpoint is for the viewers multies asks, not for a multiES viewer');
      process.exit(1);
    }
    // Without one of these the secret is a well known default
    if (!Config.get('serverSecret') && !Config.get('passwordSecret')) {
      console.log('ERROR - multiESEndpoint needs serverSecret or passwordSecret set, whoever knows it can read and change every session');
      process.exit(1);
    }
    MultiesAPIs.#enabled = true;
  }

  // --------------------------------------------------------------------------
  /**
   * Goes before the body parsers: only a request with multies' own s2s token gets its body read, and it can be larger
   * than the viewer's other requests.
   * @ignore
   */
  static gate (req, res, next) {
    if (!PATH_RE.test(req.url.replace(Config.basePath(), '/'))) { return next(); }
    if (!MultiesAPIs.#enabled) { return res.status(404).send({ error: 'multiESEndpoint is not set for this viewer' }); }

    const { obj, error } = Auth.parseS2SRequest(req);
    if (error || obj.user !== MultiesViewer.USER || !ArkimeUtil.isString(obj.bodyHash)) {
      // debug only, anyone can trigger this at will and multies logs the answer
      if (ArkimeConfig.debug > 0) { console.log('multies request refused', ArkimeUtil.sanitizeStr(req.url), error ?? 'not a multies token'); }
      return res.status(401).send({ error: 'Only allowed from multies, check that its serverSecret is this viewer\'s and that both clocks are right' });
    }
    MultiesAPIs.#bodyHashes.set(req, obj.bodyHash);
    return MultiesAPIs.#jsonParser(req, res, (err) => {
      // The parser doesn't look at a missing body or one that isn't json
      if (!err && MultiesAPIs.#bodyHashes.has(req)) { return res.status(401).send({ error: 'The token is for another body' }); }
      if (!err) {
        MultiesAPIs.#allowed.add(req);
        return next();
      }
      console.log('ERROR - multies %s', ArkimeUtil.sanitizeStr(req.url), ArkimeUtil.sanitizeLine(err.message));
      return res.status(err.status >= 400 ? err.status : 500).send({ error: err.message });
    });
  }

  // --------------------------------------------------------------------------
  // MULTIPREFIX_sessions3-* with this viewer's prefix, which Db.fixIndex would leave off one that queryExtraIndices matches
  static #index (index, prefix) {
    if (!ArkimeUtil.isString(index)) { throw badRequest('Missing index'); }
    return index.split(',').map((item) => {
      const match = item.match(MultiesViewer.INDEX_RE);
      if (!match) { throw badRequest(`Not a sessions index: ${ArkimeUtil.sanitizeStr(item)}`); }
      return `${match[1] ?? ''}${prefix}${match[2]}`;
    }).join(',');
  }

  static #toMulti (index, prefix) {
    const partial = index.startsWith('partial-') ? 'partial-' : '';
    const rest = index.slice(partial.length);
    return partial + (rest.startsWith(`${prefix}sessions`) ? `MULTIPREFIX_${rest.slice(prefix.length)}` : rest);
  }

  static #sessionOps = {
    async search ({ search, prefix, isES }, { index, query }) {
      MultiesAllow.checkSearch(query, isES ? Db.fixIndex('lookups') : undefined);
      const result = await search(MultiesAPIs.#index(index, prefix), query);
      for (const hit of result.hits?.hits ?? []) { hit._index = MultiesAPIs.#toMulti(hit._index, prefix); }
      return result;
    },
    async count ({ impl, prefix }, { index }) {
      return { count: Number((await impl.numberOfDocuments(MultiesAPIs.#index(index, prefix), {})).count ?? 0) };
    },
    async get ({ impl, prefix }, { id }) {
      if (!ArkimeUtil.isString(id)) { throw badRequest('Missing id'); }
      const hit = impl.getSession
        ? await impl.getSession(id, {})
        : (await impl.searchSessions(`${prefix}sessions3-*`, { size: 1, query: { ids: { values: [id] } } }, {})).hits?.hits?.[0];
      if (!hit) { return {}; }
      return { hit: { ...hit, _index: MultiesAPIs.#toMulti(hit._index, prefix) } };
    },
    async update ({ impl, prefix }, { index, id, doc }) {
      if (!ArkimeUtil.isString(id)) { throw badRequest('Missing id'); }
      const oneIndex = MultiesAPIs.#index(index, prefix);
      if (/[*,]/.test(oneIndex)) { throw badRequest('An update needs one index'); }
      const { method, tags } = MultiesAllow.sessionUpdate(doc);
      return await impl[method](oneIndex, id, tags) ?? {};
    },
    async indices ({ impl, prefix, isES }, { index }) {
      const pattern = MultiesAPIs.#index(index, prefix);
      const names = isES ? Object.keys((await Db.getAliases(pattern)).body) : await impl.listIndices?.(pattern);
      return { indices: names?.map(item => MultiesAPIs.#toMulti(item, prefix)) };
    }
  };

  static async #clusterOp (op, request) {
    MultiesAllow.checkCluster(op, request);
    const { collection, id, query, body } = request;
    return MultiesClusterDb.answer(Db.multiesCollection(collection), op, id, query ?? {}, body);
  }

  // --------------------------------------------------------------------------
  /**
   * POST /api/multies/ping, /api/multies/sessions/:op and /api/multies/cluster/:op, for multiesViewer.js only
   * @ignore
   */
  static async answer (req, res) {
    if (!MultiesAPIs.#allowed.has(req)) { return res.status(401).send({ error: 'Only allowed from multies' }); }
    const { db, op } = req.params;
    try {
      if (db === undefined) { return res.send({ success: true }); }
      const body = ArkimeUtil.isPlainObject(req.body) ? req.body : {};
      if (db === 'cluster') { return res.send(await MultiesAPIs.#clusterOp(op, body)); }
      if (!Object.hasOwn(MultiesAPIs.#sessionOps, op)) { throw badRequest('Unknown operation'); }
      return res.send(await MultiesAPIs.#sessionOps[op](Db.multiesSessions(), body));
    } catch (err) {
      console.log('ERROR - multies %s', ArkimeUtil.sanitizeStr(req.path), ArkimeUtil.sanitizeLine(err.message ?? String(err)));
      return res.status(err.statusCode >= 400 ? err.statusCode : 500).send({ error: err.message ?? String(err) });
    }
  }
}

module.exports = MultiesAPIs;
