/* arkstore_json.c -- a small JSON parser into an arena and a JSON writer
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkstore_int.h"
#include <math.h>
#include <unistd.h>
#include <time.h>
#ifdef __APPLE__
#include <sys/random.h>
#endif

/******************************************************************************/
// Keyed hashing
/******************************************************************************/
LOCAL uint64_t hashKey[2];

__attribute__((constructor)) LOCAL void hash_seed(void)
{
    if (getentropy(hashKey, sizeof(hashKey)) != 0) {
        // no entropy source: still differs per process, which is what keeps precomputed collisions out
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        hashKey[0] = ((uint64_t)ts.tv_sec << 32) ^ (uint64_t)ts.tv_nsec ^ ((uint64_t)getpid() << 16);
        hashKey[1] = (uint64_t)(uintptr_t)&ts ^ (uint64_t)(uintptr_t)hashKey ^ 0x9e3779b97f4a7c15ULL;
    }
}

#define ROTL64(x, b) (uint64_t)(((x) << (b)) | ((x) >> (64 - (b))))
#define SIPROUND                                                                        \
    do {                                                                                \
        v0 += v1; v1 = ROTL64(v1, 13); v1 ^= v0; v0 = ROTL64(v0, 32);                    \
        v2 += v3; v3 = ROTL64(v3, 16); v3 ^= v2;                                        \
        v0 += v3; v3 = ROTL64(v3, 21); v3 ^= v0;                                        \
        v2 += v1; v1 = ROTL64(v1, 17); v1 ^= v2; v2 = ROTL64(v2, 32);                    \
    } while (0)

uint64_t ark_hash(const void *in, size_t len)
{
    uint64_t v0 = 0x736f6d6570736575ULL ^ hashKey[0], v1 = 0x646f72616e646f6dULL ^ hashKey[1];
    uint64_t v2 = 0x6c7967656e657261ULL ^ hashKey[0], v3 = 0x7465646279746573ULL ^ hashKey[1];
    const uint8_t *p = in;
    const uint8_t *end = p + (len & ~(size_t)7);
    for (; p != end; p += 8) {
        uint64_t m;
        memcpy(&m, p, 8);
        v3 ^= m;
        SIPROUND;
        v0 ^= m;
    }
    uint64_t b = (uint64_t)len << 56;
    for (size_t i = 0; i < (len & 7); i++)
        b |= (uint64_t)p[i] << (8 * i);
    v3 ^= b;
    SIPROUND;
    v0 ^= b;
    v2 ^= 0xff;
    SIPROUND;
    SIPROUND;
    SIPROUND;
    return v0 ^ v1 ^ v2 ^ v3;
}

guint ark_str_hash(gconstpointer s)
{
    return (guint)ark_hash(s, strlen(s));
}

guint ark_bytes_hash(gconstpointer bytes)
{
    gsize n;
    const void *d = g_bytes_get_data((GBytes *)bytes, &n);
    return (guint)ark_hash(d, n);
}

/******************************************************************************/
// Arena
/******************************************************************************/
#define ARENA_CHUNK (64 * 1024)

void *arena_alloc(Arena *a, size_t n)
{
    n = (n + 7) & ~(size_t)7;
    if (!a->cur || a->cur->used + n > a->cur->size) {
        size_t size = n > ARENA_CHUNK ? n : ARENA_CHUNK;
        ArenaChunk *c = malloc(sizeof(ArenaChunk) + size);
        c->size = size;
        c->used = 0;
        c->next = a->cur;
        a->cur = c;
        a->total += size;
    }
    void *p = a->cur->data + a->cur->used;
    a->cur->used += n;
    return p;
}
/******************************************************************************/
char *arena_strndup(Arena *a, const char *s, size_t n)
{
    char *p = arena_alloc(a, n + 1);
    memcpy(p, s, n);
    p[n] = 0;
    return p;
}
/******************************************************************************/
void arena_free(Arena *a)
{
    ArenaChunk *c = a->cur;
    while (c) {
        ArenaChunk *n = c->next;
        free(c);
        c = n;
    }
    a->cur = NULL;
    a->total = 0;
}

/******************************************************************************/
// Parser
/******************************************************************************/
typedef struct {
    const char *p;
    const char *end;
    Arena      *a;
    const char *err;
    int         depth;
    uint64_t    nodes;
    uint64_t    maxNodes;   // 0 for no limit
} JP;

