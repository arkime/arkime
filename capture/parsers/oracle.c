/* Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"

LOCAL  int userField;
LOCAL  int hostField;
LOCAL  int serviceField;
extern ArkimeConfig_t        config;

// Lots of info from https://www.pythian.com/blog/repost-oracle-protocol/

/******************************************************************************/
LOCAL char *oracle_get_item(const uint8_t *data, char *needle, int needle_len, int *len)
{
    const int cdlen = (data[24] << 8) | data[25];
    const int cdoff = (data[26] << 8) | data[27];
    const uint8_t *start = data + cdoff;

    uint8_t *item = (uint8_t *)g_strstr_len((char *)start, cdlen, (gchar *)needle);
    if (item) {
        const uint8_t *paren = (uint8_t *)g_strstr_len((char *)item, cdlen - (item - start), ")");
        if (paren) {
            *len = (paren - item) - needle_len;
            if (*len == 0)
                return NULL;

            return g_ascii_strdown((char *)item + needle_len, *len);
        }
    }
    return NULL;
}
/******************************************************************************/
// The server answers the CONNECT with an ACCEPT, REFUSE, REDIRECT or RESEND.
// TNS header: length(2) checksum(2) type(1) flags(1) header checksum(2), newer
// versions use all four leading bytes for the length.
LOCAL int oracle_parser(ArkimeSession_t *session, void *UNUSED(uw), const uint8_t *data, int len, int which)
{
    // The classifier only matches a CONNECT from 0
    if (which == 0)
        return 0;

    if (len >= 8 && data[6] == 0 && data[7] == 0 &&
        (data[4] == 2 || data[4] == 4 || data[4] == 5 || data[4] == 11)) {
        const uint32_t tnsLen = (data[2] == 0 && data[3] == 0) ? (uint32_t)(data[0] << 8 | data[1]) :
                                (data[0] == 0 && data[1] == 0) ? (uint32_t)(data[2] << 8 | data[3]) : 0;
        if (tnsLen >= 8)
            arkime_session_confirm_protocol(session, "oracle");
    }

    return ARKIME_PARSER_UNREGISTER;
}
/******************************************************************************/
LOCAL void oracle_classify(ArkimeSession_t *session, const uint8_t *data, int len, int which, void *UNUSED(uw))
{
    if (arkime_session_has_protocol(session, "oracle"))
        return;

    // Connect-data length (bytes 24-25) and offset (bytes 26-27) are both
    // big-endian 16-bit fields
    if (which != 0 || len <= 27 || len != (data[0] << 8 | data[1]) ||
        ((data[24] << 8 | data[25]) + (data[26] << 8 | data[27]) != len)) {
        return;
    }

    char *buf;
    int  blen;

    buf = oracle_get_item(data, "HOST=", 5, &blen); // Already lowercases
    if (buf && !arkime_field_string_add(hostField, session, buf, blen, FALSE)) {
        g_free(buf);
    }

    buf = oracle_get_item(data, "USER=", 5, &blen); // Already lowercases
    if (buf && !arkime_field_string_add(userField, session, buf, blen, FALSE)) {
        g_free(buf);
    }

    buf = oracle_get_item(data, "SERVICE_NAME=", 13, &blen); // Already lowercases
    if (buf && !arkime_field_string_add(serviceField, session, buf, blen, FALSE)) {
        g_free(buf);
    }

    arkime_session_add_protocol(session, "oracle");
    arkime_parsers_register(session, oracle_parser, NULL, NULL);
}
/******************************************************************************/
void arkime_parser_init()
{
    arkime_parsers_classifier_register_tcp("oracle", NULL, 2, (uint8_t *)"\x00\x00\x01\x00\x00\x00", 6, oracle_classify);

    userField = arkime_field_define("oracle", "lotermfield",
                                    "oracle.user", "User", "oracle.user",
                                    "Oracle User",
                                    ARKIME_FIELD_TYPE_STR,  ARKIME_FIELD_FLAG_LINKED_SESSIONS,
                                    "category", "user",
                                    (char *)NULL);

    hostField = arkime_field_define("oracle", "lotermfield",
                                    "oracle.host", "Oracle Host", "oracle.host",
                                    "Oracle Host",
                                    ARKIME_FIELD_TYPE_STR,  ARKIME_FIELD_FLAG_LINKED_SESSIONS,
                                    "category", "host",
                                    "aliases", "[\"host.oracle\"]",
                                    (char *)NULL);

    arkime_field_define("oracle", "lotextfield",
                        "oracle.host.tokens", "Hostname Tokens", "oracle.hostTokens",
                        "Oracle Hostname Tokens",
                        ARKIME_FIELD_TYPE_STR,  ARKIME_FIELD_FLAG_FAKE,
                        "aliases", "[\"host.oracle.tokens\"]",
                        (char *)NULL);

    serviceField = arkime_field_define("oracle", "lotermfield",
                                       "oracle.service", "Service", "oracle.service",
                                       "Oracle Service",
                                       ARKIME_FIELD_TYPE_STR,  ARKIME_FIELD_FLAG_LINKED_SESSIONS,
                                       (char *)NULL);
}

