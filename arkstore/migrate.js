#!/usr/bin/env node
/* migrate.js -- moves an Arkime cluster's data between OpenSearch/Elasticsearch and arkstore
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 *   node migrate.js sessions <from> <to> [options]   sessions3 indices, OpenSearch/Elasticsearch <-> arkstore:///dir
 *   node migrate.js cluster  <from> <to> [options]   files, stats, fields, hunts, history and the rest, any two dbUrls
 *   node migrate.js users    <from> <to> [options]   users, views, shareables, shortcuts, notifiers, Parliament's, any two dbUrls
 *
 * The urls are http(s)://, elasticsearch(s)://, opensearch(s)://, arkstore:///dir (sessions), sqlite:///file or
 * postgres:// (cluster and users). <from> is only read, a SQLite one must exist and is opened read only; cluster
 * includes the tagger plugin's files, cont3xt's db isn't copied. A sessions index already in <to> with all of <from>'s docs is
 * skipped and one with fewer copied again, so a stopped run picks up where it was and a cluster still capturing can
 * be moved a day at a time; cluster and users docs are written by id, so running it again updates them. ES index
 * names lose db.pl's -shrink and -reindex in arkstore.
 *
 * Options:
 *   --prefix p          <from>'s prefix, arkime_ by default, like db.pl's --prefix
 *   --to-prefix p       <to>'s prefix, --prefix by default; sessions indices are renamed to it
 *   --indices globs     the sessions indices after the prefix, sessions3-* by default, a comma list with * only,
 *                       e.g. sessions3-2612* or sessions3-261210,sessions3-261211
 *   --parallel n        sessions indices at once, 2 by default
 *   --replace           sessions: delete an index already in <to> and copy it again, instead of adding the
 *                       sessions it's missing (arkstore <to>) or skipping it
 *   --merge rows        arkstore: the rows a merged segment grows to, 1000000 by default
 *   --apikey-file f     OpenSearch/Elasticsearch api key read from a file, --basic-file f for user:pass. ARKIME_ES_APIKEY and
 *                       ARKIME_ES_BASIC in the environment work too. --apikey key and --basic user:pass, or user:pass@ in
 *                       the url, also do, but other accounts on the host can see a command line
 *   --insecure          don't verify OpenSearch/Elasticsearch TLS certificates, --ca file to trust another CA; Postgres
 *                       is still verified, its url's sslmode says otherwise
 *   --check-days n      arkstore <to>: the n newest sessions indices are checked by id for sessions arkstore is missing,
 *                       even when the counts agree (a delete in the source or an unmerged duplicate can hide one), 2 by
 *                       default; older ones only when the counts differ
 *   --dry-run           only list what would be copied, nothing is written, a missing <to> isn't made
 *
 * An OpenSearch/Elasticsearch <to> needs db.pl's init first (db.pl <url> init), for the templates and indices.
 */
'use strict';

const fs = require('fs');
const path = require('path');
const { spawn } = require('child_process');

const ARKIME = path.join(__dirname, '..');
const ArkimeDb = require(path.join(ARKIME, 'common/arkimeDb.js'));
const ArkimeConfig = require(path.join(ARKIME, 'common/arkimeConfig.js'));
const { tokenFields, addAllTokens } = require(path.join(ARKIME, 'viewer/sessionTokens.js'));

// ----------------------------------------------------------------------------
function usage (msg) {
  if (msg) { console.error(`ERROR - ${msg}\n`); }
  const lines = fs.readFileSync(__filename, 'utf8').split('\n');
  console.error(lines.slice(1, lines.indexOf(' */')).filter(l => l.startsWith(' *')).map(l => l.slice(3)).join('\n'));
  process.exit(1);
}

// A credential file's first line
function readSecret (file) {
  try {
    return fs.readFileSync(file, 'utf8').split(/\r?\n/)[0].trim();
  } catch (err) {
    usage(`can't read ${file}: ${err.message}`);
  }
}