// a double as int64, held to its range, NaN as 0
LOCAL int64_t d2i(double d)
{
    if (!(d == d)) return 0;
    if (d >= 9223372036854775807.0) return INT64_MAX;
    if (d <= -9223372036854775808.0) return INT64_MIN;
    return (int64_t)d;
}
LOCAL void jp_ws(JP *jp)
{
    while (jp->p < jp->end && (*jp->p == ' ' || *jp->p == '\t' || *jp->p == '\n' || *jp->p == '\r'))
        jp->p++;
}
/******************************************************************************/
LOCAL int hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
/******************************************************************************/
LOCAL int utf8_put(char *o, uint32_t cp)
{
    if (cp < 0x80) { o[0] = cp; return 1; }
    if (cp < 0x800) { o[0] = 0xc0 | (cp >> 6); o[1] = 0x80 | (cp & 0x3f); return 2; }
    if (cp < 0x10000) { o[0] = 0xe0 | (cp >> 12); o[1] = 0x80 | ((cp >> 6) & 0x3f); o[2] = 0x80 | (cp & 0x3f); return 3; }
    o[0] = 0xf0 | (cp >> 18); o[1] = 0x80 | ((cp >> 12) & 0x3f); o[2] = 0x80 | ((cp >> 6) & 0x3f); o[3] = 0x80 | (cp & 0x3f);
    return 4;
}
/******************************************************************************/
// At the opening quote, sets *out and *len to the unescaped string in the arena
LOCAL int jp_string(JP *jp, const char **out, uint32_t *len)
{
    jp->p++;
    const char *start = jp->p;
    int escaped = 0;
    while (jp->p < jp->end && *jp->p != '"') {
        if (*jp->p == '\\') {
            escaped = 1;
            jp->p++;
        }
        jp->p++;
    }
    if (jp->p >= jp->end) { jp->err = "unterminated string"; return 0; }
    const char *stop = jp->p;
    jp->p++;
    if (!escaped) {
        *out = arena_strndup(jp->a, start, stop - start);
        *len = stop - start;
        return 1;
    }
    char *o = arena_alloc(jp->a, (stop - start) + 1);
    char *w = o;
    for (const char *s = start; s < stop; s++) {
        if (*s != '\\') { *w++ = *s; continue; }
        s++;
        switch (*s) {
        case 'n': *w++ = '\n'; break;
        case 't': *w++ = '\t'; break;
        case 'r': *w++ = '\r'; break;
        case 'b': *w++ = '\b'; break;
        case 'f': *w++ = '\f'; break;
        case 'u': {
            if (stop - s < 5) { jp->err = "bad \\u escape"; return 0; }
            uint32_t cp = 0;
            for (int i = 1; i <= 4; i++) {
                int h = hexval(s[i]);
                if (h < 0) { jp->err = "bad \\u escape"; return 0; }
                cp = cp * 16 + h;
            }
            s += 4;
            if (cp >= 0xd800 && cp < 0xdc00 && stop - s >= 7 && s[1] == '\\' && s[2] == 'u') {
                uint32_t lo = 0;
                int ok = 1;
                for (int i = 3; i <= 6; i++) {
                    int h = hexval(s[i]);
                    if (h < 0) { ok = 0; break; }
                    lo = lo * 16 + h;
                }
                if (ok && lo >= 0xdc00 && lo < 0xe000) {
                    cp = 0x10000 + ((cp - 0xd800) << 10) + (lo - 0xdc00);
                    s += 6;
                }
            }
            w += utf8_put(w, cp);
            break;
        }
        default: *w++ = *s; break;
        }
    }
    *w = 0;
    *out = o;
    *len = w - o;
    return 1;
}
/******************************************************************************/
LOCAL CJ *jp_value(JP *jp);

