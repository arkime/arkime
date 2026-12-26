<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <div v-if="compatibleBrowser">
    <app-banner v-if="user" />
    <arkime-navbar />
    <router-view v-if="user" />
    <div class="float-right small app-info-error">
      <arkime-toast
        class="me-1"
        type="danger"
        :duration="1000000"
        :done="messageDone"
        :message="appInfoMissing" />
    </div>
    <keyboard-shortcuts
      shortcuts-class="arkime-shortcuts"
      @shift-hold-change="shiftHoldChange">
      <template #content>
        <code>'Q'</code> - {{ $t('utils.keysQuery') }}
        <br>
        <code>'T'</code> - {{ $t('utils.keysTime') }}
        <br>
        <code>'S'</code> - {{ $t('utils.keysSessions') }}
        <br>
        <code>'A'</code> - {{ $t('utils.keysArkime') }}
        <br>
        <code>'V'</code> - {{ $t('utils.keysSpiview') }}
        <br>
        <code>'G'</code> - {{ $t('utils.keysSpigraph') }}
        <br>
        <code>'C'</code> - {{ $t('utils.keysConnections') }}
        <br>
        <code>'H'</code> - {{ $t('utils.keysHelp') }}
        <br>
        <code>'U'</code> - {{ $t('utils.keysHunt') }}
        <br>
        <code>'I'</code> - {{ $t('utils.keysStats') }}
        <br>
        <code>'shift + enter'</code> - {{ $t('utils.keysSearch') }}
        <br>
        <code>'esc'</code> - {{ $t('utils.keysEsc') }}
        <br>
        <code>'?'</code> - {{ $t('utils.keysDialog') }}
      </template>
    </keyboard-shortcuts>
    <arkime-footer
      :store="$store"
      :template-components="footerComponents" />
    <arkime-help-notes v-if="user" />
  </div>
  <div v-else>
    <arkime-upgrade-browser />
  </div>
</template>

<script>
import ConfigService from './components/utils/ConfigService.js';
import ArkimeToast from './components/utils/Toast.vue';
import ArkimeNavbar from './components/utils/Navbar.vue';
import AppBanner from '@common/AppBanner.vue';
import ArkimeFooter from '@common/Footer.vue';
import QueryTimes from '@common/QueryTimes.vue';
import ArkimeHelpNotes from './components/utils/HelpNotes.vue';
import ArkimeUpgradeBrowser from './components/utils/UpgradeBrowser.vue';
import KeyboardShortcuts from '@common/KeyboardShortcuts.vue';
import UserService from './components/users/UserService.js';
import FieldService from './components/search/FieldService.js';
import {
  pickStoredTheme,
  VUETIFY_THEME_KEY,
  VUETIFY_CUSTOM_THEME_KEY
} from '@common/themes/customTheme.js';
import { registerVuetifyTheme } from '@common/themes/registerVuetifyTheme.js';

