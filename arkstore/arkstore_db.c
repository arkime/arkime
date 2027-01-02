/* arkstore_db.c -- the db: indices, their SQLite catalogs and overlays, ingest, flush, merge and updates
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkstore_int.h"
#include <sqlite3.h>
#include <unistd.h>
#include <dirent.h>
#include <ftw.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#define OBSOLETE_GRACE_MS (60 * 1000)

/******************************************************************************/
// Errors and ips
/******************************************************************************/
char *arkstore_strerr(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char *s = NULL;
    if (vasprintf(&s, fmt, ap) < 0) s = strdup("error");
    va_end(ap);
    return s;
}
/******************************************************************************/
char *arkstore_error_json(int status, const char *type, const char *reason, size_t *outLen)
{
    CBuf b = {0};
    cb_puts(&b, "{\"error\":{\"type\":");
    cb_str(&b, type, strlen(type));
    cb_puts(&b, ",\"reason\":");
    cb_str(&b, reason, strlen(reason));
    cb_printf(&b, "},\"status\":%d}", status);
    if (outLen) *outLen = b.len;
    return b.p;
}
/******************************************************************************/
void arkstore_free(void *p)
{
    free(p);
}
/******************************************************************************/
int ip_parse(const char *s, uint8_t out[16])
{
    char tmp[64];
    size_t n = strlen(s);
    if (n == 0 || n >= sizeof(tmp)) return 0;
    memcpy(tmp, s, n + 1);
    char *zone = strchr(tmp, '%');
    if (zone) *zone = 0;
    if (strchr(tmp, ':'))
        return inet_pton(AF_INET6, tmp, out) == 1;
    memset(out, 0, 10);
    out[10] = out[11] = 0xff;
    return inet_pton(AF_INET, tmp, out + 12) == 1;
}
/******************************************************************************/
void ip_format(const uint8_t ip[16], char *out, size_t outLen)
{
    static const uint8_t v4[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
    if (memcmp(ip, v4, 12) == 0)
        inet_ntop(AF_INET, ip + 12, out, outLen);
    else
        inet_ntop(AF_INET6, ip, out, outLen);
}
/******************************************************************************/
// addr/bits, an ipv4 one's bits count from the v4 mapped prefix
int cidr_parse(const char *s, uint8_t lo[16], uint8_t hi[16])
{
    const char *slash = strchr(s, '/');
    if (!slash) return 0;
    char addr[64];
    size_t n = slash - s;
    if (n >= sizeof(addr)) return 0;
    memcpy(addr, s, n);
    addr[n] = 0;
    char *end;
    long bits = strtol(slash + 1, &end, 10);
    if (*end || end == slash + 1) return 0;
    if (!ip_parse(addr, lo)) return 0;
    int v4 = strchr(addr, ':') == NULL;
    if (bits < 0 || bits > (v4 ? 32 : 128)) return 0;
    if (v4) bits += 96;
    memcpy(hi, lo, 16);
    for (int i = 0; i < 16; i++) {
        int keep = bits - i * 8;
        uint8_t mask = keep >= 8 ? 0xff : keep <= 0 ? 0 : (uint8_t)(0xff << (8 - keep));
        lo[i] &= mask;
        hi[i] |= ~mask;
    }
    return 1;
}
/******************************************************************************/
LOCAL int64_t now_ms()
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

/******************************************************************************/
// Open and close
/******************************************************************************/
// Removes name under the directory dfd: a directory is opened with O_NOFOLLOW and emptied through its own fd, so a
// link put in place of any part of the tree, before or during the walk, is removed as a link and never followed
LOCAL void rm_tree_at(int dfd, const char *name, int depth)
{
    if (unlinkat(dfd, name, 0) == 0 || depth > 64) return;
    int fd = openat(dfd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return;
    DIR *d = fdopendir(fd);
    if (!d) {
        close(fd);
        return;
    }
    struct dirent *de;
    while ((de = readdir(d)))
        if (strcmp(de->d_name, ".") != 0 && strcmp(de->d_name, "..") != 0) rm_tree_at(dirfd(d), de->d_name, depth + 1);
    closedir(d);
    unlinkat(dfd, name, AT_REMOVEDIR);
}
// Indices arkstore_delete_index renamed away but a crash kept it from finishing removing
LOCAL void sweep_deleted(const char *dir)
{
    int dfd = open(dir, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dfd < 0) return;
    DIR *d = fdopendir(dfd);
    if (!d) {
        close(dfd);
        return;
    }
    struct dirent *de;
    while ((de = readdir(d))) {
        if (strncmp(de->d_name, ".deleted-", 9) != 0) continue;
        rm_tree_at(dirfd(d), de->d_name, 0);
    }
    closedir(d);
}
/******************************************************************************/
// Every open index keeps its catalog, WAL and shm open: a year of daily indices is past the usual 1024 soft limit,
// so take the soft limit up to the hard one, as node does for itself
LOCAL void raise_nofile(void)
{
    struct rlimit rl;
    if (getrlimit(RLIMIT_NOFILE, &rl) != 0 || rl.rlim_cur >= rl.rlim_max) return;
    rlim_t want = rl.rlim_max;
#ifdef __APPLE__
    if (want > OPEN_MAX) want = OPEN_MAX;
#endif
    if (want > rl.rlim_cur) {
        rl.rlim_cur = want;
        setrlimit(RLIMIT_NOFILE, &rl);
    }
}
ArkstoreDb *arkstore_open(const char *dir, int readOnly, char **err)
{
    raise_nofile();
    // capture's own modes for its PCAP: its group, the viewer's, reads and writes, other accounts can't
    if (!readOnly && mkdir(dir, 0770) != 0 && errno != EEXIST) {
        *err = arkstore_strerr("mkdir %s: %s", dir, strerror(errno));
        return NULL;
    }
    struct stat st;
    if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode)) {
        *err = arkstore_strerr("%s isn't a directory", dir);
        return NULL;
    }
    if (!readOnly) sweep_deleted(dir);
    ArkstoreDb *db = calloc(1, sizeof(ArkstoreDb));
    db->dir = strdup(dir);
    db->readOnly = readOnly;
    pthread_mutex_init(&db->lock, NULL);
    pthread_mutex_init(&db->typesLock, NULL);
    db->types = g_hash_table_new_full(ark_str_hash, g_str_equal, g_free, g_free);
    db->bufs = g_hash_table_new(ark_str_hash, g_str_equal);
    db->indices = g_hash_table_new(ark_str_hash, g_str_equal);
    db->unmergeable = g_hash_table_new_full(ark_str_hash, g_str_equal, g_free, g_free);
    pthread_mutex_init(&db->unmergeableLock, NULL);
    return db;
}
/******************************************************************************/
void arkstore_close(ArkstoreDb *db)
{
    if (!db) return;
    if (!db->readOnly && (db->buffered || db->failed)) {
        char *err = NULL;
        if (!arkstore_flush(db, &err)) {
            fprintf(stderr, "arkstore: flush on close: %s\n", err);
            free(err);
        }
    }
    GHashTableIter it;
    gpointer k, v;
    g_hash_table_iter_init(&it, db->indices);
    while (g_hash_table_iter_next(&it, &k, &v))
        index_unref(v);
    g_hash_table_destroy(db->indices);
    g_hash_table_destroy(db->bufs);
    if (db->failed) {
        for (guint i = 0; i < db->failed->len; i++) {
            Buf *b = g_ptr_array_index(db->failed, i);
            fprintf(stderr, "arkstore: %s: %u docs couldn't be written\n", b->index, b->rows);
            buf_free(b);
        }
        g_ptr_array_free(db->failed, TRUE);
    }
    g_hash_table_destroy(db->types);
    g_hash_table_destroy(db->unmergeable);
    pthread_mutex_destroy(&db->unmergeableLock);
    pthread_mutex_destroy(&db->typesLock);
    pthread_mutex_destroy(&db->lock);
    free(db->dir);
    free(db);
}
/******************************************************************************/
int arkstore_set_types(ArkstoreDb *db, const char *json, size_t len, char **err)
{
    Arena a = {0};
    const char *perr;
    CJ *o = cj_parse(&a, json, len, &perr);
    if (!o || o->type != CJ_OBJ) {
        *err = arkstore_strerr("types: %s", o ? "not an object" : perr);
        arena_free(&a);
        return 0;
    }
    // the whole list each time, a field no longer typed (es refused it, say) goes back to its name's guess
    pthread_mutex_lock(&db->typesLock);
    g_hash_table_remove_all(db->types);
    // the columns every read, merge and update depends on keep their own types, whatever a fields doc says
    static const char *const reserved[] = {"_id", "index", "node", "lastPacket", "firstPacket", NULL};
    for (CJ *c = o->child; c; c = c->next) {
        if (c->type != CJ_STR || memchr(c->key, 0, c->keyLen)) continue;
        int skip = 0;
        for (int r = 0; reserved[r] && !skip; r++)
            skip = c->keyLen == strlen(reserved[r]) && memcmp(c->key, reserved[r], c->keyLen) == 0;
        if (!skip) g_hash_table_insert(db->types, g_strndup(c->key, c->keyLen), g_strdup(c->s));
    }
    pthread_mutex_unlock(&db->typesLock);
    arena_free(&a);
    // a type decides how a column is read, so the answers cached with the old ones may differ
    arkstore_search_cache_clear();
    return 1;
}
/******************************************************************************/
// Typed ip by the field types, not guessed from the name
int arkstore_ip_typed(ArkstoreDb *db, const char *field)
{
    if (!db) return 0;
    pthread_mutex_lock(&db->typesLock);
    const char *t = g_hash_table_lookup(db->types, field);
    int ip = t && strcmp(t, "ip") == 0;
    pthread_mutex_unlock(&db->typesLock);
    return ip;
}
/******************************************************************************/
int arkstore_is_ip_field(ArkstoreDb *db, const char *field)
{
    pthread_mutex_lock(&db->typesLock);
    const char *t = g_hash_table_lookup(db->types, field);
    int typed = t != NULL, ip = t && strcmp(t, "ip") == 0;
    pthread_mutex_unlock(&db->typesLock);
    if (typed) return ip;
    // without a type, the names Arkime gives ips, a value that doesn't parse still makes it a keyword column
    size_t n = strlen(field);
    return strcmp(field, "ip") == 0 || (n > 3 && strcmp(field + n - 3, ".ip") == 0) || (n > 2 && strcmp(field + n - 2, "Ip") == 0);
}
/******************************************************************************/
// A segment's name starts with when what it holds was written, ms, so name order is write order: a merge picks the
// latest copy of an id by it
char *db_new_seg_name(ArkstoreDb *db, int64_t ms)
{
    uint32_t n = __atomic_add_fetch(&db->segCounter, 1, __ATOMIC_RELAXED);
    // a merge's (ms given) keeps its newest input's time; a new write's is after every earlier one of this process
    if (ms <= 0) {
        int64_t last = __atomic_load_n(&db->lastNameMs, __ATOMIC_ACQUIRE);
        do {
            ms = now_ms();
            if (ms <= last) ms = last + 1;
        } while (!__atomic_compare_exchange_n(&db->lastNameMs, &last, ms, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE));
    }
    // the random part keeps two writers apart that share a pid, like capture and esProxy each pid 1 in a container
    return arkstore_strerr("s%013llx-%d-%08x-%u.seg", (unsigned long long)ms, (int)getpid(), g_random_int(), n);
}

