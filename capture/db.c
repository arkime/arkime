/******************************************************************************/
/* db.c  -- Functions dealing with database queries and updates
 *
 * Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#define OPENSSL_SUPPRESS_DEPRECATED
#include <openssl/sha.h>
#include "arkime.h"
#include "arkimefmt.h"
#include "arkimeconfig.h"
#include <sys/types.h>
#include <sys/stat.h>
#include <uuid/uuid.h>
#include <inttypes.h>
#include <errno.h>
#include <sys/resource.h>
#include <sys/statvfs.h>
#include <fcntl.h>
#include <arpa/inet.h>
#include <dirent.h>
#include "patricia.h"

#include "maxminddb.h"

LOCAL MMDB_s           *geoCountry;
LOCAL int               geoCountryIsCity;
LOCAL int               geoCountryHasASN;
LOCAL MMDB_s           *geoASN;

// Different mmdb providers store the same data under different lookup paths.
// The paths actually used are selected at load time based on the database type
// and kept in these globals.
LOCAL const char      **geoCountryPath;
LOCAL const char      **geoRegionPath;
LOCAL const char      **geoCityPath;
LOCAL const char      **geoASNNumPath;
LOCAL const char      **geoASNOrgPath;


int                     arkimeDbVersion = 0;
// The cluster db's schema version, 0 when it doesn't have one, negative when it couldn't be read
int                     arkimeClusterDbVersion = 0;
LOCAL  uint16_t         myPid;
extern uint32_t         pluginsCbs;

extern int              mac1Field;
extern int              mac2Field;
extern int              vlanField;

LOCAL struct timeval    startTime;
LOCAL char             *rirs[256];


void arkime_db_ch_init(void); // db.ch.c, alternate sessions store

// sessionsDbUrl/dbUrl schemes for the sessions, see arkime_db_sessions_register
LOCAL ArkimeStringHashStd_t    sessionsDbSchemes;
LOCAL const ArkimeSessionsDb_t *sessionsDb;

// Holds stats, dstats, files, fields and sequence in dbUrl, see arkime_db_cluster_register
LOCAL ArkimeStringHashStd_t    clusterDbSchemes;
LOCAL const ArkimeClusterDb_t *clusterDb;
void arkime_db_es_init(void);
void arkime_db_pg_init(void);
void arkime_db_sqlite_init(void);
void arkime_db_tests_init(void); // db.tests.c, what a dryRun uses

LOCAL patricia_tree_t  *ipTree4 = 0;
LOCAL patricia_tree_t  *ipTree6 = 0;

LOCAL patricia_tree_t  *newipTree4 = 0;
LOCAL patricia_tree_t  *newipTree6 = 0;

LOCAL patricia_tree_t  *ouiTree = 0;

extern char            *arkime_char_to_hex;
extern uint8_t          arkime_hex_to_char[256][256];

LOCAL uint32_t          nextFileNum;
LOCAL ARKIME_LOCK_DEFINE(nextFileNum);


LOCAL int               dbExit;
LOCAL GThread          *statsThread;
LOCAL char             *ecsEventProvider;
LOCAL char             *ecsEventDataset;

LOCAL int               arkime_session_save_func;

LOCAL GRegex           *numRegex;
LOCAL GRegex           *numHexRegex;

/******************************************************************************/
extern ArkimeConfig_t        config;
extern ArkimeProtocol_t      mProtocols[ARKIME_MPROTOCOL_MAX];

/******************************************************************************/
void arkime_db_add_override_ip(char *str, ArkimeIpInfo_t *ii)
{
    patricia_node_t *node;
    if (!newipTree4) {
        newipTree4 = New_Patricia(32);
        newipTree6 = New_Patricia(128);
    }
    if (strchr(str, '.') != 0) {
        node = make_and_lookup(newipTree4, str);
    } else {
        node = make_and_lookup(newipTree6, str);
    }
    node->data = ii;
}
/******************************************************************************/
LOCAL void arkime_db_free_override_ip(ArkimeIpInfo_t *ii)
{
    if (ii->country)
        g_free(ii->country);
    if (ii->region)
        g_free(ii->region);
    if (ii->city)
        g_free(ii->city);
    if (ii->asn)
        g_free(ii->asn);
    if (ii->rir)
        g_free(ii->rir);

    for (int i = 0; i < ii->numtags; i++)
        g_free(ii->tagsStr[i]);

    if (ii->ops)
        arkime_field_ops_free(ii->ops);

    ARKIME_TYPE_FREE(ArkimeIpInfo_t, ii);
}
/******************************************************************************/
LOCAL void arkime_db_free_override_ips(patricia_tree_t *tree)
{
    Destroy_Patricia(tree, (patricia_fn_data_t)arkime_db_free_override_ip);
}
/******************************************************************************/
void arkime_db_install_override_ip()
{
    arkime_free_later(ipTree4, (GDestroyNotify) arkime_db_free_override_ips);
    ipTree4 = newipTree4;
    newipTree4 = 0;

    arkime_free_later(ipTree6, (GDestroyNotify) arkime_db_free_override_ips);
    ipTree6 = newipTree6;
    newipTree6 = 0;
}
/******************************************************************************/
LOCAL ArkimeIpInfo_t *arkime_db_get_override_ip6(ArkimeSession_t *session, struct in6_addr *ip)
{
    patricia_node_t *node;

    if (IN6_IS_ADDR_V4MAPPED(ip)) {
        if ((node = patricia_search_best3(ipTree4, ((u_char *)ip->s6_addr) + 12, 32)) == NULL)
            return 0;
    } else {
        if ((node = patricia_search_best3(ipTree6, (u_char *)ip->s6_addr, 128)) == NULL)
            return 0;
    }


    ArkimeIpInfo_t *ii = node->data;

    for (int t = 0; t < ii->numtags; t++) {
        arkime_field_string_add(config.tagsStringField, session, ii->tagsStr[t], -1, TRUE);
    }

    if (ii->ops) {
        // Only the session's own ips get the special ops, others are just claimed by the traffic
        if (IN6_ARE_ADDR_EQUAL(ip, &session->addr1) || IN6_ARE_ADDR_EQUAL(ip, &session->addr2))
            arkime_field_ops_run(session, ii->ops);
        else
            arkime_field_ops_run_match_claimed(session, ii->ops, -1);
    }

    return ii;
}

/******************************************************************************/
void arkime_db_js0n_str(BSB *bsb, uint8_t *in, gboolean utf8)
{
    BSB_EXPORT_u08(*bsb, '"');
    while (*in) {
        // batch a run of bytes that pass through unchanged
        const uint8_t *start = in;
        while (*in) {
            if (*in >= 0x20 && *in < 0x80 && *in != '"' && *in != '\\') {
                in++;
                continue;
            }
            if (utf8) {
                // valid continuation bytes and not overlong/surrogate/>U+10FFFF
                if ((*in & 0xf8) == 0xf0 && (in[1] & 0xc0) == 0x80 && (in[2] & 0xc0) == 0x80 && (in[3] & 0xc0) == 0x80 &&
                    *in <= 0xf4 && !(*in == 0xf0 && in[1] < 0x90) && !(*in == 0xf4 && in[1] > 0x8f)) {
                    in += 4;
                    continue;
                }
                if ((*in & 0xf0) == 0xe0 && (in[1] & 0xc0) == 0x80 && (in[2] & 0xc0) == 0x80 &&
                    !(*in == 0xe0 && in[1] < 0xa0) && !(*in == 0xed && in[1] > 0x9f)) {
                    in += 3;
                    continue;
                }
                if ((*in & 0xe0) == 0xc0 && *in >= 0xc2 && (in[1] & 0xc0) == 0x80) {
                    in += 2;
                    continue;
                }
            }
            break;
        }
        if (in > start)
            BSB_EXPORT_ptr(*bsb, start, in - start);
        if (!*in)
            break;

        switch (*in) {
        case '\b':
            BSB_EXPORT_cstr(*bsb, "\\b");
            break;
        case '\n':
            BSB_EXPORT_cstr(*bsb, "\\n");
            break;
        case '\r':
            BSB_EXPORT_cstr(*bsb, "\\r");
            break;
        case '\f':
            BSB_EXPORT_cstr(*bsb, "\\f");
            break;
        case '\t':
            BSB_EXPORT_cstr(*bsb, "\\t");
            break;
        case '"':
            BSB_EXPORT_cstr(*bsb, "\\\"");
            break;
        case '\\':
            BSB_EXPORT_cstr(*bsb, "\\\\");
            break;
        default:
            if (*in < 32) {
                BSB_EXPORT_cstr(*bsb, "\\u");
                arkime_bsb_export_hex16(bsb, *in);
            } else {
                // invalid or non-utf8 high byte: latin1 -> utf8
                BSB_EXPORT_u08(*bsb, (0xc0 | (*in >> 6)));
                BSB_EXPORT_u08(*bsb, (0x80 | (*in & 0x3f)));
            }
            break;
        }
        in++;
    }

    BSB_EXPORT_u08(*bsb, '"');
}

/******************************************************************************/
void arkime_db_js0n_str_unquoted(BSB *bsb, uint8_t *in, int len, gboolean utf8)
{

    if (len == -1)
        len = strlen((char *)in);

    const uint8_t *end = in + len;

    while (in < end) {
        // batch a run of bytes that pass through unchanged
        const uint8_t *start = in;
        while (in < end) {
            if (*in >= 0x20 && *in < 0x80 && *in != '"' && *in != '\\') {
                in++;
                continue;
            }
            if (utf8) {
                // valid continuation bytes and not overlong/surrogate/>U+10FFFF
                if ((*in & 0xf8) == 0xf0 && in + 3 < end && (in[1] & 0xc0) == 0x80 && (in[2] & 0xc0) == 0x80 && (in[3] & 0xc0) == 0x80 &&
                    *in <= 0xf4 && !(*in == 0xf0 && in[1] < 0x90) && !(*in == 0xf4 && in[1] > 0x8f)) {
                    in += 4;
                    continue;
                }
                if ((*in & 0xf0) == 0xe0 && in + 2 < end && (in[1] & 0xc0) == 0x80 && (in[2] & 0xc0) == 0x80 &&
                    !(*in == 0xe0 && in[1] < 0xa0) && !(*in == 0xed && in[1] > 0x9f)) {
                    in += 3;
                    continue;
                }
                if ((*in & 0xe0) == 0xc0 && *in >= 0xc2 && in + 1 < end && (in[1] & 0xc0) == 0x80) {
                    in += 2;
                    continue;
                }
            }
            break;
        }
        if (in > start)
            BSB_EXPORT_ptr(*bsb, start, in - start);
        if (in >= end)
            break;

        switch (*in) {
        case '\b':
            BSB_EXPORT_cstr(*bsb, "\\b");
            break;
        case '\n':
            BSB_EXPORT_cstr(*bsb, "\\n");
            break;
        case '\r':
            BSB_EXPORT_cstr(*bsb, "\\r");
            break;
        case '\f':
            BSB_EXPORT_cstr(*bsb, "\\f");
            break;
        case '\t':
            BSB_EXPORT_cstr(*bsb, "\\t");
            break;
        case '"':
            BSB_EXPORT_cstr(*bsb, "\\\"");
            break;
        case '\\':
            BSB_EXPORT_cstr(*bsb, "\\\\");
            break;
        default:
            if (*in < 32) {
                BSB_EXPORT_cstr(*bsb, "\\u");
                arkime_bsb_export_hex16(bsb, *in);
            } else {
                // invalid or non-utf8 high byte: latin1 -> utf8
                BSB_EXPORT_u08(*bsb, (0xc0 | (*in >> 6)));
                BSB_EXPORT_u08(*bsb, (0x80 | (*in & 0x3f)));
            }
            break;
        }
        in++;
    }
}

/******************************************************************************/
void arkime_db_geo_lookup6(ArkimeSession_t *session, struct in6_addr addr, ArkimeGeoInfo_t *geo)
{
    memset(geo, 0, sizeof(ArkimeGeoInfo_t));

    if (ipTree4) {
        ArkimeIpInfo_t *ii;
        if ((ii = arkime_db_get_override_ip6(session, &addr))) {
            geo->country = ii->country;
            geo->region = ii->region;
            geo->city = ii->city;
            geo->asn = ii->asn;
            geo->rir = ii->rir;

            geo->asNum = ii->asNum;

            geo->countryLen = ii->countryLen;
            geo->regionLen = ii->regionLen;
            geo->cityLen = ii->cityLen;
            geo->asnLen = ii->asnLen;
        }
    }

    const struct sockaddr    *sa;
    struct sockaddr_in        sin;
    struct sockaddr_in6       sin6;

    if (IN6_IS_ADDR_V4MAPPED(&addr)) {
        sin.sin_family = AF_INET;
        sin.sin_addr.s_addr   = ARKIME_V6_TO_V4(addr);
        sa = (struct sockaddr *)&sin;

        if (!geo->rir) {
            geo->rir = rirs[ARKIME_V6_TO_V4(addr) & 0xff];
        }
    } else {
        sin6.sin6_family = AF_INET6;
        sin6.sin6_addr   = addr;
        sa = (struct sockaddr *)&sin6;
    }

    int error = 0;
    if ((!geo->country || (geoCountryIsCity && (!geo->city || !geo->region))) && geoCountry) {
        MMDB_lookup_result_s result = MMDB_lookup_sockaddr(geoCountry, sa, &error);
        if (error == MMDB_SUCCESS && result.found_entry) {
            MMDB_entry_data_s entry_data;

            if (!geo->country) {
                int status = MMDB_aget_value(&result.entry, &entry_data, geoCountryPath);
                if (status == MMDB_SUCCESS) {
                    if (entry_data.data_size == 2) {
                        geo->country = (char *)entry_data.utf8_string;
                        geo->countryLen = entry_data.data_size;
                    }
                }
            }

            if (geoCountryIsCity && !geo->region) {
                int status = MMDB_aget_value(&result.entry, &entry_data, geoRegionPath);
                if (status == MMDB_SUCCESS) {
                    geo->region = (char *)entry_data.utf8_string;
                    geo->regionLen = entry_data.data_size;
                }
            }

            if (geoCountryIsCity && !geo->city) {
                int status = MMDB_aget_value(&result.entry, &entry_data, geoCityPath);
                if (status == MMDB_SUCCESS) {
                    geo->city = (char *)entry_data.utf8_string;
                    geo->cityLen = entry_data.data_size;
                }
            }
        }
    }

    MMDB_s *geoASNDB = geoASN ? geoASN : (geoCountryHasASN ? geoCountry : NULL);
    if (!geo->asn && geoASNDB) {
        MMDB_lookup_result_s result = MMDB_lookup_sockaddr(geoASNDB, sa, &error);
        if (error == MMDB_SUCCESS && result.found_entry) {
            MMDB_entry_data_s org;
            MMDB_entry_data_s num;

            int status = MMDB_aget_value(&result.entry, &org, geoASNOrgPath);
            status += MMDB_aget_value(&result.entry, &num, geoASNNumPath);

            if (status == MMDB_SUCCESS) {
                // Some providers store the asn number as a string, optionally prefixed with "AS"
                if (num.type == MMDB_DATA_TYPE_UTF8_STRING) {
                    if (num.utf8_string[0] == 'A') {
                        geo->asNum = arkime_atoin(num.utf8_string + 2, num.data_size - 2);
                    } else {
                        geo->asNum = arkime_atoin(num.utf8_string, num.data_size);
                    }
                } else {
                    geo->asNum = num.uint32;
                }
                if (geo->asNum != 0) {
                    geo->asn = (char *)org.utf8_string;
                    geo->asnLen = org.data_size;
                }
            }
        }
    }
}
/******************************************************************************/
LOCAL ArkimeDbSendBulkFunc sendBulkFunc;
LOCAL gboolean sendBulkHeader = TRUE;
LOCAL gboolean sendIndexInDoc = FALSE;
LOCAL uint16_t sendMaxDocs = 0xffff;
/******************************************************************************/
void arkime_db_set_send_bulk(ArkimeDbSendBulkFunc func)
{
    // A dryRun never writes, a plugin can't replace its sessions db
    if (config.dryRun && sessionsDb)
        return;
    sendBulkFunc = func;
}
/******************************************************************************/
void arkime_db_set_send_bulk2(ArkimeDbSendBulkFunc func, gboolean bulkHeader, gboolean indexInDoc, uint16_t maxDocs)
{
    if (config.dryRun && sessionsDb)
        return;
    sendBulkFunc = func;
    sendBulkHeader = bulkHeader;
    sendIndexInDoc = indexInDoc;
    sendMaxDocs = maxDocs;
}
/******************************************************************************/
gchar *arkime_db_community_id(const ArkimeSession_t *session)
{
    SHA_CTX checksum;
    SHA1_Init(&checksum);

    static uint16_t seed = 0;
    static uint8_t  zero = 0;

    SHA1_Update(&checksum, &seed, 2);

    // SessionId layout: [len:1][vlan/vni:3][addr1][addr2][port1:2][port2:2]
    // IPv4: addr at +4 and +8 (4 bytes each), ports at +12 and +14
    // IPv6: addr at +4 and +20 (16 bytes each), ports at +36 and +38
    if (ARKIME_SESSION_IS_v6(session)) {
        // For v6 we sort the same as community id
        SHA1_Update(&checksum, session->sessionId + 4, 32);
        SHA1_Update(&checksum, &session->ipProtocol, 1);
        SHA1_Update(&checksum, &zero, 1);
        SHA1_Update(&checksum, session->sessionId + 36, 4);
    } else {
        // For v4 because of byte order we have a different sort for ip but not port
        int cmp = memcmp(session->sessionId + 4, session->sessionId + 8, 4);

        if (cmp <= 0) {
            SHA1_Update(&checksum, session->sessionId + 4, 8);
            SHA1_Update(&checksum, &session->ipProtocol, 1);
            SHA1_Update(&checksum, &zero, 1);
            SHA1_Update(&checksum, session->sessionId + 12, 4);
        }  else {
            SHA1_Update(&checksum, session->sessionId + 8, 4);
            SHA1_Update(&checksum, session->sessionId + 4, 4);
            SHA1_Update(&checksum, &session->ipProtocol, 1);
            SHA1_Update(&checksum, &zero, 1);
            SHA1_Update(&checksum, session->sessionId + 14, 2);
            SHA1_Update(&checksum, session->sessionId + 12, 2);
        }
    }

    uint8_t digest[SHA_DIGEST_LENGTH];

    SHA1_Final(digest, &checksum);
    return g_base64_encode(digest, sizeof(digest));
}
/******************************************************************************/
// ICMP is a special case, we need to handle it differently
// It remaps the ports and is kind of a hot mess.
gchar *arkime_db_community_id_icmp(const ArkimeSession_t *session)
{
    SHA_CTX checksum;
    int     cmp;

    SHA1_Init(&checksum);

    static uint16_t seed = 0;
    static uint8_t  zero = 0;

    uint16_t port1;
    uint16_t port2;

    SHA1_Update(&checksum, &seed, 2);

    port1 = session->icmpInfo[0];
    port2 = session->icmpInfo[1];

    if (ARKIME_SESSION_IS_v6(session)) {
        static const uint8_t port2Mapping[19] = {129, 128, 131, 130, 255, 134, 133, 136, 135, 255,
                                                 255, 140, 139, 255, 255, 255, 145, 144, 255
                                                };

        if (port1 >= 128 && port1 - 128 < ARRAY_LEN(port2Mapping) && port2Mapping[port1 - 128] != 255) {
            port2 = port2Mapping[port1 - 128];
        }
        cmp = memcmp(session->addr1.s6_addr, session->addr2.s6_addr, 16);

        if (cmp < 0 || (cmp == 0 && port1 <= port2)) {
            port1 = htons(port1);
            port2 = htons(port2);
            SHA1_Update(&checksum, session->addr1.s6_addr, 16);
            SHA1_Update(&checksum, session->addr2.s6_addr, 16);
            SHA1_Update(&checksum, &session->ipProtocol, 1);
            SHA1_Update(&checksum, &zero, 1);
            SHA1_Update(&checksum, &port1, 2);
            SHA1_Update(&checksum, &port2, 2);
        } else {
            port1 = htons(port1);
            port2 = htons(port2);
            SHA1_Update(&checksum, session->addr2.s6_addr, 16);
            SHA1_Update(&checksum, session->addr1.s6_addr, 16);
            SHA1_Update(&checksum, &session->ipProtocol, 1);
            SHA1_Update(&checksum, &zero, 1);
            SHA1_Update(&checksum, &port2, 2);
            SHA1_Update(&checksum, &port1, 2);
        }
    } else {
        static const uint8_t port2Mapping[19] = {8, 255, 255, 255, 255, 255, 255, 255, 0, 10,
                                                 9, 255, 255, 14, 13, 16, 15, 18, 17
                                                };

        if (port1 < ARRAY_LEN(port2Mapping) && port2Mapping[port1] != 255) {
            port2 = port2Mapping[port1];
        }
        cmp = memcmp(session->addr1.s6_addr + 12, session->addr2.s6_addr + 12, 4);

        if (cmp < 0 || (cmp == 0 && port1 < port2)) {
            port1 = htons(port1);
            port2 = htons(port2);
            SHA1_Update(&checksum, session->addr1.s6_addr + 12, 4);
            SHA1_Update(&checksum, session->addr2.s6_addr + 12, 4);
            SHA1_Update(&checksum, &session->ipProtocol, 1);
            SHA1_Update(&checksum, &zero, 1);
            SHA1_Update(&checksum, &port1, 2);
            SHA1_Update(&checksum, &port2, 2);
        }  else {
            port1 = htons(port1);
            port2 = htons(port2);
            SHA1_Update(&checksum, session->addr2.s6_addr + 12, 4);
            SHA1_Update(&checksum, session->addr1.s6_addr + 12, 4);
            SHA1_Update(&checksum, &session->ipProtocol, 1);
            SHA1_Update(&checksum, &zero, 1);
            SHA1_Update(&checksum, &port2, 2);
            SHA1_Update(&checksum, &port1, 2);
        }
    }

    uint8_t digest[SHA_DIGEST_LENGTH];

    SHA1_Final(digest, &checksum);
    return g_base64_encode(digest, sizeof(digest));
}
/******************************************************************************/
typedef struct {
    char    *json;
    BSB      bsb;
    time_t   lastSave;
    char     prefix[100];
    time_t   prefixTime;
    short    sortedFieldsIndex[ARKIME_FIELDS_MAX];
    uint16_t sortedFieldsIndexCnt;
    uint16_t cnt;
    ARKIME_LOCK_EXTERN(lock);
} ARKIME_CACHE_ALIGN DbInfo_t;
LOCAL DbInfo_t dbInfo[ARKIME_MAX_PACKET_THREADS];

