/******************************************************************************/
/* multies.js  -- Make multiple ES servers look like one by merging results
 *
 * Copyright 2012-2016 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

'use strict';

/// / Modules
/// ///////////////////////////////////////////////////////////////////////////////
const Config = require('./config.js');
const express = require('express');
const async = require('async');
const { Client } = require('@elastic/elasticsearch');
const http = require('http');
const https = require('https');
const path = require('path');
const cryptoLib = require('crypto');
const ArkimeUtil = require('../common/arkimeUtil');
const ArkimeConfig = require('../common/arkimeConfig');
const { newAggregations, aggConvert2Obj, aggAdd, aggConvert2Arr } = require('./multiesAggs');
const MultiesClusterDb = require('./multiesClusterDb');
const MultiesNode = require('./multiesNode');
const MultiesViewer = require('./multiesViewer');
const DbClusterImpl = require('./db.cluster.js');
const DbESImpl = require('./db.es.js');
const ESConnection = require('../common/arkimeDb.es.js');
const ArkimeDb = require('../common/arkimeDb');

process.on('unhandledRejection', (reason, promise) => {
  console.error('=== UNHANDLED REJECTION ===');
  console.error('Promise:', promise);
  if (reason instanceof Error) {
    console.error('Reason:', reason.message);
    console.error('Stack:', reason.stack);
    if (reason.meta) { try { console.error('Meta:', JSON.stringify(reason.meta, null, 2)); } catch (e) {} }
  } else {
    console.error('Reason:', reason);
  }
  console.error('===========================');
});
process.on('uncaughtException', (err, o) => {
  console.error('=== UNCAUGHT EXCEPTION ===');
  console.error('Origin:', o);
  console.error('Error:', err && err.message);
  console.error('Stack:', err && err.stack);
  console.error('==========================');
});
process.on('warning', (w) => {
  console.error('=== NODE WARNING ===');
  console.error(w.name, w.message);
  console.error(w.stack);
  console.error('====================');
});

let esSSLOptions; // set once the config is loaded
let httpAgent;
let httpsAgent;
let multiESBasicAuthHmac;

// How long a backend may stay silent before we give up on it (ms)
let backendTimeout = 300 * 1000;

ArkimeConfig.loaded(() => {
  esSSLOptions = ArkimeUtil.tlsOptionsOrExit({
    insecure: ArkimeConfig.insecure,
    caTrustFile: Config.get('caTrustFile'),
    clientKey: Config.get('esClientKey'),
    clientCert: Config.get('esClientCert'),
    clientKeyPass: Config.get('esClientKeyPass')
  }, 'OpenSearch/Elasticsearch');
  httpAgent = new http.Agent({ keepAlive: true, keepAliveMsecs: 5000, maxSockets: 100 });
  httpsAgent = new https.Agent(Object.assign({ keepAlive: true, keepAliveMsecs: 5000, maxSockets: 100 }, esSSLOptions));

  const expected = Config.get('multiESBasicAuth');
  if (expected) {
    multiESBasicAuthHmac = cryptoLib.createHmac('sha256', 'compare').update(expected).digest();
  }

  backendTimeout = parseInt(Config.get('elasticsearchTimeout', 300), 10) * 1000;
  if (isNaN(backendTimeout) || backendTimeout <= 0) { backendTimeout = 300 * 1000; }
});

let sessionsFieldsMap = Object.create(null); // field definitions by db name for each sessionsImpl, from the viewer's fields search
let nodes = []; // a MultiesNode for each multiESNodes entry
const nodesByName = new Map(); // the last one with a name when several have it
let anyEs = false; // does any cluster have an OpenSearch/Elasticsearch

function hasBody (req) {
  const encoding = 'transfer-encoding' in req.headers;
  const len = 'content-length' in req.headers && req.headers['content-length'] !== '0';
  return encoding || len;
}

const MAX_BODY = 32 * 1024 * 1024;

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
    req.body = Buffer.concat(chunks, size).toString('utf8');
    next();
  });
}

// app.configure
const favicon = require('serve-favicon');
const compression = require('compression');

const app = express();
// app.use ((req, res, next) => {console.log(req.url); next();});

app.enable('jsonp callback');
app.use(favicon(path.join(__dirname, '/public/favicon.ico')));
ArkimeUtil.logger(app);

// ============================================================================
// Optional basic auth: if multiESBasicAuth ("user:password") is set in config,
// require it on every request. Compared in constant time. Before saveBody so
// an unauthenticated request never gets its body buffered.
// ============================================================================
app.use((req, res, next) => {
  if (!multiESBasicAuthHmac) { return next(); }

  const header = req.headers.authorization;
  if (!header || !header.startsWith('Basic ')) {
    return res.set('WWW-Authenticate', 'Basic').status(401).send();
  }

  const supplied = Buffer.from(header.slice(6).trim(), 'base64').toString('utf8');
  const b = cryptoLib.createHmac('sha256', 'compare').update(supplied).digest();
  if (!cryptoLib.timingSafeEqual(multiESBasicAuthHmac, b)) {
    return res.set('WWW-Authenticate', 'Basic').status(401).send();
  }

  return next();
});

app.use(saveBody);
app.use(compression());
app.use(function (req, res, next) {
  if (res.setTimeout) {
    res.setTimeout(10 * 60 * 1000); // Increase default from 2 min to 10 min
    return next();
  }
});

// Routing looks at the raw path, so refuse one that new URL() would rewrite (dot segments, \) before forwarding
app.use((req, res, next) => {
  let pathname;
  try {
    pathname = new URL('http://localhost' + req.url).pathname;
  } catch (e) { }
  if (pathname !== req.path) {
    return res.status(400).send({ error: 'Invalid path' });
  }
  return next();
});

// Requests for the cluster db indices, which a cluster may keep in another db
function isClusterDbPath (reqPath) {
  return !!MultiesClusterDb.collectionName(reqPath);
}

// The collection a request is for when the cluster db isn't one that answers it itself, OpenSearch/Elasticsearch
function clusterDbCollection (node, reqPath) {
  return node.clusterDb?.conn || node.clusterDb?.viewer ? MultiesClusterDb.collectionName(reqPath) : undefined;
}

// Its ES shaped answer, from the db or the cluster's viewer
async function clusterDbAnswer (node, collName, op, id, query, body) {
  const { conn, viewer } = node.clusterDb;
  if (!op) { throw new Error(`Unsupported operation on ${collName}`); }
  if (viewer) {
    const result = await viewer.clusterDb(collName, op, id, query, body);
    // The multi viewer would connect to a node at its hostname, or take one with its own for itself. A portal is the only
    // way to these, and a : is never a hostname
    if (node.portal && collName === 'stats') {
      for (const doc of [result._source, ...(result.hits?.hits ?? []).map(hit => hit._source)]) { if (doc) { doc.hostname = `portal:${node.portal}`; } }
    }
    return result;
  }
  return MultiesClusterDb.answer(conn.collection(collName, DbClusterImpl.collectionOptions(collName)), op, id, query, body);
}

// A flush or refresh of everything also goes to each cluster's separate OpenSearch/Elasticsearch cluster db
function clusterDbsToo (op) {
  return async (req, res, next) => {
    await Promise.all(nodes.filter(node => node.clusterDb?.client).map(node =>
      node.clusterDb.client.indices[op]({ index: `${node.clusterPrefix}*` }).catch(() => {})
    ));
    next();
  };
}

// True if the `:index` route segment refers to a sessions index.
function isSessionsIndex (idx) {
  return idx && /sessions3/.test(idx);
}

// The names a request's cluster= has, null when it is for every cluster
function requestClusters (req) {
  const { cluster } = req.query;
  if (!cluster) { return null; }
  return Array.isArray(cluster) ? cluster : cluster.split(',');
}

// The nodes that are up, only the ones with these names if any
function getActiveNodes (names) {
  const wanted = names ? new Set(names.map(n => nodesByName.get(n))) : null;
  return nodes.filter(node => node.active && (!wanted || wanted.has(node)));
}

function makeRequest (url, options, cb) {
  let result = '';
  let called = false;
  const done = (err, res) => {
    if (called) { return; }
    called = true;
    if (cb) { cb(err, res); }
  };

  const preq = options.arkime_client.request(url, options, (pres) => {
    pres.on('data', (chunk) => {
      result += chunk.toString();
    });
    pres.on('end', () => {
      if (result.length) {
        if (!options.skipReplace) {
          result = options.arkime_node.fromPrefix(result);
        }
        try {
          result = JSON.parse(result);
        } catch (e) {
          console.log('ERROR - could not parse response from ES', e);
          return done(e, {});
        }
      } else {
        result = {};
      }
      // HTTP error statuses count as failures; keep the body, it carries the error details
      if (pres.statusCode >= 400) {
        return done(new Error(`backend status ${pres.statusCode}`), result);
      }
      done(null, result);
    });
    pres.on('error', (e) => {
      if (!called) { console.log('Response error', e); }
      done(e, {});
    });
  });
  preq.setHeader('content-type', 'application/json');

  // A backend that never answers would otherwise hang the request forever
  // and eventually exhaust the agent's sockets
  preq.setTimeout(backendTimeout, () => {
    console.log('ERROR - backend timeout', url.host, url.pathname);
    done(new Error('backend timeout'), {});
    preq.destroy();
  });
  if (options.arkime_opaque !== undefined) {
    preq.setHeader('X-Opaque-Id', options.arkime_opaque);
  }
  if (options.arkime_body !== undefined && ArkimeUtil.isString(options.arkime_body, 0)) {
    if (options.method === 'DELETE') {
      preq.setHeader('content-length', options.arkime_body.length);
    }
    preq.end(options.arkime_body);
  }
  preq.on('error', (e) => {
    if (!called) { console.log('Request error', e); }
    done(e, {});
  });
  preq.end();
}

function simpleGather (req, res, bodies, doneCb, preFetched) {
  // A throw while merging would otherwise leave the request open until the
  // caller's own timeout, holding its socket
  const finish = (err, results) => {
    try {
      return doneCb(err, results);
    } catch (e) {
      console.log('ERROR - %s %s merging cluster results', req.method, req.url, e);
      if (!res.headersSent) { res.status(500).send({ error: 'Failed to merge cluster results' }); }
    }
  };

  const names = requestClusters(req);
  if (names) {
    req.url = req.url.replace(/cluster=[^&]*(&|$)/g, ''); // remove cluster from URL
    delete req.query.cluster;
  }
  const activeNodes = getActiveNodes(names);
  if (activeNodes.length === 0) { // Empty nodes. Either all clusters are down or invalid clusters
    return finish(true, [{}]);
  }
  async.map(activeNodes, (node, asyncCb) => {
    if (preFetched?.has(node)) {
      let result = preFetched.get(node);
      // Apply the same prefix→MULTIPREFIX_ rewrite the HTTP path does
      // (see makeRequest), so multi-cluster viewers see consistent
      // _index values regardless of whether a backend is ES or CH.
      if (node.sessionsPrefix && !req._skipReplace) {
        try {
          result = JSON.parse(node.fromPrefix(JSON.stringify(result)));
        } catch (e) { /* leave result untouched on error */ }
      }
      result.cluster = node.name;
      return asyncCb(null, result);
    }
    const collName = clusterDbCollection(node, req.path);
    if (collName) {
      const body = req._body ? (bodies?.get(node) ?? req.body) : undefined;
      return clusterDbAnswer(node, collName, req._clusterDbOp, req.params.id, req.query, body)
        .then((result) => {
          result.cluster = node.name;
          asyncCb(null, result);
        })
        .catch((err) => {
          console.log("ERROR - multies cluster db %s %s for cluster '%s':", req.method, ArkimeUtil.sanitizeStr(req.path), node.name, ArkimeUtil.sanitizeLine(err.message));
          asyncCb(null, { cluster: node.name, arkime_failed: true, error: err.message });
        });
    }
    // Only the sessions and cluster db calls above have somewhere to go
    if (!node.client) {
      return asyncCb(null, { cluster: node.name, arkime_failed: true });
    }
    const esUrl = node.clusterEsUrl && isClusterDbPath(req.path) ? node.clusterEsUrl : node.esUrl;

    const options = {
      method: req.method,
      arkime_opaque: req.headers['x-opaque-id'],
      skipReplace: req._skipReplace
    };
    options.arkime_node = node;
    const url = new URL(node.toPrefix(esUrl + req.url));
    if (url.protocol === 'https:') {
      options.agent = httpsAgent;
      options.arkime_client = https;
    } else {
      options.agent = httpAgent;
      options.arkime_client = http;
    }
    if (node.authHeader) {
      options.headers = {
        Authorization: node.authHeader
      };
    }
    if (req._body) {
      options.arkime_body = bodies?.get(node) || req.body;
    }

    if (req.arkime_need_to_scroll) {
      // Save size and reset to 1000 per scroll call
      let body;
      try {
        body = JSON.parse(options.arkime_body);
      } catch (e) {
        console.log('ERROR - could not parse arkime_body for scroll', e);
        return res.status(400).send('Invalid body');
      }
      const totSize = body.size;
      body.size = 1000;
      options.arkime_body = JSON.stringify(body);

      // Add scroll parameter to url to turn on scrolling
      url.href += '&scroll=2m';

      let fullResults;
      makeRequest(url, options, function doResponse (err, result) {
        // On failure return what was gathered so far, marked failed if nothing was
        if (err || !result?.hits?.hits) {
          if (fullResults === undefined) {
            fullResults = { cluster: node.name, arkime_failed: true };
          }
          return asyncCb(null, fullResults);
        }

        // First response just save, after append
        if (fullResults === undefined) {
          fullResults = result;
          fullResults.cluster = node.name;
        } else {
          fullResults.hits.hits = fullResults.hits.hits.concat(result.hits.hits);
        }

        // We are done, return the results
        if (result.hits.hits.length === 0 || fullResults.hits.hits.length >= totSize) {
          // Clear the scroll if we have a scroll id
          if (result._scroll_id !== undefined) {
            url.pathname = '/_search/scroll';
            url.search = '';
            body = { scroll_id: result._scroll_id };
            options.arkime_body = JSON.stringify(body);
            options.method = 'DELETE';
            makeRequest(url, options);
          }

          return asyncCb(null, fullResults);
        }

        // Not done, but just keep doing a scroll, clearing any search parameters
        url.pathname = '/_search/scroll';
        url.search = '';
        body = { scroll: '2m', scroll_id: result._scroll_id };
        options.arkime_body = JSON.stringify(body);
        makeRequest(url, options, doResponse);
      });
    } else {
      // Not a scroll
      makeRequest(url, options, (err, result) => {
        result.cluster = node.name;
        if (err) { result.arkime_failed = true; }
        asyncCb(null, result);
      });
    }
  }, (err, results) => {
    // Drop failed backends so one bad cluster can't break a query the rest can
    // answer. If all failed, pass through for the per-endpoint error handling.
    if (Array.isArray(results)) {
      const good = results.filter(r => r && !r.arkime_failed);
      if (good.length > 0) { results = good; }
      for (const r of results) { if (r) { delete r.arkime_failed; } }
    }
    return finish(err, results);
  });
}

