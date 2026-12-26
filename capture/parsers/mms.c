/* mms.c
 *
 * Copyright 2026 Andy Wick. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * MMS (ISO 9506) and ICCP/TASE.2 (IEC 60870-6) parser
 * Protocol stack: TCP (port 102) -> TPKT -> COTP -> ISO 8327 Session
 *                 -> ISO 8823 Presentation -> [ACSE] -> MMS
 *
 * MMS is what IEC 61850 substation traffic and ICCP/TASE.2 control centre
 * traffic both ride on, and both share port 102 with S7comm. s7comm.c owns
 * the TPKT and COTP layers there, so this parser registers as a cotp sub
 * parser and is handed whole TSDUs rather than framing the stream again.
 * The layers above COTP are BER encoded, so the PDU is reached by walking the
 * presentation user data rather than by fixed offsets. Some stacks leave the
 * session and presentation layers out and put MMS straight on COTP, which is
 * handled too.
 *
 * The tag numbers and the service tables follow the Spicy grammar of CISA
 * and INL's icsnpp-iccp, cross checked against Wireshark's mms.asn. Only the
 * services that grammar names are named here: an unrecognised service still
 * records its PDU type, it just has no name to show.
 */
#include <string.h>
#include "arkimeconfig.h"
#include "arkime.h"

extern ArkimeConfig_t        config;

LOCAL  int pduTypeField;
LOCAL  int serviceField;
LOCAL  int invokeIdField;
LOCAL  int domainField;
LOCAL  int itemField;

/* Per session state, never saved: the presentation context identifiers the
 * connect gave to MMS, plus MMS_PCTX_SEEN once any context list was seen */
LOCAL  int presCtxField;

/* BER identifier octet: class in bits 6-7, constructed in bit 5, tag in 0-4 */
#define BER_CLASS_UNIV      0x00
#define BER_CLASS_APP       0x40
#define BER_CLASS_CONTEXT   0x80

#define BER_UNIV_INTEGER    2
#define BER_UNIV_OCTETSTR   4
#define BER_UNIV_OID        6
#define BER_UNIV_EXTERNAL   8
#define BER_UNIV_SEQUENCE   16
#define BER_UNIV_SET        17
#define BER_UNIV_VISIBLESTR 26

/* ISO 8327 session SPDU identifiers */
#define SPDU_DATA_TRANSFER  1
#define SPDU_CONNECT        13
#define SPDU_ACCEPT         14

/* ISO 8327 parameter codes */
#define SPARAM_PGI_CONNECT  1
#define SPARAM_PGI_EXTRA    5
#define SPARAM_USER_DATA    193
#define SPARAM_EXT_USER_DATA 194

/* How deep the BER and session parameter walks will go */
#define MMS_MAX_DEPTH       6

/* Object names recorded per PDU, so one report carrying a long list of
 * points can't fill the session with fields */
#define MMS_MAX_NAMES       16

/* An MMS Identifier is A-Z a-z 0-9 $ _ . ISO 9506 stops at 32 octets but
 * IEC 61850 item names string components together with $ and run longer, so
 * the cap here is 64. Names of one octet are skipped: they are far more
 * often a small integer in a field this walk guessed wrong about than a real
 * object name. */
#define MMS_MAX_IDENT       64

/* IEC 60870-6-503 names this object and finding it is what tells ICCP and
 * TASE.2 apart from plain IEC 61850 MMS. The name has no dot in it: an MMS
 * Identifier can only hold A-Z a-z 0-9 $ and _, so the dotted spelling of
 * the standard's own title could never appear as one. Real ICCP traffic
 * sends TASE2_Version, which the identifier walk finds on its own. */
#define MMS_TASE2_VERSION   "TASE2_Version"

/* The MMS abstract syntax, 1.0.9506.2.1, as the contents of its OID. IEC 61850
 * and ICCP/TASE.2 both negotiate this one. */
LOCAL const uint8_t mmsAbstractSyntax[] = {0x28, 0xca, 0x22, 0x02, 0x01};

