/* arkimeDb.sqliteWorker.js  -- runs searches for SQLiteSearcher in arkimeDb.sqlite.js
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const { parentPort, workerData } = require('worker_threads');
const ArkimeDb = require('./arkimeDb');
const SQLiteConnection = require('./arkimeDb.sqlite');

// Compiling a pattern here holds up nothing but this search, which has its own time limit
ArkimeDb.REGEX_COMPILE_MS = Infinity;

let db;
let limit;

// { queries: [{ sql, params }], end } => { results: [rows] } or { error }
parentPort.on('message', ({ queries, end }) => {
  try {
    if (!db) {
      db = ArkimeDb.createSQLiteDB(workerData.path, { readOnly: true });
      limit = SQLiteConnection.addFunctions(db);
    }
    limit.end = end;
    parentPort.postMessage({ results: queries.map(({ sql, params }) => db.prepare(sql).all(...params)) });
  } catch (err) {
    parentPort.postMessage({ error: err.message });
  }
});
