/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Each app's Help page is one Vue file per language, Help.<language>.vue, with
Help.en.vue as the source. Only the text differs between them: the elements,
attributes, code samples and script are the same in every language. This
finds where a language's page has drifted from the English one, and writes
the x-pl test locale's pages from the English ones.

  node tests/helpI18n.mjs check [language]   report differences (all languages by default)
  node tests/helpI18n.mjs english <language> list the text a language's pages still have in English
  node tests/helpI18n.mjs pseudo             rewrite every Help.x-pl.vue

tests/helpI18n.unit.mjs runs the check for `npm run test:unit`.
*/
import fs from 'node:fs';
import path from 'node:path';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';

const cjsRequire = createRequire(import.meta.url);
const { parse } = cjsRequire('@vue/compiler-dom');

const ROOT = path.join(path.dirname(fileURLToPath(import.meta.url)), '..');

// where each app keeps its Help.<language>.vue files
export const HELP_DIRS = {
  viewer: 'viewer/vueapp/src/components/help',
  cont3xt: 'cont3xt/vueapp/src/components/pages/help',
  parliament: 'parliament/vueapp/src/components/help',
  wise: 'wiseService/vueapp/src/components/help'
};

export const LANGS = ['de', 'es', 'et', 'fr', 'ja', 'ko', 'pt-BR', 'zh', 'x-pl'];

// attributes that hold text for the reader, so they differ between languages
const TEXT_ATTRS = new Set(['title', 'placeholder', 'label', 'alt', 'aria-label']);
// elements that sit inside a sentence: a language may move them around in it
const INLINE = new Set(['a', 'strong', 'em', 'b', 'i', 'code', 'span', 'sup', 'sub', 'kbd', 'br', 'wbr', 'v-icon', 'html-tooltip', 'c3-badge']);
// elements whose text is code, the same in every language
const CODE = new Set(['code', 'pre', 'kbd', 'textarea']);

const ELEMENT = 1; const TEXT = 2; const COMMENT = 3; const INTERPOLATION = 5;

export function helpFile (app, lang) {
  return path.join(ROOT, HELP_DIRS[app], `Help.${lang}.vue`);
}

// the <template> and <script> of a page
function sections (source) {
  const template = /^<template>\n([\s\S]*)\n<\/template>$/m.exec(source);
  const script = /^<script>\n([\s\S]*?)\n<\/script>$/m.exec(source);
  return {
    template: template ? template[1] : '',
    templateLine: template ? source.slice(0, template.index).split('\n').length : 0,
    script: script ? script[1] : ''
  };
}

function isBlank (text) {
  return !/[^\s\u00a0]/.test(text.replace(/&nbsp;/g, ' '));
}

function propText (prop) {
  if (prop.type === 6) { // attribute
    if (TEXT_ATTRS.has(prop.name)) { return prop.name; }
    return `${prop.name}=${JSON.stringify(prop.value?.content ?? null)}`;
  }
  return prop.loc.source.replace(/\s+/g, ' '); // directive, as written
}

function codeText (node) {
  return node.children.map(child => child.loc.source).join('').replace(/\s+/g, ' ').trim();
}

// one line that says what an inline node is, whatever its text
function inlineText (node) {
  if (node.type === INTERPOLATION) { return `{{${node.content.loc.source.replace(/\s+/g, ' ')}}}`; }
  const props = node.props.map(propText).sort().join(' ');
  if (CODE.has(node.tag)) { return `<${node.tag} ${props}>${codeText(node)}`; }
  const inner = node.children.filter(c => c.type === ELEMENT || c.type === INTERPOLATION).map(inlineText).sort().join('');
  return `<${node.tag} ${props}>${inner}`;
}

// The page as a list of lines, one per block element, each with the inline
// things and whether there is text directly in it. Two languages' pages
// match when their lists do.
function outline (nodes, depth, lineOffset, out) {
  for (const node of nodes) {
    if (node.type !== ELEMENT) { continue; }
    const kids = node.children.filter(c => c.type !== COMMENT);
    const props = node.props.map(propText).sort().join(' ');
    let line = `${'  '.repeat(depth)}<${node.tag}${props ? ' ' + props : ''}>`;
    if (CODE.has(node.tag)) {
      line += ` ${codeText(node)}`;
      out.push({ line, at: node.loc.start.line + lineOffset });
      continue;
    }
    const inline = kids.filter(c => c.type === INTERPOLATION || (c.type === ELEMENT && INLINE.has(c.tag))).map(inlineText).sort();
    if (inline.length) { line += ` [${inline.join(' ')}]`; }
    if (kids.some(c => c.type === TEXT && !isBlank(c.content))) { line += ' text'; }
    out.push({ line, at: node.loc.start.line + lineOffset });
    outline(kids.filter(c => c.type === ELEMENT && !INLINE.has(c.tag)), depth + 1, lineOffset, out);
  }
  return out;
}

