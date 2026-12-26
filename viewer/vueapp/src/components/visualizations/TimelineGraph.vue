<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <div
    class="timeline-graph"
    :class="{ 'timeline-graph--fit': fitHeight }">
    <div
      ref="host"
      class="timeline-host" />
    <!-- the point of the one line under the cursor -->
    <div
      v-if="tooltip && tooltip.dot"
      class="timeline-dot"
      :style="{left: tooltip.dot.x + 'px', top: tooltip.dot.y + 'px', borderColor: tooltip.dot.color}" />
    <div
      v-if="tooltip"
      class="timeline-tooltip"
      :class="{'flip-x': tooltip.flipX}"
      :style="{left: tooltip.x + 'px', top: tooltip.y + 'px'}"
      v-html="tooltip.html" />
  </div>
</template>

<script>
import uPlot from 'uplot';
import { themedColor } from '@common/themes/themedColor.js';
import 'uplot/dist/uPlot.min.css';
import { commaString, timezoneDateString, humanReadableBytes, humanReadableNumber } from '@common/vueFilters.js';
import { COMPOSITE_METRICS, isPercentileKey, parsePercentileKey } from './metrics.js';
import { seriesMath, bucketSeconds } from '../summary/widgets/seriesMath.js';
import moment from 'moment-timezone';
import { timeAxisLabels } from './timeAxis.js';

const HOST_HEIGHT = 180;
const Y_AXIS_RESERVE = 44;
const X_AXIS_SIZE = 28;
const PADDING = 16;
const MIN_PX_PER_BAR = 40;
const CAP_START_COLOR = '#dc3545';
// capture starts this many css pixels apart or less are drawn as one marker
const CAP_START_MERGE_PX = 4;
// the most capture starts one tooltip lists, a whole cluster restarted at
// once is a marker for every node in the same few pixels
const CAP_START_TIP_MAX = 5;
// the cursor this many css pixels from a line or less is over that line
const LINE_HIT_PX = 6;

