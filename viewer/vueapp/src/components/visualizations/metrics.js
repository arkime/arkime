// Copyright Yahoo Inc.
// SPDX-License-Identifier: Apache-2.0
//
// Composite timeline metrics: the *Histo keys that sum into each selectable
// metric, with the src/dst role used for series color. labelKey names the
// series in the legend, shortKey in the hover readout. Single source of truth
// shared by TimelineGraph (series defs) and Heatmap (intensity binning).
export const COMPOSITE_METRICS = {
  'network.packetsHisto': [
    { key: 'source.packetsHisto', labelKey: 'vis.srcPackets', shortKey: 'common.src', role: 'src' },
    { key: 'destination.packetsHisto', labelKey: 'vis.dstPackets', shortKey: 'common.dst', role: 'dst' }
  ],
  'network.bytesHisto': [
    { key: 'source.bytesHisto', labelKey: 'vis.srcBytes', shortKey: 'common.src', role: 'src' },
    { key: 'destination.bytesHisto', labelKey: 'vis.dstBytes', shortKey: 'common.dst', role: 'dst' }
  ],
  totDataBytesHisto: [
    { key: 'client.bytesHisto', labelKey: 'vis.clientBytes', shortKey: 'queryTimes.client', role: 'src' },
    { key: 'server.bytesHisto', labelKey: 'vis.serverBytes', shortKey: 'queryTimes.server', role: 'dst' }
  ]
};
// legacy aliases
COMPOSITE_METRICS.totPacketsHisto = COMPOSITE_METRICS['network.packetsHisto'];
COMPOSITE_METRICS.totBytesHisto = COMPOSITE_METRICS['network.bytesHisto'];

// histo keys that sum into a metric; a non-composite metric is its own key
export function metricHistoKeys (metric) {
  const defs = COMPOSITE_METRICS[metric];
  return defs ? defs.map(d => d.key) : [metric];
}

// a graph's [[time, value], ...] series for a metric, a composite metric's
// series summed by time
export function metricSeries (graph, metric) {
  const keys = metricHistoKeys(metric);
  if (keys.length === 1) { return graph?.[keys[0]] || []; }
  const sums = new Map();
  for (const key of keys) {
    for (const [t, v] of (graph?.[key] || [])) { sums.set(t, (sums.get(t) || 0) + (v || 0)); }
  }
  return [...sums.entries()].sort((a, b) => a[0] - b[0]);
}

// a percentile series (SPI Graph's metricAgg): <dbField>:p<N>Histo, the
// percentile of each time bucket, which can't be added up like the sums
const PERCENTILE_KEY_RE = /^(.+):(p\d+)Histo$/;
export function isPercentileKey (key) {
  return typeof key === 'string' && PERCENTILE_KEY_RE.test(key);
}

// { dbField, agg } of a percentile series key, or null
export function parsePercentileKey (key) {
  const m = typeof key === 'string' ? key.match(PERCENTILE_KEY_RE) : null;
  return m ? { dbField: m[1], agg: m[2] } : null;
}

// The timeline graph type a page shows: the url's, else the one last picked,
// when it is still one of the user's timeline data filters, else sessions.
// storedFilters is the user's timelineDataFilters setting
export function selectedGraphType (routeType, currentType, storedFilters) {
  const enabled = (type) => typeof type === 'string' && (storedFilters || []).includes(type.slice(0, -5));
  if (enabled(routeType)) { return routeType; }
  if (enabled(currentType)) { return currentType; }
  return 'sessionsHisto';
}

// The request params that have a graph carry only what its type draws: sessions,
// and for another type that field's sum. Every series is a sum per time bucket the
// database works out, and the timeline draws one type at a time. A type that isn't
// one of the timeline data filters (fields, each with a dbField and exp) asks for
// every series, as without these params
export function graphTypeParams (graphType, filters) {
  if (!graphType || graphType === 'sessionsHisto') { return { metricOnly: true }; }
  const filter = (filters || []).find(f => f?.dbField && f.dbField + 'Histo' === graphType);
  return filter?.exp ? { metricOnly: true, metric: filter.exp } : {};
}

// Whether a graph has the series a graph type draws. One fetched for another
// type doesn't, and has to be fetched again
export function graphHasType (graph, graphType) {
  if (!graph || !graphType) { return true; }
  return metricHistoKeys(graphType).every(key => graph[key] !== undefined);
}
