<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <page-layout class="stats-content">
    <template #chrome>
      <ArkimeCollapsible>
        <div class="page-toolbar">
          <!-- stats sub navbar -->
          <v-row class="g-1 stats-form px-1 align-center justify-start page-subnav page-subnav--primary">
            <v-col
              cols="auto"
              class="flex-grow-1">
              <div
                v-if="!dbStatsTab"
                class="arkime-input-group arkime-input-group--fluid">
                <span class="arkime-input-label arkime-input-label-fw">
                  <v-icon
                    icon="mdi-loading"
                    class="mdi-spin text-theme-accent"
                    v-if="loadingData" />
                  <v-icon
                    icon="mdi-magnify"
                    v-else-if="!shiftKeyHold" />
                  <span
                    v-else-if="shiftKeyHold"
                    class="query-shortcut">
                    Q
                  </span>
                </span>
                <input
                  type="text"
                  class="arkime-input-control"
                  v-model="searchTerm"
                  v-focus="focusInput"
                  @blur="onOffFocus"
                  @input="debounceSearchInput"
                  @keydown.stop.prevent.enter="debounceSearchInput"
                  :placeholder="$t('stats.filterPlaceholder')">
                <v-btn
                  v-if="searchTerm"
                  variant="outlined"
                  size="x-small"
                  density="comfortable"
                  icon
                  :disabled="!searchTerm"
                  @click="clear">
                  <v-icon icon="mdi-close" />
                </v-btn>
              </div>
            </v-col>

            <!-- graph type select -->
            <v-col
              cols="auto"
              v-if="statsTab === 'captureGraphs'">
              <div class="arkime-input-group">
                <span class="arkime-input-label">
                  {{ $t('stats.graphType') }}
                </span>
                <select
                  class="arkime-input-control"
                  v-model="statsType"
                  @change="statsTypeChange">
                  <option
                    value="deltaPacketsPerSec"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="deltaBytesPerSec"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="deltaBitsPerSec"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="deltaSessionsPerSec"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="deltaDroppedPerSec"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="monitoring"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="tcpSessions"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="udpSessions"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="icmpSessions"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="sctpSessions"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="espSessions"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="usedSpaceM"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="freeSpaceM"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="freeSpaceP"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="memory"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="memoryP"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="cpu"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="diskQueue"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="esQueue"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="deltaESDroppedPerSec"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="esHealthMS"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="packetQueue"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="closeQueue"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="needSave"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="frags"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="deltaFragsDroppedPerSec"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="deltaOverloadDroppedPerSec"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="deltaDupDroppedPerSec"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="deltaTotalDroppedPerSec"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="deltaSessionBytesPerSec"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="sessionSizePerSec"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="deltaWrittenBytesPerSec"
                    v-i18n-value="'stats.cstats.'" />
                  <option
                    value="deltaUnwrittenBytesPerSec"
                    v-i18n-value="'stats.cstats.'" />
                </select>
              </div>
            </v-col> <!-- /graph type select -->

            <!-- graph interval select -->
            <v-col
              cols="auto"
              v-if="statsTab === 'captureGraphs'">
              <div class="arkime-input-group">
                <span class="arkime-input-label">
                  {{ $t('stats.graphInterval') }}
                </span>
                <select
                  class="arkime-input-control"
                  v-model="graphInterval"
                  @change="graphIntervalChange">
                  <option value="5">
                    {{ $t('common.secondCount', 5) }}
                  </option>
                  <option value="60">
                    {{ $t('common.minuteCount', 1) }}
                  </option>
                  <option value="600">
                    {{ $t('common.minuteCount', 10) }}
                  </option>
                </select>
              </div>
            </v-col> <!-- /graph interval select -->

            <!-- graph hide select -->
            <v-col
              cols="auto"
              v-if="statsTab === 'captureGraphs' || statsTab === 'captureStats'">
              <div class="arkime-input-group">
                <span class="arkime-input-label">{{ $t('stats.graphHide') }}</span>
                <select
                  class="arkime-input-control"
                  v-model="graphHide"
                  @change="graphHideChange">
                  <option
                    value="none"
                    v-i18n-value="'stats.graphHide-'" />
                  <option
                    value="old"
                    v-i18n-value="'stats.graphHide-'" />
                  <option
                    value="nosession"
                    v-i18n-value="'stats.graphHide-'" />
                  <option
                    value="both"
                    v-i18n-value="'stats.graphHide-'" />
                </select>
              </div>
            </v-col> <!-- /graph hide select -->

            <!-- graph sort select -->
            <v-col
              cols="auto"
              v-if="statsTab === 'captureGraphs'">
              <div class="arkime-input-group">
                <span class="arkime-input-label">{{ $t('stats.graphSort') }}</span>
                <select
                  class="arkime-input-control"
                  v-model="graphSort">
                  <option
                    value="asc"
                    v-i18n-value="'stats.graphSort-'" />
                  <option
                    value="desc"
                    v-i18n-value="'stats.graphSort-'" />
                </select>
              </div>
            </v-col> <!-- /graph sort select -->

            <!-- capture restarts, the dashboard view has no graphs to show them on -->
            <v-col
              cols="auto"
              v-if="statsTab === 'captureGraphs' || (statsTab === 'captureStats' && statsView === 'table')">
              <v-checkbox
                id="statsCapRestarts"
                density="compact"
                hide-details
                :model-value="showCapRestarts"
                :label="$t('vis.capRestarts')"
                @update:model-value="showCapRestartsChange" />
              <v-tooltip
                activator="parent"
                location="bottom">
                {{ $t('vis.capRestartsTip') }}
              </v-tooltip>
            </v-col> <!-- /capture restarts -->

            <!-- page size select -->
            <v-col
              cols="auto"
              v-if="statsTab === 'esTasks' || dbTab">
              <div class="arkime-input-group">
                <span class="arkime-input-label">{{ $t('stats.pageSize') }}</span>
                <select
                  class="arkime-input-control"
                  v-model="pageSize"
                  @change="pageSizeChange">
                  <option value="100">
                    {{ $t('common.perPage', 100) }}
                  </option>
                  <option value="200">
                    {{ $t('common.perPage', 200) }}
                  </option>
                  <option value="500">
                    {{ $t('common.perPage', 500) }}
                  </option>
                  <option value="1000">
                    {{ $t('common.perPage', {count: "1,000"}) }}
                  </option>
                  <option value="5000">
                    {{ $t('common.perPage', {count: "5,000"}) }}
                  </option>
                  <option value="10000">
                    {{ $t('common.perPage', {count: "10,000"}) }}
                  </option>
                </select>
              </div>
            </v-col><!-- /page size select -->

            <!-- table/dashboard view toggle -->
            <v-col
              cols="auto"
              v-if="statsTab === 'captureStats' || statsTab === 'esNodes'">
              <v-btn-toggle
                :model-value="statsView"
                @update:model-value="statsViewChange($event)"
                density="compact"
                variant="outlined"
                color="primary"
                mandatory
                class="stats-view-toggle">
                <v-btn
                  value="dashboard"
                  size="small">
                  <v-icon
                    start
                    icon="mdi-view-dashboard-outline" />
                  {{ $t('stats.dashboardView') }}
                </v-btn>
                <v-btn
                  value="table"
                  size="small">
                  <v-icon
                    start
                    icon="mdi-table" />
                  {{ $t('stats.tableView') }}
                </v-btn>
              </v-btn-toggle>
            </v-col> <!-- /table/dashboard view toggle -->

            <!-- running, recent or slowest queries toggle -->
            <v-col
              cols="auto"
              v-if="logFields">
              <v-btn-toggle
                id="queriesShow"
                :model-value="queriesShow"
                @update:model-value="queriesShowChange($event)"
                density="compact"
                variant="outlined"
                color="primary"
                mandatory
                class="stats-view-toggle">
                <v-btn
                  v-for="show in QUERIES_SHOW"
                  :key="show"
                  :value="show"
                  :title="$t(`stats.dbQueries.show-${show}Tip`)"
                  size="small">
                  {{ $t(`stats.dbQueries.show-${show}`) }}
                </v-btn>
              </v-btn-toggle>
            </v-col> <!-- /running, recent or slowest queries toggle -->

            <!-- table data interval select -->
            <v-col
              cols="auto"
              v-if="statsTab !== 'captureGraphs'">
              <div class="arkime-input-group">
                <span class="arkime-input-label">{{ $t('stats.refreshEvery') }}</span>
                <select
                  class="arkime-input-control"
                  v-model="dataInterval"
                  @change="dataIntervalChange">
                  <option value="5000">
                    {{ $t('common.secondCount', 5) }}
                  </option>
                  <option value="15000">
                    {{ $t('common.secondCount', 15) }}
                  </option>
                  <option value="30000">
                    {{ $t('common.secondCount', 30) }}
                  </option>
                  <option value="60000">
                    {{ $t('common.minuteCount', 1) }}
                  </option>
                  <option value="600000">
                    {{ $t('common.minuteCount', 10) }}
                  </option>
                  <option value="0">
                    {{ $t('common.never') }}
                  </option>
                </select>
              </div>
            </v-col> <!-- /table data interval select -->

            <!-- shards show select -->
            <v-col
              cols="auto"
              v-if="statsTab === 'esShards'">
              <div class="arkime-input-group">
                <span class="arkime-input-label">{{ $t('stats.shardsShow') }}</span>
                <select
                  class="arkime-input-control"
                  v-model="shardsShow"
                  @change="shardsShowChange">
                  <option
                    value="all"
                    v-i18n-value="'stats.shardsShow-'" />
                  <option
                    value="UNASSIGNED"
                    v-i18n-value="'stats.shardsShow-'" />
                  <option
                    value="RELOCATING"
                    v-i18n-value="'stats.shardsShow-'" />
                  <option
                    value="INITIALIZING"
                    v-i18n-value="'stats.shardsShow-'" />
                  <option
                    value="notstarted"
                    v-i18n-value="'stats.shardsShow-'" />
                </select>
              </div>
            </v-col> <!-- /shards show select -->

            <!-- recovery show select -->
            <v-col
              cols="auto"
              v-if="statsTab === 'esRecovery'">
              <div class="arkime-input-group">
                <span class="arkime-input-label">{{ $t('stats.recoveryShow') }}</span>
                <select
                  class="arkime-input-control"
                  v-model="recoveryShow"
                  @change="recoveryShowChange">
                  <option
                    value="all"
                    v-i18n-value="'stats.recoveryShow-'" />
                  <option
                    value="notdone"
                    v-i18n-value="'stats.recoveryShow-'" />
                </select>
              </div>
            </v-col> <!-- /recovery show select -->

            <!-- refresh button -->
            <v-col
              cols="auto"
              v-if="statsTab !== 'captureGraphs'">
              <v-btn
                variant="flat"
                size="large"
                density="comfortable"
                :style="tertiaryBtnStyle"
                @click="loadData">
                <span v-if="!shiftKeyHold">
                  {{ $t('common.refresh') }}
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
            </v-col> <!-- /refresh button -->

            <v-col cols="auto">
              <!-- confirm button -->
              <transition name="buttons">
                <v-btn
                  v-if="confirmMessage"
                  color="error"
                  variant="flat"
                  size="small"
                  density="comfortable"
                  class="ms-2"
                  @click="confirmed">
                  <v-icon
                    icon="mdi-check"
                    class="me-1" />
                  {{ confirmMessage }}
                </v-btn>
              </transition> <!-- /confirm button -->

              <!-- cancel confirm button -->
              <transition name="buttons">
                <v-btn
                  v-if="confirmMessage"
                  color="warning"
                  variant="flat"
                  size="small"
                  density="comfortable"
                  class="ms-2"
                  @click="cancelConfirm">
                  <v-icon
                    icon="mdi-cancel"
                    class="me-1" />
                  {{ $t('common.cancel') }}
                </v-btn>
              </transition> <!-- /cancel confirm button -->
            </v-col>

            <!-- error (from child component) -->
            <v-alert
              v-if="childError"
              type="error"
              density="compact"
              variant="tonal"
              closable
              class="ms-2"
              @click:close="childError = ''">
              {{ childError }}
            </v-alert> <!-- /error (from child component) -->

            <!-- shrink index -->
            <div
              v-if="shrinkIndex"
              class="ms-4 d-flex align-center">
              <strong>
                {{ $t('stats.shrink') }}  {{ shrinkIndex.index }}
              </strong>
              <!-- new # shards -->
              <div class="arkime-input-group ms-2">
                <span class="arkime-input-label">
                  {{ $t('stats.numShards') }}
                </span>
                <select
                  v-model="shrinkFactor"
                  class="arkime-input-control"
                  style="-webkit-appearance:none;">
                  <option
                    v-for="factor in shrinkFactors"
                    :key="factor"
                    :value="factor">
                    {{ factor }}
                  </option>
                </select>
              </div> <!-- /new # shards -->
              <!-- temporary node -->
              <div
                v-if="nodes && temporaryNode"
                class="arkime-input-group ms-2">
                <span class="arkime-input-label">
                  {{ $t('stats.temporaryNode') }}
                </span>
                <select
                  v-model="temporaryNode"
                  class="arkime-input-control"
                  style="-webkit-appearance:none;">
                  <option
                    v-for="node in nodes"
                    :key="node.name"
                    :value="node.name">
                    {{ node.name }}
                  </option>
                </select>
              </div> <!-- /new shards input -->
              <!-- ok button -->
              <v-btn
                color="success"
                variant="flat"
                size="small"
                density="comfortable"
                icon
                class="float-right ms-2"
                :aria-label="$t('common.apply')"
                @click="executeShrink(shrinkIndex)">
                <v-icon icon="mdi-check" />
              </v-btn> <!-- /ok button -->
              <!-- cancel button -->
              <v-btn
                color="warning"
                variant="flat"
                size="small"
                density="comfortable"
                icon
                class="float-right ms-2"
                :aria-label="$t('common.cancel')"
                @click="cancelShrink">
                <v-icon icon="mdi-cancel" />
              </v-btn> <!-- /cancel button -->
            </div>
            <span
              v-if="shrinkIndex && shrinkError"
              class="text-danger ms-2">
              {{ shrinkError }}
            </span> <!-- /shrink index -->

            <!-- select cluster(s) -->
            <v-col
              cols="auto"
              v-if="multiviewer">
              <Clusters
                @update-cluster="updateCluster"
                :select-one="clusterParamOverride && isEsTab" />
            </v-col> <!-- /select cluster(s) -->
          </v-row> <!-- /stats sub navbar -->
        </div>
      </ArkimeCollapsible>

      <!-- tab strip: chrome row outside the collapsible so the tabs stay
           visible when the toolbar is collapsed -->
      <div class="stats-tabs">
        <div class="page-tab-bar">
          <v-btn-toggle
            :model-value="statsTab"
            @update:model-value="statsTabChange($event)"
            density="compact"
            variant="text"
            color="primary"
            mandatory
            class="page-tab-strip">
            <v-btn value="captureGraphs">
              <v-icon
                start
                icon="mdi-chart-areaspline" />
              {{ $t('stats.nav.captureGraphs') }}
            </v-btn>
            <v-btn value="captureStats">
              <v-icon
                start
                icon="mdi-speedometer" />
              {{ $t('stats.nav.captureStats') }}
            </v-btn>
            <template v-if="$constants.HASES">
              <span class="page-tab-divider" />
              <v-btn value="esNodes">
                <v-icon
                  start
                  icon="mdi-server" />
                {{ $t('stats.nav.esNodes') }}
              </v-btn>
              <v-btn value="esIndices">
                <v-icon
                  start
                  icon="mdi-database" />
                {{ $t('stats.nav.esIndices') }}
              </v-btn>
              <v-btn value="esTasks">
                <v-icon
                  start
                  icon="mdi-format-list-checks" />
                {{ $t('stats.nav.esTasks') }}
              </v-btn>
              <v-btn value="esShards">
                <v-icon
                  start
                  icon="mdi-sitemap" />
                {{ $t('stats.nav.esShards') }}
              </v-btn>
              <v-btn value="esRecovery">
                <v-icon
                  start
                  icon="mdi-lifebuoy" />
                {{ $t('stats.nav.esRecovery') }}
              </v-btn>
            </template>
            <template v-if="dbAdmins.length">
              <span class="page-tab-divider" />
              <template
                v-for="dbAdmin in dbAdmins"
                :key="dbAdmin.db">
                <v-btn
                  v-if="dbAdmin.statsTab"
                  :value="dbAdmin.statsTab">
                  <v-icon
                    start
                    icon="mdi-gauge" />
                  {{ dbAdmin.tab ? $t('stats.nav.dbStats', { name: dbAdmin.name }) : dbAdmin.name }}
                </v-btn>
                <v-btn
                  v-if="dbAdmin.tablesTab"
                  :value="dbAdmin.tablesTab">
                  <v-icon
                    start
                    icon="mdi-database" />
                  {{ $t('stats.nav.db' + dbAdmin.tablesName, { name: dbAdmin.name }) }}
                </v-btn>
                <v-btn
                  v-if="dbAdmin.tab"
                  :value="dbAdmin.tab">
                  <v-icon
                    start
                    icon="mdi-format-list-checks" />
                  {{ $t('stats.nav.dbQueries', { name: dbAdmin.name }) }}
                </v-btn>
              </template>
            </template>
          </v-btn-toggle>
        </div>
      </div>
    </template>

    <!-- stats content -->
    <div class="stats-tabs">
      <!-- Lazy-mount each tab pane via v-if so child components only initialize
           when their tab is active. -->
      <div class="stats-tab-content">
        <capture-graphs
          v-if="statsTab === 'captureGraphs'"
          :refresh-data="refreshData"
          :search-term="searchTerm"
          :graph-type="statsType"
          :graph-interval="graphInterval"
          :graph-hide="graphHide"
          :graph-sort="graphSort"
          :show-cap-restarts="showCapRestarts"
          :cluster="cluster"
          :user="user" />
        <capture-stats
          v-else-if="statsTab === 'captureStats'"
          :graph-hide="graphHide"
          :show-cap-restarts="showCapRestarts"
          :refresh-data="refreshData"
          :search-term="searchTerm"
          :data-interval="dataInterval"
          :stats-view="statsView"
          :cluster="cluster"
          :user="user" />
        <es-nodes
          v-else-if="statsTab === 'esNodes'"
          :refresh-data="refreshData"
          :search-term="searchTerm"
          :data-interval="dataInterval"
          :stats-view="statsView"
          :cluster="cluster" />
        <es-indices
          v-else-if="statsTab === 'esIndices'"
          :refresh-data="refreshData"
          :data-interval="dataInterval"
          @errored="onError"
          @confirm="confirm"
          @shrink="shrink"
          :search-term="searchTerm"
          :issue-confirmation="issueConfirmation"
          :user="user"
          :cluster="cluster" />
        <db-queries
          v-else-if="statsTab === 'esTasks' && dbQueriesShow !== 'running'"
          :key="'esTasks' + dbQueriesShow"
          tab="esTasks"
          :show="dbQueriesShow"
          db="sessions"
          :fields="logFields"
          :data-interval="dataInterval"
          :refresh-data="refreshData"
          :search-term="searchTerm"
          :page-size="pageSize"
          :user="user"
          @errored="onError" />
        <es-tasks
          v-else-if="statsTab === 'esTasks'"
          :data-interval="dataInterval"
          :refresh-data="refreshData"
          :search-term="searchTerm"
          :page-size="pageSize"
          :user="user"
          @errored="onError"
          :cluster="cluster" />
        <es-shards
          v-else-if="statsTab === 'esShards'"
          :shards-show="shardsShow"
          :refresh-data="refreshData"
          :search-term="searchTerm"
          :data-interval="dataInterval"
          :cluster="cluster" />
        <es-recovery
          v-else-if="statsTab === 'esRecovery'"
          :recovery-show="recoveryShow"
          :data-interval="dataInterval"
          :refresh-data="refreshData"
          :search-term="searchTerm"
          :user="user"
          :cluster="cluster" />
        <template v-else-if="dbStatsTab">
          <db-stats
            v-for="db in dbStatsTab.dbs"
            :key="dbStatsTab.statsTab + db"
            :db="db"
            :show-db="dbStatsTab.dbs.length > 1"
            :data-interval="dataInterval"
            :refresh-data="refreshData"
            :user="user" />
        </template>
        <db-tables
          v-else-if="dbTablesTab"
          :key="dbTablesTab.tablesTab"
          :tab="dbTablesTab.tablesTab"
          :db="dbTablesTab.db"
          :fields="dbTablesTab.tableFields"
          :actions="dbTablesTab.tableActions"
          :data-interval="dataInterval"
          :refresh-data="refreshData"
          :search-term="searchTerm"
          :issue-confirmation="issueConfirmation"
          :user="user"
          @confirm="confirm"
          @errored="onError" />
        <db-queries
          v-else-if="dbTab"
          :key="dbTab.tab + dbQueriesShow"
          :tab="dbTab.tab"
          :show="dbQueriesShow"
          :db="dbTab.db"
          :fields="dbQueriesShow === 'running' ? dbTab.fields : dbTab.logFields"
          :data-interval="dataInterval"
          :refresh-data="refreshData"
          :search-term="searchTerm"
          :page-size="pageSize"
          :user="user"
          @errored="onError" />
      </div>
    </div> <!-- /stats content -->
  </page-layout>
