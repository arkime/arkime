/* wise.c  -- With Intelligence See Everything
 *
 *  Simple plugin that queries the wise service for
 *  ips, domains, email, and md5s which can use various
 *  services to return data.  It caches all the results.
 *
 * Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"
#include <sys/socket.h>
#include <arpa/inet.h>

extern ArkimeConfig_t        config;

LOCAL void                 *wiseService;

LOCAL uint32_t              maxConns;
LOCAL uint32_t              maxRequests;
LOCAL uint32_t              maxCache;
LOCAL uint32_t              cacheSecs;
LOCAL char                  tcpTuple;
LOCAL char                  udpTuple;
LOCAL uint32_t              logEvery;
LOCAL uint32_t              requestTimeout;


LOCAL int                   protocolField;
LOCAL int                   srcPortField;
LOCAL int                   srcIpField;
LOCAL int                   dstPortField;
LOCAL int                   dstIpField;

LOCAL uint32_t              fieldsTS;

#define FIELDS_MAP_MAX      21
LOCAL int                   fieldsMap[FIELDS_MAP_MAX][ARKIME_FIELDS_MAX];
LOCAL char                 *fieldsMapHash[FIELDS_MAP_MAX];
LOCAL int                   fieldsMapCnt;

LOCAL uint32_t              inflight;

LOCAL char                **wiseExcludeDomains;
LOCAL int                  *wiseExcludeDomainsLen;
LOCAL int                   wiseExcludeDomainsNum;

LOCAL char                 *wiseURL;
LOCAL int                   wisePort;
LOCAL char                 *wiseHost;

LOCAL char                  wiseGetURI[4096];

LOCAL const int validDNS[256] = {
    ['-'] = 1,
    ['_'] = 1,
    ['a' ... 'z'] = 1,
    ['A' ... 'Z'] = 1,
    ['0' ... '9'] = 1
};

#define INTEL_TYPE_IP      0
#define INTEL_TYPE_DOMAIN  1
#define INTEL_TYPE_MD5     2
#define INTEL_TYPE_EMAIL   3
#define INTEL_TYPE_URL     4
#define INTEL_TYPE_TUPLE   5
#define INTEL_TYPE_JA3     6
#define INTEL_TYPE_SHA256  7
#define INTEL_TYPE_NUM_PRE 8
#define INTEL_TYPE_SIZE    32

#define INTEL_TYPE_MAX_FIELDS  32

#define INTEL_STAT_LOOKUP     0
#define INTEL_STAT_CACHE      1
#define INTEL_STAT_REQUEST    2
#define INTEL_STAT_INPROGRESS 3
#define INTEL_STAT_FAIL       4
#define INTEL_STAT_SIZE       5

LOCAL uint32_t stats[INTEL_TYPE_SIZE][INTEL_STAT_SIZE];
/******************************************************************************/
typedef struct wiseitem {
    struct wiseitem      *wih_next, *wih_prev;
    struct wiseitem      *wil_next, *wil_prev;
    uint32_t              wih_bucket;
    uint32_t              wih_hash;

    ArkimeFieldOps_t      ops;
    ArkimeSession_t     **sessions;
    int16_t              *matchPoses;
    char                 *key;

    uint32_t              loadTime;
    uint16_t              sessionsSize;
    uint16_t              numSessions;
    char                  type;
} WiseItem_t;

typedef struct wiseitem_head {
    struct wiseitem      *wih_next, *wih_prev;
    struct wiseitem      *wil_next, *wil_prev;
    uint32_t              wih_count;
    uint32_t              wil_count;
} WiseItemHead_t;

#define WISE_MAX_REQUEST_ITEMS 512
// Keep well below the uint16_t outstandingQueries limit, mid saves can keep re-adding lookups
#define WISE_MAX_SESSION_OUTSTANDING 1000
typedef struct wiserequest {
    BSB          bsb;
    WiseItem_t  *items[WISE_MAX_REQUEST_ITEMS];
    int          numItems;
} WiseRequest_t;

typedef HASH_VAR(h_, WiseItemHash_t, WiseItemHead_t, 199337);

struct {
    char           *name;
    WiseItemHash_t  itemHash;
    WiseItemHead_t  itemList;
    int             fields[INTEL_TYPE_MAX_FIELDS];
    char            fieldsLen;
    char            nameLen;
} types[INTEL_TYPE_SIZE];

int            numTypes = INTEL_TYPE_NUM_PRE;

LOCAL ARKIME_LOCK_DEFINE(item);

/******************************************************************************/
LOCAL WiseRequest_t *iRequest = 0;
LOCAL ARKIME_LOCK_DEFINE(iRequest);
LOCAL char          *iBuf = 0;

