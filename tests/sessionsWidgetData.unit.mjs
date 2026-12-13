/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests for the dashboard Sessions List widget's data helpers
(summary/widgets/sessionsWidgetData.js). Run with `npm run test:unit`.

The vueapp modules are written for vite: extensionless relative imports and
the @common alias. A resolve hook adds the extension and swaps in stubs for
the modules that need the browser app (FieldService, utils, fetchWrapper,
vueFilters, the dashboard request planner); the planner stub records its
request and returns globalThis.fetchResult.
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
  '@common/queryTimes.js': stub('export const startQuery = () => undefined; export const finishQuery = () => {};'),
  '@common/fetchWrapper.js': stub(`
    export const fetchWrapper = async (opts) => { globalThis.lastFetch = opts; return globalThis.fetchResult; };`),
  '/dashboardRequests': stub(`
    export const dashboardRequest = async (opts) => { globalThis.lastFetch = { ...opts, method: 'POST' }; return globalThis.fetchResult; };`),
  '@common/vueFilters.js': stub(`
    export const commaString = String;
    export const humanReadableBytes = String;
    export const timezoneDateString = (ms, tz, showMs) => 'date:' + ms + ':' + tz + ':' + !!showMs;
    export const protocol = (p) => ({ 6: 'tcp', 17: 'udp' })[p] || String(p);
    export const ethertype = (e) => 'ethertype:' + e;
    export const extractIPv6String = (v) => 'v6:' + v;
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
  { exp: 'starttime', dbField: 'firstPacket', friendlyName: 'Start Time', type: 'seconds' },
  { exp: 'ip.src', dbField: 'source.ip', friendlyName: 'Src IP', type: 'ip' },
  { exp: 'port.dst', dbField: 'destination.port', friendlyName: 'Dst Port', type: 'integer' },
  { exp: 'host.http', dbField: 'http.host', friendlyName: 'Hostname', type: 'lotermfield' },
  { exp: 'ip.protocol', dbField: 'ipProtocol', friendlyName: 'IP Protocol', type: 'lotermfield', transform: 'ipProtocolLookup' },
  { exp: 'country.src', dbField: 'source.geo.country_iso_code', friendlyName: 'Src Country', type: 'uptermfield' },
  // no column of their own
  { exp: 'ip', dbField: 'ipall', friendlyName: 'All IP fields', type: 'ip', noFacet: 'true' },
  { exp: 'port', dbField: 'portall', friendlyName: 'All port fields', type: 'integer', regex: '^port' },
  { exp: 'ip.dst:port', dbField: 'destination.ip:port', friendlyName: 'Dst IP:Dst Port' },
  // a Sessions page custom column (children still exps) and the info column
  { exp: 'src', dbField: 'src', friendlyName: 'Src IP / Country', sortBy: 'source.ip', children: ['ip.src', 'country.src'] },
  { exp: 'info', dbField: 'info', friendlyName: 'Info', unsortable: true, children: ['host.http'] }
];

const {
  DEFAULT_SORT_DB_FIELD, fieldHasColumn, columnSortDbField, widgetSortDbField, sessionsColumns,
  sessionsLength, sessionsRequestParams, cellValues, formatCellText, sessionsCSV, fetchSessions,
  sessionsStart, sessionsPage, MAX_SESSIONS_WINDOW, nextSort
} = await import('../viewer/vueapp/src/components/summary/widgets/sessionsWidgetData.js');
const { dashboardPageQuery } = await import('../viewer/vueapp/src/components/summary/widgets/widgetData.js');

const field = (exp) => globalThis.testFields.find(f => f.exp === exp);

describe('columns', () => {
  test('one column per exp, labeled by friendly name, unknown exps kept', () => {
    const cols = sessionsColumns(['ip.src', 'nope']);
    assert.deepEqual(cols.map(c => [c.exp, c.label, c.parts.map(p => p.dbField)]), [
      ['ip.src', 'Src IP', ['source.ip']],
      ['nope', 'nope', []]
    ]);
  });

  test('a custom column reads its children', () => {
    const [col] = sessionsColumns(['src']);
    assert.deepEqual(col.parts.map(p => p.dbField), ['source.ip', 'source.geo.country_iso_code']);
    assert.equal(col.sortDb, 'source.ip');
  });

  test('fields with no column of their own have no parts', () => {
    for (const exp of ['ip', 'port', 'ip.dst:port']) {
      assert.equal(fieldHasColumn(field(exp)), false, exp);
      assert.deepEqual(sessionsColumns([exp])[0].parts, [], exp);
    }
    assert.equal(fieldHasColumn(field('host.http')), true);
  });

  test('sortable columns', () => {
    assert.equal(columnSortDbField(field('port.dst')), 'destination.port');
    assert.equal(columnSortDbField(field('info')), undefined);
    assert.equal(columnSortDbField(field('ip')), undefined);
    assert.equal(columnSortDbField(undefined), undefined);
  });
});

describe('sort', () => {
  test('defaults to the session stop time', () => {
    assert.equal(DEFAULT_SORT_DB_FIELD, 'lastPacket');
    assert.equal(widgetSortDbField({ sortField: '' }), 'lastPacket');
    assert.equal(widgetSortDbField({}), 'lastPacket');
  });

  test('uses the sort field, or stop time when it can not sort', () => {
    assert.equal(widgetSortDbField({ sortField: 'port.dst' }), 'destination.port');
    assert.equal(widgetSortDbField({ sortField: 'src' }), 'source.ip');
    assert.equal(widgetSortDbField({ sortField: 'info' }), 'lastPacket');
    assert.equal(widgetSortDbField({ sortField: 'ip.dst:port' }), 'lastPacket');
    assert.equal(widgetSortDbField({ sortField: 'missing' }), 'lastPacket');
  });
});

describe('header clicks', () => {
  const portCol = { exp: 'port.dst', sortDb: 'destination.port' };

  test('another column sorts ascending', () => {
    assert.deepEqual(nextSort({ sortField: '', order: 'desc' }, portCol), { sortField: 'port.dst', order: 'asc' });
  });

  test('the sorted column flips its order', () => {
    assert.deepEqual(nextSort({ sortField: 'port.dst', order: 'asc' }, portCol), { sortField: 'port.dst', order: 'desc' });
    assert.deepEqual(nextSort({ sortField: 'port.dst', order: 'desc' }, portCol), { sortField: 'port.dst', order: 'asc' });
  });

  test('the stop time column flips the default sort', () => {
    assert.deepEqual(nextSort({ sortField: '', order: 'desc' }, { exp: 'stoptime', sortDb: 'lastPacket' }), { sortField: '', order: 'asc' });
  });

  test('the start time column sorts ascending', () => {
    assert.deepEqual(nextSort({ sortField: '', order: 'desc' }, { exp: 'starttime', sortDb: 'firstPacket' }), { sortField: 'starttime', order: 'asc' });
  });

  test('a custom column sorts by its sortBy', () => {
    const [src] = sessionsColumns(['src']);
    assert.deepEqual(nextSort({ sortField: '', order: 'desc' }, src), { sortField: 'src', order: 'asc' });
    assert.deepEqual(nextSort({ sortField: 'src', order: 'asc' }, src), { sortField: 'src', order: 'desc' });
  });

  test('a column that can not sort changes nothing', () => {
    const sort = { sortField: 'port.dst', order: 'asc' };
    assert.equal(nextSort(sort, sessionsColumns(['info'])[0]), sort);
  });
});

describe('request params', () => {
  test('columns, sort and limit', () => {
    const cols = sessionsColumns(['ip.src', 'src', 'port.dst', 'ip']);
    const params = sessionsRequestParams(cols, { sortField: 'port.dst', order: 'asc', length: 50 });
    assert.deepEqual(params, {
      flatten: 1,
      start: 0,
      length: 50,
      order: 'destination.port:asc',
      fields: 'source.ip,source.geo.country_iso_code,destination.port'
    });
  });

  test('default sort is stop time descending and is always requested', () => {
    const params = sessionsRequestParams(sessionsColumns(['ip.src']), { length: 10 });
    assert.equal(params.order, 'lastPacket:desc');
    assert.equal(params.fields, 'source.ip,lastPacket');
  });

  test('never an empty field list', () => {
    assert.equal(sessionsRequestParams(sessionsColumns(['ip']), {}).fields, 'lastPacket');
  });

  test('limit falls back to the default and is capped', () => {
    assert.equal(sessionsLength({}), 20);
    assert.equal(sessionsLength({ length: 'x' }), 20);
    assert.equal(sessionsLength({ length: 100000 }), 100);
    assert.equal(sessionsLength({ length: '10' }), 10);
  });
});

describe('paging', () => {
  test('the request starts at the page start', () => {
    const cols = sessionsColumns(['ip.src']);
    assert.equal(sessionsRequestParams(cols, { length: 20, pageStart: 40 }).start, 40);
    assert.equal(sessionsRequestParams(cols, { length: 20 }).start, 0);
    assert.equal(sessionsStart({ pageStart: -5 }), 0);
    assert.equal(sessionsStart({ pageStart: 'x' }), 0);
  });

  test('a middle page', () => {
    assert.deepEqual(sessionsPage(20, 20, 45), { first: 21, last: 40, prevStart: 0, nextStart: 40, lastStart: 40 });
  });

  test('the first and last pages', () => {
    assert.deepEqual(sessionsPage(0, 20, 45), { first: 1, last: 20, prevStart: null, nextStart: 20, lastStart: 40 });
    assert.deepEqual(sessionsPage(40, 20, 45), { first: 41, last: 45, prevStart: 20, nextStart: null, lastStart: 40 });
    assert.deepEqual(sessionsPage(0, 20, 20), { first: 1, last: 20, prevStart: null, nextStart: null, lastStart: 0 });
  });

  test('no sessions', () => {
    assert.deepEqual(sessionsPage(0, 20, 0), { first: 0, last: 0, prevStart: null, nextStart: null, lastStart: 0 });
  });

  test('a start past the end shows the last page', () => {
    assert.deepEqual(sessionsPage(100, 20, 45), { first: 41, last: 45, prevStart: 20, nextStart: null, lastStart: 40 });
  });

  test('stops where the database stops paging', () => {
    const page = sessionsPage(MAX_SESSIONS_WINDOW - 100, 100, 50000);
    assert.equal(page.last, MAX_SESSIONS_WINDOW);
    assert.equal(page.nextStart, null);
    assert.equal(page.lastStart, MAX_SESSIONS_WINDOW - 100);
  });
});

describe('cells', () => {
  test('values as a list', () => {
    const f = field('host.http');
    assert.deepEqual(cellValues({ 'http.host': ['a', 'b'] }, f), ['a', 'b']);
    assert.deepEqual(cellValues({ 'http.host': 'a' }, f), ['a']);
    assert.deepEqual(cellValues({ 'http.host': 0 }, f), [0]);
    assert.deepEqual(cellValues({ 'http.host': '' }, f), []);
    assert.deepEqual(cellValues({}, f), []);
  });

  test('text formatting', () => {
    assert.equal(formatCellText(field('starttime'), 1700000000000, { timezone: 'gmt', ms: false }), 'date:1700000000000:gmt:false');
    assert.equal(formatCellText(field('ip.protocol'), 6), 'tcp');
    assert.equal(formatCellText(field('port.dst'), 1234), '1234');
    assert.equal(formatCellText({ type: 'integer', transform: 'ethertypeLookup' }, 2054), 'ethertype:2054');
  });

  test('csv', () => {
    const cols = sessionsColumns(['starttime', 'src', 'host.http']);
    const rows = [
      { firstPacket: 5, 'source.ip': '10.0.0.1', 'source.geo.country_iso_code': 'US', 'http.host': ['a.com', 'b.com'] },
      { firstPacket: 6, 'source.ip': '10.0.0.2' }
    ];
    assert.deepEqual(sessionsCSV(cols, rows, { timezone: 'local' }), {
      headers: ['Start Time', 'Src IP / Country', 'Hostname'],
      rows: [
        ['date:5:local:false', '10.0.0.1, US', 'a.com, b.com'],
        ['date:6:local:false', '10.0.0.2', '']
      ]
    });
  });
});

describe('fetchSessions', () => {
  const route = { name: 'Arkime', query: { expression: 'port.dst == 80', bounding: 'first', interval: 'auto' } };
  const store = { state: { views: [{ id: 'v1', expression: 'ip.src == 10.0.0.1' }], timeRange: '-1', time: {} } };

  test('POSTs /api/sessions with the global and dashboard searches apart, time and columns', async () => {
    globalThis.fetchResult = { data: [{ id: 'a' }], recordsFiltered: 1234, recordsTotal: 9999 };
    const widget = { viewMode: 'sessions', fields: ['ip.src'], view: 'v1', expression: 'tags == x', length: 10, order: 'desc' };
    const res = await fetchSessions(route, store, widget, { signal: 'sig' });
    assert.deepEqual(res, { rows: [{ id: 'a' }], total: 1234 });
    const { url, method, data, signal } = globalThis.lastFetch;
    assert.equal(url, 'api/sessions');
    assert.equal(method, 'POST');
    assert.equal(signal, 'sig');
    assert.deepEqual(data, {
      flatten: 1,
      start: 0,
      length: 10,
      order: 'lastPacket:desc',
      fields: 'source.ip,lastPacket',
      expression: 'port.dst == 80',
      dashboardExpression: '(ip.src == 10.0.0.1) && (tags == x)',
      bounding: 'first',
      interval: 'auto',
      date: '-1',
      dashboardPage: 'expression=port.dst+%3D%3D+80&bounding=first&interval=auto'
    });
  });

  test('a widget with no columns asks for a field', async () => {
    await assert.rejects(fetchSessions(route, store, { viewMode: 'sessions', fields: [] }), { i18n: 'sessions.summary.widget.fieldRequired' });
  });

  test('a missing data list is no rows', async () => {
    globalThis.fetchResult = {};
    assert.deepEqual(await fetchSessions(route, store, { viewMode: 'sessions', fields: ['ip.src'] }), { rows: [], total: 0 });
  });
});

describe('dashboardPageQuery', () => {
  test('is the page url query, url encoded, a list param repeated', () => {
    const route = { name: 'Arkime', query: { dashboard: 'sys:overview', expression: 'a && b', date: '24', 'var.host': ['x.com', 'y&z'], empty: null } };
    const query = dashboardPageQuery(route);
    assert.equal(query, 'dashboard=sys%3Aoverview&expression=a+%26%26+b&date=24&var.host=x.com&var.host=y%26z');
    const back = new URLSearchParams(query);
    assert.equal(back.get('expression'), 'a && b');
    assert.deepEqual(back.getAll('var.host'), ['x.com', 'y&z']);
  });

  test('no query is an empty string (still a dashboard call)', () => {
    assert.equal(dashboardPageQuery({ name: 'Arkime', query: {} }), '');
    assert.equal(dashboardPageQuery({ name: 'Arkime' }), '');
  });

  test('another page drawing a widget is not a dashboard call', () => {
    assert.equal(dashboardPageQuery({ name: 'Spigraph', query: { expression: 'a' } }), undefined);
    assert.equal(dashboardPageQuery({ query: {} }), undefined);
  });
});
