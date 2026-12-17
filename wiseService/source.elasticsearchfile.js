/******************************************************************************/
/*
 *
 * Copyright 2012-2016 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const ArkimeUtil = require('../common/arkimeUtil');
const WISESource = require('./wiseSource.js');
const SimpleSource = require('./simpleSource.js');
const axios = require('axios');

class ElasticsearchFileSource extends SimpleSource {
  // ----------------------------------------------------------------------------
  constructor (api, section) {
    super(api, section, { reload: true, formatSetting: 'json', tlsSettings: true });
    this.url = api.getConfig(section, 'url');
  }

  // ----------------------------------------------------------------------------
  simpleSourceLoad (cb) {
    if (this.arrayPath === undefined || this.arrayPath === '') {
      return cb('no arrayPath specified in config file');
    }
    if (this.keyPath === undefined || this.keyPath === 0 || this.keyPath === '') {
      return cb('no keyPath specified in config file');
    }

    return this.getSourceRaw(cb);
  }

  // ----------------------------------------------------------------------------
  getSourceRaw (cb) {
    if (this.url === undefined) {
      return cb('no url specified in config file');
    }
    if (this.tlsOptions === undefined) {
      return cb('bad TLS settings, see the startup log');
    }

    const info = ArkimeUtil.createElasticsearchInfo(this.url);

    axios.get(info.url, { validateStatus: (code) => { return code < 500; }, auth: info.auth, ...this.axiosTls })
      .then((response) => {
        if (response.status === 404 || response?.data?._source === undefined) {
          return cb(null, '{}');
        }

        return cb(null, JSON.stringify(response.data._source, null, 2));
      }).catch((err) => {
        // just the message, the AxiosError has the auth and the agent's client key in it
        return cb(err.message);
      });
  }

  // ----------------------------------------------------------------------------
  putSourceRaw (file, cb) {
    if (this.url === undefined) {
      return cb('no url specified in config file');
    }
    if (this.tlsOptions === undefined) {
      return cb('bad TLS settings, see the startup log');
    }

    const info = ArkimeUtil.createElasticsearchInfo(this.url);

    axios.post(info.url, file, { headers: { 'Content-Type': 'application/json' }, auth: info.auth, ...this.axiosTls })
      .then((response) => {
        this.load();
        return cb();
      }).catch((err) => {
        return cb(err.message);
      });
  }
}

// ----------------------------------------------------------------------------
exports.initSource = function (api) {
  api.addSourceConfigDef('elasticsearchfile', {
    singleton: false,
    name: 'elasticsearchfile',
    description: 'Like the url source, use a single elasticsearch document as the file. The document can be periodically reloaded.',
    cacheable: false,
    editable: true,
    displayable: true,
    fields: [
      { name: 'url', kind: 'url', password: true, required: false, help: 'Format is http[s]://[user:password@]host:port/<index>/_doc/<document>' },
      { name: 'type', required: true, help: 'The wise query type this source supports' },
      { name: 'tags', required: false, help: 'Comma separated list of tags to set for matches', regex: '^[-a-z0-9,]+' },
      { name: 'arrayPath', required: true, help: 'The path of where to find the array' },
      { name: 'keyPath', required: true, help: 'The path of what field to use as the key inside each item' },
      { name: 'reload', required: false, help: 'How often in minutes to refresh the file, or -1 (default) to never refresh it' },
      ...WISESource.tlsConfigFields
    ]
  });

  const sections = api.getConfigSections().filter((e) => { return e.match(/^elasticsearchfile:/); });
  sections.forEach((section) => {
    return new ElasticsearchFileSource(api, section);
  });
};
// ----------------------------------------------------------------------------
