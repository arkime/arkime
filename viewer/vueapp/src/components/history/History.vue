<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <page-layout class="history-page">
    <template #chrome>
      <ArkimeCollapsible>
        <div class="page-toolbar">
          <!-- search navbar -->
          <div class="history-search px-1 d-flex flex-column justify-center gap-2">
            <!-- search row: cluster + search expression + search button -->
            <div class="d-flex align-center search-row">
              <Clusters />
              <div class="arkime-input-group arkime-input-group--fluid me-1">
                <span
                  id="searchHistory"
                  class="arkime-input-label arkime-input-label-fw cursor-help">
                  <v-icon
                    icon="mdi-magnify"
                    v-if="!shiftKeyHold" />
                  <span
                    v-else
                    class="query-shortcut">
                    Q
                  </span>
                  <v-tooltip activator="#searchHistory">
                    <div v-html="$t('history.searchHistoryTipHtml')" />
                  </v-tooltip>
                </span>
                <ExpressionAutocompleteInput
                  ref="searchInput"
                  v-model="searchTerm"
                  :field-list="expressionFields"
                  :fetch-values="fetchValues"
                  :placeholder="$t('history.searchHistoryPlaceholder')"
                  @update:model-value="debounceSearch"
                  @apply="loadData" />
                <v-btn
                  id="historyBigSearchBtn"
                  variant="text"
                  size="x-small"
                  density="comfortable"
                  icon
                  class="arkime-input-append-btn"
                  :aria-label="$t('search.bigTypeaheadBtnTip')"
                  @click="bigSearch = true">
                  <v-icon icon="mdi-arrow-expand" />
                  <v-tooltip activator="#historyBigSearchBtn">
                    {{ $t('search.bigTypeaheadBtnTip') }}
                  </v-tooltip>
                </v-btn>
                <v-btn
                  v-if="searchTerm"
                  variant="text"
                  size="x-small"
                  density="comfortable"
                  icon
                  class="arkime-input-append-btn"
                  :aria-label="$t('common.clear')"
                  @click="clear">
                  <v-icon icon="mdi-close" />
                </v-btn>
              </div>
              <!-- time inputs -->
              <arkime-time
                class="me-1"
                :timezone="user.settings.timezone"
                @time-change="loadData"
                :hide-bounding="true"
                :hide-interval="true" /> <!-- /time inputs -->
              <v-btn
                variant="flat"
                size="small"
                density="comfortable"
                color="tertiary"
                @click="loadData">
                <span v-if="!shiftKeyHold">
                  {{ $t('common.search') }}
                </span>
                <span
                  v-else
                  class="enter-icon">
                  <v-icon
                    icon="mdi-arrow-left"
                    size="small" />
                  <div class="enter-arm" />
                </span>
              </v-btn>
              <!-- the span shows the tooltip while the button is disabled -->
              <span
                id="seeAllHistoryBtn"
                class="ms-1 see-all-history"
                v-has-role="{user:user,roles:'arkimeAdmin'}">
                <v-btn
                  variant="flat"
                  size="small"
                  density="comfortable"
                  color="primary"
                  :disabled="searchSetsUser"
                  @click="toggleSeeAll">
                  <v-icon
                    class="me-1"
                    icon="mdi-account-circle" />
                  {{ seeAll || searchSetsUser ? $t('history.seeMyHistoryBtn') : $t('history.seeAllHistoryBtn') }}
                </v-btn>
                <v-tooltip activator="#seeAllHistoryBtn">
                  <template v-if="searchSetsUser">
                    {{ $t('history.searchSetsUserTip') }}
                  </template>
                  <template v-else>
                    {{ seeAll ? $t('history.seeMyHistoryTip') : $t('history.seeAllHistoryTip') }}
                  </template>
                </v-tooltip>
              </span>
            </div> <!-- /search row -->
          </div> <!-- /search navbar -->

          <!-- paging navbar -->
          <div class="history-paging page-subnav">
            <arkime-paging
              class="ms-1 d-inline"
              :length-default="100"
              :records-total="recordsTotal"
              :records-filtered="recordsFiltered"
              @change-paging="changePaging" />
            <arkime-toast
              class="ms-2 d-inline"
              :message="msg"
              :type="msgType"
              :done="messageDone" />
          </div> <!-- /paging navbar -->
        </div>
      </ArkimeCollapsible>
    </template>

    <table
      v-if="!error"
      class="history-table small"
      :style="tableStyle">
      <thead>
        <tr>
          <th width="100px;">
            &nbsp;
          </th>
          <th
            :key="column.name"
            v-for="column of columns"
            v-has-permission="column.permission"
            :style="{ width: colWidths[column.sort] ? `${colWidths[column.sort]}px` : `${column.width}%` }"
            v-has-role="{user:user,roles:column.role}"
            :data-col="column.sort"
            :class="`resizable cursor-pointer ${column.classes}`">
            <div
              class="header-div break-word"
              :id="`column-${column.name}`"
              :class="{ 'cursor-pointer': !column.nosort }"
              @click="!column.nosort && columnClick(column.sort)">
              {{ column.name }}
              <span v-if="column.sort !== undefined && !column.nosort">
                <v-icon
                  icon="mdi-chevron-up"
                  v-show="sortField === column.sort && !desc" />
                <v-icon
                  icon="mdi-chevron-down"
                  v-show="sortField === column.sort && desc" />
              </span>
              <v-tooltip
                location="bottom"
                :activator="`[id='column-${column.name}']`">
                {{ column.help }}
              </v-tooltip>
            </div>
            <div
              class="grip"
              :title="$t('common.resizeColumnTip')"
              @click.stop
              @dblclick.stop="resetColWidth(column.sort)"
              @pointerdown="startColResize($event, column.sort)" />
          </th>
        </tr>
      </thead>
      <tbody v-if="history">
        <!-- no results -->
        <tr v-if="!history.length">
          <td
            :colspan="colSpan"
            class="text-danger text-center">
            <v-icon icon="mdi-alert" />&nbsp;
            <strong>
              {{ $t('history.noHistory') }}
            </strong>
          </td>
        </tr> <!-- /no results -->
        <template
          v-for="(item, index) of history"
          :key="item.id">
          <!-- history item -->
          <tr>
            <td class="no-wrap">
              <toggle-btn
                :opened="item.expanded"
                @toggle="toggleLogDetail(item)" />
              <v-btn
                :title="$t('history.deleteTip')"
                :aria-label="$t('common.delete')"
                variant="flat"
                color="warning"
                size="small"
                density="comfortable"
                icon
                class="ms-1"
                v-has-role="{user:user,roles:'arkimeAdmin'}"
                v-has-permission="'removeEnabled'"
                @click="deleteLog(item, index)">
                <v-icon icon="mdi-trash-can-outline" />
              </v-btn>
              <v-btn
                :id="`openPage-${item.id}`"
                v-if="item.uiPage"
                :aria-label="$t('common.open')"
                variant="flat"
                color="info"
                size="small"
                density="comfortable"
                icon
                class="ms-1"
                @click="openPage(item)">
                <v-icon icon="mdi-folder-open" />
                <v-tooltip :activator="`#openPage-${item.id}`">
                  {{ $t('history.openPageTip', { uiPage: item.uiPage }) }}
                </v-tooltip>
              </v-btn>
            </td>
            <td class="no-wrap">
              {{ timezoneDateString(item.timestamp * 1000, user.settings.timezone) }}
            </td>
            <td class="no-wrap text-end">
              {{ readableTime(item.range * 1000) }}
            </td>
            <td
              v-has-role="{user:user,roles:'arkimeAdmin'}"
              class="no-wrap">
              <ExpressionValue
                v-if="item.userId"
                v-model="searchTerm"
                field="user"
                :value="item.userId"
                @add="loadData" />
            </td>
            <td class="no-wrap text-end">
              {{ item.queryTime }}ms
            </td>
            <td class="no-wrap">
              <ExpressionValue
                v-if="item.method"
                v-model="searchTerm"
                field="method"
                :value="item.method"
                @add="loadData" />
            </td>
            <td class="no-wrap">
              <ExpressionValue
                v-if="item.api"
                v-model="searchTerm"
                field="api"
                :value="item.api"
                @add="loadData" />
            </td>
            <td class="no-wrap">
              {{ item.expression }}
            </td>
            <td class="no-wrap">
              <template v-if="item.view">
                <strong>
                  <ExpressionValue
                    v-if="item.view.name"
                    v-model="searchTerm"
                    field="view"
                    :value="item.view.name"
                    @add="loadData" />
                </strong>
                {{ item.view.expression }}
              </template>
            </td>
          </tr> <!-- /history item -->
          <!-- history item info -->
          <tr
            :key="item.id + '-detail'"
            v-if="expandedLogs[item.id]">
            <td :colspan="colSpan">
              <dl class="dl-horizontal">
                <!-- forced expression -->
                <div
                  v-has-role="{user:user,roles:'arkimeAdmin'}"
                  v-if="item.forcedExpression !== undefined"
                  class="mt-1">
                  <dt>{{ $t('users.forcedExpression') }}</dt>
                  <dd class="break-word">
                    {{ item.forcedExpression }}
                  </dd>
                </div> <!-- /forced expression -->
                <!-- count info -->
                <div
                  v-if="item.recordsReturned !== undefined"
                  class="mt-1">
                  <dt>
                    <h5>
                      {{ $t('history.counts') }}
                    </h5>
                  </dt>
                  <dd><h5>&nbsp;</h5></dd>
                  <template v-if="item.recordsReturned !== undefined">
                    <dt>{{ $t('history.recordsReturned') }}</dt>
                    <dd>{{ item.recordsReturned }}</dd>
                  </template>
                  <template v-if="item.recordsFiltered !== undefined">
                    <dt>{{ $t('history.recordsFiltered') }}</dt>
                    <dd>{{ item.recordsFiltered }}</dd>
                  </template>
                  <template v-if="item.recordsTotal !== undefined">
                    <dt>{{ $t('history.recordsTotal') }}</dt>
                    <dd>{{ item.recordsTotal }}</dd>
                  </template>
                </div> <!-- /count info -->
                <!-- req body -->
                <div
                  v-if="item.body"
                  class="mt-1">
                  <dt>
                    <h5>
                      {{ $t('history.requestBody') }}
                    </h5>
                  </dt>
                  <dd><h5>&nbsp;</h5></dd>
                  <template
                    v-for="(value, key) in item.body"
                    :key="key">
                    <dt>{{ key }}</dt>
                    <dd class="break-word">
                      {{ value }}&nbsp;
                    </dd>
                  </template>
                </div> <!-- /req body -->
                <!-- query params -->
                <div class="mt-2">
                  <template v-if="item.query">
                    <dt>
                      <h5>
                        {{ $t('history.queryParameters') }}
                        <sup>
                          <v-icon
                            icon="mdi-information"
                            class="text-theme-primary" />
                        </sup>
                      </h5>
                    </dt>
                    <dd><h5>&nbsp;</h5></dd>
                    <template
                      v-for="(value, key) in item.queryObj"
                      :key="key">
                      <dt>{{ key }}</dt>
                      <dd class="break-word">
                        {{ value }}&nbsp;
                        <template v-if="key === 'view' && item.view && item.view.expression">
                          ({{ item.view.expression }})
                        </template>
                      </dd>
                    </template>
                  </template>
                  <div class="mt-2">
                    <em>
                      <strong v-if="item.query">
                        <v-icon
                          icon="mdi-information"
                          class="text-theme-primary" />&nbsp;
                        {{ $t('history.parsedFrom') }}
                      </strong>
                      <span style="word-break:break-all;">
                        {{ item.api }}{{ item.query ? '?' : '' }}{{ item.query }}
                      </span>
                    </em>
                  </div>
                </div> <!-- /query params -->
                <!-- es query -->
                <div v-has-role="{user:user,roles:'arkimeAdmin'}">
                  <div
                    class="mt-3"
                    v-if="item.esQueryIndices">
                    <h5>{{ $t('history.esQueryIndices') }}</h5>
                    <code class="me-3 ms-3">{{ item.esQueryIndices }}</code>
                  </div>
                  <div
                    class="mt-3"
                    v-if="item.esQuery">
                    <h5>
                      {{ $t('history.esQuery') }}
                      <v-btn
                        variant="flat"
                        size="small"
                        density="comfortable"
                        class="ms-2"
                        :style="secondaryBtnStyle"
                        :title="$t('common.copyValueTip')"
                        @click="copyValue(item.esQuery)">
                        <v-icon
                          icon="mdi-clipboard"
                          class="me-1" />
                        {{ $t('common.copy') }}
                      </v-btn>
                    </h5>
                    <pre class="me-3 ms-3">{{ JSON.parse(item.esQuery) }}</pre>
                  </div>
                </div>
              </dl>
            </td>
          </tr> <!-- /history item info -->
        </template>
      </tbody>
    </table>

    <!-- loading overlay -->
    <arkime-loading
      v-if="loading && !error" /> <!-- /loading overlay -->

    <!-- error -->
    <arkime-error
      v-if="error"
      :message="error" /> <!-- /error -->

    <BigExpressionModal
      v-model="bigSearch"
      v-model:expression="searchTerm"
      :field-list="expressionFields"
      :fetch-values="fetchValues"
      :placeholder="$t('history.searchHistoryPlaceholder')"
      :apply-label="$t('common.search')"
      @apply="loadData" />

    <!-- hack to make vue watch expanded logs -->
    <div style="display:none;">
      {{ expandedLogs }}
    </div>
  </page-layout>