export default {
  name: 'App',
  components: {
    ArkimeToast,
    ArkimeNavbar,
    AppBanner,
    ArkimeFooter,
    KeyboardShortcuts,
    ArkimeHelpNotes,
    ArkimeUpgradeBrowser
  },
  data: function () {
    return {
      appInfoMissing: '',
      compatibleBrowser: true
    };
  },
  computed: {
    // what the footer template's _responseTime_ (<query-times>) renders with
    footerComponents () {
      return { QueryTimes };
    },
    shiftKeyHold: {
      get: function () {
        return this.$store.state.shiftKeyHold;
      },
      set: function (newValue) {
        this.$store.commit('setShiftKeyHold', newValue);
      }
    },
    user: {
      get: function () {
        return this.$store.state.user;
      },
      set: function (newValue) {
        this.$store.commit('setUser', newValue);
      }
    }
  },
  watch: {
    // the fields' names and help follow the page's language
    '$i18n.locale': function () {
      this.localizeFields();
    }
  },
  mounted: function () {
    this.compatibleBrowser = (typeof Object.__defineSetter__ === 'function') &&
      !!String.prototype.includes;

    if (!this.compatibleBrowser) {
      console.log('Incompatible browser, please upgrade!');
      return;
    }

    // get the information for the entire app
    // the rest of the app should compute from $store.state
    ConfigService.getAppInfo(this.applyFieldI18n, this.$i18n.locale).then((response) => {
      this.applySavedTheme(response.user.settings);
    }).catch((error) => {
      // display appwide error that floats at the bottom right of the screen on top of everything
      this.appInfoMissing = this.$t('utils.appInfoMissing');
      this.user = { settings: { timezone: 'local' } };
      this.setTheme();
    });

    // watch for keyup/down events for the entire app
    // the rest of the app should compute necessary values with:
    // $store.state.shiftKeyHold, focusSearch, and focusTimeRange
    window.addEventListener('keyup', (e) => {
      const activeElement = document.activeElement;
      const inputs = ['input', 'select', 'textarea'];

      if (e.key === 'Escape') { // esc
        activeElement.blur(); // remove focus from all inputs
        return;
      }

      // quit if the user is in an input or not holding the shift key
      if (!this.shiftKeyHold || (activeElement && inputs.indexOf(activeElement.tagName.toLowerCase()) !== -1)) {
        return;
      }

      // Only convert to lowercase if the key is a single character (letter)
      const key = e.key.length === 1 ? e.key.toLowerCase() : e.key;
      switch (key) {
      case 'q': // q
        // focus on search expression input
        this.$store.commit('setFocusSearch', true);
        break;
      case 't': // t
        // open the time range picker
        this.$store.commit('setFocusTimeRange', true);
        break;
      case 's': // s
        // open sessions page if not on sessions page
        if (this.$route.name !== 'Sessions') {
          this.routeTo('/sessions');
        }
        break;
      case 'a': // a
        // open arkime page if not on arkime page
        if (this.$route.name !== 'Arkime') {
          this.routeTo('/arkime');
        }
        break;
      case 'v': // v
        // open spiview page if not on spiview page
        if (this.$route.name !== 'Spiview') {
          this.routeTo('/spiview');
        }
        break;
      case 'g': // g
        // open spigraph page if not on spigraph page
        if (this.$route.name !== 'Spigraph') {
          this.routeTo('/spigraph');
        }
        break;
      case 'c': // c
        // open the connections graph (a Spigraph view) if not already there
        if (this.$route.name !== 'Spigraph' || this.$route.query.spiGraphType !== 'connections') {
          this.$router.push({
            path: '/spigraph',
            query: {
              ...this.$route.query,
              spiGraphType: 'connections',
              expression: this.$store.state.expression
            },
            hash: this.$route.hash
          });
        }
        break;
      case 'h': // h
        // open help page if not on help page
        if (this.$route.name !== 'Help') {
          this.routeTo('/help');
        }
        break;
      case 'i': // i
        // open stats page if not on stats page (and the user can see it)
        if (this.$route.name !== 'Stats' && !this.$store.state.user?.hideStats) {
          this.routeTo('/stats');
        }
        break;
      case 'u': // u
        // open hunt page if not on hunt page
        if (this.$route.name !== 'Hunt') {
          this.routeTo('/hunt');
        }
        break;
      case 'Enter': // enter
        // trigger search/refresh
        this.$store.commit('setIssueSearch', true);
        break;
      }
    });
  },
  methods: {
    /* the fields' names and help in the page's language, from the parsers',
     * plugins' and WISE's *.i18n.json files (fieldI18n.js) */
    async localizeFields () {
      const locale = this.$i18n.locale;
      let bundle = {};
      try {
        bundle = await ConfigService.getFieldI18n(locale);
      } catch (err) {
        console.log('ERROR - fetching field names', err);
      }
      // the language changed again while this one was fetched
      if (locale !== this.$i18n.locale) { return; }
      this.applyFieldI18n(bundle, locale);
    },
    applyFieldI18n (bundle, locale) {
      this.$store.commit('localizeFields', {
        bundle,
        locale,
        builtins: FieldService.builtinFields(),
        t: (key, params) => this.$t(`fields.${key}`, params)
      });
    },
    shiftHoldChange (val) {
      this.shiftKeyHold = val;
    },
    routeTo: function (url) {
      this.$router.push({
        path: url,
        query: {
          ...this.$route.query,
          expression: this.$store.state.expression
        },
        hash: this.$route.hash
      });
    },
    /* Activate the user's saved theme via Vuetify.
     *
     * v7+ persists the theme under `settings.vuetifyTheme` /
     * `settings.vuetifyCustomTheme` so the legacy keys
     * (`settings.theme` / `settings.customTheme`) remain untouched and
     * usable by older arkime versions if the same user logs into both.
     *
     * Read order (pickStoredTheme):
     *   1. vuetifyTheme / vuetifyCustomTheme           -- authoritative
     *   2. legacy theme / customTheme (one-shot import) -- promoted into
     *      the v7 keys on this load so subsequent loads skip the import
     *   3. fallback to OS prefers-color-scheme           -- setTheme()
     */
    applySavedTheme (settings) {
      const { themeId, customTheme, fromLegacy } = pickStoredTheme(settings);

      const registerCustom = (themeObj) => {
        registerVuetifyTheme(this.$vuetify, 'custom1', {
          dark: !!themeObj.dark,
          colors: { ...themeObj.colors }
        });
      };

      // Register a stored custom theme (regardless of which theme is
      // active) so the user can switch to it via the picker.
      if (customTheme && customTheme.colors) {
        registerCustom(customTheme);
      }

      // If we imported from the legacy keys, persist into the new keys
      // so subsequent loads short-circuit at step 1 above. We never
      // mutate the legacy keys -- old arkime still reads them.
      if (fromLegacy) {
        if (themeId) settings[VUETIFY_THEME_KEY] = themeId;
        if (customTheme) settings[VUETIFY_CUSTOM_THEME_KEY] = customTheme;
        UserService.saveSettings(settings).catch(() => { /* idempotent on retry */ });
      }

      if (!themeId) {
        this.setTheme();
        return;
      }
      const themesRecord = this.$vuetify.theme.themes.value || this.$vuetify.theme.themes;
      if (themesRecord && themesRecord[themeId]) {
        this.$vuetify.theme.change(themeId);
      } else {
        this.setTheme();
      }
    },
    // OS-color-scheme fallback when the user has no saved theme.
    setTheme () {
      if (window.matchMedia) {
        const darkMode = window.matchMedia('(prefers-color-scheme: dark)').matches;
        this.$vuetify.theme.change(darkMode ? 'arkime-dark' : 'arkime-light');
      }
    },
    /* remove the message when user is done with it or duration ends */
    messageDone: function () {
      this.appInfoMissing = '';
    }
  }
};
</script>

