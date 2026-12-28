/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0
*/

// The labels on a time graph's x axis, one line each: uPlot's own put the
// date on a second line under the first tick of each day, which the axis is
// too short to show, so a graph of a week or two showed only 12am and 12pm.
// Here a tick at the start of a day is labeled with its date instead.

const MIN = 60;
const HOUR = 60 * MIN;
const DAY = 24 * HOUR;
const MONTHS = ['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec'];

const pad = (n) => String(n).padStart(2, '0');

// 11/21, with the year on the first of January (1/1/27)
const monthDay = (d) => `${d.getMonth() + 1}/${d.getDate()}` +
  (d.getMonth() === 0 && d.getDate() === 1 ? `/${String(d.getFullYear()).slice(-2)}` : '');

/**
 * The labels for a time axis's ticks.
 * @param {Date[]} dates - each tick's time, in the graph's timezone (a Date
 *   whose getHours and so on read in that zone, as uPlot's tzDate gives)
 * @param {number} incr - the seconds between ticks
 * @returns {string[]} one label per tick: the year, the month (the year in
 *   January), the date, or the time with a tick at midnight showing its date
 */
export function timeAxisLabels (dates, incr) {
  return dates.map((d) => {
    if (incr >= 365 * DAY) { return String(d.getFullYear()); }
    if (incr >= 28 * DAY) { return d.getMonth() === 0 ? String(d.getFullYear()) : MONTHS[d.getMonth()]; }
    if (incr >= DAY) { return monthDay(d); }

    const h = d.getHours();
    if (h === 0 && d.getMinutes() === 0 && d.getSeconds() === 0) { return monthDay(d); }
    const time = `${h % 12 || 12}`;
    const aa = h < 12 ? 'am' : 'pm';
    if (incr >= HOUR) { return time + aa; }
    if (incr >= MIN) { return `${time}:${pad(d.getMinutes())}${aa}`; }
    return `${time}:${pad(d.getMinutes())}:${pad(d.getSeconds())}${aa}`;
  });
}
