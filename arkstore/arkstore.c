/* arkstore.c -- capture's sessions writer for an arkstore:// sessionsDbUrl, a rootPlugins plugin
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * The packet threads hand their bulks of session docs to a writer thread, which ingests them and writes
 * a segment every arkstoreFlushSeconds. A merge thread folds the small segments of each index together.
 */
#include <inttypes.h>
#include "arkime.h"
#include "arkstore.h"

extern ArkimeConfig_t config;

LOCAL ArkstoreDb   *store;
LOCAL GAsyncQueue  *bulkQ;
LOCAL GThread      *writerThread;
LOCAL GThread      *mergeThread;
LOCAL volatile int  quitting;
LOCAL int           flushSeconds;
LOCAL int           mergeSeconds;
LOCAL uint64_t      flushDocs;
LOCAL uint64_t      mergeRows;
LOCAL volatile int  queued;
LOCAL uint64_t      docsWritten;
LOCAL uint64_t      docsFailed;
LOCAL int           typesFields;   // the config.maxDbField the types were last set for, writer thread only

typedef struct {
    char *json;
    int   len;
} ArkstoreBulk_t;

/******************************************************************************/
// The ip fields, so their strings are stored as addresses. Set by the writer before it ingests, and again whenever
// fields were added (WISE and plugin fields can come after the first bulk), so a session with a new ip field is
// never written before its type: one written as a string would stay one. A field still being defined is caught
// on a later pass.
LOCAL void arkstore_capture_set_types()
{
    int maxDbField = config.maxDbField;
    if (maxDbField == typesFields)
        return;

    BSB bsb;
    char *buf = g_malloc(1024 * 1024);
    BSB_INIT(bsb, buf, 1024 * 1024);
    BSB_EXPORT_u08(bsb, '{');
    int first = 1, complete = 1;
    for (int i = 0; i < maxDbField; i++) {
        const ArkimeFieldInfo_t *f = config.fields[i];
        if (!f || !f->dbFieldFull) {
            complete = 0;
            continue;
        }
        if (!ARKIME_FIELD_TYPE_IS_IP(f->type)) continue;
        if (!first) BSB_EXPORT_u08(bsb, ',');
        first = 0;
        BSB_EXPORT_sprintf(bsb, "\"%s\":\"ip\"", f->dbFieldFull);
    }
    BSB_EXPORT_u08(bsb, '}');
    char *err = NULL;
    if (BSB_IS_ERROR(bsb) || !arkstore_set_types(store, buf, BSB_LENGTH(bsb), &err))
        LOG("WARNING - arkstore types: %s", err ? err : "too many");
    else if (complete)
        typesFields = maxDbField;
    arkstore_free(err);
    g_free(buf);
}
/******************************************************************************/
LOCAL gpointer arkstore_capture_writer(gpointer UNUSED(uw))
{
    uint64_t lastFlush = time(NULL);
    while (1) {
        ArkstoreBulk_t *b = g_async_queue_timeout_pop(bulkQ, 200000);
        if (b) {
            arkstore_capture_set_types();
            char *err = NULL;
            uint64_t before = arkstore_buffered(store);
            uint64_t dropped = arkstore_dropped(store);
            if (!arkstore_ingest(store, b->json, b->len, &err)) {
                LOG("ERROR - arkstore ingest, skipped the bad docs: %s", err);
                arkstore_free(err);
                ARKIME_THREAD_INCR_NUM(docsFailed, arkstore_dropped(store) - dropped);
            }
            ARKIME_THREAD_INCR_NUM(docsWritten, arkstore_buffered(store) - before);
            arkime_http_free_buffer(b->json);
            ARKIME_TYPE_FREE(ArkstoreBulk_t, b);
            ARKIME_THREAD_DECR(queued);
        }
        uint64_t now = time(NULL);
        if (arkstore_buffered(store) && (arkstore_buffered(store) >= flushDocs || now - lastFlush >= (uint64_t)flushSeconds || (quitting && !queued))) {
            char *err = NULL;
            uint64_t dropped = arkstore_dropped(store);
            if (!arkstore_flush(store, &err)) {
                LOG("ERROR - arkstore flush, kept to try again: %s", err);
                arkstore_free(err);
                ARKIME_THREAD_INCR_NUM(docsFailed, arkstore_dropped(store) - dropped);
            }
            lastFlush = now;
        } else if (!arkstore_buffered(store)) {
            lastFlush = now;
        }
        if (quitting && !queued && !arkstore_buffered(store))
            break;
    }
    return NULL;
}
/******************************************************************************/
LOCAL gpointer arkstore_capture_merger(gpointer UNUSED(uw))
{
    int slept = 0;
    char *last = NULL;
    while (!quitting) {
        g_usleep(1000000);
        if (++slept < mergeSeconds) continue;
        slept = 0;
        char *err = NULL;
        if (!arkstore_merge(store, NULL, mergeRows, &err)) {
            // said each time it changes, a damaged segment would otherwise stop merges without a word
            if (!last || strcmp(last, err) != 0) LOG("arkstore merge: %s", err);
            g_free(last);
            last = g_strdup(err);
            arkstore_free(err);
        } else {
            g_free(last);
            last = NULL;
        }
    }
    g_free(last);
    return NULL;
}
/******************************************************************************/
LOCAL void arkstore_capture_send_bulk(char *json, int len)
{
    ArkstoreBulk_t *b = ARKIME_TYPE_ALLOC(ArkstoreBulk_t);
    b->json = json;
    b->len = len;
    ARKIME_THREAD_INCR(queued);
    g_async_queue_push(bulkQ, b);
}
/******************************************************************************/
LOCAL int arkstore_capture_queue_length()
{
    return queued;
}
/******************************************************************************/
LOCAL uint64_t arkstore_capture_dropped()
{
    return docsFailed;
}
/******************************************************************************/
LOCAL void arkstore_capture_exit()
{
    quitting = 1;
    if (writerThread) g_thread_join(writerThread);
    if (mergeThread) g_thread_join(mergeThread);
    arkstore_close(store);
    store = NULL;
    LOG("arkstore sessions written %" PRIu64 " failed %" PRIu64, docsWritten, docsFailed);
}
/******************************************************************************/
LOCAL const ArkimeSessionsDb_t arkstoreSessionsDb = {
    .queue_length = arkstore_capture_queue_length,
    .dropped      = arkstore_capture_dropped,
    .exit         = arkstore_capture_exit
};
/******************************************************************************/
/* A merge builds its segment in memory, about ARKSTORE_MERGE_ROW_BYTES a session,
 * so the default is a quarter of the memory we may use. Capture's packets and,
 * on a single host, the viewer's caches come out of the same memory, and the
 * bounds keep a small machine from merging in dribs and a large one from taking
 * tens of GB because it can. Set arkstoreMergeRows to go outside them.
 */
