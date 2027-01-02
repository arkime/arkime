#!/usr/bin/env node
/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * Mini Splunk + Databricks server for testing the WISE source.splunk.js and
 * source.databricks.js sources. Everything is in memory and all auth is
 * ignored.
 *
 * Both SDKs insist on talking HTTPS to their host, so this server serves TLS
 * with a self-signed cert (CN=localhost, mini-wise-source.key/.crt). The
 * splunk-sdk sets rejectUnauthorized:false itself; the databricks and urlapi
 * sources use insecure=true in config.wise.yaml, except the urlapi mTLS
 * sections which trust it with caTrustFile and send mtls-client.crt. The
 * server asks for a client cert and echoes its CN back as clientCN.
 *
 * Splunk  - plain REST/JSON: /services/auth/login, /services/server/info,
 *           and a oneshot search POST to .../search/jobs.
 * URLApi  - GET /urlapi/<value>/<valueBase64>/<valueBase64Url> echoes each
 *           decoded path segment back as JSON so source.urlapi.js placeholder
 *           encoding can be checked. A first segment of "miss" returns 404,
 *           one starting "slow-" answers after 1.5 seconds.
 * Cont3xt - GET /cont3xt/echo/<value>/<valueBase64>/<valueBase64Url> for the
 *           cont3xt urlapi integration. Same as URLApi plus the X-API-Key
 *           header it was sent and how many times this value was fetched, so
 *           tests can tell a cache hit from a fetch. "miss" returns 404,
 *           /cont3xt/redirect/... redirects to /cont3xt/echo/redirected.
 *           /cont3xt/slow/<value> answers like echo after 8 seconds.
 * Databricks - Thrift TBinaryProtocol over HTTP POST (Content-Type
 *           application/x-thrift), the Hive TCLIService API. We reuse the
 *           real thrift library + the generated TCLIService types shipped with
 *           @databricks/sql so the wire encoding is always correct. Responses
 *           use "direct results" so no separate fetch round-trip is needed.
 *
 * MISP - attributes/restSearch for the cont3xt misp integration.
 *
 * SourceIP.io - GET /v1/lookup?ip= and POST /v1/lookup/batch for the cont3xt
 *           sourceip integration and WISE source, x-api-key sourceip-test-key.
 *
 * Webhooks - plain http on <port> - 1, for clients that won't take the self
 *           signed cert. POST /webhook/<name> records the body and headers,
 *           GET /webhook/<name> returns what was recorded and forgets it,
 *           PUT /webhook/<name>?status=500 answers posts with that status,
 *           with &match=text only the ones whose body has the text.
 *           The detections forwarder webhook and a Slack notifier use it.
 *
 * Usage: node mini-wise-source.js [--debug] <port>
 *
 * To add fake data, edit SPLUNK_ROWS / DATABRICKS_ROWS below. Each row is a
 * plain object whose properties become columns; `ip` is the key column and the
 * other properties are matched by the source's `fields`/`shortcut` config.
 */
'use strict';

const fs = require('fs');
const http = require('http');
const https = require('https');
const net = require('net');
const path = require('path');
const thrift = require('thrift');

// The databricks generated thrift types live outside the package `exports`
// map, so resolve them relative to the installed package.
const dbsqlDir = path.dirname(require.resolve('@databricks/sql'));
const TCLIService = require(path.join(dbsqlDir, '..', 'thrift', 'TCLIService.js'));
const ttypes = require(path.join(dbsqlDir, '..', 'thrift', 'TCLIService_types.js'));

let debug = 0;
if (process.argv[2] === '--debug') {
  debug = 1;
  process.argv.splice(2, 1);
}
const port = parseInt(process.argv[2], 10) || 9998;

// ----------------------------------------------------------------------------
// Fake data. Edit these to add/change what the sources return.
// ----------------------------------------------------------------------------
const SPLUNK_ROWS = [
  { ip: '66.66.66.66', threat: 'splunk-malware' },
  { ip: '66.66.66.67', threat: 'splunk-botnet' }
];

