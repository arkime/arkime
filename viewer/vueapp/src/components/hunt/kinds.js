/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0
*/
// One icon per kind of search, used everywhere a hunt, watch or detection
// shows up, so people learn to tell them apart at a glance.
export const KIND_ICONS = {
  hunt: 'mdi-eye', // search the packets of past sessions once
  watch: 'mdi-autorenew', // keep checking new sessions as they arrive
  recurring: 'mdi-eye-refresh', // a watch that checks packet contents (recurring hunt)
  query: 'mdi-database-refresh', // a watch that checks session fields (periodic query)
  detection: 'mdi-shield-alert' // what hunts, watches and rules raised, for triage
};

// The Detections page expression for the detections a hunt or periodic query raised
export function detectionsLink (kind, id) {
  return { path: '/detections', query: { detExpression: `rule == ${kind}.${id}`, date: -1 } };
}
