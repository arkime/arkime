<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <v-menu
    :location="iconOnly ? 'bottom end' : 'bottom start'"
    :eager="eager">
    <template #activator="{ props: activatorProps }">
      <v-btn
        v-bind="activatorProps"
        :aria-label="iconOnly ? label : undefined"
        size="small"
        :active="isActive"
        :variant="isActive ? 'flat' : 'text'"
        :style="isActive ? activePillStyle : null"
        append-icon="mdi-menu-down"
        :class="['arkime-nav-btn', { 'arkime-nav-btn-icon': iconOnly }]">
        <v-icon
          v-if="icon"
          :start="!iconOnly"
          :icon="icon" />
        <template v-if="!iconOnly">
          {{ label }}
        </template>
      </v-btn>
    </template>
    <v-list
      density="compact"
      class="arkime-nav-menu-list">
      <v-list-item
        v-for="item in items"
        :key="item.name"
        :active="item.isActive"
        :prepend-icon="item.icon"
        :to="{ path: item.link, query: item.query, name: item.name }">
        {{ item.title }}
      </v-list-item>
      <!-- optional second, labeled section (e.g. the Admin pages in System) -->
      <template v-if="moreItems.length">
        <v-divider
          v-if="items.length"
          class="my-1" />
        <v-list-subheader>{{ moreLabel }}</v-list-subheader>
        <v-list-item
          v-for="item in moreItems"
          :key="item.name"
          :active="item.isActive"
          :prepend-icon="item.icon"
          :to="{ path: item.link, query: item.query, name: item.name }">
          {{ item.title }}
        </v-list-item>
      </template>
      <!-- extra entries after the items, e.g. the language picker -->
      <slot />
    </v-list>
  </v-menu>
</template>

<script>
// A navbar dropdown (the System and user menus). Items come from the app's
// Navbar already gated by permission and flagged active, so this stays
// presentational; the button looks active when one of its pages is open.
// An item may carry an icon: give every row of a menu one, or none, so the
// text lines up.
export default {
  name: 'NavMenu',
  props: {
    items: {
      type: Array,
      default: () => []
    },
    // the button text, or just its aria-label with iconOnly
    label: {
      type: String,
      required: true
    },
    icon: {
      type: String,
      default: ''
    },
    moreItems: {
      type: Array,
      default: () => []
    },
    moreLabel: {
      type: String,
      default: ''
    },
    // show only the icon
    iconOnly: {
      type: Boolean,
      default: false
    },
    // render the menu's content before it is first opened, so components
    // in the slot that do setup work (the language picker) run on load
    eager: {
      type: Boolean,
      default: false
    },
    // same pill treatment the top-level nav buttons use when active
    activePillStyle: {
      type: Object,
      default: () => ({})
    }
  },
  computed: {
    isActive: function () {
      return this.items.some(item => item.isActive) ||
        this.moreItems.some(item => item.isActive);
    }
  }
};
</script>

<style scoped>
/* an icon-only dropdown sits among the right-side icons, so it gets less
   padding than the page links on the left (which use 12px) */
.v-btn.arkime-nav-btn-icon {
  padding: 0 6px !important;
}
/* the same gap after an icon or the language flag, so every row's text
   starts in one column (Vuetify leaves 32px after an icon, less after
   other content) */
.arkime-nav-menu-list :deep(.v-list-item__spacer) {
  width: 12px !important;
}
/* a section heading (Admin) starts where the rows' text does, a size up
   and bold so it reads as a heading; it keeps Vuetify's muted color so
   it doesn't look clickable */
.arkime-nav-menu-list :deep(.v-list-subheader) {
  padding-inline-start: 8px !important;
  min-height: 28px;
  font-size: 0.875rem;
  font-weight: bold;
}
/* keep the menu caret snug against the label/icon */
.arkime-nav-btn :deep(.v-btn__append) {
  margin-inline-start: 2px;
}
</style>