const DATABRICKS_ROWS = [
  { ip: '77.77.77.77', threat: 'databricks-c2' },
  { ip: '77.77.77.78', threat: 'databricks-phish' }
];

// ----------------------------------------------------------------------------
// Self-signed cert for localhost (valid ~100 years), in files so tests can
// also point caTrustFile at mini-wise-source.crt instead of using insecure.
// ----------------------------------------------------------------------------
const KEY = fs.readFileSync(path.join(__dirname, 'mini-wise-source.key'));
const CERT = fs.readFileSync(path.join(__dirname, 'mini-wise-source.crt'));

function log (...args) {
  if (debug) { console.log(...args); }
}

// ----------------------------------------------------------------------------
// Splunk REST emulation
// ----------------------------------------------------------------------------
function splunkResults (rows) {
  // Shape matches what oneshotSearch({output_mode:'json'}) returns.
  return JSON.stringify({
    preview: false,
    init_offset: 0,
    fields: [{ name: 'ip' }, { name: 'threat' }],
    results: rows
  });
}

function handleSplunk (req, res, body) {
  const url = req.url.split('?')[0];

  if (url === '/services/auth/login') {
    // The SDK reads response.data.sessionKey
    return sendJSON(res, { sessionKey: 'mini-wise-session' });
  }

  if (url === '/services/server/info') {
    // The SDK reads response.data.generator.version
    return sendJSON(res, {
      generator: { version: '9.0.0', instance_type: 'mini' },
      entry: [{ name: 'mini', content: { version: '9.0.0' } }]
    });
  }

  if (url.endsWith('/search/jobs')) {
    // The source has already substituted %%SEARCHTERM%% into the search, so
    // match any known key that appears in the query string.
    const search = decodeURIComponent((body.match(/(?:^|&)search=([^&]*)/) || [])[1] || '');
    // SPL treats * as a wildcard even inside a quoted value
    const wildcards = [...search.matchAll(/ip="((?:[^"\\]|\\.)*)"/g)]
      .map((m) => new RegExp('^' + m[1].replace(/[.+?^${}()|[\]\\]/g, '\\$&').replace(/\*/g, '.*') + '$'));
    const rows = SPLUNK_ROWS.filter((r) => search.includes(r.ip) || wildcards.some((w) => w.test(r.ip)));
    log(`SPLUNK oneshot search=${search} -> ${rows.length} row(s)`);
    return send(res, 200, 'application/json', splunkResults(rows));
  }

  log(`SPLUNK 404 ${req.method} ${req.url}`);
  return send(res, 404, 'application/json', '{}');
}

// ----------------------------------------------------------------------------
// URLApi emulation
// ----------------------------------------------------------------------------
// CN of the client certificate the request was made with, null when none
function clientCN (req) {
  return req.socket.getPeerCertificate()?.subject?.CN ?? null;
}

function handleURLApi (req, res) {
  const segs = req.url.split('?')[0].split('/').slice(2).map((s) => decodeURIComponent(s));
  log(`URLAPI ${req.url} -> ${JSON.stringify(segs)}`);
  if (segs[0] === undefined || segs[0] === 'miss') {
    return send(res, 404, 'application/json', '{}');
  }
  // for the TLS agent tests: a same origin redirect keeps the section's client
  // cert, 127.0.0.1 is another origin than localhost so it must not get it
  if (segs[0] === 'redirect-same') {
    res.writeHead(302, { Location: '/urlapi/redirected-same' });
    return res.end();
  }
  if (segs[0] === 'redirect-cross') {
    res.writeHead(302, { Location: `https://127.0.0.1:${port}/urlapi/redirected-cross` });
    return res.end();
  }
  const body = { value: segs[0], b64: segs[1], b64url: segs[2], clientCN: clientCN(req) };
  // for the WISE /get concurrency test, a source that takes a while to answer
  if (segs[0].startsWith('slow-')) {
    return setTimeout(() => sendJSON(res, body), 1500);
  }
  return sendJSON(res, body);
}

