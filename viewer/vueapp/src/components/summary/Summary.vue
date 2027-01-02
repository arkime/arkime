<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <div>
    <!-- Error message -->
    <arkime-error
      v-if="error"
      :message="error"
      class="mt-5 mb-5" />

    <!-- Summary content (shows progressively as data streams in) -->
    <div
      v-if="!error && summary"
      class="summary-content m-2">
      <!-- Shared tooltip for all charts -->
      <SummaryChartTooltip
        :visible="tooltipVisible"
        :data="tooltipData"
        :field-config="tooltipFieldConfig"
        :position="tooltipPosition"
        :percentage="tooltipPercentage"
        :metric-type="tooltipMetricType"
        :metric-agg="tooltipMetricAgg"
        :split="tooltipSplit"
        :rows="tooltipRows"
        @close="hideTooltip" />

      <!-- empty state when no widgets configured -->
      <div
        v-if="!summary.fields?.length"
        class="empty-dashboard text-medium-emphasis">
        <v-icon
          icon="mdi-view-dashboard-outline"
          size="x-large"
          class="mb-2" />
        <p class="mb-0">
          {{ $t('sessions.summary.noWidgets') }}
        </p>
      </div>

      <!-- Charts Grid -->
      <div
        v-else
        ref="widgetContainer"
        class="charts-container charts-grid">
        <!-- Widgets rendered via v-for -->
        <div
          v-for="w in summary.fields"
          :key="w.id"
          :data-widget-id="w.id"
          class="widget-wrapper"
          :class="{ 'widget-flash': w.id === flashWidgetId, 'widget-wrapper--max': w.id === maximizedId }"
          :style="spanStyle(w)">
          <!-- reorder handle lives in the card header (.widget-drag) -->
          <!-- drag-to-resize handles: right edge (width), bottom edge (height),
               corner (both); snap to the 4-col / 160px-row grid -->
          <span
            class="widget-resize widget-resize--e"
            :title="$t('sessions.summary.dragToResize')"
            @mousedown.stop.prevent="startResize(w, $event, 'x')" />
          <span
            class="widget-resize widget-resize--s"
            :title="$t('sessions.summary.dragToResize')"
            @mousedown.stop.prevent="startResize(w, $event, 'y')" />
          <span
            class="widget-resize widget-resize--se"
            :title="$t('sessions.summary.dragToResize')"
            @mousedown.stop.prevent="startResize(w, $event, 'both')" />
          <!-- percentiles can't be combined across clusters -->
          <WidgetCard
            v-if="needsOneCluster(w)"
            :title="w.title || defaultWidgetTitle(w)"
            :widget-id="w.id"
            :has-data="false"
            :empty-text="$t('sessions.summary.oneClusterOnly')"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            :graph="widgetGraphs[w.id]"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <!-- multi-field nested pie/treemap, split pie, and icicle and sankey (any field count) -->
          <HierarchyWidget
            v-else-if="w.viewMode === 'sankey' || w.viewMode === 'icicle' || isSplitPie(w) || (isMultiField(w) && (w.viewMode === 'pie' || w.viewMode === 'treemap'))"
            :widget="w"
            :reload-nonce="reloadNonce"
            :color-scheme="colorScheme"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            :graph-def="widgetGraphs[w.id]"
            @show-tooltip="showTooltip"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <!-- display-only force graph of a src → dst field pair -->
          <ConnectionsWidget
            v-else-if="w.viewMode === 'connections'"
            :widget="w"
            :reload-nonce="reloadNonce"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            :graph-def="widgetGraphs[w.id]"
            @show-tooltip="showTooltip"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <!-- rooted tree of a src → dst field pair, fanned out from one host -->
          <TreeWidget
            v-else-if="w.viewMode === 'tree'"
            :widget="w"
            :reload-nonce="reloadNonce"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            :graph-def="widgetGraphs[w.id]"
            @show-tooltip="showTooltip"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <!-- a src → dst field pair on a ring, each pair an arc -->
          <CircleWidget
            v-else-if="w.viewMode === 'circle'"
            :widget="w"
            :reload-nonce="reloadNonce"
            :color-scheme="colorScheme"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            :graph-def="widgetGraphs[w.id]"
            @show-tooltip="showTooltip"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <!-- table: 1-7 fields side by side, each with its metric column(s) -->
          <MultiFieldTableWidget
            v-else-if="w.viewMode === 'table'"
            :widget="w"
            :reload-nonce="reloadNonce"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            :graph-def="widgetGraphs[w.id]"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <!-- the top pairs of two fields, with their traffic each way -->
          <ConversationsWidget
            v-else-if="w.viewMode === 'conversations'"
            :widget="w"
            :reload-nonce="reloadNonce"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <!-- a field's values that changed the most against an earlier window -->
          <MoversWidget
            v-else-if="w.viewMode === 'movers'"
            :widget="w"
            :reload-nonce="reloadNonce"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <SummaryWidget
            v-else-if="isStreamMode(w.viewMode) && !isSplitWaffle(w)"
            :title="w.title || defaultWidgetTitle(w)"
            :widget-id="w.id"
            :data="w.data"
            :loading="w.loading"
            :error="w.error"
            :view-mode="w.viewMode"
            :metric-type="w.metricType"
            :metric-agg="w.metricAgg"
            :split-field="w.splitField"
            :bar-mode="w.barMode"
            :orientation="w.orientation"
            :thresholds="widgetThresholds(w)"
            :other="w.other ? w.otherData : null"
            :field="w.field"
            :color-scheme="colorScheme"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            :graph-def="widgetGraphs[w.id]"
            @show-tooltip="showTooltip"
            @hide-tooltip="hideTooltip"
            @export="handleWidgetExport(w, $event)"
            @edit="openEdit(w.id)"
            @remove-field="removeWidgetLocal(w)"
            @retry-field="retryWidget(w.id)" />
          <HeatmapWidget
            v-else-if="w.viewMode === 'heatmap'"
            :widget="w"
            :reload-nonce="reloadNonce"
            :color-scheme="colorScheme"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            :graph-def="widgetGraphs[w.id]"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <TreemapWidget
            v-else-if="w.viewMode === 'treemap'"
            :widget="w"
            :reload-nonce="reloadNonce"
            :color-scheme="colorScheme"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            :graph-def="widgetGraphs[w.id]"
            @show-tooltip="showTooltip"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <!-- each top value's spread of a metric over its sessions -->
          <BoxPlotWidget
            v-else-if="isBoxMode(w.viewMode)"
            :widget="w"
            :reload-nonce="reloadNonce"
            :color-scheme="colorScheme"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            :graph-def="widgetGraphs[w.id]"
            @show-tooltip="showTooltip"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <!-- each top value's bars and line, or its point placed by two metrics -->
          <MetricsChartWidget
            v-else-if="metricSlots(w.viewMode)"
            :widget="w"
            :reload-nonce="reloadNonce"
            :color-scheme="colorScheme"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            :graph-def="widgetGraphs[w.id]"
            @show-tooltip="showTooltip"
            @hide-tooltip="hideTooltip"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <!-- one field's values down the side, another's across the top, or
               as columns split by another's (mosaic), or a waffle per value
               of its split field -->
          <MatrixWidget
            v-else-if="w.viewMode === 'matrix' || w.viewMode === 'mosaic' || isSplitWaffle(w)"
            :widget="w"
            :reload-nonce="reloadNonce"
            :color-scheme="colorScheme"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            :graph-def="widgetGraphs[w.id]"
            @show-tooltip="showTooltip"
            @hide-tooltip="hideTooltip"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <IntersectionWidget
            v-else-if="w.viewMode === 'intersection'"
            :widget="w"
            :reload-nonce="reloadNonce"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            :graph-def="widgetGraphs[w.id]"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <!-- the sessions themselves: a compact list, rows open their detail -->
          <SessionsWidget
            v-else-if="w.viewMode === 'sessions'"
            :widget="w"
            :reload-nonce="reloadNonce"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <!-- session-wide widgets: fed by the host's global stats chunk -->
          <TimelineWidget
            v-else-if="isTimelineMode(w.viewMode)"
            :widget="w"
            :reload-nonce="reloadNonce"
            :color-scheme="colorScheme"
            :timeline-data-filters="timelineDataFilters"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            :graph-def="widgetGraphs[w.id]"
            @time-range="onTimeRange"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <!-- a week of hours, colored by the metric -->
          <TimeOfDayWidget
            v-else-if="w.viewMode === 'timeofday'"
            :widget="w"
            :reload-nonce="reloadNonce"
            :color-scheme="colorScheme"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            :graph-def="widgetGraphs[w.id]"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <MapWidget
            v-else-if="w.viewMode === 'map'"
            :widget="w"
            :reload-nonce="reloadNonce"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <!-- lines between the source and destination countries of the top pairs -->
          <FlowMapWidget
            v-else-if="w.viewMode === 'flowmap'"
            :widget="w"
            :reload-nonce="reloadNonce"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <!-- big number(s): the metric over the result set, or per top-N value -->
          <MetricWidget
            v-else-if="w.viewMode === 'metric'"
            :widget="w"
            :reload-nonce="reloadNonce"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <!-- one metric over the result set as an arc with thresholds -->
          <GaugeWidget
            v-else-if="w.viewMode === 'gauge'"
            :widget="w"
            :reload-nonce="reloadNonce"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <!-- a filter control: picks values of a field as a dashboard variable -->
          <ControlWidget
            v-else-if="w.viewMode === 'control'"
            :widget="w"
            :reload-nonce="reloadNonce"
            :info-items="widgetInfo(w)"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <!-- links to the system and saved dashboards -->
          <NavigationWidget
            v-else-if="w.viewMode === 'navigation'"
            :widget="w"
            :dashboards-version="dashboardsVersion"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <!-- static notes -->
          <MarkdownWidget
            v-else-if="w.viewMode === 'markdown'"
            :widget="w"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <StatsWidget
            v-else-if="w.viewMode === 'stats'"
            :widget-id="w.id"
            :stats="statsChunk"
            :loading="streaming && !statsChunk"
            :title="w.title"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
          <TimeWidget
            v-else-if="w.viewMode === 'time'"
            :widget-id="w.id"
            :stats="statsChunk"
            :loading="streaming && !statsChunk"
            :title="w.title"
            :info-items="widgetInfo(w)"
            :link="widgetLinks[w.id]"
            @edit="openEdit(w.id)"
            @remove="removeWidgetLocal(w)" />
        </div>
      </div> <!-- /charts-container -->
      <!-- behind a full screen widget: a click (or Escape) puts it back -->
      <div
        v-if="maximizedId"
        class="widget-max-backdrop"
        @click="toggleMaximize(maximizedId)" />
    </div>

    <!-- Per-widget edit modal -->
    <SummaryWidgetEditModal
      :show="editModalShow"
      :widget="editingWidget"
      :taken-variables="takenVariables"
      @close="onEditClose"
      @save="onEditSave" />

    <!-- save a widget as a graph (a spigraphConfig shareable) -->
    <SummaryConfigSaveModal
      kind="graph"
      :show="graphSaveShow"
      :config="graphToSave"
      @close="graphSaveShow = false"
      @saved="onGraphSaved" />
    <v-snackbar
      v-model="snackbar.show"
      :color="snackbar.color"
      :timeout="4000">
      {{ snackbar.text }}
    </v-snackbar>
  </div>
