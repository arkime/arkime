<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0

Connections widget: a display-only force-directed graph of a src → dst field
pair, self-fetched from /api/connections. Unlike the SPI Graph connections view
this is just the picture + hover popover — no node dragging, locking or popup
action menus. Full screen it zooms (wheel) and pans (drag), the nodes and
labels keeping their size, more hosts labeled the further in. Compared to an earlier time (the connections baseline,
the hours before the search) its new hosts get a ring and its gone ones fade,
as SPI Graph marks them (✨ new, 🚫 gone). The layout is settled synchronously (static
ticks) and fit to the widget box, so nothing jiggles. Node colors mirror the
SPI Graph page: src = primary, dst = quaternary, both = tertiary theme colors.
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
    :graph="graphDef"
    @edit="$emit('edit')"
    @remove="$emit('remove')"
    @retry="fetchData">
    <div
      ref="container"
      class="connections-container">
      <svg
        v-show="hasData"
        ref="svgEl" />
      <!-- compared to an earlier time: how many hosts are new and gone -->
      <div
        v-if="baseline && hasData"
        class="conn-legend">
        <span class="conn-legend__new">✨ {{ $t('sessions.summary.widget.connectionsNew', { count: baselineCounts.new }) }}</span>
        <span class="conn-legend__gone">🚫 {{ $t('sessions.summary.widget.connectionsGone', { count: baselineCounts.gone }) }}</span>
      </div>
      <!-- full screen: zoom and pan, and back to the whole graph -->
      <div
        v-if="maximized && hasData"
        class="conn-zoom">
        <span class="conn-zoom__hint">{{ $t('sessions.summary.widget.connectionsZoomHint') }}</span>
        <v-btn
          v-if="zoomed"
          size="x-small"
          variant="tonal"
          icon="mdi-fit-to-screen-outline"
          :title="$t('sessions.summary.widget.connectionsResetView')"
          :aria-label="$t('sessions.summary.widget.connectionsResetView')"
          @click="resetView" />
      </div>
    </div>
  </WidgetCard>
</template>

<script setup>
import { ref, computed, inject, watch, onBeforeUnmount, nextTick } from 'vue';
import { useStore } from 'vuex';
import WidgetCard from './WidgetCard.vue';
import FieldService from '../../search/FieldService';
import { useSpigraphWidget } from './useSpigraphWidget';
import { fetchConnections, widgetFields } from './widgetData';

const props = defineProps({
  widget: { type: Object, required: true },
  reloadNonce: { type: Number, default: 0 },
  infoItems: { type: Array, default: () => [] },
  link: { type: Object, default: null },
  graphDef: { type: Object, default: null }
});

const emit = defineEmits(['edit', 'remove', 'show-tooltip']);

const store = useStore();
const container = ref(null);
const svgEl = ref(null);
const graph = ref(null); // { nodes, links } from /api/connections
let d3lib;
let ro;
let layout; // settled force layout, reused across resizes
let layoutAspect; // box aspect it was settled for
let zoomer; // d3.zoom, attached to the svg while full screen
let transform; // the full screen zoom and pan, kept across re-renders
const zoomed = ref(false);

// full screen (the dashboard's maximize) turns on zoom and pan
const widgetActions = inject('widgetActions', null);
const maximized = computed(() => !!widgetActions && widgetActions.maximizedId.value === props.widget.id);
// zoomed this far in, every host is labeled
const LABEL_ALL_ZOOM = 2.5;

const { loading, error, fetchData } = useSpigraphWidget(
  () => props.widget,
  () => props.reloadNonce,
  (res) => { graph.value = res?.nodes ? res : null; layout = undefined; layoutAspect = undefined; transform = undefined; zoomed.value = false; setupObserver(); },
  fetchConnections
);

const fieldExps = computed(() => widgetFields(props.widget));
const fieldObjs = computed(() => fieldExps.value.map(exp => FieldService.getField(exp, true)));
const title = computed(() => props.widget.title ||
  fieldObjs.value.map((f, i) => f?.friendlyName || fieldExps.value[i]).join(' → '));
