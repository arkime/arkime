<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0

Table widget with 1-7 fields shown side by side: each selected field's independent
top-N values (NOT combinations). Self-fetches one /api/sessions/summary batch (a
sub-widget per field) and renders [Value | metric columns] per field, rows aligned
by rank. Metric columns are the widget's metrics[] (falls back to metricType).
A one field table with its trend line on draws each value's metric over the
time range beside it, from one more search of just its values.
A click on a column header fetches the table again sorted by it (the top
values by that metric, or the values by name), again reverses it; the
dashboard keeps no sort.
-->
<template>
  <WidgetCard
    :title="title"
    :widget-id="widget.id"
    :loading="loading"
    :error="error"
    :has-data="hasData"
    :info-items="cardInfoItems"
    :link="link"
    :graph="graphDef"
    :show-export="hasData"
    :export-label="exportLabel"
    scroll
    @edit="$emit('edit')"
    @remove="$emit('remove')"
    @export="exportCSV"
    @retry="fetchData">
    <table
      v-if="hasData"
      class="mf-table">
      <thead>
        <tr>
          <template
            v-for="(fd, i) in fieldsData"
            :key="i">
            <SortableHeader
              :order="activeSort.key === 'item' ? activeSort.order : null"
              first-order="asc"
              :title="$t('sessions.summary.widget.tableSortTip', { column: fd.friendlyName })"
              @sort="sortBy('item')">
              {{ fd.friendlyName }}
              <v-icon
                v-if="fd.error"
                icon="mdi-alert"
                size="x-small"
                color="error"
                class="ms-1"
                :title="fd.error" />
            </SortableHeader>
            <th
              v-if="trendsOn && i === 0"
              class="mf-trend-col">
              {{ $t('sessions.summary.widget.sparkline') }}
            </th>
            <SortableHeader
              v-for="m in metricCols"
              :key="m"
              class="num"
              :order="activeSort.key === m ? activeSort.order : null"
              :title="$t('sessions.summary.widget.tableSortTip', { column: metricLabel(m) })"
              @sort="sortBy(m)">
              {{ metricLabel(m) }}
            </SortableHeader>
          </template>
        </tr>
      </thead>
      <tbody>
        <tr
          v-for="r in maxRows"
          :key="r">
          <template
            v-for="(fd, i) in fieldsData"
            :key="i">
            <td>
              <arkime-session-field
                v-if="fd.data[r - 1] && fieldObjs[i]"
                :field="fieldObjs[i]"
                :value="fd.data[r - 1].item"
                :expr="fieldObjs[i].exp"
                :parse="true"
                :session-btn="true"
                :pull-left="true" />
            </td>
            <td
              v-if="trendsOn && i === 0"
              class="mf-trend-col">
              <svg
                v-if="fd.data[r - 1] && trendPath(fd.data[r - 1].item)"
                class="mf-trend"
                viewBox="0 0 100 24"
                preserveAspectRatio="none">
                <path
                  :d="trendPath(fd.data[r - 1].item) + ' L100,24 L0,24 Z'"
                  class="mf-trend__fill" />
                <path
                  :d="trendPath(fd.data[r - 1].item)"
                  class="mf-trend__line" />
              </svg>
            </td>
            <td
              v-for="m in metricCols"
              :key="m"
              class="num"
              :style="fd.data[r - 1] ? cellColor(m, fd.data[r - 1]) : undefined">
              {{ fd.data[r - 1] ? formatCell(m, fd.data[r - 1]) : '' }}
            </td>
          </template>
        </tr>
      </tbody>
    </table>
  </WidgetCard>
</template>

<script setup>
import { ref, computed, watch } from 'vue';
import { useI18n } from 'vue-i18n';
import { useRoute } from 'vue-router';
import { useStore } from 'vuex';
import WidgetCard from './WidgetCard.vue';
import SortableHeader from './SortableHeader.vue';
import ArkimeSessionField from '../../sessions/SessionField.vue';
import FieldService from '../../search/FieldService';
import { useSpigraphWidget, fetchedSettings } from './useSpigraphWidget';
import { fetchSummaryFields, fetchRowTrends, tableSort, withTableSort, nextSort, formatMetricValue, downloadCSV, metricLabel as metricLabelFor, thresholdColor } from './widgetData';
import { sparkPath, onGrid } from './sparkline';

const { t } = useI18n();
const route = useRoute();
const store = useStore();

const props = defineProps({
  widget: { type: Object, required: true },
  reloadNonce: { type: Number, default: 0 },
  infoItems: { type: Array, default: () => [] },
  link: { type: Object, default: null },
  graphDef: { type: Object, default: null }
});

defineEmits(['edit', 'remove']);

const fieldsData = ref([]); // [{ exp, friendlyName, data: [{item, value, ...}] }]

// the view's own sort ({ key, order }, key 'item' for the values by name),
// null for the widget's; an edit of what the table fetches drops it
const viewSort = ref(null);
const activeSort = computed(() => viewSort.value || tableSort(props.widget));
const sortBy = (key) => {
  const next = nextSort(activeSort.value, key);
  const own = tableSort(props.widget);
  viewSort.value = next.key === own.key && next.order === own.order ? null : next;
};
watch(() => JSON.stringify(fetchedSettings(props.widget)), () => { viewSort.value = null; });

const { loading, error, fetchData } = useSpigraphWidget(
  () => withTableSort(props.widget, viewSort.value),
  () => props.reloadNonce,
  (res) => { fieldsData.value = Array.isArray(res) ? res : []; fetchTrends(); },
  fetchSummaryFields
);

