/* Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"

extern ArkimeConfig_t        config;

typedef struct {
    int       which;
    uint8_t   ssl;          // 1 client sent SSLRequest, 2 server answered 'S'
    uint8_t   startup;      // client sent a startup message, waiting for the server's answer
} Info_t;

LOCAL  int userField;
LOCAL  int dbField;
LOCAL  int appField;

/******************************************************************************/
// The server answers a startup message with an Authentication request 'R', an
// ErrorResponse 'E' or a NegotiateProtocolVersion 'v'
LOCAL gboolean postgresql_server_reply(const uint8_t *data, int len)
{
    BSB bsb;
    BSB_INIT(bsb, data, len);

    uint8_t type = 0;
    uint32_t mlen = 0;
    BSB_IMPORT_u08(bsb, type);
    BSB_IMPORT_u32(bsb, mlen);
    if (BSB_IS_ERROR(bsb) || mlen < 4)
        return FALSE;

    switch (type) {
    case 'R': {
        uint32_t auth = 0xffffffff;
        BSB_IMPORT_u32(bsb, auth);
        return BSB_NOT_ERROR(bsb) && mlen >= 8 && auth <= 12;
    }
    case 'E':
        return mlen > 5 && BSB_REMAINING(bsb) > 0 && isalpha(*BSB_WORK_PTR(bsb));
    case 'v':
        return mlen >= 12;
    }
    return FALSE;
}
/******************************************************************************/
LOCAL int postgresql_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int len, int which)
{
    Info_t *info = uw;

    // The server answers an SSLRequest with a single byte, 'S' to start TLS or
    // 'N' to carry on in the clear with the startup message
    if (which != info->which) {
        if (info->ssl == 1 && len >= 1) {
            info->ssl = (data[0] == 'S') ? 2 : 0;
            if (len == 1 && (data[0] == 'S' || data[0] == 'N'))
                arkime_session_confirm_protocol(session, "postgresql");
        } else if (info->startup) {
            if (postgresql_server_reply(data, len))
                arkime_session_confirm_protocol(session, "postgresql");
            return ARKIME_PARSER_UNREGISTER;
        }
        return 0;
    }

    // The client only sends more after the server has answered the startup
    if (info->startup)
        return ARKIME_PARSER_UNREGISTER;

    // After an accepted SSLRequest the next client bytes are the TLS handshake,
    // hand them to the classifiers so the TLS parser takes over
    if (info->ssl == 2) {
        arkime_parsers_classify_tcp(session, data, len, which);
        return ARKIME_PARSER_UNREGISTER;
    }

    if (len == 8 && memcmp(data, "\x00\x00\x00\x08\x04\xd2\x16\x2f", 8) == 0) {
        arkime_session_add_protocol(session, "postgresql");
        arkime_session_add_tag(session, "postgresql:starttls");
        info->ssl = 1;
        return 0;
    }

    BSB bsb;

    BSB_INIT(bsb, data, len);

    int plen = 0;
    BSB_IMPORT_u32(bsb, plen);
    if (plen > len || plen < 16) {
        goto cleanup;
    }

    // Constrain BSB to declared message length
    BSB_INIT(bsb, data + 4, plen - 4);

    uint32_t version = 0;
    BSB_IMPORT_u32(bsb, version);
    if (version >> 16 != 3) {
        goto cleanup;
    }

    while (BSB_NOT_ERROR(bsb) && BSB_REMAINING(bsb) > 1 && *(BSB_WORK_PTR(bsb)) != 0) {
        char *key = (char *)BSB_WORK_PTR(bsb);
        int klen = strnlen(key, BSB_REMAINING(bsb));
        BSB_IMPORT_skip(bsb, klen + 1);

        if (BSB_IS_ERROR(bsb))
            break;

        char *value = (char *)BSB_WORK_PTR(bsb);
        int vlen = strnlen(value, BSB_REMAINING(bsb));
        BSB_IMPORT_skip(bsb, vlen + 1);

        if (BSB_IS_ERROR(bsb))
            break;

        if (strcmp(key, "user") == 0) {
            arkime_field_string_add(userField, session, value, vlen, TRUE);
            arkime_session_add_protocol(session, "postgresql");
        } else if (strcmp(key, "database") == 0)
            arkime_field_string_add(dbField, session, value, vlen, TRUE);
        else if (strcmp(key, "application_name") == 0)
            arkime_field_string_add(appField, session, value, vlen, TRUE);
    }

    if (BSB_NOT_ERROR(bsb)) {
        info->startup = 1;
        return 0;
    }

cleanup:
    arkime_parsers_unregister(session, info);
    return 0;
}
/******************************************************************************/
LOCAL void postgresql_free(ArkimeSession_t UNUSED(*session), void *uw)
{
    Info_t *info = uw;

    ARKIME_TYPE_FREE(Info_t, info);
}
/******************************************************************************/
LOCAL void postgresql_classify(ArkimeSession_t *session, const uint8_t *data, int len, int which, void *UNUSED(uw))
{
    if (arkime_session_has_protocol(session, "postgresql"))
        return;

    if (len == 8 && memcmp(data + 3, "\x08\x04\xd2\x16\x2f", 5) == 0) {
        Info_t *info = ARKIME_TYPE_ALLOC0(Info_t);
        info->which = which;
        arkime_parsers_register(session, postgresql_parser, info, postgresql_free);
        return;
    }

    if (len > 8 && data[4] == 0 && data[5] == 3 && data[6] == 0) {
        uint32_t plen = (data[0] << 24) | (data[1] << 16) | (data[2] << 8) | data[3];
        if (plen >= 16 && plen <= (uint32_t)len) {
            Info_t *info = ARKIME_TYPE_ALLOC0(Info_t);
            info->which = which;
            arkime_parsers_register(session, postgresql_parser, info, postgresql_free);
        }
    }
}
/******************************************************************************/
void arkime_parser_init()
{
    arkime_parsers_classifier_register_tcp("postgresql", NULL, 0, (uint8_t *)"\x00\x00\x00", 3, postgresql_classify);

    userField = arkime_field_define("postgresql", "termfield",
                                    "postgresql.user", "User", "postgresql.user",
                                    "PostgreSQL user name",
                                    ARKIME_FIELD_TYPE_STR,  ARKIME_FIELD_FLAG_LINKED_SESSIONS,
                                    "category", "user",
                                    (char *)NULL);

    dbField = arkime_field_define("postgresql", "termfield",
                                  "postgresql.db", "Database", "postgresql.db",
                                  "PostgreSQL database",
                                  ARKIME_FIELD_TYPE_STR,  ARKIME_FIELD_FLAG_LINKED_SESSIONS,
                                  (char *)NULL);

    appField = arkime_field_define("postgresql", "termfield",
                                   "postgresql.app", "Application", "postgresql.app",
                                   "PostgreSQL application",
                                   ARKIME_FIELD_TYPE_STR,  ARKIME_FIELD_FLAG_LINKED_SESSIONS,
                                   (char *)NULL);
}
