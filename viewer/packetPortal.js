/******************************************************************************/
/* packetPortal.js -- second viewer-to-viewer transport
 *
 * A long-lived connection that an (often unreachable) "dialer" viewer opens
 * outbound to an "acceptor" viewer. The acceptor can then send requests back
 * down that connection, in the reverse of the direction it was dialed.
 *
 * Mechanics:
 *   1. The dialer sends an HTTP Upgrade request (Upgrade: arkime-portal) to the
 *      acceptor's normal viewer port, carrying an x-arkime-auth token that
 *      names the dialer's node. This solves reachability + identity and reuses
 *      the existing listener/TLS (Express never sees 'upgrade' requests).
 *   2. On the upgraded socket the roles are reversed relative to who dialed:
 *      the dialer runs an HTTP/2 *server* session, the acceptor runs an HTTP/2
 *      *client* session. Because Node lets either role attach to an existing
 *      socket, the acceptor (which only accepted the TCP connection) can now
 *      open request streams to the dialer.
 *   3. Each logical request is one HTTP/2 stream carrying an ordinary HTTP/1.1
 *      conversation in its DATA frames, which is what lets the existing Express
 *      app and node's own http client drive it. HTTP/2 is here for its stream
 *      multiplexing and per stream flow control: one connection survives NAT,
 *      and a slow pcap download cannot stall the other requests on it. Each
 *      stream is wrapped in an H2Socket (see below) to look like a socket, since
 *      http core cannot write to an Http2Stream directly.
 *
 *      The dialer feeds each wrapped stream into the existing Express app via
 *      http.createServer(app).emit('connection', socket) -- Express, its
 *      middleware, and the existing x-arkime-auth S2S check all run unchanged,
 *      behind a gate (see #gate) that requires a valid s2s token on everything
 *      arriving over a portal, including routes that need no auth normally.
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const fs = require('fs');
const streamLib = require('stream');
const http = require('http');
const https = require('https');
const http2 = require('http2');
const cryptoLib = require('crypto');
const basicAuth = require('basic-auth');
const Config = require('./config.js');
const Auth = require('../common/auth');
const ArkimeUtil = require('../common/arkimeUtil');
const ArkimeConfig = require('../common/arkimeConfig');

const PORTAL_PATH = '/packetPortal';
const USERS_PATH = '/packetPortal/users';
const USERS_TIMEOUT = 15 * 1000;
const MAX_USERS_ANSWER = 64 * 1024 * 1024;
const PORTAL_USER = 'packetPortal';
const UPGRADE_TOKEN = 'arkime-portal';
const REQUEST_TIMEOUT = 20 * 60 * 1000;
const HANDSHAKE_TIMEOUT = 30 * 1000;
const PING_INTERVAL = 30 * 1000;
// h2 flow control receive windows. The per stream window caps how much any one
// transfer can have in flight, so a big pcap download cannot hog the portal;
// the session window is the pool all streams share, sized so ~8 streams can
// run at full per stream rate before anyone waits on it. Node's 64KB defaults
// would otherwise cap the whole portal at ~64KB per round trip.
const STREAM_WINDOW = 128 * 1024;
const SESSION_WINDOW = 1024 * 1024;

// ----------------------------------------------------------------------------
/**
 * An Http2Stream dressed up as a socket, so node's http client and server will
 * drive it: `server.emit('connection', h2socket)` runs the real Express app on
 * one, and an http.Agent whose createConnection returns one lets an ordinary
 * http.request() talk over a portal.
 *
 * http core cannot use an Http2Stream directly because it hands the socket
 * buffers it is free to reuse the moment write() returns, and an Http2Stream
 * serializes later -- which corrupts the bytes. That is the only real
 * incompatibility, and copying in _write settles it. Everything else here is
 * plumbing to look enough like a net.Socket.
 * @ignore
 */
class H2Socket extends streamLib.Duplex {
  #h2;
  #client;
  #timeoutMs = 0;

  constructor (h2stream, { client = false } = {}) {
    super({
      // net.Socket semantics: when the peer stops sending, end our write side
      // too. A bare Duplex is half open by default, which would leave both ends
      // of a finished request waiting on each other.
      allowHalfOpen: false,
      writableHighWaterMark: 64 * 1024
    });

    this.#h2 = h2stream;
    this.#client = client;

    // There is no socket under this, so the address is invented. Loopback
    // specifically, because Auth.#checkIps runs before the s2s narrowing and
    // would reject portal requests wherever userAuthIps is set explicitly or
    // defaults to loopback (the header auth modes). It is evidence of nothing --
    // what marks these requests untrustworthy is arkimePacketPortal.
    this.remoteAddress = '127.0.0.1';
    this.remotePort = 0;
    this.remoteFamily = 'IPv4';
    this.localAddress = '127.0.0.1';
    this.localPort = 0;

    h2stream.on('data', (chunk) => {
      this.#touch();
      // h2 has its own flow control, so pausing it here applies real
      // backpressure to the peer rather than buffering without bound
      if (this.push(chunk) === false) { h2stream.pause(); }
    });
    h2stream.on('end', () => this.push(null));
    h2stream.on('error', (err) => this.destroy(err));
    h2stream.on('close', () => {
      if (!this.destroyed) { this.push(null); }
    });
  }

  _write (chunk, enc, cb) {
    this.#touch();
    if (chunk.length === 0) { return cb(); } // http core does this, h2 dislikes it
    // copy: the buffer we were handed may be reused before h2 serializes it
    this.#h2.write(Buffer.from(chunk), cb);
  }

