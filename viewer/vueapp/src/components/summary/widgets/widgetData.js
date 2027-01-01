/*
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0

Shared helpers for field widgets whose view mode self-fetches (e.g. heatmap,
which needs per-value time series from /api/spigraph rather than the batched
summary stream). Combines the global search expression with the widget's local
filter and the global time window.
*/
import { ref } from 'vue';
import { dashboardRequest } from './dashboardRequests';
import { metricSeries } from '../../visualizations/metrics.js';
import { commaString, humanReadableBytes, buildListExpression } from '@common/vueFilters.js';
import FieldService from '../../search/FieldService';
import { defaultLength, fieldCountLimits, slotMetrics, isPercentileAgg, PERCENTILE_VIEW_MODES, allowsSplit, allowsOther, allowsBucketInterval, boxMetric, boxRank, COMPARE_BASELINE_HOURS, showsPercent } from './viewModes';
import { spigraphQueryFromGraph } from '../dashboardConfig';
import { DEFAULT_CIRCLE_COLOR_FIELD } from './connectionCircle';
import { controlFilters, substituteExpression, withoutPicks } from './dashboardVariables';

// A widget's error, with its key when it is a bad search expression so the
// widget can show it in the user's language
const chunkError = (chunk) => Object.assign(new Error(chunk.error), { i18n: chunk.errorI18n, i18nParams: chunk.errorI18nParams });

/**
 * A widget's field list, capped at what its view mode takes (see
 * FIELD_COUNT_LIMITS). Multi-field widgets store `fields`; single-field widgets
 * store `field` (= fields[0]). Always returns an array.
 */
export function widgetFields (widget) {
  if (Array.isArray(widget?.fields) && widget.fields.length) { return widget.fields.slice(0, fieldCountLimits(widget.viewMode)[1]); }
  return widget?.field ? [widget.field] : [];
}

/** The percentile a SPIGraph-backed widget draws of its metric (p95, ...),
 *  undefined for its sum (and for the types that only sum). */
export function widgetPercentile (widget) {
  return PERCENTILE_VIEW_MODES.includes(widget?.viewMode) && isPercentileAgg(widget?.metricAgg) ? widget.metricAgg : undefined;
}

/**
 * The graph/histo key a SPIGraph-backed widget visualizes for its metric:
 * 'sessionsHisto' (session count) by default, else the chosen numeric field's
 * `<dbField>Histo` series (which the backend emits when sent `metric`), or
 * its `<dbField>:p<N>Histo` series for a percentile (sent `metricAgg` too).
 */
export function metricHistoKey (widget) {
  const metric = widget?.metricType;
  if (!metric || metric === 'sessions') { return 'sessionsHisto'; }
  const dbField = FieldService.getField(metric, true)?.dbField;
  if (!dbField) { return 'sessionsHisto'; }
  const pct = widgetPercentile(widget);
  return pct ? `${dbField}:${pct}Histo` : `${dbField}Histo`;
}

// a SPIGraph request's metric, and its percentile when the widget draws one
function spigraphMetric (widget, extra) {
  extra.metric = widget.metricType;
  const pct = widgetPercentile(widget);
  if (pct) { extra.metricAgg = pct; }
}

/** True when a widget's metric is a byte-valued field (wants human-readable
 *  formatting). A unique count of a bytes field is a count, not bytes. */
export function metricIsBytes (metricType, metricAgg) {
  if (!metricType || metricType === 'sessions' || metricAgg === 'cardinality') { return false; }
  return /bytes/i.test(metricType) || /bytes/i.test(FieldService.getField(metricType, true)?.dbField || '');
}

/** Format a widget metric value: human-readable bytes for byte metrics, else a
 *  comma count (an average, percentile or float field keeps up to two decimals). */
export function formatMetricValue (metricType, v, metricAgg) {
  if (metricIsBytes(metricType, metricAgg)) { return humanReadableBytes(v || 0); }
  if (Number.isFinite(v) && !Number.isInteger(v)) {
    return commaString(Math.round(v * 100) / 100);
  }
  return commaString(v || 0);
}

/** True while the page's results are merged from several clusters, see mergesClusters. */
export const clustersMerged = ref(false);

/** formatMetricValue for a result, not a tick or a maximum: '50+' for a unique
 *  count of several clusters, they can't tell which values they both have. */
export function formatResult (metricType, v, metricAgg) {
  const text = formatMetricValue(metricType, v, metricAgg);
  const atLeast = clustersMerged.value && v > 0 && metricAgg === 'cardinality' && metricType && metricType !== 'sessions';
  return atLeast ? `${text}+` : text;
}

/** True when a field's values are numbers a metric can sum, average or take a
 *  percentile of: integer and float fields (rtp.mos, rtp.jitter, ...). */
export function isNumericField (field) {
  return field?.type === 'integer' || field?.type === 'float';
}

/** The i18n key for a metric aggregation's label (sessions.summary.agg.<agg>). */
export function metricAggKey (metricAgg) {
  return `sessions.summary.agg.${metricAgg || 'sum'}`;
}

/** A metric's display label: "Sessions", the field's name for a sum, else
 *  "<Agg> <Field>" (eg "Max Bytes"). One place, so every widget agrees. */
export function metricLabel (metricType, metricAgg, t) {
  if (!metricType || metricType === 'sessions') { return t('sessions.summary.sessions'); }
  const fieldName = FieldService.getField(metricType, true)?.friendlyName || metricType;
  if (!metricAgg || metricAgg === 'sum') { return fieldName; }
  const aggName = t(metricAggKey(metricAgg));
  // a field already named for its aggregation (Max Jitter) isn't said twice
  return fieldName.toLowerCase().startsWith(`${aggName.toLowerCase()} `) ? fieldName : `${aggName} ${fieldName}`;
}

/** True when a metric adds up: the session count or a sum. Averages, extremes
 *  and unique counts can't be stacked or totalled. */
export function metricIsAdditive (metricType, metricAgg) {
  return !metricType || metricType === 'sessions' || !metricAgg || metricAgg === 'sum';
}

/** True when a field can back a terms aggregation: not a noFacet field, not an
 *  "All X" group (their dbField isn't a real column) and not a text field. */
export function fieldIsAggregatable (field) {
  return !!field && !field.noFacet && !field.regex && !/textfield/.test(field.type || '');
}

