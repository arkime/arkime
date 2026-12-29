/* arkstore_write.c -- flattens session docs into column builders and writes them as a segment
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkstore_int.h"
#include <math.h>
#include <errno.h>
#include <time.h>
#include <zstd.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

#define ZLEVEL 3

/******************************************************************************/
Buf *buf_new(const char *index)
{
    Buf *b = calloc(1, sizeof(Buf));
    b->index = strdup(index);
    b->cols = g_hash_table_new(ark_str_hash, g_str_equal);
    b->colList = g_ptr_array_new();
    return b;
}
/******************************************************************************/
void buf_free(Buf *b)
{
    for (guint i = 0; i < b->colList->len; i++) {
        ColB *cb = g_ptr_array_index(b->colList, i);
        g_array_free(cb->rows, TRUE);
        g_array_free(cb->cnts, TRUE);
        g_array_free(cb->vals, TRUE);
        if (cb->strs) g_hash_table_destroy(cb->strs);
        if (cb->strList) g_ptr_array_free(cb->strList, TRUE);
        if (cb->strLens) g_array_free(cb->strLens, TRUE);
        free(cb);
    }
    g_ptr_array_free(b->colList, TRUE);
    g_hash_table_destroy(b->cols);
    arena_free(&b->arena);
    free(b->index);
    free(b);
}
/******************************************************************************/
ColB *buf_col(Buf *b, const char *name)
{
    ColB *cb = g_hash_table_lookup(b->cols, name);
    if (cb) return cb;
    cb = calloc(1, sizeof(ColB));
    cb->name = arena_strndup(&b->arena, name, strlen(name));
    cb->rows = g_array_new(FALSE, FALSE, sizeof(uint32_t));
    cb->cnts = g_array_new(FALSE, FALSE, sizeof(uint32_t));
    cb->vals = g_array_new(FALSE, FALSE, sizeof(BVal));
    g_hash_table_insert(b->cols, cb->name, cb);
    g_ptr_array_add(b->colList, cb);
    return cb;
}
/******************************************************************************/
// Strings are hashed by (len, bytes), stored with a 4 byte length prefix in the arena
LOCAL guint lstr_hash(gconstpointer p)
{
    uint32_t len;
    memcpy(&len, p, 4);
    return (guint)ark_hash((const char *)p + 4, len);
}
LOCAL gboolean lstr_equal(gconstpointer a, gconstpointer b)
{
    uint32_t la, lb;
    memcpy(&la, a, 4);
    memcpy(&lb, b, 4);
    return la == lb && memcmp((const char *)a + 4, (const char *)b + 4, la) == 0;
}
/******************************************************************************/
// Whether the column already holds the string
int colb_has_str(ColB *cb, const char *s, uint32_t len)
{
    if (!cb->strs) return 0;
    char tmp[260];
    char *key = len + 4 <= sizeof(tmp) ? tmp : malloc(len + 4);
    memcpy(key, &len, 4);
    memcpy(key + 4, s, len);
    int has = g_hash_table_lookup(cb->strs, key) != NULL;
    if (key != tmp) free(key);
    return has;
}
uint32_t colb_str(Buf *b, ColB *cb, const char *s, uint32_t len)
{
    if (!cb->strs) {
        cb->strs = g_hash_table_new(lstr_hash, lstr_equal);
        cb->strList = g_ptr_array_new();
        cb->strLens = g_array_new(FALSE, FALSE, sizeof(uint32_t));
    }
    char tmp[260];
    char *key = len + 4 <= sizeof(tmp) ? tmp : malloc(len + 4);
    memcpy(key, &len, 4);
    memcpy(key + 4, s, len);
    gpointer v = g_hash_table_lookup(cb->strs, key);
    if (v) {
        if (key != tmp) free(key);
        return GPOINTER_TO_UINT(v) - 1;
    }
    char *stored = arena_alloc(&b->arena, len + 5);
    memcpy(stored, key, len + 4);
    stored[len + 4] = 0;
    if (key != tmp) free(key);
    uint32_t id = cb->strList->len;
    g_ptr_array_add(cb->strList, stored + 4);
    g_array_append_val(cb->strLens, len);
    g_hash_table_insert(cb->strs, stored, GUINT_TO_POINTER(id + 1));
    return id;
}
/******************************************************************************/
void colb_add(Buf *b, ColB *cb, uint32_t row, uint32_t cnt, const BVal *vals, uint32_t n)
{
    (void)b;
    // A second add for the same row makes it an array of all of them
    if (cb->rows->len && g_array_index(cb->rows, uint32_t, cb->rows->len - 1) == row) {
        uint32_t *last = &g_array_index(cb->cnts, uint32_t, cb->cnts->len - 1);
        uint32_t had = *last == CNT_SCALAR ? 1 : *last - 2;
        *last = CNT_ARRAY(had + n);
        cb->multi = 1;
    } else {
        g_array_append_val(cb->rows, row);
        g_array_append_val(cb->cnts, cnt);
        if (cnt != CNT_SCALAR)
            cb->multi = 1;
    }
    for (uint32_t i = 0; i < n; i++)
        cb->kinds |= vals[i].kind;
    if (n)
        g_array_append_vals(cb->vals, vals, n);
}
/******************************************************************************/
// False for a value of a field typed ip that isn't one: OpenSearch's ignore_malformed leaves it unindexed, here it's
// left out, else the one value would make the segment's whole column text and its cidr searches find nothing
int colb_ip_ok(Buf *b, ColB *cb, const char *s, uint32_t len)
{
    if (!cb->ipTyped) cb->ipTyped = arkstore_ip_typed(b->db, cb->name) ? 1 : 2;
    if (cb->ipTyped != 1) return 1;
    char tmp[64];
    uint8_t ip[16];
    if (len >= sizeof(tmp)) return 0;
    memcpy(tmp, s, len);
    tmp[len] = 0;
    return ip_parse(tmp, ip);
}
LOCAL int scalar_val(Buf *b, ColB *cb, const CJ *v, BVal *out)
{
    switch (v->type) {
    case CJ_STR:
        if (!colb_ip_ok(b, cb, v->s, v->len)) return 0;
        out->kind = K_STR;
        out->sid = colb_str(b, cb, v->s, v->len);
        return 1;
    case CJ_NUM:
        if (v->isInt) {
            out->kind = K_INT;
            out->i = v->i;
        } else {
            out->kind = K_DBL;
            out->d = v->d;
        }
        return 1;
    case CJ_TRUE:
    case CJ_FALSE:
        out->kind = K_BOOL;
        out->i = v->type == CJ_TRUE;
        return 1;
    }
    return 0;
}
/******************************************************************************/
LOCAL char *path_join(char *buf, size_t size, const char *prefix, const char *key, uint32_t keyLen)
{
    size_t pl = prefix ? strlen(prefix) : 0;
    // ES refuses an empty field name too. A NUL in a key would make the C string path another key's column
    // (_id, node, lastPacket ...), buf_col looks columns up by C string
    if (keyLen == 0 || pl + keyLen + 2 > size || memchr(key, 0, keyLen)) return NULL;
    if (pl) {
        memcpy(buf, prefix, pl);
        buf[pl++] = '.';
    }
    memcpy(buf + pl, key, keyLen);
    buf[pl + keyLen] = 0;
    return buf;
}
/******************************************************************************/
// The leaves under an array of objects, gathered per path for one row, so each path is one add
typedef struct {
    GHashTable *byPath;   // path -> GArray of BVal
    GPtrArray  *order;
} Leaves;

