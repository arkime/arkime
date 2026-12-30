<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <div
    :ref="session.id"
    :id="`${session.id}-detail`"
    :class="['session-detail-wrapper', `card-columns-${numCols}`, 'mb-2']">
    <!-- detail error -->
    <h5
      v-if="error"
      class="text-danger mt-3 mb-3 ms-2">
      <v-icon
        icon="mdi-alert"
        class="me-2" />
      {{ error }}
    </h5> <!-- /detail error -->

    <!-- tabs: Details / Packets / tshark. Tab bar always renders; individual
         tabs hide based on user perms (hidePackets, user.hidePcap) and
         tshark availability so an admin user without pcap still sees just
         the Details tab cleanly. -->
    <v-tabs
      v-model="activeTab"
      density="compact"
      color="primary"
      class="session-detail-tabs mt-1">
      <v-tab
        value="details"
        @click="rememberTab('details')">
        <v-icon
          icon="mdi-information-outline"
          size="small"
          class="me-1" />
        {{ $t('settings.general.tab-details') }}
      </v-tab>
      <v-tab
        v-if="!hidePackets && !user.hidePcap"
        value="packets"
        @click="rememberTab('packets')">
        <v-icon
          icon="mdi-package-variant-closed"
          size="small"
          class="me-1" />
        {{ $t('settings.general.tab-packets') }}
        <v-tooltip
          v-if="actions?.packets != null"
          location="bottom"
          :text="$t('sessions.detail.tabPacketsTip', { count: actions.packets.toLocaleString() }, actions.packets)">
          <template #activator="{ props: tipProps }">
            <span
              v-bind="tipProps"
              class="ms-2 small text-medium-emphasis">({{ actions.packets.toLocaleString() }})</span>
          </template>
        </v-tooltip>
      </v-tab>
      <v-tab
        v-if="hasTshark && !hidePackets && !user.hidePcap"
        value="tshark"
        @click="rememberTab('tshark')">
        <v-icon
          icon="mdi-magnify-scan"
          size="small"
          class="me-1" />
        {{ $t('settings.general.tab-shark') }}
        <v-tooltip
          v-if="tsharkPackets.length"
          location="bottom"
          :text="$t('sessions.detail.tabSharkTip', { count: tsharkPackets.length.toLocaleString() }, tsharkPackets.length)">
          <template #activator="{ props: tipProps }">
            <span
              v-bind="tipProps"
              class="ms-2 small text-medium-emphasis">({{ tsharkPackets.length.toLocaleString() }})</span>
          </template>
        </v-tooltip>
      </v-tab>
    </v-tabs>

    <!-- single toolbar shared across tabs: session actions + the active
         tab's own controls, so everything lives in one bar -->
    <div
      v-if="actions || activeTab !== 'details'"
      class="arkime-pcap-toolbar session-options me-1 ms-1 mt-2 mb-2">
      <session-actions
        v-if="actions"
        :actions="actions"
        :show-menus="activeTab === 'details'"
        @open-form="openForm"
        @notify="actionFormDone($event, false, false)">
        <content-find
          v-if="activeTab === 'details'"
          class="find-centered"
          mode="text"
          :initial-query="detailFindQuery"
          :placeholder="$t('sessions.detail.findPlaceholderDetails')"
          :match-count="detailFind.matchCount.value"
          :current-index="detailFind.currentIndex.value"
          :capped="detailFind.capped.value"
          :error="detailFind.error.value"
          @search="onDetailFind"
          @next="detailFind.next"
          @prev="detailFind.prev" />
      </session-actions>

      <!-- packets controls: the packet count first, like Shark's -->
      <fieldset
        v-if="activeTab === 'packets'"
        class="toolbar-fieldset"
        :disabled="hidePackets || loadingPackets || renderingPackets">
        <packet-options
          v-bind="packetOptionsProps"
          v-on="packetOptionsHandlers" />
      </fieldset>
      <div
        v-if="activeTab === 'packets'"
        class="tb-spacer" />
      <content-find
        v-if="activeTab === 'packets'"
        mode="bytes"
        :initial-query="packetFindQuery"
        :placeholder="$t('sessions.detail.findPlaceholderPackets')"
        :match-count="packetFind.matchCount.value"
        :current-index="packetFind.currentIndex.value"
        :capped="packetFind.capped.value"
        :error="packetFindError"
        @search="onPacketFind"
        @next="packetFind.next"
        @prev="packetFind.prev" />

      <!-- tshark controls -->
      <template v-else-if="activeTab === 'tshark' && hasTshark">
        <div class="tb-group">
          <v-menu location="bottom start">
            <template #activator="{ props: activatorProps }">
              <v-btn
                v-bind="activatorProps"
                variant="text"
                class="packet-options-select-btn">
                {{ $t('common.packetCount', tsharkLength) }}
                <v-icon
                  icon="mdi-menu-down"
                  class="ms-1" />
              </v-btn>
            </template>
            <v-list density="compact">
              <v-list-item
                v-for="n in PACKET_COUNTS"
                :key="n"
                :active="tsharkLength === n"
                @click="tsharkLength = n">
                {{ $t('common.packetCount', n) }}
              </v-list-item>
            </v-list>
          </v-menu>
        </div>

        <div
          v-if="tsharkLoading"
          class="tb-group">
          <span class="d-inline-flex align-center small text-medium-emphasis">
            <v-icon
              icon="mdi-loading"
              class="mdi-spin me-1" /> {{ $t('sessions.detail.sharkRunning') }}
          </span>
          <v-btn
            color="warning"
            variant="text"
            @click="cancelTshark">
            <v-icon
              icon="mdi-cancel"
              class="me-1" />
            {{ $t('common.cancel') }}
          </v-btn>
        </div>

        <div class="tb-spacer" />
        <content-find
          v-if="tsharkPackets.length"
          ref="tsharkFindRef"
          mode="text"
          :initial-query="tsharkFilter"
          :placeholder="$t('sessions.detail.findPlaceholderTshark')"
          :match-count="tsharkFind.matchCount.value"
          :current-index="tsharkFind.currentIndex.value"
          :capped="tsharkFind.capped.value"
          :error="tsharkFind.error.value"
          @search="onTsharkFind"
          @next="tsharkFind.next"
          @prev="tsharkFind.prev" />

        <div
          v-if="tsharkPackets.length"
          class="tb-group">
          <v-btn
            variant="text"
            :title="$t('sessions.detail.sharkExpandTip')"
            @click="tsharkExpandAll(true)">
            <v-icon
              icon="mdi-unfold-more-horizontal"
              class="me-1" />
            {{ $t('sessions.detail.sharkExpand') }}
          </v-btn>
          <v-btn
            variant="text"
            :title="$t('sessions.detail.sharkCollapseTip')"
            @click="tsharkExpandAll(false)">
            <v-icon
              icon="mdi-unfold-less-horizontal"
              class="me-1" />
            {{ $t('sessions.detail.sharkCollapse') }}
          </v-btn>
        </div>
      </template>
    </div>

    <!-- action forms + toast (opened from the bar or the inline +tag) -->
    <div
      v-if="actionMessage"
      class="mb-2 ms-1 me-1">
      <arkime-toast
        :message="actionMessage"
        :type="actionMessageType"
        :done="messageDone" />
    </div>
    <div
      v-if="actionForm"
      class="mb-2 ms-1 me-5">
      <arkime-tag-sessions
        v-if="actionForm === 'add:tags'"
        :sessions="actionSessions"
        :add="true"
        :single="true"
        @done="actionFormDone" />
      <arkime-tag-sessions
        v-else-if="actionForm === 'remove:tags'"
        :sessions="actionSessions"
        :add="false"
        :single="true"
        @done="actionFormDone" />
      <arkime-export-pcap
        v-else-if="actionForm === 'export:pcap'"
        :sessions="actionSessions"
        :format="actionFormat"
        @done="actionFormDone" />
      <arkime-remove-data
        v-else-if="actionForm === 'remove:data'"
        :sessions="actionSessions"
        :single="true"
        @done="actionFormDone" />
      <arkime-send-sessions
        v-else-if="actionForm === 'send:session'"
        :sessions="actionSessions"
        :cluster="actionCluster"
        @done="actionFormDone" />
    </div>

    <!-- details tab content -->
    <div
      v-show="activeTab === 'details'"
      ref="detailContainerRef">
      <SessionDetailDataComponent
        :key="componentKey"
        @add-tags="openForm({ type: 'add:tags' })"
        @toggle-col-vis="toggleColVis"
        @toggle-info-vis="toggleInfoVis" />
    </div>

    <!-- packets / tshark area -->
    <div
      v-show="!hidePackets && !user.hidePcap"
      class="session-detail-pcap-area">
      <!-- packets tab content (toolbar lives in the shared bar above) -->
      <div v-show="activeTab === 'packets'">
        <!-- packets loading -->
        <div
          v-if="loadingPackets"
          class="mt-4 mb-4 ms-2 me-2 large">
          <v-icon
            icon="mdi-loading"
            class="mdi-spin" />&nbsp;
          {{ $t('sessions.detail.loadingSessionPackets') }}&nbsp;
          <v-btn
            color="warning"
            variant="flat"
            size="x-small"
            density="comfortable"
            @click="cancelPacketLoad">
            <v-icon
              icon="mdi-cancel"
              class="me-1" />
            {{ $t('common.cancel') }}
          </v-btn>
        </div>

        <!-- packets rendering -->
        <div
          v-if="renderingPackets"
          class="mt-4 mb-4 ms-2 me-2 large">
          <v-icon
            icon="mdi-loading"
            class="mdi-spin" />&nbsp;
          {{ $t('sessions.detail.renderingSessionPackets') }}&nbsp;
        </div>

        <!-- packets error -->
        <div
          v-if="!error && errorPackets"
          class="mt-4 mb-4 ms-2 me-2 large">
          <span class="text-danger">
            <v-icon icon="mdi-alert" />&nbsp;
            {{ errorPackets }}&nbsp;
          </span>
          <v-btn
            color="success"
            variant="flat"
            size="x-small"
            density="comfortable"
            @click="getPackets">
            <v-icon
              icon="mdi-refresh"
              class="me-1" />
            {{ $t('common.retry') }}
          </v-btn>
        </div>

        <!-- packets -->
        <div
          v-if="!loadingPackets && !errorPackets"
          class="inner packet-container me-1 ms-1"
          v-html="packetHtml"
          ref="packetContainerRef"
          :class="{'show-ts':params.ts,'hide-src':!params.showSrc,'hide-dst':!params.showDst}" />

        <!-- packet options (bottom) -->
        <fieldset
          class="arkime-pcap-toolbar me-1 ms-1 mt-2"
          :disabled="hidePackets || loadingPackets || renderingPackets">
          <packet-options
            v-bind="packetOptionsProps"
            v-on="packetOptionsHandlers" />
        </fieldset>
      </div> <!-- /packets tab -->

      <!-- tshark tab content -->
      <div
        v-if="hasTshark"
        v-show="activeTab === 'tshark'"
        class="tshark-section me-1 ms-1 mt-3">
        <!-- tshark toolbar lives in the shared bar above -->

        <!-- protocol histogram, with the pane layout picker riding along on
             the right; the layout choice is remembered per browser -->
        <div
          v-if="tsharkPackets.length"
          class="d-flex flex-wrap align-center gap-1 mb-2 tshark-histogram">
          <v-chip
            v-for="[proto, count] in tsharkProtoCounts"
            :key="proto"
            size="x-small"
            variant="flat"
            label
            :style="packetProtoStyle(proto)"
            @click="tsharkFindRef?.setQuery((tsharkFilter === proto) ? '' : proto)">
            {{ proto }}&nbsp;×{{ count }}
          </v-chip>

          <v-menu location="bottom end">
            <template #activator="{ props: activatorProps }">
              <v-btn
                v-bind="activatorProps"
                class="ms-auto shark-layout-btn"
                variant="text"
                size="x-small"
                density="comfortable"
                :title="$t('sessions.detail.sharkLayoutTip')">
                <svg
                  class="shark-layout-icon me-1"
                  viewBox="0 0 24 24"
                  aria-hidden="true">
                  <rect
                    v-for="(r, i) in sharkLayouts[sharkLayout].panes"
                    :key="i"
                    :x="r[0]"
                    :y="r[1]"
                    :width="r[2]"
                    :height="r[3]"
                    :opacity="i === 0 ? 1 : 0.45"
                    rx="1.5"
                    fill="currentColor" />
                </svg>
                {{ $t('sessions.detail.sharkLayout') }}
                <v-icon
                  icon="mdi-menu-down"
                  class="ms-1" />
              </v-btn>
            </template>
            <v-list density="compact">
              <v-list-item
                v-for="(def, key) in sharkLayouts"
                :key="key"
                :active="sharkLayout === key"
                @click="setSharkLayout(key)">
                <template #prepend>
                  <svg
                    class="shark-layout-icon"
                    viewBox="0 0 24 24"
                    aria-hidden="true">
                    <rect
                      v-for="(r, i) in def.panes"
                      :key="i"
                      :x="r[0]"
                      :y="r[1]"
                      :width="r[2]"
                      :height="r[3]"
                      :opacity="i === 0 ? 1 : 0.45"
                      rx="1.5"
                      fill="currentColor" />
                  </svg>
                </template>
                <v-list-item-title class="ms-2">
                  {{ $t(def.labelKey) }}
                </v-list-item-title>
              </v-list-item>
            </v-list>
          </v-menu>
        </div>

        <v-alert
          v-if="tsharkError"
          type="error"
          variant="tonal"
          density="compact"
          class="mb-2">
          {{ tsharkError }}
        </v-alert>

        <!-- empty state (auto-run watcher fires on tab activation, so this
             only shows in the rare race where the watcher hasn't kicked off
             a fetch yet, or if the session simply has no tshark output) -->
        <div
          v-if="!tsharkLoading && tsharkLoaded && !tsharkError && !tsharkPackets.length"
          class="text-medium-emphasis text-center my-6">
          <v-icon
            icon="mdi-magnify-scan"
            size="x-large"
            class="d-block mx-auto mb-2" />
          {{ $t('sessions.detail.sharkNoOutput') }}
        </div>

        <!-- three panes -- packet list, dissection fields, raw bytes -- laid
             out by the user's saved layout choice -->
        <div
          v-if="tsharkPackets.length"
          ref="tsharkOutputRef">
          <shark-panes
            :layout="sharkLayout"
            :sizes="sharkSizes"
            :height="sharkHeight"
            @update:sizes="onSharkSizes"
            @update:height="onSharkHeight">
            <!-- packet list -->
            <template #list>
              <div
                ref="sharkListRef"
                class="shark-list"
                tabindex="0"
                @keydown="onSharkListKeydown">
                <div class="shark-list-row shark-list-head">
                  <span
                    v-for="col in sharkColumns"
                    :key="col.key"
                    :class="[`c-${col.key}`, 'shark-list-th']"
                    :title="$t('sessions.detail.sharkSortBy', { column: $t(col.labelKey) })"
                    @click="setTsharkSort(col.key)">
                    {{ $t(col.labelKey) }}
                    <v-icon
                      v-if="tsharkSort.key === col.key"
                      :icon="tsharkSort.dir === 1 ? 'mdi-menu-up' : 'mdi-menu-down'"
                      size="x-small" />
                  </span>
                </div>
                <div
                  v-for="entry in sortedTsharkPackets"
                  :key="entry.origIdx"
                  class="shark-list-row"
                  :class="{ 'shark-list-row--selected': tsharkSelectedIdx === entry.origIdx }"
                  :style="packetProtoStyle(entry.cols.proto)"
                  @click="setTsharkSelected(entry.origIdx)">
                  <span
                    v-for="col in sharkColumns"
                    :key="col.key"
                    :class="`c-${col.key}`">{{ cellText(entry, col.key) }}</span>
                </div>
                <div
                  v-if="!sortedTsharkPackets.length"
                  class="text-medium-emphasis small p-2">
                  {{ $t('sessions.detail.sharkNoMatch', { filter: tsharkFilter }) }}
                </div>
              </div>
            </template>

            <!-- dissection tree -->
            <template #fields>
              <div
                ref="sharkTreeRef"
                class="tshark-tree-pane"
                tabindex="0"
                @keydown="onSharkTreeKeydown">
                <div
                  v-if="tsharkSelectedPacket"
                  class="tshark-tree-header"
                  :style="packetProtoStyle(packetTopProto(tsharkSelectedPacket))">
                  <strong>{{ $t('sessions.detail.sharkPacketNum', { num: tsharkSelectedIdx + 1 }) }}</strong>
                  <span
                    v-if="packetTopProto(tsharkSelectedPacket)"
                    class="tshark-proto-badge ms-2">{{ packetTopProto(tsharkSelectedPacket) }}</span>
                  <span class="ms-2 small">{{ packetSummary(tsharkSelectedPacket) }}</span>
                </div>
                <ul
                  v-if="tsharkSelectedPacket"
                  class="tshark-tree">
                  <tshark-node
                    v-for="(layer, li) in tsharkSelectedPacket.layers"
                    :key="li"
                    :node="layer"
                    :expand-signal="tsharkExpandSignal" />
                </ul>
              </div>
            </template>

            <!-- raw bytes -->
            <template #bytes>
              <shark-bytes
                :hex="tsharkSelectedPacket?.bytes || ''"
                :highlight="sharkByteHighlight"
                :frame-length="tsharkSelectedFrameLength"
                @select-offset="onSharkByteClick" />
            </template>
          </shark-panes>
        </div>
      </div> <!-- /tshark tab -->
    </div>
  </div>
