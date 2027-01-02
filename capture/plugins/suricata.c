/* suricata.c  -- Simple plugin that monitors local suricata alert.json
 *
 * Copyright 2018 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */


#include <sys/socket.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include "arkime.h"

/******************************************************************************/

extern ArkimeConfig_t        config;
extern ArkimeProtocol_t      mProtocols[ARKIME_MPROTOCOL_MAX];
extern int                   mProtocolCnt;

LOCAL GRegex     *slashslashRegex;

typedef struct suricataitem_t SuricataItem_t;
struct suricataitem_t {
    SuricataItem_t *items_next;
    uint8_t         sessionId[ARKIME_SESSIONID_LEN];
    time_t          timestamp;
    time_t          added;       // monotonic time it was read
    char           *flow_id;
    char           *action;
    uint32_t        gid;
    uint32_t        signature_id;
    uint32_t        rev;
    char           *signature;
    char           *category;
    char           *ndpi_proto;
    char           *ndpi_category;
    char           *ndpi_breed;
    GPtrArray      *ndpi_risks;
    uint32_t        severity;
    uint32_t        hash;
    uint16_t        flow_id_len;
    uint16_t        action_len;
    uint16_t        signature_len;
    uint16_t        category_len;
    int             mProtocol;
};

#define SURICATA_HASH_SIZE 7919

typedef struct suricatahead_t SuricataHead_t;
struct suricatahead_t {
    SuricataItem_t  *items[SURICATA_HASH_SIZE];
    ARKIME_LOCK_EXTERN(lock);
    uint32_t         cnt;
    uint16_t         num;
};


LOCAL char                  *suricataAlertFile;
LOCAL FILE                  *file;
LOCAL int                    lineSize = 0xffff;
LOCAL char                  *line;
LOCAL int                    lineLen;
LOCAL ino_t                  fileInode;
LOCAL off_t                  fileSize;

LOCAL int                    flowIdField;
LOCAL int                    actionField;
LOCAL int                    signatureField;
LOCAL int                    categoryField;
LOCAL int                    gidField;
LOCAL int                    signatureIdField;
LOCAL int                    severityField;
LOCAL int                    ndpiProtocolField;
LOCAL int                    ndpiCategoryField;
LOCAL int                    ndpiBreedField;
LOCAL int                    ndpiRiskField;

LOCAL int                    suricataExpireSeconds;
LOCAL uint32_t               suricataMaxAlerts;
LOCAL gboolean               suricataDetections;
LOCAL GHashTable            *detectionRules;    // "gid:sid" -> detection rule + 1
LOCAL ARKIME_LOCK_DEFINE(detectionRules);

extern int                   mProtocolIcmp;
extern int                   mProtocolIcmpv6;

SuricataHead_t alerts;

