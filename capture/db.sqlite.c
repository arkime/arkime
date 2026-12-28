/******************************************************************************/
/* db.sqlite.c -- SQLite dbUrl writer for capture's stats, dstats, files, fields,
 *                sequence and detections, the same tables as the viewer's
 *                common/arkimeDb.sqlite.js cluster collections
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <fcntl.h>
#include "arkime.h"
#include "arkimeconfig.h"
#include <inttypes.h>

extern ArkimeConfig_t config;

#ifdef HAVE_SQLITE
#include <sqlite3.h>

// The most writes waiting before droppable ones, like the files updates, are dropped
#define SQLITE_MAX_DROPPABLE 500
// A write the db was busy for is tried again this many times, a second apart, like db.pg.c. An I/O error or
// a full disk rarely clears that fast, so one of those gets SQLITE_IO_RETRIES.
#define SQLITE_MAX_RETRIES   30
#define SQLITE_IO_RETRIES    3

enum {
    SQLITE_OP_PUT,
    SQLITE_OP_UPDATE,
    SQLITE_OP_DELETE,
    SQLITE_OP_SEQUENCE,
    SQLITE_OP_EACH,
    SQLITE_OP_SHORTCUTS,
    SQLITE_OP_EXIT
};

typedef struct {
    int    n;
    char **id;
    char **doc;
} ArkimeDbSqliteRows_t;

typedef struct {
    const char          *table;
    char                *id;
    char                *json;
    char               **names;
    ArkimeSeqNum_cb      func;
    ArkimeDbRow_cb       rowFunc;
    ArkimeDbShortcut_cb  shortcutFunc;
    ArkimeDbEachDone_cb  doneFunc;
    gpointer             uw;
    ArkimeDbSqliteRows_t            *rows;
    uint64_t             version;
    int                  type;
    int                  priority;
    int                  tries;
    uint32_t             seq;
} ArkimeDbSqliteOp_t;

LOCAL sqlite3      *sqliteDb;
LOCAL ARKIME_LOCK_DEFINE(sqliteDb);
LOCAL GAsyncQueue  *sqliteQueue;
LOCAL GThread      *sqliteThread;
LOCAL int           sqliteOutstanding;
LOCAL uint64_t      sqliteDropped;
LOCAL uint64_t      sqliteFailed;
LOCAL uint64_t      sqliteLost;
// The error of the statement that failed last, a ROLLBACK after it resets sqlite3_errcode. SQLite thread only.
LOCAL int           sqliteLastRc;
// Set by exit, the writes still queued then get SQLITE_IO_RETRIES tries. A normal quit waits for the queue to
// empty before exit, so there the writes keep their full tries and a held lock delays the quit, not a write.
LOCAL volatile int  sqliteExiting;
// Set when a write ran out of tries, until a write works the ones queued behind it get one try each, so a full
// disk doesn't hold every queued write, and capture's exit, for SQLITE_MAX_RETRIES seconds. SQLite thread only.
LOCAL gboolean      sqliteFailing;
// The shortcuts query compares the lookups table's f_system and f_name columns, which use their indexes,
// unless a dry run finds a table from before they were added
LOCAL gboolean      sqliteLookupCols;

// arkime_db_cluster_tables, each named with the cluster prefix like the ES indices
LOCAL const ArkimeDbTable_t *sqliteLayout;
LOCAL char        **sqliteTables;
// Live captures version the stats doc so an out of order one is skipped
LOCAL uint64_t      sqliteStatsVersion;

/******************************************************************************/
LOCAL int arkime_db_sqlite_table_num(const char *name)
{
    for (int i = 0; sqliteLayout[i].name; i++) {
        if (strcmp(name, sqliteLayout[i].name) == 0)
            return i;
    }
    return -1;
}
/******************************************************************************/
LOCAL const char *arkime_db_sqlite_table(const char *name)
{
    const int n = arkime_db_sqlite_table_num(name);
    if (n < 0)
        LOGEXIT("ERROR - Unknown SQLite table %s", name);
    return sqliteTables[n];
}
/******************************************************************************/
// rc is what the failed call returned, 0 to use the connection's error
LOCAL void arkime_db_sqlite_log_error_rc(const char *what, int rc)
{
    static time_t lastLog;
    const time_t now = time(NULL);
    if (!rc)
        rc = sqlite3_extended_errcode(sqliteDb);
    sqliteLastRc = rc;
    ARKIME_THREAD_INCR(sqliteFailed);
    if (now - lastLog < 10 && !config.debug)
        return;
    lastLog = now;
    LOG("ERROR - SQLite %s: %s", what, (rc & 0xff) == (sqlite3_errcode(sqliteDb) & 0xff) ? sqlite3_errmsg(sqliteDb) : sqlite3_errstr(rc));
}
/******************************************************************************/
LOCAL void arkime_db_sqlite_log_error(const char *what)
{
    arkime_db_sqlite_log_error_rc(what, 0);
}
/******************************************************************************/
// Caller holds the sqliteDb lock. Binds the text params, a NULL one is skipped. Returns the statement to step, NULL on error.
LOCAL sqlite3_stmt *arkime_db_sqlite_prepare(const char *what, const char *sql, int nParams, const char *const *params)
{
    sqlite3_stmt *stmt;
    if (sqlite3_prepare_v2(sqliteDb, sql, -1, &stmt, NULL) != SQLITE_OK) {
        arkime_db_sqlite_log_error(what);
        return NULL;
    }
    for (int i = 0; i < nParams; i++) {
        if (params[i])
            sqlite3_bind_text(stmt, i + 1, params[i], -1, SQLITE_TRANSIENT);
    }
    return stmt;
}
/******************************************************************************/
// Caller holds the sqliteDb lock
LOCAL gboolean arkime_db_sqlite_command(const char *what, const char *sql, int nParams, const char *const *params)
{
    sqlite3_stmt *stmt = arkime_db_sqlite_prepare(what, sql, nParams, params);
    if (!stmt)
        return FALSE;
    const int rc = sqlite3_step(stmt);
    if (rc != SQLITE_DONE && rc != SQLITE_ROW)
        arkime_db_sqlite_log_error_rc(what, rc);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE || rc == SQLITE_ROW;
}
/******************************************************************************/
// Caller holds the sqliteDb lock. Returns the new value or 0 on failure, the same as the viewer's nextSequence.
LOCAL uint32_t arkime_db_sqlite_next_sequence(const char *name)
{
    const char *t = arkime_db_sqlite_table("sequence");
    char sql[400];
    snprintf(sql, sizeof(sql), "INSERT INTO %s (id, json) VALUES (?, '{\"seq\":1}') "
             "ON CONFLICT(id) DO UPDATE SET json = json_set(%s.json, '$.seq', COALESCE(json_extract(%s.json, '$.seq'), 0) + 1) "
             "RETURNING json_extract(json, '$.seq')", t, t, t);
    const char *params[1] = {name};
    sqlite3_stmt *stmt = arkime_db_sqlite_prepare("sequence", sql, 1, params);
    if (!stmt)
        return 0;
    uint32_t seq = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW)
        seq = sqlite3_column_int64(stmt, 0);
    else
        arkime_db_sqlite_log_error("sequence");
    sqlite3_finalize(stmt);
    return seq;
}
/******************************************************************************/
// Caller holds the sqliteDb lock. A version only replaces an older one, which keeps
// out of order stats out like ES external versioning.
LOCAL gboolean arkime_db_sqlite_do_put(const char *name, const char *id, const char *json, uint64_t version)
{
    const char *t = arkime_db_sqlite_table(name);
    char sql[400];
    if (version) {
        char vstr[30];
        snprintf(vstr, sizeof(vstr), "%" PRIu64, version);
        const char *params[3] = {id, json, vstr};
        snprintf(sql, sizeof(sql), "INSERT INTO %s (id, json, version) VALUES (?, ?, CAST(? AS INTEGER)) "
                 "ON CONFLICT(id) DO UPDATE SET json = excluded.json, version = excluded.version WHERE %s.version < excluded.version", t, t);
        return arkime_db_sqlite_command(name, sql, 3, params);
    }

    const char *params[2] = {id, json};
    snprintf(sql, sizeof(sql), "INSERT INTO %s (id, json) VALUES (?, ?) "
             "ON CONFLICT(id) DO UPDATE SET json = excluded.json, version = %s.version + 1", t, t);
    return arkime_db_sqlite_command(name, sql, 2, params);
}
/******************************************************************************/
// Appends the top level pairs of a json object, except the keys in skip, a value keeps its quotes
// The pairs js0n finds in a json object, NULL when it isn't one. Each pair is 4 entries and takes at least
// 4 bytes ("":0) plus a comma, so len / 4 + 2 pairs is always room enough.
LOCAL uint32_t *arkime_db_sqlite_object(const char *json, int len)
{
    int i = 0;
    while (i < len && g_ascii_isspace(json[i]))
        i++;
    if (i == len || json[i] != '{')
        return NULL;
    const uint32_t size = 4 * (len / 4 + 2) + 1;
    uint32_t *pairs = g_new(uint32_t, size);
    if (js0n((const uint8_t *)json, len, pairs, size * sizeof(uint32_t)) != 0) {
        g_free(pairs);
        return NULL;
    }
    return pairs;
}
/******************************************************************************/
// Appends the top level pairs of a json object, except the keys in skip, a value keeps its quotes.
// Keys are compared as written, so "a\u0062" and "ab" stay two keys.
LOCAL gboolean arkime_db_sqlite_pairs(GString *out, const char *json, int len, const char *skip, const uint32_t *skipOut)
{
    uint32_t *pairs = arkime_db_sqlite_object(json, len);
    if (!pairs)
        return FALSE;
    for (int i = 0; pairs[i]; i += 4) {
        if (skip) {
            gboolean found = FALSE;
            for (int s = 0; skipOut[s] && !found; s += 4) {
                found = skipOut[s + 1] == pairs[i + 1] && memcmp(skip + skipOut[s], json + pairs[i], pairs[i + 1]) == 0;
            }
            if (found)
                continue;
        }
        uint32_t voff = pairs[i + 2];
        uint32_t vlen = pairs[i + 3];
        // js0n leaves the quotes off a string
        if (voff > 0 && json[voff - 1] == '"') {
            voff--;
            vlen += 2;
        }
        if (out->len > 1)
            g_string_append_c(out, ',');
        g_string_append_c(out, '"');
        g_string_append_len(out, json + pairs[i], pairs[i + 1]);
        g_string_append(out, "\":");
        g_string_append_len(out, json + voff, vlen);
    }
    g_free(pairs);
    return TRUE;
}
/******************************************************************************/
// Caller holds the sqliteDb lock. The update's top level fields replace the doc's, like the viewer's update and
// Postgres' doc || update. A doc that isn't there stays missing.
LOCAL gboolean arkime_db_sqlite_do_update(const char *name, const char *id, const char *json)
{
    const char *t = arkime_db_sqlite_table(name);
    char sql[300];
    // A transaction a failed COMMIT or ROLLBACK left open would keep the write lock from every other process
    if (!sqlite3_get_autocommit(sqliteDb))
        sqlite3_exec(sqliteDb, "ROLLBACK", NULL, NULL, NULL);
    if (!arkime_db_sqlite_command(name, "BEGIN IMMEDIATE", 0, NULL))
        return FALSE;

    snprintf(sql, sizeof(sql), "SELECT json FROM %s WHERE id = ?", t);
    const char *params[2] = {id, NULL};
    sqlite3_stmt *stmt = arkime_db_sqlite_prepare(name, sql, 1, params);
    gboolean ok = stmt != NULL;
    const int rc = stmt ? sqlite3_step(stmt) : SQLITE_ERROR;
    if (stmt && rc != SQLITE_ROW && rc != SQLITE_DONE) {
        arkime_db_sqlite_log_error_rc(name, rc);
        ok = FALSE;
    }
    if (rc == SQLITE_ROW) {
        const char *old = (const char *)sqlite3_column_text(stmt, 0);
        const int oldLen = sqlite3_column_bytes(stmt, 0);
        const int len = strlen(json);
        uint32_t *updOut = arkime_db_sqlite_object(json, len);
        GString *doc = g_string_new("{");
        ok = updOut &&
             arkime_db_sqlite_pairs(doc, old, oldLen, json, updOut) &&
             arkime_db_sqlite_pairs(doc, json, len, NULL, NULL);
        g_free(updOut);
        g_string_append_c(doc, '}');
        sqlite3_finalize(stmt);
        stmt = NULL;
        if (ok) {
            snprintf(sql, sizeof(sql), "UPDATE %s SET json = ?, version = version + 1 WHERE id = ?", t);
            const char *uparams[2] = {doc->str, id};
            ok = arkime_db_sqlite_command(name, sql, 2, uparams);
        } else {
            LOG("ERROR - SQLite %s update of %s isn't a json object", name, id);
        }
        g_string_free(doc, TRUE);
    }
    if (stmt)
        sqlite3_finalize(stmt);
    // A COMMIT that fails (full disk, I/O error, busy) leaves the transaction open, roll it back so the
    // write lock is let go and the caller can try the update again
    if (ok && !arkime_db_sqlite_command(name, "COMMIT", 0, NULL))
        ok = FALSE;
    if (!sqlite3_get_autocommit(sqliteDb))
        sqlite3_exec(sqliteDb, "ROLLBACK", NULL, NULL, NULL);
    return ok;
}
/******************************************************************************/
LOCAL void arkime_db_sqlite_rows_free(ArkimeDbSqliteRows_t *rows)
{
    if (!rows)
        return;
    for (int i = 0; i < rows->n; i++) {
        g_free(rows->id[i]);
        g_free(rows->doc[i]);
    }
    g_free(rows->id);
    g_free(rows->doc);
    g_free(rows);
}
/******************************************************************************/
// Caller holds the sqliteDb lock. Every row of a two text column query, NULL on error.
LOCAL ArkimeDbSqliteRows_t *arkime_db_sqlite_rows(const char *what, const char *sql, int nParams, const char *const *params)
{
    sqlite3_stmt *stmt = arkime_db_sqlite_prepare(what, sql, nParams, params);
    if (!stmt)
        return NULL;
    ArkimeDbSqliteRows_t *rows = g_new0(ArkimeDbSqliteRows_t, 1);
    int size = 0;
    int rc;
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        // The table allows a NULL id, only a hand inserted row has one
        if (sqlite3_column_type(stmt, 0) == SQLITE_NULL || sqlite3_column_type(stmt, 1) == SQLITE_NULL)
            continue;
        if (rows->n == size) {
            size = size ? size * 2 : 64;
            rows->id = g_renew(char *, rows->id, size);
            rows->doc = g_renew(char *, rows->doc, size);
        }
        rows->id[rows->n] = g_strdup((const char *)sqlite3_column_text(stmt, 0));
        rows->doc[rows->n] = g_strdup((const char *)sqlite3_column_text(stmt, 1));
        rows->n++;
    }
    if (rc != SQLITE_DONE) {
        arkime_db_sqlite_log_error(what);
        arkime_db_sqlite_rows_free(rows);
        rows = NULL;
    }
    sqlite3_finalize(stmt);
    return rows;
}
/******************************************************************************/
// Caller holds the sqliteDb lock
LOCAL ArkimeDbSqliteRows_t *arkime_db_sqlite_each_rows(const char *table)
{
    char sql[200];
    snprintf(sql, sizeof(sql), "SELECT id, json FROM %s", arkime_db_sqlite_table(table));
    return arkime_db_sqlite_rows(table, sql, 0, NULL);
}
/******************************************************************************/
// Caller holds the sqliteDb lock. The system ip shortcuts with these names.
LOCAL ArkimeDbSqliteRows_t *arkime_db_sqlite_shortcuts_rows(char **names, gboolean full)
{
    int n = 0;
    while (names[n])
        n++;
    if (n == 0)
        return g_new0(ArkimeDbSqliteRows_t, 1);

    GString *sql = g_string_new(NULL);
    const char *t = arkime_db_sqlite_table("lookups");
    g_string_printf(sql, "SELECT id, %s FROM %s WHERE %s = 1 AND %s IN (",
                    full ? "json" : "json_object('name', json_extract(json, '$.name'), 'updateTime', json_extract(json, '$.updateTime'), 'system', json('true'))",
                    t,
                    sqliteLookupCols ? "f_system" : "json_extract(json, '$.system')",
                    sqliteLookupCols ? "f_name" : "json_extract(json, '$.name')");
    for (int i = 0; i < n; i++)
        g_string_append(sql, i ? ",?" : "?");
    g_string_append_c(sql, ')');
    ArkimeDbSqliteRows_t *rows = arkime_db_sqlite_rows("lookups", sql->str, n, (const char *const *)names);
    g_string_free(sql, TRUE);
    return rows;
}
/******************************************************************************/
LOCAL void arkime_db_sqlite_op_free(ArkimeDbSqliteOp_t *op)
{
    g_free(op->id);
    g_free(op->json);
    g_strfreev(op->names);
    arkime_db_sqlite_rows_free(op->rows);
    ARKIME_TYPE_FREE(ArkimeDbSqliteOp_t, op);
}
/******************************************************************************/
// Main thread, sqliteOutstanding only drops once the callbacks ran so exit waits for them
LOCAL gboolean arkime_db_sqlite_answer(gpointer data)
{
    ArkimeDbSqliteOp_t *op = data;

    if (op->type == SQLITE_OP_SEQUENCE) {
        if (op->seq)
            op->func(op->seq, op->uw);
    } else {
        ArkimeDbSqliteRows_t *rows = op->rows;
        for (int i = 0; rows && i < rows->n; i++) {
            const int idLen = strlen(rows->id[i]);
            const int docLen = strlen(rows->doc[i]);
            if (op->type == SQLITE_OP_EACH)
                op->rowFunc((uint8_t *)rows->id[i], idLen, (uint8_t *)rows->doc[i], docLen);
            else
                op->shortcutFunc((uint8_t *)rows->id[i], idLen, (uint8_t *)rows->doc[i], docLen, op->uw);
        }
        op->doneFunc(rows != NULL, op->uw);
    }

    arkime_db_sqlite_op_free(op);
    ARKIME_THREAD_DECR(sqliteOutstanding);
    return G_SOURCE_REMOVE;
}
/******************************************************************************/
LOCAL void *arkime_db_sqlite_thread(void *UNUSED(threadp))
{
    while (1) {
        ArkimeDbSqliteOp_t *op = g_async_queue_pop(sqliteQueue);
        if (op->type == SQLITE_OP_EXIT) {
            arkime_db_sqlite_op_free(op);
            break;
        }

        char sql[300];
        while (1) {
            gboolean ok = TRUE;
            ARKIME_LOCK(sqliteDb);
            sqliteLastRc = 0;
            switch (op->type) {
            case SQLITE_OP_PUT:
                ok = arkime_db_sqlite_do_put(op->table, op->id, op->json, op->version);
                break;
            case SQLITE_OP_UPDATE:
                ok = arkime_db_sqlite_do_update(op->table, op->id, op->json);
                break;
            case SQLITE_OP_DELETE: {
                const char *params[1] = {op->id};
                snprintf(sql, sizeof(sql), "DELETE FROM %s WHERE id = ?", arkime_db_sqlite_table(op->table));
                ok = arkime_db_sqlite_command(op->table, sql, 1, params);
                break;
            }
            case SQLITE_OP_EACH:
                op->rows = arkime_db_sqlite_each_rows(op->table);
                break;
            case SQLITE_OP_SHORTCUTS:
                op->rows = arkime_db_sqlite_shortcuts_rows(op->names, op->version);
                break;
            default:
                op->seq = arkime_db_sqlite_next_sequence(op->id);
                break;
            }
            // Only a lock or I/O error is worth another try, a bad statement or doc fails the same way again
            const int rc = sqliteLastRc & 0xff;
            ARKIME_UNLOCK(sqliteDb);

            if (op->type != SQLITE_OP_PUT && op->type != SQLITE_OP_UPDATE && op->type != SQLITE_OP_DELETE)
                break;
            if (ok) {
                sqliteFailing = FALSE;
                break;
            }
            if (op->priority == ARKIME_HTTP_PRIORITY_DROPPABLE ||
                (rc != SQLITE_BUSY && rc != SQLITE_LOCKED && rc != SQLITE_IOERR && rc != SQLITE_FULL))
                break;
            const int maxTries = (sqliteExiting || rc == SQLITE_IOERR || rc == SQLITE_FULL) ? SQLITE_IO_RETRIES : SQLITE_MAX_RETRIES;
            if (sqliteFailing || ++op->tries >= maxTries) {
                ARKIME_THREAD_INCR(sqliteLost);
                if (!sqliteFailing)
                    LOG("ERROR - SQLite %s write of %s lost after %d tries, the writes after it get one try until one works", op->table, op->id, op->tries);
                sqliteFailing = TRUE;
                break;
            }
            sleep(1);
        }

        // Callbacks run on the main thread, same as ES answers
        if ((op->type == SQLITE_OP_SEQUENCE && op->func) || op->type == SQLITE_OP_EACH || op->type == SQLITE_OP_SHORTCUTS) {
            g_idle_add_full(G_PRIORITY_DEFAULT, arkime_db_sqlite_answer, op, NULL);
            continue;
        }

        arkime_db_sqlite_op_free(op);
        ARKIME_THREAD_DECR(sqliteOutstanding);
    }
    return NULL;
}
/******************************************************************************/
LOCAL void arkime_db_sqlite_push(ArkimeDbSqliteOp_t *op)
{
    ARKIME_THREAD_INCR(sqliteOutstanding);
    g_async_queue_push(sqliteQueue, op);
}
/******************************************************************************/
LOCAL void arkime_db_sqlite_push_write(int type, const char *table, const char *id, const char *json, int len, uint64_t version, int priority)
{
    if (priority == ARKIME_HTTP_PRIORITY_DROPPABLE && __atomic_load_n(&sqliteOutstanding, __ATOMIC_RELAXED) > SQLITE_MAX_DROPPABLE) {
        ARKIME_THREAD_INCR(sqliteDropped);
        return;
    }

    ArkimeDbSqliteOp_t *op = ARKIME_TYPE_ALLOC0(ArkimeDbSqliteOp_t);
    op->type = type;
    const int n = arkime_db_sqlite_table_num(table);
    if (n < 0)
        LOGEXIT("ERROR - Unknown SQLite table %s", table);
    op->table = sqliteLayout[n].name;
    op->id = g_strdup(id);
    if (json)
        op->json = g_strndup(json, len);
    op->version = version;
    op->priority = priority;
    arkime_db_sqlite_push(op);
}
/******************************************************************************/
LOCAL void arkime_db_sqlite_put_version(const char *table, const char *id, const char *json, int len, uint64_t version, gboolean sync, int priority)
{
    if (!sync) {
        arkime_db_sqlite_push_write(SQLITE_OP_PUT, table, id, json, len, version, priority);
        return;
    }

    char *doc = g_strndup(json, len);
    ARKIME_LOCK(sqliteDb);
    arkime_db_sqlite_do_put(table, id, doc, version);
    ARKIME_UNLOCK(sqliteDb);
    g_free(doc);
}
/******************************************************************************/
LOCAL void arkime_db_sqlite_put(const char *table, const char *id, const char *json, int len, gboolean sync, int priority)
{
    arkime_db_sqlite_put_version(table, id, json, len, 0, sync, priority);
}
/******************************************************************************/
LOCAL void arkime_db_sqlite_put_stats(const char *json, int len, gboolean sync, int priority)
{
    arkime_db_sqlite_put_version("stats", config.nodeName, json, len, config.pcapReadOffline ? 0 : __atomic_add_fetch(&sqliteStatsVersion, 1, __ATOMIC_RELAXED), sync, priority);
}
/******************************************************************************/
LOCAL void arkime_db_sqlite_update(const char *table, const char *id, const char *json, int len, int priority)
{
    arkime_db_sqlite_push_write(SQLITE_OP_UPDATE, table, id, json, len, 0, priority);
}
/******************************************************************************/
LOCAL void arkime_db_sqlite_delete(const char *table, const char *id)
{
    arkime_db_sqlite_push_write(SQLITE_OP_DELETE, table, id, NULL, 0, 0, ARKIME_HTTP_PRIORITY_BEST);
}
/******************************************************************************/
LOCAL void arkime_db_sqlite_sequence(const char *name, ArkimeSeqNum_cb func, gpointer uw)
{
    ArkimeDbSqliteOp_t *op = ARKIME_TYPE_ALLOC0(ArkimeDbSqliteOp_t);
    op->type = SQLITE_OP_SEQUENCE;
    op->id = g_strdup(name);
    op->func = func;
    op->uw = uw;
    arkime_db_sqlite_push(op);
}
/******************************************************************************/
LOCAL uint32_t arkime_db_sqlite_sequence_sync(const char *name)
{
    while (1) {
        ARKIME_LOCK(sqliteDb);
        const uint32_t seq = arkime_db_sqlite_next_sequence(name);
        ARKIME_UNLOCK(sqliteDb);
        if (seq)
            return seq;
        LOG("ERROR - Couldn't fetch sequence %s from SQLite, retrying", name);
        sleep(1);
    }
}
/******************************************************************************/
LOCAL gboolean arkime_db_sqlite_each(const char *table, ArkimeDbRow_cb func)
{
    if (arkime_db_sqlite_table_num(table) < 0)
        return FALSE;

    ARKIME_LOCK(sqliteDb);
    ArkimeDbSqliteRows_t *rows = arkime_db_sqlite_each_rows(table);
    ARKIME_UNLOCK(sqliteDb);
    if (!rows) {
        LOG("ERROR - Couldn't load %s from SQLite", table);
        return FALSE;
    }
    for (int i = 0; i < rows->n; i++)
        func((uint8_t *)rows->id[i], strlen(rows->id[i]), (uint8_t *)rows->doc[i], strlen(rows->doc[i]));
    arkime_db_sqlite_rows_free(rows);
    return TRUE;
}
/******************************************************************************/
// Read on the SQLite thread, answered on the main thread
LOCAL void arkime_db_sqlite_each_async(const char *table, ArkimeDbRow_cb func, ArkimeDbEachDone_cb done, gpointer uw)
{
    const int n = arkime_db_sqlite_table_num(table);
    if (n < 0) {
        done(FALSE, uw);
        return;
    }

    ArkimeDbSqliteOp_t *op = ARKIME_TYPE_ALLOC0(ArkimeDbSqliteOp_t);
    op->type = SQLITE_OP_EACH;
    op->table = sqliteLayout[n].name;
    op->rowFunc = func;
    op->doneFunc = done;
    op->uw = uw;
    arkime_db_sqlite_push(op);
}
/******************************************************************************/
LOCAL gboolean arkime_db_sqlite_shortcuts(char **names, gboolean full, ArkimeDbShortcut_cb func, gpointer uw)
{
    ARKIME_LOCK(sqliteDb);
    ArkimeDbSqliteRows_t *rows = arkime_db_sqlite_shortcuts_rows(names, full);
    ARKIME_UNLOCK(sqliteDb);
    if (!rows) {
        LOG("ERROR - Couldn't load the ip shortcuts from SQLite");
        return FALSE;
    }
    for (int i = 0; i < rows->n; i++)
        func((uint8_t *)rows->id[i], strlen(rows->id[i]), (uint8_t *)rows->doc[i], strlen(rows->doc[i]), uw);
    arkime_db_sqlite_rows_free(rows);
    return TRUE;
}
/******************************************************************************/
// Read on the SQLite thread, answered on the main thread
LOCAL void arkime_db_sqlite_shortcuts_async(char **names, gboolean full, ArkimeDbShortcut_cb func, ArkimeDbEachDone_cb done, gpointer uw)
{
    ArkimeDbSqliteOp_t *op = ARKIME_TYPE_ALLOC0(ArkimeDbSqliteOp_t);
    op->type = SQLITE_OP_SHORTCUTS;
    op->table = "lookups";
    op->names = g_strdupv(names);
    op->version = full;
    op->shortcutFunc = func;
    op->doneFunc = done;
    op->uw = uw;
    arkime_db_sqlite_push(op);
}
/******************************************************************************/
LOCAL gboolean arkime_db_sqlite_file_exists(const char *node, const char *name, uint32_t *num)
{
    const char *t = arkime_db_sqlite_table("files");
    char sql[300];
    snprintf(sql, sizeof(sql), "SELECT f_num FROM %s WHERE f_node = ? AND f_name = ? ORDER BY f_num DESC LIMIT 1", t);
    const char *params[2] = {node, name};

    ARKIME_LOCK(sqliteDb);
    sqlite3_stmt *stmt = arkime_db_sqlite_prepare("files", sql, 2, params);
    gboolean found = FALSE;
    if (stmt) {
        const int rc = sqlite3_step(stmt);
        if (rc == SQLITE_ROW && sqlite3_column_type(stmt, 0) != SQLITE_NULL) {
            found = TRUE;
            if (num)
                *num = sqlite3_column_int64(stmt, 0);
        } else if (rc != SQLITE_DONE) {
            arkime_db_sqlite_log_error("files");
        }
        sqlite3_finalize(stmt);
    }
    ARKIME_UNLOCK(sqliteDb);
    return found;
}
/******************************************************************************/
LOCAL int arkime_db_sqlite_queue_length()
{
    return sqliteDb ? __atomic_load_n(&sqliteOutstanding, __ATOMIC_RELAXED) : 0;
}
/******************************************************************************/
// Finishes everything queued before closing
LOCAL void arkime_db_sqlite_exit()
{
    if (!sqliteDb)
        return;

    sqliteExiting = 1;
    ArkimeDbSqliteOp_t *op = ARKIME_TYPE_ALLOC0(ArkimeDbSqliteOp_t);
    op->type = SQLITE_OP_EXIT;
    g_async_queue_push(sqliteQueue, op);
    g_thread_join(sqliteThread);
    g_async_queue_unref(sqliteQueue);

    if (sqliteDropped)
        LOG("SQLite dropped %" PRIu64 " droppable writes", sqliteDropped);
    if (sqliteLost)
        LOG("SQLite lost %" PRIu64 " writes the db was busy or failing for", sqliteLost);
    if (sqliteFailed)
        LOG("SQLite had %" PRIu64 " failed statements", sqliteFailed);

    sqlite3_close(sqliteDb);
    sqliteDb = NULL;
}
/******************************************************************************/
LOCAL const ArkimeClusterDb_t sqliteClusterDb = {
    .put             = arkime_db_sqlite_put,
    .put_stats       = arkime_db_sqlite_put_stats,
    .update          = arkime_db_sqlite_update,
    .del             = arkime_db_sqlite_delete,
    .sequence        = arkime_db_sqlite_sequence,
    .sequence_sync   = arkime_db_sqlite_sequence_sync,
    .each            = arkime_db_sqlite_each,
    .each_async      = arkime_db_sqlite_each_async,
    .shortcuts       = arkime_db_sqlite_shortcuts,
    .shortcuts_async = arkime_db_sqlite_shortcuts_async,
    .file_exists     = arkime_db_sqlite_file_exists,
    .queue_length    = arkime_db_sqlite_queue_length,
    .exit            = arkime_db_sqlite_exit
};
/******************************************************************************/
// Several captures and viewers can race adding a column, a duplicate means it is there now
LOCAL void arkime_db_sqlite_create(const char *sql)
{
    char *err = NULL;
    if (sqlite3_exec(sqliteDb, sql, NULL, NULL, &err) != SQLITE_OK) {
        if (!err || !strstr(err, "duplicate column"))
            LOGEXIT("ERROR - Couldn't create the SQLite tables: %s\n%s", err ? err : "", sql);
    }
    sqlite3_free(err);
}
/******************************************************************************/
LOCAL gboolean arkime_db_sqlite_has_column(const char *table, const char *col)
{
    char sql[200];
    snprintf(sql, sizeof(sql), "SELECT 1 FROM pragma_table_xinfo('%s') WHERE name = ?", table);
    const char *params[1] = {col};
    sqlite3_stmt *stmt = arkime_db_sqlite_prepare(table, sql, 1, params);
    if (!stmt)
        LOGEXIT("ERROR - Couldn't read the %s columns", table);
    const gboolean have = sqlite3_step(stmt) == SQLITE_ROW;
    sqlite3_finalize(stmt);
    return have;
}
/******************************************************************************/
// The viewer's SQLite collection layout, (id, json) with its indexed fields as virtual columns. The version
// column versions the stats doc, the viewer's collections leave it alone.
LOCAL void arkime_db_sqlite_table_init(int n)
{
    const char *t = sqliteTables[n];
    char sql[600];
    snprintf(sql, sizeof(sql), "CREATE TABLE IF NOT EXISTS %s (id TEXT PRIMARY KEY NOT NULL, json TEXT NOT NULL, version INTEGER DEFAULT 1)", t);
    arkime_db_sqlite_create(sql);
    if (!arkime_db_sqlite_has_column(t, "version")) {
        snprintf(sql, sizeof(sql), "ALTER TABLE %s ADD COLUMN version INTEGER DEFAULT 1", t);
        arkime_db_sqlite_create(sql);
    }

    for (const ArkimeDbField_t *field = sqliteLayout[n].fields; field && field->field; field++) {
        if (!field->indexed)
            continue;
        // Same names as the viewer, a dotted field is column f_a__b
        char col[100];
        int  cl = 0;
        col[cl++] = 'f';
        col[cl++] = '_';
        for (const char *c = field->field; *c && cl < (int)sizeof(col) - 3; c++) {
            if (*c == '.') {
                col[cl++] = '_';
                col[cl++] = '_';
            } else {
                col[cl++] = *c;
            }
        }
        col[cl] = 0;
        if (!arkime_db_sqlite_has_column(t, col)) {
            snprintf(sql, sizeof(sql), "ALTER TABLE %s ADD COLUMN %s GENERATED ALWAYS AS (json_extract(json, '$.%s')) VIRTUAL", t, col, field->field);
            arkime_db_sqlite_create(sql);
        }
        snprintf(sql, sizeof(sql), "CREATE INDEX IF NOT EXISTS %s_%s ON %s (%s)", t, col, t, col);
        arkime_db_sqlite_create(sql);
    }
}
/******************************************************************************/
// sqlite:///path/to/file, one host only, every capture and viewer opens the same file
LOCAL const ArkimeClusterDb_t *arkime_db_sqlite_cluster_init(const char *url)
{
    // The prefix starts every table name, which SQL doesn't let start with a digit
    for (const char *c = config.clusterPrefix; *c; c++) {
        if ((!g_ascii_isalnum(*c) && *c != '_') || (c == config.clusterPrefix && g_ascii_isdigit(*c)))
            CONFIGEXIT("dbPrefix '%s' can only have letters, digits and _, and can't start with a digit, with a SQLite dbUrl", config.clusterPrefix);
    }
    // The canonical scheme is lowercase, sqlite3:// works too like the viewer
    const char *path = strstr(url, "://") + 3;
    if (!*path)
        CONFIGEXIT("SQLite dbUrl %s needs a file, sqlite:///path/to/file", url);

    sqliteLayout = arkime_db_cluster_tables();
    int ntables = 0;
    while (sqliteLayout[ntables].name)
        ntables++;
    sqliteTables = g_new0(char *, ntables + 1);
    for (int i = 0; i < ntables; i++)
        sqliteTables[i] = g_strdup_printf("%s%s", config.clusterPrefix, sqliteLayout[i].name);

    // Make a new db private, sqlite gives the -wal and -shm files the mode of the db
    if (!config.dryRun) {
        const int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        if (fd >= 0)
            close(fd);
    }

    // A dry run only reads, so it doesn't make a db that isn't there
    if (sqlite3_open_v2(path, &sqliteDb, SQLITE_OPEN_READWRITE | (config.dryRun ? 0 : SQLITE_OPEN_CREATE) | SQLITE_OPEN_FULLMUTEX, NULL) != SQLITE_OK)
        LOGEXIT("ERROR - Couldn't open %s: %s%s", path, sqlite3_errmsg(sqliteDb), config.dryRun ? ", a dry run needs a db capture or the viewer made" : "");
    sqlite3_busy_timeout(sqliteDb, 10000);
    // Processes opening a new db together can deadlock switching it to WAL, sqlite says busy without waiting
    for (int i = 0; ; i++) {
        char *err = NULL;
        if (sqlite3_exec(sqliteDb, "PRAGMA journal_mode = WAL", NULL, NULL, &err) == SQLITE_OK)
            break;
        if (i >= 50)
            LOGEXIT("ERROR - Couldn't set %s to WAL: %s", path, err);
        sqlite3_free(err);
        g_usleep(20000 + g_random_int_range(0, 80000));
    }
    sqlite3_exec(sqliteDb, "PRAGMA synchronous = NORMAL", NULL, NULL, NULL);

    // A dry run only reads the shortcuts
    for (int i = 0; i < ntables && !config.dryRun; i++)
        arkime_db_sqlite_table_init(i);

    char sql[300];
    if (!config.dryRun) {
        // File numbers start at 101
        char fn[200];
        snprintf(fn, sizeof(fn), "fn-%s", config.nodeName);
        const char *params[1] = {fn};
        snprintf(sql, sizeof(sql), "INSERT INTO %s (id, json) VALUES (?, '{\"seq\":100}') ON CONFLICT(id) DO NOTHING", arkime_db_sqlite_table("sequence"));
        // Another process can hold the write lock past the busy timeout, an expiry or a VACUUM, so keep trying
        for (int i = 0; !arkime_db_sqlite_command("sequence", sql, 1, params); i++) {
            if (i >= SQLITE_MAX_RETRIES)
                LOGEXIT("ERROR - Couldn't create the %s sequence in SQLite", fn);
            LOG("ERROR - Couldn't create the %s sequence in SQLite, retrying", fn);
            sleep(1);
        }
    }

    if (!config.pcapReadOffline && !config.dryRun) {
        snprintf(sql, sizeof(sql), "SELECT version FROM %s WHERE id = ?", arkime_db_sqlite_table("stats"));
        const char *params[1] = {config.nodeName};
        sqlite3_stmt *stmt = arkime_db_sqlite_prepare("stats", sql, 1, params);
        if (!stmt)
            LOGEXIT("ERROR - Couldn't fetch the %s stats from SQLite", config.nodeName);
        if (sqlite3_step(stmt) == SQLITE_ROW)
            sqliteStatsVersion = sqlite3_column_int64(stmt, 0);
        sqlite3_finalize(stmt);
    }

    sqliteLookupCols = arkime_db_sqlite_has_column(arkime_db_sqlite_table("lookups"), "f_system") &&
                       arkime_db_sqlite_has_column(arkime_db_sqlite_table("lookups"), "f_name");

    sqliteQueue = g_async_queue_new();
    sqliteThread = g_thread_new("arkime-sqlite", &arkime_db_sqlite_thread, NULL);

    if (config.debug)
        LOG("Using SQLite dbUrl %s for stats, dstats, files, fields and sequence", path);
    return &sqliteClusterDb;
}

#else

/******************************************************************************/
LOCAL const ArkimeClusterDb_t *arkime_db_sqlite_cluster_init(const char *UNUSED(url))
{
    LOGEXIT("ERROR - dbUrl is SQLite, but capture was built without SQLite 3.35 or newer");
}
#endif
/******************************************************************************/
void arkime_db_sqlite_init()
{
    arkime_db_cluster_register("sqlite", arkime_db_sqlite_cluster_init);
    arkime_db_cluster_register("sqlite3", arkime_db_sqlite_cluster_init);
}
