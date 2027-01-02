/* mcpServer.js  -- Shared MCP (Model Context Protocol) server
 *
 * Implements the streamable HTTP transport of the MCP spec over JSON-RPC 2.0,
 * stateless: every POST /mcp is self contained, there are no sessions and no
 * standalone GET stream. That is all an MCP gateway needs and it keeps us out
 * of the session bookkeeping the official SDK requires. A tools/call for a tool
 * marked stream is answered as an SSE stream when the client accepts one, so a
 * long tool call keeps the connection busy instead of tripping a proxy's idle
 * timeout. Every other call answers with the plain json body it always has.
 *
 * Copyright Andy Wick
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const express = require('express');
const { EventEmitter } = require('events');
const ArkimeConfig = require('./arkimeConfig');
const ArkimeDb = require('./arkimeDb');
const ArkimeUtil = require('./arkimeUtil');

ArkimeConfig.registerSettings({
  mcpEnabled: { type: 'bool' },
  mcpAllowedIps: { type: 'cidrs' },
  mcpMaxQueryDays: { type: 'float', min: 0, unlimited: -1 }
});

// Newest first, we answer with the client's version when we know it
const PROTOCOL_VERSIONS = ['2025-06-18', '2025-03-26', '2024-11-05'];

// JSON-RPC 2.0 error codes
const PARSE_ERROR = -32700;
const INVALID_REQUEST = -32600;
const METHOD_NOT_FOUND = -32601;
const INVALID_PARAMS = -32602;
const INTERNAL_ERROR = -32603;

// How often a streamed tool call sends a keepalive comment
const KEEPALIVE_MS = 15000;

/******************************************************************************/
/**
 * Thrown by a tool handler to fail the tool call without failing the http
 * request. The MCP spec wants tool errors reported as a normal 200 result with
 * isError set, so the model can see and react to them.
 * @ignore
 */
class MCPToolError extends Error {
  constructor (text) {
    super(text);
    this.name = 'MCPToolError';
  }
}

