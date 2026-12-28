/* Copyright 2023 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#define OPENSSL_SUPPRESS_DEPRECATED
#include <openssl/sha.h>
#include "arkime.h"
#include <inttypes.h>
#include "openssl/objects.h"
#include <openssl/x509.h>
#include <openssl/ec.h>
#include <arpa/inet.h>
#include <sys/socket.h>

extern ArkimeConfig_t        config;

// The cert fields rules can read, the expressions are these after cert. or clientcert.
LOCAL const char *certStrExps[] = {"hash", "sha256", "issuer.cn", "issuer.on", "issuer.ou",
                                   "subject.cn", "subject.on", "subject.ou", "publicAlgorithm",
                                   "signatureAlgorithm", "curve", "alt.email", "alt.uri",
                                   "issuer.dn", "subject.dn"
                                  };
LOCAL const char *certIntExps[] = {"version", "keyLength", "exponent", "pathLen", "validfor",
                                   "validforSeconds", "remainingDays", "remainingSeconds"
                                  };

// The server's and client's certs are separate objects with the same fields
typedef struct {
    const char *exp;            // expression group
    const char *db;             // db object
    const char *selfSignedTag;
    const char *caTag;
    const char *maxTag;
    int         field;
    int         event;
    int         altField;
    int         serialField;
    int         strFields[G_N_ELEMENTS(certStrExps)];
    int         intFields[G_N_ELEMENTS(certIntExps)];
} CertPeer_t;

#define CERT_SERVER 0
#define CERT_CLIENT 1
#define CERT_PEERS  2
LOCAL CertPeer_t certPeers[CERT_PEERS] = {
    {.exp = "cert", .db = "cert", .selfSignedTag = "cert:self-signed", .caTag = "cert:certificate-authority", .maxTag = "cert:max-certs"},
    {.exp = "clientcert", .db = "clientCert", .selfSignedTag = "clientcert:self-signed", .caTag = "clientcert:certificate-authority", .maxTag = "clientcert:max-certs"}
};

// Each getter has a slot, the field position maps straight to it and the peer
#define CERT_ALT_SLOT    G_N_ELEMENTS(certStrExps)
#define CERT_SERIAL_SLOT (CERT_ALT_SLOT + 1)
#define CERT_INT_SLOT    (CERT_SERIAL_SLOT + 1)
#define CERT_SLOTS       (CERT_INT_SLOT + G_N_ELEMENTS(certIntExps))
LOCAL uint8_t certSlot[ARKIME_FIELDS_MAX];
LOCAL uint8_t certPeer[ARKIME_FIELDS_MAX];

// Getters run on the session's packet thread and reuse its array for the slot,
// the values point into the certs so a refill for the same session is identical
LOCAL void *certCache[ARKIME_MAX_PACKET_THREADS][CERT_PEERS][CERT_SLOTS];

#define MAX_CERTS 100

extern uint8_t    arkime_char_to_hexstr[256][3];

LOCAL uint32_t tls_process_certificate_wInfo_func;

/******************************************************************************/
/*
 * Certs Info
 */

#include "certs_info.h"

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
LOCAL void certinfo_save(BSB *jbsb, ArkimeFieldObject_t *object, ArkimeSession_t *session)
{
    if (object->object == NULL) {
        return;
    }

    ArkimeCertsInfo_t *ci = (ArkimeCertsInfo_t *)object->object;

    ArkimeString_t *string;

    BSB_EXPORT_u08(*jbsb, '{');

    if (ci->hash[0])
        BSB_EXPORT_sprintf(*jbsb, "\"hash\":\"%s\",", ci->hash);

    if (ci->publicAlgorithm)
        BSB_EXPORT_sprintf(*jbsb, "\"publicAlgorithm\":\"%s\",", ci->publicAlgorithm);
    if (ci->curve)
        BSB_EXPORT_sprintf(*jbsb, "\"curve\":\"%s\",", ci->curve);
    if (ci->signatureAlgorithm)
        BSB_EXPORT_sprintf(*jbsb, "\"signatureAlgorithm\":\"%s\",", ci->signatureAlgorithm);
    if (ci->sha256[0])
        BSB_EXPORT_sprintf(*jbsb, "\"sha256\":\"%s\",", ci->sha256);
    BSB_EXPORT_sprintf(*jbsb, "\"version\":%u,", ci->version);
    if (ci->keyLength)
        BSB_EXPORT_sprintf(*jbsb, "\"keyLength\":%u,", ci->keyLength);
    if (ci->exponent)
        BSB_EXPORT_sprintf(*jbsb, "\"exponent\":%" PRIu64 ",", ci->exponent);
    if (ci->pathLen >= 0)
        BSB_EXPORT_sprintf(*jbsb, "\"pathLen\":%d,", ci->pathLen);

    SAVE_STRING_HEAD(ci->issuer.commonName, "issuerCN");
    SAVE_STRING_HEAD(ci->issuer.orgName, "issuerON");
    SAVE_STRING_HEAD(ci->issuer.orgUnit, "issuerOU");
    SAVE_STRING_HEAD(ci->subject.commonName, "subjectCN");
    SAVE_STRING_HEAD(ci->subject.orgName, "subjectON");
    SAVE_STRING_HEAD(ci->subject.orgUnit, "subjectOU");

    if (ci->issuerDN && ci->issuerDN[0]) {
        BSB_EXPORT_cstr(*jbsb, "\"issuerDN\":");
        arkime_db_js0n_str(jbsb, (uint8_t *)ci->issuerDN, TRUE);
        BSB_EXPORT_u08(*jbsb, ',');
    }
    if (ci->subjectDN && ci->subjectDN[0]) {
        BSB_EXPORT_cstr(*jbsb, "\"subjectDN\":");
        arkime_db_js0n_str(jbsb, (uint8_t *)ci->subjectDN, TRUE);
        BSB_EXPORT_u08(*jbsb, ',');
    }

    if (ci->serialNumber) {
        uint32_t k;
        BSB_EXPORT_cstr(*jbsb, "\"serial\":\"");
        for (k = 0; k < ci->serialNumberLen; k++) {
            BSB_EXPORT_sprintf(*jbsb, "%02x", ci->serialNumber[k]);
        }
        BSB_EXPORT_u08(*jbsb, '"');
        BSB_EXPORT_u08(*jbsb, ',');
    }

    if (ci->alt.s_count > 0) {
        BSB_EXPORT_sprintf(*jbsb, "\"altCnt\":%d,", ci->alt.s_count);
    }
    SAVE_STRING_HEAD(ci->alt, "alt");
    SAVE_STRING_HEAD(ci->altEmail, "altEmail");
    SAVE_STRING_HEAD(ci->altUri, "altUri");
    SAVE_STRING_HEAD(ci->altIp, "altIp");

    BSB_EXPORT_sprintf(*jbsb, "\"notBefore\":%" PRId64 ",", ci->notBefore * 1000);
    BSB_EXPORT_sprintf(*jbsb, "\"notAfter\":%" PRId64 ",", ci->notAfter * 1000);
    if (ci->notAfter < ((uint64_t)session->firstPacket.tv_sec)) {
        BSB_EXPORT_sprintf(*jbsb, "\"remainingDays\":%" PRId64 ",", ((int64_t)0));
        BSB_EXPORT_sprintf(*jbsb, "\"remainingSeconds\":%" PRId64 ",", ((int64_t)0));
    } else {
        BSB_EXPORT_sprintf(*jbsb, "\"remainingDays\":%" PRId64 ",", ((int64_t)ci->notAfter - ((uint64_t)session->firstPacket.tv_sec)) / (60 * 60 * 24));
        BSB_EXPORT_sprintf(*jbsb, "\"remainingSeconds\":%" PRId64 ",", ((int64_t)ci->notAfter - ((uint64_t)session->firstPacket.tv_sec)));
    }
    BSB_EXPORT_sprintf(*jbsb, "\"validDays\":%" PRId64 ",", ((int64_t)ci->notAfter - (int64_t)ci->notBefore) / (60 * 60 * 24));
    BSB_EXPORT_sprintf(*jbsb, "\"validSeconds\":%" PRId64 ",", ((int64_t)ci->notAfter - (int64_t)ci->notBefore));

    if (ci->extra) {
        GHashTableIter         iter;
        gpointer               ikey;
        gpointer               ival;
        g_hash_table_iter_init(&iter, ci->extra);
        while (g_hash_table_iter_next(&iter, &ikey, &ival)) {
            BSB_EXPORT_sprintf(*jbsb, "\"%s\":\"%s\",", (char *)ikey, (char *)ival);
        }
    }

    BSB_EXPORT_rewind(*jbsb, 1); // Remove last comma

    BSB_EXPORT_u08(*jbsb, '}');
}
/******************************************************************************/
LOCAL void certinfo_free(ArkimeFieldObject_t *object)
{
    if (object->object == NULL) {
        ARKIME_TYPE_FREE(ArkimeFieldObject_t, object);
        return;
    }

    ArkimeCertsInfo_t *ci = (ArkimeCertsInfo_t *)object->object;

    ArkimeString_t *string;

    while (DLL_POP_HEAD(s_, &ci->alt, string)) {
        g_free(string->str);
        ARKIME_TYPE_FREE(ArkimeString_t, string);
    }
    while (DLL_POP_HEAD(s_, &ci->altEmail, string)) {
        g_free(string->str);
        ARKIME_TYPE_FREE(ArkimeString_t, string);
    }
    while (DLL_POP_HEAD(s_, &ci->altUri, string)) {
        g_free(string->str);
        ARKIME_TYPE_FREE(ArkimeString_t, string);
    }
    while (DLL_POP_HEAD(s_, &ci->altIp, string)) {
        g_free(string->str);
        ARKIME_TYPE_FREE(ArkimeString_t, string);
    }

    while (DLL_POP_HEAD(s_, &ci->issuer.commonName, string)) {
        g_free(string->str);
        ARKIME_TYPE_FREE(ArkimeString_t, string);
    }

    while (DLL_POP_HEAD(s_, &ci->issuer.orgName, string)) {
        g_free(string->str);
        ARKIME_TYPE_FREE(ArkimeString_t, string);
    }

    while (DLL_POP_HEAD(s_, &ci->issuer.orgUnit, string)) {
        g_free(string->str);
        ARKIME_TYPE_FREE(ArkimeString_t, string);
    }

    while (DLL_POP_HEAD(s_, &ci->subject.commonName, string)) {
        g_free(string->str);
        ARKIME_TYPE_FREE(ArkimeString_t, string);
    }

    while (DLL_POP_HEAD(s_, &ci->subject.orgName, string)) {
        g_free(string->str);
        ARKIME_TYPE_FREE(ArkimeString_t, string);
    }

    while (DLL_POP_HEAD(s_, &ci->subject.orgUnit, string)) {
        g_free(string->str);
        ARKIME_TYPE_FREE(ArkimeString_t, string);
    }

    if (ci->serialNumber)
        ARKIME_SIZE_FREE("serialNumber", ci->serialNumber);

    if (ci->extra)
        g_hash_table_destroy(ci->extra);

    g_free(ci->issuerDN);
    g_free(ci->subjectDN);
    g_free(ci->serialHex);
    ARKIME_TYPE_FREE(ArkimeCertsInfo_t, ci);
    ARKIME_TYPE_FREE(ArkimeFieldObject_t, object);
}

