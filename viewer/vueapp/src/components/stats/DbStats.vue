<!--
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

  How a db the viewer runs itself is doing. arkstore: its disk, this viewer's memory and searches, and how full and
  useful each of its caches is. SQLite: its disk, settings and tables. A part the db doesn't send isn't shown.
-->
<template>
  <div class="arkime-container-fluid mt-2">
    <arkime-loading v-if="!stats && !error" />

    <arkime-error
      v-if="error"
      :message="error" />

    <h5 v-if="showDb">
      {{ $t('stats.dbStats.db-' + db) }}
    </h5>

    <template v-if="stats && !error">
      <div class="db-stats-grid">
        <section
          v-for="card in cards"
          :key="card.id"
          :id="`dbStats-${db}-${card.id}`"
          class="db-stats-card">
          <h6 class="db-stats-title">
            <v-icon
              :icon="card.icon"
              size="small"
              class="me-1" />{{ $t('stats.dbStats.' + card.id) }}
          </h6>
          <div
            v-for="bar in card.bars"
            :key="bar.id"
            class="db-stats-bar">
            <span class="db-stats-label">{{ $t('stats.dbStats.' + bar.id) }}</span>
            <resource-bar
              :value="bar.value"
              :max="bar.max"
              :color="bar.color"
              :label="bar.label" />
          </div>
          <dl class="db-stats-rows">
            <template
              v-for="row in card.rows"
              :key="row.id">
              <dt class="db-stats-label">
                {{ $t('stats.dbStats.' + row.id) }}
              </dt>
              <dd :class="{ 'text-danger': row.bad }">
                {{ row.text }}
              </dd>
            </template>
          </dl>
        </section>
      </div>

      <section
        v-if="stats.caches"
        :id="`dbStats-${db}-caches`"
        class="db-stats-card mt-3">
        <h6 class="db-stats-title">
          <v-icon
            icon="mdi-cached"
            size="small"
            class="me-1" />{{ $t('stats.dbStats.caches') }}
        </h6>
        <table class="db-stats-caches">
          <thead>
            <tr>
              <th class="text-start">
                {{ $t('stats.dbStats.cache') }}
              </th>
              <th class="db-stats-used text-start">
                {{ $t('stats.dbStats.used') }}
              </th>
              <th
                v-for="id in CACHE_COUNTS"
                :key="id"
                class="text-end">
                {{ $t('stats.dbStats.' + id) }}
              </th>
            </tr>
          </thead>
          <tbody>
            <tr
              v-for="cache in stats.caches"
              :key="cache.name">
              <td>
                <strong>{{ $t(`stats.dbStats.cache-${cache.name}`) }}</strong>
                <div class="db-stats-help">
                  {{ $t(`stats.dbStats.cacheHelp-${cache.name}`) }}
                </div>
              </td>
              <td>
                <resource-bar
                  :value="cache.bytes"
                  :max="cache.max"
                  color="success"
                  :label="ofTotal(cache.bytes, cache.max)" />
              </td>
              <td
                v-for="id in CACHE_COUNTS"
                :key="id"
                class="text-end">
                {{ id === 'hitRate' ? hitRate(cache) : count(cache[id]) }}
              </td>
            </tr>
          </tbody>
        </table>
      </section>

      <section
        v-if="stats.tables !== undefined"
        :id="`dbStats-${db}-tables`"
        class="db-stats-card mt-3">
        <h6 class="db-stats-title">
          <v-icon
            icon="mdi-table"
            size="small"
            class="me-1" />{{ $t('stats.dbStats.tables') }}
        </h6>
        <span v-if="!stats.tables">{{ $t('stats.dbStats.noTables') }}</span>
        <table
          v-else
          class="db-stats-caches">
          <thead>
            <tr>
              <th class="text-start">
                {{ $t('stats.dbTables.table') }}
              </th>
              <th
                v-for="id in TABLE_COUNTS"
                :key="id"
                class="text-end">
                {{ $t('stats.dbTables.' + id) }}
              </th>
            </tr>
          </thead>
          <tbody>
            <tr
              v-for="table in stats.tables"
              :key="table.name">
              <td>{{ table.name }}</td>
              <td
                v-for="id in TABLE_COUNTS"
                :key="id"
                class="text-end">
                {{ id === 'rows' ? count(table.rows) : humanReadableBytes(table[id]) }}
              </td>
            </tr>
          </tbody>
        </table>
      </section>

      <p class="db-stats-help mt-2">
        {{ stats.since ? $t('stats.dbStats.since', { date: date(stats.since) }) : $t('stats.dbStats.tablesAt', { date: date(stats.tablesAt) }) }}
      </p>
    </template>
  </div>