/******************************************************************************/
LOCAL void suricata_item_free(SuricataItem_t *item);
/******************************************************************************/
LOCAL void suricata_alerts_init()
{
    alerts.num = SURICATA_HASH_SIZE;
    ARKIME_LOCK_INIT(alerts.lock);
}
/******************************************************************************/
LOCAL int suricata_alerts_add(SuricataItem_t *item)
{
    SuricataItem_t *check, *parent = NULL;

    item->hash = arkime_session_hash(item->sessionId);
    int h = item->hash % alerts.num;

    struct timespec currentTime;
    clock_gettime(CLOCK_MONOTONIC_COARSE, &currentTime);
    item->added = currentTime.tv_sec;

    ARKIME_LOCK(alerts.lock);

    // Dup is same hash, signature_id, timestamp, mProtocol, and sessionId
    for (check = alerts.items[h]; check; parent = check, check = check->items_next) {
        if (check->hash == item->hash &&
            check->timestamp == item->timestamp &&
            check->mProtocol == item->mProtocol &&
            check->signature_id == item->signature_id &&
            memcmp(check->sessionId, item->sessionId, item->sessionId[0]) == 0) {

            // Dup, nothing new unless nDPI knows more about the flow by now
            if (!item->ndpi_proto && !item->ndpi_category && !item->ndpi_breed && !item->ndpi_risks) {
                ARKIME_UNLOCK(alerts.lock);
                return 0;
            }

            // The save callback reads items without the lock, so swap the item instead of changing it
            item->items_next = check->items_next;
            if (parent) {
                parent->items_next = item;
            } else {
                alerts.items[h] = item;
            }
            arkime_free_later(check, (GDestroyNotify)suricata_item_free);
            ARKIME_UNLOCK(alerts.lock);
            return 1;
        }
    }

    if (alerts.cnt >= suricataMaxAlerts) {
        ARKIME_UNLOCK(alerts.lock);
        LOG_RATE(60, "WARNING - Dropping suricata alerts, already have suricataMaxAlerts (%u) from the last suricataExpireMinutes", suricataMaxAlerts);
        return 0;
    }

    item->items_next = alerts.items[h];
    alerts.items[h] = item;
    alerts.cnt++;
    ARKIME_UNLOCK(alerts.lock);
    return 1;
}
/******************************************************************************/
// Called every second, each call checks some of the buckets so all are checked every minute
LOCAL void suricata_alerts_expire()
{
    static int h = 0;

    // A session can wait this long to be saved, and needs its alerts then
    int saveTimeout = 0;
    for (int m = ARKIME_MPROTOCOL_MIN; m < mProtocolCnt; m++)
        saveTimeout = MAX(saveTimeout, mProtocols[m].saveTimeout);

    struct timespec currentTime;
    clock_gettime(CLOCK_MONOTONIC_COARSE, &currentTime);
    const time_t oldest = currentTime.tv_sec - suricataExpireSeconds - saveTimeout - 60;

    // The save callback reads items without the lock, so free them later. All of them are
    // one entry since there is only room for so many.
    GPtrArray *expired = NULL;

    ARKIME_LOCK(alerts.lock);
    for (int i = 0; i < alerts.num / 60 + 1; i++) {
        SuricataItem_t **prev = &alerts.items[h];
        while (*prev) {
            SuricataItem_t *item = *prev;
            if (item->added >= oldest) {
                prev = &item->items_next;
                continue;
            }
            *prev = item->items_next;
            if (!expired)
                expired = g_ptr_array_new_with_free_func((GDestroyNotify)suricata_item_free);
            g_ptr_array_add(expired, item);
            alerts.cnt--;
        }
        h = (h + 1) % alerts.num;
    }
    ARKIME_UNLOCK(alerts.lock);

    arkime_free_later(expired, (GDestroyNotify)g_ptr_array_unref);
}
/******************************************************************************/
/*
 * Called by arkime when a session is about to be saved
 */