</template>

<script>
import EsShards from './EsShards.vue';
import EsNodes from './EsNodes.vue';
import EsTasks from './EsTasks.vue';
import EsRecovery from './EsRecovery.vue';
import DbQueries from './DbQueries.vue';
import DbStats from './DbStats.vue';
import DbTables from './DbTables.vue';
import EsIndices from './EsIndices.vue';
import CaptureGraphs from './CaptureGraphs.vue';
import CaptureStats from './CaptureStats.vue';
import ArkimeCollapsible from '../utils/CollapsibleWrapper.vue';
import PageLayout from '../utils/PageLayout.vue';
import Utils from '../utils/utils';
import Focus from '@common/Focus.vue';
import Clusters from '../utils/Clusters.vue';
import StatsService from './StatsService.js';
import { resolveMessage } from '@common/resolveI18nMessage';

let searchInputTimeout;

// The tabs by name, before 7.0 statsTab was this list's index, which parliament and old bookmarks still use
const NUMBERED_TABS = ['captureGraphs', 'captureStats', 'esNodes', 'esIndices', 'esTasks', 'esShards', 'esRecovery'];
const QUERIES_SHOW = ['running', 'recent', 'slowest'];
const validQueriesShow = (show) => QUERIES_SHOW.includes(show) ? show : 'running';
const ES_TABS = new Set(NUMBERED_TABS.slice(2));
// a tab that isn't shown selects the first one, an old statsTab=7 ES Admin bookmark is one
function validTab (value) {
  const tab = /^\d+$/.test(value ?? '') ? NUMBERED_TABS[value] : value;
  if (!tab) { return 'captureGraphs'; } // a db without one of its tabs has it undefined
  if (tab === 'captureStats' || (ES_TABS.has(tab) && HASES) || DB_ADMIN.some(d => [d.tab, d.tablesTab, d.statsTab].includes(tab))) { return tab; }
  return 'captureGraphs';
}

