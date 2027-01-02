/* hartip.c
 *
 * Copyright 2026 Andy Wick. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * HART-IP parser, the IP transport for HART field device traffic
 * Protocol stack: TCP or UDP (port 5094) -> HART-IP header -> body
 *
 * Byte offsets follow Wireshark's packet-hartip.c, from its
 * dissect_hartip_common(). The enumerations come from CISA and INL's
 * icsnpp-hart-ip Spicy grammar instead, which is the fuller of the two:
 * Wireshark names no message id past 3 and no status code at all, while that
 * grammar names ids 4 and 5 and the status codes of specification 20081
 * section 10.3.2. Real traffic does carry ids 4 and 5.
 */
#include <string.h>
#include "arkimeconfig.h"
#include "arkime.h"

extern ArkimeConfig_t        config;

LOCAL  int versionField;
LOCAL  int msgTypeField;
LOCAL  int msgTypeNameField;
LOCAL  int msgIdField;
LOCAL  int msgIdNameField;
LOCAL  int statusField;
LOCAL  int statusNameField;
LOCAL  int hostTypeField;
LOCAL  int errorCodeField;

#define HARTIP_PORT     5094

/* version(1) + msgType(1) + msgId(1) + status(1) + transactionId(2) + length(2) */
#define HARTIP_HDR_LEN  8

/* Session Initiate carries a host type byte and a 4 byte inactivity timer */
#define HARTIP_INIT_BODY_LEN 5

/******************************************************************************/
/* Wireshark names both 3 and 15 "Error". They are kept apart here because the
 * protocol reaches them differently, 3 from a server that understood the
 * request and 15 from one that refused to parse it, and a hunt for one
 * shouldn't drag in the other. */
LOCAL const char *hartip_msg_type_name(uint8_t msgType)
{
    switch (msgType) {
    case 0:
        return "request";
    case 1:
        return "response";
    case 2:
        return "publish";
    case 3:
        return "error";
    case 15:
        return "nak";
    default:
        return NULL;
    }
}
/******************************************************************************/
/* icsnpp-hart-ip's MessageID enum. Wireshark stops at 3 and calls it
 * "Pass Through"; the specification and this grammar both call it the token
 * passing PDU, so that name is used here. */
LOCAL const char *hartip_msg_id_name(uint8_t msgId)
{
    switch (msgId) {
    case 0:
        return "session-initiate";
    case 1:
        return "session-close";
    case 2:
        return "keep-alive";
    case 3:
        return "token-passing-pdu";
    case 4:
        return "direct-pdu";
    case 5:
        return "read-audit-log";
    default:
        return NULL;
    }
}
/******************************************************************************/
/* Status codes of specification 20081 section 10.3.2, as icsnpp-hart-ip's
 * StatusCode enum lists them. The gaps in the numbering are real. */
LOCAL const char *hartip_status_name(uint8_t status)
{
    switch (status) {
    case 0:
        return "success";
    case 2:
        return "invalid-selection";
    case 5:
        return "too-few-data-bytes";
    case 6:
        return "device-specific-command-error";
    case 8:
        return "set-to-nearest-possible-value";
    case 9:
        return "security-not-initialized";
    case 14:
        return "protocol-version-not-supported";
    case 15:
        return "all-available-sessions-in-use";
    case 16:
        return "access-restricted";
    case 30:
        return "insecure-session-already-exists";
    default:
        return NULL;
    }
}
/******************************************************************************/
LOCAL const char *hartip_error_name(uint8_t code)
{
    switch (code) {
    case 0:
        return "session-closed";
    case 1:
        return "primary-session-unavailable";
    case 2:
        return "service-unavailable";
    default:
        return NULL;
    }
}
/******************************************************************************/
/* TRUE when these 8 bytes frame a HART-IP message. A known version and the
 * length are all the framing needs. With strict set, the message type and the message
 * id must be named values as well, which is the pair of checks Wireshark makes
 * before it will dissect a packet on this port and what the classifier wants
 * before claiming a session.
 *
 * The parser asks for the loose check on purpose. Real traffic carries message
 * ids beyond the four Wireshark names, and treating one of those as a framing
 * error threw the whole session away: Malcolm's HARTIP.pcap has a connection of
 * 2588 messages where id 5 arrives early, and refusing it cost every message
 * after that point. An id without a name still records its number. */