const args = process.argv.slice(2);
const opts = { prefix: 'arkime_', indices: 'sessions3-*', parallel: 2, merge: 1000000, checkDays: 2 };
const pos = [];
for (let i = 0; i < args.length; i++) {
  const a = args[i];
  const val = () => { if (i + 1 >= args.length) { usage(`${a} needs a value`); } return args[++i]; };
  switch (a) {
  case '--prefix': opts.prefix = val(); break;
  case '--to-prefix': opts.toPrefix = val(); break;
  case '--indices': opts.indices = val(); break;
  case '--parallel': opts.parallel = Math.max(1, parseInt(val(), 10) || 1); break;
  case '--merge': opts.merge = Math.max(10000, parseInt(val(), 10) || 1000000); break;
  case '--apikey': opts.apiKey = val(); opts.argvSecret = true; break;
  case '--basic': opts.basicAuth = val(); opts.argvSecret = true; break;
  case '--apikey-file': opts.apiKey = readSecret(val()); break;
  case '--basic-file': opts.basicAuth = readSecret(val()); break;
  case '--ca': opts.caTrustFile = val(); break;
  case '--insecure': opts.insecure = true; break;
  case '--replace': opts.replace = true; break;
  case '--check-days': opts.checkDays = Math.max(0, parseInt(val(), 10) || 0); break;
  case '--dry-run': opts.dryRun = true; break;
  case '-h': case '--help': usage(); break;
  default:
    if (a.startsWith('--')) { usage(`unknown option ${a}`); }
    pos.push(a);
  }
}
// arkimeConfig takes --insecure out of the arguments when it loads; it's for OpenSearch/Elasticsearch here, Postgres
// connections are verified whatever it says
opts.insecure = ArkimeConfig.insecure;
ArkimeConfig.insecure = false;
opts.apiKey ??= process.env.ARKIME_ES_APIKEY;
opts.basicAuth ??= process.env.ARKIME_ES_BASIC;
if (opts.argvSecret) { console.error('WARNING - a credential on the command line can be seen by other accounts on this host, --apikey-file, --basic-file or ARKIME_ES_APIKEY/ARKIME_ES_BASIC keep it out'); }
const [cmd, fromUrl, toUrl] = pos;
if (!cmd || !fromUrl || !toUrl || pos.length > 3) { usage(); }
// the urls as printed, without a user:password: each node of a comma list, and a password with an @ in it whole
const shown = (u) => String(u).split(',').map((one) => {
  try {
    const url = new URL(one);
    if (!url.username && !url.password) { return one; }
    url.username = '***';
    url.password = '';
    return url.toString().replace(/\/$/, one.endsWith('/') ? '/' : '');
  } catch {
    return one.replace(/\/\/[^/]*@/, '//***@');
  }
}).join(',');
const fromShown = shown(fromUrl), toShown = shown(toUrl);
const fixPrefix = (p) => (p && !p.endsWith('_') ? p + '_' : p ?? '');
opts.prefix = fixPrefix(opts.prefix);
opts.toPrefix = fixPrefix(opts.toPrefix ?? opts.prefix);