  _final (cb) {
    if (!this.#h2.destroyed && !this.#h2.writableEnded) { this.#h2.end(); }
    cb();
  }

  _read () {
    this.#h2.resume();
  }

  _destroy (err, cb) {
    clearTimeout(this._portalTimer);

    if (err) {
      this.#h2.destroy(err);
    } else if (this.#client && !this.#h2.destroyed && !this.#h2.readableEnded) {
      // Nobody will read the rest of the answer, which would hold the stream and its part of the portal's memory
      this.#h2.close(http2.constants.NGHTTP2_CANCEL);
    } else if (!this.#h2.destroyed && !this.#h2.writableEnded) {
      // End rather than destroy: a clean teardown must not discard bytes the h2
      // stream is still flushing, which is exactly what truncates a large pcap
      // download to a slow client.
      this.#h2.end();
    }

    cb(err);
  }

  // --------------------------------------------------------------------------
  // A socket timeout is an IDLE timeout: net.Socket restarts it on every read
  // and write. A plain deadline instead would kill a pcap download that is
  // transferring perfectly happily, just for taking longer than the timeout.
  #touch () {
    if (this.#timeoutMs <= 0) { return; }
    clearTimeout(this._portalTimer);
    this._portalTimer = setTimeout(() => this.emit('timeout'), this.#timeoutMs);
    if (this._portalTimer.unref) { this._portalTimer.unref(); }
  }

  // --------------------------------------------------------------------------
  // The rest of what http core expects a socket to have
  setTimeout (ms, cb) {
    this.#timeoutMs = ms > 0 ? ms : 0;
    clearTimeout(this._portalTimer);
    this.#touch();
    if (cb) { this.once('timeout', cb); }
    return this;
  }

  setNoDelay () { return this; }
  setKeepAlive () { return this; }
  address () { return { address: this.remoteAddress, port: this.remotePort, family: this.remoteFamily }; }
  ref () { return this; }
  unref () { return this; }

  // net.Socket ends, then destroys once the write side has flushed. Destroying
  // outright here would drop whatever the h2 stream has not sent yet.
  destroySoon () {
    if (this.writable) { this.end(); } else { this.destroy(); }
  }
}

class PacketPortal {
  // acceptor side: node name -> { session, timer } for every live inbound portal
  static #portals = new Map();
  // acceptor side: node name -> ms timestamp of its last portal activity. Such a
  // node is behind NAT and CANNOT be dialed directly, so while it is known-reverse
  // we never fall back to a direct connection -- we use the portal or wait for it
  // to come back. Entries expire (packetPortalReverseTTLMinutes) so a node that
  // legitimately stops using portals becomes directly dialable again instead of
  // being unreachable until this viewer restarts.
  static #reverseNodes = new Map();
  // acceptor side: node name -> Set of resolve fns waiting for a (re)connect
  static #waiters = new Map();
  // acceptor side: per node { pass, ip } from [packetportal-nodes], falling back
  // to [esproxy-sensors] so a deployment that already authenticates its sensors
  // to esProxy gets the same per node identity here with no new config.
  static #nodes = {};
  // Was either section present? If so it is an allow list: an unlisted node can
  // never open a portal.
  static #nodesConfigured = false;
  // acceptor side: node name -> source ip, pinned on first sight. Only used for
  // nodes with no configured pass/ip (see #checkNode). In memory only, so a
  // restart re-opens the first-sight window for every node at once.
  static #pinnedIps = new Map();
  // dialer side: shared http1 server (wraps the Express app) fed inbound streams
  static #innerServer;
  // dialer side: shared h2 server that accepts inbound streams from acceptors
  static #dialerH2Server;
  // acceptor side: shared agent whose createConnection opens a portal stream
  static #agent;
  static #listenEnabled = false;
  static #shared = false; // portals come in on the main viewer port
  // acceptor side: answers USERS_PATH, set by portalUsers.js when packetPortalUsers is on
  static usersHandler;
  // dialer side: keeps the connections for users requests open
  static #usersAgent;
  static #initialized = false;
  static #onRegister;

  // fn(node) is called each time a node's portal connects
  static onRegister (fn) { PacketPortal.#onRegister = fn; }
  static #hostnameRE = /^(?:[a-zA-Z0-9._-]+|\[[0-9a-fA-F:]+\])$/;

  // --------------------------------------------------------------------------
  // Called once at viewer startup with the Express app and the main viewer
  // server. Builds the dialer-side servers, starts dialing any configured
  // acceptors, and (for an acceptor) starts listening for inbound portals --
  // either on a dedicated port or, in shared mode, on the main viewer port.
  static init (app, mainServer) {
    if (PacketPortal.#initialized) { return; }
    PacketPortal.#initialized = true;

    // Inner HTTP/1.1 server sharing the same Express app. Never .listen()s; it
    // only ever receives sockets via emit('connection'). Used on the DIALER to
    // serve requests that arrive over a portal, behind the s2s gate.
    PacketPortal.#innerServer = http.createServer(PacketPortal.#gate(app));
    PacketPortal.#innerServer.setTimeout(REQUEST_TIMEOUT);

    // DIALER h2 server: each inbound stream is one HTTP/1.1 request.
    // node never gives back what a cancelled stream had queued, so the default 10MB is used up after about 160 of them and
    // it refuses all others. H2Socket already limits what each stream really holds.
    PacketPortal.#dialerH2Server = http2.createServer({ maxSessionMemory: 1000, settings: { initialWindowSize: STREAM_WINDOW } });
    PacketPortal.#dialerH2Server.on('stream', PacketPortal.#onDialerStream);
    PacketPortal.#dialerH2Server.on('session', (session) => {
      session.on('error', (e) => console.log('packetPortal: dialer session error', e.message));
      PacketPortal.#setSessionWindow(session);
      PacketPortal.#watchAcceptorLiveness(session);
    });

    for (const target of Config.getArray('packetPortalConnect', '')) {
      const t = target.trim();
      if (t.length > 0) { PacketPortal.#startDialer(t); }
    }

    // Per node credentials for inbound portals. [packetportal-nodes] wins,
    // [esproxy-sensors] is the fallback -- same 'pass:X;ip:A,B' shape, and a
    // deployment locking sensors down at esProxy wants the same list here.
    // Whether the section had any entries at all is what makes it an allow list,
    // so dropping the unusable ones below can never turn the allow list off.
    const nodes = Config.configMap('packetportal-nodes', 'esproxy-sensors');
    const lines = ArkimeConfig.getSection('packetportal-nodes') ?? ArkimeConfig.getSection('esproxy-sensors') ?? {};
    PacketPortal.#nodesConfigured = Object.keys(nodes).length > 0;
    PacketPortal.#nodes = {};

    for (const nodeName of Object.keys(nodes)) {
      const entry = nodes[nodeName];
      // A misspelled or empty pass next to an ip would otherwise leave just the ip checked
      const bad = Object.keys(entry).find(key => !['pass', 'ip', 'host'].includes(key)) ??
        lines[nodeName].split(';').find(part => part.trim() && !part.includes(':')) ??
        (entry.pass !== undefined && (!ArkimeUtil.isString(entry.pass) || entry.pass === '') ? 'pass' : undefined);
      if (bad !== undefined) {
        // Not which part, it may be a password
        console.log(`WARNING - packetPortal: ignoring node '${ArkimeUtil.sanitizeStr(nodeName)}', its entry has a part that isn't a usable pass:, ip: or host:; it will not be allowed to open a portal`);
        continue;
      }
      if (typeof entry.ip === 'string') {
        entry.ip = entry.ip.split(',').map(s => s.trim()).filter(s => s.length > 0);
      }
      // 'ip:' with nothing after it, or a bare 'ip' flag (which parses to true),
      // must not survive as an unmatchable list -- #checkNode would then reject
      // the node on source ip forever, even with a correct pass.
      if (!Array.isArray(entry.ip) || entry.ip.length === 0) { delete entry.ip; }
      // An entry with neither is no better than no entry at all -- it would fall
      // through to trust on first use, silently, for a node the admin believes
      // they configured. Drop it so it is rejected instead.
      if (entry.pass === undefined && entry.ip === undefined) {
        console.log(`WARNING - packetPortal: ignoring node '${ArkimeUtil.sanitizeStr(nodeName)}', it has no pass or ip; it will not be allowed to open a portal`);
        continue;
      }
      // A name that resolves to something on Object.prototype can never be a real
      // node, and looking it up would find an inherited value instead of an entry
      if (ArkimeUtil.isPP(nodeName)) {
        console.log(`WARNING - packetPortal: ignoring node '${ArkimeUtil.sanitizeStr(nodeName)}', it is not a usable node name`);
        continue;
      }
      PacketPortal.#nodes[nodeName] = entry;
    }

    // ACCEPTOR listener. A dedicated port is recommended when the main viewer
    // port is fronted by a proxy, uses header auth, or is IP locked down --
    // none of which suit dialers coming from behind NAT. The portal is still
    // protected by the serverSecret handshake (and TLS when key/cert are set).
    const portalPort = Config.get('packetPortalPort');
    if (portalPort || Config.get('packetPortalListen', false)) {
      if (PacketPortal.#nodesConfigured) {
        console.log(`packetPortal: authenticating inbound portals against ${Object.keys(PacketPortal.#nodes).length} configured node(s)`);
      } else {
        console.log('packetPortal: no [packetportal-nodes] or [esproxy-sensors] section - each node will be pinned to the source ip it first connects from; add a per node pass to authenticate properly');
      }
    }

    if (portalPort) {
      PacketPortal.#listenEnabled = true;
      PacketPortal.#startAcceptorPort(portalPort, Config.get('packetPortalHost', undefined));
    } else if (Config.get('packetPortalListen', false)) {
      // Shared mode: accept portals on the existing viewer listener.
      PacketPortal.#listenEnabled = true;
      PacketPortal.#shared = true;
      if (mainServer) {
        mainServer.on('upgrade', (req, socket, head) => PacketPortal.handleUpgrade(req, socket, head));
      }
    }
  }

  // --------------------------------------------------------------------------
  // ACCEPTOR: stand up a dedicated listener that only accepts portal upgrades.
  // Reuses the viewer's key/cert for TLS when configured. Independent of the
  // main viewer server, including its own cert watch so a rotated cert is
  // picked up here too instead of being served until the viewer restarts.
  static #startAcceptorPort (port, host) {
    const reject = (req, res) => {
      if (PacketPortal.usersHandler && req.url === USERS_PATH) { return PacketPortal.usersHandler(req, res); }
      res.statusCode = 404;
      res.end('packet portal endpoint\n');
    };

    let server;
    // TLS is optional and independent of the main viewer. Use portal-specific
    // key/cert when given (the usual case: the viewer itself is behind a
    // TLS-terminating proxy and has no cert of its own), else fall back to the
    // viewer's key/cert, else listen plain. Plain leaves pcap in the clear -
    // only use it on a trusted network; the serverSecret handshake still applies.
    const keyFile = Config.get('packetPortalKeyFile', ArkimeConfig.get('keyFile'));
    const certFile = Config.get('packetPortalCertFile', ArkimeConfig.get('certFile'));
    if (keyFile && certFile) {
      server = https.createServer({
        key: fs.readFileSync(keyFile),
        cert: fs.readFileSync(certFile),
        secureOptions: cryptoLib.constants.SSL_OP_NO_TLSv1
      }, reject);
      ArkimeUtil.watchCertFiles(server, keyFile, certFile);
    } else {
      server = http.createServer(reject);
      console.log('packetPortal: dedicated port is PLAIN (no TLS) - set packetPortalKeyFile/packetPortalCertFile for encryption');
    }

    server.setTimeout(REQUEST_TIMEOUT);
    server.on('upgrade', (req, socket, head) => PacketPortal.handleUpgrade(req, socket, head));
    let listening = false;
    server.on('error', (e) => {
      // Fatal only at startup. Once listening, a runtime error (EMFILE during
      // an accept, say) must not take the whole viewer down with it.
      if (listening) {
        console.log('packetPortal: portal listener error -', e.message);
        return;
      }
      console.log(`packetPortal: cannot listen for portals on ${host ?? '*'}:${port} -`, e.message);
      process.exit(1);
    });
    server.on('listening', () => {
      listening = true;
      console.log(`packetPortal: listening for inbound portals on ${host ?? '*'} port ${port}`);
    });
    server.listen({ port, host });
  }

  // --------------------------------------------------------------------------
  // ACCEPTOR: return a live h2 client session for node, or null. Callers set it
  // on the outbound request options as packetPortalSession and use agent().
  static get (node) {
    if (Array.isArray(node)) { node = node[0]; }
    const t = PacketPortal.#portals.get(node);
    if (!t) { return null; }
    if (t.session.destroyed || t.session.closed) {
      if (t.timer) { clearInterval(t.timer); }
      PacketPortal.#portals.delete(node);
      return null;
    }
    return t.session;
  }

  // --------------------------------------------------------------------------
  // ACCEPTOR: has this node recently connected via a packet portal? If so it is
  // unreachable directly and callers must not fall back to a direct connection.
  // Goes stale after packetPortalReverseTTLMinutes of no portal so a node that
  // moves back to being directly dialable recovers on its own.
  static isReverse (node) {
    if (Array.isArray(node)) { node = node[0]; }
    const last = PacketPortal.#reverseNodes.get(node);
    if (last === undefined) { return false; }
    if (Date.now() - last > PacketPortal.#reverseTTL()) {
      PacketPortal.#reverseNodes.delete(node);
      console.log(`packetPortal: node ${node} has had no portal for ${Config.get('packetPortalReverseTTLMinutes', 60)} minutes, allowing direct connections again`);
      return false;
    }
    return true;
  }

  // --------------------------------------------------------------------------
  static #reverseTTL () {
    const mins = +Config.get('packetPortalReverseTTLMinutes', 60);
    return (isNaN(mins) || mins <= 0 ? 60 : mins) * 60000;
  }

  // --------------------------------------------------------------------------
  // ACCEPTOR: node names with a currently live inbound portal. Used by the
  // regressionTests status endpoint.
  static connectedNodes () {
    const nodes = [];
    for (const [node, entry] of PacketPortal.#portals) {
      if (!entry.session.destroyed && !entry.session.closed) { nodes.push(node); }
    }
    return nodes;
  }

  // --------------------------------------------------------------------------
  // ACCEPTOR: resolve a live session for node, waiting up to timeoutMs for a
  // packet portal to (re)connect. Resolves the session, or null if the node is
  // not a reverse node (caller may then dial directly) or the wait expired.
  static getOrWait (node, timeoutMs) {
    if (Array.isArray(node)) { node = node[0]; }
    const existing = PacketPortal.get(node);
    if (existing) { return Promise.resolve(existing); }
    if (!PacketPortal.isReverse(node)) { return Promise.resolve(null); }

    return new Promise((resolve) => {
      let set = PacketPortal.#waiters.get(node);
      if (!set) { set = new Set(); PacketPortal.#waiters.set(node, set); }

      const waiter = (session) => { clearTimeout(timer); resolve(session); };
      const timer = setTimeout(() => {
        set.delete(waiter);
        if (set.size === 0) { PacketPortal.#waiters.delete(node); }
        resolve(null);
      }, timeoutMs);
      if (timer.unref) { timer.unref(); }
      set.add(waiter);

      // Cover the race where a portal registered between get() and add().
      const now = PacketPortal.get(node);
      if (now) { set.delete(waiter); clearTimeout(timer); resolve(now); }
    });
  }

  // --------------------------------------------------------------------------
  // ACCEPTOR: shared http.Agent that turns each outbound request into a fresh
  // portal stream. The caller puts the portal session on
  // options.packetPortalSession; createConnection wraps a new stream on it in an
  // H2Socket, which is all http core needs to treat it as a connection.
  static get agent () {
    if (!PacketPortal.#agent) {
      PacketPortal.#agent = new http.Agent({ keepAlive: false, maxSockets: Infinity });
      PacketPortal.#agent.createConnection = (options, cb) => {
        const session = options.packetPortalSession;
        if (!session || session.destroyed || session.closed) {
          cb(new Error('packetPortal session is gone'));
          return;
        }
        // request() throws once the session is gone, and the checks above cannot
        // rule that out -- the portal can die between them and here. Letting it
        // throw escapes createConnection, which surfaces as an unhandled
        // rejection and leaves the request hanging forever instead of failing.
        let stream;
        try {
          stream = session.request({
            ':method': 'POST',
            ':scheme': 'http',
            ':authority': 'arkime-portal.invalid',
            ':path': '/'
          });
        } catch (err) {
          cb(err);
          return;
        }

        stream.on('error', () => {});
        cb(null, new H2Socket(stream, { client: true }));
      };
    }
    return PacketPortal.#agent;
  }

  // --------------------------------------------------------------------------
  // ACCEPTOR: handle a viewer-port 'upgrade' event. Validates the dialer's
  // identity, replies 101, and attaches an h2 client session to the socket.
  static handleUpgrade (req, socket, head) {
    // Every path below can destroy the socket, so swallow its errors first
    socket.on('error', () => {});

    // Only the arkime-portal upgrade is ours. Anything else (h2c, websocket,
    // ...) has never been supported by the viewer; Node closed such upgrades by
    // default when there was no 'upgrade' listener, so preserve that exactly.
    // Normal clients (including HTTP/2 via ALPN) never take the upgrade path.
    if ((req.headers.upgrade ?? '').toLowerCase() !== UPGRADE_TOKEN) {
      socket.destroy();
      return;
    }

    if (!PacketPortal.#listenEnabled) { socket.destroy(); return; }

    const { node, obj, error } = PacketPortal.authenticate(req);
    // Only a token made to open a portal. A proxy may have added a webBasePath in front of the path
    if (error || obj.user !== PORTAL_USER || req.method !== 'GET' || !obj.path.endsWith(PORTAL_PATH)) {
      console.log('packetPortal: rejecting upgrade -', error ?? `node '${node}' token is not for a portal`);
      socket.destroy();
      return;
    }

    socket.setTimeout(0);
    if (head && head.length > 0) { socket.unshift(head); }

    // Attach h2 only once the 101 has flushed -- a write still queued when http2
    // takes the socket aborts the process on teardown over TLS (nodejs/node#24037)
    socket.write('HTTP/1.1 101 Switching Protocols\r\n' +
                 'Upgrade: ' + UPGRADE_TOKEN + '\r\n' +
                 'Connection: Upgrade\r\n\r\n', (err) => {
      if (err || socket.destroyed) { socket.destroy(); return; }
      PacketPortal.#registerPortal(node, socket, req);
    });
  }

  // --------------------------------------------------------------------------
  // ACCEPTOR: which node a request a dialer makes is from. Returns { node, obj },
  // obj is its s2s token, or { error }.
  static authenticate (req) {
    // The claimed node name travels in the clear so an unknown, unauthorized or
    // wrong-source peer is turned away BEFORE auth2obj, whose pbkdf2 costs ~100ms
    // of blocking event loop per unseen salt. It is only a claim at this point;
    // #checkNode is what decides whether this peer may make it.
    const node = req.headers['x-arkime-node'];
    if (!ArkimeUtil.isString(node) || !PacketPortal.#hostnameRE.test(node) || ArkimeUtil.isPP(node)) {
      return { error: 'missing or bad x-arkime-node' };
    }

    const nodeError = PacketPortal.#checkNode(node, req);
    if (nodeError) { return { error: `node '${node}' ${nodeError}` }; }

    const { obj, error } = Auth.parseS2SRequest(req);
    if (error) { return { error: `node '${node}' ${error}` }; }

    // The signed token must agree with the cleartext claim we authenticated
    if (obj.node !== node) {
      return { error: `x-arkime-node '${node}' does not match token node '${ArkimeUtil.sanitizeLine(obj.node)}'` };
    }

    // Fully authenticated -- now it is safe to record a trust-on-first-use pin
    PacketPortal.#pinNode(node, req);
    return { node, obj };
  }

  // --------------------------------------------------------------------------
  // ACCEPTOR: express middleware for the users requests in shared mode. Goes
  // before the body parsers, only an authenticated node gets its body read.
  static usersMiddleware (req, res, next) {
    if (!PacketPortal.#shared || !PacketPortal.usersHandler || req.url !== USERS_PATH) { return next(); }
    return PacketPortal.usersHandler(req, res);
  }

  // --------------------------------------------------------------------------
  // ACCEPTOR: 101 is on the wire, attach the h2 client session and register it.
  static #registerPortal (node, socket, req) {
    const session = http2.connect('http://arkime-portal.invalid', {
      settings: { initialWindowSize: STREAM_WINDOW },
      createConnection: () => socket
    });
    // pcap responses flow dialer -> acceptor, so this side's windows are the
    // ones that govern download throughput
    PacketPortal.#setSessionWindow(session);
    session.on('error', (e) => console.log(`packetPortal: client session error for ${node} -`, e.message));
    // A server's sockets are half open, without this a node that went away is only noticed by the keepalive
    socket.once('end', () => session.destroy());
    session.on('close', () => {
      const entry = PacketPortal.#portals.get(node);
      if (entry?.session === session) {
        if (entry.timer) { clearInterval(entry.timer); }
        PacketPortal.#portals.delete(node);
        // Restart the reverse TTL from the disconnect, not from the connect
        PacketPortal.#reverseNodes.set(node, Date.now());
        console.log(`packetPortal: portal for node ${node} closed`);
      }
    });

    const prev = PacketPortal.#portals.get(node);
    if (prev && prev.session !== session) {
      if (prev.timer) { clearInterval(prev.timer); }
      // close() waits for the peer, one that never answers would keep its socket
      prev.session.destroy();
    }

    // Periodically call the viewer's existing no-auth /health endpoint over the
    // portal so idle NAT / firewall / proxy mappings don't drop the connection,
    // and so a dead portal is detected -- a failed keepalive tears it down,
    // prompting the dialer to reconnect.
    let timer;
    const keepAliveSecs = Config.get('packetPortalKeepAliveSeconds', 30);
    if (keepAliveSecs > 0) {
      timer = setInterval(() => PacketPortal.#sendKeepAlive(node, session), keepAliveSecs * 1000);
      if (timer.unref) { timer.unref(); }
    }

    PacketPortal.#portals.set(node, { session, timer });
    PacketPortal.#reverseNodes.set(node, Date.now());
    console.log(`packetPortal: registered inbound portal for node ${node} from ${PacketPortal.#peerIp(req)}`);

    PacketPortal.#onRegister?.(node);

    // Wake anything waiting for this node's portal to (re)connect.
    const waiters = PacketPortal.#waiters.get(node);
    if (waiters) {
      PacketPortal.#waiters.delete(node);
      for (const waiter of waiters) { waiter(session); }
    }
  }

  // --------------------------------------------------------------------------
  // ACCEPTOR: decide whether this peer may open a portal AS node. Returns an
  // error string to reject with, or undefined to allow.
  //
  // A valid x-arkime-auth token only proves the peer holds serverSecret, which
  // every node in the deployment has -- on its own it would let any one of them
  // claim (and so hijack or deny) any other node's traffic. This is what binds
  // the claim to the peer.
  static #checkNode (node, req) {
    // Own properties only. A plain [] lookup with a name like __proto__ or
    // constructor finds something on Object.prototype, which is not undefined and
    // so would sail past the allow list check below with no pass and no ip.
    const entry = Object.hasOwn(PacketPortal.#nodes, node) ? PacketPortal.#nodes[node] : undefined;

    // A configured section is an allow list, so an unlisted node is never ok
    if (PacketPortal.#nodesConfigured && entry === undefined) {
      return 'not in [packetportal-nodes]/[esproxy-sensors]';
    }

    const ip = PacketPortal.#peerIp(req);
    if (ip === undefined) { return 'no source ip'; }

    let authenticated = false;

    if (entry?.pass !== undefined) {
      const creds = basicAuth(req);
      if (!creds) { return 'no credentials supplied'; }
      if (creds.name !== node) { return `credentials are for '${ArkimeUtil.sanitizeLine(creds.name)}' not '${node}'`; }
      // hmac both sides so timingSafeEqual gets equal length buffers
      const expected = cryptoLib.createHmac('sha256', 'compare').update(entry.pass).digest();
      const got = cryptoLib.createHmac('sha256', 'compare').update(creds.pass).digest();
      if (!cryptoLib.timingSafeEqual(expected, got)) { return 'incorrect password'; }
      authenticated = true;
    }

    if (entry?.ip !== undefined) {
      if (!entry.ip.includes(ip)) { return `source ip ${ip} not allowed`; }
      authenticated = true;
    }

    if (authenticated) { return undefined; }

    // Nothing configured for this node, so trust on first use: require later
    // portals to come from the source ip the first one did. Only the mismatch
    // REJECTION lives here -- the pin itself is written in #pinNode, after the
    // s2s token validates. Writing it here, before any auth, would let anyone
    // with no serverSecret at all pin a node name to their own ip, locking the
    // real node out (and grow #pinnedIps without bound).
    const pinned = PacketPortal.#pinnedIps.get(node);
    if (pinned !== undefined && pinned !== ip) { return `source ip ${ip} does not match pinned ${pinned}`; }
    return undefined;
  }

  // --------------------------------------------------------------------------
  // ACCEPTOR: pin an unconfigured node to the source ip it first connected
  // from. Called only once the peer's s2s token has validated. Weaker than a
  // pass -- an attacker holding the serverSecret who gets in before the real
  // node does wins the pin -- but it keeps a no-config deployment from letting
  // any node claim any other.
  static #pinNode (node, req) {
    if (Object.hasOwn(PacketPortal.#nodes, node)) { return; } // authenticated by config, no pin
    if (PacketPortal.#pinnedIps.has(node)) { return; }
    const ip = PacketPortal.#peerIp(req);
    if (ip === undefined) { return; }
    PacketPortal.#pinnedIps.set(node, ip);
    console.log(`packetPortal: pinning node '${node}' to source ip ${ip}; set a pass for it in [packetportal-nodes] to authenticate properly`);
  }

  // --------------------------------------------------------------------------
  // Grow a session's shared connection receive window to SESSION_WINDOW.
  // setLocalWindowSize throws before the session finishes connecting (and on a
  // destroyed one), so defer or swallow as needed.
  static #setSessionWindow (session) {
    const grow = () => {
      try { session.setLocalWindowSize(SESSION_WINDOW); } catch (e) { /* session already gone */ }
    };
    if (session.connecting) { session.once('connect', grow); } else { grow(); }
  }

  // --------------------------------------------------------------------------
  // DIALER: the acceptor's keepalives are the only traffic on an idle portal,
  // and nothing on this side notices if they stop -- a silently dead peer
  // (machine crash, network partition, NAT rebind) would leave the dialer
  // believing it is connected forever, never redialing. h2 PINGs are answered
  // by any live peer regardless of how its keepalive is configured; one
  // unanswered interval tears the session down, which closes the socket and
  // triggers the dialer's reconnect.
  static #watchAcceptorLiveness (session) {
    let outstanding = false;
    const timer = setInterval(() => {
      if (session.destroyed) { clearInterval(timer); return; }
      if (outstanding) {
        console.log('packetPortal: acceptor stopped answering pings; closing portal');
        session.destroy(new Error('ping timeout'));
        return;
      }
      outstanding = true;
      try {
        session.ping(() => { outstanding = false; });
      } catch (e) {
        session.destroy();
      }
    }, PING_INTERVAL);
    if (timer.unref) { timer.unref(); }
    session.on('close', () => clearInterval(timer));
  }

  // --------------------------------------------------------------------------
  // Real socket peer, never a header -- an x-forwarded-for is the peer's to set.
  static #peerIp (req) {
    const ip = req.socket?.remoteAddress;
    if (ip === undefined) { return undefined; }
    return ip.startsWith('::ffff:') ? ip.substring(7) : ip;
  }

  // --------------------------------------------------------------------------
  // Strip any user:pass before a packetPortalConnect target reaches the log
  static #redact (target) {
    try {
      const u = new URL(target);
      if (u.username || u.password) { u.username = ''; u.password = ''; return u.toString(); }
    } catch (e) { /* not a url, so redact by hand below */ }
    return target.includes('@') ? `<redacted>${target.slice(target.lastIndexOf('@'))}` : target;
  }

  // --------------------------------------------------------------------------
  // ACCEPTOR: send one keepalive request over a portal. A failure closes the
  // session, which the dialer notices and reconnects.
  static #sendKeepAlive (node, session) {
    if (session.destroyed || session.closed) { return; }

    const options = {
      method: 'GET',
      agent: PacketPortal.agent,
      packetPortalSession: session,
      timeout: 30000,
      // /health needs no auth over a normal connection, but the dialer requires
      // an s2s token on everything arriving over a portal (see #gate)
      headers: {
        'x-arkime-auth': Auth.obj2auth({
          date: Date.now(),
          user: PORTAL_USER,
          node,
          path: '/health',
          method: 'GET'
        })
      }
    };

    const req = http.request('http://arkime-portal.invalid/health', options, (res) => {
      res.resume(); // drain and discard
    });
    req.on('timeout', () => req.destroy(new Error('timeout')));
    req.on('error', (e) => {
      console.log(`packetPortal: keepalive to ${node} failed (${e.message}); closing portal`);
      session.destroy();
    });
    req.end();
  }

  // --------------------------------------------------------------------------
  // DIALER: gate every request arriving over a portal on a valid s2s token,
  // before the app sees it.
  //
  // The peer is remote but reaches us on a synthetic socket carrying a stand-in
  // loopback address, so any check based on the source ip (userAuthIps,
  // mcpAllowedIps) or on a header a proxy would normally set (userNameHeader)
  // would wrongly trust it. Auth.doAuth knows about this (see arkimePacketPortal), but routes
  // mounted before Auth.app() -- /mcp with its own header auth, pre-auth
  // /plugin/*, /health, the parliament and eshealth endpoints -- never reach it.
  // Nothing legitimately arrives over a portal without a token, so require one
  // for everything, which also keeps the unauthenticated surface identical no
  // matter what a deployment mounts early.
  static #gate (app) {
    return (req, res) => {
      const { error } = Auth.parseS2SRequest(req);
      if (error) {
        console.log('packetPortal: rejecting portal request for %s -', ArkimeUtil.sanitizeStr(req.url), error);
        res.statusCode = 401;
        res.setHeader('Content-Type', 'application/json');
        res.end(JSON.stringify({ success: false, text: 'Packet portal requests require s2s auth', i18n: 'api.viewer.packetPortalS2s' }));
        return;
      }
      app(req, res);
    };
  }

