/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Finds the keys in common/vueapp/locales/en.json that no code uses, so they can
be removed from every locale. A key counts as used when the app code has it as
a string, or when the code builds keys that could be it:

  $t(`search.last${p.unit}s`)            search.last*s
  $t('hunts.status.' + status)           hunts.status.*
  `files.${opt.id}Help`                  files.*Help, even outside a t() call
  v-i18n-value="'search.timeBounding-'"  search.timeBounding-*
  $tm('help.notes')                      help.notes and every key under it

What the code fills in is taken to be one part of a key, without dots. Outside
a t() call only a key with more than its section written out counts, since
'parliament.' + key and `sessions.${format}` are a config setting and a file
name.

A built key can match more keys than the code ever makes, so this errs
toward keeping a key. Check what it reports before removing anything: a key
can also be built in ways it can't follow, like from a variable alone or
with a dot in the part the code fills in.

  node tests/localeKeys.mjs unused    list the keys nothing uses
  node tests/localeKeys.mjs built     list the built keys found, and where

tests/localeKeys.unit.mjs checks the matching for `npm run test:unit`.
*/
import fs from 'node:fs';
import path from 'node:path';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const ROOT = path.join(path.dirname(fileURLToPath(import.meta.url)), '..');

// where the code that uses the locale files is
const APP_DIRS = ['common', 'viewer', 'cont3xt', 'parliament', 'wiseService', 'db'];
const EXTENSIONS = new Set(['.vue', '.js', '.mjs', '.cjs', '.ts', '.pug', '.jade', '.html', '.json']);

