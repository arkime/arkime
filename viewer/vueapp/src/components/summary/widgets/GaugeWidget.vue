<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0

Gauge widget: one metric over the whole result set (session count, or a
field's sum/avg/min/max/unique count) drawn against a maximum on a track
(an arc, a ring or a bar, see gaugeShapes), colored by the widget's warning /
critical thresholds; or as a percentage of the metric over another search
(percent, percentOf) on a track to 100%. Self-fetches
/api/sessions/summary (global search AND the widget's local filter) the same
way the metric widget does.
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
    <div class="gauge-widget">
      <svg
        class="gauge-svg"
        :viewBox="shape.viewBox"
        preserveAspectRatio="xMidYMid meet"
        role="img"
        :aria-label="`${title}: ${formatted}`">
        <!-- the track -->
        <path
          :d="shape.path(1)"
          class="gauge-track"
          fill="none"
          stroke-linecap="round"
          stroke-width="14" />
        <!-- the value -->
        <path
          v-if="fraction > 0"
          :d="shape.path(fraction)"
          :stroke="color"
          fill="none"
          stroke-linecap="round"
          stroke-width="14" />
        <!-- threshold ticks -->
        <line
          v-for="tick in ticks"
          :key="tick.key"
          :x1="tick.x1"
          :y1="tick.y1"
          :x2="tick.x2"
          :y2="tick.y2"
          :stroke="tick.color"
          stroke-width="2" />
        <text
          :x="shape.value.x"
          :y="shape.value.y"
          :text-anchor="shape.value.anchor"
          class="gauge-value"
          :fill="color">
          {{ formatted }}
        </text>
        <text
          :x="shape.label.x"
          :y="shape.label.y"
          :text-anchor="shape.label.anchor"
          class="gauge-label">
          <template v-if="percent">
            {{ $t('sessions.summary.widget.percentOfValue', { value: format(rows[0]?.value), total: format(rows[0]?.of) }) }}
          </template>
          <template v-else>
            {{ metricLabel }}<template v-if="max"> / {{ formatMax }}</template>
          </template>
        </text>
      </svg>
    </div>
  </WidgetCard>
</template>

<script setup>
import { ref, computed } from 'vue';
import { useI18n } from 'vue-i18n';
import WidgetCard from './WidgetCard.vue';
import { useSpigraphWidget } from './useSpigraphWidget';
import { fetchMetric, formatMetricValue, formatResult, metricLabel as metricLabelFor, percentOfTotal, formatPercent } from './widgetData';
import { showsPercent } from './viewModes';
import { gaugeShape } from './gaugeShapes';

const { t } = useI18n();

const props = defineProps({
  widget: { type: Object, required: true },
  reloadNonce: { type: Number, default: 0 },
  infoItems: { type: Array, default: () => [] },
  link: { type: Object, default: null }
});

defineEmits(['edit', 'remove']);

const rows = ref([]); // [{ item: '', sessions, value, metricValues }]

// the gauge is always the whole result set: no field, whatever the widget carries
const { loading, error, fetchData } = useSpigraphWidget(
  () => ({ ...props.widget, field: '', fields: [] }),
  () => props.reloadNonce,
  (res) => { rows.value = Array.isArray(res) ? res : []; },
  fetchMetric
);

const hasData = computed(() => rows.value.length > 0);
// the number as a percentage of the percentOf search's (fetchMetric's of)
const percent = computed(() => showsPercent(props.widget));
const value = computed(() => (percent.value ? percentOfTotal(rows.value[0]) ?? 0 : rows.value[0]?.value || 0));

const metricType = computed(() => props.widget.metricType || 'sessions');
const metricAgg = computed(() => props.widget.metricAgg || 'sum');
const metricLabel = computed(() => metricLabelFor(metricType.value, metricAgg.value, t));
const title = computed(() => props.widget.title || `${t('sessions.summary.gaugeView')}: ${metricLabel.value}`);

const format = (v) => formatResult(metricType.value, v, metricAgg.value);
const formatted = computed(() => (percent.value ? formatPercent(percentOfTotal(rows.value[0])) : format(value.value)));

// the track's full value: the configured maximum, else the value itself (a
// full track); a percentage's is 100
const max = computed(() => (percent.value ? 100 : props.widget.gaugeMax > 0 ? props.widget.gaugeMax : 0));
const formatMax = computed(() => formatMetricValue(metricType.value, max.value, metricAgg.value));
const fraction = computed(() => {
  if (!max.value) { return value.value > 0 ? 1 : 0; }
  return Math.min(1, Math.max(0, value.value / max.value));
});

// green below the warning threshold, amber from it, red from the critical one
const GREEN = '#43a047';
const AMBER = '#fb8c00';
const RED = '#e53935';
const color = computed(() => {
  const { gaugeWarn, gaugeCrit } = props.widget;
  if (gaugeCrit > 0 && value.value >= gaugeCrit) { return RED; }
  if (gaugeWarn > 0 && value.value >= gaugeWarn) { return AMBER; }
  return GREEN;
});

const shape = computed(() => gaugeShape(props.widget.gaugeShape));

// threshold marks on the track, when a maximum gives them a position
const ticks = computed(() => {
  if (!max.value) { return []; }
  const marks = [];
  for (const [key, val, c] of [['warn', props.widget.gaugeWarn, AMBER], ['crit', props.widget.gaugeCrit, RED]]) {
    if (!(val > 0) || val > max.value) { continue; }
    marks.push({ key, color: c, ...shape.value.tick(val / max.value) });
  }
  return marks;
});
</script>

<style scoped>
.gauge-widget {
  flex: 1;
  min-height: 0;
  display: flex;
  align-items: center;
  justify-content: center;
}
.gauge-svg {
  width: 100%;
  height: 100%;
  max-height: 100%;
}
/* a tint of the text color, not a theme fill: the card's own background is
   quaternary-lightest, which hid the track */
.gauge-track {
  stroke: rgb(var(--v-theme-foreground));
  stroke-opacity: 0.12;
}
.gauge-value {
  font-size: 26px;
  font-weight: 700;
}
.gauge-label {
  font-size: 10px;
  fill: rgb(var(--v-theme-foreground));
  opacity: 0.75;
}
</style>