#define ARKSTORE_MERGE_ROW_BYTES  4500
#define ARKSTORE_MERGE_ROWS_MIN   100000
#define ARKSTORE_MERGE_ROWS_MAX   2000000
#define ARKSTORE_MERGE_NO_MEMORY  (2ULL * 1024 * 1024 * 1024)

LOCAL uint32_t arkstore_default_merge_rows()
{
    const uint64_t total = arkime_memory_total();
    const uint64_t budget = total ? total / 4 : ARKSTORE_MERGE_NO_MEMORY;
    const uint64_t rows = budget / ARKSTORE_MERGE_ROW_BYTES;

    if (rows < ARKSTORE_MERGE_ROWS_MIN)
        return ARKSTORE_MERGE_ROWS_MIN;
    if (rows > ARKSTORE_MERGE_ROWS_MAX)
        return ARKSTORE_MERGE_ROWS_MAX;
    return rows;
}
/******************************************************************************/
// arkstore:///path/to/dir
LOCAL const ArkimeSessionsDb_t *arkstore_capture_sessions_init(const char *url)
{
    const char *dir = url + strlen("arkstore://");
    char *err = NULL;

    // Merges already keep segments small, which is what hourly indices do for OpenSearch/Elasticsearch, here they'd only
    // be more indices for every search to open. Ones already in the store, or copied to it, are still searched.
    if (config.rotate < ARKIME_ROTATE_DAILY) {
        char *rotateIndex = arkime_config_str(NULL, "rotateIndex", "daily");
        CONFIGEXIT("rotateIndex=%s can't be used with arkstore, set it to daily, weekly or monthly. Indices already in %s are still searched.", rotateIndex, dir);
    }

    store = arkstore_open(dir, FALSE, &err);
    if (!store)
        LOGEXIT("ERROR - arkstore %s: %s", dir, err);

    flushSeconds = arkime_config_int(NULL, "arkstoreFlushSeconds", 2, 1, 3600);
    flushDocs = arkime_config_int(NULL, "arkstoreFlushDocs", 100000, 1000, 10000000);
    mergeSeconds = arkime_config_int(NULL, "arkstoreMergeSeconds", 30, 1, 86400);
    mergeRows = arkime_config_int(NULL, "arkstoreMergeRows", arkstore_default_merge_rows(), 10000, 100000000);

    bulkQ = g_async_queue_new();
    writerThread = g_thread_new("arkime-arkstore-writer", arkstore_capture_writer, NULL);
    mergeThread = g_thread_new("arkime-arkstore-merge", arkstore_capture_merger, NULL);

    // One doc per line with its index and _id. The *Tokens fields stay out, arkstore matches text on the fields themselves.
    arkime_db_set_send_bulk2(arkstore_capture_send_bulk, FALSE, TRUE, 0xffff);

    LOG("arkstore sessions enabled: %s, merge rows %" PRIu64, dir, mergeRows);
    return &arkstoreSessionsDb;
}
/******************************************************************************/
void arkime_plugin_init()
{
    arkime_db_sessions_register("arkstore", arkstore_capture_sessions_init);
}
