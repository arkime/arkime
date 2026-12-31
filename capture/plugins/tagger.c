/* tagger.c  -- Simple plugin that tags sessions by using ip, hosts, md5s
 *              lists fetched from the ES database, or the cluster db's
 *              tagger table with no ES.  taggerUpload.pl or taggerUpload.js
 *              is used to upload files to the database.  tagger checks
 *              once a minute to see if the files in the database have
 *              changed.
 *
 * Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */


#include <sys/socket.h>
#include <arpa/inet.h>
#include "patricia.h"
#include "arkime.h"


/******************************************************************************/

extern ArkimeConfig_t        config;

LOCAL  void                 *esServer;

LOCAL  int                   httpHostField;
LOCAL  int                   httpXffField;
LOCAL  int                   httpMd5Field;
LOCAL  int                   httpPathField;
LOCAL  int                   emailMd5Field;
LOCAL  int                   emailSrcField;
LOCAL  int                   emailDstField;
LOCAL  int                   dnsHostField;
LOCAL  int                   dnsMailServerField;
LOCAL  int                   srcIpField;
LOCAL  int                   dstIpField;

/******************************************************************************/

typedef struct tagger_string {
    struct tagger_string *s_next, *s_prev;
    char                 *str;   // the TaggerData_t it came from has the memory
    GPtrArray            *infos;
    uint32_t              s_hash;
    uint16_t              s_bucket;
} TaggerString_t;

typedef struct {
    struct tagger_string *s_next, *s_prev;
    int                   s_count;
} TaggerStringHead_t;

/******************************************************************************/

typedef struct tagger_ip {
    GPtrArray            *infos;
} TaggerIP_t;

/******************************************************************************/

typedef struct tagger_file {
    struct tagger_file   *s_next, *s_prev;
    char                 *str;
    char                 *md5;
    struct tagger_data   *data;    // what is in the tables, NULL if nothing
    uint32_t              s_hash;
    uint16_t              s_bucket;
    uint8_t               loading; // waiting for its data, only main thread
} TaggerFile_t;

typedef struct {
    struct tagger_file   *s_next, *s_prev;
    int                   s_count;
} TaggerFileHead_t;

/******************************************************************************/

typedef struct tagger_info {
    ArkimeFieldOps_t          ops;
    char                     *key;
    const struct tagger_data *data;
} TaggerInfo_t;

/******************************************************************************/
typedef HASH_VAR(s_, TaggerStringHash_t, TaggerStringHead_t, 37277);

typedef enum {
    TAGGER_HOST,
    TAGGER_MD5,
    TAGGER_EMAIL,
    TAGGER_URI,
    TAGGER_IP,
    TAGGER_TYPES
} TaggerType_t;

/******************************************************************************/
/*
 * The contents of a file. Never changed once it is in a table.
 */
typedef struct tagger_data {
    TaggerType_t   type;
    char         **tags;
    char         **elements;   // what the key and ops values of the infos point into
    TaggerInfo_t  *infos;
    int            infosCnt;
} TaggerData_t;

/******************************************************************************/
/*
 * Everything of one type from all the files. Packet threads use the tables without
 * a lock, so a table is never changed. When a file changes the main thread makes a
 * new table, swaps it in, and frees the old one later.
 */
typedef struct {
    TaggerStringHash_t *strings;  // all but TAGGER_IP
    patricia_tree_t    *ips;      // only TAGGER_IP
    GPtrArray          *oldData;  // TaggerData_t only this table uses, set when it is replaced
} TaggerTable_t;

LOCAL TaggerTable_t *tables[TAGGER_TYPES];

// These are only used by the main thread
LOCAL HASH_VAR(s_, allFiles, TaggerFileHead_t, 101);
LOCAL gboolean       changed[TAGGER_TYPES];  // needs a new table
LOCAL GPtrArray     *oldData[TAGGER_TYPES];  // for the current table's oldData
LOCAL int            loadingCnt;             // files waiting for their data