/* Stored beside the identifiers to say a context list was seen at all. An
 * identifier is a small odd number, so this can't be one. */
#define MMS_PCTX_SEEN       0x10000

typedef struct {
    const uint8_t *content;
    int            contentLen;
    int            totalLen;      /* header plus content */
    uint32_t       tagNum;
    uint8_t        cls;
    gboolean       constructed;
} MMSBer_t;

/******************************************************************************/
/* Decode one BER TLV. Indefinite lengths are refused: MMS over presentation
 * is always definite length, and accepting them would mean hunting for the
 * end of contents octets to know where the value stops. */
LOCAL gboolean mms_ber(const uint8_t *data, int len, MMSBer_t *b)
{
    if (len < 2)
        return FALSE;

    int pos = 0;
    const uint8_t id = data[pos++];

    b->cls         = id & 0xc0;
    b->constructed = (id & 0x20) != 0;
    b->tagNum      = id & 0x1f;

    if (b->tagNum == 0x1f) {
        /* High tag number form, seven bits per octet while the top bit is set */
        gboolean done = FALSE;
        b->tagNum = 0;

        for (int bytes = 0; pos < len && bytes < 4; bytes++) {
            const uint8_t c = data[pos++];
            b->tagNum = (b->tagNum << 7) | (c & 0x7f);
            if ((c & 0x80) == 0) {
                done = TRUE;
                break;
            }
        }

        if (!done)
            return FALSE;
    }

    if (pos >= len)
        return FALSE;

    const uint8_t lenByte = data[pos++];
    uint32_t      contentLen;

    if (lenByte < 0x80) {
        contentLen = lenByte;
    } else if (lenByte == 0x80) {
        return FALSE;
    } else {
        const int n = lenByte & 0x7f;

        if (n > 4 || pos + n > len)
            return FALSE;

        contentLen = 0;
        for (int i = 0; i < n; i++)
            contentLen = (contentLen << 8) | data[pos++];
    }

    if (contentLen > (uint32_t)(len - pos))
        return FALSE;

    b->content    = data + pos;
    b->contentLen = (int)contentLen;
    b->totalLen   = pos + (int)contentLen;

    return TRUE;
}
/******************************************************************************/
/* Find the first child of a constructed value with this class, tag and form */
LOCAL gboolean mms_child(const uint8_t *data, int len, uint8_t cls, uint32_t tagNum, gboolean constructed, MMSBer_t *out)
{
    while (len > 0) {
        MMSBer_t b;

        if (!mms_ber(data, len, &b))
            return FALSE;

        if (b.cls == cls && b.tagNum == tagNum && b.constructed == constructed) {
            *out = b;
            return TRUE;
        }

        data += b.totalLen;
        len  -= b.totalLen;
    }

    return FALSE;
}
/******************************************************************************/
LOCAL const char *mms_pdu_name(uint32_t tagNum, gboolean constructed)
{
    switch (tagNum) {
    case 0:
        return constructed ? "confirmed-request" : NULL;
    case 1:
        return constructed ? "confirmed-response" : NULL;
    case 2:
        return constructed ? "confirmed-error" : NULL;
    case 3:
        return constructed ? "unconfirmed" : NULL;
    case 4:
        return constructed ? "reject" : NULL;
    case 5:
        return constructed ? NULL : "cancel-request";
    case 6:
        return constructed ? NULL : "cancel-response";
    case 7:
        return constructed ? "cancel-error" : NULL;
    case 8:
        return constructed ? "initiate-request" : NULL;
    case 9:
        return constructed ? "initiate-response" : NULL;
    case 10:
        return constructed ? "initiate-error" : NULL;
    case 11:
        return constructed ? NULL : "conclude-request";
    case 12:
        return constructed ? NULL : "conclude-response";
    case 13:
        return constructed ? "conclude-error" : NULL;
    default:
        return NULL;
    }
}
/******************************************************************************/
/* Confirmed service CHOICE tags. Only the services icsnpp-iccp's grammar
 * names are here, which are the ones IEC 61850 and TASE.2 actually use. */
