/******************************************************************************/
/* multiesNode.js -- One multiESNodes entry, a cluster multies reaches
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */

'use strict';

const ArkimeConfig = require('../common/arkimeConfig');
const ArkimeUtil = require('../common/arkimeUtil');
const DbClusterImpl = require('./db.cluster.js');

const MULTI_CLUSTER_RE = new RegExp(`MULTIPREFIX_(?=(${DbClusterImpl.INDEX_NAMES.join('|')})(?![a-z]))`, 'g');

// What a type:viewer entry can't have, its viewer has its own
const NOT_FOR_VIEWERS = ['sessionsDbUrl', 'dbUrl', 'prefix', 'dbPrefix', 'sessionsDbPrefix', 'elasticsearchAPIKey', 'elasticsearchBasicAuth'];

// The node name of a portal:// url
const PORTAL_URL_RE = /^portal:/i;
const PORTAL_RE = /^portal:\/\/([a-zA-Z0-9._-]+)\/?$/i;

const escRe = str => str.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');

/**
 * The entry is parsed here and nowhere else, everything it says is a property. multies.js sets the connections.
 * @ignore
 */
class MultiesNode {
  /** The cluster's name, undefined when the entry has none */
  name;
  /** The entry with url credentials, the ES api key or basic auth and the serverSecret hidden, safe to log */
  safe;
  /** The url that starts the entry */
  url;
  /** A type:viewer entry, its url is its viewer's, which answers for all of its dbs, see multiesViewer.js */
  isViewer;
  /** portal://<node> only, the node whose viewer the multi viewer reaches over its packet portal, always a viewer */
  portal;
  /** type:viewer only, the entry's serverSecret and the first element it has that it can't */
  serverSecret;
  notForViewer;

  /** The sessions db: sessionsDbUrl else dbUrl else the entry's url */
  sessionsUrl;
  /** The OpenSearch/Elasticsearch for everything only one can answer: the sessions db when it is one, else dbUrl, else url */
  esUrl;
  /** Is there an OpenSearch/Elasticsearch, not when both the sessions and the cluster db are elsewhere */
  hasEs;
  /** dbUrl when the cluster db isn't in esUrl, and that as the url to it when it is another OpenSearch/Elasticsearch */
  clusterDbUrl;
  clusterEsUrl;

  /** The prefix element or the default one */
  prefix;
  sessionsPrefix;
  clusterPrefix;

  /** The OpenSearch/Elasticsearch credentials as the client's auth option and as an Authorization header */
  esAuth;
  authHeader;

  /** Did it answer the last ping */
  active = true;
  /** The esUrl client when hasEs */
  client;
  /** The sessions backend when the sessions aren't in OpenSearch/Elasticsearch */
  sessionsImpl;
  /** A separate cluster db: Postgres { conn }, OpenSearch/Elasticsearch { client } or a type:viewer cluster's { viewer } */
  clusterDb;

  #fromPrefix;

  constructor (entry) {
    const [url, ...elements] = entry.split(',');
    this.portal = url.trim().match(PORTAL_RE)?.[1];
    this.url = /^http/.test(url.trim()) || PORTAL_URL_RE.test(url.trim()) ? url.trim() : `http://${url.trim()}`;
    this.safe = MultiesNode.#safe(entry);

    // <key>:<value>, a value can have more colons. The first one of a key counts.
    const settings = new Map();
    for (const element of elements) {
      const [, key, value] = element.trim().match(/^([^:]*):(.*)$/s) ?? [];
      if (key !== undefined && !settings.has(key)) { settings.set(key, value); }
    }
    // These never have a colon, what follows one is left out
    const word = key => settings.get(key)?.split(':')[0].trim();

    this.name = word('name') || undefined;
    this.isViewer = PORTAL_URL_RE.test(this.url) || settings.get('type')?.trim() === 'viewer';
    if (this.isViewer) {
      this.serverSecret = settings.get('serverSecret');
      this.notForViewer = NOT_FOR_VIEWERS.find(key => settings.has(key));
    }

    this.#setUrls(settings.get('sessionsDbUrl'), settings.get('dbUrl'));
    // A viewer puts in its own
    this.prefix = this.isViewer ? 'MULTIPREFIX_' : ArkimeUtil.formatPrefix(word('prefix'));
    this.#setPrefixes(settings.get('sessionsDbUrl'), settings.get('sessionsDbPrefix'), settings.get('dbPrefix'));
    this.#setAuth(word('elasticsearchAPIKey'), settings.get('elasticsearchBasicAuth'));
  }