/******************************************************************************/
// Catalog
/******************************************************************************/
// A transaction a failed COMMIT (disk full, I/O error, busy) left open would swallow every later write on this
// connection, so it is rolled back before the next statement that expects none
LOCAL void cat_idle(Index *ix)
{
    if (!sqlite3_get_autocommit(ix->cat)) {
        fprintf(stderr, "arkstore: %s: rolling back a transaction left open\n", ix->name);
        sqlite3_exec(ix->cat, "ROLLBACK", NULL, NULL, NULL);
    }
}
LOCAL int cat_exec(Index *ix, const char *sql, char **err)
{
    char *msg = NULL;
    if (strncmp(sql, "BEGIN", 5) == 0) cat_idle(ix);
    if (sqlite3_exec(ix->cat, sql, NULL, NULL, &msg) != SQLITE_OK) {
        *err = arkstore_strerr("%s: %s", ix->name, msg ? msg : sqlite3_errmsg(ix->cat));
        sqlite3_free(msg);
        if (strcmp(sql, "COMMIT") == 0) cat_idle(ix);
        return 0;
    }
    return 1;
}
/******************************************************************************/
// readOnly never writes to the catalog: no WAL switch, no tables made, and opened read-only when the catalog or its
// directory can't be written, so a store on read-only media or another user's can still be searched
int cat_open(Index *ix, int create, int readOnly, char **err)
{
    char path[4096];
    snprintf(path, sizeof(path), "%s/catalog.sqlite", ix->dir);
    if (!create && access(path, F_OK) != 0) {
        *err = arkstore_strerr("no index %s", ix->name);
        return 0;
    }
    if (create && mkdir(ix->dir, 0770) != 0 && errno != EEXIST) {
        *err = arkstore_strerr("mkdir %s: %s", ix->dir, strerror(errno));
        return 0;
    }
    // a catalog that's a link would have SQLite change the file it points to. Not SQLITE_OPEN_NOFOLLOW, which refuses a
    // link anywhere in the path, a store under a linked /opt/arkime too
    struct stat lst;
    if (lstat(path, &lst) == 0 && S_ISLNK(lst.st_mode)) {
        *err = arkstore_strerr("%s is a symlink, a catalog has to be a file", path);
        return 0;
    }
    // made here so it has the store's modes, SQLite gives its -wal and -shm the catalog's; an empty file is an empty db
    if (create) {
        int fd = open(path, O_CREAT | O_EXCL | O_WRONLY | O_NOFOLLOW, 0660);
        if (fd >= 0) close(fd);
    }
    int flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_FULLMUTEX | (create ? SQLITE_OPEN_CREATE : 0);
    // a WAL catalog's reader still wants its -shm writable, read-only is only for when it can't be
    if (readOnly && access(path, W_OK) != 0) flags = SQLITE_OPEN_READONLY | SQLITE_OPEN_FULLMUTEX;
    if (sqlite3_open_v2(path, &ix->cat, flags, NULL) != SQLITE_OK) {
        *err = arkstore_strerr("%s: %s", path, ix->cat ? sqlite3_errmsg(ix->cat) : "open failed");
        sqlite3_close(ix->cat);
        ix->cat = NULL;
        return 0;
    }
    sqlite3_busy_timeout(ix->cat, 30000);
    if (readOnly) {
        // a WAL catalog closed cleanly has no -shm, and a reader that can't make one can't read it at all; with no
        // -wal holding writes it is read as immutable, which needs neither (a read-only medium, another user's store)
        if (sqlite3_exec(ix->cat, "SELECT count(*) FROM sqlite_master", NULL, NULL, NULL) == SQLITE_OK) return 1;
        char wal[4120];
        snprintf(wal, sizeof(wal), "%s-wal", path);
        struct stat st;
        if (stat(wal, &st) == 0 && st.st_size > 0) {
            *err = arkstore_strerr("%s: %s, and its -wal has writes not in it yet, it needs to be opened once where it can be written", path, sqlite3_errmsg(ix->cat));
            sqlite3_close(ix->cat);
            ix->cat = NULL;
            return 0;
        }
        sqlite3_close(ix->cat);
        ix->cat = NULL;
        GString *uri = g_string_new("file:");
        for (const char *c = path; *c; c++) {
            if (g_ascii_isalnum(*c) || strchr("/-._~", *c)) g_string_append_c(uri, *c);
            else g_string_append_printf(uri, "%%%02X", (unsigned char)*c);
        }
        g_string_append(uri, "?immutable=1");
        int rc = sqlite3_open_v2(uri->str, &ix->cat, SQLITE_OPEN_READONLY | SQLITE_OPEN_FULLMUTEX | SQLITE_OPEN_URI, NULL);
        g_string_free(uri, TRUE);
        if (rc != SQLITE_OK || sqlite3_exec(ix->cat, "SELECT count(*) FROM sqlite_master", NULL, NULL, NULL) != SQLITE_OK) {
            *err = arkstore_strerr("%s: %s", path, ix->cat ? sqlite3_errmsg(ix->cat) : "open failed");
            sqlite3_close(ix->cat);
            ix->cat = NULL;
            return 0;
        }
        return 1;
    }
    // two processes making the same new index: the switch to WAL can be refused as locked without the busy handler
    // being asked, so it is tried again for as long as the busy timeout
    for (int tries = 0;; tries++) {
        if (cat_exec(ix,
                     "PRAGMA journal_mode=WAL;"
                     // FULL: a merge's commit must be on disk before cleanup unlinks the segments it replaced
                     "PRAGMA synchronous=FULL;"
                     "CREATE TABLE IF NOT EXISTS segs (name TEXT PRIMARY KEY, rows INTEGER, minLast INTEGER, maxLast INTEGER, bytes INTEGER);"
                     "CREATE TABLE IF NOT EXISTS ov (seq INTEGER PRIMARY KEY AUTOINCREMENT, id TEXT NOT NULL, ops TEXT NOT NULL);"
                     "CREATE TABLE IF NOT EXISTS obsolete (name TEXT PRIMARY KEY, ts INTEGER);", err))
            break;
        int rc = sqlite3_errcode(ix->cat) & 0xff;
        if ((rc != SQLITE_BUSY && rc != SQLITE_LOCKED) || tries >= 1500) return 0;
        free(*err);
        *err = NULL;
        g_usleep(20000);
    }
    // an update's look at the rows of its id since the overlay was read is one probe, not a walk of every newer row.
    // Catalogs from before it get it here; a read-only tree can't, and its searches don't need it
    char *ierr = NULL;
    if (!cat_exec(ix, "CREATE INDEX IF NOT EXISTS ov_id ON ov (id);", &ierr)) free(ierr);
    return 1;
}
/******************************************************************************/
int cat_ov_newer(Index *ix, const char *id, int64_t seq)
{
    sqlite3_stmt *st;
    // seq is the rowid, so only the rows since the stale read are looked at; a delete is stored as exactly this
    if (sqlite3_prepare_v2(ix->cat, "SELECT max(ops = '[{\"op\":\"delete\"}]') FROM ov WHERE seq > ? AND id = ?", -1, &st, NULL) != SQLITE_OK)
        return -1;
    sqlite3_bind_int64(st, 1, seq);
    sqlite3_bind_text(st, 2, id, -1, SQLITE_TRANSIENT);
    int ret = -1;
    if (sqlite3_step(st) == SQLITE_ROW)
        ret = sqlite3_column_type(st, 0) == SQLITE_NULL ? 0 : sqlite3_column_int(st, 0) ? 2 : 1;
    sqlite3_finalize(st);
    return ret;
}
/******************************************************************************/
int cat_add_segment(Index *ix, const char *name, uint32_t rows, int64_t minLast, int64_t maxLast, uint64_t bytes, char **err)
{
    sqlite3_stmt *st;
    if (sqlite3_prepare_v2(ix->cat, "INSERT INTO segs VALUES (?,?,?,?,?)", -1, &st, NULL) != SQLITE_OK) {
        *err = arkstore_strerr("%s: %s", ix->name, sqlite3_errmsg(ix->cat));
        return 0;
    }
    sqlite3_bind_text(st, 1, name, -1, SQLITE_STATIC);
    sqlite3_bind_int64(st, 2, rows);
    sqlite3_bind_int64(st, 3, minLast);
    sqlite3_bind_int64(st, 4, maxLast);
    sqlite3_bind_int64(st, 5, bytes);
    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) {
        *err = arkstore_strerr("%s: %s", ix->name, sqlite3_errmsg(ix->cat));
        return 0;
    }
    ix->dataVersion = -1;
    return 1;
}
/******************************************************************************/
// Removes obsolete files whose grace has passed, called with the write lock held
LOCAL void cat_cleanup(Index *ix)
{
    sqlite3_stmt *st;
    // one cutoff, so no row is dropped without its file
    int64_t cutoff = now_ms() - OBSOLETE_GRACE_MS;
    if (sqlite3_prepare_v2(ix->cat, "SELECT name FROM obsolete WHERE ts < ?", -1, &st, NULL) != SQLITE_OK) return;
    sqlite3_bind_int64(st, 1, cutoff);
    int rc;
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        // only a file of this index's own directory, as merges name them: never a path out of it
        const char *oname = (const char *)sqlite3_column_text(st, 0);
        if (!oname || !*oname || oname[0] == '.' || strchr(oname, '/')) continue;
        char path[4096];
        snprintf(path, sizeof(path), "%s/%s", ix->dir, oname);
        unlink(path);
        strncat(path, ".sum", sizeof(path) - strlen(path) - 1);
        unlink(path);
    }
    sqlite3_finalize(st);
    // a read that stopped early keeps the rows, so the files it didn't reach are removed next time
    if (rc != SQLITE_DONE) return;
    if (sqlite3_prepare_v2(ix->cat, "DELETE FROM obsolete WHERE ts < ?", -1, &st, NULL) != SQLITE_OK) return;
    sqlite3_bind_int64(st, 1, cutoff);
    sqlite3_step(st);
    sqlite3_finalize(st);
}
/******************************************************************************/
// Files a crash left that no catalog row names: a .tmp being written, a .seg renamed into place but not yet listed,
// a .sum whose segment is gone. Only ones untouched for ORPHAN_MS, so another process's write in progress is safe.
// Called with the index lock held.
#define ORPHAN_MS (10 * 60 * 1000)
LOCAL void index_sweep_files(Index *ix)
{
    GHashTable *known = g_hash_table_new_full(ark_str_hash, g_str_equal, g_free, NULL);
    sqlite3_stmt *st;
    if (sqlite3_prepare_v2(ix->cat, "SELECT name FROM segs UNION SELECT name FROM obsolete", -1, &st, NULL) != SQLITE_OK) {
        g_hash_table_destroy(known);
        return;
    }
    int rc;
    while ((rc = sqlite3_step(st)) == SQLITE_ROW)
        g_hash_table_add(known, g_strdup((const char *)sqlite3_column_text(st, 0)));
    sqlite3_finalize(st);
    // without every name the catalog lists, a listed segment would look left by a crash and be removed
    if (rc != SQLITE_DONE) {
        fprintf(stderr, "arkstore: %s: not looking for files left by a crash, its catalog can't be read: %s\n", ix->name, sqlite3_errmsg(ix->cat));
        g_hash_table_destroy(known);
        return;
    }
    DIR *d = opendir(ix->dir);
    if (!d) {
        g_hash_table_destroy(known);
        return;
    }
    int64_t old = now_ms() - ORPHAN_MS;
    struct dirent *de;
    while ((de = readdir(d))) {
        const char *n = de->d_name;
        size_t len = strlen(n);
        int tmp = len > 4 && strcmp(n + len - 4, ".tmp") == 0;
        int seg = len > 4 && strcmp(n + len - 4, ".seg") == 0 && !g_hash_table_contains(known, n);
        int sum = 0;
        if (len > 8 && strcmp(n + len - 8, ".seg.sum") == 0) {
            char *segName = g_strndup(n, len - 4);
            sum = !g_hash_table_contains(known, segName);
            g_free(segName);
        }
        if (!tmp && !seg && !sum) continue;
        char path[4096];
        struct stat sb;
        snprintf(path, sizeof(path), "%s/%s", ix->dir, n);
        if (stat(path, &sb) != 0 || (int64_t)sb.st_mtime * 1000 > old) continue;
        fprintf(stderr, "arkstore: removing %s, left by a crash\n", path);
        unlink(path);
    }
    closedir(d);
    g_hash_table_destroy(known);
}
/******************************************************************************/
// Removes the files earlier merges left behind once their grace is over. Capture's merger does this every pass, an
// index's first open does it too, so files a stopped capture or a finished load left don't stay forever.
LOCAL void index_sweep(Index *ix)
{
    sqlite3_stmt *st;
    int any = 0;
    pthread_mutex_lock(&ix->lock);
    if (sqlite3_prepare_v2(ix->cat, "SELECT 1 FROM obsolete WHERE ts < ? LIMIT 1", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int64(st, 1, now_ms() - OBSOLETE_GRACE_MS);
        any = sqlite3_step(st) == SQLITE_ROW;
        sqlite3_finalize(st);
    }
    char *cerr = NULL;
    if (any && cat_exec(ix, "BEGIN IMMEDIATE", &cerr)) {
        cat_cleanup(ix);
        if (!cat_exec(ix, "COMMIT", &cerr)) {
            char *rerr = NULL;
            cat_exec(ix, "ROLLBACK", &rerr);
            free(rerr);
        }
    }
    free(cerr);
    if (!ix->swept) {
        ix->swept = 1;
        index_sweep_files(ix);
    }
    pthread_mutex_unlock(&ix->lock);
}
/******************************************************************************/
// Swaps the old segments for the merged one in one transaction, refused when another process already merged any
int cat_replace_segments(Index *ix, GPtrArray *oldNames, const char *name, uint32_t rows, int64_t minLast, int64_t maxLast, uint64_t bytes, char **err)
{
    if (!cat_exec(ix, "BEGIN IMMEDIATE", err)) return 0;
    sqlite3_stmt *del, *obs;
    sqlite3_prepare_v2(ix->cat, "DELETE FROM segs WHERE name = ?", -1, &del, NULL);
    sqlite3_prepare_v2(ix->cat, "INSERT OR REPLACE INTO obsolete VALUES (?,?)", -1, &obs, NULL);
    int ok = 1;
    for (guint i = 0; ok && i < oldNames->len; i++) {
        sqlite3_reset(del);
        sqlite3_bind_text(del, 1, g_ptr_array_index(oldNames, i), -1, SQLITE_STATIC);
        if (sqlite3_step(del) != SQLITE_DONE) {
            ok = 0;
            *err = arkstore_strerr("%s: its catalog can't be written: %s", ix->name, sqlite3_errmsg(ix->cat));
            break;
        }
        if (sqlite3_changes(ix->cat) != 1) {
            ok = 0;
            *err = arkstore_strerr("%s: segment %s was already merged", ix->name, (char *)g_ptr_array_index(oldNames, i));
            break;
        }
        sqlite3_reset(obs);
        sqlite3_bind_text(obs, 1, g_ptr_array_index(oldNames, i), -1, SQLITE_STATIC);
        sqlite3_bind_int64(obs, 2, now_ms());
        if (sqlite3_step(obs) != SQLITE_DONE) {
            ok = 0;
            *err = arkstore_strerr("%s: %s", ix->name, sqlite3_errmsg(ix->cat));
        }
    }
    sqlite3_finalize(del);
    sqlite3_finalize(obs);
    if (ok) ok = cat_add_segment(ix, name, rows, minLast, maxLast, bytes, err);
    if (ok) cat_cleanup(ix);
    char *e2 = NULL;
    if (!cat_exec(ix, ok ? "COMMIT" : "ROLLBACK", &e2)) {
        if (ok) *err = e2;
        else free(e2);
        ok = 0;
    }
    ix->dataVersion = -1;
    return ok;
}
/******************************************************************************/
int cat_add_overlay(Index *ix, const char *id, const char *opsJson, char **err)
{
    sqlite3_stmt *st;
    cat_idle(ix);
    if (sqlite3_prepare_v2(ix->cat, "INSERT INTO ov (id, ops) VALUES (?,?)", -1, &st, NULL) != SQLITE_OK) {
        *err = arkstore_strerr("%s: %s", ix->name, sqlite3_errmsg(ix->cat));
        return 0;
    }
    sqlite3_bind_text(st, 1, id, -1, SQLITE_STATIC);
    sqlite3_bind_text(st, 2, opsJson, -1, SQLITE_STATIC);
    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) {
        *err = arkstore_strerr("%s: %s", ix->name, sqlite3_errmsg(ix->cat));
        return 0;
    }
    ix->dataVersion = -1;
    return 1;
}