</template>

<script setup>
// external imports
import { ref, reactive, defineAsyncComponent, computed, onMounted, nextTick, onUnmounted, inject, provide, watch } from 'vue';
// internal imports
import store from '@/store';
import { timezoneDateString, escapeHtml } from '@common/vueFilters.js';
import PacketOptions from './PacketOptions.vue';
import SessionActions from './SessionActions.vue';
import SessionsService from './SessionsService';
import sessionDetailData from './sessionDetailData.js';
import TsharkNode from './TsharkNode.vue';
import SharkPanes from './SharkPanes.vue';
import SharkBytes from './SharkBytes.vue';
import {
  SHARK_LAYOUTS, loadSharkLayout, saveSharkLayout,
  loadSharkSizes, saveSharkSizes, loadSharkHeight, saveSharkHeight
} from './sharkLayouts.js';
import { PACKET_COUNTS, defaultPacketCount, rememberPacketCount } from './packetCount.js';
import ArkimeTagSessions from './Tags.vue';
import ArkimeRemoveData from './Remove.vue';
import ArkimeSendSessions from './Send.vue';
import ArkimeExportPcap from './ExportPcap.vue';
import ArkimeToast from '../utils/Toast.vue';
import ContentFind from '@common/ContentFind.vue';
import { resolveMessage } from '@common/resolveI18nMessage';
import { useContentFind } from '@common/composables/useContentFind.js';
// asynchronous component defined above with html injected by createDetailDataComponent
let SessionDetailDataComponent = null;

import { useI18n } from 'vue-i18n';
const { t } = useI18n();

const defaultUserSettings = {
  sessionDetailTab: 'details',
  detailFormat: 'last',
  numPackets: 'last',
  showTimestamps: 'last'
};

// emits
const emit = defineEmits(['toggleColVis', 'toggleInfoVis']);

// variables
const error = ref('');
const componentKey = ref(0);
const numCols = computed(() => {
  return store.state.sessionDetailCols || '';
});
const user = computed(() => {
  return store.state.user;
});
const packetContainerRef = ref(null);
const renderingPackets = ref(false);
const packetHtml = ref('');
const actions = ref(null);
// action forms (add/remove tags, export pcap, remove data, send) opened
// from the SessionActions bar or the inline "+ add tag" in the detail data
const actionForm = ref('');
const actionCluster = ref(undefined);
const actionFormat = ref('pcap');
const actionMessage = ref('');
const actionMessageType = ref('');
const actionSessions = computed(() => [{ id: props.session.id }]);
const hidePackets = ref(false);
const errorPackets = ref('');
const loadingPackets = ref(false);
const packetPromise = ref();
const decodings = ref({});
const constants = inject('constants', {});
const hasTshark = computed(() => !!constants.HASTSHARK);
const tsharkLoading = ref(false);
const tsharkLoaded = ref(false);
const tsharkError = ref('');
const tsharkPackets = ref([]);
// same default as the Packets tab: the numPackets setting or the last used count
const tsharkLength = ref(defaultPacketCount(user.value?.settings));
let tsharkRunId = 0;
const tsharkPromise = ref();

