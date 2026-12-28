/******************************************************************************/
/* db.pg.c -- Postgres dbUrl writer for capture's stats, dstats, files,
 *            fields and sequence, sessions still go to ES or ClickHouse
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"
#include "arkimeconfig.h"
#include <inttypes.h>

extern ArkimeConfig_t config;

#ifdef HAVE_LIBPQ
#include <libpq-fe.h>

#define PG_MAX_DROPPABLE   500
// A files or fields write tries this many times, a second plus a reconnect apart, before it is lost
#define PG_MAX_RETRIES     30

enum {
    PG_OP_PUT,
    PG_OP_UPDATE,
    PG_OP_DELETE,
    PG_OP_SEQUENCE,
    PG_OP_EACH,
    PG_OP_SHORTCUTS,
    PG_OP_EXIT
};

typedef struct {
    const char          *table;
    char                *id;
    char                *json;
    ArkimeSeqNum_cb      func;
    ArkimeDbRow_cb       rowFunc;
    ArkimeDbShortcut_cb  shortcutFunc;
    ArkimeDbEachDone_cb  doneFunc;
    gpointer             uw;
    PGresult            *res;
    uint64_t             version;
    int                  type;
    int                  priority;
    int                  tries;
    uint32_t             seq;
} ArkimeDbPgOp_t;

LOCAL PGconn       *pgConn;
LOCAL ARKIME_LOCK_DEFINE(pgConn);
LOCAL GAsyncQueue  *pgQueue;
LOCAL GThread      *pgThread;
LOCAL int           pgOutstanding;
LOCAL uint64_t      pgDropped;
LOCAL uint64_t      pgLost;
LOCAL volatile int  pgExiting;

// arkime_db_cluster_tables, each prefixed like the ES indices
LOCAL const ArkimeDbTable_t *pgLayout;
LOCAL char        **pgTables;
// Per typed table: the upsert and the versioned upsert
LOCAL char       *(*pgTypedSql)[2];
// Live captures version the stats doc so an out of order one is skipped
LOCAL uint64_t      pgStatsVersion;

/******************************************************************************/
LOCAL int arkime_db_pg_table_num(const char *name)
{
    for (int i = 0; pgLayout[i].name; i++) {
        if (strcmp(name, pgLayout[i].name) == 0)
            return i;
    }
    LOGEXIT("ERROR - Unknown Postgres table %s", name);
}
/******************************************************************************/
// each can be asked for a table Postgres doesn't keep, like the shortcuts
LOCAL gboolean arkime_db_pg_has_table(const char *name)
{
    for (int i = 0; pgLayout[i].name; i++) {
        if (strcmp(name, pgLayout[i].name) == 0)
            return TRUE;
    }
    return FALSE;
}
/******************************************************************************/
LOCAL const char *arkime_db_pg_table(const char *name)
{
    return pgTables[arkime_db_pg_table_num(name)];
}
/******************************************************************************/
LOCAL int arkime_db_pg_typed(const char *name)
{
    const int n = arkime_db_pg_table_num(name);
    return pgLayout[n].typed ? n : -1;
}
/******************************************************************************/
// The column a typed table gives each ES type, PG_TYPES in common/arkimeDb.pg.js
LOCAL const char *arkime_db_pg_type(const char *type)
{
    if (strcmp(type, "short") == 0 || strcmp(type, "byte") == 0)
        return "smallint";
    if (strcmp(type, "integer") == 0)
        return "integer";
    if (strcmp(type, "long") == 0 || strcmp(type, "date") == 0)
        return "bigint";
    if (strcmp(type, "float") == 0)
        return "real";
    if (strcmp(type, "double") == 0)
        return "double precision";
    if (strcmp(type, "boolean") == 0)
        return "boolean";
    return "text";
}
/******************************************************************************/
LOCAL void arkime_db_pg_log_error(const char *what, const PGresult *res)
{
    static time_t lastLog;
    const time_t now = time(NULL);
    if (now - lastLog < 10 && !config.debug)
        return;
    lastLog = now;
    LOG("ERROR - Postgres %s: %s", what, res ? PQresultErrorMessage(res) : PQerrorMessage(pgConn));
}
/******************************************************************************/
// Caller holds the pgConn lock. Reconnects once if the connection dropped, a
// statement error isn't retried. Returns NULL on failure.
LOCAL PGresult *arkime_db_pg_exec(const char *what, const char *sql, int nParams, const char *const *params, ExecStatusType want)
{
    for (int tries = 0; tries < 2; tries++) {
        if (PQstatus(pgConn) != CONNECTION_OK)
            PQreset(pgConn);

        PGresult *res = PQexecParams(pgConn, sql, nParams, NULL, params, NULL, NULL, 0);
        if (PQresultStatus(res) == want)
            return res;

        if (PQstatus(pgConn) == CONNECTION_OK) {
            arkime_db_pg_log_error(what, res);
            PQclear(res);
            return NULL;
        }
        PQclear(res);
    }
    arkime_db_pg_log_error(what, NULL);
    return NULL;
}
/******************************************************************************/
LOCAL gboolean arkime_db_pg_command(const char *what, const char *sql, int nParams, const char *const *params)
{
    PGresult *res = arkime_db_pg_exec(what, sql, nParams, params, PGRES_COMMAND_OK);
    if (!res)
        return FALSE;
    PQclear(res);
    return TRUE;
}
/******************************************************************************/
// Caller holds the pgConn lock. Returns the new value or 0 on failure.
LOCAL uint32_t arkime_db_pg_next_sequence(const char *name)
{
    const char *params[1] = {name};
    const char *t = arkime_db_pg_table("sequence");
    char sql[400];
    snprintf(sql, sizeof(sql), "INSERT INTO %s (id, doc) VALUES ($1, '{\"seq\":1}') "
                               "ON CONFLICT (id) DO UPDATE SET doc = jsonb_set(%s.doc, '{seq}', to_jsonb(COALESCE((%s.doc->>'seq')::bigint, 0) + 1)) "
                               "RETURNING (doc->>'seq')::bigint", t, t, t);
    PGresult *res = arkime_db_pg_exec("sequence", sql, 1, params, PGRES_TUPLES_OK);
    if (!res)
        return 0;
    const uint32_t seq = atol(PQgetvalue(res, 0, 0));
    PQclear(res);
    return seq;
}
/******************************************************************************/
// Caller holds the pgConn lock. A version only replaces an older one, which keeps
// out of order stats out like ES external versioning.
LOCAL gboolean arkime_db_pg_do_put(const char *name, const char *id, const char *json, uint64_t version)
{
    const char *table = arkime_db_pg_table(name);
    const int typed = arkime_db_pg_typed(name);
    if (typed >= 0) {
        char vstr[30];
        snprintf(vstr, sizeof(vstr), "%" PRIu64, version);
        const char *params[3] = {id, json, vstr};
        return arkime_db_pg_command(table, pgTypedSql[typed][version ? 1 : 0], version ? 3 : 2, params);
    }

    char sql[300];
    if (version) {
        char vstr[30];
        snprintf(vstr, sizeof(vstr), "%" PRIu64, version);
        const char *params[3] = {id, json, vstr};
        snprintf(sql, sizeof(sql), "INSERT INTO %s (id, doc, version) VALUES ($1, $2::jsonb, $3) "
                                   "ON CONFLICT (id) DO UPDATE SET doc = excluded.doc, version = excluded.version WHERE %s.version < excluded.version", table, table);
        return arkime_db_pg_command(table, sql, 3, params);
    }

    const char *params[2] = {id, json};
    snprintf(sql, sizeof(sql), "INSERT INTO %s (id, doc) VALUES ($1, $2::jsonb) "
                               "ON CONFLICT (id) DO UPDATE SET doc = excluded.doc, version = %s.version + 1", table, table);
    return arkime_db_pg_command(table, sql, 2, params);
}
/******************************************************************************/
LOCAL void arkime_db_pg_op_free(ArkimeDbPgOp_t *op)
{
    g_free(op->id);
    g_free(op->json);
    ARKIME_TYPE_FREE(ArkimeDbPgOp_t, op);
}
/******************************************************************************/
// The system shortcuts with the names in a json array, caller holds the pgConn lock
LOCAL PGresult *arkime_db_pg_shortcuts_exec(const char *names, gboolean full)
{
    char sql[400];
    const char *params[1] = {names};
    snprintf(sql, sizeof(sql), "SELECT id, %s FROM %s WHERE f_system = 'true'::jsonb AND $1::jsonb @> f_name",
             full ? "doc::text" : "jsonb_build_object('name', doc->'name', 'updateTime', doc->'updateTime', 'system', doc->'system')::text",
             arkime_db_pg_table("lookups"));
    return arkime_db_pg_exec("lookups", sql, 1, params, PGRES_TUPLES_OK);
}
/******************************************************************************/
LOCAL char *arkime_db_pg_names_json(char **names)
{
    int size = 10;
    for (int i = 0; names[i]; i++)
        size += strlen(names[i]) * 6 + 3;
    char *buf = g_malloc(size);
    BSB   bsb;
    BSB_INIT(bsb, buf, size);
    BSB_EXPORT_u08(bsb, '[');
    for (int i = 0; names[i]; i++) {
        if (i)
            BSB_EXPORT_u08(bsb, ',');
        arkime_db_js0n_str(&bsb, (uint8_t *)names[i], TRUE);
    }
    BSB_EXPORT_u08(bsb, ']');
    BSB_EXPORT_u08(bsb, 0);
    return buf;
}
/******************************************************************************/
// Main thread, pgOutstanding only drops once the callbacks ran so exit waits for them
LOCAL gboolean arkime_db_pg_answer(gpointer data)
{
    ArkimeDbPgOp_t *op = data;
    PGresult *res = op->res;

    if (op->type == PG_OP_SEQUENCE) {
        if (op->seq)
            op->func(op->seq, op->uw);
    } else {
        if (res) {
            for (int i = 0; i < PQntuples(res); i++) {
                if (op->type == PG_OP_EACH)
                    op->rowFunc((uint8_t *)PQgetvalue(res, i, 0), PQgetlength(res, i, 0), (uint8_t *)PQgetvalue(res, i, 1), PQgetlength(res, i, 1));
                else
                    op->shortcutFunc((uint8_t *)PQgetvalue(res, i, 0), PQgetlength(res, i, 0), (uint8_t *)PQgetvalue(res, i, 1), PQgetlength(res, i, 1), op->uw);
            }
            PQclear(res);
        }
        op->doneFunc(res != NULL, op->uw);
    }

    arkime_db_pg_op_free(op);
    ARKIME_THREAD_DECR(pgOutstanding);
    return G_SOURCE_REMOVE;
}
/******************************************************************************/
LOCAL void *arkime_db_pg_thread(void *UNUSED(threadp))
{
    while (1) {
        ArkimeDbPgOp_t *op = g_async_queue_pop(pgQueue);
        if (op->type == PG_OP_EXIT) {
            arkime_db_pg_op_free(op);
            break;
        }

        char      sql[300];
        uint32_t  seq = 0;
        PGresult *res = NULL;
        gboolean  ok;
        gboolean  down;

        // A files or fields write waits in place for Postgres to come back, so a file's create still
        // lands before its update. What queues up behind it is droppable, or waits too.
        while (1) {
            ARKIME_LOCK(pgConn);
            switch (op->type) {
            case PG_OP_PUT:
                ok = arkime_db_pg_do_put(op->table, op->id, op->json, op->version);
                break;
            case PG_OP_UPDATE: {
                const char *params[2] = {op->id, op->json};
                snprintf(sql, sizeof(sql), "UPDATE %s SET doc = doc || $2::jsonb, version = version + 1 WHERE id = $1", arkime_db_pg_table(op->table));
                ok = arkime_db_pg_command(op->table, sql, 2, params);
                break;
            }
            case PG_OP_DELETE: {
                const char *params[1] = {op->id};
                snprintf(sql, sizeof(sql), "DELETE FROM %s WHERE id = $1", arkime_db_pg_table(op->table));
                ok = arkime_db_pg_command(op->table, sql, 1, params);
                break;
            }
            case PG_OP_EACH:
                snprintf(sql, sizeof(sql), "SELECT id, doc::text FROM %s", arkime_db_pg_table(op->table));
                res = arkime_db_pg_exec(op->table, sql, 0, NULL, PGRES_TUPLES_OK);
                ok = res != NULL;
                break;
            case PG_OP_SHORTCUTS:
                res = arkime_db_pg_shortcuts_exec(op->json, op->version);
                ok = res != NULL;
                break;
            default:
                seq = arkime_db_pg_next_sequence(op->id);
                ok = seq != 0;
                break;
            }
            // A statement error isn't retried, only a connection that is down
            down = !ok && PQstatus(pgConn) != CONNECTION_OK;
            ARKIME_UNLOCK(pgConn);

            if (!down || op->type == PG_OP_SEQUENCE || op->type == PG_OP_EACH || op->type == PG_OP_SHORTCUTS || op->priority == ARKIME_HTTP_PRIORITY_DROPPABLE || pgExiting)
                break;
            if (++op->tries >= PG_MAX_RETRIES) {
                pgLost++;
                LOG("ERROR - Postgres %s write of %s lost after %d tries", op->table, op->id, op->tries);
                break;
            }
            sleep(1);
        }

        // Callbacks run on the main thread, same as ES answers
        if ((op->type == PG_OP_SEQUENCE && op->func) || op->type == PG_OP_EACH || op->type == PG_OP_SHORTCUTS) {
            op->res = res;
            op->seq = seq;
            g_idle_add_full(G_PRIORITY_DEFAULT, arkime_db_pg_answer, op, NULL);
            continue;
        }

        arkime_db_pg_op_free(op);
        ARKIME_THREAD_DECR(pgOutstanding);
    }
    return NULL;
}
/******************************************************************************/
LOCAL void arkime_db_pg_push(int type, const char *table, const char *id, const char *json, int len, uint64_t version, int priority)
{
    if (priority == ARKIME_HTTP_PRIORITY_DROPPABLE && pgOutstanding > PG_MAX_DROPPABLE) {
        pgDropped++;
        return;
    }

    ArkimeDbPgOp_t *op = ARKIME_TYPE_ALLOC0(ArkimeDbPgOp_t);
    op->type = type;
    op->table = table;
    op->id = g_strdup(id);
    if (json)
        op->json = g_strndup(json, len);
    op->version = version;
    op->priority = priority;

    ARKIME_THREAD_INCR(pgOutstanding);
    g_async_queue_push(pgQueue, op);
}
/******************************************************************************/
LOCAL void arkime_db_pg_put_version(const char *table, const char *id, const char *json, int len, uint64_t version, gboolean sync, int priority)
{
    if (!sync) {
        arkime_db_pg_push(PG_OP_PUT, table, id, json, len, version, priority);
        return;
    }

    char *doc = g_strndup(json, len);
    ARKIME_LOCK(pgConn);
    arkime_db_pg_do_put(table, id, doc, version);
    ARKIME_UNLOCK(pgConn);
    g_free(doc);
}
/******************************************************************************/
LOCAL void arkime_db_pg_put(const char *table, const char *id, const char *json, int len, gboolean sync, int priority)
{
    arkime_db_pg_put_version(table, id, json, len, 0, sync, priority);
}
/******************************************************************************/
LOCAL void arkime_db_pg_put_stats(const char *json, int len, gboolean sync, int priority)
{
    arkime_db_pg_put_version("stats", config.nodeName, json, len, config.pcapReadOffline ? 0 : ++pgStatsVersion, sync, priority);
}
/******************************************************************************/
LOCAL void arkime_db_pg_update(const char *table, const char *id, const char *json, int len, int priority)
{
    arkime_db_pg_push(PG_OP_UPDATE, table, id, json, len, 0, priority);
}
/******************************************************************************/
LOCAL void arkime_db_pg_delete(const char *table, const char *id)
{
    arkime_db_pg_push(PG_OP_DELETE, table, id, NULL, 0, 0, ARKIME_HTTP_PRIORITY_BEST);
}
/******************************************************************************/
LOCAL void arkime_db_pg_sequence(const char *name, ArkimeSeqNum_cb func, gpointer uw)
{
    ArkimeDbPgOp_t *op = ARKIME_TYPE_ALLOC0(ArkimeDbPgOp_t);
    op->type = PG_OP_SEQUENCE;
    op->id = g_strdup(name);
    op->func = func;
    op->uw = uw;

    ARKIME_THREAD_INCR(pgOutstanding);
    g_async_queue_push(pgQueue, op);
}
/******************************************************************************/
LOCAL uint32_t arkime_db_pg_sequence_sync(const char *name)
{
    while (1) {
        ARKIME_LOCK(pgConn);
        const uint32_t seq = arkime_db_pg_next_sequence(name);
        ARKIME_UNLOCK(pgConn);
        if (seq)
            return seq;
        LOG("ERROR - Couldn't fetch sequence %s from Postgres, retrying", name);
        sleep(1);
    }
}
/******************************************************************************/
LOCAL gboolean arkime_db_pg_each(const char *table, ArkimeDbRow_cb func)
{
    if (!arkime_db_pg_has_table(table))
        return FALSE;

    char sql[100];
    snprintf(sql, sizeof(sql), "SELECT id, doc::text FROM %s", arkime_db_pg_table(table));

    ARKIME_LOCK(pgConn);
    PGresult *res = arkime_db_pg_exec(table, sql, 0, NULL, PGRES_TUPLES_OK);
    ARKIME_UNLOCK(pgConn);
    if (!res) {
        LOG("ERROR - Couldn't load %s from Postgres", table);
        return FALSE;
    }

    for (int i = 0; i < PQntuples(res); i++) {
        func((uint8_t *)PQgetvalue(res, i, 0), PQgetlength(res, i, 0), (uint8_t *)PQgetvalue(res, i, 1), PQgetlength(res, i, 1));
    }
    PQclear(res);
    return TRUE;
}
/******************************************************************************/
// Queried on the Postgres thread, answered on the main thread
LOCAL void arkime_db_pg_each_async(const char *table, ArkimeDbRow_cb func, ArkimeDbEachDone_cb done, gpointer uw)
{
    if (!arkime_db_pg_has_table(table)) {
        done(FALSE, uw);
        return;
    }

    ArkimeDbPgOp_t *op = ARKIME_TYPE_ALLOC0(ArkimeDbPgOp_t);
    op->type = PG_OP_EACH;
    op->table = pgLayout[arkime_db_pg_table_num(table)].name;
    op->rowFunc = func;
    op->doneFunc = done;
    op->uw = uw;

    ARKIME_THREAD_INCR(pgOutstanding);
    g_async_queue_push(pgQueue, op);
}
/******************************************************************************/
LOCAL gboolean arkime_db_pg_shortcuts(char **names, gboolean full, ArkimeDbShortcut_cb func, gpointer uw)
{
    char *json = arkime_db_pg_names_json(names);
    ARKIME_LOCK(pgConn);
    PGresult *res = arkime_db_pg_shortcuts_exec(json, full);
    ARKIME_UNLOCK(pgConn);
    g_free(json);
    if (!res) {
        LOG("ERROR - Couldn't load the ip shortcuts from Postgres");
        return FALSE;
    }

    for (int i = 0; i < PQntuples(res); i++) {
        func((uint8_t *)PQgetvalue(res, i, 0), PQgetlength(res, i, 0), (uint8_t *)PQgetvalue(res, i, 1), PQgetlength(res, i, 1), uw);
    }
    PQclear(res);
    return TRUE;
}
/******************************************************************************/
// Queried on the Postgres thread, answered on the main thread
LOCAL void arkime_db_pg_shortcuts_async(char **names, gboolean full, ArkimeDbShortcut_cb func, ArkimeDbEachDone_cb done, gpointer uw)
{
    ArkimeDbPgOp_t *op = ARKIME_TYPE_ALLOC0(ArkimeDbPgOp_t);
    op->type = PG_OP_SHORTCUTS;
    op->table = "lookups";
    op->json = arkime_db_pg_names_json(names);
    op->version = full;
    op->shortcutFunc = func;
    op->doneFunc = done;
    op->uw = uw;

    ARKIME_THREAD_INCR(pgOutstanding);
    g_async_queue_push(pgQueue, op);
}
/******************************************************************************/
LOCAL gboolean arkime_db_pg_file_exists(const char *node, const char *name, uint32_t *num)
{
    const char *params[2] = {node, name};
    char sql[200];
    snprintf(sql, sizeof(sql), "SELECT f_num FROM %s WHERE f_node = to_jsonb($1::text) AND f_name = to_jsonb($2::text) "
                               "ORDER BY f_num DESC LIMIT 1", arkime_db_pg_table("files"));

    ARKIME_LOCK(pgConn);
    PGresult *res = arkime_db_pg_exec("files", sql, 2, params, PGRES_TUPLES_OK);
    ARKIME_UNLOCK(pgConn);
    if (!res)
        return FALSE;

    const gboolean found = PQntuples(res) > 0 && !PQgetisnull(res, 0, 0);
    if (found && num)
        *num = atol(PQgetvalue(res, 0, 0));
    PQclear(res);
    return found;
}
/******************************************************************************/
LOCAL int arkime_db_pg_queue_length()
{
    return pgConn ? pgOutstanding : 0;
}
/******************************************************************************/
// Finishes everything queued before closing
LOCAL void arkime_db_pg_exit()
{
    if (!pgConn)
        return;

    // A write waiting for Postgres to come back stops waiting
    pgExiting = 1;
    ArkimeDbPgOp_t *op = ARKIME_TYPE_ALLOC0(ArkimeDbPgOp_t);
    op->type = PG_OP_EXIT;
    g_async_queue_push(pgQueue, op);
    g_thread_join(pgThread);
    g_async_queue_unref(pgQueue);

    if (pgDropped)
        LOG("Postgres dropped %" PRIu64 " droppable writes", pgDropped);
    if (pgLost)
        LOG("Postgres lost %" PRIu64 " writes while it was down", pgLost);

    PQfinish(pgConn);
    pgConn = NULL;
}
/******************************************************************************/
LOCAL const ArkimeClusterDb_t pgClusterDb = {
    .put           = arkime_db_pg_put,
    .put_stats     = arkime_db_pg_put_stats,
    .update        = arkime_db_pg_update,
    .del           = arkime_db_pg_delete,
    .sequence      = arkime_db_pg_sequence,
    .sequence_sync = arkime_db_pg_sequence_sync,
    .each          = arkime_db_pg_each,
    .each_async    = arkime_db_pg_each_async,
    .shortcuts     = arkime_db_pg_shortcuts,
    .shortcuts_async = arkime_db_pg_shortcuts_async,
    .file_exists   = arkime_db_pg_file_exists,
    .queue_length  = arkime_db_pg_queue_length,
    .exit          = arkime_db_pg_exit
};
/******************************************************************************/
// Several captures and viewers can race creating the tables, a duplicate means it exists now
LOCAL void arkime_db_pg_create(const char *sql)
{
    PGresult *res = PQexec(pgConn, sql);
    const char *state = PQresultErrorField(res, PG_DIAG_SQLSTATE);
    if (PQresultStatus(res) != PGRES_COMMAND_OK &&
        !(state && (strcmp(state, "23505") == 0 || strcmp(state, "42P07") == 0 || strcmp(state, "42710") == 0 || strcmp(state, "42701") == 0))) {
        LOGEXIT("ERROR - Couldn't create Postgres tables: %s", PQresultErrorMessage(res));
    }
    PQclear(res);
}
/******************************************************************************/
// Creates the typed table, adds the columns it is missing and builds its statements. An
// ALTER takes a lock even when the column exists, so only the missing ones are added.
LOCAL void arkime_db_pg_typed_init(int n)
{
    const char *t = pgTables[n];
    const ArkimeDbField_t *fields = pgLayout[n].fields;
    char sql[300];
    snprintf(sql, sizeof(sql), "CREATE TABLE IF NOT EXISTS %s (id TEXT PRIMARY KEY, version INTEGER NOT NULL DEFAULT 1)", t);
    arkime_db_pg_create(sql);

    const char *params[1] = {t};
    PGresult *res = PQexecParams(pgConn, "SELECT column_name FROM information_schema.columns WHERE table_schema = current_schema() AND table_name = $1",
                                 1, NULL, params, NULL, NULL, 0);
    if (PQresultStatus(res) != PGRES_TUPLES_OK)
        LOGEXIT("ERROR - Couldn't read the %s columns: %s", t, PQresultErrorMessage(res));

    GString *alter = g_string_new(NULL);
    for (int c = 0; fields[c].field; c++) {
        gboolean have = FALSE;
        for (int r = 0; r < PQntuples(res) && !have; r++) {
            have = strcmp(PQgetvalue(res, r, 0), fields[c].field) == 0;
        }
        if (!have)
            g_string_append_printf(alter, "%s ADD COLUMN IF NOT EXISTS \"%s\" %s", alter->len ? "," : "", fields[c].field, arkime_db_pg_type(fields[c].type));
    }
    PQclear(res);

    if (alter->len) {
        g_string_prepend(alter, "BEGIN; SET LOCAL lock_timeout = '10s'; ALTER TABLE ");
        g_string_insert(alter, strlen("BEGIN; SET LOCAL lock_timeout = '10s'; ALTER TABLE "), t);
        g_string_append(alter, "; COMMIT");
        arkime_db_pg_create(alter->str);
        if (PQtransactionStatus(pgConn) != PQTRANS_IDLE)
            PQclear(PQexec(pgConn, "ROLLBACK"));
    }
    g_string_free(alter, TRUE);

    for (int c = 0; fields[c].field; c++) {
        if (!fields[c].indexed)
            continue;
        snprintf(sql, sizeof(sql), "CREATE INDEX IF NOT EXISTS %s_f_%s ON %s (\"%s\")", t, fields[c].field, t, fields[c].field);
        arkime_db_pg_create(sql);
        if (fields[c].indexed == ARKIME_DB_INDEXED_SORT) {
            snprintf(sql, sizeof(sql), "CREATE INDEX IF NOT EXISTS %s_f_%s_desc ON %s (\"%s\" DESC NULLS LAST)", t, fields[c].field, t, fields[c].field);
            arkime_db_pg_create(sql);
        }
    }

    // Capture writes its own columns, ones a newer version added keep their value
    GString *cols = g_string_new(NULL);
    GString *vals = g_string_new(NULL);
    GString *sets = g_string_new(NULL);
    for (int c = 0; fields[c].field; c++) {
        const char *f = fields[c].field;
        g_string_append_printf(cols, ", \"%s\"", f);
        g_string_append_printf(vals, ", p.\"%s\"", f);
        g_string_append_printf(sets, "%s\"%s\" = excluded.\"%s\"", c ? ", " : "", f, f);
    }
    pgTypedSql[n][0] = g_strdup_printf("INSERT INTO %s (id%s) SELECT $1%s FROM jsonb_populate_record(NULL::%s, $2::jsonb) p "
                                       "ON CONFLICT (id) DO UPDATE SET %s, version = %s.version + 1",
                                       t, cols->str, vals->str, t, sets->str, t);
    pgTypedSql[n][1] = g_strdup_printf("INSERT INTO %s (id, version%s) SELECT $1, $3::integer%s FROM jsonb_populate_record(NULL::%s, $2::jsonb) p "
                                       "ON CONFLICT (id) DO UPDATE SET %s, version = excluded.version WHERE %s.version < excluded.version",
                                       t, cols->str, vals->str, t, sets->str, t);
    g_string_free(cols, TRUE);
    g_string_free(vals, TRUE);
    g_string_free(sets, TRUE);
}
/******************************************************************************/
LOCAL gboolean arkime_db_pg_loopback(const char *host)
{
    return host[0] == '/' || host[0] == '@' || arkime_is_loopback_host(host);
}
/******************************************************************************/
// hosts is a libpq host or hostaddr value, a comma separated list
LOCAL gboolean arkime_db_pg_remote(const char *hosts)
{
    if (!hosts || !hosts[0])
        return FALSE;

    gboolean remote = FALSE;
    gchar **list = g_strsplit(hosts, ",", 0);
    for (int i = 0; list[i]; i++) {
        if (list[i][0] && !arkime_db_pg_loopback(list[i]))
            remote = TRUE;
    }
    g_strfreev(list);
    return remote;
}
/******************************************************************************/
// The service's settings from the service file libpq would read, NULL when that can't be told
LOCAL GKeyFile *arkime_db_pg_service_file(const char *service)
{
    char *files[2];
    const char *env = getenv("PGSERVICEFILE");
    files[0] = env && env[0] ? g_strdup(env) : g_build_filename(g_get_home_dir(), ".pg_service.conf", NULL);
    env = getenv("PGSYSCONFDIR");
    files[1] = env && env[0] ? g_build_filename(env, "pg_service.conf", NULL) : NULL;

    GKeyFile *found = NULL;
    for (int i = 0; i < 2 && files[i] && !found; i++) {
        if (!g_file_test(files[i], G_FILE_TEST_EXISTS))
            continue;
        GKeyFile *kf = g_key_file_new();
        gboolean loaded = g_key_file_load_from_file(kf, files[i], G_KEY_FILE_NONE, NULL);
        if (loaded && g_key_file_has_group(kf, service)) {
            found = kf;
            continue;
        }
        g_key_file_free(kf);
        if (!loaded) // libpq may read it, so what the service names is unknown
            break;
    }
    g_free(files[0]);
    g_free(files[1]);
    return found;
}
/******************************************************************************/
LOCAL void arkime_db_pg_notice(void *UNUSED(arg), const char *message)
{
    if (config.debug)
        LOG("Postgres %.*s", (int)strcspn(message, "\n"), message);
}
/******************************************************************************/
/* Like the OpenSearch/Elasticsearch connection, a remote server's certificate is
 * verified with caTrustFile or the system CAs, and --insecure still requires TLS.
 * Settings in the url win, loopback and unix socket servers keep the libpq default.
 */