LOCAL void leaves_add(Buf *b, Leaves *lv, const char *path, const CJ *v)
{
    if (v->type == CJ_OBJ) {
        char tmp[1024];
        for (CJ *c = v->child; c; c = c->next) {
            if (!path_join(tmp, sizeof(tmp), path, c->key, c->keyLen)) continue;
            leaves_add(b, lv, tmp, c);
        }
        return;
    }
    if (v->type == CJ_ARR) {
        for (CJ *c = v->child; c; c = c->next)
            leaves_add(b, lv, path, c);
        return;
    }
    ColB *cb = buf_col(b, path);
    BVal bv;
    if (!scalar_val(b, cb, v, &bv)) return;
    GArray *a = g_hash_table_lookup(lv->byPath, cb->name);
    if (!a) {
        a = g_array_new(FALSE, FALSE, sizeof(BVal));
        g_hash_table_insert(lv->byPath, cb->name, a);
        g_ptr_array_add(lv->order, cb);
    }
    g_array_append_val(a, bv);
}
/******************************************************************************/
// What one doc may make, checked before any of it is written: every reader of a segment pays for its columns, and a
// row's values past MAX_ROW_VALUES can't be read back. OpenSearch's total_fields.limit is 10,000 too
#define DOC_MAX_COLUMNS  10000
#define DOC_MAX_ARRAY    65536
#define DOC_MAX_VALUES   262144
typedef struct {
    GHashTable *paths;    // the distinct paths, only made when the count says it's needed
    uint64_t    values;
    uint64_t    leaves;   // every column made, counted again for each time it appears: at least the distinct ones
    const char *err;
} DocCheck;

LOCAL void doc_check_path(DocCheck *dc, const char *path)
{
    dc->leaves++;
    if (!dc->paths || g_hash_table_contains(dc->paths, path)) return;
    if (g_hash_table_size(dc->paths) >= DOC_MAX_COLUMNS) {
        dc->err = "more than 10,000 fields";
        return;
    }
    g_hash_table_add(dc->paths, g_strdup(path));
}

LOCAL void doc_check_value(DocCheck *dc, const char *path, const CJ *v)
{
    if (dc->err) return;
    if (v->type == CJ_OBJ) {
        char tmp[1024];
        for (CJ *c = v->child; c; c = c->next)
            if (path_join(tmp, sizeof(tmp), path, c->key, c->keyLen)) doc_check_value(dc, tmp, c);
        return;
    }
    if (v->type == CJ_ARR) {
        if (v->len > DOC_MAX_ARRAY) {
            dc->err = "an array longer than 65,536";
            return;
        }
        // an array holding objects or arrays is one more column, its JSON, besides its leaves
        for (CJ *c = v->child; c; c = c->next)
            if (c->type == CJ_OBJ || c->type == CJ_ARR) {
                doc_check_path(dc, path);
                break;
            }
        for (CJ *c = v->child; c && !dc->err; c = c->next)
            doc_check_value(dc, path, c);
        return;
    }
    if (v->type == CJ_NULL) return;
    if (++dc->values > DOC_MAX_VALUES) {
        dc->err = "more than 262,144 values";
        return;
    }
    doc_check_path(dc, path);
}

// NULL when the doc is within the limits, else what it is over
LOCAL const char *doc_walk(const CJ *doc, DocCheck *dc)
{
    char path[1024];
    for (CJ *m = doc->child; m && !dc->err; m = m->next) {
        if (m->keyLen == 5 && memcmp(m->key, "index", 5) == 0) continue;
        if (path_join(path, sizeof(path), NULL, m->key, m->keyLen)) doc_check_value(dc, path, m);
    }
    return dc->err;
}

