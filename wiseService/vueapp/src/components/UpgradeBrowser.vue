<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <div class="whole-page-info container">
    <div class="center-area">
      <img
        src="/assets/watching.gif"
        alt="hoot">

      <div class="well well-lg">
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
  name: 'WiseUpgradeBrowser'
};
</script>