const cont3xtHits = new Map();
function handleCont3xt (req, res) {
  const segs = req.url.split('?')[0].split('/').slice(2).map((s) => decodeURIComponent(s));
  log(`CONT3XT ${req.url} -> ${JSON.stringify(segs)}`);
  if (segs[0] === 'redirect') {
    res.writeHead(302, { Location: '/cont3xt/echo/redirected' });
    return res.end();
  }
  // another origin than localhost, so the section's client cert and CA must not follow
  if (segs[0] === 'redirect-cross') {
    res.writeHead(302, { Location: `https://127.0.0.1:${port}/cont3xt/echo/redirected` });
    return res.end();
  }
  if (segs[0] === 'slow') {
    return setTimeout(() => sendJSON(res, { value: segs[1] }), 8000);
  }
  if (segs[0] !== 'echo' || segs[1] === undefined || segs[1] === 'miss') {
    return send(res, 404, 'application/json', '{}');
  }
  const hits = (cont3xtHits.get(segs[1]) ?? 0) + 1;
  cont3xtHits.set(segs[1], hits);
  return sendJSON(res, { value: segs[1], b64: segs[2], b64url: segs[3], key: req.headers['x-api-key'] ?? null, hits, clientCN: clientCN(req) });
}

// ----------------------------------------------------------------------------
// MISP REST emulation (cont3xt misp integration)
// ----------------------------------------------------------------------------
const MISP_ATTRIBUTES = [{
  id: '1',
  event_id: '42',
  type: 'ip-dst',
  category: 'Network activity',
  to_ids: true,
  value: '10.66.0.1',
  comment: 'mini misp',
  timestamp: '1700000000',
  Event: { id: '42', info: 'Mini MISP Event', threat_level_id: '1', Orgc: { name: 'MiniOrg' } },
  Tag: [{ name: 'tlp:green' }, { name: 'misp-galaxy:threat-actor="Mini"' }]
}, {
  id: '2',
  event_id: '43',
  type: 'ip-dst|port',
  category: 'Network activity',
  to_ids: true,
  value: '10.66.0.1|443',
  timestamp: '1700000001',
  Event: { id: '43', info: 'Second Mini Event', threat_level_id: '3', Orgc: { name: 'MiniOrg' } }
}, {
  id: '3',
  event_id: '42',
  type: 'domain|ip',
  category: 'Network activity',
  to_ids: true,
  value: 'Mini-MISP.Example.com|10.66.0.5',
  timestamp: '1700000002',
  Event: { id: '42', info: 'Mini MISP Event', threat_level_id: '1', Orgc: { name: 'MiniOrg' } }
}, {
  id: '4',
  event_id: '42',
  type: 'filename|md5',
  category: 'Payload delivery',
  to_ids: true,
  value: 'evil.exe|D41D8CD98F00B204E9800998ECF8427E',
  timestamp: '1700000003',
  Event: { id: '42', info: 'Mini MISP Event', threat_level_id: '1', Orgc: { name: 'MiniOrg' } }
}, {
  id: '5',
  event_id: '42',
  type: 'url',
  category: 'Network activity',
  to_ids: true,
  value: 'https://mini-misp.example.com/evil/path',
  timestamp: '1700000004',
  Event: { id: '42', info: 'Mini MISP Event', threat_level_id: '1', Orgc: { name: 'MiniOrg' } }
}, {
  id: '6',
  event_id: '44',
  type: 'url',
  category: 'Network activity',
  to_ids: true,
  value: 'https://MINI-MISP.example.com/evil%20path',
  timestamp: '1700000005',
  Event: { id: '44', info: 'Escaped Mini Event', threat_level_id: '2', Orgc: { name: 'MiniOrg' } }
}, {
  id: '7',
  event_id: '44',
  type: 'url',
  category: 'Network activity',
  to_ids: true,
  value: 'http://noslash.example.com',
  timestamp: '1700000006',
  Event: { id: '44', info: 'Escaped Mini Event', threat_level_id: '2', Orgc: { name: 'MiniOrg' } }
}, {
  id: '8',
  event_id: '44',
  type: 'ip-src',
  category: 'Network activity',
  to_ids: true,
  value: '2001:DB8:0:0::1',
  timestamp: '1700000007',
  Event: { id: '44', info: 'Escaped Mini Event', threat_level_id: '2', Orgc: { name: 'MiniOrg' } }
}, {
  id: '9',
  event_id: '44',
  type: 'ip-dst',
  category: 'Network activity',
  to_ids: true,
  value: '10.67.0.0/24',
  timestamp: '1700000008',
  Event: { id: '44', info: 'Escaped Mini Event', threat_level_id: '2', Orgc: { name: 'MiniOrg' } }
}];

