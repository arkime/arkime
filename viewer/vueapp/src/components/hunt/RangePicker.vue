<!--
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0
-->
<!--
  The time picker for a create box (a hunt or a watch). It looks like the
  search bar's time button, but keeps its value in v-model instead of the
  route and store, so editing a box doesn't change the search on other pages.
  start-only is for a watch, which has a start and keeps going.
  modelValue: { range, startTime, stopTime }, range is hours as a string,
  '-1' for all, 'now' (start-only) or 'custom'; times are seconds.
-->
<template>
  <v-btn
    variant="outlined"
    size="small"
    class="range-picker-btn"
    :class="{ 'text-error': !!error }">
    <v-icon
      :icon="error ? 'mdi-alert' : 'mdi-clock-outline'"
      class="me-1" />
    {{ label }}
    <v-icon
      icon="mdi-menu-down"
      class="ms-1" />
    <v-menu
      activator="parent"
      location="bottom start"
      v-model="menuOpen"
      :close-on-content-click="false">
      <v-card class="range-picker-popover pa-3">
        <div class="d-flex flex-wrap ga-1">
          <v-chip
            v-for="p in presets"
            :key="p.value"
            size="small"
            :variant="modelValue.range === p.value ? 'flat' : 'tonal'"
            :color="modelValue.range === p.value ? 'primary' : undefined"
            @click="pick(p.value)">
            {{ p.chip }}
          </v-chip>
        </div>
        <v-divider class="my-3" />
        <div class="d-flex flex-wrap ga-3">
          <div class="arkime-input-group">
            <span class="arkime-input-label">
              {{ startOnly ? $t('hunts.startFrom') : $t('search.startTime') }}
            </span>
            <input
              type="text"
              class="arkime-input-control"
              placeholder="YYYY/MM/DD HH:mm:ss"
              :value="typed.start"
              @input="typeTime('start', $event.target.value)">
          </div>
          <div
            v-if="!startOnly"
            class="arkime-input-group">
            <span class="arkime-input-label">
              {{ $t('search.stopTime') }}
            </span>
            <input
              type="text"
              class="arkime-input-control"
              placeholder="YYYY/MM/DD HH:mm:ss"
              :value="typed.stop"
              @input="typeTime('stop', $event.target.value)">
          </div>
        </div>
        <div
          v-if="error"
          class="text-error mt-2">
          <v-icon
            icon="mdi-alert"
            class="me-1" />
          {{ error }}
        </div>
      </v-card>
    </v-menu>
  </v-btn>
</template>

<script setup>
import { computed, ref, watch } from 'vue';
import { useStore } from 'vuex';
import { useI18n } from 'vue-i18n';
import moment from 'moment-timezone';
import { rangeTimes } from './range.js';

const FORMAT = 'YYYY/MM/DD HH:mm:ss';
const PARSE = [FORMAT, 'YYYY/MM/DD HH:mm', 'YYYY/MM/DD', 'YYYY-MM-DD HH:mm:ss', 'YYYY-MM-DD HH:mm', 'YYYY-MM-DD', moment.ISO_8601];

const RANGES = [
  { value: '0.25', unit: 'minute', count: 15 },
  { value: '1', unit: 'hour', count: 1 },
  { value: '6', unit: 'hour', count: 6 },
  { value: '24', unit: 'hour', count: 24 },
  { value: '72', unit: 'hour', count: 72 },
  { value: '168', unit: 'week', count: 1 },
  { value: '336', unit: 'week', count: 2 },
  { value: '720', unit: 'month', count: 1 }
];

const props = defineProps({
  modelValue: { type: Object, required: true },
  startOnly: { type: Boolean, default: false }
});
const emit = defineEmits(['update:modelValue']);

const store = useStore();
const { t } = useI18n();

const menuOpen = ref(false);
const typed = ref({ start: '', stop: '' });
const error = ref('');

const timezone = computed(() => store.state.user?.settings?.timezone || 'local');
const limit = computed(() => store.state.user?.timeLimit);

// "Last 6 hours" or "6 hours ago", the unit capitalized for the search.last* keys
const lastLabel = (unit, count) => t(`search.last${unit.charAt(0).toUpperCase() + unit.slice(1)}s`, count);
const startingLabel = (unit, count) => t('hunts.startingAt', { when: t(`common.${unit}AgoCount`, count) });

