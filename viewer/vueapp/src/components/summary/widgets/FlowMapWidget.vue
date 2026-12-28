<!--
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Field widget: a flow map. Two geo fields, a source and a destination
(country.src and country.dst, say), drawn as a curved line from country to
country for each of their busiest pairs, as wide as its sessions; a pair
inside one country is a ring on it. The countries are shaded by their
sessions over the pairs. Self-fetches /api/spigraphhierarchy (global search
AND the widget's local filter): the source's top values, each with its
destination's. Clicking a line adds both ends to the search, clicking a
country the sessions to or from it.
-->
<template>
  <WidgetCard
    :title="title"
    :widget-id="widget.id"
    :loading="loading"
    :error="error"
    :has-data="hasData"
    :info-items="infoItems"
    :link="link"
    @edit="$emit('edit')"
    @remove="$emit('remove')"
    @retry="fetchData">
    <div class="flow-map-widget">
      <WorldMap
        :layer-values="totals"
        :flows="pairs"
        @region-click="onRegionClick"
        @flow-click="onFlowClick" />
    </div>
  </WidgetCard>
</template>

<script setup>
import { ref, computed } from 'vue';
import { useStore } from 'vuex';
import WidgetCard from './WidgetCard.vue';
import WorldMap from '../../visualizations/WorldMap.vue';
import { useSpigraphWidget } from './useSpigraphWidget';
import { fetchHierarchy, widgetFields, defaultWidgetTitle } from './widgetData';
import { flowPairs, flowTotals } from './flowMap';

const store = useStore();

const props = defineProps({
  widget: { type: Object, required: true },
  reloadNonce: { type: Number, default: 0 },
  infoItems: { type: Array, default: () => [] },
  link: { type: Object, default: null }
});

defineEmits(['edit', 'remove']);

const pairs = ref([]);

const { loading, error, fetchData } = useSpigraphWidget(
  () => props.widget,
  () => props.reloadNonce,
  (res) => { pairs.value = flowPairs(res.hierarchicalResults, props.widget.length || 20); },
  fetchHierarchy
);

const totals = computed(() => flowTotals(pairs.value));
const hasData = computed(() => pairs.value.length > 0);
const ends = computed(() => widgetFields(props.widget));
// "Src Country / Dst Country"
const title = computed(() => props.widget.title || defaultWidgetTitle(props.widget));

const onFlowClick = ({ src, dst }) => {
  const [srcField, dstField] = ends.value;
  if (!srcField || !dstField) { return; }
  store.commit('addToExpression', { expression: `${srcField} == ${src} && ${dstField} == ${dst}` });
};

// a country: its sessions either way
const onRegionClick = (code) => {
  const [srcField, dstField] = ends.value;
  if (!srcField || !dstField) { return; }
  store.commit('addToExpression', { expression: `(${srcField} == ${code} || ${dstField} == ${code})` });
};
</script>

<style scoped>
.flow-map-widget {
  position: relative;
  display: flex;
  flex-direction: column;
  flex: 1;
  min-height: 220px;
}
.flow-map-widget :deep(.arkime-world-map) {
  flex: 1;
}
</style>
