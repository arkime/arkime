/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0
*/

/**
 * The SPI Graph's csv: a value and count column per field, a row per leaf
 * @param {Array} fieldNames The fields' names, the first field first
 * @param {Array} rows The table rows, [{ name, size, parents: [{ name, size }] }]
 * @returns {string} The csv
 */
export function spigraphCsv (fieldNames, rows) {
  if (!rows?.length) { return ''; }
  const keys = ['name', 'size'];
  let csv = fieldNames.flatMap(field => keys.map(key => csvCell(`${field} ${key === 'name' ? 'value' : 'count'}`))).join(',') + '\n';
  for (const row of rows) {
    const cells = (row.parents || []).flatMap(p => keys.map(key => p[key]));
    cells.push(...keys.map(key => row[key]));
    csv += cells.map(csvCell).join(',') + '\n';
  }
  return csv;
}

// a cell with a comma, quote or line break is quoted, its quotes doubled
function csvCell (value) {
  const s = String(value ?? '');
  return /[",\r\n]/.test(s) ? `"${s.replace(/"/g, '""')}"` : s;
}