LOCAL const char *doc_check(const CJ *doc)
{
    // counting is enough when even the count is within the limit, the usual doc
    DocCheck dc = {0};
    if (doc_walk(doc, &dc) || dc.leaves <= DOC_MAX_COLUMNS) return dc.err;
    DocCheck exact = {g_hash_table_new_full(ark_str_hash, g_str_equal, g_free, NULL), 0, 0, NULL};
    const char *err = doc_walk(doc, &exact);
    g_hash_table_destroy(exact.paths);
    return err;
}
/******************************************************************************/
LOCAL void flatten(Buf *b, uint32_t row, const char *prefix, const CJ *obj, int top)
{
    char path[1024];
    for (CJ *m = obj->child; m; m = m->next) {
        if (top && m->keyLen == 5 && memcmp(m->key, "index", 5) == 0) continue;
        if (!path_join(path, sizeof(path), prefix, m->key, m->keyLen)) continue;
        switch (m->type) {
        case CJ_NULL:
            break;
        case CJ_OBJ:
            flatten(b, row, path, m, 0);
            break;
        case CJ_ARR: {
            int hasObj = 0;
            for (CJ *e = m->child; e; e = e->next)
                if (e->type == CJ_OBJ || e->type == CJ_ARR) hasObj = 1;
            if (hasObj) {
                // The array as JSON for the doc, and its leaves for searching
                ColB *cb = buf_col(b, path);
                CBuf jb = {0};
                cb_cj(&jb, m);
                BVal bv = {.kind = K_RAW};
                bv.sid = colb_str(b, cb, jb.p, jb.len);
                free(jb.p);
                colb_add(b, cb, row, CNT_SCALAR, &bv, 1);

                Leaves lv = {g_hash_table_new(ark_str_hash, g_str_equal), g_ptr_array_new()};
                leaves_add(b, &lv, path, m);
                for (guint i = 0; i < lv.order->len; i++) {
                    ColB *lc = g_ptr_array_index(lv.order, i);
                    GArray *a = g_hash_table_lookup(lv.byPath, lc->name);
                    // scalars straight in the array, [[1,2],[3]] or [1,{..}], would land on the raw column itself
                    // and hide it, so the doc keeps them and they aren't searchable
                    if (lc != cb) {
                        lc->indexOnly = 1;
                        colb_add(b, lc, row, CNT_ARRAY(a->len), (BVal *)a->data, a->len);
                    }
                    g_array_free(a, TRUE);
                }
                g_hash_table_destroy(lv.byPath);
                g_ptr_array_free(lv.order, TRUE);
                break;
            }
            ColB *cb = buf_col(b, path);
            BVal stackVals[16];
            BVal *vals = m->len <= 16 ? stackVals : malloc(sizeof(BVal) * m->len);
            uint32_t n = 0;
            for (CJ *e = m->child; e; e = e->next)
                if (scalar_val(b, cb, e, &vals[n])) n++;
            colb_add(b, cb, row, CNT_ARRAY(n), vals, n);
            if (vals != stackVals) free(vals);
            break;
        }
        default: {
            ColB *cb = buf_col(b, path);
            BVal bv;
            if (scalar_val(b, cb, m, &bv))
                colb_add(b, cb, row, CNT_SCALAR, &bv, 1);
        }
        }
    }
}
/******************************************************************************/
// A time value OpenSearch's default date format (strict_date_optional_time||epoch_millis) takes, as ms, read the way it
// does: a date first, yyyy[-MM[-dd[THH[:mm[:ss[.S...]]]]]] with Z, +-HH, +-HHmm or +-HH:mm and UTC without one; then ms, as a number
// or a string, a fraction dropped
LOCAL int time_parse_date(const char *p, int64_t *ms)
{
    int f[6] = {0, 1, 1, 0, 0, 0};
    static const char seps[] = "--T::";
    int k;
    for (k = 0; k < 6; k++) {
        if (k > 0) {
            if (*p != seps[k - 1]) break;
            p++;
        }
        int w = k == 0 ? 4 : 2;
        for (int i = 0; i < w; i++)
            if (p[i] < '0' || p[i] > '9') return 0;
        f[k] = k == 0 ? (p[0] - '0') * 1000 + (p[1] - '0') * 100 + (p[2] - '0') * 10 + (p[3] - '0') : (p[0] - '0') * 10 + (p[1] - '0');
        p += w;
    }
    int frac = 0;
    if (k == 6 && (*p == '.' || *p == ',')) {
        int digits = 0;
        for (p++; *p >= '0' && *p <= '9'; p++, digits++)
            if (digits < 3) frac = frac * 10 + (*p - '0');
        if (!digits) return 0;
        for (; digits < 3; digits++) frac *= 10;
    }
    int off = 0;
    if (k >= 4 && *p == 'Z') p++;
    else if (k >= 4 && (*p == '+' || *p == '-')) {
        // +HH, +HHmm or +HH:mm
#define D2(x) ((x)[0] >= '0' && (x)[0] <= '9' && (x)[1] >= '0' && (x)[1] <= '9')
        const char *z = p + 1;
        if (!D2(z)) return 0;
        int oh = (z[0] - '0') * 10 + (z[1] - '0'), om = 0;
        z += 2;
        if (*z == ':') z++;
        if (D2(z)) {
            om = (z[0] - '0') * 10 + (z[1] - '0');
            z += 2;
        } else if (z[-1] == ':') return 0;
#undef D2
        if (oh > 23 || om > 59) return 0;
        off = (*p == '-' ? -1 : 1) * (oh * 60 + om);
        p = z;
    }
    // the day within its month, OpenSearch refuses 2027-02-30 rather than make it March 2
    static const int mdays[] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int leap = (f[0] % 4 == 0 && f[0] % 100 != 0) || f[0] % 400 == 0;
    if (*p || f[1] < 1 || f[1] > 12 || f[2] < 1 || f[2] > mdays[f[1] - 1] || (f[1] == 2 && f[2] == 29 && !leap) || f[3] > 23 ||
        f[4] > 59 || f[5] > 59) return 0;
    struct tm tm = {.tm_year = f[0] - 1900, .tm_mon = f[1] - 1, .tm_mday = f[2], .tm_hour = f[3], .tm_min = f[4], .tm_sec = f[5]};
    *ms = ((int64_t)timegm(&tm) - off * 60) * 1000 + frac;
    return 1;
}
LOCAL int time_coerce(const CJ *v, int64_t *ms)
{
    if (v->type == CJ_NUM) {
        if (!isfinite(v->d) || fabs(v->d) > 9e15) return 0;
        *ms = (int64_t)floor(v->d);
        return 1;
    }
    if (v->type != CJ_STR || v->len == 0 || v->len > 64) return 0;
    char buf[65];
    memcpy(buf, v->s, v->len);
    buf[v->len] = 0;
    if (time_parse_date(buf, ms)) return 1;
    // epoch_millis: digits with an optional sign and fraction, no exponent, OpenSearch refuses 1.5e12
    const char *q = buf + (buf[0] == '-');
    int digits = 0, dot = 0;
    for (; *q; q++) {
        if (*q >= '0' && *q <= '9') digits++;
        else if (*q == '.' && !dot) dot = 1;
        else return 0;
    }
    if (!digits) return 0;
    double d = strtod(buf, NULL);
    if (!isfinite(d) || fabs(d) > 9e15) return 0;
    *ms = (int64_t)floor(d);
    return 1;
}
/******************************************************************************/
int buf_add_doc(ArkstoreDb *db, Buf *b, const CJ *doc, const char *id, char **err)
{
    (void)db;
    if (!doc || doc->type != CJ_OBJ) {
        if (err) *err = arkstore_strerr("doc isn't an object");
        return 0;
    }
    // every read of a doc finds it by its _id as a string; another type would be a column hits can't be read from
    const CJ *did = cj_get(doc, "_id");
    if (did && did->type != CJ_STR) {
        if (err) *err = arkstore_strerr("_id isn't a string");
        return 0;
    }
    // ids are compared and looked up as C strings, "<another id>\u0000..." would be that other session's
    if (cj_has_nul(did) || cj_has_nul(cj_get(doc, "index")) || cj_has_nul(cj_get(doc, "node"))) {
        if (err) *err = arkstore_strerr("_id, index or node with a NUL");
        return 0;
    }
    const char *over = doc_check(doc);
    if (over) {
        if (err) *err = arkstore_strerr("doc has %s", over);
        return 0;
    }
    if (did && id && strcmp(did->s, id) != 0) {
        if (err) *err = arkstore_strerr("_id '%.200s' in the doc isn't its action's '%.200s'", did->s, id);
        return 0;
    }
    // the time fields order rows, give each partition its time range and drive date histograms, which need one number
    // type in every segment. What OpenSearch's date mapping takes is made that number, like it does: a fraction of a
    // ms dropped, ms as a string, a date string; anything else is refused like the mapping would
    static const char *const times[] = {"lastPacket", "firstPacket"};
    for (int t = 0; t < 2; t++) {
        CJ *v = cj_get(doc, times[t]);
        if (!v || v->type == CJ_NULL || (v->type == CJ_NUM && v->isInt)) continue;
        int64_t ms;
        if (!time_coerce(v, &ms)) {
            if (err) *err = arkstore_strerr("%s isn't a time arkstore can hold, ms or a date OpenSearch takes, within 285,000 years of 1970", times[t]);
            return 0;
        }
        v->type = CJ_NUM;
        v->isInt = 1;
        v->i = ms;
        v->d = (double)ms;
    }
    b->db = db;
    // the same id again in this buffer (a bulk that repeats one) is a newer write of it, buf_write keeps only the last
    const char *docId = did ? did->s : id;
    if (docId && !b->dupIds && colb_has_str(buf_col(b, "_id"), docId, strlen(docId))) b->dupIds = 1;
    uint32_t row = b->rows++;
    if (id && !did) {
        ColB *cb = buf_col(b, "_id");
        BVal bv = {.kind = K_STR};
        bv.sid = colb_str(b, cb, id, strlen(id));
        colb_add(b, cb, row, CNT_SCALAR, &bv, 1);
    }
    flatten(b, row, NULL, doc, 1);
    return 1;
}