LOCAL CJ *jp_value(JP *jp)
{
    jp_ws(jp);
    if (jp->p >= jp->end) { jp->err = "unexpected end"; return NULL; }
    if (jp->maxNodes && ++jp->nodes > jp->maxNodes) { jp->err = "too many values"; return NULL; }
    CJ *v = arena_alloc(jp->a, sizeof(CJ));
    memset(v, 0, sizeof(*v));
    char c = *jp->p;
    if (c == '{' || c == '[') {
        if (++jp->depth > 200) { jp->err = "too deep"; return NULL; }
        int obj = c == '{';
        v->type = obj ? CJ_OBJ : CJ_ARR;
        jp->p++;
        CJ **tail = &v->child;
        jp_ws(jp);
        if (jp->p < jp->end && *jp->p == (obj ? '}' : ']')) {
            jp->p++;
            jp->depth--;
            return v;
        }
        while (1) {
            const char *key = NULL;
            uint32_t keyLen = 0;
            if (obj) {
                jp_ws(jp);
                if (jp->p >= jp->end || *jp->p != '"') { jp->err = "expected key"; return NULL; }
                if (!jp_string(jp, &key, &keyLen)) return NULL;
                jp_ws(jp);
                if (jp->p >= jp->end || *jp->p != ':') { jp->err = "expected :"; return NULL; }
                jp->p++;
            }
            CJ *child = jp_value(jp);
            if (!child) return NULL;
            child->key = key;
            child->keyLen = keyLen;
            *tail = child;
            tail = &child->next;
            v->len++;
            jp_ws(jp);
            if (jp->p >= jp->end) { jp->err = "unexpected end"; return NULL; }
            if (*jp->p == ',') { jp->p++; continue; }
            if (*jp->p == (obj ? '}' : ']')) { jp->p++; break; }
            jp->err = "expected , or end";
            return NULL;
        }
        jp->depth--;
        return v;
    }
    if (c == '"') {
        v->type = CJ_STR;
        if (!jp_string(jp, &v->s, &v->len)) return NULL;
        return v;
    }
    if (c == 't' && jp->end - jp->p >= 4 && memcmp(jp->p, "true", 4) == 0) { v->type = CJ_TRUE; jp->p += 4; return v; }
    if (c == 'f' && jp->end - jp->p >= 5 && memcmp(jp->p, "false", 5) == 0) { v->type = CJ_FALSE; jp->p += 5; return v; }
    if (c == 'n' && jp->end - jp->p >= 4 && memcmp(jp->p, "null", 4) == 0) { v->type = CJ_NULL; jp->p += 4; return v; }
    if (c == '-' || (c >= '0' && c <= '9')) {
        const char *s = jp->p;
        int isInt = 1;
        if (*jp->p == '-') jp->p++;
        while (jp->p < jp->end) {
            char d = *jp->p;
            if (d >= '0' && d <= '9') { jp->p++; continue; }
            if (d == '.' || d == 'e' || d == 'E' || d == '+' || d == '-') { isInt = 0; jp->p++; continue; }
            break;
        }
        char buf[64];
        size_t n = jp->p - s;
        if (n >= sizeof(buf)) { jp->err = "number too long"; return NULL; }
        memcpy(buf, s, n);
        buf[n] = 0;
        v->type = CJ_NUM;
        if (isInt) {
            errno = 0;
            long long ll = strtoll(buf, NULL, 10);
            if (errno == 0) {
                v->isInt = 1;
                v->i = ll;
                v->d = (double)ll;
                return v;
            }
        }
        v->d = strtod(buf, NULL);
        // 1e999 would be stored as inf, which JSON can't say: a footer or an export holding it wouldn't read back
        if (!isfinite(v->d)) {
            jp->err = "number out of range";
            return NULL;
        }
        v->i = d2i(v->d);
        return v;
    }
    jp->err = "unexpected character";
    return NULL;
}
/******************************************************************************/
CJ *cj_parse(Arena *a, const char *s, size_t len, const char **err)
{
    return cj_parse_max(a, s, len, err, 0);
}

CJ *cj_parse_max(Arena *a, const char *s, size_t len, const char **err, uint64_t maxNodes)
{
    JP jp = {s, s + len, a, NULL, 0, 0, maxNodes};
    CJ *v = jp_value(&jp);
    if (v) {
        jp_ws(&jp);
        if (jp.p != jp.end) {
            jp.err = "trailing data";
            v = NULL;
        }
    }
    if (!v && err)
        *err = jp.err ? jp.err : "parse error";
    return v;
}
/******************************************************************************/
CJ *cj_get(const CJ *o, const char *key)
{
    if (!o || o->type != CJ_OBJ) return NULL;
    size_t kl = strlen(key);
    for (CJ *c = o->child; c; c = c->next)
        if (c->keyLen == kl && memcmp(c->key, key, kl) == 0)
            return c;
    return NULL;
}
/******************************************************************************/
const char *cj_str(const CJ *v, const char *def)
{
    return v && v->type == CJ_STR ? v->s : def;
}
/******************************************************************************/
int64_t cj_int(const CJ *v, int64_t def)
{
    if (!v) return def;
    if (v->type == CJ_NUM) return v->isInt ? v->i : d2i(v->d);
    if (v->type == CJ_STR) {
        char *end;
        long long ll = strtoll(v->s, &end, 10);
        if (end != v->s && *end == 0) return ll;
    }
    return def;
}
/******************************************************************************/
double cj_num(const CJ *v, double def)
{
    if (!v) return def;
    if (v->type == CJ_NUM) return v->isInt ? (double)v->i : v->d;
    if (v->type == CJ_STR) {
        char *end;
        double d = strtod(v->s, &end);
        if (end != v->s && *end == 0) return d;
    }
    return def;
}