</template>

<script setup>
// external dependencies
import { ref, inject, provide, onMounted, onBeforeUnmount, computed, watch, nextTick } from 'vue';
import { resolveMessage } from '@common/resolveI18nMessage';
import { themedColor } from '@common/themes/themedColor.js';
import { useRoute, useRouter } from 'vue-router';
import { useStore } from 'vuex';
import { useI18n } from 'vue-i18n';
import Sortable from 'sortablejs';
// internal dependencies
import setReqHeaders from '@common/setReqHeaders';
import { startQuery, finishQuery, addQueryPart } from '@common/queryTimes.js';
import ArkimeError from '../utils/Error.vue';
import SummaryWidget from './SummaryWidget.vue';
import WidgetCard from './widgets/WidgetCard.vue';
import MatrixWidget from './widgets/MatrixWidget.vue';
import MetricsChartWidget from './widgets/MetricsChartWidget.vue';
import BoxPlotWidget from './widgets/BoxPlotWidget.vue';
import TimeOfDayWidget from './widgets/TimeOfDayWidget.vue';
import SummaryWidgetEditModal from './SummaryWidgetEditModal.vue';
import SummaryConfigSaveModal from './SummaryConfigSaveModal.vue';
import { widgetIsGraph, graphFromWidget, normalizeWidget } from './dashboardConfig';
import HeatmapWidget from './widgets/HeatmapWidget.vue';
import TreemapWidget from './widgets/TreemapWidget.vue';
import IntersectionWidget from './widgets/IntersectionWidget.vue';
import SessionsWidget from './widgets/SessionsWidget.vue';
import ConnectionsWidget from './widgets/ConnectionsWidget.vue';
import TreeWidget from './widgets/TreeWidget.vue';
import CircleWidget from './widgets/CircleWidget.vue';
import HierarchyWidget from './widgets/HierarchyWidget.vue';
import MultiFieldTableWidget from './widgets/MultiFieldTableWidget.vue';
import MoversWidget from './widgets/MoversWidget.vue';
import ConversationsWidget from './widgets/ConversationsWidget.vue';
import TimelineWidget from './widgets/TimelineWidget.vue';
import MapWidget from './widgets/MapWidget.vue';
import FlowMapWidget from './widgets/FlowMapWidget.vue';
import { annotationLabel } from './widgets/timelineAnnotations';
import { noteTimeText } from './widgets/annotationTime';
import StatsWidget from './widgets/StatsWidget.vue';
import TimeWidget from './widgets/TimeWidget.vue';
import MetricWidget from './widgets/MetricWidget.vue';
import MarkdownWidget from './widgets/MarkdownWidget.vue';
import GaugeWidget from './widgets/GaugeWidget.vue';
import NavigationWidget from './widgets/NavigationWidget.vue';
import ControlWidget from './widgets/ControlWidget.vue';
import { controlVariable, substituteExpression, withoutVariableParams } from './widgets/dashboardVariables';
import SummaryChartTooltip from './SummaryChartTooltip.vue';
import { isStreamMode, isFieldMode, isGeoFieldMode, isListMode, hasMetric, hasMetricAgg, hasLength, hasOrder, isSampleSize, defaultLength, allowsMultiField, allowsSplit, allowsBucketInterval, isGaugeMode, isTreeMode, isNavMode, isStaticMode, isTimelineMode, metricSlots, slotMetrics, hasLevels, allowsCompare, isMoversMode, isBoxMode, boxMetric, boxRank, showsPercent, needsPercentiles, mergesClusters } from './widgets/viewModes';
import { summaryRequestWidget, setSummaryExpressions, combinedExpression, widgetFields, metricLabel, widgetFullPageLink, widgetThresholds, defaultWidgetTitle, dashboardPageQuery, circleColorDbField, clustersMerged } from './widgets/widgetData';
import { DEFAULT_CIRCLE_MAX_NODES } from './widgets/connectionCircle';
import { setVisibilityProbe, recheckVisible } from './widgets/dashboardRequests';
import FieldService from '../search/FieldService';
import ConfigService from '../utils/ConfigService';
import Utils from '../utils/utils';
import { commaString, humanReadableBytes } from '@common/vueFilters.js';

// Streaming response helpers

// Decode Uint8Array to string
const textDecoder = new TextDecoder('utf-8');
const decoder = (arr) => textDecoder.decode(arr);

// Parse JSON chunk, returning null for empty/invalid chunks
const parseChunk = (chunk) => {
  if (chunk.length < 2) return null;
  try {
    return JSON.parse(chunk);
  } catch (err) {
    console.error('Error parsing chunk:', chunk, err);
    return null;
  }
};

// Access route and store
const route = useRoute();
const router = useRouter();
const store = useStore();
const { t } = useI18n();

// Define props
const props = defineProps({
  // widget definitions (source of truth lives in the parent)
  widgets: {
    type: Array,
    default: () => []
  },
  // dashboard-wide chart color palette
  colorScheme: {
    type: String,
    default: 'rainbow'
  },
  // bumped by the host when a dashboard is saved, renamed or deleted
  dashboardsVersion: {
    type: Number,
    default: 0
  }
});

// Define emits
const emit = defineEmits(['widget-config-changed', 'streaming-state', 'canceled-state']);

// Save a pending promise to be able to cancel it
let pendingPromise;
let loadSeq = 0; // numbers the loads, so one a newer load replaced can tell

// Sortable instance for drag-and-drop reordering
let sortableInstance = null;

// Computed properties
const user = computed(() => store.state.user);

// Timeline-data-filter field objects for the timeline widget's series selector
// (the user's configured timeline metrics, resolved to field objects)
const timelineDataFilters = computed(() => (user.value?.settings?.timelineDataFilters || [])
  .map(f => FieldService.getField(f)).filter(Boolean));

// A timeline widget's drag-select updates the dashboard time range (mirrors the
// old pinned timeline): commit the new range and push it onto the URL to reload.
const onTimeRange = (times) => {
  if (!times?.startTime || !times?.stopTime) { return; }
  store.commit('setTimeRange', 0); // custom range
  store.commit('setTime', times);
  if (route.query.date !== undefined ||
      route.query.startTime !== times.startTime || route.query.stopTime !== times.stopTime) {
    router.push({
      query: { ...route.query, date: undefined, startTime: times.startTime, stopTime: times.stopTime }
    });
  }
};

// Per-widget grid span: 1-4 columns (grid is 4 cols wide) / 1-8 rows. Rows are a
// fine 160px unit, so a chart (default 3 rows) is 480px while short widgets
// (stats/time) can be a single ~160px row.
const spanStyle = (w) => ({
  gridColumn: `span ${Math.min(4, Math.max(1, w?.width || 2))}`,
  gridRow: `span ${Math.min(8, Math.max(1, w?.height || 3))}`
});

// True when a widget has 2+ fields and a view mode that nests/compares them
// (pie/treemap → HierarchyWidget; table → MultiFieldTableWidget).
const isMultiField = (w) => allowsMultiField(w?.viewMode) && widgetFields(w).length > 1;
// a split pie (waffle) draws one small pie (waffle) per split value from the
// hierarchy endpoint
const isSplitPie = (w) => w?.viewMode === 'pie' && !!w.splitField;
const isSplitWaffle = (w) => w?.viewMode === 'waffle' && !!w.splitField;
// stream-mode widgets the host stream doesn't feed: they fetch for themselves
const selfFetches = (w) => isMultiField(w) || isSplitPie(w) || isSplitWaffle(w);

