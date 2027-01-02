/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0
*/
import { reactive, ref } from 'vue';

/**
 * Shows some fields' values by a looked up label, a detection rule's name for its id
 * @param {Object} opts
 * @param {Array} opts.fields The field exps that have labels
 * @param {Function} opts.lookup async (values, scope) => { value: label }, throws when it couldn't ask
 * @param {Function} opts.scope () => what the labels depend on, the cluster
 * @param {Function} opts.skip () => true when no labels should be looked up
 * @param {number} opts.batch The most values in one lookup
 * @param {number} opts.retryMs How long a failed lookup waits before what shows it is redrawn to ask again, doubling while it keeps failing
 * @param {number} opts.maxRetryMs The longest wait
 * @param {Function} opts.setRetry (fn, ms) => schedules a retry
 * @param {number} opts.missingMs How long a value with no label waits before it is asked again, doubling each time
 * @param {number} opts.maxMissingMs The longest wait
 * @param {Function} opts.now () => the time in ms
 */
export function createValueLabels ({ fields, lookup, scope = () => '', skip = () => false, batch = 100, retryMs = 30000, maxRetryMs = 300000, setRetry = setTimeout, missingMs = 60000, maxMissingMs = 3600000, now = Date.now }) {
  const fieldSet = new Set(fields);
  const labels = reactive({}); // scope + value to its label, '' when it has none
  const requested = new Set();
  const waiting = new Set(); // failed, not asked again until the retry
  let retryTimer = null;
  let failures = 0; // lookups failed in a row
  const missing = new Map(); // a value answered with no label, its record may not be searchable yet: { at, wait }
  let queued = new Map(); // scope to its values
  let flushing = null;

  // bumped as labels load, for a chart drawn outside Vue's templates to redraw
  const version = ref(0);
  const keyOf = (s, v) => `${s}\u0000${v}`;

  async function fetchLabels (s, values) {
    for (let i = 0; i < values.length; i += batch) {
      const chunk = values.slice(i, i + batch);
      let found;
      try {
        found = await lookup(chunk, s) || {};
      } catch {
        for (const v of chunk) { requested.delete(keyOf(s, v)); waiting.add(keyOf(s, v)); }
        if (!retryTimer) {
          retryTimer = setRetry(() => { retryTimer = null; waiting.clear(); version.value++; }, Math.min(retryMs * 2 ** failures, maxRetryMs));
          failures++;
        }
        continue;
      }
      failures = 0;
      for (const v of chunk) {
        const key = keyOf(s, v);
        labels[key] = found[v] || '';
        if (found[v]) {
          missing.delete(key);
        } else {
          const m = missing.get(key);
          missing.set(key, { at: now(), wait: m ? Math.min(m.wait * 2, maxMissingMs) : missingMs });
        }
      }
      version.value++;
    }
  }

  function flush () {
    flushing ??= (async () => {
      await new Promise(resolve => setTimeout(resolve, 0)); // one lookup for a whole render's values
      while (queued.size) {
        const all = queued;
        queued = new Map();
        for (const [s, values] of all) { await fetchLabels(s, [...values]); }
      }
      flushing = null;
    })();
    return flushing;
  }

  function want (s, value) {
    const key = keyOf(s, value);
    if (requested.has(key) || waiting.has(key)) { return; }
    requested.add(key);
    if (!queued.has(s)) { queued.set(s, new Set()); }
    queued.get(s).add(value);
    flush();
  }

  const hasValueLabels = (field) => fieldSet.has(field);

  /**
   * The text to show for a field's value, reactive so a template shows the label once it loads
   * @returns {*} The label, or the value when it has none
   */
  function valueLabel (field, value) {
    if (!fieldSet.has(field) || value === undefined || value === null || value === '' || skip()) { return value; }
    const s = scope();
    const v = String(value);
    const label = labels[keyOf(s, v)];
    if (label === undefined) {
      version.value; // so what shows it redraws to ask again after a failure
      want(s, v);
    } else if (label === '') {
      const m = missing.get(keyOf(s, v));
      if (m && now() - m.at >= m.wait) {
        m.at = now();
        requested.delete(keyOf(s, v));
        want(s, v);
      }
    }
    return label || value;
  }

  /**
   * The value when valueLabel shows something else, for a hover
   * @returns {string|undefined}
   */
  function valueTitle (field, value) {
    return valueLabel(field, value) !== value ? String(value) : undefined;
  }

  return { hasValueLabels, valueLabel, valueTitle, valueLabelsVersion: version, settled: () => flushing || Promise.resolve() };
}
