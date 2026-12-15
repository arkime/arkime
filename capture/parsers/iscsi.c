/* iscsi.c
 *
 * Copyright 2026 Andy Wick. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * iSCSI (RFC 7143) parser, SCSI over TCP on port 3260
 *
 * Every PDU opens with a 48 byte Basic Header Segment: the opcode in the low
 * six bits of byte 0, the additional header length in byte 4, and the data
 * segment length in bytes 5 to 7. Offsets and the opcode and login status
 * names follow Wireshark's packet-iscsi.c, and were checked against the iSCSI
 * in Malcolm's MPLS.pcap.
 *
 * What is worth keeping is nearly all in the login and text phases, where the
 * negotiation travels as NUL separated key=value text: the target and
 * initiator names, the authentication method, and the CHAP user name. After
 * that a session is opaque block data.
 *
 * Header and data digests are negotiated in the login, off by default. Each
 * is four bytes of CRC32C, after the header and after the data segment. They
 * are stepped over, not checked.
 *
 * Login PDUs are read as carrying no digest. RFC 7143 doesn't say outright
 * that they don't: what it says is that an agreed digest "MUST be used for
 * every PDU in the Full Feature Phase" (13.1), that both keys are Initialize
 * Only, and that the Login Request layout has no digest field (11.12). That
 * is the only reading that works anyway, since the login response announcing
 * the agreement would otherwise have to be parsed by an initiator that does
 * not yet know of it.
 */
#include <string.h>
#include "arkimeconfig.h"
#include "arkime.h"

extern ArkimeConfig_t        config;

LOCAL  int opcodeField;
LOCAL  int opcodeNameField;
LOCAL  int lunField;
LOCAL  int targetNameField;
LOCAL  int initiatorNameField;
LOCAL  int targetAliasField;
LOCAL  int targetAddressField;
LOCAL  int authMethodField;
LOCAL  int chapUserField;
LOCAL  int loginStatusField;

#define ISCSI_PORT          3260
#define ISCSI_BHS_LEN       48
#define ISCSI_OPCODE_MASK   0x3f

/* Byte offsets inside the BHS */
#define ISCSI_AHS_LEN_OFF   4
#define ISCSI_DSL_OFF       5
#define ISCSI_FLAGS_OFF     1
#define ISCSI_LUN_OFF       8
#define ISCSI_TTT_OFF       20
#define ISCSI_LOGIN_STAT_OFF 36

/* Only the first few key=value pairs of a PDU are kept, so a long
 * negotiation can't fill the session with fields */
#define ISCSI_MAX_KEYS      16

/* A key=value pair longer than this isn't one worth keeping */
#define ISCSI_MAX_VALUE     256

/* How much of a login or text data segment is kept to read its key=value
 * pairs. A segment is capped by MaxRecvDataSegmentLength, 8192 by default.
 * Every other PDU is read from its header alone and its data segment is
 * skipped without being buffered, so the block data of a read or a write
 * doesn't end parsing for the rest of the session. */
#define ISCSI_TEXT_MAX      8192

/* ArkimeParserBuf_t flags: the digests the login settled on, which every PDU
 * after the login then carries */
#define ISCSI_FLAG_HEADER_DIGEST 0x01
#define ISCSI_FLAG_DATA_DIGEST   0x02
#define ISCSI_DIGEST_LEN    4

/******************************************************************************/
LOCAL const char *iscsi_opcode_name(uint8_t opcode)
{
    switch (opcode) {
    case 0x00:
        return "nop-out";
    case 0x01:
        return "scsi-command";
    case 0x02:
        return "task-management";
    case 0x03:
        return "login-command";
    case 0x04:
        return "text-command";
    case 0x05:
        return "scsi-data-out";
    case 0x06:
        return "logout-command";
    case 0x10:
        return "snack-request";
    case 0x20:
        return "nop-in";
    case 0x21:
        return "scsi-response";
    case 0x22:
        return "task-management-response";
    case 0x23:
        return "login-response";
    case 0x24:
        return "text-response";
    case 0x25:
        return "scsi-data-in";
    case 0x26:
        return "logout-response";
    case 0x31:
        return "ready-to-transfer";
    case 0x32:
        return "async-message";
    case 0x3f:
        return "reject";
    default:
        /* The vendor specific opcodes, 0x1c to 0x1e and 0x3c to 0x3e, are
         * real but have no name, see iscsi_is_vendor */
        return NULL;
    }
}
/******************************************************************************/
/* Login response Status-Class and Status-Detail, read as the one 16 bit value
 * Wireshark keys its table on */