const merged = computed(() => mergesClusters(route));
const needsOneCluster = (w) => merged.value && needsPercentiles(w);
// the widgets the host stream feeds
const isStreamed = (w) => !!w.field && isStreamMode(w.viewMode) && !selfFetches(w) && !needsOneCluster(w);

// Drag-to-resize: a handle on the right edge changes width (1-4 cols), the bottom
// edge changes height (1-8 rows), the corner does both. Deltas snap to the grid
// (4 equal columns + 8px gap; 160px row unit). Persists on release.
const GRID_GAP = 8; // 0.5rem gap between cells (matches .charts-container gap)
const ROW_UNIT = 160; // grid-auto-rows
const startResize = (w, evt, axis) => {
  const wrapperEl = evt.currentTarget.closest('.widget-wrapper');
  if (!wrapperEl) { return; }
  const startRect = wrapperEl.getBoundingClientRect();
  const startCols = Math.min(4, Math.max(1, w.width || 2));
  const cellW = (startRect.width - (startCols - 1) * GRID_GAP) / startCols;

  const onMove = (e) => {
    // re-read position each frame so reflow (wrapping) doesn't skew the math
    const r = wrapperEl.getBoundingClientRect();
    if (axis !== 'y') {
      const cols = Math.round((e.clientX - r.left + GRID_GAP) / (cellW + GRID_GAP));
      w.width = Math.min(4, Math.max(1, cols));
    }
    if (axis !== 'x') {
      const rows = Math.round((e.clientY - r.top + GRID_GAP) / (ROW_UNIT + GRID_GAP));
      w.height = Math.min(8, Math.max(1, rows));
    }
  };
  const onUp = () => {
    window.removeEventListener('mousemove', onMove);
    window.removeEventListener('mouseup', onUp);
    document.body.style.userSelect = '';
    document.body.style.cursor = '';
    emitWidgetConfigChange(); // persist new spans
    window.dispatchEvent(new Event('resize')); // nudge chart/map reflow
  };

  document.body.style.userSelect = 'none';
  document.body.style.cursor = axis === 'x' ? 'ew-resize' : (axis === 'y' ? 'ns-resize' : 'nwse-resize');
  window.addEventListener('mousemove', onMove);
  window.addEventListener('mouseup', onUp);
};

// Reactive state
const summary = ref(null);
// the stats chunk (sessions, bytes, first and last packet), null until it's in
const statsChunk = computed(() => (summary.value?.sessions !== undefined ? summary.value : null));
const error = ref('');
const widgetContainer = ref(null);
// scroll container provided by the page shell (PageLayout)
const pageScrollEl = inject('pageScrollEl', null);
const canceled = ref(false);
const streaming = ref(false);
// bumped on every (re)load so self-fetching view modes (e.g. heatmap) refetch
const reloadNonce = ref(0);
// briefly highlights a freshly-added widget so it's noticed after scrolling
const flashWidgetId = ref('');

// Per-widget edit modal state
const editModalShow = ref(false);
const editingWidget = ref(null);

// Shared tooltip state - one tooltip to rule them all
const tooltipVisible = ref(false);
const tooltipData = ref(null);
const tooltipPosition = ref({ x: 0, y: 0 });
const tooltipPercentage = ref(null);
const tooltipFieldConfig = ref(null);
const tooltipMetricType = ref('sessions');
const tooltipMetricAgg = ref('sum');
const tooltipSplit = ref(null);
const tooltipRows = ref(null); // a combo's or scatter's metrics, formatted

// Save SVG as PNG will be loaded lazily (for export functionality)
let saveSvgAsPng;

// Build a render entry (widget definition + data state) from a definition.
// Only configured stream-mode widgets (bar/pie/table) start loading; an
// unconfigured widget (no field) shows its configure state, and self-fetch
// view modes (heatmap/treemap) manage their own loading.
const makeEntry = (def) => ({
  ...def,
  data: [],
  // only single-field stream widgets are fed by the host stream; multi-field
  // pie/table and self-fetch modes manage their own loading
  loading: isStreamed(def),
  error: null
});

// Each widget as saved-graph data (null for the ones that aren't graphs), so
// the card can offer "save as graph"; the card opens the dialog through the
// provided function rather than threading an event through every widget.
// Built from the definitions, so streamed data chunks don't rebuild it.
// A graph has no controls, so its filter keeps the ${name} values picked now
// the variables the other controls set, which the one being edited can't reuse
const takenVariables = computed(() => props.widgets
  .filter(w => w.viewMode === 'control' && w.field && w.id !== editingWidget.value?.id)
  .map(controlVariable));

const widgetGraphs = computed(() => {
  const graphs = Object.create(null); // keyed by widget ids from saved/shared configs
  const vars = store.state.dashboardVariables;
  for (const w of props.widgets) {
    if (widgetIsGraph(w)) { graphs[w.id] = graphFromWidget({ ...w, expression: substituteExpression(w.expression, vars) || '' }); }
  }
  return graphs;
});
const graphSaveShow = ref(false);
const graphToSave = ref(null);
const snackbar = ref({ show: false, text: '', color: 'success' });
provide('saveWidgetGraph', (graph) => {
  graphToSave.value = graph;
  graphSaveShow.value = true;
});
const onGraphSaved = () => {
  snackbar.value = { show: true, text: t('spigraph.graphs.saved'), color: 'success' };
};

// The full page (SPI Graph / Sessions) showing what each widget shows, by
// widget id; computed so re-renders (tooltips, streamed chunks) reuse them
const widgetLinks = computed(() => {
  const links = Object.create(null); // keyed by widget ids from saved/shared configs
  for (const w of summary.value?.fields || []) { links[w.id] = widgetFullPageLink(route, store, w); }
  return links;
});

