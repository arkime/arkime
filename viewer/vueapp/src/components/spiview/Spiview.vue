<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <page-layout class="spiview-page">
    <template #chrome>
      <ArkimeCollapsible>
        <div class="page-toolbar">
          <!-- search navbar -->
          <arkime-search
            @change-search="changeSearch"
            :num-matching-sessions="filtered" /> <!-- /search navbar -->

          <!-- info navbar -->
          <div class="d-flex align-center info-nav mx-1 gap-2 page-subnav page-subnav--tall">
            <div v-if="!dataLoading">
              <!-- field config save button -->
              <v-menu
                :close-on-content-click="false"
                location="bottom start"
                @after-enter="focusSaveName">
                <template #activator="{ props: activatorProps }">
                  <v-btn
                    v-bind="activatorProps"
                    variant="flat"
                    size="large"
                    color="secondary"
                    class="field-config-trigger">
                    <v-icon icon="mdi-view-column" />
                    <v-tooltip
                      activator="parent"
                      location="right">
                      {{ $t('spiview.spiViewFieldConfigTip') }}
                    </v-tooltip>
                  </v-btn>
                </template>
                <v-list
                  density="compact"
                  class="field-config-list">
                  <div class="px-2 py-1">
                    <div class="arkime-input-group">
                      <input
                        ref="fieldConfigNameInput"
                        @click.stop
                        maxlength="30"
                        type="text"
                        class="arkime-input-control"
                        v-model="newFieldConfigName"
                        :placeholder="$t('spiview.newConfigPlaceholder')"
                        @keydown.enter.stop.prevent="saveFieldConfiguration">
                      <v-btn
                        :aria-label="$t('common.save')"
                        variant="flat"
                        size="small"
                        density="comfortable"
                        icon
                        class="arkime-input-append-btn"
                        :style="secondaryBtnStyle"
                        :disabled="!newFieldConfigName"
                        @click.stop.prevent="saveFieldConfiguration">
                        <v-icon icon="mdi-content-save" />
                        <v-tooltip
                          activator="parent"
                          location="right">
                          {{ $t('spiview.spiViewFieldConfigSaveTip') }}
                        </v-tooltip>
                      </v-btn>
                    </div>
                  </div>
                  <v-divider />
                  <v-list-item
                    key="config-default"
                    @click.stop.prevent="loadFieldConfiguration(-1)">
                    {{ $t('spiview.arkimeDefault') }}
                    <v-tooltip
                      activator="parent"
                      location="end">
                      {{ $t('spiview.spiViewConfigDefaultTip') }}
                    </v-tooltip>
                  </v-list-item>
                  <v-list-item
                    v-for="(config, key) in fieldConfigs"
                    :key="config.name"
                    @click.self.stop.prevent="loadFieldConfiguration(key)">
                    <div
                      class="d-flex align-center w-100"
                      @click.self="loadFieldConfiguration(key)">
                      <v-icon
                        v-if="config.shared"
                        icon="mdi-account-multiple"
                        size="small"
                        class="me-1 flex-grow-0"
                        :id="`sharedSpiConfig-${config.id}`" />
                      <v-tooltip
                        v-if="config.shared"
                        :activator="`#sharedSpiConfig-${config.id}`">
                        {{ $t('common.sharedTip', { creator: config.creator }) }}
                      </v-tooltip>
                      <span
                        class="flex-grow-1"
                        @click="loadFieldConfiguration(key)">
                        {{ config.name }}
                      </span>
                      <v-btn
                        v-if="config.canEdit"
                        :id="`updateFieldConfig${key}`"
                        color="warning"
                        variant="flat"
                        size="small"
                        density="comfortable"
                        icon
                        class="ms-1"
                        :aria-label="$t('common.save')"
                        @click.stop.prevent="updateFieldConfiguration(config)">
                        <v-icon icon="mdi-content-save" />
                        <v-tooltip
                          :activator="`[id='updateFieldConfig${key}']`"
                          location="end">
                          {{ $t('spiview.spiViewFieldConfigUpdateTip') }}
                        </v-tooltip>
                      </v-btn>
                      <v-btn
                        v-if="config.canDelete"
                        color="error"
                        variant="flat"
                        size="small"
                        density="comfortable"
                        icon
                        class="ms-1"
                        :aria-label="$t('common.delete')"
                        @click.stop.prevent="deleteFieldConfiguration(config)">
                        <v-icon icon="mdi-trash-can-outline" />
                      </v-btn>
                    </div>
                  </v-list-item>
                </v-list>
                <v-alert
                  v-if="fieldConfigError"
                  density="compact"
                  variant="tonal"
                  type="error"
                  class="ma-1">
                  {{ fieldConfigError }}
                </v-alert>
                <v-alert
                  v-if="fieldConfigSuccess"
                  density="compact"
                  variant="tonal"
                  type="success"
                  class="ma-1">
                  {{ fieldConfigSuccess }}
                </v-alert>
              </v-menu> <!-- /field config save button -->
            </div>
            <div class="info-nav-count">
              <strong
                class="text-theme-accent"
                v-if="!dataLoading && !error && filtered !== undefined">
                {{ $t('common.showingAllTip', { count: commaString(filtered), total: commaString(total) }) }}
              </strong>
            </div>
            <div
              v-if="dataLoading"
              class="info-nav-loading">
              <v-icon
                icon="mdi-loading"
                size="small"
                class="mdi-spin" />&nbsp;
              <em>
                {{ $t('common.loading') }}
              </em>
              <v-btn
                :class="{'disabled-aggregations':disabledAggregations}"
                color="warning"
                variant="flat"
                size="large"
                class="ms-2"
                @click="cancelLoading">
                <v-icon
                  icon="mdi-cancel"
                  class="me-1" />
                {{ $t('common.cancel') }}
              </v-btn>
            </div>
          </div> <!-- /info navbar -->
        </div>

        <!-- warning navbar -->
        <div
          class="text-theme-accent"
          v-if="staleData && !dataLoading">
          <v-icon icon="mdi-alert" />&nbsp;<span v-html="$t('spiview.cancelWarningHtml')" />
          <v-icon
            icon="mdi-close"
            class="cursor-pointer"
            @click="staleData = false" />
        </div> <!-- /warning navbar -->
      </ArkimeCollapsible>
      <!-- pinned visualizations land here (teleported from below) -->
      <div id="viz-pin-anchor" />
    </template>

    <!-- visualizations: pinned = chrome row above the scroll container,
         unpinned = scrolls away with the content -->
    <teleport
      defer
      to="#viz-pin-anchor"
      :disabled="!stickyViz">
      <arkime-visualizations
        v-if="mapData && graphData && showToolBars"
        :primary="true"
        :map-data="mapData"
        :graph-data="graphData"
        @fetch-map-data="fetchVizData"
        @spanning-change="issueQueries"
        :timeline-data-filters="timelineDataFilters" />
    </teleport> <!-- /visualizations -->

    <div class="spiview-content me-1 ms-1">
      <!-- page error -->
      <arkime-error
        v-if="error"
        :message="error"
        class="mt-2 mb-2" /> <!-- /page error -->

      <!-- spiview panels -->
      <div role="tablist">
        <div
          class="spi-card mb-1"
          v-for="category in categoryList"
          :key="category">
          <header
            class="spi-card-header pt-1 pb-1 ps-2 pe-2 cursor-pointer"
            :class="{ collapsed: !categoryObjects[category].isopen }"
            @click="toggleCategory(category)">
            <strong class="category-title">
              {{ category }}
            </strong>
            <v-icon
              icon="mdi-minus"
              class="when-opened mt-2" />
            <v-icon
              icon="mdi-plus"
              class="when-closed mt-2" />
            <v-icon
              icon="mdi-loading"
              size="small"
              class="mdi-spin mt-1 me-1"
              v-if="categoryObjects[category].loading" />
            <span v-if="!categoryObjects[category].loading">
              <v-btn
                variant="flat"
                size="small"
                density="comfortable"
                class="me-1"
                :style="secondaryBtnStyle"
                :title="$t('spiview.loadAllTip')"
                @click.stop.prevent="toggleAllValues(category, true)">
                {{ $t('spiview.loadAll') }}
              </v-btn>
              <v-btn
                variant="flat"
                size="small"
                density="comfortable"
                class="me-1"
                :style="primaryBtnStyle"
                :title="$t('spiview.unloadAllTip')"
                @click.stop.prevent="toggleAllValues(category, false)">
                {{ $t('spiview.unloadAll') }}
              </v-btn>
            </span>
            <span
              v-if="categoryObjects[category].protocols"
              class="">
              <span
                v-for="(value, key) in categoryObjects[category].protocols"
                :key="key"
                @click.stop
                class="protocol-value">
                <strong>
                  <arkime-session-field
                    :field="{dbField:'ipProtocol', exp:'protocols', type:'lotermfield', group:'general', transform:'ipProtocolLookup'}"
                    :expr="'protocols'"
                    :value="key"
                    :pull-left="true"
                    :parse="false"
                    :session-btn="true" />
                </strong>
                <sup>({{ commaString(value) }})</sup>
              </span>
            </span>
          </header>
          <div
            v-show="categoryObjects[category].isopen"
            :id="category"
            class="spi-card-body">
            <!-- toggle buttons -->
            <div
              class="btn-drawer mt-1 me-1 ms-1"
              :ref="category + '-btn-drawer'">
              <div class="btn-container">
                <transition-group
                  name="fade-list"
                  tag="span">
                  <input
                    key="search-input"
                    type="text"
                    class="arkime-input-control d-inline me-2 spi-cat-search"
                    :placeholder="$t('spiview.searchCatPlaceholder')"
                    @input="debouncedFilterFields(category, $event.target.value)">
                  <span
                    class="small"
                    key="no-results"
                    v-if="!categoryObjects[category].fields.length">
                    <v-icon icon="mdi-alert-circle" />&nbsp;
                    {{ $t('spiview.noResults') }}
                  </span>
                  <template v-if="categoryObjects[category].spi">
                    <span
                      class="small"
                      key="no-fields"
                      v-if="categoryObjects[category].filteredFields && !categoryObjects[category].filteredFields.length">
                      <v-icon icon="mdi-alert-circle" />&nbsp;
                      {{ $t('spiview.noResults') }}
                    </span>
                    <span
                      v-for="field in categoryObjects[category].filteredFields"
                      :key="field.dbField"
                      :id="`spiViewField-${field.dbField}`"
                      class="me-1 mb-1 field-dropdown"
                      :class="{'is-active':isFieldActive(category, field)}">
                      <button
                        type="button"
                        class="field-dropdown-label"
                        @click="toggleSpiData(field, true, true)">
                        {{ field.friendlyName }}
                      </button>
                      <v-menu location="bottom end">
                        <template #activator="{ props: activatorProps }">
                          <button
                            v-bind="activatorProps"
                            type="button"
                            class="field-dropdown-caret">
                            <v-icon icon="mdi-menu-down" />
                          </button>
                        </template>
                        <v-list density="compact">
                          <v-list-item @click="exportUnique(field.dbField, 0)">
                            {{ $t('sessions.exportUnique', { name: field.friendlyName }) }}
                          </v-list-item>
                          <v-list-item @click="exportUnique(field.dbField, 1)">
                            {{ $t('sessions.exportUniqueCounts', { name: field.friendlyName }) }}
                          </v-list-item>
                          <v-list-item @click="openSpiGraph(field.dbField)">
                            {{ $t('sessions.openSpiGraph', { name: field.friendlyName }) }}
                          </v-list-item>
                          <field-actions
                            :separator="true"
                            :expr="field.exp" />
                        </v-list>
                      </v-menu>
                      <v-tooltip :activator="`[id='spiViewField-${field.dbField}']`">{{ field.help }}</v-tooltip>
                    </span>
                  </template>
                </transition-group>
              </div>
              <div
                class="text-center btn-drawer-toggle cursor-pointer"
                @click="toggleBtnDrawer(category + '-btn-drawer')">
                <v-icon
                  icon="mdi-chevron-double-up"
                  class="when-opened mt-2" />
                <v-icon
                  icon="mdi-chevron-double-down"
                  class="when-closed mt-2" />
              </div>
            </div> <!-- toggle buttons -->
            <div
              v-if="categoryObjects[category].spi"
              class="mt-3">
              <!-- spiview field -->
              <transition-group
                :name="spiviewFieldTransition"
                tag="span">
                <template
                  v-for="(value, key) in categoryObjects[category].spi"
                  :key="key">
                  <div
                    v-if="value.active"
                    class="spi-buckets pe-1 ps-1 pb-1">
                    <!-- spiview field label button -->
                    <v-menu location="bottom start">
                      <template #activator="{ props: activatorProps }">
                        <button
                          v-bind="activatorProps"
                          type="button"
                          class="field-dropdown-label me-2">
                          {{ value.field.friendlyName }}
                          <v-icon
                            icon="mdi-menu-down"
                            class="ms-1" />
                        </button>
                      </template>
                      <v-list density="compact">
                        <v-list-item @click="toggleSpiData(value.field, true, true)">
                          {{ $t('spiview.hideField', { name: value.field.friendlyName }) }}
                        </v-list-item>
                        <v-list-item @click="exportUnique(value.field.dbField, 0)">
                          {{ $t('sessions.exportUnique', { name: value.field.friendlyName }) }}
                        </v-list-item>
                        <v-list-item @click="exportUnique(value.field.dbField, 1)">
                          {{ $t('sessions.exportUniqueCounts', { name: value.field.friendlyName }) }}
                        </v-list-item>
                        <v-list-item @click="openSpiGraph(value.field.dbField)">
                          {{ $t('sessions.openSpiGraph', { name: value.field.friendlyName }) }}
                        </v-list-item>
                        <v-list-item @click="pivot(value)">
                          {{ $t('sessions.pivotOn', { name: value.field.friendlyName }) }}
                        </v-list-item>
                        <field-actions
                          :separator="true"
                          :expr="value.field.exp" />
                      </v-list>
                    </v-menu> <!-- /spiview field label button -->
                    <!-- spiview field data -->
                    <span v-if="value && value.value && value.value.buckets">
                      <span
                        v-for="bucket in value.value.buckets"
                        :key="bucket.key">
                        <span
                          v-if="bucket.key || bucket.key === 0"
                          class="small spi-bucket me-1 no-wrap">
                          <arkime-session-field
                            :field="value.field"
                            :value="bucket.key"
                            :expr="value.field.exp"
                            :parse="true"
                            :pull-left="true"
                            :session-btn="true" />
                          <sup>({{ commaString(bucket.doc_count) }})</sup>
                        </span>
                      </span>
                    </span>
                    <!-- /spiview field data -->
                    <!-- spiview no data -->
                    <em
                      class="small"
                      v-if="!value.loading && !value.error && (!value.value || !value.value.buckets.length)">
                      {{ $t('spiview.noDataField') }}
                      <span v-if="canceled && !value.value">
                        {{ $t('spiview.requestCanceled') }}
                      </span>
                    </em> <!-- /spiview no data -->
                    <!-- spiview field more/less values -->
                    <a
                      v-if="value.count && value.count > 100 && value.value && value.value.buckets && value.value.buckets.length && value.value.buckets.length >= 100"
                      @click="showValues(value, false, value.value.buckets.length)"
                      class="spiview-more-less-link cursor-pointer">
                      {{ $t('common.less') }}
                    </a>
                    <a
                      v-if="value && value.value && value.value.doc_count_error_upper_bound < value.value.sum_other_doc_count"
                      @click="showValues(value, true, value.value.buckets.length)"
                      class="spiview-more-less-link cursor-pointer">
                      {{ $t('common.more') }}
                    </a> <!-- /spiview field more/less values -->
                    <!-- spiview field loading -->
                    <v-icon
                      icon="mdi-loading"
                      class="mdi-spin"
                      v-if="value.loading" /> <!-- /spiview field loading -->
                    <!-- spiview field error -->
                    <span
                      v-if="value.error && !error"
                      class="text-danger ms-2">
                      <v-icon icon="mdi-alert" />&nbsp;
                      {{ value.error }}
                    </span> <!-- /spiview field error -->
                  </div>
                </template> <!-- /spiview field -->
              </transition-group>
            </div>
          </div>
        </div>
      </div> <!-- /spiview panels -->
    </div>
  </page-layout>
