<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <span>
    <nav class="arkime-navbar d-flex align-center pe-2">

      <router-link
        :to="{ path: helpLink.href, query: helpLink.query, name: 'Help', hash: helpLink.hash }"
        class="arkime-navbar-brand me-2">
        <img
          alt="hoot"
          :src="userLogo"
          class="arkime-logo"
          v-if="!shiftKeyHold">
        <div
          v-else
          class="arkime-logo mt-1 ms-3 text-shortcut"><strong>H</strong></div>
        <v-tooltip activator="parent">{{ $t('navigation.tooltipHelpTip') }}</v-tooltip>
      </router-link>

      <div class="arkime-nav-list d-flex align-center">
        <template
          v-for="item of menuOrder"
          :key="item">
          <v-btn
            v-if="user && menu[item] && menu[item].hasPermission && menu[item].hasRole"
            :to="{ path: menu[item].link, query: menu[item].query, name: menu[item].name }"
            :active="menu[item].isActive"
            :variant="menu[item].isActive ? 'flat' : 'text'"
            :style="menu[item].isActive ? activePillStyle : null"
            size="small"
            class="arkime-nav-btn">
            <v-badge
              v-if="item === 'detections' && detectionsDot"
              :color="detectionsDotColor"
              :label="$t('navigation.detectionsDotTip', { severity: detectionsDotLabel })"
              dot
              floating>
              {{ menu[item].title }}
            </v-badge>
            <template v-else>
              {{ menu[item].title }}
            </template>
            <v-tooltip
              v-if="item === 'detections' && detectionsDot"
              activator="parent">
              {{ $t('navigation.detectionsDotTip', { severity: detectionsDotLabel }) }}
            </v-tooltip>
          </v-btn>
        </template>
      </div>

      <v-spacer />

      <div class="arkime-navbar-actions d-flex align-center">
        <Version :timezone="timezone" />

        <v-btn
          :to="{ path: helpLink.href, query: helpLink.query, name: 'Help' }"
          variant="text"
          icon
          size="small"
          density="comfortable"
          class="ms-2">
          <v-icon
            icon="mdi-help-circle"
            class="help-link text-theme-button text-theme-gray-hover" />
          <v-tooltip activator="parent">{{ $t('navigation.helpTip') }}</v-tooltip>
        </v-btn>

        <v-btn
          v-if="isAToolBarPage"
          variant="text"
          icon
          size="small"
          density="comfortable"
          class="ms-2 toggle-chevrons text-theme-button text-theme-gray-hover"
          @click="toggleToolBars">
          <v-icon :icon="showToolBars ? 'mdi-chevron-up-circle' : 'mdi-chevron-down-circle'" />
          <v-tooltip activator="parent">{{ $t('navigation.toggleTopStuffTip') }}</v-tooltip>
        </v-btn>

        <!-- the database health (i) doubles as the System menu's icon -->
        <e-s-health class="ms-2" />

        <NavMenu
          v-if="systemItems.length || adminItems.length"
          :items="systemItems"
          :more-items="adminItems"
          :more-label="$t('navigation.admin')"
          :label="$t('navigation.system')"
          :active-pill-style="activePillStyle"
          additional-classes="ms-1" />

        <NavMenu
          :items="accountItems"
          :label="$t('navigation.account')"
          icon-only
          eager
          icon="mdi-account-circle"
          :active-pill-style="activePillStyle">
          <v-divider
            v-if="accountItems.length"
            class="my-1" />
          <LanguageSwitcher in-menu />
          <Logout />
        </NavMenu>
      </div>
    </nav>

    <div class="navbarOffset" />
  </span>
</template>

<script>
import qs from 'qs';
import { mapMutations } from 'vuex';

import ESHealth from './ESHealth.vue';
import NavMenu from '@common/NavMenu.vue';
import Logout from '@common/Logout.vue';
import Version from '@common/Version.vue';
import LanguageSwitcher from '@common/LanguageSwitcher.vue';
import { SEVERITY_COLORS, newestDetection, dotSeverity } from '../detections/detectionsDot.js';
import DetectionsService from '../detections/DetectionsService.js';
import UserService from '../users/UserService.js';