/******************************************************************************/
LOCAL int wise_item_cmp(const void *keyv, const void *elementv)
{
    const char *key = (char *)keyv;
    const WiseItem_t *element = (WiseItem_t *)elementv;

    return strcmp(key, element->key) == 0;
}
/******************************************************************************/
LOCAL void wise_print_stats()
{
    for (int i = 0; i < numTypes; i++) {
        LOG("%8s lookups:%7d cache:%7d requests:%7d inprogress:%7d fail:%7d hash:%7d list:%7u",
            types[i].name,
            stats[i][0],
            stats[i][1],
            stats[i][2],
            stats[i][3],
            stats[i][4],
            HASH_COUNT(wih_, types[i].itemHash),
            DLL_COUNT(wil_, &types[i].itemList));
    }
}
/******************************************************************************/
LOCAL void wise_load_fields()
{
    char                key[500];
    int                 key_len;

    memset(fieldsMap[0], -1, sizeof(fieldsMap[0]));

    key_len = arkime_snprintf_len(key, sizeof(key), "/fields?ver=1");
    size_t         data_len;
    uint8_t *data = arkime_http_send_sync(wiseService, "GET", key, key_len, NULL, 0, NULL, &data_len, NULL);

    BSB bsb;
    BSB_INIT(bsb, data, data_len);

    int ver = -1, cnt = 0;
    BSB_IMPORT_u32(bsb, fieldsTS);
    BSB_IMPORT_u32(bsb, ver);

    if (ver < 0 || ver > 1) {
        if (wiseURL) {
            char *safe = arkime_http_redact_url(wiseURL);
            LOG("ERROR - Verify wiseURL value of `%s` version: %d - %s",
                safe, ver,
                (ver == -1 ? "Couldn't connect to WISE" : "Unsupported version"));
            g_free(safe);
        } else {
            LOG("ERROR - Verify wiseHost:wisePort value of `%s:%d` version: %d - %s",
                wiseHost, wisePort, ver,
                (ver == -1 ? "Couldn't connect to WISE" : "Unsupported version"));
        }
        free(data);
        return;
    }

    if (ver == 0) {
        BSB_IMPORT_u08(bsb, cnt);
    } else {
        BSB_IMPORT_u16(bsb, cnt);
    }

    if (cnt > ARKIME_FIELDS_MAX) {
        LOG("ERROR - Wise server is returning too many fields %d > %d", cnt, ARKIME_FIELDS_MAX);
        free(data);
        return;
    }

    for (int i = 0; i < cnt; i++) {
        int len = 0;
        BSB_IMPORT_u16(bsb, len); // len includes NULL terminated
        const char *str = (char *)BSB_WORK_PTR(bsb);
        if (len < 1 || len > BSB_REMAINING(bsb) || str[len - 1] != 0) {
            LOG("ERROR - WISE Response was corrupt");
            free(data);
            return;
        }
        fieldsMap[0][i] = arkime_field_define_text(str, NULL);
        if (fieldsMap[0][i] == -1) {
            fieldsTS = 0;
            LOG("ERROR - WISE server %s returned field definition %d that can't be used and will be ignored, fix it on the WISE server: '%s'", wiseHost, i, str);
        }
        BSB_IMPORT_skip(bsb, len);
    }
    free(data);
}
/******************************************************************************/
// An ip that isn't the session's own, like an X-Forwarded-For ip or an ip used
// as a Host, is claimed by the traffic so doesn't get the special ops
LOCAL void wise_run_ops(ArkimeSession_t *session, WiseItem_t *wi, int16_t matchPos)
{
    if (wi->type == INTEL_TYPE_IP && matchPos != srcIpField && matchPos != dstIpField)
        arkime_field_ops_run_match_claimed(session, &wi->ops, matchPos);
    else
        arkime_field_ops_run_match(session, &wi->ops, matchPos);
}
/******************************************************************************/
LOCAL void wise_session_cmd_cb(ArkimeSession_t *session, gpointer uw1, gpointer uw2)
{
    WiseItem_t    *wi = uw1;
    int16_t        matchPos = (long)uw2;

    if (wi) {
        wise_run_ops(session, wi, matchPos);
    }
    arkime_session_decr_outstanding(session);
}
/******************************************************************************/
LOCAL void wise_free_item(WiseItem_t *wi)
{
    g_free(wi->key);
    arkime_field_ops_free(&wi->ops);
    ARKIME_TYPE_FREE(WiseItem_t, wi);
}
/******************************************************************************/
LOCAL void wise_remove_item_locked(WiseItem_t *wi)
{
    HASH_REMOVE(wih_, types[(int)wi->type].itemHash, wi);
    if (wi->sessions) {
        for (int i = 0; i < wi->numSessions; i++) {
            arkime_session_add_cmd(wi->sessions[i], ARKIME_SES_CMD_FUNC, NULL, NULL, wise_session_cmd_cb);
        }
        ARKIME_SIZE_FREE("sessions", wi->sessions);
        wi->sessions = 0;
        ARKIME_SIZE_FREE("matchPoses", wi->matchPoses);
        wi->matchPoses = 0;
    }
    arkime_free_later(wi, (GDestroyNotify) wise_free_item);
}
/******************************************************************************/
LOCAL void wise_cb(int UNUSED(code), uint8_t *data, int data_len, gpointer uw)
{

    BSB             bsb;
    WiseRequest_t *request = uw;
    int             i;

    ARKIME_THREAD_DECR_NUM(inflight, request->numItems);

    BSB_INIT(bsb, data, data_len);

    uint32_t fts = 0, ver = 0xffffffff;
    BSB_IMPORT_u32(bsb, fts);
    BSB_IMPORT_u32(bsb, ver);

    if (BSB_IS_ERROR(bsb) || (ver != 0 && ver != 2)) {
        ARKIME_LOCK(item);
        for (i = 0; i < request->numItems; i++) {
            wise_remove_item_locked(request->items[i]);
        }
        ARKIME_UNLOCK(item);
        ARKIME_TYPE_FREE(WiseRequest_t, request);
        return;
    }

    if (ver == 0 && fts != fieldsTS)
        wise_load_fields();

    int hashPos = 0;
    if (ver == 2) {
        uint8_t *hash;
        BSB_IMPORT_ptr(bsb, hash, 32);

        int cnt = 0;
        BSB_IMPORT_u16(bsb, cnt);

        if (BSB_IS_ERROR(bsb)) {
            LOG("ERROR - Wise server response too short for ver 2 header");
            ARKIME_LOCK(item);
            for (i = 0; i < request->numItems; i++) {
                wise_remove_item_locked(request->items[i]);
            }
            ARKIME_UNLOCK(item);
            ARKIME_TYPE_FREE(WiseRequest_t, request);
            return;
        }

        if (cnt > ARKIME_FIELDS_MAX) {
            LOG_RATE(30, "ERROR - Wise server is returning too many fields %d > %d", cnt, ARKIME_FIELDS_MAX);
            ARKIME_LOCK(item);
            for (i = 0; i < request->numItems; i++) {
                wise_remove_item_locked(request->items[i]);
            }
            ARKIME_UNLOCK(item);
            ARKIME_TYPE_FREE(WiseRequest_t, request);
            return;
        }

        ARKIME_LOCK(item);
        for (hashPos = 0; hashPos < fieldsMapCnt; hashPos++) {
            if (memcmp(hash, fieldsMapHash[hashPos], 32) == 0)
                break;
        }

        if (config.debug)
            LOG("WISE Response %32.32s cnt %d pos %d", hash, cnt, hashPos);

        if (hashPos == FIELDS_MAP_MAX) {
            LOG_RATE(30, "ERROR - Too many unique wise hashes");
            for (i = 0; i < request->numItems; i++) {
                wise_remove_item_locked(request->items[i]);
            }
            ARKIME_UNLOCK(item);
            ARKIME_TYPE_FREE(WiseRequest_t, request);
            return;
        }

        gboolean newHash = (hashPos == fieldsMapCnt);
        if (newHash) {
            fieldsMapHash[hashPos] = g_strndup((gchar *)hash, 32);
            fieldsMapCnt++;
            g_strlcpy(wiseGetURI, "/get?ver=2", sizeof(wiseGetURI));
            if (fieldsMapCnt > 0) {
                g_strlcat(wiseGetURI, "&hashes=", sizeof(wiseGetURI));
                g_strlcat(wiseGetURI, fieldsMapHash[0], sizeof(wiseGetURI));
                for (i = 1; i < fieldsMapCnt; i++) {
                    g_strlcat(wiseGetURI, ",", sizeof(wiseGetURI));
                    g_strlcat(wiseGetURI, fieldsMapHash[i], sizeof(wiseGetURI));
                }
            }
        }

        // cnt == 0 for an already known hash means reuse the cached map
        if (cnt || newHash)
            memset(fieldsMap[hashPos], -1, sizeof(fieldsMap[hashPos]));

        for (i = 0; i < cnt; i++) {
            int len = 0;
            BSB_IMPORT_u16(bsb, len); // len includes NULL terminated
            const char *str = (char *)BSB_WORK_PTR(bsb);
            if (len < 1 || len > BSB_REMAINING(bsb) || str[len - 1] != 0) {
                LOG("ERROR - WISE Response was corrupt");
                for (i = 0; i < request->numItems; i++) {
                    wise_remove_item_locked(request->items[i]);
                }
                ARKIME_UNLOCK(item);
                ARKIME_TYPE_FREE(WiseRequest_t, request);
                return;
            }
            fieldsMap[hashPos][i] = arkime_field_define_text(str, NULL);
            if (fieldsMap[hashPos][i] == -1) {
                fieldsTS = 0;
                LOG_RATE(60, "ERROR - WISE server %s returned field definition %d that can't be used and will be ignored, fix it on the WISE server: '%s'", wiseHost, i, str);
            }
            BSB_IMPORT_skip(bsb, len);
        }
        ARKIME_UNLOCK(item);
    }

    struct timeval currentTime;
    gettimeofday(&currentTime, NULL);

    for (i = 0; i < request->numItems; i++) {
        ARKIME_LOCK(item);
        WiseItem_t    *wi = request->items[i];
        int numOps = 0;
        BSB_IMPORT_u08(bsb, numOps);

        arkime_field_ops_init(&wi->ops, numOps, ARKIME_FIELD_OPS_FLAGS_COPY);
        for (int o = 0; o < numOps && !BSB_IS_ERROR(bsb); o++) {

            int rfield = 0;
            BSB_IMPORT_u08(bsb, rfield);
            int len = 0;

            BSB_IMPORT_u08(bsb, len);
            char *str = (char *)BSB_WORK_PTR(bsb);
            BSB_IMPORT_skip(bsb, len);

            if (BSB_IS_ERROR(bsb)) {
                LOG("ERROR - WISE Response was corrupt");
                break;
            }

            if (len < 1 || str[len - 1] != 0) {
                LOG("ERROR - WISE Response op value was corrupt");
                break;
            }

            int fieldPos = fieldsMap[hashPos][rfield];
            if (fieldPos == -1) {
                LOG("Couldn't find pos %d", rfield);
                continue;
            }
            arkime_field_ops_add(&wi->ops, fieldPos, str, len - 1);
        }

        wi->loadTime = currentTime.tv_sec;

        // Schedule updates on waiting sessions
        int s;
        for (s = 0; s < wi->numSessions; s++) {
            arkime_session_add_cmd(wi->sessions[s], ARKIME_SES_CMD_FUNC, wi, (gpointer)(long)wi->matchPoses[s], wise_session_cmd_cb);
        }
        ARKIME_SIZE_FREE("sessions", wi->sessions);
        wi->sessions = 0;
        ARKIME_SIZE_FREE("matchPoses", wi->matchPoses);
        wi->matchPoses = 0;
        wi->numSessions = 0;

        DLL_PUSH_HEAD(wil_, &types[(int)wi->type].itemList, wi);
        // Cache needs to be reduced
        if (types[(int)wi->type].itemList.wil_count > maxCache) {
            DLL_POP_TAIL(wil_, &types[(int)wi->type].itemList, wi);
            wise_remove_item_locked(wi);
        }
        ARKIME_UNLOCK(item);
    }
    ARKIME_TYPE_FREE(WiseRequest_t, request);
}
/******************************************************************************/
LOCAL void wise_flush_locked();
LOCAL void wise_request_alloc_locked()
{
    if (iRequest)
        return;

    iRequest = ARKIME_TYPE_ALLOC(WiseRequest_t);
    iBuf = arkime_http_get_buffer(0xffff);
    BSB_INIT(iRequest->bsb, iBuf, 0xffff);
    iRequest->numItems = 0;
}
/******************************************************************************/
// Must hold iRequest lock
LOCAL void wise_lookup(ArkimeSession_t *session, char *value, int type, uint16_t matchPos)
{

    if (*value == 0)
        return;

    const int nlen = strlen(value);
    const int needed = 1 + (type < INTEL_TYPE_NUM_PRE ? 0 : types[type].nameLen) + 2 + nlen;

    if (iRequest->numItems >= WISE_MAX_REQUEST_ITEMS || needed > (int)BSB_REMAINING(iRequest->bsb)) {
        wise_flush_locked();
        wise_request_alloc_locked();
        if (needed > (int)BSB_REMAINING(iRequest->bsb)) {
            stats[type][INTEL_STAT_FAIL]++;
            return;
        }
    }
    WiseRequest_t *request = iRequest;

    static int lookups = 0;

    lookups++;
    if (logEvery != 0 && (lookups % logEvery) == 0)
        wise_print_stats();

    stats[type][INTEL_STAT_LOOKUP]++;

    struct timeval currentTime;
    gettimeofday(&currentTime, NULL);

    ARKIME_LOCK(item);
    WiseItem_t *wi;
    uint32_t hhash = arkime_string_hash_keyed_len(value, nlen);
    HASH_FIND_HASH(wih_, types[type].itemHash, hhash, value, wi);

    if (wi) {
        // Already being looked up
        if (wi->sessions) {
            if (wi->numSessions >= 4096 || session->outstandingQueries >= WISE_MAX_SESSION_OUTSTANDING) {
                stats[type][INTEL_STAT_FAIL]++;
                goto cleanup;
            }

            if (wi->numSessions >= wi->sessionsSize) {
                wi->sessionsSize = MIN(wi->sessionsSize * 2, 4096);
                ARKIME_SIZE_REALLOC("sessions", wi->sessions, sizeof(ArkimeSession_t *) * wi->sessionsSize);
                ARKIME_SIZE_REALLOC("matchPoses", wi->matchPoses, sizeof(int16_t) * wi->sessionsSize);
            }
            wi->sessions[wi->numSessions] = session;
            wi->matchPoses[wi->numSessions] = matchPos;
            wi->numSessions++;
            arkime_session_incr_outstanding(session);
            stats[type][INTEL_STAT_INPROGRESS]++;
            goto cleanup;
        }

        if (wi->loadTime + cacheSecs > currentTime.tv_sec) {
            wise_run_ops(session, wi, matchPos);
            stats[type][INTEL_STAT_CACHE]++;
            goto cleanup;
        }
    }

    if (session->outstandingQueries >= WISE_MAX_SESSION_OUTSTANDING) {
        stats[type][INTEL_STAT_FAIL]++;
        goto cleanup;
    }

    if (wi) {
        /* Had it in cache, but it is too old */
        DLL_REMOVE(wil_, &types[type].itemList, wi);
        arkime_field_ops_free(&wi->ops);
    } else {
        // Know nothing about it
        wi = ARKIME_TYPE_ALLOC0(WiseItem_t);
        wi->key          = g_strdup(value);
        wi->type         = type;
        wi->sessionsSize = 4;
        HASH_ADD_HASH(wih_, types[type].itemHash, hhash, wi->key, wi);
    }

    wi->sessions = ARKIME_SIZE_ALLOC("sessions", sizeof(ArkimeSession_t *) * wi->sessionsSize);
    wi->matchPoses = ARKIME_SIZE_ALLOC("matchPoses", sizeof(int16_t) * wi->sessionsSize);
    wi->sessions[wi->numSessions] = session;
    wi->matchPoses[wi->numSessions] = matchPos;
    wi->numSessions++;
    arkime_session_incr_outstanding(session);

    stats[type][INTEL_STAT_REQUEST]++;

    if (type < INTEL_TYPE_NUM_PRE) {
        BSB_EXPORT_u08(request->bsb, type);
    } else {
        BSB_EXPORT_u08(request->bsb, types[type].nameLen | 0x80);
        BSB_EXPORT_ptr(request->bsb, types[type].name, types[type].nameLen);
    }
    BSB_EXPORT_u16(request->bsb, nlen);
    BSB_EXPORT_ptr(request->bsb, value, nlen);

    request->items[request->numItems++] = wi;

cleanup:
    ARKIME_UNLOCK(item);
}
/******************************************************************************/
LOCAL void wise_lookup_domain(ArkimeSession_t *session, char *domain, int16_t matchPos)
{
    // Skip leading http
    if (*domain == 'h') {
        if (strncmp(domain, "http://", 7) == 0)
            domain += 7;
        else if (strncmp(domain, "https://", 8) == 0)
            domain += 8;
    }

    uint8_t *end = (uint8_t *)domain;
    uint8_t *colon = 0;
    int      period = 0;

    while (*end) {
        if (!validDNS[*end]) {
            if (*end == '.') {
                period++;
                end++;
                continue;
            }
            if (*end == ':') {
                colon = end;
                *colon = 0;
                break;
            }
            if (config.debug) {
                LOG("Invalid DNS: %s", domain);
            }
            return;
        }
        end++;
    }

    if (period == 0) {
        if (config.debug) {
            LOG("Invalid DNS: %s", domain);
        }
        if (colon)
            *colon = ':';
        return;
    }

    // Last character is digit, can't be a domain, so either ip or bogus
    if (isdigit(*(end - 1))) {
        struct in_addr addr;
        if (inet_pton(AF_INET, domain, &addr) == 1) {
            wise_lookup(session, domain, INTEL_TYPE_IP, matchPos);
        }
        if (colon)
            *colon = ':';
        return;
    }

    int l = strlen(domain);
    for (int i = 0; i < wiseExcludeDomainsNum; i++) {
        if (l > wiseExcludeDomainsLen[i] && memcmp(domain + l - wiseExcludeDomainsLen[i], wiseExcludeDomains[i], wiseExcludeDomainsLen[i]) == 0) {
            goto cleanup;
        }
    }

    wise_lookup(session, domain, INTEL_TYPE_DOMAIN, matchPos);

cleanup:
    if (colon)
        *colon = ':';
}
/******************************************************************************/
LOCAL void wise_lookup_ip(ArkimeSession_t *session, struct in6_addr *ip6, int16_t matchPos)
{
    char ipstr[INET6_ADDRSTRLEN];

    if (IN6_IS_ADDR_V4MAPPED(ip6)) {
        arkime_ip4tostr(ARKIME_V6_TO_V4(*ip6), ipstr, sizeof(ipstr));
    } else {
        inet_ntop(AF_INET6, ip6, ipstr, sizeof(ipstr));
    }

    wise_lookup(session, ipstr, INTEL_TYPE_IP, matchPos);
}
/******************************************************************************/
LOCAL void wise_lookup_tuple(ArkimeSession_t *session)
{
    if (!session->fields[protocolField])
        return;

    char    str[1000];
    BSB     bsb;

    BSB_INIT(bsb, str, sizeof(str));
    BSB_EXPORT_sprintf(bsb, "%ld;", session->firstPacket.tv_sec);

    int first = 1;
    const ArkimeString_t *hstring;
    const ArkimeStringHashStd_t *shash = session->fields[protocolField]->shash;
    HASH_FORALL2(s_, *shash, hstring) {
        if (first) {
            first = 0;
        } else {
            BSB_EXPORT_u08(bsb, ',');
        }
        BSB_EXPORT_ptr(bsb, hstring->str, hstring->len);
    }

    char ipstr1[INET6_ADDRSTRLEN];
    char ipstr2[INET6_ADDRSTRLEN];

    if (ARKIME_SESSION_IS_v4(session)) {
        arkime_ip4tostr(ARKIME_V6_TO_V4(session->addr1), ipstr1, sizeof(ipstr1));
        arkime_ip4tostr(ARKIME_V6_TO_V4(session->addr2), ipstr2, sizeof(ipstr2));
    } else {
        inet_ntop(AF_INET6, &session->addr1, ipstr1, sizeof(ipstr1));
        inet_ntop(AF_INET6, &session->addr2, ipstr2, sizeof(ipstr2));
    }

    BSB_EXPORT_sprintf(bsb, ";%s;%u;%s;%u", ipstr1, session->port1, ipstr2, session->port2);
    wise_lookup(session, str, INTEL_TYPE_TUPLE, -1);
}
/******************************************************************************/
LOCAL void wise_lookup_url(ArkimeSession_t *session, char *url, int16_t matchPos)
{
    // Skip leading http
    if (*url == 'h') {
        if (strncmp(url, "http://", 7) == 0)
            url += 7;
        else if (strncmp(url, "https://", 8) == 0)
            url += 8;
    }

    char *question = strchr(url, '?');
    if (question) {
        *question = 0;
        wise_lookup(session, url, INTEL_TYPE_URL, matchPos);
        *question = '?';
    } else {
        wise_lookup(session, url, INTEL_TYPE_URL, matchPos);
    }
}
/******************************************************************************/
LOCAL void wise_flush_locked()
{
    if (!iRequest || iRequest->numItems == 0)
        return;

    ARKIME_THREAD_INCR_NUM(inflight, iRequest->numItems);
    if (arkime_http_send(wiseService, "POST", wiseGetURI, -1, iBuf, BSB_LENGTH(iRequest->bsb), NULL, TRUE, wise_cb, iRequest) != 0) {
        LOG("Wise - request failed %p for %d items", iRequest, iRequest->numItems);
        wise_cb(500, NULL, 0, iRequest);
    }

    iRequest = 0;
    iBuf     = 0;
}
/******************************************************************************/
LOCAL gboolean wise_flush(gpointer UNUSED(user_data))
{
    ARKIME_LOCK(iRequest);
    wise_flush_locked();
    ARKIME_UNLOCK(iRequest);
    return G_SOURCE_CONTINUE;
}
/******************************************************************************/