</template>

<script>
// services
import SessionsService from '../sessions/SessionsService';
import ConfigService from '../utils/ConfigService';
import FieldService from '../search/FieldService';
import UserService from '../users/UserService';
import { createLayoutService } from '../users/ShareableService';

const SpiviewLayoutService = createLayoutService('spiviewLayout');
import SpiviewService from './SpiviewService';
// internal components
import ArkimeError from '../utils/Error.vue';
import ArkimeSearch from '../search/Search.vue';
import ArkimeVisualizations from '../visualizations/Visualizations.vue';
import ArkimeCollapsible from '../utils/CollapsibleWrapper.vue';
import PageLayout from '../utils/PageLayout.vue';
import FieldActions from '../sessions/FieldActions.vue';
import { commaString, searchFields, buildListExpression } from '@common/vueFilters.js';
import { resolveMessage } from '@common/resolveI18nMessage';
// import utils
import Utils from '../utils/utils';

const defaultSpi = 'destination.ip:100,protocol:100,source.ip:100';

let newQuery = true;
let openedCategories = false;

// object to store loading categories and how many fields are loading within
let categoryLoadingCounts = {};

// save currently executing promises - need to track multiple for proper cancellation
let pendingPromises = [];

// drops every request in flight: its fetch, and the search it started (the
// server registered it under the cancelId, so it doesn't run to completion)
function abortPending (reason) {
  const pending = pendingPromises;
  pendingPromises = [];
  for (const pendingPromise of pending) {
    if (!pendingPromise?.controller) { continue; }
    pendingPromise.controller.abort(reason);
    ConfigService.cancelEsTask(pendingPromise.cancelId).catch(() => {}); // best effort
  }
}

