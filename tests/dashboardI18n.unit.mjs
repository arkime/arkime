/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests for a system dashboard's translations
(viewer/vueapp/src/components/summary/dashboardI18n.js). Run with
`npm run test:unit`.
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';

const { dashboardStrings, localizeDashboard } = await import('../viewer/vueapp/src/components/summary/dashboardI18n.js');

const dash = {
  id: 'system-x',
  name: 'Hosts',
  description: 'The hosts',
  i18n: {
    de: { Hosts: 'Hosts DE', 'The hosts': 'Die Hosts', Analysis: 'Analyse', 'Services (${host})': 'Dienste (${host})', Note: 'Notiz', Bad: 'Schlecht', Mark: 'Marke' },
    pt: { Hosts: 'Hosts PT' }
  },
  data: {
    folder: 'Analysis',
    annotations: [{ kind: 'search', expression: 'x', label: 'Mark', color: '#e53935' }],
    widgets: [
      { id: 'w0', viewMode: 'navigation' },
      { id: 'w1', viewMode: 'table', field: 'ip.src', title: 'Services (${host})', expression: 'ip.src == ${host}' },
      { id: 'w2', viewMode: 'markdown', title: '', text: 'Note' },
      { id: 'w3', viewMode: 'timeline', title: 'Untranslated', annotations: [{ kind: 'search', expression: 'y', label: 'Bad', color: '#8e24aa' }] }
    ]
  }
};

describe('dashboardStrings', () => {
  test('the language, else its base language, else none', () => {
    assert.equal(dashboardStrings(dash.i18n, 'de').Hosts, 'Hosts DE');
    assert.equal(dashboardStrings(dash.i18n, 'pt-BR').Hosts, 'Hosts PT');
    assert.equal(dashboardStrings(dash.i18n, 'fr'), undefined);
    assert.equal(dashboardStrings(undefined, 'de'), undefined);
    assert.equal(dashboardStrings(dash.i18n, ''), undefined);
  });

  test('ignores a block that is not an object and inherited keys', () => {
    assert.equal(dashboardStrings({ de: 'nope' }, 'de'), undefined);
    assert.equal(dashboardStrings({}, 'constructor'), undefined);
  });
});

describe('localizeDashboard', () => {
  test('translates what it shows and keeps the rest', () => {
    const out = localizeDashboard(dash, 'de');
    assert.equal(out.name, 'Hosts DE');
    assert.equal(out.description, 'Die Hosts');
    assert.equal(out.data.folder, 'Analyse');
    assert.equal(out.data.annotations[0].label, 'Marke');
    assert.equal(out.data.widgets[1].title, 'Dienste (${host})');
    assert.equal(out.data.widgets[1].expression, 'ip.src == ${host}', 'an expression is never translated');
    assert.equal(out.data.widgets[2].text, 'Notiz');
    assert.equal(out.data.widgets[2].title, '', 'an empty title stays empty');
    assert.equal(out.data.widgets[3].title, 'Untranslated', 'a string without a translation stays English');
    assert.equal(out.data.widgets[3].annotations[0].label, 'Schlecht');
    assert.equal('title' in out.data.widgets[0], false, 'a widget without a title gets none');
  });

  test('leaves the dashboard it was given as it is', () => {
    const before = JSON.stringify(dash);
    localizeDashboard(dash, 'de');
    assert.equal(JSON.stringify(dash), before);
  });

  test('a language it has no translations for returns it unchanged', () => {
    assert.equal(localizeDashboard(dash, 'fr'), dash);
    assert.equal(localizeDashboard(dash, 'en'), dash);
    const plain = { name: 'x', data: { widgets: [] } };
    assert.equal(localizeDashboard(plain, 'de'), plain);
  });
});