#define MAX_IPS 2000

// The start of a json key, "name without the closing quote so a suffix can be added
LOCAL inline void arkime_db_export_name(BSB *bsb, const char *name, int len)
{
    BSB_EXPORT_u08(*bsb, '"');
    BSB_EXPORT_ptr(*bsb, name, len);
}

#define SAVE_FIELD_NAME(INFO, SUFFIX) \
do { \
    arkime_db_export_name(&jbsb, (INFO)->dbField, (INFO)->dbFieldLen); \
    BSB_EXPORT_cstr(jbsb, SUFFIX); \
} while (0)

#define SAVE_FIELD_CNT(INFO, SUFFIX, CNT) \
do { \
    SAVE_FIELD_NAME(INFO, SUFFIX); \
    arkime_bsb_export_uint(&jbsb, CNT); \
    BSB_EXPORT_u08(jbsb, ','); \
} while (0)

#define SAVE_FIELD_STR_HASH(POS, FLAGS) \
do { \
    if (config.fields[POS]->type != ARKIME_FIELD_TYPE_STR_HASH) \
        break; \
    const ArkimeStringHashStd_t *shash = session->fields[POS]->shash; \
    ArkimeString_t        *hstring; \
    if (FLAGS & ARKIME_FIELD_FLAG_CNT) { \
        SAVE_FIELD_CNT(config.fields[POS], "Cnt\":", HASH_COUNT(s_, *shash)); \
    } \
    if (FLAGS & ARKIME_FIELD_FLAG_ECS_CNT) { \
        SAVE_FIELD_CNT(config.fields[POS], "-cnt\":", HASH_COUNT(s_, *shash)); \
    } \
    SAVE_FIELD_NAME(config.fields[POS], "\":["); \
    HASH_FORALL2(s_, *shash, hstring) { \
        arkime_db_js0n_str(&jbsb, (uint8_t *)hstring->str, hstring->utf8 || FLAGS & ARKIME_FIELD_FLAG_FORCE_UTF8); \
        BSB_EXPORT_u08(jbsb, ','); \
    } \
    BSB_EXPORT_rewind(jbsb, 1); /* Remove last comma */ \
    BSB_EXPORT_cstr(jbsb, "],"); \
} while (0)

/* ES fills the *Tokens fields with copy_to + the wordSplit analyzer; sessions
 * stores without that machinery enable tokens emission so capture writes the
 * fields itself. tokensFieldKey maps a source field pos to its tokens JSON
 * key (e.g. "hostTokens"), registered from field.c when the fake tokens field
 * is defined. */
LOCAL char    *tokensFieldKey[ARKIME_FIELDS_MAX];
LOCAL gboolean tokensEnabled;

void arkime_db_set_tokens_enabled(gboolean enabled)
{
    tokensEnabled = enabled;
}

gboolean arkime_db_tokens_enabled(void)
{
    return tokensEnabled;
}

void arkime_db_set_tokens_field(int pos, const char *tokensKey)
{
    // Never free an old key: packet threads may be reading it
    if (pos < 0 || pos >= ARKIME_FIELDS_MAX || !tokensEnabled)
        return;
    tokensFieldKey[pos] = g_strdup(tokensKey);
}
/******************************************************************************/
/* Emit the wordSplit-analyzer tokens of str as `"tok",` items: lowercased,
 * split on anything outside [A-Za-z0-9_] to match ES's pattern tokenizer */
void arkime_db_export_tokens_str(BSB *jbsb, const char *str)
{
    const char *s = str;
    while (*s) {
        while (*s && !g_ascii_isalnum(*s) && *s != '_')
            s++;
        if (!*s)
            break;
        BSB_EXPORT_u08(*jbsb, '"');
        while (*s && (g_ascii_isalnum(*s) || *s == '_')) {
            BSB_EXPORT_u08(*jbsb, g_ascii_tolower(*s));
            s++;
        }
        BSB_EXPORT_u08(*jbsb, '"');
        BSB_EXPORT_u08(*jbsb, ',');
    }
}

#define SAVE_FIELD_TOKENS_BEGIN(POS) \
do { \
    arkime_db_export_name(&jbsb, tokensFieldKey[POS], strlen(tokensFieldKey[POS])); \
    BSB_EXPORT_cstr(jbsb, "\":["); \
} while (0)
#define SAVE_FIELD_TOKENS_END() \
do { \
    if (*(BSB_WORK_PTR(jbsb) - 1) == ',') { \
        BSB_EXPORT_rewind(jbsb, 1); \
    } \
    BSB_EXPORT_cstr(jbsb, "],"); \
} while(0)

LOCAL int arkime_db_field_sort(const void *a, const void *b)
{
    return strcmp(config.fields[*(short *)a]->dbFieldFull, config.fields[*(short *)b]->dbFieldFull);
}

/******************************************************************************/
/* State for autoGenerateId=sequential. uuid_generate is locked, so calling it
 * per session serializes the packet threads; instead each thread draws one
 * random uuid at startup and increments it per session. The high bytes, which
 * the counter never reaches, are overwritten with the node name hash and the
 * packet thread so two captures (even a fleet booting together with a cold RNG)
 * and two threads on one capture cannot collide without relying on the random
 * bits; the low bytes stay random + counter for uniqueness across restarts.
 */