function handleMisp (req, res, body) {
  if (req.headers.authorization !== 'misp-test-key') {
    return send(res, 403, 'application/json', JSON.stringify({ message: 'Authentication failed' }));
  }
  let query = {};
  try { query = JSON.parse(body); } catch (e) {}

  // single lookups match either half of a composite value, like MISP
  let attrs = MISP_ATTRIBUTES;
  if (Array.isArray(query.type)) {
    attrs = attrs.filter((a) => query.type.includes(a.type));
  }
  if (query.value !== undefined) {
    const values = (Array.isArray(query.value) ? query.value : [query.value]).map((v) => String(v).toLowerCase());
    attrs = attrs.filter((a) => {
      const parts = a.type.includes('|') ? a.value.split('|') : [a.value];
      return parts.some((p) => values.includes(p.toLowerCase()));
    });
  } else {
    const limit = query.limit ?? MISP_ATTRIBUTES.length;
    const page = query.page ?? 1;
    attrs = attrs.slice((page - 1) * limit, page * limit);
  }
  log(`MISP restSearch value=${JSON.stringify(query.value)} page=${query.page} -> ${attrs.length} attribute(s)`);
  return sendJSON(res, { response: { Attribute: attrs } });
}

// ----------------------------------------------------------------------------
// SourceIP.io emulation (cont3xt sourceip integration and WISE sourceip source)
// ----------------------------------------------------------------------------
const SOURCEIP_KEY = 'sourceip-test-key';
const SOURCEIP_PROVIDERS = {
  '3.5.140.1': [{
    name: 'Amazon EC2',
    category: 'cloud',
    attribution: 'general_use',
    ip_cidr: '3.5.140.0/22',
    location: { country: 'KR', region: 'KR-11', region_name: 'Seoul-teukbyeolsi', city: null, cloud_region: 'ap-northeast-2' }
  }],
  // a narrower match first, and the same provider twice
  '3.5.140.2': [
    { name: 'Mini CDN', category: 'cdn', attribution: 'shared_platform', ip_cidr: '3.5.140.2/32', location: null },
    { name: 'Amazon EC2', category: 'cloud', attribution: 'general_use', ip_cidr: '3.5.140.0/24', location: null },
    { name: 'Amazon EC2', category: 'cloud', attribution: 'general_use', ip_cidr: '3.5.140.0/22', location: null }
  ],
  '2600:1f18:7a00::1': [
    { name: 'Amazon EC2', category: 'cloud', attribution: 'general_use', ip_cidr: '2600:1f18:7a00::/40', location: null }
  ],
  // never asked for, the WISE source doesn't send private IPs
  '192.168.77.1': [{ name: 'Private IP Sent', category: 'cloud', attribution: 'general_use', ip_cidr: '192.168.77.0/24', location: null }]
};
// the API lists an origin once per source
const SOURCEIP_ORIGINS = [
  { asn: 16509, name: 'AMAZON-02 - Amazon.com, Inc.', country: 'US', prefix: '3.5.0.0/16', source: 'rpki', rpki_status: 'valid' },
  { asn: 16509, name: 'AMAZON-02 - Amazon.com, Inc.', country: 'US', prefix: '3.5.0.0/16', source: 'irr', rpki_status: 'valid' }
];

