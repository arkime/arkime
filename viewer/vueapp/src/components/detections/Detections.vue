<!--
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <page-layout class="detections-page">
    <template #chrome>
      <ArkimeCollapsible>
        <div class="page-toolbar">
          <!-- the same search band as sessions: the box grows, time and search beside it -->
          <div class="detections-search px-1 d-flex flex-column justify-center">
            <div class="d-flex align-center ga-1 search-row">
              <Clusters />
              <div class="arkime-input-group arkime-input-group--fluid search-text">
                <span class="arkime-input-label arkime-input-label-fw">
                  <v-icon icon="mdi-magnify" />
                </span>
                <ExpressionAutocompleteInput
                  v-model="filters.expression"
                  :field-list="expressionFields"
                  :fetch-values="fetchValues"
                  :placeholder="$t('detections.searchPlaceholder')"
                  @apply="applyFilters" />
                <v-btn
                  id="detectionsBigSearchBtn"
                  variant="text"
                  size="x-small"
                  density="comfortable"
                  icon
                  class="arkime-input-append-btn"
                  :aria-label="$t('search.bigTypeaheadBtnTip')"
                  @click="bigSearch = true">
                  <v-icon icon="mdi-arrow-expand" />
                  <v-tooltip activator="#detectionsBigSearchBtn">
                    {{ $t('search.bigTypeaheadBtnTip') }}
                  </v-tooltip>
                </v-btn>
                <v-btn
                  v-if="filters.expression"
                  variant="text"
                  size="x-small"
                  density="comfortable"
                  icon
                  class="arkime-input-append-btn"
                  :aria-label="$t('common.clear')"
                  @click="filters.expression = ''; applyFilters()">
                  <v-icon icon="mdi-close" />
                </v-btn>
              </div>
              <v-btn-toggle
                v-model="view"
                class="flex-shrink-0 view-toggle"
                mandatory
                density="compact"
                variant="outlined"
                color="secondary"
                divided
                @update:model-value="applyFilters">
                <v-btn
                  value="records"
                  size="small"
                  density="comfortable">
                  {{ $t('detections.viewRecords') }}
                </v-btn>
                <v-btn
                  value="rules"
                  size="small"
                  density="comfortable">
                  {{ $t('detections.viewByRule') }}
                </v-btn>
              </v-btn-toggle>
              <arkime-time
                :timezone="user.settings.timezone"
                @time-change="applyFilters"
                :hide-bounding="true"
                :hide-interval="true" />
              <v-btn
                variant="flat"
                size="small"
                density="comfortable"
                color="tertiary"
                @click="applyFilters">
                {{ $t('common.search') }}
              </v-btn>
            </div>
          </div>

          <div class="page-subnav d-flex align-center flex-wrap ga-2">
            <arkime-paging
              v-if="view === 'records'"
              :key="pagerKey"
              class="ms-1 d-inline"
              :length-default="50"
              :records-total="recordsTotal"
              :records-filtered="recordsFiltered"
              @change-paging="changePaging" />
            <button
              v-for="s in severityNames"
              :key="s"
              type="button"
              class="severity-count"
              :title="$t('detections.addToSearchTip', { clause: `severity == ${s}` })"
              @click="addSeverity(s)">
              <v-chip
                size="small"
                :color="severityColor(severityNum(s))">
                {{ severityLabel(s) }}: {{ (severities[severityNum(s)] || 0).toLocaleString() }}
              </v-chip>
            </button>
            <!-- where detections came from -->
            <span class="text-muted ms-2">{{ $t('detections.sourceLabel') }}:</span>
            <button
              v-for="src in DETECTION_SOURCES"
              :key="src.id"
              type="button"
              class="severity-count"
              :title="$t('detections.addToSearchTip', { clause: src.clause })"
              @click="addSource(src)">
              <v-chip
                size="small"
                variant="outlined">
                <v-icon
                  :icon="src.icon"
                  start />
                {{ $t(src.label) }}
              </v-chip>
            </button> <!-- /where detections came from -->
            <template v-if="view === 'records'">
              <div class="arkime-input-group comment-input">
                <input
                  type="text"
                  class="arkime-input-control"
                  v-model="comment"
                  :disabled="!canTriage"
                  :aria-label="$t('detections.commentPlaceholder')"
                  :placeholder="$t('detections.commentPlaceholder')">
                <v-btn
                  v-if="comment"
                  variant="text"
                  size="x-small"
                  density="comfortable"
                  icon
                  class="arkime-input-append-btn"
                  :aria-label="$t('common.clear')"
                  :title="$t('common.clear')"
                  @click="comment = ''">
                  <v-icon icon="mdi-close" />
                </v-btn>
              </div>
              <v-menu location="bottom start">
                <template #activator="{ props: activatorProps }">
                  <!-- the tip is on a span, a disabled button gets no mouse events -->
                  <span :title="$t('detections.setStatusTip')">
                    <v-btn
                      v-bind="activatorProps"
                      size="small"
                      density="comfortable"
                      variant="flat"
                      color="primary"
                      append-icon="mdi-menu-down"
                      :disabled="!canTriage || !selected.length || triaging">
                      {{ $t('detections.setStatus') }}
                    </v-btn>
                  </span>
                </template>
                <v-list
                  density="compact"
                  lines="three"
                  max-width="380">
                  <v-list-item
                    v-for="act in actions"
                    :key="act.status"
                    :title="act.label"
                    :subtitle="act.tip"
                    :disabled="act.status === '' && !comment.trim()"
                    @click="triage(act.status)">
                    <template #prepend>
                      <v-icon
                        :icon="act.icon"
                        :color="act.color" />
                    </template>
                  </v-list-item>
                </v-list>
              </v-menu>
              <span
                v-if="selected.length"
                class="text-muted-more">
                {{ $t('detections.selectedCount', { count: selected.length }) }}
              </span>
              <router-link
                v-if="records.length"
                :to="pageSessionsLink"
                :title="$t('detections.pageSessionsTip')">
                <v-icon icon="mdi-table" />
                {{ $t('detections.viewSessions') }}
              </router-link>
              <span
                v-if="!canTriage"
                class="text-muted-more">
                {{ $t('detections.noTriagePermission') }}
              </span>
            </template>
          </div>
        </div>
      </ArkimeCollapsible>
    </template>

    <div class="px-2 mt-2">
      <v-alert
        v-if="error"
        type="error"
        variant="tonal"
        density="compact"
        class="mb-2">
        {{ error }}
      </v-alert>

      <arkime-loading v-if="loading && !records.length && !rules.length" />

      <!-- by rule -->
      <table
        v-if="view === 'rules'"
        class="detections-table small">
        <thead>
          <tr>
            <th
              v-for="c in ruleColumns"
              :key="c.id"
              class="cursor-pointer"
              :class="c.classes"
              :aria-sort="ruleSort === c.id ? (ruleDesc ? 'descending' : 'ascending') : undefined"
              @click="sortRulesBy(c.id)">
              {{ c.label }}
              <v-icon
                v-if="ruleSort === c.id"
                size="x-small"
                :icon="ruleDesc ? 'mdi-chevron-down' : 'mdi-chevron-up'" />
            </th>
            <th>{{ $t('detections.sessions') }}</th>
          </tr>
        </thead>
        <tbody>
          <tr v-if="!loading && !rules.length">
            <td
              colspan="7"
              class="text-center text-muted-more">
              <i18n-t
                v-if="unfiltered"
                keypath="detections.noneYet"
                tag="span"
                scope="global">
                <template #link>
                  <a
                    href="https://arkime.com/detections"
                    target="_blank"
                    rel="noopener noreferrer">arkime.com/detections</a>
                </template>
              </i18n-t>
              <template v-else>
                {{ $t('detections.noResults') }}
              </template>
            </td>
          </tr>
          <tr
            v-for="r in sortedRules"
            :key="r.rule">
            <td>
              <v-chip
                size="x-small"
                :color="severityColor(r.severity)">
                {{ severityLabel(r.severity) }}
              </v-chip>
            </td>
            <td>
              <a
                href="#"
                :title="$t('detections.filterByRule')"
                @click.prevent="filterRule(r.rule)">{{ r.name || r.rule }}</a>
              <div
                v-if="r.name && r.name !== r.rule"
                class="text-muted-more small">
                {{ r.rule }}
              </div>
            </td>
            <td class="text-end">
              {{ (r.records || 0).toLocaleString() }}
            </td>
            <td class="text-end">
              {{ (r.count || 0).toLocaleString() }}
            </td>
            <td>{{ fmtTs(r.first) }}</td>
            <td>{{ fmtTs(r.last) }}</td>
            <td>
              <router-link
                :to="ruleSessionsLink(r.rule, r.first, r.last)"
                :title="$t('detections.viewRuleSessions')">
                <v-icon icon="mdi-table" />
                {{ $t('detections.viewSessions') }}
              </router-link>
            </td>
          </tr>
        </tbody>
      </table>

      <!-- records -->
      <table
        v-else
        class="detections-table small"
        :style="recordsTableStyle">
        <thead>
          <tr>
            <th class="col-check">
              <input
                type="checkbox"
                :aria-label="$t('detections.selectAll')"
                :disabled="!canTriage"
                :checked="allSelected"
                @change="toggleAll">
            </th>
            <th class="col-expand" />
            <th
              v-for="c in columns"
              :key="c.id"
              class="resizable"
              :class="[c.classes, { 'cursor-pointer': c.sort }]"
              :style="colWidths[c.id] ? { width: `${colWidths[c.id]}px` } : undefined"
              :aria-sort="c.sort && sortField === c.sort ? (desc ? 'descending' : 'ascending') : undefined"
              @click="c.sort && !resizedJustNow() && sortBy(c.sort)">
              {{ c.label }}
              <v-icon
                v-if="c.sort && sortField === c.sort"
                size="x-small"
                :icon="desc ? 'mdi-chevron-down' : 'mdi-chevron-up'" />
              <div
                class="grip"
                :title="$t('common.resizeColumnTip')"
                @click.stop
                @dblclick.stop="resetColWidth(c.id)"
                @pointerdown="startColResize($event, c.id)" />
            </th>
          </tr>
        </thead>
        <tbody>
          <tr v-if="!loading && !records.length">
            <td
              :colspan="columns.length + 2"
              class="text-center text-muted-more">
              <i18n-t
                v-if="unfiltered"
                keypath="detections.noneYet"
                tag="span"
                scope="global">
                <template #link>
                  <a
                    href="https://arkime.com/detections"
                    target="_blank"
                    rel="noopener noreferrer">arkime.com/detections</a>
                </template>
              </i18n-t>
              <template v-else>
                {{ $t('detections.noResults') }}
              </template>
            </td>
          </tr>
          <template
            v-for="d in records"
            :key="d.id">
            <tr>
              <td class="col-check">
                <input
                  type="checkbox"
                  :aria-label="$t('detections.selectRow')"
                  :disabled="!canTriage"
                  :value="d.id"
                  v-model="selected">
              </td>
              <td class="col-expand">
                <toggle-btn
                  :opened="!!expanded[d.id]"
                  :aria-expanded="!!expanded[d.id]"
                  :aria-label="expanded[d.id] ? $t('detections.collapse') : $t('detections.expand')"
                  @toggle="toggleExpand(d)" />
              </td>
              <td>
                <v-chip
                  size="x-small"
                  :color="severityColor(d.event?.severity)">
                  {{ severityLabel(d.event?.severity) }}
                </v-chip>
              </td>
              <td class="no-wrap">
                {{ fmtTs(d.seen?.last) }}
              </td>
              <td>
                <template v-if="d.rule?.name">
                  <ExpressionValue
                    v-model="filters.expression"
                    field="rule.name"
                    :value="d.rule.name"
                    @add="applyFilters" />
                  <div class="text-muted-more">
                    <ExpressionValue
                      v-model="filters.expression"
                      field="rule"
                      :value="d.rule.id"
                      @add="applyFilters" />
                  </div>
                </template>
                <ExpressionValue
                  v-else-if="d.rule?.id"
                  v-model="filters.expression"
                  field="rule"
                  :value="d.rule.id"
                  @add="applyFilters" />
              </td>
              <td class="msg">
                {{ d.message }}
              </td>
              <td class="no-wrap">
                {{ endpoint(d.source) }}
                <span v-if="d.source?.ip || d.destination?.ip">→</span>
                {{ endpoint(d.destination) }}
              </td>
              <td class="text-end">
                {{ (d.seen?.count || 0).toLocaleString() }}
              </td>
              <td>
                <ExpressionValue
                  v-model="filters.expression"
                  field="status"
                  :value="d.triage?.status || 'new'"
                  :label="statusLabel(d.triage?.status || 'new')"
                  @add="applyFilters" />
              </td>
              <td>
                <!-- node searches observer.name, arkime.node is only shown -->
                <ExpressionValue
                  v-if="d.observer?.name"
                  v-model="filters.expression"
                  field="node"
                  :value="d.observer.name"
                  :label="d.arkime?.node || d.observer.name"
                  @add="applyFilters" />
                <template v-else>
                  {{ d.arkime?.node }}
                </template>
              </td>
            </tr>
            <tr v-if="expanded[d.id]">
              <td />
              <td />
              <td
                :colspan="columns.length"
                class="detail-cell">
                <dl class="detail-list">
                  <template v-if="d.arkime?.severity_original">
                    <dt>{{ $t('detections.severityOriginal') }}</dt>
                    <dd>{{ severityLabel(d.arkime.severity_original) }}</dd>
                  </template>
                  <template v-if="d.rule?.category">
                    <dt>{{ $t('detections.category') }}</dt>
                    <dd>{{ d.rule.category }}</dd>
                  </template>
                  <template v-if="d.rule?.ruleset">
                    <dt>{{ $t('detections.ruleset') }}</dt>
                    <dd>{{ d.rule.ruleset }}</dd>
                  </template>
                  <template v-if="d.rule?.reference">
                    <dt>{{ $t('detections.reference') }}</dt>
                    <dd>
                      <a
                        v-if="safeUrl(d.rule.reference)"
                        :href="d.rule.reference"
                        target="_blank"
                        rel="noopener noreferrer">{{ d.rule.reference }}</a>
                      <span v-else>{{ d.rule.reference }}</span>
                    </dd>
                  </template>
                  <template v-if="d.rule?.definition">
                    <dt>{{ $t('detections.ruleDefinition') }}</dt>
                    <dd><pre class="rule-definition">{{ d.rule.definition }}</pre></dd>
                  </template>
                  <template v-if="list(d.vulnerability?.id).length">
                    <dt>{{ $t('detections.vulnerabilities') }}</dt>
                    <dd>{{ list(d.vulnerability.id).join(', ') }}</dd>
                  </template>
                  <template v-if="list(d.threat?.technique?.id).length">
                    <dt>{{ $t('detections.mitre') }}</dt>
                    <dd>{{ list(d.threat.technique.id).join(', ') }}</dd>
                  </template>
                  <template v-if="d.arkime?.scope">
                    <dt>{{ $t('detections.scope') }}</dt>
                    <dd>{{ d.arkime.scope }}</dd>
                  </template>
                  <template v-if="d.arkime?.identifier">
                    <dt>{{ $t('detections.identifier') }}</dt>
                    <dd>{{ d.arkime.identifier }}</dd>
                  </template>
                  <dt>{{ $t('detections.colFirstSeen') }}</dt>
                  <dd>{{ fmtTs(d.seen?.first) }}</dd>
                  <dt>{{ $t('detections.colLastSeen') }}</dt>
                  <dd>{{ fmtTs(d.seen?.last) }}</dd>
                  <template v-if="d.network?.community_id">
                    <dt>{{ $t('detections.communityId') }}</dt>
                    <dd>{{ d.network.community_id }}</dd>
                  </template>
                </dl>

                <template v-if="evidenceRows(d).length">
                  <strong>{{ $t('detections.evidence') }}</strong>
                  <dl class="detail-list">
                    <template
                      v-for="[k, v] in evidenceRows(d)"
                      :key="k">
                      <dt>{{ k }}</dt>
                      <dd>{{ v }}</dd>
                    </template>
                  </dl>
                </template>

                <strong>{{ $t('detections.triageHistory') }}</strong>
                <div
                  v-if="!d.triage?.history?.length"
                  class="text-muted-more">
                  {{ $t('detections.noHistory') }}
                </div>
                <ul
                  v-else
                  class="history-list">
                  <li
                    v-for="(h, i) in d.triage.history"
                    :key="i">
                    {{ fmtTs(h.time) }} {{ h.user }}: {{ [h.status && statusLabel(h.status), h.comment].filter(Boolean).join(' - ') }}
                  </li>
                </ul>

                <div class="detection-sessions">
                  <SessionsWidget :widget="sessionsWidget(d)" />
                </div>
                <router-link :to="sessionsLink(d)">
                  <v-icon icon="mdi-table" />
                  {{ $t('detections.viewSessions') }}
                </router-link>
                <span class="ms-1 text-muted-more">
                  <v-icon
                    v-if="sessionCounts[d.id] === undefined"
                    icon="mdi-loading"
                    class="mdi-spin"
                    size="x-small" />
                  <template v-else-if="sessionCounts[d.id] !== null">({{ sessionCounts[d.id].toLocaleString() }})</template>
                </span>
                <router-link
                  v-if="d.rule?.id"
                  class="ms-3"
                  :to="ruleSessionsLink(d.rule.id, undefined, undefined, d.cluster)">
                  <v-icon icon="mdi-table-multiple" />
                  {{ $t('detections.viewRuleSessions') }}
                </router-link>
              </td>
            </tr>
          </template>
        </tbody>
      </table>
    </div>

    <div class="detections-message">
      <arkime-toast
        :message="msg"
        :type="msgType"
        :done="() => { msg = ''; }" />
    </div>
    <BigExpressionModal
      v-model="bigSearch"
      v-model:expression="filters.expression"
      :field-list="expressionFields"
      :fetch-values="fetchValues"
      :placeholder="$t('detections.searchPlaceholder')"
      :apply-label="$t('common.search')"
      @apply="applyFilters" />
  </page-layout>
