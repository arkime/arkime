<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0

Field widget: the search timeline. Self-fetches its own graph (global search AND
the widget's local filter) so it can plot any numeric field's metric and apply a
per-widget View/expression. The plotted series follows the widget's metric:
'sessions' -> sessionsHisto, else the field's <dbField>Histo. With a split
field it draws one series per top value of that field instead (stacked, or
overlaid lines), from each value's own graph. Bars or lines, on a linear or log
y axis, per the widget; the area widget is the same timeline drawn as filled
areas (stacked bands, or overlaid). Its annotations, the dashboard's then its
own, draw over it: a note at its time, a search's runs of buckets with
matching sessions (one more graph fetch each, the widget's with the search
ANDed in). Drag-select emits a new time range to the host.
-->
<template>
  <WidgetCard
    :title="displayTitle"
    :widget-id="widget.id"
    :loading="loading"
    :error="error"
    :has-data="hasData"
    :info-items="infoItems"
    :link="link"
    :graph="graphDef"
    @edit="$emit('edit')"
    @remove="$emit('remove')"
    @retry="fetchData">
    <div class="timeline-widget">
      <div
        v-if="seriesDefs || marks.length"
        class="timeline-widget__legend">
        <span
          v-for="s in (labeledDefs || [])"
          :key="s.key"
          class="timeline-widget__legend-item"
          :title="s.title || s.label">
          <span
            class="timeline-widget__swatch"
            :style="{ background: s.color }" />
          {{ s.label }}
        </span>
        <!-- the annotations: a dashed swatch for a note, a solid one for a
             search; the dashboard's (on every timeline) have its icon -->
        <span
          v-for="m in marks"
          :key="m.key"
          class="timeline-widget__legend-item"
          :title="m.error || (m.dashboard ? `${$t('sessions.summary.dashboardAnnotation')}: ${m.label}` : m.label)">
          <v-icon
            v-if="m.dashboard"
            icon="mdi-view-dashboard-outline"
            size="x-small"
            class="timeline-widget__mark-dashboard" />
          <span
            class="timeline-widget__mark"
            :class="{ 'timeline-widget__mark--note': m.kind === 'note' }"
            :style="{ borderColor: m.color }" />
          {{ m.label }}
          <v-icon
            v-if="m.error"
            icon="mdi-alert-circle-outline"
            size="x-small"
            color="error" />
        </span>
      </div>
      <div class="timeline-widget__plot">
        <TimelineGraph
          :graph-data="graphData"
          :graph-type="graphType"
          :series-defs="labeledDefs"
          :series-type="seriesType"
          :stacked="!!seriesDefs && widget.barMode !== 'grouped' && !percentile && !comparing"
          :y-scale="percentile && widget.yScale === 'percent' ? 'linear' : (widget.yScale || 'linear')"
          fit-height
          :timeline-data-filters="timelineDataFilters"
          :thresholds="thresholds"
          :annotations="marks"
          :series-math="math"
          :timezone="timezone"
          @update-time-range="$emit('time-range', $event)" />
      </div>
    </div>
  </WidgetCard>
</template>

<script setup>
import { ref, computed, watch } from 'vue';
import { useStore } from 'vuex';
import { useI18n } from 'vue-i18n';
import WidgetCard from './WidgetCard.vue';
import TimelineGraph from '../../visualizations/TimelineGraph.vue';
import FieldService from '../../search/FieldService';
import { useSpigraphWidget } from './useSpigraphWidget';
import { metricHistoKey, widgetPercentile, fetchGraph, fetchSplitGraph, compareOffset, widgetThresholds, metricLabel as metricLabelFor } from './widgetData';
import { annotationMarks, annotationSearches, annotationWidget, timelineAnnotations } from './timelineAnnotations';
import { resolveMessage } from '@common/resolveI18nMessage';
import { colorRange } from './chartColors';
import { metricSeries } from '../../visualizations/metrics.js';
import { widgetSeriesMath } from './seriesMath';
import { valueLabel, valueTitle } from '../../detections/ruleNames';

const { t } = useI18n();
const store = useStore();

const props = defineProps({
  widget: { type: Object, required: true },
  reloadNonce: { type: Number, default: 0 },
  timelineDataFilters: { type: Array, default: () => [] },
  colorScheme: { type: String, default: 'rainbow' },
  infoItems: { type: Array, default: () => [] },
  link: { type: Object, default: null },
  // the widget as saved-graph data (null: it can't be saved as one)
  graphDef: { type: Object, default: null }
});

defineEmits(['edit', 'remove', 'time-range']);

const graphData = ref(null);
// the annotations' markers (annotationMarks), [] for none
const marks = ref([]);
// [{ label, key, color }] when split by a field, else null (the single series)
const seriesDefs = ref(null);
const split = computed(() => !!props.widget.splitField);
// a split value shows its label, a detection rule's name with its id on hover
const labeledDefs = computed(() => seriesDefs.value?.map(d => (d.value === undefined
  ? d
  : { ...d, label: String(valueLabel(props.widget.splitField, d.value)), title: valueTitle(props.widget.splitField, d.value) })) ?? null);
const isArea = computed(() => props.widget.viewMode === 'area');
// drawn beside the same window earlier (compare): overlaid lines
const comparing = computed(() => !!seriesDefs.value?.some(d => d.key === 'prev'));
// a percentile per time bucket (p95, ...): its values don't stack, so a
// split one is overlaid lines
const percentile = computed(() => !!widgetPercentile(props.widget));
// an overlaid (grouped) split is always lines, bars would hide each other
const seriesType = computed(() => {
  if (isArea.value) { return 'area'; }
  if (comparing.value) { return 'lines'; }
  return (split.value && (props.widget.barMode === 'grouped' || percentile.value)) || props.widget.seriesType === 'lines' ? 'lines' : 'bars';
});

// series to plot follows the widget's metric: sessions -> sessionsHisto, else
// the numeric field's <dbField>Histo (the graph fetch requests it via
// `metric`), or its <dbField>:p<N>Histo for a percentile
const graphType = computed(() => metricHistoKey(props.widget));
// per second, a moving average or a running total of what it draws ('' for none)
const math = computed(() => widgetSeriesMath(props.widget, percentile.value));

let d3 = null;
const seriesColors = async (n) => {
  if (!d3) { d3 = await import('d3'); }
  return colorRange(d3, props.colorScheme, n);
};

// results are numbered so one that resolves late (the split path waits for
// its colors) can't overwrite a newer one
let resultSeq = 0;

// a split graph: the top-level graph for the bounds, one <key> series per value
const applySplit = async (res, seq) => {
  const items = res.items || [];
  const colors = await seriesColors(items.length);
  if (seq !== resultSeq) { return; }
  // no top-level graph (no bounds to draw against): nothing to show
  if (!res.graph) { seriesDefs.value = null; graphData.value = null; return; }
  const data = { xmin: res.graph.xmin, xmax: res.graph.xmax, interval: res.graph.interval };
  const defs = items.map((item, i) => {
    const key = `s${i}`;
    data[key] = metricSeries(item.graph, graphType.value); // packets/bytes: src + dst summed
    return { label: String(item.name), value: item.name, key, color: colors[i % colors.length] };
  });
  seriesDefs.value = defs;
  graphData.value = data;
};

// compare an unsplit timeline to the same window earlier (compare)
// (none for an all time search, which has no earlier window)
const compareShift = computed(() => (split.value ? 0 : compareOffset(props.widget, store)));
const COMPARE_COLOR = '#9e9e9e';
// the metric now and the earlier window's, moved forward onto the same times
// and drawn dashed (each a sum of the metric's histo keys, src + dst bytes)
const applyCompare = async (res, seq) => {
  const [color] = await seriesColors(1);
  if (seq !== resultSeq) { return; }
  if (!res.graph) { seriesDefs.value = null; graphData.value = null; return; }
  const shiftMs = res.shift * 1000;
  graphData.value = {
    xmin: res.graph.xmin,
    xmax: res.graph.xmax,
    interval: res.graph.interval,
    now: metricSeries(res.graph, graphType.value),
    prev: metricSeries(res.prevGraph, graphType.value).map(([ts, v]) => [ts + shiftMs, v])
  };
  seriesDefs.value = [
    { label: metricLabelFor(props.widget.metricType || 'sessions', props.widget.metricAgg, t), key: 'now', color },
    { label: t(`sessions.summary.widget.compare-${props.widget.compare}`), key: 'prev', color: COMPARE_COLOR, dash: [5, 4] }
  ];
};

// self-fetch the graph; re-runs on metric/expression/view/split/time change
// (the useSpigraphWidget dependency key) so a change updates without a refresh
const { loading, error, fetchData } = useSpigraphWidget(
  () => props.widget,
  () => props.reloadNonce,
  (res) => {
    const seq = ++resultSeq;
    marks.value = annotationMarks(res.annotationList, res.annotations, (res.graph?.interval || 60) * 1000);
    if (split.value) { applySplit(res, seq); return; }
    if (res.prevGraph) { applyCompare(res, seq); return; }
    seriesDefs.value = null;
    graphData.value = res.graph || null;
  },
  async (route, s, widget, opts) => {
    // each search annotation's own timeline, beside the widget's; one that
    // fails (a bad expression) is shown as an error, the graph still draws.
    // The list goes with the results, so a later change can't mismatch them
    const annotationList = timelineAnnotations(store.state.dashboardAnnotations, widget.annotations);
    const annotations = Promise.all(annotationSearches(annotationList).map(a =>
      fetchGraph(route, s, annotationWidget(widget, a), opts)
        .then(r => ({ points: r?.graph?.sessionsHisto || [] }))
        .catch(err => {
          if (err.name === 'AbortError') { throw err; }
          return { error: resolveMessage(err, t) || String(err) };
        })));
    const graph = async () => {
      if (widget.splitField) { return fetchSplitGraph(route, s, widget, opts); }
      const shift = compareShift.value;
      if (!shift) { return fetchGraph(route, s, widget, opts); }
      const [now, prev] = await Promise.all([fetchGraph(route, s, widget, opts), fetchGraph(route, s, widget, { ...opts, timeShift: shift })]);
      return { ...now, prevGraph: prev?.graph || {}, shift };
    };
    const [res, annotationResults] = await Promise.all([graph(), annotations]);
    return { ...res, annotations: annotationResults, annotationList };
  }
);

// a palette change recolors the series without a refetch (the comparison stays gray)
watch(() => props.colorScheme, async () => {
  if (!seriesDefs.value) { return; }
  const colors = await seriesColors(seriesDefs.value.length);
  seriesDefs.value = seriesDefs.value.map((d, i) => (d.key === 'prev' ? d : { ...d, color: colors[i % colors.length] }));
});

// the widget's warning and critical levels as reference lines
const thresholds = computed(() => widgetThresholds(props.widget));

const hasData = computed(() => !!graphData.value && (!split.value || (seriesDefs.value?.length || 0) > 0));
const splitName = computed(() => (props.widget.splitField
  ? (FieldService.getField(props.widget.splitField, true)?.friendlyName || props.widget.splitField)
  : ''));
const typeLabel = computed(() => t(isArea.value ? 'sessions.summary.areaView' : 'sessions.summary.timelineView'));
const mathLabel = computed(() => (math.value ? t(`sessions.summary.widget.seriesMath-${math.value}`) : ''));
const displayTitle = computed(() => {
  if (props.widget.title) { return props.widget.title; }
  const base = split.value ? `${typeLabel.value} / ${splitName.value}` : typeLabel.value;
  return mathLabel.value ? `${base} (${mathLabel.value})` : base;
});
const timezone = computed(() => store.state.user?.settings?.timezone || 'local');
</script>

<style scoped>
.timeline-widget {
  display: flex;
  flex-direction: column;
  flex: 1;
  min-height: 0;
}
/* fill the card: the plot grows/shrinks with the widget's configured row span
   (TimelineGraph reads this height via fit-height) */
.timeline-widget__plot {
  flex: 1;
  min-height: 0;
}
.timeline-widget__legend {
  display: flex;
  flex-wrap: wrap;
  gap: 0.2rem 0.8rem;
  font-size: 0.72rem;
  padding: 0 0.25rem 0.25rem;
  max-height: 3.2rem;
  overflow: hidden;
}
.timeline-widget__legend-item {
  display: inline-flex;
  align-items: center;
  gap: 0.3rem;
  max-width: 18rem;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}
/* an annotation's swatch: a short line in its color, dashed for a note */
.timeline-widget__mark {
  display: inline-block;
  width: 0;
  height: 0.8rem;
  border-left: 2px solid;
  flex-shrink: 0;
}
.timeline-widget__mark--note {
  border-left-style: dashed;
}
.timeline-widget__mark-dashboard {
  opacity: 0.7;
  margin-right: -0.15rem;
}
.timeline-widget__swatch {
  display: inline-block;
  width: 0.7rem;
  height: 0.7rem;
  border-radius: 2px;
  flex-shrink: 0;
}
</style>
