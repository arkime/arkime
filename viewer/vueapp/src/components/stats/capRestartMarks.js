/*
Copyright Yahoo Inc.
SPDX-License-Identifier: Apache-2.0
*/
import { timezoneDateString } from '@common/vueFilters.js';

// restarts this many pixels apart or less share one marker
const MERGE_PX = 4;
// the most restarts one marker's tooltip lists
const TIP_MAX = 5;

/**
 * Marks when a capture node started on its cubism graphs
 * @param {Element} horizon   The .horizon element of one graph
 * @param {Object} context    The cubism context the graph is drawn with
 * @param {Array} startTimes  When the node started, in seconds, oldest first. Empty removes the marks
 * @param {Object} options    The node's name, the user's timezone and the $t function
 */
export function drawCapRestarts (horizon, context, startTimes, { nodeName, timezone, $t }) {
  const [start, stop] = context.scale.domain();
  const groups = [];
  for (const startTime of startTimes) {
    const ms = startTime * 1000;
    if (ms < start || ms >= stop) { continue; }
    const x = context.scale(ms);
    const group = groups[groups.length - 1];
    if (group && x - group.x <= MERGE_PX) {
      group.times.push(ms);
    } else {
      groups.push({ x, times: [ms] });
    }
  }

  // this runs on every tick of the graph, so a mark already there is moved instead
  // of made again, which would close its tooltip
  const oldMarks = new Map();
  horizon.querySelectorAll('.cap-restart').forEach((mark) => oldMarks.set(mark.dataset.start, mark));

  for (const { x, times } of groups) {
    const lines = times.slice(-TIP_MAX).map((ms) => $t('vis.capNodeRestarted', {
      node: nodeName,
      when: timezoneDateString(ms, timezone, false)
    }));
    if (times.length > TIP_MAX) {
      lines.push($t('vis.capMoreRestarts', { count: times.length - TIP_MAX }));
    }

    const key = String(times[0]);
    let mark = oldMarks.get(key);
    if (mark) {
      oldMarks.delete(key);
    } else {
      mark = document.createElement('div');
      mark.className = 'cap-restart';
      mark.dataset.start = key;
      horizon.appendChild(mark);
    }
    mark.style.left = `${x}px`;
    const title = lines.join('\n');
    if (mark.title !== title) { mark.title = title; }
  }

  oldMarks.forEach((mark) => mark.remove());
}