// Each signature is its own detection rule, so the detections dedup and group by signature
LOCAL int suricata_detection_rule(const SuricataItem_t *item)
{
    char key[24];
    snprintf(key, sizeof(key), "%u:%u", item->gid, item->signature_id);
    ARKIME_LOCK(detectionRules);
    // rule + 1, or -1 for a signature that couldn't be defined so it isn't tried on every alert
    const int cached = GPOINTER_TO_INT(g_hash_table_lookup(detectionRules, key));
    if (cached) {
        ARKIME_UNLOCK(detectionRules);
        return cached > 0 ? cached - 1 : -1;
    }

    char id[50];
    char spec[1500];
    static const char *severities[] = {"info", "high", "medium", "low"};
    if (arkime_detection_rule_count() >= ARKIME_DETECTION_MAX_RULES - 100) {
        LOG_RATE(300, "WARNING - Too many suricata signatures for their own detection rules, the rest share suricata.alert");
        snprintf(id, sizeof(id), "suricata.alert");
        snprintf(spec, sizeof(spec), "name:Suricata alert;ruleset:suricata;severity:medium");
    } else {
        snprintf(id, sizeof(id), "suricata.%u.%u", item->gid, item->signature_id);
        // The spec separates options with ;
        char *name = g_strndup(item->signature ? item->signature : id, MIN(item->signature_len ? item->signature_len : strlen(id), 500));
        g_strdelimit(name, ";", ',');
        char *category = g_strndup(item->category ? item->category : "", MIN(item->category_len, 200));
        g_strdelimit(category, ";", ',');
        snprintf(spec, sizeof(spec), "name:%s;category:%s;ruleset:suricata;severity:%s;sid:%u;rev:%u",
                 name, category, severities[item->severity <= 3 ? item->severity : 0], item->signature_id, MAX(item->rev, 1));
        g_free(name);
        g_free(category);
    }
    const int rule = arkime_detection_define(id, spec);
    g_hash_table_insert(detectionRules, g_strdup(key), GINT_TO_POINTER(rule >= 0 ? rule + 1 : -1));
    ARKIME_UNLOCK(detectionRules);
    return rule;
}
/******************************************************************************/
LOCAL void suricata_detection(ArkimeSession_t *session, const SuricataItem_t *item)
{
    ArkimeDetectionEvidence_t ev;
    arkime_detection_evidence_init(&ev);
    arkime_detection_evidence_int(&ev, "gid", item->gid);
    arkime_detection_evidence_int(&ev, "signature_id", item->signature_id);
    arkime_detection_evidence_int(&ev, "rev", item->rev);
    if (item->action)
        arkime_detection_evidence_str(&ev, "action", item->action, item->action_len);
    if (item->flow_id)
        arkime_detection_evidence_str(&ev, "flow_id", item->flow_id, item->flow_id_len);
    arkime_detection_add(session, suricata_detection_rule(item), item->signature, item->signature_len, &ev, NULL, 0);
}
/******************************************************************************/
LOCAL void suricata_plugin_save(ArkimeSession_t *session, int UNUSED(final))
{
    SuricataItem_t *item;
    int h = session->ses_hash % alerts.num;

    // suricata_alerts_expire removes old items, the packet times here can't be trusted to
    for (item = alerts.items[h]; item; item = item->items_next) {
        if (item->hash != session->ses_hash ||
            item->mProtocol != session->mProtocol ||
            session->firstPacket.tv_sec - 30 > item->timestamp ||
            session->lastPacket.tv_sec + 30 < item->timestamp ||
            memcmp(session->sessionId, item->sessionId, item->sessionId[0]) != 0) {

            // This isn't the item we are looking for
            continue;
        }

        if (item->signature)
            arkime_field_string_add(signatureField, session, item->signature, item->signature_len, TRUE);
        if (item->category)
            arkime_field_string_add(categoryField, session, item->category, item->category_len, TRUE);
        if (item->flow_id)
            arkime_field_string_add(flowIdField, session, item->flow_id, item->flow_id_len, TRUE);
        if (item->action)
            arkime_field_string_add(actionField, session, item->action, item->action_len, TRUE);
        arkime_field_int_add(gidField, session, item->gid);
        arkime_field_int_add(signatureIdField, session, item->signature_id);
        arkime_field_int_add(severityField, session, item->severity);
        if (item->ndpi_proto)
            arkime_field_string_add(ndpiProtocolField, session, item->ndpi_proto, -1, TRUE);
        if (item->ndpi_category)
            arkime_field_string_add(ndpiCategoryField, session, item->ndpi_category, -1, TRUE);
        if (item->ndpi_breed)
            arkime_field_string_add(ndpiBreedField, session, item->ndpi_breed, -1, TRUE);
        if (item->ndpi_risks) {
            for (guint r = 0; r < item->ndpi_risks->len; r++) {
                arkime_field_string_add(ndpiRiskField, session, g_ptr_array_index(item->ndpi_risks, r), -1, TRUE);
            }
        }

        if (suricataDetections)
            suricata_detection(session, item);
    }
}

