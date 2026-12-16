<!--
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <div
    v-if="shown"
    class="raise-detection-settings">
    <v-checkbox
      :id="`${idPrefix}RaiseEnabled`"
      :model-value="!!modelValue?.enabled"
      :disabled="!canToggle"
      @update:model-value="update('enabled', $event)"
      :label="$t('detections.raise.enabled')"
      density="compact"
      hide-details
      color="primary" />
    <v-tooltip :activator="`#${idPrefix}RaiseEnabled`">
      {{ $t('detections.raise.enabledTip') }}
    </v-tooltip>
    <div
      v-if="modelValue?.enabled"
      class="text-muted ms-2">
      <v-icon
        :icon="KIND_ICONS.detection"
        size="small"
        class="me-1" />
      <i18n-t
        keypath="detections.raise.whereTheyGo"
        tag="span"
        scope="global">
        <template #link>
          <router-link
            to="/detections"
            target="_blank">
            {{ $t('detections.title') }}
          </router-link>
        </template>
      </i18n-t>
    </div>
    <v-row
      v-if="modelValue?.enabled"
      class="g-1 mt-1">
      <v-col
        cols="12"
        md="3">
        <div class="arkime-input-group arkime-input-group--fluid">
          <span class="arkime-input-label">{{ $t('detections.raise.name') }}</span>
          <input
            type="text"
            class="arkime-input-control"
            maxlength="256"
            :disabled="!editable"
            :value="modelValue.name ?? ''"
            :placeholder="namePlaceholder"
            @input="update('name', $event.target.value)">
        </div>
      </v-col>
      <v-col
        cols="12"
        md="3">
        <div class="arkime-input-group arkime-input-group--fluid">
          <span class="arkime-input-label">{{ $t('detections.severity') }}</span>
          <select
            class="arkime-input-control"
            :disabled="!editable"
            :value="modelValue.severity ?? 'medium'"
            @input="update('severity', $event.target.value)">
            <option
              v-for="s in SEVERITIES"
              :key="s"
              :value="s">
              {{ $t(`detections.severity${s[0].toUpperCase()}${s.slice(1)}`) }}
            </option>
          </select>
        </div>
      </v-col>
      <v-col
        cols="12"
        md="3">
        <div class="arkime-input-group arkime-input-group--fluid">
          <span class="arkime-input-label">{{ $t('detections.category') }}</span>
          <input
            type="text"
            class="arkime-input-control"
            maxlength="128"
            :disabled="!editable"
            :value="modelValue.category ?? ''"
            @input="update('category', $event.target.value)">
        </div>
      </v-col>
      <v-col
        cols="12"
        md="3">
        <div class="arkime-input-group arkime-input-group--fluid">
          <span class="arkime-input-label">{{ $t('detections.ruleset') }}</span>
          <input
            type="text"
            class="arkime-input-control"
            maxlength="64"
            :disabled="!editable"
            :value="modelValue.ruleset ?? ''"
            :placeholder="kind"
            @input="update('ruleset', $event.target.value)">
        </div>
      </v-col>
      <v-col cols="12">
        <div class="arkime-input-group arkime-input-group--fluid">
          <span class="arkime-input-label">{{ $t('detections.raise.message') }}</span>
          <input
            type="text"
            class="arkime-input-control"
            maxlength="1024"
            :disabled="!editable"
            :value="modelValue.message ?? ''"
            :placeholder="$t('detections.raise.messagePlaceholder')"
            @input="update('message', $event.target.value)">
        </div>
      </v-col>
      <v-col
        cols="12"
        md="4">
        <div class="arkime-input-group arkime-input-group--fluid">
          <span class="arkime-input-label">{{ $t('detections.reference') }}</span>
          <input
            type="text"
            class="arkime-input-control"
            maxlength="1024"
            :disabled="!editable"
            :value="modelValue.reference ?? ''"
            @input="update('reference', $event.target.value)">
        </div>
      </v-col>
      <v-col
        cols="12"
        md="4">
        <div class="arkime-input-group arkime-input-group--fluid">
          <span class="arkime-input-label">{{ $t('detections.vulnerabilities') }}</span>
          <input
            type="text"
            class="arkime-input-control"
            :disabled="!editable"
            :value="listText(modelValue.cve)"
            placeholder="CVE-2026-0001"
            @input="update('cve', $event.target.value)">
        </div>
      </v-col>
      <v-col
        cols="12"
        md="4">
        <div class="arkime-input-group arkime-input-group--fluid">
          <span class="arkime-input-label">{{ $t('detections.mitre') }}</span>
          <input
            type="text"
            class="arkime-input-control"
            :disabled="!editable"
            :value="listText(modelValue.mitre)"
            placeholder="T1190"
            @input="update('mitre', $event.target.value)">
        </div>
      </v-col>
      <v-col
        cols="12"
        md="6">
        <div class="arkime-input-group arkime-input-group--fluid">
          <span
            :id="`${idPrefix}RaiseScope`"
            class="arkime-input-label cursor-help">
            {{ $t('detections.scope') }}
            <v-tooltip :activator="`#${idPrefix}RaiseScope`">
              {{ $t('detections.raise.scopeTip') }}
            </v-tooltip>
          </span>
          <select
            class="arkime-input-control"
            :disabled="!editable"
            :value="modelValue.scope ?? 'session'"
            @input="update('scope', $event.target.value)">
            <option
              v-for="s in SCOPES"
              :key="s"
              :value="s">
              {{ $t(`detections.raise.scope-${s}`) }}
            </option>
          </select>
        </div>
      </v-col>
      <v-col
        v-if="(modelValue.scope ?? 'session') !== 'session'"
        cols="12"
        md="6">
        <div class="arkime-input-group arkime-input-group--fluid">
          <span class="arkime-input-label">{{ $t('detections.raise.window') }}</span>
          <input
            type="number"
            min="1"
            max="10080"
            class="arkime-input-control"
            :disabled="!editable"
            :value="modelValue.window ?? 60"
            @input="update('window', parseInt($event.target.value, 10) || undefined)">
        </div>
      </v-col>
      <v-col
        v-if="!allowed"
        cols="12">
        <em>{{ $t('detections.raise.noPermission') }}</em>
      </v-col>
    </v-row>
  </div>
