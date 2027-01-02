<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <div class="d-flex flex-row flex-grow-1 no-overflow-x">
    <!-- view create form -->
    <create-view-modal v-model="viewModalOpen" />
    <!-- integration selection panel -->
    <IntegrationPanel @create-view="viewModalOpen = true" />
    <!-- page content -->
    <div class="flex-grow-1 d-flex flex-column">
      <!-- search -->
      <div class="d-flex justify-center mt-2 mx-3">
        <div class="w-100 pb-1 d-flex justify-space-between">
          <!--    tag input      -->
          <v-text-field
            class="input-connect-right medium-input ms-1"
            style="max-width: 150px; width: 150px"
            type="text"
            tabindex="0"
            ref="tagInput"
            :placeholder="tags.length ? $t('cont3xt.tags.placeholderCount', { count: tags.length }) : $t('cont3xt.tags.placeholder')"
            @keydown.enter="submitTag"
            v-model="tagInput"
            v-focus="getFocusTagInput" />
          <v-btn
            variant="flat"
            color="secondary"
            class="btn-connect-left skinny-search-row-btn me-1"
            tabindex="0"
            @click="toggleCollapseTagDisplay"
            :title="$t('cont3xt.tags.collapseTip')"
            id="expand-collapse-tags"
            :disabled="!tags.length">
            <template v-if="getShiftKeyHold">
              <span class="tag-shortcut">G</span>
            </template>
            <template v-else-if="tagDisplayCollapsed">
              <v-tooltip
                activator="parent"
                location="top">
                {{ $t('cont3xt.tags.expandTip') }}
              </v-tooltip>
              <v-icon icon="mdi-chevron-down" />
            </template>
            <template v-else>
              <v-tooltip
                activator="parent"
                location="top">
                {{ $t('cont3xt.tags.collapseTip') }}
              </v-tooltip>
              <v-icon icon="mdi-chevron-up" />
            </template>
          </v-btn>
          <!--    /tag input      -->
          <v-text-field
            variant="outlined"
            v-model="searchTerm"
            ref="search"
            id="cont3xt-search-bar"
            class="w-100 medium-input"
            @keydown.enter="handleSearchAction"
            :placeholder="searchMode === 'query' ? $t('cont3xt.search.indicatorsPlaceholder') : $t('cont3xt.search.highlightPlaceholder')"
            v-focus="getFocusSearch"
            clearable>
            <template #prepend-inner>
              <v-menu>
                <template #activator="{ props }">
                  <v-btn
                    v-bind="props"
                    size="small"
                    variant="text"
                    :icon="searchMode === 'query' ? 'mdi-magnify' : 'mdi-marker'"
                    v-tooltip="$t('cont3xt.search.modeTip', { mode: searchMode === 'query' ? $t('cont3xt.search.modeQuery') : $t('cont3xt.search.modeHighlight') })" />
                </template>
                <v-list density="compact">
                  <v-list-item
                    @click="switchToQueryMode"
                    :class="{'v-list-item--active': searchMode === 'query'}">
                    <template #prepend>
                      <v-icon icon="mdi-magnify" />
                    </template>
                    <v-list-item-title>{{ $t('cont3xt.search.queryMode') }}</v-list-item-title>
                    <v-list-item-subtitle>{{ $t('cont3xt.search.queryModeTip') }}</v-list-item-subtitle>
                  </v-list-item>
                  <v-list-item
                    @click="switchToHighlightMode"
                    :class="{'v-list-item--active': searchMode === 'highlight'}">
                    <template #prepend>
                      <v-icon icon="mdi-marker" />
                    </template>
                    <v-list-item-title>{{ $t('cont3xt.search.highlightMode') }}</v-list-item-title>
                    <v-list-item-subtitle>{{ $t('cont3xt.search.highlightModeTip') }}</v-list-item-subtitle>
                  </v-list-item>
                </v-list>
              </v-menu>
              <span
                v-if="getShiftKeyHold"
                class="search-query-shortcut text-warning ms-1">Q</span>
            </template>
          </v-text-field>
          <v-btn
            tabindex="-1"
            @click="handleSearchAction"
            color="success"
            :title="searchMode === 'query' ? $t('cont3xt.search.searchTip') : $t('cont3xt.search.setHighlightTip')"
            class="mx-1 search-row-btn cont3xt-search-btn">
            <span
              v-if="!getShiftKeyHold"
              class="no-wrap">
              <v-icon
                icon="mdi-rocket-launch"
                :class="{ ['rocket-fly']: rocketFly, ['rocket-shake']: rocketShake }" />
              {{ $t('cont3xt.search.getCont3xt') }}
            </span>
            <v-icon
              v-else
              icon="mdi-keyboard-return"
              size="large" />
          </v-btn>
          <ViewSelector
            class="search-row-btn"
            :no-caret="true"
            :show-selected-view="true"
            :hot-key-enabled="true">
            <v-icon icon="mdi-eye" />
          </ViewSelector>
          <!-- action dropdown -->
          <action-dropdown
            v-model="actionDropdownOpen"
            :actions="dropdownActions"
            class="mx-1 skinny-search-row-btn"
            tabindex="-1"
            color="info" />
          <!-- /action dropdown -->
        </div>
      </div> <!-- /search -->

      <div class="d-flex flex-row mx-3">
        <div
          v-if="tags.length && !tagDisplayCollapsed && !shouldDisplayResults"
          class="d-flex justify-start mb-1">
          <tag-display-line
            :tags="tags"
            :remove-tag="removeTag"
            :clear-tags="clearTags" />
        </div>
      </div>

      <div class="flex-grow-1 d-flex flex-row overflow-hidden pt-1">
        <!-- welcome -->
        <div
          class="w-100 h-100 d-flex flex-column mt-1 cont3xt-welcome"
          v-if="!initialized && !error.length && !getIntegrationsError.length">
          <div class="well text-center mx-4 mb-2 py-2 d-flex align-center justify-center no-overflow">
            <v-icon
              icon="mdi-rocket-launch"
              size="x-large"
              class="text-medium-emphasis me-2" />
            <strong class="text-warning cont3xt-welcome-text me-2">
              <strong>{{ $t('cont3xt.welcome.title') }}</strong>
            </strong>
            <span
              v-if="!searchTerm"
              class="text-success cont3xt-welcome-text">
              <strong>{{ $t('cont3xt.welcome.prompt') }}</strong>
            </span>
            <span
              v-else
              class="text-success cont3xt-welcome-text">
              <strong>{{ $t('cont3xt.welcome.hitEnter') }}</strong>
            </span>
            <v-icon
              icon="mdi-rocket-launch"
              size="x-large"
              class="text-medium-emphasis ms-2" />
          </div>
          <div class="cont3xt-result-grid-container">
            <div class="cont3xt-result-grid">
              <div class="indicator-tree-pane">
                <div class="well text-center pa-4 alert-dark h-100 mb-3 mx-2">
                  <h3>
                    <v-icon
                      class="text-medium-emphasis"
                      icon="mdi-pine-tree-variant"
                      size="x-large" />
                  </h3>
                  <h1>
                    {{ $t('cont3xt.welcome.treeTitle') }}
                  </h1>
                  <p class="lead">
                    {{ $t('cont3xt.welcome.treeLine1') }}
                  </p>
                  <p class="lead">
                    {{ $t('cont3xt.welcome.treeLine2') }}
                  </p>
                  <p class="lead">
                    {{ $t('cont3xt.welcome.treeLine3') }}
                    <a
                      class="no-decoration"
                      href="settings#integrations">
                      {{ $t('cont3xt.welcome.settingsIntegrations') }}
                    </a>
                  </p>
                </div>
              </div>
              <div class="result-card-pane">
                <div class="well text-center pa-4 alert-dark h-100 mb-3 mx-2">
                  <h3>
                    <v-icon
                      size="x-large"
                      icon="mdi-card-account-details"
                      class="text-medium-emphasis" />
                  </h3>
                  <h1>
                    {{ $t('cont3xt.welcome.cardTitle') }}
                  </h1>
                  <p class="lead">
                    {{ $t('cont3xt.welcome.cardLine1') }}
                  </p>
                  <p class="lead">
                    {{ $t('cont3xt.welcome.cardLine2') }}
                  </p>
                </div>
              </div>
              <div class="link-group-pane">
                <div class="well text-center pa-4 alert-dark h-100 mb-3 mx-2">
                  <h3>
                    <v-icon
                      size="x-large"
                      icon="mdi-link-variant"
                      class="text-medium-emphasis" />
                  </h3>
                  <h1>
                    {{ $t('cont3xt.welcome.linkTitle') }}
                  </h1>
                  <p class="lead">
                    {{ $t('cont3xt.welcome.linkLine1') }}
                  </p>
                  <p class="lead">
                    {{ $t('cont3xt.welcome.linkLine2') }}
                    <a
                      class="no-decoration"
                      href="settings#linkgroups">
                      {{ $t('cont3xt.welcome.settingsLinkGroups') }}
                    </a>
                  </p>
                </div>
              </div>
            </div>
          </div>
        </div> <!-- /welcome -->

        <!-- errors -->
        <div
          v-if="error.length || getIntegrationsError.length"
          class="w-100 d-flex flex-column mt-2 mx-3">
          <!-- search error -->
          <v-alert
            v-if="error.length"
            type="warning"
            variant="tonal"
            density="compact"
            closable
            @click:close="error = ''">
            {{ error }}
          </v-alert> <!-- /search error -->

          <!-- integration error -->
          <v-alert
            v-if="getIntegrationsError.length"
            type="error"
            variant="tonal"
            density="compact">
            {{ $t('cont3xt.search.integrationsError') }}
            <br>
            {{ getIntegrationsError }}
          </v-alert> <!-- /integration error -->
        </div>
        <!-- /errors -->

        <div
          v-if="shouldDisplayResults"
          class="cont3xt-result-grid-container">
          <div class="cont3xt-result-grid">
            <div class="indicator-tree-pane">
              <!-- tags line -->
              <div
                v-if="!tagDisplayCollapsed"
                class="d-flex justify-start mb-1">
                <tag-display-line
                  :tags="tags"
                  :remove-tag="removeTag"
                  :clear-tags="clearTags" />
              </div>
              <!-- /tags line -->
              <div class="pb-5 d-flex flex-column ga-3">
                <!-- indicator result tree -->
                <i-type-node
                  v-for="(indicatorTreeRoot, i) in indicatorTreeRoots"
                  :key="i"
                  :node="indicatorTreeRoot" />
                <!-- /indicator result tree -->
              </div>
            </div>
            <div
              v-if="shouldDisplayResults"
              class="result-card-pane position-relative"
              :class="{ 'result-card-pane-expanded': !getLinkGroupsPanelOpen }">
              <integration-btns
                :indicator-id="activeIndicatorId"
                :selected-overview="currentOverviewCard"
                @set-override-overview="setOverrideOverview" />
              <div
                class="pane-scroll-content position-relative"
                @scroll="handleScroll"
                ref="resultsIntegration">
                <!-- integration results -->
                <v-overlay
                  :model-value="getWaitRendering || getRendering"
                  class="align-center justify-center blur-overlay"
                  contained>
                  <div class="d-flex flex-column align-center justify-center">
                    <v-progress-circular
                      color="info"
                      size="64"
                      indeterminate />
                    <p>{{ $t('cont3xt.search.renderingData') }}</p>
                  </div>
                </v-overlay>
                <div class="mb-5">
                  <template v-if="showOverview">
                    <overview-card
                      class="overflow-auto"
                      v-if="currentOverviewCard"
                      :indicator="getActiveIndicator"
                      :card="currentOverviewCard" />
                    <v-alert
                      v-else
                      color="dark"
                      class="text-center">
                      {{ $t('cont3xt.search.noOverview', { itype: getActiveIndicator.itype }) }}
                      <a
                        class="no-decoration"
                        href="settings#overviews">{{ $t('cont3xt.createOne') }}</a>
                    </v-alert>
                  </template>
                  <integration-card
                    class="overflow-auto"
                    v-else-if="activeSource && getActiveIndicator"
                    :source="activeSource"
                    :indicator="getActiveIndicator"
                    @update-results="updateData" />
                </div>
                <!-- /integration results -->
                <v-alert
                  v-if="!getSelectedIntegrations.length"
                  color="info"
                  class="text-center">
                  <v-icon
                    icon="mdi-chevron-left me-2"
                    size="x-large" />
                  {{ $t('cont3xt.search.noIntegrationsSelected') }}
                  <v-icon
                    icon="mdi-chevron-left ms-2"
                    size="x-large" />
                </v-alert>
              </div>
              <v-btn
                v-if="scrollPx > 100"
                size="small"
                @click="toTop"
                :title="$t('cont3xt.search.toTop')"
                class="to-top-btn"
                variant="text"
                color="btn-link"
                v-show="scrollPx > 100">
                <v-icon
                  size="large"
                  icon="mdi-arrow-up-circle" />
              </v-btn>
            </div>
            <div
              v-if="getLinkGroupsPanelOpen"
              class="link-group-pane">
              <div class="flex-grow-1 d-flex flex-column link-group-panel-shadow ms-3 overflow-hidden">
                <div
                  v-if="getActiveIndicator"
                  class="mb-1 mx-2">
                  <!-- link groups error -->
                  <v-alert
                    color="error"
                    v-if="!!getLinkGroupsError.length">
                    {{ getLinkGroupsError }}
                  </v-alert>
                  <!-- /link groups error -->

                  <!-- link search -->
                  <div class="d-flex flex-row justify-space-between mb-1">
                    <div class="flex-grow-1 no-wrap d-flex flex-row mb-2">
                      <v-text-field
                        class="w-50 input-connect-right small-input"
                        block="false"
                        tabindex="0"
                        ref="linkSearch"
                        v-debounce="val => linkSearchTerm = val"
                        v-focus="getFocusLinkSearch"
                        :placeholder="$t('cont3xt.linkPanel.searchPlaceholder')">
                        <template #prepend-inner>
                          <v-icon
                            v-if="!getShiftKeyHold"
                            icon="mdi-magnify" />
                          <span
                            v-else
                            class="lg-query-shortcut">
                            F
                          </span>
                        </template>
                      </v-text-field>
                      <v-select
                        class="input-connect-left small-input"
                        flat
                        style="max-width: 34px"
                        v-tooltip="$t('cont3xt.linkPanel.itypeSelectTip', { itype: currentItype })"
                        v-model="currentItype"
                        :items="iTypes">
                        <template #selection />
                      </v-select>
                    </div>
                    <v-btn
                      class="mx-1"
                      v-tooltip="toggleAllLinkGroupsTip"
                      variant="outlined"
                      color="secondary"
                      :disabled="!hasVisibleLinkGroup"
                      @click="toggleAllVisibleLinkGroupsCollapse"
                      :title="toggleAllLinkGroupsTip">
                      <v-icon :icon="!allVisibleLinkGroupsCollapsed ? 'mdi-chevron-up' : 'mdi-chevron-down'" />
                    </v-btn>
                    <!-- toggle link groups panel button -->
                    <v-btn
                      size="small"
                      tabindex="-1"
                      color="secondary"
                      variant="elevated"
                      class="float-right"
                      @click="toggleLinkGroupsPanel"
                      v-tooltip:top="$t('cont3xt.linkPanel.hideTip')"
                      :title="$t('cont3xt.linkPanel.hideTip')">
                      <v-icon icon="mdi-chevron-double-right" />
                    </v-btn>
                    <!-- /toggle link groups panel button -->
                  </div>
                  <!-- /link search -->

                  <!-- time range input for links -->
                  <time-range-input
                    v-model="timeRangeInfo"
                    input-group-size="s"
                    :place-holder-tip="linkPlaceholderTip" />
                  <!-- /time range input for links -->
                </div>
                <div
                  v-if="getActiveIndicator"
                  class="pane-scroll-content">
                  <!-- link groups -->
                  <div class="d-flex flex-column align-start mb-5 mt-1">
                    <template v-if="hasVisibleLinkGroup">
                      <drag-update-list
                        class="w-100 d-flex flex-column ga-2"
                        :value="getLinkGroups"
                        @update="updateList">
                        <div
                          v-for="(linkGroup, index) in getLinkGroups"
                          :key="linkGroup._id"
                          :class="{ 'd-none': !hasVisibleLink(linkGroup) }">
                          <v-icon
                            icon="mdi-menu"
                            :id="`${linkGroup._id}-tt`"
                            class="d-inline link-group-card-handle drag-handle" />
                          <id-tooltip :target="`${linkGroup._id}-tt`">
                            {{ $t('cont3xt.linkPanel.dragReorderTip') }}
                          </id-tooltip>

                          <link-group-card
                            v-if="hasVisibleLink(linkGroup) && getLinkGroups.length && getActiveIndicator"
                            class="w-100"
                            :itype="currentItype"
                            :indicator="getActiveIndicator"
                            :num-days="timeRangeInfo.numDays"
                            :num-hours="timeRangeInfo.numHours"
                            :stop-date="timeRangeInfo.stopDate"
                            :start-date="timeRangeInfo.startDate"
                            :link-group="getLinkGroups[index]"
                            :hide-links="hideLinks[linkGroup._id]" />
                          <span v-else />
                        </div>
                      </drag-update-list>
                    </template>
                    <!-- no link groups message -->
                    <span
                      v-else-if="hasLinkGroupWithItype"
                      class="pa-1 text-medium-emphasis">
                      {{ $t('cont3xt.linkPanel.noMatch') }}
                    </span>
                    <span
                      v-else
                      class="pa-1 text-medium-emphasis">
                      {{ $t('cont3xt.linkPanel.noneForItype', { itype: currentItype }) }}
                      <a
                        class="no-decoration"
                        href="settings#linkgroups">{{ $t('cont3xt.createOne') }}</a>
                    </span> <!-- /no link groups message -->
                  </div> <!-- /link groups -->
                </div>
              </div>
            </div>
          </div>
        </div>
        <div
          v-if="shouldDisplayResults && !getLinkGroupsPanelOpen"
          class="side-panel-stub link-group-panel-stub h-100 cursor-pointer d-flex flex-column"
          v-tooltip:top="$t('cont3xt.linkPanel.showTip')"
          @click="toggleLinkGroupsPanel">
          <v-icon
            icon="mdi-chevron-double-left"
            class="pa-1 mt-1" />
        </div>
      </div>
    </div> <!-- /page content -->
  </div>
