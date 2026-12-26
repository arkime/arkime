<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <cont3xt-card class="mb-2">
    <h5
      class="text-warning mb-3"
      v-if="card && card.title">
      {{ withQuery(card.title) }}
      <div class="float-right">
        <template v-if="filteredSearchUrls && filteredSearchUrls.length > 0">
          <template v-if="filteredSearchUrls.length === 1">
            <v-btn
              size="small"
              class="ms-1"
              variant="outlined"
              color="primary"
              v-if="filteredSearchUrls[0]"
              :href="withQuery(filteredSearchUrls[0].url)"
              target="_blank"
              v-tooltip="withQuery(filteredSearchUrls[0].name)">
              <v-icon icon="mdi-open-in-new" />
            </v-btn>
          </template>
          <template v-else>
            <v-btn
              variant="outlined"
              color="primary"
              size="small"
              v-tooltip="$t('cont3xt.card.pivotSearch', { source })">
              <v-icon icon="mdi-open-in-new" />
              <v-icon icon="mdi-chevron-down" />
              <v-menu activator="parent">
                <v-list class="d-flex flex-column">
                  <template
                    v-for="searchUrl in card.searchUrls"
                    :key="searchUrl.name">
                    <v-btn
                      v-if="searchUrl.itypes.includes(indicator.itype)"
                      @click="action"
                      :href="withQuery(searchUrl.url)"
                      target="_blank"
                      variant="text"
                      class="justify-start">
                      {{ withQuery(searchUrl.name) }}
                    </v-btn>
                  </template>
                </v-list>
              </v-menu>
            </v-btn>
          </template>
        </template>
        <v-btn
          size="small"
          class="ms-1"
          tabindex="-1"
          @click="copy"
          v-tooltip="$t('cont3xt.card.copyRawJson')"
          :title="$t('cont3xt.card.copyRawJson')"
          variant="outlined"
          color="success">
          <v-icon icon="mdi-content-copy" />
        </v-btn>
        <v-btn
          size="small"
          class="ms-1"
          tabindex="-1"
          @click="download"
          v-tooltip="$t('cont3xt.card.downloadRawJson')"
          :title="$t('cont3xt.card.downloadRawJson')"
          variant="outlined"
          color="success">
          <v-icon icon="mdi-download" />
        </v-btn>
        <v-btn
          size="small"
          class="ms-1"
          tabindex="-1"
          @click="refresh"
          v-tooltip="`Queried ${moment(integrationData._cont3xt.createTime, 'from')}\n${dateString(integrationData._cont3xt.createTime)}`"
          variant="outlined"
          color="info"
          :title="`Queried ${moment(integrationData._cont3xt.createTime, 'from')}\n${dateString(integrationData._cont3xt.createTime)}`">
          <v-icon icon="mdi-refresh" />
        </v-btn>
      </div>
    </h5>
    <!-- error with data -->
    <v-alert
      v-if="!!error"
      color="error"
      class="flex-grow-1">
      <span class="pe-2">
        <v-icon
          icon="mdi-alert"
          size="large" />
      </span>
      <div class="display-inline-block">
        <strong>{{ $t('common.error') }}:</strong>
        <br>
        {{ error }}
      </div>
    </v-alert> <!-- error with data -->
    <!-- no template -->
    <v-alert
      v-if="!card"
      color="warning">
      <span class="pe-2">
        <v-icon
          icon="mdi-alert"
          size="large" />
      </span>
      <div class="display-inline-block">
        {{ $t('cont3xt.card.missingCard') }}
        <br>
        {{ $t('cont3xt.card.missingCardHelp') }}
      </div>
    </v-alert> <!-- no template -->
    <!-- no data -->
    <template v-if="Object.keys(integrationData).length === 1 && integrationData._cont3xt.createTime">
      <h5 class="text-center mt-4 mb-4 text-medium-emphasis">
        <v-icon icon="mdi-folder-open" />
        <br>
        {{ $t('cont3xt.card.noData') }}
      </h5>
    </template> <!-- /no data -->
    <template v-else>
      <!-- data -->
      <!-- card template -->
      <template v-if="card && card.fields">
        <div
          v-for="field in card.fields"
          :key="field.label">
          <integration-value
            :field="field"
            v-if="integrationData"
            :data="integrationData"
            :highlight-patterns="highlightPatterns" />
        </div>
      </template> <!-- /card template -->
      <!-- raw -->
      <v-expansion-panels class="mt-2">
        <v-expansion-panel color="cont3xt-card">
          <template #title>
            <strong class="text-warning">
              {{ $t('cont3xt.overviews.raw') }}
            </strong>
          </template>
          <template #text>
            <pre class="text-info overflow-x-auto">{{ integrationData }}</pre>
          </template>
        </v-expansion-panel>
      </v-expansion-panels>
      <!-- /raw -->
    </template> <!-- /data -->
  </cont3xt-card>