LOCAL gboolean hartip_header(const uint8_t *data, int len, uint16_t *msgLen, gboolean strict)
{
    if (len < HARTIP_HDR_LEN)
        return FALSE;

    /* 1, or 2 for the revision of the specification that added security,
     * which is also the one the direct PDU and audit log ids come from */
    if (data[0] != 1 && data[0] != 2)
        return FALSE;

    if (strict && (hartip_msg_type_name(data[1]) == NULL || hartip_msg_id_name(data[2]) == NULL))
        return FALSE;

    *msgLen = (data[6] << 8) | data[7];

    /* The length counts the header, so it can never be smaller than one */
    return *msgLen >= HARTIP_HDR_LEN;
}
/******************************************************************************/
LOCAL void hartip_parse_msg(ArkimeSession_t *session, const uint8_t *data, int msgLen)
{
    const uint8_t msgType = data[1];
    const uint8_t msgId   = data[2];
    const uint8_t status  = data[3];

    arkime_field_int_add(versionField, session, data[0]);

    /* The number always, the name only when there is one, so a value this
     * parser doesn't know is still recorded and still searchable */
    arkime_field_int_add(msgTypeField, session, msgType);
    const char *typeName = hartip_msg_type_name(msgType);

    if (typeName)
        arkime_field_string_add(msgTypeNameField, session, typeName, -1, TRUE);

    /* Response, publish, error and NAK only come from the device */
    if (msgType == 1 || msgType == 2 || msgType == 3 || msgType == 15)
        arkime_session_confirm_protocol(session, "hartip");

    arkime_field_int_add(msgIdField, session, msgId);
    const char *idName = hartip_msg_id_name(msgId);

    if (idName)
        arkime_field_string_add(msgIdNameField, session, idName, -1, TRUE);

    /* Zero is success, which every ordinary response carries, so only a
     * status that says something is recorded */
    if (status != 0) {
        arkime_field_int_add(statusField, session, status);

        const char *statusName = hartip_status_name(status);

        if (statusName)
            arkime_field_string_add(statusNameField, session, statusName, -1, TRUE);
    }

    const uint8_t *body    = data + HARTIP_HDR_LEN;
    const int      bodyLen = msgLen - HARTIP_HDR_LEN;

    /* Error and NAK carry a one byte reason instead of a body of their own,
     * whatever the message id says, so they are checked first */
    if (msgType == 3 || msgType == 15) {
        if (bodyLen == 1) {
            const char *name = hartip_error_name(body[0]);
            if (name)
                arkime_field_string_add(errorCodeField, session, name, -1, TRUE);
        }
        return;
    }

    if (msgId == 0 && bodyLen == HARTIP_INIT_BODY_LEN) {
        /* Only the host type is worth keeping. The inactivity close timer
         * that follows it is a local timeout, not something to hunt on. */
        if (body[0] == 0)
            arkime_field_string_add(hostTypeField, session, "secondary", -1, TRUE);
        else if (body[0] == 1)
            arkime_field_string_add(hostTypeField, session, "primary", -1, TRUE);
    }
}
/******************************************************************************/
LOCAL int hartip_udp_parser(ArkimeSession_t *session, void *UNUSED(uw), const uint8_t *data, int len, int UNUSED(which))
{
    /* One datagram can hold several messages back to back */
    while (len >= HARTIP_HDR_LEN) {
        uint16_t msgLen = 0;

        if (!hartip_header(data, len, &msgLen, FALSE))
            return 0;

        if (msgLen > len)
            return 0;

        hartip_parse_msg(session, data, msgLen);

        data += msgLen;
        len  -= msgLen;
    }

    return 0;
}
/******************************************************************************/
LOCAL int hartip_tcp_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int len, int which)
{
    ArkimeParserBuf_t *buf = uw;

    if (arkime_parser_buf_add(buf, which, data, len) < 0) {
        arkime_session_add_tag(session, "hartip:message-too-long");
        return ARKIME_PARSER_UNREGISTER;
    }

    while (buf->len[which] >= HARTIP_HDR_LEN) {
        uint16_t msgLen = 0;

        if (!hartip_header(buf->buf[which], buf->len[which], &msgLen, FALSE))
            return ARKIME_PARSER_UNREGISTER;

        if (msgLen > buf->bufMax) {
            arkime_session_add_tag(session, "hartip:message-too-long");
            return ARKIME_PARSER_UNREGISTER;
        }

        if (msgLen > buf->len[which])
            return 0; /* need more data */

        hartip_parse_msg(session, buf->buf[which], msgLen);

        arkime_parser_buf_del(buf, which, msgLen);
    }

    return 0;
}
/******************************************************************************/
LOCAL void hartip_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (arkime_session_has_protocol(session, "hartip"))
        return;

    uint16_t msgLen = 0;

    if (!hartip_header(data, len, &msgLen, TRUE))
        return;

    arkime_session_add_protocol(session, "hartip");

    /* The parser runs for this packet too, classify happens first */
    if (session->ipProtocol == IPPROTO_TCP) {
        ArkimeParserBuf_t *buf = arkime_parser_buf_create();
        arkime_parsers_register(session, hartip_tcp_parser, buf, arkime_parser_buf_session_free);
    } else {
        arkime_parsers_register(session, hartip_udp_parser, NULL, NULL);
    }
}
/******************************************************************************/
void arkime_parser_init()
{
    /* Port only, which is what Wireshark does too. The header is a version
     * byte plus two small enumerations, far too weak to classify on content
     * without matching a lot of traffic that isn't HART-IP. */
    arkime_parsers_classifier_register_port("hartip", NULL, HARTIP_PORT, ARKIME_PARSERS_PORT_TCP, hartip_classify);
    arkime_parsers_classifier_register_port("hartip", NULL, HARTIP_PORT, ARKIME_PARSERS_PORT_UDP, hartip_classify);

    versionField = arkime_field_define("hartip", "integer",
                                       "hartip.version", "HART-IP Version", "hartip.version",
                                       "HART-IP protocol version, 1 or 2",
                                       ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    msgTypeField = arkime_field_define("hartip", "integer",
                                       "hartip.messageType", "HART-IP Message Type", "hartip.messageType",
                                       "HART-IP message types, 0 request, 1 response, 2 publish, 3 error, 15 NAK",
                                       ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    msgTypeNameField = arkime_field_define("hartip", "termfield",
                                           "hartip.messageTypeName", "HART-IP Message Type Name", "hartip.messageTypeName",
                                           "HART-IP message type names (request, response, publish, error, nak)",
                                           ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                           (char *)NULL);

    msgIdField = arkime_field_define("hartip", "integer",
                                     "hartip.messageId", "HART-IP Message ID", "hartip.messageId",
                                     "HART-IP message ids; an id beyond those icsnpp-hart-ip names records as a number only",
                                     ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                     (char *)NULL);

    msgIdNameField = arkime_field_define("hartip", "termfield",
                                         "hartip.messageIdName", "HART-IP Message ID Name", "hartip.messageIdName",
                                         "HART-IP message id names (session-initiate, session-close, keep-alive, token-passing-pdu, direct-pdu, read-audit-log)",
                                         ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                         (char *)NULL);

    statusField = arkime_field_define("hartip", "integer",
                                      "hartip.status", "HART-IP Status", "hartip.status",
                                      "HART-IP header status codes, only recorded when not zero",
                                      ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    statusNameField = arkime_field_define("hartip", "termfield",
                                         "hartip.statusName", "HART-IP Status Name", "hartip.statusName",
                                         "HART-IP status code names (access-restricted, all-available-sessions-in-use, insecure-session-already-exists, etc)",
                                         ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                         (char *)NULL);

    hostTypeField = arkime_field_define("hartip", "termfield",
                                        "hartip.hostType", "HART-IP Host Type", "hartip.hostType",
                                        "HART-IP host type from Session Initiate (primary, secondary)",
                                        ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                        (char *)NULL);

    errorCodeField = arkime_field_define("hartip", "termfield",
                                         "hartip.errorCode", "HART-IP Error Code", "hartip.errorCode",
                                         "HART-IP error and NAK reasons (session-closed, primary-session-unavailable, service-unavailable)",
                                         ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                         (char *)NULL);
}