/******************************************************************************/
class MCPServer {
  /**
   * Build an express router implementing POST /mcp
   *
   * @param {string} options.serviceName Used as the WWW-Authenticate realm and serverInfo.name
   * @param {string} options.version Reported as serverInfo.version
   * @param {object[]} options.tools The tools to expose: { name, title, description,
   *        inputSchema, annotations, stream, handler(args, req), ui(args, data) }. ui
   *        is optional and returns [path, params] for the web ui link added to the
   *        result as uiUrl, or undefined for no link. stream marks a tool whose call
   *        can run long enough to need an event stream to hold the connection open;
   *        without it the call is answered as json however the client asked.
   * @param {function} [options.authenticate] async (req) => user. Defaults to the
   *        mcpAuthMode driven authenticator, built lazily on first request.
   * @param {function} [options.enabled] () => bool, checked per request
   * @param {string} [options.serviceRole] The role needed to use this service at
   *        all (eg arkimeUser). The caller must hold this AND the MCP role.
   * @param {function} [options.webUrl] () => the browser facing base url of the
   *        service, used for tool.ui links. No links when omitted.
   */
  static router (options) {
    const router = express.Router();
    const tools = new Map(options.tools.map(t => [t.name, t]));
    MCPServer.#webUrlFn = options.webUrl;

    // Routes are registered before the config is loaded (viewer.js builds the
    // whole app at require time and only awaits Config.initialize() later), so
    // anything config driven has to be resolved per request, not here.
    let authenticate = options.authenticate;
    const enabled = options.enabled ?? (() => true);

    router.use(ArkimeUtil.jsonParser);

    // jsonParser rejects malformed/prototype polluting json, turn that into a
    // JSON-RPC parse error instead of the express default html error page
    router.use((err, req, res, next) => {
      if (err) { return MCPServer.#error(res, 200, null, PARSE_ERROR, 'Parse error'); }
      return next();
    });

    // We only implement the POST half of streamable http. Be explicit rather
    // than letting these fall through to the app's catch all vue route.
    router.all('/', (req, res, next) => {
      if (req.method === 'POST') { return next(); }
      res.setHeader('Allow', 'POST');
      return MCPServer.#error(res, 405, null, INVALID_REQUEST, 'Only POST is supported');
    });

    router.post('/', async (req, res) => {
      if (!enabled()) {
        return MCPServer.#error(res, 404, null, INVALID_REQUEST, 'MCP is not enabled');
      }

      // A cross-site html form can POST urlencoded or text/plain without a preflight, and the
      // viewer parses urlencoded into the same shape, so only json, and before auth runs
      if (!req.is('application/json')) {
        return MCPServer.#error(res, 415, null, INVALID_REQUEST, 'Content-Type must be application/json');
      }

      authenticate ??= MCPServer.authenticator();

      // Auth failure MUST be 401 + WWW-Authenticate and MUST NOT redirect, MCP
      // clients don't follow redirects. This is why /mcp does its own auth
      // instead of using Auth.doAuth, which answers 403.
      let user;
      try {
        user = await authenticate(req);
      } catch (err) {
        if (ArkimeConfig.debug > 0) { console.log('MCP: auth failed', err); }
      }

      if (!user) {
        return MCPServer.#unauthorized(res, options.serviceName);
      }

      // Two gates: the service's own role, plus mcpUser, only tools/call needs them
      const missing = [options.serviceRole, 'mcpUser'].filter(r => r && !user.hasRole(r));

      req.user = user;

      const body = req.body;

      // Batching was removed from streamable http, and we never need it
      if (Array.isArray(body)) {
        return MCPServer.#error(res, 200, null, INVALID_REQUEST, 'Batch requests are not supported');
      }

      // jsonParser already rejected anything prototype polluting
      if (body?.jsonrpc !== '2.0' || !ArkimeUtil.isString(body?.method)) {
        return MCPServer.#error(res, 200, body?.id, INVALID_REQUEST, 'Invalid request');
      }

      // No id means a notification: acknowledge, never answer
      if (body.id === undefined || body.id === null) {
        res.status(202);
        return res.end();
      }

      // tools/list is not gated, the tool list is static and already public
      if (missing.length && body.method === 'tools/call') {
        user.logRoleFailure(missing);
        return MCPServer.#error(res, 403, body.id, INVALID_REQUEST, `Requires ${missing.join(' and ')} role`);
      }

      // Handlers can always report progress, it only goes anywhere when streaming
      req.mcpProgress = () => {};
      // Only a tool that asks to stream does, every other call keeps answering
      // with the json body its client has always had. An unknown tool name finds
      // no tool, so its error goes back as json too
      const tool = body.method === 'tools/call' ? tools.get(body.params?.name) : undefined;
      const stream = tool?.stream && MCPServer.#wantsStream(req)
        ? MCPServer.#startStream(req, res)
        : undefined;

      let message;
      try {
        message = { jsonrpc: '2.0', id: body.id, result: await ArkimeDb.asUser(user.userId, () => MCPServer.#dispatch(req, body, tools, options)) };
      } catch (err) {
        if (!(err instanceof MCPRPCError)) {
          console.log('MCP ERROR -', ArkimeUtil.sanitizeStr(body.method), err);
        }
        const error = err instanceof MCPRPCError ? { code: err.code, message: err.message } : { code: INTERNAL_ERROR, message: 'Internal error' };
        message = { jsonrpc: '2.0', id: body.id, error };
      }

      if (stream) { return stream.end(message); }
      res.status(200);
      res.setHeader('Content-Type', 'application/json');
      return res.send(message);
    });

    return router;
  }

  // ----------------------------------------------------------------------------
  static async #dispatch (req, body, tools, options) {
    const params = body.params ?? {};

    switch (body.method) {
    case 'initialize': {
      const wanted = params.protocolVersion;
      return {
        protocolVersion: PROTOCOL_VERSIONS.includes(wanted) ? wanted : PROTOCOL_VERSIONS[0],
        capabilities: { tools: { listChanged: false } },
        serverInfo: { name: options.serviceName, version: options.version }
      };
    }
    case 'ping':
      return {};
    case 'tools/list':
      return {
        tools: [...tools.values()].map(t => ({
          name: t.name,
          title: t.title,
          description: t.description,
          inputSchema: t.inputSchema ?? { type: 'object', properties: {} },
          annotations: t.annotations
        }))
      };
    case 'tools/call':
      return await MCPServer.#callTool(req, params, tools, options);
    case 'resources/list':
      return { resources: [] };
    case 'resources/templates/list':
      return { resourceTemplates: [] };
    case 'prompts/list':
      return { prompts: [] };
    default:
      throw new MCPRPCError(METHOD_NOT_FOUND, `Unknown method ${ArkimeUtil.safeStr(body.method)}`);
    }
  }

  // ----------------------------------------------------------------------------
  static async #callTool (req, params, tools, options) {
    const tool = tools.get(params.name);
    if (tool === undefined) {
      throw new MCPRPCError(INVALID_PARAMS, `Unknown tool ${ArkimeUtil.safeStr(params.name)}`);
    }

    const args = params.arguments ?? {};
    if (typeof args !== 'object' || Array.isArray(args)) {
      throw new MCPRPCError(INVALID_PARAMS, 'arguments must be an object');
    }

    try {
      const data = await tool.handler(args, req);

      // A handler that budgets its result size attaches uiUrl itself, so the
      // link is inside the budget rather than appended after it
      if (tool.ui && ArkimeUtil.isPlainObject(data) && data.uiUrl === undefined) {
        const link = tool.ui(args, data);
        const url = link && MCPServer.webUrl(...link);
        if (url !== undefined) { data.uiUrl = url; }
      }

      const content = [{ type: 'text', text: JSON.stringify(data) }];

      // resource_link needs a 2025-06-18 client. Compare against the known
      // list, not a lexicographic '>=', so an unrecognized header value (eg a
      // non-conforming client sending "3") can't be mistaken for newer
      const version = req.headers['mcp-protocol-version'];
      if (ArkimeUtil.isString(data?.uiUrl) && version === PROTOCOL_VERSIONS[0]) {
        content.push({
          type: 'resource_link',
          uri: data.uiUrl,
          name: 'Open in web UI',
          description: `${tool.title ?? tool.name} in the ${options.serviceName} web UI`,
          mimeType: 'text/html'
        });
      }

      return { content, structuredContent: data, isError: false };
    } catch (err) {
      // A failing tool is a successful http request with isError set, so the
      // model can see what went wrong instead of the client seeing a 500
      const text = err instanceof MCPToolError ? err.message : 'Tool call failed';
      if (!(err instanceof MCPToolError)) {
        console.log('MCP ERROR - tool', ArkimeUtil.sanitizeStr(tool.name), err);
      }
      return { content: [{ type: 'text', text }], isError: true };
    }
  }

  // ----------------------------------------------------------------------------
  /* Stream when the client names text/event-stream, not just a wildcard, and
   * doesn't rank application/json above it */
  static #wantsStream (req) {
    // Streamable http arrived in 2025-03-26, a client that negotiated the older
    // protocol expects a json body for its POST. No header means 2025-03-26
    if (req.headers['mcp-protocol-version'] === '2024-11-05') { return false; }

    const accept = req.get('accept') ?? '';
    const sse = MCPServer.#acceptQ(accept, 'text/event-stream');
    if (!(sse > 0)) { return false; }
    return sse >= (MCPServer.#acceptQ(accept, 'application/json') ?? 0);
  }

  // ----------------------------------------------------------------------------
  /* The q value an Accept header gives an exact media type, undefined when it isn't listed */
  static #acceptQ (accept, type) {
    for (const part of accept.toLowerCase().split(',')) {
      const [range, ...params] = part.split(';').map(s => s.trim());
      if (range !== type) { continue; }
      const q = params.find(p => p.startsWith('q='));
      return q === undefined ? 1 : (parseFloat(q.slice(2)) || 0);
    }
    return undefined;
  }

