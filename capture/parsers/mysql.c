/* Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"

typedef struct {
    char      ssl;
} Info_t;

LOCAL  int userField;
LOCAL  int versionField;

extern ArkimeConfig_t        config;

/******************************************************************************/
LOCAL int mysql_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int len, int which)
{
    Info_t *info = uw;
    if (which != 0) {
        return 0;
    }

    if (info->ssl) {
        arkime_parsers_classify_tcp(session, data, len, which);
        arkime_parsers_unregister(session, info);
        return 0;
    }

    // Connection attributes can make a login longer than 255 bytes, but not 64K
    if ((len < 35 && len != 8) || data[2] != 0 || data[3] > 2) {
        arkime_parsers_unregister(session, info);
        return 0;
    }

    // MySQL framing: 3-byte little-endian payload length + 1 byte sequence id
    int mysqlLen = (uint32_t)data[0] | ((uint32_t)data[1] << 8) | ((uint32_t)data[2] << 16);
    if (mysqlLen < 32 || 4 + mysqlLen > len) {
        arkime_parsers_unregister(session, info);
        return 0;
    }

    const uint8_t *ptr = (uint8_t *)data + 36;
    const uint8_t *end = (uint8_t *)data + 4 + mysqlLen;

    while (ptr < end) {
        if (*ptr == 0)
            break;
        if (!isprint(*ptr)) {
            arkime_parsers_unregister(session, info);
            return 0;
        }
        ptr++;
    }

    if (ptr > data + 36) {
        arkime_field_string_add_lower(userField, session, (char *)data + 36, ptr - (data + 36));
    }

    if (data[5] & 0x08) { //CLIENT_SSL, the TLS handshake follows this SSLRequest
        arkime_session_add_tag(session, "mysql:starttls");
        info->ssl = 1;
    } else {
        arkime_parsers_unregister(session, info);
    }
    return 0;
}
/******************************************************************************/
LOCAL void mysql_free(ArkimeSession_t UNUSED(*session), void *uw)
{
    Info_t *info = uw;

    ARKIME_TYPE_FREE(Info_t, info);
}
/******************************************************************************/
LOCAL void mysql_classify(ArkimeSession_t *session, const uint8_t *data, int len, int which, void *UNUSED(uw))
{
    if (which != 1)
        return;

    if (arkime_session_has_protocol(session, "mysql"))
        return;

    // The handshake must fit in the packet, its length is data[0] since the
    // classifier matched zeros in the next two bytes
    if (data[0] < 30 || 4 + data[0] > len || !isdigit(data[5]))
        return;

    const uint8_t *ptr = (uint8_t *)data + 5;
    const uint8_t *end = (uint8_t *)data + 4 + data[0];

    while (ptr < end) {
        if (*ptr == 0)
            break;
        if (!isprint(*ptr)) {
            return;
        }
        ptr++;
    }

    if (ptr == end || ptr == data + 5) {
        return;
    }

    // A server handshake is enough to call it MySQL, the client may never log in
    arkime_session_confirm_protocol(session, "mysql");
    arkime_field_string_add(versionField, session, (const char *)data + 5, ptr - (data + 5), TRUE);

    Info_t *info = ARKIME_TYPE_ALLOC0(Info_t);
    arkime_parsers_register(session, mysql_parser, info, mysql_free);
}
/******************************************************************************/
// A server that refuses the client sends an error packet instead of the
// handshake, 1129 host blocked or 1130 host not allowed, followed by "Host '"
LOCAL void mysql_error_classify(ArkimeSession_t *session, const uint8_t *data, int len, int which, void *UNUSED(uw))
{
    if (which != 1 || len < 13 || 4 + data[0] > len)
        return;

    arkime_session_confirm_protocol(session, "mysql");
}
/******************************************************************************/
void arkime_parser_init()
{
    arkime_parsers_classifier_register_tcp("mysql", NULL, 1, (uint8_t *)"\x00\x00\x00\x0a", 4, mysql_classify);
    arkime_parsers_classifier_register_tcp("mysql", NULL, 1, (uint8_t *)"\x00\x00\x00\xff\x69\x04Host '", 12, mysql_error_classify);
    arkime_parsers_classifier_register_tcp("mysql", NULL, 1, (uint8_t *)"\x00\x00\x00\xff\x6a\x04Host '", 12, mysql_error_classify);

    userField = arkime_field_define("mysql", "lotermfield",
                                    "mysql.user", "User", "mysql.user",
                                    "MySQL user name",
                                    ARKIME_FIELD_TYPE_STR,  ARKIME_FIELD_FLAG_LINKED_SESSIONS,
                                    "category", "user",
                                    (char *)NULL);

    versionField = arkime_field_define("mysql", "termfield",
                                       "mysql.ver", "Version", "mysql.version",
                                       "MySQL server version string",
                                       ARKIME_FIELD_TYPE_STR,  ARKIME_FIELD_FLAG_LINKED_SESSIONS,
                                       (char *)NULL);
}