function shallowCopy (obj1, obj2) {
  for (const attrname in obj2) {
    obj1[attrname] = obj2[attrname];
  }
}

// Merge all the top level nodes fields
function simpleGatherNodes (req, res) {
  simpleGather(req, res, null, (err, results) => {
    const obj = results[0];
    for (let i = 1; i < results.length; i++) {
      shallowCopy(obj.nodes, results[i].nodes);
    }
    res.send(obj);
  });
}

// Merge all the top level tasks fields
function simpleGatherTasks (req, res) {
  simpleGather(req, res, null, (err, results) => {
    const obj = results[0];
    for (let i = 1; i < results.length; i++) {
      shallowCopy(obj.tasks, results[i].tasks);
    }
    res.send(obj);
  });
}

function shallowAdd (obj1, obj2) {
  for (const attrname in obj2) {
    if (typeof obj2[attrname] === 'number') {
      obj1[attrname] += obj2[attrname];
    }
  }
}
// For any top level number field add them together
function simpleGatherAdd (req, res) {
  simpleGather(req, res, null, (err, results) => {
    const obj = results[0];
    for (let i = 1; i < results.length; i++) {
      shallowAdd(obj, results[i]);
    }
    obj.cluster_name = 'COMBINED';
    res.send(obj);
  });
}