</template>

<script setup>
import { ref, reactive, computed, watch, onMounted, provide } from 'vue';
import { useStore } from 'vuex';
import { useRoute, useRouter } from 'vue-router';
import { useI18n } from 'vue-i18n';
import PageLayout from '../utils/PageLayout.vue';
import ArkimeCollapsible from '../utils/CollapsibleWrapper.vue';
import ArkimeTime from '../search/Time.vue';
import ExpressionAutocompleteInput from '../search/ExpressionAutocompleteInput.vue';
import BigExpressionModal from '../search/BigExpressionModal.vue';
import Clusters from '../utils/Clusters.vue';
import ArkimeToast from '../utils/Toast.vue';
import ArkimeLoading from '../utils/Loading.vue';
import ArkimePaging from '@common/Pagination.vue';
import ToggleBtn from '@common/ToggleBtn.vue';
import ExpressionValue from '../utils/ExpressionValue.vue';
import SessionsWidget from '../summary/widgets/SessionsWidget.vue';
import { timezoneDateString } from '@common/vueFilters.js';
import { resolveMessage } from '@common/resolveI18nMessage';
import DetectionsService from './DetectionsService.js';
import { DETECTION_SOURCES, setClause } from './sources.js';
import { SEVERITY_COLORS } from './detectionsDot.js';
import UserService from '../users/UserService.js';
import { useColumnResize } from '@common/composables/useColumnResize.js';

