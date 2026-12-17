<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <div class="arkime-info container">
    <div class="center-area">
      <img :src="watching">

      <div class="well">
        <h1 class="text-theme-accent">
          404
        </h1>
        <h4>{{ $t('common.nothingToSeeHere') }}</h4>
      </div>

      <br>

      <i18n-t
        keypath="utils.notFoundSessions"
        tag="div"
        class="margined-bottom"
        scope="global">
        <template #link>
          <a
            href="sessions"
            class="no-decoration">{{ $t('utils.notFoundSessionsLink') }}</a>
        </template>
      </i18n-t>

      <i18n-t
        keypath="utils.notFoundHelp"
        tag="div"
        scope="global">
        <template #link>
          <a
            href="help"
            class="no-decoration">{{ $t('utils.notFoundHelpLink') }}</a>
        </template>
      </i18n-t>
    </div>
  </div>
</template>

<script>
export default {
  name: 'Arkime404',
  data () {
    return {
      watching: 'assets/watching.gif'
    };
  }
};
</script>
