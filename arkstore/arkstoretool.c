/* arkstoretool.c -- loads, merges, searches and inspects an arkstore dir
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkstore_int.h"
#include <sys/time.h>
#include <math.h>
#include <sys/resource.h>

LOCAL double now_s()
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return tv.tv_sec + tv.tv_usec / 1e6;
}
LOCAL long rss_mb()
{
    struct rusage ru;
    getrusage(RUSAGE_SELF, &ru);
#ifdef __APPLE__
    return ru.ru_maxrss / (1024 * 1024);
#else
    return ru.ru_maxrss / 1024;
#endif
}
LOCAL char *read_file(const char *path, size_t *len)
{
    gchar *data = NULL;
    gsize n = 0;
    GError *err = NULL;
    if (!g_file_get_contents(path, &data, &n, &err)) {
        fprintf(stderr, "%s: %s\n", path, err->message);
        exit(1);
    }
    *len = n;
    return data;
}
/******************************************************************************/
#define PIECE (4 << 20) // bytes of a file loaded at a time
LOCAL const char *last_nl(const char *p, size_t len)
{
    while (len--)
        if (p[len] == '\n') return p + len;
    return NULL;
}
// One piece of a load, whole lines: the bad ones are skipped and counted, the rest still loads
LOCAL int load_piece(ArkstoreDb *db, const char *path, GString *g, gsize len, const char *renFrom, const char *renTo,
                     uint64_t *docs, int *loadBad)
{
    char *err = NULL;
    GString *piece = g_string_new_len(g->str, len);
    if (renFrom) g_string_replace(piece, renFrom, renTo, 0);
    uint64_t before = arkstore_buffered(db);
    if (!arkstore_ingest(db, piece->str, piece->len, &err)) {
        fprintf(stderr, "%s: %s\n", path, err);
        arkstore_free(err);
        *loadBad = 1;
    }
    *docs += arkstore_buffered(db) - before;
    g_string_free(piece, TRUE);
    g_string_erase(g, 0, len);
    return 1;
}
// A file read a piece at a time and flushed every flushDocs, so one big file needs no more memory than many small
// ones. A file that won't open is said and skipped, what the others loaded is still flushed. 0 when a flush fails.
// Whether the line is a _bulk index or create action, {"index":{ with any spaces JSON allows, its doc on the next line
LOCAL int is_action_line(const char *p, const char *end)
{
#define SKIPWS while (p < end && (*p == ' ' || *p == '\t' || *p == '\r')) p++
    SKIPWS;
    if (p >= end || *p++ != '{') return 0;
    SKIPWS;
    size_t left = end - p;
    if (left >= 7 && memcmp(p, "\"index\"", 7) == 0) p += 7;
    else if (left >= 8 && memcmp(p, "\"create\"", 8) == 0) p += 8;
    else return 0;
    SKIPWS;
    if (p >= end || *p++ != ':') return 0;
    SKIPWS;
    return p < end && *p == '{';
#undef SKIPWS
}
LOCAL int load_file(ArkstoreDb *db, const char *path, const char *renFrom, const char *renTo, uint64_t flushDocs,
                    uint64_t *docs, int *loadBad)
{
    FILE *f = strcmp(path, "-") == 0 ? stdin : fopen(path, "r");
    if (!f) {
        fprintf(stderr, "%s: %s\n", path, strerror(errno));
        *loadBad = 1;
        return 1;
    }
    GString *g = g_string_sized_new(PIECE + (1 << 16));
    char buf[1 << 16];
    size_t n;
    int eof = 0;
    while (!eof) {
        n = fread(buf, 1, sizeof(buf), f);
        if (n) g_string_append_len(g, buf, n);
        eof = n < sizeof(buf);
        if (g->len < PIECE && !eof) continue;
        gsize end = g->len;
        if (!eof) {
            // up to the last whole line, and not one that is a _bulk action without its doc
            const char *nl = last_nl(g->str, g->len);
            if (!nl) continue;
            end = nl - g->str + 1;
            const char *prev = end >= 2 ? last_nl(g->str, end - 1) : NULL;
            const char *last = prev ? prev + 1 : g->str;
            if (is_action_line(last, g->str + end))
                end = last - g->str;
            if (!end) continue;
        }
        load_piece(db, path, g, end, renFrom, renTo, docs, loadBad);
        char *err = NULL;
        if (arkstore_buffered(db) >= flushDocs && !arkstore_flush(db, &err)) {
            fprintf(stderr, "flush: %s\n", err);
            arkstore_free(err);
            if (f != stdin) fclose(f);
            g_string_free(g, TRUE);
            return 0;
        }
    }
    if (ferror(f)) {
        fprintf(stderr, "%s: %s\n", path, strerror(errno));
        *loadBad = 1;
    }
    if (f != stdin) fclose(f);
    g_string_free(g, TRUE);
    return 1;
}
/******************************************************************************/
// Types from an Arkime fields index dump (ndjson of field docs, _bulk action lines skipped)
LOCAL void load_types(ArkstoreDb *db, const char *path)
{
    size_t len;
    char *data = read_file(path, &len);
    CBuf types = {0};
    cb_putc(&types, '{');
    int first = 1;
    char **lines = g_strsplit(data, "\n", -1);
    for (int i = 0; lines[i]; i++) {
        Arena a = {0};
        CJ *d = cj_parse(&a, lines[i], strlen(lines[i]), NULL);
        const char *type = cj_str(cj_get(d, "type"), NULL);
        const char *field = cj_str(cj_get(d, "fieldECS"), cj_str(cj_get(d, "dbField2"), NULL));
        if (type && field) {
            if (!first) cb_putc(&types, ',');
            first = 0;
            cb_str(&types, field, strlen(field));
            cb_putc(&types, ':');
            cb_str(&types, type, strlen(type));
        }
        arena_free(&a);
    }
    cb_putc(&types, '}');
    char *err = NULL;
    if (!arkstore_set_types(db, types.p, types.len, &err)) {
        fprintf(stderr, "types: %s\n", err);
        exit(1);
    }
    g_strfreev(lines);
    free(types.p);
    g_free(data);
}
/******************************************************************************/
LOCAL void usage()
{
    fprintf(stderr,
            "arkstoretool <dir> load [--types fields.ndjson] [--flush docs] [--merge maxRows] [--rename from:to] files...\n"
            "arkstoretool <dir> merge [maxRows] [index]\n"
            "arkstoretool <dir> indices\n"
            "arkstoretool <dir> verify\n"
            "arkstoretool <dir> export [--rename from:to] [--tokens] [index...]\n"
            "arkstoretool <dir> search <json|@file> [repeat]\n"
            "arkstoretool <dir> update <json|@file>\n"
            "arkstoretool <dir> delete <index>\n"
            "arkstoretool <dir> expire <days> [--dry-run]\n"
            "arkstoretool <dir> info <index>\n");
    exit(1);
}
/******************************************************************************/
LOCAL char *arg_json(const char *a, size_t *len)
{
    if (a[0] == '@') return read_file(a + 1, len);
    *len = strlen(a);
    return g_strdup(a);
}
/******************************************************************************/
LOCAL void cmd_info(ArkstoreDb *db, const char *index)
{
    char *err = NULL;
    Index *ix = db_index(db, index, 0, &err);
    if (!ix) {
        fprintf(stderr, "%s\n", err);
        exit(1);
    }
    Ov *ov = NULL;
    GPtrArray *segs = index_snapshot(db, ix, &ov, &err);
    if (!segs) {
        fprintf(stderr, "%s\n", err);
        exit(1);
    }
    // bytes per column name over all segments
    GHashTable *bytes = g_hash_table_new_full(ark_str_hash, g_str_equal, g_free, g_free);
    uint64_t rows = 0, total = 0;
    for (guint i = 0; i < segs->len; i++) {
        Seg *s = g_ptr_array_index(segs, i);
        rows += s->rows;
        total += s->mapLen;
        for (int c = 0; c < s->ncols; c++) {
            Col *col = &s->cols[c];
            uint64_t *b = g_hash_table_lookup(bytes, col->name);
            if (!b) {
                b = g_new0(uint64_t, 4);
                g_hash_table_insert(bytes, g_strdup(col->name), b);
            }
            b[0] += col->dLen;
            b[1] += col->cLen + col->vLen;
            b[2] += col->ndict;
            b[3] = col->type;
        }
        printf("segment %s rows %u bytes %zu cols %d\n", s->name, s->rows, s->mapLen, s->ncols);
    }
    printf("rows %llu bytes %llu (%.1f B/doc)\n", (unsigned long long)rows, (unsigned long long)total, rows ? (double)total / rows : 0);
    GList *keys = g_hash_table_get_keys(bytes);
    // largest first
    GPtrArray *arr = g_ptr_array_new();
    for (GList *l = keys; l; l = l->next) g_ptr_array_add(arr, l->data);
    for (guint i = 0; i < arr->len; i++)
        for (guint j = i + 1; j < arr->len; j++) {
            uint64_t *a = g_hash_table_lookup(bytes, g_ptr_array_index(arr, i));
            uint64_t *b = g_hash_table_lookup(bytes, g_ptr_array_index(arr, j));
            if (b[0] + b[1] > a[0] + a[1]) {
                gpointer t = arr->pdata[i];
                arr->pdata[i] = arr->pdata[j];
                arr->pdata[j] = t;
            }
        }
    for (guint i = 0; i < arr->len && i < 40; i++) {
        uint64_t *b = g_hash_table_lookup(bytes, g_ptr_array_index(arr, i));
        printf("  %-40s type %llu dict %10llu codes %10llu  ndict %llu  %.1f B/doc\n", (char *)g_ptr_array_index(arr, i),
               (unsigned long long)b[3], (unsigned long long)b[0], (unsigned long long)b[1], (unsigned long long)b[2], rows ? (double)(b[0] + b[1]) / rows : 0);
    }
    g_ptr_array_free(arr, TRUE);
    g_list_free(keys);
    g_hash_table_destroy(bytes);
    snapshot_free(segs, ov);
    index_unref(ix);
}
/******************************************************************************/
int main(int argc, char **argv)
{
    if (argc < 3) usage();
    const char *dir = argv[1], *cmd = argv[2];
    char *err = NULL;
    // only the commands that write open it read-write, so a mistyped dir isn't made by a look
    int writes = !strcmp(cmd, "load") || !strcmp(cmd, "merge") || !strcmp(cmd, "update") || !strcmp(cmd, "delete") ||
                 (!strcmp(cmd, "expire") && !(argc > 4 && !strcmp(argv[4], "--dry-run")));
    // only load makes a store, the others on a mistyped dir would make one and say they did nothing
    struct stat dst;
    if (writes && strcmp(cmd, "load") != 0 && stat(dir, &dst) != 0) {
        fprintf(stderr, "%s: %s\n", dir, strerror(errno));
        return 1;
    }
    ArkstoreDb *db = arkstore_open(dir, !writes, &err);
    if (!db) {
        fprintf(stderr, "%s\n", err);
        return 1;
    }

    // ARKSTORE_NOCACHE=1 times every repeat of a search, not the cached answer
    if (getenv("ARKSTORE_NOCACHE")) arkstore_search_cache(0);
    // ARKSTORE_NOFILTER=1 also evaluates every filter each time
    if (getenv("ARKSTORE_NOFILTER")) arkstore_filter_cache(0);
    // ARKSTORE_NOSEGCACHE=1 also works out every segment's part of an aggregation each time
    if (getenv("ARKSTORE_NOSEGCACHE")) arkstore_segment_cache(0);
    // ARKSTORE_COLMB=n the decompressed column budget in MB, half of the viewer's arkstoreCacheMB
    if (getenv("ARKSTORE_COLMB")) arkstore_column_cache((size_t)atol(getenv("ARKSTORE_COLMB")) << 20);
    if (strcmp(cmd, "load") == 0) {
        uint64_t flushDocs = 200000, mergeRows = 0;
        char *renFrom = NULL, *renTo = NULL;
        int i = 3;
        for (; i < argc && strncmp(argv[i], "--", 2) == 0; i += 2) {
            if (i + 1 >= argc) usage();
            if (strcmp(argv[i], "--types") == 0) load_types(db, argv[i + 1]);
            else if (strcmp(argv[i], "--flush") == 0) flushDocs = strtoull(argv[i + 1], NULL, 10);
            else if (strcmp(argv[i], "--merge") == 0) mergeRows = strtoull(argv[i + 1], NULL, 10);
            else if (strcmp(argv[i], "--rename") == 0 && strchr(argv[i + 1], ':')) {
                // index name prefix from:to, so one ndjson dump loads under another prefix
                char *c = strchr(argv[i + 1], ':');
                renFrom = g_strdup_printf("\"_index\":\"%.*s", (int)(c - argv[i + 1]), argv[i + 1]);
                renTo = g_strdup_printf("\"_index\":\"%s", c + 1);
            } else usage();
        }
        double t0 = now_s();
        uint64_t docs = 0;
        int loadBad = 0;
        for (; i < argc; i++) {
            if (!load_file(db, argv[i], renFrom, renTo, flushDocs, &docs, &loadBad))
                return 1;
        }
        if (!arkstore_flush(db, &err)) {
            fprintf(stderr, "flush: %s\n", err);
            return 1;
        }
        double t1 = now_s();
        if (mergeRows && !arkstore_merge(db, NULL, mergeRows, 0, &err)) {
            fprintf(stderr, "merge: %s\n", err);
            return 1;
        }
        double t2 = now_s();
        printf("{\"docs\":%llu,\"skipped\":%llu,\"load_s\":%.1f,\"merge_s\":%.1f,\"rate\":%.0f,\"rate_with_merge\":%.0f,\"maxrss_mb\":%ld}\n",
               (unsigned long long)docs, (unsigned long long)arkstore_dropped(db), t1 - t0, t2 - t1, docs / (t1 - t0), docs / (t2 - t0), rss_mb());
        if (loadBad) return 1;
    } else if (strcmp(cmd, "merge") == 0) {
        // merge [maxRows] [index]: an index name where maxRows goes is the index, maxRows left at its default
        uint64_t maxRows = 1000000;
        const char *index = argc > 4 ? argv[4] : NULL;
        if (argc > 3) {
            char *mend = NULL;
            unsigned long long m = strtoull(argv[3], &mend, 10);
            if (*mend == 0 && mend != argv[3] && m > 0) maxRows = m;
            else if (argc == 4) index = argv[3];
            else usage();
        }
        double t0 = now_s();
        if (!arkstore_merge(db, index, maxRows, 0, &err)) {
            fprintf(stderr, "merge: %s\n", err);
            return 1;
        }
        printf("merged in %.1fs, maxrss %ld MB\n", now_s() - t0, rss_mb());
    } else if (strcmp(cmd, "verify") == 0) {
        int bad = arkstore_verify(db, stdout);
        arkstore_close(db);
        return bad ? 2 : 0;
    } else if (strcmp(cmd, "export") == 0) {
        // bulk ndjson on stdout for OpenSearch/Elasticsearch, every index or the ones named, --rename from:to its prefix
        // --tokens keeps the *Tokens fields, for another arkstore: OpenSearch/Elasticsearch make them from copy_to
        const char *from = NULL, *to = NULL;
        int i = 3, tokens = 0;
        char *ren = NULL;
        for (; i < argc && strncmp(argv[i], "--", 2) == 0; i++) {
            if (strcmp(argv[i], "--tokens") == 0) {
                tokens = 1;
            } else if (strcmp(argv[i], "--rename") == 0 && i + 1 < argc && strchr(argv[i + 1], ':')) {
                ren = g_strdup(argv[++i]);
                char *c = strchr(ren, ':');
                *c = 0;
                from = ren;
                to = c + 1;
            } else usage();
        }
        // a segment's columns go once it's written, a day's index doesn't stay in memory
        if (!getenv("ARKSTORE_COLMB")) arkstore_column_cache((size_t)512 << 20);
        GPtrArray *names = g_ptr_array_new_with_free_func(g_free);
        if (i < argc) {
            for (; i < argc; i++) g_ptr_array_add(names, g_strdup(argv[i]));
        } else {
            size_t len;
            char *out = arkstore_indices(db, &len);
            Arena a = {0};
            CJ *j = cj_parse(&a, out, len, NULL);
            for (const CJ *x = cj_get(j, "indices") ? cj_get(j, "indices")->child : NULL; x; x = x->next) {
                const char *n = cj_str(cj_get(x, "index"), NULL);
                if (n) g_ptr_array_add(names, g_strdup(n));
            }
            arena_free(&a);
            free(out);
        }
        int64_t total = 0;
        for (guint k = 0; k < names->len; k++) {
            const char *n = g_ptr_array_index(names, k);
            char *esIndex = from && g_str_has_prefix(n, from) ? g_strconcat(to, n + strlen(from), NULL) : g_strdup(n);
            int64_t docs = arkstore_export(db, n, esIndex, tokens, stdout, &err);
            g_free(esIndex);
            if (docs < 0) {
                fprintf(stderr, "%s\n", err);
                return 1;
            }
            fprintf(stderr, "%s %lld\n", n, (long long)docs);
            total += docs;
        }
        // a pipe closed or a disk full while writing is a short export, not a done one
        if (fflush(stdout) != 0 || ferror(stdout)) {
            fprintf(stderr, "export: writing: %s\n", strerror(errno));
            return 1;
        }
        fprintf(stderr, "exported %lld docs from %u indices\n", (long long)total, names->len);
        g_ptr_array_free(names, TRUE);
        g_free(ren);
    } else if (strcmp(cmd, "indices") == 0) {
        size_t len;
        char *out = arkstore_indices(db, &len);
        printf("%s\n", out);
        // an index listed with an error is one that couldn't be read
        int failed = strstr(out, "\"error\":") != NULL;
        free(out);
        if (failed) {
            arkstore_close(db);
            return 1;
        }
    } else if (strcmp(cmd, "search") == 0 && argc > 3) {
        size_t len, outLen = 0;
        char *req = arg_json(argv[3], &len);
        int repeat = argc > 4 ? atoi(argv[4]) : 1;
        char *out = NULL;
        for (int r = 0; r < repeat; r++) {
            double t0 = now_s();
            free(out);
            out = arkstore_search(db, req, len, &outLen, NULL);
            fprintf(stderr, "search %d: %.1f ms\n", r, (now_s() - t0) * 1000);
        }
        printf("%s\n", out);
        fprintf(stderr, "maxrss %ld MB, columns held %zu MB\n", rss_mb(), arkstore_col_bytes() >> 20);
        // an answer that is an error is a failed command, for scripts
        if (out && strncmp(out, "{\"error\":", 9) == 0) {
            free(out);
            return 1;
        }
        if (getenv("ARKSTORE_COLREPORT")) arkstore_col_report(db, stderr, atoi(getenv("ARKSTORE_COLREPORT")) ?: 15);
        free(out);
        g_free(req);
    } else if (strcmp(cmd, "update") == 0 && argc > 3) {
        size_t len, outLen;
        char *req = arg_json(argv[3], &len);
        char *out = arkstore_update(db, req, len, &outLen);
        printf("%s\n", out);
        int failed = out && strncmp(out, "{\"error\":", 9) == 0;
        free(out);
        if (failed) return 1;
        g_free(req);
    } else if (strcmp(cmd, "delete") == 0 && argc > 3) {
        if (!arkstore_delete_index(db, argv[3], &err)) {
            fprintf(stderr, "%s\n", err);
            return 1;
        }
    } else if (strcmp(cmd, "expire") == 0 && argc > 3) {
        // the sessions indices whose newest session is older than days, the retention db.pl expire gives ES
        char *end;
        double days = strtod(argv[3], &end);
        // !(days > 0) so nan is refused too, it would delete everything
        if (*end || !(days > 0) || !isfinite(days)) usage();
        int dry = argc > 4 && strcmp(argv[4], "--dry-run") == 0;
        struct timeval tv;
        gettimeofday(&tv, NULL);
        int64_t before = (int64_t)tv.tv_sec * 1000 - (int64_t)(days * 86400000.0);
        size_t len;
        char *out = arkstore_indices(db, &len);
        Arena a = {0};
        CJ *j = cj_parse(&a, out, len, NULL);
        int n = 0;
        for (const CJ *x = cj_get(j, "indices") ? cj_get(j, "indices")->child : NULL; x; x = x->next) {
            const char *name = cj_str(cj_get(x, "index"), NULL);
            int64_t maxLast = cj_int(cj_get(x, "maxLastPacket"), 0);
            // an index with no segments yet is one being written
            if (!name || !strstr(name, "sessions3-") || cj_int(cj_get(x, "segments"), 0) == 0 || maxLast >= before) continue;
            printf("%s %s, newest session %lld\n", dry ? "would delete" : "deleting", name, (long long)maxLast);
            if (!dry && !arkstore_delete_index(db, name, &err)) {
                fprintf(stderr, "%s\n", err);
                arkstore_free(err);
                err = NULL;
                continue;
            }
            n++;
        }
        arena_free(&a);
        free(out);
        printf("%s %d indices\n", dry ? "would delete" : "deleted", n);
    } else if (strcmp(cmd, "info") == 0 && argc > 3) {
        cmd_info(db, argv[3]);
    } else {
        usage();
    }
    arkstore_close(db);
    return 0;
}
