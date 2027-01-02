<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0

Metric widget: one big number — the chosen metric (session count, or a field's
sum/avg/min/max/unique count) over the whole result set — or one number per
top-N value when a split field is chosen, each with a progress bar toward the
widget's maximum when it has one. The single number can instead be a
percentage of the metric over another search (percent, percentOf), with a
bar toward 100%. Self-fetches /api/sessions/summary (global
search AND the widget's local filter).
-->
<template>
  <WidgetCard
    :title="title"
    :widget-id="widget.id"
    :loading="loading"
    :error="error"
    :has-data="hasData"
    :info-items="infoItems"
    :link="link"
    @edit="$emit('edit')"
    @remove="$emit('remove')"
    @retry="fetchData">
    <div
      class="metric-grid"
      :class="{ 'metric-grid--single': !fieldObj }">
      <div
        v-for="(row, i) in rows"
        :key="i"
        class="metric-card">
        <div
          v-if="fieldObj && !row.range"
          class="metric-label">
          <arkime-session-field
            :field="fieldObj"
            :value="row.item"
            :expr="fieldObj.exp"
            :parse="true"
            :session-btn="true"
            :pull-left="true" />
        </div>
        <!-- a range bucket ('0-9') is no single value to search for -->
        <div
          v-else-if="fieldObj"
          class="metric-label">
          {{ row.item }}
        </div>
        <div
          v-else
          class="metric-label">
          {{ metricLabel }}
        </div>
        <div
          class="metric-value"
          :style="valueColor(shown(row))"
          :title="String(shown(row))">
          {{ formatShown(shown(row)) }}
        </div>
        <!-- what the percentage is of -->
        <div
          v-if="percent"
          class="metric-compare">
          {{ $t('sessions.summary.widget.percentOfValue', { value: format(row.value), total: format(row.of) }) }}
        </div>
        <!-- how far the number is toward the widget's maximum -->
        <div
          v-if="progressMax"
          class="metric-progress"
          role="progressbar"
          aria-valuemin="0"
          :aria-valuemax="progressMax"
          :aria-valuenow="shown(row)"
          :title="`${formatShown(shown(row))} / ${formatMax}`">
          <div
            class="metric-progress__bar"
            :style="progressStyle(shown(row))" />
        </div>
        <!-- the change from the same window earlier (compare) -->
        <div
          v-if="!fieldObj && previous !== null"
          class="metric-compare"
          :title="`${compareLabel}: ${percent ? formatShown(previous) : String(previous)}`">
          <span :class="changeClass(shown(row))">{{ change(shown(row)) }}</span>
          · {{ compareLabel }} {{ formatShown(previous) }}
        </div>
        <div
          v-if="fieldObj"
          class="metric-sublabel">
          {{ metricLabel }}
        </div>
        <!-- the metric over the time range, bucket by bucket, under the number -->
        <svg
          v-else-if="sparkPath"
          class="metric-spark"
          viewBox="0 0 100 24"
          preserveAspectRatio="none">
          <path
            :d="sparkPath + ' L100,24 L0,24 Z'"
            class="metric-spark__fill" />
          <path
            :d="sparkPath"
            class="metric-spark__line" />
        </svg>
      </div>
    </div>
  </WidgetCard>
</template>

<script setup>
import { ref, computed, watch, onBeforeUnmount } from 'vue';
import { useI18n } from 'vue-i18n';
import { useRoute } from 'vue-router';
import { useStore } from 'vuex';
import WidgetCard from './WidgetCard.vue';
import { sparkPath as sparkPathFor } from './sparkline';
import ArkimeSessionField from '../../sessions/SessionField.vue';
import FieldService from '../../search/FieldService';
import { useSpigraphWidget } from './useSpigraphWidget';
import { fetchMetric, fetchGraph, metricHistoKey, formatMetricValue, formatResult, metricLabel as metricLabelFor, compareOffset, thresholdColor, percentOfTotal, formatPercent, percentNumber } from './widgetData';
import { showsPercent } from './viewModes';
import { metricSeries } from '../../visualizations/metrics.js';

const { t } = useI18n();
const route = useRoute();
const store = useStore();

const props = defineProps({
  widget: { type: Object, required: true },
  reloadNonce: { type: Number, default: 0 },
  infoItems: { type: Array, default: () => [] },
  link: { type: Object, default: null }
});

defineEmits(['edit', 'remove']);

const rows = ref([]); // [{ item, sessions, value, metricValues }]
// the single number over the same window earlier (compare), null when
// not compared (a split metric, an all time search)
const previous = ref(null);

// a summed metric with a sparkline is its timeline added up, so the one
// timeline request gives both the line and the number. Not when the timeline
// spans each session's whole time range: a session then counts in every
// bucket it spans. Not under a percentage: the line would be the count's.
const sparkFor = (widget) => !!widget.sparkline && !widget.field && !showsPercent(widget) &&
  ((widget.metricType || 'sessions') === 'sessions' || (widget.metricAgg || 'sum') === 'sum');
const numberFromGraph = (widget, r) => sparkFor(widget) && r.query.spanning !== 'true';

const { loading, error, fetchData } = useSpigraphWidget(
  () => props.widget,
  () => props.reloadNonce,
  (res) => {
    rows.value = Array.isArray(res.rows) ? res.rows : [];
    previous.value = res.previous ?? null;
    if (res.graph) { setSpark(res.graph); } else { loadSpark(); }
  },
  async (r, s, widget, opts) => {
    const shift = widget.field ? 0 : compareOffset(widget, s);
    const fromGraph = numberFromGraph(widget, r);
    const [now, prev] = await Promise.all([
      fromGraph ? fetchGraph(r, s, widget, opts) : fetchMetric(r, s, widget, opts),
      shift ? fetchMetric(r, s, widget, { ...opts, timeShift: shift }) : null
    ]);
    // a percentage compares to the earlier window's percentage; when that
    // window had nothing to take one of, such as a field new since then,
    // there is nothing to compare and the line is left out
    const previousValue = !prev ? null : showsPercent(widget) ? (percentOfTotal(prev[0]) ?? null) : (prev[0]?.value ?? 0);
    if (!fromGraph) { return { rows: now, previous: previousValue }; }
    const sum = (series) => series.reduce((total, p) => total + (p[1] || 0), 0);
    const sessions = sum(now.graph?.sessionsHisto || []);
    const value = sum(metricSeries(now.graph, metricHistoKey(widget)));
    // one row even with no sessions (a 0, as the summary endpoint's total is)
    return { rows: [{ item: '', sessions, value }], previous: previousValue, graph: now.graph };
  }
);

const compareLabel = computed(() => (props.widget.compare ? t(`sessions.summary.widget.compare-${props.widget.compare}`) : ''));
// +38% / -12% from the earlier window (an arrow says which way); with nothing
// in the earlier window there is no percentage, so the whole value is the rise.
// A percentage's change is in percentage points
const change = (value) => {
  const prev = previous.value;
  if (percent.value) {
    // nothing to take a percentage of now or then: no change to show
    if (value === null || !Number.isFinite(prev)) { return '-'; }
    const diff = value - prev;
    if (diff === 0) { return `= ${t('sessions.summary.widget.percentPoints', { n: 0 })}`; }
    return `${diff > 0 ? '▲' : '▼'} ${t('sessions.summary.widget.percentPoints', { n: percentNumber(Math.abs(diff)) })}`;
  }
  if (!prev) { return value ? `▲ ${format(value)}` : '= 0%'; }
  const pct = (value - prev) / prev * 100;
  if (Math.abs(pct) < 0.05) { return '= 0%'; }
  return `${pct > 0 ? '▲' : '▼'} ${Math.abs(pct) >= 10 ? Math.round(Math.abs(pct)) : Math.abs(pct).toFixed(1)}%`;
};
const changeClass = (value) => (value === null || !Number.isFinite(previous.value) ? '' : value > (previous.value || 0) ? 'metric-compare--up' : value < (previous.value || 0) ? 'metric-compare--down' : '');
// amber or red at the widget's warning and critical levels
const valueColor = (value) => {
  const color = thresholdColor(props.widget, value);
  return color ? { color } : {};
};

// the number as a percentage of the percentOf search's (fetchMetric's of)
const percent = computed(() => showsPercent(props.widget));
// what a row shows: its value, or its percentage (null with nothing to take one of)
const shown = (row) => (percent.value ? percentOfTotal(row) : row.value);
const formatShown = (v) => (percent.value ? formatPercent(v) : format(v));

// a progress bar's full value, 0 for none; a percentage's is 100
const formatMax = computed(() => (percent.value ? formatPercent(progressMax.value) : formatMetricValue(metricType.value, progressMax.value, metricAgg.value)));
const progressMax = computed(() => (percent.value ? 100 : props.widget.gaugeMax > 0 ? props.widget.gaugeMax : 0));
// the bar's share of the maximum, in the number's level color
// (an empty bar for no value: a NaN width would be dropped and the bar drawn full)
const progressStyle = (value) => ({
  width: `${Number.isFinite(value) ? Math.min(100, Math.max(0, value / progressMax.value * 100)) : 0}%`,
  ...(thresholdColor(props.widget, value) ? { background: thresholdColor(props.widget, value) } : {})
});

// the trend line: the metric's timeline (the same <dbField>Histo series the
// timeline widget draws) fetched beside the number, for a summed metric over
// the whole result set
const spark = ref(null); // [[ms, value], ...] summed over the metric's histo keys
let sparkController;
const wantsSpark = computed(() => sparkFor(props.widget));
// the line from a timeline: buckets without sessions aren't returned, so
// drop to zero across a gap rather than drawing a line over it
const setSpark = (graph) => {
  const pts = metricSeries(graph, metricHistoKey(props.widget));
  const step = (graph?.interval || 0) * 1000;
  const filled = [];
  for (const p of pts) {
    const prev = filled[filled.length - 1];
    if (step > 0 && prev && p[0] - prev[0] > step) {
      filled.push([prev[0] + step, 0]);
      if (p[0] - prev[0] > 2 * step) { filled.push([p[0] - step, 0]); }
    }
    filled.push(p);
  }
  spark.value = filled;
};
const loadSpark = async () => {
  if (sparkController) { sparkController.abort(); }
  if (!wantsSpark.value) { spark.value = null; return; }
  sparkController = new AbortController();
  try {
    const res = await fetchGraph(route, store, props.widget, { signal: sparkController.signal });
    setSpark(res.graph);
  } catch (err) {
    if (err.name !== 'AbortError') { spark.value = null; } // the number still shows
  }
};
watch(wantsSpark, loadSpark);
onBeforeUnmount(() => { if (sparkController) { sparkController.abort(); } });

// the line in a 100 x 24 box: x by time, y by value, so it scales with the card
const sparkPath = computed(() => sparkPathFor(spark.value));

const fieldObj = computed(() => (props.widget.field ? FieldService.getField(props.widget.field, true) : null));
const hasData = computed(() => rows.value.length > 0);

const metricType = computed(() => props.widget.metricType || 'sessions');
const metricAgg = computed(() => props.widget.metricAgg || 'sum');

// "Sessions", "Bytes" or "<Agg> <Field>" (eg "Max Bytes"), same as every other widget
const metricLabel = computed(() => metricLabelFor(metricType.value, metricAgg.value, t));

const title = computed(() => props.widget.title ||
  (fieldObj.value ? `${metricLabel.value} / ${fieldObj.value.friendlyName}` : metricLabel.value));

const format = (v) => formatResult(metricType.value, v, metricAgg.value);
</script>

<style scoped>
.metric-grid {
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(120px, 1fr));
  gap: 0.4rem;
  /* centered while it fits; taller, it overflows (and scrolls) at the
     bottom rather than cutting off its top */
  align-content: safe center;
  flex: 1;
  min-height: 0;
  overflow: auto;
}
/* the single number (and its sparkline) sizes itself to the card's height (cqh) */
.metric-grid--single {
  grid-template-columns: 1fr;
  container-type: size;
}
.metric-card {
  padding: 0.35rem 0.5rem;
  border-radius: 6px;
  background: rgb(var(--v-theme-quaternary-lightest));
  text-align: center;
  min-width: 0;
}
.metric-label {
  font-size: 0.8rem;
  opacity: 0.85;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}
