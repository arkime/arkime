<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <div>
    <div class="d-flex align-center ga-1">
      <!-- the url input -->
      <div class="flex-grow-1">
        <slot />
      </div>
      <!-- users reach the cluster url from their browser, so that is what tests it -->
      <v-btn
        v-if="open"
        variant="outlined"
        color="primary"
        target="_blank"
        rel="noopener noreferrer"
        :href="validUrl(url) ? `${url}/sessions` : undefined"
        :disabled="!validUrl(url)"
        :title="$t('parliament.clusterUrlTestTip')">
        <v-icon
          icon="mdi-open-in-new"
          class="me-1" />
        {{ $t('common.test') }}
      </v-btn>
      <!-- parliament reaches the local url from its server, so the server tests it -->
      <v-btn
        v-else
        variant="outlined"
        color="primary"
        :loading="testing"
        :disabled="!validUrl(localUrl || url)"
        :title="$t('parliament.clusterLocalUrlTestTip')"
        @click="test">
        <v-icon
          icon="mdi-connection"
          class="me-1" />
        {{ $t('common.test') }}
      </v-btn>
    </div>
    <div
      role="status"
      class="text-body-2 cluster-url-test-result"
      :class="success ? 'text-success' : 'text-error'">
      <template v-if="result">
        <v-icon
          size="small"
          :icon="success ? 'mdi-check-circle' : 'mdi-alert-circle'" />
        {{ result }}
      </template>
    </div>
  </div>
</template>

<script setup>
import { ref, watch } from 'vue';
import { useI18n } from 'vue-i18n';

import { resolveMessage } from '@common/resolveI18nMessage';
import ParliamentService from './parliament.service.js';

const props = defineProps({
  url: { type: String, default: '' },
  localUrl: { type: String, default: '' },
  type: { type: String, default: undefined },
  open: { type: Boolean, default: false } // open the url in a tab instead of testing it from the server
});

const { t } = useI18n();

const testing = ref(false);
const success = ref(false);
const result = ref('');
let testId = 0; // only the newest test's answer is shown

// the same urls the server accepts
function validUrl (url) {
  return !!url && (url.startsWith('http') || url.startsWith('/')) && !url.startsWith('//');
}

async function test () {
  const id = ++testId;
  testing.value = true;
  result.value = '';

  let ok = false;
  let message;
  try {
    message = resolveMessage(await ParliamentService.testCluster({ url: props.url, localUrl: props.localUrl, type: props.type }), t);
    ok = true;
  } catch (err) {
    message = resolveMessage(err, t);
  }

  if (id !== testId) { return; }
  testing.value = false;
  success.value = ok;
  result.value = message;
}

// a result is only for the urls that were tested
watch(() => [props.url, props.localUrl, props.type], () => {
  testId++;
  testing.value = false;
  result.value = '';
});
</script>

<style scoped>
.cluster-url-test-result {
  overflow-wrap: anywhere;
}
</style>
