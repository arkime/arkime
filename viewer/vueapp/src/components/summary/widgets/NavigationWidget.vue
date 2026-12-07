<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0

Navigation widget: links to the system dashboards (one per protocol) and
the user's saved dashboards, so a dashboard can lead to the others the way a
navigation panel does. Each link opens the Arkime tab with that dashboard
(?dashboard=<id>) and keeps the current search and time range. It is one
wrapping strip of chips, so it fits a one-row widget: each folder's name sits
inline before its dashboards. Clicking a folder's name folds its dashboards
away (all but the one shown) and back; which are folded is remembered in the
browser. The system dashboards with no sessions in the page's search (its
time range, expression and view) are left out until asked for, and dimmed
when they are shown.
-->
<template>
  <WidgetCard
    :png="false"
    :title="title"
    :widget-id="widget.id"
    :loading="loading"
    :has-data="true"
    :info-items="infoItems"
    :link="link"
    @edit="$emit('edit')"
    @remove="$emit('remove')">
    <!-- one wrapping strip: a section label, its ungrouped dashboards, then
         each folder's name followed by its dashboards -->
    <div class="nav-widget">
      <template
        v-for="section in sections"
        :key="section.key">
        <span class="nav-group-label text-medium-emphasis">
          {{ section.label }}
        </span>
        <router-link
          v-for="d in section.top"
          :key="d.id"
          :to="linkTo(d.id)"
          class="nav-chip"
          :class="{ 'nav-chip--current': d.id === currentId }"
          :title="d.description || d.name">
          <v-icon
            v-if="d.id === defaultId"
            icon="mdi-star"
            size="x-small"
            class="me-1 nav-star"
            :title="$t('sessions.summary.config.isDefault')" />
          <v-icon
            v-if="d.shared"
            icon="mdi-share-all"
            size="x-small"
            class="me-1" />
          {{ d.name }}
        </router-link>
        <span
          v-if="section.empty"
          class="text-medium-emphasis nav-none">
          {{ $t('sessions.summary.navigation.none') }}
        </span>
        <template
          v-for="f in section.folders"
          :key="section.key + f.name">
          <button
            type="button"
            class="nav-folder-label text-medium-emphasis"
            :aria-expanded="!isFolded(section, f)"
            :title="$t(isFolded(section, f) ? 'sessions.summary.navigation.unfold' : 'sessions.summary.navigation.fold')"
            @click="toggleFolder(section, f)">
            <v-icon
              :icon="isFolded(section, f) ? 'mdi-folder' : 'mdi-folder-open-outline'"
              size="x-small"
              class="me-1" />{{ f.name }}<span
                v-if="isFolded(section, f)"
                class="nav-folder-count"> ({{ f.items.length }})</span>
          </button>
          <router-link
            v-for="d in shownItems(section, f)"
            :key="d.id"
            :to="linkTo(d.id)"
            class="nav-chip"
            :class="{ 'nav-chip--current': d.id === currentId, 'nav-chip--no-data': noData.has(d.id) }"
            :title="d.description || d.name">
            <v-icon
              v-if="d.id === defaultId"
              icon="mdi-star"
              size="x-small"
              class="me-1 nav-star"
              :title="$t('sessions.summary.config.isDefault')" />
            <v-icon
              v-if="d.shared"
              icon="mdi-share-all"
              size="x-small"
              class="me-1" />
            {{ d.name }}
          </router-link>
        </template>
        <button
          v-if="section.key === 'system' && emptySystem.length > 0"
          type="button"
          class="nav-folder-label text-medium-emphasis"
          @click="showEmpty = !showEmpty">
          <v-icon
            :icon="showEmpty ? 'mdi-eye-off-outline' : 'mdi-eye-outline'"
            size="x-small"
            class="me-1" />{{ showEmpty ? $t('sessions.summary.config.hideNoData') : $t('sessions.summary.config.showNoData', { count: emptySystem.length }) }}
        </button>
      </template>
    </div>
  </WidgetCard>
</template>

<script setup>
import { ref, computed, onMounted, watch } from 'vue';
import { useRoute } from 'vue-router';
import { useStore } from 'vuex';
import { useI18n } from 'vue-i18n';
import WidgetCard from './WidgetCard.vue';
import { createShareableService } from '../../users/ShareableService';
import { loadSystemDashboards, loadNoDataDashboards, pageSearchParams, defaultDashboardId, splitEmptyDashboards } from '../systemDashboards';
import { localizeDashboard } from '../dashboardI18n';
import { groupDashboards } from '../dashboardFolders';

const DashboardService = createShareableService('summaryConfig');
const { t, locale } = useI18n();
const route = useRoute();
const store = useStore();

const props = defineProps({
  widget: { type: Object, required: true },
  // bumped by the page when a dashboard is saved, renamed or deleted
  dashboardsVersion: { type: Number, default: 0 },
  infoItems: { type: Array, default: () => [] },
  link: { type: Object, default: null }
});

defineEmits(['edit', 'remove']);

const title = computed(() => props.widget.title || t('sessions.summary.navigationView'));
const saved = ref([]);
const system = ref([]); // as read, with their translations
// the ones with no sessions in the page's search are left out, not the
// default or the one open, until asked for
const showEmpty = ref(false);
const noData = ref(new Set());
const systemSplit = computed(() => splitEmptyDashboards(system.value, noData.value, [defaultId.value, currentId.value]));
const emptySystem = computed(() => systemSplit.value.hidden);
// in the page's language (a switch redraws them)
const systemShown = computed(() => (showEmpty.value ? system.value : systemSplit.value.shown).map(d => ({ shown: localizeDashboard(d, locale.value), english: d.data?.folder }))
  .map(({ shown: d, english }) => ({ id: d.id, name: d.name, description: d.description, folder: d.data?.folder, folderKey: english })));
