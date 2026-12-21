/* esQuery.js -- the ES query DSL the viewer builds as a small tree, so a sessions db that isn't
 *               OpenSearch/Elasticsearch only compiles the tree for its own query language
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

// A node is one of:
//   { all: true }, { none: true }, { and: [nodes] }, { or: [nodes] }, { not: node }
//   { field, op, value } where op is
//     eq, in            a value or any of the values, value is an array for in
//     lookup            a shortcut, value is the terms lookup { index, id, path }
//     range             value is [[gt|gte|lt|lte, bound], ...], one value of the field meets every bound
//     exists            the field has a value
//     prefix, wildcard  a string starts with value, or matches the * and ? pattern
//     regexp            the whole string matches the ES regexp value
//     match, phrase     ES match (contains, any case) and match_phrase (contains)
// The id is the field 'id'.

function defaultUnsupported (feature) {
  return new Error(`Unsupported ${feature}`);
}

// ES refuses an empty clause, matching everything for one would drop a filter like the forced expression
function checkClause (c) {
  if (c === null || typeof c !== 'object' || Array.isArray(c) || Object.keys(c).length === 0) { throw Object.assign(new Error('Empty query clause'), { statusCode: 400 }); }
}

function fieldValue (obj, key = 'value') {
  const field = Object.keys(obj)[0];
  const v = obj[field];
  return [field, v !== null && typeof v === 'object' && !Array.isArray(v) && key in v ? v[key] : v];
}

class EsQuery {
  // The _scroll_id a sessions db returns when its first answer had every hit, Db.scroll then has nothing more
  static SCROLL_DONE = 'arkime:done';

  /**
   * The tree for an ES query clause
   * @param {object} clause - The query, like body.query
   * @param {object} [opts]
   * @param {function} [opts.unsupported] - Makes the error thrown for a clause or syntax it can't do, given its name
   */
  static parse (clause, opts = {}) {
    const unsupported = opts.unsupported ?? defaultUnsupported;
    const parse = (c) => {
      checkClause(c);
      return EsQuery.parse(c, opts);
    };

    // No query at all is every session
    if (clause === undefined) { return { all: true }; }
    checkClause(clause);
    if (clause.match_all) { return { all: true }; }
    if (clause.bool) { return EsQuery.#bool(clause.bool, parse, unsupported); }
    if (clause.term) {
      const [field, value] = fieldValue(clause.term);
      return { field, op: 'eq', value };
    }
    if (clause.terms) {
      const field = Object.keys(clause.terms)[0];
      const value = clause.terms[field];
      // An ES terms lookup ({ index, id, path }) is a shortcut reference
      if (value && !Array.isArray(value) && typeof value === 'object' && value.id !== undefined && value.path) {
        return { field, op: 'lookup', value };
      }
      return { field, op: 'in', value: Array.isArray(value) ? value : [value] };
    }
    if (clause.range) {
      const field = Object.keys(clause.range)[0];
      const range = { ...clause.range[field] };
      // the older from/to form, its ends included unless include_lower or include_upper says not
      if (range.from !== undefined && range.from !== null) { range[range.include_lower === false ? 'gt' : 'gte'] = range.from; }
      if (range.to !== undefined && range.to !== null) { range[range.include_upper === false ? 'lt' : 'lte'] = range.to; }
      const known = new Set(['gt', 'gte', 'lt', 'lte', 'from', 'to', 'include_lower', 'include_upper', 'format', 'boost', 'relation', 'time_zone']);
      const other = Object.keys(range).find(k => !known.has(k));
      if (other) { throw unsupported(`range ${other}`); }
      if (range.time_zone !== undefined && !/^(UTC|Z|[+-]00:?00|Etc\/UTC)$/i.test(String(range.time_zone))) { throw unsupported('range time_zone other than UTC'); }
      const value = ['gt', 'gte', 'lt', 'lte'].filter(op => range[op] !== undefined && range[op] !== null).map(op => [op, range[op]]);
      // with no ends, ES matches the sessions that have the field
      return value.length ? { field, op: 'range', value } : { field, op: 'exists' };
    }
    if (clause.exists) { return { field: clause.exists.field, op: 'exists' }; }
    if (clause.prefix) {
      const [field, value] = fieldValue(clause.prefix);
      return { field, op: 'prefix', value };
    }
    if (clause.wildcard) {
      const [field, value] = fieldValue(clause.wildcard);
      return { field, op: 'wildcard', value };
    }
    if (clause.regexp) {
      const [field, value] = fieldValue(clause.regexp);
      return { field, op: 'regexp', value };
    }
    if (clause.match) {
      const [field, value] = fieldValue(clause.match, 'query');
      return { field, op: 'match', value };
    }
    if (clause.match_phrase) {
      const [field, value] = fieldValue(clause.match_phrase, 'query');
      return { field, op: 'phrase', value };
    }
    if (clause.ids) { return { field: 'id', op: 'in', value: clause.ids.values || [] }; }
    if (clause.query_string) { return EsQuery.queryString(clause.query_string.query ?? clause.query_string, opts); }
    if (clause.nested) { throw unsupported('nested queries'); }
    if (clause.script) { throw unsupported('script queries'); }
    throw unsupported(`query clause ${Object.keys(clause).join(',')}`);
  }

  // ES's minimum_should_match as a count of the should clauses: 2, -1, "75%", "-25%"; a combination like "3<90%" isn't
  // translated. Anything else is refused, as a value that doesn't parse would otherwise drop the should clauses
  static #minimumShouldMatch (msm, n, dflt, unsupported) {
    if (msm === undefined || msm === null) { return dflt; }
    const m = String(msm).trim().match(/^(-?)(\d+)(%?)$/);
    if (!m) { throw unsupported(`bool minimum_should_match ${String(msm).slice(0, 50)}`); }
    let count = m[3] ? Math.floor(n * Number(m[2]) / 100) : Number(m[2]);
    if (m[1]) { count = n - count; }
    return Math.max(0, count);
  }

  // must and filter all match, each must_not doesn't, and with nothing else at least one should does
  static #bool (bool, parse, unsupported) {
    const list = (items) => items === undefined ? [] : Array.isArray(items) ? items : [items];
    const and = [...list(bool.must), ...list(bool.filter)].map(parse);
    for (const item of list(bool.must_not)) { and.push({ not: parse(item) }); }
    const should = list(bool.should);
    // checked even when it only scores and isn't translated, ES refuses an empty one anywhere
    should.forEach(checkClause);
    const min = EsQuery.#minimumShouldMatch(bool.minimum_should_match, should.length, and.length ? 0 : 1, unsupported);
    if (min > 1) { throw unsupported('bool minimum_should_match > 1'); }
    if (min === 1 && should.length) { and.push({ or: should.map(parse) }); }
    if (and.length === 0) { return { all: true }; }
    return and.length === 1 ? and[0] : { and };
  }

  /**
   * The tree for the field:value query_string syntax the viewer uses: AND, OR, NOT and parentheses,
   * with OR between terms that have neither, ES's default operator
   */
  static queryString (query, opts = {}) {
    const unsupported = opts.unsupported ?? defaultUnsupported;
    if (typeof query !== 'string') { throw unsupported('query_string object syntax'); }
    if (/[[\]{}~^]|\bTO\b|[<>]=?/.test(query)) { throw unsupported('query_string advanced syntax'); }
    const tokens = query.match(/\(|\)|\bAND\b|\bOR\b|\bNOT\b|[^\s()]+/gi) || [];
    let pos = 0;
    const peek = () => tokens[pos]?.toUpperCase();

    const term = () => {
      const token = tokens[pos++];
      if (token === undefined) { throw unsupported('query_string syntax'); }
      if (token === '(') {
        const node = or();
        if (tokens[pos++] !== ')') { throw unsupported('query_string syntax'); }
        return node;
      }
      if (token.toUpperCase() === 'NOT') { return { not: term() }; }
      const match = token.match(/^([^:]+):(.+)$/);
      if (!match) { throw unsupported('query_string free text'); }
      const value = match[2].replace(/^"|"$/g, '');
      if (value.includes('*') || value.includes('?')) { return { field: match[1], op: 'wildcard', value }; }
      return { field: match[1], op: 'eq', value: value.replace(/\\([:\\])/g, '$1') };
    };
    const and = () => {
      const nodes = [term()];
      while (peek() === 'AND') { pos++; nodes.push(term()); }
      return nodes.length === 1 ? nodes[0] : { and: nodes };
    };
    const or = () => {
      const nodes = [and()];
      while (pos < tokens.length && tokens[pos] !== ')') {
        if (peek() === 'OR') { pos++; }
        nodes.push(and());
      }
      return nodes.length === 1 ? nodes[0] : { or: nodes };
    };

    if (tokens.length === 0) { return { all: true }; }
    const tree = or();
    if (pos !== tokens.length) { throw unsupported('query_string syntax'); }
    return tree;
  }

  /**
   * ES rounds a second resolution date up for lte and gt, lte "10:27:57" means through 10:27:57.999.
   * The ms a date bound means, or the bound when it isn't a date string.
   */
  static dateBound (op, value) {
    if (typeof value !== 'string') { return value; }
    const parsed = EsQuery.parseDate(value);
    if (Number.isNaN(parsed)) { return value; }
    return (op === 'lte' || op === 'gt') && parsed % 1000 === 0 ? parsed + 999 : parsed;
  }
}

// ===========================================================================
/**
 * A date string's ms, read as UTC when it gives no zone like ES does; Date.parse would use the server's local time
 */
EsQuery.parseDate = (value) => {
  const m = String(value).match(/^(\d{4}-\d{2}-\d{2})[T ](\d{2}:\d{2}(?::\d{2}(?:\.\d+)?)?)$/);
  return Date.parse(m ? `${m[1]}T${m[2]}Z` : value);
};

module.exports = EsQuery;