</template>

<script>
import { mapGetters } from 'vuex';

import DragUpdateList from '@/utils/DragUpdateList.vue';
import ActionDropdown from '@/utils/ActionDropdown.vue';
import IdTooltip from '@/utils/IdTooltip.vue';
import TimeRangeInput from '@/utils/TimeRangeInput.vue';
import Focus from '@common/Focus.vue';
import ViewSelector from '@/components/views/ViewSelector.vue';
import UserService from '@/components/services/UserService';
import LinkGroupCard from '@/components/links/LinkGroupCard.vue';
import CreateViewModal from '@/components/views/CreateViewModal.vue';
import Cont3xtService from '@/components/services/Cont3xtService';
import IntegrationCard from '@/components/integrations/IntegrationCard.vue';
import OverviewCard from '@/components/overviews/OverviewCard.vue';
import IntegrationPanel from '@/components/integrations/IntegrationPanel.vue';
import TagDisplayLine from '@/utils/TagDisplayLine.vue';
import { paramStr } from '@/utils/paramStr';
import { decodeSearch, encodeSearch } from '@/utils/searchParam';
import LinkService from '@/components/services/LinkService';
import OverviewService from '@/components/services/OverviewService';
import ITypeNode from '@/components/itypes/ITypeNode.vue';
import IntegrationBtns from '@/components/integrations/IntegrationBtns.vue';
import { indicatorFromId, indicatorParentId, localIndicatorId } from '@/utils/cont3xtUtil';
import { iTypes } from '@/utils/iTypes';
import { clipboardCopyText } from '@/utils/clipboardCopyText';
import { computed } from 'vue';