const hasData = computed(() => !!graph.value?.nodes?.length);
// compared to an earlier time: each node's inresult says where it was seen,
// 1 only now (new), 2 only in the earlier time (gone), 3 both (not for an
// all time search, which has no earlier time)
const baseline = computed(() => !!props.widget.compare && parseInt(store.state.timeRange, 10) !== -1);
const baselineState = (n) => (!baseline.value ? '' : n.inresult === 1 ? 'new' : (n.inresult === 2 ? 'gone' : ''));
const baselineCounts = computed(() => {
  const nodes = graph.value?.nodes || [];
  return { new: nodes.filter(n => baselineState(n) === 'new').length, gone: nodes.filter(n => baselineState(n) === 'gone').length };
});
const BASELINE_MARK = { new: ' ✨', gone: ' 🚫' };

// hover → shared popover; src nodes resolve to the first field, dst to the
// second (a "both" node's value exists in either — use the src field)
const onHover = (e, node, sessions) => {
  emit('show-tooltip', {
    data: { item: node.id, sessions: sessions ?? node.sessions, value: sessions ?? node.sessions },
    position: { x: e.clientX + 1, y: e.clientY + 1 },
    fieldConfig: (node.type === 2 ? fieldObjs.value[1] : fieldObjs.value[0]) || fieldObjs.value[0],
    metricType: 'sessions'
  });
};

/**
 * Settle the force layout once per data set and box shape. The result doesn't
 * depend on the widget's size, only on its aspect ratio, so an ordinary resize
 * must not pay for the simulation again.
 *
 * `aspect` (width / height) shapes the result: a force layout has no inherent
 * orientation and settles into a roughly circular blob, which a wide widget
 * would then have to scale down to its short side, stranding the graph in a
 * small clump in the middle. Pulling harder along the box's short axis flattens
 * the layout to match its shape instead.
 */
const buildLayout = (d3, aspect) => {
  // clone: the force simulation mutates nodes (x/y) and links (index → ref)
  const nodes = graph.value.nodes.map(n => ({ ...n }));
  const links = graph.value.links.map(l => ({ ...l }));

  const maxSessions = Math.max(1, ...nodes.map(n => n.sessions || 0));
  const maxValue = Math.max(1, ...links.map(l => l.value || 0));
  const radius = (n) => 3 + 9 * Math.sqrt((n.sessions || 0) / maxSessions);
  const linkWidth = (l) => 1 + 3 * Math.sqrt((l.value || 0) / maxValue);

  d3.forceSimulation(nodes)
    .force('link', d3.forceLink(links).distance(50).strength(0.4))
    .force('charge', d3.forceManyBody().strength(-100))
    .force('center', d3.forceCenter(0, 0))
    .force('collide', d3.forceCollide(d => radius(d) + 3))
    .force('x', d3.forceX(0).strength(0.02 * Math.max(1, 1 / aspect)))
    .force('y', d3.forceY(0).strength(0.02 * Math.max(1, aspect)))
    .stop()
    .tick(200);

  // keep the settled coordinates untouched; render() derives screen ones
  for (const n of nodes) { n.bx = n.x; n.by = n.y; }
  const extent = {
    minX: Math.min(...nodes.map(n => n.bx)),
    maxX: Math.max(...nodes.map(n => n.bx)),
    minY: Math.min(...nodes.map(n => n.by)),
    maxY: Math.max(...nodes.map(n => n.by))
  };
  // label the biggest talkers (keeps dense graphs legible), and the new and
  // gone hosts of a comparison, the point of it
  const byTalk = [...nodes].sort((a, b) => (b.sessions || 0) - (a.sessions || 0));
  const labeled = [...new Set([...byTalk.slice(0, 30), ...byTalk.filter(n => baselineState(n)).slice(0, 30)])];
  return { nodes, links, radius, linkWidth, extent, labeled };
};