/******************************************************************************/
// Writing a segment
/******************************************************************************/
typedef struct {
    int      fd;
    uint64_t off;
    char    *err;
} SegW;

LOCAL int segw_write(SegW *w, const void *p, size_t n)
{
    const char *c = p;
    while (n) {
        ssize_t r = write(w->fd, c, n);
        if (r < 0) {
            if (errno == EINTR) continue;
            w->err = arkstore_strerr("write: %s", strerror(errno));
            return 0;
        }
        c += r;
        n -= r;
        w->off += r;
    }
    return 1;
}
/******************************************************************************/
// Writes p compressed, sets off/len/raw
LOCAL int segw_blob(SegW *w, const void *p, size_t n, uint64_t *off, uint64_t *len, uint64_t *raw)
{
    // each frame carries zstd's checksum of its contents, checked whenever it's decompressed, so a damaged segment
    // fails to read rather than reading wrong
    static __thread ZSTD_CCtx *cctx;
    if (!cctx) {
        cctx = ZSTD_createCCtx();
        ZSTD_CCtx_setParameter(cctx, ZSTD_c_compressionLevel, ZLEVEL);
        ZSTD_CCtx_setParameter(cctx, ZSTD_c_checksumFlag, 1);
    }
    size_t bound = ZSTD_compressBound(n);
    void *z = malloc(bound);
    size_t zl = ZSTD_compress2(cctx, z, bound, p, n);
    if (ZSTD_isError(zl)) {
        free(z);
        w->err = arkstore_strerr("zstd: %s", ZSTD_getErrorName(zl));
        return 0;
    }
    *off = w->off;
    *len = zl;
    *raw = n;
    int ok = segw_write(w, z, zl);
    free(z);
    return ok;
}
/******************************************************************************/
// Bit packing into 64 bit words, with a spare word so a read never runs off the end
typedef struct {
    uint64_t *p;
    uint64_t  n;
    uint8_t   w;
} Packed;

LOCAL void packed_init(Packed *pk, uint64_t n, uint8_t w)
{
    pk->n = n;
    pk->w = w;
    uint64_t words = (n * w + 63) / 64 + 1;
    pk->p = calloc(words, 8);
}
LOCAL inline void packed_set(Packed *pk, uint64_t i, uint64_t v)
{
    if (pk->w == 0) return;
    uint64_t bit = i * pk->w;
    uint64_t word = bit >> 6;
    unsigned shift = bit & 63;
    pk->p[word] |= v << shift;
    if (shift + pk->w > 64)
        pk->p[word + 1] |= v >> (64 - shift);
}
LOCAL size_t packed_bytes(Packed *pk)
{
    return ((pk->n * pk->w + 63) / 64 + 1) * 8;
}
/******************************************************************************/
// Column paths sorted by component so every path under a prefix is together, '.' sorts first
int path_cmp(const char *a, const char *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    unsigned char ca = *a == '.' ? 1 : (unsigned char)*a;
    unsigned char cb = *b == '.' ? 1 : (unsigned char)*b;
    return (int)ca - (int)cb;
}
LOCAL int colb_cmp(const void *a, const void *b)
{
    const ColB *x = *(ColB *const *)a;
    const ColB *y = *(ColB *const *)b;
    return path_cmp(x->name, y->name);
}
/******************************************************************************/
typedef struct {
    const char *s;
    uint32_t    len;
    uint32_t    id;
} StrRef;

