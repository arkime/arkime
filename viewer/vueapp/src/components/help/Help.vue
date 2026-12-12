<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<!--
The Help page is one Vue file per language, Help.<language>.vue. What they
share is in helpPage.js, HelpNav.vue and HelpFields.vue.
-->
<template>
  <HelpPage :pages="pages" />
</template>

<script setup>
import HelpPage from '@common/HelpPage.vue';

const pages = import.meta.glob('./Help.*.vue');
</script>

<!-- not scoped: the styles are for the language pages this loads -->
<style>
/* an #anchor stops below the fixed navbar */
.help-content [id] {
  scroll-margin-top: 50px;
}

/* make pre readable for dark and light themes */
.help-content pre {
  color: #333;
  white-space: pre-wrap;
  word-break: break-all;
  word-wrap: break-word;
  background-color: #ccc;
  border: 1px solid #ddd;
  border-radius: 4px;
  padding: 8px 12px;
}

/* help navigation */
.help-content .help-nav {
  display: flex;
  flex-direction: column;
  width: 150px;
  border: 1px solid rgb(var(--v-theme-neutral));
  border-radius: 0 8px 8px 0;
  position: fixed;
  top: 40px;
  height: calc(100vh - 50px);
  overflow-x: hidden;
  overflow-y: auto;
  white-space: nowrap;
  box-shadow: 0 0 16px -2px black;
}

.help-content .help-nav .help-link {
  display: block;
  width: 100%;
  padding: 5px 8px;
  color: rgb(var(--v-theme-foreground));
  text-decoration: none;
}
.help-content .help-nav .help-link:hover {
  background-color: rgb(var(--v-theme-neutral-light));
}
.help-content .help-nav .help-link.nested {
  margin-left: 2.4em;
  font-size: 0.85em;
  padding: 2px 5px;
}

/* indentation, one step per level: section titles (h3) flush left, the
   section's content and subsection titles (h6) one step in, and a
   subsection's content one more step in, under the h6's text. Every
   subsection lives in a wrapper div that is a child of .help-body */
.help-content .help-body {
  --help-indent: 24px;
}
.help-content .help-body > :not(h3):not(hr) {
  margin-left: var(--help-indent);
}
.help-content .help-body > div > h6 ~ :not(h6) {
  margin-left: var(--help-indent);
}
/* keep list bullets inside the content edge instead of hanging left of it,
   and give lists and code the same space below them as paragraphs */
.help-content .help-body ul,
.help-content .help-body ol {
  padding-left: 1.25rem;
  margin-bottom: 1rem;
}
.help-content .help-body li > ul,
.help-content .help-body li > ol {
  margin-bottom: 0;
}
.help-content .help-body pre {
  margin-bottom: 1rem;
}
/* the same space above every subsection title, whatever ends the one
   before it (margins collapse, so this is the gap, not added to it) */
.help-content .help-body h6 {
  margin-top: 1.5rem;
}

/* description lists: a two column grid instead of the global floated,
   right aligned dl-horizontal, so terms line up on the left and the term
   column is only as wide as each list's longest term */
.help-content dl.dl-horizontal {
  display: grid;
  grid-template-columns: fit-content(280px) 1fr;
  column-gap: 16px;
  row-gap: 4px;
  margin-bottom: 1rem;
}
.help-content dl.dl-horizontal dt {
  float: none;
  width: auto;
  text-align: left;
  white-space: normal;
  font-weight: 500;
}
.help-content dl.dl-horizontal dd {
  margin-left: 0;
}
/* lists with icons get an icon gutter so the icons form one column and
   the labels another, whether or not a term has an icon */
.help-content dl.dl-horizontal.has-icons dt {
  position: relative;
  padding-left: 32px;
}
.help-content dl.dl-horizontal.has-icons dt > .v-icon:first-child {
  position: absolute;
  left: 0;
  top: 0;
}

/* content offset for left nav */
.help-content .navbar-offset {
  padding-left: 160px;
  overflow-x: hidden;
}

.help-content .header-input {
  width: 70%;
}

/* the fields table fits the page before it scrolls: names wrap, a field
   expression breaks after a . or _, and the help column takes a quarter and
   breaks long tokens (RETR/STOR/DELE/...). Sideways scrolling is only for a
   window too narrow for even that, and with room for every column nothing
   wraps but the help */
.help-content .fields-table-scroll {
  overflow-x: auto;
  container-type: inline-size;
}
.help-content .fields-table .field-name {
  min-width: 12em;
}
.help-content .fields-table .field-exp {
  min-width: 10.5em;
}
.help-content .fields-table .field-help {
  width: 25%;
  min-width: 14em;
  overflow-wrap: anywhere;
}
@container (min-width: 1600px) {
  .help-content .fields-table .field-name,
  .help-content .fields-table .field-exp {
    white-space: nowrap;
  }
  /* a wbr breaks even where nothing wraps */
  .help-content .fields-table .field-exp wbr {
    display: none;
  }
  .help-content .fields-table .field-help {
    width: auto;
  }
}
</style>
