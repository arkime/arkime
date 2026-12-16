/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Where a detection came from, for the Detections page's "From" chips. Hunts and
periodic queries raise rules named hunt.<id> and query.<id>, everything else
comes from rules files, scripts and plugins.
*/
import { KIND_ICONS } from '../hunt/kinds.js';

export const DETECTION_SOURCES = [
  { id: 'capture', label: 'detections.sourceCapture', icon: 'mdi-file-code', clause: 'rule != [hunt.*,query.*]' },
  { id: 'hunt', label: 'detections.sourceHunts', icon: KIND_ICONS.hunt, clause: 'rule == hunt.*' },
  { id: 'query', label: 'detections.sourceQueries', icon: KIND_ICONS.query, clause: 'rule == query.*' }
];

const escapeRegExp = (s) => s.replace(/[.*+?^${}()|[\]\\]/g, '\\$&');

/**
 * The expression without any source chip's clause, so picking another source
 * replaces it. Only a whole top-level && term is removed; everything else
 * stays exactly as typed, quoted values and parentheses included.
 * @param {string} expression the search expression
 * @returns {string} the expression without source clauses
 */
export function withoutSourceClauses (expression) {
  let result = expression || '';
  for (const { clause } of DETECTION_SOURCES) {
    const esc = escapeRegExp(clause);
    result = result
      .replace(new RegExp(`\\s*&&\\s*${esc}(?=\\s*(&&|$))`, 'g'), '')
      .replace(new RegExp(`^\\s*${esc}\\s*(&&\\s*|$)`), '');
  }
  return result.trim();
}
