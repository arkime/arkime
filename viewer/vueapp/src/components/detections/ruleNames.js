/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0
*/
/* global DISABLE_DETECTIONS_UI */
import store from '../../store';
import DetectionsService from './DetectionsService';
import { createValueLabels } from './valueLabels.js';

// Sessions store only a detection's rule id, its name comes from the detection records
export const { hasValueLabels, valueLabel, valueTitle, valueLabelsVersion } = createValueLabels({
  fields: ['detection.rule'],
  scope: () => new URLSearchParams(window.location.search).get('cluster') || '',
  skip: () => DISABLE_DETECTIONS_UI || !!store.state.user?.hideDetections,
  lookup: async (ids, cluster) => {
    const res = await DetectionsService.getRules({ rule: ids.join(','), date: -1, cluster: cluster || undefined });
    return Object.fromEntries((res.data || []).map(r => [r.rule, r.name]));
  }
});