export default {
  name: 'Cont3xt',
  components: {
    DragUpdateList,
    ActionDropdown,
    IdTooltip,
    IntegrationBtns,
    ITypeNode,
    ViewSelector,
    LinkGroupCard,
    CreateViewModal,
    IntegrationCard,
    OverviewCard,
    IntegrationPanel,
    TimeRangeInput,
    TagDisplayLine
  },
  directives: { Focus },
  created () {
    // Non-reactive instance properties (not needed in template)
    this.highlightDebounceTimer = null;
  },
  data () {
    return {
      rocketFly: false,
      rocketShake: false,
      viewModalOpen: false,
      actionDropdownOpen: false,
      dropdownActions: [
        {
          icon: 'mdi-database',
          text: computed(() => this.$t('cont3xt.search.skipCache')),
          tooltip: computed(() => this.skipCache ? this.$t('cont3xt.search.skipCacheOnTip') : this.$t('cont3xt.search.skipCacheOffTip')),
          active: computed(() => this.skipCache),
          action: () => { this.skipCache = !this.skipCache; }
        },
        {
          icon: 'mdi-teddy-bear',
          text: computed(() => this.$t('cont3xt.search.skipChildren')),
          tooltip: computed(() => this.skipChildren ? this.$t('cont3xt.search.skipChildrenOnTip') : this.$t('cont3xt.search.skipChildrenOffTip')),
          active: computed(() => this.skipChildren),
          action: this.toggleSkipChildren
        },
        {
          icon: 'mdi-file-document',
          text: computed(() => this.$t('cont3xt.search.downloadReport')),
          tooltip: computed(() => this.$t('cont3xt.search.downloadReportTip')),
          disabled: computed(() => !this.searchComplete),
          action: this.generateReport
        },
        {
          icon: 'mdi-share',
          text: computed(() => this.$t('cont3xt.search.copyShareLink')),
          tooltip: computed(() => this.$t('cont3xt.search.copyShareLinkTip')),
          active: computed(() => this.activeShareLink),
          action: this.shareLink
        }
      ],
      iTypes,
      error: '',
      scrollPx: 0,
      initialized: false,
      searchTerm: this.$route.query.q ? this.$route.query.q : (this.$route.query.b && this.$route.query.b.length > 1 ? decodeSearch(this.$route.query.b) : ''),
      overrideOverviewId: undefined,
      skipCache: false,
      skipChildren: this.$route.query?.skipChildren === 'true',
      searchComplete: false,
      linkSearchTerm: this.$route.query.linkSearch || '',
      hideLinks: {},
      searchMode: 'query', // 'query' or 'highlight'
      previousQueryTerm: '', // Store the query term when switching to highlight mode
      activeShareLink: false,
      timeRangeInfo: {
        numDays: 7, // 1 week
        numHours: 7 * 24, // 1 week
        startDate: new Date(new Date().getTime() - (3600000 * 24 * 7)).toISOString().slice(0, -5) + 'Z', // 1 week ago
        stopDate: new Date().toISOString().slice(0, -5) + 'Z' // now
      },
      tagInput: '',
      overrideItype: undefined
    };
  },
  mounted () {
    // if the user was seeing all views or link groups (admin), toggle off and use regular
    if (this.getSeeAllViews) {
      this.$store.commit('SET_SEE_ALL_VIEWS', false);
      UserService.getIntegrationViews();
    }
    if (this.getSeeAllLinkGroups) {
      this.$store.commit('SET_SEE_ALL_LINK_GROUPS', false);
      LinkService.getLinkGroups();
    }
    if (this.getSeeAllOverviews) {
      this.$store.commit('SET_SEE_ALL_OVERVIEWS', false);
      OverviewService.getOverviews();
    }

    // no need to parse start/stopDate query params here -- that is handled by TimeRangeInput
    // submit, view, and tags query params are handled in watcher

    // only focus on input if there is no search term
    // allowing for direct keyboard nav without requiring an escape sequence
    if (!this.$route.query.b || !this.shouldSubmitImmediately()) {
      this.$store.commit('SET_FOCUS_SEARCH', true);
    }
  },
  computed: {
    ...mapGetters([
      'getRendering', 'getWaitRendering', 'getQueuedIntegration',
      'getIntegrationsError', 'getLinkGroupsError', 'getLinkGroups',
      'getSidebarKeepOpen', 'getShiftKeyHold', 'getFocusSearch',
      'getIssueSearch', 'getFocusLinkSearch', 'getFocusTagInput',
      'getToggleCache', 'getToggleChildren', 'getDownloadReport', 'getCopyShareLink',
      'getAllViews', 'getImmediateSubmissionReady', 'getSelectedView',
      'getTags', 'getTagDisplayCollapsed', 'getSeeAllViews', 'getSeeAllLinkGroups',
      'getSeeAllOverviews', 'getSelectedOverviewMap', 'getOverviewMap', 'getResults',
      'getIndicatorGraph', 'getLinkGroupsPanelOpen', 'getActiveIndicator',
      'getResultTreeNavigationDirection', 'getCollapsedIndicatorNodeMap',
      'getCollapseOrExpandIndicatorRoots', 'getSelectedIntegrations'
    ]),
    linkPlaceholderTip () {
      return { title: this.$t('cont3xt.linkPanel.placeholderTipHtml') };
    },
    toggleAllLinkGroupsTip () {
      return this.allVisibleLinkGroupsCollapsed
        ? this.$t('cont3xt.linkPanel.expandAllTip')
        : this.$t('cont3xt.linkPanel.collapseAllTip');
    },
    tags: {
      get () { return this.getTags; },
      set (val) { this.$store.commit('SET_TAGS', val); }
    },
    tagDisplayCollapsed: {
      get () { return this.getTagDisplayCollapsed; },
      set (val) { this.$store.commit('SET_TAG_DISPLAY_COLLAPSED', val); }
    },
    loading: {
      get () { return this.$store.state.loading; },
      set (val) { this.$store.commit('SET_LOADING', val); }
    },
    activeIndicatorId: {
      get () { return this.$store.state.activeIndicatorId; },
      set (val) { this.$store.commit('SET_ACTIVE_INDICATOR_ID', val); }
    },
    activeSource: {
      get () { return this.$store.state.activeSource; },
      set (val) { this.$store.commit('SET_ACTIVE_SOURCE', val); }
    },
    shouldDisplayResults () {
      return this.getActiveIndicator != null;
    },
    results () {
      return this.$store.state.results;
    },
    collapsedLinkGroups () {
      return this.$store.state.collapsedLinkGroups;
    },
    hasLinkGroupWithItype () {
      return this.getLinkGroups?.some(this.hasLinkWithItype);
    },
    visibleLinkGroups () {
      return (this.getLinkGroups ?? []).filter(this.hasVisibleLink);
    },
    hasVisibleLinkGroup () {
      return this.visibleLinkGroups.length > 0;
    },
    allVisibleLinkGroupsCollapsed () {
      return this.visibleLinkGroups.every(lg => this.collapsedLinkGroups[lg._id]);
    },
    currentOverviewCard () {
      if (this.overrideOverviewId) {
        return this.getOverviewMap[this.overrideOverviewId];
      }
      return this.getSelectedOverviewMap[this.getActiveIndicator.itype];
    },
    currentItype: {
      get () {
        if (this.overrideItype) { return this.overrideItype; }
        return this.getActiveIndicator?.itype;
      },
      set (val) { this.overrideItype = val; }
    },
    /** @returns {Cont3xtIndicatorNode[]} */
    indicatorTreeRoots () {
      return Object.values(this.getIndicatorGraph).filter(node => node.parentIds.has(undefined));
    },
    showOverview () {
      return this.activeSource == null && !(this.getWaitRendering || this.getRendering);
    },
    preOrderVisibleIndicators () {
      const ids = [];
      const traverseNode = (node, parentId) => {
        const id = `${(parentId == null) ? '' : `${parentId},`}${localIndicatorId(node.indicator)}`;
        ids.push(id);
        if (!this.getCollapsedIndicatorNodeMap[id]) {
          for (const childNode of node.children) {
            traverseNode(childNode, id);
          }
        }
      };

      for (const rootNode of this.indicatorTreeRoots) {
        traverseNode(rootNode, undefined);
      }

      return ids;
    }
  },
  watch: {
    getResultTreeNavigationDirection (direction) {
      if (direction == null || !this.shouldDisplayResults) { return; }

      switch (direction) {
      case 'up':
        this.navigateUpResultTree();
        break;
      case 'down':
        this.navigateDownResultTree();
        break;
      case 'left':
        this.navigateLeftResultTree();
        break;
      case 'right':
        this.navigateRightResultTree();
        break;
      }
    },
    getCollapseOrExpandIndicatorRoots (val) {
      if (val == null) { return; }

      for (const rootNode of this.indicatorTreeRoots) {
        const rootIndicatorId = localIndicatorId(rootNode.indicator);
        if (this.nodeIsCollapsable(rootIndicatorId) &&
            val.setRootsOpen === !!this.getCollapsedIndicatorNodeMap[rootIndicatorId]) {
          this.$store.commit('TOGGLE_INDICATOR_NODE_COLLAPSE', rootIndicatorId);
        }
      }
    },
    getQueuedIntegration (newQueuedIntegration) {
      this.activeSource = undefined;
      this.$store.commit('SET_RENDERING_CARD', true);
      // need wait rendering to tell the card that we aren't rendering yet
      // or else the data will be stale when it updates the integration type
      this.$store.commit('SET_WAIT_RENDERING', true);
      setTimeout(() => { // need timeout for SET_RENDERING_CARD to take effect
        this.activeIndicatorId = newQueuedIntegration.indicatorId;
        this.activeSource = newQueuedIntegration.source;
        this.$store.commit('SET_WAIT_RENDERING', false);
      }, 100);
    },
    activeIndicatorId (newIndicatorId, oldIndicatorId) {
      if (newIndicatorId !== oldIndicatorId) {
        this.overrideOverviewId = undefined;
        this.changeItype(this.getActiveIndicator?.itype);
      }
    },
    linkSearchTerm (searchTerm) {
      this.hideLinks = {};

      // removes linkSearch query parameter when empty string
      const queryParamLinkSearch = searchTerm === '' ? undefined : searchTerm;
      if (this.$route.query.linkSearch !== queryParamLinkSearch) {
        this.$router.push({
          query: {
            ...this.$route.query,
            linkSearch: queryParamLinkSearch
          }
        });
      }

      this.filterLinks(searchTerm);
    },
    getIssueSearch (val) {
      if (val) { this.search(); }
    },
    getToggleCache (val) {
      if (val) {
        this.actionDropdownOpen = true;
        setTimeout(() => { this.skipCache = !this.skipCache; }, 100);
        setTimeout(() => { this.actionDropdownOpen = false; }, 1000);
      }
    },
    getToggleChildren (val) {
      if (val) {
        this.actionDropdownOpen = true;
        setTimeout(() => { this.skipChildren = !this.skipChildren; }, 100);
        setTimeout(() => { this.actionDropdownOpen = false; }, 1000);
      }
    },
    getDownloadReport (val) {
      if (val) { this.generateReport(); }
    },
    getCopyShareLink (val) {
      if (val) {
        this.actionDropdownOpen = true;
        setTimeout(() => { this.activeShareLink = true; }, 100);
        setTimeout(() => {
          this.shareLink();
          this.activeShareLink = false;
        }, 500);
      }
    },
    getFocusSearch (val) {
      if (val) { this.$refs.search.select(); }
    },
    getFocusLinkSearch (val) {
      if (val) { this.$refs.linkSearch.select(); }
    },
    getFocusTagInput (val) {
      if (val) { this.$refs.tagInput.select(); }
    },
    searchTerm (newVal) {
      // Auto-update highlight patterns when in highlight mode
      if (this.searchMode === 'highlight') {
        this.debouncedUpdateHighlight();
      }
    },
    // handle page-load query params -- fires once both integrations and views are loaded in from backend
    getImmediateSubmissionReady () {
      // only proceed when ready
      if (!this.getImmediateSubmissionReady) { return; }

      // parse tags from query parameter (used by history to reissue search with tags), then remove it
      if (this.$route.query.tags) {
        this.tags = this.$route.query.tags.split(',').map(tag => tag.trim());
        this.tagDisplayCollapsed = !this.tags.length;
      }

      // apply 'view' query param
      if (this.$route.query.view !== undefined) {
        this.setViewByQueryParam(this.$route.query.view);
      }

      // search now depending on 'submit' query parameter
      if (this.shouldSubmitImmediately()) {
        this.search();
      }

      // remove 'submit' and 'tags' query parameters
      if (this.$route.query.submit !== undefined || this.$route.query.tags !== undefined) {
        this.$router.push({ query: { ...this.$route.query, submit: undefined, tags: undefined } });
      }
    }
  },
  methods: {
    toggleSkipChildren () {
      this.skipChildren = !this.skipChildren;
      this.$router.push({
        query: {
          ...this.$route.query,
          skipChildren: this.skipChildren
        }
      });
    },
    /* page functions ------------------------------------------------------ */
    changeItype (itype) {
      this.currentItype = itype;
    },
    toggleLinkGroupsPanel () {
      this.$store.commit('TOGGLE_LINK_GROUPS_PANEL');
    },
    toggleCollapseTagDisplay () {
      this.tagDisplayCollapsed = !this.tagDisplayCollapsed;
    },
    clearTags () {
      this.tags = [];
      this.tagDisplayCollapsed = true;
    },
    submitTag () {
      if (this.tagInput !== '') {
        const tagsCreated = this.tagInput.split(',')
          .map(str => str.trim())
          .filter(str => str !== '');
        if (tagsCreated.length > 0) {
          this.tagDisplayCollapsed = false;
        }
        this.tags = [...this.tags, ...tagsCreated];
        this.tagInput = '';
      }
    },
    removeTag (index) {
      const newTags = [...this.tags];
      newTags.splice(index, 1);
      if (newTags.length === 0) {
        this.tagDisplayCollapsed = true;
      }
      this.tags = newTags;
    },
    clear () {
      this.searchTerm = '';
    },
    updateList ({ newList, oldList, oldIndex, newIndex }) {
      const ids = [];
      for (const group of newList) {
        ids.push(group._id);
      }

      this.$store.commit('SET_LINK_GROUPS', newList); // optimistic update, to avoid stutter
      UserService.setUserSettings({ linkGroup: { order: ids } }).then((response) => {
        // nothing to do, since we've already updated the list
      }).catch((err) => {
        this.$store.commit('SET_LINK_GROUPS_ERROR', err);
        this.$store.commit('SET_LINK_GROUPS', oldList); // roll-back list
      });
    },
    handleScroll (e) {
      this.scrollPx = e.target.scrollTop;
    },
    toTop () {
      this.$refs.resultsIntegration.scrollTo({
        top: 0,
        behavior: 'smooth'
      });
    },
    handleIntegrationChunk (chunk) {
      switch (chunk.purpose) {
      case 'init':
        // determine the search type and save the search term
        this.activeIndicatorId = localIndicatorId(chunk.indicators[0]);
        this.filterLinks(this.linkSearchTerm);

        for (const indicator of chunk.indicators) {
          this.$store.commit('UPDATE_INDICATOR_GRAPH', {
            indicator, parentIndicator: undefined
          });
        }
        break;
      case 'error':
        this.error = this.$t('cont3xt.search.errorPrefix', { text: chunk.text });
        break;
      case 'data':
        if (chunk.name && chunk.indicator) {
          this.$store.commit('SET_INTEGRATION_RESULT', {
            indicator: chunk.indicator,
            source: chunk.name,
            result: chunk.data
          });
        }
        break;
      case 'fail':
        if (chunk.sent && chunk.total) { // add failure to the progress bar
          this.loading.failed++;
          this.loading.failures.push(`${chunk.name} (${chunk.indicator.query})`);
        }
        break;
      case 'link':
        this.$store.commit('UPDATE_INDICATOR_GRAPH', {
          indicator: chunk.indicator,
          parentIndicator: chunk.parentIndicator
        });
        break;
      case 'enhance':
        this.$store.commit('ADD_ENHANCE_INFO', {
          indicator: chunk.indicator,
          enhanceInfo: chunk.enhanceInfo
        });
        break;
      case 'finish': {
        this.loading.done = true;
        const leftover = this.loading.total - this.loading.failed - this.loading.received;
        if (leftover) {
          this.loading = { // complete the progress bar
            received: this.loading.received + leftover
          };
        }
        break;
      }
      default:
        this.error = this.$t('cont3xt.search.unknownPurpose', { purpose: chunk.purpose });
        break;
      }

      if (chunk.sent && chunk.total) { // update the progress bar
        this.loading.total = chunk.total;
        this.loading.received = chunk.sent;
      }
    },
    startRocketFlyEffect () {
      this.rocketFly = false;
      setTimeout(() => { this.rocketFly = true; });
    },
    startRocketShakeEffect () {
      this.rocketShake = false;
      setTimeout(() => { this.rocketShake = true; });
    },
    switchToQueryMode () {
      this.searchMode = 'query';
      // Restore the original query term
      this.searchTerm = this.previousQueryTerm;
    },
    switchToHighlightMode () {
      this.searchMode = 'highlight';
      // Save the current query term before switching
      this.previousQueryTerm = this.searchTerm;
      // Populate the search box with current highlight patterns
      this.searchTerm = this.$route.query.highlight || '';
    },
    debouncedUpdateHighlight () {
      // Clear existing timer
      if (this.highlightDebounceTimer) {
        clearTimeout(this.highlightDebounceTimer);
      }
      // Set new timer to update after user stops typing
      this.highlightDebounceTimer = setTimeout(() => {
        this.setHighlightPatterns();
      }, 400); // 400ms delay
    },
    handleSearchAction () {
      if (this.searchMode === 'highlight') {
        // In highlight mode, immediately update (cancel debounce)
        if (this.highlightDebounceTimer) {
          clearTimeout(this.highlightDebounceTimer);
        }
        this.setHighlightPatterns();
      } else {
        this.search();
      }
    },
    setHighlightPatterns () {
      // Update the highlight query parameter
      this.$router.push({
        query: {
          ...this.$route.query,
          highlight: this.searchTerm || undefined
        }
      });
    },
    search () {
      if (this.searchTerm == null || this.searchTerm === '') {
        this.startRocketShakeEffect();
        return; // do NOT search if the query is empty
      }
      this.startRocketFlyEffect();

      this.error = '';
      this.$store.commit('CLEAR_CONT3XT_RESULTS');
      this.activeIndicatorId = undefined;
      this.activeSource = undefined;
      this.initialized = true;
      this.searchComplete = false;
      this.$store.commit('RESET_LOADING');
      this.overrideOverviewId = undefined;

      // only match on b because we remove the q param
      if (!this.$route.query.b || this.$route.query.b.length === 1 ||
          (this.$route.query.b && this.$route.query.b.length > 1 && decodeSearch(this.$route.query.b) !== this.searchTerm)
      ) {
        this.$router.push({
          query: {
            ...this.$route.query,
            b: encodeSearch(this.searchTerm),
            q: undefined // remove the q param
          }
        });
      }

      const viewId = this.getSelectedView?._id;
      Cont3xtService.search({ searchTerm: this.searchTerm, skipCache: this.skipCache, skipChildren: this.skipChildren, tags: this.tags, viewId }).subscribe({
        next: this.handleIntegrationChunk,
        error: (e) => {
          this.error = e;
        },
        complete: () => {
          this.searchComplete = true;
          setTimeout(() => { // clear the loading progress bar after 2 seconds
            if (!this.loading.failed && this.loading.total === this.loading.received) {
              this.$store.commit('RESET_LOADING');
            }
          }, 2000);
        }
      });
    },
    setOverrideOverview (id) {
      this.overrideOverviewId = id;
    },
    hasLinkWithItype (linkGroup) {
      return linkGroup.links.some(link =>
        link.url !== '----------' && link.itypes.includes(this.currentItype)
      );
    },
    hasVisibleLink (linkGroup) {
      return linkGroup.links.some((link, i) =>
        link.url !== '----------' && link.itypes.includes(this.currentItype) && !this.hideLinks[linkGroup._id]?.[i]
      );
    },
    shareLink () {
      let shareLink = window.location.href;
      if (this.$route.query.b !== undefined || this.$route.query.q !== undefined) {
        // share link is given submit=y query param (only if some search parameter exists)
        const allSharedQueryParams = { ...this.$route.query, submit: 'y' };
        shareLink = `${window.location.origin}/${paramStr(allSharedQueryParams)}`;
      }
      clipboardCopyText(shareLink);
    },
    toggleAllVisibleLinkGroupsCollapse () {
      // if all are collapsed, open them all
      // if even one is open, close them all
      const allCollapsed = this.allVisibleLinkGroupsCollapsed;
      for (const lg of this.visibleLinkGroups) {
        this.collapsedLinkGroups[lg._id] = !allCollapsed;
      }
    },
    generateReport () {
      if (!this.searchComplete) { return; }

      const a = document.createElement('a');
      const file = new Blob([JSON.stringify(this.results, false, 2)], { type: 'application/json' });
      a.href = URL.createObjectURL(file);
      a.download = `${new Date().toISOString()}_${this.searchTerm}.json`;
      a.click();
      URL.revokeObjectURL(a.href);
    },
    /* result tree navigation/manipulation --------------------------------- */
    navigateToResultNode (indicatorId) {
      // scroll and set active to the indicator node with this id
      this.activeIndicatorId = indicatorId;
      this.activeSource = undefined;
      // handled in BaseIType component with the corresponding indicatorId
      this.$store.commit('SET_INDICATOR_ID_TO_FOCUS', indicatorId);
    },
    navigateUpResultTree () {
      // proceed to the node that is visually above our current selection
      const resultDisplayIndex = this.preOrderVisibleIndicators.indexOf(this.activeIndicatorId);
      if (resultDisplayIndex > 0) {
        this.navigateToResultNode(this.preOrderVisibleIndicators[resultDisplayIndex - 1]);
      }
    },
    navigateDownResultTree () {
      // proceed to the node that is visually below our current selection
      const resultDisplayIndex = this.preOrderVisibleIndicators.indexOf(this.activeIndicatorId);
      if (resultDisplayIndex >= 0 && resultDisplayIndex < this.preOrderVisibleIndicators.length - 1) {
        this.navigateToResultNode(this.preOrderVisibleIndicators[resultDisplayIndex + 1]);
      }
    },
    navigateLeftResultTree () {
      // if the node is collapsible and not collapsed, collapse it--otherwise, go to the parent
      if (this.nodeIsCollapsable(this.activeIndicatorId) && !this.getCollapsedIndicatorNodeMap[this.activeIndicatorId]) {
        this.$store.commit('TOGGLE_INDICATOR_NODE_COLLAPSE', this.activeIndicatorId);
      } else {
        const parentId = indicatorParentId(this.activeIndicatorId);
        if (parentId) { this.navigateToResultNode(parentId); }
      }
    },
    navigateRightResultTree () {
      // if the node is collapsed, expand it--otherwise, go to first child, if there is one
      if (!this.nodeIsCollapsable(this.activeIndicatorId)) { return; }

      if (this.getCollapsedIndicatorNodeMap[this.activeIndicatorId]) {
        this.$store.commit('TOGGLE_INDICATOR_NODE_COLLAPSE', this.activeIndicatorId);
      } else {
        this.navigateDownResultTree();
      }
    },
    nodeIsCollapsable (indicatorId) {
      return this.nodeForIndicatorId(indicatorId).children.length > 0;
    },
    nodeForIndicatorId (indicatorId) {
      const localId = localIndicatorId(indicatorFromId(indicatorId));
      return this.getIndicatorGraph[localId];
    },
    /* helpers ------------------------------------------------------------- */
    updateData (chunk) {
      if (chunk.purpose !== 'data') {
        // error/fail, so we stop buffering, else it would continue forever!
        this.$store.commit('SET_RENDERING_CARD', false);
      }

      if (chunk.purpose === 'fail') {
        // we don't want to overwrite good data with a failure
        this.error = this.$t('cont3xt.search.refreshFailed');
        return;
      }
      // handle purpose:data and purpose:error
      this.handleIntegrationChunk(chunk);
    },
    filterLinks (searchTerm) {
      if (!searchTerm) { return; }

      const query = searchTerm.toLowerCase();

      for (const group of this.getLinkGroups) {
        this.hideLinks[group._id] = {};
        for (let i = 0; i < group.links.length; i++) {
          const match = group.links[i].name.toString().toLowerCase().match(query);
          if (!match || match.length <= 0) {
            this.hideLinks[group._id][i] = true;
          }
        }
      }
    },
    setViewByQueryParam (viewParam) {
      const removeViewParam = () => {
        this.$router.push({ query: { ...this.$route.query, view: undefined } });
      };

      if (typeof viewParam !== 'string' || viewParam === '') {
        console.log(`WARNING -- Invalid view '${viewParam}' from query parameter... defaulting to current integrations.`);
        removeViewParam();
        return;
      }
      // first check if the parameter is an existing view id
      for (const view of this.getAllViews) {
        if (viewParam === view._id) {
          this.$store.commit('SET_SELECTED_VIEW', view);
          this.$store.commit('SET_SELECTED_INTEGRATIONS', view.integrations);
          return;
        }
      }
      // if not an id, check if the parameter is an exact match for an existing view name
      for (const view of this.getAllViews) {
        if (viewParam === view.name) {
          this.$store.commit('SET_SELECTED_VIEW', view);
          this.$store.commit('SET_SELECTED_INTEGRATIONS', view.integrations);
          return;
        }
      }
      console.log(`WARNING -- View '${viewParam}' specified by query parameter was not found... defaulting to current integrations.`);
      removeViewParam();
    },
    shouldSubmitImmediately () {
      const submitParam = this.$route.query.submit;
      return (submitParam === 'y' || submitParam === 'yes' ||
          submitParam === 't' || submitParam === 'true');
    }
  },
  beforeUnmount () {
    this.$store.commit('RESET_LOADING');

    // clear results/selections from the store (so the current search is not presented when the user returns)
    this.$store.commit('CLEAR_CONT3XT_RESULTS');
    this.activeSource = undefined;
    this.activeIndicatorId = undefined;
  }
};
</script>