// a color with an alpha, for '#rrggbb' and d3's 'rgb(r, g, b)' (anything
// else is drawn as is)
const withAlpha = (color, alpha) => {
  if (/^#[0-9a-f]{6}$/i.test(color)) { return color + Math.round(alpha * 255).toString(16).padStart(2, '0'); }
  const rgb = /^rgb\((\d+),\s*(\d+),\s*(\d+)\)$/.exec(color);
  return rgb ? `rgba(${rgb[1]}, ${rgb[2]}, ${rgb[3]}, ${alpha})` : color;
};

export default {
  name: 'ArkimeTimelineGraph',
  props: {
    graphData: { type: Object, required: true },
    graphType: { type: String, default: 'sessionsHisto' },
    // 'bars' | 'lines' | 'area' (filled lines: stacked bands, or overlaid
    // translucent areas)
    seriesType: { type: String, default: 'bars' },
    // 'linear' | 'log' | 'percent' (a stacked split: each series as its
    // share of the bucket; anything else draws linear)
    yScale: { type: String, default: 'linear' },
    timelineDataFilters: { type: Array, required: true },
    capStartTimes: { type: Array, default: () => [] },
    showCapStartTimes: { type: Boolean, default: false },
    timezone: { type: String, default: 'local' },
    // fill the container height (dashboard timeline widget) instead of the fixed
    // 180px host; the ResizeObserver rebuilds at the new height as the card resizes
    fitHeight: { type: Boolean, default: false },
    // the series to draw, [{ label, key, color }] each reading graphData[key],
    // in place of the ones graphType implies (a timeline split by a field)
    seriesDefs: { type: Array, default: null },
    // draw the series on top of each other (bars) instead of overlaid
    stacked: { type: Boolean, default: false },
    // reference lines across the plot, [{ value, color }] (a widget's warning
    // and critical levels); the y axis stretches to show them
    thresholds: { type: Array, default: () => [] },
    // markers over the plot at the times something happened, [{ key, kind
    // ('note' | 'search'), label, color, spans: [{ from, to (ms), count }] }]
    // (a widget's annotations): a note's span has no width, a search's
    // covers its run of buckets with matches
    annotations: { type: Array, default: () => [] },
    // what each drawn bucket shows: '' its value, 'rate' per second,
    // 'movingAvg' the average of the last few, 'cumulative' a running total
    // (seriesMath.js); a percentile ignores it
    seriesMath: { type: String, default: '' }
  },
  emits: ['updateTimeRange'],
  data () {
    return {
      tooltip: null
    };
  },
  watch: {
    graphData: { handler () { this.rebuild(); }, deep: true },
    graphType () { this.rebuild(); },
    seriesType () { this.rebuild(); },
    yScale () { this.rebuild(); },
    seriesDefs () { this.rebuild(); },
    stacked () { this.rebuild(); },
    thresholds () { this.rebuild(); },
    annotations () { this.rebuild(); },
    seriesMath () { this.rebuild(); },
    showCapStartTimes () { this.rebuild(); },
    // only drawn when they are switched on
    capStartTimes () { if (this.showCapStartTimes) { this.rebuild(); } },
    timezone () { this.rebuild(); }
  },
  mounted () {
    this.readThemeColors();
    this.rebuild();
    this._resizeHandler = () => this.resize();
    window.addEventListener('resize', this._resizeHandler);
    // ResizeObserver catches container-width changes that don't fire a
    // window resize (e.g. when the map opens/closes and shrinks plot-container).
    if (typeof ResizeObserver !== 'undefined') {
      this._resizeObserver = new ResizeObserver(() => this.resize());
      this._resizeObserver.observe(this.$refs.host);
    }
    // Belt for mouseleave: uPlot's setCursor doesn't always fire when the
    // pointer exits via the chart edges, so wire it explicitly.
    this._mouseLeaveHandler = () => { this.tooltip = null; };
    this.$refs.host?.addEventListener('mouseleave', this._mouseLeaveHandler);
  },
  beforeUnmount () {
    window.removeEventListener('resize', this._resizeHandler);
    if (this._resizeObserver) { this._resizeObserver.disconnect(); }
    this.$refs.host?.removeEventListener('mouseleave', this._mouseLeaveHandler);
    this.destroyPlot();
  },
  methods: {
    /** Pull theme colors from CSS custom properties, matching Flot's setup. */
    readThemeColors () {
      this.foregroundColor = themedColor('foreground', '#666');
      this.srcColor = themedColor('src', '#CA0404');
      this.dstColor = themedColor('dst', '#0000FF');
      this.axisColor = themedColor('neutral', '#888');
      this.gridColor = 'rgba(128,128,128,0.15)';
      this.businessColor = 'rgba(255, 210, 50, 0.2)';
      this.restartColor = this.foregroundColor;
    },
    seriesDefsFor (type) {
      if (this.seriesDefs?.length) { return this.seriesDefs; }
      const defs = COMPOSITE_METRICS[type];
      if (defs) {
        return defs.map(d => ({
          label: this.$t(d.labelKey),
          short: this.$t(d.shortKey),
          key: d.key,
          color: d.role === 'src' ? this.srcColor : this.dstColor
        }));
      }
      return [{ label: this.friendlyTypeName(type), key: type, color: this.foregroundColor }];
    },
    friendlyTypeName (type) {
      if (type === 'sessionsHisto') return this.$t('common.sessions');
      // a percentile series reads as "P95 Bytes"
      const pct = parsePercentileKey(type);
      const dbField = pct ? pct.dbField : type.slice(0, -5);
      const filter = this.timelineDataFilters?.find((f) => f.dbField === dbField);
      const label = filter?.friendlyName || (pct ? dbField : type);
      return pct ? `${this.$t(`sessions.summary.agg.${pct.agg}`)} ${label}` : label;
    },
    /**
     * Build a uniform time grid using the backend-provided interval so
     * uPlot can size bars correctly. Flot used barWidth = interval*1000/1.7
     * regardless of data sparsity. uPlot auto-derives bar width from the
     * minimum gap between consecutive data points, which collapses to the
     * source interval rather than the displayed slot when Arkime ships
     * sparse non-zero buckets — bars come out as 1-2 px ticks. Generating
     * a regular grid from xmin/xmax/interval and binning data into it
     * gives uPlot uniform spacing to work with.
     */
    buildAlignedData (defs) {
      const intervalMs = (this.graphData.interval || 60) * 1000;
      const xmin = this.graphData.xmin;
      const xmax = this.graphData.xmax;

      if (!xmin || !xmax || !intervalMs) {
        // Fall back to data-driven timestamps when bounds are missing.
        const tsSet = new Set();
        for (const d of defs) {
          for (const [ts] of (this.graphData[d.key] || [])) tsSet.add(ts);
        }
        const sortedMs = [...tsSet].sort((a, b) => a - b);
        const fallbackXs = sortedMs.map((ms) => ms / 1000);
        const fallbackYs = defs.map((d) => {
          const map = new Map(this.graphData[d.key] || []);
          return sortedMs.map((ms) => map.get(ms) ?? 0);
        });
        return [fallbackXs, ...fallbackYs];
      }

      // Uniform grid at interval spacing
      const xsMs = [];
      for (let t = xmin; t <= xmax; t += intervalMs) {
        xsMs.push(t);
      }
      const xs = xsMs.map((ms) => ms / 1000);

      // Bin each series' points into the grid
      const ys = defs.map((d) => {
        const seriesData = this.graphData[d.key] || [];
        const arr = new Array(xsMs.length).fill(0);
        for (const [ts, val] of seriesData) {
          if (ts < xmin || ts > xmax) continue;
          const idx = Math.floor((ts - xmin) / intervalMs);
          if (idx >= 0 && idx < arr.length) arr[idx] += val;
        }
        return arr;
      });

      return [xs, ...ys];
    },
    /**
     * Adaptive client-side rebucketing: when the backend hands us more buckets
     * than the chart can render at >= MIN_PX_PER_BAR pixels each, sum every N
     * adjacent buckets into one. Trades timestamp precision for legible bars.
     * v7 idea #6 ("better timeline graph") may move this to backend interval
     * negotiation eventually.
     */
    aggregateIfDense (cols, hostWidth) {
      const drawable = Math.max(100, hostWidth - Y_AXIS_RESERVE - PADDING);
      const xs = cols[0];
      const ys = cols.slice(1);
      const maxBars = Math.max(1, Math.floor(drawable / MIN_PX_PER_BAR));
      if (xs.length <= maxBars) return cols;

      const factor = Math.ceil(xs.length / maxBars);
      const reXs = [];
      const reYs = ys.map(() => []);
      // percentiles don't add up, merged buckets show the highest
      const percentile = isPercentileKey(this.graphType);
      for (let i = 0; i < xs.length; i += factor) {
        reXs.push(xs[i]);
        ys.forEach((y, idx) => {
          let sum = 0;
          for (let j = 0; j < factor && (i + j) < y.length; j++) {
            sum = percentile ? Math.max(sum, y[i + j] || 0) : sum + y[i + j];
          }
          reYs[idx].push(sum);
        });
      }
      return [reXs, ...reYs];
    },
    /**
     * uPlot draw hook (z-order from back to front):
     *  - business-hours bands
     *  - "now" indicator (only when current time is within the chart range)
     *  - capture-restart markers (line + bottom notch)
     */
    drawMarkings (u) {
      const ctx = u.ctx;
      const xMin = u.scales.x.min;
      const xMax = u.scales.x.max;
      ctx.save();

      // Business-hour bands
      const bands = this.computeBusinessHourBands(xMin, xMax);
      ctx.fillStyle = this.businessColor;
      for (const b of bands) {
        const left = u.valToPos(b.from, 'x', true);
        const right = u.valToPos(b.to, 'x', true);
        ctx.fillRect(left, u.bbox.top, Math.max(1, right - left), u.bbox.height);
      }

      // "Now" indicator — vertical dashed line + label at current time
      const nowSec = Date.now() / 1000;
      if (nowSec >= xMin && nowSec <= xMax) {
        const x = u.valToPos(nowSec, 'x', true);
        ctx.save();
        ctx.strokeStyle = '#00ff88';
        ctx.lineWidth = 1;
        ctx.setLineDash([4, 4]);
        ctx.beginPath();
        ctx.moveTo(x, u.bbox.top);
        ctx.lineTo(x, u.bbox.top + u.bbox.height);
        ctx.stroke();
        ctx.restore();

        ctx.save();
        ctx.fillStyle = '#00ff88';
        ctx.font = '9px ui-monospace, monospace';
        ctx.textAlign = 'left';
        ctx.fillText(' NOW', x, u.bbox.top + 9);
        ctx.restore();
      }

      // Reference lines (warning / critical levels) — dashed horizontals
      for (const th of this.thresholds) {
        if (this.yScale === 'percent' || !(th.value > 0)) continue;
        const y = u.valToPos(th.value, 'y', true);
        if (y < u.bbox.top || y > u.bbox.top + u.bbox.height) continue;
        ctx.save();
        ctx.strokeStyle = th.color;
        ctx.lineWidth = 1.5;
        ctx.setLineDash([6, 4]);
        ctx.beginPath();
        ctx.moveTo(u.bbox.left, y);
        ctx.lineTo(u.bbox.left + u.bbox.width, y);
        ctx.stroke();
        ctx.restore();
      }

      this.drawAnnotations(u);

      // Capture-restart markers — dashed red vertical + bottom triangle notch.
      // Starts too close to tell apart share one marker, and a run of them
      // (a capture that kept restarting) is a shaded band from its first to
      // its last, so the graph under it can still be read. The ones in view
      // are kept with where they are (css pixels from the plot's left), so
      // the tooltip doesn't place every start again on each move of the cursor
      this.capMarks = [];
      if (this.showCapStartTimes && this.capStartTimes?.length) {
        const pr = uPlot.pxRatio || 1;
        const baseY = u.bbox.top + u.bbox.height;
        for (const cap of this.capStartTimes) {
          const x = this.capStartPos(u, cap);
          if (x != null) { this.capMarks.push({ cap, x, pos: (x - u.bbox.left) / pr }); }
        }
        this.capMarks.sort((a, b) => a.x - b.x);

        const marker = (x) => {
          ctx.save();
          ctx.setLineDash([3 * pr, 3 * pr]);
          ctx.beginPath();
          ctx.moveTo(x, u.bbox.top);
          ctx.lineTo(x, baseY);
          ctx.stroke();
          ctx.restore();
          ctx.beginPath();
          ctx.moveTo(x - 5 * pr, baseY);
          ctx.lineTo(x + 5 * pr, baseY);
          ctx.lineTo(x, baseY - 6 * pr);
          ctx.fill();
        };
        ctx.strokeStyle = CAP_START_COLOR;
        ctx.lineWidth = 1.5 * pr;
        for (let first = 0, last; first < this.capMarks.length; first = last + 1) {
          last = first;
          while (last + 1 < this.capMarks.length &&
            this.capMarks[last + 1].x - this.capMarks[last].x <= CAP_START_MERGE_PX * pr) { last++; }
          const from = this.capMarks[first].x;
          const to = this.capMarks[last].x;
          if (to - from > pr) {
            ctx.fillStyle = withAlpha(CAP_START_COLOR, 0.14);
            ctx.fillRect(from, u.bbox.top, to - from, u.bbox.height);
          }
          ctx.fillStyle = CAP_START_COLOR;
          marker(from);
          if (to - from > pr) { marker(to); }
        }
      }
      ctx.restore();
    },
    // where a capture start is drawn, in canvas pixels; null when it is
    // outside the graph. The x scale ends where the last bucket starts, so a
    // start in that bucket (the most recent ones) is past it and goes on the
    // right edge
    capStartPos (u, cap) {
      if (!cap.startTime) { return null; }
      const xMin = u.scales.x.min;
      const xMax = u.scales.x.max;
      const interval = this.graphData?.interval || 60;
      const { xmin, xmax } = this.graphData || {};
      // where the time range ends. An xmax off the bucket grid is the end the
      // query asked for. One on the grid is a bucket's start, which is what
      // the server fills in when the query named no end (the graphs of a SPI
      // Graph over the last hour), and like the x scale's own max when there
      // is no xmax at all, that bucket runs an interval further
      let end = xMax + interval;
      if (xmax) {
        const onGrid = xmin && (xmax - xmin) % (interval * 1000) === 0;
        end = Math.max(xMax, xmax / 1000) + (onGrid ? interval : 0);
      }
      const sec = cap.startTime / 1000;
      if (sec < xMin || sec > end) { return null; }
      return u.valToPos(Math.min(sec, xMax), 'x', true);
    },
    // the tooltip lines of the capture starts under the cursor (css px from
    // the plot's left), within a few pixels of a marker: the nearest few,
    // then how many more there are
    capStartLines (cursorX) {
      const near = (this.capMarks || [])
        .filter(mark => Math.abs(mark.pos - cursorX) <= 5)
        .sort((a, b) => Math.abs(a.pos - cursorX) - Math.abs(b.pos - cursorX));
      const lines = near.slice(0, CAP_START_TIP_MAX).map(({ cap }) => {
        const message = this.$t('vis.capNodeRestarted', {
          node: cap.nodeName,
          when: timezoneDateString(cap.startTime, this.timezone, false)
        });
        return `<span style="color:${CAP_START_COLOR}">&#9650;</span> ${this.escapeHtml(message)}`;
      });
      if (near.length > CAP_START_TIP_MAX) {
        lines.push(this.escapeHtml(this.$t('vis.capMoreRestarts', { count: near.length - CAP_START_TIP_MAX })));
      }
      return lines;
    },
    /**
     * Annotations: a note is a dashed line at its time, a search's run of one
     * bucket a solid line across its middle, a longer run a shaded band; each
     * flies a small flag at the top
     */
    drawAnnotations (u) {
      if (!this.annotations?.length) { return; }
      const ctx = u.ctx;
      const pr = uPlot.pxRatio || 1;
      const plotTop = u.bbox.top;
      const bottom = u.bbox.top + u.bbox.height;
      const flag = (x, color) => {
        ctx.fillStyle = color;
        ctx.beginPath();
        ctx.moveTo(x, plotTop);
        ctx.lineTo(x + 8 * pr, plotTop + 4 * pr);
        ctx.lineTo(x, plotTop + 8 * pr);
        ctx.closePath();
        ctx.fill();
      };
      const line = (x, color, width, dash) => {
        ctx.save();
        ctx.strokeStyle = color;
        ctx.lineWidth = width * pr;
        ctx.setLineDash(dash.map(d => d * pr));
        ctx.beginPath();
        ctx.moveTo(x, plotTop);
        ctx.lineTo(x, bottom);
        ctx.stroke();
        ctx.restore();
      };
      ctx.save();
      for (const a of this.annotations) {
        for (const span of a.spans || []) {
          const pos = this.annotationSpanPos(u, span, true);
          if (!pos) { continue; }
          if (a.kind === 'note') {
            line(pos.left, a.color, 1.5, [4, 3]);
            flag(pos.left, a.color);
          } else if (pos.right - pos.left <= this.bucketPx(u, true) * 1.5) {
            const x = (pos.left + pos.right) / 2;
            line(x, a.color, 2, []);
            flag(x, a.color);
          } else {
            ctx.fillStyle = withAlpha(a.color, 0.14);
            ctx.fillRect(pos.left, plotTop, pos.right - pos.left, bottom - plotTop);
            line(pos.left, a.color, 1, []);
            line(pos.right, a.color, 1, []);
            flag(pos.left, a.color);
          }
        }
      }
      ctx.restore();
    },
    // a span's left and right in the plot (canvas pixels when canvas, else
    // css pixels from the plot's left), clipped to it; null when it is outside
    annotationSpanPos (u, span, canvas) {
      const xMin = u.scales.x.min;
      const xMax = u.scales.x.max;
      const from = span.from / 1000;
      const to = span.to / 1000;
      if (to < xMin || from > xMax) { return null; }
      return {
        left: u.valToPos(Math.max(from, xMin), 'x', canvas),
        right: u.valToPos(Math.min(to, xMax), 'x', canvas)
      };
    },
    // one of the graph's own time buckets, in pixels
    bucketPx (u, canvas) {
      const interval = this.graphData?.interval || 60;
      return Math.abs(u.valToPos(u.scales.x.min + interval, 'x', canvas) - u.valToPos(u.scales.x.min, 'x', canvas));
    },
    // the tooltip lines of the annotations under the cursor (css px from the
    // plot's left), within a few pixels of a line
    annotationLines (u, cursorX) {
      const lines = [];
      for (const a of this.annotations || []) {
        for (const span of a.spans || []) {
          const pos = this.annotationSpanPos(u, span, false);
          if (!pos || cursorX < pos.left - 5 || cursorX > pos.right + 5) { continue; }
          const count = span.count == null ? '' : ` <strong>${commaString(span.count)}</strong>`;
          const at = span.count == null ? ` ${this.escapeHtml(timezoneDateString(span.from, this.timezone, false))}` : '';
          lines.push(`<span style="color:${a.color}">&#9873;</span> ${this.escapeHtml(a.label)}${count}${at}`);
          break;
        }
      }
      return lines;
    },
    computeBusinessHourBands (xMinSec, xMaxSec) {
      const out = [];
      const c = this.$constants || {};
      if (c.BUSINESS_DAY_START === undefined || c.BUSINESS_DAY_END === undefined || !c.BUSINESS_DAYS) {
        return out;
      }
      const businessDays = c.BUSINESS_DAYS.split(',');
      const startDate = moment(xMinSec * 1000);
      const stopDate = moment(xMaxSec * 1000);
      let daysInRange = stopDate.diff(startDate, 'days');
      if (daysInRange > 31) return out;

      const day = stopDate.startOf('day');
      while (daysInRange >= 0) {
        const dayOfWeek = day.day();
        if (businessDays.indexOf(dayOfWeek.toString()) >= 0) {
          const dayStart = day.clone().add(c.BUSINESS_DAY_START, 'hours');
          const dayStop = day.clone().add(c.BUSINESS_DAY_END, 'hours');
          out.push({ from: dayStart.valueOf() / 1000, to: dayStop.valueOf() / 1000 });
        }
        day.subtract(24, 'hours');
        daysInRange--;
      }
      return out;
    },
    formatY (v) {
      // Log scale can emit null/-Infinity ticks for values below the floor;
      // the humanReadable* helpers crash on those, so render them as blank.
      if (v == null || !Number.isFinite(v)) return '';
      const isBytes = this.graphType === 'totBytesHisto' ||
                      this.graphType === 'totDataBytesHisto' ||
                      this.graphType === 'network.bytesHisto' ||
                      /bytes$/i.test(parsePercentileKey(this.graphType)?.dbField || '');
      return isBytes ? humanReadableBytes(v) : humanReadableNumber(v);
    },
    destroyPlot () {
      if (this.plot) {
        this.plot.destroy();
        this.plot = null;
      }
      this.capMarks = [];
      this.tooltip = null;
    },
    rebuild () {
      const host = this.$refs.host;
      if (!host || !this.graphData) return;
      this.destroyPlot();

      const defs = this.seriesDefsFor(this.graphType);
      let data = this.aggregateIfDense(this.buildAlignedData(defs), host.clientWidth || 800);
      // the math goes on the buckets drawn, so a rate is per second of each
      // and a moving average spans buckets you can see
      if (this.seriesMath && !isPercentileKey(this.graphType)) {
        const interval = this.graphData.interval || 60;
        const xs = data[0];
        const end = this.graphData.xmax ? this.graphData.xmax / 1000 + interval : (xs[xs.length - 1] || 0) + interval;
        const seconds = bucketSeconds(xs, end);
        data = [xs, ...data.slice(1).map(y => seriesMath(y, this.seriesMath, seconds))];
      }

      // stacked: each series is drawn at its running total, back (the full
      // stack) to front (the first series), so every band stays visible; the
      // tooltip reads the raw values kept aside here
      this.stack = null;
      let drawDefs = defs;
      const percent = this.yScale === 'percent' && this.stacked && defs.length > 1;
      if (this.stacked && defs.length > 1) {
        let ys = data.slice(1);
        if (percent) {
          // each bucket's values as shares of its total, so the stack always
          // reaches 100 and a shift in the mix shows whatever the volume does
          const totals = ys[0].map((v, j) => ys.reduce((sum, y) => sum + (y[j] || 0), 0));
          const raw = ys;
          ys = ys.map(y => y.map((v, j) => (totals[j] > 0 ? (v || 0) * 100 / totals[j] : 0)));
          this.stack = { ys, raw };
        }
        const cumulative = ys.map((y, i) => y.map((v, j) => {
          let sum = 0;
          for (let k = 0; k <= i; k++) { sum += ys[k][j] || 0; }
          return sum;
        }));
        this.stack = { ...this.stack, ys };
        data = [data[0], ...cumulative.slice().reverse()];
        drawDefs = defs.slice().reverse();
      }
      // a stacked plot draws the series in reverse, back to front
      this.drawnReversed = drawDefs !== defs;

      const isBars = this.seriesType === 'bars';
      const isArea = this.seriesType === 'area';
      const stackedDraw = this.stacked && defs.length > 1;
      const barsPath = isBars ? uPlot.paths.bars() : undefined;
      const linesPath = !isBars
        ? uPlot.paths.linear({ alignGaps: 0 })
        : undefined;

      const monoFont = '11px ui-monospace, "SF Mono", Menlo, Consolas, monospace';
      // a tick's time in the timezone setting: GMT is UTC, local and localtz
      // the browser's zone (uPlot's default)
      const tzDate = this.timezone === 'gmt'
        ? (ts) => uPlot.tzDate(new Date(ts * 1000), 'Etc/UTC')
        : (ts) => new Date(ts * 1000);

      const opts = {
        width: host.clientWidth || 800,
        height: this.fitHeight ? Math.max(120, host.clientHeight || HOST_HEIGHT) : HOST_HEIGHT,
        // [top, right, bottom, left] — chart hugs left/bottom; tiny top
        // gap is just enough to keep the y-axis top tick from getting
        // clipped by the canvas edge.
        padding: [4, 4, 0, 0],
        legend: { show: false }, // tooltip overlay carries the same info
        // the time axis in the timezone setting, like the tooltip
        tzDate,
        scales: {
          x: { time: true },
          // asinh scale (distr:4) compresses outliers like log but is
          // defined at 0 — so empty histogram buckets still render at the
          // baseline instead of disappearing the way log(0) would. Behaves
          // linear near 0 and log-like far from it. Labeled "Log" in the UI
          // since that matches user expectations from other tools.
          y: this.yScale === 'log'
            // the axis reaches the highest level too, so its line shows
            ? { distr: 4, range: (u, dmin, dmax) => [0, Math.max(10, Math.max(dmax || 1, ...this.thresholds.map(th => th.value)) * 1.5)] }
            : percent
              ? { auto: false, range: [0, 100] }
              : { auto: true, range: (u, dmin, dmax) => [0, Math.max(dmax || 1, ...this.thresholds.map(th => th.value)) * 1.05] }
        },
        axes: [
          {
            // uPlot picks the ticks for the zoom level; each label is one
            // line, a tick at midnight showing its date (timeAxisLabels)
            stroke: this.axisColor,
            font: monoFont,
            ticks: { stroke: this.gridColor, width: 1 },
            grid: { stroke: this.gridColor, width: 1 },
            values: (u, splits, axisIdx, foundSpace, foundIncr) => timeAxisLabels(splits.map(tzDate), foundIncr),
            size: X_AXIS_SIZE
          },
          {
            stroke: this.axisColor,
            font: monoFont,
            ticks: { stroke: this.gridColor, width: 1 },
            grid: { stroke: this.gridColor, width: 1 },
            values: (u, vals) => vals.map((v) => (percent ? `${v}%` : this.formatY(v))),
            // Force power-of-10 splits in log mode. uPlot's default asinh
            // splits are symmetric around 0 (..., -1, 0, 1, ...), so a -1
            // tick shows up even when the data is non-negative. Generating
            // splits ourselves keeps the axis to {0, 1, 10, 100, ...}.
            splits: this.yScale === 'log'
              ? (u, axisIdx, scaleMin, scaleMax) => {
                const out = [0];
                for (let p = 0; Math.pow(10, p) <= scaleMax; p++) {
                  out.push(Math.pow(10, p));
                }
                return out;
              }
              : undefined,
            size: Y_AXIS_RESERVE
          }
        ],
        series: [
          {},
          ...drawDefs.map((d) => ({
            label: d.label,
            stroke: d.color,
            // a split graph's overlaid lines stay unfilled so each one can be
            // read; an area's stacked bands are solid (each covers the one
            // behind it below its own total), its overlaid ones see-through
            fill: isBars
              ? d.color
              : isArea
                ? (stackedDraw ? withAlpha(d.color, 0.85) : withAlpha(d.color, 0.25))
                : (this.seriesDefs?.length > 1 ? undefined : withAlpha(d.color, 0.2)),
            paths: isBars ? barsPath : linesPath,
            width: isBars ? 1 : 1.5,
            // a comparison series (the previous day or week) is dashed
            ...(d.dash ? { dash: d.dash, fill: undefined } : {}),
            points: { show: false }
          }))
        ],
        hooks: {
          draw: [(u) => this.drawMarkings(u)],
          setSelect: [(u) => this.onSelect(u)],
          // Belt-and-suspenders: clear tooltip whenever cursor goes off-canvas
          // (uPlot signals this by setting cursor.left to -10).
          setCursor: [(u) => {
            if (u.cursor.left == null || u.cursor.left < 0) {
              this.tooltip = null;
              return;
            }
            this.updateTooltip(u, u.cursor.idx);
          }]
        },
        cursor: {
          // Disable crosshairs (the dashed x/y lines that follow the
          // cursor) — the tooltip alone carries all the hover affordance
          // we need; crosshairs added visual noise on top of bars.
          x: false,
          y: false,
          drag: { x: true, y: false, setScale: false },
          // The default cursor dot defaults to the series color, which
          // disappears against the bar of the same color. Hide it — the
          // tooltip carries the same info plus more context.
          points: { show: false }
        },
        select: { show: true }
      };

      this.plot = new uPlot(opts, data, host);
    },
    /**
     * The hover tooltip: every series' value at that time, then the date,
     * and the capture restarts and annotations under the cursor. Over a line
     * (or a bar, or a stacked band) that series' row is highlighted and a
     * line gets a dot on its point.
     */
    updateTooltip (u, dataIdx) {
      const overEl = u.over;
      const rect = overEl.getBoundingClientRect();
      const hostRect = this.$refs.host.getBoundingClientRect();
      const cursorX = u.cursor.left;
      const cursorY = u.cursor.top;
      if (cursorX == null || cursorX < 0) {
        this.tooltip = null;
        return;
      }

      // the tooltip and dot are placed in the graph's padding box, which the
      // host sits inside of
      const graphRect = this.$el.getBoundingClientRect();
      const offX = rect.left - graphRect.left;
      const offY = rect.top - graphRect.top;
      const xRel = offX + cursorX;
      const flipX = xRel + 12 > hostRect.width * 0.6;
      // the capture starts and annotations here, shown alone or under the values
      const annLines = [...this.capStartLines(cursorX), ...this.annotationLines(u, cursorX)];
      const show = (lines, dot = null) => {
        this.tooltip = {
          x: flipX ? xRel - 12 : xRel + 12,
          y: offY + cursorY - 28,
          flipX,
          dot,
          html: `<div class="graph-tooltip-inner">${lines.join('<br>')}</div>`
        };
      };

      if (dataIdx == null) {
        if (annLines.length) { show(annLines); return; }
        this.tooltip = null;
        return;
      }

      const defs = this.seriesDefsFor(this.graphType);
      const dateOf = (idx) => this.escapeHtml(timezoneDateString(u.data[0][idx] * 1000, this.timezone, false));

      // a series' value here, null when it has none (or, split, an empty
      // bucket that would only crowd the tooltip)
      const valueText = (i, idx = dataIdx) => {
        // a stacked plot holds running totals; the raw values are kept aside
        // (a percent plot keeps the shares in ys and the values in raw)
        const v = this.stack ? (this.stack.raw || this.stack.ys)[i]?.[idx] : u.data[i + 1]?.[idx];
        if (v == null || (this.seriesDefs && v === 0)) { return null; }
        let valStr = commaString(Math.round(v * 100) / 100);
        if (this.stack?.raw) { valStr += ` (${Math.round(this.stack.ys[i][idx] * 10) / 10}%)`; }
        return valStr;
      };
      // a series' value with a swatch of its color and its label; the
      // composite src/dst labels shorten to their short name, a split value
      // is shown whole; the series under the cursor is highlighted
      const chip = (i, valStr, hot) => {
        const cls = hot ? ' class="tt-hit"' : '';
        if (defs.length === 1) { return `<strong${cls}>${valStr}</strong>`; }
        const def = defs[i];
        const label = this.seriesDefs ? def.label : (def.short || def.label);
        return `<span${cls}><span class="tt-swatch" style="background:${def.color}"></span>${this.escapeHtml(label)} <strong>${valStr}</strong></span>`;
      };

      // the series under the cursor gets a dot on its point and its row
      // highlighted; a line hit is of its own bucket, the one its dot is on,
      // so the whole list is of that bucket
      const hit = this.hitSeries(u, dataIdx);
      let hitDef = null;
      let hitDot = null;
      let at = dataIdx;
      if (hit) {
        hitDef = this.drawnReversed ? defs.length - hit.drawn : hit.drawn - 1;
        at = hit.idx ?? dataIdx;
        if (hit.dot) { hitDot = { x: offX + hit.dot.x, y: offY + hit.dot.y, color: defs[hitDef].color }; }
      }

      const chips = [];
      defs.forEach((def, i) => {
        const valStr = valueText(i, at);
        if (valStr != null) { chips.push(chip(i, valStr, i === hitDef)); }
      });
      if (!chips.length) {
        if (annLines.length) { show(annLines); return; }
        this.tooltip = null;
        return;
      }
      // a split timeline lists one series per line; the composite pair fits
      // on one; the annotations here follow
      show([chips.join(this.seriesDefs ? '<br>' : ' · '), dateOf(at), ...annLines], hitDot);
    },
    /**
     * The drawn series (1-based) under the cursor, { drawn, idx, dot } with
     * idx the bucket (dataIdx when absent) and dot the css px of its point
     * for a line, or null over the space
     * between them. A bar, or a band of a stacked area, is under the cursor
     * when it covers it (the frontmost one: drawn last); a line when it
     * passes within LINE_HIT_PX of it (the nearest one). An empty bucket of
     * several series is never hit: they all lie along the bottom.
     */
    hitSeries (u, dataIdx) {
      const n = u.data.length - 1;
      const xs = u.data[0];
      const { left, top: cy } = u.cursor;
      const base = u.valToPos(0, 'y');
      const usable = (i) => u.data[i][dataIdx] != null && (n === 1 || u.data[i][dataIdx] !== 0);

      if (this.seriesType === 'bars') {
        // the bar spans 60% of the gap to its nearest neighbor (uPlot's
        // default bar size), centered on its time
        const x = u.valToPos(xs[dataIdx], 'x');
        const gaps = [xs[dataIdx - 1], xs[dataIdx + 1]].filter(v => v != null).map(v => Math.abs(u.valToPos(v, 'x') - x));
        const half = (gaps.length ? Math.min(...gaps) : u.over.clientWidth) * 0.3;
        if (Math.abs(left - x) > Math.max(half, 1)) { return null; }
        for (let i = n; i >= 1; i--) {
          if (usable(i) && cy >= u.valToPos(u.data[i][dataIdx], 'y') && cy <= base) { return { drawn: i }; }
        }
        return null;
      }

      // where each line crosses the cursor's x, along the straight segment
      // between the buckets on either side of it (in pixels, so a log axis
      // follows the drawn line too)
      let j = dataIdx;
      if (j > 0 && u.valToPos(xs[j], 'x') > left) { j--; }
      const k = Math.min(j + 1, xs.length - 1);
      const xj = u.valToPos(xs[j], 'x');
      const xk = u.valToPos(xs[k], 'x');
      const t = xk === xj ? 0 : Math.min(1, Math.max(0, (left - xj) / (xk - xj)));
      const yAt = (i) => {
        const a = u.data[i][j];
        const b = u.data[i][k];
        if (a == null || b == null) { return null; }
        const ya = u.valToPos(a, 'y');
        return ya + (u.valToPos(b, 'y') - ya) * t;
      };
      const dotOf = (i) => ({ x: u.valToPos(xs[dataIdx], 'x'), y: u.valToPos(u.data[i][dataIdx], 'y') });

      if (this.seriesType === 'area' && this.drawnReversed) {
        for (let i = n; i >= 1; i--) {
          const y = yAt(i);
          if (y != null && usable(i) && cy >= y && cy <= base) { return { drawn: i, dot: dotOf(i) }; }
        }
        return null;
      }

      // the nearest line within LINE_HIT_PX, measured to the segments drawn
      // between the buckets around the cursor (so the steep side of a spike
      // counts too); its point is the end of that segment nearer the cursor
      const px = (i, m) => (u.data[i][m] == null ? null : { x: u.valToPos(xs[m], 'x'), y: u.valToPos(u.data[i][m], 'y') });
      let best = null;
      let bestDist = LINE_HIT_PX;
      for (let i = 1; i <= n; i++) {
        for (let m = Math.max(0, dataIdx - 2); m <= Math.min(xs.length - 2, dataIdx + 1); m++) {
          const p = px(i, m);
          const q = px(i, m + 1);
          if (!p || !q) { continue; }
          const dx = q.x - p.x;
          const dy = q.y - p.y;
          const len2 = dx * dx + dy * dy;
          const f = len2 ? Math.min(1, Math.max(0, ((left - p.x) * dx + (cy - p.y) * dy) / len2)) : 0;
          const dist = Math.hypot(left - (p.x + f * dx), cy - (p.y + f * dy));
          if (dist > bestDist) { continue; }
          const idx = f < 0.5 ? m : m + 1;
          if (n > 1 && u.data[i][idx] === 0) { continue; }
          best = { drawn: i, idx, dot: f < 0.5 ? p : q };
          bestDist = dist;
        }
      }
      return best;
    },
    escapeHtml (s) {
      return String(s).replace(/[&<>"']/g, (c) => ({
        '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;'
      }[c]));
    },
    resize () {
      if (!this.$refs.host) return;
      // Full rebuild rather than plot.setSize: width change also affects how
      // many buckets we aggregate (maxBars depends on drawable px), so the
      // bar count needs to recompute when the container resizes.
      this.rebuild();
    },
    onSelect (u) {
      const sel = u.select;
      if (!sel.width) return;
      const fromSec = u.posToVal(sel.left, 'x');
      const toSec = u.posToVal(sel.left + sel.width, 'x');
      this.$emit('updateTimeRange', {
        startTime: fromSec.toFixed(),
        stopTime: toSec.toFixed()
      });
    },
    /* Public API for parent: pan/zoom controls drive the plot via $ref. */
    panLeft (frac = 0.1) {
      if (!this.plot) return;
      const { min, max } = this.plot.scales.x;
      const delta = (max - min) * frac;
      this.plot.setScale('x', { min: min - delta, max: max - delta });
    },
    panRight (frac = 0.1) {
      if (!this.plot) return;
      const { min, max } = this.plot.scales.x;
      const delta = (max - min) * frac;
      this.plot.setScale('x', { min: min + delta, max: max + delta });
    },
    zoomIn () {
      if (!this.plot) return;
      const { min, max } = this.plot.scales.x;
      const span = max - min;
      const center = (min + max) / 2;
      this.plot.setScale('x', { min: center - span * 0.25, max: center + span * 0.25 });
    },
    zoomOut () {
      if (!this.plot) return;
      const { min, max } = this.plot.scales.x;
      const span = max - min;
      const center = (min + max) / 2;
      this.plot.setScale('x', { min: center - span, max: center + span });
    },
    /** Read current x scale (in seconds). Returns null until the plot mounts. */
    getXRange () {
      if (!this.plot) return null;
      const { min, max } = this.plot.scales.x;
      return { startTime: min.toFixed(), stopTime: max.toFixed() };
    }
  }
};
</script>

