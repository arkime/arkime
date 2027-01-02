/* arkstore_napi.c -- the arkstore library for node, every call that reads or writes a segment runs on the libuv pool
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#define NAPI_VERSION 8
#include <node_api.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#include <glib.h>
#include <time.h>
#include <stdio.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif
#include "arkstore.h"

enum { W_SEARCH, W_UPDATE, W_INGEST, W_FLUSH, W_MERGE, W_INDICES, W_DELETE };

// A handle: every call holds a ref until it completes, so close() while work is out closes the db after the last one
typedef struct {
    ArkstoreDb *db;
    int    refs;     // only changed on the js thread
    int    closed;
} Box;

typedef struct {
    napi_async_work work;
    napi_deferred   deferred;
    int             kind;
    ArkstoreDb     *db;
    Box            *box;
    char           *in;
    size_t          inLen;
    uint64_t        n;
    bool            tiered;     // a merge's, see arkstore_merge
    char           *out;
    size_t          outLen;
    char           *err;
    int            *cancel;     // a search's Int32Array flags, held by cancelRef until it completes
    int            *started;    // the second one, set when a search thread takes it
    napi_ref        cancelRef;
} Work;

// Searches run on their own threads, not the libuv pool: it has only 4 threads by default and the viewer needs them
// for files. A search's result comes back to the js thread through the threadsafe function.
static GThreadPool             *searchPool;
static napi_threadsafe_function searchDone;
static int                      searchThreads = 4;
static int                      searchesOut;    // queued or running, node stays up while there are any
static void work_execute(napi_env env, void *data);
static void work_complete(napi_env env, napi_status status, void *data);

#define CHECK(call) do { if ((call) != napi_ok) { napi_throw_error(env, NULL, #call " failed"); return NULL; } } while (0)

/******************************************************************************/
static char *get_string(napi_env env, napi_value v, size_t *len)
{
    size_t n = 0;
    napi_valuetype t;
    if (napi_typeof(env, v, &t) != napi_ok || t != napi_string) return NULL;
    if (napi_get_value_string_utf8(env, v, NULL, 0, &n) != napi_ok) return NULL;
    char *s = malloc(n + 1);
    napi_get_value_string_utf8(env, v, s, n + 1, &n);
    if (len) *len = n;
    return s;
}
/******************************************************************************/
static void db_finalize(napi_env env, void *data, void *hint)
{
    (void)env;
    (void)hint;
    (void)data;
    // closed explicitly with close(), a dropped handle is left open
}
static Box *get_box(napi_env env, napi_value v)
{
    void *p = NULL;
    if (napi_get_value_external(env, v, &p) != napi_ok || !p) {
        napi_throw_type_error(env, NULL, "not an arkstore handle");
        return NULL;
    }
    Box *box = p;
    if (box->closed) {
        napi_throw_error(env, NULL, "arkstore handle is closed");
        return NULL;
    }
    return box;
}
static ArkstoreDb *get_db(napi_env env, napi_value v)
{
    Box *box = get_box(env, v);
    return box ? box->db : NULL;
}
/******************************************************************************/
static napi_value js_open(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2];
    CHECK(napi_get_cb_info(env, info, &argc, argv, NULL, NULL));
    char *dir = argc > 0 ? get_string(env, argv[0], NULL) : NULL;
    if (!dir) {
        napi_throw_type_error(env, NULL, "open(dir, readOnly)");
        return NULL;
    }
    bool ro = false;
    if (argc > 1) napi_get_value_bool(env, argv[1], &ro);
    char *err = NULL;
    ArkstoreDb *db = arkstore_open(dir, ro, &err);
    free(dir);
    if (!db) {
        napi_throw_error(env, NULL, err ? err : "open failed");
        arkstore_free(err);
        return NULL;
    }
    Box *box = calloc(1, sizeof(Box));
    box->db = db;
    box->refs = 1;
    napi_value h;
    CHECK(napi_create_external(env, box, db_finalize, NULL, &h));
    return h;
}
/******************************************************************************/
static napi_value js_close(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1];
    CHECK(napi_get_cb_info(env, info, &argc, argv, NULL, NULL));
    void *p = NULL;
    if (argc < 1 || napi_get_value_external(env, argv[0], &p) != napi_ok || !p) return NULL;
    // the external keeps pointing at the Box, so it's never freed while the handle can still be passed in
    Box *box = p;
    if (box->closed) return NULL;
    box->closed = 1;
    if (--box->refs == 0) {
        arkstore_close(box->db);
        box->db = NULL;
    }
    return NULL;
}
/******************************************************************************/
static napi_value js_set_types(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2];
    CHECK(napi_get_cb_info(env, info, &argc, argv, NULL, NULL));
    ArkstoreDb *db = argc > 0 ? get_db(env, argv[0]) : NULL;
    if (!db) return NULL;
    size_t len;
    char *json = argc > 1 ? get_string(env, argv[1], &len) : NULL;
    if (!json) {
        napi_throw_type_error(env, NULL, "setTypes(db, json)");
        return NULL;
    }
    char *err = NULL;
    if (!arkstore_set_types(db, json, len, &err)) {
        napi_throw_error(env, NULL, err);
        arkstore_free(err);
    }
    free(json);
    return NULL;
}
/******************************************************************************/
static void work_execute(napi_env env, void *data)
{
    (void)env;
    Work *w = data;
    switch (w->kind) {
    case W_SEARCH:
        w->out = arkstore_search(w->db, w->in, w->inLen, &w->outLen, w->cancel);
        break;
    case W_UPDATE:
        w->out = arkstore_update(w->db, w->in, w->inLen, &w->outLen);
        break;
    case W_INGEST:
        arkstore_ingest(w->db, w->in, w->inLen, &w->err);
        break;
    case W_FLUSH:
        arkstore_flush(w->db, &w->err);
        break;
    case W_MERGE:
        arkstore_merge(w->db, w->in, w->n, w->tiered, &w->err);
        break;
    case W_INDICES:
        w->out = arkstore_indices(w->db, &w->outLen);
        break;
    case W_DELETE:
        arkstore_delete_index(w->db, w->in, &w->err);
        break;
    }
}
static void work_complete(napi_env env, napi_status status, void *data)
{
    Work *w = data;
    napi_value v;
    if (status != napi_ok || w->err) {
        napi_value msg;
        napi_create_string_utf8(env, w->err ? w->err : "arkstore call failed", NAPI_AUTO_LENGTH, &msg);
        napi_create_error(env, NULL, msg, &v);
        napi_reject_deferred(env, w->deferred, v);
    } else if (w->out && napi_create_string_utf8(env, w->out, w->outLen, &v) != napi_ok) {
        // past V8's longest string, a smaller size or a scroll will fit
        napi_value msg, ex;
        bool pending = false;
        napi_is_exception_pending(env, &pending);
        if (pending) napi_get_and_clear_last_exception(env, &ex);
        char buf[160];
        snprintf(buf, sizeof(buf), "arkstore answer of %zu bytes is too big for a string, ask for fewer hits", w->outLen);
        napi_create_string_utf8(env, buf, NAPI_AUTO_LENGTH, &msg);
        napi_create_error(env, NULL, msg, &v);
        napi_reject_deferred(env, w->deferred, v);
    } else {
        if (!w->out) napi_get_undefined(env, &v);
        napi_resolve_deferred(env, w->deferred, v);
    }
    if (w->work) napi_delete_async_work(env, w->work);
    if (w->cancelRef) napi_delete_reference(env, w->cancelRef);
    free(w->in);
    arkstore_free(w->out);
    arkstore_free(w->err);
    if (w->box && --w->box->refs == 0) {
        arkstore_close(w->box->db);
        w->box->db = NULL;
    }
    free(w);
}
static void search_thread(gpointer data, gpointer user)
{
    (void)user;
    static int trace = -1;
    if (trace == -1) trace = getenv("ARKSTORE_TRACE") != NULL;
    struct timespec t0, t1;
    if (trace) clock_gettime(CLOCK_MONOTONIC, &t0);
    int *started = ((Work *)data)->started;
    if (started) __atomic_store_n(started, 1, __ATOMIC_RELAXED);
    work_execute(NULL, data);
    if (trace) {
        clock_gettime(CLOCK_MONOTONIC, &t1);
        Work *w = data;
        size_t statsLen;
        char *stats = arkstore_stats(&statsLen);
        fprintf(stderr, "ARKSTORE_STATS %.*s\n", (int)statsLen, stats);
        arkstore_free(stats);
        fprintf(stderr, "ARKSTORE_EXEC %.1f ms %.*s\n", (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6, (int)(w->inLen > 20000 ? 20000 : w->inLen), w->in ? w->in : "");
    }
    napi_call_threadsafe_function(searchDone, data, napi_tsfn_blocking);
}
static void search_done_js(napi_env env, napi_value js, void *context, void *data)
{
    (void)js;
    (void)context;
    if (!env) return;
    work_complete(env, napi_ok, data);
    if (--searchesOut == 0) napi_unref_threadsafe_function(env, searchDone);
}
static int search_pool_start(napi_env env)
{
    if (searchPool) return 1;
    napi_value name;
    napi_create_string_utf8(env, "arkstore search", NAPI_AUTO_LENGTH, &name);
    if (napi_create_threadsafe_function(env, NULL, NULL, name, 0, 1, NULL, NULL, NULL, search_done_js, &searchDone) != napi_ok) return 0;
    // only an outstanding search keeps node running, see searchesOut
    napi_unref_threadsafe_function(env, searchDone);
    searchPool = g_thread_pool_new(search_thread, NULL, searchThreads, FALSE, NULL);
    return searchPool != NULL;
}
// setSearchThreads(n), how many searches run at once
static napi_value js_set_search_threads(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1];
    CHECK(napi_get_cb_info(env, info, &argc, argv, NULL, NULL));
    int32_t n = 0;
    if (argc < 1 || napi_get_value_int32(env, argv[0], &n) != napi_ok || n < 1) {
        napi_throw_type_error(env, NULL, "setSearchThreads(n), n >= 1");
        return NULL;
    }
    searchThreads = n;
    if (searchPool) g_thread_pool_set_max_threads(searchPool, n, NULL);
    return NULL;
}
// setFilterCache(bytes), the most bytes of cached filter results, 0 for none
static napi_value js_set_filter_cache(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1];
    CHECK(napi_get_cb_info(env, info, &argc, argv, NULL, NULL));
    double bytes = 0;
    if (argc < 1 || napi_get_value_double(env, argv[0], &bytes) != napi_ok || bytes < 0) {
        napi_throw_type_error(env, NULL, "setFilterCache(bytes)");
        return NULL;
    }
    arkstore_filter_cache((size_t)bytes);
    return NULL;
}
// setOrdinalCache(bytes), the most bytes of global ordinals kept, 0 for none
static napi_value js_set_ordinal_cache(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1];
    CHECK(napi_get_cb_info(env, info, &argc, argv, NULL, NULL));
    double bytes = 0;
    if (argc < 1 || napi_get_value_double(env, argv[0], &bytes) != napi_ok || bytes < 0) {
        napi_throw_type_error(env, NULL, "setOrdinalCache(bytes)");
        return NULL;
    }
    arkstore_gord_cache((size_t)bytes);
    return NULL;
}
// setSegmentCache(bytes), the most bytes kept of what each segment adds to an aggregation, 0 for none
static napi_value js_set_segment_cache(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1];
    CHECK(napi_get_cb_info(env, info, &argc, argv, NULL, NULL));
    double bytes = 0;
    if (argc < 1 || napi_get_value_double(env, argv[0], &bytes) != napi_ok || bytes < 0) {
        napi_throw_type_error(env, NULL, "setSegmentCache(bytes)");
        return NULL;
    }
    arkstore_segment_cache((size_t)bytes);
    return NULL;
}
// setLoadThreads(n), how many threads one search spreads its segments' work over
static napi_value js_set_load_threads(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1];
    CHECK(napi_get_cb_info(env, info, &argc, argv, NULL, NULL));
    int32_t n = 0;
    if (argc < 1 || napi_get_value_int32(env, argv[0], &n) != napi_ok || n < 1) {
        napi_throw_type_error(env, NULL, "setLoadThreads(n), n >= 1");
        return NULL;
    }
    arkstore_load_threads(n);
    return NULL;
}
// setColumnCache(bytes), the most bytes of decompressed columns kept, 0 for no limit
static napi_value js_set_column_cache(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1];
    CHECK(napi_get_cb_info(env, info, &argc, argv, NULL, NULL));
    double bytes = 0;
    if (argc < 1 || napi_get_value_double(env, argv[0], &bytes) != napi_ok || bytes < 0) {
        napi_throw_type_error(env, NULL, "setColumnCache(bytes)");
        return NULL;
    }
    arkstore_column_cache((size_t)bytes);
    return NULL;
}
// setRefresh(db, ms) and refresh(db), see arkstore_set_refresh and arkstore_refresh
static napi_value js_set_refresh(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2];
    CHECK(napi_get_cb_info(env, info, &argc, argv, NULL, NULL));
    ArkstoreDb *db = argc > 0 ? get_db(env, argv[0]) : NULL;
    if (!db) return NULL;
    double ms = 0;
    if (argc < 2 || napi_get_value_double(env, argv[1], &ms) != napi_ok) {
        napi_throw_type_error(env, NULL, "setRefresh(db, ms)");
        return NULL;
    }
    arkstore_set_refresh(db, (int64_t)ms);
    return NULL;
}
static napi_value js_refresh(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1];
    CHECK(napi_get_cb_info(env, info, &argc, argv, NULL, NULL));
    ArkstoreDb *db = argc > 0 ? get_db(env, argv[0]) : NULL;
    if (db) arkstore_refresh(db);
    return NULL;
}
// dropped(db), the docs given up on after too many failed flushes since the db was opened
static napi_value js_dropped(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1];
    CHECK(napi_get_cb_info(env, info, &argc, argv, NULL, NULL));
    ArkstoreDb *db = argc > 0 ? get_db(env, argv[0]) : NULL;
    napi_value out;
    CHECK(napi_create_double(env, db ? (double)arkstore_dropped(db) : 0, &out));
    return out;
}
// stats() -> JSON, the whole library's: every open store shares its caches
static napi_value js_stats(napi_env env, napi_callback_info info)
{
    (void)info;
    size_t len;
    char *json = arkstore_stats(&len);
    napi_value out;
    napi_status status = napi_create_string_utf8(env, json, len, &out);
    arkstore_free(json);
    CHECK(status);
    return out;
}
// setSearchCache(bytes), the most bytes of search answers kept, 0 for none
static napi_value js_set_search_cache(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1];
    CHECK(napi_get_cb_info(env, info, &argc, argv, NULL, NULL));
    double n = -1;
    if (argc < 1 || napi_get_value_double(env, argv[0], &n) != napi_ok || n < 0) {
        napi_throw_type_error(env, NULL, "setSearchCache(bytes), bytes >= 0");
        return NULL;
    }
    arkstore_search_cache((size_t)n);
    return NULL;
}
// (db, [string], [number], [bool]) -> Promise, the bool is merge's tiered
static napi_value start(napi_env env, napi_callback_info info, int kind, int needString)
{
    size_t argc = 4;
    napi_value argv[4];
    CHECK(napi_get_cb_info(env, info, &argc, argv, NULL, NULL));
    Box *box = argc > 0 ? get_box(env, argv[0]) : NULL;
    if (!box) return NULL;
    Work *w = calloc(1, sizeof(Work));
    w->kind = kind;
    w->db = box->db;
    if (argc > 1) w->in = get_string(env, argv[1], &w->inLen);
    if (needString && !w->in) {
        free(w);
        napi_throw_type_error(env, NULL, "expected a string");
        return NULL;
    }
    bool isTyped = false;
    if (argc > 2 && kind == W_SEARCH && napi_is_typedarray(env, argv[2], &isTyped) == napi_ok && isTyped) {
        // search(db, json, Int32Array), setting element 0 non zero cancels it, element 1 when there is one is set to 1
        // once it is running
        napi_typedarray_type tt;
        size_t tlen = 0;
        void *data = NULL;
        if (napi_get_typedarray_info(env, argv[2], &tt, &tlen, &data, NULL, NULL) == napi_ok && tt == napi_int32_array && tlen >= 1) {
            w->cancel = data;
            if (tlen >= 2) w->started = w->cancel + 1;
            napi_create_reference(env, argv[2], 1, &w->cancelRef);
        }
    } else if (argc > 2) {
        double d = 0;
        napi_get_value_double(env, argv[2], &d);
        w->n = d > 0 && d < 1.8e19 ? (uint64_t)d : 0;
        if (argc > 3) napi_get_value_bool(env, argv[3], &w->tiered);
    }
    napi_value promise, name;
    CHECK(napi_create_promise(env, &w->deferred, &promise));
    w->box = box;
    box->refs++;
    napi_create_string_utf8(env, "arkstore", NAPI_AUTO_LENGTH, &name);
    if (kind == W_SEARCH && search_pool_start(env)) {
        if (searchesOut++ == 0) napi_ref_threadsafe_function(env, searchDone);
        g_thread_pool_push(searchPool, w, NULL);
        return promise;
    }
    if (napi_create_async_work(env, NULL, name, work_execute, work_complete, w, &w->work) != napi_ok ||
        napi_queue_async_work(env, w->work) != napi_ok) {
        // the error path of work_complete rejects the promise and drops the ref
        work_complete(env, napi_generic_failure, w);
    }
    return promise;
}
static napi_value js_search(napi_env env, napi_callback_info info) { return start(env, info, W_SEARCH, 1); }
static napi_value js_update(napi_env env, napi_callback_info info) { return start(env, info, W_UPDATE, 1); }
static napi_value js_ingest(napi_env env, napi_callback_info info) { return start(env, info, W_INGEST, 1); }
static napi_value js_flush(napi_env env, napi_callback_info info) { return start(env, info, W_FLUSH, 0); }
static napi_value js_merge(napi_env env, napi_callback_info info) { return start(env, info, W_MERGE, 0); }
static napi_value js_indices(napi_env env, napi_callback_info info) { return start(env, info, W_INDICES, 0); }
static napi_value js_delete(napi_env env, napi_callback_info info) { return start(env, info, W_DELETE, 1); }
/******************************************************************************/
// glibc raises its mmap threshold to the biggest buffer freed, up to 32MB, so the columns a search loads and drops end up
// in the heaps of many arenas, which keep them: a viewer with 2GB of caches grew past 6GB. A fixed threshold gives each
// big buffer back as it is freed. One set in the environment is left alone.
static void malloc_setup(void)
{
#ifdef __GLIBC__
    static const struct {
        const char *name;
        int         param;
        int         value;
    } opts[] = {
        {"MALLOC_ARENA_MAX", M_ARENA_MAX, 2},
        {"MALLOC_MMAP_THRESHOLD_", M_MMAP_THRESHOLD, 262144},
        {"MALLOC_TRIM_THRESHOLD_", M_TRIM_THRESHOLD, 262144},
    };
    for (size_t i = 0; i < sizeof(opts) / sizeof(opts[0]); i++) {
        if (!getenv(opts[i].name)) mallopt(opts[i].param, opts[i].value);
    }
#endif
}
/******************************************************************************/
static napi_value init(napi_env env, napi_value exports)
{
    malloc_setup();
    napi_property_descriptor props[] = {
        {"open", NULL, js_open, NULL, NULL, NULL, napi_default, NULL},
        {"close", NULL, js_close, NULL, NULL, NULL, napi_default, NULL},
        {"setTypes", NULL, js_set_types, NULL, NULL, NULL, napi_default, NULL},
        {"search", NULL, js_search, NULL, NULL, NULL, napi_default, NULL},
        {"update", NULL, js_update, NULL, NULL, NULL, napi_default, NULL},
        {"ingest", NULL, js_ingest, NULL, NULL, NULL, napi_default, NULL},
        {"flush", NULL, js_flush, NULL, NULL, NULL, napi_default, NULL},
        {"merge", NULL, js_merge, NULL, NULL, NULL, napi_default, NULL},
        {"indices", NULL, js_indices, NULL, NULL, NULL, napi_default, NULL},
        {"deleteIndex", NULL, js_delete, NULL, NULL, NULL, napi_default, NULL},
        {"setSearchThreads", NULL, js_set_search_threads, NULL, NULL, NULL, napi_default, NULL},
        {"setSearchCache", NULL, js_set_search_cache, NULL, NULL, NULL, napi_default, NULL},
        {"setRefresh", NULL, js_set_refresh, NULL, NULL, NULL, napi_default, NULL},
        {"setColumnCache", NULL, js_set_column_cache, NULL, NULL, NULL, napi_default, NULL},
        {"setFilterCache", NULL, js_set_filter_cache, NULL, NULL, NULL, napi_default, NULL},
        {"setOrdinalCache", NULL, js_set_ordinal_cache, NULL, NULL, NULL, napi_default, NULL},
        {"setSegmentCache", NULL, js_set_segment_cache, NULL, NULL, NULL, napi_default, NULL},
        {"setLoadThreads", NULL, js_set_load_threads, NULL, NULL, NULL, napi_default, NULL},
        {"refresh", NULL, js_refresh, NULL, NULL, NULL, napi_default, NULL},
        {"dropped", NULL, js_dropped, NULL, NULL, NULL, napi_default, NULL},
        {"stats", NULL, js_stats, NULL, NULL, NULL, napi_default, NULL},
    };
    napi_define_properties(env, exports, sizeof(props) / sizeof(props[0]), props);
    return exports;
}
#ifndef NODE_GYP_MODULE_NAME
#define NODE_GYP_MODULE_NAME arkstore
#endif
NAPI_MODULE(NODE_GYP_MODULE_NAME, init)