const presets = computed(() => {
  const list = RANGES
    .filter(r => !limit.value || limit.value >= parseFloat(r.value))
    .filter(r => !props.startOnly || r.unit !== 'minute')
    .map(r => ({
      value: r.value,
      chip: props.startOnly
        ? t(`common.${r.unit}AgoCount`, r.count) // "6 hours ago"
        : t(`common.${r.unit}Count`, r.count), // "6 hours"
      label: props.startOnly ? startingLabel(r.unit, r.count) : lastLabel(r.unit, r.count)
    }));
  if (props.startOnly) {
    list.unshift({ value: 'now', chip: t('common.now'), label: t('hunts.startingNow') });
  }
  if (!limit.value) {
    list.push({
      value: '-1',
      chip: props.startOnly ? t('hunts.startOldestChip') : t('common.allCareful'),
      label: props.startOnly ? t('hunts.startingOldest') : t('common.allCareful')
    });
  }
  return list;
});

// "Last 48 hours" or "Starting 48 hours ago", in the largest whole unit
function rollingLabel (hours) {
  const units = [['year', 8760], ['month', 720], ['week', 168], ['day', 24], ['hour', 1]];
  let [unit, count] = ['minute', Math.round(hours * 60)];
  for (const [u, h] of units) {
    if (hours >= h && Number.isInteger(hours / h)) { [unit, count] = [u, hours / h]; break; }
  }
  return props.startOnly ? startingLabel(unit, count) : lastLabel(unit, count);
}

function zone () {
  return timezone.value === 'gmt' ? 'UTC' : Intl.DateTimeFormat().resolvedOptions().timeZone;
}

function format (seconds) {
  if (seconds === undefined) { return ''; }
  return moment.tz(seconds * 1000, zone()).format(FORMAT);
}

const label = computed(() => {
  const preset = presets.value.find(p => p.value === props.modelValue.range);
  if (preset) { return preset.label; }
  // a rolling range from another page that isn't a chip here, like 48 hours or a year
  const hours = parseFloat(props.modelValue.range);
  if (!isNaN(hours) && hours > 0) { return rollingLabel(hours); }
  // a range from the very start, like repeating a hunt over all sessions, isn't from 1970
  const start = props.modelValue.startTime === 0 ? t('common.all') : format(props.modelValue.startTime);
  if (props.startOnly) { return t('hunts.startingAt', { when: start }); }
  return `${start} – ${format(props.modelValue.stopTime)}`;
});

watch(menuOpen, (isOpen) => {
  if (!isOpen) { return; }
  // show what the range means right now, ready to adjust
  const { startTime, stopTime } = rangeTimes(props.modelValue);
  typed.value = { start: format(startTime), stop: format(stopTime) };
  error.value = '';
});

function pick (range) {
  emit('update:modelValue', { range, ...rangeTimes({ range }) });
  menuOpen.value = false;
}

function typeTime (which, text) {
  typed.value[which] = text;
  const parsed = moment.tz(text.trim(), PARSE, true, zone());
  if (!parsed.isValid()) { return; } // wait until it's a whole time

  // a watch starts at or before now, it only looks at sessions as they arrive
  if (props.startOnly && which === 'start' && parsed.unix() > Date.now() / 1000) {
    error.value = t('hunts.startInFuture');
    return;
  }

  const current = rangeTimes(props.modelValue);
  const next = {
    range: 'custom',
    startTime: which === 'start' ? parsed.unix() : current.startTime,
    stopTime: props.startOnly ? undefined : (which === 'stop' ? parsed.unix() : current.stopTime)
  };
  if (!props.startOnly && next.stopTime <= next.startTime) {
    error.value = t('hunts.stopBeforeStart');
    return;
  }
  if (limit.value && !props.startOnly && (next.stopTime - next.startTime) / 3600 > limit.value) {
    error.value = t('hunts.overTimeLimit', { count: limit.value });
    return;
  }
  error.value = '';
  emit('update:modelValue', next);
}
</script>

<style scoped>
.range-picker-btn {
  height: 32px;
  text-transform: none;
  letter-spacing: normal;
}
</style>

<style>
.range-picker-popover {
  max-width: min(560px, 95vw);
}
</style>