/******************************************************************************/
SUPPRESS_UNSIGNED_INTEGER_OVERFLOW
SUPPRESS_SHIFT
SUPPRESS_INT_CONVERSION
LOCAL uint32_t certinfo_hash(const void *key)
{
    ArkimeCertsInfo_t *ci = (ArkimeCertsInfo_t *)key;

    if (ci->serialNumberLen == 0) {
        return ((ci->issuer.commonName.s_count << 18) |
                (ci->issuer.orgName.s_count << 12) |
                (ci->subject.commonName.s_count << 6) |
                (ci->subject.orgName.s_count));
    }
    return ((ci->serialNumber[0] << 28) |
            (ci->serialNumber[ci->serialNumberLen - 1] << 24) |
            (ci->issuer.commonName.s_count << 18) |
            (ci->issuer.orgName.s_count << 12) |
            (ci->subject.commonName.s_count << 6) |
            (ci->subject.orgName.s_count));
}

/******************************************************************************/
LOCAL int certinfo_cmp(const void *keyv, const void *elementv)
{
    ArkimeFieldObject_t *element = (ArkimeFieldObject_t *)elementv;
    if (element->object == NULL) {
        return 0;
    }

    ArkimeCertsInfo_t  *keyCI     = (ArkimeCertsInfo_t *)keyv;
    ArkimeCertsInfo_t  *elementCI = (ArkimeCertsInfo_t *)element->object;

    // Make sure all the easy things to check are the same
    if (!((keyCI->serialNumberLen == elementCI->serialNumberLen) &&
          (memcmp(keyCI->serialNumber, elementCI->serialNumber, elementCI->serialNumberLen) == 0) &&
          (keyCI->issuer.commonName.s_count == elementCI->issuer.commonName.s_count) &&
          (keyCI->issuer.orgName.s_count == elementCI->issuer.orgName.s_count) &&
          (keyCI->issuer.orgUnit.s_count == elementCI->issuer.orgUnit.s_count) &&
          (keyCI->subject.commonName.s_count == elementCI->subject.commonName.s_count) &&
          (keyCI->subject.orgName.s_count == elementCI->subject.orgName.s_count) &&
          (keyCI->subject.orgUnit.s_count == elementCI->subject.orgUnit.s_count)
         )
       ) {

        return 0;
    }

    // Now see if all the other items are the same

    const ArkimeString_t *kstr, *estr;
    for (kstr = keyCI->issuer.commonName.s_next, estr = elementCI->issuer.commonName.s_next;
         kstr != (void *) & (keyCI->issuer.commonName);
         kstr = kstr->s_next, estr = estr->s_next) {

        if (strcmp(kstr->str, estr->str) != 0)
            return 0;
    }

    for (kstr = keyCI->issuer.orgName.s_next, estr = elementCI->issuer.orgName.s_next;
         kstr != (void *) & (keyCI->issuer.orgName);
         kstr = kstr->s_next, estr = estr->s_next) {

        if (strcmp(kstr->str, estr->str) != 0)
            return 0;
    }

    for (kstr = keyCI->issuer.orgUnit.s_next, estr = elementCI->issuer.orgUnit.s_next;
         kstr != (void *) & (keyCI->issuer.orgUnit);
         kstr = kstr->s_next, estr = estr->s_next) {

        if (strcmp(kstr->str, estr->str) != 0)
            return 0;
    }

    for (kstr = keyCI->subject.commonName.s_next, estr = elementCI->subject.commonName.s_next;
         kstr != (void *) & (keyCI->subject.commonName);
         kstr = kstr->s_next, estr = estr->s_next) {

        if (strcmp(kstr->str, estr->str) != 0)
            return 0;
    }

    for (kstr = keyCI->subject.orgName.s_next, estr = elementCI->subject.orgName.s_next;
         kstr != (void *) & (keyCI->subject.orgName);
         kstr = kstr->s_next, estr = estr->s_next) {

        if (strcmp(kstr->str, estr->str) != 0)
            return 0;
    }

    for (kstr = keyCI->subject.orgUnit.s_next, estr = elementCI->subject.orgUnit.s_next;
         kstr != (void *) & (keyCI->subject.orgUnit);
         kstr = kstr->s_next, estr = estr->s_next) {

        if (strcmp(kstr->str, estr->str) != 0)
            return 0;
    }

    return 1;
}
/******************************************************************************/
LOCAL void certinfo_key_usage(ArkimeCertsInfo_t *certs, BSB *bsb)
{
    uint32_t apc, atag, alen;

    while (BSB_REMAINING(*bsb) >= 2) {
        const uint8_t *value = arkime_parsers_asn_get_tlv(bsb, &apc, &atag, &alen);

        // OCTET STRING wrapping a BIT STRING {0x03, len, unusedBits, bits...};
        // keyCertSign is 0x04 in the first bits byte
        if (value && atag == 4 && alen >= 4 && value[0] == 3)
            certs->isCA = (value[3] & 0x04);
    }
}
/******************************************************************************/
LOCAL void certinfo_basic_constraints(ArkimeCertsInfo_t *certs, BSB *bsb)
{
    uint32_t apc, atag, alen;

    // optional critical BOOLEAN, then OCTET STRING wrapping SEQUENCE { cA BOOLEAN DEFAULT FALSE, pathLenConstraint INTEGER OPTIONAL }
    const uint8_t *value = arkime_parsers_asn_get_tlv(bsb, &apc, &atag, &alen);
    if (value && atag == 1)
        value = arkime_parsers_asn_get_tlv(bsb, &apc, &atag, &alen);
    if (!value || atag != 4)
        return;

    BSB obsb, sbsb;
    BSB_INIT(obsb, value, alen);
    value = arkime_parsers_asn_get_tlv(&obsb, &apc, &atag, &alen);
    if (!value || !apc)
        return;

    BSB_INIT(sbsb, value, alen);
    while (BSB_REMAINING(sbsb) >= 2) {
        value = arkime_parsers_asn_get_tlv(&sbsb, &apc, &atag, &alen);
        if (!value)
            return;
        if (atag == 1 && alen == 1 && value[0])
            certs->basicConstraintsCA = 1;
        else if (atag == 2 && alen >= 1 && alen <= 2)
            certs->pathLen = alen == 1 ? value[0] : (value[0] << 8 | value[1]);
    }
}
/******************************************************************************/
// Big CA certs have a few hundred alt names, subjects a handful of names
#define CERT_MAX_ALT_NAMES 256
#define CERT_MAX_NAMES     16
/******************************************************************************/
// Returns FALSE and tags the session once a list is full
LOCAL gboolean certinfo_room(ArkimeSession_t *session, const ArkimeStringHead_t *head, int max)
{
    if (head->s_count < max)
        return TRUE;
    if (session)
        arkime_session_add_tag(session, "cert-too-many-names");
    return FALSE;
}
/******************************************************************************/
// Lucene rejects a document with a term over 32766 bytes, leave room for escaping and case mapping
#define CERT_MAX_NAME_LEN 8192
LOCAL uint32_t certinfo_cap_len(ArkimeSession_t *session, const uint8_t *value, uint32_t len)
{
    if (len <= CERT_MAX_NAME_LEN)
        return len;
    if (session)
        arkime_session_add_tag(session, "cert-name-truncated");
    len = CERT_MAX_NAME_LEN;
    while (len > 0 && (value[len] & 0xc0) == 0x80) // don't split a UTF-8 character
        len--;
    return len;
}
/******************************************************************************/
LOCAL void certinfo_alt_add(ArkimeSession_t *session, ArkimeStringHead_t *head, const char *str, int len)
{
    if (!certinfo_room(session, head, CERT_MAX_ALT_NAMES))
        return;
    ArkimeString_t *element = ARKIME_TYPE_ALLOC0(ArkimeString_t);
    element->str = g_strndup(str, len);
    element->len = len;
    element->utf8 = 1;
    DLL_PUSH_TAIL(s_, head, element);
}
/******************************************************************************/
LOCAL void certinfo_alt_names(ArkimeSession_t *session, ArkimeCertsInfo_t *certs, BSB *bsb, char *lastOid, int depth, int inSan)
{
    uint32_t apc, atag, alen;

    if (depth > 20) // prevent stack overflow from malicious deep nesting
        return;

    while (BSB_REMAINING(*bsb) >= 2) {
        // GeneralName choices are context specific tags, a directoryName holds universal tags that must not be mistaken for them
        int cls = BSB_PEEK(*bsb) & 0xc0;
        uint8_t *value = arkime_parsers_asn_get_tlv(bsb, &apc, &atag, &alen);

        if (!value)
            return;

        if (apc) {
            BSB tbsb;
            BSB_INIT(tbsb, value, alen);
            certinfo_alt_names(session, certs, &tbsb, lastOid, depth + 1, inSan);
        } else if (!inSan && cls == 0 && atag == 6) {
            arkime_parsers_asn_decode_oid(lastOid, 100, value, alen);
            if (strcmp(lastOid, "2.5.29.15") == 0) {
                certinfo_key_usage(certs, bsb);
            }
            if (strcmp(lastOid, "2.5.29.19") == 0) {
                certinfo_basic_constraints(certs, bsb);
            }
            if (strcmp(lastOid, "2.5.29.17") != 0)
                lastOid[0] = 0;
        } else if (!inSan && lastOid[0] && atag == 4) {
            // subjectAltName extnValue, inside it the tags are GeneralName choices
            BSB tbsb;
            BSB_INIT(tbsb, value, alen);
            certinfo_alt_names(session, certs, &tbsb, lastOid, depth + 1, 1);
            return;
        } else if (inSan && cls == 0x80 && atag == 2) {
            alen = certinfo_cap_len(session, value, alen);
            if (!g_utf8_validate((char *)value, alen, NULL)) {
                arkime_session_add_tag(session, "bad-altname");
            } else if (certinfo_room(session, &certs->alt, CERT_MAX_ALT_NAMES)) {
                ArkimeString_t *element = ARKIME_TYPE_ALLOC0(ArkimeString_t);
                element->str = g_ascii_strdown((char *)value, alen);
                element->len = alen;
                element->utf8 = 1;
                DLL_PUSH_TAIL(s_, &certs->alt, element);
            }
        } else if (inSan && cls == 0x80 && (atag == 1 || atag == 6)) {
            // rfc822Name and uniformResourceIdentifier
            alen = certinfo_cap_len(session, value, alen);
            if (g_utf8_validate((char *)value, alen, NULL))
                certinfo_alt_add(session, atag == 1 ? &certs->altEmail : &certs->altUri, (char *)value, alen);
        } else if (inSan && cls == 0x80 && atag == 7 && (alen == 4 || alen == 16)) {
            char ipstr[INET6_ADDRSTRLEN];
            if (inet_ntop(alen == 4 ? AF_INET : AF_INET6, value, ipstr, sizeof(ipstr)))
                certinfo_alt_add(session, &certs->altIp, ipstr, strlen(ipstr));
        }
    }
    lastOid[0] = 0;
    return;
}
/******************************************************************************/
LOCAL void certinfo_process_depth(ArkimeSession_t *session, ArkimeCertInfo_t *ci, BSB *bsb, int depth)
{
    uint32_t apc, atag, alen;
    char lastOid[1000];
    lastOid[0] = 0;

    if (depth > 20) // ALW - prevent stack overflow from malicious deep nesting
        return;

    while (BSB_REMAINING(*bsb)) {
        uint8_t *value = arkime_parsers_asn_get_tlv(bsb, &apc, &atag, &alen);
        if (!value)
            return;

        if (apc) {
            BSB tbsb;
            BSB_INIT(tbsb, value, alen);
            certinfo_process_depth(session, ci, &tbsb, depth + 1);
        } else if (atag  == 6) {
            arkime_parsers_asn_decode_oid(lastOid, sizeof(lastOid), value, alen);
        } else if (lastOid[0] && (atag == 20 || atag == 19 || atag == 12)) {
            /* 20 == BER_UNI_TAG_TeletexString
             * 19 == BER_UNI_TAG_PrintableString
             * 12 == BER_UNI_TAG_UTF8String
             */
            alen = certinfo_cap_len(session, value, alen);
            if (strcmp(lastOid, "2.5.4.3") == 0) {
                if (!certinfo_room(session, &ci->commonName, CERT_MAX_NAMES))
                    continue;
                ArkimeString_t *element = ARKIME_TYPE_ALLOC0(ArkimeString_t);
                // g_utf8_strdown can read past the end of invalid utf8
                element->utf8 = atag == 12 && g_utf8_validate((char *)value, alen, NULL);
                if (element->utf8)
                    element->str = g_utf8_strdown((char *)value, alen);
                else
                    element->str = g_ascii_strdown((char *)value, alen);
                DLL_PUSH_TAIL(s_, &ci->commonName, element);
            } else if (strcmp(lastOid, "2.5.4.10") == 0) {
                if (!certinfo_room(session, &ci->orgName, CERT_MAX_NAMES))
                    continue;
                ArkimeString_t *element = ARKIME_TYPE_ALLOC0(ArkimeString_t);
                element->utf8 = atag == 12;
                element->str = g_strndup((char *)value, alen);
                DLL_PUSH_TAIL(s_, &ci->orgName, element);
            } else if (strcmp(lastOid, "2.5.4.11") == 0) {
                if (!certinfo_room(session, &ci->orgUnit, CERT_MAX_NAMES))
                    continue;
                ArkimeString_t *element = ARKIME_TYPE_ALLOC0(ArkimeString_t);
                element->utf8 = atag == 12;
                element->str = g_strndup((char *)value, alen);
                DLL_PUSH_TAIL(s_, &ci->orgUnit, element);
            }
        }
    }
}
/******************************************************************************/
LOCAL void certinfo_process_publickey(ArkimeCertsInfo_t *certs, uint8_t *data, uint32_t len)
{
    BSB bsb, tbsb;
    BSB_INIT(bsb, data, len);
    char oid[1000];

    uint32_t apc, atag, alen;
    uint8_t *value = arkime_parsers_asn_get_tlv(&bsb, &apc, &atag, &alen);

    BSB_INIT(tbsb, value, alen);
    value = arkime_parsers_asn_get_tlv(&tbsb, &apc, &atag, &alen);
    if (BSB_IS_ERROR(bsb) || BSB_IS_ERROR(tbsb) || !value) {
        certs->publicAlgorithm = "corrupt";
        return;
    }
    oid[0] = 0;
    arkime_parsers_asn_decode_oid(oid, sizeof(oid), value, alen);

    int nid = OBJ_txt2nid(oid);
    if (nid == 0)
        certs->publicAlgorithm = "unknown";
    else
        certs->publicAlgorithm = OBJ_nid2sn(nid);

    if (nid == NID_X9_62_id_ecPublicKey) {
        value = arkime_parsers_asn_get_tlv(&tbsb, &apc, &atag, &alen);
        if (BSB_IS_ERROR(tbsb) || !value || alen > 12)
            certs->curve = "corrupt";
        else {
            oid[0] = 0;
            arkime_parsers_asn_decode_oid(oid, sizeof(oid), value, alen);
            nid = OBJ_txt2nid(oid);
            if (nid == 0)
                certs->curve = "unknown";
            else {
                certs->curve = OBJ_nid2sn(nid);
                EC_GROUP *group = EC_GROUP_new_by_curve_name(nid);
                if (group) {
                    certs->keyLength = EC_GROUP_order_bits(group);
                    EC_GROUP_free(group);
                }
            }
        }
        return;
    }

    if (nid == NID_ED25519) {
        certs->keyLength = 256;
        return;
    }
    if (nid == NID_ED448) {
        certs->keyLength = 456;
        return;
    }
    if (nid != NID_rsaEncryption)
        return;

    // subjectPublicKey BIT STRING { 0 unused bits, SEQUENCE { modulus INTEGER, publicExponent INTEGER } }
    value = arkime_parsers_asn_get_tlv(&bsb, &apc, &atag, &alen);
    if (BSB_IS_ERROR(bsb) || !value || atag != 3 || alen < 2 || value[0] != 0)
        return;
    BSB_INIT(tbsb, value + 1, alen - 1);
    value = arkime_parsers_asn_get_tlv(&tbsb, &apc, &atag, &alen);
    if (BSB_IS_ERROR(tbsb) || !value || !apc)
        return;
    BSB_INIT(tbsb, value, alen);

    value = arkime_parsers_asn_get_tlv(&tbsb, &apc, &atag, &alen);
    if (BSB_IS_ERROR(tbsb) || !value || atag != 2 || alen == 0)
        return;
    while (alen > 0 && value[0] == 0) {
        value++;
        alen--;
    }
    if (alen > 0) {
        uint32_t bits = alen * 8;
        for (uint8_t b = 0x80; b && !(value[0] & b); b >>= 1)
            bits--;
        certs->keyLength = bits;
    }

    value = arkime_parsers_asn_get_tlv(&tbsb, &apc, &atag, &alen);
    // 7 bytes max so the value fits the signed long ES mapping
    if (BSB_IS_ERROR(tbsb) || !value || atag != 2 || alen == 0 || alen > 7)
        return;
    for (uint32_t i = 0; i < alen; i++) {
        certs->exponent = (certs->exponent << 8) | value[i];
    }
}
/******************************************************************************/
LOCAL void certs_add_head(GPtrArray *array, const ArkimeStringHead_t *head)
{
    const ArkimeString_t *string;
    DLL_FOREACH(s_, head, string) {
        g_ptr_array_add(array, string->str);
    }
}
/******************************************************************************/
// The values of string cert field i for one cert, pointers into the cert
LOCAL void certs_str_values(const ArkimeCertsInfo_t *ci, guint i, GPtrArray *array)
{
    switch (i) {
    case 0:
        if (ci->hash[0])
            g_ptr_array_add(array, (char *)ci->hash);
        break;
    case 1:
        if (ci->sha256[0])
            g_ptr_array_add(array, (char *)ci->sha256);
        break;
    case 2:
        certs_add_head(array, &ci->issuer.commonName);
        break;
    case 3:
        certs_add_head(array, &ci->issuer.orgName);
        break;
    case 4:
        certs_add_head(array, &ci->issuer.orgUnit);
        break;
    case 5:
        certs_add_head(array, &ci->subject.commonName);
        break;
    case 6:
        certs_add_head(array, &ci->subject.orgName);
        break;
    case 7:
        certs_add_head(array, &ci->subject.orgUnit);
        break;
    case 8:
        if (ci->publicAlgorithm)
            g_ptr_array_add(array, (char *)ci->publicAlgorithm);
        break;
    case 9:
        if (ci->signatureAlgorithm)
            g_ptr_array_add(array, (char *)ci->signatureAlgorithm);
        break;
    case 10:
        if (ci->curve)
            g_ptr_array_add(array, (char *)ci->curve);
        break;
    case 11:
        certs_add_head(array, &ci->altEmail);
        break;
    case 12:
        certs_add_head(array, &ci->altUri);
        break;
    case 13:
        if (ci->issuerDN && ci->issuerDN[0])
            g_ptr_array_add(array, ci->issuerDN);
        break;
    case 14:
        if (ci->subjectDN && ci->subjectDN[0])
            g_ptr_array_add(array, ci->subjectDN);
        break;
    case CERT_ALT_SLOT:
        certs_add_head(array, &ci->alt);
        break;
    }
}
/******************************************************************************/
// The value of int cert field i for one cert, the same values the session saves
LOCAL gboolean certs_int_value(const ArkimeSession_t *session, const ArkimeCertsInfo_t *ci, guint i, uint32_t *value)
{
    const int64_t valid = (int64_t)ci->notAfter - (int64_t)ci->notBefore;
    const int64_t remaining = MAX((int64_t)ci->notAfter - (int64_t)session->firstPacket.tv_sec, 0);

    switch (i) {
    case 0:
        *value = ci->version;
        return TRUE;
    case 1:
        *value = ci->keyLength;
        return ci->keyLength != 0;
    case 2:
        *value = (uint32_t)ci->exponent;
        return ci->exponent != 0 && ci->exponent <= UINT32_MAX;
    case 3:
        *value = (uint32_t)ci->pathLen;
        return ci->pathLen >= 0;
    case 4:
        *value = (uint32_t)(valid / (60 * 60 * 24));
        return valid >= 0;
    case 5:
        *value = (uint32_t)MIN(valid, UINT32_MAX);
        return valid >= 0;
    case 6:
        *value = (uint32_t)(remaining / (60 * 60 * 24));
        return TRUE;
    case 7:
        *value = (uint32_t)MIN(remaining, UINT32_MAX);
        return TRUE;
    }
    return FALSE;
}
/******************************************************************************/
// Arkime's padded hex and Zeek's without leading zeros, so either form matches
LOCAL void certs_serial_values(ArkimeCertsInfo_t *ci, GPtrArray *array)
{
    if (!ci->serialNumberLen)
        return;
    if (!ci->serialHex) {
        ci->serialHex = g_malloc(ci->serialNumberLen * 2 + 1);
        for (uint32_t i = 0; i < ci->serialNumberLen; i++)
            snprintf(ci->serialHex + i * 2, 3, "%02x", ci->serialNumber[i]);
    }
    g_ptr_array_add(array, ci->serialHex);
    char *trimmed = ci->serialHex;
    while (trimmed[0] == '0' && trimmed[1])
        trimmed++;
    if (trimmed != ci->serialHex)
        g_ptr_array_add(array, trimmed);
}
/******************************************************************************/
// Once a cert is in the session rules can read all of its fields
LOCAL void certs_run_field_set(ArkimeSession_t *session, const CertPeer_t *peer, ArkimeCertsInfo_t *ci)
{
    const ArkimeString_t *string;
    DLL_FOREACH(s_, &ci->alt, string) {
        ARKIME_RULES_RUN_FIELD_SET(session, peer->altField, string->str);
    }

    for (guint i = 0; i < G_N_ELEMENTS(peer->strFields); i++) {
        if (!config.fields[peer->strFields[i]]->ruleEnabled)
            continue;
        GPtrArray *array = g_ptr_array_new();
        certs_str_values(ci, i, array);
        for (guint v = 0; v < array->len; v++)
            arkime_rules_run_field_set(session, peer->strFields[i], g_ptr_array_index(array, v));
        g_ptr_array_free(array, TRUE);
    }

    for (guint i = 0; i < G_N_ELEMENTS(peer->intFields); i++) {
        uint32_t value;
        if (config.fields[peer->intFields[i]]->ruleEnabled && certs_int_value(session, ci, i, &value))
            arkime_rules_run_field_set(session, peer->intFields[i], (gpointer)(long)value);
    }

    if (config.fields[peer->serialField]->ruleEnabled) {
        GPtrArray *array = g_ptr_array_new();
        certs_serial_values(ci, array);
        for (guint v = 0; v < array->len; v++)
            arkime_rules_run_field_set(session, peer->serialField, g_ptr_array_index(array, v));
        g_ptr_array_free(array, TRUE);
    }
}
/******************************************************************************/
#define CERT_MAX_DN 4096
// The whole name as RFC 2253 text, all ASCII, the way OpenSSL writes it. der is the name's SEQUENCE.
LOCAL char *certinfo_dn(const uint8_t *der, int len)
{
    if (len > CERT_MAX_DN * 2)
        return NULL;

    X509_NAME *name = d2i_X509_NAME(NULL, &der, len);
    if (!name)
        return NULL;

    char *str = NULL;
    BIO  *bio = BIO_new(BIO_s_mem());
    if (bio && X509_NAME_print_ex(bio, name, 0, XN_FLAG_RFC2253) >= 0) {
        char *data;
        long  dlen = BIO_get_mem_data(bio, &data);
        // An empty name (RFC 5280 allows a subject with only alt names) is still a name
        str = g_strndup(data, CLAMP(dlen, 0, CERT_MAX_DN));
    }
    BIO_free(bio);
    X509_NAME_free(name);
    return str;
}
/******************************************************************************/
// Process a single raw DER-encoded X.509 certificate
// Returns 0 on success, -1 on failure
// complete is FALSE when the end of the certificate is missing, what there is of it can't be hashed
LOCAL int certinfo_process_single_cert(ArkimeSession_t *session, const CertPeer_t *peer, const uint8_t *data, int clen, gboolean complete)
{
    int            badreason;

    // Real chains are short, don't let a peer grow the session record without bound
    if (session->fields[peer->field] && HASH_COUNT(o_, *(session->fields[peer->field]->ohash)) >= MAX_CERTS) {
        arkime_session_add_tag(session, peer->maxTag);
        return 0;
    }

    ArkimeFieldObject_t *fobject = ARKIME_TYPE_ALLOC0(ArkimeFieldObject_t);

    ArkimeCertsInfo_t *certs = ARKIME_TYPE_ALLOC0(ArkimeCertsInfo_t);
    DLL_INIT(s_, &certs->alt);
    DLL_INIT(s_, &certs->subject.commonName);
    DLL_INIT(s_, &certs->subject.orgName);
    DLL_INIT(s_, &certs->subject.orgUnit);
    DLL_INIT(s_, &certs->issuer.commonName);
    DLL_INIT(s_, &certs->issuer.orgName);
    DLL_INIT(s_, &certs->issuer.orgUnit);
    DLL_INIT(s_, &certs->altEmail);
    DLL_INIT(s_, &certs->altUri);
    DLL_INIT(s_, &certs->altIp);
    certs->pathLen = -1;
    certs->version = 1;

    fobject->object = certs;

    uint32_t       atag, alen, apc;
    uint8_t *value;

    BSB            bsb;
    BSB_INIT(bsb, data, clen);

    if (complete) {
        uint8_t digest[SHA_DIGEST_LENGTH];
        SHA1(data, clen, digest);
        for (int i = 0; i < SHA_DIGEST_LENGTH; i++) {
            certs->hash[i * 3] = arkime_char_to_hexstr[digest[i]][0];
            certs->hash[i * 3 + 1] = arkime_char_to_hexstr[digest[i]][1];
            certs->hash[i * 3 + 2] = ':';
        }
        certs->hash[59] = 0;
        uint8_t digest256[SHA256_DIGEST_LENGTH];
        SHA256(data, clen, digest256);
        for (int i = 0; i < SHA256_DIGEST_LENGTH; i++) {
            certs->sha256[i * 2] = arkime_char_to_hexstr[digest256[i]][0];
            certs->sha256[i * 2 + 1] = arkime_char_to_hexstr[digest256[i]][1];
        }
        certs->sha256[64] = 0;
    }

    /* Certificate */
    if (!(value = arkime_parsers_asn_get_tlv(&bsb, &apc, &atag, &alen))) {
        badreason = 1;
        goto bad_cert;
    }
    BSB_INIT(bsb, value, alen);

    /* signedCertificate */
    if (!(value = arkime_parsers_asn_get_tlv(&bsb, &apc, &atag, &alen))) {
        badreason = 2;
        goto bad_cert;
    }
    BSB_INIT(bsb, value, alen);

    /* serialNumber or version*/
    if (!(value = arkime_parsers_asn_get_tlv(&bsb, &apc, &atag, &alen))) {
        badreason = 3;
        goto bad_cert;
    }

    if (apc) {
        // [0] EXPLICIT Version INTEGER, v1(0) v2(1) v3(2)
        BSB vbsb;
        BSB_INIT(vbsb, value, alen);
        const uint8_t *vvalue = arkime_parsers_asn_get_tlv(&vbsb, &apc, &atag, &alen);
        if (vvalue && atag == 2 && alen == 1)
            certs->version = vvalue[0] + 1;

        if (!(value = arkime_parsers_asn_get_tlv(&bsb, &apc, &atag, &alen))) {
            badreason = 4;
            goto bad_cert;
        }
    }
    // RFC 5280 says serialNumber is max 20 octets, but some CAs violate that; cap defensively
    certs->serialNumberLen = MIN(alen, 256);
    certs->serialNumber = ARKIME_SIZE_ALLOC("serialNumber", certs->serialNumberLen);
    memcpy(certs->serialNumber, value, certs->serialNumberLen);

    /* signature */
    if (!(value = arkime_parsers_asn_get_tlv(&bsb, &apc, &atag, &alen))) {
        badreason = 5;
        goto bad_cert;
    }
    {
        BSB sbsb;
        BSB_INIT(sbsb, value, alen);
        const uint8_t *svalue = arkime_parsers_asn_get_tlv(&sbsb, &apc, &atag, &alen);
        if (svalue && atag == 6 && alen < 64) {
            char oid[200];
            oid[0] = 0;
            arkime_parsers_asn_decode_oid(oid, sizeof(oid), svalue, alen);
            int nid = OBJ_txt2nid(oid);
            certs->signatureAlgorithm = nid ? OBJ_nid2ln(nid) : "unknown";
        }
    }

    /* issuer */
    const uint8_t *der = BSB_WORK_PTR(bsb);
    if (!(value = arkime_parsers_asn_get_tlv(&bsb, &apc, &atag, &alen))) {
        badreason = 6;
        goto bad_cert;
    }
    BSB tbsb;
    BSB_INIT(tbsb, value, alen);
    certinfo_process_depth(session, &certs->issuer, &tbsb, 0);
    certs->issuerDN = certinfo_dn(der, BSB_WORK_PTR(bsb) - der);

    /* validity */
    if (!(value = arkime_parsers_asn_get_tlv(&bsb, &apc, &atag, &alen))) {
        badreason = 7;
        goto bad_cert;
    }

    BSB_INIT(tbsb, value, alen);
    if (!(value = arkime_parsers_asn_get_tlv(&tbsb, &apc, &atag, &alen))) {
        badreason = 7;
        goto bad_cert;
    }
    certs->notBefore = arkime_parsers_asn_parse_time(session, atag, value, alen);

    if (!(value = arkime_parsers_asn_get_tlv(&tbsb, &apc, &atag, &alen))) {
        badreason = 7;
        goto bad_cert;
    }
    certs->notAfter = arkime_parsers_asn_parse_time(session, atag, value, alen);

    /* subject */
    der = BSB_WORK_PTR(bsb);
    if (!(value = arkime_parsers_asn_get_tlv(&bsb, &apc, &atag, &alen))) {
        badreason = 8;
        goto bad_cert;
    }
    BSB_INIT(tbsb, value, alen);
    certinfo_process_depth(session, &certs->subject, &tbsb, 0);
    certs->subjectDN = certinfo_dn(der, BSB_WORK_PTR(bsb) - der);

    /* subjectPublicKeyInfo */
    if (!(value = arkime_parsers_asn_get_tlv(&bsb, &apc, &atag, &alen))) {
        badreason = 9;
        goto bad_cert;
    }
    certinfo_process_publickey(certs, value, alen);

    /* extensions */
    if (BSB_REMAINING(bsb)) {
        if (!(value = arkime_parsers_asn_get_tlv(&bsb, &apc, &atag, &alen))) {
            badreason = 10;
            goto bad_cert;
        }
        BSB_INIT(tbsb, value, alen);
        char lastOid[100];
        lastOid[0] = 0;
        certinfo_alt_names(session, certs, &tbsb, lastOid, 0, 0);
    }

    int selfSigned = 0;
    // no previous certs AND not a CA AND either no orgName or the same orgName AND the same 1 commonName
    if (!session->fields[peer->field] &&
        !certs->isCA &&
        ((certs->subject.orgName.s_count == 1 && certs->issuer.orgName.s_count == 1 && strcmp(certs->subject.orgName.s_next->str, certs->issuer.orgName.s_next->str) == 0) ||
         (certs->subject.orgName.s_count == 0 && certs->issuer.orgName.s_count == 0)) &&
        certs->subject.commonName.s_count == 1 &&
        certs->issuer.commonName.s_count == 1 &&
        strcmp(certs->subject.commonName.s_next->str, certs->issuer.commonName.s_next->str) == 0) {

        arkime_session_add_tag(session, peer->selfSignedTag);
        selfSigned = 1;
    }

    if (certs->isCA) {
        arkime_session_add_tag(session, peer->caTag);
    }

    ARKIME_EVENT_FIRE(peer->event, session,
                      ARKIME_EVENT_CSTR(certs->subject.commonName.s_count ? certs->subject.commonName.s_next->str : NULL),
                      ARKIME_EVENT_CSTR(certs->issuer.commonName.s_count ? certs->issuer.commonName.s_next->str : NULL),
                      ARKIME_EVENT_INT(certs->notBefore * 1000),
                      ARKIME_EVENT_INT(certs->notAfter * 1000),
                      ARKIME_EVENT_INT(selfSigned),
                      ARKIME_EVENT_INT(certs->isCA ? 1 : 0),
                      ARKIME_EVENT_CSTR(complete ? (char *)certs->hash : NULL),
                      ARKIME_EVENT_BYTES(data, clen));


    // certinfo_save writes up to ~450 fixed bytes per cert plus escaped strings
    const int dnLen = (certs->issuerDN ? strlen(certs->issuerDN) : 0) + (certs->subjectDN ? strlen(certs->subjectDN) : 0);
    if (!arkime_field_object_add(peer->field, session, fobject, clen * 3 + dnLen * 2 + 650)) {
        certinfo_free(fobject);
        certs = 0;
    }

    if (certs)
        certs_run_field_set(session, peer, certs);

    if (certs)
        arkime_parsers_call_named_func(tls_process_certificate_wInfo_func, session, data, clen, certs);

    return 0;

bad_cert:
    if (config.debug)
        LOG("bad cert %d - %d", badreason, clen);
    certinfo_free(fobject);
    return -1;
}
/******************************************************************************/
LOCAL void certinfo_process_chain(ArkimeSession_t *session, const CertPeer_t *peer, const uint8_t *data, int len)
{
    BSB cbsb;

    BSB_INIT(cbsb, data, len);

    BSB_IMPORT_skip(cbsb, 3); // Length again

    while (BSB_REMAINING(cbsb) > 3) {
        const uint8_t *cdata = BSB_WORK_PTR(cbsb);
        const int certLen = cdata[0] << 16 | cdata[1] << 8 | cdata[2];
        const int clen = MIN(BSB_REMAINING(cbsb) - 3, certLen);

        if (certinfo_process_single_cert(session, peer, cdata + 3, clen, clen == certLen) < 0)
            break;

        BSB_IMPORT_skip(cbsb, clen + 3);
    }
}
/******************************************************************************/
LOCAL uint32_t certinfo_process_server_certificate(ArkimeSession_t *session, const uint8_t *data, int len, void UNUSED(*uw))
{
    certinfo_process_chain(session, &certPeers[CERT_SERVER], data, len);
    return 0;
}
/******************************************************************************/
LOCAL uint32_t certinfo_process_client_certificate(ArkimeSession_t *session, const uint8_t *data, int len, void UNUSED(*uw))
{
    certinfo_process_chain(session, &certPeers[CERT_CLIENT], data, len);
    return 0;
}
/******************************************************************************/
// Process a single DER-encoded certificate (for ISAKMP, etc.)
LOCAL uint32_t tls_process_single_certificate(ArkimeSession_t *session, const uint8_t *data, int len, void UNUSED(*uw))
{
    if (len < 10)
        return 0;

    certinfo_process_single_cert(session, &certPeers[CERT_SERVER], data, len, TRUE);
    return 0;
}
/******************************************************************************/
LOCAL void certs_get_free(void *ptr)
{
    g_ptr_array_free((GPtrArray *)ptr, TRUE);
}
/******************************************************************************/
void arkime_field_certsinfo_update_extra(void *cert, char *key, char *value)
{
    ArkimeCertsInfo_t *certs = cert;

    if (!certs->extra) {
        certs->extra = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    }

    g_hash_table_replace(certs->extra, key, value);
}
/******************************************************************************/
LOCAL GPtrArray *certs_get_extra(const ArkimeSession_t *session, int certsField, const char *key)
{
    if (!session->fields[certsField])
        return NULL;

    const ArkimeFieldObjectHashStd_t *ohash = session->fields[certsField]->ohash;
    ArkimeFieldObject_t *object;

    GPtrArray *array = NULL;
    HASH_FORALL2(o_, *ohash, object) {
        GHashTable *extra = ((ArkimeCertsInfo_t *)object->object)->extra;
        if (!extra)
            continue;
        char *value = g_hash_table_lookup(extra, key);
        if (value) {
            if (!array) {
                array = g_ptr_array_new();
                arkime_free_later(array, (GDestroyNotify) certs_get_free);
            }
            g_ptr_array_add(array, value);
        }
    }

    return array;
}
/******************************************************************************/
GPtrArray *arkime_field_certsinfo_get_extra(const ArkimeSession_t *session, const char *key)
{
    return certs_get_extra(session, certPeers[CERT_SERVER].field, key);
}
/******************************************************************************/
GPtrArray *arkime_field_certsinfo_get_extra_client(const ArkimeSession_t *session, const char *key)
{
    return certs_get_extra(session, certPeers[CERT_CLIENT].field, key);
}
/******************************************************************************/
LOCAL GPtrArray *certs_cache_ptr(const ArkimeSession_t *session, int peer, int slot)
{
    GPtrArray **array = (GPtrArray **)&certCache[session->thread][peer][slot];
    if (*array)
        g_ptr_array_set_size(*array, 0);
    else
        *array = g_ptr_array_new();
    return *array;
}
/******************************************************************************/
LOCAL void *certs_getcb_str(const ArkimeSession_t *session, int pos)
{
    const int peer = certPeer[pos];
    const int certsField = certPeers[peer].field;
    if (!session->fields[certsField])
        return NULL;

    const int slot = certSlot[pos];
    GPtrArray *array = certs_cache_ptr(session, peer, slot);
    const ArkimeFieldObjectHashStd_t *ohash = session->fields[certsField]->ohash;
    ArkimeFieldObject_t *object;
    HASH_FORALL2(o_, *ohash, object) {
        if (slot == CERT_SERIAL_SLOT)
            certs_serial_values(object->object, array);
        else
            certs_str_values(object->object, slot, array);
    }

    return array->len ? array : NULL;
}
/******************************************************************************/
LOCAL void *certs_getcb_int(const ArkimeSession_t *session, int pos)
{
    const int peer = certPeer[pos];
    const int certsField = certPeers[peer].field;
    if (!session->fields[certsField])
        return NULL;

    const int slot = certSlot[pos];
    GArray **array = (GArray **)&certCache[session->thread][peer][slot];
    if (*array)
        g_array_set_size(*array, 0);
    else
        *array = g_array_new(FALSE, FALSE, sizeof(uint32_t));

    const ArkimeFieldObjectHashStd_t *ohash = session->fields[certsField]->ohash;
    const ArkimeFieldObject_t *object;
    HASH_FORALL2(o_, *ohash, object) {
        uint32_t value;
        if (certs_int_value(session, object->object, slot - CERT_INT_SLOT, &value))
            g_array_append_val(*array, value);
    }

    return (*array)->len ? *array : NULL;
}
/******************************************************************************/
typedef struct {
    const char *kind;
    const char *exp;
    const char *friendly;
    const char *db;
    int         flags;
    const char *help;
    const char *clientHelp;
} CertFieldDef_t;