const loading = ref(false);

// the system and saved dashboards, each grouped by folder and sorted by
// name (the same grouping the dashboards dropdown shows)
const sections = computed(() => [
  { key: 'system', label: t('sessions.summary.navigation.system'), ...groupDashboards(systemShown.value, locale.value) },
  { key: 'saved', label: t('sessions.summary.navigation.saved'), empty: !loading.value && !saved.value.length, ...groupDashboards(saved.value, locale.value) }
]);

const currentId = computed(() => (typeof route.query.dashboard === 'string' ? route.query.dashboard : ''));
// the user's default dashboard (a saved or a system one), starred
// the Overview when the user hasn't picked one
const defaultId = computed(() => defaultDashboardId(store.state.user?.settings));

// the same search and time, a different dashboard
const linkTo = (id) => ({ path: '/arkime', query: { ...route.query, dashboard: id } });

// the folders folded away, as section:folder (a system folder by its English
// name, so a language switch keeps them); remembered in this browser only
const FOLDED_KEY = 'arkime-nav-folded-folders';
const readFolded = () => {
  try {
    const keys = JSON.parse(localStorage.getItem(FOLDED_KEY) || '[]');
    return new Set(Array.isArray(keys) ? keys.filter(k => typeof k === 'string') : []);
  } catch { return new Set(); }
};
const folded = ref(readFolded());
const foldKey = (section, f) => `${section.key}:${f.items[0]?.folderKey ?? f.name}`;
const isFolded = (section, f) => folded.value.has(foldKey(section, f));
const toggleFolder = (section, f) => {
  const next = new Set(folded.value);
  const key = foldKey(section, f);
  if (next.has(key)) { next.delete(key); } else { next.add(key); }
  folded.value = next;
  try { localStorage.setItem(FOLDED_KEY, JSON.stringify([...next])); } catch { /* not remembered */ }
};
// a folded folder still shows the dashboard on screen, so it can be found
const shownItems = (section, f) => (isFolded(section, f) ? f.items.filter(d => d.id === currentId.value) : f.items);

const load = async () => {
  loading.value = true;
  try {
    const [systemList, response] = await Promise.all([
      loadSystemDashboards({ refresh: true }).catch(() => []),
      DashboardService.list({ length: 1000 })
    ]);
    system.value = systemList;
    saved.value = (response?.data || []).map(d => ({ id: d.id, name: d.name, description: d.description, shared: d.shared, folder: d.data?.folder }));
  } catch (err) {
    saved.value = [];
  } finally {
    loading.value = false;
  }
};

onMounted(load);
// the lists don't depend on the search or on which dashboard is shown (the
// highlight follows the url on its own), so only a save, rename or delete
// refetches them
watch(() => props.dashboardsVersion, load);

// which have data depends on the search (not on which dashboard is open)
const searchParams = computed(() => pageSearchParams(store, route));
const loadNoData = async () => {
  const params = searchParams.value;
  const empty = await loadNoDataDashboards(params);
  if (JSON.stringify(params) === JSON.stringify(searchParams.value)) { noData.value = empty; }
};
onMounted(loadNoData);
watch(() => JSON.stringify(searchParams.value), loadNoData);
</script>

<style scoped>
.nav-widget {
  flex: 1;
  min-height: 0;
  overflow: auto;
  display: flex;
  flex-wrap: wrap;
  align-content: flex-start;
  /* labels and chips differ in font size: aligning their baselines puts every
     piece of the strip on one line (centering them would float the small ones) */
  align-items: baseline;
  gap: 0.25rem 0.3rem;
}
.nav-group-label,
.nav-folder-label {
  display: inline;
  white-space: nowrap;
}
/* the folder icon rides on the label's baseline, not above it */
.nav-folder-label :deep(.v-icon) {
  vertical-align: -0.15em;
}
.nav-group-label {
  font-size: 0.68rem;
  text-transform: uppercase;
  letter-spacing: 0.04em;
  margin-right: 0.15rem;
}
.nav-group-label:not(:first-child) {
  margin-left: 0.6rem;
}
.nav-folder-label {
  font-size: 0.7rem;
  margin-left: 0.45rem;
  margin-right: 0.1rem;
  /* a button that reads as the label it was */
  background: none;
  border: none;
  padding: 0;
  color: inherit;
  cursor: pointer;
}
.nav-folder-label:hover,
.nav-folder-label:focus-visible {
  text-decoration: underline;
}
.nav-chip--no-data {
  opacity: 0.6;
}

.nav-folder-count {
  opacity: 0.8;
}
.nav-chip {
  display: inline-flex;
  align-items: center;
  padding: 0 0.5rem;
  line-height: 1.35rem;
  border-radius: 999px;
  font-size: 0.78rem;
  text-decoration: none;
  color: rgb(var(--v-theme-foreground));
  background: rgb(var(--v-theme-quaternary-lightest));
  border: 1px solid transparent;
  white-space: nowrap;
}
.nav-chip:hover {
  border-color: rgb(var(--v-theme-foreground-accent));
}
.nav-chip--current {
  background: rgb(var(--v-theme-foreground-accent));
  color: rgb(var(--v-theme-button-fg));
}
.nav-star {
  color: rgb(var(--v-theme-foreground-accent));
}
.nav-chip--current .nav-star {
  color: inherit;
}
.nav-none {
  font-size: 0.78rem;
}
</style>