/******************************************************************************/
// Indices
/******************************************************************************/
LOCAL int valid_index_name(const char *name)
{
    if (!name || !*name || name[0] == '.' || strlen(name) > 200) return 0;
    for (const char *p = name; *p; p++)
        if (*p == '/' || *p == '\\') return 0;
    return 1;
}
/******************************************************************************/
// Whether the index is on disk, so a failed open can be told from one that isn't there
int arkstore_index_exists(ArkstoreDb *db, const char *name)
{
    if (!valid_index_name(name)) return 0;
    char path[4096];
    snprintf(path, sizeof(path), "%s/%s/catalog.sqlite", db->dir, name);
    return access(path, F_OK) == 0;
}
/******************************************************************************/
Index *db_index(ArkstoreDb *db, const char *name, int create, char **err)
{
    if (!valid_index_name(name)) {
        *err = arkstore_strerr("bad index name '%s'", name ? name : "");
        return NULL;
    }
    char path[4096];
    snprintf(path, sizeof(path), "%s/%s/catalog.sqlite", db->dir, name);
    struct stat cst;
    int have = stat(path, &cst) == 0;
    pthread_mutex_lock(&db->lock);
    Index *ix = g_hash_table_lookup(db->indices, name);
    if (ix && have && ix->dev == cst.st_dev && ix->ino == cst.st_ino) {
        // index_unref drops refs without db->lock
        __atomic_add_fetch(&ix->refs, 1, __ATOMIC_ACQ_REL);
        pthread_mutex_unlock(&db->lock);
        return ix;
    }
    if (ix) {
        // deleted, and maybe made again, since it was opened
        g_hash_table_steal(db->indices, name);
        index_unref(ix);
    }
    ix = calloc(1, sizeof(Index));
    ix->name = strdup(name);
    ix->dir = arkstore_strerr("%s/%s", db->dir, name);
    ix->dataVersion = -1;
    ix->ovSeq = -1;
    ix->segs = g_ptr_array_new();
    ix->refs = 2;
    pthread_mutex_init(&ix->lock, NULL);
    if (!cat_open(ix, create && !db->readOnly, db->readOnly, err)) {
        pthread_mutex_unlock(&db->lock);
        ix->refs = 1;
        index_unref(ix);
        return NULL;
    }
    if (stat(path, &cst) == 0) {
        ix->dev = cst.st_dev;
        ix->ino = cst.st_ino;
    }
    g_hash_table_insert(db->indices, ix->name, ix);
    pthread_mutex_unlock(&db->lock);
    if (!db->readOnly) index_sweep(ix);
    return ix;
}
/******************************************************************************/
void ov_unref(Ov *ov)
{
    if (!ov || __atomic_sub_fetch(&ov->refs, 1, __ATOMIC_ACQ_REL) > 0) return;
    g_hash_table_destroy(ov->byId);
    g_hash_table_destroy(ov->fields);
    g_hash_table_destroy(ov->deleted);
    arena_free(&ov->arena);
    free(ov);
}
/******************************************************************************/
void index_unref(Index *ix)
{
    if (!ix || __atomic_sub_fetch(&ix->refs, 1, __ATOMIC_ACQ_REL) > 0) return;
    for (guint i = 0; i < ix->segs->len; i++)
        seg_unref(g_ptr_array_index(ix->segs, i));
    g_ptr_array_free(ix->segs, TRUE);
    ov_unref(ix->ov);
    if (ix->cat) sqlite3_close(ix->cat);
    pthread_mutex_destroy(&ix->lock);
    free(ix->name);
    free(ix->dir);
    free(ix);
}
/******************************************************************************/
LOCAL void ptr_array_free(gpointer p)
{
    g_ptr_array_free(p, TRUE);
}
/******************************************************************************/
// NULL with *err when the overlay can't be read whole, a part of it would lose deletes and tags
LOCAL Ov *ov_load(Index *ix, char **err)
{
    static uint64_t ovGen;
    Ov *ov = calloc(1, sizeof(Ov));
    ov->refs = 1;
    ov->gen = __atomic_add_fetch(&ovGen, 1, __ATOMIC_RELAXED);
    ov->byId = g_hash_table_new_full(ark_str_hash, g_str_equal, NULL, ptr_array_free);
    ov->fields = g_hash_table_new_full(ark_str_hash, g_str_equal, NULL, ptr_array_free);
    ov->deleted = g_hash_table_new(ark_str_hash, g_str_equal);
    // field -> the ids already in its list, so an id updated again later is listed once
    GHashTable *listed = g_hash_table_new_full(ark_str_hash, g_str_equal, NULL, (GDestroyNotify)g_hash_table_destroy);
    sqlite3_stmt *st;
    if (sqlite3_prepare_v2(ix->cat, "SELECT id, ops FROM ov ORDER BY seq", -1, &st, NULL) != SQLITE_OK) {
        *err = arkstore_strerr("%s: %s", ix->name, sqlite3_errmsg(ix->cat));
        g_hash_table_destroy(listed);
        ov_unref(ov);
        return NULL;
    }
    int rc;
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        const char *id = (const char *)sqlite3_column_text(st, 0);
        const char *ops = (const char *)sqlite3_column_text(st, 1);
        CJ *arr = cj_parse(&ov->arena, ops, strlen(ops), NULL);
        if (!arr || arr->type != CJ_ARR) continue;
        gpointer key = NULL, listp = NULL;
        if (!g_hash_table_lookup_extended(ov->byId, id, &key, &listp)) {
            key = arena_strndup(&ov->arena, id, strlen(id));
            listp = g_ptr_array_new();
            g_hash_table_insert(ov->byId, key, listp);
        }
        GPtrArray *list = listp;
        for (CJ *o = arr->child; o; o = o->next) {
            const char *op = cj_str(cj_get(o, "op"), "");
            OvOp *x = arena_alloc(&ov->arena, sizeof(OvOp));
            memset(x, 0, sizeof(*x));
            x->field = cj_str(cj_get(o, "field"), NULL);
            if (strcmp(op, "add") == 0) x->op = OV_ADD, x->value = cj_get(o, "values");
            else if (strcmp(op, "append") == 0) x->op = OV_APPEND, x->value = cj_get(o, "values");
            else if (strcmp(op, "remove") == 0) x->op = OV_REMOVE, x->value = cj_get(o, "values");
            else if (strcmp(op, "set") == 0) x->op = OV_SET, x->value = cj_get(o, "value");
            else if (strcmp(op, "unset") == 0) x->op = OV_UNSET;
            else if (strcmp(op, "count") == 0) {
                x->op = OV_COUNT;
                x->of = cj_str(cj_get(o, "of"), NULL);
                x->dropEmpty = cj_get(o, "dropEmpty") && cj_get(o, "dropEmpty")->type == CJ_TRUE;
                if (!x->of) continue;
            } else if (strcmp(op, "delete") == 0) x->op = OV_DELETE;
            else continue;
            if (x->op == OV_DELETE) {
                g_hash_table_insert(ov->deleted, key, GINT_TO_POINTER(1));
            } else if (x->field) {
                const char *touched[2] = {x->field, x->dropEmpty ? x->of : NULL};
                for (int t = 0; t < 2 && touched[t]; t++) {
                    GPtrArray *ids = g_hash_table_lookup(ov->fields, touched[t]);
                    GHashTable *seen = g_hash_table_lookup(listed, touched[t]);
                    if (!ids) {
                        ids = g_ptr_array_new();
                        g_hash_table_insert(ov->fields, (gpointer)touched[t], ids);
                        seen = g_hash_table_new(g_direct_hash, g_direct_equal);
                        g_hash_table_insert(listed, (gpointer)touched[t], seen);
                    }
                    if (g_hash_table_add(seen, key))
                        g_ptr_array_add(ids, key);
                }
            } else {
                continue;
            }
            g_ptr_array_add(list, x);
        }
    }
    if (rc != SQLITE_DONE) *err = arkstore_strerr("%s: %s", ix->name, sqlite3_errmsg(ix->cat));
    sqlite3_finalize(st);
    g_hash_table_destroy(listed);
    if (rc != SQLITE_DONE) {
        ov_unref(ov);
        return NULL;
    }
    return ov;
}
/******************************************************************************/
LOCAL int seg_name_cmp(gconstpointer a, gconstpointer b)
{
    const Seg *x = *(Seg *const *)a, *y = *(Seg *const *)b;
    // newest data first
    if (x->maxLast != y->maxLast) return x->maxLast > y->maxLast ? -1 : 1;
    return strcmp(x->name, y->name);
}
/******************************************************************************/
int index_refresh(ArkstoreDb *db, Index *ix, int needOv, char **err)
{
    (void)db;
    struct stat dst;
    if (stat(ix->dir, &dst) != 0) {
        // removed by arkstore_delete_index, here or in another process
        for (guint i = 0; i < ix->segs->len; i++)
            seg_unref(g_ptr_array_index(ix->segs, i));
        g_ptr_array_set_size(ix->segs, 0);
        return 1;
    }
    int64_t version = -2;
    sqlite3_stmt *vs;
    if (sqlite3_prepare_v2(ix->cat, "PRAGMA data_version", -1, &vs, NULL) == SQLITE_OK) {
        if (sqlite3_step(vs) == SQLITE_ROW) version = sqlite3_column_int64(vs, 0);
        sqlite3_finalize(vs);
    }
    if (version == ix->dataVersion && ix->ov) return 1;

    // Read the segment list and overlay together
    char *e = NULL;
    if (!cat_exec(ix, "BEGIN", &e)) {
        *err = e;
        return 0;
    }
    GHashTable *have = g_hash_table_new(ark_str_hash, g_str_equal);
    for (guint i = 0; i < ix->segs->len; i++) {
        Seg *s = g_ptr_array_index(ix->segs, i);
        g_hash_table_insert(have, s->name, s);
    }
    GPtrArray *segs = g_ptr_array_new();
    sqlite3_stmt *st;
    int ok = 1, missed = 0, notSegs = 0;
    if (sqlite3_prepare_v2(ix->cat, "SELECT name, rows FROM segs", -1, &st, NULL) == SQLITE_OK) {
        int rc;
        while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
            const char *name = (const char *)sqlite3_column_text(st, 0);
            Seg *s = g_hash_table_lookup(have, name);
            if (s) {
                g_hash_table_remove(have, name);
            } else {
                char *serr = NULL;
                int notSeg = 0;
                s = seg_open(ix->dir, name, &notSeg, &serr);
                // the footer's row count is what hits.total and every column read go by
                if (s && s->rows != (uint64_t)sqlite3_column_int64(st, 1)) {
                    serr = arkstore_strerr("%s/%s has %u rows, its catalog says %lld", ix->dir, name, s->rows, sqlite3_column_int64(st, 1));
                    seg_unref(s);
                    s = NULL;
                }
                if (!s) {
                    // logged once per change, it is retried every refresh
                    if (!ix->missing) fprintf(stderr, "arkstore: %s\n", serr);
                    free(serr);
                    missed++;
                    notSegs += notSeg;
                    continue;
                }
            }
            g_ptr_array_add(segs, s);
        }
        // a list that stopped early would answer from part of the index as if it were all of it
        if (rc != SQLITE_DONE) {
            ok = 0;
            *err = arkstore_strerr("%s: its catalog can't be read: %s", ix->name, sqlite3_errmsg(ix->cat));
        }
        sqlite3_finalize(st);
    } else {
        ok = 0;
        *err = arkstore_strerr("%s: %s", ix->name, sqlite3_errmsg(ix->cat));
    }
    // ov rows are only ever added, so the same last seq is the same overlay: keep it, and its gen, so capture's
    // flushes don't throw away every cached filter and answer of the index
    int64_t ovSeq = -1;
    int staleOv = 0;
    if (ok && sqlite3_prepare_v2(ix->cat, "SELECT coalesce(max(seq),0) FROM ov", -1, &st, NULL) == SQLITE_OK) {
        if (sqlite3_step(st) == SQLITE_ROW) ovSeq = sqlite3_column_int64(st, 0);
        sqlite3_finalize(st);
    }
    if (ok && ovSeq < 0) {
        ok = 0;
        *err = arkstore_strerr("%s: its catalog can't be read: %s", ix->name, sqlite3_errmsg(ix->cat));
    }
    Ov *ov = NULL;
    if (ok && ix->ov && ovSeq >= 0 && (ovSeq == ix->ovSeq || !needOv)) {
        staleOv = ovSeq != ix->ovSeq;
        ov = ix->ov;
        __atomic_add_fetch(&ov->refs, 1, __ATOMIC_ACQ_REL);
    } else if (ok) {
        ov = ov_load(ix, err);
        if (ov) {
            ov->seq = ovSeq;
            ix->ovSeq = ovSeq;
        } else {
            ok = 0;
        }
    }
    cat_exec(ix, "COMMIT", &e);
    free(e);
    if (!ok) {
        for (guint i = 0; i < segs->len; i++) {
            Seg *s = g_ptr_array_index(segs, i);
            if (!g_hash_table_contains(have, s->name)) seg_unref(s);
        }
        g_ptr_array_free(segs, TRUE);
        g_hash_table_destroy(have);
        return 0;
    }
    // Segments no longer listed
    GHashTableIter it;
    gpointer k, v;
    g_hash_table_iter_init(&it, have);
    while (g_hash_table_iter_next(&it, &k, &v))
        seg_unref(v);
    g_hash_table_destroy(have);
    g_ptr_array_sort(segs, seg_name_cmp);
    g_ptr_array_free(ix->segs, TRUE);
    ix->segs = segs;
    ov_unref(ix->ov);
    ix->ov = ov;
    // a segment that didn't open (out of files or maps) is tried again by the next search, and so is an overlay kept stale
    ix->dataVersion = missed || staleOv ? -1 : version;
    ix->ovStale = staleOv;
    __atomic_store_n(&ix->notSegs, notSegs, __ATOMIC_RELEASE);
    __atomic_store_n(&ix->missing, missed, __ATOMIC_RELEASE);
    return 1;
}
/******************************************************************************/
GPtrArray *index_snapshot(ArkstoreDb *db, Index *ix, Ov **ov, char **err)
{
    return index_snapshot_ov(db, ix, ov, 1, NULL, err);
}
GPtrArray *index_snapshot_ov(ArkstoreDb *db, Index *ix, Ov **ov, int needOv, int *stale, char **err)
{
    pthread_mutex_lock(&ix->lock);
    // Another process's writes show at most refreshMs late, like an ES refresh_interval, so the snapshot (and the
    // cached answers keyed by it) holds between refreshes. This process's own writes set dataVersion to -1.
    int64_t now = now_ms();
    uint32_t epoch = __atomic_load_n(&db->refreshEpoch, __ATOMIC_ACQUIRE);
    int64_t refreshMs = __atomic_load_n(&db->refreshMs, __ATOMIC_RELAXED);
    // an update (needOv 0) always looks, a cheap data_version read when nothing changed, so a session capture wrote a
    // moment ago can be tagged without waiting out the refresh interval
    if (!needOv || !ix->ov || ix->dataVersion == -1 || ix->refreshEpoch != epoch || now - ix->refreshedAt >= refreshMs) {
        if (!index_refresh(db, ix, needOv, err)) {
            pthread_mutex_unlock(&ix->lock);
            return NULL;
        }
        ix->refreshedAt = now;
        ix->refreshEpoch = epoch;
    }
    GPtrArray *segs = g_ptr_array_sized_new(ix->segs->len);
    for (guint i = 0; i < ix->segs->len; i++) {
        Seg *s = g_ptr_array_index(ix->segs, i);
        __atomic_add_fetch(&s->refs, 1, __ATOMIC_ACQ_REL);
        __atomic_store_n(&s->lastUsed, now, __ATOMIC_RELAXED);
        g_ptr_array_add(segs, s);
    }
    *ov = ix->ov;
    if (*ov) __atomic_add_fetch(&(*ov)->refs, 1, __ATOMIC_ACQ_REL);
    if (stale) *stale = ix->ovStale;
    pthread_mutex_unlock(&ix->lock);
    return segs;
}
/******************************************************************************/
void arkstore_set_refresh(ArkstoreDb *db, int64_t ms)
{
    __atomic_store_n(&db->refreshMs, ms < 0 ? 0 : ms, __ATOMIC_RELAXED);
}
LOCAL void db_prune_gone(ArkstoreDb *db);
void arkstore_refresh(ArkstoreDb *db)
{
    db_prune_gone(db);
    __atomic_add_fetch(&db->refreshEpoch, 1, __ATOMIC_ACQ_REL);
}
/******************************************************************************/
typedef struct {
    Index   *ix;
    Seg     *s;
    int      col;
    uint64_t used;
} TrimSeg;
LOCAL int trim_cmp(const void *a, const void *b)
{
    uint64_t x = ((const TrimSeg *)a)->used, y = ((const TrimSeg *)b)->used;
    return x < y ? -1 : x > y;
}
size_t arkstore_trim(ArkstoreDb *db)
{
    size_t budget = arkstore_col_budget();
    if (!budget || arkstore_col_bytes() <= budget) return 0;
    // down to 3/4 of the budget, so the next searches don't each evict a little
    return arkstore_trim_to(db, budget / 4 * 3);
}
// Evicts the least recently used columns that no search is using, down to target bytes. Returns the bytes it freed
size_t arkstore_trim_to(ArkstoreDb *db, size_t target)
{
    if (arkstore_col_bytes() <= target) return 0;
    size_t freed = 0;
    static pthread_mutex_t trimLock = PTHREAD_MUTEX_INITIALIZER;
    if (pthread_mutex_trylock(&trimLock) != 0) return 0;   // another search is already trimming

    GPtrArray *ixs = g_ptr_array_new();
    pthread_mutex_lock(&db->lock);
    GHashTableIter it;
    gpointer k, v;
    g_hash_table_iter_init(&it, db->indices);
    while (g_hash_table_iter_next(&it, &k, &v)) {
        Index *ix = v;
        __atomic_add_fetch(&ix->refs, 1, __ATOMIC_ACQ_REL);
        g_ptr_array_add(ixs, ix);
    }
    pthread_mutex_unlock(&db->lock);

    GArray *cands = g_array_new(FALSE, FALSE, sizeof(TrimSeg));
    GPtrArray *held = g_ptr_array_new();
    for (guint i = 0; i < ixs->len; i++) {
        Index *ix = g_ptr_array_index(ixs, i);
        pthread_mutex_lock(&ix->lock);
        for (guint j = 0; j < ix->segs->len; j++) {
            Seg *s = g_ptr_array_index(ix->segs, j);
            if (!__atomic_load_n(&s->memBytes, __ATOMIC_RELAXED)) continue;
            // one ref for the segment, the least recently used columns go first so a dashboard's common ones stay
            __atomic_add_fetch(&s->refs, 1, __ATOMIC_ACQ_REL);
            g_ptr_array_add(held, s);
            for (int c = 0; c < s->ncols; c++) {
                if (!__atomic_load_n(&s->cols[c].memBytes, __ATOMIC_RELAXED)) continue;
                TrimSeg t = {ix, s, c, __atomic_load_n(&s->cols[c].lastUsed, __ATOMIC_RELAXED)};
                g_array_append_val(cands, t);
            }
        }
        pthread_mutex_unlock(&ix->lock);
    }
    if (cands->len) qsort(cands->data, cands->len, sizeof(TrimSeg), trim_cmp);

    const uint64_t before = arkstore_use_before();
    for (guint i = 0; i < cands->len && arkstore_col_bytes() > target; i++) {
        TrimSeg *t = &g_array_index(cands, TrimSeg, i);
        // Under the index lock no search can take the segment, and with only the index's ref and ours none has it. When the
        // others are all searches', the columns none of them has used can go. refs is read first: a search takes its ref
        // before it is counted, and is no longer counted before it gives it back, so one that isn't a search's shows
        pthread_mutex_lock(&t->ix->lock);
        int live = 0;
        for (guint j = 0; j < t->ix->segs->len && !live; j++)
            live = g_ptr_array_index(t->ix->segs, j) == t->s;
        const int refs = __atomic_load_n(&t->s->refs, __ATOMIC_SEQ_CST), searches = __atomic_load_n(&t->s->searches, __ATOMIC_SEQ_CST);
        Col *c = &t->s->cols[t->col];
        const size_t had = __atomic_load_n(&c->memBytes, __ATOMIC_RELAXED);
        if (live && refs == 2) {
            col_evict(t->s, c);
            freed += had;
        } else if (live && refs == 2 + searches && t->used < before && col_evict_unused(t->s, c, before)) freed += had;
        pthread_mutex_unlock(&t->ix->lock);
    }
    for (guint i = 0; i < held->len; i++)
        seg_unref(g_ptr_array_index(held, i));
    g_ptr_array_free(held, TRUE);
    g_array_free(cands, TRUE);
    for (guint i = 0; i < ixs->len; i++)
        index_unref(g_ptr_array_index(ixs, i));
    g_ptr_array_free(ixs, TRUE);
    pthread_mutex_unlock(&trimLock);
    return freed;
}
/******************************************************************************/
LOCAL GPtrArray *list_index_names(ArkstoreDb *db);
// Every segment of every index decompressed whole and checked, the damaged ones printed: returns how many blobs failed,
// -1 when an index can't be opened
int arkstore_verify(ArkstoreDb *db, FILE *out)
{
    GPtrArray *names = list_index_names(db);
    int bad = 0, segs = 0, nidx = names->len;
    for (guint i = 0; i < names->len; i++) {
        char *err = NULL;
        Index *ix = db_index(db, g_ptr_array_index(names, i), 0, &err);
        if (!ix) {
            fprintf(out, "%s: %s\n", (char *)g_ptr_array_index(names, i), err);
            free(err);
            bad = -1;
            continue;
        }
        Ov *ov = NULL;
        GPtrArray *snap = index_snapshot(db, ix, &ov, &err);
        if (!snap) {
            fprintf(out, "%s: %s\n", ix->name, err);
            free(err);
            index_unref(ix);
            bad = -1;
            continue;
        }
        for (guint j = 0; j < snap->len; j++, segs++) {
            int n = seg_verify(g_ptr_array_index(snap, j), out);
            if (bad >= 0) bad += n;
        }
        // listed but unreadable: truncated, missing or a bad footer
        int missing = __atomic_load_n(&ix->missing, __ATOMIC_ACQUIRE);
        if (missing) {
            fprintf(out, "%s: %d listed segments won't open\n", ix->name, missing);
            segs += missing;
            if (bad >= 0) bad += missing;
        }
        snapshot_free(snap, ov);
        index_unref(ix);
    }
    g_ptr_array_free(names, TRUE);
    fprintf(out, "%d indices, %d segments checked, %d damaged blobs\n", nidx, segs, bad < 0 ? 0 : bad);
    return bad;
}
/******************************************************************************/
// A search's segment it is done with: its columns go now when nothing else holds the segment, as arkstore_trim would
// once the search ends. Held means the index's ref and the search's snapshot, or only the snapshot once merged away.
void arkstore_release_seg(Index *ix, Seg *s)
{
    if (!__atomic_load_n(&s->memBytes, __ATOMIC_RELAXED)) return;
    pthread_mutex_lock(&ix->lock);
    int live = 0;
    for (guint j = 0; j < ix->segs->len && !live; j++)
        live = g_ptr_array_index(ix->segs, j) == s;
    if (__atomic_load_n(&s->refs, __ATOMIC_ACQUIRE) == (live ? 2 : 1)) {
        for (int c = 0; c < s->ncols; c++)
            if (__atomic_load_n(&s->cols[c].memBytes, __ATOMIC_RELAXED)) col_evict(s, &s->cols[c]);
    }
    pthread_mutex_unlock(&ix->lock);
}
/******************************************************************************/
typedef struct {
    const char *name;
    size_t      bytes, dict, codes;
    int         segs;
} ColRep;
LOCAL int colrep_cmp(const void *a, const void *b)
{
    size_t x = (*(ColRep * const *)a)->bytes, y = (*(ColRep * const *)b)->bytes;
    return x < y ? 1 : x > y ? -1 : 0;
}
// The decompressed columns held, by field, biggest first: what a search's memory went to
void arkstore_col_report(ArkstoreDb *db, FILE *f, int top)
{
    GHashTable *by = g_hash_table_new_full(ark_str_hash, g_str_equal, NULL, free);
    pthread_mutex_lock(&db->lock);
    GHashTableIter it;
    gpointer k, v;
    g_hash_table_iter_init(&it, db->indices);
    while (g_hash_table_iter_next(&it, &k, &v)) {
        Index *ix = v;
        pthread_mutex_lock(&ix->lock);
        for (guint j = 0; j < ix->segs->len; j++) {
            Seg *s = g_ptr_array_index(ix->segs, j);
            for (int c = 0; __atomic_load_n(&s->memBytes, __ATOMIC_RELAXED) && c < s->ncols; c++) {
                Col *col = &s->cols[c];
                if (!__atomic_load_n(&col->memBytes, __ATOMIC_RELAXED)) continue;
                ColRep *r = g_hash_table_lookup(by, col->name);
                if (!r) {
                    r = calloc(1, sizeof(ColRep));
                    r->name = col->name;
                    g_hash_table_insert(by, col->name, r);
                }
                r->bytes += __atomic_load_n(&col->memBytes, __ATOMIC_RELAXED);
                r->segs++;
                if (col->loaded) r->codes += col->cRaw + col->vRaw + col_offs_bytes(col, s->rows);
                if (col->dictLoaded && col->type != T_KEYWORD && col->type != T_RAW) r->dict += col->dRaw;
            }
        }
        pthread_mutex_unlock(&ix->lock);
    }
    GPtrArray *list = g_ptr_array_new();
    g_hash_table_iter_init(&it, by);
    while (g_hash_table_iter_next(&it, &k, &v)) g_ptr_array_add(list, v);
    g_ptr_array_sort(list, colrep_cmp);
    for (guint i = 0; i < list->len && (int)i < top; i++) {
        ColRep *r = g_ptr_array_index(list, i);
        fprintf(f, "  %-28s %7zu MB  codes %6zu MB  dict %6zu MB  other %6zu MB  in %d segs\n", r->name, r->bytes >> 20,
                r->codes >> 20, r->dict >> 20, (r->bytes - (r->codes + r->dict < r->bytes ? r->codes + r->dict : r->bytes)) >> 20, r->segs);
    }
    pthread_mutex_unlock(&db->lock);
    g_ptr_array_free(list, TRUE);
    g_hash_table_destroy(by);
}
/******************************************************************************/
void snapshot_free(GPtrArray *segs, Ov *ov)
{
    if (segs) {
        for (guint i = 0; i < segs->len; i++)
            seg_unref(g_ptr_array_index(segs, i));
        g_ptr_array_free(segs, TRUE);
    }
    ov_unref(ov);
}

