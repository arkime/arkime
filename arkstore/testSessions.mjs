/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

The tests' ARKIME_TEST_SESSIONS_HELPER for an arkstore:// sessionsDbUrl, see tests/ArkimeTest.pm
  node testSessions.mjs <url> wipe <prefix>
  node testSessions.mjs <url> post <index> <id> <json>
  node testSessions.mjs <url> deleteByTag <index> <tag>
  node testSessions.mjs <url> deleteByNode <index> <node>...
  node testSessions.mjs <url> find <index> <filter json>, filter is {_id: {$in: [...]}} or {tags: tag}, prints the
    docs with their _id and partition as index, sorted by _id
*/
import { createRequire } from 'node:module';

const cjsRequire = createRequire(import.meta.url);
const { openDir, closeDir, arkstore } = cjsRequire('./arkstore.js');

const [url, cmd, ...args] = process.argv.slice(2);
const h = openDir(url);
const lib = arkstore();

async function partitions (pattern) {
  const re = new RegExp(`^${pattern.split('*').map(s => s.replace(/[\\^$.*+?()[\]{}|/-]/g, '\\$&')).join('.*')}$`);
  return (JSON.parse(await lib.indices(h.db)).indices ?? []).map(i => i.index).filter(n => re.test(n));
}

async function search (indices, query, size = 10000) {
  if (!indices.length) { return []; }
  const out = JSON.parse(await lib.search(h.db, JSON.stringify({ indices, query, size, sort: [{ field: '_id', order: 'asc' }] })));
  if (out.error) { throw new Error(out.error.reason ?? out.error.type); }
  return out.hits.hits;
}

// Every match, a search at a time; a match seen again means the deletes didn't take, so it stops
async function deleteAll (indices, query) {
  const deleted = new Set();
  for (;;) {
    const hits = await search(indices, query);
    for (const hit of hits) {
      const key = `${hit._index}/${hit._id}`;
      if (deleted.has(key)) { throw new Error(`${key} still found after deleting it`); }
      deleted.add(key);
      await lib.update(h.db, JSON.stringify({ index: hit._index, id: hit._id, ops: [{ op: 'delete' }] }));
    }
    if (hits.length < 10000) { return; }
  }
}

try {
  if (cmd === 'wipe') {
    for (const p of await partitions(`${args[0]}sessions3-*`)) { await lib.deleteIndex(h.db, p); }
  } else if (cmd === 'post') {
    const [index, id, json] = args;
    await lib.ingest(h.db, JSON.stringify({ ...JSON.parse(json), index, _id: id }) + '\n');
    await lib.flush(h.db);
  } else if (cmd === 'deleteByTag') {
    const [index, tag] = args;
    await deleteAll(await partitions(index), { field: 'tags', op: 'eq', value: tag });
  } else if (cmd === 'deleteByNode') {
    const [index, ...nodes] = args;
    await deleteAll(await partitions(index), { field: 'node', op: 'in', value: nodes });
  } else if (cmd === 'find') {
    const [index, filter] = args;
    const f = JSON.parse(filter);
    const query = f._id?.$in ? { field: 'id', op: 'in', value: f._id.$in } : f.tags !== undefined ? { field: 'tags', op: 'eq', value: f.tags } : { all: true };
    const hits = await search(await partitions(index), query);
    console.log(JSON.stringify(hits.map(hit => ({ ...hit._source, _id: hit._id, index: hit._index }))));
  } else {
    throw new Error(`Unknown command ${cmd}`);
  }
} catch (err) {
  console.log(err.message);
  process.exitCode = 1;
} finally {
  closeDir(h);
}
