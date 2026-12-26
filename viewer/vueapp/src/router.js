/*
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
*/
import { createRouter, createWebHistory } from 'vue-router';

import store from '@/store';
import { newQueryBatch } from '@common/queryTimes.js';
import { globalT } from '@common/i18nSetup.js';
import UserService from '@/components/users/UserService';
import { createRequireRole } from '@common/routeGuards.js';
import Stats from '@/components/stats/Stats.vue';
import EsAdmin from '@/components/stats/EsAdmin.vue';
import Banner from '@/components/banner/Banner.vue';
import ViewConfig from '@/components/viewconfig/ViewConfig.vue';
import Help from '@/components/help/Help.vue';
import Files from '@/components/files/Files.vue';
import Users from '@/components/users/Users.vue';
import Roles from '@/components/roles/Roles.vue';
import ArkimeHistory from '@/components/history/History.vue';
import Sessions from '@/components/sessions/Sessions.vue';
import Spiview from '@/components/spiview/Spiview.vue';
import Spigraph from '@/components/spigraph/Spigraph.vue';
import Settings from '@/components/settings/Settings.vue';
import Upload from '@/components/upload/Upload.vue';
import Hunt from '@/components/hunt/Hunt.vue';
import Detections from '@/components/detections/Detections.vue';
import Featherprint from '@/components/featherprint/Featherprint.vue';
import FeatherprintAdmin from '@/components/featherprint/FeatherprintAdmin.vue';
import { FEATHERPRINT_DETECTIONS } from '@/components/featherprint/featherprintUtils.js';
import Arkime404 from '@/components/utils/404.vue';
import Arkime from '@/components/arkime/Arkime.vue';

// These admin pages are hidden from the navbar when the user lacks the role;
// guard the routes too so they can't be reached by typing the url directly.
// On a hard load the user isn't fetched yet, so pull it first.
const requireRole = createRequireRole(UserService.getCurrent, () => store.state.user, 'Sessions');

async function requireFeatherprint () {
  let user = store.state.user;
  if (!user) {
    try { user = await UserService.getCurrent(); } catch { /* treated as no access */ }
  }
  if (!user || user.hideFeatherprint) { return { name: 'Sessions' }; }
}

// The element id a url hash names: '#' dropped, escapes undone (a malformed
// one is used as it is)
function hashId (hash) {
  try { return decodeURIComponent(hash.slice(1)); } catch { return hash.slice(1); }
}