// Turn any thrown value or error-shaped response into a display string, never
// an object (which renders as "[object Object]"), preferring a server-provided
// i18n key or text message.
const toErrorText = (e, fallback) => {
  const msg = resolveMessage(e, t);
  if (msg) { return msg; }
  if (typeof e === 'string' && e) { return e; }
  return fallback || t('sessions.detail.loadingErr');
};

// The packets endpoint returns rendered HTML; a proxy/auth failure can instead
// return a JSON error, either parsed to an object or left as a string
// (sometimes with a 200 status). Detect that so we show the message rather than
// v-html'ing "[object Object]" or raw JSON.
const packetErrorResponse = (response) => {
  if (response && typeof response === 'object') {
    return toErrorText(response, t('sessions.detail.loadingErr'));
  }
  if (typeof response === 'string') {
    const s = response.trim();
    if (s.startsWith('{') && /"success"\s*:\s*false/.test(s)) {
      try { return toErrorText(JSON.parse(s), t('sessions.detail.loadingErr')); } catch (e) { /* not JSON after all */ }
    }
  }
  return null;
};
const tsharkOutputRef = ref(null);

// The tab a session opens on comes from the sessionDetailTab setting, or for
// 'last' the tab the user last clicked. One the user can't see (no pcap
// access, no tshark) falls back to Details.
const DETAIL_TAB_KEY = 'arkime-session-detail-tab';
const tabAvailable = (tab) => {
  if (tab === 'details') { return true; }
  if (user.value?.hidePcap || hidePackets.value) { return false; }
  return tab === 'packets' || (tab === 'tshark' && hasTshark.value);
};
const initialTab = () => {
  let tab = user.value?.settings?.sessionDetailTab || 'details';
  if (tab === 'last') {
    try { tab = localStorage[DETAIL_TAB_KEY]; } catch (e) { tab = undefined; }
  }
  return tabAvailable(tab) ? tab : 'details';
};
const preferredTab = initialTab();
// opens on Details until the detail loads and says whether there are packets
const activeTab = ref('details');
let tabClicked = false;

// Only a click is remembered, not a fall back to Details, so a session
// without packets doesn't reset the last used tab
const rememberTab = (tab) => {
  tabClicked = true;
  try { localStorage[DETAIL_TAB_KEY] = tab; } catch (e) { /* private mode */ }
};
const applyPreferredTab = () => {
  if (hidePackets.value) { cancelTshark(); }
  if (!tabClicked && tabAvailable(preferredTab)) { activeTab.value = preferredTab; }
};
const tsharkFilter = ref('');
const tsharkSelectedIdx = ref(0);
const tsharkExpandSignal = ref(0);
const sharkListRef = ref(null);
const sharkTreeRef = ref(null);
// path key of the tree row the user last picked, so the same field stays
// selected as they walk from packet to packet
const sharkStickyKey = ref('');

// pane layout: which arrangement, the two split fractions and the overall
// height, all remembered in localStorage like the other packet options
const sharkLayouts = SHARK_LAYOUTS;
const sharkLayout = ref(loadSharkLayout());
const sharkSizes = ref(loadSharkSizes(sharkLayout.value));
const sharkHeight = ref(loadSharkHeight());

const setSharkLayout = (key) => {
  if (!SHARK_LAYOUTS[key]) { return; }
  sharkLayout.value = key;
  sharkSizes.value = loadSharkSizes(key);
  saveSharkLayout(key);
};
const onSharkSizes = (sizes) => {
  sharkSizes.value = sizes;
  saveSharkSizes(sharkLayout.value, sizes);
};
const onSharkHeight = (height) => {
  sharkHeight.value = height;
  saveSharkHeight(height);
};

// the tree tells the hex pane which bytes to light up; going the other way,
// clicking a byte fills in `path` so the tree can open down to that field
const sharkSelection = reactive({ node: null, path: new Set() });
provide('sharkSelection', sharkSelection);
const sharkByteHighlight = computed(() => {
  const n = sharkSelection.node;
  if (!n || !Number.isFinite(n.pos) || !n.size) { return null; }
  return { pos: n.pos, size: n.size };
});

// find-in-content: one engine per tab. details/tshark mark client-side over the
// rendered DOM; packets navigate spans the server renders (byte-level search).
const detailContainerRef = ref(null);
const tsharkFindRef = ref(null);
const detailFindQuery = ref('');
const packetFindQuery = ref('');
const packetFindError = ref('');
const packetSearchType = ref('ascii');
const tsharkRegex = ref(false);
const detailFind = useContentFind(() => detailContainerRef.value, { skipSelector: '.session-card-title' });
const packetFind = useContentFind(() => packetContainerRef.value, { navigateOnly: true, skipHidden: true });
const tsharkFind = useContentFind(() => tsharkOutputRef.value, {
  onBeforeNav (el) { // open the collapsed tree nodes above the hit so it can scroll into view
    let d = el.closest('details');
    while (d) { d.open = true; d = d.parentElement?.closest('details'); }
  }
});

const onDetailFind = ({ query, regex }) => {
  detailFindQuery.value = query || '';
  detailFind.search(query, { regex });
};
const onPacketFind = ({ query, searchType }) => {
  // the server compiles regex with RE2; pre-validate here so a bad pattern surfaces
  // an error instead of silently rendering zero highlights
  if (query && (searchType === 'regex' || searchType === 'hexregex')) {
    try { new RegExp(query); } catch (e) { packetFindError.value = e.message; return; }
  }
  packetFindError.value = '';
  packetFindQuery.value = query || '';
  packetSearchType.value = searchType;
  getPackets(); // a full re-fetch + decode — pricier than the client-side detail/tshark paths
};
const onTsharkFind = ({ query, regex }) => {
  tsharkFilter.value = query || '';
  tsharkRegex.value = !!regex;
  nextTick(() => tsharkFind.search(query, { regex }));
};

const params = ref({
  base: 'natural',
  line: false,
  image: false,
  gzip: false,
  ts: false,
  decode: {},
  packets: 200,
  showFrames: false,
  showSrc: true,
  showDst: true
});
const cyberChefSrcUrl = computed(() => {
  return `cyberchef.html?nodeId=${encodeURIComponent(props.session.node)}&sessionId=${encodeURIComponent(props.session.id)}&type=src`;
});
const cyberChefDstUrl = computed(() => {
  return `cyberchef.html?nodeId=${encodeURIComponent(props.session.node)}&sessionId=${encodeURIComponent(props.session.id)}&type=dst`;
});

// props
const props = defineProps({
  session: {
    type: Object,
    required: true
  }
});

// methods
// fetch and render the session detail data
// this is an async component that will be injected into the template
const createDetailDataComponent = (firstLoad = false) => {
  return defineAsyncComponent(async () => {
    try {
      const response = await SessionsService.getDetail(props.session.id, props.session.node, props.session.cluster);
      hidePackets.value = /hidepackets="true"/i.test(response.html);
      actions.value = response.info;
      if (firstLoad) { applyPreferredTab(); }
      return sessionDetailData.getVueInstance(response.html, props.session); // render the session detail data
    } catch (err) {
      console.log('Error loading session detail data', err);
      error.value = t('sessions.detail.loadingErr');
      if (firstLoad) { applyPreferredTab(); }
    }
  });
};
SessionDetailDataComponent = createDetailDataComponent(true);

const reload = async () => {
  error.value = '';
  SessionDetailDataComponent = createDetailDataComponent();
  componentKey.value++; // force re-render
};

// open an action form (from the bar or the inline "+ add tag")
const openForm = ({ type, cluster, format }) => {
  actionForm.value = type;
  actionCluster.value = cluster;
  actionFormat.value = format === 'pcapng' ? 'pcapng' : 'pcap';
};
const actionFormDone = (doneMsg, success, doReload) => {
  actionForm.value = '';
  const type = success ? 'success' : 'warning';
  if (doReload) { reload(); return; }
  if (doneMsg) { actionMessage.value = doneMsg; actionMessageType.value = type; }
};
const messageDone = () => {
  actionMessage.value = '';
  actionMessageType.value = '';
};

const cancelPacketLoad = () => {
  if (packetPromise.value && packetPromise.value.controller) {
    packetPromise.value.controller.abort(t('common.youCancelledRequest'));
  }
  packetPromise.value = undefined;
  loadingPackets.value = false;
  errorPackets.value = t('sessions.detail.requestAborted');
};

const toggleColVis = (col) => {
  emit('toggleColVis', col);
};

const toggleInfoVis = (info) => {
  emit('toggleInfoVis', info);
};

const updateBase = (value) => {
  params.value.base = value;
  getPackets();
};

const updateNumPackets = (value) => {
  params.value.packets = value;
  rememberPacketCount(user.value.settings, value);
  getPackets();
};

const toggleShowFrames = () => {
  params.value.showFrames = !params.value.showFrames;
  if (localStorage) {
    // update browser saved ts if the user settings is set to last
    localStorage['moloch-showFrames'] = params.value.showFrames;
  }

  if (params.value.showFrames) {
    // show timestamps and info by default for show frames option
    params.value.ts = true;
    // disable other options that don't make sense for raw packets
    params.value.gzip = false;
    params.value.image = false;
    params.value.decode = {};
  } else {
    // reset showFrames/gzip/image/decode options back to what was last used
    setBrowserParams();
  }

  getPackets();
};

const toggleShowSrc = () => {
  params.value.showSrc = !params.value.showSrc;
};

const toggleShowDst = () => {
  params.value.showDst = !params.value.showDst;
};

const toggleLineNumbers = () => {
  // can only have line numbers in hex mode
  if (params.value.base !== 'hex') { return; }
  params.value.line = !params.value.line;
  getPackets();
};

const toggleCompression = () => {
  params.value.gzip = !params.value.gzip;
  getPackets();
};

const toggleImages = () => {
  params.value.image = !params.value.image;
  getPackets();
};

const toggleTimestamps = () => {
  params.value.ts = !params.value.ts;
  if (localStorage && user.value.settings.showTimestamps === 'last') {
    // update browser saved ts if the user settings is set to last
    localStorage['moloch-ts'] = params.value.ts;
  }
};

const applyDecodings = (newDecodings) => {
  params.value.decode = newDecodings;
  getPackets();
};