// Rows describing a widget's configuration that isn't visible on the card
// itself (metric, limit/order, local filter, saved view), shown in the header
// info tooltip.
const widgetInfo = (w) => {
  if (!w) { return []; }
  const rows = [];

  const exps = widgetFields(w);
  if (exps.length) {
    const names = exps.map(e => FieldService.getField(e, true)?.friendlyName || e).join(', ');
    rows.push({ label: t(exps.length > 1 ? 'sessions.summary.widget.fields' : 'sessions.summary.widget.field'), value: names });
  }

  // a box plot's metric is the spread it draws, its values ranked by their
  // sessions or by an aggregation of it
  if (isBoxMode(w.viewMode)) {
    const metric = boxMetric(w);
    const rank = boxRank(w);
    rows.push({ label: t('sessions.summary.widget.metric'), value: metricLabel(metric, 'sum', t) });
    rows.push({ label: t('sessions.summary.widget.rankBy'), value: rank === 'sessions' ? t('sessions.summary.sessions') : `${t(`sessions.summary.agg.${rank}`)} ${metricLabel(metric, 'sum', t)}` });
    rows.push({ label: t('sessions.summary.boxplotView'), value: t('sessions.summary.box.legend') });
  } else if (hasMetric(w.viewMode)) {
    // metric only applies to the metric-driven charts / tables
    const agg = hasMetricAgg(w.viewMode) ? w.metricAgg : 'sum';
    const metricName = (m) => metricLabel(m, agg, t);
    const metricExps = (Array.isArray(w.metrics) && w.metrics.length) ? w.metrics : [w.metricType || 'sessions'];
    rows.push({ label: t('sessions.summary.widget.metric'), value: metricExps.map(metricName).join(', ') });
    if (metricExps.length > 1 && w.sortMetric) {
      rows.push({ label: t('sessions.summary.widget.sortBy'), value: metricName(w.sortMetric) });
    }
  }
  // a percentile ranks the values with the most sessions, and the field has more
  if (w.rankedAmong > 0) {
    rows.push({ label: t('sessions.summary.widget.rankedAmong'), value: t('sessions.summary.widget.rankedAmongValue', { count: commaString(w.rankedAmong) }) });
  }
  // a combo's bars and line, a scatter's x, y and bubble size
  const slots = metricSlots(w.viewMode);
  if (slots) {
    const agg = w.metricAgg || 'sum';
    slotMetrics(w).forEach((m, i) => {
      if (!m) { return; }
      rows.push({ label: t(`sessions.summary.widget.metricSlot-${slots[i].key}`), value: metricLabel(m, m === 'sessions' ? 'sum' : agg, t) });
    });
  }

  if (allowsSplit(w.viewMode) && w.splitField) {
    const fieldName = FieldService.getField(w.splitField, true)?.friendlyName || w.splitField;
    let layout = '';
    if (w.viewMode === 'bar') { layout = `${t(`sessions.summary.widget.barMode-${w.barMode || 'stacked'}`)}, `; }
    if (w.viewMode === 'area') {
      layout = `${t(`sessions.summary.widget.areaMode-${w.barMode === 'grouped' ? 'grouped' : 'stacked'}`)}, `;
    } else if (w.viewMode === 'timeline') {
      const mode = w.barMode === 'grouped' ? 'grouped' : w.seriesType === 'lines' ? 'stackedLines' : 'stacked';
      layout = `${t(`sessions.summary.widget.seriesMode-${mode}`)}, `;
    }
    rows.push({ label: t('sessions.summary.widget.splitField'), value: `${fieldName} (${layout}${w.splitLength || 5})` });
  }

  if ((w.viewMode === 'bar' || isBoxMode(w.viewMode)) && w.orientation === 'horizontal') {
    rows.push({ label: t('sessions.summary.widget.orientation'), value: t('sessions.summary.widget.orientation-horizontal') });
  }
  // a split timeline's bars or lines are already in its split row
  if (w.viewMode === 'timeline' && !w.splitField && w.seriesType === 'lines') {
    rows.push({ label: t('sessions.summary.widget.seriesMode'), value: t('sessions.summary.widget.seriesType-lines') });
  }
  if ((isTimelineMode(w.viewMode) || w.viewMode === 'scatter' || isBoxMode(w.viewMode)) && w.yScale && w.yScale !== 'linear') {
    rows.push({ label: t('sessions.summary.widget.yScale'), value: t(`sessions.summary.widget.yScale-${w.yScale}`) });
  }
  if (w.sparkline && ((w.viewMode === 'metric' && !w.field) || (w.viewMode === 'table' && widgetFields(w).length === 1))) {
    rows.push({ label: t('sessions.summary.widget.sparkline'), value: t('common.yes') });
  }

  if (allowsBucketInterval(w.viewMode) && w.bucketInterval > 0) {
    rows.push({ label: t('sessions.summary.widget.bucketInterval'), value: `${w.bucketInterval}` });
  }

  if (w.viewMode === 'control') {
    rows.push({ label: t('sessions.summary.widget.variable'), value: `\${${controlVariable(w)}}` });
    rows.push({ label: t('sessions.summary.widget.applyAll'), value: t(w.applyAll !== false ? 'common.yes' : 'common.no') });
  }

  if (isTreeMode(w.viewMode)) {
    rows.push({ label: t('sessions.summary.widget.treeRoot'), value: w.treeRoot || t('sessions.summary.widget.treeRootAuto') });
    rows.push({ label: t('sessions.summary.widget.treeDepth'), value: `${w.treeDepth || 3}` });
  }

  if (w.viewMode === 'circle') {
    const db = circleColorDbField(w.colorField);
    rows.push({ label: t('sessions.summary.widget.colorField'), value: FieldService.getField(db, true)?.friendlyName || db });
    rows.push({ label: t('sessions.summary.widget.maxNodes'), value: `${w.maxNodes || DEFAULT_CIRCLE_MAX_NODES}` });
  }

  if (isGaugeMode(w.viewMode)) {
    const parts = [];
    if (w.gaugeShape && w.gaugeShape !== 'arc') { parts.push(t(`sessions.summary.widget.gaugeShape-${w.gaugeShape}`)); }
    if (w.gaugeMax > 0) { parts.push(`${t('sessions.summary.widget.gaugeMax')} ${w.gaugeMax}`); }
    if (w.gaugeWarn > 0) { parts.push(`${t('sessions.summary.widget.gaugeWarn')} ${w.gaugeWarn}`); }
    if (w.gaugeCrit > 0) { parts.push(`${t('sessions.summary.widget.gaugeCrit')} ${w.gaugeCrit}`); }
    if (parts.length) { rows.push({ label: t('sessions.summary.gaugeView'), value: parts.join(', ') }); }
  } else if (hasLevels(w.viewMode) && (w.gaugeWarn > 0 || w.gaugeCrit > 0 || (w.viewMode === 'metric' && w.gaugeMax > 0))) {
    const parts = [];
    if (w.viewMode === 'metric' && w.gaugeMax > 0) { parts.push(`${t('sessions.summary.widget.gaugeMax')} ${w.gaugeMax}`); }
    if (w.gaugeWarn > 0) { parts.push(`${t('sessions.summary.widget.gaugeWarn')} ${w.gaugeWarn}`); }
    if (w.gaugeCrit > 0) { parts.push(`${t('sessions.summary.widget.gaugeCrit')} ${w.gaugeCrit}`); }
    rows.push({ label: t('sessions.summary.widget.levels'), value: parts.join(', ') });
  }
  if (showsPercent(w)) {
    rows.push({ label: t('sessions.summary.widget.percentOf'), value: w.percentOf || t('sessions.summary.widget.percentOfAll') });
  }
  if (isTimelineMode(w.viewMode) && w.annotations?.length) {
    rows.push({ label: t('sessions.summary.widget.annotations'), value: w.annotations.map(a => annotationLabel(a) || noteTimeText(a.time, store.state.user?.settings?.timezone)).join(', ') });
  }
  if (isTimelineMode(w.viewMode) && w.seriesMath) {
    rows.push({ label: t('sessions.summary.widget.seriesMath'), value: t(`sessions.summary.widget.seriesMath-${w.seriesMath}`) });
  }
  // a movers table always compares, a day back unless set
  const compare = w.compare || (isMoversMode(w.viewMode) ? 'day' : '');
  if (compare && allowsCompare(w)) {
    rows.push({ label: t('sessions.summary.widget.compare'), value: t(`sessions.summary.widget.compare-${compare}`) });
  }
  if (isMoversMode(w.viewMode) && w.moversShow && w.moversShow !== 'all') {
    rows.push({ label: t('sessions.summary.widget.moversShow'), value: t(`sessions.summary.widget.moversShow-${w.moversShow}`) });
  }

  // The limit row reads as a session sample for connections, a Top/Bottom N for
  // the modes whose fetch passes an order, rows plus their sort for a sessions
  // list, and a plain cap for the rest
  if (hasLength(w.viewMode)) {
    const limit = w.length || defaultLength(w.viewMode);
    if (isListMode(w.viewMode)) {
      const sortName = w.sortField ? (FieldService.getField(w.sortField, true)?.friendlyName || w.sortField) : t('sessions.summary.widget.sortStopTime');
      rows.push({ label: t('sessions.summary.widget.rows'), value: `${limit}` });
      rows.push({ label: t('sessions.summary.widget.sortBy'), value: `${sortName} (${t(`sessions.summary.widget.sort-${w.order === 'asc' ? 'asc' : 'desc'}`)})` });
    } else if (isSampleSize(w.viewMode)) {
      rows.push({ label: t('sessions.summary.widget.sampleSize'), value: `${limit}` });
    } else if (hasOrder(w.viewMode) && w.orderBy === 'key') {
      // ordered by the field's own value: the N smallest or largest
      const orderLabel = t(`sessions.summary.widget.sort-${w.order === 'asc' ? 'asc' : 'desc'}`);
      rows.push({ label: t('sessions.summary.widget.limit'), value: `${limit} (${t('sessions.summary.widget.orderBy-key')}, ${orderLabel})` });
    } else if (hasOrder(w.viewMode)) {
      rows.push({ label: t('sessions.summary.widget.limit'), value: t(w.order === 'asc' ? 'sessions.summary.bottomCount' : 'sessions.summary.topCount', { count: limit }) });
    } else {
      rows.push({ label: t('sessions.summary.widget.limit'), value: `${limit}` });
    }
  }

  if (w.view) {
    const v = (store.state.views || []).find(x => x.id === w.view || x.name === w.view);
    rows.push({ label: t('sessions.summary.widget.localView'), value: v?.name || w.view });
  }
  if (w.expression) {
    rows.push({ label: t('sessions.summary.widget.localFilter'), value: w.expression });
  }
  if (store.state.dashboardExpression && !isNavMode(w.viewMode) && !isStaticMode(w.viewMode)) {
    rows.push({ label: t('sessions.summary.widget.dashboardFilter'), value: store.state.dashboardExpression });
  }
  // the search the widget actually sends: the search bar, the dashboard
  // filter, the controls' picks and its own filter and view, ANDed
  if (!isNavMode(w.viewMode) && !isStaticMode(w.viewMode)) {
    rows.push({ label: t('sessions.summary.widget.fullSearch'), value: combinedExpression(route, store, w) || t('sessions.summary.widget.fullSearchNone') });
  }

  return rows;
};

// Cancel an in-progress summary stream
const cancelLoading = () => {
  if (!pendingPromise) return;

  // Cancel ES task server-side (fire and forget)
  ConfigService.cancelEsTask(pendingPromise.cancelId).catch(() => {});

  // Abort client-side fetch
  pendingPromise.controller.abort();
  pendingPromise = null;

  // Update state
  canceled.value = true;
  streaming.value = false;

  // Mark still-loading widgets as cancelled
  if (summary.value?.fields) {
    for (let i = 0; i < summary.value.fields.length; i++) {
      if (summary.value.fields[i].loading) {
        summary.value.fields[i] = {
          ...summary.value.fields[i],
          loading: false,
          error: t('sessions.summary.canceledSearch')
        };
      }
    }
  }
};

// Build the common request body from current route/store state. `statsless`
// skips the server's Phase-1 stats/map/graph for incremental single-widget
// fetches (add/edit/retry) — the dashboard stats don't change for those.
const buildRequestBody = (widgetDefs, cancelId, statsless = false) => {
  const body = {
    cancelId,
    widgets: widgetDefs.map(w => summaryRequestWidget(w, store))
  };

  if (statsless) { body.noStats = true; }
  // no widget shows a value's bytes and packets, and summing them is most of
  // a count only search
  body.noValueTotals = true;

  // the global search, and the dashboard's own filter; the server ANDs each
  // widget's local filter on top
  setSummaryExpressions(route, store, body);
  body.dashboardPage = dashboardPageQuery(route); // the history logs the call as the dashboard's

  const routeParams = ['view', 'bounding', 'interval', 'cluster'];
  for (const param of routeParams) {
    if (route.query[param]) {
      body[param] = route.query[param];
    }
  }

  if (route.query.spanning === 'true') {
    body.spanning = true;
  }

  if (route.query.start) { body.start = route.query.start; }

  if (parseInt(store.state.timeRange, 10) === -1) {
    body.date = store.state.timeRange;
  } else {
    body.startTime = store.state.time.startTime;
    body.stopTime = store.state.time.stopTime;
  }

  // The dashboard's visualizations fetch their own data — timeline & map
  // self-fetch spigraph, stats/time use the top-level counts — so the global
  // stats fetch no longer needs the graph (facets) or map aggregations. Still
  // bypass the sessions-page large-dataset toggle so the stat counts aggregate.
  store.commit('setDisabledAggregations', false);

  return body;
};