/******************************************************************************/
/*
 * Called by arkime when arkime is quitting
 */
LOCAL void suricata_plugin_exit()
{
}
/******************************************************************************/
LOCAL void suricata_item_free(SuricataItem_t *item)
{
    if (item->action)
        g_free(item->action);
    if (item->signature)
        g_free(item->signature);
    if (item->category)
        g_free(item->category);
    if (item->flow_id)
        g_free(item->flow_id);
    if (item->ndpi_proto)
        g_free(item->ndpi_proto);
    if (item->ndpi_category)
        g_free(item->ndpi_category);
    if (item->ndpi_breed)
        g_free(item->ndpi_breed);
    if (item->ndpi_risks)
        g_ptr_array_free(item->ndpi_risks, TRUE);
    ARKIME_TYPE_FREE(SuricataItem_t, item);
}
/******************************************************************************/
LOCAL gboolean suricata_parse_ip(char *str, int len, struct in6_addr *v)
{
    char ch = str[len];
    str[len] = 0;

    if (memchr(str, '.', 4)) {
        struct in_addr addr;
        if (inet_aton(str, &addr) == 0) {
            str[len] = ch;
            return 0;
        }

        memset(v->s6_addr, 0, 8);
        ((uint32_t *)v->s6_addr)[2] = htonl(0xffff);
        ((uint32_t *)v->s6_addr)[3] = addr.s_addr;
    } else {
        if (inet_pton(AF_INET6, str, v) == 0) {
            str[len] = ch;
            return 0;
        }
    }
    str[len] = ch;
    return 1;
}
/******************************************************************************/
#define MATCH(_d, _str) out[i+1] == sizeof(_str) - 1 && memcmp(_str, _d + out[i], sizeof(_str) - 1) == 0
/******************************************************************************/
LOCAL void suricata_process_alert(char *data, int len, SuricataItem_t *item)
{
    uint32_t out[4 * 100];
    int rc;
    if ((rc = js0n((uint8_t *)data, len, out, sizeof(out))) != 0) {
        LOG("ERROR: Parse error %d >%.*s<\n", rc, len, data);
        fflush(stdout);
        return;
    }

    int i;
    for (i = 0; out[i] && out[i + 2]; i += 4) {
        if (config.debug > 2)
            LOG("  KEY %.*s DATA %.*s", out[i + 1], data + out[i], out[i + 3], data + out[i + 2]);

        if (MATCH(data, "action")) {
            item->action = g_strndup(data + out[i + 2], out[i + 3]);
            item->action_len = out[i + 3];
        } else if (MATCH(data, "gid")) {
            item->gid = atoi(data + out[i + 2]);
        } else if (MATCH(data, "signature_id")) {
            item->signature_id = atoi(data + out[i + 2]);
        } else if (MATCH(data, "rev")) {
            item->rev = atoi(data + out[i + 2]);
        } else if (MATCH(data, "signature")) {
            item->signature = g_regex_replace_literal(slashslashRegex, data + out[i + 2], out[i + 3], 0, "/", 0, NULL);
            item->signature_len = item->signature ? strlen(item->signature) : 0;
        } else if (MATCH(data, "severity")) {
            item->severity = atoi(data + out[i + 2]);
        } else if (MATCH(data, "category")) {
            item->category = g_strndup(data + out[i + 2], out[i + 3]);
            item->category_len = out[i + 3];
        }
    }

    if (config.debug && !item->signature) {
        LOG("Missing signature >%.*s<", len, data);
    }
}
/******************************************************************************/
/* flow_risk is an object keyed by nDPI risk id, each value an object with a "risk" name:
 *   "flow_risk": {"35": {"risk": "Susp Entropy", "severity": "Low", ...}}
 */