<style>
/* styles for bottom footer */
html {
  position: relative;
  min-height: 100%;
}
:root {
  --arkime-footer-height: 25px;
}
#app {
  padding-bottom: var(--arkime-footer-height);
}

/* global font, colors, and vars */
body {
  color: rgb(var(--v-theme-foreground));
  background-color: rgb(var(--v-theme-background));
}

/* text */
.text-theme-accent    { color: rgb(var(--v-theme-foreground-accent)); }
.text-theme-primary   { color: rgb(var(--v-theme-primary)); }
.text-theme-secondary { color: rgb(var(--v-theme-secondary)); }
.text-theme-tertiary  { color: rgb(var(--v-theme-tertiary)); }
.text-theme-quaternary{ color: rgb(var(--v-theme-quaternary)); }
.text-muted-more      { color: rgb(var(--v-theme-neutral)); }
.text-theme-white     { color: rgb(var(--v-theme-white)); }
.text-theme-button    { color: rgb(var(--v-theme-button-fg)); }

.text-theme-gray-hover:hover {
  color: rgb(var(--v-theme-neutral));
}

/* toolbar chrome row on PageLayout pages: a normal flow row inside the
   page shell */
.page-toolbar {
  background-color: rgb(var(--v-theme-quaternary-lightest));
  box-shadow: 0 0 16px -2px black;
}

/* page sub-navbar band: the page-specific control row below the search
   toolbar. Every page's band is the same 44px height with its content
   vertically centered, so the chrome doesn't jump between tabs. The band
   owns its own flex/height/padding — pages must not add vertical padding
   or margins to it (they'd push the content off center). It grows past
   44px only when the controls genuinely wrap to a second row. */