/******************************************************************************/
// Writer
/******************************************************************************/
void cb_need(CBuf *b, size_t n)
{
    if (b->len + n + 1 <= b->cap) return;
    size_t cap = b->cap ? b->cap * 2 : 1024;
    while (cap < b->len + n + 1) cap *= 2;
    b->p = realloc(b->p, cap);
    b->cap = cap;
}
/******************************************************************************/
void cb_putn(CBuf *b, const char *s, size_t n)
{
    cb_need(b, n);
    memcpy(b->p + b->len, s, n);
    b->len += n;
    b->p[b->len] = 0;
}
/******************************************************************************/
void cb_puts(CBuf *b, const char *s)
{
    cb_putn(b, s, strlen(s));
}
/******************************************************************************/
void cb_putc(CBuf *b, char c)
{
    cb_need(b, 1);
    b->p[b->len++] = c;
    b->p[b->len] = 0;
}
/******************************************************************************/
void cb_printf(CBuf *b, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char tmp[256];
    int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
    va_end(ap);
    if (n < (int)sizeof(tmp)) {
        cb_putn(b, tmp, n);
        return;
    }
    cb_need(b, n);
    va_start(ap, fmt);
    vsnprintf(b->p + b->len, n + 1, fmt, ap);
    va_end(ap);
    b->len += n;
}
/******************************************************************************/
void cb_str(CBuf *b, const char *s, size_t n)
{
    static const char hex[] = "0123456789abcdef";
    cb_need(b, n + 2);
    b->p[b->len++] = '"';
    for (size_t i = 0; i < n; i++) {
        unsigned char c = s[i];
        if (c >= 0x20 && c != '"' && c != '\\') {
            cb_need(b, 1);
            b->p[b->len++] = c;
            continue;
        }
        cb_need(b, 6);
        b->p[b->len++] = '\\';
        switch (c) {
        case '"': b->p[b->len++] = '"'; break;
        case '\\': b->p[b->len++] = '\\'; break;
        case '\n': b->p[b->len++] = 'n'; break;
        case '\r': b->p[b->len++] = 'r'; break;
        case '\t': b->p[b->len++] = 't'; break;
        case '\b': b->p[b->len++] = 'b'; break;
        case '\f': b->p[b->len++] = 'f'; break;
        default:
            b->p[b->len++] = 'u';
            b->p[b->len++] = '0';
            b->p[b->len++] = '0';
            b->p[b->len++] = hex[c >> 4];
            b->p[b->len++] = hex[c & 0xf];
        }
    }
    cb_need(b, 1);
    b->p[b->len++] = '"';
    b->p[b->len] = 0;
}
/******************************************************************************/
void cb_int(CBuf *b, int64_t v)
{
    cb_printf(b, "%lld", (long long)v);
}
/******************************************************************************/
// The shortest form that reads back as the same double
void cb_dbl(CBuf *b, double d)
{
    if (!isfinite(d)) {
        cb_puts(b, "null");
        return;
    }
    if (fabs(d) < 1e15 && d == (double)(int64_t)d) {
        cb_printf(b, "%lld", (long long)d);
        return;
    }
    char tmp[40];
    for (int prec = 15; prec <= 17; prec++) {
        snprintf(tmp, sizeof(tmp), "%.*g", prec, d);
        if (strtod(tmp, NULL) == d) break;
    }
    cb_puts(b, tmp);
}
/******************************************************************************/
// Writes v back out as JSON
void cb_cj(CBuf *b, const CJ *v)
{
    switch (v->type) {
    case CJ_NULL: cb_puts(b, "null"); break;
    case CJ_TRUE: cb_puts(b, "true"); break;
    case CJ_FALSE: cb_puts(b, "false"); break;
    case CJ_NUM:
        if (v->isInt) cb_int(b, v->i);
        else cb_dbl(b, v->d);
        break;
    case CJ_STR: cb_str(b, v->s, v->len); break;
    case CJ_ARR:
    case CJ_OBJ: {
        cb_putc(b, v->type == CJ_OBJ ? '{' : '[');
        int first = 1;
        for (CJ *c = v->child; c; c = c->next) {
            if (!first) cb_putc(b, ',');
            first = 0;
            if (v->type == CJ_OBJ) {
                cb_str(b, c->key, c->keyLen);
                cb_putc(b, ':');
            }
            cb_cj(b, c);
        }
        cb_putc(b, v->type == CJ_OBJ ? '}' : ']');
        break;
    }
    }
}