LOCAL const char *mms_confirmed_service_name(uint32_t tagNum)
{
    switch (tagNum) {
    case 1:
        return "getNameList";
    case 2:
        return "identify";
    case 4:
        return "read";
    case 5:
        return "write";
    case 6:
        return "getVariableAccessAttributes";
    case 11:
        return "defineNamedVariableList";
    case 12:
        return "getNamedVariableListAttributes";
    case 13:
        return "deleteNamedVariableList";
    default:
        return NULL;
    }
}
/******************************************************************************/
/* Unconfirmed service CHOICE tags, ISO 9506 Unconfirmed-Service */
LOCAL const char *mms_unconfirmed_service_name(uint32_t tagNum)
{
    switch (tagNum) {
    case 0:
        return "informationReport";
    case 1:
        return "unsolicitedStatus";
    case 2:
        return "eventNotification";
    default:
        return NULL;
    }
}
/******************************************************************************/
LOCAL gboolean mms_is_tase2_version(const uint8_t *data, int len)
{
    return len == (int)strlen(MMS_TASE2_VERSION) && memcmp(data, MMS_TASE2_VERSION, len) == 0;
}
/******************************************************************************/
LOCAL gboolean mms_is_identifier(const uint8_t *data, int len)
{
    if (len < 2 || len > MMS_MAX_IDENT)
        return FALSE;

    for (int i = 0; i < len; i++) {
        const uint8_t c = data[i];

        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
              (c >= '0' && c <= '9') || c == '$' || c == '_'))
            return FALSE;
    }

    return TRUE;
}
/******************************************************************************/
/* TRUE when this TLV holds an MMS Identifier. An ObjectName is a CHOICE of
 * [0] vmd-specific, [1] domain-specific and [2] association-specific, all
 * IMPLICIT, so a name arrives either as a context primitive 0 or 2 or, inside
 * the domain specific pair, as a plain VisibleString. */
LOCAL gboolean mms_ber_is_identifier(const MMSBer_t *b)
{
    if (b->constructed)
        return FALSE;

    if (b->cls == BER_CLASS_UNIV && b->tagNum != BER_UNIV_VISIBLESTR)
        return FALSE;

    if (b->cls == BER_CLASS_CONTEXT && b->tagNum != 0 && b->tagNum != 2)
        return FALSE;

    if (b->cls != BER_CLASS_UNIV && b->cls != BER_CLASS_CONTEXT)
        return FALSE;

    return mms_is_identifier(b->content, b->contentLen);
}
/******************************************************************************/
/* Walk a service body collecting object names. Every service shapes its body
 * differently, so instead of coding each one the tree is walked and the
 * Identifiers are kept. The one shape worth telling apart is the domain
 * specific ObjectName, a [1] constructed pair of Identifiers whose first
 * component is the domain, which for IEC 61850 is the logical device. */
LOCAL void mms_collect_names(ArkimeSession_t *session, const uint8_t *data, int len, int depth, int *found, gboolean *tase2)
{
    if (depth > MMS_MAX_DEPTH)
        return;

    while (len > 0 && *found < MMS_MAX_NAMES) {
        MMSBer_t b;

        if (!mms_ber(data, len, &b))
            return;

        if (b.cls == BER_CLASS_CONTEXT && b.tagNum == 1 && b.constructed) {
            MMSBer_t dom, item;

            if (mms_ber(b.content, b.contentLen, &dom) && mms_ber_is_identifier(&dom) &&
                dom.totalLen < b.contentLen &&
                mms_ber(b.content + dom.totalLen, b.contentLen - dom.totalLen, &item) &&
                mms_ber_is_identifier(&item) &&
                dom.totalLen + item.totalLen == b.contentLen) {

                arkime_field_string_add(domainField, session, (const char *)dom.content, dom.contentLen, TRUE);
                arkime_field_string_add(itemField, session, (const char *)item.content, item.contentLen, TRUE);
                (*found)++;

                if (mms_is_tase2_version(item.content, item.contentLen))
                    *tase2 = TRUE;

                data += b.totalLen;
                len  -= b.totalLen;
                continue;
            }
        }

        if (mms_ber_is_identifier(&b)) {
            arkime_field_string_add(itemField, session, (const char *)b.content, b.contentLen, TRUE);
            (*found)++;

            if (mms_is_tase2_version(b.content, b.contentLen))
                *tase2 = TRUE;
        } else if (b.constructed) {
            mms_collect_names(session, b.content, b.contentLen, depth + 1, found, tase2);
        }

        data += b.totalLen;
        len  -= b.totalLen;
    }
}
/******************************************************************************/
/* An invoke id is an Unsigned32, which BER gives a fifth leading zero octet
 * once the top bit is set. Returns TRUE when the value was one and recorded. */
