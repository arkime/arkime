/* arkimeDb.pg.js  -- Postgres collections for ArkimeDb
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const ArkimeDb = require('./arkimeDb');
const ArkimeConfig = require('./arkimeConfig');
const ArkimeUtil = require('./arkimeUtil');

// Each collection is a table of (id, doc jsonb, version). Fields are matched
// against their values as a set, so arrays and scalars behave the same,
// indexed fields are stored generated jsonb columns with an index and compare directly.
class PGCollection extends ArkimeDb.Collection {
  #pool;
  #table;
  #indexed;
  #numericIndexed;
  #sortIndexed;
  #meta;
  #inet;
  #ready;
  #readOnly;
  #op = (field, o, c, params) => compileOp(field, o, c, params, this.#indexed, this.#inet);

  // readOnly makes and changes nothing, for reading a db another process owns
  constructor (pool, prefix, collName, options, readOnly) {
    super(collName, options);
    this.#pool = pool;
    this.#readOnly = !!readOnly;
    this.#table = ArkimeDb.checkField(options.pg?.table ?? `${prefix}${options.table ?? collName}`);
    // Per prefix so clusters sharing a database never run or write each other's
    this.#meta = ArkimeDb.checkField(`${prefix}arkime_meta`);
    this.#inet = ArkimeDb.checkField(`${prefix}arkime_inet`);
    this.#indexed = new Map(ArkimeDb.indexedFields(options).map(f => [f, ArkimeDb.fieldColumn(f)]));
    this.#numericIndexed = new Set(ArkimeDb.numericIndexedFields(options));
    this.#sortIndexed = new Set(ArkimeDb.sortIndexedFields(options));
  }

  // IF NOT EXISTS still races when several processes create the same table at
  // once, so the loser's duplicate errors mean it exists now
  init () {
    if (this.#readOnly) { return Promise.resolve(); }
    this.#ready ??= (async () => {
      const t = this.#table;
      const sqls = [
        `CREATE TABLE IF NOT EXISTS ${t} (id TEXT PRIMARY KEY, doc JSONB NOT NULL, version INTEGER NOT NULL DEFAULT 1)`,
        metaTable(this.#meta),
        inetFunction(this.#inet)
      ];
      for (const [field, col] of this.#indexed) {
        sqls.push(`ALTER TABLE ${t} ADD COLUMN IF NOT EXISTS ${col} JSONB GENERATED ALWAYS AS (NULLIF(doc #> ${pathLiteral(field)}, 'null'::jsonb)) STORED`,
          `CREATE INDEX IF NOT EXISTS ${t}_${col} ON ${t} (${col})`);
        // An ascending index only reads backwards as DESC NULLS FIRST
        if (this.#sortIndexed.has(field)) {
          sqls.push(`CREATE INDEX IF NOT EXISTS ${t}_${col}_desc ON ${t} (${col} DESC NULLS LAST)`);
        }
      }
      for (const sql of sqls) {
        await this.#create(sql);
      }

      // pg_trgm lets *wildcard* searches use an index, without it they scan
      const wildcard = ArkimeDb.wildcardIndexedFields(this.options);
      if (wildcard.length) {
        try {
          await this.#create('CREATE EXTENSION IF NOT EXISTS pg_trgm');
          for (const field of wildcard) {
            const col = this.#indexed.get(field);
            await this.#create(`CREATE INDEX IF NOT EXISTS ${t}_${col}_trgm ON ${t} USING GIN ((${col} #>> '{}') gin_trgm_ops)`);
          }
        } catch (err) {
          console.log(`WARNING - no pg_trgm index on ${t}, wildcard searches of ${wildcard.join(', ')} will scan it -`, err.message);
        }
      }
    })().catch((err) => {
      this.#ready = undefined; // the next call retries, a database that was down isn't a failure for good
      throw err;
    });
    return this.#ready;
  }

  async #create (sql) {
    try {
      await this.#pool.query(sql);
    } catch (err) {
      if (!['23505', '42P07', '42710', '42701', '42723'].includes(err.code)) { throw err; }
    }
  }

  async #query (sql, params) {
    await this.init();
    return params?.[LIMITED] ? limitedQuery(this.#pool, sql, params) : this.#pool.query(sql, params);
  }

  // id COLLATE "C" can't use the primary key unless the database is C collated, so paging by it sorts
  // the rest of the table for every page, a cursor reads it once
  async * scan (size = 10000) {
    await this.init();
    yield * scanCursor(this.#pool, `SELECT id, doc FROM ${this.#table}`, size);
  }

  async get (id) {
    const { rows } = await this.#query(`SELECT doc FROM ${this.#table} WHERE id = $1`, [id]);
    return rows[0]?.doc ?? null;
  }

  async put (id, doc, { createOnly } = {}) {
    id ??= this.newId();
    const onConflict = createOnly ? 'DO NOTHING' : `DO UPDATE SET doc = excluded.doc, version = ${this.#table}.version + 1`;
    const { rowCount } = await this.#query(`INSERT INTO ${this.#table} (id, doc) VALUES ($1, $2) ON CONFLICT (id) ${onConflict}`,
      [id, jsonParam(doc)]);
    if (createOnly && rowCount === 0) { throw new ArkimeDb.ConflictError(id); }
    return id;
  }

  async getVersioned (id) {
    const { rows } = await this.#query(`SELECT doc, version FROM ${this.#table} WHERE id = $1`, [id]);
    return rows[0] ? { doc: rows[0].doc, version: rows[0].version } : null;
  }

  async putIfVersion (id, doc, version) {
    const { rowCount } = await this.#query(`UPDATE ${this.#table} SET doc = $1, version = version + 1 WHERE id = $2 AND version = $3`,
      [jsonParam(doc), id, version]);
    if (rowCount !== 1) { throw new ArkimeDb.ConflictError(id, `Document '${id}' was changed or deleted`); }
  }

  async aggregate ({ where, groupBy, metrics = {}, size = 1000 } = {}) {
    ArkimeDb.checkMetrics(metrics);
    const params = [];
    const w = compile(where, params, this.#op);
    // The id groups straight off the table, json fields join their values so every array
    // element counts. A FROM subquery can't see the table, so no (SELECT id) there.
    let from = this.#table;
    let key = `${this.#table}.id COLLATE "C"`;
    if (this.#indexed.has(ArkimeDb.checkField(groupBy))) {
      key = `${this.#table}.${this.#indexed.get(groupBy)}`;
    } else if (groupBy !== 'id') {
      from = `${this.#table}, ${valuesSource(groupBy, 'g')}`;
      key = 'g.value';
    }
    const cols = Object.entries(metrics).map(([metricName, metric]) => {
      const [op, field] = Object.entries(metric)[0];
      const v = this.#indexed.get(field) ?? `(doc #> ${pathLiteral(field)})`;
      const agg = op === 'any'
        ? `MIN(CASE WHEN jsonb_typeof(${v}) = 'string' THEN ${v} #>> '{}' END COLLATE "C")`
        : `${op.toUpperCase()}(CASE WHEN jsonb_typeof(${v}) = 'number' THEN (${v} #>> '{}')::numeric END)`;
      return `${op === 'sum' ? `COALESCE(${agg}, 0)` : agg} AS "m_${ArkimeDb.checkField(metricName)}"`;
    });
    params.push(size);
    const { rows } = await this.#query(`SELECT ${key} AS key, COUNT(*)::int AS count${cols.map(c => ', ' + c).join('')}
      FROM ${from} WHERE ${w} AND ${key} IS NOT NULL
      GROUP BY ${key} ORDER BY count DESC, ${key} LIMIT $${params.length}`, params);
    return rows.map(r => {
      const bucket = { key: r.key, count: r.count };
      for (const [metricName, metric] of Object.entries(metrics)) {
        const m = r[`m_${metricName}`];
        bucket[metricName] = m === null || metric.any ? m : Number(m);
      }
      return bucket;
    });
  }

  async nextSequence (id) {
    const t = this.#table;
    const { rows } = await this.#query(`INSERT INTO ${t} (id, doc) VALUES ($1, '{"seq":1}')
      ON CONFLICT (id) DO UPDATE SET doc = jsonb_set(${t}.doc, '{seq}', to_jsonb(COALESCE((${t}.doc->>'seq')::bigint, 0) + 1))
      RETURNING (doc->>'seq')::bigint AS seq`, [id]);
    return Number(rows[0].seq);
  }

  async lease (id, owner, ttlMs) {
    const now = Date.now();
    const t = this.#table;
    const { rowCount } = await this.#query(`INSERT INTO ${t} (id, doc) VALUES ($1, $2)
      ON CONFLICT (id) DO UPDATE SET doc = ${t}.doc || jsonb_build_object('name', $3::text, 'lastRun', $4::bigint)
      WHERE ${t}.doc->>'name' = $3 OR $4 - (${t}.doc->>'lastRun')::bigint >= $5`,
    [id, jsonParam({ name: owner, lastRun: now, enabled: false }), owner, now, ttlMs]);
    return rowCount > 0;
  }

  async update (id, fields) {
    const { set, unset } = ArkimeDb.updateParts(fields);
    const { rowCount } = await this.#query(`UPDATE ${this.#table} SET doc = (doc - $3::text[]) || $1::jsonb, version = version + 1 WHERE id = $2`,
      [jsonParam(set), id, unset]);
    return rowCount > 0;
  }

  async delete (id) {
    const { rowCount } = await this.#query(`DELETE FROM ${this.#table} WHERE id = $1`, [id]);
    return rowCount > 0;
  }

  async deleteWhere (where) {
    await this.init();
    const params = [];
    const { rowCount } = await this.#query(`DELETE FROM ${this.#table} WHERE ${compile(where, params, this.#op)}`, params);
    return rowCount;
  }

  async find ({ where, sort, from = 0, size, version } = {}) {
    const params = [];
    const w = compile(where, params, this.#op);
    const { rows: [{ total }] } = await this.#query(`SELECT COUNT(*)::int AS total FROM ${this.#table} WHERE ${w}`, params);
    if (size === 0) { return { total, data: [] }; }

    const order = [];
    for (const [field, dir] of ArkimeDb.sortList(sort)) {
      if (field === 'id') {
        order.push(`id COLLATE "C" ${dir}`);
        continue;
      }
      // jsonb numbers order numerically, so the column's index can do the sort
      if (this.#numericIndexed.has(field)) {
        order.push(`${this.#indexed.get(field)} ${dir} NULLS LAST`);
        continue;
      }
      const v = `(doc #> ${pathLiteral(field)})`;
      order.push(`(${v} IS NULL OR jsonb_typeof(${v}) = 'null')`,
        `CASE WHEN jsonb_typeof(${v}) = 'number' THEN (${v} #>> '{}')::numeric END ${dir}`,
        `(${v} #>> '{}') COLLATE "C" ${dir}`);
    }

    params.push(size ?? null, from);
    const { rows } = await this.#query(`SELECT id, doc, version FROM ${this.#table} WHERE ${w}` +
      (order.length ? ` ORDER BY ${order.join(', ')}` : '') +
      ` LIMIT $${params.length - 1} OFFSET $${params.length}`, params);

    return {
      total,
      data: rows.map(r => {
        const hit = { id: r.id, doc: r.doc };
        if (version && this.options.version) { hit.version = r.version; }
        return hit;
      })
    };
  }

  async count (where) {
    const params = [];
    const { rows } = await this.#query(`SELECT COUNT(*)::int AS total FROM ${this.#table} WHERE ${compile(where, params, this.#op)}`, params);
    return rows[0].total;
  }

  async getMeta (key) {
    const { rows } = await this.#query(`SELECT value FROM ${this.#meta} WHERE key = $1`, [`${this.#table}:${key}`]);
    return rows[0]?.value;
  }

  async setMeta (obj) {
    for (const [key, value] of Object.entries(obj)) {
      await this.#query(`INSERT INTO ${this.#meta} (key, value) VALUES ($1, $2)
        ON CONFLICT (key) DO UPDATE SET value = excluded.value`, [`${this.#table}:${key}`, jsonParam(value)]);
    }
  }
}

// jsonb can't hold a NUL or a lone surrogate, which would fail the whole write, JSON.stringify escapes both
function jsonParam (value) {
  // The character, not a \u escape, which a SQL_ASCII db refuses above 7F
  return JSON.stringify(value)?.replace(/(?<!\\)((?:\\\\)*)\\u(?:0000|d[89a-f][0-9a-f]{2})/gi, '$1\ufffd');
}

// * and ? to a LIKE pattern, LIKE's own % _ and \ are literal
function likePattern (c) {
  return String(c).replace(/[\\%_]/g, '\\$&').replace(/\*/g, '%').replace(/\?/g, '_');
}

