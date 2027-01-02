<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <div
    id="history-page"
    class="d-flex flex-column flex-grow-1 overflow-auto pt-3 position-relative d-flex flex-grow h-100">
    <v-overlay
      :model-value="loading"
      class="align-center justify-center blur-overlay"
      contained>
      <div class="d-flex flex-column align-center justify-center">
        <v-progress-circular
          color="info"
          size="64"
          indeterminate />
        <p>{{ $t('cont3xt.history.loading') }}</p>
      </div>
    </v-overlay>
    <div class="d-flex flex-row align-center mb-2 mx-4">
      <div class="flex-grow-1">
        <v-text-field
          prepend-inner-icon="mdi-magnify"
          variant="outlined"
          v-debounce="val => search = val"
          class="w-100 medium-input"
          :placeholder="$t('cont3xt.history.searchPlaceholder')"
          clearable />
      </div>

      <div>
        <!-- time range inputs -->
        <time-range-input
          class="ms-2 align-center"
          input-group-size="s"
          input-width="13rem"
          v-model="timeRangeInfo"
          :place-holder-tip="timePlaceHolderTip" />
        <!-- /time range inputs -->
      </div>

      <v-btn
        class="ms-2 search-row-btn"
        color="primary"
        v-tooltip="seeAllTip"
        @click="seeAllChanged"
        v-if="roles.includes('cont3xtAdmin')"
        :title="seeAllTip">
        <v-icon
          class="me-1"
          icon="mdi-account-circle" />
        {{ seeAll ? $t('cont3xt.history.seeMine') : $t('cont3xt.history.seeAll') }}
      </v-btn>
    </div>

    <!--  history table  -->
    <v-data-table-server
      hover
      must-sort
      :search="search"
      :loading="loading"
      :headers="headers"
      :items="auditLogs"
      :items-length="itemsLength"
      v-model:page="page"
      v-model:sort-by="sortBy"
      v-model:items-per-page="itemsPerPage"
      @update:options="loadAuditsFromSearch"
      :no-data-text="(search === '') ? $t('cont3xt.history.none') : $t('cont3xt.history.noMatch', { search })">
      <!-- customize set-width columns -->
      <template #colgroup="scope">
        <col
          v-for="column in scope.columns"
          :key="column.key"
          :style="{ width: column.setWidth, ['min-width']: column.setMinWidth }">
      </template>

      <!--   Button Column   -->
      <template #item.buttons="data">
        <v-btn
          v-if="getUser && getUser.removeEnabled"
          @click="deleteLog(data.item._id)"
          size="small"
          class="mini-table-button me-1"
          color="warning"
          variant="outlined"
          v-tooltip:top.close-on-content-click="$t('cont3xt.history.deleteTip')"
          :title="$t('cont3xt.history.deleteTip')">
          <v-icon icon="mdi-trash-can" />
        </v-btn>
        <v-btn
          variant="outlined"
          target="_blank"
          :href="reissueSearchLink(data.item)"
          size="small"
          class="mini-table-button"
          color="success"
          v-tooltip:top.close-on-content-click="$t('cont3xt.history.repeatTip')"
          :title="$t('cont3xt.history.repeatTip')">
          <v-icon icon="mdi-open-in-new" />
        </v-btn>
      </template>
      <!--   /Button Column   -->

      <!--   Indicator Column (enforces max length)-->
      <template #item.indicator="data">
        <div class="indicator-limit-width">
          {{ data.item.indicator }}
        </div>
      </template>
      <!--   /Indicator Column (enforces max length)-->

      <!--   Tag Column   -->
      <template #item.tags="data">
        <template v-if="data.item.tags.length">
          <indicator-tag
            v-for="(tag, index) of data.item.tags"
            :key="index"
            :value="tag" />
        </template>
        <template v-else>
          -
        </template>
      </template>
      <!--   /Tag Column   -->

      <!--   View Column   -->
      <template #item.viewId="data">
        <template v-if="data.item.viewId != null">
          <span
            v-if="viewLookup[data.item.viewId] != null"
            v-tooltip="data.item.viewId"
            class="text-success">
            {{ viewLookup[data.item.viewId] }}
          </span>
          <span v-else>
            {{ data.item.viewId }}
          </span>
        </template>
        <template v-else>
          -
        </template>
      </template>
      <!--   /View Column   -->
    </v-data-table-server>
  </div>
</template>

<script setup>
import AuditService from '@/components/services/AuditService';
import { reDateString } from '@/utils/filters';
import IndicatorTag from '@/utils/IndicatorTag.vue';
import TimeRangeInput from '@/utils/TimeRangeInput.vue';
import { useStore } from 'vuex';
import { useRouter, useRoute } from 'vue-router';
import { paramStr } from '@/utils/paramStr';
import { encodeSearch } from '@/utils/searchParam';
import { ref, computed, watch } from 'vue';
import { useGetters } from '@/vue3-helpers';
import { useI18n } from 'vue-i18n';

const { t } = useI18n();

const store = useStore();
const router = useRouter();
const route = useRoute();

const { getViews, getUser } = useGetters(store);

const roles = computed(() => getUser.value?.roles ?? []);
const viewLookup = computed(() => Object.fromEntries(getViews.value.map(view => [view._id, view.name])));