LOCAL gboolean mms_invoke_id(ArkimeSession_t *session, const MMSBer_t *b)
{
    if (b->constructed || b->contentLen < 1 || b->contentLen > 5)
        return FALSE;

    if (b->contentLen == 5 && b->content[0] != 0)
        return FALSE;

    uint32_t invokeId = 0;

    for (int i = 0; i < b->contentLen; i++)
        invokeId = (invokeId << 8) | b->content[i];

    arkime_field_int_add(invokeIdField, session, invokeId);

    return TRUE;
}
/******************************************************************************/
/* The MMS PDU itself. Returns FALSE when these bytes aren't one, which is how
 * a session on port 102 that is carrying something else stays unclaimed. With
 * whole set the PDU has to fill the buffer exactly, which is asked for when
 * there was no session or presentation layer to say these bytes are a PDU:
 * the tag and a length that fits are too little to go on by themselves, and a
 * TSDU picked up part way through matches that often enough. */
LOCAL gboolean mms_parse_pdu(ArkimeSession_t *session, const uint8_t *data, int len, gboolean whole)
{
    MMSBer_t pdu;

    if (!mms_ber(data, len, &pdu))
        return FALSE;

    if (pdu.cls != BER_CLASS_CONTEXT)
        return FALSE;

    if (whole && pdu.totalLen != len)
        return FALSE;

    const char *pduName = mms_pdu_name(pdu.tagNum, pdu.constructed);

    if (pduName == NULL)
        return FALSE;

    if (!arkime_session_has_protocol(session, "mms"))
        arkime_session_add_protocol(session, "mms");

    arkime_field_string_add(pduTypeField, session, pduName, -1, TRUE);

    // Confirmed and initiate responses and errors come from the responder
    if (pdu.tagNum == 1 || pdu.tagNum == 2 || pdu.tagNum == 9 || pdu.tagNum == 10)
        arkime_session_confirm_protocol(session, "mms");

    gboolean tase2 = FALSE;
    int      found = 0;

    /* Confirmed request and response start with the invoke id as a plain
     * INTEGER. Confirmed error carries it as [0] IMPLICIT instead. */
    if (pdu.tagNum == 0 || pdu.tagNum == 1) {
        const uint8_t *p = pdu.content;
        int            l = pdu.contentLen;
        MMSBer_t       b;

        if (!mms_ber(p, l, &b))
            return TRUE;

        if (b.cls == BER_CLASS_UNIV && b.tagNum == BER_UNIV_INTEGER && mms_invoke_id(session, &b)) {
            p += b.totalLen;
            l -= b.totalLen;
        }

        /* An optional modifier list sits between the invoke id and the
         * service, so the service is the first context class child */
        while (l > 0) {
            if (!mms_ber(p, l, &b))
                return TRUE;

            if (b.cls == BER_CLASS_CONTEXT)
                break;

            p += b.totalLen;
            l -= b.totalLen;
        }

        if (l <= 0)
            return TRUE;

        const char *svc = mms_confirmed_service_name(b.tagNum);

        if (svc)
            arkime_field_string_add(serviceField, session, svc, -1, TRUE);

        /* A getNameList request scoped to one domain names it as
         * objectScope [1] { domainSpecific [1] IMPLICIT Identifier }. That is
         * a context primitive 1, which the walk below can't take for a name
         * anywhere else: a symbolic address has the same tag. */
        if (pdu.tagNum == 0 && b.tagNum == 1 && b.constructed) {
            MMSBer_t scope, dom;

            if (mms_child(b.content, b.contentLen, BER_CLASS_CONTEXT, 1, TRUE, &scope) &&
                mms_ber(scope.content, scope.contentLen, &dom) &&
                dom.cls == BER_CLASS_CONTEXT && dom.tagNum == 1 && !dom.constructed &&
                mms_is_identifier(dom.content, dom.contentLen))
                arkime_field_string_add(domainField, session, (const char *)dom.content, dom.contentLen, TRUE);
        }

        /* Identify returns free text vendor and model strings that are not
         * object names, so its body is left alone */
        if (b.constructed && b.tagNum != 2)
            mms_collect_names(session, b.content, b.contentLen, 0, &found, &tase2);
    } else if (pdu.tagNum == 2) {
        MMSBer_t b;

        if (mms_ber(pdu.content, pdu.contentLen, &b) && b.cls == BER_CLASS_CONTEXT && b.tagNum == 0)
            mms_invoke_id(session, &b);
    } else if (pdu.tagNum == 3) {
        MMSBer_t b;

        if (mms_ber(pdu.content, pdu.contentLen, &b) && b.cls == BER_CLASS_CONTEXT) {
            const char *svc = mms_unconfirmed_service_name(b.tagNum);

            if (svc)
                arkime_field_string_add(serviceField, session, svc, -1, TRUE);

            if (b.constructed)
                mms_collect_names(session, b.content, b.contentLen, 0, &found, &tase2);
        }
    }

    /* icsnpp-iccp only calls a session ICCP once a valid MMS PDU names the
     * standardised TASE.2 object, and port 102 on its own says nothing,
     * since IEC 61850 MMS and S7comm share it */
    if (tase2 && !arkime_session_has_protocol(session, "iccp"))
        arkime_session_add_protocol(session, "iccp");

    if (pdu.tagNum == 1 && arkime_session_has_protocol(session, "iccp"))
        arkime_session_confirm_protocol(session, "iccp");

    return TRUE;
}
/******************************************************************************/
/* The presentation-context-definition-list of a CP: a SEQUENCE OF SEQUENCE {
 * identifier INTEGER, abstract syntax OID, transfer syntaxes }. Port 102 is
 * the ISO transport port, not the MMS port, and X.400 and X.500 run over the
 * same session and presentation layers with PDUs whose context tags look just
 * like MMS ones. Which identifiers were given to MMS is the only thing that
 * tells them apart, so it is kept for the PDVs that follow. */
