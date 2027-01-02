/* apiShareables.js -- api calls for shareables
 *
 * Copyright Yahoo Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const Db = require('./db');
const util = require('util');
const ArkimeUtil = require('../common/arkimeUtil');
const User = require('../common/user');
const ViewerUtils = require('./viewerUtils');

// Long enough for db.pl's ' (legacy N)' import suffix on top of a full length
// name, and far short of the 32766 byte ES keyword limit.
const NAME_MAX_LENGTH = 256;
// a dashboard's folder (data.folder) and its own filter (data.expression)
const FOLDER_MAX_LENGTH = 64;
const EXPRESSION_MAX_LENGTH = 4096;
// widgets in a dashboard, the same limit /api/sessions/summary enforces
const MAX_WIDGETS = 100;
// Cc control, Cf format (bidi overrides, zero width), Zl/Zp separators
const INVISIBLE_RE = /[\p{Cc}\p{Cf}\p{Zl}\p{Zp}]/u;

// the view modes a saved graph can have (GRAPH_VIEW_MODES in dashboardConfig.js)
const GRAPH_VIEW_MODES = ['bar', 'pie', 'table', 'movers', 'tagcloud', 'intersection', 'treemap', 'icicle', 'sankey', 'heatmap', 'matrix', 'mosaic', 'waffle', 'connections', 'tree', 'circle', 'flowmap', 'timeline', 'area', 'timeofday', 'combo', 'scatter', 'boxplot'];

class ShareableAPIs {
  // --------------------------------------------------------------------------
  // HELPERS
  // --------------------------------------------------------------------------

  /**
   * Check if a user can view a shareable item
   */
  static async canView (user, shareable) {
    // Creator can always view
    if (user.userId === shareable.creator) {
      return true;
    }

    // Check viewUsers
    if (shareable.viewUsers && shareable.viewUsers.includes(user.userId)) {
      return true;
    }

    // Check viewRoles
    if (shareable.viewRoles && user.hasRole(shareable.viewRoles)) {
      return true;
    }

    return false;
  }

  /**
   * Check if a user can edit a shareable item
   */
  static async canEdit (user, shareable) {
    // Creator can always edit
    if (user.userId === shareable.creator) {
      return true;
    }

    // Check editUsers
    if (shareable.editUsers && shareable.editUsers.includes(user.userId)) {
      return true;
    }

    // Check editRoles
    if (shareable.editRoles && user.hasRole(shareable.editRoles)) {
      return true;
    }

    return false;
  }

  /**
   * Check if a user can delete a shareable item
   */
  static canDelete (user, shareable) {
    // Creator can delete
    if (user.userId === shareable.creator) {
      return true;
    }

    // arkimeAdmin can delete
    if (user.hasRole('arkimeAdmin')) {
      return true;
    }

    return false;
  }

  /**
   * True for an acceptable dashboard folder: '' (none) or, like a name, up to
   * FOLDER_MAX_LENGTH visible characters with a letter or digit among them.
   */
  static validFolder (folder) {
    if (typeof folder !== 'string') { return false; }
    const trimmed = folder.trim();
    if (!trimmed) { return true; }
    return !INVISIBLE_RE.test(folder) && /[\p{L}\p{N}]/u.test(trimmed) && trimmed.length <= FOLDER_MAX_LENGTH;
  }

  // --------------------------------------------------------------------------
  /**
   * Checks a new shareable name. A name is shown to everyone the item is
   * shared with, so anything invisible or able to reorder the text around it
   * is refused -- but every real script is kept as typed, a layout can be
   * named in Japanese or German.
   * @returns {object} { name } with the trimmed name, or { error: { text, i18n } }
   */
  static validateName (rawName) {
    if (INVISIBLE_RE.test(rawName)) {
      return { error: { text: 'Invalid characters in name', i18n: 'api.shareables.invalidNameChars' } };
    }

    const trimmed = rawName.trim();
    // a name of only spaces or punctuation renders as a blank, clickable row
    if (!/[\p{L}\p{N}]/u.test(trimmed)) {
      return { error: { text: 'Invalid name', i18n: 'api.shareables.invalidName' } };
    }

    if (trimmed.length > NAME_MAX_LENGTH) {
      return { error: { text: `Name must be ${NAME_MAX_LENGTH} characters or less`, i18n: 'api.shareables.nameTooLong' } };
    }

    return { name: trimmed };
  }

  /**
   * Per-type shape validation for shareable `data`. Types not listed here
   * (eg views, dashboards) have no shape requirement.
   * @returns {object|undefined} { text, i18n }, or undefined if valid.
   */
  static validateData (type, data) {
    const missingColumns = { text: 'Missing columns', i18n: 'api.shareables.missingColumns' };
    const missingSortOrder = { text: 'Missing sort order', i18n: 'api.shareables.missingSortOrder' };
    const missingFields = { text: 'Missing fields', i18n: 'api.shareables.missingFields' };
    const missingWidgets = { text: 'Missing widgets or fields', i18n: 'api.shareables.missingWidgets' };
    const tooManyWidgets = { text: `Dashboards can have at most ${MAX_WIDGETS} widgets`, i18n: 'api.shareables.tooManyWidgets' };
    const missingGraph = { text: 'Missing viewMode or field', i18n: 'api.shareables.missingGraph' };
    const invalidGraph = { text: 'Invalid graph settings', i18n: 'api.shareables.invalidGraph' };
    const invalidVersion = { text: 'Invalid dashboard version', i18n: 'api.shareables.invalidVersion' };
    const invalidExpression = { text: 'Invalid dashboard expression', i18n: 'api.shareables.invalidExpression' };
    const expressionTooLong = { text: `Dashboard expression must be ${EXPRESSION_MAX_LENGTH} characters or less`, i18n: 'api.shareables.expressionTooLong' };
    const invalidFolder = { text: `Invalid dashboard folder: up to ${FOLDER_MAX_LENGTH} visible characters`, i18n: 'api.shareables.invalidFolder' };

    switch (type) {
    case 'sessionsTableLayout':
      if (!Array.isArray(data.columns)) { return missingColumns; }
      if (!Array.isArray(data.order)) { return missingSortOrder; }
      break;
    case 'sessionsInfoLayout':
      if (!Array.isArray(data.fields)) { return missingFields; }
      break;
    case 'spiviewLayout':
      if (typeof data.fields !== 'string') { return missingFields; }
      break;
    case 'summaryConfig': {
      // v7 dashboards carry widgets[], v6 ones only fields[]; the import
      // handler accepts either, so this has to as well
      const entries = Array.isArray(data.widgets) ? data.widgets : data.fields;
      if (!Array.isArray(entries)) { return missingWidgets; }
      if (entries.length > MAX_WIDGETS) { return tooManyWidgets; }
      // a null or scalar entry throws in the dashboard loader
      if (entries.some(e => !e || typeof e !== 'object')) { return missingWidgets; }
      // the config format version (DASHBOARD_VERSION in dashboardConfig.js), 1 when missing
      if (data.version !== undefined && (!Number.isInteger(data.version) || data.version < 1)) { return invalidVersion; }
      // the dashboard's own filter, ANDed with the search for every widget
      if (data.expression !== undefined && typeof data.expression !== 'string') { return invalidExpression; }
      if (data.expression !== undefined && data.expression.length > EXPRESSION_MAX_LENGTH) { return expressionTooLong; }
      // the folder it is listed under: like a name, nothing invisible, '' for none
      if (data.folder !== undefined && !ShareableAPIs.validFolder(data.folder)) { return invalidFolder; }
      break;
    }
    case 'spigraphConfig': {
      // a saved graph is one dashboard widget definition without its layout;
      // readers normalize it, this keeps out values of the wrong type
      if (!ArkimeUtil.isString(data.viewMode)) { return missingGraph; }
      if (!GRAPH_VIEW_MODES.includes(data.viewMode)) { return invalidGraph; }
      const optString = (v) => v === undefined || typeof v === 'string';
      if (data.fields !== undefined && !ArkimeUtil.isStringArray(data.fields)) { return invalidGraph; }
      if (!optString(data.field)) { return invalidGraph; }
      // a timeline, area or time of day graph is split by its field rather than aggregating one
      const graphField = ['timeline', 'area', 'timeofday'].includes(data.viewMode) ? data.splitField : (data.fields?.length || data.field);
      if (!graphField) { return missingGraph; }
      // a scatter with no bubble size leaves its third metric ''
      if (data.metrics !== undefined && !ArkimeUtil.isStringArray(data.metrics, 0)) { return invalidGraph; }
      for (const key of ['metricType', 'metricAgg', 'sortMetric', 'splitField', 'barMode', 'orientation', 'seriesType', 'yScale', 'order', 'orderBy', 'treeRoot', 'colorField', 'compare', 'moversShow', 'expression', 'view']) {
        if (!optString(data[key])) { return invalidGraph; }
      }
      for (const key of ['length', 'splitLength', 'treeDepth', 'maxNodes', 'gaugeWarn', 'gaugeCrit']) {
        if (data[key] !== undefined && !Number.isInteger(data[key])) { return invalidGraph; }
      }
      break;
    }
    }
    return undefined;
  }

  /**
   * The stored shareable with this id, or undefined when there is none (the
   * store throws for a missing id: a 404 from Elasticsearch, 'not found' from
   * sqlite). Any other failure is rethrown. With versioned it is
   * { shareable, version } for a write that must not race another.
   * @ignore
   */
  static async #find (id, versioned = false) {
    try {
      return versioned ? await Db.getShareableVersioned(id) : await Db.getShareable(id);
    } catch (err) {
      const code = err?.meta?.statusCode ?? err?.statusCode;
      if (code === 404 || /not found/i.test(err?.message || '')) { return undefined; }
      throw err;
    }
  }

  // --------------------------------------------------------------------------
  // APIs
  // --------------------------------------------------------------------------

  /**
   * POST - /api/shareable
   *
   * Creates a shareable item.
   * @name /shareable
   * @returns {boolean} success - Whether the create operation was successful.
   * @returns {string} text - The success/error message.
   * @returns {string} id - The ID of the new shareable item.
   * @returns {object} shareable - The new shareable item.
   */
  static async apiCreateShareable (req, res) {
    if (!ArkimeUtil.isString(req.body.name)) {
      return res.serverError(403, 'Missing shareable name', 'api.shareables.missingName');
    }

    const nameCheck = ShareableAPIs.validateName(req.body.name);
    if (nameCheck.error) {
      return res.serverError(403, nameCheck.error.text, nameCheck.error.i18n);
    }

    if (!ArkimeUtil.isString(req.body.type)) {
      return res.serverError(403, 'Missing shareable type', 'api.shareables.missingType');
    }

    // empty is allowed so a description can be cleared
    if (req.body.description !== undefined && typeof req.body.description !== 'string') {
      return res.serverError(403, 'Description must be a string', 'api.shareables.descriptionMustBeString');
    }

    const user = req.settingUser;

    const viewRoles = ArkimeUtil.isStringArray(req.body.viewRoles) ? req.body.viewRoles : [];
    let viewUsers = ArkimeUtil.isStringArray(req.body.viewUsers) ? req.body.viewUsers : [];
    const editRoles = ArkimeUtil.isStringArray(req.body.editRoles) ? req.body.editRoles : [];
    let editUsers = ArkimeUtil.isStringArray(req.body.editUsers) ? req.body.editUsers : [];

    if (viewUsers.length > 0) {
      const validatedViewUsers = await User.validateUserIds(viewUsers);
      viewUsers = validatedViewUsers.validUsers;
    }

    if (editUsers.length > 0) {
      const validatedEditUsers = await User.validateUserIds(editUsers);
      editUsers = validatedEditUsers.validUsers;
    }

    if (req.body.data !== undefined && (typeof req.body.data !== 'object' || Array.isArray(req.body.data) || req.body.data === null)) {
      return res.serverError(403, 'Data must be an object', 'api.shareables.dataMustBeObject');
    }

    const data = req.body.data || {};
    const dataError = ShareableAPIs.validateData(req.body.type, data);
    if (dataError) {
      return res.serverError(403, dataError.text, dataError.i18n);
    }

    const doc = {
      name: nameCheck.name,
      description: req.body.description,
      type: req.body.type,
      creator: user.userId,
      created: new Date(),
      updated: new Date(),
      viewRoles,
      viewUsers,
      editRoles,
      editUsers,
      data
    };

    if (ViewerUtils.tooBigToSave(doc)) {
      return res.serverError(403, `Shareable item is too large, the most is ${ViewerUtils.MAX_SAVED_BYTES / 1024}KB`, 'api.shareables.tooLarge', { max: ViewerUtils.MAX_SAVED_BYTES / 1024 });
    }

    try {
      // The type can be any string, so there is also a limit on all of them
      const count = async () => {
        const [ofType, all] = await Promise.all([Db.numberOfShareablesBy(user.userId, doc.type), Db.numberOfShareablesBy(user.userId)]);
        return all >= ViewerUtils.MAX_SAVED * 10 ? all : ofType;
      };
      const id = await ViewerUtils.saveNew(req, `shareable ${user.userId}`, count, () => Db.createShareable(doc));
      if (id === undefined) {
        return res.serverError(403, `You can't have more than ${ViewerUtils.MAX_SAVED} of these, delete some first`, 'api.shareables.tooMany', { max: ViewerUtils.MAX_SAVED });
      }
      const shareable = await Db.getShareable(id);

      shareable.id = id;

      return res.json({
        success: true,
        shareable,
        text: 'Created shareable item!',
        id,
        i18n: 'api.shareables.created'
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/shareable (createShareable)`, util.inspect(err, false, 50));
      return res.serverError(500, 'Error creating shareable item', 'api.shareables.errorCreating');
    }
  }

  /**
   * GET - /api/shareable/:id
   *
   * Gets a shareable item by ID. User must have view permission.
   * @name /shareable/:id
   * @returns {boolean} success - Whether the get operation was successful.
   * @returns {object} shareable - The shareable item.
   */
  static async apiGetShareable (req, res) {
    try {
      const shareable = await ShareableAPIs.#find(req.params.id);
      if (!shareable) { return res.serverError(404, 'Shareable item not found', 'api.shareables.notFound'); }
      const user = req.settingUser;

      if (!await ShareableAPIs.canView(user, shareable)) {
        return res.serverError(403, 'Not permitted to view this shareable item', 'api.shareables.notPermittedToView');
      }

      shareable.id = req.params.id;
      shareable.canEdit = await ShareableAPIs.canEdit(user, shareable);
      shareable.canDelete = ShareableAPIs.canDelete(user, shareable);

      return res.send({
        success: true,
        shareable
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/shareable/%s (getShareable)`, ArkimeUtil.sanitizeStr(req.params.id), util.inspect(err, false, 50));
      return res.serverError(500, 'Error retrieving shareable item', 'api.shareables.retrieveFailed');
    }
  }

  /**
   * PUT - /api/shareable/:id
   *
   * Updates a shareable item. Only creator or editUsers/editRoles can update.
   * Creator and created date are not changed. Updated date is set to now.
   * @name /shareable/:id
   * @returns {boolean} success - Whether the update operation was successful.
   * @returns {string} text - The success/error message.
   * @returns {object} shareable - The updated shareable item.
   */
  static async apiUpdateShareable (req, res) {
    try {
      const found = await ShareableAPIs.#find(req.params.id, true);
      if (!found) { return res.serverError(404, 'Shareable item not found', 'api.shareables.notFound'); }
      const { shareable, version } = found;
      const user = req.settingUser;

      if (!await ShareableAPIs.canEdit(user, shareable)) {
        return res.serverError(403, 'Not permitted to edit this shareable item', 'api.shareables.notPermittedToEdit');
      }

      if (req.body.type !== undefined && req.body.type !== shareable.type) {
        return res.serverError(403, 'Cannot change shareable type', 'api.shareables.cannotChangeType');
      }

      // Every editor resubmits the stored name on save, even when only the
      // sharing changed, so a name echoed back unchanged is left alone -- only
      // an actually new name is held to the rules. Otherwise an item whose
      // name predates them could never be edited again.
      let newName = shareable.name;
      if (req.body.name !== undefined && req.body.name !== shareable.name) {
        if (!ArkimeUtil.isString(req.body.name)) {
          return res.serverError(403, 'Name must be a string', 'api.shareables.nameMustBeString');
        }
        const nameCheck = ShareableAPIs.validateName(req.body.name);
        if (nameCheck.error) {
          return res.serverError(403, nameCheck.error.text, nameCheck.error.i18n);
        }
        newName = nameCheck.name;
      }

      // empty is allowed so a description can be cleared
      if (req.body.description !== undefined && typeof req.body.description !== 'string') {
        return res.serverError(403, 'Description must be a string', 'api.shareables.descriptionMustBeString');
      }

      let viewRoles = req.body.viewRoles !== undefined ? (ArkimeUtil.isStringArray(req.body.viewRoles) ? req.body.viewRoles : []) : (shareable.viewRoles || []);
      let viewUsers = req.body.viewUsers !== undefined ? (ArkimeUtil.isStringArray(req.body.viewUsers) ? req.body.viewUsers : []) : (shareable.viewUsers || []);
      let editRoles = req.body.editRoles !== undefined ? (ArkimeUtil.isStringArray(req.body.editRoles) ? req.body.editRoles : []) : (shareable.editRoles || []);
      let editUsers = req.body.editUsers !== undefined ? (ArkimeUtil.isStringArray(req.body.editUsers) ? req.body.editUsers : []) : (shareable.editUsers || []);

      if (viewUsers.length > 0) {
        const validatedViewUsers = await User.validateUserIds(viewUsers);
        viewUsers = validatedViewUsers.validUsers;
      }

      if (editUsers.length > 0) {
        const validatedEditUsers = await User.validateUserIds(editUsers);
        editUsers = validatedEditUsers.validUsers;
      }

      if (req.body.data !== undefined && (typeof req.body.data !== 'object' || Array.isArray(req.body.data) || req.body.data === null)) {
        return res.serverError(403, 'Data must be an object', 'api.shareables.dataMustBeObject');
      }

      // only what the request actually sends is validated -- revalidating the
      // stored data would make a shareable whose shape predates these rules
      // impossible to rename or reshare
      if (req.body.data !== undefined) {
        const dataError = ShareableAPIs.validateData(shareable.type, req.body.data);
        if (dataError) {
          return res.serverError(403, dataError.text, dataError.i18n);
        }
      }

      const data = req.body.data !== undefined ? req.body.data : (shareable.data || {});

      const doc = {
        name: newName,
        type: shareable.type,
        description: req.body.description !== undefined ? req.body.description : shareable.description,
        creator: shareable.creator,
        created: shareable.created,
        updated: new Date(),
        viewRoles,
        viewUsers,
        editRoles,
        editUsers,
        data
      };

      if (ViewerUtils.tooBigToSave(doc, shareable)) {
        return res.serverError(403, `Shareable item is too large, the most is ${ViewerUtils.MAX_SAVED_BYTES / 1024}KB`, 'api.shareables.tooLarge', { max: ViewerUtils.MAX_SAVED_BYTES / 1024 });
      }

      // a delete or another edit since the read must not be overwritten (or a
      // deleted item brought back)
      try {
        await Db.setShareable(req.params.id, doc, version);
      } catch (err) {
        if ((err?.meta?.statusCode ?? err?.statusCode) === 409) {
          return res.serverError(409, 'Shareable item was changed or deleted, reload and try again', 'api.shareables.conflict');
        }
        throw err;
      }
      const updated = await Db.getShareable(req.params.id);

      updated.id = req.params.id;
      updated.canEdit = await ShareableAPIs.canEdit(user, updated);
      updated.canDelete = ShareableAPIs.canDelete(user, updated);

      return res.json({
        success: true,
        shareable: updated,
        text: 'Updated shareable item!',
        i18n: 'api.shareables.updated'
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/shareable/%s (updateShareable)`, ArkimeUtil.sanitizeStr(req.params.id), util.inspect(err, false, 50));
      return res.serverError(500, 'Error updating shareable item', 'api.shareables.errorUpdating');
    }
  }

  /**
   * DELETE - /api/shareable/:id
   *
   * Deletes a shareable item. Only creator or arkimeAdmin can delete.
   * @name /shareable/:id
   * @returns {boolean} success - Whether the delete operation was successful.
   * @returns {string} text - The success/error message.
   */
  static async apiDeleteShareable (req, res) {
    try {
      const shareable = await ShareableAPIs.#find(req.params.id);
      if (!shareable) { return res.serverError(404, 'Shareable item not found', 'api.shareables.notFound'); }
      const user = req.settingUser;

      if (!ShareableAPIs.canDelete(user, shareable)) {
        return res.serverError(403, 'Not permitted to delete this shareable item', 'api.shareables.notPermittedToDelete');
      }

      await Db.deleteShareable(req.params.id);
      res.json({
        success: true,
        text: 'Deleted shareable item successfully',
        i18n: 'api.shareables.deletedSuccessfully'
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/shareable/%s (deleteShareable)`, ArkimeUtil.sanitizeStr(req.params.id), util.inspect(err, false, 50));
      return res.serverError(500, 'Error deleting shareable item', 'api.shareables.errorDeleting');
    }
  }

  /**
   * GET - /api/shareables
   *
   * Lists shareable items. Returns items user has permission to view/edit.
   * @name /shareables
   * @param {string} type - Only list this type, omit to list every type
   * @param {string} searchTerm - Substring match against name, description, type and creator
   * @param {string} sort=name - Field to sort by: name, type, description, creator, created or updated
   * @param {string} desc=false - "true" to sort descending
   * @returns {array} data - Array of shareable items with { id, type, name, description,
   *   data, creator, shared, viewUsers, viewRoles, editUsers, editRoles, canEdit, canDelete }
   * @returns {number} recordsTotal - Total records matching query
   * @returns {number} recordsFiltered - Total records after filtering
   */
  static async apiListShareables (req, res) {
    try {
      const user = req.settingUser;
      if (!user) {
        return res.send({ data: [], recordsTotal: 0, recordsFiltered: 0 });
      }

      // type is optional, without it every type the user can see is listed
      if (req.query.type !== undefined && !ArkimeUtil.isString(req.query.type)) {
        return res.serverError(403, 'Invalid type parameter', 'api.shareables.invalidTypeParam');
      }

      if (req.query.searchTerm !== undefined && typeof req.query.searchTerm !== 'string') {
        return res.serverError(403, 'Invalid searchTerm parameter', 'api.shareables.invalidSearchTerm');
      }

      const userRoles = [...await user.getRoles()];

      const allowedShareablesSortFields = { name: 1, type: 1, description: 1, creator: 1, created: 1, updated: 1 };
      const params = {
        user: user.userId,
        roles: userRoles,
        type: req.query.type,
        viewOnly: req.query.viewOnly !== 'false',
        sortField: allowedShareablesSortFields[req.query.sort] ? req.query.sort : 'name',
        sortOrder: req.query.desc === 'true' ? 'desc' : 'asc',
        searchTerm: req.query.searchTerm,
        from: req.query.start || 0,
        size: req.query.length || 50
      };

      const { data: items, total: recordsFiltered } = await Db.searchShareables(params);
      // recordsTotal ignores the search so the UI can show "x of y"
      const recordsTotal = await Db.numberOfShareables({ ...params, searchTerm: undefined });

      const results = items.map(async (item) => {
        const shareable = item.source;
        return {
          id: item.id,
          type: shareable.type,
          name: shareable.name,
          description: shareable.description,
          data: shareable.data,
          creator: shareable.creator,
          shared: shareable.creator !== user.userId,
          viewUsers: shareable.viewUsers ?? [],
          viewRoles: shareable.viewRoles ?? [],
          editUsers: shareable.editUsers ?? [],
          editRoles: shareable.editRoles ?? [],
          canEdit: await ShareableAPIs.canEdit(user, shareable),
          canDelete: ShareableAPIs.canDelete(user, shareable)
        };
      });

      const resolvedResults = await Promise.all(results);

      return res.send({
        data: resolvedResults,
        recordsTotal,
        recordsFiltered
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/shareables (listShareables)`, util.inspect(err, false, 50));
      return res.serverError(500, 'Error listing shareable items', 'api.shareables.listFailed');
    }
  }
}

module.exports = ShareableAPIs;
