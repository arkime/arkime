/*
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
*/
import { v4 as uuidv4 } from 'uuid';

import store from '../../store';

export default {

  /**
   * Creates a unique random string
   * @returns {string} The unique random string
   */
  createRandomString: function () {
    return uuidv4();
  },

  /** @returns the default sessions table state if none is defined by the user */
  getDefaultTableState: function () {
    return {
      order: [['firstPacket', 'desc']],
      visibleHeaders: [
        'firstPacket',
        'lastPacket',
        'src',
        'source.port',
        'dst',
        'destination.port',
        'network.packets',
        'dbby',
        'node',
        'info'
      ]
    };
  },

  /** @returns the default summary fields if none are defined by the user */
  getDefaultSummaryFields: function () {
    return [
      'ip',
      'ip.dst:port',
      'ip.src',
      'ip.dst',
      'port.src',
      'port.dst',
      'protocols',
      'tags',
      'host.http',
      'dns.query.host'
    ];
  },

  /**
   * Finds all of the factors of a given number
   * @param {int} An integer to find factors for
   * @returns {array} An array of factors
   */
  findFactors: function (num) {
    const numArr = [...Array(num).keys()];
    return numArr.filter((i) => { return num % i === 0; });
  },

  /**
   * Check that at least one ES cluster is selected from ES Cluster Dropdown Menu
   * Also, check that a valid/active cluster is selected
   * If the vue component object is passed in, it sets the error message on the vue component "error" property
   * @param {string} queryCluster A string the contains a list of ES cluster in the format ES1,ES2,ES3, ...
   * @param {array} availableClusterList An array of available ES cluster
   * @param {object} self The vue component object
   * @returns {object} An object of result
   */
  checkClusterSelection: function (queryCluster, availableClusterList, self, errorName, multiviewer) {
    const result = {
      valid: true,
      error: ''
    };

    // only validate in multiviewer mode
    if (!self.$constants.MULTIVIEWER) { return result; }

    if (!errorName) { errorName = 'error'; }

    if (queryCluster === undefined) {
      return result;
    } else if (queryCluster === 'none') {
      result.valid = false;
      result.error = self?.$t ? self.$t('utils.noClusterSelected') : 'No ES cluster is selected. Select at least one ES cluster.';
      if (self) { self[errorName] = result.error; }
      return result;
    } else if (availableClusterList.length === 0) {
      // either no active cluster or it is taking time to fetch the available cluster
      return result;
    } else {
      const queryClusterList = queryCluster ? queryCluster.split(',') : [];
      for (let i = 0; i < queryClusterList.length; i++) {
        if (availableClusterList.includes(queryClusterList[i])) { // valid selection
          result.valid = true;
          result.error = '';
          return result;
        }
      }
      // invalid selection
      result.valid = false;
      result.error = self?.$t ? self.$t('utils.invalidClusterSelected') : 'Invalid ES cluster is selected';
      if (self) { self[errorName] = result.error; }
      return result;
    }
  },

  /**
   * Sets the facets query based on the query time range and whether the user wants to force aggregations
   * NOTE: mutates the query object and sets the store values
   * @param {object} query The query parameters for the search to be passed to the server
   * @param {string} page The page the query is for
   */
  setFacetsQuery (query, page) {
    if (!page || (page !== 'sessions' && page !== 'spiview')) {
      store.commit('setDisabledAggregations', false);
      query.facets = 1;
      return;
    }

    // if visualizations are hidden on the sessions page, don't fetch facets
    if (page === 'sessions' && localStorage.getItem('sessions-hide-viz') === 'true') {
      query.facets = 0;
      return;
    }

    if (
      (localStorage['force-aggregations'] && localStorage['force-aggregations'] !== 'false') ||
      (sessionStorage['force-aggregations'] && sessionStorage['force-aggregations'] !== 'false')
    ) {
      store.commit('setDisabledAggregations', false);
      store.commit('setForcedAggregations', true);
      query.facets = 1;
      return;
    }

    // eslint-disable-next-line no-undef
    const turnOffGraphDays = TURN_OFF_GRAPH_DAYS || 30;
    if (turnOffGraphDays === -1) { // never turn off the graph, even for All
      store.commit('setDisabledAggregations', false);
      return;
    }

    if (query.date === '-1') {
      store.commit('setDisabledAggregations', true);
      query.facets = 0;
      return;
    } else if (query.stopTime && query.startTime) {
      store.commit('setDisabledAggregations', true);
      const deltaTime = (query.stopTime - query.startTime) / 86400; // secs to days
      if (deltaTime >= turnOffGraphDays) {
        query.facets = 0;
        return;
      }
    }

    store.commit('setDisabledAggregations', false);
  },

  /**
   * Sets the map query based on the query time range and whether the user wants to force aggregations
   * NOTE: this MUST be called after setFacetsQuery
   * NOTE: mutates the query object and sets the store values
   * @param {object} query The query parameters for the search to be passed to the server
   */
  setMapQuery (query) {
    query.map = false;

    if (query.facets === 0) { return; }

    // Show map only if it's open AND (time range is acceptable OR user is forcing it)
    if (localStorage.getItem('sessions-open-map') === 'true') {
      query.map = true;
    }
  }
};