.page-shell .page-subnav {
  display: flex;
  flex-wrap: wrap;
  align-items: center;
  min-height: 44px;
  /* exactly fills the band around a 32px control, so a single row lands at
     44px and a wrapped one keeps the same breathing room top and bottom */
  padding-block: 6px;
}
/* v-row bands carry Vuetify's negative gutter margin, which paints them 4px
   above the chrome (clipped under the navbar) and 4px past its bottom, and
   the cols' block padding inflates the row. Strip both so a v-row band lands
   on exactly the same box as a plain-div one. */
.page-shell .page-subnav.v-row {
  margin-block: 0;
}
.page-shell .page-subnav.v-row > .v-col {
  padding-block: 0;
}
/* …except when the band is the page's FIRST chrome row — sitting directly
   under the navbar with no search toolbar above it. Those match the taller
   48px band <arkime-search> and .sub-navbar use, so the row under the navbar
   is the same height on every tab. */
.page-shell .page-subnav.page-subnav--primary {
  min-height: 48px;
  padding-block: 8px;
}
/* …or when the row's own controls are already 44px tall (e.g. size="large"
   buttons on Arkime/Spiview) -- they already fill the band exactly, so the
   breathing room meant for 32px controls would only push the band taller. */
.page-shell .page-subnav.page-subnav--tall {
  padding-block: 0;
}

/* page tab strip: a chrome row of pill tabs below the search toolbar, in its
   own tinted band. Lives outside the collapsible so the tabs stay visible when
   the toolbar is collapsed. Same quaternary-lightest tint as the sub-navbars. */
.page-tab-bar {
  display: flex;
  align-items: center;
  min-height: 44px;
  padding: 0 12px;
  background-color: rgb(var(--v-theme-quaternary-lightest));
  /* the tab bar is the last chrome row on the pages that have one, and its
     opaque background hides .page-toolbar's drop shadow -- carry the shadow
     here too so the chrome casts onto the content like it does elsewhere.
     Downward-only (like .sub-navbar) so it doesn't dark-line the band above,
     and it replaces the hairline border this band used to draw. */
  box-shadow: 0 8px 16px -8px black;
}
/* v-btn-toggle at density="compact" has a baked-in height (~24px) that clips
   taller children -- let it size to the pills and centre them, so the strip
   sits in the middle of the band like every other row of controls. */
.page-tab-strip {
  background-color: transparent !important;
  border: 0 !important;
  gap: 2px;
  height: auto !important;
  align-items: center !important;
  overflow: visible !important;
}
/* Strip the button-group chrome (no shared border) so the tabs read as a nav
   strip rather than a segmented control. Inactive tabs are plain text; the
   active tab gets a soft tonal-primary pill. */
.page-tab-strip .v-btn {
  text-transform: none !important;
  letter-spacing: 0 !important;
  font-size: 0.9rem !important;
  font-weight: 500 !important;
  padding: 0 14px !important;
  height: 34px !important;
  min-width: 0 !important;
  border-radius: 17px !important;
  border: 0 !important;
  color: rgb(var(--v-theme-foreground)) !important;
  opacity: 0.78;
}
.page-tab-strip .v-btn:hover {
  background-color: rgb(var(--v-theme-background)) !important;
  opacity: 1;
}
.page-tab-strip .v-btn--active {
  background-color: rgb(var(--v-theme-primary)) !important;
  color: rgb(var(--v-theme-button-fg)) !important;
  opacity: 1;
  font-weight: 700 !important;
  box-shadow: 0 1px 3px rgba(0, 0, 0, 0.18);
}
.page-tab-strip .v-btn--active:hover {
  background-color: rgb(var(--v-theme-primary)) !important;
  filter: brightness(1.08);
}
.page-tab-strip .v-btn .v-icon {
  font-size: 15px;
  margin-inline-end: 6px;
}
/* the icon+label content sits a hair high relative to its own baseline inside
   the pill -- independent of how the pill itself is centered in the band */
.page-tab-strip .v-btn .v-btn__content {
  transform: translateY(-1px);
}
/* +/- collapse indicator for section headers: mark the header `.collapsed`
   when shut and give it a `.when-opened` (mdi-minus) / `.when-closed`
   (mdi-plus) icon pair. Used by spiview categories and the featherprint
   history card. */
.collapsed > .when-opened,
:not(.collapsed) > .when-closed {
  display: none;
}