let timeout;

export default {
  name: 'Spiview',
  components: {
    ArkimeError,
    ArkimeSearch,
    ArkimeVisualizations,
    ArkimeCollapsible,
    PageLayout,
    FieldActions
  },
  data: function () {
    return {
      error: '',
      canceled: false,
      loading: true,
      dataLoading: true,
      loadingVisualizations: true,
      staleData: undefined,
      total: 0,
      filtered: 0,
      fieldConfigs: undefined,
      graphData: undefined,
      mapData: undefined,
      categoryList: [],
      categoryObjects: {},
      spiQuery: this.$route.query.spi,
      // field config vars
      newFieldConfigName: '',
      fieldConfigError: '',
      fieldConfigSuccess: '',
      spiviewFieldTransition: '',
      // Arkime theme-color v-btn styles. Vuetify :color can't take CSS vars.
      primaryBtnStyle: {
        backgroundColor: 'rgb(var(--v-theme-primary))',
        color: 'rgb(var(--v-theme-button-fg))'
      },
      secondaryBtnStyle: {
        backgroundColor: 'rgb(var(--v-theme-secondary))',
        color: 'rgb(var(--v-theme-button-fg))'
      }
    };
  },
  computed: {
    query: function () {
      return {
        facets: 1,
        date: this.$store.state.timeRange,
        startTime: this.$store.state.time.startTime,
        stopTime: this.$store.state.time.stopTime,
        bounding: this.$route.query.bounding || 'last',
        interval: this.$route.query.interval || 'auto',
        spanning: this.$route.query.spanning === 'true' ? true : undefined,
        view: this.$route.query.view || undefined,
        expression: this.$store.state.expression || undefined,
        cluster: this.$route.query.cluster || undefined
      };
    },
    user: function () {
      return this.$store.state.user;
    },
    timelineDataFilters: function () {
      const filters = this.user.settings.timelineDataFilters;
      return filters.map(i => FieldService.getField(i));
    },
    showToolBars: function () {
      return this.$store.state.showToolBars;
    },
    stickyViz: function () {
      return this.$store.state.stickyViz;
    },
    fields: function () {
      return this.$store.state.fieldsArr;
    },
    disabledAggregations: function () {
      return this.$store.state.disabledAggregations;
    }
  },
  watch: {
    '$store.state.stickyViz': function () {
      // pin toggle teleports the viz between chrome and scroll content;
      // charts/map cache geometry, so nudge their resize handling
      this.$nextTick(() => window.dispatchEvent(new Event('resize')));
    },
    '$store.state.fetchGraphData': function (value) {
      if (value) { this.fetchGraphData(); }
    }
  },
  mounted: function () {
    if (!this.spiQuery) { // there's no list of fields in the url params
      // so get what's saved in the db
      UserService.getPageConfig('spiview').then((response) => {
        // fieldConfigs are shareables now, issueQueries loads them
        this.spiQuery = response.spiviewFields.visibleFields || defaultSpi;
        this.issueQueries(true);
      }).catch((error) => {
        this.spiQuery = defaultSpi;
        this.issueQueries();
      });
    } else {
      this.issueQueries();
    }

    ConfigService.getFieldActions();
  },
  methods: {
    commaString,
    /* exposed page functions ---------------------------------------------- */
    /**
     * Filters field buttons by the search filter
     * @param {string} categoryName The name (key) of the category to filter fields
     * @param {string} searchFilter The string to search for in fields
     */
    /* Whether a field's spi data is currently being shown for the
       given category. Drives the .is-active class on field-dropdown
       triggers in the btn-drawer. */
    isFieldActive: function (categoryName, field) {
      const slot = this.categoryObjects[categoryName]?.spi?.[field.dbField];
      return !!(slot && slot.active);
    },
    updateFilteredFields: function (categoryName, searchFilter) {
      const category = this.categoryObjects[categoryName];
      let fields = category.fields;

      fields = searchFields(searchFilter, fields);
      fields = this.sortFields(fields);

      this.categoryObjects[categoryName].filteredFields = fields;
    },
    /* 400ms-debounced wrapper used by the per-category search input. */
    debouncedFilterFields: function (categoryName, searchFilter) {
      if (this._filterTimers === undefined) { this._filterTimers = {}; }
      if (this._filterTimers[categoryName]) { clearTimeout(this._filterTimers[categoryName]); }
      this._filterTimers[categoryName] = setTimeout(() => {
        this.updateFilteredFields(categoryName, searchFilter);
      }, 400);
    },
    /**
     * Toggles the view of field spi data by updating the active state
     * or fetching new spi data as necessary
     * Also updates the spi query parameter in the url
     * @param {object} field      The field to get spi data for
     * @param {bool} issueQuery   Whether to issue query for the data
     * @param {bool} saveFields   Whether to save the visible fields
     * @param {bool} updateQuery  Whether to update the spi query parameter
     *                            (false lets callers batch the update)
     * @returns {string} spiQuery The query string for the toggled on fields
     *                            e.g. 'lp:200,fp:100'
     */
    toggleSpiData: function (field, issueQuery, saveFields, updateQuery = true) {
      field.active = !field.active;

      let spiData;
      if (this.categoryObjects[field.group].spi) {
        spiData = this.categoryObjects[field.group].spi[field.dbField];
      }

      let addToQuery = false;
      let spiQuery = '';

      if (spiData) { // spi data exists, so we need to toggle active state
        spiData.active = !spiData.active;
        addToQuery = spiData.active;
        // if spiData was not populated with a value and it's now active
        // we need to show get the spi data from the server
        if (!spiData.value && spiData.active) { this.getSingleSpiData(field); }
      } else { // spi data doesn't exist, so fetch it
        addToQuery = true;
        if (issueQuery) { this.getSingleSpiData(field); }
      }

      // update spi query parameter by adding or removing field id
      if (addToQuery) {
        spiQuery = `${field.dbField}:100`;
        if (updateQuery) {
          if (this.spiQuery && this.spiQuery !== '') {
            this.spiQuery += ',';
          }
          this.spiQuery += spiQuery;
        }
      } else if (updateQuery) {
        const spiParamsArray = this.spiQuery.split(',');
        for (let i = 0, len = spiParamsArray.length; i < len; ++i) {
          if (spiParamsArray[i].includes(field.dbField)) {
            spiParamsArray.splice(i, 1);
            break;
          }
        }
        this.spiQuery = spiParamsArray.join(',');
      }

      // save field state if method was invoked from field button click
      if (saveFields) { this.saveFieldState(); }

      return spiQuery;
    },
    /* Cancels the loading of all server requests */
    cancelLoading: function () {
      abortPending(this.$t('common.youCanceledSearch'));

      this.canceled = true; // indicate cancellation for future requests
      this.dataLoading = false;
      this.staleData = newQuery;

      // set loading to false for all categories and fields
      for (const key in this.categoryObjects) {
        const cat = this.categoryObjects[key];
        cat.loading = false;
        if (cat.spi) {
          for (const field in cat.spi) {
            cat.spi[field].loading = false;
          }
        }
      }
    },
    /**
     * Saves the open categories to spiview-collapsible localStorage
     * @param {string} catName The name of the category
     */
    toggleCategory: function (catName) {
      this.categoryObjects[catName].isopen = !this.categoryObjects[catName].isopen;

      if (localStorage) {
        if (localStorage['spiview-collapsible']) {
          let visiblePanels = localStorage['spiview-collapsible'];
          if (!this.categoryObjects[catName].isopen) {
            const split = visiblePanels.split(',');
            for (let i = 0, len = split.length; i < len; ++i) {
              if (split[i].includes(catName)) {
                split.splice(i, 1);
                break;
              }
            }
            visiblePanels = split.join(',');
          } else if (!visiblePanels.includes(catName)) {
            if (visiblePanels !== '') { visiblePanels += ','; }
            visiblePanels += `${catName}`;
          }

          localStorage['spiview-collapsible'] = visiblePanels;
        } else {
          localStorage['spiview-collapsible'] = catName;
        }
      }
    },
    /**
     * Shows more values for a specific field
     * @param {object} value - The value to get more spi data for
     * @param {bool} more - Whether to display more or less values
     * @param {number} currLen - The current length of the field values
     */
    showValues: function (value, more, currLen) {
      let count;
      const field = value.field;
      if (this.spiQuery.includes(field.dbField) || this.spiQuery.includes(field.dbField2)) {
        // make sure field is in the spi query parameter
        const spiParamsArray = this.spiQuery.split(',');
        for (let i = 0, len = spiParamsArray.length; i < len; ++i) {
          if (spiParamsArray[i].includes(field.dbField) || spiParamsArray[i].includes(field.dbField2)) {
            const spiParam = spiParamsArray[i].split(':');
            if (more) {
              // get the max of the requested length and the actual results length
              // since the results could have been filtered and there are many more results
              spiParam[1] = Math.max(parseInt(spiParam[1]), Math.round(currLen / 100) * 100);
              count = spiParam[1] = spiParam[1] + 100;
            } else {
              // get the min of the requested length and the actual results length
              // since the results could have been filtered and there are many fewer results
              spiParam[1] = Math.min(parseInt(spiParam[1]), Math.round(currLen / 100) * 100);
              count = spiParam[1] = spiParam[1] - 100;
              count = Math.max(count, 100); // min is 100
            }
            spiParamsArray[i] = spiParam.join(':');
            break;
          }
        }
        this.spiQuery = spiParamsArray.join(',');
      }

      value.count = count;

      this.saveFieldState();

      this.getSingleSpiData(field, count);
    },
    /**
     * Show/hide all values for a category
     * @param {string} categoryName The name of the category to toggle values for
     * @param {bool} load           Whether to load (or unload) all values
     */
    toggleAllValues: function (categoryName, load) {
      let query = '';
      const category = this.categoryObjects[categoryName];

      // batch the spi query parameter update: updating it inside
      // toggleSpiData is O(query length) per field, so doing it once per
      // field made toggling a whole category O(n^2)
      const toggledOn = [];
      const toggledOff = new Set();

      for (let i = 0, len = category.fields.length; i < len; ++i) {
        const field = category.fields[i];
        if (category.spi && category.spi[field.dbField]) {
          const spiData = category.spi[field.dbField];
          if ((spiData.active && !load) ||
             (!spiData.active && load)) {
            // the spi data for this field is already visible and we don't want
            // it to be, or it's NOT visible and we want it to be
            const seg = this.toggleSpiData(field, false, false, false);
            if (seg) { toggledOn.push(seg); } else { toggledOff.add(field.dbField); }
          }
        } else if (load) { // spi data doesn't exist in the category
          const seg = this.toggleSpiData(field, false, false, false);
          if (seg) {
            if (query) { query += ','; }
            query += seg;
            toggledOn.push(seg);
          }
        }
      }

      // update the spi query parameter once for all the toggled fields
      if (toggledOn.length) {
        const additions = toggledOn.join(',');
        this.spiQuery = (this.spiQuery && this.spiQuery !== '') ? `${this.spiQuery},${additions}` : additions;
      }
      if (toggledOff.size) {
        this.spiQuery = this.spiQuery.split(',').filter((param) => {
          return !toggledOff.has(param.split(':')[0]);
        }).join(',');
      }

      if (load && query) { this.getSpiData(query); }

      this.saveFieldState();
    },
    toggleBtnDrawer: function (ref) {
      $(this.$refs[ref]).toggleClass('expanded');
    },
    /**
     * Opens a new browser tab containing all the unique values for a given field
     * @param {string} exp  The field id to display unique values for
     * @param {int} counts  Whether to display the unique values with counts (1 or 0)
     */
    exportUnique: function (exp, counts) {
      SessionsService.exportUniqueValues(exp, counts, this.$route.query);
    },
    /**
     * Opens the spi graph page in a new browser tab
     * @param {string} fieldID The field id (dbField) to display spi graph data for
     */
    openSpiGraph: function (fieldID) {
      SessionsService.openSpiGraph(fieldID, this.$route.query);
    },
    /**
     * Opens a new sessions page with a list of values as the search expression
     * @param {object} bucket The bucket of data
     */
    pivot: function (bucket) {
      const fieldExp = bucket.field.exp;

      const values = [];
      for (const val of bucket.value.buckets) {
        values.push(val.key);
      }

      const expression = buildListExpression(fieldExp, values, '==');

      const routeData = this.$router.resolve({
        path: '/sessions',
        query: {
          ...this.$route.query,
          expression
        }
      });

      window.open(routeData.href, '_blank');
    },
    /* Puts the cursor in the name box when the menu opens, autofocus does not
       fire for content mounted later and vuetify claims focus for the menu */
    focusSaveName: function () {
      // vuetify focuses the menu itself after the transition, and the content
      // is visibility:hidden until it finishes, so keep trying for a few
      // frames until the focus actually sticks
      const attempt = (triesLeft) => {
        const input = this.$refs.fieldConfigNameInput;
        if (!input) { return; }
        input.focus();
        input.select();
        if (document.activeElement !== input && triesLeft > 0) {
          requestAnimationFrame(() => attempt(triesLeft - 1));
        }
      };
      this.$nextTick(() => attempt(30));
    },
    /* Saves a custom spiview fields configuration */
    saveFieldConfiguration: function () {
      if (!this.newFieldConfigName) {
        this.fieldConfigError = this.$t('spiview.nameConfigErr');
        return;
      }

      SpiviewLayoutService.create({
        name: this.newFieldConfigName,
        fields: this.spiQuery
      }).then((layout) => {
        if (!this.fieldConfigs) { this.fieldConfigs = []; }
        this.fieldConfigs.push(layout);

        this.newFieldConfigName = null;
        this.fieldConfigsOpen = false;
        this.fieldConfigError = false;
      }).catch((error) => {
        this.fieldConfigError = resolveMessage(error, this.$t);
      });
    },
    /**
     * Loads a previously saved custom spiview fields configuration and
     * reloads the fields
     * If no index is given, loads the default spiview fields
     * @param {int} index The index in the array of the spiview fields configs to load
     */
    loadFieldConfiguration: function (index) {
      if (index === -1) {
        this.spiQuery = defaultSpi;
      } else if (typeof this.fieldConfigs[index].fields !== 'string') {
        // malformed/legacy layout data - fall back rather than crash
        this.fieldConfigError = this.$t('spiview.invalidFieldConfig');
        return;
      } else {
        this.spiQuery = this.fieldConfigs[index].fields;
      }

      this.saveFieldState();
      this.restart();
    },
    /**
     * Deletes a previously saved custom spiview fields configuration
     * @param {object} config The spiview fields config to remove
     */
    deleteFieldConfiguration: function (config) {
      SpiviewLayoutService.delete(config.id).then(() => {
        // re-find the index instead of trusting one captured before this
        // network round trip, since the array can have changed underneath it
        const index = this.fieldConfigs.indexOf(config);
        if (index > -1) { this.fieldConfigs.splice(index, 1); }
        this.fieldConfigError = false;
      }).catch((error) => {
        this.fieldConfigError = resolveMessage(error, this.$t);
      });
    },
    /**
     * Updates a previously saved custom spiview fields configuration
     * @param {object} config The spiview fields config to update
     */
    updateFieldConfiguration: function (config) {
      // only data is sent, so the name and any sharing on it are left alone
      SpiviewLayoutService.update(config.id, { fields: this.spiQuery }).then((layout) => {
        const index = this.fieldConfigs.indexOf(config);
        // the service returns the layout, not an api response, so use our own
        // message rather than trying to resolve one off the object
        if (index > -1) { this.fieldConfigs[index] = layout; }
        this.fieldConfigError = false;
        this.fieldConfigSuccess = this.$t('spiview.configUpdated');
        setTimeout(() => { this.fieldConfigSuccess = ''; }, 5000);
      }).catch((error) => {
        this.fieldConfigError = resolveMessage(error, this.$t);
      });
    },
    /* event functions ----------------------------------------------------- */
    changeSearch: function () {
      newQuery = true;

      if (pendingPromises.length > 0) { // if there are already requests
        this.cancelLoading(); // cancel any current requests
        timeout = setTimeout(() => { // wait for promise abort to complete
          this.getSpiData(this.spiQuery);
        }, 100);
      } else {
        this.getSpiData(this.spiQuery);
      }
    },
    async fetchVizData (graphData) {
      const spiParamsArray = this.spiQuery.split(',');
      let field = spiParamsArray[0].split(':')[0];
      if (!field) { field = 'destination.ip'; }

      const query = this.constructQuery(field, 100);
      query.facets = 1; // Force facets for map/graph data

      const { controller, fetcher } = await this.get(query);
      const vizPromise = { controller, cancelId: query.cancelId };
      pendingPromises.push(vizPromise);

      fetcher.then((response) => {
        // Remove this promise from pending array when it completes
        const index = pendingPromises.indexOf(vizPromise);
        if (index > -1) {
          pendingPromises.splice(index, 1);
        }

        if (response.error) { this.error = resolveMessage(response.error, this.$t); }
        this.mapData = response.map;
        if (graphData) {
          this.graphData = response.graph;
        }

        // Check if all requests are done (for viz data requests)
        if (pendingPromises.length === 0 && this.dataLoading) {
          this.dataLoading = false;
          this.spiviewFieldTransition = 'list';
        }
      }).catch((error) => {
        // Remove this promise from pending array when it fails/is cancelled
        const index = pendingPromises.indexOf(vizPromise);
        if (index > -1) {
          pendingPromises.splice(index, 1);
        }

        this.error = resolveMessage(error, this.$t);

        // Check if all requests are done (for viz data requests)
        if (pendingPromises.length === 0 && this.dataLoading) {
          this.dataLoading = false;
          this.spiviewFieldTransition = 'list';
        }
      });
    },
    fetchGraphData: function () {
      this.mapData = undefined;
      this.graphData = undefined;

      this.fetchVizData(true);
    },
    /* helper functions ---------------------------------------------------- */
    constructQuery: function (dbField, count) {
      return {
        facets: newQuery ? '1' : '0', // Only get facets for initial query for performance
        cancelId: Utils.createRandomString(), // so the search can be canceled in the db
        spi: `${dbField}:${count}`,
        date: this.query.date,
        startTime: this.query.startTime,
        stopTime: this.query.stopTime,
        expression: this.query.expression,
        bounding: this.query.bounding,
        interval: this.query.interval,
        spanning: this.query.spanning,
        view: this.query.view,
        cluster: this.query.cluster
      };
    },
    async get (query) {
      Utils.setFacetsQuery(query, 'spiview');
      // need to reset this because ^ sets it to 1 if forced aggs are on
      query.facets = newQuery ? '1' : '0';

      // set whether map is open on the spiview page
      if (localStorage.getItem('spiview-open-map') === 'true') {
        query.map = true;
      }
      // set whether visualizations are open on the spiview page
      if (localStorage.getItem('spiview-hide-viz') === 'true') {
        query.facets = 0;
      }

      return SpiviewService.get(query);
    },
    issueQueries: function () {
      this.categorizeFields(); // IMPORTANT: kicks off initial query for spi data!
      if (!this.fieldConfigs) { this.getSpiviewFieldConfigs(); }
    },
    categorizeFields: function () {
      this.loading = false;
      this.error = false;
      this.categoryObjects = {};

      for (let i = 0, len = this.fields.length; i < len; ++i) {
        const field = this.fields[i];

        field.active = false;

        if (field.noFacet || field.regex ||
          (field.type && field.type.match(/textfield/))) {
          continue;
        }

        if (this.categoryObjects[field.group]) {
          // already created, just add a new field
          this.categoryObjects[field.group].fields.push(field);
        } else { // create it
          this.categoryObjects[field.group] = {
            fields: [field],
            spi: {}
          };
        }
      }

      // sorted list of categories for the view
      this.categoryList = Object.keys(this.categoryObjects).sort();
      this.categoryList.splice(this.categoryList.indexOf('general'), 1);

      if (this.$constants.SPIVIEW_CATEGORY_ORDER) {
        const catOrder = this.$constants.SPIVIEW_CATEGORY_ORDER.split(',');
        for (let i = catOrder.length - 1; i >= 0; i--) {
          const cat = catOrder[i];
          if (this.categoryList.includes(cat)) {
            this.categoryList.splice(this.categoryList.indexOf(cat), 1);
            this.categoryList.unshift(cat);
          }
        }
      }

      // general always at the top
      this.categoryList.unshift('general');
      for (const category of this.categoryList) {
        this.updateFilteredFields(category, '');
      }

      this.getSpiData(this.spiQuery); // IMPORTANT: queries for spi data!
    },
    getSpiData: function (spiQuery) {
      if (!spiQuery) { return; }

      if (!Utils.checkClusterSelection(this.query.cluster, this.$store.state.esCluster.availableCluster.active, this).valid) {
        pendingPromise = null;
        this.dataLoading = false;
        return;
      }

      // reset loading counts for categories
      categoryLoadingCounts = {};

      this.dataLoading = true;
      this.staleData = false;
      this.canceled = false;
      this.error = false;

      const spiParamsArray = spiQuery.split(',');

      const tasks = [];
      let category;
      // kept in pendingPromises until every field has been requested, so the
      // page doesn't look done between fields; canceling removes it, which
      // stops the fields that haven't been requested yet
      const queue = {};

      // get each field from the spi query parameter and issue
      // a query for one field at a time
      for (let i = 0, len = spiParamsArray.length; i < len; ++i) {
        const param = spiParamsArray[i];
        const split = param.split(':');
        const fieldID = split[0];
        const count = Math.max(split[1], 100); // min is 100
        const field = FieldService.getField(fieldID);

        if (field) {
          category = this.setupCategory(this.categoryObjects, field);

          category.isopen = true; // open the category to display the field
          category.loading = true; // loading is set to false in getSingleSpiData

          // count the number of fields fetched for each category
          this.countCategoryFieldsLoading(category, true);

          const spiData = category.spi[field.dbField];

          field.active = true;
          spiData.active = true;
          spiData.error = false;
          spiData.loading = true;

          // waits for the field's request to finish before the next one starts
          tasks.push(() => {
            if (!pendingPromises.includes(queue)) { return; }
            return this.getSingleSpiData(field, count).then((pending) => pending?.promise);
          });
        }
      }

      if (!openedCategories) { this.openCategories(); }

      if (tasks.length) {
        pendingPromises.push(queue);
        // start processing tasks serially
        this.serial(tasks).then((response) => { // returns the last result in the series
          if (response && response.error) {
            this.error = resolveMessage(response.error, this.$t);
          }
        }).catch((error) => {
          this.error = resolveMessage(error, this.$t);
        }).finally(() => {
          const index = pendingPromises.indexOf(queue);
          if (index > -1) { pendingPromises.splice(index, 1); }

          // Check if all requests are done
          if (pendingPromises.length === 0 && this.dataLoading) {
            this.dataLoading = false;
            this.spiviewFieldTransition = 'list';
          }
        });
      } else {
        // No tasks to process, immediately set loading to false
        this.dataLoading = false;
        if (this.fields) {
          // if we couldn't figure out the fields to request,
          // request the default ones
          this.getSpiData(defaultSpi);
        }
      }
    },
    /**
     * Gets spi data for the specified field and adds it to the category object
     * @param {object} field  The field to get spi data for
     * @param {int} count     The amount of spi data to query for
     */
    async getSingleSpiData (field, count) {
      const category = this.setupCategory(this.categoryObjects, field);
      const spiData = category.spi[field.dbField];

      // don't continue if the active flag is defined and false
      if (spiData.active !== undefined && !spiData.active) { return; }

      if (!count) { count = 100; } // default amount of spi data to retrieve

      spiData.active = true;
      spiData.loading = true;
      spiData.error = false;

      const query = this.constructQuery(field.dbField, count);

      const { controller, fetcher } = await this.get(query);
      const currentPromise = { controller, cancelId: query.cancelId };
      pendingPromises.push(currentPromise);

      // settles when the request is done, so the fields can load one at a time
      currentPromise.promise = fetcher.then((response) => {
        // Remove this promise from pending array when it completes
        const index = pendingPromises.indexOf(currentPromise);
        if (index > -1) {
          pendingPromises.splice(index, 1);
        }

        this.countCategoryFieldsLoading(category, false);

        if (response.error) {
          const errMsg = resolveMessage(response.error, this.$t);
          spiData.error = errMsg;
          if (!this.error) { this.error = errMsg; }
        }

        // only update the requested spi data
        spiData.loading = false;
        spiData.value = response.spi[field.dbField];
        spiData.count = count;

        if (newQuery) { // this data comes back with every request
          // we should show it in the view ASAP (on first request)
          newQuery = false;
          this.mapData = response.map;
          this.graphData = response.graph;
          this.protocols = response.protocols;
          this.total = response.recordsTotal;
          this.filtered = response.recordsFiltered;
          this.loadingVisualizations = false;

          this.updateProtocols();
        }

        // Check if all requests are done
        if (pendingPromises.length === 0 && this.dataLoading) {
          this.dataLoading = false;
          this.spiviewFieldTransition = 'list';
        }
      }).catch((error) => {
        // Remove this promise from pending array when it fails/is cancelled
        const index = pendingPromises.indexOf(currentPromise);
        if (index > -1) {
          pendingPromises.splice(index, 1);
        }

        this.countCategoryFieldsLoading(category, false);

        // display error for the requested spi data
        spiData.loading = false;
        const errMsg = resolveMessage(error, this.$t);
        spiData.error = errMsg;
        if (!this.error && errMsg) { this.error = errMsg; }
        this.loadingVisualizations = false;

        // Check if all requests are done
        if (pendingPromises.length === 0 && this.dataLoading) {
          this.dataLoading = false;
          this.spiviewFieldTransition = 'list';
        }
      });

      return currentPromise;
    },
    /* Gets the spiview field configurations this user can see, theirs plus any
       shared with them. viewOnly is off so edit-shared ones show up too. */
    getSpiviewFieldConfigs: function () {
      SpiviewLayoutService.list().then((configs) => {
        this.fieldConfigs = configs;
      }).catch((error) => {
        this.fieldConfigError = resolveMessage(error, this.$t);
      });
    },
    /**
     * Chains sequential promises together
     * @param {object} tasks          List or map of tasks to complete
     * @returns {promise} prevPromise The previously executed promise
     */
    serial: function (tasks) {
      let prevPromise;

      for (const task of tasks) {
        if (!prevPromise) { // first task
          prevPromise = task();
        } else { // subsequent tasks
          prevPromise = prevPromise.then(task);
        }
      }

      return prevPromise;
    },
    /**
     * Adds and sorts filtered fields for a category
     * Sorts them by active state then friendlyName
     * @param {array} fields The array of fields to sort
     */
    sortFields: function (fields) {
      return fields.sort((a, b) => {
        const bool = (a.active === b.active) ? 0 : a.active ? -1 : 1;
        const str = a.friendlyName.localeCompare(b.friendlyName);

        return bool || str;
      });
    },
    /* opens categories that were opened in a previous session
       should only run once on page load */
    openCategories: function () {
      openedCategories = true;
      for (const key in this.categoryObjects) {
        const category = this.categoryObjects[key];
        category.filteredFields = this.sortFields(category.fields);

        if (localStorage && localStorage['spiview-collapsible']) {
          if (localStorage['spiview-collapsible'].includes(key)) {
            category.isopen = true;
          } else {
            continue;
          }
        }
      }
    },
    /* updates protocols and protocol counts for categories
       should only run when issuing a new query */
    updateProtocols: function () {
      // clean up any old protocols
      for (const c in this.categoryObjects) {
        this.categoryObjects[c].protocols = {};
      }

      for (const key in this.protocols) {
        let category;

        // find the category that the protocol belongs to
        if (this.categoryObjects[key]) {
          category = this.categoryObjects[key];
        } else { // categorize special protocols that don't match category
          if (key === 'tcp' || key === 'udp' || key === 'icmp' || key === 'sctp' || key === 'esp') {
            category = this.categoryObjects.general;
          } else if (key === 'smtp' || key === 'lmtp') {
            category = this.categoryObjects.email;
          }
        }

        if (category) {
          category.protocols[key] = this.protocols[key];
        }
      }
    },
    /* restarts the page with a new query by deactivating unnecessary spi data,
       canceling any pending promises/timeouts, and issuing a new query */
    restart: function () {
      newQuery = true;
      openedCategories = false;
      categoryLoadingCounts = {};

      this.deactivateSpiData(); // hide any removed fields from spi url param

      if (pendingPromises.length > 0) { // if there are already requests
        this.cancelLoading(); // cancel any current requests
        timeout = setTimeout(() => { // wait for promise abort to complete
          this.getSpiData(this.spiQuery);
        }, 100);
      } else {
        this.getSpiData(this.spiQuery);
      }
    },
    /* deactivate spi data that is no longer in url params */
    deactivateSpiData: function () {
      const spiParamsArray = this.spiQuery.split(',');
      for (const key in this.categoryObjects) {
        const category = this.categoryObjects[key];
        for (const k in category.spi) {
          const spiData = category.spi[k];
          if (spiData.active) {
            let inactive = true;
            for (let i = 0, len = spiParamsArray.length; i < len; ++i) {
              // if it exists in spi url param, it's still active
              if (spiParamsArray[i] === k) { inactive = false; }
            }
            // it's no longer in the spi url param, so it's not active
            if (inactive) { spiData.active = false; }
          }
        }
      }
    },
    /**
     * Finds the category that contains the given field and (if necessary) sets
     * it up to display spi data
     * @param {object} catMap     Map of spiview field categories
     * @param {object} field      The field to setup the category for
     * @returns {object} category The updated category that the field belongs to
     */
    setupCategory: function (catMap, field) {
      const category = catMap[field.group];

      category.name = field.group;

      if (!category.spi) { category.spi = {}; }

      if (!category.spi[field.dbField]) {
        category.spi[field.dbField] = { field };
      }

      return category;
    },
    /**
     * Counts category fields that are being loaded so the user can know
     * when there are fields in the category that are loading
     * @param {object} category The category to count
     * @param {bool} increment  Whether to increment or decrement the count
     */
    countCategoryFieldsLoading: function (category, increment) {
      if (increment) {
        if (categoryLoadingCounts[category.name]) {
          ++categoryLoadingCounts[category.name];
        } else {
          categoryLoadingCounts[category.name] = 1;
        }
      } else {
        if (categoryLoadingCounts[category.name] &&
            categoryLoadingCounts[category.name] > 1) {
          --categoryLoadingCounts[category.name];
        } else {
          category.loading = false;
        }
      }
    },
    /* saves the visible fields */
    saveFieldState: function () {
      UserService.saveState({ visibleFields: this.spiQuery }, 'spiview');
    }
  },
  beforeUnmount () {
    // reset state variables
    newQuery = true;
    openedCategories = false;
    categoryLoadingCounts = {};

    if (timeout) { clearTimeout(timeout); }

    abortPending(this.$t('spiview.closingCancelsSearch'));
  }
};
</script>

