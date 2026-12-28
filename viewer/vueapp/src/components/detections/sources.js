/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Where a detection came from, for the Detections page's "From" chips. Hunts and
periodic queries raise rules named hunt.<id> and query.<id>, Featherprint
featherprint.<event>, everything else comes from rules files, scripts and plugins.
*/
import { KIND_ICONS } from '../hunt/kinds.js';

export const DETECTION_SOURCES = [
  { id: 'capture', label: 'detections.sourceCapture', icon: 'mdi-file-code', clause: 'rule != [hunt.*,query.*,featherprint.*]' },
  { id: 'hunt', label: 'detections.sourceHunts', icon: KIND_ICONS.hunt, clause: 'rule == hunt.*' },
  { id: 'query', label: 'detections.sourceQueries', icon: KIND_ICONS.query, clause: 'rule == query.*' },
  { id: 'featherprint', label: 'detections.sourceFeatherprint', icon: 'mdi-fingerprint', clause: 'rule == featherprint.*' }
];

/**
 * The top-level && terms of an expression, undefined when it has a top-level ||
 * or doesn't balance. Quoted values, regexes, lists and parentheses stay whole.
 * @param {string} expression the search expression
 * @returns {string[]|undefined} the terms
 */
export function andTerms (expression) {
  const s = expression || '';
  const terms = [];
  let depth = 0;
  let quote = '';
  let last = '';
  let start = 0;
  for (let i = 0; i < s.length; i++) {
    const c = s[i];
    if (quote) {
      if (c === '\\') { i++; } else if (c === quote) { quote = ''; last = c; }
      continue;
    }
    if (c === '"' || (c === '/' && /^[=,[]?$/.test(last))) {
      quote = c;
    } else if (c === '(' || c === '[') {
      depth++;
    } else if (c === ')' || c === ']') {
      if (--depth < 0) { return undefined; }
    } else if (depth === 0 && s.startsWith('||', i)) {
      return undefined;
    } else if (depth === 0 && s.startsWith('&&', i)) {
      terms.push(s.slice(start, i).trim());
      start = i + 2;
      i++;
    }
    if (c.trim()) { last = c; }
  }
  if (quote || depth) { return undefined; }
  terms.push(s.slice(start).trim());
  return terms.filter(Boolean);
}

/**
 * The expression with clause added, replacing any top-level term on the same field
 * @param {string} expression the search expression
 * @param {string} field the field clause is on
 * @param {string} clause the clause to add
 * @returns {string} the new expression
 */
export function setClause (expression, field, clause) {
  const expr = (expression || '').trim();
  if (!expr) { return clause; }
  const terms = andTerms(expr);
  if (!terms) { return `${expr.includes('||') ? `(${expr})` : expr} && ${clause}`; }
  const same = new RegExp(`^${field}\\s*(==|!=|<=|>=|<|>)`);
  return [...terms.filter(p => !same.test(p)), clause].join(' && ');
}