</template>

<script>
import qs from 'qs';
import Utils from '../utils/utils';
import ArkimeTime from '../search/Time.vue';
import Clusters from '../utils/Clusters.vue';
import ArkimeToast from '../utils/Toast.vue';
import ArkimeError from '../utils/Error.vue';
import ArkimeLoading from '../utils/Loading.vue';
import ArkimePaging from '@common/Pagination.vue';
import HistoryService from './HistoryService';
import ExpressionAutocompleteInput from '../search/ExpressionAutocompleteInput.vue';
import BigExpressionModal from '../search/BigExpressionModal.vue';
import ExpressionValue from '../utils/ExpressionValue.vue';
import ArkimeCollapsible from '../utils/CollapsibleWrapper.vue';
import PageLayout from '../utils/PageLayout.vue';
import ToggleBtn from '@common/ToggleBtn.vue';
import { timezoneDateString, readableTime } from '@common/vueFilters.js';
import { useColumnResize } from '@common/composables/useColumnResize.js';
import UserService from '../users/UserService';
import { resolveMessage } from '@common/resolveI18nMessage';

let searchInputTimeout; // timeout to debounce the search input

// Column widths the user dragged, kept in their saved table states
const COL_WIDTHS_STATE = 'historyColWidths';
const BUTTONS_COL_WIDTH = 100; // the first column, with the row buttons

