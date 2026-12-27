/* queryLog.js  -- the last and slowest queries a db finished since the app started, for the viewer's Stats page
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const MAX_RECENT = 100;
const MAX_SLOWEST = 25;
const MAX_TEXT = 2000;

// A slice shares the whole string's memory, a copy doesn't
function clip (text, max) {
  text = String(text ?? '');
  return text.length <= max ? text : Buffer.from(text.slice(0, max)).toString();
}

class QueryLog {
  #recent = []; // oldest first
  #slowest = []; // slowest first
  #maxText;

  constructor ({ maxText = MAX_TEXT } = {}) {
    this.#maxText = maxText;
  }

  /**
   * Remember a finished query
   * @param {object} entry - id, user, time (ms since epoch it started), elapsed (seconds), state (finished, failed or
   *   cancelled), error, query and what else the db's adminLogFields has
   * @param {boolean} recent=true - false only keeps it if it is one of the slowest
   */
  add (entry, recent = true) {
    entry = { ...entry, error: clip(entry.error, this.#maxText), query: clip(entry.query, this.#maxText) };
    if (recent) { this.#recent.push(entry); }
    if (this.#recent.length > MAX_RECENT) { this.#recent.shift(); }

    if (this.#slowest.length >= MAX_SLOWEST && entry.elapsed <= this.#slowest.at(-1).elapsed) { return; }
    const at = this.#slowest.findIndex(e => e.elapsed < entry.elapsed);
    this.#slowest.splice(at < 0 ? this.#slowest.length : at, 0, entry);
    if (this.#slowest.length > MAX_SLOWEST) { this.#slowest.pop(); }
  }

  /**
   * @param {string} which - recent or slowest
   * @returns {object[]} copies the caller can change
   */
  list (which) {
    return (which === 'slowest' ? this.#slowest : this.#recent).map(e => ({ ...e }));
  }
}

module.exports = QueryLog;
