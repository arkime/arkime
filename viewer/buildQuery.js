/******************************************************************************/
/* buildQuery.js -- Everything for building a sessions query
 *
 * Copyright Yahoo Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const Config = require('./config.js');
const Db = require('./db.js');
const ArkimeUtil = require('../common/arkimeUtil');
const User = require('../common/user');
const ViewerUtils = require('./viewerUtils');
const arkimeparser = require('./arkimeparser.js');
const { QueryError } = arkimeparser;
const util = require('util');
const internals = require('./internals');

// The values of a terms, there can be many and none is a query
function isValueList (obj) {
  return Array.isArray(obj) && typeof obj[0] !== 'object';
}

class BuildQuery {

  // --------------------------------------------------------------------------
  /**
   * Adds the sort options to the elasticsearch query
   * @ignore
   * @name addSortToQuery
   * @param {object} query - the elasticsearch query that has been partially built already by buildSessionQuery
   * @param {object} info - the query params from the client
   * @param {string} defaultSort - the default sort
   */
  static #addSortToQuery (query, info, defaultSort) {
    function addSortDefault () {
      if (defaultSort) {
        if (!query.sort) {
          query.sort = [];
        }
        const obj = {};
        obj[defaultSort] = { order: 'asc' };
        obj[defaultSort].missing = '_last';
        query.sort.push(obj);
      }
    }

    if (!info) {
      addSortDefault();
      return;
    }

    // New Method
    if (info.order) {
      // a repeated query param arrives as an array, which has no split
      if (!ArkimeUtil.isString(info.order)) {
        throw new Error('order must be a string');
      }

      if (info.order.length === 0) {
        addSortDefault();
        return;
      }

      if (!query.sort) {
        query.sort = [];
      }

      for (const item of info.order.split(',')) {
        const parts = item.split(':');
        const field = parts[0];
        if (ArkimeUtil.isPP(field)) { continue; }

        // An index without the field sorts it as this type. It has to be a real type,
        // 'string' isn't one and fails the search on every index missing the field
        const sort = { order: parts[1], unmapped_type: 'keyword' };
        const fieldInfo = Config.getDBFieldsMap()[field];
        if (fieldInfo) {
          if (fieldInfo.type === 'ip') {
            sort.unmapped_type = 'ip';
          } else if (fieldInfo.type === 'integer') {
            sort.unmapped_type = 'long';
          } else if (fieldInfo.type === 'seconds' || fieldInfo.type === 'date') {
            sort.unmapped_type = 'date';
          } else if (fieldInfo.type === 'float') {
            sort.unmapped_type = 'float';
          }
        }
        // Every session has firstPacket and lastPacket so missing changes nothing for them,
        // and a missing of _first stops the db from skipping shards that can't be in the top hits
        if (field !== 'firstPacket' && field !== 'lastPacket') {
          sort.missing = (parts[1] === 'asc' ? '_last' : '_first');
        }
        query.sort.push({ [field]: sort });
      }

      return;
    }

    // Old Method
    if (!(parseInt(info.iSortingCols, 10) > 0)) {
      addSortDefault();
      return;
    }

    if (!query.sort) {
      query.sort = [];
    }

    // Cap so the loop can't be driven by a huge user supplied count
    const ilen = Math.min(parseInt(info.iSortingCols, 10), 100);
    for (let i = 0; i < ilen; i++) {
      if (!info['iSortCol_' + i] || !info['sSortDir_' + i] || !info['mDataProp_' + info['iSortCol_' + i]]) {
        continue;
      }

      const obj = {};
      const field = info['mDataProp_' + info['iSortCol_' + i]];
      obj[field] = { order: info['sSortDir_' + i] };
      query.sort.push(obj);
    }
  }

  // --------------------------------------------------------------------------
  /**
   * Adds the view search expression to the elasticsearch query
   * @ignore
   * @name addViewToQuery
   * @param {object} req - the client request
   * @param {object} query - the elasticsearch query that has been partially built already by buildSessionQuery
   * @param {object|null} queryOverride - override the client query with overriding query
   * @param {object} yy - the parser state for this request
   */
  static async #addViewToQuery (req, query, queryOverride, yy) {
    // queryOverride can supersede req.query if specified
    const reqQuery = queryOverride || req.query;

    try {
      const roles = [...await req.user.getRoles()];

      const view = await Db.getViewByIdOrName(reqQuery.view, req.user.userId, roles);

      if (!view) {
        console.log(`ERROR - User does not have permission to access this view or the view doesn't exist: ${reqQuery.view}`);
        throw new QueryError('Can\'t find view', 'cantFindView');
      }

      try {
        const viewExpression = BuildQuery.parse(view.expression, yy);
        query.query.bool.filter.push(viewExpression);
        return;
      } catch (err) {
        console.log(`ERROR - View expression (%s) doesn't compile -`, ArkimeUtil.sanitizeStr(reqQuery.view), util.inspect(err, false, 50));
        throw err;
      }
    } catch (err) {
      console.log(`ERROR - Can't find view (%s) -`, ArkimeUtil.sanitizeStr(reqQuery.view), util.inspect(err, false, 50));
      throw err;
    }
  }

  // ----------------------------------------------------------------------------
  /* This method collapses cascading bool should/must into one. I couldn't figure
   * out how to do this in jison.
   */
  static #collapseQuery (query) {
    function newArray (items, kind) {
      let newItems = [];
      const len = items.length;

      for (let i = 0; i < len; i++) {
        if (items[i].bool && items[i].bool[kind]) {
          newItems = newItems.concat(items[i].bool[kind]);
        } else {
          newItems.push(items[i]);
        }
      }
      return newItems;
    }

    if (query?.bool?.should?.length === 1) {
      query = query.bool.should[0];
    }

    if (isValueList(query)) { return; }
    for (const prop in query) {
      if (prop === 'bool') {
        if (query.bool?.must_not?.bool?.should) {
          // must_not: { - when just NOTing one thing
          query.bool.must_not = query.bool.must_not.bool.should;
          BuildQuery.#collapseQuery(query);
        } else if (query.bool?.must_not?.length > 0) {
          // We can collapse must_not: should:, but not must_not: must_not: since that is a double negative
          const len = query.bool.must_not.length;
          const newItems = newArray(query.bool.must_not, 'should');
          query.bool.must_not = newItems;
          if (newItems.length !== len) {
            BuildQuery.#collapseQuery(query);
          } else {
            BuildQuery.#collapseQuery(query.bool.must_not);
          }
        } else if (query.bool?.should?.length > 0) {
          // Collapse should: should:
          const len = query.bool.should.length;
          const newItems = newArray(query.bool.should, 'should');
          query.bool.should = newItems;
          if (newItems.length !== len) {
            BuildQuery.#collapseQuery(query);
          } else {
            BuildQuery.#collapseQuery(query.bool.should);
          }
        } else if (query.bool?.filter?.length > 0) {
          // Collapse filter: filter:
          const len = query.bool.filter.length;
          const newItems = newArray(query.bool.filter, 'filter');
          query.bool.filter = newItems;
          if (newItems.length !== len) {
            BuildQuery.#collapseQuery(query);
          } else {
            BuildQuery.#collapseQuery(query.bool.filter);
          }
        } else {
          // Just recurse
          BuildQuery.#collapseQuery(query.bool);
        }
      } else if (typeof query[prop] === 'object') {
        BuildQuery.#collapseQuery(query[prop]);
      }
    }
  }

  // ----------------------------------------------------------------------------
  /**
   * A dashboard's own expression (its filter, controls and widget filters)
   * parsed with only the system shortcuts the user can see, so a user's
   * shortcut of the same name can't change what a dashboard shows
   * @ignore
   */
  static #parseDashboardExpression (expression, yy) {
    const all = yy.shortcuts;
    let shortcuts = all;
    // Until db.pl upgrade 91 marks them no shortcut is a system one, so dashboards use them all
    const schemaVersion = User.getSchemaVersion();
    if (schemaVersion === undefined || schemaVersion >= 91) {
      shortcuts = Object.fromEntries(Object.entries(all).filter(([, s]) => s._source?.system));
    }
    try {
      return BuildQuery.parse(expression, { ...yy, shortcuts });
    } catch (e) {
      const shortcutName = e?.i18n === 'api.query.shortcutNotFound' ? e.i18nParams?.shortcut : undefined;
      if (shortcutName && Object.hasOwn(all, shortcutName)) {
        const shortcut = `$${shortcutName}`;
        throw new QueryError(`${shortcut} is not a system shortcut, dashboards only use system shortcuts`, 'notSystemShortcut', { shortcut });
      }
      throw e;
    }
  }

  // --------------------------------------------------------------------------
  /**
   * A dashboard's expression as a query filter, with the system shortcuts
   * the user can see but none of their forced expressions, views or time
   * limits, to AND onto a query build made: eg a system dashboard's filter,
   * to see whether any session of a search matches it.
   * @param {object} req - the request, for its user's shortcuts
   * @param {string} expression - the dashboard's expression
   * @returns {Promise<object>} the filter; throws when it doesn't parse
   */
  static async expressionFilter (req, expression) {
    let shortcuts;
    try {
      shortcuts = await Db.getShortcutsCache(req.user);
    } catch (err) {
      console.log('ERROR - fetching shortcuts cache for an expression filter', util.inspect(err, false, 50));
    }
    const yy = {
      views: {},
      fieldsMap: Config.getFieldsMap(),
      dbFieldsMap: Config.getDBFieldsMap(),
      prefix: internals.prefix,
      emailSearch: true,
      shortcuts: shortcuts || {},
      defaultShortcuts: internals.defaultShortcuts,
      shortcutTypeMap: internals.shortcutTypeMap
    };
    const filter = [BuildQuery.#parseDashboardExpression(expression, yy)];
    const err = await BuildQuery.lookupQueryItems(filter);
    if (err) { throw err; }
    return filter[0];
  }

  // ----------------------------------------------------------------------------
  /* This method fixes up parts of the query that jison builds to what ES actually
   * understands.  This includes using the collapse function and the filename mapping.
   */
  static async lookupQueryItems (query) {
    BuildQuery.#collapseQuery(query);
    if (Config.getBool('multiES', false)) {
      return;
    }

    let err;

    async function doProcess (obj, item) {
      // console.log("\nprocess:\n", item, obj, typeof obj[item], "\n");
      if (item === 'fileand' && typeof obj[item] === 'string') {
        const fileName = obj.fileand;
        delete obj.fileand;
        const files = await Db.fileNameToFiles(fileName);
        if (files === null || files.length === 0) {
          err = new QueryError("File '" + fileName + "' not found", 'fileNotFound', { file: fileName });
        } else if (files.total > files.length) {
          err = new QueryError(`File '${fileName}' matches ${files.total} files, only ${files.length} can be searched`, 'tooManyFiles', { file: fileName, total: files.total, count: files.length });
        } else if (files.length > 1) {
          // A node's files are one terms, a clause per file runs into the db's clause limit
          const nodes = new Map();
          for (const file of files) {
            if (!nodes.has(file.node)) { nodes.set(file.node, []); }
            nodes.get(file.node).push(file.num);
          }
          const ors = [];
          for (const [node, nums] of nodes) {
            ors.push({ bool: { filter: [{ term: { node } }, nums.length === 1 ? { term: { fileId: nums[0] } } : { terms: { fileId: nums } }] } });
          }
          obj.bool = ors.length === 1 ? ors[0].bool : { should: ors };
        } else {
          obj.bool = { filter: [{ term: { node: files[0].node } }, { term: { fileId: files[0].num } }] };
        }
      } else if (item === 'field' && obj.field === 'fileand') {
        obj.field = 'fileId';
      } else if (typeof obj[item] === 'object') {
        await convert(obj[item]);
      }
    }

    async function convert (obj) {
      if (isValueList(obj)) { return; }
      for (const item in obj) {
        await doProcess(obj, item);
      }
    }

    await convert(query);

    return err;
  }

  // --------------------------------------------------------------------------
  /**
   * Parse an expression. The parser keeps its state in a global that every request
   * shares, so always set it here, with no await before the parse.
   * @ignore
   * @param {string} expression - the expression
   * @param {object} yy - the parser state: what this user can search and their shortcuts
   * @returns {object} - the ES query, throws if the expression doesn't compile
   */
  static parse (expression, yy) {
    arkimeparser.parser.yy = { ...yy, cost: { total: 0 } }; // the views in it count too
    return arkimeparser.parse(expression);
  }

  // --------------------------------------------------------------------------
  /**
   * Parse a user's forced expressions, their own and their roles'. An admin set them, so assume email search ok
   * and don't let a $name* in it match shortcuts the user can create or change.
   * @ignore
   * @param {User} user - the user with the forced expressions
   * @param {object} yy - the parser state for the user
   * @returns {object[]} - an ES query for each, all have to match, throws if one doesn't compile
   */
  static parseForced (user, yy) {
    const forcedYY = {
      ...yy,
      emailSearch: true,
      wildcardShortcut: ({ _source: shortcut }) => shortcut.userId !== user.userId && !user.hasRole(shortcut.editRoles ?? [])
    };
    return user.getExpressions().map(expression => BuildQuery.parse(expression, forcedYY));
  }

  // --------------------------------------------------------------------------
  /**
   * Returns the ES query for the user's forced expression, or undefined when
   * they don't have one. For endpoints that build their own query instead of
   * going through build(). Throws if the expression doesn't compile.
   * @ignore
   * @param {object} req - the client request
   * @returns {Promise} - resolves with the ES query or undefined
   */
  static async userExpressionQuery (req) {
    if (req.user.getExpressions().length === 0) { return undefined; }

    let shortcuts;
    try {
      shortcuts = await Db.getShortcutsCache(req.user);
    } catch (err) {
      console.log('ERROR - fetching shortcuts cache when building forced expression query', util.inspect(err, false, 50));
    }

    const queries = BuildQuery.parseForced(req.user, {
      views: req.user.views,
      fieldsMap: Config.getFieldsMap(),
      dbFieldsMap: Config.getDBFieldsMap(),
      prefix: internals.prefix,
      shortcuts: shortcuts || {},
      defaultShortcuts: internals.defaultShortcuts,
      shortcutTypeMap: internals.shortcutTypeMap
    });
    const err = await BuildQuery.lookupQueryItems(queries);
    if (err) { throw err; }
    return queries.length === 1 ? queries[0] : { bool: { filter: queries } };
  }

  // --------------------------------------------------------------------------
  /**
   * Builds the session query based on req.query (Promise version)
   * @ignore
   * @name buildPromise
   * @param {object} req - the client request
   * @param {object|null} queryOverride=null - override the client query with overriding query
   * @returns {Promise} - resolves with {query, indices}
   */
  static buildPromise (req, queryOverride = null) {
    return new Promise((resolve, reject) => {
      BuildQuery.build(req, (err, query, indices) => {
        if (err) {
          reject(err);
        } else {
          resolve({ query, indices });
        }
      }, queryOverride);
    });
  }

  // --------------------------------------------------------------------------
  /**
   * Builds the session query based on req.query
   * @ignore
   * @name build
   * @param {object} req - the client request
   * @param {function} buildCb - the callback to call when building the query is complete
   * @param {object|null} queryOverride=null - override the client query with overriding query
   */
  static async build (req, buildCb, queryOverride = null) {
    // build is async, so anything it throws rejects a promise no caller is
    // listening to: buildPromise only ever settles from this callback, and the
    // plain callback callers never see the rejection either. The request then
    // never gets a response and holds its socket until the server timeout, so
    // turn a throw into the error the callers already know how to report.
    let called = false;
    const buildCbOnce = (err, query, indices) => {
      if (called) { return undefined; } // a throwing buildCb must not re-enter
      called = true;
      return buildCb(err, query, indices);
    };

    try {
      return await BuildQuery.#build(req, buildCbOnce, queryOverride);
    } catch (err) {
      return buildCbOnce(err, {});
    }
  }

  // --------------------------------------------------------------------------
  static async #build (req, buildCb, queryOverride = null) {
    // validate time limit is not exceeded
    let timeLimitExceeded = false;
    const timeLimit = req.user.getTimeLimit(); // role-aggregated, not just req.user.timeLimit

    // queryOverride can supersede req.query if specified
    const reqQuery = queryOverride || req.query;

    // determineQueryTimes calculates startTime, stopTime, and interval from reqQuery
    const startAndStopParams = BuildQuery.determineQueryTimes(reqQuery);
    if (startAndStopParams[0] !== undefined) {
      reqQuery.startTime = startAndStopParams[0];
    }
    if (startAndStopParams[1] !== undefined) {
      reqQuery.stopTime = startAndStopParams[1];
    }

    const interval = startAndStopParams[2];

    // Check the window determineQueryTimes resolved, the one the query uses, so
    // date=-1.0, segments=all and bad times can't slip past a hand rolled check
    if (timeLimit) {
      const [startSec, stopSec] = startAndStopParams;
      if (startSec === null || !Number.isFinite(startSec) || !Number.isFinite(stopSec) || (stopSec - startSec) / 3600 > timeLimit) {
        timeLimitExceeded = true;
      }
    }

    if (timeLimitExceeded) {
      console.log(`${req.user.userName} trying to exceed time limit: ${timeLimit} hours`);
      return buildCb(new QueryError(`User time limit (${timeLimit} hours) exceeded`, 'timeLimit', { hours: timeLimit }), {});
    }

    const limit = Math.min(Config.getInt('maxSessionsQueried', 2000000), +reqQuery.length || 100);

    const query = {
      from: reqQuery.start || 0,
      size: limit,
      timeout: internals.esQueryTimeout,
      query: { bool: { filter: [] } }
    };

    if (query.from === 0) {
      delete query.from;
    }

    if (reqQuery.strictly === 'true') {
      reqQuery.bounding = 'both';
    }

    if ((reqQuery.date && parseFloat(reqQuery.date) === -1) ||
        (reqQuery.segments && reqQuery.segments === 'all')) {
      // interval is already assigned above from result of determineQueryTimes

    } else if (reqQuery.startTime !== undefined && Number.isFinite(reqQuery.stopTime)) {
      switch (reqQuery.bounding) {
      case 'first':
        query.query.bool.filter.push({ range: { firstPacket: { gte: reqQuery.startTime * 1000, lte: reqQuery.stopTime * 1000 } } });
        break;
      default:
      case 'last':
        query.query.bool.filter.push({ range: { lastPacket: { gte: reqQuery.startTime * 1000, lte: reqQuery.stopTime * 1000 } } });
        break;
      case 'both':
        query.query.bool.filter.push({ range: { firstPacket: { gte: reqQuery.startTime * 1000 } } });
        query.query.bool.filter.push({ range: { lastPacket: { lte: reqQuery.stopTime * 1000 } } });
        break;
      case 'either':
        query.query.bool.filter.push({ range: { firstPacket: { lte: reqQuery.stopTime * 1000 } } });
        query.query.bool.filter.push({ range: { lastPacket: { gte: reqQuery.startTime * 1000 } } });
        break;
      case 'database':
        query.query.bool.filter.push({ range: { '@timestamp': { gte: reqQuery.startTime * 1000, lte: reqQuery.stopTime * 1000 } } });
        break;
      }
    } else {
      switch (reqQuery.bounding) {
      case 'first':
        query.query.bool.filter.push({ range: { firstPacket: { gte: reqQuery.startTime * 1000 } } });
        break;
      default:
      case 'both':
      case 'last':
        query.query.bool.filter.push({ range: { lastPacket: { gte: reqQuery.startTime * 1000 } } });
        break;
      case 'either':
        query.query.bool.filter.push({ range: { firstPacket: { lte: reqQuery.stopTime * 1000 } } });
        query.query.bool.filter.push({ range: { lastPacket: { gte: reqQuery.startTime * 1000 } } });
        break;
      case 'database':
        query.query.bool.filter.push({ range: { '@timestamp': { gte: reqQuery.startTime * 1000 } } });
        break;
      }
    }

    if (reqQuery.facets === 'true' || parseInt(reqQuery.facets) === 1 || reqQuery.map === 'true' || reqQuery.map === true) {
      query.aggregations = {};

      // only add map aggregations if requested
      if (reqQuery.map === 'true' || reqQuery.map === true) {
        query.aggregations = {
          mapG1: { terms: { field: 'source.geo.country_iso_code', size: 1000, min_doc_count: 1 } },
          mapG2: { terms: { field: 'destination.geo.country_iso_code', size: 1000, min_doc_count: 1 } },
          mapG3: { terms: { field: 'http.xffGEO', size: 1000, min_doc_count: 1 } }
        };
      }

      // add the dbHisto aggregation for timeline data if requested
      if (reqQuery.facets === 'true' || parseInt(reqQuery.facets) === 1) {
        query.aggregations.dbHisto = { aggregations: {} };

        const filters = ViewerUtils.timelineFilters(req, reqQuery);
        for (let i = 0; i < filters.length; i++) {
          const filter = filters[i];

          // Will also grab src/dst of these options instead to show on the timeline
          switch (filter) {
          case 'network.packets':
          case 'totPackets':
            query.aggregations.dbHisto.aggregations['source.packets'] = { sum: { field: 'source.packets' } };
            query.aggregations.dbHisto.aggregations['destination.packets'] = { sum: { field: 'destination.packets' } };
            break;
          case 'network.bytes':
          case 'totBytes':
            query.aggregations.dbHisto.aggregations['source.bytes'] = { sum: { field: 'source.bytes' } };
            query.aggregations.dbHisto.aggregations['destination.bytes'] = { sum: { field: 'destination.bytes' } };
            break;
          case 'totDataBytes':
            query.aggregations.dbHisto.aggregations['client.bytes'] = { sum: { field: 'client.bytes' } };
            query.aggregations.dbHisto.aggregations['server.bytes'] = { sum: { field: 'server.bytes' } };
            break;
          default:
            query.aggregations.dbHisto.aggregations[filter] = { sum: { field: filter } };
          }
        }

        // a SPI Graph percentile of its metric, one per time bucket
        if (req.metricPercentile) {
          const pct = req.metricPercentile;
          Object.assign(query.aggregations.dbHisto.aggregations, ViewerUtils.percentileAggs(pct.key, pct.field, pct.percent));
        }

        let histoField;
        switch (reqQuery.bounding) {
        case 'first':
          histoField = 'firstPacket';
          break;
        case 'database':
          histoField = '@timestamp';
          break;
        default:
          histoField = 'lastPacket';
          break;
        }

        if (reqQuery.spanning === 'true' || reqQuery.spanning === true) {
          histoField = 'packetRange';
        }

        query.aggregations.dbHisto.histogram = { field: histoField, interval: interval * 1000, min_doc_count: 1 };

        // the hour of week fold places each bucket by its start, so start the
        // buckets on the timezone's hours (Asia/Kolkata's are on the half hour)
        if (reqQuery.interval === 'hourOfWeek') {
          const tz = ViewerUtils.hourOfWeekTimezone(reqQuery.timezone);
          const offset = ViewerUtils.hourOfWeekOffsetMs(tz, (reqQuery.startTime || Date.now() / 1000) * 1000);
          if (offset) { query.aggregations.dbHisto.histogram.offset = offset; }
        }
      }
    }

    BuildQuery.#addSortToQuery(query, reqQuery, 'firstPacket');

    let shortcuts;
    try { // try to fetch shortcuts
      shortcuts = await Db.getShortcutsCache(req.user);
    } catch (err) { // don't need to do anything, there will just be no
      // shortcuts sent to the parser. but still log the error.
      console.log('ERROR - fetching shortcuts cache when building sessions query', util.inspect(err, false, 50));
    }

    // always complete building the query regardless of shortcuts
    let err;
    const yy = {
      views: req.user.views,
      fieldsMap: Config.getFieldsMap(),
      dbFieldsMap: Config.getDBFieldsMap(),
      prefix: internals.prefix,
      emailSearch: req.user.getPermission('emailSearch') === true,
      shortcuts: shortcuts || {},
      defaultShortcuts: internals.defaultShortcuts,
      shortcutTypeMap: internals.shortcutTypeMap
    };

    if (reqQuery.expression) {
      if (!ArkimeUtil.isString(reqQuery.expression)) {
        err = new QueryError('Expression needs to be a string', 'expressionNotString');
      } else {
        // reqQuery.expression = reqQuery.expression.replace(/\\/g, "\\\\");
        try {
          query.query.bool.filter.push(BuildQuery.parse(reqQuery.expression, yy));
        } catch (e) {
          err = e;
        }
      }
    }

    if (!err && reqQuery.dashboardExpression) {
      if (!ArkimeUtil.isString(reqQuery.dashboardExpression)) {
        err = 'Dashboard expression needs to be a string';
      } else {
        try {
          query.query.bool.filter.push(BuildQuery.#parseDashboardExpression(reqQuery.dashboardExpression, yy));
        } catch (e) {
          err = e;
        }
      }
    }

    if (!err && reqQuery.view !== undefined && reqQuery.view !== '') {
      try {
        await BuildQuery.#addViewToQuery(req, query, queryOverride, yy);
      } catch (e) {
        err = e;
      }
    }

    if (!err && req.user.getExpressions().length > 0) {
      try {
        query.query.bool.filter.push(...BuildQuery.parseForced(req.user, yy));
      } catch (e) {
        console.log('ERROR - Forced expression (%s) doesn\'t compile -', req.user.getExpression(), e);
        err = e;
      }
    }

    const lerr = await BuildQuery.lookupQueryItems(query.query.bool.filter);
    req._arkimeESQuery = JSON.stringify(query);

    if (reqQuery.date === '-1' || // An all query
        Config.getBool('queryAllIndices', Config.getBool('multiES', false))) { // queryAllIndices (default: multiES)
      req._arkimeESQueryIndices = Db.fixIndex(Db.getSessionIndices());
      return buildCb(err ?? lerr, query, req._arkimeESQueryIndices); // Then we just go against all indices for a slight overhead
    }

    const indices = await Db.getIndices(reqQuery.startTime, reqQuery.stopTime, reqQuery.bounding, Config.get('rotateIndex', 'daily'), Config.getArray('queryExtraIndices', ''));
    if (indices.length > 3000) { // Will url be too long
      req._arkimeESQueryIndices = Db.fixIndex(Db.getSessionIndices());
    } else {
      req._arkimeESQueryIndices = indices;
    }

    return buildCb(err ?? lerr, query, req._arkimeESQueryIndices);
  }

  // -------------------------------------------------------------------------
  // determineQueryTimes(reqQuery)
  //
  // Returns [startTimeSec, stopTimeSec, interval] using values from
  // reqQuery.date, reqQuery.startTime, reqQuery.stopTime, reqQuery.interval,
  // and reqQuery.segments.
  //
  // This code was factored out from buildSessionQuery.
  // -------------------------------------------------------------------------
  static determineQueryTimes (reqQuery) {
    let startTimeSec = null;
    let stopTimeSec = null;
    let interval;

    if (Config.debug) {
      console.log('determineQueryTimes <-', reqQuery);
    }

    // A non-finite date like -Infinity is as bad as a non-numeric one
    if (reqQuery.date && !Number.isFinite(parseFloat(reqQuery.date))) {
      reqQuery.date = '-1';
    }

    function toInterval (diff) {
      if (diff < 1000) {
        return 1; // second
      } else if (diff <= 60 * 10000) {
        return 60; // minute
      } else if (diff <= 60 * 60 * 10000) {
        return 60 * 60; // hour
      } else {
        return 24 * 60 * 60; // day
      }
    }

    if ((reqQuery.date && parseFloat(reqQuery.date) === -1) ||
        (reqQuery.segments && reqQuery.segments === 'all')) {
      if (reqQuery.spanning === 'true' || reqQuery.spanning === true) {
        interval = 60 * 60 * 24; // Day to be safe
      } else {
        interval = 60 * 60; // Hour to be safe
      }
    } else if ((reqQuery.startTime !== undefined) && (reqQuery.stopTime !== undefined)) {
      // numbers are fine, they always pass the digits test below and never
      // reach replace. A repeated query param arrives as an array, which does
      // not, and has no replace
      for (const field of ['startTime', 'stopTime']) {
        if (!ArkimeUtil.isString(reqQuery[field]) && typeof reqQuery[field] !== 'number') {
          throw new Error(`${field} must be a string or number`);
        }
      }

      if (!/^-?[0-9]+$/.test(reqQuery.startTime)) {
        startTimeSec = Date.parse(reqQuery.startTime.replace('+', ' ')) / 1000;
      } else {
        startTimeSec = parseInt(reqQuery.startTime, 10);
      }

      if (!/^-?[0-9]+$/.test(reqQuery.stopTime)) {
        stopTimeSec = Date.parse(reqQuery.stopTime.replace('+', ' ')) / 1000;
      } else {
        stopTimeSec = parseInt(reqQuery.stopTime, 10);
      }

      interval = toInterval(stopTimeSec - startTimeSec);
    } else {
      const queryDate = reqQuery.date || 1;
      // One clock read, two could straddle a second and make the window 1s wider
      // than asked, which trips a timeLimit equal to date
      stopTimeSec = Math.floor(Date.now() / 1000);
      startTimeSec = stopTimeSec - 60 * 60 * parseFloat(queryDate);

      interval = toInterval(60 * 60 * parseFloat(queryDate));
    }

    switch (reqQuery.interval) {
    case 'second':
      interval = 1;
      break;
    case 'minute':
      interval = 60;
      break;
    case 'hour':
      interval = 60 * 60;
      break;
    case 'day':
      interval = 60 * 60 * 24;
      break;
    case 'week':
      interval = 60 * 60 * 24 * 7;
      break;
    case 'hourOfWeek':
      // hour buckets, folded by weekday and hour into a week by graphMerge
      interval = 60 * 60;
      break;
    }

    if (Config.debug) {
      console.log('determineQueryTimes ->', 'startTimeSec', startTimeSec, 'stopTimeSec', stopTimeSec, 'interval', interval);
    }

    return [startTimeSec, Math.floor(stopTimeSec), interval];
  }
}

module.exports = BuildQuery;
