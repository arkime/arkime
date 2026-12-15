/* Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"

extern ArkimeConfig_t        config;

typedef struct {
    int     ircState;
    int     startTls;     // 1 client sent STARTTLS, 2 server said 670
    uint8_t serverWhich;
    uint8_t confirmed;
} IRCInfo_t;

LOCAL  int channelsField;
LOCAL  int nickField;

/******************************************************************************/
// Returns 670, go ahead, or 691, failed, when data has a server line with one
// of the numerics that answer STARTTLS, otherwise 0. The numeric is the second
// word of a line that starts with a prefix, so the same digits in the text of
// a NOTICE or the MOTD don't count.
LOCAL int irc_starttls_numeric(const uint8_t *data, int len)
{
    const uint8_t *end = data + len;

    while (data < end) {
        const uint8_t *nl = memchr(data, '\n', end - data);
        const uint8_t *lineEnd = nl ? nl : end;

        if (*data == ':') {
            const uint8_t *sp = memchr(data, ' ', lineEnd - data);
            if (sp && lineEnd - sp >= 5 && sp[4] == ' ') {
                if (memcmp(sp + 1, "670", 3) == 0)
                    return 670;
                if (memcmp(sp + 1, "691", 3) == 0)
                    return 691;
            }
        }

        if (!nl)
            break;
        data = nl + 1;
    }
    return 0;
}
/******************************************************************************/
// Whether data starts with a line only a server sends, a prefixed numeric reply or a NOTICE
LOCAL gboolean irc_server_line(const uint8_t *data, int len)
{
    if (len >= 11 && memcmp(data, "NOTICE AUTH", 11) == 0)
        return TRUE;
    if (len < 6 || data[0] != ':')
        return FALSE;

    const uint8_t *end = data + len;
    const uint8_t *sp = memchr(data, ' ', len);
    if (!sp || end - sp < 5)
        return FALSE;
    if (isdigit(sp[1]) && isdigit(sp[2]) && isdigit(sp[3]) && sp[4] == ' ')
        return TRUE;
    return end - sp >= 8 && memcmp(sp, " NOTICE ", 8) == 0;
}
/******************************************************************************/
LOCAL int irc_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int remaining, int which)
{
    IRCInfo_t *irc = uw;

    // After an accepted STARTTLS the TLS handshake follows, hand it to the
    // classifiers so the TLS parser takes over
    if (irc->startTls == 2 && arkime_parsers_classify_starttls(session, data, remaining, which))
        return ARKIME_PARSER_UNREGISTER;

    if (which == irc->serverWhich) {
        if (!irc->confirmed && irc_server_line(data, remaining)) {
            irc->confirmed = 1;
            arkime_session_confirm_protocol(session, "irc");
        }

        // The server answers STARTTLS with numeric 670 to go ahead or 691 if it failed
        if (irc->startTls == 1) {
            const int numeric = irc_starttls_numeric(data, remaining);
            if (numeric == 670)
                irc->startTls = 2;
            else if (numeric == 691)
                irc->startTls = 0;
        }
        return 0;
    }

    BSB bsb;

    BSB_INIT(bsb, data, remaining);

    while (BSB_REMAINING(bsb)) {
        if (irc->ircState & 0x1) {
            int pos = 0;
            BSB_memchr(bsb, '\n', pos);

            // pos is the offset of '\n', or -1 if not found in this packet.
            if (pos >= 0) {
                irc->ircState &= ~ 0x1;
                BSB_IMPORT_skip(bsb, pos + 1);
                while (BSB_REMAINING(bsb) > 0 && BSB_PEEK(bsb) == 0) { // Some irc clients have 0's after new lines
                    BSB_IMPORT_skip(bsb, 1);
                }
            } else {
                return 0;
            }
        }

        if (BSB_REMAINING(bsb) > 6 && BSB_memcmp("JOIN ", bsb, 5) == 0) {
            BSB_IMPORT_skip(bsb, 5);
            uint8_t *start = BSB_WORK_PTR(bsb);
            while (BSB_REMAINING(bsb) > 0 && BSB_PEEK(bsb) != ' ' && BSB_PEEK(bsb) != '\r' && BSB_PEEK(bsb) != '\n') {
                BSB_IMPORT_skip(bsb, 1);
            }
            const uint8_t *end = BSB_WORK_PTR(bsb);

            if (!BSB_IS_ERROR(bsb) && start != end) {
                arkime_field_string_add(channelsField, session, (char *)start, end - start, TRUE);
            }
        }

        // IRCv3 STARTTLS, commands are case insensitive
        if (BSB_REMAINING(bsb) >= 9 && strncasecmp((const char *)BSB_WORK_PTR(bsb), "STARTTLS", 8) == 0 &&
            (BSB_WORK_PTR(bsb)[8] == '\r' || BSB_WORK_PTR(bsb)[8] == '\n')) {
            arkime_session_add_tag(session, "irc:starttls");
            irc->startTls = 1;
        }

        if (BSB_REMAINING(bsb) > 6 && BSB_memcmp("NICK ", bsb, 5) == 0) {
            BSB_IMPORT_skip(bsb, 5);
            uint8_t *start = BSB_WORK_PTR(bsb);
            while (BSB_REMAINING(bsb) > 0 && BSB_PEEK(bsb) != ' ' && BSB_PEEK(bsb) != '\r' && BSB_PEEK(bsb) != '\n') {
                BSB_IMPORT_skip(bsb, 1);
            }
            const uint8_t *end = BSB_WORK_PTR(bsb);

            if (!BSB_IS_ERROR(bsb) && start != end) {
                arkime_field_string_add(nickField, session, (char *)start, end - start, TRUE);
            }
        }

        if (BSB_REMAINING(bsb) > 0) {
            irc->ircState |=  0x1;
        }
    }

    return 0;
}
/******************************************************************************/
LOCAL void irc_free(ArkimeSession_t UNUSED(*session), void *uw)
{
    IRCInfo_t            *irc          = uw;

    ARKIME_TYPE_FREE(IRCInfo_t, irc);
}
/******************************************************************************/
LOCAL void irc_classify(ArkimeSession_t *session, const uint8_t *data, int len, int which, void *UNUSED(uw))
{
    if (len < 8)
        return;

    // A client can open with STARTTLS, which no classifier matches since NNTP
    // clients send the same line, so the server's first line is then the first
    // IRC seen. That can be its answer, numeric 670, go ahead, or 691, failed,
    // or a NOTICE with the answer still to come.
    const gboolean startTls = data[0] == ':' && session->firstBytesLen[(which + 1) % 2] == 8 &&
                              strncasecmp(session->firstBytes[(which + 1) % 2], "STARTTLS", 8) == 0;

    if (data[0] == ':' && !arkime_memstr((char *)data, len, " NOTICE ", 8) &&
        !(startTls && irc_starttls_numeric(data, len)))
        return;

    //If a USER packet must have NICK or +iw with it so we don't pick up FTP
    if (data[0] == 'U' && !arkime_memstr((char *)data, len, "\nNICK ", 6) && !arkime_memstr((char *)data, len, " +iw ", 5)) {
        return;
    }

    if (arkime_session_has_protocol(session, "irc"))
        return;

    arkime_session_add_protocol(session, "irc");

    IRCInfo_t            *irc          = ARKIME_TYPE_ALLOC0(IRCInfo_t);

    // A prefixed line or NOTICE AUTH comes from the server, everything else
    // matched is a client command. Without the TCP handshake the server can
    // be either direction.
    const gboolean fromServer = data[0] == ':' || (len >= 11 && memcmp(data, "NOTICE AUTH", 11) == 0);
    irc->serverWhich = fromServer ? which : (which + 1) % 2;

    // The parser wasn't there for the client's STARTTLS, the server's answer
    // goes through it, with this data or later
    if (startTls) {
        arkime_session_add_tag(session, "irc:starttls");
        irc->startTls = 1;
    }

    arkime_parsers_register(session, irc_parser, irc, irc_free);
}
/******************************************************************************/
void arkime_parser_init()
{
    nickField = arkime_field_define("irc", "termfield",
                                    "irc.nick", "Nickname", "irc.nick",
                                    "Nicknames set",
                                    ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                    "category", "user",
                                    (char *)NULL);

    channelsField = arkime_field_define("irc", "termfield",
                                        "irc.channel", "Channel", "irc.channel",
                                        "Channels joined",
                                        ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                        (char *)NULL);

    arkime_parsers_classifier_register_tcp("irc", NULL, 0, (uint8_t *)":", 1, irc_classify);
    arkime_parsers_classifier_register_tcp("irc", NULL, 0, (uint8_t *)"NOTICE AUTH", 11, irc_classify);
    arkime_parsers_classifier_register_tcp("irc", NULL, 0, (uint8_t *)"NICK ", 5, irc_classify);
    arkime_parsers_classifier_register_tcp("irc", NULL, 0, (uint8_t *)"USER ", 5, irc_classify);
    arkime_parsers_classifier_register_tcp("irc", NULL, 0, (uint8_t *)"CAP REQ ", 8, irc_classify);
    arkime_parsers_classifier_register_tcp("irc", NULL, 0, (uint8_t *)"CAP LS", 6, irc_classify);
    arkime_parsers_classifier_register_tcp("irc", NULL, 0, (uint8_t *)"PRIVMSG ", 8, irc_classify);
}

