/******************************************************************************/
/* nets.c  -- Sets of networks from text like "$internal;192.0.2.0/24": ips, cidrs
 *            and ip shortcuts. Only system shortcuts, which only an admin sets, are
 *            used. Every 5 minutes, every second with --tests, the updateTime of the
 *            shortcuts in use is checked and only the ones that changed are read again.
 *            Sets swap in new trees, the rules reload when a shortcut they use changed.
 *
 * Copyright Andy Wick
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"
#include "patricia.h"
#include <arpa/inet.h>

extern ArkimeConfig_t        config;
extern __thread int          arkimePacketThread;

LOCAL gboolean checkShortcuts;
LOCAL int      checkSecs;

typedef struct {
    patricia_tree_t *tree4;
    patricia_tree_t *tree6;
} ArkimeNetsTrees_t;

struct arkime_nets {
    char              *spec;
    char              *resolved;     // The spec with the shortcuts replaced by what they hold
    ArkimeNetsTrees_t *trees;        // Swapped when a shortcut changes, never changed in place
    gboolean           shortcuts;
} ARKIME_CACHE_ALIGN;

// A system shortcut something uses, all NULL when there isn't one of the name
typedef struct {
    char *id;                        // The doc used, the lowest id if there are several
    char *updateTime;                // As the db has it, "" when not set
    char *ips;                       // ; separated, only from a full read
    gboolean notIp;                  // A string or number shortcut, only from a full read
    gboolean rules;                  // The rules use it, a change reloads them
} ArkimeNetsShortcut_t;

// A read of some names, rows is name -> ArkimeNetsShortcut_t
typedef struct {
    GHashTable *rows;
    char      **names;
    gboolean    full;
} ArkimeNetsRead_t;

LOCAL GHashTable *netsHash;          // spec -> ArkimeNets_t
LOCAL GHashTable *shortcutsHash;     // name -> ArkimeNetsShortcut_t, every name a set uses
LOCAL GHashTable *warnedHash;        // shortcuts already warned about
LOCAL gboolean    checking;          // A check or its read hasn't been answered yet
LOCAL gboolean    rulesChanged;      // A shortcut the rules use changed, reload them once unlocked
LOCAL guint       checkTimer;
LOCAL ARKIME_LOCK_DEFINE(nets);

// The same as internals.internalNetworks in the viewer
LOCAL const char *internalNetworks = "10.0.0.0/8;172.16.0.0/12;192.168.0.0/16;100.64.0.0/10;169.254.0.0/16;fc00::/7;fe80::/10";

/******************************************************************************/
LOCAL void arkime_nets_trees_free(ArkimeNetsTrees_t *trees)
{
    Destroy_Patricia(trees->tree4, NULL);
    Destroy_Patricia(trees->tree6, NULL);
    ARKIME_TYPE_FREE(ArkimeNetsTrees_t, trees);
}
/******************************************************************************/
LOCAL void arkime_nets_shortcut_clear(ArkimeNetsShortcut_t *sc)
{
    g_free(sc->id);
    g_free(sc->updateTime);
    g_free(sc->ips);
    sc->id = sc->updateTime = sc->ips = NULL;
    sc->notIp = FALSE;
}
/******************************************************************************/
LOCAL void arkime_nets_shortcut_free(ArkimeNetsShortcut_t *sc)
{
    arkime_nets_shortcut_clear(sc);
    ARKIME_TYPE_FREE(ArkimeNetsShortcut_t, sc);
}
/******************************************************************************/
// An ip or cidr make_and_lookup can take
LOCAL gboolean arkime_nets_valid(const char *str)
{
    char            ip[INET6_ADDRSTRLEN + 1];
    struct in6_addr addr;
    const char     *slash = strchr(str, '/');
    const int       v6 = strchr(str, ':') != NULL;

    if (slash) {
        if ((size_t)(slash - str) >= sizeof(ip))
            return FALSE;
        if (!slash[1] || strspn(slash + 1, "0123456789") != strlen(slash + 1) || atoi(slash + 1) > (v6 ? 128 : 32))
            return FALSE;
        memcpy(ip, str, slash - str);
        ip[slash - str] = 0;
    } else {
        g_strlcpy(ip, str, sizeof(ip));
    }
    return inet_pton(v6 ? AF_INET6 : AF_INET, ip, &addr) == 1;
}
/******************************************************************************/
// The ; separated valid ips of a shortcut doc's ip array, NULL when it has none
LOCAL char *arkime_nets_doc_ips(const char *name, const uint8_t *source, int source_len)
{
    uint32_t       ips_len;
    const uint8_t *ips = arkime_js0n_get(source, source_len, "ip", &ips_len);
    if (!ips || ips_len < 2 || ips[0] != '[')
        return NULL;

    // Every item is at least 2 bytes with its comma, plus the terminating pair
    const uint32_t olen = (ips_len / 2 + 2) * 2 * sizeof(uint32_t);
    uint32_t      *out = g_malloc0(olen);
    if (js0n(ips, ips_len, out, olen) != 0) {
        LOG("WARNING - Couldn't parse the ips of shortcut %s", name);
        g_free(out);
        return NULL;
    }

    GString *list = g_string_new(NULL);
    for (int i = 0; out[i]; i += 2) {
        char *ip = g_strndup((const char *)ips + out[i], out[i + 1]);
        g_strstrip(ip);
        // What the db holds isn't trusted to be an ip, leave out anything else
        if (arkime_nets_valid(ip)) {
            if (list->len)
                g_string_append_c(list, ';');
            g_string_append(list, ip);
        } else {
            LOG("WARNING - Shortcut $%s has '%s', which isn't an ip or a cidr, leaving it out", name, ip);
        }
        g_free(ip);
    }
    g_free(out);
    return g_string_free(list, FALSE);
}
/******************************************************************************/
// One system shortcut from the db, on whatever thread the db answers on
LOCAL void arkime_nets_shortcut_row(const uint8_t *id, int id_len, const uint8_t *source, int source_len, gpointer uw)
{
    const ArkimeNetsRead_t *read = uw;

    uint32_t        system_len;
    const uint8_t  *system = arkime_js0n_get(source, source_len, "system", &system_len);
    if (!system || system_len == 0 || system[0] != 't')
        return;

    char *name = arkime_js0n_get_str(source, source_len, "name");
    if (!name)
        return;

    // There should be one system shortcut of a name, if two raced keep the lowest id
    char                 *rank = g_strndup((const char *)id, id_len);
    ArkimeNetsShortcut_t *sc = g_hash_table_lookup(read->rows, name);
    if (sc && strcmp(sc->id, rank) <= 0) {
        g_free(rank);
        g_free(name);
        return;
    }
    if (!sc) {
        sc = ARKIME_TYPE_ALLOC0(ArkimeNetsShortcut_t);
        g_hash_table_insert(read->rows, g_strdup(name), sc);
    }
    arkime_nets_shortcut_clear(sc);

    uint32_t       time_len;
    const uint8_t *time = arkime_js0n_get(source, source_len, "updateTime", &time_len);
    sc->id = rank;
    sc->updateTime = time ? g_strndup((const char *)time, time_len) : g_strdup("");
    sc->ips = arkime_nets_doc_ips(name, source, source_len);
    // The viewer keeps a shortcut's values under its type, so a full read without ip is a string or number one
    sc->notIp = read->full && !arkime_js0n_get(source, source_len, "ip", &time_len);
    g_free(name);
}
/******************************************************************************/
LOCAL ArkimeNetsRead_t *arkime_nets_read_new(char **names, gboolean full)
{
    ArkimeNetsRead_t *read = ARKIME_TYPE_ALLOC0(ArkimeNetsRead_t);
    read->full = full;
    read->rows = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)arkime_nets_shortcut_free);
    read->names = names;
    return read;
}
/******************************************************************************/
LOCAL void arkime_nets_read_free(ArkimeNetsRead_t *read)
{
    g_hash_table_destroy(read->rows);
    g_strfreev(read->names);
    ARKIME_TYPE_FREE(ArkimeNetsRead_t, read);
}
/******************************************************************************/
// Caller holds the lock
LOCAL void arkime_nets_changed(const char *name, const ArkimeNetsShortcut_t *sc)
{
    LOG("Shortcut $%s changed to '%s'", name, sc->ips ? sc->ips : "");
    if (sc->rules)
        rulesChanged = TRUE;
}
/******************************************************************************/
// A full read answered, the names it asked for get what it found. Caller holds the lock.
LOCAL void arkime_nets_read_apply(ArkimeNetsRead_t *read, gboolean first)
{
    for (int i = 0; read->names[i]; i++) {
        ArkimeNetsShortcut_t *sc = g_hash_table_lookup(shortcutsHash, read->names[i]);
        ArkimeNetsShortcut_t *row = g_hash_table_lookup(read->rows, read->names[i]);
        if (!sc)
            continue;
        char *oldIps = sc->ips;
        const gboolean oldNotIp = sc->notIp;
        sc->ips = NULL;
        arkime_nets_shortcut_clear(sc);
        if (row) {
            sc->id = row->id;
            sc->updateTime = row->updateTime;
            sc->ips = row->ips ? row->ips : g_strdup("");
            sc->notIp = row->notIp;
            row->id = row->updateTime = row->ips = NULL;
        }
        if (!first && (g_strcmp0(oldIps, sc->ips) != 0 || oldNotIp != sc->notIp))
            arkime_nets_changed(read->names[i], sc);
        g_free(oldIps);
    }
}
/******************************************************************************/
// The spec with every shortcut replaced by its ips, bad literal ips exit. Caller holds the lock.
LOCAL char *arkime_nets_resolve(const char *spec)
{
    GString  *resolved = g_string_new(NULL);
    char    **strs = g_strsplit_set(spec, ";,", 0);

    for (int i = 0; strs[i]; i++) {
        const char *str = g_strstrip(strs[i]);
        if (!str[0])
            continue;

        if (str[0] == '$') {
            const ArkimeNetsShortcut_t *sc = g_hash_table_lookup(shortcutsHash, str + 1);
            const char *ips = sc ? sc->ips : NULL;
            if (sc && sc->notIp && !g_hash_table_contains(warnedHash, str)) {
                LOG("WARNING - Shortcut %s, used by '%s', isn't an ip shortcut, nothing matches it", str, spec);
                g_hash_table_add(warnedHash, g_strdup(str));
            }
            // Like the viewer, $internal is private address space until it is set to something
            if ((!ips || !ips[0]) && strcmp(str + 1, "internal") == 0)
                ips = internalNetworks;
            if (!ips && !g_hash_table_contains(warnedHash, str)) {
                LOG("WARNING - There is no system ip shortcut %s, used by '%s', nothing matches it until there is", str, spec);
                g_hash_table_add(warnedHash, g_strdup(str));
            }
            str = ips ? ips : "";
        } else if (!arkime_nets_valid(str)) {
            CONFIGEXIT("'%s' in '%s' isn't an ip, a cidr or a $shortcut", str, spec);
        }

        if (str[0]) {
            if (resolved->len)
                g_string_append_c(resolved, ';');
            g_string_append(resolved, str);
        }
    }
    g_strfreev(strs);
    return g_string_free(resolved, FALSE);
}
/******************************************************************************/
LOCAL ArkimeNetsTrees_t *arkime_nets_trees(const char *resolved)
{
    ArkimeNetsTrees_t *trees = ARKIME_TYPE_ALLOC0(ArkimeNetsTrees_t);
    trees->tree4 = New_Patricia(32);
    trees->tree6 = New_Patricia(128);

    char **strs = g_strsplit(resolved, ";", 0);
    for (int i = 0; strs[i]; i++) {
        if (strs[i][0])
            make_and_lookup(strchr(strs[i], ':') ? trees->tree6 : trees->tree4, strs[i]);
    }
    g_strfreev(strs);
    return trees;
}
/******************************************************************************/
// Remake the sets whose shortcuts changed. A packet thread may be using the old trees,
// so they are freed later. Caller holds the lock.
LOCAL void arkime_nets_remake()
{
    GHashTableIter  iter;
    gpointer        value;
    g_hash_table_iter_init(&iter, netsHash);
    while (g_hash_table_iter_next(&iter, NULL, &value)) {
        ArkimeNets_t *nets = value;
        if (!nets->shortcuts)
            continue;

        char *resolved = arkime_nets_resolve(nets->spec);
        if (strcmp(resolved, nets->resolved) == 0) {
            g_free(resolved);
            continue;
        }

        ArkimeNetsTrees_t *old = nets->trees;
        ARKIME_THREAD_ATOMIC_STORE(nets->trees, arkime_nets_trees(resolved));
        arkime_free_later(old, (GDestroyNotify)arkime_nets_trees_free);
        g_free(nets->resolved);
        nets->resolved = resolved;
    }
}
/******************************************************************************/
// The names something uses, caller holds the lock
LOCAL char **arkime_nets_names()
{
    char         **names = g_new0(char *, g_hash_table_size(shortcutsHash) + 1);
    int            n = 0;
    GHashTableIter iter;
    gpointer       key;
    g_hash_table_iter_init(&iter, shortcutsHash);
    while (g_hash_table_iter_next(&iter, &key, NULL)) {
        names[n++] = g_strdup(key);
    }
    return names;
}
/******************************************************************************/
// Main thread, not holding the lock since the reload reads shortcuts
LOCAL void arkime_nets_rules_reload()
{
    ARKIME_LOCK(nets);
    const gboolean reload = rulesChanged;
    rulesChanged = FALSE;
    ARKIME_UNLOCK(nets);
    if (reload)
        arkime_rules_reload();
}
/******************************************************************************/
// The changed shortcuts were read
LOCAL void arkime_nets_pull_done(gboolean ok, gpointer uw)
{
    ArkimeNetsRead_t *read = uw;

    ARKIME_LOCK(nets);
    if (ok && shortcutsHash) {
        arkime_nets_read_apply(read, FALSE);
        arkime_nets_remake();
    }
    checking = FALSE;
    ARKIME_UNLOCK(nets);
    arkime_nets_read_free(read);
    arkime_nets_rules_reload();
}
/******************************************************************************/
// The updateTimes of the shortcuts in use were read, read again the ones that changed
LOCAL void arkime_nets_check_done(gboolean ok, gpointer uw)
{
    ArkimeNetsRead_t *read = uw;

    ARKIME_LOCK(nets);
    if (!ok || !shortcutsHash) {
        checking = FALSE;
        ARKIME_UNLOCK(nets);
        arkime_nets_read_free(read);
        return;
    }

    GPtrArray     *pull = g_ptr_array_new();
    gboolean       deleted = FALSE;
    GHashTableIter iter;
    gpointer       key, value;
    g_hash_table_iter_init(&iter, shortcutsHash);
    while (g_hash_table_iter_next(&iter, &key, &value)) {
        ArkimeNetsShortcut_t       *sc = value;
        // Read since the check started, it isn't in this answer
        if (!g_strv_contains((const char * const *)read->names, key))
            continue;
        const ArkimeNetsShortcut_t *row = g_hash_table_lookup(read->rows, key);
        if (!row) {
            if (sc->id) {
                arkime_nets_shortcut_clear(sc);
                arkime_nets_changed(key, sc);
                deleted = TRUE;
            }
        } else if (!sc->id || strcmp(sc->id, row->id) != 0 || strcmp(sc->updateTime, row->updateTime) != 0) {
            g_ptr_array_add(pull, g_strdup(key));
        }
    }
    arkime_nets_read_free(read);

    if (deleted)
        arkime_nets_remake();

    if (pull->len == 0) {
        g_ptr_array_free(pull, TRUE);
        checking = FALSE;
        ARKIME_UNLOCK(nets);
        arkime_nets_rules_reload();
        return;
    }
    g_ptr_array_add(pull, NULL);
    ArkimeNetsRead_t *full = arkime_nets_read_new((char **)g_ptr_array_free(pull, FALSE), TRUE);
    ARKIME_UNLOCK(nets);
    arkime_nets_rules_reload();

    arkime_db_cluster_shortcuts_async(full->names, TRUE, arkime_nets_shortcut_row, arkime_nets_pull_done, full);
}
/******************************************************************************/
// Main thread timer
LOCAL gboolean arkime_nets_check(gpointer UNUSED(user_data))
{
    // Removed by returning, so exit mustn't remove it too
    if (config.quitting) {
        checkTimer = 0;
        return G_SOURCE_REMOVE;
    }

    // A slow db isn't asked again until it answers
    ARKIME_LOCK(nets);
    if (checking) {
        ARKIME_UNLOCK(nets);
        return G_SOURCE_CONTINUE;
    }
    checking = TRUE;
    ArkimeNetsRead_t *read = arkime_nets_read_new(arkime_nets_names(), FALSE);
    ARKIME_UNLOCK(nets);

    arkime_db_cluster_shortcuts_async(read->names, FALSE, arkime_nets_shortcut_row, arkime_nets_check_done, read);
    return G_SOURCE_CONTINUE;
}
/******************************************************************************/
// Caller holds the lock
LOCAL void arkime_nets_hashes()
{
    if (netsHash)
        return;
    netsHash = g_hash_table_new(g_str_hash, g_str_equal);
    shortcutsHash = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, (GDestroyNotify)arkime_nets_shortcut_free);
    warnedHash = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
}
/******************************************************************************/
// Read the shortcuts in spec nothing used before now, so they are right from the first packet.
// Caller holds the lock.
LOCAL void arkime_nets_read_first(const char *spec)
{
    GPtrArray *names = g_ptr_array_new();
    char     **strs = g_strsplit_set(spec, ";,", 0);
    for (int i = 0; strs[i]; i++) {
        const char *str = g_strstrip(strs[i]);
        if (str[0] != '$')
            continue;
        if (!str[1])
            CONFIGEXIT("'$' in '%s' needs a shortcut name", spec);
        if (g_hash_table_contains(shortcutsHash, str + 1))
            continue;
        g_hash_table_insert(shortcutsHash, g_strdup(str + 1), ARKIME_TYPE_ALLOC0(ArkimeNetsShortcut_t));
        g_ptr_array_add(names, g_strdup(str + 1));
    }
    g_strfreev(strs);
    g_ptr_array_add(names, NULL);

    ArkimeNetsRead_t *read = arkime_nets_read_new((char **)g_ptr_array_free(names, FALSE), TRUE);
    if (read->names[0]) {
        if (arkime_db_cluster_shortcuts(read->names, TRUE, arkime_nets_shortcut_row, read))
            arkime_nets_read_apply(read, TRUE);
        else
            LOG("WARNING - Couldn't read the ip shortcuts used by '%s', trying again in %d seconds", spec, checkSecs);
    }
    arkime_nets_read_free(read);

    // A dry run only has shortcuts to check with dryrunShortcuts
    if (!checkTimer && checkShortcuts)
        checkTimer = g_timeout_add_seconds(checkSecs, arkime_nets_check, NULL);
}
/******************************************************************************/
// The ; separated ips and cidrs a system ip shortcut holds now, "" when none, for the rules.
// A change to it reloads the rules, which call this again.
char *arkime_nets_rules_use(const char *name)
{
    // The whole name, a cut short one would look up a different shortcut than the one marked below
    char *spec = g_strconcat("$", name, NULL);

    ARKIME_LOCK(nets);
    arkime_nets_hashes();
    arkime_nets_read_first(spec);
    ArkimeNetsShortcut_t *sc = g_hash_table_lookup(shortcutsHash, name);
    if (sc)
        sc->rules = TRUE;
    char *ips = arkime_nets_resolve(spec);
    ARKIME_UNLOCK(nets);
    g_free(spec);
    return ips;
}
/******************************************************************************/
// Before the rules load, they mark the shortcuts they still use
void arkime_nets_rules_unuse()
{
    ARKIME_LOCK(nets);
    if (shortcutsHash) {
        GHashTableIter iter;
        gpointer       value;
        g_hash_table_iter_init(&iter, shortcutsHash);
        while (g_hash_table_iter_next(&iter, NULL, &value))
            ((ArkimeNetsShortcut_t *)value)->rules = FALSE;
    }
    ARKIME_UNLOCK(nets);
}
/******************************************************************************/
// The set for text like "$internal;192.0.2.0/24", made once when capture starts and kept.
// Never NULL, a set can be empty.
ArkimeNets_t *arkime_nets_get(const char *spec)
{
    if (arkimePacketThread >= 0)
        LOG_RATE(60, "ERROR - Networks '%s' looked up on a packet thread, call arkime_nets_get once at start up", spec);

    ARKIME_LOCK(nets);
    arkime_nets_hashes();

    ArkimeNets_t *nets = g_hash_table_lookup(netsHash, spec);
    if (nets) {
        ARKIME_UNLOCK(nets);
        return nets;
    }

    // Packet threads read trees while a check swaps it, keep it off lines other threads write
    nets = ARKIME_TYPE_ALLOC0_ALIGNED(ArkimeNets_t);
    nets->spec = g_strdup(spec);
    nets->shortcuts = strchr(spec, '$') != NULL;
    if (nets->shortcuts)
        arkime_nets_read_first(spec);

    nets->resolved = arkime_nets_resolve(spec);
    nets->trees = arkime_nets_trees(nets->resolved);
    g_hash_table_insert(netsHash, nets->spec, nets);
    ARKIME_UNLOCK(nets);
    return nets;
}
/******************************************************************************/
// The set a setting holds, or defaultSpec when it isn't set.  NULL when neither.
ArkimeNets_t *arkime_config_nets(const char *key, const char *defaultSpec)
{
    char *spec = arkime_config_str(NULL, key, defaultSpec);
    if (!spec)
        return NULL;

    ArkimeNets_t *nets = arkime_nets_get(spec);
    g_free(spec);
    return nets;
}
/******************************************************************************/
gboolean arkime_nets_has(const ArkimeNets_t *nets, const struct in6_addr *addr)
{
    if (!nets)
        return FALSE;

    const ArkimeNetsTrees_t *trees = ARKIME_THREAD_ATOMIC_LOAD(nets->trees);
    if (IN6_IS_ADDR_V4MAPPED(addr))
        return patricia_search_best3(trees->tree4, ((u_char *)addr->s6_addr) + 12, 32) != NULL;
    return patricia_search_best3(trees->tree6, (u_char *)addr->s6_addr, 128) != NULL;
}
/******************************************************************************/
// The same for an ip as text, FALSE when it isn't an ip
gboolean arkime_nets_has_str(const ArkimeNets_t *nets, const char *ip)
{
    struct in6_addr addr;

    if (!nets || !ip)
        return FALSE;

    if (strchr(ip, ':')) {
        if (inet_pton(AF_INET6, ip, &addr) != 1)
            return FALSE;
    } else {
        struct in_addr addr4;
        if (inet_pton(AF_INET, ip, &addr4) != 1)
            return FALSE;
        memset(&addr, 0, sizeof(addr));
        addr.s6_addr[10] = addr.s6_addr[11] = 0xff;
        memcpy(addr.s6_addr + 12, &addr4, 4);
    }
    return arkime_nets_has(nets, &addr);
}
/******************************************************************************/
void arkime_nets_init()
{
    // A dry run only has shortcuts to check with dryrunShortcuts
    checkSecs = config.testsDb ? 1 : 300;
    checkShortcuts = !config.pcapReadOffline && (!config.dryRun || arkime_config_boolean(NULL, "dryrunShortcuts", FALSE));
}
/******************************************************************************/
void arkime_nets_exit()
{
    ARKIME_LOCK(nets);
    if (!netsHash) {
        ARKIME_UNLOCK(nets);
        return;
    }

    GHashTableIter  iter;
    gpointer        value;
    g_hash_table_iter_init(&iter, netsHash);
    while (g_hash_table_iter_next(&iter, NULL, &value)) {
        ArkimeNets_t *nets = value;
        arkime_nets_trees_free(nets->trees);
        g_free(nets->spec);
        g_free(nets->resolved);
        ARKIME_TYPE_FREE(ArkimeNets_t, nets);
    }
    if (checkTimer) {
        g_source_remove(checkTimer);
        checkTimer = 0;
    }
    g_hash_table_destroy(netsHash);
    g_hash_table_destroy(shortcutsHash);
    g_hash_table_destroy(warnedHash);
    netsHash = shortcutsHash = warnedHash = NULL;
    ARKIME_UNLOCK(nets);
}