// 3.5.140.4 has nothing published, other addresses only have network data
function sourceipLookup (ip) {
  const none = ip === '3.5.140.4';
  return {
    ip,
    page_url: `https://sourceip.io/ip/${ip}`,
    providers: SOURCEIP_PROVIDERS[ip] ?? [],
    network: {
      origins: none ? [] : SOURCEIP_ORIGINS,
      origins_total: none ? 0 : SOURCEIP_ORIGINS.length,
      allocation: none ? null : { holder_id: 'mini', country: 'US', rir: 'arin', status: 'allocated', allocated: '2017-12-20', prefix: '3.0.0.0/9' }
    }
  };
}

function handleSourceIP (req, res, body) {
  const [urlPath, qs] = req.url.split('?');
  if (req.headers['x-api-key'] !== SOURCEIP_KEY) {
    return send(res, 403, 'application/json', JSON.stringify({ message: 'Forbidden' }));
  }

  let reply;
  if (req.method === 'GET' && urlPath === '/v1/lookup') {
    const ip = new URLSearchParams(qs).get('ip') ?? '';
    if (!net.isIP(ip)) { return send(res, 400, 'application/json', JSON.stringify({ error: 'Invalid IP address' })); }
    reply = { last_updated: '2026-11-01T00:00:00Z', asn_last_updated: '2026-10-31T00:00:00Z', ...sourceipLookup(ip) };
  } else if (req.method === 'POST' && urlPath === '/v1/lookup/batch') {
    let ips;
    try { ips = JSON.parse(body).ips; } catch (e) {}
    if (!Array.isArray(ips) || ips.length === 0) { return send(res, 400, 'application/json', JSON.stringify({ error: 'Bad body' })); }
    if (ips.length > 100) { return send(res, 413, 'application/json', JSON.stringify({ error: 'Too many addresses' })); }
    reply = {
      last_updated: '2026-11-01T00:00:00Z',
      asn_last_updated: '2026-10-31T00:00:00Z',
      results: ips.map((ip) => net.isIP(ip) ? sourceipLookup(ip) : { ip, error: 'Invalid IP address' })
    };
  } else {
    return send(res, 404, 'application/json', JSON.stringify({ error: 'Not found' }));
  }

  log(`SOURCEIP ${req.method} ${req.url}`);
  const out = JSON.stringify(reply);
  res.writeHead(200, {
    'Content-Type': 'application/json',
    'Content-Length': Buffer.byteLength(out),
    'X-RateLimit-Remaining': '900',
    'X-RateLimit-Reset': String(Math.floor(Date.now() / 1000) + 3600)
  });
  res.end(out);
}

// ----------------------------------------------------------------------------
// Databricks Thrift (TCLIService) emulation
// ----------------------------------------------------------------------------
// Must be a valid v4 UUID (byte 6 high nibble = 4, byte 8 high nibble = 8..b):
// the SDK runs guid through uuid.stringify() which validates it.
const GUID = Buffer.from([0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0x4c, 0xde, 0x8f, 0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd]);
const SECRET = Buffer.from('fedcba9876543210', 'utf8');  // 16 bytes, opaque

function okStatus () {
  return new ttypes.TStatus({ statusCode: ttypes.TStatusCode.SUCCESS_STATUS });
}

function handleIdentifier () {
  return new ttypes.THandleIdentifier({ guid: GUID, secret: SECRET });
}

// Build a COLUMN_BASED result set + metadata for the given rows.
function buildResultSetMetadata () {
  const columns = ['ip', 'threat'].map((colName, i) => new ttypes.TColumnDesc({
    columnName: colName,
    typeDesc: new ttypes.TTypeDesc({
      types: [new ttypes.TTypeEntry({
        primitiveEntry: new ttypes.TPrimitiveTypeEntry({ type: ttypes.TTypeId.STRING_TYPE })
      })]
    }),
    position: i + 1
  }));

  return new ttypes.TGetResultSetMetadataResp({
    status: okStatus(),
    resultFormat: ttypes.TSparkRowSetType.COLUMN_BASED_SET,
    schema: new ttypes.TTableSchema({ columns })
  });
}

