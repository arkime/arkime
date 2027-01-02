/* arkstore_int.h -- arkstore internals
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdint.h>
#include <stdarg.h>
#include <errno.h>
#include <pthread.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <glib.h>
#include "arkstore.h"

#define LOCAL static

/******************************************************************************/
// Arena and JSON
/******************************************************************************/
typedef struct ArenaChunk {
    struct ArenaChunk *next;
    size_t             size;
    size_t             used;
    char               data[];
} ArenaChunk;

typedef struct {
    ArenaChunk *cur;
    size_t      total;
} Arena;

void *arena_alloc(Arena *a, size_t n);
char *arena_strndup(Arena *a, const char *s, size_t n);
void  arena_free(Arena *a);

enum { CJ_NULL, CJ_FALSE, CJ_TRUE, CJ_NUM, CJ_STR, CJ_ARR, CJ_OBJ };

typedef struct CJ {
    uint8_t     type;
    uint8_t     isInt;
    uint32_t    len;      // string length or child count
    uint32_t    keyLen;
    int64_t     i;
    double      d;
    const char *s;
    const char *key;      // when a member of an object
    struct CJ  *child;
    struct CJ  *next;
} CJ;

CJ         *cj_parse(Arena *a, const char *s, size_t len, const char **err);
// at most maxNodes values, objects and arrays included, so one line can't use memory far past its own size
CJ         *cj_parse_max(Arena *a, const char *s, size_t len, const char **err, uint64_t maxNodes);
// what an ingested doc may hold, buf_add_doc's limits (262,144 values, 10,000 fields) with room for objects and arrays
#define INGEST_MAX_NODES 600000
CJ         *cj_get(const CJ *o, const char *key);
const char *cj_str(const CJ *v, const char *def);
// Keyed SipHash-1-3, seeded at load, for every hash table keyed by stored values or field names: those come from
// monitored traffic and sensors, which could otherwise pick keys that all collide
uint64_t    ark_hash(const void *p, size_t len);
guint       ark_str_hash(gconstpointer s);
guint       ark_bytes_hash(gconstpointer bytes);
// a string with a NUL inside, which every C string use would cut short
static inline int cj_has_nul(const CJ *v) { return v && v->type == CJ_STR && v->len && memchr(v->s, 0, v->len) != NULL; }
int64_t     cj_int(const CJ *v, int64_t def);
double      cj_num(const CJ *v, double def);

typedef struct {
    char  *p;
    size_t len;
    size_t cap;
} CBuf;

