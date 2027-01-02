/* arkstore_seg.c -- reads segments: mmapped, each column decompressed the first time a search needs it
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkstore_int.h"
#include <zstd.h>
#include <math.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>

/******************************************************************************/
static size_t colBytes;      // every segment's memBytes
static size_t colBudget;     // 0 no limit
static uint64_t useTick;
static uint64_t colLoads, colEvictions;
// The running searches' numbers. A search marks a column with the newest number, which is its own or higher, each time before
// it uses it (col_use), so a column whose mark is lower than every running search's number is in use by none of them, though
// they hold its segment. One that starts later gets a higher number and finds the column loaded or loads it.
static pthread_mutex_t useLock = PTHREAD_MUTEX_INITIALIZER;
static uint64_t       *useNow;
static int             useN, useRoom;
uint64_t arkstore_use_begin(void)
{
    pthread_mutex_lock(&useLock);
    if (useN == useRoom) useNow = realloc(useNow, sizeof(uint64_t) * (useRoom = useRoom ? useRoom * 2 : 16));
    const uint64_t n = __atomic_add_fetch(&useTick, 1, __ATOMIC_SEQ_CST);
    useNow[useN++] = n;
    pthread_mutex_unlock(&useLock);
    return n;
}
void arkstore_use_end(uint64_t n)
{
    pthread_mutex_lock(&useLock);
    for (int i = 0; i < useN; i++) {
        if (useNow[i] != n) continue;
        useNow[i] = useNow[--useN];
        break;
    }
    pthread_mutex_unlock(&useLock);
}
// The lowest running search's number, or the next one's
uint64_t arkstore_use_before(void)
{
    pthread_mutex_lock(&useLock);
    uint64_t n = __atomic_load_n(&useTick, __ATOMIC_SEQ_CST) + 1;
    for (int i = 0; i < useN; i++)
        if (useNow[i] < n) n = useNow[i];
    pthread_mutex_unlock(&useLock);
    return n;
}
void col_use(Col *c)
{
    const uint64_t n = __atomic_load_n(&useTick, __ATOMIC_SEQ_CST);
    uint64_t was = __atomic_load_n(&c->lastUsed, __ATOMIC_SEQ_CST);
    // only up: a slow thread of an older search would take a newer one's mark away
    while (was < n && !__atomic_compare_exchange_n(&c->lastUsed, &was, n, 1, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST));
}
// Marks it, then whether what's flagged is loaded and stays: either this sees evicting or col_evict_unused sees the mark
LOCAL int col_have(Col *c, volatile int *flag)
{
    col_use(c);
    return !__atomic_load_n(&c->evicting, __ATOMIC_SEQ_CST) && __atomic_load_n(flag, __ATOMIC_ACQUIRE);
}
size_t arkstore_col_bytes(void)
{
    return __atomic_load_n(&colBytes, __ATOMIC_RELAXED);
}
size_t arkstore_col_budget(void)
{
    return __atomic_load_n(&colBudget, __ATOMIC_RELAXED);
}
void arkstore_col_counts(CacheCounts *out)
{
    out->hits = 0;
    out->misses = __atomic_load_n(&colLoads, __ATOMIC_RELAXED);
    out->evictions = __atomic_load_n(&colEvictions, __ATOMIC_RELAXED);
}
void arkstore_column_cache(size_t maxBytes)
{
    __atomic_store_n(&colBudget, maxBytes, __ATOMIC_RELAXED);
}
// Called with the segment's lock held
LOCAL void seg_mem(Seg *s, Col *c, ssize_t n)
{
    // the eviction and accounting read them without the lock
    __atomic_add_fetch(&s->memBytes, n, __ATOMIC_RELAXED);
    if (c) __atomic_add_fetch(&c->memBytes, n, __ATOMIC_RELAXED);
    if (n >= 0) __atomic_add_fetch(&colBytes, (size_t)n, __ATOMIC_RELAXED);
    else __atomic_sub_fetch(&colBytes, (size_t)-n, __ATOMIC_RELAXED);
}
// NULL with why when a blob of the segment can't be decompressed whole: out of the file, not zstd, or its checksum or
// size doesn't match
LOCAL void *blob_inflate(const Seg *s, uint64_t off, uint64_t len, uint64_t raw, const char **why)
{
    *why = NULL;
    if (off > s->mapLen || len > s->mapLen - off) {
        *why = "past the end of the file";
        return NULL;
    }
    void *p = malloc(raw ? raw : 1);
    if (!p) {
        *why = "out of memory";
        return NULL;
    }
    size_t n = ZSTD_decompress(p, raw, s->map + off, len);
    if (ZSTD_isError(n) || n != raw) {
        *why = ZSTD_isError(n) ? ZSTD_getErrorName(n) : "wrong size";
        free(p);
        return NULL;
    }
    return p;
}
// Marks the column damaged, and its segment so a search reports it; whether it already was
LOCAL int col_corrupt(Seg *s, Col *c)
{
    __atomic_store_n(&s->damaged, 1, __ATOMIC_RELEASE);
    return __atomic_exchange_n(&c->corrupt, 1, __ATOMIC_ACQ_REL);
}
LOCAL void *seg_inflate(Seg *s, Col *c, uint64_t off, uint64_t len, uint64_t raw)
{
    const char *why;
    void *p = blob_inflate(s, off, len, raw, &why);
    if (!p) {
        // a damaged column reads as missing, said once so it isn't silent
        if (!col_corrupt(s, c))
            fprintf(stderr, "arkstore: %s column %s can't be read (%s), arkstoretool verify checks every segment\n", s->path,
                    c->name, why);
        return NULL;
    }
    seg_mem(s, c, raw);
    return p;
}
/******************************************************************************/
// Decompresses every blob of the segment, keyword dictionary blocks too, without keeping them. Prints each that fails
// and returns how many.
LOCAL void col_drop(Col *c);
int seg_verify(Seg *s, FILE *out)
{
    int bad = 0;
    const char *why;
    for (int i = 0; i < s->ncols; i++) {
        Col *c = &s->cols[i];
        uint64_t blobs[3][3] = {{c->cOff, c->cLen, c->cRaw}, {c->vOff, c->vLen, c->vRaw}, {c->dOff, c->dLen, c->dRaw}};
        const char *what[3] = {"codes", "values", "dictionary"};
        for (int b = 0; b < 3; b++) {
            if (!blobs[b][1]) continue;
            void *p = blob_inflate(s, blobs[b][0], blobs[b][1], blobs[b][2], &why);
            if (!p) {
                fprintf(out, "%s column %s %s: %s\n", s->path, c->name, what[b], why);
                bad++;
                continue;
            }
            // a keyword dictionary is a directory of blocks, each its own frame
            if (b == 2 && (c->type == T_KEYWORD || c->type == T_RAW) && blobs[b][2] >= 4) {
                uint8_t *d = p, *end = d + blobs[b][2];
                uint32_t nb;
                memcpy(&nb, d, 4);
                d += 4;
                for (uint32_t k = 0; k < nb && d + 20 <= end; k++) {
                    uint64_t off;
                    uint32_t clen, rawLen, firstLen;
                    memcpy(&off, d, 8);
                    memcpy(&clen, d + 8, 4);
                    memcpy(&rawLen, d + 12, 4);
                    memcpy(&firstLen, d + 16, 4);
                    d += 20 + firstLen;
                    void *q = blob_inflate(s, off, clen, rawLen, &why);
                    if (!q) {
                        fprintf(out, "%s column %s dictionary block %u: %s\n", s->path, c->name, k, why);
                        bad++;
                    }
                    free(q);
                }
            }
            free(p);
        }
    }
    if (bad) return bad;
    // every column loaded through the checks a search makes, on a private copy so the shared one keeps nothing: a
    // footer from before its checksum can give counts the blobs don't fit, and a search would read it as missing
    char *dir = g_path_get_dirname(s->path), *name = g_path_get_basename(s->path), *err = NULL;
    Seg *own = seg_open(dir, name, NULL, &err);
    if (!own) {
        fprintf(out, "%s\n", err);
        free(err);
        bad++;
    }
    for (int i = 0; own && i < own->ncols; i++) {
        Col *c = &own->cols[i];
        if (!seg_load_col(own, c) || !seg_load_dict(own, c) || ((c->type == T_KEYWORD || c->type == T_RAW) && !col_kw_all(own, c))) {
            fprintf(out, "%s column %s doesn't hold together, its counts and blobs disagree\n", s->path, c->name);
            bad++;
        }
        col_drop(c);
    }
    if (own) seg_unref(own);
    g_free(dir);
    g_free(name);
    return bad;
}
/******************************************************************************/
LOCAL void triple(const CJ *a, uint64_t *off, uint64_t *len, uint64_t *raw)
{
    *off = *len = *raw = 0;
    if (!a || a->type != CJ_ARR || a->len != 3) return;
    *off = cj_int(a->child, 0);
    *len = cj_int(a->child->next, 0);
    *raw = cj_int(a->child->next->next, 0);
}
/******************************************************************************/
// The footer isn't checksummed, so the sizes it gives are checked against what reading the column needs: the codes
// and values bit packed and the dictionary arrays. NULL when they fit, else what's wrong.
LOCAL uint64_t packed_need(uint64_t n, int w)
{
    // a count no column can have is too big for any blob, rather than wrapping round to a small need
    if (n > ((uint64_t)1 << 40)) return UINT64_MAX;
    return ((n * w + 63) / 64 + 1) * 8;
}
LOCAL const char *col_check(const Seg *s, const Col *c)
{
    if (c->w > 64 || c->wc > 64) return "has a bad bit width";
    if (c->type < T_KEYWORD || c->type > T_RAW) return "has a bad type";
    if (c->flags & CF_MULTI) {
        if (c->cRaw < packed_need(s->rows, c->wc) || c->vRaw < packed_need(c->nvals, c->w)) return "is shorter than its rows";
    } else if (c->cRaw < packed_need(s->rows, c->w)) {
        return "is shorter than its rows";
    }
    if (c->ndict && c->type != T_KEYWORD && c->type != T_RAW && c->dRaw < (uint64_t)c->ndict * (c->type == T_IP ? 16 : 8))
        return "has a short dictionary";
    if (c->ndict && (c->type == T_KEYWORD || c->type == T_RAW) && c->dRaw < 4) return "has a short dictionary";
    if (strcmp(c->name, "_id") == 0 && (c->type != T_KEYWORD || (c->flags & CF_MULTI))) return "isn't a single keyword";
    return NULL;
}
/******************************************************************************/
// The footer's checksum, the last thing in it: FNV-1a over the footer before it, so any one byte changed is caught.
// Segments written before it have none and are read as before
#define FSUM_KEY ",\"fsum\":\""
#define FSUM_LEN (sizeof(FSUM_KEY) - 1 + 16 + 2)
uint64_t seg_footer_sum(const char *p, size_t len)
{
    uint64_t h = 0xcbf29ce484222325ULL;
    for (size_t i = 0; i < len; i++) {
        h ^= (uint8_t)p[i];
        h *= 0x100000001b3ULL;
    }
    return h;
}
LOCAL int footer_sum_ok(const char *foot, size_t flen)
{
    if (flen < FSUM_LEN + 2 || memcmp(foot + flen - FSUM_LEN, FSUM_KEY, sizeof(FSUM_KEY) - 1) != 0) {
        // no checksum: a segment from before it, unless the key is there somewhere else
        return memmem(foot, flen, "\"fsum\"", 6) == NULL;
    }
    char want[17];
    snprintf(want, sizeof(want), "%016llx", (unsigned long long)seg_footer_sum(foot, flen - FSUM_LEN));
    return memcmp(foot + flen - FSUM_LEN + sizeof(FSUM_KEY) - 1, want, 16) == 0 && memcmp(foot + flen - 2, "\"}", 2) == 0;
}
/******************************************************************************/
LOCAL void seg_read_sums(Seg *s);
Seg *seg_open(const char *dir, const char *name, int *notSeg, char **err)
{
    if (notSeg) *notSeg = 0;
    char path[4096];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        *err = arkstore_strerr("open %s: %s", path, strerror(errno));
        return NULL;
    }
    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_size < 32) {
        close(fd);
        *err = arkstore_strerr("%s is too short", path);
        return NULL;
    }
    uint8_t *map = mmap(NULL, st.st_size, PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    if (map == MAP_FAILED) {
        *err = arkstore_strerr("mmap %s: %s", path, strerror(errno));
        return NULL;
    }
    size_t size = st.st_size;
    uint64_t flen;
    memcpy(&flen, map + size - 16, 8);
    if (memcmp(map, "ARKSEG01", 8) != 0 || memcmp(map + size - 8, "ARKSEG01", 8) != 0 || flen > size - 24) {
        // another format from its first bytes, a file cut short or damaged is only this segment failing
        if (notSeg) *notSeg = memcmp(map, "ARKSEG01", 8) != 0;
        munmap(map, size);
        *err = arkstore_strerr("%s isn't an arkstore segment, format 01", path);
        return NULL;
    }
    if (!footer_sum_ok((char *)map + size - 16 - flen, flen)) {
        munmap(map, size);
        *err = arkstore_strerr("%s footer: its checksum doesn't match", path);
        return NULL;
    }
    Arena a = {0};
    const char *perr = NULL;
    CJ *foot = cj_parse(&a, (char *)map + size - 16 - flen, flen, &perr);
    if (foot && (foot->type != CJ_OBJ || (cj_get(foot, "cols") && cj_get(foot, "cols")->type != CJ_ARR))) {
        foot = NULL;
        perr = "cols isn't a list";
    }
    if (!foot) {
        munmap(map, size);
        arena_free(&a);
        *err = arkstore_strerr("%s footer: %s", path, perr);
        return NULL;
    }

    // rows is a uint32 everywhere it's used, and rows + 1 / rows + 63 must not wrap: a footer past that is damaged
    int64_t footRows = cj_int(cj_get(foot, "rows"), 0);
    if (footRows < 0 || footRows > INT32_MAX) {
        munmap(map, size);
        arena_free(&a);
        *err = arkstore_strerr("%s footer: rows %lld is out of range", path, (long long)footRows);
        return NULL;
    }
    Seg *s = calloc(1, sizeof(Seg));
    s->name = strdup(name);
    s->path = strdup(path);
    s->map = map;
    s->mapLen = size;
    s->rows = cj_int(cj_get(foot, "rows"), 0);
    s->minLast = cj_int(cj_get(foot, "minLast"), 0);
    s->maxLast = cj_int(cj_get(foot, "maxLast"), 0);
    s->refs = 1;
    s->idCol = -1;
    pthread_mutex_init(&s->lock, NULL);
    CJ *cols = cj_get(foot, "cols");
    s->ncols = cols ? cols->len : 0;
    s->cols = calloc(s->ncols ? s->ncols : 1, sizeof(Col));
    s->colByName = g_hash_table_new(ark_str_hash, g_str_equal);
    int i = 0;
    const char *bad = NULL;
    for (CJ *c = cols ? cols->child : NULL; c && !bad; c = c->next, i++) {
        Col *col = &s->cols[i];
        col->name = strdup(cj_str(cj_get(c, "n"), ""));
        // no type is a damaged column, not a keyword one: its dictionary would be read as the wrong kind
        col->type = cj_int(cj_get(c, "t"), -1);
        col->flags = cj_int(cj_get(c, "f"), 0);
        col->w = cj_int(cj_get(c, "w"), 0);
        col->wc = cj_int(cj_get(c, "wc"), 0);
        col->ndict = cj_int(cj_get(c, "nd"), 0);
        col->nvals = cj_int(cj_get(c, "nv"), 0);
        triple(cj_get(c, "d"), &col->dOff, &col->dLen, &col->dRaw);
        triple(cj_get(c, "c"), &col->cOff, &col->cLen, &col->cRaw);
        triple(cj_get(c, "v"), &col->vOff, &col->vLen, &col->vRaw);
        col->minI = cj_int(cj_get(c, "min"), 0);
        col->maxI = cj_int(cj_get(c, "max"), 0);
        col->minD = cj_num(cj_get(c, "min"), 0);
        col->maxD = cj_num(cj_get(c, "max"), 0);
        const CJ *sm = cj_get(c, "sum");
        if (sm) {
            col->sum = cj_num(sm, 0);
            col->hasSum = 1;
        }
        g_hash_table_insert(s->colByName, col->name, col);
        if (strcmp(col->name, "_id") == 0) s->idCol = i;
        if (!bad) bad = col_check(s, col);
    }
    arena_free(&a);
    if (bad) {
        *err = arkstore_strerr("%s footer: column %s %s", path, s->cols[i - 1].name, bad);
        seg_unref(s);
        return NULL;
    }
    seg_read_sums(s);
    return s;
}
/******************************************************************************/
// Sums a search worked out for a segment written before the footer had them, kept beside it as <segment>.sum lines
// of name, tab, sum: a segment never changes, so they hold for as long as it does.
LOCAL void seg_read_sums(Seg *s)
{
    char path[4200];
    snprintf(path, sizeof(path), "%s.sum", s->path);
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[1024];
    while (fgets(line, sizeof(line), f)) {
        char *tab = strchr(line, '\t');
        if (!tab) continue;
        *tab = 0;
        Col *c = g_hash_table_lookup(s->colByName, line);
        char *end = NULL;
        double d = strtod(tab + 1, &end);
        if (!c || c->hasSum || end == tab + 1 || (*end && *end != '\n')) continue;
        c->sum = d;
        c->hasSum = 1;
    }
    fclose(f);
}
void seg_save_sum(Seg *s, Col *c, double sum)
{
    static pthread_mutex_t sumLock = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&sumLock);
    if (!c->hasSum) {
        c->sum = sum;
        __atomic_store_n(&c->hasSum, 1, __ATOMIC_RELEASE);
        char path[4200];
        snprintf(path, sizeof(path), "%s.sum", s->path);
        // appended as one write, another process appending the same line twice does no harm. Never through a link,
        // and a name that would split a line isn't saved (seg_read_sums reads name<TAB>sum lines)
        int fd = strpbrk(c->name, "\t\n") ? -1 : open(path, O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW, 0660);
        if (fd >= 0) {
            char line[1024];
            int n = snprintf(line, sizeof(line), "%s\t%.17g\n", c->name, sum);
            if (n > 0 && n < (int)sizeof(line) && write(fd, line, n) != n) {
                // a partial line is skipped when read
            }
            close(fd);
        }
    }
    pthread_mutex_unlock(&sumLock);
}
/******************************************************************************/
LOCAL void col_drop(Col *c)
{
    free(c->codes);
    free(c->vals);
    free(c->offs);
    free(c->di);
    free(c->dd);
    free(c->dip);
    for (uint32_t b = 0; b < c->nblocks; b++) {
        free(c->blocks[b].first);
        free(c->blocks[b].raw);
    }
    free(c->blocks);
    free(c->docCounts);
    __atomic_store_n(&c->docCounts, NULL, __ATOMIC_RELEASE);
    free(c->codeBits);
    __atomic_store_n(&c->codeBits, NULL, __ATOMIC_RELEASE);
    free(c->all);
    __atomic_store_n(&c->all, NULL, __ATOMIC_RELEASE);
    c->codes = c->vals = NULL;
    c->offs = NULL;
    c->di = NULL;
    c->dd = NULL;
    c->dip = NULL;
    c->blocks = NULL;
    c->nblocks = 0;
    // a search about to look whether it's loaded reads these without the lock
    __atomic_store_n(&c->loaded, 0, __ATOMIC_RELEASE);
    __atomic_store_n(&c->dictLoaded, 0, __ATOMIC_RELEASE);
}
/******************************************************************************/
const uint64_t *col_code_bits(Seg *s, Col *c)
{
    uint64_t *cb = __atomic_load_n(&c->codeBits, __ATOMIC_ACQUIRE);
    if (cb) return cb;
    if (!c->loaded || !c->ndict || c->ndict > CODE_BITS_MAX) return NULL;
    size_t nw = (s->rows + 63) / 64;
    // a bit per code per row, not worth it past the codes' own size: protocol's 37 values were 4.6 bytes a row
    if ((size_t)c->ndict * nw * 8 > c->cRaw + c->vRaw) return NULL;
    pthread_mutex_lock(&s->lock);
    if (!c->codeBits) {
        cb = calloc((size_t)c->ndict * nw, sizeof(uint64_t));
        if (!(c->flags & CF_MULTI)) {
            for (uint32_t r = 0; r < s->rows; r++) {
                uint64_t v = bp_get(c->codes, c->w, r);
                if (v) cb[(v - 1) * nw + (r >> 6)] |= 1ULL << (r & 63);
            }
        } else {
            for (uint32_t r = 0, i = 0; r < s->rows; r++)
                for (uint32_t e = i + col_cnt(c, r); i < e; i++) {
                    uint32_t code = (uint32_t)bp_get(c->vals, c->w, i);
                    if (code < c->ndict) cb[(size_t)code * nw + (r >> 6)] |= 1ULL << (r & 63);
                }
        }
        seg_mem(s, c, sizeof(uint64_t) * c->ndict * nw);
        __atomic_store_n(&c->codeBits, cb, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&s->lock);
    return c->codeBits;
}
/******************************************************************************/
const uint32_t *col_doc_counts(Seg *s, Col *c)
{
    uint32_t *dc = __atomic_load_n(&c->docCounts, __ATOMIC_ACQUIRE);
    if (dc) return dc;
    if (!c->loaded || !c->ndict) return NULL;
    pthread_mutex_lock(&s->lock);
    if (!c->docCounts) {
        dc = calloc(c->ndict, sizeof(uint32_t));
        if (!(c->flags & CF_MULTI)) {
            for (uint32_t r = 0; r < s->rows; r++) {
                uint64_t v = bp_get(c->codes, c->w, r);
                if (v) dc[v - 1]++;
            }
        } else {
            // a doc counts once for a code it has more than once
            uint32_t *stamp = calloc(c->ndict, sizeof(uint32_t));
            for (uint32_t r = 0, i = 0; r < s->rows; r++) {
                uint32_t n = col_cnt(c, r);
                if (n == 1) {
                    uint32_t code = (uint32_t)bp_get(c->vals, c->w, i++);
                    if (code < c->ndict) dc[code]++;
                    continue;
                }
                for (uint32_t e = i + n; i < e; i++) {
                    uint32_t code = (uint32_t)bp_get(c->vals, c->w, i);
                    if (code >= c->ndict || stamp[code] == r + 1) continue;
                    stamp[code] = r + 1;
                    dc[code]++;
                }
            }
            free(stamp);
        }
        seg_mem(s, c, sizeof(uint32_t) * c->ndict);
        __atomic_store_n(&c->docCounts, dc, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&s->lock);
    return __atomic_load_n(&c->docCounts, __ATOMIC_ACQUIRE);
}
/******************************************************************************/
// Under the segment's lock
LOCAL size_t col_free(Seg *s, Col *c)
{
    col_drop(c);
    size_t had = __atomic_exchange_n(&c->memBytes, 0, __ATOMIC_RELAXED);
    __atomic_sub_fetch(&s->memBytes, had, __ATOMIC_RELAXED);
    __atomic_sub_fetch(&colBytes, had, __ATOMIC_RELAXED);
    return had;
}
void col_done(Seg *s, Col *c)
{
    pthread_mutex_lock(&s->lock);
    col_free(s, c);
    pthread_mutex_unlock(&s->lock);
}
// Frees a decompressed column, it loads again on its next use. The caller makes sure no search has the segment.
void col_evict(Seg *s, Col *c)
{
    pthread_mutex_lock(&s->lock);
    if (col_free(s, c)) __atomic_add_fetch(&colEvictions, 1, __ATOMIC_RELAXED);
    pthread_mutex_unlock(&s->lock);
}
// The same when searches do have the segment, all of them numbered before or higher, unless one uses the column. 1 when freed
int col_evict_unused(Seg *s, Col *c, uint64_t before)
{
    pthread_mutex_lock(&s->lock);
    __atomic_store_n(&c->evicting, 1, __ATOMIC_SEQ_CST);
    const int unused = __atomic_load_n(&c->lastUsed, __ATOMIC_SEQ_CST) < before;
    if (unused && col_free(s, c)) __atomic_add_fetch(&colEvictions, 1, __ATOMIC_RELAXED);
    __atomic_store_n(&c->evicting, 0, __ATOMIC_SEQ_CST);
    pthread_mutex_unlock(&s->lock);
    return unused;
}
/******************************************************************************/
void seg_evict(Seg *s)
{
    pthread_mutex_lock(&s->lock);
    for (int i = 0; i < s->ncols; i++) {
        col_drop(&s->cols[i]);
        if (__atomic_exchange_n(&s->cols[i].memBytes, 0, __ATOMIC_RELAXED)) __atomic_add_fetch(&colEvictions, 1, __ATOMIC_RELAXED);
    }
    free(s->idRow);
    __atomic_store_n(&s->idRow, NULL, __ATOMIC_RELEASE);
    __atomic_sub_fetch(&colBytes, __atomic_exchange_n(&s->memBytes, 0, __ATOMIC_RELAXED), __ATOMIC_RELAXED);
    pthread_mutex_unlock(&s->lock);
}
/******************************************************************************/
void seg_unref(Seg *s)
{
    if (!s || __atomic_sub_fetch(&s->refs, 1, __ATOMIC_ACQ_REL) > 0) return;
    for (int i = 0; i < s->ncols; i++) {
        Col *c = &s->cols[i];
        free(c->name);
        col_drop(c);
    }
    __atomic_sub_fetch(&colBytes, s->memBytes, __ATOMIC_RELAXED);
    free(s->idRow);
    free(s->cols);
    g_hash_table_destroy(s->colByName);
    munmap(s->map, s->mapLen);
    pthread_mutex_destroy(&s->lock);
    free(s->name);
    free(s->path);
    free(s);
}
/******************************************************************************/
Col *seg_col(Seg *s, const char *name)
{
    return g_hash_table_lookup(s->colByName, name);
}
/******************************************************************************/
int seg_load_col(Seg *s, Col *c)
{
    if (col_have(c, &c->loaded)) return 1;
    pthread_mutex_lock(&s->lock);
    if (!c->loaded) {
        // a damaged column isn't tried again, it reads as missing
        if (!c->corrupt) c->codes = seg_inflate(s, c, c->cOff, c->cLen, c->cRaw);
        if (c->codes) __atomic_add_fetch(&colLoads, 1, __ATOMIC_RELAXED);
        if (c->codes && (c->flags & CF_MULTI)) {
            c->vals = seg_inflate(s, c, c->vOff, c->vLen, c->vRaw);
            if (c->vals) {
                c->offs = malloc(col_offs_bytes(c, s->rows));
                const uint32_t nb = col_blocks(c, s->rows), per = 1U << col_block_shift(c);
                uint64_t pos = 0;
                for (uint32_t b = 0; b < nb; b++) {
                    c->offs[b] = pos;
                    const uint32_t left = s->rows - b * per;
                    pos += col_block_sum(c, b, left < per ? left : per);
                }
                c->offs[nb] = pos;
                seg_mem(s, c, col_offs_bytes(c, s->rows));
                if (pos > c->nvals) {
                    if (!col_corrupt(s, c))
                        fprintf(stderr, "arkstore: %s column %s has more values than it holds, arkstoretool verify checks every segment\n", s->path, c->name);
                }
            }
        }
        // every code names a dictionary entry, a damaged footer's ndict would otherwise read and write past it
        if (c->codes && (!(c->flags & CF_MULTI) || c->vals) && !c->corrupt && !c->checked) {
            int over = 0;
            if (c->flags & CF_MULTI) {
                for (uint64_t i = 0, n = c->offs[col_blocks(c, s->rows)]; i < n && !over; i++)
                    over = bp_get(c->vals, c->w, i) >= c->ndict;
            } else {
                for (uint32_t r = 0; r < s->rows && !over; r++)
                    over = bp_get(c->codes, c->w, r) > c->ndict;
            }
            c->checked = !over;
            if (over && !col_corrupt(s, c))
                fprintf(stderr, "arkstore: %s column %s has codes past its dictionary, arkstoretool verify checks every segment\n", s->path, c->name);
        }
        if (c->codes && (!(c->flags & CF_MULTI) || c->vals) && !c->corrupt) {
            __atomic_store_n(&c->loaded, 1, __ATOMIC_RELEASE);
        } else {
            // give back whatever part did load, the dictionary is apart
            if (c->codes) seg_mem(s, c, -(ssize_t)c->cRaw);
            if (c->vals) seg_mem(s, c, -(ssize_t)c->vRaw);
            if (c->offs) seg_mem(s, c, -(ssize_t)col_offs_bytes(c, s->rows));
            free(c->codes);
            free(c->vals);
            free(c->offs);
            c->codes = c->vals = NULL;
            c->offs = NULL;
        }
    }
    pthread_mutex_unlock(&s->lock);
    return c->loaded;
}
/******************************************************************************/
int seg_load_dict(Seg *s, Col *c)
{
    if (col_have(c, &c->dictLoaded)) return 1;
    pthread_mutex_lock(&s->lock);
    if (!c->dictLoaded) {
        int ok = 1;
        if (c->type == T_KEYWORD || c->type == T_RAW) {
            uint8_t *dir = c->corrupt ? NULL : seg_inflate(s, c, c->dOff, c->dLen, c->dRaw);
            if (dir && c->dRaw >= 4) {
                uint8_t *p = dir, *end = dir + c->dRaw;
                memcpy(&c->nblocks, p, 4);
                p += 4;
                // in 64 bits: an ndict near 2^32 would wrap the expected count to 0 and pass with no blocks
                if (c->nblocks > (c->dRaw - 4) / 20 || (uint64_t)c->nblocks != ((uint64_t)c->ndict + KBLOCK - 1) / KBLOCK) c->nblocks = 0, ok = 0;
                c->blocks = calloc(c->nblocks ? c->nblocks : 1, sizeof(KBlock));
                for (uint32_t b = 0; b < c->nblocks; b++) {
                    KBlock *kb = &c->blocks[b];
                    if (end - p < 20) {
                        c->nblocks = b, ok = 0;
                        break;
                    }
                    memcpy(&kb->off, p, 8);
                    memcpy(&kb->clen, p + 8, 4);
                    memcpy(&kb->rawLen, p + 12, 4);
                    memcpy(&kb->firstLen, p + 16, 4);
                    p += 20;
                    if ((uint64_t)(end - p) < kb->firstLen) {
                        c->nblocks = b, ok = 0;
                        break;
                    }
                    kb->first = malloc(kb->firstLen + 1);
                    memcpy(kb->first, p, kb->firstLen);
                    kb->first[kb->firstLen] = 0;
                    p += kb->firstLen;
                    seg_mem(s, c, kb->firstLen + 1);
                }
                seg_mem(s, c, sizeof(KBlock) * (c->nblocks ? c->nblocks : 1));
                seg_mem(s, c, -(ssize_t)c->dRaw);
                free(dir);
                if (!ok && !col_corrupt(s, c))
                    fprintf(stderr, "arkstore: %s column %s has a bad dictionary, arkstoretool verify checks every segment\n", s->path, c->name);
            } else {
                if (dir) {
                    seg_mem(s, c, -(ssize_t)c->dRaw);
                    free(dir);
                }
                ok = 0;
            }
        } else if (c->type == T_IP) {
            ok = (c->dip = c->corrupt ? NULL : seg_inflate(s, c, c->dOff, c->dLen, c->dRaw)) != NULL || c->ndict == 0;
        } else if (c->type == T_DBL) {
            ok = (c->dd = c->corrupt ? NULL : seg_inflate(s, c, c->dOff, c->dLen, c->dRaw)) != NULL || c->ndict == 0;
            // ranges and histograms take the first and last as the lowest and highest
            for (uint32_t i = 0; ok && c->dd && i < c->ndict; i++)
                if (isnan(c->dd[i]) || (i && c->dd[i] < c->dd[i - 1])) ok = 0;
        } else {
            c->di = c->corrupt ? NULL : seg_inflate(s, c, c->dOff, c->dLen, c->dRaw);
            ok = c->di != NULL || c->ndict == 0;
            // deltas from the one before, wrapping like the writer's; the values come out sorted and distinct, a
            // histogram sizes its buckets from the first and last
            for (uint32_t i = 1; ok && c->di && i < c->ndict; i++) {
                c->di[i] = (int64_t)((uint64_t)c->di[i] + (uint64_t)c->di[i - 1]);
                if (c->di[i] <= c->di[i - 1]) ok = 0;
            }
        }
        if (!ok && c->ndict && c->type != T_KEYWORD && c->type != T_RAW) {
            // let go of what was read, the column stays unloaded and corrupt
            void **d = c->type == T_IP ? (void **)&c->dip : c->type == T_DBL ? (void **)&c->dd : (void **)&c->di;
            if (*d) {
                free(*d);
                *d = NULL;
                seg_mem(s, c, -(ssize_t)c->dRaw);
            }
            if (!col_corrupt(s, c))
                fprintf(stderr, "arkstore: %s column %s has a bad dictionary, arkstoretool verify checks every segment\n", s->path, c->name);
        }
        if (ok)
            __atomic_store_n(&c->dictLoaded, 1, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&s->lock);
    return c->dictLoaded;
}
/******************************************************************************/
LOCAL char *kblock(Seg *s, Col *c, uint32_t b)
{
    KBlock *kb = &c->blocks[b];
    char *raw = __atomic_load_n(&kb->raw, __ATOMIC_ACQUIRE);
    if (raw) return raw;
    // a damaged block is read and logged once
    if (__atomic_load_n(&kb->bad, __ATOMIC_ACQUIRE)) return NULL;
    pthread_mutex_lock(&s->lock);
    if (!kb->raw && !kb->bad) {
        char *p = seg_inflate(s, c, kb->off, kb->clen, kb->rawLen);
        // its count and offsets must fit what it holds, else a read would go past it
        uint32_t want = c->ndict - b * KBLOCK < KBLOCK ? c->ndict - b * KBLOCK : KBLOCK, n = 0;
        int ok = p && kb->rawLen >= 4;
        if (ok) memcpy(&n, p, 4);
        ok = ok && n == want && (uint64_t)4 + 4 * ((uint64_t)n + 1) <= kb->rawLen;
        if (ok) {
            uint32_t *offs = (uint32_t *)(p + 4), room = kb->rawLen - 4 - 4 * (n + 1);
            for (uint32_t i = 0; ok && i < n; i++)
                ok = offs[i] <= offs[i + 1];
            ok = ok && offs[0] == 0 && offs[n] <= room;
        }
        if (p && !ok) {
            seg_mem(s, c, -(ssize_t)kb->rawLen);
            free(p);
            p = NULL;
            fprintf(stderr, "arkstore: %s column %s has a bad dictionary block, arkstoretool verify checks every segment\n", s->path, c->name);
        }
        // seg_inflate logged one that wouldn't inflate
        if (!p) {
            col_corrupt(s, c);
            __atomic_store_n(&kb->bad, 1, __ATOMIC_RELEASE);
        }
        __atomic_store_n(&kb->raw, p, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&s->lock);
    return kb->raw;
}
/******************************************************************************/
// Every dictionary block of a keyword column readable, so a copy never takes a damaged one as empty strings
int col_kw_all(Seg *s, Col *c)
{
    if (!seg_load_dict(s, c)) return 0;
    for (uint32_t b = 0; b < c->nblocks; b++)
        if (!kblock(s, c, b)) return 0;
    return 1;
}
/******************************************************************************/
const char *col_kw(Seg *s, Col *c, uint32_t code, uint32_t *len)
{
    if (!seg_load_dict(s, c) || code >= c->ndict) {
        *len = 0;
        return "";
    }
    char *raw = kblock(s, c, code / KBLOCK);
    if (!raw) {
        *len = 0;
        return "";
    }
    uint32_t i = code % KBLOCK;
    uint32_t n;
    memcpy(&n, raw, 4);
    uint32_t *offs = (uint32_t *)(raw + 4);
    *len = offs[i + 1] - offs[i];
    return raw + 4 + 4 * (n + 1) + offs[i];
}
/******************************************************************************/
LOCAL int key_cmp(const char *a, uint32_t al, const char *b, uint32_t bl)
{
    uint32_t n = al < bl ? al : bl;
    int c = memcmp(a, b, n);
    if (c) return c;
    return al < bl ? -1 : al > bl;
}
/******************************************************************************/
uint32_t col_kw_lower(Seg *s, Col *c, const char *key, uint32_t len)
{
    if (!seg_load_dict(s, c) || c->nblocks == 0) return 0;
    // The last block whose first key <= key
    uint32_t lo = 0, hi = c->nblocks;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        if (key_cmp(c->blocks[mid].first, c->blocks[mid].firstLen, key, len) <= 0) lo = mid + 1;
        else hi = mid;
    }
    if (lo == 0) return 0;
    uint32_t b = lo - 1;
    char *raw = kblock(s, c, b);
    if (!raw) return c->ndict;
    uint32_t n;
    memcpy(&n, raw, 4);
    uint32_t *offs = (uint32_t *)(raw + 4);
    const char *data = raw + 4 + 4 * (n + 1);
    lo = 0;
    hi = n;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        if (key_cmp(data + offs[mid], offs[mid + 1] - offs[mid], key, len) < 0) lo = mid + 1;
        else hi = mid;
    }
    return b * KBLOCK + lo;
}
/******************************************************************************/
uint32_t col_ip_lower(Col *c, const uint8_t *ip)
{
    uint32_t lo = 0, hi = c->ndict;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        if (memcmp(c->dip + (size_t)mid * 16, ip, 16) < 0) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}
/******************************************************************************/
uint32_t col_int_lower(Col *c, int64_t v)
{
    uint32_t lo = 0, hi = c->ndict;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        if (c->di[mid] < v) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}
/******************************************************************************/
uint32_t col_dbl_lower(Col *c, double v)
{
    uint32_t lo = 0, hi = c->ndict;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        if (c->dd[mid] < v) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}
/******************************************************************************/
uint32_t col_row(Col *c, uint32_t row, uint32_t *codes, uint32_t max, int *isArray, int *present)
{
    if (!(c->flags & CF_MULTI)) {
        uint64_t v = bp_get(c->codes, c->w, row);
        *isArray = 0;
        *present = v != 0;
        if (!v) return 0;
        codes[0] = v - 1;
        return 1;
    }
    uint32_t cnt = bp_get(c->codes, c->wc, row);
    *present = cnt != CNT_MISSING;
    *isArray = cnt >= 2;
    uint32_t n = cnt_vals(cnt);
    if (!n) return 0;
    uint32_t start = col_off(c, row);
    if (n > max) n = max;
    for (uint32_t i = 0; i < n; i++)
        codes[i] = bp_get(c->vals, c->w, start + i);
    return n;
}
/******************************************************************************/
void col_write_value(Seg *s, Col *c, uint32_t code, CBuf *b)
{
    switch (c->type) {
    case T_KEYWORD: {
        uint32_t len;
        const char *k = col_kw(s, c, code, &len);
        cb_str(b, k, len);
        break;
    }
    case T_RAW: {
        // written again from its parse, not copied: a fragment from a damaged or planted segment that isn't one JSON
        // value would otherwise become part of the answer's JSON, or a line of its own in an export's bulk
        uint32_t len;
        const char *k = col_kw(s, c, code, &len);
        Arena a = {0};
        CJ *v = k ? cj_parse(&a, k, len, NULL) : NULL;
        if (v) cb_cj(b, v);
        else cb_puts(b, "null");
        arena_free(&a);
        break;
    }
    case T_INT:
        cb_int(b, c->di[code]);
        break;
    case T_BOOL:
        cb_puts(b, c->di[code] ? "true" : "false");
        break;
    case T_DBL:
        cb_dbl(b, c->dd[code]);
        break;
    case T_IP: {
        char tmp[64];
        ip_format(c->dip + (size_t)code * 16, tmp, sizeof(tmp));
        cb_str(b, tmp, strlen(tmp));
        break;
    }
    }
}
/******************************************************************************/
int64_t seg_find_id(Seg *s, const char *id, uint32_t len)
{
    if (s->idCol < 0) return -1;
    Col *c = &s->cols[s->idCol];
    if (!seg_load_dict(s, c)) return -1;
    uint32_t code = col_kw_lower(s, c, id, len);
    if (code >= c->ndict) return -1;
    uint32_t klen;
    const char *k = col_kw(s, c, code, &klen);
    if (klen != len || memcmp(k, id, len) != 0) return -1;
    if (!__atomic_load_n(&s->idRow, __ATOMIC_ACQUIRE)) {
        if (!seg_load_col(s, c)) return -1;
        uint32_t *idRow = malloc(sizeof(uint32_t) * (c->ndict ? c->ndict : 1));
        memset(idRow, 0xff, sizeof(uint32_t) * c->ndict);
        uint32_t codes[4];
        for (uint32_t r = 0; r < s->rows; r++) {
            int isArray, present;
            uint32_t n = col_row(c, r, codes, 4, &isArray, &present);
            if (n) idRow[codes[0]] = r;
        }
        pthread_mutex_lock(&s->lock);
        if (!s->idRow) {
            __atomic_store_n(&s->idRow, idRow, __ATOMIC_RELEASE);
            seg_mem(s, NULL, sizeof(uint32_t) * c->ndict);
            idRow = NULL;
        }
        pthread_mutex_unlock(&s->lock);
        free(idRow);
    }
    uint32_t row = __atomic_load_n(&s->idRow, __ATOMIC_ACQUIRE)[code];
    return row == 0xffffffff ? -1 : (int64_t)row;
}