  // --------------------------------------------------------------------------
  // DIALER: an acceptor opened a stream -> serve it as one HTTP/1.1 request
  // against the shared Express app.
  static #onDialerStream (stream) {
    try {
      stream.respond({ ':status': 200 });
    } catch (e) {
      try { stream.destroy(); } catch (ignore) { /* ignore */ }
      return;
    }
    stream.on('error', () => {});

    const socket = new H2Socket(stream);
    // Mark the request as arriving over a packet portal. Its source address is a
    // stand-in, so that address, any session cookie and any userNameHeader it
    // carries are NOT trustworthy -- Auth authenticates these requests with the
    // s2s token only (see Auth.doAuth), on top of the #gate check every portal
    // request has already passed.
    socket.arkimePacketPortal = true;
    PacketPortal.#innerServer.emit('connection', socket);
  }

  // --------------------------------------------------------------------------
  // DIALER: what every request to an acceptor has
  static #dialOptions (url, { method, user, body }) {
    const client = url.protocol === 'https:' ? https : http;
    const options = {
      method,
      headers: {
        // In the clear so the acceptor can authenticate us before doing any
        // token crypto. Any user:pass in the url becomes Basic auth (node's
        // urlToHttpOptions), which is how the acceptor proves it really is us.
        'x-arkime-node': Config.nodeName()
      }
    };
    Auth.addS2SAuth(options, { userId: user }, Config.nodeName(), url.pathname, undefined, body);
    if (client === https) {
      options.rejectUnauthorized = !ArkimeConfig.insecure;
      const caTrustFile = Config.get('packetPortalCATrustFile');
      if (caTrustFile) { options.ca = ArkimeUtil.certificateFileToArray(caTrustFile); }
    }
    return { client, options };
  }

  // --------------------------------------------------------------------------
  // DIALER: the acceptor whose users db usersDbUrl=portal:// is
  static dialTarget () {
    return Config.getArray('packetPortalConnect', '').map(t => t.trim()).find(t => t.length > 0);
  }

  // --------------------------------------------------------------------------
  // DIALER: ask the acceptor's users db, see portalUsers.js. An ordinary request
  // to where the portal is dialed, so it works before the portal is up.
  static usersRequest (user, request) {
    return new Promise((resolve, reject) => {
      // The error new URL() throws has the url, and so the portal's password
      const url = URL.parse(USERS_PATH, PacketPortal.dialTarget());
      if (!url) { return reject(new Error('the packet portal viewer: packetPortalConnect isn\'t a valid url')); }
      const body = Buffer.from(JSON.stringify(request));
      const { client, options } = PacketPortal.#dialOptions(url, { method: 'POST', user, body });
      options.headers['content-type'] = 'application/json';
      options.headers['content-length'] = body.length;
      PacketPortal.#usersAgent ??= new client.Agent({ keepAlive: true, maxSockets: 10 });
      options.agent = PacketPortal.#usersAgent;

      const fail = (msg, code) => reject(Object.assign(new Error(`the packet portal viewer: ${msg || code}`), { code }));
      const req = client.request(url, options, (res) => {
        const chunks = [];
        let size = 0;
        res.on('data', (chunk) => {
          size += chunk.length;
          if (size > MAX_USERS_ANSWER) { return req.destroy(new Error('its answer is too large')); }
          chunks.push(chunk);
        });
        res.on('error', err => fail(err.message));
        res.on('end', () => {
          let json;
          try { json = JSON.parse(Buffer.concat(chunks)); } catch (err) { /* not from portalUsers.js */ }
          if (res.statusCode === 200 && json?.result !== undefined) { return resolve(json.result); }
          fail(`answered ${res.statusCode} ${ArkimeUtil.sanitizeLine(json?.error ?? 'is packetPortalUsers=true set there?')}`);
        });
      });
      req.setTimeout(USERS_TIMEOUT, () => req.destroy(new Error('did not answer in time')));
      req.on('error', err => fail(err.message, err.code));
      req.end(body);
    });
  }

  // --------------------------------------------------------------------------
  // DIALER: keep one outbound portal to target alive, reconnecting on drop.
  static #startDialer (target) {
    let backoff = 1000;
    let timer;
    // target may carry the node's portal password as user:pass
    const safeTarget = PacketPortal.#redact(target);

    const reconnect = (why) => {
      console.log(`packetPortal: ${safeTarget} ${why}; reconnecting in ${backoff}ms`);
      clearTimeout(timer);
      timer = setTimeout(connect, backoff);
      backoff = Math.min(backoff * 2, 60000);
    };

    const connect = () => {
      let url;
      try {
        url = new URL(PORTAL_PATH, target);
      } catch (e) {
        console.log(`packetPortal: invalid packetPortalConnect url '${safeTarget}'`);
        return;
      }

      const { client, options } = PacketPortal.#dialOptions(url, { method: 'GET', user: PORTAL_USER });
      options.agent = false;
      options.headers.Connection = 'Upgrade';
      options.headers.Upgrade = UPGRADE_TOKEN;

      let settled = false;
      const req = client.request(url, options);

      // A blackholed acceptor (something accepts the TCP connection but never
      // answers) would otherwise leave this request hanging forever, with no
      // error and no retry. Idle timeout, so it cannot fire once the portal is
      // up: the upgrade handler below disables the socket timeout.
      req.setTimeout(HANDSHAKE_TIMEOUT, () => {
        if (!settled) { req.destroy(new Error('handshake timeout')); }
      });

      req.on('upgrade', (res, socket, head) => {
        settled = true;
        backoff = 1000;
        console.log(`packetPortal: connected to ${safeTarget}`);
        socket.on('error', () => {});
        socket.setTimeout(0);
        if (head && head.length > 0) { socket.unshift(head); }
        // Node's h2 server drops a socket with alpnProtocol false/'http/1.1' as
        // unknownProtocol. Can't fix by alpn, shared mode is the main viewer port.
        if (socket.alpnProtocol === false || socket.alpnProtocol === 'http/1.1') {
          socket.alpnProtocol = undefined;
        }
        socket.once('close', () => reconnect('portal closed'));
        PacketPortal.#dialerH2Server.emit('connection', socket);
      });

      req.on('response', (res) => {
        // Server answered instead of upgrading -- treat as a failure.
        res.resume();
        if (!settled) { settled = true; reconnect(`unexpected status ${res.statusCode}`); }
      });

      req.on('error', (e) => {
        if (!settled) { settled = true; reconnect(`error ${e.message || e.code}`); }
      });

      req.end();
    };

    connect();
  }
}

module.exports = PacketPortal;