LOCAL void mms_parse_context_list(ArkimeSession_t *session, const uint8_t *data, int len)
{
    arkime_field_int_add(presCtxField, session, MMS_PCTX_SEEN);

    while (len > 0) {
        MMSBer_t item, id, syntax;

        if (!mms_ber(data, len, &item))
            return;

        if (item.constructed &&
            mms_ber(item.content, item.contentLen, &id) &&
            id.cls == BER_CLASS_UNIV && id.tagNum == BER_UNIV_INTEGER && !id.constructed &&
            id.contentLen >= 1 && id.contentLen <= 2 &&
            mms_ber(item.content + id.totalLen, item.contentLen - id.totalLen, &syntax) &&
            syntax.cls == BER_CLASS_UNIV && syntax.tagNum == BER_UNIV_OID && !syntax.constructed &&
            syntax.contentLen == (int)sizeof(mmsAbstractSyntax) &&
            memcmp(syntax.content, mmsAbstractSyntax, sizeof(mmsAbstractSyntax)) == 0) {

            int v = 0;

            for (int i = 0; i < id.contentLen; i++)
                v = (v << 8) | id.content[i];

            arkime_field_int_add(presCtxField, session, v);
        }

        data += item.totalLen;
        len  -= item.totalLen;
    }
}
/******************************************************************************/
/* TRUE when the presentation context identifier found in this list of TLVs can
 * be carrying MMS. A session picked up after its connect has no context list
 * to go by, and neither has a value that names no identifier, so both of those
 * are let through: only an identifier the connect gave to something else is
 * turned away. */
