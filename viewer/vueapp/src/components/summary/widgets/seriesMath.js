/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

A timeline's series math: its values per second (each bucket's value over the
bucket's seconds), a moving average of the last few buckets, or a running total
from the start of the search. TimelineGraph applies it to the buckets it
draws (after merging the fetched ones when there are more than fit), so the
database is asked the same thing and a moving average spans buckets you can
see. Pure JS: no Vue.
*/

export const SERIES_MATHS = ['rate', 'movingAvg', 'cumulative'];
// how many drawn buckets a moving average spans (fewer at the start)
export const MOVING_AVG_BUCKETS = 5;

/** The widget's series math when it can have one, else ''. A percentile per
 *  bucket can't be added up or averaged like the sums, so it has none. */
export const widgetSeriesMath = (widget, percentile) => (
  !percentile && SERIES_MATHS.includes(widget?.seriesMath) ? widget.seriesMath : ''
);

/**
 * How long each drawn bucket is, in seconds: up to the next one, the last up
 * to the end of the search.
 * @param {number[]} xs - each bucket's start (seconds)
 * @param {number} end - the end of the last bucket (seconds)
 * @returns {number[]}
 */
export function bucketSeconds (xs, end) {
  return xs.map((x, i) => Math.max(0, (i + 1 < xs.length ? xs[i + 1] : end) - x));
}

/**
 * One series' values with the math applied.
 * @param {number[]} values - a value per drawn bucket (null for none)
 * @param {string} math - 'rate', 'movingAvg', 'cumulative' or '' for none
 * @param {number[]} seconds - each bucket's length (bucketSeconds), for a rate
 * @returns {number[]} the same values for no math
 */
export function seriesMath (values, math, seconds = []) {
  if (!math || !Array.isArray(values)) { return values; }
  let sum = 0;
  return values.map((v, i) => {
    if (math === 'rate') { return seconds[i] > 0 ? (v || 0) / seconds[i] : 0; }
    sum += v || 0;
    if (math === 'cumulative') { return sum; }
    if (i >= MOVING_AVG_BUCKETS) { sum -= values[i - MOVING_AVG_BUCKETS] || 0; }
    return sum / Math.min(i + 1, MOVING_AVG_BUCKETS);
  });
}
