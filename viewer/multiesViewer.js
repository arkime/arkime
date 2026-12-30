/******************************************************************************/
/* multiesViewer.js -- A multiESNodes cluster multies reaches through its viewer's
 *                     /api/multies endpoint (apiMulties.js) instead of its dbs
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */

'use strict';

const http = require('http');
const https = require('https');
const Auth = require('../common/auth');
const ArkimeUtil = require('../common/arkimeUtil');

const PING_TIMEOUT = 3000;

/**
 * The sessions calls are the ones multies makes on a sessions backend (see ArkimeDb.registerSessions), clusterDb answers
 * for MultiesClusterDb.answer. Index names are MULTIPREFIX_ ones both ways, the viewer knows its own prefixes.
 * @ignore
 */
class MultiesViewer {
  // Who multies' tokens are from. No user can have a colon in their userId, so a token a viewer makes for one of its
  // users is never good for the endpoint, whatever path it was made for
  static USER = 'multies:';

  // One index or pattern of sessions, never another index of the same OpenSearch/Elasticsearch
  static INDEX_RE = /^(partial-)?MULTIPREFIX_(sessions3[\w*-]*)$/;

  #clusterName;
  #base;
  #secret;
  #agent;
  #timeout;

  constructor ({ clusterName, url, secret, httpAgent, httpsAgent, timeout }) {
    this.#clusterName = clusterName;
    this.#base = new URL(ArkimeUtil.removeTrailingSlashes(url));
    if (!/^https?:$/.test(this.#base.protocol)) { throw new Error('the viewer url must be http or https'); }
    this.#secret = secret;
    this.#agent = this.#base.protocol === 'https:' ? httpsAgent : httpAgent;
    this.#timeout = timeout;
  }

  #call (op, body = {}, timeout = this.#timeout) {
    const path = `${ArkimeUtil.removeTrailingSlashes(this.#base.pathname)}/api/multies/${op}`;
    const data = Buffer.from(JSON.stringify(body));
    const options = {
      method: 'POST',
      agent: this.#agent,
      headers: { 'content-type': 'application/json', 'content-length': data.length }
    };
    Auth.addS2SAuth(options, { userId: MultiesViewer.USER }, this.#clusterName, path, this.#secret, data);

    return new Promise((resolve, reject) => {
      const client = this.#base.protocol === 'https:' ? https : http;
      const req = client.request(new URL(path, this.#base), options, (res) => {
        const chunks = [];
        res.on('data', chunk => chunks.push(chunk));
        res.on('error', reject);
        res.on('end', () => {
          const text = Buffer.concat(chunks).toString('utf8');
          let result;
          try {
            result = JSON.parse(text);
          } catch (e) {
            return reject(new Error(`the viewer answered ${res.statusCode}, not json: ${text.slice(0, 100)}`));
          }
          if (res.statusCode !== 200) {
            return reject(Object.assign(new Error(`the viewer answered ${res.statusCode}: ${result?.error ?? result?.text ?? ''}`), { statusCode: res.statusCode }));
          }
          resolve(result);
        });
      });
      // One that never answers would otherwise hold the request, and an agent socket, forever
      req.setTimeout(timeout, () => req.destroy(new Error('the viewer did not answer in time')));
      req.on('error', reject);
      req.end(data);
    });
  }

  async ping () { return this.#call('ping', {}, PING_TIMEOUT); }

  // The indices of a list its viewer answers for, not the multi viewer's queryExtraIndices
  static #sessionsOnly (index) { return index.split(',').filter(item => MultiesViewer.INDEX_RE.test(item)).join(','); }

  async searchSessions (index, query) {
    index = MultiesViewer.#sessionsOnly(index);
    return index ? this.#call('sessions/search', { index, query }) : { hits: { total: 0, hits: [] } };
  }

  async numberOfDocuments (index) {
    index = MultiesViewer.#sessionsOnly(index);
    return index ? this.#call('sessions/count', { index }) : { count: 0 };
  }

  async getSession (id) { return (await this.#call('sessions/get', { id })).hit; }
  async updateSession (index, id, doc) { return this.#call('sessions/update', { index, id, doc }); }

  async listIndices (index) {
    index = MultiesViewer.#sessionsOnly(index);
    return index ? (await this.#call('sessions/indices', { index })).indices ?? [] : [];
  }

  async clusterDb (collection, op, id, query, body) { return this.#call(`cluster/${op}`, { collection, id, query, body }); }
}

module.exports = MultiesViewer;