/******************************************************************************/
// claimed is a value the traffic names, like an X-Forwarded-For ip, which
// only gets the tags and fields, not the special ops
LOCAL void tagger_process_match_claimed(ArkimeSession_t *session, GPtrArray *infos, int matchPos, gboolean claimed)
{
    uint32_t f, t;
    for (f = 0; f < infos->len; f++) {
        TaggerInfo_t *info = g_ptr_array_index(infos, f);
        char **tags = info->data->tags;
        if (tags) {
            for (t = 0; tags[t]; t++) {
                arkime_session_add_tag(session, tags[t]);
            }
        }
        if (claimed)
            arkime_field_ops_run_match_claimed(session, &info->ops, matchPos);
        else
            arkime_field_ops_run_match(session, &info->ops, matchPos);
    }
}
/******************************************************************************/
LOCAL void tagger_process_match(ArkimeSession_t *session, GPtrArray *infos, int matchPos)
{
    tagger_process_match_claimed(session, infos, matchPos, FALSE);
}
/******************************************************************************/
/*
 * Insert an ip[/mask] entry into the tree.  IPv4 entries are stored v4-mapped
 * (::ffff:a.b.c.d, a /n mask becomes /(96+n)) so both families live in the
 * one 128 bit tree without cross-family bit collisions - patricia compares
 * raw bits and ignores prefix->family, and session addresses are already
 * v4-mapped in6_addrs.
 */
LOCAL int tagger_map_v4(const char *ip, char *mapped, size_t size)
{
    if (strchr(ip, ':')) {
        g_strlcpy(mapped, ip, size);
        return 1;
    }
    const char *slash = strchr(ip, '/');
    if (slash) {
        int bits = atoi(slash + 1);
        if (bits < 0 || bits > 32 || slash - ip >= 40)
            return 0;
        snprintf(mapped, size, "::ffff:%.*s/%d", (int)(slash - ip), ip, 96 + bits);
    } else {
        snprintf(mapped, size, "::ffff:%s", ip);
    }
    return 1;
}
/******************************************************************************/
LOCAL patricia_node_t *tagger_make_and_lookup(patricia_tree_t *tree, const char *ip)
{
    char mapped[80];

    if (!tagger_map_v4(ip, mapped, sizeof(mapped)))
        return NULL;
    return make_and_lookup(tree, mapped);
}
/******************************************************************************/
/*
 * Called by arkime when a session is about to be saved
 */
