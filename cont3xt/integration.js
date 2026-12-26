/******************************************************************************/
/* integration.js  -- Integrations wrapper
 *
 * Copyright Yahoo Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const ArkimeUtil = require('../common/arkimeUtil');
const ArkimeConfig = require('../common/arkimeConfig');
const Auth = require('../common/auth');
const User = require('../common/user');
const path = require('path');
const fs = require('fs');
const extractDomain = require('extract-domain');
const ipaddr = require('ipaddr.js');
const Audit = require('./audit');
const RE2 = require('re2');
const { normalizeCardField } = require('./normalizeCardField.js');
// Note: need the trailing slash to get the userland module instead of node core punycode module (deprecated)
const punycode = require('punycode/');

const itypeStats = {};

// https://urlregex.com/
// eslint-disable-next-line no-useless-escape
const cont3xtUrlRegex = new RE2(/((([A-Za-z]{3,9}:(?:\/\/)?)(?:[\-;:&=\+\$,\w]+@)?[A-Za-z0-9\.\-]+|(?:www\.|[\-;:&=\+\$,\w]+@)[A-Za-z0-9\.\-]+)((?:\/[\+~%\/\.\w\-_]*)?\??(?:[\-\+=&;%@\.\w_]*)#?(?:[\.\!\/\\\w]*))?)/);

class Integration {
  static NoResult = Symbol('NoResult');

  static debug = ArkimeConfig.debug; // Used by integrations

  static #cache;
  static #searchTimeout;
  static #cont3xtStartTime = Date.now();
  // a Map so a request can't reach Object.prototype members (constructor,
  // __proto__, toString, ...) by asking for an integration with that name
  static #integrationsByName = new Map();
  // configName ?? name -> setting keys that don't change what is fetched, so results stay in the shared cache
  static #sharedCacheKeys = new Map();
  // configName ?? name -> every setting key a user can save
  static #settingKeys = new Map();
  static #integrations = {
    all: [],
    ip: [],
    domain: [],
    phone: [],
    email: [],
    hash: [],
    url: [],
    text: []
  };

  /**
   * Initialize the Integrations subsystem
   * @param {object} options.cache The ArkimeCache implementation
   * @param {function} options.getConfig function used to get configuration items
   * @param {string} options.integrationsPath=__dirname/integrations/ Where to find the integrations
   *
   */
  static initialize (options) {
    Integration.#cache = options.cache;
    // setTimeout treats anything over ~24.8 days or under 1ms as 1ms, so keep it sane
    const searchTimeout = ArkimeUtil.parseTimeStr(ArkimeConfig.get('searchTimeout', '2m'));
    if (!Number.isInteger(searchTimeout) || searchTimeout < 1 || searchTimeout > 24 * 60 * 60) {
      console.log(`ERROR - searchTimeout '${ArkimeUtil.sanitizeStr(String(ArkimeConfig.get('searchTimeout')))}' must be between 1s and 24h`);
      process.exit(1);
    }
    Integration.#searchTimeout = searchTimeout * 1000;
    options.integrationsPath ??= path.join(__dirname, '/integrations/');

    const files = fs.globSync(options.integrationsPath + '**/index.js');
    files.forEach((file) => {
      require(file);
    });

    if (ArkimeConfig.debug > 1) {
      setTimeout(() => {
        const sorted = Integration.#integrations.all.sort((a, b) => { return a.order - b.order; });
        console.log('ORDER:');
        for (const integration of sorted) {
          if (integration.card) {
            console.log(`${integration.name}: ${integration.order}`);
          }
        }
      }, 1000);
    }
  }

  /**
   * ms a search runs before it ends itself and answers with what finished
   * @ignore
   */
  static get searchTimeout () { return Integration.#searchTimeout; }

  /**
   * Register an integration implementation
   * @param {string} integration.name The name of the integration
   * @param {object} integration.itypes An object of itypes to functions to call
   * @param {boolean} integration.cacheable=true Should results be cached
   * @param {boolean} integration.noStats=false Should we not save stats
   * @param {number} integration.order=10000 What order should this integration be shown
   */
  static register (integration) {
    if (typeof (integration.name) !== 'string') {
      console.log('Missing .name', integration);
      return;
    }

    if (typeof (integration.itypes) !== 'object') {
      console.log('Missing .itypes object', integration);
      return;
    }

    // a setting marked password is this integration saying it holds a
    // credential, so View Config hides it without having to guess from the
    // name - do this before the disabled check below, so a leftover
    // credential in a disabled integration's config still gets redacted
    ArkimeConfig.registerSettings(Object.fromEntries(
      Object.entries(integration.settings ?? {})
        .filter(([, setting]) => setting?.password)
        .map(([key]) => [key, { secret: true }])));

    // Can disable an integration globally
    const disabled = integration.getConfig('disabled', false);
    if (disabled === true || disabled === 'true') {
      console.log(integration.name, 'disabled');
      return;
    }

    // the name keys the result cache, so a second one would share the first's results
    if (Integration.#integrationsByName.has(integration.name)) {
      console.log(`ERROR - skipping ${integration.section ?? integration.name}, an integration named ${integration.name} already exists`);
      return;
    }

    if (integration.configName !== undefined && integration.section !== undefined) {
      console.log('Can not have both configName and section set', integration.name, integration.configName, integration.section);
      return;
    }

    integration.cacheable ??= true;
    integration.noStats ??= false;
    integration.order ??= 10000;

    integration.stats = {
      total: 0,
      cacheLookup: 0,
      cacheFound: 0,
      cacheGood: 0,
      cacheRecentAvgMS: 0.0,
      directLookup: 0,
      directFound: 0,
      directGood: 0,
      directError: 0,
      directRecentAvgMS: 0.0
    };

    // cacheTime order we check:
    //   cacheTimeout in integration section
    //   cacheTimeout in cont3xt section
    //   cacheTimeout in integration code
    //   60 minutes
    integration.cacheTimeout = ArkimeUtil.parseTimeStr(integration.getConfig('cacheTimeout', ArkimeConfig.get('cacheTimeout', integration.cacheTimeout ?? '1h'))) * 1000;

    // cachePolicy
    integration.cachePolicy = integration.getConfig('cachePolicy', ArkimeConfig.get('cachePolicy', integration.cachePolicy ?? 'shared'));
    switch (integration.cachePolicy) {
    case 'none':
      integration.cacheable = false;
      integration.sharedCache = false;
      break;
    case 'user':
      integration.sharedCache = false;
      break;
    case 'shared':
      integration.sharedCache = true;
      break;
    default:
      console.log('Unknown cache policy', integration);
      return;
    }

    if (ArkimeConfig.debug > 0) {
      console.log(`REGISTER ${integration.name} cacheTimeout:${integration.cacheTimeout / 1000}s cacheable:${integration.cacheable} sharedCache:${integration.sharedCache} order:${integration.order} itypes:${Object.keys(integration.itypes)}`);
    }

    integration.normalizeCard();
    integration.normalizeTidbits();
    // console.log(integration.name, JSON.stringify(integration.card, false, 2));

    Integration.#integrationsByName.set(integration.name, integration);
    const sharedKeys = Integration.#sharedCacheKeys.get(integration.configName ?? integration.name) ?? new Set(['disabled', 'card', 'order']);
    for (const key in integration.settings) {
      if (integration.settings[key].uiSetting || integration.settings[key].sameResults) { sharedKeys.add(key); }
    }
    Integration.#sharedCacheKeys.set(integration.configName ?? integration.name, sharedKeys);
    const settingKeys = Integration.#settingKeys.get(integration.configName ?? integration.name) ?? new Set(sharedKeys);
    for (const key in integration.settings) { settingKeys.add(key); }
    Integration.#settingKeys.set(integration.configName ?? integration.name, settingKeys);
    Integration.#integrations.all.push(integration);
    // A known name list, so an itype of constructor or toString can't reach Object.prototype
    const itypeNames = Object.keys(Integration.#integrations).filter(t => t !== 'all');
    for (const itype in integration.itypes) {
      if (!itypeNames.includes(itype)) {
        console.log(`ERROR - ${integration.name} has an unknown itype '${ArkimeUtil.sanitizeStr(itype)}', must be one of ${itypeNames.join(', ')}`);
        process.exit(1);
      }
      Integration.#integrations[itype].push(integration);
    }

    integration.viewRoles = integration.getConfigArray('viewRoles');

    integration.locked = integration.getConfig('locked', false);

    if (integration.card) { // overwrite the default searchUrls with the integration's
      const configSearchUrls = ArkimeConfig.getFull(integration.section ?? integration.name, 'searchUrls');
      if (configSearchUrls) {
        integration.card.searchUrls = JSON.parse(configSearchUrls);
      }
    }
  }

  static classify (str) {
    if (str.match(/^(\d{3}[-. ]?\d{3}[-. ]?\d{4}|\+[\d-.]{9,17})$/)) {
      return { itype: 'phone' };
    }

    // https://www.oreilly.com/library/view/regular-expressions-cookbook/9780596802837/ch07s16.html
    if (str.match(/^(?:[0-9]{1,3}\.){3}[0-9]{1,3}$/)) {
      return { itype: 'ip' }; // v4
    }

    // https://stackoverflow.com/questions/53497/regular-expression-that-matches-valid-ipv6-addresses
    if (str.match(/^(([0-9a-fA-F]{1,4}:){7,7}[0-9a-fA-F]{1,4}|([0-9a-fA-F]{1,4}:){1,7}:|([0-9a-fA-F]{1,4}:){1,6}:[0-9a-fA-F]{1,4}|([0-9a-fA-F]{1,4}:){1,5}(:[0-9a-fA-F]{1,4}){1,2}|([0-9a-fA-F]{1,4}:){1,4}(:[0-9a-fA-F]{1,4}){1,3}|([0-9a-fA-F]{1,4}:){1,3}(:[0-9a-fA-F]{1,4}){1,4}|([0-9a-fA-F]{1,4}:){1,2}(:[0-9a-fA-F]{1,4}){1,5}|[0-9a-fA-F]{1,4}:((:[0-9a-fA-F]{1,4}){1,6})|:((:[0-9a-fA-F]{1,4}){1,7}|:)|fe80:(:[0-9a-fA-F]{0,4}){0,4}%[0-9a-zA-Z]{1,}|::(ffff(:0{1,4}){0,1}:){0,1}((25[0-5]|(2[0-4]|1{0,1}[0-9]){0,1}[0-9])\.){3,3}(25[0-5]|(2[0-4]|1{0,1}[0-9]){0,1}[0-9])|([0-9a-fA-F]{1,4}:){1,4}:((25[0-5]|(2[0-4]|1{0,1}[0-9]){0,1}[0-9])\.){3,3}(25[0-5]|(2[0-4]|1{0,1}[0-9]){0,1}[0-9]))$/)) {
      return { itype: 'ip' }; // v6
    }

    // https://emailregex.com/
    // eslint-disable-next-line no-useless-escape
    if (str.match(/^(([^<>()\[\]\\.,;:\s@"]+(\.[^<>()\[\]\\.,;:\s@"]+)*)|(".+"))@((\[[0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3}\.[0-9]{1,3}])|(([a-zA-Z\-0-9]+\.)+[a-zA-Z]{2,}))$/)) {
      return { itype: 'email' };
    }

    if (str.match(/https?:\/\//) && str.match(cont3xtUrlRegex)) {
      try {
        // Make sure we can construct a proper URL-object using this string

        new URL(str);
        return { itype: 'url' };
      } catch (e) {
        // This looked like a URL but could not be parsed as such. Continue testing below.
      }
    }

    if (str.match(/^[A-Fa-f0-9]{32}$/) || str.match(/^[A-Fa-f0-9]{40}$/) || str.match(/^[A-Fa-f0-9]{64}$/)) {
      return { itype: 'hash' };
    }

    // Integrations put domains in urls, so only hostname characters
    if (str.startsWith('xn--') && /^[a-zA-Z0-9-]+(\.[a-zA-Z0-9-]+)*$/.test(str)) {
      try {
        const decoded = punycode.toUnicode(str);
        return { itype: 'domain', decoded };
      } catch (err) {
        // This looked like punycode but could not be parsed as such. Continue testing below.
      }
    }

    // https://stackoverflow.com/questions/106179/regular-expression-to-match-dns-hostname-or-ip-address
    if (str.match(/^([a-zA-Z0-9]|[a-zA-Z0-9][a-zA-Z0-9-]{0,61}[a-zA-Z0-9])(\.([a-zA-Z0-9]|[a-zA-Z0-9][a-zA-Z0-9-]{0,61}[a-zA-Z0-9]))+$/)) {
      return { itype: 'domain' };
    }

    // Not sure
    return { itype: 'text' };
  }

  /**
   * An Integration field definition object
   *
   * The specifics on how to display a field
   * @typedef IntegrationFieldDef
   * @type {object}
   * @param {string} label - The field label to display to a user
   * @param {string} path - The path (it can have dots) to the data for field, if not set the field is the same as name. For table type this will be the path to the array.
   * @param {IntegrationField[]} fields - Used with table data types, the list of fields to display in the table
   * @param {boolean} defang - When true defang the string, change http to hXXp and change . to [.]
   * @param {boolean} pivot - When set this field should be added to action menu for table entry that you can replace query with
   * @param {string} join - Used with array data types, display with value as the separator on one line (example single: ', ')
   * @param {string} defaultSortField - Used with table data types, sorts the table by this field initially
   * @param {string} defaultSortDirection="desc" - Used with table data types if defaultSortField is also set, sorts the table in this direction ('asc' or 'desc')
   */

  /**
    * An Integration field type string
    *
    * The data type of the field data
    * @typedef IntegrationFieldType
    * @type {string}
    * @param {string} type="string" - The type of data displayed in the field
    *                                 string - obvious
    *                                 url - a url that should be made clickable
    *                                 table - there will be a fields element
    *                                 array - the field var will point to an array, display 1 per line unless join set
    *                                 date - a date value
    *                                 ms - a ms time value
    *                                 seconds - a second time value
    *                                 json - just display raw json, call in JSON.stringify(blah, false, 2)
    */

  /**
   * An Integration tidbits object
   *
   * Information for creating and ordering tidbits
   * @typedef IntegrationTidbitContainer
   * @type {object}
   * @param {number|undefined} order - a default order to apply to all contained tidbits
   * @param {IntegrationTidbit[]} fields - the objects that define individual tidbit displays
   */

  /**
   * An Integration tidbit object
   *
   * Information about how to display a field from an Integration's data to the primary indicator-tree display.
   * @typedef IntegrationTidbit
   * @type {object}
   * @param {string|undefined} label - The name of the field. If given, tidbit is displayed as key-value pair at bottom
   * @param {IntegrationFieldType} type - The type of data displayed in the field, default 'string'
   * @param {IntegrationFieldDef} field - path to data
   * @param {IntegrationFieldDef|undefined} fieldRoot - path to element data from data root
   * @param {string} display - how to display value in UI, default 'badge'
   * @param {string|undefined} template - pseudo template-string applied to value before postProcess
   * @param {string[]|string|undefined} postProcess - named filter(s) to pass value into
   * @param {string|undefined} tooltip - value used as tooltip
   * @param {string|undefined} tooltipTemplate - pseudo template-string filled with value & data for use in tooltip
   * @param {number} order - number by which tidbits are sorted (ascending order), default 0
   * @param {number|undefined} precedence - the higher, the more preferred among those with the same purpose
   * @param {string|undefined} purpose - when multiple valid tidbits have the same purpose,
   *                                     only the one with the highest precedence will be kept
   */

  /**
   * An Integration field object
   *
   * Information about how to display a field within an Integration's data.
   * @typedef IntegrationField
   * @type {object}
   * @param {string} name - The name of the field
   * @param {IntegrationFieldType} type - The type of data displayed in the field
   * @param {IntegrationFieldDef} field - If not "name" and "type" it's an object describing the data
   */

  /**
   * An Integration card object
   *
   * Information about how to display the integration's data.
   * @typedef IntegrationCard
   * @type {object}
   * @param {string} title - The title of the card to display in the UI
   * @param {IntegrationField[]} fields - An array of field objects to outline how to display data for each field within the integration's data
   */

  /**
   * An Integration object
   *
   * Integrations are the configured data sources for Cont3xt.
   * @typedef Integration
   * @type {object}
   * @param {string} cachePolicy - Who can access the cached results of this integration's data ("shared")
   * @param {number|string} cacheTimeout - How long results will be cached, as a time string (e.g. '1h', '1w') or a number of seconds, -1 not cached
   * @param {boolean} doable - Whether the user has access to execute this integration
   * @param {string} icon - The relative url to the integrations icon
   * @param {number} order - The order in which this integration displays in the UI
   * @param {IntegrationCard} card - Information on how to display the integration's data
   * @param {IntegrationTidbitContainer} tidbits - Information on how to pull specialized fields into indicator-tree UI
   */

  /**
   * GET - /api/integration
   *
   * List out all the integrations. Integrations without any itypes are skipped.
   * @name /integration
   * @returns {Object.<string, Integration>} integrations - A map of integrations that the logged in user has configured
   * @returns {boolean} success - True if the request was successful, false otherwise
   */
  static async apiList (req, res, next) {
    const results = {};
    const integrations = Integration.#integrations.all;

    const keys = req.user.getCont3xtKeys();

    for (const integration of integrations) {
      if (Object.keys(integration.itypes).length === 0) { continue; }

      let doable = true;

      // First check if user has disabled integration
      const disabled = keys?.[integration.name]?.disabled;
      if (disabled === true || disabled === 'true') {
        doable = false;
      }

      // If still doable check to see if all settings set
      if (doable && integration.settings) {
        for (const setting in integration.settings) {
          if (integration.settings[setting].required && !integration.getUserConfig(req.user, setting)) {
            doable = false;
            break;
          }
        }
      }

      // Check if integration has roles that can use integration
      if (doable && integration.viewRoles && !req.user.hasRole(integration.viewRoles)) {
        doable = false;
      }

      // Gather settings to be made accessible from the UI
      const uiSettings = Object.fromEntries(
        Object.entries(keys?.[integration.name] ?? {})
          .filter(([key, _]) => integration?.settings?.[key]?.uiSetting)
      );

      // User can override card display
      let card = integration.card;
      const cardstr = integration.getUserConfig(req.user, 'card');
      if (cardstr) {
        try {
          card = JSON.parse(cardstr);
        } catch (e) {
          console.log('WARNING - bad card config for user', req.user.userId, 'integration', integration.name, e);
        }
      }

      // User can override order
      const order = integration.getUserConfig(req.user, 'order', integration.order);

      results[integration.name] = {
        doable,
        cacheTimeout: integration.cacheable ? integration.cacheTimeout : -1,
        cachePolicy: integration.cachePolicy,
        icon: integration.icon,
        itypes: Object.keys(integration.itypes),
        card,
        order,
        tidbits: integration.tidbits?.fields || [],
        uiSettings: uiSettings || {},
        locked: integration.locked
      };
    }

    return res.send({ success: true, integrations: results });
  }

  // Postgres stores a NUL or a lone surrogate as U+FFFD, refusing them keeps the audit exact on every backend
  static #storable (str) {
    return !str.includes('\u0000') && str.isWellFormed();
  }

  // runIntegrationsList is deliberately never awaited, so it has to swallow its
  // own failures. An unhandled rejection here exits cont3xt for every user.
  static #startIntegrationsList (shared, indicator, parentIndicator, integrations) {
    Integration.runIntegrationsList(shared, indicator, parentIndicator, integrations)
      .catch((err) => {
        console.log('ERROR - running %s integrations:', ArkimeUtil.sanitizeStr(indicator?.itype), err);
      });
  }

  static async runIntegrationsList (shared, indicator, parentIndicator, integrations) {
    const { query, itype } = indicator;

    // an integration's addMoreIntegrations can hand back an unknown itype
    if (integrations === undefined) {
      console.log('WARNING - unknown itype "%s" from a sub-indicator', ArkimeUtil.sanitizeStr(itype));
      return;
    }

    // initial write for sub-indicators (ensures dependable tracking of indicator tree)
    if (parentIndicator != null) {
      shared.write({ purpose: 'link', indicator, parentIndicator });
    }

    if (shared.finished) { return; }

    // do not reissue integrations if they have been started by a matching query reached via different descendants
    if (shared.queriedSet.has(`${query}-${itype}`)) { return; }
    shared.queriedSet.add(`${query}-${itype}`);

    // update integration total
    shared.total += integrations.length;

    if (ArkimeConfig.debug > 0) {
      console.log('RUNNING', itype, query, integrations.map(integration => integration.name));
    }

    const writeOne = (integration, response) => {
      if (integration.addMoreIntegrations && !shared.skipChildren) {
        integration.addMoreIntegrations(itype, response, (moreIndicator, enhanceInfo = undefined) => {
          if (moreIndicator != null && enhanceInfo != null && typeof enhanceInfo === 'object') {
            shared.write({ purpose: 'enhance', indicator: moreIndicator, enhanceInfo });
          }
          Integration.#startIntegrationsList(shared, moreIndicator, indicator, Integration.#integrations[moreIndicator.itype]);
        });
      }

      const data = (response === Integration.NoResult)
        ? { _cont3xt: { createTime: Date.now() } }
        : response;

      shared.write({ purpose: 'data', sent: shared.sent, total: shared.total, name: integration.name, indicator, data });
    };

    const checkWriteDone = () => {
      // setImmediate to ensure that any pending integration lists have a chance to start (and contribute to total)
      setImmediate(() => {
        if (shared.sent === shared.total) {
          shared.finishWrite();
        }
      });
    };

    const keys = shared.user.getCont3xtKeys();

    let normalizedQuery = query;
    if (itype === 'ip') {
      try {
        normalizedQuery = ipaddr.parse(query).toNormalizedString();
      } catch (e) {
        console.log('WARNING - "%s" is not really an ip', query);
        shared.total -= integrations.length;
        // Finish the response if this was the last outstanding work
        checkWriteDone();
        return;
      }
      // I'm sure there is some function to do this with ipv6 but I couldn't find it
      if (normalizedQuery.includes(':')) {
        normalizedQuery = normalizedQuery.split(':').map(x => x.padStart(4, '0')).join(':');
      }
    }

    // must finish in case of no possible integrations (text)
    if (integrations.length === 0) {
      checkWriteDone();
    }

    for (const integration of integrations) {
      // Can disable an integration per user
      const disabled = keys?.[integration.name]?.disabled;
      if (disabled === true || disabled === 'true') {
        shared.total--;
        if (ArkimeConfig.debug > 1) {
          console.log('DISABLED', integration.name);
        }
        checkWriteDone();
        continue;
      }

      // Check if integration has roles that can use integration
      if (integration.viewRoles && !shared.user.hasRole(integration.viewRoles)) {
        shared.total--;
        if (ArkimeConfig.debug > 1) {
          console.log('FAILED VIEWROLES', integration.name);
        }
        checkWriteDone();
        continue;
      }

      const cacheKey = `${integration.cachePrefix(shared.user, keys)}-${integration.name}-${itype}-${normalizedQuery}`;
      const stats = integration.stats;
      if (itypeStats[itype] === undefined) {
        makeITypeStats(itype);
      }
      const istats = itypeStats[itype];

      if (shared.doIntegrations && !shared.doIntegrations.has(integration.name)) {
        shared.total--;
        checkWriteDone();
        continue;
      }

      stats.total++;
      istats.total++;

      // if available, first try cache
      if (!shared.skipCache && Integration.#cache && integration.cacheable) {
        stats.cacheLookup++;
        istats.cacheLookup++;
        const cStartTime = Date.now();
        const response = await Integration.#cache.get(cacheKey);
        updateTime(stats, istats, Date.now() - cStartTime, 'cache');
        if (response) {
          stats.cacheFound++;
          istats.cacheFound++;
          if (!response._cont3xt) { response._cont3xt = {}; }
          if (Date.now() - response._cont3xt.createTime < integration.cacheTimeout) {
            stats.cacheGood++;
            istats.cacheGood++;
            shared.sent++;
            shared.resultCount += Number(response._cont3xt.count) || 0;
            writeOne(integration, response);
            checkWriteDone();
            continue;
          }
        }
      }

      // if cache fails, fetch
      stats.directLookup++;
      istats.directLookup++;
      const dStartTime = Date.now();
      integration[integration.itypes[itype]](shared.user, normalizedQuery)
        .then(response => {
          updateTime(stats, istats, Date.now() - dStartTime, 'direct');
          stats.directFound++;
          istats.directFound++;
          shared.sent++;
          if (response === Integration.NoResult) {
            writeOne(integration, response);
          } else if (response) {
            stats.directGood++;
            istats.directGood++;
            if (!response._cont3xt) { response._cont3xt = {}; }
            shared.resultCount += Number(response._cont3xt.count) || 0;
            response._cont3xt.createTime = Date.now();
            writeOne(integration, response);
            if (Integration.#cache && integration.cacheable && !response.error) {
              Integration.#cache.set(cacheKey, response);
            }
          } else {
            // console.log('ALW null', integration.section, cacheKey);
          }
          checkWriteDone();
        })
        .catch(err => {
          // Never err itself, one from axios has the request with the api key
          if (ArkimeConfig.debug > 0) {
            console.log('failure in %s - itype: %s query: %s error:', integration.name ?? integration.section, itype, query, err?.stack ?? err);
          } else {
            console.log('failure in %s - itype: %s error:', integration.name ?? integration.section, itype, err.message ?? err);
          }
          shared.sent++;
          stats.directError++;
          istats.directError++;
          shared.write({ purpose: 'fail', sent: shared.sent, total: shared.total, name: integration.name, indicator });
          checkWriteDone();
        });
    }
  }

  /**
   * The classification of the search string
   *
   * @typedef Itype
   * @type {string}
   * @param {string} itype="text" - The type of the search
   *                                ip, domain, url, email, phone, hash, or text
   */

  /**
   * The classification of the data chunk
   *
   * @typedef {'init' | 'error' | 'data' | 'fail' | 'link' | 'enhance' | 'finish'} DataChunkPurpose
   */

  /**
   * Integration Data Chunk object
   *
   * A chunk of data returned from searching integrations
   * @typedef IntegrationChunk
   * @type {object}
   * @param {DataChunkPurpose} purpose - String discriminator to indicate the use of this data chunk
   * @param {string} text - The message describing the error (on purpose: 'error')
   * @param {Cont3xtIndicator[]} indicators - The deduped, top-level indicators searched, given in search-order (purpose: 'init')
   * @param {Cont3xtIndicator} indicator - The itype and query that correspond to this chunk of data (all purposes except: 'init', 'finish', and 'error')
   * @param {number} total - The total number of integrations to query
   * @param {number} sent - The number of integration results that have completed and been sent to the client. On purpose: 'finish' a sent below total means searchTimeout ended the search
   * @param {string} name - The name of the integration result within the chunk (purpose: 'data')
   * @param {object} data - The data from the integration query (purpose: 'data'). This varies based upon the integration. The <a href="#integrationcard-type">IntegrationCard</a> describes how to present this data to the user.
   * @param {Cont3xtIndicator} parentIndicator - The indicator that caused this integration/query to be run (purpose: 'link')
   * @param {object} enhanceInfo - Curated data contributed from an integration to an indicator of a separate query (purpose: 'enhance')
   */

  /**
   * POST - /api/integration/search
   *
   * Fetches integration data
   * @name /integration/search
   * @param {string} query - The string to query integrations
   * @param {string[]} doIntegrations - A list of integration names to query
   * @param {boolean} skipCache - Ignore any cached data and query all integrations again
   * @param {boolean} skipChildren - Don't query integrations for sub-indicators
   * @param {string[]} tags - Tags applied at the time of search
   * @param {string | undefined} viewId - The ID of the view at the time of search (if any)
   * @returns {IntegrationChunk[]} results - An array of data chunks with the data
   */
  static async apiSearch (req, res, next) {
    if (!ArkimeUtil.isString(req.body.query)) {
      return res.send({ purpose: 'error', text: 'Missing query' });
    }

    if (req.body.tags !== undefined) {
      if (!Array.isArray(req.body.tags)) {
        return res.send({ purpose: 'error', text: 'tags must be an array when present' });
      }
      if (req.body.tags.some(t => typeof t !== 'string')) {
        return res.send({ purpose: 'error', text: 'every tag must be a string' });
      }
      // tags are saved in the history, keep them well under the ES keyword limit
      if (req.body.tags.length > 50) {
        return res.send({ purpose: 'error', text: 'tags must have at most 50 entries' });
      }
      if (req.body.tags.some(t => t.length > 256)) {
        return res.send({ purpose: 'error', text: 'every tag must be at most 256 characters' });
      }
    }

    if (req.body.doIntegrations !== undefined) {
      if (!Array.isArray(req.body.doIntegrations)) {
        return res.send({ purpose: 'error', text: 'doIntegrations must be an array when present' });
      }
      if (req.body.doIntegrations.some(i => typeof i !== 'string')) {
        return res.send({ purpose: 'error', text: 'every doIntegration must be a string' });
      }
      if (req.body.doIntegrations.length > 1000) {
        return res.send({ purpose: 'error', text: 'doIntegrations must have at most 1000 entries' });
      }
    }

    if (req.body.viewId !== undefined && (!ArkimeUtil.isString(req.body.viewId) || req.body.viewId.length > 256)) {
      return res.send({ purpose: 'error', text: 'viewId must be a string of at most 256 characters when present' });
    }

    if ([req.body.query, req.body.viewId ?? '', ...(req.body.tags ?? [])].some(s => !Integration.#storable(s))) {
      return res.send({ purpose: 'error', text: 'query, tags and viewId can\'t contain a NUL or a lone surrogate' });
    }

    // dedupe and trim queries
    const queries = [...new Set(
      ArkimeUtil.sanitizeStr(req.body.query.trim())
        .split(/[ |,\t]/)
        .map(query => query.trim())
        .filter(query => query.length > 0)
    )];

    if (queries.length === 0) {
      return res.send({ purpose: 'error', text: 'query must contain at least one non-whitespace indicator' });
    }

    // each indicator fans out to every integration (plus a child lookup for
    // emails/urls), so cap how much work one request can ask for
    const maxBulkIndicators = +ArkimeConfig.get('maxBulkIndicators', 500);
    if (queries.length > maxBulkIndicators) {
      return res.send({ purpose: 'error', text: `query must contain at most ${maxBulkIndicators} indicators` });
    }

    const indicators = queries.map((query) => {
      const { itype, decoded } = Integration.classify(query);
      return { query, itype, decoded };
    });

    const isBulk = indicators.length > 1;

    const issuedAt = Date.now();
    // Audited before anything is looked up, a search that can't be audited doesn't run
    let auditId;
    try {
      auditId = await Audit.create({
        userId: req.user.userId,
        indicator: queries.join(', '),
        iType: isBulk ? 'bulk' : indicators[0].itype,
        tags: req.body.tags ?? [],
        viewId: req.body.viewId,
        issuedAt,
        took: 0,
        resultCount: 0
      }, { refresh: false });
    } catch (err) {
      console.log('ERROR - creating audit log.', err);
      return res.send({ purpose: 'error', text: 'Couldn\'t save the search history' });
    }
    if (res.destroyed) { return; }

    const shared = {
      skipCache: !!req.body.skipCache,
      skipChildren: !!req.body.skipChildren,
      doIntegrations: req.body.doIntegrations ? new Set(req.body.doIntegrations) : undefined,
      user: req.user,
      sent: 0,
      total: 0, // runIntegrationsList will fix
      resultCount: 0, // sum of _cont3xt.count from results
      queriedSet: new Set(),
      finished: false,
      open () { return !this.finished && !res.writableEnded && !res.destroyed; }, // false once finished or the client left
      write (obj) { // late results can arrive after a timeout or the client leaving
        if (!this.open()) { return; }
        res.write(JSON.stringify(obj));
        res.write(',\n');
      },
      finishWrite () { // end data write and finish the audit log, once, whichever caller gets here first
        if (this.finished) { return; }
        const wasOpen = this.open();
        this.finished = true;
        clearTimeout(this.timer);
        if (wasOpen) {
          res.write(JSON.stringify({ purpose: 'finish', resultCount: this.resultCount, sent: this.sent, total: this.total }));
          res.end(']\n');
        }

        Audit.finish(auditId, Date.now() - issuedAt, this.resultCount).catch((err) => {
          console.log('ERROR - finishing audit log.', err);
        });
      }
    };
    // the total number of integrations to query for the root indicators alone
    const initialTotal = indicators.reduce((total, indicator) => {
      return total + Integration.#integrations[indicator.itype].length;
    }, 0);
    res.write('[\n');
    res.write(JSON.stringify({ purpose: 'init', indicators, sent: shared.sent, total: initialTotal, text: 'more to follow' }));
    res.write(',\n');

    // An integration that never answers or the client leaving must still finish the search and audit it
    shared.timer = setTimeout(() => shared.finishWrite(), Integration.#searchTimeout);
    res.on('close', () => shared.finishWrite());

    for (const indicator of indicators) {
      const { query, itype } = indicator;
      const integrations = Integration.#integrations[itype];

      Integration.#startIntegrationsList(shared, indicator, undefined, integrations);
      if (!shared.skipChildren) {
        if (itype === 'email') {
          // Last @, a quoted local part can have @ and url characters
          const dquery = query.slice(query.lastIndexOf('@') + 1);
          if (Integration.classify(dquery).itype === 'domain') {
            Integration.#startIntegrationsList(shared, { query: dquery, itype: 'domain' }, indicator, Integration.#integrations.domain);
          }
        } else if (itype === 'url') {
          const url = new URL(query);
          if (Integration.classify(url.hostname).itype === 'ip') {
            Integration.#startIntegrationsList(shared, { query: url.hostname, itype: 'ip' }, indicator, Integration.#integrations.ip);
          } else {
            // Only the parsed hostname, the raw query can have / ? & that domain integrations put in urls
            const equery = await extractDomain(url.hostname, { tld: true });
            if (equery && Integration.classify(equery).itype === 'domain') {
              Integration.#startIntegrationsList(shared, { query: equery, itype: 'domain' }, indicator, Integration.#integrations.domain);
            }
          }
        }
      }
    }
  }

  /**
   * POST - /api/integration/:itype/:integration/search
   *
   * Fetches integration data about a single itype/integration
   * @name /integration/:itype/:integration/search
   * @param {string} query - The string to query the integration
   * @returns {IntegrationChunk} - The chunk with either: purpose:data, purpose:fail, or purpose:error
   */
  static async apiSingleSearch (req, res, next) {
    if (!ArkimeUtil.isString(req.body.query)) {
      return res.send({ purpose: 'error', text: 'Missing query' });
    }

    if (!Integration.#storable(req.body.query)) {
      return res.send({ purpose: 'error', text: 'query can\'t contain a NUL or a lone surrogate' });
    }

    const itype = req.params.itype;
    const query = ArkimeUtil.sanitizeStr(req.body.query.trim());

    const classified = Integration.classify(query);
    if (classified.itype !== itype) {
      return res.send({ purpose: 'error', text: `query does not match itype ${itype}` });
    }

    const indicator = { itype, query };

    let normalizedQuery = query;
    if (itype === 'ip') {
      try {
        normalizedQuery = ipaddr.parse(query).toNormalizedString();
      } catch (e) {
        return res.send({ purpose: 'error', text: `query does not match itype ${itype}` });
      }
      // match the bulk-search zero-padding so the cache key lines up
      if (normalizedQuery.includes(':')) {
        normalizedQuery = normalizedQuery.split(':').map(x => x.padStart(4, '0')).join(':');
      }
    }

    const integration = Integration.#integrationsByName.get(req.params.integration);

    if (integration === undefined || integration.itypes[itype] === undefined) {
      return res.send({ purpose: 'error', text: `integration ${itype} ${req.params.integration} not found` });
    }

    const keys = req.user.getCont3xtKeys();
    const disabled = keys?.[integration.name]?.disabled;
    if (disabled === true || disabled === 'true') {
      return res.send({ purpose: 'error', text: `integration ${itype} ${req.params.integration} disabled` });
    }

    if (integration.viewRoles && !req.user.hasRole(integration.viewRoles)) {
      return res.send({ purpose: 'error', text: `integration ${itype} ${req.params.integration} not allowed` });
    }

    // this endpoint queries the same external sources as /integration/search,
    // so it must leave the same history behind, written before the lookup runs
    const issuedAt = Date.now();
    let auditId;
    try {
      auditId = await Audit.create({
        userId: req.user.userId,
        indicator: query,
        iType: itype,
        tags: [],
        issuedAt,
        took: 0,
        resultCount: 0
      }, { refresh: false });
    } catch (err) {
      console.log('ERROR - creating audit log.', err);
      return res.send({ purpose: 'error', text: 'Couldn\'t save the search history' });
    }

    const stats = integration.stats;
    if (itypeStats[itype] === undefined) {
      makeITypeStats(itype);
    }
    const istats = itypeStats[itype];
    stats.total++;
    istats.total++;

    stats.directLookup++;
    istats.directLookup++;
    const dStartTime = Date.now();

    // finished exactly once, by the result, the error or the deadline, whichever is first
    let audited = false;
    const audit = (resultCount) => {
      if (audited) { return false; }
      audited = true;
      clearTimeout(timer);
      Audit.finish(auditId, Date.now() - issuedAt, resultCount).catch((err) => {
        console.log('ERROR - finishing audit log.', err);
      });
      return true;
    };
    const timer = setTimeout(() => {
      if (!audit(0)) { return; }
      stats.directError++;
      istats.directError++;
      if (!res.headersSent) {
        res.status(504).send({ purpose: 'fail', indicator, name: integration.name });
      }
    }, Integration.#searchTimeout);

    integration[integration.itypes[itype]](req.user, normalizedQuery)
      .then(response => {
        const hasData = response && response !== Integration.NoResult;
        if (hasData) {
          if (!response._cont3xt) { response._cont3xt = {}; }
          response._cont3xt.createTime = Date.now();
          if (Integration.#cache && integration.cacheable) { // even a late answer is worth keeping
            const cacheKey = `${integration.cachePrefix(req.user, keys)}-${integration.name}-${itype}-${normalizedQuery}`;
            Integration.#cache.set(cacheKey, response);
          }
        }

        // the deadline already answered and counted it as an error
        if (!audit(hasData ? Number(response._cont3xt.count) || 0 : 0)) { return; }

        updateTime(stats, istats, Date.now() - dStartTime, 'direct');
        stats.directFound++;
        istats.directFound++;
        if (hasData) {
          stats.directGood++;
          istats.directGood++;
          res.send({ purpose: 'data', indicator, name: integration.name, data: response });
        } else {
          res.send({ purpose: 'data', indicator, name: integration.name, data: { _cont3xt: { createTime: Date.now() } } });
        }
      })
      .catch(err => {
        integration.logError(query, err);
        if (res.headersSent) { return; }
        if (!audit(0)) { return; }
        stats.directError++;
        istats.directError++;
        res.status(500).send({ purpose: 'fail', indicator, name: integration.name });
      });
  }

  /**
   * Integration Settings object
   *
   * The settings for an integration for the logged in user
   * @typedef IntegrationSetting
   * @type {object}
   * @param {boolean} globalConfiged - Whether integration is configured globally across cont3xt users or by this user (if a user has changed the settings for an integration, this is false)
   * @param {boolean} locked - Whether integration is locked. Locked integrations use the globally configured settings. Users cannot update locked integrations. Any previously configured settings for locked integrations will be ignored in favor of the global configuration.
   * @param {string} homePage - The link to the home page for this integration so a user can learn more
   * @param {object} settings - The setting field definitions for this integration
   * @param {object} values - The values that map to the setting fields for this integration (empty object if not set)
   */

  /**
   * GET - /api/integration/settings
   *
   * Return all the integration settings and current values that a user can set
   * @name /integration/settings
   * @returns {boolean} success - True if the request was successful, false otherwise
   * @returns {IntegrationSetting[]} settings - The settings for each integration for the logged in user
   */
  static async apiGetSettings (req, res, next) {
    const result = {};
    const integrations = Integration.#integrations.all;
    const keys = req.user.getCont3xtKeys();
    for (const integration of integrations) {
      if (!integration.settings) { continue; }

      // Any values saved for this user, we don't send global values
      const values = {};
      if (keys?.[integration.name]) {
        const ivalues = keys[integration.name];
        for (const setting in integration.settings) {
          if (ivalues[setting]) {
            values[setting] = ivalues[setting];
          }
        }
      }

      // All the required items are filled out in global config?
      let globalConfiged = true;
      let cnt = 0;
      for (const setting in integration.settings) {
        if (integration.settings[setting].required) {
          cnt++;
          if (ArkimeConfig.getFull(integration.section ?? integration.name, setting) === undefined) {
            globalConfiged = false;
            break;
          }
        }
      }

      // If there are no required fields then don't say it is global configured
      if (cnt === 0) { globalConfiged = false; }

      result[integration.name] = {
        settings: integration.settings,
        values,
        globalConfiged,
        homePage: integration.homePage,
        icon: integration.icon,
        locked: integration.locked
      };
    }
    res.send({ success: true, settings: result });
  }

  /**
   * PUT - /api/integration/settings
   *
   * Updates the integration settings
   * @name /integration/settings
   * @returns {boolean} success - True if the request was successful, false otherwise
   * @returns {IntegrationSetting[]} settings - The integration settings to update for the logged in user
   */
  static async apiPutSettings (req, res, next) {
    // typeof null and typeof [] are both 'object'
    if (!ArkimeUtil.isPlainObject(req.body.settings)) {
      return res.send({ success: false, text: 'Missing settings' });
    }

    for (const iname in req.body.settings) {
      if (!ArkimeUtil.isPlainObject(req.body.settings[iname])) {
        return res.send({ success: false, text: `settings.${ArkimeUtil.sanitizeStr(iname)} must be an object` });
      }

      for (const integration of Integration.#integrations.all) {
        if ((integration.configName ?? integration.name) !== iname || !integration.settings) { continue; }
        for (const key in integration.settings) {
          const value = req.body.settings[iname][key];
          if (integration.settings[key].allowList && value && !integration.isAllowedValue(key, value)) {
            return res.send({ success: false, text: `${ArkimeUtil.sanitizeStr(iname)} ${key} must be one of: ${[...integration.allowedValues(key)].join(', ')}` });
          }
        }
      }
    }

    // stored encrypted as hex, must decrypt within Auth.STORED_AUTH_MAX
    if (Buffer.byteLength(JSON.stringify(req.body.settings)) > Auth.STORED_AUTH_MAX / 4) {
      return res.send({ success: false, text: 'Settings too large' });
    }

    // Save onto a fresh copy, req.user can be stale (cached, or the body was held open)
    // and saving it would undo an admin disable, role removal or password change
    User.getUser(req.user.userId, async (err, user) => {
      if (err || !user) {
        return res.send({ success: false, text: 'Fetching user issue' });
      }

      if (!user.enabled || !user.hasRole('cont3xtUser')) {
        return res.send({ success: false, text: 'Save failed' });
      }

      // only keep settings the integrations declare
      const settings = {};
      for (const iname in req.body.settings) {
        const keys = Integration.#settingKeys.get(iname);
        if (!keys) { continue; }
        settings[iname] = Object.fromEntries(Object.entries(req.body.settings[iname]).filter(([key]) => keys.has(key)));
      }

      try {
        await user.setCont3xtKeys(settings);
      } catch (err) {
        console.log('ERROR - saving cont3xt keys', err);
        return res.send({ success: false, text: 'Save failed' });
      }

      // So the cached user sees the new keys right away
      req.user.cont3xt ??= {};
      req.user.cont3xt.keys = user.cont3xt.keys;
      res.send({ success: true, text: 'Saved' });
    });
  }

  /**
   * Integration Stat object
   *
   * The statistic data for an integration
   * @typedef Stat
   * @type {object}
   * @param {number} cacheFound - The number of entries found in the cache for this integration
   * @param {number} cacheGood - The number of valid entries found in the cache for this integration
   * @param {number} cacheLookup - The number of entries looked up in the cache for this integration
   * @param {number} cacheRecentAvgMS - How long it takes to look up this integration from the cache
   * @param {number} directError - The number of entries queried directly from the integration that failed
   * @param {number} directFound - The number of entries found directly from the integration
   * @param {number} directGood - The number of valid entries queried directly from the integration
   * @param {number} directLookup - The number of entries queried directly from the integration
   * @param {number} directRecentAvgMS - How long it takes to look up directly from the integration
   * @param {string} name - The name of the integration
   * @param {number} total - The number of times the integration was asked for a result
   */

  /**
   * GET - /api/integration/stats
   *
   * Fetches stats about integrations
   * @name /integration/stats
   * @returns {boolean} success - True if the request was successful, false otherwise
   * @returns {number} startTime - The start time of the cont3xt server (the start of the stats data)
   * @returns {Stat[]} stats - The integration stat data
   * @returns {Stat[]} itypeStats - The itype stat data
   */
  static async apiStats (req, res, next) {
    const result = [];
    for (const integration of Integration.#integrations.all) {
      if (integration.noStats) { continue; }
      result.push({ ...integration.stats, name: integration.name });
    }
    const iresult = [];
    for (const itype of Object.keys(itypeStats)) {
      iresult.push({ ...itypeStats[itype], name: itype });
    }
    res.send({ success: true, startTime: Integration.#cont3xtStartTime, stats: result, itypeStats: iresult });
  }

  // Return a config value for this integration, falling back to the configName
  // section so settings there apply to every integration sharing it
  getConfig (k, d) {
    return ArkimeConfig.getFull([this.section ?? this.name, this.configName], k, d);
  }

  // Return a config value for this integration
  getConfigArray (k, d, sep) {
    return ArkimeConfig.getFullArray([this.section ?? this.name, this.configName], k, d, sep);
  }

  // Return a config value for this integration, but first check the user config
  // - configName is used by integrations that share configuration under 1 config
  //   user config and config file both index by configName
  // - section is used by integrations that have different display vs section names,
  //   user config is indexed by name, config file by section
  // - should never have both configName and section set
  getUserConfig (user, key, d) {
    if (user.cont3xt?.keys && !this.locked) {
      const keys = user.getCont3xtKeys();
      const configName = this.configName ?? this.name;
      if (keys?.[configName]?.[key]) { return keys[configName][key]; }
    }
    return ArkimeConfig.getFull(this.configName ?? this.section ?? this.name, key, d);
  }

  // Returns true if the user has set a per-user override for `key`.
  // Useful to detect mixing of per-user values with globally configured
  // credentials (which can leak global credentials to user-chosen hosts).
  hasUserConfig (user, key) {
    if (user.cont3xt?.keys && !this.locked) {
      const keys = user.getCont3xtKeys();
      const configName = this.configName ?? this.name;
      if (keys?.[configName]?.[key]) { return true; }
    }
    return false;
  }

  // A host is compared lowercased, a url by its protocol, host and path
  static #normalizeAllowed (v) {
    if (!ArkimeUtil.isString(v)) { return undefined; }
    v = v.trim();
    if (!v.includes('://')) { return v.toLowerCase().replace(/\.$/, '') || undefined; }
    const u = URL.parse(v);
    if (!u || (u.protocol !== 'https:' && u.protocol !== 'http:') || u.username || u.password || u.search || u.hash) { return undefined; }
    return `${u.protocol}//${u.host}${u.pathname.replace(/\/+$/, '')}`;
  }

  // The values a setting declared with allowList may take, the list from that
  // config key, defaulting to just the configured value (or configDefault)
  allowedValues (key) {
    const s = this.settings?.[key];
    if (!s?.allowList) { return undefined; }
    const section = this.configName ?? this.section ?? this.name;
    const list = ArkimeConfig.getFullArray(section, s.allowList) ?? [];
    if (list.length === 0) { list.push(ArkimeConfig.getFull(section, key, s.configDefault)); }
    return new Set(list.map(Integration.#normalizeAllowed).filter(Boolean));
  }

  isAllowedValue (key, value) {
    const n = Integration.#normalizeAllowed(value);
    return n !== undefined && !!this.allowedValues(key)?.has(n);
  }

  /**
   * The user's own value for an allowList setting
   * @returns {string|undefined|false} the normalized value, undefined when the user hasn't set one, false when it isn't allowed
   */
  allowedUserConfig (user, key) {
    if (!this.hasUserConfig(user, key)) { return undefined; }
    const n = Integration.#normalizeAllowed(this.getUserConfig(user, key));
    return (n !== undefined && this.allowedValues(key)?.has(n)) ? n : false;
  }

  // axios options that only follow redirects to the allowList values for key,
  // matching the host for a list of hosts (https only) or the origin for urls
  allowedRedirects (key) {
    const hosts = new Set();
    const origins = new Set();
    for (const a of this.allowedValues(key) ?? []) {
      if (a.includes('://')) { origins.add(URL.parse(a).origin); } else { hosts.add(a); }
    }
    return {
      beforeRedirect: (options) => {
        const u = URL.parse(options.href);
        if (u && (origins.has(u.origin) || (u.protocol === 'https:' && hosts.has(u.hostname)))) { return; }
        throw new Error(`Not following redirect to ${u?.origin} which isn't in ${this.settings[key].allowList}`);
      }
    };
  }

  // Cache key prefix: results that used any of the user's own settings (key, host, etc.)
  // must not go in the shared cache, or one user could feed results to everyone
  cachePrefix (user, keys = user.getCont3xtKeys()) {
    if (!this.sharedCache) { return user.userId; }
    if (user.cont3xt?.keys && !this.locked) {
      const configName = this.configName ?? this.name;
      const userKeys = keys?.[configName];
      const sharedKeys = Integration.#sharedCacheKeys.get(configName);
      for (const setting in userKeys) {
        if (!sharedKeys?.has(setting) && userKeys[setting]) {
          return user.userId;
        }
      }
    }
    return 'shared';
  }

  // Log a failed lookup with only the error message, an axios error also holds
  // the request and its api keys
  logError (query, err) {
    console.log('%s %s', this.name, ArkimeUtil.sanitizeStr(String(query)), err?.message ?? err);
  }

  userAgent () {
    return this.getConfig('userAgent', ArkimeConfig.get('userAgent', 'cont3xt'));
  }

  /**
   * The TLS options for this integration's outbound https calls, from the
   * section's insecure, caTrustFile, clientKey, clientCert and clientKeyPass
   * settings. A bad setting is fatal, like any other required config.
   * @param {string|string[]} [urls] - the url(s) called, so https://localhost skips verification like the ES connections do
   * @returns {object} see ArkimeUtil.tlsOptions
   */
  tlsOptions (urls) {
    try {
      return ArkimeUtil.sectionTlsOptions(this.section ?? this.name, urls);
    } catch (err) {
      console.log(`ERROR - ${this.section ?? this.name} ${err.message}`);
      process.exit(1);
    }
  }

  /**
   * The axios options for calling url with the tlsOptions() agent, which is
   * only used for url's origin so redirects elsewhere don't get it. Empty when
   * the section has no TLS settings so axios uses its default agent.
   * @param {string} url - the url called, see tlsOptions
   * @returns {object} to spread into the axios options, see ArkimeUtil.axiosAgentOptions
   */
  axiosTls (url) {
    return ArkimeUtil.axiosAgentOptions(url, ArkimeUtil.httpsAgent(this.tlsOptions(url)));
  }

  normalizeCard () {
    const card = this.card;
    if (!card) { return; }

    if (!card.title) {
      this.card.title = `${this.name} for %{query}`;
    }
    if (card.fields === undefined) { card.fields = []; }
    card.fields = card.fields.map(f => normalizeCardField(f));
  }

  normalizeTidbits () {
    if (!this.tidbits) { return; }
    if (Array.isArray(this.tidbits)) {
      // if tidbits is just an array, make that into fields.
      this.tidbits = { fields: this.tidbits };
    }
    this.tidbits.order ??= 0;
    this.tidbits.fields = this.tidbits.fields
      ?.map((tidbit, index) => this.normalizeTidbitField(tidbit, index, this.tidbits.order));
  }

  normalizeTidbitField (tidbit, index, containerOrder) {
    const {
      type,
      path: fieldPath,
      field,
      fieldRootPath,
      fieldRoot,
      order,
      tooltip,
      label,
      display,
      postProcess,
      template,
      tooltipTemplate,
      precedence,
      purpose
    } = tidbit;

    return {
      path: fieldPath ?? field?.split('.') ?? [],
      fieldRootPath: fieldRootPath ?? fieldRoot?.split('.') ?? [],
      order: order ?? containerOrder,
      tooltip,
      tooltipTemplate,
      label,
      type: type ?? 'string',
      display: display ?? 'badge',
      template,
      postProcess,
      precedence: precedence ?? Number.MIN_VALUE,
      purpose: purpose ?? '',
      definitionOrder: index
    };
  }
}

// Calculate rolling average over at most 100 items
function updateTime (stats, istats, diff, prefix) {
  const lookup = Math.min(stats[prefix + 'Lookup'], 100);
  stats[prefix + 'RecentAvgMS'] = (stats[prefix + 'RecentAvgMS'] * (lookup - 1) + diff) / lookup;

  const ilookup = Math.min(istats[prefix + 'Lookup'], 100);
  istats[prefix + 'RecentAvgMS'] = (istats[prefix + 'RecentAvgMS'] * (ilookup - 1) + diff) / ilookup;
}

function makeITypeStats (itype) {
  itypeStats[itype] = {
    total: 0,
    cacheLookup: 0,
    cacheFound: 0,
    cacheGood: 0,
    cacheRecentAvgMS: 0.0,
    directLookup: 0,
    directFound: 0,
    directGood: 0,
    directError: 0,
    directRecentAvgMS: 0.0
  };
}

module.exports = Integration;

// Must be at bottom to avoid circular dependency
// const Db = require('./db.js');
