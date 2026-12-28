/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0
*/
import { fetchWrapper } from '@common/fetchWrapper.js';

let raiseInfo;

export default {
  /**
   * Whether hunts and periodic queries can raise detections, asked once per page load
   * @returns {Promise<Object>} supported (the database is new enough), allowed (the user can turn it on), severities and scopes
   */
  async getRaiseInfo () {
    raiseInfo ??= fetchWrapper({ url: 'api/detections/raise' }).catch((err) => {
      raiseInfo = undefined;
      throw err;
    });
    return await raiseInfo;
  },

  /**
   * The newest detection at each severity, for the navbar dot
   * @returns {Promise<Object>} latest, severity 1 to 4 to the ms of its newest detection, and seenState, the user state that keeps what was seen
   */
  async getLatest () {
    return await fetchWrapper({ url: 'api/detections/latest', background: true });
  },

  /**
   * Gets a page of detection records
   * @param {Object} params The filters, sort and paging of api/detections
   * @returns {Promise} Promise A promise object that signals the completion
   *                            or rejection of the request.
   */
  async get (params) {
    return await fetchWrapper({ url: 'api/detections', params: { ...params } });
  },

  /**
   * Gets the detections summarized by rule
   * @param {Object} params The filters of api/detections
   * @returns {Promise} Promise A promise object that signals the completion
   *                            or rejection of the request.
   */
  async getRules (params) {
    return await fetchWrapper({ url: 'api/detections/rules', params: { ...params } });
  },

  /**
   * Counts the sessions a detection matched
   * @param {Object} params expression, startTime, stopTime and cluster of api/sessions
   * @returns {Promise<number>} The number of matching sessions
   */
  async countSessions (params) {
    const r = await fetchWrapper({ url: 'api/sessions', params: { ...params, length: 1, fields: 'node', facets: 0 } });
    return r.recordsFiltered;
  },

  /**
   * Gets the common values of a detections expression field
   * @param {Object} params field, autocomplete and the time range
   * @returns {Promise} Promise A promise object that signals the completion
   *                            or rejection of the request.
   */
  async getValues (params) {
    return await fetchWrapper({ url: 'api/detections/values', params: { ...params } });
  },

  /**
   * Sets the triage status of detection records
   * @param {string[]} ids The record ids
   * @param {string} newStatus new, escalated, tuning or archived
   * @param {string} comment Optional comment kept in the triage history
   * @param {string} cluster The cluster the records are in, on a multiviewer
   * @returns {Promise} Promise A promise object that signals the completion
   *                            or rejection of the request.
   */
  async triage (ids, newStatus, comment, cluster) {
    return await fetchWrapper({ url: 'api/detections/triage', method: 'POST', data: { ids, status: newStatus, comment: comment || undefined, cluster } });
  }
};
