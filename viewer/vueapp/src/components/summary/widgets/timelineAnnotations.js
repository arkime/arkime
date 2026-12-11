/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

A timeline's annotations (timeline and area widgets): markers drawn over the
graph at the times something happened. A note is a time with a label, kept
in the widget; a search is an expression whose matching sessions are
counted per time bucket (the widget's own timeline with the expression ANDed
in), each run of buckets with matches drawn as one band. Pure JS: no DOM.
*/

// how many a widget draws, each search is one more timeline request
export const MAX_ANNOTATIONS = 3;
export const ANNOTATION_KINDS = ['note', 'search'];
// the colors one can take: a saved one is only kept when it is one of these,
// so a shared dashboard can't put anything else in the tooltip's style
export const ANNOTATION_COLORS = ['#e53935', '#8e24aa', '#1e88e5', '#00897b', '#fb8c00', '#757575'];
const LABEL_MAX = 64;
const EXPRESSION_MAX = 1024;

/**
 * A saved widget's annotations, each with the right types: [{ kind: 'note',
 * time (seconds), label, color }] or [{ kind: 'search', expression, label,
 * color }]. A note without a time and a search without an expression are
 * left out, and at most MAX_ANNOTATIONS are kept.
 */
export function normalizeAnnotations (list) {
  if (!Array.isArray(list)) { return []; }
  const out = [];
  for (const a of list) {
    if (out.length >= MAX_ANNOTATIONS) { break; }
    if (!a || typeof a !== 'object') { continue; }
    const kind = ANNOTATION_KINDS.includes(a.kind) ? a.kind : 'search';
    const label = typeof a.label === 'string' ? a.label.trim().slice(0, LABEL_MAX) : '';
    const color = ANNOTATION_COLORS.includes(a.color) ? a.color : ANNOTATION_COLORS[out.length % ANNOTATION_COLORS.length];
    if (kind === 'note') {
      const time = (typeof a.time === 'number' || typeof a.time === 'string') ? Math.floor(Number(a.time)) : NaN;
      if (!(time > 0)) { continue; }
      out.push({ kind, time, label, color });
    } else {
      const expression = typeof a.expression === 'string' ? a.expression.trim().slice(0, EXPRESSION_MAX) : '';
      if (!expression) { continue; }
      out.push({ kind, expression, label, color });
    }
  }
  return out;
}

/** What an annotation is called: its label, else a search's expression. */
export function annotationLabel (a) {
  return a?.label || (a?.kind === 'search' ? a.expression : '') || '';
}

/** The annotations that are searches, in order (each one more timeline request). */
export function annotationSearches (annotations) {
  return (annotations || []).filter(a => a.kind === 'search');
}

/**
 * A widget as an annotation search fetches its timeline: the session count,
 * unsplit and without a comparison, with the search ANDed into the widget's
 * own expression (so its View and the page's search still apply).
 */
export function annotationWidget (widget, annotation) {
  const own = (widget?.expression || '').trim();
  const expression = own ? `(${own}) && (${annotation.expression})` : annotation.expression;
  return { ...widget, metricType: 'sessions', metricAgg: 'sum', splitField: '', compare: '', expression };
}

/**
 * The runs of time buckets a search matched: points are [[ms, sessions]]
 * (a histo series, one per bucket start), and a bucket with sessions that
 * starts where the last run ends adds to it. Returns [{ from, to (ms, the
 * end of its last bucket), count }].
 */
export function annotationSpans (points, intervalMs) {
  const width = intervalMs > 0 ? intervalMs : 60000;
  const hits = (Array.isArray(points) ? points : [])
    .filter(p => Array.isArray(p) && Number.isFinite(p[0]) && p[1] > 0)
    .sort((a, b) => a[0] - b[0]);
  const spans = [];
  for (const [ts, count] of hits) {
    const last = spans[spans.length - 1];
    if (last && ts - last.to < width / 2) {
      last.to = Math.max(last.to, ts + width);
      last.count += count;
    } else {
      spans.push({ from: ts, to: ts + width, count });
    }
  }
  return spans;
}

/**
 * The markers a timeline draws for a widget's annotations: [{ key, kind,
 * label, color, dashboard, spans: [{ from, to, count }], error }]. A note is one span
 * of no width at its time (count null); a search's spans are its matching
 * runs of buckets, from results[i] ({ points } or { error }), one per search
 * in order.
 */
export function annotationMarks (annotations, results, intervalMs) {
  let s = 0;
  return (annotations || []).map((a, i) => {
    const base = { key: `a${i}`, kind: a.kind, label: annotationLabel(a), color: a.color, dashboard: !!a.dashboard };
    if (a.kind === 'note') {
      const ms = a.time * 1000;
      return { ...base, spans: [{ from: ms, to: ms, count: null }], error: '' };
    }
    const res = results?.[s++] || {};
    return { ...base, spans: res.error ? [] : annotationSpans(res.points, intervalMs), error: res.error || '' };
  });
}

/**
 * What a timeline widget draws: the dashboard's annotations (on every
 * timeline and area widget, each marked dashboard: true) then the widget's
 * own, up to MAX_ANNOTATIONS of each.
 */
export function timelineAnnotations (dashboard, own) {
  return [
    ...normalizeAnnotations(dashboard).map(a => ({ ...a, dashboard: true })),
    ...normalizeAnnotations(own)
  ];
}

/**
 * An editor's rows (AnnotationsEditor: { kind, time (text), expression,
 * label, color }) as annotations, a note's time read by parseTime (text ->
 * seconds, 0 when it isn't one). Returns { annotations } or, for the first
 * row that isn't complete, { error, params } (an i18n key and its values).
 */
export function annotationsFromRows (rows, parseTime) {
  const annotations = [];
  for (const row of rows || []) {
    if (row.kind === 'note') {
      const time = parseTime(row.time);
      if (!time) { return { error: 'sessions.summary.widget.annotationTimeInvalid', params: { time: row.time || '' } }; }
      annotations.push({ kind: 'note', time, label: row.label, color: row.color });
    } else {
      if (!row.expression?.trim()) { return { error: 'sessions.summary.widget.annotationExpressionRequired', params: {} }; }
      annotations.push({ kind: 'search', expression: row.expression, label: row.label, color: row.color });
    }
  }
  return { annotations: normalizeAnnotations(annotations) };
}

/** Saved annotations as an editor's rows, a note's time shown by timeText (seconds -> text). */
export function annotationRows (annotations, timeText) {
  return normalizeAnnotations(annotations).map(a => ({
    kind: a.kind,
    time: a.kind === 'note' ? timeText(a.time) : '',
    expression: a.expression || '',
    label: a.label,
    color: a.color
  }));
}