// Merge a streamed field chunk (keyed by widget id) into the matching entry
const mergeFieldChunk = (chunk) => {
  if (!summary.value?.fields) return;
  const index = summary.value.fields.findIndex(f => f.id === chunk.id);
  if (index === -1) return;
  summary.value.fields[index] = {
    ...summary.value.fields[index],
    data: chunk.data || [],
    otherData: chunk.other || null, // the pie's "Other" share, when asked for
    rankedAmong: chunk.rankedAmong || 0, // a percentile ranking only looked at this many values
    loading: false,
    // a bad search expression has its key beside the English
    error: chunk.error ? resolveMessage({ text: chunk.error, i18n: chunk.errorI18n, i18nParams: chunk.errorI18nParams }, t) : null
  };
};

// a streamed widget chunk's query time, for the footer and the widget's card
const trackChunk = (query, chunk) => {
  const def = props.widgets.find(w => w.id === chunk.id);
  addQueryPart(query, {
    label: def?.title || defaultWidgetTitle(def),
    owner: chunk.id,
    serverMs: chunk.took,
    status: chunk.error ? 'error' : 'ok',
    // a twin widget's copy of another's search (the server ran it once)
    shared: chunk.shared === true
  });
};

// the widgets still loading from one fetch show its failure, with a retry
const markErrored = (widgetDefs, message) => {
  if (!summary.value?.fields) { return; }
  for (const def of widgetDefs) {
    const index = summary.value.fields.findIndex(f => f.id === def.id);
    if (index !== -1 && summary.value.fields[index].loading) {
      summary.value.fields[index] = { ...summary.value.fields[index], loading: false, error: message };
    }
  }
};

// Fetch a subset of widgets and merge them into the existing summary. These are
// incremental (add/edit/retry) so the dashboard stats are already loaded — skip
// recomputing them server-side.
const fetchWidgets = async (widgetDefs) => {
  if (!widgetDefs.length) return;
  const cancelId = Utils.createRandomString();
  const body = buildRequestBody(widgetDefs, cancelId, true);

  const controller = new AbortController();
  const query = startQuery({ url: 'api/sessions/summary', method: 'POST' });
  let serverMs;
  let searchFailed = false;

  try {
    const fetchResponse = await fetch('api/sessions/summary', {
      method: 'POST',
      headers: setReqHeaders({ 'Content-Type': 'application/json' }),
      body: JSON.stringify(body),
      signal: controller.signal
    });

    serverMs = fetchResponse.headers.get('x-arkime-response-time');
    if (!fetchResponse.ok) {
      throw new Error(fetchResponse.statusText);
    }

    const reader = fetchResponse.body.getReader();
    let buffer = '';

    while (true) {
      const { done, value } = await reader.read();
      if (done) break;

      buffer += decoder(value);

      let pos;
      while ((pos = buffer.indexOf('\n')) > -1) {
        let line = buffer.slice(0, pos);
        buffer = buffer.slice(pos + 1);

        // Drop the leading '[' (first line) or ',' (subsequent lines)
        line = line.slice(1);

        const chunk = parseChunk(line);
        if (chunk?.bsqErr) {
          // the search itself failed (a time limit, a bad expression): the
          // stream has no widget chunks, so say so on each widget asked for
          searchFailed = true;
          markErrored(widgetDefs, resolveMessage({ text: String(chunk.bsqErr), i18n: chunk.i18n, i18nParams: chunk.i18nParams }, t));
        } else if (chunk && chunk.id) {
          // Only process widget chunks — ignore the stats chunk
          mergeFieldChunk(chunk);
          trackChunk(query, chunk);
        }
      }
    }
    // without stats, the time to the first chunk is the first widget's time,
    // which its part already has, so only a failed search keeps the request's time
    finishQuery(query, searchFailed ? { serverMs, error: true } : {});
  } catch (err) {
    finishQuery(query, { serverMs, error: err });
    if (err.name === 'AbortError') return;
    markErrored(widgetDefs, err.message || String(err));
  }
};

// Retry a single failed widget
const retryWidget = (id) => {
  if (!summary.value?.fields) return;

  const index = summary.value.fields.findIndex(f => f.id === id);
  if (index === -1) return;

  // Reset to loading state (keep the definition)
  summary.value.fields[index] = { ...summary.value.fields[index], data: [], loading: true, error: null };

  fetchWidgets([summary.value.fields[index]]);
};

// Retry all failed widgets at once
const retryAllFailed = () => {
  if (!summary.value?.fields) return;

  const errored = summary.value.fields.filter(f => f.error);
  if (!errored.length) return;

  // Reset all errored widgets to loading
  for (const w of errored) {
    const index = summary.value.fields.findIndex(f => f.id === w.id);
    if (index !== -1) {
      summary.value.fields[index] = { ...summary.value.fields[index], data: [], loading: true, error: null };
    }
  }

  // Clear canceled state since user is retrying
  canceled.value = false;

  fetchWidgets(errored.map(w => summary.value.fields.find(f => f.id === w.id)));
};

// Methods
const generateSummary = async () => {
  // signal self-fetching view modes (e.g. heatmap) to refetch on every reload
  reloadNonce.value++;
  const seq = ++loadSeq;

  // Note: an empty dashboard still requests (widgets: []) so the capture-stats
  // band shows real numbers, consistent with a dashboard of only self-fetch widgets.
  canceled.value = false;
  streaming.value = true;

  // Abort any previous pending request
  if (pendingPromise) {
    pendingPromise.controller.abort();
    pendingPromise = null;
  }

  error.value = '';
  // The widgets are up right away, so the ones that fetch for themselves
  // start without waiting for the stats; the stats and time widgets, and
  // the stream-fed ones, show their loading state until their chunk is in.
  // The entries keep their ids, so a reload refreshes the widgets in place.
  summary.value = { fields: props.widgets.map(makeEntry) };

  const query = startQuery({ url: 'api/sessions/summary', method: 'POST' });
  let serverMs;

  try {
    // Create unique cancel id to make cancel req for corresponding es task
    const cancelId = Utils.createRandomString();

    // Stream only single-field stream-mode widgets; heatmap/treemap/intersection
    // and multi-field pie/table self-fetch. An empty list still returns the stats chunk.
    const fieldDefs = props.widgets.filter(isStreamed);
    const body = buildRequestBody(fieldDefs, cancelId);

    // Create abort controller for request cancellation
    const controller = new AbortController();
    pendingPromise = { controller, cancelId };

    // Make direct fetch call
    const fetchResponse = await fetch('api/sessions/summary', {
      method: 'POST',
      headers: setReqHeaders({ 'Content-Type': 'application/json' }),
      body: JSON.stringify(body),
      signal: controller.signal
    });

    // the time to the first chunk: the stats, the widgets' times are its parts
    serverMs = fetchResponse.headers.get('x-arkime-response-time');
    if (!fetchResponse.ok) {
      throw new Error(fetchResponse.statusText);
    }

    // Stream the response using newline-delimited JSON
    const reader = fetchResponse.body.getReader();
    let buffer = '';

    // Handle each parsed chunk
    const handleChunk = (chunk) => {
      // Check for query errors (can come as first chunk)
      if (chunk.bsqErr) {
        throw Object.assign(new Error(chunk.bsqErr), { i18n: chunk.i18n, i18nParams: chunk.i18nParams });
      }

      // First chunk has summary stats (sessions, packets, bytes, etc.) + map/graph
      // which now feed the stats/time/timeline/map widgets directly.
      if (chunk.sessions !== undefined) {
        // the render entries were made when the load started
        summary.value = { ...chunk, fields: summary.value?.fields ?? props.widgets.map(makeEntry) };
      } else if (chunk.id) {
        // Widget chunks have an id - find and update the placeholder
        mergeFieldChunk(chunk);
        trackChunk(query, chunk);
      }
      // Empty object {} signals stream end (ignore)
    };

    // Process the stream
    // Format: [{first}\n,{second}\n,{third}\n...{}]
    while (true) {
      const { done, value } = await reader.read();

      if (done) {
        // Process any remaining buffer (shouldn't normally have anything)
        break;
      }

      buffer += decoder(value);

      // Process complete lines (newline-delimited JSON)
      let pos;
      while ((pos = buffer.indexOf('\n')) > -1) {
        let line = buffer.slice(0, pos);
        buffer = buffer.slice(pos + 1);

        // Drop the leading '[' (first line) or ',' (subsequent lines)
        line = line.slice(1);

        const chunk = parseChunk(line);
        if (chunk) handleChunk(chunk);
      }
    }

    pendingPromise = null;
    streaming.value = false;
    finishQuery(query, { serverMs });
  } catch (err) {
    finishQuery(query, { serverMs, error: err });
    if (err.name === 'AbortError') {
      // Request was cancelled, don't show as error. A reload cancels the
      // load before it, which finds out here after the new one has started:
      // that one is streaming.
      if (seq === loadSeq) { streaming.value = false; }
      return;
    }
    pendingPromise = null;
    streaming.value = false;
    console.error('Error generating summary:', err);
    error.value = resolveMessage(err, t) || String(err);
  }
};