const store = useStore();
const route = useRoute();
const router = useRouter();
const { t } = useI18n();

const severityNames = ['info', 'low', 'medium', 'high'];
const statusNames = ['new', 'escalated', 'tuning', 'archived'];

// Own param names, expression and view belong to the session pages and the navbar carries them
const q = route.query;
const DEFAULT_EXPRESSION = 'status != archived';
const filters = reactive({
  expression: q.detExpression ?? DEFAULT_EXPRESSION
});
const bigSearch = ref(false);
const view = ref(q.detView === 'rules' ? 'rules' : 'records');
const sortField = ref(q.sortField || 'seen.last');
const desc = ref(q.desc !== 'false');
const start = ref(0);
const pageLen = ref(parseInt(q.length) || 50);
const pagerKey = ref(0);

const records = ref([]);
const rules = ref([]);
const severities = ref({});
const recordsTotal = ref(undefined);
const recordsFiltered = ref(undefined);
const loading = ref(false);
const error = ref('');
// Nothing found without a search of the user's own, so point at how to turn detections on
const loadedExpression = ref(null);
const unfiltered = computed(() => !loadedExpression.value || loadedExpression.value === DEFAULT_EXPRESSION);
const expanded = ref({});
const sessionCounts = ref({});
// the dashboard's sessions list, without its title and menu
provide('widgetBare', true);
const SESSION_FIELDS = ['starttime', 'stoptime', 'ip.src', 'port.src', 'ip.dst', 'port.dst', 'protocols', 'packets', 'databytes'];
function sessionsWidget (d) {
  return { id: `detection-${d.id}`, viewMode: 'sessions', field: 'starttime', fields: SESSION_FIELDS, length: 10, scope: sessionsQuery(d) };
}
const selected = ref([]);
const comment = ref('');
const triaging = ref(false);
const msg = ref('');
const msgType = ref(undefined);