LOCAL const char *iscsi_login_status_name(uint16_t status)
{
    switch (status) {
    case 0x0000:
        return "success";
    case 0x0101:
        return "target-moved-temporarily";
    case 0x0102:
        return "target-moved-permanently";
    case 0x0200:
        return "initiator-error";
    case 0x0201:
        return "authentication-failed";
    case 0x0202:
        return "authorization-failure";
    case 0x0203:
        return "target-not-found";
    case 0x0204:
        return "target-removed";
    case 0x0205:
        return "unsupported-version";
    case 0x0206:
        return "too-many-connections";
    case 0x0207:
        return "missing-parameter";
    case 0x0208:
        return "cant-include-in-session";
    case 0x0209:
        return "session-type-not-supported";
    case 0x020a:
        return "session-does-not-exist";
    case 0x020b:
        return "invalid-request-during-login";
    case 0x0300:
        return "target-error";
    case 0x0301:
        return "service-unavailable";
    case 0x0302:
        return "out-of-resources";
    default:
        return NULL;
    }
}
/******************************************************************************/
/* TRUE when bytes 8 to 15 of this header really are a LUN. A login puts the
 * initiator session id there instead, a SCSI Response leaves them reserved,
 * and the two data PDUs only fill them in some of the time, so reading them
 * regardless turns the zeros of a reserved field into LUN 0. */
LOCAL gboolean iscsi_has_lun(const uint8_t *data, uint8_t opcode)
{
    switch (opcode) {
    case 0x01: /* SCSI Command */
    case 0x02: /* Task Management */
    case 0x31: /* Ready To Transfer */
        return TRUE;
    case 0x05: /* SCSI Data Out, only when it answers an R2T and so has a Target Transfer Tag */
        return memcmp(data + ISCSI_TTT_OFF, "\xff\xff\xff\xff", 4) != 0;
    case 0x25: /* SCSI Data In, only when the Acknowledge bit asks for a SNACK */
        return (data[ISCSI_FLAGS_OFF] & 0x40) != 0;
    default:
        return FALSE;
    }
}
/******************************************************************************/
/* The vendor specific opcodes have no name and nothing this parser reads, but
 * they are framed like any other PDU and are stepped over the same way */
LOCAL gboolean iscsi_is_vendor(uint8_t opcode)
{
    return (opcode >= 0x1c && opcode <= 0x1e) || (opcode >= 0x3c && opcode <= 0x3e);
}
/******************************************************************************/
LOCAL gboolean iscsi_is_login(uint8_t opcode)
{
    return opcode == 0x03 || opcode == 0x23;
}
/******************************************************************************/
/* TRUE when the PDU's data segment is login or text negotiation, the only
 * kind this parser reads past the header */
LOCAL gboolean iscsi_has_text(uint8_t opcode)
{
    switch (opcode) {
    case 0x03: /* Login Command */
    case 0x04: /* Text Command */
    case 0x23: /* Login Response */
    case 0x24: /* Text Response */
        return TRUE;
    default:
        return FALSE;
    }
}
/******************************************************************************/
/* A digest key of a login. An offer is a list, HeaderDigest=CRC32C,None, and
 * the answer to it is the one value picked, so only a lone value settles it.
 * The answer always comes after the offer, so the last lone value stands. */