<style scoped>
.rocket-fly {
  animation: rocket-fly 0.82s cubic-bezier(0.36, 0.07, 0.19, 0.97) both;
  transform: translate(0, 0);
}

@keyframes rocket-fly {
  50% {
    transform: translate(30px, -30px);
  }
  51% {
    transform: translate(-30px, 30px);
  }
  100% {
    transform: translate(0, 0);
  }
}

.rocket-shake {
  animation: rocket-shake 0.82s cubic-bezier(0.36, 0.07, 0.19, 0.97) both;
  transform: translateX(0);
  rotate: 0;
}

@keyframes rocket-shake {
  20% { transform: translateX(3px); rotate: 2deg; }
  40% { transform: translateX(-4px); rotate: -3deg; }
  60% { transform: translateX(5px); rotate: 4deg; }
  80% { transform: translateX(-4px); rotate: -3deg; }
  100% { transform: translateX(0); rotate: 0deg; }
}

.cont3xt-search-btn {
  width: 148px;
  overflow: hidden;
}

.search-nav {
  padding: 16px 16px 0 16px;
  margin-top: 50px !important;
}

.cont3xt-welcome .well {
  border-radius: 6px;
  background-color: rgb(var(--v-theme-surface-well));
  border: 1px solid rgb(var(--v-theme-surface-well-border));
  overflow-x: hidden;
}
/* better text-wrapping on the welcome screen for browsers that support it */
/*noinspection CssInvalidPropertyValue*/
.cont3xt-welcome .well h1, .cont3xt-welcome .well p {
  text-wrap: balance;
}