LOCAL void tagger_plugin_save(ArkimeSession_t *session, int UNUSED(final))
{
    TaggerString_t *tstring;

    // Once each, so everything below uses the same tables
    const TaggerStringHash_t *hosts  = ARKIME_THREAD_ATOMIC_LOAD(tables[TAGGER_HOST])->strings;
    const TaggerStringHash_t *md5s   = ARKIME_THREAD_ATOMIC_LOAD(tables[TAGGER_MD5])->strings;
    const TaggerStringHash_t *emails = ARKIME_THREAD_ATOMIC_LOAD(tables[TAGGER_EMAIL])->strings;
    const TaggerStringHash_t *uris   = ARKIME_THREAD_ATOMIC_LOAD(tables[TAGGER_URI])->strings;
    patricia_tree_t          *ips    = ARKIME_THREAD_ATOMIC_LOAD(tables[TAGGER_IP])->ips;

    patricia_node_t *nodes[PATRICIA_MAXBITS + 1];
    int cnt;
    prefix_t prefix;

    int i;

    // Session/XFF addresses are v4-mapped in6_addrs, matching how v4 entries
    // are stored, so everything is searched as a single 128 bit family.
    prefix.family = AF_INET6;
    prefix.bitlen = 128;

    memcpy(&prefix.add.sin6.s6_addr, &session->addr1, 16);
    cnt = patricia_search_all(ips, &prefix, 1, nodes);
    for (i = 0; i < cnt; i++) {
        tagger_process_match(session, ((TaggerIP_t *)(nodes[i]->data))->infos, srcIpField);
    }

    memcpy(&prefix.add.sin6.s6_addr, &session->addr2, 16);
    cnt = patricia_search_all(ips, &prefix, 1, nodes);
    for (i = 0; i < cnt; i++) {
        tagger_process_match(session, ((TaggerIP_t *)(nodes[i]->data))->infos, dstIpField);
    }

    if (httpXffField != -1 && session->fields[httpXffField]) {
        GHashTable            *ghash;
        GHashTableIter         iter;
        gpointer               ikey;

        ghash = session->fields[httpXffField]->ghash;
        g_hash_table_iter_init(&iter, ghash);
        while (g_hash_table_iter_next(&iter, &ikey, NULL)) {
            memcpy(&prefix.add.sin6.s6_addr, ikey, 16);
            cnt = patricia_search_all(ips, &prefix, 1, nodes);
            for (i = 0; i < cnt; i++) {
                tagger_process_match_claimed(session, ((TaggerIP_t *)(nodes[i]->data))->infos, httpXffField, TRUE);
            }
        }
    }

    ArkimeString_t *hstring;
    if (httpHostField != -1 && session->fields[httpHostField]) {
        const ArkimeStringHashStd_t *shash = session->fields[httpHostField]->shash;
        HASH_FORALL2(s_, *shash, hstring) {
            HASH_FIND_HASH(s_, *hosts, hstring->s_hash, hstring->str, tstring);
            if (tstring)
                tagger_process_match(session, tstring->infos, httpHostField);
            char *dot = strchr(hstring->str, '.');
            if (dot && *(dot + 1)) {
                HASH_FIND(s_, *hosts, dot + 1, tstring);
                if (tstring)
                    tagger_process_match(session, tstring->infos, httpHostField);
            }
        }
    }

    if (dnsHostField != -1) {
        GHashTable            *ghash;
        GHashTableIter         iter;
        gpointer               ikey;

        ghash = config.fields[dnsHostField]->getCb(session, dnsHostField);

        if (ghash) {
            g_hash_table_iter_init(&iter, ghash);
            while (g_hash_table_iter_next(&iter, &ikey, NULL)) {
                HASH_FIND(s_, *hosts, ikey, tstring);
                if (tstring)
                    tagger_process_match(session, tstring->infos, dnsHostField);
                char *dot = strchr(ikey, '.');
                if (dot && *(dot + 1)) {
                    HASH_FIND(s_, *hosts, dot + 1, tstring);
                    if (tstring)
                        tagger_process_match(session, tstring->infos, dnsHostField);
                }
            }
        }
    }

    if (dnsMailServerField != -1) {
        GHashTable            *ghash;
        GHashTableIter         iter;
        gpointer               ikey;

        ghash = config.fields[dnsMailServerField]->getCb(session, dnsMailServerField);

        if (ghash) {
            g_hash_table_iter_init(&iter, ghash);
            while (g_hash_table_iter_next(&iter, &ikey, NULL)) {
                HASH_FIND(s_, *hosts, ikey, tstring);
                if (tstring) {
                    tagger_process_match(session, tstring->infos, dnsMailServerField);
                }
                char *dot = strchr(ikey, '.');
                if (dot && *(dot + 1)) {
                    HASH_FIND(s_, *hosts, dot + 1, tstring);
                    if (tstring) {
                        tagger_process_match(session, tstring->infos, dnsMailServerField);
                    }
                }
            }
        }
    }

    if (httpMd5Field != -1 && session->fields[httpMd5Field]) {
        const ArkimeStringHashStd_t *shash = session->fields[httpMd5Field]->shash;
        HASH_FORALL2(s_, *shash, hstring) {
            HASH_FIND_HASH(s_, *md5s, hstring->s_hash, hstring->str, tstring);
            if (tstring)
                tagger_process_match(session, tstring->infos, httpMd5Field);
        }
    }

    if (httpPathField != -1 && session->fields[httpPathField]) {
        const ArkimeStringHashStd_t *shash = session->fields[httpPathField]->shash;
        HASH_FORALL2(s_, *shash, hstring) {
            HASH_FIND_HASH(s_, *uris, hstring->s_hash, hstring->str, tstring);
            if (tstring) {
                tagger_process_match(session, tstring->infos, httpPathField);
            }
        }
    }

    if (emailMd5Field != -1 && session->fields[emailMd5Field]) {
        const ArkimeStringHashStd_t *shash = session->fields[emailMd5Field]->shash;
        HASH_FORALL2(s_, *shash, hstring) {
            HASH_FIND_HASH(s_, *md5s, hstring->s_hash, hstring->str, tstring);
            if (tstring)
                tagger_process_match(session, tstring->infos, emailMd5Field);
        }
    }

    if (emailSrcField != -1 && session->fields[emailSrcField]) {
        const ArkimeStringHashStd_t *shash = session->fields[emailSrcField]->shash;
        HASH_FORALL2(s_, *shash, hstring) {
            HASH_FIND_HASH(s_, *emails, hstring->s_hash, hstring->str, tstring);
            if (tstring)
                tagger_process_match(session, tstring->infos, emailSrcField);
        }
    }

    if (emailDstField != -1 && session->fields[emailDstField]) {
        const ArkimeStringHashStd_t *shash = session->fields[emailDstField]->shash;
        HASH_FORALL2(s_, *shash, hstring) {
            HASH_FIND_HASH(s_, *emails, hstring->s_hash, hstring->str, tstring);
            if (tstring)
                tagger_process_match(session, tstring->infos, emailDstField);
        }
    }
}