export default {
  name: 'ArkimeHistory',
  components: {
    ArkimePaging,
    ArkimeLoading,
    ArkimeError,
    ArkimeTime,
    ToggleBtn,
    ArkimeToast,
    ArkimeCollapsible,
    PageLayout,
    Clusters,
    ExpressionAutocompleteInput,
    BigExpressionModal,
    ExpressionValue
  },
  setup () {
    const { startResize } = useColumnResize({ minWidth: 50 });
    return { startResize };
  },
  data: function () {
    return {
      colWidths: {},
      resizedAt: 0,
      error: '',
      loading: false,
      history: undefined, // undefined until loaded; [] once loaded and empty
      recordsTotal: undefined,
      recordsFiltered: undefined,
      expandedLogs: { change: false },
      colSpan: 8,
      filters: {},
      sortField: 'timestamp',
      searchTerm: '',
      searchedTerm: '', // the search the table shows
      bigSearch: false,
      desc: true,
      msg: '',
      msgType: undefined,
      seeAll: false,
      // Arkime theme-color v-btn styles. Vuetify's :color prop doesn't
      // resolve CSS variables at runtime; inline :style keeps them
      // theme-adaptive.
      tertiaryBtnStyle: {
        backgroundColor: 'rgb(var(--v-theme-tertiary))',
        color: 'rgb(var(--v-theme-button-fg))'
      },
      secondaryBtnStyle: {
        backgroundColor: 'rgb(var(--v-theme-secondary))',
        color: 'rgb(var(--v-theme-button-fg))'
      }
    };
  },
  computed: {
    columns: function () {
      const $t = this.$t.bind(this);
      function intl(obj) {
        const key = obj.sort.replace('.', '');
        obj.name = $t(`history.${key}Name`);
        obj.help = $t(`history.${key}Help`);
        return obj;
      }
      return [
        intl({ sort: 'timestamp', width: 13 }),
        intl({ sort: 'range', width: 11, classes: 'text-end' }),
        intl({ sort: 'userId', width: 10, role: 'arkimeAdmin' }),
        intl({ sort: 'queryTime', width: 8, classes: 'text-end' }),
        intl({ sort: 'method', width: 8 }),
        intl({ sort: 'api', width: 15 }),
        intl({ sort: 'expression', width: 20 }),
        intl({ sort: 'view.name', width: 15, nosort: true })
      ];
    },
    // the fields the api's apiHistory.js knows, the admin only ones last
    expressionFields: function () {
      const fields = [
        ['user', 'str', 'history.userIdName'],
        ['api', 'str', 'history.apiName'],
        ['method', 'str', 'history.methodName'],
        ['page', 'str', 'history.fieldPage'],
        ['expression', 'text', 'history.expressionName'],
        ['view', 'text', 'history.viewnameName'],
        ['view.expression', 'text', 'history.fieldViewExpression'],
        ['query', 'text', 'history.queryParameters'],
        ['range', 'integer', 'history.rangeName'],
        ['query.time', 'integer', 'history.queryTimeName'],
        ['records.returned', 'integer', 'history.recordsReturned'],
        ['records.filtered', 'integer', 'history.recordsFiltered'],
        ['records.total', 'integer', 'history.recordsTotal']
      ];
      if (this.user.roles.includes('arkimeAdmin')) {
        fields.push(['forced.expression', 'text', 'users.forcedExpression']);
      }
      return fields.map(([exp, type, label]) => ({ exp, type, friendlyName: this.$t(label) }));
    },
    // the table's search picks the users, so My/All doesn't apply to it
    searchSetsUser: function () {
      return this.setsUser(this.searchedTerm);
    },
    // the columns this user sees, the admin only ones aren't in the table for everyone else
    visibleColumns: function () {
      return this.columns.filter(c => !c.role || this.user.roles.includes(c.role));
    },
    // Once a column has a width they all get one, then the table is as wide as they are
    tableStyle: function () {
      if (!this.visibleColumns.every(c => this.colWidths[c.sort])) { return undefined; }
      const total = this.visibleColumns.reduce((sum, c) => sum + this.colWidths[c.sort], BUTTONS_COL_WIDTH);
      return { width: `${total}px`, minWidth: '100%' };
    },
    query: function () {
      return { // query defaults
        length: parseInt(this.$route.query.length) || 50,
        start: 0,
        date: this.$store.state.timeRange,
        startTime: this.$store.state.time.startTime,
        stopTime: this.$store.state.time.stopTime,
        cluster: this.$route.query.cluster || undefined
      };
    },
    user: function () {
      return this.$store.state.user;
    },
    focusInput: {
      get: function () {
        return this.$store.state.focusSearch;
      },
      set: function (newValue) {
        this.$store.commit('setFocusSearch', newValue);
      }
    },
    shiftKeyHold: function () {
      return this.$store.state.shiftKeyHold;
    },
    issueSearch: function () {
      return this.$store.state.issueSearch;
    }
  },
  watch: {
    focusInput: function (newVal) {
      if (newVal) {
        this.$refs.searchInput?.focus();
        this.focusInput = false;
      }
    },
    issueSearch: function (newVal, oldVal) {
      if (newVal) { this.loadData(); }
    },
    '$route.query.cluster': {
      handler: function (newVal, oldVal) {
        if (newVal !== oldVal) {
          this.query.cluster = newVal;
          this.loadData();
        }
      }
    }
  },
  created: function () {
    // if the user is an admin, show them all the columns
    if (this.user.roles.includes('arkimeAdmin')) { this.colSpan = 9; }
    // query for the user requested or the current user
    this.filters.userId = this.$route.query.userId || this.user.userId;

    setTimeout(() => {
      // wait query to be computed
      this.loadData();
    });

    UserService.getState(COL_WIDTHS_STATE).then((state) => {
      if (state && typeof state === 'object') {
        this.colWidths = Object.fromEntries(Object.entries(state).filter(([, w]) => Number.isFinite(w) && w > 0));
      }
    }).catch(() => {});
  },
  methods: {
    readableTime,
    timezoneDateString,
    copyValue (val) {
      if (!navigator.clipboard) {
        alert(this.$t('common.clipboardNotSupported', { value: val }));
        return;
      }
      navigator.clipboard.writeText(val);
    },
    /* exposed page functions ------------------------------------ */
    toggleSeeAll () {
      this.seeAll = !this.seeAll;
      this.filters.userId = this.seeAll ? '' : this.user.userId;
      this.loadData();
    },
    // an admin's search with a user term picks the users, so My/All doesn't apply,
    // quoted values are dropped so expression == "user == x" isn't one
    setsUser (search) {
      if (!this.user.roles.includes('arkimeAdmin')) { return false; }
      const expression = (search ?? '').replace(/"(?:\\.|[^"\\])*"/g, '""');
      return /(^|[\s(!&|])user\s*(==|!=)/i.test(expression);
    },
    // the userId the api filters on, none when the search picks the users
    userIdFor (search) {
      return this.setsUser(search) ? undefined : (this.filters.userId || undefined);
    },
    debounceSearch: function () {
      if (searchInputTimeout) { clearTimeout(searchInputTimeout); }
      // only plain text searches as you type, an expression waits for enter or search,
      // so does one being typed: it has an operator or starts with a field name
      const text = (this.searchTerm ?? '').trim();
      const first = text.replace(/^[!(\s]+/, '').split(/[\s=!<>]/)[0].toLowerCase();
      if (/[=!<>]/.test(text) || this.expressionFields.some(f => f.exp === first)) { return; }
      // debounce the input so it only issues a request after keyups cease for 400ms
      searchInputTimeout = setTimeout(() => {
        searchInputTimeout = null;
        this.loadData();
      }, 400);
    },
    async fetchValues (field, text) {
      const params = {
        field: field.exp,
        autocomplete: text,
        startTime: this.query.startTime,
        stopTime: this.query.stopTime,
        cluster: this.query.cluster
      };
      const userId = this.userIdFor(this.searchTerm);
      if (userId) { params.userId = userId; }
      return (await HistoryService.getValues(params)).data;
    },
    clear () {
      this.searchTerm = '';
      this.loadData();
    },
    columnClick: function (colName) {
      // the click that ends a column resize isn't a sort
      if (Date.now() - this.resizedAt < 300) { return; }
      this.sortField = colName;
      this.desc = !this.desc;
      this.loadData();
    },
    startColResize (e, id) {
      const th = e.target.closest('th');
      const widths = {};
      // a column only admins see is still in the row, hidden with no width
      th.parentElement.querySelectorAll('th.resizable').forEach((el) => { if (el.offsetWidth) { widths[el.dataset.col] = el.offsetWidth; } });
      // the default widths are percents, the drag starts from the width it has on screen
      th.style.width = `${th.offsetWidth}px`;
      this.startResize(e, th, e.target, (width) => {
        this.colWidths = { ...widths, ...this.colWidths, [id]: width };
        this.resizedAt = Date.now();
        this.saveColWidths();
      });
    },
    resetColWidth (id) {
      const rest = { ...this.colWidths };
      delete rest[id];
      this.colWidths = rest;
      this.saveColWidths();
    },
    saveColWidths () {
      UserService.saveState(this.colWidths, COL_WIDTHS_STATE).catch(() => {});
    },
    toggleLogDetail: function (log) {
      log.expanded = !log.expanded;

      this.expandedLogs.change = !this.expandedLogs.change;
      this.expandedLogs[log.id] = !this.expandedLogs[log.id];

      if (log.query && log.expanded && !log.queryObj) {
        log.queryObj = {};
        // match only single & (&& can be in the search expression)
        const a = (log.query[0] === '?' ? log.query.substr(1) : log.query).split(/&(?![&& ])/g);
        for (let i = 0, len = a.length; i < len; i++) {
          const b = a[i].split(/=(.+)/); // splits on first '=';
          let value = b[1] || '';
          if (b[0] === 'expression') { value = value.replace(/\+/g, ' '); }
          log.queryObj[decodeURIComponent(b[0])] = decodeURIComponent(value);
        }
      }
    },
    deleteLog: function (log, index) {
      HistoryService.delete(log.id, log.index)
        .then((response) => {
          this.history.splice(index, 1);
          this.msg = resolveMessage(response, this.$t) || this.$t('api.history.deletedSuccessfully');
          this.msgType = 'success';
        })
        .catch((error) => {
          this.msg = resolveMessage(error, this.$t) || this.$t('history.deleteErr');
          this.msgType = 'danger';
        });
    },
    /* opens the page that this history item represents */
    openPage (item) {
      // a dashboard's row keeps the dashboard page's own query, url encoded;
      // its expression ANDs in the dashboard's filters, so it isn't the search
      if (item.uiPage === 'arkime') {
        this.$router.push({ path: '/arkime', query: qs.parse(item.query || '') });
        return;
      }

      let query = item.query;
      if (item.expression && item.query.includes(item.expression)) {
        // need to remove expression because browsers can't handle the &&
        const remove = `&expression=${item.expression}`;
        const splitQuery = item.query.split(remove);
        query = splitQuery.join('');
      }

      // the detections page keeps its own expression in detExpression, the navbar
      // carries expression to the session pages where detection fields don't exist
      if (item.uiPage === 'detections') {
        const detQuery = { ...qs.parse(query), detExpression: item.expression };
        delete detQuery.expression;
        delete detQuery.start;
        if (item.api?.endsWith('/rules')) { detQuery.detView = 'rules'; }
        // the page sends the severity sort inverted, severity 1 is the highest
        if (detQuery.sortField === 'event.severity' && detQuery.desc !== undefined) {
          detQuery.desc = String(detQuery.desc !== 'true');
        }
        this.$router.push({ path: '/detections', query: detQuery });
        return;
      }

      this.$router.push({
        query: {
          ...qs.parse(query),
          expression: item.expression
        },
        path: item.uiPage
      });
    },
    /* remove the message when user is done with it or duration ends */
    messageDone: function () {
      this.msg = '';
      this.msgType = undefined;
    },
    /* helper functions ------------------------------------------ */
    loadData: function () {
      if (!Utils.checkClusterSelection(this.query.cluster, this.$store.state.esCluster.availableCluster.active, this).valid) {
        this.history = [];
        return;
      }

      this.loading = true;

      this.searchedTerm = this.searchTerm;
      this.query.userId = this.userIdFor(this.searchTerm);

      this.query.desc = this.desc;
      this.query.sortField = this.sortField;
      this.query.expression = this.searchTerm || undefined;

      HistoryService.get(this.query)
        .then((response) => {
          this.error = '';
          this.loading = false;
          this.history = response.data;
          this.recordsTotal = response.recordsTotal;
          this.recordsFiltered = response.recordsFiltered;
        })
        .catch((error) => {
          this.loading = false;
          this.error = resolveMessage(error, this.$t);
        });
    },
    /* event functions ------------------------------------------- */
    changePaging: function (pagingValues) {
      this.query.length = pagingValues.length;
      this.query.start = pagingValues.start;

      this.loadData();
    }
  }
};
</script>

<style scoped>
/* navbar styles ------------------- */
.history-page .history-search {
  /* same 48px band as <arkime-search> on the other pages */
  min-height: 48px;
  z-index: 5;
  border: none;
  background-color: rgb(var(--v-theme-secondary-lightest));
  position: relative;
  -webkit-box-shadow: 0 0 16px -2px black;
     -moz-box-shadow: 0 0 16px -2px black;
          box-shadow: 0 0 16px -2px black;
}

.history-page  .time-range-control {
  -webkit-appearance: none;
}

/* match the main Search.vue search row: pin the search/see-all buttons to
   the 32px input-group height so they don't tower over the inputs */
.history-page .search-row > :deep(.v-btn),
.history-page .search-row > .see-all-history > :deep(.v-btn) {
  height: 32px;
}

/* navbar with pagination -- sizing/centering comes from .page-subnav */
.history-page .history-paging {
  z-index: 4;
}

.history-page .history-table {
  width: 100%;
  margin-top: 10px;
  margin-bottom: 1rem;
  table-layout: fixed;
  font-size: 0.875rem;
  border-collapse: collapse;
  color: rgb(var(--v-theme-foreground));
}
.history-page .history-table thead tr th {
  position: relative;
  vertical-align: bottom;
  padding: 4px 4px 4px 4px;
  border-bottom: 2px solid rgb(var(--v-theme-neutral));
}
.history-page .history-table tbody tr td {
  vertical-align: top;
  padding: 4px;
  border-top: 1px solid rgb(var(--v-theme-neutral-light));
}
.history-page .history-table tbody tr:nth-of-type(odd) > td {
  background-color: color-mix(in srgb, rgb(var(--v-theme-foreground)) 4%, transparent);
}
.history-page .history-table tbody tr td.no-wrap {
  white-space: nowrap;
  text-overflow: ellipsis;
  overflow: hidden;
}
/* super tiny input boxes for column filters */
.history-page .history-table thead tr th input.input-filter {
  height: 24px;
  padding: 2px 5px;
  font-size: 12px;
  margin-bottom: 2px;
  margin-top: 2px;
  border: 1px solid rgb(var(--v-theme-neutral));
  border-radius: 4px;
  background-color: rgb(var(--v-theme-background));
  color: rgb(var(--v-theme-foreground));
}
.history-page table thead tr th div.header-div {
  display: inline-block;
}
/* shrink the toggle button */
.history-page table tbody tr td a.btn-toggle {
  padding: 1px 5px;
  font-size: 12px;
  line-height: 1.5;
  border-radius: 3px;
  margin-top: -2px !important;
}
</style>

<style>
/* shrink all btn */
.history-page div.all-btn > label {
  height: 18px;
  margin-top: -5px;
  font-size: 0.8rem;
  line-height: 0.9rem;
  padding: 0.1rem 0.3rem;
}
</style>
