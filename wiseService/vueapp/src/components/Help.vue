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

/* make pre readable for dark and light themes */
.help-content pre {
  color: #333;
  word-break: break-all;
  word-wrap: break-word;
  background-color: #ccc;
  border: 1px solid #ddd;
  border-radius: 4px;
  padding-top: 16px;
}

/* help navigation -- fixed sidebar wrapping a Vuetify v-list */
.help-content .help-nav {
  width: 150px;
  border: 1px solid rgb(var(--v-theme-outline));
  border-radius: 0 8px 8px 0;
  position: fixed;
  top: 60px;
  height: calc(100vh - 70px);
  overflow-x: hidden;
  overflow-y: auto;
  white-space: nowrap;
  background-color: rgb(var(--v-theme-surface));
  box-shadow: 0 0 16px -2px black;
}

/* content offset for left nav */
.help-content .navbar-offset {
  padding-left: 150px;
  overflow-x: hidden;
}

.help-content .help-nav .v-list-item.nested {
  margin-left: 2em;
  font-size: 0.85em;
  min-height: 28px;
}
</style>