function simpleGatherFirst (req, res) {
  simpleGather(req, res, null, (err, results) => {
    res.send(results[0]);
  });
}

// Count for sessions indices on CH-backed clusters: dispatch to arkimeDb.ch.js
// numberOfDocuments per node and let simpleGatherAdd sum the counts.
function sessionsCount (req, res) {
  const indexParam = req.params.index;
  if (!isSessionsIndex(indexParam)) { return simpleGatherAdd(req, res); }
  const activeNodes = getActiveNodes(requestClusters(req));
  const preFetched = new Map();
  async.each(activeNodes, (node, cb) => {
    if (!node.sessionsImpl) { return cb(); }
    node.sessionsImpl.numberOfDocuments(node.toPrefix(indexParam), {})
      .then((r) => { preFetched.set(node, { count: Number(r.count || 0) }); cb(); })
      .catch((err) => {
        console.log("multies sessions _count failed for cluster '%s':", node.name, ArkimeUtil.sanitizeLine(err.message));
        preFetched.set(node, { count: 0 });
        cb();
      });
  }, () => {
    simpleGather(req, res, null, (err, results) => {
      const obj = results[0];
      for (let i = 1; i < results.length; i++) {
        shallowAdd(obj, results[i]);
      }
      obj.cluster_name = 'COMBINED';
      res.send(obj);
    }, preFetched);
  });
}

function simpleGather1Cluster (req, res) {
  req._skipReplace = true;
  if (req.query.cluster === undefined) {
    console.log('Missing cluster', ArkimeUtil.sanitizeStr(req.url));
    return res.send({ error: 'Missing cluster' });
  }
  if (req.query.cluster.split(',').length !== 1) {
    console.log('Expecting 1 cluster', ArkimeUtil.sanitizeStr(req.url));
    return res.send({ error: 'Expecting 1 cluster' });
  }

  // Remove cluster from body if there
  if (req._body) {
    let body;
    try {
      body = JSON.parse(req.body);
    } catch (e) {
      return res.status(400).send({ error: 'Invalid JSON body' });
    }
    delete body.cluster;
    req.body = JSON.stringify(body);
  }

  simpleGather(req, res, null, (err, results) => {
    res.send(results[0]);
  });
}

// Tag a route with the cluster db operation it performs, simpleGather never takes one from the request path
function clusterDbOp (op) {
  return (req, res, next) => {
    req._clusterDbOp = op;
    next();
  };
}

app.get('/_tasks', simpleGatherTasks);
app.post('/_tasks/:taskId/_cancel', simpleGather1Cluster);
app.post('/_tasks/_cancel', simpleGather1Cluster);

app.get('/_cluster/nodes/stats', simpleGather1Cluster);
app.get('/_nodes', simpleGatherNodes);
app.get('/_nodes/stats', simpleGatherNodes);
app.get('/_nodes/stats/:kinds', simpleGatherNodes);
app.get('/_cluster/health', (req, res, next) => {
  // No cluster has OpenSearch/Elasticsearch to ask, so whether they are all up
  if (anyEs) { return next(); }
  const up = getActiveNodes().length;
  return res.send({ cluster_name: 'COMBINED', status: up === nodes.length ? 'green' : (up ? 'yellow' : 'red'), number_of_nodes: up, number_of_data_nodes: up });
}, simpleGatherAdd);

// A sessions db with per period indices answers for its own, like ES with no aliases
app.get(['/:index/_aliases', '/:index/_alias'], (req, res) => {
  if (!isSessionsIndex(req.params.index)) { return simpleGatherNodes(req, res); }
  sessionsPreFetch(async (impl, index) => {
    if (!impl.listIndices) { return undefined; }
    return Object.fromEntries((await impl.listIndices(index)).map(indexName => [indexName, { aliases: {} }]));
  }, req.params.index, (preFetched) => {
    simpleGather(req, res, null, (err, results) => {
      const obj = {};
      for (const result of results) {
        for (const [key, value] of Object.entries(result)) { if (key !== 'cluster' && key !== 'error') { obj[key] = value; } }
      }
      res.send(obj);
    }, preFetched);
  });
});

app.post('/:index/_close', simpleGather1Cluster);
app.post('/:index/_open', simpleGather1Cluster);
app.post('/:index/_forcemerge', simpleGather1Cluster);

app.delete('/:index', simpleGather1Cluster);
app.delete('/MULTIPREFIX_hunts/_doc/:id', clusterDbOp('delete'), simpleGather1Cluster);
app.delete('/MULTIPREFIX_history*/_doc/:id', clusterDbOp('delete'), simpleGather1Cluster);

app.get('/MULTIPREFIX_sessions*/_refresh', (req, res) => {
  // Keep the MULTIPREFIX_ placeholder so each node's real prefix is
  // substituted in simpleGather; collapse the index list to one pattern
  req.url = '/MULTIPREFIX_sessions*/_refresh';
  return simpleGatherFirst(req, res);
});

app.get('/:index/_settings', simpleGatherFirst);
app.put('/:index/_settings', simpleGather1Cluster);

app.put('/:index1/_shrink/:index2', simpleGather1Cluster);

app.get('/_ilm/policy/*', simpleGather1Cluster);
app.put('/_ilm/policy/*', simpleGather1Cluster);

app.get('/_cluster/:type/details', function (req, res) {
  const result = { available: [], active: [], inactive: [], prefix: {} };
  for (const node of nodes) {
    result.available.push(node.name);
    result[node.active ? 'active' : 'inactive'].push(node.name);
    result.prefix[node.name] = node.sessionsPrefix;
  }
  res.json(result);
});

app.get('/:index/_status', (req, res) => {
  simpleGather(req, res, null, (err, results) => {
    const obj = results[0];
    for (let i = 1; i < results.length; i++) {
      for (const index in results[i].indices) {
        if (obj.indices[index]) {
          obj.indices[index].docs.num_docs += results[i].indices[index].docs.num_docs;
          obj.indices[index].docs.max_doc += results[i].indices[index].docs.max_doc;
        } else {
          obj.indices[index] = results[i].indices[index];
        }
      }
    }
    res.send(obj);
  });
});

app.get('/:index/_stats', (req, res) => {
  simpleGather(req, res, null, (err, results) => {
    // console.log("DEBUG - _stats results", JSON.stringify(results, null, 2));
    const obj = results[0];
    for (let i = 1; i < results.length; i++) {
      for (const index in results[i].indices) {
        if (obj.indices[index]) {
          obj.indices[index].total.docs.count += results[i].indices[index].total.docs.count;
          obj.indices[index].total.docs.deleted += results[i].indices[index].total.docs.deleted;
        } else {
          obj.indices[index] = results[i].indices[index];
        }
      }
    }
    res.send(obj);
  });
});

app.get('/_template/MULTIPREFIX_sessions3_template', (req, res) => {
  req._skipReplace = req.query.cluster !== undefined;
  simpleGather(req, res, null, (err, results) => {
    const version = (r) => r.MULTIPREFIX_sessions3_template?.mappings?._meta?.molochDbVersion;
    const versioned = results.filter(r => version(r) !== undefined);
    if (versioned.length === 0) {
      // No cluster has OpenSearch/Elasticsearch, their sessions dbs keep their own schema like a single viewer's
      if (!anyEs) {
        return res.send({ MULTIPREFIX_sessions3_template: { mappings: { _meta: { molochDbVersion: ArkimeDb.SCHEMA_VERSION } } } });
      }
      return res.send(results[0]);
    }
    res.send(versioned.reduce((min, r) => version(r) < version(min) ? r : min));
  });
});
app.put('/_template/MULTIPREFIX_sessions3_template', simpleGather1Cluster);