function stringColumn (values) {
  return new ttypes.TColumn({
    stringVal: new ttypes.TStringColumn({ values, nulls: Buffer.alloc(0) })
  });
}

function buildRowSet (rows) {
  return new ttypes.TRowSet({
    startRowOffset: 0,
    rows: [],
    columns: [
      stringColumn(rows.map((r) => r.ip)),
      stringColumn(rows.map((r) => r.threat))
    ]
  });
}

const databricksHandler = {
  OpenSession (req, cb) {
    log('DATABRICKS OpenSession');
    cb(null, new ttypes.TOpenSessionResp({
      status: okStatus(),
      // Advertise the newest protocol so the client will send named
      // parameters (needs >= V8). Result format is still forced to
      // COLUMN_BASED_SET below, so no Arrow/LZ4 handling is needed.
      serverProtocolVersion: ttypes.TProtocolVersion.SPARK_CLI_SERVICE_PROTOCOL_V9,
      sessionHandle: new ttypes.TSessionHandle({ sessionId: handleIdentifier() })
    }));
  },

  ExecuteStatement (req, cb) {
    log(`DATABRICKS ExecuteStatement: ${req.statement}`);
    // Non-periodic queries carry a SEARCHTERM named parameter; periodic
    // queries carry none and want the whole table.
    let rows = DATABRICKS_ROWS;
    const term = searchTermParam(req);
    if (term !== undefined) {
      rows = DATABRICKS_ROWS.filter((r) => r.ip === term);
    }

    const operationHandle = new ttypes.TOperationHandle({
      operationId: handleIdentifier(),
      operationType: ttypes.TOperationType.EXECUTE_STATEMENT,
      hasResultSet: true
    });

    cb(null, new ttypes.TExecuteStatementResp({
      status: okStatus(),
      operationHandle,
      directResults: new ttypes.TSparkDirectResults({
        operationStatus: new ttypes.TGetOperationStatusResp({
          status: okStatus(),
          operationState: ttypes.TOperationState.FINISHED_STATE
        }),
        resultSetMetadata: buildResultSetMetadata(),
        resultSet: new ttypes.TFetchResultsResp({
          status: okStatus(),
          hasMoreRows: false,
          results: buildRowSet(rows)
        }),
        closeOperation: new ttypes.TCloseOperationResp({ status: okStatus() })
      })
    }));
  },

  // Defensive fallbacks in case the client does not use direct results.
  GetOperationStatus (req, cb) {
    cb(null, new ttypes.TGetOperationStatusResp({
      status: okStatus(),
      operationState: ttypes.TOperationState.FINISHED_STATE
    }));
  },
  GetResultSetMetadata (req, cb) {
    cb(null, buildResultSetMetadata());
  },
  FetchResults (req, cb) {
    cb(null, new ttypes.TFetchResultsResp({
      status: okStatus(),
      hasMoreRows: false,
      results: buildRowSet(DATABRICKS_ROWS)
    }));
  },
  CloseOperation (req, cb) {
    cb(null, new ttypes.TCloseOperationResp({ status: okStatus() }));
  },
  CloseSession (req, cb) {
    cb(null, new ttypes.TCloseSessionResp({ status: okStatus() }));
  }
};

// Pull the SEARCHTERM named-parameter string value out of an ExecuteStatement
// request, or undefined if there isn't one.
function searchTermParam (req) {
  if (!req.parameters) { return undefined; }
  for (const p of req.parameters) {
    if (p.name === 'SEARCHTERM' && p.value && p.value.stringValue !== undefined && p.value.stringValue !== null) {
      return p.value.stringValue;
    }
  }
  return undefined;
}

