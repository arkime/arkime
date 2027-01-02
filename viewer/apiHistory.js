/******************************************************************************/
/* apiHistory.js -- api calls for history tab
 *
 * Copyright Yahoo Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const Db = require('./db.js');
const util = require('util');
const ArkimeUtil = require('../common/arkimeUtil');
const ArkimeDb = require('../common/arkimeDb');
const WhereExpression = require('../common/whereExpression');

// The history search expression fields, the types are in common/whereExpression.js
// admin: only admins can search it, everyone else never sees it
// db.pl maps range, queryTime and recordsReturned as integer
const INT_MAX = 2147483647;
const FIELDS = {
  user: { db: ['userId'], type: 'str' },
  api: { db: ['api'], type: 'str' },
  method: { db: ['method'], type: 'str' },
  page: { db: ['uiPage'], type: 'str' },
  expression: { db: ['expression'], type: 'text' },
  view: { db: ['view.name'], type: 'text' },
  'view.expression': { db: ['view.expression'], type: 'text' },
  query: { db: ['query'], type: 'text' },
  range: { db: ['range'], type: 'int', max: INT_MAX },
  'query.time': { db: ['queryTime'], type: 'int', max: INT_MAX },
  'records.returned': { db: ['recordsReturned'], type: 'int', max: INT_MAX },
  'records.filtered': { db: ['recordsFiltered'], type: 'int' },
  'records.total': { db: ['recordsTotal'], type: 'int' },
  'forced.expression': { db: ['forcedExpression'], type: 'text', admin: true }
};
const USER_FIELDS = Object.fromEntries(Object.entries(FIELDS).filter(([, info]) => !info.admin));

// The db fields a history list can sort by or ask exists of
const DB_FIELDS = new Set(['timestamp', ...Object.values(FIELDS).flatMap(info => info.db)]);
const ADMIN_DB_FIELDS = new Set(Object.values(FIELDS).filter(info => info.admin).flatMap(info => info.db));

// The fields a plain text search (no == != < >) looks in
const TEXT_FIELDS = ['expression', 'userId', 'api', 'view.name', 'view.expression'];

function okField (field, isAdmin) {
  return DB_FIELDS.has(field) && (isAdmin || !ADMIN_DB_FIELDS.has(field));
}

class HistoryAPIs {
  static FIELDS = FIELDS;

  // --------------------------------------------------------------------------
  /**
   * The where for a history search's user and time range
   * @ignore
   */
  static #baseWhere (req, isAdmin) {
    const and = [];

    let userId;
    if (isAdmin) { // user is an admin, they can view all history items
      // if the admin has requested a specific user
      if (ArkimeUtil.isString(req.query.userId)) { userId = req.query.userId; }
    } else { // user isn't an admin, so they can only view their own history items
      userId = req.user.userId;
    }

    if (userId) { // filter on userId, admins can use * and ?
      and.push({ userId: isAdmin ? { $wildcard: userId } : userId });
    }

    // filter history table by a time range
    if (req.query.startTime && req.query.stopTime) {
      const time = (t) => /^[0-9]+$/.test(t) ? parseInt(t, 10) : Date.parse(String(t).replace('+', ' ')) / 1000;
      const startTime = time(req.query.startTime);
      const stopTime = time(req.query.stopTime);
      if (!isNaN(startTime) && !isNaN(stopTime)) {
        and.push({ timestamp: { $gte: startTime, $lte: stopTime } });
      }
    }

    return and;
  }

  // --------------------------------------------------------------------------
  /**
   * The where for a history search expression. One with no == != < or > is
   * plain text, found anywhere in the expression, user, api or view.
   * @ignore
   */
  static expressionWhere (expression, isAdmin) {
    if (!ArkimeUtil.isString(expression) || expression.trim() === '') { return undefined; }
    if (!/==|!=|<|>/.test(expression)) {
      const text = expression.trim();
      return { $or: TEXT_FIELDS.map(field => ({ [field]: { $contains: text } })) };
    }
    return WhereExpression.parse(expression, isAdmin ? FIELDS : USER_FIELDS);
  }
  // --------------------------------------------------------------------------
  // APIs
  // --------------------------------------------------------------------------
  /**
   * The history object to describe user client requests.
   *
   * @typedef History
   * @type {object}
   * @param {string} uiPage - The client application page that the user accessed to make the request.
   * @param {string} userId - The ID of the user that made the request.
   * @param {string} method - The HTTP method that the request used.
   * @param {string} api - The API endpoint of the request.
   * @param {string} expression - The sessions search expression used in the request.
   * @param {ArkimeView} view - The view applied to the request.
   * @param {number} timestamp - The time that the request was made. Format is seconds since Unix EPOCH.
   * @param {number} range - The date range of the request. Range is described in hours, -1 means all.
   * @param {string} query - The query parameters of the request.
   * @param {number} queryTime - The time it took for the response to be returned after the request was issued.
   * @param {number} recordsTotal - The total number of items in the data set.
   * @param {number} recordsFiltered - The number of items returned from searching the dataset (before paging).
   * @param {number} recordsReturned - The number of items returned in the response (after paging).
   * @param {object} body - The request body.
   * @param {string} forcedExpression - The expression applied to the search as a result of a user's forced expression. Only visible to admins, normal users cannot see their forced expressions.
   */

  // --------------------------------------------------------------------------
  /**
   * GET - /api/histories
   *
   * Retrieves a list of histories, or user client requests to the APIs.
   * @name /histories
   * @param {number} date=1 - The number of hours of data to return (-1 means all data). Defaults to 1.
   * @param {number} startTime - If the date parameter is not set, this is the start time of data to return. Format is seconds since Unix EPOCH.
   * @param {number} stopTime  - If the date parameter is not set, this is the stop time of data to return. Format is seconds since Unix EPOCH.
   * @param {string} expression - The history search expression, like api == /api/sessions && query.time > 1000. One with no == != < or > is text to find in the expression, user, api or view.
   * @param {string} searchTerm - The search text to filter the history list by.
   * @param {number} length=1000 - The number of items to return. Defaults to 1,000.
   * @param {number} start=0 - The entry to start at. Defaults to 0.
   * @param {string} sortField=timestamp - The field to sort the results by.
   * @param {string} desc=true - Whether to sort the results descending or ascending. Default is descending.
   * @param {string} userId - The ID of a user to request history results for. Admin can retrieve all users. Normal users can only retrieve their own.
   * @returns {History[]} data - The list of history results.
   * @returns {number} recordsTotal - The total number of history results stored.
   * @returns {number} recordsFiltered - The number of history items matching query.
   */
  static async getHistories (req, res) {
    try {
      const isAdmin = req.user.hasRole('arkimeAdmin');
      // a user that isn't an admin can only view their own history items
      if (!isAdmin && req.query.userId && req.query.userId !== req.user.userId) {
        return res.serverError(403, 'Need admin privileges', 'api.history.needAdminPrivileges');
      }

      const sortField = okField(req.query.sortField, isAdmin) ? req.query.sortField : 'timestamp';
      const params = {
        sort: { [sortField]: req.query.desc === 'true' ? 'desc' : 'asc' },
        from: +req.query.start || 0,
        size: Math.min(Math.max(+req.query.length || 1000, 0), 10000)
      };

      const and = HistoryAPIs.#baseWhere(req, isAdmin);

      let where;
      try {
        where = HistoryAPIs.expressionWhere(req.query.expression, isAdmin);
      } catch (err) {
        if (err.status === 400) { return res.serverError(400, err.message); }
        throw err;
      }
      if (where) { and.push(where); }

      if (ArkimeUtil.isString(req.query.searchTerm)) { // apply search term across whitelisted fields only
        and.push({ $or: TEXT_FIELDS.map(field => ({ [field]: { $contains: req.query.searchTerm } })) });
      }

      if (ArkimeUtil.isString(req.query.api)) { // filter on api endpoint
        and.push({ api: { $contains: req.query.api } });
      }

      if (ArkimeUtil.isString(req.query.exists)) {
        // each one is a subquery over every history row, the page has a handful of columns
        for (const field of [...new Set(req.query.exists.split(','))].slice(0, 20)) {
          if (okField(field, isAdmin)) {
            and.push(ArkimeDb.userWhere({ [field]: { $exists: true } }));
          }
        }
      }

      params.where = { $and: and };

      const [histories, total] = await Promise.all([
        Db.searchHistory(params, req.query.cluster),
        Db.countHistory(req.query.cluster)
      ]);

      const results = { total: histories.total, results: [] };
      for (const hit of histories.data) {
        const item = hit.doc;
        item.id = hit.id;
        item.index = hit.index;
        if (!isAdmin) {
          // remove forced expression and es query for reqs made by nonadmin users
          item.forcedExpression = undefined;
          item.esQuery = undefined;
        }
        results.results.push(item);
      }

      res.json({
        data: results.results,
        recordsTotal: total,
        recordsFiltered: results.total
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/histories`, util.inspect(err, false, 50));
      return res.serverError(500, 'Error retrieving history', 'api.history.retrieveFailed');
    }
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/histories/values
   *
   * The most common values of a history expression field, for autocomplete.
   * @name /histories/values
   * @param {string} field - The expression field: user, api, method or page.
   * @param {string} autocomplete - Only values containing this, case ignored.
   * @param {number} startTime - Only history from this time on. Format is seconds since Unix EPOCH.
   * @param {number} stopTime - Only history up to this time. Format is seconds since Unix EPOCH.
   * @returns {Array<string>} data - Up to 50 values, most common first.
   */
  static async getHistoryValues (req, res) {
    try {
      const isAdmin = req.user.hasRole('arkimeAdmin');
      const fields = isAdmin ? FIELDS : USER_FIELDS;
      const info = Object.hasOwn(fields, req.query.field) ? fields[req.query.field] : undefined;
      if (!info || info.type !== 'str') {
        return res.serverError(400, 'No values for that field');
      }
      const dbField = info.db[0];
      const and = HistoryAPIs.#baseWhere(req, isAdmin);
      if (ArkimeUtil.isString(req.query.autocomplete) && req.query.autocomplete.length <= 256) {
        and.push({ [dbField]: { $icontains: req.query.autocomplete } });
      }
      const buckets = await Db.aggregateHistory({ where: and.length ? { $and: and } : undefined, groupBy: dbField, size: 50 }, req.query.cluster);
      return res.send({ success: true, data: buckets.map(b => String(b.key)) });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/histories/values`, util.inspect(err, false, 50));
      return res.serverError(500, 'Error retrieving history values', 'api.history.retrieveFailed');
    }
  }

  // --------------------------------------------------------------------------
  /**
   * DELETE - /api/history/:id
   *
   * Deletes a history entry (admin only).
   * @name /history/:id
   * @returns {boolean} success - Whether the delete history operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async deleteHistory (req, res) {
    try {
      if (!await Db.deleteHistory(req.params.id, req.query.cluster)) {
        return res.serverError(404, 'History item not found', 'api.history.notFound');
      }
      return res.json({
        success: true,
        text: 'Deleted history item successfully',
        i18n: 'api.history.deletedSuccessfully'
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/history/%s`, ArkimeUtil.sanitizeStr(req.params.id), util.inspect(err, false, 50));
      return res.serverError(500, 'Error deleting history item', 'api.history.deleteFailed');
    }
  }
}

module.exports = HistoryAPIs;
