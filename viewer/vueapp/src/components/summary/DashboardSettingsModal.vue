<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0

Dashboard settings: what belongs to the dashboard as a whole rather than to
one widget: its filter and its annotations (drawn on every timeline and area
widget). The form is a copy of the settings while the dialog is open, applied
on Apply, so a half-typed filter never reloads the page.
-->
<template>
  <v-dialog
    :model-value="show"
    max-width="640"
    @update:model-value="(val) => { if (!val) $emit('close'); }">
    <v-card density="compact">
      <v-card-title>
        {{ $t('sessions.summary.dashboardSettings') }}
      </v-card-title>
      <v-card-text>
        <!-- the dashboard's own filter: ANDed with the search for every widget -->
        <div class="arkime-input-group arkime-input-group--fluid mb-1">
          <span class="arkime-input-label">
            {{ $t('sessions.summary.dashboardFilter') }}
          </span>
          <input
            v-model="form.expression"
            type="text"
            class="arkime-input-control"
            spellcheck="false"
            placeholder="protocols == tls"
            @keyup.enter="apply">
        </div>
        <div class="text-caption text-medium-emphasis mb-3">
          {{ $t('sessions.summary.dashboardFilterTip') }}
        </div>

        <!-- notes and searches drawn on every timeline and area widget -->
        <AnnotationsEditor
          v-model="form.annotations"
          :default-time="defaultTime"
          :tip="$t('sessions.summary.dashboardAnnotationsTip')"
          :colors="DASHBOARD_COLORS" />

        <v-alert
          v-if="error"
          type="error"
          variant="tonal"
          density="compact">
          {{ error }}
        </v-alert>
      </v-card-text>
      <v-card-actions>
        <div class="w-100 d-flex justify-space-between">
          <v-btn
            color="error"
            variant="flat"
            size="large"
            @click="$emit('close')">
            <v-icon
              icon="mdi-close"
              class="me-1" />
            {{ $t('common.cancel') }}
          </v-btn>
          <v-btn
            color="success"
            variant="flat"
            size="large"
            @click="apply">
            <v-icon
              icon="mdi-check"
              class="me-1" />
            {{ $t('common.apply') }}
          </v-btn>
        </div>
      </v-card-actions>
    </v-card>
  </v-dialog>
</template>

<script setup>
import { ref, computed, watch } from 'vue';
import { useStore } from 'vuex';
import { useI18n } from 'vue-i18n';
import AnnotationsEditor from './widgets/AnnotationsEditor.vue';
import { ANNOTATION_COLORS, annotationsFromRows, annotationRows } from './widgets/timelineAnnotations';
import { noteTimeText, parseNoteTime } from './widgets/annotationTime';

const store = useStore();
const { t } = useI18n();

const props = defineProps({
  show: { type: Boolean, default: false },
  // the dashboard's current settings
  expression: { type: String, default: '' },
  annotations: { type: Array, default: () => [] }
});

const emit = defineEmits(['close', 'apply']);

// a new dashboard annotation takes the palette from its end, so it rarely
// shares a color with a widget's own (which take it from the start)
const DASHBOARD_COLORS = [...ANNOTATION_COLORS].reverse();

// a note's time is typed in the user's timezone; a new one starts at the search's start
const timezoneSetting = computed(() => store.state.user?.settings?.timezone || 'local');
const defaultTime = computed(() => noteTimeText(Number(store.state.time?.startTime), timezoneSetting.value));

const form = ref({ expression: '', annotations: [] });
const error = ref('');

// start from the current settings each time the dialog opens
watch(() => props.show, (isOpen) => {
  if (!isOpen) { return; }
  error.value = '';
  form.value = {
    expression: props.expression || '',
    annotations: annotationRows(props.annotations, (sec) => noteTimeText(sec, timezoneSetting.value))
  };
}, { immediate: true });

const apply = () => {
  const annotated = annotationsFromRows(form.value.annotations, (text) => parseNoteTime(text, timezoneSetting.value));
  if (annotated.error) {
    error.value = t(annotated.error, annotated.params);
    return;
  }
  emit('apply', { expression: (form.value.expression || '').trim(), annotations: annotated.annotations });
  emit('close');
};
</script>