function handleThrift (req, res, bodyBuf) {
  const processor = new TCLIService.Processor(databricksHandler);
  const outChunks = [];
  const outTransport = new thrift.TBufferedTransport(null, (buf) => outChunks.push(buf));
  const outProtocol = new thrift.TBinaryProtocol(outTransport);

  const receiver = thrift.TBufferedTransport.receiver((inTransport) => {
    const inProtocol = new thrift.TBinaryProtocol(inTransport);
    try {
      processor.process(inProtocol, outProtocol);
      // Our handlers reply synchronously, so the response is fully flushed now.
      send(res, 200, 'application/x-thrift', Buffer.concat(outChunks));
    } catch (err) {
      log('DATABRICKS thrift error', err);
      send(res, 500, 'text/plain', 'thrift error');
    }
  });
  receiver(bodyBuf);
}

// ----------------------------------------------------------------------------
// HTTP plumbing
// ----------------------------------------------------------------------------
function send (res, code, type, body) {
  res.writeHead(code, { 'Content-Type': type, 'Content-Length': Buffer.byteLength(body) });
  res.end(body);
}

function sendJSON (res, obj) {
  send(res, 200, 'application/json', JSON.stringify(obj));
}

// requestCert so the urlapi mTLS tests can see the client cert, without
// rejecting the sources that don't send one
const server = https.createServer({ key: KEY, cert: CERT, requestCert: true, rejectUnauthorized: false }, (req, res) => {
  const chunks = [];
  req.on('data', (c) => chunks.push(c));
  req.on('end', () => {
    const bodyBuf = Buffer.concat(chunks);

    if (req.url.split('?')[0] === '/_shutdown') {
      // Don't wait for slow responses, the next test run needs the port
      res.on('finish', () => {
        server.close(() => process.exit(0));
        server.closeAllConnections();
      });
      return send(res, 200, 'text/plain', 'bye');
    }

    if (req.url.split('?')[0] === '/attributes/restSearch') {
      return handleMisp(req, res, bodyBuf.toString('utf8'));
    }

    if (req.url.startsWith('/v1/')) {
      return handleSourceIP(req, res, bodyBuf.toString('utf8'));
    }

    if ((req.headers['content-type'] || '').includes('application/x-thrift')) {
      return handleThrift(req, res, bodyBuf);
    }

    if (req.url.startsWith('/urlapi/')) {
      return handleURLApi(req, res);
    }

    if (req.url.startsWith('/cont3xt/')) {
      return handleCont3xt(req, res);
    }

    return handleSplunk(req, res, bodyBuf.toString('utf8'));
  });
});

server.listen(port, '127.0.0.1', () => {
  console.log(`mini-wise-source listening on port ${port}`);
});

const webhooks = new Map();
const webhookStatus = new Map();
const webhookServer = http.createServer((req, res) => {
  const chunks = [];
  req.on('data', (c) => chunks.push(c));
  req.on('end', () => {
    const hook = req.url.split('?')[0].match(/^\/webhook\/([\w-]+)$/)?.[1];
    if (!hook) { return send(res, 404, 'text/plain', 'not found'); }
    if (req.method === 'PUT') {
      const params = new URLSearchParams(req.url.split('?')[1]);
      webhookStatus.set(hook, { status: parseInt(params.get('status'), 10) || 200, match: params.get('match') ?? '' });
      return sendJSON(res, { ok: true });
    }
    if (req.method === 'POST') {
      const body = Buffer.concat(chunks).toString('utf8');
      const answer = webhookStatus.get(hook);
      if (answer && answer.status !== 200 && body.includes(answer.match)) { return send(res, answer.status, 'text/plain', 'failing'); }
      log(`WEBHOOK ${hook} ${body.length} bytes`);
      if (!webhooks.has(hook)) { webhooks.set(hook, []); }
      webhooks.get(hook).push({ headers: req.headers, body });
      return sendJSON(res, { ok: true });
    }
    const got = webhooks.get(hook) || [];
    webhooks.delete(hook);
    return sendJSON(res, got);
  });
});
webhookServer.on('error', (err) => {
  console.log(`mini-wise-source webhooks can't listen on port ${port - 1}:`, err.message);
});
webhookServer.listen(port - 1, '127.0.0.1');

process.on('SIGINT', () => process.exit(0));