</template>

<script setup>
import { ref, computed, onMounted } from 'vue';
import DetectionsService from './DetectionsService.js';
import { KIND_ICONS } from '../hunt/kinds.js';

const SEVERITIES = ['high', 'medium', 'low', 'info'];
const SCOPES = ['session', 'src', 'dst', 'pair'];

const props = defineProps({
  modelValue: { type: Object, default: undefined },
  kind: { type: String, default: 'hunt' }, // hunt or query, the default ruleset
  namePlaceholder: { type: String, default: '' },
  idPrefix: { type: String, default: 'new' },
  disabled: { type: Boolean, default: false }
});
const emit = defineEmits(['update:modelValue', 'supported']);

const supported = ref(false);
const allowed = ref(false);

// Someone who can't raise detections only sees settings that are already on, and can turn them off
const shown = computed(() => supported.value && (allowed.value || !!props.modelValue?.enabled));
const canToggle = computed(() => !props.disabled && (allowed.value || !!props.modelValue?.enabled));
const editable = computed(() => !props.disabled && allowed.value);

function listText (value) {
  return Array.isArray(value) ? value.join(', ') : (value ?? '');
}

function update (key, value) {
  const next = { ...(props.modelValue ?? {}) };
  if (value === '' || value === undefined || value === null) {
    delete next[key];
  } else {
    next[key] = value;
  }
  emit('update:modelValue', next);
}

onMounted(async () => {
  try {
    const info = await DetectionsService.getRaiseInfo();
    supported.value = !!info.supported;
    allowed.value = !!info.allowed;
  } catch {
    supported.value = false;
  }
  emit('supported', supported.value);
});
</script>
