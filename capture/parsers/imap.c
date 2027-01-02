/* Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Basic IMAP parser - parses email addresses from FETCH responses
 */
#include "arkime.h"

extern ArkimeConfig_t   config;

LOCAL  int srcField;
LOCAL  int dstField;
LOCAL  int subjectField;
LOCAL  int idField;
LOCAL  int folderField;

typedef struct {
    GString  *line[2];
    uint8_t   serverWhich;
    uint8_t   inFetch;
    uint8_t   inHeaders;
    uint8_t   inNtlmAuth;   // 1 AUTHENTICATE NTLM seen, 2 the client sent its answer, 3 the server sent its challenge
    uint8_t   startTls;     // 1 client sent STARTTLS, 2 server said OK
    uint8_t   startTlsTagLen;
    uint8_t   ntlmTagLen;
    char      startTlsTag[32];
    char      ntlmTag[32];  // of the AUTHENTICATE NTLM, a longer one gets no result
} IMAPInfo_t;

/******************************************************************************/
// When the line is "<tag> <word>" followed by nothing or a space, returns where
// the rest of the line starts and sets tagLen, otherwise NULL
LOCAL const char *imap_tagged_word(const char *line, int len, const char *word, int wlen, int *tagLen)
{
    const char *end = line + len;
    const char *p = line;
    while (p < end && !isspace((uint8_t) *p)) p++;
    if (p == line)
        return NULL;
    *tagLen = p - line;
    while (p < end && isspace((uint8_t) *p)) p++;
    if (end - p < wlen || strncasecmp(p, word, wlen) != 0)
        return NULL;
    p += wlen;
    if (p < end && !isspace((uint8_t) *p))
        return NULL;
    return p;
}