const isArkstore = (url) => /^arkstore:\/\//i.test(url);
const isES = (url) => ArkimeDb.isES(url);
const isSQLite = (url) => /^sqlite3?:\/\//i.test(url);
const isPG = (url) => /^postgres(ql)?:\/\//i.test(url);
const sqlitePath = (url) => url.replace(/^sqlite3?:\/\//i, '');
const arkstoreDir = (url) => url.replace(/^arkstore:\/\//i, '');

// An index or table the source never had, as opposed to one that couldn't be read
function isMissing (err) {
  return err?.meta?.statusCode === 404 || err?.code === '42P01' || /index_not_found|no such table/i.test(err?.message ?? '');
}

function esConnect (url, prefix) {
  return ArkimeDb.connect(url, { prefix, apiKey: opts.apiKey, basicAuth: opts.basicAuth, insecure: opts.insecure, caTrustFile: opts.caTrustFile });
}

// --indices with the prefix, the comma list OpenSearch/Elasticsearch takes
function indexPatterns (prefix) {
  return opts.indices.split(',').map(g => g.trim()).filter(Boolean).map(g => prefix + g);
}

// The index patterns as one regexp, * only like OpenSearch/Elasticsearch
function patternsRe (patterns) {
  return new RegExp('^(?:' + patterns.map(g => g.replace(/[.+?^${}()|[\]\\]/g, '\\$&').replace(/\*/g, '.*')).join('|') + ')$');
}

function rate (docs, t0) {
  const s = (Date.now() - t0) / 1000;
  return `${docs} docs in ${s.toFixed(0)}s, ${Math.round(docs / Math.max(s, 0.001))}/s`;
}

// Runs fn on each item, n at a time
async function eachLimit (items, n, fn) {
  let next = 0;
  await Promise.all(Array.from({ length: Math.min(n, items.length) }, async () => {
    while (next < items.length) { await fn(items[next++]); }
  }));
}

// ----------------------------------------------------------------------------
// Sessions
// ----------------------------------------------------------------------------
let arkstoreLib;
function arkstoreOpen (url, readOnly) {
  const { openDir, arkstore } = require(ArkimeDb.arkstoreModule() ?? path.join(__dirname, 'arkstore.js'));
  arkstoreLib = arkstore();
  return openDir(url, readOnly);
}

// The arkstore native calls one at a time, they share the db's write buffer
let arkstoreChain = Promise.resolve();
function arkstoreCall (fn) {
  const p = arkstoreChain.then(fn);
  arkstoreChain = p.catch(() => {});
  return p;
}

// The lines of a stream split on \n only: readline also splits on U+2028 and U+2029, which a JSON string holds as is
async function * ndjsonLines (stream) {
  let rest = '';
  for await (const chunk of stream.setEncoding('utf8')) {
    const lines = (rest + chunk).split('\n');
    rest = lines.pop();
    for (const line of lines) { if (line) { yield line; } }
  }
  if (rest) { yield rest; }
}

async function arkstoreIndices (h) {
  const all = JSON.parse(await arkstoreLib.indices(h.db)).indices ?? [];
  // one that won't open would otherwise look empty, and be copied as nothing
  const bad = all.find(i => i.error);
  if (bad) { throw new Error(`${bad.index}: ${bad.error}`); }
  return all;
}

// The target's name for an index: the other prefix, and without the -shrink or -reindex that db.pl's shrink and
// upgrade leave on ES index names behind an alias, which arkstore doesn't have
function toIndexName (index) {
  const to = opts.toPrefix + index.slice(opts.prefix.length);
  return isES(fromUrl) ? to.replace(/-(shrink|reindex)$/, '') : to;
}

// Every doc of an ES index through sliced scrolls, handed to onBatch(hits) a scroll page at a time
async function esScrollIndex (client, index, onBatch) {
  const slices = 4;
  await Promise.all(Array.from({ length: slices }, async (_, id) => {
    let { body } = await client.search({ index, scroll: '5m', size: 5000, body: { sort: ['_doc'], slice: { id, max: slices }, query: { match_all: {} } } });
    try {
      while (body.hits.hits.length || body._shards?.failed || body.timed_out) {
        // a page from failed shards or cut by a timeout is short, a copy built from it would look whole
        if (body._shards?.failed || body.timed_out) { throw new Error(`${index}: ${body._shards?.failed ? `${body._shards.failed} shards failed` : 'timed out'} reading it`); }
        await onBatch(body.hits.hits);
        ({ body } = await client.scroll({ body: { scroll_id: body._scroll_id }, scroll: '5m' }));
      }
    } finally {
      if (body._scroll_id) { await client.clearScroll({ body: { scroll_id: [body._scroll_id] } }).catch(() => {}); }
    }
  }));
}

// The docs of an ES index that the arkstore index doesn't have, a session deleted there counted as had: ES's ids a
// scroll page at a time, arkstore asked which it has, and the rest fetched with _mget, handed to onBatch(hits)
async function esScrollMissing (client, index, h, to, onBatch) {
  let { body } = await client.search({ index, scroll: '5m', size: 5000, body: { sort: ['_doc'], _source: false, query: { match_all: {} } } });
  try {
    while (body.hits.hits.length || body._shards?.failed || body.timed_out) {
      if (body._shards?.failed || body.timed_out) { throw new Error(`${index}: ${body._shards?.failed ? `${body._shards.failed} shards failed` : 'timed out'} reading it`); }
      const ids = body.hits.hits.map(hit => hit._id);
      const req = { indices: [to], query: { field: 'id', op: 'in', value: ids }, size: ids.length, _source: false, deleted: true };
      const ask = async () => JSON.parse(await arkstoreCall(() => arkstoreLib.search(h.db, JSON.stringify(req), new Int32Array(1))));
      let out = await ask();
      // an id in two segments not merged yet is two hits, so a page the size of the ids can leave some out: asked again
      // for every hit
      if (!out.error && out.hits.total > out.hits.hits.length) {
        req.size = out.hits.total;
        out = await ask();
      }
      if (out.error) { throw new Error(`${to}: ${out.error.reason ?? out.error.type}`); }
      // a failed shard could be a segment holding some of them, they'd be copied twice
      if (out._shards?.failed) { throw new Error(`${to}: ${out._shards.failed} of its segments can't be read, arkstoretool verify lists them`); }
      const had = new Set(out.hits.hits.map(hit => hit._id));
      const missing = ids.filter(id => !had.has(id));
      for (let i = 0; i < missing.length; i += 1000) {
        const { body: got } = await client.mget({ index, body: { ids: missing.slice(i, i + 1000) } });
        const docs = got.docs.filter(d => d.found);
        if (docs.length < Math.min(1000, missing.length - i)) { console.log(`  ${index}: ${Math.min(1000, missing.length - i) - docs.length} sessions went from ES while copying`); }
        if (docs.length) { await onBatch(docs); }
      }
      ({ body } = await client.scroll({ body: { scroll_id: body._scroll_id }, scroll: '5m' }));
    }
  } finally {
    if (body._scroll_id) { await client.clearScroll({ body: { scroll_id: [body._scroll_id] } }).catch(() => {}); }
  }
}

async function sessionsEsToArkstore () {
  const es = esConnect(fromUrl, opts.prefix);
  const client = es.client;

  // The field types, for the ip fields, and the *Tokens fields ES fills with copy_to, arkstore stores them like the tee does
  const types = {};
  const tokenNames = [];
  const { data: fields } = await es.collection('fields', { es: { index: `${opts.prefix}fields`, dbpl: true } }).find({}).catch((err) => {
    throw isMissing(err) ? new Error(`${fromShown} has no ${opts.prefix}fields, check --prefix and the url`) : err;
  });
  for (const { doc } of fields) {
    const field = doc.fieldECS ?? doc.dbField2;
    if (doc.type && field) { types[field] = doc.type; }
    if (typeof doc.dbField2 === 'string' && doc.dbField2.endsWith('Tokens')) { tokenNames.push(doc.dbField2); }
  }
  const tokens = tokenFields(tokenNames);

  const patterns = indexPatterns(opts.prefix).join(',');
  const { body: cat } = await client.cat.indices({ index: patterns, format: 'json', h: 'index,docs.count,status', s: 'index' }).catch((err) => {
    throw isMissing(err) ? new Error(`${fromShown} has no ${patterns}, check --prefix and --indices`) : err;
  });
  if (!cat.length) { console.log(`${fromShown} has no indices matching ${patterns}`); }

  // opened once the source has answered, and a dry run doesn't make a directory that isn't there
  const h = opts.dryRun && !fs.existsSync(arkstoreDir(toUrl)) ? undefined : arkstoreOpen(toUrl, opts.dryRun);
  if (h && !opts.dryRun) { arkstoreLib.setTypes(h.db, JSON.stringify(types)); }
  const have = new Map(h ? (await arkstoreIndices(h)).map(i => [i.index, i]) : []);
  // an index and its -shrink or -reindex copy, while db.pl is between them, are one target: the one with more docs
  const byTarget = new Map();
  for (const i of cat) {
    if (i.status === 'close' || i['docs.count'] == null) { console.log(`${i.index}: closed, skipped, open it to copy it`); continue; }
    const to = toIndexName(i.index);
    const prev = byTarget.get(to);
    // db.pl copies a day into -shrink or -reindex and only then deletes it: while both are there the day itself is
    // whole, and the copy is used only when the day is gone, an alias to it
    const isCopy = (x) => /-(shrink|reindex)$/.test(x.index);
    if (prev) { console.log(`${i.index} and ${prev.index} both go to ${to}, copying ${isCopy(prev) ? i.index : prev.index}`); }
    if (!prev || (isCopy(prev) && !isCopy(i))) { byTarget.set(to, i); }
  }
  const todo = [];
  // the days already whole, said as a count, a year of them would be a line each on every run
  let complete = 0;
  // the newest indices, by their target's name (the period sorts in time order), get the id check whatever the counts
  const newest = new Set(opts.checkDays ? [...byTarget.keys()].sort().slice(-opts.checkDays) : []);
  for (const { index, 'docs.count': docs } of byTarget.values()) {
    const to = toIndexName(index);
    if (have.has(to) && !opts.replace) {
      // a count that differs is a run that stopped partway or a day still being written. Equal counts aren't proof:
      // sessions deleted in the source, or duplicate rows not merged yet, can hide missing ones, so the newest days are
      // checked by id anyway. The sessions written are counted, the viewer's deletes aren't missing ones
      await client.indices.refresh({ index }).catch(() => {});
      const { body: { count } } = await client.count({ index });
      const got = have.get(to);
      const written = got.rows ?? got.docs;
      if (written === count && !newest.has(to)) {
        complete++;
        continue;
      }
      // only the sessions it doesn't have are copied, so tags, hunts and deletes made in arkstore stay and a session
      // deleted there isn't brought back
      console.log(`${index}: ${to} has ${written} rows in arkstore, ES ${count} docs, checking for missing sessions by id`);
      todo.push({ index, to, docs: Math.max(0, count - written), fill: true });
      continue;
    }
    todo.push({ index, to, docs: +docs });
  }
  if (complete) { console.log(`${complete} indices already in arkstore, skipped`); }
  const total = todo.reduce((s, i) => s + i.docs, 0);
  console.log(`${todo.length} indices, ${total} docs, ${fromShown} -> ${toShown}`);
  if (opts.dryRun) { todo.forEach(i => console.log(`  ${i.index} -> ${i.to} ${i.docs}`)); return; }

  const t0 = Date.now();
  let done = 0;
  const progress = setInterval(() => console.log(`${done}/${total}, ${rate(done, t0)}`), 30000);
  await eachLimit(todo, opts.parallel, async ({ index, to, docs, fill }) => {
    const t1 = Date.now();
    if (have.has(to) && !fill) { await arkstoreCall(() => arkstoreLib.deleteIndex(h.db, to)); }
    // what a tee or capture wrote to ES so far is searchable, so in the copy
    await client.indices.refresh({ index }).catch(() => {});
    let n = 0, buffered = 0, skipped = 0;
    const readIndex = fill ? (onBatch) => esScrollMissing(client, index, h, to, onBatch) : (onBatch) => esScrollIndex(client, index, onBatch);
    await readIndex(async (hits) => {
      const lines = [];
      for (const hit of hits) {
        try {
          addAllTokens(hit._source, tokens);
        } catch (err) {
          console.log(`  ${index} ${hit._id}: no tokens, ${err.message}`);
        }
        lines.push(JSON.stringify({ index: { _index: to, _id: hit._id } }), JSON.stringify(hit._source));
      }
      let refused = 0;
      await arkstoreCall(() => arkstoreLib.ingest(h.db, lines.join('\n') + '\n')).catch(err => {
        // a session arkstore can't hold is counted and the copy goes on, the rest of the page was buffered
        const m = String(err.message).match(/^(\d+) bad docs skipped, the rest buffered: (.*)/s);
        if (!m) { throw err; }
        refused = Number(m[1]);
        console.log(`ERROR - ${index}: ${refused} sessions refused, the first ${m[2]}`);
      });
      skipped += refused;
      n += hits.length - refused;
      done += hits.length;
      buffered += hits.length;
      // the library holds what it's given until a flush, 50k sessions is about 250 MB
      if (buffered >= 50000) {
        buffered = 0;
        await arkstoreCall(() => arkstoreLib.flush(h.db));
      }
    });
    await arkstoreCall(() => arkstoreLib.flush(h.db));
    await arkstoreCall(() => arkstoreLib.merge(h.db, to, opts.merge));
    console.log(fill ? `${index} -> ${to}: ${n} missing sessions copied, ${rate(n, t1)}` : `${index} -> ${to}: ${rate(n, t1)}${n !== docs ? `, ES said ${docs}` : ''}`);
    // more is a tee or capture still writing, fewer is sessions not copied
    if (skipped) {
      console.log(`ERROR - ${index}: ${skipped} sessions arkstore can't hold were left out, the rest copied`);
      process.exitCode = 1;
    } else if (!fill && n < docs) {
      console.log(`ERROR - ${index}: copied ${n} of ES's ${docs}, run it again`);
      process.exitCode = 1;
    }
  });
  clearInterval(progress);
  console.log(`done, ${rate(done, t0)}`);
}

function arkstoretoolPath () {
  for (const p of [path.join(__dirname, 'arkstoretool'), path.join(__dirname, '..', 'bin', 'arkstoretool')]) {
    if (fs.existsSync(p)) { return p; }
  }
  throw new Error('arkstoretool isn\'t built or installed, make -C arkstore in the source builds it');
}

// Returns how many docs failed, a 429 is tried again, every other error counted and the first printed
async function esBulk (client, body, docs) {
  let failed = 0;
  let first;
  const report = () => {
    if (failed) { console.log(`  ${failed} of ${docs} docs failed, the first: ${JSON.stringify(first).slice(0, 300)}`); }
    return failed;
  };
  for (let attempt = 0; ; attempt++) {
    try {
      const { body: resp } = await client.bulk({ body, timeout: '5m' });
      if (!resp.errors) { return report(); }
      const busy = (it) => it.index?.status === 429;
      for (const it of resp.items) {
        if (it.index?.error && (!busy(it) || attempt >= 8)) {
          failed++;
          first ??= it.index.error;
        }
      }
      if (attempt >= 8 || !resp.items.some(busy)) { return report(); }
      await new Promise(resolve => setTimeout(resolve, 1000 * (attempt + 1)));
      const lines = body.split('\n');
      body = resp.items.flatMap((it, k) => busy(it) ? [lines[2 * k], lines[2 * k + 1]] : []).join('\n') + '\n';
    } catch (err) {
      if (attempt >= 5 || (err.meta?.statusCode && err.meta.statusCode < 500 && err.meta.statusCode !== 429)) { throw err; }
      await new Promise(resolve => setTimeout(resolve, 2000 * (attempt + 1)));
    }
  }
}

async function sessionsArkstoreToEs () {
  const h = arkstoreOpen(fromUrl, true);
  const es = esConnect(toUrl, opts.toPrefix);
  const client = es.client;

  const { body: hasTemplate } = await client.indices.existsTemplate({ name: `${opts.toPrefix}sessions3_template` });
  if (!hasTemplate) {
    throw new Error(`${toShown} has no ${opts.toPrefix}sessions3_template, run db.pl ${opts.toPrefix !== 'arkime_' ? `--prefix ${opts.toPrefix} ` : ''}<url> init on it first`);
  }

  const re = patternsRe(indexPatterns(opts.prefix));
  const { body: cat } = await client.cat.indices({ index: `${opts.toPrefix}sessions3-*`, format: 'json', h: 'index' });
  // each target name and the indices that hold that day, db.pl's shrink and upgrade leave it as -shrink or -reindex
  const have = new Map();
  for (const { index } of cat) {
    const day = index.replace(/-(shrink|reindex)$/, '');
    have.set(day, [...(have.get(day) ?? []), index]);
  }
  const todo = [];
  for (const { index, docs } of await arkstoreIndices(h)) {
    if (!re.test(index)) { continue; }
    // arkstore never makes these, a name db.pl uses for its own copies would take over the day's index
    if (/-(shrink|reindex)$/.test(index)) { console.log(`${index}: skipped, db.pl's -shrink and -reindex names aren't copied to ${toShown}`); continue; }
    const to = toIndexName(index);
    if (have.has(to) && !opts.replace) {
      // fewer than arkstore has is a run that stopped partway, copied again
      // while db.pl is between a day's index and its -shrink copy both hold the day, so the one with the most counts
      const names = have.get(to).join(',');
      await client.indices.refresh({ index: names });
      let count = 0;
      for (const dayIndex of have.get(to)) {
        count = Math.max(count, (await client.count({ index: dayIndex })).body.count);
      }
      if (count >= docs) { console.log(`${index}: ${names} is already in ${toShown}, skipped`); continue; }
      console.log(`${index}: ${names} in ${toShown} has ${count} of ${docs} docs, deleting and copying it again`);
    }
    todo.push({ index, to, docs });
  }
  const total = todo.reduce((s, i) => s + i.docs, 0);
  console.log(`${todo.length} indices, ${total} docs, ${fromShown} -> ${toShown}`);
  if (opts.dryRun) { todo.forEach(i => console.log(`  ${i.index} -> ${i.to} ${i.docs}`)); return; }

  const tool = arkstoretoolPath();
  const dir = arkstoreDir(fromUrl);
  const t0 = Date.now();
  let done = 0, failed = 0;
  const progress = setInterval(() => console.log(`${done}/${total}, ${rate(done, t0)}`), 30000);
  await eachLimit(todo, opts.parallel, async ({ index, to, docs }) => {
    const t1 = Date.now();
    if (have.has(to)) { await client.indices.delete({ index: have.get(to).join(',') }); }
    // arkstoretool writes the bulk lines, a segment at a time
    const child = spawn(tool, [dir, 'export', '--rename', `${opts.prefix}:${opts.toPrefix}`, index], { stdio: ['ignore', 'pipe', 'pipe'] });
    let stderr = '';
    child.stderr.on('data', (d) => { stderr += d; });
    const exited = new Promise(resolve => child.on('close', resolve));
    let body = [], bytes = 0, n = 0;
    const send = async () => {
      if (!body.length) { return; }
      const count = body.length / 2;
      // read failed after the await, the other index's bulks add to it meanwhile
      const bulkFailed = await esBulk(client, body.join('\n') + '\n', count);
      failed += bulkFailed;
      n += count;
      done += count;
      body = [];
      bytes = 0;
    };
    for await (const line of ndjsonLines(child.stdout)) {
      // each action is an index of this day and each doc an object, nothing in a doc can add an action of its own
      if (body.length % 2 === 0) {
        let action;
        try { action = JSON.parse(line); } catch { action = undefined; }
        if (!action || Object.keys(action).length !== 1 || action.index?._index !== to) {
          child.kill();
          throw new Error(`arkstoretool export ${index} wrote a line that isn't an index action for ${to}: ${line.slice(0, 200)}`);
        }
      } else if (line[0] !== '{') {
        child.kill();
        throw new Error(`arkstoretool export ${index} wrote a doc that isn't an object: ${line.slice(0, 200)}`);
      }
      body.push(line);
      bytes += line.length + 1;
      if (body.length % 2 === 0 && (bytes >= 8 * 1024 * 1024 || body.length >= 20000)) { await send(); }
    }
    await send();
    const code = await exited;
    if (code !== 0) { throw new Error(`arkstoretool export ${index} failed: ${stderr.trim()}`); }
    console.log(`${index} -> ${to}: ${rate(n, t1)}${n !== docs ? `, arkstore said ${docs}` : ''}`);
  });
  clearInterval(progress);
  await client.indices.refresh({ index: `${opts.toPrefix}sessions3-*` }).catch(() => {});
  if (failed) {
    console.log(`done with errors, ${rate(done, t0)}, ${failed} docs failed, run it again to copy the indices that are short`);
    process.exitCode = 1;
  } else {
    console.log(`done, ${rate(done, t0)}`);
  }
}

// ----------------------------------------------------------------------------
// Cluster and users dbs, through the collections the viewer and capture use, so each backend's layout is its own
// ----------------------------------------------------------------------------
function clusterCollections (url, prefix) {
  const DbClusterImpl = require(path.join(ARKIME, 'viewer/db.cluster.js'));
  const week = (secs) => {
    const d = new Date((secs < 1e11 ? secs * 1000 : secs));
    const jan = new Date(d.getUTCFullYear(), 0, 0);
    return String(d.getUTCFullYear() % 100).padStart(2, '0') + 'w' + String(Math.floor((d - jan) / 604800000)).padStart(2, '0');
  };
  const state = { doc: undefined };
  const options = (collName, es = {}) => {
    const base = DbClusterImpl.collectionOptions(collName);
    return { ...base, es: { ...base.es, index: prefix + collName, dbpl: true, ...es } };
  };
  // Like db.cluster.js, except history goes to the week of each doc's timestamp, not this week
  const special = {
    // capture's tagger plugin reads the unprefixed tagger index, the SQL dbs' <prefix>tagger table
    tagger: { index: 'tagger' },
    history: { index: `${prefix}history_v1-*`, writeIndex: () => `${prefix}history_v1-${week(state.doc?.timestamp ?? Date.now() / 1000)}` },
    detections: {
      index: `${prefix}detections_v1-*`,
      writeIndex: () => { throw new Error('A detection is written with its id'); },
      indexForId: (id) => `${prefix}detections_v1-${String(id).split('-')[0]}`
    }
  };
  const names = ['files', 'stats', 'dstats', 'fields', 'lookups', 'hunts', 'queries', 'history', 'detections', 'featherprint', 'featherprint_history', 'tagger'];
  return { state, colls: names.map(collName => ({ name: collName, options: options(collName, special[collName]) })) };
}

// Names and layouts from common/user.js, viewer/db.users.js, common/notifier.js, common/banner.js and
// parliament/parliament.js
function usersCollections (url, prefix) {
  const esIndex = (collName) => ({ index: prefix + collName, dbpl: true });
  return {
    state: {},
    colls: [
      {
        name: 'users',
        options: {
          fields: {
            userId: { type: 'keyword', indexed: true },
            userName: { type: 'keyword', indexed: true },
            enabled: 'boolean',
            webEnabled: 'boolean',
            headerAuthEnabled: 'boolean',
            createEnabled: 'boolean',
            removeEnabled: 'boolean',
            lastUsed: { type: 'date', indexed: true },
            roles: 'keyword',
            roleAssigners: 'keyword'
          },
          es: esIndex('users'),
          sqlite: { idColumn: 'userId' }
        }
      },
      { name: 'views', options: { es: { index: prefix + 'views' } } },
      { name: 'shareables', options: { es: { index: prefix + 'shareables' } } },
      { name: 'shortcuts', options: { version: true, es: { index: prefix + 'lookups' }, sqlite: { legacyMeta: { version: 'shortcutsVersion' } } } },
      { name: 'notifiers', options: { fields: { name: { type: 'keyword', indexed: true }, users: 'keyword', roles: 'keyword' }, es: esIndex('notifiers') } },
      { name: 'configs', options: { es: esIndex('configs') } },
      { name: 'parliament', options: { sqlite: { idColumn: 'name' } } },
      {
        name: 'parliament_issues',
        options: {
          fields: { parliament: { type: 'keyword', indexed: true }, value: 'keyword' },
          es: { create: { version: 'v70', settings: { number_of_shards: 1, number_of_replicas: 0, auto_expand_replicas: '0-2' }, mappings: { dynamic: false } } }
        }
      }
    ]
  };
}

// The file number sequences, ES keeps each in its doc's version, the others in the doc's seq
async function readSequences (url, conn, prefix) {
  const seqs = new Map();
  if (!conn) { return seqs; }
  if (isES(url)) {
    const { body } = await conn.client.search({ index: `${prefix}sequence`, size: 10000, version: true, body: { query: { match_all: {} } } }).catch((err) => {
      if (!isMissing(err)) { throw err; }
      return { body: { hits: { hits: [] } } };
    });
    for (const hit of body.hits.hits) { seqs.set(hit._id, hit._version); }
  } else if (conn.hasCollection && !(await conn.hasCollection('sequence'))) {
    return seqs;
  } else {
    const { data } = await conn.collection('sequence', {}).find({});
    for (const { id, doc } of data) { if (Number.isFinite(+doc?.seq)) { seqs.set(id, +doc.seq); } }
  }
  return seqs;
}

async function writeSequence (url, conn, prefix, id, seq) {
  if (isES(url)) {
    // an external version only moves forward
    await conn.client.index({ index: `${prefix}sequence`, id, version: seq, version_type: 'external', body: {} }).catch((err) => {
      if (err.meta?.statusCode !== 409) { throw err; }
    });
  } else {
    await conn.collection('sequence', {}).put(id, { seq });
  }
}

// The source collection's docs a page at a time: ES through a scroll, Postgres through a cursor, SQLite by id
const PAGE = 10000;
async function eachPage (url, conn, coll, onPage) {
  for await (const page of coll.scan(isES(url) ? 1000 : PAGE)) {
    await onPage(page);
  }
}

// A page of docs into OpenSearch/Elasticsearch with bulk requests, each doc to the index the collection's put would
// pick: its id's, the one its timestamp gives (history's week), or the collection's
const BULK_DOCS = 1000;
async function esBulkPut (client, dst, es, index, page, what) {
  const indexFor = (id, doc) => {
    if (es.indexForId) { return es.indexForId(id); }
    if (es.writeIndex) {
      dst.state.doc = doc;
      return es.writeIndex();
    }
    return index;
  };
  for (let start = 0; start < page.length; start += BULK_DOCS) {
    const docs = page.slice(start, start + BULK_DOCS);
    const body = docs.flatMap(({ id, doc }) => [{ index: { _index: indexFor(id, doc), _id: id } }, doc]);
    const { body: resp } = await client.bulk({ body, refresh: false });
    if (resp.errors) {
      const i = resp.items.findIndex(item => item.index?.error);
      const error = resp.items[i].index.error;
      throw new Error(`writing ${what} ${JSON.stringify(docs[i].id)} to ${toShown}: ${error.reason ?? error.type ?? JSON.stringify(error)}`);
    }
  }
  return page.length;
}

async function copyDb (what) {
  const cluster = what === 'cluster';
  // <from> is only read: a SQLite one must be there, it and a Postgres one are opened read only
  if (isSQLite(fromUrl) && !fs.existsSync(sqlitePath(fromUrl))) { throw new Error(`${fromShown} isn't there`); }
  const connect = (url, prefix, readOnly) => isES(url) ? esConnect(url, prefix) : ArkimeDb.connect(url, { prefix, cluster, ...(readOnly ? { readOnly } : {}) });
  const from = connect(fromUrl, opts.prefix, isSQLite(fromUrl) || isPG(fromUrl));
  const make = cluster ? clusterCollections : usersCollections;
  const src = make(fromUrl, opts.prefix);
  const dst = make(toUrl, opts.toPrefix);

  // Only a collection the source never had is skipped, one it can't read stops the run
  const sourceHas = async (collName, options, fromColl) => {
    if (from.hasCollection) { return from.hasCollection(collName, options); }
    try {
      await fromColl.find({ size: 0 });
      return true;
    } catch (err) {
      if (isMissing(err)) { return false; }
      throw new Error(`reading ${what} ${collName} from ${fromShown}: ${err.message}`);
    }
  };

  // the first, files or users, is always there, without it the prefix or url is wrong: found out before <to> is made
  const first = src.colls[0];
  const hasFirst = await sourceHas(first.name, first.options, from.collection(first.name, first.options)).catch((err) => {
    // a WAL db needs its -shm file beside it, which SQLite makes even to read
    if (isSQLite(fromUrl) && /readonly/i.test(err.message)) {
      throw new Error(`${fromShown}: ${err.message}, SQLite needs to write its -shm file beside it even to read it, so its directory has to be writable`);
    }
    throw err;
  });
  if (!hasFirst) {
    throw new Error(`${fromShown} has no ${opts.prefix}${first.name}, check --prefix and the url`);
  }

  // a dry run only reads <to>: a SQLite one read only if it's there, a Postgres one not at all
  let to;
  if (!opts.dryRun || isES(toUrl)) {
    to = connect(toUrl, opts.toPrefix);
  } else if (isSQLite(toUrl) && fs.existsSync(sqlitePath(toUrl))) {
    to = connect(toUrl, opts.toPrefix, true);
  }

  if (isES(toUrl)) {
    const firstIndex = `${opts.toPrefix}${first.name}`;
    const { body: exists } = await to.client.indices.exists({ index: firstIndex });
    if (!exists) { throw new Error(`${toShown} has no ${firstIndex}, run db.pl ${opts.toPrefix !== 'arkime_' ? `--prefix ${opts.toPrefix} ` : ''}<url> init on it first`); }
  }

  const t0 = Date.now();
  // the target's SQLite handle, a page is one transaction
  const sqliteTo = isSQLite(toUrl) && !opts.dryRun ? to.db : undefined;
  for (let i = 0; i < src.colls.length; i++) {
    const collName = src.colls[i].name;
    const fromColl = from.collection(collName, src.colls[i].options);
    if (i > 0 && !await sourceHas(collName, src.colls[i].options, fromColl)) {
      // a collection db.pl didn't make on an older cluster, or one never written
      console.log(`${what} ${collName}: none`);
      continue;
    }
    if (opts.dryRun) {
      console.log(`${what} ${collName}: ${await fromColl.count()}`);
      continue;
    }
    const toColl = to.collection(collName, dst.colls[i].options);
    await toColl.init?.();
    let copied = 0;
    await eachPage(fromUrl, from, fromColl, async (page) => {
      if (isES(toUrl)) {
        copied += await esBulkPut(to.client, dst, dst.colls[i].options.es ?? {}, toColl.index, page, `${what} ${collName}`);
        return;
      }
      if (sqliteTo) { sqliteTo.exec('BEGIN IMMEDIATE'); }
      try {
        await eachLimit(page, 16, async ({ id, doc }) => {
          dst.state.doc = doc;
          try {
            await toColl.put(id, doc, { refresh: false });
          } catch (err) {
            throw new Error(`writing ${what} ${collName} ${JSON.stringify(id)} to ${toShown}: ${err.message}`);
          }
          copied++;
        });
        if (sqliteTo) { sqliteTo.exec('COMMIT'); }
      } catch (err) {
        if (sqliteTo?.inTransaction) { sqliteTo.exec('ROLLBACK'); }
        throw err;
      }
    });
    console.log(`${what} ${collName}: ${copied}`);
  }

  if (cluster) {
    // Capture numbers each node's files from its sequence, the target's must start past every file copied
    const seqs = await readSequences(fromUrl, from, opts.prefix);
    const have = await readSequences(toUrl, to, opts.toPrefix);
    for (const [id, seq] of seqs) {
      if ((have.get(id) ?? 0) >= seq) { continue; }
      if (opts.dryRun) { console.log(`sequence ${id}: ${seq}`); continue; }
      await writeSequence(toUrl, to, opts.toPrefix, id, seq);
      console.log(`sequence ${id}: ${seq}`);
    }
  }
  // the docs were written without a refresh each, so they're searchable once this returns
  if (isES(toUrl) && !opts.dryRun) { await to.client.indices.refresh({ index: `${opts.toPrefix}*` }).catch(() => {}); }
  console.log(`done in ${((Date.now() - t0) / 1000).toFixed(0)}s`);
}

// ----------------------------------------------------------------------------
async function main () {
  switch (cmd) {
  case 'sessions':
    if (isES(fromUrl) && isArkstore(toUrl)) { return sessionsEsToArkstore(); }
    if (isArkstore(fromUrl) && isES(toUrl)) { return sessionsArkstoreToEs(); }
    return usage('sessions copies OpenSearch/Elasticsearch to arkstore:// or arkstore:// to OpenSearch/Elasticsearch');
  case 'cluster':
  case 'users':
    if (isArkstore(fromUrl) || isArkstore(toUrl)) { return usage(`arkstore only holds sessions, ${cmd} goes between OpenSearch/Elasticsearch, sqlite:// and postgres://`); }
    return copyDb(cmd);
  default:
    return usage(`unknown command ${cmd}`);
  }
}

main().then(() => ArkimeDb.closeAll()).then(() => process.exit(process.exitCode ?? 0)).catch((err) => {
  console.error(`ERROR - ${err.message}`);
  process.exit(1);
});