/******************************************************************************/
LOCAL void tagger_free_ip(TaggerIP_t *tip)
{
    g_ptr_array_free(tip->infos, TRUE);
    ARKIME_TYPE_FREE(TaggerIP_t, tip);
}
/******************************************************************************/
LOCAL void tagger_data_free(gpointer uw)
{
    TaggerData_t *data = uw;

    for (int i = 0; i < data->infosCnt; i++)
        arkime_field_ops_free(&data->infos[i].ops);
    g_free(data->infos);
    g_strfreev(data->tags);
    g_strfreev(data->elements);
    ARKIME_TYPE_FREE(TaggerData_t, data);
}
/******************************************************************************/
LOCAL void tagger_table_free(gpointer uw)
{
    TaggerTable_t *table = uw;

    if (table->strings) {
        TaggerString_t *tstring;
        HASH_FORALL_POP_HEAD2(s_, *table->strings, tstring) {
            g_ptr_array_free(tstring->infos, TRUE);
            ARKIME_TYPE_FREE(TaggerString_t, tstring);
        }
        ARKIME_TYPE_FREE(TaggerStringHash_t, table->strings);
    }
    if (table->ips)
        Destroy_Patricia(table->ips, (patricia_fn_data_t)tagger_free_ip);
    if (table->oldData)
        g_ptr_array_free(table->oldData, TRUE);
    ARKIME_TYPE_FREE(TaggerTable_t, table);
}
/******************************************************************************/
/*
 * Make a table with what all the files of this type have now
 */
LOCAL TaggerTable_t *tagger_table_create(TaggerType_t type)
{
    TaggerTable_t *table = ARKIME_TYPE_ALLOC0(TaggerTable_t);

    if (type == TAGGER_IP) {
        table->ips = New_Patricia(128);
    } else {
        table->strings = ARKIME_TYPE_ALLOC(TaggerStringHash_t);
        HASH_INIT(s_, *table->strings, arkime_string_hash, arkime_string_cmp);
    }

    TaggerFile_t *file;
    HASH_FORALL2(s_, allFiles, file) {
        if (!file->data || file->data->type != type)
            continue;

        for (int i = 0; i < file->data->infosCnt; i++) {
            TaggerInfo_t *info = &file->data->infos[i];

            if (type == TAGGER_IP) {
                patricia_node_t *node = tagger_make_and_lookup(table->ips, info->key);
                if (!node->data) {
                    TaggerIP_t *tip = ARKIME_TYPE_ALLOC(TaggerIP_t);
                    tip->infos = g_ptr_array_new();
                    node->data = tip;
                }
                g_ptr_array_add(((TaggerIP_t *)node->data)->infos, info);
                continue;
            }

            TaggerString_t *tstring;
            uint32_t hhash = arkime_string_hash(info->key);
            HASH_FIND_HASH(s_, *table->strings, hhash, info->key, tstring);
            if (!tstring) {
                tstring = ARKIME_TYPE_ALLOC(TaggerString_t);
                tstring->str = info->key;
                tstring->infos = g_ptr_array_new();
                HASH_ADD_HASH(s_, *table->strings, hhash, tstring->str, tstring);
            }
            g_ptr_array_add(tstring->infos, info);
        }
    }
    return table;
}
/******************************************************************************/
/*
 * Swap in new tables for the types that changed, once all the files that are
 * loading have their data so many changed files don't each make a new table
 */
