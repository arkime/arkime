/*
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0

System dashboards: the ones Arkime ships and the ones an admin added to a
dashboardsDir directory (*.dashboard.json files), read from the viewer. They
are read only and listed beside the user's saved dashboards by the dashboards
dropdown and the navigation widget. A system dashboard's id is
system-<file name>, which the Arkime tab opens from ?dashboard=<id> like a
saved dashboard's. A file's i18n block translates what it shows into the
page's language (dashboardI18n.js): the list is kept as read, each caller
gets it in its language.
*/
import { fetchWrapper } from '@common/fetchWrapper.js';
import { localizeDashboard } from './dashboardI18n';

const SYSTEM_PREFIX = 'system-';

/** True for a system dashboard's id. */
export const isSystemId = (id) => typeof id === 'string' && id.startsWith(SYSTEM_PREFIX);

/** The dashboard the Arkime tab opens for a user who hasn't picked a default. */
export const FALLBACK_DEFAULT_ID = `${SYSTEM_PREFIX}overview`;

/**
 * The default dashboard id a user picked, '' when they haven't.
 * @param {object} settings - the user's settings
 * @returns {string}
 */
export const pickedDefaultId = (settings) => {
  const id = settings?.defaultDashboardId;
  return typeof id === 'string' && id ? id : '';
};

/**
 * A user's default dashboard id: the one they picked, else the Overview
 * system dashboard (the Arkime tab keeps a layout of the user's own that was
 * never saved as a dashboard ahead of it, and falls back to the user's own
 * state when the Overview isn't there either).
 * @param {object} settings - the user's settings
 * @returns {string}
 */
export const defaultDashboardId = (settings) => pickedDefaultId(settings) || FALLBACK_DEFAULT_ID;

/**
 * True when the Arkime tab shows the user's own layout rather than their
 * default dashboard: no default picked, and a per-user state with widgets
 * that is no copy of a saved or system dashboard (no dashboardId). The tab
 * and the add to dashboard dialog decide with this, so they agree.
 * @param {object} settings - the user's settings
 * @param {object} state - the per-user summary state, as saved
 * @returns {boolean}
 */
export const showsOwnLayout = (settings, state) => !pickedDefaultId(settings) &&
  !!state && !state.dashboardId && Array.isArray(state.widgets) && state.widgets.length > 0;

/**
 * The system dashboards a menu lists and the ones it leaves out: a dashboard
 * with no sessions in the page's search is left out, unless it is one to
 * keep, such as the user's default or the one open.
 * @param {object[]} list - the system dashboards
 * @param {Set<string>} noData - the ids of the ones with no data
 * @param {string[]} [keepIds] - dashboards listed even with no data
 * @returns {{ shown: object[], hidden: object[] }}
 */
export const splitEmptyDashboards = (list, noData, keepIds = []) => {
  const keep = new Set(keepIds.filter(Boolean));
  const shown = [];
  const hidden = [];
  for (const d of list) { (noData?.has(d.id) && !keep.has(d.id) ? hidden : shown).push(d); }
  return { shown, hidden };
};

/**
 * The search the page's menus check the dashboards against, as the session
 * APIs take it: the time range, the typed expression and the view, but not
 * the open dashboard's own filter or control picks (on the HTTP dashboard
 * nearly every other one would have no data).
 * @param {object} store - the vuex store
 * @param {object} route - the current route
 * @returns {object} { date: -1 } or { startTime, stopTime }, and the bounding,
 *   expression and view when set
 */
export const pageSearchParams = (store, route) => {
  const params = parseInt(store.state.timeRange, 10) === -1
    ? { date: -1 }
    : { startTime: store.state.time.startTime, stopTime: store.state.time.stopTime };
  for (const key of ['bounding', 'expression', 'view']) {
    if (route?.query?.[key]) { params[key] = route.query[key]; }
  }
  return params;
};

// the last no data check, shared by the menus: { key, at, promise }
let noDataCheck = null;
const NO_DATA_TTL_MS = 60 * 1000;

/**
 * The ids of the system dashboards with no sessions in a search. The menus
 * ask for the same search together, so a check is shared, and kept a minute;
 * a failed one hides nothing.
 * @param {object} params - the search, from pageSearchParams
 * @returns {Promise<Set<string>>}
 */
export function loadNoDataDashboards (params) {
  const key = JSON.stringify(params);
  if (noDataCheck?.key !== key || Date.now() - noDataCheck.at > NO_DATA_TTL_MS) {
    noDataCheck = {
      key,
      at: Date.now(),
      promise: fetchWrapper({ url: 'api/dashboards/system/nodata', params, background: true })
        .then(response => new Set(Array.isArray(response?.data) ? response.data : []))
        .catch(() => new Set())
    };
  }
  return noDataCheck.promise;
}

let cached = null;
let pending = null;

/**
 * The system dashboards, each { id, name, description, data, i18n, system:
 * true }, in the language given (as read when none is). The list is fetched
 * once and kept; refresh re-reads it (the dropdown does, so a file added on
 * the viewer shows up the next time the menu opens).
 * @param {object} [opts] - { refresh: boolean, locale: string }
 * @returns {Promise<object[]>}
 */
export async function loadSystemDashboards ({ refresh = false, locale = '' } = {}) {
  if (!cached || refresh) {
    if (!pending) {
      pending = fetchWrapper({ url: 'api/dashboards/system' })
        .then((response) => {
          cached = Array.isArray(response?.data) ? response.data : [];
          return cached;
        })
        .finally(() => { pending = null; });
    }
    await pending;
  }
  return locale ? cached.map(d => localizeDashboard(d, locale)) : cached;
}

/** The system dashboard with this id in the language given, or undefined. */
export async function systemDashboard (id, locale = '') {
  if (!isSystemId(id)) { return undefined; }
  const list = await loadSystemDashboards();
  const found = list.find(d => d.id === id);
  return found && locale ? localizeDashboard(found, locale) : found;
}