const headers = computed(() => {
  const showUserIds = roles.value.includes('cont3xtAdmin');

  // ensure that button field is NEVER broken
  const buttonFieldPx = (getUser.value?.removeEnabled)
    ? 90
    : 30;

  function format (key, formatterFn) {
    return (item) => formatterFn(item[key]);
  }
  return [
    { // virtual button field
      title: '',
      key: 'buttons',
      setWidth: `${buttonFieldPx}px`,
      setMinWidth: `${buttonFieldPx}px`,
      sortable: false
    },
    {
      title: t('cont3xt.history.colTime'),
      key: 'issuedAt',
      value: format('issuedAt', reDateString),
      setWidth: '12rem',
      setMinWidth: '12rem',
      sortRaw: (a, b) => 1
    },
    ...(showUserIds
      ? [{
        title: t('cont3xt.history.colUserId'),
        key: 'userId',
        setWidth: '5rem'
      }]
      : []),
    {
      title: t('cont3xt.history.colItype'),
      key: 'iType',
      setWidth: '5rem'
    },
    {
      title: t('cont3xt.history.colIndicator'),
      key: 'indicator',
      setWidth: '30rem'
    },
    {
      title: t('cont3xt.history.colTags'),
      key: 'tags',
      sortable: false
    },
    {
      title: t('cont3xt.history.colView'),
      key: 'viewId',
      setWidth: '8rem',
      sortable: false
    },
    {
      title: t('cont3xt.history.colResults'),
      key: 'resultCount',
      setWidth: '4rem',
      tdClass: 'text-end',
      value: format('resultCount', orQuestionMark)
    },
    {
      title: t('cont3xt.history.colTook'),
      key: 'took',
      setWidth: '4rem',
      cellProps: { class: 'text-end' },
      value: format('took', millisecondStr)
    }
  ];
});

const loading = ref(true);
const auditLogs = ref([]);

const timeRangeInfo = ref({
  numDays: 7, // 1 week
  numHours: 7 * 24, // 1 week
  startDate: new Date(new Date().getTime() - (3600000 * 24 * 7)).toISOString().slice(0, -5) + 'Z', // 1 week ago
  stopDate: new Date().toISOString().slice(0, -5) + 'Z', // now
  startMs: Date.now() - (3600000 * 24 * 7), // by default, looks back one week
  stopMs: Date.now() // now
});
const lastTimeRangeInfoSearched = ref(null);
const timePlaceHolderTip = computed(() => ({ title: t('cont3xt.history.timeTipHtml') }));
const seeAllTip = computed(() => seeAll.value
  ? t('cont3xt.history.seeMineTip')
  : t('cont3xt.history.seeAllTip'));
const sortBy = ref([{ key: 'issuedAt', order: 'desc' }]);
const search = ref('');
const page = ref(1);
const itemsPerPage = ref(100);
const itemsLength = ref(0);
const seeAll = ref(route.query.seeAll === 'true');

watch(timeRangeInfo, (newVal) => {
  // only re-search audits if there has already been a search, and the time-range has actually changed
  if (lastTimeRangeInfoSearched.value != null &&
      (newVal.startMs !== lastTimeRangeInfoSearched.value.startMs || newVal.stopMs !== lastTimeRangeInfoSearched.value.stopMs)) {
    loadAuditsFromSearch();
  }
});

function orQuestionMark (obj) {
  return obj ?? '?';
}
function millisecondStr (msNum) {
  return typeof msNum === 'number' ? `${msNum}ms` : '?';
}
function reissueSearchLink (log) {
  const resubmittedTags = log.tags?.length ? log.tags.join(',') : undefined;
  const allQueryParams = { b: encodeSearch(log.indicator), view: log.viewId, tags: resubmittedTags, submit: 'y' };
  return `/${paramStr(allQueryParams)}`;
}
function deleteLog (id) {
  AuditService.deleteAudit(id).then(() => {
    auditLogs.value = auditLogs.value.filter(log => log._id !== id);
  }).catch((err) => console.log('ERROR - ', err));
}
function loadAuditsFromSearch () {
  lastTimeRangeInfoSearched.value = JSON.parse(JSON.stringify(timeRangeInfo.value));
  AuditService.getAudits({
    startMs: timeRangeInfo.value.startMs,
    stopMs: timeRangeInfo.value.stopMs,
    searchTerm: search.value === '' ? undefined : search.value,
    seeAll: seeAll.value,
    page: page.value,
    itemsPerPage: itemsPerPage.value,
    sortBy: sortBy.value[0].key,
    sortOrder: sortBy.value[0].order
  }).then(audits => {
    auditLogs.value = audits.audits;
    loading.value = false;
    itemsLength.value = audits.total;
  }).catch(() => {
    loading.value = false;
  });
}
function seeAllChanged () {
  seeAll.value = !seeAll.value;
  router.push({ query: { ...route.query, seeAll: seeAll.value ? 'true' : undefined } });
  loadAuditsFromSearch();
}
</script>

<style scoped>
.indicator-limit-width {
  max-width: 30rem;
  overflow-wrap: break-word;
}
.mini-table-button {
  height: 22px;
  min-width: revert;
  width: 22px;
  padding: 0;
}
</style>

<style>
/* remove divider between table and pagination
   there is no vuetify way to remove the divider at this time
   https://vuetifyjs.com/en/components/data-tables/server-side-tables/#api
   (needs to be outside the page scope because v-data-table-server in a separate scope)
*/
#history-page hr.v-divider {
  background-color: transparent !important;
  border-color: transparent !important;
  margin-top: -10px;
}
</style>