LOCAL void tagger_update_tables()
{
    if (loadingCnt > 0)
        return;

    for (int type = 0; type < TAGGER_TYPES; type++) {
        if (!changed[type])
            continue;
        changed[type] = FALSE;

        TaggerTable_t *old = tables[type];
        ARKIME_THREAD_ATOMIC_STORE(tables[type], tagger_table_create(type));

        // Packet threads can still be using the old table and the data it points to
        old->oldData = oldData[type];
        oldData[type] = NULL;
        arkime_free_later(old, tagger_table_free);
    }
}
/******************************************************************************/
/*
 * Change what a file has, the current table still uses the old data
 */
LOCAL void tagger_file_set_data(TaggerFile_t *file, TaggerData_t *data)
{
    if (file->data) {
        const TaggerType_t type = file->data->type;
        if (!oldData[type])
            oldData[type] = g_ptr_array_new_with_free_func(tagger_data_free);
        g_ptr_array_add(oldData[type], file->data);
        changed[type] = TRUE;
    }
    if (data)
        changed[data->type] = TRUE;
    file->data = data;
}
/******************************************************************************/
/*
 * Free a file, its data has to be out of the tables or handed to them already
 */
LOCAL void tagger_file_free(TaggerFile_t *file)
{
    g_free(file->str);
    g_free(file->md5);
    ARKIME_TYPE_FREE(TaggerFile_t, file);
}
/******************************************************************************/
/*
 * Called by arkime when arkime is quitting
 */
LOCAL void tagger_plugin_exit()
{
    for (int type = 0; type < TAGGER_TYPES; type++) {
        tagger_table_free(tables[type]);
        if (oldData[type])
            g_ptr_array_free(oldData[type], TRUE);
    }

    TaggerFile_t *file;
    HASH_FORALL_POP_HEAD2(s_, allFiles, file) {
        if (file->data)
            tagger_data_free(file->data);
        tagger_file_free(file);
    }
}
/******************************************************************************/
LOCAL gboolean tagger_type(const char *str, TaggerType_t *type)
{
    switch (str[0]) {
    case 'h':
        *type = TAGGER_HOST;
        return TRUE;
    case 'm':
        *type = TAGGER_MD5;
        return TRUE;
    case 'e':
        *type = TAGGER_EMAIL;
        return TRUE;
    case 'u':
        *type = TAGGER_URI;
        return TRUE;
    case 'i':
        *type = TAGGER_IP;
        return TRUE;
    default:
        return FALSE;
    }
}
/******************************************************************************/
LOCAL gboolean tagger_valid_ip(const char *ip)
{
    char     mapped[80];
    prefix_t prefix;

    return tagger_map_v4(ip, mapped, sizeof(mapped)) && ascii2prefix2(0, mapped, &prefix);
}
/******************************************************************************/
/*
 * Parse a file's document. Can free file. The caller calls tagger_update_tables after.
 */
