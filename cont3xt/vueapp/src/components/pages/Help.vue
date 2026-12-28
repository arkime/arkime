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
.cont3xt-help dl.dl-horizontal dt {
  width: 130px;
}
.cont3xt-help dl.dl-horizontal dd {
  margin-left: 140px;
}
</style>