/******************************************************************************/
// Ingest and flush
/******************************************************************************/
LOCAL Buf *db_buf(ArkstoreDb *db, const char *index)
{
    Buf *b = g_hash_table_lookup(db->bufs, index);
    if (!b) {
        b = buf_new(index);
        g_hash_table_insert(db->bufs, b->index, b);
    }
    return b;
}
/******************************************************************************/
int arkstore_ingest(ArkstoreDb *db, const char *data, size_t len, char **err)
{
    if (db->readOnly) {
        *err = arkstore_strerr("read only");
        return 0;
    }
    pthread_mutex_lock(&db->lock);
    const char *p = data, *end = data + len;
    char *hdrIndex = NULL, *hdrId = NULL;
    int ok = 1, lineNo = 0, skipped = 0, badAction = 0, dropNext = 0;
    while (p < end) {
        const char *nl = memchr(p, '\n', end - p);
        const char *le = nl ? nl : end;
        lineNo++;
        const char *s = p;
        p = nl ? nl + 1 : end;
        while (s < le && (*s == ' ' || *s == '\r' || *s == '\t')) s++;
        if (s == le) continue;
        // the doc after an action line that was refused, already counted with it
        if (dropNext) {
            dropNext = 0;
            continue;
        }
        Arena a = {0};
        const char *perr = NULL;
        CJ *doc = cj_parse_max(&a, s, le - s, &perr, INGEST_MAX_NODES);
        // a bad line costs its own doc, not the rest of the bulk; the first error is kept and they are counted as dropped
        if (!doc || doc->type != CJ_OBJ) {
            if (ok) *err = arkstore_strerr("line %d: %s", lineNo, doc ? "not an object" : perr);
            arena_free(&a);
            ok = 0;
            // a bad _bulk action line and the doc after it are one lost doc
            badAction = (size_t)(le - s) > 9 && (strncmp(s, "{\"index\":", 9) == 0 || strncmp(s, "{\"create\":", 10) == 0);
            skipped++;
            free(hdrIndex);
            free(hdrId);
            hdrIndex = hdrId = NULL;
            continue;
        }
        // An ES _bulk action line names the doc that follows
        CJ *act = doc->len == 1 ? (cj_get(doc, "index") ? cj_get(doc, "index") : cj_get(doc, "create")) : NULL;
        if (act && act->type == CJ_OBJ) {
            free(hdrIndex);
            free(hdrId);
            hdrIndex = hdrId = NULL;
            // an _id or _index read as a C string stops at a NUL, it would name another session or partition
            if (cj_has_nul(cj_get(act, "_id")) || cj_has_nul(cj_get(act, "_index"))) {
                if (ok) *err = arkstore_strerr("line %d: an _id or _index with a NUL", lineNo);
                arena_free(&a);
                ok = 0;
                skipped++;
                dropNext = 1;
                continue;
            }
            hdrIndex = strdup(cj_str(cj_get(act, "_index"), ""));
            const char *id = cj_str(cj_get(act, "_id"), NULL);
            hdrId = id ? strdup(id) : NULL;
            arena_free(&a);
            continue;
        }
        const char *index = hdrIndex ? hdrIndex : cj_str(cj_get(doc, "index"), NULL);
        const char *id = hdrIndex ? hdrId : cj_str(cj_get(doc, "_id"), NULL);
        if (!index || !*index) {
            arena_free(&a);
            if (badAction) {
                badAction = 0;
                continue;
            }
            if (ok) *err = arkstore_strerr("line %d: doc without an index", lineNo);
            ok = 0;
            skipped++;
            continue;
        }
        badAction = 0;
        // a partition that can't be made would fail every flush of the buffer from then on
        if (!valid_index_name(index)) {
            if (ok) *err = arkstore_strerr("line %d: bad index name '%.200s'", lineNo, index);
            arena_free(&a);
            ok = 0;
            skipped++;
            free(hdrIndex);
            free(hdrId);
            hdrIndex = hdrId = NULL;
            continue;
        }
        Buf *b = db_buf(db, index);
        char *aerr = NULL;
        if (!buf_add_doc(db, b, doc, id, &aerr)) {
            // the _id too, a line number of one bulk isn't something to look up
            if (ok) *err = arkstore_strerr("line %d%s%.200s%s: %s", lineNo, id ? ", _id '" : "", id ? id : "", id ? "'" : "", aerr ? aerr : "bad doc");
            free(aerr);
            arena_free(&a);
            ok = 0;
            skipped++;
            free(hdrIndex);
            free(hdrId);
            hdrIndex = hdrId = NULL;
            continue;
        }
        db->buffered++;
        free(hdrIndex);
        free(hdrId);
        hdrIndex = hdrId = NULL;
        arena_free(&a);
    }
    free(hdrIndex);
    free(hdrId);
    if (skipped) {
        __atomic_add_fetch(&db->dropped, skipped, __ATOMIC_RELAXED);
        // the count first, so a caller can tell the rest was buffered, and not send them again
        char *e2 = arkstore_strerr("%d bad docs skipped, the rest buffered: %s", skipped, *err);
        free(*err);
        *err = e2;
    }
    pthread_mutex_unlock(&db->lock);
    return ok;
}
/******************************************************************************/
uint64_t arkstore_buffered(ArkstoreDb *db)
{
    return db->buffered;
}
uint64_t arkstore_dropped(ArkstoreDb *db)
{
    return __atomic_load_n(&db->dropped, __ATOMIC_RELAXED);
}
/******************************************************************************/
LOCAL int write_buf(ArkstoreDb *db, Buf *b, char **err)
{
    Index *ix = db_index(db, b->index, 1, err);
    if (!ix) return 0;
    uint32_t rows;
    int64_t minLast, maxLast;
    uint64_t bytes;
    char *name = buf_write(db, b, ix->dir, &rows, &minLast, &maxLast, &bytes, err);
    int ok = 0;
    if (name) {
        pthread_mutex_lock(&ix->lock);
        cat_idle(ix);
        ok = cat_add_segment(ix, name, rows, minLast, maxLast, bytes, err);
        pthread_mutex_unlock(&ix->lock);
        if (!ok) {
            char path[4096];
            snprintf(path, sizeof(path), "%s/%s", ix->dir, name);
            unlink(path);
        }
        free(name);
    }
    index_unref(ix);
    return ok;
}
/******************************************************************************/
int arkstore_flush(ArkstoreDb *db, char **err)
{
    pthread_mutex_lock(&db->lock);
    GHashTable *bufs = db->bufs;
    db->bufs = g_hash_table_new(ark_str_hash, g_str_equal);
    db->buffered = 0;
    pthread_mutex_unlock(&db->lock);

    // Earlier flushes' buffers that failed go first. Every buffer is tried, one that fails is kept for the next
    // flush, up to FLUSH_TRIES times, so a full disk or a busy catalog loses nothing once it clears.
    pthread_mutex_lock(&db->lock);
    GPtrArray *todo = db->failed ? db->failed : g_ptr_array_new();
    db->failed = NULL;
    pthread_mutex_unlock(&db->lock);
    GHashTableIter it;
    gpointer k, v;
    g_hash_table_iter_init(&it, bufs);
    while (g_hash_table_iter_next(&it, &k, &v))
        g_ptr_array_add(todo, v);
    g_hash_table_destroy(bufs);

    int ok = 1;
    GPtrArray *failed = NULL;
    for (guint i = 0; i < todo->len; i++) {
        Buf *b = g_ptr_array_index(todo, i);
        char *e = NULL;
        if (!b->rows || write_buf(db, b, &e)) {
            buf_free(b);
            continue;
        }
        if (ok) *err = e;
        else free(e);
        ok = 0;
        if (++b->tries >= FLUSH_TRIES) {
            fprintf(stderr, "arkstore: %s: dropping %u docs after %d failed flushes\n", b->index, b->rows, b->tries);
            __atomic_add_fetch(&db->dropped, b->rows, __ATOMIC_RELAXED);
            buf_free(b);
            continue;
        }
        if (!failed) failed = g_ptr_array_new();
        g_ptr_array_add(failed, b);
    }
    g_ptr_array_free(todo, TRUE);
    if (failed) {
        pthread_mutex_lock(&db->lock);
        for (guint i = 0; i < failed->len; i++)
            db->buffered += ((Buf *)g_ptr_array_index(failed, i))->rows;
        if (db->failed) {
            for (guint i = 0; i < db->failed->len; i++)
                g_ptr_array_add(failed, g_ptr_array_index(db->failed, i));
            g_ptr_array_free(db->failed, TRUE);
        }
        db->failed = failed;
        pthread_mutex_unlock(&db->lock);
    }
    return ok;
}