export default {
  name: 'Stats',
  components: {
    CaptureGraphs,
    CaptureStats,
    EsShards,
    EsNodes,
    EsIndices,
    EsTasks,
    EsRecovery,
    DbQueries,
    DbStats,
    DbTables,
    ArkimeCollapsible,
    PageLayout,
    Clusters
  },
  directives: { Focus },
  data: function () {
    return {
      statsTab: validTab(this.$route.query.statsTab),
      dbAdmins: DB_ADMIN,
      statsType: this.$route.query.type || 'deltaPacketsPerSec',
      graphInterval: parseInt(this.$route.query.gtime, 10) || 5,
      graphHide: this.$route.query.hide || 'none',
      graphSort: this.$route.query.sort || 'asc',
      showCapRestarts: localStorage['stats-cap-times'] === 'true',
      recoveryShow: this.$route.query.recoveryShow || 'notdone',
      shardsShow: this.$route.query.shardsShow || 'notstarted',
      dataInterval: parseInt(this.$route.query.refreshInterval, 10) || 15000,
      pageSize: parseInt(this.$route.query.size, 10) || 500,
      statsView: this.$route.query.statsView === 'dashboard' ? 'dashboard' : 'table',
      QUERIES_SHOW,
      queriesShow: validQueriesShow(this.$route.query.queriesShow),
      cluster: this.$route.query.cluster || undefined,
      refreshData: false,
      childError: '',
      confirmMessage: '',
      itemToConfirm: undefined,
      issueConfirmation: undefined,
      searchTerm: undefined,
      shrinkIndex: undefined,
      shrinkFactor: undefined,
      shrinkFactors: undefined,
      temporaryNode: undefined,
      nodes: undefined,
      shrinkError: undefined,
      clusterParamOverride: true,
      multiviewer: this.$constants.MULTIVIEWER,
      // Arkime theme-color v-btn styles. Vuetify's :color doesn't
      // resolve CSS variables; inline :style keeps them theme-adaptive.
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
    isEsTab: function () {
      return ES_TABS.has(this.statsTab);
    },
    // the non OpenSearch/Elasticsearch db whose queries tab is shown
    dbTab: function () {
      return this.dbAdmins.find(d => d.tab === this.statsTab);
    },
    // the columns of the finished queries, only for a db that keeps them
    logFields: function () {
      return this.statsTab === 'esTasks' ? this.$constants.ES_LOG_FIELDS : this.dbTab?.logFields;
    },
    dbQueriesShow: function () {
      return this.logFields ? this.queriesShow : 'running';
    },
    // the non OpenSearch/Elasticsearch db whose stats tab is shown
    dbStatsTab: function () {
      return this.dbAdmins.find(d => d.statsTab && d.statsTab === this.statsTab);
    },
    // the non OpenSearch/Elasticsearch db whose tables tab is shown
    dbTablesTab: function () {
      return this.dbAdmins.find(d => d.tablesTab === this.statsTab);
    },
    user: function () {
      return this.$store.state.user;
    },
    issueSearch: function () {
      return this.$store.state.issueSearch;
    },
    shiftKeyHold: function () {
      return this.$store.state.shiftKeyHold;
    },
    focusInput: {
      get: function () {
        return this.$store.state.focusSearch;
      },
      set: function (newValue) {
        this.$store.commit('setFocusSearch', newValue);
      }
    },
    loadingData: function () {
      return this.$store.state.loadingData;
    }
  },
  watch: {
    // watch for the route to change, then update the view
    $route: 'updateParams',
    issueSearch: function (newVal, oldVal) {
      if (newVal) { this.loadData(); }
    }
  },
  methods: {
    statsTypeChange: function () {
      this.$router.push({ query: { ...this.$route.query, type: this.statsType } });
    },
    graphIntervalChange: function () {
      this.$router.push({ query: { ...this.$route.query, gtime: this.graphInterval } });
    },
    graphHideChange: function () {
      this.$router.push({ query: { ...this.$route.query, hide: this.graphHide } });
    },
    showCapRestartsChange: function (show) {
      this.showCapRestarts = show;
      localStorage['stats-cap-times'] = show;
    },
    shardsShowChange: function () {
      this.$router.push({ query: { ...this.$route.query, shardsShow: this.shardsShow } });
    },
    recoveryShowChange: function () {
      this.$router.push({ query: { ...this.$route.query, recoveryShow: this.recoveryShow } });
    },
    dataIntervalChange: function () {
      this.$router.push({ query: { ...this.$route.query, refreshInterval: this.dataInterval } });
    },
    pageSizeChange: function () {
      this.$router.push({ query: { ...this.$route.query, size: this.pageSize } });
    },
    statsViewChange: function (newView) {
      this.statsView = newView;
      this.$router.push({ query: { ...this.$route.query, statsView: newView } });
    },
    queriesShowChange: function (show) {
      this.queriesShow = show;
      this.$router.push({ query: { ...this.$route.query, queriesShow: show } });
    },
    statsTabChange: function (newTab) {
      // override the query params for the cluster selected
      // if the user is on any of the ES tabs, they can select only one cluster
      // so even if the route query is set, we want to override it with only one cluster
      // this flag is toggled so that the children components can override the route queries
      // the cluster dropdown component watches for selectOne and updates the cluster prop to override the route queries
      // but the route queries stay the same so that the user can navigate back to the previous tab without losing their selection
      this.statsTab = newTab;
      this.clusterParamOverride = false;
      setTimeout(() => { this.clusterParamOverride = true; });
      this.$router.push({ query: { ...this.$route.query, statsTab: newTab } });
    },
    // overrides the cluster route query
    updateCluster: function ({ cluster }) {
      this.cluster = cluster;
    },
    updateParams: function () {
      const queryParams = this.$route.query;

      if (queryParams.statsTab) {
        this.statsTab = validTab(queryParams.statsTab);
      }
      if (queryParams.type) {
        this.statsType = queryParams.type;
      }
      if (queryParams.gtime) {
        this.graphInterval = parseInt(queryParams.gtime, 10);
      }
      if (queryParams.graphHide) {
        this.graphHide = queryParams.graphHide;
      }
      if (queryParams.shardsShow) {
        this.shardsShow = queryParams.shardsShow;
      }
      if (queryParams.recoveryShow) {
        this.recoveryShow = queryParams.recoveryShow;
      }
      if (queryParams.graphSort) {
        this.graphSort = queryParams.graphSort;
      }
      if (queryParams.refreshInterval) {
        this.dataInterval = parseInt(queryParams.refreshInterval, 10);
      }
      if (queryParams.statsView) {
        this.statsView = queryParams.statsView === 'dashboard' ? 'dashboard' : 'table';
      }
      this.queriesShow = validQueriesShow(queryParams.queriesShow);
      if (queryParams.cluster) {
        this.cluster = queryParams.cluster;
      }
      if (queryParams.size) {
        this.pageSize = parseInt(queryParams.size, 10);
      }
    },
    clear: function () {
      this.searchTerm = undefined;
      this.loadData();
    },
    onOffFocus: function () {
      this.focusInput = false;
    },
    debounceSearchInput: function () {
      if (searchInputTimeout) { clearTimeout(searchInputTimeout); }
      // debounce the input so it only issues a request after keyups cease for 400ms
      searchInputTimeout = setTimeout(() => {
        searchInputTimeout = null;
        this.loadData();
      }, 800);
    },
    loadData: function () {
      this.refreshData = true;
      setTimeout(() => { this.refreshData = false; });
    },
    onError: function (message) {
      this.childError = message;
    },
    confirm: function (message, itemToConfirm) {
      this.confirmMessage = message;
      this.itemToConfirm = itemToConfirm;
    },
    cancelConfirm: function () {
      this.issueConfirmation = undefined;
      this.itemToConfirm = undefined;
      this.confirmMessage = '';
    },
    confirmed: function () {
      this.issueConfirmation = this.itemToConfirm;
      setTimeout(() => {
        this.issueConfirmation = undefined;
        this.itemToConfirm = undefined;
        this.confirmMessage = '';
      });
    },
    async shrink (index) {
      this.shrinkIndex = index;
      this.shrinkFactors = Utils.findFactors(parseInt(index.pri));
      this.shrinkFactors.length === 1
        ? this.shrinkFactor = this.shrinkFactors[0]
        : this.shrinkFactor = this.shrinkFactors[1];

      if (!Utils.checkClusterSelection(this.cluster, this.$store.state.esCluster.availableCluster.active, this).valid) {
        return;
      }

      try {
        const response = await StatsService.getDataNodes({ cluster: this.cluster });
        this.nodes = response.data;
        this.temporaryNode = this.nodes[0].name;
      } catch {
        this.shrinkError = this.$t('stats.dataNodesErr');
      }
    },
    cancelShrink: function () {
      this.shrinkIndex = undefined;
      this.shrinkFactor = undefined;
      this.shrinkFactors = undefined;
      this.temporaryNode = undefined;
      this.shrinkError = undefined;
    },
    async executeShrink (index) {
      if (!Utils.checkClusterSelection(this.cluster, this.$store.state.esCluster.availableCluster.active, this).valid) {
        return;
      }

      try {
        const response = await StatsService.shrinkIndex(index.index, {
          target: this.temporaryNode,
          numShards: this.shrinkFactor
        }, { cluster: this.cluster });
        if (!response.success) {
          this.shrinkError = resolveMessage(response, this.$t);
          return;
        }
        this.cancelShrink();
      } catch (error) {
        this.shrinkError = resolveMessage(error, this.$t);
      }
    }
  }
};
</script>

<style>

/* shrink the column header font on stats tables one notch so that the
   long headers (Sessions/s, Packet Q, Free Space, etc.) fit without
   needing per-column width tweaks */
.stats-content .arkime-table > thead > tr > th {
  font-size: 0.875rem;
}
</style>

<style scoped>

/* search sub-navbar: secondary-lightest to match the search band on
   sessions/spiview/arkime (the tab strip below is the quaternary-lightest
   sub-sub navbar) */
.stats-form {
  z-index : 6;
  background-color: rgb(var(--v-theme-secondary-lightest));
}

/* Vuetify pins compact button groups to a fixed height
   (.v-btn-group--density-compact { height: 36px }) — taller than the row's other
   controls, so the Table/Dashboard toggle made only the Capture Stats + ES Nodes
   rows sit lower. Drop the fixed height so the toggle sizes to its buttons and
   the Refresh button stays the tallest control on every tab. */
.stats-view-toggle.v-btn-group {
  height: auto !important;
}

/* remove browser styles on select box (mostly for border-radius) */
select {
  -webkit-appearance: none;
}

</style>