function pageOutline (source) {
  const { template, templateLine } = sections(source);
  return outline(parse(template, { comments: false }).children, 0, templateLine, []);
}

// every piece of reader text in a template, in order
function texts (nodes, out) {
  for (const node of nodes) {
    if (node.type === TEXT) {
      if (!isBlank(node.content)) { out.push(node.content.replace(/\s+/g, ' ').trim()); }
    } else if (node.type === ELEMENT && !CODE.has(node.tag)) {
      for (const prop of node.props) {
        if (prop.type === 6 && TEXT_ATTRS.has(prop.name) && prop.value) { out.push(prop.value.content); }
      }
      texts(node.children, out);
    }
  }
  return out;
}

// the script with what is inside every string taken out
const STRING = /'(?:[^'\\\n]|\\.)*'|"(?:[^"\\\n]|\\.)*"|`(?:[^`\\]|\\.)*`/g;
function scriptShape (script) {
  return script.replace(STRING, "''").split('\n').map(l => l.trimEnd());
}

/**
 * Compare a language's Help page with the English one.
 * @returns {string[]} the problems found, none when the page is in step
 */
export function checkPage (app, lang) {
  const enFile = helpFile(app, 'en');
  const file = helpFile(app, lang);
  const rel = path.relative(ROOT, file);
  if (!fs.existsSync(file)) { return [`${rel} is missing`]; }

  const en = fs.readFileSync(enFile, 'utf8');
  const other = fs.readFileSync(file, 'utf8');
  const problems = [];

  let enLines, otherLines;
  try {
    enLines = pageOutline(en);
    otherLines = pageOutline(other);
  } catch (err) {
    return [`${rel} does not parse: ${err.message}`];
  }

  // the first few places the elements differ
  let shown = 0;
  for (let i = 0, j = 0; (i < enLines.length || j < otherLines.length) && shown < 5; i++, j++) {
    const a = enLines[i]; const b = otherLines[j];
    if (a && b && a.line === b.line) { continue; }
    shown++;
    problems.push(`${rel}:${b ? b.at : 'end'} differs from Help.en.vue:${a ? a.at : 'end'}\n    en: ${a ? a.line.trim() : '(nothing)'}\n    ${lang}: ${b ? b.line.trim() : '(nothing)'}`);
    // carry on from where the two next agree, to report separate drifts apart
    let found = false;
    for (let skip = 1; skip < 40 && !found; skip++) {
      for (let k = 0; k <= skip; k++) {
        const x = enLines[i + k]; const y = otherLines[j + skip - k];
        if (x && y && x.line === y.line) { i += k - 1; j += skip - k - 1; found = true; break; }
      }
    }
    if (!found) { break; }
  }

  const enScript = scriptShape(sections(en).script);
  const otherScript = scriptShape(sections(other).script);
  for (let i = 0; i < Math.max(enScript.length, otherScript.length); i++) {
    if (enScript[i] !== otherScript[i]) {
      problems.push(`${rel} <script> line ${i + 1} differs from Help.en.vue, only the text inside strings may change\n    en: ${enScript[i] ?? '(nothing)'}\n    ${lang}: ${otherScript[i] ?? '(nothing)'}`);
      break;
    }
  }

  if (!problems.length) {
    const enTexts = texts(parse(sections(en).template, { comments: false }).children, []);
    const otherTexts = texts(parse(sections(other).template, { comments: false }).children, []);
    // names, numbers and symbols read the same in any language
    const wordy = enTexts.filter(t => /[a-z]{4,} [a-z]{3,}/.test(t));
    const same = wordy.filter(t => otherTexts.includes(t));
    if (wordy.length && same.length > wordy.length * 0.1) {
      problems.push(`${rel} still has ${same.length} of ${wordy.length} pieces of text in English, such as "${same[0].slice(0, 60)}"`);
    }
    const count = (s) => (s.match(/Arkime/g) || []).length;
    if (count(other) < count(en) * 0.8) {
      problems.push(`${rel} names Arkime ${count(other)} times, the English page ${count(en)}: Arkime is not translated`);
    }
  }

  return problems;
}

/**
 * The text a language's page has word for word from the English page.
 * @returns {string[]} each piece, names and symbols included
 */
export function englishLeft (app, lang) {
  const read = (l) => texts(parse(sections(fs.readFileSync(helpFile(app, l), 'utf8')).template, { comments: false }).children, []);
  const other = new Set(read(lang));
  return read('en').filter(t => /[A-Za-z]{3,}/.test(t) && other.has(t));
}