  // ----------------------------------------------------------------------------
  /* Answer as an SSE stream: keepalive comments until the final message, plus
   * progress notifications when the client sent a progressToken. */
  static #startStream (req, res) {
    res.status(200);
    res.setHeader('Content-Type', 'text/event-stream');
    res.setHeader('Cache-Control', 'no-cache, no-transform');
    res.setHeader('X-Accel-Buffering', 'no');

    const write = (text) => {
      if (res.writableEnded || res.destroyed) { return; }
      res.write(text);
      res.flush?.(); // compression() buffers until flushed, viewer uses it app wide
    };
    const send = (message) => write(`event: message\ndata: ${JSON.stringify(message)}\n\n`);

    write(': open\n\n');
    const timer = setInterval(() => write(': keepalive\n\n'), KEEPALIVE_MS);
    res.on('close', () => clearInterval(timer));

    const token = req.body.params?._meta?.progressToken;
    if (ArkimeUtil.isString(token) || Number.isFinite(token)) {
      let last = -Infinity;
      req.mcpProgress = (progress, total, text) => {
        if (!Number.isFinite(progress) || progress <= last) { return; } // spec: progress must increase
        last = progress;
        send({
          jsonrpc: '2.0',
          method: 'notifications/progress',
          params: { progressToken: token, progress, total: Number.isFinite(total) ? total : undefined, message: text }
        });
      };
    }