// a one field table's trend lines: each row's value over the time range
const trendsOn = computed(() => !!props.widget.sparkline && fieldsData.value.length === 1);
const trends = ref(null); // { graph, series: Map(value -> points) }
let trendController;
let trendSeq = 0;
const fetchTrends = async () => {
  if (trendController) { trendController.abort(); }
  trends.value = null;
  const values = fieldsData.value[0]?.data?.map(row => row.item) ?? [];
  if (!trendsOn.value || !values.length) { return; }
  const seq = ++trendSeq;
  trendController = new AbortController();
  try {
    const res = await fetchRowTrends(route, store, props.widget, values, { signal: trendController.signal });
    if (seq === trendSeq) { trends.value = res; }
  } catch (err) {
    // the table stands without them
    if (err?.name !== 'AbortError') { console.warn('Table trend lines failed', err); }
  }
};
// the setting isn't one the table's own search depends on
watch(trendsOn, fetchTrends);
const trendPath = (value) => {
  const pts = trends.value?.series.get(String(value));
  return pts ? sparkPath(onGrid(pts, trends.value.graph || {})) : '';
};

const fieldObjs = computed(() => fieldsData.value.map(fd => FieldService.getField(fd.exp, true)));
const maxRows = computed(() => fieldsData.value.reduce((m, fd) => Math.max(m, fd.data?.length || 0), 0));
const hasData = computed(() => maxRows.value > 0);

// a percentile ranks the values with the most sessions: say so when a field has more
const cardInfoItems = computed(() => {
  const among = fieldsData.value.reduce((m, fd) => Math.max(m, fd.rankedAmong || 0), 0);
  if (!among) { return props.infoItems; }
  return [...props.infoItems, {
    label: t('sessions.summary.widget.rankedAmong'),
    value: t('sessions.summary.widget.rankedAmongValue', { count: among.toLocaleString() })
  }];
});

const title = computed(() => props.widget.title ||
  fieldsData.value.map(fd => fd.friendlyName).join(' / ') ||
  props.widget.field);

// metric columns shown for every field block (widget-level, capped at 4). Fall
// back to a legacy single metricType, else a lone Sessions column.
const metricCols = computed(() => {
  const m = props.widget.metrics;
  if (Array.isArray(m) && m.length) { return m.slice(0, 4); }
  const legacy = props.widget.metricType;
  return (legacy && legacy !== 'sessions') ? [legacy] : ['sessions'];
});
const metricAgg = computed(() => props.widget.metricAgg || 'sum');
const metricLabel = (exp) => metricLabelFor(exp, metricAgg.value, t);
const cellValue = (exp, row) => (exp === 'sessions' ? row.sessions : (row.metricValues?.[exp] ?? 0));
const formatCell = (exp, row) => formatMetricValue(exp, cellValue(exp, row), exp === 'sessions' ? undefined : metricAgg.value);
// the sort metric's cells turn amber or red at the widget's warning and
// critical levels (the levels are in that metric's units)
const levelMetric = computed(() => props.widget.sortMetric || props.widget.metricType || 'sessions');
const cellColor = (exp, row) => {
  if (exp !== levelMetric.value) { return undefined; }
  const color = thresholdColor(props.widget, cellValue(exp, row));
  return color ? { color, fontWeight: 600 } : undefined;
};

const exportLabel = computed(() => t('sessions.summary.downloadCSV'));
const exportCSV = () => {
  const headers = fieldsData.value.flatMap(fd => [fd.friendlyName, ...metricCols.value.map(metricLabel)]);
  const rows = [];
  for (let r = 0; r < maxRows.value; r++) {
    rows.push(fieldsData.value.flatMap(fd => {
      const row = fd.data[r];
      return [row?.item ?? '', ...metricCols.value.map(m => (row ? cellValue(m, row) : ''))];
    }));
  }
  downloadCSV(headers, rows, `arkime-summary-${props.widget.field || 'summary'}.csv`);
};
</script>

<style scoped>
.mf-table {
  width: 100%;
  border-collapse: collapse;
  font-size: 0.85rem;
}
.mf-table th,
.mf-table td {
  padding: 2px 8px;
  text-align: left;
  white-space: nowrap;
}
.mf-table th {
  position: sticky;
  top: 0;
  background: rgb(var(--v-theme-quaternary-lightest));
  font-weight: 600;
  /* above the value cells' session fields (z-index 1, 4 while hovered),
     which would otherwise draw over the header as they scroll under it */
  z-index: 5;
}
/* a faint divider between each field's column pair */
.mf-table th:nth-of-type(odd):not(:first-of-type),
.mf-table td:nth-of-type(odd):not(:first-of-type) {
  border-left: 1px solid rgb(var(--v-theme-neutral-lighter));
}
.mf-table .num {
  text-align: right;
}
.mf-table .mf-trend-col {
  width: 90px;
  min-width: 70px;
}
.mf-trend {
  display: block;
  width: 100%;
  height: 16px;
}
.mf-trend__line {
  fill: none;
  stroke: rgb(var(--v-theme-foreground-accent));
  stroke-width: 1.25;
  vector-effect: non-scaling-stroke;
}
.mf-trend__fill {
  fill: rgb(var(--v-theme-foreground-accent));
  opacity: 0.15;
}
.mf-table tbody tr:nth-of-type(odd) > td {
  background-color: rgb(var(--v-theme-neutral-lighter));
}
</style>