const user = computed(() => store.state.user);
const canTriage = computed(() => !!user.value?.canTriageDetections);
const allSelected = computed(() => records.value.length > 0 && selected.value.length === records.value.length);

const columns = computed(() => [
  { id: 'severity', label: t('detections.colSeverity'), sort: 'event.severity' },
  { id: 'lastSeen', label: t('detections.colLastSeen'), sort: 'seen.last' },
  { id: 'rule', label: t('detections.colRule'), sort: 'rule.id' },
  { id: 'message', label: t('detections.colMessage') },
  { id: 'connection', label: t('detections.colConnection') },
  { id: 'count', label: t('detections.colCount'), sort: 'seen.count', classes: 'text-end' },
  { id: 'status', label: t('detections.colStatus') },
  { id: 'node', label: t('detections.colNode') }
]);

// By Rule has up to 1000 rules, those with the most records, and sorts them here
const ruleColumns = computed(() => [
  { id: 'severity', label: t('detections.colSeverity') },
  { id: 'rule', label: t('detections.colRule') },
  { id: 'records', label: t('detections.colRecords'), classes: 'text-end' },
  { id: 'count', label: t('detections.colCount'), classes: 'text-end' },
  { id: 'first', label: t('detections.colFirstSeen') },
  { id: 'last', label: t('detections.colLastSeen') }
]);
const ruleSort = ref('last');
const ruleDesc = ref(true);
// severity 1 is high, so negate it to put high first when descending
const RULE_SORT_KEYS = {
  severity: r => -(r.severity ?? 5),
  rule: r => (r.name || r.rule || '').toLowerCase(),
  records: r => r.records ?? 0,
  count: r => r.count ?? 0,
  first: r => r.first ?? 0,
  last: r => r.last ?? 0
};
const sortedRules = computed(() => {
  const key = RULE_SORT_KEYS[ruleSort.value];
  const dir = ruleDesc.value ? -1 : 1;
  return [...rules.value].sort((a, b) => {
    const ka = key(a);
    const kb = key(b);
    const c = typeof ka === 'string' ? ka.localeCompare(kb) : ka - kb;
    return c * dir || (b.last ?? 0) - (a.last ?? 0);
  });
});
function sortRulesBy (id) {
  if (ruleSort.value === id) { ruleDesc.value = !ruleDesc.value; } else { ruleSort.value = id; ruleDesc.value = id !== 'rule'; }
}