const updateDecodings = (newDecodings) => {
  decodings.value = newDecodings;
};

// shared bindings for the two PacketOptions instances (top bar + bottom)
const packetOptionsProps = computed(() => ({
  params: params.value,
  decodings: decodings.value,
  cyberChefSrcUrl: cyberChefSrcUrl.value,
  cyberChefDstUrl: cyberChefDstUrl.value
}));
const packetOptionsHandlers = {
  updateBase,
  updateNumPackets,
  updateDecodings,
  applyDecodings,
  toggleImages,
  toggleShowSrc,
  toggleShowDst,
  toggleTimestamps,
  toggleShowFrames,
  toggleLineNumbers,
  toggleCompression
};

const showSrcBytesImg = () => {
  const url = `api/session/raw/${encodeURIComponent(props.session.node)}/${encodeURIComponent(props.session.id)}.png?type=src`;
  packetContainerRef.value.getElementsByClassName('src-col-tip')[0].innerHTML = `${escapeHtml(t('sessions.detail.srcBytes'))}
    <br>
    <img src="${url}">
    <a class="no-decoration download-bytes" href="${url}" download="${escapeHtml(props.session.id)}-src.png">
      <i class="mdi mdi-download"></i>&nbsp;
      ${escapeHtml(t('sessions.detail.downloadSrcBytes'))}
    </a>
  `;
  packetContainerRef.value.getElementsByClassName('srccol')[0].removeEventListener('mouseenter', showSrcBytesImg);
};

const showDstBytesImg = () => {
  const url = `api/session/raw/${encodeURIComponent(props.session.node)}/${encodeURIComponent(props.session.id)}.png?type=dst`;
  packetContainerRef.value.getElementsByClassName('dst-col-tip')[0].innerHTML = `${escapeHtml(t('sessions.detail.dstBytes'))}
    <br>
    <img src="${url}">
    <a class="no-decoration download-bytes" href="${url}" download="${escapeHtml(props.session.id)}-dst.png">
      <i class="mdi mdi-download"></i>&nbsp;
      ${escapeHtml(t('sessions.detail.downloadDstBytes'))}
    </a>
  `;
  packetContainerRef.value.getElementsByClassName('dstcol')[0].removeEventListener('mouseenter', showDstBytesImg);
};

// helpers
const setUserParams = () => {
  if (localStorage && user.value.settings) { // display user saved options
    if (user.value.settings.detailFormat === 'last' && localStorage['moloch-base'] && localStorage['moloch-base'] !== 'last') {
      params.value.base = localStorage['moloch-base'];
    } else if (user.value.settings.detailFormat && user.value.settings.detailFormat !== 'last') {
      params.value.base = user.value.settings.detailFormat;
    }

    params.value.packets = defaultPacketCount(user.value.settings);

    if (user.value.settings.showTimestamps === 'last' && localStorage['moloch-ts']) {
      params.value.ts = localStorage['moloch-ts'] === 'true';
    } else if (user.value.settings.showTimestamps) {
      params.value.ts = user.value.settings.showTimestamps === 'on';
    }
  } else if (!user.value.settings) {
    user.value.settings = defaultUserSettings;
  }
};

const setBrowserParams = () => {
  if (!localStorage) { return; }
  // display browser saved options
  if (localStorage['moloch-line']) {
    params.value.line = JSON.parse(localStorage['moloch-line']);
  }
  if (localStorage['moloch-gzip']) {
    params.value.gzip = JSON.parse(localStorage['moloch-gzip']);
  }
  if (localStorage['moloch-image']) {
    params.value.image = JSON.parse(localStorage['moloch-image']);
  }
  if (localStorage['moloch-showFrames']) {
    params.value.showFrames = JSON.parse(localStorage['moloch-showFrames']);
  }
  if (localStorage['moloch-decodings']) {
    params.value.decode = JSON.parse(localStorage['moloch-decodings']);
    for (const key in decodings.value) {
      decodings.value[key].active = false;
      if (params.value.decode[key]) {
        decodings.value[key].active = true;
        for (const field in params.value.decode[key]) {
          for (let i = 0, len = decodings.value[key].fields.length; i < len; ++i) {
            if (decodings.value[key].fields[i].key === field) {
              decodings.value[key].fields[i].value = params.value.decode[key][field];
            }
          }
        }
      }
    }
  }
};

const getPackets = async () => {
  // if the user is not allowed to view packets, don't request them
  if (user.value.hidePcap) { return; }

  // already loading, don't load again!
  if (loadingPackets.value || hidePackets.value) { return; }

  loadingPackets.value = true;
  errorPackets.value = false;

  if (localStorage) { // update browser saved options
    if (user.value.settings.detailFormat === 'last') {
      localStorage['moloch-base'] = params.value.base;
    }
    localStorage['moloch-line'] = params.value.line;
    localStorage['moloch-gzip'] = params.value.gzip;
    localStorage['moloch-image'] = params.value.image;
  }

  try {
    const { controller, fetcher } = SessionsService.getPackets(
      props.session.id,
      props.session.node,
      props.session.cluster,
      {
        ...params.value,
        search: packetFindQuery.value || undefined,
        searchType: packetSearchType.value
      }
    );
    packetPromise.value = { controller };

    const response = await fetcher; // do the fetch

    // A JSON error (e.g. a proxy/auth failure) can come back where packet HTML
    // is expected -- show its message instead of rendering the raw object.
    const respErr = packetErrorResponse(response);
    if (respErr) {
      loadingPackets.value = false;
      errorPackets.value = respErr;
      packetPromise.value = undefined;
      return;
    }

    loadingPackets.value = false;
    renderingPackets.value = true;
    packetPromise.value = undefined;

    // remove all un-whitelisted tokens from the html
    packetHtml.value = response;
    renderingPackets.value = false;

    await nextTick(); // wait until session packets are rendered
    // tooltips for src/dst byte images
    if (!packetContainerRef.value) { return; }
    const tss = packetContainerRef.value.getElementsByClassName('session-detail-ts');
    for (let i = 0; i < tss.length; ++i) {
      let timeEl = tss[i];
      const value = timeEl.getAttribute('value');
      timeEl = timeEl.getElementsByClassName('ts-value');
      if (!isNaN(value)) { // only parse value if it's a number (ms from 1970)
        const time = timezoneDateString(
          parseInt(value),
          user.value.settings.timezone,
          user.value.settings.ms
        );
        timeEl[0].innerHTML = time;
      }
    }

    const dstCol = packetContainerRef.value.querySelector('.dstcol > .str');
    const srcCol = packetContainerRef.value.querySelector('.srccol > .str');
    if (dstCol) { dstCol.textContent = t('common.destination'); }
    if (srcCol) { srcCol.textContent = t('common.source'); }

    const bytesEls = packetContainerRef.value.getElementsByClassName('bytes');
    [...bytesEls].forEach(el => el.textContent = t('common.bytes'));

    // tooltips for linked images
    const imgs = packetContainerRef.value.getElementsByClassName('imagetag');
    for (let i = 0; i < imgs.length; ++i) {
      const img = imgs[i];
      let href = img.href;
      href = href.replace('body', 'bodypng');

      const tooltip = document.createElement('span');
      tooltip.className = 'img-tip';
      tooltip.innerHTML = `${escapeHtml(t('sessions.detail.fileBytes'))}
        <br>
        <img src="${href}">
      `;

      img.appendChild(tooltip);
    }

    // add listeners to fetch the src/dst bytes images on mouse enter
    const srcBytes = packetContainerRef.value.getElementsByClassName('srccol');
    if (srcBytes && srcBytes.length) {
      srcBytes[0].addEventListener('mouseenter', showSrcBytesImg);
    }

    const dstBytes = packetContainerRef.value.getElementsByClassName('dstcol');
    if (dstBytes && dstBytes.length) {
      dstBytes[0].addEventListener('mouseenter', showDstBytesImg);
    }

    packetFind.reapply();

    renderingPackets.value = false;
  } catch (err) {
    loadingPackets.value = false;
    errorPackets.value = toErrorText(err, t('sessions.detail.loadingErr'));
    packetPromise.value = undefined;
  }
};

// Fetch /tshark NDJSON and decode line by line.
const getTshark = async () => {
  if (user.value.hidePcap || !hasTshark.value) { return; }
  // A newer run supersedes whatever is in flight -- changing the packet count
  // must not be swallowed just because the previous fetch is still going.
  if (tsharkLoading.value) { cancelTshark(); }
  const runId = ++tsharkRunId;

  tsharkLoading.value = true;
  tsharkError.value = '';
  tsharkPackets.value = [];
  tsharkSelectedIdx.value = 0;
  sharkStickyKey.value = '';
  sharkSelection.node = null;
  sharkSelection.path = new Set();

  try {
    const { controller, fetcher } = SessionsService.getTshark(
      props.session.id,
      props.session.node,
      props.session.cluster,
      {
        length: tsharkLength.value
      }
    );
    tsharkPromise.value = { controller };

    const text = await fetcher;
    if (runId !== tsharkRunId) { return; } // superseded while we waited
    const out = [];
    for (const line of String(text || '').split('\n')) {
      const trimmed = line.trim();
      if (!trimmed) { continue; }
      try { out.push(JSON.parse(trimmed)); } catch (e) { /* skip non-json line */ }
    }
    // A proxy/auth failure can return a JSON error object instead of NDJSON
    // packet lines -- surface it as an error rather than a bogus "packet".
    if (out.length === 1 && out[0] && out[0].success === false) {
      tsharkError.value = toErrorText(out[0], t('sessions.detail.loadingErr'));
      return;
    }
    tsharkPackets.value = out;
    tsharkLoaded.value = true;
  } catch (err) {
    if (runId !== tsharkRunId) { return; }
    // Aborted requests aren't errors from the user's POV — leave error blank.
    const aborted = err?.name === 'AbortError' || /aborted/i.test(err?.message || '');
    if (!aborted) { tsharkError.value = toErrorText(err, t('sessions.detail.loadingErr')); }
  } finally {
    // only the newest run owns the loading flag
    if (runId === tsharkRunId) {
      tsharkLoading.value = false;
      tsharkPromise.value = undefined;
    }
  }
};

const cancelTshark = () => {
  if (tsharkPromise.value?.controller) {
    try { tsharkPromise.value.controller.abort(); } catch (e) { /* ignore */ }
  }
};

