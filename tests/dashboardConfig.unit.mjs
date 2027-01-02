/*
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0

Unit tests for the dashboard and saved graph (spigraphConfig) helpers in the
viewer's vueapp. Run with `npm run test:unit`.

The vueapp modules are written for vite: extensionless relative imports and
the @common alias. A resolve hook adds the extension and swaps in stubs for
the modules that need the browser app (FieldService, utils, fetchWrapper).
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { register } from 'node:module';

const stub = (src) => `data:text/javascript,${encodeURIComponent(src)}`;
const STUBS = {
  '/search/FieldService': stub(`
    const find = (s) => (globalThis.testFields || []).find(f => f.exp === s || f.dbField === s);
    export default { getField: (s) => find(s) };`),
  '/utils/utils': stub(`
    let n = 0;
    export default { createRandomString: () => 'rand' + (++n) };`),
  '@common/fetchWrapper.js': stub('export const fetchWrapper = async () => ({});'),
  '/dashboardRequests': stub('export const dashboardRequest = async () => ({});'),
  '@common/queryTimes.js': stub('export const startQuery = () => undefined; export const finishQuery = () => {};'),
  '@common/vueFilters.js': stub(`
    export const commaString = String;
    export const humanReadableBytes = String;
    export const buildListExpression = (f, v, op) => f + ' ' + op + ' [' + v.join(',') + ']';`)
};

register(stub(`
const STUBS = ${JSON.stringify(STUBS)};
export async function resolve (specifier, context, next) {
  for (const [suffix, url] of Object.entries(STUBS)) {
    if (specifier.endsWith(suffix)) { return { url, shortCircuit: true }; }
  }
  if (specifier.startsWith('.') && !/\\.[a-z]+$/.test(specifier)) {
    return next(specifier + '.js', context);
  }
  return next(specifier, context);
}`));

globalThis.testFields = [
  { exp: 'ip.src', dbField: 'source.ip' },
  { exp: 'ip.dst', dbField: 'destination.ip' },
  { exp: 'port.dst', dbField: 'destination.port' },
  { exp: 'protocols', dbField: 'protocol' },
  { exp: 'bytes', dbField: 'totBytes' },
  { exp: 'packets', dbField: 'totPackets' },
  { exp: 'session.length', dbField: 'length' }
];
const fieldsArr = globalThis.testFields;

const {
  GRAPH_KEYS, widgetsFromConfig, defaultWidgets, blankDashboard, graphFromWidget, widgetFromGraph, normalizeWidget, widgetIsGraph,
  graphFromSpigraphQuery, spigraphQueryFromGraph, graphOnSpigraph, graphDrawnAsWidget, graphIsHierarchyFed, sameSpigraphGraph,
  migrateDashboard, DASHBOARD_VERSION
} = await import('../viewer/vueapp/src/components/summary/dashboardConfig.js');
const { viewModeLabelKey, fieldCountLimits, MAX_FIELDS, metricAggsFor, needsPercentiles, mergesClusters, allowsCompare, isMoversMode, COMPARE_BASELINE_HOURS, hasLevels, boxMetric, boxRank, isFieldPair, isFlowMapMode, fieldUsableBy, allowsPercent, showsPercent } = await import('../viewer/vueapp/src/components/summary/widgets/viewModes.js');
const { widgetFullPageLink, widgetFields, hierarchyFields, defaultWidgetTitle, pageExpression, combinedExpression, dashboardExpression, setSummaryExpressions, metricHistoKey, compareOffset, widgetThresholds, thresholdColor, summaryRequestWidget, circleColorFieldUsable, circleColorDbField, moversRows, sortMovers, nextSort, tableSort, withTableSort, compareItems, isNumericField, formatMetricValue, formatResult, clustersMerged, metricLabel, percentOfTotal, percentNumber, formatPercent } = await import('../viewer/vueapp/src/components/summary/widgets/widgetData.js');
const { seriesMath, bucketSeconds, widgetSeriesMath, MOVING_AVG_BUCKETS } = await import('../viewer/vueapp/src/components/summary/widgets/seriesMath.js');
const { findTreeRoot, buildConnectionTree, MAX_TREE_CHILDREN, MAX_TREE_NODES } = await import('../viewer/vueapp/src/components/summary/widgets/connectionTree.js');
const { showsOwnLayout, defaultDashboardId, FALLBACK_DEFAULT_ID, splitEmptyDashboards, pageSearchParams } = await import('../viewer/vueapp/src/components/summary/systemDashboards.js');

describe('the dashboard the Arkime tab shows', () => {
  test('the own layout only with no pick and a state of its own widgets', () => {
    const own = { widgets: [{ viewMode: 'bar', field: 'ip.src' }] };
    assert.equal(showsOwnLayout({}, own), true);
    assert.equal(showsOwnLayout(undefined, own), true);
    assert.equal(showsOwnLayout({ defaultDashboardId: 'abc' }, own), false, 'a picked default comes first');
    assert.equal(showsOwnLayout({}, { ...own, dashboardId: 'abc' }), false, 'a copy of a saved dashboard is not its own');
    assert.equal(showsOwnLayout({}, { widgets: [] }), false);
    assert.equal(showsOwnLayout({}, { fields: [{ field: 'ip.src' }] }), false, 'a v6 state has no widgets');
    assert.equal(showsOwnLayout({}, null), false);
  });

  test('the default is the pick, else the Overview', () => {
    assert.equal(defaultDashboardId({ defaultDashboardId: 'abc' }), 'abc');
    assert.equal(defaultDashboardId({}), FALLBACK_DEFAULT_ID);
  });
});

const graph = (overrides) => graphFromWidget(overrides);

describe('widgetsFromConfig', () => {
  test('keeps and normalizes v7 widgets', () => {
    const widgets = widgetsFromConfig({ widgets: [{ id: 'a', viewMode: 'bar', field: 'ip.src', length: '15', expression: { bad: 1 } }] });
    assert.equal(widgets.length, 1);
    assert.equal(widgets[0].id, 'a');
    assert.deepEqual(widgets[0].fields, ['ip.src']);
    assert.equal(widgets[0].length, 15);
    assert.equal(widgets[0].expression, '');
  });

  test('migrates a v6 dashboard (fields[] only)', () => {
    const widgets = widgetsFromConfig({
      fields: [{ field: 'ip.src', viewMode: 'pie', metricType: 'bytes' }, { field: 'protocols', viewMode: 'table' }],
      resultsLimit: 50,
      order: 'asc'
    });
    assert.deepEqual(widgets.map(w => [w.field, w.viewMode, w.metricType, w.length, w.order]), [
      ['ip.src', 'pie', 'bytes', 50, 'asc'],
      ['protocols', 'table', 'sessions', 50, 'asc']
    ]);
    assert.equal(new Set(widgets.map(w => w.id)).size, 2);
  });

  test('falls back to the starter dashboard', () => {
    const starter = defaultWidgets().map(w => w.viewMode);
    for (const cfg of [undefined, null, {}, { widgets: [] }, { widgets: [], fields: [] }, { widgets: 'x' }]) {
      assert.deepEqual(widgetsFromConfig(cfg).map(w => w.viewMode), starter);
    }
  });

  test('keeps up to MAX_FIELDS fields and an Other flag that is really true', () => {
    const fields = ['f1', 'f2', 'f3', 'f4', 'f5', 'f6', 'f7', 'f8', 'f9'];
    const [w] = widgetsFromConfig({ widgets: [{ viewMode: 'intersection', fields, other: 'yes' }] });
    assert.deepEqual(w.fields, fields.slice(0, MAX_FIELDS));
    assert.equal(w.other, false);
    assert.equal(widgetsFromConfig({ widgets: [{ viewMode: 'pie', field: 'ip.src', other: true }] })[0].other, true);
  });

  test('a text widget saved before the markdown widget is a markdown widget', () => {
    const [w] = widgetsFromConfig({ widgets: [{ id: 't', viewMode: 'text', text: '# notes' }] });
    assert.equal(w.viewMode, 'markdown');
    assert.equal(w.text, '# notes');
  });

  test('survives null entries and makes ids unique', () => {
    const widgets = widgetsFromConfig({ widgets: [null, { id: 'dup', viewMode: 'markdown' }, { id: 'dup', viewMode: 'stats' }] });
    assert.equal(widgets.length, 3);
    assert.equal(new Set(widgets.map(w => w.id)).size, 3);
    assert.equal(widgets[1].id, 'dup');
  });
});

describe('normalizeWidget', () => {
  test("a widget's ip is ip.srcdst, the two endpoints it has always counted", () => {
    const one = normalizeWidget({ id: 'a', viewMode: 'bar', field: 'ip', length: 15 });
    assert.equal(one.field, 'ip.srcdst');
    assert.deepEqual(one.fields, ['ip.srcdst']);
    assert.equal(one.viewMode, 'bar');
    const many = normalizeWidget({ id: 'b', viewMode: 'table', fields: ['ip', 'port.dst'] });
    assert.deepEqual(many.fields, ['ip.srcdst', 'port.dst']);
    assert.equal(normalizeWidget({ id: 'c', viewMode: 'bar', field: 'ip.src' }).field, 'ip.src', 'other ip fields stay');
    assert.ok(defaultWidgets().some(w => w.field === 'ip.srcdst') && !defaultWidgets().some(w => w.field === 'ip'), 'the starter dashboard too');
  });

  test('keeps bar orientation and timeline style, defaults the rest', () => {
    const bar = normalizeWidget({ id: 'b', viewMode: 'bar', field: 'ip.src', orientation: 'horizontal' });
    assert.equal(bar.orientation, 'horizontal');
    const line = normalizeWidget({ id: 't', viewMode: 'timeline', seriesType: 'lines', yScale: 'log' });
    assert.equal(line.seriesType, 'lines');
    assert.equal(line.yScale, 'log');
    const odd = normalizeWidget({ id: 'x', viewMode: 'timeline', orientation: 'sideways', seriesType: 'dots', yScale: 'sqrt' });
    assert.equal(odd.orientation, 'vertical');
    assert.equal(odd.seriesType, 'bars');
    assert.equal(odd.yScale, 'linear');
  });

  // the dashboard saves its widgets through normalizeWidget after a resize,
  // move or remove, so a render entry must come back with every setting
  test('a render entry round trips every saved setting', () => {
    const saved = {
      id: 'w', viewMode: 'bar', field: 'port.dst', fields: ['port.dst'], orderBy: 'key', bucketInterval: 10,
      orientation: 'horizontal', treeRoot: '10.0.0.1', treeDepth: 4, gaugeMax: 100, gaugeShape: 'circle', gaugeWarn: 50, gaugeCrit: 90,
      seriesType: 'lines', yScale: 'log', width: 3, height: 2, title: 'Ports',
      annotations: [{ kind: 'note', time: 1700000000, label: 'Change', color: '#1e88e5' }]
    };
    const entry = { ...normalizeWidget(saved), data: [{ item: 80 }], loading: false, error: null, otherData: null };
    const again = normalizeWidget(entry);
    for (const [k, v] of Object.entries(saved)) { assert.deepEqual(again[k], v, k); }
    for (const k of ['data', 'loading', 'error', 'otherData']) { assert.equal(k in again, false, k); }
  });

  test('a gauge keeps a known shape, anything else is the half circle', () => {
    for (const shape of ['arc', 'major', 'circle', 'horizontal', 'vertical']) {
      assert.equal(normalizeWidget({ viewMode: 'gauge', gaugeShape: shape }).gaugeShape, shape);
    }
    assert.equal(normalizeWidget({ viewMode: 'gauge' }).gaugeShape, 'arc');
    assert.equal(normalizeWidget({ viewMode: 'gauge', gaugeShape: 'donut' }).gaugeShape, 'arc');
    assert.equal(normalizeWidget({ viewMode: 'gauge', gaugeShape: 5 }).gaugeShape, 'arc');
  });

  test('a widget keeps its valid annotations only', () => {
    assert.deepEqual(normalizeWidget({ viewMode: 'timeline' }).annotations, []);
    assert.deepEqual(normalizeWidget({ viewMode: 'timeline', annotations: 'nope' }).annotations, []);
    assert.deepEqual(normalizeWidget({
      viewMode: 'timeline',
      annotations: [{ kind: 'search', expression: ' tags == x ', label: 'X', color: '#e53935' }, { kind: 'note' }, 7]
    }).annotations, [{ kind: 'search', expression: 'tags == x', label: 'X', color: '#e53935' }]);
  });
});

describe('flow map view mode', () => {
  test('takes a source and a destination geo field', () => {
    assert.deepEqual(fieldCountLimits('flowmap'), [2, 2]);
    assert.equal(isFieldPair('flowmap'), true);
    assert.equal(isFlowMapMode('flowmap'), true);
    assert.equal(isFlowMapMode('map'), false);
    assert.equal(fieldUsableBy('flowmap', { exp: 'country.src', dbField: 'source.geo.country_iso_code' }, 'src'), true);
    assert.equal(fieldUsableBy('flowmap', { exp: 'asn.src', dbField: 'srcASN' }, 'src'), false);
    assert.equal(fieldUsableBy('flowmap', { exp: 'http.xff.country', dbField: 'http.xffGEO' }, 'dst'), true);
    assert.equal(fieldUsableBy('flowmap', undefined, 'dst'), false);
    assert.equal(viewModeLabelKey('flowmap'), 'sessions.summary.flowmapView');
  });
});

describe('graphFromWidget', () => {
  test('keeps only the graph keys', () => {
    const g = graph({ id: 'w1', title: 'T', width: 4, height: 2, text: 'x', viewMode: 'pie', field: 'ip.src' });
    assert.deepEqual(Object.keys(g), GRAPH_KEYS);
    assert.deepEqual(g.fields, ['ip.src']);
  });

  test('normalizes shared data of the wrong type', () => {
    const g = graph({ viewMode: 'bar', fields: ['ip.src', 7, null], expression: ['x'], view: {}, length: 'lots', metrics: [1, 'bytes'], order: 'sideways' });
    assert.deepEqual(g.fields, ['ip.src']);
    assert.equal(g.expression, '');
    assert.equal(g.view, '');
    assert.equal(g.length, 20);
    assert.deepEqual(g.metrics, ['bytes']);
    assert.equal(g.order, 'desc');
  });

  test('widgetFromGraph gets a new id and the given layout', () => {
    const w = widgetFromGraph({ ...graph({ viewMode: 'pie', field: 'ip.src' }), id: 'stale' }, { width: 4, title: 'Mine' });
    assert.notEqual(w.id, 'stale');
    assert.equal(w.width, 4);
    assert.equal(w.title, 'Mine');
    assert.equal(w.viewMode, 'pie');
  });
});

describe('graphFromSpigraphQuery', () => {
  test('bar keeps one field plus its split', () => {
    const g = graphFromSpigraphQuery({ spiGraphType: 'bar', exp: 'ip.src', subFields: 'protocols', barMode: 'grouped', size: '15' }, { expression: 'port.dst == 53' });
    assert.deepEqual(g.fields, ['ip.src']);
    assert.equal(g.splitField, 'protocols');
    assert.equal(g.barMode, 'grouped');
    assert.equal(g.length, 15);
    assert.equal(g.expression, 'port.dst == 53');
  });

  test('heatmap intensity becomes the metric', () => {
    assert.equal(graphFromSpigraphQuery({ spiGraphType: 'heatmap', exp: 'ip.src', graphType: 'totBytesHisto' }, { fieldsArr }).metricType, 'bytes');
    assert.equal(graphFromSpigraphQuery({ spiGraphType: 'heatmap', exp: 'ip.src', graphType: 'sessionsHisto' }, { fieldsArr }).metricType, 'sessions');
  });

  test('connections map db fields back and keep their sample size', () => {
    const g = graphFromSpigraphQuery({ spiGraphType: 'connections', srcField: 'source.ip', dstField: 'ip.dst:port', connectionsLength: '250', size: '10', view: 'v1' }, { fieldsArr });
    assert.deepEqual(g.fields, ['ip.src', 'ip.dst:port']);
    assert.equal(g.length, 250);
    assert.equal(g.view, 'v1');
  });

  test('connections map the ip:port destination either way it is spelled', () => {
    for (const dstField of ['ip.dst:port', 'destination.ip:port']) {
      assert.deepEqual(graphFromSpigraphQuery({ spiGraphType: 'connections', srcField: 'source.ip', dstField }, { fieldsArr }).fields, ['ip.src', 'ip.dst:port']);
    }
  });

  test('an intersection table is an intersection, a unique one a table', () => {
    const g = graphFromSpigraphQuery({ spiGraphType: 'table', exp: 'ip.src', subFields: 'ip.dst,port.dst' });
    assert.equal(g.viewMode, 'intersection');
    assert.deepEqual(g.fields, ['ip.src', 'ip.dst', 'port.dst']);
    const unique = graphFromSpigraphQuery({ spiGraphType: 'table', exp: 'ip.src', subFields: 'ip.dst,port.dst', tableMode: 'unique' });
    assert.equal(unique.viewMode, 'table');
    assert.deepEqual(unique.fields, ['ip.src', 'ip.dst', 'port.dst']);
    // one field is the same either way: a plain table
    assert.equal(graphFromSpigraphQuery({ spiGraphType: 'table', exp: 'ip.src', tableMode: 'unique' }).viewMode, 'table');
    assert.equal(graphFromSpigraphQuery({ spiGraphType: 'table', exp: 'ip.src' }).viewMode, 'table');
  });

  test('SPI Graph\'s Timeline is a timeline split by its field', () => {
    for (const q of [{ exp: 'ip.src' }, { spiGraphType: 'default', exp: 'ip.src' }]) {
      const g = graphFromSpigraphQuery(q);
      assert.equal(g.viewMode, 'timeline');
      assert.equal(g.splitField, 'ip.src');
    }
  });

  test('SPI Graph\'s percent layout is the timeline\'s percent y axis', () => {
    assert.equal(graphFromSpigraphQuery({ spiGraphType: 'default', exp: 'ip.src', timelineMode: 'percent' }).yScale, 'percent');
    assert.equal(graphFromSpigraphQuery({ spiGraphType: 'default', exp: 'ip.src', timelineMode: 'stacked' }).yScale, 'linear');
    assert.equal(graphFromSpigraphQuery({ spiGraphType: 'default', exp: 'ip.src' }).yScale, 'linear');
  });

  test('SPI Graph\'s Time of day is a time of day grid split by its field', () => {
    const g = graphFromSpigraphQuery({ spiGraphType: 'timeofday', exp: 'ip.src', size: '5', graphType: 'totBytesHisto' }, { fieldsArr });
    assert.equal(g.viewMode, 'timeofday');
    assert.equal(g.splitField, 'ip.src');
    assert.equal(g.splitLength, 5);
    assert.equal(g.metricType, 'bytes');
    assert.equal(graphFromSpigraphQuery({ spiGraphType: 'timeofday' }), null);
  });

  test('SPI Graph\'s matrix is the first field by the second', () => {
    const g = graphFromSpigraphQuery({ spiGraphType: 'matrix', exp: 'ip.src', subFields: 'port.dst,protocols', size: '10' });
    assert.equal(g.viewMode, 'matrix');
    assert.deepEqual(g.fields, ['ip.src', 'port.dst']);
    assert.equal(g.length, 10);
    assert.deepEqual(graphFromSpigraphQuery({ spiGraphType: 'matrix', exp: 'ip.src' }).fields, ['ip.src']);
  });

  test('SPI Graph\'s waffle is one field, with its Other', () => {
    const g = graphFromSpigraphQuery({ spiGraphType: 'waffle', exp: 'protocols', size: '10', other: 'true' });
    assert.equal(g.viewMode, 'waffle');
    assert.deepEqual(g.fields, ['protocols']);
    assert.equal(g.other, true);
    assert.equal(graphFromSpigraphQuery({ spiGraphType: 'waffle', exp: 'protocols' }).other, false);
  });

  test('SPI Graph\'s waffle with a second field is split by its first', () => {
    const g = graphFromSpigraphQuery({ spiGraphType: 'waffle', exp: 'node', subFields: 'protocols,port.dst', pieCount: '3' });
    assert.equal(g.viewMode, 'waffle');
    assert.deepEqual(g.fields, ['protocols']);
    assert.equal(g.splitField, 'node');
    assert.equal(g.splitLength, 3);
    // a pie count that isn't a split length, or none, is the default
    assert.equal(graphFromSpigraphQuery({ spiGraphType: 'waffle', exp: 'node', subFields: 'protocols', pieCount: '7' }).splitLength, 5);
    assert.equal(graphFromSpigraphQuery({ spiGraphType: 'waffle', exp: 'node', subFields: 'protocols' }).splitLength, 5);
    // the waffle's url: split first, its count and Other
    const pick = (q) => (({ exp, spiGraphType, subFields, pieCount, other }) => ({ exp, spiGraphType, subFields, pieCount, other }))(q);
    assert.deepEqual(pick(spigraphQueryFromGraph(graph({ viewMode: 'waffle', field: 'protocols', splitField: 'node', splitLength: 3, other: true }))),
      { exp: 'node', spiGraphType: 'waffle', subFields: 'protocols', pieCount: 3, other: 'true' });
    assert.deepEqual(pick(spigraphQueryFromGraph(graph({ viewMode: 'waffle', field: 'protocols', other: true }))),
      { exp: 'protocols', spiGraphType: 'waffle', subFields: undefined, pieCount: undefined, other: 'true' });
  });

  test('SPI Graph\'s mosaic is the first field split by the second', () => {
    const g = graphFromSpigraphQuery({ spiGraphType: 'mosaic', exp: 'country.dst', subFields: 'protocols,port.dst', size: '10' });
    assert.equal(g.viewMode, 'mosaic');
    assert.deepEqual(g.fields, ['country.dst', 'protocols']);
    assert.equal(g.length, 10);
  });

  test('no field gives no graph', () => {
    assert.equal(graphFromSpigraphQuery({ spiGraphType: 'pie' }), null);
  });
});

describe('spigraphQueryFromGraph', () => {
  test('connections carry their sample size and view', () => {
    assert.deepEqual(spigraphQueryFromGraph(graph({ viewMode: 'connections', fields: ['ip.src', 'ip.dst:port'], length: 250, view: 'v1' })), {
      spiGraphType: 'connections', srcField: 'source.ip', dstField: 'ip.dst:port', connectionsLength: 250, view: 'v1'
    });
  });

  test('a graph SPI Graph shows comes back the same', () => {
    const graphs = [
      graph({ viewMode: 'bar', field: 'ip.src', splitField: 'protocols', barMode: 'grouped', length: 15, view: 'v1', expression: 'port.dst == 53' }),
      graph({ viewMode: 'bar', field: 'ip.src', orientation: 'horizontal', length: 20 }),
      graph({ viewMode: 'timeline', splitField: 'protocols', splitLength: 10 }),
      graph({ viewMode: 'timeline', splitField: 'ip.dst', splitLength: 5, metricType: 'bytes', view: 'v1' }),
      graph({ viewMode: 'timeline', splitField: 'protocols', splitLength: 5, yScale: 'percent' }),
      graph({ viewMode: 'timeofday', splitField: 'protocols', splitLength: 10 }),
      graph({ viewMode: 'timeofday', splitField: 'ip.dst', splitLength: 5, metricType: 'bytes', view: 'v1' }),
      graph({ viewMode: 'matrix', fields: ['ip.src', 'port.dst'], length: 10 }),
      graph({ viewMode: 'mosaic', fields: ['country.dst', 'protocols'], length: 10 }),
      graph({ viewMode: 'waffle', field: 'protocols', length: 10 }),
      graph({ viewMode: 'waffle', field: 'protocols', other: true }),
      graph({ viewMode: 'waffle', field: 'protocols', splitField: 'ip.dst', splitLength: 10, other: true }),
      graph({ viewMode: 'pie', fields: ['ip.src', 'port.dst'], length: 10 }),
      graph({ viewMode: 'pie', fields: ['protocols', 'port.dst'], splitField: 'ip.dst', length: 10 }),
      graph({ viewMode: 'pie', fields: ['protocols'], other: true }),
      graph({ viewMode: 'pie', fields: ['protocols'], splitField: 'ip.dst', other: true }),
      graph({ viewMode: 'pie', fields: ['protocols'], splitField: 'ip.dst', splitLength: 10 }),
      graph({ viewMode: 'intersection', fields: ['ip.src', 'ip.dst', 'port.dst', 'protocols', 'bytes', 'packets', 'ip.src'] }),
      graph({ viewMode: 'treemap', fields: ['ip.src', 'ip.dst'] }),
      graph({ viewMode: 'icicle', fields: ['protocols', 'port.dst', 'ip.dst'], length: 10 }),
      graph({ viewMode: 'icicle', fields: ['protocols'], other: true }),
      graph({ viewMode: 'sankey', fields: ['ip.src', 'ip.dst', 'port.dst'] }),
      graph({ viewMode: 'table', field: 'protocols', length: 50 }),
      graph({ viewMode: 'table', fields: ['ip.src', 'ip.dst', 'port.dst', 'protocols', 'bytes', 'packets', 'ip.src'], length: 50 }),
      graph({ viewMode: 'intersection', fields: ['ip.src', 'ip.dst'] }),
      graph({ viewMode: 'heatmap', field: 'ip.dst', metricType: 'packets', length: 30 }),
      graph({ viewMode: 'connections', fields: ['ip.src', 'ip.dst:port'], length: 500 }),
      graph({ viewMode: 'area', splitField: 'protocols', splitLength: 10 }),
      graph({ viewMode: 'area', splitField: 'ip.dst', splitLength: 5, metricType: 'bytes', barMode: 'grouped' }),
      graph({ viewMode: 'area', splitField: 'protocols', splitLength: 5, yScale: 'percent' }),
      graph({ viewMode: 'combo', field: 'ip.src', metrics: ['sessions', 'bytes'], length: 20 }),
      graph({ viewMode: 'combo', field: 'ip.dst', metrics: ['packets', 'bytes'], metricType: 'packets', sortMetric: 'packets', length: 10, view: 'v1' }),
      graph({ viewMode: 'scatter', field: 'ip.src', metrics: ['sessions', 'bytes', ''], length: 50 }),
      graph({ viewMode: 'scatter', field: 'ip.src', metrics: ['bytes', 'packets', 'sessions'], metricType: 'bytes', sortMetric: 'bytes', yScale: 'log' }),
      // a metric, its aggregation, the order, a bucket interval, levels and a split count
      graph({ viewMode: 'bar', field: 'ip.src', metricType: 'bytes', metricAgg: 'avg', order: 'asc', orderBy: 'key' }),
      graph({ viewMode: 'bar', field: 'port.dst', bucketInterval: 100, splitField: 'protocols', splitLength: 3, gaugeWarn: 10, gaugeCrit: 20 }),
      graph({ viewMode: 'pie', field: 'protocols', metricType: 'bytes', metricAgg: 'p95', order: 'asc' }),
      graph({ viewMode: 'tagcloud', field: 'protocols', metricType: 'packets', metricAgg: 'max' }),
      graph({ viewMode: 'treemap', field: 'ip.src', metricType: 'bytes' }),
      graph({ viewMode: 'table', fields: ['ip.src', 'ip.dst'], metrics: ['sessions', 'bytes', 'packets'], sortMetric: 'bytes', metricType: 'bytes', metricAgg: 'avg', gaugeWarn: 100 }),
      graph({ viewMode: 'timeline', splitField: 'protocols', splitLength: 5, seriesType: 'lines', yScale: 'log', gaugeCrit: 50 }),
      graph({ viewMode: 'timeline', splitField: 'protocols', splitLength: 5, barMode: 'grouped', seriesType: 'lines' }),
      graph({ viewMode: 'area', splitField: 'protocols', splitLength: 5, yScale: 'log' }),
      graph({ viewMode: 'combo', field: 'ip.src', metrics: ['sessions', 'bytes'], metricAgg: 'max', order: 'asc' }),
      // a box plot by its sessions, or by an aggregation of its metric
      graph({ viewMode: 'boxplot', field: 'protocols', metricType: 'session.length', metrics: ['session.length'], sortMetric: 'sessions' }),
      graph({ viewMode: 'boxplot', field: 'ip.dst', metricType: 'bytes', metrics: ['bytes'], sortMetric: 'bytes', metricAgg: 'p95', yScale: 'log', orientation: 'horizontal', order: 'asc', length: 10 }),
      graph({ viewMode: 'boxplot', field: 'port.dst', metricType: 'packets', metrics: ['packets'], sortMetric: 'sessions', orderBy: 'key', view: 'v1' })
    ];
    for (const g of graphs) {
      const query = spigraphQueryFromGraph(g);
      assert.deepEqual(graphFromSpigraphQuery(query, { expression: g.expression, fieldsArr }), g, g.viewMode);
    }
  });

  test('a metric is named with its aggregation; a heatmap always names its intensity', () => {
    assert.equal(spigraphQueryFromGraph(graph({ viewMode: 'bar', field: 'ip.src', metricType: 'bytes' })).graphType, 'totBytesHisto');
    assert.equal(spigraphQueryFromGraph(graph({ viewMode: 'bar', field: 'ip.src', metricType: 'bytes' })).metricAgg, undefined);
    const avg = spigraphQueryFromGraph(graph({ viewMode: 'bar', field: 'ip.src', metricType: 'bytes', metricAgg: 'avg' }));
    assert.equal(avg.graphType, 'totBytesHisto');
    assert.equal(avg.metricAgg, 'avg');
    // a count has no aggregation, and a waffle only sums
    assert.equal(spigraphQueryFromGraph(graph({ viewMode: 'bar', field: 'ip.src', metricAgg: 'avg' })).metricAgg, undefined);
    assert.equal(spigraphQueryFromGraph(graph({ viewMode: 'waffle', field: 'ip.src', metricType: 'bytes', metricAgg: 'avg' })).metricAgg, undefined);
    assert.equal(spigraphQueryFromGraph(graph({ viewMode: 'pie', field: 'ip.src' })).graphType, undefined);
    // the graphs of the hierarchy endpoint only count sessions
    assert.equal(spigraphQueryFromGraph(graph({ viewMode: 'pie', fields: ['ip.src', 'ip.dst'], metricType: 'bytes', metricAgg: 'avg' })).graphType, undefined);
    assert.equal(graphFromSpigraphQuery({ spiGraphType: 'pie', exp: 'ip.src', subFields: 'ip.dst', graphType: 'totBytesHisto' }, { fieldsArr }).metricType, 'sessions');
    assert.equal(spigraphQueryFromGraph(graph({ viewMode: 'heatmap', field: 'ip.src' })).graphType, 'sessionsHisto');
  });

  test('a split pie opens in SPI Graph\'s split pie mode', () => {
    const query = spigraphQueryFromGraph(graph({ viewMode: 'pie', fields: ['protocols', 'port.dst'], splitField: 'ip.dst', length: 10 }));
    assert.equal(query.spiGraphType, 'pie');
    assert.equal(query.pieMode, 'split');
    assert.equal(query.exp, 'ip.dst');
    assert.equal(query.subFields, 'protocols,port.dst');
    // its pie count is the widget's split length; a count off the scale is the default
    assert.equal(query.pieCount, 5);
    assert.equal(graphFromSpigraphQuery({ spiGraphType: 'pie', exp: 'ip.dst', subFields: 'protocols', pieMode: 'split', pieCount: '10' }).splitLength, 10);
    assert.equal(graphFromSpigraphQuery({ spiGraphType: 'pie', exp: 'ip.dst', subFields: 'protocols', pieMode: 'split', pieCount: '7' }).splitLength, 5);
    // a split mode with nothing to split is a plain pie
    assert.equal(graphFromSpigraphQuery({ spiGraphType: 'pie', exp: 'ip.dst', pieMode: 'split' }).splitField, '');
    // only a pie shows Other
    assert.equal(spigraphQueryFromGraph(graph({ viewMode: 'pie', field: 'ip.dst', other: true })).other, 'true');
    assert.equal(spigraphQueryFromGraph(graph({ viewMode: 'pie', field: 'ip.dst' })).other, undefined);
    assert.equal(graphFromSpigraphQuery({ spiGraphType: 'bar', exp: 'ip.dst', other: 'true' }).other, false);
  });

  test('a combo and a scatter name every metric, a scatter its scale', () => {
    // (the settings left at their defaults are undefined, so not in the url)
    assert.deepEqual(JSON.parse(JSON.stringify(spigraphQueryFromGraph(graph({ viewMode: 'combo', field: 'ip.src', metrics: ['sessions', 'bytes'] })))),
      { exp: 'ip.src', size: 20, graphType: 'sessionsHisto', spiGraphType: 'combo', lineMetric: 'totBytesHisto' });
    const q = spigraphQueryFromGraph(graph({ viewMode: 'scatter', field: 'ip.src', metrics: ['bytes', 'packets', ''], yScale: 'log' }));
    assert.equal(q.graphType, 'totBytesHisto');
    assert.equal(q.yMetric, 'totPacketsHisto');
    assert.equal(q.sizeMetric, undefined);
    assert.equal(q.yScale, 'log');
    // a slot left unset gets its default: a combo's line is bytes
    assert.equal(spigraphQueryFromGraph(graph({ viewMode: 'combo', field: 'ip.src' })).lineMetric, 'totBytesHisto');
  });

  test('a box plot names its metric and what ranks its values', () => {
    const box = (o) => graph({ viewMode: 'boxplot', field: 'ip.src', ...o });
    // the session count ranks it unless an aggregation of the metric does
    const bySessions = spigraphQueryFromGraph(box({ metricType: 'bytes', metrics: ['bytes'], sortMetric: 'sessions', metricAgg: 'avg' }));
    assert.equal(bySessions.spiGraphType, 'boxplot');
    assert.equal(bySessions.graphType, 'totBytesHisto');
    assert.equal(bySessions.rankBy, undefined);
    assert.equal(bySessions.metricAgg, undefined);
    const byMedian = spigraphQueryFromGraph(box({ metricType: 'bytes', metrics: ['bytes'], sortMetric: 'bytes', metricAgg: 'p50' }));
    assert.equal(byMedian.rankBy, 'p50');
    assert.equal(byMedian.metricAgg, undefined);
    // the session count has no spread: without a metric it draws the session length
    assert.equal(boxMetric(box({})), 'session.length');
    assert.equal(spigraphQueryFromGraph(box({})).graphType, 'lengthHisto');
    const fromUrl = (q) => graphFromSpigraphQuery({ spiGraphType: 'boxplot', exp: 'ip.src', ...q }, { fieldsArr });
    assert.equal(fromUrl({}).metricType, 'session.length');
    assert.equal(fromUrl({ graphType: 'sessionsHisto' }).metricType, 'session.length');
    const ranked = fromUrl({ graphType: 'totPacketsHisto', rankBy: 'max' });
    assert.deepEqual([ranked.metricType, ranked.metrics, ranked.sortMetric, ranked.metricAgg], ['packets', ['packets'], 'packets', 'max']);
    assert.equal(boxRank(ranked), 'max');
    // a unique count isn't a ranking of a numeric metric's spread
    assert.deepEqual([fromUrl({ rankBy: 'cardinality' }).sortMetric, fromUrl({ rankBy: 'cardinality' }).metricAgg], ['sessions', 'sum']);
    assert.equal(boxRank(box({ metricType: 'bytes', sortMetric: 'bytes', metricAgg: 'cardinality' })), 'sessions');
    assert.equal(graphDrawnAsWidget(box({})), true);
  });

  test('an area opens SPI Graph\'s Area, stacked unless percent or overlaid', () => {
    const q = (o) => spigraphQueryFromGraph(graph({ viewMode: 'area', splitField: 'protocols', ...o }));
    assert.equal(q({}).spiGraphType, 'area');
    assert.equal(q({}).timelineMode, undefined);
    assert.equal(q({ yScale: 'percent' }).timelineMode, 'percent');
    assert.equal(q({ barMode: 'grouped' }).timelineMode, 'overlaid');
    // unsplit it has no field to split: no graph
    assert.equal(q({ splitField: '' }), null);
  });

  test('graphs SPI Graph has no type for give null', () => {
    assert.equal(spigraphQueryFromGraph({ viewMode: 'stats' }), null);
    assert.equal(spigraphQueryFromGraph({ viewMode: 'bar' }), null);
  });
});

describe('graphOnSpigraph', () => {
  const saved = graph({ viewMode: 'table', field: 'ip.src', metrics: ['sessions', 'bytes'], metricAgg: 'avg', sortMetric: 'bytes', order: 'asc', splitLength: 10, length: 20 });

  test('no page graph is no graph; no saved graph is the page', () => {
    assert.equal(graphOnSpigraph(saved, null), null);
    const page = graph({ viewMode: 'pie', field: 'ip.src' });
    assert.equal(graphOnSpigraph(null, page), page);
  });

  test('the page shows every setting, so its own replace the saved ones', () => {
    const query = spigraphQueryFromGraph(saved);
    const merged = graphOnSpigraph(saved, graphFromSpigraphQuery({ ...query, exp: 'ip.dst', size: '50' }, { fieldsArr }));
    assert.equal(merged.field, 'ip.dst');
    assert.equal(merged.length, 50);
    assert.deepEqual(merged.metrics, ['sessions', 'bytes']);
    assert.equal(merged.metricAgg, 'avg');
    assert.equal(merged.sortMetric, 'bytes');
    assert.equal(merged.order, 'asc');
    // taken off on the page, they are gone from the saved graph
    const plain = graphOnSpigraph(saved, graphFromSpigraphQuery({ spiGraphType: 'table', exp: 'ip.dst', size: '50' }));
    assert.deepEqual(plain.metrics, []);
    assert.equal(plain.metricAgg, 'sum');
    assert.equal(plain.order, 'desc');
  });

  test('compare stays the saved graph\'s, the page has none', () => {
    const tl = graph({ viewMode: 'bar', field: 'ip.src', compare: 'week' });
    assert.equal(graphOnSpigraph(tl, graphFromSpigraphQuery({ spiGraphType: 'bar', exp: 'ip.dst' })).compare, 'week');
  });

  test('a value the url can\'t hold stays while the page shows the graph the same with it', () => {
    // a timeline of 3 series opens with 5, Max Elements' smallest
    const tl = graph({ viewMode: 'timeline', splitField: 'protocols', splitLength: 3, length: 50 });
    const query = spigraphQueryFromGraph(tl);
    assert.equal(query.size, 5);
    const layout = graphOnSpigraph(tl, graphFromSpigraphQuery({ ...query, timelineMode: 'percent' }, { fieldsArr }));
    assert.equal(layout.yScale, 'percent');
    assert.equal(layout.splitLength, 3);
    assert.equal(layout.length, 50);
    // Max Elements changed on the page is the page's
    assert.equal(graphOnSpigraph(tl, graphFromSpigraphQuery({ ...query, size: '10' }, { fieldsArr })).splitLength, 10);
  });

  test('a split pie\'s pie count comes from the page', () => {
    const page = graphFromSpigraphQuery({ spiGraphType: 'pie', exp: 'ip.dst', subFields: 'protocols', pieMode: 'split', pieCount: '3' });
    assert.equal(graphOnSpigraph(saved, page).splitLength, 3);
  });

  test('a timeline\'s y axis is the page\'s: its percent layout, else its log scale', () => {
    const log = graph({ viewMode: 'timeline', splitField: 'protocols', yScale: 'log' });
    const percent = graph({ viewMode: 'timeline', splitField: 'protocols', yScale: 'percent' });
    const page = (q) => graphFromSpigraphQuery({ spiGraphType: 'default', exp: 'protocols', ...q });
    assert.equal(spigraphQueryFromGraph(log).yScale, 'log');
    assert.equal(graphOnSpigraph(log, page({ timelineMode: 'stacked', yScale: 'log' })).yScale, 'log');
    assert.equal(graphOnSpigraph(log, page({ timelineMode: 'stacked' })).yScale, 'linear');
    assert.equal(graphOnSpigraph(log, page({ timelineMode: 'percent', yScale: 'log' })).yScale, 'percent');
    assert.equal(graphOnSpigraph(percent, page({ timelineMode: 'stacked' })).yScale, 'linear');
    assert.equal(graphOnSpigraph(percent, page({ timelineMode: 'percent' })).yScale, 'percent');
  });

  test('a timeline names its bars or lines, overlaid ones are lines', () => {
    const q = (o) => spigraphQueryFromGraph(graph({ viewMode: 'timeline', splitField: 'protocols', ...o }));
    assert.equal(q({}).seriesType, 'bars');
    assert.equal(q({ seriesType: 'lines' }).seriesType, 'lines');
    assert.equal(q({ barMode: 'grouped' }).timelineMode, 'overlaid');
    assert.equal(q({ barMode: 'grouped' }).seriesType, 'lines');
    const overlaid = graphFromSpigraphQuery({ spiGraphType: 'default', exp: 'protocols', timelineMode: 'overlaid' });
    assert.equal(overlaid.barMode, 'grouped');
    assert.equal(overlaid.seriesType, 'lines');
  });

  test('an unchanged page is the saved graph', () => {
    const page = graphFromSpigraphQuery(spigraphQueryFromGraph(saved), { fieldsArr });
    assert.deepEqual(graphOnSpigraph(saved, page), saved);
  });

  test('a table\'s fields are the ones SPI Graph\'s unique table shows', () => {
    const table = graph({ viewMode: 'table', fields: ['ip.src', 'ip.dst', 'port.dst'], metrics: ['bytes'] });
    const query = spigraphQueryFromGraph(table);
    assert.equal(query.tableMode, 'unique');
    assert.equal(query.subFields, 'ip.dst,port.dst');
    const page = graphFromSpigraphQuery(query, { fieldsArr });
    assert.deepEqual(graphOnSpigraph(table, page), table);
    // a field taken off on the page is gone from the saved graph; the metric
    // columns are the page's too
    const changed = graphFromSpigraphQuery({ ...query, exp: 'protocols', subFields: 'ip.dst' }, { fieldsArr });
    assert.deepEqual(graphOnSpigraph(table, changed).fields, ['protocols', 'ip.dst']);
    assert.deepEqual(graphOnSpigraph(table, changed).metrics, ['bytes']);
    // switched to the intersection layout on the page, it saves as an intersection
    assert.equal(graphOnSpigraph(table, graphFromSpigraphQuery({ ...query, tableMode: undefined })).viewMode, 'intersection');
  });

  test('every type takes the page\'s metric', () => {
    const heat = graph({ viewMode: 'heatmap', field: 'ip.src', metricType: 'bytes' });
    const heatPage = graphFromSpigraphQuery({ spiGraphType: 'heatmap', exp: 'ip.src', graphType: 'totPacketsHisto' }, { fieldsArr });
    assert.equal(graphOnSpigraph(heat, heatPage).metricType, 'packets');

    const bar = graph({ viewMode: 'bar', field: 'ip.src', metricType: 'bytes' });
    const barPage = (graphType) => graphFromSpigraphQuery({ spiGraphType: 'bar', exp: 'ip.src', graphType }, { fieldsArr });
    assert.equal(graphOnSpigraph(bar, barPage('totBytesHisto')).metricType, 'bytes');
    assert.equal(graphOnSpigraph(bar, barPage('totPacketsHisto')).metricType, 'packets');
    assert.equal(graphOnSpigraph(bar, barPage()).metricType, 'sessions');
  });
});

describe('the graphs SPI Graph draws with their dashboard widget', () => {
  const drawn = (o) => graphDrawnAsWidget(graph({ viewMode: 'bar', field: 'ip.src', ...o }));

  test('a count by its top values is SPI Graph\'s own chart', () => {
    assert.equal(drawn({}), false);
    assert.equal(drawn({ viewMode: 'pie' }), false);
    assert.equal(drawn({ viewMode: 'table' }), false);
    assert.equal(drawn({ splitField: 'protocols', gaugeWarn: 10 }), false, 'a bar draws its levels itself');
    assert.equal(drawn({ viewMode: 'combo', metrics: ['sessions', 'bytes'] }), false);
    assert.equal(graphDrawnAsWidget(null), false);
  });

  test('a metric, an order, a bucket interval or a table\'s columns and levels need the widget', () => {
    assert.equal(drawn({ metricType: 'bytes' }), true);
    assert.equal(drawn({ order: 'asc' }), true);
    assert.equal(drawn({ orderBy: 'key' }), true);
    assert.equal(drawn({ bucketInterval: 10 }), true);
    assert.equal(drawn({ viewMode: 'treemap', metricType: 'bytes' }), true);
    assert.equal(drawn({ viewMode: 'table', metrics: ['sessions', 'bytes'] }), true);
    assert.equal(drawn({ viewMode: 'table', gaugeWarn: 10 }), true);
    assert.equal(drawn({ viewMode: 'combo', metrics: ['sessions', 'bytes'], metricAgg: 'avg' }), true);
  });

  test('the hierarchy endpoint\'s graphs only count sessions, so never', () => {
    const nested = graph({ viewMode: 'pie', fields: ['ip.src', 'ip.dst'], metricType: 'bytes' });
    assert.equal(graphIsHierarchyFed(nested), true);
    assert.equal(graphDrawnAsWidget(nested), false);
    assert.equal(graphIsHierarchyFed(graph({ viewMode: 'pie', field: 'ip.src', splitField: 'protocols' })), true);
    assert.equal(graphIsHierarchyFed(graph({ viewMode: 'waffle', field: 'ip.src', splitField: 'protocols' })), true);
    assert.equal(graphIsHierarchyFed(graph({ viewMode: 'treemap', fields: ['ip.src', 'ip.dst'] })), true);
    assert.equal(graphIsHierarchyFed(graph({ viewMode: 'bar', field: 'ip.src', splitField: 'protocols' })), false);
    assert.equal(graphIsHierarchyFed(graph({ viewMode: 'pie', field: 'ip.src' })), false);
  });

  test('sameSpigraphGraph: the same url and search, whatever the settings the type has no use for', () => {
    const bar = graph({ viewMode: 'bar', field: 'ip.src', metricType: 'bytes' });
    assert.equal(sameSpigraphGraph(bar, { ...bar, treeDepth: 5, compare: 'day' }), true);
    assert.equal(sameSpigraphGraph(bar, { ...bar, order: 'asc' }), false);
    assert.equal(sameSpigraphGraph(bar, { ...bar, expression: 'port.dst == 53' }), false);
  });

  test('summaryRequestWidget: what the summary endpoint takes, each option only for the types with it', () => {
    const store = { state: { views: [], dashboardVariables: {} } };
    const w = { ...graph({ viewMode: 'bar', field: 'ip.src', metricType: 'bytes', metricAgg: 'avg', order: 'asc', orderBy: 'key', splitField: 'protocols', splitLength: 3, other: true, bucketInterval: 10, expression: 'port.dst == 53' }), id: 'w1' };
    assert.deepEqual(summaryRequestWidget(w, store), {
      id: 'w1', field: 'ip.src', length: 20, order: 'asc', orderBy: 'key', metricType: 'bytes', metricAgg: 'avg', splitField: 'protocols', splitLength: 3, bucketInterval: 10, expression: 'port.dst == 53'
    });
    const pie = summaryRequestWidget({ ...w, viewMode: 'pie', orderBy: 'value', splitField: '' }, store);
    assert.equal(pie.other, true);
    assert.equal(pie.orderBy, undefined);
    assert.equal(pie.splitField, undefined);
  });
});

describe('widgetFullPageLink', () => {
  const route = { query: { expression: 'ip == 10.0.0.1', view: 'global' } };
  const store = { state: { timeRange: '24', views: [{ id: 'v1', name: 'web', expression: 'port.dst == 80' }] } };

  test('opens the saved graph SPI Graph url, keeping the global view', () => {
    const w = { ...graph({ viewMode: 'connections', fields: ['ip.src', 'ip.dst:port'], length: 250, view: 'v1' }), id: 'w1' };
    const link = widgetFullPageLink(route, store, w);
    assert.equal(link.path, '/spigraph');
    assert.deepEqual(link.query, {
      expression: '(ip == 10.0.0.1) && (port.dst == 80)',
      view: 'global',
      date: '24',
      spiGraphType: 'connections',
      srcField: 'source.ip',
      dstField: 'ip.dst:port',
      connectionsLength: 250
    });
  });

  test('a summed bar metric ranks SPI Graph', () => {
    const link = widgetFullPageLink({ query: {} }, store, { ...graph({ viewMode: 'bar', field: 'ip.src', metricType: 'bytes', splitField: 'protocols' }), id: 'w2' });
    assert.equal(link.query.graphType, 'totBytesHisto');
    assert.equal(link.query.subFields, 'protocols');
    assert.equal(link.query.view, undefined);
  });

  test('a split timeline opens SPI Graph\'s timeline of its split field', () => {
    const link = widgetFullPageLink({ query: {} }, store, { viewMode: 'timeline', splitField: 'protocols', splitLength: 10, metricType: 'bytes' });
    assert.equal(link.path, '/spigraph');
    assert.equal(link.query.spiGraphType, 'default');
    assert.equal(link.query.exp, 'protocols');
    assert.equal(link.query.size, 10);
    assert.equal(link.query.graphType, 'totBytesHisto');
    assert.equal(widgetFullPageLink({ query: {} }, store, { viewMode: 'timeline', splitField: 'protocols', splitLength: 3 }).query.size, 5);
    // a split field SPI Graph can't aggregate falls back to Sessions
    assert.equal(widgetFullPageLink({ query: {} }, store, { viewMode: 'timeline', splitField: 'nope' }).path, '/sessions');
  });

  test('a split timeline opens SPI Graph stacked, a percent one as shares', () => {
    assert.equal(spigraphQueryFromGraph(graph({ viewMode: 'timeline', splitField: 'protocols' })).timelineMode, 'stacked');
    assert.equal(spigraphQueryFromGraph(graph({ viewMode: 'timeline', splitField: 'protocols', yScale: 'percent' })).timelineMode, 'percent');
  });

  test('a split time of day opens SPI Graph\'s Time of day, an unsplit one has no full page', () => {
    const link = widgetFullPageLink({ query: {} }, store, { viewMode: 'timeofday', splitField: 'protocols', splitLength: 5 });
    assert.equal(link.path, '/spigraph');
    assert.equal(link.query.spiGraphType, 'timeofday');
    assert.equal(link.query.exp, 'protocols');
    // the metric is always named, so the page doesn't keep the last one it showed
    assert.equal(link.query.graphType, 'sessionsHisto');
    assert.equal(spigraphQueryFromGraph(graph({ viewMode: 'timeline', splitField: 'protocols' })).graphType, 'sessionsHisto');
    assert.equal(widgetFullPageLink({ query: {} }, store, { viewMode: 'timeofday' }), null);
    assert.equal(widgetIsGraph({ viewMode: 'timeofday', splitField: 'protocols' }), true);
    assert.equal(widgetIsGraph({ viewMode: 'timeofday' }), false);
  });

  test('a matrix opens SPI Graph\'s matrix of its two fields', () => {
    const link = widgetFullPageLink({ query: {} }, store, { ...graph({ viewMode: 'matrix', fields: ['ip.src', 'port.dst'], length: 10 }), id: 'w9' });
    assert.equal(link.query.spiGraphType, 'matrix');
    assert.equal(link.query.exp, 'ip.src');
    assert.equal(link.query.subFields, 'port.dst');
  });

  test('an icicle opens SPI Graph\'s icicle of all its fields, with its "Other"', () => {
    const link = widgetFullPageLink({ query: {} }, store, { ...graph({ viewMode: 'icicle', fields: ['protocols', 'port.dst', 'ip.dst'], other: true }), id: 'w9' });
    assert.equal(link.query.spiGraphType, 'icicle');
    assert.equal(link.query.exp, 'protocols');
    assert.equal(link.query.subFields, 'port.dst,ip.dst');
    assert.equal(link.query.other, 'true');
  });

  test('a mosaic opens SPI Graph\'s mosaic of its two fields', () => {
    const link = widgetFullPageLink({ query: {} }, store, { ...graph({ viewMode: 'mosaic', fields: ['ip.dst', 'protocols'], length: 10 }), id: 'w9' });
    assert.equal(link.query.spiGraphType, 'mosaic');
    assert.equal(link.query.exp, 'ip.dst');
    assert.equal(link.query.subFields, 'protocols');
  });

  test('a split timeline is a graph, an unsplit one is not', () => {
    assert.equal(widgetIsGraph({ viewMode: 'timeline', splitField: 'protocols' }), true);
    assert.equal(widgetIsGraph({ viewMode: 'timeline' }), false);
    // SPI Graph's Timeline at 20 values is saved as the most a split timeline draws
    assert.equal(graphFromSpigraphQuery({ spiGraphType: 'default', exp: 'protocols', size: '20' }, { fieldsArr }).splitLength, 10);
    assert.equal(graphFromSpigraphQuery({ spiGraphType: 'default' }, { fieldsArr }), null);
  });

  test('a horizontal bar opens SPI Graph\'s bar horizontal', () => {
    const link = widgetFullPageLink({ query: {} }, store, { ...graph({ viewMode: 'bar', field: 'ip.src', orientation: 'horizontal' }), id: 'w3' });
    assert.equal(link.query.barOrientation, 'horizontal');
    assert.equal(widgetFullPageLink({ query: {} }, store, { ...graph({ viewMode: 'bar', field: 'ip.src' }), id: 'w4' }).query.barOrientation, undefined);
  });

  test('session-wide widgets open Sessions, the rest have no page', () => {
    assert.equal(widgetFullPageLink(route, store, { viewMode: 'timeline' }).path, '/sessions');
    assert.equal(widgetFullPageLink(route, store, { viewMode: 'stats' }), null);
    assert.equal(widgetFullPageLink(route, store, { viewMode: 'bar', field: 'nope' }), null);
  });
});

describe('widget fields', () => {
  const fields = ['f1', 'f2', 'f3', 'f4', 'f5', 'f6', 'f7'];

  test('each view mode takes up to its own limit', () => {
    assert.equal(fieldCountLimits('intersection')[1], 7);
    assert.equal(fieldCountLimits('table')[1], 7);
    for (const mode of ['pie', 'treemap', 'icicle', 'sankey']) { assert.equal(fieldCountLimits(mode)[1], 7, mode); }
    assert.deepEqual(widgetFields({ viewMode: 'intersection', fields }), fields);
    assert.deepEqual(widgetFields({ viewMode: 'pie', fields: [...fields, 'f8'] }), fields);
    assert.deepEqual(widgetFields({ viewMode: 'sessions', fields: [...fields, 'f8'] }), [...fields, 'f8']);
    assert.deepEqual(widgetFields({ viewMode: 'bar', fields }), ['f1']);
  });

  test('a split pie nests its fields under the split field', () => {
    assert.deepEqual(hierarchyFields({ viewMode: 'pie', fields: ['f1', 'f2'], splitField: 's' }), ['s', 'f1', 'f2']);
    assert.deepEqual(hierarchyFields({ viewMode: 'pie', fields: ['f1'] }), ['f1']);
    // only a pie draws small multiples
    assert.deepEqual(hierarchyFields({ viewMode: 'treemap', fields: ['f1'], splitField: 's' }), ['f1']);
  });

  test('an untitled widget is named by its fields, outermost first', () => {
    // the stub fields have no friendly names, so a field is its expression
    assert.equal(defaultWidgetTitle({ viewMode: 'bar', field: 'ip.src', fields: ['ip.src'] }), 'ip.src');
    assert.equal(defaultWidgetTitle({ viewMode: 'waffle', field: 'protocols', fields: ['protocols'] }), 'protocols');
    assert.equal(defaultWidgetTitle({ viewMode: 'waffle', field: 'protocols', fields: ['protocols'], splitField: 'ip.dst' }), 'ip.dst / protocols');
    assert.equal(defaultWidgetTitle({ viewMode: 'pie', field: 'protocols', fields: ['protocols'], splitField: 'ip.dst' }), 'ip.dst / protocols');
    assert.equal(defaultWidgetTitle({ viewMode: 'treemap', field: 'ip.src', fields: ['ip.src', 'ip.dst'] }), 'ip.src / ip.dst');
    assert.equal(defaultWidgetTitle({ viewMode: 'icicle', field: 'protocols', fields: ['protocols', 'port.dst'] }), 'protocols / port.dst');
    assert.equal(defaultWidgetTitle({ viewMode: 'mosaic', field: 'ip.dst', fields: ['ip.dst', 'protocols'] }), 'ip.dst × protocols');
    assert.equal(defaultWidgetTitle({ viewMode: 'matrix', field: 'ip.src', fields: ['ip.src', 'port.dst'] }), 'ip.src × port.dst');
  });
});

describe('viewModeLabelKey', () => {
  test('only own view modes have labels', () => {
    assert.equal(viewModeLabelKey('bar'), 'sessions.summary.barChart');
    assert.equal(viewModeLabelKey('constructor'), undefined);
    assert.equal(viewModeLabelKey('__proto__'), undefined);
  });
});

describe('a new dashboard', () => {
  test('starts with only the navigation widget and loads back as it was saved', () => {
    const blank = blankDashboard();
    assert.equal(blank.version, 1);
    assert.deepEqual(blank.widgets.map(w => w.viewMode), ['navigation']);
    assert.deepEqual(blank.fields, []);
    assert.deepEqual(widgetsFromConfig(blank).map(w => [w.viewMode, w.width]), [['navigation', 4]]);
    assert.notEqual(blankDashboard().widgets[0].id, blank.widgets[0].id);
  });
});

describe('circle graphs', () => {
  test('a circle widget and the SPI Graph circle page are the same graph', () => {
    const q = spigraphQueryFromGraph({ viewMode: 'circle', fields: ['ip.src', 'ip.dst'], length: 500 });
    assert.equal(q.spiGraphType, 'circle');
    assert.equal(q.connectionsLength, 500);
    assert.equal(q.treeRoot, undefined);
    const g = graphFromSpigraphQuery({ spiGraphType: 'circle', srcField: 'source.ip', dstField: 'destination.ip', connectionsLength: 100 }, { fieldsArr });
    assert.equal(g.viewMode, 'circle');
    assert.equal(g.length, 100);
  });
  test('the field a circle is colored by goes both ways', () => {
    const q = spigraphQueryFromGraph({ viewMode: 'circle', fields: ['ip.src', 'ip.dst'], length: 500, colorField: 'ip.src' });
    assert.equal(q.colorField, 'source.ip');
    const g = graphFromSpigraphQuery({ spiGraphType: 'circle', srcField: 'source.ip', dstField: 'destination.ip', colorField: 'source.ip' }, { fieldsArr });
    assert.equal(g.colorField, 'ip.src');
  });
  test('how many hosts a circle shows goes both ways', () => {
    const q = spigraphQueryFromGraph({ viewMode: 'circle', fields: ['ip.src', 'ip.dst'], length: 5000, maxNodes: 20 });
    assert.deepEqual([q.connectionsLength, q.maxNodes], [5000, 20]);
    const g = graphFromSpigraphQuery({ spiGraphType: 'circle', srcField: 'source.ip', dstField: 'destination.ip', connectionsLength: '5000', maxNodes: '50' }, { fieldsArr });
    assert.deepEqual([g.length, g.maxNodes], [5000, 50]);
    assert.equal(graphFromSpigraphQuery({ spiGraphType: 'circle', maxNodes: '7' }, { fieldsArr }).maxNodes, 100);
  });
  test('a circle colors by a field whose values come with each link', () => {
    assert.equal(circleColorFieldUsable({ exp: 'protocols', dbField: 'protocol', type: 'termfield' }), true);
    assert.equal(circleColorFieldUsable({ exp: 'port.dst', dbField: 'destination.port', type: 'integer', category: 'port' }), true);
    // a count is summed per link, so every arc would be its own color
    assert.equal(circleColorFieldUsable({ exp: 'packets', dbField: 'totPackets', type: 'integer' }), false);
    assert.equal(circleColorFieldUsable({ exp: 'ip', dbField: 'ipall', noFacet: true }), false);
    assert.equal(circleColorFieldUsable({ exp: 'http.uri.tokens', dbField: 'http.uriTokens', type: 'textfield' }), false);
    assert.equal(circleColorFieldUsable(undefined), false);
  });
  test('a circle color field resolves from its exp or dbField, else protocols', () => {
    assert.equal(circleColorDbField('ip.src'), 'source.ip');
    assert.equal(circleColorDbField('source.ip'), 'source.ip');
    assert.equal(circleColorDbField(''), 'protocol');
    assert.equal(circleColorDbField('no.such.field'), 'protocol');
    assert.equal(circleColorDbField(['ip.src']), 'protocol');
  });
});

describe('tree graphs', () => {
  test('a tree widget opens the SPI Graph tree with its root and depth', () => {
    const q = spigraphQueryFromGraph({ viewMode: 'tree', fields: ['ip.src', 'ip.dst'], length: 500, treeRoot: '10.0.0.1', treeDepth: 4 });
    assert.equal(q.spiGraphType, 'tree');
    assert.equal(q.srcField, 'source.ip');
    assert.equal(q.dstField, 'destination.ip');
    assert.equal(q.connectionsLength, 500);
    assert.equal(q.treeRoot, '10.0.0.1');
    assert.equal(q.treeDepth, 4);
  });
  test('the SPI Graph tree page is a tree graph', () => {
    const g = graphFromSpigraphQuery({ spiGraphType: 'tree', srcField: 'source.ip', dstField: 'destination.ip', connectionsLength: 100, treeRoot: '10.0.0.1', treeDepth: 2 }, { fieldsArr });
    assert.equal(g.viewMode, 'tree');
    assert.deepEqual(g.fields, ['ip.src', 'ip.dst']);
    assert.equal(g.treeRoot, '10.0.0.1');
    assert.equal(g.treeDepth, 2);
    assert.equal(graphFromSpigraphQuery({ spiGraphType: 'tree', srcField: 'source.ip', dstField: 'destination.ip' }, { fieldsArr }).treeDepth, 3);
  });
});

describe('normalizeWidget orderBy', () => {
  test('defaults to value and only accepts key', () => {
    assert.equal(widgetsFromConfig({ widgets: [{ viewMode: 'bar', field: 'port.dst' }] })[0].orderBy, 'value');
    assert.equal(widgetsFromConfig({ widgets: [{ viewMode: 'bar', field: 'port.dst', orderBy: 'key' }] })[0].orderBy, 'key');
    assert.equal(widgetsFromConfig({ widgets: [{ viewMode: 'bar', field: 'port.dst', orderBy: 'nope' }] })[0].orderBy, 'value');
  });
  test('a saved graph keeps its orderBy', () => {
    assert.equal(graphFromWidget({ viewMode: 'bar', field: 'port.dst', orderBy: 'key' }).orderBy, 'key');
    assert.ok(GRAPH_KEYS.includes('orderBy'));
  });
});

describe('migrateDashboard', () => {
  test('a current config is returned as is', () => {
    const cfg = { version: DASHBOARD_VERSION, widgets: [{ id: 'a', viewMode: 'stats' }] };
    assert.equal(migrateDashboard(cfg), cfg);
  });
  test('a config without a version is version 1 and comes out current', () => {
    const out = migrateDashboard({ widgets: [{ id: 'a', viewMode: 'stats' }] });
    assert.equal(out.version, DASHBOARD_VERSION);
    assert.equal(out.widgets.length, 1);
  });
  test('a newer config is left alone so a mixed-version cluster still loads it', () => {
    const cfg = { version: DASHBOARD_VERSION + 5, widgets: [] };
    assert.equal(migrateDashboard(cfg), cfg);
  });
  test('garbage in gives an empty current config', () => {
    assert.deepEqual(migrateDashboard(null), { version: DASHBOARD_VERSION });
    assert.deepEqual(migrateDashboard('x'), { version: DASHBOARD_VERSION });
    assert.equal(migrateDashboard({ version: 'old' }).version, DASHBOARD_VERSION);
  });
});

describe('dashboard filter', () => {
  const views = [{ id: 'v1', name: 'web', expression: 'port.dst == 80' }];
  const dash = (query = {}) => ({ name: 'Arkime', query });

  test('pageExpression ANDs the global search and the dashboard filter', () => {
    assert.equal(pageExpression(dash(), { state: {} }), undefined);
    assert.equal(pageExpression(dash({ expression: 'ip == 1.1.1.1' }), { state: { dashboardExpression: '' } }), 'ip == 1.1.1.1');
    assert.equal(pageExpression(dash(), { state: { dashboardExpression: 'protocols == dns' } }), 'protocols == dns');
    assert.equal(pageExpression(dash({ expression: 'ip == 1.1.1.1' }), { state: { dashboardExpression: 'protocols == dns' } }), '(ip == 1.1.1.1) && (protocols == dns)');
  });

  test('pageExpression fills ${name} and adds the controls, a control\'s own list leaves its picks out', () => {
    const state = {
      dashboardExpression: 'node == ${node}',
      dashboardVariables: {
        node: { field: 'node', applyAll: false, values: ['a'] },
        proto: { field: 'protocols', applyAll: true, values: ['tls'] }
      }
    };
    assert.equal(pageExpression(dash(), { state }), '(node == [a]) && (protocols == [tls])');
    assert.equal(pageExpression(dash(), { state }, 'node'), 'protocols == [tls]');
    assert.equal(pageExpression(dash(), { state }, 'proto'), 'node == [a]');
  });

  test('combinedExpression puts the widget filter on top of the page search', () => {
    const store = { state: { dashboardExpression: 'protocols == dns', views } };
    assert.equal(combinedExpression(dash(), store, { expression: 'dns.status == NXDOMAIN' }), '(protocols == dns) && (dns.status == NXDOMAIN)');
    assert.equal(combinedExpression(dash({ expression: 'node == a' }), store, { view: 'v1' }), '((node == a) && (protocols == dns)) && (port.dst == 80)');
    assert.equal(combinedExpression(dash(), store, {}), 'protocols == dns');
    assert.equal(combinedExpression(dash(), { state: { views } }, {}), undefined);
  });

  test('off the dashboard the page search is the url\'s alone', () => {
    const state = { dashboardExpression: 'protocols == dns', dashboardVariables: { proto: { field: 'protocols', applyAll: true, values: ['tls'] } }, views };
    const spigraph = (query = {}) => ({ name: 'Spigraph', query });
    assert.equal(pageExpression(spigraph({ expression: 'node == a' }), { state }), 'node == a');
    assert.equal(pageExpression(spigraph(), { state }), undefined);
    assert.equal(combinedExpression(spigraph({ expression: 'node == a' }), { state }, {}), 'node == a');
  });

  test('dashboardExpression is the dashboard filter and controls without the global search', () => {
    const state = { dashboardExpression: 'protocols == dns', dashboardVariables: { proto: { field: 'protocols', applyAll: true, values: ['tls'] } } };
    assert.equal(dashboardExpression(dash({ expression: 'node == a' }), { state }), '(protocols == dns) && (protocols == [tls])');
    assert.equal(dashboardExpression(dash(), { state }, 'proto'), 'protocols == dns');
    assert.equal(dashboardExpression(dash(), { state: {} }), undefined);
    assert.equal(dashboardExpression({ name: 'Spigraph', query: {} }, { state }), undefined);
  });

  test('setSummaryExpressions keeps the global search apart from the dashboard\'s own', () => {
    const store = { state: { dashboardExpression: 'protocols == dns' } };
    const body = setSummaryExpressions(dash({ expression: 'node == a' }), store, { widgets: [{ expression: 'dns.status == NXDOMAIN' }, {}] });
    assert.deepEqual(body, {
      expression: 'node == a',
      dashboardExpression: 'protocols == dns',
      widgets: [{ dashboardExpression: 'dns.status == NXDOMAIN' }, {}]
    });
    const off = setSummaryExpressions({ name: 'Spigraph', query: { expression: 'node == a' } }, store, { widgets: [] });
    assert.deepEqual(off, { expression: 'node == a', widgets: [] });
  });

  test('the full page link carries the dashboard filter', () => {
    const store = { state: { timeRange: '1', dashboardExpression: 'protocols == dns', views: [] } };
    assert.equal(widgetFullPageLink(dash(), store, { viewMode: 'timeline' }).query.expression, 'protocols == dns');
  });
});

describe('connection tree', () => {
  // a -> b (3), a -> c (7), b -> d (1), b -> a (a cycle), e -> e (a self link)
  const nodes = [
    { id: 'a', type: 1, sessions: 10 }, { id: 'b', type: 3, sessions: 5 }, { id: 'c', type: 2, sessions: 1 },
    { id: 'd', type: 2, sessions: 1 }, { id: 'e', type: 1, sessions: 20 }
  ];
  const links = [
    { source: 0, target: 1, value: 3 }, { source: 0, target: 2, value: 7 }, { source: 1, target: 3, value: 1 },
    { source: 1, target: 0, value: 1 }, { source: 4, target: 4, value: 9 }
  ];
  const count = (t) => 1 + t.children.reduce((sum, c) => sum + count(c), 0);

  test('findTreeRoot: the asked for id when present, else the busiest source', () => {
    assert.equal(findTreeRoot(nodes, 'b').id, 'b');
    assert.equal(findTreeRoot(nodes, 'nope'), null);
    assert.equal(findTreeRoot(nodes, '').id, 'e');
    assert.equal(findTreeRoot([], ''), null);
    assert.equal(findTreeRoot([{ id: 'x', type: 2, sessions: 9 }], ''), null);
  });

  test('buildConnectionTree: heaviest first, each host once, no cycles, depth honored', () => {
    const t = buildConnectionTree({ nodes, links }, nodes[0], 3);
    assert.equal(t.id, 'a');
    assert.equal(t.link, undefined);
    assert.deepEqual(t.children.map(c => c.id), ['c', 'b']);
    assert.deepEqual(t.children[1].children.map(c => c.id), ['d']);
    assert.equal(t.children[1].link.value, 3);
    assert.equal(t.children[1].link.source.id, 'a');
    assert.equal(t.children[1].link.target.id, 'b');
    assert.equal(buildConnectionTree({ nodes, links }, nodes[0], 1).children[1].children.length, 0);
    assert.equal(count(buildConnectionTree({ nodes, links }, nodes[4], 3)), 1);
  });

  test('a node fans out to MAX_TREE_CHILDREN and the tree stops at MAX_TREE_NODES', () => {
    const wide = { nodes: [{ id: 'r', type: 1, sessions: 1 }], links: [] };
    for (let i = 0; i < 40; i++) { wide.nodes.push({ id: `n${i}`, type: 2, sessions: 1 }); wide.links.push({ source: 0, target: i + 1, value: i }); }
    const t = buildConnectionTree(wide, wide.nodes[0], 1);
    assert.equal(t.children.length, MAX_TREE_CHILDREN);
    assert.equal(t.children[0].id, 'n39');

    const deep = { nodes: [{ id: 'r', type: 1, sessions: 1 }], links: [] };
    for (let i = 0; i < MAX_TREE_CHILDREN; i++) {
      deep.nodes.push({ id: `c${i}`, type: 3, sessions: 1 }); const ci = deep.nodes.length - 1;
      deep.links.push({ source: 0, target: ci, value: 1 });
      for (let j = 0; j < MAX_TREE_CHILDREN; j++) {
        deep.nodes.push({ id: `c${i}_${j}`, type: 2, sessions: 1 });
        deep.links.push({ source: ci, target: deep.nodes.length - 1, value: 1 });
      }
    }
    assert.equal(count(buildConnectionTree(deep, deep.nodes[0], 2)), MAX_TREE_NODES);
  });
});

describe('percentiles', () => {
  test('each type offers the aggregations its endpoint has', () => {
    assert.deepEqual(metricAggsFor('bar'), ['sum', 'avg', 'min', 'max', 'cardinality', 'p50', 'p90', 'p95', 'p99']);
    assert.deepEqual(metricAggsFor('timeline'), ['sum', 'p50', 'p90', 'p95', 'p99']);
    assert.deepEqual(metricAggsFor('area'), ['sum']);
    assert.deepEqual(metricAggsFor('treemap'), ['sum']);
    assert.deepEqual(metricAggsFor('boxplot'), ['sum', 'avg', 'min', 'max', 'p50', 'p90', 'p95', 'p99']);
  });

  test('a unique count of several clusters is at least that many', () => {
    assert.equal(formatResult('ip.src', 50, 'cardinality'), '50');
    clustersMerged.value = true;
    try {
      assert.equal(formatResult('ip.src', 50, 'cardinality'), '50+');
      assert.equal(formatResult('ip.src', 0, 'cardinality'), '0');
      assert.equal(formatResult('rtp.lost', 50, 'sum'), '50');
      assert.equal(formatResult('sessions', 50, 'cardinality'), '50');
      assert.equal(formatMetricValue('ip.src', 50, 'cardinality'), '50', 'a tick or a maximum');
    } finally { clustersMerged.value = false; }
  });

  test('only a multi viewer without just one cluster picked merges clusters', () => {
    const route = (cluster) => ({ query: { cluster } });
    assert.ok(!mergesClusters(route('a,b')), 'not a multi viewer');
    globalThis.MULTIVIEWER = true;
    try {
      for (const cluster of [undefined, '', 'none', 'a,b']) { assert.ok(mergesClusters(route(cluster)), cluster); }
      assert.ok(!mergesClusters(route('a')));
    } finally { delete globalThis.MULTIVIEWER; }
  });

  test('the widgets that can\'t merge clusters', () => {
    const p95 = { metricType: 'bytes', metricAgg: 'p95' };
    for (const viewMode of ['bar', 'pie', 'table', 'metric', 'gauge', 'timeline', 'heatmap']) { assert.ok(needsPercentiles({ viewMode, ...p95 }), viewMode); }
    assert.ok(needsPercentiles({ viewMode: 'boxplot' }));
    assert.ok(needsPercentiles({ viewMode: 'combo', metricAgg: 'p50', metrics: ['sessions', 'bytes'] }));
    // these draw a sum or a count whatever aggregation was saved
    for (const viewMode of ['area', 'treemap', 'waffle', 'connections']) { assert.ok(!needsPercentiles({ viewMode, ...p95 }), viewMode); }
    assert.ok(!needsPercentiles({ viewMode: 'bar', metricType: 'sessions', metricAgg: 'p95' }));
    for (const metricAgg of ['sum', 'avg', 'min', 'max', 'cardinality', undefined]) { assert.ok(!needsPercentiles({ viewMode: 'bar', metricType: 'bytes', metricAgg }), metricAgg); }
    assert.ok(!needsPercentiles(undefined));
  });

  test('a timeline or heatmap percentile draws its own series, others the sum', () => {
    assert.equal(metricHistoKey({ viewMode: 'timeline', metricType: 'bytes', metricAgg: 'p95' }), 'totBytes:p95Histo');
    assert.equal(metricHistoKey({ viewMode: 'heatmap', metricType: 'bytes', metricAgg: 'p50' }), 'totBytes:p50Histo');
    assert.equal(metricHistoKey({ viewMode: 'treemap', metricType: 'bytes', metricAgg: 'p95' }), 'totBytesHisto');
    assert.equal(metricHistoKey({ viewMode: 'timeline', metricType: 'sessions', metricAgg: 'p95' }), 'sessionsHisto');
  });

  test('saved graphs carry a percentile to SPI Graph and back', () => {
    const tl = graph({ viewMode: 'timeline', splitField: 'ip.src', metricType: 'bytes', metricAgg: 'p95' });
    const q = spigraphQueryFromGraph(tl);
    assert.equal(q.metricAgg, 'p95');
    assert.equal(q.graphType, 'totBytesHisto');
    assert.equal(graphFromSpigraphQuery({ ...q, size: '5' }, { fieldsArr }).metricAgg, 'p95');
    const heat = spigraphQueryFromGraph(graph({ viewMode: 'heatmap', field: 'ip.src', metricType: 'bytes', metricAgg: 'p99' }));
    assert.equal(heat.metricAgg, 'p99');
    assert.equal(graphFromSpigraphQuery(heat, { fieldsArr }).metricAgg, 'p99');
    // a bar's percentile is the widget's on SPI Graph; a sessions percentile is nothing
    assert.equal(spigraphQueryFromGraph(graph({ viewMode: 'bar', field: 'ip.src', metricType: 'bytes', metricAgg: 'p95' })).metricAgg, 'p95');
    assert.equal(spigraphQueryFromGraph(graph({ viewMode: 'heatmap', field: 'ip.src', metricAgg: 'p95' })).metricAgg, undefined);
    // the area can't draw one
    assert.equal(graphFromSpigraphQuery({ spiGraphType: 'area', exp: 'ip.src', graphType: 'totBytesHisto', metricAgg: 'p95' }, { fieldsArr }).metricAgg, 'sum');
  });

  test('the page\'s sum or percentile replaces the saved one', () => {
    const saved = graph({ viewMode: 'heatmap', field: 'ip.src', metricType: 'bytes', metricAgg: 'p95' });
    const page = graphFromSpigraphQuery({ spiGraphType: 'heatmap', exp: 'ip.src', graphType: 'totBytesHisto' }, { fieldsArr });
    assert.equal(graphOnSpigraph(saved, page).metricAgg, 'sum');
  });
});

describe('compare and levels', () => {
  test('an unsplit timeline or area and a metric without a field can compare', () => {
    assert.ok(allowsCompare({ viewMode: 'timeline' }));
    assert.ok(allowsCompare({ viewMode: 'area' }));
    assert.ok(!allowsCompare({ viewMode: 'timeline', splitField: 'ip.src' }));
    assert.ok(allowsCompare({ viewMode: 'metric' }));
    assert.ok(!allowsCompare({ viewMode: 'metric', field: 'ip.src' }));
    assert.ok(!allowsCompare({ viewMode: 'bar' }));
  });

  test('a compare reaches back an hour, a day, a week or four weeks, not from an all time search', () => {
    const store = (timeRange) => ({ state: { timeRange, time: { startTime: 1000000, stopTime: 1003600 } } });
    assert.equal(compareOffset({ compare: 'hour' }, store(1)), 3600);
    assert.equal(compareOffset({ compare: 'fourWeeks' }, store(1)), 2419200);
    assert.equal(compareOffset({ compare: 'day' }, store(1)), 86400);
    assert.equal(compareOffset({ compare: 'week' }, store(0)), 604800);
    assert.equal(compareOffset({ compare: 'week' }, store(-1)), 0);
    assert.equal(compareOffset({ compare: '' }, store(1)), 0);
    assert.equal(compareOffset({ compare: 'year' }, store(1)), 0);
  });

  test('levels give reference lines and colors at or above them', () => {
    const w = { gaugeWarn: 10, gaugeCrit: 20 };
    assert.deepEqual(widgetThresholds(w).map(t => t.value), [10, 20]);
    assert.deepEqual(widgetThresholds({ gaugeCrit: 5 }).map(t => t.value), [5]);
    assert.equal(thresholdColor(w, 9), '');
    assert.notEqual(thresholdColor(w, 10), '');
    assert.notEqual(thresholdColor(w, 20), thresholdColor(w, 10));
    assert.ok(hasLevels('table') && hasLevels('bar') && hasLevels('metric') && !hasLevels('pie'));
  });

  test('compare and control type are kept only when valid', () => {
    assert.equal(normalizeWidget({ viewMode: 'timeline', compare: 'week' }).compare, 'week');
    assert.equal(normalizeWidget({ viewMode: 'timeline', compare: 'month' }).compare, '');
    assert.equal(normalizeWidget({ viewMode: 'control', field: 'port.dst', controlType: 'range' }).controlType, 'range');
    assert.equal(normalizeWidget({ viewMode: 'control', field: 'port.dst', controlType: 'slider' }).controlType, 'list');
    // a saved graph carries both
    assert.equal(graphFromWidget({ viewMode: 'timeline', splitField: 'ip.src', compare: 'day', gaugeWarn: 3 }).gaugeWarn, 3);
  });
});

describe('timeline series math', () => {
  const values = [60, 120, 0, 240, null];

  test('a drawn bucket lasts until the next, the last until the end', () => {
    assert.deepEqual(bucketSeconds([0, 60, 120], 300), [60, 60, 180]);
  });

  test('per second divides each bucket by its own seconds', () => {
    assert.deepEqual(seriesMath(values, 'rate', [60, 60, 60, 120, 60]), [1, 2, 0, 2, 0]);
  });

  test('a running total adds up every bucket, an empty one counting 0', () => {
    assert.deepEqual(seriesMath(values, 'cumulative'), [60, 180, 180, 420, 420]);
  });

  test('a moving average over the last buckets, fewer at the start', () => {
    assert.equal(MOVING_AVG_BUCKETS, 5);
    assert.deepEqual(seriesMath(values, 'movingAvg'), [60, 90, 60, 105, 84]);
    const long = seriesMath([50, 0, 0, 0, 0, 0, 10], 'movingAvg');
    assert.equal(long[5], 0, 'the first bucket has left the window');
    assert.equal(long[6], 2);
  });

  test('no math leaves the values as they are', () => {
    assert.equal(seriesMath(values, ''), values);
  });

  test('a percentile has none, an unknown math is none', () => {
    assert.equal(widgetSeriesMath({ seriesMath: 'rate' }, false), 'rate');
    assert.equal(widgetSeriesMath({ seriesMath: 'rate' }, true), '');
    assert.equal(widgetSeriesMath({ seriesMath: 'median' }, false), '');
  });

  test('a saved widget keeps a known series math only', () => {
    assert.equal(normalizeWidget({ viewMode: 'timeline', seriesMath: 'movingAvg' }).seriesMath, 'movingAvg');
    assert.equal(normalizeWidget({ viewMode: 'timeline', seriesMath: 'bogus' }).seriesMath, '');
  });
});

describe('movers table', () => {
  const map = (o) => new Map(Object.entries(o).map(([k, v]) => [k, { item: k, value: v }]));

  test('the biggest changes first either way, a new value has no ratio', () => {
    const rows = moversRows(map({ a: 100, b: 10, c: 50, d: 7 }), map({ a: 90, b: 60, d: 7, e: 30 }), 10);
    // c and b both moved 50, c is larger now
    assert.deepEqual(rows.map(r => r.item), ['c', 'b', 'e', 'a'], 'd did not change');
    assert.deepEqual(rows[1], { item: 'b', now: 10, before: 60, change: -50, ratio: -50 / 60 });
    assert.equal(rows[0].ratio, null);
    assert.equal(rows[2].now, 0);
  });

  test('only the new values, or only the gone ones', () => {
    const now = map({ a: 100, b: 10, c: 50 });
    const before = map({ a: 90, b: 60, e: 30 });
    assert.deepEqual(moversRows(now, before, 10, 'new').map(r => r.item), ['c']);
    assert.deepEqual(moversRows(now, before, 10, 'gone').map(r => r.item), ['e']);
    assert.deepEqual(moversRows(now, before, 10, 'all').map(r => r.item), ['c', 'b', 'e', 'a']);
    assert.equal(normalizeWidget({ viewMode: 'movers', field: 'ip.src', moversShow: 'new' }).moversShow, 'new');
    assert.equal(normalizeWidget({ viewMode: 'movers', field: 'ip.src', moversShow: 'bogus' }).moversShow, 'all');
    const g = graph({ viewMode: 'movers', field: 'ip.src', compare: 'week', moversShow: 'gone' });
    assert.equal(spigraphQueryFromGraph(g).moversShow, 'gone');
    assert.equal(graphFromSpigraphQuery(spigraphQueryFromGraph(g)).moversShow, 'gone');
    assert.equal(spigraphQueryFromGraph({ ...g, moversShow: 'all' }).moversShow, undefined, 'every change is the default');
  });

  test('ties go to the larger value now, the rest is cut to its length', () => {
    const rows = moversRows(map({ a: 20, b: 30 }), map({ a: 10, b: 20 }), 1);
    assert.deepEqual(rows.map(r => r.item), ['b']);
  });

  test('a sort by change or % ranks every value looked at, the others only order what is shown', () => {
    // a, b and c rose, d and e fell a little; the biggest changes are all rises
    const pool = moversRows(map({ a: 100, b: 80, c: 60, d: 5, e: 1 }), map({ a: 10, b: 20, c: 30, d: 15, e: 9 }), Infinity);
    assert.deepEqual(sortMovers(pool, null, 3).map(r => r.item), ['a', 'b', 'c']);
    assert.deepEqual(sortMovers(pool, { key: 'change', order: 'asc' }, 3).map(r => r.item), ['d', 'e', 'c'], 'the falls come from the whole pool');
    assert.deepEqual(sortMovers(pool, { key: 'change', order: 'desc' }, 2).map(r => r.item), ['a', 'b']);
    assert.deepEqual(sortMovers(pool, { key: 'ratio', order: 'asc' }, 2).map(r => r.item), ['e', 'd']);
    assert.deepEqual(sortMovers(pool, { key: 'before', order: 'desc' }, 3).map(r => r.item), ['c', 'b', 'a'], 'only the 3 shown');
    assert.deepEqual(sortMovers(pool, { key: 'item', order: 'desc' }, 3).map(r => r.item), ['c', 'b', 'a']);
  });

  test('a new value sorts as the biggest % rise', () => {
    const pool = moversRows(map({ a: 50, b: 40, n: 5 }), map({ a: 10, b: 1 }), Infinity);
    assert.deepEqual(sortMovers(pool, { key: 'ratio', order: 'desc' }, 3).map(r => r.item), ['n', 'b', 'a']);
  });

  test('values sort as text with their numbers as numbers', () => {
    assert.deepEqual(['10.0.0.10', '10.0.0.9', '9.1.1.1'].sort(compareItems), ['9.1.1.1', '10.0.0.9', '10.0.0.10']);
    assert.deepEqual([10, 9, 100].sort(compareItems), [9, 10, 100]);
  });
});

describe('column sort clicks', () => {
  test('a new column starts biggest first, values A to Z, again reverses', () => {
    assert.deepEqual(nextSort(null, 'bytes'), { key: 'bytes', order: 'desc' });
    assert.deepEqual(nextSort(null, 'item'), { key: 'item', order: 'asc' });
    assert.deepEqual(nextSort({ key: 'bytes', order: 'desc' }, 'bytes'), { key: 'bytes', order: 'asc' });
    assert.deepEqual(nextSort({ key: 'item', order: 'asc' }, 'item'), { key: 'item', order: 'desc' });
    assert.deepEqual(nextSort({ key: 'item', order: 'asc' }, 'bytes'), { key: 'bytes', order: 'desc' });
  });

  test('a third click goes back to the default only where there is one', () => {
    assert.equal(nextSort({ key: 'now', order: 'asc' }, 'now', true), null);
    assert.deepEqual(nextSort({ key: 'now', order: 'asc' }, 'now'), { key: 'now', order: 'desc' });
  });

  test('a table is fetched with its own sort unless the view has one', () => {
    const w = { viewMode: 'table', field: 'ip.src', metrics: ['bytes'], sortMetric: 'sessions', order: 'desc' };
    assert.deepEqual(tableSort(w), { key: 'sessions', order: 'desc' });
    assert.deepEqual(tableSort({ ...w, orderBy: 'key', order: 'asc' }), { key: 'item', order: 'asc' });
    assert.deepEqual(tableSort({ field: 'ip.src' }), { key: 'sessions', order: 'desc' });
    assert.equal(withTableSort(w, null), w);
    const byBytes = withTableSort({ ...w, orderBy: 'key' }, { key: 'bytes', order: 'asc' });
    assert.equal(byBytes.sortMetric, 'bytes');
    assert.equal(byBytes.order, 'asc');
    assert.equal(byBytes.orderBy, undefined);
    const byName = withTableSort(w, { key: 'item', order: 'desc' });
    assert.equal(byName.orderBy, 'key');
    assert.equal(byName.order, 'desc');
    assert.equal(byName.sortMetric, 'sessions');
  });

  test('SPI Graph draws a flow map with the widget, its destination the other field', () => {
    const g = graph({ viewMode: 'flowmap', fields: ['country.src', 'country.dst'], length: 20 });
    const q = spigraphQueryFromGraph(g);
    assert.equal(q.spiGraphType, 'flowmap');
    assert.equal(q.exp, 'country.src');
    assert.equal(q.subFields, 'country.dst');
    const back = graphFromSpigraphQuery({ spiGraphType: 'flowmap', exp: 'country.src', subFields: 'country.dst', size: '20' });
    assert.equal(back.viewMode, 'flowmap');
    assert.deepEqual(back.fields, ['country.src', 'country.dst']);
    assert.deepEqual(graphFromSpigraphQuery({ spiGraphType: 'flowmap', exp: 'country.src' }).fields, ['country.src', 'country.dst'], 'the destination country by default');
    assert.ok(graphDrawnAsWidget(back));
    assert.ok(widgetIsGraph(back));
  });

  test('SPI Graph draws a movers table with the widget, its compare in the url', () => {
    const g = graph({ viewMode: 'movers', field: 'ip.src', compare: 'week', length: 20 });
    const q = spigraphQueryFromGraph(g);
    assert.equal(q.spiGraphType, 'movers');
    assert.equal(q.compare, 'week');
    assert.equal(spigraphQueryFromGraph(graph({ viewMode: 'movers', field: 'ip.src', compare: 'day' })).compare, undefined, 'a day back is the default');
    const back = graphFromSpigraphQuery({ spiGraphType: 'movers', exp: 'ip.src', size: '20', compare: 'week' });
    assert.equal(back.viewMode, 'movers');
    assert.equal(back.compare, 'week');
    assert.equal(graphFromSpigraphQuery({ spiGraphType: 'movers', exp: 'ip.src' }).compare, 'day');
    assert.ok(graphDrawnAsWidget(back));
    assert.ok(widgetIsGraph(back));
    assert.equal(graphOnSpigraph(graph({ viewMode: 'movers', field: 'ip.src', compare: 'day' }), back).compare, 'week', 'the page picks the compare');
  });

  test('a movers table always compares, an editor offers it the earlier windows', () => {
    assert.ok(isMoversMode('movers'));
    assert.ok(allowsCompare({ viewMode: 'movers', field: 'ip.src' }));
    assert.equal(normalizeWidget({ viewMode: 'movers', field: 'ip.src', compare: 'fourWeeks' }).compare, 'fourWeeks');
  });
});

const { sparkPath, onGrid } = await import('../viewer/vueapp/src/components/summary/widgets/sparkline.js');

describe('trend lines', () => {
  test('a path across the box, the largest value near the top', () => {
    assert.equal(sparkPath([[0, 0], [10, 10]]), 'M0.00,24.00 L100.00,2.00');
    assert.equal(sparkPath([[0, 5]]), '', 'one point draws nothing');
    assert.equal(sparkPath(null), '');
  });

  test('a series on its graph\'s grid, a missing bucket as 0', () => {
    assert.deepEqual(onGrid([[0, 1], [120000, 3]], { xmin: 0, xmax: 180000, interval: 60 }), [[0, 1], [60000, 0], [120000, 3], [180000, 0]]);
    assert.deepEqual(onGrid([[0, 1]], {}), [[0, 1]], 'no grid leaves it as it is');
  });
});

describe('connection graph baseline and conversations', () => {
  test('a connection graph can compare, its compare is the baseline in hours', () => {
    assert.ok(allowsCompare({ viewMode: 'connections', fields: ['ip.src', 'ip.dst'] }));
    assert.deepEqual(COMPARE_BASELINE_HOURS, { hour: 1, day: 24, week: 168, fourWeeks: 672 });
    const g = graph({ viewMode: 'connections', fields: ['ip.src', 'ip.dst'], compare: 'week' });
    const q = spigraphQueryFromGraph(g);
    assert.equal(q.baselineDate, '168');
    assert.equal(spigraphQueryFromGraph(graph({ viewMode: 'connections', fields: ['ip.src', 'ip.dst'] })).baselineDate, undefined);
    assert.equal(spigraphQueryFromGraph(graph({ viewMode: 'tree', fields: ['ip.src', 'ip.dst'], compare: 'week' })).baselineDate, undefined, 'only the graph has one');
  });

  test('a conversation table takes a pair of fields the summary aggregates on their own', () => {
    assert.ok(isFieldPair('conversations'));
    assert.deepEqual(fieldCountLimits('conversations'), [2, 2]);
    assert.ok(fieldUsableBy('conversations', { exp: 'ip.src', dbField: 'source.ip' }, 'src'));
    assert.ok(!fieldUsableBy('conversations', { exp: 'ip.dst:port' }, 'dst'));
    assert.ok(!fieldUsableBy('conversations', { exp: 'ip', noFacet: true }, 'src'));
  });
});

describe('float field metrics', () => {
  test('integer and float fields are numeric, text and ip fields are not', () => {
    assert.ok(isNumericField({ type: 'integer' }));
    assert.ok(isNumericField({ type: 'float' }));
    assert.ok(!isNumericField({ type: 'termfield' }));
    assert.ok(!isNumericField({ type: 'ip' }));
    assert.ok(!isNumericField(undefined));
  });
  test('a fractional value keeps two decimals whatever its aggregation', () => {
    assert.equal(formatMetricValue('rtp.mos', 3.6500000953674316, 'min'), '3.65');
    assert.equal(formatMetricValue('rtp.mos', 12.46999979019165), '12.47');
    assert.equal(formatMetricValue('rtp.lost', 512), '512');
  });
  test('a field named for its aggregation is not prefixed with it again', () => {
    globalThis.testFields = [{ exp: 'rtp.jitter-max', dbField: 'rtp.jitterMax', friendlyName: 'Max Jitter' }, { exp: 'rtp.mos', dbField: 'rtp.mos', friendlyName: 'MOS' }];
    const t = (key) => ({ 'sessions.summary.agg.max': 'Max', 'sessions.summary.agg.avg': 'Average' })[key] ?? key;
    assert.equal(metricLabel('rtp.jitter-max', 'max', t), 'Max Jitter');
    assert.equal(metricLabel('rtp.mos', 'avg', t), 'Average MOS');
    assert.equal(metricLabel('rtp.mos', 'max', t), 'Max MOS');
  });
});

describe('percentage metrics', () => {
  test('a gauge or an unsplit metric of a count or a sum', () => {
    assert.equal(allowsPercent({ viewMode: 'metric' }), true);
    assert.equal(allowsPercent({ viewMode: 'gauge', metricType: 'bytes' }), true);
    assert.equal(allowsPercent({ viewMode: 'metric', metricType: 'bytes', metricAgg: 'sum' }), true);
    assert.equal(allowsPercent({ viewMode: 'metric', field: 'ip.src' }), false, 'a split metric has no one number');
    assert.equal(allowsPercent({ viewMode: 'metric', metricType: 'bytes', metricAgg: 'avg' }), false, 'no share of an average');
    assert.equal(allowsPercent({ viewMode: 'gauge', metricType: 'bytes', metricAgg: 'cardinality' }), false);
    assert.equal(allowsPercent({ viewMode: 'bar' }), false);
    assert.equal(allowsPercent(undefined), false);
    assert.equal(showsPercent({ viewMode: 'metric' }), false, 'only when asked');
    assert.equal(showsPercent({ viewMode: 'metric', percent: true }), true);
    assert.equal(showsPercent({ viewMode: 'metric', percent: true, field: 'ip.src' }), false, 'a saved percent a field has since split');
  });

  test('normalized from a saved widget', () => {
    const w = normalizeWidget({ viewMode: 'metric', percent: true, percentOf: 'crypto.kex == EXISTS!' });
    assert.equal(w.percent, true);
    assert.equal(w.percentOf, 'crypto.kex == EXISTS!');
    const bad = normalizeWidget({ viewMode: 'metric', percent: 'yes', percentOf: { a: 1 } });
    assert.equal(bad.percent, false);
    assert.equal(bad.percentOf, '');
    assert.equal(normalizeWidget({ viewMode: 'metric' }).percent, false);
  });

  test('no share of nothing', () => {
    assert.equal(percentOfTotal({ value: 5, of: 10 }), 50);
    assert.equal(percentOfTotal({ value: 15, of: 10 }), 150, 'over 100 when the search is not within percentOf');
    assert.equal(percentOfTotal({ value: 0, of: 10 }), 0);
    assert.equal(percentOfTotal({ of: 10 }), 0);
    for (const row of [{ value: 0, of: 0 }, { value: 5, of: 0 }, { value: 5 }, { value: 5, of: -3 }, { value: 5, of: Infinity }, { value: 5, of: NaN }, { value: Infinity, of: 10 }, undefined, null]) {
      assert.equal(percentOfTotal(row), null, JSON.stringify(row));
    }
  });

  test('never rounded to 0 or 100 when it is not', () => {
    assert.equal(formatPercent(50), '50%');
    assert.equal(formatPercent(100 / 3), '33.3%');
    assert.equal(formatPercent(200 / 3), '66.7%');
    assert.equal(formatPercent(0), '0%');
    assert.equal(formatPercent(100), '100%');
    assert.equal(formatPercent(150), '150%');
    assert.equal(formatPercent(1e-5), '<0.1%');
    assert.equal(formatPercent(99.99), '>99.9%');
    assert.equal(formatPercent(100.01), '<100.1%');
    assert.equal(formatPercent(null), '-');
    assert.equal(formatPercent(undefined), '-');
    assert.equal(formatPercent(NaN), '-');
    assert.equal(formatPercent(Infinity), '-');
    assert.equal(percentNumber(3.25), '3.3');
    assert.equal(percentNumber(null), '');
  });
});

describe('system dashboards with no data', () => {
  const list = [{ id: 'system-http' }, { id: 'system-mqtt' }, { id: 'system-ss7' }];
  const noData = new Set(['system-mqtt', 'system-ss7']);
  const ids = (l) => l.map(d => d.id);

  test('the empty ones are left out, but not the default or the one open', () => {
    assert.deepEqual(ids(splitEmptyDashboards(list, noData).shown), ['system-http']);
    assert.deepEqual(ids(splitEmptyDashboards(list, noData).hidden), ['system-mqtt', 'system-ss7']);
    const kept = splitEmptyDashboards(list, noData, ['system-ss7', '']);
    assert.deepEqual(ids(kept.shown), ['system-http', 'system-ss7']);
    assert.deepEqual(ids(kept.hidden), ['system-mqtt']);
    assert.deepEqual(splitEmptyDashboards(list, undefined), { shown: list, hidden: [] }, 'before the check comes back');
  });

  test("checked against the page's time range, typed search and view", () => {
    const store = (timeRange, startTime, stopTime) => ({ state: { timeRange, time: { startTime, stopTime } } });
    assert.deepEqual(pageSearchParams(store('-1', 5, 6), { query: {} }), { date: -1 });
    assert.deepEqual(pageSearchParams(store('24', 100, 200), { query: {} }), { startTime: 100, stopTime: 200 });
    assert.deepEqual(pageSearchParams(store('0', 100, 200), { query: { bounding: 'both' } }), { startTime: 100, stopTime: 200, bounding: 'both' });
    assert.deepEqual(pageSearchParams(store('-1'), { query: { expression: 'ip == 10.0.0.1', view: 'v1', dashboard: 'system-http', expression2: 'x' } }),
      { date: -1, expression: 'ip == 10.0.0.1', view: 'v1' }, 'not the open dashboard');
  });
});