/******************************************************************************/
// Merge
/******************************************************************************/
// Adds one column of every kept row of s to b. A damaged column fails it with *err: a search reads one as missing,
// a copy would make that loss permanent
LOCAL int buf_add_col(Buf *b, Seg *s, Col *c, uint32_t base, const uint32_t *rowMap, char **err)
{
    uint32_t cap = 1024;
    uint32_t *codes = malloc(sizeof(uint32_t) * cap);
    BVal *vals = malloc(sizeof(BVal) * cap);
    if (!seg_load_col(s, c) || !seg_load_dict(s, c) ||
        ((c->type == T_KEYWORD || c->type == T_RAW) && !col_kw_all(s, c))) {
        *err = arkstore_strerr("%s: segment %s: column %s is damaged, arkstoretool verify lists it", b->index, s->name, c->name);
        free(codes);
        free(vals);
        return 0;
    }
    // room for the row with the most values, so none is cut off
    if (c->flags & CF_MULTI) {
        uint32_t most = 0;
        for (uint32_t r = 0; r < s->rows; r++)
            if (col_cnt(c, r) > most) most = col_cnt(c, r);
        if (most > cap) {
            cap = most;
            codes = realloc(codes, sizeof(uint32_t) * cap);
            vals = realloc(vals, sizeof(BVal) * cap);
        }
    }
    ColB *cb = buf_col(b, c->name);
    if (c->flags & CF_INDEXONLY) cb->indexOnly = 1;
    if (c->type == T_IP) cb->isIp = 1;
    for (uint32_t r = 0; r < s->rows; r++) {
        if (rowMap && rowMap[r] == UINT32_MAX) continue;
        int isArray, present;
        uint32_t n = col_row(c, r, codes, cap, &isArray, &present);
        if (!present) continue;
        for (uint32_t i = 0; i < n; i++) {
            uint32_t code = codes[i];
            if (code >= c->ndict) {
                *err = arkstore_strerr("%s: segment %s: column %s is damaged, arkstoretool verify lists it", b->index, s->name, c->name);
                free(codes);
                free(vals);
                return 0;
            }
            switch (c->type) {
            case T_KEYWORD:
            case T_RAW: {
                uint32_t len;
                const char *k = col_kw(s, c, code, &len);
                // an older segment's text column of a field typed ip, its values that aren't ips are left out
                if (c->type == T_KEYWORD && !colb_ip_ok(b, cb, k, len)) {
                    vals[i].kind = K_SKIP;
                    break;
                }
                vals[i].kind = c->type == T_RAW ? K_RAW : K_STR;
                vals[i].sid = colb_str(b, cb, k, len);
                break;
            }
            case T_IP: {
                char tmp[64];
                ip_format(c->dip + (size_t)code * 16, tmp, sizeof(tmp));
                vals[i].kind = K_STR;
                vals[i].sid = colb_str(b, cb, tmp, strlen(tmp));
                break;
            }
            case T_INT:
                vals[i].kind = K_INT;
                vals[i].i = c->di[code];
                break;
            case T_BOOL:
                vals[i].kind = K_BOOL;
                vals[i].i = c->di[code];
                break;
            case T_DBL:
                vals[i].kind = K_DBL;
                vals[i].d = c->dd[code];
                break;
            }
        }
        uint32_t kept = 0;
        for (uint32_t i = 0; i < n; i++)
            if (vals[i].kind != K_SKIP) vals[kept++] = vals[i];
        if (kept < n && !kept && !isArray) continue;
        colb_add(b, cb, base + (rowMap ? rowMap[r] : r), isArray ? CNT_ARRAY(kept) : CNT_SCALAR, vals, kept);
    }
    free(codes);
    free(vals);
    return 1;
}
/******************************************************************************/
// The segments of a run being merged, in time order. buf_write asks for their columns one at a time, so a merge holds
// one column of its sessions and not all of them
struct Merge {
    guint      nsegs;
    Seg      **segs;
    uint32_t **maps;   // each segment's merge_row_map
    uint32_t  *kepts;  // the rows of each that are kept
    int        bad;    // the segment a column couldn't be read from, -1 for none
};
Buf *merge_col(const Buf *b, const char *name, char **err)
{
    Merge *m = b->merge;
    Buf *one = buf_new(b->index);
    one->db = b->db;
    buf_col(one, name);
    for (guint k = 0; k < m->nsegs; k++) {
        Seg *s = m->segs[k];
        Col *c = seg_col(s, name);
        if (c) {
            int ok = buf_add_col(one, s, c, one->rows, m->maps[k], err);
            col_done(s, c);
            if (!ok) {
                m->bad = k;
                buf_free(one);
                return NULL;
            }
        }
        one->rows += m->kepts[k];
    }
    return one;
}
/******************************************************************************/
// Where each row of s goes among its kept rows, UINT32_MAX for one left out: an id b already has, from a
// newer segment of the run or earlier in this one, is a copy (a bulk sent twice, a load run twice). One copy is kept so
// the overlay's delete or tag reaches it; with two, a deleted session would come back. b's _id column's strings are the
// set. NULL with *err when the _id column can't be read
LOCAL uint32_t *merge_row_map(Buf *b, Seg *s, uint32_t *kept, char **err)
{
    uint32_t *map = malloc(sizeof(uint32_t) * (s->rows ? s->rows : 1));
    *kept = 0;
    Col *c = s->idCol >= 0 ? &s->cols[s->idCol] : NULL;
    if (c && (!seg_load_col(s, c) || !seg_load_dict(s, c) || !col_kw_all(s, c))) {
        *err = arkstore_strerr("%s: segment %s: column _id is damaged, arkstoretool verify lists it", b->index, s->name);
        free(map);
        return NULL;
    }
    ColB *idc = c ? buf_col(b, "_id") : NULL;
    uint32_t codes[4];
    for (uint32_t r = 0; r < s->rows; r++) {
        int isArray, present;
        if (c && col_row(c, r, codes, 4, &isArray, &present)) {
            uint32_t len;
            const char *k = col_kw(s, c, codes[0], &len);
            if (colb_has_str(idc, k, len)) {
                map[r] = UINT32_MAX;
                continue;
            }
            colb_str(b, idc, k, len);
        }
        map[r] = (*kept)++;
    }
    if (c) col_done(s, c);
    return map;
}
/******************************************************************************/
LOCAL int seg_rows_cmp(gconstpointer a, gconstpointer b)
{
    const Seg *x = *(Seg *const *)a, *y = *(Seg *const *)b;
    if (x->maxLast != y->maxLast) return x->maxLast < y->maxLast ? -1 : 1;
    return strcmp(x->name, y->name);
}
/******************************************************************************/
// A tiered merge leaves a run's biggest segment out until the others add up to 1/MERGE_TIER of its rows. Each session is
// then written about MERGE_TIER times for each time its segment grows several fold, not again every pass, and the
// segments left are each several times smaller than the last, so there are only a few
#define MERGE_TIER 4
// An index with nothing written for this long is merged whole, so a finished day is left with as few segments as it can
#define MERGE_IDLE_MS (60 * 60 * 1000)
LOCAL int64_t seg_name_ms(const Seg *s) { return (int64_t)strtoll(s->name + 1, NULL, 16); }

