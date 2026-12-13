<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<!-- The Help page's side nav. Each language's page passes the titles. -->
<template>
  <div class="help-nav">
    <template
      v-for="item in nav.filter(item => item.id !== 'detections' || !$constants.DISABLE_DETECTIONS_UI)"
      :key="item.id">
      <a
        :href="`help#${item.id}`"
        class="help-link">
        <v-icon :icon="item.icon" />&nbsp;
        {{ titles[item.id] }}
      </a>
      <a
        v-for="child in item.children"
        :key="child.id"
        :href="`help#${child.id}`"
        class="help-link nested">
        {{ titles[child.id] }}
      </a>
    </template>
  </div>
</template>

<script setup>
defineProps({
  // the text for each id below, in the page's language
  titles: { type: Object, required: true }
});

// The side nav, in page order. Every id must match a heading id in the
// language pages and have a title in their navTitles. The navbar's help
// button links to help#<page>, so each page's route name (arkime, sessions,
// ..., esadmin, viewconfig) needs a matching id too.
const nav = [
  { id: 'about', icon: 'mdi-help-circle' },
  { id: 'links', icon: 'mdi-link' },
  { id: 'credits', icon: 'mdi-license' },
  { id: 'navigation', icon: 'mdi-compass-outline' },
  {
    id: 'search',
    icon: 'mdi-magnify',
    children: [
      { id: 'searchControls' },
      { id: 'basic' },
      { id: 'timebounding' },
      { id: 'stringSearch' },
      { id: 'ipSearch' },
      { id: 'numericSearch' },
      { id: 'dateSearch' },
      { id: 'fieldExistsSearch' },
      { id: 'shortcutSearch' },
      { id: 'examples' }
    ]
  },
  {
    id: 'arkime',
    icon: 'mdi-view-dashboard',
    children: [
      { id: 'dashboards' },
      { id: 'widgets' },
      { id: 'dashboardVariables' }
    ]
  },
  {
    id: 'sessions',
    icon: 'mdi-swap-horizontal',
    children: [
      { id: 'views' },
      { id: 'actions' },
      { id: 'visualizations' },
      { id: 'sessionsTable' },
      { id: 'sessionDetail' },
      { id: 'valueMenu' }
    ]
  },
  { id: 'spiview', icon: 'mdi-eyedropper' },
  {
    id: 'spigraph',
    icon: 'mdi-chart-bar',
    children: [
      { id: 'spigraphTypes' },
      { id: 'spigraphSettings' },
      { id: 'savedGraphs' },
      { id: 'connections' }
    ]
  },
  { id: 'hunt', icon: 'mdi-eye' },
  { id: 'detections', icon: 'mdi-shield-alert-outline' },
  { id: 'featherprint', icon: 'mdi-fingerprint' },
  { id: 'files', icon: 'mdi-file-multiple-outline' },
  { id: 'stats', icon: 'mdi-chart-line' },
  { id: 'history', icon: 'mdi-history' },
  { id: 'upload', icon: 'mdi-tray-arrow-up' },
  { id: 'settings', icon: 'mdi-cog' },
  {
    id: 'admin',
    icon: 'mdi-shield-crown-outline',
    children: [
      { id: 'users' },
      { id: 'roles' },
      { id: 'banner' },
      { id: 'esadmin' },
      { id: 'featherprintadmin' },
      { id: 'viewconfig' }
    ]
  },
  { id: 'hotkeys', icon: 'mdi-keyboard-outline' },
  { id: 'fields', icon: 'mdi-format-list-bulleted' }
];
</script>