/* x-pl ------------------------------------------------------------------- */
// names stay as they are in the test locale too
const KEEP = new Set(['Arkime', 'Parliament', 'Cont3xt', 'WISE', 'Wireshark', 'tshark', 'OpenSearch', 'Elasticsearch', 'CyberChef', 'GitHub', 'Slack', 'Twilio', 'Pushover', 'Syslog', 'Splunk', 'Shodan', 'Censys', 'Featherprint', 'Microsoft', 'Teams', 'Apache', 'License']);

function pigWord (word) {
  if (KEEP.has(word) || word.length < 2 || /\d/.test(word)) { return word; }
  if (word === word.toUpperCase()) { return word; } // an acronym
  if (/[a-z][A-Z]/.test(word)) { return word; } // a camelCase name
  const capital = word[0] !== word[0].toLowerCase();
  const lower = word.toLowerCase();
  let out;
  if (/^[aeiou]/.test(lower)) {
    out = lower + 'way';
  } else {
    const m = /^([^aeiou]+)(.*)$/.exec(lower);
    out = m[2] + m[1] + 'ay';
  }
  return capital ? out[0].toUpperCase() + out.slice(1) : out;
}

function pigText (text) {
  // leave &entities;, ${placeholders} and {placeholders} alone
  return text.replace(/&#?\w+;|\$?\{[^}]*\}|[A-Za-z0-9][A-Za-z0-9']*/g, (token) => {
    if (token[0] === '&' || token[0] === '$' || token[0] === '{') { return token; }
    return token.replace(/[A-Za-z0-9]+/g, pigWord);
  });
}

// html in a script string: the text between the tags, but not code
function pigHtml (html) {
  return html.split(/(<code>.*?<\/code>|<[^>]*>)/).map((part, i) => i % 2 ? part : pigText(part)).join('');
}

export function pseudoPage (source) {
  const { template, script } = sections(source);
  const edits = [];
  const walk = (nodes) => {
    for (const node of nodes) {
      if (node.type === TEXT) {
        edits.push({ start: node.loc.start.offset, end: node.loc.end.offset, text: pigText(node.loc.source) });
      } else if (node.type === ELEMENT && !CODE.has(node.tag)) {
        for (const prop of node.props) {
          if (prop.type === 6 && TEXT_ATTRS.has(prop.name) && prop.value) {
            edits.push({ start: prop.value.loc.start.offset, end: prop.value.loc.end.offset, text: pigText(prop.value.loc.source) });
          }
        }
        walk(node.children);
      }
    }
  };
  walk(parse(template, { comments: true }).children);

  let pseudo = template;
  for (const edit of edits.sort((a, b) => b.start - a.start)) {
    pseudo = pseudo.slice(0, edit.start) + edit.text + pseudo.slice(edit.end);
  }

  // the strings of the script's data, not its imports or component name
  const dataAt = script.indexOf('  data ()');
  const pseudoScript = dataAt < 0
    ? script
    : script.slice(0, dataAt) + script.slice(dataAt).replace(/'((?:[^'\\\n]|\\.)*)'/g, (all, inner) => `'${pigHtml(inner)}'`);

  return source.replace(template, () => pseudo).replace(script, () => pseudoScript.replace(/(name: '\w+)En'/, "$1XPl'"));
}

/* command line ----------------------------------------------------------- */
if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const [command, only] = process.argv.slice(2);
  if (command === 'pseudo') {
    for (const app of Object.keys(HELP_DIRS)) {
      fs.writeFileSync(helpFile(app, 'x-pl'), pseudoPage(fs.readFileSync(helpFile(app, 'en'), 'utf8')));
      console.log('wrote', path.relative(ROOT, helpFile(app, 'x-pl')));
    }
  } else if (command === 'check') {
    let failed = false;
    for (const app of Object.keys(HELP_DIRS)) {
      for (const lang of (only ? [only] : LANGS)) {
        for (const problem of checkPage(app, lang)) { failed = true; console.log(problem); }
      }
    }
    console.log(failed ? 'Help pages differ' : 'Help pages are in step');
    process.exitCode = failed ? 1 : 0;
  } else if (command === 'english' && only) {
    for (const app of Object.keys(HELP_DIRS)) {
      if (!fs.existsSync(helpFile(app, only))) { continue; }
      const left = englishLeft(app, only);
      console.log(`${path.relative(ROOT, helpFile(app, only))}: ${left.length} pieces of text the same as English`);
      for (const text of left) { console.log(`    ${text.slice(0, 110)}`); }
    }
  } else {
    console.log('usage: node tests/helpI18n.mjs check [language] | english <language> | pseudo');
    process.exitCode = 1;
  }
}
