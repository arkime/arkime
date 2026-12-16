<!--
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <v-card
    variant="tonal"
    class="hunt-guide mt-2 mb-1 ms-2 me-2">
    <div class="d-flex align-start">
      <div class="flex-grow-1">
        <div class="font-weight-bold mb-1">
          {{ $t('hunts.guide.title') }}
        </div>
        <div class="hunt-guide-grid">
          <!-- search once -->
          <a
            href="javascript:void(0)"
            class="hunt-guide-item"
            :class="{ active: activeTab === 'hunts' }"
            @click="$emit('set-tab', 'hunts')">
            <v-icon
              :icon="KIND_ICONS.hunt"
              class="me-2" />
            <span>
              <strong>{{ $t('hunts.tabSearchOnce') }}</strong>
              <br>
              {{ $t('hunts.guide.once') }}
            </span>
          </a>
          <!-- keep watching -->
          <a
            href="javascript:void(0)"
            class="hunt-guide-item"
            :class="{ active: activeTab === 'queries' }"
            @click="$emit('set-tab', 'queries')">
            <v-icon
              :icon="KIND_ICONS.watch"
              class="me-2" />
            <span>
              <strong>{{ $t('hunts.tabKeepWatching') }}</strong>
              <br>
              {{ $t('hunts.guide.watch') }}
            </span>
          </a>
        </div>
        <!-- detections are where matches go, not a third kind of search -->
        <div
          v-if="showDetections"
          class="text-muted mt-1 ms-2">
          <v-icon
            :icon="KIND_ICONS.detection"
            size="small"
            class="me-1" />
          <i18n-t
            keypath="hunts.guide.detections"
            tag="span"
            scope="global">
            <template #link>
              <router-link to="/detections">
                {{ $t('detections.title') }}
              </router-link>
            </template>
          </i18n-t>
        </div>
      </div>
      <v-btn
        variant="text"
        size="small"
        density="comfortable"
        icon
        :aria-label="$t('hunts.guide.dismiss')"
        :title="$t('hunts.guide.dismiss')"
        @click="$emit('dismiss')">
        <v-icon icon="mdi-close" />
      </v-btn>
    </div>
  </v-card>
</template>

<script setup>
/* global DISABLE_DETECTIONS_UI */
import { computed } from 'vue';
import { useStore } from 'vuex';
import { KIND_ICONS } from './kinds.js';

defineProps({
  activeTab: { type: String, default: 'hunts' }
});
defineEmits(['set-tab', 'dismiss']);

const store = useStore();

// detections are hidden when the UI is off, or the user hid them
const showDetections = computed(() => !DISABLE_DETECTIONS_UI && !store.state.user?.hideDetections);
</script>

<style scoped>
.hunt-guide {
  padding: 0.5rem 0.75rem;
}
.hunt-guide-grid {
  display: grid;
  grid-template-columns: repeat(auto-fit, minmax(220px, 1fr));
  gap: 0.5rem;
}
.hunt-guide-item {
  display: flex;
  align-items: flex-start;
  padding: 0.4rem 0.5rem;
  border-radius: 4px;
  border: 1px solid transparent;
  color: inherit;
  text-decoration: none;
}
.hunt-guide-item:hover {
  border-color: rgb(var(--v-theme-neutral-light));
}
.hunt-guide-item.active {
  border-color: rgb(var(--v-theme-primary));
}
</style>