// one misconfigured multi-viewer must not stop multies for the others
app.put('/arkime_sids_v50', (req, res) => {
  console.log('ERROR - a multi-viewer tried to create the sessions store, set usersDbUrl and usersDbPrefix in its config.ini');
  res.status(400).send({ error: { type: 'illegal_argument_exception', reason: 'set usersDbUrl and usersDbPrefix for a multi-viewer' }, status: 400 });
});

app.get(['/users/user/:user', '/users/_doc/:user'], async (req, res) => {
  try {
    const { body: user } = await nodes[0].client.get({
      index: 'users', type: '_doc', id: req.params.user
    });
    return res.send(user);
  } catch (err) {
    console.log('ERROR - GET /users/user/%s', ArkimeUtil.sanitizeStr(req.params.user), err);
    return res.send({});
  }
});

app.post(['/users/user/:user', '/users/_doc/:user'], async (req, res) => {
  try {
    const { body: result } = await nodes[0].client.index({
      index: 'users', type: '_doc', id: req.params.user, body: req.body, refresh: true
    });
    return res.send(result);
  } catch (err) {
    console.log('ERROR - POST /users/user/%s', ArkimeUtil.sanitizeStr(req.params.user), err);
    return res.send({});
  }
});

app.get('/_cat/master', async (req, res) => {
  try {
    const { body: result } = await nodes[0].client.cat.master({ format: 'json' });
    return res.send(result);
  } catch (err) {
    console.log('ERROR - GET /_cat/master', err);
    return res.send({});
  }
});

app.get('/_cat/*', (req, res) => {
  simpleGather(req, res, null, (err, results) => {
    let obj = results[0];
    for (let i = 1; i < results.length; i++) {
      if (results[i].error) {
        console.log('ERROR - GET', req.url, req.query.index, req.query.type, results[i].error);
      }
      obj = obj.concat(results[i]);
    }
    res.send(obj);
  });
});

// Runs fn(impl, the node's index) for each active cluster with a sessionsImpl, an undefined answer goes to the cluster's ES
function sessionsPreFetch (fn, index, cb) {
  const preFetched = new Map();
  async.each(getActiveNodes(), (node, nodeCb) => {
    if (!node.sessionsImpl) { return nodeCb(); }
    fn(node.sessionsImpl, node.toPrefix(index)).then((result) => {
      if (result !== undefined) { preFetched.set(node, result); }
    }).catch((err) => {
      console.log("multies sessions request failed for cluster '%s':", node.name, ArkimeUtil.sanitizeLine(err.message));
      preFetched.set(node, { error: err.message });
    }).then(() => nodeCb());
  }, () => cb(preFetched));
}

app.get(['/:index/:type/_search', '/:index/_search'], clusterDbOp('search'), (req, res) => {
  if (!isSessionsIndex(req.params.index)) { return getSearch(req, res); }
  sessionsPreFetch((impl, index) => impl.searchSessions(index, { query: { match_all: {} }, size: Number(req.query.size ?? 10) }, {}), req.params.index, (preFetched) => getSearch(req, res, preFetched));
});

function getSearch (req, res, preFetched) {
  simpleGather(req, res, null, (err, results) => {
    const obj = results[0];
    obj.hits ??= { total: 0, hits: [] };
    for (let i = 1; i < results.length; i++) {
      if (results[i].error || !results[i].hits) {
        console.log('ERROR - GET _search', ArkimeUtil.sanitizeLine(req.params.index), ArkimeUtil.sanitizeLine(results[i].error));
        continue;
      }
      obj.hits.total += results[i].hits.total;
      obj.hits.hits = obj.hits.hits.concat(results[i].hits.hits);
    }
    res.send(obj);
  }, preFetched);
}

app.get('/:index/:type/:id', clusterDbOp('get'), function (req, res) {
  if (isSessionsIndex(req.params.index)) {
    const activeNodes = getActiveNodes(requestClusters(req));
    const preFetched = new Map();
    return async.each(activeNodes, (node, cb) => {
      if (!node.sessionsImpl) { return cb(); }
      node.sessionsImpl.getSession(req.params.id, {})
        .then((hit) => {
          if (hit) {
            preFetched.set(node, { _id: hit._id, _index: hit._index, _source: hit._source, fields: hit.fields, found: true });
          } else {
            preFetched.set(node, { _id: req.params.id, _index: req.params.index, found: false });
          }
          cb();
        })
        .catch((err) => {
          console.log("multies sessions get failed for cluster '%s':", node.name, ArkimeUtil.sanitizeLine(err.message));
          preFetched.set(node, { _id: req.params.id, found: false, error: err.message });
          cb();
        });
    }, () => {
      simpleGather(req, res, null, (err, results) => {
        for (let i = 0; i < results.length; i++) {
          if (results[i].found) {
            if (results[i]._source) { results[i]._source.cluster = results[i].cluster; }
            if (results[i].fields) { results[i].fields.cluster = results[i].cluster; }
            return res.send(results[i]);
          }
        }
        res.send(results[0]);
      }, preFetched);
    });
  }

  simpleGather(req, res, null, (err, results) => {
    for (let i = 0; i < results.length; i++) {
      if (results[i].found) {
        if (results[i]._source) {
          results[i]._source.cluster = results[i].cluster;
        }
        if (results[i].fields) {
          results[i].fields.cluster = results[i].cluster;
        }
        return res.send(results[i]);
      }
    }
    res.send(results[0]);
  });
});

app.get('/_cluster/settings', function (req, res) {
  const names = requestClusters(req);
  if (names) {
    req.url = req.url.replace(/cluster=[^&]*(&|$)/g, ''); // remove cluster from URL
    req._skipReplace = true;
  }
  if (names?.length !== 1) {
    res.send({ persistent: {}, transient: {} });
  } else {
    simpleGather(req, res, null, (err, results) => {
      res.send(results[0]);
    });
  }
});

app.put('/_cluster/settings', simpleGather1Cluster);

app.head(/^\/$/, function (req, res) {
  res.send('');
});

app.get(/^\/$/, function (req, res) {
  if (!anyEs) { return res.send({ cluster_name: 'COMBINED', version: { number: 'multies' } }); }
  simpleGather(req, res, null, (err, results) => {
    res.send(results[0]);
  });
});

// Facets are a pain, we convert from array to map to back to array
/// ///////////////////////////////////////////////////////////////////////////////

function facet2Obj (field, facet) {
  const obj = Object.create(null);
  for (let i = 0; i < facet.length; i++) {
    obj[facet[i][field]] = facet[i];
  }
  return obj;
}

function facet2Arr (facet, type) {
  let arr = [];
  for (const attrname in facet) {
    arr.push(facet[attrname]);
  }

  if (type === 'histogram') {
    arr = arr.sort((a, b) => { return a.key - b.key; });
  } else {
    arr = arr.sort((a, b) => { return b.count - a.count; });
  }
  return arr;
}

function facetConvert2Obj (facets) {
  for (const facetname in facets) {
    if (facets[facetname]._type === 'histogram') {
      facets[facetname].entries = facet2Obj('key', facets[facetname].entries);
    } else if (facets[facetname]._type === 'terms') {
      facets[facetname].terms = facet2Obj('term', facets[facetname].terms);
    } else {
      console.log('Unknown facet type', facets[facetname]._type);
    }
  }
}

function facetConvert2Arr (facets) {
  for (const facetname in facets) {
    const facetarray = facets[facetname]._type === 'histogram' ? 'entries' : 'terms';
    facets[facetname][facetarray] = facet2Arr(facets[facetname][facetarray], facets[facetname]._type);
  }
}

function facetAdd (obj1, obj2) {
  for (const facetname in obj2) {
    const facetarray = obj1[facetname]._type === 'histogram' ? 'entries' : 'terms';

    obj1[facetname].total += obj2[facetname].total;
    obj1[facetname].missing += obj2[facetname].missing;
    obj1[facetname].other += obj2[facetname].other;

    for (const entry in obj2[facetname][facetarray]) {
      if (!Object.hasOwn(obj1[facetname][facetarray], entry)) {
        obj1[facetname][facetarray][entry] = obj2[facetname][facetarray][entry];
      } else {
        const o1 = obj1[facetname][facetarray][entry];
        const o2 = obj2[facetname][facetarray][entry];

        o1.count += o2.count;
        if (o1.total) {
          o1.total += o2.total;
        }
      }
    }
  }
}