// Column widths the user dragged, kept in their saved table states
const COL_WIDTHS_STATE = 'detectionsColWidths';
const colWidths = ref({});
const { startResize } = useColumnResize({ minWidth: 50 });
let resizedAt = 0;
function resizedJustNow () { return Date.now() - resizedAt < 300; }
function saveColWidths () {
  UserService.saveState(colWidths.value, COL_WIDTHS_STATE).catch(() => {});
}
// Once a column has a width they all get one, a fixed layout keeps them
const recordsTableStyle = computed(() => {
  if (!columns.value.every(c => colWidths.value[c.id])) { return undefined; }
  const total = columns.value.reduce((sum, c) => sum + colWidths.value[c.id], 28 + 36);
  return { tableLayout: 'fixed', width: `${total}px`, minWidth: '100%' };
});
function startColResize (e, id) {
  const th = e.target.closest('th');
  const widths = {};
  th.parentElement.querySelectorAll('th.resizable').forEach((el, i) => { widths[columns.value[i].id] = el.offsetWidth; });
  startResize(e, th, e.target, (width) => {
    colWidths.value = { ...widths, ...colWidths.value, [id]: width };
    resizedAt = Date.now();
    saveColWidths();
  });
}
function resetColWidth (id) {
  const rest = { ...colWidths.value };
  delete rest[id];
  colWidths.value = rest;
  saveColWidths();
}