// Neutralize CSV/spreadsheet formula injection (a cell starting with = + - @ TAB CR
// can execute in Excel/Sheets), then quote cells containing comma/quote/newline.
function escapeCSV (value) {
  let s = String(value ?? '');
  if (s.length > 0 && '=+-@\t\r'.includes(s[0])) { s = `'${s}`; }
  // ; too, since some locales' spreadsheets split on it
  if (/[",;\r\n]/.test(s)) { return `"${s.replace(/"/g, '""')}"`; }
  return s;
}

/** Build a CSV from header labels + row arrays and trigger a browser download. */
export function downloadCSV (headers, rows, filename) {
  const lines = [headers.map(escapeCSV).join(',')];
  for (const row of rows) { lines.push(row.map(escapeCSV).join(',')); }
  const blob = new Blob([lines.join('\n') + '\n'], { type: 'text/csv' });
  const url = window.URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = filename;
  a.click();
  window.URL.revokeObjectURL(url);
}

/**
 * A widget's local filter = its saved View's expression AND its own expression
 * (either may be unset), with the dashboard's ${variables} filled in. The View
 * is resolved from store.state.views by id/name.
 * @returns {string|undefined} the combined local expression (or undefined)
 */
export function widgetLocalExpression (widget, views, vars) {
  const parts = [];
  if (widget?.view) {
    const v = (views || []).find(x => x.id === widget.view || x.name === widget.view);
    if (v?.expression) { parts.push(v.expression); }
  }
  const own = substituteExpression(widget?.expression, vars);
  if (own) { parts.push(own); }
  if (!parts.length) { return undefined; }
  return parts.length === 1 ? parts[0] : parts.map(p => `(${p})`).join(' && ');
}

// the dashboard's filter and control picks are its own: SPI Graph draws some
// graphs with the same widgets
const onDashboard = (route) => route?.name === 'Arkime';

/**
 * The page's search: the global search expression AND the dashboard's own
 * filter (store.state.dashboardExpression, the config's data.expression) AND
 * the picks of the controls that filter every widget, so every widget on the
 * page, the capture stats included, sees all of them. `excludeVariable`
 * leaves one control's own pick out (its value list): its filter, and its
 * ${name} as if nothing were picked.
 * @returns {string|undefined} the combined expression (or undefined if none)
 */
export function pageExpression (route, store, excludeVariable) {
  if (!onDashboard(route)) { return route.query.expression || undefined; }
  const vars = withoutPicks(store.state.dashboardVariables, excludeVariable);
  const parts = [
    route.query.expression,
    substituteExpression(store.state.dashboardExpression, vars),
    ...controlFilters(vars, excludeVariable)
  ].filter(Boolean);
  return parts.length > 1 ? parts.map(p => `(${p})`).join(' && ') : parts[0];
}

const andExpressions = (...exps) => {
  const parts = exps.filter(Boolean);
  return parts.length > 1 ? parts.map(p => `(${p})`).join(' && ') : parts[0];
};

/**
 * The dashboard's own part of the page's search: its filter AND the picks of
 * its controls, without the global search. The server parses it with only
 * system shortcuts, so a user's shortcut can't change what a dashboard shows.
 * @returns {string|undefined} the expression (or undefined off the dashboard)
 */
export function dashboardExpression (route, store, excludeVariable) {
  if (!onDashboard(route)) { return undefined; }
  const vars = withoutPicks(store.state.dashboardVariables, excludeVariable);
  return andExpressions(substituteExpression(store.state.dashboardExpression, vars), ...controlFilters(vars, excludeVariable));
}

/**
 * Put a dashboard request's searches in a summary body: the global search as
 * expression, and the dashboard's own part and each widget's filter as
 * dashboardExpression. Off the dashboard it is all the expression.
 */
export function setSummaryExpressions (route, store, body, excludeVariable) {
  if (!onDashboard(route)) {
    const pageExp = pageExpression(route, store, excludeVariable);
    if (pageExp) { body.expression = pageExp; }
    return body;
  }
  if (route.query.expression) { body.expression = route.query.expression; }
  const own = dashboardExpression(route, store, excludeVariable);
  if (own) { body.dashboardExpression = own; }
  for (const w of body.widgets || []) {
    if (w.expression) { w.dashboardExpression = w.expression; }
    delete w.expression;
  }
  return body;
}

/**
 * Combine the page's search (global + dashboard filter) with a widget's local
 * filter (View + expression).
 * @returns {string|undefined} the combined expression (or undefined if neither)
 */
export function combinedExpression (route, store, widget) {
  const pageExp = pageExpression(route, store);
  const localExp = widgetLocalExpression(widget, store.state.views, store.state.dashboardVariables);
  if (pageExp && localExp) { return `(${pageExp}) && (${localExp})`; }
  return localExp || pageExp || undefined;
}

/**
 * The full page view of a widget: the SPI Graph type that draws the same
 * thing, or the Sessions page for the session-wide widgets, with the widget's
 * fields, limit and combined search carried over in the url. Null for the
 * widgets with no full page equivalent (map, stats, time, text).
 * @returns {object|null} a vue-router location ({ path, query })
 */
export function widgetFullPageLink (route, store, widget) {
  const mode = widget?.viewMode;
  const fields = widgetFields(widget);
  // SPI Graph aggregates a real column, so the "All X fields" groups (Src or
  // Dst IP and friends, which the summary endpoint handles itself)
  // have no full page; the Sessions page targets don't aggregate at all
  const usable = (fieldExp) => {
    if (fieldExp === 'ip.dst:port' || fieldExp === 'destination.ip:port') { return true; }
    const field = FieldService.getField(fieldExp, true);
    return !!field && !field.noFacet && !field.regex;
  };
  // a split timeline is SPI Graph's Timeline: one histogram per top value of
  // the split field (unsplit, it is the Sessions page's own timeline); a split
  // time of day grid is SPI Graph's Time of day the same way (unsplit, it has
  // no full page)
  const splitTimeline = (mode === 'timeline' || mode === 'area' || mode === 'timeofday') && !!widget.splitField && usable(widget.splitField);
  if (mode === 'timeofday' && !splitTimeline) { return null; }
  if (!['timeline', 'area', 'timeofday', 'metric', 'gauge', 'sessions'].includes(mode)) {
    // a bar's, pie's or waffle's split field becomes another SPI Graph field
    const linked = ((mode === 'bar' || mode === 'pie' || mode === 'waffle') && widget.splitField) ? [...fields, widget.splitField] : fields;
    if (!fields.length || !linked.every(usable)) { return null; }
  }
  const query = {};
  const exp = combinedExpression(route, store, widget);
  if (exp) { query.expression = exp; }
  for (const p of ['view', 'bounding', 'interval', 'cluster']) {
    if (route.query[p]) { query[p] = route.query[p]; }
  }
  if (route.query.spanning === 'true') { query.spanning = 'true'; }
  // a summed metric ranks SPI Graph and draws the Sessions timeline the same
  // way; averages, extremes and unique counts have no full page equivalent
  const histo = metricHistoKey(widget);
  if (histo !== 'sessionsHisto' && (widget.metricAgg || 'sum') === 'sum') { query.graphType = histo; }
  const timeRange = parseInt(store.state.timeRange, 10);
  if (timeRange === 0 && store.state.time?.startTime) {
    query.startTime = store.state.time.startTime;
    query.stopTime = store.state.time.stopTime;
  } else {
    query.date = store.state.timeRange;
  }

  if (((mode === 'timeline' || mode === 'area') && !splitTimeline) || mode === 'metric' || mode === 'gauge' || mode === 'sessions') { return { path: '/sessions', query }; }
  // the same SPI Graph url a saved graph opens with; the widget's own view is
  // already in the combined expression, so the page keeps the global one
  const graphQuery = spigraphQueryFromGraph(widget);
  if (!graphQuery) { return null; }
  return { path: '/spigraph', query: { ...query, ...graphQuery, view: query.view } };
}

// a widget's warning and critical levels (the gauge's thresholds): the
// colors a metric or table cell turns at or above them, and the reference
// lines a bar or timeline draws at them
export const WARN_COLOR = '#fb8c00';
export const CRIT_COLOR = '#e53935';
/** [{ value, color }] for the widget's warning and critical levels that are set. */
export function widgetThresholds (widget) {
  return [[widget?.gaugeWarn, WARN_COLOR], [widget?.gaugeCrit, CRIT_COLOR]]
    .filter(([v]) => v > 0)
    .map(([value, color]) => ({ value, color }));
}
/** The color a value takes from the widget's levels, or '' below them. */
export function thresholdColor (widget, value) {
  if (widget?.gaugeCrit > 0 && value >= widget.gaugeCrit) { return CRIT_COLOR; }
  if (widget?.gaugeWarn > 0 && value >= widget.gaugeWarn) { return WARN_COLOR; }
  return '';
}

// how far back a widget's comparison looks (its compare setting), in seconds
export const COMPARE_OFFSETS = { hour: 3600, day: 86400, week: 604800, fourWeeks: 2419200 };

/**
 * The seconds a widget's comparison reaches back (the same window an hour, a
 * day, a week or four weeks earlier), 0 for none: no compare setting, or an all time search, which
 * has no earlier window.
 */
export function compareOffset (widget, store) {
  const offset = Object.hasOwn(COMPARE_OFFSETS, widget?.compare || '') ? COMPARE_OFFSETS[widget.compare] : 0;
  if (!offset || parseInt(store.state.timeRange, 10) === -1) { return 0; }
  return store.state.time?.startTime && store.state.time?.stopTime ? offset : 0;
}

// a request's time window moved back by `shift` seconds (a comparison)
function shiftWindow (params, store, shift) {
  if (!shift) { return params; }
  delete params.date;
  params.startTime = Number(store.state.time.startTime) - shift;
  params.stopTime = Number(store.state.time.stopTime) - shift;
  return params;
}

/**
 * The dashboard page's own url query (its dashboard, search, time and
 * variables), url encoded. Every dashboard data call sends it as
 * dashboardPage, so the history logs the call as the dashboard's, with a
 * query that reopens the dashboard (the call's own expression ANDs in the
 * dashboard filter, controls and widget filter, so it can't)
 */
export function dashboardPageQuery (route) {
  if (!onDashboard(route)) { return undefined; }
  const search = new URLSearchParams();
  for (const [key, value] of Object.entries(route.query || {})) {
    for (const v of (Array.isArray(value) ? value : [value])) {
      if (v !== null && v !== undefined) { search.append(key, v); }
    }
  }
  return search.toString();
}

/**
 * Build the shared query params (combined expression + time window + view /
 * bounding / cluster) for a widget's independent fetch, plus endpoint extras.
 */
export function buildWidgetParams (route, store, widget, extra = {}) {
  // a widget off a dashboard with its own search and time, like a detection's sessions
  if (widget?.scope) { return { ...extra, ...widget.scope }; }

  const params = { ...extra, dashboardPage: dashboardPageQuery(route) };

  if (onDashboard(route)) {
    if (route.query.expression) { params.expression = route.query.expression; }
    const own = andExpressions(dashboardExpression(route, store), widgetLocalExpression(widget, store.state.views, store.state.dashboardVariables));
    if (own) { params.dashboardExpression = own; }
  } else {
    const exp = combinedExpression(route, store, widget);
    if (exp) { params.expression = exp; }
  }

  for (const p of ['view', 'bounding', 'interval', 'cluster']) {
    if (route.query[p]) { params[p] = route.query[p]; }
  }
  if (route.query.spanning === 'true') { params.spanning = true; }

  if (parseInt(store.state.timeRange, 10) === -1) {
    params.date = store.state.timeRange;
  } else {
    params.startTime = store.state.time.startTime;
    params.stopTime = store.state.time.stopTime;
  }

  return params;
}

// names a widget's request in the footer's query times
export function queryInfo (widget) {
  return { queryOwner: widget?.id, queryLabel: widget?.title || defaultWidgetTitle(widget) };
}

/**
 * Fetch SPIGraph data for one field (top-N values, each with a per-value graph).
 * The endpoint forces facets, so the per-value time series is always returned;
 * items come back sorted by doc_count. Returns { items, graph, ... }.
 */
export async function fetchSpigraph (route, store, widget, { signal } = {}) {
  const extra = { exp: widget.field, size: widget.length, metricOnly: true };
  // a numeric metric drives heatmap intensity / treemap size; the server sums it
  // per value into a <dbField>Histo series and we order Top-N by it
  if (widget.metricType && widget.metricType !== 'sessions') {
    spigraphMetric(widget, extra);
    extra.sort = metricHistoKey(widget);
  }
  const data = buildWidgetParams(route, store, widget, extra);
  return await dashboardRequest({ url: 'api/spigraph', data, signal, ...queryInfo(widget) });
}

/**
 * Fetch just the timeline graph for a query (the Timeline widget). Reuses the
 * spigraph endpoint, which resolves `metric` into a <dbField>Histo series and
 * honors the widget's local filter (combinedExpression); we read the top-level
 * `graph`: graphOnly has the viewer skip the per-value items and their
 * searches (an older viewer ignores it; `exp: node` + `size: 1` keeps its
 * terms aggregation minimal). Returns { graph, ... }.
 */
export async function fetchGraph (route, store, widget, { signal, timeShift } = {}) {
  const extra = { exp: 'node', size: 1, graphOnly: true, metricOnly: true };
  if (widget.metricType && widget.metricType !== 'sessions') {
    spigraphMetric(widget, extra);
  }
  const data = shiftWindow(buildWidgetParams(route, store, widget, extra), store, timeShift);
  return await dashboardRequest({ url: 'api/spigraph', data, signal, ...queryInfo(widget) });
}

/**
 * Fetch the per-value time series of a timeline's split field (the split
 * Timeline widget): the split field's top splitLength values, each with its
 * own graph of the widget's metric, plus the top-level graph for the time
 * bounds. Returns { items, graph, ... }.
 */
export async function fetchSplitGraph (route, store, widget, { signal } = {}) {
  const extra = { exp: widget.splitField, size: widget.splitLength || 5, metricOnly: true };
  if (widget.metricType && widget.metricType !== 'sessions') {
    spigraphMetric(widget, extra);
    extra.sort = metricHistoKey(widget);
  }
  const data = buildWidgetParams(route, store, widget, extra);
  return await dashboardRequest({ url: 'api/spigraph', data, signal, ...queryInfo(widget) });
}

/**
 * The IANA zone an hour of week request folds in, from the user's timezone
 * setting: 'gmt' is UTC, 'local' and 'localtz' are the browser's zone.
 * @param {string} setting - the user's timezone setting
 * @returns {string}
 */
export function requestTimezone (setting) {
  if (setting === 'gmt') { return 'UTC'; }
  return Intl.DateTimeFormat().resolvedOptions().timeZone || 'UTC';
}

/**
 * The week of hours a time of day grid draws: the timeline fetched with
 * interval=hourOfWeek, which has the viewer fold the hour buckets by weekday
 * and hour in the user's timezone (168 slots at most per series, whatever the
 * range) -- unsplit, the search's own graph; split, one per top value of the
 * split field. Each graph comes back with hourOfWeek: true and
 * [[slot, value], ...] series, slot 0 being Monday 00:00.
 */
export async function fetchTimeOfDay (route, store, widget, { signal } = {}) {
  const extra = widget.splitField
    ? { exp: widget.splitField, size: widget.splitLength || 5, metricOnly: true }
    : { exp: 'node', size: 1, graphOnly: true, metricOnly: true };
  if (widget.metricType && widget.metricType !== 'sessions') {
    extra.metric = widget.metricType;
    if (widget.splitField) { extra.sort = metricHistoKey(widget); }
  }
  const data = {
    ...buildWidgetParams(route, store, widget, extra),
    interval: 'hourOfWeek',
    timezone: requestTimezone(store.state.user?.settings?.timezone)
  };
  return await dashboardRequest({ url: 'api/spigraph', data, signal, ...queryInfo(widget) });
}

/**
 * The fields a hierarchy widget nests, outermost first: a split pie's split
 * field (one small pie per value) wraps the pie's own fields.
 */
export function hierarchyFields (widget) {
  const fields = widgetFields(widget);
  return (widget?.viewMode === 'pie' || widget?.viewMode === 'waffle') && widget.splitField ? [widget.splitField, ...fields] : fields;
}

/**
 * A widget's title when it has none of its own, from its fields' names: a
 * matrix's or mosaic's "Rows × Columns", a nested or split pie's, a treemap's,
 * an icicle's, a sankey's and a split waffle's levels outermost first ("Split / Field"),
 * a flow map's "Source → Destination", else its field's. The dashboard's first-load cards use it too, so a card
 * keeps its title once its data is in.
 */
export function defaultWidgetTitle (widget) {
  const friendly = (exp) => FieldService.getField(exp, true)?.friendlyName || exp;
  const mode = widget?.viewMode;
  if (mode === 'matrix' || mode === 'mosaic') { return widgetFields(widget).map(friendly).join(' × '); }
  if (mode === 'flowmap') { return widgetFields(widget).map(friendly).join(' → '); }
  if (mode === 'pie' || mode === 'treemap' || mode === 'icicle' || mode === 'sankey' || (mode === 'waffle' && widget.splitField)) {
    return hierarchyFields(widget).map(friendly).join(' / ');
  }
  return friendly(widget?.field || '');
}

/**
 * Fetch SPIGraph hierarchy data for a widget's nested fields (the
 * "Intersection" table, nested pie/treemap/icicle/sankey). For a single field the
 * endpoint returns `tableResults` as a flat list of { name, size, parents: [] }
 * — one row per unique value. Returns the raw response ({ tableResults,
 * hierarchicalResults }).
 */
export async function fetchHierarchy (route, store, widget, { signal } = {}) {
  const fields = hierarchyFields(widget);
  // no widget shows a value's unique ip counts, and counting them is most of a nested search's memory
  const extra = { exp: fields.join(','), size: widget.length, ipCounts: false };
  // a split pie (waffle) draws splitLength pies, each cut to the widget's limit
  if (fields.length > widgetFields(widget).length) {
    extra.sizes = [widget.splitLength || 5, ...fields.slice(1).map(() => widget.length)].join(',');
  }
  // a pie, waffle or icicle draws its "Other" when shown, a matrix reads a
  // row's "Other" to know which of its missing values are zero, and a
  // mosaic's columns and cells add up to their sessions with it
  if ((['pie', 'waffle', 'icicle'].includes(widget.viewMode) && widget.other) || widget.viewMode === 'matrix' || widget.viewMode === 'mosaic') { extra.other = true; }
  const data = buildWidgetParams(route, store, widget, extra);
  return await dashboardRequest({ url: 'api/spigraphhierarchy', data, signal, ...queryInfo(widget) });
}

/** True when a circle can color its arcs by the field: /api/connections lists
 *  its values per link (it sums a count field, so those are left out). */
export function circleColorFieldUsable (field) {
  return fieldIsAggregatable(field) && !!field.dbField && field.exp !== 'ip' && field.exp !== 'ip.dst:port' &&
    !(field.type === 'integer' && field.category !== 'port');
}

/** The database field a circle colors its arcs by, from its exp or dbField (protocols unless usable). */
export function circleColorDbField (colorField) {
  const field = typeof colorField === 'string' && colorField ? FieldService.getField(colorField, true) : null;
  return circleColorFieldUsable(field) ? field.dbField : DEFAULT_CIRCLE_COLOR_FIELD;
}

/**
 * Fetch connections data for a src → dst field pair (the Connections widget).
 * The endpoint samples `length` sessions and returns { nodes, links } — nodes
 * carry { id, sessions, type (1 src | 2 dst | 3 both), network.bytes/packets
 * sums }, links carry { value, source, target } with node array indices.
 */
export async function fetchConnections (route, store, widget, { signal } = {}) {
  const fields = widgetFields(widget);
  // the endpoint resolves srcField/dstField through Config.getDBField, which
  // reads dbFieldsMap — and Config.loadFields deliberately keeps noFacet fields
  // (Src or Dst IP, Arkime ID, Payload Src/Dst UTF8, View Name) out of that map,
  // so no spelling of them resolves. Return undefined for those rather than a
  // dbField the server will map to undefined and hand Elasticsearch as an empty
  // field, which comes back as an x_content_parse_exception. 'ip.dst:port' is
  // the one exp the endpoint matches literally, before any lookup
  const toDb = (exp) => {
    if (exp === 'ip.dst:port' || exp === 'destination.ip:port') { return exp; }
    const field = FieldService.getField(exp, true);
    if (!field || field.noFacet) { return undefined; }
    return field.dbField;
  };
  const [srcField, dstField] = [toDb(fields[0]), toDb(fields[1])];
  // the modal enforces the pair, but an imported/hand-edited dashboard can
  // still get here with only one — say so on the card rather than letting the
  // server silently default to source.ip/destination.ip
  if (!fields[0] || !fields[1]) {
    throw { i18n: 'sessions.summary.widget.exactFieldsRequired', i18nParams: { count: 2 } };
  }
  // both picked, but one has no database field the endpoint can read (eg a
  // noFacet field like Src or Dst IP, which Config.loadFields keeps out of
  // dbFieldsMap) — name it instead of failing inside Elasticsearch
  if (!srcField || !dstField) {
    const bad = !srcField ? fields[0] : fields[1];
    throw {
      i18n: 'sessions.summary.widget.fieldUnsupported',
      i18nParams: { field: FieldService.getField(bad, true)?.friendlyName || bad }
    };
  }
  // a connection graph compared to the hours before the search marks its
  // hosts new, gone or seen in both (not for an all time search)
  const baseline = widget.viewMode === 'connections' && Object.hasOwn(COMPARE_BASELINE_HOURS, widget.compare || '') &&
    parseInt(store.state.timeRange, 10) !== -1 ? String(COMPARE_BASELINE_HOURS[widget.compare]) : undefined;
  const data = buildWidgetParams(route, store, widget, {
    srcField,
    dstField,
    ...(baseline ? { baselineDate: baseline } : {}),
    length: widget.length || defaultLength(widget.viewMode),
    // the field the circle colors its arcs by comes with the sample
    ...(widget.viewMode === 'circle' ? { fields: circleColorDbField(widget.colorField) } : {})
  });
  return await dashboardRequest({ url: 'api/connections', data, signal, ...queryInfo(widget) });
}

/**
 * Fetch each of a widget's fields' top-N (with the chosen metric) in a single
 * /api/sessions/summary batch (one sub-widget per field) for the side-by-side
 * multi-field table. The summary response is a JSON array of chunks; field chunks
 * carry `id` + `data`. Returns one entry per field: { exp, friendlyName, data, error }.
 */
export async function fetchSummaryFields (route, store, widget, { signal, excludeVariable } = {}) {
  const fields = widgetFields(widget);
  const localExp = widgetLocalExpression(widget, store.state.views, withoutPicks(store.state.dashboardVariables, excludeVariable));
  const body = {
    facets: 1,
    noStats: true,
    widgets: fields.map((exp, i) => ({
      id: `f${i}`,
      field: exp,
      length: widget.length,
      order: widget.order,
      ...(widget.orderBy === 'key' ? { orderBy: 'key' } : {}),
      metricType: widget.metricType,
      metrics: widget.metrics,
      metricAgg: widget.metricAgg,
      sortMetric: widget.sortMetric,
      ...(widget.bucketInterval > 0 ? { bucketInterval: widget.bucketInterval } : {}),
      ...(localExp ? { expression: localExp } : {})
    }))
  };
  const res = await postSummary(route, store, body, signal, excludeVariable, undefined, widget);
  const chunks = Array.isArray(res) ? res : [];
  return fields.map((exp, i) => {
    const chunk = chunks.find(c => c && c.id === `f${i}`);
    return {
      exp,
      friendlyName: FieldService.getField(exp, true)?.friendlyName || exp,
      data: chunk?.data || [],
      error: chunk?.error || null,
      // a percentile ranking only looked at this many of the field's values
      rankedAmong: chunk?.rankedAmong || 0
    };
  });
}

/**
 * A widget as the summary endpoint takes it (only what the server needs). The
 * View (if any) is folded into the local expression; the server ANDs it with
 * the global search.
 */
export function summaryRequestWidget (w, store) {
  return {
    id: w.id,
    field: w.field,
    length: w.length,
    order: w.order,
    ...(w.orderBy === 'key' ? { orderBy: 'key' } : {}),
    metricType: w.metricType,
    metricAgg: w.metricAgg,
    ...(allowsSplit(w.viewMode) && w.splitField ? { splitField: w.splitField, splitLength: w.splitLength } : {}),
    ...(allowsOther(w.viewMode) && w.other ? { other: true } : {}),
    ...(allowsBucketInterval(w.viewMode) && w.bucketInterval > 0 ? { bucketInterval: w.bucketInterval } : {}),
    expression: widgetLocalExpression(w, store.state.views, store.state.dashboardVariables)
  };
}

/**
 * Fetch one bar, pie, tag cloud or waffle's rows (the dashboard batches these
 * into its page stream; SPI Graph fetches the one it draws). Returns
 * { data, other }: the top values, each split by the split field when the
 * widget has one, and the "Other" share when it shows one.
 */
export async function fetchSummaryWidget (route, store, widget, { signal } = {}) {
  const body = { facets: 1, noStats: true, widgets: [{ ...summaryRequestWidget(widget, store), id: 'w' }] };
  const res = await postSummary(route, store, body, signal, undefined, undefined, widget);
  const chunk = (Array.isArray(res) ? res : []).find(c => c && c.id === 'w');
  if (chunk?.error) { throw chunkError(chunk); }
  return { data: chunk?.data || [], other: chunk?.other || null };
}

/** A summary row's value of one metric: the session count, or the metric's
 *  aggregate (0 when the row has none). */
export function metricRowValue (row, metric) {
  if (!metric || metric === 'sessions') { return row?.sessions || 0; }
  return row?.metricValues?.[metric] ?? 0;
}

/**
 * Fetch a combo or scatter widget's rows: its field's top values, each with
 * every metric slot's aggregate (metricValues), ranked by the first slot.
 * Returns the [{ item, sessions, metricValues, ... }] rows.
 */
export async function fetchMetricsChart (route, store, widget, { signal } = {}) {
  const metrics = slotMetrics(widget).filter(Boolean);
  const [res] = await fetchSummaryFields(route, store, {
    ...widget,
    fields: widget.field ? [widget.field] : [],
    metrics,
    metricType: metrics[0],
    sortMetric: metrics[0]
  }, { signal });
  if (res?.error) { throw new Error(res.error); }
  return res?.data || [];
}

/**
 * Fetch a box plot's rows: its field's top values, each with the spread of
 * its metric over the value's sessions (box: { count, min, q1, median, q3,
 * max, mean }), ranked by their sessions or by an aggregation of the metric.
 * Returns the [{ item, sessions, box, ... }] rows.
 */
export async function fetchBoxPlot (route, store, widget, { signal } = {}) {
  const localExp = widgetLocalExpression(widget, store.state.views, store.state.dashboardVariables);
  const metric = boxMetric(widget);
  const rank = boxRank(widget);
  const body = {
    facets: 1,
    noStats: true,
    widgets: [{
      id: 'b',
      field: widgetFields(widget)[0],
      length: widget.length,
      order: widget.order,
      ...(widget.orderBy === 'key' ? { orderBy: 'key' } : {}),
      metricType: metric,
      metrics: [metric],
      metricAgg: rank === 'sessions' ? 'sum' : rank,
      sortMetric: rank === 'sessions' ? 'sessions' : metric,
      box: true,
      ...(localExp ? { expression: localExp } : {})
    }]
  };
  const res = await postSummary(route, store, body, signal, undefined, undefined, widget);
  const chunk = (Array.isArray(res) ? res : []).find(c => c && c.id === 'b');
  if (chunk?.error) { throw chunkError(chunk); }
  return chunk?.data || [];
}

/**
 * Fetch a control widget's value list: its field's top values by session
 * count, searched without the control's own pick (so the other values stay
 * listed once some are picked). Returns the [{ item, sessions }] rows.
 */
export async function fetchControlValues (route, store, widget, excludeVariable, { signal } = {}) {
  const [res] = await fetchSummaryFields(route, store, {
    ...widget,
    fields: widget.field ? [widget.field] : [],
    metricType: 'sessions',
    metrics: [],
    sortMetric: 'sessions',
    order: 'desc',
    orderBy: 'value',
    bucketInterval: 0
  }, { signal, excludeVariable });
  if (res?.error) { throw new Error(res.error); }
  return res?.data || [];
}

/**
 * Fetch a range control's bounds: its numeric field's smallest and largest
 * value, searched without the control's own pick (so the slider can widen
 * again). Two whole result set metrics in one summary request.
 * Returns { min, max } (undefined when no session has the field).
 */
export async function fetchControlRange (route, store, widget, excludeVariable, { signal } = {}) {
  if (FieldService.getField(widget.field, true)?.type !== 'integer') {
    throw { i18n: 'sessions.summary.widget.controlRangeNumeric' };
  }
  const localExp = widgetLocalExpression(widget, store.state.views, withoutPicks(store.state.dashboardVariables, excludeVariable));
  const bound = (id, agg) => ({ id, field: '', total: true, metricType: widget.field, metricAgg: agg, ...(localExp ? { expression: localExp } : {}) });
  const res = await postSummary(route, store, { facets: 1, noStats: true, widgets: [bound('lo', 'min'), bound('hi', 'max')] }, signal, excludeVariable, undefined, widget);
  const chunks = Array.isArray(res) ? res : [];
  const value = (id) => {
    const chunk = chunks.find(c => c && c.id === id);
    if (chunk?.error) { throw chunkError(chunk); }
    const item = chunk?.data?.[0];
    return item?.sessions ? item.value : undefined;
  };
  return { min: value('lo'), max: value('hi') };
}

/** POST a widgets body to /api/sessions/summary with the page's search, time
 *  window and route params folded in. Returns the chunk array. */
async function postSummary (route, store, body, signal, excludeVariable, timeShift, widget) {
  setSummaryExpressions(route, store, body, excludeVariable);
  body.dashboardPage = dashboardPageQuery(route);
  // no widget shows a value's bytes and packets, and summing them is most of
  // a count only search
  body.noValueTotals = true;
  for (const p of ['view', 'bounding', 'interval', 'cluster']) {
    if (route.query[p]) { body[p] = route.query[p]; }
  }
  if (route.query.spanning === 'true') { body.spanning = true; }
  if (parseInt(store.state.timeRange, 10) === -1) {
    body.date = store.state.timeRange;
  } else {
    body.startTime = store.state.time.startTime;
    body.stopTime = store.state.time.stopTime;
  }
  shiftWindow(body, store, timeShift);

  // the planner may send it with other widgets' summary requests over the
  // same search, and times it by its own chunks (these bodies skip the stats)
  const res = await dashboardRequest({ url: 'api/sessions/summary', data: body, signal, ...(widget ? queryInfo(widget) : {}) });
  // the search itself failed (a time limit, a bad expression): its one chunk
  // has no widget's id, so say so rather than hand back no data
  const failed = (Array.isArray(res) ? res : []).find(c => c?.bsqErr);
  if (failed) { throw Object.assign(new Error(String(failed.bsqErr)), { i18n: failed.i18n, i18nParams: failed.i18nParams }); }
  return res;
}

/**
 * Fetch the Metric widget's number(s): the metric aggregated over the whole
 * result set (total: true, no field), or one per top-N value of its field.
 * Returns the widget chunk's data[] ({ item, sessions, value, metricValues }).
 * A widget shown as a percentage (showsPercent) also totals the metric over
 * its percentOf search (every session the page searches when it has none) in
 * the same request, and each row carries that total as of.
 */
export async function fetchMetric (route, store, widget, { signal, timeShift } = {}) {
  const localExp = widgetLocalExpression(widget, store.state.views, store.state.dashboardVariables);
  const field = widgetFields(widget)[0] || '';
  const percent = showsPercent(widget);
  const ofExp = percent ? substituteExpression(widget.percentOf, store.state.dashboardVariables) : undefined;
  const body = {
    facets: 1,
    noStats: true,
    widgets: [{
      id: 'm',
      field,
      total: !field,
      length: widget.length,
      order: widget.order,
      ...(widget.orderBy === 'key' ? { orderBy: 'key' } : {}),
      metricType: widget.metricType,
      metricAgg: widget.metricAgg,
      ...(widget.bucketInterval > 0 ? { bucketInterval: widget.bucketInterval } : {}),
      ...(localExp ? { expression: localExp } : {})
    }, ...(percent
      ? [{ id: 'of', field: '', total: true, metricType: widget.metricType, metricAgg: widget.metricAgg, ...(ofExp ? { expression: ofExp } : {}) }]
      : [])]
  };
  const res = await postSummary(route, store, body, signal, undefined, timeShift, widget);
  const chunkOf = (id) => {
    const chunk = (Array.isArray(res) ? res : []).find(c => c && c.id === id);
    if (chunk?.error) { throw chunkError(chunk); }
    return chunk?.data || [];
  };
  const rows = chunkOf('m');
  if (!percent) { return rows; }
  const of = chunkOf('of')[0]?.value || 0;
  return rows.map(r => ({ ...r, of }));
}

/** A row's value as a percentage of its percentOf total (fetchMetric), null
 *  when that total is 0 or less, or either isn't a number: no share of
 *  nothing. Over 100 when the search isn't within percentOf's. */
export function percentOfTotal (row) {
  const of = row?.of;
  const value = row?.value || 0;
  if (!(of > 0) || !Number.isFinite(of) || !Number.isFinite(value)) { return null; }
  return value / of * 100;
}

/** A percentage's number to one decimal place (none when whole), '' for none.
 *  Never rounded to 0 or 100 when it isn't: a single session among millions
 *  is <0.1, all but one >99.9. */
export function percentNumber (pct) {
  if (pct === null || pct === undefined || !Number.isFinite(pct)) { return ''; }
  const rounded = Math.round(pct * 10) / 10;
  if (rounded === 0 && pct > 0) { return '<0.1'; }
  if (rounded === 0 && pct < 0) { return '>-0.1'; }
  if (rounded === 100 && pct < 100) { return '>99.9'; }
  if (rounded === 100 && pct > 100) { return '<100.1'; }
  return Number.isInteger(rounded) ? String(rounded) : rounded.toFixed(1);
}

/** A percentage to one decimal place, '-' for none (percentNumber). */
export function formatPercent (pct) {
  const n = percentNumber(pct);
  return n ? `${n}%` : '-';
}

// A movers table looks at more of each window's top values than it shows, so
// a value that rose or fell a lot is among them even when it isn't near the top
export const MOVERS_LOOK_AT = { per: 3, min: 50, max: 300 };

/**
 * The values that changed the most between two windows: each value's metric
 * now and in the earlier window (0 where it had none), the change and the
 * change as a share of the earlier value (null for a value that is new). The
 * biggest changes first, either way, ties by the larger value now.
 * @param {Map<string, {item, value}>} now - the values' metric now
 * @param {Map<string, {item, value}>} before - and in the earlier window
 * @param {number} keep - how many to keep
 * @param {string} [show] - 'all' (default), 'new' (only values the earlier
 *   window didn't have) or 'gone' (only values that window had and now hasn't)
 * @returns {Array<{ item, now, before, change, ratio }>}
 */
export function moversRows (now, before, keep, show = 'all') {
  const keys = new Set([...now.keys(), ...before.keys()]);
  const rows = [];
  for (const key of keys) {
    const n = now.get(key)?.value || 0;
    const b = before.get(key)?.value || 0;
    if (n === b) { continue; }
    if ((show === 'new' && b) || (show === 'gone' && n)) { continue; }
    rows.push({ item: (now.get(key) || before.get(key)).item, now: n, before: b, change: n - b, ratio: b ? (n - b) / b : null });
  }
  rows.sort((x, y) => Math.abs(y.change) - Math.abs(x.change) || y.now - x.now);
  return rows.slice(0, keep);
}

// A movers row's value in a sortable column: a value new to the window has
// no ratio, the biggest rise there is
const MOVERS_SORT_VALUE = {
  now: r => r.now,
  before: r => r.before,
  change: r => r.change,
  ratio: r => (r.ratio === null ? Infinity : r.ratio)
};
const collator = new Intl.Collator(undefined, { numeric: true, sensitivity: 'base' });
/** Compares two field values, numbers as numbers and 10.0.0.9 before 10.0.0.10. */
export const compareItems = (a, b) => (typeof a === 'number' && typeof b === 'number' ? a - b : collator.compare(String(a), String(b)));

/**
 * The rows a movers table shows when sorted by one of its columns. Change and
 * % rank every value looked at, so a sort by them shows the biggest rises or
 * falls even when the biggest changes either way are mostly the other one;
 * the value, now and before columns only order the rows the table shows.
 * @param {Array} pool - every mover, the biggest changes first (moversRows)
 * @param {{key: string, order: string}|null} sort - key is item, now,
 *   before, change or ratio; null for the biggest changes either way
 * @param {number} keep - how many rows the table shows
 * @returns {Array} the rows to show
 */
export function sortMovers (pool, sort, keep) {
  const dir = sort?.order === 'asc' ? 1 : -1;
  if (sort && (sort.key === 'change' || sort.key === 'ratio')) {
    const value = MOVERS_SORT_VALUE[sort.key];
    return [...pool].sort((x, y) => dir * ((value(x) - value(y)) || 0) || y.now - x.now).slice(0, keep);
  }
  const rows = pool.slice(0, keep);
  if (sort?.key === 'item') { return rows.sort((x, y) => dir * compareItems(x.item, y.item)); }
  if (MOVERS_SORT_VALUE[sort?.key]) {
    const value = MOVERS_SORT_VALUE[sort.key];
    return rows.sort((x, y) => dir * (value(x) - value(y)) || y.now - x.now);
  }
  return rows;
}

/**
 * A sort the next click on a column gives: a new column starts with its
 * biggest values (a field's values with A to Z), the same one reverses, and
 * with a default to go back to (a movers table's biggest changes) a third
 * click goes back to it.
 * @param {{key, order}|null} current - the sort now, null for the default
 * @param {string} key - the column clicked ('item' for the field's values)
 * @param {boolean} [clears] - whether a third click goes back to the default
 * @returns {{key, order}|null}
 */
export function nextSort (current, key, clears = false) {
  const first = key === 'item' ? 'asc' : 'desc';
  if (current?.key !== key) { return { key, order: first }; }
  if (current.order === first) { return { key, order: first === 'asc' ? 'desc' : 'asc' }; }
  return clears ? null : { key, order: first };
}

/** The sort a table widget is fetched with: its values by name or by a metric. */
export function tableSort (widget) {
  return {
    key: widget.orderBy === 'key' ? 'item' : (widget.sortMetric || widget.metricType || 'sessions'),
    order: widget.order === 'asc' ? 'asc' : 'desc'
  };
}

/** A table widget fetched with a sort of the view's own in place of its own. */
export function withTableSort (widget, sort) {
  if (!sort) { return widget; }
  if (sort.key === 'item') { return { ...widget, orderBy: 'key', order: sort.order }; }
  return { ...widget, orderBy: undefined, sortMetric: sort.key, order: sort.order };
}

/**
 * Fetch a movers table: its field's top values now and in the same window
 * earlier (its compare, a day by default), then, for each value that is only
 * in one window's top values, its metric in the other window, so every
 * change is exact. Not for an all time search, which has no earlier window.
 * Returns moversRows for every value looked at, the biggest changes first;
 * the table shows its length of them (sortMovers).
 */
export async function fetchMovers (route, store, widget, { signal } = {}) {
  const shift = compareOffset({ compare: widget.compare || 'day' }, store);
  if (!shift) { throw { i18n: 'sessions.summary.widget.moversNoWindow' }; }
  const field = widgetFields(widget)[0];
  const localExp = widgetLocalExpression(widget, store.state.views, store.state.dashboardVariables);
  const metricType = widget.metricType || 'sessions';
  const shown = widget.length || defaultLength(widget.viewMode);
  const lookAt = Math.min(MOVERS_LOOK_AT.max, Math.max(MOVERS_LOOK_AT.min, shown * MOVERS_LOOK_AT.per));

  // one window's values of the field (only those listed, when given)
  const topValues = async (timeShift, values) => {
    const exp = values ? buildListExpression(field, values, '==') : '';
    const expression = localExp && exp ? `(${localExp}) && ${exp}` : (localExp || exp);
    const body = {
      facets: 1,
      noStats: true,
      widgets: [{ id: 'm', field, length: values ? values.length : lookAt, metricType, metricAgg: 'sum', ...(expression ? { expression } : {}) }]
    };
    const res = await postSummary(route, store, body, signal, undefined, timeShift, widget);
    const chunk = (Array.isArray(res) ? res : []).find(c => c && c.id === 'm');
    if (chunk?.error) { throw chunkError(chunk); }
    return new Map((chunk?.data || []).map(r => [String(r.item), { item: r.item, value: r.value ?? r.sessions ?? 0 }]));
  };

  const [now, before] = await Promise.all([topValues(0), topValues(shift)]);
  const onlyIn = (a, b) => [...a.entries()].filter(([key]) => !b.has(key)).map(([, v]) => v.item);
  const missingNow = onlyIn(before, now);
  const missingBefore = onlyIn(now, before);
  const [fillNow, fillBefore] = await Promise.all([
    missingNow.length ? topValues(0, missingNow) : new Map(),
    missingBefore.length ? topValues(shift, missingBefore) : new Map()
  ]);
  for (const [key, v] of fillNow) { now.set(key, v); }
  for (const [key, v] of fillBefore) { before.set(key, v); }
  // every value looked at, so the widget can rank them by a column of its own
  return moversRows(now, before, Infinity, widget.moversShow);
}

/**
 * A table's trend lines: each of its rows' values' metric over the time range,
 * from one SPI Graph search of just those values (their own timelines, the
 * graph endpoint's per value graphs). The metric is the table's sort metric
 * when it adds up (sessions, or a summed field), else sessions.
 * Returns { graph (the time grid: xmin, xmax, interval), series: Map(String(value) -> [[time, value], ...]) }.
 */
export async function fetchRowTrends (route, store, widget, values, { signal } = {}) {
  const field = widgetFields(widget)[0];
  if (!field || !values.length) { return { graph: null, series: new Map() }; }
  const sort = widget.sortMetric || widget.metricType || 'sessions';
  const metricType = sort === 'sessions' || (widget.metricAgg || 'sum') === 'sum' ? sort : 'sessions';
  const list = buildListExpression(field, values, '==');
  const expression = widget.expression ? `(${widget.expression}) && ${list}` : list;
  const trendWidget = { ...widget, field, fields: [field], viewMode: 'bar', length: values.length, metricType, metricAgg: 'sum', expression };
  const res = await fetchSpigraph(route, store, trendWidget, { signal });
  const key = metricHistoKey(trendWidget);
  const series = new Map();
  for (const item of res?.items || []) {
    series.set(String(item.name), metricSeries(item.graph, key));
  }
  return { graph: res?.graph || null, series };
}

/**
 * Fetch a conversation table: the top pairs of its two fields (a source and a
 * destination, say), ranked by sessions or its summed metric, each with its
 * bytes and packets each way and its first and last session in the time
 * range (the summary endpoint's pair). Returns the widget chunk's data[]
 * ({ item, pair, sessions, value, metricValues, conversation }).
 */
export async function fetchConversations (route, store, widget, { signal } = {}) {
  const [field, pair] = widgetFields(widget);
  if (!field || !pair) { throw { i18n: 'sessions.summary.widget.exactFieldsRequired', i18nParams: { count: 2 } }; }
  const localExp = widgetLocalExpression(widget, store.state.views, store.state.dashboardVariables);
  const metricType = widget.metricType || 'sessions';
  const body = {
    facets: 1,
    noStats: true,
    widgets: [{
      id: 'c',
      field,
      pair,
      length: widget.length || defaultLength(widget.viewMode),
      metricType,
      metricAgg: 'sum',
      ...(metricType !== 'sessions' ? { metrics: [metricType], sortMetric: metricType } : {}),
      ...(localExp ? { expression: localExp } : {})
    }]
  };
  const res = await postSummary(route, store, body, signal, undefined, undefined, widget);
  const chunk = (Array.isArray(res) ? res : []).find(c => c && c.id === 'c');
  if (chunk?.error) { throw chunkError(chunk); }
  return chunk?.data || [];
}