LOCAL void iscsi_digest(uint8_t *flags, uint8_t flag, const char *val, int valLen)
{
    if (memchr(val, ',', valLen))
        return;

    if (valLen == 6 && memcmp(val, "CRC32C", 6) == 0)
        *flags |= flag;
    else
        *flags &= (uint8_t)~flag;
}
/******************************************************************************/
/* The login and text data segment: key=value pairs, each ending in a NUL.
 * Only the handful worth hunting on are kept; the rest are skipped. truncated
 * is set when the text goes on past len, in the part of the segment that
 * wasn't kept or in the next PDU, and digestFlags only for a login, the one
 * place the digests are negotiated. */
LOCAL void iscsi_text_keys(ArkimeSession_t *session, const uint8_t *data, int len, gboolean truncated, uint8_t *digestFlags)
{
    int pos = 0, found = 0;

    while (pos < len && found < ISCSI_MAX_KEYS) {
        /* Each pair runs to its NUL, or to the end of the segment */
        int end = pos;

        while (end < len && data[end] != 0)
            end++;

        /* The rest of this pair is somewhere that isn't here */
        if (end == len && truncated)
            break;

        const int pairLen = end - pos;

        if (pairLen < 3 || pairLen > ISCSI_MAX_VALUE) {
            pos = end + 1;
            continue;
        }

        const uint8_t *eq = memchr(data + pos, '=', pairLen);

        if (eq) {
            const int keyLen = (int)(eq - (data + pos));
            const char *val  = (const char *)eq + 1;
            const int valLen = pairLen - keyLen - 1;

            if (valLen > 0) {
                int field = -1;

                if (keyLen == 10 && memcmp(data + pos, "TargetName", 10) == 0)
                    field = targetNameField;
                else if (keyLen == 13 && memcmp(data + pos, "InitiatorName", 13) == 0)
                    field = initiatorNameField;
                else if (keyLen == 11 && memcmp(data + pos, "TargetAlias", 11) == 0)
                    field = targetAliasField;
                else if (keyLen == 13 && memcmp(data + pos, "TargetAddress", 13) == 0)
                    field = targetAddressField;
                else if (keyLen == 10 && memcmp(data + pos, "AuthMethod", 10) == 0)
                    field = authMethodField;
                else if (keyLen == 6 && memcmp(data + pos, "CHAP_N", 6) == 0)
                    field = chapUserField;

                /* An offer is a list, AuthMethod=CHAP,None, and the answer to
                 * it is the one method picked. Only a lone value is kept, so
                 * None is a session with no authentication and never one that
                 * was merely offered the choice. */
                if (field == authMethodField && memchr(val, ',', valLen))
                    field = -1;

                if (field != -1) {
                    arkime_field_string_add(field, session, val, valLen, TRUE);
                    found++;
                } else if (digestFlags && keyLen == 12 && memcmp(data + pos, "HeaderDigest", 12) == 0) {
                    iscsi_digest(digestFlags, ISCSI_FLAG_HEADER_DIGEST, val, valLen);
                } else if (digestFlags && keyLen == 10 && memcmp(data + pos, "DataDigest", 10) == 0) {
                    iscsi_digest(digestFlags, ISCSI_FLAG_DATA_DIGEST, val, valLen);
                }
            }
        }

        pos = end + 1;
    }
}
/******************************************************************************/
/* len is how much of the PDU is here, which for a long text PDU is less than
 * all of it, and dataOff is where its data segment starts */