// One row per packet with the Wireshark-style columns pre-computed, so the
// list template stays cheap and the filter has something flat to match on.
const tsharkRows = computed(() => {
  return tsharkPackets.value.map((pkt, i) => ({ pkt, origIdx: i, cols: packetColumns(pkt) }));
});

const sharkColumns = [
  { key: 'no', labelKey: 'sessions.detail.sharkCol-no' },
  { key: 'time', labelKey: 'sessions.detail.sharkCol-time' },
  { key: 'src', labelKey: 'sessions.detail.sharkCol-src' },
  { key: 'dst', labelKey: 'sessions.detail.sharkCol-dst' },
  { key: 'proto', labelKey: 'sessions.detail.sharkCol-proto' },
  { key: 'len', labelKey: 'sessions.detail.sharkCol-len' },
  { key: 'info', labelKey: 'sessions.detail.sharkCol-info' }
];
const sharkNumericColumns = new Set(['no', 'time', 'len']);

const cellText = (entry, key) => {
  if (key === 'no') { return entry.origIdx + 1; }
  return entry.cols[key];
};

// dir 0 is capture order, which is a real choice here rather than "unsorted" --
// clicking a header cycles asc -> desc -> back to capture order.
const tsharkSort = ref({ key: '', dir: 0 });

const setTsharkSort = (key) => {
  const cur = tsharkSort.value;
  if (cur.key !== key) { tsharkSort.value = { key, dir: 1 }; } else if (cur.dir === 1) { tsharkSort.value = { key, dir: -1 }; } else { tsharkSort.value = { key: '', dir: 0 }; }
};

// Digit-aware compare so 10.2.1.100 sorts after 10.2.1.9 rather than before it.
const naturalCompare = (a, b) => {
  const ax = String(a ?? '').match(/\d+|\D+/g) || [];
  const bx = String(b ?? '').match(/\d+|\D+/g) || [];
  for (let i = 0; i < Math.max(ax.length, bx.length); i++) {
    const x = ax[i]; const y = bx[i];
    if (x === undefined) { return -1; }
    if (y === undefined) { return 1; }
    if (x === y) { continue; }
    if (/^\d/.test(x) && /^\d/.test(y)) {
      const d = Number(x) - Number(y);
      if (d) { return d; }
    } else {
      return x < y ? -1 : 1;
    }
  }
  return 0;
};

const sortedTsharkPackets = computed(() => {
  const { key, dir } = tsharkSort.value;
  const list = filteredTsharkPackets.value;
  if (!key || !dir) { return list; }

  const numeric = sharkNumericColumns.has(key);
  const val = (r) => (key === 'no' ? r.origIdx : r.cols[key]);

  // slice() so the filter's array isn't mutated; capture order breaks ties so
  // the sort stays stable in both directions
  return list.slice().sort((a, b) => {
    const d = numeric ? (Number(val(a)) || 0) - (Number(val(b)) || 0) : naturalCompare(val(a), val(b));
    return d ? d * dir : a.origIdx - b.origIdx;
  });
});

// Filter packets by text against summary/protocol and any field name/label/value.
const filteredTsharkPackets = computed(() => {
  const list = tsharkRows.value;
  // v-text-field clearable sets the model to null, so coerce before trim().
  const raw = (tsharkFilter.value || '').trim();
  if (!raw) { return list; }

  let test;
  if (tsharkRegex.value) {
    let re;
    try { re = new RegExp(raw, 'i'); } catch (e) { return list; } // invalid regex: don't filter
    test = (s) => re.test(s || '');
  } else {
    const f = raw.toLowerCase();
    test = (s) => (s || '').toLowerCase().includes(f);
  }

  const nodeMatches = (node) => {
    if (!node) { return false; }
    if (test(node.name) || test(node.label)) { return true; }
    if (node.show !== undefined && test(String(node.show))) { return true; }
    if (node.value !== undefined && test(String(node.value))) { return true; }
    return (node.fields || []).some(nodeMatches);
  };

  return list.filter(({ pkt, cols }) => {
    if (test(cols.proto) || test(cols.src) || test(cols.dst) || test(cols.info)) { return true; }
    return (pkt.layers || []).some(nodeMatches);
  });
});

const tsharkSelectedPacket = computed(() => {
  return tsharkPackets.value[tsharkSelectedIdx.value] || null;
});

// The API truncates the raw frame it sends; frame.cap_len is how big it really
// was, so the hex pane can say what it is leaving off.
const tsharkSelectedFrameLength = computed(() => {
  const frame = tsharkSelectedPacket.value?.layers?.find(l => l.name === 'frame');
  const capLen = frame?.fields?.find(f => f.name === 'frame.cap_len' || f.name === 'frame.len');
  return capLen ? (parseInt(capLen.show) || 0) : 0;
});

// Histogram of top-level protocols for the chip strip above the list.
const tsharkProtoCounts = computed(() => {
  const counts = new Map();
  for (const pkt of tsharkPackets.value) {
    const p = packetTopProto(pkt) || 'OTHER';
    counts.set(p, (counts.get(p) || 0) + 1);
  }
  return [...counts.entries()].sort((a, b) => b[1] - a[1]);
});

// Stable identity for a dissection field: the chain of PDML names down to it,
// with an occurrence suffix so repeated siblings (tcp.option, http.header, ...)
// stay distinguishable. Comparable across packets, which is what lets the tree
// keep the same row selected as the packet changes.
const walkTreeKeys = (pkt, cb) => {
  const chain = [];
  const walk = (nodes, prefix) => {
    const seen = new Map();
    for (const n of nodes) {
      const base = n.name || n.label || '?';
      const dup = seen.get(base) || 0;
      seen.set(base, dup + 1);
      const key = `${prefix ? `${prefix}/` : ''}${base}${dup ? `[${dup}]` : ''}`;
      cb(n, key, chain);
      if (n.fields?.length) {
        chain.push(n);
        walk(n.fields, key);
        chain.pop();
      }
    }
  };
  walk(pkt?.layers || [], '');
};

const tsharkNodeKey = (pkt, target) => {
  let found = '';
  walkTreeKeys(pkt, (n, key) => { if (n === target) { found = key; } });
  return found;
};

const tsharkNodeByKey = (pkt, key) => {
  let found = null;
  walkTreeKeys(pkt, (n, k, chain) => { if (!found && k === key) { found = { node: n, path: chain.slice() }; } });
  return found;
};

const setTsharkSelected = (idx) => {
  tsharkSelectedIdx.value = idx;
  // carry the field selection over to the new packet when it has the same one
  const hit = sharkStickyKey.value ? tsharkNodeByKey(tsharkPackets.value[idx], sharkStickyKey.value) : null;
  sharkSelection.path = new Set(hit ? hit.path : []);
  sharkSelection.node = hit ? hit.node : null;
};

// remember whatever got selected -- click, keyboard or a hex-pane byte click
watch(() => sharkSelection.node, (node) => {
  if (node) { sharkStickyKey.value = tsharkNodeKey(tsharkSelectedPacket.value, node); }
});

const scrollSharkListToSelected = () => {
  nextTick(() => sharkListRef.value?.querySelector('.shark-list-row--selected')?.scrollIntoView({ block: 'nearest' }));
};

// Move through the list as it is currently sorted/filtered, not capture order.
const moveTsharkSelected = (to) => {
  const list = sortedTsharkPackets.value;
  if (!list.length) { return; }
  const at = Math.max(0, list.findIndex(e => e.origIdx === tsharkSelectedIdx.value));
  const next = Math.max(0, Math.min(list.length - 1, typeof to === 'function' ? to(at, list.length) : to));
  if (list[next].origIdx !== tsharkSelectedIdx.value) { setTsharkSelected(list[next].origIdx); }
  scrollSharkListToSelected();
};

const SHARK_PAGE = 10;

const onSharkListKeydown = (e) => {
  if (e.ctrlKey || e.metaKey || e.altKey) { return; }
  const moves = {
    ArrowDown: at => at + 1,
    ArrowUp: at => at - 1,
    PageDown: at => at + SHARK_PAGE,
    PageUp: at => at - SHARK_PAGE,
    Home: () => 0,
    End: (at, len) => len - 1
  };
  const move = moves[e.key];
  if (!move) { return; }
  e.preventDefault();
  moveTsharkSelected(move);
};

// The tree's expanded state lives in the DOM <details>, so navigation walks the
// rendered rows; each carries its node (see TsharkNode). A collapsed <details>
// still keeps a layout box for its contents, so visibility means every
// <details> above the row is open -- a summary's own one doesn't count.
const sharkTreeRowVisible = (el) => {
  const own = el.tagName === 'SUMMARY' ? el.closest('details') : null;
  let d = (own || el).parentElement?.closest('details');
  while (d) {
    if (!d.open) { return false; }
    d = d.parentElement?.closest('details');
  }
  return true;
};

const sharkTreeRows = () => {
  const root = sharkTreeRef.value;
  if (!root) { return []; }
  return [...root.querySelectorAll('.shark-tree-row')].filter(sharkTreeRowVisible);
};

const selectSharkTreeRow = (el) => {
  if (!el?.__sharkNode) { return; }
  sharkSelection.node = el.__sharkNode;
  el.scrollIntoView({ block: 'nearest' });
  sharkTreeRef.value?.focus({ preventScroll: true });
};

const onSharkTreeKeydown = (e) => {
  if (e.ctrlKey || e.metaKey || e.altKey) { return; }
  if (!['ArrowDown', 'ArrowUp', 'ArrowLeft', 'ArrowRight', 'Home', 'End'].includes(e.key)) { return; }
  e.preventDefault();

  const rows = sharkTreeRows();
  if (!rows.length) { return; }
  const at = rows.findIndex(el => el.__sharkNode === sharkSelection.node);
  if (at < 0) { selectSharkTreeRow(rows[0]); return; }

  const row = rows[at];
  const branch = row.tagName === 'SUMMARY' ? row.closest('details') : null;

  if (e.key === 'ArrowRight' || e.key === 'ArrowLeft') {
    const wantOpen = e.key === 'ArrowRight';
    // right opens a closed branch, left closes an open one; anything else falls
    // through to stepping into the first child / out to the parent
    if (branch && branch.open !== wantOpen) {
      branch.open = wantOpen;
      return;
    }
    if (!wantOpen) {
      const up = (branch || row).parentElement?.closest('details')?.querySelector(':scope > summary');
      if (up) { selectSharkTreeRow(up); }
      return;
    }
  }

  const to = { ArrowDown: at + 1, ArrowUp: at - 1, ArrowRight: at + 1, ArrowLeft: at - 1, Home: 0, End: rows.length - 1 }[e.key];
  selectSharkTreeRow(rows[Math.max(0, Math.min(rows.length - 1, to))]);
};

