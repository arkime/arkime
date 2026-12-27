/* Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"
#include <arpa/inet.h>
#include <sys/socket.h>

//#define DNSDEBUG 1

#define MAX_IPS 2000

#define DEFAULT_JSON_LEN 200
#define HOST_IP_JSON_LEN 800 // worst case: 255-char host emits ~258 bytes plus up to ~512 in hostTokens
#define ANSWER_JSON_LEN 200
#define DNS_MAX_JSON_SIZE 200000
#define DNS_MAX_MSG_JSON_SIZE 2000000 // well above any real message, bounds crafted answer floods
#define DNS_MAX_NSEC_TYPES 256
#define DNS_HEADER_LEN 12
#define DNS_MIN_LEN 17 // header and the smallest question
#define DNS_MAX_CAA_LEN 8192 // Lucene rejects a document with a term over 32766 bytes

#define FNV_OFFSET ((uint32_t)0x811c9dc5)
#define FNV_PRIME ((uint32_t)0x01000193)

LOCAL  char                 *qclasses[] = {
    [1]   = "IN",
    [2]   = "CS",
    [3]   = "CH",
    [4]   = "HS",
    [255] = "ANY"
};

//https://en.wikipedia.org/wiki/List_of_DNS_record_types
LOCAL  char                 *qtypes[] = {
    [1]   = "A",
    [2]   = "NS",
    [3]   = "MD",
    [4]   = "MF",
    [5]   = "CNAME",
    [6]   = "SOA",
    [7]   = "MB",
    [8]   = "MG",
    [9]   = "MR",
    [10]  = "NULL",
    [11]  = "WKS",
    [12]  = "PTR",
    [13]  = "HINFO",
    [14]  = "MINFO",
    [15]  = "MX",
    [16]  = "TXT",
    [17]  = "RP",
    [18]  = "AFSDB",
    [19]  = "X25",
    [20]  = "ISDN",
    [21]  = "RT",
    [22]  = "NSAP",
    [23]  = "NSAPPTR",
    [24]  = "SIG",
    [25]  = "KEY",
    [26]  = "PX",
    [27]  = "GPOS",
    [28]  = "AAAA",
    [29]  = "LOC",
    [30]  = "NXT",
    [31]  = "EID",
    [32]  = "NIMLOC",
    [33]  = "SRV",
    [34]  = "ATMA",
    [35]  = "NAPTR",
    [36]  = "KX",
    [37]  = "CERT",
    [38]  = "A6",
    [39]  = "DNAME",
    [40]  = "SINK",
    [41]  = "OPT",
    [42]  = "APL",
    [43]  = "DS",
    [44]  = "SSHFP",
    [46]  = "RRSIG",
    [47]  = "NSEC",
    [48]  = "DNSKEY",
    [49]  = "DHCID",
    [50]  = "NSEC3",
    [51]  = "NSEC3PARAM",
    [52]  = "TLSA",
    [55]  = "HIP",
    [65]  = "HTTPS",
    [99]  = "SPF",
    [108] = "EUI48",
    [109] = "EUI64",
    [249] = "TKEY",
    [250] = "TSIG",
    [251] = "IXFR",
    [252] = "AXFR",
    [253] = "MAILB",
    [254] = "MAILA",
    [255] = "ANY",
    [256] = "URI",
    [257] = "CAA",
};

LOCAL  char                 *rcodes[24] = {"NOERROR", "FORMERR", "SERVFAIL", "NXDOMAIN", "NOTIMPL", "REFUSED", "YXDOMAIN", "YXRRSET", "NXRRSET", "NOTAUTH", "NOTZONE", "DSOTYPENI", "12", "13", "14", "15", "BADSIG_VERS", "BADKEY", "BADTIME", "BADMODE", "BADNAME", "BADALG", "BADTRUNC", "BADCOOKIE"};
LOCAL  char                 *opcodes[16] = {"QUERY", "IQUERY", "STATUS", "3", "NOTIFY", "UPDATE", "DSO Message", "7", "8", "9", "10", "11", "12", "13", "14", "15"};
LOCAL  char                 *flagsStr[7] = {"AA", "TC", "RD", "RA", "Z", "AD", "CD"};

#include "dns_info.h"

typedef HASH_VAR(t_, DNSHash_t, DNSHead_t, 1);
typedef HASH_VAR(t_, DNSHashStd_t, DNSHead_t, 10);

extern ArkimeConfig_t        config;
LOCAL  int                   dnsField;
LOCAL  int                   dnsHostField;
LOCAL  int                   dnsHostMailserverField;
LOCAL  int                   dnsHostNameserverField;
LOCAL  int                   dnsPunyField;
LOCAL  int                   dnsStatusField;
LOCAL  int                   dnsOpcodeField;
LOCAL  int                   dnsQueryTypeField;
LOCAL  int                   dnsQueryClassField;
LOCAL  int                   dnsQueryHostField;

LOCAL  char                  dnsOutputAnswers;

LOCAL  int                   parseDNSRecordAll;

LOCAL  int                   queryEvent;
LOCAL  int                   answerEvent;
LOCAL  int                   responseEvent;

// forward declarations
LOCAL void dns_save(BSB *jbsb, ArkimeFieldObject_t *object, struct arkime_session *session);
LOCAL void dns_free_object(ArkimeFieldObject_t *object);
LOCAL uint32_t dns_hash(const void *key);
LOCAL int dns_cmp(const void *keyv, const void *elementv);

LOCAL char                  *root = "<root>";

/******************************************************************************/
// mDNS (RFC 6762 §16) and LLMNR (RFC 4795 §2.1) names are UTF-8 and DNS-SD instance
// names are free-form text, so a raw UTF-8 name there isn't a bad hostname
LOCAL gboolean dns_utf8_names(ArkimeSession_t *session)
{
    return arkime_session_has_protocol(session, "mdns") || arkime_session_has_protocol(session, "llmnr");
}
/******************************************************************************/
// Is the label valid UTF-8 made only of characters an analyst can see. Control, format
// (bidi overrides, zero width space, BOM), private use, unassigned and line/paragraph
// separator characters are not, except the zero width joiners emoji and some scripts need.
LOCAL gboolean dns_label_utf8_visible(const char *label, int nlen)
{
    // g_utf8_validate also rejects an embedded NUL within nlen
    if (!g_utf8_validate(label, nlen, NULL))
        return FALSE;

    for (const char *p = label; p < label + nlen; p = g_utf8_next_char(p)) {
        const gunichar uc = g_utf8_get_char(p);
        switch (g_unichar_type(uc)) {
        case G_UNICODE_FORMAT:
            if (uc == 0x200c || uc == 0x200d) // ZWNJ, ZWJ
                break;
            return FALSE;
        case G_UNICODE_CONTROL:
        case G_UNICODE_UNASSIGNED:
        case G_UNICODE_PRIVATE_USE:
        case G_UNICODE_SURROGATE:
        case G_UNICODE_LINE_SEPARATOR:
        case G_UNICODE_PARAGRAPH_SEPARATOR:
            return FALSE;
        default:
            break;
        }
    }
    return TRUE;
}
/******************************************************************************/
// Copy a label as is when it is printable ASCII or visible UTF-8, otherwise escape
// each byte cat -v style. Sets *rawUtf8 when a kept label isn't plain ASCII.
LOCAL int dns_name_element(BSB *nbsb, BSB *bsb, int *rawUtf8)
{
    int nlen = 0;
    BSB_IMPORT_u08(*bsb, nlen);

    if (nlen == 0 || nlen > BSB_REMAINING(*bsb)) {
        return 1;
    }

    const uint8_t *label = BSB_WORK_PTR(*bsb);
    gboolean highBit = FALSE;
    gboolean keep = TRUE;
    for (int j = 0; j < nlen; j++) {
        if (label[j] >= 0x80) {
            highBit = TRUE;
        } else if (label[j] < 0x20 || label[j] == 0x7f) {
            keep = FALSE;
            break;
        }
    }

    if (keep && highBit)
        keep = dns_label_utf8_visible((const char *)label, nlen);

    if (keep) {
        BSB_EXPORT_ptr(*nbsb, label, nlen);
        BSB_IMPORT_skip(*bsb, nlen);
        if (highBit)
            *rawUtf8 = 1;
        return 0;
    }

    for (int j = 0; j < nlen; j++) {
        uint8_t c = 0;
        BSB_IMPORT_u08(*bsb, c);

        if (!isascii(c)) {
            BSB_EXPORT_u08(*nbsb, 'M');
            BSB_EXPORT_u08(*nbsb, '-');
            c = toascii(c);
        }
        if (!isprint(c)) {
            BSB_EXPORT_u08(*nbsb, '^');
            c ^= 0x40;
        }

        BSB_EXPORT_u08(*nbsb, c);
    }

    return 0;
}
/******************************************************************************/
LOCAL char *dns_name(ArkimeSession_t *session, const uint8_t *full, int fulllen, BSB *inbsb, char *name, int *namelen)
{
    BSB  nbsb;
    int  didPointer = 0;
    int  wireLen = 1; // RFC 1035 255 limit includes the terminating 0
    BSB  tmpbsb;
    BSB *curbsb;
    int  rawUtf8 = 0;

    BSB_INIT(nbsb, name, *namelen - 1);

    curbsb = inbsb;

    while (BSB_REMAINING(*curbsb)) {
        uint8_t ch = 0;
        BSB_IMPORT_u08(*curbsb, ch);

        if (ch == 0)
            break;

        BSB_EXPORT_rewind(*curbsb, 1);

        if ((ch & 0xc0) == 0xc0) {
            if (didPointer > 10) {
                arkime_session_add_tag(session, "dns:bad-pointer-loop");
                return 0;
            }
            didPointer++;
            int tpos = 0;
            BSB_IMPORT_u16(*curbsb, tpos);
            tpos &= 0x3fff;

            if (tpos >= fulllen)
                return 0;

            BSB_INIT(tmpbsb, full + tpos, fulllen - tpos);
            curbsb = &tmpbsb;
            continue;
        }

        if (ch & 0xc0) {
            // 0x40 and 0x80 are reserved label types (RFC 1035 4.1.4), not pointers
            return 0;
        }

        // Count labels reached through pointers too, so the total work per name is bounded
        wireLen += 1 + ch;
        if (wireLen > 255) {
            arkime_session_add_tag(session, "dns:name-too-long");
            return 0;
        }

        if (BSB_LENGTH(nbsb)) {
            BSB_EXPORT_u08(nbsb, '.');
        }

        if (dns_name_element(&nbsb, curbsb, &rawUtf8) && BSB_LENGTH(nbsb))
            BSB_EXPORT_rewind(nbsb, 1); // Remove last .
    }

    // Plain DNS sends international names as punycode, so raw UTF-8 is unusual there
    if (rawUtf8 && !dns_utf8_names(session))
        arkime_session_add_tag(session, "dns:raw-utf8");

    *namelen = BSB_LENGTH(nbsb);
    // Write null terminator directly since BSB was initialized 1 byte short to guarantee room
    name[*namelen] = 0;
    return name;
}
/******************************************************************************/
// g_hostname_to_unicode for a dns_name result, NULL when it isn't a valid hostname.
// A name with raw UTF-8 is returned as sent, only lowercased: the IDNA mapping would
// fold fullwidth letters to ASCII, turn ideographic full stops into label dots and
// drop zero width characters, so what is saved wouldn't be the name on the wire.
// Decoded punycode is lowercased too, the lowercase host fields are searched that way.
LOCAL char *dns_hostname(const char *name, int namelen)
{
    char *host = g_hostname_to_unicode(name);
    if (!host)
        return NULL;

    gboolean rawUtf8 = FALSE;
    for (int i = 0; i < namelen; i++) {
        if ((uint8_t)name[i] >= 0x80) {
            rawUtf8 = TRUE;
            break;
        }
    }

    char *lower = NULL;
    if (rawUtf8) {
        lower = g_utf8_strdown(name, namelen);
    } else {
        for (const char *p = host; *p; p++) {
            if ((uint8_t)*p >= 0x80) {
                lower = g_utf8_strdown(host, -1);
                break;
            }
        }
    }

    if (lower) {
        g_free(host);
        host = lower;
    }
    return host;
}
/******************************************************************************/
// Real HTTPS records have a few params and alpn/hint values
#define DNS_SVCB_MAX 16
/******************************************************************************/
// Upper bound of what an https answer writes into the session JSON, strings can escape to 6x
LOCAL int dns_svcb_json_len(DNSSVCBRData_t *svcb)
{
    int len = 32 + strlen(svcb->dname) * 6;
    DNSSVCBRDataFieldValue_t *fieldValue;
    DLL_FOREACH(t_, &(svcb->fieldValues), fieldValue) {
        switch (fieldValue->key) {
        case SVCB_PARAM_KEY_ALPN: {
            GPtrArray *alpnValues = (GPtrArray *)fieldValue->value;
            len += 8;
            for (guint i = 0; i < alpnValues->len; i++)
                len += strlen(g_ptr_array_index(alpnValues, i)) * 6 + 1;
            break;
        }
        case SVCB_PARAM_KEY_IPV4_HINT:
            len += 12 + ((GArray *)fieldValue->value)->len * 16;
            break;
        case SVCB_PARAM_KEY_IPV6_HINT:
            len += 12 + ((GPtrArray *)fieldValue->value)->len * 46;
            break;
        default:
            len += 16;
        }
    }
    return len;
}
/******************************************************************************/
LOCAL DNSSVCBRData_t *dns_parser_rr_svcb(ArkimeSession_t *session, const uint8_t *data, int length)
{
    if (length < 3)
        return NULL;

    DNSSVCBRData_t *svcbData = ARKIME_TYPE_ALLOC0(DNSSVCBRData_t);

    BSB bsb;
    BSB_INIT(bsb, data, length);
    BSB_IMPORT_u16(bsb, svcbData->priority);

    char namebuf[8001];
    int namelen = sizeof(namebuf);
    const char *name = dns_name(session, data, length, &bsb, namebuf, &namelen);

    if (BSB_IS_ERROR(bsb) || !name) {
        ARKIME_TYPE_FREE(DNSSVCBRData_t, svcbData);
        return NULL;
    }

    if (!namelen) {
        svcbData->dname = g_strdup(".");
        namelen = 1;
    } else {
        svcbData->dname = dns_hostname(name, namelen);
        if (!svcbData->dname) {
            // Keep the raw name if it can be stored
            if (!g_utf8_validate(name, namelen, NULL)) {
                ARKIME_TYPE_FREE(DNSSVCBRData_t, svcbData);
                return NULL;
            }
            svcbData->dname = g_strndup(name, namelen);
        }
    }

    DLL_INIT(t_, &(svcbData->fieldValues));

    while (BSB_REMAINING(bsb) >= 4 && !BSB_IS_ERROR(bsb)) {
        if (DLL_COUNT(t_, &(svcbData->fieldValues)) >= DNS_SVCB_MAX) {
            arkime_session_add_tag(session, "dns:svcb-truncated");
            break;
        }
        uint16_t key = 0;
        BSB_IMPORT_u16(bsb, key);
        uint16_t len = 0;
        BSB_IMPORT_u16(bsb, len);

#ifdef DNSDEBUG
        LOG("DNSDEBUG: HTTPS key: %u, len: %u", key, len);
#endif

        if (len > BSB_REMAINING(bsb)) {
            return svcbData;
        }

        DNSSVCBRDataFieldValue_t *fieldValue = ARKIME_TYPE_ALLOC0(DNSSVCBRDataFieldValue_t);

        uint8_t *ptr = BSB_WORK_PTR(bsb);

        switch (key) {
        case SVCB_PARAM_KEY_ALPN: { // alpn
            fieldValue->key = SVCB_PARAM_KEY_ALPN;
            fieldValue->value = (void *)g_ptr_array_new_with_free_func(g_free);

            BSB absb;
            BSB_INIT(absb, ptr, len);
            while (BSB_REMAINING(absb) > 1 && !BSB_IS_ERROR(absb)) {
                if (((GPtrArray *)fieldValue->value)->len >= DNS_SVCB_MAX) {
                    arkime_session_add_tag(session, "dns:svcb-truncated");
                    break;
                }
                uint8_t alen = 0;
                BSB_IMPORT_u08(absb, alen);

                uint8_t *aptr = NULL;
                BSB_IMPORT_ptr(absb, aptr, alen);

                if (aptr) {
                    char *alpn = g_strndup((const char *)aptr, alen);
                    g_ptr_array_add((GPtrArray *)fieldValue->value, alpn);
#ifdef DNSDEBUG
                    LOG("DNSDEBUG: HTTPS alpn=%s", alpn);
#endif
                }
            }
        }
        break;
        case SVCB_PARAM_KEY_PORT: { // port
            if (len != 2)
                break;
            uint16_t port = (ptr[0] << 8) | ptr[1];
            fieldValue->key = SVCB_PARAM_KEY_PORT;
            fieldValue->value = ARKIME_TYPE_ALLOC(uint16_t);
            *(uint16_t *)fieldValue->value = port;
#ifdef DNSDEBUG
            LOG("DNSDEBUG: HTTPS port=%u", *(uint16_t *)fieldValue->value);
#endif
        }
        break;
        case SVCB_PARAM_KEY_IPV4_HINT: { // ipv4hint
            fieldValue->key = SVCB_PARAM_KEY_IPV4_HINT;
            fieldValue->value = (void *)g_array_sized_new(FALSE, FALSE, sizeof(uint32_t), 2);

            BSB absb;
            BSB_INIT(absb, ptr, len);
            while (BSB_REMAINING(absb) > 3 && !BSB_IS_ERROR(absb)) {
                if (((GArray *)fieldValue->value)->len >= DNS_SVCB_MAX) {
                    arkime_session_add_tag(session, "dns:svcb-truncated");
                    break;
                }
                const uint8_t *aptr = NULL;
                BSB_IMPORT_ptr(absb, aptr, 4);

                if (aptr) {
                    uint32_t ip = ((uint32_t)(aptr[3]) << 24) | ((uint32_t)(aptr[2]) << 16) | ((uint32_t)(aptr[1]) << 8) | (uint32_t)(aptr[0]);
                    g_array_append_val((GArray *)fieldValue->value, ip);
#ifdef DNSDEBUG
                    LOG("DNSDEBUG: HTTPS ipv4hint=%u.%u.%u.%u", ip & 0xff, (ip >> 8) & 0xff, (ip >> 16) & 0xff, (ip >> 24) & 0xff);
#endif
                }
            }
        }
        break;
        case SVCB_PARAM_KEY_IPV6_HINT: {// ipv6hint
            fieldValue->key = SVCB_PARAM_KEY_IPV6_HINT;
            fieldValue->value = (void *)g_ptr_array_new_with_free_func(g_free);

            BSB absb;
            BSB_INIT(absb, ptr, len);
            while (BSB_REMAINING(absb) > 15 && !BSB_IS_ERROR(absb)) {
                if (((GPtrArray *)fieldValue->value)->len >= DNS_SVCB_MAX) {
                    arkime_session_add_tag(session, "dns:svcb-truncated");
                    break;
                }
                uint8_t *aptr = NULL;
                BSB_IMPORT_ptr(absb, aptr, 16);

                if (aptr) {
                    void *ip6 = g_memdup((const void *)aptr, sizeof(struct in6_addr));
                    g_ptr_array_add((GPtrArray *)fieldValue->value, ip6);
#ifdef DNSDEBUG
                    char ipbuf[INET6_ADDRSTRLEN];
                    inet_ntop(AF_INET6, ip6, ipbuf, sizeof(ipbuf));
                    LOG("DNSDEBUG: HTTPS ipv6hint=%s", ipbuf);
#endif
                }
            }
        }
        break;
        }
        BSB_IMPORT_skip(bsb, len);

        DLL_PUSH_TAIL(t_, &(svcbData->fieldValues), fieldValue);
    }

    return svcbData;
}
/******************************************************************************/
// punyHosts is keyed on the lower case name
LOCAL void dns_add_puny(ArkimeSession_t *session, DNS_t *dns, const char *name, int len, int *jsonLen)
{
    ArkimeString_t *hstring;
    char           *lower = g_ascii_strdown(name, len);

    HASH_FIND(s_, *(dns->punyHosts), lower, hstring);
    if (hstring) {
        g_free(lower);
        return;
    }

    hstring = ARKIME_TYPE_ALLOC0(ArkimeString_t);
    hstring->str = lower;
    hstring->len = len;
    HASH_ADD(s_, *(dns->punyHosts), hstring->str, hstring);
    ARKIME_RULES_RUN_FIELD_SET(session, dnsPunyField, hstring->str);
    *jsonLen += 2 * len + 3;
}
/******************************************************************************/
LOCAL int dns_add_host(ArkimeSession_t *session, DNS_t *dns, ArkimeStringHashStd_t *hosts, int field, char **uniSet, int *jsonLen, char *string, int len)
{
    if (len == -1)
        len = strlen(string);

    char *host = dns_hostname(string, len);

    if (uniSet)
        *uniSet = host;

    int hostlen;

    if (host)
        hostlen = strlen(host);

    if (!host || g_utf8_validate(host, hostlen, NULL) == 0) {
        if (len > 4 && arkime_memstr((const char *)string, len, "xn--", 4)) {
            arkime_session_add_tag(session, "bad-punycode");
        } else if (!dns_utf8_names(session)) {
            arkime_session_add_tag(session, "bad-hostname");
        }
        if (host)
            g_free(host);

        // Keep the raw name if it can be stored
        if (g_utf8_validate(string, len, NULL)) {
            host = g_utf8_strdown(string, len);
            hostlen = strlen(host);
            if (uniSet)
                *uniSet = host;
        } else {
            // Don't leave the caller's pointer dangling at the freed host
            if (uniSet)
                *uniSet = NULL;
            return 1;
        }
    }

    ArkimeString_t *hstring;

    if (hosts) {
        uint32_t hhash = arkime_string_hash_keyed_len(host, hostlen);
        HASH_FIND_HASH(s_, *hosts, hhash, host, hstring);
        if (!hstring) {
            hstring = ARKIME_TYPE_ALLOC(ArkimeString_t);
            if (uniSet) {
                hstring->str = g_strndup(host, hostlen);
            } else {
                hstring->str = host;
            }
            hstring->len = hostlen;
            hstring->utf8 = 1;
            hstring->uw = 0;
            HASH_ADD_HASH(s_, *hosts, hhash, hstring->str, hstring);
            ARKIME_RULES_RUN_FIELD_SET(session, field, host);
            *jsonLen += HOST_IP_JSON_LEN;
        }
    }

    if (arkime_memstr((const char *)string, len, "xn--", 4)) {
        dns_add_puny(session, dns, string, len, jsonLen);
    }
    return 0;
}
/******************************************************************************/
LOCAL void dns_free_answer(DNSAnswer_t *answer)
{
    switch (answer->type_id) {
    case DNS_RR_A: {
        // Nothing to do
    }
    break;
    case DNS_RR_NS: {
        if (answer->nsdname) {
            g_free(answer->nsdname);
        }
    }
    break;
    case DNS_RR_CNAME: {
        if (answer->cname) {
            g_free(answer->cname);
        }
    }
    break;
    case DNS_RR_PTR: {
        if (answer->ptrdname) {
            g_free(answer->ptrdname);
        }
    }
    break;
    case DNS_RR_MX: {
        if (!answer->mx) {
            break;
        }
        if (answer->mx->exchange) {
            g_free(answer->mx->exchange);
        }
        ARKIME_TYPE_FREE(DNSMXRData_t, answer->mx);
    }
    break;
    case DNS_RR_SRV: {
        if (!answer->srv) {
            break;
        }
        if (answer->srv->target) {
            g_free(answer->srv->target);
        }
        ARKIME_TYPE_FREE(DNSSRVRData_t, answer->srv);
    }
    break;
    case DNS_RR_AAAA: {
        if (answer->ipAAAA) {
            g_free(answer->ipAAAA);
        }
    }
    break;
    case DNS_RR_TXT: {
        if (answer->txts) {
            g_ptr_array_free(answer->txts, TRUE);
        }
    }
    break;
    case DNS_RR_HTTPS: {
        if (!answer->svcb) {
            break;
        }
        if (answer->svcb->dname) {
            g_free(answer->svcb->dname);
        }
        while (DLL_COUNT(t_, &(answer->svcb->fieldValues)) > 0) {
            DNSSVCBRDataFieldValue_t *fieldValue;
            DLL_POP_HEAD(t_, &(answer->svcb->fieldValues), fieldValue);
            switch (fieldValue->key) {
            case SVCB_PARAM_KEY_ALPN: {
                g_ptr_array_free(fieldValue->value, TRUE);
            }
            break;
            case SVCB_PARAM_KEY_PORT: {
                ARKIME_TYPE_FREE(uint16_t, (uint16_t *)fieldValue->value);
            }
            break;
            case SVCB_PARAM_KEY_IPV4_HINT: {
                g_array_free(fieldValue->value, TRUE);
            }
            break;
            case SVCB_PARAM_KEY_IPV6_HINT: {
                g_ptr_array_free(fieldValue->value, TRUE);
            }
            break;
            }
            ARKIME_TYPE_FREE(DNSSVCBRDataFieldValue_t, fieldValue);
        }
        ARKIME_TYPE_FREE(DNSSVCBRData_t, answer->svcb);
    }
    break;
    case DNS_RR_CAA: {
        if (!answer->caa) {
            break;
        }
        if (answer->caa->tag) {
            g_free(answer->caa->tag);
        }
        if (answer->caa->value) {
            g_free(answer->caa->value);
        }
        ARKIME_TYPE_FREE(DNSCAARData_t, answer->caa);
    }
    break;
    case DNS_RR_RRSIG: {
        if (!answer->rrsig) {
            break;
        }
        if (answer->rrsig->signerName) {
            g_free(answer->rrsig->signerName);
        }
        ARKIME_TYPE_FREE(DNSRRSIGRData_t, answer->rrsig);
    }
    break;
    case DNS_RR_NSEC: {
        if (!answer->nsec) {
            break;
        }
        if (answer->nsec->nextDomainName) {
            g_free(answer->nsec->nextDomainName);
        }
        if (answer->nsec->typeList) {
            g_free(answer->nsec->typeList);
        }
        ARKIME_TYPE_FREE(DNSNSECRData_t, answer->nsec);
    }
    break;
    case DNS_RR_DS: {
        if (!answer->ds) {
            break;
        }
        if (answer->ds->digest) {
            g_free(answer->ds->digest);
        }
        ARKIME_TYPE_FREE(DNSDSRData_t, answer->ds);
    }
    break;
    }

    if (answer->name && answer->name != root) {
        g_free(answer->name);
    }
    ARKIME_TYPE_FREE(DNSAnswer_t, answer);
}
/******************************************************************************/
LOCAL void dns_event_answer(ArkimeSession_t *session, const DNSAnswer_t *answer)
{
    char        buf[INET6_ADDRSTRLEN];
    const char *value = NULL;
    switch (answer->type_id) {
    case DNS_RR_A:
        value = inet_ntop(AF_INET, &answer->ipA, buf, sizeof(buf));
        break;
    case DNS_RR_AAAA:
        if (answer->ipAAAA)
            value = inet_ntop(AF_INET6, answer->ipAAAA, buf, sizeof(buf));
        break;
    case DNS_RR_CNAME:
        value = answer->cname;
        break;
    case DNS_RR_NS:
        value = answer->nsdname;
        break;
    case DNS_RR_PTR:
        value = answer->ptrdname;
        break;
    case DNS_RR_MX:
        value = answer->mx ? answer->mx->exchange : NULL;
        break;
    case DNS_RR_TXT:
        value = answer->txts && answer->txts->len > 0 ? g_ptr_array_index(answer->txts, 0) : NULL;
        break;
    }
    ARKIME_EVENT_FIRE(answerEvent, session,
                      ARKIME_EVENT_CSTR(answer->name), ARKIME_EVENT_CSTR(answer->type),
                      ARKIME_EVENT_CSTR(value), ARKIME_EVENT_INT(answer->ttl));
}
/******************************************************************************/
// A server can answer a message it can't read with only the header, then every count is 0
LOCAL gboolean dns_is_header_response(const uint8_t *data, int len)
{
    return len >= DNS_HEADER_LEN && (data[2] & 0x80) && memcmp(data + 4, "\0\0\0\0\0\0\0\0", 8) == 0;
}
/******************************************************************************/
LOCAL void dns_parser(ArkimeSession_t *session, int kind, const uint8_t *data, int len)
{
    if (len < DNS_MIN_LEN && !dns_is_header_response(data, len))
        return;

    int jsonLen = 0;

    DNS_t key;

    key.query.packet_uid = (data[0] << 8 | data[1]);
    int qr      = (data[2] >> 7) & 0x1;
    key.query.opcode_id  = (data[2] >> 3) & 0xf;

    if (key.query.opcode_id > 5)
        return;

    const int qd_count = (data[4] << 8) | data[5];          /*number of question records*/
    const int an_prereqs_count = (data[6] << 8) | data[7];  /*number of answer or prerequisite records*/
    const int ns_update_count = (data[8] << 8) | data[9];   /*number of authoritative or update records*/
    const int ar_count = (data[10] << 8) | data[11];        /*number of additional records*/
    const int resultRecordCount[3] = {an_prereqs_count, ns_update_count, ar_count};

#ifdef DNSDEBUG
    LOG("DNSDEBUG: [Query/Zone Count: %d], [Answer or Prerequisite Count: %d], [Authoritative or Update Record Count: %d], [Additional Record Count: %d]", qd_count, an_prereqs_count, ns_update_count, ar_count);
#endif

    static const char *kindProtocols[] = {"dns", "llmnr", "mdns"};
    arkime_session_add_protocol(session, kindProtocols[kind]);

    const int mdns = (kind == 2);

    /* mDNS (RFC 6762 §5.3) allows aggregated queries (qd_count > 1) and
     * unsolicited responses (qd_count == 0), and other DNS servers answer
     * those too. qd_count > 1: key on the first question and walk the rest
     * before answers. qd_count == 0: synthesize a query keyed on root so
     * answers attach to a session record. */
    if (qd_count != 1 && !mdns) {
        arkime_session_add_tag(session, "dns:qdcount-not-1");
    }

    BSB bsb;
    BSB_INIT(bsb, data + 12, len - 12);

    char namebuf[8001];
    int namelen = sizeof(namebuf);
    char *name = NULL;

    if (qd_count == 0) {
        /* mDNS response with no question: synthesize key */
        key.query.hostname = root;
        key.query.type_id = 0;
        key.query.class_id = 0;
        namelen = 6;
        name = root;
    } else {
        /* QD Section */
        name = dns_name(session, data, len, &bsb, namebuf, &namelen);

        if (BSB_IS_ERROR(bsb) || !name) {
            return;
        }

        if (!namelen) {
            key.query.hostname = root;
            namelen = 6;
        } else {
            key.query.hostname = dns_hostname(name, namelen);
            if (!key.query.hostname) {
                if (namelen > 4 && arkime_memstr((const char *)name, namelen, "xn--", 4)) {
                    arkime_session_add_tag(session, "bad-punycode");
                } else if (!dns_utf8_names(session)) {
                    arkime_session_add_tag(session, "bad-hostname");
                }

                // Keep the raw name if it can be stored
                if (!g_utf8_validate(name, namelen, NULL))
                    return;
                key.query.hostname = g_utf8_strdown(name, namelen);
            }
        }

        key.query.type_id = 0;
        BSB_IMPORT_u16(bsb, key.query.type_id);

        key.query.class_id = 0;
        BSB_IMPORT_u16(bsb, key.query.class_id);

        /* mDNS (RFC 6762 §5.4): top bit of qclass is the "unicast-response"
         * (QU) preference, not part of the class value. */
        if (mdns) {
            key.query.class_id &= 0x7FFF;
        }
    }

    ArkimeFieldObject_t *fobject = NULL;;
    DNS_t *dns = NULL;

    if (session->fields[dnsField] && session->fields[dnsField]->ohash) {
        HASH_FIND(o_, *(session->fields[dnsField]->ohash), &key, fobject);
    }

    jsonLen = DEFAULT_JSON_LEN;
    if (!fobject) {
        fobject = ARKIME_TYPE_ALLOC0(ArkimeFieldObject_t);
        dns = ARKIME_TYPE_ALLOC0(DNS_t);

        HASH_INIT(s_, dns->hosts, arkime_string_hash_keyed, arkime_string_ncmp);
        dns->nsHosts = ARKIME_TYPE_ALLOC(ArkimeStringHashStd_t);
        HASH_INIT(s_, *(dns->nsHosts), arkime_string_hash_keyed, arkime_string_ncmp);
        dns->mxHosts = ARKIME_TYPE_ALLOC(ArkimeStringHashStd_t);
        HASH_INIT(s_, *(dns->mxHosts), arkime_string_hash_keyed, arkime_string_ncmp);
        dns->punyHosts = ARKIME_TYPE_ALLOC(ArkimeStringHashStd_t);
        HASH_INIT(s_, *(dns->punyHosts), arkime_string_hash_keyed, arkime_string_ncmp);
        DLL_INIT(t_, &dns->answers);

        dns->rcode_id = -1;

        dns->query.hostname = key.query.hostname;
        dns->query.packet_uid = key.query.packet_uid;

        dns->query.opcode_id = key.query.opcode_id;
        dns->query.opcode = opcodes[key.query.opcode_id];
        ARKIME_RULES_RUN_FIELD_SET(session, dnsOpcodeField, dns->query.opcode);

        dns->query.class_id = key.query.class_id;
        if (key.query.class_id < ARRAY_LEN(qclasses) && qclasses[key.query.class_id]) {
            dns->query.class    = qclasses[key.query.class_id];
            ARKIME_RULES_RUN_FIELD_SET(session, dnsQueryClassField, dns->query.class);
        }

        dns->query.type_id = key.query.type_id;
        if (key.query.type_id < ARRAY_LEN(qtypes) && qtypes[key.query.type_id]) {
            dns->query.type    = qtypes[key.query.type_id];
            ARKIME_RULES_RUN_FIELD_SET(session, dnsQueryTypeField, dns->query.type);
        }

        fobject->object = dns;

        if (key.query.hostname != root) {
            int hostlen = strlen(dns->query.hostname);
            if (g_utf8_validate(dns->query.hostname, hostlen, NULL)) {
                ArkimeString_t *element;

                uint32_t hhash = arkime_string_hash_keyed_len(dns->query.hostname, hostlen);
                HASH_FIND_HASH(s_, dns->hosts, hhash, dns->query.hostname, element);
                if (!element) {
                    element = ARKIME_TYPE_ALLOC0(ArkimeString_t);
                    element->str = g_strndup(dns->query.hostname, hostlen);
                    element->len = hostlen;
                    element->utf8 = 1;
                    HASH_ADD_HASH(s_, dns->hosts, hhash, element->str, element);
                    ARKIME_RULES_RUN_FIELD_SET(session, dnsHostField, element->str);
                    jsonLen += HOST_IP_JSON_LEN;
                }
            }
            if (arkime_memstr((const char *)name, namelen, "xn--", 4)) {
                dns_add_puny(session, dns, name, namelen, &jsonLen);
            }
            ARKIME_RULES_RUN_FIELD_SET(session, dnsQueryHostField, dns->query.hostname);
        }
        if (!arkime_field_object_add(dnsField, session, fobject, jsonLen)) {
            dns_free_object(fobject);
            return;
        }
    } else {
        if (key.query.hostname != root)
            g_free(key.query.hostname);
        dns = fobject->object;
    }

    {
        const uint8_t flags = (data[2] & 0x07) << 4 | ((data[3] & 0xf0) >> 4);
        if (qr) {
            if (!dns->responseTime.tv_sec)
                dns->responseTime = session->lastPacket;
            dns->responseFlags = flags;
        } else {
            if (!dns->queryTime.tv_sec)
                dns->queryTime = session->lastPacket;
            dns->queryFlags = flags;
        }
    }

    /* Walk the remaining questions so the answer parsing below starts at the
     * correct offset, their names are hosts too so their answers are kept */
    int questionsLen = 0;
    for (int q = 1; q < qd_count; q++) {
        namelen = sizeof(namebuf);
        name = dns_name(session, data, len, &bsb, namebuf, &namelen);
        BSB_IMPORT_skip(bsb, 4); // type + class
        if (BSB_IS_ERROR(bsb) || !name) {
            session->fields[dnsField]->jsonSize += questionsLen;
            if (session->fields[dnsField]->jsonSize > DNS_MAX_JSON_SIZE)
                session->midSave = 1;
            return;
        }
        if (namelen) {
            char *host = NULL;
            dns_add_host(session, dns, &dns->hosts, dnsHostField, &host, &questionsLen, name, namelen);
            g_free(host);
        }
    }

    if (qr == 0) {
        ARKIME_EVENT_FIRE(queryEvent, session,
                          ARKIME_EVENT_CSTR(dns->query.hostname), ARKIME_EVENT_CSTR(dns->query.type),
                          ARKIME_EVENT_CSTR(dns->query.class), ARKIME_EVENT_CSTR(dns->query.opcode));
        session->fields[dnsField]->jsonSize += questionsLen;
        if (session->fields[dnsField]->jsonSize > DNS_MAX_JSON_SIZE)
            session->midSave = 1;
        return;
    }
    arkime_session_confirm_protocol(session, kindProtocols[kind]);
    jsonLen += questionsLen;

    if (!dns->ips) {
        dns->ips = g_hash_table_new_full(arkime_field_ip_hash, arkime_field_ip_equal, g_free, NULL);
    }
    if (!dns->nsIPs) {
        dns->nsIPs = g_hash_table_new_full(arkime_field_ip_hash, arkime_field_ip_equal, g_free, NULL);
    }
    if (!dns->mxIPs) {
        dns->mxIPs = g_hash_table_new_full(arkime_field_ip_hash, arkime_field_ip_equal, g_free, NULL);
    }

    int answers = 0;
    dns->rcode_id    = data[3] & 0xf;
    dns->rcode       = rcodes[dns->rcode_id];
    ARKIME_RULES_RUN_FIELD_SET(session, dnsStatusField, dns->rcode);

    unsigned char txtLen = 0;
    for (int recordType = RESULT_RECORD_ANSWER; recordType <= RESULT_RECORD_ADDITIONAL; recordType++) {
        int recordNum = resultRecordCount[recordType - 1];
        for (int i = 0; BSB_NOT_ERROR(bsb) && i < recordNum; i++) {
            // Bound memory one message can hold until the next save
            if (jsonLen > DNS_MAX_MSG_JSON_SIZE) {
                arkime_session_add_tag(session, "dns:records-truncated");
                goto recordsdone;
            }

            namelen = sizeof(namebuf);
            name = dns_name(session, data, len, &bsb, namebuf, &namelen);

            if (BSB_IS_ERROR(bsb) || !name)
                break;

            DNSAnswer_t *answer = ARKIME_TYPE_ALLOC0(DNSAnswer_t);
            answer->section = recordType;

            if (!namelen) {
                answer->name = root;
                namelen = 6;
            } else {
                answer->name = dns_hostname(name, namelen);
                if (!answer->name)
                    answer->name = g_utf8_strdown(name, namelen);
                if (arkime_memstr((const char *)name, namelen, "xn--", 4)) {
                    dns_add_puny(session, dns, name, namelen, &jsonLen);
                }
            }

#ifdef DNSDEBUG
            LOG("DNSDEBUG: RR Name=%s", name);
#endif

            uint16_t antype = 0;
            BSB_IMPORT_u16(bsb, antype);
            answer->type_id = antype;

            uint16_t anclass = 0;
            BSB_IMPORT_u16(bsb, anclass);

            /* mDNS (RFC 6762 §10.2): top bit of rrclass is the cache-flush
             * indicator and must be masked off before comparing. */
            if (mdns) {
                anclass &= 0x7FFF;
            }
            uint32_t anttl = 0;
            BSB_IMPORT_u32(bsb, anttl);
            uint16_t rdlength = 0;
            BSB_IMPORT_u16(bsb, rdlength);

            if (BSB_REMAINING(bsb) < rdlength) {
                dns_free_answer(answer);
                break;
            }

            /* EDNS(0) OPT pseudo-record (RFC 6891 §6.1.3): the high byte of the
             * TTL field holds the upper 8 bits of the extended RCODE. Combine it
             * with the 4-bit header RCODE to form the full 12-bit RCODE, which is
             * the only way rcodes 16-23 (BADVERS..BADCOOKIE) can be reached. */
            if (antype == 41 && recordType == RESULT_RECORD_ADDITIONAL) {
                const uint8_t extRcode = (anttl >> 24) & 0xff;
                if (extRcode != 0) {
                    const int fullRcode = (extRcode << 4) | (data[3] & 0x0f);
                    if (fullRcode < 24) {
                        dns->rcode_id = fullRcode;
                        dns->rcode    = rcodes[fullRcode];
                        ARKIME_RULES_RUN_FIELD_SET(session, dnsStatusField, dns->rcode);
                    }
                }
            }

            // Chaosnet and Hesiod share the types that are only names or text with the internet class,
            // like the version.bind TXT. Other classes are updates or not a class at all (OPT).
            const gboolean otherClass = (anclass == CLASS_CH || anclass == CLASS_HS) &&
                                        (antype == DNS_RR_TXT || antype == DNS_RR_NS || antype == DNS_RR_CNAME || antype == DNS_RR_PTR || antype == DNS_RR_MX);
            if (anclass != CLASS_IN && !otherClass) {
                BSB_IMPORT_skip(bsb, rdlength);
                goto continueerr;
            }

            BSB rdbsb;
            BSB_IMPORT_bsb(bsb, rdbsb, rdlength);

            switch (antype) {
            case DNS_RR_A: {
                if (BSB_REMAINING(rdbsb) != 4) {
                    goto continueerr;
                }

                const uint8_t *ptr = BSB_WORK_PTR(rdbsb);
                answer->ipA = ((uint32_t)(ptr[3])) << 24 | ((uint32_t)(ptr[2])) << 16 | ((uint32_t)(ptr[1])) << 8 | ptr[0];
#ifdef DNSDEBUG
                LOG("DNSDEBUG: RR_A=%u.%u.%u.%u, name=%s", answer->ipA & 0xff, (answer->ipA >> 8) & 0xff, (answer->ipA >> 16) & 0xff, (answer->ipA >> 24) & 0xff, answer->name);
#endif
                struct in6_addr v = {0};

                ((uint32_t *)v.s6_addr)[2] = htonl(0xffff);
                ((uint32_t *)v.s6_addr)[3] = ((uint32_t)(ptr[3])) << 24 | ((uint32_t)(ptr[2])) << 16 | ((uint32_t)(ptr[1])) << 8 | ptr[0];

                ArkimeString_t *hstring = 0;

                HASH_FIND(s_, dns->hosts, answer->name, hstring);
                if (strcmp(dns->query.hostname, answer->name) == 0 || hstring) {
                    struct in6_addr *hostv = g_memdup(&v, sizeof(struct in6_addr));
                    g_hash_table_add(dns->ips, hostv);
                    jsonLen += HOST_IP_JSON_LEN;
                }

                if (parseDNSRecordAll) {
                    HASH_FIND(s_, *(dns->nsHosts), answer->name, hstring);
                    if (hstring) {
                        struct in6_addr *nsv = g_memdup(&v, sizeof(struct in6_addr));
                        g_hash_table_add(dns->nsIPs, nsv);
                        jsonLen += HOST_IP_JSON_LEN;
                    }

                    HASH_FIND(s_, *(dns->mxHosts), answer->name, hstring);
                    if (hstring) {
                        struct in6_addr *mxv = g_memdup(&v, sizeof(struct in6_addr));
                        g_hash_table_add(dns->mxIPs, mxv);
                        jsonLen += HOST_IP_JSON_LEN;
                    }
                }
                break;
            }
            case DNS_RR_NS: {
                namelen = sizeof(namebuf);
                name = dns_name(session, data, len, &rdbsb, namebuf, &namelen);

                if (!namelen || BSB_IS_ERROR(rdbsb) || !name) {
                    goto continueerr;
                }

#ifdef DNSDEBUG
                LOG("DNSDEBUG: RR_NS Name=%s", name);
#endif
                if (parseDNSRecordAll) {
                    if (dns_add_host(session, dns, dns->nsHosts, dnsHostNameserverField, &answer->nsdname, &jsonLen, name, namelen)) {
                        goto continueerr;
                    }
                } else {
                    answer->nsdname = dns_hostname(name, namelen);
                    if (!answer->nsdname) {
                        // Keep the raw name if it can be stored
                        if (!g_utf8_validate(name, namelen, NULL))
                            goto continueerr;
                        answer->nsdname = g_utf8_strdown(name, namelen);
                    }
                }
                break;
            }
            case DNS_RR_CNAME: {
                namelen = sizeof(namebuf);
                name = dns_name(session, data, len, &rdbsb, namebuf, &namelen);

                if (!namelen || BSB_IS_ERROR(rdbsb) || !name) {
                    goto continueerr;
                }

#ifdef DNSDEBUG
                LOG("DNSDEBUG: RR_CNAME Name=%s", name);
#endif

                if (dns_add_host(session, dns, &dns->hosts, dnsHostField, &answer->cname, &jsonLen, name, namelen)) {
                    goto continueerr;
                }
                break;
            }
            case DNS_RR_PTR: {
                namelen = sizeof(namebuf);
                name = dns_name(session, data, len, &rdbsb, namebuf, &namelen);

                if (!namelen || BSB_IS_ERROR(rdbsb) || !name) {
                    goto continueerr;
                }

#ifdef DNSDEBUG
                LOG("DNSDEBUG: RR_PTR Name=%s", name);
#endif
                // mDNS/DNS-SD PTR rdata is a service instance, not a host --
                // keep it out of the host tables, just record it on the answer.
                answer->ptrdname = dns_hostname(name, namelen);
                if (!answer->ptrdname)
                    answer->ptrdname = g_utf8_strdown(name, namelen);
                jsonLen += strlen(answer->ptrdname) + 16;
                break;
            }
            case DNS_RR_MX: {
                uint16_t mx_preference = 0;
                BSB_IMPORT_u16(rdbsb, mx_preference);

                namelen = sizeof(namebuf);
                name = dns_name(session, data, len, &rdbsb, namebuf, &namelen);

                if (!namelen || BSB_IS_ERROR(rdbsb) || !name) {
                    goto continueerr;
                }

#ifdef DNSDEBUG
                LOG("DNSDEBUG: RR_MX Exchange=%s, Preference=%d", name, mx_preference);
#endif

                answer->mx = ARKIME_TYPE_ALLOC0(DNSMXRData_t);
                answer->mx->preference = mx_preference;

                if (parseDNSRecordAll) {
                    if (dns_add_host(session, dns, dns->mxHosts, dnsHostMailserverField, &answer->mx->exchange, &jsonLen, name, namelen)) {
                        goto continueerr;
                    }
                } else {
                    if (dns_add_host(session, dns, &(dns->hosts), dnsHostField, &answer->mx->exchange, &jsonLen, name, namelen)) {
                        goto continueerr;
                    }
                }
                break;
            }
            case DNS_RR_AAAA: {
                if (BSB_REMAINING(rdbsb) != 16) {
                    goto continueerr;
                }

                const uint8_t *ptr = 0;
                BSB_IMPORT_ptr(rdbsb, ptr, 16);

                answer->ipAAAA = g_memdup((const void *)ptr, sizeof(struct in6_addr));

#ifdef DNSDEBUG
                char ipbuf[INET6_ADDRSTRLEN];
                inet_ntop(AF_INET6, answer->ipAAAA, ipbuf, sizeof(ipbuf));
                LOG("DNSDEBUG: RR_AAAA=%s, name=%s", ipbuf, answer->name);
#endif
                ArkimeString_t *hstring = 0;

                HASH_FIND(s_, dns->hosts, answer->name, hstring);
                if (strcmp(dns->query.hostname, answer->name) == 0 || hstring) {
                    struct in6_addr *hostv = g_memdup(ptr, sizeof(struct in6_addr));
                    g_hash_table_add(dns->ips, hostv);
                    jsonLen += HOST_IP_JSON_LEN;
                }

                HASH_FIND(s_, *(dns->nsHosts), answer->name, hstring);
                if (hstring) {
                    struct in6_addr *nsv = g_memdup(ptr, sizeof(struct in6_addr));
                    g_hash_table_add(dns->nsIPs, nsv);
                    jsonLen += HOST_IP_JSON_LEN;
                }

                HASH_FIND(s_, *(dns->mxHosts), answer->name, hstring);
                if (hstring) {
                    struct in6_addr *mxv = g_memdup(ptr, sizeof(struct in6_addr));
                    g_hash_table_add(dns->mxIPs, mxv);
                    jsonLen += HOST_IP_JSON_LEN;
                }
                break;
            }
            case DNS_RR_SRV: {
                uint16_t srv_priority = 0;
                uint16_t srv_weight = 0;
                uint16_t srv_port = 0;
                BSB_IMPORT_u16(rdbsb, srv_priority);
                BSB_IMPORT_u16(rdbsb, srv_weight);
                BSB_IMPORT_u16(rdbsb, srv_port);

                namelen = sizeof(namebuf);
                name = dns_name(session, data, len, &rdbsb, namebuf, &namelen);

                if (!namelen || BSB_IS_ERROR(rdbsb) || !name) {
                    goto continueerr;
                }

#ifdef DNSDEBUG
                LOG("DNSDEBUG: RR_SRV Target=%s, Port=%u", name, srv_port);
#endif

                answer->srv = ARKIME_TYPE_ALLOC0(DNSSRVRData_t);
                answer->srv->priority = srv_priority;
                answer->srv->weight = srv_weight;
                answer->srv->port = srv_port;
                answer->srv->target = dns_hostname(name, namelen);
                if (!answer->srv->target)
                    answer->srv->target = g_utf8_strdown(name, namelen);
                jsonLen += strlen(answer->srv->target) + 64;
                break;
            }
            case DNS_RR_HTTPS: {
                DNSSVCBRData_t *svcbData = dns_parser_rr_svcb(session, BSB_WORK_PTR(rdbsb), BSB_REMAINING(rdbsb));
                if (svcbData) {
                    answer->svcb = svcbData;
                    jsonLen += HOST_IP_JSON_LEN;
                    jsonLen += dns_svcb_json_len(svcbData);
                } else {
                    goto continueerr;
                }
                break;
            }
            case DNS_RR_TXT: {
                /* RFC 1035 §3.3.14: TXT rdata is one or more <length><string>
                 * tuples until rdlength is consumed. mDNS DNS-SD heavily
                 * uses multiple strings per record (one per key=value). */
                answer->txts = g_ptr_array_new_with_free_func(g_free);
                while (BSB_REMAINING(rdbsb) > 0) {
                    BSB_IMPORT_u08(rdbsb, txtLen);

                    const uint8_t *ptr = 0;
                    BSB_IMPORT_ptr(rdbsb, ptr, txtLen);

                    if (BSB_IS_ERROR(rdbsb) || !ptr) {
                        goto continueerr;
                    }

                    if (txtLen == 0)
                        continue;

                    char *txt = g_strndup((const char *)ptr, txtLen);
                    g_ptr_array_add(answer->txts, txt);

#ifdef DNSDEBUG
                    LOG("DNSDEBUG: RR_TXT=%s", txt);
#endif

                    jsonLen += txtLen + 3; // string + quotes + comma
                    txtLen = 0;
                }
                break;
            }
            case DNS_RR_CAA: {
                if (BSB_REMAINING(rdbsb) < 3) {
                    goto continueerr;
                }

                uint8_t flags = 0;
                BSB_IMPORT_u08(rdbsb, flags);

                uint8_t tagLen = 0;
                BSB_IMPORT_u08(rdbsb, tagLen);

                uint16_t valueLen = rdlength - tagLen - 2;

                uint8_t *tag = 0;
                BSB_IMPORT_ptr(rdbsb, tag, tagLen);

                if (!tag) {
                    goto continueerr;
                }

                uint8_t *value = 0;
                BSB_IMPORT_ptr(rdbsb, value, valueLen);

                if (!value) {
                    goto continueerr;
                }

                valueLen = MIN(valueLen, DNS_MAX_CAA_LEN);

                answer->caa = ARKIME_TYPE_ALLOC0(DNSCAARData_t);
                answer->caa->flags = flags;
                answer->caa->tag = g_strndup((gchar *)tag, tagLen);
                answer->caa->value = g_strndup((gchar *)value, valueLen);

#ifdef DNSDEBUG
                LOG("DNSDEBUG: RR_CAA %d %s %s", answer->caa->flags, answer->caa->tag, answer->caa->value);
#endif

                jsonLen += tagLen + valueLen;
                break;
            }
            case DNS_RR_RRSIG: {
                if (BSB_REMAINING(rdbsb) < 18) {
                    goto continueerr;
                }

                uint16_t typeCovered = 0;
                BSB_IMPORT_u16(rdbsb, typeCovered);
                uint8_t algorithm = 0;
                BSB_IMPORT_u08(rdbsb, algorithm);
                uint8_t labels = 0;
                BSB_IMPORT_u08(rdbsb, labels);
                uint32_t originalTTL = 0;
                BSB_IMPORT_u32(rdbsb, originalTTL);
                uint32_t expiration = 0;
                BSB_IMPORT_u32(rdbsb, expiration);
                uint32_t inception = 0;
                BSB_IMPORT_u32(rdbsb, inception);
                uint16_t keyTag = 0;
                BSB_IMPORT_u16(rdbsb, keyTag);

                namelen = sizeof(namebuf);
                name = dns_name(session, data, len, &rdbsb, namebuf, &namelen);

                if (!namelen || BSB_IS_ERROR(rdbsb) || !name) {
                    goto continueerr;
                }

                answer->rrsig = ARKIME_TYPE_ALLOC0(DNSRRSIGRData_t);
                answer->rrsig->typeCovered = typeCovered;
                answer->rrsig->algorithm = algorithm;
                answer->rrsig->labels = labels;
                answer->rrsig->originalTTL = originalTTL;
                answer->rrsig->expiration = expiration;
                answer->rrsig->inception = inception;
                answer->rrsig->keyTag = keyTag;
                answer->rrsig->signerName = dns_hostname(name, namelen);
                if (!answer->rrsig->signerName) {
                    answer->rrsig->signerName = g_strndup(name, namelen);
                }

#ifdef DNSDEBUG
                LOG("DNSDEBUG: RR_RRSIG type=%u alg=%u labels=%u origTTL=%u exp=%u inc=%u keyTag=%u signer=%s",
                    typeCovered, algorithm, labels, originalTTL, expiration, inception, keyTag, answer->rrsig->signerName);
#endif

                jsonLen += 100 + namelen;
                break;
            }
            case DNS_RR_NSEC: {
                namelen = sizeof(namebuf);
                name = dns_name(session, data, len, &rdbsb, namebuf, &namelen);

                if (!namelen || BSB_IS_ERROR(rdbsb) || !name) {
                    goto continueerr;
                }

                answer->nsec = ARKIME_TYPE_ALLOC0(DNSNSECRData_t);
                answer->nsec->nextDomainName = dns_hostname(name, namelen);
                if (!answer->nsec->nextDomainName) {
                    answer->nsec->nextDomainName = g_strndup(name, namelen);
                }

                // Parse type bit maps
                GString *typeListStr = g_string_new("");
                int lastWindow = -1;
                int typeCnt = 0;
                while (BSB_REMAINING(rdbsb) >= 2 && !BSB_IS_ERROR(rdbsb)) {
                    uint8_t windowBlock = 0;
                    BSB_IMPORT_u08(rdbsb, windowBlock);
                    uint8_t bitmapLen = 0;
                    BSB_IMPORT_u08(rdbsb, bitmapLen);

                    // RFC 4034 4.1.2 windows are increasing and never repeat, so the list stays bounded
                    if (bitmapLen > BSB_REMAINING(rdbsb) || bitmapLen > 32 || windowBlock <= lastWindow) {
                        break;
                    }
                    lastWindow = windowBlock;

                    for (int b = 0; b < bitmapLen; b++) {
                        uint8_t byte = 0;
                        BSB_IMPORT_u08(rdbsb, byte);
                        for (int bit = 0; bit < 8; bit++) {
                            if (byte & (0x80 >> bit)) {
                                if (typeCnt++ >= DNS_MAX_NSEC_TYPES) {
                                    arkime_session_add_tag(session, "dns:nsec-too-many-types");
                                    goto nsecdone;
                                }
                                uint16_t rrtype = windowBlock * 256 + b * 8 + bit;
                                if (rrtype < ARRAY_LEN(qtypes) && qtypes[rrtype]) {
                                    g_string_append_printf(typeListStr, "%s ", qtypes[rrtype]);
                                } else {
                                    g_string_append_printf(typeListStr, "TYPE%u ", rrtype);
                                }
                            }
                        }
                    }
                }
nsecdone:
                // Remove trailing space
                if (typeListStr->len > 0 && typeListStr->str[typeListStr->len - 1] == ' ') {
                    g_string_truncate(typeListStr, typeListStr->len - 1);
                }
                answer->nsec->typeList = g_string_free(typeListStr, FALSE);

#ifdef DNSDEBUG
                LOG("DNSDEBUG: RR_NSEC next=%s types=%s", answer->nsec->nextDomainName, answer->nsec->typeList);
#endif

                jsonLen += 50 + namelen + strlen(answer->nsec->typeList);
                break;
            }
            case DNS_RR_DS: {
                if (BSB_REMAINING(rdbsb) < 5) {
                    goto continueerr;
                }

                uint16_t keyTag = 0;
                BSB_IMPORT_u16(rdbsb, keyTag);
                uint8_t algorithm = 0;
                BSB_IMPORT_u08(rdbsb, algorithm);
                uint8_t digestType = 0;
                BSB_IMPORT_u08(rdbsb, digestType);

                int digestLen = BSB_REMAINING(rdbsb);
                if (digestLen <= 0) {
                    goto continueerr;
                }

                const uint8_t *digestPtr = NULL;
                BSB_IMPORT_ptr(rdbsb, digestPtr, digestLen);

                if (!digestPtr) {
                    goto continueerr;
                }

                // Convert digest to hex string
                GString *digestHex = g_string_sized_new(digestLen * 2);
                for (int d = 0; d < digestLen; d++) {
                    g_string_append_printf(digestHex, "%02X", digestPtr[d]);
                }

                answer->ds = ARKIME_TYPE_ALLOC0(DNSDSRData_t);
                answer->ds->keyTag = keyTag;
                answer->ds->algorithm = algorithm;
                answer->ds->digestType = digestType;
                answer->ds->digest = g_string_free(digestHex, FALSE);

#ifdef DNSDEBUG
                LOG("DNSDEBUG: RR_DS keyTag=%u alg=%u digestType=%u digest=%s", keyTag, algorithm, digestType, answer->ds->digest);
#endif

                jsonLen += 50 + digestLen * 2;
                break;
            }
            } /* switch */

            if (anclass < ARRAY_LEN(qclasses) && qclasses[anclass]) {
                answer->class = qclasses[anclass];
            }

            if (antype < ARRAY_LEN(qtypes) && qtypes[antype]) {
                answer->type = qtypes[antype];
            }

            answer->ttl = anttl;

            DLL_PUSH_TAIL(t_, &dns->answers, answer);
            if (recordType == RESULT_RECORD_ANSWER) {
                answers++;
                if (ARKIME_EVENT_HAS_LISTENERS(answerEvent))
                    dns_event_answer(session, answer);
            }
            // namelen may have been reused for rdata names, so measure the owner name
            jsonLen += ANSWER_JSON_LEN + strlen(answer->name) * 2;
            // The host tables only count a name the first time, but every answer has it
            const char *rdataName = NULL;
            if (antype == DNS_RR_CNAME)
                rdataName = answer->cname;
            else if (antype == DNS_RR_NS)
                rdataName = answer->nsdname;
            else if (antype == DNS_RR_MX)
                rdataName = answer->mx->exchange;
            if (rdataName)
                jsonLen += strlen(rdataName) * 2;
            continue;

continueerr:
            dns_free_answer(answer);
        } // record loop
    } // record type loop

recordsdone:
    dns->headerFlags = (data[2] & 0x07) << 4 | ((data[3] & 0xf0) >> 4);

    ARKIME_EVENT_FIRE(responseEvent, session,
                      ARKIME_EVENT_CSTR(dns->query.hostname), ARKIME_EVENT_CSTR(dns->query.type),
                      ARKIME_EVENT_CSTR(dns->rcode), ARKIME_EVENT_INT(answers));

    session->fields[dnsField]->jsonSize += jsonLen;

    // Object fields don't trigger a mid save themselves, so bound DNS here
    if (session->fields[dnsField]->jsonSize > DNS_MAX_JSON_SIZE)
        session->midSave = 1;
}
/******************************************************************************/
LOCAL int dns_tcp_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int len, int which)
{
    ArkimeParserBuf_t *pb = uw;

    if (arkime_parser_buf_add(pb, which, data, len) < 0)
        return ARKIME_PARSER_UNREGISTER;

    while (pb->len[which] >= 2) {
        int dnslength = ((pb->buf[which][0] & 0xff) << 8) | (pb->buf[which][1] & 0xff);
        int frameLen = dnslength + 2;

        if (dnslength < DNS_MIN_LEN) {
            // Once a message has decoded a response can be only a header
            if (dnslength >= DNS_HEADER_LEN && (pb->flags & ARKIME_PARSER_BUF_FLAG_DECODED)) {
                if (pb->len[which] < frameLen)
                    return 0;
                if (dns_is_header_response(pb->buf[which] + 2, dnslength)) {
                    dns_parser(session, 0, pb->buf[which] + 2, dnslength);
                    arkime_parser_buf_del(pb, which, frameLen);
                    continue;
                }
            }
            if (!(pb->flags & ARKIME_PARSER_BUF_FLAG_DECODED))
                return ARKIME_PARSER_UNREGISTER;
            arkime_session_add_tag(session, "dns:tcp-message-too-short");
            arkime_parser_buf_skip(pb, which, frameLen);
            continue;
        }

        if (frameLen > pb->bufMax) {
            arkime_session_add_tag(session, "dns:tcp-message-too-long");
            arkime_parser_buf_skip(pb, which, frameLen);
            continue;
        }

        if (pb->len[which] < frameLen)
            return 0;

        dns_parser(session, 0, pb->buf[which] + 2, dnslength);
        arkime_parser_buf_del(pb, which, frameLen);
        pb->flags |= ARKIME_PARSER_BUF_FLAG_DECODED;
    }
    return 0;
}
/******************************************************************************/
LOCAL void dns_tcp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (arkime_session_has_protocol(session, "dns"))
        return;

    // Port 53 is the source when the capture missed the handshake and only
    // has the server side, then the first message must look like a response
    if (session->port2 != 53) {
        if (len < 14 || ((data[0] << 8) | data[1]) < 17 || !(data[4] & 0x80) || ((data[4] >> 3) & 0xf) > 5)
            return;
    }

    arkime_session_add_protocol(session, "dns");
    ArkimeParserBuf_t *info = arkime_parser_buf_create();
    arkime_parsers_register(session, dns_tcp_parser, info, arkime_parser_buf_session_free);
}
/******************************************************************************/
LOCAL int dns_udp_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int len, int UNUSED(which))
{
    if (uw == 0 || (session->port1 != 53 && session->port2 != 53)) {
        dns_parser(session, (long)uw, data, len);
    }
    return 0;
}
/******************************************************************************/
LOCAL void dns_udp_classify(ArkimeSession_t *session, const uint8_t *UNUSED(data), int UNUSED(len), int UNUSED(which), void *UNUSED(uw))
{
    arkime_parsers_register(session, dns_udp_parser, uw, 0);
}
/******************************************************************************/
#define SAVE_STRING_HEAD(HEAD, STR) \
if (HEAD.s_count > 0) { \
    BSB_EXPORT_cstr(*jbsb, "\"" STR "\":["); \
    while (HEAD.s_count > 0) { \
	DLL_POP_HEAD(s_, &HEAD, string); \
	arkime_db_js0n_str(&*jbsb, (uint8_t *)string->str, string->utf8); \
	BSB_EXPORT_u08(*jbsb, ','); \
	g_free(string->str); \
	ARKIME_TYPE_FREE(ArkimeString_t, string); \
    } \
    BSB_EXPORT_rewind(*jbsb, 1); \
    BSB_EXPORT_u08(*jbsb, ']'); \
    BSB_EXPORT_u08(*jbsb, ','); \
}
/******************************************************************************/
#define SAVE_STRING_HASH(HASH, KEY) \
do { \
    BSB_EXPORT_sprintf(*jbsb, "\"%sCnt\":%d,", KEY, HASH_COUNT(s_, HASH)); \
    BSB_EXPORT_sprintf(*jbsb, "\"%s\":[", KEY); \
    HASH_FORALL_POP_HEAD2(s_, HASH, string) { \
        arkime_db_js0n_str(&*jbsb, (uint8_t *)string->str, string->utf8); \
        BSB_EXPORT_u08(*jbsb, ','); \
        g_free(string->str); \
        ARKIME_TYPE_FREE(ArkimeString_t, string); \
    } \
    BSB_EXPORT_rewind(*jbsb, 1); /* Remove last comma */ \
    BSB_EXPORT_cstr(*jbsb, "],"); \
} while(0)
/*******************************************************************************************/
LOCAL void dns_save_ip_ghash(BSB *jbsb, struct arkime_session *session, GHashTable *ghash, const char *key, int16_t keyLen)
{

    BSB_EXPORT_sprintf(*jbsb, "\"%sCnt\":%u,", key, g_hash_table_size(ghash));

    uint32_t              i;
    ArkimeGeoInfo_t       geos[MAX_IPS];
    GHashTableIter        iter;
    gpointer              ikey;
    char                  ip[INET6_ADDRSTRLEN];
    uint32_t              cnt = 0;

    BSB_EXPORT_sprintf(*jbsb, "\"%s\":[", key);
    g_hash_table_iter_init(&iter, ghash);
    while (cnt < MAX_IPS && g_hash_table_iter_next(&iter, &ikey, NULL)) {
        arkime_db_geo_lookup6(session, *(struct in6_addr *)ikey, &geos[cnt]);

        if (IN6_IS_ADDR_V4MAPPED((struct in6_addr *)ikey)) {
            arkime_ip4tostr(ARKIME_V6_TO_V4(*(struct in6_addr *)ikey), ip, sizeof(ip));
        } else {
            inet_ntop(AF_INET6, ikey, ip, sizeof(ip));
        }

        BSB_EXPORT_sprintf(*jbsb, "\"%s\",", ip);
        cnt++;
    }
    BSB_EXPORT_rewind(*jbsb, 1); // Remove last comma
    BSB_EXPORT_cstr(*jbsb, "],");

    BSB_EXPORT_sprintf(*jbsb, "\"%.*sGEO\":[", keyLen - 2, key);
    for (i = 0; i < cnt; i++) {
        if (geos[i].country) {
            BSB_EXPORT_sprintf(*jbsb, "\"%.*s\",", geos[i].countryLen, geos[i].country);
        } else {
            BSB_EXPORT_cstr(*jbsb, "\"---\",");
        }
    }
    BSB_EXPORT_rewind(*jbsb, 1); // Remove last comma
    BSB_EXPORT_cstr(*jbsb, "],");

    BSB_EXPORT_sprintf(*jbsb, "\"%.*sASN\":[", keyLen - 2, key);
    for (i = 0; i < cnt; i++) {
        if (geos[i].asn) {
            BSB_EXPORT_sprintf(*jbsb, "\"AS%u ", geos[i].asNum);
            arkime_db_js0n_str_unquoted(jbsb, (uint8_t *)geos[i].asn, geos[i].asnLen, TRUE);
            BSB_EXPORT_cstr(*jbsb, "\",");

        } else {
            BSB_EXPORT_cstr(*jbsb, "\"---\",");
        }
    }
    BSB_EXPORT_rewind(*jbsb, 1); // Remove last comma
    BSB_EXPORT_cstr(*jbsb, "],");

    BSB_EXPORT_sprintf(*jbsb, "\"%.*sRIR\":[", keyLen - 2, key);
    for (i = 0; i < cnt; i++) {
        if (geos[i].rir) {
            BSB_EXPORT_sprintf(*jbsb, "\"%s\",", geos[i].rir);
        } else {
            BSB_EXPORT_cstr(*jbsb, "\"\",");
        }
    }
    BSB_EXPORT_rewind(*jbsb, 1); // Remove last comma
    BSB_EXPORT_cstr(*jbsb, "],");

    g_hash_table_destroy(ghash);
}
/*******************************************************************************************/
LOCAL void dns_save(BSB *jbsb, ArkimeFieldObject_t *object, struct arkime_session *session)
{
    if (object->object == NULL) {
        return;
    }

    char ipAAAA[INET6_ADDRSTRLEN];
    ArkimeString_t *string;

    DNS_t *dns = (DNS_t *)object->object;

#ifdef DNSDEBUG
    int offset = BSB_LENGTH(*jbsb);
#endif

    BSB_EXPORT_u08(*jbsb, '{');

#ifdef DNSDEBUG
    LOG("DNSDEBUG: Host: %s, Opcode: %s, QC ID: %u, QT ID: %u", dns->query.hostname, dns->query.opcode, dns->query.class_id, dns->query.type_id);
#endif

    BSB_EXPORT_sprintf(*jbsb, "\"opcode\":\"%s\",", dns->query.opcode);
    BSB_EXPORT_sprintf(*jbsb, "\"queryHost\":");
    arkime_db_js0n_str(jbsb, (uint8_t *)dns->query.hostname, TRUE);
    BSB_EXPORT_u08(*jbsb, ',');
    if (dns->query.class)
        BSB_EXPORT_sprintf(*jbsb, "\"qc\":\"%s\",", dns->query.class);
    else if (dns->query.class_id) // RFC 3597 style for unknown classes, omit for reserved 0 (synthesized mDNS entries)
        BSB_EXPORT_sprintf(*jbsb, "\"qc\":\"CLASS%u\",", dns->query.class_id);
    if (dns->query.type)
        BSB_EXPORT_sprintf(*jbsb, "\"qt\":\"%s\",", dns->query.type);
    else if (dns->query.type_id) // RFC 3597 style for unknown types, omit for reserved 0 (synthesized mDNS entries)
        BSB_EXPORT_sprintf(*jbsb, "\"qt\":\"TYPE%u\",", dns->query.type_id);

    if (HASH_COUNT(s_, dns->hosts) > 0) {
        // ES fills hostTokens via copy_to+analyzer; emit it here for sessions
        // stores without that machinery. Must run before SAVE_STRING_HASH,
        // which frees the strings as it emits.
        if (arkime_db_tokens_enabled()) {
            BSB_EXPORT_cstr(*jbsb, "\"hostTokens\":[");
            HASH_FORALL2(s_, dns->hosts, string) {
                arkime_db_export_tokens_str(jbsb, string->str);
            }
            if (*(BSB_WORK_PTR(*jbsb) - 1) == ',') {
                BSB_EXPORT_rewind(*jbsb, 1);
            }
            BSB_EXPORT_cstr(*jbsb, "],");
        }
        SAVE_STRING_HASH(dns->hosts, "host");
    }
    if (HASH_COUNT(s_, *(dns->nsHosts)) > 0) {
        SAVE_STRING_HASH(*(dns->nsHosts), "nameserverHost");
    }
    if (HASH_COUNT(s_, *(dns->mxHosts)) > 0) {
        SAVE_STRING_HASH(*(dns->mxHosts), "mailserverHost");
    }
    if (HASH_COUNT(s_, *(dns->punyHosts)) > 0) {
        SAVE_STRING_HASH(*(dns->punyHosts), "puny");
    }

    if (dns->ips && g_hash_table_size(dns->ips) > 0) {
        dns_save_ip_ghash(jbsb, session, dns->ips, "ip", 2);
        dns->ips = 0;
    }
    if (dns->nsIPs && g_hash_table_size(dns->nsIPs) > 0) {
        dns_save_ip_ghash(jbsb, session, dns->nsIPs, "nameserverIp", 12);
        dns->nsIPs = 0;
    }
    if (dns->mxIPs && g_hash_table_size(dns->mxIPs) > 0) {
        dns_save_ip_ghash(jbsb, session, dns->mxIPs, "mailserverIp", 12);
        dns->mxIPs = 0;
    }

    if (dns->headerFlags) {
        BSB_EXPORT_cstr(*jbsb, "\"headerFlags\": [");
        for (int i = 0; i < ARRAY_LEN(flagsStr); i++) {
            if (dns->headerFlags & (1 << (6 - i))) {
                BSB_EXPORT_sprintf(*jbsb, "\"%s\",", flagsStr[i]);
            }
        }
        BSB_EXPORT_rewind(*jbsb, 1); // Remove the last comma
        BSB_EXPORT_cstr(*jbsb, "],");
    }

    if (dns->rcode_id != -1) {
        BSB_EXPORT_sprintf(*jbsb, "\"status\":\"%s\",", dns->rcode);
        if (dnsOutputAnswers) {
            BSB_EXPORT_sprintf(*jbsb, "\"answersCnt\":%d,", DLL_COUNT(t_, &dns->answers));
            if (DLL_COUNT(t_, &dns->answers) > 0) {
                BSB_EXPORT_cstr(*jbsb, "\"answers\":[");
                DNSAnswer_t *answer;
                while (DLL_POP_HEAD(t_, &dns->answers, answer)) {
                    BSB_EXPORT_u08(*jbsb, '{');
#ifdef DNSDEBUG
                    LOG("DNSDEBUG: Answer Type: %d", answer->type_id);
#endif
                    switch (answer->type_id) {
                    case DNS_RR_A: {
                        BSB_EXPORT_sprintf(*jbsb, "\"ip\":\"%u.%u.%u.%u\",", answer->ipA & 0xff, (answer->ipA >> 8) & 0xff, (answer->ipA >> 16) & 0xff, (answer->ipA >> 24) & 0xff);
                    }
                    break;
                    case DNS_RR_NS: {
                        BSB_EXPORT_cstr(*jbsb, "\"nameserver\":");
                        arkime_db_js0n_str(jbsb, (uint8_t *)answer->nsdname, TRUE);
                        BSB_EXPORT_u08(*jbsb, ',');
                        g_free(answer->nsdname);
                    }
                    break;
                    case DNS_RR_CNAME: {
                        BSB_EXPORT_cstr(*jbsb, "\"cname\":");
                        arkime_db_js0n_str(jbsb, (uint8_t *)answer->cname, TRUE);
                        BSB_EXPORT_u08(*jbsb, ',');
                        g_free(answer->cname);
                    }
                    break;
                    case DNS_RR_PTR: {
                        BSB_EXPORT_cstr(*jbsb, "\"ptr\":");
                        arkime_db_js0n_str(jbsb, (uint8_t *)answer->ptrdname, TRUE);
                        BSB_EXPORT_u08(*jbsb, ',');
                        g_free(answer->ptrdname);
                    }
                    break;
                    case DNS_RR_MX: {
                        BSB_EXPORT_sprintf(*jbsb, "\"priority\":%u,\"mx\":", answer->mx->preference);
                        arkime_db_js0n_str(jbsb, (uint8_t *)answer->mx->exchange, TRUE);
                        BSB_EXPORT_u08(*jbsb, ',');
                        g_free(answer->mx->exchange);
                        ARKIME_TYPE_FREE(DNSMXRData_t, answer->mx);
                    }
                    break;
                    case DNS_RR_SRV: {
                        BSB_EXPORT_sprintf(*jbsb, "\"priority\":%u,\"weight\":%u,\"port\":%u,\"srv\":",
                                           answer->srv->priority, answer->srv->weight, answer->srv->port);
                        arkime_db_js0n_str(jbsb, (uint8_t *)answer->srv->target, TRUE);
                        BSB_EXPORT_u08(*jbsb, ',');
                        g_free(answer->srv->target);
                        ARKIME_TYPE_FREE(DNSSRVRData_t, answer->srv);
                    }
                    break;
                    case DNS_RR_AAAA: {
                        if (IN6_IS_ADDR_V4MAPPED((struct in6_addr *)answer->ipAAAA)) {
                            uint32_t ip = ARKIME_V6_TO_V4(*(struct in6_addr *)answer->ipAAAA);
                            snprintf(ipAAAA, sizeof(ipAAAA), "%u.%u.%u.%u", ip & 0xff, (ip >> 8) & 0xff, (ip >> 16) & 0xff, (ip >> 24) & 0xff);
                        } else {
                            inet_ntop(AF_INET6, answer->ipAAAA, ipAAAA, sizeof(ipAAAA));
                        }
                        BSB_EXPORT_sprintf(*jbsb, "\"ip\":\"%s\",", ipAAAA);
                        g_free(answer->ipAAAA);
                    }
                    break;
                    case DNS_RR_TXT: {
                        if (answer->txts && answer->txts->len > 0) {
                            BSB_EXPORT_cstr(*jbsb, "\"txt\":[");
                            for (guint t = 0; t < answer->txts->len; t++) {
                                if (t > 0)
                                    BSB_EXPORT_u08(*jbsb, ',');
                                arkime_db_js0n_str(jbsb, (uint8_t *)g_ptr_array_index(answer->txts, t), TRUE);
                            }
                            BSB_EXPORT_cstr(*jbsb, "],");
                        }
                        if (answer->txts) {
                            g_ptr_array_free(answer->txts, TRUE);
                            answer->txts = NULL;
                        }
                    }
                    break;
                    case DNS_RR_HTTPS: {
                        BSB_EXPORT_cstr(*jbsb, "\"https\":\"HTTPS ");
                        BSB_EXPORT_sprintf(*jbsb, "%u ", answer->svcb->priority);
                        arkime_db_js0n_str_unquoted(jbsb, (uint8_t *)answer->svcb->dname, -1, TRUE);
                        BSB_EXPORT_u08(*jbsb, ' ');
                        g_free(answer->svcb->dname);

                        while (DLL_COUNT(t_, &(answer->svcb->fieldValues)) > 0) {
                            DNSSVCBRDataFieldValue_t *fieldValue;
                            DLL_POP_HEAD(t_, &(answer->svcb->fieldValues), fieldValue);
                            switch (fieldValue->key) {
                            case SVCB_PARAM_KEY_ALPN: {
                                BSB_EXPORT_cstr(*jbsb, "alpn=");
                                GPtrArray *alpnValues = (GPtrArray *)fieldValue->value;
                                for (int i = 0; i < (int)alpnValues->len; i++) {
                                    arkime_db_js0n_str_unquoted(jbsb, g_ptr_array_index(alpnValues, i), -1, TRUE);
                                    BSB_EXPORT_u08(*jbsb, ',');
                                }
                                if (alpnValues->len > 0)
                                    BSB_EXPORT_rewind(*jbsb, 1); // Remove last comma
                                BSB_EXPORT_cstr(*jbsb, " ");
                                g_ptr_array_free(alpnValues, TRUE);
                            }
                            break;
                            case SVCB_PARAM_KEY_PORT: {
                                BSB_EXPORT_sprintf(*jbsb, "port=%u ", *(uint16_t *)fieldValue->value);
                                ARKIME_TYPE_FREE(uint16_t, (uint16_t *)fieldValue->value);
                            }
                            break;
                            case SVCB_PARAM_KEY_IPV4_HINT: {
                                BSB_EXPORT_cstr(*jbsb, "ipv4hint=");
                                GArray *ipv4Values = (GArray *)fieldValue->value;
                                for (int i = 0; i < (int)ipv4Values->len; i++) {
                                    uint32_t ip = g_array_index(ipv4Values, uint32_t, i);
                                    BSB_EXPORT_sprintf(*jbsb, "%u.%u.%u.%u,", ip & 0xff, (ip >> 8) & 0xff, (ip >> 16) & 0xff, (ip >> 24) & 0xff);
                                }
                                if (ipv4Values->len > 0)
                                    BSB_EXPORT_rewind(*jbsb, 1); // Remove last comma
                                BSB_EXPORT_cstr(*jbsb, " ");
                                g_array_free(ipv4Values, TRUE);
                            }
                            break;
                            case SVCB_PARAM_KEY_IPV6_HINT: {
                                BSB_EXPORT_cstr(*jbsb, "ipv6hint=");
                                GPtrArray *ipv6Values = (GPtrArray *)fieldValue->value;
                                for (int i = 0; i < (int)ipv6Values->len; i++) {
                                    if (IN6_IS_ADDR_V4MAPPED((struct in6_addr *)g_ptr_array_index(ipv6Values, i))) {
                                        uint32_t ip = ARKIME_V6_TO_V4(*(struct in6_addr *)g_ptr_array_index(ipv6Values, i));
                                        snprintf(ipAAAA, sizeof(ipAAAA), "%u.%u.%u.%u", ip & 0xff, (ip >> 8) & 0xff, (ip >> 16) & 0xff, (ip >> 24) & 0xff);
                                    } else {
                                        inet_ntop(AF_INET6, g_ptr_array_index(ipv6Values, i), ipAAAA, sizeof(ipAAAA));
                                    }
                                    BSB_EXPORT_sprintf(*jbsb, "%s,", ipAAAA);
                                }
                                if (ipv6Values->len > 0)
                                    BSB_EXPORT_rewind(*jbsb, 1); // Remove last comma
                                BSB_EXPORT_cstr(*jbsb, " ");
                                g_ptr_array_free(ipv6Values, TRUE);
                            }
                            break;
                            }

                            ARKIME_TYPE_FREE(DNSSVCBRDataFieldValue_t, fieldValue);
                        }
                        BSB_EXPORT_rewind(*jbsb, 1); // remove the last space
                        BSB_EXPORT_cstr(*jbsb, "\",");
                        ARKIME_TYPE_FREE(DNSSVCBRData_t, answer->svcb);
                    }
                    break;
                    case DNS_RR_CAA: {
                        BSB_EXPORT_cstr(*jbsb, "\"caa\":\"CAA ");
                        BSB_EXPORT_sprintf(*jbsb, "%d ", answer->caa->flags);
                        arkime_db_js0n_str_unquoted(jbsb, (uint8_t *)answer->caa->tag, -1, TRUE);
                        BSB_EXPORT_u08(*jbsb, ' ');
                        arkime_db_js0n_str_unquoted(jbsb, (uint8_t *)answer->caa->value, strlen(answer->caa->value), TRUE);
                        BSB_EXPORT_cstr(*jbsb, "\",");
                        g_free(answer->caa->tag);
                        g_free(answer->caa->value);
                        ARKIME_TYPE_FREE(DNSCAARData_t, answer->caa);
                    }
                    break;
                    case DNS_RR_RRSIG: {
                        const char *typeCoveredStr = (answer->rrsig->typeCovered < ARRAY_LEN(qtypes) && qtypes[answer->rrsig->typeCovered]) ?
                                                     qtypes[answer->rrsig->typeCovered] : "UNKNOWN";
                        BSB_EXPORT_sprintf(*jbsb, "\"rrsig\":\"RRSIG %s %u %u %u %u %u %u ",
                                           typeCoveredStr,
                                           answer->rrsig->algorithm,
                                           answer->rrsig->labels,
                                           answer->rrsig->originalTTL,
                                           answer->rrsig->expiration,
                                           answer->rrsig->inception,
                                           answer->rrsig->keyTag);
                        arkime_db_js0n_str_unquoted(jbsb, (uint8_t *)answer->rrsig->signerName, -1, TRUE);
                        BSB_EXPORT_cstr(*jbsb, "\",");
                        g_free(answer->rrsig->signerName);
                        ARKIME_TYPE_FREE(DNSRRSIGRData_t, answer->rrsig);
                    }
                    break;
                    case DNS_RR_NSEC: {
                        BSB_EXPORT_cstr(*jbsb, "\"nsec\":\"NSEC ");
                        arkime_db_js0n_str_unquoted(jbsb, (uint8_t *)answer->nsec->nextDomainName, -1, TRUE);
                        BSB_EXPORT_u08(*jbsb, ' ');
                        arkime_db_js0n_str_unquoted(jbsb, (uint8_t *)answer->nsec->typeList, -1, TRUE);
                        BSB_EXPORT_cstr(*jbsb, "\",");
                        g_free(answer->nsec->nextDomainName);
                        g_free(answer->nsec->typeList);
                        ARKIME_TYPE_FREE(DNSNSECRData_t, answer->nsec);
                    }
                    break;
                    case DNS_RR_DS: {
                        BSB_EXPORT_sprintf(*jbsb, "\"ds\":\"DS %u %u %u %s\",",
                                           answer->ds->keyTag,
                                           answer->ds->algorithm,
                                           answer->ds->digestType,
                                           answer->ds->digest);
                        g_free(answer->ds->digest);
                        ARKIME_TYPE_FREE(DNSDSRData_t, answer->ds);
                    }
                    break;
                    }

                    if (answer->class)
                        BSB_EXPORT_sprintf(*jbsb, "\"class\":\"%s\",", answer->class);
                    if (answer->type)
                        BSB_EXPORT_sprintf(*jbsb, "\"type\":\"%s\",", answer->type);
                    BSB_EXPORT_sprintf(*jbsb, "\"ttl\":%u,", answer->ttl);


                    if (answer->name) {
                        if (answer->name != root) {
                            BSB_EXPORT_sprintf(*jbsb, "\"name\":");
                            arkime_db_js0n_str(jbsb, (uint8_t *)answer->name, TRUE);
                            BSB_EXPORT_u08(*jbsb, ',');
                            g_free(answer->name);
                        } else {
                            BSB_EXPORT_sprintf(*jbsb, "\"name\":\"%s\",", answer->name);
                        }
                    }

                    ARKIME_TYPE_FREE(DNSAnswer_t, answer);

                    BSB_EXPORT_rewind(*jbsb, 1); // Remove the last comma
                    BSB_EXPORT_u08(*jbsb, '}');
                    BSB_EXPORT_u08(*jbsb, ',');
                }
                BSB_EXPORT_rewind(*jbsb, 1); // Remove the last comma
                BSB_EXPORT_u08(*jbsb, ']');
                BSB_EXPORT_u08(*jbsb, ',');
            }
        }
    }

    BSB_EXPORT_rewind(*jbsb, 1); // Remove the last comma
    BSB_EXPORT_u08(*jbsb, '}');

#ifdef DNSDEBUG
    LOG("DNSDEBUG: JSON=%.*s\n", (int)(BSB_LENGTH(*jbsb) - offset), jbsb->buf + offset);
#endif
}
/*******************************************************************************************/
LOCAL void dns_free_object(ArkimeFieldObject_t *object)
{
    if (object->object == NULL) {
        ARKIME_TYPE_FREE(ArkimeFieldObject_t, object);
        return;
    }

    DNS_t *dns = (DNS_t *)object->object;

    DNSAnswer_t *answer;

    while (DLL_POP_HEAD(t_, &dns->answers, answer)) {
        dns_free_answer(answer);
    }

    if (dns->query.hostname && dns->query.hostname != root) {
        g_free(dns->query.hostname);
    }

    ArkimeString_t *hstring;

    HASH_FORALL_POP_HEAD2(s_, dns->hosts, hstring) {
        g_free(hstring->str);
        ARKIME_TYPE_FREE(ArkimeString_t, hstring);
    }

    if (dns->nsHosts) {
        HASH_FORALL_POP_HEAD2(s_, *(dns->nsHosts), hstring) {
            g_free(hstring->str);
            ARKIME_TYPE_FREE(ArkimeString_t, hstring);
        }
        ARKIME_TYPE_FREE(ArkimeStringHashStd_t, dns->nsHosts);
    }
    if (dns->mxHosts) {
        HASH_FORALL_POP_HEAD2(s_, *(dns->mxHosts), hstring) {
            g_free(hstring->str);
            ARKIME_TYPE_FREE(ArkimeString_t, hstring);
        }
        ARKIME_TYPE_FREE(ArkimeStringHashStd_t, dns->mxHosts);
    }
    if (dns->punyHosts) {
        HASH_FORALL_POP_HEAD2(s_, *(dns->punyHosts), hstring) {
            g_free(hstring->str);
            ARKIME_TYPE_FREE(ArkimeString_t, hstring);
        }
        ARKIME_TYPE_FREE(ArkimeStringHashStd_t, dns->punyHosts);
    }
    if (dns->ips) {
        g_hash_table_destroy(dns->ips);
    }
    if (dns->nsIPs) {
        g_hash_table_destroy(dns->nsIPs);
    }
    if (dns->mxIPs) {
        g_hash_table_destroy(dns->mxIPs);
    }

    ARKIME_TYPE_FREE(DNS_t, dns);
    ARKIME_TYPE_FREE(ArkimeFieldObject_t, object);
}
/*******************************************************************************************/
SUPPRESS_UNSIGNED_INTEGER_OVERFLOW
SUPPRESS_SHIFT
SUPPRESS_INT_CONVERSION
LOCAL uint32_t dns_hash(const void *keyv)
{
    DNS_t *key      = (DNS_t *)keyv;

    uint32_t hostname_hash = FNV_OFFSET;
    const uint8_t *s = (uint8_t *) key->query.hostname;

    while (*s) {
        hostname_hash ^= (uint32_t) * s++; // NOTE: make this toupper(*s) or tolower(*s) if you want case-insensitive hashes
        hostname_hash *= FNV_PRIME; // 32 bit magic FNV-1a prime
    }

    uint32_t hash = (hostname_hash ^ (key->query.opcode_id << 24 | key->query.packet_uid << 8) ^ (key->query.type_id << 16 | key->query.class_id));

#ifdef DNSDEBUG
    LOG("DNSDEBUG: Host hash: %u/Object hash: %u", hostname_hash, hash);
#endif

    return hash;
}
/*******************************************************************************************/
LOCAL int dns_cmp(const void *keyv, const void *elementv)
{
    DNS_t *keyDNS      = (DNS_t *)keyv;
    ArkimeFieldObject_t *element = (ArkimeFieldObject_t *)elementv;

    DNS_t *elementDNS;

    if (element->object == NULL) {
        return 0;
    }

    elementDNS = (DNS_t *)element->object;

    return keyDNS->query.packet_uid == elementDNS->query.packet_uid &&
           keyDNS->query.opcode_id == elementDNS->query.opcode_id &&
           keyDNS->query.class_id == elementDNS->query.class_id &&
           keyDNS->query.type_id == elementDNS->query.type_id &&
           strcmp(keyDNS->query.hostname, elementDNS->query.hostname) == 0;
}
/******************************************************************************/
LOCAL void *dns_getcb_host(const ArkimeSession_t *session, int UNUSED(pos))
{
    if (!session->fields[dnsField])
        return NULL;

    GHashTable *hash = g_hash_table_new_full(arkime_string_hash_keyed, g_str_equal, NULL, NULL);

    const ArkimeFieldObjectHashStd_t *ohash = session->fields[dnsField]->ohash;
    ArkimeFieldObject_t *object;

    HASH_FORALL2(o_, *ohash, object) {
        const DNS_t *dns = (DNS_t *)object->object;
        g_hash_table_insert(hash, dns->query.hostname, GINT_TO_POINTER(1));
        ArkimeString_t *hstring;
        HASH_FORALL2(s_, dns->hosts, hstring) {
            g_hash_table_insert(hash, hstring->str, GINT_TO_POINTER(1));
        }
    }

    arkime_free_later(hash, (GDestroyNotify) g_hash_table_destroy);
    return hash;
}
/******************************************************************************/
LOCAL void *dns_getcb_host_mailserver(const ArkimeSession_t *session, int UNUSED(pos))
{
    if (!session->fields[dnsField])
        return NULL;

    GHashTable *hash = g_hash_table_new_full(arkime_string_hash_keyed, g_str_equal, NULL, NULL);

    const ArkimeFieldObjectHashStd_t *ohash = session->fields[dnsField]->ohash;
    ArkimeFieldObject_t *object;

    HASH_FORALL2(o_, *ohash, object) {
        const DNS_t *dns = (DNS_t *)object->object;
        if (dns->mxHosts) {
            ArkimeString_t *hstring;
            HASH_FORALL2(s_, *(dns->mxHosts), hstring) {
                g_hash_table_insert(hash, hstring->str, GINT_TO_POINTER(1));
            }
        }
    }

    arkime_free_later(hash, (GDestroyNotify) g_hash_table_destroy);
    return hash;
}
/******************************************************************************/
LOCAL void *dns_getcb_host_nameserver(const ArkimeSession_t *session, int UNUSED(pos))
{
    if (!session->fields[dnsField])
        return NULL;

    GHashTable *hash = g_hash_table_new_full(arkime_string_hash_keyed, g_str_equal, NULL, NULL);

    const ArkimeFieldObjectHashStd_t *ohash = session->fields[dnsField]->ohash;
    ArkimeFieldObject_t *object;

    HASH_FORALL2(o_, *ohash, object) {
        const DNS_t *dns = (DNS_t *)object->object;
        if (dns->nsHosts) {
            ArkimeString_t *hstring;
            HASH_FORALL2(s_, *(dns->nsHosts), hstring) {
                g_hash_table_insert(hash, hstring->str, GINT_TO_POINTER(1));
            }
        }
    }

    arkime_free_later(hash, (GDestroyNotify) g_hash_table_destroy);
    return hash;
}
/******************************************************************************/
LOCAL void *dns_getcb_puny(const ArkimeSession_t *session, int UNUSED(pos))
{
    if (!session->fields[dnsField])
        return NULL;

    GHashTable *hash = g_hash_table_new_full(arkime_string_hash_keyed, g_str_equal, NULL, NULL);

    const ArkimeFieldObjectHashStd_t *ohash = session->fields[dnsField]->ohash;
    ArkimeFieldObject_t *object;

    HASH_FORALL2(o_, *ohash, object) {
        const DNS_t *dns = (DNS_t *)object->object;
        if (dns->punyHosts) {
            ArkimeString_t *hstring;
            HASH_FORALL2(s_, *(dns->punyHosts), hstring) {
                g_hash_table_insert(hash, hstring->str, GINT_TO_POINTER(1));
            }
        }
    }

    arkime_free_later(hash, (GDestroyNotify) g_hash_table_destroy);
    return hash;
}
/******************************************************************************/
LOCAL void *dns_getcb_status(const ArkimeSession_t *session, int UNUSED(pos))
{
    if (!session->fields[dnsField])
        return NULL;

    GHashTable *hash = g_hash_table_new_full(arkime_string_hash_keyed, g_str_equal, NULL, NULL);

    const ArkimeFieldObjectHashStd_t *ohash = session->fields[dnsField]->ohash;
    ArkimeFieldObject_t *object;

    HASH_FORALL2(o_, *ohash, object) {
        const DNS_t *dns = (DNS_t *)object->object;
        if (dns->rcode)
            g_hash_table_insert(hash, dns->rcode, GINT_TO_POINTER(1));
    }

    arkime_free_later(hash, (GDestroyNotify) g_hash_table_destroy);
    return hash;
}
/******************************************************************************/
LOCAL void *dns_getcb_opcode(const ArkimeSession_t *session, int UNUSED(pos))
{
    if (!session->fields[dnsField])
        return NULL;

    GHashTable *hash = g_hash_table_new_full(arkime_string_hash_keyed, g_str_equal, NULL, NULL);

    const ArkimeFieldObjectHashStd_t *ohash = session->fields[dnsField]->ohash;
    ArkimeFieldObject_t *object;

    HASH_FORALL2(o_, *ohash, object) {
        const DNS_t *dns = (DNS_t *)object->object;
        if (dns->query.opcode)
            g_hash_table_insert(hash, dns->query.opcode, GINT_TO_POINTER(1));
    }

    arkime_free_later(hash, (GDestroyNotify) g_hash_table_destroy);
    return hash;
}
/******************************************************************************/
LOCAL void *dns_getcb_query_type(const ArkimeSession_t *session, int UNUSED(pos))
{
    if (!session->fields[dnsField])
        return NULL;

    GHashTable *hash = g_hash_table_new_full(arkime_string_hash_keyed, g_str_equal, NULL, NULL);

    const ArkimeFieldObjectHashStd_t *ohash = session->fields[dnsField]->ohash;
    ArkimeFieldObject_t *object;

    HASH_FORALL2(o_, *ohash, object) {
        const DNS_t *dns = (DNS_t *)object->object;
        if (dns->query.type)
            g_hash_table_insert(hash, dns->query.type, GINT_TO_POINTER(1));
    }

    arkime_free_later(hash, (GDestroyNotify) g_hash_table_destroy);
    return hash;
}
/******************************************************************************/
LOCAL void *dns_getcb_query_class(const ArkimeSession_t *session, int UNUSED(pos))
{
    if (!session->fields[dnsField])
        return NULL;

    GHashTable *hash = g_hash_table_new_full(arkime_string_hash_keyed, g_str_equal, NULL, NULL);

    const ArkimeFieldObjectHashStd_t *ohash = session->fields[dnsField]->ohash;
    ArkimeFieldObject_t *object;

    HASH_FORALL2(o_, *ohash, object) {
        const DNS_t *dns = (DNS_t *)object->object;
        if (dns->query.class)
            g_hash_table_insert(hash, dns->query.class, GINT_TO_POINTER(1));
    }

    arkime_free_later(hash, (GDestroyNotify) g_hash_table_destroy);
    return hash;
}
/******************************************************************************/
LOCAL void *dns_getcb_query_host(const ArkimeSession_t *session, int UNUSED(pos))
{
    if (!session->fields[dnsField])
        return NULL;

    GHashTable *hash = g_hash_table_new_full(arkime_string_hash_keyed, g_str_equal, NULL, NULL);

    const ArkimeFieldObjectHashStd_t *ohash = session->fields[dnsField]->ohash;
    ArkimeFieldObject_t *object;

    HASH_FORALL2(o_, *ohash, object) {
        const DNS_t *dns = (DNS_t *)object->object;
        g_hash_table_insert(hash, dns->query.hostname, GINT_TO_POINTER(1));
    }

    arkime_free_later(hash, (GDestroyNotify) g_hash_table_destroy);
    return hash;
}
/******************************************************************************/
void arkime_parser_init()
{
    parseDNSRecordAll = arkime_config_boolean(NULL, "parseDNSRecordAll", FALSE);
    dnsOutputAnswers = arkime_config_boolean(NULL, "dnsOutputAnswers", TRUE);

    dnsField = arkime_field_object_register("dns", "DNS Query/Responses", dns_save, dns_free_object, dns_hash, dns_cmp);

    queryEvent    = arkime_event_define("dns.query", "query_host:s,query_type:s,query_class:s,opcode:s");
    answerEvent   = arkime_event_define("dns.answer", "answer_name:s,answer_type:s,value:s,answer_ttl:i");
    responseEvent = arkime_event_define("dns.response", "query_host:s,query_type:s,status:s,answers:i");

    arkime_field_define("dns", "ip",
                        "ip.dns", "DNS IP",  "dns.ip",
                        "IP from DNS result",
                        ARKIME_FIELD_TYPE_IP_GHASH, ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_IPPRE,
                        "aliases", "[\"dns.ip\"]",
                        "category", "ip",
                        (char *)NULL);

    arkime_field_define("dns", "ip",
                        "ip.dns.nameserver", "DNS NS IP",  "dns.nameserverIp",
                        "IPs for nameservers",
                        ARKIME_FIELD_TYPE_IP_GHASH, ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_IPPRE,
                        "category", "ip",
                        (char *)NULL);

    arkime_field_define("dns", "ip",
                        "ip.dns.mailserver", "DNS MX IP",  "dns.mailserverIp",
                        "IPs for mailservers",
                        ARKIME_FIELD_TYPE_IP_GHASH, ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_IPPRE,
                        "category", "ip",
                        (char *)NULL);

    arkime_field_define("dns", "ip",
                        "ip.dns.all", "DNS All IP", "dnsipall",
                        "Shorthand for ip.dns or ip.dns.nameserver",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        "regex", "^ip\\\\.dns(?:(?!\\\\.(cnt|all)$).)*$",
                        (char *)NULL);

    arkime_field_define("dns", "lotermfield",
                        "host.dns", "DNS Host", "dns.host",
                        "DNS lookup hostname",
                        ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_FORCE_UTF8 | ARKIME_FIELD_FLAG_FAKE,
                        "aliases", "[\"dns.host\"]",
                        "category", "host",
                        (char *)NULL);

    dnsHostField = arkime_field_by_exp_add_internal("dns.host", ARKIME_FIELD_TYPE_STR_GHASH, dns_getcb_host, NULL);
    arkime_field_internal_sets_rules(dnsHostField);
    arkime_field_by_exp_add_special("host.dns", dnsHostField);

    arkime_field_define("dns", "lotextfield",
                        "host.dns.tokens", "Hostname Tokens", "dns.hostTokens",
                        "DNS lookup hostname tokens",
                        ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_FAKE,
                        "aliases", "[\"dns.host.tokens\"]",
                        (char *)NULL);

    arkime_field_define("dns", "lotermfield",
                        "host.dns.nameserver", "DNS NS Host", "dns.nameserverHost",
                        "Hostnames for Name Server",
                        ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_FORCE_UTF8 | ARKIME_FIELD_FLAG_FAKE,
                        "category", "host",
                        (char *)NULL);

    dnsHostNameserverField = arkime_field_by_exp_add_internal("host.dns.nameserver", ARKIME_FIELD_TYPE_STR_GHASH, dns_getcb_host_nameserver, NULL);
    arkime_field_internal_sets_rules(dnsHostNameserverField);

    arkime_field_define("dns", "lotermfield",
                        "host.dns.mailserver", "DNS MX Host", "dns.mailserverHost",
                        "Hostnames for Mail Exchange Server",
                        ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_FORCE_UTF8 | ARKIME_FIELD_FLAG_FAKE,
                        "category", "host",
                        (char *)NULL);

    dnsHostMailserverField = arkime_field_by_exp_add_internal("host.dns.mailserver", ARKIME_FIELD_TYPE_STR_GHASH, dns_getcb_host_mailserver, NULL);
    arkime_field_internal_sets_rules(dnsHostMailserverField);

    arkime_field_define("dns", "lotermfield",
                        "host.dns.all", "DNS All Host", "dnshostall",
                        "Shorthand for host.dns or host.dns.nameserver",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        "regex",  "^host\\\\.dns(?:(?!\\\\.(cnt|all|tokens)$).)*$",
                        (char *)NULL);

    arkime_field_define("dns", "lotermfield",
                        "dns.puny", "DNS Puny", "dns.puny",
                        "DNS lookup punycode",
                        ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    dnsPunyField = arkime_field_by_exp_add_internal("dns.puny", ARKIME_FIELD_TYPE_STR_GHASH, dns_getcb_puny, NULL);
    arkime_field_internal_sets_rules(dnsPunyField);

    arkime_field_define("dns", "uptermfield",
                        "dns.status", "DNS Status Code", "dns.status",
                        "DNS lookup return code",
                        ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    dnsStatusField = arkime_field_by_exp_add_internal("dns.status", ARKIME_FIELD_TYPE_STR_GHASH, dns_getcb_status, NULL);
    arkime_field_internal_sets_rules(dnsStatusField);

    arkime_field_define("dns", "uptermfield",
                        "dns.opcode", "DNS Op Code", "dns.opcode",
                        "DNS lookup op code",
                        ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    dnsOpcodeField = arkime_field_by_exp_add_internal("dns.opcode", ARKIME_FIELD_TYPE_STR_GHASH, dns_getcb_opcode, NULL);
    arkime_field_internal_sets_rules(dnsOpcodeField);

    arkime_field_define("dns", "uptermfield",
                        "dns.query.type", "DNS Query Type", "dns.qt",
                        "DNS lookup query type",
                        ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    dnsQueryTypeField = arkime_field_by_exp_add_internal("dns.query.type", ARKIME_FIELD_TYPE_STR_GHASH, dns_getcb_query_type, NULL);
    arkime_field_internal_sets_rules(dnsQueryTypeField);

    arkime_field_define("dns", "uptermfield",
                        "dns.query.class", "DNS Query Class", "dns.qc",
                        "DNS lookup query class",
                        ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    dnsQueryClassField = arkime_field_by_exp_add_internal("dns.query.class", ARKIME_FIELD_TYPE_STR_GHASH, dns_getcb_query_class, NULL);
    arkime_field_internal_sets_rules(dnsQueryClassField);

    arkime_field_define("dns", "lotermfield",
                        "dns.query.host", "DNS Query Host", "dns.queryHost",
                        "DNS Query Name",
                        0, ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_FAKE,
                        "category", "host",
                        (char *)NULL);

    dnsQueryHostField = arkime_field_by_exp_add_internal("dns.query.host", ARKIME_FIELD_TYPE_STR_GHASH, dns_getcb_query_host, NULL);
    arkime_field_internal_sets_rules(dnsQueryHostField);

    arkime_field_define("dns", "integer",
                        "dns.answer.cnt", "DNS Answers Cnt", "dns.answersCnt",
                        "Count of DNS Answers",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("dns", "uptermfield",
                        "dns.answer.type", "DNS Answer Type", "dns.answers.type",
                        "DNS Answer Type",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("dns", "uptermfield",
                        "dns.answer.class", "DNS Answer Class", "dns.answers.class",
                        "DNS Answer Class",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("dns", "integer",
                        "dns.answer.ttl", "DNS Answer TTL", "dns.answers.ttl",
                        "DNS Answer TTL",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("dns", "ip",
                        "dns.answer.ip", "DNS Answer IP", "dns.answers.ip",
                        "DNS Answer IP",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("dns", "lotermfield",
                        "dns.answer.cname", "DNS Answer CNAME", "dns.answers.cname",
                        "DNS Answer CNAME",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("dns", "lotermfield",
                        "dns.answer.ns", "DNS Answer NS", "dns.answers.nameserver",
                        "DNS Answer NS",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("dns", "lotermfield",
                        "dns.answer.mx", "DNS Answer MX", "dns.answers.mx",
                        "DNS Answer MX",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("dns", "integer",
                        "dns.answer.priority", "DNS Answer Priority", "dns.answers.priority",
                        "DNS Answer Priority",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("dns", "lotermfield",
                        "dns.answer.ptr", "DNS Answer PTR", "dns.answers.ptr",
                        "DNS Answer PTR",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("dns", "lotermfield",
                        "dns.answer.srv", "DNS Answer SRV", "dns.answers.srv",
                        "DNS Answer SRV Target",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("dns", "integer",
                        "dns.answer.port", "DNS Answer Port", "dns.answers.port",
                        "DNS Answer SRV Port",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("dns", "integer",
                        "dns.answer.weight", "DNS Answer Weight", "dns.answers.weight",
                        "DNS Answer SRV Weight",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("dns", "termfield",
                        "dns.answer.https", "DNS Answer HTTPS", "dns.answers.https",
                        "DNS Answer HTTPS",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("dns", "termfield",
                        "dns.answer.txt", "DNS Answer TXT", "dns.answers.txt",
                        "DNS Answer TXT",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("dns", "termfield",
                        "dns.answer.caa", "DNS Answer CAA", "dns.answers.caa",
                        "DNS Answer CAA",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("dns", "termfield",
                        "dns.answer.rrsig", "DNS Answer RRSIG", "dns.answers.rrsig",
                        "DNS Answer RRSIG",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("dns", "termfield",
                        "dns.answer.nsec", "DNS Answer NSEC", "dns.answers.nsec",
                        "DNS Answer NSEC",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("dns", "termfield",
                        "dns.answer.ds", "DNS Answer DS", "dns.answers.ds",
                        "DNS Answer DS",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("dns", "uptermfield",
                        "dns.header_flags", "DNS Header Flags", "dns.headerFlags",
                        "DNS Header Flags",
                        0, ARKIME_FIELD_FLAG_FAKE | ARKIME_FIELD_FLAG_CNT,
                        (char *)NULL);

    arkime_field_define("dns", "lotermfield",
                        "dns.answer.name", "DNS Name", "dns.answers.name",
                        "DNS Answer Name",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);


    arkime_parsers_classifier_register_port("dns", NULL, 53, ARKIME_PARSERS_PORT_TCP, dns_tcp_classify);

    arkime_parsers_classifier_register_port("dns", (void *)(long)0,   53, ARKIME_PARSERS_PORT_UDP, dns_udp_classify);
    arkime_parsers_classifier_register_port("llmnr", (void *)(long)1, 5355, ARKIME_PARSERS_PORT_UDP, dns_udp_classify);
    arkime_parsers_classifier_register_port("mdns", (void *)(long)2, 5353, ARKIME_PARSERS_PORT_UDP, dns_udp_classify);
}