// calls whose first argument is a locale key, translate(req, key) on the server
const T_CALL = /(?<![\w$])(?:\$t|t|\$tc|tc|\$te|te|\$tm|tm|\$rt|rt|translate)\s*\(/g;

// every leaf key of a locale, as 'a.b.c'
export function flattenKeys (obj, prefix = '') {
  const keys = [];
  for (const [k, v] of Object.entries(obj)) {
    if (v && typeof v === 'object') {
      keys.push(...flattenKeys(v, `${prefix}${k}.`));
    } else {
      keys.push(`${prefix}${k}`);
    }
  }
  return keys;
}

// the end of the string or template literal that starts at text[i]
function literalEnd (text, i) {
  const quote = text[i];
  for (let j = i + 1; j < text.length; j++) {
    if (text[j] === '\\') { j++; continue; }
    if (text[j] === quote) { return j; }
    if (quote === '`' && text[j] === '$' && text[j + 1] === '{') {
      j = exprEnd(text, j + 2, '}');
      continue;
    }
    if (quote !== '`' && text[j] === '\n') { return -1; }
  }
  return -1;
}

// the index of the closing char of an expression that starts at text[i]
function exprEnd (text, i, stop) {
  let depth = 0;
  for (let j = i; j < text.length; j++) {
    const c = text[j];
    if (c === '\'' || c === '"' || c === '`') {
      const end = literalEnd(text, j);
      if (end === -1) { return text.length; }
      j = end;
    } else if (c === '(' || c === '[' || c === '{') {
      depth++;
    } else if (c === ')' || c === ']' || c === '}') {
      if (depth === 0) { return j; }
      depth--;
    } else if (c === ',' && depth === 0 && stop === ',') {
      return j;
    }
  }
  return text.length;
}

// The parts of a key expression: the text of its string literals, and null
// for anything that is only known when it runs
export function keyParts (expr) {
  const parts = [];
  const add = (part) => {
    if (part === null && parts.at(-1) === null) { return; }
    if (part !== null && typeof parts.at(-1) === 'string') {
      parts[parts.length - 1] += part;
      return;
    }
    parts.push(part);
  };
  for (let i = 0; i < expr.length; i++) {
    const c = expr[i];
    if (/[\s+]/.test(c)) { continue; }
    if (c === '\'' || c === '"') {
      const end = literalEnd(expr, i);
      if (end === -1) { add(null); break; }
      add(expr.slice(i + 1, end));
      i = end;
    } else if (c === '`') {
      const end = literalEnd(expr, i);
      if (end === -1) { add(null); break; }
      const body = expr.slice(i + 1, end);
      for (let j = 0; j < body.length; j++) {
        if (body[j] === '$' && body[j + 1] === '{') {
          add(null);
          j = exprEnd(body, j + 2, '}');
        } else {
          add(body[j] === '\\' ? body[++j] : body[j]);
        }
      }
      i = end;
    } else {
      // a variable, call or other expression, up to the next + outside it
      add(null);
      let depth = 0;
      for (; i < expr.length; i++) {
        const d = expr[i];
        if (d === '\'' || d === '"' || d === '`') {
          const end = literalEnd(expr, i);
          if (end === -1) { return parts; }
          i = end;
        } else if ('([{'.includes(d)) {
          depth++;
        } else if (')]}'.includes(d)) {
          depth--;
        } else if (d === '+' && depth <= 0) {
          break;
        }
      }
    }
  }
  return parts;
}

// a RegExp matching the keys the parts could make, or undefined when the
// parts have no text to go by, since that would match every key
export function partsPattern (parts) {
  if (!parts.some(p => typeof p === 'string' && /\w/.test(p))) { return undefined; }
  const re = parts.map(p => p === null ? '[\\w-]*' : p.replace(/[.*+?^${}()|[\]\\]/g, '\\$&')).join('');
  return new RegExp(`^${re}$`);
}

// The keys a file's code names and the patterns of the keys it builds
export function scanSource (text, sections) {
  const exact = new Set();
  const built = [];
  const addBuilt = (expr, index, inCall) => {
    const parts = keyParts(expr);
    if (!parts.includes(null)) {
      if (parts.length === 1) { exact.add(parts[0]); }
      return;
    }
    // outside a t() call, 'section.' + x is more often a setting or file name
    if (!inCall && parts.length === 2 && parts[1] === null && /^[\w-]+\.$/.test(parts[0])) { return; }
    const pattern = partsPattern(parts);
    if (pattern) {
      built.push({ pattern, expr: expr.trim(), line: text.slice(0, index).split('\n').length });
    }
  };

  // keys written out in full, anywhere
  for (const m of text.matchAll(/(['"`])([A-Za-z_][\w-]*(?:\.[\w-]+)+)\1/g)) {
    exact.add(m[2]);
  }

  // the key argument of each t() call
  for (const m of text.matchAll(T_CALL)) {
    let start = m.index + m[0].length;
    let end = exprEnd(text, start, ',');
    // translate(req, key)
    if (/^\s*req\s*$/.test(text.slice(start, end))) {
      start = end + 1;
      end = exprEnd(text, start, ',');
    }
    addBuilt(text.slice(start, end), start, true);
  }

  // keys built outside a t() call: a template or concatenation that starts
  // with a section of the locale, like `files.${id}Name` or 'files.' + id
  const section = `(?:${[...sections].join('|')})\\.`;
  for (const m of text.matchAll(new RegExp(`\`${section}[^\`]*\\$\\{`, 'g'))) {
    const end = literalEnd(text, m.index);
    if (end !== -1) { addBuilt(text.slice(m.index, end + 1), m.index); }
  }
  for (const m of text.matchAll(new RegExp(`(['"])(${section}(?:[\\w-]+\\.)*[\\w-]*)\\1\\s*\\+`, 'g'))) {
    addBuilt(`'${m[2]}' + x`, m.index);
  }
  // or a prefix the code adds to, like v-i18n-value="'search.timeBounding-'"
  for (const m of text.matchAll(new RegExp(`(['"\`])(${section}(?:[\\w-]+\\.)*[\\w-]*[.-])\\1`, 'g'))) {
    addBuilt(`'${m[2]}' + x`, m.index);
  }

  return { exact, built };
}

function appFiles () {
  const out = execFileSync('git', ['ls-files', '--cached', '--others', '--exclude-standard', '--', ...APP_DIRS], { cwd: ROOT, encoding: 'utf8', maxBuffer: 64 * 1024 * 1024 });
  return out.split('\n').filter(f =>
    f && EXTENSIONS.has(path.extname(f)) &&
    !f.includes('/locales/') && !f.includes('node_modules/') && !f.includes('/dist/') &&
    !f.endsWith('.i18n.json') && !/(^|\/)package(-lock)?\.json$/.test(f) &&
    fs.existsSync(path.join(ROOT, f))
  );
}

// en is the English locale, read from en.json when not given
export function findUnused (en) {
  en ??= JSON.parse(fs.readFileSync(path.join(ROOT, 'common/vueapp/locales/en.json'), 'utf8'));
  const sections = new Set(Object.keys(en));
  const keys = flattenKeys(en).filter(k => !k.startsWith('__meta.'));

  const exact = new Set();
  const built = [];
  for (const file of appFiles()) {
    const scan = scanSource(fs.readFileSync(path.join(ROOT, file), 'utf8'), sections);
    scan.exact.forEach(k => exact.add(k));
    scan.built.forEach(b => built.push({ ...b, file }));
  }

  const used = (key) => {
    if (exact.has(key)) { return true; }
    // a name for a part of the locale, like $tm('help.notes'), uses all of it
    for (let i = key.lastIndexOf('.'); i > 0; i = key.lastIndexOf('.', i - 1)) {
      if (exact.has(key.slice(0, i))) { return true; }
    }
    return built.some(b => b.pattern.test(key));
  };

  return { unused: keys.filter(k => !used(k)), built };
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const cmd = process.argv[2];
  if (cmd === 'unused') {
    const { unused } = findUnused();
    unused.forEach(k => console.log(k));
    console.error(`${unused.length} unused keys`);
  } else if (cmd === 'built') {
    const { built } = findUnused();
    built.forEach(b => console.log(`${b.file}:${b.line}  ${b.expr}  ${b.pattern}`));
  } else {
    console.error('usage: node tests/localeKeys.mjs unused|built');
    process.exit(1);
  }
}