LOCAL void tagger_load_doc(TaggerFile_t *file, uint8_t *data, int data_len)
{
    uint32_t out[4 * 100];

    g_free(file->md5);
    file->md5 = NULL;
    tagger_file_set_data(file, NULL);

    memset(out, 0, sizeof(out));
    if (!data_len || !data) {
        HASH_REMOVE(s_, allFiles, file);
        tagger_file_free(file);
        return;
    }

    int rc;
    if ((rc = js0n(data, data_len, out, sizeof(out))) != 0) {
        LOG("ERROR: Parse error %d in >%.*s<\n", rc, data_len, data);
        HASH_REMOVE(s_, allFiles, file);
        tagger_file_free(file);
        return;
    }

    unsigned int fieldShortHand[20];
    memset(fieldShortHand, 0xff, sizeof(fieldShortHand));

    char  *typeStr = NULL;
    char **tags = NULL;
    char **elements = NULL;

    int i;
    for (i = 0; out[i] && out[i + 2]; i += 4) {
        if (out[i + 1] == 3 && memcmp("md5", data + out[i], sizeof("md5") - 1) == 0) {
            g_free(file->md5);
            file->md5 = g_strndup((char *)data + out[i + 2], out[i + 3]);
        } else if (out[i + 1] == 4 && memcmp("tags", data + out[i], sizeof("tags") - 1) == 0) {
            data[out[i + 2] + out[i + 3]] = 0;
            g_strfreev(tags);
            tags = g_strsplit((char *)data + out[i + 2], ",", 0);
        } else if (out[i + 1] == sizeof("type") - 1 && memcmp("type", data + out[i], sizeof("type") - 1) == 0) {
            g_free(typeStr);
            typeStr = g_strndup((char *)data + out[i + 2], out[i + 3]);
        } else if (out[i + 1] == sizeof("data") - 1 && memcmp("data", data + out[i], sizeof("data") - 1) == 0) {
            data[out[i + 2] + out[i + 3]] = 0;
            g_strfreev(elements);
            elements = g_strsplit((char *)data + out[i + 2], ",", 0);
        } else if (out[i + 1] == sizeof("fields") - 1 && memcmp("fields", data + out[i], sizeof("fields") - 1) == 0) {
            data[out[i + 2] + out[i + 3]] = 0;
            char **fields = g_strsplit((char *)data + out[i + 2], ",", 0);
            for (int f = 0; f < 100 && fields[f]; f++) {
                int shortcut = -1;
                int pos = arkime_field_define_text(fields[f], &shortcut);
                if (shortcut >= 0 && shortcut < 20)
                    fieldShortHand[shortcut] = pos;
            }
            g_strfreev(fields);
        }
    }

    if (!typeStr || !elements) {
        LOG("WARNING - Tagger file %s missing required 'type' or 'data' field", file->str);
        HASH_REMOVE(s_, allFiles, file);
        tagger_file_free(file);
        g_free(typeStr);
        g_strfreev(tags);
        g_strfreev(elements);
        return;
    }

    TaggerType_t type;
    if (!tagger_type(typeStr, &type)) {
        // Keep the file with its md5, so it isn't loaded again until it changes
        LOG("ERROR - Unknown tagger type %s for %s", typeStr, file->str);
        g_free(typeStr);
        g_strfreev(tags);
        g_strfreev(elements);
        return;
    }
    g_free(typeStr);

    TaggerData_t *tdata = ARKIME_TYPE_ALLOC0(TaggerData_t);
    tdata->type     = type;
    tdata->tags     = tags;
    tdata->elements = elements;
    tdata->infos    = g_new0(TaggerInfo_t, g_strv_length(elements));

    for (i = 0; elements[i]; i++) {

        int p = 2;
        char *parts[100];
        char *str = elements[i];

        parts[0] = elements[i];
        parts[1] = 0;
        while (*str && p < 100) {
            if (*str == ';' || *str == '=') {
                if (!str[1])
                    break;
                parts[p] = str + 1;
                p++;
                *str = 0;
            }
            str++;
        }

        if (type == TAGGER_IP && !tagger_valid_ip(parts[0])) {
            LOG("Couldn't create node for %s", parts[0]);
            continue;
        }

        TaggerInfo_t *info = &tdata->infos[tdata->infosCnt++];
        info->key = parts[0];
        info->data = tdata;
        arkime_field_ops_init(&info->ops, p - 2, 0);

        int j;
        for (j = 2; j + 1 < p; j += 2) {
            int pos = -1;
            if (isdigit(parts[j][0])) {
                unsigned int f = atoi(parts[j]);
                if (f < 20 && fieldShortHand[f] != 0xffffffff)
                    pos = fieldShortHand[f];
            } else {
                pos = arkime_field_by_exp_ignore_error(parts[j]);
            }
            if (pos == -1) {
                LOG("WARNING - Unknown expression field %s", parts[j]);
                continue;
            }

            arkime_field_ops_add(&info->ops, pos, parts[j + 1], strlen(parts[j + 1]));
        }
    } /* for elements */
    tagger_file_set_data(file, tdata);
}
/******************************************************************************/
/*
 * File data from ES
 */
LOCAL void tagger_load_file_cb(int UNUSED(code), uint8_t *data, int data_len, gpointer uw)
{
    TaggerFile_t *file = uw;

    file->loading = 0;
    loadingCnt--;

    tagger_load_doc(file, data, data_len);
    tagger_update_tables();
}
/******************************************************************************/
/*
 * Start loading a file from database
 */
