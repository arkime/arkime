/* arkstore_search.c -- searches: the viewer's query tree to row bitsets, sorted hits with their _source rebuilt from
 * the columns and the overlay, ES aggregations, and the viewer's changes to docs
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkstore_int.h"
#include <math.h>
#include <time.h>

#define MAX_SORT 4
#define MAX_ROW_VALUES 65536

/******************************************************************************/
// Context and bitsets
/******************************************************************************/
typedef struct {
    Seg        *s;
    Ov         *ov;
    const char *index;
    Index      *ix;       // held by the search's ixs
} SR;

typedef struct {
    ArkstoreDb *db;
    SR        *srs;
    int        nsr;
    GPtrArray *snaps;     // GPtrArray of segs per index, freed with its ov
    GPtrArray *ovs;
    GPtrArray *ixs;       // a ref to each index searched
    Arena      a;
    char      *err;
    int        status;
    uint32_t  *codes;     // scratch, MAX_ROW_VALUES
    uint32_t  *codes2;
    const int *cancel;    // set non zero by another thread to stop the search, checked per segment and bucket
    GArray   **subRows;   // a bucket's rows in each segment, the same rows as the sub aggs' parent bits, for the next run_aggs
    int        inTask;    // a copy running in a pool thread, which doesn't start more bucket tasks
    int        big;       // its columns are more than the column cache: one at a time, each segment's freed when done
    uint64_t    use;       // its number while it has segments
    int         noCut;     // use no cut roll-ups (part_cut) nor nested parts
    int         again;     // one of them couldn't answer, so the search is run again with noCut
    int        aggDepth;  // 1 in a top aggregation, more in its sub aggregations
    int        missing;   // listed segments that wouldn't open, reported as failed shards
    int        staleOv;   // an older overlay will do, arkstore_update's check
    int        withDeleted; // the request's "deleted": true, deleted docs match too (a sync asking which ids it has)
    int        ovWasStale; // and one was used
    const uint8_t *need;  // the segments whose rows the search needs, the segment cache has the others', NULL for every one
    int        partHits, partMisses;   // the segment cache's at the last look, one that waited looks more than once
    GHashTable *srcWant;  // a name -> whether _source wants it, each name's patterns matched once per search
} Ctx;

typedef uint64_t *Bits;

static inline size_t nwords(uint32_t rows)
{
    return (rows + 63) / 64;
}
// The two words after the bits are the range of words that can have bits. A query's bits are zero outside it,
// a bucket's (rows_bits) are undefined there, so every read goes through the range.
#define BITS_LO(b, rows) (b)[nwords(rows)]
#define BITS_HI(b, rows) (b)[nwords(rows) + 1]

LOCAL Bits bits_new(uint32_t rows, int fill)
{
    size_t n = nwords(rows);
    Bits b = malloc(8 * (n + 2));
    memset(b, fill ? 0xff : 0, 8 * n);
    if (fill && (rows & 63))
        b[n - 1] = (1ULL << (rows & 63)) - 1;
    b[n] = 0;
    b[n + 1] = n;
    return b;
}
// Shrinks the range to the words that have bits, only for bits that aren't written after
LOCAL void bits_narrow(Bits b, uint32_t rows)
{
    size_t lo = BITS_LO(b, rows), hi = BITS_HI(b, rows);
    while (lo < hi && !b[lo]) lo++;
    while (hi > lo && !b[hi - 1]) hi--;
    BITS_LO(b, rows) = lo;
    BITS_HI(b, rows) = hi;
}
// Bits from rows in ascending order, only the words in its range are written
LOCAL Bits rows_bits(const GArray *ra, uint32_t rows)
{
    size_t n = nwords(rows);
    Bits b = malloc(8 * (n + 2));
    b[n] = b[n + 1] = 0;
    if (!ra || ra->len == 0)
        return b;
    const uint32_t *r = (const uint32_t *)ra->data;
    size_t lo = r[0] >> 6, hi = (r[ra->len - 1] >> 6) + 1;
    memset(b + lo, 0, 8 * (hi - lo));
    for (guint i = 0; i < ra->len; i++)
        b[r[i] >> 6] |= 1ULL << (r[i] & 63);
    b[n] = lo;
    b[n + 1] = hi;
    return b;
}
// Zeroes the words outside the range and makes it the whole segment, so the bits can be written anywhere
LOCAL void bits_widen(Bits b, uint32_t rows)
{
    size_t n = nwords(rows), lo = b[n], hi = b[n + 1];
    memset(b, 0, 8 * lo);
    memset(b + hi, 0, 8 * (n - hi));
    b[n] = 0;
    b[n + 1] = n;
}
// A growing list of rows, a row added twice in a row is kept once
typedef struct {
    uint32_t *v;
    uint32_t  n, cap;
} RowVec;
static inline void rowvec_add(RowVec *rv, uint32_t r)
{
    if (rv->n && rv->v[rv->n - 1] == r) return;
    if (rv->n == rv->cap) {
        rv->cap = rv->cap ? rv->cap * 2 : 64;
        rv->v = realloc(rv->v, sizeof(uint32_t) * rv->cap);
    }
    rv->v[rv->n++] = r;
}
static inline void rows_add(GArray **ra, uint32_t r)
{
    if (!*ra) *ra = g_array_new(FALSE, FALSE, sizeof(uint32_t));
    else if ((*ra)->len && g_array_index(*ra, uint32_t, (*ra)->len - 1) == r) return;
    g_array_append_val(*ra, r);
}
static inline void bits_set(Bits b, uint32_t i)
{
    b[i >> 6] |= 1ULL << (i & 63);
}
static inline void bits_clear(Bits b, uint32_t i)
{
    b[i >> 6] &= ~(1ULL << (i & 63));
}
// bit_get for bits that may be a bucket's
static inline int bit_in(const Bits b, uint32_t rows, uint32_t i)
{
    size_t w = i >> 6;
    return w >= BITS_LO(b, rows) && w < BITS_HI(b, rows) && ((b[w] >> (i & 63)) & 1);
}
LOCAL uint64_t bits_count(const Bits b, uint32_t rows)
{
    uint64_t n = 0;
    for (size_t i = BITS_LO(b, rows); i < BITS_HI(b, rows); i++)
        n += ark_popcount(b[i]);
    return n;
}
// How many of rows [a, z) are in b
LOCAL uint64_t bits_count_range(const Bits b, uint32_t rows, uint32_t a, uint32_t z)
{
    if (a >= z) return 0;
    size_t lo = BITS_LO(b, rows), hi = BITS_HI(b, rows);
    size_t first = a >> 6, last = (z - 1) >> 6;
    size_t wa = first < lo ? lo : first, wz = last + 1 > hi ? hi : last + 1;
    uint64_t n = 0;
    for (size_t w = wa; w < wz; w++) {
        uint64_t m = b[w];
        if (w == first) m &= ~0ULL << (a & 63);
        if (w == last && (z & 63)) m &= (1ULL << (z & 63)) - 1;
        n += ark_popcount(m);
    }
    return n;
}
// Every row of the segment is in, an aggregation can use its columns' doc counts instead of the rows
LOCAL int bits_full(Bits b, uint32_t rows)
{
    return b && bits_count(b, rows) == rows;
}
LOCAL int bits_any(const Bits b, uint32_t rows)
{
    for (size_t i = BITS_LO(b, rows); i < BITS_HI(b, rows); i++)
        if (b[i]) return 1;
    return 0;
}
// The rows of ra when it's given, else of b
#define FOR_PROWS(b, rows, ra, r) \
    for (size_t _w = (ra) ? 0 : BITS_LO(b, rows), _we = (ra) ? (ra)->len : BITS_HI(b, rows); _w < _we; _w++) \
        for (uint64_t _m = (ra) ? 1 : (b)[_w]; _m; _m &= _m - 1) \
            for (uint32_t r = (ra) ? g_array_index((ra), uint32_t, _w) : _w * 64 + __builtin_ctzll(_m), _once = 1; _once; _once = 0)
#define FOR_BITS(b, rows, r) \
    for (size_t _w = BITS_LO(b, rows), _we = BITS_HI(b, rows); _w < _we; _w++) \
        for (uint64_t _m = (b)[_w]; _m; _m &= _m - 1) \
            for (uint32_t r = _w * 64 + __builtin_ctzll(_m), _once = 1; _once; _once = 0)

LOCAL void ctx_error(Ctx *ctx, int status, const char *fmt, ...)
{
    if (ctx->err) return;
    va_list ap;
    va_start(ap, fmt);
    if (vasprintf(&ctx->err, fmt, ap) < 0) ctx->err = strdup("error");
    va_end(ap);
    ctx->status = status;
}

// False once the search failed or was cancelled, the loops over segments and buckets stop on it
LOCAL int ctx_live(Ctx *ctx)
{
    if (ctx->err) return 0;
    if (ctx->cancel && __atomic_load_n(ctx->cancel, __ATOMIC_RELAXED)) {
        ctx_error(ctx, 499, "search cancelled");
        return 0;
    }
    return 1;
}
// A search done with a segment while the cache is over its budget frees the segment's columns, unless another search
// has the segment too, so a big one holds a few segments' columns at a time instead of every one it reads. Not inside a sub aggregation or a pool task, where
// the caller may still point into them.
LOCAL void seg_done(Ctx *ctx, SR *sr)
{
    if (ctx->aggDepth > 1 || ctx->inTask) return;
    size_t budget = arkstore_col_budget();
    if (!budget || arkstore_col_bytes() <= budget) return;
    arkstore_release_seg(sr->ix, sr->s);
}

/******************************************************************************/
// Values as text, for keyword matching of any column type
/******************************************************************************/
LOCAL void cj_text(const CJ *v, CBuf *b)
{
    b->len = 0;
    if (b->p) b->p[0] = 0;
    if (!v) return;
    switch (v->type) {
    case CJ_STR: cb_putn(b, v->s, v->len); break;
    case CJ_NUM: if (v->isInt) cb_int(b, v->i); else cb_dbl(b, v->d); break;
    case CJ_TRUE: cb_puts(b, "true"); break;
    case CJ_FALSE: cb_puts(b, "false"); break;
    default: cb_putn(b, "", 0);
    }
}
/******************************************************************************/
// A dictionary code's value as plain text, no quotes
LOCAL void dict_text(Seg *s, Col *c, uint32_t code, CBuf *b)
{
    b->len = 0;
    switch (c->type) {
    case T_KEYWORD:
    case T_RAW: {
        uint32_t len;
        const char *k = col_kw(s, c, code, &len);
        cb_putn(b, k, len);
        break;
    }
    case T_INT: cb_int(b, c->di[code]); break;
    case T_BOOL: cb_puts(b, c->di[code] ? "true" : "false"); break;
    case T_DBL: cb_dbl(b, c->dd[code]); break;
    case T_IP: {
        char tmp[64];
        ip_format(c->dip + (size_t)code * 16, tmp, sizeof(tmp));
        cb_puts(b, tmp);
        break;
    }
    }
    cb_need(b, 0);
    b->p[b->len] = 0;
}

/******************************************************************************/
// Patterns
/******************************************************************************/
// ES wildcard, * any run and ? one character, \ escapes
LOCAL int glob_match(const char *p, const char *pe, const char *s, const char *se)
{
    const char *starP = NULL, *starS = NULL;
    while (s < se) {
        if (p < pe && *p == '\\' && p + 1 < pe) {
            if (p[1] == *s) { p += 2; s++; continue; }
        } else if (p < pe && *p == '?') {
            p++;
            s++;
            // a whole utf8 character
            while (s < se && (*(const unsigned char *)s & 0xc0) == 0x80) s++;
            continue;
        } else if (p < pe && *p == '*') {
            starP = ++p;
            starS = s;
            continue;
        } else if (p < pe && *p == *s) {
            p++;
            s++;
            continue;
        }
        if (!starP) return 0;
        p = starP;
        s = ++starS;
    }
    while (p < pe && *p == '*') p++;
    return p == pe;
}
/******************************************************************************/

/******************************************************************************/
// Matchers: which dictionary codes of a column a leaf matches
/******************************************************************************/
enum { M_NONE, M_EXISTS, M_RANGE, M_SET };

typedef struct {
    int       kind;
    uint32_t  lo, hi;    // [lo, hi)
    uint64_t *set;       // ndict bits
} Matcher;

static inline int m_test(const Matcher *m, uint32_t code)
{
    if (m->kind == M_RANGE) return code >= m->lo && code < m->hi;
    if (m->kind == M_SET) return (m->set[code >> 6] >> (code & 63)) & 1;
    return m->kind == M_EXISTS;
}
// Matches every code
LOCAL int m_full(const Matcher *m, uint32_t ndict)
{
    if (m->kind == M_EXISTS) return 1;
    if (m->kind == M_RANGE) return m->lo == 0 && m->hi >= ndict;
    if (m->kind == M_SET) {
        for (uint32_t i = 0; i < ndict / 64; i++)
            if (m->set[i] != ~0ULL) return 0;
        return !(ndict & 63) || (m->set[ndict / 64] & ((1ULL << (ndict & 63)) - 1)) == ((1ULL << (ndict & 63)) - 1);
    }
    return 0;
}
// Matches no code
LOCAL int m_empty(const Matcher *m, uint32_t ndict)
{
    if (m->kind == M_NONE) return 1;
    if (m->kind == M_RANGE) return m->lo >= m->hi;
    if (m->kind == M_SET) {
        for (uint32_t i = 0; i < (ndict + 63) / 64; i++)
            if (m->set[i]) return 0;
        return 1;
    }
    return 0;
}
// Every row matches without reading the codes: each row has one value and the matcher takes every value,
// like a time range that covers the whole segment
LOCAL int m_all_rows(const Matcher *m, const Seg *s, const Col *c)
{
    return m_full(m, c->ndict) && !(c->flags & CF_MULTI) && c->nvals == s->rows;
}
/******************************************************************************/
LOCAL int is_numeric(Col *c)
{
    return c->type == T_INT || c->type == T_BOOL || c->type == T_DBL;
}
/******************************************************************************/
// A number from a query, whole ones kept exact: past 2^53 a double can't tell neighbors apart
typedef struct {
    int     isInt;
    int64_t i;
    double  d;
} NumV;
// decimal text only, so "nan", "inf" and "0x4d2" aren't numbers, as in ES
LOCAL int num_text(const char *s, NumV *n)
{
    if (!*s) return 0;
    for (const char *p = s; *p; p++)
        if (!strchr("0123456789+-.eE", *p)) return 0;
    char *end;
    errno = 0;
    long long i = strtoll(s, &end, 10);
    if (*end == 0 && errno == 0) {
        *n = (NumV){1, i, (double)i};
        return 1;
    }
    double d = strtod(s, &end);
    if (*end || !isfinite(d)) return 0;
    *n = (NumV){0, 0, d};
    return 1;
}
LOCAL int value_num(const CJ *v, NumV *n)
{
    if (!v) return 0;
    if (v->type == CJ_NUM) {
        if (v->isInt) *n = (NumV){1, v->i, (double)v->i};
        else *n = (NumV){0, 0, v->d};
        return 1;
    }
    if (v->type == CJ_TRUE) { *n = (NumV){1, 1, 1}; return 1; }
    if (v->type == CJ_FALSE) { *n = (NumV){1, 0, 0}; return 1; }
    if (v->type == CJ_STR) {
        if (strcmp(v->s, "true") == 0) { *n = (NumV){1, 1, 1}; return 1; }
        if (strcmp(v->s, "false") == 0) { *n = (NumV){1, 0, 0}; return 1; }
        return num_text(v->s, n);
    }
    return 0;
}
// an integer against a query number, exact either way
LOCAL int num_cmp_i(int64_t x, const NumV *n)
{
    if (n->isInt) return x < n->i ? -1 : x > n->i;
    if (n->d >= 9223372036854775808.0) return -1;
    if (n->d < -9223372036854775808.0) return 1;
    double f = floor(n->d);
    int64_t fl = (int64_t)f;
    if (f == n->d) return x < fl ? -1 : x > fl;
    return x <= fl ? -1 : 1;
}
LOCAL int num_cmp_d(double x, const NumV *n)
{
    double d = n->isInt ? (double)n->i : n->d;
    return x < d ? -1 : x > d;
}
LOCAL int col_num_cmp(const Col *c, uint32_t code, const NumV *n)
{
    return c->type == T_DBL ? num_cmp_d(c->dd[code], n) : num_cmp_i(c->di[code], n);
}
/******************************************************************************/
// The first code whose value is >= v (strict 0) or > v (strict 1)
LOCAL uint32_t num_bound(Col *c, const NumV *v, int strict)
{
    uint32_t lo = 0, hi = c->ndict;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        int cmp = col_num_cmp(c, mid, v);
        if (strict ? cmp <= 0 : cmp < 0) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}
/******************************************************************************/
LOCAL uint32_t kw_bound(Seg *s, Col *c, const char *k, uint32_t len, int strict)
{
    uint32_t code = col_kw_lower(s, c, k, len);
    if (strict && code < c->ndict) {
        uint32_t l;
        const char *x = col_kw(s, c, code, &l);
        if (l == len && memcmp(x, k, len) == 0) code++;
    }
    return code;
}
/******************************************************************************/
LOCAL uint32_t ip_bound(Col *c, const uint8_t *ip, int strict)
{
    uint32_t code = col_ip_lower(c, ip);
    if (strict && code < c->ndict && memcmp(c->dip + (size_t)code * 16, ip, 16) == 0) code++;
    return code;
}
/******************************************************************************/
// Sets [lo, hi) to the codes equal to v, CIDRs on ip columns give a range
LOCAL int eq_range(Seg *s, Col *c, const CJ *v, uint32_t *lo, uint32_t *hi)
{
    *lo = *hi = 0;
    // an object, list or null is no value, not the empty string
    if (!v || v->type == CJ_OBJ || v->type == CJ_ARR || v->type == CJ_NULL) return 0;
    if (c->type == T_IP) {
        if (v->type != CJ_STR) return 0;
        uint8_t a[16], b[16];
        if (strchr(v->s, '/')) {
            if (!cidr_parse(v->s, a, b)) return 0;
        } else {
            if (!ip_parse(v->s, a)) return 0;
            memcpy(b, a, 16);
        }
        *lo = ip_bound(c, a, 0);
        *hi = ip_bound(c, b, 1);
        return 1;
    }
    if (is_numeric(c)) {
        NumV n;
        if (!value_num(v, &n)) return 0;
        *lo = num_bound(c, &n, 0);
        *hi = num_bound(c, &n, 1);
        return 1;
    }
    CBuf t = {0};
    cj_text(v, &t);
    *lo = kw_bound(s, c, t.p ? t.p : "", t.len, 0);
    *hi = kw_bound(s, c, t.p ? t.p : "", t.len, 1);
    free(t.p);
    return 1;
}
/******************************************************************************/
LOCAL void set_range(uint64_t *set, uint32_t lo, uint32_t hi)
{
    if (lo >= hi) return;
    uint32_t lw = lo >> 6, hw = (hi - 1) >> 6;
    uint64_t lmask = ~0ULL << (lo & 63), hmask = ~0ULL >> (63 - ((hi - 1) & 63));
    if (lw == hw) {
        set[lw] |= lmask & hmask;
        return;
    }
    set[lw] |= lmask;
    for (uint32_t w = lw + 1; w < hw; w++)
        set[w] = ~0ULL;
    set[hw] |= hmask;
}
/******************************************************************************/
// The codes from lo to hi whose text a test matches
typedef int (*TextTest)(const char *s, size_t len, void *uw);

// a test returns -1 when it gave up, a regexp past its match limit, which fails the search
LOCAL void set_by_text(Ctx *ctx, Seg *s, Col *c, Matcher *m, uint32_t lo, uint32_t hi, TextTest test, void *uw)
{
    CBuf t = {0};
    for (uint32_t i = lo; i < hi; i++) {
        if ((i & 0xfff) == 0 && !ctx_live(ctx)) break;
        dict_text(s, c, i, &t);
        int r = test(t.p, t.len, uw);
        if (r < 0) {
            ctx_error(ctx, 400, "regexp is too costly to run on %s, it backtracks too much", c->name);
            break;
        }
        if (r)
            m->set[i >> 6] |= 1ULL << (i & 63);
    }
    free(t.p);
}
/******************************************************************************/
// A user's regexp for a whole value, as Lucene's: anchored, . matches any character a newline too, UTF-8. The
// pattern is compiled alone first so it can't close the anchoring group, and a match limit stops runaway backtracking.
// A value past the backtracking limit is matched again by PCRE's DFA, which never backtracks: its cost is the value's
// length times the pattern's, so a pattern like (.*)(.*)(.*)[0-9] can't take a second per thousand values. Lucene's
// regexps are automata too, and ES refuses one longer than index.max_regex_length, 1,000
#define RE_MATCH_LIMIT 10000
#define PATTERN_MAX_LEN 1000
typedef struct {
    GRegex    *re;          // for UTF-8 values
    GRegex    *raw;         // the same as bytes, for values that aren't UTF-8, which capture writes from the wire
    GPtrArray *lits;        // a pattern of only literals and .*: its literals in order, found without a regexp, so
    int        lead, trail; // .*a.*b.*c costs one pass and no backtracking; lead and trail: it starts, ends with .*
    int        overLimit;   // values past the backtracking limit, after a few the rest go straight to the DFA
} Re;
LOCAL void re_lit_free(gpointer p)
{
    g_string_free(p, TRUE);
}
// The literals of a pattern that is only literals (\-escaped punctuation allowed) and .*, else NULL
LOCAL GPtrArray *re_literals(const char *p, size_t len, int *lead, int *trail)
{
    GPtrArray *lits = g_ptr_array_new_with_free_func(re_lit_free);
    GString *cur = g_string_new(NULL);
    *lead = len >= 2 && p[0] == '.' && p[1] == '*';
    *trail = 0;
    for (size_t i = 0; i < len;) {
        if (p[i] == '.' && i + 1 < len && p[i + 1] == '*') {
            if (cur->len) {
                g_ptr_array_add(lits, cur);
                cur = g_string_new(NULL);
            }
            i += 2;
            *trail = i == len;
            continue;
        }
        if (p[i] == '\\' && i + 1 < len && !g_ascii_isalnum(p[i + 1]) && (unsigned char)p[i + 1] < 0x80) {
            g_string_append_c(cur, p[i + 1]);
            i += 2;
            continue;
        }
        if (strchr("\\^$.|?*+()[]{}", p[i])) {
            g_string_free(cur, TRUE);
            g_ptr_array_free(lits, TRUE);
            return NULL;
        }
        g_string_append_c(cur, p[i++]);
    }
    if (cur->len) g_ptr_array_add(lits, cur);
    else g_string_free(cur, TRUE);
    return lits;
}
LOCAL void re_free(Re *r)
{
    if (!r) return;
    if (r->re) g_regex_unref(r->re);
    if (r->raw) g_regex_unref(r->raw);
    if (r->lits) g_ptr_array_free(r->lits, TRUE);
    g_free(r);
}
LOCAL Re *re_full(const char *p, size_t len, char **why)
{
    if (memchr(p, 0, len)) {
        *why = g_strdup("regexp has a NUL");
        return NULL;
    }
    if (len > PATTERN_MAX_LEN) {
        *why = g_strdup_printf("longer than %d characters", PATTERN_MAX_LEN);
        return NULL;
    }
    Re *r = g_new0(Re, 1);
    if ((r->lits = re_literals(p, len, &r->lead, &r->trail))) return r;
    char *pat = g_strndup(p, len);
    GError *e = NULL;
    GRegex *re = g_regex_new(pat, G_REGEX_DOTALL, 0, &e);
    if (re) {
        g_regex_unref(re);
        char *anchored = g_strdup_printf("(*LIMIT_MATCH=%d)^(?:%s)$", RE_MATCH_LIMIT, pat);
        int flags = G_REGEX_DOTALL | G_REGEX_DOLLAR_ENDONLY | G_REGEX_OPTIMIZE;
        r->re = g_regex_new(anchored, flags, 0, &e);
        if (r->re) r->raw = g_regex_new(anchored, flags | G_REGEX_RAW, 0, NULL);
        g_free(anchored);
    }
    g_free(pat);
    if (!r->re) {
        *why = g_strdup(e ? e->message : "bad regexp");
        g_clear_error(&e);
        re_free(r);
        return NULL;
    }
    return r;
}
LOCAL int re_lits_match(const Re *r, const char *s, size_t len)
{
    guint n = r->lits->len;
    if (n == 0) return r->lead || len == 0;
    size_t pos = 0;
    for (guint i = 0; i < n; i++) {
        const GString *l = g_ptr_array_index(r->lits, i);
        if (i == 0 && !r->lead) {
            if (len < l->len || memcmp(s, l->str, l->len) != 0) return 0;
            pos = l->len;
            if (n == 1 && !r->trail) return pos == len;
            continue;
        }
        // the last one ends the value unless a .* follows it, the others as early as they can
        if (i == n - 1 && !r->trail)
            return len - pos >= l->len && memcmp(s + len - l->len, l->str, l->len) == 0;
        const char *f = memmem(s + pos, len - pos, l->str, l->len);
        if (!f) return 0;
        pos = (size_t)(f - s) + l->len;
    }
    return 1;
}
// 1 it matches, 0 it doesn't, -1 the match limit was hit
LOCAL int re_test(Re *r, const char *s, size_t len)
{
    if (r->lits) return re_lits_match(r, s, len);
    GRegex *re = g_utf8_validate(s, len, NULL) ? r->re : r->raw;
    if (!re) return 0;
    GError *e = NULL;
    // a terms include pattern is shared by the bucket threads
    int dfa = __atomic_load_n(&r->overLimit, __ATOMIC_RELAXED) >= 16;
    gboolean hit = !dfa ? g_regex_match_full(re, s, len, 0, 0, NULL, &e) : FALSE;
    if (e || dfa) {
        if (e) __atomic_fetch_add(&r->overLimit, 1, __ATOMIC_RELAXED);
        g_clear_error(&e);
        // the whole value either way, the pattern is anchored at both ends
        hit = g_regex_match_all_full(re, s, len, 0, 0, NULL, &e);
        if (e) {
            // a back reference, which the DFA can't run and Lucene doesn't have
            g_error_free(e);
            return -1;
        }
    }
    return hit;
}
typedef struct {
    const char *p;
    size_t      len;
} Pat;
LOCAL int test_glob(const char *s, size_t len, void *uw)
{
    Pat *p = uw;
    return glob_match(p->p, p->p + p->len, s, s + len);
}
LOCAL int test_regex(const char *s, size_t len, void *uw)
{
    return re_test(uw, s, len);
}
// match and phrase on analyzed text: the wordSplit analyzer's tokens, runs of
// ASCII letters, digits and _ (the pattern tokenizer's \W+), lowercased
typedef struct {
    GPtrArray  *words;  // the query's tokens
    int         phrase; // all of them in a row, else any one
    GHashTable *set;    // match: the tokens, lowercased
} Words;
// ES's indices.query.bool.max_clause_count, each word of a match is a clause
#define MATCH_MAX_WORDS 1024
#define WORD_CHAR(ch) (g_ascii_isalnum(ch) || (ch) == '_')
LOCAL GPtrArray *text_tokens(const char *s, size_t len)
{
    GPtrArray *a = g_ptr_array_new_with_free_func(g_free);
    for (size_t i = 0; i < len;) {
        while (i < len && !WORD_CHAR(s[i])) i++;
        size_t st = i;
        while (i < len && WORD_CHAR(s[i])) i++;
        if (i > st) g_ptr_array_add(a, g_ascii_strdown(s + st, i - st));
    }
    return a;
}
LOCAL Words words_new(const char *v, size_t len, int phrase)
{
    Words w = {text_tokens(v, len), phrase, NULL};
    if (!phrase && w.words->len <= MATCH_MAX_WORDS) {
        w.set = g_hash_table_new(ark_str_hash, g_str_equal);
        for (guint k = 0; k < w.words->len; k++)
            g_hash_table_add(w.set, g_ptr_array_index(w.words, k));
    }
    return w;
}
LOCAL void words_free(Words *w)
{
    if (w->set) g_hash_table_destroy(w->set);
    g_ptr_array_free(w->words, TRUE);
}
LOCAL int test_words(const char *s, size_t len, void *uw)
{
    Words *w = uw;
    guint nw = w->words->len;
    if (!nw) return 0;
    int hit = 0;
    // walk the text's tokens without allocating any
    size_t starts[64], lens[64];
    guint have = 0;   // tokens kept for a phrase, a sliding window of nw
    for (size_t i = 0; i < len && !hit;) {
        while (i < len && !WORD_CHAR(s[i])) i++;
        size_t st = i;
        while (i < len && WORD_CHAR(s[i])) i++;
        if (i == st) break;
        size_t tl = i - st;
        if (!w->phrase) {
            char small[256];
            char *low = tl < sizeof(small) ? small : g_malloc(tl + 1);
            for (size_t k = 0; k < tl; k++)
                low[k] = g_ascii_tolower(s[st + k]);
            low[tl] = 0;
            hit = g_hash_table_contains(w->set, low);
            if (low != small) g_free(low);
            continue;
        }
        if (nw > 64) return 0;
        if (have == nw) {
            memmove(starts, starts + 1, (nw - 1) * sizeof(size_t));
            memmove(lens, lens + 1, (nw - 1) * sizeof(size_t));
            have--;
        }
        starts[have] = st;
        lens[have++] = tl;
        if (have < nw) continue;
        hit = 1;
        for (guint k = 0; k < nw && hit; k++) {
            const char *q = g_ptr_array_index(w->words, k);
            hit = strlen(q) == lens[k] && g_ascii_strncasecmp(s + starts[k], q, lens[k]) == 0;
        }
    }
    return hit;
}
/******************************************************************************/
// The code range of keywords starting with prefix
LOCAL void prefix_range(Seg *s, Col *c, const char *p, size_t len, uint32_t *lo, uint32_t *hi)
{
    *lo = col_kw_lower(s, c, p, len);
    char *next = malloc(len + 1);
    memcpy(next, p, len);
    size_t n = len;
    while (n && (unsigned char)next[n - 1] == 0xff) n--;
    if (n == 0) *hi = c->ndict;
    else {
        next[n - 1]++;
        *hi = col_kw_lower(s, c, next, n);
    }
    free(next);
}
/******************************************************************************/
// ES's index.max_terms_count
#define IN_MAX_VALUES 65536
LOCAL int range_cmp(const void *a, const void *b)
{
    const uint32_t *x = a, *y = b;
    return x[0] < y[0] ? -1 : x[0] > y[0];
}
// A numeric range against the column's min and max: 1 when it takes every value, 0 when none, -1 when the values decide
LOCAL int range_settled(Col *c, const CJ *value)
{
    if (!is_numeric(c) || !c->ndict || !value || value->type != CJ_ARR) return -1;
    int all = 1, none = 0;
    for (CJ *b = value->child; b; b = b->next) {
        if (b->type != CJ_ARR || b->len != 2) continue;
        const char *bop = cj_str(b->child, "");
        NumV n;
        if (!value_num(b->child->next, &n)) return -1;
        // the column's lowest and highest against the bound
        int lo = c->type == T_DBL ? num_cmp_d(c->minD, &n) : num_cmp_i(c->minI, &n);
        int hi = c->type == T_DBL ? num_cmp_d(c->maxD, &n) : num_cmp_i(c->maxI, &n);
        if (strcmp(bop, "gt") == 0) { all &= lo > 0; none |= hi <= 0; }
        else if (strcmp(bop, "gte") == 0) { all &= lo >= 0; none |= hi < 0; }
        else if (strcmp(bop, "lt") == 0) { all &= hi < 0; none |= lo >= 0; }
        else if (strcmp(bop, "lte") == 0) { all &= hi <= 0; none |= lo > 0; }
    }
    return none ? 0 : all ? 1 : -1;
}
LOCAL int build_matcher(Ctx *ctx, Seg *s, Col *c, const char *op, const CJ *value, Matcher *m)
{
    memset(m, 0, sizeof(*m));
    if (strcmp(op, "exists") == 0) {
        m->kind = M_EXISTS;
        return 1;
    }
    // a column with no values, only empty arrays, matches nothing whatever the query's types, once the query is good
    if (c->ndict == 0) {
        static const char *known[] = {"eq", "in", "range", "prefix", "wildcard", "regexp", "match", "phrase", NULL};
        int k = 0;
        while (known[k] && strcmp(known[k], op) != 0) k++;
        if (!known[k]) {
            ctx_error(ctx, 400, "unsupported query op %s", op);
            return 0;
        }
        if (strcmp(op, "regexp") == 0) {
            CBuf t = {0};
            cj_text(value, &t);
            char *why = NULL;
            Re *re = re_full(t.p ? t.p : "", t.len, &why);
            int bad = re == NULL;
            if (bad) ctx_error(ctx, 400, "bad regexp /%.*s/: %s", (int)t.len, t.p ? t.p : "", why);
            re_free(re);
            g_free(why);
            free(t.p);
            if (bad) return 0;
        }
        m->kind = M_RANGE;
        return 1;
    }
    // A numeric range that takes or misses the whole column is known from its min and max, without the dictionary:
    // a timestamp's is about as big as its codes
    if (strcmp(op, "range") == 0) {
        int settled = range_settled(c, value);
        if (settled >= 0) {
            m->kind = M_RANGE;
            m->lo = 0;
            m->hi = settled ? c->ndict : 0;
            return 1;
        }
    }
    if (!seg_load_dict(s, c)) {
        ctx_error(ctx, 500, "%s: can't read %s", s->name, c->name);
        return 0;
    }
    // an ip or CIDR that doesn't parse is a bad query, as in ES, not one that matches nothing
    if (c->type == T_IP && (strcmp(op, "eq") == 0 || strcmp(op, "in") == 0)) {
        for (const CJ *v = strcmp(op, "in") == 0 ? (value && value->type == CJ_ARR ? value->child : NULL) : value; v; v = strcmp(op, "in") == 0 ? v->next : NULL) {
            uint8_t a[16], b[16];
            if (v->type == CJ_STR && (strchr(v->s, '/') ? cidr_parse(v->s, a, b) : ip_parse(v->s, a))) continue;
            ctx_error(ctx, 400, "'%s' isn't an ip or CIDR for %s", v->type == CJ_STR ? v->s : "", c->name);
            return 0;
        }
    }
    // so is a number that doesn't parse, as range already says
    if (is_numeric(c) && (strcmp(op, "eq") == 0 || strcmp(op, "in") == 0)) {
        for (const CJ *v = strcmp(op, "in") == 0 ? (value && value->type == CJ_ARR ? value->child : NULL) : value; v; v = strcmp(op, "in") == 0 ? v->next : NULL) {
            NumV n;
            if (v->type != CJ_STR || value_num(v, &n)) continue;
            ctx_error(ctx, 400, "'%s' isn't a number for %s", v->s, c->name);
            return 0;
        }
    }
    if (strcmp(op, "eq") == 0) {
        m->kind = M_RANGE;
        eq_range(s, c, value, &m->lo, &m->hi);
        return 1;
    }
    m->kind = M_SET;
    if (strcmp(op, "in") == 0 && value && value->type == CJ_ARR && value->len > IN_MAX_VALUES) {
        ctx_error(ctx, 400, "a list for %s has more than %d values", c->name, IN_MAX_VALUES);
        return 0;
    }
    m->set = calloc((c->ndict + 63) / 64 + 1, 8);
    if (strcmp(op, "in") == 0) {
        // overlapping CIDRs or ranges are filled once
        uint32_t (*r)[2] = malloc(sizeof(*r) * (value && value->type == CJ_ARR && value->len ? value->len : 1));
        size_t nr = 0;
        for (CJ *v = value && value->type == CJ_ARR ? value->child : NULL; v; v = v->next) {
            uint32_t lo, hi;
            if (eq_range(s, c, v, &lo, &hi) && lo < hi) {
                r[nr][0] = lo;
                r[nr++][1] = hi;
            }
        }
        qsort(r, nr, sizeof(*r), range_cmp);
        for (size_t i = 0; i < nr;) {
            uint32_t lo = r[i][0], hi = r[i][1];
            for (i++; i < nr && r[i][0] <= hi; i++)
                if (r[i][1] > hi) hi = r[i][1];
            set_range(m->set, lo, hi);
        }
        free(r);
        return 1;
    }
    if (strcmp(op, "range") == 0) {
        uint32_t lo = 0, hi = c->ndict;
        for (CJ *b = value && value->type == CJ_ARR ? value->child : NULL; b; b = b->next) {
            if (b->type != CJ_ARR || b->len != 2) continue;
            const char *bop = cj_str(b->child, "");
            const CJ *bound = b->child->next;
            int gt = strcmp(bop, "gt") == 0, gte = strcmp(bop, "gte") == 0, lt = strcmp(bop, "lt") == 0, lte = strcmp(bop, "lte") == 0;
            uint32_t x;
            if (is_numeric(c)) {
                NumV n;
                if (!value_num(bound, &n)) {
                    ctx_error(ctx, 400, "range on %s needs a number", c->name);
                    return 0;
                }
                x = num_bound(c, &n, gt || lte);
            } else if (c->type == T_IP) {
                uint8_t ip[16];
                if (!bound || bound->type != CJ_STR || !ip_parse(bound->s, ip)) {
                    ctx_error(ctx, 400, "range on %s needs an ip", c->name);
                    return 0;
                }
                x = ip_bound(c, ip, gt || lte);
            } else {
                CBuf t = {0};
                cj_text(bound, &t);
                x = kw_bound(s, c, t.p ? t.p : "", t.len, gt || lte);
                free(t.p);
            }
            if (gt || gte) { if (x > lo) lo = x; }
            if (lt || lte) { if (x < hi) hi = x; }
        }
        if (lo < hi) set_range(m->set, lo, hi);
        return 1;
    }
    CBuf t = {0};
    cj_text(value, &t);
    const char *v = t.p ? t.p : "";
    if (strcmp(op, "prefix") == 0) {
        if (c->type == T_KEYWORD) {
            uint32_t lo, hi;
            prefix_range(s, c, v, t.len, &lo, &hi);
            set_range(m->set, lo, hi);
        } else {
            if (t.len > PATTERN_MAX_LEN) {
                ctx_error(ctx, 400, "prefix on %s is longer than %d characters", c->name, PATTERN_MAX_LEN);
                free(t.p);
                return 0;
            }
            char *pat = g_strdup_printf("%s*", v);
            Pat p = {pat, strlen(pat)};
            set_by_text(ctx, s, c, m, 0, c->ndict, test_glob, &p);
            g_free(pat);
        }
    } else if (strcmp(op, "wildcard") == 0) {
        // a run of * is one *, the glob walks the pattern again for each one
        size_t n = 0;
        for (size_t i = 0; i < t.len; i++) {
            if (v[i] == '\\' && i + 1 < t.len) {
                t.p[n++] = v[i++];
                t.p[n++] = v[i];
            } else if (v[i] != '*' || n == 0 || t.p[n - 1] != '*' || (n >= 2 && t.p[n - 2] == '\\')) {
                t.p[n++] = v[i];
            }
        }
        t.len = n;
        if (t.len > PATTERN_MAX_LEN) {
            ctx_error(ctx, 400, "wildcard on %s is longer than %d characters", c->name, PATTERN_MAX_LEN);
            free(t.p);
            return 0;
        }
        // the literal part before the first wildcard narrows a keyword dictionary to a range
        size_t lit = 0;
        while (lit < t.len && v[lit] != '*' && v[lit] != '?' && v[lit] != '\\') lit++;
        uint32_t lo = 0, hi = c->ndict;
        if (c->type == T_KEYWORD && lit) prefix_range(s, c, v, lit, &lo, &hi);
        Pat p = {v, t.len};
        set_by_text(ctx, s, c, m, lo, hi, test_glob, &p);
    } else if (strcmp(op, "regexp") == 0) {
        char *why = NULL;
        Re *re = re_full(v, t.len, &why);
        if (!re) {
            ctx_error(ctx, 400, "bad regexp /%s/: %s", v, why);
            g_free(why);
            free(t.p);
            return 0;
        }
        set_by_text(ctx, s, c, m, 0, c->ndict, test_regex, re);
        re_free(re);
    } else if (strcmp(op, "phrase") == 0 || strcmp(op, "match") == 0) {
        Words w = words_new(v, t.len, strcmp(op, "phrase") == 0);
        if (w.words->len > MATCH_MAX_WORDS) {
            ctx_error(ctx, 400, "%s on %s has more than %d words", op, c->name, MATCH_MAX_WORDS);
            words_free(&w);
            free(t.p);
            return 0;
        }
        set_by_text(ctx, s, c, m, 0, c->ndict, test_words, &w);
        words_free(&w);
    } else {
        ctx_error(ctx, 400, "unsupported query op %s", op);
        free(t.p);
        return 0;
    }
    free(t.p);
    return 1;
}
/******************************************************************************/
// The rows with the matched codes, from the column's doc counts, a row with several counts for each
LOCAL uint64_t match_rows(Seg *s, Col *c, const Matcher *m)
{
    const uint32_t *dc = col_doc_counts(s, c);
    if (!dc) return s->rows;
    uint64_t n = 0;
    if (m->kind == M_RANGE) {
        for (uint32_t code = m->lo; code < m->hi && code < c->ndict; code++) n += dc[code];
    } else if (m->kind == M_SET) {
        for (uint32_t w = 0; w < (c->ndict + 63) / 64; w++)
            for (uint64_t x = m->set[w]; x; x &= x - 1) {
                uint32_t code = w * 64 + __builtin_ctzll(x);
                if (code < c->ndict) n += dc[code];
            }
    } else {
        n = s->rows;
    }
    return n;
}
// scan_col for a one value column and a range of codes, one value's say: a word of rows at a time without a branch
LOCAL void scan_range(const Col *c, uint32_t lo, uint32_t hi, uint32_t rows, Bits out)
{
    const uint64_t *p = c->codes, mask = c->w == 64 ? ~0ULL : (1ULL << c->w) - 1;
    // code 0 is no value
    const uint64_t first = (uint64_t)lo + 1, n = hi - lo;
    // the rows whose code can be read with the word after the one it starts in, the rest are read one by one
    uint64_t words = c->cRaw / 8, safe = words > 1 ? (words - 1) * 64 / c->w : 0;
    if (safe > rows) safe = rows;
    safe &= ~63ULL;
    uint64_t bit = 0;
    for (uint64_t r = 0; r < safe; r += 64) {
        uint64_t x = 0;
        for (int i = 0; i < 64; i++, bit += c->w) {
            unsigned shift = bit & 63;
            uint64_t v = ((p[bit >> 6] >> shift) | ((p[(bit >> 6) + 1] << 1) << (63 - shift))) & mask;
            x |= (uint64_t)(v - first < n) << i;
        }
        out[r >> 6] |= x;
    }
    for (uint32_t r = safe; r < rows; r++)
        if (bp_get(p, c->w, r) - first < n) bits_set(out, r);
}
// Only the rows in mask when it's given: an AND's later terms once its earlier ones left few rows
LOCAL void scan_col(Seg *s, Col *c, const Matcher *m, Bits out, Bits mask)
{
    uint32_t rows = s->rows;
    if (m->kind == M_NONE) return;
    uint64_t est = m->kind == M_EXISTS ? rows : match_rows(s, c, m);
    if (!est) return;
    // a low cardinality column: the matched codes' row bitmaps
    const uint64_t *cb = !mask && m->kind != M_EXISTS ? col_code_bits(s, c) : NULL;
    if (cb) {
        size_t nw = nwords(rows);
        for (uint32_t code = 0; code < c->ndict; code++) {
            if (!m_test(m, code)) continue;
            const uint64_t *b = cb + (size_t)code * nw;
            for (size_t i = 0; i < nw; i++) out[i] |= b[i];
        }
        return;
    }
    if (mask) {
        if (m->kind == M_RANGE && m->lo >= m->hi) return;
        if (!(c->flags & CF_MULTI)) {
            FOR_BITS(mask, rows, r) {
                uint64_t v = bp_get(c->codes, c->w, r);
                if (v && m_test(m, v - 1)) bits_set(out, r);
            }
            return;
        }
        FOR_BITS(mask, rows, r) {
            const uint32_t n = col_cnt(c, r);
            if (!n) continue;
            if (m->kind == M_EXISTS) {
                bits_set(out, r);
                continue;
            }
            for (uint32_t i = col_off(c, r), e = i + n; i < e; i++)
                if (m_test(m, bp_get(c->vals, c->w, i))) {
                    bits_set(out, r);
                    break;
                }
        }
        return;
    }
    if (!(c->flags & CF_MULTI)) {
        if (m->kind == M_RANGE) {
            if (m->lo < m->hi && c->w) scan_range(c, m->lo, m->hi, rows, out);
            return;
        }
        for (uint32_t r = 0; r < rows; r++) {
            uint64_t v = bp_get(c->codes, c->w, r);
            if (v && m_test(m, v - 1)) bits_set(out, r);
        }
        return;
    }
    if (m->kind == M_EXISTS) {
        for (uint32_t r = 0; r < rows; r++)
            if (col_cnt(c, r)) bits_set(out, r);
        return;
    }
    if (m->kind == M_RANGE && m->lo >= m->hi) return;
    if (est > rows / 16) {
        // many matches: row by row
        for (uint32_t r = 0, i = 0, e; r < rows; r++, i = e) {
            e = i + col_cnt(c, r);
            for (; i < e; i++)
                if (m_test(m, bp_get(c->vals, c->w, i))) {
                    bits_set(out, r);
                    break;
                }
        }
        return;
    }
    // Few matches: the values in order, the rows' counts only read for a match. Its block of rows is the last whose first
    // value is at or before it, found galloping from the previous match's
    const uint32_t nb = col_blocks(c, rows), nv = c->offs[nb];
    uint32_t b = 0;
    for (uint32_t i = 0; i < nv; i++) {
        if (!m_test(m, bp_get(c->vals, c->w, i))) continue;
        uint32_t step = 1;
        while (b + step < nb && c->offs[b + step] <= i) {
            b += step;
            step <<= 1;
        }
        uint32_t hi = b + step < nb ? b + step : nb;
        while (hi - b > 1) {
            uint32_t mid = b + (hi - b) / 2;
            if (c->offs[mid] <= i) b = mid;
            else hi = mid;
        }
        uint32_t r = b << col_block_shift(c), e = c->offs[b] + col_cnt(c, r);
        while (e <= i) e += col_cnt(c, ++r);
        bits_set(out, r);
        // the row's other values can't add anything
        i = e - 1;
    }
}

/******************************************************************************/
// The overlay: a doc's values of a field after the viewer's changes, as JSON fragments
/******************************************************************************/
typedef struct {
    const char *name;
    int         isArray;
    int         isRaw;
    GPtrArray  *frags;   // char *
} Entry;

LOCAL void entry_free(gpointer p)
{
    Entry *e = p;
    g_ptr_array_free(e->frags, TRUE);
    g_free(e);
}
LOCAL Entry *entry_new(const char *name)
{
    Entry *e = g_new0(Entry, 1);
    e->name = name;
    e->frags = g_ptr_array_new_with_free_func(g_free);
    return e;
}
/******************************************************************************/
// The column's values for a row as an entry, NULL when it has none
LOCAL Entry *col_entry(Ctx *ctx, Seg *s, Col *c, uint32_t row)
{
    if (!seg_load_col(s, c) || !seg_load_dict(s, c)) return NULL;
    int isArray, present;
    // every value of the row, a _source or an export cut at the scratch's size would lose the rest
    uint32_t want = (c->flags & CF_MULTI) ? col_cnt(c, row) : 1;
    uint32_t *codes = want > MAX_ROW_VALUES ? malloc(sizeof(uint32_t) * want) : ctx->codes;
    uint32_t n = col_row(c, row, codes, want > MAX_ROW_VALUES ? want : MAX_ROW_VALUES, &isArray, &present);
    if (!present) {
        if (codes != ctx->codes) free(codes);
        return NULL;
    }
    Entry *e = entry_new(c->name);
    e->isArray = isArray;
    e->isRaw = c->type == T_RAW;
    CBuf b = {0};
    for (uint32_t i = 0; i < n; i++) {
        b.len = 0;
        col_write_value(s, c, codes[i], &b);
        g_ptr_array_add(e->frags, g_strndup(b.p, b.len));
    }
    free(b.p);
    if (codes != ctx->codes) free(codes);
    return e;
}
/******************************************************************************/
LOCAL int frag_index(GPtrArray *frags, const char *f)
{
    for (guint i = 0; i < frags->len; i++)
        if (strcmp(g_ptr_array_index(frags, i), f) == 0) return i;
    return -1;
}
/******************************************************************************/
// An array of objects stored as one raw fragment becomes one fragment per element
LOCAL void entry_explode(Entry *e)
{
    if (!e->isRaw || e->frags->len != 1) return;
    const char *f = g_ptr_array_index(e->frags, 0);
    if (f[0] != '[') return;
    Arena a = {0};
    CJ *arr = cj_parse(&a, f, strlen(f), NULL);
    if (arr && arr->type == CJ_ARR) {
        GPtrArray *frags = g_ptr_array_new_with_free_func(g_free);
        CBuf b = {0};
        for (CJ *v = arr->child; v; v = v->next) {
            b.len = 0;
            cb_cj(&b, v);
            g_ptr_array_add(frags, g_strndup(b.p, b.len));
        }
        free(b.p);
        g_ptr_array_free(e->frags, TRUE);
        e->frags = frags;
        e->isRaw = 0;
        e->isArray = 1;
    }
    arena_free(&a);
}
/******************************************************************************/
// A doc's entries while the overlay ops apply, loaded from the columns as they're needed
typedef struct {
    Ctx        *ctx;
    SR         *sr;
    uint32_t    row;
    GHashTable *t;      // name -> Entry, or &absent
} Doc;

static Entry absent;

LOCAL void doc_value_free(gpointer p)
{
    if (p != &absent) entry_free(p);
}
LOCAL void doc_init(Doc *d, Ctx *ctx, SR *sr, uint32_t row)
{
    d->ctx = ctx;
    d->sr = sr;
    d->row = row;
    d->t = g_hash_table_new_full(ark_str_hash, g_str_equal, NULL, doc_value_free);
}
// An index-only column holds the leaves of an array of objects, whose doc is the raw JSON of the array. A row
// where that field was a plain object has no such array, its leaves are its doc: true when one covers the row
LOCAL int raw_covers(Ctx *ctx, Seg *s, const Col *c, uint32_t row)
{
    char path[1024];
    size_t n = strlen(c->name);
    if (n >= sizeof(path)) return 1;
    memcpy(path, c->name, n + 1);
    for (char *dot = strrchr(path, '.'); dot; dot = strrchr(path, '.')) {
        *dot = 0;
        Col *rc = seg_col(s, path);
        if (!rc || rc->type != T_RAW) continue;
        int isArray, present;
        if (!seg_load_col(s, rc)) return 1;
        col_row(rc, row, ctx->codes, 1, &isArray, &present);
        if (present) return 1;
    }
    return 0;
}
LOCAL Entry *doc_get(Doc *d, const char *name)
{
    Entry *e = g_hash_table_lookup(d->t, name);
    if (e) return e == &absent ? NULL : e;
    Col *c = seg_col(d->sr->s, name);
    e = c && (!(c->flags & CF_INDEXONLY) || !raw_covers(d->ctx, d->sr->s, c, d->row)) ? col_entry(d->ctx, d->sr->s, c, d->row) : NULL;
    g_hash_table_insert(d->t, (gpointer)(e ? e->name : name), e ? e : &absent);
    return e;
}
// Puts e (which may be NULL) as name, the old entry is freed unless it is e
LOCAL void doc_put(Doc *d, const char *name, Entry *e)
{
    Entry *old = g_hash_table_lookup(d->t, name);
    if (old && old != &absent && old == e) return;
    if (e) e->name = name;
    g_hash_table_replace(d->t, (gpointer)name, e ? e : &absent);
}
// Takes e out of the table without freeing it
LOCAL Entry *doc_take(Doc *d, const char *name)
{
    Entry *e = doc_get(d, name);
    if (e) {
        g_hash_table_steal(d->t, name);
        g_hash_table_insert(d->t, (gpointer)name, &absent);
    }
    return e;
}
LOCAL void doc_remove_under(Doc *d, const char *field)
{
    size_t fl = strlen(field);
    GHashTableIter it;
    gpointer k, v;
    g_hash_table_iter_init(&it, d->t);
    while (g_hash_table_iter_next(&it, &k, &v))
        if (strncmp(k, field, fl) == 0 && ((const char *)k)[fl] == '.') g_hash_table_iter_replace(&it, &absent);
}
// The entry's values as a set, for adding or removing many: a scan of them for each would be quadratic
LOCAL GHashTable *frag_set(GPtrArray *frags)
{
    GHashTable *h = g_hash_table_new(ark_str_hash, g_str_equal);
    for (guint i = 0; i < frags->len; i++)
        g_hash_table_add(h, g_ptr_array_index(frags, i));
    return h;
}
LOCAL void entry_values(Entry *e, const OvOp *op, int dedupe, CBuf *b)
{
    const CJ *vals = op->value && op->value->type == CJ_ARR ? op->value : NULL;
    GHashTable *have = dedupe && vals && (uint64_t)vals->len * e->frags->len > 64 ? frag_set(e->frags) : NULL;
    for (CJ *v = vals ? vals->child : NULL; v; v = v->next) {
        b->len = 0;
        cb_cj(b, v);
        if (dedupe && (have ? g_hash_table_contains(have, b->p) : frag_index(e->frags, b->p) >= 0)) continue;
        char *f = g_strndup(b->p, b->len);
        g_ptr_array_add(e->frags, f);
        if (have) g_hash_table_add(have, f);
    }
    if (have) g_hash_table_destroy(have);
}
LOCAL void doc_apply(Doc *d, const OvOp *op)
{
    CBuf b = {0};
    const char *field = op->field;
    switch (op->op) {
    case OV_ADD:
    case OV_APPEND: {
        Entry *e = doc_take(d, field);
        if (!e) e = entry_new(field);
        entry_explode(e);
        e->isArray = 1;
        entry_values(e, op, op->op == OV_ADD, &b);
        doc_put(d, field, e);
        break;
    }
    case OV_REMOVE: {
        Entry *e = doc_get(d, field);
        if (!e) break;
        entry_explode(e);
        e->isArray = 1;
        // the values to remove as a set, then one pass that drops the first copy of each, as a remove of one did
        GHashTable *gone = g_hash_table_new_full(ark_str_hash, g_str_equal, g_free, NULL);
        for (CJ *v = op->value && op->value->type == CJ_ARR ? op->value->child : NULL; v; v = v->next) {
            b.len = 0;
            cb_cj(&b, v);
            g_hash_table_add(gone, g_strndup(b.p, b.len));
        }
        guint keep = 0;
        for (guint i = 0; i < e->frags->len; i++) {
            char *f = g_ptr_array_index(e->frags, i);
            if (g_hash_table_remove(gone, f)) g_free(f);
            else g_ptr_array_index(e->frags, keep++) = f;
        }
        e->frags->len = keep;
        g_hash_table_destroy(gone);
        break;
    }
    case OV_SET: {
        doc_remove_under(d, field);
        if (!op->value || op->value->type == CJ_NULL) {
            doc_put(d, field, NULL);
            break;
        }
        Entry *e = entry_new(field);
        if (op->value->type == CJ_ARR) {
            e->isArray = 1;
            for (CJ *v = op->value->child; v; v = v->next) {
                b.len = 0;
                cb_cj(&b, v);
                g_ptr_array_add(e->frags, g_strndup(b.p, b.len));
            }
        } else {
            e->isRaw = op->value->type == CJ_OBJ;
            cb_cj(&b, op->value);
            g_ptr_array_add(e->frags, g_strndup(b.p, b.len));
        }
        doc_put(d, field, e);
        break;
    }
    case OV_UNSET:
        doc_remove_under(d, field);
        doc_put(d, field, NULL);
        break;
    case OV_COUNT: {
        Entry *of = doc_get(d, op->of);
        if (of) entry_explode(of);
        guint n = of ? of->frags->len : 0;
        if (n == 0 && op->dropEmpty) {
            doc_put(d, op->of, NULL);
            doc_put(d, field, NULL);
            break;
        }
        Entry *e = entry_new(field);
        g_ptr_array_add(e->frags, g_strdup_printf("%u", n));
        doc_put(d, field, e);
        break;
    }
    }
    free(b.p);
}
LOCAL void doc_ops(Doc *d, const char *id)
{
    GPtrArray *ops = id && d->sr->ov ? g_hash_table_lookup(d->sr->ov->byId, id) : NULL;
    for (guint i = 0; ops && i < ops->len; i++) {
        OvOp *op = g_ptr_array_index(ops, i);
        if (op->field) doc_apply(d, op);
    }
}
/******************************************************************************/
// The leaf values under path in JSON fragments, arrays flattened like ES indexes them
LOCAL void leaf_values(const CJ *v, const char *path, Entry *out, CBuf *b)
{
    if (!v) return;
    if (v->type == CJ_ARR) {
        for (CJ *c = v->child; c; c = c->next) leaf_values(c, path, out, b);
        return;
    }
    if (!*path) {
        if (v->type == CJ_OBJ || v->type == CJ_NULL) return;
        b->len = 0;
        cb_cj(b, v);
        g_ptr_array_add(out->frags, g_strndup(b->p, b->len));
        return;
    }
    if (v->type != CJ_OBJ) return;
    const char *dot = strchr(path, '.');
    size_t kl = dot ? (size_t)(dot - path) : strlen(path);
    for (CJ *c = v->child; c; c = c->next)
        if (c->keyLen == kl && memcmp(c->key, path, kl) == 0) leaf_values(c, dot ? dot + 1 : "", out, b);
}
/******************************************************************************/
// The doc's field after its overlay ops, a field under an array of objects comes from that array
LOCAL Entry *doc_field(Ctx *ctx, SR *sr, uint32_t row, const char *id, const char *field)
{
    Doc d;
    doc_init(&d, ctx, sr, row);
    doc_ops(&d, id);
    Entry *e = doc_take(&d, field);
    if (!e) {
        // the nearest parent the doc has
        char *p = g_strdup(field);
        char *dot;
        while (!e && (dot = strrchr(p, '.'))) {
            *dot = 0;
            Entry *parent = doc_get(&d, p);
            if (!parent) continue;
            e = entry_new(field);
            e->isArray = 1;
            CBuf b = {0};
            for (guint i = 0; i < parent->frags->len; i++) {
                const char *f = g_ptr_array_index(parent->frags, i);
                Arena a = {0};
                CJ *v = cj_parse(&a, f, strlen(f), NULL);
                leaf_values(v, field + strlen(p) + 1, e, &b);
                arena_free(&a);
            }
            free(b.p);
        }
        g_free(p);
    }
    g_hash_table_destroy(d.t);
    if (e) e->name = field;
    return e;
}
/******************************************************************************/
// The overlaid ids for a field or any object above it
LOCAL void ov_ids(Ov *ov, const char *field, GPtrArray **a, GPtrArray **b)
{
    *a = *b = NULL;
    if (!ov || g_hash_table_size(ov->fields) == 0) return;
    *a = g_hash_table_lookup(ov->fields, field);
    char *p = g_strdup(field);
    char *dot;
    while (!*b && (dot = strrchr(p, '.'))) {
        *dot = 0;
        *b = g_hash_table_lookup(ov->fields, p);
    }
    g_free(p);
}
/******************************************************************************/
// a doc value against a query value by the column's type: -2 when they can't be compared
LOCAL int ov_cmp(int type, const CJ *dv, const char *dt, size_t dlen, const CJ *qv)
{
    if (type == T_IP) {
        uint8_t a[16], b[16];
        if (!dv || dv->type != CJ_STR || !ip_parse(dv->s, a) || !qv || qv->type != CJ_STR || !ip_parse(qv->s, b)) return -2;
        int c = memcmp(a, b, 16);
        return c < 0 ? -1 : c > 0;
    }
    if (type == T_INT || type == T_DBL || type == T_BOOL || (type == -1 && dv && dv->type == CJ_NUM)) {
        NumV x, y;
        if (!value_num(dv, &x) || !value_num(qv, &y)) return -2;
        return x.isInt ? num_cmp_i(x.i, &y) : num_cmp_d(x.d, &y);
    }
    CBuf qt = {0};
    cj_text(qv, &qt);
    size_t n = dlen < qt.len ? dlen : qt.len;
    int c = memcmp(dt, qt.p ? qt.p : "", n);
    if (c == 0) c = dlen < qt.len ? -1 : dlen > qt.len;
    free(qt.p);
    return c < 0 ? -1 : c > 0;
}
// Whether a doc's overlaid values match a leaf, compared as the column's type would: type -1 is a column no
// segment has, its values compared as text
LOCAL int entry_matches(Ctx *ctx, Entry *e, const char *op, const CJ *value, int type, GHashTable *inSet)
{
    if (!e || e->frags->len == 0) return 0;
    if (strcmp(op, "exists") == 0) return 1;
    CBuf t = {0}, vt = {0};
    int hit = 0;
    Re *re = NULL;
    if (strcmp(op, "regexp") == 0) {
        cj_text(value, &vt);
        char *why = NULL;
        re = re_full(vt.p ? vt.p : "", vt.len, &why);
        if (!re) {
            if (!ctx->err) ctx_error(ctx, 400, "bad regexp /%.*s/: %s", (int)vt.len, vt.p ? vt.p : "", why);
            g_free(why);
            free(vt.p);
            return 0;
        }
    }
    for (guint i = 0; !hit && i < e->frags->len; i++) {
        const char *frag = g_ptr_array_index(e->frags, i);
        Arena fa = {0};
        CJ *dv = cj_parse(&fa, frag, strlen(frag), NULL);
        t.len = 0;
        if (dv) cj_text(dv, &t);
        cb_need(&t, 0);
        t.p[t.len] = 0;
        if (inSet && (type == T_KEYWORD || type == T_RAW || (dv && dv->type == CJ_STR))) {
            // a long in list compared as text, looked up rather than walked
            hit = g_hash_table_contains(inSet, t.p);
        } else if (strcmp(op, "eq") == 0 || strcmp(op, "in") == 0) {
            int in = strcmp(op, "in") == 0;
            for (const CJ *v = in ? (value && value->type == CJ_ARR ? value->child : NULL) : value; v && !hit; v = in ? v->next : NULL) {
                if (v->type == CJ_OBJ || v->type == CJ_ARR || v->type == CJ_NULL) continue;
                if (type == T_IP && v->type == CJ_STR && strchr(v->s, '/')) {
                    uint8_t a[16], lo[16], hi[16];
                    hit = dv && dv->type == CJ_STR && ip_parse(dv->s, a) && cidr_parse(v->s, lo, hi) &&
                          memcmp(a, lo, 16) >= 0 && memcmp(a, hi, 16) <= 0;
                } else {
                    hit = ov_cmp(type, dv, t.p, t.len, v) == 0;
                }
            }
        } else if (strcmp(op, "prefix") == 0) {
            cj_text(value, &vt);
            hit = t.len >= vt.len && memcmp(t.p, vt.p ? vt.p : "", vt.len) == 0;
        } else if (strcmp(op, "wildcard") == 0) {
            cj_text(value, &vt);
            hit = glob_match(vt.p ? vt.p : "", (vt.p ? vt.p : "") + vt.len, t.p, t.p + t.len);
        } else if (re) {
            int r = re_test(re, t.p, t.len);
            if (r < 0 && !ctx->err) ctx_error(ctx, 400, "regexp is too costly to run, it backtracks too much");
            hit = r == 1;
        } else if (strcmp(op, "match") == 0 || strcmp(op, "phrase") == 0) {
            cj_text(value, &vt);
            Words w = words_new(vt.p ? vt.p : "", vt.len, strcmp(op, "phrase") == 0);
            hit = w.words->len <= MATCH_MAX_WORDS && test_words(t.p, t.len, &w);
            words_free(&w);
        } else if (strcmp(op, "range") == 0) {
            hit = 1;
            for (CJ *b = value && value->type == CJ_ARR ? value->child : NULL; b && hit; b = b->next) {
                if (b->type != CJ_ARR || b->len != 2) continue;
                const char *bop = cj_str(b->child, "");
                int c = ov_cmp(type, dv, t.p, t.len, b->child->next);
                if (c == -2) hit = 0;
                else if (strcmp(bop, "gt") == 0) hit = c > 0;
                else if (strcmp(bop, "gte") == 0) hit = c >= 0;
                else if (strcmp(bop, "lt") == 0) hit = c < 0;
                else if (strcmp(bop, "lte") == 0) hit = c <= 0;
            }
        }
        arena_free(&fa);
    }
    re_free(re);
    free(t.p);
    free(vt.p);
    return hit;
}

/******************************************************************************/
// Query tree
/******************************************************************************/
LOCAL const char *query_field(Seg *s, const char *field, const char *op)
{
    if (strcmp(field, "id") == 0) return "_id";
    // capture doesn't write the *Tokens fields here, their base field answers match and phrase. migrate.js, the tee and
    // indexNow do write them, single tokens with no positions, so match and phrase always go to the base field when
    // the segment has it, the same answer for a session however it was written
    size_t n = strlen(field);
    if (n > 6 && strcmp(field + n - 6, "Tokens") == 0) {
        int text = strcmp(op, "match") == 0 || strcmp(op, "phrase") == 0;
        if (text || (!seg_col(s, field) && (strcmp(op, "eq") == 0 || strcmp(op, "wildcard") == 0))) {
            char base[256];
            if (n - 6 < sizeof(base)) {
                memcpy(base, field, n - 6);
                base[n - 6] = 0;
                if (!text || seg_col(s, base) || !seg_col(s, field)) return NULL;
            }
        }
    }
    return field;
}
/******************************************************************************/
// Filter cache: a segment's matching rows for one query leaf, like OpenSearch/Elasticsearch's query cache. A
// dashboard's widgets share its filter, so each segment is scanned once for all of them. Keyed by the index, the segment's file
// (segments never change), its overlay's generation and the query's text.
typedef struct {
    char     *key;
    Bits      bits;        // or, for few rows, their list
    uint32_t *rows;
    uint32_t  nrows;
    size_t    bytes;       // of bits or rows
    size_t    cost;        // all it holds, its key too: a long query's key can be most of it
    GList    *node;
} FiltEnt;
static pthread_mutex_t filtLock = PTHREAD_MUTEX_INITIALIZER;
static GHashTable     *filtHash;
static GQueue          filtLru = G_QUEUE_INIT;
static size_t          filtBytes, filtMax = 128 * 1024 * 1024;
static CacheCounts     filtCounts;
LOCAL void filt_drop(FiltEnt *e)
{
    g_hash_table_remove(filtHash, e->key);
    g_queue_delete_link(&filtLru, e->node);
    filtBytes -= e->cost;
    free(e->key);
    free(e->bits);
    free(e->rows);
    free(e);
}
void arkstore_filter_cache(size_t maxBytes)
{
    pthread_mutex_lock(&filtLock);
    filtMax = maxBytes;
    while (filtLru.tail) filt_drop(filtLru.tail->data);
    pthread_mutex_unlock(&filtLock);
}
LOCAL char *filt_key(SR *sr, const CJ *query)
{
    CBuf kb = {0};
    cb_printf(&kb, "%s\t%s\t%llu\t", sr->index ? sr->index : "", sr->s->name, (unsigned long long)(sr->ov ? sr->ov->gen : 0));
    cb_cj(&kb, query);
    cb_need(&kb, 0);
    kb.p[kb.len] = 0;
    return kb.p;
}
LOCAL Bits filt_get(const char *key, uint32_t rows)
{
    Bits out = NULL;
    pthread_mutex_lock(&filtLock);
    FiltEnt *e = filtHash ? g_hash_table_lookup(filtHash, key) : NULL;
    if (e) {
        if (e->bits) {
            out = malloc(e->bytes);
            memcpy(out, e->bits, e->bytes);
        } else {
            out = bits_new(rows, 0);
            for (uint32_t i = 0; i < e->nrows; i++) bits_set(out, e->rows[i]);
        }
        g_queue_unlink(&filtLru, e->node);
        g_queue_push_head_link(&filtLru, e->node);
        filtCounts.hits++;
    } else {
        filtCounts.misses++;
    }
    pthread_mutex_unlock(&filtLock);
    return out;
}
LOCAL void filt_put(char *key, Bits b, uint32_t rows)
{
    size_t bytes = (nwords(rows) + 2) * sizeof(uint64_t);
    // a rare value's rows as a list, so many more filters fit
    uint64_t n = bits_count(b, rows);
    uint32_t *list = NULL;
    if (n * sizeof(uint32_t) * 2 < bytes) {
        list = malloc(sizeof(uint32_t) * (n ? n : 1));
        uint32_t k = 0;
        FOR_BITS(b, rows, r) list[k++] = r;
        bytes = sizeof(uint32_t) * n + 64;
    }
    size_t cost = (list ? sizeof(uint32_t) * (n ? n : 1) : bytes) + strlen(key) + 1 + sizeof(FiltEnt) + 64;
    pthread_mutex_lock(&filtLock);
    if (!filtMax || cost > filtMax / 8 || (filtHash && g_hash_table_contains(filtHash, key))) {
        pthread_mutex_unlock(&filtLock);
        free(key);
        free(list);
        return;
    }
    if (!filtHash) filtHash = g_hash_table_new(ark_str_hash, g_str_equal);
    FiltEnt *e = calloc(1, sizeof(FiltEnt));
    e->key = key;
    e->bytes = bytes;
    e->cost = cost;
    if (list) {
        e->rows = list;
        e->nrows = n;
    } else {
        e->bits = malloc(bytes);
        memcpy(e->bits, b, bytes);
    }
    g_queue_push_head(&filtLru, e);
    e->node = filtLru.head;
    g_hash_table_insert(filtHash, e->key, e);
    filtBytes += cost;
    while (filtBytes > filtMax && filtLru.tail) {
        filt_drop(filtLru.tail->data);
        filtCounts.evictions++;
    }
    pthread_mutex_unlock(&filtLock);
}
LOCAL Bits eval(Ctx *ctx, SR *sr, const CJ *node);

LOCAL Bits eval_leaf_scan(Ctx *ctx, SR *sr, const CJ *node);
LOCAL Bits eval_leaf_mask(Ctx *ctx, SR *sr, const CJ *node, Bits mask);
// A leaf one search is working out, the others with the same leaf wait for it instead of each scanning the column:
// a dashboard's widgets all start with the same new filter
typedef struct {
    pthread_cond_t cond;
    int            done;
    int            waiters;
} FiltFlight;
static pthread_mutex_t flightLock = PTHREAD_MUTEX_INITIALIZER;
static GHashTable     *flights;    // key -> FiltFlight

typedef Bits (*EvalFn)(Ctx *ctx, SR *sr, const CJ *node);
// The node's rows from the filter cache, else worked out by fn and kept
LOCAL Bits eval_cached(Ctx *ctx, SR *sr, const CJ *node, EvalFn fn)
{
    char *key = __atomic_load_n(&filtMax, __ATOMIC_RELAXED) ? filt_key(sr, node) : NULL;
    if (!key) return fn(ctx, sr, node);
    Bits hit = filt_get(key, sr->s->rows);
    if (hit) {
        free(key);
        return hit;
    }
    pthread_mutex_lock(&flightLock);
    if (!flights) flights = g_hash_table_new_full(ark_str_hash, g_str_equal, g_free, NULL);
    FiltFlight *f = g_hash_table_lookup(flights, key);
    if (f) {
        f->waiters++;
        while (!f->done && ctx_live(ctx)) {
            struct timespec ts;
            clock_gettime(CLOCK_REALTIME, &ts);
            ts.tv_nsec += 50 * 1000000;
            if (ts.tv_nsec >= 1000000000) {
                ts.tv_sec++;
                ts.tv_nsec -= 1000000000;
            }
            pthread_cond_timedwait(&f->cond, &flightLock, &ts);
        }
        int last = --f->waiters == 0 && f->done;
        pthread_mutex_unlock(&flightLock);
        if (last) {
            pthread_cond_destroy(&f->cond);
            free(f);
        }
        hit = filt_get(key, sr->s->rows);
        if (hit) {
            free(key);
            return hit;
        }
        // not kept, or this search was cancelled while it waited
        Bits b = fn(ctx, sr, node);
        if (!ctx->err) filt_put(key, b, sr->s->rows);
        else free(key);
        return b;
    }
    f = calloc(1, sizeof(FiltFlight));
    pthread_cond_init(&f->cond, NULL);
    g_hash_table_insert(flights, g_strdup(key), f);
    pthread_mutex_unlock(&flightLock);

    Bits b = fn(ctx, sr, node);

    pthread_mutex_lock(&flightLock);
    g_hash_table_remove(flights, key);
    pthread_mutex_unlock(&flightLock);
    if (!ctx->err) filt_put(key, b, sr->s->rows);
    else free(key);
    pthread_mutex_lock(&flightLock);
    f->done = 1;
    pthread_cond_broadcast(&f->cond);
    int none = f->waiters == 0;
    pthread_mutex_unlock(&flightLock);
    if (none) {
        pthread_cond_destroy(&f->cond);
        free(f);
    }
    return b;
}
LOCAL Bits eval_leaf(Ctx *ctx, SR *sr, const CJ *node)
{
    return eval_cached(ctx, sr, node, eval_leaf_scan);
}
LOCAL Bits eval_leaf_scan(Ctx *ctx, SR *sr, const CJ *node)
{
    return eval_leaf_mask(ctx, sr, node, NULL);
}
// The leaf's rows, only those in mask when it's given
LOCAL Bits eval_leaf_mask(Ctx *ctx, SR *sr, const CJ *node, Bits mask)
{
    Seg *s = sr->s;
    const char *field = cj_str(cj_get(node, "field"), NULL);
    const char *op = cj_str(cj_get(node, "op"), NULL);
    const CJ *value = cj_get(node, "value");
    Bits out = bits_new(s->rows, 0);
    if (!field || !op) {
        ctx_error(ctx, 400, "bad query node");
        return out;
    }
    if (strcmp(op, "lookup") == 0) {
        ctx_error(ctx, 400, "terms lookups must be resolved before the search");
        return out;
    }
    const char *col = query_field(s, field, op);
    char *base = NULL;
    if (!col) {
        base = g_strndup(field, strlen(field) - 6);
        col = base;
    }
    Col *c = seg_col(s, col);
    if (c) {
        // the dictionary first: a value the segment doesn't have needs none of its rows
        Matcher m;
        if (build_matcher(ctx, s, c, op, value, &m) && !m_empty(&m, c->ndict)) {
            if (m_all_rows(&m, s, c)) {
                // every row has one value and every value matches, a time range covering the segment: no codes needed
                if (mask) memcpy(out, mask, 8 * (nwords(s->rows) + 2));
                else {
                    free(out);
                    out = bits_new(s->rows, 1);
                }
            } else if (!seg_load_col(s, c)) ctx_error(ctx, 500, "%s: can't read %s", s->name, c->name);
            else scan_col(s, c, &m, out, mask);
        }
        free(m.set);
    } else if (strcmp(op, "exists") == 0) {
        // an object, http, exists where any field under it does
        size_t fl = strlen(col);
        for (int i = 0; i < s->ncols && !ctx->err; i++) {
            Col *sc = &s->cols[i];
            if (strncmp(sc->name, col, fl) != 0 || sc->name[fl] != '.' || (sc->flags & CF_INDEXONLY)) continue;
            Matcher m = {.kind = M_EXISTS};
            if (!seg_load_col(s, sc)) ctx_error(ctx, 500, "%s: can't read %s", s->name, sc->name);
            else scan_col(s, sc, &m, out, mask);
        }
    }
    // Docs whose field the viewer changed are checked one by one
    GPtrArray *idl[2];
    ov_ids(sr->ov, col, &idl[0], &idl[1]);
    int otype = c ? (int)c->type : arkstore_is_ip_field(ctx->db, col) ? T_IP : -1;
    // an in list's text once, a long list against many changed docs would otherwise be their product
    GHashTable *inSet = NULL;
    if ((idl[0] || idl[1]) && otype != T_IP && strcmp(op, "in") == 0 && value && value->type == CJ_ARR && value->len > 8) {
        inSet = g_hash_table_new_full(ark_str_hash, g_str_equal, g_free, NULL);
        CBuf vt = {0};
        for (const CJ *v = value->child; v; v = v->next) {
            if (v->type == CJ_OBJ || v->type == CJ_ARR || v->type == CJ_NULL) continue;
            vt.len = 0;
            cj_text(v, &vt);
            g_hash_table_add(inSet, g_strndup(vt.p ? vt.p : "", vt.len));
        }
        free(vt.p);
    }
    for (int l = 0; l < 2; l++) {
        for (guint i = 0; idl[l] && i < idl[l]->len; i++) {
            const char *id = g_ptr_array_index(idl[l], i);
            int64_t row = seg_find_id(s, id, strlen(id));
            if (row < 0 || (mask && !bit_in(mask, s->rows, row))) continue;
            Entry *e = doc_field(ctx, sr, row, id, col);
            if (entry_matches(ctx, e, op, value, otype, inSet)) bits_set(out, row);
            else bits_clear(out, row);
            if (e) entry_free(e);
        }
    }
    if (inSet) g_hash_table_destroy(inSet);
    g_free(base);
    return out;
}
/******************************************************************************/
// An and's term, and about how many rows it matches
typedef struct {
    CJ      *node;
    int      pos;
    uint64_t est;
} AndTerm;
LOCAL int and_term_cmp(const void *a, const void *b)
{
    const AndTerm *x = a, *y = b;
    if (x->est != y->est) return x->est < y->est ? -1 : 1;
    return x->pos - y->pos;
}
// About how many rows a leaf matches, from its column's doc counts; the segment's rows when it can't tell cheaply
LOCAL uint64_t leaf_est(Ctx *ctx, SR *sr, const CJ *node)
{
    Seg *s = sr->s;
    const char *field = cj_str(cj_get(node, "field"), NULL);
    const char *op = cj_str(cj_get(node, "op"), NULL);
    if (!field || !op) return s->rows;
    if (strcmp(op, "eq") != 0 && strcmp(op, "in") != 0 && strcmp(op, "range") != 0) return s->rows;
    const char *col = query_field(s, field, op);
    Col *c = col ? seg_col(s, col) : NULL;
    // overlaid docs may add the field, so no column only means few
    if (!c) return 0;
    // only where the counts are cheap: already made, or a small dictionary of a column already read
    int counts = __atomic_load_n(&c->docCounts, __ATOMIC_ACQUIRE) != NULL ||
                 (c->ndict <= 4096 && __atomic_load_n(&c->loaded, __ATOMIC_ACQUIRE));
    if (!counts) return s->rows;
    Matcher m;
    uint64_t est = s->rows;
    if (build_matcher(ctx, s, c, op, cj_get(node, "value"), &m)) {
        if (m_empty(&m, c->ndict)) est = 0;
        else if (seg_load_col(s, c)) est = match_rows(s, c, &m);
    }
    free(m.set);
    return est;
}
/******************************************************************************/
// The node's rows within mask, a new bitmap
LOCAL Bits eval_masked(Ctx *ctx, SR *sr, const CJ *node, Bits mask)
{
    uint32_t rows = sr->s->rows;
    size_t nw = nwords(rows);
    Bits out = bits_new(rows, 0);
    if (!node || node->type != CJ_OBJ || cj_get(node, "all")) {
        for (size_t i = 0; i < nw; i++) out[i] = mask[i];
        return out;
    }
    if (cj_get(node, "none")) return out;
    const CJ *x;
    if ((x = cj_get(node, "and"))) {
        for (size_t i = 0; i < nw; i++) out[i] = mask[i];
        for (CJ *c = x->type == CJ_ARR ? x->child : NULL; c && ctx_live(ctx); c = c->next) {
            Bits b = eval_masked(ctx, sr, c, out);
            free(out);
            out = b;
            if (!bits_any(out, rows)) break;
        }
        return out;
    }
    if ((x = cj_get(node, "or"))) {
        for (CJ *c = x->type == CJ_ARR ? x->child : NULL; c && ctx_live(ctx); c = c->next) {
            Bits b = eval_masked(ctx, sr, c, mask);
            for (size_t i = 0; i < nw; i++) out[i] |= b[i];
            free(b);
        }
        return out;
    }
    if ((x = cj_get(node, "not"))) {
        Bits b = eval_masked(ctx, sr, x, mask);
        for (size_t i = 0; i < nw; i++) out[i] = mask[i] & ~b[i];
        free(b);
        return out;
    }
    free(out);
    // a leaf a search already worked out whole is cheaper used than scanned again
    char *key = __atomic_load_n(&filtMax, __ATOMIC_RELAXED) ? filt_key(sr, node) : NULL;
    Bits hit = key ? filt_get(key, rows) : NULL;
    free(key);
    if (hit) {
        for (size_t i = 0; i < nw; i++) hit[i] &= mask[i];
        return hit;
    }
    return eval_leaf_mask(ctx, sr, node, mask);
}
// The query's shape checked before any segment is read: a node that isn't an object, an and/or without a list or an
// unknown op would otherwise match every row, the wrong way round for a forced expression or a role's limit
LOCAL const char *query_check(const CJ *node, int depth)
{
    static const char *const ops[] = {"eq", "in", "exists", "lookup", "match", "phrase", "prefix", "range", "regexp", "wildcard", NULL};
    if (depth > 512) return "the query is nested too deep";
    if (!node || node->type != CJ_OBJ) return "a query node isn't an object";
    if (cj_get(node, "all") || cj_get(node, "none")) return NULL;
    const CJ *x;
    if ((x = cj_get(node, "and")) || (x = cj_get(node, "or"))) {
        if (x->type != CJ_ARR) return "and and or take a list of query nodes";
        for (const CJ *c = x->child; c; c = c->next) {
            const char *bad = query_check(c, depth + 1);
            if (bad) return bad;
        }
        return NULL;
    }
    if ((x = cj_get(node, "not"))) return query_check(x, depth + 1);
    const char *op = cj_str(cj_get(node, "op"), NULL);
    if (!cj_str(cj_get(node, "field"), NULL) || !op) return "bad query node";
    for (int i = 0; ops[i]; i++)
        if (strcmp(op, ops[i]) == 0) return NULL;
    return "unknown query op";
}
LOCAL Bits eval(Ctx *ctx, SR *sr, const CJ *node)
{
    uint32_t rows = sr->s->rows;
    if (!node || node->type != CJ_OBJ) return bits_new(rows, 1);
    if (cj_get(node, "all")) return bits_new(rows, 1);
    if (cj_get(node, "none")) return bits_new(rows, 0);
    const CJ *x;
    if ((x = cj_get(node, "and"))) {
        Bits out = bits_new(rows, 1);
        int first = 1;
        // the terms matching fewest rows first, so the rest only look at what's left
        int nt = 0;
        for (CJ *c = x->type == CJ_ARR ? x->child : NULL; c; c = c->next) nt++;
        AndTerm *terms = malloc(sizeof(AndTerm) * (nt ? nt : 1));
        nt = 0;
        for (CJ *c = x->type == CJ_ARR ? x->child : NULL; c; c = c->next, nt++) {
            terms[nt].node = c;
            terms[nt].pos = nt;
            terms[nt].est = leaf_est(ctx, sr, c);
        }
        qsort(terms, nt, sizeof(AndTerm), and_term_cmp);
        for (int ti = 0; ti < nt && ctx_live(ctx); ti++) {
            CJ *c = terms[ti].node;
            // once few rows are left the rest only look at those, the first terms whole so they can be kept
            if (!first && bits_count(out, rows) < rows / 16) {
                Bits b = eval_masked(ctx, sr, c, out);
                free(out);
                out = b;
            } else {
                Bits b = eval(ctx, sr, c);
                for (size_t i = 0; i < nwords(rows); i++) out[i] &= b[i];
                free(b);
            }
            first = 0;
            if (!bits_any(out, rows)) break;
        }
        free(terms);
        return out;
    }
    if ((x = cj_get(node, "or"))) {
        Bits out = bits_new(rows, 0);
        for (CJ *c = x->type == CJ_ARR ? x->child : NULL; c && ctx_live(ctx); c = c->next) {
            Bits b = eval(ctx, sr, c);
            for (size_t i = 0; i < nwords(rows); i++) out[i] |= b[i];
            free(b);
        }
        return out;
    }
    if ((x = cj_get(node, "not"))) {
        Bits b = eval(ctx, sr, x);
        Bits all = bits_new(rows, 1);
        for (size_t i = 0; i < nwords(rows); i++) all[i] &= ~b[i];
        free(b);
        return all;
    }
    return eval_leaf(ctx, sr, node);
}
/******************************************************************************/
// The matching rows of a segment, without the deleted docs
/******************************************************************************/
// Column preload: the aggregations' columns of every matching segment decompressed in parallel before they run, rather
// than one segment after another as each aggregation reaches it
typedef struct {
    Seg            *s;
    Col            *c;
    const char     *op;       // a query leaf's: its column only when the dictionary has a match
    const CJ       *value;
    const int      *cancel;   // the search's
    int             counts;   // its doc counts too, for a segment every row matches
    pthread_mutex_t *lock;
    pthread_cond_t  *cond;
    int             *left;
} LoadTask;
static GThreadPool *loadPool, *pairPool, *evalPool, *bucketPool, *parPool;
static int          loadThreads = 8;
void arkstore_load_threads(int n)
{
    if (n < 1) n = 1;
    loadThreads = n;
    GThreadPool *pools[5] = {loadPool, pairPool, evalPool, bucketPool, parPool};
    for (int i = 0; i < 5; i++)
        if (pools[i]) g_thread_pool_set_max_threads(pools[i], n, NULL);
}
// fn(arg, i) for each i under n, by this thread and what the pool has free of loadThreads - 1 others. Returns when all are
// done; a helper that only gets a thread later finds nothing left, and by then arg can be gone.
typedef struct {
    void          (*fn)(void *arg, int i);
    void           *arg;
    int             n, next, done, refs;
    pthread_mutex_t lock;
    pthread_cond_t  cond;
} ParJob;
LOCAL void par_work(ParJob *j)
{
    int i;
    while ((i = __atomic_fetch_add(&j->next, 1, __ATOMIC_RELAXED)) < j->n) {
        j->fn(j->arg, i);
        pthread_mutex_lock(&j->lock);
        if (++j->done == j->n) pthread_cond_signal(&j->cond);
        pthread_mutex_unlock(&j->lock);
    }
}
LOCAL void par_unref(ParJob *j)
{
    if (__atomic_sub_fetch(&j->refs, 1, __ATOMIC_ACQ_REL)) return;
    pthread_mutex_destroy(&j->lock);
    pthread_cond_destroy(&j->cond);
    free(j);
}
LOCAL void par_task(gpointer data, gpointer user)
{
    (void)user;
    par_work(data);
    par_unref(data);
}
LOCAL void par_run(void (*fn)(void *arg, int i), void *arg, int n)
{
    int helpers = (n < loadThreads ? n : loadThreads) - 1;
    if (helpers < 1) {
        for (int i = 0; i < n; i++) fn(arg, i);
        return;
    }
    static pthread_mutex_t poolLock = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&poolLock);
    if (!parPool) parPool = g_thread_pool_new(par_task, NULL, loadThreads, FALSE, NULL);
    pthread_mutex_unlock(&poolLock);
    ParJob *j = calloc(1, sizeof(ParJob));
    *j = (ParJob){.fn = fn, .arg = arg, .n = n, .refs = helpers + 1};
    pthread_mutex_init(&j->lock, NULL);
    pthread_cond_init(&j->cond, NULL);
    for (int i = 0; i < helpers; i++) g_thread_pool_push(parPool, j, NULL);
    par_work(j);
    pthread_mutex_lock(&j->lock);
    while (j->done < n) pthread_cond_wait(&j->cond, &j->lock);
    pthread_mutex_unlock(&j->lock);
    par_unref(j);
}
LOCAL void load_task(gpointer data, gpointer user)
{
    (void)user;
    LoadTask *t = data;
    int load = 1;
    // a text scan, regexp, wildcard, match or phrase, would run over the dictionary here and again in the search:
    // its column is loaded without asking whether the dictionary has a match
    int scan = t->op && (!strcmp(t->op, "regexp") || !strcmp(t->op, "wildcard") || !strcmp(t->op, "match") || !strcmp(t->op, "phrase"));
    if (t->op && !scan) {
        Ctx dummy;
        memset(&dummy, 0, sizeof(dummy));
        dummy.cancel = t->cancel;
        Matcher m;
        int built = build_matcher(&dummy, t->s, t->c, t->op, t->value, &m);
        // the dictionary has no match, or every row matches, either way the leaf needs no codes
        if (strcmp(t->op, "exists") != 0) load = built && !m_empty(&m, t->c->ndict) && !m_all_rows(&m, t->s, t->c);
        else load = !built || !m_all_rows(&m, t->s, t->c);
        free(m.set);
        free(dummy.err);
    }
    if (load) {
        seg_load_col(t->s, t->c);
        seg_load_dict(t->s, t->c);
        if (t->counts) col_doc_counts(t->s, t->c);
    }
    __atomic_store_n(&t->c->preloading, 0, __ATOMIC_RELEASE);
    pthread_mutex_lock(t->lock);
    if (--*t->left == 0) pthread_cond_signal(t->cond);
    pthread_mutex_unlock(t->lock);
}
LOCAL void agg_fields(const CJ *aggs, GHashTable *fields);
LOCAL void agg_fields_one(const CJ *a, GHashTable *fields)
{
    for (const CJ *t = a->type == CJ_OBJ ? a->child : NULL; t; t = t->next) {
        if (t->type != CJ_OBJ) continue;
        if (strcmp(t->key, "aggs") == 0 || strcmp(t->key, "aggregations") == 0) {
            agg_fields(t, fields);
            continue;
        }
        const char *f = cj_str(cj_get(t, "field"), NULL);
        if (f) g_hash_table_add(fields, (gpointer)f);
        const char *sp = cj_str(cj_get(t, "_special"), NULL);
        if (sp) {
            g_hash_table_add(fields, "destination.ip");
            if (strncmp(sp, "ipPort", 6) == 0) g_hash_table_add(fields, "destination.port");
            else g_hash_table_add(fields, "source.ip");
        }
    }
}
LOCAL void agg_fields(const CJ *aggs, GHashTable *fields)
{
    for (const CJ *a = aggs && aggs->type == CJ_OBJ ? aggs->child : NULL; a; a = a->next) agg_fields_one(a, fields);
}
LOCAL void run_loads(GArray *tasks, pthread_mutex_t *lockp, pthread_cond_t *condp, int *leftp);
LOCAL void preload_cols(Ctx *ctx, const CJ *aggs, Bits *bits)
{
    if (ctx->big) return;   // every segment's columns at once is what a big search can't hold
    GHashTable *fields = g_hash_table_new(ark_str_hash, g_str_equal);
    agg_fields(aggs, fields);
    GArray *tasks = g_array_new(FALSE, FALSE, sizeof(LoadTask));
    pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
    int left = 0;
    GHashTableIter it;
    gpointer k;
    for (int si = 0; si < ctx->nsr; si++) {
        if (!bits[si]) continue;
        int full = bits_full(bits[si], ctx->srs[si].s->rows);
        g_hash_table_iter_init(&it, fields);
        while (g_hash_table_iter_next(&it, &k, NULL)) {
            Col *c = seg_col(ctx->srs[si].s, k);
            if (!c || (__atomic_load_n(&c->loaded, __ATOMIC_ACQUIRE) && __atomic_load_n(&c->dictLoaded, __ATOMIC_ACQUIRE) &&
                       (!full || __atomic_load_n(&c->docCounts, __ATOMIC_ACQUIRE)))) continue;
            // another search's preload has it
            if (__atomic_exchange_n(&c->preloading, 1, __ATOMIC_ACQ_REL)) continue;
            LoadTask t = {.s = ctx->srs[si].s, .c = c, .counts = full, .lock = &lock, .cond = &cond, .left = &left};
            g_array_append_val(tasks, t);
        }
    }
    g_hash_table_destroy(fields);
    run_loads(tasks, &lock, &cond, &left);
}
// The query's leaves
LOCAL void query_leaves(const CJ *node, GPtrArray *out)
{
    if (!node || node->type != CJ_OBJ) return;
    const CJ *x;
    if ((x = cj_get(node, "and")) || (x = cj_get(node, "or"))) {
        for (const CJ *c = x->type == CJ_ARR ? x->child : NULL; c; c = c->next) query_leaves(c, out);
        return;
    }
    if ((x = cj_get(node, "not"))) {
        query_leaves(x, out);
        return;
    }
    if (cj_get(node, "field") && cj_get(node, "op")) g_ptr_array_add(out, (gpointer)node);
}
// The query's columns of the segments it isn't kept for, in parallel before the segments are searched one by one
LOCAL void preload_query(Ctx *ctx, const CJ *query)
{
    if (!query || query->type != CJ_OBJ || ctx->big) return;
    GPtrArray *leaves = g_ptr_array_new();
    query_leaves(query, leaves);
    if (!leaves->len) {
        g_ptr_array_free(leaves, TRUE);
        return;
    }
    GArray *tasks = g_array_new(FALSE, FALSE, sizeof(LoadTask));
    pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
    int left = 0;
    for (int si = 0; si < ctx->nsr; si++) {
        SR *sr = &ctx->srs[si];
        Seg *sg = sr->s;
        if (ctx->need && !ctx->need[si]) continue;
        if (__atomic_load_n(&filtMax, __ATOMIC_RELAXED)) {
            char *key = filt_key(sr, query);
            pthread_mutex_lock(&filtLock);
            int kept = filtHash && g_hash_table_contains(filtHash, key);
            pthread_mutex_unlock(&filtLock);
            free(key);
            if (kept) continue;
        }
        for (guint i = 0; i < leaves->len; i++) {
            const CJ *node = g_ptr_array_index(leaves, i);
            const char *field = cj_str(cj_get(node, "field"), NULL);
            const char *op = cj_str(cj_get(node, "op"), NULL);
            if (!field || !op || strcmp(op, "lookup") == 0) continue;
            const char *col = query_field(sg, field, op);
            char *base = col ? NULL : g_strndup(field, strlen(field) - 6);
            Col *c = seg_col(sg, col ? col : base);
            g_free(base);
            if (!c || __atomic_load_n(&c->loaded, __ATOMIC_ACQUIRE)) continue;
            if (__atomic_exchange_n(&c->preloading, 1, __ATOMIC_ACQ_REL)) continue;
            LoadTask t = {.s = sg, .c = c, .op = op, .value = cj_get(node, "value"), .cancel = ctx->cancel, .lock = &lock, .cond = &cond, .left = &left};
            g_array_append_val(tasks, t);
        }
    }
    g_ptr_array_free(leaves, TRUE);
    run_loads(tasks, &lock, &cond, &left);
}
LOCAL void run_loads(GArray *tasks, pthread_mutex_t *lockp, pthread_cond_t *condp, int *leftp)
{
    if (tasks->len == 1) __atomic_store_n(&g_array_index(tasks, LoadTask, 0).c->preloading, 0, __ATOMIC_RELEASE);
    if (tasks->len >= 2) {
        static pthread_mutex_t poolLock = PTHREAD_MUTEX_INITIALIZER;
        pthread_mutex_lock(&poolLock);
        if (!loadPool) loadPool = g_thread_pool_new(load_task, NULL, loadThreads, FALSE, NULL);
        pthread_mutex_unlock(&poolLock);
        *leftp = tasks->len;
        for (guint i = 0; i < tasks->len; i++) g_thread_pool_push(loadPool, &g_array_index(tasks, LoadTask, i), NULL);
        pthread_mutex_lock(lockp);
        while (*leftp > 0) pthread_cond_wait(condp, lockp);
        pthread_mutex_unlock(lockp);
    }
    g_array_free(tasks, TRUE);
}
LOCAL Bits eval_top(Ctx *ctx, SR *sr, const CJ *query)
{
    // a whole and/or/not is kept too: a dashboard's widgets share it, and one works it out while the others wait
    int composite = query && query->type == CJ_OBJ && (cj_get(query, "and") || cj_get(query, "or") || cj_get(query, "not"));
    Bits b = composite ? eval_cached(ctx, sr, query, eval) : eval(ctx, sr, query);
    if (sr->ov && g_hash_table_size(sr->ov->deleted) && !ctx->withDeleted) {
        GHashTableIter it;
        gpointer k, v;
        g_hash_table_iter_init(&it, sr->ov->deleted);
        while (g_hash_table_iter_next(&it, &k, &v)) {
            int64_t row = seg_find_id(sr->s, k, strlen(k));
            if (row >= 0) bits_clear(b, row);
        }
    }
    bits_narrow(b, sr->s->rows);
    return b;
}

// The query's rows of the segments without overlaid docs, in parallel; the others are left to the caller, in order
typedef struct {
    Ctx             c;
    SR             *sr;
    const CJ       *query;
    Bits           *out;
    pthread_mutex_t *lock;
    pthread_cond_t  *cond;
    int            *left;
} EvalTask;
LOCAL void eval_task(gpointer data, gpointer user)
{
    (void)user;
    EvalTask *t = data;
    *t->out = eval_top(&t->c, t->sr, t->query);
    seg_done(&t->c, t->sr);
    pthread_mutex_lock(t->lock);
    if (--*t->left == 0) pthread_cond_signal(t->cond);
    pthread_mutex_unlock(t->lock);
}
LOCAL void eval_parallel(Ctx *ctx, const CJ *query, Bits *bits)
{
    if (ctx->nsr < 2 || !query) return;
    GArray *tasks = g_array_new(FALSE, FALSE, sizeof(EvalTask));
    pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
    int left = 0;
    for (int si = 0; si < ctx->nsr; si++) {
        SR *sr = &ctx->srs[si];
        if (ctx->need && !ctx->need[si]) continue;
        // an overlaid doc is read with the search's scratch, that segment stays in order
        if (sr->ov && (g_hash_table_size(sr->ov->fields) || g_hash_table_size(sr->ov->deleted))) continue;
        EvalTask t = {.c = *ctx, .sr = sr, .query = query, .out = &bits[si], .lock = &lock, .cond = &cond, .left = &left};
        t.c.err = NULL;
        g_array_append_val(tasks, t);
    }
    if (tasks->len >= 2) {
        static pthread_mutex_t poolLock = PTHREAD_MUTEX_INITIALIZER;
        pthread_mutex_lock(&poolLock);
        if (!evalPool) evalPool = g_thread_pool_new(eval_task, NULL, loadThreads, FALSE, NULL);
        pthread_mutex_unlock(&poolLock);
        left = tasks->len;
        for (guint i = 0; i < tasks->len; i++) g_thread_pool_push(evalPool, &g_array_index(tasks, EvalTask, i), NULL);
        pthread_mutex_lock(&lock);
        while (left > 0) pthread_cond_wait(&cond, &lock);
        pthread_mutex_unlock(&lock);
        for (guint i = 0; i < tasks->len; i++) {
            EvalTask *t = &g_array_index(tasks, EvalTask, i);
            if (t->c.err && !ctx->err) {
                ctx->err = t->c.err;
                ctx->status = t->c.status;
            } else free(t->c.err);
        }
    }
    g_array_free(tasks, TRUE);
}

/******************************************************************************/
// Typed values, for comparing and bucketing across segments
/******************************************************************************/
typedef struct {
    char        t;        // 0 missing, 'S' string, 'I' ip, 'N' int, 'B' bool, 'D' double
    int64_t     i;
    double      d;
    const char *s;
    uint32_t    len;
    uint8_t     ip[16];
} TVal;

LOCAL void tval(Seg *s, Col *c, uint32_t code, TVal *v)
{
    memset(v, 0, sizeof(*v));
    switch (c->type) {
    case T_KEYWORD:
    case T_RAW: v->t = 'S'; v->s = col_kw(s, c, code, &v->len); break;
    case T_IP: v->t = 'I'; memcpy(v->ip, c->dip + (size_t)code * 16, 16); break;
    case T_INT: v->t = 'N'; v->i = c->di[code]; v->d = c->di[code]; break;
    case T_BOOL: v->t = 'B'; v->i = c->di[code]; v->d = c->di[code]; break;
    case T_DBL: v->t = 'D'; v->d = c->dd[code]; break;
    }
}
LOCAL int tval_num(const TVal *v)
{
    return v->t == 'N' || v->t == 'B' || v->t == 'D';
}
LOCAL int tval_cmp(const TVal *a, const TVal *b)
{
    if (tval_num(a) && tval_num(b)) {
        if ((a->t == 'N' || a->t == 'B') && (b->t == 'N' || b->t == 'B')) return a->i < b->i ? -1 : a->i > b->i;
        return a->d < b->d ? -1 : a->d > b->d;
    }
    if (a->t != b->t) return a->t < b->t ? -1 : 1;
    if (a->t == 'I') return memcmp(a->ip, b->ip, 16);
    uint32_t n = a->len < b->len ? a->len : b->len;
    int c = memcmp(a->s, b->s, n);
    if (c) return c;
    return a->len < b->len ? -1 : a->len > b->len;
}
LOCAL void tval_json(const TVal *v, CBuf *b)
{
    switch (v->t) {
    case 'S': cb_str(b, v->s, v->len); break;
    case 'I': {
        char tmp[64];
        ip_format(v->ip, tmp, sizeof(tmp));
        cb_str(b, tmp, strlen(tmp));
        break;
    }
    case 'N':
    case 'B': cb_int(b, v->i); break;
    case 'D': cb_dbl(b, v->d); break;
    default: cb_puts(b, "null");
    }
}
// As bytes, a hash key that's the same for the same value in every segment
LOCAL GBytes *tval_key(const TVal *v)
{
    char buf[17];
    switch (v->t) {
    case 'S': {
        char *p = g_malloc(v->len + 1);
        p[0] = 'S';
        memcpy(p + 1, v->s, v->len);
        return g_bytes_new_take(p, v->len + 1);
    }
    case 'I':
        buf[0] = 'I';
        memcpy(buf + 1, v->ip, 16);
        return g_bytes_new(buf, 17);
    case 'D':
        if (fabs(v->d) < 9.2e18 && v->d == (double)(int64_t)v->d) {
            buf[0] = 'N';
            int64_t i = (int64_t)v->d;
            memcpy(buf + 1, &i, 8);
            return g_bytes_new(buf, 9);
        }
        buf[0] = 'D';
        memcpy(buf + 1, &v->d, 8);
        return g_bytes_new(buf, 9);
    default:
        buf[0] = v->t;
        memcpy(buf + 1, &v->i, 8);
        return g_bytes_new(buf, 9);
    }
}
LOCAL uint64_t hash_bytes64(const void *p, size_t n);
// hash_bytes64 of tval_key(v)'s bytes, without making them
LOCAL uint64_t tval_hash(const TVal *v)
{
    char buf[256];
    switch (v->t) {
    case 'S': {
        char *p = v->len + 1 <= sizeof(buf) ? buf : malloc(v->len + 1);
        p[0] = 'S';
        memcpy(p + 1, v->s, v->len);
        uint64_t h = hash_bytes64(p, v->len + 1);
        if (p != buf) free(p);
        return h;
    }
    case 'I':
        buf[0] = 'I';
        memcpy(buf + 1, v->ip, 16);
        return hash_bytes64(buf, 17);
    case 'D':
        if (fabs(v->d) < 9.2e18 && v->d == (double)(int64_t)v->d) {
            buf[0] = 'N';
            int64_t i = (int64_t)v->d;
            memcpy(buf + 1, &i, 8);
            return hash_bytes64(buf, 9);
        }
        buf[0] = 'D';
        memcpy(buf + 1, &v->d, 8);
        return hash_bytes64(buf, 9);
    default:
        buf[0] = v->t;
        memcpy(buf + 1, &v->i, 8);
        return hash_bytes64(buf, 9);
    }
}
LOCAL void key_tval(GBytes *k, TVal *v)
{
    gsize n;
    const char *p = g_bytes_get_data(k, &n);
    memset(v, 0, sizeof(*v));
    v->t = p[0];
    switch (v->t) {
    case 'S': v->s = p + 1; v->len = n - 1; break;
    case 'I': memcpy(v->ip, p + 1, 16); break;
    case 'D': memcpy(&v->d, p + 1, 8); break;
    default: memcpy(&v->i, p + 1, 8); v->d = v->i; break;
    }
}
// The code range of a typed value in a column
LOCAL int tval_codes(Seg *s, Col *c, const TVal *v, uint32_t *lo, uint32_t *hi)
{
    *lo = *hi = 0;
    if (!seg_load_dict(s, c)) return 0;
    if (v->t == 'S' && (c->type == T_KEYWORD || c->type == T_RAW)) {
        *lo = kw_bound(s, c, v->s, v->len, 0);
        *hi = kw_bound(s, c, v->s, v->len, 1);
    } else if (v->t == 'I' && c->type == T_IP) {
        *lo = ip_bound(c, v->ip, 0);
        *hi = ip_bound(c, v->ip, 1);
    } else if (tval_num(v) && is_numeric(c)) {
        NumV n = v->t == 'D' ? (NumV){0, 0, v->d} : (NumV){1, v->i, (double)v->i};
        *lo = num_bound(c, &n, 0);
        *hi = num_bound(c, &n, 1);
    } else {
        return 0;
    }
    return *lo < *hi;
}

/******************************************************************************/
// Sorting hits
/******************************************************************************/
typedef struct {
    const char *field;
    int         desc;
} SortKey;

typedef struct {
    SR      *sr;
    uint32_t row;
    uint32_t code[MAX_SORT];   // UINT32_MAX missing
    TVal     v[MAX_SORT];
} Cand;

typedef struct {
    SortKey *keys;
    int      nkeys;
    Col     *cols[MAX_SORT];  // of the segment being scanned
} SortCtx;

LOCAL int cand_cmp_codes(const SortCtx *sc, const Cand *a, const Cand *b)
{
    for (int i = 0; i < sc->nkeys; i++) {
        uint32_t x = a->code[i], y = b->code[i];
        if (x == y) continue;
        if (x == UINT32_MAX) return 1;   // missing last
        if (y == UINT32_MAX) return -1;
        int c = x < y ? -1 : 1;
        return sc->keys[i].desc ? -c : c;
    }
    return a->row < b->row ? -1 : a->row > b->row;
}
// Below 0 when x comes before y, a missing value (no type) after every other either way
LOCAL int sort_cmp(const TVal *x, const TVal *y, int desc)
{
    if (!x->t || !y->t) return !x->t - !y->t;
    int c = tval_cmp(x, y);
    return desc ? -c : c;
}
LOCAL int cand_cmp_vals(const SortCtx *sc, const Cand *a, const Cand *b)
{
    for (int i = 0; i < sc->nkeys; i++) {
        int c = sort_cmp(&a->v[i], &b->v[i], sc->keys[i].desc);
        if (c) return c;
    }
    if (a->sr != b->sr) return a->sr < b->sr ? -1 : 1;
    return a->row < b->row ? -1 : a->row > b->row;
}
LOCAL void cand_codes(const SortCtx *sc, Cand *cd, uint32_t *codes)
{
    for (int i = 0; i < sc->nkeys; i++) {
        Col *c = sc->cols[i];
        cd->code[i] = UINT32_MAX;
        if (!c) continue;
        int isArray, present;
        uint32_t n = col_row(c, cd->row, codes, MAX_ROW_VALUES, &isArray, &present);
        for (uint32_t k = 0; k < n; k++) {
            uint32_t x = codes[k];
            // ES sorts a multi valued field by its min ascending and its max descending
            if (cd->code[i] == UINT32_MAX || (sc->keys[i].desc ? x > cd->code[i] : x < cd->code[i])) cd->code[i] = x;
        }
    }
}
// Heap of the best k, the root is the worst kept
LOCAL void heap_down(SortCtx *sc, Cand *h, int n, int i)
{
    while (1) {
        int l = 2 * i + 1, r = l + 1, m = i;
        if (l < n && cand_cmp_codes(sc, &h[l], &h[m]) > 0) m = l;
        if (r < n && cand_cmp_codes(sc, &h[r], &h[m]) > 0) m = r;
        if (m == i) return;
        Cand t = h[i];
        h[i] = h[m];
        h[m] = t;
        i = m;
    }
}
LOCAL void heap_up(SortCtx *sc, Cand *h, int i)
{
    while (i > 0) {
        int p = (i - 1) / 2;
        if (cand_cmp_codes(sc, &h[i], &h[p]) <= 0) return;
        Cand t = h[i];
        h[i] = h[p];
        h[p] = t;
        i = p;
    }
}
static const SortCtx *qsortCtx;
LOCAL int qs_vals(const void *a, const void *b)
{
    return cand_cmp_vals(qsortCtx, a, b);
}
static pthread_mutex_t qsortLock = PTHREAD_MUTEX_INITIALIZER;
LOCAL void cands_sort(const SortCtx *sc, GArray *cands)
{
    pthread_mutex_lock(&qsortLock);
    qsortCtx = sc;
    qsort(cands->data, cands->len, sizeof(Cand), qs_vals);
    pthread_mutex_unlock(&qsortLock);
}
// A segment and the first and last values its rows can have for the sort's first key, from the column's min and max in
// the footer, or for a keyword or an ip the ends of its dictionary. known is 0 until that is read. One with no values has
// no types.
typedef struct {
    int  si;
    int  known;
    TVal first, last;
} SortSeg;
LOCAL SortSeg sort_seg(Seg *s, int si, const SortKey *key)
{
    SortSeg ss = {.si = si, .known = 1};
    Col *c = seg_col(s, key->field);
    if (!c || !c->ndict) return ss;
    if (!is_numeric(c)) {
        ss.known = 0;
        return ss;
    }
    TVal mn = {0}, mx = {0};
    if (c->type == T_DBL) {
        mn.t = mx.t = 'D';
        mn.d = c->minD;
        mx.d = c->maxD;
    } else {
        mn.t = mx.t = c->type == T_BOOL ? 'B' : 'N';
        mn.d = mn.i = c->minI;
        mx.d = mx.i = c->maxI;
    }
    ss.first = key->desc ? mx : mn;
    ss.last = key->desc ? mn : mx;
    return ss;
}
// The segments only reading tells about, then those with the best first value
LOCAL int sort_seg_cmp(gconstpointer a, gconstpointer b, gpointer desc)
{
    const SortSeg *x = a, *y = b;
    if (x->known != y->known) return x->known - y->known;
    int c = x->known ? sort_cmp(&x->first, &y->first, GPOINTER_TO_INT(desc)) : 0;
    return c ? c : x->si - y->si;
}
// A few segments at once, each its best k rows
typedef struct {
    Ctx           *ctx;
    const SortCtx *sc;
    Bits          *bits;
    uint64_t       k;
    SortSeg       *segs;    // the ones done now
    Cand         **heap;
    int           *hn;
} SortWork;
// The first and last value of a keyword or ip column, its dictionary is in order
LOCAL void sort_ends(void *arg, int i)
{
    SortWork *w = arg;
    SortSeg *ss = &w->segs[i];
    const SortKey *key = &w->sc->keys[0];
    Seg *s = w->ctx->srs[ss->si].s;
    Col *c = seg_col(s, key->field);
    if (ss->known || c->type == T_RAW || !seg_load_dict(s, c)) return;
    tval(s, c, key->desc ? c->ndict - 1 : 0, &ss->first);
    tval(s, c, key->desc ? 0 : c->ndict - 1, &ss->last);
}
// The segment's best k by codes, and their values to merge with the other segments
LOCAL void sort_scan(void *arg, int i)
{
    SortWork *w = arg;
    Ctx *ctx = w->ctx;
    if (ctx->cancel && __atomic_load_n(ctx->cancel, __ATOMIC_RELAXED)) return;
    SortCtx sc = *w->sc;
    const uint64_t k = w->k;
    const int si = w->segs[i].si, desc = sc.keys[0].desc;
    const int lastPacketDesc = sc.nkeys == 1 && desc && strcmp(sc.keys[0].field, "lastPacket") == 0;
    SR *sr = &ctx->srs[si];
    Seg *s = sr->s;
    for (int j = 0; j < sc.nkeys; j++) {
        sc.cols[j] = seg_col(s, sc.keys[j].field);
        if (sc.cols[j] && (!seg_load_col(s, sc.cols[j]) || !seg_load_dict(s, sc.cols[j]))) sc.cols[j] = NULL;
    }
    uint64_t n = bits_count(w->bits[si], s->rows);
    Cand *heap = malloc(sizeof(Cand) * (k < n ? k : n));
    uint32_t *codes = malloc(sizeof(uint32_t) * MAX_ROW_VALUES);
    int hn = 0;
    // most rows are worse than the worst kept by the first key alone
    const Col *one = sc.cols[0] && !(sc.cols[0]->flags & CF_MULTI) ? sc.cols[0] : NULL;
    FOR_BITS(w->bits[si], s->rows, row) {
        if (one && (uint64_t)hn == k && heap[0].code[0] != UINT32_MAX) {
            uint64_t x = bp_get(one->codes, one->w, row);
            if (!x || (desc ? x - 1 < heap[0].code[0] : x - 1 > heap[0].code[0])) continue;
        }
        Cand cd = {.sr = sr, .row = row};
        cand_codes(&sc, &cd, codes);
        if ((uint64_t)hn < k) {
            heap[hn] = cd;
            heap_up(&sc, heap, hn++);
            // rows are newest first, the first k are the best k
            if (lastPacketDesc && (uint64_t)hn == k) goto heapDone;
        } else if (cand_cmp_codes(&sc, &cd, &heap[0]) < 0) {
            heap[0] = cd;
            heap_down(&sc, heap, hn, 0);
        }
    }
heapDone:
    for (int h = 0; h < hn; h++)
        for (int j = 0; j < sc.nkeys; j++) {
            if (heap[h].code[j] == UINT32_MAX || !sc.cols[j]) heap[h].v[j].t = 0;
            else tval(s, sc.cols[j], heap[h].code[j], &heap[h].v[j]);
        }
    free(codes);
    w->heap[i] = heap;
    w->hn[i] = hn;
}
// A copy, the segment's dictionary may be freed before the hits are merged
LOCAL void tval_keep(Ctx *ctx, TVal *v)
{
    if (v->t == 'S') v->s = arena_strndup(&ctx->a, v->s, v->len);
}
// The best k matching rows by the sort, and some that aren't, into cands. The segments go best first, so once k rows come
// before the first value of the next one, neither it nor the ones after it can have a hit and they aren't read.
LOCAL void sorted_hits(Ctx *ctx, const SortCtx *sc, Bits *bits, uint64_t k, GArray *cands)
{
    const int desc = sc->keys[0].desc;
    GArray *order = g_array_new(FALSE, FALSE, sizeof(SortSeg));
    for (int si = 0; si < ctx->nsr; si++) {
        if (!bits[si]) continue;
        SortSeg ss = sort_seg(ctx->srs[si].s, si, &sc->keys[0]);
        g_array_append_val(order, ss);
    }
    const int most = loadThreads < 1 ? 1 : loadThreads;
    Cand **heap = calloc(most, sizeof(Cand *));
    int *hn = calloc(most, sizeof(int));
    SortWork w = {.ctx = ctx, .sc = sc, .bits = bits, .k = k, .heap = heap, .hn = hn};
    // each text or ip dictionary's ends, worth it when there are segments to leave out
    for (guint o = 0; order->len > 1 && o < order->len && ctx_live(ctx); o += most) {
        const int n = order->len - o < (guint)most ? (int)(order->len - o) : most;
        w.segs = &g_array_index(order, SortSeg, o);
        par_run(sort_ends, &w, n);
        for (int i = 0; i < n; i++) {
            SortSeg *ss = &w.segs[i];
            if (ss->known || !ss->first.t) continue;
            ss->known = 1;
            tval_keep(ctx, &ss->first);
            tval_keep(ctx, &ss->last);
            seg_done(ctx, &ctx->srs[ss->si]);
        }
    }
    g_array_sort_with_data(order, sort_seg_cmp, GINT_TO_POINTER(desc));
    // one segment, then twice as many each time: the first often has every hit. A deep page's lists are too big for several
    int batch = 1;
    for (guint o = 0; o < order->len && ctx_live(ctx);) {
        w.segs = &g_array_index(order, SortSeg, o);
        int n = 0;
        for (; n < batch && o + n < order->len; n++) {
            const SortSeg *ss = &w.segs[n];
            if (!ss->known) continue;
            // the rows found, and the ones the segments of this batch are sure to have
            uint64_t before = 0;
            for (guint i = 0; i < cands->len && before < k; i++)
                before += sort_cmp(&g_array_index(cands, Cand, i).v[0], &ss->first, desc) < 0;
            for (int j = 0; j < n && before < k; j++)
                if (w.segs[j].known && sort_cmp(&w.segs[j].last, &ss->first, desc) < 0) before += bits_count(bits[w.segs[j].si], ctx->srs[w.segs[j].si].s->rows);
            if (before >= k) break;
        }
        if (!n) break;
        par_run(sort_scan, &w, n);
        for (int i = 0; i < n; i++) {
            for (int h = 0; h < hn[i]; h++)
                for (int j = 0; j < sc->nkeys; j++) tval_keep(ctx, &heap[i][h].v[j]);
            if (hn[i]) g_array_append_vals(cands, heap[i], hn[i]);
            free(heap[i]);
            heap[i] = NULL;
            hn[i] = 0;
            seg_done(ctx, &ctx->srs[w.segs[i].si]);
        }
        // only the best k across the segments can be hits, so the list stays near k however many segments match
        if (cands->len > 2 * k + 1024) {
            cands_sort(sc, cands);
            g_array_set_size(cands, k);
        }
        o += n;
        if (k <= 10000) batch = batch * 2 < most ? batch * 2 : most;
    }
    free(heap);
    free(hn);
    g_array_free(order, TRUE);
    if (cands->len) cands_sort(sc, cands);
}

/******************************************************************************/
// _source
/******************************************************************************/
LOCAL int pattern_matches(const char *pat, const char *name)
{
    size_t pl = strlen(pat), nl = strlen(name);
    if (glob_match(pat, pat + pl, name, name + nl)) return 1;
    // a pattern for an object covers everything under it
    for (size_t i = 0; i < nl; i++)
        if (name[i] == '.' && glob_match(pat, pat + pl, name, name + i)) return 1;
    return 0;
}
LOCAL int source_wanted(const CJ *includes, const CJ *excludes, const char *name)
{
    if (includes && includes->len) {
        int hit = 0;
        size_t nl = strlen(name);
        for (CJ *p = includes->child; p && !hit; p = p->next) {
            if (p->type != CJ_STR) continue;
            // a field under an array of objects is kept in its array's entry, which comes whole
            if (pattern_matches(p->s, name) || (strncmp(p->s, name, nl) == 0 && p->s[nl] == '.')) hit = 1;
        }
        if (!hit) return 0;
    }
    for (CJ *p = excludes ? excludes->child : NULL; p; p = p->next)
        if (p->type == CJ_STR && pattern_matches(p->s, name)) return 0;
    return 1;
}
// source_wanted, remembered for the search: every hit has much the same names
LOCAL int src_wanted(Ctx *ctx, const CJ *includes, const CJ *excludes, const char *name)
{
    if (!ctx->srcWant) ctx->srcWant = g_hash_table_new_full(ark_str_hash, g_str_equal, g_free, NULL);
    gpointer v = g_hash_table_lookup(ctx->srcWant, name);
    if (v) return GPOINTER_TO_INT(v) - 1;
    int want = source_wanted(includes, excludes, name);
    g_hash_table_insert(ctx->srcWant, g_strdup(name), GINT_TO_POINTER(want + 1));
    return want;
}
// ES's own limits are far past what a viewer asks for, these keep one request's matching small
#define SOURCE_MAX_PATTERNS 1024
LOCAL const char *source_check(const CJ *spec)
{
    const CJ *lists[2] = {spec, NULL};
    if (spec && spec->type == CJ_OBJ) {
        lists[0] = cj_get(spec, "includes");
        lists[1] = cj_get(spec, "excludes");
    }
    for (int i = 0; i < 2; i++) {
        const CJ *l = lists[i];
        if (!l) continue;
        if (l->type == CJ_STR && l->len > PATTERN_MAX_LEN) return "a _source pattern is longer than 1,000 characters";
        if (l->type != CJ_ARR) continue;
        if (l->len > SOURCE_MAX_PATTERNS) return "_source has more than 1,024 patterns";
        for (const CJ *p = l->child; p; p = p->next)
            if (p->type == CJ_STR && p->len > PATTERN_MAX_LEN) return "a _source pattern is longer than 1,000 characters";
    }
    return NULL;
}
LOCAL gint entry_cmp(gconstpointer a, gconstpointer b)
{
    return path_cmp((*(Entry *const *)a)->name, (*(Entry *const *)b)->name);
}
/******************************************************************************/
// Streams sorted dotted entries as nested JSON objects
LOCAL void write_entries(GPtrArray *entries, CBuf *b)
{
    char *open[64];
    int depth = 0;
    int first[65];
    first[0] = 1;
    cb_putc(b, '{');
    for (guint i = 0; i < entries->len; i++) {
        Entry *e = g_ptr_array_index(entries, i);
        if (e->frags->len == 0 && !e->isArray) continue;
        char **parts = g_strsplit(e->name, ".", 64);
        int np = g_strv_length(parts);
        if (np == 0) {
            g_strfreev(parts);
            continue;
        }
        int common = 0;
        while (common < depth && common < np - 1 && strcmp(open[common], parts[common]) == 0) common++;
        while (depth > common) {
            cb_putc(b, '}');
            g_free(open[--depth]);
        }
        for (int k = depth; k < np - 1 && depth < 63; k++) {
            if (!first[depth]) cb_putc(b, ',');
            first[depth] = 0;
            cb_str(b, parts[k], strlen(parts[k]));
            cb_puts(b, ":{");
            open[depth++] = g_strdup(parts[k]);
            first[depth] = 1;
        }
        if (!first[depth]) cb_putc(b, ',');
        first[depth] = 0;
        cb_str(b, parts[np - 1], strlen(parts[np - 1]));
        cb_putc(b, ':');
        if (e->isArray && !e->isRaw) {
            cb_putc(b, '[');
            for (guint k = 0; k < e->frags->len; k++) {
                if (k) cb_putc(b, ',');
                cb_puts(b, g_ptr_array_index(e->frags, k));
            }
            cb_putc(b, ']');
        } else {
            cb_puts(b, e->frags->len ? (char *)g_ptr_array_index(e->frags, 0) : "null");
        }
        g_strfreev(parts);
    }
    while (depth > 0) {
        cb_putc(b, '}');
        g_free(open[--depth]);
    }
    cb_putc(b, '}');
}
/******************************************************************************/
// The doc of a row, with its overlay, as entries sorted by path. Only the columns _source wants are loaded,
// a hit asking for a few fields shouldn't inflate every column of its segment.
LOCAL GPtrArray *doc_entries(Ctx *ctx, SR *sr, uint32_t row, const char *id, const CJ *inc, const CJ *exc)
{
    Seg *s = sr->s;
    Doc d;
    doc_init(&d, ctx, sr, row);
    for (int ci = 0; ci < s->ncols; ci++) {
        Col *c = &s->cols[ci];
        if (ci == s->idCol) continue;
        if ((inc || exc) && !src_wanted(ctx, inc, exc, c->name)) continue;
        if ((c->flags & CF_INDEXONLY) && raw_covers(ctx, s, c, row)) continue;
        Entry *e = col_entry(ctx, s, c, row);
        g_hash_table_insert(d.t, c->name, e ? e : &absent);
    }
    doc_ops(&d, id);
    GPtrArray *entries = g_ptr_array_new_with_free_func(entry_free);
    GHashTableIter it;
    gpointer k, v;
    g_hash_table_iter_init(&it, d.t);
    while (g_hash_table_iter_next(&it, &k, &v)) {
        if (v == &absent) continue;
        g_ptr_array_add(entries, v);
        g_hash_table_iter_steal(&it);
    }
    g_hash_table_destroy(d.t);
    g_ptr_array_sort(entries, entry_cmp);
    return entries;
}
/******************************************************************************/
LOCAL const char *row_id(Ctx *ctx, Seg *s, uint32_t row, CBuf *b)
{
    b->len = 0;
    cb_need(b, 0);
    b->p[0] = 0;
    if (s->idCol < 0) return NULL;
    Col *c = &s->cols[s->idCol];
    // a hit without its id can't be updated, deleted or found again: the search fails rather than answer with null
    if (!seg_load_col(s, c) || !seg_load_dict(s, c)) {
        ctx_error(ctx, 500, "%s: its _id column can't be read, arkstoretool verify lists it", s->path);
        return NULL;
    }
    int isArray, present;
    uint32_t n = col_row(c, row, ctx->codes, 4, &isArray, &present);
    if (!n) return NULL;
    uint32_t len;
    const char *k = col_kw(s, c, ctx->codes[0], &len);
    cb_putn(b, k, len);
    return b->p;
}
/******************************************************************************/
// A _source's lists of the fields to have and to leave out, NULL for no list
typedef struct {
    int       want;
    const CJ *inc, *exc;
    CJ        one[2], arr[2];
} SrcLists;
LOCAL void src_lists(const CJ *srcSpec, SrcLists *l)
{
    memset(l, 0, sizeof(*l));
    l->want = !(srcSpec && srcSpec->type == CJ_FALSE);
    if (srcSpec && srcSpec->type == CJ_OBJ) {
        l->inc = cj_get(srcSpec, "includes");
        l->exc = cj_get(srcSpec, "excludes");
    } else if (srcSpec && srcSpec->type != CJ_TRUE) {
        l->inc = srcSpec;
    }
    const CJ **list[2] = {&l->inc, &l->exc};
    for (int i = 0; i < 2; i++) {
        const CJ *v = *list[i];
        if (!v || v->type == CJ_ARR) continue;
        *list[i] = NULL;
        if (v->type != CJ_STR) continue;
        // one pattern as a string is a list of it, as in ES
        l->one[i] = *v;
        l->one[i].next = NULL;
        l->arr[i] = (CJ){.type = CJ_ARR, .child = &l->one[i], .len = 1};
        *list[i] = &l->arr[i];
    }
}
LOCAL void write_hit(Ctx *ctx, SR *sr, uint32_t row, const CJ *srcSpec, const Cand *cd, int nkeys, CBuf *out)
{
    CBuf idb = {0};
    const char *id = row_id(ctx, sr->s, row, &idb);
    cb_puts(out, "{\"_index\":");
    cb_str(out, sr->index, strlen(sr->index));
    cb_puts(out, ",\"_id\":");
    if (id) cb_str(out, id, idb.len);
    else cb_puts(out, "null");
    SrcLists src;
    src_lists(srcSpec, &src);
    if (src.want) {
        const CJ *inc = src.inc, *exc = src.exc;
        GPtrArray *entries = doc_entries(ctx, sr, row, id, inc, exc);
        if (inc || exc) {
            for (guint i = 0; i < entries->len;) {
                Entry *e = g_ptr_array_index(entries, i);
                if (!src_wanted(ctx, inc, exc, e->name)) g_ptr_array_remove_index(entries, i);
                else i++;
            }
        }
        cb_puts(out, ",\"_source\":");
        write_entries(entries, out);
        g_ptr_array_free(entries, TRUE);
    }
    if (cd && nkeys) {
        cb_puts(out, ",\"sort\":[");
        for (int i = 0; i < nkeys; i++) {
            if (i) cb_putc(out, ',');
            tval_json(&cd->v[i], out);
        }
        cb_putc(out, ']');
    }
    cb_putc(out, '}');
    free(idb.p);
}

/******************************************************************************/
// A copy of the search for another thread, with its own scratch and error
LOCAL void ctx_fork(Ctx *c, const Ctx *ctx, pthread_mutex_t *lock)
{
    pthread_mutex_lock(lock);
    *c = *ctx;
    pthread_mutex_unlock(lock);
    c->err = NULL;
    c->srcWant = NULL;
    memset(&c->a, 0, sizeof(c->a));
    c->codes = malloc(sizeof(uint32_t) * MAX_ROW_VALUES);
    c->codes2 = malloc(sizeof(uint32_t) * MAX_ROW_VALUES);
}
// Its first error goes to the search
LOCAL void ctx_join(Ctx *c, Ctx *ctx, pthread_mutex_t *lock)
{
    free(c->codes);
    free(c->codes2);
    arena_free(&c->a);
    if (c->srcWant) g_hash_table_destroy(c->srcWant);
    pthread_mutex_lock(lock);
    if (c->err && !ctx->err) {
        ctx->err = c->err;
        ctx->status = c->status;
    } else free(c->err);
    pthread_mutex_unlock(lock);
}
typedef struct {
    size_t reads;   // bytes of the columns a search reads
    size_t loads;   // and of those not decompressed yet
} ColNeed;
// Adds c. seen, when given, has the columns already counted: many of a query's leaves can read one
LOCAL void col_need(ColNeed *need, Seg *s, Col *c, GHashTable *seen)
{
    if (!c || (seen && !g_hash_table_add(seen, c))) return;
    size_t codes = c->cRaw + c->vRaw + col_offs_bytes(c, s->rows);
    int loaded = __atomic_load_n(&c->loaded, __ATOMIC_ACQUIRE), dict = __atomic_load_n(&c->dictLoaded, __ATOMIC_ACQUIRE);
    need->reads += codes + c->dRaw;
    need->loads += (loaded ? 0 : codes) + (dict ? 0 : c->dRaw);
    // about to be used, so making room for the rest takes others first
    if (loaded || dict) col_use(c);
}
// A page's hits, a segment's by one thread: a page sorted by anything but time has its sessions all over, and reading one
// decompresses its columns
typedef struct {
    Ctx            *ctx;
    const CJ       *srcSpec;
    const GArray   *cands;
    int             nkeys;
    uint64_t        first;      // the hits done now, n from this one
    int             n;
    int             ng, next;   // segments with a hit, and the next one to do
    int            *si;         // those segments
    int            *from;       // where each one's hits start in hit, and the end
    int            *hit;        // the hits by segment
    CBuf           *buf;        // each one's hits written
    size_t         *at, *len;   // each hit's place in its segment's
    pthread_mutex_t lock;       // ctx's error
} HitWork;
#define HITS_BATCH 100000       // a big export's, the most written twice in memory. Segments may be read again for each
LOCAL void hits_work(void *arg, int thread)
{
    (void)thread;
    HitWork *w = arg;
    Ctx c;
    ctx_fork(&c, w->ctx, &w->lock);
    int g;
    while ((g = __atomic_fetch_add(&w->next, 1, __ATOMIC_RELAXED)) < w->ng && ctx_live(&c)) {
        for (int h = w->from[g]; h < w->from[g + 1] && ctx_live(&c); h++) {
            const int i = w->hit[h];
            const Cand *cd = &g_array_index(w->cands, Cand, w->first + i);
            w->at[i] = w->buf[g].len;
            write_hit(&c, cd->sr, cd->row, w->srcSpec, w->nkeys ? cd : NULL, w->nkeys, &w->buf[g]);
            w->len[i] = w->buf[g].len - w->at[i];
        }
        // whole sessions are every column of the segment
        seg_done(&c, &c.srs[w->si[g]]);
    }
    ctx_join(&c, w->ctx, &w->lock);
}
// How many segments' hits to write at once: what they decompress is on top of what's held, so no more than half the cache's
// size of it
LOCAL int hits_threads(Ctx *ctx, const HitWork *w)
{
    const size_t budget = arkstore_col_budget();
    SrcLists src;
    src_lists(w->srcSpec, &src);
    size_t most = 1;
    for (int g = 0; src.want && g < w->ng; g++) {
        Seg *s = ctx->srs[w->si[g]].s;
        ColNeed need = {0};
        for (int c = 0; c < s->ncols; c++)
            if ((!src.inc && !src.exc) || src_wanted(ctx, src.inc, src.exc, s->cols[c].name)) col_need(&need, s, &s->cols[c], NULL);
        if (need.loads > most) most = need.loads;
    }
    const size_t fit = budget ? budget / 2 / most : (size_t)w->ng;
    const int n = w->ng < loadThreads ? w->ng : loadThreads;
    return fit < 1 ? 1 : fit < (size_t)n ? (int)fit : n;
}
// The hits from from up to end, with commas between
LOCAL void write_hits(Ctx *ctx, const GArray *cands, uint64_t from, uint64_t end, const CJ *srcSpec, int nkeys, CBuf *out)
{
    const int most = end <= from ? 1 : end - from < HITS_BATCH ? (int)(end - from) : HITS_BATCH, nsr = ctx->nsr ? ctx->nsr : 1;
    int *si = malloc(sizeof(int) * nsr), *of = malloc(sizeof(int) * nsr), *hit = malloc(sizeof(int) * most), *group = malloc(sizeof(int) * most);
    int *start = malloc(sizeof(int) * (nsr + 1));
    size_t *at = malloc(sizeof(size_t) * most), *len = malloc(sizeof(size_t) * most);
    HitWork w = {.ctx = ctx, .srcSpec = srcSpec, .cands = cands, .nkeys = nkeys, .si = si, .from = start, .hit = hit, .at = at, .len = len,
                 .lock = PTHREAD_MUTEX_INITIALIZER};
    for (w.first = from; w.first < end && ctx_live(ctx); w.first += w.n) {
        w.n = end - w.first < (uint64_t)most ? (int)(end - w.first) : most;
        w.ng = w.next = 0;
        for (int i = 0; i < nsr; i++) of[i] = -1;
        memset(start, 0, sizeof(int) * (nsr + 1));
        for (int i = 0; i < w.n; i++) {
            const int x = (int)(g_array_index(cands, Cand, w.first + i).sr - ctx->srs);
            if (of[x] < 0) {
                of[x] = w.ng;
                si[w.ng++] = x;
            }
            group[i] = of[x];
            start[of[x] + 1]++;
        }
        if (w.ng < 2) {
            for (int i = 0; i < w.n; i++) {
                if ((i & 1023) == 1023 && !ctx_live(ctx)) break;
                if (w.first + i > from) cb_putc(out, ',');
                const Cand *cd = &g_array_index(cands, Cand, w.first + i);
                write_hit(ctx, cd->sr, cd->row, srcSpec, nkeys ? cd : NULL, nkeys, out);
            }
            continue;
        }
        for (int g = 0; g < w.ng; g++) start[g + 1] += start[g];
        // of is where each segment's next hit goes now
        memcpy(of, start, sizeof(int) * w.ng);
        for (int i = 0; i < w.n; i++) hit[of[group[i]]++] = i;
        w.buf = calloc(w.ng, sizeof(CBuf));
        par_run(hits_work, &w, hits_threads(ctx, &w));
        // some aren't written when it was cancelled
        for (int i = 0; i < w.n && ctx_live(ctx); i++) {
            if (w.first + i > from) cb_putc(out, ',');
            cb_putn(out, w.buf[group[i]].p + at[i], len[i]);
        }
        for (int g = 0; g < w.ng; g++) free(w.buf[g].p);
        free(w.buf);
    }
    free(si);
    free(of);
    free(hit);
    free(group);
    free(start);
    free(at);
    free(len);
}
/******************************************************************************/
// Aggregations
/******************************************************************************/
LOCAL void run_aggs(Ctx *ctx, const CJ *aggs, Bits *parent, CBuf *out);
LOCAL void run_aggs_hint(Ctx *ctx, const CJ *aggs, Bits *parent, GArray **hint, CBuf *out);
LOCAL int metrics_ok(Ctx *ctx, const CJ *subs);
LOCAL CBuf *metrics_rows_all(Ctx *ctx, const CJ *subs, GPtrArray *list);
LOCAL void metrics_rows_free(CBuf *out, guint n);
LOCAL void metrics_rows_out(Ctx *ctx, const CJ *subs, GArray **rows, int nr, CBuf *out);

LOCAL const CJ *sub_aggs(const CJ *agg)
{
    const CJ *s = cj_get(agg, "aggs");
    return s ? s : cj_get(agg, "aggregations");
}
/******************************************************************************/
// Metric aggregations
typedef struct {
    double      sum, min, max;
    uint64_t    count;      // numbers
    uint64_t    other;      // values that aren't, value_count counts them, avg doesn't
    GHashTable *distinct;   // cardinality
    GArray     *values;     // percentiles
} MetricAcc;

LOCAL void metric_add_tval(MetricAcc *m, const TVal *vp)
{
    TVal v = *vp;
    if (m->distinct) {
        GBytes *k = tval_key(&v);
        // g_hash_table_add would free the key already there and keep this one
        if (g_hash_table_contains(m->distinct, k)) g_bytes_unref(k);
        else g_hash_table_add(m->distinct, k);
        m->count++;
        return;
    }
    if (!tval_num(&v)) {
        m->other++;
        return;
    }
    double d = v.t == 'D' ? v.d : (double)v.i;
    if (m->count == 0 || d < m->min) m->min = d;
    if (m->count == 0 || d > m->max) m->max = d;
    m->sum += d;
    m->count++;
    if (m->values) g_array_append_val(m->values, d);
}
LOCAL void metric_join(MetricAcc *m, const MetricAcc *a)
{
    if (!a->count) return;
    if (!m->count || a->min < m->min) m->min = a->min;
    if (!m->count || a->max > m->max) m->max = a->max;
    m->sum += a->sum;
    m->count += a->count;
}
LOCAL void metric_add(MetricAcc *m, Seg *s, Col *c, uint32_t code)
{
    TVal v;
    tval(s, c, code, &v);
    metric_add_tval(m, &v);
}
LOCAL uint64_t hash_bytes64(const void *p, size_t n);
// A set of 64-bit value hashes, for cardinality
typedef struct {
    uint64_t *k;
    size_t    cap, n;
} HSet;
LOCAL int hset_add(HSet *t, uint64_t h)
{
    h |= 1;
    if (t->n * 2 >= t->cap) {
        size_t ncap = t->cap ? t->cap * 2 : 1024;
        uint64_t *nk = calloc(ncap, sizeof(uint64_t));
        for (size_t i = 0; i < t->cap; i++) {
            if (!t->k[i]) continue;
            size_t j = (t->k[i] * 0x9E3779B97F4A7C15ULL) >> 20 & (ncap - 1);
            while (nk[j]) j = (j + 1) & (ncap - 1);
            nk[j] = t->k[i];
        }
        free(t->k);
        t->k = nk;
        t->cap = ncap;
    }
    size_t i = (h * 0x9E3779B97F4A7C15ULL) >> 20 & (t->cap - 1);
    while (t->k[i]) {
        if (t->k[i] == h) return 0;
        i = (i + 1) & (t->cap - 1);
    }
    t->k[i] = h;
    t->n++;
    return 1;
}
// The distinct values of field in the rows: each segment's codes that occur, then each one's value hashed once.
// 64-bit hashes, OpenSearch/Elasticsearch's cardinality is an estimate too.
/******************************************************************************/
// An overlaid value as the typed value its column would give
LOCAL int frag_tval(const char *frag, Arena *a, int ip, TVal *tv)
{
    CJ *v = cj_parse(a, frag, strlen(frag), NULL);
    memset(tv, 0, sizeof(*tv));
    if (v && v->type == CJ_STR) {
        tv->t = 'S';
        tv->s = v->s;
        tv->len = v->len;
        if (ip && ip_parse(v->s, tv->ip)) tv->t = 'I';
    } else if (v && v->type == CJ_NUM) {
        tv->t = v->isInt ? 'N' : 'D';
        tv->i = v->i;
        tv->d = v->isInt ? (double)v->i : v->d;
    } else if (v && (v->type == CJ_TRUE || v->type == CJ_FALSE)) {
        tv->t = 'B';
        tv->i = v->type == CJ_TRUE;
    }
    return tv->t != 0;
}
// Metrics over the docs the viewer changed: each segment's parent rows less its overlaid docs, whose values of field
// go to m or set from the overlay here, so the caller's column pass takes the rest. use[si] is parent[si] when the
// segment has none, else a copy the caller frees with ov_metric_done.
LOCAL Bits *ov_metric_split(Ctx *ctx, const char *field, Bits *parent, MetricAcc *m, HSet *set)
{
    Bits *use = calloc(ctx->nsr ? ctx->nsr : 1, sizeof(Bits));
    int ip = field && arkstore_is_ip_field(ctx->db, field);
    for (int si = 0; si < ctx->nsr; si++) {
        use[si] = parent[si];
        SR *sr = &ctx->srs[si];
        if (!parent[si] || !field) continue;
        GPtrArray *idl[2];
        ov_ids(sr->ov, field, &idl[0], &idl[1]);
        if (!idl[0] && !idl[1]) continue;
        Seg *s = sr->s;
        Col *c = seg_col(s, field);
        int cip = ip || (c && c->type == T_IP);
        for (int l = 0; l < 2; l++)
        for (guint i = 0; idl[l] && i < idl[l]->len; i++) {
            const char *id = g_ptr_array_index(idl[l], i);
            int64_t row = seg_find_id(s, id, strlen(id));
            if (row < 0 || !bit_in(use[si], s->rows, row)) continue;
            if (use[si] == parent[si]) {
                size_t n = nwords(s->rows) + 2;
                use[si] = malloc(8 * n);
                memcpy(use[si], parent[si], 8 * n);
            }
            bits_clear(use[si], row);
            Entry *e = doc_field(ctx, sr, row, id, field);
            for (guint k = 0; e && k < e->frags->len; k++) {
                Arena a = {0};
                TVal tv;
                if (frag_tval(g_ptr_array_index(e->frags, k), &a, cip, &tv)) {
                    if (set) hset_add(set, tval_hash(&tv));
                    if (m) metric_add_tval(m, &tv);
                }
                arena_free(&a);
            }
            if (e) entry_free(e);
        }
    }
    return use;
}
LOCAL void ov_metric_done(Ctx *ctx, Bits *use, Bits *parent)
{
    for (int si = 0; si < ctx->nsr; si++)
        if (use[si] != parent[si]) free(use[si]);
    free(use);
}
// One segment's, its column is loaded and has values
LOCAL void card_seg(Ctx *ctx, Seg *s, Col *c, Bits rows, HSet *set)
{
    uint64_t *seen = calloc((c->ndict + 63) / 64, sizeof(uint64_t));
    if (!(c->flags & CF_MULTI)) {
        FOR_BITS(rows, s->rows, r) {
            uint64_t code = bp_get(c->codes, c->w, r);
            if (code) seen[(code - 1) >> 6] |= 1ULL << ((code - 1) & 63);
        }
    } else {
        FOR_BITS(rows, s->rows, r) {
            int ia, pr;
            uint32_t n = col_row(c, r, ctx->codes, MAX_ROW_VALUES, &ia, &pr);
            for (uint32_t k = 0; k < n; k++) seen[ctx->codes[k] >> 6] |= 1ULL << (ctx->codes[k] & 63);
        }
    }
    for (uint32_t w = 0; w < (c->ndict + 63) / 64; w++) {
        for (uint64_t bits = seen[w]; bits; bits &= bits - 1) {
            uint32_t code = w * 64 + __builtin_ctzll(bits);
            TVal v;
            tval(s, c, code, &v);
            hset_add(set, tval_hash(&v));
        }
    }
    free(seen);
}
LOCAL uint64_t metric_cardinality(Ctx *ctx, const char *field, Bits *parent0)
{
    HSet set = {0};
    Bits *parent = ov_metric_split(ctx, field, parent0, NULL, &set);
    for (int si = 0; field && si < ctx->nsr; si++) {
        SR *sr = &ctx->srs[si];
        Col *c = seg_col(sr->s, field);
        if (!c || !parent[si] || !seg_load_col(sr->s, c) || !seg_load_dict(sr->s, c) || !c->ndict) continue;
        card_seg(ctx, sr->s, c, parent[si], &set);
    }
    ov_metric_done(ctx, parent, parent0);
    free(set.k);
    return set.n;
}
// Percentiles by counts: each segment's dictionary is in value order, so its codes' counts are its values in order,
// and the segments merge without sorting any values. A full segment uses its column's doc counts, a bucket with few
// rows sorts its own codes instead of counting into an array as big as the dictionary.
typedef struct {
    double   *v;            // in order, each once
    uint32_t *n;
    size_t    len, pos, room;
} VRun;
LOCAL void vrun_add(VRun *r, double v, uint32_t n)
{
    if (r->len == r->room) {
        r->room = r->room ? r->room * 2 : 16;
        r->v = realloc(r->v, sizeof(double) * r->room);
        r->n = realloc(r->n, sizeof(uint32_t) * r->room);
    }
    r->v[r->len] = v;
    r->n[r->len++] = n;
}
LOCAL int u32_cmp(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}
LOCAL void vrun_sift(VRun **h, int n, int i)
{
    for (;;) {
        int l = 2 * i + 1, r = l + 1, w = i;
        if (l < n && h[l]->v[h[l]->pos] < h[w]->v[h[w]->pos]) w = l;
        if (r < n && h[r]->v[h[r]->pos] < h[w]->v[h[w]->pos]) w = r;
        if (w == i) return;
        VRun *t = h[i];
        h[i] = h[w];
        h[w] = t;
        i = w;
    }
}
// A row's values: into counts by code, else onto codes
static inline void pct_row(Col *c, int multi, uint32_t r, uint32_t *counts, GArray *codes)
{
    if (!multi) {
        uint64_t code = bp_get(c->codes, c->w, r);
        if (!code) return;
        if (counts) counts[code - 1]++;
        else {
            uint32_t x = code - 1;
            g_array_append_val(codes, x);
        }
        return;
    }
    const uint32_t n = col_cnt(c, r);
    if (!n) return;
    for (uint32_t i = col_off(c, r), e = i + n; i < e; i++) {
        uint32_t x = bp_get(c->vals, c->w, i);
        if (counts) counts[x]++;
        else g_array_append_val(codes, x);
    }
}
// A percentile's key the way OpenSearch/Elasticsearch print a double: 50.0, 99.9, 99.99
LOCAL void pct_key(CBuf *out, const char *sep, double p)
{
    char buf[64];
    if (p == floor(p) && fabs(p) < 1e15) {
        snprintf(buf, sizeof(buf), "%.1f", p);
    } else {
        snprintf(buf, sizeof(buf), "%.15g", p);
        if (strtod(buf, NULL) != p) snprintf(buf, sizeof(buf), "%.17g", p);
    }
    cb_printf(out, "%s\"%s\":", sep, buf);
}
// Adds the values of a loaded number column in some rows to run, those in bits or the nrows of rr. How many there are
LOCAL uint64_t pct_counts(Seg *s, Col *c, Bits bits, const uint32_t *rr, uint64_t nrows, VRun *run)
{
    const int multi = (c->flags & CF_MULTI) != 0;
    uint64_t total = 0;
    if (!nrows) return 0;
    const uint32_t *dc = !multi && nrows == s->rows ? col_doc_counts(s, c) : NULL;
    uint32_t *counts = NULL;
    if (!dc && nrows * 8 >= c->ndict) {
        counts = calloc(c->ndict, sizeof(uint32_t));
        if (rr) for (uint64_t i = 0; i < nrows; i++) pct_row(c, multi, rr[i], counts, NULL);
        else FOR_BITS(bits, s->rows, r) pct_row(c, multi, r, counts, NULL);
        dc = counts;
    }
    if (dc) {
        if (!run->room) {
            run->room = multi ? c->ndict : MIN(c->ndict, nrows);
            run->v = malloc(sizeof(double) * run->room);
            run->n = malloc(sizeof(uint32_t) * run->room);
        }
        for (uint32_t code = 0; code < c->ndict; code++) {
            if (!dc[code]) continue;
            vrun_add(run, c->type == T_DBL ? c->dd[code] : (double)c->di[code], dc[code]);
            total += dc[code];
        }
        free(counts);
        return total;
    }
    // few rows: their codes sorted, equal codes one entry
    GArray *codes = g_array_new(FALSE, FALSE, sizeof(uint32_t));
    if (rr) for (uint64_t i = 0; i < nrows; i++) pct_row(c, multi, rr[i], NULL, codes);
    else FOR_BITS(bits, s->rows, r) pct_row(c, multi, r, NULL, codes);
    qsort(codes->data, codes->len, sizeof(uint32_t), u32_cmp);
    for (guint i = 0, e; i < codes->len; i = e) {
        const uint32_t code = g_array_index(codes, uint32_t, i);
        for (e = i + 1; e < codes->len && g_array_index(codes, uint32_t, e) == code;) e++;
        vrun_add(run, c->type == T_DBL ? c->dd[code] : (double)c->di[code], e - i);
    }
    total = codes->len;
    g_array_free(codes, TRUE);
    return total;
}
// Adds the values of n codes, which are changed, to run. counts and seen have room for every code, are zero and left so
LOCAL void pct_codes(const Col *c, uint32_t *codes, size_t n, uint32_t *counts, uint64_t *seen, VRun *run)
{
    if (n * 256 < c->ndict) {
        qsort(codes, n, sizeof(uint32_t), u32_cmp);
        for (size_t i = 0, e; i < n; i = e) {
            for (e = i + 1; e < n && codes[e] == codes[i];) e++;
            vrun_add(run, c->type == T_DBL ? c->dd[codes[i]] : (double)c->di[codes[i]], e - i);
        }
        return;
    }
    for (size_t i = 0; i < n; i++) {
        counts[codes[i]]++;
        seen[codes[i] >> 6] |= 1ULL << (codes[i] & 63);
    }
    for (uint32_t w = 0; w < nwords(c->ndict); w++) {
        for (uint64_t bits = seen[w]; bits; bits &= bits - 1) {
            const uint32_t code = w * 64 + __builtin_ctzll(bits);
            vrun_add(run, c->type == T_DBL ? c->dd[code] : (double)c->di[code], counts[code]);
            counts[code] = 0;
        }
        seen[w] = 0;
    }
}
// The answer from the runs, none empty, with total values: {"values":{"95.0":v,...}} as OpenSearch/Elasticsearch, nearest
// rank, null with no values
LOCAL void pct_write(const CJ *spec, VRun **heap, int hn, uint64_t total, CBuf *out)
{
    const CJ *pc = cj_get(spec, "percents");
    int np = 0;
    for (const CJ *v = pc && pc->type == CJ_ARR ? pc->child : NULL; v; v = v->next) np++;
    uint64_t *want = malloc(sizeof(uint64_t) * (np ? np : 1));
    double *got = malloc(sizeof(double) * (np ? np : 1));
    int k = 0;
    for (const CJ *v = pc && pc->type == CJ_ARR ? pc->child : NULL; v; v = v->next, k++) {
        long idx = (long)ceil(cj_num(v, 50) / 100.0 * total) - 1;
        if (idx < 0) idx = 0;
        if (total && idx >= (long)total) idx = total - 1;
        want[k] = idx;
        got[k] = 0;
    }
    for (int i = hn / 2 - 1; i >= 0; i--) vrun_sift(heap, hn, i);
    uint64_t cum = 0;
    int left = np;
    while (hn > 0 && left > 0) {
        VRun *r = heap[0];
        const uint32_t n = r->n[r->pos];
        // the values with ranks cum .. cum + n - 1
        for (int i = 0; i < np; i++)
            if (want[i] >= cum && want[i] < cum + n) {
                got[i] = r->v[r->pos];
                left--;
            }
        cum += n;
        if (++r->pos >= r->len) heap[0] = heap[--hn];
        vrun_sift(heap, hn, 0);
    }
    cb_puts(out, "{\"values\":{");
    k = 0;
    for (const CJ *v = pc && pc->type == CJ_ARR ? pc->child : NULL; v; v = v->next, k++) {
        pct_key(out, k ? "," : "", cj_num(v, 50));
        if (!total) cb_puts(out, "null");
        else cb_dbl(out, got[k]);
    }
    cb_puts(out, "}}");
    free(want);
    free(got);
}
/******************************************************************************/
typedef struct {
    Ctx        *ctx;
    const char *field;
    Bits       *parent;
    GArray    **rows;
    int         nr;
    VRun       *runs;       // each segment's
    uint64_t   *total;
} PctWork;
LOCAL void pct_seg(void *arg, int si)
{
    PctWork *w = arg;
    Seg *sg = w->ctx->srs[si].s;
    Col *c = seg_col(sg, w->field);
    GArray *ra = w->rows ? (si < w->nr ? w->rows[si] : NULL) : NULL;
    if (!c || (w->rows ? !ra : !w->parent[si]) || !c->ndict || !seg_load_col(sg, c) || !seg_load_dict(sg, c)) return;
    Bits bits = w->rows ? NULL : w->parent[si];
    w->total[si] = pct_counts(sg, c, bits, ra ? (const uint32_t *)ra->data : NULL, ra ? ra->len : bits_count(bits, sg->rows), &w->runs[si]);
}
#define PAR_ROWS 500000     // rows that are worth several threads
// The rows are each segment's bits in parent, or its list in rows when rows is given. 0 when a column isn't a number
// one, the caller does it the general way.
LOCAL int metric_percentiles(Ctx *ctx, const char *field, const CJ *spec, Bits *parent, GArray **rows, int nr, CBuf *out)
{
    uint64_t nrows = 0, total = 0;
    for (int si = 0; field && si < ctx->nsr; si++) {
        Col *c = seg_col(ctx->srs[si].s, field);
        int any = rows ? si < nr && rows[si] && rows[si]->len : parent[si] != NULL;
        if (c && any && c->type != T_INT && c->type != T_DBL) return 0;
        if (any) nrows += rows ? rows[si]->len : ctx->srs[si].s->rows;
    }
    VRun *runs = calloc(ctx->nsr > 0 ? (size_t)ctx->nsr : 1, sizeof(VRun));
    uint64_t *totals = calloc(ctx->nsr > 0 ? (size_t)ctx->nsr : 1, sizeof(uint64_t));
    PctWork w = {ctx, field, parent, rows, nr, runs, totals};
    if (field && nrows >= PAR_ROWS) par_run(pct_seg, &w, ctx->nsr);
    else for (int si = 0; field && si < ctx->nsr; si++) pct_seg(&w, si);
    for (int si = 0; si < ctx->nsr; si++) total += totals[si];
    free(totals);
    VRun **heap = malloc(sizeof(VRun *) * (ctx->nsr ? ctx->nsr : 1));
    int hn = 0;
    for (int si = 0; si < ctx->nsr; si++)
        if (runs[si].len) heap[hn++] = &runs[si];
    pct_write(spec, heap, hn, total, out);
    free(heap);
    for (int si = 0; si < ctx->nsr; si++) {
        free(runs[si].v);
        free(runs[si].n);
    }
    free(runs);
    return 1;
}
LOCAL void metric_out(const char *op, const CJ *spec, MetricAcc *mp, CBuf *out);
// A single valued numeric column's sum, min, max and count over every row, from its doc counts, kept with the column
LOCAL const ColAll *col_all(Ctx *ctx, Seg *s, Col *c)
{
    ColAll *all = __atomic_load_n(&c->all, __ATOMIC_ACQUIRE);
    if (all) return all;
    const uint32_t *dc = col_doc_counts(s, c);
    if (!dc) return NULL;
    int isDbl = c->type == T_DBL;
    all = calloc(1, sizeof(ColAll));
    for (uint32_t code = 0; code < c->ndict; code++) {
        if (!dc[code]) continue;
        double d = isDbl ? c->dd[code] : (double)c->di[code];
        if (all->count == 0 || d < all->min) all->min = d;
        if (all->count == 0 || d > all->max) all->max = d;
        all->sum += d * dc[code];
        all->count += dc[code];
    }
    // kept beside a segment whose sessions are over a day old, the next search, or the next viewer, needn't load it
    if (!c->hasSum && ctx->db && !ctx->db->readOnly && s->maxLast < (int64_t)time(NULL) * 1000 - 86400000LL)
        seg_save_sum(s, c, all->sum);
    ColAll *none = NULL;
    if (!__atomic_compare_exchange_n(&c->all, &none, all, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        free(all);
        return none;
    }
    return all;
}
// A one-value number column's or a whole number one's sum, min, max and count over the rows added to m, with minMax the sum
// can be left out. 0 when it's another kind of column.
LOCAL int metric_one(Ctx *ctx, Seg *s, Col *c, int minMax, Bits rows, MetricAcc *m)
{
    const int multi = (c->flags & CF_MULTI) != 0;
    if (c->type != T_INT && (multi || c->type != T_DBL)) return 0;
    int isDbl = c->type == T_DBL, full = bits_full(rows, s->rows);
    // every row's: the min and max are the dictionary's first and last values, kept in the footer, and so is the sum
    // of a segment written since, or the .sum beside an older one once a search has added it up
    if ((minMax || (!multi && __atomic_load_n(&c->hasSum, __ATOMIC_ACQUIRE))) && c->ndict && c->nvals && full) {
        double mn = isDbl ? c->minD : (double)c->minI, mx = isDbl ? c->maxD : (double)c->maxI;
        if (m->count == 0 || mn < m->min) m->min = mn;
        if (m->count == 0 || mx > m->max) m->max = mx;
        m->sum += c->hasSum ? c->sum : 0;
        m->count += c->nvals;
        return 1;
    }
    if (!seg_load_col(s, c) || !seg_load_dict(s, c)) return 1;
    // one value per row: its code + 1 straight from the codes
    double sum = 0, mn = m->min, mx = m->max;
    uint64_t cnt = m->count;
    const ColAll *all = full && !multi ? col_all(ctx, s, c) : NULL;
    if (all && all->count) {
        if (cnt == 0 || all->min < mn) mn = all->min;
        if (cnt == 0 || all->max > mx) mx = all->max;
        sum = all->sum;
        cnt += all->count;
    }
    if (!all && (multi || minMax)) {
        // the dictionary is sorted, the lowest and highest codes are the min and max
        uint64_t lo = UINT64_MAX, hi = 0, n = 0;
        FOR_BITS(rows, s->rows, r) {
            const uint32_t k = multi ? col_cnt(c, r) : 1;
            if (!k) continue;
            for (uint32_t i = multi ? col_off(c, r) : r, e = i + k; i < e; i++) {
                uint64_t code = multi ? bp_get(c->vals, c->w, i) : bp_get(c->codes, c->w, i);
                if (!multi && !code--) continue;
                if (code < lo) lo = code;
                if (code > hi) hi = code;
                if (!minMax) sum += (double)c->di[code];
                n++;
            }
        }
        if (n) {
            const double a = isDbl ? c->dd[lo] : (double)c->di[lo], z = isDbl ? c->dd[hi] : (double)c->di[hi];
            if (cnt == 0 || a < mn) mn = a;
            if (cnt == 0 || z > mx) mx = z;
            cnt += n;
        }
    } else if (!all) FOR_BITS(rows, s->rows, r) {
        uint64_t code = bp_get(c->codes, c->w, r);
        if (!code) continue;
        double d = isDbl ? c->dd[code - 1] : (double)c->di[code - 1];
        if (cnt == 0 || d < mn) mn = d;
        if (cnt == 0 || d > mx) mx = d;
        sum += d;
        cnt++;
    }
    m->sum += sum;
    m->min = mn;
    m->max = mx;
    m->count = cnt;
    return 1;
}
LOCAL void run_metric(Ctx *ctx, const char *op, const CJ *spec, Bits *parent0, CBuf *out)
{
    const char *field = cj_str(cj_get(spec, "field"), NULL);
    if (strcmp(op, "cardinality") == 0) {
        cb_printf(out, "{\"value\":%llu}", (unsigned long long)metric_cardinality(ctx, field, parent0));
        return;
    }
    // percentiles leave the overlay out, the viewer only changes tags and hunts
    if (strcmp(op, "percentiles") == 0 && metric_percentiles(ctx, field, spec, parent0, NULL, 0, out)) return;
    MetricAcc m = {0};
    if (strcmp(op, "percentiles") == 0) m.values = g_array_new(FALSE, FALSE, sizeof(double));
    Bits *parent = ov_metric_split(ctx, field, parent0, &m, NULL);
    int minMax = strcmp(op, "min") == 0 || strcmp(op, "max") == 0;
    for (int si = 0; field && si < ctx->nsr; seg_done(ctx, &ctx->srs[si]), si++) {
        SR *sr = &ctx->srs[si];
        Col *c = seg_col(sr->s, field);
        if (!c || !parent[si]) continue;
        if (!m.values && metric_one(ctx, sr->s, c, minMax, parent[si], &m)) continue;
        if (!seg_load_col(sr->s, c) || !seg_load_dict(sr->s, c)) continue;
        FOR_BITS(parent[si], sr->s->rows, r) {
            int isArray, present;
            uint32_t n = col_row(c, r, ctx->codes, MAX_ROW_VALUES, &isArray, &present);
            for (uint32_t k = 0; k < n; k++)
                metric_add(&m, sr->s, c, ctx->codes[k]);
        }
    }
    ov_metric_done(ctx, parent, parent0);
    metric_out(op, spec, &m, out);
}
/******************************************************************************/
// The k-th smallest of n values, the array is reordered so that it's at k, the smaller before and the larger after
LOCAL void dbl_select(double *a, size_t n, size_t k)
{
    size_t lo = 0, hi = n - 1;
    while (lo < hi) {
        double p = a[lo + (hi - lo) / 2];
        size_t i = lo, j = hi;
        while (i <= j) {
            while (a[i] < p) i++;
            while (a[j] > p) j--;
            if (i <= j) {
                double t = a[i];
                a[i] = a[j];
                a[j] = t;
                i++;
                if (j == 0) break;
                j--;
            }
        }
        if (k <= j) hi = j;
        else if (k >= i) lo = i;
        else return;
    }
}
LOCAL void metric_out(const char *op, const CJ *spec, MetricAcc *mp, CBuf *out)
{
    MetricAcc m = *mp;
    if (strcmp(op, "percentiles") == 0) {
        // as OpenSearch/Elasticsearch answer: {"values":{"95.0":v,...}}, nearest rank, null with no values
        const CJ *pc = cj_get(spec, "percents");
        cb_puts(out, "{\"values\":{");
        int first = 1;
        for (const CJ *v = pc && pc->type == CJ_ARR ? pc->child : NULL; v; v = v->next) {
            double p = cj_num(v, 50);
            pct_key(out, first ? "" : ",", p);
            first = 0;
            if (m.values->len == 0) { cb_puts(out, "null"); continue; }
            long idx = (long)ceil(p / 100.0 * m.values->len) - 1;
            if (idx < 0) idx = 0;
            if (idx >= (long)m.values->len) idx = m.values->len - 1;
            dbl_select((double *)m.values->data, m.values->len, idx);
            cb_dbl(out, g_array_index(m.values, double, idx));
        }
        cb_puts(out, "}}");
        g_array_free(m.values, TRUE);
        return;
    }
    cb_puts(out, "{\"value\":");
    if (strcmp(op, "sum") == 0) cb_dbl(out, m.sum);
    else if (strcmp(op, "value_count") == 0) cb_int(out, m.count + m.other);
    else if (strcmp(op, "cardinality") == 0) cb_int(out, g_hash_table_size(m.distinct));
    else if (strcmp(op, "min") == 0) { if (m.count) cb_dbl(out, m.min); else cb_puts(out, "null"); }
    else if (strcmp(op, "max") == 0) { if (m.count) cb_dbl(out, m.max); else cb_puts(out, "null"); }
    else if (strcmp(op, "avg") == 0) { if (m.count) cb_dbl(out, m.sum / m.count); else cb_puts(out, "null"); }
    cb_putc(out, '}');
    if (m.distinct) g_hash_table_destroy(m.distinct);
    if (m.values) g_array_free(m.values, TRUE);
}
/******************************************************************************/
LOCAL const char *metric_op(const CJ *agg)
{
    static const char *ops[] = {"sum", "min", "max", "avg", "cardinality", "value_count", "percentiles", NULL};
    for (int i = 0; ops[i]; i++)
        if (cj_get(agg, ops[i])) return ops[i];
    return NULL;
}
/******************************************************************************/
// Terms
typedef struct {
    GBytes  *key;
    int64_t  count;
    double   metric;
    uint64_t mcount;
    int      nr;
    GArray **rows;      // each segment's rows in the bucket, when it has sub aggs
    struct SubAcc *acc; // its simple sub metrics, kept while it counts instead of its rows
    uint64_t accLast;   // the segment and row last added to acc, a row counts once
} Bucket;

LOCAL void bucket_free(gpointer p)
{
    Bucket *b = p;
    g_bytes_unref(b->key);
    for (int i = 0; i < b->nr; i++)
        if (b->rows[i]) g_array_free(b->rows[i], TRUE);
    g_free(b->rows);
    free(b->acc);
    g_free(b);
}
LOCAL void bucket_row(Bucket *b, int nsr, int si, uint32_t r)
{
    if (!b->rows) {
        b->nr = nsr;
        b->rows = g_new0(GArray *, nsr);
    }
    rows_add(&b->rows[si], r);
}
LOCAL Bucket *bucket_get(GHashTable *h, GBytes *key)
{
    Bucket *b = g_hash_table_lookup(h, key);
    if (b) {
        g_bytes_unref(key);
        return b;
    }
    b = g_new0(Bucket, 1);
    b->key = key;
    g_hash_table_insert(h, key, b);
    return b;
}
/******************************************************************************/
typedef struct {
    const char *orderKey;   // _count, _key, or a metric sub agg
    int         desc;
    const char *metricOp;   // for a metric sub agg
    int         textKeys;   // keys compare as their text, as a script's string keys do
    int         nextra;     // the tie-breakers after the first, _count or _key
    struct { int key, desc; } extra[3];
    int         badKey;     // names no metric sub agg, a 400
    char        keyBuf[256]; // a percentile's m.95 rewritten as m[95.0]
} Order;
LOCAL int key_cmp(GBytes *ka, GBytes *kb, const Order *o)
{
    TVal x, y;
    key_tval(ka, &x);
    key_tval(kb, &y);
    if (!o->textKeys || (x.t != 'I' && y.t != 'I')) return tval_cmp(&x, &y);
    CBuf a = {0}, b = {0};
    tval_json(&x, &a);
    tval_json(&y, &b);
    cb_putc(&a, 0);
    cb_putc(&b, 0);
    int c = strcmp(a.p, b.p);
    free(a.p);
    free(b.p);
    return c;
}

// Two buckets by their order metric, desc already applied. Like OpenSearch an empty avg is null and sorts last either
// way, an empty min is +inf and an empty max -inf, rather than all three being 0
LOCAL int order_metric_cmp(double am, uint64_t ac, double bm, uint64_t bc, const Order *o)
{
    const char *op = o->metricOp ? o->metricOp : "";
    double x = am, y = bm;
    if (strcmp(op, "avg") == 0) {
        if (!ac || !bc) return !ac && !bc ? 0 : !ac ? 1 : -1;
        x = am / ac;
        y = bm / bc;
    } else if (strcmp(op, "min") == 0) {
        if (!ac) x = INFINITY;
        if (!bc) y = INFINITY;
    } else if (strcmp(op, "max") == 0) {
        if (!ac) x = -INFINITY;
        if (!bc) y = -INFINITY;
    }
    int c = x < y ? -1 : x > y;
    return o->desc ? -c : c;
}
LOCAL int bucket_cmp_order(const Bucket *a, const Bucket *b, const Order *o)
{
    int c = 0;
    if (strcmp(o->orderKey, "_count") == 0) c = a->count < b->count ? -1 : a->count > b->count;
    else if (strcmp(o->orderKey, "_key") == 0 || strcmp(o->orderKey, "_term") == 0) {
        c = key_cmp(a->key, b->key, o);
    } else {
        c = order_metric_cmp(a->metric, a->mcount, b->metric, b->mcount, o);
        if (o->desc) c = -c;
    }
    if (o->desc) c = -c;
    if (c) return c;
    for (int i = 0; i < o->nextra; i++) {
        c = o->extra[i].key ? key_cmp(a->key, b->key, o) : (a->count < b->count ? -1 : a->count > b->count);
        if (o->extra[i].desc) c = -c;
        if (c) return c;
    }
    // ties by key ascending
    return key_cmp(a->key, b->key, o);
}
static const Order *sortOrder;
LOCAL int qs_bucket(const void *a, const void *b)
{
    return bucket_cmp_order(*(Bucket *const *)a, *(Bucket *const *)b, sortOrder);
}
static pthread_mutex_t bucketSortLock = PTHREAD_MUTEX_INITIALIZER;
LOCAL void top_sift(Bucket **h, guint n, guint i, const Order *o)
{
    for (;;) {
        guint l = 2 * i + 1, r = l + 1, w = i;
        if (l < n && bucket_cmp_order(h[l], h[w], o) > 0) w = l;
        if (r < n && bucket_cmp_order(h[r], h[w], o) > 0) w = r;
        if (w == i) return;
        Bucket *t = h[i];
        h[i] = h[w];
        h[w] = t;
        i = w;
    }
}
// Leaves the best k buckets in order. A heap of the k best, worst on top, so millions of ip:port buckets aren't all
// sorted to keep 20. The buckets belong to the hash, the list only points at them.
LOCAL void buckets_top(GPtrArray *list, int64_t k, const Order *o)
{
    if (k <= 0) {
        g_ptr_array_set_size(list, 0);
        return;
    }
    if (list->len > (guint64)k * 2) {
        Bucket **h = (Bucket **)list->pdata;
        guint n = (guint)k;
        for (guint i = n / 2; i-- > 0;) top_sift(h, n, i, o);
        for (guint i = n; i < list->len; i++) {
            Bucket *x = list->pdata[i];
            if (bucket_cmp_order(x, h[0], o) < 0) {
                h[0] = x;
                top_sift(h, n, 0, o);
            }
        }
        g_ptr_array_set_size(list, n);
    }
    pthread_mutex_lock(&bucketSortLock);
    sortOrder = o;
    qsort(list->pdata, list->len, sizeof(gpointer), qs_bucket);
    pthread_mutex_unlock(&bucketSortLock);
    if (list->len > (guint64)k) g_ptr_array_set_size(list, k);
}

LOCAL void parse_order(const CJ *order, Order *o, const CJ *subs)
{
    o->orderKey = "_count";
    o->badKey = 0;
    o->desc = 1;
    o->metricOp = NULL;
    o->textKeys = 0;
    o->nextra = 0;
    const CJ *first = order && order->type == CJ_ARR ? order->child : order;
    for (const CJ *e = order && order->type == CJ_ARR && first ? first->next : NULL; e && o->nextra < 3; e = e->next) {
        if (e->type != CJ_OBJ || !e->child) continue;
        const char *k = e->child->key;
        int isKey = strcmp(k, "_key") == 0 || strcmp(k, "_term") == 0;
        if (!isKey && strcmp(k, "_count") != 0) continue;
        o->extra[o->nextra].key = isKey;
        o->extra[o->nextra].desc = g_ascii_strcasecmp(cj_str(e->child, "desc"), "asc") != 0;
        o->nextra++;
    }
    if (first && first->type == CJ_OBJ && first->child) {
        o->orderKey = first->child->key;
        o->desc = g_ascii_strcasecmp(cj_str(first->child, "desc"), "asc") != 0;
        if (strcmp(o->orderKey, "_count") != 0 && strcmp(o->orderKey, "_key") != 0 && strcmp(o->orderKey, "_term") != 0) {
            // a metric sub agg, metric[...] forms are its name
            char name[256];
            g_strlcpy(name, o->orderKey, sizeof(name));
            char *br = strchr(name, '[');
            if (br) *br = 0;
            const CJ *sub = cj_get(subs, name);
            // ES also names a percentile as m.95: the same as m[95.0] when m isn't a sub agg but m is percentiles
            char *dot = !sub && !br ? strrchr(name, '.') : NULL;
            if (dot) {
                *dot = 0;
                char *end = NULL;
                double pct = strtod(dot + 1, &end);
                const CJ *psub = cj_get(subs, name);
                // a key too long for keyBuf names nothing, left as a bad key
                int kn = psub && *end == 0 && end != dot + 1 && metric_op(psub) && strcmp(metric_op(psub), "percentiles") == 0 ?
                         snprintf(o->keyBuf, sizeof(o->keyBuf), "%s[%.1f]", name, pct) : -1;
                if (kn > 0 && (size_t)kn < sizeof(o->keyBuf)) {
                    o->orderKey = o->keyBuf;
                    sub = psub;
                }
            }
            o->metricOp = sub ? metric_op(sub) : NULL;
            o->badKey = !o->metricOp;
        }
    }
}
/******************************************************************************/
// The metric field of the order's sub agg
LOCAL const char *order_metric_field(const Order *o, const CJ *subs)
{
    if (!o->metricOp) return NULL;
    char name[256];
    g_strlcpy(name, o->orderKey, sizeof(name));
    char *br = strchr(name, '[');
    if (br) *br = 0;
    const CJ *sub = cj_get(subs, name);
    return sub ? cj_str(cj_get(cj_get(sub, o->metricOp), "field"), NULL) : NULL;
}
/******************************************************************************/
enum { SPECIAL_NONE, SPECIAL_IP_BOTH, SPECIAL_IP_PORT, SPECIAL_IP_PORT_U };
LOCAL int ip16_cmp(const void *a, const void *b)
{
    return memcmp(a, b, 16);
}

/******************************************************************************/
// ip:port terms: a segment's distinct (ip code, port code) pairs, so its text key is made once per pair, not per row
typedef struct {
    uint64_t *keys;
    int64_t  *vals;
    size_t    cap, n;
} PairMap;
#define PAIR_EMPTY UINT64_MAX

LOCAL void pm_init(PairMap *m, size_t cap)
{
    m->cap = cap;
    m->n = 0;
    m->keys = malloc(cap * sizeof(uint64_t));
    memset(m->keys, 0xff, cap * sizeof(uint64_t));
    m->vals = calloc(cap, sizeof(int64_t));
}
LOCAL void pm_free(PairMap *m)
{
    free(m->keys);
    free(m->vals);
}
LOCAL int64_t *pm_find(PairMap *m, uint64_t key, int *isNew);
LOCAL void pm_grow(PairMap *m)
{
    PairMap g;
    pm_init(&g, m->cap * 2);
    for (size_t i = 0; i < m->cap; i++) {
        if (m->keys[i] == PAIR_EMPTY) continue;
        int isNew;
        *pm_find(&g, m->keys[i], &isNew) = m->vals[i];
    }
    pm_free(m);
    *m = g;
}
// The pair's value, a new one starts at 0, the pointer is good until the next pm_find
LOCAL int64_t *pm_find(PairMap *m, uint64_t key, int *isNew)
{
    if ((m->n + 1) * 2 > m->cap) pm_grow(m);
    uint64_t h = key * 0x9E3779B97F4A7C15ULL;
    size_t mask = m->cap - 1, i = (h ^ (h >> 29)) & mask;
    while (m->keys[i] != PAIR_EMPTY) {
        if (m->keys[i] == key) {
            *isNew = 0;
            return &m->vals[i];
        }
        i = (i + 1) & mask;
    }
    m->keys[i] = key;
    m->n++;
    *isNew = 1;
    return &m->vals[i];
}
// Asks for the pair's place ahead of its pm_find: the tables are far bigger than the cache, so most finds wait on memory
static inline void pm_prefetch(const PairMap *m, uint64_t key)
{
    uint64_t h = key * 0x9E3779B97F4A7C15ULL;
    size_t i = (h ^ (h >> 29)) & (m->cap - 1);
    __builtin_prefetch(&m->keys[i], 1);
    __builtin_prefetch(&m->vals[i], 1);
}
#define PM_BATCH 32     // rows whose pairs are asked for together
// a pair's count and the order's metric
typedef struct {
    uint64_t count;
    double   msum;
    uint64_t mcnt;
    uint64_t idh;       // the ip and port's hash, for a cardinality order
} PairAgg;
LOCAL int64_t *pm_get(PairMap *m, uint64_t key)
{
    uint64_t h = key * 0x9E3779B97F4A7C15ULL;
    size_t mask = m->cap - 1, i = (h ^ (h >> 29)) & mask;
    while (m->keys[i] != PAIR_EMPTY) {
        if (m->keys[i] == key) return &m->vals[i];
        i = (i + 1) & mask;
    }
    return NULL;
}
#define PAIR_KEY(ipCode, portCode) (((uint64_t)(ipCode) << 32) | (portCode))

// The bucket key of an ip and port code, ip:port, ip.port for ipv6 or ip_port for ipPortU
LOCAL GBytes *ip_port_key(Seg *s, Col *ci, Col *cp, uint64_t pair, int special, CBuf *kb)
{
    TVal pv;
    tval(s, cp, (uint32_t)pair, &pv);
    // dict_text resets kb, an ip that didn't parse is a keyword column
    dict_text(s, ci, (uint32_t)(pair >> 32), kb);
    int v6 = kb->p && memchr(kb->p, ':', kb->len) != NULL;
    cb_putc(kb, special == SPECIAL_IP_PORT_U ? '_' : v6 ? '.' : ':');
    cb_int(kb, pv.i);
    TVal kv = {.t = 'S', .s = kb->p, .len = kb->len};
    return tval_key(&kv);
}

LOCAL void bucket_overlay(Ctx *ctx, SR *sr, Bits parent, const char *field, int special, GBytes *key, Bits out);

// The overlay's docs in or out of a terms bucket
LOCAL void bucket_overlay(Ctx *ctx, SR *sr, Bits parent, const char *field, int special, GBytes *key, Bits out)
{
    Seg *s = sr->s;
    TVal v;
    key_tval(key, &v);
    GPtrArray *idl[2] = {NULL, NULL};
    if (special == SPECIAL_NONE) ov_ids(sr->ov, field, &idl[0], &idl[1]);
    for (int l = 0; l < 2; l++)
    for (guint i = 0; idl[l] && i < idl[l]->len; i++) {
        const char *id = g_ptr_array_index(idl[l], i);
        int64_t row = seg_find_id(s, id, strlen(id));
        if (row < 0 || !bit_in(parent, s->rows, row)) continue;
        Entry *e = doc_field(ctx, sr, row, id, field);
        int hit = 0;
        CBuf kb = {0};
        tval_json(&v, &kb);
        for (guint k = 0; e && k < e->frags->len && !hit; k++)
            hit = strcmp(g_ptr_array_index(e->frags, k), kb.p) == 0;
        free(kb.p);
        if (hit) bits_set(out, row);
        else bits_clear(out, row);
        if (e) entry_free(e);
    }
}
/******************************************************************************/
// Counts a row's distinct codes, stamp[code] remembers the last row counted
LOCAL void count_row_codes(uint32_t *codes, uint32_t n, uint32_t row, uint32_t *stamp, uint32_t *counts)
{
    for (uint32_t k = 0; k < n; k++) {
        uint32_t c = codes[k];
        if (stamp[c] == row + 1) continue;
        stamp[c] = row + 1;
        counts[c]++;
    }
}
/******************************************************************************/
// Sub aggregations that are all sum, min, max, avg or value_count of one-value integer fields: each bucket's metrics
// kept while it counts, instead of each bucket's rows gathered and a pass for each.
enum { SM_SUM, SM_MIN, SM_MAX, SM_AVG, SM_COUNT };
#define SSUBS_MAX 32
typedef struct SubAcc {
    double   sum, min, max;
    uint64_t cnt;
} SubAcc;
typedef struct {
    const CJ   *subs;
    int         nm;
    int         ops[SSUBS_MAX];
    const char *mf[SSUBS_MAX];
    Col        *mc[SSUBS_MAX];  // the segment's columns, ssubs_cols sets them
} SSubs;
LOCAL int sm_op(const char *op)
{
    return strcmp(op, "sum") == 0 ? SM_SUM : strcmp(op, "min") == 0 ? SM_MIN : strcmp(op, "max") == 0 ? SM_MAX :
           strcmp(op, "avg") == 0 ? SM_AVG : strcmp(op, "value_count") == 0 ? SM_COUNT : -1;
}
// 1 when every sub agg is a simple metric of a field
LOCAL int ssubs_ops(const CJ *subs, SSubs *ss)
{
    memset(ss, 0, sizeof(*ss));
    if (!subs || subs->type != CJ_OBJ || !subs->len) return 0;
    ss->subs = subs;
    for (const CJ *a = subs->child; a; a = a->next) {
        const char *op = metric_op(a);
        if (!op || ss->nm >= SSUBS_MAX || a->len != 1) return 0;
        int k = sm_op(op);
        if (k < 0) return 0;
        ss->ops[ss->nm] = k;
        ss->mf[ss->nm] = cj_str(cj_get(cj_get(a, op), "field"), NULL);
        if (!ss->mf[ss->nm]) return 0;
        ss->nm++;
    }
    return 1;
}
// 1 when they are, each of a one-value integer field, and no searched doc is overlaid
LOCAL int ssubs_parse(Ctx *ctx, const CJ *subs, Bits *parent, SSubs *ss)
{
    if (!ssubs_ops(subs, ss)) return 0;
    for (int si = 0; si < ctx->nsr; si++) {
        SR *sr = &ctx->srs[si];
        if (!parent[si]) continue;
        // an overlaid doc's field is checked one by one by the general path
        if (sr->ov && g_hash_table_size(sr->ov->fields)) return 0;
        for (int m = 0; m < ss->nm; m++) {
            Col *c = seg_col(sr->s, ss->mf[m]);
            if (c && (c->type != T_INT || (c->flags & CF_MULTI))) return 0;
        }
    }
    return 1;
}
LOCAL void ssubs_cols(Seg *s, SSubs *ss)
{
    for (int m = 0; m < ss->nm; m++) {
        ss->mc[m] = seg_col(s, ss->mf[m]);
        if (ss->mc[m] && (!seg_load_col(s, ss->mc[m]) || !seg_load_dict(s, ss->mc[m]))) ss->mc[m] = NULL;
    }
}
LOCAL void ssubs_add(const SSubs *ss, SubAcc *a, uint32_t r)
{
    for (int m = 0; m < ss->nm; m++) {
        Col *c = ss->mc[m];
        if (!c) continue;
        uint64_t code = bp_get(c->codes, c->w, r);
        if (!code) continue;
        double d = (double)c->di[code - 1];
        if (a[m].cnt == 0 || d < a[m].min) a[m].min = d;
        if (a[m].cnt == 0 || d > a[m].max) a[m].max = d;
        a[m].sum += d;
        a[m].cnt++;
    }
}
LOCAL void ssubs_bucket_add(const SSubs *ss, Bucket *b, int si, uint32_t r)
{
    uint64_t stamp = ((uint64_t)si << 32) | (r + 1);
    if (b->accLast == stamp) return;
    b->accLast = stamp;
    if (!b->acc) b->acc = calloc(ss->nm, sizeof(SubAcc));
    ssubs_add(ss, b->acc, r);
}
// A row in a bucket: its simple sub metrics when ss, else the row for the sub aggs
LOCAL void bucket_hit(const SSubs *ss, Bucket *b, int nsr, int si, uint32_t r)
{
    if (ss) ssubs_bucket_add(ss, b, si, r);
    else bucket_row(b, nsr, si, r);
}
LOCAL void sub_json(const CJ *a, int op, const SubAcc *x, CBuf *o)
{
    cb_str(o, a->key, a->keyLen);
    cb_puts(o, ":{\"value\":");
    switch (op) {
    case SM_SUM: cb_dbl(o, x->sum); break;
    case SM_COUNT: cb_int(o, x->cnt); break;
    case SM_MIN: if (x->cnt) cb_dbl(o, x->min); else cb_puts(o, "null"); break;
    case SM_MAX: if (x->cnt) cb_dbl(o, x->max); else cb_puts(o, "null"); break;
    case SM_AVG: if (x->cnt) cb_dbl(o, x->sum / x->cnt); else cb_puts(o, "null"); break;
    }
    cb_putc(o, '}');
}
// The sub aggs' members, as run_aggs would write them, a is NULL for none
LOCAL void ssubs_json(const SSubs *ss, const SubAcc *acc, CBuf *o)
{
    int m = 0;
    for (const CJ *a = ss->subs->child; a; a = a->next, m++) {
        SubAcc z = {0};
        if (m) cb_putc(o, ',');
        sub_json(a, ss->ops[m], acc ? &acc[m] : &z, o);
    }
}
/******************************************************************************/
// One segment's part of terms_rows_ex for the keys of a field, or both ip fields
LOCAL void rows_seg(Ctx *ctx, const GPtrArray *list, const char *field, int special, Bits *parent, SSubs *ss, int si, uint32_t *codes)
{
    Seg *s = ctx->srs[si].s;
    const char *fields[2] = {field, special == SPECIAL_IP_BOTH ? "destination.ip" : NULL};
    if (special == SPECIAL_IP_BOTH) fields[0] = "source.ip";
    Col *cols[2] = {NULL, NULL};
    int32_t *cb[2] = {NULL, NULL};
    for (int f = 0; f < 2; f++) {
        if (!fields[f]) continue;
        Col *c = seg_col(s, fields[f]);
        if (!c || c->type == T_RAW || !seg_load_col(s, c) || !seg_load_dict(s, c)) continue;
        cols[f] = c;
        cb[f] = malloc(sizeof(int32_t) * (c->ndict + 1));
        memset(cb[f], 0xff, sizeof(int32_t) * (c->ndict + 1));
        for (guint i = 0; i < list->len; i++) {
            Bucket *b = g_ptr_array_index(list, i);
            TVal v;
            key_tval(b->key, &v);
            uint32_t lo, hi;
            if (!tval_codes(s, c, &v, &lo, &hi)) continue;
            for (uint32_t code = lo; code < hi; code++) cb[f][code] = i;
        }
    }
    if ((cols[0] || cols[1]) && !ss) {
        // each bucket's rows gathered here, then put in the bucket in one copy
        RowVec *rv = calloc(list->len, sizeof(RowVec));
        FOR_BITS(parent[si], s->rows, r) {
            for (int f = 0; f < 2; f++) {
                if (!cols[f]) continue;
                int ia, pr;
                uint32_t n = col_row(cols[f], r, codes, MAX_ROW_VALUES, &ia, &pr);
                for (uint32_t k = 0; k < n; k++) {
                    int32_t i = cb[f][codes[k]];
                    if (i >= 0) rowvec_add(&rv[i], r);
                }
            }
        }
        for (guint i = 0; i < list->len; i++) {
            if (!rv[i].n) continue;
            Bucket *b = g_ptr_array_index(list, i);
            if (!b->rows) {
                b->nr = ctx->nsr;
                b->rows = g_new0(GArray *, ctx->nsr);
            }
            if (!b->rows[si]) b->rows[si] = g_array_sized_new(FALSE, FALSE, sizeof(uint32_t), rv[i].n);
            g_array_append_vals(b->rows[si], rv[i].v, rv[i].n);
            free(rv[i].v);
        }
        free(rv);
    } else if (cols[0] || cols[1]) {
        FOR_BITS(parent[si], s->rows, r) {
            for (int f = 0; f < 2; f++) {
                if (!cols[f]) continue;
                int ia, pr;
                uint32_t n = col_row(cols[f], r, codes, MAX_ROW_VALUES, &ia, &pr);
                for (uint32_t k = 0; k < n; k++) {
                    int32_t i = cb[f][codes[k]];
                    if (i >= 0) bucket_hit(ss, g_ptr_array_index(list, i), ctx->nsr, si, r);
                }
            }
        }
    }
    free(cb[0]);
    free(cb[1]);
}
typedef struct {
    Ctx             *ctx;
    const GPtrArray *list;
    const char      *field;
    int              special;
    Bits            *parent;
    int              first;     // the segments done now
} RowsWork;
LOCAL void rows_work(void *arg, int i)
{
    RowsWork *w = arg;
    int si = w->first + i;
    if (!w->parent[si]) return;
    uint32_t *codes = malloc(sizeof(uint32_t) * MAX_ROW_VALUES);
    rows_seg(w->ctx, w->list, w->field, w->special, w->parent, NULL, si, codes);
    free(codes);
}
/******************************************************************************/
// One pass over each segment that gives the top buckets their rows
// ss, when given, keeps the buckets' simple sub metrics instead of their rows
LOCAL void terms_rows_ex(Ctx *ctx, GPtrArray *list, const char *field, int special, Bits *parent, SSubs *ss)
{
    uint64_t rows = 0;
    for (guint i = 0; i < list->len; i++) rows += ((Bucket *)g_ptr_array_index(list, i))->count;
    if (!ss && (special == SPECIAL_NONE || special == SPECIAL_IP_BOTH) && !ctx->inTask && loadThreads > 1 && rows >= 100000) {
        // a few segments at once, each fills only its own place in the buckets
        for (guint i = 0; i < list->len; i++) {
            Bucket *b = g_ptr_array_index(list, i);
            if (b->rows) continue;
            b->nr = ctx->nsr;
            b->rows = g_new0(GArray *, ctx->nsr);
        }
        RowsWork w = {.ctx = ctx, .list = list, .field = field, .special = special, .parent = parent};
        for (int n; w.first < ctx->nsr && ctx_live(ctx); w.first += n) {
            n = ctx->nsr - w.first < loadThreads ? ctx->nsr - w.first : loadThreads;
            par_run(rows_work, &w, n);
            for (int i = 0; i < n; i++) seg_done(ctx, &ctx->srs[w.first + i]);
        }
        return;
    }
    for (int si = 0; si < ctx->nsr && ctx_live(ctx); seg_done(ctx, &ctx->srs[si]), si++) {
        SR *sr = &ctx->srs[si];
        Seg *s = sr->s;
        if (!parent[si]) continue;
        if (ss) ssubs_cols(s, ss);
        if (special == SPECIAL_IP_PORT || special == SPECIAL_IP_PORT_U) {
            Col *ci = seg_col(s, "destination.ip"), *cp = seg_col(s, "destination.port");
            if (!ci || !cp || !seg_load_col(s, ci) || !seg_load_col(s, cp) || !seg_load_dict(s, ci) || !seg_load_dict(s, cp)) continue;
            GHashTable *idx = g_hash_table_new(ark_bytes_hash, g_bytes_equal);
            for (guint i = 0; i < list->len; i++) {
                Bucket *b = g_ptr_array_index(list, i);
                g_hash_table_insert(idx, b->key, b);
            }
            // each top bucket's (ip code, port code) here, from its key, so a row is matched by its codes alone
            CBuf kb = {0};
            PairMap pm;
            pm_init(&pm, 64);
            int byKey = 1;
            for (guint i = 0; i < list->len && byKey; i++) {
                Bucket *b = g_ptr_array_index(list, i);
                TVal kv;
                key_tval(b->key, &kv);
                if (kv.t != 'S' || kv.len >= 128) {
                    byKey = 0;
                    break;
                }
                char text[128];
                memcpy(text, kv.s, kv.len);
                text[kv.len] = 0;
                // ip:port, ip.port for ipv6, ip_port for ipPortU
                char *colon = strchr(text, ':');
                char *sep = special == SPECIAL_IP_PORT_U ? strrchr(text, '_') : colon && strchr(colon + 1, ':') ? strrchr(text, '.') : colon;
                if (!sep) {
                    byKey = 0;
                    break;
                }
                *sep = 0;
                TVal iv = {.t = 'S', .s = text, .len = sep - text};
                if (ci->type == T_IP) {
                    if (!ip_parse(text, iv.ip)) continue;
                    iv.t = 'I';
                }
                TVal pv = {.t = 'N', .i = strtoll(sep + 1, NULL, 10)};
                uint32_t ilo, ihi, plo, phi;
                if (!tval_codes(s, ci, &iv, &ilo, &ihi) || !tval_codes(s, cp, &pv, &plo, &phi)) continue;
                for (uint32_t ic = ilo; ic < ihi; ic++)
                    for (uint32_t pc = plo; pc < phi; pc++) {
                        int isNew;
                        *pm_find(&pm, PAIR_KEY(ic, pc), &isNew) = (int64_t)(intptr_t)b;
                    }
            }
            if (byKey) {
                if (pm.n) {
                    // most rows' port isn't a top bucket's
                    uint8_t *portHit = calloc(cp->ndict + 1, 1);
                    uint8_t *ipHit = calloc(ci->ndict + 1, 1);
                    for (size_t i = 0; i < pm.cap; i++)
                        if (pm.keys[i] != PAIR_EMPTY) {
                            portHit[(uint32_t)pm.keys[i]] = 1;
                            ipHit[(uint32_t)(pm.keys[i] >> 32)] = 1;
                        }
                    if (!(cp->flags & CF_MULTI) && !(ci->flags & CF_MULTI)) {
                        FOR_BITS(parent[si], s->rows, r) {
                            uint64_t pc = bp_get(cp->codes, cp->w, r);
                            if (!pc || !portHit[pc - 1]) continue;
                            uint64_t ic = bp_get(ci->codes, ci->w, r);
                            if (!ic || !ipHit[ic - 1]) continue;
                            int64_t *v = pm_get(&pm, PAIR_KEY(ic - 1, pc - 1));
                            if (v) bucket_hit(ss, (Bucket *)(intptr_t)*v, ctx->nsr, si, r);
                        }
                    } else FOR_BITS(parent[si], s->rows, r) {
                        int ia, pr;
                        uint32_t np = col_row(cp, r, ctx->codes2, 4, &ia, &pr);
                        if (!np || !portHit[ctx->codes2[0]]) continue;
                        uint32_t ni = col_row(ci, r, ctx->codes, MAX_ROW_VALUES, &ia, &pr);
                        for (uint32_t k = 0; k < ni; k++) {
                            if (!ipHit[ctx->codes[k]]) continue;
                            int64_t *v = pm_get(&pm, PAIR_KEY(ctx->codes[k], ctx->codes2[0]));
                            if (v) bucket_hit(ss, (Bucket *)(intptr_t)*v, ctx->nsr, si, r);
                        }
                    }
                    free(portHit);
                    free(ipHit);
                }
                pm_free(&pm);
                free(kb.p);
                g_hash_table_destroy(idx);
                continue;
            }
            // a key that isn't ip and port text, each pair's bucket by its text, -1 when it isn't a top one
            pm_free(&pm);
            pm_init(&pm, 1024);
            FOR_BITS(parent[si], s->rows, r) {
                int ia, pr;
                uint32_t np = col_row(cp, r, ctx->codes2, 4, &ia, &pr);
                if (!np) continue;
                uint32_t ni = col_row(ci, r, ctx->codes, MAX_ROW_VALUES, &ia, &pr);
                for (uint32_t k = 0; k < ni; k++) {
                    uint64_t pair = PAIR_KEY(ctx->codes[k], ctx->codes2[0]);
                    int isNew;
                    int64_t *v = pm_find(&pm, pair, &isNew);
                    if (isNew) {
                        GBytes *key = ip_port_key(s, ci, cp, pair, special, &kb);
                        Bucket *b = g_hash_table_lookup(idx, key);
                        g_bytes_unref(key);
                        *v = b ? (int64_t)(intptr_t)b : -1;
                    }
                    if (*v != -1) bucket_hit(ss, (Bucket *)(intptr_t)*v, ctx->nsr, si, r);
                }
            }
            pm_free(&pm);
            free(kb.p);
            g_hash_table_destroy(idx);
            continue;
        }
        rows_seg(ctx, list, field, special, parent, ss, si, ctx->codes);
    }
}
LOCAL void terms_rows(Ctx *ctx, GPtrArray *list, const char *field, int special, Bits *parent)
{
    terms_rows_ex(ctx, list, field, special, parent, NULL);
}
/******************************************************************************/
// A segment column's counts in code order, which is key order, for merging without hashing every key
typedef struct {
    Seg      *s;
    Col      *c;
    uint32_t *counts;
    uint32_t  pos;
    TVal      v;
} TList;

typedef struct {
    int64_t count;
    TVal    v;
} TCand;

LOCAL int tcand_cmp(const TCand *a, const TCand *b, const Order *o)
{
    int c = 0;
    if (strcmp(o->orderKey, "_count") == 0) c = a->count < b->count ? -1 : a->count > b->count;
    else c = tval_cmp(&a->v, &b->v);
    if (o->desc) c = -c;
    return c ? c : tval_cmp(&a->v, &b->v);
}
LOCAL int tlist_next(TList *l)
{
    while (l->pos < l->c->ndict && !l->counts[l->pos]) l->pos++;
    if (l->pos >= l->c->ndict) return 0;
    tval(l->s, l->c, l->pos, &l->v);
    return 1;
}
// The top size keys of the lists by o, in o's order, and the count of every key
LOCAL GPtrArray *terms_merge(GArray *lists, int64_t size, int64_t minDoc, const Order *o, GHashTable *h, int64_t *total)
{
    TList *ls = (TList *)lists->data;
    // there can't be more keys than the dictionaries hold, a huge size asks for no more than that
    int64_t most = 0;
    for (guint i = 0; i < lists->len; i++) most += ls[i].c->ndict;
    if (size > most) size = most;
    if (size < 1) size = 1;
    TCand *heap = malloc(sizeof(TCand) * size);    // the worst of the kept at the top
    int64_t nh = 0;
    int live = 0;
    int *alive = malloc(sizeof(int) * (lists->len ? lists->len : 1));
    for (guint i = 0; i < lists->len; i++) {
        alive[i] = tlist_next(&ls[i]);
        live += alive[i];
    }
    while (live) {
        int min = -1;
        for (guint i = 0; i < lists->len; i++)
            if (alive[i] && (min < 0 || tval_cmp(&ls[i].v, &ls[min].v) < 0)) min = i;
        TCand cand = {0, ls[min].v};
        for (guint i = 0; i < lists->len; i++) {
            if (!alive[i] || (i != (guint)min && tval_cmp(&ls[i].v, &cand.v) != 0)) continue;
            cand.count += ls[i].counts[ls[i].pos];
            ls[i].pos++;
            if (!tlist_next(&ls[i])) {
                alive[i] = 0;
                live--;
            }
        }
        *total += cand.count;
        if (cand.count < minDoc) continue;
        if (nh < size) {
            // sift up, the worst rises
            int64_t j = nh++;
            heap[j] = cand;
            while (j > 0 && tcand_cmp(&heap[(j - 1) / 2], &heap[j], o) < 0) {
                TCand t = heap[j];
                heap[j] = heap[(j - 1) / 2];
                heap[(j - 1) / 2] = t;
                j = (j - 1) / 2;
            }
        } else if (tcand_cmp(&cand, &heap[0], o) < 0) {
            heap[0] = cand;
            int64_t j = 0;
            while (1) {
                int64_t l = 2 * j + 1, r = l + 1, w = j;
                if (l < nh && tcand_cmp(&heap[l], &heap[w], o) > 0) w = l;
                if (r < nh && tcand_cmp(&heap[r], &heap[w], o) > 0) w = r;
                if (w == j) break;
                TCand t = heap[j];
                heap[j] = heap[w];
                heap[w] = t;
                j = w;
            }
        }
    }
    // pop the worst first, filling from the back
    GPtrArray *list = g_ptr_array_new();
    g_ptr_array_set_size(list, nh);
    for (int64_t n = nh; n > 0; n--) {
        Bucket *b = g_new0(Bucket, 1);
        b->key = tval_key(&heap[0].v);
        b->count = heap[0].count;
        g_hash_table_insert(h, b->key, b);
        list->pdata[n - 1] = b;
        heap[0] = heap[n - 1];
        int64_t j = 0, m = n - 1;
        while (1) {
            int64_t l = 2 * j + 1, r = l + 1, w = j;
            if (l < m && tcand_cmp(&heap[l], &heap[w], o) > 0) w = l;
            if (r < m && tcand_cmp(&heap[r], &heap[w], o) > 0) w = r;
            if (w == j) break;
            TCand t = heap[j];
            heap[j] = heap[w];
            heap[w] = t;
            j = w;
        }
    }
    free(alive);
    free(heap);
    return list;
}
/******************************************************************************/
// A terms aggregation's include and exclude: a list of values or a regex the whole value matches
typedef struct {
    GHashTable *inc, *exc;
    Re         *incRe, *excRe;
    int         any;
} TermFilter;
LOCAL void term_filter_side(const CJ *j, GHashTable **set, Re **re, Ctx *ctx)
{
    if (!j) return;
    if (j->type == CJ_STR) {
        char *why = NULL;
        *re = re_full(j->s, j->len, &why);
        if (!*re) {
            ctx_error(ctx, 400, "bad terms include/exclude regex: %s", why);
            g_free(why);
        }
        return;
    }
    if (j->type != CJ_ARR) return;
    *set = g_hash_table_new_full(ark_str_hash, g_str_equal, g_free, NULL);
    for (CJ *p = j->child; p; p = p->next) {
        if (p->type == CJ_STR) g_hash_table_add(*set, g_strndup(p->s, p->len));
        else if (p->type == CJ_NUM) g_hash_table_add(*set, p->isInt ? g_strdup_printf("%lld", (long long)p->i) : g_strdup_printf("%.17g", p->d));
    }
}
LOCAL void term_filter_init(TermFilter *tf, const CJ *terms, Ctx *ctx)
{
    memset(tf, 0, sizeof(*tf));
    term_filter_side(cj_get(terms, "include"), &tf->inc, &tf->incRe, ctx);
    term_filter_side(cj_get(terms, "exclude"), &tf->exc, &tf->excRe, ctx);
    tf->any = tf->inc || tf->exc || tf->incRe || tf->excRe;
}
LOCAL void term_filter_free(TermFilter *tf)
{
    if (tf->inc) g_hash_table_destroy(tf->inc);
    if (tf->exc) g_hash_table_destroy(tf->exc);
    re_free(tf->incRe);
    re_free(tf->excRe);
}
LOCAL int term_filter_ok(const TermFilter *tf, const TVal *v)
{
    if (!tf->any) return 1;
    char tmp[64];
    char *own = NULL;
    const char *text = tmp;
    switch (v->t) {
    case 'S': text = own = g_strndup(v->s, v->len); break;
    case 'I': ip_format(v->ip, tmp, sizeof(tmp)); break;
    case 'D':
        if (v->d == (double)(int64_t)v->d) snprintf(tmp, sizeof(tmp), "%lld", (long long)v->d);
        else snprintf(tmp, sizeof(tmp), "%.17g", v->d);
        break;
    case 'B': snprintf(tmp, sizeof(tmp), "%s", v->i ? "true" : "false"); break;
    default: snprintf(tmp, sizeof(tmp), "%lld", (long long)v->i); break;
    }
    // a regex past its match limit leaves the value out
    int ok = 1;
    if (tf->inc && !g_hash_table_contains(tf->inc, text)) ok = 0;
    if (ok && tf->incRe && re_test(tf->incRe, text, strlen(text)) != 1) ok = 0;
    if (ok && tf->exc && g_hash_table_contains(tf->exc, text)) ok = 0;
    if (ok && tf->excRe && re_test(tf->excRe, text, strlen(text)) != 0) ok = 0;
    g_free(own);
    return ok;
}
// Each bucket's ordering metric run over its rows, for the metrics the counting pass can't keep
LOCAL uint64_t hash_bytes64(const void *p, size_t n)
{
    // FNV-1a then a final mix
    const uint8_t *b = p;
    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 1099511628211ULL;
    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdULL;
    h ^= h >> 33;
    return h;
}
// Each bucket's cardinality of mfield in one pass over the rows, instead of a row bitmap per bucket per segment and a
// metric pass for each: a set of (bucket, value hash) pairs, a new pair adds one to its bucket. The value hash is 64 bits,
// a collision could undercount by one, OpenSearch/Elasticsearch's own cardinality is an estimate too.
LOCAL int terms_card(Ctx *ctx, GPtrArray *list, const char *field, int special, const char *mfield, Bits *parent)
{
    if (special != SPECIAL_NONE && special != SPECIAL_IP_BOTH) return 0;
    uint64_t *card = calloc(list->len ? list->len : 1, sizeof(uint64_t));
    PairMap pm;
    pm_init(&pm, 4096);
    GHashTable *idx = NULL;
    for (int si = 0; si < ctx->nsr && ctx_live(ctx); si++) {
        SR *sr = &ctx->srs[si];
        Seg *s = sr->s;
        if (!parent[si]) continue;
        Col *mc = seg_col(s, mfield);
        if (!mc || mc->type == T_RAW || !seg_load_col(s, mc) || !seg_load_dict(s, mc)) continue;
        const char *fields[2] = {field, special == SPECIAL_IP_BOTH ? "destination.ip" : NULL};
        if (special == SPECIAL_IP_BOTH) fields[0] = "source.ip";
        Col *cols[2] = {NULL, NULL};
        int32_t *cb[2] = {NULL, NULL};
        for (int f = 0; f < 2; f++) {
            if (!fields[f]) continue;
            Col *c = seg_col(s, fields[f]);
            if (!c || c->type == T_RAW || !seg_load_col(s, c) || !seg_load_dict(s, c)) continue;
            cols[f] = c;
            cb[f] = malloc(sizeof(int32_t) * (c->ndict + 1));
            memset(cb[f], 0xff, sizeof(int32_t) * (c->ndict + 1));
            if (list->len <= c->ndict) {
                for (guint i = 0; i < list->len; i++) {
                    TVal v;
                    key_tval(((Bucket *)g_ptr_array_index(list, i))->key, &v);
                    uint32_t lo, hi;
                    if (!tval_codes(s, c, &v, &lo, &hi)) continue;
                    for (uint32_t code = lo; code < hi; code++) cb[f][code] = i;
                }
            } else {
                // more buckets than values here, look each value up instead
                if (!idx) {
                    idx = g_hash_table_new(ark_bytes_hash, g_bytes_equal);
                    for (guint i = 0; i < list->len; i++)
                        g_hash_table_insert(idx, ((Bucket *)g_ptr_array_index(list, i))->key, GINT_TO_POINTER(i + 1));
                }
                for (uint32_t code = 0; code < c->ndict; code++) {
                    TVal v;
                    tval(s, c, code, &v);
                    GBytes *k = tval_key(&v);
                    int i = GPOINTER_TO_INT(g_hash_table_lookup(idx, k));
                    g_bytes_unref(k);
                    if (i) cb[f][code] = i - 1;
                }
            }
        }
        if (cols[0] || cols[1]) {
            uint64_t *mh = calloc(mc->ndict + 1, sizeof(uint64_t));   // each value code's hash, 0 not yet
            uint32_t *mcodes = malloc(sizeof(uint32_t) * MAX_ROW_VALUES);   // pool threads have small stacks
            FOR_BITS(parent[si], s->rows, r) {
                int ia, pr;
                uint32_t nm = col_row(mc, r, mcodes, MAX_ROW_VALUES, &ia, &pr);
                if (!nm) continue;
                for (int f = 0; f < 2; f++) {
                    if (!cols[f]) continue;
                    uint32_t n = col_row(cols[f], r, ctx->codes, MAX_ROW_VALUES, &ia, &pr);
                    for (uint32_t k = 0; k < n; k++) {
                        int32_t i = cb[f][ctx->codes[k]];
                        if (i < 0) continue;
                        for (uint32_t j = 0; j < nm; j++) {
                            uint32_t code = mcodes[j];
                            if (!mh[code]) {
                                TVal v;
                                tval(s, mc, code, &v);
                                GBytes *kb = tval_key(&v);
                                gsize kl;
                                const void *kd = g_bytes_get_data(kb, &kl);
                                mh[code] = hash_bytes64(kd, kl) | 1;
                                g_bytes_unref(kb);
                            }
                            uint64_t key = (mh[code] ^ ((uint64_t)i * 0x9E3779B97F4A7C15ULL)) & ~1ULL;
                            int isNew;
                            pm_find(&pm, key, &isNew);
                            if (isNew) card[i]++;
                        }
                    }
                }
            }
            free(mh);
            free(mcodes);
        }
        free(cb[0]);
        free(cb[1]);
    }
    for (guint i = 0; i < list->len; i++) {
        Bucket *b = g_ptr_array_index(list, i);
        b->metric = (double)card[i];
        b->mcount = 1;
    }
    if (idx) g_hash_table_destroy(idx);
    pm_free(&pm);
    free(card);
    return 1;
}
LOCAL void terms_post_metric(Ctx *ctx, GPtrArray *list, const Order *o, const CJ *subs, Bits *parent, const char *field, int special)
{
    char name[256];
    g_strlcpy(name, o->orderKey, sizeof(name));
    char *pk = NULL, *br = strchr(name, '[');
    if (br) {
        *br = 0;
        pk = br + 1;
        char *e = strchr(pk, ']');
        if (e) *e = 0;
    }
    const CJ *sub = cj_get(subs, name);
    const CJ *spec = sub ? cj_get(sub, o->metricOp) : NULL;
    Bits *bb = calloc(ctx->nsr ? ctx->nsr : 1, sizeof(Bits));
    for (guint i = 0; i < list->len && ctx_live(ctx); i++) {
        Bucket *b = g_ptr_array_index(list, i);
        for (int si = 0; si < ctx->nsr; si++) {
            SR *sr = &ctx->srs[si];
            bb[si] = parent[si] ? rows_bits(b->rows ? b->rows[si] : NULL, sr->s->rows) : NULL;
            // the bucket's rows as the overlay has them, like bucket_subs, so the order is by what is shown
            if (bb[si] && field && special == SPECIAL_NONE && sr->ov && g_hash_table_size(sr->ov->fields)) {
                bits_widen(bb[si], sr->s->rows);
                bucket_overlay(ctx, sr, parent[si], field, special, b->key, bb[si]);
                bits_narrow(bb[si], sr->s->rows);
            }
        }
        CBuf mb = {0};
        run_metric(ctx, o->metricOp, spec, bb, &mb);
        for (int si = 0; si < ctx->nsr; si++) free(bb[si]);
        Arena a = {0};
        CJ *r = mb.p ? cj_parse(&a, mb.p, mb.len, NULL) : NULL;
        const CJ *val = cj_get(r, "value");
        if (!val) {
            // m[95] names the 95.0 key as well as m[95.0] does
            const CJ *vals = cj_get(r, "values");
            val = pk ? cj_get(vals, pk) : vals ? vals->child : NULL;
            if (!val && pk) {
                char *pe;
                double want = strtod(pk, &pe);
                for (const CJ *x = vals ? vals->child : NULL; x && !val && pe != pk; x = x->next) {
                    char kb[64];
                    snprintf(kb, sizeof(kb), "%.*s", (int)x->keyLen, x->key);
                    if (strtod(kb, NULL) == want) val = x;
                }
            }
        }
        // a bucket without the metric goes last either way, but an empty min is +inf and an empty max -inf, as in
        // order_metric_cmp
        b->metric = val && val->type == CJ_NUM ? cj_num(val, 0) : strcmp(o->metricOp, "min") == 0 ? INFINITY :
                    strcmp(o->metricOp, "max") == 0 || o->desc ? -INFINITY : INFINITY;
        b->mcount = 1;
        arena_free(&a);
        free(mb.p);
    }
    free(bb);
}
// ip:port counts by binary ip and port across segments, text only for the buckets that can make the top
typedef struct {
    uint64_t h;          // 0 empty
    uint8_t  ip[16];
    int64_t  port;
    int64_t  count;
    double   msum;
    uint64_t mcnt;
} IppEnt;
typedef struct {
    IppEnt *e;
    size_t  cap, n;
} IppTab;
LOCAL IppEnt *ipp_find(IppTab *t, const uint8_t ip[16], int64_t port)
{
    if (t->n * 2 >= t->cap) {
        size_t ncap = t->cap ? t->cap * 2 : 4096;
        IppEnt *ne = calloc(ncap, sizeof(IppEnt));
        for (size_t i = 0; i < t->cap; i++) {
            if (!t->e[i].h) continue;
            size_t j = t->e[i].h & (ncap - 1);
            while (ne[j].h) j = (j + 1) & (ncap - 1);
            ne[j] = t->e[i];
        }
        free(t->e);
        t->e = ne;
        t->cap = ncap;
    }
    uint64_t h = (hash_bytes64(ip, 16) ^ ((uint64_t)port * 0x9E3779B97F4A7C15ULL)) | 1;
    size_t i = h & (t->cap - 1);
    while (t->e[i].h) {
        if (t->e[i].h == h && t->e[i].port == port && memcmp(t->e[i].ip, ip, 16) == 0) return &t->e[i];
        i = (i + 1) & (t->cap - 1);
    }
    t->e[i].h = h;
    memcpy(t->e[i].ip, ip, 16);
    t->e[i].port = port;
    t->n++;
    return &t->e[i];
}
// The order's value, larger is better, like bucket_cmp_order's first key
LOCAL double ipp_val(const IppEnt *e, const Order *o)
{
    double v;
    if (strcmp(o->orderKey, "_count") == 0) v = (double)e->count;
    else if (o->metricOp && strcmp(o->metricOp, "avg") == 0) {
        // an empty avg is last whichever way, as order_metric_cmp has it
        if (!e->mcnt) return -INFINITY;
        v = e->msum / e->mcnt;
    } else if (o->metricOp && !e->mcnt && strcmp(o->metricOp, "min") == 0) v = INFINITY;
    else if (o->metricOp && !e->mcnt && strcmp(o->metricOp, "max") == 0) v = -INFINITY;
    else v = e->msum;
    return o->desc ? v : -v;
}
// The k-th largest of n values, the array is reordered
LOCAL double kth_largest(double *a, size_t n, size_t k)
{
    size_t lo = 0, hi = n - 1;
    while (lo < hi) {
        double p = a[lo + (hi - lo) / 2];
        size_t i = lo, j = hi;
        while (i <= j) {
            while (a[i] > p) i++;
            while (a[j] < p) j--;
            if (i <= j) {
                double t = a[i];
                a[i] = a[j];
                a[j] = t;
                i++;
                if (j == 0) break;
                j--;
            }
        }
        if (k <= j) hi = j;
        else if (k >= i) lo = i;
        else return a[k];
    }
    return a[k];
}
// Buckets for the entries that can be in the top size, every one tied with the size-th too, so the exact order
// (ties by key) is bucket_cmp_order's as before. Returns the total count of every entry.
LOCAL int64_t ipp_buckets(IppTab *t, GHashTable *h, const Order *o, int64_t size, int64_t minDoc, int special)
{
    int64_t total = 0;
    size_t n = 0;
    double *vals = malloc(sizeof(double) * (t->n ? t->n : 1));
    for (size_t i = 0; i < t->cap; i++) {
        if (!t->e[i].h || t->e[i].count <= 0) continue;
        total += t->e[i].count;
        if (t->e[i].count >= minDoc) vals[n++] = ipp_val(&t->e[i], o);
    }
    double cut = -INFINITY;
    if ((int64_t)n > size) cut = kth_largest(vals, n, size - 1);
    free(vals);
    for (size_t i = 0; i < t->cap; i++) {
        IppEnt *e = &t->e[i];
        if (!e->h || e->count <= 0 || e->count < minDoc || ipp_val(e, o) < cut) continue;
        char text[96];
        ip_format(e->ip, text, sizeof(text));
        size_t l = strlen(text);
        int v6 = memchr(text, ':', l) != NULL;
        snprintf(text + l, sizeof(text) - l, "%c%lld", special == SPECIAL_IP_PORT_U ? '_' : v6 ? '.' : ':', (long long)e->port);
        TVal kv = {.t = 'S', .s = text, .len = strlen(text)};
        Bucket *b = bucket_get(h, tval_key(&kv));
        b->count += e->count;
        b->metric += e->msum;
        b->mcount += e->mcnt;
    }
    return total;
}
// A segment's pair's ip bytes and port
static inline void tput_pair(Seg *s, Col *ci, Col *cp, uint64_t key, const uint8_t **ip, int64_t *port)
{
    TVal pv;
    tval(s, cp, (uint32_t)key, &pv);
    *port = pv.t == 'D' ? (int64_t)pv.d : pv.i;
    *ip = ci->dip + (size_t)(uint32_t)(key >> 32) * 16;
}
// One segment's ip:port pairs, single valued columns only, made in parallel with the other segments'
typedef struct {
    Seg            *s;
    Bits            b;
    const char     *mfield;
    int             valueCount;
    PairMap        *pm;
    GArray        **pa;
    Col           **ci, **cp;
    int            *done, *neg;
    pthread_mutex_t *lock;
    pthread_cond_t  *cond;
    int            *left;
} PairTask;
LOCAL void pair_task(gpointer data, gpointer user)
{
    (void)user;
    PairTask *t = data;
    Seg *s = t->s;
    Col *ci = seg_col(s, "destination.ip"), *cp = seg_col(s, "destination.port");
    Col *mc = t->mfield ? seg_col(s, t->mfield) : NULL;
    if (ci && cp && seg_load_col(s, ci) && seg_load_col(s, cp) && seg_load_dict(s, ci) && seg_load_dict(s, cp) &&
        (!mc || (seg_load_col(s, mc) && seg_load_dict(s, mc)))) {
        if (mc && !t->valueCount && mc->ndict && ((mc->type == T_INT && mc->di[0] < 0) || (mc->type == T_DBL && mc->dd[0] < 0)))
            __atomic_store_n(t->neg, 1, __ATOMIC_RELAXED);
        PairMap pm;
        pm_init(&pm, 1024);
        GArray *pa = g_array_new(FALSE, TRUE, sizeof(PairAgg));
        FOR_BITS(t->b, s->rows, r) {
            uint64_t pc = bp_get(cp->codes, cp->w, r);
            if (!pc) continue;
            uint64_t ic = bp_get(ci->codes, ci->w, r);
            if (!ic) continue;
            int isNew;
            int64_t *v = pm_find(&pm, PAIR_KEY(ic - 1, pc - 1), &isNew);
            if (isNew) {
                *v = pa->len;
                g_array_set_size(pa, pa->len + 1);
            }
            PairAgg *agg = &g_array_index(pa, PairAgg, *v);
            agg->count++;
            if (mc) {
                uint64_t mv = bp_get(mc->codes, mc->w, r);
                if (mv) {
                    agg->msum += t->valueCount ? 1 : mc->type == T_DBL ? mc->dd[mv - 1] : (double)mc->di[mv - 1];
                    agg->mcnt++;
                }
            }
        }
        *t->pm = pm;
        *t->pa = pa;
        *t->ci = ci;
        *t->cp = cp;
        *t->done = 1;
    }
    pthread_mutex_lock(t->lock);
    if (--*t->left == 0) pthread_cond_signal(t->cond);
    pthread_mutex_unlock(t->lock);
}
// A pair's score for the order: its count, or its metric's sum
static inline double tput_score(const PairAgg *a, int metric)
{
    return metric ? a->msum : (double)a->count;
}
// Every segment's pairs into out, the plain way
LOCAL void tput_all(Ctx *ctx, PairMap *pms, GArray **pas, Col **cis, Col **cps, IppTab *out)
{
    for (int si = 0; si < ctx->nsr; si++) {
        PairMap *pm = &pms[si];
        if (!pm->keys) continue;
        for (size_t i = 0; i < pm->cap; i++) {
            if (pm->keys[i] == PAIR_EMPTY) continue;
            PairAgg *agg = &g_array_index(pas[si], PairAgg, pm->vals[i]);
            const uint8_t *ip;
            int64_t port;
            tput_pair(ctx->srs[si].s, cis[si], cps[si], pm->keys[i], &ip, &port);
            IppEnt *e = ipp_find(out, ip, port);
            e->count += agg->count;
            e->msum += agg->msum;
            e->mcnt += agg->mcnt;
        }
    }
}
// The top k ip:port pairs by a score that only adds up (a count, a sum of values that aren't negative) from each
// segment's pairs, without a table of every pair: the three phase threshold algorithm (TPUT). out gets every pair that
// can be in the top k, ties included, with its exact count and metric. Returns the count of every pair.
LOCAL int64_t ipp_tput(Ctx *ctx, PairMap *pms, GArray **pas, Col **cis, Col **cps, int64_t k, int metric, int neg, IppTab *out)
{
    int m = 0;
    int64_t total = 0;
    size_t most = 0;
    for (int si = 0; si < ctx->nsr; si++) {
        if (!pms[si].keys || !pms[si].n) continue;
        m++;
        if (pms[si].n > most) most = pms[si].n;
        for (size_t i = 0; i < pms[si].cap; i++)
            if (pms[si].keys[i] != PAIR_EMPTY) total += g_array_index(pas[si], PairAgg, pms[si].vals[i]).count;
    }
    if (!m) return 0;
    if (neg) {
        tput_all(ctx, pms, pas, cis, cps, out);
        return total;
    }
    if (k < 1) k = 1;
    // each segment's k-th largest score
    double *ck = calloc(ctx->nsr, sizeof(double));
    double *tmp = malloc(sizeof(double) * most);
    for (int si = 0; si < ctx->nsr; si++) {
        PairMap *pm = &pms[si];
        if (!pm->keys || !pm->n) continue;
        size_t n = 0;
        for (size_t i = 0; i < pm->cap; i++)
            if (pm->keys[i] != PAIR_EMPTY) tmp[n++] = tput_score(&g_array_index(pas[si], PairAgg, pm->vals[i]), metric);
        ck[si] = (int64_t)n <= k ? 0 : kth_largest(tmp, n, k - 1);
    }
    free(tmp);
    // phase 1: each segment's top k, the k-th largest of their sums is at most the k-th largest score
    IppTab t1 = {0};
    for (int si = 0; si < ctx->nsr; si++) {
        PairMap *pm = &pms[si];
        if (!pm->keys) continue;
        Seg *sg = ctx->srs[si].s;
        for (size_t i = 0; i < pm->cap; i++) {
            if (pm->keys[i] == PAIR_EMPTY) continue;
            double sc = tput_score(&g_array_index(pas[si], PairAgg, pm->vals[i]), metric);
            if (sc < ck[si]) continue;
            const uint8_t *ip;
            int64_t port;
            tput_pair(sg, cis[si], cps[si], pm->keys[i], &ip, &port);
            ipp_find(&t1, ip, port)->msum += sc;
        }
    }
    double tau1 = 0;
    if ((int64_t)t1.n >= k) {
        double *v = malloc(sizeof(double) * t1.n);
        size_t n = 0;
        for (size_t i = 0; i < t1.cap; i++)
            if (t1.e[i].h) v[n++] = t1.e[i].msum;
        tau1 = kth_largest(v, n, k - 1);
        free(v);
    }
    free(t1.e);
    // phase 2: every score of at least tau1 / m, or in its segment's top k. A pair never sent scores under tau1.
    double tc = tau1 / m;
    IppTab t2 = {0};
    for (int si = 0; si < ctx->nsr; si++) {
        PairMap *pm = &pms[si];
        if (!pm->keys) continue;
        Seg *sg = ctx->srs[si].s;
        double thr = MIN(tc, ck[si]);
        for (size_t i = 0; i < pm->cap; i++) {
            if (pm->keys[i] == PAIR_EMPTY) continue;
            double sc = tput_score(&g_array_index(pas[si], PairAgg, pm->vals[i]), metric);
            if (sc < thr) continue;
            const uint8_t *ip;
            int64_t port;
            tput_pair(sg, cis[si], cps[si], pm->keys[i], &ip, &port);
            IppEnt *e = ipp_find(&t2, ip, port);
            e->msum += sc;
            e->mcnt++;
        }
    }
    free(ck);
    double tau2 = 0;
    if ((int64_t)t2.n >= k) {
        double *v = malloc(sizeof(double) * t2.n);
        size_t n = 0;
        for (size_t i = 0; i < t2.cap; i++)
            if (t2.e[i].h) v[n++] = t2.e[i].msum;
        tau2 = kth_largest(v, n, k - 1);
        free(v);
    }
    // phase 3: the exact count and metric of each pair whose bound reaches tau2, from every segment
    for (size_t i = 0; i < t2.cap; i++) {
        IppEnt *e = &t2.e[i];
        if (!e->h) continue;
        double missing = m - (double)e->mcnt;
        if (e->msum + missing * tc < tau2) continue;
        TVal iv = {.t = 'I'}, pv = {.t = 'N', .i = e->port};
        memcpy(iv.ip, e->ip, 16);
        IppEnt *o = ipp_find(out, e->ip, e->port);
        for (int si = 0; si < ctx->nsr; si++) {
            PairMap *pm = &pms[si];
            if (!pm->keys || !pm->n) continue;
            Seg *sg = ctx->srs[si].s;
            uint32_t ilo, ihi, plo, phi;
            if (!tval_codes(sg, cis[si], &iv, &ilo, &ihi) || !tval_codes(sg, cps[si], &pv, &plo, &phi)) continue;
            for (uint32_t ic = ilo; ic < ihi; ic++)
                for (uint32_t pc = plo; pc < phi; pc++) {
                    int64_t *x = pm_get(pm, PAIR_KEY(ic, pc));
                    if (!x) continue;
                    PairAgg *agg = &g_array_index(pas[si], PairAgg, *x);
                    o->count += agg->count;
                    o->msum += agg->msum;
                    o->mcnt += agg->mcnt;
                }
        }
    }
    free(t2.e);
    return total;
}
// Returns each bucket's sub agg members, or NULL when the subs aren't all simple
LOCAL char **terms_simple_subs(Ctx *ctx, GPtrArray *list, const char *field, int special, const CJ *subs, Bits *parent, GArray **prow)
{
    if (special != SPECIAL_NONE && special != SPECIAL_IP_BOTH) return NULL;
    if (!list->len) return NULL;
    SSubs ss;
    if (!ssubs_parse(ctx, subs, parent, &ss)) return NULL;
    int nm = ss.nm;
    SubAcc *acc = calloc((size_t)list->len * nm, sizeof(SubAcc));
    GHashTable *idx = NULL;
    uint64_t *stamp = NULL;   // bucket -> the segment and row last added, + 1
    for (int si = 0; si < ctx->nsr && ctx_live(ctx); si++) {
        SR *sr = &ctx->srs[si];
        Seg *s = sr->s;
        if (!parent[si]) continue;
        ssubs_cols(s, &ss);
        const char *fields[2] = {field, special == SPECIAL_IP_BOTH ? "destination.ip" : NULL};
        if (special == SPECIAL_IP_BOTH) fields[0] = "source.ip";
        Col *cols[2] = {NULL, NULL};
        int32_t *cb[2] = {NULL, NULL};
        for (int f = 0; f < 2; f++) {
            if (!fields[f]) continue;
            Col *c = seg_col(s, fields[f]);
            if (!c || c->type == T_RAW || !seg_load_col(s, c) || !seg_load_dict(s, c)) continue;
            cols[f] = c;
            cb[f] = malloc(sizeof(int32_t) * (c->ndict + 1));
            memset(cb[f], 0xff, sizeof(int32_t) * (c->ndict + 1));
            if (list->len <= c->ndict) {
                for (guint i = 0; i < list->len; i++) {
                    TVal v;
                    key_tval(((Bucket *)g_ptr_array_index(list, i))->key, &v);
                    uint32_t lo, hi;
                    if (!tval_codes(s, c, &v, &lo, &hi)) continue;
                    for (uint32_t code = lo; code < hi; code++) cb[f][code] = i;
                }
            } else {
                if (!idx) {
                    idx = g_hash_table_new(ark_bytes_hash, g_bytes_equal);
                    for (guint i = 0; i < list->len; i++)
                        g_hash_table_insert(idx, ((Bucket *)g_ptr_array_index(list, i))->key, GINT_TO_POINTER(i + 1));
                }
                for (uint32_t code = 0; code < c->ndict; code++) {
                    TVal v;
                    tval(s, c, code, &v);
                    GBytes *k = tval_key(&v);
                    int i = GPOINTER_TO_INT(g_hash_table_lookup(idx, k));
                    g_bytes_unref(k);
                    if (i) cb[f][code] = i - 1;
                }
            }
        }
        if (cols[0] || cols[1]) {
            if (!stamp) stamp = calloc(list->len ? list->len : 1, sizeof(uint64_t));
            const GArray *ra = prow ? prow[si] : NULL;
            FOR_PROWS(parent[si], s->rows, ra, r) {
                // a row is in a bucket once, however many of its values map to it
                uint64_t mark = ((uint64_t)si << 32 | r) + 1;
                for (int f = 0; f < 2; f++) {
                    if (!cols[f]) continue;
                    int ia, pr;
                    uint32_t n = col_row(cols[f], r, ctx->codes, MAX_ROW_VALUES, &ia, &pr);
                    for (uint32_t k = 0; k < n; k++) {
                        int32_t i = cb[f][ctx->codes[k]];
                        if (i < 0 || stamp[i] == mark) continue;
                        stamp[i] = mark;
                        ssubs_add(&ss, &acc[(size_t)i * nm], r);
                    }
                }
            }
        }
        free(cb[0]);
        free(cb[1]);
    }
    if (idx) g_hash_table_destroy(idx);
    free(stamp);
    char **outs = calloc(list->len, sizeof(char *));
    for (guint i = 0; i < list->len; i++) {
        CBuf o = {0};
        ssubs_json(&ss, &acc[(size_t)i * nm], &o);
        cb_need(&o, 0);
        o.p[o.len] = 0;
        outs[i] = o.p;
    }
    free(acc);
    return outs;
}
/******************************************************************************/
// Global ordinals, like OpenSearch/Elasticsearch's: one number for each distinct value of a field across a search's
// segments, in value order, and each segment's code to it. Made by merging the segments' sorted dictionaries the first
// time a search needs them, kept while the same segments are searched, so a terms aggregation counts into arrays
// instead of a hash of every value.
/******************************************************************************/
typedef struct {
    char      *key;
    int        nseg;
    uint32_t **ord;         // each segment's code to its global ordinal, NULL when it hasn't the field
    uint32_t   G;
    uint32_t  *repSeg;      // a segment and code with each value, for its key
    uint32_t  *repCode;
    size_t     bytes;
    int        refs;
    GList     *link;
} GOrd;
static pthread_mutex_t gordLock = PTHREAD_MUTEX_INITIALIZER;
static GHashTable     *gordTable;
static CacheCounts     gordCounts;
static GQueue          gordLru = G_QUEUE_INIT;    // newest first
static size_t          gordBytes;
static size_t          gordMax = 256 * 1024 * 1024;

LOCAL void gord_free(GOrd *g)
{
    for (int i = 0; i < g->nseg; i++) free(g->ord[i]);
    free(g->ord);
    free(g->repSeg);
    free(g->repCode);
    free(g->key);
    free(g);
}
LOCAL void gord_unref(GOrd *g)
{
    pthread_mutex_lock(&gordLock);
    int last = --g->refs == 0;
    pthread_mutex_unlock(&gordLock);
    if (last) gord_free(g);
}
// A segment's place in its dictionary while they're merged. hi and lo are the value's first 16 bytes as numbers that sort
// like it, all of an ip or a number: most compares need nothing else
typedef struct {
    uint64_t    hi, lo;
    const char *s;          // a keyword, for when those are the same
    uint32_t    len;
    int         si;
    uint32_t    code, end;
} GCur;
LOCAL uint64_t be64(const uint8_t *p)
{
    uint64_t v;
    memcpy(&v, p, 8);
    return GUINT64_FROM_BE(v);
}
LOCAL void gcur_set(GCur *g, Seg *s, Col *c)
{
    TVal v;
    tval(s, c, g->code, &v);
    g->lo = 0;
    g->s = NULL;
    g->len = 0;
    switch (v.t) {
    case 'S': {
        uint8_t b[16] = {0};
        memcpy(b, v.s, v.len < 16 ? v.len : 16);
        g->hi = be64(b);
        g->lo = be64(b + 8);
        g->s = v.s;
        g->len = v.len;
        break;
    }
    case 'I':
        g->hi = be64(v.ip);
        g->lo = be64(v.ip + 8);
        break;
    case 'D': {
        // -0 is 0, and the bits of the negative ones are in reverse
        const double d = v.d == 0 ? 0 : v.d;
        uint64_t x;
        memcpy(&x, &d, 8);
        g->hi = x >> 63 ? ~x : x | (1ULL << 63);
        break;
    }
    default:
        g->hi = (uint64_t)v.i ^ (1ULL << 63);
    }
}
static inline int gcur_cmp(const GCur *a, const GCur *b)
{
    if (a->hi != b->hi) return a->hi < b->hi ? -1 : 1;
    if (a->lo != b->lo) return a->lo < b->lo ? -1 : 1;
    if (!a->s) return 0;
    const uint32_t n = a->len < b->len ? a->len : b->len;
    const int c = n ? memcmp(a->s, b->s, n) : 0;
    return c ? c : a->len < b->len ? -1 : a->len > b->len;
}
LOCAL int gcur_qcmp(const void *a, const void *b)
{
    return gcur_cmp(a, b);
}
LOCAL void gcur_sift(GCur *h, int n, int i)
{
    if (i >= n) return;
    const GCur t = h[i];
    for (;;) {
        int c = 2 * i + 1;
        if (c >= n) break;
        if (c + 1 < n && gcur_cmp(&h[c + 1], &h[c]) < 0) c++;
        if (gcur_cmp(&t, &h[c]) <= 0) break;
        h[i] = h[c];
        i = c;
    }
    h[i] = t;
}
// The merge, by ranges of values that several threads take
typedef struct {
    Ctx      *ctx;
    Col     **cols;         // each segment's, NULL when it hasn't the field
    GOrd     *g;
    uint32_t  nshard;
    uint32_t *from;         // each shard's first code in each segment, and the end
    size_t   *at;           // where each shard's values go in g's while they're made
    uint32_t *n, *base;     // each shard's distinct values, and how many the ones before have
    int       bad;
} GordWork;
LOCAL void gord_dict(void *arg, int si)
{
    GordWork *w = arg;
    if (w->cols[si] && !seg_load_dict(w->ctx->srs[si].s, w->cols[si])) __atomic_store_n(&w->bad, 1, __ATOMIC_RELAXED);
}
LOCAL void gord_merge(void *arg, int shard)
{
    GordWork *w = arg;
    GOrd *g = w->g;
    const int nseg = g->nseg;
    const uint32_t *from = w->from + (size_t)shard * nseg, *to = from + nseg;
    uint32_t *repSeg = g->repSeg + w->at[shard], *repCode = g->repCode + w->at[shard], G = 0;
    GCur *heap = malloc(sizeof(GCur) * (nseg ? nseg : 1)), last = {0};
    int n = 0;
    for (int si = 0; si < nseg; si++) {
        if (!w->cols[si] || from[si] >= to[si]) continue;
        heap[n] = (GCur){.si = si, .code = from[si], .end = to[si]};
        gcur_set(&heap[n], w->ctx->srs[si].s, w->cols[si]);
        n++;
    }
    for (int i = n / 2 - 1; i >= 0; i--) gcur_sift(heap, n, i);
    while (n > 0) {
        GCur *c = &heap[0];
        if (!G || gcur_cmp(c, &last) != 0) {
            repSeg[G] = c->si;
            repCode[G] = c->code;
            G++;
            last = *c;
        }
        g->ord[c->si][c->code] = G - 1;
        if (++c->code < c->end) gcur_set(c, w->ctx->srs[c->si].s, w->cols[c->si]);
        else heap[0] = heap[--n];
        gcur_sift(heap, n, 0);
    }
    free(heap);
    w->n[shard] = G;
}
// The shards before have values too
LOCAL void gord_shift(void *arg, int shard)
{
    GordWork *w = arg;
    const int nseg = w->g->nseg;
    const uint32_t *from = w->from + (size_t)shard * nseg, *to = from + nseg, base = w->base[shard];
    for (int si = 0; base && si < nseg; si++)
        for (uint32_t code = from[si]; w->cols[si] && code < to[si]; code++) w->g->ord[si][code] += base;
}
#define GORD_SAMPLES 32     // values looked at for each shard, to have them near the same size
// Where each shard starts in each segment's dictionary
LOCAL void gord_split(GordWork *w, size_t cap)
{
    const int nseg = w->g->nseg;
    const size_t want = (size_t)w->nshard * GORD_SAMPLES, step = cap / want ? cap / want : 1;
    GCur *smp = malloc(sizeof(GCur) * (cap / step + 1));
    size_t ns = 0, skip = step / 2;
    // every step'th value of all the dictionaries, one after another
    for (int si = 0; w->nshard > 1 && si < nseg; si++) {
        if (!w->cols[si]) continue;
        for (; skip < w->cols[si]->ndict; skip += step) {
            smp[ns] = (GCur){.si = si, .code = (uint32_t)skip};
            gcur_set(&smp[ns++], w->ctx->srs[si].s, w->cols[si]);
        }
        skip -= w->cols[si]->ndict;
    }
    if (ns) qsort(smp, ns, sizeof(GCur), gcur_qcmp);
    for (int si = 0; si < nseg; si++) w->from[(size_t)w->nshard * nseg + si] = w->cols[si] ? w->cols[si]->ndict : 0;
    for (uint32_t sh = 1; sh < w->nshard; sh++) {
        const GCur *g = &smp[ns * sh / w->nshard];
        TVal v;
        tval(w->ctx->srs[g->si].s, w->cols[g->si], g->code, &v);
        for (int si = 0; si < nseg; si++) {
            Col *c = w->cols[si];
            if (!c) continue;
            uint32_t lo = v.t == 'S' ? col_kw_lower(w->ctx->srs[si].s, c, v.s, v.len) : v.t == 'I' ? col_ip_lower(c, v.ip) :
                          v.t == 'D' ? col_dbl_lower(c, v.d) : col_int_lower(c, v.i);
            // in order even when a dictionary can't be read
            const uint32_t before = w->from[(size_t)(sh - 1) * nseg + si];
            if (lo > c->ndict) lo = c->ndict;
            w->from[(size_t)sh * nseg + si] = lo < before ? before : lo;
        }
    }
    free(smp);
}
// The search's global ordinals for field, NULL when its segments' columns aren't all one type it can merge
LOCAL GOrd *gord_get(Ctx *ctx, const char *field)
{
    // every part length prefixed, so no field or name can spell another key, and each segment by its full path and
    // its column's dictionary size, so a same-named segment of another index isn't the same entry
    CBuf kb = {0};
    cb_printf(&kb, "%zu:", strlen(field));
    cb_puts(&kb, field);
    for (int si = 0; si < ctx->nsr; si++) {
        Seg *ks = ctx->srs[si].s;
        Col *kc = seg_col(ks, field);
        cb_printf(&kb, "|%zu:", strlen(ks->path));
        cb_puts(&kb, ks->path);
        cb_printf(&kb, "#%u", kc ? kc->ndict : 0);
    }
    cb_putc(&kb, 0);
    pthread_mutex_lock(&gordLock);
    if (!gordTable) gordTable = g_hash_table_new(ark_str_hash, g_str_equal);
    GOrd *g = g_hash_table_lookup(gordTable, kb.p);
    // the key names every segment, so a hit has as many; checked anyway, ord[] is indexed by the search's segments
    if (g && g->nseg != ctx->nsr) {
        pthread_mutex_unlock(&gordLock);
        free(kb.p);
        return NULL;
    }
    if (g) {
        g->refs++;
        g_queue_unlink(&gordLru, g->link);
        g_queue_push_head_link(&gordLru, g->link);
        gordCounts.hits++;
        pthread_mutex_unlock(&gordLock);
        free(kb.p);
        return g;
    }
    gordCounts.misses++;
    pthread_mutex_unlock(&gordLock);

    int type = 0;
    Col **cols = calloc(ctx->nsr ? ctx->nsr : 1, sizeof(Col *));
    for (int si = 0; si < ctx->nsr; si++) {
        Seg *sg = ctx->srs[si].s;
        Col *c = seg_col(sg, field);
        if (!c || !c->ndict) continue;
        if (c->type == T_RAW || (type && c->type != type)) {
            free(cols);
            free(kb.p);
            return NULL;
        }
        type = c->type;
        cols[si] = c;
    }
    GordWork w = {.ctx = ctx, .cols = cols};
    par_run(gord_dict, &w, ctx->nsr);
    if (w.bad) {
        free(cols);
        free(kb.p);
        return NULL;
    }
    g = calloc(1, sizeof(GOrd));
    g->key = kb.p;
    g->nseg = ctx->nsr;
    g->ord = calloc(ctx->nsr ? ctx->nsr : 1, sizeof(uint32_t *));
    size_t cap = 0;
    for (int si = 0; si < ctx->nsr; si++) {
        if (!cols[si]) continue;
        g->ord[si] = malloc(sizeof(uint32_t) * cols[si]->ndict);
        cap += cols[si]->ndict;
    }
    g->repSeg = malloc(sizeof(uint32_t) * (cap ? cap : 1));
    g->repCode = malloc(sizeof(uint32_t) * (cap ? cap : 1));
    w.g = g;
    // more shards than threads, they aren't all the same work
    w.nshard = cap < 65536 || loadThreads < 2 ? 1 : 4 * loadThreads;
    w.from = calloc((size_t)(w.nshard + 1) * (ctx->nsr ? ctx->nsr : 1), sizeof(uint32_t));
    w.at = calloc(w.nshard + 1, sizeof(size_t));
    w.n = calloc(w.nshard, sizeof(uint32_t));
    w.base = calloc(w.nshard, sizeof(uint32_t));
    gord_split(&w, cap);
    for (uint32_t sh = 0; sh < w.nshard; sh++) {
        w.at[sh + 1] = w.at[sh];
        for (int si = 0; si < ctx->nsr; si++)
            w.at[sh + 1] += w.from[(size_t)(sh + 1) * ctx->nsr + si] - w.from[(size_t)sh * ctx->nsr + si];
    }
    par_run(gord_merge, &w, w.nshard);
    for (uint32_t sh = 0; sh < w.nshard; sh++) {
        w.base[sh] = g->G;
        memmove(g->repSeg + g->G, g->repSeg + w.at[sh], sizeof(uint32_t) * w.n[sh]);
        memmove(g->repCode + g->G, g->repCode + w.at[sh], sizeof(uint32_t) * w.n[sh]);
        g->G += w.n[sh];
    }
    par_run(gord_shift, &w, w.nshard);
    free(w.from);
    free(w.at);
    free(w.n);
    free(w.base);
    free(cols);
    g->repSeg = realloc(g->repSeg, sizeof(uint32_t) * (g->G ? g->G : 1));
    g->repCode = realloc(g->repCode, sizeof(uint32_t) * (g->G ? g->G : 1));
    g->bytes = sizeof(uint32_t) * (cap + 2 * (size_t)g->G);
    g->refs = 2;    // the cache's and the caller's

    pthread_mutex_lock(&gordLock);
    GOrd *old = g_hash_table_lookup(gordTable, g->key);
    if (old || g->bytes > gordMax) {
        // another search made it meanwhile, or it's too big to keep
        pthread_mutex_unlock(&gordLock);
        g->refs = 1;
        return g;
    }
    g_hash_table_insert(gordTable, g->key, g);
    g_queue_push_head(&gordLru, g);
    g->link = gordLru.head;
    gordBytes += g->bytes;
    GSList *drop = NULL;
    while (gordBytes > gordMax && gordLru.tail && gordLru.tail->data != g) {
        GOrd *e = g_queue_pop_tail(&gordLru);
        gordCounts.evictions++;
        g_hash_table_remove(gordTable, e->key);
        gordBytes -= e->bytes;
        if (--e->refs == 0) drop = g_slist_prepend(drop, e);
    }
    pthread_mutex_unlock(&gordLock);
    for (GSList *l = drop; l; l = l->next) gord_free(l->data);
    g_slist_free(drop);
    return g;
}
void arkstore_gord_cache(size_t maxBytes)
{
    pthread_mutex_lock(&gordLock);
    gordMax = maxBytes;
    GSList *drop = NULL;
    while (gordBytes > gordMax && gordLru.tail) {
        GOrd *e = g_queue_pop_tail(&gordLru);
        g_hash_table_remove(gordTable, e->key);
        gordBytes -= e->bytes;
        if (--e->refs == 0) drop = g_slist_prepend(drop, e);
    }
    pthread_mutex_unlock(&gordLock);
    for (GSList *l = drop; l; l = l->next) gord_free(l->data);
    g_slist_free(drop);
}
/******************************************************************************/
typedef struct {
    int64_t  count;
    double   metric;
    uint64_t mcount;
} GAgg;
LOCAL int gagg_cmp(const GAgg *A, uint32_t a, const GAgg *B, uint32_t b, const Order *o)
{
    int c;
    if (strcmp(o->orderKey, "_count") == 0) c = A->count < B->count ? -1 : A->count > B->count;
    else if (strcmp(o->orderKey, "_key") == 0 || strcmp(o->orderKey, "_term") == 0) c = a < b ? -1 : a > b;
    else {
        c = order_metric_cmp(A->metric, A->mcount, B->metric, B->mcount, o);
        if (o->desc) c = -c;
    }
    if (o->desc) c = -c;
    if (c) return c;
    for (int i = 0; i < o->nextra; i++) {
        c = o->extra[i].key ? (a < b ? -1 : a > b) : (A->count < B->count ? -1 : A->count > B->count);
        if (o->extra[i].desc) c = -c;
        if (c) return c;
    }
    // ties by key ascending, the ordinals are in key order
    return a < b ? -1 : a > b;
}
typedef struct {
    const GAgg *agg;
    const Order *o;
} GTop;
LOCAL void gtop_sift(uint32_t *h, guint n, guint i, const GTop *t)
{
    // a max heap by the order, its root the worst of the best k
    for (;;) {
        guint l = 2 * i + 1, r = l + 1, w = i;
        if (l < n && gagg_cmp(&t->agg[h[l]], h[l], &t->agg[h[w]], h[w], t->o) > 0) w = l;
        if (r < n && gagg_cmp(&t->agg[h[r]], h[r], &t->agg[h[w]], h[w], t->o) > 0) w = r;
        if (w == i) return;
        uint32_t x = h[i];
        h[i] = h[w];
        h[w] = x;
        i = w;
    }
}
// A terms' buckets ordered by how many distinct values another field has in each, by several threads. Each takes a segment
// at a time and lists its distinct (bucket, value) pairs by shard, then each takes a shard and adds the pairs it hasn't
// seen. A few segments go at once, so the lists stay small and a big search's columns are let go as it goes.
typedef struct {
    Ctx        *ctx;
    GOrd       *g, *mg;
    const char *field, *mfield;
    Bits       *parent;
    GAgg       *agg;
    int         first, nseg; // the segments listed now
    uint32_t    nshard;
    GArray    **pairs;      // each segment's of each shard
    PairMap    *seen;       // each shard's pairs
    PairMap    *count;      // and how many it has of each bucket
} CardWork;
// The segment's pairs of codes it hasn't seen, to their shards' lists
LOCAL void card_pairs(CardWork *w, int i, PairMap *pm, const uint64_t *codes, int n)
{
    const uint32_t *ord = w->g->ord[w->first + i], *mord = w->mg->ord[w->first + i];
    for (int k = 0; k < n; k++) {
        int isNew;
        pm_find(pm, codes[k], &isNew);
        if (!isNew) continue;
        uint64_t pair = (uint64_t)ord[codes[k] >> 32] * w->mg->G + mord[(uint32_t)codes[k]];
        uint32_t shard = ((pair * 0x9E3779B97F4A7C15ULL) >> 32) * w->nshard >> 32;
        GArray **l = &w->pairs[i * w->nshard + shard];
        if (!*l) *l = g_array_new(FALSE, FALSE, sizeof(uint64_t));
        g_array_append_val(*l, pair);
    }
}
LOCAL void card_list(void *arg, int i)
{
    CardWork *w = arg;
    int si = w->first + i;
    Seg *sg = w->ctx->srs[si].s;
    const uint32_t *ord = w->g->ord[si], *mord = w->mg->ord[si];
    if (!w->parent[si] || !ord) return;
    Col *c = seg_col(sg, w->field), *mc = mord ? seg_col(sg, w->mfield) : NULL;
    if (!c || !seg_load_col(sg, c)) return;
    if (mc && !seg_load_col(sg, mc)) mc = NULL;
    uint32_t *codes = malloc(sizeof(uint32_t) * MAX_ROW_VALUES), *mcodes = malloc(sizeof(uint32_t) * MAX_ROW_VALUES);
    uint32_t *counts = calloc(c->ndict ? c->ndict : 1, sizeof(uint32_t));
    PairMap pm;
    pm_init(&pm, 4096);
    uint64_t ask[PM_BATCH];
    int nask = 0;
    FOR_BITS(w->parent[si], sg->rows, r) {
        int ia, pr;
        uint32_t n = col_row(c, r, codes, MAX_ROW_VALUES, &ia, &pr), nm = 0;
        if (!n) continue;
        if (mc) nm = col_row(mc, r, mcodes, MAX_ROW_VALUES, &ia, &pr);
        for (uint32_t k = 0; k < n; k++) {
            int dup = 0;
            for (uint32_t j = 0; j < k && !dup; j++) dup = codes[j] == codes[k];
            if (dup) continue;
            counts[codes[k]]++;
            for (uint32_t j = 0; j < nm; j++) {
                ask[nask] = ((uint64_t)codes[k] << 32) | mcodes[j];
                pm_prefetch(&pm, ask[nask]);
                if (++nask < PM_BATCH) continue;
                card_pairs(w, i, &pm, ask, nask);
                nask = 0;
            }
        }
    }
    card_pairs(w, i, &pm, ask, nask);
    for (uint32_t k = 0; k < c->ndict; k++)
        if (counts[k]) __atomic_add_fetch(&w->agg[ord[k]].count, counts[k], __ATOMIC_RELAXED);
    pm_free(&pm);
    free(counts);
    free(codes);
    free(mcodes);
}
LOCAL void card_count(void *arg, int shard)
{
    CardWork *w = arg;
    for (int i = 0; i < w->nseg; i++) {
        GArray *l = w->pairs[i * w->nshard + shard];
        if (!l) continue;
        for (guint k = 0; k < l->len; k++) {
            uint64_t pair = g_array_index(l, uint64_t, k);
            if (k + 16 < l->len) pm_prefetch(&w->seen[shard], g_array_index(l, uint64_t, k + 16));
            int isNew;
            pm_find(&w->seen[shard], pair, &isNew);
            if (!isNew) continue;
            int64_t *n = pm_find(&w->count[shard], pair / w->mg->G, &isNew);
            *n = isNew ? 1 : *n + 1;
        }
        g_array_free(l, TRUE);
        w->pairs[i * w->nshard + shard] = NULL;
    }
}
// 1 when it counted agg, 0 for the caller to
LOCAL int card_parallel(Ctx *ctx, GOrd *g, const char *field, const char *mfield, Bits *parent, GAgg *agg)
{
    uint64_t rows = 0;
    for (int si = 0; si < ctx->nsr; si++)
        if (parent[si]) rows += ctx->srs[si].s->rows;
    if (rows < 1000000 || loadThreads < 2) return 0;
    GOrd *mg = gord_get(ctx, mfield);
    if (!mg) return 0;
    CardWork w = {.ctx = ctx, .g = g, .mg = mg, .field = field, .mfield = mfield, .parent = parent, .agg = agg, .nshard = loadThreads};
    w.pairs = calloc((size_t)loadThreads * w.nshard, sizeof(GArray *));
    w.seen = calloc(w.nshard, sizeof(PairMap));
    w.count = calloc(w.nshard, sizeof(PairMap));
    for (uint32_t s = 0; s < w.nshard; s++) {
        pm_init(&w.seen[s], 4096);
        pm_init(&w.count[s], 64);
    }
    for (; w.first < ctx->nsr && ctx_live(ctx); w.first += w.nseg) {
        w.nseg = ctx->nsr - w.first < (int)w.nshard ? ctx->nsr - w.first : (int)w.nshard;
        par_run(card_list, &w, w.nseg);
        par_run(card_count, &w, w.nshard);
        for (int i = 0; i < w.nseg; i++) seg_done(ctx, &ctx->srs[w.first + i]);
    }
    for (uint32_t s = 0; s < w.nshard; s++) {
        for (size_t i = 0; i < w.count[s].cap; i++)
            if (w.count[s].keys[i] != PAIR_EMPTY) agg[w.count[s].keys[i]].metric += w.count[s].vals[i];
        pm_free(&w.seen[s]);
        pm_free(&w.count[s]);
    }
    free(w.pairs);
    free(w.seen);
    free(w.count);
    gord_unref(mg);
    return 1;
}
// Terms by count, key or a metric of one field, counted by global ordinal. NULL when it can't, the caller does it the
// general way.
/******************************************************************************/
// terms > terms > simple metrics, the connections graph's and the hierarchy's shape, in one pass over each segment: a
// row's outer bucket by its code, then its inner value's ordinal in that bucket's own small table. The metrics are of
// the few inner values that end up in a bucket's top only, from a second pass. The general way gathers every top bucket's
// rows (4 bytes a row, nearly all of a year's) and then has each bucket read every segment again, the segments' columns
// all held at once. Each segment here is let go when its pass is done. Exact, like the general way: every inner value of
// each bucket is counted before its top is taken. NULL for the general way.
typedef struct {
    PairMap   m;          // inner ordinal + 1 to its entry
    uint32_t *gi;
    int64_t  *cnt;
    uint32_t  n, cap;
} NTab;
// A bucket's top inner values, the best first
typedef struct {
    PairMap   m;          // inner ordinal + 1 to its place in the top
    uint32_t *gi;
    int64_t  *cnt;
    uint32_t  n;
    int64_t   total;      // every inner value's count
    size_t    at;         // of its first one's metrics
} NTop;
LOCAL uint32_t ntab_get(NTab *t, uint32_t gi)
{
    int isNew;
    // made on first use, a thread sees few of the top buckets
    if (!t->m.keys) pm_init(&t->m, 16);
    int64_t *v = pm_find(&t->m, (uint64_t)gi + 1, &isNew);
    if (isNew) {
        if (t->n == t->cap) {
            t->cap = t->cap ? t->cap * 2 : 64;
            t->gi = realloc(t->gi, sizeof(uint32_t) * t->cap);
            t->cnt = realloc(t->cnt, sizeof(int64_t) * t->cap);
        }
        t->gi[t->n] = gi;
        t->cnt[t->n] = 0;
        *v = t->n++;
    }
    return (uint32_t)*v;
}
typedef struct {
    Ctx        *ctx;
    GPtrArray  *list;       // the outer buckets
    const char *field, *ifield;
    Bits       *parent;
    GOrd       *ig;
    const CJ   *ia;
    SSubs       ss;
    int64_t     isize, iminDoc;
    int         nk;         // threads
    int         next;       // segment
    NTab      **tabs;       // the first pass, each thread's for each outer bucket
    NTop       *top;
    uint64_t   *inTop;      // the second, a bit for each inner value in any bucket's top
    SubAcc    **acc;        // each thread's metrics of all the tops
    char      **outs;
} NestWork;
// A thread's passes over the segments it takes: the first when there are no tops yet
LOCAL void nest_scan(void *arg, int k)
{
    NestWork *w = arg;
    Ctx *ctx = w->ctx;
    GPtrArray *list = w->list;
    const GOrd *ig = w->ig;
    SSubs ss = w->ss;
    const int nm = ss.nm;
    NTab *tabs = w->inTop ? NULL : w->tabs[k];
    GHashTable *idx = NULL;
    int si;
    // the cancel flag read directly, ctx_live would set the shared context's error from several threads
    while ((si = __atomic_fetch_add(&w->next, 1, __ATOMIC_RELAXED)) < ctx->nsr && !(ctx->cancel && __atomic_load_n(ctx->cancel, __ATOMIC_RELAXED))) {
        SR *sr = &ctx->srs[si];
        Seg *s = sr->s;
        if (!w->parent[si] || !ig->ord[si]) continue;
        Col *oc = seg_col(s, w->field), *ic = seg_col(s, w->ifield);
        if (!oc || !ic || !seg_load_col(s, oc) || !seg_load_dict(s, oc) || !seg_load_col(s, ic)) continue;
        if (!tabs) ssubs_cols(s, &ss);
        // each outer code's bucket, -1 for none in the top
        int32_t *ob = malloc(sizeof(int32_t) * (oc->ndict + 1));
        memset(ob, 0xff, sizeof(int32_t) * (oc->ndict + 1));
        if (list->len <= oc->ndict) {
            for (guint i = 0; i < list->len; i++) {
                TVal v;
                key_tval(((Bucket *)g_ptr_array_index(list, i))->key, &v);
                uint32_t lo, hi;
                if (!tval_codes(s, oc, &v, &lo, &hi)) continue;
                for (uint32_t code = lo; code < hi; code++) ob[code] = i;
            }
        } else {
            if (!idx) {
                idx = g_hash_table_new(ark_bytes_hash, g_bytes_equal);
                for (guint i = 0; i < list->len; i++)
                    g_hash_table_insert(idx, ((Bucket *)g_ptr_array_index(list, i))->key, GINT_TO_POINTER(i + 1));
            }
            for (uint32_t code = 0; code < oc->ndict; code++) {
                TVal v;
                tval(s, oc, code, &v);
                GBytes *kb = tval_key(&v);
                int i = GPOINTER_TO_INT(g_hash_table_lookup(idx, kb));
                g_bytes_unref(kb);
                if (i) ob[code] = i - 1;
            }
        }
        const uint32_t *ord = ig->ord[si];
        uint32_t gis[PM_BATCH];
        int32_t bs[PM_BATCH];
        int n = 0;
        FOR_BITS(w->parent[si], s->rows, r) {
            const uint64_t ocode = bp_get(oc->codes, oc->w, r);
            if (!ocode || ob[ocode - 1] < 0) continue;
            const uint64_t icode = bp_get(ic->codes, ic->w, r);
            if (!icode) continue;
            const uint32_t gi = ord[icode - 1];
            const int32_t b = ob[ocode - 1];
            if (!tabs) {
                if (!(w->inTop[gi >> 6] & (1ULL << (gi & 63)))) continue;
                NTop *t = &w->top[b];
                const int64_t *at = t->n ? pm_get(&t->m, (uint64_t)gi + 1) : NULL;
                if (at) ssubs_add(&ss, &w->acc[k][(t->at + *at) * nm], r);
                continue;
            }
            gis[n] = gi;
            bs[n++] = b;
            if (tabs[b].m.keys) pm_prefetch(&tabs[b].m, (uint64_t)gi + 1);
            if (n < PM_BATCH) continue;
            for (int i = 0; i < n; i++) {
                NTab *t = &tabs[bs[i]];
                const uint32_t y = ntab_get(t, gis[i]);
                t->cnt[y]++;
            }
            n = 0;
        }
        for (int i = 0; i < n; i++) {
            NTab *t = &tabs[bs[i]];
            const uint32_t y = ntab_get(t, gis[i]);
            t->cnt[y]++;
        }
        free(ob);
        // only this thread reads the segment, done with it now
        if ((ctx->big || arkstore_col_bytes() > arkstore_col_budget()) && arkstore_col_budget()) arkstore_release_seg(sr->ix, s);
    }
    if (idx) g_hash_table_destroy(idx);
}
// 1 when inner value a is after b in the top: ties are by key ascending, the ordinals are in key order
static inline int nest_after(const NTab *t, uint32_t a, uint32_t b)
{
    return t->cnt[a] != t->cnt[b] ? t->cnt[a] < t->cnt[b] : t->gi[a] > t->gi[b];
}
LOCAL void nest_sift(const NTab *t, uint32_t *h, uint32_t n)
{
    // the last of the top is the root
    for (uint32_t i = 0, c; (c = 2 * i + 1) < n; i = c) {
        if (c + 1 < n && nest_after(t, h[c + 1], h[c])) c++;
        if (!nest_after(t, h[c], h[i])) return;
        const uint32_t x = h[i];
        h[i] = h[c];
        h[c] = x;
    }
}
// A bucket's tables from each thread added up, and its top
LOCAL void nest_top(void *arg, int i)
{
    NestWork *w = arg;
    NTop *top = &w->top[i];
    // into the biggest
    int most = 0;
    for (int k = 1; k < w->nk; k++)
        if (w->tabs[k][i].n > w->tabs[most][i].n) most = k;
    NTab *t = &w->tabs[most][i];
    for (int k = 0; k < w->nk; k++) {
        NTab *from = &w->tabs[k][i];
        if (k == most) continue;
        for (uint32_t x = 0; x < from->n; x++) {
            if (x + 16 < from->n) pm_prefetch(&t->m, (uint64_t)from->gi[x + 16] + 1);
            const uint32_t y = ntab_get(t, from->gi[x]);
            t->cnt[y] += from->cnt[x];
        }
        pm_free(&from->m);
        free(from->gi);
        free(from->cnt);
    }
    pm_free(&t->m);
    const uint32_t size = w->isize < t->n ? (uint32_t)w->isize : t->n;
    uint32_t *h = malloc(sizeof(uint32_t) * (size + 1)), n = 0;
    for (uint32_t x = 0; x < t->n; x++) {
        top->total += t->cnt[x];
        if (t->cnt[x] < w->iminDoc) continue;
        if (n < size) {
            uint32_t at = n++;
            for (; at && nest_after(t, x, h[(at - 1) / 2]); at = (at - 1) / 2) h[at] = h[(at - 1) / 2];
            h[at] = x;
        } else if (n && nest_after(t, h[0], x)) {
            h[0] = x;
            nest_sift(t, h, n);
        }
    }
    top->n = n;
    top->gi = malloc(sizeof(uint32_t) * (n + 1));
    top->cnt = malloc(sizeof(int64_t) * (n + 1));
    pm_init(&top->m, 16);
    while (n) {
        const uint32_t x = h[0];
        h[0] = h[--n];
        nest_sift(t, h, n);
        int isNew;
        top->gi[n] = t->gi[x];
        top->cnt[n] = t->cnt[x];
        *pm_find(&top->m, (uint64_t)t->gi[x] + 1, &isNew) = n;
    }
    free(h);
    free(t->gi);
    free(t->cnt);
}
// A bucket's inner terms as run_aggs writes them, without its braces
LOCAL void nest_out(void *arg, int i)
{
    NestWork *w = arg;
    const GOrd *ig = w->ig;
    const NTop *t = &w->top[i];
    const int nm = w->ss.nm;
    int64_t inTop = 0;
    CBuf o = {0}, bk = {0};
    cb_str(&o, w->ia->key, w->ia->keyLen);
    cb_putc(&o, ':');
    for (uint32_t x = 0; x < t->n; x++) {
        const uint32_t gi = t->gi[x];
        Seg *rs = w->ctx->srs[ig->repSeg[gi]].s;
        Col *rc = seg_col(rs, w->ifield);
        if (!rc || !seg_load_dict(rs, rc)) continue;
        TVal kv;
        tval(rs, rc, ig->repCode[gi], &kv);
        if (bk.len) cb_putc(&bk, ',');
        cb_puts(&bk, "{\"key\":");
        tval_json(&kv, &bk);
        if (kv.t == 'B') cb_printf(&bk, ",\"key_as_string\":\"%s\"", kv.i ? "true" : "false");
        cb_printf(&bk, ",\"doc_count\":%lld", (long long)t->cnt[x]);
        if (nm) {
            SubAcc sum[SSUBS_MAX] = {{0}};
            for (int k = 0; k < w->nk; k++) {
                const SubAcc *from = &w->acc[k][(t->at + x) * nm];
                for (int m = 0; m < nm; m++) {
                    const SubAcc *b = &from[m];
                    SubAcc *a = &sum[m];
                    if (!b->cnt) continue;
                    if (!a->cnt || b->min < a->min) a->min = b->min;
                    if (!a->cnt || b->max > a->max) a->max = b->max;
                    a->sum += b->sum;
                    a->cnt += b->cnt;
                }
            }
            cb_putc(&bk, ',');
            ssubs_json(&w->ss, sum, &bk);
        }
        cb_putc(&bk, '}');
        inTop += t->cnt[x];
    }
    cb_printf(&o, "{\"doc_count_error_upper_bound\":0,\"sum_other_doc_count\":%lld,\"buckets\":[", (long long)(t->total - inTop));
    if (bk.len) cb_putn(&o, bk.p, bk.len);
    cb_puts(&o, "]}");
    cb_need(&o, 0);
    o.p[o.len] = 0;
    free(bk.p);
    w->outs[i] = o.p;
}
LOCAL char **terms_nested_subs(Ctx *ctx, GPtrArray *list, const char *field, const CJ *subs, Bits *parent)
{
    if (!list->len || !subs || subs->type != CJ_OBJ || subs->len != 1) return NULL;
    const CJ *ia = subs->child;
    const CJ *iterms = cj_get(ia, "terms");
    if (!iterms || iterms->type != CJ_OBJ) return NULL;
    // only field, size, order and min_doc_count: anything else is the general way's
    for (const CJ *k = iterms->child; k; k = k->next)
        if (strcmp(k->key, "field") != 0 && strcmp(k->key, "size") != 0 && strcmp(k->key, "order") != 0 && strcmp(k->key, "min_doc_count") != 0) return NULL;
    for (const CJ *k = ia->child; k; k = k->next)
        if (strcmp(k->key, "terms") != 0 && strcmp(k->key, "aggs") != 0 && strcmp(k->key, "aggregations") != 0) return NULL;
    const char *ifield = cj_str(cj_get(iterms, "field"), NULL);
    if (!ifield) return NULL;
    size_t ifl = strlen(ifield);
    if (ifl > 6 && strcmp(ifield + ifl - 6, "Tokens") == 0) return NULL;
    const CJ *isubs = sub_aggs(ia);
    Order io;
    parse_order(cj_get(iterms, "order"), &io, isubs);
    if (strcmp(io.orderKey, "_count") != 0 || !io.desc || io.nextra || io.metricOp) return NULL;
    int64_t isize = cj_int(cj_get(iterms, "size"), 10), iminDoc = cj_int(cj_get(iterms, "min_doc_count"), 1);
    if (isize < 1) isize = 1;
    SSubs ss = {0};
    if (isubs && isubs->type == CJ_OBJ && isubs->len && !ssubs_parse(ctx, isubs, parent, &ss)) return NULL;
    int nm = ss.nm;
    // one value a row on both sides and nothing overlaid, else the general way
    for (int si = 0; si < ctx->nsr; si++) {
        if (!parent[si]) continue;
        SR *sr = &ctx->srs[si];
        if (sr->ov && (g_hash_table_size(sr->ov->fields) || g_hash_table_size(sr->ov->deleted))) return NULL;
        Col *oc = seg_col(sr->s, field), *ic = seg_col(sr->s, ifield);
        if ((oc && ((oc->flags & CF_MULTI) || oc->type == T_RAW)) || (ic && ((ic->flags & CF_MULTI) || ic->type == T_RAW))) return NULL;
    }
    GOrd *ig = gord_get(ctx, ifield);
    if (!ig) return NULL;

    // the segments split between the load threads, each with its own tables, added up after
    NestWork w = {.ctx = ctx, .list = list, .field = field, .ifield = ifield, .parent = parent, .ig = ig, .ia = ia, .ss = ss,
                  .isize = isize, .iminDoc = iminDoc};
    w.nk = loadThreads < 1 ? 1 : loadThreads;
    if (w.nk > ctx->nsr) w.nk = ctx->nsr ? ctx->nsr : 1;
    w.tabs = calloc(w.nk, sizeof(NTab *));
    w.acc = calloc(w.nk, sizeof(SubAcc *));
    w.top = calloc(list->len, sizeof(NTop));
    for (int k = 0; k < w.nk; k++) w.tabs[k] = calloc(list->len, sizeof(NTab));
    par_run(nest_scan, &w, w.nk);
    par_run(nest_top, &w, list->len);
    size_t kept = 0;
    for (guint i = 0; i < list->len; i++) {
        w.top[i].at = kept;
        kept += w.top[i].n;
    }
    if (nm && ctx_live(ctx)) {
        w.inTop = calloc(ig->G / 64 + 1, sizeof(uint64_t));
        for (guint i = 0; i < list->len; i++)
            for (uint32_t x = 0; x < w.top[i].n; x++) w.inTop[w.top[i].gi[x] >> 6] |= 1ULL << (w.top[i].gi[x] & 63);
        for (int k = 0; k < w.nk; k++) w.acc[k] = calloc(kept * nm + 1, sizeof(SubAcc));
        w.next = 0;
        par_run(nest_scan, &w, w.nk);
    }
    char **outs = w.outs = calloc(list->len, sizeof(char *));
    if (ctx_live(ctx)) par_run(nest_out, &w, list->len);
    for (guint i = 0; i < list->len; i++) {
        pm_free(&w.top[i].m);
        free(w.top[i].gi);
        free(w.top[i].cnt);
    }
    for (int k = 0; k < w.nk; k++) {
        free(w.tabs[k]);
        free(w.acc[k]);
    }
    free(w.tabs);
    free(w.acc);
    free(w.top);
    free(w.inTop);
    gord_unref(ig);
    return outs;
}
// A bucket's sub terms over few rows next to the field's values: its counts in a table by ordinal, not an array of every
// ordinal. One source's destinations are spread over all of a year's, so the array's pages were mostly touched anyway,
// 200 MB and more each, for every bucket running at once.
typedef struct {
    PairMap   m;          // ordinal + 1 to its entry
    GAgg     *agg;
    uint32_t *gi;
    uint64_t *stamp;
    uint32_t  n, cap;
} SAgg;
LOCAL uint32_t sagg_get(SAgg *s, uint32_t gi)
{
    int isNew;
    int64_t *v = pm_find(&s->m, (uint64_t)gi + 1, &isNew);
    if (isNew) {
        if (s->n == s->cap) {
            s->cap = s->cap ? s->cap * 2 : 1024;
            s->agg = realloc(s->agg, sizeof(GAgg) * s->cap);
            s->gi = realloc(s->gi, sizeof(uint32_t) * s->cap);
            s->stamp = realloc(s->stamp, sizeof(uint64_t) * s->cap);
        }
        memset(&s->agg[s->n], 0, sizeof(GAgg));
        s->gi[s->n] = gi;
        s->stamp[s->n] = 0;
        *v = s->n++;
    }
    return (uint32_t)*v;
}
LOCAL int u32pair_cmp(const void *a, const void *b)
{
    uint32_t x = ((const uint32_t *)a)[0], y = ((const uint32_t *)b)[0];
    return x < y ? -1 : x > y;
}
LOCAL GPtrArray *terms_gord(Ctx *ctx, const char *field, const Order *o, const char *mfield, int mop, int64_t size, int64_t minDoc,
                            Bits *parent, GArray **prow, GHashTable *h, int64_t *totalOut)
{
    int card = mfield && strcmp(o->metricOp, "cardinality") == 0;
    if (mfield && !card && mop < 0) return NULL;
    for (int si = 0; si < ctx->nsr; si++) {
        if (!parent[si]) continue;
        GPtrArray *a, *b;
        ov_ids(ctx->srs[si].ov, field, &a, &b);
        if (a || b) return NULL;
        if (!mfield) continue;
        ov_ids(ctx->srs[si].ov, mfield, &a, &b);
        if (a || b) return NULL;
        Col *mc = seg_col(ctx->srs[si].s, mfield);
        if (mc && (mc->type == T_RAW || (!card && mc->type != T_INT && mc->type != T_DBL && mc->type != T_BOOL))) return NULL;
    }
    GOrd *g = gord_get(ctx, field);
    if (!g) return NULL;
    int sparse = 0;
    if (g->G >= 65536) {
        uint64_t rows = 0;
        for (int si = 0; si < ctx->nsr && rows < g->G / 4; si++) {
            if (!parent[si]) continue;
            const GArray *ra = prow ? prow[si] : NULL;
            rows += ra ? ra->len : bits_count(parent[si], ctx->srs[si].s->rows);
        }
        sparse = rows < g->G / 4;
    }
    SAgg sa = {0};
    if (sparse) pm_init(&sa.m, 4096);
    GAgg *agg = sparse ? NULL : calloc(g->G ? g->G : 1, sizeof(GAgg));
    uint64_t *stamp = NULL;
    // The ordinals counted, while they are few, so a sub agg of a small bucket doesn't look at every ordinal
    uint32_t tcap = g->G / 8, nt = 0;
    uint32_t *touched = !sparse && tcap >= 128 ? malloc(sizeof(uint32_t) * tcap) : NULL;
#define GTOUCH(gi) do { if (touched && !agg[gi].count) { if (nt == tcap) { free(touched); touched = NULL; } else touched[nt++] = gi; } } while (0)
    PairMap pm;
    if (card) pm_init(&pm, 4096);
    uint32_t *mcodes = malloc(sizeof(uint32_t) * MAX_ROW_VALUES);   // pool threads have small stacks
    int parCard = !sparse && card && !prow && card_parallel(ctx, g, field, mfield, parent, agg);
    if (parCard) {
        free(touched);
        touched = NULL;
    }
    for (int si = 0; !parCard && si < ctx->nsr && ctx_live(ctx); seg_done(ctx, &ctx->srs[si]), si++) {
        Seg *sg = ctx->srs[si].s;
        if (!parent[si] || !g->ord[si]) continue;
        Col *c = seg_col(sg, field);
        if (!c || !seg_load_col(sg, c)) continue;
        const uint32_t *ord = g->ord[si];
        // every row in and only counts: the column's doc counts
        const uint32_t *dc = !mfield && bits_full(parent[si], sg->rows) ? col_doc_counts(sg, c) : NULL;
        if (dc) {
            free(touched);
            touched = NULL;
            for (uint32_t code = 0; code < c->ndict; code++) {
                if (!dc[code]) continue;
                // the index first, sagg_get may move the table
                if (sparse) {
                    uint32_t ci = sagg_get(&sa, ord[code]);
                    sa.agg[ci].count += dc[code];
                } else agg[ord[code]].count += dc[code];
            }
            continue;
        }
        Col *mc = mfield ? seg_col(sg, mfield) : NULL;
        if (mc && (!seg_load_col(sg, mc) || !seg_load_dict(sg, mc))) mc = NULL;
        if (!mc && !(c->flags & CF_MULTI)) {
            // one value a row, stored as its code + 1
            const GArray *ra = prow ? prow[si] : NULL;
            FOR_PROWS(parent[si], sg->rows, ra, r) {
                uint64_t code = bp_get(c->codes, c->w, r);
                if (!code) continue;
                uint32_t gi = ord[code - 1];
                if (sparse) {
                    uint32_t ci = sagg_get(&sa, gi);
                    sa.agg[ci].count++;
                    continue;
                }
                GTOUCH(gi);
                agg[gi].count++;
            }
            continue;
        }
        if (!stamp && !sparse) stamp = calloc(g->G ? g->G : 1, sizeof(uint64_t));
        uint64_t *mh = card && mc ? calloc(mc->ndict + 1, sizeof(uint64_t)) : NULL;   // each value code's hash
        const GArray *ra = prow ? prow[si] : NULL;
        FOR_PROWS(parent[si], sg->rows, ra, r) {
            int ia, pr;
            uint32_t n = col_row(c, r, ctx->codes, MAX_ROW_VALUES, &ia, &pr);
            if (!n) continue;
            uint64_t rs = ((uint64_t)si << 32) | (r + 1);
            uint32_t nm = mc ? col_row(mc, r, mcodes, MAX_ROW_VALUES, &ia, &pr) : 0;
            for (uint32_t k = 0; k < n; k++) {
                uint32_t gi = ord[ctx->codes[k]];
                uint32_t ci = sparse ? sagg_get(&sa, gi) : 0;
                uint64_t *stp = sparse ? &sa.stamp[ci] : &stamp[gi];
                if (*stp == rs) continue;
                *stp = rs;
                if (!sparse) GTOUCH(gi);
                GAgg *a = sparse ? &sa.agg[ci] : &agg[gi];
                a->count++;
                for (uint32_t j = 0; j < nm; j++) {
                    uint32_t code = mcodes[j];
                    if (card) {
                        if (!mh[code]) {
                            TVal v;
                            tval(sg, mc, code, &v);
                            GBytes *kb = tval_key(&v);
                            gsize kl;
                            const void *kd = g_bytes_get_data(kb, &kl);
                            mh[code] = hash_bytes64(kd, kl) | 1;
                            g_bytes_unref(kb);
                        }
                        int isNew;
                        pm_find(&pm, (mh[code] ^ ((uint64_t)gi * 0x9E3779B97F4A7C15ULL)) & ~1ULL, &isNew);
                        if (isNew) a->metric += 1;
                        continue;
                    }
                    double d = mc->type == T_DBL ? mc->dd[code] : (double)mc->di[code];
                    if (mop == SM_MIN) { if (!a->mcount || d < a->metric) a->metric = d; }
                    else if (mop == SM_MAX) { if (!a->mcount || d > a->metric) a->metric = d; }
                    else if (mop == SM_COUNT) a->metric += 1;
                    else a->metric += d;
                    a->mcount++;
                }
            }
        }
        free(mh);
    }
    free(mcodes);
    free(stamp);
    if (card) pm_free(&pm);

    // the table's entries in ordinal order, so ties break as they do in the array, and the ordinal of each
    uint32_t *gis = NULL, ng = touched ? nt : g->G;
    if (sparse) {
        uint32_t *pairs = malloc(sizeof(uint32_t) * 2 * (sa.n ? sa.n : 1));
        for (uint32_t i = 0; i < sa.n; i++) {
            pairs[2 * i] = sa.gi[i];
            pairs[2 * i + 1] = i;
        }
        qsort(pairs, sa.n, sizeof(uint32_t) * 2, u32pair_cmp);
        agg = malloc(sizeof(GAgg) * (sa.n ? sa.n : 1));
        gis = malloc(sizeof(uint32_t) * (sa.n ? sa.n : 1));
        for (uint32_t i = 0; i < sa.n; i++) {
            agg[i] = sa.agg[pairs[2 * i + 1]];
            gis[i] = pairs[2 * i];
        }
        free(pairs);
        ng = sa.n;
        pm_free(&sa.m);
        free(sa.agg);
        free(sa.gi);
        free(sa.stamp);
    }
    int64_t total = 0;
    GTop t = {agg, o};
    if (size > (int64_t)g->G) size = g->G;
    uint32_t *heap = malloc(sizeof(uint32_t) * (size + 1));
    guint hn = 0;
    // the order breaks ties by ordinal, so the top is the same whatever order they're looked at in
#undef GTOUCH
    for (uint32_t ti = 0; ti < ng; ti++) {
        uint32_t gi = touched ? touched[ti] : ti;
        GAgg *a = &agg[gi];
        if (a->count <= 0) continue;
        if (card) a->mcount = 1;
        total += a->count;
        if (a->count < minDoc) continue;
        if (hn < (guint)size) {
            heap[hn++] = gi;
            for (guint i = hn - 1; i > 0;) {
                guint up = (i - 1) / 2;
                if (gagg_cmp(&agg[heap[i]], heap[i], &agg[heap[up]], heap[up], o) <= 0) break;
                uint32_t x = heap[i];
                heap[i] = heap[up];
                heap[up] = x;
                i = up;
            }
        } else if (gagg_cmp(a, gi, &agg[heap[0]], heap[0], o) < 0) {
            heap[0] = gi;
            gtop_sift(heap, hn, 0, &t);
        }
    }
    GPtrArray *list = g_ptr_array_new();
    for (guint i = 0; i < hn; i++) {
        uint32_t ai = heap[i], gi = gis ? gis[ai] : ai;
        // the segment with the value may not be in this search's rows, or its dictionary may have been evicted since
        Seg *rs = ctx->srs[g->repSeg[gi]].s;
        Col *rc = seg_col(rs, field);
        if (!rc || !seg_load_dict(rs, rc)) continue;
        TVal v;
        tval(rs, rc, g->repCode[gi], &v);
        Bucket *b = bucket_get(h, tval_key(&v));
        b->count = agg[ai].count;
        b->metric = agg[ai].metric;
        b->mcount = agg[ai].mcount;
        g_ptr_array_add(list, b);
    }
    free(heap);
    free(touched);
    free(gis);
    free(agg);
    gord_unref(g);
    *totalOut = total;
    return list;
}
// A bucket's sub aggs, as run_aggs writes them
LOCAL void bucket_subs(Ctx *ctx, const CJ *subs, Bits *parent, Bucket *b, const char *field, int special, CBuf *sb)
{
    Bits *bb = calloc(ctx->nsr ? ctx->nsr : 1, sizeof(Bits));
    int ovChanged = 0;
    for (int si = 0; si < ctx->nsr; si++) {
        SR *sr = &ctx->srs[si];
        if (!parent[si]) continue;
        bb[si] = rows_bits(b->rows ? b->rows[si] : NULL, sr->s->rows);
        if (special == SPECIAL_NONE && sr->ov && g_hash_table_size(sr->ov->fields)) {
            bits_widen(bb[si], sr->s->rows);
            bucket_overlay(ctx, sr, parent[si], field, special, b->key, bb[si]);
            bits_narrow(bb[si], sr->s->rows);
            ovChanged = 1;
        }
    }
    // the sub aggs may read the rows instead of the bits, while the overlay changed none
    run_aggs_hint(ctx, subs, bb, !ovChanged && b->rows ? b->rows : NULL, sb);
    for (int si = 0; si < ctx->nsr; si++) free(bb[si]);
    free(bb);
}
// Buckets' sub aggs on the pool's threads, each with its own copy of the search's context
typedef struct {
    Ctx             c;
    const CJ       *subs;
    Bits           *parent;
    Bucket         *b;
    const char     *field;
    int             special;
    CBuf            out;
    pthread_mutex_t *lock;
    pthread_cond_t  *cond;
    int            *left;
} SubTask;
LOCAL void sub_task(gpointer data, gpointer user)
{
    (void)user;
    SubTask *t = data;
    if (ctx_live(&t->c)) bucket_subs(&t->c, t->subs, t->parent, t->b, t->field, t->special, &t->out);
    pthread_mutex_lock(t->lock);
    if (--*t->left == 0) pthread_cond_signal(t->cond);
    pthread_mutex_unlock(t->lock);
}
// Each bucket's sub aggs, in parallel when they're worth it; NULL when the caller runs them in order
LOCAL SubTask *subs_parallel(Ctx *ctx, const CJ *subs, Bits *parent, GPtrArray *list, const char *field, int special)
{
    if (ctx->inTask || list->len < 4 || loadThreads < 2) return NULL;
    uint64_t rows = 0;
    for (guint i = 0; i < list->len; i++) rows += ((Bucket *)g_ptr_array_index(list, i))->count;
    if (rows < 200000) return NULL;
    // an overlaid doc is read with the search's scratch
    for (int si = 0; si < ctx->nsr; si++)
        if (ctx->srs[si].ov && (g_hash_table_size(ctx->srs[si].ov->fields) || g_hash_table_size(ctx->srs[si].ov->deleted))) return NULL;
    pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
    int left = list->len;
    SubTask *tasks = calloc(list->len, sizeof(SubTask));
    static pthread_mutex_t poolLock = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&poolLock);
    if (!bucketPool) bucketPool = g_thread_pool_new(sub_task, NULL, loadThreads, FALSE, NULL);
    pthread_mutex_unlock(&poolLock);
    for (guint i = 0; i < list->len; i++) {
        SubTask *t = &tasks[i];
        t->c = *ctx;
        t->c.err = NULL;
        t->c.subRows = NULL;
        t->c.inTask = 1;
        t->c.codes = malloc(sizeof(uint32_t) * MAX_ROW_VALUES);
        t->c.codes2 = malloc(sizeof(uint32_t) * MAX_ROW_VALUES);
        *t = (SubTask){.c = t->c, .subs = subs, .parent = parent, .b = g_ptr_array_index(list, i), .field = field,
                       .special = special, .lock = &lock, .cond = &cond, .left = &left};
        g_thread_pool_push(bucketPool, t, NULL);
    }
    pthread_mutex_lock(&lock);
    while (left > 0) pthread_cond_wait(&cond, &lock);
    pthread_mutex_unlock(&lock);
    for (guint i = 0; i < list->len; i++) {
        SubTask *t = &tasks[i];
        if (t->c.err && !ctx->err) {
            ctx->err = t->c.err;
            ctx->status = t->c.status;
        } else free(t->c.err);
        free(t->c.codes);
        free(t->c.codes2);
    }
    return tasks;
}
// The ip codes of c whose ips aren't among other's, a destination that's also the source counts once. The number left.
LOCAL uint32_t ips_less(Col *c, uint32_t *codes, uint32_t n, Col *other, const uint32_t *codes2, uint32_t no)
{
    uint32_t keep = 0;
    if ((uint64_t)n * no <= 4096) {
        for (uint32_t k = 0; k < n; k++) {
            int dup = 0;
            for (uint32_t j = 0; j < no && !dup; j++)
                dup = memcmp(c->dip + (size_t)codes[k] * 16, other->dip + (size_t)codes2[j] * 16, 16) == 0;
            if (!dup) codes[keep++] = codes[k];
        }
        return keep;
    }
    // a sensor's row of thousands a side: the sources sorted once, each destination looked up
    uint8_t *ips = malloc((size_t)no * 16);
    for (uint32_t j = 0; j < no; j++) memcpy(ips + (size_t)j * 16, other->dip + (size_t)codes2[j] * 16, 16);
    qsort(ips, no, 16, ip16_cmp);
    for (uint32_t k = 0; k < n; k++)
        if (!bsearch(c->dip + (size_t)codes[k] * 16, ips, no, 16, ip16_cmp)) codes[keep++] = codes[k];
    free(ips);
    return keep;
}
LOCAL void run_terms(Ctx *ctx, const CJ *agg, Bits *parent, CBuf *out)
{
    GArray **prow = ctx->subRows;   // only for this agg, not its sub aggs
    ctx->subRows = NULL;
    const CJ *terms = cj_get(agg, "terms");
    const CJ *subs = sub_aggs(agg);
    const char *field = cj_str(cj_get(terms, "field"), NULL);
    const char *sp = cj_str(cj_get(terms, "_special"), NULL);
    int special = !sp ? SPECIAL_NONE : strcmp(sp, "ipBoth") == 0 ? SPECIAL_IP_BOTH : strcmp(sp, "ipPortU") == 0 ? SPECIAL_IP_PORT_U : SPECIAL_IP_PORT;
    int64_t size = cj_int(cj_get(terms, "size"), 10);
    if (size < 1) size = 1;
    size_t fl = field ? strlen(field) : 0;
    if (special == SPECIAL_NONE && fl > 6 && strcmp(field + fl - 6, "Tokens") == 0) {
        // analyzed text, as OpenSearch/Elasticsearch answer
        ctx_error(ctx, 400, "Fielddata is disabled on text fields by default. [%s] is a text field, aggregate on a keyword field instead", field);
        cb_puts(out, "{\"buckets\":[]}");
        return;
    }
    int64_t minDoc = cj_int(cj_get(terms, "min_doc_count"), 1);
    Order o;
    parse_order(cj_get(terms, "order"), &o, subs);
    if (o.badKey) {
        ctx_error(ctx, 400, "Invalid aggregation order path [%s], no metric sub aggregation by that name", o.orderKey);
        cb_puts(out, "{\"buckets\":[]}");
        return;
    }
    const char *mfield = order_metric_field(&o, subs);
    o.textKeys = special != SPECIAL_NONE;
    // ip:port keeps the order's metric while it counts, like a plain field, instead of every bucket's rows after
    int ipPortMetric = mfield && o.metricOp && (special == SPECIAL_IP_PORT || special == SPECIAL_IP_PORT_U) &&
                       strcmp(o.metricOp, "cardinality") != 0 && strcmp(o.metricOp, "percentiles") != 0;
    TermFilter tf;
    term_filter_init(&tf, terms, ctx);
    int mop = !o.metricOp ? -1 : strcmp(o.metricOp, "min") == 0 ? SM_MIN : strcmp(o.metricOp, "max") == 0 ? SM_MAX :
              strcmp(o.metricOp, "value_count") == 0 ? SM_COUNT : SM_SUM;

    GHashTable *h = g_hash_table_new_full(ark_bytes_hash, g_bytes_equal, NULL, bucket_free);
    // ip:port by count or a kept metric, every segment's destination.ip an ip column: the binary table
    IppTab ipp = {0};
    // ordered by a cardinality: each pair's distinct values while it counts, a set of (pair, value) hashes
    int ippCard = (special == SPECIAL_IP_PORT || special == SPECIAL_IP_PORT_U) && !tf.any && mfield && o.metricOp &&
                  strcmp(o.metricOp, "cardinality") == 0;
    HSet cardSet = {0};
    int ippFast = (special == SPECIAL_IP_PORT || special == SPECIAL_IP_PORT_U) && !tf.any &&
                  (strcmp(o.orderKey, "_count") == 0 || ipPortMetric || ippCard) &&
                  (strcmp(o.metricOp ? o.metricOp : "", "min") != 0 && strcmp(o.metricOp ? o.metricOp : "", "max") != 0);
    for (int si = 0; ippFast && si < ctx->nsr; si++) {
        Col *ci = seg_col(ctx->srs[si].s, "destination.ip");
        if (ci && ci->type != T_IP) ippFast = 0;
    }
    if (!ippFast) ippCard = 0;
    // top pairs by count without every pair in one table
    int tputMetric = ipPortMetric && o.metricOp && (strcmp(o.metricOp, "sum") == 0 || strcmp(o.metricOp, "value_count") == 0);
    // TPUT's threshold would cut buckets min_doc_count then drops, so only for the viewer's 1
    int tput = ippFast && !ippCard && (tputMetric || (!ipPortMetric && strcmp(o.orderKey, "_count") == 0)) && o.desc && minDoc <= 1;
    int tputNeg = 0;    // a sum with a negative value, its partial sums don't bound it
    PairMap *tpPm = tput ? calloc(ctx->nsr ? ctx->nsr : 1, sizeof(PairMap)) : NULL;
    GArray **tpPa = tput ? calloc(ctx->nsr ? ctx->nsr : 1, sizeof(GArray *)) : NULL;
    Col **tpCi = tput ? calloc(ctx->nsr ? ctx->nsr : 1, sizeof(Col *)) : NULL;
    Col **tpCp = tput ? calloc(ctx->nsr ? ctx->nsr : 1, sizeof(Col *)) : NULL;
    int *tpDone = tput ? calloc(ctx->nsr ? ctx->nsr : 1, sizeof(int)) : NULL;
    if (tput) {
        // the segments whose columns are single valued, and a number metric, in parallel
        GArray *tasks = g_array_new(FALSE, FALSE, sizeof(PairTask));
        pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
        pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
        int left = 0;
        for (int si = 0; si < ctx->nsr; si++) {
            if (!parent[si]) continue;
            Seg *sg = ctx->srs[si].s;
            Col *ci = seg_col(sg, "destination.ip"), *cp = seg_col(sg, "destination.port");
            Col *mc = tputMetric ? seg_col(sg, mfield) : NULL;
            if (!ci || !cp || (ci->flags & CF_MULTI) || (cp->flags & CF_MULTI)) continue;
            if (mc && ((mc->flags & CF_MULTI) || (mc->type != T_INT && mc->type != T_DBL))) continue;
            PairTask t = {sg, parent[si], mc ? mfield : NULL, tputMetric && strcmp(o.metricOp, "value_count") == 0, &tpPm[si], &tpPa[si],
                          &tpCi[si], &tpCp[si], &tpDone[si], &tputNeg, &lock, &cond, &left};
            g_array_append_val(tasks, t);
        }
        if (tasks->len >= 2) {
            static pthread_mutex_t poolLock2 = PTHREAD_MUTEX_INITIALIZER;
            pthread_mutex_lock(&poolLock2);
            if (!pairPool) pairPool = g_thread_pool_new(pair_task, NULL, loadThreads, FALSE, NULL);
            pthread_mutex_unlock(&poolLock2);
            left = tasks->len;
            for (guint i = 0; i < tasks->len; i++) g_thread_pool_push(pairPool, &g_array_index(tasks, PairTask, i), NULL);
            pthread_mutex_lock(&lock);
            while (left > 0) pthread_cond_wait(&cond, &lock);
            pthread_mutex_unlock(&lock);
        }
        g_array_free(tasks, TRUE);
    }
    // ordered by a metric of a plain field: counted by global ordinal
    int64_t gordTotal = 0;
    int gordOk = mfield ? o.metricOp && strcmp(o.metricOp, "percentiles") != 0
                        : strcmp(o.orderKey, "_count") == 0 || strcmp(o.orderKey, "_key") == 0 || strcmp(o.orderKey, "_term") == 0;
    GPtrArray *gordList = field && special == SPECIAL_NONE && !tf.any && gordOk &&
                          !o.textKeys && ctx->nsr > 0
                          ? terms_gord(ctx, field, &o, mfield, mop, size, minDoc, parent, prow, h, &gordTotal) : NULL;
    // Without a metric order or overlaid docs the segments' sorted counts merge without a hash of every key
    int merge = !gordList && !mfield && special == SPECIAL_NONE && o.nextra == 0 && (strcmp(o.orderKey, "_count") == 0 || strcmp(o.orderKey, "_key") == 0 || strcmp(o.orderKey, "_term") == 0);
    for (int si = 0; merge && field && si < ctx->nsr; si++) {
        GPtrArray *a, *b;
        ov_ids(ctx->srs[si].ov, field, &a, &b);
        if (a || b) merge = 0;
    }
    GArray *lists = merge ? g_array_new(FALSE, FALSE, sizeof(TList)) : NULL;
    for (int si = 0; !gordList && si < ctx->nsr && ctx_live(ctx); si++) {
        SR *sr = &ctx->srs[si];
        Seg *s = sr->s;
        if (!parent[si]) continue;
        if (special == SPECIAL_IP_PORT || special == SPECIAL_IP_PORT_U) {
            if (tput && tpDone[si]) continue;
            Col *ci = seg_col(s, "destination.ip"), *cp = seg_col(s, "destination.port");
            if (!ci || !cp || !seg_load_col(s, ci) || !seg_load_col(s, cp) || !seg_load_dict(s, ci) || !seg_load_dict(s, cp)) continue;
            // count (and the order's metric) by code pair, then one text key per pair
            CBuf kb = {0};
            PairMap pm;
            pm_init(&pm, 1024);
            GArray *pa = g_array_new(FALSE, TRUE, sizeof(PairAgg));
            Col *mc = ipPortMetric ? seg_col(s, mfield) : NULL;
            if (mc && (!seg_load_col(s, mc) || !seg_load_dict(s, mc))) mc = NULL;
            Col *cc = ippCard ? seg_col(s, mfield) : NULL;
            if (cc && (cc->type == T_RAW || !seg_load_col(s, cc) || !seg_load_dict(s, cc))) cc = NULL;
            uint64_t *ccHash = cc ? calloc(cc->ndict + 1, sizeof(uint64_t)) : NULL;
            uint32_t *ccCodes = cc ? malloc(sizeof(uint32_t) * MAX_ROW_VALUES) : NULL;
            int plain = !mc && !cc && !(cp->flags & CF_MULTI) && !(ci->flags & CF_MULTI);
            if (plain) {
                // vals are counts here, made PairAgg indexes after
                FOR_BITS(parent[si], s->rows, r) {
                    uint64_t pc = bp_get(cp->codes, cp->w, r);
                    if (!pc) continue;
                    uint64_t ic = bp_get(ci->codes, ci->w, r);
                    if (!ic) continue;
                    int isNew;
                    (*pm_find(&pm, PAIR_KEY(ic - 1, pc - 1), &isNew))++;
                }
                g_array_set_size(pa, pm.n);
                guint n = 0;
                for (size_t i = 0; i < pm.cap; i++) {
                    if (pm.keys[i] == PAIR_EMPTY) continue;
                    g_array_index(pa, PairAgg, n).count = pm.vals[i];
                    pm.vals[i] = n++;
                }
            }
            if (!plain) FOR_BITS(parent[si], s->rows, r) {
                int ia, pr;
                uint32_t np = col_row(cp, r, ctx->codes2, 4, &ia, &pr);
                if (!np) continue;
                uint32_t portCode = ctx->codes2[0];
                uint32_t ni = col_row(ci, r, ctx->codes, MAX_ROW_VALUES, &ia, &pr);
                uint32_t nm = mc ? col_row(mc, r, ctx->codes2, MAX_ROW_VALUES, &ia, &pr) : 0;
                uint32_t nc = cc ? col_row(cc, r, ccCodes, MAX_ROW_VALUES, &ia, &pr) : 0;
                for (uint32_t k = 0; k < ni; k++) {
                    int isNew;
                    int64_t *v = pm_find(&pm, PAIR_KEY(ctx->codes[k], portCode), &isNew);
                    if (isNew) {
                        *v = pa->len;
                        g_array_set_size(pa, pa->len + 1);
                        if (cc) {
                            TVal pv;
                            tval(s, cp, portCode, &pv);
                            int64_t port = pv.t == 'D' ? (int64_t)pv.d : pv.i;
                            g_array_index(pa, PairAgg, *v).idh = (hash_bytes64(ci->dip + (size_t)ctx->codes[k] * 16, 16) ^ ((uint64_t)port * 0x9E3779B97F4A7C15ULL)) | 1;
                        }
                    }
                    PairAgg *agg = &g_array_index(pa, PairAgg, *v);
                    agg->count++;
                    for (uint32_t j = 0; j < nc; j++) {
                        uint32_t code = ccCodes[j];
                        if (!ccHash[code]) {
                            TVal cv;
                            tval(s, cc, code, &cv);
                            GBytes *kb2 = tval_key(&cv);
                            gsize kl;
                            const void *kd = g_bytes_get_data(kb2, &kl);
                            ccHash[code] = hash_bytes64(kd, kl) | 1;
                            g_bytes_unref(kb2);
                        }
                        if (hset_add(&cardSet, agg->idh ^ (ccHash[code] * 0xC2B2AE3D27D4EB4FULL))) agg->msum += 1;
                    }
                    for (uint32_t j = 0; j < nm; j++) {
                        TVal mv;
                        tval(s, mc, ctx->codes2[j], &mv);
                        double d = mv.t == 'D' ? mv.d : (double)mv.i;
                        if (strcmp(o.metricOp, "min") == 0) { if (!agg->mcnt || d < agg->msum) agg->msum = d; }
                        else if (strcmp(o.metricOp, "max") == 0) { if (!agg->mcnt || d > agg->msum) agg->msum = d; }
                        else if (strcmp(o.metricOp, "value_count") == 0) agg->msum += 1;
                        else agg->msum += d;
                        agg->mcnt++;
                    }
                }
            }
            if (tput) {
                // kept for the top pairs' merge after every segment
                if (mc && strcmp(o.metricOp, "sum") == 0 && mc->ndict &&
                    ((mc->type == T_INT && mc->di[0] < 0) || (mc->type == T_DBL && mc->dd[0] < 0) || (mc->type != T_INT && mc->type != T_DBL)))
                    tputNeg = 1;
                tpPm[si] = pm;
                tpPa[si] = pa;
                tpCi[si] = ci;
                tpCp[si] = cp;
                free(kb.p);
                free(ccHash);
                free(ccCodes);
                continue;
            }
            for (size_t i = 0; ippFast && i < pm.cap; i++) {
                if (pm.keys[i] == PAIR_EMPTY) continue;
                PairAgg *agg = &g_array_index(pa, PairAgg, pm.vals[i]);
                TVal pv;
                tval(s, cp, (uint32_t)pm.keys[i], &pv);
                IppEnt *e = ipp_find(&ipp, ci->dip + (size_t)(uint32_t)(pm.keys[i] >> 32) * 16, pv.t == 'D' ? (int64_t)pv.d : pv.i);
                e->count += agg->count;
                e->msum += agg->msum;
                e->mcnt += agg->mcnt;
            }
            for (size_t i = 0; !ippFast && i < pm.cap; i++) {
                if (pm.keys[i] == PAIR_EMPTY) continue;
                PairAgg *agg = &g_array_index(pa, PairAgg, pm.vals[i]);
                Bucket *b = bucket_get(h, ip_port_key(s, ci, cp, pm.keys[i], special, &kb));
                b->count += agg->count;
                if (agg->mcnt) {
                    if (strcmp(o.metricOp, "min") == 0) { if (!b->mcount || agg->msum < b->metric) b->metric = agg->msum; }
                    else if (strcmp(o.metricOp, "max") == 0) { if (!b->mcount || agg->msum > b->metric) b->metric = agg->msum; }
                    else b->metric += agg->msum;
                    b->mcount += agg->mcnt;
                }
            }
            g_array_free(pa, TRUE);
            pm_free(&pm);
            free(kb.p);
            free(ccHash);
            free(ccCodes);
            continue;
        }
        const char *fields[2] = {field, NULL};
        if (special == SPECIAL_IP_BOTH) {
            fields[0] = "source.ip";
            fields[1] = "destination.ip";
        }
        Col *cols[2] = {NULL, NULL};
        for (int f = 0; f < 2; f++)
            if (fields[f]) {
                cols[f] = seg_col(s, fields[f]);
                if (cols[f] && (!seg_load_col(s, cols[f]) || !seg_load_dict(s, cols[f]))) cols[f] = NULL;
            }
        Col *mc = mfield ? seg_col(s, mfield) : NULL;
        if (mc && (!seg_load_col(s, mc) || !seg_load_dict(s, mc))) mc = NULL;
        for (int f = 0; f < 2; f++) {
            Col *c = cols[f];
            if (!c) continue;
            if (c->type == T_RAW) {
                ctx_error(ctx, 400, "can't aggregate on %s, it's an array of objects", c->name);
                break;
            }
            uint32_t *counts = calloc(c->ndict + 1, sizeof(uint32_t));
            uint32_t *stamp = calloc(c->ndict + 1, sizeof(uint32_t));
            double *msum = mc ? calloc(c->ndict + 1, sizeof(double)) : NULL;
            uint64_t *mcnt = mc ? calloc(c->ndict + 1, sizeof(uint64_t)) : NULL;
            Col *other = f == 1 && cols[0] && cols[0]->type == T_IP && c->type == T_IP ? cols[0] : NULL;
            const uint32_t *dc = !other && !mc && bits_full(parent[si], s->rows) ? col_doc_counts(s, c) : NULL;
            if (dc) memcpy(counts, dc, sizeof(uint32_t) * c->ndict);
            if (!dc) FOR_BITS(parent[si], s->rows, r) {
                int ia, pr;
                uint32_t n = col_row(c, r, ctx->codes, MAX_ROW_VALUES, &ia, &pr);
                if (!n) continue;
                if (other) {
                    // a destination that's also the source counts once
                    uint32_t no = col_row(other, r, ctx->codes2, MAX_ROW_VALUES, &ia, &pr);
                    n = ips_less(c, ctx->codes, n, other, ctx->codes2, no);
                }
                if (mc) {
                    uint32_t nm = col_row(mc, r, ctx->codes2, MAX_ROW_VALUES, &ia, &pr);
                    for (uint32_t k = 0; k < n; k++) {
                        uint32_t code = ctx->codes[k];
                        if (stamp[code] == r + 1) continue;
                        for (uint32_t j = 0; j < nm; j++) {
                            double d;
                            if (mc->type == T_INT) d = (double)mc->di[ctx->codes2[j]];
                            else if (mc->type == T_DBL) d = mc->dd[ctx->codes2[j]];
                            else {
                                TVal mv;
                                tval(s, mc, ctx->codes2[j], &mv);
                                d = mv.t == 'D' ? mv.d : (double)mv.i;
                            }
                            if (mop == SM_MIN) { if (!mcnt[code] || d < msum[code]) msum[code] = d; }
                            else if (mop == SM_MAX) { if (!mcnt[code] || d > msum[code]) msum[code] = d; }
                            else if (mop == SM_COUNT) msum[code] += 1;
                            else msum[code] += d;
                            mcnt[code]++;
                        }
                    }
                }
                count_row_codes(ctx->codes, n, r, stamp, counts);
            }
            if (merge && tf.any) {
                for (uint32_t code = 0; code < c->ndict; code++) {
                    if (!counts[code]) continue;
                    TVal v;
                    tval(s, c, code, &v);
                    if (!term_filter_ok(&tf, &v)) counts[code] = 0;
                }
            }
            if (merge) {
                TList l = {s, c, counts, 0, {0}};
                g_array_append_val(lists, l);
                free(stamp);
                continue;
            }
            for (uint32_t code = 0; code < c->ndict; code++) {
                if (!counts[code]) continue;
                TVal v;
                tval(s, c, code, &v);
                Bucket *b = bucket_get(h, tval_key(&v));
                b->count += counts[code];
                if (mc && mcnt[code]) {
                    if (strcmp(o.metricOp, "min") == 0) { if (!b->mcount || msum[code] < b->metric) b->metric = msum[code]; }
                    else if (strcmp(o.metricOp, "max") == 0) { if (!b->mcount || msum[code] > b->metric) b->metric = msum[code]; }
                    else b->metric += msum[code];
                    b->mcount += mcnt[code];
                }
            }
            free(counts);
            free(stamp);
            free(msum);
            free(mcnt);
        }
        // overlay docs: recount their values of the field
        GPtrArray *idl[2] = {NULL, NULL};
        if (special == SPECIAL_NONE && field) ov_ids(sr->ov, field, &idl[0], &idl[1]);
        for (int l = 0; l < 2; l++)
        for (guint i = 0; idl[l] && i < idl[l]->len; i++) {
            const char *id = g_ptr_array_index(idl[l], i);
            int64_t row = seg_find_id(s, id, strlen(id));
            if (row < 0 || !bit_in(parent[si], s->rows, row)) continue;
            // the row's ordering metric moves with it: its values, then their sum and count
            double mrow = 0, mvals[64];
            uint32_t nmv = 0;
            if (mc) {
                int ia, pr;
                uint32_t nm = col_row(mc, row, ctx->codes2, MAX_ROW_VALUES, &ia, &pr);
                for (uint32_t j = 0; j < nm && nmv < 64; j++) {
                    double d;
                    if (mc->type == T_INT) d = (double)mc->di[ctx->codes2[j]];
                    else if (mc->type == T_DBL) d = mc->dd[ctx->codes2[j]];
                    else {
                        TVal mv;
                        tval(s, mc, ctx->codes2[j], &mv);
                        d = mv.t == 'D' ? mv.d : (double)mv.i;
                    }
                    mvals[nmv++] = d;
                    mrow += mop == SM_COUNT ? 1 : d;
                }
            }
            // take the base values out, then the overlaid ones in. A min or max can't take a value back out, it may
            // keep the moved row's; sum, avg and count are exact.
            if (cols[0]) {
                int ia, pr;
                uint32_t n = col_row(cols[0], row, ctx->codes, MAX_ROW_VALUES, &ia, &pr);
                GHashTable *seen = g_hash_table_new_full(ark_bytes_hash, g_bytes_equal, (GDestroyNotify)g_bytes_unref, NULL);
                for (uint32_t k = 0; k < n; k++) {
                    TVal v;
                    tval(s, cols[0], ctx->codes[k], &v);
                    GBytes *key = tval_key(&v);
                    if (!g_hash_table_add(seen, key)) continue;
                    Bucket *b = g_hash_table_lookup(h, key);
                    if (!b) continue;
                    b->count--;
                    if (nmv && mop != SM_MIN && mop != SM_MAX) {
                        b->metric -= mrow;
                        b->mcount -= nmv;
                    }
                }
                g_hash_table_destroy(seen);
            }
            Entry *e = doc_field(ctx, sr, row, id, field);
            GHashTable *seen = g_hash_table_new(ark_str_hash, g_str_equal);
            for (guint k = 0; e && k < e->frags->len; k++) {
                const char *frag = g_ptr_array_index(e->frags, k);
                if (!g_hash_table_add(seen, (gpointer)frag)) continue;
                Arena a = {0};
                CJ *v = cj_parse(&a, frag, strlen(frag), NULL);
                TVal tv = {0};
                if (v && v->type == CJ_STR) {
                    tv.t = 'S';
                    tv.s = v->s;
                    tv.len = v->len;
                    if (cols[0] && cols[0]->type == T_IP && ip_parse(v->s, tv.ip)) tv.t = 'I';
                } else if (v && v->type == CJ_NUM) {
                    tv.t = v->isInt ? 'N' : 'D';
                    tv.i = v->i;
                    tv.d = v->d;
                }
                if (tv.t) {
                    Bucket *b = bucket_get(h, tval_key(&tv));
                    b->count++;
                    for (uint32_t j = 0; j < nmv; j++) {
                        if (mop == SM_MIN) { if (!b->mcount || mvals[j] < b->metric) b->metric = mvals[j]; }
                        else if (mop == SM_MAX) { if (!b->mcount || mvals[j] > b->metric) b->metric = mvals[j]; }
                        b->mcount++;
                    }
                    if (nmv && mop != SM_MIN && mop != SM_MAX) b->metric += mrow;
                }
                arena_free(&a);
            }
            g_hash_table_destroy(seen);
            if (e) entry_free(e);
        }
    }

    // The top buckets
    GPtrArray *list;
    int64_t total = 0;
    int rowsDone = 0;
    // a cardinality order compares the distinct counts as a plain metric
    Order co = o;
    if (ippCard) co.metricOp = "sum";
    int64_t tputTotal = tput ? ipp_tput(ctx, tpPm, tpPa, tpCi, tpCp, size, tputMetric, tputNeg, &ipp) : 0;
    for (int si = 0; tput && si < ctx->nsr; si++) {
        if (tpPm[si].keys) pm_free(&tpPm[si]);
        if (tpPa[si]) g_array_free(tpPa[si], TRUE);
    }
    free(tpPm);
    free(tpPa);
    free(tpDone);
    free(tpCi);
    free(tpCp);
    int64_t ippTotal = ippFast ? ipp_buckets(&ipp, h, &co, size, minDoc, special) : 0;
    if (tput) ippTotal = tputTotal;
    free(ipp.e);
    free(cardSet.k);
    if (gordList) {
        list = gordList;
        total = gordTotal;
        buckets_top(list, size, &o);
    } else if (merge) {
        list = terms_merge(lists, size, minDoc, &o, h, &total);
        for (guint i = 0; i < lists->len; i++) free(g_array_index(lists, TList, i).counts);
        g_array_free(lists, TRUE);
    } else {
        list = g_ptr_array_new();
        GHashTableIter it;
        gpointer k, v;
        g_hash_table_iter_init(&it, h);
        while (g_hash_table_iter_next(&it, &k, &v)) {
            Bucket *b = v;
            if (b->count <= 0) continue;
            if (tf.any) {
                TVal kv;
                key_tval(b->key, &kv);
                if (!term_filter_ok(&tf, &kv)) continue;
            }
            total += b->count;
            if (b->count >= minDoc) g_ptr_array_add(list, b);
        }
        if (ippFast) total = ippTotal;
        // The overlay changing the key or the metric field: the counting pass and terms_card read the segments' values,
        // so the order comes from each bucket's own metric, which run_metric works out with the overlay
        int ovOrder = 0;
        for (int si = 0; o.metricOp && si < ctx->nsr && !ovOrder; si++) {
            GPtrArray *a, *b;
            if (field) {
                ov_ids(ctx->srs[si].ov, field, &a, &b);
                ovOrder = a || b;
            }
            if (mfield && !ovOrder) {
                ov_ids(ctx->srs[si].ov, mfield, &a, &b);
                ovOrder = a || b;
            }
        }
        // A metric the counting pass doesn't keep (a cardinality, a percentile, any for the
        // ip:port and both-ip keys) is each bucket's own metric over its rows
        if (o.metricOp && list->len && !ipPortMetric && !ippCard &&
            (ovOrder || special != SPECIAL_NONE || strcmp(o.metricOp, "cardinality") == 0 || strcmp(o.metricOp, "percentiles") == 0)) {
            if (!(!ovOrder && strcmp(o.metricOp, "cardinality") == 0 && mfield && terms_card(ctx, list, field, special, mfield, parent))) {
                terms_rows(ctx, list, field, special, parent);
                rowsDone = 1;
                terms_post_metric(ctx, list, &o, subs, parent, field, special);
            }
        }
        buckets_top(list, size, &o);
    }
    int64_t inTop = 0;
    for (guint i = 0; i < list->len; i++) inTop += ((Bucket *)g_ptr_array_index(list, i))->count;

    char **simple = NULL;
    if (gordList && mfield && subs->len == 1 && strcmp(o.metricOp, "cardinality") == 0) {
        // the order's distinct counts are the only sub agg, and exact
        simple = calloc(list->len + 1, sizeof(char *));
        for (guint i = 0; i < list->len; i++) {
            CBuf sb = {0};
            cb_str(&sb, subs->child->key, subs->child->keyLen);
            cb_printf(&sb, ":{\"value\":%lld}", (long long)((Bucket *)g_ptr_array_index(list, i))->metric);
            simple[i] = sb.p;
        }
    }
    if (!simple && subs && subs->len && !rowsDone && !prow && special == SPECIAL_NONE && ctx->aggDepth == 1 && !ctx->inTask &&
        !getenv("ARKSTORE_NO_NESTED")) simple = terms_nested_subs(ctx, list, field, subs, parent);
    if (!simple) simple = subs && subs->len && !rowsDone ? terms_simple_subs(ctx, list, field, special, subs, parent, prow) : NULL;
    // ip:port buckets keep simple sub metrics while their rows are found
    SSubs ipss;
    int ipSimple = !simple && !rowsDone && (special == SPECIAL_IP_PORT || special == SPECIAL_IP_PORT_U) && list->len &&
                   ssubs_parse(ctx, subs, parent, &ipss);
    if (ipSimple) terms_rows_ex(ctx, list, field, special, parent, &ipss);
    else if (subs && subs->len && !rowsDone && !simple) terms_rows(ctx, list, field, special, parent);
    // metric subs from each bucket's rows, the overlay never changes them here
    CBuf *mrows = !simple && !ipSimple && metrics_ok(ctx, subs) ? metrics_rows_all(ctx, subs, list) : NULL;

    SubTask *subt = !simple && !ipSimple && !mrows && subs && subs->len ? subs_parallel(ctx, subs, parent, list, field, special) : NULL;
    cb_printf(out, "{\"doc_count_error_upper_bound\":0,\"sum_other_doc_count\":%lld,\"buckets\":[", (long long)(total - inTop));
    for (guint i = 0; i < list->len && ctx_live(ctx); i++) {
        Bucket *b = g_ptr_array_index(list, i);
        if (i) cb_putc(out, ',');
        TVal kv;
        key_tval(b->key, &kv);
        cb_puts(out, "{\"key\":");
        tval_json(&kv, out);
        if (kv.t == 'B') cb_printf(out, ",\"key_as_string\":\"%s\"", kv.i ? "true" : "false");
        cb_printf(out, ",\"doc_count\":%lld", (long long)b->count);
        if (simple) {
            if (simple[i] && simple[i][0]) {
                cb_putc(out, ',');
                cb_puts(out, simple[i]);
            }
        } else if (ipSimple) {
            cb_putc(out, ',');
            ssubs_json(&ipss, b->acc, out);
        } else if (mrows) {
            cb_putc(out, ',');
            if (mrows[i].len) cb_putn(out, mrows[i].p, mrows[i].len);
        } else if (subs && subs->len) {
            CBuf sb = {0};
            if (subt) {
                sb = subt[i].out;
                subt[i].out.p = NULL;
            } else bucket_subs(ctx, subs, parent, b, field, special, &sb);
            // run_aggs writes {...}, the bucket wants its members
            if (sb.len > 2) {
                cb_putc(out, ',');
                cb_putn(out, sb.p + 1, sb.len - 2);
            }
            free(sb.p);
        }
        cb_putc(out, '}');
    }
    metrics_rows_free(mrows, list->len);
    if (subt) {
        for (guint i = 0; i < list->len; i++) free(subt[i].out.p);
        free(subt);
    }
    if (simple) {
        for (guint i = 0; i < list->len; i++) free(simple[i]);
        free(simple);
    }
    cb_puts(out, "]}");
    g_ptr_array_free(list, TRUE);
    g_hash_table_destroy(h);
    term_filter_free(&tf);
}
/******************************************************************************/
// Histograms
// A single valued column whose codes never go up from one row to the next, as lastPacket's do: rows are written newest
// first. Checked once a column.
LOCAL int col_sorted_desc(Seg *s, Col *c)
{
    int st = __atomic_load_n(&c->sortDesc, __ATOMIC_ACQUIRE);
    if (st) return st == 1;
    st = 1;
    if (c->flags & CF_MULTI) st = 2;
    for (uint32_t r = 1, prev = s->rows ? (uint32_t)bp_get(c->codes, c->w, 0) : 0; st == 1 && r < s->rows; r++) {
        uint32_t code = (uint32_t)bp_get(c->codes, c->w, r);
        if (code > prev) st = 2;
        prev = code;
    }
    __atomic_store_n(&c->sortDesc, st, __ATOMIC_RELEASE);
    return st == 1;
}
LOCAL int64_t floor_div(int64_t a, int64_t b)
{
    int64_t q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0))) q--;
    return q;
}
// a histogram's interval number for v, wide so a value and offset far apart can't overflow
LOCAL __int128 hist_k(int64_t v, int64_t off, int64_t iv)
{
    __int128 a = (__int128)v - off, q = a / iv;
    if (a % iv != 0 && a < 0) q--;
    return q;
}
// the bucket key of interval number k, held to int64
LOCAL int64_t hist_key(__int128 k, int64_t off, int64_t iv)
{
    __int128 x = k * iv + off;
    return x > INT64_MAX ? INT64_MAX : x < INT64_MIN ? INT64_MIN : (int64_t)x;
}
#define HIST_MAX_BUCKETS 65536
#define HITS_WINDOW      2000000
LOCAL void iso_time(int64_t ms, CBuf *b)
{
    time_t t = floor_div(ms, 1000);
    struct tm tm;
    gmtime_r(&t, &tm);
    cb_printf(b, "\"%04d-%02d-%02dT%02d:%02d:%02d.%03dZ\"", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, (int)(ms - (int64_t)t * 1000));
}
// A histogram's bucket, made when a row first lands in it: past HIST_MAX_BUCKETS the search fails as it goes, like ES,
// rather than after it made them all
LOCAL Bucket *hist_bucket(Ctx *ctx, GHashTable *h, const TVal *kv)
{
    Bucket *b = bucket_get(h, tval_key(kv));
    if (g_hash_table_size(h) > HIST_MAX_BUCKETS && !ctx->err)
        ctx_error(ctx, 400, "Trying to create too many buckets. Must be less than or equal to: [%d]", HIST_MAX_BUCKETS);
    return b;
}
// Each segment's rows of each interval, for sub aggs that need them, a few segments at once
typedef struct {
    Ctx        *ctx;
    const char *field;
    Bits       *parent;
    int64_t     iv, off;
    int         first;      // the segments done now
    __int128   *k0;         // their first interval's number
    int64_t    *ns;         // how many intervals
    GArray   ***rows;       // each interval's rows
} HistRows;
LOCAL void hist_rows_seg(void *arg, int i)
{
    HistRows *w = arg;
    const int si = w->first + i;
    Ctx *ctx = w->ctx;
    Seg *s = ctx->srs[si].s;
    Col *c = seg_col(s, w->field);
    w->ns[i] = 0;
    if (!w->parent[si] || !c || !c->ndict || (ctx->cancel && __atomic_load_n(ctx->cancel, __ATOMIC_RELAXED)) ||
        !seg_load_col(s, c) || !seg_load_dict(s, c)) return;
    const __int128 k0 = hist_k(c->di[0], w->off, w->iv), n = hist_k(c->di[c->ndict - 1], w->off, w->iv) - k0 + 1;
    if (n > (1 << 20)) return;     // the footer said it had fewer
    RowVec *rv = calloc(n, sizeof(RowVec)), *cur = NULL;
    __int128 lo = 0, hi = 0;    // cur's values, a row's is mostly the last one's interval
    FOR_BITS(w->parent[si], s->rows, r) {
        const uint64_t code = bp_get(c->codes, c->w, r);
        if (!code) continue;
        const int64_t v = c->di[code - 1];
        if (!cur || v < lo || v >= hi) {
            const __int128 k = hist_k(v, w->off, w->iv);
            cur = &rv[k - k0];
            lo = k * w->iv + w->off;
            hi = lo + w->iv;
        }
        rowvec_add(cur, r);
    }
    GArray **ra = calloc(n, sizeof(GArray *));
    for (int64_t k = 0; k < (int64_t)n; k++) {
        if (!rv[k].n) continue;
        ra[k] = g_array_sized_new(FALSE, FALSE, sizeof(uint32_t), rv[k].n);
        g_array_append_vals(ra[k], rv[k].v, rv[k].n);
        free(rv[k].v);
    }
    free(rv);
    w->k0[i] = k0;
    w->ns[i] = n;
    w->rows[i] = ra;
}
// 1 when it put the rows in h's buckets, 0 for the caller to
LOCAL int hist_rows(Ctx *ctx, const char *field, Bits *parent, int64_t iv, int64_t off, GHashTable *h)
{
    if (ctx->inTask || loadThreads < 2) return 0;
    uint64_t rows = 0;
    for (int si = 0; si < ctx->nsr; si++) {
        Col *c = parent[si] ? seg_col(ctx->srs[si].s, field) : NULL;
        if (!c || !c->ndict) continue;
        if (c->type != T_INT || (c->flags & CF_MULTI) || hist_k(c->maxI, off, iv) - hist_k(c->minI, off, iv) >= (1 << 20)) return 0;
        rows += bits_count(parent[si], ctx->srs[si].s->rows);
    }
    if (rows < 100000) return 0;
    const int most = loadThreads;
    __int128 *k0 = calloc(most, sizeof(__int128));
    int64_t *ns = calloc(most, sizeof(int64_t));
    GArray ***ra = calloc(most, sizeof(GArray **));
    HistRows w = {.ctx = ctx, .field = field, .parent = parent, .iv = iv, .off = off, .k0 = k0, .ns = ns, .rows = ra};
    for (int n; w.first < ctx->nsr && ctx_live(ctx); w.first += n) {
        n = ctx->nsr - w.first < most ? ctx->nsr - w.first : most;
        par_run(hist_rows_seg, &w, n);
        for (int i = 0; i < n; i++) {
            const int si = w.first + i;
            for (int64_t k = 0; k < ns[i]; k++) {
                if (!ra[i][k]) continue;
                if (ctx->err) {
                    g_array_free(ra[i][k], TRUE);
                    continue;
                }
                TVal kv = {.t = 'N', .i = hist_key(k + k0[i], off, iv)};
                Bucket *b = hist_bucket(ctx, h, &kv);
                if (!b->rows) {
                    b->nr = ctx->nsr;
                    b->rows = g_new0(GArray *, ctx->nsr);
                }
                b->rows[si] = ra[i][k];
                b->count += ra[i][k]->len;
            }
            if (ns[i]) free(ra[i]);
            seg_done(ctx, &ctx->srs[si]);
        }
    }
    free(k0);
    free(ns);
    free(ra);
    return 1;
}
LOCAL void run_histogram(Ctx *ctx, const CJ *agg, int isDate, Bits *parent, CBuf *out)
{
    const CJ *spec = cj_get(agg, isDate ? "date_histogram" : "histogram");
    const CJ *subs = sub_aggs(agg);
    const char *field = cj_str(cj_get(spec, "field"), "");
    double interval = cj_num(cj_get(spec, "interval"), 0);
    if (!(interval > 0)) {
        ctx_error(ctx, 400, "histogram interval must be a positive number");
        return;
    }
    double offset = cj_num(cj_get(spec, "offset"), 0);
    if (!(fabs(offset) <= 9007199254740992.0) || !(interval <= 9007199254740992.0)) {
        ctx_error(ctx, 400, "histogram interval and offset must be within 2^53");
        return;
    }
    int packetRange = strcmp(field, "packetRange") == 0;
    int hasSubs = subs && subs->len;
    int intKeys = interval == floor(interval) && offset == floor(offset);
    int64_t iv = (int64_t)interval, off = (int64_t)offset;
    if (packetRange && !intKeys) {
        ctx_error(ctx, 400, "packetRange histogram interval and offset must be whole numbers");
        return;
    }

    // simple metric subs are kept while it counts
    SSubs ss;
    int ssOn = hasSubs && ssubs_parse(ctx, subs, parent, &ss);
    GHashTable *h = g_hash_table_new_full(ark_bytes_hash, g_bytes_equal, NULL, bucket_free);
    const int rowsDone = hasSubs && !ssOn && intKeys && !packetRange && hist_rows(ctx, field, parent, iv, off, h);
    for (int si = 0; !rowsDone && si < ctx->nsr && ctx_live(ctx); seg_done(ctx, &ctx->srs[si]), si++) {
        SR *sr = &ctx->srs[si];
        Seg *s = sr->s;
        if (!parent[si]) continue;
        if (ssOn) ssubs_cols(s, &ss);
        if (packetRange) {
            Col *fp = seg_col(s, "firstPacket"), *lp = seg_col(s, "lastPacket");
            if (!fp || !lp || !is_numeric(fp) || !is_numeric(lp) || !seg_load_col(s, fp) || !seg_load_col(s, lp) || !seg_load_dict(s, fp) || !seg_load_dict(s, lp)) continue;
            uint32_t polled = 0;
            FOR_BITS(parent[si], s->rows, r) {
                if (ctx->err || ((++polled & 0xfff) == 0 && !ctx_live(ctx))) continue;
                int ia, pr;
                if (!col_row(lp, r, ctx->codes, 4, &ia, &pr)) continue;
                int64_t l = lp->type == T_DBL ? (int64_t)lp->dd[ctx->codes[0]] : lp->di[ctx->codes[0]];
                int64_t f = l;
                if (col_row(fp, r, ctx->codes, 4, &ia, &pr)) f = fp->type == T_DBL ? (int64_t)fp->dd[ctx->codes[0]] : fp->di[ctx->codes[0]];
                __int128 end = hist_k(l, off, iv), start = hist_k(f, off, iv);
                if (start > end) start = end;
                // a row past the bucket limit fails the search here, before the table grows any more
                if (end - start >= HIST_MAX_BUCKETS) start = end - HIST_MAX_BUCKETS;
                for (__int128 k = start; k <= end; k++) {
                    TVal kv = {.t = 'N', .i = hist_key(k, off, iv)};
                    Bucket *b = bucket_get(h, tval_key(&kv));
                    b->count++;
                    if (ssOn) ssubs_bucket_add(&ss, b, si, r);
                    else if (hasSubs) bucket_row(b, ctx->nsr, si, r);
                }
                if (g_hash_table_size(h) > HIST_MAX_BUCKETS)
                    ctx_error(ctx, 400, "Trying to create too many buckets. Must be less than or equal to: [65536]");
            }
            continue;
        }
        Col *c = seg_col(s, field);
        if (!c) continue;
        if (!is_numeric(c)) {
            ctx_error(ctx, 400, "histogram on %s needs a number field", field);
            break;
        }
        if (!seg_load_col(s, c) || !seg_load_dict(s, c)) continue;
        if (c->ndict == 0) continue;
        // integer keys: the slot of a value is its interval number from the segment's lowest, the dictionary is sorted
        if (intKeys && c->type == T_INT) {
            __int128 k0 = hist_k(c->di[0], off, iv), kN = hist_k(c->di[c->ndict - 1], off, iv);
            if (kN - k0 < (1 << 20)) {
                Bucket **slot = calloc(kN - k0 + 1, sizeof(Bucket *));
                const uint32_t *dc = !hasSubs && !(c->flags & CF_MULTI) && bits_full(parent[si], s->rows) ? col_doc_counts(s, c) : NULL;
                for (uint32_t code = 0; dc && code < c->ndict && !ctx->err; code++) {
                    if (!dc[code]) continue;
                    int64_t sk = (int64_t)(hist_k(c->di[code], off, iv) - k0);
                    Bucket *b = slot[sk];
                    if (!b) {
                        TVal kv = {.t = 'N', .i = hist_key(sk + k0, off, iv)};
                        b = slot[sk] = hist_bucket(ctx, h, &kv);
                    }
                    b->count += dc[code];
                }
                // ranges when the slots are few next to the rows, else row by row
                if (!dc && !hasSubs && (uint64_t)(kN - k0 + 1) * 16 < bits_count(parent[si], s->rows) && col_sorted_desc(s, c)) {
                    // the rows are in the column's order, lastPacket's, so each slot's rows are one range
                    for (uint32_t lo = 0; lo < s->rows && ctx_live(ctx);) {
                        uint64_t code = bp_get(c->codes, c->w, lo);
                        if (!code) break;   // the missing ones are last
                        int64_t sk = (int64_t)(hist_k(c->di[code - 1], off, iv) - k0);
                        int64_t lb = hist_key(sk + k0, off, iv);
                        // the slot's lowest code, then the first row below it, galloping from where it is: slots are short
                        uint32_t top = (uint32_t)code - 1, step = 1;
                        while (step <= top && c->di[top - step] >= lb) step *= 2;
                        uint32_t cl = step <= top ? top - step + 1 : 0, ch = top - step / 2;
                        while (cl < ch) {
                            uint32_t m = cl + (ch - cl) / 2;
                            if (c->di[m] >= lb) ch = m;
                            else cl = m + 1;
                        }
                        uint32_t gs = 1;
                        while (lo + gs < s->rows && bp_get(c->codes, c->w, lo + gs) >= (uint64_t)cl + 1) gs *= 2;
                        uint32_t rl = lo + gs / 2 + 1, rh = lo + gs < s->rows ? lo + gs : s->rows;
                        while (rl < rh) {
                            uint32_t m = rl + (rh - rl) / 2;
                            if (bp_get(c->codes, c->w, m) >= (uint64_t)cl + 1) rl = m + 1;
                            else rh = m;
                        }
                        uint64_t n = bits_count_range(parent[si], s->rows, lo, rl);
                        if (n) {
                            Bucket *b = slot[sk];
                            if (!b) {
                                TVal kv = {.t = 'N', .i = hist_key(sk + k0, off, iv)};
                                b = slot[sk] = hist_bucket(ctx, h, &kv);
                            }
                            b->count += n;
                        }
                        lo = rl;
                    }
                } else if (!dc) FOR_BITS(parent[si], s->rows, r) {
                    // FOR_BITS is nested loops, a failed or cancelled search skips the rest of the rows
                    if (ctx->err || ((r & 0xfff) == 0 && !ctx_live(ctx))) continue;
                    int ia, pr;
                    uint32_t n = col_row(c, r, ctx->codes, MAX_ROW_VALUES, &ia, &pr);
                    for (uint32_t k = 0; k < n; k++) {
                        int64_t sk = (int64_t)(hist_k(c->di[ctx->codes[k]], off, iv) - k0);
                        int dup = 0;
                        for (uint32_t j = 0; j < k && !dup; j++)
                            dup = (int64_t)(hist_k(c->di[ctx->codes[j]], off, iv) - k0) == sk;
                        if (dup) continue;
                        Bucket *b = slot[sk];
                        if (!b) {
                            TVal kv = {.t = 'N', .i = hist_key(sk + k0, off, iv)};
                            b = slot[sk] = hist_bucket(ctx, h, &kv);
                        }
                        b->count++;
                        if (ssOn) ssubs_bucket_add(&ss, b, si, r);
                        else if (hasSubs) bucket_row(b, ctx->nsr, si, r);
                    }
                }
                free(slot);
                continue;
            }
        }
        // each code's bucket
        int64_t *bk = malloc(sizeof(int64_t) * c->ndict);
        double *bkd = intKeys ? NULL : malloc(sizeof(double) * c->ndict);
        for (uint32_t code = 0; code < c->ndict; code++) {
            if (intKeys) {
                double xd = c->type == T_DBL ? floor(c->dd[code]) : 0;
                int64_t x = c->type != T_DBL ? c->di[code] : xd >= 9.2e18 ? INT64_MAX : xd <= -9.2e18 ? INT64_MIN : (int64_t)xd;
                bk[code] = hist_key(hist_k(x, off, iv), off, iv);
            } else {
                double x = c->type == T_DBL ? c->dd[code] : (double)c->di[code];
                bkd[code] = floor((x - offset) / interval) * interval + offset;
            }
        }
        // each code's bucket, made when a row first has the code; sorted codes, so a code's bucket is its neighbor's
        // unless the key changes
        Bucket **codeBucket = calloc(c->ndict, sizeof(Bucket *));
        FOR_BITS(parent[si], s->rows, r) {
            if (ctx->err || ((r & 0xfff) == 0 && !ctx_live(ctx))) continue;
            int ia, pr;
            uint32_t n = col_row(c, r, ctx->codes, MAX_ROW_VALUES, &ia, &pr);
            for (uint32_t k = 0; k < n; k++) {
                uint32_t code = ctx->codes[k];
                if (!codeBucket[code]) {
                    if (code && codeBucket[code - 1] && (intKeys ? bk[code] == bk[code - 1] : bkd[code] == bkd[code - 1])) {
                        codeBucket[code] = codeBucket[code - 1];
                    } else {
                        TVal kv;
                        if (intKeys) kv = (TVal){.t = 'N', .i = bk[code]};
                        else kv = (TVal){.t = 'D', .d = bkd[code]};
                        codeBucket[code] = hist_bucket(ctx, h, &kv);
                    }
                }
                Bucket *b = codeBucket[code];
                int dup = 0;
                for (uint32_t j = 0; j < k && !dup; j++)
                    dup = codeBucket[ctx->codes[j]] == b;
                if (dup) continue;
                b->count++;
                if (ssOn) ssubs_bucket_add(&ss, b, si, r);
                else if (hasSubs) bucket_row(b, ctx->nsr, si, r);
            }
        }
        free(codeBucket);
        free(bk);
        free(bkd);
    }

    // in key order
    GPtrArray *list = g_ptr_array_new();
    GHashTableIter it;
    gpointer k, v;
    g_hash_table_iter_init(&it, h);
    while (g_hash_table_iter_next(&it, &k, &v))
        if (((Bucket *)v)->count) g_ptr_array_add(list, v);
    Order o = {"_key", 0, NULL, 0, 0, {{0, 0}}, 0, ""};
    pthread_mutex_lock(&bucketSortLock);
    sortOrder = &o;
    qsort(list->pdata, list->len, sizeof(gpointer), qs_bucket);
    pthread_mutex_unlock(&bucketSortLock);
    if (list->len > 65536) {
        ctx_error(ctx, 400, "Trying to create too many buckets. Must be less than or equal to: [65536]");
    }

    CBuf *mrows = !ssOn && metrics_ok(ctx, subs) ? metrics_rows_all(ctx, subs, list) : NULL;
    cb_puts(out, "{\"buckets\":[");
    Bits *bb = calloc(ctx->nsr ? ctx->nsr : 1, sizeof(Bits));
    for (guint i = 0; i < list->len && ctx_live(ctx); i++) {
        Bucket *b = g_ptr_array_index(list, i);
        TVal kv;
        key_tval(b->key, &kv);
        double key = kv.t == 'D' ? kv.d : (double)kv.i;
        if (i) cb_putc(out, ',');
        cb_puts(out, "{\"key\":");
        tval_json(&kv, out);
        if (isDate) {
            cb_puts(out, ",\"key_as_string\":");
            iso_time((int64_t)key, out);
        }
        cb_printf(out, ",\"doc_count\":%lld", (long long)b->count);
        if (ssOn) {
            cb_putc(out, ',');
            ssubs_json(&ss, b->acc, out);
        } else if (mrows) {
            cb_putc(out, ',');
            if (mrows[i].len) cb_putn(out, mrows[i].p, mrows[i].len);
        } else if (subs && subs->len) {
            for (int si = 0; si < ctx->nsr; si++)
                bb[si] = parent[si] ? rows_bits(b->rows ? b->rows[si] : NULL, ctx->srs[si].s->rows) : NULL;
            CBuf sb = {0};
            run_aggs(ctx, subs, bb, &sb);
            if (sb.len > 2) {
                cb_putc(out, ',');
                cb_putn(out, sb.p + 1, sb.len - 2);
            }
            free(sb.p);
            for (int si = 0; si < ctx->nsr; si++) free(bb[si]);
        }
        cb_putc(out, '}');
    }
    metrics_rows_free(mrows, list->len);
    free(bb);
    cb_puts(out, "]}");
    g_ptr_array_free(list, TRUE);
    g_hash_table_destroy(h);
}
/******************************************************************************/
LOCAL void run_filter(Ctx *ctx, const CJ *agg, Bits *parent, CBuf *out)
{
    const CJ *filter = cj_get(agg, "filter");
    Bits *bb = calloc(ctx->nsr ? ctx->nsr : 1, sizeof(Bits));
    uint64_t count = 0;
    for (int si = 0; si < ctx->nsr && ctx_live(ctx); seg_done(ctx, &ctx->srs[si]), si++) {
        if (!parent[si]) continue;
        SR *sr = &ctx->srs[si];
        bb[si] = eval(ctx, sr, filter);
        uint32_t rows = sr->s->rows;
        size_t plo = BITS_LO(parent[si], rows), phi = BITS_HI(parent[si], rows);
        for (size_t w = 0; w < nwords(rows); w++) bb[si][w] = w >= plo && w < phi ? bb[si][w] & parent[si][w] : 0;
        bits_narrow(bb[si], rows);
        count += bits_count(bb[si], sr->s->rows);
    }
    cb_printf(out, "{\"doc_count\":%llu", (unsigned long long)count);
    const CJ *subs = sub_aggs(agg);
    if (subs && subs->len) {
        CBuf sb = {0};
        run_aggs(ctx, subs, bb, &sb);
        if (sb.len > 2) {
            cb_putc(out, ',');
            cb_putn(out, sb.p + 1, sb.len - 2);
        }
        free(sb.p);
    }
    cb_putc(out, '}');
    for (int si = 0; si < ctx->nsr; si++) free(bb[si]);
    free(bb);
}
/******************************************************************************/
// A bucket's metric sub aggs from its rows lists, instead of a bitmap per segment that each metric scans whole. 1 when
// the subs are all metrics and no searched doc is overlaid.
LOCAL int metrics_ok(Ctx *ctx, const CJ *subs)
{
    if (!subs || subs->type != CJ_OBJ || !subs->len) return 0;
    for (const CJ *a = subs->child; a; a = a->next)
        if (!metric_op(a) || a->len != 1) return 0;
    for (int si = 0; si < ctx->nsr; si++)
        if (ctx->srs[si].ov && g_hash_table_size(ctx->srs[si].ov->fields)) return 0;
    return 1;
}
LOCAL void metric_rows(Ctx *ctx, const char *op, const CJ *spec, GArray **rows, int nr, CBuf *out)
{
    const char *field = cj_str(cj_get(spec, "field"), NULL);
    if (strcmp(op, "percentiles") == 0 && rows) {
        // a big bucket by counts, a small one's values are fewer to select from than codes to sort
        uint64_t n = 0;
        for (int si = 0; si < nr; si++) n += rows[si] ? rows[si]->len : 0;
        if (n >= 65536 && metric_percentiles(ctx, field, spec, NULL, rows, nr, out)) return;
    }
    int card = strcmp(op, "cardinality") == 0;
    HSet set = {0};
    MetricAcc m = {0};
    if (strcmp(op, "percentiles") == 0) m.values = g_array_new(FALSE, FALSE, sizeof(double));
    for (int si = 0; field && si < ctx->nsr && si < nr; si++) {
        GArray *ra = rows ? rows[si] : NULL;
        if (!ra || !ra->len) continue;
        Seg *sg = ctx->srs[si].s;
        Col *c = seg_col(sg, field);
        if (!c || !seg_load_col(sg, c) || !seg_load_dict(sg, c)) continue;
        const uint32_t *rr = (const uint32_t *)ra->data;
        int fast = !card && !(c->flags & CF_MULTI) && (c->type == T_INT || c->type == T_DBL);
        // each code hashed once a segment, when the rows are enough to pay for the bitmap
        uint64_t *seen = card && (uint64_t)ra->len * 16 >= c->ndict ? calloc((c->ndict + 63) / 64 + 1, sizeof(uint64_t)) : NULL;
        for (guint i = 0; i < ra->len; i++) {
            uint32_t r = rr[i];
            if (fast) {
                uint64_t code = bp_get(c->codes, c->w, r);
                if (!code) continue;
                double d = c->type == T_DBL ? c->dd[code - 1] : (double)c->di[code - 1];
                if (m.count == 0 || d < m.min) m.min = d;
                if (m.count == 0 || d > m.max) m.max = d;
                m.sum += d;
                m.count++;
                if (m.values) g_array_append_val(m.values, d);
                continue;
            }
            int ia, pr;
            uint32_t n = col_row(c, r, ctx->codes, MAX_ROW_VALUES, &ia, &pr);
            for (uint32_t k = 0; k < n; k++) {
                if (!card) {
                    metric_add(&m, sg, c, ctx->codes[k]);
                    continue;
                }
                uint32_t code = ctx->codes[k];
                if (seen) {
                    if (seen[code >> 6] & (1ULL << (code & 63))) continue;
                    seen[code >> 6] |= 1ULL << (code & 63);
                }
                TVal v;
                tval(sg, c, code, &v);
                hset_add(&set, tval_hash(&v));
            }
        }
        free(seen);
    }
    if (card) {
        cb_printf(out, "{\"value\":%llu}", (unsigned long long)set.n);
        free(set.k);
        return;
    }
    metric_out(op, spec, &m, out);
}
// A segment's rows' sum, min, max and count of a one value integer field
typedef struct {
    Ctx        *ctx;
    const char *field;
    GArray    **rows;
    MetricAcc  *acc;    // each segment's
} AccWork;
LOCAL void acc_seg(void *arg, int si)
{
    AccWork *w = arg;
    GArray *ra = w->rows[si];
    Seg *sg = w->ctx->srs[si].s;
    Col *c = seg_col(sg, w->field);
    if (!ra || !ra->len || !c || !seg_load_col(sg, c) || !seg_load_dict(sg, c)) return;
    const uint32_t *rr = (const uint32_t *)ra->data;
    uint64_t count = 0;
    uint32_t lo = UINT32_MAX, hi = 0;
    double sum = 0;
    for (guint i = 0; i < ra->len; i++) {
        const uint32_t code = (uint32_t)bp_get(c->codes, c->w, rr[i]);
        if (!code) continue;
        // the dictionary is sorted, the lowest and highest codes have the min and max
        if (code < lo) lo = code;
        if (code > hi) hi = code;
        sum += (double)c->di[code - 1];
        count++;
    }
    if (count) w->acc[si] = (MetricAcc){.sum = sum, .min = (double)c->di[lo - 1], .max = (double)c->di[hi - 1], .count = count};
}
// 0 when it's another kind of field, or few rows
LOCAL int metric_rows_acc(Ctx *ctx, const char *field, GArray **rows, int nr, MetricAcc *m)
{
    uint64_t n = 0;
    if (!field || !rows) return 0;
    for (int si = 0; si < ctx->nsr && si < nr; si++) {
        Col *c = seg_col(ctx->srs[si].s, field);
        if (c && (c->type != T_INT || (c->flags & CF_MULTI))) return 0;
        n += rows[si] ? rows[si]->len : 0;
    }
    if (n < 1024) return 0;
    nr = nr < ctx->nsr ? nr : ctx->nsr;
    AccWork w = {ctx, field, rows, calloc(nr, sizeof(MetricAcc))};
    if (n >= PAR_ROWS) par_run(acc_seg, &w, nr);
    else for (int si = 0; si < nr; si++) acc_seg(&w, si);
    for (int si = 0; si < nr; si++) metric_join(m, &w.acc[si]);
    free(w.acc);
    return 1;
}
// The members run_aggs would write for metric subs, from a bucket's rows
LOCAL void metrics_rows_out(Ctx *ctx, const CJ *subs, GArray **rows, int nr, CBuf *out)
{
    int first = 1;
    const char *accField = NULL;    // the field acc is of
    MetricAcc acc = {0};
    for (const CJ *a = subs->child; a && ctx_live(ctx); a = a->next) {
        if (!first) cb_putc(out, ',');
        first = 0;
        cb_str(out, a->key, a->keyLen);
        cb_putc(out, ':');
        const char *mop = metric_op(a);
        const CJ *spec = cj_get(a, mop);
        if (strcmp(mop, "percentiles") != 0 && strcmp(mop, "cardinality") != 0) {
            // a box plot's min, max, avg and count are all of one field
            const char *f = cj_str(cj_get(spec, "field"), NULL);
            if (f && (!accField || strcmp(f, accField) != 0)) {
                acc = (MetricAcc){0};
                accField = metric_rows_acc(ctx, f, rows, nr, &acc) ? f : NULL;
            }
            if (f && accField) {
                metric_out(mop, spec, &acc, out);
                continue;
            }
        }
        metric_rows(ctx, mop, spec, rows, nr, out);
    }
}
// Each bucket's, by several threads that take the next bucket until there are none
typedef struct {
    Ctx            *ctx;
    const CJ       *subs;
    GPtrArray      *list;
    CBuf           *out;
    int             next;
    pthread_mutex_t lock;   // ctx's error
} MetricWork;
LOCAL void metric_work(void *arg, int thread)
{
    (void)thread;
    MetricWork *w = arg;
    Ctx c;
    ctx_fork(&c, w->ctx, &w->lock);
    int i;
    while ((i = __atomic_fetch_add(&w->next, 1, __ATOMIC_RELAXED)) < (int)w->list->len && ctx_live(&c)) {
        const Bucket *b = g_ptr_array_index(w->list, i);
        metrics_rows_out(&c, w->subs, b->rows, b->nr, &w->out[i]);
    }
    ctx_join(&c, w->ctx, &w->lock);
}
// The members of each of list's buckets, metrics_rows_free'd by the caller
LOCAL CBuf *metrics_rows_all(Ctx *ctx, const CJ *subs, GPtrArray *list)
{
    CBuf *out = calloc(list->len + 1, sizeof(CBuf));
    if (!ctx_live(ctx)) return out;
    MetricWork w = {.ctx = ctx, .subs = subs, .list = list, .out = out, .lock = PTHREAD_MUTEX_INITIALIZER};
    uint64_t rows = 0;
    for (guint i = 0; i < list->len; i++) rows += ((Bucket *)g_ptr_array_index(list, i))->count;
    par_run(metric_work, &w, rows < 100000 ? 1 : (int)list->len < loadThreads ? (int)list->len : loadThreads);
    return out;
}
LOCAL void metrics_rows_free(CBuf *out, guint n)
{
    for (guint i = 0; out && i < n; i++) free(out[i].p);
    free(out);
}
LOCAL void run_aggs(Ctx *ctx, const CJ *aggs, Bits *parent, CBuf *out)
{
    run_aggs_hint(ctx, aggs, parent, NULL, out);
}
LOCAL void run_agg(Ctx *ctx, const CJ *a, Bits *parent, GArray **hint, CBuf *out)
{
    const char *mop = metric_op(a);
    if (mop) run_metric(ctx, mop, cj_get(a, mop), parent, out);
    else if (cj_get(a, "terms")) {
        ctx->subRows = hint;
        run_terms(ctx, a, parent, out);
        ctx->subRows = NULL;
    }
    else if (cj_get(a, "date_histogram")) run_histogram(ctx, a, 1, parent, out);
    else if (cj_get(a, "histogram")) run_histogram(ctx, a, 0, parent, out);
    else if (cj_get(a, "filter")) run_filter(ctx, a, parent, out);
    else {
        ctx_error(ctx, 400, "unsupported aggregation %.*s", (int)a->keyLen, a->key);
        cb_puts(out, "null");
    }
}
// hint, when given, is each segment's rows of parent as a sorted list
LOCAL void run_aggs_hint(Ctx *ctx, const CJ *aggs, Bits *parent, GArray **hint, CBuf *out)
{
    ctx->aggDepth++;
    cb_putc(out, '{');
    int first = 1;
    for (const CJ *a = aggs && aggs->type == CJ_OBJ ? aggs->child : NULL; a && ctx_live(ctx); a = a->next) {
        if (!first) cb_putc(out, ',');
        first = 0;
        cb_str(out, a->key, a->keyLen);
        cb_putc(out, ':');
        run_agg(ctx, a, parent, hint, out);
    }
    cb_putc(out, '}');
    ctx->aggDepth--;
}

/******************************************************************************/
// Result cache: a search's answer by its request and the exact segments and overlays it read. Segment files never
// change and an overlay is replaced whenever its catalog changes, so an entry never goes stale, it just stops being
// asked for once capture adds a segment, a merge replaces some or the viewer tags a session.
/******************************************************************************/
typedef struct {
    char   *key;
    char   *out;
    size_t  outLen;
    GList  *link;
} CacheEnt;
static pthread_mutex_t cacheLock = PTHREAD_MUTEX_INITIALIZER;
static GHashTable     *cacheTable;
static GQueue          cacheLru = G_QUEUE_INIT;    // newest first
static size_t          cacheBytes;
static size_t          cacheMax = 256 * 1024 * 1024;
static CacheCounts     cacheCounts;

LOCAL void cache_drop(CacheEnt *e)
{
    g_hash_table_remove(cacheTable, e->key);
    g_queue_delete_link(&cacheLru, e->link);
    cacheBytes -= e->outLen + strlen(e->key);
    free(e->key);
    free(e->out);
    free(e);
}
LOCAL void cache_trim()
{
    while (cacheBytes > cacheMax && cacheLru.tail) {
        cache_drop(cacheLru.tail->data);
        cacheCounts.evictions++;
    }
}
// A copy of the cached answer or NULL
LOCAL char *cache_get(const char *key, size_t *outLen)
{
    char *ret = NULL;
    pthread_mutex_lock(&cacheLock);
    CacheEnt *e = cacheTable ? g_hash_table_lookup(cacheTable, key) : NULL;
    if (e) {
        g_queue_unlink(&cacheLru, e->link);
        g_queue_push_head_link(&cacheLru, e->link);
        ret = malloc(e->outLen + 1);
        memcpy(ret, e->out, e->outLen + 1);
        *outLen = e->outLen;
        cacheCounts.hits++;
    } else {
        cacheCounts.misses++;
    }
    pthread_mutex_unlock(&cacheLock);
    return ret;
}
LOCAL void cache_put(char *key, const char *out, size_t outLen)
{
    size_t size = outLen + strlen(key);
    pthread_mutex_lock(&cacheLock);
    if (!cacheTable) cacheTable = g_hash_table_new(ark_str_hash, g_str_equal);
    // one answer may take at most an eighth of the cache
    if (size > cacheMax / 8 || g_hash_table_contains(cacheTable, key)) {
        pthread_mutex_unlock(&cacheLock);
        free(key);
        return;
    }
    CacheEnt *e = malloc(sizeof(CacheEnt));
    e->key = key;
    e->out = malloc(outLen + 1);
    memcpy(e->out, out, outLen);
    e->out[outLen] = 0;
    e->outLen = outLen;
    g_queue_push_head(&cacheLru, e);
    e->link = cacheLru.head;
    g_hash_table_insert(cacheTable, e->key, e);
    cacheBytes += size;
    cache_trim();
    pthread_mutex_unlock(&cacheLock);
}
LOCAL void part_clear();
// Empties the caches, the field types changed
void arkstore_search_cache_clear()
{
    pthread_mutex_lock(&cacheLock);
    while (cacheLru.tail) cache_drop(cacheLru.tail->data);
    pthread_mutex_unlock(&cacheLock);
    pthread_mutex_lock(&filtLock);
    while (filtLru.tail) filt_drop(filtLru.tail->data);
    pthread_mutex_unlock(&filtLock);
    part_clear();
}
// The most bytes the cache keeps, 0 turns it off. Also empties it, a new field type changes the answers.
void arkstore_search_cache(size_t maxBytes)
{
    pthread_mutex_lock(&cacheLock);
    cacheMax = maxBytes;
    while (cacheLru.tail) cache_drop(cacheLru.tail->data);
    pthread_mutex_unlock(&cacheLock);
}

/******************************************************************************/
// Search
/******************************************************************************/
LOCAL void ctx_snap(Ctx *ctx, const CJ *indices);
LOCAL int ctx_open(Ctx *ctx, ArkstoreDb *db, const CJ *indices)
{
    ctx->db = db;
    ctx->codes = malloc(sizeof(uint32_t) * MAX_ROW_VALUES);
    ctx->codes2 = malloc(sizeof(uint32_t) * MAX_ROW_VALUES);
    ctx_snap(ctx, indices);
    return ctx_live(ctx);
}
// The searched indices' segments as they are now, each held until ctx_unsnap
LOCAL void ctx_snap(Ctx *ctx, const CJ *indices)
{
    ArkstoreDb *db = ctx->db;
    ctx->use = arkstore_use_begin();
    ctx->snaps = g_ptr_array_new();
    ctx->ovs = g_ptr_array_new();
    ctx->ixs = g_ptr_array_new();
    GArray *srs = g_array_new(FALSE, FALSE, sizeof(SR));
    for (const CJ *i = indices && indices->type == CJ_ARR ? indices->child : NULL; i; i = i->next) {
        if (i->type != CJ_STR) continue;
        char *err = NULL;
        Index *ix = db_index(db, i->s, 0, &err);
        if (!ix) {
            // a missing index is no docs, like ES with ignore_unavailable; one that is there but won't open is an error
            if (arkstore_index_exists(db, i->s)) ctx_error(ctx, 500, "%s", err);
            free(err);
            continue;
        }
        Ov *ov = NULL;
        int stale = 0;
        GPtrArray *segs = index_snapshot_ov(db, ix, &ov, !ctx->staleOv, &stale, &err);
        if (stale) ctx->ovWasStale = 1;
        if (!segs) {
            ctx_error(ctx, 500, "%s", err);
            free(err);
            index_unref(ix);
            continue;
        }
        g_ptr_array_add(ctx->snaps, segs);
        g_ptr_array_add(ctx->ovs, ov);
        ctx->missing += __atomic_load_n(&ix->missing, __ATOMIC_ACQUIRE);
        // a segment in another format (one from before a format change, say) would leave its sessions out without a
        // word, so the search fails instead; a damaged one, or one that didn't open for now, is a failed shard
        int notSegs = __atomic_load_n(&ix->notSegs, __ATOMIC_ACQUIRE);
        if (notSegs)
            ctx_error(ctx, 500, "%s: %d of its segments aren't arkstore format 01 segments, arkstoretool verify lists them", ix->name, notSegs);
        const char *name = arena_strndup(&ctx->a, ix->name, strlen(ix->name));
        for (guint k = 0; k < segs->len; k++) {
            SR sr = {g_ptr_array_index(segs, k), ov, name, ix};
            __atomic_add_fetch(&sr.s->searches, 1, __ATOMIC_SEQ_CST);
            g_array_append_val(srs, sr);
        }
        g_ptr_array_add(ctx->ixs, ix);
    }
    ctx->nsr = srs->len;
    ctx->srs = (SR *)g_array_free(srs, FALSE);
}
LOCAL void ctx_unsnap(Ctx *ctx)
{
    if (!ctx->snaps) return;
    for (int si = 0; si < ctx->nsr; si++) __atomic_sub_fetch(&ctx->srs[si].s->searches, 1, __ATOMIC_SEQ_CST);
    arkstore_use_end(ctx->use);
    for (guint i = 0; i < ctx->snaps->len; i++)
        snapshot_free(g_ptr_array_index(ctx->snaps, i), g_ptr_array_index(ctx->ovs, i));
    g_ptr_array_free(ctx->snaps, TRUE);
    g_ptr_array_free(ctx->ovs, TRUE);
    for (guint i = 0; i < ctx->ixs->len; i++)
        index_unref(g_ptr_array_index(ctx->ixs, i));
    g_ptr_array_free(ctx->ixs, TRUE);
    g_free(ctx->srs);
    ctx->srs = NULL;
    ctx->nsr = 0;
    // counted again by the next ctx_snap, a search that waited for admission would report them twice
    ctx->missing = 0;
    ctx->snaps = ctx->ovs = ctx->ixs = NULL;
}
/******************************************************************************/
// Admission: searches run together while the columns held, and those the searches running have still to decompress, fit in
// the column cache; the rest wait their turn in order, without their segments. A search's turn starts with a new look at
// what it needs, the ones before it may have loaded most of that. When it doesn't fit the columns none of the running
// searches uses make room. One that reads more than the cache is big: it runs alone and frees each segment's columns
// as it finishes with it (seg_done) instead of keeping every segment's until it ends. So a year's search needs about the
// cache, however many segments it reads, and searches running together can't keep the cache from ever evicting, which a
// dashboard's steady stream of them otherwise does.
/******************************************************************************/
static pthread_mutex_t admitLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  admitCond = PTHREAD_COND_INITIALIZER;
static size_t          admitBytes;      // the running searches' estimates
static int             admitRunning;
static size_t          admitPeak;       // the most the columns held can come to once those have loaded theirs
static uint64_t        admitDone;       // searches finished, so a waiting one knows to look again
static uint64_t        admitNext, admitServing;   // tickets, first come first served
LOCAL void query_leaves(const CJ *node, GPtrArray *out);
LOCAL char leaf_state(SR *sr, const CJ *node);
LOCAL int plan_norm(const CJ *node, const char **st, CBuf *b);
typedef struct PartPlan PartPlan;
LOCAL GArray *plan_some(Ctx *ctx, const PartPlan *plan, const CJ *aggs, GHashTable *fields);
LOCAL void plan_some_need(const GArray *some, Seg *s, ColNeed *need, GHashTable *seen);
// The segments sorted_hits could read for the first k hits, 1 each, freed by the caller. The segments every row of matches
// hold k hits for sure once they have k rows, then those starting after the last value of these are left out.
LOCAL char *sort_reads(Ctx *ctx, const CJ *query, const GPtrArray *leaves, const SortKey *key, int64_t k)
{
    char *reads = calloc(ctx->nsr ? ctx->nsr : 1, 1);
    char *st = g_malloc(leaves->len + 1);
    char *all = calloc(ctx->nsr ? ctx->nsr : 1, 1);
    GArray *order = g_array_new(FALSE, FALSE, sizeof(SortSeg));
    for (int si = 0; si < ctx->nsr; si++) {
        SR *sr = &ctx->srs[si];
        for (guint i = 0; i < leaves->len; i++) st[i] = leaf_state(sr, g_ptr_array_index(leaves, i));
        CBuf b = {0};
        const char *sp = st;
        int r = plan_norm(query, &sp, &b);
        free(b.p);
        if (r == 0) continue;
        const Col *c = seg_col(sr->s, key->field);
        all[si] = r > 0 && c && !(c->flags & CF_MULTI) && c->nvals == sr->s->rows && !(sr->ov && g_hash_table_size(sr->ov->deleted));
        SortSeg ss = sort_seg(sr->s, si, key);
        g_array_append_val(order, ss);
    }
    g_array_sort_with_data(order, sort_seg_cmp, GINT_TO_POINTER(key->desc));
    int64_t sure = 0;
    TVal last = {0};
    for (guint o = 0; o < order->len; o++) {
        const SortSeg *ss = &g_array_index(order, SortSeg, o);
        if (ss->known && sure >= k && sort_cmp(&last, &ss->first, key->desc) < 0) break;
        reads[ss->si] = 1;
        if (!ss->known || !all[ss->si] || sure >= k) continue;
        if (!sure || sort_cmp(&last, &ss->last, key->desc) < 0) last = ss->last;
        sure += ctx->srs[ss->si].s->rows;
    }
    g_array_free(order, TRUE);
    free(all);
    g_free(st);
    return reads;
}
LOCAL ColNeed ctx_estimate(Ctx *ctx, const CJ *query, const CJ *aggs, const PartPlan *plan, const SortKey *keys, int nkeys, int64_t k)
{
    size_t budget = arkstore_col_budget();
    ColNeed est = {0};
    GPtrArray *leaves = g_ptr_array_new();
    query_leaves(query, leaves);
    GHashTable *fields = g_hash_table_new(ark_str_hash, g_str_equal), *seen = g_hash_table_new(NULL, NULL);
    GArray *some = plan_some(ctx, plan, aggs, fields);
    char *reads = nkeys && k > 0 ? sort_reads(ctx, query, leaves, &keys[0], k) : NULL;
    if (g_hash_table_remove(fields, "packetRange")) {
        g_hash_table_add(fields, "firstPacket");
        g_hash_table_add(fields, "lastPacket");
    }
    for (int si = 0; si < ctx->nsr && est.reads <= budget; si++) {
        Seg *sg = ctx->srs[si].s;
        if (ctx->need && !ctx->need[si]) continue;
        g_hash_table_remove_all(seen);
        for (guint i = 0; i < leaves->len; i++) {
            const CJ *node = g_ptr_array_index(leaves, i);
            const char *field = cj_str(cj_get(node, "field"), NULL);
            const char *op = cj_str(cj_get(node, "op"), NULL);
            if (!field || !op || strcmp(op, "lookup") == 0) continue;
            const char *col = query_field(sg, field, op);
            char *base = col ? NULL : g_strndup(field, strlen(field) - 6);
            Col *c = seg_col(sg, col ? col : base);
            g_free(base);
            if (!c || g_hash_table_contains(seen, c)) continue;
            // a range over all or none of a column is settled from its min and max, a value not in the dictionary from
            // it: neither loads the codes
            int numRange = strcmp(op, "range") == 0 && c->ndict && (c->type == T_INT || c->type == T_DBL);
            if (numRange || strcmp(op, "eq") == 0 || strcmp(op, "in") == 0) {
                Ctx dummy;
                memset(&dummy, 0, sizeof(dummy));
                Matcher m;
                int built = build_matcher(&dummy, sg, c, op, cj_get(node, "value"), &m);
                int skip = built && (m_empty(&m, c->ndict) || m_all_rows(&m, sg, c));
                free(m.set);
                free(dummy.err);
                if (skip) continue;
                if (!numRange) {
                    // the dictionary is loaded now, the codes are what's left
                    col_need(&est, sg, c, seen);
                    continue;
                }
            }
            col_need(&est, sg, c, seen);
        }
        GHashTableIter it;
        gpointer f;
        g_hash_table_iter_init(&it, fields);
        while (g_hash_table_iter_next(&it, &f, NULL)) col_need(&est, sg, seg_col(sg, f), seen);
        plan_some_need(some, sg, &est, seen);
        for (int i = 0; reads && reads[si] && i < nkeys; i++) col_need(&est, sg, seg_col(sg, keys[i].field), seen);
    }
    free(reads);
    g_array_free(some, TRUE);
    g_ptr_array_free(leaves, TRUE);
    g_hash_table_destroy(fields);
    g_hash_table_destroy(seen);
    return est;
}
// What a search asks to be admitted with
typedef struct {
    const CJ      *indices, *query, *aggs;
    const SortKey *keys;
    int            nkeys;
    int64_t        k;
    const PartPlan *plan;                       // NULL, or the one that does some of aggs
    int          (*look)(Ctx *ctx, void *arg);  // finds what's kept for it, 0 when no segment has to be read
    void          *arg;
} AdmitReq;
// Looks and estimates, 0 when it has nothing to read
LOCAL int admit_look(Ctx *ctx, const AdmitReq *q, size_t *est)
{
    if (!ctx_live(ctx) || !q->look(ctx, q->arg)) return 0;
    ColNeed n = ctx_estimate(ctx, q->query, q->aggs, q->plan, q->keys, q->nkeys, q->k);
    size_t budget = arkstore_col_budget();
    ctx->big = budget && n.reads > budget;
    *est = ctx->big ? budget : n.loads;
    return 1;
}
// Under admitLock. A running search's columns move from its estimate to the ones held as it loads them, so both added up
// count them twice: the peak only goes up by a new search's estimate, and down once the two together are less
LOCAL size_t admit_peak()
{
    size_t held = arkstore_col_bytes();
    if (held + admitBytes < admitPeak) admitPeak = held + admitBytes;
    if (held > admitPeak) admitPeak = held;
    return admitPeak;
}
// Columns evicted while searches run weren't theirs, so what the columns can come to is that much less
LOCAL void admit_freed(size_t n)
{
    if (!n) return;
    pthread_mutex_lock(&admitLock);
    admitPeak = admitPeak > n ? admitPeak - n : 0;
    pthread_mutex_unlock(&admitLock);
}
// Has looked when it returns, whatever the answer. 1 when admitted, with *est what it took; 0 when it has nothing to read,
// there is no limit, or it was cancelled waiting
LOCAL int ctx_admit(Ctx *ctx, const AdmitReq *q, size_t *est)
{
    size_t budget = arkstore_col_budget();
    uint64_t done = __atomic_load_n(&admitDone, __ATOMIC_ACQUIRE);
    if (!admit_look(ctx, q, est) || !budget) return 0;
    struct timespec ts;
    int reads = 1, trimmed = 0;
    pthread_mutex_lock(&admitLock);
    uint64_t ticket = admitNext++;
    for (;;) {
        // a search cancelled while it waited still takes its turn, so the ones after it move up
        if (ticket == admitServing) {
            if (!ctx_live(ctx)) break;
            if (done != admitDone || (!trimmed && !ctx->snaps && admitRunning && admit_peak() + *est > budget)) {
                done = admitDone;
                trimmed = 0;
                pthread_mutex_unlock(&admitLock);
                if (!ctx->snaps) ctx_snap(ctx, q->indices);
                reads = admit_look(ctx, q, est);
                pthread_mutex_lock(&admitLock);
                if (!reads) break;
            }
            if (admit_peak() + *est <= budget) break;
            if (!admitRunning) {
                // nothing runs, so no search holds a segment: the cache makes room, this one's own segments too
                pthread_mutex_unlock(&admitLock);
                ctx_unsnap(ctx);
                arkstore_trim_to(ctx->db, budget - *est);
                pthread_mutex_lock(&admitLock);
                break;
            }
            if (!trimmed) {
                // the columns none of the running searches uses can go, one try for each that finishes. Its own segments
                // are held, so those it is about to use stay. A big one waits to be alone
                trimmed = 1;
                const size_t held = arkstore_col_bytes(), over = admit_peak() + *est - budget;
                if (!ctx->big) {
                    pthread_mutex_unlock(&admitLock);
                    admit_freed(arkstore_trim_to(ctx->db, held > over ? held - over : 0));
                    pthread_mutex_lock(&admitLock);
                    continue;
                }
            }
        }
        if (ctx->snaps) {
            // waits without its segments, so the searches running can free the ones they're done with
            pthread_mutex_unlock(&admitLock);
            ctx_unsnap(ctx);
            pthread_mutex_lock(&admitLock);
            continue;
        }
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_nsec += 20 * 1000000;
        if (ts.tv_nsec >= 1000000000) {
            ts.tv_sec++;
            ts.tv_nsec -= 1000000000;
        }
        pthread_cond_timedwait(&admitCond, &admitLock, &ts);
    }
    admitServing++;
    int admitted = reads && ctx_live(ctx);
    if (admitted) {
        admitPeak = admit_peak() + *est;
        admitBytes += *est;
        admitRunning++;
    }
    pthread_cond_broadcast(&admitCond);
    pthread_mutex_unlock(&admitLock);
    if (admitted && !ctx->snaps) {
        // there may be other segments now
        ctx_snap(ctx, q->indices);
        q->look(ctx, q->arg);
    }
    return admitted;
}
LOCAL void ctx_admit_done(size_t est)
{
    pthread_mutex_lock(&admitLock);
    admitBytes -= est;
    admitRunning--;
    __atomic_add_fetch(&admitDone, 1, __ATOMIC_RELEASE);
    pthread_cond_broadcast(&admitCond);
    pthread_mutex_unlock(&admitLock);
}
/******************************************************************************/
// Segment cache: what each segment adds to an aggregation, the count and metrics of every value, kept so a later search only
// works out the segments it hasn't seen and adds the rest up. New sessions make a whole answer's cache entry useless but
// not these, so a year asked again costs today's segments. Every value is kept, not a segment's top ones, so the sums are
// exact. The segments of indices with nothing from the last day are also kept added up, a roll-up, so a year isn't 365
// lists to merge each time. Keyed by the segment, its overlay's generation, the aggregation without its names, size and
// order, and the query with what the segment settles by itself taken out: a time range covering the whole segment is no
// range, so "the last year" finds its entries though it moves each second.
// A terms with a terms under it is answered from the top down: its values as above, then for each of the ones shown the
// values under it, which are parts too, a segment's of one value each. So a list that changes a little only works out the
// values new to it.
// A percentile keeps how many sessions have each value of its field: under a terms like the terms above, and in a histogram
// for every bucket, all of them are shown.
// Other aggregations, and those on fields the viewer changed, other than as the terms key, are left to run_aggs.
/******************************************************************************/
#define OLD_MS 86400000LL
enum { PART_COUNT, PART_TERMS, PART_HIST, PART_METRIC, PART_CARD, PART_PCT };
typedef struct {
    char      *key;
    GList     *link;
    int        refs;       // the cache's and each search's using it, under partLock
    int        bad;        // a column couldn't be read, for this answer only
    size_t     bytes;
    uint32_t   n;
    uint8_t   *keys;       // terms: n of key_put's. One value may be in a segment's part twice, they are added up like
    size_t     keysLen;    //   two segments' are; in a roll-up each is there once
    int64_t   *ks;         // hist: each bucket's key. cardinality: the values' hashes, sorted. percentiles: in a hist, the
    uint32_t  *counts;     //   bucket each value is in
    double    *vals;       // n * the plan's stride of metric values. percentiles: the values, in order in their bucket
    size_t     nvals;
    MetricAcc  acc;        // metric
    uint64_t   rows;       // count: the rows that match. a cut roll-up: the sessions of the values left out, added up
    int        cut;        // a roll-up with only the top values, see part_cut
    double     bound;      // the highest place in the order of the ones left out
    int        low;        // in partLow, a search with percentiles is the only one that used it
    int64_t    used;       // when it last was, monotonic. 0 when it's the next to be dropped
} Part;
static pthread_mutex_t partLock = PTHREAD_MUTEX_INITIALIZER;
static GHashTable     *partTable;
static GQueue          partLru = G_QUEUE_INIT;    // newest first
static GQueue          partLow = G_QUEUE_INIT;    // the same for the low ones
static size_t          partBytes;
static size_t          partMax = 256 * 1024 * 1024;
static CacheCounts     partCounts;

LOCAL Part *part_new()
{
    Part *p = calloc(1, sizeof(Part));
    p->refs = 1;
    return p;
}
LOCAL void part_unref_locked(Part *p)
{
    if (--p->refs) return;
    free(p->key);
    free(p->keys);
    free(p->ks);
    free(p->counts);
    free(p->vals);
    free(p);
}
LOCAL void part_unref(Part *p)
{
    if (!p) return;
    pthread_mutex_lock(&partLock);
    part_unref_locked(p);
    pthread_mutex_unlock(&partLock);
}
LOCAL void part_drop(Part *p)
{
    g_hash_table_remove(partTable, p->key);
    g_queue_delete_link(p->low ? &partLow : &partLru, p->link);
    p->link = NULL;
    partBytes -= p->bytes;
    part_unref_locked(p);
}
// Percentiles keep a lot, so they don't push out what other searches still use: for them only what has been idle this long
// is dropped, and each other's
#define PART_IDLE_US (600 * 1000000LL)
// The next to drop for a part, NULL when there's none
LOCAL Part *part_oldest(int low)
{
    Part *l = partLow.tail ? partLow.tail->data : NULL, *p = partLru.tail ? partLru.tail->data : NULL;
    const int64_t idle = g_get_monotonic_time() - PART_IDLE_US;
    if (p && p->used < idle && (!l || p->used <= l->used)) return p;
    return l || low ? l : p;
}
// A ref to the kept one, or NULL
LOCAL Part *part_get(Ctx *ctx, const char *key, int low)
{
    pthread_mutex_lock(&partLock);
    Part *p = partTable ? g_hash_table_lookup(partTable, key) : NULL;
    if (p) {
        p->refs++;
        p->used = g_get_monotonic_time();
        g_queue_unlink(p->low ? &partLow : &partLru, p->link);
        p->low &= low;
        g_queue_push_head_link(p->low ? &partLow : &partLru, p->link);
    }
    pthread_mutex_unlock(&partLock);
    if (p) ctx->partHits++;
    else ctx->partMisses++;
    return p;
}
// Next to be dropped
LOCAL void part_last(Part *p)
{
    pthread_mutex_lock(&partLock);
    if (p->link) {
        GQueue *q = p->low ? &partLow : &partLru;
        p->used = 0;
        g_queue_unlink(q, p->link);
        g_queue_push_tail_link(q, p->link);
    }
    pthread_mutex_unlock(&partLock);
}
LOCAL void part_forget(Part *p)
{
    pthread_mutex_lock(&partLock);
    if (p->link) part_drop(p);
    pthread_mutex_unlock(&partLock);
}
LOCAL size_t part_bytes(const Part *p)
{
    return p->keysLen + (size_t)p->n * ((p->ks ? 8 : 0) + (p->counts ? 4 : 0)) + p->nvals * 8;
}
// Keeps p, the caller's ref stays its own. Takes key. kept, when given, is what its aggregation has put already: with
// millions of values a segment its parts would push out every other search's, and each other before they're used again
LOCAL void part_put(Part *p, char *key, size_t *kept, int low)
{
    // and what malloc and the table add, most are small
    p->bytes = sizeof(Part) + strlen(key) + 160 + part_bytes(p);
    pthread_mutex_lock(&partLock);
    if (!partTable) partTable = g_hash_table_new(ark_str_hash, g_str_equal);
    // one may take at most a quarter of the cache
    if (p->bytes + (kept ? *kept : 0) > partMax / 4 || g_hash_table_contains(partTable, key)) {
        pthread_mutex_unlock(&partLock);
        free(key);
        return;
    }
    Part *old;
    while (partBytes + p->bytes > partMax && (old = part_oldest(low))) {
        part_drop(old);
        partCounts.evictions++;
    }
    if (partBytes + p->bytes > partMax) {
        pthread_mutex_unlock(&partLock);
        free(key);
        return;
    }
    if (kept) *kept += p->bytes;
    p->key = key;
    p->refs++;
    p->low = low;
    p->used = g_get_monotonic_time();
    GQueue *q = low ? &partLow : &partLru;
    g_queue_push_head(q, p);
    p->link = q->head;
    g_hash_table_insert(partTable, p->key, p);
    partBytes += p->bytes;
    pthread_mutex_unlock(&partLock);
}
LOCAL void part_clear()
{
    pthread_mutex_lock(&partLock);
    while (partLru.tail) part_drop(partLru.tail->data);
    while (partLow.tail) part_drop(partLow.tail->data);
    pthread_mutex_unlock(&partLock);
}
// The most bytes the segment cache keeps, 0 turns it off. Also empties it, a new field type changes the answers.
void arkstore_segment_cache(size_t maxBytes)
{
    __atomic_store_n(&partMax, maxBytes, __ATOMIC_RELAXED);
    part_clear();
}
/******************************************************************************/
// A terms key as bytes, the same for the same value in every segment: its length, 7 bits a byte, then a type and the
// value. An ipv4 address is its 4 bytes, most are.
static const uint8_t v4Prefix[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
LOCAL void key_put(CBuf *b, char type, const void *p, size_t n)
{
    size_t len = n + 1;
    for (; len >= 0x80; len >>= 7) cb_putc(b, (char)(len | 0x80));
    cb_putc(b, (char)len);
    cb_putc(b, type);
    cb_putn(b, p, n);
}
// The type's place, *len its and the value's length
LOCAL const uint8_t *key_get(const uint8_t *p, size_t *len)
{
    size_t n = 0;
    int shift = 0;
    for (; *p & 0x80; p++, shift += 7) n |= (size_t)(*p & 0x7f) << shift;
    *len = n | (size_t)*p << shift;
    return p + 1;
}
LOCAL void key_put_ip(CBuf *b, const uint8_t *ip)
{
    if (memcmp(ip, v4Prefix, 12) == 0) key_put(b, '4', ip + 12, 4);
    else key_put(b, 'I', ip, 16);
}
LOCAL void key_put_tval(CBuf *b, const TVal *v)
{
    if (v->t == 'S') key_put(b, 'S', v->s, v->len);
    else if (v->t == 'I') key_put_ip(b, v->ip);
    else if (v->t == 'D' && fabs(v->d) < 9.2e18 && v->d == (double)(int64_t)v->d) {
        // a whole double is the integer, as in tval_key
        int64_t i = (int64_t)v->d;
        key_put(b, 'N', &i, 8);
    } else if (v->t == 'D') key_put(b, 'D', &v->d, 8);
    else key_put(b, v->t, &v->i, 8);
}
// An ip and port, 'p' with ipv4's 4 bytes and 'q' with 16
LOCAL void key_put_pair(CBuf *b, const uint8_t *ip, int64_t port)
{
    uint8_t k[24];
    int v4 = memcmp(ip, v4Prefix, 12) == 0, n = v4 ? 4 : 16;
    memcpy(k, v4 ? ip + 12 : ip, n);
    memcpy(k + n, &port, 8);
    // little endian, a port is its low two bytes
    int small = port >= 0 && port < 65536;
    key_put(b, v4 ? (small ? 'p' : 'P') : (small ? 'q' : 'Q'), k, n + (small ? 2 : 8));
}
// The value of a key_put, an ip:port's is its text in kb
LOCAL void key_out(const uint8_t *p, size_t len, int special, CBuf *kb, TVal *v)
{
    memset(v, 0, sizeof(*v));
    v->t = p[0];
    const uint8_t *d = p + 1;
    switch (v->t) {
    case 'S': v->s = (const char *)d; v->len = len - 1; return;
    case '4': v->t = 'I'; memcpy(v->ip, v4Prefix, 12); memcpy(v->ip + 12, d, 4); return;
    case 'I': memcpy(v->ip, d, 16); return;
    case 'D': memcpy(&v->d, d, 8); return;
    case 'p': case 'P': case 'q': case 'Q': {
        uint8_t ip[16];
        int n = v->t == 'p' || v->t == 'P' ? 4 : 16;
        memcpy(ip, v4Prefix, 12);
        memcpy(ip + 16 - n, d, n);
        int64_t port = 0;
        memcpy(&port, d + n, len - 1 - n);
        char text[64];
        ip_format(ip, text, sizeof(text));
        kb->len = 0;
        cb_puts(kb, text);
        cb_putc(kb, special == SPECIAL_IP_PORT_U ? '_' : strchr(text, ':') ? '.' : ':');
        cb_int(kb, port);
        v->t = 'S';
        v->s = kb->p;
        v->len = kb->len;
        return;
    }
    default: memcpy(&v->i, d, 8); v->d = v->i;
    }
}
/******************************************************************************/
// One aggregation the segment cache can answer, or the count of the matching sessions
#define NEST_AGGS 8
typedef struct {
    const CJ   *agg;
    int         kind;
    char       *key;        // what a part depends on besides the segment and query
    const char *fields[2];  // terms and cardinality: the field, both ips, or an ip and its port. percentiles in a hist: the
                            //   hist's, and the percentiles'
    int         special;
    const char *mop;        // metric
    int         low;        // it's a percentiles or has some under it, see part_oldest
    int         end;        // -1 a min, 1 a max
    const CJ   *spec;
    int64_t     iv, off;    // hist
    int         isDate, packetRange;
    SSubs       ss;         // the metric sub aggs, their values are at slot[] of a bucket's stride. An avg is a sum and a
    int         slot[32];   //   count, a min or max of no values is NaN
    int         stride;
    int64_t     size, minDoc;
    Order       o;
    int         om;         // the sub agg it's ordered by, or -1
    TermFilter  tf;
    Part      **parts;      // each segment's, NULL for one with nothing or in the roll-up
    size_t      kept;       // bytes of them this search put in the cache
    Part       *roll;       // the old segments' added up
    char       *rollKey;
    char       *cutKey;     // a cut roll-up's, which is for one order. NULL when it can't be one
    const CJ   *nest[NEST_AGGS];    // the terms and percentiles under it, a hist has only percentiles
    int         nnest;
    CJ         *of[NEST_AGGS];      // the metrics of a percentiles' field, worked out from its values
    int         histAt;     // a hist: the plan's a[] with its first percentiles. those: the one with the hist
    GPtrArray  *top;        // a terms with some: its buckets once they're known, and the sessions of the values left out
    int64_t     other;
    PartPlan   *under[NEST_AGGS];   // each nest for each of them, from its a[underAt]
    int         underAt;
    char       *path;       // under others: their fields and values, part of the key
} PartAgg;
typedef struct {
    char *text;             // the query for a segment as a part's key has it, NULL when nothing can match
} PartQuery;
// The buckets a plan's aggregations are under, one each
typedef struct PartLevel {
    const char       *field;
    GBytes          **val;      // the buckets' keys
    uint32_t         *parent;   // the one of up each is under
    struct PartLevel *up;       // the plan above has it
} PartLevel;
struct PartPlan {
    PartLevel  *lev;        // NULL for the search's own aggregations
    size_t      kept;       // under others: bytes of the parts this search put in the cache, all of them count as one
    size_t      keptRolls;  //   aggregation's, and of the roll-ups
    int         na;
    PartAgg     *a;
    int         nsr;
    PartQuery  **q;          // each segment's
    GHashTable *qs;         // how its ranges settled -> PartQuery
    char      **segKey;     // each segment's end of its parts' keys, NULL when nothing can match
    uint8_t    *old;        // in the roll-up
    int         nold;
    uint8_t    *need;       // a segment's rows are needed
};

LOCAL int plan_agg(Ctx *ctx, const CJ *agg, PartAgg *d, int64_t room);
LOCAL int plan_ov(Ctx *ctx, const char *field)
{
    for (int si = 0; si < ctx->nsr; si++) {
        GPtrArray *a, *b;
        ov_ids(ctx->srs[si].ov, field, &a, &b);
        if (a || b) return 1;
    }
    return 0;
}
// Every searched segment's column of field is missing or one of type, and the viewer changed none of it
LOCAL int plan_type_ok(Ctx *ctx, const char *field, int type, int multi)
{
    for (int si = 0; si < ctx->nsr; si++) {
        Col *c = seg_col(ctx->srs[si].s, field);
        if (c && (c->type != type || (!multi && (c->flags & CF_MULTI)))) return 0;
    }
    return !plan_ov(ctx, field);
}
// With one value a session
LOCAL int plan_col_ok(Ctx *ctx, const char *field, int type) { return plan_type_ok(ctx, field, type, 0); }
// A field whose values can have others under them, or be under one: each is found by its code in every segment
LOCAL int plan_nest_ok(Ctx *ctx, const char *field)
{
    for (int si = 0; si < ctx->nsr; si++) {
        const Col *c = seg_col(ctx->srs[si].s, field);
        if (c && c->type == T_RAW) return 0;
    }
    return !plan_ov(ctx, field);
}
#define NEST_MAX 1024       // values with others under them, each has a part in every segment
#define PCT_HIST_ROWS 4096  // sessions the buckets of a histogram with percentiles have on average, or more
#define PCT_HIST_FEW 250000 // or this many in all, with which either is quick
// An order's keys, 1 when one is a's or a value of it
LOCAL int order_has(const CJ *order, const CJ *a)
{
    if (!order) return 0;
    for (const CJ *o = order->type == CJ_ARR || order->type == CJ_OBJ ? order->child : NULL; o; o = o->next) {
        if (order->type == CJ_ARR) {
            if (order_has(o, a)) return 1;
        } else if (o->keyLen >= a->keyLen && memcmp(o->key, a->key, a->keyLen) == 0) return 1;
    }
    return 0;
}
LOCAL CJ *sub_list(Ctx *ctx)
{
    CJ *l = arena_alloc(&ctx->a, sizeof(CJ));
    memset(l, 0, sizeof(CJ));
    l->type = CJ_OBJ;
    return l;
}
LOCAL void sub_add(Ctx *ctx, CJ *l, const CJ *a)
{
    CJ *copy = arena_alloc(&ctx->a, sizeof(CJ)), **tail = &l->child;
    *copy = *a;
    copy->next = NULL;
    while (*tail) tail = &(*tail)->next;
    *tail = copy;
    l->len++;
}
// Takes the terms and percentiles out of a terms' sub aggregations, and the percentiles out of a histogram's, what's left
// goes to *subs. 0 when there's one that can't be under it
LOCAL int plan_nest(Ctx *ctx, PartAgg *d, const CJ *spec, const CJ **subs, int64_t room)
{
    CJ *metrics = sub_list(ctx);
    const int terms = d->kind == PART_TERMS;
    for (const CJ *a = (*subs)->child; a; a = a->next) {
        const char *op = metric_op(a);
        if (a->type == CJ_OBJ && ((terms && cj_get(a, "terms")) || (op && a->len == 1 && strcmp(op, "percentiles") == 0))) {
            if (d->nnest == NEST_AGGS) return 0;
            d->nest[d->nnest++] = a;
        }
    }
    if (!d->nnest) return 1;
    for (const CJ *a = (*subs)->child; a; a = a->next) {
        const char *op = metric_op(a);
        int k = 0;
        while (k < d->nnest && d->nest[k] != a) k++;
        if (k < d->nnest) continue;
        const char *f = op && a->len == 1 && sm_op(op) >= 0 ? cj_str(cj_get(cj_get(a, op), "field"), NULL) : NULL;
        for (k = 0; f && k < d->nnest; k++)
            if (strcmp(f, cj_str(cj_get(cj_get(d->nest[k], "percentiles"), "field"), "")) == 0) break;
        if (!f || k == d->nnest || order_has(cj_get(spec, "order"), a)) {
            sub_add(ctx, metrics, a);
            continue;
        }
        if (!d->of[k]) d->of[k] = sub_list(ctx);
        sub_add(ctx, d->of[k], a);
    }
    *subs = metrics;
    const int64_t size = cj_int(cj_get(spec, "size"), 10);
    if (terms && (d->special != SPECIAL_NONE || size > room || !plan_nest_ok(ctx, d->fields[0]))) return 0;
    if (!terms && !d->packetRange && !plan_col_ok(ctx, d->fields[0], T_INT)) return 0;
    if (!terms) {
        // in small ones most sessions have a value of their own, adding up what's kept takes longer than counting again
        double buckets = 0, rows = 0;
        for (int si = 0; si < ctx->nsr; si++) {
            const Col *c = seg_col(ctx->srs[si].s, d->packetRange ? "lastPacket" : d->fields[0]);
            if (!c || !c->ndict) continue;
            buckets += ((double)c->maxI - (double)c->minI) / d->iv + 1;
            rows += ctx->srs[si].s->rows;
        }
        if (rows > PCT_HIST_FEW && rows < buckets * PCT_HIST_ROWS) return 0;
    }
    for (int i = 0; i < d->nnest; i++) {
        PartAgg in = {0};
        if (!plan_agg(ctx, d->nest[i], &in, size > 1 ? room / size : room)) return 0;
        d->low |= in.low;
        const int fits = in.kind == PART_PCT || (in.kind == PART_TERMS && in.special == SPECIAL_NONE && plan_nest_ok(ctx, in.fields[0]));
        free(in.key);
        term_filter_free(&in.tf);
        if (!fits) return 0;
    }
    return 1;
}
// 1 when the segment cache can answer the aggregation, d is filled in. room is how many values may have others under them,
// 0 for none
LOCAL int plan_agg(Ctx *ctx, const CJ *agg, PartAgg *d, int64_t room)
{
    if (agg->type != CJ_OBJ) return 0;
    CBuf kb = {0};
    const char *mop = metric_op(agg);
    const CJ *subs = sub_aggs(agg);
    d->agg = agg;
    d->om = -1;
    if (mop) {
        d->spec = cj_get(agg, mop);
        const char *f = cj_str(cj_get(d->spec, "field"), NULL);
        if (!f) return 0;
        d->mop = mop;
        d->fields[0] = f;
        if (strcmp(mop, "percentiles") == 0) {
            d->kind = PART_PCT;
            d->low = 1;
            if (!plan_col_ok(ctx, f, T_INT)) return 0;
            cb_puts(&kb, "pct ");
        } else if (strcmp(mop, "cardinality") == 0) {
            d->kind = PART_CARD;
            for (int si = 0; si < ctx->nsr; si++) {
                Col *c = seg_col(ctx->srs[si].s, f);
                if (c && c->type == T_RAW) return 0;
            }
            if (plan_ov(ctx, f)) return 0;
            cb_puts(&kb, "card ");
        } else {
            d->kind = PART_METRIC;
            if (!plan_type_ok(ctx, f, T_INT, 1)) return 0;
            // a min or max doesn't add up the sum, and has nothing from a segment that can't have it (plan_ends)
            d->end = strcmp(mop, "min") == 0 ? -1 : strcmp(mop, "max") == 0;
            cb_puts(&kb, d->end < 0 ? "min " : d->end ? "max " : "metric ");
        }
        cb_str(&kb, f, strlen(f));
        cb_putc(&kb, 0);
        d->key = kb.p;
        return 1;
    }
    const CJ *spec;
    if ((spec = cj_get(agg, "terms"))) {
        d->kind = PART_TERMS;
        const char *sp = cj_str(cj_get(spec, "_special"), NULL);
        d->special = !sp ? SPECIAL_NONE : strcmp(sp, "ipBoth") == 0 ? SPECIAL_IP_BOTH : strcmp(sp, "ipPortU") == 0 ? SPECIAL_IP_PORT_U : SPECIAL_IP_PORT;
        if (d->special == SPECIAL_NONE) {
            const char *f = cj_str(cj_get(spec, "field"), NULL);
            size_t fl = f ? strlen(f) : 0;
            if (!f || (fl > 6 && strcmp(f + fl - 6, "Tokens") == 0)) return 0;
            for (int si = 0; si < ctx->nsr; si++) {
                Col *c = seg_col(ctx->srs[si].s, f);
                if (c && c->type == T_RAW) return 0;
            }
            d->fields[0] = f;
        } else if (d->special == SPECIAL_IP_BOTH) {
            d->fields[0] = "source.ip";
            d->fields[1] = "destination.ip";
            for (int si = 0; si < ctx->nsr; si++)
                for (int f = 0; f < 2; f++) {
                    Col *c = seg_col(ctx->srs[si].s, d->fields[f]);
                    if (c && c->type != T_IP) return 0;
                }
            if (plan_ov(ctx, "source.ip") || plan_ov(ctx, "destination.ip")) return 0;
        } else {
            d->fields[0] = "destination.ip";
            d->fields[1] = "destination.port";
            if (!plan_col_ok(ctx, "destination.ip", T_IP) || !plan_col_ok(ctx, "destination.port", T_INT)) return 0;
        }
        cb_puts(&kb, d->special == SPECIAL_NONE ? "terms " : d->special == SPECIAL_IP_BOTH ? "ipBoth " : "ipPort ");
        cb_str(&kb, d->fields[0], strlen(d->fields[0]));
    } else if ((spec = cj_get(agg, "histogram")) || (spec = cj_get(agg, "date_histogram"))) {
        d->kind = PART_HIST;
        d->isDate = cj_get(agg, "histogram") == NULL;
        const char *f = cj_str(cj_get(spec, "field"), "");
        double iv = cj_num(cj_get(spec, "interval"), 0), off = cj_num(cj_get(spec, "offset"), 0);
        // run_histogram has the errors and the fractions
        if (!(iv >= 1) || !(iv <= 9007199254740992.0) || !(fabs(off) <= 9007199254740992.0) || iv != floor(iv) || off != floor(off)) return 0;
        d->iv = (int64_t)iv;
        d->off = (int64_t)off;
        d->fields[0] = f;
        d->packetRange = strcmp(f, "packetRange") == 0;
        if (d->packetRange) {
            if (!plan_col_ok(ctx, "firstPacket", T_INT) || !plan_col_ok(ctx, "lastPacket", T_INT)) return 0;
            for (int si = 0; si < ctx->nsr; si++) {
                Col *fp = seg_col(ctx->srs[si].s, "firstPacket"), *lp = seg_col(ctx->srs[si].s, "lastPacket");
                if (!fp || !lp || !fp->ndict || !lp->ndict) continue;
                int64_t lo = fp->minI < lp->minI ? fp->minI : lp->minI;
                if (hist_k(lp->maxI, d->off, d->iv) - hist_k(lo, d->off, d->iv) >= HIST_MAX_BUCKETS * 4) return 0;
            }
        } else if (!plan_type_ok(ctx, f, T_INT, 1)) return 0;
        cb_printf(&kb, "hist %lld %lld ", (long long)d->iv, (long long)d->off);
        cb_str(&kb, f, strlen(f));
    } else return 0;
    if (subs && subs->len && (room || d->kind == PART_HIST) && !plan_nest(ctx, d, spec, &subs, room)) goto no;
    if (subs && subs->len) {
        if (!ssubs_ops(subs, &d->ss)) goto no;
        for (int m = 0; m < d->ss.nm; m++) {
            if (!plan_col_ok(ctx, d->ss.mf[m], T_INT)) goto no;
            d->slot[m] = d->stride;
            d->stride += d->ss.ops[m] == SM_AVG ? 2 : 1;
            cb_printf(&kb, " %d ", d->ss.ops[m]);
            cb_str(&kb, d->ss.mf[m], strlen(d->ss.mf[m]));
        }
    }
    if (d->kind == PART_TERMS) {
        d->size = cj_int(cj_get(spec, "size"), 10);
        if (d->size < 1) d->size = 1;
        d->minDoc = cj_int(cj_get(spec, "min_doc_count"), 1);
        parse_order(cj_get(spec, "order"), &d->o, subs);
        d->o.textKeys = d->special != SPECIAL_NONE;
        if (d->o.badKey) goto no;
        if (d->o.metricOp) {
            char name[256];
            g_strlcpy(name, d->o.orderKey, sizeof(name));
            char *br = strchr(name, '[');
            if (br) *br = 0;
            int m = 0;
            for (const CJ *s = subs->child; s; s = s->next, m++)
                if (s == cj_get(subs, name)) d->om = m;
            if (d->om < 0) goto no;
        }
        term_filter_init(&d->tf, spec, ctx);
    }
    cb_putc(&kb, 0);
    d->key = kb.p;
    return 1;
no:
    free(kb.p);
    return 0;
}
/******************************************************************************/
// How one of query_leaves' settles for a segment, from its column's min and max: '1' every row matches, '0' none, or '-'
LOCAL char leaf_state(SR *sr, const CJ *node)
{
    const char *f = cj_str(cj_get(node, "field"), NULL);
    if (!f || strcmp(cj_str(cj_get(node, "op"), ""), "range") != 0) return '-';
    Col *c = seg_col(sr->s, f);
    GPtrArray *a, *b;
    ov_ids(sr->ov, f, &a, &b);
    int r = !c || a || b ? -1 : range_settled(c, cj_get(node, "value"));
    if (r == 0) return '0';
    return r == 1 && !(c->flags & CF_MULTI) && c->nvals == sr->s->rows ? '1' : '-';
}
// The query with its settled ranges taken out, st has each of query_leaves' as '1' every row, '0' none or '-'.
// 1 when every row matches, 0 when none can, -1 when b has what's left
LOCAL int plan_norm(const CJ *node, const char **st, CBuf *b)
{
    if (!node || node->type != CJ_OBJ || cj_get(node, "all")) return 1;
    if (cj_get(node, "none")) return 0;
    const CJ *x;
    int isAnd = (x = cj_get(node, "and")) != NULL;
    if (isAnd || (x = cj_get(node, "or"))) {
        size_t at = b->len;
        int decided = 0, left = 0;
        cb_putc(b, isAnd ? '&' : '|');
        cb_putc(b, '(');
        for (const CJ *c = x->type == CJ_ARR ? x->child : NULL; c; c = c->next) {
            size_t before = b->len;
            int r = plan_norm(c, st, b);
            if (r < 0) left = 1;
            else {
                b->len = before;
                if (r != isAnd) decided = 1;
            }
        }
        if (decided || !left) {
            b->len = at;
            return decided ? !isAnd : isAnd;
        }
        cb_putc(b, ')');
        return -1;
    }
    if ((x = cj_get(node, "not"))) {
        size_t at = b->len;
        cb_putc(b, '!');
        int r = plan_norm(x, st, b);
        if (r < 0) return -1;
        b->len = at;
        return !r;
    }
    if (cj_get(node, "field") && cj_get(node, "op")) {
        char s = *(*st)++;
        if (s != '-') return s == '1';
    }
    cb_cj(b, node);
    return -1;
}
LOCAL void plan_query_free(gpointer p)
{
    PartQuery *q = p;
    free(q->text);
    free(q);
}
LOCAL char *plan_seg_key(Ctx *ctx, const PartPlan *plan, int si)
{
    SR *sr = &ctx->srs[si];
    int ov = sr->ov && (g_hash_table_size(sr->ov->fields) || g_hash_table_size(sr->ov->deleted));
    CBuf b = {0};
    cb_printf(&b, "%p\t%s\t%s\t%llu\t%d\t%s", (void *)ctx->db, sr->index, sr->s->name, (unsigned long long)(ov ? sr->ov->gen : 0),
              ctx->withDeleted, plan->q[si]->text);
    cb_putc(&b, 0);
    return b.p;
}
// A thousand values under others are looked up in every segment, so this is only a join
LOCAL char *plan_key(const PartAgg *d, const char *of)
{
    const size_t n = strlen(d->key), m = strlen(of);
    char *key = malloc(n + m + 2);
    memcpy(key, d->key, n);
    key[n] = '\t';
    memcpy(key + n + 1, of, m + 1);
    return key;
}
LOCAL char *plan_part_key(const PartPlan *plan, const PartAgg *d, int si) { return plan_key(d, plan->segKey[si]); }
// Lets go of what plan_look found
LOCAL void plan_forget(PartPlan *plan)
{
    for (int i = 0; i < plan->na; i++) {
        PartAgg *d = &plan->a[i];
        for (int si = 0; si < plan->nsr; si++) part_unref(d->parts[si]);
        free(d->parts);
        part_unref(d->roll);
        free(d->rollKey);
        free(d->cutKey);
        d->parts = NULL;
        d->roll = NULL;
        d->rollKey = d->cutKey = NULL;
    }
    for (int si = 0; plan->segKey && si < plan->nsr; si++) free(plan->segKey[si]);
    free(plan->segKey);
    plan->segKey = NULL;
    free(plan->q);
    free(plan->old);
    free(plan->need);
    if (plan->qs) g_hash_table_destroy(plan->qs);
    plan->q = NULL;
    plan->old = plan->need = NULL;
    plan->qs = NULL;
    plan->nsr = plan->nold = 0;
}
// Finds what's kept for the searched segments, and which segments' rows are needed for the rest
LOCAL void plan_look(Ctx *ctx, PartPlan *plan, const CJ *query)
{
    int n = plan->nsr = ctx->nsr;
    plan->q = calloc(n, sizeof(PartQuery *));
    plan->segKey = calloc(n, sizeof(char *));
    plan->old = calloc(n, 1);
    plan->need = calloc(n, 1);
    plan->qs = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, plan_query_free);
    GPtrArray *leaves = g_ptr_array_new();
    query_leaves(query, leaves);
    char *st = g_malloc(leaves->len + 1);
    st[leaves->len] = 0;
    int64_t cut = (int64_t)time(NULL) * 1000 - OLD_MS;
    for (int si = 0; si < n; si++) {
        SR *sr = &ctx->srs[si];
        // an index at a time, so the roll-up changes once a day rather than with each segment that gets a day old
        if (si == 0 || sr->ix != sr[-1].ix) {
            int old = 1, e = si;
            for (; e < n && ctx->srs[e].ix == sr->ix; e++) old &= ctx->srs[e].s->maxLast < cut;
            memset(plan->old + si, old, e - si);
        }
        for (guint i = 0; i < leaves->len; i++) {
            const CJ *node = g_ptr_array_index(leaves, i);
            st[i] = leaf_state(sr, node);
            if (st[i] != '-' || strcmp(cj_str(cj_get(node, "op"), ""), "range") != 0) continue;
            // where a time range starts or ends, which moves
            const char *f = cj_str(cj_get(node, "field"), "");
            if (strcmp(f, "lastPacket") == 0 || strcmp(f, "firstPacket") == 0 || strcmp(f, "@timestamp") == 0) plan->old[si] = 0;
        }
        PartQuery *q = g_hash_table_lookup(plan->qs, st);
        if (!q) {
            q = calloc(1, sizeof(PartQuery));
            CBuf b = {0};
            const char *sp = st;
            int r = plan_norm(query, &sp, &b);
            if (r > 0) b.len = 0;
            cb_putc(&b, 0);
            if (r == 0) free(b.p);
            else if (b.len > 256) {
                // a long query is its digest, each segment's key has it
                char *sum = g_compute_checksum_for_data(G_CHECKSUM_SHA256, (const guchar *)b.p, b.len);
                q->text = strdup(sum);
                g_free(sum);
                free(b.p);
            } else q->text = b.p;
            g_hash_table_insert(plan->qs, g_strdup(st), q);
        }
        plan->q[si] = q;
        if (q->text) plan->segKey[si] = plan_seg_key(ctx, plan, si);
        else plan->old[si] = 0;
        plan->nold += plan->old[si];
    }
    g_free(st);
    g_ptr_array_free(leaves, TRUE);
    if (plan->nold < 2) {
        memset(plan->old, 0, n);
        plan->nold = 0;
    }
    char *oldKey = NULL;    // the segments of the roll-ups
    if (plan->nold) {
        GChecksum *ck = g_checksum_new(G_CHECKSUM_SHA256);
        for (int si = 0; si < n; si++)
            if (plan->old[si]) g_checksum_update(ck, (const guchar *)plan->segKey[si], strlen(plan->segKey[si]) + 1);
        oldKey = strdup(g_checksum_get_string(ck));
        g_checksum_free(ck);
    }
    for (int i = 0; i < plan->na; i++) {
        PartAgg *d = &plan->a[i];
        d->parts = calloc(n, sizeof(Part *));
        if (plan->nold) {
            d->rollKey = plan_key(d, oldKey);
            if (d->kind == PART_TERMS && !ctx->noCut && d->size > 0 && d->minDoc <= 1 && !d->tf.any && d->o.desc &&
                (d->om < 0 ? strcmp(d->o.orderKey, "_count") == 0 : d->ss.ops[d->om] == SM_SUM)) {
                CBuf kb = {0};
                cb_printf(&kb, "%s cut %d", d->rollKey, d->om < 0 ? -1 : d->slot[d->om]);
                cb_putc(&kb, 0);
                d->cutKey = kb.p;
                d->roll = part_get(ctx, d->cutKey, d->low);
                if (d->roll && d->roll->n <= d->size) {
                    part_unref(d->roll);
                    d->roll = NULL;
                }
            }
            if (!d->roll) d->roll = part_get(ctx, d->rollKey, d->low);
        }
        for (int si = 0; si < n; si++) {
            if (!plan->q[si]->text || (plan->old[si] && d->roll)) continue;
            char *key = plan_part_key(plan, d, si);
            d->parts[si] = part_get(ctx, key, d->low);
            free(key);
            if (!d->parts[si]) plan->need[si] = 1;
        }
    }
    free(oldKey);
}
LOCAL void plan_free(PartPlan *plan)
{
    if (!plan) return;
    plan_forget(plan);
    for (int i = 0; i < plan->na; i++) {
        PartAgg *d = &plan->a[i];
        // under a plan's own aggregations is a plan each, under those is one for all of them
        for (int k = 0; k < d->nnest && (!i || !plan->lev); k++) plan_free(d->under[k]);
        free(d->key);
        free(d->path);
        term_filter_free(&d->tf);
        for (guint b = 0; d->top && b < d->top->len; b++) bucket_free(d->top->pdata[b]);
        if (d->top) g_ptr_array_free(d->top, TRUE);
    }
    if (plan->lev) {
        free(plan->lev->val);
        free(plan->lev->parent);
        free(plan->lev);
    }
    free(plan->a);
    free(plan);
}
// The search's aggregations the segment cache can answer, and when it asks for no sessions their count. The others go to
// *rest, and then every segment's rows are needed anyway. NULL when there's nothing for it. nest when it may do nested
// ones, which look for their rows after the search's own are done, so they aren't when it has hits or a *rest.
LOCAL PartPlan *plan_make(Ctx *ctx, const CJ *aggs, int hits, int nest, const CJ **rest)
{
    int nested = 0;
    *rest = aggs && aggs->type == CJ_OBJ && aggs->len ? aggs : NULL;
    if (!__atomic_load_n(&partMax, __ATOMIC_RELAXED) || !ctx->nsr) return NULL;
    PartPlan *plan = calloc(1, sizeof(PartPlan));
    int most = 1;
    for (const CJ *a = *rest ? aggs->child : NULL; a; a = a->next) most += 1 + NEST_AGGS;
    plan->a = calloc(most, sizeof(PartAgg));
    CJ *other = arena_alloc(&ctx->a, sizeof(CJ)), **tail = &other->child;
    memset(other, 0, sizeof(CJ));
    other->type = CJ_OBJ;
    for (const CJ *a = *rest ? aggs->child : NULL; a; a = a->next) {
        PartAgg *d = &plan->a[plan->na];
        if (plan_agg(ctx, a, d, nest && !hits && !ctx->noCut ? NEST_MAX : 0)) {
            plan->na++;
            nested |= d->nnest && d->kind == PART_TERMS;
            continue;
        }
        memset(d, 0, sizeof(*d));
        CJ *copy = arena_alloc(&ctx->a, sizeof(CJ));
        *copy = *a;
        copy->next = NULL;
        *tail = copy;
        tail = &copy->next;
        other->len++;
    }
    *rest = other->len ? other : NULL;
    if (*rest && nested) {
        plan_free(plan);
        return plan_make(ctx, aggs, hits, 0, rest);
    }
    // a histogram's percentiles are parts of their own, after all of the search's
    for (int i = 0, na = plan->na; i < na; i++) {
        PartAgg *h = &plan->a[i];
        if (h->kind != PART_HIST || !h->nnest) continue;
        h->histAt = plan->na;
        for (int k = 0; k < h->nnest; k++) {
            PartAgg *d = &plan->a[plan->na++];
            d->kind = PART_PCT;
            d->low = 1;
            d->agg = h->agg;
            d->om = -1;
            d->iv = h->iv;
            d->off = h->off;
            d->packetRange = h->packetRange;
            d->histAt = i;
            d->fields[0] = h->fields[0];
            d->fields[1] = cj_str(cj_get(cj_get(h->nest[k], "percentiles"), "field"), NULL);
            CBuf kb = {0};
            cb_printf(&kb, "pct hist %lld %lld ", (long long)d->iv, (long long)d->off);
            cb_str(&kb, d->fields[0], strlen(d->fields[0]));
            cb_str(&kb, d->fields[1], strlen(d->fields[1]));
            cb_putc(&kb, 0);
            d->key = kb.p;
        }
    }
    if (!hits && !*rest) {
        PartAgg *d = &plan->a[plan->na++];
        d->kind = PART_COUNT;
        d->key = strdup("count");
    }
    if (!plan->na) {
        plan_free(plan);
        return NULL;
    }
    return plan;
}
/******************************************************************************/
// A bucket's metrics
LOCAL void vals_init(const PartAgg *d, double *v)
{
    for (int m = 0; m < d->ss.nm; m++) {
        v[d->slot[m]] = d->ss.ops[m] == SM_MIN || d->ss.ops[m] == SM_MAX ? NAN : 0;
        if (d->ss.ops[m] == SM_AVG) v[d->slot[m] + 1] = 0;
    }
}
LOCAL void vals_row(const PartAgg *d, const SSubs *ss, double *v, uint32_t r)
{
    for (int m = 0; m < ss->nm; m++) {
        Col *c = ss->mc[m];
        uint64_t code = c ? bp_get(c->codes, c->w, r) : 0;
        if (!code) continue;
        double x = (double)c->di[code - 1], *p = v + d->slot[m];
        switch (ss->ops[m]) {
        case SM_AVG: p[1] += 1; p[0] += x; break;
        case SM_SUM: p[0] += x; break;
        case SM_COUNT: p[0] += 1; break;
        case SM_MIN: if (!(p[0] <= x)) p[0] = x; break;
        case SM_MAX: if (!(p[0] >= x)) p[0] = x; break;
        }
    }
}
LOCAL void vals_add(const PartAgg *d, double *v, const double *w)
{
    for (int m = 0; m < d->ss.nm; m++) {
        double *p = v + d->slot[m];
        const double *q = w + d->slot[m];
        switch (d->ss.ops[m]) {
        case SM_AVG: p[1] += q[1]; p[0] += q[0]; break;
        case SM_MIN: if (!isnan(*q) && !(*p <= *q)) *p = *q; break;
        case SM_MAX: if (!isnan(*q) && !(*p >= *q)) *p = *q; break;
        default: p[0] += q[0];
        }
    }
}
LOCAL void vals_acc(const PartAgg *d, const double *v, SubAcc *acc)
{
    for (int m = 0; m < d->ss.nm; m++) {
        double x = v[d->slot[m]];
        SubAcc *a = &acc[m];
        memset(a, 0, sizeof(*a));
        switch (d->ss.ops[m]) {
        case SM_AVG: a->sum = x; a->cnt = (uint64_t)v[d->slot[m] + 1]; break;
        case SM_SUM: a->sum = x; break;
        case SM_COUNT: a->cnt = (uint64_t)x; break;
        case SM_MIN: if (!isnan(x)) { a->min = x; a->cnt = 1; } break;
        case SM_MAX: if (!isnan(x)) { a->max = x; a->cnt = 1; } break;
        }
    }
}
/******************************************************************************/
// Working out a segment's part
typedef struct {
    CBuf      keys;
    uint32_t *counts;
    double   *vals;
    uint32_t  n, room;
} PartBuf;
// Room for the next bucket's count and metrics, its key goes to keys
LOCAL uint32_t pbuf_next(PartBuf *b, int stride)
{
    if (b->n == b->room) {
        b->room = b->room ? b->room * 2 : 64;
        b->counts = realloc(b->counts, b->room * sizeof(uint32_t));
        if (stride) b->vals = realloc(b->vals, (size_t)b->room * stride * sizeof(double));
    }
    return b->n++;
}
LOCAL void pbuf_part(PartBuf *b, int stride, Part *p)
{
    // kept for long, without the room it grew
    p->n = b->n;
    p->keysLen = b->keys.len;
    p->nvals = (size_t)b->n * stride;
    if (!b->n) {
        free(b->keys.p);
        free(b->counts);
        free(b->vals);
        return;
    }
    p->keys = b->keys.p ? realloc(b->keys.p, b->keys.len) : NULL;
    p->counts = realloc(b->counts, b->n * sizeof(uint32_t));
    p->vals = stride ? realloc(b->vals, p->nvals * sizeof(double)) : NULL;
}
// 0 when it can't be read
LOCAL int plan_load(Seg *s, Col *c)
{
    return !c || (seg_load_col(s, c) && seg_load_dict(s, c));
}
// Counts a few rows' ip and port
LOCAL void plan_pairs(const PartAgg *d, const SSubs *ss, PairMap *pm, PartBuf *b, const uint64_t *pairs, const uint32_t *rows, int n)
{
    const int st = d->stride;
    int64_t at[PM_BATCH];
    for (int i = 0; i < n; i++) {
        int isNew;
        int64_t *v = pm_find(pm, pairs[i], &isNew);
        if (isNew) {
            *v = pbuf_next(b, st);
            b->counts[*v] = 0;
            if (st) vals_init(d, b->vals + *v * st);
        }
        at[i] = *v;
        __builtin_prefetch(&b->counts[*v], 1);
        if (st) __builtin_prefetch(&b->vals[*v * st], 1);
    }
    for (int i = 0; i < n; i++) {
        b->counts[at[i]]++;
        if (st) vals_row(d, ss, b->vals + at[i] * st, rows[i]);
    }
}
LOCAL void plan_terms(Ctx *ctx, SR *sr, const PartAgg *d, const SSubs *ss, Bits rows, Part *p)
{
    Seg *s = sr->s;
    Col *cols[2] = {seg_col(s, d->fields[0]), d->fields[1] ? seg_col(s, d->fields[1]) : NULL};
    if (!plan_load(s, cols[0]) || !plan_load(s, cols[1])) {
        p->bad = 1;
        return;
    }
    PartBuf b = {0};
    int st = d->stride;
    if (d->special == SPECIAL_IP_PORT || d->special == SPECIAL_IP_PORT_U) {
        Col *ci = cols[0], *cp = cols[1];
        if (!ci || !cp) return;
        PairMap pm;
        pm_init(&pm, 1024);
        uint64_t ask[PM_BATCH];
        uint32_t rs[PM_BATCH];
        int n = 0;
        FOR_BITS(rows, s->rows, r) {
            uint64_t pc = bp_get(cp->codes, cp->w, r);
            uint64_t ic = pc ? bp_get(ci->codes, ci->w, r) : 0;
            if (!ic) continue;
            ask[n] = PAIR_KEY(ic - 1, pc - 1);
            pm_prefetch(&pm, ask[n]);
            rs[n++] = r;
            if (n < PM_BATCH) continue;
            plan_pairs(d, ss, &pm, &b, ask, rs, n);
            n = 0;
        }
        plan_pairs(d, ss, &pm, &b, ask, rs, n);
        // the keys in the order of the counts
        uint64_t *pairs = malloc(sizeof(uint64_t) * (b.n ? b.n : 1));
        for (size_t i = 0; i < pm.cap; i++)
            if (pm.keys[i] != PAIR_EMPTY) pairs[pm.vals[i]] = pm.keys[i];
        pm_free(&pm);
        for (uint32_t i = 0; i < b.n; i++)
            key_put_pair(&b.keys, ci->dip + (size_t)(pairs[i] >> 32) * 16, cp->di[(uint32_t)pairs[i]]);
        free(pairs);
        pbuf_part(&b, st, p);
        return;
    }
    // the docs whose field the viewer changed are taken out, and counted by what they have now after
    GPtrArray *idl[2] = {NULL, NULL};
    Bits own = NULL;
    if (d->special == SPECIAL_NONE) ov_ids(sr->ov, d->fields[0], &idl[0], &idl[1]);
    if (idl[0] || idl[1]) {
        size_t bytes = 8 * (nwords(s->rows) + 2);
        own = malloc(bytes);
        memcpy(own, rows, bytes);
        for (int l = 0; l < 2; l++)
            for (guint i = 0; idl[l] && i < idl[l]->len; i++) {
                const char *id = g_ptr_array_index(idl[l], i);
                int64_t row = seg_find_id(s, id, strlen(id));
                if (row >= 0) bits_clear(own, row);
            }
    }
    Bits use = own ? own : rows;
    for (int f = 0; f < 2; f++) {
        Col *c = cols[f];
        if (!c || !c->ndict) continue;
        Col *other = f == 1 ? cols[0] : NULL;
        uint32_t *counts = calloc(c->ndict, sizeof(uint32_t));
        double *vals = st ? malloc(sizeof(double) * c->ndict * st) : NULL;
        for (uint32_t i = 0; st && i < c->ndict; i++) vals_init(d, vals + (size_t)i * st);
        const uint32_t *dc = !other && !st && bits_full(use, s->rows) ? col_doc_counts(s, c) : NULL;
        if (dc) memcpy(counts, dc, sizeof(uint32_t) * c->ndict);
        else if (!(c->flags & CF_MULTI) && !other) {
            FOR_BITS(use, s->rows, r) {
                uint64_t code = bp_get(c->codes, c->w, r);
                if (!code) continue;
                counts[code - 1]++;
                if (st) vals_row(d, ss, vals + (code - 1) * st, r);
            }
        } else {
            uint32_t *stamp = calloc(c->ndict, sizeof(uint32_t));
            FOR_BITS(use, s->rows, r) {
                int ia, pr;
                uint32_t n = col_row(c, r, ctx->codes, MAX_ROW_VALUES, &ia, &pr);
                if (n && other) n = ips_less(c, ctx->codes, n, other, ctx->codes2, col_row(other, r, ctx->codes2, MAX_ROW_VALUES, &ia, &pr));
                for (uint32_t k = 0; k < n; k++) {
                    uint32_t code = ctx->codes[k];
                    if (stamp[code] == r + 1) continue;
                    stamp[code] = r + 1;
                    counts[code]++;
                    if (st) vals_row(d, ss, vals + (size_t)code * st, r);
                }
            }
            free(stamp);
        }
        for (uint32_t code = 0; code < c->ndict; code++) {
            if (!counts[code]) continue;
            TVal v;
            tval(s, c, code, &v);
            key_put_tval(&b.keys, &v);
            uint32_t i = pbuf_next(&b, st);
            b.counts[i] = counts[code];
            if (st) memcpy(b.vals + (size_t)i * st, vals + (size_t)code * st, st * sizeof(double));
        }
        free(counts);
        free(vals);
    }
    int ip = arkstore_is_ip_field(ctx->db, d->fields[0]) || (cols[0] && cols[0]->type == T_IP);
    for (int l = 0; l < 2; l++)
    for (guint i = 0; idl[l] && i < idl[l]->len; i++) {
        const char *id = g_ptr_array_index(idl[l], i);
        int64_t row = seg_find_id(s, id, strlen(id));
        // once, though both lists may have it
        if (row < 0 || !bit_in(rows, s->rows, row) || bit_in(own, s->rows, row)) continue;
        bits_set(own, row);
        Entry *e = doc_field(ctx, sr, row, id, d->fields[0]);
        GHashTable *seen = g_hash_table_new(ark_str_hash, g_str_equal);
        for (guint k = 0; e && k < e->frags->len; k++) {
            const char *frag = g_ptr_array_index(e->frags, k);
            if (!g_hash_table_add(seen, (gpointer)frag)) continue;
            Arena a = {0};
            TVal v;
            if (frag_tval(frag, &a, ip, &v)) {
                key_put_tval(&b.keys, &v);
                uint32_t n = pbuf_next(&b, st);
                b.counts[n] = 1;
                if (st) {
                    vals_init(d, b.vals + (size_t)n * st);
                    vals_row(d, ss, b.vals + (size_t)n * st, row);
                }
            }
            arena_free(&a);
        }
        g_hash_table_destroy(seen);
        if (e) entry_free(e);
    }
    free(own);
    pbuf_part(&b, st, p);
}
// The bucket of each of a histogram's column's values in a segment, the same for every search with that histogram
typedef struct {
    int       done;
    uint32_t *slot;     // each code's. A plain histogram has one for each interval with a value, a packetRange one for
    uint32_t *fslot;    //   every interval from the first, and its firstPacket codes' too
    int64_t  *ks;       // each slot's bucket key
    uint32_t  nslot;
} HistSlots;
LOCAL void hist_slots_free(HistSlots *h)
{
    free(h->slot);
    free(h->fslot);
    free(h->ks);
}
LOCAL void hist_slots(const PartAgg *d, const Col *c, const Col *fp, HistSlots *h)
{
    uint32_t nslot = 0;
    __int128 k0 = hist_k(c->di[0], d->off, d->iv);
    uint32_t *slot = malloc(sizeof(uint32_t) * c->ndict), *fslot = NULL;
    int64_t *ks;
    if (d->packetRange) {
        if (fp->ndict && fp->di[0] < c->di[0]) k0 = hist_k(fp->di[0], d->off, d->iv);
        for (uint32_t i = 0; i < c->ndict; i++) slot[i] = (uint32_t)(hist_k(c->di[i], d->off, d->iv) - k0);
        fslot = malloc(sizeof(uint32_t) * (fp->ndict ? fp->ndict : 1));
        nslot = slot[c->ndict - 1] + 1;
        for (uint32_t i = 0; i < fp->ndict; i++) {
            // one after its last packet counts as the last packet's
            __int128 k = hist_k(fp->di[i], d->off, d->iv) - k0;
            fslot[i] = k < nslot ? (uint32_t)k : nslot;
        }
        ks = malloc(sizeof(int64_t) * nslot);
        for (uint32_t i = 0; i < nslot; i++) ks[i] = hist_key(k0 + i, d->off, d->iv);
    } else {
        ks = malloc(sizeof(int64_t) * c->ndict);
        int64_t next = 0;    // the next interval's first value, the dictionary is sorted
        for (uint32_t i = 0; i < c->ndict; i++) {
            if (!nslot || c->di[i] >= next) {
                __int128 k = hist_k(c->di[i], d->off, d->iv);
                ks[nslot++] = hist_key(k, d->off, d->iv);
                next = hist_key(k + 1, d->off, d->iv);
            }
            slot[i] = nslot - 1;
        }
        ks = realloc(ks, sizeof(int64_t) * nslot);
    }
    *h = (HistSlots){1, slot, fslot, ks, nslot};
}
// Every row has a value and they are all in one interval, key's: a day's segment in a graph of days. The footer says so,
// the column, the largest there is, isn't read.
LOCAL int hist_one(Seg *s, const PartAgg *d, int64_t *key)
{
    const Col *c = seg_col(s, d->packetRange ? "lastPacket" : d->fields[0]), *lo = d->packetRange ? seg_col(s, "firstPacket") : c;
    for (int i = 0; i < 2; i++) {
        const Col *x = i ? lo : c;
        if (!x || x->type != T_INT || (x->flags & CF_MULTI) || !x->ndict || x->nvals != s->rows) return 0;
    }
    const __int128 k = hist_k(c->maxI, d->off, d->iv);
    if (hist_k(c->minI, d->off, d->iv) != k || hist_k(lo->minI, d->off, d->iv) != k) return 0;
    *key = hist_key(k, d->off, d->iv);
    return 1;
}
// For the estimate: a histogram, min or max the plan does reads its own column only in the segments that need it, see hist_one
// and plan_ends. Those are returned, what the other aggregations read is added to fields.
typedef struct {
    const PartAgg *d;
    int64_t        end;     // a min's lowest maximum of a segment, or a max's highest minimum: past it none is read
} PlanSome;
LOCAL GArray *plan_some(Ctx *ctx, const PartPlan *plan, const CJ *aggs, GHashTable *fields)
{
    GArray *some = g_array_new(FALSE, FALSE, sizeof(PlanSome));
    for (const CJ *a = aggs && aggs->type == CJ_OBJ ? aggs->child : NULL; a; a = a->next) {
        const PartAgg *d = NULL;
        for (int i = 0; plan && i < plan->na && !d; i++)
            if (plan->a[i].agg == a && (plan->a[i].kind == PART_HIST || plan->a[i].end)) d = &plan->a[i];
        if (!d) {
            agg_fields_one(a, fields);
            continue;
        }
        PlanSome x = {d, d->end < 0 ? INT64_MAX : INT64_MIN};
        for (int si = 0; d->end && si < ctx->nsr; si++) {
            const Col *c = seg_col(ctx->srs[si].s, d->fields[0]);
            if (!c || !c->ndict) continue;
            x.end = d->end < 0 ? MIN(x.end, c->maxI) : MAX(x.end, c->minI);
        }
        g_array_append_val(some, x);
        agg_fields(sub_aggs(a), fields);
    }
    return some;
}
LOCAL void plan_some_need(const GArray *some, Seg *s, ColNeed *need, GHashTable *seen)
{
    for (guint i = 0; i < some->len; i++) {
        const PlanSome *x = &g_array_index(some, PlanSome, i);
        const PartAgg *d = x->d;
        Col *c = seg_col(s, d->packetRange ? "lastPacket" : d->fields[0]);
        int64_t key;
        if (!c || (d->end < 0 ? c->minI > x->end : d->end ? c->maxI < x->end : hist_one(s, d, &key))) continue;
        col_need(need, s, c, seen);
        if (d->packetRange) col_need(need, s, seg_col(s, "firstPacket"), seen);
    }
}
// lock is held to work out *h, by the first search that needs it
LOCAL void plan_hist(SR *sr, const PartAgg *d, const SSubs *ss, Bits rows, Part *p, HistSlots *h, pthread_mutex_t *lock)
{
    Seg *s = sr->s;
    Col *c = seg_col(s, d->packetRange ? "lastPacket" : d->fields[0]);
    Col *fp = d->packetRange ? seg_col(s, "firstPacket") : NULL;
    if (!c || !c->ndict || (d->packetRange && !fp)) return;
    int64_t key;
    if (hist_one(s, d, &key)) {
        if (!(p->n = bits_any(rows, s->rows))) return;
        p->ks = malloc(sizeof(int64_t));
        p->ks[0] = key;
        p->counts = malloc(sizeof(uint32_t));
        p->counts[0] = bits_count(rows, s->rows);
        if (!d->stride) return;
        p->nvals = d->stride;
        p->vals = malloc(sizeof(double) * d->stride);
        vals_init(d, p->vals);
        FOR_BITS(rows, s->rows, r) vals_row(d, ss, p->vals, r);
        return;
    }
    if (!plan_load(s, c) || !plan_load(s, fp)) {
        p->bad = 1;
        return;
    }
    pthread_mutex_lock(lock);
    if (!h->done) hist_slots(d, c, fp, h);
    pthread_mutex_unlock(lock);
    const uint32_t *slot = h->slot, *fslot = h->fslot, nslot = h->nslot;
    int st = d->stride;
    uint32_t *counts = calloc(nslot, sizeof(uint32_t));
    double *vals = st ? malloc(sizeof(double) * nslot * st) : NULL;
    for (uint32_t i = 0; st && i < nslot; i++) vals_init(d, vals + (size_t)i * st);
    const int multi = (c->flags & CF_MULTI) != 0;
    const uint32_t *dc = !fp && !st && !multi && bits_full(rows, s->rows) ? col_doc_counts(s, c) : NULL;
    for (uint32_t i = 0; dc && i < c->ndict; i++) counts[slot[i]] += dc[i];
    if (multi) {
        // a session counts once in an interval, however many of its values are
        uint32_t *stamp = calloc(nslot, sizeof(uint32_t));
        FOR_BITS(rows, s->rows, r) {
            const uint32_t n = col_cnt(c, r);
            if (!n) continue;
            for (uint32_t i = col_off(c, r), e = i + n; i < e; i++) {
                const uint32_t k = slot[bp_get(c->vals, c->w, i)];
                if (stamp[k] == r + 1) continue;
                stamp[k] = r + 1;
                counts[k]++;
                if (st) vals_row(d, ss, vals + (size_t)k * st, r);
            }
        }
        free(stamp);
    } else if (!dc) FOR_BITS(rows, s->rows, r) {
        uint64_t code = bp_get(c->codes, c->w, r);
        if (!code) continue;
        uint32_t hi = slot[code - 1], lo = hi;
        uint64_t fc = fp ? bp_get(fp->codes, fp->w, r) : 0;
        if (fc && fslot[fc - 1] < hi) lo = fslot[fc - 1];
        for (uint32_t k = lo; k <= hi; k++) {
            counts[k]++;
            if (st) vals_row(d, ss, vals + (size_t)k * st, r);
        }
    }
    uint32_t n = 0;
    for (uint32_t i = 0; i < nslot; i++) n += counts[i] != 0;
    p->ks = malloc(sizeof(int64_t) * (n ? n : 1));
    for (uint32_t i = 0; i < nslot; i++) {
        if (!counts[i]) continue;
        p->ks[p->n] = h->ks[i];
        counts[p->n] = counts[i];
        if (st) memmove(vals + (size_t)p->n * st, vals + (size_t)i * st, st * sizeof(double));
        p->n++;
    }
    p->nvals = (size_t)n * st;
    p->counts = realloc(counts, sizeof(uint32_t) * (n ? n : 1));
    p->vals = st ? realloc(vals, sizeof(double) * (p->nvals ? p->nvals : 1)) : NULL;
}
// A run becomes a part's values
LOCAL void pct_part(VRun *run, Part *p)
{
    p->n = p->nvals = run->len;
    p->vals = run->len ? realloc(run->v, sizeof(double) * run->len) : NULL;
    p->counts = run->len ? realloc(run->n, sizeof(uint32_t) * run->len) : NULL;
}
// A histogram's percentiles: the values of each of its buckets
LOCAL void plan_pct_hist(SR *sr, const PartAgg *d, Bits rows, Part *p, HistSlots *h, pthread_mutex_t *lock)
{
    Seg *s = sr->s;
    Col *c = seg_col(s, d->packetRange ? "lastPacket" : d->fields[0]), *in = seg_col(s, d->fields[1]);
    Col *fp = d->packetRange ? seg_col(s, "firstPacket") : NULL;
    if (!c || !c->ndict || (d->packetRange && !fp) || !in || !in->ndict) return;
    int64_t key;
    const int one = hist_one(s, d, &key);
    if (!plan_load(s, in) || (!one && (!plan_load(s, c) || !plan_load(s, fp)))) {
        p->bad = 1;
        return;
    }
    VRun run = {0};
    if (one) {
        pct_counts(s, in, rows, NULL, bits_count(rows, s->rows), &run);
        pct_part(&run, p);
        p->ks = malloc(sizeof(int64_t) * (p->n ? p->n : 1));
        for (uint32_t i = 0; i < p->n; i++) p->ks[i] = key;
        return;
    }
    pthread_mutex_lock(lock);
    if (!h->done) hist_slots(d, c, fp, h);
    pthread_mutex_unlock(lock);
    // each bucket's codes together, at[k + 1] is where the next of k's goes and then where they end
    size_t *at = calloc((size_t)h->nslot + 2, sizeof(size_t));
    const uint32_t *dc = !fp && bits_full(rows, s->rows) ? col_doc_counts(s, c) : NULL;
    for (uint32_t i = 0; dc && i < c->ndict; i++) at[h->slot[i] + 2] += dc[i];
    uint32_t *list = NULL;
    for (int pass = dc != NULL; pass < 2; pass++) {
        if (pass) {
            for (uint32_t k = 1; k < h->nslot + 2; k++) at[k] += at[k - 1];
            list = malloc(sizeof(uint32_t) * (at[h->nslot + 1] ? at[h->nslot + 1] : 1));
        }
        FOR_BITS(rows, s->rows, r) {
            const uint64_t code = bp_get(c->codes, c->w, r);
            if (!code) continue;
            const uint32_t hi = h->slot[code - 1];
            uint32_t lo = hi;
            const uint64_t fc = fp ? bp_get(fp->codes, fp->w, r) : 0;
            if (fc && h->fslot[fc - 1] < hi) lo = h->fslot[fc - 1];
            // 0 for none, they are skipped below
            const uint32_t v = pass ? bp_get(in->codes, in->w, r) : 0;
            for (uint32_t k = lo; k <= hi; k++) {
                if (pass) list[at[k + 1]++] = v;
                else at[k + 2]++;
            }
        }
    }
    uint32_t *counts = calloc(in->ndict, sizeof(uint32_t));
    uint64_t *seen = calloc(nwords(in->ndict), sizeof(uint64_t));
    size_t room = 0;
    for (uint32_t k = 0; k < h->nslot; k++) {
        const size_t was = run.len;
        uint32_t *l = list + at[k];
        size_t n = 0;
        for (size_t i = 0, e = at[k + 1] - at[k]; i < e; i++) {
            const uint32_t v = l[i];
            l[n] = v - 1;
            n += v != 0;
        }
        pct_codes(in, l, n, counts, seen, &run);
        if (run.len > room) p->ks = realloc(p->ks, sizeof(int64_t) * (room = run.room));
        for (size_t i = was; i < run.len; i++) p->ks[i] = h->ks[k];
    }
    free(counts);
    free(seen);
    free(at);
    free(list);
    pct_part(&run, p);
    if (p->n) p->ks = realloc(p->ks, sizeof(int64_t) * p->n);
}
LOCAL int qs_i64(const void *a, const void *b)
{
    int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
    return x < y ? -1 : x > y;
}
LOCAL void plan_card(HSet *set, Part *p)
{
    p->ks = malloc(sizeof(int64_t) * (set->n ? set->n : 1));
    for (size_t i = 0; i < set->cap; i++)
        if (set->k[i]) p->ks[p->n++] = (int64_t)set->k[i];
    qsort(p->ks, p->n, sizeof(int64_t), qs_i64);
    free(set->k);
}
// rows is NULL when none match
LOCAL Part *plan_part(Ctx *ctx, SR *sr, const PartAgg *d, Bits rows, HistSlots *h, pthread_mutex_t *lock)
{
    Part *p = part_new();
    Seg *s = sr->s;
    if (!rows) return p;
    // the plan is every thread's, the sub metrics' columns are this segment's
    SSubs ss = d->ss;
    for (int m = 0; m < ss.nm; m++) {
        ss.mc[m] = seg_col(s, ss.mf[m]);
        if (!plan_load(s, ss.mc[m])) {
            ss.mc[m] = NULL;
            p->bad = 1;
        }
    }
    switch (d->kind) {
    case PART_COUNT: p->rows = bits_count(rows, s->rows); break;
    case PART_TERMS: plan_terms(ctx, sr, d, &ss, rows, p); break;
    case PART_HIST: plan_hist(sr, d, &ss, rows, p, h, lock); break;
    case PART_METRIC: {
        Col *c = seg_col(s, d->fields[0]);
        if (c) metric_one(ctx, s, c, d->end != 0, rows, &p->acc);
        break;
    }
    case PART_CARD: {
        Col *c = seg_col(s, d->fields[0]);
        HSet set = {0};
        if (!plan_load(s, c)) p->bad = 1;
        else if (c && c->ndict) card_seg(ctx, s, c, rows, &set);
        plan_card(&set, p);
        break;
    }
    case PART_PCT: {
        if (d->iv) {
            plan_pct_hist(sr, d, rows, p, h, lock);
            break;
        }
        Col *c = seg_col(s, d->fields[0]);
        VRun run = {0};
        if (!plan_load(s, c)) p->bad = 1;
        else if (c && c->ndict) pct_counts(s, c, rows, NULL, bits_count(rows, s->rows), &run);
        pct_part(&run, p);
        break;
    }
    }
    if (__atomic_load_n(&s->damaged, __ATOMIC_ACQUIRE)) p->bad = 1;
    return p;
}
// A segment's parts of a plan under others, all of them in one pass over the rows: each row's value goes to the buckets it
// is under. rows is NULL when none match
LOCAL void plan_nest_seg(Ctx *c, PartPlan *plan, int si, Bits rows)
{
    SR *sr = &c->srs[si];
    Seg *s = sr->s;
    const PartAgg *d = &plan->a[0];     // they differ in what they're under
    const int st = d->stride;
    int depth = 0, bad = 0, multi = 0, none = !rows;
    for (const PartLevel *l = plan->lev; l; l = l->up) depth++;
    const PartLevel **levs = calloc(depth, sizeof(PartLevel *));
    Col **cols = calloc(depth, sizeof(Col *));
    int top = depth;
    for (const PartLevel *l = plan->lev; l; l = l->up) levs[--top] = l;
    for (int k = 0; k < depth; k++) {
        cols[k] = seg_col(s, levs[k]->field);
        none |= !cols[k] || !cols[k]->ndict;
        multi |= cols[k] && (cols[k]->flags & CF_MULTI);
    }
    Col *in = seg_col(s, d->fields[0]);
    none |= !in || !in->ndict;
    multi |= in && (in->flags & CF_MULTI);
    SSubs ss = d->ss;
    for (int k = 0; k < depth && !none; k++) bad |= !plan_load(s, cols[k]);
    if (!none) bad |= !plan_load(s, in);
    for (int m = 0; m < ss.nm && !none; m++) {
        ss.mc[m] = seg_col(s, ss.mf[m]);
        if (!plan_load(s, ss.mc[m])) {
            ss.mc[m] = NULL;
            bad = 1;
        }
    }
    PartBuf b = {0};
    uint32_t *at = NULL, *order = NULL;     // where each bucket's values start in order
    uint64_t *pairs = NULL;
    uint32_t *list = NULL;                  // percentiles: each bucket's codes together, from its at to the next
    size_t *lat = NULL;
    const int pct = d->kind == PART_PCT;
    if (!none && !bad) {
        // the first level's buckets by code, the ones under them by the bucket above and the code. A bucket's number + 1
        uint32_t *first = calloc(cols[0]->ndict, sizeof(uint32_t));
        PairMap *maps = calloc(depth, sizeof(PairMap));
        int *n = calloc(depth, sizeof(int));
        n[depth - 1] = plan->na;
        for (int k = depth - 1; k > 0; k--)
            for (int i = 0; i < n[k]; i++) n[k - 1] = MAX(n[k - 1], (int)levs[k]->parent[i] + 1);
        for (int k = 0; k < depth; k++) {
            if (k) pm_init(&maps[k], 256);
            for (int i = 0; i < n[k]; i++) {
                if (k == depth - 1 && (plan->a[i].parts[si] || (plan->old[si] && plan->a[i].roll))) continue;
                TVal v;
                uint32_t lo, hi;
                key_tval(levs[k]->val[i], &v);
                if (!tval_codes(s, cols[k], &v, &lo, &hi)) continue;
                for (; lo < hi; lo++) {
                    int isNew;
                    if (!k) first[lo] = i + 1;
                    else *pm_find(&maps[k], PAIR_KEY(levs[k]->parent[i], lo), &isNew) = i + 1;
                }
            }
        }
        free(n);
        PairMap pm;
        pm_init(&pm, 1024);
        uint64_t ask[PM_BATCH];
        uint32_t rs[PM_BATCH];
        int na = 0;
        // a row with several values is in several buckets, in each once
        uint32_t **stamp = calloc(depth + 1, sizeof(uint32_t *));
        for (int k = 0; multi && k <= depth; k++) stamp[k] = calloc((k < depth ? cols[k] : in)->ndict, sizeof(uint32_t));
        GArray *cur = g_array_new(FALSE, FALSE, sizeof(uint32_t)), *next = g_array_new(FALSE, FALSE, sizeof(uint32_t));
        // percentiles count each bucket's codes first and then put them together, adding them up a bucket at a time is
        // several times faster than finding each one's pair. bucket i's next one goes to lat[i + 1]
        if (pct) lat = calloc((size_t)plan->na + 2, sizeof(size_t));
#define PCT_HIT(i, c) do { if (list) list[lat[(i) + 1]++] = (c); else lat[(i) + 2]++; } while (0)
        for (int pass = 0; pass < 1 + pct; pass++) {
            if (pass) {
                for (int i = 1; i < plan->na + 2; i++) lat[i] += lat[i - 1];
                list = malloc(sizeof(uint32_t) * (lat[plan->na + 1] ? lat[plan->na + 1] : 1));
                for (int k = 0; multi && k <= depth; k++) memset(stamp[k], 0, sizeof(uint32_t) * (k < depth ? cols[k] : in)->ndict);
            }
            FOR_BITS(rows, s->rows, r) {
                if (pct && depth == 1 && multi) {
                    const uint32_t v = bp_get(in->codes, in->w, r), nc = v ? col_cnt(cols[0], r) : 0;
                    for (uint32_t i = nc ? col_off(cols[0], r) : 0, e = i + nc; i < e; i++) {
                        const uint32_t code = bp_get(cols[0]->vals, cols[0]->w, i);
                        if (!first[code] || stamp[0][code] == r + 1) continue;
                        stamp[0][code] = r + 1;
                        PCT_HIT(first[code] - 1, v - 1);
                    }
                    continue;
                }
                if (!multi) {
                    uint64_t code = bp_get(cols[0]->codes, cols[0]->w, r);
                    uint32_t x = code ? first[code - 1] : 0;
                    for (int k = 1; x && k < depth; k++) {
                        code = bp_get(cols[k]->codes, cols[k]->w, r);
                        const int64_t *v = code ? pm_get(&maps[k], PAIR_KEY(x - 1, code - 1)) : NULL;
                        x = v ? (uint32_t)*v : 0;
                    }
                    if (!x || !(code = bp_get(in->codes, in->w, r))) continue;
                    if (pct) {
                        PCT_HIT(x - 1, code - 1);
                        continue;
                    }
                    ask[na] = PAIR_KEY(x - 1, code - 1);
                    pm_prefetch(&pm, ask[na]);
                    rs[na++] = r;
                    if (na < PM_BATCH) continue;
                    plan_pairs(d, &ss, &pm, &b, ask, rs, na);
                    na = 0;
                    continue;
                }
                g_array_set_size(cur, 1);
                g_array_index(cur, uint32_t, 0) = 1;
                for (int k = 0; k <= depth && cur->len; k++) {
                    int ia, pr;
                    const uint32_t nc = col_row(k < depth ? cols[k] : in, r, c->codes, MAX_ROW_VALUES, &ia, &pr);
                    g_array_set_size(next, 0);
                    for (uint32_t j = 0; j < nc; j++) {
                        const uint32_t code = c->codes[j];
                        if (stamp[k][code] == r + 1) continue;
                        stamp[k][code] = r + 1;
                        for (guint g = 0; g < cur->len; g++) {
                            const uint32_t up = g_array_index(cur, uint32_t, g) - 1;
                            if (k == depth && pct) {
                                PCT_HIT(up, code);
                                continue;
                            }
                            if (k == depth) {
                                const uint64_t pair = PAIR_KEY(up, code);
                                plan_pairs(d, &ss, &pm, &b, &pair, &r, 1);
                                continue;
                            }
                            const int64_t *v = k ? pm_get(&maps[k], PAIR_KEY(up, code)) : NULL;
                            const uint32_t x = !k ? first[code] : v ? (uint32_t)*v : 0;
                            if (x) g_array_append_val(next, x);
                        }
                    }
                    GArray *t = cur;
                    cur = next;
                    next = t;
                }
            }
        }
        plan_pairs(d, &ss, &pm, &b, ask, rs, na);
        g_array_free(cur, TRUE);
        g_array_free(next, TRUE);
        for (int k = 0; k <= depth; k++) free(stamp[k]);
        free(stamp);
        for (int k = 1; k < depth; k++) pm_free(&maps[k]);
        free(maps);
        free(first);
        // each bucket's values together
        pairs = malloc(sizeof(uint64_t) * (b.n ? b.n : 1));
        for (size_t i = 0; i < pm.cap; i++)
            if (pm.keys[i] != PAIR_EMPTY) pairs[pm.vals[i]] = pm.keys[i];
        pm_free(&pm);
        at = calloc((size_t)plan->na + 2, sizeof(uint32_t));
        order = malloc(sizeof(uint32_t) * (b.n ? b.n : 1));
        for (uint32_t i = 0; i < b.n; i++) at[(pairs[i] >> 32) + 2]++;
        for (int i = 2; i < plan->na + 2; i++) at[i] += at[i - 1];
        for (uint32_t i = 0; i < b.n; i++) order[at[(pairs[i] >> 32) + 1]++] = i;
    }
    bad |= __atomic_load_n(&s->damaged, __ATOMIC_ACQUIRE) != 0;
    uint32_t *counts = list ? calloc(in->ndict, sizeof(uint32_t)) : NULL;
    uint64_t *seen = list ? calloc(nwords(in->ndict), sizeof(uint64_t)) : NULL;
    for (int i = 0; i < plan->na; i++) {
        PartAgg *a = &plan->a[i];
        if (a->parts[si] || (plan->old[si] && a->roll)) continue;
        Part *p = part_new();
        p->bad = bad;
        const uint32_t n = at ? at[i + 1] - at[i] : 0;
        if (list) {
            VRun run = {0};
            pct_codes(in, list + lat[i], lat[i + 1] - lat[i], counts, seen, &run);
            pct_part(&run, p);
        } else if (n) {
            CBuf keys = {0};
            p->n = n;
            p->counts = malloc(sizeof(uint32_t) * n);
            p->nvals = (size_t)n * st;
            if (st) p->vals = malloc(sizeof(double) * p->nvals);
            for (uint32_t j = 0; j < n; j++) {
                const uint32_t x = order[at[i] + j];
                TVal v;
                tval(s, in, (uint32_t)pairs[x], &v);
                key_put_tval(&keys, &v);
                p->counts[j] = b.counts[x];
                if (st) memcpy(p->vals + (size_t)j * st, b.vals + (size_t)x * st, st * sizeof(double));
            }
            p->keysLen = keys.len;
            p->keys = realloc(keys.p, keys.len);
        }
        if (!p->bad && ctx_live(c)) part_put(p, plan_part_key(plan, a, si), &plan->kept, a->low);
        a->parts[si] = p;
    }
    free(counts);
    free(seen);
    free(list);
    free(lat);
    free(at);
    free(order);
    free(pairs);
    free(b.keys.p);
    free(b.counts);
    free(b.vals);
    free(levs);
    free(cols);
}
/******************************************************************************/
// The parts not kept, worked out by a few threads that each take the next segment, then help with the ones not done. A
// segment's columns are freed after its last search when it's a big one. Searches with the same aggregations, a graph
// for each of many values, share the pass: a segment's columns are read once for all of them.
typedef struct {
    pthread_mutex_t lock;
    HistSlots      *hs;         // each aggregation's
    int             next, left; // searches
} PartSeg;
typedef struct {
    Ctx            *ctx;
    PartPlan      **plans;      // each search's
    const CJ      **queries;
    int             nq;
    Bits           *bits;       // the only search's rows, NULL to work them out here
    PartSeg        *segs;
    int             next;       // the next segment
    pthread_mutex_t lock;       // ctx's error
} PartWork;
LOCAL void plan_seg(PartWork *w, Ctx *c, int si)
{
    PartSeg *ps = &w->segs[si];
    int qi;
    while (__atomic_load_n(&ps->next, __ATOMIC_RELAXED) < w->nq && (qi = __atomic_fetch_add(&ps->next, 1, __ATOMIC_RELAXED)) < w->nq && ctx_live(c)) {
        PartPlan *plan = w->plans[qi];
        if (plan->need[si]) {
            SR *sr = &c->srs[si];
            Bits own = w->bits ? NULL : eval_top(c, sr, w->queries[qi]);
            Bits rows = w->bits ? w->bits[si] : bits_any(own, sr->s->rows) ? own : NULL;
            if (plan->lev) plan_nest_seg(c, plan, si, rows);
            for (int i = 0; i < plan->na && !plan->lev && ctx_live(c); i++) {
                PartAgg *d = &plan->a[i];
                if (d->parts[si] || (plan->old[si] && d->roll)) continue;
                Part *p = plan_part(c, sr, d, rows, &ps->hs[d->kind == PART_PCT ? d->histAt : i], &ps->lock);
                if (!p->bad && ctx_live(c)) part_put(p, plan_part_key(plan, d, si), &d->kept, d->low);
                d->parts[si] = p;
            }
            free(own);
        }
        if (__atomic_sub_fetch(&ps->left, 1, __ATOMIC_ACQ_REL)) continue;
        for (int i = 0; i < plan->na; i++) hist_slots_free(&ps->hs[i]);
        memset(ps->hs, 0, sizeof(HistSlots) * plan->na);
        seg_done(c, &c->srs[si]);
    }
}
LOCAL void plan_work(void *arg, int thread)
{
    (void)thread;
    PartWork *w = arg;
    // its own scratch, a doc the viewer changed is read with it
    pthread_mutex_lock(&w->lock);
    Ctx c = *w->ctx;
    pthread_mutex_unlock(&w->lock);
    c.err = NULL;
    c.srcWant = NULL;
    memset(&c.a, 0, sizeof(c.a));
    c.codes = malloc(sizeof(uint32_t) * MAX_ROW_VALUES);
    c.codes2 = malloc(sizeof(uint32_t) * MAX_ROW_VALUES);
    int si;
    while ((si = __atomic_fetch_add(&w->next, 1, __ATOMIC_RELAXED)) < c.nsr && ctx_live(&c))
        if (w->segs[si].hs) plan_seg(w, &c, si);
    for (si = 0; w->nq > 1 && si < c.nsr && ctx_live(&c); si++)
        if (w->segs[si].hs) plan_seg(w, &c, si);
    free(c.codes);
    free(c.codes2);
    arena_free(&c.a);
    pthread_mutex_lock(&w->lock);
    if (c.err && !w->ctx->err) {
        w->ctx->err = c.err;
        w->ctx->status = c.status;
    } else free(c.err);
    pthread_mutex_unlock(&w->lock);
}
// A min or max of a column that goes with time, the first and last session's, is in the first or last few segments with a
// match: the footers say which can't have a lower or higher one, and theirs, two of the largest columns, aren't read.
typedef struct {
    int     si;
    int64_t bound;
} EndSeg;
LOCAL int qs_end(const void *a, const void *b)
{
    const EndSeg *x = a, *y = b;
    return x->bound != y->bound ? (x->bound < y->bound ? -1 : 1) : x->si - y->si;
}
#define ENDS_READ 8     // segments read one by one, any left that could have it are the threads'
LOCAL void plan_ends(Ctx *ctx, PartPlan *plan, PartAgg *d, Bits *bits)
{
    EndSeg *es = malloc(sizeof(EndSeg) * (plan->nsr ? plan->nsr : 1));
    // the old segments by themselves first, their roll-up is kept
    int have = 0, reads = 0;
    double best = 0;
    for (int old = 1; old >= 0; old--) {
        int n = 0;
        if (d->roll && d->roll->acc.count) {
            have = 1;
            best = d->end < 0 ? d->roll->acc.min : -d->roll->acc.max;
        }
        for (int si = 0; si < plan->nsr; si++) {
            if (plan->old[si] != old || (old && d->roll) || !plan->q[si]->text) continue;
            const Part *p = d->parts[si];
            if (p && p->acc.count) {
                const double v = d->end < 0 ? p->acc.min : -p->acc.max;
                if (!have || v < best) best = v;
                have = 1;
            }
            const Col *c = seg_col(ctx->srs[si].s, d->fields[0]);
            if (p || !bits[si] || !c || !c->ndict) continue;
            // a max is a min of the values negated, a bound that can't be is left for the threads
            if (c->minI == INT64_MIN) continue;
            es[n++] = (EndSeg){si, d->end < 0 ? c->minI : -c->maxI};
        }
        qsort(es, n, sizeof(EndSeg), qs_end);
        for (int i = 0; i < n && ctx_live(ctx); i++) {
            const int si = es[i].si;
            if (have && (double)es[i].bound >= best) {
                d->parts[si] = part_new();
                continue;
            }
            if (reads >= ENDS_READ) continue;
            reads++;
            Part *p = plan_part(ctx, &ctx->srs[si], d, bits[si], NULL, NULL);
            if (p->acc.count) {
                const double v = d->end < 0 ? p->acc.min : -p->acc.max;
                if (!have || v < best) best = v;
                have = 1;
            }
            if (!p->bad && ctx_live(ctx)) part_put(p, plan_part_key(plan, d, si), &d->kept, d->low);
            d->parts[si] = p;
        }
    }
    free(es);
}
// plans are of the same aggregations, one for each of the nq queries. bits is the only one's rows, or NULL
LOCAL void plan_compute(Ctx *ctx, PartPlan **plans, const CJ **queries, int nq, Bits *bits)
{
    PartPlan *plan = plans[0];
    int n = 0;
    size_t most = 0;
    for (int i = 0; bits && i < plan->na; i++)
        if (plan->a[i].end) plan_ends(ctx, plan, &plan->a[i], bits);
    for (int si = 0; bits && si < plan->nsr; si++) {
        int need = 0;
        for (int i = 0; i < plan->na; i++) need |= !plan->a[i].parts[si] && !(plan->old[si] && plan->a[i].roll);
        if (!need) plan->need[si] = 0;
    }
    GHashTable *fields = g_hash_table_new(ark_str_hash, g_str_equal);
    for (int i = 0; ctx->big && i < plan->na; i++) {
        if (plan->a[i].agg) agg_fields_one(plan->a[i].agg, fields);
    }
    for (const PartLevel *l = plan->lev; l; l = l->up) g_hash_table_add(fields, (gpointer)l->field);
    PartSeg *segs = calloc(plan->nsr ? plan->nsr : 1, sizeof(PartSeg));
    for (int si = 0; si < plan->nsr; si++) {
        int need = 0;
        for (int q = 0; q < nq; q++) need += plans[q]->need[si];
        if (!need) continue;
        pthread_mutex_init(&segs[si].lock, NULL);
        segs[si].hs = calloc(plan->na, sizeof(HistSlots));
        segs[si].left = nq;
        n += need;
        GHashTableIter it;
        gpointer k;
        ColNeed est = {0};
        g_hash_table_iter_init(&it, fields);
        while (g_hash_table_iter_next(&it, &k, NULL)) col_need(&est, ctx->srs[si].s, seg_col(ctx->srs[si].s, k), NULL);
        if (est.loads > most) most = est.loads;
    }
    g_hash_table_destroy(fields);
    int threads = n < loadThreads ? n : loadThreads;
    // as many at once as the column cache has room for
    if (ctx->big && most && (size_t)threads > arkstore_col_budget() / most) threads = (int)(arkstore_col_budget() / most);
    if (threads < 1) threads = 1;
    PartWork w = {.ctx = ctx, .plans = plans, .queries = queries, .nq = nq, .bits = bits, .segs = segs, .lock = PTHREAD_MUTEX_INITIALIZER};
    par_run(plan_work, &w, threads);
    for (int si = 0; si < plan->nsr; si++) {
        if (!segs[si].hs) continue;
        // a stopped search leaves some
        for (int i = 0; i < plan->na; i++) hist_slots_free(&segs[si].hs[i]);
        free(segs[si].hs);
        pthread_mutex_destroy(&segs[si].lock);
    }
    free(segs);
}
/******************************************************************************/
// Adding parts up: a hash of the values, which stay in their parts
typedef struct {
    size_t          cap;    // of slot, a power of 2
    uint32_t       *slot;   // an entry's number + 1
    uint32_t        n, room;
    uint32_t       *hash;
    const uint8_t **key;
    int64_t        *count;
    double         *vals;
    uint8_t        *seen;   // the roll-up has it too
} PartSum;
LOCAL uint32_t key_hash(const uint8_t *p, size_t n)
{
    uint64_t h = n * 0x9E3779B97F4A7C15ULL, w;
    for (; n >= 8; p += 8, n -= 8) {
        memcpy(&w, p, 8);
        h = (h ^ w) * 0xff51afd7ed558ccdULL;
        h ^= h >> 32;
    }
    w = 0;
    memcpy(&w, p, n);
    h = (h ^ w) * 0xff51afd7ed558ccdULL;
    h ^= h >> 32;
    h *= 0xc4ceb9fe1a85ec53ULL;
    return (uint32_t)(h >> 32);
}
// The key's entry, or the free slot for it in *at and -1
LOCAL int64_t sum_find(const PartSum *t, const uint8_t *key, size_t len, uint32_t h, size_t *at)
{
    size_t i = h & (t->cap - 1);
    for (; t->slot[i]; i = (i + 1) & (t->cap - 1)) {
        uint32_t e = t->slot[i] - 1;
        size_t l;
        if (t->hash[e] != h) continue;
        const uint8_t *k = key_get(t->key[e], &l);
        if (l == len && memcmp(k, key, len) == 0) return e;
    }
    *at = i;
    return -1;
}
LOCAL void sum_room(PartSum *t, size_t want, int stride)
{
    if (want > t->room) {
        size_t room = t->room ? t->room : 1024;
        while (room < want) room *= 2;
        t->room = room;
        t->hash = realloc(t->hash, room * sizeof(uint32_t));
        t->key = realloc(t->key, room * sizeof(uint8_t *));
        t->count = realloc(t->count, room * sizeof(int64_t));
        if (stride) t->vals = realloc(t->vals, room * stride * sizeof(double));
    }
    if (want * 2 <= t->cap) return;
    size_t cap = t->cap ? t->cap : 2048;
    while (cap < want * 2) cap *= 2;
    free(t->slot);
    t->slot = calloc(cap, sizeof(uint32_t));
    t->cap = cap;
    for (uint32_t e = 0; e < t->n; e++) {
        size_t i = t->hash[e] & (cap - 1);
        while (t->slot[i]) i = (i + 1) & (cap - 1);
        t->slot[i] = e + 1;
    }
}
// Only the values of one of nshard shards, by the hash's high bits as its low ones pick the slot. hash, when given, is
// each value's, worked out once for all the shards
LOCAL void sum_part(const PartAgg *d, PartSum *t, const Part *p, const uint32_t *hash, uint32_t shard, uint32_t nshard)
{
    int st = d->stride;
    if (!t->n) sum_room(t, p->n / nshard, st);
    const uint8_t *k = p->keys, *ks[PM_BATCH];
    uint32_t is[PM_BATCH], hs[PM_BATCH];
    // a few at a time: where each one's slot is, then its entry, then its key is asked for ahead of the find, which waits
    // on memory for all three
    for (uint32_t i = 0; i < p->n;) {
        int n = 0;
        for (; i < p->n && n < PM_BATCH; i++) {
            size_t len;
            const uint8_t *v = key_get(k, &len);
            const uint32_t h = hash ? hash[i] : key_hash(v, len);
            if (nshard <= 1 || ((uint64_t)h * nshard) >> 32 == shard) {
                ks[n] = k;
                hs[n] = h;
                is[n++] = i;
                if (t->cap) __builtin_prefetch(&t->slot[h & (t->cap - 1)]);
            }
            k = v + len;
        }
        for (int j = 0; j < n && t->cap; j++) {
            const uint32_t e = t->slot[hs[j] & (t->cap - 1)];
            if (!e) continue;
            __builtin_prefetch(&t->hash[e - 1]);
            __builtin_prefetch(&t->key[e - 1]);
            __builtin_prefetch(&t->count[e - 1], 1);
        }
        for (int j = 0; j < n && t->cap; j++) {
            const uint32_t e = t->slot[hs[j] & (t->cap - 1)];
            if (e) __builtin_prefetch(t->key[e - 1]);
        }
        for (int j = 0; j < n; j++) {
            size_t len, at;
            const uint8_t *v = key_get(ks[j], &len);
            const uint32_t h = hs[j], x = is[j];
            int64_t e = t->cap ? sum_find(t, v, len, h, &at) : -1;
            if (e >= 0) {
                t->count[e] += p->counts[x];
                if (st) vals_add(d, t->vals + e * st, p->vals + (size_t)x * st);
                continue;
            }
            if (t->n + 1 > t->room || ((size_t)t->n + 1) * 2 > t->cap) {
                sum_room(t, (size_t)t->n + 1, st);
                sum_find(t, v, len, h, &at);
            }
            e = t->n++;
            t->slot[at] = (uint32_t)e + 1;
            t->hash[e] = h;
            t->key[e] = ks[j];
            t->count[e] = p->counts[x];
            if (st) memcpy(t->vals + e * st, p->vals + (size_t)x * st, st * sizeof(double));
        }
    }
}
LOCAL void sum_free(PartSum *t)
{
    free(t->slot);
    free(t->hash);
    free(t->key);
    free(t->count);
    free(t->vals);
    free(t->seen);
}
// One part's bucket of a histogram, the parts' are sorted together so those of the same key are side by side
typedef struct {
    int64_t       k;
    uint32_t      n;
    const double *v;
} HistEnt;
LOCAL int qs_hist(const void *a, const void *b)
{
    const HistEnt *x = a, *y = b;
    return x->k < y->k ? -1 : x->k > y->k;
}
LOCAL void hist_add(GArray *l, const PartAgg *d, const Part *p)
{
    for (uint32_t i = 0; p && i < p->n; i++) {
        HistEnt e = {p->ks[i], p->counts[i], d->stride ? p->vals + (size_t)i * d->stride : NULL};
        g_array_append_val(l, e);
    }
}
// The old segments' terms added up, each thread its share of the values
typedef struct {
    const PartPlan *plan;
    const PartAgg  *d;
    const int      *cancel;
    uint32_t        nshard;
    uint32_t      **hash;   // each segment's values', with more than one shard
    PartBuf        *b;      // each shard's
    int             over;   // a count is past what a part holds
} RollWork;
LOCAL void roll_hash(void *arg, int si)
{
    RollWork *w = arg;
    const Part *p = w->plan->old[si] ? w->d->parts[si] : NULL;
    if (!p || !p->n || (w->cancel && __atomic_load_n(w->cancel, __ATOMIC_RELAXED))) return;
    uint32_t *hash = malloc(sizeof(uint32_t) * p->n);
    const uint8_t *k = p->keys;
    for (uint32_t i = 0; i < p->n; i++) {
        size_t len;
        const uint8_t *v = key_get(k, &len);
        hash[i] = key_hash(v, len);
        k = v + len;
    }
    w->hash[si] = hash;
}
LOCAL void roll_shard(void *arg, int shard)
{
    RollWork *w = arg;
    const PartAgg *d = w->d;
    PartBuf *b = &w->b[shard];
    int st = d->stride;
    PartSum t = {0};
    for (int si = 0; si < w->plan->nsr && !(w->cancel && __atomic_load_n(w->cancel, __ATOMIC_RELAXED)); si++)
        if (w->plan->old[si] && d->parts[si]) sum_part(d, &t, d->parts[si], w->hash[si], shard, w->nshard);
    for (uint32_t e = 0; e < t.n; e++) {
        size_t len;
        const uint8_t *v = key_get(t.key[e], &len);
        cb_putn(&b->keys, (const char *)t.key[e], v + len - t.key[e]);
        uint32_t i = pbuf_next(b, st);
        if (t.count[e] > UINT32_MAX) __atomic_store_n(&w->over, 1, __ATOMIC_RELAXED);
        b->counts[i] = (uint32_t)t.count[e];
        if (st) memcpy(b->vals + (size_t)i * st, t.vals + (size_t)e * st, st * sizeof(double));
    }
    sum_free(&t);
}
// 0 when a count is past what a part holds
LOCAL int roll_terms(Ctx *ctx, const PartPlan *plan, const PartAgg *d, Part *r)
{
    int st = d->stride;
    uint64_t values = 0;
    for (int si = 0; si < plan->nsr; si++)
        if (plan->old[si] && d->parts[si]) values += d->parts[si]->n;
    RollWork w = {.plan = plan, .d = d, .cancel = ctx->cancel, .nshard = values < 100000 ? 1 : loadThreads};
    w.b = calloc(w.nshard, sizeof(PartBuf));
    w.hash = calloc(plan->nsr + 1, sizeof(uint32_t *));
    if (w.nshard > 1) par_run(roll_hash, &w, plan->nsr);
    par_run(roll_shard, &w, w.nshard);
    for (int si = 0; si < plan->nsr; si++) free(w.hash[si]);
    free(w.hash);
    // the shards' one after another in the first's
    PartBuf *b = &w.b[0];
    size_t n = 0, keys = 0;
    for (uint32_t s = 0; s < w.nshard; s++) {
        n += w.b[s].n;
        keys += w.b[s].keys.len;
    }
    if (n > UINT32_MAX) w.over = 1;
    if (w.nshard > 1 && n && !w.over) {
        cb_need(&b->keys, keys - b->keys.len);
        b->counts = realloc(b->counts, n * sizeof(uint32_t));
        if (st) b->vals = realloc(b->vals, n * st * sizeof(double));
    }
    for (uint32_t s = 1; s < w.nshard; s++) {
        PartBuf *o = &w.b[s];
        if (o->n && !w.over) {
            cb_putn(&b->keys, o->keys.p, o->keys.len);
            memcpy(b->counts + b->n, o->counts, o->n * sizeof(uint32_t));
            if (st) memcpy(b->vals + (size_t)b->n * st, o->vals, (size_t)o->n * st * sizeof(double));
            b->n += o->n;
        }
        free(o->keys.p);
        free(o->counts);
        free(o->vals);
    }
    pbuf_part(b, st, r);
    free(w.b);
    return !w.over;
}
// Two percentiles parts as one, 0 when a count is past what a part holds
LOCAL int pct_join(const Part *a, const Part *b, Part *o)
{
    const size_t most = (size_t)a->n + b->n;
    const int hist = a->ks || b->ks;
    int fits = 1;
    o->vals = malloc(sizeof(double) * (most ? most : 1));
    o->counts = malloc(sizeof(uint32_t) * (most ? most : 1));
    if (hist) o->ks = malloc(sizeof(int64_t) * most);
    uint32_t n = 0;
    for (uint32_t i = 0, j = 0; i < a->n || j < b->n; n++) {
        int c = i >= a->n ? 1 : j >= b->n ? -1 : 0;
        if (!c && hist) c = a->ks[i] < b->ks[j] ? -1 : a->ks[i] > b->ks[j];
        if (!c) c = a->vals[i] < b->vals[j] ? -1 : a->vals[i] > b->vals[j];
        const Part *p = c <= 0 ? a : b;
        const uint32_t x = c <= 0 ? i : j;
        const uint64_t sum = (uint64_t)p->counts[x] + (c ? 0 : b->counts[j]);
        fits &= sum <= UINT32_MAX;
        o->vals[n] = p->vals[x];
        o->counts[n] = (uint32_t)sum;
        if (hist) o->ks[n] = p->ks[x];
        i += c <= 0;
        j += c >= 0;
    }
    o->n = o->nvals = n;
    o->vals = realloc(o->vals, sizeof(double) * (n ? n : 1));
    o->counts = realloc(o->counts, sizeof(uint32_t) * (n ? n : 1));
    if (hist) o->ks = realloc(o->ks, sizeof(int64_t) * (n ? n : 1));
    return fits;
}
// The old segments' into r, side by side ones joined until there's one
LOCAL int roll_pct(const PartPlan *plan, const PartAgg *d, Part *r)
{
    Part **l = malloc(sizeof(Part *) * (plan->nsr + 1));
    int n = 0, fits = 1;
    for (int si = 0; si < plan->nsr; si++) {
        Part *p = plan->old[si] ? d->parts[si] : NULL;
        if (!p || !p->n) continue;
        pthread_mutex_lock(&partLock);
        p->refs++;
        pthread_mutex_unlock(&partLock);
        l[n++] = p;
    }
    while (n > 1) {
        int m = 0;
        for (int i = 0; i < n; i += 2) {
            Part *o = l[i];
            if (i + 1 < n) {
                o = part_new();
                fits &= pct_join(l[i], l[i + 1], o);
                part_unref(l[i]);
                part_unref(l[i + 1]);
            }
            l[m++] = o;
        }
        n = m;
    }
    const Part none = {0};
    if (n) {
        fits &= pct_join(l[0], &none, r);
        part_unref(l[0]);
    }
    free(l);
    return fits;
}
// The old segments' parts added up, NULL when a count is past what a part holds: then they stay as they are
LOCAL Part *plan_roll(Ctx *ctx, const PartPlan *plan, const PartAgg *d)
{
    Part *r = part_new();
    int fits = 1, st = d->stride;
    HSet set = {0};
    GArray *hl = g_array_new(FALSE, FALSE, sizeof(HistEnt));
    for (int si = 0; si < plan->nsr; si++) {
        const Part *p = plan->old[si] ? d->parts[si] : NULL;
        if (!p) continue;
        r->bad |= p->bad;
        switch (d->kind) {
        case PART_COUNT: r->rows += p->rows; break;
        case PART_HIST: hist_add(hl, d, p); break;
        case PART_METRIC: metric_join(&r->acc, &p->acc); break;
        case PART_CARD: for (uint32_t i = 0; i < p->n; i++) hset_add(&set, (uint64_t)p->ks[i]); break;
        }
    }
    if (d->kind == PART_CARD) plan_card(&set, r);
    if (d->kind == PART_TERMS) fits = roll_terms(ctx, plan, d, r);
    if (d->kind == PART_PCT) fits = roll_pct(plan, d, r);
    if (d->kind == PART_HIST) {
        qsort(hl->data, hl->len, sizeof(HistEnt), qs_hist);
        PartBuf b = {0};
        r->ks = malloc(sizeof(int64_t) * (hl->len ? hl->len : 1));
        for (guint i = 0; i < hl->len && fits; i++) {
            const HistEnt *e = &g_array_index(hl, HistEnt, i);
            if (!b.n || r->ks[b.n - 1] != e->k) {
                uint32_t n = pbuf_next(&b, st);
                r->ks[n] = e->k;
                b.counts[n] = 0;
                if (st) vals_init(d, b.vals + (size_t)n * st);
            }
            fits = b.counts[b.n - 1] <= UINT32_MAX - e->n;
            b.counts[b.n - 1] += e->n;
            if (st) vals_add(d, b.vals + (size_t)(b.n - 1) * st, e->v);
        }
        pbuf_part(&b, st, r);
        r->ks = realloc(r->ks, sizeof(int64_t) * (r->n ? r->n : 1));
    }
    g_array_free(hl, TRUE);
    if (fits) return r;
    part_unref(r);
    return NULL;
}
/******************************************************************************/
// A terms bucket's place in the order as one number, a bigger one is earlier. Ones that are equal are ordered by
// bucket_cmp_order, and so is everything ordered by key
LOCAL double plan_rank(const PartAgg *d, int64_t count, const double *v)
{
    double x;
    if (d->om < 0) {
        if (strcmp(d->o.orderKey, "_count") != 0) return 0;
        x = (double)count;
    } else {
        x = v[d->slot[d->om]];
        switch (d->ss.ops[d->om]) {
        case SM_AVG:
            // none is last either way
            if (!v[d->slot[d->om] + 1]) return -INFINITY;
            x /= v[d->slot[d->om] + 1];
            break;
        case SM_MIN: if (isnan(x)) x = INFINITY; break;
        case SM_MAX: if (isnan(x)) x = -INFINITY; break;
        }
    }
    return d->o.desc ? x : -x;
}
typedef struct {
    double    *rank;     // the first pass
    double     loose;    // the highest of the values a cut roll-up doesn't have
    size_t     n;
    int64_t    total;
    double     cut;      // the second
    GPtrArray *list;     // the best size buckets, a heap with the worst on top once there are that many
    CBuf       kb;
} PartTop;
LOCAL void plan_bucket(const PartAgg *d, PartTop *top, const uint8_t *key, size_t len, int64_t count, const double *v)
{
    TVal kv;
    if (d->tf.any) {
        key_out(key, len, d->special, &top->kb, &kv);
        if (!term_filter_ok(&d->tf, &kv)) return;
    }
    if (top->rank) top->total += count;
    if (count < d->minDoc) return;
    double rank = plan_rank(d, count, v);
    if (top->rank) {
        top->rank[top->n++] = rank;
        return;
    }
    if (rank < top->cut || d->size <= 0) return;
    key_out(key, len, d->special, &top->kb, &kv);
    const int full = top->list->len >= (guint64)d->size;
    if (full && d->om < 0 && rank == top->cut && !d->o.nextra && !d->o.textKeys) {
        // millions can be tied with the last place, most are past the worst one's key and need no bucket
        TVal w;
        key_tval(((Bucket *)top->list->pdata[0])->key, &w);
        const int c = tval_cmp(&kv, &w);
        if ((strcmp(d->o.orderKey, "_count") != 0 && d->o.desc ? -c : c) >= 0) return;
    }
    Bucket *b = g_new0(Bucket, 1);
    b->key = tval_key(&kv);
    b->count = count;
    if (d->ss.nm) {
        b->acc = calloc(d->ss.nm, sizeof(SubAcc));
        vals_acc(d, v, b->acc);
    }
    if (d->om >= 0) {
        const SubAcc *a = &b->acc[d->om];
        int op = d->ss.ops[d->om];
        b->mcount = a->cnt;
        b->metric = op == SM_MIN ? a->min : op == SM_MAX ? a->max : op == SM_COUNT ? (double)a->cnt : a->sum;
    }
    Bucket **h = (Bucket **)top->list->pdata;
    if (full) {
        if (bucket_cmp_order(b, h[0], &d->o) >= 0) {
            bucket_free(b);
            return;
        }
        bucket_free(h[0]);
        h[0] = b;
        top_sift(h, top->list->len, 0, &d->o);
        return;
    }
    g_ptr_array_add(top->list, b);
    h = (Bucket **)top->list->pdata;
    const guint n = top->list->len;
    if (n == (guint64)d->size) for (guint i = n / 2; i-- > 0;) top_sift(h, n, i, &d->o);
}
// Every value of the roll-up and of the rest, added up
LOCAL void plan_each(const PartAgg *d, PartSum *t, PartTop *top)
{
    const Part *r = d->roll;
    int st = d->stride;
    double *tmp = st ? malloc(sizeof(double) * st) : NULL;
    const uint8_t *k = r ? r->keys : NULL;
    for (uint32_t i = 0; r && i < r->n; i++) {
        size_t len, at;
        const uint8_t *v = key_get(k, &len);
        int64_t count = r->counts[i], e = t->n ? sum_find(t, v, len, key_hash(v, len), &at) : -1;
        const double *vals = st ? r->vals + (size_t)i * st : NULL;
        if (e >= 0) {
            t->seen[e] = 1;
            count += t->count[e];
            if (st) {
                memcpy(tmp, vals, sizeof(double) * st);
                vals_add(d, tmp, t->vals + e * st);
                vals = tmp;
            }
        }
        plan_bucket(d, top, v, len, count, vals);
        k = v + len;
    }
    for (uint32_t e = 0; e < t->n; e++) {
        if (t->seen[e]) continue;
        size_t len;
        const uint8_t *v = key_get(t->key[e], &len);
        const double *vals = st ? t->vals + (size_t)e * st : NULL;
        if (top->rank && r && r->cut) top->loose = MAX(top->loose, plan_rank(d, t->count[e], vals));
        plan_bucket(d, top, v, len, t->count[e], vals);
    }
    free(tmp);
}
// Its buckets, NULL when the search has to be run again. *other gets the sessions of the values left out
LOCAL GPtrArray *plan_terms_top(Ctx *ctx, const PartPlan *plan, const PartAgg *d, int64_t *other)
{
    PartSum t = {0};
    for (int si = 0; si < plan->nsr; si++)
        if (d->parts[si]) sum_part(d, &t, d->parts[si], NULL, 0, 1);
    t.seen = calloc(t.n + 1, 1);
    PartTop top = {.rank = malloc(sizeof(double) * ((size_t)t.n + (d->roll ? d->roll->n : 0) + 1)), .cut = -INFINITY};
    plan_each(d, &t, &top);
    if ((int64_t)top.n > d->size) top.cut = kth_largest(top.rank, top.n, d->size - 1);
    free(top.rank);
    top.rank = NULL;
    if (d->roll && d->roll->cut) {
        // a value left out has at most bound in the old segments and loose in the others
        if ((int64_t)top.n <= d->size || !(d->roll->bound + top.loose < top.cut)) {
            part_forget(d->roll);
            ctx->again = 1;
            ctx_error(ctx, 500, "search again");
            sum_free(&t);
            free(top.kb.p);
            return NULL;
        }
        top.total += d->roll->rows;
    }
    GPtrArray *list = top.list = g_ptr_array_new();
    plan_each(d, &t, &top);
    sum_free(&t);
    buckets_top(list, d->size, &d->o);
    int64_t inTop = 0;
    for (guint i = 0; i < list->len; i++) inTop += ((Bucket *)g_ptr_array_index(list, i))->count;
    *other = top.total - inTop;
    free(top.kb.p);
    return list;
}
LOCAL void plan_out(Ctx *ctx, const PartPlan *plan, const PartAgg *d, CBuf *out);
LOCAL void plan_pct_out(const PartPlan *plan, const PartAgg *d, const CJ *of, CBuf *out);
LOCAL void plan_terms_out(Ctx *ctx, const PartPlan *plan, const PartAgg *d, CBuf *out)
{
    int64_t other = d->other;
    GPtrArray *list = d->top ? d->top : plan_terms_top(ctx, plan, d, &other);
    if (!list) return;
    cb_printf(out, "{\"doc_count_error_upper_bound\":0,\"sum_other_doc_count\":%lld,\"buckets\":[", (long long)other);
    for (guint i = 0; i < list->len; i++) {
        const Bucket *b = g_ptr_array_index(list, i);
        TVal kv;
        key_tval(b->key, &kv);
        cb_puts(out, i ? ",{\"key\":" : "{\"key\":");
        tval_json(&kv, out);
        if (kv.t == 'B') cb_printf(out, ",\"key_as_string\":\"%s\"", kv.i ? "true" : "false");
        cb_printf(out, ",\"doc_count\":%lld", (long long)b->count);
        if (d->ss.nm) {
            cb_putc(out, ',');
            ssubs_json(&d->ss, b->acc, out);
        }
        for (int k = 0; k < d->nnest; k++) {
            cb_putc(out, ',');
            cb_str(out, d->nest[k]->key, d->nest[k]->keyLen);
            cb_putc(out, ':');
            const PartAgg *u = &d->under[k]->a[d->underAt + i];
            if (u->kind == PART_PCT) plan_pct_out(d->under[k], u, d->of[k], out);
            else plan_out(ctx, d->under[k], u, out);
        }
        cb_putc(out, '}');
    }
    cb_puts(out, "]}");
    if (list == d->top) return;
    for (guint i = 0; i < list->len; i++) bucket_free(list->pdata[i]);
    g_ptr_array_free(list, TRUE);
}
// The values of one of a histogram's buckets in a part
typedef struct {
    int64_t k;
    VRun    run;
} PctEnt;
LOCAL int qs_pct(const void *a, const void *b)
{
    const PctEnt *x = a, *y = b;
    return x->k < y->k ? -1 : x->k > y->k;
}
LOCAL void pct_ents(GArray *l, const Part *p)
{
    for (uint32_t i = 0, e; p && i < p->n; i = e) {
        for (e = p->ks ? i + 1 : p->n; e < p->n && p->ks[e] == p->ks[i];) e++;
        PctEnt x = {p->ks ? p->ks[i] : 0, {.v = p->vals + i, .n = p->counts + i, .len = e - i}};
        g_array_append_val(l, x);
    }
}
// Every part's, by bucket. One that isn't in a histogram has one bucket, 0
LOCAL GArray *pct_all(const PartPlan *plan, const PartAgg *d)
{
    GArray *l = g_array_new(FALSE, FALSE, sizeof(PctEnt));
    pct_ents(l, d->roll);
    for (int si = 0; si < plan->nsr; si++) pct_ents(l, d->parts[si]);
    qsort(l->data, l->len, sizeof(PctEnt), qs_pct);
    return l;
}
// key's bucket, *at is where its values start in l and then the next one's. of are the metrics of the same values
LOCAL void pct_bucket(const CJ *spec, const CJ *of, GArray *l, guint *at, int64_t key, CBuf *out)
{
    while (*at < l->len && g_array_index(l, PctEnt, *at).k < key) ++*at;
    guint e = *at;
    uint64_t total = 0;
    SubAcc acc = {0};
    while (e < l->len && g_array_index(l, PctEnt, e).k == key) e++;
    VRun **heap = malloc(sizeof(VRun *) * (e - *at + 1));
    int hn = 0;
    for (; *at < e; ++*at) {
        VRun *r = &g_array_index(l, PctEnt, *at).run;
        for (size_t i = 0; i < r->len; i++) total += r->n[i];
        for (size_t i = 0; of && i < r->len; i++) acc.sum += r->v[i] * r->n[i];
        if (!hn || r->v[0] < acc.min) acc.min = r->v[0];
        if (!hn || r->v[r->len - 1] > acc.max) acc.max = r->v[r->len - 1];
        heap[hn++] = r;
    }
    acc.cnt = total;
    pct_write(spec, heap, hn, total, out);
    free(heap);
    for (const CJ *a = of ? of->child : NULL; a; a = a->next) {
        cb_putc(out, ',');
        sub_json(a, sm_op(metric_op(a)), &acc, out);
    }
}
LOCAL void plan_pct_out(const PartPlan *plan, const PartAgg *d, const CJ *of, CBuf *out)
{
    GArray *l = pct_all(plan, d);
    guint at = 0;
    pct_bucket(d->spec, of, l, &at, 0, out);
    g_array_free(l, TRUE);
}
LOCAL void plan_hist_out(Ctx *ctx, const PartPlan *plan, const PartAgg *d, CBuf *out)
{
    GArray *l = g_array_new(FALSE, FALSE, sizeof(HistEnt));
    hist_add(l, d, d->roll);
    for (int si = 0; si < plan->nsr; si++) hist_add(l, d, d->parts[si]);
    qsort(l->data, l->len, sizeof(HistEnt), qs_hist);
    double *vals = malloc(sizeof(double) * (d->stride + 1));
    SubAcc *acc = calloc(d->ss.nm + 1, sizeof(SubAcc));
    GArray *pct[NEST_AGGS];
    guint at[NEST_AGGS] = {0};
    for (int k = 0; k < d->nnest; k++) pct[k] = pct_all(plan, &plan->a[d->histAt + k]);
    int n = 0;
    cb_puts(out, "{\"buckets\":[");
    for (guint i = 0; i < l->len; n++) {
        const HistEnt *e = &g_array_index(l, HistEnt, i);
        int64_t key = e->k, count = 0;
        vals_init(d, vals);
        for (; i < l->len && g_array_index(l, HistEnt, i).k == key; i++) {
            count += g_array_index(l, HistEnt, i).n;
            if (d->stride) vals_add(d, vals, g_array_index(l, HistEnt, i).v);
        }
        cb_printf(out, "%s{\"key\":%lld", n ? "," : "", (long long)key);
        if (d->isDate) {
            cb_puts(out, ",\"key_as_string\":");
            iso_time(key, out);
        }
        cb_printf(out, ",\"doc_count\":%lld", (long long)count);
        if (d->ss.nm) {
            vals_acc(d, vals, acc);
            cb_putc(out, ',');
            ssubs_json(&d->ss, acc, out);
        }
        for (int k = 0; k < d->nnest; k++) {
            cb_putc(out, ',');
            cb_str(out, d->nest[k]->key, d->nest[k]->keyLen);
            cb_putc(out, ':');
            pct_bucket(cj_get(d->nest[k], "percentiles"), d->of[k], pct[k], &at[k], key, out);
        }
        cb_putc(out, '}');
    }
    for (int k = 0; k < d->nnest; k++) g_array_free(pct[k], TRUE);
    cb_puts(out, "]}");
    if (n > HIST_MAX_BUCKETS)
        ctx_error(ctx, 400, "Trying to create too many buckets. Must be less than or equal to: [%d]", HIST_MAX_BUCKETS);
    free(vals);
    free(acc);
    g_array_free(l, TRUE);
}
// A roll-up of millions of values is a lot to keep and to go through for a top 20, so only its top ones are kept, for one
// order. The top of the old and new segments together is still exact: a value left out has at most bound in the old ones, so
// when that and the most any such value has in the new ones is less than the last place, none is in the top. When it isn't
// the search is run again with every value, ctx->again. NULL when most values are tied, with which it'd never work.
#define CUT_FROM 65536
#define CUT_KEEP 16384
LOCAL Part *part_cut(const PartAgg *d, const Part *r)
{
    const int st = d->stride;
    double *rank = malloc(sizeof(double) * 2 * r->n), *sel = rank + r->n;
    for (uint32_t i = 0; i < r->n; i++) rank[i] = plan_rank(d, r->counts[i], st ? r->vals + (size_t)i * st : NULL);
    memcpy(sel, rank, sizeof(double) * r->n);
    const double cut = kth_largest(sel, r->n, CUT_KEEP);
    int64_t n = 0;
    for (uint32_t i = 0; i < r->n; i++) n += rank[i] > cut;
    Part *c = NULL;
    if (n > d->size) {
        c = part_new();
        c->cut = 1;
        c->bound = MAX(cut, 0);
        PartBuf b = {0};
        const uint8_t *k = r->keys;
        for (uint32_t i = 0; i < r->n; i++) {
            size_t len;
            const uint8_t *v = key_get(k, &len);
            if (rank[i] > cut) {
                cb_putn(&b.keys, (const char *)k, v + len - k);
                const uint32_t x = pbuf_next(&b, st);
                b.counts[x] = r->counts[i];
                if (st) memcpy(b.vals + (size_t)x * st, r->vals + (size_t)i * st, st * sizeof(double));
            } else c->rows += r->counts[i];
            k = v + len;
        }
        pbuf_part(&b, st, c);
    }
    free(rank);
    return c;
}
// Adds up the roll-ups that aren't kept
LOCAL void plan_rolls(Ctx *ctx, PartPlan *plan)
{
    for (int i = 0; i < plan->na && plan->nold && ctx_live(ctx); i++) {
        PartAgg *d = &plan->a[i];
        if (d->roll || !(d->roll = plan_roll(ctx, plan, d))) continue;
        // a cancelled one is short
        int cut = 0;
        if (!d->roll->bad && ctx_live(ctx)) {
            Part *c = d->cutKey && d->roll->n > CUT_FROM ? part_cut(d, d->roll) : NULL;
            if (c) {
                cut = 1;
                part_put(c, d->cutKey, NULL, d->low);
                d->cutKey = NULL;
                part_unref(c);
            }
            // every value too when that's not much, for another order
            if (!c || part_bytes(d->roll) < __atomic_load_n(&partMax, __ATOMIC_RELAXED) / 16) {
                part_put(d->roll, d->rollKey, plan->lev ? &plan->keptRolls : NULL, d->low);
                d->rollKey = NULL;
            }
        }
        for (int si = 0; si < plan->nsr; si++) {
            if (!plan->old[si]) continue;
            // the cut one, or many small ones, answers until there's another old day, its large parts are the first to go
            if ((cut || plan->lev) && d->parts[si]) part_last(d->parts[si]);
            part_unref(d->parts[si]);
            d->parts[si] = NULL;
        }
    }
}
// The sessions that match, when the segment cache counts them
LOCAL uint64_t plan_total(const PartPlan *plan)
{
    const PartAgg *d = &plan->a[plan->na - 1];
    uint64_t n = d->roll ? d->roll->rows : 0;
    for (int si = 0; si < plan->nsr; si++) n += d->parts[si] ? d->parts[si]->rows : 0;
    return n;
}
LOCAL void plan_out(Ctx *ctx, const PartPlan *plan, const PartAgg *d, CBuf *out)
{
    if (d->kind == PART_TERMS) {
        plan_terms_out(ctx, plan, d, out);
        return;
    }
    if (d->kind == PART_HIST) {
        plan_hist_out(ctx, plan, d, out);
        return;
    }
    if (d->kind == PART_CARD) {
        // the roll-up's are one list, the rest are the ones it doesn't have
        HSet set = {0};
        const Part *r = d->roll;
        for (int si = 0; si < plan->nsr; si++) {
            const Part *p = d->parts[si];
            for (uint32_t i = 0; p && i < p->n; i++)
                if (!r || !bsearch(&p->ks[i], r->ks, r->n, sizeof(int64_t), qs_i64)) hset_add(&set, (uint64_t)p->ks[i]);
        }
        cb_printf(out, "{\"value\":%llu}", (unsigned long long)(set.n + (r ? r->n : 0)));
        free(set.k);
        return;
    }
    if (d->kind == PART_PCT) {
        plan_pct_out(plan, d, NULL, out);
        return;
    }
    MetricAcc m = {0};
    if (d->roll) metric_join(&m, &d->roll->acc);
    for (int si = 0; si < plan->nsr; si++)
        if (d->parts[si]) metric_join(&m, &d->parts[si]->acc);
    metric_out(d->mop, d->spec, &m, out);
}
/******************************************************************************/
LOCAL void ctx_close(Ctx *ctx)
{
    ctx_unsnap(ctx);
    // its segments are free to evict now
    if (ctx->db) admit_freed(arkstore_trim(ctx->db));
    free(ctx->codes);
    free(ctx->codes2);
    if (ctx->srcWant) g_hash_table_destroy(ctx->srcWant);
    arena_free(&ctx->a);
    free(ctx->err);
}
/******************************************************************************/
// Copying JSON text without the *Tokens members of its objects, everything else byte for byte. Returns the end of the
// value at p, NULL if it isn't JSON.
LOCAL const char *json_ws(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    return p;
}
LOCAL const char *json_string_end(const char *p)
{
    for (p++; *p && *p != '"'; p++)
        if (*p == '\\' && p[1]) p++;
    return *p == '"' ? p + 1 : NULL;
}
LOCAL const char *json_strip_tokens(const char *p, CBuf *b)
{
    p = json_ws(p);
    if (*p == '{' || *p == '[') {
        const char close = *p == '{' ? '}' : ']';
        const int obj = *p == '{';
        cb_putc(b, *p);
        p = json_ws(p + 1);
        int first = 1;
        while (*p && *p != close) {
            const char *key = NULL, *keyEnd = NULL;
            if (obj) {
                if (*p != '"' || !(keyEnd = json_string_end(p))) return NULL;
                key = p;
                p = json_ws(keyEnd);
                if (*p != ':') return NULL;
                p = json_ws(p + 1);
            }
            // a member named ...Tokens is skipped, its value read into a scratch buffer
            int skip = obj && keyEnd - key >= 8 && memcmp(keyEnd - 7, "Tokens\"", 7) == 0;
            CBuf scratch = {0};
            size_t mark = b->len;
            if (!skip) {
                if (!first) cb_putc(b, ',');
                if (obj) {
                    cb_putn(b, key, keyEnd - key);
                    cb_putc(b, ':');
                }
            }
            p = json_strip_tokens(p, skip ? &scratch : b);
            free(scratch.p);
            if (!p) {
                b->len = mark;
                return NULL;
            }
            if (!skip) first = 0;
            p = json_ws(p);
            if (*p == ',') p = json_ws(p + 1);
        }
        if (*p != close) return NULL;
        cb_putc(b, close);
        return p + 1;
    }
    const char *e = p;
    if (*p == '"') e = json_string_end(p);
    else
        while (*e && *e != ',' && *e != '}' && *e != ']' && *e != ' ' && *e != '\t' && *e != '\n' && *e != '\r') e++;
    if (!e || e == p) return NULL;
    cb_putn(b, p, e - p);
    return e;
}
/******************************************************************************/
// Every doc of an index with the viewer's changes, as OpenSearch/Elasticsearch bulk index lines for esIndex, a segment
// at a time so its columns can go once it's written. Without tokens the *Tokens fields are left out, OpenSearch and
// Elasticsearch make them from the field with copy_to. The docs written, -1 with err on an error.
int64_t arkstore_export(ArkstoreDb *db, const char *index, const char *esIndex, int tokens, FILE *out, char **err)
{
    Ctx ctx = {0};
    CBuf ib = {0};
    cb_putc(&ib, '[');
    cb_str(&ib, index, strlen(index));
    cb_putc(&ib, ']');
    const char *perr = NULL;
    CJ *indices = cj_parse(&ctx.a, ib.p, ib.len, &perr);
    free(ib.p);
    if (!indices || !ctx_open(&ctx, db, indices)) {
        if (err) *err = arkstore_strerr("%s: %s", index, ctx.err ? ctx.err : "can't be read");
        ctx_close(&ctx);
        return -1;
    }
    // a search treats a missing index as no docs, an export says so
    if (!ctx.ixs || ctx.ixs->len == 0) {
        if (err) *err = arkstore_strerr("%s: no such index", index);
        ctx_close(&ctx);
        return -1;
    }
    // a search answers without a segment that won't open and says so in _shards; an export short of it would look whole
    if (ctx.missing) {
        if (err) *err = arkstore_strerr("%s: %d of its segments won't open, arkstoretool verify lists them", index, ctx.missing);
        ctx_close(&ctx);
        return -1;
    }
    int64_t docs = 0;
    CBuf b = {0}, idb = {0};
    for (int si = 0; si < ctx.nsr; seg_done(&ctx, &ctx.srs[si]), si++) {
        SR *sr = &ctx.srs[si];
        // a column that won't read whole would be exported as missing or empty strings, and a restore keeps that loss
        for (int ci = 0; ci < sr->s->ncols; ci++) {
            Col *c = &sr->s->cols[ci];
            if (!seg_load_col(sr->s, c) || !seg_load_dict(sr->s, c) || ((c->type == T_KEYWORD || c->type == T_RAW) && !col_kw_all(sr->s, c))) {
                if (err) *err = arkstore_strerr("%s: segment %s column %s is damaged, arkstoretool verify lists it", index, sr->s->name, c->name);
                free(b.p);
                free(idb.p);
                ctx_close(&ctx);
                return -1;
            }
        }
        for (uint32_t row = 0; row < sr->s->rows; row++) {
            const char *id = row_id(&ctx, sr->s, row, &idb);
            if (id && sr->ov && g_hash_table_contains(sr->ov->deleted, id)) continue;
            cb_puts(&b, "{\"index\":{\"_index\":");
            cb_str(&b, esIndex, strlen(esIndex));
            if (id) {
                cb_puts(&b, ",\"_id\":");
                cb_str(&b, id, idb.len);
            }
            cb_puts(&b, "}}\n");
            GPtrArray *entries = doc_entries(&ctx, sr, row, id, NULL, NULL);
            for (guint i = 0; !tokens && i < entries->len;) {
                Entry *e = g_ptr_array_index(entries, i);
                if (g_str_has_suffix(e->name, "Tokens")) {
                    g_ptr_array_remove_index(entries, i);
                    continue;
                }
                // objects keep theirs inside: an array of objects kept as its JSON (dns's hostTokens), or one per
                // fragment once the overlay changed it
                for (guint f = 0; f < e->frags->len; f++) {
                    const char *fr = g_ptr_array_index(e->frags, f);
                    if ((fr[0] != '{' && fr[0] != '[') || !strstr(fr, "Tokens\"")) continue;
                    CBuf jb = {0};
                    if (json_strip_tokens(fr, &jb)) {
                        cb_need(&jb, 0);
                        jb.p[jb.len] = 0;
                        g_free(e->frags->pdata[f]);
                        e->frags->pdata[f] = g_strdup(jb.p);
                    }
                    free(jb.p);
                }
                i++;
            }
            write_entries(entries, &b);
            g_ptr_array_free(entries, TRUE);
            cb_putc(&b, '\n');
            docs++;
            if (b.len >= (1 << 20)) {
                if (fwrite(b.p, 1, b.len, out) != b.len) docs = -1;
                b.len = 0;
                if (docs < 0) break;
            }
        }
        if (docs < 0) break;
    }
    if (docs >= 0 && b.len && fwrite(b.p, 1, b.len, out) != b.len) docs = -1;
    if (docs < 0 && err) *err = arkstore_strerr("%s: writing failed", index);
    free(b.p);
    free(idb.p);
    ctx_close(&ctx);
    return docs;
}
/******************************************************************************/
// The search's own aggregations, those in plan from their parts
LOCAL void run_top_aggs(Ctx *ctx, const CJ *aggs, const PartPlan *plan, Bits *bits, CBuf *out)
{
    ctx->aggDepth++;
    cb_putc(out, '{');
    int i = 0;
    for (const CJ *a = aggs->child; a && ctx_live(ctx); a = a->next) {
        if (a != aggs->child) cb_putc(out, ',');
        cb_str(out, a->key, a->keyLen);
        cb_putc(out, ':');
        if (plan && i < plan->na && plan->a[i].agg == a) plan_out(ctx, plan, &plan->a[i++], out);
        else run_agg(ctx, a, bits, NULL, out);
    }
    cb_putc(out, '}');
    ctx->aggDepth--;
}
// After the aggregations, which can find a damaged column too: a segment with one answered without its values
LOCAL void write_shards(const Ctx *ctx, CBuf *out)
{
    int damaged = 0;
    for (int si = 0; si < ctx->nsr; si++)
        damaged += __atomic_load_n(&ctx->srs[si].s->damaged, __ATOMIC_ACQUIRE) != 0;
    if (!ctx->missing && !damaged) return;
    cb_printf(out, ",\"_shards\":{\"total\":%d,\"successful\":%d,\"skipped\":0,\"failed\":%d,\"failures\":[",
              ctx->nsr + ctx->missing, ctx->nsr - damaged, ctx->missing + damaged);
    if (ctx->missing)
        cb_printf(out, "{\"reason\":{\"type\":\"segment_unreadable\",\"reason\":\"arkstore segments listed in the catalog won't open, run arkstoretool verify\"}}");
    if (damaged)
        cb_printf(out, "%s{\"reason\":{\"type\":\"segment_damaged\",\"reason\":\"arkstore segments have a damaged column, their sessions are missing its values, run arkstoretool verify\"}}", ctx->missing ? "," : "");
    cb_printf(out, "]}");
}
// Closes ctx. The answer, kept under ckey, or its error
LOCAL char *search_end(Ctx *ctx, CBuf *out, char *ckey, size_t *outLen)
{
    char *ret;
    pthread_mutex_lock(&partLock);
    partCounts.hits += ctx->partHits;
    partCounts.misses += ctx->partMisses;
    pthread_mutex_unlock(&partLock);
    if (ctx->err) {
        free(out->p);
        ret = arkstore_error_json(ctx->status ? ctx->status : 500, ctx->status == 400 ? "search_phase_execution_exception" : "exception", ctx->err, outLen);
    } else {
        ret = out->p;
        if (outLen) *outLen = out->len;
        if (ckey) {
            cache_put(ckey, out->p, out->len);
            ckey = NULL;
        }
    }
    free(ckey);
    ctx_close(ctx);
    return ret;
}
// Finds what's kept for each search, *need gets the segments any of them needs
LOCAL int plans_look(Ctx *ctx, PartPlan **plans, const CJ **queries, int nq, uint8_t **need)
{
    int any = 0;
    ctx->partHits = ctx->partMisses = 0;
    free(*need);
    *need = calloc(ctx->nsr ? ctx->nsr : 1, 1);
    for (int q = 0; q < nq; q++) {
        plan_forget(plans[q]);
        plan_look(ctx, plans[q], queries[q]);
        for (int si = 0; si < ctx->nsr; si++) any |= (*need)[si] |= plans[q]->need[si];
    }
    ctx->need = *need;
    return any;
}
typedef struct {
    PartPlan **plans;
    const CJ **queries;
    int        nq;
    uint8_t  **need;
} ManyLook;
LOCAL int many_look(Ctx *ctx, void *arg)
{
    ManyLook *m = arg;
    return plans_look(ctx, m->plans, m->queries, m->nq, m->need);
}
// The request's "queries": many searches of the same aggregations and no hits, answered from one pass over the segments.
// {"responses":[...]} in their order, or {"responses":null} when the segment cache can't do the aggregations, and the
// caller searches one at a time.
LOCAL char *search_many(Ctx *ctx, const CJ *r, char *ckey, size_t *outLen)
{
    const CJ *list = cj_get(r, "queries"), *aggs = cj_get(r, "aggs"), *rest = NULL;
    int nq = list->type == CJ_ARR ? (int)list->len : 0, shared = nq > 0;
    const CJ **queries = calloc(nq ? nq : 1, sizeof(CJ *));
    PartPlan **plans = calloc(nq ? nq : 1, sizeof(PartPlan *));
    uint8_t *need = NULL;
    const CJ *q = list->child;
    for (int i = 0; i < nq && shared && ctx_live(ctx); i++, q = q->next) {
        const char *bad = q->type != CJ_NULL ? query_check(q, 0) : NULL;
        if (bad) ctx_error(ctx, 400, "%s", bad);
        queries[i] = q;
        plans[i] = plan_make(ctx, aggs, 0, 0, &rest);
        shared = plans[i] && !rest;
    }
    size_t est = 0;
    int admitted = 0;
    if (shared && ctx_live(ctx)) {
        // any of them, for the columns all of them read
        CJ arr = *list, any = {.type = CJ_OBJ, .len = 1, .child = &arr};
        arr.key = "or";
        arr.keyLen = 2;
        arr.next = NULL;
        ManyLook look = {plans, queries, nq, &need};
        AdmitReq req = {.indices = cj_get(r, "indices"), .query = &any, .aggs = aggs, .plan = plans[0], .look = many_look, .arg = &look};
        admitted = ctx_admit(ctx, &req, &est);
        if (ctx_live(ctx)) preload_query(ctx, &any);
        if (ctx_live(ctx)) plan_compute(ctx, plans, queries, nq, NULL);
    }
    CBuf out = {0};
    cb_puts(&out, shared ? "{\"responses\":[" : "{\"responses\":null");
    for (int i = 0; shared && i < nq && ctx_live(ctx); i++) {
        plan_rolls(ctx, plans[i]);
        cb_printf(&out, "%s{\"hits\":{\"total\":%llu,\"hits\":[]}", i ? "," : "", (unsigned long long)plan_total(plans[i]));
        if (aggs && aggs->len) {
            cb_puts(&out, ",\"aggregations\":");
            run_top_aggs(ctx, aggs, plans[i], NULL, &out);
        }
        write_shards(ctx, &out);
        cb_putc(&out, '}');
    }
    cb_puts(&out, shared ? "]}" : "}");
    for (int i = 0; i < nq; i++) plan_free(plans[i]);
    free(plans);
    free(queries);
    ctx->need = NULL;
    free(need);
    char *ret = search_end(ctx, &out, ckey, outLen);
    if (admitted) ctx_admit_done(est);
    return ret;
}
typedef struct {
    PartPlan *plan;    // NULL when the segment cache does none of it
    const CJ *query;
    int       part;    // it does all of it
    int       hits, misses;    // nest_look's last
} OneLook;
LOCAL int one_look(Ctx *ctx, void *arg)
{
    OneLook *o = arg;
    if (!o->plan) return 1;
    ctx->partHits = ctx->partMisses = 0;
    plan_forget(o->plan);
    plan_look(ctx, o->plan, o->query);
    if (!o->part) return 1;
    ctx->need = o->plan->need;
    return memchr(o->plan->need, 1, o->plan->nsr) != NULL;
}
// The values under a terms' own, a level at a time: each level's buckets say what the next one's are under. It's looked for,
// admitted and worked out like a search of its own, one look can't say what it needs.
LOCAL int nest_look(Ctx *ctx, void *arg)
{
    OneLook *o = arg;
    ctx->partHits -= o->hits;
    ctx->partMisses -= o->misses;
    const int hits = ctx->partHits, misses = ctx->partMisses;
    plan_forget(o->plan);
    plan_look(ctx, o->plan, o->query);
    o->hits = ctx->partHits - hits;
    o->misses = ctx->partMisses - misses;
    ctx->need = o->plan->need;
    return memchr(o->plan->need, 1, o->plan->nsr) != NULL;
}
// a are the na terms of from that have the same ones under them
LOCAL void nest_run(Ctx *ctx, const PartPlan *from, PartAgg *a, int na, const CJ *aggs, const CJ *query, const CJ *indices)
{
    if (a->kind != PART_TERMS || !a->nnest) return;
    int n = 0;
    for (int i = 0; i < na && ctx_live(ctx); i++) {
        a[i].top = plan_terms_top(ctx, from, &a[i], &a[i].other);
        a[i].underAt = n;
        n += a[i].top ? a[i].top->len : 0;
    }
    for (int k = 0; k < a->nnest && n && ctx_live(ctx); k++) {
        PartPlan *plan = calloc(1, sizeof(PartPlan));
        for (int i = 0; i < na; i++) a[i].under[k] = plan;
        plan->a = calloc(n, sizeof(PartAgg));
        PartLevel *lev = plan->lev = calloc(1, sizeof(PartLevel));
        lev->field = a->fields[0];
        lev->val = calloc(n, sizeof(GBytes *));
        lev->parent = calloc(n, sizeof(uint32_t));
        lev->up = from->lev;
        int ok = 1;
        for (int i = 0; i < na && ok; i++) {
            for (guint b = 0; b < a[i].top->len && ok; b++) {
                PartAgg *u = &plan->a[plan->na];
                GBytes *val = ((Bucket *)a[i].top->pdata[b])->key;
                lev->val[plan->na] = val;
                lev->parent[plan->na++] = i;
                if (!(ok = plan_agg(ctx, a[i].nest[k], u, NEST_MAX))) break;
                gsize len;
                const uint8_t *v = g_bytes_get_data(val, &len);
                CBuf kb = {0};
                if (a[i].path) cb_puts(&kb, a[i].path);
                cb_puts(&kb, "under ");
                cb_str(&kb, lev->field, strlen(lev->field));
                cb_putc(&kb, ' ');
                for (gsize x = 0; x < len; x++) cb_printf(&kb, "%02x", v[x]);
                cb_putc(&kb, ' ');
                cb_putc(&kb, 0);
                u->path = kb.p;
                char *key = g_strconcat(u->path, u->key, NULL);
                free(u->key);
                u->key = strdup(key);
                g_free(key);
            }
        }
        OneLook look = {.plan = plan, .query = query};
        AdmitReq req = {.indices = indices, .query = query, .aggs = aggs, .look = nest_look, .arg = &look};
        size_t est = 0;
        const int admitted = ok ? ctx_admit(ctx, &req, &est) : 0;
        // it may have other segments than the plan was made with, or the viewer has changed one of the fields in them
        for (const PartLevel *l = lev; l && ok; l = l->up) ok = plan_nest_ok(ctx, l->field);
        const PartAgg *u = plan->a;
        if (ok) ok = u->kind == PART_PCT ? plan_col_ok(ctx, u->fields[0], T_INT) : plan_nest_ok(ctx, u->fields[0]);
        for (int m = 0; m < u->ss.nm && ok; m++) ok = plan_col_ok(ctx, u->ss.mf[m], T_INT);
        if (!ok && ctx_live(ctx)) {
            ctx->again = 1;
            ctx_error(ctx, 500, "search again");
        }
        if (ctx_live(ctx)) preload_query(ctx, query);
        if (ctx_live(ctx)) plan_compute(ctx, &plan, &query, 1, NULL);
        if (ctx_live(ctx)) plan_rolls(ctx, plan);
        if (admitted) ctx_admit_done(est);
        if (ctx_live(ctx)) nest_run(ctx, plan, plan->a, n, aggs, query, indices);
    }
}
LOCAL char *search_run(ArkstoreDb *db, const char *req, size_t len, size_t *outLen, const int *cancel, int noCut, int *again)
{
    Ctx ctx = {.cancel = cancel, .noCut = noCut};
    const char *perr = NULL;
    CJ *r = cj_parse(&ctx.a, req, len, &perr);
    if (!r || r->type != CJ_OBJ) {
        arena_free(&ctx.a);
        return arkstore_error_json(400, "parse_exception", perr ? perr : "request isn't an object", outLen);
    }
    ctx_open(&ctx, db, cj_get(r, "indices"));
    ctx.withDeleted = cj_get(r, "deleted") && cj_get(r, "deleted")->type == CJ_TRUE;
    char *ckey = NULL;
    if (ctx_live(&ctx) && __atomic_load_n(&cacheMax, __ATOMIC_RELAXED)) {
        CBuf kb = {0};
        cb_printf(&kb, "%p\n", (void *)db);
        cb_putn(&kb, req, len);
        for (int si = 0; si < ctx.nsr; si++)
            cb_printf(&kb, "\n%s %s %llu", ctx.srs[si].index, ctx.srs[si].s->name, (unsigned long long)(ctx.srs[si].ov ? ctx.srs[si].ov->gen : 0));
        cb_putc(&kb, 0);
        size_t hitLen = 0;
        char *hit = cache_get(kb.p, &hitLen);
        if (hit) {
            free(kb.p);
            ctx_close(&ctx);
            if (outLen) *outLen = hitLen;
            return hit;
        }
        ckey = kb.p;
    }
    if (cj_get(r, "queries")) {
        char *many = search_many(&ctx, r, ckey, outLen);
        *again = ctx.again;
        return many;
    }
    const CJ *query = cj_get(r, "query");
    if (query && query->type != CJ_NULL) {
        const char *qbad = query_check(query, 0);
        if (qbad) ctx_error(&ctx, 400, "%s", qbad);
    }
    int64_t from = cj_int(cj_get(r, "from"), 0), size = cj_int(cj_get(r, "size"), 10);
    if (from < 0) from = 0;
    if (size < 0) size = 0;
    const CJ *srcSpec = cj_get(r, "_source");
    const char *srcBad = source_check(srcSpec);
    if (srcBad && ctx_live(&ctx)) ctx_error(&ctx, 400, "%s", srcBad);

    SortKey keys[MAX_SORT];
    int nkeys = 0;
    for (const CJ *k = cj_get(r, "sort") ? cj_get(r, "sort")->child : NULL; k && nkeys < MAX_SORT; k = k->next) {
        const char *f = cj_str(cj_get(k, "field"), NULL);
        if (!f) continue;
        keys[nkeys].field = strcmp(f, "id") == 0 ? "_id" : f;
        keys[nkeys].desc = g_ascii_strcasecmp(cj_str(cj_get(k, "order"), "asc"), "desc") == 0;
        nkeys++;
    }
    SortCtx sc = {keys, nkeys, {0}};

    const CJ *aggs = cj_get(r, "aggs");
    if (!aggs) aggs = cj_get(r, "aggregations");
    // what the segment cache has needn't be worked out: only the segments it lacks something of are read, unless the search
    // wants sessions or an aggregation it doesn't do
    const CJ *rest = aggs && aggs->len ? aggs : NULL;
    PartPlan *plan = ctx_live(&ctx) ? plan_make(&ctx, aggs, from + size > 0, 1, &rest) : NULL;
    int part = plan && from + size == 0 && !rest;
    OneLook look = {.plan = plan, .query = query, .part = part};
    AdmitReq req1 = {.indices = cj_get(r, "indices"), .query = query, .aggs = aggs, .keys = keys, .nkeys = nkeys, .k = from + size,
                     .plan = plan, .look = one_look, .arg = &look};
    size_t est = 0;
    int admitted = ctx_admit(&ctx, &req1, &est);

    Bits *bits = calloc(ctx.nsr ? ctx.nsr : 1, sizeof(Bits));
    uint64_t total = 0;
    // the viewer's own limit, ES answers past its window with the same error
    if (from > HITS_WINDOW || size > HITS_WINDOW || from + size > HITS_WINDOW)
        ctx_error(&ctx, 400, "Result window is too large, from + size must be less than or equal to: [%d]", HITS_WINDOW);
    uint64_t k = ctx.err ? 0 : (uint64_t)(from + size);
    // a refused request answers at once, without running its query
    if (!ctx.err) {
        preload_query(&ctx, query);
        eval_parallel(&ctx, query, bits);
    }
    GArray *cands = g_array_new(FALSE, FALSE, sizeof(Cand));
    for (int si = 0; si < ctx.nsr && ctx_live(&ctx); seg_done(&ctx, &ctx.srs[si]), si++) {
        SR *sr = &ctx.srs[si];
        Seg *s = sr->s;
        if (ctx.need && !ctx.need[si]) continue;
        if (!bits[si]) bits[si] = eval_top(&ctx, sr, query);
        uint64_t n = bits_count(bits[si], s->rows);
        total += n;
        // a segment without a match is left out of the aggregations, they don't load its columns
        if (!n) {
            free(bits[si]);
            bits[si] = NULL;
        }
        // no sort, the first k in segment order
        if (!n || nkeys || cands->len >= k) continue;
        FOR_BITS(bits[si], s->rows, row) {
            if (cands->len >= k) goto nosortDone;
            Cand cd = {.sr = sr, .row = row};
            g_array_append_val(cands, cd);
        }
nosortDone:;
    }
    if (nkeys && k && ctx_live(&ctx)) sorted_hits(&ctx, &sc, bits, k, cands);

    if (plan && ctx_live(&ctx)) {
        plan_compute(&ctx, &plan, &query, 1, bits);
        plan_rolls(&ctx, plan);
        if (part) total = plan_total(plan);
    }
    int nested = 0;
    for (int i = 0; plan && i < plan->na; i++) nested |= plan->a[i].kind == PART_TERMS && plan->a[i].nnest;
    if (nested) {
        // nothing else has rows to read, and there may be other segments after
        for (int si = 0; si < ctx.nsr; si++) free(bits[si]);
        free(bits);
        bits = NULL;
        if (admitted) ctx_admit_done(est);
        admitted = 0;
        for (int i = 0; i < plan->na && ctx_live(&ctx); i++) {
            if (plan->a[i].kind != PART_TERMS || !plan->a[i].nnest) continue;
            // the columns every level reads
            CJ agg = *plan->a[i].agg;
            agg.next = NULL;
            const CJ one = {.type = CJ_OBJ, .len = 1, .child = &agg};
            nest_run(&ctx, plan, &plan->a[i], 1, &one, query, cj_get(r, "indices"));
        }
    }
    CBuf out = {0};
    if (ctx_live(&ctx)) {
        cb_putc(&out, '{');
        cb_printf(&out, "\"hits\":{\"total\":%llu,\"hits\":[", (unsigned long long)total);
        write_hits(&ctx, cands, from, cands->len < k ? cands->len : k, srcSpec, nkeys, &out);
        cb_puts(&out, "]}");
        if (aggs && aggs->len) {
            if (rest) preload_cols(&ctx, rest, bits);
            cb_puts(&out, ",\"aggregations\":");
            run_top_aggs(&ctx, aggs, plan, bits, &out);
        }
        write_shards(&ctx, &out);
        cb_putc(&out, '}');
    }
    plan_free(plan);
    ctx.need = NULL;
    g_array_free(cands, TRUE);
    for (int si = 0; bits && si < ctx.nsr; si++) free(bits[si]);
    free(bits);
    char *ret = search_end(&ctx, &out, ckey, outLen);
    if (admitted) ctx_admit_done(est);
    *again = ctx.again;
    return ret;
}
char *arkstore_search(ArkstoreDb *db, const char *req, size_t len, size_t *outLen, const int *cancel)
{
    int again = 0;
    char *ret = search_run(db, req, len, outLen, cancel, 0, &again);
    if (!again) return ret;
    free(ret);
    return search_run(db, req, len, outLen, cancel, 1, &again);
}

/******************************************************************************/
// Updates
/******************************************************************************/
// How many values a doc's field has with the overlay as it is now, -1 when it can't be read
LOCAL int64_t field_count_now(ArkstoreDb *db, CJ *indices, const char *id, const char *field)
{
    Ctx f = {0};
    ctx_open(&f, db, indices);
    int64_t n = -1;
    for (int si = 0; si < f.nsr && !f.err && n < 0; si++) {
        int64_t row = seg_find_id(f.srs[si].s, id, strlen(id));
        if (row < 0 || (f.srs[si].ov && g_hash_table_contains(f.srs[si].ov->deleted, id))) continue;
        Entry *e = doc_field(&f, &f.srs[si], row, id, field);
        n = e ? e->frags->len : 0;
        if (e) entry_free(e);
    }
    ctx_close(&f);
    return n;
}
// One update's limits: tagging a list of sessions is an op of the tags each, a hunt or detection appends one value
#define OV_MAX_OPS          64
#define OV_MAX_OP_VALUES    1000
#define OV_MAX_FIELD_VALUES 10000
char *arkstore_update(ArkstoreDb *db, const char *req, size_t len, size_t *outLen)
{
    if (db->readOnly) return arkstore_error_json(500, "exception", "read only", outLen);
    Ctx ctx = {0};
    const char *perr = NULL;
    CJ *r = cj_parse(&ctx.a, req, len, &perr);
    if (!r || r->type != CJ_OBJ) {
        arena_free(&ctx.a);
        return arkstore_error_json(400, "parse_exception", perr ? perr : "request isn't an object", outLen);
    }
    const char *index0 = cj_str(cj_get(r, "index"), NULL);
    const char *id0 = cj_str(cj_get(r, "id"), NULL);
    const CJ *ops = cj_get(r, "ops");
    // read as C strings, a NUL would make the id another session's
    if (cj_has_nul(cj_get(r, "index")) || cj_has_nul(cj_get(r, "id"))) {
        arena_free(&ctx.a);
        return arkstore_error_json(400, "illegal_argument_exception", "index and id can't have a NUL", outLen);
    }
    if (!index0 || !id0 || !ops || ops->type != CJ_ARR) {
        arena_free(&ctx.a);
        return arkstore_error_json(400, "illegal_argument_exception", "update needs index, id and ops", outLen);
    }
    // what ov_load can't read would be stored and skipped, so refuse it here
    const char *bad = NULL;
    const CJ *nodes0 = cj_get(r, "nodes");
    if (nodes0 && nodes0->type != CJ_ARR && nodes0->type != CJ_NULL) bad = "nodes must be an array";
    for (const CJ *o = ops->child; o && !bad; o = o->next) {
        if (o->type != CJ_OBJ) {
            bad = "each op must be an object";
            break;
        }
        const char *op = cj_str(cj_get(o, "op"), "");
        const char *field = cj_str(cj_get(o, "field"), "");
        const CJ *vals = cj_get(o, "values");
        if (strcmp(op, "delete") == 0) continue;
        if (!*field) bad = "op needs a field";
        else if (!strcmp(op, "add") || !strcmp(op, "append") || !strcmp(op, "remove")) {
            if (!vals || vals->type != CJ_ARR) bad = "add, append and remove need a values array";
            else if (vals->len > OV_MAX_OP_VALUES) bad = "an op has more than 1,000 values";
        } else if (!strcmp(op, "set")) {
            if (!cj_get(o, "value")) bad = "set needs a value";
        } else if (!strcmp(op, "count")) {
            if (!*cj_str(cj_get(o, "of"), "")) bad = "count needs of";
        } else if (strcmp(op, "unset") != 0) bad = "unknown op";
    }
    if (!bad && ops->len > OV_MAX_OPS) bad = "an update has more than 64 ops";
    if (bad) {
        arena_free(&ctx.a);
        return arkstore_error_json(400, "illegal_argument_exception", bad, outLen);
    }
    char index[256], id[512];
    g_strlcpy(index, index0, sizeof(index));
    g_strlcpy(id, id0, sizeof(id));
    // the doc has to be there, and on one of the nodes when they're given
    Arena ia = {0};
    CJ *indices = cj_parse(&ia, "[]", 2, NULL);
    CJ name = {.type = CJ_STR, .s = index, .len = strlen(index)};
    indices->child = &name;
    indices->len = 1;
    // a run of updates, a hunt's, doesn't reread the whole overlay for each one
    ctx.staleOv = 1;
    ctx_open(&ctx, db, indices);
    if (ctx.err) {
        char *res = arkstore_error_json(ctx.status ? ctx.status : 500, "exception", ctx.err, outLen);
        ctx_close(&ctx);
        arena_free(&ia);
        return res;
    }
    int found = 0, deleted = 0, noop = 0;
    for (int si = 0; si < ctx.nsr && !found; si++) {
        SR *sr = &ctx.srs[si];
        int64_t row = seg_find_id(sr->s, id, strlen(id));
        if (row < 0) continue;
        if (sr->ov && g_hash_table_contains(sr->ov->deleted, id)) {
            deleted = 1;
            continue;
        }
        // an older overlay misses what was done to the doc since it was read: a delete is a delete, other changes
        // mean it can't tell a noop
        int newer = 0;
        if (ctx.ovWasStale && sr->ov) {
            char *ierr = NULL;
            Index *ix = db_index(db, index, 0, &ierr);
            newer = 1;
            if (ix) {
                pthread_mutex_lock(&ix->lock);
                newer = cat_ov_newer(ix, id, sr->ov->seq);
                pthread_mutex_unlock(&ix->lock);
                index_unref(ix);
            }
            free(ierr);
            if (newer == 2) {
                deleted = 1;
                continue;
            }
        }
        found = 1;
        const CJ *nodes = cj_get(r, "nodes");
        if (nodes && nodes->type == CJ_ARR) {
            Entry *e = doc_field(&ctx, sr, row, id, "node");
            int ok = 0;
            for (const CJ *n = nodes->child; n && e && !ok; n = n->next) {
                CBuf nb = {0};
                cb_cj(&nb, n);
                ok = frag_index(e->frags, nb.p) >= 0;
                free(nb.p);
            }
            if (e) entry_free(e);
            if (!ok) {
                ctx_close(&ctx);
                arena_free(&ia);
                char *noop = arkstore_strerr("{\"result\":\"noop\"}");
                if (outLen) *outLen = strlen(noop);
                return noop;
            }
        }
        // every search of the session replays its overlay, so a field's values are bounded however many requests;
        // counted on the current overlay when the doc changed since the one this update read
        for (const CJ *o = ops->child; o && !bad; o = o->next) {
            const char *op = cj_str(cj_get(o, "op"), "");
            if (strcmp(op, "add") != 0 && strcmp(op, "append") != 0) continue;
            const char *field = cj_str(cj_get(o, "field"), "");
            Entry *e = doc_field(&ctx, sr, row, id, field);
            int64_t have = e ? e->frags->len : 0;
            if (e) entry_free(e);
            if (newer == 1) have = field_count_now(db, indices, id, field);
            if (have < 0 || have + cj_get(o, "values")->len > OV_MAX_FIELD_VALUES) bad = "a field would have more than 10,000 values";
        }
        if (bad) {
            ctx_close(&ctx);
            arena_free(&ia);
            arena_free(&ctx.a);
            return arkstore_error_json(400, "illegal_argument_exception", bad, outLen);
        }
        // only adds of values the doc already has change nothing, tagging again: not stored, as ES's noop. A count
        // after them counts what didn't change. append is ES's hunt and detection add, which repeats a value.
        noop = ops->child != NULL;
        int adds = 0;
        for (const CJ *o = ops->child; o && noop; o = o->next) {
            const char *op = cj_str(cj_get(o, "op"), "");
            if (strcmp(op, "count") == 0) continue;
            if (strcmp(op, "add") != 0) {
                noop = 0;
                break;
            }
            adds++;
            Entry *e = doc_field(&ctx, sr, row, id, cj_str(cj_get(o, "field"), ""));
            for (const CJ *v = cj_get(o, "values")->child; v && noop; v = v->next) {
                CBuf vb = {0};
                cb_cj(&vb, v);
                noop = e && frag_index(e->frags, vb.p) >= 0;
                free(vb.p);
            }
            if (e) entry_free(e);
        }
        // no ops at all, an empty doc, is ES's noop for a doc that is there
        noop = !ops->child || (noop && adds > 0 && newer == 0 && !(ctx.ovWasStale && !sr->ov));
    }
    ctx_close(&ctx);
    arena_free(&ia);
    if (!found) {
        arena_free(&ctx.a);
        (void)deleted;
        return arkstore_error_json(404, "document_missing_exception", "document missing", outLen);
    }
    if (noop) {
        arena_free(&ctx.a);
        char *res = arkstore_strerr("{\"result\":\"noop\"}");
        if (outLen) *outLen = strlen(res);
        return res;
    }
    Ctx c2 = {0};
    CJ *r2 = cj_parse(&c2.a, req, len, NULL);
    CBuf ob = {0};
    cb_cj(&ob, cj_get(r2, "ops"));
    int isDelete = 0;
    for (const CJ *o = cj_get(r2, "ops")->child; o; o = o->next)
        if (strcmp(cj_str(cj_get(o, "op"), ""), "delete") == 0) isDelete = 1;
    // a delete is stored as just that, the form arkstore_indices counts, whatever else came with it is moot
    if (isDelete) {
        free(ob.p);
        ob = (CBuf){0};
        cb_puts(&ob, "[{\"op\":\"delete\"}]");
    }
    char *err = NULL;
    Index *ix = db_index(db, index, 0, &err);
    int ok = 0;
    if (ix) {
        pthread_mutex_lock(&ix->lock);
        ok = cat_add_overlay(ix, id, ob.p, &err);
        pthread_mutex_unlock(&ix->lock);
        index_unref(ix);
    }
    free(ob.p);
    arena_free(&c2.a);
    char *ret;
    if (!ok) {
        ret = arkstore_error_json(500, "exception", err ? err : "update failed", outLen);
    } else {
        ret = arkstore_strerr("{\"result\":\"%s\"}", isDelete ? "deleted" : "updated");
        if (outLen) *outLen = strlen(ret);
    }
    free(err);
    return ret;
}
/******************************************************************************/
// This process's caches, see arkstore.h
LOCAL void stats_cache(CBuf *b, const char *name, size_t bytes, size_t max, int entries, const CacheCounts *n)
{
    cb_printf(b, "%s{\"name\":\"%s\",\"bytes\":%zu,\"max\":%zu,", b->p[b->len - 1] == '[' ? "" : ",", name, bytes, max);
    if (entries >= 0) cb_printf(b, "\"entries\":%d,\"hits\":%llu,", entries, (unsigned long long)n->hits);
    cb_printf(b, "\"misses\":%llu,\"evictions\":%llu}", (unsigned long long)n->misses, (unsigned long long)n->evictions);
}
// A cache's numbers read together under its lock
LOCAL void stats_lru(CBuf *b, const char *name, pthread_mutex_t *lock, const size_t *bytes, const size_t *max, const GQueue *lru, const CacheCounts *counts)
{
    pthread_mutex_lock(lock);
    size_t nbytes = *bytes, nmax = __atomic_load_n(max, __ATOMIC_RELAXED);
    int entries = lru->length;
    CacheCounts n = *counts;
    pthread_mutex_unlock(lock);
    stats_cache(b, name, nbytes, nmax, entries, &n);
}
char *arkstore_stats(size_t *outLen)
{
    CBuf b = {0};
    CacheCounts n;
    cb_puts(&b, "{\"caches\":[");
    arkstore_col_counts(&n);
    stats_cache(&b, "columns", arkstore_col_bytes(), arkstore_col_budget(), -1, &n);
    pthread_mutex_lock(&partLock);
    const GQueue parts = {.length = partLru.length + partLow.length};
    pthread_mutex_unlock(&partLock);
    stats_lru(&b, "segments", &partLock, &partBytes, &partMax, &parts, &partCounts);
    stats_lru(&b, "answers", &cacheLock, &cacheBytes, &cacheMax, &cacheLru, &cacheCounts);
    stats_lru(&b, "dictionaries", &gordLock, &gordBytes, &gordMax, &gordLru, &gordCounts);
    stats_lru(&b, "filters", &filtLock, &filtBytes, &filtMax, &filtLru, &filtCounts);
    pthread_mutex_lock(&admitLock);
    cb_printf(&b, "],\"searches\":{\"admitted\":%d,\"waiting\":%llu,\"reserved\":%zu}}", admitRunning,
              (unsigned long long)(admitNext - admitServing), admitBytes);
    pthread_mutex_unlock(&admitLock);
    if (outLen) *outLen = b.len;
    return b.p;
}