// Shared tooltip methods
const showTooltip = (evt) => {
  tooltipData.value = evt.data;
  tooltipPosition.value = evt.position;
  tooltipPercentage.value = evt.percentage !== undefined ? evt.percentage : null;
  tooltipFieldConfig.value = evt.fieldConfig;
  tooltipMetricType.value = evt.metricType || 'sessions';
  tooltipMetricAgg.value = evt.metricAgg || 'sum';
  tooltipSplit.value = evt.split || null;
  tooltipRows.value = evt.rows || null;
  tooltipVisible.value = true;
};

const hideTooltip = () => {
  tooltipVisible.value = false;
  tooltipData.value = null;
  tooltipPercentage.value = null;
  tooltipFieldConfig.value = null;
  tooltipMetricType.value = 'sessions';
  tooltipMetricAgg.value = 'sum';
  tooltipSplit.value = null;
  tooltipRows.value = null;
};

// Close tooltip on outside click
const handleClickOutside = (e) => {
  if (tooltipVisible.value && !e.target.closest('.summary-tooltip')) {
    hideTooltip();
  }
};

// Export individual chart as PNG
const exportChart = async (svgId, filename) => {
  try {
    if (!saveSvgAsPng) {
      const saveSvgAsPngModule = await import('save-svg-as-png');
      saveSvgAsPng = saveSvgAsPngModule;
    }

    // Get computed colors from CSS variables
    const foregroundColor = themedColor('foreground', '#000000');
    const backgroundColor = themedColor('background', '#ffffff');

    // Find the SVG element
    const svgElement = document.getElementById(svgId);
    if (!svgElement) {
      return;
    }

    // Export the chart as PNG
    await saveSvgAsPng.saveSvgAsPng(
      svgElement,
      `arkime-summary-${filename}.png`,
      {
        backgroundColor,
        modifyCss: (selector, properties) => {
          if (selector.includes('text')) {
            properties = `fill: ${foregroundColor}; ${properties}`;
          }
          return selector + '{' + properties + '}';
        }
      }
    );
  } catch (err) {
    error.value = t('sessions.summary.exportChartFailed');
  }
};

// Chart (bar/pie) export → PNG. Table widgets self-fetch and own their CSV export.
const handleWidgetExport = (widget, svgId) => {
  exportChart(svgId, widget.field);
};

// Temporarily add count labels to an SVG for export, returns a cleanup function
const addExportCountLabels = (svg, data, metricType, foregroundColor) => {
  const NS = 'http://www.w3.org/2000/svg';
  const added = [];

  const metricIsBytes = /bytes/i.test(metricType || '');
  const formatValue = (val) => {
    if (metricIsBytes) return humanReadableBytes(val || 0);
    return commaString(val || 0);
  };

  // Bar chart: add count text above each bar
  const bars = svg.querySelectorAll('rect.bar');
  if (bars.length > 0) {
    const g = bars[0].parentNode;
    bars.forEach((bar, i) => {
      if (i >= data.length) return;
      const x = parseFloat(bar.getAttribute('x'));
      const y = parseFloat(bar.getAttribute('y'));
      const width = parseFloat(bar.getAttribute('width'));
      const value = data[i]?.value || 0;

      const text = document.createElementNS(NS, 'text');
      text.setAttribute('x', String(x + width / 2));
      text.setAttribute('y', String(y - 5));
      text.setAttribute('text-anchor', 'middle');
      text.setAttribute('font-size', '10px');
      text.setAttribute('fill', foregroundColor);
      text.textContent = formatValue(value);
      g.appendChild(text);
      added.push(text);
    });
    return () => added.forEach(el => el.remove());
  }

  // Pie chart: add count text below each slice label
  const arcs = svg.querySelectorAll('g.arc');
  if (arcs.length > 0) {
    arcs.forEach((arc, i) => {
      if (i >= data.length) return;
      const existingText = arc.querySelector('text');
      if (!existingText || !existingText.textContent) return; // Skip tiny slices with no label
      const value = data[i]?.value || 0;
      const transform = existingText.getAttribute('transform');

      const countText = document.createElementNS(NS, 'text');
      countText.setAttribute('transform', transform);
      countText.setAttribute('text-anchor', 'middle');
      countText.setAttribute('font-size', '10px');
      countText.setAttribute('fill', foregroundColor);
      countText.setAttribute('dy', '1.2em');
      countText.textContent = formatValue(value);
      arc.appendChild(countText);
      added.push(countText);
    });
  }

  return () => added.forEach(el => el.remove());
};

// Export all chart widgets as a single PNG image
const exportAllPNG = async () => {
  try {
    if (!saveSvgAsPng) {
      const saveSvgAsPngModule = await import('save-svg-as-png');
      saveSvgAsPng = saveSvgAsPngModule;
    }

    if (!widgetContainer.value) return;

    // Get computed colors from CSS variables
    const foregroundColor = themedColor('foreground', '#000000');
    const backgroundColor = themedColor('background', '#ffffff');

    // Collect SVGs paired with their widget labels
    const wrappers = widgetContainer.value.querySelectorAll('.widget-wrapper');
    const entries = [];
    const cleanups = [];

    for (let i = 0; i < wrappers.length; i++) {
      const config = summary.value?.fields?.[i];
      if (!config || config.viewMode === 'table') continue; // Skip table widgets

      const svg = wrappers[i].querySelector('svg');
      if (!svg) continue; // Skip loading, error, or empty widgets
      const label = config?.title || FieldService.getField(config?.field, true)?.friendlyName || config?.field || '';
      const metricType = config?.metricType || 'sessions';
      const data = config?.data || [];

      // Temporarily add count labels to the live SVG
      const cleanup = addExportCountLabels(svg, data, metricType, foregroundColor);
      cleanups.push(cleanup);

      // Convert SVG to PNG data URI
      const uri = await saveSvgAsPng.svgAsPngUri(svg, {
        backgroundColor,
        modifyCss: (selector, properties) => {
          if (selector.includes('text')) {
            properties = `fill: ${foregroundColor}; ${properties}`;
          }
          return selector + '{' + properties + '}';
        }
      });

      entries.push({ uri, label });
    }

    // Remove all temporary count labels
    cleanups.forEach(fn => fn());

    if (!entries.length) return;

    // Load all images and measure dimensions
    const images = await Promise.all(entries.map(entry => new Promise((resolve, reject) => {
      const img = new Image();
      img.onload = () => resolve({ img, label: entry.label });
      img.onerror = reject;
      img.src = entry.uri;
    })));

    // Layout: stack vertically with a label row above each chart
    const labelHeight = 32;
    const padding = 16;
    const gap = 24;

    const canvasWidth = Math.max(...images.map(i => i.img.width)) + padding * 2;
    let canvasHeight = padding;
    for (let i = 0; i < images.length; i++) {
      canvasHeight += labelHeight + images[i].img.height;
      if (i < images.length - 1) canvasHeight += gap;
    }
    canvasHeight += padding;

    // Draw onto canvas
    const canvas = document.createElement('canvas');
    canvas.width = canvasWidth;
    canvas.height = canvasHeight;
    const ctx = canvas.getContext('2d');

    // Background
    ctx.fillStyle = backgroundColor;
    ctx.fillRect(0, 0, canvasWidth, canvasHeight);

    // Draw each chart with its label
    ctx.fillStyle = foregroundColor;
    ctx.font = 'bold 16px sans-serif';
    ctx.textBaseline = 'middle';

    let y = padding;
    for (const { img, label } of images) {
      ctx.fillStyle = foregroundColor;
      ctx.fillText(label, padding, y + labelHeight / 2);
      y += labelHeight;
      ctx.drawImage(img, padding, y);
      y += img.height + gap;
    }

    // Download
    canvas.toBlob((blob) => {
      const url = URL.createObjectURL(blob);
      const a = document.createElement('a');
      a.href = url;
      a.download = 'arkime-summary-export.png';
      a.click();
      URL.revokeObjectURL(url);
    });
  } catch (err) {
    error.value = t('sessions.summary.exportSummaryFailed');
  }
};

// Initialize drag-and-drop reordering with Sortable.js
// NOTE: We use forceFallback + custom scrollFn because:
// 1. forceFallback is needed for consistent cross-browser drag behavior
// 2. SortableJS's scrollSpeed option only works with native HTML5 drag-and-drop,
//    not in fallback mode, so we implement custom scroll speed logic
const initializeDragDrop = () => {
  if (!widgetContainer.value) return;

  const scrollSensitivity = 200;
  const minScrollSpeed = 50;
  const maxScrollSpeed = 300;

  // the page shell's scroll container is the scroller (not the document)
  const scrollTarget = () => pageScrollEl?.value || document.documentElement;

  sortableInstance = Sortable.create(widgetContainer.value, {
    animation: 100,
    handle: '.widget-drag',
    draggable: '.widget-wrapper',
    ghostClass: 'widget-ghost',
    chosenClass: 'widget-chosen',
    scroll: scrollTarget(),
    scrollSensitivity,
    bubbleScroll: true,
    forceFallback: true,
    fallbackOnBody: true,
    scrollFn: (offsetX, offsetY, originalEvent) => {
      // Custom scroll function for dynamic speed based on cursor proximity to edge
      // offsetY is negative when near top, positive when near bottom
      if (offsetY !== 0 && originalEvent) {
        const el = scrollTarget();
        const rect = el.getBoundingClientRect();
        const cursorY = originalEvent.clientY;

        // Calculate distance from the scroller edge being scrolled toward
        const distanceFromEdge = offsetY < 0 ? cursorY - rect.top : rect.bottom - cursorY;

        // Calculate speed: closer to edge = faster scroll
        const ratio = 1 - (distanceFromEdge / scrollSensitivity);
        const speed = minScrollSpeed + (ratio * (maxScrollSpeed - minScrollSpeed));

        // Apply scroll in the appropriate direction
        el.scrollTop += offsetY > 0 ? speed : -speed;
      }
    },
    onSort: (evt) => {
      const oldIndex = evt.oldIndex;
      const newIndex = evt.newIndex;
      // Reorder the local data to match the new DOM order
      if (summary.value?.fields && oldIndex !== newIndex) {
        const w = summary.value.fields.splice(oldIndex, 1)[0];
        summary.value.fields.splice(newIndex, 0, w);
        // Emit the new full widget order to parent to persist
        emitWidgetConfigChange();
      }
    }
  });
};