  static #safe (entry) {
    return entry.split(',').map((part, p) => {
      if (/^\s*(elasticsearchAPIKey|elasticsearchBasicAuth|serverSecret):/i.test(part)) { return part.replace(/:.*/, ':***'); }
      // A password can have an @ too, the last one ends it
      if (p === 0) { return part.replace(/^([a-z][a-z0-9+.-]*:\/\/)?[^/?#]*@/i, '$1***@'); }
      return part.replace(/:\/\/[^/?#]*@/, '://***@');
    }).join(',');
  }

  #setUrls (sessionsDbUrl, dbUrl) {
    const toEsUrl = url => ArkimeUtil.removeTrailingSlashes(ArkimeConfig.esUrl(url));
    this.sessionsUrl = sessionsDbUrl ?? dbUrl ?? this.url;
    const esUrl = [this.sessionsUrl, dbUrl].find(url => url && ArkimeConfig.isEsUrl(url));
    this.esUrl = esUrl ? toEsUrl(esUrl) : this.url;
    // An empty sessionsDbUrl is the entry's url, isEsUrl says yes to it
    this.hasEs = !this.isViewer && (!!esUrl || !dbUrl || ArkimeConfig.isEsUrl(this.sessionsUrl));

    if (!dbUrl) { return; }
    if (!ArkimeConfig.isEsUrl(dbUrl)) {
      this.clusterDbUrl = dbUrl;
    } else if (toEsUrl(dbUrl) !== this.esUrl) {
      this.clusterDbUrl = dbUrl;
      this.clusterEsUrl = toEsUrl(dbUrl);
    }
  }

  // sessionsDbPrefix, then prefix with a sessionsDbUrl or the cluster one without. dbPrefix, then prefix.
  #setPrefixes (sessionsDbUrl, sessionsDbPrefix, dbPrefix) {
    this.clusterPrefix = dbPrefix === undefined ? this.prefix : ArkimeUtil.formatPrefix(dbPrefix);
    this.sessionsPrefix = sessionsDbPrefix === undefined
      ? (sessionsDbUrl ? this.prefix : this.clusterPrefix)
      : ArkimeUtil.formatPrefix(sessionsDbPrefix);

    const cluster = escRe(this.clusterPrefix);
    const sessions = escRe(this.sessionsPrefix);
    this.#fromPrefix = [
      [new RegExp('(index":\\s*|[,{]|  )"' + cluster + '(stats|dstats|sequence|files|history|detections)', 'g'), '$1"MULTIPREFIX_$2'],
      [new RegExp('(index":\\s*)"' + cluster + '(fields_v[1-4][0-9]?)"', 'g'), '$1"MULTIPREFIX_$2"'],
      [new RegExp('(index":\\s*|[,{]|  )"' + sessions + '(sessions3|users)', 'g'), '$1"MULTIPREFIX_$2']
    ];
  }

  // The basic auth is user:password or that in base64
  #setAuth (apiKey, basicAuth) {
    if (apiKey) {
      this.esAuth = { apiKey };
      this.authHeader = `ApiKey ${apiKey}`;
    } else if (basicAuth) {
      if (!basicAuth.includes(':')) { basicAuth = Buffer.from(basicAuth, 'base64').toString(); }
      const [username, password] = ArkimeUtil.splitRemain(basicAuth, ':', 1);
      this.esAuth = { username, password };
      this.authHeader = `Basic ${Buffer.from(basicAuth).toString('base64')}`;
    }
  }

  /**
   * MULTIPREFIX_ to the cluster's prefix for that index
   */
  toPrefix (str) {
    return str.replace(MULTI_CLUSTER_RE, this.clusterPrefix).replace(/MULTIPREFIX_/g, this.sessionsPrefix);
  }

  /**
   * The cluster's prefixes in an ES response back to MULTIPREFIX_
   */
  fromPrefix (str) {
    for (const [re, to] of this.#fromPrefix) { str = str.replace(re, to); }
    return str;
  }
}

module.exports = MultiesNode;