LOCAL __thread uuid_t   idCur;
LOCAL __thread gboolean idInit;
/******************************************************************************/
void arkime_db_save_session(ArkimeSession_t *session, int final)
{
    char                   id[120];
    uint32_t               id_len;
    ArkimeInt_t           *hint;
    ArkimeIntHashStd_t    *ihash;
    GHashTable            *ghash;
    GHashTableIter         iter;
    const uint8_t         *startPtr;
    const uint8_t         *dataPtr;
    uint32_t               jsonSize;
    gpointer               ikey;
    char                   ipsrc[INET6_ADDRSTRLEN];
    char                   ipdst[INET6_ADDRSTRLEN];

    /* Let the plugins finish */
    if (pluginsCbs & ARKIME_PLUGIN_SAVE)
        arkime_plugins_cb_save(session, final);

    arkime_parsers_call_named_func(arkime_session_save_func, session, NULL, final, NULL);

    arkime_detection_session_save(session, final);

    /* Don't save spi data for session */
    if (session->stopSPI)
        return;

    /* No Packets. A part with packets but no pcap, such as after _maxPacketsToSave, still has SPI data to save */
    if (!config.dryRun && !session->filePosArray->len && session->packets[0] + session->packets[1] == 0)
        return;

    /* Not enough packets */
    if (session->packets[0] + session->packets[1] < session->minSaving) {
        return;
    }

    if (arkime_writer_index) {
        arkime_writer_index(session);
    }

    /* jsonSize is an estimate of how much space it will take to encode the session */
    jsonSize = 2000 + session->filePosArray->len * 17 + 11 * session->fileNumArray->len;
    if (config.enablePacketLen) {
        jsonSize += 10 * session->fileLenArray->len;
    }

    for (int pos = 0; pos < session->maxFields; pos++) {
        if (session->fields[pos]) {
            jsonSize += session->fields[pos]->jsonSize;
            if (tokensFieldKey[pos]) {
                // tokens copy of the value plus key/quote/comma overhead
                jsonSize += session->fields[pos]->jsonSize + 32;
            }
        }
    }

    ARKIME_THREAD_INCR(arkimeCounters.totalSessions);
    session->segments++;

    const int thread = session->thread;

    /* Rebuild field order, we keep a sort list of fields per thread */
    if (session->maxFields > dbInfo[thread].sortedFieldsIndexCnt) {
        for (int f = 0; f < session->maxFields; f++) {
            dbInfo[thread].sortedFieldsIndex[f] = f;
        }
        qsort(&dbInfo[thread].sortedFieldsIndex, session->maxFields, sizeof(dbInfo[thread].sortedFieldsIndex[0]), arkime_db_field_sort);
        dbInfo[thread].sortedFieldsIndexCnt = session->maxFields;
    }

    /* figure out ES index name per thread, can change every second */
    if (dbInfo[thread].prefixTime != session->lastPacket.tv_sec) {
        dbInfo[thread].prefixTime = session->lastPacket.tv_sec;

        struct tm tmp;
        gmtime_r(&dbInfo[thread].prefixTime, &tmp);

        switch (config.rotate) {
        case ARKIME_ROTATE_HOURLY:
            snprintf(dbInfo[thread].prefix, sizeof(dbInfo[thread].prefix), "%02d%02d%02dh%02d", tmp.tm_year % 100, tmp.tm_mon + 1, tmp.tm_mday, tmp.tm_hour);
            break;
        case ARKIME_ROTATE_HOURLY2:
            snprintf(dbInfo[thread].prefix, sizeof(dbInfo[thread].prefix), "%02d%02d%02dh%02d", tmp.tm_year % 100, tmp.tm_mon + 1, tmp.tm_mday, (tmp.tm_hour / 2) * 2);
            break;
        case ARKIME_ROTATE_HOURLY3:
            snprintf(dbInfo[thread].prefix, sizeof(dbInfo[thread].prefix), "%02d%02d%02dh%02d", tmp.tm_year % 100, tmp.tm_mon + 1, tmp.tm_mday, (tmp.tm_hour / 3) * 3);
            break;
        case ARKIME_ROTATE_HOURLY4:
            snprintf(dbInfo[thread].prefix, sizeof(dbInfo[thread].prefix), "%02d%02d%02dh%02d", tmp.tm_year % 100, tmp.tm_mon + 1, tmp.tm_mday, (tmp.tm_hour / 4) * 4);
            break;
        case ARKIME_ROTATE_HOURLY6:
            snprintf(dbInfo[thread].prefix, sizeof(dbInfo[thread].prefix), "%02d%02d%02dh%02d", tmp.tm_year % 100, tmp.tm_mon + 1, tmp.tm_mday, (tmp.tm_hour / 6) * 6);
            break;
        case ARKIME_ROTATE_HOURLY8:
            snprintf(dbInfo[thread].prefix, sizeof(dbInfo[thread].prefix), "%02d%02d%02dh%02d", tmp.tm_year % 100, tmp.tm_mon + 1, tmp.tm_mday, (tmp.tm_hour / 8) * 8);
            break;
        case ARKIME_ROTATE_HOURLY12:
            snprintf(dbInfo[thread].prefix, sizeof(dbInfo[thread].prefix), "%02d%02d%02dh%02d", tmp.tm_year % 100, tmp.tm_mon + 1, tmp.tm_mday, (tmp.tm_hour / 12) * 12);
            break;
        case ARKIME_ROTATE_DAILY:
            snprintf(dbInfo[thread].prefix, sizeof(dbInfo[thread].prefix), "%02d%02d%02d", tmp.tm_year % 100, tmp.tm_mon + 1, tmp.tm_mday);
            break;
        case ARKIME_ROTATE_WEEKLY:
            snprintf(dbInfo[thread].prefix, sizeof(dbInfo[thread].prefix), "%02dw%02d", tmp.tm_year % 100, tmp.tm_yday / 7);
            break;
        case ARKIME_ROTATE_MONTHLY:
            snprintf(dbInfo[thread].prefix, sizeof(dbInfo[thread].prefix), "%02dm%02d", tmp.tm_year % 100, tmp.tm_mon + 1);
            break;
        }
    }

    // May be left empty when autoGenerateId==1; keep it a valid string for the %s warning path below
    id[0] = 0;
    if (config.autoGenerateId == 2 && session->filePosArray->len > 1) {
        snprintf(id, sizeof(id), "%s-%s-%u-%" PRId64, dbInfo[thread].prefix, config.nodeName, (uint32_t)g_array_index(session->fileNumArray, uint32_t, 0), (int64_t)g_array_index(session->filePosArray, int64_t, 1));

        if (session->rootId == GINT_TO_POINTER(1))
            session->rootId = g_strdup(id);
    } else if (config.autoGenerateId != 1 || sendIndexInDoc || session->rootId == GINT_TO_POINTER(1)) {
        uuid_t uuid;
        const uint8_t *idBytes;

        if (config.autoGenerateId == 3) {
            // sequential: per thread, lock free -- see idCur comment above
            if (unlikely(!idInit)) {
                uuid_generate(idCur);
                uint32_t nodeHash = arkime_string_hash(config.nodeName);
                memcpy(idCur, &nodeHash, 4);  // high bytes: node identity ...
                idCur[4] = (uint8_t)thread;   // ... then packet thread
                idInit = TRUE;
            } else {
                for (int i = 15; i >= 0 && ++idCur[i] == 0; i--) // increment, carry toward high bytes
                    ;
            }
            idBytes = idCur;
        } else {
            uuid_generate(uuid); // a fresh random uuid per session
            idBytes = uuid;
        }

        id_len = arkime_snprintf_len(id, sizeof(id), "%s-", dbInfo[thread].prefix);
        gint state = 0, save = 0;
        id_len += g_base64_encode_step((guchar *)&myPid, 2, FALSE, id + id_len, &state, &save);
        id_len += g_base64_encode_step(idBytes, sizeof(uuid_t), FALSE, id + id_len, &state, &save);
        id_len += g_base64_encode_close(FALSE, id + id_len, &state, &save);
        id[id_len] = 0;

        for (uint32_t i = 0; i < id_len; i++) {
            if (id[i] == '+') id[i] = '-';
            else if (id[i] == '/') id[i] = '_';
        }

        if (session->rootId == GINT_TO_POINTER(1))
            session->rootId = g_strdup(id);
    }

    struct timeval currentTime;
    gettimeofday(&currentTime, NULL);

    ARKIME_LOCK(dbInfo[thread].lock);
    /* If no room left to add, send the buffer */
    if (dbInfo[thread].json && ((uint32_t)BSB_REMAINING(dbInfo[thread].bsb) < jsonSize || dbInfo[thread].cnt >= sendMaxDocs)) {
        if (BSB_LENGTH(dbInfo[thread].bsb) > 0) {
            sendBulkFunc(dbInfo[thread].json, BSB_LENGTH(dbInfo[thread].bsb));
        } else {
            arkime_http_free_buffer(dbInfo[thread].json);
        }
        dbInfo[thread].json = 0;
        dbInfo[thread].cnt = 0;
        dbInfo[thread].lastSave = currentTime.tv_sec;
    }
    dbInfo[thread].cnt++;

    /* Allocate a new buffer using the max of the bulk size or estimated size. */
    if (!dbInfo[thread].json) {
        const int size = MAX(config.dbBulkSize, jsonSize);
        dbInfo[thread].json = arkime_http_get_buffer(size);
        BSB_INIT(dbInfo[thread].bsb, dbInfo[thread].json, size);
    }

    BSB jbsb = dbInfo[thread].bsb;
    const BSB savedBsb = jbsb; // For restoring on error, drops just this record

    startPtr = BSB_WORK_PTR(jbsb);

    if (sendBulkHeader) {
        if (config.autoGenerateId == 1) {
            BSB_EXPORT_sprintf(jbsb, "{\"index\":{\"_index\":\"%ssessions3-%s\"}}\n", config.prefix, dbInfo[thread].prefix);
        } else {
            BSB_EXPORT_sprintf(jbsb, "{\"index\":{\"_index\":\"%ssessions3-%s\", \"_id\": \"%s\"}}\n", config.prefix, dbInfo[thread].prefix, id);
        }
    }

    if (session->firstPacket.tv_sec < 10) {
        session->firstPacket.tv_sec += 10;
        session->lastPacket.tv_sec += 10;
    } else if (session->lastPacket.tv_sec < 10) {
        session->lastPacket.tv_sec += 10;
    }

    dataPtr = BSB_WORK_PTR(jbsb);

    const uint64_t firstPacketMs = ((uint64_t)session->firstPacket.tv_sec) * 1000 + ((uint64_t)session->firstPacket.tv_usec) / 1000;
    const uint64_t lastPacketMs  = ((uint64_t)session->lastPacket.tv_sec) * 1000 + ((uint64_t)session->lastPacket.tv_usec) / 1000;

    BSB_EXPORT_cstr(jbsb, "{");
    uint64_t timediff;
    if (firstPacketMs <= lastPacketMs) {
        if (arkimeDbVersion >= 85) {
            BSB_EXPORT_cstr(jbsb, "\"packetRange\":{\"gte\":");
            arkime_bsb_export_uint(&jbsb, firstPacketMs);
            BSB_EXPORT_cstr(jbsb, ",\"lte\":");
            arkime_bsb_export_uint(&jbsb, lastPacketMs);
            BSB_EXPORT_cstr(jbsb, "},");
        }
        timediff = lastPacketMs - firstPacketMs;
    } else {
        if (arkimeDbVersion >= 85) {
            BSB_EXPORT_cstr(jbsb, "\"packetRange\":{\"gte\":");
            arkime_bsb_export_uint(&jbsb, lastPacketMs);
            BSB_EXPORT_cstr(jbsb, ",\"lte\":");
            arkime_bsb_export_uint(&jbsb, firstPacketMs);
            BSB_EXPORT_cstr(jbsb, "},");
        }
        timediff = firstPacketMs - lastPacketMs;
    }
    BSB_EXPORT_cstr(jbsb, "\"firstPacket\":");
    arkime_bsb_export_uint(&jbsb, firstPacketMs);
    BSB_EXPORT_cstr(jbsb, ",\"lastPacket\":");
    arkime_bsb_export_uint(&jbsb, lastPacketMs);
    BSB_EXPORT_cstr(jbsb, ",\"length\":");
    arkime_bsb_export_uint(&jbsb, timediff);
    BSB_EXPORT_cstr(jbsb, ",\"ipProtocol\":");
    arkime_bsb_export_uint(&jbsb, session->ipProtocol);
    BSB_EXPORT_cstr(jbsb, ",");


    if (session->ethertype) {
        BSB_EXPORT_cstr(jbsb, "\"ethertype\":");
        arkime_bsb_export_uint(&jbsb, session->ethertype);
        BSB_EXPORT_cstr(jbsb, ",");
    }

    if (sendIndexInDoc) {
        BSB_EXPORT_sprintf(jbsb, "\"index\":\"%ssessions3-%s\",", config.prefix, dbInfo[thread].prefix);
        BSB_EXPORT_sprintf(jbsb, "\"_id\":\"%s\",", id);
    }

    if (session->ipProtocol == IPPROTO_TCP) {
        BSB_EXPORT_cstr(jbsb, "\"tcpflags\":{\"syn\":");
        arkime_bsb_export_uint(&jbsb, session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_SYN]);
        BSB_EXPORT_cstr(jbsb, ",\"syn-ack\":");
        arkime_bsb_export_uint(&jbsb, session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_SYN_ACK]);
        BSB_EXPORT_cstr(jbsb, ",\"ack\":");
        arkime_bsb_export_uint(&jbsb, session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_ACK]);
        BSB_EXPORT_cstr(jbsb, ",\"psh\":");
        arkime_bsb_export_uint(&jbsb, session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_PSH]);
        BSB_EXPORT_cstr(jbsb, ",\"fin\":");
        arkime_bsb_export_uint(&jbsb, session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_FIN]);
        BSB_EXPORT_cstr(jbsb, ",\"rst\":");
        arkime_bsb_export_uint(&jbsb, session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_RST]);
        BSB_EXPORT_cstr(jbsb, ",\"urg\":");
        arkime_bsb_export_uint(&jbsb, session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_URG]);
        BSB_EXPORT_cstr(jbsb, ",\"ece\":");
        arkime_bsb_export_uint(&jbsb, session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_ECE]);
        BSB_EXPORT_cstr(jbsb, ",\"cwr\":");
        arkime_bsb_export_uint(&jbsb, session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_CWR]);
        BSB_EXPORT_cstr(jbsb, ",\"ae\":");
        arkime_bsb_export_uint(&jbsb, session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_AE]);
        BSB_EXPORT_cstr(jbsb, ",\"srcZero\":");
        arkime_bsb_export_uint(&jbsb, session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_SRC_ZERO]);
        BSB_EXPORT_cstr(jbsb, ",\"dstZero\":");
        arkime_bsb_export_uint(&jbsb, session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_DST_ZERO]);
        BSB_EXPORT_cstr(jbsb, "},");

        if (session->tcpData.synTime && session->tcpData.ackTime) {
            BSB_EXPORT_cstr(jbsb, "\"initRTT\":");
            arkime_bsb_export_uint(&jbsb, ((session->tcpData.ackTime - session->tcpData.synTime) / 2));
            BSB_EXPORT_cstr(jbsb, ",");
        }

        if (session->tcpData.synTime || session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_SYN_ACK]) {
            BSB_EXPORT_cstr(jbsb, "\"tcpseq\":{");
            if (session->tcpData.synTime) {
                BSB_EXPORT_cstr(jbsb, "\"src\":");
                arkime_bsb_export_uint(&jbsb, session->tcpData.synSeq[0]);
                BSB_EXPORT_cstr(jbsb, ",");
            }
            if (session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_SYN_ACK]) {
                BSB_EXPORT_cstr(jbsb, "\"dst\":");
                arkime_bsb_export_uint(&jbsb, session->tcpData.synSeq[1]);
            } else {
                BSB_EXPORT_rewind(jbsb, 1); // Remove src comma
            }
            BSB_EXPORT_cstr(jbsb, "},"); // Close tcpseq
        }

        if (session->tcpData.synTime || session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_SYN_ACK]) {
            BSB_EXPORT_sprintf(jbsb, "\"tcpSynValidated\":%s,", session->tcpData.synValidated ? "true" : "false");
            BSB_EXPORT_sprintf(jbsb, "\"tcpSynAckValidated\":%s,", session->tcpData.synAckValidated ? "true" : "false");
            if (session->tcpData.srcISNCnt) {
                BSB_EXPORT_cstr(jbsb, "\"srcISNCnt\":");
                arkime_bsb_export_uint(&jbsb, session->tcpData.srcISNCnt);
                BSB_EXPORT_cstr(jbsb, ",");
            }
        }

    }

    if (session->firstBytesLen[0] > 0) {
        BSB_EXPORT_cstr(jbsb, "\"srcPayload8\":\"");
        for (uint32_t i = 0; i < session->firstBytesLen[0]; i++) {
            arkime_bsb_export_hex8(&jbsb, session->firstBytes[0][i]);
        }
        BSB_EXPORT_cstr(jbsb, "\",");
    }

    if (session->firstBytesLen[1] > 0) {
        BSB_EXPORT_cstr(jbsb, "\"dstPayload8\":\"");
        for (uint32_t i = 0; i < session->firstBytesLen[1]; i++) {
            arkime_bsb_export_hex8(&jbsb, session->firstBytes[1][i]);
        }
        BSB_EXPORT_cstr(jbsb, "\",");
    }

    BSB_EXPORT_cstr(jbsb, "\"@timestamp\":");
    arkime_bsb_export_uint(&jbsb, ((uint64_t)currentTime.tv_sec) * 1000 + ((uint64_t)currentTime.tv_usec) / 1000);
    BSB_EXPORT_cstr(jbsb, ",");

    if (session->ipProtocol) {
        if (ARKIME_SESSION_IS_v4(session)) {
            arkime_ip4tostr(ARKIME_V6_TO_V4(session->addr1), ipsrc, sizeof(ipsrc));
            arkime_ip4tostr(ARKIME_V6_TO_V4(session->addr2), ipdst, sizeof(ipdst));
        } else {
            inet_ntop(AF_INET6, &session->addr1, ipsrc, sizeof(ipsrc));
            inet_ntop(AF_INET6, &session->addr2, ipdst, sizeof(ipdst));
        }

        ArkimeGeoInfo_t geo1, geo2;

        arkime_db_geo_lookup6(session, session->addr1, &geo1);
        arkime_db_geo_lookup6(session, session->addr2, &geo2);

        BSB_EXPORT_cstr(jbsb, "\"source\":{\"ip\":\"");
        BSB_EXPORT_ptr(jbsb, ipsrc, strlen(ipsrc));
        BSB_EXPORT_cstr(jbsb, "\",\"port\":");
        arkime_bsb_export_uint(&jbsb, session->port1);
        BSB_EXPORT_cstr(jbsb, ",\"bytes\":");
        arkime_bsb_export_uint(&jbsb, session->bytes[0]);
        BSB_EXPORT_cstr(jbsb, ",\"packets\":");
        arkime_bsb_export_uint(&jbsb, session->packets[0]);
        BSB_EXPORT_cstr(jbsb, ",");

        if (geo1.country || geo1.region || geo1.city) {
            BSB_EXPORT_cstr(jbsb, "\"geo\":{");
            if (geo1.country)
                BSB_EXPORT_sprintf(jbsb, "\"country_iso_code\":\"%.*s\",", geo1.countryLen, geo1.country);

            if (geo1.region) {
                BSB_EXPORT_sprintf(jbsb, "\"region_iso_code\":\"%.*s\",", geo1.regionLen, geo1.region);
            }
            if (geo1.city) {
                BSB_EXPORT_cstr(jbsb, "\"city_name\":\"");
                arkime_db_js0n_str_unquoted(&jbsb, (uint8_t *)geo1.city, geo1.cityLen, TRUE);
                BSB_EXPORT_cstr(jbsb, "\",");
            }
            BSB_EXPORT_rewind(jbsb, 1); // Remove last comma
            BSB_EXPORT_cstr(jbsb, "},");
        }

        if (geo1.asn) {
            BSB_EXPORT_cstr(jbsb, "\"as\":{\"number\":");
            arkime_bsb_export_uint(&jbsb, geo1.asNum);
            BSB_EXPORT_cstr(jbsb, ",\"full\":\"AS");
            arkime_bsb_export_uint(&jbsb, geo1.asNum);
            BSB_EXPORT_cstr(jbsb, " ");
            arkime_db_js0n_str_unquoted(&jbsb, (uint8_t *)geo1.asn, geo1.asnLen, TRUE);
            BSB_EXPORT_cstr(jbsb, "\",\"organization\":{\"name\":\"");
            arkime_db_js0n_str_unquoted(&jbsb, (uint8_t *)geo1.asn, geo1.asnLen, TRUE);
            BSB_EXPORT_cstr(jbsb, "\"}},");
        }

        if (session->fields[mac1Field]) {
            SAVE_FIELD_STR_HASH(mac1Field, ARKIME_FIELD_FLAG_ECS_CNT);
        }

        BSB_EXPORT_rewind(jbsb, 1); // Remove last comma
        BSB_EXPORT_cstr(jbsb, "},"); // Close source

        BSB_EXPORT_cstr(jbsb, "\"destination\":{\"ip\":\"");
        BSB_EXPORT_ptr(jbsb, ipdst, strlen(ipdst));
        BSB_EXPORT_cstr(jbsb, "\",\"port\":");
        arkime_bsb_export_uint(&jbsb, session->port2);
        BSB_EXPORT_cstr(jbsb, ",\"bytes\":");
        arkime_bsb_export_uint(&jbsb, session->bytes[1]);
        BSB_EXPORT_cstr(jbsb, ",\"packets\":");
        arkime_bsb_export_uint(&jbsb, session->packets[1]);
        BSB_EXPORT_cstr(jbsb, ",");

        if (geo2.country || geo2.region || geo2.city) {
            BSB_EXPORT_cstr(jbsb, "\"geo\":{");
            if (geo2.country)
                BSB_EXPORT_sprintf(jbsb, "\"country_iso_code\":\"%.*s\",", geo2.countryLen, geo2.country);

            if (geo2.region) {
                BSB_EXPORT_sprintf(jbsb, "\"region_iso_code\":\"%.*s\",", geo2.regionLen, geo2.region);
            }
            if (geo2.city) {
                BSB_EXPORT_cstr(jbsb, "\"city_name\":\"");
                arkime_db_js0n_str_unquoted(&jbsb, (uint8_t *)geo2.city, geo2.cityLen, TRUE);
                BSB_EXPORT_cstr(jbsb, "\",");
            }
            BSB_EXPORT_rewind(jbsb, 1); // Remove last comma
            BSB_EXPORT_cstr(jbsb, "},");
        }

        if (geo2.asn) {
            BSB_EXPORT_cstr(jbsb, "\"as\":{\"number\":");
            arkime_bsb_export_uint(&jbsb, geo2.asNum);
            BSB_EXPORT_cstr(jbsb, ",\"full\":\"AS");
            arkime_bsb_export_uint(&jbsb, geo2.asNum);
            BSB_EXPORT_cstr(jbsb, " ");
            arkime_db_js0n_str_unquoted(&jbsb, (uint8_t *)geo2.asn, geo2.asnLen, TRUE);
            BSB_EXPORT_cstr(jbsb, "\",\"organization\":{\"name\":\"");
            arkime_db_js0n_str_unquoted(&jbsb, (uint8_t *)geo2.asn, geo2.asnLen, TRUE);
            BSB_EXPORT_cstr(jbsb, "\"}},");
        }

        if (session->fields[mac2Field]) {
            SAVE_FIELD_STR_HASH(mac2Field, ARKIME_FIELD_FLAG_ECS_CNT);
        }

        BSB_EXPORT_rewind(jbsb, 1); // Remove last comma
        BSB_EXPORT_cstr(jbsb, "},"); // Close destination

        if (geo1.rir)
            BSB_EXPORT_sprintf(jbsb, "\"srcRIR\":\"%s\",", geo1.rir);

        if (geo2.rir)
            BSB_EXPORT_sprintf(jbsb, "\"dstRIR\":\"%s\",", geo2.rir);
    } else {/* ipProtocol */
        BSB_EXPORT_cstr(jbsb, "\"source\":{\"bytes\":");
        arkime_bsb_export_uint(&jbsb, session->bytes[0]);
        BSB_EXPORT_cstr(jbsb, ",\"packets\":");
        arkime_bsb_export_uint(&jbsb, session->packets[0]);
        BSB_EXPORT_cstr(jbsb, ",");

        if (session->fields[mac1Field]) {
            SAVE_FIELD_STR_HASH(mac1Field, ARKIME_FIELD_FLAG_ECS_CNT);
        }

        BSB_EXPORT_rewind(jbsb, 1); // Remove last comma
        BSB_EXPORT_cstr(jbsb, "},"); // Close source

        BSB_EXPORT_cstr(jbsb, "\"destination\":{\"bytes\":");
        arkime_bsb_export_uint(&jbsb, session->bytes[1]);
        BSB_EXPORT_cstr(jbsb, ",\"packets\":");
        arkime_bsb_export_uint(&jbsb, session->packets[1]);
        BSB_EXPORT_cstr(jbsb, ",");

        if (session->fields[mac2Field]) {
            SAVE_FIELD_STR_HASH(mac2Field, ARKIME_FIELD_FLAG_ECS_CNT);
        }

        BSB_EXPORT_rewind(jbsb, 1); // Remove last comma
        BSB_EXPORT_cstr(jbsb, "},"); // Close destination
    }

    BSB_EXPORT_cstr(jbsb, "\"network\":{\"packets\":");
    arkime_bsb_export_uint(&jbsb, session->packets[0] + session->packets[1]);
    BSB_EXPORT_cstr(jbsb, ",\"bytes\":");
    arkime_bsb_export_uint(&jbsb, session->bytes[0] + session->bytes[1]);

    const uint32_t mflags = mProtocols[session->mProtocol].flags;
    if (mflags & ARKIME_MPROTOCOL_FLAG_COMMUNITYID_ICMP) {
        char *communityId = arkime_db_community_id_icmp(session);
        BSB_EXPORT_sprintf(jbsb, ",\"community_id\":\"1:%s\"", communityId);
        g_free(communityId);
    } else if (mflags & ARKIME_MPROTOCOL_FLAG_COMMUNITYID) {
        char *communityId = arkime_db_community_id(session);
        BSB_EXPORT_sprintf(jbsb, ",\"community_id\":\"1:%s\"", communityId);
        g_free(communityId);
    }

    if (session->fields[vlanField] && config.fields[vlanField]->type == ARKIME_FIELD_TYPE_INT_ARRAY_UNIQUE) {
        BSB_EXPORT_cstr(jbsb, ",\"vlan\":{");
        BSB_EXPORT_cstr(jbsb, "\"id-cnt\":");
        arkime_bsb_export_uint(&jbsb, session->fields[vlanField]->iarray->len);
        BSB_EXPORT_cstr(jbsb, ",");
        BSB_EXPORT_sprintf(jbsb, "\"id\":[");
        for (uint32_t i = 0; i < session->fields[vlanField]->iarray->len; i++) {
            arkime_bsb_export_uint(&jbsb, g_array_index(session->fields[vlanField]->iarray, uint32_t, i));
            BSB_EXPORT_u08(jbsb, ',');
        }
        BSB_EXPORT_rewind(jbsb, 1); // Remove last comma
        BSB_EXPORT_cstr(jbsb, "]");
        BSB_EXPORT_cstr(jbsb, "}"); /* vlan */
    }
    BSB_EXPORT_cstr(jbsb, "},"); /* network */


    BSB_EXPORT_cstr(jbsb, "\"client\":{\"bytes\":");
    arkime_bsb_export_uint(&jbsb, session->databytes[0]);
    BSB_EXPORT_cstr(jbsb, "},");
    BSB_EXPORT_cstr(jbsb, "\"server\":{\"bytes\":");
    arkime_bsb_export_uint(&jbsb, session->databytes[1]);
    BSB_EXPORT_cstr(jbsb, "},");

    BSB_EXPORT_sprintf(jbsb,
                       "\"totDataBytes\":%" PRIu64 ","
                       "\"segmentCnt\":%u,"
                       "\"node\":\"%s\",",
                       session->databytes[0] + session->databytes[1],
                       session->segments,
                       config.nodeName);

    if (session->rootId) {
        BSB_EXPORT_sprintf(jbsb, "\"rootId\":\"%s\",", session->rootId);
    }
    BSB_EXPORT_cstr(jbsb, "\"packetPos\":[");
    if (config.gapPacketPos) {
        /* Very simple gap encoding, with a gap the same as previous gap represented as 0.
         * Negative numbers, and numbers after the negative number are not encoded.
         * This should reduce the saved size by over 50%.
         * Future work of switching to binary varint with base64 might help more.
         */
        int64_t last = 0;
        int64_t lastgap = 0;
        for (uint32_t i = 0; i < session->filePosArray->len; i++) {
            if (i != 0)
                BSB_EXPORT_u08(jbsb, ',');
            int64_t fpos = (int64_t)g_array_index(session->filePosArray, int64_t, i);
            if (fpos < 0) {
                last = 0;
                lastgap = 0;
                arkime_bsb_export_int(&jbsb, fpos);
            } else {
                if (fpos - last == lastgap) {
                    BSB_EXPORT_u08(jbsb, '0');
                } else {
                    lastgap = fpos - last;
                    arkime_bsb_export_int(&jbsb, lastgap);
                }
                last = fpos;
            }
        }
    } else {
        // Do NOT remove this, S3 and others use this
        for (uint32_t i = 0; i < session->filePosArray->len; i++) {
            if (i != 0)
                BSB_EXPORT_u08(jbsb, ',');
            arkime_bsb_export_int(&jbsb, g_array_index(session->filePosArray, int64_t, i));
        }
    }
    BSB_EXPORT_cstr(jbsb, "],");

    if (config.enablePacketLen) {
        BSB_EXPORT_cstr(jbsb, "\"packetLen\":[");
        for (uint32_t i = 0; i < session->fileLenArray->len; i++) {
            if (i != 0)
                BSB_EXPORT_u08(jbsb, ',');
            arkime_bsb_export_uint(&jbsb, g_array_index(session->fileLenArray, uint16_t, i));
        }
        BSB_EXPORT_cstr(jbsb, "],");
    }

    BSB_EXPORT_cstr(jbsb, "\"fileId\":[");
    for (uint32_t i = 0; i < session->fileNumArray->len; i++) {
        if (i != 0)
            BSB_EXPORT_u08(jbsb, ',');
        arkime_bsb_export_uint(&jbsb, g_array_index(session->fileNumArray, uint32_t, i));
    }
    BSB_EXPORT_cstr(jbsb, "],");

    if (ecsEventProvider && ecsEventDataset) {
        BSB_EXPORT_sprintf(jbsb, "\"event\":{\"provider\":\"%s\", \"dataset\":\"%s\"},", ecsEventProvider, ecsEventDataset);
    } else if (ecsEventProvider) {
        BSB_EXPORT_sprintf(jbsb, "\"event\":{\"provider\":\"%s\"},", ecsEventProvider);
    } else if (ecsEventDataset) {
        BSB_EXPORT_sprintf(jbsb, "\"event\":{\"dataset\":\"%s\"},", ecsEventDataset);
    }

    int inGroupNum = 0;
    for (int sortedFieldsIndexPos = 0; sortedFieldsIndexPos < dbInfo[thread].sortedFieldsIndexCnt; sortedFieldsIndexPos++) {
        const int pos = dbInfo[thread].sortedFieldsIndex[sortedFieldsIndexPos];
        if (pos >= session->maxFields || !session->fields[pos])
            continue;

        const ArkimeFieldInfo_t *fieldInfo = config.fields[pos];
        const int flags = fieldInfo->flags;
        if (flags & (ARKIME_FIELD_FLAG_DISABLED | ARKIME_FIELD_FLAG_NOSAVE))
            continue;

        // A linked field over the limit would cause another mid save with every new value, so don't keep it
        const int freeField = final || ((flags & ARKIME_FIELD_FLAG_LINKED_SESSIONS) == 0) || session->fields[pos]->jsonSize > ARKIME_FIELD_MAX_JSON_SIZE;

        if (inGroupNum != fieldInfo->dbGroupNum) {
            if (inGroupNum != 0) {
                BSB_EXPORT_rewind(jbsb, 1); // Remove last comma
                BSB_EXPORT_cstr(jbsb, "},");
            }
            inGroupNum = fieldInfo->dbGroupNum;

            if (inGroupNum) {
                arkime_db_export_name(&jbsb, fieldInfo->dbGroup, fieldInfo->dbGroupLen);
                BSB_EXPORT_cstr(jbsb, "\":{");
            }
        }

        switch (fieldInfo->type) {
        case ARKIME_FIELD_TYPE_INT:
            SAVE_FIELD_NAME(fieldInfo, "\":");
            arkime_bsb_export_int(&jbsb, session->fields[pos]->i);
            BSB_EXPORT_u08(jbsb, ',');
            break;
        case ARKIME_FIELD_TYPE_STR:
            SAVE_FIELD_NAME(fieldInfo, "\":");
            arkime_db_js0n_str(&jbsb,
                               (uint8_t *)session->fields[pos]->str,
                               flags & ARKIME_FIELD_FLAG_FORCE_UTF8);
            BSB_EXPORT_u08(jbsb, ',');
            if (tokensFieldKey[pos]) {
                SAVE_FIELD_TOKENS_BEGIN(pos);
                arkime_db_export_tokens_str(&jbsb, session->fields[pos]->str);
                SAVE_FIELD_TOKENS_END();
            }
            if (freeField) {
                g_free(session->fields[pos]->str);
            }
            break;
        case ARKIME_FIELD_TYPE_FLOAT:
            SAVE_FIELD_NAME(fieldInfo, "\":");
            BSB_EXPORT_sprintf(jbsb, "%f", session->fields[pos]->f);
            BSB_EXPORT_u08(jbsb, ',');
            break;
        case ARKIME_FIELD_TYPE_INT_ARRAY:
        case ARKIME_FIELD_TYPE_INT_ARRAY_UNIQUE:
            if (flags & ARKIME_FIELD_FLAG_CNT) {
                SAVE_FIELD_CNT(fieldInfo, "Cnt\":", session->fields[pos]->iarray->len);
            }
            SAVE_FIELD_NAME(fieldInfo, "\":[");
            for (uint32_t i = 0; i < session->fields[pos]->iarray->len; i++) {
                arkime_bsb_export_uint(&jbsb, g_array_index(session->fields[pos]->iarray, uint32_t, i));
                BSB_EXPORT_u08(jbsb, ',');
            }
            BSB_EXPORT_rewind(jbsb, 1); // Remove last comma
            BSB_EXPORT_cstr(jbsb, "],");
            if (freeField) {
                g_array_free(session->fields[pos]->iarray, TRUE);
            }
            break;
        case ARKIME_FIELD_TYPE_STR_ARRAY:
            if (flags & ARKIME_FIELD_FLAG_CNT) {
                SAVE_FIELD_CNT(fieldInfo, "Cnt\":", session->fields[pos]->sarray->len);
            }
            SAVE_FIELD_NAME(fieldInfo, "\":[");
            for (uint32_t i = 0; i < session->fields[pos]->sarray->len; i++) {
                arkime_db_js0n_str(&jbsb,
                                   g_ptr_array_index(session->fields[pos]->sarray, i),
                                   flags & ARKIME_FIELD_FLAG_FORCE_UTF8);
                BSB_EXPORT_u08(jbsb, ',');
            }
            BSB_EXPORT_rewind(jbsb, 1); // Remove last comma
            BSB_EXPORT_cstr(jbsb, "],");
            if (freeField) {
                g_ptr_array_free(session->fields[pos]->sarray, TRUE);
            }
            break;
        case ARKIME_FIELD_TYPE_STR_HASH:
            SAVE_FIELD_STR_HASH(pos, flags);
            if (tokensFieldKey[pos]) {
                SAVE_FIELD_TOKENS_BEGIN(pos);
                ArkimeStringHashStd_t *shash = session->fields[pos]->shash;
                ArkimeString_t        *hstring;
                HASH_FORALL2(s_, *shash, hstring) {
                    arkime_db_export_tokens_str(&jbsb, hstring->str);
                }
                SAVE_FIELD_TOKENS_END();
            }
            if (freeField) {
                ArkimeStringHashStd_t *shash = session->fields[pos]->shash;
                ArkimeString_t        *hstring;
                HASH_FORALL_POP_HEAD2(s_, *shash, hstring) {
                    g_free(hstring->str);
                    ARKIME_TYPE_FREE(ArkimeString_t, hstring);
                }
                ARKIME_TYPE_FREE(ArkimeStringHashStd_t, shash);
            }
            break;
        case ARKIME_FIELD_TYPE_STR_GHASH:
            ghash = session->fields[pos]->ghash;
            if (flags & ARKIME_FIELD_FLAG_CNT) {
                SAVE_FIELD_CNT(fieldInfo, "Cnt\":", g_hash_table_size(ghash));
            }
            SAVE_FIELD_NAME(fieldInfo, "\":[");
            g_hash_table_iter_init(&iter, ghash);
            while (g_hash_table_iter_next(&iter, &ikey, NULL)) {
                arkime_db_js0n_str(&jbsb, ikey, flags & ARKIME_FIELD_FLAG_FORCE_UTF8);
                BSB_EXPORT_u08(jbsb, ',');
            }
            BSB_EXPORT_rewind(jbsb, 1); // Remove last comma
            BSB_EXPORT_cstr(jbsb, "],");

            if (tokensFieldKey[pos]) {
                SAVE_FIELD_TOKENS_BEGIN(pos);
                g_hash_table_iter_init(&iter, ghash);
                while (g_hash_table_iter_next(&iter, &ikey, NULL)) {
                    arkime_db_export_tokens_str(&jbsb, ikey);
                }
                SAVE_FIELD_TOKENS_END();
            }

            if (freeField) {
                g_hash_table_destroy(ghash);
            }
            break;
        case ARKIME_FIELD_TYPE_INT_HASH:
            ihash = session->fields[pos]->ihash;
            if (flags & ARKIME_FIELD_FLAG_CNT) {
                SAVE_FIELD_CNT(fieldInfo, "Cnt\":", HASH_COUNT(i_, *ihash));
            }
            SAVE_FIELD_NAME(fieldInfo, "\":[");
            HASH_FORALL2(i_, *ihash, hint) {
                arkime_bsb_export_uint(&jbsb, hint->i_hash);
                BSB_EXPORT_u08(jbsb, ',');
            }
            if (freeField) {
                HASH_FORALL_POP_HEAD2(i_, *ihash, hint) {
                    ARKIME_TYPE_FREE(ArkimeInt_t, hint);
                }
                ARKIME_TYPE_FREE(ArkimeIntHashStd_t, ihash);
            }
            BSB_EXPORT_rewind(jbsb, 1); // Remove last comma
            BSB_EXPORT_cstr(jbsb, "],");
            break;
        case ARKIME_FIELD_TYPE_INT_GHASH:
            ghash = session->fields[pos]->ghash;
            if (flags & ARKIME_FIELD_FLAG_CNT) {
                SAVE_FIELD_CNT(fieldInfo, "Cnt\":", g_hash_table_size(ghash));
            }
            SAVE_FIELD_NAME(fieldInfo, "\":[");
            g_hash_table_iter_init(&iter, ghash);
            while (g_hash_table_iter_next(&iter, &ikey, NULL)) {
                arkime_bsb_export_uint(&jbsb, (unsigned int)(long)ikey);
                BSB_EXPORT_u08(jbsb, ',');
            }

            if (freeField) {
                g_hash_table_destroy(ghash);
            }
            BSB_EXPORT_rewind(jbsb, 1); // Remove last comma
            BSB_EXPORT_cstr(jbsb, "],");
            break;
        case ARKIME_FIELD_TYPE_FLOAT_ARRAY:
            if (flags & ARKIME_FIELD_FLAG_CNT) {
                SAVE_FIELD_CNT(fieldInfo, "Cnt\":", session->fields[pos]->farray->len);
            }
            SAVE_FIELD_NAME(fieldInfo, "\":[");
            for (uint32_t i = 0; i < session->fields[pos]->farray->len; i++) {
                BSB_EXPORT_sprintf(jbsb, "%f", g_array_index(session->fields[pos]->farray, float, i));
                BSB_EXPORT_u08(jbsb, ',');
            }
            BSB_EXPORT_rewind(jbsb, 1); // Remove last comma
            BSB_EXPORT_cstr(jbsb, "],");
            if (freeField) {
                g_array_free(session->fields[pos]->farray, TRUE);
            }
            break;
        case ARKIME_FIELD_TYPE_FLOAT_GHASH:
            ghash = session->fields[pos]->ghash;
            if (flags & ARKIME_FIELD_FLAG_CNT) {
                SAVE_FIELD_CNT(fieldInfo, "Cnt\":", g_hash_table_size(ghash));
            }
            SAVE_FIELD_NAME(fieldInfo, "\":[");
            g_hash_table_iter_init(&iter, ghash);
            while (g_hash_table_iter_next(&iter, &ikey, NULL)) {
                BSB_EXPORT_sprintf(jbsb, "%f", POINTER_TO_FLOAT(ikey));
                BSB_EXPORT_u08(jbsb, ',');
            }

            if (freeField) {
                g_hash_table_destroy(ghash);
            }
            BSB_EXPORT_rewind(jbsb, 1); // Remove last comma
            BSB_EXPORT_cstr(jbsb, "],");
            break;
        case ARKIME_FIELD_TYPE_IP: {
            ArkimeGeoInfo_t       geo;

            ikey = session->fields[pos]->ip;
            arkime_db_geo_lookup6(session, *(struct in6_addr *)ikey, &geo);
            if (geo.country) {
                BSB_EXPORT_sprintf(jbsb, "\"%.*sGEO\":\"%.*s\",", fieldInfo->dbFieldLen - 2, fieldInfo->dbField, geo.countryLen, geo.country);
            }

            if (geo.asn) {
                BSB_EXPORT_sprintf(jbsb, "\"%.*sASN\":\"AS%u ", fieldInfo->dbFieldLen - 2, fieldInfo->dbField, geo.asNum);
                arkime_db_js0n_str_unquoted(&jbsb, (uint8_t *)geo.asn, geo.asnLen, TRUE);
                BSB_EXPORT_cstr(jbsb, "\",");
            }

            /*if (asStr) {
                BSB_EXPORT_sprintf(jbsb, "\"as\":{\"number\":%u,\"full\":\"AS%u ", asNum, asNum);
                arkime_db_js0n_str_unquoted(&jbsb, (uint8_t *)asStr, asLen, TRUE);
                BSB_EXPORT_cstr(jbsb, "\",\"organization\":{\"name\":\"");
                arkime_db_js0n_str_unquoted(&jbsb, (uint8_t *)asStr, asLen, TRUE);
                BSB_EXPORT_cstr(jbsb, "\"}},");
            }*/

            if (geo.rir) {
                BSB_EXPORT_sprintf(jbsb, "\"%.*sRIR\":\"%s\",", fieldInfo->dbFieldLen - 2, fieldInfo->dbField, geo.rir);
            }

            if (IN6_IS_ADDR_V4MAPPED((struct in6_addr *)ikey)) {
                arkime_ip4tostr(ARKIME_V6_TO_V4(*(struct in6_addr *)ikey), ipsrc, sizeof(ipsrc));
            } else {
                inet_ntop(AF_INET6, ikey, ipsrc, sizeof(ipsrc));
            }
            SAVE_FIELD_NAME(fieldInfo, "\":\"");
            BSB_EXPORT_ptr(jbsb, ipsrc, strlen(ipsrc));
            BSB_EXPORT_cstr(jbsb, "\",");

            if (freeField) {
                g_free(session->fields[pos]->ip);
            }
            break;
        }
        case ARKIME_FIELD_TYPE_IP_GHASH: {
            ghash = session->fields[pos]->ghash;
            if (flags & ARKIME_FIELD_FLAG_CNT) {
                SAVE_FIELD_CNT(fieldInfo, "Cnt\":", g_hash_table_size(ghash));
            }

            ArkimeGeoInfo_t       geos[MAX_IPS];
            uint32_t              cnt = 0;

            SAVE_FIELD_NAME(fieldInfo, "\":[");
            g_hash_table_iter_init(&iter, ghash);
            while (cnt < MAX_IPS && g_hash_table_iter_next(&iter, &ikey, NULL)) {
                arkime_db_geo_lookup6(session, *(struct in6_addr *)ikey, &geos[cnt]);

                if (IN6_IS_ADDR_V4MAPPED((struct in6_addr *)ikey)) {
                    arkime_ip4tostr(ARKIME_V6_TO_V4(*(struct in6_addr *)ikey), ipsrc, sizeof(ipsrc));
                } else {
                    inet_ntop(AF_INET6, ikey, ipsrc, sizeof(ipsrc));
                }

                BSB_EXPORT_sprintf(jbsb, "\"%s\",", ipsrc);
                cnt++;
            }
            BSB_EXPORT_rewind(jbsb, 1); // Remove last comma
            BSB_EXPORT_cstr(jbsb, "],");

            BSB_EXPORT_sprintf(jbsb, "\"%.*sGEO\":[", fieldInfo->dbFieldLen - 2, fieldInfo->dbField);
            for (uint32_t i = 0; i < cnt; i++) {
                if (geos[i].country) {
                    BSB_EXPORT_sprintf(jbsb, "\"%.*s\",", geos[i].countryLen, geos[i].country);
                } else {
                    BSB_EXPORT_cstr(jbsb, "\"---\",");
                }
            }
            BSB_EXPORT_rewind(jbsb, 1); // Remove last comma
            BSB_EXPORT_cstr(jbsb, "],");

            BSB_EXPORT_sprintf(jbsb, "\"%.*sASN\":[", fieldInfo->dbFieldLen - 2, fieldInfo->dbField);
            for (uint32_t i = 0; i < cnt; i++) {
                if (geos[i].asn) {
                    BSB_EXPORT_cstr(jbsb, "\"AS");
                    arkime_bsb_export_uint(&jbsb, geos[i].asNum);
                    BSB_EXPORT_cstr(jbsb, " ");
                    arkime_db_js0n_str_unquoted(&jbsb, (uint8_t *)geos[i].asn, geos[i].asnLen, TRUE);
                    BSB_EXPORT_cstr(jbsb, "\",");

                } else {
                    BSB_EXPORT_cstr(jbsb, "\"---\",");
                }
            }
            BSB_EXPORT_rewind(jbsb, 1); // Remove last comma
            BSB_EXPORT_cstr(jbsb, "],");

            BSB_EXPORT_sprintf(jbsb, "\"%.*sRIR\":[", fieldInfo->dbFieldLen - 2, fieldInfo->dbField);
            for (uint32_t i = 0; i < cnt; i++) {
                if (geos[i].rir) {
                    BSB_EXPORT_sprintf(jbsb, "\"%s\",", geos[i].rir);
                } else {
                    BSB_EXPORT_cstr(jbsb, "\"\",");
                }
            }
            BSB_EXPORT_rewind(jbsb, 1); // Remove last comma
            BSB_EXPORT_cstr(jbsb, "],");

            if (freeField) {
                g_hash_table_destroy(ghash);
            }

            break;
        }
        case ARKIME_FIELD_TYPE_OBJECT: {
            ArkimeFieldObjectHashStd_t *ohash = session->fields[pos]->ohash;
            ArkimeFieldObjectSaveFunc saveCB = fieldInfo->object_save;
            ArkimeFieldObjectFreeFunc freeCB = fieldInfo->object_free;

            SAVE_FIELD_CNT(fieldInfo, "Cnt\":", HASH_COUNT(o_, *ohash));
            SAVE_FIELD_NAME(fieldInfo, "\":[");

            ArkimeFieldObject_t *object;

            HASH_FORALL_POP_HEAD2(o_, *ohash, object) {
                saveCB(&jbsb, object, session);
                freeCB(object);
                BSB_EXPORT_u08(jbsb, ',');
            }
            ARKIME_TYPE_FREE(ArkimeFieldObjectHashStd_t, ohash);

            BSB_EXPORT_rewind(jbsb, 1); // Remove last comma
            BSB_EXPORT_cstr(jbsb, "],");
        }
        break;
        } /* switch */
        if (freeField) {
            ARKIME_TYPE_FREE(ArkimeField_t, session->fields[pos]);
            session->fields[pos] = 0;
        }
    }

    if (inGroupNum) {
        BSB_EXPORT_rewind(jbsb, 1); // Remove last comma
        BSB_EXPORT_cstr(jbsb, "},");
    }

    BSB_EXPORT_rewind(jbsb, 1); // Remove last comma
    BSB_EXPORT_cstr(jbsb, "}\n");

    if (BSB_IS_ERROR(jbsb)) {
        LOG("ERROR - Ran out of memory creating DB record supposed to be %u", jsonSize);
        jbsb = savedBsb; // Drop this record, keep the previously buffered ones valid
        dbInfo[thread].cnt--;
        goto cleanup;
    }

    ARKIME_THREAD_INCR_NUM(arkimeCounters.totalSessionBytes, (int)(BSB_WORK_PTR(jbsb) - dataPtr));

    if (config.noSPI) {
        BSB_INIT(jbsb, dbInfo[thread].json, BSB_SIZE(jbsb));
        goto cleanup;
    }

    if (jsonSize < (uint32_t)(BSB_WORK_PTR(jbsb) - startPtr)) {
        LOG_RATE(30, "WARNING - %s BIGGER than expected json %u %d\n", id, jsonSize, (int)(BSB_WORK_PTR(jbsb) - startPtr));
        if (config.debug)
            LOG("Data:\n%.*s\n", (int)(BSB_WORK_PTR(jbsb) - startPtr), startPtr);
    }