LOCAL void tagger_load_file(TaggerFile_t *file)
{
    char                key[500];
    int                 key_len;

    // The callback can free file, so only one can be outstanding
    if (file->loading)
        return;

    key_len = arkime_snprintf_len(key, sizeof(key), "/tagger/_source/%s", file->str);

    file->loading = !arkime_http_send(esServer, "GET", key, key_len, NULL, 0, NULL, FALSE, tagger_load_file_cb, file);
    if (file->loading)
        loadingCnt++;
}
/******************************************************************************/
/*
 * Process the list of files from ES
 */
LOCAL void tagger_fetch_files_cb(int UNUSED(code), uint8_t *data, int data_len, gpointer UNUSED(uw))
{
    uint32_t           hits_len;
    const uint8_t     *hits = arkime_js0n_get(data, data_len, "hits", &hits_len);

    if (!hits_len || !hits)
        return;

    hits = arkime_js0n_get(hits, hits_len, "hits", &hits_len);

    if (!hits_len || !hits)
        return;

    uint32_t out[2 * 8000];
    int rc;
    if ((rc = js0n(hits, hits_len, out, sizeof(out))) != 0) {
        LOG("ERROR: Parse error %d in >%.*s<\n", rc, hits_len, hits);
        return;
    }
    int i;
    for (i = 0; out[i]; i += 2) {
        uint32_t           source_len;
        const uint8_t     *source = 0;
        source = arkime_js0n_get(hits + out[i], out[i + 1], "_source", &source_len);
        if (!source) {
            continue;
        }

        uint32_t           md5_len;
        const uint8_t     *md5 = 0;
        md5 = arkime_js0n_get(source, source_len, "md5", &md5_len);

        if (!md5)
            continue;

        char     *id = arkime_js0n_get_str(hits + out[i], out[i + 1], "_id");
        if (!id)
            continue;

        if (*md5 == '[' && md5_len >= 4) {
            md5 += 2;
            md5_len -= 4;
        }

        TaggerFile_t *file;
        uint32_t hhash = arkime_string_hash(id);
        HASH_FIND_HASH(s_, allFiles, hhash, id, file);
        if (!file) {
            file = ARKIME_TYPE_ALLOC0(TaggerFile_t);
            file->str = id;
            HASH_ADD_HASH(s_, allFiles, hhash, file->str, file);
            tagger_load_file(file);
            continue;
        }
        g_free(id);
        if (!file->md5 || strncmp(file->md5, (char *)md5, md5_len) != 0) {
            tagger_load_file(file);
        }
    }
}

/******************************************************************************/
/*
 * Get the list of files from ES, when called at start up it will be a sync call
 */
LOCAL gboolean tagger_fetch_files(gpointer sync)
{
    char                key[500];
    int                 key_len;

    key_len = arkime_snprintf_len(key, sizeof(key), "/tagger/_search?_source=md5&size=999");

    /* Need to copy the data since sync uses a static buffer, should fix that */
    if (sync) {
        size_t         data_len;
        uint8_t       *data = arkime_http_send_sync(esServer, "GET", key, key_len, NULL, 0, NULL, &data_len, NULL);
        tagger_fetch_files_cb(200, data, data_len, NULL);
        free(data);
    } else {
        arkime_http_send(esServer, "GET", key, key_len, NULL, 0, NULL, FALSE, tagger_fetch_files_cb, NULL);
    }

    return G_SOURCE_CONTINUE;
}
/******************************************************************************/
/*
 * With no ES the files are rows of the cluster db's tagger table. A blocking read,
 * so after startup it runs on a thread and the rows load on the main thread.
 */
typedef struct {
    char    *id;
    uint8_t *doc;
    int      doc_len;
} TaggerRow_t;

LOCAL GPtrArray *dbRows;
LOCAL gboolean   dbFetching;

