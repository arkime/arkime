<!--
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <div>
    <dl class="detail-list">
      <template v-if="!ruleOnly && d.arkime?.severity_original">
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
      <template v-if="!ruleOnly">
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
      </template>
    </dl>

    <template v-if="!ruleOnly && evidenceRows(d).length">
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

    <template v-if="!ruleOnly">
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
    </template>
  </div>
</template>

<script setup>
import { useI18n } from 'vue-i18n';

const { t } = useI18n();

defineProps({
  d: { type: Object, required: true },
  fmtTs: { type: Function, required: true },
  severityLabel: { type: Function, required: true },
  statusLabel: { type: Function, required: true },
  // only what every record of the rule shares, for By Rule
  ruleOnly: { type: Boolean, default: false }
});

function list (v) { return v === undefined || v === null ? [] : [].concat(v); }
function safeUrl (u) { return /^https?:\/\//i.test(u); }
function evidenceRows (d) {
  return Object.entries(d.arkime?.evidence || {}).map(([k, v]) => {
    let val = v;
    if (Array.isArray(v)) { val = v.join(', '); } else if (typeof v === 'boolean') { val = v ? t('common.yes') : t('common.no'); } else if (v && typeof v === 'object') { val = JSON.stringify(v); }
    return [k, String(val)];
  });
}
</script>

<style scoped>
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
</style>