cleanup:
    dbInfo[thread].bsb = jbsb;
    ARKIME_UNLOCK(dbInfo[thread].lock);
}
/******************************************************************************/
#define NUMBER_OF_STATS 4
/******************************************************************************/
#if defined(__APPLE__) && defined(__MACH__)
LOCAL uint64_t arkime_db_memory_size()
{
    struct rusage usage;
    getrusage(RUSAGE_SELF, &usage);
    return usage.ru_maxrss;
}
#elif  defined(__linux__)
LOCAL uint64_t arkime_db_memory_size()
{
    int fd = open("/proc/self/statm", O_RDONLY, 0);
    if (fd == -1)
        return 0;

    char buf[1024];
    int len = read(fd, buf, sizeof(buf) - 1);
    close(fd);

    if (len < 0) {
        LOG("/proc/self/statm read failed - %s", strerror(errno));
        return 0;
    }

    if (len <= 10) {
        LOG("/proc/self/statm file too small - %d '%.*s'", len, len, buf);

        return 0;
    }

    buf[len] = 0;

    uint64_t size = 0;
    if (sscanf(buf, "%" SCNu64, &size) != 1) {
        LOG("/proc/self/statm parse failed - %d '%.*s'", len, len, buf);
        return 0;
    }

    if (size == 0) {
        LOG("/proc/self/statm size 0 - %d '%.*s'", len, len, buf);
    }

    return getpagesize() * size;
}
#else
LOCAL uint64_t arkime_db_memory_size()
{
    struct rusage usage;
    getrusage(RUSAGE_SELF, &usage);
    return usage.ru_maxrss * 1024UL;
}
#endif