</template>

<script>
import { mapGetters } from 'vuex';
import moment from 'moment-timezone';
import { dateString } from '@/utils/filters.js';
import Cont3xtCard from '@/utils/Cont3xtCard.vue';

import Cont3xtService from '@/components/services/Cont3xtService';
import IntegrationValue from '@/components/integrations/IntegrationValue.vue';
import { Cont3xtIndicatorProp, getIntegrationData } from '@/utils/cont3xtUtil';
import { clipboardCopyText } from '@/utils/clipboardCopyText';
import { parseHighlightPatterns } from '@/utils/highlightUtil';

// NOTE: IntegrationCard displays IntegrationValues AND IntegrationTables
// IntegrationTables can ALSO display IntegrationValues, so:
// IntegrationCard -> IntegrationValue
// IntegrationCard -> IntegrationValue -> IntegrationTable -> IntegrationValue
export default {
  name: 'IntegrationCard',
  emits: ['update-results'],
  components: { IntegrationValue, Cont3xtCard },
  props: {
    source: { // the name of the integration to display data from
      type: String,
      required: true
    },
    indicator: Cont3xtIndicatorProp // the indicator to display data for
  },
  data () {
    return {
      error: '',
      loading: false
    };
  },
  computed: {
    ...mapGetters(['getIntegrations', 'getResults']),
    card () {
      if (!this.getIntegrations[this.source]) { return {}; }
      return this.getIntegrations[this.source].card;
    },
    integrationData () {
      return getIntegrationData(this.getResults, this.indicator, this.source);
    },
    filteredSearchUrls () {
      return this.card?.searchUrls?.filter(url => url.itypes.includes(this.indicator.itype));
    },
    highlightPatterns () {
      const highlightParam = this.$route.query.highlight;
      return parseHighlightPatterns(highlightParam);
    }
  },
  methods: {
    dateString,
    moment,
    // function replacer so a $ in the query isn't a replacement pattern
    withQuery (str) {
      return str.replace('%{query}', () => this.indicator.query);
    },
    refresh () {
      // display loading overload (parent update hides overlay)
      this.$store.commit('SET_RENDERING_CARD', true);
      Cont3xtService.refresh({ indicator: this.indicator, source: this.source }).then((response) => {
        // update the results in the parent so subsequent clicks on this
        // integration value's button has the updated results
        this.$emit('update-results', response);
      }).catch((err) => {
        this.error = err;
      });
    },
    copy () {
      this.error = '';

      if (!this.integrationData) {
        this.error = this.$t('cont3xt.card.noRawData');
        return;
      }

      clipboardCopyText(JSON.stringify(this.integrationData, false, 2));
    },
    download () {
      this.error = '';

      if (!this.integrationData) {
        this.error = this.$t('cont3xt.card.noRawData');
        return;
      }

      const a = document.createElement('a');
      const file = new Blob([JSON.stringify(this.integrationData, false, 2)], { type: 'application/json' });
      a.href = URL.createObjectURL(file);
      a.download = `${new Date().toISOString()}_${this.source.replaceAll(' ', '_')}_${this.indicator.query}.json`;
      a.click();
      URL.revokeObjectURL(a.href);
    }
  },
  mounted () { // card data is rendered (typically on first load)
    this.$nextTick(() => {
      this.$store.commit('SET_RENDERING_CARD', false);
    });
  },
  updated () { // card data is re-rendered (eg. via refresh)
    this.$nextTick(() => {
      this.$store.commit('SET_RENDERING_CARD', false);
    });
  }
};
</script>