LOCAL gboolean mms_context_ok(ArkimeSession_t *session, const uint8_t *data, int len)
{
    const ArkimeField_t *seen = session->fields[presCtxField];

    if (!seen || !seen->ghash)
        return TRUE;

    MMSBer_t id;

    if (!mms_child(data, len, BER_CLASS_UNIV, BER_UNIV_INTEGER, FALSE, &id) ||
        id.contentLen < 1 || id.contentLen > 2)
        return TRUE;

    int v = 0;

    for (int i = 0; i < id.contentLen; i++)
        v = (v << 8) | id.content[i];

    return g_hash_table_contains(seen->ghash, (gpointer)(long)v);
}
/******************************************************************************/
/* The presentation user data. An ACSE AARQ or AARE in front of the MMS PDU is
 * stepped over to the initiate it carries in its user information. */
LOCAL gboolean mms_parse_fully_encoded(ArkimeSession_t *session, const MMSBer_t *fed)
{
    /* A list of PDVs. Only the first is looked at, which is all
     * icsnpp-iccp supports either. */
    MMSBer_t pdv;

    if (!mms_child(fed->content, fed->contentLen, BER_CLASS_UNIV, BER_UNIV_SEQUENCE, TRUE, &pdv))
        return FALSE;

    /* single-ASN1-type holds the PDU as a TLV, octet-aligned holds its bytes */
    MMSBer_t value;

    if (!mms_child(pdv.content, pdv.contentLen, BER_CLASS_CONTEXT, 0, TRUE, &value) &&
        !mms_child(pdv.content, pdv.contentLen, BER_CLASS_CONTEXT, 1, FALSE, &value))
        return FALSE;

    /* ACSE associate request or response, whose user information carries the
     * MMS initiate. Anything else is taken to be the MMS PDU itself. */
    MMSBer_t acse;

    if (mms_ber(value.content, value.contentLen, &acse) && acse.cls == BER_CLASS_APP &&
        acse.constructed && (acse.tagNum == 0 || acse.tagNum == 1)) {
        MMSBer_t userInfo;

        if (!mms_child(acse.content, acse.contentLen, BER_CLASS_CONTEXT, 30, TRUE, &userInfo))
            return FALSE;

        MMSBer_t external;

        if (!mms_child(userInfo.content, userInfo.contentLen, BER_CLASS_UNIV, BER_UNIV_EXTERNAL, TRUE, &external))
            return FALSE;

        MMSBer_t single;

        if (!mms_child(external.content, external.contentLen, BER_CLASS_CONTEXT, 0, TRUE, &single))
            return FALSE;

        /* The PDV itself is in the ACSE context. The one that matters is
         * the EXTERNAL's indirect reference, which says whose initiate
         * this is. */
        if (!mms_context_ok(session, external.content, external.contentLen))
            return FALSE;

        return mms_parse_pdu(session, single.content, single.contentLen, FALSE);
    }

    if (!mms_context_ok(session, pdv.content, pdv.contentLen))
        return FALSE;

    return mms_parse_pdu(session, value.content, value.contentLen, FALSE);
}
/******************************************************************************/
/* ISO 8823 presentation. The MMS PDU rides in the user data, either as
 * fully-encoded-data on its own or, on a session connect, inside the CP/CPA
 * set, where it sits under normal-mode. */