LOCAL void iscsi_parse_pdu(ArkimeSession_t *session, const uint8_t *data, int len, int dataOff, uint8_t *flags)
{
    const uint8_t opcode = data[0] & ISCSI_OPCODE_MASK;
    const char   *name   = iscsi_opcode_name(opcode);

    arkime_field_int_add(opcodeField, session, opcode);

    if (name)
        arkime_field_string_add(opcodeNameField, session, name, -1, TRUE);

    // Opcodes 0x20 and up are target responses, which never set the top two bits
    if (name && opcode >= 0x20 && (data[0] & 0xc0) == 0)
        arkime_session_confirm_protocol(session, "iscsi");

    if (iscsi_has_lun(data, opcode)) {
        /* Single level LUN addressing, the only form worth reading here: the
         * top two bits of byte 8 pick the method and 0 means the LUN is the
         * byte after it */
        if ((data[ISCSI_LUN_OFF] & 0xc0) == 0)
            arkime_field_int_add(lunField, session, data[ISCSI_LUN_OFF + 1]);
    }

    if (opcode == 0x23) {
        const uint16_t status = (data[ISCSI_LOGIN_STAT_OFF] << 8) | data[ISCSI_LOGIN_STAT_OFF + 1];
        const char *statusName = iscsi_login_status_name(status);

        if (statusName)
            arkime_field_string_add(loginStatusField, session, statusName, -1, TRUE);
    }

    /* Login and text PDUs, both directions, are the ones carrying key=value */
    if (iscsi_has_text(opcode)) {
        const int dsl = (data[ISCSI_DSL_OFF] << 16) | (data[ISCSI_DSL_OFF + 1] << 8) | data[ISCSI_DSL_OFF + 2];

        /* A segment longer than what was kept is still read as far as it
         * goes: the names a discovery lists are at the front like any other */
        const int have = MIN(dsl, len - dataOff);

        /* The Continue bit says the text carries on in the next PDU, and a
         * pair can be split across the two, so the last one may be cut short
         * here just as it is when the segment wasn't all kept */
        const gboolean more = (data[ISCSI_FLAGS_OFF] & 0x40) != 0;

        if (have > 0)
            iscsi_text_keys(session, data + dataOff, have, have < dsl || more, iscsi_is_login(opcode) ? flags : NULL);
    }
}
/******************************************************************************/
/* TRUE when these bytes frame an iSCSI PDU. The opcode has to be a named or a
 * vendor specific one, which is what keeps something else on this port from
 * being walked as iSCSI. flags are the digests the login settled on. Sets
 * where the data segment starts and how long the whole PDU is. */