LOCAL void suricata_process_ndpi_risk(char *data, int len, SuricataItem_t *item)
{
    uint32_t out[4 * 100];
    int rc;
    if ((rc = js0n((uint8_t *)data, len, out, sizeof(out))) != 0) {
        LOG("ERROR: Parse error %d >%.*s<\n", rc, len, data);
        fflush(stdout);
        return;
    }

    int i;
    for (i = 0; out[i] && out[i + 2]; i += 4) {
        char *rdata = data + out[i + 2];
        int   rlen = out[i + 3];

        if (rlen < 2 || rdata[0] != '{')
            continue;

        uint32_t rout[4 * 100];
        if (js0n((uint8_t *)rdata, rlen, rout, sizeof(rout)) != 0)
            continue;

        int j;
        for (j = 0; rout[j] && rout[j + 2]; j += 4) {
            if (rout[j + 1] == 4 && memcmp("risk", rdata + rout[j], 4) == 0) {
                if (!item->ndpi_risks)
                    item->ndpi_risks = g_ptr_array_new_with_free_func(g_free);
                /* nDPI writes "/" as "\/", for example "ALPN\/SNI Mismatch" */
                char *risk = g_regex_replace_literal(slashslashRegex, rdata + rout[j + 2], rout[j + 3], 0, "/", 0, NULL);
                if (risk)
                    g_ptr_array_add(item->ndpi_risks, risk);
            }
        }
    }
}
/******************************************************************************/
/* The ndpi object that the Suricata nDPI plugin adds to eve records with a flow */
LOCAL void suricata_process_ndpi(char *data, int len, SuricataItem_t *item)
{
    uint32_t out[4 * 100];
    int rc;
    if ((rc = js0n((uint8_t *)data, len, out, sizeof(out))) != 0) {
        LOG("ERROR: Parse error %d >%.*s<\n", rc, len, data);
        fflush(stdout);
        return;
    }

    int i;
    for (i = 0; out[i] && out[i + 2]; i += 4) {
        if (config.debug > 2)
            LOG("  NDPI KEY %.*s DATA %.*s", out[i + 1], data + out[i], out[i + 3], data + out[i + 2]);

        if (MATCH(data, "proto")) {
            if (!item->ndpi_proto)
                item->ndpi_proto = g_regex_replace_literal(slashslashRegex, data + out[i + 2], out[i + 3], 0, "/", 0, NULL);
        } else if (MATCH(data, "category")) {
            if (!item->ndpi_category)
                item->ndpi_category = g_regex_replace_literal(slashslashRegex, data + out[i + 2], out[i + 3], 0, "/", 0, NULL);
        } else if (MATCH(data, "breed")) {
            if (!item->ndpi_breed)
                item->ndpi_breed = g_regex_replace_literal(slashslashRegex, data + out[i + 2], out[i + 3], 0, "/", 0, NULL);
        } else if (MATCH(data, "flow_risk")) {
            suricata_process_ndpi_risk(data + out[i + 2], out[i + 3], item);
        }
    }
}
/******************************************************************************/
LOCAL void suricata_process()
{
    if (lineLen < 50)
        return;

    uint32_t out[4 * 100]; // Can have up to 100 elements at any level
    int rc;
    if ((rc = js0n((uint8_t *)line, lineLen, out, sizeof(out))) != 0) {
        if (rc > 0)
            LOG("ERROR: Parse error at character pos %d (%c)(%u) >%.*s<\n", rc - 1, line[rc - 1], (uint8_t)line[rc - 1], lineLen, line);
        else
            LOG("ERROR: Parse error %d >%.*s<\n", rc, lineLen, line);
        fflush(stdout);
        return;
    }

    struct timespec currentTime;
    clock_gettime(CLOCK_REALTIME_COARSE, &currentTime);

    SuricataItem_t *item = ARKIME_TYPE_ALLOC0(SuricataItem_t);

    struct in6_addr srcIp;
    struct in6_addr dstIp;
    uint16_t        srcPort = 0;
    uint16_t        dstPort = 0;
    uint16_t        vlan = 0;
    gboolean        srcIpOk = FALSE;
    gboolean        dstIpOk = FALSE;

    memset(&srcIp, 0, sizeof(srcIp));
    memset(&dstIp, 0, sizeof(dstIp));

    int i;
    for (i = 0; out[i] && out[i + 2]; i += 4) {
        if (config.debug > 2)
            LOG("KEY %.*s DATA %.*s", out[i + 1], line + out[i], out[i + 3], line + out[i + 2]);

        if (MATCH(line, "timestamp")) {
            struct tm tm;
            memset(&tm, 0, sizeof(tm));
            if (strptime(line + out[i + 2], "%Y-%m-%dT%H:%M:%S", &tm) == NULL) {
                if (config.debug)
                    LOG("WARNING - Couldn't parse suricata timestamp %.*s", out[i + 3], line + out[i + 2]);
                continue;
            }
            item->timestamp = timegm(&tm);

            if (out[i + 3] > 30) {
                const char *t = line + out[i + 2];
                int offset = (t[27] - '0') * 10 * 3600 +
                             (t[28] - '0') * 3600 +
                             (t[29] - '0') * 10 * 60 +
                             (t[30] - '0') * 60;
                if (t[26] == '-')
                    offset *= -1;
                item->timestamp -= offset;
            }

            if (config.debug > 2) {
                char buf[100];
                ctime_r(&item->timestamp, buf);
                LOG("Parsed date  = %24.24s from %lu which %s >= %lu", buf, item->timestamp,
                    item->timestamp >= currentTime.tv_sec - suricataExpireSeconds ? "is" : "is not",
                    currentTime.tv_sec - suricataExpireSeconds);
            }

            if (item->timestamp < currentTime.tv_sec - suricataExpireSeconds) {
                suricata_item_free(item);
                return;
            }
        } else if (MATCH(line, "event_type")) {
            if (strncmp("alert", line + out[i + 2], 5) != 0) {
                suricata_item_free(item);
                return;
            }
        } else if (MATCH(line, "src_ip")) {
            srcIpOk = suricata_parse_ip(line + out[i + 2], out[i + 3], &srcIp);
        } else if (MATCH(line, "src_port")) {
            int p = arkime_atoin(line + out[i + 2], out[i + 3]);
            if (p < 0 || p > 65535) {
                suricata_item_free(item);
                return;
            }
            srcPort = (uint16_t)p;
        } else if (MATCH(line, "dest_ip")) {
            dstIpOk = suricata_parse_ip(line + out[i + 2], out[i + 3], &dstIp);
        } else if (MATCH(line, "dest_port")) {
            int p = arkime_atoin(line + out[i + 2], out[i + 3]);
            if (p < 0 || p > 65535) {
                suricata_item_free(item);
                return;
            }
            dstPort = (uint16_t)p;
        } else if (MATCH(line, "flow_id")) {
            item->flow_id = g_strndup(line + out[i + 2], out[i + 3]);
            item->flow_id_len = out[i + 3];
        } else if (MATCH(line, "proto")) {
            // Match on protocol by name or by
            // IANA number: https://www.iana.org/assignments/protocol-numbers/protocol-numbers.xhtml
            if (strncmp("TCP", line + out[i + 2], 3) == 0 || strncmp("006", line + out[i + 2], 3) == 0)
                item->mProtocol = mProtocolTcp;
            else if (strncmp("UDP", line + out[i + 2], 3) == 0 || strncmp("017", line + out[i + 2], 3) == 0)
                item->mProtocol = mProtocolUdp;
            else if (strncmp("ICMP", line + out[i + 2], 4) == 0 || strncmp("001", line + out[i + 2], 3) == 0)
                item->mProtocol = mProtocolIcmp;
            else {
                suricata_item_free(item);
                return;
            }
        } else if (MATCH(line, "alert")) {
            suricata_process_alert(line + out[i + 2], out[i + 3], item);
        } else if (MATCH(line, "ndpi")) {
            suricata_process_ndpi(line + out[i + 2], out[i + 3], item);
        } else if (MATCH(line, "vlan")) {
            if (*(line + out[i + 2]) == '[') {
                vlan = arkime_atoin(line + out[i + 2] + 1, out[i + 3] - 1);
            } else {
                vlan = arkime_atoin(line + out[i + 2], out[i + 3]);
            }
        }
    }

    if (!srcIpOk || !dstIpOk) {
        if (config.debug)
            LOG("WARNING - Suricata alert missing/invalid src or dst ip");
        suricata_item_free(item);
        return;
    }

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wstrict-aliasing"
    if (IN6_IS_ADDR_V4MAPPED(&srcIp)) {
        arkime_session_id(item->sessionId, ARKIME_V6_TO_V4(srcIp), htons(srcPort), ARKIME_V6_TO_V4(dstIp), htons(dstPort), vlan, 0);
    } else {
        arkime_session_id6(item->sessionId, srcIp.s6_addr, htons(srcPort), dstIp.s6_addr, htons(dstPort), vlan, 0);
        if (item->mProtocol == mProtocolIcmp)
            item->mProtocol = mProtocolIcmpv6;
    }
#pragma GCC diagnostic pop

    if (!suricata_alerts_add(item)) {
        suricata_item_free(item);
    }
}
/******************************************************************************/
LOCAL void suricata_read()
{
    while (fgets(line + lineLen, lineSize - lineLen, file)) {
        lineLen = strlen(line);
        if (lineLen > 0 && line[lineLen - 1] == '\n') {
            suricata_process();
            lineLen = 0;
        } else if (lineLen == lineSize - 1) {
            if (lineSize >= 0x1000000) {
                LOG("WARNING - Suricata line too long, skipping");
                lineLen = 0;
                continue;
            }
            lineSize *= 1.5;
            ARKIME_SIZE_REALLOC("line", line, lineSize);
        }
    }
    clearerr(file);

}
/******************************************************************************/
LOCAL void suricata_open(const struct stat *sb)
{
    static int printedError;

    file = fopen(suricataAlertFile, "r");
    if (!file) {
        if (!printedError) {
            LOG("ERROR - Permissions problem, can't open suricataAlertFile '%s'", suricataAlertFile);
            printedError = 1;
        }
        return;
    }

    // Change to non blocking
    int fd = fileno(file);
    int flags = fcntl(fd, F_GETFL, 0);
    flags |= O_NONBLOCK;
    fcntl(fd, F_SETFL, flags);

    printedError = 0;
    fileInode = sb->st_ino;
    suricata_read();
    lineLen = 0;
}
/******************************************************************************/
LOCAL void suricata_close()
{
    fclose(file);
    file = NULL;
    fileInode = 0;
    lineLen = 0;
}
/******************************************************************************/
LOCAL gboolean suricata_timer(gpointer UNUSED(user_data))
{
    static int printedError;
    struct stat sb;

    suricata_alerts_expire();

    int rc = stat(suricataAlertFile, &sb);

    if (rc < 0) {
        if (!printedError) {
            LOG("ERROR - Can't access suricataAlertFile '%s' : %s\n", suricataAlertFile, strerror(errno));
            printedError = 1;
        }
        if (file) {
            // File disappeared
            suricata_read();
            suricata_close();
        }
        return G_SOURCE_CONTINUE;
    }

    if (file && fileInode != sb.st_ino) {
        // File has a new inode, old was moved/deleted
        suricata_read();
        suricata_close();
    }

    if (!file) {
        // New file
        suricata_open(&sb);
        fileSize = sb.st_size;
    } else if (fileSize < sb.st_size) {
        // File got bigger
        suricata_read();
        fileSize = sb.st_size;
    } else if (fileSize > sb.st_size) {
        // File got smaller
        suricata_read();
        suricata_close();
        suricata_open(&sb);
        fileSize = sb.st_size;
    }

    printedError = 0;
    return G_SOURCE_CONTINUE;
}
/******************************************************************************/
/*
 * Called by arkime when the plugin is loaded
 */