/* Opt-in card surface, matching cont3xt's Cont3xtCard. In dark themes
   surface-card is the same value as Vuetify's `surface`, so the border does the
   work of separating the card from the page — elevation alone barely reads. */
.arkime-card {
  background-color: rgb(var(--v-theme-surface-card));
  border: 1px solid rgb(var(--v-theme-surface-card-border));
}

/* optional separator between tab groups */
.page-tab-strip .page-tab-divider {
  align-self: center;
  width: 1px;
  height: 20px;
  margin: 0 8px;
  background-color: rgb(var(--v-theme-neutral-light));
}

/* themed buttons */
.btn-clear-input {
  color: rgb(var(--v-theme-foreground)) !important;
  background-color: rgb(var(--v-theme-background)) !important;
  border-color: rgb(var(--v-theme-neutral)) !important;
}

/* see top level common.css info area for usage */
.info-area { color: rgb(var(--v-theme-neutral-dark)); }
.info-area > div { background-color: rgb(var(--v-theme-neutral-light)); }

/* description list styles */
dl.dl-horizontal dt {
  float: left;
  width: 190px;
  overflow: hidden;
  clear: left;
  text-align: right;
  text-overflow: ellipsis;
  white-space: nowrap;
  margin-bottom: 0;
}
dl.dl-horizontal dd {
  margin-left: 205px;
  margin-bottom: 0;
}
dl.dl-horizontal.dl-horizontal-wide dt {
  width: 400px;
}
dl.dl-horizontal.dl-horizontal-wide dd {
  margin-left: 410px;
  margin-bottom: 0;
}

/* keyboard shortcut info styling */
.arkime-shortcuts {
  top: 160px;
  z-index: 9;
  position: fixed;
  border-radius: 0 4px 4px 0;
  border: 1px solid rgb(var(--v-theme-neutral));
  border-left: none;
  background: rgb(var(--v-theme-background));
  -webkit-box-shadow: 0 0 16px -2px black;
     -moz-box-shadow: 0 0 16px -2px black;
          box-shadow: 0 0 16px -2px black;
}

/* make the shortcut letter the same size/position as the icon */
.query-shortcut {
  color: rgb(var(--v-theme-tertiary-lighter));
  font-size: 14px;
  width: 20px;
}
.time-shortcut {
  color: rgb(var(--v-theme-tertiary-lighter));
  font-size: 14px;
  width: 20px;
}
/* enter icon for search/refresh button to be displayed on shift hold */
.refresh-btn { width: 66px; }
.enter-icon > .fa-long-arrow-left {
  position: relative;
  top: 2px;
}
.enter-icon > .enter-arm {
  display: inline-block;
  height: 9px;
  width: 3px;
  background-color: rgb(var(--v-theme-white));
  position: relative;
  top: -2px;
  right: 3px;
}

/* custom venn-diagram composed icon: two overlapping circle outlines */
.arkime-venn {
  position: relative;
  display: inline-block;
  vertical-align: middle;
  width: 1.6em;
  height: 1em;
}
.arkime-venn .v-icon {
  position: absolute;
  top: -2px;
  font-size: 1.2em !important;
}
.arkime-venn .v-icon:first-child { left: 0; }
.arkime-venn .v-icon:last-child  { right: 0; }

/* info page (404 & upgrade) */
.arkime-info {
  margin-top: 20px;
}

.arkime-info .center-area > img {
  z-index: 99;
}

.arkime-info .center-area {
  display: flex;
  align-items: center;
  justify-content: center;
  text-align: center;
  flex-direction: column;
  min-height: 75vh;
}

.arkime-info .well {
  margin-top: -6px;
  min-width: 25%;
  box-shadow: 4px 4px 10px 0 rgba(0,0,0,0.5);
}

.arkime-info .well > h1 {
  margin-top: 0;
  color: rgb(var(--v-theme-primary));
}

/* column resize grips */
.grip {
  width: 8px;
  top: -2px;
  right: -4px;
  bottom: -2px;
  cursor: col-resize;
  position: absolute;
  z-index: 9;
}

/* application information error */
.app-info-error {
  right: 10px;
  bottom: 15px;
  z-index: 999;
  position: fixed;
}

</style>
