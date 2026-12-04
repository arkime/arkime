<!--
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

A table widget's column header a click (or Enter or Space) sorts by: an arrow
shows the column the table is sorted by and which way.
-->
<template>
  <th
    class="sortable-th"
    :class="{ 'sortable-th--active': !!order }"
    :aria-sort="order === 'asc' ? 'ascending' : order === 'desc' ? 'descending' : 'none'"
    :title="title"
    tabindex="0"
    @click="$emit('sort')"
    @keydown.enter.prevent="$emit('sort')"
    @keydown.space.prevent="$emit('sort')">
    <slot />
    <v-icon
      :icon="(order || firstOrder) === 'asc' ? 'mdi-arrow-up' : 'mdi-arrow-down'"
      size="x-small"
      class="sortable-th__icon" />
  </th>
</template>

<script setup>
defineProps({
  // 'asc' or 'desc' when the table is sorted by this column
  order: { type: String, default: null },
  // the way a first click sorts, which a hover shows
  firstOrder: { type: String, default: 'desc' },
  title: { type: String, default: '' }
});

defineEmits(['sort']);
</script>

<style scoped>
.sortable-th {
  cursor: pointer;
  user-select: none;
}
.sortable-th__icon {
  margin-left: 2px;
  visibility: hidden;
  opacity: 0.5;
}
.sortable-th:hover .sortable-th__icon,
.sortable-th:focus-visible .sortable-th__icon {
  visibility: visible;
}
.sortable-th--active .sortable-th__icon {
  visibility: visible;
  opacity: 1;
}
</style>
