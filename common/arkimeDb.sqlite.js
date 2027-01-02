/* arkimeDb.sqlite.js  -- SQLite collections for ArkimeDb
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const fs = require('fs');
const path = require('path');
const workerThreads = require('worker_threads');
const ArkimeDb = require('./arkimeDb');
const ArkimeConfig = require('./arkimeConfig');

// deleteWhere deletes this many rows a statement, so a big expiry neither holds the write lock that
// capture and the other viewers wait on nor blocks the event loop for long
const DELETE_BATCH = 5000;
// Counting the tables' rows and bytes reads the whole file, so the Stats page reuses a count for this long, or
// for this many times what it took to make when that is longer
const TABLES_MS = 60 * 1000;
const TABLES_TIMES = 20;
// The prepared statements a collection keeps
const STMT_CACHE = 200;

// Each collection is a table of (id, json[, version]), sqlite.idColumn renames the id column
// for older tables and sqlite.legacyMeta { key: oldMetaKey } moves their meta. The prefix starts every
// table name, capture's db.sqlite.c writes the cluster ones. Before 7.0.0 only the cluster tables had it, the
// others are renamed the first time they are used, see renameUnprefixed.
// json fields are matched through json_each so arrays and scalars behave the same,
// indexed fields are virtual generated columns with an index and compare directly.
class SQLiteCollection extends ArkimeDb.Collection {
  #db;
  #searcher;
  #stmts = new Map();
  #name; // the table's name
  #table; // and quoted for SQL, a prefix can have a - or start with a digit
  #idCol;
  #indexed;
  #version;

  // readOnly makes and changes nothing, for reading a db another process owns: an older table keeps its layout,
  // so only finds by id are sure to work. unprefixed is for the tables older versions made without the prefix
  constructor (db, searcher, prefix, collName, options, { readOnly, unprefixed }) {
    super(collName, options);
    this.#db = db;
    this.#searcher = searcher;
    this.#name = tableName(prefix, collName, options);
    if (unprefixed && prefix && !options.sqlite?.table) {
      const old = tableName('', collName, options);
      // One that can't be changed is read under the name it has
      if (!readOnly) { renameUnprefixed(db, old, this.#name); } else if (!hasTable(db, this.#name) && hasTable(db, old)) { this.#name = old; }
    }
    this.#table = quoteName(this.#name);
    this.#idCol = ArkimeDb.checkField(options.sqlite?.idColumn ?? 'id');
    this.#indexed = new Map(ArkimeDb.indexedFields(options).map(f => [f, ArkimeDb.fieldColumn(f)]));
    this.#version = !!options.version;
    if (readOnly) { return; }

    const cols = [`${this.#idCol} TEXT PRIMARY KEY NOT NULL`, 'json TEXT NOT NULL'];
    if (this.#version) { cols.push('version INTEGER DEFAULT 1'); }
    db.exec(`CREATE TABLE IF NOT EXISTS ${this.#table} (${cols.join(', ')})`);
    db.exec('CREATE TABLE IF NOT EXISTS meta (key TEXT PRIMARY KEY, value TEXT NOT NULL)');

    // Older tables get new indexed fields added, another process may have just added them
    const have = new Set(db.prepare(`PRAGMA table_xinfo(${this.#table})`).all().map(c => c.name));
    for (const [field, col] of this.#indexed) {
      if (!have.has(col)) {
        try {
          db.exec(`ALTER TABLE ${this.#table} ADD COLUMN ${col} GENERATED ALWAYS AS (json_extract(json, '$.${field}')) VIRTUAL`);
        } catch (err) {
          if (!/duplicate column/.test(err.message)) { throw err; }
        }
      }
      db.exec(`CREATE INDEX IF NOT EXISTS ${quoteName(`${this.#name}_${col}`)} ON ${this.#table} (${col})`);
    }

    // Older layouts kept meta under their own key names, move those under <table>:<key>
    for (const [key, legacyKey] of Object.entries(options.sqlite?.legacyMeta ?? {})) {
      const row = db.prepare('SELECT value FROM meta WHERE key = ?').get(legacyKey);
      if (!row) { continue; }
      db.prepare('INSERT OR IGNORE INTO meta (key, value) VALUES (?, ?)').run(`${this.#name}:${key}`, row.value);
      db.prepare('DELETE FROM meta WHERE key = ?').run(legacyKey);
    }
  }

  async get (id) {
    const row = this.#prepare(`SELECT json FROM ${this.#table} WHERE ${this.#idCol} = ?`).get(id);
    return row ? JSON.parse(row.json) : null;
  }

  async put (id, doc, { createOnly } = {}) {
    id ??= this.newId();
    const updates = ['json = excluded.json'];
    if (this.#version) { updates.push('version = version + 1'); }
    const upsert = createOnly ? '' : ` ON CONFLICT(${this.#idCol}) DO UPDATE SET ${updates.join(', ')}`;
    try {
      this.#prepare(`INSERT INTO ${this.#table} (${this.#idCol}, json) VALUES (?, ?)${upsert}`)
        .run(id, JSON.stringify(doc));
    } catch (err) {
      if (createOnly && err.code === 'SQLITE_CONSTRAINT_PRIMARYKEY') { throw new ArkimeDb.ConflictError(id); }
      throw err;
    }
    return id;
  }

  async aggregate ({ where, groupBy, metrics = {}, size = 1000 } = {}) {
    ArkimeDb.checkMetrics(metrics);
    const t = this.#table;
    const w = this.#where(where);
    // The id and indexed fields group straight off the table, json fields join json_each
    // so every array element counts. A FROM subquery can't see the table, so no (SELECT col) there.
    let from = t;
    let key = `${t}.${this.#idCol}`;
    if (groupBy !== 'id') {
      if (this.#indexed.has(ArkimeDb.checkField(groupBy))) {
        key = `${t}.${this.#indexed.get(groupBy)}`;
      } else {
        from = `${t}, json_each(${t}.json, '$.${groupBy}') AS g`;
        key = 'g.value';
      }
    }
    const cols = Object.entries(metrics).map(([metricName, metric]) => {
      const [op, field] = Object.entries(metric)[0];
      const e = this.#expr(field);
      const agg = op === 'any' ? `MIN(CASE WHEN typeof(${e}) = 'text' THEN ${e} END)` : `${op.toUpperCase()}(${e})`;
      return `${op === 'sum' ? `COALESCE(${agg}, 0)` : agg} AS m_${ArkimeDb.checkField(metricName)}`;
    });
    const [rows] = await this.#read(w, [{
      sql: `SELECT ${key} AS key, COUNT(*) AS count${cols.map(c => ', ' + c).join('')}
      FROM ${from} ${w.sql ? w.sql + ' AND' : 'WHERE'} ${key} IS NOT NULL
      GROUP BY ${key} ORDER BY count DESC, key LIMIT ?`,
      params: [...w.params, size]
    }]);
    return rows.map(r => {
      const bucket = { key: r.key, count: r.count };
      for (const metricName of Object.keys(metrics)) { bucket[metricName] = r[`m_${metricName}`]; }
      return bucket;
    });
  }

  // The stored json is the version
  async getVersioned (id) {
    const row = this.#prepare(`SELECT json FROM ${this.#table} WHERE ${this.#idCol} = ?`).get(id);
    return row ? { doc: JSON.parse(row.json), version: row.json } : null;
  }

  async putIfVersion (id, doc, version) {
    const sets = ['json = ?'];
    if (this.#version) { sets.push('version = version + 1'); }
    const { changes } = this.#prepare(`UPDATE ${this.#table} SET ${sets.join(', ')} WHERE ${this.#idCol} = ? AND json = ?`)
      .run(JSON.stringify(doc), id, version);
    if (changes !== 1) { throw new ArkimeDb.ConflictError(id, `Document '${id}' was changed or deleted`); }
  }

  async nextSequence (id) {
    const t = this.#table;
    return this.#prepare(`INSERT INTO ${t} (${this.#idCol}, json) VALUES (?, '{"seq":1}')
      ON CONFLICT(${this.#idCol}) DO UPDATE SET json = json_set(${t}.json, '$.seq', COALESCE(json_extract(${t}.json, '$.seq'), 0) + 1)
      RETURNING json_extract(json, '$.seq') AS seq`).get(id).seq;
  }

  async lease (id, owner, ttlMs) {
    const now = Date.now();
    const t = this.#table;
    return this.#prepare(`INSERT INTO ${t} (${this.#idCol}, json) VALUES (?, ?)
      ON CONFLICT(${this.#idCol}) DO UPDATE SET json = json_set(${t}.json, '$.name', ?, '$.lastRun', ?)
      WHERE json_extract(${t}.json, '$.name') = ? OR ? - json_extract(${t}.json, '$.lastRun') >= ?`)
      .run(id, JSON.stringify({ name: owner, lastRun: now, enabled: false }), owner, now, owner, now, ttlMs).changes > 0;
  }

  // Top level fields replace, json_patch would drop nulls and merge nested objects. immediate takes the
  // write lock before the SELECT, a deferred transaction fails busy at once when another process writes between
  async update (id, fields) {
    const sets = ['json = ?'];
    if (this.#version) { sets.push('version = version + 1'); }
    return this.#db.transaction(() => {
      const row = this.#prepare(`SELECT json FROM ${this.#table} WHERE ${this.#idCol} = ?`).get(id);
      if (!row) { return false; }
      const { set, unset } = ArkimeDb.updateParts(fields);
      const doc = Object.assign(JSON.parse(row.json), set);
      for (const k of unset) { delete doc[k]; }
      this.#prepare(`UPDATE ${this.#table} SET ${sets.join(', ')} WHERE ${this.#idCol} = ?`)
        .run(JSON.stringify(doc), id);
      return true;
    }).immediate();
  }

  async delete (id) {
    return this.#prepare(`DELETE FROM ${this.#table} WHERE ${this.#idCol} = ?`).run(id).changes > 0;
  }

  // Move the docs of older tables here, only those with the field when there is one, unless this one has docs already.
  // One transaction, another app can rename a table or be moving the same docs, and a failure moves none of them.
  async moveFrom (tables, field) {
    const where = field ? ` WHERE json_extract(json, '$.${ArkimeDb.checkField(field)}') IS NOT NULL` : '';
    return this.#db.transaction(() => {
      if (this.#db.prepare(`SELECT 1 FROM ${this.#table} LIMIT 1`).get()) { return 0; }
      let moved = 0;
      for (const table of tables) {
        if (table === this.#name || !hasTable(this.#db, table)) { continue; }
        const from = quoteName(table);
        this.#db.prepare(`INSERT OR REPLACE INTO ${this.#table} (${this.#idCol}, json) SELECT id, json FROM ${from}${where}`).run();
        moved += this.#db.prepare(`DELETE FROM ${from}${where}`).run().changes;
      }
      return moved;
    }).immediate();
  }

  // One statement, SQLite empties a table without visiting its rows
  async deleteAll () {
    return this.#prepare(`DELETE FROM ${this.#table}`).run().changes;
  }

  async deleteWhere (where) {
    const w = this.#where(where);
    const t = this.#table;
    const stmt = this.#prepare(`DELETE FROM ${t} WHERE rowid IN (SELECT rowid FROM ${t} ${w.sql} LIMIT ${DELETE_BATCH})`);
    let deleted = 0;
    for (;;) {
      const { changes } = stmt.run(...w.params);
      deleted += changes;
      if (changes < DELETE_BATCH) { return deleted; }
      await new Promise(resolve => setImmediate(resolve));
    }
  }

  async find ({ where, sort, from = 0, size, version } = {}) {
    const w = this.#where(where);
    const queries = [{ sql: `SELECT COUNT(*) AS total FROM ${this.#table} ${w.sql}`, params: w.params }];
    if ((size ?? 1) <= 0) { return { total: (await this.#read(w, queries))[0][0].total, data: [] }; }

    // Missing values sort last like ES. SQLite's NULLs sort first, so a descending sort has them last
    // already and an ascending one says NULLS LAST, either way an indexed column's index gives the order
    const order = ArkimeDb.sortList(sort).map(([field, dir]) => {
      const expr = this.#expr(field);
      return dir === 'desc' ? `${expr} DESC` : `${expr} ASC NULLS LAST`;
    });
    const sql = `SELECT ${this.#idCol} AS id, json${this.#version ? ', version' : ''} FROM ${this.#table} ${w.sql}` +
      (order.length ? ` ORDER BY ${order.join(', ')}` : '') + ' LIMIT ? OFFSET ?';
    queries.push({ sql, params: [...w.params, size ?? -1, from] });
    const [[{ total }], rows] = await this.#read(w, queries);

    return {
      total,
      data: rows.map(r => {
        const hit = { id: r.id, doc: JSON.parse(r.json) };
        if (version && this.#version) { hit.version = r.version; }
        return hit;
      })
    };
  }

  async count (where) {
    const w = this.#where(where);
    const [[{ total }]] = await this.#read(w, [{ sql: `SELECT COUNT(*) AS total FROM ${this.#table} ${w.sql}`, params: w.params }]);
    return total;
  }

  async getMeta (key) {
    const row = this.#prepare('SELECT value FROM meta WHERE key = ?').get(`${this.#name}:${key}`);
    return row ? JSON.parse(row.value) : undefined;
  }

  async setMeta (obj) {
    const stmt = this.#prepare('INSERT OR REPLACE INTO meta (key, value) VALUES (?, ?)');
    for (const [key, value] of Object.entries(obj)) {
      stmt.run(`${this.#name}:${key}`, JSON.stringify(value));
    }
  }

  // --------------------------------------------------------------------------
  // A statement is prepared once and kept, preparing one per call costs native memory until GC frees it.
  // Finds with different wheres make different statements, so the cache starts over past STMT_CACHE.
  #prepare (sql) {
    let stmt = this.#stmts.get(sql);
    if (!stmt) {
      if (this.#stmts.size >= STMT_CACHE) { this.#stmts.clear(); }
      stmt = this.#db.prepare(sql);
      this.#stmts.set(sql, stmt);
    }
    return stmt;
  }

  // The rows of each query. better-sqlite3 runs a query on the thread that asks, so one that can take long
  // because of what a user typed runs in a worker with a time limit.
  #read (w, queries) {
    if (w.limited) { return this.#searcher.run(queries); }
    return queries.map(({ sql, params }) => this.#prepare(sql).all(...params));
  }

  #expr (field) {
    if (field === 'id') { return `${this.#table}.${this.#idCol}`; }
    if (this.#indexed.has(field)) { return `${this.#table}.${this.#indexed.get(field)}`; }
    return `json_extract(${this.#table}.json, '$.${field}')`;
  }

  #where (where) {
    const params = [];
    const sql = this.#compile(where, params);
    return { sql: sql === '1' ? '' : `WHERE ${sql}`, params, limited: !!params.limited };
  }

  #compile (where, params) {
    if (!where) { return '1'; }
    if (ArkimeDb.isUserWhere(where)) { params.limited = true; }
    const parts = [];
    for (const [key, cond] of Object.entries(where)) {
      if (key === '$or') {
        parts.push(cond.length ? `(${cond.map(w => this.#compile(w, params)).join(' OR ')})` : '0');
      } else if (key === '$and') {
        parts.push(cond.length ? `(${cond.map(w => this.#compile(w, params)).join(' AND ')})` : '1');
      } else if (key === '$not') {
        parts.push(`NOT (${this.#compile(cond, params)})`);
      } else {
        ArkimeDb.checkField(key);
        for (const [op, c] of ArkimeDb.condOps(cond)) {
          parts.push(this.#compileOp(key, op, c, params));
        }
      }
    }
    return parts.length ? parts.join(' AND ') : '1';
  }

  // Every op is "some value of the field matches", except the negated ones.
  // The id and indexed fields hold one value so compare their column directly, which uses the index.
  #compileOp (field, op, c, params) {
    let negate = false;
    if (op === '$ne') { op = '$eq'; negate = true; }
    if (op === '$nin') { op = '$in'; negate = true; }

    const col = field === 'id' ? this.#idCol : this.#indexed.get(field);
    const value = col ? `${this.#table}.${col}` : 'value';
    const type = col ? `typeof(${value})` : 'type';

    if (ArkimeDb.isSlowOp(op)) { params.limited = true; }

    let test;
    switch (op) {
    case '$eq':
      test = `${value} = ?`;
      params.push(sqlValue(c));
      break;
    case '$in':
      if (c.length === 0) { return negate ? '1' : '0'; }
      test = `${value} IN (${c.map(() => '?').join(', ')})`;
      params.push(...c.map(sqlValue));
      break;
    case '$exists':
      test = '1';
      negate = !c;
      break;
    case '$gt': case '$gte': case '$lt': case '$lte':
      test = `${type} IN (${typeof c === 'number' ? "'integer', 'real'" : "'text'"}) AND ${value} ${{ $gt: '>', $gte: '>=', $lt: '<', $lte: '<=' }[op]} ?`;
      params.push(sqlValue(c));
      break;
    case '$contains':
      test = `${type} = 'text' AND instr(${value}, ?) > 0`;
      params.push(String(c));
      break;
    case '$icontains':
      test = `${type} = 'text' AND instr(lower(${value}), lower(?)) > 0`;
      params.push(String(c));
      break;
    case '$prefix':
      test = `${type} = 'text' AND substr(${value}, 1, length(?)) = ?`;
      params.push(String(c), String(c));
      break;
    case '$regex':
      // more than the cache holds would recompile every pattern for every row
      params.regexes ??= new Set();
      params.regexes.add(String(c));
      if (params.regexes.size > ArkimeDb.MAX_WHERE_REGEXES) {
        throw new Error(`Invalid db where, more than ${ArkimeDb.MAX_WHERE_REGEXES} different $regex patterns`);
      }
      test = `${type} = 'text' AND arkime_regexp(?, ${value})`;
      params.push(String(c));
      break;
    case '$wildcard':
      // GLOB is case sensitive with the same * and ?, [ starts a class so match it literally
      test = `${type} = 'text' AND ${value} GLOB ?`;
      params.push(String(c).replace(/\[/g, '[[]'));
      break;
    case '$cidr':
      test = `${type} = 'text' AND arkime_cidr(${value}, ?)`;
      params.push(String(c));
      break;
    }

    if (params.limited) { test = `arkime_in_time() AND ${test}`; }

    if (col) {
      const direct = `(${value} IS NOT NULL AND ${test})`;
      return negate ? `NOT COALESCE(${direct}, 0)` : direct;
    }
    // A dotted path can cross arrays of objects, which ES flattens
    const source = field.includes('.') ? `json_each(arkime_values(${this.#table}.json, '${field}'))` : `json_each(${this.#table}.json, '$.${field}')`;
    const sql = `EXISTS (SELECT 1 FROM ${source} WHERE value IS NOT NULL AND ${test})`;
    return negate ? `NOT ${sql}` : sql;
  }
}

function quoteName (sqlName) {
  return `"${sqlName.replace(/"/g, '""')}"`;
}

// The prefix can be what any ES index name can, only the rest has to be a plain name
function tableName (prefix, collName, options) {
  return options.sqlite?.table ?? `${prefix}${ArkimeDb.checkField(options.table ?? collName)}`;
}

function hasTable (db, table) {
  return !!db.prepare("SELECT 1 FROM sqlite_master WHERE type = 'table' AND name = ?").get(table);
}

// Before 7.0.0 the users db's tables had no prefix. Rename one, with its meta, unless there is one
// with the prefix already. immediate, every app that shares the file can start at once and only one of them does it.
function renameUnprefixed (db, from, to) {
  if (hasTable(db, to) || !hasTable(db, from)) { return; }
  const renamed = db.transaction(() => {
    if (hasTable(db, to) || !hasTable(db, from)) { return false; }
    // An index keeps its name when its table is renamed, the collection makes them again with the new one
    const indexes = db.prepare("SELECT name FROM sqlite_master WHERE type = 'index' AND tbl_name = ? AND sql IS NOT NULL").pluck().all(from);
    for (const index of indexes) { db.exec(`DROP INDEX ${quoteName(index)}`); }
    db.exec(`ALTER TABLE ${quoteName(from)} RENAME TO ${quoteName(to)}`);
    if (hasTable(db, 'meta')) {
      db.prepare('UPDATE OR REPLACE meta SET key = ? || substr(key, ?) WHERE substr(key, 1, ?) = ?').run(`${to}:`, from.length + 2, from.length + 1, `${from}:`);
    }
    return true;
  }).immediate();
  if (renamed) { console.log(`Renamed the ${from} table in ${db.name} to ${to}`); }
}

function sqlValue (v) {
  if (v === true) { return 1; }
  if (v === false) { return 0; }
  return v ?? null;
}

const TOO_LONG = 'The search took too long';

// Runs searches in worker threads that each open the db themselves. A search stops itself at its time
// limit, one stuck in a single slow match is dropped with its worker. Nothing else waits for a search but
// other searches.
class SQLiteSearcher {
  #db;
  #limit;
  #idle = [];
  #slots = new ArkimeDb.SearchSlots(); // each running search has its own worker
  #closed = false;

  constructor (db, limit) {
    this.#db = db;
    this.#limit = limit;
  }

  /**
   * @param {object[]} queries - { sql, params } that share one time limit
   * @returns {Promise<object[][]>} each query's rows
   */
  async run (queries) {
    const timeout = (parseInt(ArkimeConfig.get('sqlitePatternTimeout', 60), 10) || 0) * 1000;
    if (this.#db.memory) { // no other thread can open it
      this.#limit.end = timeout ? Date.now() + timeout : Infinity;
      try {
        return queries.map(({ sql, params }) => this.#db.prepare(sql).all(...params));
      } finally {
        this.#limit.end = Infinity;
      }
    }

    const done = await this.#slots.take();
    let worker;
    let answer;
    try {
      worker = this.#idle.pop() ?? this.#start();
      answer = await SQLiteSearcher.#ask(worker, queries, timeout);
    } catch (err) {
      // The thread runs until the match it is in ends, its place isn't free before that
      Promise.resolve(worker?.terminate()).catch(() => {}).then(done);
      throw err;
    }

    if (this.#closed) {
      worker.terminate();
    } else {
      worker.unref(); // an idle one doesn't keep the process running
      this.#idle.push(worker);
    }
    done();
    if (answer.error !== undefined) { throw new Error(answer.error); }
    return answer.results;
  }

  #start () {
    const worker = new workerThreads.Worker(path.join(__dirname, 'arkimeDb.sqliteWorker.js'), { workerData: { path: this.#db.name } });
    worker.on('error', () => {}); // #ask reports it, one that is idle is just not used again
    worker.on('exit', () => { this.#idle = this.#idle.filter(w => w !== worker); });
    return worker;
  }

  static #ask (worker, queries, timeout) {
    return new Promise((resolve, reject) => {
      const onExit = () => finish(reject, new Error('The search stopped'));
      const onError = (err) => finish(reject, err);
      const onMessage = (answer) => finish(resolve, answer);
      // The worker checks the time between matches, this is for when one match takes longer than that
      const timer = timeout ? setTimeout(() => finish(reject, new Error(TOO_LONG)), timeout + 1000) : undefined;
      function finish (settle, value) {
        clearTimeout(timer);
        worker.off('exit', onExit).off('error', onError).off('message', onMessage);
        settle(value);
      }
      worker.on('exit', onExit).on('error', onError).on('message', onMessage);
      worker.ref();
      worker.postMessage({ queries, end: timeout ? Date.now() + timeout : Infinity });
    });
  }

  async close () {
    this.#closed = true;
    await Promise.all(this.#idle.map(worker => worker.terminate()));
  }
}

class SQLiteConnection {
  db;
  #searcher;
  #prefix;
  #cluster;
  #shared;
  #collections = new Map();
  #readOnly;
  #adminKey;
  #tables = { until: 0 }; // the last count of the tables, or the running one
  #tablesSearcher;

  /**
   * @param {string} url - sqlite:///path/to/file
   * @param {object} options - db reuses an open better-sqlite3 handle, prefix starts every table name, cluster is for
   *   the tables capture writes too, readOnly opens a file that must exist and makes no tables, columns or changes in it
   */
  constructor (url, options) {
    this.#readOnly = !!options.readOnly;
    this.#cluster = !!options.cluster;
    this.#prefix = this.#cluster ? SQLiteConnection.#checkPrefix(options.prefix ?? '') : (options.prefix ?? '');
    this.#shared = !!options.db;
    this.db = options.db ?? ArkimeDb.createSQLiteDB(url, { readOnly: this.#readOnly });
    this.#searcher = options.searcher ?? new SQLiteSearcher(this.db, SQLiteConnection.addFunctions(this.db));
  }

  /**
   * Add the functions the collections' SQL uses to an open db
   * @returns {object} { end } - the ms since epoch arkime_in_time fails a query after
   */
  static addFunctions (db) {
    const limit = { end: Infinity };
    let lastJson;
    let lastDoc;
    db.function('arkime_regexp', { deterministic: true }, (pattern, value) => ArkimeDb.regex(pattern).test(value) ? 1 : 0);
    db.function('arkime_cidr', { deterministic: true }, (value, cidr) => ArkimeDb.ipInCidr(value, cidr) ? 1 : 0);
    db.function('arkime_values', { deterministic: true }, (json, field) => {
      // Every term of a where asks about the same row, which can be big
      if (json !== lastJson) {
        lastDoc = JSON.parse(json);
        lastJson = json;
      }
      return JSON.stringify(ArkimeDb.pathValues(lastDoc, field));
    });
    db.function('arkime_in_time', () => {
      if (Date.now() > limit.end) { throw new Error(TOO_LONG); }
      return 1;
    });
    return limit;
  }

  // capture writes the cluster tables without quoting their names, which SQL doesn't let start with a digit then
  static #checkPrefix (prefix) {
    if (!/^([A-Za-z_][A-Za-z0-9_]*)?$/.test(prefix)) {
      throw new Error(`dbPrefix '${prefix}' can only have letters, digits and _, and can't start with a digit, with a SQLite dbUrl`);
    }
    return prefix;
  }

  // Collections make their own tables, so SQLite has everything the db.pl schema version it matches has
  async schemaVersion () {
    return ArkimeDb.SCHEMA_VERSION;
  }

  get prefix () { return this.#prefix; }

  // The db with another prefix sharing the handle
  withPrefix (prefix) {
    if (prefix === this.#prefix) { return this; }
    return new SQLiteConnection(undefined, { db: this.db, searcher: this.#searcher, cluster: this.#cluster, prefix, readOnly: this.#readOnly });
  }

  collection (collName, options = {}) {
    let coll = this.#collections.get(collName);
    if (!coll) {
      coll = new SQLiteCollection(this.db, this.#searcher, this.#prefix, collName, options, { readOnly: this.#readOnly, unprefixed: !this.#cluster });
      this.#collections.set(collName, coll);
    }
    return coll;
  }

  // A collection a newer version no longer uses
  async dropCollection (collName) {
    this.#collections.delete(collName);
    this.db.exec(`DROP TABLE IF EXISTS ${quoteName(tableName(this.#prefix, collName, {}))}`);
  }

  // Does the collection's table exist, without creating it. One still without its prefix does, collection finds it
  async hasCollection (collName, options = {}) {
    return hasTable(this.db, tableName(this.#prefix, collName, options)) ||
      (!this.#cluster && !options.sqlite?.table && hasTable(this.db, tableName('', collName, options)));
  }

  // When a collection has no docs, the tables that have some for it under another prefix. Older versions ignored the
  // prefix, so apps that share the file could have different ones.
  otherPrefixTables (collName, options = {}) {
    const own = tableName(this.#prefix, collName, options);
    const bare = tableName('', collName, options);
    const hasRows = (table) => !!this.db.prepare(`SELECT 1 FROM ${quoteName(table)} LIMIT 1`).get();
    if (hasTable(this.db, own) && hasRows(own)) { return []; }
    return this.db.prepare("SELECT name FROM sqlite_master WHERE type = 'table' AND name != ? AND (name = ? OR substr(name, -length(?)) = ?) ORDER BY name")
      .pluck().all(own, bare, `_${bare}`, `_${bare}`).filter(hasRows);
  }

  get dbName () { return 'SQLite'; }
  async serverVersion () {
    return this.db.prepare('SELECT sqlite_version() AS v').get().v;
  }

  // --------------------------------------------------------------------------
  // Admin: the Stats page's SQLite tab. There are no other clients whose queries it could list, and one tab
  // shows every SQLite file the viewer uses
  // --------------------------------------------------------------------------
  get adminName () { return 'SQLite'; }
  get adminOneTab () { return true; }

  // Connections to the same file are one db
  get adminKey () {
    this.#adminKey ??= this.db.memory ? this.db : `sqlite:${fs.realpathSync(this.db.name)}`;
    return this.#adminKey;
  }

  async adminStats () {
    const pragma = (key) => this.db.pragma(key, { simple: true });
    const pageSize = pragma('page_size');
    const pages = pragma('page_count');
    const storage = { bytes: pages * pageSize, unused: pragma('freelist_count') * pageSize };
    const database = { version: await this.serverVersion(), journalMode: pragma('journal_mode'), pageSize, pages };

    if (!this.db.memory) {
      const file = path.resolve(this.db.name);
      const [disk, main, wal] = await Promise.all([
        fs.promises.statfs(path.dirname(file)),
        fs.promises.stat(file),
        fs.promises.stat(`${file}-wal`).catch(() => undefined) // only there while the db is open in WAL mode
      ]);
      storage.file = file;
      storage.wal = wal?.size ?? 0;
      storage.diskFree = disk.bavail * disk.bsize;
      storage.diskTotal = disk.blocks * disk.bsize;
      // an empty WAL's time is when it was made or checkpointed
      database.modified = Math.round(Math.max(main.mtimeMs, wal?.size ? wal.mtimeMs : 0));
    }
    return { storage, database, ...await this.#countTables() };
  }

  // { tables, tablesAt }, tables is null when they couldn't be counted, like a db too big for sqlitePatternTimeout
  #countTables () {
    if (Date.now() >= this.#tables.until) {
      const at = Date.now();
      const counting = { until: Infinity };
      counting.result = this.#readTables().catch((err) => {
        console.log('ERROR - counting the SQLite tables', err.message);
        return null;
      }).then((tables) => {
        counting.until = Date.now() + Math.max(TABLES_MS, (Date.now() - at) * TABLES_TIMES);
        return { tables, tablesAt: at };
      });
      this.#tables = counting;
    }
    return this.#tables.result;
  }

  // Its own searcher, so it neither waits for users' searches nor holds one of their places. A table's leaf
  // pages have a cell for each row, which gives the rows and bytes in one read of the file
  async #readTables () {
    this.#tablesSearcher ??= new SQLiteSearcher(this.db, SQLiteConnection.addFunctions(this.db));
    const [rows] = await this.#tablesSearcher.run([{
      sql: `SELECT m.tbl_name AS name, SUM(CASE WHEN m.type = 'table' THEN s.rows ELSE 0 END) AS rows,
          SUM(CASE WHEN m.type = 'table' THEN s.bytes ELSE 0 END) AS tableBytes,
          SUM(CASE WHEN m.type = 'index' THEN s.bytes ELSE 0 END) AS indexBytes
        FROM (SELECT name, SUM(pgsize) AS bytes, SUM(CASE WHEN pagetype = 'leaf' THEN ncell ELSE 0 END) AS rows
          FROM dbstat WHERE arkime_in_time() GROUP BY name) s JOIN sqlite_master m ON m.name = s.name
        GROUP BY m.tbl_name ORDER BY SUM(s.bytes) DESC, m.tbl_name`,
      params: []
    }]);
    return rows;
  }

  // A withPrefix copy leaves the handle to the connection that opened it
  async close () {
    await this.#tablesSearcher?.close();
    if (this.#shared) { return; }
    await this.#searcher.close();
    if (this.db.open) { this.db.close(); }
  }
}

module.exports = SQLiteConnection;
