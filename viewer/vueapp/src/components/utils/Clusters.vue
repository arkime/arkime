<!--
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
-->
<template>
  <!-- Single stable root: keeps Vue's component anchor present even when
       v-menu (which teleports its content) is conditionally rendered.
       Otherwise unmount-during-navigation hits 'Cannot read properties
       of null (reading parentNode)'. -->
  <div class="clusters-root d-inline-block">
    <v-menu
      v-if="multiviewer"
      v-model="esVisMenuOpen"
      :close-on-content-click="false"
      location="bottom end">
      <template #activator="{ props: activatorProps }">
        <v-btn
          v-bind="activatorProps"
          variant="flat"
          size="small"
          density="comfortable"
          :style="secondaryBtnStyle"
          class="ms-1 multies-menu-trigger">
          <v-icon
            icon="mdi-database"
            class="me-1" />
          {{ selectedCluster.length }}
          <v-tooltip activator="parent">
            {{ esMenuHoverText }}
          </v-tooltip>
        </v-btn>
      </template>
      <v-list
        density="compact"
        class="multies-menu-list">
        <div class="px-2 py-1">
          <div class="arkime-input-group arkime-input-group--fluid">
            <input
              type="text"
              v-model="esQuery"
              class="arkime-input-control"
              :placeholder="$t('utils.searchForClustersPlaceholder')">
          </div>
        </div>
        <template v-if="!selectOne">
          <v-divider />
          <v-list-item @click.prevent.stop="selectAllCluster">
            <v-icon icon="mdi-format-list-bulleted" />&nbsp;
            {{ $t('common.selectAll') }}
          </v-list-item>
          <v-list-item @click.prevent.stop="clearAllCluster">
            <v-icon icon="mdi-eraser" />&nbsp;
            {{ $t('common.clearAll') }}
          </v-list-item>
        </template>
        <v-divider />
        <template v-if="esVisMenuOpen">
          <template
            v-for="(clusters, group) in filteredClusters"
            :key="group">
            <div class="group-header">
              {{ group + ' (' + clusters.length + ')' }}
            </div>
            <template
              v-for="cluster in clusters"
              :key="group + cluster + 'item'">
              <v-list-item
                :id="group + cluster + 'item'"
                :active="isClusterVis(cluster)"
                @click.prevent.stop="toggleClusterSelection(cluster)">
                {{ cluster }}
              </v-list-item>
            </template>
          </template>
        </template>
      </v-list>
    </v-menu>
    <v-alert
      v-if="showMessage"
      type="warning"
      variant="tonal"
      density="compact"
      closable
      style="z-index: 2000;"
      class="position-fixed fixed-bottom m-0 rounded-0"
      @click:close="showMessage = false">
      {{ $t('utils.onlyOne') }}
    </v-alert>
  </div>
</template>

<script>
import { searchCluster } from '@common/vueFilters.js';

