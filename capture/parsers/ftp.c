/* Copyright 2026 Andy Wick. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Basic FTP parser - extracts user, password, commands, filenames, response codes, banner
 */
#include "arkime.h"

extern ArkimeConfig_t   config;

LOCAL  int userField;
LOCAL  int commandField;
LOCAL  int filenameField;
LOCAL  int responseCodeField;
LOCAL  int responseMsgField;
LOCAL  int bannerField;

#define FTP_LINE_MAX 4096

typedef struct {
    GString  *line[2];
    uint8_t   serverWhich;
    uint8_t   sawBanner;
    uint8_t   sawCommand;
    uint8_t   startTls;     // 1 client sent AUTH TLS/SSL, 2 server said 234
    uint8_t   sawHelo;      // client opened with HELO/EHLO/LHLO, 1 waiting for the server, 2 it was rejected
    uint8_t   skipLine[2];  // dropping the rest of a line that was too long
} FTPInfo_t;

/******************************************************************************/
LOCAL int ftp_process_client_line(FTPInfo_t *ftp, ArkimeSession_t *session, const char *line, int len)
{
    while (len > 0 && (*line == ' ' || *line == '\t')) {
        line++;
        len--;
    }
    if (len < 3)
        return 0;

    const char *space = memchr(line, ' ', len);
    int cmdLen = space ? (int)(space - line) : len;
    if (cmdLen < 3 || cmdLen > 8)
        return 0;

    char cmd[16];
    int i;
    for (i = 0; i < cmdLen; i++) {
        if (!isalpha((uint8_t)line[i]))
            return 0;
        cmd[i] = toupper((uint8_t)line[i]);
    }
    cmd[cmdLen] = 0;

    // Could be SMTP that was classified as FTP, only before any FTP command,
    // the server's reply decides
    if (!ftp->sawCommand && (strcmp(cmd, "HELO") == 0 || strcmp(cmd, "EHLO") == 0 || strcmp(cmd, "LHLO") == 0)) {
        ftp->sawHelo = 1;
        return 0;
    }

    ftp->sawCommand = 1;

    const char *arg = space ? space + 1 : NULL;
    int argLen = space ? (len - cmdLen - 1) : 0;
    while (argLen > 0 && (*arg == ' ' || *arg == '\t')) {
        arg++;
        argLen--;
    }
    while (argLen > 0 && (arg[argLen - 1] == '\r' || arg[argLen - 1] == ' ' || arg[argLen - 1] == '\t')) {
        argLen--;
    }

    arkime_field_string_add(commandField, session, cmd, cmdLen, TRUE);

    if (argLen <= 0)
        return 0;

    // AUTH TLS, AUTH SSL, AUTH TLS-C and AUTH TLS-P (RFC 4217), the TLS
    // handshake starts after the server's 234
    if (strcmp(cmd, "AUTH") == 0 && argLen >= 3 &&
        (strncasecmp(arg, "TLS", 3) == 0 || strncasecmp(arg, "SSL", 3) == 0)) {
        arkime_session_add_tag(session, "ftp:starttls");
        ftp->startTls = 1;
        return 0;
    }

    if (strcmp(cmd, "USER") == 0) {
        arkime_field_string_add_lower(userField, session, arg, argLen);
    } else if (strcmp(cmd, "PASS") == 0) {
        arkime_session_add_tag(session, "ftp:password");
    } else if (strcmp(cmd, "RETR") == 0 || strcmp(cmd, "STOR") == 0 ||
               strcmp(cmd, "STOU") == 0 || strcmp(cmd, "APPE") == 0 ||
               strcmp(cmd, "DELE") == 0 || strcmp(cmd, "RNFR") == 0 ||
               strcmp(cmd, "RNTO") == 0 || strcmp(cmd, "MKD")  == 0 ||
               strcmp(cmd, "RMD")  == 0 || strcmp(cmd, "SIZE") == 0 ||
               strcmp(cmd, "MDTM") == 0) {
        arkime_field_string_add(filenameField, session, arg, argLen, TRUE);
    }
    return 0;
}
/******************************************************************************/
// Returns 1 when the server shows this is SMTP after all
LOCAL int ftp_process_server_line(FTPInfo_t *ftp, ArkimeSession_t *session, const char *line, int len)
{
    if (len < 4)
        return 0;
    if (!isdigit((uint8_t)line[0]) || !isdigit((uint8_t)line[1]) || !isdigit((uint8_t)line[2]))
        return 0;

    int code = (line[0] - '0') * 100 + (line[1] - '0') * 10 + (line[2] - '0');

    // SMTP accepts HELO with 250, or rejects it with an enhanced status code
    // (RFC 3463) right after the reply code, an FTP server rejects it plainly
    if (ftp->sawHelo == 1 && code != 220) {
        if (code == 250 || (len >= 9 && line[4] == line[0] && line[5] == '.' && isdigit((uint8_t)line[6])))
            return 1;
        ftp->sawHelo = 2;
    } else if (ftp->sawHelo == 2 && (code == 230 || code == 331)) {
        // An FTP login reply, SMTP has neither, the smtp classifier took the HELO
        arkime_session_rm_protocol(session, "smtp");
        ftp->sawHelo = 0;
    }
    arkime_field_int_add(responseCodeField, session, code);

    if (ftp->sawHelo != 1 && line[0] >= '1' && line[0] <= '5' && (line[3] == ' ' || line[3] == '-'))
        arkime_session_confirm_protocol(session, "ftp");

    // Only AUTH is answered with 234, so the reply to an earlier pipelined
    // command, or a banner that turns up late, doesn't decide it
    if (ftp->startTls == 1 && line[3] == ' ' && code == 234)
        ftp->startTls = 2;

    // Final reply text, skipping the per transfer 150/226 chatter
    if (line[3] == ' ' && len > 4 && code != 150 && code != 226)
        arkime_field_string_add(responseMsgField, session, line, MIN(len, 128), TRUE);

    if (!ftp->sawBanner && code == 220) {
        const char *msg = line + 4;
        int msgLen = len - 4;
        while (msgLen > 0 && (*msg == '-' || *msg == ' ' || *msg == '\t')) {
            msg++;
            msgLen--;
        }
        while (msgLen > 0 && (msg[msgLen - 1] == '\r' || msg[msgLen - 1] == ' ' || msg[msgLen - 1] == '\t' || msg[msgLen - 1] == '-')) {
            msgLen--;
        }
        if (msgLen > 0) {
            arkime_field_string_add(bannerField, session, msg, msgLen, TRUE);
            ftp->sawBanner = 1;
        }
    }
    return 0;
}
/******************************************************************************/
LOCAL int ftp_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int remaining, int which)
{
    FTPInfo_t *ftp = uw;
    GString *buf = ftp->line[which];
    int isServer = (which == ftp->serverWhich);

    // After an accepted AUTH TLS the TLS handshake follows, hand it to the
    // classifiers so the TLS parser takes over
    if (ftp->startTls == 2 && arkime_parsers_classify_starttls(session, data, remaining, which))
        return ARKIME_PARSER_UNREGISTER;

    while (remaining > 0) {
        const uint8_t *lineEnd = memchr(data, '\n', remaining);
        int chunkLen = lineEnd ? lineEnd - data : remaining;

        // A line too long to be FTP is dropped up to its newline
        if (ftp->skipLine[which] || buf->len + chunkLen > FTP_LINE_MAX) {
            if (!ftp->skipLine[which]) {
                arkime_session_add_tag(session, "ftp:line-too-long");
                g_string_truncate(buf, 0);
            }
            ftp->skipLine[which] = !lineEnd;
            if (!lineEnd)
                return 0;
            remaining -= chunkLen + 1;
            data = lineEnd + 1;
            continue;
        }

        g_string_append_len(buf, (const char *)data, chunkLen);
        if (!lineEnd)
            return 0;

        int lineLen = buf->len;
        if (lineLen > 0 && buf->str[lineLen - 1] == '\r')
            lineLen--;

        if (lineLen > 0) {
            int smtp = isServer ? ftp_process_server_line(ftp, session, buf->str, lineLen)
                       : ftp_process_client_line(ftp, session, buf->str, lineLen);
            if (smtp) {
                arkime_field_free_one(session, bannerField);
                arkime_field_free_one(session, commandField);
                arkime_field_free_one(session, filenameField);
                arkime_field_free_one(session, responseCodeField);
                arkime_field_free_one(session, responseMsgField);
                arkime_session_rm_protocol(session, "ftp");
                g_string_truncate(buf, 0);
                return ARKIME_PARSER_UNREGISTER;
            }
        }

        g_string_truncate(buf, 0);

        remaining -= chunkLen + 1;
        data = lineEnd + 1;
    }

    return 0;
}
/******************************************************************************/
LOCAL void ftp_free(ArkimeSession_t UNUSED(*session), void *uw)
{
    FTPInfo_t *ftp = uw;
    g_string_free(ftp->line[0], TRUE);
    g_string_free(ftp->line[1], TRUE);
    ARKIME_TYPE_FREE(FTPInfo_t, ftp);
}
/******************************************************************************/
LOCAL void ftp_register(ArkimeSession_t *session, int serverWhich)
{
    arkime_session_add_protocol(session, "ftp");

    FTPInfo_t *ftp = ARKIME_TYPE_ALLOC0(FTPInfo_t);
    ftp->line[0] = g_string_sized_new(128);
    ftp->line[1] = g_string_sized_new(128);
    ftp->serverWhich = serverWhich;

    arkime_parsers_register(session, ftp_parser, ftp, ftp_free);
}
/******************************************************************************/
// Whether a banner has the 4 letter word, in any case and with or without a leading e, as a
// word of its own, the same check smtp.c makes. Inside a host name doesn't count, an FTP
// server can be named after a mail one
LOCAL gboolean ftp_banner_word(const uint8_t *data, int len, const char *word)
{
    for (int i = 0; i + 4 <= len; i++) {
        if (strncasecmp((const char *)data + i, word, 4) != 0)
            continue;

        int start = i;
        if (start > 0 && tolower(data[start - 1]) == 'e')
            start--;

        if ((start == 0 || isspace(data[start - 1])) && (i + 4 == len || isspace(data[i + 4])))
            return TRUE;
    }
    return FALSE;
}
/******************************************************************************/
LOCAL void ftp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int which, void *UNUSED(uw))
{
    if (arkime_session_has_protocol(session, "ftp"))
        return;

    // A 220 banner on the mail ports is SMTP even when it doesn't say so
    if (session->port1 == 25 || session->port2 == 25 || session->port1 == 587 || session->port2 == 587)
        return;

    if (g_strstr_len((const char *)data, len, "LMTP") != NULL || ftp_banner_word(data, len, "lmtp"))
        return;
    if (g_strstr_len((const char *)data, len, "SMTP") != NULL || ftp_banner_word(data, len, "smtp"))
        return;
    if (g_strstr_len((const char *)data, len, " TLS") != NULL)
        return;

    ftp_register(session, which);
}
/******************************************************************************/
// On port 21 a session that starts with a command or a reply is FTP, that
// covers captures that missed the banner, or only have the client side
LOCAL void ftp_port_classify(ArkimeSession_t *session, const uint8_t *data, int len, int which, void *UNUSED(uw))
{
    static const char *commands[] = {"USER", "PASS", "ACCT", "CWD", "CDUP", "SMNT", "QUIT", "REIN", "PORT", "PASV",
                                     "TYPE", "STRU", "MODE", "RETR", "STOR", "STOU", "APPE", "ALLO", "REST", "RNFR",
                                     "RNTO", "ABOR", "DELE", "RMD", "MKD", "PWD", "LIST", "NLST", "SITE", "SYST",
                                     "STAT", "HELP", "NOOP", "FEAT", "OPTS", "AUTH", "PBSZ", "PROT", "EPRT", "EPSV",
                                     "MDTM", "SIZE", "MLSD", "MLST", "XPWD", "XCWD", "XMKD", "XRMD", "CLNT", "HOST",
                                     NULL
                                    };

    if (len < 4 || arkime_session_has_protocol(session, "ftp"))
        return;

    if (data[0] >= '1' && data[0] <= '5' && isdigit(data[1]) && isdigit(data[2]) && (data[3] == ' ' || data[3] == '-')) {
        ftp_register(session, which);
        return;
    }

    for (int i = 0; commands[i]; i++) {
        int clen = strlen(commands[i]);
        if (len > clen && strncasecmp(commands[i], (const char *)data, clen) == 0 &&
            (data[clen] == ' ' || data[clen] == '\r' || data[clen] == '\n')) {
            ftp_register(session, which ^ 1);
            return;
        }
    }
}
/******************************************************************************/
void arkime_parser_init()
{
    userField = arkime_field_by_db("user");

    commandField = arkime_field_define("ftp", "uptermfield",
                                       "ftp.command", "Command", "ftp.command",
                                       "FTP command",
                                       ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    filenameField = arkime_field_define("ftp", "termfield",
                                        "ftp.filename", "Filename", "ftp.filename",
                                        "FTP filename argument (RETR/STOR/DELE/RNFR/RNTO/MKD/RMD/SIZE/MDTM)",
                                        ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                        (char *)NULL);

    responseCodeField = arkime_field_define("ftp", "integer",
                                            "ftp.responseCode", "Response Code", "ftp.responseCode",
                                            "FTP response code",
                                            ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                            (char *)NULL);

    responseMsgField = arkime_field_define("ftp", "termfield",
                                           "ftp.responseMsg", "Response Message", "ftp.responseMsg",
                                           "FTP server reply lines",
                                           ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                           (char *)NULL);

    bannerField = arkime_field_define("ftp", "termfield",
                                      "ftp.banner", "Banner", "ftp.banner",
                                      "FTP server welcome banner",
                                      ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    arkime_parsers_classifier_register_tcp("ftp", NULL, 0, (const uint8_t *)"220 ", 4, ftp_classify);
    arkime_parsers_classifier_register_tcp("ftp", NULL, 0, (const uint8_t *)"220-", 4, ftp_classify);
    arkime_parsers_classifier_register_port("ftp", NULL, 21, ARKIME_PARSERS_PORT_TCP, ftp_port_classify);
}