// The most files a file expression can match, the same as Db.fileNameToFiles
const MAX_FILES = 10000;

function fixQuery (node, body, doneCb) {
  try {
    body = JSON.parse(body);
  } catch (e) {
    console.log('ERROR - could not parse body in fixQuery', e);
    return doneCb(null, body);
  }

  // Reset from & size since we do aggregation
  if (body.size) {
    body.size = (+body.size) + ((+body.from) || 0);
  }

  delete body.from;
  // an ES cluster ranks the buckets itself before they are merged
  if (!node.sessionsImpl) { DbESImpl.rankEmptyMetricsLast(body.aggregations ?? body.aggs); }

  let outstanding = 0;
  let finished = 0;
  let outerErr = null;

  function convert (qParent, obj) {
    for (const item in obj) {
      doProcess(qParent, obj, item);
    }
  }

  function doProcess (qParent, obj, item) {
    let query;

    if (item === 'index' && obj[item] === 'arkime_lookups') {
      obj[item] = `${node.prefix}lookups`;
    } else if (item === 'fileand' && typeof obj[item] === 'string') {
      const qName = obj.fileand;
      delete obj.fileand;
      outstanding++;

      if (qName[0] === '/' && qName[qName.length - 1] === '/') {
        query = { query: { regexp: { name: qName.substring(1, qName.length - 1) } } };
      } else if (qName.indexOf('*') !== -1) {
        query = { query: { wildcard: { name: qName } } };
      } else {
        query = { query: { term: { name: qName } } };
      }
      // A failed lookup fails the cluster, no files inside a negated file term would match everything
      const filesDone = (err, files, total) => {
        outstanding--;
        // Without all of them a negated file term would match the rest
        if (!err && total > files.length) {
          err = new Error(`File '${qName}' matches ${total} files, only ${files.length} can be searched`);
          console.log("ERROR - multies files lookup for cluster '%s':", node.name, ArkimeUtil.sanitizeLine(err.message));
        }
        outerErr ??= err;
        // A node's files are one terms, a clause per file runs into the db's clause limit
        const nums = new Map();
        for (const file of files) {
          if (!nums.has(file.node)) { nums.set(file.node, []); }
          nums.get(file.node).push(file.num);
        }
        obj.bool = { should: [] };
        for (const [fileNode, fileIds] of nums) {
          obj.bool.should.push({ bool: { filter: [{ term: { node: fileNode } }, { terms: { fileId: fileIds } }] } });
        }
        if (obj.bool.should.length === 0) {
          // An empty should matches everything, no files must match nothing
          obj.bool = { must_not: [{ match_all: {} }] };
        }
        if (finished && outstanding === 0) {
          doneCb(outerErr, body);
        }
      };
      if (node.clusterDb?.viewer) {
        node.clusterDb.viewer.clusterDb('files', 'search', undefined, {}, JSON.stringify({ ...query, size: MAX_FILES }))
          .then((result) => filesDone(null, result.hits.hits.map(h => h._source), result.hits.total?.value ?? result.hits.total))
          .catch((err) => {
            console.log("ERROR - multies viewer files lookup for cluster '%s':", node.name, ArkimeUtil.sanitizeLine(err.message));
            filesDone(err, []);
          });
      } else if (node.clusterDb?.conn) {
        node.clusterDb.conn.collection('files', DbClusterImpl.collectionOptions('files')).find({ where: ESConnection.decompile(query.query), size: MAX_FILES })
          .then(({ data, total }) => filesDone(null, data.map(h => h.doc), total))
          .catch((err) => {
            console.log("ERROR - multies cluster db files lookup for cluster '%s':", node.name, ArkimeUtil.sanitizeLine(err.message));
            filesDone(err, []);
          });
      } else {
        (node.clusterDb?.client ?? node.client).search({ index: node.clusterPrefix + 'files', size: MAX_FILES, track_total_hits: true, body: query }, (err, result) => {
          if (err) {
            console.log("ERROR - multies files lookup for cluster '%s':", node.name, ArkimeUtil.sanitizeLine(err.message));
            return filesDone(err, []);
          }
          filesDone(null, result.body.hits.hits.map(h => h._source), result.body.hits.total?.value ?? result.body.hits.total);
        });
      }
    } else if (typeof obj[item] === 'object') {
      convert(obj, obj[item]);
    }
  }

  convert(null, body);
  if (outstanding === 0) {
    return doneCb(outerErr, body);
  }

  finished = 1;
}

// One cluster's aggregations are the answer as they are, percentiles can't go through the merge
function finishAggregations (obj, results, get = r => r) {
  const only = results.length === 1 ? get(results[0])?.aggregations : undefined;
  if (only) {
    obj.aggregations = only;
  } else {
    aggConvert2Arr(obj.aggregations);
  }
}

function combineResults (obj, result, only = false) {
  if (!result.hits) {
    console.log('NO RESULTS', ArkimeUtil.sanitizeLine(result.error ?? ''));
    return;
  }

  obj.hits.total += result.hits.total;
  obj.hits.missing += result.hits.missing;
  obj.hits.other += result.hits.other;
  if (result.hits.hits) {
    const hits = result.hits.hits;
    for (let i = 0; i < hits.length; i++) {
      hits[i].cluster = result.cluster;
      if (hits[i]._source) {
        hits[i]._source.cluster = result.cluster;
      }
      if (hits[i].fields) {
        hits[i].fields.cluster = result.cluster;
      }
    }
    obj.hits.hits = obj.hits.hits.concat(result.hits.hits);
  }
  if (obj.facets) {
    facetConvert2Obj(result.facets);
    facetAdd(obj.facets, result.facets);
  }

  if (obj.aggregations && result.aggregations && !only) {
    aggConvert2Obj(result.aggregations);
    aggAdd(obj.aggregations, result.aggregations);
  }
}

function sortResultsAndTruncate (search, obj) {
  // Resort items
  if (search.sort && search.sort.length > 0) {
    const sortorder = [];
    for (let i = 0; i < search.sort.length; i++) {
      sortorder[i] = search.sort[i][Object.keys(search.sort[i])[0]].order === 'asc' ? 1 : -1;
    }

    obj.hits.hits = obj.hits.hits.sort((a, b) => {
      for (let i = 0; i < sortorder.length; i++) {
        if (a.sort[i] === b.sort[i]) {
          continue;
        }
        if (typeof a.sort[i] === 'string') {
          return sortorder[i] * a.sort[i].localeCompare(b.sort[i]);
        } else {
          return sortorder[i] * (a.sort[i] - b.sort[i]);
        }
      }
      return 0;
    });
  }

  if (search.size) {
    const from = +search.from || 0;
    obj.hits.hits = obj.hits.hits.slice(from, from + (+search.size));
  }
}
function newResult (search) {
  const result = { hits: { hits: [], total: 0 } };
  if (search.facets) {
    result.facets = {};
    for (const facet in search.facets) {
      if (search.facets[facet].histogram) {
        result.facets[facet] = { entries: [], _type: 'histogram', total: 0, other: 0, missing: 0 };
      } else {
        result.facets[facet] = { terms: [], _type: 'terms', total: 0, other: 0, missing: 0 };
      }
    }
  }
  if (search.aggregations) {
    result.aggregations = newAggregations(search.aggregations);
  }
  return result;
}

// A portal's node may have connected since the last ping, the multi viewer loads the fields again when one does
async function pingPortals (req, res, next) {
  await Promise.all(nodes.filter(node => node.portal && !node.active).map(async (node) => { node.active = await pingNode(node); }));
  next();
}

// The multi viewer turns everyone's expressions, forced ones too, into searches of every cluster with these definitions.
// So the first cluster to define a field wins, in multiESNodes order with the portals' last, and one that is down keeps
// the definitions it had. A portal cluster can only add fields that use none of the names an earlier one has, and only
// once every cluster that isn't a portal has answered.
const FIELD_NAMES = ['dbField', 'dbField2', 'fieldECS'];
const fieldNames = ({ _id, _source: f }) => [_id, ...FIELD_NAMES.map(key => f[key]), ...(f.aliases ?? [])].filter(Boolean);