void cb_need(CBuf *b, size_t n);
void cb_putn(CBuf *b, const char *s, size_t n);
void cb_puts(CBuf *b, const char *s);
void cb_putc(CBuf *b, char c);
void cb_printf(CBuf *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void cb_str(CBuf *b, const char *s, size_t n);
void cb_int(CBuf *b, int64_t v);
void cb_dbl(CBuf *b, double d);
void cb_cj(CBuf *b, const CJ *v);

/******************************************************************************/
// Columns and segments
/******************************************************************************/
enum {
    T_KEYWORD = 1,
    T_INT,
    T_DBL,
    T_BOOL,
    T_IP,
    T_RAW       // a JSON fragment, an array of objects, emitted as is
};

#define CF_MULTI     0x01  // per row counts and a values stream, else one code per row
#define CF_INDEXONLY 0x02  // a leaf under an array of objects, the RAW column holds it for the doc

// The per row count codes of a MULTI column
#define CNT_MISSING 0
#define CNT_SCALAR  1
#define CNT_ARRAY(n) ((n) + 2)

#define KBLOCK 1024        // keyword dictionary entries per block

typedef struct {
    uint64_t off;
    uint32_t clen;
    uint32_t rawLen;
    char    *first;        // first key
    uint32_t firstLen;
    char    *raw;          // decompressed, [uint32 n][uint32 offs[n+1]][bytes]
    uint8_t  bad;          // found damaged, not read again
} KBlock;

typedef struct {
    char     *name;
    uint8_t   type;
    uint8_t   flags;
    uint8_t   w;            // bits per code
    uint8_t   wc;           // bits per count code
    uint32_t  ndict;
    uint64_t  nvals;
    uint64_t  dOff, dLen, dRaw;   // dictionary (non keyword) or keyword block directory
    uint64_t  cOff, cLen, cRaw;   // codes or counts
    uint64_t  vOff, vLen, vRaw;   // values of a MULTI column
    int64_t   minI, maxI;
    double    minD, maxD;
    double    sum;          // a single valued number's sum over every row, from the footer or the .sum file
    volatile int hasSum;
    int       corrupt;      // a blob of it couldn't be decompressed, said once

    // loaded on first use under the segment's lock
    volatile int loaded;
    volatile int dictLoaded;
    volatile int preloading;    // a preload task for it is queued or running
    volatile int sortDesc;      // 0 not known yet, 1 a single valued column whose codes never go up row to row, 2 not
    uint64_t *codes;
    uint64_t *vals;
    uint32_t *offs;               // MULTI, where the values of the first of each 16 or 32 rows start, and the end: see col_off
    int       checked;            // its codes were all in the dictionary when it was first loaded, the file never changes
    int64_t  *di;
    double   *dd;
    uint8_t  *dip;                // ndict * 16
    uint32_t  nblocks;
    KBlock   *blocks;
    uint32_t *docCounts;          // rows with each code, made the first time an aggregation covers every row
    uint64_t *codeBits;           // a low cardinality column's rows of each code, nwords(rows) words a code
    struct ColAll *all;           // a numeric column's sum, min, max and count over every row, made on first use
    size_t    memBytes;           // decompressed bytes held, counted in the column budget
    uint64_t  lastUsed;           // the newest search's number when one last loaded or used it, see col_use. Never goes down
    int       evicting;           // col_evict_unused is deciding
} Col;

typedef struct Seg {
    char           *name;        // file name
    char           *path;
    uint32_t        rows;
    int64_t         minLast, maxLast;
    uint8_t        *map;
    size_t          mapLen;
    int             ncols;
    Col            *cols;
    GHashTable     *colByName;
    pthread_mutex_t lock;
    int             refs;
    int             searches;    // how many of refs are searches', which are numbered: arkstore_use_begin
    size_t          memBytes;    // decompressed columns, counted in arkstore_col_bytes
    int64_t         lastUsed;    // ms, when a search last took it, for evicting the least recently used
    int             idCol;       // index of _id, -1 if none
    uint32_t       *idRow;       // _id dictionary code -> row, built the first time an id is looked up
    int             damaged;     // a column found damaged, the segment's answers are short and a search says so
} Seg;

static inline uint64_t bp_get(const uint64_t *p, uint8_t w, uint64_t i)
{
    if (w == 0) return 0;
    uint64_t bit = i * w;
    uint64_t word = bit >> 6;
    unsigned shift = bit & 63;
    uint64_t v = p[word] >> shift;
    if (shift + w > 64)
        v |= p[word + 1] << (64 - shift);
    return w == 64 ? v : v & ((1ULL << w) - 1);
}

static inline int bits_for(uint64_t n)
{
    int b = 0;
    while (n) { b++; n >>= 1; }
    return b;
}

// Without a popcount instruction in the build's target the compiler's own is a call
static inline uint32_t ark_popcount(uint64_t x)
{
#if defined(__POPCNT__) || defined(__aarch64__)
    return __builtin_popcountll(x);
#else
    x -= (x >> 1) & 0x5555555555555555ULL;
    x = (x & 0x3333333333333333ULL) + ((x >> 2) & 0x3333333333333333ULL);
    x = (x + (x >> 4)) & 0x0f0f0f0f0f0f0f0fULL;
    return (x * 0x0101010101010101ULL) >> 56;
#endif
}

// Where a MULTI column's rows have their values. A uint32 a row is 15 times the rest of a column few sessions have, so only
// a block of rows' start is kept, and the counts before a row in its block are added up. A block's counts fit a word up to
// 4 bits each, as nearly every column's do.
static inline uint32_t cnt_vals(uint32_t cnt) { return cnt < 2 ? cnt : cnt - 2; }
static inline int      col_block_shift(const Col *c) { return c->wc <= 2 ? 5 : 4; }
static inline uint32_t col_blocks(const Col *c, uint32_t rows) { return (rows + (1U << col_block_shift(c)) - 1) >> col_block_shift(c); }
static inline size_t   col_offs_bytes(const Col *c, uint32_t rows) { return (c->flags & CF_MULTI) ? sizeof(uint32_t) * ((size_t)col_blocks(c, rows) + 1) : 0; }
static inline uint32_t col_cnt(const Col *c, uint32_t r) { return cnt_vals((uint32_t)bp_get(c->codes, c->wc, r)); }
// The values of the first n rows of block b
static inline uint64_t col_block_sum(const Col *c, uint32_t b, uint32_t n)
{
    const int wc = c->wc;
    if (!n || !wc) return 0;
    if (wc > 4) {
        uint64_t sum = 0;
        for (uint32_t r = b << 4, e = r + n; r < e; r++) sum += col_cnt(c, r);
        return sum;
    }
    uint64_t x = bp_get(c->codes, wc << col_block_shift(c), b);
    if (n * wc < 64) x &= (1ULL << (n * wc)) - 1;
    switch (wc) {
    case 1: return ark_popcount(x);
    case 2: return ark_popcount(x & 0x5555555555555555ULL);     // 1 and 3 are one value
    case 3: {
        // the low bit is a value, the high one 2 more, and 2 more again with the middle one
        const uint64_t m = 0x249249249249ULL, hi = (x >> 2) & m;
        return ark_popcount(x & m) + 2 * ark_popcount(hi | ((hi & (x >> 1)) << 1));
    }
    default: {
        // each less 2 when it is 2 or more, then the 16 added up
        const uint64_t ge = ((x >> 1) | (x >> 2) | (x >> 3)) & 0x1111111111111111ULL;
        x -= ge << 1;
        x = (x & 0x0f0f0f0f0f0f0f0fULL) + ((x >> 4) & 0x0f0f0f0f0f0f0f0fULL);
        return (x * 0x0101010101010101ULL) >> 56;
    }
    }
}
// The first of row r's values, r up to and with the segment's rows
static inline uint32_t col_off(const Col *c, uint32_t r)
{
    const int sh = col_block_shift(c);
    return c->offs[r >> sh] + (uint32_t)col_block_sum(c, r >> sh, r & ((1U << sh) - 1));
}

// NULL with *err when it won't open, *notSeg (when given) set when the file starts like another format, not a damaged one
Seg        *seg_open(const char *dir, const char *name, int *notSeg, char **err);
void        seg_unref(Seg *s);
int         seg_load_col(Seg *s, Col *c);
int         seg_load_dict(Seg *s, Col *c);
Col        *seg_col(Seg *s, const char *name);
// The row of an _id, -1 when it isn't in the segment
int64_t     seg_find_id(Seg *s, const char *id, uint32_t len);
// The string of a keyword/raw dictionary code
const char *col_kw(Seg *s, Col *c, uint32_t code, uint32_t *len);
int         col_kw_all(Seg *s, Col *c);
uint64_t    seg_footer_sum(const char *p, size_t len);
// The first code whose keyword is >= key (ndict when none)
uint32_t    col_kw_lower(Seg *s, Col *c, const char *key, uint32_t len);
uint32_t    col_ip_lower(Col *c, const uint8_t *ip);
uint32_t    col_int_lower(Col *c, int64_t v);
uint32_t    col_dbl_lower(Col *c, double v);
// The codes of a row, returns how many and sets *isArray, codes points into a scratch buffer of the caller
uint32_t    col_row(Col *c, uint32_t row, uint32_t *codes, uint32_t max, int *isArray, int *present);
// Writes a code's value as JSON
void        col_write_value(Seg *s, Col *c, uint32_t code, CBuf *b);

/******************************************************************************/
// Ingest builder, the docs of one index waiting to be written
/******************************************************************************/
enum { K_STR = 1, K_INT = 2, K_DBL = 4, K_BOOL = 8, K_RAW = 16, K_SKIP = 128 }; // K_SKIP: a value a merge leaves out

typedef struct {
    uint8_t kind;
    union {
        int64_t  i;
        double   d;
        uint32_t sid;      // interned string id
    };
} BVal;

typedef struct {
    char       *name;
    uint8_t     kinds;
    uint8_t     isIp;
    uint8_t     ipTyped;    // 0 not looked up, 1 typed ip, 2 not
    uint8_t     indexOnly;
    uint8_t     multi;      // some row isn't a single scalar
    GArray     *rows;       // uint32 row
    GArray     *cnts;       // uint32 count code
    GArray     *vals;       // BVal
    GHashTable *strs;       // string -> id + 1
    GPtrArray  *strList;    // id -> string (in arena)
    GArray     *strLens;    // id -> uint32 len
} ColB;

typedef struct Merge Merge;
typedef struct {
    char       *index;
    uint32_t    rows;
    GHashTable *cols;       // name -> ColB
    GPtrArray  *colList;
    Arena       arena;
    int         tries;      // failed flushes
    ArkstoreDb *db;         // for the field types, set by whoever adds to it
    int64_t     nameMs;     // the written segment's name time, 0 now: a merge's is its newest input's
    uint8_t     dupIds;     // an id added twice, buf_write keeps the last
    Merge      *merge;      // the segments a merge's columns come from, its own are only their names
} Buf;
#define FLUSH_TRIES 10

Buf  *buf_new(const char *index);
void  buf_free(Buf *b);
int   buf_add_doc(ArkstoreDb *db, Buf *b, const CJ *doc, const char *id, char **err);
ColB *buf_col(Buf *b, const char *name);
void  colb_add(Buf *b, ColB *cb, uint32_t row, uint32_t cnt, const BVal *vals, uint32_t n);
uint32_t colb_str(Buf *b, ColB *cb, const char *s, uint32_t len);
// A buffer of just one column of the segments b merges, NULL with *err when one of them can't be read
Buf  *merge_col(const Buf *b, const char *name, char **err);
// Writes the buffer as a segment file in dir, returns the file name
char *buf_write(ArkstoreDb *db, Buf *b, const char *dir, uint32_t *rows, int64_t *minLast, int64_t *maxLast, uint64_t *bytes, char **err);

/******************************************************************************/
// Db, indices and the catalog
/******************************************************************************/
typedef struct sqlite3 sqlite3;

typedef struct {
    int         op;        // OV_ADD, ...
    const char *field;
    const CJ   *value;     // the values array for add/append/remove, the value for set
    const char *of;        // count: the field counted
    int         dropEmpty; // count: a count of 0 removes the counted field and the count
} OvOp;

// The changes the viewer made to an index's docs, keyed by _id, replaced as a whole when the catalog changes
typedef struct {
    GHashTable *byId;      // id -> GPtrArray of OvOp, in the order made
    GHashTable *fields;    // field -> GPtrArray of the ids some op on it changes
    GHashTable *deleted;   // id -> 1
    Arena       arena;
    int         refs;
    uint64_t    gen;       // unique to this load, a cached search names the overlay it read by it
    int64_t     seq;       // the ov table's last seq when it was read
} Ov;

void ov_unref(Ov *ov);
void arkstore_search_cache_clear(void);

typedef struct Index {
    char           *name;
    char           *dir;
    sqlite3        *cat;
    pthread_mutex_t lock;
    int64_t         dataVersion;   // -1 to reread
    int64_t         ovSeq;         // the overlay's last seq when ov was read, it is kept while that holds
    int             ovStale;       // ov is older than the catalog's, kept for a needOv 0 snapshot
    GPtrArray      *segs;          // Seg, the live ones
    Ov             *ov;
    int             refs;
    dev_t           dev;           // the catalog's file, another process may delete the index and make it again
    ino_t           ino;
    int64_t         refreshedAt;   // when the segments were last read from the catalog, ms
    uint32_t        refreshEpoch;  // the db's refreshEpoch then
    int             swept;         // index_sweep_files ran
    int             missing;       // segments the catalog lists that wouldn't open at the last refresh
    int             notSegs;       // of those, files that aren't format 01 segments, which fail a search
} Index;

enum { OV_ADD = 1, OV_APPEND, OV_REMOVE, OV_SET, OV_UNSET, OV_COUNT, OV_DELETE };

struct ArkstoreDb {
    char           *dir;
    int             readOnly;
    pthread_mutex_t lock;
    GHashTable     *types;       // field -> type name, under typesLock: set from the viewer's thread, read by writes
    pthread_mutex_t typesLock;
    GHashTable     *bufs;        // index -> Buf
    GPtrArray      *failed;      // Buf whose flush failed, tried again by the next flush
    uint64_t        dropped;     // docs given up on: bad lines in an ingest, and after FLUSH_TRIES failed flushes
    uint64_t        buffered;
    GHashTable     *indices;     // name -> Index
    GHashTable     *unmergeable; // segment path -> why a merge couldn't copy it, not read or said again by this process
    pthread_mutex_t unmergeableLock;
    uint32_t        segCounter;
    int64_t         lastNameMs;  // a new segment's name time is above the last one's, so two in one ms keep their order
    int64_t         refreshMs;    // like ES's refresh_interval, how stale a search's view of other processes' writes may get, 0 always fresh
    uint32_t        refreshEpoch; // arkstore_refresh bumps it, every index rereads its catalog on its next search
};

int     cat_open(Index *ix, int create, int readOnly, char **err);
int     cat_add_segment(Index *ix, const char *name, uint32_t rows, int64_t minLast, int64_t maxLast, uint64_t bytes, char **err);
int     cat_replace_segments(Index *ix, GPtrArray *oldNames, const char *name, uint32_t rows, int64_t minLast, int64_t maxLast, uint64_t bytes, char **err);
int     cat_add_overlay(Index *ix, const char *id, const char *opsJson, char **err);
// A snapshot of an index's segments (each with a ref) and overlay (with a ref) for one search
GPtrArray *index_snapshot(ArkstoreDb *db, Index *ix, Ov **ov, char **err);
// needOv 0: an older overlay will do, arkstore_update's existence check, so a run of updates doesn't reread it each time
GPtrArray *index_snapshot_ov(ArkstoreDb *db, Index *ix, Ov **ov, int needOv, int *stale, char **err);
void       snapshot_free(GPtrArray *segs, Ov *ov);
// Refreshes the index's segments and overlay when another process changed them
int     index_refresh(ArkstoreDb *db, Index *ix, int needOv, char **err);
// id's overlay rows past seq, ones a stale Ov doesn't have: 0 none, 1 some, 2 a delete, -1 an error
int     cat_ov_newer(Index *ix, const char *id, int64_t seq);
Index  *db_index(ArkstoreDb *db, const char *name, int create, char **err);
int     arkstore_index_exists(ArkstoreDb *db, const char *name);
void    index_unref(Index *ix);
char   *db_new_seg_name(ArkstoreDb *db, int64_t ms);
int     arkstore_is_ip_field(ArkstoreDb *db, const char *field);
int     path_cmp(const char *a, const char *b);
// Decompressed column memory: every segment's total, and dropping one segment's (no search may be using it)
size_t  arkstore_col_bytes(void);
// A cache's counts since the process started, kept under the cache's lock
typedef struct {
    uint64_t hits, misses, evictions;
} CacheCounts;
// The columns decompressed and dropped again since the process started
void    arkstore_col_counts(CacheCounts *out);
size_t  arkstore_col_budget(void);
void    seg_evict(Seg *s);
// Drops one column's decompressed data, the caller makes sure no search has the segment
void    col_evict(Seg *s, Col *c);
// The same for a merge's own copy of a segment, which isn't in the column cache, so it isn't counted as an eviction
void    col_done(Seg *s, Col *c);
// A counter that moves on with each search, a column's last use is by it
int     col_evict_unused(Seg *s, Col *c, uint64_t before);
// Every search that takes segments has a number, higher than any before it, from before it takes them until it gives them back
uint64_t arkstore_use_begin(void);
void    arkstore_use_end(uint64_t n);
uint64_t arkstore_use_before(void);
void    col_use(Col *c);
// The rows with each code of a loaded column, like an inverted index's doc counts, NULL if it can't be made
const uint32_t *col_doc_counts(Seg *s, Col *c);
// A loaded column of at most CODE_BITS_MAX codes: each code's rows as a bitmap of (rows + 63) / 64 words, made the
// first time a filter needs it, NULL for a bigger dictionary
#define CODE_BITS_MAX 64
const uint64_t *col_code_bits(Seg *s, Col *c);
typedef struct ColAll {
    double   sum, min, max;
    uint64_t count;
} ColAll;
// Evicts the least recently used segments' columns while over the budget
size_t  arkstore_trim(ArkstoreDb *db);
size_t  arkstore_trim_to(ArkstoreDb *db, size_t target);
void    arkstore_release_seg(Index *ix, Seg *s);
void    seg_save_sum(Seg *s, Col *c, double sum);
int     seg_verify(Seg *s, FILE *out);
void    arkstore_col_report(ArkstoreDb *db, FILE *f, int top);

int     ip_parse(const char *s, uint8_t out[16]);
int     arkstore_ip_typed(ArkstoreDb *db, const char *field);
int     colb_ip_ok(Buf *b, ColB *cb, const char *s, uint32_t len);
int     colb_has_str(ColB *cb, const char *s, uint32_t len);
void    ip_format(const uint8_t ip[16], char *out, size_t outLen);
int     cidr_parse(const char *s, uint8_t lo[16], uint8_t hi[16]);

char   *arkstore_strerr(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
char   *arkstore_error_json(int status, const char *type, const char *reason, size_t *outLen);
