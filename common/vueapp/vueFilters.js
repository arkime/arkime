// Copyright Yahoo Inc.
// SPDX-License-Identifier: Apache-2.0
//
// NOTE: these are no longer 'filters', as the filter syntax was removed in Vue 3.
// So now these are just assorted string formatting functions :)
// TODO this is duplicated between cont3xt and viewer, should be moved to top level common
import moment from 'moment-timezone';

// The page's translator, which i18nSetup.js hands over once the locales are
// loaded; without one (the unit tests) the English is used
let translate = (key, english) => english;
export function setFiltersTranslator (t) { translate = (key) => t(key); }

/**
 * Escapes HTML special characters.
 *
 * @param {string} str The string to escape
 * @returns {string}   The HTML-escaped string
 */
export const escapeHtml = function (str) {
  if (str === undefined || str === null) { return str; }
  return String(str)
    .replace(/&/g, '&amp;')
    .replace(/</g, '&lt;')
    .replace(/>/g, '&gt;')
    .replace(/"/g, '&quot;')
    .replace(/'/g, '&#39;');
};

/**
 * Returns url if it uses a safe scheme (http(s)/mailto/ftp/tel or relative),
 * otherwise undefined. Rejects javascript:/data: and similar.
 *
 * @param {string} url The url to validate
 * @returns {string|undefined}
 */
export const safeUrl = function (url) {
  if (typeof url !== 'string') { return undefined; }

  const stripped = url.replace(/[\u0000-\u001F\u007F-\u009F\s]/g, '');

  if (/^[a-z][a-z0-9+.-]*:/i.test(stripped) && !/^(https?|mailto|ftp|tel):/i.test(stripped)) {
    return undefined;
  }

  return url;
};

/**
 * Rounds a number using Math.round
 *
 * @example
 * '{{ round(1234.56, 0) }}'
 *
 * @param {number} value  The number to round
 * @param {int} decimals  The number of decimals to preserve, default = 0
 * @returns {decimal}     The number rounded to the requested number of decimal places
 */
export const round = function (value, decimals) {
  if (isNaN(value)) { return 0; }

  if (!value) { value = 0; }

  if (!decimals) { decimals = 0; }

  return Math.round(value * Math.pow(10, decimals)) / Math.pow(10, decimals);
};

/**
 * Adds commas to a number so it's easier to read
 *
 * @example
 * '{{ commaString(123456789) }}'
 *
 * @param {int} input The number to add commas to
 * @returns {string}  The number string with commas
 */
export const commaString = function (input) {
  if (input === null || isNaN(input)) { return 0; }

  // Not a lookahead regex, that is quadratic on long digit strings
  const parts = input.toString().split('.');
  const m = /^(-?)(\d+)$/.exec(parts[0]);
  if (m) {
    const digits = m[2];
    const head = digits.length % 3 || 3;
    let out = digits.slice(0, head);
    for (let i = head; i < digits.length; i += 3) {
      out += ',' + digits.slice(i, i + 3);
    }
    parts[0] = m[1] + out;
  }
  return parts.join('.');
};

/**
 * Rounds a number then adds commas so it's easier to read
 *
 * @example
 * '{{ roundCommaString(123456789) }}'
 *
 * @param {int} input     The number to add commas to
 * @param {int} decimals  The number of decimals to preserve, default = 0
 * @returns {string}      The number string with commas
 */
export const roundCommaString = function (input, decimals) {
  if (isNaN(input)) { return 0; }

  if (!decimals) { decimals = 0; }
  return commaString(round(input, decimals).toFixed(decimals));
};

/**
 * Modifies a number to display the <=4 char human readable version of bytes
 * Modified http://stackoverflow.com/questions/10420352/converting-file-size-in-bytes-to-human-readable
 *
 * @example
 * '{{ humanReadableNumber(1524680821) }}'
 *
 * @param {int} num   The number to make human readable
 * @returns {string}  The <=4 char human readable number
 */
export const humanReadableNumber = function (num) {
  if (isNaN(num)) { return '0 '; }

  let i = 0;
  const units = [' ', 'k', 'M', 'G', 'T', 'P', 'E', 'Z', 'Y'];
  while (num >= 1000) {
    num = num / 1000;
    i++;
  }

  if (i === 0 || num >= 10) {
    return num.toFixed(0) + units[i];
  } else {
    return num.toFixed(1) + units[i];
  }
};

/**
 * Parses date to string and applies the selected timezone
 *
 * @example
 * '{{ timezoneDateString(1524680821, "local", false) }}'
 *
 * @param {int} ms           The time in milliseconds from epoch
 * @param {string} timezone  The timezone to use ('gmt', 'local', or 'localtz'), default = 'local'
 * @returns {string}         The date formatted and converted to the requested timezone
 */
export const timezoneDateString = function (ms, timezone, showMs) {
  if (isNaN(ms)) { return translate('common.invalidDate', 'Invalid date'); }

  let format = showMs ? 'YYYY/MM/DD HH:mm:ss.SSS z' : 'YYYY/MM/DD HH:mm:ss z';

  if (timezone === 'gmt') {
    return moment.tz(ms, 'utc').format(format);
  } else if (timezone === 'localtz') {
    return moment.tz(ms, Intl.DateTimeFormat().resolvedOptions().timeZone).format(format);
  }

  format = showMs ? 'YYYY/MM/DD HH:mm:ss.SSS' : 'YYYY/MM/DD HH:mm:ss';
  return moment(ms).format(format);
};

// used in parseSeconds to determine the unit of relative time
function str2format (str) {
  if (str.match(/^(s|sec|secs|second|seconds)$/)) {
    return 'seconds';
  } else if (str.match(/^(m|min|mins|minute|minutes)$/)) {
    return 'minutes';
  } else if (str.match(/^(h|hr|hrs|hour|hours)$/)) {
    return 'hours';
  } else if (str.match(/^(d|day|days)$/)) {
    return 'days';
  } else if (str.match(/^(w|week|weeks)\d*$/)) {
    return 'weeks';
  } else if (str.match(/^(M|mon|mons|month|months)$/)) {
    return 'months';
  } else if (str.match(/^(q|qtr|qtrs|quarter|quarters)$/)) {
    return 'quarters';
  } else if (str.match(/^(y|yr|yrs|year|years)$/)) {
    return 'years';
  }

  return undefined;
}

/**
 * Parses the current time to seconds based on a relative time
 * (+/- seconds/minutes/hours/days/weeks/months/quarters/years)
 *
 * @example
 * '{{ parseSeconds(-5h) }}'
 *
 * @param {string} str The relative time string
 * @param {number|string} [date] Optional base date (ms or moment-parsable); defaults to now
 */
export const parseSeconds = function (str, date) {
  if (str === '' || str === 'now') {
    return moment(date).unix();
  }

  let m, n;
  if ((m = str.match(/^([+-])(\d*)([a-zA-Z]*)([@]*)([a-zA-Z0-9]*)/))) {
    const d = moment(date);
    const format = str2format(m[3]);
    const snap = str2format(m[5]);

    if (m[2] === '') {
      m[2] = 1;
    }

    if (snap) {
      d.startOf(snap);
      if ((n = m[5].match(/^(w|week|weeks)(\d+)$/))) {
        d.day(n[2]);
      }
    }

    d.add((m[1] === '-' ? -1 : 1) * m[2], format);
    return d.unix();
  }

  if ((m = str.match(/^@([a-z0-9]+)/))) {
    const d = moment(date);
    const snap = str2format(m[1]);

    d.startOf(snap);
    if ((n = m[1].match(/^(w|week|weeks)(\d+)$/))) {
      d.day(n[2]);
    }
    return d.unix();
  }

  return moment(str, ['YYYY/MM/DDTHH:mm:ss', 'YYYY/MM/DDTHH:mm:ssZ', moment.ISO_8601]).unix();
};

/**
 * remove "role:" from user defined roles and mark them as userDefined
 * ['role:amazingrole', 'arkimeUser'] ->
   [
     { text: 'amazingrole', roleId: 'role:amazingrole', userDefined: true},
     { text: 'arkimeUser', roleId: 'arkimeUser', userDefined: false }
   ]
 *
 * @example
 * '{{ parseRoles(["role:amazingrole", "arkimeUser"]) }}'
 *
 * @param {array} rolesStrs - the list of role strings to parse
 * @returns {array} roleObjs - the role objects parsed from basic role strings
 */
export const parseRoles = function (roleStrs) {
  const roles = [];

  for (let role of roleStrs) {
    let userDefined = false;
    const roleId = role;
    if (role.startsWith('role:')) {
      role = role.slice(5);
      userDefined = true;
    }
    role = { text: role, value: roleId, userDefined };
    roles.push(role);
  }

  return roles;
};

/**
 * Role Search
 *
 * @example
 * '{{ searchRoles(roles, "role2") }}'
 *
 * @param {Array} roles The role objects to search
 * @param {string} term The search term to search roles for
 * @returns {Array}     The roles that match the search term
 */
export const searchRoles = function (roles, term) {
  if (!term) { return roles; }
  return roles.filter((role) => {
    return role.text.toLowerCase().includes(term.toLowerCase());
  });
};

// TODO the below functions are specific to viewer
/**
 * Modifies a number to display the <=4 char human readable version of bytes
 * Modified http://stackoverflow.com/questions/10420352/converting-file-size-in-bytes-to-human-readable
 *
 * @example
 * '{{ humanReadableBytes(1524680821)  }}'
 *
 * @param {int} fileSizeInBytes The number to make human readable
 * @returns {string}            The <=4 char human readable number
 */
export const humanReadableBytes = function (fileSizeInBytes) {
  fileSizeInBytes = parseInt(fileSizeInBytes);

  if (isNaN(fileSizeInBytes)) { return '0'; }

  let i = 0;
  const byteUnits = ['Bi', 'Ki', 'Mi', 'Gi', 'Ti', 'Pi', 'Ei', 'Zi', 'Yi'];
  while (fileSizeInBytes >= 1000) {
    fileSizeInBytes = fileSizeInBytes / 1024;
    i++;
  }

  if (i === 0 || fileSizeInBytes >= 10) {
    return fileSizeInBytes.toFixed(0) + byteUnits[i];
  } else {
    return fileSizeInBytes.toFixed(1) + byteUnits[i];
  }
};

/**
 * Modifies a number to display the <=4 char human readable version of bits
 * Modified http://stackoverflow.com/questions/10420352/converting-file-size-in-bytes-to-human-readable
 *
 * @example
 * '{{ humanReadableBits(1524680821) }}'=
 *
 * @param {int} fileSizeInBits The number to make human readable
 * @returns {string}           The <=4 char human readable number
 */
export const humanReadableBits = function (fileSizeInBits) {
  fileSizeInBits = parseInt(fileSizeInBits);

  if (isNaN(fileSizeInBits)) { return '0'; }

  let i = 0;
  const bitUnits = ['', 'K', 'M', 'G', 'T', 'P', 'E', 'Z', 'Y'];
  while (fileSizeInBits >= 1024) {
    fileSizeInBits = fileSizeInBits / 1024;
    i++;
  }

  if (i === 0 || fileSizeInBits >= 10) {
    return fileSizeInBits.toFixed(0) + bitUnits[i];
  } else {
    return fileSizeInBits.toFixed(1) + bitUnits[i];
  }
};

/**
 * Turns milliseconds into a human readable time range
 *
 * @example
 * '{{ readableTime(1524680821790) }}'
 *
 * @param {int} ms    The time in ms from epoch
 * @returns {string}  The human readable time range
 *                    Output example: 1 day 10:42:01
 */
export const readableTime = function (ms) {
  if (isNaN(ms)) { return '?'; }

  const seconds = parseInt((ms / 1000) % 60);
  const minutes = parseInt((ms / (1000 * 60)) % 60);
  const hours = parseInt((ms / (1000 * 60 * 60)) % 24);
  const days = parseInt((ms / (1000 * 60 * 60 * 24)));

  let result = '';

  if (days) {
    result += days + ' day';
    if (days > 1) {
      result += 's ';
    } else {
      result += ' ';
    }
  }

  if (hours || minutes || seconds) {
    result += (hours < 10) ? '0' + hours : hours;
    result += ':';
    result += (minutes < 10) ? '0' + minutes : minutes;
    result += ':';
    result += (seconds < 10) ? '0' + seconds : seconds;
  }

  return result || '0';
};

/**
 * Turns milliseconds into a human readable time range
 *
 * @example
 * '{{ readableTimeCompact(1524680821790) }}'
 *
 * @param {int} ms    The time in ms from epoch
 * @returns {string}  The human readable time range
 *                    Output example: 1 day 10:42:01
 */
export const readableTimeCompact = function (ms) {
  if (isNaN(ms)) { return '?'; }

  const hours = parseInt((ms / (1000 * 60 * 60)) % 24);
  const days = parseInt((ms / (1000 * 60 * 60 * 24)));

  let result = '';

  if (days) {
    result += days + 'd ';
  }
  result += hours + 'h';
  return result;
};

/**
 * Searches fields for a term
 * Looks for the term in field friendlyName, exp, dbField(2), and aliases
 *
 * @example
 * '{{ searchFields('test', fields, true) }}'
 *
 * @param {string} searchTerm       The string to search for within the fields
 * @param {array} fields            The list of fields to search
 * @param {boolean} excludeTokens   Whether to exclude token fields
 * @param {boolean} excludeFilename Whether to exclude the filename field
 * @param {boolean} excludeInfo     Whether to exclude the special info "field"
 * @returns {array}                 An array of fields that match the search term
 */
export const searchFields = function (searchTerm, fields, excludeTokens, excludeFilename, excludeInfo) {
  if (!searchTerm) { searchTerm = ''; }
  return fields.filter((field) => {
    if (field.regex !== undefined || field.noFacet === 'true') {
      return false;
    }

    if (excludeTokens && field.type && field.type.includes('textfield')) {
      return false;
    }

    if (excludeFilename && field.type && field.type === 'fileand') {
      return false;
    }

    if (excludeInfo && field.exp === 'info') {
      return false;
    }

    searchTerm = searchTerm.toLowerCase();
    return field.friendlyName.toLowerCase().includes(searchTerm) ||
      field.exp.toLowerCase().includes(searchTerm) ||
      (field.dbField && field.dbField.toLowerCase().includes(searchTerm)) ||
      (field.dbField2 && field.dbField2.toLowerCase().includes(searchTerm)) ||
      (field.aliases && field.aliases.some(item => {
        return item.toLowerCase().includes(searchTerm);
      }));
  });
};

/**
 * Builds an expression for search.
 * Stringifies necessary values and escapes necessary characters
 *
 * @example
 * '{{ buildExpression('ip.dst', '10.0.0.1', '==') }}'
 *
 * @param {string} field  The field name
 * @param {string} value  The field value
 * @param {string} op     The relational operator
 * @returns {string}      The fully built expression
 */
export const buildExpression = function (field, value, op) {
  return `${field} ${op} ${expressionValue(value)}`;
};

/**
 * Builds a list expression for search, each value quoted as needed
 *
 * @example
 * '{{ buildListExpression('ip.dst', ['10.0.0.1', '10.0.0.2'], '==') }}'
 *
 * @param {string} field  The field name
 * @param {Array} values  The field values, nested arrays are flattened
 * @param {string} op     The relational operator
 * @returns {string}      The fully built expression
 */
export const buildListExpression = function (field, values, op) {
  // The list parser splits on , and ] even inside quotes and drops the escapes
  // that keep a * literal, so those values get their own clause
  const listValues = [];
  const clauses = [];
  for (const value of values.flat()) {
    if (/[,\]*]/.test(value.toString())) {
      clauses.push(buildExpression(field, value, op));
    } else {
      listValues.push(expressionValue(value));
    }
  }

  // An empty list stays [] like the pivots always built, '' would mean match everything
  if (listValues.length || clauses.length === 0) { clauses.unshift(`${field} ${op} [${listValues.join(',')}]`); }
  if (clauses.length === 1) { return clauses[0]; }
  return `(${clauses.join(op === '!=' ? ' && ' : ' || ')})`;
};

// Values come from captured data, so never trust their shape, eg a value that looks like a [list]
function expressionValue (value) {
  value = value.toString();

  // the parser makes any value with a * a wildcard, even quoted, so escape the
  // wildcard syntax to match the value exactly
  const wildcard = value.includes('*');
  if (wildcard) { value = value.replace(/[\\*?]/g, '\\$&'); }

  // for values required to be strings in the search expression, so a captured
  // EXISTS! or '' is a value too (callers wanting an exists check build it themselves)
  const needQuotes = wildcard || value === '' || /[^-+a-zA-Z0-9_.@:?/]/.test(value) ||
    (value.startsWith('/') && value.endsWith('/'));

  // escape unescaped quotes
  value = value.replace(/\\([\s\S])|(")/g, '\\$1$2');
  // an odd trailing backslash would escape the closing quote
  if (value.match(/\\*$/)[0].length % 2 === 1) { value += '\\'; }
  if (needQuotes) { value = `"${value}"`; }

  return value;
}

/**
 * Searches cluster for a term
 * Looks for the term in a list of cluster
 *
 * @example
 * '{{ searchCluster('ES1', ['ES1', 'ES2', 'ES3']) }}'
 *
 * @param {string} searchTerm The string to search for within the fields
 * @param {array} clusters    The list of cluster to search
 * @returns {array}           An array of cluster that match the search term
 */
export const searchCluster = function (searchTerm, clusters) {
  if (!searchTerm) { searchTerm = ''; }
  return clusters.filter((cluster) => {
    searchTerm = searchTerm.toLowerCase();
    return cluster.toLowerCase().includes(searchTerm);
  });
};

/**
 * Parses ipv6
 *
 * @example
 * '{{ extractIPv6String(ipv6) }}'
 *
 * @param {int} ipv6  The ipv6 value
 * @returns {string}  The human understandable ipv6 string
 */
export const extractIPv6String = function (ipv6) {
  if (!ipv6) { return ''; }

  ipv6 = ipv6.toString();

  let ip = ipv6.match(/.{1,4}/g).join(':').replace(/:0{1,3}/g, ':').replace(/^0000:/, '0:');
  [/(^|:)0:0:0:0:0:0:0:0($|:)/,
    /(^|:)0:0:0:0:0:0:0($|:)/,
    /(^|:)0:0:0:0:0:0($|:)/,
    /(^|:)0:0:0:0:0($|:)/,
    /(^|:)0:0:0:0($|:)/,
    /(^|:)0:0:0($|:)/,
    /(^|:)0:0($|:)/]
    .every(function (re) {
      if (ip.match(re)) {
        ip = ip.replace(re, '::');
        return false;
      }
      return true;
    });

  return ip;
};

/**
 * Displays the protocol string instead of number code
 *
 * @example
 * '{{ protocol(1) }}'
 *
 * @param {int} protocolCode  The protocol code
 * @returns {string}          The human understandable protocol string
 */
export const protocol = function (protocolCode) {
  const lookup = { 0: 'not-ip', 1: 'icmp', 2: 'igmp', 6: 'tcp', 17: 'udp', 47: 'gre', 50: 'esp', 58: 'icmp6', 89: 'ospf', 103: 'pim', 132: 'sctp' };

  return lookup[protocolCode] ?? protocolCode;
};

/**
 * Displays the ethertype name instead of number code, or hex if unknown
 *
 * @example
 * '{{ ethertype(2054) }}'
 *
 * @param {int} code  The ethertype code
 * @returns {string}  The human understandable ethertype string
 */
export const ethertype = function (code) {
  const lookup = {
    0x0800: 'ipv4',
    0x0806: 'arp',
    0x0842: 'wol',
    0x6558: 'teb',
    0x8035: 'rarp',
    0x8100: 'vlan',
    0x86dd: 'ipv6',
    0x8808: 'pause',
    0x8809: 'slow',
    0x8847: 'mpls',
    0x8848: 'mpls-mc',
    0x8863: 'pppoed',
    0x8864: 'pppoe',
    0x888e: 'eapol',
    0x8892: 'profinet',
    0x88a4: 'ethercat',
    0x88a8: 'qinq',
    0x88b8: 'goose',
    0x88ba: 'sv',
    0x88cc: 'lldp',
    0x88e5: 'macsec',
    0x88f7: 'ptp',
    0x8906: 'fcoe',
    0x8914: 'fip',
    0x894f: 'nsh',
    0x9000: 'loopback'
  };

  const num = Number(code);
  if (!Number.isInteger(num)) { return code; }
  return lookup[num] ?? `0x${num.toString(16).padStart(4, '0')}`;
};