LOCAL void wise_plugin_pre_save(ArkimeSession_t *session, int UNUSED(final))
{
    ArkimeString_t  *hstring = NULL;
    GHashTable      *ghash;
    GHashTableIter   iter;
    gpointer         ikey;

    ARKIME_LOCK(iRequest);
    wise_request_alloc_locked();

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wstrict-aliasing"
    //IPs
    wise_lookup_ip(session, &session->addr1, srcIpField);
    wise_lookup_ip(session, &session->addr2, dstIpField);

#pragma GCC diagnostic pop

    int type, i;
    for (type = 0; type < numTypes; type++) {
        for (i = 0; i < types[type].fieldsLen; i++) {
            int pos = types[type].fields[i];

            if (pos >= config.minInternalField && config.fields[pos] && config.fields[pos]->getCb) {
                void *value = config.fields[pos]->getCb(session, pos);

                if (!value)
                    continue;

                switch (config.fields[pos]->type) {
                case ARKIME_FIELD_TYPE_STR:
                    wise_lookup(session, value, type, pos);
                    break;
                case ARKIME_FIELD_TYPE_STR_ARRAY: {
                    GPtrArray *sarray = (GPtrArray *)value;
                    for (guint a = 0; a < sarray->len; a++) {
                        wise_lookup(session, g_ptr_array_index(sarray, a), type, pos);
                    }
                    break;
                }
                case ARKIME_FIELD_TYPE_STR_GHASH: {
                    ghash = (GHashTable *)value;
                    g_hash_table_iter_init(&iter, ghash);
                    while (g_hash_table_iter_next(&iter, &ikey, NULL)) {
                        wise_lookup(session, ikey, type, pos);
                    }
                    break;
                }
                default:
                    // Unsupported
                    break;
                } /* switch */
                continue;
            }

            // This session doesn't have this many fields or field isn't set
            if (pos < 0 || pos >= session->maxFields || !session->fields[pos] || !config.fields[pos])
                continue;

            const ArkimeStringHashStd_t *shash;
            const ArkimeIntHashStd_t    *ihash;
            const ArkimeInt_t           *hint;
            char                         buf[20];

            switch (config.fields[pos]->type) {
            case ARKIME_FIELD_TYPE_INT:
                snprintf(buf, sizeof(buf), "%d", session->fields[pos]->i);
                wise_lookup(session, buf, type, pos);
                break;
            case ARKIME_FIELD_TYPE_INT_ARRAY:
            case ARKIME_FIELD_TYPE_INT_ARRAY_UNIQUE:
                for (guint a = 0; a < session->fields[pos]->iarray->len; a++) {
                    snprintf(buf, sizeof(buf), "%u", g_array_index(session->fields[pos]->iarray, uint32_t, a));
                    wise_lookup(session, buf, type, pos);
                }
                break;
            case ARKIME_FIELD_TYPE_INT_HASH:
                ihash = session->fields[pos]->ihash;
                HASH_FORALL2(i_, *ihash, hint) {
                    snprintf(buf, sizeof(buf), "%u", hint->i_hash);
                    wise_lookup(session, buf, type, pos);
                }
                break;
            case ARKIME_FIELD_TYPE_INT_GHASH:
                ghash = session->fields[pos]->ghash;
                g_hash_table_iter_init(&iter, ghash);
                while (g_hash_table_iter_next(&iter, &ikey, NULL)) {
                    snprintf(buf, sizeof(buf), "%d", (int)(long)ikey);
                    wise_lookup(session, buf, type, pos);
                }
                break;
            case ARKIME_FIELD_TYPE_FLOAT:
                snprintf(buf, sizeof(buf), "%f", session->fields[pos]->f);
                wise_lookup(session, buf, type, pos);
                break;
            case ARKIME_FIELD_TYPE_FLOAT_ARRAY:
                for (guint a = 0; a < session->fields[pos]->farray->len; a++) {
                    snprintf(buf, sizeof(buf), "%f", g_array_index(session->fields[pos]->farray, float, a));
                    wise_lookup(session, buf, type, pos);
                }
                break;
            case ARKIME_FIELD_TYPE_FLOAT_GHASH:
                ghash = session->fields[pos]->ghash;
                g_hash_table_iter_init(&iter, ghash);
                while (g_hash_table_iter_next(&iter, &ikey, NULL)) {
                    snprintf(buf, sizeof(buf), "%f", POINTER_TO_FLOAT(ikey));
                    wise_lookup(session, buf, type, pos);
                }
                break;
            case ARKIME_FIELD_TYPE_IP:
                wise_lookup_ip(session, (struct in6_addr *)session->fields[pos]->ip, pos);
                break;
            case ARKIME_FIELD_TYPE_IP_GHASH:
                ghash = session->fields[pos]->ghash;
                g_hash_table_iter_init(&iter, ghash);
                while (g_hash_table_iter_next(&iter, &ikey, NULL)) {
                    wise_lookup_ip(session, (struct in6_addr *)ikey, pos);
                }
                break;
            case ARKIME_FIELD_TYPE_STR:
                if (type == INTEL_TYPE_DOMAIN)
                    wise_lookup_domain(session, session->fields[pos]->str, pos);
                else
                    wise_lookup(session, session->fields[pos]->str, type, pos);
                break;
            case ARKIME_FIELD_TYPE_STR_ARRAY:
                for (guint a = 0; a < session->fields[pos]->sarray->len; a++) {
                    if (type == INTEL_TYPE_DOMAIN)
                        wise_lookup_domain(session, g_ptr_array_index(session->fields[pos]->sarray, a), pos);
                    else
                        wise_lookup(session, g_ptr_array_index(session->fields[pos]->sarray, a), type, pos);
                }
                break;
            case ARKIME_FIELD_TYPE_STR_HASH:
                shash = session->fields[pos]->shash;
                HASH_FORALL2(s_, *shash, hstring) {
                    if (type == INTEL_TYPE_DOMAIN)
                        wise_lookup_domain(session, hstring->str, pos);
                    else if (type == INTEL_TYPE_URL)
                        wise_lookup_url(session, hstring->str, pos);
                    else if (hstring->uw) {
                        char str[1000];
                        snprintf(str, sizeof(str), "%s;%s", hstring->str, (char *)hstring->uw);
                        wise_lookup(session, str, type, pos);
                    } else {
                        wise_lookup(session, hstring->str, type, pos);
                    }
                }
                break;
            case ARKIME_FIELD_TYPE_STR_GHASH:
                ghash = session->fields[pos]->ghash;
                g_hash_table_iter_init(&iter, ghash);
                while (g_hash_table_iter_next(&iter, &ikey, NULL)) {
                    if (type == INTEL_TYPE_DOMAIN)
                        wise_lookup_domain(session, ikey, pos);
                    else if (type == INTEL_TYPE_URL)
                        wise_lookup_url(session, ikey, pos);
                    else
                        wise_lookup(session, ikey, type, pos);
                }
                break;
            case ARKIME_FIELD_TYPE_OBJECT:
                // Unsupported
                break;
            } /* switch */
        }
    }

    // Tuples
    if ((tcpTuple && session->mProtocol == mProtocolTcp) ||
        (udpTuple && session->mProtocol == mProtocolUdp)) {
        wise_lookup_tuple(session);
    }

    if (iRequest->numItems > WISE_MAX_REQUEST_ITEMS / 2) {
        wise_flush_locked();
    }
    ARKIME_UNLOCK(iRequest);
}
/******************************************************************************/
LOCAL void wise_plugin_exit()
{
    ARKIME_LOCK(item);
    for (int type = 0; type < INTEL_TYPE_SIZE; type++) {
        WiseItem_t *wi;
        while (DLL_POP_TAIL(wil_, &types[type].itemList, wi)) {
            wise_remove_item_locked(wi);
        }
    }

    if (wiseHost)
        g_free(wiseHost);

    if (wiseURL)
        g_free(wiseURL);

    arkime_http_free_server(wiseService);
    ARKIME_UNLOCK(item);
}
/******************************************************************************/
LOCAL uint32_t wise_plugin_outstanding()
{
    int count;
    ARKIME_LOCK(iRequest);
    count = inflight + (iRequest ? iRequest->numItems : 0) + arkime_http_queue_length(wiseService);
    ARKIME_UNLOCK(iRequest);
    LOG("wise: %d", count);
    return count;
}
/******************************************************************************/
LOCAL void wise_load_wise_types()
{
    gsize keys_len;
    int   i, type;
    char *wiseStrings[INTEL_TYPE_NUM_PRE] = {"ip", "domain", "md5", "email", "url", "tuple", "ja3", "sha256"};

    for (type = 0; type < INTEL_TYPE_NUM_PRE; type++) {
        types[type].name = wiseStrings[type];
        types[type].nameLen = strlen(wiseStrings[type]);
    }

    // Defaults unless replaced below
    types[INTEL_TYPE_IP].fields[0] = arkime_field_by_db("http.xffIp");
    types[INTEL_TYPE_IP].fieldsLen = 1;

    types[INTEL_TYPE_URL].fields[0] = arkime_field_by_db("http.uri");
    types[INTEL_TYPE_URL].fieldsLen = 1;

    types[INTEL_TYPE_DOMAIN].fields[0] = arkime_field_by_db("http.host");
    types[INTEL_TYPE_DOMAIN].fields[1] = arkime_field_by_exp("dns.host");
    types[INTEL_TYPE_DOMAIN].fields[2] = arkime_field_by_exp("host.dns.mailserver");
    types[INTEL_TYPE_DOMAIN].fieldsLen = 3;

    types[INTEL_TYPE_MD5].fields[0] = arkime_field_by_db("http.md5");
    types[INTEL_TYPE_MD5].fields[1] = arkime_field_by_db("email.md5");
    types[INTEL_TYPE_MD5].fieldsLen = 2;

    if (config.supportSha256) {
        types[INTEL_TYPE_SHA256].fields[0] = arkime_field_by_db("http.sha256");
        types[INTEL_TYPE_SHA256].fields[1] = arkime_field_by_db("email.sha256");
        types[INTEL_TYPE_SHA256].fieldsLen = 2;
    }

    types[INTEL_TYPE_EMAIL].fields[0] = arkime_field_by_db("email.src");
    types[INTEL_TYPE_EMAIL].fields[1] = arkime_field_by_db("email.dst");
    types[INTEL_TYPE_EMAIL].fieldsLen = 2;

    types[INTEL_TYPE_JA3].fields[0] = arkime_field_by_db("tls.ja3");
    types[INTEL_TYPE_JA3].fieldsLen = 1;

    // Load user config
    gchar **keys = arkime_config_section_keys(NULL, "wise-types", &keys_len);

    if (!keys)
        return;

    for (i = 0; i < (int)keys_len; i++) {
        gchar **values = arkime_config_section_str_list(NULL, "wise-types", keys[i], NULL);

        if (strcmp(keys[i], "ip") == 0)
            type = INTEL_TYPE_IP;
        else if (strcmp(keys[i], "url") == 0)
            type = INTEL_TYPE_URL;
        else if (strcmp(keys[i], "domain") == 0)
            type = INTEL_TYPE_DOMAIN;
        else if (strcmp(keys[i], "md5") == 0)
            type = INTEL_TYPE_MD5;
        else if (strcmp(keys[i], "sha256") == 0)
            type = INTEL_TYPE_SHA256;
        else if (strcmp(keys[i], "email") == 0)
            type = INTEL_TYPE_EMAIL;
        else if (strcmp(keys[i], "ja3") == 0)
            type = INTEL_TYPE_JA3;
        else {
            if (numTypes == INTEL_TYPE_SIZE) {
                CONFIGEXIT("Too many wise-types, can only have %d custom types", INTEL_TYPE_SIZE - INTEL_TYPE_NUM_PRE);
            }
            type = numTypes++;
            types[type].nameLen = strlen(keys[i]);
            types[type].name = g_ascii_strdown(keys[i], types[type].nameLen);

            if (types[type].nameLen > 12)
                CONFIGEXIT("wise-types '%s' too long, max 12 chars", keys[i]);
        }

        types[type].fieldsLen = 0;
        int v;
        for (v = 0; values[v]; v++) {
            if (types[type].fieldsLen == INTEL_TYPE_MAX_FIELDS)
                CONFIGEXIT("wise-types '%s' has too many fields, max %d", keys[i], INTEL_TYPE_MAX_FIELDS);

            int pos;
            if (strncmp("db:", values[v], 3) == 0)
                pos = arkime_field_by_db(values[v] + 3);
            else
                pos = arkime_field_by_exp(values[v]);
            types[type].fields[(int)types[type].fieldsLen] = pos;
            types[type].fieldsLen++;
        }
        g_strfreev(values);
    }

    g_strfreev(keys);
}

