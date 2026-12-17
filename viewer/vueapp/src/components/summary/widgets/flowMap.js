/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

The flow map widget's data and geometry: the source -> destination country
pairs of /api/spigraphhierarchy's two level tree, and the curved line drawn
for each. Pure JS: no d3, no DOM.
*/
import { nodeCount } from '../../utils/hierarchyLayout';

// a country code, as the geo fields hold them
const COUNTRY_RE = /^[A-Z]{2}$/;

/**
 * The top `limit` source -> destination pairs of a two level hierarchy (the
 * source field's values, each with its destination field's values), most
 * sessions first. A level's "Other" and a value that isn't a country code
 * have no place on the map and are left out. Returns [{ src, dst, value }];
 * a pair whose two ends are one country is kept (its sessions stay inside it).
 */
export function flowPairs (root, limit = 20) {
  const pairs = [];
  for (const s of (root?.children || [])) {
    const src = String(s.name ?? '');
    if (s.other || !COUNTRY_RE.test(src)) { continue; }
    for (const d of (s.children || [])) {
      const dst = String(d.name ?? '');
      const value = nodeCount(d);
      if (d.other || !COUNTRY_RE.test(dst) || !(value > 0)) { continue; }
      pairs.push({ src, dst, value });
    }
  }
  pairs.sort((a, b) => b.value - a.value || a.src.localeCompare(b.src) || a.dst.localeCompare(b.dst));
  return pairs.slice(0, Math.max(0, limit));
}

/**
 * Each country's sessions over the pairs, as a source plus as a destination
 * ({ code: sessions }), what the map shades the countries by.
 */
export function flowTotals (pairs) {
  const totals = {};
  for (const { src, dst, value } of pairs) {
    totals[src] = (totals[src] || 0) + value;
    if (dst !== src) { totals[dst] = (totals[dst] || 0) + value; }
  }
  return totals;
}

/**
 * A curved line from p0 to p1 ([x, y] each): a quadratic bend to the left of
 * its direction by `bend` of its length, so A -> B and B -> A are two lines
 * rather than one. Returns { d (an SVG path), mid ([x, y], the curve's
 * middle) }.
 */
export function flowArc (p0, p1, bend = 0.25) {
  const [x0, y0] = p0;
  const [x1, y1] = p1;
  const dx = x1 - x0;
  const dy = y1 - y0;
  // the control point, off the chord's middle along its left normal
  const cx = (x0 + x1) / 2 + dy * bend;
  const cy = (y0 + y1) / 2 - dx * bend;
  return {
    d: `M ${x0} ${y0} Q ${cx} ${cy} ${x1} ${y1}`,
    // a quadratic's point at t = 0.5
    mid: [(x0 + 2 * cx + x1) / 4, (y0 + 2 * cy + y1) / 4]
  };
}

/**
 * A pair's line width, 1 to maxWidth px by the square root of its share of
 * the busiest pair's sessions (an area like reading, so the small ones still
 * show).
 */
export function flowWidth (value, max, maxWidth = 8) {
  if (!(max > 0) || !(value > 0)) { return 1; }
  return 1 + (maxWidth - 1) * Math.sqrt(Math.min(1, value / max));
}