    return {
      end: (message) => {
        clearInterval(timer);
        send(message);
        if (!res.writableEnded) { res.end(); }
      }
    };
  }

  // ----------------------------------------------------------------------------
  static #error (res, httpStatus, id, code, message) {
    res.status(httpStatus);
    res.setHeader('Content-Type', 'application/json');
    return res.send({ jsonrpc: '2.0', id: id ?? null, error: { code, message } });
  }

  // ----------------------------------------------------------------------------
  static #unauthorized (res, serviceName) {
    res.setHeader('WWW-Authenticate', `Bearer realm="${serviceName}"`);
    return MCPServer.#error(res, 401, null, INVALID_REQUEST, 'Unauthorized');
  }

  // ----------------------------------------------------------------------------
  /**
   * Express error middleware turning a json body parse failure into a JSON-RPC
   * parse error. Apps that parse json app wide (viewer does) reject a malformed
   * body long before the mcp router sees it, so this has to be installed right
   * after that parser, not inside the router.
   */
  static parseErrorMiddleware (mountPath = '/mcp') {
    return (err, req, res, next) => {
      if (err && req.url.split('?')[0].replace(/\/$/, '').endsWith(mountPath)) {
        return MCPServer.#error(res, 200, null, PARSE_ERROR, 'Parse error');
      }
      return next(err);
    };
  }

  // ----------------------------------------------------------------------------
  /**
   * Build the authenticate function from the mcpAuthMode config: an ordered
   * list of verifiers, the first one to produce a user wins.
   *
   *   header - trust a username header set by a proxy that already verified the
   *            caller (our Apache/mod_auth_openidc deployment does the gateway
   *            JWT verification and passes the short_id through)
   *   jwt    - verify the Bearer JWT ourselves against a remote JWKS
   *
   * A request carrying a Bearer token is only checked as a jwt when jwt is on,
   * so a token that fails to verify can't fall back to trusting a header.
   *
   * Kept as an array so another verifier can be added later without touching
   * the router.
   */
  static authenticator () {
    const Auth = require('./auth');
    const verifiers = [];

    for (const mode of ArkimeConfig.getArray('mcpAuthMode', 'header')) {
      switch (mode) {
      case 'header':
        MCPServer.#ips = MCPServer.#headerIps(Auth);
        verifiers.push({ mode, verify: req => MCPServer.#headerIpAllowed(req) ? Auth.headerAuth(req) : undefined });
        break;
      case 'jwt':
        verifiers.push({ mode, verify: req => Auth.jwtAuth(req) });
        break;
      case 'regressionTests':
        // Takes the user from a query param, so it must never be reachable
        // outside the test harness
        if (!Auth.regressionTests) {
          console.log('ERROR - mcpAuthMode=regressionTests requires --regressionTests');
          process.exit(1);
        }
        verifiers.push({ mode, verify: req => Auth.regressionTestsAuth(req) });
        break;
      default:
        console.log('ERROR - unknown mcpAuthMode', ArkimeUtil.sanitizeStr(mode), '- must be one of: header, jwt');
        process.exit(1);
      }
    }

    if (verifiers.length === 0) {
      console.log('ERROR - mcpAuthMode is empty, /mcp would reject everything');
      process.exit(1);
    }

    const hasJwt = verifiers.some(v => v.mode === 'jwt');
    return async (req) => {
      const bearer = hasJwt && /^bearer\s/i.test(req.headers.authorization ?? '');
      for (const { mode, verify } of verifiers) {
        if (bearer && mode !== 'jwt') { continue; }
        try {
          const user = await verify(req);
          if (user) { return user; }
        } catch (err) {
          // Try the next verifier, a 401 is only sent once they all decline
          if (ArkimeConfig.debug > 0) { console.log('MCP: verifier declined -', err.message); }
        }
      }
      return undefined;
    };
  }

  // ----------------------------------------------------------------------------
  static #ips;

  /**
   * mcpAllowedIps, the hosts trusted to send the MCP username header. A header is
   * only worth what the proxy that set it is worth, while a JWT is its own
   * credential, so JWT requests aren't checked against it.
   *
   * Unset, it is the proxies the web ui already trusts, userAuthIps, on a header
   * authMode site, and loopback elsewhere, where userAuthIps is who may log in at
   * all. /mcp is mounted before Auth.app() so userAuthIps never applies by itself.
   * @ignore
   */
  static #headerIps (Auth) {
    let list = ArkimeConfig.getArray('mcpAllowedIps', '');
    if (list.length === 0 && Auth.mode?.startsWith('header')) {
      list = ArkimeConfig.getArray('userAuthIps', '');
    }
    if (list.length === 0) {
      list = ['127.0.0.0/8', '::1'];
      console.log('MCP: mcpAllowedIps is not set, only trusting the MCP username header from loopback. Set mcpAllowedIps to the address of the proxy to allow it.');
    }
    return ArkimeUtil.buildIpTrie(list).trie; // validated at config load
  }

  static #headerIpAllowed (req) {
    // Must be the real socket peer, not req.ip: with trust proxy on, req.ip
    // comes from the client-supplied X-Forwarded-For and is spoofable
    const peer = req.socket?.remoteAddress;
    if (peer === undefined) { return false; }
    const ip = peer.includes(':') ? peer : `::ffff:${peer}`;
    const allowed = !!MCPServer.#ips.find(ip);
    // debug only, an unauthenticated peer can trigger this at will
    if (!allowed && ArkimeConfig.debug > 0) {
      console.log('MCP: username header not trusted from', ArkimeUtil.sanitizeStr(ip), '- not in mcpAllowedIps');
    }
    return allowed;
  }

  // ----------------------------------------------------------------------------
  static #webUrlFn;

  /**
   * Build a web ui url from the service's base url, options.webUrl
   *
   * @param {string} path Page within the app, eg 'sessions' or 'settings#views'
   * @param {object} [params] Query string values, undefined/null are dropped
   * @returns {string|undefined} undefined when the service has no base url
   */
  static webUrl (path, params = {}) {
    const base = ArkimeUtil.parseUrl(MCPServer.#webUrlFn?.());
    if (base === undefined) { return undefined; }

    const url = new URL(path.replace(/^\/+/, ''), base.href.replace(/\/*$/, '/'));
    for (const [key, value] of Object.entries(params)) {
      if (value !== undefined && value !== null) { url.searchParams.append(key, String(value)); }
    }
    return url.href;
  }

  // ----------------------------------------------------------------------------
  /**
   * Run an existing express api handler chain in process and return its
   * response, instead of making an http request back to ourselves.
   *
   * Passing the real authenticated req.user through means the handler's own
   * permission middleware (User.checkPermissions, User.checkRole) and the per
   * user forced search expression all still apply, so an MCP caller can never
   * see more than they could in the UI.
   *
   * @param {object} req The authenticated MCP request, used for user/headers
   * @param {function[]} options.handlers The middleware + handler chain to run
   * @param {object} [options.query] req.query for the synthetic request
   * @param {object} [options.params] req.params for the synthetic request
   * @param {object} [options.body] req.body for the synthetic request
   * @param {string} [options.method=POST] req.method for the synthetic request
   * @param {string} [options.url=/] req.url for the synthetic request
   * @param {number} [options.timeout=0] ms before giving up, 0 means no timeout
   * @param {function} [options.onWrite] Called with each res.write chunk as a string
   * @returns {Promise<object>} { status, body, text, timedOut, closed }
   */
  static callApi (req, options) {
    return new Promise((resolve, reject) => {
      const url = options.url ?? '/';

      // Express delivers every query value as a string, and handlers compare
      // against that (buildQuery's date === '-1' for example). Tool arguments
      // arrive as JSON numbers/booleans, so coerce scalars or those checks
      // silently fail.
      const stringifyQuery = (query) => {
        const out = {};
        for (const [key, value] of Object.entries(query)) {
          if (value === undefined) {
            continue;
          } else if (Array.isArray(value)) {
            out[key] = value.map((v) => (v !== null && typeof v === 'object') ? v : String(v));
          } else if (value !== null && typeof value === 'object') {
            out[key] = value;
          } else {
            out[key] = String(value);
          }
        }
        return out;
      };

      // Inherit from the real request so handlers still see headers, ip, etc,
      // but define our overrides as own data properties. Plain assignment would
      // hit express's getter-only accessors (path, query, ...) and throw.
      const own = (value) => ({ value, writable: true, enumerable: true, configurable: true });
      const areq = Object.create(req, {
        method: own(options.method ?? 'POST'),
        url: own(url),
        originalUrl: own(url),
        path: own(url),
        _parsedUrl: own({ pathname: url }),
        query: own(stringifyQuery(options.query ?? {})),
        params: own(options.params ?? {}),
        body: own(options.body ?? {}),
        user: own(req.user),
        settingUser: own(req.settingUser ?? req.user)
      });

      let finished = false;
      let timer;

      const chunks = [];
      let resStatus = 200;

      function done (timedOut, hungUp) {
        if (finished) { return; }
        finished = true;
        clearTimeout(timer);
        req.res?.off('close', onClose);

        // Real express handlers hang audit logging off the finish event
        // (viewer's logAction does), so this must actually fire
        try {
          ares.emit('finish');
        } catch (e) {
          console.log('MCP ERROR - finish listener', e);
        }

        const text = chunks.join('');
        let body;
        try {
          body = text.length ? JSON.parse(text) : undefined;
        } catch (err) {
          body = undefined;
        }
        return resolve({ status: resStatus, body, text, timedOut: !!timedOut, closed: !!hungUp });
      }

      const ares = new EventEmitter();
      Object.assign(ares, {
        locals: {},
        headersSent: false,
        status: (s) => { resStatus = s; return ares; },
        sendStatus: (s) => { resStatus = s; return done(); },
        setHeader: () => ares,
        header: () => ares,
        set: () => ares,
        type: () => ares,
        vary: () => ares,
        cookie: () => ares,
        write: (chunk) => {
          if (chunk !== undefined) {
            const text = chunk.toString();
            chunks.push(text);
            options.onWrite?.(text);
          }
          return true;
        },
        json: (obj) => { chunks.push(JSON.stringify(obj)); return done(); },
        send: (obj) => {
          if (obj !== undefined) {
            chunks.push(typeof obj === 'string' || Buffer.isBuffer(obj) ? obj.toString() : JSON.stringify(obj));
          }
          return done();
        },
        end: (chunk) => { if (chunk !== undefined) { chunks.push(chunk.toString()); } return done(); }
        // NB: no on/once/removeListener overrides here, the real EventEmitter
        // ones must survive so 'finish' listeners (audit logging) actually run
      });
      ares.serverError = ArkimeUtil.serverError;

      // Our own timeout, or the caller hanging up, ends the api call: the handler
      // sees close and stops rather than running on to its own timeout for a
      // result nobody will read. Whatever it wrote so far is still returned
      function stop (timedOut, hungUp) {
        if (finished) { return; }
        ares.destroyed = true;
        ares.emit('close');
        return done(timedOut, hungUp);
      }

      function onClose () { return stop(false, true); }

      if (options.timeout) {
        timer = setTimeout(() => stop(true, false), options.timeout);
      }

      if (req.res?.destroyed) {
        ares.destroyed = true;
        return done(false, true);
      }
      req.res?.once('close', onClose);

      // Walk the handler chain the way express would
      const handlers = options.handlers;
      let i = 0;
      function next (err) {
        if (err) { return reject(err); }
        if (finished) { return; }
        if (i >= handlers.length) { return done(); }
        const handler = handlers[i++];
        try {
          const ret = handler(areq, ares, next);
          if (ret?.catch) { ret.catch(reject); }
        } catch (e) {
          return reject(e);
        }
      }
      next();
    });
  }

  // ----------------------------------------------------------------------------
  /**
   * callApi, but fail the tool call when the api answered with an error. Most
   * tools want this, the ones that need the raw response use callApi directly.
   */
  static async callApiOrThrow (req, options) {
    let result;
    try {
      result = await MCPServer.callApi(req, options);
    } catch (err) {
      throw new MCPToolError(`Request failed: ${err.message}`);
    }

    if (result.closed) { throw new MCPToolError('Client disconnected'); }
    if (result.timedOut) { throw new MCPToolError(`Request timed out after ${options.timeout}ms`); }

    if (result.status >= 400 || result.body?.success === false) {
      throw new MCPToolError(result.body?.text ?? `Request failed with status ${result.status}`);
    }

    // Session queries answer 200 with an `error` string when the search
    // expression won't parse. Left alone that reads as "no matching traffic",
    // which is a far worse answer than "your query was malformed".
    if (ArkimeUtil.isString(result.body?.error)) {
      throw new MCPToolError(result.body.error);
    }

    return result.body;
  }
}

/******************************************************************************/
/* Internal: a JSON-RPC level failure, as opposed to a tool level one */
class MCPRPCError extends Error {
  constructor (code, message) {
    super(message);
    this.code = code;
  }
}

module.exports = MCPServer;
module.exports.MCPToolError = MCPToolError;
module.exports.PROTOCOL_VERSIONS = PROTOCOL_VERSIONS;