LOCAL int merge_index(ArkstoreDb *db, const char *name, uint64_t maxRows, int tiered, char **err)
{
    Index *ix = db_index(db, name, 0, err);
    if (!ix) return 0;
    // the files earlier merges left behind, once their grace is over, even when nothing is left to merge
    index_sweep(ix);
    Ov *ov = NULL;
    GPtrArray *segs = index_snapshot(db, ix, &ov, err);
    if (!segs) {
        index_unref(ix);
        return 0;
    }
    GPtrArray *small = g_ptr_array_new();
    // a damaged segment is left out and said, the rest of the index still merges; one an earlier pass found isn't
    // read again, a big one would be seconds of work every pass, and its error is given without a log line
    char *damaged = NULL;
    // a listed segment that won't open at all isn't merged either, the index isn't whole
    int missing = __atomic_load_n(&ix->missing, __ATOMIC_ACQUIRE);
    if (missing) damaged = arkstore_strerr("%s: %d of its segments won't open, arkstoretool verify lists them", name, missing);
    for (guint i = 0; i < segs->len; i++) {
        Seg *s = g_ptr_array_index(segs, i);
        if (s->rows >= maxRows) continue;
        pthread_mutex_lock(&db->unmergeableLock);
        const char *why = g_hash_table_lookup(db->unmergeable, s->path);
        if (why && !damaged) damaged = strdup(why);
        pthread_mutex_unlock(&db->unmergeableLock);
        if (!why) g_ptr_array_add(small, s);
    }
    g_ptr_array_sort(small, seg_rows_cmp);
    int64_t newest = 0;
    for (guint i = 0; i < small->len; i++) newest = MAX(newest, seg_name_ms(g_ptr_array_index(small, i)));
    if (now_ms() - newest > MERGE_IDLE_MS) tiered = 0;
    int ok = 1;
    guint i = 0;
    while (ok && i < small->len) {
        // A run of segments, in time order, up to maxRows rows
        guint j = i;
        uint64_t rows = 0;
        while (j < small->len && (j == i || rows + ((Seg *)g_ptr_array_index(small, j))->rows <= maxRows)) {
            rows += ((Seg *)g_ptr_array_index(small, j))->rows;
            j++;
        }
        // the segments before one left out are a run without it, and the ones after it the next run
        while (tiered && j - i >= 2) {
            guint big = i;
            rows = 0;
            for (guint k = i; k < j; k++) {
                const uint32_t n = ((Seg *)g_ptr_array_index(small, k))->rows;
                rows += n;
                if (n > ((Seg *)g_ptr_array_index(small, big))->rows) big = k;
            }
            const uint64_t most = ((Seg *)g_ptr_array_index(small, big))->rows;
            if ((rows - most) * MERGE_TIER >= most) break;
            j = big > i ? big : i + 1;
        }
        if (j - i < 2) {
            i = j;
            continue;
        }
        Buf *b = buf_new(name);
        b->db = db;
        GPtrArray *names = g_ptr_array_new();
        // The copy of an id kept is its latest write: which rows are kept is worked out newest write first (segment
        // name order), then the rows are laid out in time order. A merged segment is named for its newest input
        guint nrun = j - i;
        Merge m = {nrun, calloc(nrun, sizeof(Seg *)), calloc(nrun, sizeof(uint32_t *)), calloc(nrun, sizeof(uint32_t)), -1};
        guint *byName = malloc(sizeof(guint) * nrun);
        for (guint k = 0; k < nrun; k++) {
            guint x = k;
            const char *nm = ((Seg *)g_ptr_array_index(small, i + k))->name;
            for (; x > 0 && strcmp(((Seg *)g_ptr_array_index(small, i + byName[x - 1]))->name, nm) < 0; x--) byName[x] = byName[x - 1];
            byName[x] = k;
        }
        b->nameMs = 0;
        char *serr = NULL;
        Buf *ids = buf_new(name);
        for (guint t = 0; t < nrun && m.bad < 0; t++) {
            guint k = byName[t];
            Seg *s = g_ptr_array_index(small, i + k);
            // a private copy whose decoded columns are freed once copied, the shared one keeps only what searches load
            m.segs[k] = seg_open(ix->dir, s->name, NULL, &serr);
            m.maps[k] = m.segs[k] ? merge_row_map(ids, m.segs[k], &m.kepts[k], &serr) : NULL;
            if (!m.maps[k]) m.bad = k;
            b->nameMs = MAX(b->nameMs, seg_name_ms(s));
        }
        buf_free(ids);
        char *seg = NULL;
        uint32_t nrows;
        int64_t minLast, maxLast;
        uint64_t bytes;
        if (m.bad < 0) {
            for (guint k = 0; k < nrun; k++) {
                g_ptr_array_add(names, ((Seg *)g_ptr_array_index(small, i + k))->name);
                b->rows += m.kepts[k];
                for (int c = 0; c < m.segs[k]->ncols; c++) buf_col(b, m.segs[k]->cols[c].name);
            }
            b->merge = &m;
            seg = buf_write(db, b, ix->dir, &nrows, &minLast, &maxLast, &bytes, &serr);
        }
        for (guint k = 0; k < nrun; k++) {
            if (m.segs[k]) seg_unref(m.segs[k]);
            free(m.maps[k]);
        }
        free(m.segs);
        free(m.maps);
        free(m.kepts);
        free(byName);
        if (m.bad >= 0) {
            Seg *s = g_ptr_array_index(small, i + m.bad);
            fprintf(stderr, "arkstore: not merging %s: %s\n", s->name, serr);
            pthread_mutex_lock(&db->unmergeableLock);
            g_hash_table_replace(db->unmergeable, g_strdup(s->path), g_strdup(serr ? serr : "can't be read"));
            pthread_mutex_unlock(&db->unmergeableLock);
            if (!damaged) damaged = serr;
            else free(serr);
            // this run again without it
            g_ptr_array_remove_index(small, i + m.bad);
            g_ptr_array_free(names, TRUE);
            buf_free(b);
            continue;
        }
        if (!seg) *err = serr;
        if (seg) {
            // the merged segment must read back before it replaces the ones it came from
            Seg *check = seg_open(ix->dir, seg, NULL, err);
            if (!check || check->rows != nrows) {
                if (check) *err = arkstore_strerr("%s: merged segment %s reads back %u rows, not %u", name, seg, check->rows, nrows);
                char path[4096];
                snprintf(path, sizeof(path), "%s/%s", ix->dir, seg);
                unlink(path);
                free(seg);
                seg = NULL;
            }
            if (check) seg_unref(check);
        }
        if (!seg) ok = 0;
        else {
            pthread_mutex_lock(&ix->lock);
            ok = cat_replace_segments(ix, names, seg, nrows, minLast, maxLast, bytes, err);
            pthread_mutex_unlock(&ix->lock);
            if (!ok) {
                char path[4096];
                snprintf(path, sizeof(path), "%s/%s", ix->dir, seg);
                unlink(path);
            }
            free(seg);
        }
        g_ptr_array_free(names, TRUE);
        buf_free(b);
        i = j;
    }
    g_ptr_array_free(small, TRUE);
    snapshot_free(segs, ov);
    index_unref(ix);
    if (ok && damaged) {
        *err = damaged;
        return 0;
    }
    free(damaged);
    return ok;
}
/******************************************************************************/
LOCAL GPtrArray *list_index_names(ArkstoreDb *db)
{
    GPtrArray *names = g_ptr_array_new_with_free_func(free);
    DIR *d = opendir(db->dir);
    if (!d) return names;
    struct dirent *de;
    while ((de = readdir(d))) {
        if (de->d_name[0] == '.') continue;
        char path[4096];
        snprintf(path, sizeof(path), "%s/%s/catalog.sqlite", db->dir, de->d_name);
        if (access(path, F_OK) == 0)
            g_ptr_array_add(names, strdup(de->d_name));
    }
    closedir(d);
    return names;
}
/******************************************************************************/
int arkstore_merge(ArkstoreDb *db, const char *index, uint64_t maxRows, int tiered, char **err)
{
    if (db->readOnly) {
        *err = arkstore_strerr("read only");
        return 0;
    }
    if (index) return merge_index(db, index, maxRows, tiered, err);
    db_prune_gone(db);
    GPtrArray *names = list_index_names(db);
    int ok = 1;
    // one index failing doesn't stop the others merging; the first error is the one returned
    for (guint i = 0; i < names->len; i++) {
        char *e = NULL;
        if (!merge_index(db, g_ptr_array_index(names, i), maxRows, tiered, &e)) {
            if (ok) *err = e;
            else free(e);
            ok = 0;
        }
    }
    g_ptr_array_free(names, TRUE);
    return ok;
}