// Everyone's searches run a field's regex over all the field names, so from a portal only one that can't take long: like
// the ones capture has, with one repeat at most
function isQuickField (hit) {
  if (fieldNames(hit).some(n => n.length > 256)) { return false; }
  if (hit._source.regex === undefined) { return true; }
  let repeats = 0;
  const rest = hit._source.regex.replace(/\(\?:\(\?!(?:\\\.)?(?:[\w.\\]+|\([\w|]+\))\$\)\.\)\*|\[a-z\]\+/g, () => { repeats++; return ''; });
  return repeats <= 1 && rest.length <= 256 && /^[\w\\.^$()|]*$/.test(rest);
}

function mergeFields (results, only) {
  const warn = (node, id, msg, ...args) => {
    node.fieldWarnings ??= new Set();
    if (node.fieldWarnings.has(id) || node.fieldWarnings.size >= 100) { return; }
    node.fieldWarnings.add(id);
    console.log(`WARNING - cluster '%s' field '%s' ${msg}`, node.name, ArkimeUtil.sanitizeLine(id), ...args);
  };
  const byName = new Map(results.map(result => [result.cluster, result]));
  const merged = new Map();
  const owners = new Map([['cluster', 'multies']]); // each name a field has -> the first cluster with it
  const ordered = [...nodes.filter(node => !node.portal), ...nodes.filter(node => node.portal)];
  let missing;
  for (const node of ordered.filter(n => !only || only.includes(n.name))) {
    const hits = byName.get(node.name)?.hits?.hits;
    if (Array.isArray(hits) && !byName.get(node.name).error) { node.lastFields = hits.filter(Config.isValidFieldDoc); }
    if (!node.portal && !node.lastFields) { missing ??= node; }
    if (node.portal && missing) {
      if (!node.fieldsWait) { console.log("WARNING - not using the fields of cluster '%s' until cluster '%s' has answered", node.name, missing.name); }
      node.fieldsWait = true;
      continue;
    }
    const added = [];
    for (const hit of node.lastFields ?? []) {
      const first = merged.get(hit._id);
      if (first) {
        const differs = [...FIELD_NAMES, 'type'].find(key => (first.hit._source[key] ?? '') !== (hit._source[key] ?? ''));
        if (differs) { warn(node, hit._id, "has a different %s, using the one of cluster '%s'", differs, first.node.name); }
        continue;
      }
      if (node.portal) {
        const taken = fieldNames(hit).find(n => owners.has(n));
        if (taken) { warn(node, hit._id, "isn't used, cluster '%s' has a field with the name '%s'", owners.get(taken), ArkimeUtil.sanitizeLine(taken)); continue; }
        if (!isQuickField(hit)) { warn(node, hit._id, 'isn\'t used, its regex or a name is too complex'); continue; }
      }
      merged.set(hit._id, { hit, node });
      added.push(hit);
    }
    // After the loop, one cluster's fields may share names
    for (const hit of added) { for (const n of fieldNames(hit)) { if (!owners.has(n)) { owners.set(n, node.name); } } }
  }
  return [...merged.values()].map(({ hit }) => hit);
}

app.post(['/MULTIPREFIX_fields/field/_search', '/MULTIPREFIX_fields/_search'], pingPortals, clusterDbOp('search'), function (req, res) {
  const only = requestClusters(req);
  simpleGather(req, res, null, (err, results) => {
    const obj = {
      hits: {
        total: 0,
        hits: []
      }
    };

    for (const { error } of results) {
      if (error) { console.log('ERROR - POST /fields/field/_search', ArkimeUtil.sanitizeLine(error)); } // the other clusters' fields still work
    }
    obj.hits.hits = mergeFields(results, only);
    obj.hits.total = obj.hits.hits.length;

    const fieldsMap = Object.create(null);
    for (const { _source: f } of obj.hits.hits) {
      for (const dbName of [f?.fieldECS, f?.dbField2, f?.dbField]) { if (dbName) { fieldsMap[dbName] = f; } }
    }
    sessionsFieldsMap = fieldsMap;

    // Add the cluster field definition for multi-viewer
    if (!obj.hits.hits.some(hit => hit._id === 'cluster')) {
      obj.hits.total++;
      obj.hits.hits.push({
        _index: 'fields_v30',
        _id: 'cluster',
        _source: {
          friendlyName: 'Cluster',
          group: 'general',
          help: 'Cluster name the session was recorded on (multi-viewer only)',
          type: 'termfield',
          dbField2: 'cluster'
        }
      });
    }

    res.send(obj);
  });
});

app.post(['/:index/:type/_search', '/:index/_search'], clusterDbOp('search'), function (req, res) {
  const bodies = new Map();
  const preFetched = new Map();
  let search;
  try {
    search = JSON.parse(req.body);
  } catch (e) {
    return res.status(400).send({ error: 'Invalid JSON body' });
  }

  if (+search.size + (+search.from || 0) > 10000) {
    req.arkime_need_to_scroll = true;
  }
  // console.log("DEBUG - INCOMING SEARCH", JSON.stringify(search, null, 2));
  if (search.cluster) {
    req.query.cluster = search.cluster;
    delete search.cluster;
    req.body = JSON.stringify(search);
  }

  const indexParam = req.params.index;
  const sessionsRoute = isSessionsIndex(indexParam);
  const activeNodes = getActiveNodes(requestClusters(req));
  async.each(activeNodes, (node, asyncCb) => {
    fixQuery(node, req.body, (err, body) => {
      // console.log("DEBUG - OUTGOING SEARCH", node, JSON.stringify(body, null, 2));
      if (err) {
        preFetched.set(node, { arkime_failed: true, error: err.message });
        return asyncCb(null);
      }
      if (node.sessionsImpl && sessionsRoute) {
        node.sessionsImpl.searchSessions(node.toPrefix(indexParam), body, {})
          .then((result) => {
            preFetched.set(node, result);
            asyncCb(null);
          })
          .catch((err) => {
            console.log("multies sessions search failed for cluster '%s':", node.name, ArkimeUtil.sanitizeLine(err.message));
            preFetched.set(node, { hits: { total: 0, hits: [] }, error: err.message });
            asyncCb(null);
          });
        return;
      }
      bodies.set(node, JSON.stringify(body));
      asyncCb(null);
    });
  }, (err) => {
    simpleGather(req, res, bodies, (err, results) => {
      const obj = newResult(search);

      for (let i = 0; i < results.length; i++) {
        combineResults(obj, results[i], results.length === 1);
      }

      if (obj.facets) {
        facetConvert2Arr(obj.facets);
      }

      if (obj.aggregations) {
        finishAggregations(obj, results);
      }

      sortResultsAndTruncate(search, obj);

      res.send(obj);
    }, preFetched);
  });
});

