/******************************************************************************/
/*
 *
 * Copyright 2012-2016 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const WISESource = require('./wiseSource.js');
const SimpleSource = require('./simpleSource.js');
const axios = require('axios');
const RE2 = require('re2');
const ArkimeUtil = require('../common/arkimeUtil');

class URLSource extends SimpleSource {
// ----------------------------------------------------------------------------
  constructor (api, section) {
    super(api, section, { reload: true, tlsSettings: true });
    this.url = api.getConfig(section, 'url');
    this.urlScrapeRedirect = api.getConfig(section, 'urlScrapeRedirect');
    if (this.urlScrapeRedirect) {
      // Use RE2 to avoid catastrophic backtracking (ReDoS) when matching the
      // admin-supplied pattern against full HTTP response bodies. Fall back to
      // native RegExp if the pattern uses features RE2 doesn't support
      // (e.g. backreferences or lookaround).
      try {
        this.urlScrapeRedirect = new RE2(this.urlScrapeRedirect);
      } catch (e) {
        console.log(this.section, '- WARNING urlScrapeRedirect could not be compiled with RE2, falling back to RegExp which is vulnerable to ReDoS:', e.message);
        this.urlScrapeRedirect = new RegExp(this.urlScrapeRedirect);
      }
    }
    this.urlScrapePrefix = api.getConfig(section, 'urlScrapePrefix', '');
    this.urlScrapeSuffix = api.getConfig(section, 'urlScrapeSuffix', '');
    this.headers = {};
    const headers = api.getConfig(section, 'headers');

    if (this.url === undefined) {
      console.log(this.section, '- ERROR not loading since no url specified in config file');
      return;
    }

    if (headers) {
      headers.split(';').forEach((header) => {
        const parts = header.split(':').map(item => item.trim());
        if (parts.length === 2) {
          this.headers[parts[0]] = parts[1];
        }
      });
    }
  }

  // ----------------------------------------------------------------------------
  simpleSourceLoad (cb) {
    if (!this.url || this.tlsOptions === undefined) { // no url or bad TLS settings, both logged at startup
      return;
    }

    axios.get(this.url, { headers: this.headers, ...this.axiosTls, transformResponse: x => x })
      .then((response) => {
        // The query can have an api key
        console.log(ArkimeUtil.redactUrls(this.url).replace(/\?.*/, '?' + ArkimeUtil.REDACTED), response.status);
        if (response.status !== 200) {
          return cb(response.status);
        }
        if (this.urlScrapeRedirect) {
          const match = response.data.match(this.urlScrapeRedirect);
          if (!match) {
            return cb('URL Scrape not found');
          }

          const url = `${this.urlScrapePrefix}${match[0]}${this.urlScrapeSuffix}`;
          // the section's caTrustFile and client cert are for the configured url, a
          // scraped url on another host gets the default agent and system CAs, and
          // the headers, which can hold an Authorization, only go to the configured url
          let sameOrigin;
          try {
            sameOrigin = new URL(url).origin === new URL(this.url).origin;
          } catch (err) {
            return cb(`URL Scrape found a bad url: ${err.message}`);
          }
          axios.get(url, { headers: sameOrigin ? this.headers : {}, ...(sameOrigin ? this.axiosTls : {}), transformResponse: x => x })
            .then((subResponse) => {
              return cb(null, subResponse.data);
            }).catch((subError) => {
              return cb(subError);
            });
        } else {
          return cb(null, response.data);
        }
      }).catch((error) => {
        return cb(error);
      });
  }
}

// ----------------------------------------------------------------------------
exports.initSource = function (api) {
  api.addSourceConfigDef('url', {
    singleton: false,
    name: 'url',
    description: 'Use a web url to load data into wise. The url can be periodically reloaded.',
    link: 'https://arkime.com/wise#url',
    cacheable: false,
    displayable: true,
    fields: [
      { name: 'type', required: true, help: 'The wise query type this source supports' },
      { name: 'tags', required: false, help: 'Comma separated list of tags to set for matches', regex: '^[-a-z0-9,]+' },
      { name: 'format', required: false, help: 'The format data is in: csv (default), tagger, jsonl, or json', regex: '^(csv|tagger|jsonl|json)$' },
      { name: 'column', required: false, help: 'The numerical column number to use as the key', regex: '^[0-9]*$', ifField: 'format', ifValue: 'csv' },
      { name: 'arrayPath', required: false, help: "The path of where to find the array, if the json result isn't an array", ifField: 'format', ifValue: ['jsonl', 'json'] },
      { name: 'keyPath', required: true, help: 'The path of what field to use as the key', ifField: 'format', ifValue: ['jsonl', 'json'] },
      { name: 'url', kind: 'url', required: true, help: 'The URL to load' },
      { name: 'urlScrapeRedirect', kind: 'urlPart', required: false, help: 'If set this is a regex to match against the results of URL to find the url with the real data' },
      { name: 'urlScrapePrefix', kind: 'urlPart', required: false, help: 'If set, prefix the results of urlScrapeRedirect with this value' },
      { name: 'urlScrapeSuffix', kind: 'urlPart', required: false, help: 'If set, add this value as the suffix to the results of urlScrapeRedirect' },
      { name: 'reload', required: false, help: 'How often in minutes to refresh the file, or -1 (default) to never refresh it' },
      { name: 'headers', required: false, multiline: ';', password: true, help: 'List of headers to send in the URL request, hidden on the config page since they often hold API keys' },
      ...WISESource.tlsConfigFields
    ]
  });

  const sections = api.getConfigSections().filter((e) => { return e.match(/^url:/); });
  sections.forEach((section) => {
    return new URLSource(api, section);
  });
};
// ----------------------------------------------------------------------------