const render = async () => {
  if (!container.value || !svgEl.value || !hasData.value) { return; }
  if (!d3lib) { d3lib = await import('d3'); }
  const d3 = d3lib;
  const w = container.value.clientWidth;
  const h = container.value.clientHeight;
  if (!w || !h) { return; }

  const svg = d3.select(svgEl.value);
  svg.selectAll('*').remove();
  svg.attr('width', w).attr('height', h);

  // reuse the settled layout across resizes; only a real change of box shape
  // (more than ~25%) is worth paying for the simulation again
  const aspect = w / h;
  if (!layout || Math.abs(Math.log2(aspect / layoutAspect)) > 0.35) {
    layout = buildLayout(d3, aspect);
    layoutAspect = aspect;
  }
  const { nodes, links, radius, linkWidth, extent, labeled } = layout;

  // Map the settled layout into the widget box in px space, so radii, strokes
  // and label sizes stay constant regardless of how far the graph spread.
  // One scale for both axes: scaling x and y independently would squash the
  // layout to the widget's aspect ratio (a 4x1 widget is about 13:1) while the
  // radii and the gaps forceCollide opened up stay in pre-scale units, leaving
  // nodes it had separated a couple of pixels apart. Centre the leftover space.
  const pad = 14;
  const spanX = Math.max(1, extent.maxX - extent.minX);
  const spanY = Math.max(1, extent.maxY - extent.minY);
  const scale = Math.min((w - 2 * pad) / spanX, (h - 2 * pad) / spanY);
  const offsetX = (w - spanX * scale) / 2;
  const offsetY = (h - spanY * scale) / 2;
  // sx/sy: the whole graph fit to the box; x/y: where the zoom puts them
  for (const n of nodes) {
    n.sx = offsetX + (n.bx - extent.minX) * scale;
    n.sy = offsetY + (n.by - extent.minY) * scale;
  }
  const g = svg.append('g');

  const lines = g.append('g')
    .selectAll('line')
    .data(links)
    .join('line')
    .attr('class', 'conn-link')
    .attr('stroke-width', d => linkWidth(d))
    // an edge carries the pair's own session count, which is the only place
    // that number is exposed — show it rather than the source node's total
    .on('mouseover', (e, d) => onHover(e, d.source, d.value));

  const circles = g.append('g')
    .selectAll('circle')
    .data(nodes)
    .join('circle')
    .attr('r', d => radius(d))
    .attr('class', d => `conn-node conn-node--${d.type === 1 ? 'src' : (d.type === 2 ? 'dst' : 'both')}${baselineState(d) ? ` conn-node--${baselineState(d)}` : ''}`)
    .style('cursor', 'pointer')
    .on('mouseover', onHover);

  // full screen labels every host, the ones past the top talkers shown only
  // once zoomed in far enough to have room
  const labeledSet = new Set(labeled);
  const labels = g.append('g')
    .selectAll('text')
    .data(maximized.value ? nodes : labeled)
    .join('text')
    .attr('dy', '0.35em')
    .attr('class', d => `conn-label${baselineState(d) ? ` conn-label--${baselineState(d)}` : ''}${labeledSet.has(d) ? '' : ' conn-label--zoomed'}`)
    .style('font-size', '9px')
    .text(d => d.id + (BASELINE_MARK[baselineState(d)] || ''));

  // place everything for a zoom: positions move, sizes stay
  const place = (t) => {
    for (const n of nodes) { n.x = t.applyX(n.sx); n.y = t.applyY(n.sy); }
    lines.attr('x1', d => d.source.x).attr('y1', d => d.source.y).attr('x2', d => d.target.x).attr('y2', d => d.target.y);
    circles.attr('cx', d => d.x).attr('cy', d => d.y);
    labels.attr('x', d => d.x + radius(d) + 2).attr('y', d => d.y);
    svg.classed('conn-zoomed-in', t.k >= LABEL_ALL_ZOOM);
  };

  if (maximized.value) {
    zoomer = d3.zoom()
      .scaleExtent([0.5, 20])
      .on('zoom', (e) => {
        transform = e.transform;
        zoomed.value = transform.k !== 1 || transform.x !== 0 || transform.y !== 0;
        place(transform);
      });
    svg.classed('conn-zoomable', true).call(zoomer);
    // keep the zoom and pan across a re-render (a resize, say)
    svg.call(zoomer.transform, transform || d3.zoomIdentity);
  } else {
    zoomer = undefined;
    svg.on('.zoom', null).classed('conn-zoomable', false);
    place(d3.zoomIdentity);
  }
};