.metric-value {
  font-size: 2rem;
  font-weight: 700;
  line-height: 1.15;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
}
.metric-grid--single .metric-value {
  font-size: clamp(1.25rem, 30cqh, 3rem);
  line-height: 1.1;
}
.metric-compare {
  font-size: 0.75rem;
  opacity: 0.85;
  white-space: nowrap;
  overflow: hidden;
  text-overflow: ellipsis;
}
.metric-compare--up,
.metric-compare--down {
  font-weight: 600;
}
.metric-sublabel {
  font-size: 0.7rem;
  opacity: 0.7;
}
.metric-progress {
  height: 6px;
  margin: 0.2rem 0.25rem 0.15rem;
  border-radius: 3px;
  overflow: hidden;
  background: rgb(var(--v-theme-background));
}
.metric-progress__bar {
  height: 100%;
  border-radius: 3px;
  background: rgb(var(--v-theme-foreground-accent));
}
.metric-spark {
  display: block;
  width: 100%;
  height: clamp(10px, 14cqh, 28px);
  margin-top: 0.2rem;
}
.metric-spark__line {
  fill: none;
  stroke: rgb(var(--v-theme-foreground-accent));
  stroke-width: 1.5;
  vector-effect: non-scaling-stroke;
}
.metric-spark__fill {
  fill: rgb(var(--v-theme-foreground-accent));
  opacity: 0.15;
}
</style>
