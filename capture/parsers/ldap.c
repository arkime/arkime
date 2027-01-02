/* Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"

extern ArkimeConfig_t        config;

LOCAL  int bindNameField;
LOCAL  int opField;
LOCAL  int resultField;
LOCAL  int filterField;
LOCAL  int objectField;

#define LDAP_MAX_FILTER_LEN   4096
#define LDAP_MAX_FILTER_DEPTH 20

LOCAL const char *ldapOps[26] = {
    [0] = "bind", [1] = "bind_response", [2] = "unbind", [3] = "search", [4] = "search_entry", [5] = "search_result",
    [6] = "modify", [7] = "modify_response", [8] = "add", [9] = "add_response", [10] = "delete", [11] = "delete_response",
    [12] = "modifydn", [13] = "modifydn_response", [14] = "compare", [15] = "compare_response", [16] = "abandon",
    [19] = "search_reference", [23] = "extended", [24] = "extended_response", [25] = "intermediate_response"
};

// The protocolOps only a server sends
#define LDAP_RESPONSE_OPS ((1U << 1) | (1U << 4) | (1U << 5) | (1U << 7) | (1U << 9) | (1U << 11) | (1U << 13) | (1U << 15) | (1U << 19) | (1U << 24) | (1U << 25))
#define LDAP_IS_RESPONSE(op) ((op) < 32 && (LDAP_RESPONSE_OPS & (1U << (op))))

LOCAL const char *ldapResults[] = {
    [0] = "success", [1] = "operationsError", [2] = "protocolError", [3] = "timeLimitExceeded", [4] = "sizeLimitExceeded",
    [5] = "compareFalse", [6] = "compareTrue", [7] = "authMethodNotSupported", [8] = "strongerAuthRequired",
    [9] = "partialResults", [10] = "referral", [11] = "adminLimitExceeded", [12] = "unavailableCriticalExtension",
    [13] = "confidentialityRequired", [14] = "saslBindInProgress", [16] = "noSuchAttribute", [17] = "undefinedAttributeType",
    [18] = "inappropriateMatching", [19] = "constraintViolation", [20] = "attributeOrValueExists", [21] = "invalidAttributeSyntax",
    [32] = "noSuchObject", [33] = "aliasProblem", [34] = "invalidDNSyntax", [36] = "aliasDereferencingProblem",
    [48] = "inappropriateAuthentication", [49] = "invalidCredentials", [50] = "insufficientAccessRights", [51] = "busy",
    [52] = "unavailable", [53] = "unwillingToPerform", [54] = "loopDetect", [60] = "sortControlMissing", [61] = "offsetRangeError",
    [64] = "namingViolation", [65] = "objectClassViolation", [66] = "notAllowedOnNonLeaf", [67] = "notAllowedOnRDN",
    [68] = "entryAlreadyExists", [69] = "objectClassModsProhibited", [71] = "affectsMultipleDSAs", [76] = "virtualListViewError",
    [80] = "other"
};
LOCAL  int authTypeField;

// NTLM logins waiting for their response
#define LDAP_MAX_LOGINS 8

typedef struct {
    ArkimeParserBuf_t *pb;
    uint8_t            done[2];      // this direction stopped being LDAP
    uint8_t            startTls;     // 1 StartTLS asked, 2 accepted, 0 neither or refused
    uint32_t           startTlsId;   // the messageID of the StartTLS request
    uint32_t           ntlmId[LDAP_MAX_LOGINS]; // the messageID of the binds with an NTLM answer
    uint8_t            ntlmWhich;    // the side that sent it
    uint8_t            ntlmNext;
    uint8_t            ntlmAuth;     // bit n is set when ntlmId[n] is, its response says if the login worked
} LDAPInfo_t;

/******************************************************************************/
// The length of the LDAPMessage SEQUENCE at data, header included. Returns 1
// and sets total and hdrLen, 0 when more bytes are needed to tell, or -1 when
// it isn't the start of one.
LOCAL int ldap_msg_len(const uint8_t *data, int len, uint32_t *total, uint32_t *hdrLen)
{
    if (data[0] != 0x30)
        return -1;
    if (len < 2)
        return 0;

    if (data[1] < 0x80) {
        *hdrLen = 2;
        *total = 2 + data[1];
        return 1;
    }

    // Long form, LDAP never uses the indefinite form (0x80)
    const int n = data[1] & 0x7f;
    if (n == 0 || n > 4)
        return -1;
    if (len < 2 + n)
        return 0;

    uint32_t vlen = 0;
    for (int i = 0; i < n; i++)
        vlen = (vlen << 8) | data[2 + i];
    if (vlen > 0x7fffffff - 6)
        return -1;

    *hdrLen = 2 + n;
    *total = 2 + n + vlen;
    return 1;
}
/******************************************************************************/
// Text inside a filter, escaped like RFC 4515 says. Values can be binary, a SID or GUID.
LOCAL void ldap_filter_text(GString *out, const uint8_t *value, uint32_t len)
{
    const gboolean utf8 = g_utf8_validate((const char *)value, len, NULL);

    for (uint32_t i = 0; i < len && out->len < LDAP_MAX_FILTER_LEN; i++) {
        const uint8_t c = value[i];
        if (c < 0x20 || c == 0x7f || c == '(' || c == ')' || c == '*' || c == '\\' || (c >= 0x80 && !utf8))
            g_string_append_printf(out, "\\%02x", c);
        else
            g_string_append_c(out, c);
    }
}
/******************************************************************************/
// Write a search Filter as text, like (&(objectClass=user)(cn=a*)). Returns FALSE
// when it isn't one.
LOCAL gboolean ldap_filter(GString *out, BSB *bsb, int depth)
{
    uint32_t pc, op, tag, len;
    const uint8_t *value = arkime_parsers_asn_get_tlv(bsb, &pc, &op, &len);
    if (!value)
        return FALSE;

    if (depth > LDAP_MAX_FILTER_DEPTH) {
        g_string_append(out, "(...)");
        return TRUE;
    }

    if (out->len >= LDAP_MAX_FILTER_LEN)
        return TRUE;

    BSB fbsb;
    BSB_INIT(fbsb, value, len);

    g_string_append_c(out, '(');
    switch (op) {
    case 0: // and
    case 1: // or
    case 2: // not
        g_string_append_c(out, "&|!"[op]);
        while (BSB_REMAINING(fbsb) >= 2) {
            if (!ldap_filter(out, &fbsb, depth + 1))
                return FALSE;
        }
        break;
    case 3: // equalityMatch
    case 5: // greaterOrEqual
    case 6: // lessOrEqual
    case 8: // approxMatch
        value = arkime_parsers_asn_get_tlv(&fbsb, &pc, &tag, &len);
        if (!value)
            return FALSE;
        ldap_filter_text(out, value, len);
        g_string_append(out, op == 3 ? "=" : op == 5 ? ">=" : op == 6 ? "<=" : "~=");
        value = arkime_parsers_asn_get_tlv(&fbsb, &pc, &tag, &len);
        if (!value)
            return FALSE;
        ldap_filter_text(out, value, len);
        break;
    case 4: { // substrings, the parts are initial [0], any [1] and final [2]
        value = arkime_parsers_asn_get_tlv(&fbsb, &pc, &tag, &len);
        if (!value)
            return FALSE;
        ldap_filter_text(out, value, len);
        g_string_append_c(out, '=');
        value = arkime_parsers_asn_get_tlv(&fbsb, &pc, &tag, &len);
        if (!value)
            return FALSE;
        BSB_INIT(fbsb, value, len);
        tag = 1;
        while (BSB_REMAINING(fbsb) >= 2 && (value = arkime_parsers_asn_get_tlv(&fbsb, &pc, &tag, &len))) {
            if (tag != 0)
                g_string_append_c(out, '*');
            ldap_filter_text(out, value, len);
        }
        if (tag != 2)
            g_string_append_c(out, '*');
        break;
    }
    case 7: // present
        ldap_filter_text(out, value, len);
        g_string_append(out, "=*");
        break;
    case 9: { // extensibleMatch, matchingRule [1], type [2], matchValue [3] and dnAttributes [4]
        const uint8_t *parts[5] = {0};
        uint32_t       lens[5] = {0};
        while (BSB_REMAINING(fbsb) >= 2 && (value = arkime_parsers_asn_get_tlv(&fbsb, &pc, &tag, &len))) {
            if (tag < 5) {
                parts[tag] = value;
                lens[tag] = len;
            }
        }
        if (parts[2])
            ldap_filter_text(out, parts[2], lens[2]);
        if (parts[4] && lens[4] == 1 && parts[4][0])
            g_string_append(out, ":dn");
        if (parts[1]) {
            g_string_append_c(out, ':');
            ldap_filter_text(out, parts[1], lens[1]);
        }
        g_string_append(out, ":=");
        if (parts[3])
            ldap_filter_text(out, parts[3], lens[3]);
        break;
    }
    default:
        return FALSE;
    }
    g_string_append_c(out, ')');
    return TRUE;
}
/******************************************************************************/
LOCAL void ldap_search(ArkimeSession_t *session, BSB *bsb)
{
    uint32_t pc, tag, len;

    // scope, derefAliases, sizeLimit, timeLimit, typesOnly
    for (int i = 0; i < 5; i++) {
        if (!arkime_parsers_asn_get_tlv(bsb, &pc, &tag, &len))
            return;
    }

    GString *filter = g_string_sized_new(200);
    if (ldap_filter(filter, bsb, 0)) {
        if (filter->len > LDAP_MAX_FILTER_LEN) {
            const char *end;
            g_string_truncate(filter, LDAP_MAX_FILTER_LEN);
            g_utf8_validate(filter->str, filter->len, &end);
            g_string_truncate(filter, end - filter->str);
        }
        arkime_field_string_add(filterField, session, filter->str, filter->len, TRUE);
    }
    g_string_free(filter, TRUE);
}
/******************************************************************************/
// The entry a request is about
LOCAL void ldap_object(ArkimeSession_t *session, const uint8_t *value, uint32_t len)
{
    if (len == 0)
        arkime_field_string_add(objectField, session, "<ROOT>", 6, TRUE);
    else
        arkime_field_string_add(objectField, session, (const char *)value, len, TRUE);
}
/******************************************************************************/
LOCAL void ldap_ntlm(ArkimeSession_t *session, LDAPInfo_t *info, int which, uint32_t msgId, const uint8_t *data, uint32_t len)
{
    uint32_t ntlmLen = 0;
    const uint8_t *ntlm = arkime_parsers_spnego_ntlmssp(data, len, &ntlmLen);
    if (ntlm && arkime_parsers_ntlm_decode(session, ntlm, ntlmLen) == 3) {
        info->ntlmAuth |= 1 << info->ntlmNext;
        info->ntlmId[info->ntlmNext] = msgId;
        info->ntlmWhich = which;
        info->ntlmNext = (info->ntlmNext + 1) % LDAP_MAX_LOGINS;
    }
}
/******************************************************************************/
// Decode one LDAPMessage, msg is the inside of its SEQUENCE. Returns FALSE when
// it isn't one, so the direction isn't LDAP.
LOCAL gboolean ldap_message(ArkimeSession_t *session, LDAPInfo_t *info, int which, const uint8_t *msg, int msgLen)
{
    BSB ibsb;
    uint32_t ipc, itag, ilen;
    uint32_t protocolOp;

    BSB_INIT(ibsb, msg, msgLen);

    // messageID
    const uint8_t *idvalue = arkime_parsers_asn_get_tlv(&ibsb, &ipc, &itag, &ilen);
    if (!idvalue || ipc != 0 || itag != 2 || ilen == 0 || ilen > 4)
        return FALSE;
    uint32_t msgId = 0;
    for (uint32_t i = 0; i < ilen; i++)
        msgId = (msgId << 8) | idvalue[i];

    // protocolOp, an APPLICATION class tag. UnbindRequest, DelRequest and
    // AbandonRequest are a NULL, a DN and a messageID, not a SEQUENCE, so they
    // are the ones that aren't constructed
    if (BSB_REMAINING(ibsb) < 2 || (BSB_WORK_PTR(ibsb)[0] & 0xc0) != 0x40)
        return FALSE;
    uint8_t *ivalue = arkime_parsers_asn_get_tlv(&ibsb, &ipc, &protocolOp, &ilen);
    if (!ivalue || protocolOp > 25)
        return FALSE;
    const gboolean primitive = protocolOp == 2 || protocolOp == 10 || protocolOp == 16;
    if (ipc != (primitive ? 0 : 1))
        return FALSE;
    if (ldapOps[protocolOp])
        arkime_field_string_add(opField, session, ldapOps[protocolOp], -1, TRUE);
    if (LDAP_IS_RESPONSE(protocolOp))
        arkime_session_confirm_protocol(session, "ldap");

    if (protocolOp == 0) {
        BSB_INIT(ibsb, ivalue, ilen);
        ivalue = arkime_parsers_asn_get_tlv(&ibsb, &ipc, &itag, &ilen); // version
        if (!ivalue)
            return TRUE;

        ivalue = arkime_parsers_asn_get_tlv(&ibsb, &ipc, &itag, &ilen); // name
        if (!ivalue)
            return TRUE;
        if (ilen == 0) {
            arkime_field_string_add(bindNameField, session, "<ROOT>", 6, TRUE);
        } else {
            arkime_field_string_add(bindNameField, session, (const char *)ivalue, ilen, TRUE);
        }
        ivalue = arkime_parsers_asn_get_tlv(&ibsb, &ipc, &itag, &ilen); // auth
        if (!ivalue)
            return TRUE;

        char str[100];
        switch (itag) {
        case 0:
            if (ilen == 0)
                arkime_field_string_add(authTypeField, session, "none", 4, TRUE);
            else
                arkime_field_string_add(authTypeField, session, "simple", 6, TRUE);
            break;
        case 3: {
            arkime_field_string_add(authTypeField, session, "sasl", 4, TRUE);
            /* SaslCredentials ::= SEQUENCE { mechanism LDAPString,
             *                                credentials OCTET STRING OPTIONAL }
             * Tag 3 is context-specific IMPLICIT, so the value is the inner
             * sequence contents directly. */
            BSB sbsb;
            BSB_INIT(sbsb, ivalue, ilen);
            uint32_t spc, stag, slen;
            const uint8_t *svalue = arkime_parsers_asn_get_tlv(&sbsb, &spc, &stag, &slen);
            if (svalue && stag == 4) {
                svalue = arkime_parsers_asn_get_tlv(&sbsb, &spc, &stag, &slen);
                // NTLMSSP on its own, mechanism NTLM, or inside of SPNEGO
                if (svalue && stag == 4)
                    ldap_ntlm(session, info, which, msgId, svalue, slen);
            }
            break;
        }
        case 10:
            arkime_field_string_add(authTypeField, session, "ntlmsspNegotiate", 16, TRUE); // from wireshark
            ldap_ntlm(session, info, which, msgId, ivalue, ilen);
            break;
        case 11:
            arkime_field_string_add(authTypeField, session, "ntlmsspAuth", 11, TRUE); // from wireshark
            ldap_ntlm(session, info, which, msgId, ivalue, ilen);
            break;
        default:
            snprintf(str, sizeof(str), "%d", (int)itag);
            arkime_field_string_add(authTypeField, session, str, -1, TRUE);

        }
    } else if (protocolOp == 1) {
        /* BindResponse: look for NTLMSSP Type 2 challenge in either the
         * matchedDN field (AD hack) or the [7] serverSaslCreds field. */
        BSB rbsb;
        BSB_INIT(rbsb, ivalue, ilen);
        uint32_t rpc, rtag, rlen;
        // resultCode (ENUMERATED)
        const uint8_t *rcvalue = arkime_parsers_asn_get_tlv(&rbsb, &rpc, &rtag, &rlen);
        if (rcvalue && rtag == 10 && rlen == 1 && rcvalue[0] < ARRAY_LEN(ldapResults) && ldapResults[rcvalue[0]])
            arkime_field_string_add(resultField, session, ldapResults[rcvalue[0]], -1, TRUE);
        for (int i = 0; i < LDAP_MAX_LOGINS && info->ntlmWhich != which; i++) {
            if (!(info->ntlmAuth & (1 << i)) || info->ntlmId[i] != msgId)
                continue;
            if (rcvalue && rtag == 10 && rlen == 1 && rcvalue[0] != 14)
                arkime_parsers_ntlm_result(session, rcvalue[0] == 0);
            info->ntlmAuth &= ~(1 << i);
            break;
        }
        // matchedDN (OCTET STRING)
        const uint8_t *rvalue = arkime_parsers_asn_get_tlv(&rbsb, &rpc, &rtag, &rlen);
        if (rvalue && rlen >= 8 && memcmp(rvalue, "NTLMSSP\0", 8) == 0) {
            arkime_parsers_ntlm_decode(session, rvalue, rlen);
        }
        // diagnosticMessage (OCTET STRING)
        arkime_parsers_asn_get_tlv(&rbsb, &rpc, &rtag, &rlen);
        // optional referral [3] or serverSaslCreds [7]
        while (BSB_REMAINING(rbsb) > 2) {
            rvalue = arkime_parsers_asn_get_tlv(&rbsb, &rpc, &rtag, &rlen);
            if (!rvalue)
                break;
            if (rtag == 7) {
                ldap_ntlm(session, info, which, msgId, rvalue, rlen);
                break;
            }
        }
    } else if (protocolOp == 10) {
        ldap_object(session, ivalue, ilen);
    } else if (protocolOp == 3 || protocolOp == 6 || protocolOp == 8 || protocolOp == 12 || protocolOp == 14) {
        // Searches, modifies, adds, renames and compares all start with the entry they are about
        BSB rbsb;
        BSB_INIT(rbsb, ivalue, ilen);
        const uint8_t *dn = arkime_parsers_asn_get_tlv(&rbsb, &ipc, &itag, &ilen);
        if (!dn || itag != 4)
            return TRUE;
        ldap_object(session, dn, ilen);
        if (protocolOp == 3)
            ldap_search(session, &rbsb);
    } else if (protocolOp == 23) {
        // ExtendedRequest, only StartTLS (RFC 4511 4.14) switches what follows to TLS
        BSB ebsb;
        BSB_INIT(ebsb, ivalue, ilen);
        uint32_t epc, etag, elen;
        const uint8_t *evalue = arkime_parsers_asn_get_tlv(&ebsb, &epc, &etag, &elen); // requestName
        if (!evalue || etag != 0 || elen != 22 || memcmp(evalue, "1.3.6.1.4.1.1466.20037", 22) != 0)
            return TRUE;

        arkime_session_add_tag(session, "ldap:starttls");
        info->startTls = 1;
        info->startTlsId = msgId;
    } else if (protocolOp == 24) {
        // ExtendedResponse, the resultCode of the one that answers the StartTLS
        // says whether TLS follows
        if (info->startTls == 1 && msgId == info->startTlsId) {
            BSB rbsb;
            BSB_INIT(rbsb, ivalue, ilen);
            uint32_t rpc, rtag, rlen;
            const uint8_t *rcvalue = arkime_parsers_asn_get_tlv(&rbsb, &rpc, &rtag, &rlen);
            if (rcvalue && rtag == 10 && rlen == 1)
                info->startTls = (rcvalue[0] == 0) ? 2 : 0;
        }
    }
    return TRUE;
}
/******************************************************************************/
// Too big to keep, a large search result or the like. Note the operation from
// the start of it so the rest can be skipped. Returns FALSE when the start
// isn't a messageID and a known operation, so it isn't LDAP and a length of up
// to 2 GB isn't skipped on the strength of a single 0x30.
LOCAL gboolean ldap_big_message(ArkimeSession_t *session, const uint8_t *data, int len, uint32_t hdrLen)
{
    uint32_t pos = hdrLen;

    if ((int)pos + 2 > len || data[pos] != 0x02 || data[pos + 1] == 0 || data[pos + 1] > 4)
        return FALSE;
    pos += 2 + data[pos + 1];

    // Only an operation with contents gets this big, so it is constructed
    if ((int)pos >= len || (data[pos] & 0xe0) != 0x60)
        return FALSE;

    const uint32_t protocolOp = data[pos] & 0x1f;
    if (protocolOp >= ARRAY_LEN(ldapOps) || !ldapOps[protocolOp])
        return FALSE;

    arkime_field_string_add(opField, session, ldapOps[protocolOp], -1, TRUE);
    if (LDAP_IS_RESPONSE(protocolOp))
        arkime_session_confirm_protocol(session, "ldap");
    return TRUE;
}
/******************************************************************************/
LOCAL int ldap_done(LDAPInfo_t *info, int which)
{
    info->done[which] = 1;
    return info->done[(which + 1) % 2] ? ARKIME_PARSER_UNREGISTER : 0;
}
/******************************************************************************/
LOCAL int ldap_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int remaining, int which)
{
    LDAPInfo_t        *info = uw;
    ArkimeParserBuf_t *pb = info->pb;

    // After a StartTLS that wasn't refused the client's next bytes are the
    // TLS handshake, hand them to the classifiers so the TLS parser takes over.
    // The server's answer isn't waited for, a capture can be missing it.
    if (info->startTls && arkime_parsers_classify_starttls(session, data, remaining, which))
        return ARKIME_PARSER_UNREGISTER;

    if (info->done[which])
        return 0;

    if (arkime_parser_buf_add(pb, which, data, remaining) < 0)
        return ldap_done(info, which);

    // Decode every whole message, keep a partial one for the next packet
    while (pb->len[which] > 0) {
        uint32_t total = 0, hdrLen = 0;
        const int r = ldap_msg_len(pb->buf[which], pb->len[which], &total, &hdrLen);
        if (r < 0)
            return ldap_done(info, which);
        if (r == 0)
            break;

        if (total > pb->bufMax) {
            // The operation comes after a messageID of up to 6 bytes, wait
            // for it when a packet ends right after the start of the message
            if (pb->len[which] < (int)hdrLen + 7)
                break;
            if (!ldap_big_message(session, pb->buf[which], pb->len[which], hdrLen))
                return ldap_done(info, which);
            arkime_parser_buf_skip(pb, which, total);
            continue;
        }
        if ((int)total > pb->len[which])
            break;

        if (!ldap_message(session, info, which, pb->buf[which] + hdrLen, total - hdrLen))
            return ldap_done(info, which);

        arkime_parser_buf_del(pb, which, total);
    }

    return 0;
}
/******************************************************************************/
// When the session ends with only the start of a message, the capture missing
// the rest or a sender that got its length wrong, decode what there is. The
// lengths inside are cut to what is there. Only the final save, a message the
// rest of can still arrive would otherwise be decoded twice.
LOCAL void ldap_save(ArkimeSession_t *session, void *uw, int final)
{
    LDAPInfo_t        *info = uw;
    ArkimeParserBuf_t *pb = info->pb;

    if (!final)
        return;

    for (int which = 0; which < 2; which++) {
        if (info->done[which] || pb->len[which] <= 0)
            continue;

        uint32_t total = 0, hdrLen = 0;
        if (ldap_msg_len(pb->buf[which], pb->len[which], &total, &hdrLen) == 1 && (int)hdrLen < pb->len[which])
            ldap_message(session, info, which, pb->buf[which] + hdrLen, pb->len[which] - hdrLen);
        pb->len[which] = 0;
    }
}
/******************************************************************************/
LOCAL void ldap_free(ArkimeSession_t UNUSED(*session), void *uw)
{
    LDAPInfo_t *info = uw;

    arkime_parser_buf_free(info->pb);
    ARKIME_TYPE_FREE(LDAPInfo_t, info);
}
/******************************************************************************/
LOCAL void ldap_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (arkime_session_has_protocol(session, "ldap"))
        return;

    BSB bsb;
    BSB_INIT(bsb, data, len);

    uint32_t apc, atag, alen;
    uint8_t *value = arkime_parsers_asn_get_tlv(&bsb, &apc, &atag, &alen);
    if (value && apc && atag == 16) {
        BSB_INIT(bsb, value, alen);

        // messageID
        value = arkime_parsers_asn_get_tlv(&bsb, &apc, &atag, &alen);
        if (!value || apc != 0 || atag != 2)
            return;

        // protocolOp must be APPLICATION class constructed (raw byte 0x60-0x7F).
        // This rejects SNMPv3 / other ASN.1 sequences whose second child is a
        // UNIVERSAL SEQUENCE (0x30) that would otherwise pass the apc/atag check.
        if (BSB_REMAINING(bsb) < 2 || (BSB_WORK_PTR(bsb)[0] & 0xC0) != 0x40)
            return;

        // protocolOp
        value = arkime_parsers_asn_get_tlv(&bsb, &apc, &atag, &alen);
        if (!value || apc != 1 || atag > 25)
            return;

        arkime_session_add_protocol(session, "ldap");
        // Binds can carry SASL tokens of a few KB, only bigger messages, search
        // results mostly, are skipped
        LDAPInfo_t *info = ARKIME_TYPE_ALLOC0(LDAPInfo_t);
        info->pb = arkime_parser_buf_create2(2048, 65535);

        arkime_parsers_register2(session, ldap_parser, info, ldap_free, ldap_save);
    }
}
/******************************************************************************/
void arkime_parser_init()
{
    arkime_parsers_classifier_register_tcp("ldap", NULL, 0, (uint8_t *)"\x30", 1, ldap_classify);
    arkime_parsers_classifier_register_udp("ldap", NULL, 0, (uint8_t *)"\x30", 1, ldap_classify);

    authTypeField = arkime_field_define("ldap", "termfield",
                                        "ldap.authtype", "Auth Type", "ldap.authtype",
                                        "The auth type of ldap bind",
                                        ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                        (char *)NULL);

    opField = arkime_field_define("ldap", "termfield",
                                  "ldap.op", "Operation", "ldap.op",
                                  "LDAP protocol operations seen",
                                  ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                  (char *)NULL);

    resultField = arkime_field_define("ldap", "termfield",
                                      "ldap.result", "Bind Result", "ldap.result",
                                      "LDAP bind response result code",
                                      ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    filterField = arkime_field_define("ldap", "termfield",
                                      "ldap.filter", "Search Filter", "ldap.filter",
                                      "LDAP search filters, like (&(objectClass=user)(cn=a*))",
                                      ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    objectField = arkime_field_define("ldap", "termfield",
                                      "ldap.object", "Object", "ldap.object",
                                      "The entries LDAP requests are about, the base of a search or what is added, modified, renamed, compared or deleted",
                                      ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    bindNameField = arkime_field_define("ldap", "termfield",
                                        "ldap.bindname", "Bind Name", "ldap.bindname",
                                        "The bind name of ldap bind",
                                        ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                        (char *)NULL);
}
