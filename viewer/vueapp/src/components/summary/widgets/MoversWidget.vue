<!--
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Movers table: the values of one field whose metric changed the most against
the same window earlier (the widget's compare, a day by default), rising or
falling, with the metric now, then, the change and the change as a percentage
(new for a value the earlier window didn't have). Self-fetches (fetchMovers).
A click on a column header sorts the view by it (sortMovers), a third click
goes back to the biggest changes; the dashboard keeps no sort.
-->
<template>
  <WidgetCard
    :title="title"
    :widget-id="widget.id"
    :loading="loading"
    :error="error"
    :has-data="rows.length > 0"
    :info-items="infoItems"
    :link="link"
    :show-export="rows.length > 0"
    :export-label="$t('sessions.summary.downloadCSV')"
    :empty-text="$t('sessions.summary.widget.moversNone')"
    scroll
    @edit="$emit('edit')"
    @remove="$emit('remove')"
    @export="exportCSV"
    @retry="fetchData">
    <table class="movers-table">
      <thead>
        <tr>
          <SortableHeader
            v-for="col in columns"
            :key="col.key"
            :class="{ num: col.key !== 'item' }"
            :order="viewSort?.key === col.key ? viewSort.order : null"
            :first-order="col.key === 'item' ? 'asc' : 'desc'"
            :title="$t('sessions.summary.widget.moversSortTip', { column: col.label })"
            @sort="viewSort = nextSort(viewSort, col.key, true)">
            {{ col.label }}
          </SortableHeader>
        </tr>
      </thead>
      <tbody>
        <tr
          v-for="r in rows"
          :key="String(r.item)">
          <td>
            <arkime-session-field
              v-if="fieldObj"
              :field="fieldObj"
              :value="r.item"
              :expr="fieldObj.exp"
              :parse="true"
              :session-btn="true"
              :pull-left="true" />
            <template v-else>
              {{ r.item }}
            </template>
          </td>
          <td class="num">
            {{ format(r.now) }}
          </td>
          <td class="num text-medium-emphasis">
            {{ format(r.before) }}
          </td>
          <td
            class="num movers-change"
            :class="r.change > 0 ? 'movers-up' : 'movers-down'">
            {{ r.change > 0 ? '▲' : '▼' }} {{ format(Math.abs(r.change)) }}
          </td>
          <td
            class="num"
            :class="r.change > 0 ? 'movers-up' : 'movers-down'">
            {{ percent(r) }}
          </td>
        </tr>
      </tbody>
    </table>
  </WidgetCard>
</template>

<script setup>
import { ref, computed } from 'vue';
import { useI18n } from 'vue-i18n';
import WidgetCard from './WidgetCard.vue';
import SortableHeader from './SortableHeader.vue';
import ArkimeSessionField from '../../sessions/SessionField.vue';
import FieldService from '../../search/FieldService';
import { useSpigraphWidget } from './useSpigraphWidget';
import { fetchMovers, sortMovers, nextSort, formatMetricValue, downloadCSV, metricLabel } from './widgetData';
import { defaultLength } from './viewModes';
import { commaString } from '@common/vueFilters.js';

const { t } = useI18n();

const props = defineProps({
  widget: { type: Object, required: true },
  reloadNonce: { type: Number, default: 0 },
  infoItems: { type: Array, default: () => [] },
  link: { type: Object, default: null }
});

defineEmits(['edit', 'remove']);

// every value looked at (moversRows: [{ item, now, before, change, ratio }]),
// the biggest changes first
const pool = ref([]);
// the column the view is sorted by ({ key, order }), null for the biggest changes
const viewSort = ref(null);
const rows = computed(() => sortMovers(pool.value, viewSort.value, props.widget.length || defaultLength('movers')));

const { loading, error, fetchData } = useSpigraphWidget(
  () => props.widget,
  () => props.reloadNonce,
  (res) => { pool.value = Array.isArray(res) ? res : []; },
  fetchMovers
);

const fieldObj = computed(() => FieldService.getField(props.widget.field, true));
const fieldName = computed(() => fieldObj.value?.friendlyName || props.widget.field);
const metricType = computed(() => props.widget.metricType || 'sessions');
const metricName = computed(() => metricLabel(metricType.value, 'sum', t));
const compareLabel = computed(() => t(`sessions.summary.widget.compare-${props.widget.compare || 'day'}`));
// a new or gone only table says so; it has its own empty text too
const show = computed(() => (['new', 'gone'].includes(props.widget.moversShow) ? props.widget.moversShow : 'all'));
const columns = computed(() => [
  { key: 'item', label: fieldName.value },
  { key: 'now', label: metricName.value },
  { key: 'before', label: compareLabel.value },
  { key: 'change', label: t('sessions.summary.widget.moversChange') },
  { key: 'ratio', label: '%' }
]);
const title = computed(() => props.widget.title || `${t(show.value === 'all' ? 'sessions.summary.moversView' : `sessions.summary.widget.moversShow-${show.value}`)}: ${fieldName.value}`);

const format = (v) => formatMetricValue(metricType.value, v);
// +38% from the earlier window, ×12 once it grew tenfold or more; a value
// it didn't have is new
const percent = (r) => {
  if (r.ratio === null) { return t('sessions.summary.widget.moversNew'); }
  if (r.ratio >= 9) { return `×${commaString(Math.round(r.ratio + 1))}`; }
  const pct = Math.abs(r.ratio * 100);
  return `${r.change > 0 ? '+' : '-'}${pct >= 10 ? Math.round(pct) : pct.toFixed(1)}%`;
};

const exportCSV = () => {
  downloadCSV(
    [fieldName.value, metricName.value, compareLabel.value, t('sessions.summary.widget.moversChange'), '%'],
    rows.value.map(r => [r.item, r.now, r.before, r.change, r.ratio === null ? '' : Math.round(r.ratio * 1000) / 10]),
    `arkime-movers-${props.widget.field || 'field'}.csv`
  );
};
</script>

<style scoped>
.movers-table {
  width: 100%;
  border-collapse: collapse;
  font-size: 0.85rem;
}
.movers-table th,
.movers-table td {
  padding: 2px 8px;
  text-align: left;
  white-space: nowrap;
}
.movers-table th {
  position: sticky;
  top: 0;
  background: rgb(var(--v-theme-quaternary-lightest));
  font-weight: 600;
  /* above the value cells' session fields (z-index 1, 4 while hovered) */
  z-index: 5;
}
.movers-table .num {
  text-align: right;
}
.movers-table tbody tr:nth-of-type(odd) > td {
  background-color: rgb(var(--v-theme-neutral-lighter));
}
.movers-change {
  font-weight: 600;
}
/* which way it moved, by its arrow, as the metric widget shows a change: a
   rise or a fall can each be the news */
.movers-up,
.movers-down {
  font-weight: 600;
}
</style>