.cont3xt-welcome h1 {
  font-size: 3.5rem;
  font-weight: 300;
}

.cont3xt-welcome p {
  font-weight: 300;
  font-size: 1.25rem;
}

.cont3xt-welcome a {
  font-weight: 400;
}

.cont3xt-welcome-text {
  font-size: 1.25rem;
  font-weight: 300;
}

/* scroll to top btn for integration results */
.to-top-btn, .to-top-btn:hover {
  z-index: 99;
  right: 8px;
  bottom: 0;
  position: absolute;
  color: rgb(var(--v-theme-info));
}

.link-group-card-handle {
  height: 0;
  top: 0.5rem;
  z-index: 2;
  float: right;
  right: 1rem;
  position: relative;
}

/* enter icon for search/refresh button to be displayed on shift hold */
.enter-icon > .enter-arm {
  top: -2px;
  right: 6px;
  width: 3px;
  height: 9px;
  position: relative;
  display: inline-block;
  background-color: #FFF;
}

.cont3xt-result-grid-container {
  flex-grow: 1;
  overflow: hidden;
  padding-inline: 0.5rem;
}

.cont3xt-result-grid {
  display: grid;
  grid-template-columns: 25% 1fr 33%;
  width: 100%;
  height: 100%;
  overflow: hidden;
}

