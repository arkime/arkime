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
        id="captureGraphHelp"
        icon="mdi-help-circle-outline"
        size="small"
        class="cursor-help mt-2 float-right">
        <v-tooltip activator="#captureGraphHelp">
          <span v-html="$t('stats.cgraphs.helpTipHtml')" />
        </v-tooltip>
      </v-icon>

      <arkime-paging
        v-if="stats"
        class="mt-2"
        :records-total="stats.recordsTotal"
        :records-filtered="stats.recordsFiltered"
        @change-paging="changePaging"
        :length-default="200" />

      <div
        id="statsGraph"
        style="width:1440px;"
        v-show="stats && stats.recordsFiltered" />

      <div
        class="text-center"
        v-if="!stats || !stats.recordsFiltered">
        <h3>
          <v-icon
            icon="mdi-folder-open"
            size="large"
            class="text-medium-emphasis" />
        </h3>
        <h5 class="lead">
          {{ $t( cluster ? 'stats.cgraphs.noDataCluster' : 'stats.cgraphs.noData' ) }}
        </h5>
      </div>
    </div>
  </div>
</template>

<script>
import '../../cubismoverrides.css';
import { themedColor } from '@common/themes/themedColor.js';
import Utils from '../utils/utils';
import ArkimePaging from '@common/Pagination.vue';
import ArkimeError from '../utils/Error.vue';
import ArkimeLoading from '../utils/Loading.vue';
import StatsService from './StatsService.js';
import { drawCapRestarts } from './capRestartMarks.js';
import { resolveMessage } from '@common/resolveI18nMessage';
let oldD3, cubism; // lazy load old d3 and cubism

let reqPromise; // promise returned from setInterval for recurring requests
let initialized; // whether the graph has been initialized