<style scoped>
.timeline-graph {
  position: relative;
  width: 100%;
  max-width: 100%;
  /* Controls now live in their own toolbar panel above. Tight top
     padding here, generous bottom margin to separate from the
     sessions table. Right padding keeps the rightmost bar off the
     panel edge. */
  padding: 6px 22px 0 4px;
  margin-bottom: 14px;
  /* Recessed panel: gradient is darker at the top (light hitting the
     rim casts a shadow into the well) and fades to lighter near the
     bottom. Layered inset shadows on all four sides reinforce the
     "sunken into the page" feel. */
  background: linear-gradient(
    180deg,
    rgba(0, 0, 0, 0.10) 0%,
    rgba(0, 0, 0, 0.05) 35%,
    rgba(0, 0, 0, 0.02) 100%
  );
  border-radius: 6px;
  box-shadow:
    inset 0 3px 8px rgba(0, 0, 0, 0.18),
    inset 0 1px 0 rgba(0, 0, 0, 0.22),
    inset 1px 0 2px rgba(0, 0, 0, 0.10),
    inset -1px 0 2px rgba(0, 0, 0, 0.10),
    inset 0 -1px 0 rgba(255, 255, 255, 0.06);
  /* Hard guard against horizontal overflow — kept after the table-clipping
     fix so chart-side overflow (long tooltips, etc.) can't propagate up. */
  overflow: hidden;
  box-sizing: border-box;
}
/* dashboard timeline widget: fill the card instead of the fixed 180px host */
.timeline-graph--fit {
  height: 100%;
  margin-bottom: 0;
}
.timeline-graph--fit .timeline-host {
  height: 100%;
}
.timeline-host {
  width: 100%;
  max-width: 100%;
  height: 180px;
  overflow: hidden;
  box-sizing: border-box;
  /* On mount and on rebuild, fade + grow the canvas in. The animation
     re-fires on each rebuild (uPlot is destroyed + recreated), giving the
     chart a "fresh data" feel on every refresh. */
  animation: timeline-grow 220ms ease-out;
}
@keyframes timeline-grow {
  from { opacity: 0; transform: scaleY(0.92); transform-origin: bottom; }
  to { opacity: 1; transform: scaleY(1); transform-origin: bottom; }
}
/* Selection range glow: when the user drags to select a time window,
   give the highlighted region a neon-yellow outline + soft glow instead
   of uPlot's default flat tint. */