.indicator-tree-pane, .result-card-pane, .result-card-pane-expanded, .link-group-pane {
  display: flex;
  flex-direction: column;
  overflow: hidden;
  height: 100%;
}

.indicator-tree-pane {
  grid-column: 1;
  overflow-y: scroll;
}

.result-card-pane {
  grid-column: 2;
}

.result-card-pane-expanded {
  grid-column: 2 / span 2;
}

.link-group-pane {
  grid-column: 3;
}

.pane-scroll-content {
  flex-grow: 1;
  overflow-y: auto;
  overflow-x: auto;
  width: 100%;
  padding-inline: 0.5rem;
}
</style>

<style>
/* scroll the integration select dropdown */
.integration-select > ul {
  width: 200px;
  overflow: scroll;
  max-height: 300px;
}
/* condense the dropdown items */
.integration-select .dropdown-item,
.integration-select .custom-control {
  font-size: 0.8rem;
  padding: 0.1rem 0.5rem;
}

.link-group-panel-stub {
  border-top-left-radius: 5px;
}
.link-group-panel-shadow {
  background-color: rgb(var(--v-theme-surface-panel));
  -webkit-box-shadow: -2px 0 1rem 0 rgba(0, 0, 0, 0.175) !important;
  box-shadow: -2px 0 1rem 0 rgba(0, 0, 0, 0.175) !important;
}
.search-query-shortcut { /* exactly fits the space of magnify icon */
  font-size: 20px;
  width: 24px !important;
  text-align: center;
}
</style>
