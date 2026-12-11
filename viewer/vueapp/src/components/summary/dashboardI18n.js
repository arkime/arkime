/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

A system dashboard's translations: a *.dashboard.json file (a shipped one or
one an admin dropped in a dashboardsDir) can carry, beside its name and data,
an i18n block of { language: { "English string": "translation" } }. What the
dashboard shows (its name, description, folder, widget titles, markdown text
and annotation labels) stays English in the file and is looked up there for
the page's language; a string with no translation stays English. Dashboards
saved from the page aren't translated. Pure JS: no Vue.
*/

/**
 * The translations of a dashboard's i18n block for a language: the
 * language's own (pt-BR), else its base language's (pt), else none.
 * @param {object} i18n - the dashboard's i18n block
 * @param {string} locale - the page's language
 * @returns {object|undefined} { "English string": "translation" }
 */
export function dashboardStrings (i18n, locale) {
  if (!i18n || typeof i18n !== 'object' || typeof locale !== 'string' || !locale) { return undefined; }
  const pick = (lang) => (Object.hasOwn(i18n, lang) && i18n[lang] && typeof i18n[lang] === 'object') ? i18n[lang] : undefined;
  return pick(locale) || pick(locale.split('-')[0]);
}

/**
 * A system dashboard ({ name, description, data, i18n }) with what it shows
 * in the page's language: a copy, the dashboard itself is left as it is. One
 * without translations for the language comes back unchanged.
 * @param {object} dashboard - a system dashboard list entry
 * @param {string} locale - the page's language
 * @returns {object}
 */
export function localizeDashboard (dashboard, locale) {
  const strings = dashboardStrings(dashboard?.i18n, locale);
  if (!strings) { return dashboard; }
  const tr = (s) => ((typeof s === 'string' && s && typeof strings[s] === 'string') ? strings[s] : s);
  const labels = (list) => list.map(a => (a && typeof a === 'object' ? { ...a, label: tr(a.label) } : a));
  const widget = (w) => {
    if (!w || typeof w !== 'object') { return w; }
    const out = { ...w };
    if (w.title !== undefined) { out.title = tr(w.title); }
    if (w.text !== undefined) { out.text = tr(w.text); }
    if (Array.isArray(w.annotations)) { out.annotations = labels(w.annotations); }
    return out;
  };
  const data = { ...(dashboard.data && typeof dashboard.data === 'object' ? dashboard.data : {}) };
  if (data.folder !== undefined) { data.folder = tr(data.folder); }
  if (Array.isArray(data.annotations)) { data.annotations = labels(data.annotations); }
  if (Array.isArray(data.widgets)) { data.widgets = data.widgets.map(widget); }
  return { ...dashboard, name: tr(dashboard.name), description: tr(dashboard.description), data };
}