export default {
  name: 'Clusters',
  props: {
    selectOne: {
      type: Boolean,
      default: false
    }
  },
  emits: ['updateCluster'],
  data () {
    return {
      esQuery: '', // query for ES to toggle visibility
      showMessage: false,
      esVisMenuOpen: false,
      multiviewer: this.$constants.MULTIVIEWER,
      // Arkime theme-color v-btn style. Vuetify :color can't take CSS vars.
      secondaryBtnStyle: {
        backgroundColor: 'rgb(var(--v-theme-secondary))',
        color: 'rgb(var(--v-theme-button-fg))'
      }
    };
  },
  watch: {
    selectOne (newValue) {
      if (!this.multiviewer) { return; }
      if (!newValue && this.$route.query.cluster !== 'none') {
        const clusterParam = this.$route.query.cluster.split(',') || [];
        if (clusterParam !== this.selectedCluster) {
          this.selectedCluster = clusterParam;
        }
      } else if (newValue && this.selectedCluster.length > 1) {
        this.showClusterAlert();
        this.selectedCluster = [this.availableCluster.active[0]] || undefined; // just the first one
        // update parent to override route params
        this.$emit('updateCluster', { cluster: this.selectedCluster.join(',') });
      }
    }
  },
  computed: {
    filteredClusters () {
      const filteredGroupedClusters = {};
      for (const group in this.availableCluster) {
        filteredGroupedClusters[group] = searchCluster(
          this.esQuery,
          this.availableCluster[group]
        );
      }
      return filteredGroupedClusters;
    },
    selectedCluster: {
      get () {
        return this.$store.state.esCluster.selectedCluster || [];
      },
      set (newValue) {
        this.$store.commit('setSelectedCluster', newValue);
      }
    },
    availableCluster: {
      get: function () {
        return this.$store.state.esCluster.availableCluster;
      },
      set: function (newValue) {
        this.$store.commit('setAvailableCluster', newValue);
      }
    },
    esMenuHoverText () {
      if (this.selectedCluster.length === 0) {
        return this.$t('utils.noClusterSelection');
      } else if (this.selectedCluster.length === 1) {
        return this.selectedCluster[0];
      } else {
        return this.$t('utils.clustersSelected', { count: this.selectedCluster.length, total: this.availableCluster.active.length });
      }
    }
  },
  methods: {
    /* exposed page functions ---------------------------------------------- */
    isClusterVis (cluster) {
      if (this.availableCluster.active.includes(cluster)) { // found in active cluster list
        return this.selectedCluster.includes(cluster); // returns True if found in selected cluster list
      } else { // inactive cluster
        return false;
      }
    },
    selectAllCluster () {
      if (this.selectOne) { return; }
      this.selectedCluster = this.availableCluster.active;
      this.updateRouteQueryForClusters(this.selectedCluster);
    },
    clearAllCluster () {
      this.selectedCluster = [];
      this.updateRouteQueryForClusters(this.selectedCluster);
    },
    toggleClusterSelection (cluster) {
      if (this.selectedCluster.includes(cluster)) { // already selected; remove from selection
        this.selectedCluster = this.selectedCluster.filter((item) => {
          return item !== cluster;
        });
      } else if (!this.availableCluster.inactive.includes(cluster)) { // not in inactive cluster
        if (this.selectOne) { // add to selected list
          this.selectedCluster = [cluster];
        } else {
          this.selectedCluster.push(cluster);
        }
      }
      this.updateRouteQueryForClusters(this.selectedCluster);
    },
    /* helper functions ---------------------------------------------------- */
    /**
     * Sets clusters to search in multiviewer mode, using the following priority:
     * 1. If route query 'cluster' param is present, use those clusters.
     * 2. Else, if CLUSTER_DEFAULT constant is set, use those clusters.
     * 3. Else, use all active clusters.
     */
    getClusters () {
      if (!this.multiviewer) { return; }

      // route query cluster param overrides clusterDefault
      const routeClusters = this.$route.query.cluster ? this.$route.query.cluster.split(',') : [];
      if (routeClusters.length > 0) {
        this.selectedCluster = [];
        for (let i = 0; i < routeClusters.length; i++) {
          if (this.availableCluster.active.includes(routeClusters[i])) {
            this.selectedCluster.push(routeClusters[i]);
          }
        }
        return;
      }

      // use clusterDefault if no route query params
      const clusterDefault = this.$constants.CLUSTER_DEFAULT;
      if (clusterDefault) {
        const defaultClusters = clusterDefault.split(',').map(c => c.trim()).filter(c => c.length > 0);
        this.selectedCluster = [];
        for (let i = 0; i < defaultClusters.length; i++) {
          if (this.availableCluster.active.includes(defaultClusters[i])) {
            this.selectedCluster.push(defaultClusters[i]);
          }
        }
        return;
      }

      // default to ALL active available clusters if no route query params and clusterDefault is not set
      this.selectedCluster = this.availableCluster.active;
    },
    updateRouteQueryForClusters (clusters) {
      const cluster = clusters.length > 0 ? clusters.join(',') : 'none';
      if (!this.$route.query.cluster || this.$route.query.cluster !== cluster) {
        this.$router.push({
          query: {
            ...this.$route.query,
            cluster
          }
        });
      }
    },
    showClusterAlert () {
      this.showMessage = true;
      setTimeout(() => {
        this.showMessage = false;
      }, 10000);
    }
  },
  mounted () {
    if (!this.multiviewer) { return; } // only visible/enabled in multiviewer mode

    this.getClusters();

    if (this.selectOne && this.selectedCluster.length > 1) {
      this.showClusterAlert();
      this.selectedCluster = [this.availableCluster.active[0]] || undefined; // just the first one
      // update parent to override route params
      this.$emit('updateCluster', { cluster: this.selectedCluster.join(',') });
    }

    this.updateRouteQueryForClusters(this.selectedCluster);
  }
};
</script>

<style scoped>
.multies-menu-list {
  width: 300px;
}
.group-header {
  text-transform: uppercase;
  margin-top: 8px;
  padding: 0.2rem 0.5rem;
  font-weight: bold;
  font-size: 0.78rem;
}
</style>