void arkime_plugin_init()
{
    line = ARKIME_SIZE_ALLOC("line", lineSize);

    suricataAlertFile     = arkime_config_str(NULL, "suricataAlertFile", NULL);
    suricataExpireSeconds = arkime_config_int(NULL, "suricataExpireMinutes", 60, 10, 0xffffff) * 60;
    suricataMaxAlerts     = arkime_config_int(NULL, "suricataMaxAlerts", 1000000, 1000, 0x7fffffff);
    suricataDetections    = arkime_config_boolean(NULL, "suricataDetections", TRUE);
    detectionRules        = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);

    suricata_alerts_init();

    if (!suricataAlertFile)
        CONFIGEXIT("No suricataAlertFile set");

    arkime_plugins_register("suricata", FALSE);

    arkime_plugins_set_cb("suricata",
                          NULL,
                          NULL,
                          NULL,
                          NULL,
                          suricata_plugin_save,
                          NULL,
                          suricata_plugin_exit,
                          NULL
                         );

    flowIdField = arkime_field_define("suricata", "termfield",
                                      "suricata.flowId", "Flow Id", "suricata.flowId",
                                      "Suricata Flow Id",
                                      ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    actionField = arkime_field_define("suricata", "termfield",
                                      "suricata.action", "Action", "suricata.action",
                                      "Suricata Action",
                                      ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    signatureField = arkime_field_define("suricata", "termfield",
                                         "suricata.signature", "Signature", "suricata.signature",
                                         "Suricata Signature",
                                         ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                         (char *)NULL);

    categoryField = arkime_field_define("suricata", "termfield",
                                        "suricata.category", "Category", "suricata.category",
                                        "Suricata Category",
                                        ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                        (char *)NULL);

    gidField = arkime_field_define("suricata", "integer",
                                   "suricata.gid", "Gid", "suricata.gid",
                                   "Suricata Gid",
                                   ARKIME_FIELD_TYPE_INT_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                   (char *)NULL);

    signatureIdField = arkime_field_define("suricata", "integer",
                                           "suricata.signatureId", "Signature Id", "suricata.signatureId",
                                           "Suricata Signature Id",
                                           ARKIME_FIELD_TYPE_INT_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                           (char *)NULL);

    severityField = arkime_field_define("suricata", "integer",
                                        "suricata.severity", "Severity", "suricata.severity",
                                        "Suricata Severity",
                                        ARKIME_FIELD_TYPE_INT_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                        (char *)NULL);

    ndpiProtocolField = arkime_field_define("suricata", "termfield",
                                            "suricata.ndpi.protocol", "nDPI Protocol", "suricata.ndpiProtocol",
                                            "Suricata nDPI Protocol",
                                            ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                            (char *)NULL);

    ndpiCategoryField = arkime_field_define("suricata", "termfield",
                                            "suricata.ndpi.category", "nDPI Category", "suricata.ndpiCategory",
                                            "Suricata nDPI Category",
                                            ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                            (char *)NULL);

    ndpiBreedField = arkime_field_define("suricata", "termfield",
                                         "suricata.ndpi.breed", "nDPI Breed", "suricata.ndpiBreed",
                                         "Suricata nDPI Breed",
                                         ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                         (char *)NULL);

    ndpiRiskField = arkime_field_define("suricata", "termfield",
                                        "suricata.ndpi.risk", "nDPI Risk", "suricata.ndpiRisk",
                                        "Suricata nDPI Flow Risk",
                                        ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                        (char *)NULL);

    slashslashRegex = g_regex_new("\\\\/", 0, 0, 0);

    g_timeout_add_seconds(1, suricata_timer, 0);
    suricata_timer(NULL);
}
