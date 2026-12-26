/* Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"
#include <arpa/inet.h>

extern ArkimeConfig_t        config;
LOCAL  int userField;
LOCAL  int macField;
LOCAL  int endpointIpField;
LOCAL  int framedIpField;
LOCAL  int msgTypeField;
LOCAL  int nasIpField;
LOCAL  int nasPortField;

/******************************************************************************/
// Calling-Station-Id for a MAC is 12 hex digits, usually with a separator, 00-11-22-33-44-55 (RFC 3580),
// 00:11:22:33:44:55, 0011.2233.4455 or 001122-334455. The separators have to be evenly spaced, since a
// phone number can have 12 digits too. Returns FALSE when it isn't a MAC.
LOCAL gboolean radius_parse_mac(const uint8_t *value, int length, char *mac)
{
    int group;

    switch (length) {
    case 12:
        group = 12;
        break;
    case 13:
        group = 6;
        break;
    case 14:
        group = 4;
        break;
    case 17:
        group = 2;
        break;
    default:
        return FALSE;
    }

    int out = 0;
    for (int i = 0, digits = 0; i < length; i++) {
        if ((i + 1) % (group + 1) == 0) {
            if (value[i] != value[group] || (value[i] != '-' && value[i] != ':' && value[i] != '.' && value[i] != ' '))
                return FALSE;
            continue;
        }
        if (!isxdigit(value[i]))
            return FALSE;
        if (digits > 0 && digits % 2 == 0)
            mac[out++] = ':';
        mac[out++] = tolower(value[i]);
        digits++;
    }
    mac[out] = 0;
    return TRUE;
}
/******************************************************************************/
LOCAL const char *radius_code_name(uint8_t code)
{
    switch (code) {
    case 1:
        return "access-request";
    case 2:
        return "access-accept";
    case 3:
        return "access-reject";
    case 4:
        return "accounting-request";
    case 5:
        return "accounting-response";
    case 11:
        return "access-challenge";
    case 12:
        return "status-server";
    case 13:
        return "status-client";
    case 40:
        return "disconnect-request";
    case 41:
        return "disconnect-ack";
    case 42:
        return "disconnect-nak";
    case 43:
        return "coa-request";
    case 44:
        return "coa-ack";
    case 45:
        return "coa-nak";
    default:
        return NULL;
    }
}
/******************************************************************************/
LOCAL int radius_udp_parser(ArkimeSession_t *session, void *UNUSED(uw), const uint8_t *data, int len, int UNUSED(which))
{
    BSB bsb;

    // Attributes end at the RADIUS Length field; anything beyond is padding
    if (len >= 4)
        len = MIN(len, (data[2] << 8) | data[3]);

    BSB_INIT(bsb, data, len);

    if (len >= 1) {
        const char *name = radius_code_name(data[0]);
        if (name)
            arkime_field_string_add(msgTypeField, session, name, -1, TRUE);
    }

    // Accept, Reject, Accounting-Response, Challenge and the Disconnect/CoA ACK/NAK replies
    if (len >= 20) {
        switch (data[0]) {
        case 2:
        case 3:
        case 5:
        case 11:
        case 41:
        case 42:
        case 44:
        case 45:
            arkime_session_confirm_protocol(session, "radius");
            break;
        }
    }

    BSB_IMPORT_skip(bsb, 20);

    uint8_t type = 0, length = 0;
    uint8_t *value;
    char str[256];
    struct in_addr in;

    while (BSB_REMAINING(bsb) > 2) {
        BSB_IMPORT_u08(bsb, type);
        BSB_IMPORT_u08(bsb, length);
        if (length < 2)
            break;
        length -= 2; // length includes the type/length
        BSB_IMPORT_ptr(bsb, value, length);
        if (BSB_IS_ERROR(bsb)) {
            break;
        }
        switch (type) {
        case 1:
            arkime_field_string_add(userField, session, (char *)value, length, TRUE);
            break;
        case 4:
            if (length == 4) {
                memcpy(&in.s_addr, value, 4);
                arkime_field_ip4_add(nasIpField, session, in.s_addr);
            }
            break;
        case 5:
            if (length == 4) {
                uint32_t port = ((uint32_t)value[0] << 24) | ((uint32_t)value[1] << 16) |
                                ((uint32_t)value[2] << 8) | (uint32_t)value[3];
                arkime_field_int_add(nasPortField, session, port);
            }
            break;
        case 8:
            if (length == 4) {
                memcpy(&in.s_addr, value, 4);
                arkime_field_ip4_add(framedIpField, session, in.s_addr);
            }
            break;
        case 31:
            if (radius_parse_mac(value, length, str))
                arkime_field_string_add(macField, session, str, 17, TRUE);
            break;
        case 66:
            memcpy(str, value, length);
            str[length] = 0;
            arkime_field_ip_add_str(endpointIpField, session, str);
            break;
        }
    }
    return 0;
}
/******************************************************************************/
LOCAL void radius_udp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    // RFC 2865 3: octets beyond the Length field are padding; only require
    // that the datagram holds at least Length bytes
    if (len < 20 || len < ((data[2] << 8) | data[3])) {
        return;
    }

    if ((session->port1 >= 1812 && session->port1 <= 1813) ||
        (session->port1 >= 1645 && session->port1 <= 1646) ||
        (session->port2 >= 1812 && session->port2 <= 1813) ||
        (session->port2 >= 1645 && session->port2 <= 1646) ||
        session->port1 == 3799 || session->port2 == 3799) {
        arkime_parsers_register(session, radius_udp_parser, 0, 0);
        arkime_session_add_protocol(session, "radius");
    }
}
/******************************************************************************/
void arkime_parser_init()
{
    userField = arkime_field_define("radius", "termfield",
                                    "radius.user", "User", "radius.user",
                                    "RADIUS user",
                                    ARKIME_FIELD_TYPE_STR_GHASH,  0,
                                    "category", "user",
                                    (char *)NULL);

    macField = arkime_field_define("radius", "lotermfield",
                                   "radius.mac", "MAC", "radius.mac",
                                   "RADIUS MAC",
                                   ARKIME_FIELD_TYPE_STR_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                   (char *)NULL);

    endpointIpField = arkime_field_define("radius", "ip",
                                          "radius.endpoint-ip", "Endpoint IP", "radius.endpointIp",
                                          "RADIUS endpoint IP addresses for session",
                                          ARKIME_FIELD_TYPE_IP_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                          (char *)NULL);

    framedIpField = arkime_field_define("radius", "ip",
                                        "radius.framed-ip", "Framed IP", "radius.framedIp",
                                        "RADIUS framed IP addresses for session",
                                        ARKIME_FIELD_TYPE_IP_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                        (char *)NULL);

    msgTypeField = arkime_field_define("radius", "lotermfield",
                                       "radius.msgType", "Msg Type", "radius.msgType",
                                       "RADIUS message type",
                                       ARKIME_FIELD_TYPE_STR_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    nasIpField = arkime_field_define("radius", "ip",
                                     "radius.nasIp", "NAS IP", "radius.nasIp",
                                     "RADIUS NAS IP address",
                                     ARKIME_FIELD_TYPE_IP_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                     (char *)NULL);

    nasPortField = arkime_field_define("radius", "integer",
                                       "radius.nasPort", "NAS Port", "radius.nasPort",
                                       "RADIUS NAS port",
                                       ARKIME_FIELD_TYPE_INT_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);


    arkime_parsers_classifier_register_udp("radius", NULL, 0, (const uint8_t *)"\x01", 1, radius_udp_classify);
    arkime_parsers_classifier_register_udp("radius", NULL, 0, (const uint8_t *)"\x02", 1, radius_udp_classify);
    arkime_parsers_classifier_register_udp("radius", NULL, 0, (const uint8_t *)"\x03", 1, radius_udp_classify);
    arkime_parsers_classifier_register_udp("radius", NULL, 0, (const uint8_t *)"\x04", 1, radius_udp_classify);
    arkime_parsers_classifier_register_udp("radius", NULL, 0, (const uint8_t *)"\x05", 1, radius_udp_classify);
    // Access-Challenge, Status-Server/Client, and the RFC 5176 Disconnect and CoA codes
    static const uint8_t moreCodes[] = {11, 12, 13, 40, 41, 42, 43, 44, 45};
    for (int i = 0; i < (int)sizeof(moreCodes); i++)
        arkime_parsers_classifier_register_udp("radius", NULL, 0, moreCodes + i, 1, radius_udp_classify);
}