// Fields the packet list columns are built from. Pulled in one depth-first
// pass because PDML buries them at varying depths per protocol.
const tsharkColFields = new Set([
  'frame.time_relative', 'frame.len',
  'ip.src', 'ip.dst', 'ipv6.src', 'ipv6.dst',
  'arp.src.proto_ipv4', 'arp.dst.proto_ipv4',
  'eth.src', 'eth.dst'
]);
// Layers that never make a useful Info column.
const tsharkInfoSkip = new Set(['geninfo', 'frame', 'fake-field-wrapper']);

const packetColumns = (pkt) => {
  const found = {};
  const walk = (nodes) => {
    for (const n of nodes) {
      if (!n) { continue; }
      if (found[n.name] === undefined && tsharkColFields.has(n.name) && n.show !== undefined) {
        found[n.name] = n.show;
      }
      if (n.fields) { walk(n.fields); }
    }
  };
  walk(pkt?.layers || []);

  const pick = (...names) => {
    for (const f of names) { if (found[f] !== undefined) { return found[f]; } }
    return '';
  };

  const time = found['frame.time_relative'];
  // Wireshark's own Info text, or the last layer's label if there is none
  let info = pkt?.info || '';
  for (let i = (pkt?.layers?.length || 0) - 1; !info && i >= 0; i--) {
    const l = pkt.layers[i];
    if (!tsharkInfoSkip.has(l.name)) { info = l.label || l.name || ''; }
  }

  return {
    time: time === undefined ? '' : Number(time).toFixed(6),
    src: pick('ip.src', 'ipv6.src', 'arp.src.proto_ipv4', 'eth.src'),
    dst: pick('ip.dst', 'ipv6.dst', 'arp.dst.proto_ipv4', 'eth.dst'),
    proto: packetTopProto(pkt) || '',
    len: found['frame.len'] ?? '',
    info
  };
};

// Reverse of the field -> bytes highlight: given a byte offset, find the most
// specific dissection field covering it, plus the chain of nodes above it so
// the tree can open all the way down. Smallest covering range wins, ties going
// to the deepest, which is what Wireshark lands on too. `geninfo` and `frame`
// are skipped -- they blanket the whole packet without describing any of it.
const tsharkOffsetSkipLayers = new Set(['geninfo', 'frame']);

const findFieldAtOffset = (pkt, off) => {
  let best = null;
  const chain = [];

  const walk = (nodes, depth) => {
    for (const n of nodes) {
      chain.push(n);
      if (Number.isFinite(n.pos) && n.size > 0 && off >= n.pos && off < n.pos + n.size) {
        if (!best || n.size < best.size || (n.size === best.size && depth > best.depth)) {
          best = { node: n, size: n.size, depth, path: chain.slice(0, -1) };
        }
      }
      if (n.fields) { walk(n.fields, depth + 1); }
      chain.pop();
    }
  };

  for (const layer of pkt?.layers || []) {
    if (tsharkOffsetSkipLayers.has(layer.name)) { continue; }
    walk([layer], 0);
  }
  return best;
};

const onSharkByteClick = (off) => {
  const hit = findFieldAtOffset(tsharkSelectedPacket.value, off);
  if (!hit) { return; }
  sharkSelection.path = new Set(hit.path);
  sharkSelection.node = hit.node;
};

// Build a short header line for a tshark packet (frame summary if present).
const packetSummary = (pkt) => {
  if (!pkt || !Array.isArray(pkt.layers)) { return ''; }
  const frame = pkt.layers.find(l => l.name === 'frame');
  if (frame && frame.label) { return frame.label; }
  return pkt.layers.map(l => l.name).filter(Boolean).join(' / ');
};

// Wireshark-like color map for common application/transport protocols. Anything
// not listed falls back to a deterministic hashed hue so each protocol gets a
// consistent color across packets.
const tsharkProtoColors = {
  http: '#9be3a4', http2: '#9be3a4', http3: '#9be3a4',
  tls: '#f4d76b', ssl: '#f4d76b', quic: '#f4d76b',
  dns: '#b5d6ff', mdns: '#b5d6ff', llmnr: '#b5d6ff',
  tcp: '#e0e0e0', udp: '#e0e0e0',
  icmp: '#ffd0a0', icmpv6: '#ffd0a0',
  arp: '#ffc8c8',
  smb: '#d8b6ff', smb2: '#d8b6ff', smb3: '#d8b6ff',
  ssh: '#ffd0e0',
  ftp: '#ffd0e0', 'ftp-data': '#ffd0e0',
  smtp: '#ffd0e0', imap: '#ffd0e0', pop: '#ffd0e0',
  dhcp: '#b5d6ff', dhcpv6: '#b5d6ff', bootp: '#b5d6ff',
  ntp: '#cccccc',
  rtp: '#fff0a0', sip: '#fff0a0',
  ipsec: '#d0d0ff', esp: '#d0d0ff'
};
// Protocols to ignore when picking the "top" application protocol — these are
// always present in a typical stack and aren't interesting.
const tsharkSkipProtos = new Set(['eth', 'ethertype', 'ip', 'ipv6', 'sll', 'sll2', 'null', 'vlan', '802.1q', 'gre', 'ppp']);

const tsharkHashColor = (s) => {
  let h = 0;
  for (let i = 0; i < s.length; i++) { h = (h * 31 + s.charCodeAt(i)) | 0; } // eslint-disable-line no-bitwise
  return `hsl(${Math.abs(h) % 360}, 70%, 80%)`;
};

const packetProtoStack = (pkt) => {
  if (!pkt || !Array.isArray(pkt.layers)) { return []; }
  const frame = pkt.layers.find(l => l.name === 'frame');
  if (frame && Array.isArray(frame.fields)) {
    const protos = frame.fields.find(f => f.name === 'frame.protocols');
    if (protos && protos.show) { return String(protos.show).split(':').filter(Boolean); }
  }
  return pkt.layers.map(l => l.name).filter(Boolean);
};

// Wireshark's own Protocol text, or the top of the stack if there is none
const packetTopProto = (pkt) => {
  if (pkt?.protocol) { return pkt.protocol; }
  const stack = packetProtoStack(pkt);
  for (let i = stack.length - 1; i >= 0; i--) {
    if (!tsharkSkipProtos.has(stack[i])) { return stack[i].toUpperCase(); }
  }
  return (stack[stack.length - 1] || '').toUpperCase();
};

// Bump signal so TsharkNode children set their <details> open/closed.
// Positive value → open, negative → close. Increment magnitude so each
// click is a new value even if direction is the same.
const tsharkExpandAll = (expanded) => {
  const base = Math.abs(tsharkExpandSignal.value) + 1;
  tsharkExpandSignal.value = expanded ? base : -base;
};

const packetProtoStyle = (proto) => {
  if (!proto) { return {}; }
  const lower = proto.toLowerCase();
  // TLSv1.2 is colored as tls and SMTP/IMF as smtp
  const base = lower.split('/')[0].replace(/v\d[\d.]*$/, '');
  const color = tsharkProtoColors[lower] || tsharkProtoColors[base] || tsharkHashColor(lower);
  return { background: color, color: '#000' };
};

// Auto-run tshark the first time the tshark tab is shown. No manual
// run/refresh button -- the user opens the tab, results stream in.
const autoRunTshark = () => {
  if (activeTab.value === 'tshark' && tabAvailable('tshark') && !tsharkLoaded.value && !tsharkLoading.value) {
    getTshark();
  }
};
watch(activeTab, autoRunTshark);

// a tab can disappear after the session opens on it (e.g. no packets), so
// move to Details
watch(() => tabAvailable(activeTab.value), (available) => {
  if (available) { return; }
  cancelTshark();
  activeTab.value = 'details';
});

// picking a different packet count has to re-run the dissection, otherwise the
// menu label changes and nothing else does
watch(tsharkLength, (value) => {
  rememberPacketCount(user.value.settings, value);
  if (hasTshark.value && activeTab.value === 'tshark') { getTshark(); }
});

// reload swaps the detail subtree → re-mark
watch(componentKey, () => { nextTick(() => detailFind.reapply()); });

// selecting a packet re-renders the tree → re-mark
watch(tsharkSelectedIdx, () => { nextTick(() => tsharkFind.reapply()); });

// Start the dissection alongside the detail fetch. This has to happen in setup:
// the detail suspends this component, so onMounted only runs once the detail
// has loaded. When the tab switches to Shark, the watcher sees the run in
// flight and doesn't start a second one.
if (preferredTab === 'tshark') { getTshark(); }

// mounted
onMounted(async () => {
  setUserParams();
  const response = await SessionsService.getDecodings();
  decodings.value = response;
  setBrowserParams();
  getPackets();
});

onUnmounted(() => {
  cancelPacketLoad();
  cancelTshark();
  if (packetContainerRef.value) {
    const srcBytes = packetContainerRef.value.getElementsByClassName('srccol');
    if (srcBytes && srcBytes.length) {
      srcBytes[0].removeEventListener('mouseenter', showSrcBytesImg);
    }
    const dstBytes = packetContainerRef.value.getElementsByClassName('dstcol');
    if (dstBytes && dstBytes.length) {
      dstBytes[0].removeEventListener('mouseenter', showDstBytesImg);
    }
  }
});
</script>

<style>
/* tab strip between detail-fields and packets/tshark content */
.session-detail-tabs {
  border-bottom: 1px solid rgb(var(--v-theme-neutral));
  min-height: 36px;
}
.session-detail-tabs .v-tab {
  text-transform: none;
  letter-spacing: 0;
  font-weight: 600;
  min-width: 0;
  padding-inline: 12px;
}

.tshark-section {
  margin-top: 0.5rem;
}

/* =============================================================
 * Shared packet-detail toolbar — used by the Packets tab
 * (wraps PacketOptions) and the tshark tab. Mirrors the
 * visualization toolbar (session-graph-btn-container): translucent
 * blurred bg, rounded, with each child group separated by a
 * vertical divider. Always-visible (no slide-down).
 * ============================================================= */