let latestTimer;

export default {
  name: 'ArkimeNavbar',
  components: {
    Logout,
    Version,
    ESHealth,
    NavMenu,
    LanguageSwitcher
  },
  data: function () {
    return {
      menuOrder: ['arkime', 'sessions', 'spiview', 'spigraph', 'hunt', 'detections', 'featherprint'],
      systemOrder: ['files', 'stats', 'upload'],
      accountOrder: ['settings', 'history'],
      adminOrder: ['users', 'roles', 'banner', 'esadmin', 'featherprintadmin', 'viewconfig'],
      // active-pill colors -- use Arkime CSS vars so the pill flips
      // between themes (white-on-dark in light theme, dark-on-light in
      // dark theme) without us picking specific colors per theme.
      activePillStyle: {
        backgroundColor: 'rgb(var(--v-theme-button-fg))',
        color: 'rgb(var(--v-theme-foreground))'
      },
      // the newest detection when the user last went to the Detections page, a user state with a copy in the browser
      detectionsSeen: null,
      detectionsSeenLoaded: false,
      detectionsSeenLoading: false,
      detectionsSeenPending: false,
      detectionsSeenState: undefined,
      detectionsLatest: undefined
    };
  },
  watch: {
    detectionsSeenKey: {
      immediate: true,
      handler () {
        this.detectionsSeenLoaded = false;
        this.loadDetectionsSeen();
        this.loadDetectionsSeenState();
      }
    },
    detectionsDotWanted: {
      immediate: true,
      handler (wanted) {
        clearInterval(latestTimer);
        latestTimer = undefined;
        if (!wanted) { this.detectionsLatest = undefined; return; }
        this.getDetectionsLatest();
        latestTimer = setInterval(this.getDetectionsLatest, 60000);
      }
    },
    onDetectionsPage: {
      immediate: true,
      handler (on) {
        if (on) {
          this.detectionsSeenPending = true;
          this.syncDetectionsSeen();
        }
      }
    },
    detectionsLatest () {
      this.syncDetectionsSeen();
    }
  },
  mounted () {
    window.addEventListener('storage', this.onStorage);
  },
  beforeUnmount () {
    window.removeEventListener('storage', this.onStorage);
    clearInterval(latestTimer);
  },
  computed: {
    userLogo: function () {
      if (this.user && this.user.settings.logo) {
        return this.user.settings.logo;
      }
      return 'assets/Arkime_Logo_Mark_White.png';
    },
    menu: function () {
      const menu = {
        arkime: { title: this.$t('navigation.arkime'), link: 'arkime', hotkey: ['Arkime'], name: 'Arkime' },
        sessions: { title: this.$t('navigation.sessions'), link: 'sessions', hotkey: ['Sessions'], name: 'Sessions' },
        spiview: { title: this.$t('navigation.spiview'), link: 'spiview', hotkey: ['SPI ', 'View'], name: 'Spiview' },
        spigraph: { title: this.$t('navigation.spigraph'), link: 'spigraph', hotkey: ['SPI ', 'Graph'], name: 'Spigraph' },
        files: { title: this.$t('navigation.files'), link: 'files', permission: 'hideFiles', reverse: true, name: 'Files' },
        stats: { title: this.$t('navigation.stats'), link: 'stats', permission: 'hideStats', reverse: true, name: 'Stats' },
        history: { title: this.$t('navigation.history'), link: 'history', name: 'ArkimeHistory', icon: 'mdi-history' },
        upload: { title: this.$t('navigation.upload'), link: 'upload', permission: 'canUpload', name: 'Upload' },
        settings: { title: this.$t('navigation.settings'), link: 'settings', name: 'Settings', icon: 'mdi-cog' },
        users: { title: this.$t('navigation.users'), link: 'users', role: 'usersAdmin', name: 'Users' },
        roles: { title: this.$t('navigation.roles'), link: 'roles', permission: 'canAssignRoles', name: 'Roles' },
        banner: { title: this.$t('navigation.banner'), link: 'banner', role: 'arkimeAdmin', name: 'Banner' },
        esadmin: { title: this.$t('navigation.esadmin'), link: 'esadmin', role: 'dbAdmin', name: 'EsAdmin' },
        featherprintadmin: { title: this.$t('navigation.featherprintadmin'), link: 'featherprintadmin', role: 'arkimeAdmin', name: 'FeatherprintAdmin' },
        hunt: { title: this.$t('navigation.hunt'), link: 'hunt', permission: 'packetSearch', hotkey: ['H', 'unt'], name: 'Hunt' },
        detections: { title: this.$t('navigation.detections'), link: 'detections', permission: 'hideDetections', reverse: true, name: 'Detections' },
        featherprint: { title: this.$t('navigation.featherprint'), link: 'featherprint', permission: 'hideFeatherprint', reverse: true, name: 'Featherprint' },
        viewconfig: { title: this.$t('navigation.viewConfig'), link: 'viewconfig', userFlag: 'canViewConfig', name: 'ViewConfig' }
      };

      if (!this.$constants.HASES) { delete menu.esadmin; }
      if (this.$constants.DISABLE_DETECTIONS_UI) { delete menu.detections; }

      // preserve url query parameters
      for (const m in menu) {
        const item = menu[m];

        item.href = `${item.link}?${qs.stringify(this.$route.query)}`;
        // make sure the stored expression is part of the query
        item.query = {
          ...this.$route.query,
          expression: this.$store.state.expression
        };

        // update the start/stop time if they have not been updated
        if ((this.$store.state.time.startTime !== this.$route.query.startTime ||
          this.$store.state.time.stopTime !== this.$route.query.stopTime) &&
          this.$store.state.timeRange === '0') {
          item.query.startTime = this.$store.state.time.startTime;
          item.query.stopTime = this.$store.state.time.stopTime;
          item.query.date = undefined;
        }

        // determine if user can view menu item
        // this can't be done with the has-permission directive because
        // a sibling of this component might update the user (Users.vue)
        if (this.user) {
          item.hasPermission = !item.permission ||
            (this.user[item.permission] !== undefined && this.user[item.permission] && !item.reverse) ||
            (this.user[item.permission] === undefined || (!this.user[item.permission] && item.reverse));
          // the Hunt page also has the periodic queries
          if (item.link === 'hunt' && !item.hasPermission) {
            item.hasPermission = !this.user.disableCron && !this.$constants.MULTIVIEWER;
          }
          item.hasRole = (!item.role || this.user.roles?.includes(item.role)) &&
            (!item.userFlag || !!this.user[item.userFlag]);
        }

        item.isActive = this.$route.path === `/${item.link}` ||
          this.$route.path.startsWith(`/${item.link}/`);
      }

      return menu;
    },
    adminItems: function () {
      return this.menuItems(this.adminOrder);
    },
    systemItems: function () {
      return this.menuItems(this.systemOrder);
    },
    accountItems: function () {
      return this.menuItems(this.accountOrder);
    },
    helpLink: function () {
      const helpLink = {
        href: 'help',
        query: {
          ...this.$route.query,
          expression: this.$store.state.expression
        }
      };
      if (this.activePage) {
        helpLink.hash = `#${this.activePage}`;
      }
      return helpLink;
    },
    activePage: function () {
      let activeLink;
      const chosenPath = this.$route.path.split('/')[1];
      for (const page in this.menu) {
        const link = this.menu[page].link;
        if (link === chosenPath) {
          activeLink = chosenPath;
          break;
        }
      }
      // Help page is not in menu options
      if (chosenPath === 'help') {
        activeLink = chosenPath;
      }
      return activeLink;
    },
    isAToolBarPage: function () {
      if (!this.activePage) { return false; }
      // pages without a collapsible toolbar, where the toggle would do nothing
      return ['settings', 'upload', 'help', 'users', 'roles', 'banner', 'viewconfig'].every(item => item !== this.activePage);
    },
    user: function () {
      return this.$store.state.user;
    },
    showToolBars: function () {
      return this.$store.state.showToolBars;
    },
    shiftKeyHold: function () {
      return this.$store.state.shiftKeyHold;
    },
    timezone: function () {
      return this.$store.state?.user?.settings?.timezone || 'gmt';
    },
    detectionsSeenKey: function () {
      return this.user?.userId && this.detectionsSeenState ? `arkime-detections-seen-${this.user.userId}-${this.detectionsSeenState}` : undefined;
    },
    onDetectionsPage: function () {
      return this.$route.path === '/detections' || this.$route.path.startsWith('/detections/');
    },
    detectionsDotWanted: function () {
      return !!this.menu.detections?.hasPermission && this.user?.settings?.detectionsDot !== 'off';
    },
    detectionsDot: function () {
      if (this.onDetectionsPage || this.detectionsSeen === null || !this.detectionsDotWanted) { return 0; }
      return dotSeverity(this.detectionsLatest, this.detectionsSeen, this.user?.settings?.detectionsDot);
    },
    detectionsDotColor: function () {
      return SEVERITY_COLORS[this.detectionsDot];
    },
    detectionsDotLabel: function () {
      const sev = ['High', 'Medium', 'Low', 'Info'][this.detectionsDot - 1];
      return sev ? this.$t(`detections.severity${sev}`) : '';
    }
  },
  methods: {
    // the visible items of a dropdown, in order
    menuItems: function (order) {
      if (!this.user) { return []; }
      return order
        .map(item => this.menu[item])
        .filter(item => item && item.hasPermission && item.hasRole);
    },
    getDetectionsLatest: async function () {
      try {
        const { latest, seenState } = await DetectionsService.getLatest();
        this.detectionsSeenState = seenState;
        this.detectionsLatest = latest;
        if (!this.detectionsSeenLoaded) { this.loadDetectionsSeenState(); }
      } catch {
        // the dot just stays as it was
      }
    },
    loadDetectionsSeen: function () {
      const seen = this.detectionsSeenKey ? parseInt(localStorage.getItem(this.detectionsSeenKey), 10) : NaN;
      this.detectionsSeen = isNaN(seen) ? null : seen;
    },
    // the browser copy shows the dot at once, the user state follows the user to other browsers
    loadDetectionsSeenState: async function () {
      const key = this.detectionsSeenKey;
      if (!key || this.detectionsSeenLoading) { return; }
      this.detectionsSeenLoading = true;
      let seen;
      try {
        seen = (await UserService.getState(encodeURIComponent(this.detectionsSeenState)))?.seen;
      } catch {
        // nothing is saved until it can be read, the next poll tries again
        return;
      } finally {
        this.detectionsSeenLoading = false;
      }
      if (key !== this.detectionsSeenKey) { return; }
      if (Number.isFinite(seen) && seen > (this.detectionsSeen ?? -1)) {
        this.detectionsSeen = seen;
        localStorage.setItem(key, String(seen));
      }
      this.detectionsSeenLoaded = true;
      this.syncDetectionsSeen();
    },
    // another tab went to the Detections page
    onStorage: function (e) {
      if (e.key === this.detectionsSeenKey) { this.loadDetectionsSeen(); }
    },
    // A new browser starts from the detections there are now, and going to the page sees them all
    syncDetectionsSeen: function () {
      if (!this.detectionsSeenLoaded || !this.detectionsLatest) { return; }
      if (this.detectionsSeen !== null && !this.detectionsSeenPending) { return; }
      this.detectionsSeenPending = false;
      const newest = newestDetection(this.detectionsLatest);
      if (this.detectionsSeen !== null && newest <= this.detectionsSeen) { return; }
      this.detectionsSeen = newest;
      localStorage.setItem(this.detectionsSeenKey, String(newest));
      UserService.saveState({ seen: newest }, encodeURIComponent(this.detectionsSeenState)).catch(() => {});
    },
    isActive: function (link) {
      return link === this.$route.path.split('/')[1];
    },
    ...mapMutations([
      'toggleToolBars'
    ])
  }
};
</script>

<style scoped>
/* navbar shell + utility classes live in common/vueapp/arkime-navbar.css
   so every app (viewer/cont3xt/parliament/wise) stays in lockstep on
   look. Only viewer-specific helpers below. */
.toggle-chevrons {
  cursor: pointer;
}
.help-link {
  margin-left: 0;
}
</style>