</template>

<script setup>
import { computed, onBeforeUnmount, ref, watch } from 'vue';
import { useI18n } from 'vue-i18n';
import { useStore } from 'vuex';
import ArkimeError from '../utils/Error.vue';
import ArkimeLoading from '../utils/Loading.vue';
import ResourceBar from './ResourceBar.vue';
import StatsService from './StatsService.js';
import { roundCommaString, humanReadableBytes, timezoneDateString } from '@common/vueFilters.js';
import { resolveMessage } from '@common/resolveI18nMessage';

const CACHE_COUNTS = ['hitRate', 'entries', 'hits', 'misses', 'evictions'];
const TABLE_COUNTS = ['rows', 'tableBytes', 'indexBytes'];

const props = defineProps({
  db: { type: String, required: true },
  // name the db, for a tab with more than one
  showDb: { type: Boolean, default: false },
  user: { type: Object, default: () => ({}) },
  // ms between loads, 0 for never
  dataInterval: { type: [Number, String], default: 5000 },
  refreshData: { type: Boolean, default: false }
});

const { t } = useI18n();
const store = useStore();
const stats = ref(null);
const error = ref('');

const known = (value) => value !== undefined && value !== null;
const count = (value) => known(value) ? roundCommaString(value) : '';
const date = (ms) => known(ms) ? timezoneDateString(ms, props.user.settings?.timezone, false) : '';
const millis = (ms) => known(ms) ? `${roundCommaString(ms)} ms` : '';
const ofTotal = (used, total) => total
  ? t('stats.dbStats.ofTotal', { used: humanReadableBytes(used), total: humanReadableBytes(total) })
  : humanReadableBytes(used);
const hitRate = ({ hits, misses }) => known(hits) && hits + misses ? `${roundCommaString(hits * 100 / (hits + misses))}%` : '';