/******************************************************************************/
// Listing and deleting indices
/******************************************************************************/
// Lets go of indices deleted by another process, an arkstoretool expire, so their files and disk space are freed
LOCAL void db_prune_gone(ArkstoreDb *db)
{
    GPtrArray *gone = g_ptr_array_new();
    pthread_mutex_lock(&db->lock);
    GHashTableIter it;
    gpointer k, v;
    g_hash_table_iter_init(&it, db->indices);
    while (g_hash_table_iter_next(&it, &k, &v)) {
        Index *ix = v;
        char path[4096];
        struct stat cst;
        snprintf(path, sizeof(path), "%s/catalog.sqlite", ix->dir);
        if (stat(path, &cst) != 0 || cst.st_dev != ix->dev || cst.st_ino != ix->ino) {
            g_hash_table_iter_steal(&it);
            g_ptr_array_add(gone, ix);
        }
    }
    pthread_mutex_unlock(&db->lock);
    for (guint i = 0; i < gone->len; i++)
        index_unref(g_ptr_array_index(gone, i));
    g_ptr_array_free(gone, TRUE);
}
/******************************************************************************/
// An index that is there but can't be read, listed with why: left out it would look like one with no data
LOCAL void index_list_error(CBuf *b, int *first, const char *name, const char *err)
{
    fprintf(stderr, "arkstore: %s: %s\n", name, err);
    if (!*first) cb_putc(b, ',');
    *first = 0;
    cb_puts(b, "{\"index\":");
    cb_str(b, name, strlen(name));
    cb_puts(b, ",\"error\":");
    cb_str(b, err, strlen(err));
    cb_putc(b, '}');
}
char *arkstore_indices(ArkstoreDb *db, size_t *outLen)
{
    db_prune_gone(db);
    GPtrArray *names = list_index_names(db);
    CBuf b = {0};
    cb_puts(&b, "{\"indices\":[");
    int first = 1;
    for (guint i = 0; i < names->len; i++) {
        char *err = NULL;
        Index *ix = db_index(db, g_ptr_array_index(names, i), 0, &err);
        if (!ix) {
            // listed with why, an index that won't open (out of file descriptors, a read-only tree) isn't one with no data
            if (arkstore_index_exists(db, g_ptr_array_index(names, i)))
                index_list_error(&b, &first, g_ptr_array_index(names, i), err ? err : "won't open");
            free(err);
            continue;
        }
        sqlite3_stmt *st;
        // the catalog connection is shared, the lock keeps this out of another thread's transaction
        pthread_mutex_lock(&ix->lock);
        // docs leaves out the deleted ones like ES's docs.count, a delete is only kept for a doc that is there
        // arkstore_update stores every delete as exactly this, so a value that looks like one isn't counted, and no JSON1
        if (sqlite3_prepare_v2(ix->cat, "SELECT count(*), coalesce(sum(rows),0) - (SELECT count(DISTINCT id) FROM ov WHERE "
                               "ops = '[{\"op\":\"delete\"}]'), "
                               "coalesce(sum(bytes),0), coalesce(min(minLast),0), coalesce(max(maxLast),0), "
                               "(SELECT coalesce(max(seq),0) FROM ov), coalesce(sum(rows),0) FROM segs", -1, &st, NULL) == SQLITE_OK) {
            if (sqlite3_step(st) == SQLITE_ROW) {
                if (!first) cb_putc(&b, ',');
                first = 0;
                cb_puts(&b, "{\"index\":");
                cb_str(&b, ix->name, strlen(ix->name));
                // updates is the last overlay's seq, with the segments it says whether a cached search is still good;
                // rows counts the deleted docs too, what was written
                size_t memory = 0;
                for (guint si = 0; ix->segs && si < ix->segs->len; si++)
                    memory += __atomic_load_n(&((Seg *)g_ptr_array_index(ix->segs, si))->memBytes, __ATOMIC_RELAXED);
                cb_printf(&b, ",\"segments\":%lld,\"docs\":%lld,\"bytes\":%lld,\"minLastPacket\":%lld,\"maxLastPacket\":%lld,\"updates\":%lld,\"rows\":%lld,\"memory\":%zu}",
                          sqlite3_column_int64(st, 0), sqlite3_column_int64(st, 1), sqlite3_column_int64(st, 2),
                          sqlite3_column_int64(st, 3), sqlite3_column_int64(st, 4), sqlite3_column_int64(st, 5),
                          sqlite3_column_int64(st, 6), memory);
            } else {
                index_list_error(&b, &first, ix->name, sqlite3_errmsg(ix->cat));
            }
            sqlite3_finalize(st);
        } else {
            index_list_error(&b, &first, ix->name, sqlite3_errmsg(ix->cat));
        }
        pthread_mutex_unlock(&ix->lock);
        index_unref(ix);
    }
    cb_puts(&b, "]}");
    g_ptr_array_free(names, TRUE);
    if (outLen) *outLen = b.len;
    return b.p;
}
/******************************************************************************/
/******************************************************************************/
int arkstore_delete_index(ArkstoreDb *db, const char *index, char **err)
{
    if (db->readOnly) {
        *err = arkstore_strerr("read only");
        return 0;
    }
    if (!valid_index_name(index)) {
        *err = arkstore_strerr("bad index name '%s'", index ? index : "");
        return 0;
    }
    char dir[4096], gone[4096];
    snprintf(dir, sizeof(dir), "%s/%s", db->dir, index);
    snprintf(gone, sizeof(gone), "%s/.deleted-%s-%lld", db->dir, index, (long long)now_ms());
    if (rename(dir, gone) != 0) {
        *err = arkstore_strerr("rename %s: %s", dir, strerror(errno));
        return 0;
    }
    pthread_mutex_lock(&db->lock);
    Index *ix = g_hash_table_lookup(db->indices, index);
    if (ix) g_hash_table_remove(db->indices, index);
    pthread_mutex_unlock(&db->lock);
    index_unref(ix);
    rm_tree_at(AT_FDCWD, gone, 0);
    return 1;
}
