/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

A timeline note annotation's time as the widget editor shows and takes it:
in the user's timezone setting ('gmt' is UTC, 'local' and 'localtz' the
browser's zone), the way the page shows times.
*/
import moment from 'moment-timezone';

const FORMATS = ['YYYY/MM/DD HH:mm:ss', 'YYYY/MM/DD HH:mm', 'YYYY-MM-DD HH:mm:ss', 'YYYY-MM-DD HH:mm', 'YYYY-MM-DDTHH:mm:ss', 'YYYY-MM-DDTHH:mm'];
const zoneOf = (setting) => (setting === 'gmt' ? 'UTC' : (Intl.DateTimeFormat().resolvedOptions().timeZone || 'UTC'));

/** A time (seconds) as 'YYYY/MM/DD HH:mm:ss' in the timezone setting, '' for none. */
export function noteTimeText (sec, setting) {
  return sec > 0 ? moment.tz(sec * 1000, zoneOf(setting)).format('YYYY/MM/DD HH:mm:ss') : '';
}

/**
 * A typed time in the timezone setting (YYYY/MM/DD or YYYY-MM-DD, then HH:mm
 * with or without seconds), or seconds since 1970 as they are. Returns the
 * seconds, 0 when it isn't a time.
 */
export function parseNoteTime (text, setting) {
  const s = String(text ?? '').trim();
  if (/^\d{9,11}$/.test(s)) { return parseInt(s, 10); }
  const m = moment.tz(s, FORMATS, true, zoneOf(setting));
  return m.isValid() ? Math.floor(m.valueOf() / 1000) : 0;
}