LOCAL PGconn *arkime_db_pg_connect(const char *url)
{
    char *err = NULL;
    PQconninfoOption *opts = PQconninfoParse(url, &err);
    if (!opts) {
        LOGEXIT("ERROR - Couldn't parse the Postgres dbUrl: %s", err ? err : "out of memory");
    }

    gboolean sslSet = FALSE;
    gboolean rootSet = FALSE;
    gboolean verify = FALSE;
    gboolean remote = FALSE;
    gboolean hasHost = FALSE;
    gboolean hasHostaddr = FALSE;
    char *service = NULL;
    for (PQconninfoOption *o = opts; o->keyword; o++) {
        if (!o->val || !o->val[0])
            continue;
        if (strcmp(o->keyword, "sslmode") == 0 || strcmp(o->keyword, "requiressl") == 0) {
            sslSet = TRUE;
            verify = strncmp(o->val, "verify-", 7) == 0;
        } else if (strcmp(o->keyword, "sslrootcert") == 0) {
            rootSet = TRUE;
        } else if (strcmp(o->keyword, "host") == 0) {
            hasHost = TRUE;
            remote |= arkime_db_pg_remote(o->val);
        } else if (strcmp(o->keyword, "hostaddr") == 0) {
            hasHostaddr = TRUE;
            remote |= arkime_db_pg_remote(o->val);
        } else if (strcmp(o->keyword, "service") == 0) {
            service = g_strdup(o->val);
        }
    }
    PQconninfoFree(opts);

    // PQconninfoParse leaves out what libpq fills in later, a service file's settings and then
    // PGHOST/PGHOSTADDR. A service file that can't be read could name any host, so it counts as remote.
    if (!service && getenv("PGSERVICE") && getenv("PGSERVICE")[0])
        service = g_strdup(getenv("PGSERVICE"));
    if (service) {
        GKeyFile *kf = arkime_db_pg_service_file(service);
        if (!kf) {
            remote = TRUE;
        } else {
            char *val;
            if (!sslSet && ((val = g_key_file_get_value(kf, service, "sslmode", NULL)) ||
                            (val = g_key_file_get_value(kf, service, "requiressl", NULL)))) {
                sslSet = TRUE;
                verify = strncmp(val, "verify-", 7) == 0;
                g_free(val);
            }
            if (g_key_file_has_key(kf, service, "sslrootcert", NULL))
                rootSet = TRUE;
            if (!hasHost && (val = g_key_file_get_value(kf, service, "host", NULL))) {
                hasHost = TRUE;
                remote |= arkime_db_pg_remote(val);
                g_free(val);
            }
            if (!hasHostaddr && (val = g_key_file_get_value(kf, service, "hostaddr", NULL))) {
                hasHostaddr = TRUE;
                remote |= arkime_db_pg_remote(val);
                g_free(val);
            }
            g_key_file_free(kf);
        }
        g_free(service);
    }
    if (!hasHost)
        remote |= arkime_db_pg_remote(getenv("PGHOST"));
    if (!hasHostaddr)
        remote |= arkime_db_pg_remote(getenv("PGHOSTADDR"));

    // Entries before dbname are overridden by the same setting in the url
    const char *keywords[5];
    const char *values[5];
    int n = 0;
    // Every op reconnects under the pgConn lock, so a server that drops packets can't hold capture for the OS's connect timeout
    keywords[n] = "connect_timeout";
    values[n++] = "10";
    if (remote && !sslSet) {
        keywords[n] = "sslmode";
        values[n++] = config.insecure ? "require" : "verify-full";
        verify = !config.insecure;
    }
    // libpq verifies require too when it has a root cert, so only give one when verifying
    if (remote && verify && !rootSet && config.caTrustFile) {
        keywords[n] = "sslrootcert";
        values[n++] = config.caTrustFile;
    } else if (remote && verify && !sslSet && !rootSet && PQlibVersion() >= 160000) {
        keywords[n] = "sslrootcert";
        values[n++] = "system";
    }
    keywords[n] = "dbname";
    values[n++] = url;
    keywords[n] = NULL;
    values[n] = NULL;

    return PQconnectdbParams(keywords, values, 1);
}
/******************************************************************************/
LOCAL const ArkimeClusterDb_t *arkime_db_pg_cluster_init(const char *url)
{
    for (const char *c = config.clusterPrefix; *c; c++) {
        if (!g_ascii_isalnum(*c) && *c != '_')
            CONFIGEXIT("dbPrefix '%s' can only have letters, digits and _ with a Postgres dbUrl", config.clusterPrefix);
    }
    pgLayout = arkime_db_cluster_tables();
    int ntables = 0;
    while (pgLayout[ntables].name)
        ntables++;
    pgTables = g_new0(char *, ntables + 1);
    pgTypedSql = g_malloc0(sizeof(*pgTypedSql) * ntables);
    for (int i = 0; i < ntables; i++) {
        pgTables[i] = g_strdup_printf("%s%s", config.clusterPrefix, pgLayout[i].name);
    }

    pgConn = arkime_db_pg_connect(url);
    if (PQstatus(pgConn) != CONNECTION_OK) {
        LOGEXIT("ERROR - Couldn't connect to the Postgres dbUrl: %s", PQerrorMessage(pgConn));
    }
    // Every start creates the tables IF NOT EXISTS, which libpq would print a NOTICE for
    PQsetNoticeProcessor(pgConn, arkime_db_pg_notice, NULL);

    char sql[512];
    // A dry run only reads the shortcuts
    for (int i = 0; i < ntables && !config.dryRun; i++) {
        if (pgLayout[i].typed) {
            arkime_db_pg_typed_init(i);
            continue;
        }

        const char *t = pgTables[i];
        snprintf(sql, sizeof(sql), "CREATE TABLE IF NOT EXISTS %s (id TEXT PRIMARY KEY, doc JSONB NOT NULL, version INTEGER NOT NULL DEFAULT 1)", t);
        arkime_db_pg_create(sql);

        for (const ArkimeDbField_t *field = pgLayout[i].fields; field->field; field++) {
            if (!field->indexed)
                continue;
            // Same names as the viewer, a dotted field is column f_a__b and path {a,b}
            char f[100], path[100];
            int  fl = 0;
            for (const char *c = field->field; *c && fl < (int)sizeof(f) - 3; c++) {
                if (*c == '.') {
                    f[fl++] = '_';
                    f[fl++] = '_';
                } else {
                    f[fl++] = *c;
                }
            }
            f[fl] = 0;
            g_strlcpy(path, field->field, sizeof(path));
            g_strdelimit(path, ".", ',');
            snprintf(sql, sizeof(sql), "ALTER TABLE %s ADD COLUMN IF NOT EXISTS f_%s JSONB GENERATED ALWAYS AS (NULLIF(doc #> '{%s}', 'null'::jsonb)) STORED", t, f, path);
            arkime_db_pg_create(sql);
            snprintf(sql, sizeof(sql), "CREATE INDEX IF NOT EXISTS %s_f_%s ON %s (f_%s)", t, f, t, f);
            arkime_db_pg_create(sql);
            if (field->indexed == ARKIME_DB_INDEXED_SORT) {
                snprintf(sql, sizeof(sql), "CREATE INDEX IF NOT EXISTS %s_f_%s_desc ON %s (f_%s DESC NULLS LAST)", t, f, t, f);
                arkime_db_pg_create(sql);
            }
        }
    }

    // File numbers start at 101
    char fn[200];
    snprintf(fn, sizeof(fn), "fn-%s", config.nodeName);
    const char *params[1] = {fn};
    snprintf(sql, sizeof(sql), "INSERT INTO %s (id, doc) VALUES ($1, '{\"seq\":100}') ON CONFLICT (id) DO NOTHING", arkime_db_pg_table("sequence"));
    if (!config.dryRun && !arkime_db_pg_command("sequence", sql, 1, params))
        LOGEXIT("ERROR - Couldn't create the %s sequence in Postgres", fn);

    if (!config.pcapReadOffline && !config.dryRun) {
        const char *sparams[1] = {config.nodeName};
        snprintf(sql, sizeof(sql), "SELECT version FROM %s WHERE id = $1", arkime_db_pg_table("stats"));
        PGresult *res = arkime_db_pg_exec("stats", sql, 1, sparams, PGRES_TUPLES_OK);
        if (!res)
            LOGEXIT("ERROR - Couldn't fetch the %s stats from Postgres", config.nodeName);
        if (PQntuples(res) > 0)
            pgStatsVersion = strtoull(PQgetvalue(res, 0, 0), NULL, 10);
        PQclear(res);
    }

    pgQueue = g_async_queue_new();
    pgThread = g_thread_new("arkime-pg", &arkime_db_pg_thread, NULL);

    if (config.debug)
        LOG("Using Postgres dbUrl for stats, dstats, files, fields and sequence");
    return &pgClusterDb;
}

#else

/******************************************************************************/
LOCAL const ArkimeClusterDb_t *arkime_db_pg_cluster_init(const char *UNUSED(url))
{
    LOGEXIT("ERROR - dbUrl is Postgres, but capture was built without libpq 13 or newer");
}
#endif
/******************************************************************************/
void arkime_db_pg_init()
{
    arkime_db_cluster_register("postgres", arkime_db_pg_cluster_init);
    arkime_db_cluster_register("postgresql", arkime_db_pg_cluster_init);
}

