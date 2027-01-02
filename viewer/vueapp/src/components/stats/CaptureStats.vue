<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <div class="arkime-container-fluid">
    <arkime-loading v-if="initialLoading && !error" />

    <arkime-error
      v-if="error"
      :message="error" />

    <div v-show="!error">
      <v-icon
        id="captureStatsHelp"
        icon="mdi-help-circle-outline"
        size="small"
        class="cursor-help mt-2 float-right">
        <v-tooltip activator="#captureStatsHelp">
          <span v-html="$t('stats.cstats.helpTipHtml')" />
        </v-tooltip>
      </v-icon>

      <arkime-paging
        v-if="stats && statsView === 'table'"
        class="mt-2"
        :records-total="recordsTotal"
        :records-filtered="recordsFiltered"
        @change-paging="changePaging"
        :length-default="200" />

      <node-dashboard
        v-if="statsView === 'dashboard'"
        :data="stats"
        :gauges="dashboardGauges"
        :status="nodeStatus"
        :status-text="nodeStatusText"
        :badge="nodeVersion"
        :no-results-msg="$t( cluster ? 'stats.noResultsCluster' : 'stats.noResults' )" />

      <arkime-table
        v-else
        id="captureStatsTable"
        :data="stats"
        :load-data="loadData"
        :columns="columns"
        :no-results="true"
        :show-avg-tot="true"
        :action-column="true"
        :info-row="true"
        :info-row-function="toggleStatDetailWrapper"
        :desc="query.desc"
        :sort-field="query.sortField"
        :no-results-msg="$t( cluster ? 'stats.noResultsCluster' : 'stats.noResults' )"
        page="captureStats"
        table-animation="list"
        table-state-name="captureStatsCols"
        table-widths-state-name="captureStatsColWidths"
        table-classes="text-end small">
        <template #cell-freeSpaceM="{ item }">
          <resource-bar
            :percent="item.freeSpaceP"
            :color="freeSpaceColor(item)"
            :label="freeSpaceLabel(item)" />
        </template>
        <template #cell-cpu="{ item }">
          <resource-bar
            :percent="item.cpu / 100.0"
            :label="cpuLabel(item)" />
        </template>
        <template #cell-memory="{ item }">
          <resource-bar
            :percent="item.memoryP"
            :label="memoryLabel(item)" />
        </template>
      </arkime-table>
    </div>
  </div>
</template>

<script>
import '../../cubismoverrides.css';
import { themedColor } from '@common/themes/themedColor.js';
import Utils from '../utils/utils';
import ArkimeError from '../utils/Error.vue';
import ArkimeTable from '../utils/Table.vue';
import ResourceBar from './ResourceBar.vue';
import NodeDashboard from './NodeDashboard.vue';
import ArkimeLoading from '../utils/Loading.vue';
import ArkimePaging from '@common/Pagination.vue';
import StatsService from './StatsService.js';
import { drawCapRestarts } from './capRestartMarks.js';
import { targetBandColor } from './resourceColor.js';
import { round, roundCommaString, timezoneDateString, humanReadableBytes, humanReadableBits, readableTime, readableTimeCompact } from '@common/vueFilters.js';
import { resolveMessage } from '@common/resolveI18nMessage';

let oldD3, cubism; // lazy load old d3 and cubism

let reqPromise; // promise returned from setInterval for recurring requests
let respondedAt; // the time that the last data load successfully responded

const OUT_OF_DATE_SECS = 300; // Arkime's "out of date" window — matches the server's now-5m rule