const resetView = () => {
  if (zoomer && svgEl.value && d3lib) {
    d3lib.select(svgEl.value).transition().duration(300).call(zoomer.transform, d3lib.zoomIdentity);
  }
};

// in and out of full screen: start from the whole graph each time
watch(maximized, () => {
  transform = undefined;
  zoomed.value = false;
  render();
});

// (re)attach the resize observer once the container is in the DOM, then render
const setupObserver = () => {
  nextTick(() => {
    if (!container.value) { return; }
    if (ro) { ro.disconnect(); }
    if (typeof ResizeObserver !== 'undefined') {
      ro = new ResizeObserver(() => render());
      ro.observe(container.value);
    }
    render();
  });
};

onBeforeUnmount(() => { if (ro) { ro.disconnect(); } });
</script>

<style scoped>
.connections-container {
  position: relative;
  width: 100%;
  height: 100%;
  min-height: 0;
  overflow: hidden;
}
/* node colors match the SPI Graph connections page (src/dst/both legend) */
.connections-container :deep(.conn-node) {
  stroke: rgb(var(--v-theme-background));
  stroke-width: 1;
}
.connections-container :deep(.conn-node--src) { fill: rgb(var(--v-theme-primary)); }
.connections-container :deep(.conn-node--dst) { fill: rgb(var(--v-theme-quaternary)); }
.connections-container :deep(.conn-node--both) { fill: rgb(var(--v-theme-tertiary)); }
.connections-container :deep(.conn-link) {
  stroke: rgb(var(--v-theme-foreground));
  stroke-opacity: 0.25;
}
.connections-container :deep(.conn-label) {
  fill: rgb(var(--v-theme-foreground));
  pointer-events: none;
}
/* compared to an earlier time: a new host is ringed and bold, a gone one
   faded and dashed, its label italic (as SPI Graph's connections) */
.connections-container :deep(.conn-node--new) {
  stroke: rgb(var(--v-theme-success));
  stroke-width: 2.5;
}
.connections-container :deep(.conn-node--gone) {
  fill-opacity: 0.3;
  stroke: rgb(var(--v-theme-foreground));
  stroke-dasharray: 2 2;
}
.connections-container :deep(.conn-label--new) { font-weight: bold; }
.connections-container :deep(.conn-label--gone) {
  font-style: italic;
  opacity: 0.6;
}
/* full screen: grab to pan, and the labels past the top talkers wait until
   zoomed in far enough to have room */
.connections-container :deep(svg.conn-zoomable) { cursor: grab; }
.connections-container :deep(svg.conn-zoomable:active) { cursor: grabbing; }
.connections-container :deep(.conn-label--zoomed) { display: none; }
.connections-container :deep(svg.conn-zoomed-in .conn-label--zoomed) { display: inline; }
.conn-zoom {
  position: absolute;
  right: 4px;
  bottom: 4px;
  display: flex;
  align-items: center;
  gap: 0.5rem;
  font-size: 0.72rem;
}
.conn-zoom__hint {
  opacity: 0.7;
  pointer-events: none;
}
.conn-legend {
  position: absolute;
  top: 2px;
  left: 4px;
  display: flex;
  gap: 0.75rem;
  font-size: 0.72rem;
  pointer-events: none;
}
</style>