const CAP_RESTARTS_TTL = 60000; // how often to look for new restarts while the graphs are shown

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
      type: Number,
      default: 60
    },
    graphHide: {
      type: String,
      default: 'none'
    },
    graphSort: {
      type: String,
      default: 'name'
    },
    searchTerm: {
      type: String,
      default: ''
    },
    refreshData: {
      type: Boolean,
      default: false
    },
    cluster: {
      type: String,
      default: ''
    },
    showCapRestarts: {
      type: Boolean,
      default: false
    }
  },
  components: { ArkimePaging, ArkimeError, ArkimeLoading },
  data: function () {
    return {
      error: '',
      initialLoading: true,
      context: null,
      stats: null,
      query: {
        length: parseInt(this.$route.query.length) || 200,
        start: 0,
        filter: this.searchTerm || undefined,
        desc: this.graphSort === 'desc',
        hide: this.graphHide || 'none',
        cluster: this.cluster || undefined
      }
    };
  },
  computed: {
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
      initialized = false;
      this.loadData();
    },
    graphInterval: function () {
      initialized = false;
      this.loadData();
    },
    graphHide: function () {
      initialized = false;
      this.query.hide = this.graphHide;
      this.loadData();
    },
    graphSort: function () {
      initialized = false;
      this.query.desc = this.graphSort === 'desc';
      this.loadData();
    },
    cluster: function () {
      initialized = false;
      this.query.cluster = this.cluster;
      this.loadData();
    },
    refreshData: function () {
      if (this.refreshData) {
        this.loadData();
      }
    },
    showCapRestarts: function () {
      this.updateCapRestarts();
    }
  },
  mounted: function () {
    this.loadData();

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
    toggleSection: function () {
      if (!this.context) { return; }

      this.context.start();
    },
    changePaging (pagingValues) {
      this.query.length = pagingValues.length;
      this.query.start = pagingValues.start;

      initialized = false;
      this.loadData();
    },
    /* helper functions ---------------------------------------------------- */
    async loadData () {
      if (!Utils.checkClusterSelection(this.query.cluster, this.$store.state.esCluster.availableCluster.active, this).valid) {
        return;
      }

      this.loading = true;
      initialized = false;

      this.query.filter = this.searchTerm;

      try {
        const response = await StatsService.getStats(this.query);
        this.error = '';
        this.loading = false;
        this.initialLoading = false;
        this.stats = response;
        this.statsFetchedAt = Date.now();

        if (!this.stats) { return; }

        if (this.stats && !initialized) {
          initialized = true; // only make the graph when page loads or tab switched to 0
          this.makeStatsGraphWrapper(this.graphType, parseInt(this.graphInterval, 10));
        }
      } catch (error) {
        this.loading = false;
        this.initialLoading = false;
        this.error = resolveMessage(error, this.$t);
      }
    },
    makeStatsGraphWrapper: async function (metricName, interval) {
      try {
        await StatsService.loadTimeSeriesLibraries();
        oldD3 = window.d3;
        cubism = window.cubism;
        this.makeStatsGraph(metricName, interval);
      } catch (error) {
        console.error('Error loading time series libraries:', error);
        this.error = this.$t('stats.timeSeriesLibError');
      }
    },
    makeStatsGraph (metricName, interval) {
      const self = this;
      if (self.context) { // Stop old context
        self.context.stop();
        // stop leaves a change that is already scheduled
        self.context.on('change.capRestarts', null);
      }

      self.context = cubism.context()
        .step(interval * 1000)
        .size(1440);

      const context = self.context;
      const nodes = self.stats.data.map((item) => {
        return item.nodeName;
      });

      function metric (nodeName) {
        return context.metric(async (startV, stopV, stepV, callback) => {
          try {
            const response = await StatsService.getDStats({
              nodeName,
              interval,
              name: metricName,
              stop: stopV / 1000,
              step: stepV / 1000,
              start: startV / 1000
            });
            return callback(null, response);
          } catch (error) {
            console.log('Error fetching data for node:', nodeName, error);
            return callback(new Error(self.$t('errors.loadingFailed')));
          }
        }, nodeName);
      }

      const wrap = document.getElementById('statsGraph');
      if (wrap) {
        while (wrap.firstChild) {
          wrap.removeChild(wrap.firstChild);
        }
      }

      oldD3.select('#statsGraph').call((div) => {
        const metrics = [];
        for (let i = 0, ilen = nodes.length; i < ilen; i++) {
          metrics.push(metric(nodes[i]));
        }

        if (div[0][0]) {
          const axis = context.axis();
          const axisBottom = context.axis();

          const timeStr = self.graphInterval >= 600 ? '%m/%d %H:%M:%S' : '%H:%M:%S';

          const timeFormat = self.user.settings.timezone === 'gmt' ? oldD3.time.format.utc(timeStr + 'Z') : oldD3.time.format(timeStr);

          div.append('div')
            .attr('class', 'axis')
            .attr('height', 28)
            .call(
              axis.orient('top')
                .tickFormat(timeFormat)
                .focusFormat(timeFormat)
            );

          div.selectAll('.horizon')
            .data(metrics)
            .enter().append('div')
            .attr('class', 'horizon')
            .call(context.horizon().colors(self.colors));

          div.append('div')
            .attr('class', 'rule')
            .call(context.rule());

          div.append('div')
            .attr('class', 'axis')
            .attr('height', 28)
            .call(
              axisBottom.orient('bottom')
                .tickFormat(timeFormat)
                .focusFormat(timeFormat)
            );

          // after the graphs, on calls the listener right away too
          context.on('change.capRestarts', () => { self.updateCapRestarts(); });
        }
      });
    },
    drawCapRestarts () {
      if (!this.context) { return; }
      // the graphs are in the same order as the nodes they were made from
      document.querySelectorAll('#statsGraph .horizon').forEach((horizon, i) => {
        const node = this.stats?.data[i];
        if (!node) { return; }
        drawCapRestarts(horizon, this.context, this.showCapRestarts ? node.startTimes ?? [node.startTime] : [], {
          nodeName: node.nodeName,
          timezone: this.user.settings?.timezone,
          $t: this.$t
        });
      });
    },
    // the graphs only ask for the nodes once, so restarts since then are fetched here
    async updateCapRestarts () {
      this.drawCapRestarts();
      if (!this.showCapRestarts || !this.stats || Date.now() - this.statsFetchedAt < CAP_RESTARTS_TTL) { return; }

      this.statsFetchedAt = Date.now();
      const stats = this.stats;
      try {
        const response = await StatsService.getStats(this.query);
        if (stats !== this.stats) { return; } // the graphs were remade while waiting
        const nodes = new Map(response.data.map((node) => [node.id, node]));
        for (const node of stats.data) {
          node.startTimes = nodes.get(node.id)?.startTimes ?? node.startTimes;
        }
        this.drawCapRestarts();
      } catch (error) {
        console.log('Error fetching capture restarts:', error);
      }
    },
    // stop the requests if the user is not looking at the stats page,
    // otherwise start the requests
    handleVisibilityChange () {
      if (!this.context) { return; }
      if (document.hidden) {
        this.context.stop();
      } else {
        initialized = false;
        this.loadData();
      }
    }
  },
  beforeUnmount () {
    initialized = false;

    if (this.context) {
      this.context.stop(); // stop cubism context from continuing to issue reqs
      // stop leaves a change that is already scheduled, and restarts can still be
      // loading, neither may draw on the graphs of the next visit to this tab
      this.context.on('change.capRestarts', null);
      this.context = null;
    }

    const wrap = document.getElementById('statsGraph');
    if (wrap) {
      while (wrap.firstChild) {
        wrap.removeChild(wrap.firstChild);
      }
    }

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

td {
  white-space: nowrap;
}
tr.bold {
  font-weight: bold;
}
table.table tr.border-bottom-bold > td {
  border-bottom: 2px solid #dee2e6;
}
table.table tr.border-top-bold > td {
  border-top: 2px solid #dee2e6;
}

#graphContent, #nodeStatsContent {
  overflow-x: auto;
}
</style>