function msearch (req, res) {
  const lines = req.body.split(/[\r\n]/);
  const bodies = new Map();
  const preFetched = new Map();
  const activeNodes = getActiveNodes();
  async.each(activeNodes, (node, nodeCb) => {
    if (node.sessionsImpl) {
      const pairs = []; // {header, query}
      let allSessions = true;
      for (let i = 0; i + 1 < lines.length; i += 2) {
        if (lines[i] === '' && lines[i + 1] === '') { continue; }
        let header;
        try { header = lines[i] === '{}' || lines[i] === '' ? {} : JSON.parse(lines[i]); } catch (e) { allSessions = false; break; }
        const idx = Array.isArray(header.index) ? header.index[0] : header.index;
        if (!isSessionsIndex(idx)) { allSessions = false; break; }
        pairs.push({ header, query: lines[i + 1] });
      }
      if (allSessions && pairs.length) {
        return Promise.all(pairs.map((pair) => new Promise((resolve, reject) => {
          fixQuery(node, pair.query, (err, fixed) => {
            if (err) { return reject(err); }
            const idx = Array.isArray(pair.header.index) ? pair.header.index[0] : pair.header.index;
            node.sessionsImpl.searchSessions(node.toPrefix(idx), fixed, {})
              .then(resolve)
              .catch((err2) => {
                console.log("multies sessions msearch failed for cluster '%s':", node.name, ArkimeUtil.sanitizeLine(err2.message));
                resolve({ hits: { total: 0, hits: [] }, error: err2.message });
              });
          });
        }))).then((responses) => {
          preFetched.set(node, { responses });
        }).catch((err) => {
          preFetched.set(node, { arkime_failed: true, error: err.message });
        }).then(() => nodeCb());
      }
    }
    const nlines = [];
    async.eachSeries(lines, (line, lineCb) => {
      if (line === '{}' || line === '') {
        nlines.push('{}');
        return lineCb();
      }
      fixQuery(node, line, (err, body) => {
        nlines.push(JSON.stringify(body));
        lineCb(err);
      });
    }, (err) => {
      if (err) {
        preFetched.set(node, { arkime_failed: true, error: err.message });
        return nodeCb();
      }
      bodies.set(node, node.toPrefix(nlines.join('\n') + '\n'));
      nodeCb();
    });
  }, (err) => {
    simpleGather(req, res, bodies, (err, results) => {
      // no cluster answered (unknown cluster, or all of them down)
      if (err || !Array.isArray(results[0]?.responses)) {
        return res.status(500).send({ error: 'No cluster answered the msearch' });
      }
      const obj = { responses: [] };
      for (let h = 0; h < results[0].responses.length; h++) {
        obj.responses[h] = newResult(JSON.parse(lines[h * 2 + 1]));

        for (let i = 0; i < results.length; i++) {
          combineResults(obj.responses[h], results[i].responses[h], results.length === 1);
        }

        if (obj.responses[h].facets) {
          facetConvert2Arr(obj.responses[h].facets);
        }

        if (obj.responses[h].aggregations) {
          finishAggregations(obj.responses[h], results, r => r.responses[h]);
        }

        sortResultsAndTruncate(JSON.parse(lines[h * 2 + 1]), obj.responses[h]);
      }

      res.send(obj);
    }, preFetched);
  });
}

app.post(['/:index/:type/:id/_update', '/:index/_update/:id'], async (req, res) => {
  let body;
  try {
    body = JSON.parse(req.body);
  } catch (e) {
    return res.status(400).send({ error: 'Invalid JSON body' });
  }
  const cluster = req.query.cluster ?? body.cluster;
  const node = cluster ? nodesByName.get(String(cluster)) : undefined;
  if (node) {
    delete body.cluster;

    const index = node.toPrefix(req.params.index);
    const id = req.params.id;

    if (node.sessionsImpl && isSessionsIndex(req.params.index)) {
      try {
        const result = await node.sessionsImpl.updateSession(index, id, body);
        return res.send(result);
      } catch (err) {
        console.log('ERROR - CH /%s/%s/%s/_update', ArkimeUtil.sanitizeStr(req.params.index), ArkimeUtil.sanitizeStr(req.params.type), ArkimeUtil.sanitizeStr(req.params.id), err);
        return res.send({});
      }
    }

    const collName = clusterDbCollection(node, req.path);
    if (collName) {
      try {
        const result = await clusterDbAnswer(node, collName, 'update', id, req.query, JSON.stringify(body));
        return res.status(result.status ?? 200).send(result);
      } catch (err) {
        console.log('ERROR - cluster db /%s/_update/%s', ArkimeUtil.sanitizeStr(req.params.index), ArkimeUtil.sanitizeStr(req.params.id), ArkimeUtil.sanitizeLine(err.message));
        return res.status(400).send({ error: err.message });
      }
    }

    const params = {
      retry_on_conflict: 3,
      index,
      body,
      id,
      timeout: '10m'
    };
    if (['true', 'wait_for', 'false'].includes(req.query.refresh)) { params.refresh = req.query.refresh; }

    try {
      const client = node.clusterDb?.client && isClusterDbPath(req.path) ? node.clusterDb.client : node.client;
      const { body: result } = await client.update(params);
      return res.send(result);
    } catch (err) {
      console.log('ERROR - /%s/%s/%s/_update', ArkimeUtil.sanitizeStr(req.params.index), ArkimeUtil.sanitizeStr(req.params.type), ArkimeUtil.sanitizeStr(req.params.id), err);
      return res.send({});
    }
  } else {
    console.log('ERROR - body of the request does not contain cluster field', req.method, req.url, req.body);
    return res.end();
  }
});

// An error when no cluster saved it, like an unknown one, so the viewer knows to try again
app.post(['/:index/history', '/*history*/_doc'], clusterDbOp('history'), (req, res) => {
  simpleGather(req, res, null, (err, results) => {
    if (err || results.every(result => result.arkime_failed || result.error)) {
      return res.status(502).send({ error: 'No cluster saved the history' });
    }
    res.send(results.find(result => !result.arkime_failed && !result.error));
  });
});

app.post('/:index/:type/_msearch', msearch);
app.post('/_msearch', msearch);

app.get('/:index/_count', clusterDbOp('count'), sessionsCount);
app.post('/:index/_count', clusterDbOp('count'), sessionsCount);
app.get('/:index/:type/_count', clusterDbOp('count'), sessionsCount);
app.post('/:index/:type/_count', clusterDbOp('count'), sessionsCount);

app.post('/_cache/clear', simpleGather1Cluster);
app.post('/_cluster/reroute', simpleGather1Cluster);
app.get('/MULTIPREFIX_*/_flush', clusterDbsToo('flush'), clusterDbOp('refresh'), simpleGather1Cluster);
app.get('/MULTIPREFIX_*/_refresh', clusterDbsToo('refresh'), clusterDbOp('refresh'), simpleGather1Cluster);

app.post('/MULTIPREFIX_hunts/_doc', clusterDbOp('index'), simpleGather1Cluster);
app.put('/MULTIPREFIX_hunts/_doc/:id', clusterDbOp('index'), simpleGather1Cluster);
app.put('/MULTIPREFIX_dstats/_doc/:id', clusterDbOp('index'), simpleGather1Cluster);

if (ArkimeConfig.regressionTests) {
  app.post('/regressionTests/shutdown', function (req, res) {
    process.exit(0);
  });
}

// Always answer, a viewer waits minutes for a request that isn't and can't close its connection until then
app.use((req, res) => {
  console.log('UNKNOWN', req.method, ArkimeUtil.sanitizeStr(req.url));
  res.status(404).send({ error: 'Not supported by multies' });
});

// Replace the default express error handler
app.use(ArkimeUtil.expressErrorHandler);

/// ///////////////////////////////////////////////////////////////////////////////
/// / Main
/// ///////////////////////////////////////////////////////////////////////////////

// Ping (HEAD /) periodically to know which nodes are active, resolves to whether this one is
function pingNode (node) {
  if (node.isViewer) {
    return node.clusterDb.viewer.ping().then(() => true, (err) => {
      console.log("ERROR - multies can't use the viewer of cluster '%s':", node.name, ArkimeUtil.sanitizeLine(err.message));
      return false;
    });
  }
  if (!node.client) { return Promise.resolve(true); }
  return new Promise((resolve) => {
    node.client.ping({}, {
      requestTimeout: 3 * 1000 // ping usually has a 3000ms timeout
    }, (error) => resolve(!error));
  });
}

async function pingNodes ({ logOnly = false } = {}) {
  const active = await Promise.all(nodes.map(pingNode));
  nodes.forEach((node, i) => {
    if (!active[i]) { console.log(node.isViewer ? 'The viewer is down at ' : 'OpenSearch/Elasticsearch is down at ', node.safe); }
    if (!logOnly) { node.active = active[i]; }
  });
}

setInterval(() => pingNodes(), 1 * 60 * 1000); // 1*60*1000 ms