LOCAL gboolean mms_parse_presentation(ArkimeSession_t *session, const uint8_t *data, int len)
{
    MMSBer_t b;

    if (!mms_ber(data, len, &b))
        return FALSE;

    if (b.cls == BER_CLASS_UNIV && b.tagNum == BER_UNIV_SET && b.constructed) {
        MMSBer_t normal, inner;

        if (!mms_child(b.content, b.contentLen, BER_CLASS_CONTEXT, 2, TRUE, &normal))
            return FALSE;

        /* Only a CP has the definition list, [4]. A CPA answers with a
         * result list, [5], which carries no identifiers. */
        MMSBer_t defs;

        if (mms_child(normal.content, normal.contentLen, BER_CLASS_CONTEXT, 4, TRUE, &defs))
            mms_parse_context_list(session, defs.content, defs.contentLen);

        if (!mms_child(normal.content, normal.contentLen, BER_CLASS_APP, 1, TRUE, &inner))
            return FALSE;

        return mms_parse_fully_encoded(session, &inner);
    }

    if (b.cls != BER_CLASS_APP || b.tagNum != 1 || !b.constructed)
        return FALSE;

    return mms_parse_fully_encoded(session, &b);
}
/******************************************************************************/
/* ISO 8327 length indicator: one octet, or 255 then a two octet length */
LOCAL gboolean mms_session_li(const uint8_t *data, int len, int *pos, uint32_t *out)
{
    if (*pos >= len)
        return FALSE;

    const uint8_t first = data[(*pos)++];

    if (first != 255) {
        *out = first;
        return TRUE;
    }

    if (*pos + 2 > len)
        return FALSE;

    *out = (data[*pos] << 8) | data[*pos + 1];
    *pos += 2;

    return TRUE;
}
/******************************************************************************/
/* Find the user data inside a CONNECT or ACCEPT parameter list. The two user
 * data codes can sit inside a parameter group, so groups are descended. */
LOCAL gboolean mms_session_params(const uint8_t *data, int len, int depth, const uint8_t **ud, int *udLen)
{
    if (depth > MMS_MAX_DEPTH)
        return FALSE;

    int pos = 0;

    while (pos < len) {
        const uint8_t code = data[pos++];
        uint32_t      plen = 0;

        if (!mms_session_li(data, len, &pos, &plen))
            return FALSE;

        if (plen > (uint32_t)(len - pos))
            return FALSE;

        if (code == SPARAM_USER_DATA || code == SPARAM_EXT_USER_DATA) {
            *ud    = data + pos;
            *udLen = (int)plen;
            return TRUE;
        }

        if ((code == SPARAM_PGI_CONNECT || code == SPARAM_PGI_EXTRA) &&
            mms_session_params(data + pos, (int)plen, depth + 1, ud, udLen))
            return TRUE;

        pos += (int)plen;
    }

    return FALSE;
}
/******************************************************************************/
/* ISO 8327 session. Only the SPDUs that can carry an MMS PDU are handled. */
LOCAL gboolean mms_parse_session(ArkimeSession_t *session, const uint8_t *data, int len)
{
    if (len < 2)
        return FALSE;

    int pos = 0;

    const uint8_t spdu = data[pos++];

    if (spdu == SPDU_DATA_TRANSFER) {
        uint32_t plen = 0;

        if (!mms_session_li(data, len, &pos, &plen) || plen > (uint32_t)(len - pos))
            return FALSE;

        pos += (int)plen;

        /* Real traffic concatenates a second DATA TRANSFER, so the bytes on
         * the wire read 01 00 01 00 before the presentation layer starts */
        if (pos < len && data[pos] == SPDU_DATA_TRANSFER) {
            pos++;

            if (!mms_session_li(data, len, &pos, &plen) || plen > (uint32_t)(len - pos))
                return FALSE;

            pos += (int)plen;
        }

        if (pos >= len)
            return FALSE;

        return mms_parse_presentation(session, data + pos, len - pos);
    }

    if (spdu == SPDU_CONNECT || spdu == SPDU_ACCEPT) {
        uint32_t plen = 0;

        if (!mms_session_li(data, len, &pos, &plen) || plen > (uint32_t)(len - pos))
            return FALSE;

        const uint8_t *ud    = NULL;
        int            udLen = 0;

        if (!mms_session_params(data + pos, (int)plen, 0, &ud, &udLen))
            return FALSE;

        return mms_parse_presentation(session, ud, udLen);
    }

    /* Some stacks put the MMS PDU straight on COTP with no ISO session or
     * presentation layer in front of it at all. Malcolm's ICCP.pcap has a
     * whole association like this, and it is why that session came out as
     * cotp with no mms. An SPDU identifier is never context class, which is
     * what an MMS PDU tag always is, so the two can't be confused. Nothing
     * below vouches for these bytes though, so the PDU has to be the whole
     * TSDU and not just a tag with a length that fits. */
    return mms_parse_pdu(session, data, len, TRUE);
}
/******************************************************************************/
/* Called by s7comm.c, which owns the TPKT and COTP layers for ISO-on-TCP,
 * with one whole COTP TSDU already joined out of its fragments. Registered
 * under the cotp sub parser name for every first byte a TSDU carrying MMS can
 * start with. The return is always 0: this parser deciding it has seen enough
 * must not unregister the COTP parser it is a guest of. */