/******************************************************************************/
/* The memory this process may use: a cgroup limit when there is one, since in a
 * container that is what we actually get and the machine's total is the host's,
 * which can be far larger. 0 when it can't be worked out.
 */
uint64_t arkime_memory_total()
{
    static uint64_t total;

    if (total)
        return total;

#ifdef __linux__
    LOCAL const char *limitFiles[] = {
        "/sys/fs/cgroup/memory.max",                  // cgroup v2
        "/sys/fs/cgroup/memory/memory.limit_in_bytes" // cgroup v1
    };

    for (unsigned int i = 0; i < sizeof(limitFiles) / sizeof(limitFiles[0]) && total == 0; i++) {
        FILE *fp = fopen(limitFiles[i], "r");
        if (!fp)
            continue;

        char buf[64];
        if (fgets(buf, sizeof(buf), fp)) {
            uint64_t limit;
            // v2 says "max" and v1 a huge sentinel when there is no limit
            if (sscanf(buf, "%" SCNu64, &limit) == 1 && limit > 0 && limit < (1ULL << 62))
                total = limit;
        }
        fclose(fp);
    }
#endif

    if (total == 0) {
        const long pages = sysconf(_SC_PHYS_PAGES);
        const long pageSize = sysconf(_SC_PAGESIZE);
        if (pages > 0 && pageSize > 0)
            total = (uint64_t)pages * (uint64_t)pageSize;
    }

    return total;
}
/******************************************************************************/
void arkime_db_memory_info(int refresh, uint64_t *memBytes, float *memPercent)
{
    static uint64_t mem;
    if (refresh || mem == 0) {
        mem = arkime_db_memory_size();
    }
    if (memPercent) {
        const uint64_t memMax = arkime_memory_total();
        *memPercent = memMax ? mem / (double)memMax * 100.0 : 0.0;
    }
    if (memBytes)
        *memBytes = mem;
}