const router = createRouter({
  // PATH is a global injected into index.ejs.html, by viewer.js
  // eslint-disable-next-line no-undef
  history: createWebHistory(PATH),
  scrollBehavior: function (to, from, savedPosition) {
    // Hashes double as tab permalinks (e.g. /settings#info) for Vuetify v-tabs
    // which don't render id-anchored DOM. Skip scrolling unless the hash
    // actually matches an element, so vue-router doesn't warn. The hash is
    // looked up as an id, not a selector: one that isn't a valid selector
    // (a dashboard note's #/dashboard/<id> link, say) would throw
    const target = to.hash ? document.getElementById(hashId(to.hash)) : null;
    if (target) {
      const yoffset = to.path === '/help' ? 50 : 150;

      return {
        el: target,
        top: yoffset,
        behavior: 'smooth'
      };
    }
  },
  routes: [
    {
      path: '/stats',
      name: 'Stats',
      meta: { title: 'navigation.stats' },
      component: Stats
    },
    {
      path: '/esadmin',
      name: 'EsAdmin',
      meta: { title: 'navigation.esadmin' },
      component: EsAdmin,
      beforeEnter: async () => await requireRole('dbAdmin')
    },
    {
      path: '/banner',
      name: 'Banner',
      meta: { title: 'navigation.banner' },
      component: Banner,
      beforeEnter: async () => await requireRole('arkimeAdmin')
    },
    {
      path: '/viewconfig',
      name: 'ViewConfig',
      meta: { title: 'navigation.viewConfig' },
      component: ViewConfig,
      // access is viewConfigMode as well as a role, so the server decides
      beforeEnter: async () => await requireRole(u => !!u?.canViewConfig)
    },
    {
      path: '/arkime',
      name: 'Arkime',
      meta: { title: 'navigation.arkime' },
      component: Arkime
    },
    {
      path: '/sessions',
      name: 'Sessions',
      meta: { title: 'navigation.sessions' },
      component: Sessions
    },
    {
      path: '/',
      component: Sessions,
      // a sync redirect can run before the user loads, so fetch it first
      beforeEnter: async (to) => {
        let user = store.state.user;
        if (!user) {
          try { user = await UserService.getCurrent(); } catch { /* use the default */ }
        }
        // Detections falls back to Sessions on its own when the user can't see it
        const pages = { arkime: '/arkime', detections: '/detections' };
        return { path: pages[user?.settings?.startPage] ?? '/sessions', query: to.query, hash: to.hash };
      }
    },
    {
      path: '/help',
      name: 'Help',
      meta: { title: 'common.help' },
      component: Help
    },
    {
      path: '/files',
      name: 'Files',
      meta: { title: 'navigation.files' },
      component: Files
    },
    {
      path: '/users',
      name: 'Users',
      meta: { title: 'navigation.users' },
      component: Users
    },
    {
      path: '/roles',
      name: 'Roles',
      meta: { title: 'navigation.roles' },
      component: Roles,
      // only role assigners see the nav item, so guard the url the same way
      beforeEnter: async () => await requireRole(u => !!u?.canAssignRoles)
    },
    {
      path: '/history',
      name: 'ArkimeHistory',
      meta: { title: 'navigation.history' },
      component: ArkimeHistory
    },
    {
      path: '/spiview',
      name: 'Spiview',
      meta: { title: 'navigation.spiview' },
      component: Spiview
    },
    {
      path: '/spigraph',
      name: 'Spigraph',
      meta: { title: 'navigation.spigraph' },
      component: Spigraph
    },
    {
      // Connections folded into Spigraph as a graph type; keep old
      // bookmarks/links working by redirecting (query params preserved).
      path: '/connections',
      redirect: to => ({
        path: '/spigraph',
        query: { ...to.query, spiGraphType: 'connections' }
      })
    },
    {
      path: '/settings',
      name: 'Settings',
      meta: { title: 'navigation.settings' },
      component: Settings
    },
    {
      path: '/upload',
      name: 'Upload',
      meta: { title: 'navigation.upload' },
      component: Upload,
      // the nav item is hidden when the user lacks canUpload; guard the
      // route too so /upload can't be reached by typing the url directly.
      // On a hard load the user isn't fetched yet, so pull it first.
      beforeEnter: async () => {
        let user = store.state.user;
        if (!user) {
          try { user = await UserService.getCurrent(); } catch { /* treated as no access */ }
        }
        if (!user?.canUpload) { return { name: 'Sessions' }; }
      }
    },
    {
      path: '/hunt',
      name: 'Hunt',
      meta: { title: 'navigation.hunt' },
      component: Hunt
    },
    {
      path: '/detections',
      name: 'Detections',
      component: Detections,
      beforeEnter: async () => {
        // eslint-disable-next-line no-undef
        if (DISABLE_DETECTIONS_UI) { return { name: 'Sessions' }; }
        let user = store.state.user;
        if (!user) {
          try { user = await UserService.getCurrent(); } catch { /* treated as no access */ }
        }
        if (!user || user.hideDetections) { return { name: 'Sessions' }; }
      }
    },
    {
      path: '/featherprintadmin',
      name: 'FeatherprintAdmin',
      meta: { title: 'navigation.featherprintadmin' },
      component: FeatherprintAdmin,
      beforeEnter: async () => await requireRole('arkimeAdmin')
    },
    {
      path: '/featherprint',
      name: 'Featherprint',
      meta: { title: 'navigation.featherprint' },
      component: Featherprint,
      redirect: { name: 'FeatherprintTracked' }
    },
    {
      path: '/featherprint/tracked',
      name: 'FeatherprintTracked',
      meta: { title: ['navigation.featherprint', 'featherprint.trackedIps'] },
      component: Featherprint,
      beforeEnter: requireFeatherprint
    },
    {
      path: '/featherprint/lookup',
      name: 'FeatherprintLookup',
      meta: { title: ['navigation.featherprint', 'featherprint.lookup'] },
      component: Featherprint,
      beforeEnter: requireFeatherprint
    },
    {
      // featherprint's alerts are detections now, old links land there
      path: '/featherprint/alerts',
      name: 'FeatherprintAlerts',
      redirect: { name: 'Detections', query: { detExpression: FEATHERPRINT_DETECTIONS } }
    },
    {
      path: '/:pathMatch(.*)*', // see: https://router.vuejs.org/guide/migration/#removed-star-or-catch-all-routes
      name: 'Not Found',
      meta: { title: 'errors.notFound' },
      component: Arkime404
    }
  ]
});

router.afterEach((to, from) => {
  if (to.path !== from.path) { newQueryBatch(); }
});

router.beforeEach((to, from) => {
  // always use the expression in the url query parameter if the navigation
  // was initiated from anything not in the arkime UI (browser forward/back btns)
  // Skip for Arkime page which has independent state
  if (to.name !== 'Arkime' && !to.params.nav && store.state.expression !== to.query.expression) {
    store.commit('setExpression', to.query.expression);
  }

  setTitle(to);
});

/**
 * Set the browser tab title for a route. The page name is the route's
 * meta.title locale key(s) in the page's language, else the route name.
 * @param {Object} to - The route to title the tab for
 */
export function setTitle (to) {
  const names = [].concat(to.meta?.title || []).map(key => globalT(key));
  const page = names.length ? names.join(' - ') : (to.name || 'Arkime - ');
  const view = to.query.view ? ` - ${to.query.view}` : '';
  const expression = to.query.expression ? ` - ${to.query.expression}` : '';

  // eslint-disable-next-line no-undef
  document.title = TITLE_CONFIG.replace(/_page_/g, page)
    .replace(/( *_-expression|_expression)_/g, expression)
    .replace(/( *_-view|_view)_/g, view);
}

export default router;
