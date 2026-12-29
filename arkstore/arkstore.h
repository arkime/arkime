/* arkstore.h -- a column store for Arkime sessions, linked into capture as a plugin and into the viewer as an N-API addon
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Layout: <dir>/<index>/ for each sessions index (<prefix>sessions3-<period>), holding catalog.sqlite and the
 * immutable *.seg column segments. Deleting an index is removing its directory. Any number of processes can
 * open the same dir, writes take SQLite's write lock on the index's catalog so one process writes at a time.
 * Every call returns or takes JSON, ES JSON for searches.
 */
#pragma once
#include <stddef.h>
#include <stdint.h>

typedef struct ArkstoreDb ArkstoreDb;

#ifdef __cplusplus
extern "C" {
#endif

/* Opens (creating) the dir. readOnly processes never write. NULL with *err set, free err with arkstore_free. */
ArkstoreDb *arkstore_open(const char *dir, int readOnly, char **err);
void     arkstore_close(ArkstoreDb *db);
void     arkstore_free(void *p);

/* Field types as JSON {"source.ip":"ip", "firstPacket":"date", ...}, the ES types or Arkime field types, the whole list,
 * it replaces the last one. Only ip matters while writing, a string field typed ip is stored as 16 byte addresses. */
int      arkstore_set_types(ArkstoreDb *db, const char *json, size_t len, char **err);

/* Ingests session docs, ndjson: each line a doc with "index" and "_id" (capture's sendIndexInDoc form),
 * or ES _bulk pairs of an {"index":{"_index","_id"}} line and the doc. Buffered until flushed. */
int      arkstore_ingest(ArkstoreDb *db, const char *ndjson, size_t len, char **err);
/* Writes the buffered docs of every index as segments, readers see them once this returns */
int      arkstore_flush(ArkstoreDb *db, char **err);
/* Buffered docs, the caller flushes when it wants */
uint64_t arkstore_buffered(ArkstoreDb *db);
// Docs given up on after a buffer failed to flush 10 times, a failed flush keeps its docs for the next one
uint64_t arkstore_dropped(ArkstoreDb *db);
/* Merges an index's segments that are under maxRows rows into as few as possible. NULL index for all.
 * tiered is for merging while sessions come in: a segment much bigger than the others isn't written again for just a
 * few more sessions, until nothing has been written to the index for an hour. */
int      arkstore_merge(ArkstoreDb *db, const char *index, uint64_t maxRows, int tiered, char **err);

/* A search, request JSON:
 *   {"indices":[names], "query":<viewer/esQuery.js tree>, "sort":[{"field":f,"order":"asc|desc"}], "from":0, "size":10,
 *    "_source":true|false|[patterns]|{"includes":[],"excludes":[]}, "aggs":{ES aggregations}, "count":true}
 * Returns ES response JSON {"hits":{"total":n,"hits":[...]},"aggregations":{...}} or {"error":{"type","reason"},"status":400}
 * "queries":[trees] instead of "query" is a search for each, of the same aggs and no hits, in one pass over the sessions:
 * {"responses":[...]}, or {"responses":null} for aggs it can't share, to be searched one at a time */
// cancel, when given, is polled: a non zero value stops the search with a 499 error
char    *arkstore_search(ArkstoreDb *db, const char *req, size_t len, size_t *outLen, const int *cancel);
/* The most bytes of decompressed columns kept, the least recently used segments' are dropped past it, 0 no limit */
void     arkstore_column_cache(size_t maxBytes);
/* The most bytes of cached filter results (each segment's matching rows for a query), 0 none */
void     arkstore_filter_cache(size_t maxBytes);
/* The most bytes of global ordinals kept (each field's merged dictionary across a search's segments, for terms), 0 none */
void     arkstore_gord_cache(size_t maxBytes);
/* The most bytes of the segment cache (what each segment adds to an aggregation, so only new ones are worked out), 0 none */
void     arkstore_segment_cache(size_t maxBytes);
/* How many threads decompress columns, count ip:port pairs and evaluate the query across segments for a search */
void     arkstore_load_threads(int n);
/* What this process's caches hold and how well they do, for the viewer's Stats page and ARKSTORE_TRACE:
 *   {"caches":[{"name":"columns|segments|answers|dictionaries|filters","bytes","max","entries","hits","misses","evictions"}],
 *    "searches":{"admitted","waiting","reserved"}}
 * The counts are since the process started. columns has no entries or hits, its misses are the columns decompressed.
 * admitted searches have reserved bytes of the column cache, waiting ones are held until there is room for theirs. */
char    *arkstore_stats(size_t *outLen);
// Decompresses every segment whole, printing the damaged blobs: how many, -1 when an index can't be opened
int      arkstore_verify(ArkstoreDb *db, FILE *out);
// An index's docs as OpenSearch/Elasticsearch bulk lines for esIndex, *Tokens only with tokens, the docs written or -1
int64_t  arkstore_export(ArkstoreDb *db, const char *index, const char *esIndex, int tokens, FILE *out, char **err);
/* How late a search may see other processes' writes, like ES's refresh_interval, 0 (the default) always current */
void     arkstore_set_refresh(ArkstoreDb *db, int64_t ms);
/* Makes the next search of every index read the latest segments, like an ES _refresh */
void     arkstore_refresh(ArkstoreDb *db);
/* The most bytes of search answers kept, by request and the segments and overlays read, 0 for none. Empties it. */
void     arkstore_search_cache(size_t maxBytes);

/* Changes to a session doc that the viewer makes, request JSON:
 *   {"index":name, "id":id, "nodes":[optional, only when the doc's node is one of them],
 *    "ops":[{"op":"add|remove","field":f,"values":[...]}, {"op":"set","field":f,"value":v}, {"op":"unset","field":f}, {"op":"delete"}]}
 * Returns {"result":"updated|deleted|noop"} or an error */
char    *arkstore_update(ArkstoreDb *db, const char *req, size_t len, size_t *outLen);

/* The indices with their docs, segments and bytes, {"indices":[{"index","docs","rows","segments","bytes","memory","updates",
 * "minLastPacket","maxLastPacket"}]}, memory is the decompressed columns this process holds; {"index","error"} for one that can't be read */
char    *arkstore_indices(ArkstoreDb *db, size_t *outLen);
/* Removes an index's directory */
int      arkstore_delete_index(ArkstoreDb *db, const char *index, char **err);

#ifdef __cplusplus
}
#endif