/******************************************************************************/
void arkime_plugin_init()
{
    int i;

    if (config.dryRun) {
        LOG("Not enabling in dryRun mode");
        return;
    }

    maxConns = arkime_config_int(NULL, "wiseMaxConns", 10, 1, 60);
    maxRequests = arkime_config_int(NULL, "wiseMaxRequests", 100, 1, 50000);
    maxCache = arkime_config_int(NULL, "wiseMaxCache", 100000, 1, 500000);
    cacheSecs = arkime_config_int(NULL, "wiseCacheSecs", 600, 1, 5000);
    tcpTuple = arkime_config_boolean(NULL, "wiseTcpTupleLookups", FALSE);
    udpTuple = arkime_config_boolean(NULL, "wiseUdpTupleLookups", FALSE);
    logEvery = arkime_config_int(NULL, "wiseLogEvery", 10000, 0, 10000000);
    requestTimeout = arkime_config_int(NULL, "wiseRequestTimeout", 30, 1, 600);

    wiseURL  = arkime_config_str(NULL, "wiseURL", NULL);
    wisePort = arkime_config_int(NULL, "wisePort", 8081, 1, 0xffff);
    wiseHost = arkime_config_str(NULL, "wiseHost", "127.0.0.1");

    protocolField    = arkime_field_by_db("protocol");
    srcPortField     = arkime_field_by_exp("port.src");
    srcIpField       = arkime_field_by_exp("ip.src");
    dstPortField     = arkime_field_by_exp("port.dst");
    dstIpField       = arkime_field_by_exp("ip.dst");

    wise_load_wise_types();

    wiseExcludeDomains = arkime_config_str_list(NULL, "wiseExcludeDomains", ".in-addr.arpa;.ip6.arpa");
    for (i = 0; wiseExcludeDomains[i]; i++);
    wiseExcludeDomainsNum = i;
    wiseExcludeDomainsLen = ARKIME_SIZE_ALLOC("wiseExcludeDomainsLen", sizeof(int) * wiseExcludeDomainsNum);

    for (i = 0; wiseExcludeDomains[i]; i++) {
        wiseExcludeDomainsLen[i] = strlen(wiseExcludeDomains[i]);
    }

    if (wiseURL) {
        int wiseURLLen = strlen(wiseURL);
        if (wiseURLLen > 0 && wiseURL[wiseURLLen - 1] == '/') {
            wiseURL[wiseURLLen - 1] = 0;
        }
        wiseService = arkime_http_create_server(wiseURL, maxConns, maxRequests, 0);
    } else {
        char hoststr[200];
        snprintf(hoststr, sizeof(hoststr), "http://%s:%d", wiseHost, wisePort);
        wiseService = arkime_http_create_server(hoststr, maxConns, maxRequests, 0);
    }

    static char *headers[] = {"Expect:", NULL};
    arkime_http_set_headers(wiseService, headers);
    arkime_http_set_retries(wiseService, 1);
    arkime_http_set_timeout(wiseService, requestTimeout);

    arkime_plugins_register("wise", FALSE);

    arkime_plugins_set_cb("wise",
                          NULL,
                          NULL,
                          NULL,
                          wise_plugin_pre_save,
                          NULL,
                          NULL,
                          wise_plugin_exit,
                          NULL
                         );

    arkime_plugins_set_outstanding_cb("wise", wise_plugin_outstanding);

    int type;
    for (type = 0; type < INTEL_TYPE_SIZE; type++) {
        HASH_INIT(wih_, types[type].itemHash, arkime_string_hash_keyed, wise_item_cmp);
        DLL_INIT(wil_, &types[type].itemList);
    }
    g_timeout_add_seconds(1, wise_flush, 0);
    wise_load_fields();

    g_strlcpy(wiseGetURI, "/get?ver=2", sizeof(wiseGetURI));
}