LOCAL int mms_cotp_sub(ArkimeSession_t *session, void *UNUSED(uw), const uint8_t *data, int len, int UNUSED(which))
{
    mms_parse_session(session, data, len);

    return 0;
}
/******************************************************************************/
void arkime_parser_init()
{
    /* s7comm.c owns TPKT and COTP for ISO-on-TCP, so this parser rides on it
     * rather than framing the stream a second time. The key is the first byte
     * of the TSDU: an ISO 8327 session identifier when MMS comes over the
     * full OSI stack, or the MMS PDU tag itself when a stack skips the
     * session and presentation layers. */
    arkime_parsers_register_sub("cotp", "01", mms_cotp_sub, NULL);  /* DATA TRANSFER */
    arkime_parsers_register_sub("cotp", "0d", mms_cotp_sub, NULL);  /* CONNECT */
    arkime_parsers_register_sub("cotp", "0e", mms_cotp_sub, NULL);  /* ACCEPT */

    /* The MMS PDU tags, context class, from confirmed-request through
     * conclude-error. The primitive ones are the cancel and conclude PDUs. */
    static const char *pduTags[] = {"a0", "a1", "a2", "a3", "a4", "85", "86",
                                    "a7", "a8", "a9", "aa", "8b", "8c", "ad"
                                   };

    for (unsigned int i = 0; i < sizeof(pduTags) / sizeof(pduTags[0]); i++)
        arkime_parsers_register_sub("cotp", pduTags[i], mms_cotp_sub, NULL);

    pduTypeField = arkime_field_define("mms", "termfield",
                                       "mms.pduType", "MMS PDU Type", "mms.pduType",
                                       "MMS PDU types (confirmed-request, confirmed-response, unconfirmed, initiate-request, etc)",
                                       ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    serviceField = arkime_field_define("mms", "termfield",
                                       "mms.service", "MMS Service", "mms.service",
                                       "MMS services (read, write, getNameList, informationReport, etc)",
                                       ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    invokeIdField = arkime_field_define("mms", "integer",
                                        "mms.invokeId", "MMS Invoke ID", "mms.invokeId",
                                        "MMS confirmed service invoke ids, which pair a request with its response",
                                        ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                        (char *)NULL);

    domainField = arkime_field_define("mms", "termfield",
                                      "mms.domain", "MMS Domain", "mms.domain",
                                      "MMS domain ids of domain specific object names, the logical device in IEC 61850",
                                      ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    presCtxField = arkime_field_define("mms", "integer",
                                       "mms.presentationContext", "MMS Presentation Context", "mms.presentationContext",
                                       "Internal parser state, not saved",
                                       ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_NODB | ARKIME_FIELD_FLAG_NOSAVE,
                                       (char *)NULL);

    itemField = arkime_field_define("mms", "termfield",
                                    "mms.item", "MMS Item", "mms.item",
                                    "MMS object and variable names, including the TASE2_Version object that marks ICCP",
                                    ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                    (char *)NULL);
}