// Watch for summary data to load, then initialize drag-drop
watch(summary, (newVal) => {
  if (newVal?.fields?.length) {
    nextTick(() => {
      // Destroy existing instance to prevent duplicate handlers
      if (sortableInstance) {
        sortableInstance.destroy();
      }
      initializeDragDrop();
    });
  }
});

// Emit streaming/canceled state changes to parent
watch(streaming, (val) => { emit('streaming-state', val); });
watch(canceled, (val) => { emit('canceled-state', val); });

// On mount
// The request planner sends the requests of the widgets on screen first and
// holds the rest back a little. A widget not found is taken as on screen.
const widgetOnScreen = (id) => {
  if (id === undefined || id === null) { return true; }
  const el = document.querySelector(`[data-widget-id="${CSS.escape(String(id))}"]`);
  if (!el) { return true; }
  const r = el.getBoundingClientRect();
  return r.bottom > 0 && r.top < window.innerHeight && r.right > 0 && r.left < window.innerWidth;
};
setVisibilityProbe(widgetOnScreen);
// the widgets held back while off screen go as soon as they scroll into view
// (capture: the dashboard may scroll inside a container rather than the window)
let recheckFrame;
const onScrollRecheck = () => {
  if (recheckFrame) { return; }
  recheckFrame = requestAnimationFrame(() => { recheckFrame = undefined; recheckVisible(); });
};

onMounted(() => {
  document.addEventListener('click', handleClickOutside);
  window.addEventListener('scroll', onScrollRecheck, { capture: true, passive: true });
  window.addEventListener('resize', onScrollRecheck, { passive: true });
  generateSummary();
});

// On unmount
onBeforeUnmount(() => {
  document.removeEventListener('click', handleClickOutside);
  window.removeEventListener('keydown', onMaximizedKey);
  window.removeEventListener('scroll', onScrollRecheck, { capture: true });
  window.removeEventListener('resize', onScrollRecheck);
  if (recheckFrame) { cancelAnimationFrame(recheckFrame); }
  setVisibilityProbe(null);

  // Cancel any pending request on unmount
  if (pendingPromise) {
    pendingPromise.controller.abort();
    pendingPromise = null;
  }

  // Cleanup sortable instance
  if (sortableInstance) {
    sortableInstance.destroy();
    sortableInstance = null;
  }
});

/**
 * Open the edit modal for a widget
 */
const openEdit = (id) => {
  const w = summary.value?.fields?.find(f => f.id === id);
  if (w) {
    editingWidget.value = { ...w };
    editModalShow.value = true;
  }
};

/**
 * Close the edit modal. If a just-added field-bound widget was never configured
 * (no field), drop it so cancel doesn't leave a dangling "configure me" card.
 * Session-wide widgets (timeline/map/stats/time) are valid without a field.
 */
const onEditClose = () => {
  editModalShow.value = false;
  const id = editingWidget.value?.id;
  const entry = id && summary.value?.fields?.find(f => f.id === id);
  if (entry && (isFieldMode(entry.viewMode) || isGeoFieldMode(entry.viewMode) || isListMode(entry.viewMode)) && !entry.field) {
    removeWidgetLocal(entry);
  }
};

// self-fetch modes (heatmap/treemap/intersection + multi-field pie/table) react
// to a replaced entry via their own watchers; only single-field stream widgets
// refetch through the host, when the aggregation changed — including when
// switching back from a self-fetch mode (they have no streamed data yet)
const hostRefetches = (prev, updated) => {
  const becameStream = isStreamMode(updated.viewMode) && !isStreamMode(prev.viewMode);
  return isStreamMode(updated.viewMode) && !selfFetches(updated) && !needsOneCluster(updated) && (
    becameStream ||
    prev.field !== updated.field ||
    prev.length !== updated.length ||
    prev.order !== updated.order ||
    (prev.orderBy || 'value') !== (updated.orderBy || 'value') ||
    (prev.bucketInterval || 0) !== (updated.bucketInterval || 0) ||
    (prev.metricType || 'sessions') !== (updated.metricType || 'sessions') ||
    (prev.metricAgg || 'sum') !== (updated.metricAgg || 'sum') ||
    (prev.splitField || '') !== (updated.splitField || '') ||
    (prev.splitLength || 5) !== (updated.splitLength || 5) ||
    !!prev.other !== !!updated.other ||
    (prev.expression || '') !== (updated.expression || '') ||
    (prev.view || '') !== (updated.view || ''));
};

/**
 * Apply an edited widget; refetch only when data-affecting fields changed
 */
const onEditSave = (updated) => {
  editModalShow.value = false;
  if (!summary.value?.fields) return;
  const index = summary.value.fields.findIndex(f => f.id === updated.id);
  if (index === -1) return;

  const prev = summary.value.fields[index];
  const needsRefetch = hostRefetches(prev, updated);
  summary.value.fields[index] = { ...prev, ...updated };
  emitWidgetConfigChange();
  // a control renamed (or turned into another widget) leaves its picks in the
  // url under the old name, filtering nothing but kept in any shared link
  if (updated.viewMode !== 'control' || controlVariable(updated) !== controlVariable(prev)) { dropVariablePicks(prev); }

  if (needsRefetch) {
    summary.value.fields[index] = { ...summary.value.fields[index], data: [], loading: true, error: null };
    fetchWidgets([summary.value.fields[index]]);
  }
};

/**
 * Remove a widget locally (from its own menu) and persist
 */
// drop a control's picks from the url, unless another control still owns its variable
const dropVariablePicks = (widget) => {
  if (widget?.viewMode !== 'control') { return; }
  const varName = controlVariable(widget);
  const stillOwned = (summary.value?.fields || []).some(w => w !== widget && w.id !== widget.id && w.viewMode === 'control' && controlVariable(w) === varName);
  if (stillOwned || route.query[`var.${varName}`] === undefined) { return; }
  router.replace({ query: withoutVariableParams(route.query, [varName]) });
};

const removeWidgetLocal = (widget) => {
  if (!summary.value?.fields) return;
  const index = summary.value.fields.findIndex(f => f.id === widget.id);
  if (index !== -1) {
    summary.value.fields.splice(index, 1);
    dropVariablePicks(widget);
  }
  emitWidgetConfigChange();
};

/**
 * Emits the current widget configuration to parent (for persistence)
 */
const emitWidgetConfigChange = () => {
  emit('widget-config-changed', getWidgets());
};

/**
 * Gets the current widget definitions for saving
 */
const getWidgets = () => (summary.value?.fields || []).map(normalizeWidget);

// Scroll a (possibly off-screen) widget into view and briefly highlight it
const scrollToWidget = (id) => {
  nextTick(() => {
    const el = widgetContainer.value?.querySelector(`[data-widget-id="${id}"]`);
    if (el) { el.scrollIntoView({ behavior: 'smooth', block: 'center' }); }
    flashWidgetId.value = id;
    setTimeout(() => { if (flashWidgetId.value === id) { flashWidgetId.value = ''; } }, 1800);
  });
};

// Add a single widget without re-fetching everything (parent-initiated)
const addWidget = (def) => {
  if (!summary.value?.fields) {
    // Summary hasn't loaded yet, need a full reload
    generateSummary();
    return;
  }

  summary.value.fields.push(makeEntry(def));
  // configured single-field stream widgets fetch immediately; self-fetch modes
  // (heatmap/treemap/intersection + multi-field pie/table) fetch themselves and an
  // unconfigured widget waits for its editor
  if (isStreamed(def)) {
    fetchWidgets([def]);
  }
  // bring the new widget into view + flash it (it may be below the fold)
  scrollToWidget(def.id);
};

// A widget shown over the whole page (its menu's Full screen), '' for none.
// Charts redraw at their new size on the window resize event, as after a
// drag resize
const maximizedId = ref('');
const toggleMaximize = (id) => {
  maximizedId.value = maximizedId.value === id ? '' : id;
  nextTick(() => window.dispatchEvent(new Event('resize')));
};
const onMaximizedKey = (e) => {
  if (e.key === 'Escape' && maximizedId.value) { toggleMaximize(maximizedId.value); }
};
watch(maximizedId, (id) => {
  if (id) { window.addEventListener('keydown', onMaximizedKey); } else { window.removeEventListener('keydown', onMaximizedKey); }
});
// a widget that is removed, or a dashboard that is replaced, ends it
watch(() => summary.value?.fields?.map(f => f.id), (ids) => {
  if (maximizedId.value && !ids?.includes(maximizedId.value)) { toggleMaximize(maximizedId.value); }
});
// a widget that needs one cluster has nothing loaded until one is picked, and a unique count changes
watch(merged, (value) => {
  clustersMerged.value = value;
  if (summary.value?.fields?.some(w => needsPercentiles(w) || w.metricAgg === 'cardinality')) { generateSummary(); }
});
clustersMerged.value = merged.value;
// dashboards reuse widget ids (w0, w1, ...), so another one's widget would take it over
watch(() => route.query.dashboard, () => {
  if (maximizedId.value) { toggleMaximize(maximizedId.value); }
});