// A type:viewer cluster, its viewer answers for the sessions and the cluster db
function connectViewer (node, remoteClusters) {
  const fail = (msg) => {
    console.log(`ERROR - multiESNodes cluster '${node.name}' ${msg}`);
    process.exit(1);
  };
  if (node.notForViewer) { fail(`can't have ${node.notForViewer} with type:viewer, the viewer has its own settings`); }
  const ownSecret = Config.get('serverSecret') || Config.get('passwordSecret');
  if (node.portal) { return connectPortal(node, ownSecret, fail); }
  if (/^portal:/i.test(node.url)) { fail('has a bad url, it must be portal://<node name>'); }
  const remote = remoteClusters[node.name];
  const secret = node.serverSecret || remote?.serverSecret || remote?.passwordSecret || ownSecret;
  if (!secret) { fail('needs its viewer\'s serverSecret, in its [remote-clusters] entry or as serverSecret:<secret>'); }

  try {
    const viewer = new MultiesViewer({ clusterName: node.name, url: node.url, secret, httpAgent, httpsAgent, timeout: backendTimeout });
    node.sessionsImpl = viewer;
    node.clusterDb = { viewer };
  } catch (err) {
    fail(`has a bad url: ${ArkimeUtil.sanitizeLine(err.message)}`);
  }
  console.log(`multies: viewer backend for cluster '${node.name}'`);
}

// Where the multi viewer listens, it has the packet portals
function multiViewerUrl () {
  const url = Config.get('multiESPortalUrl');
  if (url) { return url; }
  const viewHost = Config.get('viewHost');
  const host = !viewHost || ['0.0.0.0', '::'].includes(viewHost) ? '127.0.0.1' : viewHost;
  return `${Config.isHTTPS() ? 'https' : 'http'}://${host.includes(':') ? `[${host}]` : host}:${Config.get('viewPort', '8005')}${Config.basePath()}`;
}

// A portal://<node> cluster, asked through the multi viewer. Its secret is the multi viewer's, a portal needs that too
function connectPortal (node, secret, fail) {
  if (node.serverSecret) { fail('can\'t have serverSecret with portal://, its viewer has to have the same one as the multi viewer'); }
  if (!secret) { fail('needs serverSecret or passwordSecret set, the same as the multi viewer and the node have'); }
  const url = multiViewerUrl();
  try {
    const agent = new https.Agent({ keepAlive: true, keepAliveMsecs: 5000, maxSockets: 100, ...esSSLOptions, rejectUnauthorized: !ArkimeConfig.isInsecure([url]) });
    const viewer = new MultiesViewer({ clusterName: node.portal, url, secret, httpAgent, httpsAgent: agent, timeout: backendTimeout });
    node.sessionsImpl = viewer;
    node.clusterDb = { viewer };
  } catch (err) {
    fail(`can't use multiESPortalUrl: ${ArkimeUtil.sanitizeLine(err.message)}`);
  }
  console.log(`multies: packet portal backend for cluster '${node.name}', node '${node.portal}' through ${ArkimeUtil.redactUrls(url)}`);
}

// The clients and backends for a cluster's own dbs
async function connectDbs (node) {
  const esClientOptions = {
    node: node.esUrl,
    requestTimeout: 300000,
    maxRetries: 2,
    ssl: esSSLOptions
  };
  if (node.esAuth) { esClientOptions.auth = node.esAuth; }
  if (node.hasEs) { node.client = new Client(esClientOptions); }

  const { sessionsUrl, clusterDbUrl } = node;
  const SessionsImpl = ArkimeDb.sessionsImpl(sessionsUrl);
  if (!SessionsImpl && !ArkimeConfig.isEsUrl(sessionsUrl)) {
    console.log(`ERROR - multiESNodes sessions db for cluster '${node.name}' can't be '${sessionsUrl.split(':')[0]}', set sessionsDbUrl to OpenSearch/Elasticsearch, arkstore, ClickHouse or a dbPlugins sessions scheme`);
    process.exit(1);
  }
  if (SessionsImpl) {
    try {
      node.sessionsImpl = new SessionsImpl({ sessionsDbUrl: sessionsUrl, prefix: node.sessionsPrefix, insecure: ArkimeConfig.isInsecure([sessionsUrl]), caTrustFile: ArkimeConfig.get('caTrustFile'), fieldsMap: () => sessionsFieldsMap, EsQuery: require('../common/esQuery') });
      console.log(`multies: ${sessionsUrl.split(':')[0]} sessions backend for cluster '${node.name}'`);
    } catch (err) {
      console.log("multies: failed to create the sessions backend for cluster '%s':", node.name, ArkimeUtil.sanitizeLine(err.message));
      process.exit(1);
    }
  }

  // The cluster's own ES is used unless its dbUrl keeps capture's metadata, hunts and history elsewhere
  if (!clusterDbUrl) { return; }
  if (node.clusterEsUrl) {
    // Another OpenSearch/Elasticsearch with the cluster's credentials, its requests pass straight through
    node.clusterDb = { client: new Client({ ...esClientOptions, node: node.clusterEsUrl }) };
  } else if (ArkimeUtil.dbHoldsCluster(clusterDbUrl)) {
    node.clusterDb = { conn: ArkimeUtil.dbConnect(clusterDbUrl, { prefix: node.clusterPrefix, cluster: true }) };
    await DbClusterImpl.loadBaseFields(node.clusterDb.conn.collection('fields'));
  } else {
    console.log(`ERROR - multiESNodes dbUrl for cluster '${node.name}' must be OpenSearch/Elasticsearch, postgres://, sqlite:// or a dbPlugins cluster scheme, set sessionsDbUrl too for a sessions only db like ClickHouse`);
    process.exit(1);
  }
  console.log(`multies: ${clusterDbUrl.split(':')[0]} cluster db for cluster '${node.name}'`);
}

async function checkVersion (node) {
  if (!node.client) { return; }
  try {
    const { body: data } = await node.client.info();

    if (data.version.distribution === 'opensearch') {
      if (data.version.number.match(/^[0]/)) {
        console.log(`ERROR - OpenSearch ${data.version.number} not supported, OpenSearch 1.0.0 or later required.`);
        process.exit(1);
      }
    } else {
      if (data.version.number.match(/^([0-6]|7\.[0-9]\.)/)) {
        console.log(`ERROR - ES ${data.version.number} not supported, ES 7.10.0 or later required.`);
        process.exit(1);
      }
    }
  } catch (err) {
    console.log(err);
  }
}

async function premain () {
  await Config.initialize();

  const entries = Config.getArray('multiESNodes', '', ';');
  if (entries.length === 0 || entries[0] === '') {
    console.log('ERROR - Empty multiESNodes');
    process.exit(1);
  }

  nodes = entries.map(entry => new MultiesNode(entry));
  for (const node of nodes) {
    if (!node.name) {
      console.log('ERROR - name is missing in multiESNodes for', node.safe, 'Set node name as multiESNodes=http://example1:9200,name:<friendly-name-1>;http://example2:9200,name:<friendly-name-2>');
      process.exit(1);
    }
    if (node.safe.toLowerCase().includes(',http')) {
      console.log('WARNING - multiESNodes may be using a comma as a host delimiter, change to semicolon');
    }
    nodesByName.set(node.name, node);
  }
  anyEs = nodes.some(node => node.hasEs);

  // Where the multi viewer has each cluster's secret already, to get packets from its viewers
  const remoteClusters = Config.configMap('remote-clusters', 'moloch-clusters');
  for (const node of nodes) {
    if (node.isViewer) {
      connectViewer(node, remoteClusters);
    } else {
      await connectDbs(node);
    }
  }

  nodes.forEach(checkVersion);
  console.log(nodes.map(node => node.safe));
  // Says now, not in a minute, that a secret is wrong. One that isn't up yet stays active, it may be starting too
  if (nodes.some(node => node.isViewer)) { pingNodes({ logOnly: true }); }

  const multiESHost = Config.get('multiESHost', '127.0.0.1');
  if (!/^(127\.\d+\.\d+\.\d+|::1|localhost)$/.test(multiESHost)) {
    console.log(`WARNING - multies is listening on ${multiESHost}, not localhost${multiESBasicAuthHmac ? '' : ', and multiESBasicAuth is not set, so anything that can reach it can read and change every cluster'}`);
  }
  ArkimeUtil.createHttpServer(app, multiESHost, Config.get('multiESPort', 8200));
}

premain();