// Postgres's regex engine only backtracks for a backreference, \digit. Lookarounds, (?flags), ***
// directors and \m \M \y \Y \Z are Postgres only. Refusing them all keeps a where matching
// what it does on the other dbs, and limitedQuery bounds the rest.
const PG_ONLY_REGEX_RE = /^\*\*\*|(?<!\\)(?:\\\\)*(?:\\[\dmMyYZ]|\(\?(?!:))/;
function regexPattern (c) {
  const pattern = String(c);
  if (PG_ONLY_REGEX_RE.test(pattern)) {
    throw new Error(`Invalid db where $regex '${pattern}', backreferences, lookarounds, (?flags) and Postgres only escapes aren't supported`);
  }
  ArkimeDb.regex(pattern);
  return pattern;
}

function jsonPath (field) {
  return `lax $${field.split('.').map(f => `."${f}"`).join('')}[*] ? (@ != null)`;
}

function metaTable (table) {
  return `CREATE TABLE IF NOT EXISTS ${table} (key TEXT PRIMARY KEY, value JSONB NOT NULL)`;
}

// arkime_inet is NULL for anything that isn't an ip, a plain cast would fail the whole query
function inetFunction (fn) {
  return `CREATE FUNCTION ${fn}(text) RETURNS inet LANGUAGE plpgsql IMMUTABLE AS
  'BEGIN RETURN $1::inet; EXCEPTION WHEN others THEN RETURN NULL; END'`;
}

function pathLiteral (field) {
  return `'{${field.split('.').join(',')}}'`;
}

// The values of a field as a set of jsonb rows, [] when missing or null. A dotted path can
// cross arrays of objects, which ES flattens, lax jsonpath unwraps them the same way.
function valuesSource (field, alias = 'e') {
  if (field.includes('.')) {
    return `jsonb_path_query(doc, '${jsonPath(field)}') AS ${alias}(value)`;
  }
  const v = `(doc #> ${pathLiteral(field)})`;
  return `jsonb_array_elements(CASE WHEN jsonb_typeof(${v}) = 'array' THEN ${v} ` +
    `WHEN ${v} IS NULL OR jsonb_typeof(${v}) = 'null' THEN '[]'::jsonb ELSE jsonb_build_array(${v}) END) AS ${alias}(value)`;
}

// The id and indexed fields hold one value so compare their column directly, which uses the index
function compileOp (field, op, c, params, indexed, inet) {
  const p = (v) => { params.push(v); return `$${params.length}`; };

  if (field === 'id') {
    switch (op) {
    case '$eq': return `id = ${p(c)}`;
    case '$ne': return `id <> ${p(c)}`;
    case '$in': return `id = ANY(${p(c)}::text[])`;
    case '$nin': return `NOT (id = ANY(${p(c)}::text[]))`;
    case '$exists': return c ? 'TRUE' : 'FALSE';
    case '$gt': return `id COLLATE "C" > ${p(c)}`;
    case '$gte': return `id COLLATE "C" >= ${p(c)}`;
    case '$lt': return `id COLLATE "C" < ${p(c)}`;
    case '$lte': return `id COLLATE "C" <= ${p(c)}`;
    case '$contains': return `strpos(id, ${p(String(c))}) > 0`;
    case '$icontains': return `strpos(lower(id), lower(${p(String(c))})) > 0`;
    case '$prefix': return `left(id, length(${p(String(c))})) = $${params.length}`;
    case '$wildcard': return `id LIKE ${p(likePattern(c))} ESCAPE '\\'`;
    case '$regex': return `id ~ ('^(?:' || ${p(regexPattern(c))} || ')$')`;
    }
  }

  let negate = false;
  if (op === '$ne') { op = '$eq'; negate = true; }
  if (op === '$nin') { op = '$in'; negate = true; }

  const col = indexed.get(field);
  const value = col ?? 'value';
  const text = `(${value} #>> '{}')`;
  let test;
  switch (op) {
  case '$eq':
    test = `${value} = ${p(jsonParam(c))}::jsonb`;
    break;
  case '$in':
    test = `${value} = ANY(${p(c.map(v => jsonParam(v)))}::jsonb[])`;
    break;
  case '$exists':
    test = 'TRUE';
    negate = !c;
    break;
  case '$gt': case '$gte': case '$lt': case '$lte': {
    // jsonb numbers order numerically, which lets a column use its index
    const cmp = { $gt: '>', $gte: '>=', $lt: '<', $lte: '<=' }[op];
    test = typeof c === 'number'
      ? `jsonb_typeof(${value}) = 'number' AND ${value} ${cmp} ${p(JSON.stringify(c))}::jsonb`
      : `jsonb_typeof(${value}) = 'string' AND ${text} COLLATE "C" ${cmp} ${p(String(c))}`;
    break;
  }
  case '$contains':
    test = `jsonb_typeof(${value}) = 'string' AND strpos(${text}, ${p(String(c))}) > 0`;
    break;
  case '$icontains':
    test = `jsonb_typeof(${value}) = 'string' AND strpos(lower(${text}), lower(${p(String(c))})) > 0`;
    break;
  case '$prefix':
    test = `jsonb_typeof(${value}) = 'string' AND left(${text}, length(${p(String(c))})) = $${params.length}`;
    break;
  case '$wildcard':
    test = `jsonb_typeof(${value}) = 'string' AND ${text} LIKE ${p(likePattern(c))} ESCAPE '\\'`;
    break;
  case '$regex':
    test = `jsonb_typeof(${value}) = 'string' AND ${text} ~ ('^(?:' || ${p(regexPattern(c))} || ')$')`;
    break;
  case '$cidr':
    test = `jsonb_typeof(${value}) = 'string' AND ${inet}(${text}) <<= ${p(String(c))}::inet`;
    break;
  }

  if (col) {
    const direct = `(${col} IS NOT NULL AND ${test})`;
    return negate ? `NOT COALESCE(${direct}, FALSE)` : direct;
  }
  const sql = `EXISTS (SELECT 1 FROM ${valuesSource(field)} WHERE ${test})`;
  return negate ? `NOT ${sql}` : sql;
}

// op compiles one field condition, so json and typed collections share the boolean structure
function compile (where, params, op) {
  if (!where) { return 'TRUE'; }
  if (ArkimeDb.isUserWhere(where)) { params[LIMITED] = true; }
  const parts = [];
  for (const [key, cond] of Object.entries(where)) {
    if (key === '$or') {
      parts.push(cond.length ? `(${cond.map(w => compile(w, params, op)).join(' OR ')})` : 'FALSE');
    } else if (key === '$and') {
      parts.push(cond.length ? `(${cond.map(w => compile(w, params, op)).join(' AND ')})` : 'TRUE');
    } else if (key === '$not') {
      parts.push(`NOT (${compile(cond, params, op)})`);
    } else {
      ArkimeDb.checkField(key);
      for (const [o, c] of ArkimeDb.condOps(cond)) {
        if (ArkimeDb.isSlowOp(o)) { params[LIMITED] = true; }
        parts.push(op(key, o, c, params));
      }
    }
  }
  return parts.length ? parts.join(' AND ') : 'TRUE';
}

// ES mapping types to the column a typed collection gives them
const PG_TYPES = {
  long: 'bigint', date: 'bigint', integer: 'integer', short: 'smallint', byte: 'smallint',
  float: 'real', double: 'double precision', keyword: 'text', text: 'text', boolean: 'boolean'
};
const PG_NUMERIC = new Set(['bigint', 'integer', 'smallint', 'real', 'double precision', 'numeric']);

// Each field of a typed collection is its own column, quoted so it keeps its case. Columns a
// newer version added are read and written too, a doc only has the fields that aren't null.
class PGTypedCollection extends ArkimeDb.Collection {
  #pool;
  #table;
  #columns = new Map(); // field -> pg type, every column the table has
  #meta;
  #inet;
  #ready;
  #readOnly;
  #op = (field, o, c, params) => compileTypedOp(field, o, c, params, this.#columns, this.#inet);

  // readOnly only reads the table's columns, it makes and changes nothing
  constructor (pool, prefix, collName, options, readOnly) {
    super(collName, options);
    this.#pool = pool;
    this.#readOnly = !!readOnly;
    this.#table = ArkimeDb.checkField(options.pg?.table ?? `${prefix}${options.table ?? collName}`);
    this.#meta = ArkimeDb.checkField(`${prefix}arkime_meta`);
    this.#inet = ArkimeDb.checkField(`${prefix}arkime_inet`);
  }

  // Columns are only added when missing, an ALTER takes a lock even when the column exists
  init () {
    this.#ready ??= (async () => {
      const t = this.#table;
      if (this.#readOnly) {
        this.#columns = await this.#tableColumns();
        return;
      }
      await this.#create(`CREATE TABLE IF NOT EXISTS ${t} (id TEXT PRIMARY KEY, version INTEGER NOT NULL DEFAULT 1)`);
      await this.#create(metaTable(this.#meta));
      await this.#create(inetFunction(this.#inet));

      const want = ArkimeDb.fieldTypes(this.options).map(([field, type]) => {
        if (field.includes('.')) { throw new Error(`typed ${t} field '${field}' can't be nested`); }
        if (!PG_TYPES[type]) { throw new Error(`typed ${t} field '${field}' has unsupported type '${type}'`); }
        return [field, PG_TYPES[type]];
      });
      const have = await this.#tableColumns();
      const missing = want.filter(([field]) => !have.has(field));
      if (missing.length) {
        const client = await checkout(this.#pool);
        try {
          await client.query('BEGIN');
          await client.query("SET LOCAL lock_timeout = '10s'");
          await client.query(`ALTER TABLE ${t} ${missing.map(([field, type]) => `ADD COLUMN IF NOT EXISTS "${field}" ${type}`).join(', ')}`);
          await client.query('COMMIT');
        } catch (err) {
          await client.query('ROLLBACK');
          if (err.code !== '42701') { throw err; }
        } finally {
          giveBack(client);
        }
      }
      this.#columns = await this.#tableColumns();

      for (const field of ArkimeDb.indexedFields(this.options)) {
        const col = ArkimeDb.fieldColumn(field);
        await this.#create(`CREATE INDEX IF NOT EXISTS ${t}_${col} ON ${t} ("${field}")`);
        if (ArkimeDb.sortIndexedFields(this.options).includes(field)) {
          await this.#create(`CREATE INDEX IF NOT EXISTS ${t}_${col}_desc ON ${t} ("${field}" DESC NULLS LAST)`);
        }
      }
    })().catch((err) => {
      this.#ready = undefined; // the next call retries, a database that was down isn't a failure for good
      throw err;
    });
    return this.#ready;
  }

  async #tableColumns () {
    const { rows } = await this.#pool.query(`SELECT column_name, data_type FROM information_schema.columns
      WHERE table_schema = current_schema() AND table_name = $1 AND column_name NOT IN ('id', 'version')`, [this.#table]);
    return new Map(rows.map(r => [r.column_name, r.data_type]));
  }

  async #create (sql) {
    try {
      await this.#pool.query(sql);
    } catch (err) {
      if (!['23505', '42P07', '42710', '42701', '42723'].includes(err.code)) { throw err; }
    }
  }

  async #query (sql, params) {
    await this.init();
    return params?.[LIMITED] ? limitedQuery(this.#pool, sql, params) : this.#pool.query(sql, params);
  }

  #cols (fields) {
    return fields.map(f => `"${f}"`).join(', ');
  }

  async * scan (size = 10000) {
    await this.init();
    yield * scanCursor(this.#pool, `SELECT id, ${this.#doc()} AS doc FROM ${this.#table} r`, size);
  }

  // The doc from a row aliased r, only the asked for fields when there are some
  #doc (fields) {
    const known = fields?.filter(f => this.#columns.has(f));
    if (!known?.length) { return 'jsonb_strip_nulls(to_jsonb(r) - \'id\' - \'version\')'; }
    return `jsonb_strip_nulls(jsonb_build_object(${known.map(f => `'${f}', r."${f}"`).join(', ')}))`;
  }

  #checkFields (names) {
    for (const field of names) {
      if (!this.#columns.has(field)) { throw new Error(`${this.#table} has no column for '${field}'`); }
    }
  }

  async get (id) {
    const { rows } = await this.#query(`SELECT ${this.#doc()} AS doc FROM ${this.#table} r WHERE id = $1`, [id]);
    return rows[0]?.doc ?? null;
  }

  // Every column is written, so fields missing from the doc become null like a doc replace
  async put (id, doc, { createOnly } = {}) {
    await this.init();
    this.#checkFields(Object.keys(doc));
    id ??= this.newId();
    const t = this.#table;
    const fields = [...this.#columns.keys()];
    const onConflict = createOnly
      ? 'DO NOTHING'
      : `DO UPDATE SET ${fields.map(f => `"${f}" = excluded."${f}"`).join(', ')}, version = ${t}.version + 1`;
    const { rowCount } = await this.#query(`INSERT INTO ${t} (id, ${this.#cols(fields)})
      SELECT $1, ${fields.map(f => `p."${f}"`).join(', ')} FROM jsonb_populate_record(NULL::${t}, $2::jsonb) p
      ON CONFLICT (id) ${onConflict}`, [id, jsonParam(doc)]);
    if (createOnly && rowCount === 0) { throw new ArkimeDb.ConflictError(id); }
    return id;
  }

  async getVersioned (id) {
    const { rows } = await this.#query(`SELECT ${this.#doc()} AS doc, version FROM ${this.#table} r WHERE id = $1`, [id]);
    return rows[0] ? { doc: rows[0].doc, version: rows[0].version } : null;
  }

  async putIfVersion (id, doc, version) {
    await this.init();
    this.#checkFields(Object.keys(doc));
    const fields = [...this.#columns.keys()];
    const { rowCount } = await this.#query(`UPDATE ${this.#table} SET (${this.#cols(fields)}) =
      (SELECT ${fields.map(f => `p."${f}"`).join(', ')} FROM jsonb_populate_record(NULL::${this.#table}, $1::jsonb) p),
      version = version + 1 WHERE id = $2 AND version = $3`, [jsonParam(doc), id, version]);
    if (rowCount !== 1) { throw new ArkimeDb.ConflictError(id, `Document '${id}' was changed or deleted`); }
  }

  async update (id, fields) {
    await this.init();
    const { set, unset } = ArkimeDb.updateParts(fields);
    const names = [...Object.keys(set), ...unset];
    this.#checkFields(names);
    if (!names.length) { return (await this.get(id)) !== null; }
    const { rowCount } = await this.#query(`UPDATE ${this.#table} SET (${this.#cols(names)}) =
      (SELECT ${names.map(f => `p."${f}"`).join(', ')} FROM jsonb_populate_record(NULL::${this.#table}, $1::jsonb) p),
      version = version + 1 WHERE id = $2`, [jsonParam(set), id]);
    return rowCount > 0;
  }

  async delete (id) {
    const { rowCount } = await this.#query(`DELETE FROM ${this.#table} WHERE id = $1`, [id]);
    return rowCount > 0;
  }

  // The columns must be known before compiling a where
  async deleteWhere (where) {
    await this.init();
    const params = [];
    const { rowCount } = await this.#query(`DELETE FROM ${this.#table} WHERE ${compile(where, params, this.#op)}`, params);
    return rowCount;
  }

  async count (where) {
    await this.init();
    const params = [];
    const { rows } = await this.#query(`SELECT COUNT(*)::int AS total FROM ${this.#table} WHERE ${compile(where, params, this.#op)}`, params);
    return rows[0].total;
  }

  async find ({ where, sort, from = 0, size, version, fields } = {}) {
    await this.init();
    const params = [];
    const w = compile(where, params, this.#op);
    const { rows: [{ total }] } = await this.#query(`SELECT COUNT(*)::int AS total FROM ${this.#table} WHERE ${w}`, params);
    if (size === 0) { return { total, data: [] }; }

    const order = [];
    for (const [field, dir] of ArkimeDb.sortList(sort)) {
      if (field === 'id') {
        order.push(`id COLLATE "C" ${dir}`);
      } else if (this.#columns.has(field)) {
        const collate = PG_NUMERIC.has(this.#columns.get(field)) ? '' : ' COLLATE "C"';
        order.push(`"${field}"${collate} ${dir} NULLS LAST`);
      }
    }

    params.push(size ?? null, from);
    const { rows } = await this.#query(`SELECT id, ${this.#doc(fields)} AS doc, version FROM ${this.#table} r WHERE ${w}` +
      (order.length ? ` ORDER BY ${order.join(', ')}` : '') +
      ` LIMIT $${params.length - 1} OFFSET $${params.length}`, params);

    return {
      total,
      data: rows.map(r => {
        const hit = { id: r.id, doc: r.doc };
        if (version && this.options.version) { hit.version = r.version; }
        return hit;
      })
    };
  }

  async aggregate ({ where, groupBy, metrics = {}, size = 1000 } = {}) {
    ArkimeDb.checkMetrics(metrics);
    await this.init();
    const params = [];
    const w = compile(where, params, this.#op);
    let key = 'id COLLATE "C"';
    let numericKey = false;
    if (ArkimeDb.checkField(groupBy) !== 'id') {
      if (!this.#columns.has(groupBy)) { return []; }
      key = `"${groupBy}"`;
      numericKey = PG_NUMERIC.has(this.#columns.get(groupBy));
    }
    const cols = Object.entries(metrics).map(([metricName, metric]) => {
      const [op, field] = Object.entries(metric)[0];
      if (op === 'any') {
        return `MIN(${this.#columns.has(field) ? `"${field}"::text` : 'NULL::text'} COLLATE "C") AS "m_${ArkimeDb.checkField(metricName)}"`;
      }
      const v = PG_NUMERIC.has(this.#columns.get(field)) ? `"${field}"` : 'NULL::numeric';
      const agg = `${op.toUpperCase()}(${v})`;
      return `${op === 'sum' ? `COALESCE(${agg}, 0)` : agg} AS "m_${ArkimeDb.checkField(metricName)}"`;
    });
    params.push(size);
    const { rows } = await this.#query(`SELECT ${key} AS key, COUNT(*)::int AS count${cols.map(c => ', ' + c).join('')}
      FROM ${this.#table} WHERE ${w} AND ${key} IS NOT NULL
      GROUP BY ${key} ORDER BY count DESC, ${key} LIMIT $${params.length}`, params);
    return rows.map(r => {
      const bucket = { key: numericKey ? Number(r.key) : r.key, count: r.count };
      for (const [metricName, metric] of Object.entries(metrics)) {
        const m = r[`m_${metricName}`];
        bucket[metricName] = m === null || metric.any ? m : Number(m);
      }
      return bucket;
    });
  }

  async nextSequence () {
    throw new Error(`nextSequence isn't supported on typed ${this.#table}`);
  }

  async lease () {
    throw new Error(`lease isn't supported on typed ${this.#table}`);
  }

  async getMeta (key) {
    const { rows } = await this.#query(`SELECT value FROM ${this.#meta} WHERE key = $1`, [`${this.#table}:${key}`]);
    return rows[0]?.value;
  }

  async setMeta (obj) {
    for (const [key, value] of Object.entries(obj)) {
      await this.#query(`INSERT INTO ${this.#meta} (key, value) VALUES ($1, $2)
        ON CONFLICT (key) DO UPDATE SET value = excluded.value`, [`${this.#table}:${key}`, jsonParam(value)]);
    }
  }
}

// A typed column holds one value of its type, a field with no column is never there
function compileTypedOp (field, op, c, params, columns, inet) {
  if (field === 'id') { return compileOp(field, op, c, params, new Map()); }
  const p = (v) => { params.push(v); return `$${params.length}`; };

  let negate = false;
  if (op === '$ne') { op = '$eq'; negate = true; }
  if (op === '$nin') { op = '$in'; negate = true; }

  const type = columns.get(field);
  const col = `"${field}"`;
  const numeric = PG_NUMERIC.has(type);
  const isText = type === 'text';
  // A value only matches a column it could be stored in, like an ES term on the wrong type
  const fits = (v) => numeric ? (typeof v === 'number' || (typeof v === 'string' && v.trim() !== '' && Number.isFinite(Number(v)))) : isText ? (typeof v === 'string' || typeof v === 'number') : typeof v === 'boolean';
  const cast = (v) => numeric ? Number(v) : isText ? String(v) : v;

  if (op === '$exists') {
    const exists = type ? `${col} IS NOT NULL` : 'FALSE';
    return c ? exists : `NOT ${exists}`;
  }

  let test = 'FALSE';
  if (type) {
    switch (op) {
    case '$eq':
      if (fits(c)) { test = `${col} = ${p(cast(c))}`; }
      break;
    case '$in': {
      const vals = c.filter(fits).map(cast);
      if (vals.length) { test = `${col} = ANY(${p(vals)}::${type}[])`; }
      break;
    }
    case '$gt': case '$gte': case '$lt': case '$lte': {
      const cmp = { $gt: '>', $gte: '>=', $lt: '<', $lte: '<=' }[op];
      if (numeric && typeof c === 'number') { test = `${col} ${cmp} ${p(c)}`; }
      if (isText && typeof c === 'string') { test = `${col} COLLATE "C" ${cmp} ${p(c)}`; }
      break;
    }
    case '$contains':
      if (isText) { test = `strpos(${col}, ${p(String(c))}) > 0`; }
      break;
    case '$icontains':
      if (isText) { test = `strpos(lower(${col}), lower(${p(String(c))})) > 0`; }
      break;
    case '$prefix':
      if (isText) { test = `left(${col}, length(${p(String(c))})) = $${params.length}`; }
      break;
    case '$wildcard':
      if (isText) { test = `${col} LIKE ${p(likePattern(c))} ESCAPE '\\'`; }
      break;
    case '$regex':
      if (isText) { test = `${col} ~ ('^(?:' || ${p(regexPattern(c))} || ')$')`; }
      break;
    case '$cidr':
      if (isText) { test = `${inet}(${col}) <<= ${p(String(c))}::inet`; }
      break;
    }
  }

  const direct = type ? `(${col} IS NOT NULL AND ${test})` : 'FALSE';
  return negate ? `NOT COALESCE(${direct}, FALSE)` : direct;
}

// Like the OpenSearch/Elasticsearch connections, a remote server's certificate is verified with caTrustFile
// or the system CAs, and --insecure still requires TLS. Ssl settings in the url win, loopback and unix
// socket servers are left alone.
function sslOptions (url, options) {
  let params;
  try { params = new URL(url).searchParams; } catch (e) { params = new URLSearchParams(); }
  if (['ssl', 'sslmode', 'sslcert', 'sslkey', 'sslrootcert'].some(k => params.has(k))) { return undefined; }
  // Unparseable is remote, a parse that isn't pg's could miss the host pg uses
  if (ArkimeConfig.isLoopbackHost(PGConnection.tlsHost(url))) { return undefined; }
  return ArkimeUtil.tlsOptionsOrExit({
    insecure: options.insecure ?? ArkimeConfig.insecure,
    caTrustFile: options.caTrustFile ?? ArkimeConfig.get('caTrustFile')
  }, 'Postgres');
}

// Set on a query's params when its where came from what a user typed or matches text
const LIMITED = Symbol('limited');

// The pool only listens for errors on idle clients, a server restart is an error event on a client that is
// checked out too, and without a listener that ends the process. The query it was running fails either way.
function ignoreError () {}

async function checkout (pool) {
  const client = await pool.connect();
  client.on('error', ignoreError);
  return client;
}

function giveBack (client, broken) {
  client.off('error', ignoreError);
  client.release(broken);
}

// A whole table a page at a time through a cursor, in one read only transaction so the pages are one snapshot
async function * scanCursor (pool, sql, size) {
  // the rows fetched and the end test use the same size, a size that isn't one would never end
  const n = Math.max(1, parseInt(size, 10) || 10000);
  const client = await checkout(pool);
  let failed = true;
  try {
    await client.query('BEGIN ISOLATION LEVEL REPEATABLE READ READ ONLY');
    await client.query(`DECLARE arkime_scan NO SCROLL CURSOR FOR ${sql}`);
    for (;;) {
      const { rows } = await client.query(`FETCH ${n} FROM arkime_scan`);
      if (rows.length) { yield rows.map(r => ({ id: r.id, doc: r.doc })); }
      if (rows.length < n) { break; }
    }
    await client.query('COMMIT');
    failed = false;
  } finally {
    if (failed) { await client.query('ROLLBACK').catch(() => {}); }
    // a client left mid transaction by an error or an abandoned scan isn't reused
    giveBack(client, failed);
  }
}

const limitedSlots = new WeakMap(); // pool -> SearchSlots

// A user's search can run long, so each runs with postgresPatternTimeout and only a couple at a
// time per pool, the rest of the pool stays free for everything else
async function limitedQuery (pool, sql, params) {
  let slots = limitedSlots.get(pool);
  if (!slots) {
    slots = new ArkimeDb.SearchSlots();
    limitedSlots.set(pool, slots);
  }
  const done = await slots.take();

  try {
    const timeout = parseInt(ArkimeConfig.get('postgresPatternTimeout', 60), 10) || 0;
    const client = await checkout(pool);
    let broken;
    try {
      await client.query('BEGIN');
      await client.query(`SET LOCAL statement_timeout = ${Math.max(0, timeout) * 1000}`);
      const result = await client.query(sql, params);
      await client.query('COMMIT');
      return result;
    } catch (err) {
      await client.query('ROLLBACK').catch((e) => { broken = e; });
      throw err;
    } finally {
      giveBack(client, broken);
    }
  } finally {
    done();
  }
}

// pg_buffercache has a row per shared buffer, millions on a big server, so its scan is reused for a minute
const CACHED_MS = 60000;
// A VACUUM holds a pool connection until it ends, only a couple run at once
const MAX_VACUUMS = 2;

class PGConnection {
  pool;
  prefix;
  #dbKey;
  #cached = { at: 0, map: undefined };
  #vacuuming = new Set();
  #closed = false;
  #collections = new Map();
  #readOnly;

  /**
   * @param {object} options - prefix, readOnly makes no tables and its sessions refuse any write, so a role that can
   *   only SELECT or a hot standby can be read
   */
  constructor (url, options) {
    const { Pool } = require('pg');
    this.prefix = options.prefix ?? '';
    this.#readOnly = !!options.readOnly;
    if (options.pool) {
      this.pool = options.pool;
      this.#dbKey = options.dbKey;
      return;
    }
    const connectionString = url.replace(/^postgres(ql)?:/, 'postgres:');
    this.#dbKey = connectionString;
    this.pool = new Pool({
      connectionString,
      ssl: sslOptions(connectionString, options),
      application_name: 'arkime',
      ...(this.#readOnly ? { options: '-c default_transaction_read_only=on' } : {})
    });
    // An idle client losing its connection, like a Postgres restart, is an error event that would
    // otherwise end the process. The pool drops that client and the next query connects again.
    this.pool.on('error', (err) => {
      console.log('ERROR - Postgres idle connection lost:', err.message);
    });
  }

  withPrefix (prefix) {
    return prefix === this.prefix ? this : new PGConnection(undefined, { pool: this.pool, prefix, dbKey: this.#dbKey, readOnly: this.#readOnly });
  }

  // Collections make their own tables, so Postgres has everything the db.pl schema version it matches has
  async schemaVersion () {
    return ArkimeDb.SCHEMA_VERSION;
  }

  // A collection a newer version no longer uses
  async dropCollection (collName) {
    this.#collections.delete(collName);
    await this.pool.query(`DROP TABLE IF EXISTS ${ArkimeDb.checkField(`${this.prefix}${collName}`)}`);
  }

  collection (collName, options = {}) {
    let coll = this.#collections.get(collName);
    if (!coll) {
      coll = new (options.typed ? PGTypedCollection : PGCollection)(this.pool, this.prefix, collName, options, this.#readOnly);
      this.#collections.set(collName, coll);
    }
    return coll;
  }

  // Does the collection's table exist, without creating it
  async hasCollection (collName, options = {}) {
    const table = ArkimeDb.checkField(options.pg?.table ?? `${this.prefix}${options.table ?? collName}`);
    const { rows } = await this.pool.query('SELECT to_regclass($1) IS NOT NULL AS has', [table]);
    return rows[0].has;
  }

  // --------------------------------------------------------------------------
  // Admin: the Stats tab's running queries, connections to the same url are one db
  // --------------------------------------------------------------------------
  get adminName () { return 'PG'; }
  get dbName () { return 'Postgres'; }
  async serverVersion () {
    const { rows } = await this.pool.query("SELECT current_setting('server_version') AS v");
    return rows[0].v.split(' ')[0];
  }
  get adminFields () { return ['elapsed', 'state', 'query', 'dbUser', 'app', 'id']; }
  get adminKey () { return this.#dbKey ?? this.pool; }

  // The active connections to this database, the Arkime ones have application_name arkime. now() is when this
  // query started, a query that started since would have a negative elapsed
  async adminQueries () {
    const { rows } = await this.pool.query(`SELECT pid, usename, application_name, state,
        GREATEST(0, EXTRACT(EPOCH FROM (clock_timestamp() - query_start))) AS elapsed, left(query, 2000) AS query
      FROM pg_stat_activity
      WHERE datname = current_database() AND pid <> pg_backend_pid() AND backend_type = 'client backend' AND state <> 'idle'`);
    return rows.map(row => ({
      id: String(row.pid),
      user: '',
      dbUser: row.usename ?? '',
      app: row.application_name ?? '',
      state: row.state ?? '',
      elapsed: Number(row.elapsed) || 0,
      cancelled: false,
      query: row.query ?? ''
    }));
  }

  // Cancels the query running on that connection of this database, an idle in transaction one has no query
  // to cancel so its connection is ended. Postgres only lets the same role or a pg_signal_backend one do it
  async adminKillQuery (id) {
    if (!/^\d{1,10}$/.test(id) || Number(id) > 2147483647) { return false; }
    const { rows } = await this.pool.query(`SELECT CASE WHEN state LIKE 'idle in transaction%' THEN pg_terminate_backend(pid)
        ELSE pg_cancel_backend(pid) END AS ok
      FROM pg_stat_activity WHERE pid = $1 AND datname = current_database()`, [Number(id)]);
    return rows[0]?.ok === true;
  }

  // Every table of this database the role can see, like ES Indices lists every index
  get adminTablesName () { return 'Tables'; }
  get adminTableFields () { return ['table', 'rows', 'dead', 'tableBytes', 'indexBytes', 'cached', 'lastVacuum', 'lastAnalyze']; }
  get adminTableActions () { return ['vacuum']; }

  async adminTables () {
    const { rows } = await this.pool.query(`SELECT relid, schemaname, relname, n_live_tup, n_dead_tup,
        pg_table_size(relid) AS table_bytes, pg_indexes_size(relid) AS index_bytes,
        EXTRACT(EPOCH FROM greatest(last_vacuum, last_autovacuum)) AS last_vacuum,
        EXTRACT(EPOCH FROM greatest(last_analyze, last_autoanalyze)) AS last_analyze
      FROM pg_stat_user_tables`);
    const cached = await this.#adminCached();
    return rows.map(row => ({
      id: JSON.stringify([row.schemaname, row.relname]),
      table: row.schemaname === 'public' ? row.relname : `${row.schemaname}.${row.relname}`,
      rows: Number(row.n_live_tup),
      dead: Number(row.n_dead_tup),
      tableBytes: Number(row.table_bytes),
      indexBytes: Number(row.index_bytes),
      cached: cached ? (cached.get(row.relid) ?? 0) : null,
      lastVacuum: Number(row.last_vacuum) * 1000 || null,
      lastAnalyze: Number(row.last_analyze) * 1000 || null
    }));
  }

  // Bytes of each table, its TOAST and their indexes in shared buffers, only with the pg_buffercache extension
  // and a role that may read it, else undefined. The scan is reused for CACHED_MS, a running one included
  #adminCached () {
    if (Date.now() - this.#cached.at >= CACHED_MS) {
      this.#cached = { at: Date.now(), map: this.#readCached() };
    }
    return this.#cached.map;
  }

  async #readCached () {
    try {
      const { rows } = await this.pool.query(`WITH cached AS (
          SELECT c.oid AS relid, count(*) AS buffers FROM pg_buffercache b JOIN pg_class c ON b.relfilenode = pg_relation_filenode(c.oid)
          WHERE b.reldatabase = (SELECT oid FROM pg_database WHERE datname = current_database()) GROUP BY c.oid)
        SELECT t.relid, sum(cached.buffers) * current_setting('block_size')::bigint AS bytes
        FROM pg_stat_user_tables t JOIN pg_class tc ON tc.oid = t.relid
          JOIN cached ON cached.relid IN (t.relid, tc.reltoastrelid)
            OR cached.relid IN (SELECT indexrelid FROM pg_index WHERE indrelid IN (t.relid, tc.reltoastrelid))
        GROUP BY t.relid`);
      return new Map(rows.map(row => [row.relid, Number(row.bytes)]));
    } catch (err) {
      return undefined;
    }
  }

  // A vacuum can take a while so it isn't waited for
  async adminTableAction (id, action) {
    let schema, table;
    try { [schema, table] = JSON.parse(id); } catch (err) { return false; }
    if (action !== 'vacuum' || typeof schema !== 'string' || typeof table !== 'string') { return false; }
    const { rows } = await this.pool.query('SELECT 1 FROM pg_stat_user_tables WHERE schemaname = $1 AND relname = $2', [schema, table]);
    if (!rows.length) { return false; }
    const ident = (s) => '"' + s.replace(/"/g, '""') + '"';
    const target = `${ident(schema)}.${ident(table)}`;
    if (this.#vacuuming.has(target)) { throw Object.assign(new Error('That table is already being vacuumed'), { statusCode: 409, i18n: 'api.stats.alreadyVacuuming' }); }
    if (this.#vacuuming.size >= MAX_VACUUMS) { throw Object.assign(new Error(`Already vacuuming ${MAX_VACUUMS} tables, try again later`), { statusCode: 409, i18n: 'api.stats.tooManyVacuums', i18nParams: { max: MAX_VACUUMS } }); }
    this.#vacuuming.add(target);
    this.pool.query(`VACUUM (ANALYZE) ${target}`).catch((err) => {
      console.log(`ERROR - Postgres vacuum of ${ArkimeUtil.sanitizeStr(target)} failed:`, ArkimeUtil.sanitizeLine(err.message));
    }).finally(() => { this.#vacuuming.delete(target); });
    return true;
  }

  /**
   * The host pg will connect to, PGHOST and a repeated ?host= included, '' when pg can't parse it so it counts as remote
   */
  static tlsHost (url) {
    try {
      const ConnectionParameters = require('pg/lib/connection-parameters');
      return new ConnectionParameters({ connectionString: url }).host ?? '';
    } catch (e) {
      return '';
    }
  }

  async close () {
    if (this.#closed) { return; }
    this.#closed = true;
    await this.pool.end();
  }
}

module.exports = PGConnection;