<style>
/* Field-trigger group — single pill with label + caret reading as one
   button (matches the session info column's clickable-label pattern).
   The split button DOM stays for click-target separation (label =
   toggle, caret = menu) but visually it's one chip. */
.spiview-page .field-dropdown {
  display: inline-flex;
  vertical-align: baseline;
  height: 21px;
  border: 1px solid rgb(var(--v-theme-neutral));
  border-radius: 0.25rem;
  background-color: transparent;
  overflow: hidden;
  cursor: pointer;
}
.spiview-page .field-dropdown-label,
.spiview-page .field-dropdown-caret {
  background-color: transparent;
  color: rgb(var(--v-theme-foreground));
  font-size: 11px;
  font-weight: 600;
  line-height: 19px;
  border: none;
  cursor: pointer;
  white-space: nowrap;
}
.spiview-page .field-dropdown-label {
  padding: 0 4px 0 6px;
  max-width: 160px;
  overflow: hidden;
  text-overflow: ellipsis;
}
.spiview-page .field-dropdown-caret {
  padding: 0 6px 0 0;
}
.spiview-page .field-dropdown:hover {
  background-color: rgb(var(--v-theme-neutral));
  border-color: rgb(var(--v-theme-neutral));
}
.spiview-page .field-dropdown:hover .field-dropdown-label,
.spiview-page .field-dropdown:hover .field-dropdown-caret {
  color: #333;
}
/* "selected/active" highlight on the per-field group */
.spiview-page .field-dropdown.is-active {
  background-color: rgb(var(--v-theme-neutral-light));
  border-color: rgb(var(--v-theme-neutral-dark));
}
.spiview-page .field-dropdown.is-active .field-dropdown-label,
.spiview-page .field-dropdown.is-active .field-dropdown-caret {
  color: rgb(var(--v-theme-foreground));
}