// the fields the api's detectionExpression.js knows
const expressionFields = computed(() => [
  ['rule', 'str', 'detections.colRule'],
  ['rule.name', 'text', 'detections.fieldRuleName'],
  ['ruleset', 'str', 'detections.ruleset'],
  ['category', 'str', 'detections.category'],
  ['message', 'text', 'detections.colMessage'],
  ['severity', 'integer', 'detections.severity', severityNames],
  ['status', 'str', 'detections.status', statusNames],
  ['triage.user', 'str', 'detections.fieldTriageUser'],
  ['ip', 'ip', 'detections.fieldIp'],
  ['ip.src', 'ip', 'detections.fieldIpSrc'],
  ['ip.dst', 'ip', 'detections.fieldIpDst'],
  ['port', 'integer', 'detections.fieldPort'],
  ['port.src', 'integer', 'detections.fieldPortSrc'],
  ['port.dst', 'integer', 'detections.fieldPortDst'],
  ['protocol', 'str', 'detections.fieldProtocol'],
  ['community_id', 'str', 'detections.communityId'],
  ['node', 'str', 'detections.colNode'],
  ['scope', 'str', 'detections.scope'],
  ['vulnerability', 'str', 'detections.vulnerabilities'],
  ['mitre', 'str', 'detections.mitre'],
  ['count', 'integer', 'detections.colCount'],
  ['id', 'id', 'detections.fieldId']
].map(([exp, type, label, values]) => ({ exp, type, friendlyName: t(label), values })));

async function fetchValues (field, text) {
  const params = { field: field.exp, autocomplete: text };
  if (store.state.timeRange === '0') {
    params.startTime = store.state.time.startTime;
    params.stopTime = store.state.time.stopTime;
  } else {
    params.date = store.state.timeRange;
  }
  return (await DetectionsService.getValues(params)).data;
}

const actions = computed(() => [
  { status: 'escalated', label: t('detections.escalate'), tip: t('detections.escalateTip'), icon: 'mdi-arrow-up-bold', color: 'warning' },
  { status: 'tuning', label: t('detections.needsTuning'), tip: t('detections.needsTuningTip'), icon: 'mdi-tune', color: 'info' },
  { status: 'archived', label: t('detections.archive'), tip: t('detections.archiveTip'), icon: 'mdi-archive', color: 'primary' },
  { status: 'new', label: t('detections.markNew'), tip: t('detections.markNewTip'), icon: 'mdi-new-box', color: 'secondary' },
  // no status, only the comment goes in the history
  { status: '', label: t('detections.commentOnly'), tip: t('detections.commentOnlyTip'), icon: 'mdi-comment-text', color: 'secondary' }
]);

