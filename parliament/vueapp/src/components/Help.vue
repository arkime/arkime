<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<!-- The Help page is one Vue file per language, in help/Help.<language>.vue -->
<template>
  <HelpPage :pages="pages" />
</template>

<script setup>
import HelpPage from '@common/HelpPage.vue';

const pages = import.meta.glob('./help/Help.*.vue');
</script>

<!-- not scoped: the styles are for the language pages this loads -->
<style>
/* an #anchor stops below the fixed navbar */
.help-content [id] {
  scroll-margin-top: 60px;
}

/* help navigation -- sticky sidebar wrapping a Vuetify v-list */
.help-content .help-nav-col {
  min-width: 150px;
}

.help-content .help-nav {
  border: 1px solid rgb(var(--v-theme-outline));
  border-radius: 4px;
  position: sticky;
  top: 70px;
  max-height: calc(100vh - 85px);
  overflow-x: hidden;
  overflow-y: auto;
  white-space: nowrap;
  box-shadow: 0 0 16px -2px black;
  background-color: rgb(var(--v-theme-surface));
}

.help-content .help-nav .v-list-item.nested {
  margin-left: 2em;
  font-size: 0.85em;
  min-height: 28px;
}
</style>