LOCAL gboolean iscsi_header(const uint8_t *data, int len, uint8_t flags, int *dataOff, int *pduLen)
{
    if (len < ISCSI_BHS_LEN)
        return FALSE;

    const uint8_t opcode = data[0] & ISCSI_OPCODE_MASK;

    if (iscsi_opcode_name(opcode) == NULL && !iscsi_is_vendor(opcode))
        return FALSE;

    const int ahs = data[ISCSI_AHS_LEN_OFF] * 4;
    const int dsl = (data[ISCSI_DSL_OFF] << 16) | (data[ISCSI_DSL_OFF + 1] << 8) | data[ISCSI_DSL_OFF + 2];

    /* A login PDU is read as carrying no digest, see the top of this file,
     * and a data digest is only there when there is data for it to cover */
    if (iscsi_is_login(opcode))
        flags = 0;

    *dataOff = ISCSI_BHS_LEN + ahs + ((flags & ISCSI_FLAG_HEADER_DIGEST) ? ISCSI_DIGEST_LEN : 0);

    /* The data segment is padded out to a four byte boundary */
    *pduLen = *dataOff + ((dsl + 3) & ~3) + ((dsl > 0 && (flags & ISCSI_FLAG_DATA_DIGEST)) ? ISCSI_DIGEST_LEN : 0);

    return TRUE;
}
/******************************************************************************/
LOCAL int iscsi_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int len, int which)
{
    ArkimeParserBuf_t *buf = uw;

    if (arkime_parser_buf_add(buf, which, data, len) < 0) {
        arkime_session_add_tag(session, "iscsi:pdu-too-long");
        return ARKIME_PARSER_UNREGISTER;
    }

    while (buf->len[which] >= ISCSI_BHS_LEN) {
        int dataOff = 0, pduLen = 0;

        if (!iscsi_header(buf->buf[which], buf->len[which], buf->flags, &dataOff, &pduLen))
            return ARKIME_PARSER_UNREGISTER;

        /* Only the part worth reading is waited for and the rest of the PDU
         * is skipped without ever being buffered */
        const int need = iscsi_has_text(buf->buf[which][0] & ISCSI_OPCODE_MASK)
                         ? MIN(pduLen, dataOff + ISCSI_TEXT_MAX) : ISCSI_BHS_LEN;

        if (buf->len[which] < need)
            return 0; /* need more data */

        iscsi_parse_pdu(session, buf->buf[which], need, dataOff, &buf->flags);

        arkime_parser_buf_skip(buf, which, pduLen);
    }

    return 0;
}
/******************************************************************************/
LOCAL void iscsi_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (arkime_session_has_protocol(session, "iscsi"))
        return;

    int dataOff = 0, pduLen = 0;

    /* A session has to open with a named opcode to be taken for iSCSI at all */
    if (!iscsi_header(data, len, 0, &dataOff, &pduLen) || iscsi_opcode_name(data[0] & ISCSI_OPCODE_MASK) == NULL)
        return;

    arkime_session_add_protocol(session, "iscsi");

    /* Big enough to hold a header, the longest AHS and a default sized login data segment */
    ArkimeParserBuf_t *buf = arkime_parser_buf_create2(1024, 16384);
    arkime_parsers_register(session, iscsi_parser, buf, arkime_parser_buf_session_free);
}
/******************************************************************************/
void arkime_parser_init()
{
    /* Port only, as Wireshark does. The BHS has no version or magic, just an
     * opcode and some lengths, which is too little to classify on content. */
    arkime_parsers_classifier_register_port("iscsi", NULL, ISCSI_PORT, ARKIME_PARSERS_PORT_TCP, iscsi_classify);

    opcodeField = arkime_field_define("iscsi", "integer",
                                      "iscsi.opcode", "iSCSI Opcode", "iscsi.opcode",
                                      "iSCSI PDU opcodes; an opcode outside the named ones records as a number",
                                      ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    opcodeNameField = arkime_field_define("iscsi", "termfield",
                                          "iscsi.opcodeName", "iSCSI Opcode Name", "iscsi.opcodeName",
                                          "iSCSI opcode names (login-command, login-response, scsi-command, scsi-data-in, etc)",
                                          ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                          (char *)NULL);

    lunField = arkime_field_define("iscsi", "integer",
                                   "iscsi.lun", "iSCSI LUN", "iscsi.lun",
                                   "iSCSI logical unit numbers, from the PDUs whose header carries one",
                                   ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                   (char *)NULL);

    targetNameField = arkime_field_define("iscsi", "termfield",
                                          "iscsi.targetName", "iSCSI Target Name", "iscsi.targetName",
                                          "iSCSI target names (IQNs) from the login negotiation",
                                          ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                          (char *)NULL);

    initiatorNameField = arkime_field_define("iscsi", "termfield",
                                             "iscsi.initiatorName", "iSCSI Initiator Name", "iscsi.initiatorName",
                                             "iSCSI initiator names (IQNs) from the login negotiation",
                                             ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                             (char *)NULL);

    targetAliasField = arkime_field_define("iscsi", "termfield",
                                           "iscsi.targetAlias", "iSCSI Target Alias", "iscsi.targetAlias",
                                           "iSCSI target aliases, the human readable name a target offers",
                                           ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                           (char *)NULL);

    targetAddressField = arkime_field_define("iscsi", "termfield",
                                             "iscsi.targetAddress", "iSCSI Target Address", "iscsi.targetAddress",
                                             "iSCSI target addresses, which a login redirect sends an initiator to",
                                             ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                             (char *)NULL);

    authMethodField = arkime_field_define("iscsi", "termfield",
                                          "iscsi.authMethod", "iSCSI Auth Method", "iscsi.authMethod",
                                          "iSCSI authentication methods negotiated, where None means the session is unauthenticated",
                                          ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                          (char *)NULL);

    chapUserField = arkime_field_define("iscsi", "termfield",
                                        "iscsi.chapUser", "iSCSI CHAP User", "iscsi.chapUser",
                                        "iSCSI CHAP user names, the CHAP_N of the login negotiation",
                                        ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                        (char *)NULL);

    loginStatusField = arkime_field_define("iscsi", "termfield",
                                           "iscsi.loginStatus", "iSCSI Login Status", "iscsi.loginStatus",
                                           "iSCSI login response statuses (success, authentication-failed, target-moved-temporarily, etc)",
                                           ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                           (char *)NULL);
}
