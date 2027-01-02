/* arkstore.js  -- the viewer's, multies' and esProxy's sessions in an arkstore:///dir column store, common/arkimeDb.js loads it
 * the first time an arkstore:// url is used
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const fs = require('fs');
const path = require('path');

let addon;
// The native library, built next to this file by make -C arkstore
function arkstore () {
  if (!addon) {
    try {
      addon = require(path.join(__dirname, 'arkstore.node'));
    } catch (err) {
      if (err.code !== 'MODULE_NOT_FOUND') { throw err; }
      throw new Error(`arkstore's library ${path.join(__dirname, 'arkstore.node')} isn't built, make -C arkstore builds it`);
    }
  }
  return addon;
}

// One handle per directory, the viewer and every multies node share it
const handles = new Map();
// readOnly opens one that must already be there, without creating it
function openDir (url, readOnly = false) {
  const dir = String(url).replace(/^arkstore:\/\//i, '');
  if (!dir.startsWith('/')) { throw new Error(`arkstore: ${url} must name an absolute directory, arkstore:///path`); }
  let h = handles.get(dir);
  if (!h) {
    if (readOnly && !fs.existsSync(dir)) { throw Object.assign(new Error(`arkstore: ${dir} doesn't exist`), { code: 'ENOENT' }); }
    h = { db: arkstore().open(dir, readOnly), dir, refs: 0, typesSet: undefined };
    handles.set(dir, h);
  }
  h.refs++;
  return h;
}

function closeDir (h) {
  if (--h.refs > 0) { return; }
  handles.delete(h.dir);
  arkstore().close(h.db);
}

exports.registerDb = (api) => {
  const ArkstoreSessions = require('./arkstore.sessions.js').defineSessions({ arkstore, openDir, closeDir, ArkimeConfig: api.ArkimeConfig, QueryLog: api.ArkimeDb.QueryLog });
  api.registerSessionsScheme('arkstore', ArkstoreSessions);
};

exports.openDir = openDir;
exports.closeDir = closeDir;
exports.arkstore = arkstore;