.arkime-pcap-toolbar {
  display: flex;
  flex-wrap: wrap;
  align-items: stretch;
  gap: 0;
  padding: 2px 4px;
  font-size: 12px;
  background: color-mix(in srgb, rgb(var(--v-theme-background)) 60%, transparent);
  backdrop-filter: blur(4px);
  -webkit-backdrop-filter: blur(4px);
  border-radius: 6px;
  border: 1px solid color-mix(in srgb, rgb(var(--v-theme-foreground)) 14%, transparent);
  box-shadow:
    inset 0 1px 0 rgba(255, 255, 255, 0.10),
    0 1px 2px rgba(0, 0, 0, 0.08);
  /* fieldset reset (used to wrap PacketOptions for disable-cascade) */
  margin-inline-end: 0;
  margin-inline-start: 0;
}
.arkime-pcap-toolbar .tb-group,
.arkime-pcap-toolbar .packet-options-row > .tb-group {
  display: flex;
  align-items: center;
  gap: 4px;
  padding: 0 8px;
  min-height: 30px;
  margin: 0 !important;
}
/* divider between adjacent groups, regardless of whether they're
   direct children of the toolbar or nested inside .packet-options-row */
.arkime-pcap-toolbar .tb-group + .tb-group,
.arkime-pcap-toolbar .packet-options-row > .tb-group + .tb-group {
  border-left: 1px solid color-mix(in srgb, rgb(var(--v-theme-foreground)) 18%, transparent);
}
.arkime-pcap-toolbar .tb-spacer {
  flex: 1 1 auto;
  min-width: 0;
}
/* center the detail find box between the left action buttons and the
   right-justified Columns/Actions menus (beats .tb-group's margin:0) */
.arkime-pcap-toolbar .content-find.find-centered {
  margin-inline-start: auto !important;
}
/* the find box gives up width before the bar wraps, but wraps before it's too small to use */
.arkime-pcap-toolbar .content-find:not(.find-centered) {
  flex: 100 0 20rem;
  max-width: 32rem;
  min-width: 0;
}
.arkime-pcap-toolbar .content-find:not(.find-centered) .tshark-filter-input {
  flex: 1 1 auto;
  max-width: 22rem;
  min-width: 9rem;
}
.arkime-pcap-toolbar .packet-options-row {
  flex: 0 1 auto;
  min-width: 0;
}
/* fieldset wrapping PacketOptions only exists for the disabled cascade
   during packet loads -- keep it out of the flex flow. */
.arkime-pcap-toolbar .toolbar-fieldset {
  display: contents;
}

/* Tighter v-input chrome inside the toolbar — labels, checkboxes,
   number/filter fields all snap to the toolbar's row height. Plain
   descendant selectors (not :deep) because this <style> is unscoped. */
.arkime-pcap-toolbar .v-selection-control {
  min-height: 0;
  flex: 0 0 auto;
}
.arkime-pcap-toolbar .v-checkbox .v-selection-control__wrapper,
.arkime-pcap-toolbar .v-checkbox .v-selection-control__input {
  height: 24px;
  width: 24px;
}
.arkime-pcap-toolbar .v-label {
  font-size: 12px;
  opacity: 0.9;
}
.arkime-pcap-toolbar .tshark-filter-input {
  flex: 0 0 22rem;
  max-width: 22rem;
}
.arkime-pcap-toolbar .tshark-filter-input .v-field__input {
  font-size: 12px;
  padding-top: 2px;
  padding-bottom: 2px;
  min-height: 0;
}
/* Shared button sizing for both toolbars so they render at the same
   28px row / 12px font. Excludes .v-btn--icon so any icon-only buttons
   keep Vuetify's natural square sizing. */
.arkime-pcap-toolbar .v-btn:not(.v-btn--icon) {
  min-width: 28px;
  height: 28px;
  min-height: 28px;
  font-size: 12px;
  letter-spacing: 0;
  text-transform: none;
}

/* keeps the layout button from stretching the chip row's height */
.tshark-histogram .shark-layout-btn {
  align-self: center;
}
/* the layout glyphs are drawn inline rather than taken from mdi -- see
   sharkLayouts.js for why */
.shark-layout-icon {
  width: 1.15em;
  height: 1.15em;
  flex: 0 0 auto;
  vertical-align: -0.2em;
  color: currentColor;
}
.tshark-histogram .v-chip {
  cursor: pointer;
  font-weight: 600;
  letter-spacing: 0.03em;
}

/* find-in-content match highlights — client-injected <mark> (details/tshark)
   and server-rendered <span> (packets byte search) share these classes. */
.find-hit {
  background-color: rgba(var(--v-theme-warning), 0.4);
  color: inherit;
  border-radius: 2px;
}
.find-hit--current {
  background-color: rgb(var(--v-theme-warning));
  color: #000;
  box-shadow: 0 0 0 1px rgb(var(--v-theme-warning));
}

/* Wireshark-style packet list. Head and rows share one grid template so the
   columns line up; a min-width keeps them readable in the narrow layouts. */
.shark-list {
  background: rgb(var(--v-theme-background));
  min-width: 54rem;
}
/* both panes take keyboard focus so arrow keys can walk them */
.shark-list:focus-visible,
.tshark-tree-pane:focus-visible {
  outline: 2px solid rgb(var(--v-theme-primary));
  outline-offset: -2px;
}
.shark-list-row {
  display: grid;
  grid-template-columns: 4.5em 7em 13em 13em 6em 5em minmax(14em, 1fr);
  gap: 0.5rem;
  padding: 2px 8px;
  cursor: pointer;
  font-family: SFMono-Regular, Menlo, Monaco, Consolas, monospace;
  font-size: 0.8rem;
  border-bottom: 1px solid rgba(0, 0, 0, 0.08);
}
/* keep the sticky header from covering the row we just scrolled to */
.shark-list-row {
  scroll-margin-top: 1.6rem;
}
.shark-list-row > span {
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}
.shark-list-row .c-no,
.shark-list-row .c-len {
  text-align: right;
}
.shark-list-head {
  position: sticky;
  top: 0;
  z-index: 1;
  cursor: default;
  font-weight: 700;
  background: rgb(var(--v-theme-surface));
  color: rgb(var(--v-theme-on-surface));
}
.shark-list-th {
  cursor: pointer;
  user-select: none;
}
.shark-list-th:hover {
  color: rgb(var(--v-theme-primary));
}
/* the arrow must not push the label out of its column */
.shark-list-th .v-icon {
  vertical-align: baseline;
}
.shark-list-row:not(.shark-list-head):hover {
  filter: brightness(0.92);
}
.shark-list-row--selected {
  outline: 2px solid rgb(var(--v-theme-primary));
  outline-offset: -2px;
}

.tshark-tree-pane {
  padding: 0.25rem 0.5rem;
  min-height: 100%;
}
.tshark-tree-header {
  padding: 4px 8px;
  border-radius: 3px;
  font-family: SFMono-Regular, Menlo, Monaco, Consolas, monospace;
  font-size: 0.85rem;
  margin-bottom: 0.5rem;
}
.tshark-proto-badge {
  display: inline-block;
  background: rgba(0,0,0,0.15);
  color: #000;
  font-weight: bold;
  font-size: 0.7rem;
  padding: 0 5px;
  border-radius: 3px;
  letter-spacing: 0.04em;
}
.tshark-tree {
  padding-left: 0.5rem;
  font-family: SFMono-Regular, Menlo, Monaco, Consolas, monospace;
  font-size: 0.85rem;
}
.tshark-tree ul {
  padding-left: 1.25rem;
}
.tshark-tree li {
  list-style: none;
}
.tshark-tree summary {
  cursor: pointer;
}

.session-detail {
  display: block;
  margin-left: var(--px-md);
  margin-right: var(--px-md);
}

.packet-container .file {
  display: inline-block;
  margin-bottom: 20px;
}

/* image tooltips */
.packet-container .srccol,
.packet-container .dstcol {
  padding-bottom: 10px;
}

.packet-container .srccol:hover,
.packet-container .dstcol:hover,
.packet-container .imagetag:hover {
  position: relative;
}
.packet-container .srccol .src-col-tip,
.packet-container .dstcol .dst-col-tip,
.packet-container .imagetag .img-tip {
  display: none;
}
.packet-container .srccol:hover .src-col-tip,
.packet-container .dstcol:hover .dst-col-tip,
.packet-container .imagetag:hover .img-tip {
  font-size: 12px;
  display: block;
  position: absolute;
  margin: 10px;
  left: 0;
  top: 20px;
  padding: 4px 6px;
  color: white;
  text-align: center;
  background-color: black;
  border-radius: 5px;
  line-height: 1.2;
  z-index: 2;
}
.packet-container .srccol .src-col-tip:before,
.packet-container .dstcol .dst-col-tip:before,
.packet-container .imagetag .img-tip:before {
  content: '';
  display: block;
  width: 0;
  height: 0;
  position: absolute;
  border-left: 8px solid transparent;
  border-right: 8px solid transparent;
  border-bottom: 8px solid black;
  top: -7px;
  left: 8px;
}

.packet-container .srccol .src-col-tip .download-bytes,
.packet-container .dstcol .dst-col-tip .download-bytes,
.packet-container .imagetag .img-tip .download-bytes {
  display: block;
  margin-top: 4px;
  font-size: 0.9rem;
}

/* timestamps */
.packet-container .session-detail-ts {
  display: none;
  color: rgb(var(--v-theme-foreground-accent));
  font-weight: bold;
  padding: 0 4px;
  border-bottom: 1px solid rgb(var(--v-theme-neutral));
}
.packet-container.show-ts .session-detail-ts {
  display: block !important;
}

/* Two-column packet grid (replaces the Bootstrap .row / .col-md-6 /
   .offset-md-6 markup the pug template used to emit). src packets
   land in column 1, dst packets in column 2; the unused column is
   left empty by the grid so we don't need filler divs. */
.packet-container .packet-row {
  display: grid;
  grid-template-columns: 1fr 1fr;
}
.packet-container .packet-cell--src {
  grid-column: 1;
  min-width: 0;
}
.packet-container .packet-cell--dst {
  grid-column: 2;
  min-width: 0;
}

