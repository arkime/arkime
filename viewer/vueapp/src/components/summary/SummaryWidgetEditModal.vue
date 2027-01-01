<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <v-dialog
    :model-value="show"
    max-width="700"
    @update:model-value="(val) => { if (!val) $emit('close'); }">
    <v-card density="compact">
      <v-card-title>
        {{ pageGraph ? $t('spigraph.settings.title') : graphOnly ? $t('settings.graphs.editGraph') : $t('sessions.summary.editWidget') }}
      </v-card-title>
      <v-card-text>
        <!-- Visualization type leads: it decides which inputs below apply -->
        <v-select
          v-model="form.viewMode"
          :items="viewModeItems"
          :label="$t('sessions.summary.widget.viewMode')"
          density="compact"
          variant="outlined"
          hide-details
          class="mb-3" />

        <!-- start from a saved graph: fills everything below from it -->
        <v-select
          v-if="!staticMode && !navMode && !controlMode && !graphOnly && savedGraphItems.length"
          v-model="savedGraphId"
          :items="savedGraphItems"
          :label="$t('sessions.summary.widget.loadGraph')"
          density="compact"
          variant="outlined"
          hide-details
          clearable
          class="mb-3"
          @update:model-value="applySavedGraph" />

        <!-- text widget: just a title and the text; navigation: the title alone -->
        <template v-if="staticMode || navMode">
          <div class="arkime-input-group arkime-input-group--fluid mb-3">
            <span class="arkime-input-label">
              {{ $t('sessions.summary.widget.title') }}
            </span>
            <input
              v-model="form.title"
              type="text"
              class="arkime-input-control"
              :placeholder="titlePlaceholder">
          </div>
          <v-textarea
            v-if="staticMode"
            v-model="form.text"
            :label="$t('sessions.summary.widget.text')"
            :placeholder="$t('sessions.summary.widget.textHint')"
            :maxlength="MAX_TEXT"
            rows="6"
            auto-grow
            density="compact"
            variant="outlined"
            hide-details
            class="mb-3" />
        </template>

        <!-- connections is an ordered src -> dst pair, so each end gets its own
             picker over its own list (ip.dst:port only resolves as a destination) -->
        <template v-else-if="fieldPair">
          <div class="arkime-input-group arkime-input-group--fluid mb-3">
            <span
              id="widgetSrcField"
              class="arkime-input-label cursor-help">
              {{ $t('common.source') }}<sup>*</sup>
              <v-tooltip activator="#widgetSrcField">
                {{ $t(flowMapMode ? 'sessions.summary.widget.flowSrcTip' : 'connections.sourceFieldTip') }}
              </v-tooltip>
            </span>
            <ArkimeFieldTypeahead
              :fields="srcFields"
              :initial-value="pairFriendlyName(0)"
              @field-selected="(f) => onPairFieldSelected(0, f)" />
          </div>
          <div class="arkime-input-group arkime-input-group--fluid mb-3">
            <span
              id="widgetDstField"
              class="arkime-input-label cursor-help">
              {{ $t('common.destination') }}<sup>*</sup>
              <v-tooltip activator="#widgetDstField">
                {{ $t(flowMapMode ? 'sessions.summary.widget.flowDstTip' : 'connections.dstFieldTip') }}
              </v-tooltip>
            </span>
            <ArkimeFieldTypeahead
              :fields="dstFields"
              :initial-value="pairFriendlyName(1)"
              @field-selected="(f) => onPairFieldSelected(1, f)" />
          </div>
        </template>

        <!-- Field selector: a chips multi-select (up to the type's max) for pie/
             treemap/table/intersection, otherwise a single typeahead. Grayed for
             session types. -->
        <div
          v-else-if="!gaugeMode"
          class="arkime-input-group arkime-input-group--fluid mb-3"
          :class="{ 'input-disabled': !needsField && !optionalField, 'input-group-chips': multiField }">
          <span
            id="widgetField"
            class="arkime-input-label"
            :class="{ 'cursor-help': optionalField }">
            {{ listMode ? $t('sessions.summary.widget.columns') : multiField ? $t('sessions.summary.widget.fields') : $t(optionalField ? 'sessions.summary.widget.fieldOptional' : 'sessions.summary.widget.field') }}<sup v-if="needsField">*</sup>
            <v-tooltip
              v-if="optionalField"
              activator="#widgetField">
              {{ $t('sessions.summary.widget.fieldOptionalHint') }}
            </v-tooltip>
          </span>
          <v-autocomplete
            v-if="multiField"
            v-model="form.fields"
            :items="fieldItems"
            :placeholder="$t('sessions.summary.widget.fieldsHint', { count: maxFields })"
            multiple
            chips
            closable-chips
            density="compact"
            variant="outlined"
            hide-details
            auto-select-first />
          <!-- map: geo fields only -->
          <ArkimeFieldTypeahead
            v-else-if="geoMode"
            :fields="geoFields"
            :initial-value="fieldFriendlyName"
            @field-selected="onFieldSelected" />
          <ArkimeFieldTypeahead
            v-else
            :fields="usableFields"
            :initial-value="fieldFriendlyName"
            @field-selected="onFieldSelected" />
          <v-btn
            v-if="optionalField && form.field"
            variant="text"
            size="small"
            icon
            :title="$t('common.clear')"
            @click="onFieldSelected(null)">
            <v-icon icon="mdi-close" />
          </v-btn>
        </div>

        <!-- Title override (a saved graph has a name instead) -->
        <div
          v-if="!staticMode && !navMode && !graphOnly"
          class="arkime-input-group arkime-input-group--fluid mb-3">
          <span class="arkime-input-label">
            {{ $t('sessions.summary.widget.title') }}
          </span>
          <input
            v-model="form.title"
            type="text"
            class="arkime-input-control"
            :placeholder="titlePlaceholder">
        </div>

        <!-- control: how it picks, the variable its picks set, and whether
             they filter every widget -->
        <div
          v-if="controlMode"
          class="d-flex flex-wrap align-center gap-3 mb-3">
          <v-select
            v-model="form.controlType"
            :items="controlTypeItems"
            :label="$t('sessions.summary.widget.controlType')"
            density="compact"
            variant="outlined"
            hide-details
            style="min-width: 160px" />
          <div
            class="arkime-input-group"
            style="min-width: 240px">
            <span
              id="widgetVariable"
              class="arkime-input-label cursor-help">
              {{ $t('sessions.summary.widget.variable') }}
              <v-tooltip
                activator="#widgetVariable"
                max-width="360">
                {{ $t('sessions.summary.widget.variableTip', { ref: variableRef }) }}
              </v-tooltip>
            </span>
            <input
              v-model="form.variable"
              type="text"
              class="arkime-input-control"
              spellcheck="false"
              maxlength="40"
              :placeholder="variablePlaceholder">
          </div>
          <span id="widgetApplyAll">
            <v-checkbox
              v-model="form.applyAll"
              :label="$t('sessions.summary.widget.applyAll')"
              density="compact"
              hide-details />
            <v-tooltip
              activator="#widgetApplyAll"
              max-width="360">
              {{ $t('sessions.summary.widget.applyAllTip', { ref: variableRef }) }}
            </v-tooltip>
          </span>
        </div>

        <div
          v-if="!staticMode && !navMode && !controlMode"
          class="d-flex flex-wrap gap-3 mb-3">
          <!-- Metric basis: Sessions count, or numeric field(s) aggregated per
               value. Tables take several metric columns + a sort-by; charts one. -->
          <template v-if="multiMetric">
            <v-autocomplete
              v-model="form.metrics"
              :items="metricItems"
              :label="$t('sessions.summary.widget.metrics')"
              :disabled="!metricEnabled"
              multiple
              chips
              closable-chips
              density="compact"
              variant="outlined"
              hide-details
              auto-select-first
              style="min-width: 260px" />
            <v-select
              v-model="form.sortMetric"
              :items="sortByItems"
              :label="$t('sessions.summary.widget.sortBy')"
              :disabled="!metricEnabled"
              density="compact"
              variant="outlined"
              hide-details
              style="min-width: 160px" />
          </template>
          <!-- combo / scatter: one metric per named slot (bars and line, or
               x, y and bubble size) -->
          <template v-else-if="slots">
            <v-autocomplete
              v-for="(slot, i) in slots"
              :key="slot.key"
              :model-value="slotValues[i]"
              :items="slot.optional ? optionalMetricItems : metricItems"
              :label="$t(`sessions.summary.widget.metricSlot-${slot.key}`)"
              density="compact"
              variant="outlined"
              hide-details
              auto-select-first
              style="min-width: 180px"
              @update:model-value="(v) => setSlot(i, v)" />
          </template>
          <!-- box plot: the numeric metric whose spread is drawn, and what
               ranks the values (their sessions, or an aggregation of it) -->
          <template v-else-if="boxMode">
            <v-autocomplete
              v-model="boxMetricValue"
              :items="metricFields"
              :label="$t('sessions.summary.widget.metric')"
              density="compact"
              variant="outlined"
              hide-details
              auto-select-first
              style="min-width: 200px" />
            <span
              id="widgetBoxRank"
              style="min-width: 200px">
              <v-select
                v-model="boxRankValue"
                :items="boxRankItems"
                :label="$t('sessions.summary.widget.rankBy')"
                density="compact"
                variant="outlined"
                hide-details />
              <v-tooltip
                activator="#widgetBoxRank"
                max-width="360">
                {{ $t('sessions.summary.widget.rankByTip') }}
              </v-tooltip>
            </span>
          </template>
          <v-autocomplete
            v-else
            v-model="form.metricType"
            :items="metricItems"
            :label="$t('sessions.summary.widget.metric')"
            :disabled="!metricEnabled"
            density="compact"
            variant="outlined"
            hide-details
            auto-select-first
            style="min-width: 200px" />
          <!-- How the metric field(s) combine per value: any aggregation on the
               summary-endpoint modes, a sum or a percentile on the timeline and
               heatmap; it means nothing for the session count -->
          <span
            v-if="aggEnabled"
            id="widgetMetricAgg"
            style="min-width: 140px">
            <v-select
              v-model="form.metricAgg"
              :items="aggItems"
              :label="$t('sessions.summary.widget.metricAgg')"
              :disabled="!aggApplies"
              density="compact"
              variant="outlined"
              hide-details />
            <v-tooltip activator="#widgetMetricAgg">
              {{ $t('sessions.summary.widget.metricAggTip') }}
            </v-tooltip>
          </span>
        </div>

        <!-- metric without a field: a trend line of the metric under the number;
             a one field table: one in each row -->
        <label
          v-if="sparklineEnabled"
          class="arkime-input-group cursor-pointer mb-3">
          <span class="arkime-input-label">
            <input
              v-model="form.sparkline"
              type="checkbox"
              class="arkime-check-input me-2">
            {{ $t('sessions.summary.widget.sparkline') }}
          </span>
          <v-tooltip activator="parent">
            {{ $t(sparklineTable ? 'sessions.summary.widget.sparklineTableTip' : 'sessions.summary.widget.sparklineTip') }}
          </v-tooltip>
        </label>

        <!-- a gauge or a metric's single number as a percentage of the metric
             over another search (every session the page searches for none) -->
        <div
          v-if="percentEnabled"
          id="widgetPercent"
          class="d-flex flex-wrap align-center gap-3 mb-3">
          <label class="arkime-input-group cursor-pointer">
            <span class="arkime-input-label">
              <input
                v-model="form.percent"
                type="checkbox"
                class="arkime-check-input me-2">
              {{ $t('sessions.summary.widget.percent') }}
            </span>
          </label>
          <div
            v-if="form.percent"
            class="arkime-input-group arkime-input-group--fluid flex-grow-1">
            <span class="arkime-input-label">
              {{ $t('sessions.summary.widget.percentOf') }}
            </span>
            <input
              v-model="form.percentOf"
              type="text"
              class="arkime-input-control"
              spellcheck="false"
              :placeholder="$t('sessions.summary.widget.percentOfAll')">
          </div>
          <v-tooltip activator="#widgetPercent">
            {{ $t('sessions.summary.widget.percentTip') }}
          </v-tooltip>
        </div>

        <!-- gauge: its shape, its track's full value and the thresholds that
             color it; metric: its progress bar's full value and its levels -->
        <div
          v-if="gaugeMode || levelsMode"
          id="widgetGauge"
          class="d-flex flex-wrap gap-3 mb-3">
          <v-select
            v-if="gaugeMode"
            v-model="form.gaugeShape"
            :items="gaugeShapeItems"
            :label="$t('sessions.summary.widget.gaugeShape')"
            density="compact"
            variant="outlined"
            hide-details
            style="min-width: 160px" />
          <v-text-field
            v-if="(gaugeMode || progressMode) && !percentOn"
            v-model.number="form.gaugeMax"
            type="number"
            min="0"
            :label="$t('sessions.summary.widget.gaugeMax')"
            density="compact"
            variant="outlined"
            hide-details
            style="min-width: 140px" />
          <v-text-field
            v-model.number="form.gaugeWarn"
            type="number"
            min="0"
            :label="$t('sessions.summary.widget.gaugeWarn')"
            density="compact"
            variant="outlined"
            hide-details
            style="min-width: 140px" />
          <v-text-field
            v-model.number="form.gaugeCrit"
            type="number"
            min="0"
            :label="$t('sessions.summary.widget.gaugeCrit')"
            density="compact"
            variant="outlined"
            hide-details
            style="min-width: 140px" />
          <v-tooltip activator="#widgetGauge">
            {{ $t(gaugeMode ? 'sessions.summary.widget.gaugeTip' : progressMode ? 'sessions.summary.widget.progressTip' : 'sessions.summary.widget.levelsTip') }}
          </v-tooltip>
        </div>

        <!-- an unsplit timeline or a metric's number beside the same window
             earlier (an hour, a day, a week or four weeks) -->
        <div
          v-if="compareEnabled"
          id="widgetCompare"
          class="d-flex flex-wrap gap-3 mb-3">
          <v-select
            v-model="form.compare"
            :items="compareItems"
            :label="$t('sessions.summary.widget.compare')"
            density="compact"
            variant="outlined"
            hide-details
            style="min-width: 200px" />
          <v-tooltip activator="#widgetCompare">
            {{ $t(form.viewMode === 'connections' ? 'sessions.summary.widget.compareConnectionsTip' : 'sessions.summary.widget.compareTip') }}
          </v-tooltip>
        </div>

        <!-- a movers table: every change, or only new or gone values -->
        <div
          v-if="moversMode"
          id="widgetMoversShow"
          class="d-flex flex-wrap gap-3 mb-3">
          <v-select
            v-model="form.moversShow"
            :items="moversShowItems"
            :label="$t('sessions.summary.widget.moversShow')"
            density="compact"
            variant="outlined"
            hide-details
            style="min-width: 200px" />
          <v-tooltip activator="#widgetMoversShow">
            {{ $t('sessions.summary.widget.moversShowTip') }}
          </v-tooltip>
        </div>

        <!-- a timeline's values per second, a moving average or a running
             total (a saved graph has none) -->
        <div
          v-if="seriesMathEnabled && !graphOnly"
          id="widgetSeriesMath"
          class="d-flex flex-wrap gap-3 mb-3">
          <v-select
            v-model="form.seriesMath"
            :items="seriesMathItems"
            :label="$t('sessions.summary.widget.seriesMath')"
            density="compact"
            variant="outlined"
            hide-details
            style="min-width: 200px" />
          <v-tooltip activator="#widgetSeriesMath">
            {{ $t('sessions.summary.widget.seriesMathTip', { buckets: MOVING_AVG_BUCKETS }) }}
          </v-tooltip>
        </div>

        <!-- a timeline's notes and searches drawn over it -->
        <AnnotationsEditor
          v-if="timelineSplit && !graphOnly"
          v-model="form.annotations"
          :default-time="annotationDefaultTime" />

        <!-- split by a second field: a bar's stacked/grouped segments, one
             small pie per split value, or one timeline series per value -->
        <div
          v-if="splitEnabled"
          class="d-flex flex-wrap gap-3 mb-3 align-center">
          <div
            class="arkime-input-group arkime-input-group--fluid flex-grow-1"
            style="min-width: 220px">
            <span
              id="widgetSplitField"
              class="arkime-input-label cursor-help">
              {{ $t('sessions.summary.widget.splitField') }}
              <v-tooltip activator="#widgetSplitField">
                {{ $t(barSplit ? 'sessions.summary.widget.splitFieldTip' : timelineSplit ? (areaMode ? 'sessions.summary.widget.splitAreaTip' : 'sessions.summary.widget.splitTimelineTip') : timeOfDaySplit ? 'sessions.summary.widget.splitTimeOfDayTip' : waffleSplit ? 'sessions.summary.widget.splitWaffleTip' : 'sessions.summary.widget.splitPieTip') }}
              </v-tooltip>
            </span>
            <ArkimeFieldTypeahead
              :fields="splitFields"
              :initial-value="splitFieldFriendlyName"
              @field-selected="onSplitFieldSelected" />
            <v-btn
              v-if="form.splitField"
              variant="text"
              size="small"
              icon
              :title="$t('common.clear')"
              @click="form.splitField = ''">
              <v-icon icon="mdi-close" />
            </v-btn>
          </div>
          <v-select
            v-model="form.splitLength"
            :items="splitLengthItems"
            :label="$t(barSplit ? 'sessions.summary.widget.splitLength' : timelineSplit ? 'sessions.summary.widget.splitSeries' : timeOfDaySplit ? 'sessions.summary.widget.splitGrids' : waffleSplit ? 'sessions.summary.widget.splitWaffles' : 'sessions.summary.widget.splitPies')"
            :disabled="!form.splitField"
            density="compact"
            variant="outlined"
            hide-details
            style="min-width: 120px" />
          <v-select
            v-if="barSplit"
            v-model="form.barMode"
            :items="barModeItems"
            :label="$t('sessions.summary.widget.barMode')"
            :disabled="!form.splitField || !additiveMetric"
            density="compact"
            variant="outlined"
            hide-details
            style="min-width: 120px" />
          <v-select
            v-if="timelineSplit"
            v-model="timelineDrawAs"
            :items="areaMode ? areaDrawAsItems : drawAsItems"
            :label="$t('sessions.summary.widget.seriesMode')"
            :disabled="!form.splitField"
            density="compact"
            variant="outlined"
            hide-details
            style="min-width: 140px" />
        </div>

        <!-- how a bar chart, timeline, scatter or box plot is drawn -->
        <div
          v-if="barSplit || timelineSplit || scatterMode || boxMode"
          class="d-flex flex-wrap gap-3 mb-3">
          <v-select
            v-if="barSplit || boxMode"
            v-model="form.orientation"
            :items="orientationItems"
            :label="$t('sessions.summary.widget.orientation')"
            density="compact"
            variant="outlined"
            hide-details
            style="min-width: 140px" />
          <v-select
            v-if="timelineSplit && !areaMode && !form.splitField"
            v-model="form.seriesType"
            :items="seriesTypeItems"
            :label="$t('sessions.summary.widget.seriesMode')"
            density="compact"
            variant="outlined"
            hide-details
            style="min-width: 140px" />
          <v-select
            v-if="timelineSplit || scatterMode || boxMode"
            v-model="form.yScale"
            :items="yScaleItems"
            :label="$t(scatterMode || boxMode ? 'sessions.summary.widget.scale' : 'sessions.summary.widget.yScale')"
            density="compact"
            variant="outlined"
            hide-details
            style="min-width: 140px" />
        </div>

        <div
          v-if="!staticMode && !navMode"
          class="d-flex flex-wrap gap-3 mb-3">
          <!-- Data limit (Top/Bottom N, or a session sample for connections) -->
          <!-- sessions list: stop time or one of its columns -->
          <v-select
            v-if="listMode"
            v-model="form.sortField"
            :items="sortItems"
            :label="$t('sessions.summary.widget.sortBy')"
            density="compact"
            variant="outlined"
            hide-details
            style="min-width: 180px" />

          <v-select
            v-model="form.length"
            :items="lengthItems"
            :label="$t(listMode ? 'sessions.summary.widget.rows' : sampleSize ? 'sessions.summary.widget.sampleSize' : 'sessions.summary.widget.limit')"
            :disabled="!lengthEnabled"
            density="compact"
            variant="outlined"
            hide-details
            style="min-width: 140px" />

          <!-- numeric field: ranges of a fixed width instead of one bucket per value -->
          <span
            v-if="bucketEnabled"
            id="widgetBucketInterval">
            <v-text-field
              v-model.number="form.bucketInterval"
              type="number"
              min="0"
              :label="$t('sessions.summary.widget.bucketInterval')"
              density="compact"
              variant="outlined"
              hide-details
              style="min-width: 140px" />
            <v-tooltip activator="#widgetBucketInterval">
              {{ $t('sessions.summary.widget.bucketIntervalTip') }}
            </v-tooltip>
          </span>

          <!-- connection circle: the field its arcs are colored by -->
          <div
            v-if="circleMode"
            class="arkime-input-group arkime-input-group--fluid flex-grow-1"
            style="min-width: 220px">
            <span class="arkime-input-label">
              {{ $t('sessions.summary.widget.colorField') }}
            </span>
            <ArkimeFieldTypeahead
              :fields="colorFields"
              :initial-value="colorFieldFriendlyName"
              @field-selected="onColorFieldSelected" />
            <v-btn
              v-if="form.colorField"
              variant="text"
              size="small"
              icon
              :title="$t('common.clear')"
              @click="form.colorField = ''">
              <v-icon icon="mdi-close" />
            </v-btn>
          </div>

          <v-select
            v-if="circleMode"
            v-model="form.maxNodes"
            :items="circleMaxItems"
            :label="$t('sessions.summary.widget.maxNodes')"
            density="compact"
            variant="outlined"
            hide-details
            style="min-width: 120px" />

          <!-- connection tree: the value it starts from and how many hops it draws -->
          <span
            v-if="treeMode"
            id="widgetTreeRoot">
            <v-text-field
              v-model="form.treeRoot"
              :label="$t('sessions.summary.widget.treeRoot')"
              :placeholder="$t('sessions.summary.widget.treeRootAuto')"
              density="compact"
              variant="outlined"
              hide-details
              style="min-width: 180px" />
            <v-tooltip activator="#widgetTreeRoot">
              {{ $t('sessions.summary.widget.treeRootTip') }}
            </v-tooltip>
          </span>
          <v-select
            v-if="treeMode"
            v-model="form.treeDepth"
            :items="treeDepthItems"
            :label="$t('sessions.summary.widget.treeDepth')"
            density="compact"
            variant="outlined"
            hide-details
            style="min-width: 100px" />

          <!-- Order (direction) — only for the modes whose fetch passes one -->
          <v-select
            v-if="orderEnabled"
            v-model="form.order"
            :items="orderItems"
            :label="$t('sessions.summary.widget.order')"
            density="compact"
            variant="outlined"
            hide-details
            style="min-width: 120px" />

          <!-- what the order ranks by: the metric (Top/Bottom N), or the
               field's own value (the N smallest or largest names/numbers) -->
          <v-select
            v-if="orderEnabled && !listMode"
            v-model="form.orderBy"
            :items="orderByItems"
            :label="$t('sessions.summary.widget.orderBy')"
            density="compact"
            variant="outlined"
            hide-details
            style="min-width: 140px" />

          <!-- pie: a gray slice for what falls outside the top N (only a count
               or a sum adds up to a whole) -->
          <span
            v-if="otherEnabled"
            id="widgetOther">
            <v-checkbox
              v-model="form.other"
              :label="$t('sessions.summary.widget.showOther')"
              :disabled="!additiveMetric"
              density="compact"
              hide-details />
            <v-tooltip activator="#widgetOther">
              {{ $t('sessions.summary.widget.showOtherTip') }}
            </v-tooltip>
          </span>
        </div>

        <div
          v-if="!graphOnly"
          class="d-flex flex-wrap gap-3 mb-3">
          <!-- Width -->
          <v-select
            v-model="form.width"
            :items="widthItems"
            :label="$t('sessions.summary.widget.width')"
            density="compact"
            variant="outlined"
            hide-details
            style="min-width: 150px" />

          <!-- Height -->
          <v-select
            v-model="form.height"
            :items="heightItems"
            :label="$t('sessions.summary.widget.height')"
            density="compact"
            variant="outlined"
            hide-details
            style="min-width: 150px" />
        </div>

        <!-- Local filter: optional saved View + expression (combined with AND, on
             top of the global search). Disabled for session-wide widgets, which
             always describe the whole result set. -->
        <v-select
          v-if="viewsSupported && !staticMode && !navMode && !pageGraph"
          v-model="form.view"
          :items="viewItems"
          :label="$t('sessions.summary.widget.localView')"
          :disabled="!localFilterEnabled"
          density="compact"
          variant="outlined"
          hide-details
          class="mb-3">
          <template #append-item>
            <v-list-item
              v-if="!hasViews"
              disabled
              class="text-caption text-medium-emphasis">
              {{ $t('sessions.summary.widget.noViewsHint') }}
            </v-list-item>
          </template>
        </v-select>

        <div
          v-if="!staticMode && !navMode && !pageGraph"
          class="arkime-input-group arkime-input-group--fluid mb-1"
          :class="{ 'input-disabled': !localFilterEnabled }">
          <span
            id="widgetExpression"
            class="arkime-input-label cursor-help">
            {{ $t('sessions.summary.widget.localFilter') }}
            <v-tooltip activator="#widgetExpression">
              {{ $t('sessions.summary.widget.localFilterTip') }}
            </v-tooltip>
          </span>
          <input
            v-model="form.expression"
            type="text"
            class="arkime-input-control"
            spellcheck="false"
            :disabled="!localFilterEnabled"
            placeholder="protocols == tls">
        </div>

        <slot name="extra" />

        <!-- Error message -->
        <v-alert
          v-if="error"
          type="error"
          variant="tonal"
          density="compact"
          class="mt-2 mb-0">
          {{ error }}
        </v-alert>
      </v-card-text>
      <v-card-actions>
        <div class="w-100 d-flex justify-space-between">
          <v-btn
            color="error"
            variant="flat"
            size="large"
            @click="$emit('close')">
            <v-icon
              icon="mdi-close"
              class="me-1" />
            {{ $t('common.cancel') }}
          </v-btn>
          <v-btn
            color="success"
            variant="flat"
            size="large"
            @click="save">
            <v-icon
              icon="mdi-check"
              class="me-1" />
            {{ $t('common.apply') }}
          </v-btn>
        </div>
      </v-card-actions>
    </v-card>
  </v-dialog>
</template>

<script setup>
import { ref, computed, watch } from 'vue';
import { useStore } from 'vuex';
import { useRoute } from 'vue-router';
import { useI18n } from 'vue-i18n';
import { sortLocale } from '@common/i18nHelpers.js';
import ArkimeFieldTypeahead from '../utils/FieldTypeahead.vue';
import { CIRCLE_MAX_NODES, DEFAULT_CIRCLE_MAX_NODES } from './widgets/connectionCircle';
import FieldService from '../search/FieldService';
import { createShareableService } from '../users/ShareableService';
import { metricIsAdditive, fieldIsAggregatable, circleColorFieldUsable, circleColorDbField, metricLabel, isNumericField } from './widgets/widgetData';
import { hasMetric, hasMetricAgg, hasLength, hasOrder, isSampleSize, lengthOptions, defaultLength, fieldCountLimits, fieldUsableBy, isFieldPair, isFieldMode, isGeoFieldMode, isOptionalFieldMode, isStaticMode, isNavMode, isGaugeMode, allowsBucketInterval, allowsMultiField, allowsMultiMetric, allowsSplit, allowsOther, isListMode, hasLocalFilter, METRIC_AGGS, SPLIT_LENGTHS, BAR_MODES, BAR_ORIENTATIONS, SERIES_TYPES, Y_SCALES, VIEW_MODE_LABEL_KEYS, isTreeMode, TREE_DEPTHS, DEFAULT_TREE_DEPTH, isTimelineMode, metricSlots, slotMetrics, metricAggsFor, isControlMode, allowsCompare, hasLevels, COMPARES, GAUGE_SHAPES, isBoxMode, boxMetric, boxRank, DEFAULT_BOX_METRIC, isFlowMapMode, isGeoField, isPercentileAgg, isMoversMode, MOVERS_SHOWS, allowsPercent, mergesClusters } from './widgets/viewModes';
import { SERIES_MATHS, MOVING_AVG_BUCKETS } from './widgets/seriesMath';
import { defaultVariableName, VARIABLE_NAME_RE, CONTROL_TYPES } from './widgets/dashboardVariables';
import { GRAPH_VIEW_MODES, graphFromWidget, nonNeg } from './dashboardConfig';
import { columnSortDbField, fieldHasColumn } from './widgets/sessionsWidgetData';
import { MAX_TEXT } from './widgets/miniMarkdown';
import AnnotationsEditor from './widgets/AnnotationsEditor.vue';
import { annotationsFromRows, annotationRows } from './widgets/timelineAnnotations';
import { noteTimeText, parseNoteTime } from './widgets/annotationTime';

const GraphService = createShareableService('spigraphConfig');

const store = useStore();
const route = useRoute();
const { t, locale } = useI18n();

const props = defineProps({
  show: {
    type: Boolean,
    default: false
  },
  widget: {
    type: Object,
    default: () => null
  },
  // editing a saved graph (settings page): only the graph view modes, no layout
  graphOnly: {
    type: Boolean,
    default: false
  },
  // the graph SPI Graph is showing: its filter is the page's search and view
  pageGraph: {
    type: Boolean,
    default: false
  },
  // the variables the dashboard's other controls set (a control can't reuse one)
  takenVariables: {
    type: Array,
    default: () => []
  }
});

const emit = defineEmits(['close', 'save']);

const error = ref('');

const blankForm = () => ({
  id: undefined,
  field: '',
  fields: [],
  title: '',
  viewMode: 'bar',
  metricType: 'sessions',
  metrics: [],
  metricAgg: 'sum',
  sortMetric: 'sessions',
  splitField: '',
  splitLength: 5,
  barMode: 'stacked',
  orientation: 'vertical',
  seriesType: 'bars',
  yScale: 'linear',
  sparkline: false,
  bucketInterval: 0,
  gaugeMax: 0,
  gaugeShape: 'arc',
  gaugeWarn: 0,
  gaugeCrit: 0,
  percent: false,
  percentOf: '',
  compare: '',
  moversShow: 'all',
  seriesMath: '',
  annotations: [], // the editor's rows (AnnotationsEditor), not the widget's
  other: false,
  text: '',
  treeRoot: '',
  colorField: '',
  maxNodes: DEFAULT_CIRCLE_MAX_NODES,
  treeDepth: DEFAULT_TREE_DEPTH,
  length: 20,
  order: 'desc',
  orderBy: 'value',
  sortField: '',
  variable: '',
  applyAll: true,
  controlType: 'list',
  width: 2,
  height: 3,
  expression: '',
  view: ''
});

const form = ref(blankForm());

// Field list (includes the special summary fields Src or Dst IP / Dst IP:Dst Port)
const fields = computed(() => FieldService.addSummarySpecialFields(store.state.fieldsArr || []));

const fieldFriendlyName = computed(() => {
  if (!form.value.field) { return ''; }
  return FieldService.getField(form.value.field, true)?.friendlyName || form.value.field;
});

// how many fields the chosen type takes: up to 7 for the nested/side-by-side
// types, [2,2] for the connections source + destination pair
const multiField = computed(() => allowsMultiField(form.value.viewMode));
const minFields = computed(() => fieldCountLimits(form.value.viewMode)[0]);
const maxFields = computed(() => fieldCountLimits(form.value.viewMode)[1]);
// only offer fields the chosen view mode's endpoint can actually resolve, so a
// pick can't fail later inside Elasticsearch (see fieldUsableBy)
const usableFields = computed(() => fields.value.filter(f => fieldUsableBy(form.value.viewMode, f)));
// connections: an ordered pair, so each end filters the list for its own position
const fieldPair = computed(() => isFieldPair(form.value.viewMode));
// flow map: the pair is a source and a destination country field
const flowMapMode = computed(() => isFlowMapMode(form.value.viewMode));
const srcFields = computed(() => fields.value.filter(f => fieldUsableBy(form.value.viewMode, f, 'src')));
const dstFields = computed(() => fields.value.filter(f => fieldUsableBy(form.value.viewMode, f, 'dst')));
const pairFriendlyName = (i) => {
  const exp = form.value.fields?.[i];
  return exp ? (FieldService.getField(exp, true)?.friendlyName || exp) : '';
};
// keep both slots present so an unset end stays an empty string rather than a
// hole that would make fields.length look complete
const onPairFieldSelected = (i, field) => {
  const next = [form.value.fields?.[0] || '', form.value.fields?.[1] || ''];
  next[i] = field?.exp || '';
  form.value.fields = next;
};
// a sessions list's columns are the Sessions page's: real fields, text ones
// included, without the summary's Src or Dst IP / Dst IP:Port aggregation fields
// (the same test the widget renders its cells by)
const columnFields = computed(() => (store.state.fieldsArr || []).filter(fieldHasColumn));
const fieldItems = computed(() => (listMode.value ? columnFields.value : usableFields.value)
  .map(f => ({ title: f.friendlyName || f.exp, value: f.exp })));

// Capability flags drive which inputs are enabled for the chosen visualization type
const fieldMode = computed(() => isFieldMode(form.value.viewMode));
// the map takes a single geo field (country/*.geo) rather than a general field
const geoMode = computed(() => isGeoFieldMode(form.value.viewMode));
// sessions list: its fields are columns, its order a sort direction
const listMode = computed(() => isListMode(form.value.viewMode));
// a field selection is required by the general field-bound, geo (map) and list types
const needsField = computed(() => fieldMode.value || geoMode.value || listMode.value);
// a sessions list sorts by stop time or by one of its own sortable columns
const sortItems = computed(() => [
  { title: t('sessions.summary.widget.sortStopTime'), value: '' },
  ...(form.value.fields || [])
    .map(exp => FieldService.getField(exp, true))
    .filter(f => f && columnSortDbField(f))
    .map(f => ({ title: f.friendlyName || f.exp, value: f.exp }))
]);
// dropping the sorted column falls back to stop time
watch(sortItems, (items) => {
  if (!items.some(i => i.value === form.value.sortField)) { form.value.sortField = ''; }
});
// metric: a field splits the number per top value but isn't required
const optionalField = computed(() => isOptionalFieldMode(form.value.viewMode));
// text: no data inputs at all
const staticMode = computed(() => isStaticMode(form.value.viewMode));
// navigation: no data inputs either, just a title
const navMode = computed(() => isNavMode(form.value.viewMode));
// gauge: one metric over the result set, no field, plus a maximum and thresholds
const gaugeMode = computed(() => isGaugeMode(form.value.viewMode));
// the other types with warning / critical levels (colors, reference lines)
const levelsMode = computed(() => !gaugeMode.value && hasLevels(form.value.viewMode));
// a metric's maximum draws a progress bar under each number
const progressMode = computed(() => form.value.viewMode === 'metric');
// an unsplit timeline or a metric's single number can show an earlier window
const compareEnabled = computed(() => allowsCompare({ viewMode: form.value.viewMode, field: form.value.field, splitField: form.value.splitField }));
// a timeline's series math; a percentile per bucket has none
const seriesMathEnabled = computed(() => isTimelineMode(form.value.viewMode) && !isPercentileAgg(form.value.metricAgg));
const seriesMathItems = computed(() => [
  { title: t('sessions.summary.widget.seriesMathNone'), value: '' },
  ...SERIES_MATHS.map(m => ({ title: t(`sessions.summary.widget.seriesMath-${m}`), value: m }))
]);
const controlTypeItems = computed(() => CONTROL_TYPES.map(c => ({ title: t(`sessions.summary.widget.controlType-${c}`), value: c })));
// a movers table always compares (a day back unless set)
const moversMode = computed(() => isMoversMode(form.value.viewMode));
const compareItems = computed(() => [
  ...(moversMode.value ? [] : [{ title: t('sessions.summary.widget.compareNone'), value: '' }]),
  ...COMPARES.map(c => ({ title: t(`sessions.summary.widget.compare-${c}`), value: c }))
]);
// control: a variable name (from its field when blank) and whether it filters every widget
const controlMode = computed(() => isControlMode(form.value.viewMode));
const variablePlaceholder = computed(() => defaultVariableName(form.value.field) || 'name');
const variableRef = computed(() => `\${${form.value.variable?.trim() || variablePlaceholder.value}}`);
// a widget switched to a control starts as one row, a control is a single picker
watch(() => form.value.viewMode, (vm) => {
  if (vm === 'control' && props.widget?.viewMode !== 'control' && form.value.height > 2) { form.value.height = 1; }
});
// a movers table always compares, a day back unless picked
const moversShowItems = computed(() => MOVERS_SHOWS.map(s => ({ title: t(`sessions.summary.widget.moversShow-${s}`), value: s })));
watch(moversMode, (movers) => { if (movers && !COMPARES.includes(form.value.compare)) { form.value.compare = 'day'; } });
// a widget switched to a conversation table starts on the source and
// destination addresses, unless it has a usable pair already
watch(() => form.value.viewMode, (vm, prev) => {
  if (vm !== 'conversations' || !prev || prev === 'conversations') { return; }
  const usable = (exp, pos) => fieldUsableBy(vm, FieldService.getField(exp, true), pos);
  const [src, dst] = form.value.fields || [];
  form.value.fields = [usable(src, 'src') ? src : 'ip.src', usable(dst, 'dst') && dst !== src ? dst : 'ip.dst'];
});
// a widget switched to a flow map starts on the source and destination countries
watch(() => form.value.viewMode, (vm, prev) => {
  if (!isFlowMapMode(vm) || !prev || isFlowMapMode(prev)) { return; }
  const geo = (exp) => isGeoField(FieldService.getField(exp, true));
  const [src, dst] = form.value.fields || [];
  form.value.fields = [geo(src) ? src : 'country.src', geo(dst) ? dst : 'country.dst'];
});
// connection tree: a root value and a depth on top of the connections pair
const treeMode = computed(() => isTreeMode(form.value.viewMode));
// connection circle: the field its arcs are colored by ('' = protocols)
const circleMode = computed(() => form.value.viewMode === 'circle');
const circleMaxItems = CIRCLE_MAX_NODES.map(n => ({ title: String(n), value: n }));
const colorFields = computed(() => fields.value.filter(circleColorFieldUsable));
const colorFieldFriendlyName = computed(() => {
  const db = circleColorDbField(form.value.colorField);
  return FieldService.getField(db, true)?.friendlyName || db;
});
const onColorFieldSelected = (field) => { form.value.colorField = field?.exp || ''; };
const treeDepthItems = TREE_DEPTHS.map(n => ({ title: String(n), value: n }));
// a split or nested pie and a split waffle are drawn from the hierarchy
// endpoint, which only counts sessions and has no order or bucket interval
const hierarchyFed = computed(() => (form.value.viewMode === 'pie' && (!!form.value.splitField || (form.value.fields || []).length > 1)) ||
  (form.value.viewMode === 'waffle' && !!form.value.splitField));
watch(hierarchyFed, (fed) => { if (fed) { form.value.metricType = 'sessions'; } });
// a numeric single field can be bucketed into ranges of a fixed width
const bucketEnabled = computed(() => allowsBucketInterval(form.value.viewMode) && !hierarchyFed.value &&
  FieldService.getField(form.value.field, true)?.type === 'integer');
const metricEnabled = computed(() => hasMetric(form.value.viewMode) && !hierarchyFed.value);
// aggregation choice: only the summary-endpoint modes, and only once a metric
// field (not the session count) is chosen
const aggEnabled = computed(() => hasMetricAgg(form.value.viewMode));
const aggApplies = computed(() => {
  if (slots.value) { return slotValues.value.some(m => m && m !== 'sessions'); }
  return multiMetric.value
    ? (form.value.metrics || []).some(m => m !== 'sessions')
    : (form.value.metricType && form.value.metricType !== 'sessions');
});
// combo / scatter: a metric per named slot, kept in metrics[] by position
const slots = computed(() => metricSlots(form.value.viewMode));
const slotValues = computed(() => slotMetrics(form.value));
const setSlot = (i, value) => {
  const next = [...slotValues.value];
  next[i] = value || '';
  form.value.metrics = next;
};
const scatterMode = computed(() => form.value.viewMode === 'scatter');
// box plot: a numeric metric (never the session count, one number per value
// has no spread) and the values ranked by their sessions or an aggregation of
// it. metrics[] and sortMetric follow the metric, so the metric column
// watcher below doesn't send the ranking back to the session count
const boxMode = computed(() => isBoxMode(form.value.viewMode));
const boxMetricValue = computed({
  get: () => boxMetric(form.value),
  set: (v) => {
    const metric = v || DEFAULT_BOX_METRIC;
    form.value.metricType = metric;
    form.value.metrics = [metric];
    if (form.value.sortMetric !== 'sessions') { form.value.sortMetric = metric; }
  }
});
const boxRankValue = computed({
  get: () => boxRank(form.value),
  set: (v) => {
    const metric = boxMetric(form.value);
    form.value.metrics = [metric];
    if (v === 'sessions') { form.value.sortMetric = 'sessions'; return; }
    form.value.sortMetric = metric;
    form.value.metricAgg = v;
  }
});
// the aggregations the type takes: a spigraph-backed one a sum or a percentile
// SPI Graph can't draw a percentile of several clusters, a dashboard's widget says to pick one
const noPercentiles = computed(() => props.pageGraph && mergesClusters(route));
const aggChoices = computed(() => metricAggsFor(form.value.viewMode).filter(a => !(noPercentiles.value && isPercentileAgg(a))));
const aggItems = computed(() => aggChoices.value.map(a => ({ title: t(`sessions.summary.agg.${a}`), value: a })));
watch(aggChoices, (choices) => {
  if (!choices.includes(form.value.metricAgg)) { form.value.metricAgg = 'sum'; }
});
// bar/pie: optional split field (a bar's segments, or one pie per value)
const splitEnabled = computed(() => allowsSplit(form.value.viewMode));
const barSplit = computed(() => form.value.viewMode === 'bar');
const timelineSplit = computed(() => isTimelineMode(form.value.viewMode));
const areaMode = computed(() => form.value.viewMode === 'area');
// a note's time is typed in the user's timezone; a new one starts at the search's start
const timezoneSetting = computed(() => store.state.user?.settings?.timezone || 'local');
const annotationDefaultTime = computed(() => noteTimeText(Number(store.state.time?.startTime), timezoneSetting.value));
const timeOfDaySplit = computed(() => form.value.viewMode === 'timeofday');
const waffleSplit = computed(() => form.value.viewMode === 'waffle');
// a trend line only means something for a summed metric over the whole
// result set (the timeline the metric widget can fold it from)
// a metric's single number gets a trend line under it, a one field table one
// in each row
const sparklineTable = computed(() => form.value.viewMode === 'table' && (form.value.fields || []).length === 1);
const sparklineEnabled = computed(() => sparklineTable.value || (form.value.viewMode === 'metric' && !form.value.field && !percentOn.value &&
  (form.value.metricType === 'sessions' || (form.value.metricAgg || 'sum') === 'sum')));
// a gauge or a metric's single number as a percentage of another search's
// (it then has no maximum or trend line of its own)
const percentEnabled = computed(() => allowsPercent(form.value));
const percentOn = computed(() => percentEnabled.value && !!form.value.percent);
// a split timeline's "Draw as" is two settings at once: stacked bars, stacked
// lines, or overlaid (grouped) lines
const timelineDrawAs = computed({
  // an area is always lines, so its stacked layout is the stacked lines one
  get: () => (form.value.barMode === 'grouped' ? 'grouped-lines' : (areaMode.value || form.value.seriesType === 'lines') ? 'stacked-lines' : 'stacked-bars'),
  set: (v) => {
    form.value.barMode = v === 'grouped-lines' ? 'grouped' : 'stacked';
    form.value.seriesType = v === 'stacked-bars' ? 'bars' : 'lines';
  }
});
const drawAsItems = computed(() => [
  { title: t('sessions.summary.widget.seriesMode-stacked'), value: 'stacked-bars' },
  { title: t('sessions.summary.widget.seriesMode-stackedLines'), value: 'stacked-lines' },
  { title: t('sessions.summary.widget.seriesMode-grouped'), value: 'grouped-lines' }
]);
// a split area: stacked bands, or each value's area overlaid on the others
const areaDrawAsItems = computed(() => [
  { title: t('sessions.summary.widget.areaMode-stacked'), value: 'stacked-lines' },
  { title: t('sessions.summary.widget.areaMode-grouped'), value: 'grouped-lines' }
]);
const seriesTypeItems = computed(() => SERIES_TYPES.map(m => ({ title: t(`sessions.summary.widget.seriesType-${m}`), value: m })));
// percent is each series' share of the bucket, so it takes a stacked split
// (and a scatter or box plot has no buckets to share)
const yScaleItems = computed(() => Y_SCALES
  .filter(m => m !== 'percent' || (!scatterMode.value && !boxMode.value && form.value.splitField && form.value.barMode !== 'grouped'))
  .map(m => ({ title: t(`sessions.summary.widget.yScale-${m}`), value: m })));
watch(yScaleItems, (items) => {
  if (!items.some(i => i.value === form.value.yScale)) { form.value.yScale = 'linear'; }
});
const gaugeShapeItems = computed(() => GAUGE_SHAPES.map(m => ({ title: t(`sessions.summary.widget.gaugeShape-${m}`), value: m })));
const orientationItems = computed(() => BAR_ORIENTATIONS.map(m => ({ title: t(`sessions.summary.widget.orientation-${m}`), value: m })));
const splitFields = computed(() => fields.value.filter(f => fieldIsAggregatable(f) && f.exp !== 'ip' && f.exp !== 'ip.dst:port' &&
  f.exp !== form.value.field && !(form.value.fields || []).includes(f.exp)));
// pie: optional "Other" slice
const otherEnabled = computed(() => allowsOther(form.value.viewMode));
// averages, extremes and unique counts can't stack; the chart draws them
// grouped whatever is stored, and the editor says so by pinning the choice
const additiveMetric = computed(() => metricIsAdditive(form.value.metricType, form.value.metricAgg));
watch(additiveMetric, (additive) => { if (!additive) { form.value.barMode = 'grouped'; } });
const splitFieldFriendlyName = computed(() => (form.value.splitField
  ? (FieldService.getField(form.value.splitField, true)?.friendlyName || form.value.splitField)
  : ''));
const onSplitFieldSelected = (field) => { form.value.splitField = field?.exp || ''; };
const splitLengthItems = SPLIT_LENGTHS.map(n => ({ title: String(n), value: n }));
const barModeItems = computed(() => BAR_MODES.map(m => ({ title: t(`sessions.summary.widget.barMode-${m}`), value: m })));
// tables take multiple metric columns + a sort-by; charts take a single metric
const multiMetric = computed(() => allowsMultiMetric(form.value.viewMode));
const lengthEnabled = computed(() => hasLength(form.value.viewMode));
// only the summary-endpoint modes pass an order through; showing the control
// for the others would silently do nothing
const orderEnabled = computed(() => hasOrder(form.value.viewMode) && !hierarchyFed.value);
// connections' limit is a session sample, so it gets its own label + scale
const sampleSize = computed(() => isSampleSize(form.value.viewMode));
// field-bound, geo (map) and timeline widgets all support a local filter; only
// the global capture-stats widgets (stats/time) don't
const localFilterEnabled = computed(() => hasLocalFilter(form.value.viewMode));

// geo fields (country codes) offered for the map: exp `country.*` or a *GEO dbField
const geoFields = computed(() => fields.value.filter(isGeoField));

// a sessions list is titled by its type, not its first column
const titlePlaceholder = computed(() => (listMode.value ? '' : fieldFriendlyName.value) || viewModeLabel(form.value.viewMode));

function viewModeLabel (vm) {
  return viewModeItems.value.find(i => i.value === vm)?.title || vm;
}

const viewModeItems = computed(() => allViewModeItems.value.filter(i => (!props.graphOnly || GRAPH_VIEW_MODES.includes(i.value)) && !(noPercentiles.value && isBoxMode(i.value))));
const allViewModeItems = computed(() => Object.entries(VIEW_MODE_LABEL_KEYS)
  .map(([value, key]) => ({ title: t(key), value }))
  .sort((a, b) => a.title.localeCompare(b.title, sortLocale(locale.value))));

// Metric basis: session count plus every numeric (integer or float) field,
// aggregated per value. A unique count
// (cardinality) works on any field, so that aggregation offers them all. The
// "All X" groups have no real column, so neither list offers them.
const metricFields = computed(() => (store.state.fieldsArr || [])
  .filter(f => f.dbField && fieldIsAggregatable(f) && (isNumericField(f) || (aggEnabled.value && form.value.metricAgg === 'cardinality')))
  .map(f => ({ title: f.friendlyName || f.exp, value: f.exp }))
  .sort((a, b) => a.title.localeCompare(b.title, sortLocale(locale.value))));

const metricItems = computed(() => [
  { title: t('sessions.summary.sessions'), value: 'sessions' },
  ...metricFields.value
]);
// a box plot ranks its values by their sessions or by any aggregation of its
// metric but a unique count
const boxRankItems = computed(() => {
  const metricName = metricLabel(boxMetric(form.value), 'sum', t);
  return [
    { title: t('sessions.summary.sessions'), value: 'sessions' },
    ...aggChoices.value.map(a => ({ title: `${t(`sessions.summary.agg.${a}`)} ${metricName}`, value: a }))
  ];
});
// a slot that may be left unset (a scatter's bubble size)
const optionalMetricItems = computed(() => [
  { title: t('sessions.summary.widget.metricSlotNone'), value: '' },
  ...metricItems.value
]);

// leaving the unique-count aggregation drops any non-numeric metric field(s)
watch(() => form.value.metricAgg, (agg) => {
  if (agg === 'cardinality') { return; }
  const numeric = (exp) => exp === 'sessions' || isNumericField(FieldService.getField(exp, true));
  if (!numeric(form.value.metricType)) { form.value.metricType = 'sessions'; }
  // a slotted chart's metrics are positional: a dropped one falls back to its slot's default
  if (slots.value) {
    form.value.metrics = slotValues.value.map((m, i) => (!m || numeric(m) ? m : slots.value[i].default));
    return;
  }
  if (Array.isArray(form.value.metrics)) { form.value.metrics = form.value.metrics.filter(numeric); }
});

// Sort-by options for the table: Sessions plus the chosen metric columns
const sortByItems = computed(() => {
  const opts = [];
  const seen = new Set();
  for (const m of ['sessions', ...(form.value.metrics || [])]) {
    if (seen.has(m)) { continue; }
    seen.add(m);
    opts.push({ title: m === 'sessions' ? t('sessions.summary.sessions') : (FieldService.getField(m, true)?.friendlyName || m), value: m });
  }
  return opts;
});

// The chosen type's limit scale (top-N counts, or connections' session sample
// sizes), plus the widget's current value if it's a legacy/imported number
// outside the set (so the select doesn't render blank)
const lengthItems = computed(() => {
  const opts = [...lengthOptions(form.value.viewMode)];
  if (form.value.length && !opts.includes(form.value.length)) {
    opts.push(form.value.length);
    opts.sort((a, b) => a - b);
  }
  return opts.map(n => ({ title: String(n), value: n }));
});

// a list sorts a column, a key order sorts the field's values, a metric order
// takes the top or bottom of the ranking
const orderItems = computed(() => (listMode.value || form.value.orderBy === 'key'
  ? [
    { title: t('sessions.summary.widget.sort-desc'), value: 'desc' },
    { title: t('sessions.summary.widget.sort-asc'), value: 'asc' }
  ]
  : [
    { title: t('sessions.summary.top'), value: 'desc' },
    { title: t('sessions.summary.bottom'), value: 'asc' }
  ]));
const orderByItems = computed(() => [
  { title: t('sessions.summary.widget.orderBy-value'), value: 'value' },
  { title: t('sessions.summary.widget.orderBy-key'), value: 'key' }
]);

// widgets span 1-4 columns (grid is 4 wide) and 1-8 rows (160px row unit)
const widthItems = [1, 2, 3, 4].map(n => ({ title: String(n), value: n }));
const heightItems = [1, 2, 3, 4, 5, 6, 7, 8].map(n => ({ title: String(n), value: n }));

// views are supported unless the user backend is redis/lmdb (then state.views
// is undefined); show the picker whenever supported, even with no views yet
const viewsSupported = computed(() => Array.isArray(store.state.views));
const hasViews = computed(() => (store.state.views?.length || 0) > 0);

// saved Views the user can use as a per-widget filter
const viewItems = computed(() => [
  { title: t('sessions.summary.widget.noView'), value: '' },
  ...(store.state.views || []).map(v => ({ title: v.name, value: v.id }))
]);

// fill the form from a widget (or a widget merged with a saved graph)
const fillForm = (w) => {
  form.value = {
    ...blankForm(),
    ...w,
    fields: Array.isArray(w.fields) && w.fields.length
      ? [...w.fields]
      : (w.field ? [w.field] : []),
    // migrate legacy single metricType into the metrics[] list
    metrics: Array.isArray(w.metrics) && w.metrics.length
      ? [...w.metrics]
      : (w.metricType && w.metricType !== 'sessions' ? [w.metricType] : []),
    sortMetric: w.sortMetric || w.metricType || 'sessions',
    metricAgg: METRIC_AGGS.includes(w.metricAgg) ? w.metricAgg : 'sum',
    splitField: w.splitField || '',
    colorField: w.colorField || '',
    maxNodes: CIRCLE_MAX_NODES.includes(w.maxNodes) ? w.maxNodes : DEFAULT_CIRCLE_MAX_NODES,
    splitLength: SPLIT_LENGTHS.includes(w.splitLength) ? w.splitLength : 5,
    barMode: BAR_MODES.includes(w.barMode) ? w.barMode : 'stacked',
    orientation: BAR_ORIENTATIONS.includes(w.orientation) ? w.orientation : 'vertical',
    seriesType: SERIES_TYPES.includes(w.seriesType) ? w.seriesType : 'bars',
    yScale: Y_SCALES.includes(w.yScale) ? w.yScale : 'linear',
    sparkline: w.sparkline === true,
    other: w.other === true,
    bucketInterval: w.bucketInterval > 0 ? w.bucketInterval : 0,
    gaugeMax: w.gaugeMax > 0 ? w.gaugeMax : 0,
    gaugeShape: GAUGE_SHAPES.includes(w.gaugeShape) ? w.gaugeShape : 'arc',
    gaugeWarn: w.gaugeWarn > 0 ? w.gaugeWarn : 0,
    gaugeCrit: w.gaugeCrit > 0 ? w.gaugeCrit : 0,
    percent: w.percent === true,
    percentOf: w.percentOf || '',
    compare: w.compare || (isMoversMode(w.viewMode) ? 'day' : ''),
    moversShow: MOVERS_SHOWS.includes(w.moversShow) ? w.moversShow : 'all',
    seriesMath: SERIES_MATHS.includes(w.seriesMath) ? w.seriesMath : '',
    annotations: annotationRows(w.annotations, (sec) => noteTimeText(sec, timezoneSetting.value)),
    text: w.text || '',
    sortField: w.sortField || '',
    variable: w.variable || '',
    applyAll: w.applyAll !== false,
    controlType: CONTROL_TYPES.includes(w.controlType) ? w.controlType : 'list',
    expression: w.expression || '',
    view: w.view || '',
    title: w.title || ''
  };
};

// saved graphs (spigraphConfig shareables) the widget can start from
const savedGraphs = ref([]);
const savedGraphId = ref(null);
const savedGraphItems = computed(() => savedGraphs.value.map(g => ({ title: g.name, value: g.id })));
const loadSavedGraphs = async () => {
  try {
    const response = await GraphService.list({ viewOnly: false, length: 1000 });
    savedGraphs.value = response.data || [];
  } catch (err) {
    savedGraphs.value = [];
  }
};
// the graph's settings replace the widget's (all of them: a shared graph is
// normalized first, so it has every graph key); its id, title and layout stay
const applySavedGraph = (id) => {
  const graph = savedGraphs.value.find(g => g.id === id)?.data;
  if (!graph) { return; }
  const { id: widgetId, title, width, height } = form.value;
  fillForm({ ...props.widget, ...graphFromWidget(graph), id: widgetId, title, width, height });
};

watch(() => props.show, (isOpen) => {
  if (isOpen && props.widget) {
    error.value = '';
    savedGraphId.value = null;
    fillForm(props.widget);
    // the saved-graph picker isn't shown when editing a saved graph itself
    if (!props.graphOnly) { loadSavedGraphs(); }
  }
});

// drop fields the chosen view mode can't resolve, cap the selection (the type's
// max, or 2 for the connections pair), and mirror the first field into the single-field model
// so switching between single/multi view types never persists a stale field
watch([() => form.value.fields, maxFields, () => form.value.viewMode], ([v, max, viewMode]) => {
  if (!Array.isArray(v)) { return; }
  // a pair's slots are positional, so blank an end this mode can't use rather
  // than compacting — dropping the source would otherwise slide the destination
  // into it, leaving both pickers looking filled with the wrong pairing
  if (isFieldPair(viewMode)) {
    const pair = [0, 1].map((i) => {
      const exp = v[i] || '';
      return fieldUsableBy(viewMode, FieldService.getField(exp, true), i === 0 ? 'src' : 'dst') ? exp : '';
    });
    if (pair.length !== v.length || pair.some((exp, i) => exp !== v[i])) {
      form.value.fields = pair;
      return;
    }
    form.value.field = v[0] || '';
    return;
  }
  const usable = v.filter(exp => fieldUsableBy(viewMode, FieldService.getField(exp, true)));
  if (usable.length !== v.length) { form.value.fields = usable; return; }
  if (v.length > max) { form.value.fields = v.slice(0, max); return; }
  form.value.field = v.length ? v[0] : '';
});

// the top-N and session-sample scales don't overlap, so switching between them
// snaps the limit to the new scale's default rather than keeping a value that
// means something entirely different (a 20-session connections sample, say).
// A new form is a widget being loaded, not the user switching its type
watch([() => form.value, () => form.value.viewMode], ([f, mode], [prevForm, prev]) => {
  if (f !== prevForm || !prev || mode === prev) { return; }
  if (isSampleSize(mode) !== isSampleSize(prev)) {
    form.value.length = defaultLength(mode);
  }
  // a widget made a box plot starts ranked by its sessions, not by whatever
  // metric and aggregation the type it was sorted its values by
  if (isBoxMode(mode) && !isBoxMode(prev)) { form.value.sortMetric = 'sessions'; }
});

// cap metric columns at 4 and keep the sort-by pointed at a chosen metric (or Sessions)
watch(() => form.value.metrics, (v) => {
  if (!Array.isArray(v)) { return; }
  if (v.length > 4) { form.value.metrics = v.slice(0, 4); return; }
  if (form.value.sortMetric !== 'sessions' && !v.includes(form.value.sortMetric)) {
    form.value.sortMetric = v[0] || 'sessions';
  }
});

const onFieldSelected = (field) => {
  const exp = field?.exp || '';
  form.value.field = exp;
  // keep the multi-field model in sync so a later switch to a multi-field view
  // carries the just-picked field instead of the original
  form.value.fields = exp ? [exp] : [];
};

const save = () => {
  // resolve the field list for the chosen type
  let fieldList;
  if (multiField.value) {
    fieldList = (form.value.fields || []).filter(Boolean).slice(0, maxFields.value);
  } else if (needsField.value || optionalField.value) { // single field-bound types + the map's geo field
    fieldList = form.value.field ? [form.value.field] : [];
  } else {
    fieldList = []; // session-wide widgets have no field
  }
  // field-bound types (incl. the map's geo field) require at least one field
  if (needsField.value && fieldList.length === 0) {
    error.value = t('sessions.summary.widget.fieldRequired');
    return;
  }
  // types wanting an exact count (connections' src + dst) need all of them
  if (needsField.value && fieldList.length < minFields.value) {
    error.value = t('sessions.summary.widget.exactFieldsRequired', { count: minFields.value });
    return;
  }
  // a timeline, area or time of day grid is only a graph once split by a field
  if (props.graphOnly && (timelineSplit.value || timeOfDaySplit.value) && !form.value.splitField) {
    error.value = t('sessions.summary.widget.splitRequired');
    return;
  }
  const variable = form.value.variable?.trim() || '';
  if (controlMode.value && variable && !VARIABLE_NAME_RE.test(variable)) {
    error.value = t('sessions.summary.widget.variableInvalid');
    return;
  }
  // a range slider spans a number
  if (controlMode.value && form.value.controlType === 'range' && FieldService.getField(fieldList[0], true)?.type !== 'integer') {
    error.value = t('sessions.summary.widget.controlRangeNumeric');
    return;
  }
  // a timeline's annotations: a note needs a time, a search an expression
  const annotated = timelineSplit.value && !props.graphOnly
    ? annotationsFromRows(form.value.annotations, (text) => parseNoteTime(text, timezoneSetting.value))
    : { annotations: [] };
  if (annotated.error) {
    error.value = t(annotated.error, annotated.params);
    return;
  }
  const varName = variable || defaultVariableName(fieldList[0]);
  if (controlMode.value && props.takenVariables.includes(varName)) {
    error.value = t('sessions.summary.widget.variableTaken', { ref: `\${${varName}}` });
    return;
  }
  // resolve the metric(s): tables carry a metrics[] list + a sort-by; charts one.
  // metricType stays the primary (sort) metric for charts + back-compat.
  let metrics = multiMetric.value ? (form.value.metrics || []).slice(0, 4) : [];
  let sortMetric = form.value.sortMetric || 'sessions';
  if (multiMetric.value && sortMetric !== 'sessions' && !metrics.includes(sortMetric)) {
    sortMetric = metrics[0] || 'sessions';
  }
  let metricType = multiMetric.value ? sortMetric : form.value.metricType;
  // only a unique count (on a mode that offers one) can use a non-numeric
  // metric field; anything else would ask for a sum of text
  // a count has no aggregation: an agg picked for an earlier metric field
  // must not stick to it (the select is hidden, so the user can't see it)
  const wanted = aggEnabled.value && aggApplies.value ? (form.value.metricAgg || 'sum') : 'sum';
  let metricAgg = aggChoices.value.includes(wanted) ? wanted : 'sum';
  if (metricAgg !== 'cardinality') {
    const numeric = (exp) => exp === 'sessions' || isNumericField(FieldService.getField(exp, true));
    if (!numeric(metricType)) { metricType = 'sessions'; }
    for (let i = metrics.length - 1; i >= 0; i--) { if (!numeric(metrics[i])) { metrics.splice(i, 1); } }
    if (!numeric(sortMetric)) { sortMetric = metrics[0] || 'sessions'; }
  }
  // a combo or scatter keeps one metric per slot, the first ranking its values
  if (slots.value) {
    const numeric = (exp) => metricAgg === 'cardinality' || exp === 'sessions' || isNumericField(FieldService.getField(exp, true));
    metrics = slotValues.value.map((m, i) => (!m || numeric(m) ? m : slots.value[i].default));
    metricType = metrics[0] || 'sessions';
    sortMetric = metricType;
  }
  // a box plot keeps its numeric metric, ranked by its sessions or by an
  // aggregation of the metric
  if (boxMode.value) {
    const metric = boxMetric(form.value);
    metricType = isNumericField(FieldService.getField(metric, true)) ? metric : DEFAULT_BOX_METRIC;
    metrics = [metricType];
    const rank = boxRank(form.value);
    sortMetric = rank === 'sessions' ? 'sessions' : metricType;
    metricAgg = rank === 'sessions' ? 'sum' : rank;
  }
  emit('save', {
    ...props.widget,
    field: fieldList[0] || '',
    fields: fieldList,
    title: form.value.title?.trim() || '',
    viewMode: form.value.viewMode,
    metricType,
    metrics,
    metricAgg,
    sortMetric: multiMetric.value || slots.value || boxMode.value ? sortMetric : metricType,
    splitField: splitEnabled.value ? (form.value.splitField || '') : '',
    splitLength: form.value.splitLength || 5,
    barMode: additiveMetric.value ? (form.value.barMode || 'stacked') : 'grouped',
    orientation: (barSplit.value || boxMode.value) && form.value.orientation === 'horizontal' ? 'horizontal' : 'vertical',
    seriesType: timelineSplit.value && form.value.seriesType === 'lines' ? 'lines' : 'bars',
    yScale: (timelineSplit.value || scatterMode.value || boxMode.value) && yScaleItems.value.some(i => i.value === form.value.yScale) ? form.value.yScale : 'linear',
    sparkline: sparklineEnabled.value && !!form.value.sparkline,
    other: otherEnabled.value && additiveMetric.value && !!form.value.other,
    bucketInterval: bucketEnabled.value ? nonNeg(form.value.bucketInterval) : 0,
    gaugeMax: (gaugeMode.value || progressMode.value) && !percentOn.value ? nonNeg(form.value.gaugeMax) : 0,
    percent: percentOn.value,
    percentOf: percentOn.value ? (form.value.percentOf?.trim() || '') : '',
    gaugeShape: gaugeMode.value && GAUGE_SHAPES.includes(form.value.gaugeShape) ? form.value.gaugeShape : 'arc',
    gaugeWarn: gaugeMode.value || levelsMode.value ? nonNeg(form.value.gaugeWarn) : 0,
    gaugeCrit: gaugeMode.value || levelsMode.value ? nonNeg(form.value.gaugeCrit) : 0,
    compare: compareEnabled.value && COMPARES.includes(form.value.compare) ? form.value.compare : (moversMode.value ? 'day' : ''),
    moversShow: moversMode.value && MOVERS_SHOWS.includes(form.value.moversShow) ? form.value.moversShow : 'all',
    seriesMath: seriesMathEnabled.value && !props.graphOnly && SERIES_MATHS.includes(form.value.seriesMath) ? form.value.seriesMath : '',
    annotations: annotated.annotations,
    text: staticMode.value ? (form.value.text || '') : '',
    treeRoot: treeMode.value ? (form.value.treeRoot?.trim() || '') : '',
    colorField: circleMode.value ? (form.value.colorField || '') : '',
    maxNodes: circleMode.value && CIRCLE_MAX_NODES.includes(form.value.maxNodes) ? form.value.maxNodes : DEFAULT_CIRCLE_MAX_NODES,
    treeDepth: treeMode.value && TREE_DEPTHS.includes(form.value.treeDepth) ? form.value.treeDepth : DEFAULT_TREE_DEPTH,
    length: form.value.length,
    order: form.value.order,
    orderBy: orderEnabled.value && !listMode.value && form.value.orderBy === 'key' ? 'key' : 'value',
    sortField: listMode.value ? (form.value.sortField || '') : '',
    variable: controlMode.value ? variable : '',
    controlType: controlMode.value ? form.value.controlType : 'list',
    applyAll: !controlMode.value || form.value.applyAll !== false,
    width: form.value.width,
    height: form.value.height,
    // local filter only applies to field-bound widgets
    expression: localFilterEnabled.value ? (form.value.expression?.trim() || '') : '',
    view: localFilterEnabled.value ? (form.value.view || '') : ''
  });
};
</script>

<style scoped>
/* grayed, non-interactive state for inputs that don't apply to the chosen type */
.input-disabled {
  opacity: 0.5;
  pointer-events: none;
}

/* give the plain inputs the themed input bg so they read as fields on the card */
.arkime-input-group {
  background-color: rgb(var(--v-theme-input-bg));
}

/* the fields picker's chips wrap onto more lines (7 table fields, 20 session
   columns), so its group grows with them instead of the fixed 32px row, the
   label staying with the first line */
.arkime-input-group.input-group-chips {
  height: auto;
  min-height: 32px;
  align-items: flex-start;
}
.arkime-input-group.input-group-chips > .arkime-input-label {
  height: 32px;
}
</style>