/* Standalone field-dropdown-label inside .spi-buckets (single button
   with caret-icon already inside it). Same visual as the grouped
   chip above. */
.spiview-page .spi-buckets > .field-dropdown-label {
  display: inline-block;
  height: 21px;
  padding: 0 6px;
  font-size: 11px;
  font-weight: 700;
  line-height: 19px;
  background-color: transparent;
  color: rgb(var(--v-theme-foreground));
  border: 1px solid rgb(var(--v-theme-neutral));
  border-radius: 0.25rem;
  cursor: pointer;
}
.spiview-page .spi-buckets > .field-dropdown-label:hover {
  color: #333;
  background-color: rgb(var(--v-theme-neutral));
  border-color: rgb(var(--v-theme-neutral));
}
/* Wider menu for the field-config save/load dropdown so config names
   don't wrap awkwardly. Vuetify teleports the v-list to body, hence
   the global selector. */
.spiview-page-field-config-list,
.field-config-list {
  min-width: 300px;
  max-width: 400px;
}
</style>

<style scoped>
.spiview-page {
  overflow-x: hidden;
}

/* The spi-cat-search input is used standalone (not inside an
   .arkime-input-group). The shared bridge styles it transparently
   inside a group; standalone needs its own visible border. */
.spi-cat-search.arkime-input-control {
  border: 1px solid rgb(var(--v-theme-neutral));
  border-radius: 4px;
  height: 28px;
  padding: 0 8px;
  background-color: rgb(var(--v-theme-background));
}