export default {
  name: 'NodeStats',
  props: {
    user: {
      type: Object,
      default: () => ({})
    },
    graphType: {
      type: String,
      default: 'lpHisto'
    },
    graphInterval: {
      type: String,
      default: '60'
    },
    graphHide: {
      type: String,
      default: 'none'
    },
    dataInterval: {
      type: Number,
      default: 5000
    },
    refreshData: {
      type: Boolean,
      default: false
    },
    searchTerm: {
      type: String,
      default: ''
    },
    cluster: {
      type: String,
      default: ''
    },
    showCapRestarts: {
      type: Boolean,
      default: false
    },
    statsView: {
      type: String,
      default: 'table'
    }
  },
  components: {
    ArkimePaging,
    ArkimeError,
    ArkimeLoading,
    ArkimeTable,
    ResourceBar,
    NodeDashboard
  },
  data: function () {
    return {
      error: '',
      initialLoading: true,
      stats: null,
      recordsTotal: undefined,
      recordsFiltered: undefined,
      totalValues: null,
      averageValues: null,
      showNodeStats: true,
      expandedNodeStats: {},
      query: {
        length: parseInt(this.$route.query.length) || 200,
        start: 0,
        filter: this.searchTerm || undefined,
        sortField: 'nodeName',
        desc: true,
        hide: this.graphHide || 'none',
        cluster: this.cluster || undefined
      }
    };
  },
  computed: {
    columns: function () {
      const $t = this.$t.bind(this);
      function intl(obj) {
        obj.name = $t('stats.cstats.' + obj.id);
        return obj;
      }
      return [ // node stats table columns
        // default columns
        intl({ id: 'nodeName', classes: 'text-start', sort: 'nodeName', width: 120, default: true, doStats: false }),
        intl({ id: 'currentTime', sort: 'currentTime', width: 210, default: true, doStats: false, dataFunction: (item) => { return timezoneDateString(item.currentTime * 1000, this.user.settings.timezone, false); } }),
        intl({ id: 'monitoring', sort: 'monitoring', width: 100, default: true, doStats: true, dataFunction: (item) => { return roundCommaString(item.monitoring); } }),
        intl({ id: 'freeSpaceM', sort: 'freeSpaceM', width: 120, default: true, doStats: true, dataFunction: (item) => { return this.freeSpaceLabel(item); }, avgTotFunction: (item) => { return humanReadableBytes(item.freeSpaceM * 1000000); } }),
        intl({ id: 'cpu', sort: 'cpu', width: 80, default: true, doStats: true, dataFunction: (item) => { return this.cpuLabel(item); } }),
        intl({ id: 'memory', sort: 'memory', width: 120, default: true, doStats: true, dataFunction: (item) => { return this.memoryLabel(item); }, avgTotFunction: (item) => { return humanReadableBytes(item.memory); } }),
        intl({ id: 'packetQueue', sort: 'packetQueue', width: 95, default: true, doStats: true, dataFunction: (item) => { return roundCommaString(item.packetQueue); } }),
        intl({ id: 'diskQueue', sort: 'diskQueue', width: 85, default: true, doStats: true, dataFunction: (item) => { return roundCommaString(item.diskQueue); } }),
        intl({ id: 'esQueue', sort: 'esQueue', width: 75, default: true, doStats: true, dataFunction: (item) => { return roundCommaString(item.esQueue); } }),
        // deltaPackets, deltaSessions, deltaDropped use an id that doesn't match sort to not break saved columns
        intl({ id: 'deltaPackets', sort: 'deltaPacketsPerSec', width: 100, default: true, doStats: true, dataFunction: (item) => { return roundCommaString(item.deltaPacketsPerSec); } }),
        intl({ id: 'deltaBytesPerSec', sort: 'deltaBytesPerSec', width: 85, dataFunction: (item) => { return humanReadableBytes(item.deltaBytesPerSec); }, default: true, doStats: true }),
        intl({ id: 'deltaSessions', sort: 'deltaSessionsPerSec', width: 105, default: true, doStats: true, dataFunction: (item) => { return roundCommaString(item.deltaSessionsPerSec); } }),
        intl({ id: 'deltaDropped', sort: 'deltaDroppedPerSec', width: 150, default: true, doStats: true, dataFunction: (item) => { return roundCommaString(item.deltaDroppedPerSec); } }),
        // all the rest of the available stats
        intl({ id: 'deltaBitsPerSec', sort: 'deltaBitsPerSec', width: 100, doStats: true, dataFunction: (item) => { return humanReadableBits(item.deltaBitsPerSec); } }),
        intl({ id: 'deltaWrittenBytesPerSec', sort: 'deltaWrittenBytesPerSec', width: 100, doStats: true, dataFunction: (item) => { return humanReadableBytes(item.deltaWrittenBytesPerSec); } }),
        intl({ id: 'deltaUnwrittenBytesPerSec', sort: 'deltaUnwrittenBytesPerSec', width: 100, doStats: true, dataFunction: (item) => { return humanReadableBytes(item.deltaUnwrittenBytesPerSec); } }),
        intl({ id: 'tcpSessions', sort: 'tcpSessions', width: 100, doStats: true, dataFunction: (item) => { return roundCommaString(item.tcpSessions); } }),
        intl({ id: 'udpSessions', sort: 'udpSessions', width: 100, doStats: true, dataFunction: (item) => { return roundCommaString(item.udpSessions); } }),
        intl({ id: 'icmpSessions', sort: 'icmpSessions', width: 100, doStats: true, dataFunction: (item) => { return roundCommaString(item.icmpSessions); } }),
        intl({ id: 'sctpSessions', sort: 'sctpSessions', width: 100, doStats: true, dataFunction: (item) => { return roundCommaString(item.sctpSessions); } }),
        intl({ id: 'espSessions', sort: 'espSessions', width: 100, doStats: true, dataFunction: (item) => { return roundCommaString(item.espSessions); } }),
        intl({ id: 'usedSpaceM', sort: 'usedSpaceM', width: 100, doStats: true, dataFunction: (item) => { return humanReadableBytes(item.usedSpaceM * 1000000); } }),
        intl({ id: 'esHealthMS', sort: 'esHealthMS', width: 100, doStats: true, dataFunction: (item) => { return roundCommaString(item.esHealthMS); } }),
        intl({ id: 'closeQueue', sort: 'closeQueue', width: 100, doStats: true, dataFunction: (item) => { return roundCommaString(item.closeQueue); } }),
        intl({ id: 'needSave', sort: 'needSave', width: 100, doStats: true, dataFunction: (item) => { return roundCommaString(item.needSave); } }),
        intl({ id: 'frags', sort: 'frags', width: 100, doStats: true, dataFunction: (item) => { return roundCommaString(item.frags); } }),
        intl({ id: 'deltaFragsDroppedPerSec', sort: 'deltaFragsDroppedPerSec', width: 100, doStats: true, dataFunction: (item) => { return roundCommaString(item.deltaFragsDroppedPerSec); } }),
        intl({ id: 'deltaTotalDroppedPerSec', sort: 'deltaTotalDroppedPerSec', width: 100, doStats: true, dataFunction: (item) => { return roundCommaString(item.deltaTotalDroppedPerSec); } }),
        intl({ id: 'deltaSessionBytesPerSec', sort: 'deltaSessionBytesPerSec', width: 100, doStats: true, dataFunction: (item) => { return humanReadableBytes(item.deltaSessionBytesPerSec); } }),
        intl({ id: 'deltaOverloadDropped', sort: 'deltaOverloadDropped', width: 140, doStats: true, dataFunction: (item) => { return roundCommaString(item.deltaOverloadDropped); } }),
        intl({ id: 'deltaDupDroppedPerSec', sort: 'deltaDupDroppedPerSec', width: 120, doStats: true, dataFunction: (item) => { return roundCommaString(item.deltaDupDroppedPerSec); } }),
        intl({ id: 'deltaESDroppedPerSec', sort: 'deltaESDroppedPerSec', width: 120, doStats: true, dataFunction: (item) => { return roundCommaString(item.deltaESDroppedPerSec); } }),
        intl({ id: 'sessionSizePerSec', sort: 'sessionSizePerSec', width: 100, doStats: true, dataFunction: (item) => { return roundCommaString(item.sessionSizePerSec); } }),
        intl({ id: 'retention', sort: 'retention', width: 100, doStats: true, dataFunction: (item) => { return readableTimeCompact(item.retention * 1000); } }),
        intl({ id: 'startTime', sort: 'startTime', width: 200, doStats: false, dataFunction: (item) => { return timezoneDateString(item.startTime * 1000, this.user.settings.timezone, false); } }),
        intl({ id: 'runningTime', sort: 'runningTime', width: 200, doStats: false, dataFunction: (item) => { return readableTime(item.runningTime * 1000); } }),
        intl({ id: 'ver', sort: 'ver', width: 140, doStats: false })
      ];
    },
    dashboardGauges: function () {
      // capture nodes are rarely cpu/mem bound — lead with what operators watch:
      // drops, backpressure, throughput, retention/uptime, and disk vs target.
      return [
        { title: this.$t('stats.cstats.deltaDropped'), kind: 'value', text: (n) => roundCommaString(n.deltaTotalDroppedPerSec) + '/s', color: (n) => n.deltaTotalDroppedPerSec > 0 ? 'error' : 'success' },
        { title: this.$t('stats.queues'), kind: 'value', text: (n) => this.queuesText(n), color: (n) => this.queuesColor(n) },
        { title: this.$t('stats.cstats.deltaBitsPerSec'), kind: 'value', text: (n) => humanReadableBits(n.deltaBitsPerSec) },
        { title: this.$t('stats.cstats.retention'), kind: 'value', text: (n) => readableTimeCompact(n.retention * 1000) },
        { title: this.$t('stats.uptime'), kind: 'value', text: (n) => readableTimeCompact(n.runningTime * 1000) },
        { title: this.$t('stats.cstats.freeSpaceM'), kind: 'bar', percent: (n) => n.freeSpaceP, label: (n) => this.freeSpaceLabel(n), color: (n) => this.freeSpaceColor(n) }
      ];
    },
    colors: function () {
      // build colors array from css variables
      const primaryLighter = themedColor('primary-light');
      const primaryLight = themedColor('primary');
      const primary = themedColor('primary-dark');
      const primaryDark = themedColor('primary-darker');
      const secondaryLighter = themedColor('tertiary-light');
      const secondaryLight = themedColor('tertiary');
      const secondary = themedColor('tertiary-dark');
      const secondaryDark = themedColor('tertiary-darker');
      return [primaryDark, primary, primaryLight, primaryLighter, secondaryLighter, secondaryLight, secondary, secondaryDark];
    },
    loading: {
      get: function () {
        return this.$store.state.loadingData;
      },
      set: function (newValue) {
        this.$store.commit('setLoadingData', newValue);
      }
    }
  },
  watch: {
    graphType: function () {
      this.loadData();
    },
    graphInterval: function () {
      this.loadData();
    },
    graphHide: function () {
      this.query.hide = this.graphHide;
      this.loadData();
    },
    dataInterval: function () {
      if (reqPromise) { // cancel the interval and reset it if necessary
        clearInterval(reqPromise);
        reqPromise = null;

        if (this.dataInterval === '0') { return; }

        this.setRequestInterval();
      } else if (this.dataInterval !== '0') {
        this.loadData();
        this.setRequestInterval();
      }
    },
    refreshData: function () {
      if (this.refreshData) {
        this.loadData();
      }
    },
    cluster: function () {
      this.query.cluster = this.cluster;
      this.loadData();
    },
    statsView: function () {
      // the dashboard fetches every node unpaged, so reload when switching into
      // it (the table view reloads via the table component's own mount)
      if (this.statsView === 'dashboard') {
        this.loadData();
      }
    },
    showCapRestarts: function () {
      this.drawAllCapRestarts();
    },
    stats: function () {
      this.drawAllCapRestarts();
    }
  },
  created: function () {
    this.detailContexts = new Map(); // node id -> the cubism context of its opened row

    // the table component triggers the initial load on mount; in dashboard view
    // there's no table, so load here
    if (this.statsView === 'dashboard') {
      this.loadData();
    }

    // set a recurring server req if necessary
    if (this.dataInterval !== '0') {
      this.setRequestInterval();
    }

    // watch for the user to leave or return to the page
    // Don't load graph data if the user is not focused on the page!
    // if data is loaded in an inactive (background) tab,
    // the user will experience gaps in their cubism graph data
    // cubism uses setTimeout to delay requests
    // inactive tabs' timeouts are clamped and can fire late;
    // cubism requires little error in the timing of requests
    // for more info, view the "reasons for delays longer than specified" section of:
    // https://developer.mozilla.org/en-US/docs/Web/API/WindowTimers/setTimeout#Inactive_tabs
    if (document.addEventListener) {
      document.addEventListener('visibilitychange', this.handleVisibilityChange);
    }
  },
  methods: {
    /* exposed page functions ------------------------------------ */
    changePaging (pagingValues) {
      this.query.length = pagingValues.length;
      this.query.start = pagingValues.start;

      this.loadData();
    },
    columnClick (colName) {
      this.query.sortField = colName;
      this.query.desc = !this.query.desc;
      this.loadData();
    },
    /* resource meter labels (shared by table cells and dashboard gauges) --- */
    cpuLabel (item) {
      return round(item.cpu / 100.0, 1) + '%';
    },
    memoryLabel (item) {
      return humanReadableBytes(item.memory) + ' (' + round(item.memoryP, 1) + '%)';
    },
    freeSpaceLabel (item) {
      return humanReadableBytes(item.freeSpaceM * 1000000) + ' (' + round(item.freeSpaceP, 1) + '%)';
    },
    captureLiveness (item) {
      // reuse Arkime's own liveness rules: "out of date" if it hasn't reported
      // in OUT_OF_DATE_SECS, "no sessions" if monitoring < 1 — either way it
      // isn't capturing (red dot); green when capturing. Prefer the server's
      // authoritative flag; fall back to the client clock (older/multi-cluster).
      const outOfDate = item.outOfDate !== undefined
        ? item.outOfDate
        : (Date.now() / 1000) - item.currentTime > OUT_OF_DATE_SECS;
      if (outOfDate) {
        return { token: 'error', text: this.$t('stats.nodeOutOfDate') };
      }
      if (item.monitoring < 1) {
        return { token: 'error', text: this.$t('stats.nodeNoSessions') };
      }
      return { token: 'success', text: this.$t('stats.nodeCapturing') };
    },
    nodeStatus (item) { return this.captureLiveness(item).token; },
    nodeStatusText (item) { return this.captureLiveness(item).text; },
    nodeVersion (item) {
      return (item.ver || '').replace(/-GIT$/, '');
    },
    freeSpaceColor (item) {
      // color disk relative to this node's own recycle target (freeSpaceTargetP)
      return targetBandColor(item.freeSpaceP, item.freeSpaceTargetP);
    },
    queuesText (item) {
      // show only the queues that are backing up (labeled), else a clean "0"
      const qs = [['pkt', item.packetQueue], ['disk', item.diskQueue], ['es', item.esQueue]].filter(([, v]) => v > 0);
      return qs.length ? qs.map(([k, v]) => k + ' ' + roundCommaString(v)).join(' · ') : '0';
    },
    queuesColor (item) {
      const p = item.packetQueue || 0;
      const d = item.diskQueue || 0;
      const e = item.esQueue || 0;
      if (p >= 100 || d >= 100 || e >= 100) { return 'error'; } // clearly backing up
      if (p > 0 || d > 0 || e > 0) { return 'warning'; }
      return 'success';
    },
    /* helper functions ---------------------------------------------------- */
    setRequestInterval: function () {
      reqPromise = setInterval(() => {
        if (respondedAt && Date.now() - respondedAt >= parseInt(this.dataInterval)) {
          this.loadData();
        }
      }, 500);
    },
    async loadData (sortField, desc) {
      if (!Utils.checkClusterSelection(this.query.cluster, this.$store.state.esCluster.availableCluster.active, this).valid) {
        return;
      }

      this.loading = true;
      respondedAt = undefined;

      this.query.filter = this.searchTerm;

      if (desc !== undefined) { this.query.desc = desc; }
      if (sortField) { this.query.sortField = sortField; }

      // the dashboard shows a card per node, so fetch the whole fleet (node
      // counts are bounded — not in the thousands) instead of the paged slice
      const params = this.statsView === 'dashboard'
        ? { ...this.query, start: 0, length: 10000 }
        : this.query;

      try {
        const response = await StatsService.getStats(params);
        respondedAt = Date.now();
        this.error = '';
        this.loading = false;
        this.initialLoading = false;
        this.stats = response.data;
        this.recordsTotal = response.recordsTotal;
        this.recordsFiltered = response.recordsFiltered;
      } catch (error) {
        respondedAt = undefined;
        this.loading = false;
        this.initialLoading = false;
        this.error = resolveMessage(error, this.$t);
      }
    },
    toggleStatDetailWrapper: async function (stat) {
      try {
        await StatsService.loadTimeSeriesLibraries();
        oldD3 = window.d3;
        cubism = window.cubism;
        this.toggleStatDetail(stat);
      } catch (error) {
        console.error('Error loading time series libraries:', error);
        this.error = this.$t('stats.timeSeriesLibError');
      }
    },
    toggleStatDetail: function (stat) {
      if (!stat.opened) { return; }
      const self = this;
      const id = stat.id.replace(/[\\.:]/g, '\\$&');

      const wrap = document.getElementById('moreInfo-' + id);
      while (wrap.firstChild) {
        wrap.removeChild(wrap.firstChild);
      }
      $(wrap).css('width', '1440px');

      const dcontext = cubism.context()
        .serverDelay(0)
        .clientDelay(0)
        .step(60e3)
        .size(1440);

      function dmetric (headerName, mname) {
        return dcontext.metric(async (startV, stopV, stepV, callback) => {
          try {
            const response = await StatsService.getDStats({
              name: mname,
              interval: 60,
              nodeName: stat.id,
              stop: stopV / 1000,
              step: stepV / 1000,
              start: startV / 1000
            });
            return callback(null, response);
          } catch (error) {
            console.error('Error loading data for metric:', headerName, error);
            return callback(new Error(self.$t('errors.loadingFailed')));
          }
        }, headerName);
      }

      // TODO instead of just showing the default columns, show the ones currently in the table
      const columns = this.columns.filter((column) => {
        return column.default && column.doStats;
      });
      const headerNames = columns.map(function (item) { return item.name; });
      const dataSrcs = columns.map(function (item) { return item.sort; });
      const metrics = [];
      for (let i = 0; i < headerNames.length; i++) {
        if (headerNames[i].match('/s')) {
          metrics.push(dmetric(headerNames[i].replace('/s', '/m'), dataSrcs[i].replace('PerSec', '')));
        } else {
          metrics.push(dmetric(headerNames[i], dataSrcs[i]));
        }
      }

      oldD3.select('#moreInfo-' + id).call(function (div) {
        if (div[0][0]) {
          div.append('div')
            .attr('class', 'axis')
            .call(dcontext.axis().orient('top'));

          div.selectAll('.horizon')
            .data(metrics)
            .enter().append('div')
            .attr('class', 'horizon')
            .call(dcontext.horizon().colors(self.colors));

          div.append('div')
            .attr('class', 'rule')
            .call(dcontext.rule());

          self.detailContexts.set(stat.id, dcontext);
          dcontext.on('change.capRestarts', () => {
            if (self.detailContexts.get(stat.id) === dcontext) { self.drawCapRestarts(stat.id); }
          });
        }
      });
    },
    drawCapRestarts: function (id) {
      const wrap = document.getElementById('moreInfo-' + id);
      if (!wrap) { // the row was closed
        this.detailContexts.delete(id);
        return;
      }

      const node = this.stats?.find((item) => item.id === id);
      if (!node) { return; }

      wrap.querySelectorAll('.horizon').forEach((horizon) => {
        drawCapRestarts(horizon, this.detailContexts.get(id), this.showCapRestarts ? node.startTimes ?? [node.startTime] : [], {
          nodeName: node.nodeName,
          timezone: this.user.settings?.timezone,
          $t: this.$t
        });
      });
    },
    drawAllCapRestarts: function () {
      for (const id of [...this.detailContexts.keys()]) {
        this.drawCapRestarts(id);
      }
    }
  },
  beforeUnmount () {
    // the rows are found by id, so these would draw on the rows of the next visit to this tab
    for (const dcontext of this.detailContexts.values()) {
      dcontext.stop();
      dcontext.on('change.capRestarts', null);
    }
    this.detailContexts.clear();

    if (reqPromise) {
      clearInterval(reqPromise);
      reqPromise = null;
    }

    if (document.removeEventListener) {
      document.removeEventListener('visibilitychange', this.handleVisibilityChange);
    }
  }
};
</script>

<style scoped>
.node-search {
  max-width: 50%;
}
</style>