/******************************************************************************/
LOCAL void imap_parse_email_address(int field, ArkimeSession_t *session, const char *data, int len)
{
    const char *end = data + len;

    while (data < end) {
        while (data < end && isspace((uint8_t) *data)) data++;
        const char *start = data;

        /* Handle quoted strings */
        if (data < end && *data == '"') {
            data++;
            while (data < end && *data != '"') data++;
            data++;
            while (data < end && isspace((uint8_t) *data)) data++;
            start = data;
        }

        /* Find angle bracket or comma */
        while (data < end && *data != '<' && *data != ',' && *data != '\r' && *data != '\n') data++;

        if (data < end && *data == '<') {
            data++;
            start = data;
            while (data < end && *data != '>') data++;
        }

        if (data > start) {
            arkime_field_string_add_lower(field, session, start, data - start);
        }

        while (data < end && *data != ',' && *data != '\r' && *data != '\n') data++;
        if (data < end) data++;
    }
}
/******************************************************************************/
LOCAL void imap_parse_header_line(IMAPInfo_t UNUSED(*imap), ArkimeSession_t *session, const char *line, int len)
{
    if (len < 3) return;

    /* From: header */
    if (len > 5 && strncasecmp(line, "From:", 5) == 0) {
        imap_parse_email_address(srcField, session, line + 5, len - 5);
    }
    /* To: header */
    else if (len > 3 && strncasecmp(line, "To:", 3) == 0) {
        imap_parse_email_address(dstField, session, line + 3, len - 3);
    }
    /* Cc: header */
    else if (len > 3 && strncasecmp(line, "Cc:", 3) == 0) {
        imap_parse_email_address(dstField, session, line + 3, len - 3);
    }
    /* Subject: header */
    else if (len > 8 && strncasecmp(line, "Subject:", 8) == 0) {
        const char *s = line + 8;
        const char *end = line + len;
        while (s < end && isspace((uint8_t) *s)) s++;
        arkime_field_string_add(subjectField, session, s, len - (s - line), TRUE);
    }
    /* Message-ID: header, stored without the angle brackets like smtp */
    else if (len > 11 && strncasecmp(line, "Message-ID:", 11) == 0) {
        const char *s = line + 11;
        const char *end = line + len;
        while (s < end && (isspace((uint8_t) *s) || *s == '<')) s++;
        while (end > s && (isspace((uint8_t) end[-1]) || end[-1] == '>')) end--;
        if (end > s)
            arkime_field_string_add(idField, session, s, end - s, TRUE);
    }
}
/******************************************************************************/
LOCAL void imap_process_line(IMAPInfo_t *imap, ArkimeSession_t *session, const char *line, int len, int which)
{
    /* "<tag> STARTTLS" with nothing after it, the TLS handshake starts after the
     * server's OK for that tag. The tag is kept so the reply to an earlier
     * pipelined command, or to an APPEND whose message has such a line, isn't
     * taken for the answer */
    int tagLen = 0;
    if (which != imap->serverWhich) {
        const char *rest = imap_tagged_word(line, len, "STARTTLS", 8, &tagLen);
        while (rest && rest < line + len && isspace((uint8_t) *rest)) rest++;
        if (rest == line + len && tagLen < (int)sizeof(imap->startTlsTag)) {
            arkime_session_add_tag(session, "imap:starttls");
            imap->startTls = 1;
            imap->startTlsTagLen = tagLen;
            memcpy(imap->startTlsTag, line, tagLen);
            return;
        }
    } else if (imap->startTls == 1 && len > imap->startTlsTagLen &&
               memcmp(line, imap->startTlsTag, imap->startTlsTagLen) == 0 && isspace((uint8_t)line[imap->startTlsTagLen])) {
        imap->startTls = imap_tagged_word(line, len, "OK", 2, &tagLen) ? 2 : 0;
        return;
    }

    /* NTLM detection / decoding */
    if (which != imap->serverWhich && len > 16) {
        /* Client: "<tag> AUTHENTICATE NTLM [<base64>]" */
        const char *cmd = line;
        while (cmd < line + len && !isspace((uint8_t) *cmd)) cmd++;
        while (cmd < line + len && isspace((uint8_t) *cmd)) cmd++;
        if (line + len - cmd >= 17 && strncasecmp(cmd, "AUTHENTICATE NTLM", 17) == 0) {
            imap->inNtlmAuth = 1;
            for (tagLen = 0; tagLen < len && !isspace((uint8_t)line[tagLen]); tagLen++);
            imap->ntlmTagLen = tagLen < (int)sizeof(imap->ntlmTag) ? tagLen : 0;
            memcpy(imap->ntlmTag, line, imap->ntlmTagLen);
            const char *rest = cmd + 17;
            if (rest < line + len && *rest == ' ')
                arkime_parsers_ntlm_decode_base64(session, rest + 1, (line + len) - (rest + 1));
            return;
        }
    }
    if (imap->inNtlmAuth) {
        const char *b = line;
        int blen = len;
        /* Server continuation: "+ TlRMTVN..." */
        if (which == imap->serverWhich && blen > 2 && b[0] == '+' && b[1] == ' ') {
            b += 2;
            blen -= 2;
        }
        const int type = arkime_parsers_ntlm_decode_base64(session, b, blen);
        if (type) {
            if (type == 2 && which == imap->serverWhich)
                imap->inNtlmAuth = 3;
            else if (type == 3 && which != imap->serverWhich && imap->inNtlmAuth == 3)
                imap->inNtlmAuth = 2;
            return;
        }
        // Anything but the answer cancels the login
        if (imap->inNtlmAuth == 3 && which != imap->serverWhich)
            imap->inNtlmAuth = 1;

        // The tagged reply says if it worked
        if (imap->inNtlmAuth == 2 && which == imap->serverWhich && imap->ntlmTagLen > 0 && len > imap->ntlmTagLen &&
            memcmp(line, imap->ntlmTag, imap->ntlmTagLen) == 0 && isspace((uint8_t)line[imap->ntlmTagLen])) {
            if (imap_tagged_word(line, len, "OK", 2, &tagLen))
                arkime_parsers_ntlm_result(session, TRUE);
            else if (imap_tagged_word(line, len, "NO", 2, &tagLen))
                arkime_parsers_ntlm_result(session, FALSE);
            imap->inNtlmAuth = 0;
        }
    }

    /* Server responses */
    if (which == imap->serverWhich) {
        if (len > 6 && line[0] == '*' && line[1] == ' ') {
            if (arkime_memcasestr(line, len, "fetch", 5)) {
                imap->inFetch = TRUE;
                imap->inHeaders = TRUE;
            }
        } else if (imap->inFetch && len > 0 && line[0] == ')') {
            imap->inFetch = FALSE;
            imap->inHeaders = FALSE;
        } else if (imap->inFetch && imap->inHeaders) {
            if (len == 0) {
                imap->inHeaders = FALSE;
            } else {
                imap_parse_header_line(imap, session, line, len);
            }
        }
    }
    /* Client commands */
    else {
        if (len > 7) {
            const char *cmd = line;
            while (cmd < line + len && !isspace((uint8_t) *cmd)) cmd++;
            while (cmd < line + len && isspace((uint8_t) *cmd)) cmd++;

            if (strncasecmp(cmd, "SELECT ", 7) == 0 || strncasecmp(cmd, "EXAMINE ", 8) == 0) {
                const char *folder = cmd + (strncasecmp(cmd, "SELECT", 6) == 0 ? 7 : 8);
                while (folder < line + len && isspace((uint8_t) *folder)) folder++;

                const char *folderEnd = line + len;
                if (folder < line + len && *folder == '"') {
                    folder++;
                    folderEnd = memchr(folder, '"', folderEnd - folder);
                    if (!folderEnd) folderEnd = line + len;
                } else {
                    while (folderEnd > folder && isspace((uint8_t)folderEnd[-1])) folderEnd--;
                }

                if (folderEnd > folder) {
                    arkime_field_string_add(folderField, session, folder, folderEnd - folder, TRUE);
                }
            }
        }
    }
}
/******************************************************************************/
LOCAL int imap_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int remaining, int which)
{
    IMAPInfo_t *imap = uw;

    /* After an accepted STARTTLS the TLS handshake follows, hand it to the
     * classifiers so the TLS parser takes over */
    if (imap->startTls == 2 && arkime_parsers_classify_starttls(session, data, remaining, which))
        return ARKIME_PARSER_UNREGISTER;

    while (remaining > 0) {
        /* Find end of line */
        const uint8_t *lineEnd = memchr(data, '\n', remaining);
        int lineLen;

        if (lineEnd) {
            lineLen = lineEnd - data;
            /* Strip CR if present */
            if (lineLen > 0 && data[lineLen - 1] == '\r') {
                lineLen--;
            }
        } else {
            /* Incomplete line, buffer it per-direction (cap to prevent unbounded growth) */
            if (imap->line[which]->len + remaining > 16384) {
                arkime_session_add_tag(session, "imap:line-too-long");
                return ARKIME_PARSER_UNREGISTER;
            }
            g_string_append_len(imap->line[which], (const char *)data, remaining);
            return 0;
        }

        /* Combine with any buffered data for this direction */
        if (imap->line[which]->len > 0) {
            if (imap->line[which]->len + lineLen > 16384) {
                arkime_session_add_tag(session, "imap:line-too-long");
                return ARKIME_PARSER_UNREGISTER;
            }
            g_string_append_len(imap->line[which], (const char *)data, lineLen);
            /* Strip CR if the buffered part ended with it (CRLF split across packets) */
            int flen = imap->line[which]->len;
            if (flen > 0 && imap->line[which]->str[flen - 1] == '\r') {
                flen--;
            }
            imap_process_line(imap, session, imap->line[which]->str, flen, which);
            g_string_truncate(imap->line[which], 0);
        } else {
            imap_process_line(imap, session, (const char *)data, lineLen, which);
        }

        /* Move past this line */
        remaining -= (lineEnd - data) + 1;
        data = lineEnd + 1;
    }

    return 0;
}
/******************************************************************************/
LOCAL void imap_free(ArkimeSession_t UNUSED(*session), void *uw)
{
    IMAPInfo_t *imap = uw;

    g_string_free(imap->line[0], TRUE);
    g_string_free(imap->line[1], TRUE);
    ARKIME_TYPE_FREE(IMAPInfo_t, imap);
}
/******************************************************************************/
LOCAL void imap_classify(ArkimeSession_t *session, const uint8_t *data, int len, int which, void *UNUSED(uw))
{
    if (arkime_session_has_protocol(session, "imap"))
        return;

    if (len < 10)
        return;

    /* Check for "* OK " followed by IMAP somewhere */
    if (memcmp(data, "* OK ", 5) != 0)
        return;

    if (!arkime_memcasestr((const char *)data + 5, len - 5, "imap", 4))
        return;

    // Only the server sends the greeting
    arkime_session_confirm_protocol(session, "imap");

    IMAPInfo_t *imap = ARKIME_TYPE_ALLOC0(IMAPInfo_t);
    imap->line[0] = g_string_sized_new(256);
    imap->line[1] = g_string_sized_new(256);
    imap->serverWhich = which;

    arkime_parsers_register(session, imap_parser, imap, imap_free);
}
/******************************************************************************/
void arkime_parser_init()
{
    srcField = arkime_field_define("email", "lotermfield",
                                   "email.src", "Sender", "email.src",
                                   "Email from address",
                                   ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                   "requiredRight", "emailSearch",
                                   "category", "user",
                                   (char *)NULL);

    dstField = arkime_field_define("email", "lotermfield",
                                   "email.dst", "Receiver", "email.dst",
                                   "Email to address",
                                   ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                   "requiredRight", "emailSearch",
                                   "category", "user",
                                   (char *)NULL);

    idField = arkime_field_define("email", "termfield",
                                  "email.message-id", "Id", "email.id",
                                  "Email Message-Id header",
                                  ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                  "requiredRight", "emailSearch",
                                  (char *)NULL);

    subjectField = arkime_field_define("email", "termfield",
                                       "email.subject", "Subject", "email.subject",
                                       "Email subject header",
                                       ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_FORCE_UTF8,
                                       "requiredRight", "emailSearch",
                                       (char *)NULL);

    folderField = arkime_field_define("email", "termfield",
                                      "email.folder", "Folder", "email.folder",
                                      "Email folder/mailbox name",
                                      ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                      "requiredRight", "emailSearch",
                                      (char *)NULL);

    arkime_parsers_classifier_register_tcp("imap", NULL, 0, (const uint8_t *)"* OK ", 5, imap_classify);
}