/* src/dst packet visibility */
.packet-container .sessionsrc {
  visibility: visible;
}
.packet-container .sessiondst {
  visibility: visible;
}
.packet-container.hide-src .sessionsrc {
  height: 0px;
  visibility: hidden;
}
.packet-container.hide-dst .sessiondst {
  height: 0px;
  visibility: hidden;
}

/* packets */
.packet-container pre {
  display: block;
  padding: 3px;
  font-size: 12px;
  word-break: break-all;
  word-wrap: break-word;
  border-radius: 0 0 4px 4px;
  margin-top: -1px;
  color: inherit;
  overflow-y: auto;
  white-space: pre-wrap;
}
.packet-container pre .sessionln {
  color: rgb(var(--v-theme-foreground-accent));
}
/* src/dst packet text colors (positioning is now done by the
   .packet-row grid; widths come from grid columns, not 50vw). */
.packet-container .sessiondst {
  color: rgb(var(--v-theme-dst)) !important;
  word-wrap: break-word;
}
.packet-container .sessionsrc {
  color: rgb(var(--v-theme-src)) !important;
  word-wrap: break-word;
}

/* list values */
.session-detail dt {
  float: left;
  clear: left;
  width: 160px;
  text-align: right;
  margin-right: 6px;
  line-height: 1.7;
  font-weight: 600;
}

.session-detail dd {
  margin-left: 165px;
}

/* inline-block so Firefox can wrap between adjacent no-wrap groups (TCP Flags, etc) */
.session-detail dd .no-wrap {
  display: inline-block;
}

/* more items link */
.session-detail .show-more-items {
  margin-left: 6px;
  margin-right: 6px;
  font-size: 12px;
  text-decoration: none;
}

/* Strip Vuetify's default chunky button styling on the session-options
   v-btn entries so they read as compact toolbar links rather than
   uppercase pill buttons. The wrapping .arkime-pcap-toolbar (shared with
   the Packets + tshark toolbars) supplies the bar background and border. */
.session-options-btn.v-btn {
  text-transform: none;
  letter-spacing: normal;
  font-weight: 400;
  font-size: 12.5px;
  min-width: 0;
  height: 28px;
  padding: 0 10px;
  background-color: transparent;
  box-shadow: none;
  color: rgb(var(--v-theme-foreground));
  flex: 0 0 auto;
  white-space: nowrap;
}

.session-options-btn.v-btn:hover {
  background-color: rgb(var(--v-theme-quaternary-lighter));
  color: rgb(var(--v-theme-button-fg));
}

/* Height (21px) matches the dt's line-height-derived height
   (line-height: 1.7) so labels stay aligned with their dd values. */
.session-detail button.clickable-label {
  margin-top: -2px;
  display: inline-block;
  height: 21px;
  background-color: transparent;
  color: rgb(var(--v-theme-foreground));
  font-size: 11px;
  font-weight: 600;
  line-height: 21px;
  padding: 0 5px 1px 5px;
  border: 1px solid rgb(var(--v-theme-neutral));
  border-radius: 0.25rem;
  cursor: pointer;
  max-width: 160px; /* this gets updated by the dl resizing */
  white-space: nowrap;
  overflow: hidden;
  text-overflow: ellipsis;
  vertical-align: baseline;
}

.session-detail button.clickable-label:hover {
  color: #333;
  background-color: rgb(var(--v-theme-neutral));
  border-color: rgb(var(--v-theme-neutral));
}

/* "+" add-tag button rendered as inline HTML by the pug arrayList
   helper (see sessionDetail.pug). */
.session-detail .arkime-tag-add-btn {
  display: inline-block;
  padding: 2px 6px;
  font-size: 11px;
  line-height: 1;
  vertical-align: baseline;
  background-color: rgb(var(--v-theme-secondary));
  color: rgb(var(--v-theme-button-fg));
  border: 1px solid rgb(var(--v-theme-secondary));
  border-radius: 0.2rem;
  cursor: pointer;
}
.session-detail .arkime-tag-add-btn:hover {
  filter: brightness(115%);
}

/* Vuetify v-menu teleports its content to body, so these selectors
   target the v-list by the class we put on it in mixins.pug /
   sessionDetail.pug. Global (not scoped) so it reaches the portal. */
.clickable-label-menu {
  max-height: 280px;
  overflow-y: auto;
}
.clickable-label-menu .v-list-item {
  font-size: 12px;
}

/* dl resizing */
.session-detail-grip {
  width: 5px;
  height: 100%;
  cursor: col-resize;
  position: absolute;
  display: inline-block;
}
/* Only show the grip for the <dl> you're actually pointing at. Subsection
   <dl>s are nested inside the card's outer <dl>, so hovering a subsection
   also triggers :hover on the outer <dl> — which would light up its
   full-height, card-spanning grip on top of the subsection's. Restricting
   to the innermost hovered <dl> (:not(:has(dl:hover))) keeps the drag line
   matched to the subsection you're over. */
dl:hover:not(:has(dl:hover)) > .session-detail-grip {
  border-right: 1px dotted rgb(var(--v-theme-neutral)) !important;
}

/* Masonry-style multi-column detail card layout. */
.session-detail-wrapper .session-detail-cards { /* default 2-col */
  column-count: 2;
  -moz-column-count: 2;
}
.session-detail-wrapper.card-columns-1 .session-detail-cards {
  column-count: 1;
  -moz-column-count: 1;
}
.session-detail-wrapper.card-columns-3 .session-detail-cards {
  column-count: 3;
  -moz-column-count: 3;
}
@media (max-width: 1350px) {
  .session-detail-wrapper .session-detail-cards {
    column-count: 1;
    -moz-column-count: 1;
  }
}

/* Each card: keeps content together when columns wrap, gets card chrome */
.session-detail .session-detail-card {
  break-inside: avoid;
  -webkit-column-break-inside: avoid;
  page-break-inside: avoid;
  background-color: rgb(var(--v-theme-background));
  color: rgb(var(--v-theme-foreground));
  border: 1px solid rgb(var(--v-theme-neutral-light));
  border-radius: 4px;
  padding: 1.25rem;
  margin-bottom: 0.75rem;
}

.session-detail .session-detail-card > .session-card-title {
  cursor: pointer;
  padding: 0.5rem;
  margin: -1.25rem;
  margin-bottom: 1.25rem;
  border-radius: 4px 4px 0 0;
  background-color: rgb(var(--v-theme-neutral));
  color: rgb(var(--v-theme-background));
}

.session-detail .session-detail-card > dl {
  margin-bottom: 0rem;
  margin-top: -0.75rem;
  position: relative;
}

/* the Detections card: severity in its own column, the rest lined up beside it */
.session-detail .session-detection {
  display: grid;
  grid-template-columns: 4.5rem 1fr;
  column-gap: 0.5rem;
  align-items: start;
  padding: 0.375rem 0;
  border-bottom: 1px solid rgb(var(--v-theme-neutral-light));
}
.session-detail .session-detection:last-of-type {
  border-bottom: none;
}
.session-detail .session-detection-sev {
  padding-top: 0.125rem;
}
.session-detail .session-detection-body {
  min-width: 0;
}
.session-detail .session-detection-head {
  display: flex;
  align-items: center;
  flex-wrap: wrap;
}
.session-detail .session-detection-name {
  font-weight: bold;
}
.session-detail .session-detection-message {
  margin-top: 0.125rem;
}
.session-detail .session-detection-rule {
  font-size: 0.85em;
  opacity: 0.75;
}
/* the field's own 2px padding and margin would push it past the name above */
.session-detail .session-detection-rule .field {
  padding-left: 0;
  margin-left: 0;
}

/* Subsections nested inside a card's <dl> (DNS "Query", HTTP/email
   "... Header Detail"). They render as a bold header + its own <dl>
   nested inside the top-level <dl>, so the `> .session-card-title` /
   `> dl` spacing above doesn't reach them. Without this the nested
   header keeps its default margins and leaves an extra gap above its
   content. Give the header a little room above and tuck its content
   directly beneath it. */
.session-detail .session-detail-card dl > .session-card-title {
  cursor: pointer;
  font-size: 1rem;
  padding: 0.25rem;
  border-radius: 4px;
  margin-top: 0.75rem;
  margin-bottom: 0.5rem;
  color: rgb(var(--v-theme-background));
  background-color: rgb(var(--v-theme-neutral));
}
.session-detail .session-detail-card dl > dl {
  margin-top: 0;
  margin-bottom: 0;
  /* positioning context for this subsection's own resize grip, so the
     grip's height:100% measures the subsection, not the outer <dl> */
  position: relative;
}

/* keep dt and dd at the same height so values align with labels */
.session-detail .session-detail-card dl dt,
.session-detail .session-detail-card dl dd {
  min-height: 24px;
}

.session-detail .session-detail-card > dl > dt:hover + dd,
.session-detail .session-detail-card > dl > dd:hover {
  border-radius: 10px;
  background-color: rgb(var(--v-theme-neutral-lighter));
}

.session-detail .session-detail-card dt,
.session-detail .session-detail-card dd {
  line-height: 1.3;
  margin-bottom: 0 !important;
}

/* detail card collapse/expand chevron — MDI codepoints in the MDI
   webfont. Renders as a box if you forget the font-family (FA was
   removed). */
.session-detail .session-detail-card h4:after {
  float: right;
  content: "\F0140"; /* mdi-chevron-down */
  font-family: "Material Design Icons";
}
.session-detail .session-detail-card h4.collapsed:after {
  float: right;
  content: "\F0143"; /* mdi-chevron-up */
  font-family: "Material Design Icons";
}
.session-detail .session-detail-card.collapsed {
  padding-bottom: 0;
}
.session-detail .session-detail-card.collapsed > h4 {
  margin-bottom: 0;
  border-radius: 4px;
}
.session-detail .session-detail-card > dl > h4.collapsed {
  margin-bottom: 0;
}

/* `.collapse` is toggled onto the <dl> sibling of the card title by
   collapseSection() in sessionDetailData.js. Bootstrap used to provide
   `display: none`; we have to set it ourselves now. Use a descendant
   selector (not `>`) so nested subsection lists (DNS "Query", HTTP/email
   header detail) collapse too — `> dl` only matched top-level cards, so
   clicking a subsection chevron toggled the header gap but never hid the
   content. */
.session-detail .session-detail-card dl.collapse {
  display: none;
}
</style>
