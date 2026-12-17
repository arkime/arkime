<!--
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

The widget editor's annotations of a timeline or area widget: up to
MAX_ANNOTATIONS rows, each a note (a time and a label) or a search (an
expression whose matching sessions are marked), in a color. The rows are
the editor's own ({ kind, time (text), expression, label, color }); the
widget editor turns them into the widget's annotations on save.
-->
<template>
  <div class="annotations-editor mb-3">
    <div class="d-flex align-center mb-1">
      <span class="annotations-editor__title cursor-help">
        {{ $t('sessions.summary.widget.annotations') }}
        <v-tooltip
          activator="parent"
          max-width="400">
          {{ tip || $t('sessions.summary.widget.annotationsTip') }}
        </v-tooltip>
      </span>
      <v-btn
        variant="text"
        size="small"
        class="ms-2"
        :disabled="modelValue.length >= MAX_ANNOTATIONS"
        prepend-icon="mdi-plus"
        @click="add">
        {{ $t('sessions.summary.widget.annotationAdd') }}
      </v-btn>
    </div>
    <div
      v-for="(row, i) in modelValue"
      :key="i"
      class="annotations-editor__row">
      <v-select
        :model-value="row.kind"
        :items="kindItems"
        density="compact"
        variant="outlined"
        hide-details
        class="annotations-editor__kind"
        @update:model-value="(v) => set(i, { kind: v })" />
      <input
        v-if="row.kind === 'note'"
        :value="row.time"
        type="text"
        class="arkime-input-control annotations-editor__value"
        :placeholder="timePlaceholder"
        :aria-label="$t('sessions.summary.widget.annotationTime')"
        @input="(e) => set(i, { time: e.target.value })">
      <input
        v-else
        :value="row.expression"
        type="text"
        class="arkime-input-control annotations-editor__value"
        spellcheck="false"
        :placeholder="$t('sessions.summary.widget.annotationExpression')"
        :aria-label="$t('sessions.summary.widget.annotationExpression')"
        @input="(e) => set(i, { expression: e.target.value })">
      <input
        :value="row.label"
        type="text"
        class="arkime-input-control annotations-editor__label"
        maxlength="64"
        :placeholder="$t('sessions.summary.widget.annotationLabel')"
        :aria-label="$t('sessions.summary.widget.annotationLabel')"
        @input="(e) => set(i, { label: e.target.value })">
      <v-menu>
        <template #activator="{ props: menuProps }">
          <button
            v-bind="menuProps"
            type="button"
            class="annotations-editor__color"
            :style="{ background: row.color }"
            :aria-label="$t('sessions.summary.widget.annotationColor')" />
        </template>
        <div class="annotations-editor__colors">
          <button
            v-for="c in colors"
            :key="c"
            type="button"
            class="annotations-editor__color"
            :class="{ 'annotations-editor__color--on': c === row.color }"
            :style="{ background: c }"
            :aria-label="c"
            @click="set(i, { color: c })" />
        </div>
      </v-menu>
      <v-btn
        variant="text"
        size="small"
        icon
        :title="$t('common.remove')"
        @click="remove(i)">
        <v-icon icon="mdi-close" />
      </v-btn>
    </div>
  </div>
</template>

<script setup>
import { computed } from 'vue';
import { useI18n } from 'vue-i18n';
import { MAX_ANNOTATIONS, ANNOTATION_KINDS, ANNOTATION_COLORS } from './timelineAnnotations';

const { t } = useI18n();

const props = defineProps({
  // [{ kind, time (text), expression, label, color }]
  modelValue: { type: Array, required: true },
  // a new note starts at this time (text), the search's start, say
  defaultTime: { type: String, default: '' },
  // the title's tooltip, the widget editor's when ''
  tip: { type: String, default: '' },
  // the colors a row can take, a new row the first one no other row has
  colors: { type: Array, default: () => ANNOTATION_COLORS }
});
const emit = defineEmits(['update:modelValue']);

const kindItems = computed(() => ANNOTATION_KINDS.map(k => ({ title: t(`sessions.summary.widget.annotation-${k}`), value: k })));
const timePlaceholder = 'YYYY/MM/DD HH:mm:ss';

const set = (i, patch) => {
  emit('update:modelValue', props.modelValue.map((row, j) => (j === i ? { ...row, ...patch } : row)));
};
const remove = (i) => {
  emit('update:modelValue', props.modelValue.filter((row, j) => j !== i));
};
// a new row is a search, in the first color no other row has
const add = () => {
  if (props.modelValue.length >= MAX_ANNOTATIONS) { return; }
  const used = new Set(props.modelValue.map(r => r.color));
  const color = props.colors.find(c => !used.has(c)) || props.colors[0];
  emit('update:modelValue', [...props.modelValue, { kind: 'search', time: props.defaultTime, expression: '', label: '', color }]);
};
</script>

<style scoped>
.annotations-editor__title {
  font-size: 0.85rem;
  font-weight: 500;
}
.annotations-editor__row {
  display: flex;
  align-items: center;
  gap: 0.5rem;
  margin-bottom: 0.4rem;
}
.annotations-editor__kind {
  flex: 0 0 120px;
}
.annotations-editor__value {
  flex: 2 1 0;
  min-width: 0;
  height: 36px;
  border: 1px solid rgba(var(--v-border-color), var(--v-border-opacity));
  border-radius: 4px;
  padding: 0 0.5rem;
  background-color: rgb(var(--v-theme-input-bg));
}
.annotations-editor__label {
  flex: 1 1 0;
  min-width: 0;
  height: 36px;
  border: 1px solid rgba(var(--v-border-color), var(--v-border-opacity));
  border-radius: 4px;
  padding: 0 0.5rem;
  background-color: rgb(var(--v-theme-input-bg));
}
.annotations-editor__color {
  width: 22px;
  height: 22px;
  border-radius: 4px;
  border: 2px solid transparent;
  flex-shrink: 0;
  cursor: pointer;
}
.annotations-editor__color--on {
  border-color: rgb(var(--v-theme-foreground));
}
.annotations-editor__colors {
  display: flex;
  gap: 6px;
  padding: 8px;
  background: rgb(var(--v-theme-surface));
  border-radius: 4px;
}
</style>