const cards = computed(() => {
  const { storage, memory, searches, database } = stats.value;
  const diskUsed = storage.diskTotal - storage.diskFree;
  return [
    {
      id: 'storage',
      icon: 'mdi-harddisk',
      // capture keeps the disk nearly full of pcap, so no warning color
      bars: storage.diskTotal ? [{ id: 'disk', value: diskUsed, max: storage.diskTotal, color: 'success', label: ofTotal(diskUsed, storage.diskTotal) }] : [],
      rows: [
        { id: 'bytes', text: humanReadableBytes(storage.bytes) },
        ...(database
          ? [
            ...(known(storage.wal) ? [{ id: 'wal', text: humanReadableBytes(storage.wal) }] : []),
            { id: 'unused', text: humanReadableBytes(storage.unused) }
          ]
          : [
            { id: 'sessions', text: count(storage.sessions) },
            { id: 'indices', text: count(storage.indices) },
            { id: 'segments', text: count(storage.segments) },
            { id: 'first', text: date(storage.first) },
            { id: 'last', text: date(storage.last) }
          ]),
        ...(storage.badIndices ? [{ id: 'badIndices', text: count(storage.badIndices), bad: true }] : []),
        // only sent to a dbAdmin
        ...(storage.dir ? [{ id: 'dir', text: storage.dir }] : []),
        ...(storage.file ? [{ id: 'file', text: storage.file }] : [])
      ]
    },
    database && {
      id: 'database',
      icon: 'mdi-database',
      rows: [
        { id: 'version', text: database.version },
        { id: 'journalMode', text: database.journalMode.toUpperCase() },
        { id: 'pageSize', text: humanReadableBytes(database.pageSize) },
        { id: 'pages', text: count(database.pages) },
        ...(database.modified ? [{ id: 'modified', text: date(database.modified) }] : [])
      ]
    },
    memory && {
      id: 'memory',
      icon: 'mdi-memory',
      bars: [
        { id: 'rss', value: memory.rss, max: memory.limit, label: ofTotal(memory.rss, memory.limit) },
        // full caches are doing their job, so no warning color
        { id: 'caches', value: memory.caches, max: memory.cachesMax, color: 'success', label: ofTotal(memory.caches, memory.cachesMax) }
      ],
      rows: [
        { id: 'reserved', text: humanReadableBytes(memory.reserved) },
        { id: 'heapUsed', text: humanReadableBytes(memory.heapUsed) }
      ]
    },
    searches && {
      id: 'searches',
      icon: 'mdi-magnify',
      bars: [{ id: 'running', value: searches.running, max: searches.threads, color: 'success', label: t('stats.dbStats.ofTotal', { used: count(searches.running), total: count(searches.threads) }) }],
      rows: [
        { id: 'queued', text: count(searches.queued) },
        { id: 'waiting', text: count(searches.waiting) },
        { id: 'finished', text: count(searches.finished) },
        { id: 'failed', text: count(searches.failed) },
        { id: 'cancelled', text: count(searches.cancelled) },
        { id: 'avgMs', text: millis(searches.avgMs) },
        { id: 'maxMs', text: millis(searches.maxMs) }
      ]
    }
  ].filter(Boolean);
});

let timer;
let unmounted = false;

// The next load is timed from this one's answer, so a slow db isn't asked again while it is still answering
async function loadData () {
  clearTimeout(timer);
  store.commit('setLoadingData', true);
  try {
    stats.value = await StatsService.getDbStats(props.db);
    error.value = '';
  } catch (err) {
    error.value = resolveMessage(err, t);
  }
  store.commit('setLoadingData', false);
  schedule();
}

function schedule () {
  clearTimeout(timer);
  const ms = Number(props.dataInterval);
  if (ms > 0 && !unmounted) { timer = setTimeout(loadData, ms); }
}

watch(() => props.dataInterval, schedule);
watch(() => props.refreshData, (refresh) => { if (refresh) { loadData(); } });
onBeforeUnmount(() => {
  unmounted = true;
  clearTimeout(timer);
});

loadData();
</script>

<style scoped>
.db-stats-grid {
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(280px, 1fr));
  gap: 0.75rem;
}
.db-stats-card {
  padding: 0.6rem 0.75rem;
  border-radius: 8px;
  background: rgb(var(--v-theme-quaternary-lightest));
  border: 1px solid rgba(var(--v-theme-foreground), 0.08);
  overflow-x: auto;
}
.db-stats-title {
  font-weight: 600;
  margin-bottom: 0.5rem;
}
.db-stats-bar {
  margin-bottom: 0.4rem;
}
.db-stats-label {
  font-size: 0.68rem;
  font-weight: 400;
  text-transform: uppercase;
  letter-spacing: 0.03em;
  opacity: 0.75;
}
.db-stats-rows {
  display: grid;
  grid-template-columns: auto 1fr;
  align-items: baseline;
  gap: 0.15rem 0.75rem;
  margin: 0;
}
.db-stats-rows dd {
  margin: 0;
  font-size: 0.85rem;
  font-weight: 600;
  text-align: end;
  overflow-wrap: anywhere;
}
.db-stats-caches {
  width: 100%;
  font-size: 0.85rem;
}
.db-stats-caches th,
.db-stats-caches td {
  padding: 0.3rem 0.5rem;
  border-bottom: 1px solid rgba(var(--v-theme-foreground), 0.08);
}
.db-stats-used {
  width: 25%;
  min-width: 140px;
}
.db-stats-help {
  font-size: 0.75rem;
  opacity: 0.75;
}
</style>
