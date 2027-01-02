/* apiViews.js -- api calls for views
 *
 * Copyright Yahoo Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const Db = require('./db');
const util = require('util');
const User = require('../common/user');
const ViewerUtils = require('./viewerUtils');
const ArkimeUtil = require('../common/arkimeUtil');

class ViewAPIs {
  // --------------------------------------------------------------------------
  // HELPERS
  // --------------------------------------------------------------------------
  /**
   * Retrieves Arkime views that a user can view.
   */
  static async getViews (req) {
    const user = req.settingUser;
    if (!user) { return { data: [], recordsTotal: 0, recordsFiltered: 0 }; }

    const roles = [...await user.getRoles()]; // es requires an array for terms search

    const allowedViewsSortFields = { name: 1, expression: 1, created: 1 };
    const params = {
      user: user.userId,
      roles,
      all: req.query.all && roles.includes('arkimeAdmin'),
      sortField: allowedViewsSortFields[req.query.sort] ? req.query.sort : 'name',
      sortOrder: req.query.desc === 'true' ? 'desc' : 'asc',
      from: req.query.start || 0,
      size: req.query.length || 50,
      searchTerm: req.query.searchTerm
    };

    const { data: views, total: recordsFiltered } = await Db.searchViews(params);
    const recordsTotal = await Db.numberOfViews({ ...params, searchTerm: undefined });

    const results = views.map((view) => {
      const id = view.id;
      const result = view.source;

      if ( // remove sensitive information for users this is shared with
        // (except creator, arkimeAdmin, and editors)
        user.userId !== result.user &&
        !user.hasRole('arkimeAdmin') &&
        !user.hasRole(result.editRoles)) {
        delete result.users;
        delete result.roles;
        delete result.editRoles;
      } else if (result.users) {
        // client expects a string
        result.users = result.users.join(',');
      }

      result.id = id;
      return result;
    });

    return { data: results, recordsTotal, recordsFiltered };
  }

  // --------------------------------------------------------------------------
  // APIs
  // --------------------------------------------------------------------------

  /**
   * A database view that can be applied to any search.
   *
   * @typedef ArkimeView
   * @type {object}
   * @param {string} name - The name of the view.
   * @param {string} expression - The search expression to filter sessions.
   * @param {ArkimeColumnConfig} sessionsColConfig - The Sessions column configuration to apply to the Sessions table when applying the view.
   * @param {string} user - The user ID of the user who created the view.
   * @param {string} users - The list of userIds who have access to use this view.
   * @param {string[]} roles - The list of roles who have access to use this view.
   * @param {string[]} editRoles - The list of roles who have access to edit this view.
   */

  /**
   * GET - /api/views
   *
   * Retrieves Arkime views that a user can view.
   * @name /views
   * @returns {ArkimeView[]} views - A list of views a user has configured or has been shared.
   */
  static async apiGetViews (req, res) {
    const views = await ViewAPIs.getViews(req);
    res.json(views);
  }

  /**
   * POST - /api/view
   *
   * Creates an Arkime view.
   * @name /view
   * @returns {boolean} success - Whether the create view operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   * @returns {ArkimeView} view - The new view data.
   */
  static async apiCreateView (req, res) {
    if (!ArkimeUtil.isString(req.body.name)) {
      return res.serverError(403, 'Missing view name', 'api.views.missingName');
    }

    if (!ArkimeUtil.isString(req.body.expression)) {
      return res.serverError(403, 'Missing view expression', 'api.views.missingExpression');
    }

    if (req.body.roles !== undefined && !ArkimeUtil.isStringArray(req.body.roles)) {
      return res.serverError(403, 'Roles field must be an array of strings', 'api.views.rolesMustBeArray');
    }

    if (req.body.editRoles !== undefined && !ArkimeUtil.isStringArray(req.body.editRoles)) {
      return res.serverError(403, 'Edit roles field must be an array of strings', 'api.views.editRolesMustBeArray');
    }

    if (req.body.users !== undefined && !ArkimeUtil.isString(req.body.users, 0)) {
      return res.serverError(403, 'Users field must be a string', 'api.views.usersMustBeString');
    }

    const user = req.settingUser;

    // comma/newline separated value -> array of values
    let users = ArkimeUtil.commaOrNewlineStringToArray(req.body.users || '');
    users = await User.validateUserIds(users);

    const doc = {
      name: req.body.name,
      expression: req.body.expression,
      user: user.userId,
      users: users.validUsers,
      roles: req.body.roles,
      editRoles: req.body.editRoles
    };

    if (req.body.sessionsColConfig !== undefined) {
      if (typeof req.body.sessionsColConfig !== 'object' || Array.isArray(req.body.sessionsColConfig) || req.body.sessionsColConfig === null) {
        return res.serverError(403, 'sessionsColConfig must be an object', 'api.views.colConfigMustBeObject');
      }
      doc.sessionsColConfig = req.body.sessionsColConfig;
    }

    if (ViewerUtils.tooBigToSave(doc)) {
      return res.serverError(403, `View is too large, the most is ${ViewerUtils.MAX_SAVED_BYTES / 1024}KB`, 'api.views.tooLarge', { max: ViewerUtils.MAX_SAVED_BYTES / 1024 });
    }

    try {
      const id = await ViewerUtils.saveNew(req, `view ${user.userId}`, () => Db.numberOfViewsBy(user.userId), () => Db.createView(doc));
      if (id === undefined) {
        return res.serverError(403, `You can't have more than ${ViewerUtils.MAX_SAVED} views, delete some first`, 'api.views.tooMany', { max: ViewerUtils.MAX_SAVED });
      }
      const view = await Db.getView(id);

      view.id = id;
      view.users = view.users?.join(',') ?? '';

      return res.json({
        success: true,
        view,
        text: 'Created view!',
        i18n: 'api.views.created',
        invalidUsers: ArkimeUtil.safeStr(users.invalidUsers)
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/view (createView)`, util.inspect(err, false, 50));
      return res.serverError(500, 'Error creating view', 'api.views.errorCreating');
    }
  }

  /**
   * DELETE - /api/view/:id
   *
   * Deletes an Arkime view.
   * @name /view/:id
   * @returns {boolean} success - Whether the delete view operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async apiDeleteView (req, res) {
    try {
      await Db.deleteView(req.params.id);
      res.json({
        success: true,
        text: 'Deleted view successfully',
        i18n: 'api.views.deleted'
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/view/%s (deleteView)`, ArkimeUtil.sanitizeStr(req.params.id), util.inspect(err, false, 50));
      return res.serverError(500, 'Error deleting view', 'api.views.errorDeleting');
    }
  }

  /**
   * PUT - /api/view/:id
   *
   * Updates an Arkime view.
   * @name /view/:id
   * @returns {boolean} success - Whether the update view operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async apiUpdateView (req, res) {
    // make sure all the necessary data is included in the body
    if (!ArkimeUtil.isString(req.body.name)) {
      return res.serverError(403, 'Missing view name', 'api.views.missingName');
    }

    if (!ArkimeUtil.isString(req.body.expression)) {
      return res.serverError(403, 'Missing view expression', 'api.views.missingExpression');
    }

    if (req.body.roles !== undefined && !ArkimeUtil.isStringArray(req.body.roles)) {
      return res.serverError(403, 'Roles field must be an array of strings', 'api.views.rolesMustBeArray');
    }

    if (req.body.editRoles !== undefined && !ArkimeUtil.isStringArray(req.body.editRoles)) {
      return res.serverError(403, 'Edit roles field must be an array of strings', 'api.views.editRolesMustBeArray');
    }

    if (req.body.users !== undefined && !ArkimeUtil.isString(req.body.users, 0)) {
      return res.serverError(403, 'Users field must be a string', 'api.views.usersMustBeString');
    }

    if (req.body.user !== undefined && !ArkimeUtil.isString(req.body.user)) {
      return res.serverError(403, 'User field must be a string', 'api.views.userMustBeString');
    }

    try {
      const dbViewSource = await Db.getView(req.params.id);

      const doc = {
        name: req.body.name,
        expression: req.body.expression,
        users: dbViewSource.users,
        roles: req.body.roles,
        editRoles: req.body.editRoles,
        user: req.body.user ?? dbViewSource.user
      };

      if (req.body.sessionsColConfig !== undefined) {
        if (typeof req.body.sessionsColConfig !== 'object' || Array.isArray(req.body.sessionsColConfig) || req.body.sessionsColConfig === null) {
          return res.serverError(403, 'sessionsColConfig must be an object', 'api.views.colConfigMustBeObject');
        }
        doc.sessionsColConfig = req.body.sessionsColConfig;
      } else if (dbViewSource.sessionsColConfig !== undefined) {
        doc.sessionsColConfig = dbViewSource.sessionsColConfig;
      }

      if (ViewerUtils.tooBigToSave(doc, dbViewSource)) {
        return res.serverError(403, `View is too large, the most is ${ViewerUtils.MAX_SAVED_BYTES / 1024}KB`, 'api.views.tooLarge', { max: ViewerUtils.MAX_SAVED_BYTES / 1024 });
      }

      // checks permission and validates new owner (only creator/admin can transfer)
      if (!await User.setOwner(req, res, doc, dbViewSource, 'user')) {
        return;
      }

      // comma/newline separated value -> array of values
      // if users isn't sent, preserve the existing users list; an empty string clears it
      let users = { validUsers: dbViewSource.users ?? [], invalidUsers: [] };
      if (req.body.users !== undefined) {
        users = await User.validateUserIds(ArkimeUtil.commaOrNewlineStringToArray(req.body.users));
        doc.users = users.validUsers;
      }

      try {
        if (!await ViewerUtils.saveOwned(req, 'view', doc.user, dbViewSource.user, Db.numberOfViewsBy, () => Db.setView(req.params.id, doc))) {
          return res.serverError(403, `${doc.user} can't have more than ${ViewerUtils.MAX_SAVED} views`, 'api.views.ownerTooMany', { user: doc.user, max: ViewerUtils.MAX_SAVED });
        }
        const newView = await Db.getView(req.params.id);
        newView.users = newView.users?.join(',') ?? '';
        newView.id = req.params.id;

        return res.json({
          view: newView,
          success: true,
          text: 'Updated view!',
          i18n: 'api.views.updated',
          invalidUsers: ArkimeUtil.safeStr(users.invalidUsers)
        });
      } catch (err) {
        console.log(`ERROR - ${req.method} /api/view/%s (setView)`, ArkimeUtil.sanitizeStr(req.params.id), util.inspect(err, false, 50));
        return res.serverError(500, 'Error updating view', 'api.views.errorUpdating');
      }
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/view/%s (getView)`, ArkimeUtil.sanitizeStr(req.params.id), util.inspect(err, false, 50));
      return res.serverError(500, 'Fetching view to update failed', 'api.views.errorFetching');
    }
  }
}

module.exports = ViewAPIs;