/******************************************************************************/
LOCAL uint64_t arkime_db_used_space()
{
    if (config.pcapDirTemplate)
        return 0;

    uint64_t   spaceB = 0;
    static int nodeNameLen = 0;

    if (nodeNameLen == 0) {
        nodeNameLen = strlen(config.nodeName);
    }

    for (int i = 0; config.pcapDir[i]; i++) {
        DIR *dir = opendir(config.pcapDir[i]);
        if (!dir) {
            continue;
        }
        int dfd = dirfd(dir);

        struct dirent *entry;
        while ((entry = readdir(dir))) {
            // Skip hidden files/directories
            if (entry->d_name[0] == '.')
                continue;
            int len = strlen(entry->d_name);
            if (len < nodeNameLen || memcmp(entry->d_name, config.nodeName, nodeNameLen) != 0) {
                continue;
            }

            struct stat sb;
            if (fstatat(dfd, entry->d_name, &sb, 0) == 0) {
                spaceB += sb.st_size;
            }
        }
        closedir(dir);
    }
    return spaceB / (1000 * 1000);
}
/******************************************************************************/
LOCAL void arkime_db_update_stats(int n, gboolean sync)
{
    static uint64_t       lastPackets[NUMBER_OF_STATS];
    static uint64_t       lastBytes[NUMBER_OF_STATS];
    static uint64_t       lastWrittenBytes[NUMBER_OF_STATS];
    static uint64_t       lastUnwrittenBytes[NUMBER_OF_STATS];
    static uint64_t       lastSessions[NUMBER_OF_STATS];
    static uint64_t       lastSessionBytes[NUMBER_OF_STATS];
    static uint64_t       lastDropped[NUMBER_OF_STATS];
    static uint64_t       lastFragsDropped[NUMBER_OF_STATS];
    static uint64_t       lastOverloadDropped[NUMBER_OF_STATS];
    static uint64_t       lastESDropped[NUMBER_OF_STATS];
    static uint64_t       lastDupDropped[NUMBER_OF_STATS];
    static struct rusage  lastUsage[NUMBER_OF_STATS];
    static struct timeval lastTime[NUMBER_OF_STATS];
    static const int      intervals[NUMBER_OF_STATS] = {1, 5, 60, 600};
    static uint64_t       lastUsedSpaceM = 0;
    uint64_t              freeSpaceM = 0;
    uint64_t              totalSpaceM = 0;

    char *json = arkime_http_get_buffer(ARKIME_HTTP_BUFFER_SIZE);
    struct timeval currentTime;

    gettimeofday(&currentTime, NULL);

    if (lastPackets[n] == 0) {
        lastTime[n] = startTime;
    }

    if (n == 1 || lastUsedSpaceM == 0) {
        lastUsedSpaceM = arkime_db_used_space();
    }

    uint64_t overloadDropped = arkime_packet_dropped_overload();
    uint64_t totalDropped    = arkime_packet_dropped_packets();
    uint64_t fragsDropped    = arkime_packet_dropped_frags();
    uint64_t dupDropped      = arkimeCounters.packetStats[ARKIME_PACKET_DUPLICATE_DROPPED];
    uint64_t esDropped       = sessionsDb->dropped ? sessionsDb->dropped() : 0;
    uint64_t totalBytes      = arkime_packet_total_bytes();
    uint64_t writtenBytes    = arkime_packet_written_bytes();
    uint64_t unwrittenBytes  = arkime_packet_unwritten_bytes();

    // If totalDropped/overloadDropped/dupDropped wrapped we pretend no drops this time
    if (unlikely(totalDropped < lastDropped[n])) {
        lastDropped[n] = totalDropped;
    }

    if (unlikely(overloadDropped < lastOverloadDropped[n])) {
        lastOverloadDropped[n] = overloadDropped;
    }

    if (unlikely(dupDropped < lastDupDropped[n])) {
        lastDupDropped[n] = dupDropped;
    }

    for (int i = 0; config.pcapDir[i]; i++) {
        struct statvfs vfs;
        if (statvfs(config.pcapDir[i], &vfs) != 0)
            continue;
        freeSpaceM += (uint64_t)((vfs.f_frsize / 1000.0) * (vfs.f_bavail / 1000.0));
        totalSpaceM += (uint64_t)((vfs.f_frsize / 1000.0) * (vfs.f_blocks / 1000.0));
    }

    if (totalSpaceM == 0) {
        // Prevents some divide by Zero problems later
        totalSpaceM = 1;
    }

    const uint64_t cursec = currentTime.tv_sec;
    uint64_t diffms = (currentTime.tv_sec - lastTime[n].tv_sec) * 1000 + ((int64_t)currentTime.tv_usec - (int64_t)lastTime[n].tv_usec) / 1000;

    // Prevent FPE
    if (diffms == 0)
        diffms = 1;

    struct rusage usage;
    getrusage(RUSAGE_SELF, &usage);

    uint64_t diffusage = (usage.ru_utime.tv_sec - lastUsage[n].ru_utime.tv_sec) * 1000 + ((int64_t)usage.ru_utime.tv_usec - (int64_t)lastUsage[n].ru_utime.tv_usec) / 1000 +
                         (usage.ru_stime.tv_sec - lastUsage[n].ru_stime.tv_sec) * 1000 + ((int64_t)usage.ru_stime.tv_usec - (int64_t)lastUsage[n].ru_stime.tv_usec) / 1000;

    uint64_t memBytes;
    float    memPercent;

    arkime_db_memory_info(n == 0, &memBytes, &memPercent);

    // The stats doc still reports the old 6 buckets, everything that isn't one of
    // the named mProtocols is other. The counts aren't sampled atomically, so the
    // named ones can add up to more than the total.
    const int tcpCount  = arkime_session_watch_count(mProtocolTcp);
    const int udpCount  = arkime_session_watch_count(mProtocolUdp);
    const int icmpCount = arkime_session_watch_count(mProtocolIcmp) +
                          arkime_session_watch_count(mProtocolIcmpv6);
    const int sctpCount = arkime_session_watch_count(mProtocolSctp);
    const int espCount  = arkime_session_watch_count(mProtocolEsp);
    const int otherCount = MAX(0, arkime_session_watch_count(-1) - (tcpCount + udpCount + icmpCount + sctpCount + espCount));

#ifndef __SANITIZE_ADDRESS__
    if (config.maxMemPercentage != 100 && memPercent > config.maxMemPercentage) {
        LOG("Aborting, max memory percentage reached: %.2f > %u", memPercent, config.maxMemPercentage);
        fflush(stdout);
        fflush(stderr);
        kill(getpid(), SIGSEGV);
    }
#endif

    int json_len = arkime_snprintf_len(json, ARKIME_HTTP_BUFFER_SIZE,
                                       "{"
                                       "\"ver\": \"%s\","
                                       "\"nodeName\": \"%s\","
                                       "\"hostname\": \"%s\","
                                       "\"interval\": %d,"
                                       "\"currentTime\": %" PRIu64 ","
                                       "\"usedSpaceM\": %" PRIu64 ","
                                       "\"freeSpaceM\": %" PRIu64 ","
                                       "\"freeSpaceP\": %.2f,"
                                       "\"monitoring\": %u,"
                                       "\"memory\": %" PRIu64 ","
                                       "\"memoryP\": %.2f,"
                                       "\"cpu\": %" PRIu64 ","
                                       "\"diskQueue\": %u,"
                                       "\"esQueue\": %u,"
                                       "\"packetQueue\": %u,"
                                       "\"fragsQueue\": %u,"
                                       "\"frags\": %u,"
                                       "\"needSave\": %u,"
                                       "\"closeQueue\": %u,"
                                       "\"tcpSessions\": %u,"
                                       "\"udpSessions\": %u,"
                                       "\"icmpSessions\": %u,"
                                       "\"sctpSessions\": %u,"
                                       "\"espSessions\": %u,"
                                       "\"otherSessions\": %u,"
                                       "\"deltaPackets\": %" PRIu64 ","
                                       "\"deltaBytes\": %" PRIu64 ","
                                       "\"deltaWrittenBytes\": %" PRIu64 ","
                                       "\"deltaUnwrittenBytes\": %" PRIu64 ","
                                       "\"deltaSessions\": %" PRIu64 ","
                                       "\"deltaSessionBytes\": %" PRIu64 ","
                                       "\"deltaDropped\": %" PRIu64 ","
                                       "\"deltaFragsDropped\": %" PRIu64 ","
                                       "\"deltaOverloadDropped\": %" PRIu64 ","
                                       "\"deltaESDropped\": %" PRIu64 ","
                                       "\"deltaDupDropped\": %" PRIu64 ","
                                       "\"esHealthMS\": %" PRIu64 ","
                                       "\"deltaMS\": %" PRIu64 ","
                                       "\"startTime\": %" PRIu64
                                       "}",
                                       VERSION,
                                       config.nodeName,
                                       config.hostName,
                                       intervals[n],
                                       cursec,
                                       lastUsedSpaceM,
                                       freeSpaceM,
                                       freeSpaceM * 100.0 / totalSpaceM,
                                       arkime_session_monitoring(),
                                       memBytes,
                                       memPercent,
                                       diffusage * 10000 / diffms,
                                       arkime_writer_queue_length ? arkime_writer_queue_length() : 0,
                                       arkime_db_queue_length(),
                                       arkime_packet_outstanding(),
                                       arkime_packet_frags_outstanding(),
                                       arkime_packet_frags_size(),
                                       arkime_session_need_save_outstanding(),
                                       arkime_session_close_outstanding(),
                                       tcpCount,
                                       udpCount,
                                       icmpCount,
                                       sctpCount,
                                       espCount,
                                       otherCount,
                                       (arkimeCounters.totalPackets - lastPackets[n]),
                                       (totalBytes - lastBytes[n]),
                                       (writtenBytes - lastWrittenBytes[n]),
                                       (unwrittenBytes - lastUnwrittenBytes[n]),
                                       (arkimeCounters.totalSessions - lastSessions[n]),
                                       (arkimeCounters.totalSessionBytes - lastSessionBytes[n]),
                                       (totalDropped - lastDropped[n]),
                                       (fragsDropped - lastFragsDropped[n]),
                                       (overloadDropped - lastOverloadDropped[n]),
                                       (esDropped - lastESDropped[n]),
                                       (dupDropped - lastDupDropped[n]),
                                       sessionsDb->health_ms ? sessionsDb->health_ms() : 0,
                                       diffms,
                                       (uint64_t)startTime.tv_sec);

    lastTime[n]            = currentTime;
    lastBytes[n]           = totalBytes;
    lastWrittenBytes[n]    = writtenBytes;
    lastUnwrittenBytes[n]  = unwrittenBytes;
    lastPackets[n]         = arkimeCounters.totalPackets;
    lastSessions[n]        = arkimeCounters.totalSessions;
    lastSessionBytes[n]    = arkimeCounters.totalSessionBytes;
    lastDropped[n]         = totalDropped;
    lastFragsDropped[n]    = fragsDropped;
    lastOverloadDropped[n] = overloadDropped;
    lastESDropped[n]       = esDropped;
    lastDupDropped[n]      = dupDropped;
    lastUsage[n]           = usage;

    if (n == 0) {
        // Droppable if the current time isn't first 2 seconds of each minute
        clusterDb->put_stats(json, json_len, sync, (cursec % 60) >= 2 ? ARKIME_HTTP_PRIORITY_DROPPABLE : ARKIME_HTTP_PRIORITY_BEST);
    } else {
        char id[200];
        snprintf(id, sizeof(id), "%s-%d-%d", config.nodeName, (int)(currentTime.tv_sec / intervals[n]) % 1440, intervals[n]);
        clusterDb->put("dstats", id, json, json_len, FALSE, ARKIME_HTTP_PRIORITY_DROPPABLE);
    }
    arkime_http_free_buffer(json);
}
/******************************************************************************/
// Runs on main thread
LOCAL gboolean arkime_db_flush_gfunc(gpointer user_data)
{
    struct timeval  currentTime;

    gettimeofday(&currentTime, NULL);

    for (int thread = 0; thread < config.packetThreads; thread++) {
        ARKIME_LOCK(dbInfo[thread].lock);
        if (dbInfo[thread].json && BSB_LENGTH(dbInfo[thread].bsb) > 0 &&
            ((currentTime.tv_sec - dbInfo[thread].lastSave) >= config.dbFlushTimeout || user_data == GINT_TO_POINTER(1))) {

            char   *json = dbInfo[thread].json;
            int     len = BSB_LENGTH(dbInfo[thread].bsb);

            dbInfo[thread].json = 0;
            dbInfo[thread].lastSave = currentTime.tv_sec;
            ARKIME_UNLOCK(dbInfo[thread].lock);
            // Unlock and then send buffer
            sendBulkFunc(json, len);
        } else {
            ARKIME_UNLOCK(dbInfo[thread].lock);
        }
    }

    return G_SOURCE_CONTINUE;
}
/******************************************************************************/
LOCAL void arkime_db_fn_seq_cb(uint32_t newSeq, gpointer UNUSED(uw))
{
    ARKIME_LOCK(nextFileNum);
    nextFileNum = newSeq;
    ARKIME_UNLOCK(nextFileNum);
}
/******************************************************************************/
LOCAL void arkime_db_load_file_num()
{
    if (!config.pcapReadOffline) {
        /* If doing a live file create a file number now */
        char key[200];
        snprintf(key, sizeof(key), "fn-%s", config.nodeName);
        nextFileNum = clusterDb->sequence_sync(key);
    }
}
/******************************************************************************/
// Modified From https://github.com/phaag/nfdump/blob/master/bin/flist.c
// Copyright (c) 2014, Peter Haag
LOCAL void arkime_db_mkpath(char *path)
{
    struct stat sb;
    char *slash = path;
    int done = 0;

    while (!done) {
        slash += strspn(slash, "/");
        slash += strcspn(slash, "/");

        done = (*slash == '\0');
        *slash = '\0';

        if (stat(path, &sb)) {
            if (config.debug) {
                LOG("mkdir(%s)", path);
            }
            if (errno != ENOENT || (mkdir(path, S_IRUSR | S_IWUSR | S_IXUSR | S_IRGRP | S_IWGRP | S_IXGRP) && errno != EEXIST)) {
                LOGEXIT("ERROR - mkdir() error for '%s': %s\n", path, strerror(errno));
            }
        } else if (!S_ISDIR(sb.st_mode)) {
            LOGEXIT("ERROR - Path '%s': %s ", path, strerror(ENOTDIR));
        }

        if (!done)
            *slash = '/';
    }
}
/******************************************************************************/
/* For var args: field, value
 * field=="indexFilename", value has #NUM# replaced with outputId
 * field starts with #, and value is NOT ARKIME_VAR_ARG_INT_SKIP, output ', ${field+1}: ${value}'
 * value starts with { or [, and value is NOT ARKIME_VAR_ARG_STR_SKIP, output ', ${field}:${value}'
 * value is NOT ARKIME_VAR_ARG_STR_SKIP, output ', ${field}:"${value}"'
 */
