<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <div class="arkime-info container">
    <div class="center-area">
      <img :src="watching">

      <div class="well">
        <h1>{{ $t('utils.upgradeBrowserTitle') }}</h1>
        <h4>{{ $t('utils.upgradeBrowserSubtitle') }}</h4>
      </div>

      <br>

      <div class="mb-2 mt-2">
        <a
          href="https://arkime.com/faq#what-browsers-are-supported"
          class="no-decoration">
          {{ $t('utils.upgradeBrowserSupported') }}
        </a>
      </div>
    </div>
  </div>
</template>

<script>
export default {
  name: 'ArkimeUpgradeBrowser',
  data () {
    return {
      watching: 'assets/watching.gif'
    };
  }
};
</script>