/* "more / less" toggles inside spiview field cells. */
.spiview-more-less-link {
  color: rgb(var(--v-theme-primary));
  font-size: 0.85rem;
  text-decoration: none;
}
/* the template compiler drops the whitespace between the two links */
.spiview-more-less-link + .spiview-more-less-link {
  margin-left: 0.5rem;
}
.spiview-more-less-link:hover {
  color: rgb(var(--v-theme-primary-dark));
  text-decoration: underline;
}

/* info navbar --------------------- */
.spiview-page .info-nav {
  background-color: rgb(var(--v-theme-quaternary-lightest));
}

.spiview-page .info-nav .info-nav-count {
  font-size: 0.85rem;
  font-weight: 400;
}

/* spiview content ----------------- */
.spiview-page > .spiview-content {
  padding-top: 10px;
}

/* panels -------------------------- */
/* Replacement for b-card / b-card-header / b-card-body. Plain native
   elements styled like a bordered card with a clickable header.
   --color-gray-light is theme-aware (subtle on light, mid on dark),
   matching the rest of viewer's bordered components (Settings.vue,
   Hunt.vue, ESHealth.vue, HelpNotes.vue). */
.spiview-page .spi-card {
  border: 1px solid rgb(var(--v-theme-neutral-light));
  background-color: rgb(var(--v-theme-background));
  color: rgb(var(--v-theme-foreground));
  border-radius: 4px;
}
.spiview-page .spi-card-header {
  background-color: rgb(var(--v-theme-quaternary-lightest));
  color: rgb(var(--v-theme-foreground));
  border-bottom: 1px solid rgb(var(--v-theme-neutral-light));
  display: flex;
  align-items: center;
  flex-wrap: wrap;
  gap: 4px;
}
/* Push everything after the title to the right. Title has margin-right:
   auto so the +/- icon, load/unload buttons, spinner, and protocols all
   sit on the trailing edge. */
