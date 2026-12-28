/******************************************************************************/
/* Copyright Yahoo Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

const Integration = require('../../integration.js');
const ArkimeConfig = require('../../../common/arkimeConfig');
const ArkimeUtil = require('../../../common/arkimeUtil');
const ArkimeDb = require('../../../common/arkimeDb');
const { Client } = require('@elastic/elasticsearch');

class ArkimeIntegration extends Integration {
  name;
  section;
  icon = '../assets/Arkime_Logo_Mark_FullGradient.png';
  itypes = {
    domain: 'fetchDomain',
    email: 'fetchEmail',
    hash: 'fetchHash',
    ip: 'fetchIp'
  };

  settings = {
    disabled: {
      help: 'Disable integration for all queries',
      type: 'boolean'
    }
  };

  card = {
    fields: [{
      label: 'Protocols',
      field: 'protocols',
      type: 'table',
      fields: [
        {
          label: 'Protocol',
          field: 'key'
        },
        {
          label: 'Count',
          field: 'doc_count'
        }
      ]
    }, {
      label: 'Sessions',
      field: 'hits',
      type: 'table',
      fields: [
        {
          label: 'Source IP',
          field: 'source.ip',
          pivot: true,
          options: {
            srcip: {
              field: {
                path: ['source', 'ip']
              },
              name: 'Arkime Src IP Query',
              href: '%{arkimeUrl}/sessions?expression=ip.src==%{value}'
            },
            id: {
              field: {
                path: ['id']
              },
              name: 'Arkime Session',
              href: '%{arkimeUrl}/sessions?expression=id==%{value}'
            },
            copy: 'Copy',
            pivot: 'Pivot'
          }
        },
        {
          label: 'Source Port',
          field: 'source.port'
        },
        {
          label: 'Destination IP',
          field: 'destination.ip',
          pivot: true,
          options: {
            dstip: {
              field: {
                path: ['destination', 'ip']
              },
              name: 'Arkime Dst IP Query',
              href: '%{arkimeUrl}/sessions?expression=ip.dst==%{value}'
            },
            id: {
              field: {
                path: ['id']
              },
              name: 'Arkime Session',
              href: '%{arkimeUrl}/sessions?expression=id==%{value}'
            },
            copy: 'Copy',
            pivot: 'Pivot'
          }
        },
        {
          label: 'Destination Port',
          field: 'destination.port'
        }
      ]
    }]
  };

  // ----------------------------------------------------------------------------

  #prefix;
  #client;
  #sessionsDb; // the sessions when they aren't in OpenSearch/Elasticsearch, instead of #client
  #arkimeUrl;
  #searchDays;
  #maxResults;

  // ----------------------------------------------------------------------------
  constructor (section) {
    super();

    this.section = section;
    this.name = ArkimeConfig.getFull(section, 'name', section);
    this.icon = ArkimeConfig.getFull(section, 'icon', this.icon);
    this.#prefix = ArkimeUtil.formatPrefix(ArkimeConfig.getFull(section, 'prefix'));
    this.#searchDays = parseInt(ArkimeConfig.getFull(section, 'searchDays', -1), 10);
    this.#maxResults = ArkimeConfig.getFull(section, 'maxResults', 20);
    this.#arkimeUrl = ArkimeConfig.getFull(section, 'arkimeUrl', 'http://localhost:8005');
    if (this.#arkimeUrl.endsWith('/')) {
      this.#arkimeUrl = this.#arkimeUrl.slice(0, -1);
    }

    const time = this.#searchDays === -1 ? 'ALL' : `${this.#searchDays} days`;
    this.card.title = `${this.name} | Searching ${time} | Displaying ${this.#maxResults} results`;
    // replace href with correct arkime url and add date to query
    this.card.fields.forEach((field) => {
      if (!field.fields) { return; }
      field.fields.forEach((subfield) => {
        if (!subfield.options) { return; }
        for (const option in subfield.options) {
          if (subfield.options[option].href) {
            subfield.options[option].href = subfield.options[option].href.replace('%{arkimeUrl}', this.#arkimeUrl);
            subfield.options[option].href += `&date=${this.#searchDays === -1 ? -1 : this.#searchDays * 24}`;
          }
        }
      });
    });
    this.card.searchUrls = [{
      url: `${this.#arkimeUrl}/sessions?expression=ip==%{query}`,
      itypes: ['ip'],
      name: `Search ${this.name} for IP: %{query}`
    }, {
      url: `${this.#arkimeUrl}/sessions?expression=host==%{query}`,
      itypes: ['domain'],
      name: `Search ${this.name} for Host: %{query}`
    }, {
      url: `${this.#arkimeUrl}/sessions?expression=http.uri==%{query}`,
      itypes: ['url'],
      name: `Search ${this.name} for URL: %{query}`
    }, {
      url: `${this.#arkimeUrl}/sessions?expression=cert.hash==%{query}`,
      itypes: ['hash'],
      name: `Search ${this.name} for Cert Hash: %{query}`
    }, {
      url: `${this.#arkimeUrl}/sessions?expression=http.md5==%{query}`,
      itypes: ['hash'],
      name: `Search ${this.name} for HTTP MD5 %{query}`
    }, {
      url: `${this.#arkimeUrl}/sessions?expression=email==%{query}`,
      itypes: ['email'],
      name: `Search ${this.name} for Email: %{query}`
    }];

    // like the viewer, sessionsDbUrl or else elasticsearch
    const sessionsDbUrls = ArkimeConfig.getFullArray(section, 'sessionsDbUrl', undefined, ',')?.map(u => ArkimeConfig.esUrl(u));
    if (sessionsDbUrls?.length && !ArkimeConfig.isEsUrl(sessionsDbUrls[0])) {
      try {
        this.#sessionsDb = ArkimeDb.openSessions(sessionsDbUrls[0], { section, prefix: this.#prefix, tlsOptions: this.tlsOptions(sessionsDbUrls[0]) });
      } catch (err) {
        console.log(section, 'ERROR - opening the sessions db', err.message);
        return;
      }
      Integration.register(this);
      return;
    }

    const elasticsearch = sessionsDbUrls?.length ? sessionsDbUrls : ArkimeConfig.getFullArray(section, 'elasticsearch', 'http://localhost:9200');
    const elasticsearchAPIKey = ArkimeConfig.getFull(section, 'elasticsearchAPIKey');
    let elasticsearchBasicAuth = ArkimeConfig.getFull(section, 'elasticsearchBasicAuth');

    const options = {
      node: elasticsearch,
      requestTimeout: 300000,
      maxRetries: 2,
      // insecure, caTrustFile and the clientKey/clientCert (mTLS) settings
      ssl: this.tlsOptions(elasticsearch)
    };

    if (elasticsearchAPIKey) {
      options.auth = {
        apiKey: elasticsearchAPIKey
      };
    } else if (elasticsearchBasicAuth) {
      if (!elasticsearchBasicAuth.includes(':')) {
        elasticsearchBasicAuth = Buffer.from(elasticsearchBasicAuth, 'base64').toString();
      }
      elasticsearchBasicAuth = ArkimeUtil.splitRemain(elasticsearchBasicAuth, ':', 1);
      options.auth = {
        username: elasticsearchBasicAuth[0],
        password: elasticsearchBasicAuth[1]
      };
    }

    try {
      this.#client = new Client(options);
    } catch (err) {
      // Not err or the options, they have the credentials
      console.log(section, 'ERROR - creating Elasticsearch client for new Arkime integration', err.message);
      return;
    }

    Integration.register(this);
  }

  // ----------------------------------------------------------------------------
  // Every sessions db takes an OpenSearch/Elasticsearch query and answers like it
  async #search (query) {
    const index = `${this.#prefix}sessions3-*`;
    if (this.#sessionsDb) { return this.#sessionsDb.searchSessions(index, query); }
    const { body } = await this.#client.search({ index, body: query, rest_total_hits_as_int: true });
    return body;
  }

  // ----------------------------------------------------------------------------
  async doFetch (user, item, fields) {
    const query = {
      query: {
        bool: {
          must: [
            { range: { lastPacket: { gte: new Date() - (this.#searchDays * 24 * 60 * 60 * 1000) } } },
            { bool: { should: fields.map(field => { return { term: { [field]: item } }; }) } }
          ]
        }
      },
      aggregations: {
        protocols: { terms: { field: 'protocol' } }
      },
      sort: { lastPacket: { order: 'desc' } },
      size: this.#maxResults,
      _source: true
    };

    if (this.#searchDays === -1) {
      query.query.bool.must.shift();
    }

    const results = await this.#search(query);

    if (results.hits.hits.length === 0) {
      return Integration.NoResult;
    }

    return {
      protocols: results.aggregations.protocols.buckets,
      hits: results.hits.hits.map(i => ({ ...i._source, id: i._id })),
      _cont3xt: {
        count: results.hits.total
      }
    };
  }

  // ----------------------------------------------------------------------------
  async fetchDomain (user, item) {
    return this.doFetch(user, item, [
      'dhcp.host',
      'dns.host',
      'dns.mailserverHost',
      'dns.nameserverHost',
      'http.host',
      'quic.host',
      'smb.host',
      'socks.host',
      'oracle.host'
    ]);
  }

  // ----------------------------------------------------------------------------
  async fetchEmail (user, item) {
    return this.doFetch(user, item, [
      'email.dst',
      'email.src'
    ]);
  }

  // ----------------------------------------------------------------------------
  async fetchHash (user, item) {
    return this.doFetch(user, item, [
      'http.md5',
      'email.md5',
      'http.sha256',
      'email.sha256'
    ]);
  }

  // ----------------------------------------------------------------------------
  async fetchIp (user, item) {
    return this.doFetch(user, item, [
      'dns.ip',
      'dns.https.ip',
      'dns.mailserverIp',
      'dns.nameserverIp',
      'destination.ip',
      'socks.ip',
      'source.ip',
      'http.xffIp',
      'dstOuterIp',
      'srcOuterIp',
      'radius.endpointIp',
      'radius.framedIp'
    ]);
  }
}

// ----------------------------------------------------------------------------
const sections = ArkimeConfig.getSections().filter((e) => { return e.match(/^arkime:/); });
sections.forEach((section) => {

  new ArkimeIntegration(section);
});