.timeline-graph :deep(.u-select) {
  background: rgba(255, 216, 0, 0.10) !important;
  border: 1px solid rgba(255, 216, 0, 0.7) !important;
  box-shadow: 0 0 12px rgba(255, 216, 0, 0.35), inset 0 0 8px rgba(255, 216, 0, 0.15) !important;
}
/* uPlot renders its wrapper as inline-block; force it to behave like a
   block-level element bound to host width so it can't extend past it. */
.timeline-graph :deep(.uplot) {
  display: block;
  max-width: 100%;
}
.timeline-tooltip {
  position: absolute;
  pointer-events: none;
  z-index: 5;
  /* the theme's surface and text, so it reads in light and dark; each series
     is named in the text color beside a swatch of its own */
  background: rgb(var(--v-theme-surface));
  color: rgb(var(--v-theme-on-surface));
  border: 1px solid rgba(var(--v-theme-on-surface), 0.2);
  box-shadow: 0 2px 8px rgba(0, 0, 0, 0.25);
  padding: 3px 6px;
  font-size: 11px;
  line-height: 1.35;
  border-radius: 3px;
  white-space: nowrap;
}
.timeline-tooltip :deep(.tt-swatch) {
  display: inline-block;
  width: 8px;
  height: 8px;
  margin-right: 4px;
  border-radius: 2px;
  vertical-align: baseline;
}
/* the row of the series under the cursor */
.timeline-tooltip :deep(.tt-hit) {
  display: inline-block;
  margin: 0 -3px;
  padding: 0 3px;
  border-radius: 2px;
  background: rgba(var(--v-theme-on-surface), 0.14);
  font-weight: 600;
}
/* the point of the line under the cursor */
.timeline-dot {
  position: absolute;
  pointer-events: none;
  z-index: 4;
  width: 10px;
  height: 10px;
  margin: -5px 0 0 -5px;
  box-sizing: border-box;
  border: 2px solid;
  border-radius: 50%;
  background: rgb(var(--v-theme-surface));
  /* an outline, so the ring shows on a filled band of its own color */
  box-shadow: 0 0 0 1px rgba(var(--v-theme-on-surface), 0.7);
}
/* When the cursor is past the chart's mid-right, flip the tooltip so it
   grows to the LEFT of the cursor instead of to the right. */
.timeline-tooltip.flip-x {
  transform: translateX(-100%) translateX(-24px);
}
.timeline-tooltip :deep(.graph-tooltip-inner) {
  line-height: 1.4;
}
</style>
