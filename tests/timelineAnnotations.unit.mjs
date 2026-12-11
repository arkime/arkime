/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests for a timeline's annotations
(viewer/vueapp/src/components/summary/widgets/timelineAnnotations.js and
annotationTime.js). Run with `npm run test:unit`.
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';

const {
  normalizeAnnotations, annotationLabel, annotationSearches, annotationWidget, annotationSpans, annotationMarks, MAX_ANNOTATIONS, ANNOTATION_COLORS,
  timelineAnnotations, annotationsFromRows, annotationRows
} = await import('../viewer/vueapp/src/components/summary/widgets/timelineAnnotations.js');
const { noteTimeText, parseNoteTime } = await import('../viewer/vueapp/src/components/summary/widgets/annotationTime.js');

const HOUR = 3600000;

describe('normalizeAnnotations', () => {
  test('keeps a note with a time and a search with an expression', () => {
    assert.deepEqual(normalizeAnnotations([
      { kind: 'note', time: 1700000000.6, label: ' Change ', color: '#8e24aa' },
      { kind: 'search', expression: ' tags == bad ', label: '', color: '#1e88e5' }
    ]), [
      { kind: 'note', time: 1700000000, label: 'Change', color: '#8e24aa' },
      { kind: 'search', expression: 'tags == bad', label: '', color: '#1e88e5' }
    ]);
  });

  test('drops the ones missing what they need, and anything not an object', () => {
    assert.deepEqual(normalizeAnnotations([{ kind: 'note' }, { kind: 'note', time: 'soon' }, { kind: 'search', expression: '  ' }, null, 'x', [1]]), []);
    assert.deepEqual(normalizeAnnotations('nope'), []);
    assert.deepEqual(normalizeAnnotations(undefined), []);
  });

  test('an unknown kind is a search, an unknown color one of the palette', () => {
    const [a] = normalizeAnnotations([{ kind: 'flag', expression: 'ip == 10.0.0.1', color: 'red;background:url(x)' }]);
    assert.equal(a.kind, 'search');
    assert.equal(a.color, ANNOTATION_COLORS[0]);
  });

  test('keeps at most three, labels and expressions cut to size', () => {
    const many = Array.from({ length: 5 }, (_, i) => ({ kind: 'search', expression: `port == ${i}`, label: 'x'.repeat(100) }));
    const out = normalizeAnnotations(many);
    assert.equal(out.length, MAX_ANNOTATIONS);
    assert.equal(out[0].label.length, 64);
    assert.equal(normalizeAnnotations([{ expression: 'a'.repeat(2000) }])[0].expression.length, 1024);
    // each gets its own color by position
    assert.deepEqual(out.map(a => a.color), ANNOTATION_COLORS.slice(0, 3));
  });
});

describe('annotationLabel and annotationSearches', () => {
  test('a search without a label is named by its expression', () => {
    assert.equal(annotationLabel({ kind: 'search', expression: 'tags == x', label: '' }), 'tags == x');
    assert.equal(annotationLabel({ kind: 'search', expression: 'tags == x', label: 'Bad' }), 'Bad');
    assert.equal(annotationLabel({ kind: 'note', time: 1, label: '' }), '');
    const list = [{ kind: 'note', time: 1 }, { kind: 'search', expression: 'a' }, { kind: 'search', expression: 'b' }];
    assert.deepEqual(annotationSearches(list).map(a => a.expression), ['a', 'b']);
  });
});

describe('annotationWidget', () => {
  test('ANDs the search into the widget expression, counting sessions unsplit', () => {
    const w = { id: 'w', viewMode: 'timeline', metricType: 'bytes', metricAgg: 'p95', splitField: 'tags', compare: 'day', expression: 'port == 80', view: 'v1' };
    const out = annotationWidget(w, { kind: 'search', expression: 'tags == bad' });
    assert.equal(out.expression, '(port == 80) && (tags == bad)');
    assert.equal(out.metricType, 'sessions');
    assert.equal(out.metricAgg, 'sum');
    assert.equal(out.splitField, '');
    assert.equal(out.compare, '');
    assert.equal(out.view, 'v1');
    assert.equal(annotationWidget({ expression: '' }, { expression: 'tags == bad' }).expression, 'tags == bad');
  });
});

describe('annotationSpans', () => {
  test('merges back to back buckets with sessions into one span', () => {
    const points = [[0, 0], [HOUR, 5], [2 * HOUR, 3], [3 * HOUR, 0], [4 * HOUR, 2]];
    assert.deepEqual(annotationSpans(points, HOUR), [
      { from: HOUR, to: 3 * HOUR, count: 8 },
      { from: 4 * HOUR, to: 5 * HOUR, count: 2 }
    ]);
  });

  test('sorts its points and ignores bad ones', () => {
    assert.deepEqual(annotationSpans([[2 * HOUR, 1], 'x', [HOUR, 1], [NaN, 4]], HOUR), [{ from: HOUR, to: 3 * HOUR, count: 2 }]);
    assert.deepEqual(annotationSpans(null, HOUR), []);
  });
});