// A copy of a widget, right after it (its menu's Duplicate), with its own id.
// Not a control's: two controls can't set the same variable
const canDuplicate = (id) => summary.value?.fields?.find(f => f.id === id)?.viewMode !== 'control';
const duplicateWidget = (id) => {
  const fields = summary.value?.fields;
  const index = fields ? fields.findIndex(f => f.id === id) : -1;
  if (index === -1 || !canDuplicate(id)) { return; }
  const def = { ...normalizeWidget(fields[index]), id: Utils.createRandomString() };
  fields.splice(index + 1, 0, makeEntry(def));
  if (isStreamed(def)) { fetchWidgets([def]); }
  emitWidgetConfigChange();
  scrollToWidget(def.id);
};
// the cards' menus reach these without an event through every widget
provide('widgetActions', { maximizedId, toggleMaximize, canDuplicate, duplicate: duplicateWidget });

// Remove a single widget by id without re-fetching (parent-initiated)
const removeWidget = (id) => {
  if (!summary.value?.fields) return;
  const index = summary.value.fields.findIndex(f => f.id === id);
  if (index !== -1) {
    summary.value.fields.splice(index, 1);
  }
};

// Show these widget definitions (an undo or redo) without a full reload: an
// unchanged widget keeps its entry and data, a changed one is replaced and
// refetched when its search changed, a new one is added and the rest dropped
const applyWidgets = (defs) => {
  if (!summary.value?.fields) {
    generateSummary();
    return;
  }
  const entries = new Map(summary.value.fields.map(f => [f.id, f]));
  const toFetch = [];
  summary.value.fields = defs.map((def) => {
    const prev = entries.get(def.id);
    if (!prev) {
      if (isStreamed(def)) { toFetch.push(def); }
      return makeEntry(def);
    }
    if (JSON.stringify(normalizeWidget(prev)) === JSON.stringify(def)) { return prev; }
    if (hostRefetches(prev, def)) {
      toFetch.push(def);
      return { ...prev, ...def, data: [], loading: true, error: null };
    }
    return { ...prev, ...def };
  });
  // a control it takes away leaves no picks in the url, as when it's removed
  const kept = new Set(defs.map(d => d.id));
  for (const [id, entry] of entries) {
    if (!kept.has(id)) { dropVariablePicks(entry); }
  }
  fetchWidgets(toFetch);
};

// Expose methods to parent component
defineExpose({
  reloadSummary: generateSummary,
  addWidget,
  removeWidget,
  applyWidgets,
  openEdit,
  getWidgets,
  exportAllPNG,
  cancelLoading,
  retryAllFailed
});
</script>

<style scoped>
.stats-container {
  display: flex;
  flex-direction: column;
  gap: 0.75rem;
}

@media (min-width: 1200px) {
  .stats-container {
    flex-direction: row;
    gap: 1rem;
  }
}

.summary-stats {
  flex: 1;
  padding: 0.75rem;
  border-radius: 6px;
  background: rgb(var(--v-theme-quaternary-lightest));
}

.summary-stats h4 {
  font-size: 1rem;
  margin: 0 0 0.5rem 0;
}

.stats-grid {
  display: grid;
  grid-template-columns: repeat(5, 1fr);
  gap: 0.4rem;
}

.stat-card {
  padding: 0.4rem;
  border-radius: 4px;
  text-align: center;
  border: 1px solid rgb(var(--v-theme-neutral));
  background: rgb(var(--v-theme-background));
}

.stat-label {
  font-size: 0.75rem;
  margin-bottom: 0.25rem;
}

.stat-value {
  font-size: 1.25rem;
  font-weight: bold;
}

.time-stats {
  flex-shrink: 0;
  padding: 0.5rem;
  border-radius: 6px;
  background: rgb(var(--v-theme-quaternary-lightest));
}

@media (min-width: 1200px) {
  .time-stats {
    width: 400px;
  }
}

.time-stats h4 {
  font-size: 0.875rem;
  margin: 0 0 0.35rem 0;
}

.time-grid {
  display: flex;
  flex-direction: column;
  gap: 0.25rem;
}

.time-item {
  display: flex;
  justify-content: space-between;
  align-items: baseline;
  padding: 0.2rem 0.4rem;
  border-radius: 3px;
  background: rgb(var(--v-theme-background));
  border: 1px solid rgb(var(--v-theme-neutral));
  font-size: 0.75rem;
  line-height: 1.3;
}

.time-label {
  font-weight: 500;
  margin-right: 0.5rem;
  white-space: nowrap;
}

.time-value {
  text-align: right;
  font-family: monospace;
}

.empty-dashboard {
  display: flex;
  flex-direction: column;
  align-items: center;
  justify-content: center;
  text-align: center;
  padding: 4rem 2rem;
}

.charts-container {
  gap: 0.5rem;
  margin-top: 0.75rem;
  display: grid;
}

/* Ensure grid items stretch to fill; height comes from the row span, not a floor */
.charts-container > * {
  min-width: 0;      /* Prevent grid blowout */
  min-height: 0;
}

/* Fixed 4-column grid; widgets span 1-4 cols and 1-8 rows via inline
   grid-column/-row. Rows are a fine 160px unit so short widgets (stats/time)
   can be a single row while charts span 3 (480px). */
.charts-grid {
  grid-template-columns: repeat(4, minmax(0, 1fr));
  grid-auto-rows: 160px;
}

/* Below 1200px the 4-col grid is too cramped for charts, so collapse to a single
   stacked column; at/above it, the full 4-col designed layout. The per-widget
   inline `grid-column: span N` must be overridden (!important) — otherwise a
   span > 1 makes the grid create implicit columns and widgets stop filling the
   width. Row spans (heights) are kept. */
@media (max-width: 1199.98px) {
  .charts-grid {
    grid-template-columns: 1fr;
  }
  .charts-grid > .widget-wrapper {
    grid-column: 1 / -1 !important;
  }
  /* single-column layout: no reorder/resize, so drop the drag + resize handles */
  .widget-resize,
  :deep(.widget-drag) {
    display: none;
  }
}

/* Widget wrapper for drag-and-drop */
.widget-wrapper {
  position: relative;
}

/* a full screen widget covers the page, above its backdrop (the chart
   tooltip, 1900, and menus stay above both) */
.widget-wrapper.widget-wrapper--max {
  position: fixed;
  inset: 1rem;
  z-index: 1500;
}
.widget-wrapper--max .widget-resize {
  display: none;
}
.widget-max-backdrop {
  position: fixed;
  inset: 0;
  z-index: 1499;
  background: rgba(0, 0, 0, 0.45);
}

/* Briefly ring a freshly-added widget so it's noticed after scrolling */
.widget-wrapper.widget-flash {
  border-radius: 8px;
  animation: widgetFlash 1.8s ease-out;
}
@keyframes widgetFlash {
  0% { box-shadow: 0 0 0 3px rgb(var(--v-theme-foreground-accent)); }
  100% { box-shadow: 0 0 0 0 rgba(0, 0, 0, 0); }
}

/* reorder handle now lives inside the card header (.widget-drag in WidgetCard) */

/* Drag-to-resize handles (shown on hover) */
.widget-resize {
  position: absolute;
  z-index: 11;
  visibility: hidden;
}
.widget-wrapper:hover .widget-resize {
  visibility: visible;
}

/* The info icon takes no room until hover, so the title gets the row; the
   header keeps the menu button's height. :focus-within keeps the icon
   reachable by keyboard (d-flex is !important, so these are too) */
.widget-wrapper :deep(.widget-header) {
  min-height: 37px;
}
.widget-wrapper :deep(.widget-info-icon) {
  display: none !important;
}
.widget-wrapper:hover :deep(.widget-info-icon),
.widget-wrapper:focus-within :deep(.widget-info-icon) {
  display: inline-flex !important;
}
.widget-resize--e {
  top: 0;
  right: -3px;
  width: 8px;
  height: 100%;
  cursor: ew-resize;
}
.widget-resize--s {
  left: 0;
  bottom: -3px;
  height: 8px;
  width: 100%;
  cursor: ns-resize;
}
.widget-resize--se {
  right: -3px;
  bottom: -3px;
  width: 18px;
  height: 18px;
  z-index: 12;
  cursor: nwse-resize;
}
/* visible L-grip for the corner handle */
.widget-resize--se::after {
  content: '';
  position: absolute;
  right: 3px;
  bottom: 3px;
  width: 9px;
  height: 9px;
  border-right: 2px solid rgb(var(--v-theme-neutral));
  border-bottom: 2px solid rgb(var(--v-theme-neutral));
  border-bottom-right-radius: 3px;
}

/* Visual feedback during drag */
.widget-ghost {
  opacity: 0.4;
}
.widget-chosen {
  box-shadow: 0 4px 12px rgba(0, 0, 0, 0.3);
}
</style>