.spiview-page .spi-card-header > .category-title {
  margin-right: auto;
}
/* +/- toggle indicator goes on the far right of the header. DOM order
   puts it right after the title; flex `order` shoves it past the
   load-all/unload-all buttons and protocol values without touching
   the markup. */
.spiview-page .spi-card-header > .when-opened,
.spiview-page .spi-card-header > .when-closed {
  order: 99;
  margin-left: 4px;
}
.spiview-page .spi-card-header.collapsed {
  border-bottom: 0;
}
.spiview-page .spi-card-body {
  padding: 0;
  background-color: rgb(var(--v-theme-background));
  color: rgb(var(--v-theme-foreground));
}

.spiview-page .protocol-value {
  margin-right: .75rem;
  font-size: .9rem;
}

/* value counts */
.spiview-page sup {
  margin-left: -5px;
}

/* larger titles */
.spiview-page strong.category-title {
  font-size: 1.3rem;
}

/* btn drawer for toggling values -- */
.spiview-page .btn-drawer-toggle {
  background-color: rgb(var(--v-theme-neutral-lighter));
  margin-right: -4px;
  margin-left: -4px;
}
.spiview-page .btn-drawer .btn-container {
  max-height: 28px;
  overflow: hidden;
  transition: all .8s;
}

.spiview-page .btn-drawer.expanded .btn-container {
  max-height: 999px;
  overflow: visible;
  animation: 7s delay-overflow;
}
@keyframes delay-overflow {
  from { overflow: hidden; }
}

/* expand drawer button icon, down when it can open, up when it can close */
.spiview-page .btn-drawer.expanded .btn-drawer-toggle > .when-closed,
.spiview-page .btn-drawer:not(.expanded) .btn-drawer-toggle > .when-opened {
  display: none;
}
.spiview-page .btn-drawer.expanded .btn-drawer-toggle > .when-opened,
.spiview-page .btn-drawer:not(.expanded) .btn-drawer-toggle > .when-closed {
  display: inline-flex;
}

/* stripes! */
.spiview-page .spi-buckets:nth-child(odd) {
  background-color: rgb(var(--v-theme-quaternary-lightest));
}

/* force wrapping */
.spiview-page .spi-bucket {
  display: inline-block;
}
</style>