describe('annotationMarks', () => {
  test('a note is a span of no width, a search its spans or its error', () => {
    const annotations = [
      { kind: 'search', expression: 'a', label: '', color: '#e53935' },
      { kind: 'note', time: 7200, label: 'Change', color: '#8e24aa' },
      { kind: 'search', expression: 'b', label: 'B', color: '#1e88e5' }
    ];
    const marks = annotationMarks(annotations, [{ points: [[0, 4]] }, { error: 'Bad query' }], HOUR);
    assert.deepEqual(marks, [
      { key: 'a0', kind: 'search', label: 'a', color: '#e53935', dashboard: false, spans: [{ from: 0, to: HOUR, count: 4 }], error: '' },
      { key: 'a1', kind: 'note', label: 'Change', color: '#8e24aa', dashboard: false, spans: [{ from: 7200000, to: 7200000, count: null }], error: '' },
      { key: 'a2', kind: 'search', label: 'B', color: '#1e88e5', dashboard: false, spans: [], error: 'Bad query' }
    ]);
    assert.deepEqual(annotationMarks(undefined, undefined, HOUR), []);
  });
});

describe('note times', () => {
  test('read and written in UTC for the gmt setting', () => {
    assert.equal(noteTimeText(1700000000, 'gmt'), '2023/11/14 22:13:20');
    assert.equal(parseNoteTime('2023/11/14 22:13:20', 'gmt'), 1700000000);
    assert.equal(parseNoteTime('2023-11-14 22:13', 'gmt'), 1699999980);
    assert.equal(parseNoteTime('2023-11-14T22:13:20', 'gmt'), 1700000000);
  });

  test('seconds since 1970 are taken as is, anything else is no time', () => {
    assert.equal(parseNoteTime(' 1700000000 ', 'local'), 1700000000);
    assert.equal(parseNoteTime('yesterday', 'gmt'), 0);
    assert.equal(parseNoteTime('2023/13/40 99:00', 'gmt'), 0);
    assert.equal(parseNoteTime('', 'gmt'), 0);
    assert.equal(noteTimeText(0, 'gmt'), '');
  });

  test('a local time round trips', () => {
    assert.equal(parseNoteTime(noteTimeText(1700000000, 'local'), 'local'), 1700000000);
  });
});

describe('dashboard annotations', () => {
  const note = { kind: 'note', time: 1700000000, label: 'Change', color: '#757575' };
  const search = { kind: 'search', expression: 'tags == bad', label: '', color: '#e53935' };

  test('a timeline draws the dashboard\'s then its own, up to the max of each', () => {
    const many = Array.from({ length: 5 }, (_, i) => ({ kind: 'search', expression: `port == ${i}` }));
    const all = timelineAnnotations(many, many);
    assert.equal(all.length, 2 * MAX_ANNOTATIONS);
    assert.deepEqual(all.map(a => !!a.dashboard), [true, true, true, false, false, false]);
    assert.deepEqual(timelineAnnotations(undefined, [note]), [note]);
    assert.deepEqual(timelineAnnotations([note], null), [{ ...note, dashboard: true }]);
  });

  test('the marks say which are the dashboard\'s', () => {
    const marks = annotationMarks(timelineAnnotations([search], [note]), [{ points: [[0, 2]] }], HOUR);
    assert.deepEqual(marks.map(m => [m.kind, m.dashboard]), [['search', true], ['note', false]]);
    assert.deepEqual(marks[0].spans, [{ from: 0, to: HOUR, count: 2 }]);
  });

  test('editor rows become annotations, or the first problem', () => {
    const parse = (text) => (text === 'now' ? 1700000000 : 0);
    assert.deepEqual(annotationsFromRows([
      { kind: 'note', time: 'now', expression: '', label: 'Change', color: '#757575' },
      { kind: 'search', time: '', expression: ' tags == bad ', label: '', color: '#e53935' }
    ], parse), { annotations: [note, search] });
    assert.deepEqual(annotationsFromRows([{ kind: 'note', time: 'later' }], parse),
      { error: 'sessions.summary.widget.annotationTimeInvalid', params: { time: 'later' } });
    assert.deepEqual(annotationsFromRows([{ kind: 'search', expression: '  ' }], parse),
      { error: 'sessions.summary.widget.annotationExpressionRequired', params: {} });
    assert.deepEqual(annotationsFromRows(undefined, parse), { annotations: [] });
  });

  test('annotations become editor rows', () => {
    assert.deepEqual(annotationRows([note, search], (sec) => `t${sec}`), [
      { kind: 'note', time: 't1700000000', expression: '', label: 'Change', color: '#757575' },
      { kind: 'search', time: '', expression: 'tags == bad', label: '', color: '#e53935' }
    ]);
  });
});
