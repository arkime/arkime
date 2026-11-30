/******************************************************************************/
/* Copyright Yahoo Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
const ArkimeUtil = require('../../../common/arkimeUtil');
const ArkimeConfig = require('../../../common/arkimeConfig');
const Integration = require('../../integration.js');
const axios = require('axios');

class ThreatstreamIntegration extends Integration {
  name = 'Threatstream';
  icon = 'integrations/threatstream/icon.png';
  order = 15000;
  itypes = {
    domain: 'fetch',
    ip: 'fetch',
    email: 'fetch',
    url: 'fetch',
    hash: 'fetch'
  };

  card = {
    title: 'Threatstream for %{query}',
    searchUrls: [{
      url: 'https://ui.threatstream.com/detail/domain/%{query}',
      itypes: ['domain'],
      name: 'Search Threatstream for %{query}'
    }, {
      url: 'https://ui.threatstream.com/detail/ip/%{query}',
      itypes: ['ip'],
      name: 'Search Threatstream for %{query}'
    }, {
      url: 'https://ui.threatstream.com/detail/hash/%{query}',
      itypes: ['hash'],
      name: 'Search Threatstream for %{query}'
    }],
    fields: [
      {
        label: 'Tags',
        field: 'objects',
        fieldRoot: 'tags',
        type: 'array',
        postProcess: [
          'flatten',
          { mapTo: 'name' },
          'removeNullish'
        ]
      },
      {
        label: 'Objects',
        field: 'objects',
        type: 'table',
        fields: [
          'status',
          'tlp',
          'itype',
          'value',
          'source',
          'confidence',
          'import_session_id',
          {
            label: 'tags',
            field: 'tags',
            type: 'array',
            fieldRoot: 'name'
          },
          {
            label: 'created_ts',
            type: 'date'
          }
        ]
      }
    ]
  };

  tidbits = {
    order: 1000,
    fields: [
      {
        field: 'objects',
        fieldRoot: 'tags',
        type: 'array',
        postProcess: [
          'flatten',
          { mapTo: 'name' },
          'removeNullish',
          {
            filterOut: {
              matchAnyRegex: { // filter out using regexes created from Threatstream 'hide tags' setting
                setting: 'hide tags',
                postProcess: [
                  { split: ',' },
                  { map: ['trim', 'wildcardRegex'] }
                ]
              }
            }
          }
        ],
        display: 'dangerGroup',
        tooltip: 'tags'
      }
    ]
  };

  homePage = 'https://www.anomali.com/products/threatstream';
  settings = {
    disabled: {
      help: 'Disable integration for all queries',
      type: 'boolean'
    },
    'hide tags': {
      help: 'Will not display tags that match these filters to the indicator result tree. Write comma-separated with wildcard notation: (EXACT, START*, *MIDDLE*, *END, START*END, etc.)',
      uiSetting: true
    },
    host: {
      help: 'The threatstream host to send queries. Only set if you have an on-premise deployment the admin allows.',
      allowList: 'allowedHosts',
      configDefault: 'api.threatstream.com'
    },
    user: {
      help: 'Your threatstream api user',
      required: true
    },
    key: {
      help: 'Your threatstream api key',
      password: true,
      required: true
    }
  };

  constructor () {
    super();

    Integration.register(this);
  }

  async fetch (user, query) {
    try {
      const tuser = this.getUserConfig(user, 'user');
      const tkey = this.getUserConfig(user, 'key');
      if (!tkey || !tuser) {
        return undefined;
      }

      // Only honor a per-user host override when the credentials are also
      // per-user, so global credentials never go to a user-chosen host
      const configHost = ArkimeConfig.getFull(this.configName ?? this.section ?? this.name, 'host', 'api.threatstream.com');
      let host = configHost;
      if (this.hasUserConfig(user, 'user') && this.hasUserConfig(user, 'key')) {
        const userHost = this.allowedUserConfig(user, 'host');
        if (userHost === false) {
          console.log("userId: '%s' threatstream host not in allowedHosts", user.userId);
          return undefined;
        }
        host = userHost ?? host;
      }

      // https://www.oreilly.com/library/view/regular-expressions-cookbook/9781449327453/ch08s15.html + uppercase
      if (!host.match(/^([a-zA-Z0-9]+(-[a-zA-Z0-9]+)*\.)+[a-zA-Z]{2,}$/)) {
        console.log("userId: '%s' bad threatstream hostname: '%s'", user.userId, ArkimeUtil.sanitizeStr(host));
        return undefined;
      }
      const result = await axios.get(`https://${host}/api/v2/intelligence`, {
        params: {
          value__exact: query
        },
        headers: {
          Authorization: `apikey ${tuser}:${tkey}`,
          'User-Agent': this.userAgent()
        },
        timeout: 30 * 1000,
        maxContentLength: 10 * 1024 * 1024,
        ...(host !== configHost ? this.allowedRedirects('host') : {})
      });

      if (result.data.meta.total_count === 0) { return Integration.NoResult; }
      result.data._cont3xt = {
        severity: 'high',
        count: result.data.meta.total_count
      };

      return result.data;
    } catch (err) {
      if (Integration.debug <= 1 && err?.response?.status === 404) { return null; }
      this.logError(query, err);
      return null;
    }
  }
}

new ThreatstreamIntegration();