char *arkime_db_create_file_full(const struct timeval *firstPacket, const char *name, uint64_t size, int locked, uint32_t *id, ...)
{
    char               key[200];
    uint32_t           num;
    char               filename[1024];
    char              *json = arkime_http_get_buffer(ARKIME_HTTP_BUFFER_SIZE);
    BSB                jbsb;
    const uint64_t     fp = firstPacket->tv_sec;

    BSB_INIT(jbsb, json, ARKIME_HTTP_BUFFER_SIZE);

    ARKIME_LOCK(nextFileNum);
    snprintf(key, sizeof(key), "fn-%s", config.nodeName);
    if (nextFileNum == 0) {
        /* If doing an offline file OR the last async call hasn't returned, just get a sync filenum */
        num = clusterDb->sequence_sync(key);
    } else {
        /* If doing a live file, use current file num and schedule the next one */
        num = nextFileNum;
        nextFileNum = 0; /* Don't reuse number */
        clusterDb->sequence(key, arkime_db_fn_seq_cb, 0);
    }


    char numstr[100];
    snprintf(numstr, sizeof(numstr), "%u", num);

    if (name && name[0] != '.') {
        char *name1 = g_regex_replace_literal(numRegex, name, -1, 0, numstr, 0, NULL);
        name = g_regex_replace_literal(numHexRegex, name1, -1, 0, (char *)arkime_char_to_hexstr[num % 256], 0, NULL);
        g_free(name1);

        BSB_EXPORT_sprintf(jbsb, "{\"num\":%u, \"name\":", num);
        arkime_db_js0n_str(&jbsb, (uint8_t *)name, TRUE);
        BSB_EXPORT_sprintf(jbsb, ", \"first\":%" PRIu64 ", \"node\":\"%s\", \"filesize\":%" PRIu64 ", \"locked\":%d", fp, config.nodeName, size, locked);
    } else {

        // Free-space algorithms pick the directory for this file now;
        // round robin keeps the historical behavior of rotating afterwards
        gboolean roundRobin = FALSE;
        if (strcmp(config.pcapDirAlgorithm, "max-free-percent") == 0) {
            // Select the pcapDir with the highest percentage of free space

            double maxFreeSpacePercent = 0;
            for (int i = 0; config.pcapDir[i]; i++) {
                struct statvfs vfs;
                if (statvfs(config.pcapDir[i], &vfs) != 0 || vfs.f_blocks == 0)
                    continue;
                if (config.debug)
                    LOG("%s has %0.2f%% free", config.pcapDir[i], 100 * ((double)vfs.f_bavail / (double)vfs.f_blocks));

                if ((double)vfs.f_bavail / (double)vfs.f_blocks >= maxFreeSpacePercent) {
                    maxFreeSpacePercent = (double)vfs.f_bavail / (double)vfs.f_blocks;
                    config.pcapDirPos = i;
                }
            }
            if (config.debug)
                LOG("%s has the highest percentage of available disk space", config.pcapDir[config.pcapDirPos]);
        } else if (strcmp(config.pcapDirAlgorithm, "max-free-bytes") == 0) {
            // Select the pcapDir with the most bytes free

            uint64_t maxFreeSpaceBytes   = 0;
            for (int i = 0; config.pcapDir[i]; i++) {
                struct statvfs vfs;
                if (statvfs(config.pcapDir[i], &vfs) != 0)
                    continue;
                if (config.debug)
                    LOG("%s has %" PRIu64 " megabytes available", config.pcapDir[i], (uint64_t)vfs.f_bavail * (uint64_t)vfs.f_frsize / (1000 * 1000));
                if ((uint64_t)vfs.f_bavail * (uint64_t)vfs.f_frsize >= maxFreeSpaceBytes) {
                    maxFreeSpaceBytes = (uint64_t)vfs.f_bavail * (uint64_t)vfs.f_frsize;
                    config.pcapDirPos = i;
                }
            }
            if (config.debug)
                LOG("%s has the most available space", config.pcapDir[config.pcapDirPos]);
        } else {
            roundRobin = TRUE;
        }

        int flen = strlen(config.pcapDir[config.pcapDirPos]);
        if (flen >= (int)sizeof(filename) - 1) {
            LOGEXIT("ERROR - pcapDir '%s' string length is too large", config.pcapDir[config.pcapDirPos]);
        }

        g_strlcpy(filename, config.pcapDir[config.pcapDirPos], sizeof(filename));

        struct tm tmp;
        localtime_r(&firstPacket->tv_sec, &tmp);

        if (config.pcapDirTemplate) {
            int tlen;

            // pcapDirTemplate must start with /, checked in config.c
            if (filename[flen - 1] == '/')
                flen--;

            if ((tlen = strftime(filename + flen, sizeof(filename) - flen - 1, config.pcapDirTemplate, &tmp)) == 0) {
                LOGEXIT("ERROR - Couldn't form filename: %s %s", config.pcapDir[config.pcapDirPos], config.pcapDirTemplate);
            }
            flen += tlen;
        }

        if (roundRobin) {
            // Rotate to the next pcapDir for the next file
            config.pcapDirPos++;
            if (!config.pcapDir[config.pcapDirPos])
                config.pcapDirPos = 0;
        }

        if (filename[flen - 1] == '/') {
            flen--;
        }

        struct stat sb;
        if (stat(filename, &sb)) {
            arkime_db_mkpath(filename);
        }

        if (!name) {
            name = ".pcap";
        }

        snprintf(filename + flen, sizeof(filename) - flen, "/%s-%02d%02d%02d-%08u%s", config.nodeName, tmp.tm_year % 100, tmp.tm_mon + 1, tmp.tm_mday, num, name);
        name = 0;

        BSB_EXPORT_sprintf(jbsb, "{\"num\":%u, \"name\":", num);
        arkime_db_js0n_str(&jbsb, (uint8_t *)filename, TRUE);
        BSB_EXPORT_sprintf(jbsb, ", \"first\":%" PRIu64 ", \"node\":\"%s\", \"locked\":%d", fp, config.nodeName, locked);
    }

    va_list  args;
    va_start(args, id);
    while (1) {
        const char *field = va_arg(args, char *);
        if (!field)
            break;

        const char *value = va_arg(args, char *);
        if (!value)
            break;


        if (field[0] == '#') {
            if (value == ARKIME_VAR_ARG_INT_SKIP)
                continue;
            BSB_EXPORT_sprintf(jbsb, ", \"%s\": ", field + 1);
        } else {
            if (value == ARKIME_VAR_ARG_STR_SKIP)
                continue;
            BSB_EXPORT_sprintf(jbsb, ", \"%s\": ", field);
        }

        // HACK: But need num as we create this
        if (strcmp(field, "indexFilename") == 0) {
            char *value1 = g_regex_replace_literal(numRegex, value, -1, 0, numstr, 0, NULL);
            arkime_db_js0n_str(&jbsb, (uint8_t *)value1, TRUE);
            g_free(value1);
        } else if (field[0] == '#') {
            BSB_EXPORT_sprintf(jbsb, "%ld", (long)value);
        } else if (*value == '{' || *value == '[') {
            BSB_EXPORT_sprintf(jbsb, "%s", value);
        } else {
            arkime_db_js0n_str(&jbsb, (uint8_t *)value, TRUE);
        }
    }
    va_end(args);

    struct timeval currentTime;
    gettimeofday(&currentTime, NULL);

    BSB_EXPORT_sprintf(jbsb,
                       ", \"startTimestamp\":%" PRIu64,
                       ((uint64_t)currentTime.tv_sec) * 1000 + ((uint64_t)currentTime.tv_usec) / 1000);

    BSB_EXPORT_sprintf(jbsb,
                       ", \"firstTimestamp\":%" PRIu64,
                       ((uint64_t)firstPacket->tv_sec) * 1000 + ((uint64_t)firstPacket->tv_usec) / 1000);

    BSB_EXPORT_u08(jbsb, '}');

    snprintf(key, sizeof(key), "%s-%u", config.nodeName, num);
    if (config.logFileCreation)
        LOG("Creating file %u with id >%s< using >%.*s<", num, key, (int)BSB_LENGTH(jbsb), json);

    clusterDb->put("files", key, json, BSB_LENGTH(jbsb), FALSE, ARKIME_HTTP_PRIORITY_BEST);
    arkime_http_free_buffer(json);

    ARKIME_UNLOCK(nextFileNum);

    *id = num;

    if (name)
        return (char *)name;

    return g_strdup(filename);
}
/******************************************************************************/
LOCAL void arkime_db_free_mmdb(MMDB_s *geo)
{
    MMDB_close(geo);
    free(geo);
}
/******************************************************************************/
LOCAL void arkime_db_load_geo_country(const char *name)
{
    MMDB_s  *country = malloc(sizeof(MMDB_s));
    int status = MMDB_open(name, MMDB_MODE_MMAP, country);
    if (MMDB_SUCCESS != status) {
        CONFIGEXIT("Couldn't initialize Country file %s error %s", name, MMDB_strerror(status));
    }

    if (geoCountry) {
        LOG("Loading new version of country file");
        arkime_free_later(geoCountry, (GDestroyNotify) arkime_db_free_mmdb);
    }

    if (strncmp(country->metadata.database_type, "ipinfo", 6) == 0) {
        // ipinfo bundles location and asn in one file with its own field layout
        geoCountryIsCity = TRUE;
        static const char *ipinfoCountryPath[] = {"country_code", NULL};
        static const char *ipinfoRegionPath[]  = {"region_code", NULL};
        static const char *ipinfoCityPath[]    = {"city", NULL};
        geoCountryPath = ipinfoCountryPath;
        geoRegionPath  = ipinfoRegionPath;
        geoCityPath    = ipinfoCityPath;

        geoCountryHasASN = TRUE;
        static const char *ipinfoASNNumPath[] = {"asn", NULL};
        static const char *ipinfoASNOrgPath[] = {"as_name", NULL};
        geoASNNumPath = ipinfoASNNumPath;
        geoASNOrgPath = ipinfoASNOrgPath;
    } else if (strncmp(country->metadata.database_type, "GeoOpen", 7) == 0) {
        // GeoOpen-Country-ASN stores the asn data (as strings) inside the country file
        geoCountryIsCity = FALSE;
        static const char *geoOpenCountryPath[] = {"country", "iso_code", NULL};
        static const char *geoOpenRegionPath[]  = {};
        static const char *geoOpenCityPath[]    = {};
        geoCountryPath = geoOpenCountryPath;
        geoRegionPath  = geoOpenRegionPath;
        geoCityPath    = geoOpenCityPath;

        geoCountryHasASN = strstr(country->metadata.database_type, "ASN") != 0;
        static const char *geoOpenASNNumPath[] = {"country", "AutonomousSystemNumber", NULL};
        static const char *geoOpenASNOrgPath[] = {"country", "AutonomousSystemOrganization", NULL};
        geoASNNumPath = geoOpenASNNumPath;
        geoASNOrgPath = geoOpenASNOrgPath;
    } else {
        // Maxmind GeoLite2/GeoIP2 Country or City
        geoCountryIsCity = strstr(country->metadata.database_type, "City") != 0;
        geoCountryHasASN = FALSE;
        static const char *maxmindCountryPath[] = {"country", "iso_code", NULL};
        static const char *maxmindRegionPath[]  = {"subdivisions", "0", "iso_code", NULL};
        static const char *maxmindCityPath[]    = {"city", "names", "en", NULL};
        geoCountryPath = maxmindCountryPath;
        geoRegionPath  = maxmindRegionPath;
        geoCityPath    = maxmindCityPath;
    }

    geoCountry = country;
}
/******************************************************************************/
LOCAL void arkime_db_load_geo_asn(const char *name)
{
    MMDB_s  *asn = malloc(sizeof(MMDB_s));
    int status = MMDB_open(name, MMDB_MODE_MMAP, asn);
    if (MMDB_SUCCESS != status) {
        CONFIGEXIT("Couldn't initialize ASN file %s error %s", name, MMDB_strerror(status));
    }
    if (geoASN) {
        LOG("Loading new version of asn file");
        arkime_free_later(geoASN, (GDestroyNotify) arkime_db_free_mmdb);
    }

    static const char *maxmindASNNumPath[] = {"autonomous_system_number", NULL};
    static const char *maxmindASNOrgPath[] = {"autonomous_system_organization", NULL};
    geoASNNumPath = maxmindASNNumPath;
    geoASNOrgPath = maxmindASNOrgPath;

    geoASN = asn;
}
/******************************************************************************/
// RIR names are saved without escaping, so only allow up to 32 letters, numbers, spaces, - and _
gboolean arkime_db_valid_rir(const char *rir)
{
    int len = 0;
    for (; rir[len]; len++) {
        if (len >= 32 || (!g_ascii_isalnum(rir[len]) && rir[len] != '-' && rir[len] != '_' && rir[len] != ' '))
            return FALSE;
    }
    return len > 0;
}
/******************************************************************************/
LOCAL void arkime_db_load_rir(const char *name)
{
    FILE *fp;
    char line[1000];
    int bad = 0;
    if (!(fp = fopen(name, "r"))) {
        CONFIGEXIT("Couldn't open RIR from %s", name);
    }

    while (fgets(line, sizeof(line), fp)) {
        int cnt = 0, quote = 0, num = 0;
        const char *start;
        char *ptr;

        for (start = ptr = line; *ptr != 0; ptr++) {
            if (*ptr == '"') {
                quote = !quote;
                continue;
            }

            if (quote || *ptr != ',')
                continue;

            // We have comma outside of quotes
            *ptr = 0;
            if (cnt == 0) {
                num = atoi(start);
                if (num < 0 || num > 255)
                    break;
            } else if (*start && cnt == 3) {
                gchar **parts = g_strsplit(start, ".", 0);
                if (parts[0] && parts[1] && *parts[1]) {
                    if (arkime_db_valid_rir(parts[1])) {
                        if (rirs[num])
                            arkime_free_later(rirs[num], g_free);
                        rirs[num] = g_ascii_strup(parts[1], -1);
                    } else {
                        bad++;
                    }
                }
                g_strfreev(parts);

                break;
            }

            cnt++;
            start = ptr + 1;
        }
    }
    fclose(fp);

    if (bad)
        LOG("WARNING - Ignored %d lines with an invalid RIR name in %s", bad, name);
}
/******************************************************************************/
LOCAL void arkime_db_free_oui(patricia_tree_t *oui)
{
    Destroy_Patricia(oui, g_free);
}
/******************************************************************************/
LOCAL void arkime_db_load_oui(const char *name)
{
    if (ouiTree)
        LOG("Loading new version of oui file");

    // Load the data
    patricia_tree_t *oui = New_Patricia(48); // 48 - Ethernet Size
    FILE *fp;
    char line[2000];
    if (!(fp = fopen(name, "r"))) {
        printf("Couldn't open OUI from %s", name);
        exit(1);
    }

    while (fgets(line, sizeof(line), fp)) {
        char *hash = strchr(line, '#');
        if (hash)
            *hash = 0;

        // Trim
        int len = strlen(line);
        if (len < 4) continue;
        while (len > 0 && isspace(line[len - 1]))
            len--;
        line[len] = 0;

        // Break into pieces
        gchar **parts = g_strsplit(line, "\t", 0);
        if (!parts[0] || !parts[1]) {
            CONFIGEXIT("OUI file %s bad line '%s'", name, line);
        }

        const char *str = NULL;
        if (parts[2]) {
            if (parts[2][0])
                str = parts[2];
            else if (parts[3]) // The file sometimes has 2 tabs in a row :(
                str = parts[3];
        } else {
            str = parts[1];
        }

        // Remove separators and get bitlen
        int i, j = 0, bitlen = 24;
        for (i = 0; parts[0][i]; i++) {
            if (parts[0][i] == ':' || parts[0][i] == '-' || parts[0][i] == '.')
                continue;
            if (parts[0][i] == '/') {
                bitlen = atoi(parts[0] + i + 1);
                break;
            }

            parts[0][j] = parts[0][i];
            j++;
        }
        parts[0][j] = 0;

        // Convert to binary
        uint8_t buf[16];
        len = strlen(parts[0]);
        for (i = 0, j = 0; i < len && j < 8; i += 2, j++) {
            buf[j] = arkime_hex_to_char[(uint8_t)parts[0][i]][(uint8_t)parts[0][i + 1]];
        }

        // Create node
        prefix_t       *prefix;
        patricia_node_t *node;

        prefix = New_Prefix2(AF_INET6, buf, bitlen, NULL);
        node = patricia_lookup(oui, prefix);
        Deref_Prefix(prefix);
        node->data = g_strdup(str);

        g_strfreev(parts);
    }
    fclose(fp);

    // Save old tree to free later and flip to new tree
    if (ouiTree)
        arkime_free_later(ouiTree, (GDestroyNotify) arkime_db_free_oui);
    ouiTree = oui;
}
/******************************************************************************/
void arkime_db_oui_lookup(int field, ArkimeSession_t *session, const uint8_t *mac)
{
    const patricia_node_t *node;

    if (!ouiTree)
        return;

    if ((node = patricia_search_best3(ouiTree, mac, 48)) == NULL)
        return;

    arkime_field_string_add(field, session, node->data, -1, TRUE);
}
/******************************************************************************/
LOCAL void arkime_db_load_fields()
{
    if (!clusterDb->each("fields", arkime_field_define_json))
        LOGEXIT("ERROR - Couldn't load the fields, the database might be down or not initialized");
}
/******************************************************************************/
// Every row of a cluster db table, FALSE when it couldn't be read
gboolean arkime_db_cluster_each(const char *table, ArkimeDbRow_cb func)
{
    return clusterDb->each(table, func);
}
/******************************************************************************/
// The same without waiting: func gets every row and then done is called, on the thread
// the db answers on and maybe before this returns
void arkime_db_cluster_each_async(const char *table, ArkimeDbRow_cb func, ArkimeDbEachDone_cb done, gpointer uw)
{
    if (clusterDb->each_async) {
        clusterDb->each_async(table, func, done, uw);
        return;
    }
    done(clusterDb->each(table, func), uw);
}
/******************************************************************************/
// The system ip shortcuts with these names, FALSE when they couldn't be read
gboolean arkime_db_cluster_shortcuts(char **names, gboolean full, ArkimeDbShortcut_cb func, gpointer uw)
{
    if (!clusterDb->shortcuts) {
        LOG("WARNING - This dbUrl can't hold ip shortcuts, $internal is the private address ranges and other $shortcuts match nothing");
        return FALSE;
    }
    return clusterDb->shortcuts(names, full, func, uw);
}
/******************************************************************************/
void arkime_db_cluster_shortcuts_async(char **names, gboolean full, ArkimeDbShortcut_cb func, ArkimeDbEachDone_cb done, gpointer uw)
{
    if (clusterDb->shortcuts_async) {
        clusterDb->shortcuts_async(names, full, func, done, uw);
        return;
    }
    done(clusterDb->shortcuts ? clusterDb->shortcuts(names, full, func, uw) : FALSE, uw);
}
/******************************************************************************/
// One doc in a cluster db table, the json is copied
void arkime_db_cluster_put(const char *table, const char *id, const char *json, int len)
{
    clusterDb->put(table, id, json, len, FALSE, ARKIME_HTTP_PRIORITY_NORMAL);
}
/******************************************************************************/
void arkime_db_cluster_update(const char *table, const char *id, const char *json, int len)
{
    clusterDb->update(table, id, json, len, ARKIME_HTTP_PRIORITY_NORMAL);
}
/******************************************************************************/
// Only allow raw JSON of the form ["name","name2"] or [], like the aliases and category arrays
LOCAL gboolean arkime_db_field_names_array(const char *value)
{
    if (*value++ != '[')
        return FALSE;

    while (*value == ' ')
        value++;
    if (*value == ']')
        return value[1] == 0;

    while (1) {
        while (*value == ' ')
            value++;
        if (*value++ != '"')
            return FALSE;
        const char *start = value;
        while (g_ascii_isalnum(*value) || *value == '.' || *value == '_' || *value == '-' || *value == '@')
            value++;
        if (value == start || *value++ != '"')
            return FALSE;
        while (*value == ' ')
            value++;
        if (*value == ']')
            return value[1] == 0;
        if (*value++ != ',')
            return FALSE;
    }
}
/******************************************************************************/
// Is the value already the body of a JSON string, no bare quotes or control chars and only valid escapes
LOCAL gboolean arkime_db_field_json_string_body(const char *value)
{
    for (; *value; value++) {
        if (*value == '"' || (uint8_t)(*value) < 0x20)
            return FALSE;
        if (*value != '\\')
            continue;
        value++;
        if (*value == 'u') {
            for (int i = 1; i <= 4; i++) {
                if (!g_ascii_isxdigit(value[i]))
                    return FALSE;
            }
            value += 4;
        } else if (!*value || !strchr("\"\\/bfnrt", *value)) {
            return FALSE;
        }
    }
    return TRUE;
}
/******************************************************************************/
// Field definitions can come from WISE, so escape everything except simple name arrays
LOCAL void arkime_db_field_kv(BSB *bsb, const char *key, const char *value)
{
    BSB_EXPORT_sprintf(*bsb, "\"%s\": ", key);
    if (!value) {
        BSB_EXPORT_cstr(*bsb, "\"\"");
    } else if (arkime_db_field_names_array(value)) {
        BSB_EXPORT_ptr(*bsb, value, strlen(value));
    } else if (strcmp(key, "regex") == 0 && arkime_db_field_json_string_body(value)) {
        // Plugins have always passed regex already JSON escaped
        BSB_EXPORT_u08(*bsb, '"');
        BSB_EXPORT_ptr(*bsb, value, strlen(value));
        BSB_EXPORT_u08(*bsb, '"');
    } else {
        arkime_db_js0n_str(bsb, (uint8_t *)value, TRUE);
    }
}
/******************************************************************************/
void arkime_db_add_field(const char *group, const char *kind, const char *expression, const char *friendlyName, const char *dbField, const char *help, int haveap, va_list ap)
{
    BSB  docBSB;
    BSB *bsb = &docBSB;
    BSB_INIT(docBSB, arkime_http_get_buffer(ARKIME_HTTP_BUFFER_SIZE), ARKIME_HTTP_BUFFER_SIZE);

    BSB_EXPORT_u08(*bsb, '{');
    arkime_db_field_kv(bsb, "friendlyName", friendlyName);
    BSB_EXPORT_cstr(*bsb, ", ");
    arkime_db_field_kv(bsb, "group", group);
    BSB_EXPORT_cstr(*bsb, ", ");
    arkime_db_field_kv(bsb, "help", help);
    BSB_EXPORT_cstr(*bsb, ", ");
    arkime_db_field_kv(bsb, "dbField2", dbField);
    BSB_EXPORT_cstr(*bsb, ", ");
    arkime_db_field_kv(bsb, "type", kind);

    if (haveap) {
        while (1) {
            const char *field = va_arg(ap, char *);
            if (!field)
                break;

            const char *value = va_arg(ap, char *);
            if (!value)
                break;

            BSB_EXPORT_cstr(*bsb, ", ");
            arkime_db_field_kv(bsb, field, value);
        }
    }

    BSB_EXPORT_u08(docBSB, '}');
    clusterDb->put("fields", expression, (char *)docBSB.buf, BSB_LENGTH(docBSB), FALSE, ARKIME_HTTP_PRIORITY_BEST);
    arkime_http_free_buffer(docBSB.buf);
}
/******************************************************************************/
void arkime_db_delete_field(const char *expression)
{
    clusterDb->del("fields", expression);
}
/******************************************************************************/
void arkime_db_update_field(const char *expression, const char *name, const char *value)
{
    char json[ARKIME_HTTP_BUFFER_SIZE];
    BSB  bsb;
    BSB_INIT(bsb, json, sizeof(json));
    BSB_EXPORT_u08(bsb, '{');
    arkime_db_field_kv(&bsb, name, value);
    BSB_EXPORT_u08(bsb, '}');
    clusterDb->update("fields", expression, json, BSB_LENGTH(bsb), ARKIME_HTTP_PRIORITY_BEST);
}
/******************************************************************************/
void arkime_db_update_file(uint32_t fileid, uint64_t filesize, uint64_t packetsSize, uint32_t packets, const struct timeval *lastPacket, uint32_t sessionsStarted, uint32_t sessionsPresent)
{
    BSB                    jbsb;
    char                  *json = arkime_http_get_buffer(ARKIME_HTTP_BUFFER_SIZE);

    BSB_INIT(jbsb, json, ARKIME_HTTP_BUFFER_SIZE);

    BSB_EXPORT_sprintf(jbsb, "{\"filesize\": %" PRIu64 ", \"packetsSize\": %" PRIu64 ", \"packets\": %u", filesize, packetsSize, packets);

    struct timeval currentTime;
    gettimeofday(&currentTime, NULL);

    BSB_EXPORT_sprintf(jbsb,
                       ", \"finishTimestamp\":%" PRIu64,
                       ((uint64_t)currentTime.tv_sec) * 1000 + ((uint64_t)currentTime.tv_usec) / 1000);

    if (packets > 0 && lastPacket) {
        BSB_EXPORT_sprintf(jbsb,
                           ", \"lastTimestamp\":%" PRIu64,
                           ((uint64_t)lastPacket->tv_sec) * 1000 + ((uint64_t)lastPacket->tv_usec) / 1000);
    }

    BSB_EXPORT_sprintf(jbsb, ", \"sessionsStarted\":%u", sessionsStarted);
    BSB_EXPORT_sprintf(jbsb, ", \"sessionsPresent\":%u", sessionsPresent);

    BSB_EXPORT_u08(jbsb, '}');

    if (config.debug)
        LOG("Updated %s-%u with %.*s", config.nodeName, fileid, (int)BSB_LENGTH(jbsb), json);

    char fid[200];
    snprintf(fid, sizeof(fid), "%s-%u", config.nodeName, fileid);
    clusterDb->update("files", fid, json, BSB_LENGTH(jbsb), ARKIME_HTTP_PRIORITY_DROPPABLE);
    arkime_http_free_buffer(json);
}
/******************************************************************************/
void arkime_db_delete_file(uint32_t fileid)
{
    char fid[200];
    snprintf(fid, sizeof(fid), "%s-%u", config.nodeName, fileid);
    clusterDb->del("files", fid);
}
/******************************************************************************/
gboolean arkime_db_file_exists(const char *filename, uint32_t *outputId)
{
    return clusterDb->file_exists(config.nodeName, filename, outputId);
}
/******************************************************************************/
int arkime_db_can_quit()
{
    for (int thread = 0; thread < config.packetThreads; thread++) {
        // Make sure we can lock, that means a save isn't in progress
        ARKIME_LOCK(dbInfo[thread].lock);
        if (dbInfo[thread].json && BSB_LENGTH(dbInfo[thread].bsb) > 0) {
            ARKIME_UNLOCK(dbInfo[thread].lock);

            arkime_db_flush_gfunc(GINT_TO_POINTER(1));
            if (config.debug)
                LOG("Can't quit, sJson[%d] %u", thread, (uint32_t)BSB_LENGTH(dbInfo[thread].bsb));
            return 1;
        }
        ARKIME_UNLOCK(dbInfo[thread].lock);
    }

    if (arkime_db_queue_length() > 0) {
        if (config.debug)
            LOG("Can't quit, sessions db queue length %d", arkime_db_queue_length());
        return 1;
    }

    if (clusterDb->queue_length() > 0) {
        if (config.debug)
            LOG("Can't quit, clusterDb queue length %d", clusterDb->queue_length());
        return 1;
    }

    return 0;
}
/******************************************************************************/
/* Use a thread for sending the stats instead of main thread so that if http is
 * being slow we still try and send event
 */
