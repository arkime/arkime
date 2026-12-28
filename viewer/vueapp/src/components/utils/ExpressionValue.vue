<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <span class="expression-value">
    <v-menu
      location="bottom start"
      :max-width="700">
      <template #activator="{ props: activatorProps }">
        <a
          v-bind="activatorProps"
          :title="display">{{ display }}<v-icon icon="mdi-menu-down" /></a>
      </template>
      <v-list density="compact">
        <v-list-item
          v-for="item of items"
          :key="item.label"
          @click="add(item)">
          <strong>{{ $t(item.label) }}</strong>
          {{ display }}
          <v-tooltip
            activator="parent"
            location="end">
            {{ `${item.andor} ${buildExpression(field, value, item.op)}` }}
          </v-tooltip>
        </v-list-item>
      </v-list>
    </v-menu>
  </span>
</template>

<script setup>
// A table value that opens a menu to and/or it into the page's search expression,
// v-model is that expression, add fires after it changes so the page can search
// (the session pages have their own, SessionField, for the store's expression)
import { computed } from 'vue';
import { buildExpression } from '@common/vueFilters.js';

const expression = defineModel({ type: String, default: '' });

const props = defineProps({
  field: { type: String, required: true }, // the search expression field, like api
  value: { type: [String, Number], required: true }, // the value the expression matches
  label: { type: [String, Number], default: undefined } // what the table shows, the value when unset
});

const display = computed(() => props.label ?? props.value);

const emit = defineEmits(['add']);

function add (item) {
  const current = (expression.value ?? '').trim();
  const clause = buildExpression(props.field, props.value, item.op);
  expression.value = current ? `${current} ${item.andor} ${clause}` : clause;
  emit('add');
}

const items = [
  { label: 'sessions.field.and', op: '==', andor: '&&' },
  { label: 'sessions.field.andNot', op: '!=', andor: '&&' },
  { label: 'sessions.field.or', op: '==', andor: '||' },
  { label: 'sessions.field.orNot', op: '!=', andor: '||' }
];
</script>

<style scoped>
.expression-value {
  display: inline-block;
  max-width: 100%;
  overflow: hidden;
  text-overflow: ellipsis;
  white-space: nowrap;
  vertical-align: top;
  padding: 0 1px;
  border-radius: 3px;
  border: 1px solid transparent;
  line-height: 1.3;
}
.expression-value a {
  color: rgb(var(--v-theme-foreground-accent));
  text-decoration: none;
  cursor: pointer;
}
.expression-value a .v-icon {
  opacity: 0;
  visibility: hidden;
  font-size: 16px;
  margin: 0;
}
.expression-value:hover {
  background-color: rgb(var(--v-theme-white));
  border-color: rgb(var(--v-theme-neutral-light));
}
.expression-value:hover a {
  color: rgb(var(--v-theme-black));
}
.expression-value:hover .v-icon {
  opacity: 1;
  visibility: visible;
}
</style>
