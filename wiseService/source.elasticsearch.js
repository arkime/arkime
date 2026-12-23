/******************************************************************************/
/*
 *
 * Copyright 2012-2016 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const ArkimeUtil = require('../common/arkimeUtil');
const ArkimeConfig = require('../common/arkimeConfig');
const ArkimeDb = require('../common/arkimeDb');
const WISESource = require('./wiseSource.js');
const { Client } = require('@elastic/elasticsearch');

class ElasticsearchSource extends WISESource {
  // ----------------------------------------------------------------------------
  constructor (api, section) {
    // Arkime sessions, wherever they are, or else any OpenSearch/Elasticsearch index
    const sessionsDbUrl = api.getConfig(section, 'sessionsDbUrl') || undefined;
    super(api, section, { typeSetting: true, tagsSetting: true, tlsSettings: sessionsDbUrl ? 'sessionsDbUrl' : 'elasticsearch' });

    const prefix = ArkimeUtil.formatPrefix(api.getConfig(section, 'prefix'));
    this.esIndex = api.getConfig(section, 'esIndex', sessionsDbUrl && `${prefix}sessions3-*`);
    this.esTimestampField = api.getConfig(section, 'esTimestampField', sessionsDbUrl && 'lastPacket');
    this.esQueryField = api.getConfig(section, 'esQueryField');
    // no default so the required-check below can actually fire
    this.esResultField = api.getConfig(section, 'esResultField');
    this.esMaxTimeMS = api.getConfig(section, 'esMaxTimeMS', 60 * 60 * 1000);
    this.elasticsearch = sessionsDbUrl ?? api.getConfig(section, 'elasticsearch');

    let missing = false;
    ['esIndex', 'esTimestampField', 'esQueryField', 'esResultField', 'elasticsearch'].forEach((item) => {
      if (this[item] === undefined) {
        console.log(this.section, `- ERROR not loading since no ${item === 'elasticsearch' ? 'elasticsearch or sessionsDbUrl' : item} specified in config file`);
        missing = true;
      }
    });
    if (missing) { return; }

    if (this.tlsOptions === undefined) { return; } // bad TLS settings, already logged

    this[this.api.funcName(this.type)] = this.sendResult;

    try {
      // undefined for OpenSearch/Elasticsearch, which the client below searches
      this.sessionsDb = sessionsDbUrl && ArkimeDb.openSessions(sessionsDbUrl, { section, prefix, tlsOptions: this.tlsOptions });
    } catch (err) {
      console.log(this.section, 'ERROR - opening the sessions db', err.message);
      return;
    }

    if (!this.sessionsDb && !this.createClient()) { return; }

    api.addSource(section, this, [this.type]);

    this.sourceFields = [this.esResultField];
    for (const k in this.shortcuts) {
      if (this.sourceFields.indexOf(k) === -1) {
        this.sourceFields.push(k);
      }
    }
  }

  // ----------------------------------------------------------------------------
  createClient () {
    try {
      const info = ArkimeUtil.createElasticsearchInfo(this.elasticsearch);

      this.client = new Client({
        node: info.url,
        auth: info.auth,
        requestTimeout: 300000,
        maxRetries: 2,
        ssl: this.tlsOptions
      });
      return true;
    } catch (err) {
      console.log(this.section, 'ERROR - creating Elasticsearch client for new Elasticsearch source', err.message);
      return false;
    }
  }

  // ----------------------------------------------------------------------------
  // Every sessions db takes an OpenSearch/Elasticsearch query and answers like it
  async search (query) {
    if (this.sessionsDb) { return this.sessionsDb.searchSessions(this.esIndex, query); }
    return (await this.client.search({ index: this.esIndex, body: query })).body;
  }

  // ----------------------------------------------------------------------------
  sendResult (key, cb) {
    const query = {
      query: {
        bool: {
          filter: [
            { range: { } },
            { exists: { field: this.esResultField } },
            { term: { } }
          ]
        }
      },
      sort: {},
      size: 1,
      _source: this.sourceFields // ALW: Need to change to docs_values for ES 5
    };

    query.query.bool.filter[0].range[this.esTimestampField] = { gte: new Date() - this.esMaxTimeMS };
    query.query.bool.filter[2].term[this.esQueryField] = key;
    query.sort[this.esTimestampField] = { order: 'desc' };

    // TODO: Should be option to do search vs get
    // TODO: Should be an option to add more than most recent

    this.search(query).then((result) => {
      // the query only matches documents with esResultField
      const json = result.hits?.hits?.[0]?._source;
      if (!json) { return undefined; }
      return WISESource.combineResults([WISESource.encodeResult.apply(null, this.parseJSONElement(json)), this.tagsResult]);
    }).catch((err) => {
      if (ArkimeConfig.debug > 0) { console.log(this.section, '- ERROR searching', err.message); }
      return undefined;
    }).then((newresult) => cb(null, newresult));
  }
}

// ----------------------------------------------------------------------------
exports.initSource = function (api) {
  api.addSourceConfigDef('elasticsearch', {
    singleton: false,
    name: 'elasticsearch',
    description: 'Link to the elasticsearch data or Arkime sessions',
    link: 'https://arkime.com/wise#elasticsearch',
    fields: [
      { name: 'type', required: true, help: 'The wise type of this source' },
      { name: 'tags', required: true, help: 'The tags to set on matches' },
      { name: 'esQueryField', required: true, help: 'The elasticsearch field in each document that is being queried' },
      { name: 'elasticsearch', kind: 'url', required: false, help: 'Elasticsearch base url, required without a sessionsDbUrl' },
      { name: 'sessionsDbUrl', kind: 'url', required: false, help: 'Look at Arkime sessions, use the same value as the viewer: an OpenSearch/Elasticsearch url, arkstore:///dir or clickhouse://. Used instead of elasticsearch' },
      { name: 'prefix', required: false, help: 'The prefix of the sessions in sessionsDbUrl (default: arkime_)' },
      { name: 'clickhouseUser', required: false, help: 'The user for a clickhouse:// sessionsDbUrl without one in it' },
      { name: 'clickhousePassword', required: false, password: true, help: 'The password for a clickhouse:// sessionsDbUrl without one in it' },
      { name: 'esIndex', required: false, help: 'The index pattern to look at, required without a sessionsDbUrl (default with one: its sessions3-*)' },
      { name: 'esTimestampField', required: false, help: 'The field to use in queries that has the timestamp in ms, required without a sessionsDbUrl (default with one: lastPacket)' },
      { name: 'esMaxTimeMS', required: false, help: 'Maximum age in ms; only documents whose timestamp is newer than now minus this are matched (default: 1hr)' },
      { name: 'esResultField', required: true, help: 'Field that is required to be in the result' },
      ...WISESource.tlsConfigFields
    ]
  });

  const sections = api.getConfigSections().filter((e) => { return e.match(/^elasticsearch:/); });
  sections.forEach((section) => {
    return new ElasticsearchSource(api, section);
  });
};
