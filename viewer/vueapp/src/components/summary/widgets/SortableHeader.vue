<!--
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

A table widget's column header a click (or Enter or Space) sorts by: an arrow
shows the column the table is sorted by and which way.
-->
<template>
  <th
    class="sortable-header"
    :class="{ 'sortable-header--active': !!order }"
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
      class="sortable-header__icon" />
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
.sortable-header {
  cursor: pointer;
  user-select: none;
}
.sortable-header__icon {
  margin-left: 2px;
  visibility: hidden;
  opacity: 0.5;
}
.sortable-header:hover .sortable-header__icon,
.sortable-header:focus-visible .sortable-header__icon {
  visibility: visible;
}
.sortable-header--active .sortable-header__icon {
  visibility: visible;
  opacity: 1;
}
</style>
