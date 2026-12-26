<!--
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Conversation table: the top pairs of two fields (a source and a destination,
say), as Wireshark's Conversations and ElastiFlow's Top Conversations list
them: each pair's sessions, bytes and packets each way and its first and last
session in the time range. Ranked by sessions or the widget's summed metric.
Self-fetches /api/sessions/summary (its pair search, fetchConversations).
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
    scroll
    @edit="$emit('edit')"
    @remove="$emit('remove')"
    @export="exportCSV"
    @retry="fetchData">
    <table class="conv-table">
      <thead>
        <tr>
          <th>{{ names[0] }}</th>
          <th>{{ names[1] }}</th>
          <th class="num">
            {{ $t('sessions.summary.sessions') }}
          </th>
          <th
            v-for="c in trafficCols"
            :key="c.key"
            class="num"
            :title="c.tip">
            {{ c.label }}
          </th>
          <th>{{ $t('sessions.summary.widget.conversationFirst') }}</th>
          <th>{{ $t('sessions.summary.widget.conversationLast') }}</th>
        </tr>
      </thead>
      <tbody>
        <tr
          v-for="(r, i) in rows"
          :key="i">
          <td
            v-for="(side, s) in [r.item, r.pair]"
            :key="s">
            <arkime-session-field
              v-if="fieldObjs[s]"
              :field="fieldObjs[s]"
              :value="side"
              :expr="fieldObjs[s].exp"
              :parse="true"
              :session-btn="true"
              :pull-left="true" />
            <template v-else>
              {{ side }}
            </template>
          </td>
          <td class="num">
            {{ commaString(r.sessions) }}
          </td>
          <td
            v-for="c in trafficCols"
            :key="c.key"
            class="num">
            {{ c.format(r.conversation?.[c.key] ?? 0) }}
          </td>
          <td class="conv-time">
            {{ time(r.conversation?.firstSeen) }}
          </td>
          <td class="conv-time">
            {{ time(r.conversation?.lastSeen) }}
          </td>
        </tr>
      </tbody>
    </table>
  </WidgetCard>
</template>

<script setup>
import { ref, computed } from 'vue';
import { useI18n } from 'vue-i18n';
import { useStore } from 'vuex';
import WidgetCard from './WidgetCard.vue';
import ArkimeSessionField from '../../sessions/SessionField.vue';
import FieldService from '../../search/FieldService';
import { useSpigraphWidget } from './useSpigraphWidget';
import { fetchConversations, widgetFields, downloadCSV } from './widgetData';
import { commaString, humanReadableBytes, timezoneDateString } from '@common/vueFilters.js';

const { t } = useI18n();
const store = useStore();

const props = defineProps({
  widget: { type: Object, required: true },
  reloadNonce: { type: Number, default: 0 },
  infoItems: { type: Array, default: () => [] },
  link: { type: Object, default: null }
});

defineEmits(['edit', 'remove']);

const rows = ref([]); // [{ item, pair, sessions, conversation: { bytesSrc, ... } }]

const { loading, error, fetchData } = useSpigraphWidget(
  () => props.widget,
  () => props.reloadNonce,
  (res) => { rows.value = Array.isArray(res) ? res : []; },
  fetchConversations
);

const exps = computed(() => widgetFields(props.widget));
const fieldObjs = computed(() => exps.value.map(exp => FieldService.getField(exp, true)));
const names = computed(() => exps.value.map((exp, i) => fieldObjs.value[i]?.friendlyName || exp));
const title = computed(() => props.widget.title || `${t('sessions.summary.conversationsView')}: ${names.value.join(' ↔ ')}`);

// each pair's traffic each way: → is from its first value (the session's
// source side) to its second, ← back
const trafficCols = computed(() => [
  { key: 'bytesSrc', label: `${t('sessions.summary.bytes')} →`, tip: t('sessions.summary.widget.conversationBytesSrc'), format: (v) => humanReadableBytes(v) },
  { key: 'bytesDst', label: `${t('sessions.summary.bytes')} ←`, tip: t('sessions.summary.widget.conversationBytesDst'), format: (v) => humanReadableBytes(v) },
  { key: 'packetsSrc', label: `${t('sessions.summary.packets')} →`, tip: t('sessions.summary.widget.conversationPacketsSrc'), format: (v) => commaString(v) },
  { key: 'packetsDst', label: `${t('sessions.summary.packets')} ←`, tip: t('sessions.summary.widget.conversationPacketsDst'), format: (v) => commaString(v) }
]);

const timezone = computed(() => store.state.user?.settings?.timezone || 'local');
const time = (ms) => (Number.isFinite(ms) ? timezoneDateString(ms, timezone.value) : '');

const exportCSV = () => {
  downloadCSV(
    [...names.value, t('sessions.summary.sessions'), ...trafficCols.value.map(c => c.label),
      t('sessions.summary.widget.conversationFirst'), t('sessions.summary.widget.conversationLast')],
    rows.value.map(r => [r.item, r.pair, r.sessions, ...trafficCols.value.map(c => r.conversation?.[c.key] ?? 0),
      time(r.conversation?.firstSeen), time(r.conversation?.lastSeen)]),
    `arkime-conversations-${exps.value.join('-')}.csv`
  );
};
</script>

<style scoped>
.conv-table {
  width: 100%;
  border-collapse: collapse;
  font-size: 0.85rem;
}
.conv-table th,
.conv-table td {
  padding: 2px 8px;
  text-align: left;
  white-space: nowrap;
}
.conv-table th {
  position: sticky;
  top: 0;
  background: rgb(var(--v-theme-quaternary-lightest));
  font-weight: 600;
  /* above the value cells' session fields (z-index 1, 4 while hovered) */
  z-index: 5;
}
.conv-table .num {
  text-align: right;
}
.conv-table .conv-time {
  font-size: 0.78rem;
  opacity: 0.85;
}
.conv-table tbody tr:nth-of-type(odd) > td {
  background-color: rgb(var(--v-theme-neutral-lighter));
}
</style>