function severityNum (sev) { return severityNames.length - severityNames.indexOf(sev); }
function severityLabel (s) {
  const sev = typeof s === 'number' ? severityNames[severityNames.length - s] : s;
  return sev ? t(`detections.severity${sev[0].toUpperCase()}${sev.slice(1)}`) : '';
}
function severityColor (n) { return SEVERITY_COLORS[n] || 'secondary'; }
function statusLabel (s) {
  return statusNames.includes(s) ? t(`detections.status${s[0].toUpperCase()}${s.slice(1)}`) : s;
}
function fmtTs (ts) {
  if (!ts) { return '—'; }
  const settings = user.value?.settings;
  return timezoneDateString(ts, settings?.timezone ?? 'local', settings?.ms ?? false);
}
function endpoint (ep) {
  if (!ep?.ip) { return ''; }
  if (ep.port === undefined) { return ep.ip; }
  return ep.ip.includes(':') ? `[${ep.ip}]:${ep.port}` : `${ep.ip}:${ep.port}`;
}
function list (v) { return v === undefined || v === null ? [] : [].concat(v); }
function safeUrl (u) { return /^https?:\/\//i.test(u); }

function evidenceRows (d) {
  return Object.entries(d.arkime?.evidence || {}).map(([k, v]) => {
    let val = v;
    if (Array.isArray(v)) { val = v.join(', '); } else if (typeof v === 'boolean') { val = v ? t('common.yes') : t('common.no'); } else if (v && typeof v === 'object') { val = JSON.stringify(v); }
    return [k, String(val)];
  });
}

// A little past the first and last seen, else the time range the detections search used
function sessionsTime (first, last) {
  if (first && last) {
    return { startTime: Math.floor(first / 1000) - 300, stopTime: Math.ceil(last / 1000) + 300 };
  }
  if (store.state.timeRange === '0') {
    return { startTime: store.state.time.startTime, stopTime: store.state.time.stopTime };
  }
  return { date: store.state.timeRange };
}
function sessionsQuery (d) {
  const query = { expression: `detection.id == ${d.id}`, ...sessionsTime(d.seen?.first || 1, d.seen?.last || 1) };
  if (d.cluster) { query.cluster = d.cluster; }
  return query;
}
function sessionsLink (d) {
  return { path: '/sessions', query: sessionsQuery(d) };
}
function quoteValue (v) {
  return /^[\w.:-]+$/.test(v) ? v : `"${v.replace(/["\\]/g, '\\$&')}"`;
}
function ruleSessionsLink (rule, first, last, cluster) {
  const query = { expression: `detection.rule == ${quoteValue(rule)}`, ...sessionsTime(first, last) };
  if (cluster || route.query.cluster) { query.cluster = cluster || route.query.cluster; }
  return { path: '/sessions', query };
}
// The selected records, else the page of them
const pageSessionsLink = computed(() => {
  const ids = selected.value.length ? selected.value : records.value.map(d => d.id);
  const shown = records.value.filter(d => ids.includes(d.id));
  const first = Math.min(...shown.map(d => d.seen?.first || Infinity));
  const last = Math.max(...shown.map(d => d.seen?.last || 0));
  const query = { expression: `detection.id == [${ids.join(',')}]`, ...sessionsTime(Number.isFinite(first) ? first : 0, last) };
  if (route.query.cluster) { query.cluster = route.query.cluster; }
  return { path: '/sessions', query };
});

// Counted the first time a record is opened, the same search the sessions link runs
async function countSessions (d) {
  if (d.id in sessionCounts.value) { return; }
  sessionCounts.value = { ...sessionCounts.value, [d.id]: undefined };
  let count = null;
  try {
    count = await DetectionsService.countSessions(sessionsQuery(d));
  } catch {}
  sessionCounts.value = { ...sessionCounts.value, [d.id]: Number.isFinite(count) ? count : null };
}

function apiParams () {
  const p = {};
  if (store.state.timeRange === '0') {
    p.startTime = store.state.time.startTime;
    p.stopTime = store.state.time.stopTime;
  } else {
    p.date = store.state.timeRange;
  }
  if (filters.expression) { p.expression = filters.expression; }
  if (route.query.cluster) { p.cluster = route.query.cluster; }
  return p;
}

function syncRoute () {
  const query = { ...route.query };
  const set = (k, v) => { if (v) { query[k] = v; } else { delete query[k]; } };
  set('detView', view.value === 'rules' ? 'rules' : '');
  query.detExpression = filters.expression;
  query.sortField = sortField.value;
  query.desc = String(desc.value);
  router.replace({ query });
}

let loadSeq = 0;
async function load () {
  const seq = ++loadSeq;
  error.value = '';
  if (route.query.cluster === 'none') {
    records.value = [];
    rules.value = [];
    error.value = t('utils.noClusterSelected');
    loading.value = false;
    return;
  }
  loading.value = true;
  try {
    const params = apiParams();
    if (view.value === 'rules') {
      const r = await DetectionsService.getRules(params);
      if (seq !== loadSeq) { return; }
      rules.value = r.data || [];
      severities.value = r.severities || {};
      loadedExpression.value = params.expression ?? '';
    } else {
      const r = await DetectionsService.get({
        ...params, sortField: sortField.value, desc: sortField.value === 'event.severity' ? !desc.value : desc.value, start: start.value, length: pageLen.value
      });
      if (seq !== loadSeq) { return; }
      records.value = r.data || [];
      severities.value = r.severities || {};
      loadedExpression.value = params.expression ?? '';
      recordsTotal.value = r.recordsTotal;
      recordsFiltered.value = r.recordsFiltered;
      selected.value = [];
    }
  } catch (err) {
    if (seq === loadSeq) { error.value = t('detections.errorLoad', { reason: resolveMessage(err, t) }); }
  } finally {
    if (seq === loadSeq) { loading.value = false; }
  }
}

function applyFilters () {
  start.value = 0;
  pagerKey.value++;
  syncRoute();
  load();
}

function changePaging (p) {
  start.value = p.start;
  pageLen.value = p.length;
  load();
}

function sortBy (field) {
  if (sortField.value === field) { desc.value = !desc.value; } else { sortField.value = field; desc.value = true; }
  applyFilters();
}

// Add clause to the search, replacing a clause on the same field when the search is a plain && list
function addClause (field, clause) {
  filters.expression = setClause(filters.expression, field, clause);
}

function addSource (src) {
  addClause('rule', src.clause);
  applyFilters();
}

function addSeverity (sev) {
  addClause('severity', `severity == ${sev}`);
  applyFilters();
}

function filterRule (rule) {
  addClause('rule', `rule == ${quoteValue(rule)}`);
  view.value = 'records';
  applyFilters();
}

function toggleExpand (d) {
  expanded.value = { ...expanded.value, [d.id]: !expanded.value[d.id] };
  if (expanded.value[d.id]) { countSessions(d); }
}
function toggleAll () { selected.value = allSelected.value ? [] : records.value.map(d => d.id); }

async function triage (newStatus) {
  if (!canTriage.value || !selected.value.length) { return; }
  triaging.value = true;
  try {
    // a multiviewer's records each say which cluster they are in
    const byCluster = new Map();
    for (const id of selected.value) {
      const cluster = records.value.find(d => d.id === id)?.cluster;
      if (!byCluster.has(cluster)) { byCluster.set(cluster, []); }
      byCluster.get(cluster).push(id);
    }
    let failed = 0;
    let updated = 0;
    for (const [cluster, ids] of byCluster) {
      const r = await DetectionsService.triage(ids, newStatus, comment.value, cluster);
      failed += Array.isArray(r.failed) ? r.failed.length : (r.failed || 0);
      updated += Array.isArray(r.updated) ? r.updated.length : (r.updated || 0);
    }
    msg.value = failed ? t('detections.triageFailed', { count: failed }) : t('detections.triageDone', { count: updated });
    msgType.value = failed ? 'danger' : 'success';
    comment.value = '';
    await load();
  } catch (err) {
    msg.value = resolveMessage(err, t);
    msgType.value = 'danger';
  } finally {
    triaging.value = false;
  }
}

watch(() => route.query.cluster, (newVal, oldVal) => {
  if (newVal !== oldVal) { applyFilters(); }
});

onMounted(() => {
  // wait for the time component to settle the store's time range
  setTimeout(load);
  UserService.getState(COL_WIDTHS_STATE).then((state) => {
    if (state && typeof state === 'object') {
      colWidths.value = Object.fromEntries(Object.entries(state).filter(([, w]) => Number.isFinite(w)));
    }
  }).catch(() => {});
});
</script>

<style scoped>
.detections-table {
  width: 100%;
  margin-bottom: 1rem;
  font-size: 0.875rem;
  border-collapse: collapse;
  color: rgb(var(--v-theme-foreground));
}
.detections-table thead tr th {
  vertical-align: bottom;
  padding: 4px;
  text-align: start;
  border-bottom: 2px solid rgb(var(--v-theme-neutral));
}
.detections-table thead tr th.text-end {
  text-align: end;
}
.detections-table tbody tr td {
  vertical-align: top;
  padding: 4px;
  border-top: 1px solid rgb(var(--v-theme-neutral-light));
}
.detections-table td.no-wrap {
  white-space: nowrap;
}
.detections-table td.msg {
  word-break: break-word;
}
.detections-table .col-check {
  width: 28px;
}
/* in line with the expand button beside it */
.detections-table td.col-check input {
  margin-top: 6px;
}
.detections-table th.resizable {
  position: relative;
}
.detections-table .col-expand {
  width: 36px;
}
.detail-cell {
  background-color: color-mix(in srgb, rgb(var(--v-theme-foreground)) 4%, transparent);
}
.detail-list {
  display: grid;
  grid-template-columns: max-content 1fr;
  gap: 2px 12px;
  margin: 4px 0 8px;
}
.detail-list dt {
  font-weight: 600;
}
.detail-list dd {
  margin: 0;
  word-break: break-word;
}
.rule-definition {
  margin: 0;
  white-space: pre-wrap;
  word-break: break-word;
  font-size: inherit;
}
.history-list {
  margin: 4px 0 8px;
  padding-left: 1.2rem;
}
.detection-sessions {
  margin: 0.5rem 0;
  max-width: 100%;
}
.severity-count {
  background: none;
  border: none;
  padding: 0;
  cursor: pointer;
}
.detections-search {
  /* the same 48px band as <arkime-search> on the other pages */
  min-height: 48px;
  position: relative;
  z-index: 5;
  background-color: rgb(var(--v-theme-secondary-lightest));
  box-shadow: 0 0 16px -2px black;
}
.search-row .search-text {
  min-width: 0;
}
.search-row :deep(.v-btn) {
  height: 32px;
}
/* compact button groups have a fixed 36px height, taller than the row */
.view-toggle.v-btn-group {
  height: auto !important;
}
.detections-message {
  position: fixed;
  bottom: 8px;
  left: 50%;
  transform: translateX(-50%);
  z-index: 1000;
  max-width: 90vw;
}
.comment-input {
  width: 220px;
  height: 32px;
}
.comment-input input {
  height: 100%;
}
</style>