LOCAL void *arkime_db_stats_thread(void *UNUSED(threadp))
{
    uint64_t       lastTime[4] = {0, 0, 0, 0};
    struct timeval currentTime;
    const uint64_t times[4] = {2, 5, 60, 600};

    while (1) {
        usleep(500000);
        gettimeofday(&currentTime, NULL);

        if (dbExit)
            break;

        for (int i = 0; i < 4; i++) {
            if (currentTime.tv_sec - lastTime[i] >= times[i]) {
                arkime_db_update_stats(i, 0);
                lastTime[i] = currentTime.tv_sec;
            }
        }
    }
    return NULL;
}
/******************************************************************************/
// The stats doc, STATS_FIELDS in viewer/db.cluster.js. X(field, type, dstats indexed)
#define ARKIME_DB_STATS_FIELDS(X) \
    X("ver", "keyword", 0) X("nodeName", "keyword", ARKIME_DB_INDEXED) X("hostname", "keyword", 0) \
    X("interval", "short", ARKIME_DB_INDEXED) X("currentTime", "date", ARKIME_DB_INDEXED) \
    X("freeSpaceP", "float", 0) X("memoryP", "float", 0) X("usedSpaceM", "long", 0) X("freeSpaceM", "long", 0) \
    X("monitoring", "long", 0) X("memory", "long", 0) X("cpu", "long", 0) X("diskQueue", "long", 0) \
    X("esQueue", "long", 0) X("packetQueue", "long", 0) X("fragsQueue", "long", 0) X("frags", "long", 0) \
    X("needSave", "long", 0) X("closeQueue", "long", 0) X("tcpSessions", "long", 0) X("udpSessions", "long", 0) \
    X("icmpSessions", "long", 0) X("sctpSessions", "long", 0) X("espSessions", "long", 0) \
    X("otherSessions", "long", 0) X("deltaPackets", "long", 0) X("deltaBytes", "long", 0) \
    X("deltaWrittenBytes", "long", 0) X("deltaUnwrittenBytes", "long", 0) X("deltaSessions", "long", 0) \
    X("deltaSessionBytes", "long", 0) X("deltaDropped", "long", 0) X("deltaFragsDropped", "long", 0) \
    X("deltaOverloadDropped", "long", 0) X("deltaESDropped", "long", 0) X("deltaDupDropped", "long", 0) \
    X("esHealthMS", "long", 0) X("deltaMS", "long", 0) X("startTime", "long", 0)

#define ARKIME_DB_STATS_FIELD(f, t, i) {f, t, 0},
#define ARKIME_DB_DSTATS_FIELD(f, t, i) {f, t, i},
LOCAL const ArkimeDbField_t statsFields[] = {ARKIME_DB_STATS_FIELDS(ARKIME_DB_STATS_FIELD) {NULL, NULL, 0}};
LOCAL const ArkimeDbField_t dstatsFields[] = {ARKIME_DB_STATS_FIELDS(ARKIME_DB_DSTATS_FIELD) {NULL, NULL, 0}};
LOCAL const ArkimeDbField_t filesFields[] = {
    {"node", "keyword", ARKIME_DB_INDEXED},
    {"name", "keyword", ARKIME_DB_INDEXED_WILDCARD},
    {"first", "long", ARKIME_DB_INDEXED_SORT},
    {"num", "long", ARKIME_DB_INDEXED_SORT},
    {"locked", "long", ARKIME_DB_INDEXED},
    {NULL, NULL, 0}
};
// The same layout as the viewer's detections collection
LOCAL const ArkimeDbField_t detectionsFields[] = {
    {"arkime.key", "keyword", ARKIME_DB_INDEXED},
    {"rule.id", "keyword", ARKIME_DB_INDEXED},
    {"event.severity", "short", ARKIME_DB_INDEXED},
    {"seen.last", "long", ARKIME_DB_INDEXED_SORT},
    {"seen.updated", "long", ARKIME_DB_INDEXED_SORT},
    {"triage.status", "keyword", ARKIME_DB_INDEXED},
    {NULL, NULL, 0}
};
// The system ip shortcuts the viewer copies from the users db
LOCAL const ArkimeDbField_t lookupsFields[] = {
    {"name", "keyword", ARKIME_DB_INDEXED},
    {"system", "boolean", ARKIME_DB_INDEXED},
    {NULL, NULL, 0}
};
LOCAL const ArkimeDbField_t noFields[] = {{NULL, NULL, 0}};
LOCAL const ArkimeDbTable_t clusterTables[] = {
    {"stats", TRUE, statsFields},
    {"dstats", TRUE, dstatsFields},
    {"files", FALSE, filesFields},
    {"fields", FALSE, noFields},
    {"sequence", FALSE, noFields},
    {"tagger", FALSE, noFields},
    {"detections", FALSE, detectionsFields},
    {"lookups", FALSE, lookupsFields},
    {NULL, FALSE, NULL}
};
/******************************************************************************/
const ArkimeDbTable_t *arkime_db_cluster_tables()
{
    return clusterTables;
}
/******************************************************************************/
// Plugins can register schemes before arkime_db_init
void arkime_db_cluster_register(char *scheme, ArkimeClusterDbInit init)
{
    if (!clusterDbSchemes.size)
        HASH_INIT(s_, clusterDbSchemes, arkime_string_hash, arkime_string_cmp);
    arkime_string_add(&clusterDbSchemes, scheme, init, TRUE);
}
/******************************************************************************/
// Plugins can register schemes before arkime_db_init
void arkime_db_sessions_register(char *scheme, ArkimeSessionsDbInit init)
{
    if (!sessionsDbSchemes.size)
        HASH_INIT(s_, sessionsDbSchemes, arkime_string_hash, arkime_string_cmp);
    arkime_string_add(&sessionsDbSchemes, scheme, init, TRUE);
}
/******************************************************************************/
// The first url's scheme lowercased, no scheme is http
LOCAL char *arkime_db_url_scheme(const char *url)
{
    const char *first = url;
    while (*first == ' ' || *first == ',')
        first++;
    const char *colon = strstr(first, "://");
    return colon && colon < first + strcspn(first, ",") ? g_ascii_strdown(first, colon - first) : g_strdup("http");
}
/******************************************************************************/
// dbUrl or else elasticsearch, it holds everything sessionsDbUrl doesn't
LOCAL char *arkime_db_real_url()
{
    char *url = arkime_config_str(NULL, "dbUrl", NULL);
    if (!url)
        url = arkime_config_str(NULL, "elasticsearch", NULL);
    if (!url) {
        char *sessionsUrl = arkime_config_str(NULL, "sessionsDbUrl", NULL);
        if (sessionsUrl)
            CONFIGEXIT("Set dbUrl, only the sessions db uses sessionsDbUrl");
        url = g_strdup("localhost:9200");
    }
    return url;
}
/******************************************************************************/
// A dryRun never writes, so tests:// that prints the sessions is the only dbUrl it uses
LOCAL char *arkime_db_url()
{
    if (!config.dryRun)
        return arkime_db_real_url();

    char *url = arkime_config_str(NULL, "dbUrl", NULL);
    if (url && g_ascii_strncasecmp(url, "tests://", 8) == 0)
        return url;
    g_free(url);
    return g_strdup(config.testsDb ? "tests://" : "dryrun://");
}
/******************************************************************************/
// The url's scheme, which picks the db, in the lower case form the db's init expects
LOCAL char *arkime_db_url_canonical_scheme(char *url)
{
    char *scheme = arkime_db_url_scheme(url);
    const char *colon = strstr(url, "://");
    if (colon && colon - url == (long)strlen(scheme))
        memcpy(url, scheme, colon - url);
    return scheme;
}
/******************************************************************************/
// sessionsDbUrl or else dbUrl, the first url's scheme picks it
LOCAL void arkime_db_sessions_init()
{
    char *url = config.dryRun ? NULL : arkime_config_str(NULL, "sessionsDbUrl", NULL);
    const char *key = url ? "sessionsDbUrl" : "dbUrl";
    if (!url)
        url = arkime_db_url();

    char *scheme = arkime_db_url_canonical_scheme(url);
    ArkimeString_t *str;
    HASH_FIND(s_, sessionsDbSchemes, scheme, str);
    if (!str)
        CONFIGEXIT("%s scheme '%s' can't hold the sessions db, use Elasticsearch/OpenSearch or ClickHouse%s", key, scheme, strcmp(key, "dbUrl") == 0 ? " or set sessionsDbUrl" : "");
    sessionsDb = ((ArkimeSessionsDbInit)str->uw)(url);
    if (!sessionsDb || !sendBulkFunc)
        CONFIGEXIT("%s scheme '%s' didn't set up sending sessions", key, scheme);
    g_free(scheme);
    g_free(url);
}
/******************************************************************************/
// Sessions waiting to be written
int arkime_db_queue_length()
{
    return sessionsDb && sessionsDb->queue_length ? sessionsDb->queue_length() : 0;
}
/******************************************************************************/
// Every cluster db write waiting, like the fields capture adds at startup
int arkime_db_cluster_queue_length()
{
    return clusterDb && clusterDb->queue_length ? clusterDb->queue_length() : 0;
}
/******************************************************************************/
// Important cluster db writes waiting, like a file create
int arkime_db_queue_length_best()
{
    return clusterDb && clusterDb->queue_length_best ? clusterDb->queue_length_best() : 0;
}
/******************************************************************************/
// Runs on main thread
LOCAL gboolean arkime_db_health_check(gpointer UNUSED(user_data))
{
    sessionsDb->health(FALSE);
    return G_SOURCE_CONTINUE;
}
/******************************************************************************/
// dbUrl, the first url's scheme picks it
LOCAL void arkime_db_cluster_init()
{
    char *url = arkime_db_url();
    char *scheme = arkime_db_url_canonical_scheme(url);

    ArkimeString_t *str;
    HASH_FIND(s_, clusterDbSchemes, scheme, str);
    if (!str)
        CONFIGEXIT("dbUrl scheme '%s' can't hold the cluster db, use Elasticsearch/OpenSearch, postgres://, sqlite:// or a rootPlugins scheme, or set sessionsDbUrl and dbUrl", scheme);
    clusterDb = ((ArkimeClusterDbInit)str->uw)(url);
    g_free(scheme);
    g_free(url);

    // A dry run that still reads the ip shortcuts from the real dbUrl, it writes nothing there
    if (config.dryRun && arkime_config_boolean(NULL, "dryrunShortcuts", FALSE)) {
        url = arkime_db_real_url();
        scheme = arkime_db_url_canonical_scheme(url);
        HASH_FIND(s_, clusterDbSchemes, scheme, str);
        if (!str)
            CONFIGEXIT("dbUrl scheme '%s' can't hold the cluster db", scheme);
        const ArkimeClusterDb_t *real = ((ArkimeClusterDbInit)str->uw)(url);
        LOCAL ArkimeClusterDb_t dryrunClusterDb;
        dryrunClusterDb = *clusterDb;
        dryrunClusterDb.shortcuts = real->shortcuts;
        dryrunClusterDb.shortcuts_async = real->shortcuts_async;
        clusterDb = &dryrunClusterDb;
        g_free(scheme);
        g_free(url);
    }
}
/******************************************************************************/
LOCAL  guint timers[10];
void arkime_db_init()
{
    // A rootPlugins plugin may have registered schemes already
    arkime_db_es_init();
    arkime_db_pg_init();
    arkime_db_sqlite_init();
    arkime_db_ch_init();
    arkime_db_tests_init();

    arkime_db_sessions_init();
    if (sessionsDb->health)
        sessionsDb->health(TRUE);
    arkime_db_cluster_init();
    myPid = getpid() & 0xffff;
    gettimeofday(&startTime, NULL);
    // A sessions db without a schema version writes the current layout
    arkimeDbVersion = ARKIME_MIN_DB_VERSION;
    if (!config.dryRun) {
        if (sessionsDb->check)
            arkimeDbVersion = sessionsDb->check();
        arkime_db_load_file_num();
        arkime_db_load_fields();
    }

    arkime_add_can_quit(arkime_db_can_quit, "DB");

    // Find the first geo file that exists in our list and use that one.
    // If none could be loaded, and setting not blank, print out warning
    struct stat     sb;
    int             i;
    if (config.geoFile && config.geoFile[0]) {
        for (i = 0; config.geoFile[i]; i++) {
            if (stat(config.geoFile[i], &sb) == 0) {
                arkime_config_monitor_file("country file", config.geoFile[i], arkime_db_load_geo_country);
                break;
            }
        }
        if (!config.geoFile[i]) {
            LOG("WARNING - No Geo Country file could be loaded, see https://arkime.com/settings#geolite2country");
        }
    }
    if (config.geoASNFile && config.geoASNFile[0]) {
        for (i = 0; config.geoASNFile[i]; i++) {
            if (stat(config.geoASNFile[i], &sb) == 0) {
                arkime_config_monitor_file("asn file", config.geoASNFile[i], arkime_db_load_geo_asn);
                break;
            }
        }
        if (!config.geoASNFile[i]) {
            LOG("WARNING - No Geo ASN file could be loaded, see https://arkime.com/settings#geolite2asn");
        }
    }
    if (config.ouiFile)
        arkime_config_monitor_file_msg("oui", config.ouiFile, arkime_db_load_oui, "- FIX by running " CONFIG_PREFIX "/bin/" PACKAGE "_update_geo.sh OR updating the ouiFile setting");
    if (config.rirFile)
        arkime_config_monitor_file_msg("rir", config.rirFile, arkime_db_load_rir, "- FIX by running " CONFIG_PREFIX "/bin/" PACKAGE "_update_geo.sh OR updating the rirFile setting");

    int t = 0;
    if (!config.dryRun && !config.noStats) {
        statsThread = g_thread_new("arkime-stats", &arkime_db_stats_thread, NULL);
    }
    timers[t++] = g_timeout_add_seconds(1, arkime_db_flush_gfunc, 0);
    if (sessionsDb->health && arkime_config_boolean(NULL, "dbEsHealthCheck", TRUE)) {
        timers[t++] = g_timeout_add_seconds(30, arkime_db_health_check, 0);
    }

    ecsEventProvider = arkime_config_str(NULL, "ecsEventProvider", NULL);
    ecsEventDataset = arkime_config_str(NULL, "ecsEventDataset", NULL);

    for (int thread = 0; thread < config.packetThreads; thread++) {
        ARKIME_LOCK_INIT(dbInfo[thread].lock);
        dbInfo[thread].prefixTime = -1;
    }

    arkime_session_save_func = arkime_parsers_get_named_func("arkime_session_save");

    arkime_field_define("general", "seconds",
                        "dbTimestamp", "DB Timestamp", "@timestamp",
                        "Timestamp when the session was written to the database",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        "type2", "date",
                        (char *)NULL);

    // RAW since a file name might not be valid utf-8
    numRegex = g_regex_new("#NUM#", G_REGEX_RAW, 0, 0);
    numHexRegex = g_regex_new("#NUMHEX#", G_REGEX_RAW, 0, 0);
}
/******************************************************************************/
void arkime_db_exit()
{
    for (int i = 0; timers[i]; i++) {
        g_source_remove(timers[i]);
    }

    arkime_db_flush_gfunc(GINT_TO_POINTER(1));
    dbExit = 1;
    // The stats thread can be mid write, it must be done before the cluster db closes
    if (statsThread) {
        g_thread_join(statsThread);
        statsThread = NULL;
    }
    if (!config.dryRun && !config.noStats) {
        arkime_db_update_stats(0, 1);
    }
    clusterDb->exit();
    if (sessionsDb->exit)
        sessionsDb->exit();

    if (ipTree4) {
        arkime_db_free_override_ips(ipTree4);
        arkime_db_free_override_ips(ipTree6);
        ipTree4 = 0;
        ipTree6 = 0;
    }

    g_regex_unref(numRegex);
    g_regex_unref(numHexRegex);

    if (config.debug) {
        LOG("totalPackets: %" PRIu64 " totalSessions: %" PRIu64 " writtenBytes: %" PRIu64 " unwrittenBytes: %" PRIu64 " pstats: %" PRIu64 "/%" PRIu64 "/%" PRIu64 "/%" PRIu64 "/%" PRIu64 "/%" PRIu64 "/%" PRIu64 "/%" PRIu64,
            arkimeCounters.totalPackets, arkimeCounters.totalSessions, arkime_packet_written_bytes(), arkime_packet_unwritten_bytes(),
            arkimeCounters.packetStats[ARKIME_PACKET_DO_PROCESS],
            arkimeCounters.packetStats[ARKIME_PACKET_IP_DROPPED],
            arkimeCounters.packetStats[ARKIME_PACKET_OVERLOAD_DROPPED],
            arkimeCounters.packetStats[ARKIME_PACKET_CORRUPT],
            arkimeCounters.packetStats[ARKIME_PACKET_UNKNOWN_ETHER],
            arkimeCounters.packetStats[ARKIME_PACKET_UNKNOWN_IP],
            arkimeCounters.packetStats[ARKIME_PACKET_IPPORT_DROPPED],
            arkimeCounters.packetStats[ARKIME_PACKET_DUPLICATE_DROPPED]
           );
    }
}