LOCAL const CertFieldDef_t certFieldDefs[] = {
    {"lotermfield", "alt", "Alt Name", "alt", ARKIME_FIELD_FLAG_CNT, "Certificate alternative names", "Client certificate alternative names"},
    {"lotermfield", "alt.email", "Alt Email", "altEmail", 0, "Certificate rfc822Name alternative names", "Client certificate rfc822Name alternative names"},
    {"termfield", "alt.uri", "Alt URI", "altUri", 0, "Certificate URI alternative names", "Client certificate URI alternative names"},
    {"ip", "alt.ip", "Alt IP", "altIp", 0, "Certificate IP alternative names", "Client certificate IP alternative names"},
    {"lotermfield", "sha256", "SHA256", "sha256", 0, "SHA256 fingerprint of the certificate", "SHA256 fingerprint of the client certificate"},
    {"termfield", "signatureAlgorithm", "Signature Algorithm", "signatureAlgorithm", 0, "Certificate signature algorithm", "Client certificate signature algorithm"},
    {"integer", "version", "Version", "version", 0, "X.509 version", "Client certificate X.509 version"},
    {"integer", "keyLength", "Key Length", "keyLength", 0, "Public key length in bits", "Client certificate public key length in bits"},
    {"integer", "exponent", "Exponent", "exponent", 0, "RSA public exponent", "Client certificate RSA public exponent"},
    {"integer", "pathLen", "Path Length", "pathLen", 0, "Basic constraints path length", "Client certificate basic constraints path length"},
    {"lotermfield", "serial", "Serial Number", "serial", 0, "Serial Number", "Client certificate serial number"},
    {"lotermfield", "issuer.cn", "Issuer CN", "issuerCN", 0, "Issuer's common name", "Client certificate issuer's common name"},
    {"lotermfield", "subject.cn", "Subject CN", "subjectCN", 0, "Subject's common name", "Client certificate subject's common name"},
    {"termfield", "issuer.on", "Issuer ON", "issuerON", 0, "Issuer's organization name", "Client certificate issuer's organization name"},
    {"termfield", "subject.on", "Subject ON", "subjectON", 0, "Subject's organization name", "Client certificate subject's organization name"},
    {"termfield", "issuer.ou", "Issuer Org Unit", "issuerOU", 0, "Issuer's organizational unit", "Client certificate issuer's organizational unit"},
    {"termfield", "subject.ou", "Subject Org Unit", "subjectOU", 0, "Subject's organizational unit", "Client certificate subject's organizational unit"},
    {"termfield", "issuer.dn", "Issuer DN", "issuerDN", 0, "Issuer's full distinguished name (RFC 2253)", "Client certificate issuer's full distinguished name (RFC 2253)"},
    {"termfield", "subject.dn", "Subject DN", "subjectDN", 0, "Subject's full distinguished name (RFC 2253)", "Client certificate subject's full distinguished name (RFC 2253)"},
    {"lotermfield", "hash", "Hash", "hash", 0, "SHA1 hash of entire certificate", "SHA1 hash of entire client certificate"},
    {"date", "notbefore", "Not Before", "notBefore", 0, "Certificate is not valid before this date", "Client certificate is not valid before this date"},
    {"date", "notafter", "Not After", "notAfter", 0, "Certificate is not valid after this date", "Client certificate is not valid after this date"},
    {"integer", "validfor", "Days Valid For", "validDays", 0, "Certificate is valid for this many days total", "Client certificate is valid for this many days total"},
    {"integer", "remainingDays", "Days remaining", "remainingDays", 0, "Certificate is still valid for this many days", "Client certificate is still valid for this many days"},
    {"integer", "validforSeconds", "Seconds Valid For", "validSeconds", 0, "Certificate is valid for this many seconds total", "Client certificate is valid for this many seconds total"},
    {"integer", "remainingSeconds", "Seconds remaining", "remainingSeconds", 0, "Certificate is still valid for this many seconds", "Client certificate is still valid for this many seconds"},
    {"termfield", "curve", "Curve", "curve", 0, "Curve Algorithm", "Client certificate curve algorithm"},
    {"termfield", "publicAlgorithm", "Public Algorithm", "publicAlgorithm", 0, "Public Key Algorithm", "Client certificate public key algorithm"},
};
/******************************************************************************/
LOCAL int certs_add_rule_field(int peer, const char *name, int slot, ArkimeFieldType type, ArkimeFieldGetFunc getCb)
{
    char exp[100];
    snprintf(exp, sizeof(exp), "%s.%s", certPeers[peer].exp, name);
    const int pos = arkime_field_by_exp_add_internal(exp, type, getCb, NULL);
    certSlot[pos] = slot;
    certPeer[pos] = peer;
    arkime_field_internal_sets_rules(pos);
    return pos;
}
/******************************************************************************/
LOCAL void certs_define_fields(int which)
{
    CertPeer_t *peer = &certPeers[which];
    const char *prefix = which == CERT_CLIENT ? "Client " : "";

    for (guint i = 0; i < G_N_ELEMENTS(certFieldDefs); i++) {
        const CertFieldDef_t *def = &certFieldDefs[i];
        char exp[100], friendly[100], db[100];
        snprintf(exp, sizeof(exp), "%s.%s", peer->exp, def->exp);
        snprintf(friendly, sizeof(friendly), "%s%s", prefix, def->friendly);
        snprintf(db, sizeof(db), "%s.%s", peer->db, def->db);
        arkime_field_define(peer->exp, def->kind, exp, friendly, db, which == CERT_CLIENT ? def->clientHelp : def->help,
                            0, def->flags | ARKIME_FIELD_FLAG_FAKE, (char *)NULL);
    }

    peer->altField = certs_add_rule_field(which, "alt", CERT_ALT_SLOT, ARKIME_FIELD_TYPE_STR_ARRAY, certs_getcb_str);
    peer->serialField = certs_add_rule_field(which, "serial", CERT_SERIAL_SLOT, ARKIME_FIELD_TYPE_STR_ARRAY, certs_getcb_str);
    for (guint i = 0; i < G_N_ELEMENTS(certStrExps); i++)
        peer->strFields[i] = certs_add_rule_field(which, certStrExps[i], i, ARKIME_FIELD_TYPE_STR_ARRAY, certs_getcb_str);
    for (guint i = 0; i < G_N_ELEMENTS(certIntExps); i++)
        peer->intFields[i] = certs_add_rule_field(which, certIntExps[i], CERT_INT_SLOT + i, ARKIME_FIELD_TYPE_INT_ARRAY, certs_getcb_int);
}
/******************************************************************************/
void arkime_parser_init()
{
    CertPeer_t *server = &certPeers[CERT_SERVER];
    CertPeer_t *client = &certPeers[CERT_CLIENT];

    server->event = arkime_event_define("tls.certificate", "subject_cn:s,issuer_cn:s,notbefore:i,notafter:i,self_signed:i,ca:i,hash:s,der:b");
    client->event = arkime_event_define("tls.client_certificate", "subject_cn:s,issuer_cn:s,notbefore:i,notafter:i,self_signed:i,ca:i,hash:s,der:b");

    server->field = arkime_field_object_register("cert", "Certificates info", certinfo_save, certinfo_free, certinfo_hash, certinfo_cmp);
    client->field = arkime_field_object_register("clientCert", "Client certificates info", certinfo_save, certinfo_free, certinfo_hash, certinfo_cmp);

    arkime_field_define("cert", "integer",
                        "cert.cnt", "Cert Cnt", "certCnt",
                        "Count of certificates",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("clientcert", "integer",
                        "clientcert.cnt", "Client Cert Cnt", "clientCertCnt",
                        "Count of client certificates",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    certs_define_fields(CERT_SERVER);
    certs_define_fields(CERT_CLIENT);

    arkime_parsers_add_named_func("tls_process_server_certificate", certinfo_process_server_certificate);
    arkime_parsers_add_named_func("tls_process_client_certificate", certinfo_process_client_certificate);
    arkime_parsers_add_named_func("tls_process_single_certificate", tls_process_single_certificate);
    tls_process_certificate_wInfo_func = arkime_parsers_get_named_func("tls_process_certificate_wInfo");
}