LOCAL int strref_cmp(const void *a, const void *b)
{
    const StrRef *x = a, *y = b;
    uint32_t n = x->len < y->len ? x->len : y->len;
    int c = memcmp(x->s, y->s, n);
    if (c) return c;
    return x->len < y->len ? -1 : x->len > y->len;
}
LOCAL int i64_cmp(const void *a, const void *b)
{
    int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
    return x < y ? -1 : x > y;
}
LOCAL int dbl_cmp(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}
typedef struct {
    uint8_t  ip[16];
    uint32_t id;
} IpRef;
LOCAL int ipref_cmp(const void *a, const void *b)
{
    return memcmp(a, b, 16);
}
/******************************************************************************/
typedef struct {
    int64_t  lastPacket;
    uint32_t row;
} RowKey;

LOCAL int rowkey_cmp(const void *a, const void *b)
{
    const RowKey *x = a, *y = b;
    if (x->lastPacket != y->lastPacket) return x->lastPacket > y->lastPacket ? -1 : 1;
    return x->row < y->row ? -1 : x->row > y->row;
}
/******************************************************************************/
LOCAL void footer_str(CBuf *f, const char *key, const char *v)
{
    cb_printf(f, "\"%s\":", key);
    cb_str(f, v, strlen(v));
}
/******************************************************************************/
LOCAL int write_col(ArkstoreDb *db, Buf *b, ColB *cb, SegW *w, const uint32_t *inv, uint32_t nrows, CBuf *foot, int first)
{
    // Numbers in a string column become their text
    uint8_t type;
    if (cb->kinds & K_RAW) type = (cb->kinds & ~K_RAW) ? T_KEYWORD : T_RAW;
    else if (cb->kinds & K_STR) type = (cb->isIp || arkstore_is_ip_field(db, cb->name)) && cb->kinds == K_STR ? T_IP : T_KEYWORD;
    else if (cb->kinds & K_DBL) type = T_DBL;
    else if (cb->kinds == K_BOOL) type = T_BOOL;
    else type = T_INT;

    BVal *vals = (BVal *)cb->vals->data;
    uint32_t nv = cb->vals->len;

    if (type == T_KEYWORD && (cb->kinds & (K_INT | K_DBL | K_BOOL))) {
        CBuf t = {0};
        for (uint32_t i = 0; i < nv; i++) {
            if (vals[i].kind == K_STR || vals[i].kind == K_RAW) continue;
            t.len = 0;
            if (vals[i].kind == K_DBL) cb_dbl(&t, vals[i].d);
            else if (vals[i].kind == K_BOOL) cb_puts(&t, vals[i].i ? "true" : "false");
            else cb_int(&t, vals[i].i);
            vals[i].sid = colb_str(b, cb, t.p, t.len);
            vals[i].kind = K_STR;
        }
        free(t.p);
    }

    // The dictionary and each value's code
    uint32_t *codes = malloc(sizeof(uint32_t) * (nv ? nv : 1));
    uint32_t ndict = 0;
    uint64_t dOff = 0, dLen = 0, dRaw = 0;
    int64_t minI = 0, maxI = 0;
    double minD = 0, maxD = 0;
    double sum = 0;
    int hasSum = 0;

    IpRef *ips = NULL;
    if (type == T_IP) {
        uint32_t ns = cb->strList->len;
        ips = malloc(sizeof(IpRef) * (ns ? ns : 1));
        for (uint32_t i = 0; i < ns; i++) {
            if (!ip_parse(g_ptr_array_index(cb->strList, i), ips[i].ip)) {
                type = T_KEYWORD;
                break;
            }
            ips[i].id = i;
        }
        if (type == T_IP) {
            qsort(ips, ns, sizeof(IpRef), ipref_cmp);
            uint32_t *idCode = malloc(sizeof(uint32_t) * (ns ? ns : 1));
            uint8_t *dict = malloc(16 * (ns ? ns : 1));
            for (uint32_t i = 0; i < ns; i++) {
                if (ndict == 0 || memcmp(dict + (ndict - 1) * 16, ips[i].ip, 16) != 0) {
                    memcpy(dict + ndict * 16, ips[i].ip, 16);
                    ndict++;
                }
                idCode[ips[i].id] = ndict - 1;
            }
            for (uint32_t i = 0; i < nv; i++)
                codes[i] = idCode[vals[i].sid];
            int wok = segw_blob(w, dict, (size_t)ndict * 16, &dOff, &dLen, &dRaw);
            free(idCode);
            free(dict);
            if (!wok) {
                free(ips);
                free(codes);
                return 0;
            }
        }
        free(ips);
    }

    if (type == T_KEYWORD || type == T_RAW) {
        uint32_t ns = cb->strList ? cb->strList->len : 0;
        StrRef *refs = malloc(sizeof(StrRef) * (ns ? ns : 1));
        for (uint32_t i = 0; i < ns; i++) {
            refs[i].s = g_ptr_array_index(cb->strList, i);
            refs[i].len = g_array_index(cb->strLens, uint32_t, i);
            refs[i].id = i;
        }
        qsort(refs, ns, sizeof(StrRef), strref_cmp);
        uint32_t *idCode = malloc(sizeof(uint32_t) * (ns ? ns : 1));
        for (uint32_t i = 0; i < ns; i++)
            idCode[refs[i].id] = i;
        ndict = ns;
        for (uint32_t i = 0; i < nv; i++)
            codes[i] = idCode[vals[i].sid];
        free(idCode);

        // Blocks of KBLOCK keys, then a directory with each block's place and first key
        uint32_t nblocks = (ns + KBLOCK - 1) / KBLOCK;
        CBuf dir = {0};
        cb_putn(&dir, (char *)&nblocks, 4);
        CBuf blk = {0};
        for (uint32_t bi = 0; bi < nblocks; bi++) {
            uint32_t s0 = bi * KBLOCK;
            uint32_t n = ns - s0 < KBLOCK ? ns - s0 : KBLOCK;
            blk.len = 0;
            cb_putn(&blk, (char *)&n, 4);
            uint32_t off = 0;
            for (uint32_t i = 0; i <= n; i++) {
                cb_putn(&blk, (char *)&off, 4);
                if (i < n) off += refs[s0 + i].len;
            }
            for (uint32_t i = 0; i < n; i++)
                cb_putn(&blk, refs[s0 + i].s, refs[s0 + i].len);
            uint64_t bo, bl, br;
            if (!segw_blob(w, blk.p, blk.len, &bo, &bl, &br)) {
                free(dir.p);
                free(blk.p);
                free(refs);
                free(codes);
                return 0;
            }
            uint32_t bl32 = bl, br32 = br, fl = refs[s0].len;
            cb_putn(&dir, (char *)&bo, 8);
            cb_putn(&dir, (char *)&bl32, 4);
            cb_putn(&dir, (char *)&br32, 4);
            cb_putn(&dir, (char *)&fl, 4);
            cb_putn(&dir, refs[s0].s, fl);
        }
        int wok = segw_blob(w, dir.p, dir.len, &dOff, &dLen, &dRaw);
        free(dir.p);
        free(blk.p);
        free(refs);
        if (!wok) {
            free(codes);
            return 0;
        }
    }

    if (type == T_INT || type == T_BOOL) {
        int64_t *all = malloc(sizeof(int64_t) * (nv ? nv : 1));
        for (uint32_t i = 0; i < nv; i++)
            all[i] = vals[i].kind == K_DBL ? (int64_t)vals[i].d : vals[i].i;
        qsort(all, nv, sizeof(int64_t), i64_cmp);
        for (uint32_t i = 0; i < nv; i++)
            if (ndict == 0 || all[ndict - 1] != all[i]) all[ndict++] = all[i];
        for (uint32_t i = 0; i < nv; i++) {
            int64_t v = vals[i].kind == K_DBL ? (int64_t)vals[i].d : vals[i].i;
            uint32_t lo = 0, hi = ndict;
            while (lo < hi) {
                uint32_t mid = (lo + hi) / 2;
                if (all[mid] < v) lo = mid + 1;
                else hi = mid;
            }
            codes[i] = lo;
        }
        if (ndict) {
            minI = all[0];
            maxI = all[ndict - 1];
        }
        if (type == T_INT && !cb->multi) {
            // in dictionary order, each value times its count, so it's the very double a search adds up
            uint32_t *cnt = calloc(ndict ? ndict : 1, sizeof(uint32_t));
            for (uint32_t i = 0; i < nv; i++) cnt[codes[i]]++;
            for (uint32_t i = 0; i < ndict; i++) sum += (double)all[i] * cnt[i];
            free(cnt);
            hasSum = 1;
        }
        // Stored as deltas, which zstd squeezes
        int64_t *delta = malloc(sizeof(int64_t) * (ndict ? ndict : 1));
        for (uint32_t i = 0; i < ndict; i++)
            // wrapping, INT64_MIN to INT64_MAX is past int64, and decoded with the same wrap
            delta[i] = i ? (int64_t)((uint64_t)all[i] - (uint64_t)all[i - 1]) : all[0];
        int wok = segw_blob(w, delta, (size_t)ndict * 8, &dOff, &dLen, &dRaw);
        free(delta);
        free(all);
        if (!wok) {
            free(codes);
            return 0;
        }
    }

    if (type == T_DBL) {
        double *all = malloc(sizeof(double) * (nv ? nv : 1));
        for (uint32_t i = 0; i < nv; i++)
            all[i] = vals[i].kind == K_DBL ? vals[i].d : (double)vals[i].i;
        qsort(all, nv, sizeof(double), dbl_cmp);
        for (uint32_t i = 0; i < nv; i++)
            if (ndict == 0 || all[ndict - 1] != all[i]) all[ndict++] = all[i];
        for (uint32_t i = 0; i < nv; i++) {
            double v = vals[i].kind == K_DBL ? vals[i].d : (double)vals[i].i;
            uint32_t lo = 0, hi = ndict;
            while (lo < hi) {
                uint32_t mid = (lo + hi) / 2;
                if (all[mid] < v) lo = mid + 1;
                else hi = mid;
            }
            codes[i] = lo;
        }
        if (ndict) {
            minD = all[0];
            maxD = all[ndict - 1];
        }
        if (!cb->multi) {
            uint32_t *cnt = calloc(ndict ? ndict : 1, sizeof(uint32_t));
            for (uint32_t i = 0; i < nv; i++) cnt[codes[i]]++;
            for (uint32_t i = 0; i < ndict; i++) sum += all[i] * cnt[i];
            free(cnt);
            hasSum = 1;
        }
        int wok = segw_blob(w, all, (size_t)ndict * 8, &dOff, &dLen, &dRaw);
        free(all);
        if (!wok) {
            free(codes);
            return 0;
        }
    }

    // The codes in the segment's row order
    uint32_t nent = cb->rows->len;
    uint32_t *entRow = (uint32_t *)cb->rows->data;
    uint32_t *entCnt = (uint32_t *)cb->cnts->data;
    // Each new row's entry + 1, 0 when the column has no entry for it
    uint32_t *rowEnt = calloc(nrows, sizeof(uint32_t));
    uint64_t *entVal = malloc(sizeof(uint64_t) * (nent ? nent : 1));
    uint64_t vpos = 0;
    uint32_t maxCnt = 0;
    for (uint32_t e = 0; e < nent; e++) {
        rowEnt[inv[entRow[e]]] = e + 1;
        entVal[e] = vpos;
        vpos += entCnt[e] == CNT_SCALAR ? 1 : entCnt[e] - 2;
        if (entCnt[e] > maxCnt) maxCnt = entCnt[e];
    }

    uint8_t flags = 0;
    uint8_t wbits = bits_for(ndict);
    uint8_t wc = 0;
    uint64_t cOff = 0, cLen = 0, cRaw = 0, vOff = 0, vLen = 0, vRaw = 0;
    if (cb->multi) {
        flags |= CF_MULTI;
        wc = bits_for(maxCnt);
        Packed pc, pv;
        packed_init(&pc, nrows, wc);
        packed_init(&pv, nv, bits_for(ndict ? ndict - 1 : 0));
        uint64_t out = 0;
        for (uint32_t r = 0; r < nrows; r++) {
            uint32_t e = rowEnt[r];
            if (!e) continue;
            e--;
            packed_set(&pc, r, entCnt[e]);
            uint32_t n = entCnt[e] == CNT_SCALAR ? 1 : entCnt[e] - 2;
            for (uint32_t k = 0; k < n; k++)
                packed_set(&pv, out++, codes[entVal[e] + k]);
        }
        wbits = pv.w;
        int wok = segw_blob(w, pc.p, packed_bytes(&pc), &cOff, &cLen, &cRaw) && segw_blob(w, pv.p, packed_bytes(&pv), &vOff, &vLen, &vRaw);
        free(pc.p);
        free(pv.p);
        if (!wok) {
            free(rowEnt);
            free(entVal);
            free(codes);
            return 0;
        }
    } else {
        Packed pc;
        packed_init(&pc, nrows, wbits);
        for (uint32_t r = 0; r < nrows; r++) {
            uint32_t e = rowEnt[r];
            if (e) packed_set(&pc, r, codes[entVal[e - 1]] + 1);
        }
        int wok = segw_blob(w, pc.p, packed_bytes(&pc), &cOff, &cLen, &cRaw);
        free(pc.p);
        if (!wok) {
            free(rowEnt);
            free(entVal);
            free(codes);
            return 0;
        }
    }
    if (cb->indexOnly) flags |= CF_INDEXONLY;

    free(rowEnt);
    free(entVal);
    free(codes);

    if (!first) cb_putc(foot, ',');
    cb_putc(foot, '{');
    footer_str(foot, "n", cb->name);
    cb_printf(foot, ",\"t\":%d,\"f\":%d,\"w\":%d,\"wc\":%d,\"nd\":%u,\"nv\":%u", type, flags, wbits, wc, ndict, nv);
    cb_printf(foot, ",\"d\":[%llu,%llu,%llu]", (unsigned long long)dOff, (unsigned long long)dLen, (unsigned long long)dRaw);
    cb_printf(foot, ",\"c\":[%llu,%llu,%llu]", (unsigned long long)cOff, (unsigned long long)cLen, (unsigned long long)cRaw);
    if (flags & CF_MULTI)
        cb_printf(foot, ",\"v\":[%llu,%llu,%llu]", (unsigned long long)vOff, (unsigned long long)vLen, (unsigned long long)vRaw);
    if (type == T_INT || type == T_BOOL)
        cb_printf(foot, ",\"min\":%lld,\"max\":%lld", (long long)minI, (long long)maxI);
    if (type == T_DBL) {
        cb_puts(foot, ",\"min\":");
        cb_dbl(foot, minD);
        cb_puts(foot, ",\"max\":");
        cb_dbl(foot, maxD);
    }
    // two numbers near the double's limit add up to inf, which JSON can't say; a search adds that column up itself
    if (hasSum && ndict && isfinite(sum)) cb_printf(foot, ",\"sum\":%.17g", sum);
    cb_putc(foot, '}');
    return 1;
}
/******************************************************************************/
// Only the last row of each id kept, the rows renumbered and each column's strings down to those still used, so
// nothing of an earlier copy is in the segment, not even in a dictionary
LOCAL void buf_dedupe(Buf *b)
{
    ColB *idc = g_hash_table_lookup(b->cols, "_id");
    if (!idc || !idc->strList) return;
    uint32_t nids = idc->strList->len;
    uint32_t *lastRow = malloc(sizeof(uint32_t) * (nids ? nids : 1));
    memset(lastRow, 0xff, sizeof(uint32_t) * (nids ? nids : 1));
    uint32_t *rowSid = malloc(sizeof(uint32_t) * (b->rows ? b->rows : 1));
    memset(rowSid, 0xff, sizeof(uint32_t) * (b->rows ? b->rows : 1));
    BVal *iv = (BVal *)idc->vals->data;
    uint64_t vp = 0;
    for (guint e = 0; e < idc->rows->len; e++) {
        uint32_t r = g_array_index(idc->rows, uint32_t, e), cnt = g_array_index(idc->cnts, uint32_t, e);
        uint32_t n = cnt == CNT_MISSING ? 0 : cnt == CNT_SCALAR ? 1 : cnt - 2;
        if (n == 1 && iv[vp].kind == K_STR) {
            rowSid[r] = iv[vp].sid;
            lastRow[iv[vp].sid] = r;
        }
        vp += n;
    }
    // old row -> new row, UINT32_MAX for one dropped
    uint32_t *map = malloc(sizeof(uint32_t) * (b->rows ? b->rows : 1));
    uint32_t kept = 0;
    for (uint32_t r = 0; r < b->rows; r++)
        map[r] = rowSid[r] != UINT32_MAX && lastRow[rowSid[r]] != r ? UINT32_MAX : kept++;
    free(lastRow);
    free(rowSid);
    for (guint ci = 0; ci < b->colList->len; ci++) {
        ColB *cb = g_ptr_array_index(b->colList, ci);
        BVal *vals = (BVal *)cb->vals->data;
        uint64_t from = 0, to = 0;
        guint eo = 0;
        for (guint e = 0; e < cb->rows->len; e++) {
            uint32_t r = g_array_index(cb->rows, uint32_t, e), cnt = g_array_index(cb->cnts, uint32_t, e);
            uint32_t n = cnt == CNT_MISSING ? 0 : cnt == CNT_SCALAR ? 1 : cnt - 2;
            if (map[r] != UINT32_MAX) {
                g_array_index(cb->rows, uint32_t, eo) = map[r];
                g_array_index(cb->cnts, uint32_t, eo) = cnt;
                eo++;
                memmove(vals + to, vals + from, sizeof(BVal) * n);
                to += n;
            }
            from += n;
        }
        g_array_set_size(cb->rows, eo);
        g_array_set_size(cb->cnts, eo);
        g_array_set_size(cb->vals, to);
        if (!cb->strList) continue;
        // the strings left, in their old order, and the values pointed at them
        uint32_t ns = cb->strList->len, nk = 0;
        uint32_t *smap = malloc(sizeof(uint32_t) * (ns ? ns : 1));
        memset(smap, 0xff, sizeof(uint32_t) * (ns ? ns : 1));
        vals = (BVal *)cb->vals->data;
        for (uint64_t v = 0; v < to; v++)
            if ((vals[v].kind & (K_STR | K_RAW)) && vals[v].sid < ns) smap[vals[v].sid] = 0;
        for (uint32_t i = 0; i < ns; i++)
            if (smap[i] == 0) {
                smap[i] = nk;
                g_ptr_array_index(cb->strList, nk) = g_ptr_array_index(cb->strList, i);
                g_array_index(cb->strLens, uint32_t, nk) = g_array_index(cb->strLens, uint32_t, i);
                nk++;
            }
        g_ptr_array_set_size(cb->strList, nk);
        g_array_set_size(cb->strLens, nk);
        for (uint64_t v = 0; v < to; v++)
            if ((vals[v].kind & (K_STR | K_RAW)) && vals[v].sid < ns) vals[v].sid = smap[vals[v].sid];
        g_hash_table_remove_all(cb->strs);
        for (uint32_t i = 0; i < nk; i++)
            g_hash_table_insert(cb->strs, (char *)g_ptr_array_index(cb->strList, i) - 4, GUINT_TO_POINTER(i + 1));
        free(smap);
    }
    free(map);
    b->rows = kept;
    b->dupIds = 0;
}
/******************************************************************************/
char *buf_write(ArkstoreDb *db, Buf *b, const char *dir, uint32_t *rowsOut, int64_t *minLast, int64_t *maxLast, uint64_t *bytes, char **err)
{
    if (b->dupIds) buf_dedupe(b);
    uint32_t nrows = b->rows;
    // Rows sorted by lastPacket, newest first
    RowKey *keys = malloc(sizeof(RowKey) * (nrows ? nrows : 1));
    for (uint32_t r = 0; r < nrows; r++) {
        keys[r].row = r;
        keys[r].lastPacket = 0;
    }
    // a merge's columns are made as they are needed and freed once written, see merge_col
    Buf *lpb = b->merge ? merge_col(b, "lastPacket", err) : b;
    if (!lpb) {
        free(keys);
        return NULL;
    }
    ColB *lp = g_hash_table_lookup(lpb->cols, "lastPacket");
    if (lp) {
        BVal *vals = (BVal *)lp->vals->data;
        uint64_t vpos = 0;
        for (guint e = 0; e < lp->rows->len; e++) {
            uint32_t cnt = g_array_index(lp->cnts, uint32_t, e);
            uint32_t n = cnt == CNT_SCALAR ? 1 : cnt - 2;
            if (n) {
                BVal *v = &vals[vpos];
                // buf_add_doc lets only whole numbers in, a merge copies what was written
                int64_t lv = v->kind == K_INT ? v->i : v->kind == K_DBL && fabs(v->d) < 9e18 ? (int64_t)v->d : 0;
                keys[g_array_index(lp->rows, uint32_t, e)].lastPacket = lv;
            }
            vpos += n;
        }
    }
    if (lpb != b) buf_free(lpb);
    qsort(keys, nrows, sizeof(RowKey), rowkey_cmp);
    uint32_t *inv = malloc(sizeof(uint32_t) * (nrows ? nrows : 1));
    for (uint32_t r = 0; r < nrows; r++)
        inv[keys[r].row] = r;
    *minLast = nrows ? keys[nrows - 1].lastPacket : 0;
    *maxLast = nrows ? keys[0].lastPacket : 0;
    free(keys);

    char *name = db_new_seg_name(db, b->nameMs);
    char tmp[4096], final[4096];
    snprintf(tmp, sizeof(tmp), "%s/%s.tmp", dir, name);
    snprintf(final, sizeof(final), "%s/%s", dir, name);
    SegW w = {open(tmp, O_CREAT | O_EXCL | O_WRONLY | O_NOFOLLOW, 0660), 0, NULL};
    if (w.fd < 0) {
        *err = arkstore_strerr("open %s: %s", tmp, strerror(errno));
        free(inv);
        free(name);
        return NULL;
    }
    int ok = segw_write(&w, "ARKSEG01", 8);

    qsort(b->colList->pdata, b->colList->len, sizeof(gpointer), colb_cmp);
    CBuf foot = {0};
    cb_printf(&foot, "{\"rows\":%u,\"minLast\":%lld,\"maxLast\":%lld,\"index\":", nrows, (long long)*minLast, (long long)*maxLast);
    cb_str(&foot, b->index, strlen(b->index));
    cb_puts(&foot, ",\"cols\":[");
    for (guint i = 0; ok && i < b->colList->len; i++) {
        ColB *cb = g_ptr_array_index(b->colList, i);
        Buf *from = b->merge ? merge_col(b, cb->name, &w.err) : b;
        ok = from && write_col(db, from, from == b ? cb : g_ptr_array_index(from->colList, 0), &w, inv, nrows, &foot, i == 0);
        if (from && from != b) buf_free(from);
    }
    // the footer's checksum is its last key, over everything before it
    cb_puts(&foot, "]");
    cb_printf(&foot, ",\"fsum\":\"%016llx\"}", (unsigned long long)seg_footer_sum(foot.p, foot.len));
    free(inv);

    if (ok) {
        uint64_t flen = foot.len;
        ok = segw_write(&w, foot.p, foot.len) && segw_write(&w, &flen, 8) && segw_write(&w, "ARKSEG01", 8);
    }
    free(foot.p);
    if (ok && fsync(w.fd) != 0) {
        w.err = arkstore_strerr("fsync: %s", strerror(errno));
        ok = 0;
    }
    close(w.fd);
    if (ok && rename(tmp, final) != 0) {
        w.err = arkstore_strerr("rename: %s", strerror(errno));
        ok = 0;
    }
    // the rename is only durable once the directory is, before the catalog lists the segment
    if (ok) {
        int dfd = open(dir, O_RDONLY);
        if (dfd >= 0) {
            fsync(dfd);
            close(dfd);
        }
    }
    if (!ok) {
        unlink(tmp);
        *err = w.err ? w.err : arkstore_strerr("write failed");
        free(name);
        return NULL;
    }
    *rowsOut = nrows;
    *bytes = w.off;
    return name;
}
