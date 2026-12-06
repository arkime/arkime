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
 * Header and data digests are not handled. They are negotiated, off by
 * default, and each adds four bytes that this parser's length arithmetic
 * doesn't know about, so a session using them stops parsing at the frame
 * after the negotiation rather than reading the wrong bytes.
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
#define ISCSI_LUN_OFF       8
#define ISCSI_LOGIN_STAT_OFF 36

/* Only the first few key=value pairs of a PDU are kept, so a long
 * negotiation can't fill the session with fields */
#define ISCSI_MAX_KEYS      16

/* A key=value pair longer than this isn't one worth keeping */
#define ISCSI_MAX_VALUE     256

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
         * real but carry nothing this parser reads */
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
/* TRUE when the opcode is one whose bytes 8 to 15 really are a LUN. A login
 * puts the initiator session id there instead, which is not a LUN at all. */
LOCAL gboolean iscsi_has_lun(uint8_t opcode)
{
    switch (opcode) {
    case 0x01: /* SCSI Command */
    case 0x02: /* Task Management */
    case 0x05: /* SCSI Data Out */
    case 0x21: /* SCSI Response */
    case 0x25: /* SCSI Data In */
    case 0x31: /* Ready To Transfer */
        return TRUE;
    default:
        return FALSE;
    }
}
/******************************************************************************/
/* The login and text data segment: key=value pairs, each ending in a NUL.
 * Only the handful worth hunting on are kept; the rest are skipped. */
LOCAL void iscsi_text_keys(ArkimeSession_t *session, const uint8_t *data, int len)
{
    int pos = 0, found = 0;

    while (pos < len && found < ISCSI_MAX_KEYS) {
        /* Each pair runs to its NUL, or to the end of the segment */
        int end = pos;

        while (end < len && data[end] != 0)
            end++;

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

                if (field != -1) {
                    arkime_field_string_add(field, session, val, valLen, TRUE);
                    found++;
                }
            }
        }

        pos = end + 1;
    }
}
/******************************************************************************/
LOCAL void iscsi_parse_pdu(ArkimeSession_t *session, const uint8_t *data, int len)
{
    const uint8_t opcode = data[0] & ISCSI_OPCODE_MASK;
    const char   *name   = iscsi_opcode_name(opcode);

    arkime_field_int_add(opcodeField, session, opcode);

    if (name)
        arkime_field_string_add(opcodeNameField, session, name, -1, TRUE);

    if (iscsi_has_lun(opcode)) {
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
    if (opcode == 0x03 || opcode == 0x23 || opcode == 0x04 || opcode == 0x24) {
        const int ahs = data[ISCSI_AHS_LEN_OFF] * 4;
        const int dsl = (data[ISCSI_DSL_OFF] << 16) | (data[ISCSI_DSL_OFF + 1] << 8) | data[ISCSI_DSL_OFF + 2];
        const int off = ISCSI_BHS_LEN + ahs;

        if (dsl > 0 && off + dsl <= len)
            iscsi_text_keys(session, data + off, dsl);
    }
}
/******************************************************************************/
/* TRUE when these bytes frame an iSCSI PDU. The opcode has to be one of the
 * named ones, which is what keeps something else on this port from being
 * walked as iSCSI. */
LOCAL gboolean iscsi_header(const uint8_t *data, int len, int *pduLen)
{
    if (len < ISCSI_BHS_LEN)
        return FALSE;

    if (iscsi_opcode_name(data[0] & ISCSI_OPCODE_MASK) == NULL)
        return FALSE;

    const int ahs = data[ISCSI_AHS_LEN_OFF] * 4;
    const int dsl = (data[ISCSI_DSL_OFF] << 16) | (data[ISCSI_DSL_OFF + 1] << 8) | data[ISCSI_DSL_OFF + 2];

    /* The data segment is padded out to a four byte boundary */
    *pduLen = ISCSI_BHS_LEN + ahs + ((dsl + 3) & ~3);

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
        int pduLen = 0;

        if (!iscsi_header(buf->buf[which], buf->len[which], &pduLen))
            return ARKIME_PARSER_UNREGISTER;

        if (pduLen > buf->bufMax) {
            arkime_session_add_tag(session, "iscsi:pdu-too-long");
            return ARKIME_PARSER_UNREGISTER;
        }

        if (pduLen > buf->len[which])
            return 0; /* need more data */

        iscsi_parse_pdu(session, buf->buf[which], pduLen);

        arkime_parser_buf_del(buf, which, pduLen);
    }

    return 0;
}
/******************************************************************************/
LOCAL void iscsi_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (arkime_session_has_protocol(session, "iscsi"))
        return;

    int pduLen = 0;

    if (!iscsi_header(data, len, &pduLen))
        return;

    arkime_session_add_protocol(session, "iscsi");

    ArkimeParserBuf_t *buf = arkime_parser_buf_create();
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