LOCAL void tagger_db_row(const uint8_t *id, int id_len, const uint8_t *doc, int doc_len)
{
    TaggerRow_t *row = g_new(TaggerRow_t, 1);
    row->id = g_strndup((const char *)id, id_len);
    row->doc = (uint8_t *)g_strndup((const char *)doc, doc_len);
    row->doc_len = doc_len;
    g_ptr_array_add(dbRows, row);
}
/******************************************************************************/
LOCAL void tagger_db_load(GPtrArray *rows)
{
    for (guint r = 0; r < rows->len; r++) {
        TaggerRow_t *row = g_ptr_array_index(rows, r);
        char *md5 = arkime_js0n_get_str(row->doc, row->doc_len, "md5");

        TaggerFile_t *file;
        uint32_t hhash = arkime_string_hash(row->id);
        HASH_FIND_HASH(s_, allFiles, hhash, row->id, file);
        if (!md5) {
        } else if (!file) {
            file = ARKIME_TYPE_ALLOC0(TaggerFile_t);
            file->str = row->id;
            row->id = NULL;
            HASH_ADD_HASH(s_, allFiles, hhash, file->str, file);
            tagger_load_doc(file, row->doc, row->doc_len);
        } else if (!file->md5 || strcmp(file->md5, md5) != 0) {
            tagger_load_doc(file, row->doc, row->doc_len);
        }
        g_free(md5);
        g_free(row->id);
        g_free(row->doc);
        g_free(row);
    }
    g_ptr_array_free(rows, TRUE);
    tagger_update_tables();
}
/******************************************************************************/
LOCAL gboolean tagger_db_loaded(gpointer rows)
{
    tagger_db_load(rows);
    dbFetching = FALSE;
    return G_SOURCE_REMOVE;
}
/******************************************************************************/
LOCAL gpointer tagger_db_fetch_thread(gpointer UNUSED(uw))
{
    dbRows = g_ptr_array_new();
    arkime_db_cluster_each("tagger", tagger_db_row);
    g_idle_add(tagger_db_loaded, dbRows);
    return NULL;
}
/******************************************************************************/
LOCAL gboolean tagger_db_fetch(gpointer sync)
{
    if (sync) {
        dbRows = g_ptr_array_new();
        arkime_db_cluster_each("tagger", tagger_db_row);
        tagger_db_load(dbRows);
    } else if (!dbFetching) {
        dbFetching = TRUE;
        g_thread_unref(g_thread_new("arkime-tagger", tagger_db_fetch_thread, NULL));
    }
    return G_SOURCE_CONTINUE;
}
/******************************************************************************/
/*
 * Called by arkime when the plugin is loaded
 */
void arkime_plugin_init()
{
    if (config.dryRun) {
        LOG("Not enabling in dryRun mode");
        return;
    }
    esServer = arkime_db_es_server();

    HASH_INIT(s_, allFiles, arkime_string_hash, arkime_string_cmp);
    for (int type = 0; type < TAGGER_TYPES; type++)
        tables[type] = tagger_table_create(type);

    arkime_plugins_register("tagger", FALSE);

    arkime_plugins_set_cb("tagger",
                          NULL,
                          NULL,
                          NULL,
                          NULL,
                          tagger_plugin_save,
                          NULL,
                          tagger_plugin_exit,
                          NULL
                         );

    httpHostField      = arkime_field_by_db("http.host");
    httpXffField       = arkime_field_by_db("http.xffIp");
    httpMd5Field       = arkime_field_by_db("http.md5");
    httpPathField      = arkime_field_by_db("http.path");
    emailMd5Field      = arkime_field_by_db("email.md5");
    emailSrcField      = arkime_field_by_db("email.src");
    emailDstField      = arkime_field_by_db("email.dst");
    dnsHostField       = arkime_field_by_exp("dns.host");
    dnsMailServerField = arkime_field_by_exp("host.dns.mailserver");
    srcIpField         = arkime_field_by_exp("ip.src");
    dstIpField         = arkime_field_by_exp("ip.dst");

    /* Call right away sync, and schedule every 60 seconds async */
    if (esServer) {
        tagger_fetch_files(GINT_TO_POINTER(1));
        g_timeout_add_seconds(60, tagger_fetch_files, 0);
    } else {
        tagger_db_fetch(GINT_TO_POINTER(1));
        g_timeout_add_seconds(60, tagger_db_fetch, 0);
    }

}
