/* lexical grammar */
%lex

%options flex
%%

\s+                        /* skip whitespace */
\"(?:\\.|[^"\\\n])*(?:\"|\\\") return 'QUOTEDSTR'
\/(?:\\.|[^/\\\n])*(?:\/|\\\/) return 'REGEXSTR'
[-+a-zA-Z0-9_.@:*?/$\u0080-\uFFFF]+ return 'STR'
\[[^\]\\]*(?:\\.[^\]\\]*)*\] return 'LIST'
\][^\[\\]*(?:\\.[^\[\\]*)*\[ return 'LIST'
"EXISTS!"                  return "EXISTS"
"<="                       return 'lte'
"<"                        return 'lt'
">="                       return 'gte'
">"                        return 'gt'
"!="                       return '!='
"=="                       return '=='
"="                        return '=='
"||"                       return '||'
"|"                        return '||'
"&&"                       return '&&'
"&"                        return '&&'
"("                        return '('
")"                        return ')'
"!"                        return '!'
<<EOF>>                    return 'EOF'
.                          return 'INVALID'

/lex

/* operator associations and precedence */

%left '!'
%left '<' '<=' '>' '>=' '==' '!='
%left '||'
%left '&&'
%left UMINUS

%start expressions

%% /* language grammar */

expressions
    : e EOF
        { return $1; }
    ;

OP  : lt   {$$ = 'lt'}
    | lte  {$$ = 'lte'}
    | gt   {$$ = 'gt'}
    | gte  {$$ = 'gte'}
    | '==' {$$ = 'eq'}
    | '!=' {$$ = 'ne'}
    ;

VALUE : STR
      | QUOTEDSTR
      | REGEXSTR
      | LIST
      ;


e
    : e '&&' e
        {$$ = {bool: {filter: [$1, $3]}};}
    | e '||' e
        {$$ = {bool: {should: [$1, $3]}};}
    | '!' e %prec UMINUS
        {$$ = {bool: {must_not: $2}};}
    | '-' e %prec UMINUS
        {$$ = -$2;}
    | '(' e ')'
        {$$ = $2;}
    | STR '==' EXISTS
        {$$ = formatExists(yy, $1, "eq");}
    | STR '!=' EXISTS
        {$$ = formatExists(yy, $1, "ne");}
    | STR OP VALUE
        { $$ = formatQuery(yy, $1, $2, $3);
          //console.log(util.inspect($$, false, 50));
        }
    ;
%%
const util = require('util');
const moment = require('moment');
const net = require('net');
const RE2 = require('re2');

/* An error in a search expression. text is the English, which the API
 * sends as it always has; i18n is its key in the locale files and
 * i18nParams the values for its {placeholders}, so the page can show it in
 * the user's language. Not an Error, a typo in the search box doesn't need
 * a stack in the log.
 */
class QueryError {
  constructor (text, key, params) {
    this.message = text;
    this.i18n = `api.query.${key}`;
    if (params) { this.i18nParams = params; }
  }

  toString () { return this.message; }
}
exports.QueryError = QueryError;

function queryError (text, key, params) {
  return new QueryError(text, key, params);
}

/* A syntax error, from the parser jison makes. Its text is
 * "Parse error on line N:", where in the expression, then what was expected
 */
parser.parseError = function (str, hash) {
  if (hash.recoverable) { return this.trace(str); }
  const m = str.match(/^Parse error on line (\d+):\n([\s\S]*)\nExpecting (.*), got ('.*')$/);
  if (m) {
    throw queryError(str, 'parseError', { line: m[1], position: m[2], expected: m[3], got: m[4] });
  }
  const error = new Error(str);
  error.hash = hash;
  throw error;
};

/* Given a field name, if prefixed with 'db:' return dbFieldsMap entry (i.e., looked up according to
 * the OpenSearch/Elasticsearch field name); otherwise return fieldsMap entry (see #1461)
 */
function getFieldInfo (yy, field) {
  let info = null;

  if (field.startsWith('db:')) {
    const dbField = field.substring(3);
    if (yy.dbFieldsMap[dbField]) {
      info = yy.dbFieldsMap[dbField];
    }
  } else if (yy.fieldsMap[field]) {
    info = yy.fieldsMap[field];
  }

  // console.log('getFieldInfo', field, info);
  return info;
}

/* The most work a parse, with the views in it, can make. A value in a terms is 1, each
 * other clause CLAUSE_COST. Lists of 65,536, the most OpenSearch takes, fit even on every ip field.
 */
const MAX_COST = 4000000;
const CLAUSE_COST = 10;
function addCost (yy, cost) {
  yy.cost ??= { total: 0 };
  yy.cost.total += cost;
  if (yy.cost.total > MAX_COST) { throw queryError('Expression has too many values, use shorter lists', 'tooManyValues'); }
}

/* Build a list of all the field infos for ip field types.
 * Can specify if a port field needs to be available for the type or not
 */
function getIpInfoList (yy, needPort) {
  yy.ipInfos ??= {};
  return (yy.ipInfos[needPort] ??= makeIpInfoList(yy, needPort));
}

function makeIpInfoList (yy, needPort) {
  const ors = [];
  const completed = {};

  for (const field in yy.fieldsMap) {
    const info = yy.fieldsMap[field];

    // If ip itself or not an ip field stop; a shorthand for other ip fields
    // (ip.srcdst, ip.dns.all) has no column of its own, its fields are here
    if (field === 'ip' || info.type !== 'ip' || info.regex) { continue; }

    // Already completed
    if (completed[info.dbField]) { continue; }
    completed[info.dbField] = 1;

    // If port specified then skip ips without ports
    if (needPort && !info.portField) {
      continue;
    }

    if (info.requiredRight && yy[info.requiredRight] !== true) {
      continue;
    }

    ors.push(info);
  }

  return ors.sort((a, b) => { return a.exp.localeCompare(b.exp); });
}

function getRegexInfoList (yy, info) {
  yy.regexInfos ??= new Map();
  if (!yy.regexInfos.has(info.regex)) { yy.regexInfos.set(info.regex, makeRegexInfoList(yy, info)); }
  return yy.regexInfos.get(info.regex);
}

function makeRegexInfoList (yy, info) {
  const regex = new RegExp(info.regex);
  const ors = [];
  const completed = [];
  for (const f in yy.fieldsMap) {
    if (f.match(regex) && !completed[yy.fieldsMap[f].dbField]) {
      if (yy.fieldsMap[f].requiredRight && yy[yy.fieldsMap[f].requiredRight] !== true) {
        continue;
      }
      ors.push(yy.fieldsMap[f]);
      completed[yy.fieldsMap[f].dbField] = 1;
    }
  }

  return ors.sort((a, b) => { return a.exp.localeCompare(b.exp); });
}

/* Do all the magic around ip field parsing.
 * Supports many formats such as
 * ip
 * ip/cidr
 * ip1 = ip1.0.0.0/24
 * ip1.ip2 = ip1.ip2.0.0/16
 * ip1.ip2.ip3 = ip1.ip2.ip3.0/8
 * All of the above with a :port(v4) or .port(v6) at the end
 * Arrays of all of the above
 */
function parseIpPort (yy, field, ipPortStr) {
  const dbField = getFieldInfo(yy, field).dbField;

  // Have just a single ip, create obj for it
  function parseSingleIp (exp, singleDbField, singleIp, singlePort) {
    let singleObj;
    addCost(yy, 1);

    if (singlePort !== -1 && !(/^\d+$/.test(String(singlePort)) && +singlePort <= 65535)) {
      throw queryError(singlePort + ' not a valid port', 'invalidPort', { port: singlePort });
    }

    if (singleIp !== undefined) {
      // an address, or a block of them (its prefix no longer than the address);
      // net.isIPv6 takes a zone (fe80::1%eth0), which the database doesn't
      const [addr, prefix, extra] = singleIp.split('/');
      const v4 = net.isIPv4(addr);
      if (extra !== undefined || addr.includes('%') || !(v4 || net.isIPv6(addr)) ||
          (prefix !== undefined && !(/^\d+$/.test(prefix) && +prefix <= (v4 ? 32 : 128)))) {
        throw queryError(singleIp + ' not a valid ip', 'invalidIp', { ip: singleIp });
      }

      singleObj = { term: {} };
      singleObj.term[singleDbField] = singleIp;
    }

    if (singlePort !== -1) {
      const expInfo = getFieldInfo(yy, exp);
      if (expInfo.portField) {
        singleObj = { bool: { filter: [singleObj, { term: {} }] } };
        singleObj.bool.filter[1].term[expInfo.portField] = singlePort;
      } else {
        throw queryError(exp + " doesn't support port", 'noPort', { field: exp });
      }

      if (singleIp === undefined) {
        singleObj = singleObj.bool.filter[1];
      }
    }

    return singleObj;
  }

  // Special case of ip=
  function parseAllIp (allIp, allPort) {
    const infos = getIpInfoList(yy, allPort !== -1);
    addCost(yy, infos.length * CLAUSE_COST);

    const ors = [];
    for (const info of infos) {
      const allObj = parseSingleIp(info.exp, info.dbField, allIp, allPort);
      if (allObj) {
        ors.push(allObj);
      }
    }

    return { bool: { should: ors } };
  }

  let obj;

  ipPortStr = ipPortStr.trim();

  // We really have a list of them
  if (isArrayFull(ipPortStr)) {
    if (ListToArray(ipPortStr).some(item => item === '')) { throw queryError(ipPortStr + ' not a valid ip', 'invalidIp', { ip: ipPortStr }); }

    // Optimize OR by combining term into terms when we can. An item on every ip
    // field (ip == [a,b]) is itself the ors of those fields, combined per field too
    const listOR = [];
    const terms = {};
    const combine = (l) => {
      if (l.bool?.should && Object.keys(l).length === 1 && Object.keys(l.bool).length === 1) {
        l.bool.should.forEach(combine);
        return;
      }
      if (l.term === undefined) {
        listOR.push(l);
        return;
      }
      const key = Object.keys(l.term)[0];
      if (terms[key] === undefined) {
        terms[key] = [];
        listOR.push({ terms: { [ key ]: terms[key] } });
      }
      terms[key].push(l.term[key]);
    };

    // On every ip field the items without a port are the same values, so those terms share one list
    if (dbField === 'ipall' && !isArrayAND(ipPortStr)) {
      const infos = getIpInfoList(yy, false);
      const items = ListToArray(ipPortStr);
      if (items.length > 1 && infos.length > 0) {
        let values;
        for (const item of items) {
          const { ip, port } = splitIpPort(item);
          if (port !== -1) {
            combine(parseAllIp(ip, port));
            continue;
          }
          if (values === undefined) {
            values = [];
            for (const info of infos) { listOR.push({ terms: { [info.dbField]: values } }); }
          }
          addCost(yy, infos.length);
          values.push(parseSingleIp(infos[0].exp, 'ip', ip, -1).term.ip);
        }
        return { bool: { should: listOR } };
      }
    }

    const listAND = ListToArrayMap(ipPortStr, str => parseIpPort(yy, field, str));

    // Optimize 1 item in array
    if (listAND.length === 1) {
      return listAND[0]
    }

    if (isArrayAND(ipPortStr)) {
      return { bool: { filter: listAND } };
    }

    listAND.forEach(combine);

    return { bool: { should: listOR } };
  }

  const { ip, port } = splitIpPort(ipPortStr);
  if (dbField !== 'ipall') {
    return parseSingleIp(field, dbField, ip, port);
  } else {
    return parseAllIp(ip, port);
  }
}

/* One ip, port or both as { ip, port }, ip is undefined when there is none and port -1 */
function splitIpPort (ipPortStr) {
  ipPortStr = ipPortStr.trim();

  // Support ':80' and '.80'
  if ((ipPortStr[0] === ':' && ipPortStr[1] !== ':') ||
      (ipPortStr[0] === '.')) {
    if (!/^\d+$/.test(ipPortStr.slice(1))) { throw queryError(ipPortStr.slice(1) + ' not a valid port', 'invalidPort', { port: ipPortStr.slice(1) }); }
    return { ip: undefined, port: +ipPortStr.slice(1) };
  }

  // Support ip4: '10.10.10.10' '10.10.10/16:80' '10.10.10:80' '10.10.10/16'
  // Support ip6: '1::2' '1::2/16.80' '1::2.80' '1::2/16'
  let ip;
  let port = -1;
  const colons = ipPortStr.split(':');

  if (ipPortStr.includes('::') || colons.length > 2) { // Double colon or more than 1 colon is ip6
    // Everything after . is port, except an ip6 can end in an ip4 (::ffff:1.2.3.4) whose dots aren't
    let ip6;
    let port6;
    const ip4end = ipPortStr.match(/^(.*:\d+\.\d+\.\d+\.\d+)(\/\d+)?(?:\.(.*))?$/);
    if (ip4end) {
      ip6 = ip4end[1] + (ip4end[2] ?? '');
      port6 = ip4end[3];
    } else {
      const dots = ipPortStr.split('.');
      if (dots.length > 2) { throw queryError(ipPortStr + ' not a valid ip', 'invalidIp', { ip: ipPortStr }); }
      ip6 = dots[0];
      port6 = dots[1];
    }
    if (!ip6.includes(':')) { throw queryError(ipPortStr + ' not a valid ip', 'invalidIp', { ip: ipPortStr }); }
    if (port6 !== undefined && port6 !== '') {
      port = port6;
    }

    // An ip4 written as ip6 is searched as the ip4 it is
    const mapped = ip6.match(/^::ffff:(\d+\.\d+\.\d+\.\d+)(?:\/(\d+))?$/i);
    if (mapped && (mapped[2] === undefined || +mapped[2] >= 96)) {
      ip = mapped[1];
      if (mapped[2] !== undefined && mapped[2] !== '128') {
        ip = `${ip}/${+mapped[2] - 96}`;
      }
    } else if (ipPortStr.includes('::')) { // Double colon is ip6 with 0 filled
      // Everything before the port is ip and slash
      ip = ip6;
    } else {
      const slash = ip6.split('/');
      const colons2 = slash[0].split(':');

      // If the last one is empty just pretend : isn't there, for auto complete
      if (colons2[colons2.length - 1] === '') {
        colons2.length--;
      }

      // An ip4 at the end is 2 of the 8 groups
      const groups = colons2.length + (ip4end ? 1 : 0);

      if (slash[1] === undefined) {
        slash[1] = `${16*groups}`;
      }

      if (groups < 8) {
        ip = colons2.join(':') + '::';
      } else {
        ip = colons2.join(':');
      }

      // Add the slash back to the ip
      if (slash[1] && slash[1] !== '128') {
        ip = `${ip}/${slash[1]}`;
      }
    }
  } else {
    // everything after : is port
    if (colons.length > 1 && colons[1] !== '') {
      port = colons[1];
    }

    // Have to do extra because we allow shorthand for /8, /16, /24
    const slash = colons[0].split('/');
    const dots = slash[0].split('.');

    // If the last one is empty just pretend . isn't there, for auto complete
    if (dots[dots.length - 1] === '') {
      dots.length--;
    }

    switch (dots.length) {
    case 4:
      ip = `${dots[0]}.${dots[1]}.${dots[2]}.${dots[3]}`;
      break;
    case 3:
      ip = `${dots[0]}.${dots[1]}.${dots[2]}.0`;
      if (slash[1] === undefined) { slash[1] = '24'; }
      break;
    case 2:
      ip = `${dots[0]}.${dots[1]}.0.0`;
      if (slash[1] === undefined) { slash[1] = '16'; }
      break;
    case 1:
      if (dots[0].length > 0) {
        ip = `${dots[0]}.0.0.0`;
        if (slash[1] === undefined) { slash[1] = '8'; }
      }
      break;
    case 0:
      break;
    default:
      // too many parts, with a port (1.2.3.4.5:80) it used to search the port alone
      throw queryError(ipPortStr + ' not a valid ip', 'invalidIp', { ip: ipPortStr });
    }

    // Add the slash back to the ip, when there is one (:80 has none)
    if (ip !== undefined && slash[1] && slash[1] !== '32') {
      ip = `${ip}/${slash[1]}`;
    }
  }

  // Nothing to search for (an empty ip, /16 alone) used to be a query matching everything
  if (ip === undefined && port === -1) { throw queryError(ipPortStr + ' not a valid ip', 'invalidIp', { ip: ipPortStr }); }

  return { ip, port };
}

function stripQuotes (str) {
  if (str[0] === '"') {
    str = str.substring(1, str.length - 1);
  }
  return str;
}

function formatExists (yy, field, op) {
  const info = getFieldInfo(yy, field);
  if (!info) { throw queryError('Unknown field ' + field, 'unknownField', { field }); }

  if (info.requiredRight && yy[info.requiredRight] !== true) {
    throw queryError(field + ' - permission denied, ask your Arkime admin to give you access using + on Users tab', 'permissionDenied', { field });
  }

  if (info.regex) {
    const regex = new RegExp(info.regex);
    const obj = [];
    const completed = [];
    for (const f in yy.fieldsMap) {
      if (f.match(regex) && !completed[yy.fieldsMap[f].dbField]) {
        if (yy.fieldsMap[f].requiredRight && yy[yy.fieldsMap[f].requiredRight] !== true) {
          continue;
        }
        obj.push(formatExists(yy, f, 'eq'));
        completed[yy.fieldsMap[f].dbField] = 1;
      }
    }
    if (op === 'ne') {
      return { bool: { must_not: obj } };
    } else {
      return { bool: { should: obj } };
    }
  }

  // ip is every ip field, it has no column of its own
  if (field === 'ip') {
    const obj = getIpInfoList(yy, false).map(ipInfo => formatExists(yy, ipInfo.exp, 'eq'));
    return op === 'ne' ? { bool: { must_not: obj } } : { bool: { should: obj } };
  }

  if (op === 'ne') {
    return { bool: { must_not: { exists: { field: field2Raw(yy, field) } } } };
  }

  return { exists: { field: field2Raw(yy, field) } };
}

function formatQuery (yy, field, op, value, completed) {
  completed ??= {};
  // console.log("field", field, "op", op, "value", value);
  // console.log("yy", util.inspect(yy, false, 50));
  if (value[0] === '/' && value[value.length - 1] === '/') {
    checkRegex(value);
  }

  const info = getFieldInfo(yy, field);
  if (!info) { throw queryError('Unknown field ' + field, 'unknownField', { field }); }

  if (info.requiredRight && yy[info.requiredRight] !== true) {
    throw queryError(field + ' - permission denied, ask your Arkime admin to give you access using + on Users tab', 'permissionDenied', { field });
  }

  // A quoted value is one literal string, a , inside it doesn't start a $shortcut
  if (value[0] === '"' && value[value.length - 1] === '"') {
    return formatNormalQuery(yy, field, op, value, completed);
  }

  const nonShortcuts = ListToArray(value, true);

  const shortcutsObj = formatShortcutsQuery(yy, field, op, value);
  if (nonShortcuts.length === 0) {
    // A $shortcut* matching none would otherwise drop the clause, so it matches everything
    if (!shortcutsObj) { throw queryError(value + ' - no shortcuts match', 'noShortcutsMatch', { value }); }
    return shortcutsObj;
  }

  if (!shortcutsObj) { return formatNormalQuery(yy, field, op, value, completed); }

  if (op === 'eq') { return { bool: { should: [formatNormalQuery(yy, field, op, value, completed), shortcutsObj] } }; }

  // Not either of them, so both have to be the eq version
  return { bool: { must_not: [formatNormalQuery(yy, field, 'eq', value, completed), formatShortcutsQuery(yy, field, 'eq', value)] } };
}

function formatShortcutsQuery (yy, field, op, value, shortcutParent) {
  const info = getFieldInfo(yy, field);
  const fieldType = info ? yy.shortcutTypeMap[info.type2 || info.type] : undefined;
  const shortcuts = ListToArrayShortcuts(yy, value, fieldType);
  if (shortcuts.length === 0) { return undefined; }

  if (isArrayAND(value)) { throw queryError(value + ' - AND array not supported with shortcuts', 'shortcutAndList', { value }); }

  let obj;

  if (op !== 'eq' && op !== 'ne') {
    throw queryError('Shortcuts only support == and !=', 'shortcutOperator');
  }

  obj = { bool: {} };

  let operation = 'should';
  if (op === 'ne') {
    operation = 'must_not';
  }
  obj.bool[operation] = [];

  for (const shortcut of shortcuts) {
    let shortcutVal = value = shortcut.substr(1); /* remove $ */

    // $internal falls back to private address space when the search can't
    // see a saved ip shortcut by that name: never created, deleted, not
    // shared, or another type. It searches as its values written out would
    const saved = yy.shortcuts && Object.hasOwn(yy.shortcuts, shortcutVal) ? yy.shortcuts[shortcutVal] : undefined;
    const fallback = yy.defaultShortcuts && Object.hasOwn(yy.defaultShortcuts, shortcutVal) ? yy.defaultShortcuts[shortcutVal] : undefined;
    if (fallback && fallback[fieldType] && !saved?._source?.[fieldType]?.length) {
      (shortcutParent || obj).bool[operation].push(formatNormalQuery(yy, field, 'eq', '[' + fallback[fieldType].join(',') + ']', {}));
      continue;
    }

    if (!saved) {
      throw fallback
        ? queryError('shortcut must be of type ' + fieldType, 'shortcutType', { type: fieldType })
        : queryError(shortcutVal + ' - Shortcut not found', 'shortcutNotFound', { shortcut: shortcutVal });
    }

    const shortcutObj = yy.shortcuts[shortcutVal];

    const type = info.type2 || info.type;
    const shortcutType = yy.shortcutTypeMap[type];

    if (!shortcutType) {
      throw queryError('Unsupported field type: ' + type, 'unsupportedFieldType', { type });
    }

    if (!shortcutObj._source[shortcutType]) {
      throw queryError('shortcut must be of type ' + shortcutType, 'shortcutType', { type: shortcutType });
    }

    const terms = {};

    switch (type) {
    case 'ip':
      // every ip field, or a shorthand's own (ip.srcdst, ip.dns.all), each
      // looking the shortcut up; a shorthand has no column of its own
      if (field === 'ip' || info.regex) {
        const infos = field === 'ip' ? getIpInfoList(yy, false) : getRegexInfoList(yy, info);
        for (const ipInfo of infos) {
          formatShortcutsQuery(yy, ipInfo.exp, op, '$' + value, obj);
        }
      } else {
        terms[info.dbField] = {
          index: `${yy.prefix}lookups`,
          id: shortcutObj._id,
          path: 'ip'
        };
        if (shortcutParent) {
          obj = shortcutParent;
        }
        obj.bool[operation].push({ terms });
      }
      break;
    case 'integer':
      // a shorthand (port) has no column of its own, each of its fields looks the shortcut up
      for (const intInfo of (info.regex ? getRegexInfoList(yy, info) : [info])) {
        obj.bool[operation].push({
          terms: {
            [intInfo.dbField]: {
              index: `${yy.prefix}lookups`,
              id: shortcutObj._id,
              path: 'number'
            }
          }
        });
      }
      break;
    case 'lotermfield':
    case 'lotextfield':
    case 'termfield':
    case 'textfield':
    case 'uptermfield':
    case 'uptextfield':
      if (info.regex) {
        const infos = getRegexInfoList(yy, info);
        for (const i of infos) {
          const terms = {};
          terms[i.dbField] = {
            index: `${yy.prefix}lookups`,
            id: shortcutObj._id,
            path: 'string'
          };
          obj.bool[operation].push({ terms });
        }
      } else {
        terms[info.dbField] = {
          index: `${yy.prefix}lookups`,
          id: shortcutObj._id,
          path: 'string'
        };
        obj.bool[operation].push({ terms });
      }
      break;
    default:
      throw queryError('Unsupported field type: ' + type, 'unsupportedFieldType', { type });
    }
  }

  if (obj?.bool?.should?.length === 1) {
    obj = obj.bool.should[0];
  }

  return obj;
}

function formatNormalQuery (yy, field, op, value, completed) {
  let obj;
  const info = getFieldInfo(yy, field);
  addCost(yy, CLAUSE_COST);

  if (info.regex) {
    const infos = getRegexInfoList(yy, info);
    obj = [];
    for (const i of infos) {
      if (completed[i.dbField]) { continue; }
      completed[i.dbField] = 1;
      obj.push(formatQuery(yy, i.exp, (op === 'ne' ? 'eq' : op), value, completed));
    }

    if (op === 'ne') {
      return { bool: { must_not: obj } };
    } else {
      return { bool: { should: obj } };
    }
  }

  const type = info.type2 || info.type;
  if (type !== 'ip' && isArrayStart(value)) { // parseIpPort counts its own
    const items = value.split(',').length;
    addCost(yy, items * (isArrayAND(value) || type === 'date' || info.type.includes('textfield') ? CLAUSE_COST : 1));
  }

  switch (type) {
  case 'ip':
    if (value[0] === '/') { throw queryError(value + ' - Regex not supported for ip queries', 'regexNotForIp', { value }); }

    if (value.indexOf('*') !== -1) { throw queryError(value + ' - Wildcard not supported for ip queries', 'wildcardNotForIp', { value }); }

    if (value === 'ipv4') {
      value = '0.0.0.0/0';
    } else if (value === 'ipv6' && (op === 'eq' || op === 'ne')) {
      // Every address outside the ip4 block. Not "isn't ip4", a session without the field is that too
      const ip6 = (ip6DbField) => {
        return { bool: { should: [{ range: { [ip6DbField]: { lt: '0.0.0.0' } } }, { range: { [ip6DbField]: { gt: '255.255.255.255' } } }] } };
      };
      obj = field === 'ip' ? { bool: { should: getIpInfoList(yy, false).map(ipInfo => ip6(ipInfo.dbField)) } } : ip6(info.dbField);
      return op === 'eq' ? obj : { bool: { must_not: obj } };
    }

    if (op === 'eq') {
      return parseIpPort(yy, field, value);
    }
    if (op === 'ne') {
      return { bool: { must_not: parseIpPort(yy, field, value) } };
    }

    if (isArrayStart(value)) { throw queryError(value + ' - List queries not supported for gt/lt queries - ' + value, 'listNotForRange', { value }); }

    // a range compares single addresses, not a block or a port
    if (!net.isIP(stripQuotes(value))) { throw queryError(value + ' not a valid ip, a range takes a single address', 'rangeNeedsOneIp', { value }); }

    // ip is every ip field, it has no column of its own
    if (field === 'ip') {
      return { bool: { should: getIpInfoList(yy, false).map(ipInfo => formatNormalQuery(yy, ipInfo.exp, op, value, completed)) } };
    }

    obj = { range: {} };
    obj.range[info.dbField] = {};
    obj.range[info.dbField][op] = stripQuotes(value);
    return obj;
  case 'integer':
    if (value[0] === '/') { throw queryError(value + ' - Regex queries not supported for integer queries', 'regexNotForInteger', { value }); }

    if (op === 'eq' || op === 'ne') {
      obj = termOrTermsInt(info.dbField, value, fieldTransform(info));
      if (op === 'ne') {
        obj = { bool: { must_not: obj } };
      }
      return obj;
    }

    if (isArrayStart(value)) { throw queryError(value + ' - List queries not supported for gt/lt queries - ' + value, 'listNotForRange', { value }); }

    obj = { range: {} };
    obj.range[info.dbField] = {};
    obj.range[info.dbField][op] = toInt(intTransform(stripQuotes(value), fieldTransform(info)));
    return obj;
  case 'float':
    if (value[0] === '/') { throw queryError(value + ' - Regex queries not supported for float queries', 'regexNotForFloat', { value }); }

    if (op === 'eq' || op === 'ne') {
      obj = termOrTermsFloat(info.dbField, value);
      if (op === 'ne') {
        obj = { bool: { must_not: obj } };
      }
      return obj;
    }

    if (isArrayStart(value)) { throw queryError(value + ' - List queries not supported for gt/lt queries - ' + value, 'listNotForRange', { value }); }

    obj = { range: {} };
    obj.range[info.dbField] = {};
    obj.range[info.dbField][op] = parseFloat(value);
    return obj;
  case 'lotermfield':
  case 'lotextfield':
    if (op === 'eq') { return stringQuery(yy, field, value.toLowerCase()); }
    if (op === 'ne') { return { bool: { must_not: stringQuery(yy, field, value.toLowerCase()) } }; }
    throw queryError("Invalid operator '" + op + "' for " + field, 'invalidOperator', { op, field });
  case 'termfield':
  case 'textfield':
    if (op === 'eq') { return stringQuery(yy, field, value); }
    if (op === 'ne') { return { bool: { must_not: stringQuery(yy, field, value) } }; }
    throw queryError("Invalid operator '" + op + "' for " + field, 'invalidOperator', { op, field });
  case 'uptermfield':
  case 'uptextfield':
    if (op === 'eq') { return stringQuery(yy, field, value.toUpperCase()); }
    if (op === 'ne') { return { bool: { must_not: stringQuery(yy, field, value.toUpperCase()) } }; }
    throw queryError("Invalid operator '" + op + "' for " + field, 'invalidOperator', { op, field });
  case 'fileand':
    if (isArrayStart(value)) { throw queryError(value + ' - List queries not supported for file queries - ' + value, 'listNotForFile', { value }); }

    if (op === 'eq') { return { fileand: stripQuotes(value) }; }
    if (op === 'ne') { return { bool: { must_not: { fileand: stripQuotes(value) } } }; }
    throw queryError(op + ' - not supported for file queries', 'opNotForFile', { op });
  case 'viewand':
    if (isArrayStart(value)) { throw queryError(value + ' - List queries not supported for view queries - ' + value, 'listNotForView', { value }); }

    value = stripQuotes(value);
    if (!yy.views || !yy.views[value]) { throw queryError(value + ' - View not found for user', 'viewNotFound', { view: value }); }

    if (op === 'eq') { return exports.parse(yy.views[value].expression); }
    if (op === 'ne') { return { bool: { must_not: exports.parse(yy.views[value].expression) } }; }
    throw queryError(op + ' - not supported for view queries', 'opNotForView', { op });
  case 'seconds':
    if (value[0] === '/') { throw queryError(value + ' - Regex queries not supported for date queries', 'regexNotForDate', { value }); }

    if (op === 'eq' || op === 'ne') {
      obj = termOrTermsSeconds(info.dbField, value);
      if (op === 'ne') {
        obj = { bool: { must_not: obj } };
      }
      return obj;
    }

    if (isArrayStart(value)) { throw queryError(value + ' - List queries not supported for gt/lt queries - ' + value, 'listNotForRange', { value }); }

    obj = { range: {} };
    obj.range[info.dbField] = {};
    obj.range[info.dbField][op] = parseSeconds(stripQuotes(value));
    return obj;
  case 'date':
    if (value[0] === '/') { throw queryError(value + ' - Regex queries not supported for date queries', 'regexNotForDate', { value }); }

    if (op === 'eq' || op === 'ne') {
      obj = termOrTermsDate(info.dbField, value);
      if (op === 'ne') {
        obj = { bool: { must_not: obj } };
      }
      return obj;
    }

    if (isArrayStart(value)) { throw queryError(value + ' - List queries not supported for gt/lt queries - ' + value, 'listNotForRange', { value }); }

    obj = { range: {} };
    obj.range[info.dbField] = {};
    obj.range[info.dbField][op] = moment.unix(parseSeconds(stripQuotes(value))).format();
    return obj;
  default:
    throw queryError('Unknown field type: ' + info.type, 'unknownFieldType', { type: info.type });
  }
}

function checkRegex (str) {
  let m;
  if ((m = str.match(/^\/(?:\\.|[^/\\\n])*(?:\/|\\\/)/)) && m[0].length !== str.length) {
    throw queryError('Must back slash any forward slashes in regexp query - ' + m[0], 'regexSlash', { regex: m[0] });
  }
}

function field2Raw (yy, field) {
  const info = getFieldInfo(yy, field);
  const dbField = info.dbField;
  if (info.rawField) { return info.rawField; }

  if (dbField.endsWith('.snow')) { return dbField.substring(0, dbField.length - 5) + '.raw'; }

  return dbField;
}

function stringQuery (yy, field, str) {
  const info = getFieldInfo(yy, field);
  let dbField = info.dbField;
  let obj;

  if (str[0] === '/' && str[str.length - 1] === '/') {
    checkRegex(str);

    str = str.substring(1, str.length - 1);
    if (info.transform === 'utf8ToHex') {
      str = utf8RegexToHex(str);
    } else {
      const transform = fieldTransform(info);
      if (transform) {
        str = transform(str);
      }
      // Only a / had to be escaped to be in the regex, every other \ is the regex's own (\. is a dot)
      str = str.replace(/\\(.)/g, (m, c) => c === '/' ? '/' : m);
    }
    dbField = field2Raw(yy, field);
    obj = { regexp: {} };
    obj.regexp[dbField] = str;
    return obj;
  }

  let quoted = false;
  if (str[0] === '"' && str[str.length - 1] === '"') {
    str = str.substring(1, str.length - 1).replace(/\\(")/g, '$1');
    quoted = true;
  } else if (isArrayFull(str)) {
    const rawField = field2Raw(yy, field);
    const strs = ListToArrayMap(str, fieldTransform(info));

    const items = [];
    let terms = null;
    for (const astr of strs) {
      let item;

      if (typeof astr === 'string' && astr[0] === '/' && astr[astr.length - 1] === '/') {
        checkRegex(astr);

        item = { regexp: {} };
        item.regexp[rawField] = astr.substring(1, astr.length - 1);
        addCost(yy, CLAUSE_COST);
        items.push(item);
      } else if (typeof astr === 'string' && astr.indexOf('*') !== -1) {
        if (astr === '*') {
          throw queryError("Please use 'EXISTS!' instead of a '*' in expression", 'useExists');
        }

        let cleanStr = astr;
        if (astr[0] === '"' && astr[astr.length - 1] === '"') {
          cleanStr = astr.substring(1, astr.length - 1).replace(/\\(.)/g, '$1');
        }

        item = { wildcard: {} };
        item.wildcard[rawField] = cleanStr;
        addCost(yy, CLAUSE_COST);
        items.push(item);
      } else {
        let cleanStr = astr;
        if (astr[0] === '"' && astr[astr.length - 1] === '"') {
          cleanStr = astr.substring(1, astr.length - 1).replace(/\\(.)/g, '$1');
        }

        if (info.type.match(/termfield/)) {
          if (isArrayAND(str)) {
            item = { term: {} };
            item.term[dbField] = cleanStr;
            items.push(item);
            continue;
          }

          // Reuse same terms element for all terms query and add to items once
          if (terms === null) {
            terms = { terms: {} };
            terms.terms[dbField] = [];
            items.push(terms);
          }
          terms.terms[dbField].push(cleanStr);
        } else {
          item = { match_phrase: {} };
          item.match_phrase[dbField] = cleanStr;
          items.push(item);
        }
      }
    }

    if (items.length === 1) {
      obj = items[0];
    } else if (isArrayAND(str)) {
      obj = { bool: { filter: items } };
    } else {
      obj = { bool: { should: items } };
    }

    return obj;
  }

  const transform = fieldTransform(info);
  if (transform) {
    str = transform(str);
  }

  // A text field is analyzed, 5.0 is the tokens 5 and 0 there and never the term 5.0
  if (!isNaN(str) && !quoted && !info.type.match(/textfield/)) {
    obj = { term: {} };
    obj.term[dbField] = str;
  } else if (typeof str === 'string' && str.indexOf('*') !== -1) {
    if (str === '*') {
      throw queryError("Please use 'EXISTS!' instead of a '*' in expression", 'useExists');
    }
    dbField = field2Raw(yy, field);
    obj = { wildcard: {} };
    obj.wildcard[dbField] = str;
  } else if (info.type.match(/textfield/)) {
    obj = { match_phrase: {} };
    obj.match_phrase[dbField] = str;
  } else if (info.type.match(/termfield/)) {
    obj = { term: {} };
    obj.term[dbField] = str;
  }

  return obj;
}

if (!global.arkime) global.arkime = {};
global.arkime.utf8ToHex = function (utf8) {
  let hex = Buffer.from(stripQuotes(utf8)).toString('hex').toLowerCase();
  hex = hex.replace(/2a/g, '*');
  return hex;
};

// A regex on a field stored as hex (payload8): each character becomes its hex
// bytes and . one byte (2 hex digits). What a repeat applies to is made a
// group, since a character is 2 or more hex digits.
function utf8RegexToHex (re) {
  const chars = Array.from(re);
  const hex = (c) => Buffer.from(c).toString('hex');
  const atom = (h, next) => (next < chars.length && '*+?{'.includes(chars[next])) ? `(${h})` : h;
  let out = '';

  for (let i = 0; i < chars.length; i++) {
    const c = chars[i];
    if (c === '\\') {
      if (++i >= chars.length) { throw queryError(re + ' - a regex can not end with a \\', 'regexEndsBackslash', { regex: re, backslash: '\\' }); }
      out += atom(hex(chars[i]), i + 1);
    } else if (c === '.') {
      out += atom('..', i + 1);
    } else if ('()|*+?'.includes(c)) {
      out += c;
    } else if (c === '{') {
      const end = chars.indexOf('}', i);
      const repeat = end === -1 ? '' : chars.slice(i, end + 1).join('');
      if (!/^\{\d+(,\d*)?\}$/.test(repeat)) { throw queryError(re + ' - a { is a repeat like {2,3}, or use \\{', 'regexRepeat', { regex: re, brace: '{', example: '{2,3}', escaped: '\\{' }); }
      out += repeat;
      i = end;
    } else if (c === '[') {
      if (chars[i + 1] === '^') { throw queryError(re + ' - a negated character class is not supported on this field', 'regexNegatedClass', { regex: re }); }
      const alts = [];
      for (i++; i < chars.length && chars[i] !== ']'; i++) {
        const from = chars[i] === '\\' ? chars[++i] : chars[i];
        if (from === undefined) { break; }
        if (chars[i + 1] === '-' && chars[i + 2] !== undefined && chars[i + 2] !== ']') {
          i += 2;
          const to = chars[i] === '\\' ? chars[++i] : chars[i];
          const first = from.codePointAt(0);
          const last = to === undefined ? -1 : to.codePointAt(0);
          if (first > last || last > 0x7f) { throw queryError(re + ' - a character class range has to be ascii on this field', 'regexClassAscii', { regex: re }); }
          for (let cp = first; cp <= last; cp++) { alts.push(hex(String.fromCodePoint(cp))); }
        } else {
          alts.push(hex(from));
        }
      }
      if (chars[i] !== ']' || alts.length === 0) { throw queryError(re + ' - a character class has to end with ]', 'regexClassEnd', { regex: re }); }
      out += `(${alts.join('|')})`;
    } else {
      out += atom(hex(c), i + 1);
    }
  }

  return out;
}

global.arkime.dash2Colon = function (str) {
  return str.replace(/-/g, ':');
};

const protocols = {
  'not-ip': 0,
  icmp: 1,
  igmp: 2,
  tcp: 6,
  udp: 17,
  gre: 47,
  esp: 50,
  icmp6: 58,
  icmpv6: 58,
  ospf: 89,
  pim: 103,
  sctp: 132
};

function ipProtocolNumber (text) {
  if (Object.hasOwn(protocols, text)) { return protocols[text]; }
  if (isNaN(text)) { throw queryError('Unknown protocol string ' + text, 'unknownProtocol', { protocol: text }); }
  return +text;
}

global.arkime.ipProtocolLookup = function (text) {
  if (typeof text !== 'string') {
    for (let i = 0; i < text.length; i++) {
      text[i] = ipProtocolNumber(text[i]);
    }
    return text;
  } else {
    return ipProtocolNumber(text);
  }
};

const ethertypes = {
  ipv4: 0x0800,
  arp: 0x0806,
  wol: 0x0842,
  teb: 0x6558,
  rarp: 0x8035,
  vlan: 0x8100,
  ipv6: 0x86dd,
  pause: 0x8808,
  slow: 0x8809,
  mpls: 0x8847,
  'mpls-mc': 0x8848,
  pppoed: 0x8863,
  pppoe: 0x8864,
  eapol: 0x888e,
  profinet: 0x8892,
  ethercat: 0x88a4,
  qinq: 0x88a8,
  goose: 0x88b8,
  sv: 0x88ba,
  lldp: 0x88cc,
  macsec: 0x88e5,
  ptp: 0x88f7,
  fcoe: 0x8906,
  fip: 0x8914,
  nsh: 0x894f,
  loopback: 0x9000
};

// Ethertype names and 0x hex to numbers, anything else is left for the number check
global.arkime.ethertypeLookup = function (text) {
  const lower = String(text).toLowerCase();
  if (Object.hasOwn(ethertypes, lower)) { return ethertypes[lower]; }
  if (/^0x[0-9a-f]{1,4}$/.test(lower)) { return parseInt(lower, 16); }
  return text;
};

// Remove the "http://", "https://", etc from http.uri queries
global.arkime.removeProtocol = function (text) {
  if (text[0] === '/' && text[text.length - 1] === '/') {
    return text;
  }
  text = text.replace(/^[a-z]+:\/\//i, '');
  return text;
};

// Remove the "http://", "https://" and after the first slash, etc from host queries
global.arkime.removeProtocolAndURI = function (text) {
  if (text[0] === '/' && text[text.length - 1] === '/') {
    return text;
  }
  text = text.replace(/^[a-z]+:\/\//i, '');
  text = text.replace(/\/.*/, '');
  return text;
};

function isArrayAND(value) {
  return (value[0] === ']');
}

function isArrayStart(value) {
  if (value[0] === '[' || value[0] === ']') {
    return true;
  }
  return false;
}

function isArrayFull(value) {
  if (value[0] === '[' && value[value.length - 1] === ']') {
    return true;
  }
  if (value[0] === ']' && value[value.length - 1] === '[') {
    return true;
  }
  return false;
}


// A list's items: split at its commas, but not an escaped one (\,) or one in
// a quoted item ("a,b"), each without the space around it (a quoted item keeps
// what is inside its quotes); \, and \\ are made , and \. A quote that never
// closes isn't one: from its item on every comma splits (quotes false)
function splitListItems (text, quotes = true) {
  const items = [];
  let item = '';
  let quoted = false;
  let itemStart = 0;
  for (let i = 0; i < text.length; i++) {
    const c = text[i];
    if (c === '\\' && i + 1 < text.length) {
      const next = text[++i];
      item += (next === ',' || next === '\\') ? next : c + next;
      continue;
    }
    // a quote opens a quoted item where the item starts, and closes it
    if (quotes && c === '"' && (quoted || item.trim() === '')) { quoted = !quoted; }
    if (c === ',' && !quoted) {
      items.push(item.trim());
      item = '';
      itemStart = i + 1;
      continue;
    }
    item += c;
  }
  if (quoted) { return items.concat(splitListItems(text.slice(itemStart), false)); }
  items.push(item.trim());
  return items;
}

function ListToArray (text, always) {
  if (isArrayFull(text)) {
    text = text.substring(1, text.length - 1);
  } else if (!always) {
    return text;
  }

  return splitListItems(text).filter(part => part.trim()[0] !== '$');
}

// Field docs, and so transform, can come from sensors, only use our own functions
function fieldTransform (info) {
  if (typeof info.transform !== 'string' || !Object.hasOwn(global.arkime, info.transform)) { return undefined; }
  return typeof global.arkime[info.transform] === 'function' ? global.arkime[info.transform] : undefined;
}

function ListToArrayMap (text, mapCb, always) {
  let list = ListToArray(text, always);

  if (!mapCb || !Array.isArray(list)) { return list; }

  return list.map(mapCb);
}

// A $name* matches the saved shortcuts by those names, and a default one
// (internal) only for a field of its type, so it doesn't fail other searches
function ListToArrayShortcuts (yy, text, fieldType) {
  if (isArrayFull(text)) {
    text = text.substring(1, text.length - 1);
  }

  const strs = [...new Set(splitListItems(text).filter(part => part.trim()[0] === '$'))];
  const nstrs = new Set();
  for (let i = 0; i < strs.length; i++) {
    const str = strs[i];

    if (str.match(/[*?]/)) {
      const re = new RE2('^' + str.substring(1).replace(/\*/g, '.*').replace(/\?/g, '.') + '$');
      const shortcuts = yy.shortcuts || {};
      const defaults = Object.keys(yy.defaultShortcuts || {}).filter(name => yy.defaultShortcuts[name][fieldType]);
      for (const s of new Set([...Object.keys(shortcuts), ...defaults])) {
        if (!s.match(re)) { continue; }
        if (yy.wildcardShortcut && Object.hasOwn(shortcuts, s) && !yy.wildcardShortcut(shortcuts[s])) { continue; }
        nstrs.add('$' + s);
      }
    } else {
      nstrs.add(str);
    }
  }

  return [...nstrs];
}

// Integer fields with a transform (ethertype) can be searched by name
function intTransform (str, transform) {
  return transform ? String(transform(str)) : str;
}

// parseInt takes the digits a string starts with (1e3 is 1, 5.5 is 5) and is NaN for the rest
function toInt (str) {
  if (!/^-?\d+$/.test(str)) { throw queryError(str + ' is not a number', 'notANumber', { value: str }); }
  return parseInt(str);
}

function termOrTermsInt (dbField, str, transform) {
  let obj = {};
  if (isArrayFull(str)) {
    // A list item is a number or a range of them
    const items = ListToArray(str).map(x => {
      x = intTransform(stripQuotes(x), transform);
      const match = x.match(/^(-?\d+)-(-?\d+)$/);
      if (match) {
        return { range: { [dbField]: { gte: parseInt(match[1]), lte: parseInt(match[2]) } } };
      }
      return toInt(x);
    });

    if (isArrayAND(str)) {
      return { bool: { filter: items.map(item => typeof item === 'number' ? { term: { [dbField]: item } } : item) } };
    }

    const numbers = items.filter(item => typeof item === 'number');
    const ranges = items.filter(item => typeof item !== 'number');
    if (ranges.length === 0) {
      return { terms: { [dbField]: numbers } };
    }
    const ors = numbers.length > 0 ? [{ terms: { [dbField]: numbers } }, ...ranges] : ranges;
    return ors.length === 1 ? ors[0] : { bool: { should: ors } };
  } else {
    str = intTransform(stripQuotes(str), transform);
    let match;
    // Anchored and unambiguous, the unanchored version was quadratic on long digit strings
    if ((match = str.match(/^(-?\d+)-(-?\d+)$/))) {
      obj = { range: {} };
      obj.range[dbField] = { gte: parseInt(match[1]), lte: parseInt(match[2]) };
      return obj;
    } else if (!str.match(/^-?\d+$/)) {
      throw queryError(str + ' is not a number', 'notANumber', { value: str });
    }
    obj = { term: {} };
    obj.term[dbField] = parseInt(str);
  }
  return obj;
}

function termOrTermsFloat (dbField, str) {
  let obj = {};
  if (isArrayFull(str)) {
    if (isArrayAND(str)) {
      obj.bool = {
        filter: ListToArray(str).map(x => {
          const o = { term: {} };
          o.term[dbField] = parseFloat(x);
          return o;
        })
      };
      return obj;
    }

    obj = { terms: {} };
    obj.terms[dbField] = ListToArray(str).map(x => parseFloat(x));
  } else {
    str = stripQuotes(str);
    let match;
    if (str.match(/^-?\d+$/) || str.match(/^-?\d+\.\d+$/)) {
      // good non range
    } else if ((match = str.match(/^(-?(?:\d+(?:\.\d*)?|\.\d+))-(-?(?:\d+(?:\.\d*)?|\.\d+))$/))) {
      obj = { range: {} };
      obj.range[dbField] = { gte: parseFloat(match[1]), lte: parseFloat(match[2]) };
      return obj;
    } else if (!(str.match(/^-?\d+$/) || str.match(/^-?\d+\.\d+$/))) {
      throw queryError(str + ' is not a float', 'notAFloat', { value: str });
    }
    obj = { term: {} };
    obj.term[dbField] = parseFloat(str);
  }
  return obj;
}

function termOrTermsSeconds (dbField, str) {
  let obj = {};
  if (isArrayFull(str)) {
    if (isArrayAND(str)) {
      obj.bool = {
        filter: ListToArray(str).map(x => {
          const o = { term: {} };
          o.term[dbField] = parseSeconds(x);
          return o;
        })
      };
      return obj;
    }

    obj = { terms: {} };
    obj.terms[dbField] = ListToArray(str).map(x => parseSeconds(x));
  } else {
    str = parseSeconds(stripQuotes(str));
    obj = { term: {} };
    obj.term[dbField] = str;
  }
  return obj;
}

// This uses weird gte/lte range of the same date because if you give a second
// date, you want everything that happen from 0ms-1000ms, not just at 0ms
function termOrTermsDate (dbField, str) {
  if (isArrayFull(str)) {
    const items = []
    for (const astr of ListToArray(str)) {
      const d = moment.unix(parseSeconds(stripQuotes(astr))).format();
      const r = { range: {} };
      r.range[dbField] = { gte: d, lte: d };
      items.push(r);
    }


    if (isArrayAND(str)) {
      return { bool: { filter: items } };
    } else {
      return { bool: { should: items } };
    }
  }

  const d = moment.unix(parseSeconds(stripQuotes(str))).format();
  const obj = { range: {} };
  obj.range[dbField] = { gte: d, lte: d };
  return obj;
}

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

function parseSeconds (str) {
  let m, n;
  if ((m = str.match(/^([+-])(\d*)([a-z]*)([@]*)([a-z0-9]*)/))) {
    const d = moment();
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
    const d = moment();
    const snap = str2format(m[1]);

    d.startOf(snap);
    if ((n = m[1].match(/^(w|week|weeks)(\d+)$/))) {
      d.day(n[2]);
    }
    return d.unix();
  }

  const d = new moment(str, ['YYYY/MM/DD HH:mm:ss', 'YYYY/MM/DD HH:mm:ss Z', moment.ISO_8601]);
  if (d.isValid()) { return d.unix(); }

  // The UI display format can end in a timezone abbreviation (2026/07/27 09:33:05 UTC),
  // which moment can't parse but Date.parse can
  const ms = Date.parse(str);
  if (Number.isNaN(ms)) { throw queryError(str + ' is not a valid date', 'invalidDate', { value: str }); }
  return Math.floor(ms / 1000);
}
