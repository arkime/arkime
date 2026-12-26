/* SPDX-License-Identifier: Apache-2.0
 *
 * POP3 parser - captures the USER name, decodes NTLMSSP blobs sent via SASL
 * AUTH NTLM (RFC 1734 / RFC 5034), and has smtp.c parse the messages retrieved.
 */
#include "arkime.h"

extern ArkimeConfig_t   config;
extern int              userField;

LOCAL  uint32_t         mailLineFunc;

#define POP3_MAX_REPLIES 32

// What the reply to a client line has after a +OK
enum {
    POP3_REPLY_LINE,        // nothing
    POP3_REPLY_LIST,        // lines up to a .
    POP3_REPLY_MAIL         // a message up to a .
};

typedef struct {
    GString  *line[2];
    uint8_t   serverWhich;
    uint8_t   inNtlmAuth;   // 1 AUTH NTLM seen, 2 the server sent its challenge
    uint8_t   ntlmAuth;     // the client sent its NTLM answer, the next reply says if it worked
    uint8_t   inReply;      // the server is in the middle of a POP3_REPLY_LIST or POP3_REPLY_MAIL
    uint8_t   repliesNum;
    uint32_t  repliesLost;  // client lines after those that didn't fit, their replies can't be matched
    uint8_t   replies[POP3_MAX_REPLIES]; // POP3_REPLY_* of the client lines not answered yet
    void     *mail;         // smtp.c's state
    uint8_t   startTls;     // 1 client sent STLS, 2 server said +OK
    uint8_t   startTlsSkip; // replies still owed for commands pipelined before the STLS
    uint8_t   pending;      // client lines since the server last said anything
} POP3Info_t;

/******************************************************************************/
LOCAL int pop3_reply_type(const char *line, int len)
{
    const gboolean alone = len == 4;
    if (len >= 5 && (strncasecmp(line, "RETR ", 5) == 0))
        return POP3_REPLY_MAIL;
    if (len >= 4 && strncasecmp(line, "TOP ", 4) == 0)
        return POP3_REPLY_MAIL;
    // With a message number LIST and UIDL answer in one line
    if (len >= 4 && (strncasecmp(line, "CAPA", 4) == 0 ||
                     (alone && (strncasecmp(line, "LIST", 4) == 0 || strncasecmp(line, "UIDL", 4) == 0 || strncasecmp(line, "AUTH", 4) == 0))))
        return POP3_REPLY_LIST;
    return POP3_REPLY_LINE;
}
/******************************************************************************/
LOCAL void pop3_process_line(POP3Info_t *pop3, ArkimeSession_t *session, const char *line, int len, int which)
{
    if (which == pop3->serverWhich && pop3->inReply) {
        if (pop3->inReply == POP3_REPLY_MAIL)
            arkime_parsers_call_named_func(mailLineFunc, session, (const uint8_t *)line, len, &pop3->mail);
        if (len == 1 && line[0] == '.')
            pop3->inReply = 0;
        return;
    }

    if (which != pop3->serverWhich) {
        if (pop3->repliesNum < POP3_MAX_REPLIES && pop3->repliesLost == 0)
            pop3->replies[pop3->repliesNum++] = pop3_reply_type(line, len);
        else
            pop3->repliesLost++;
    } else if (pop3->repliesNum > 0) {
        if (len >= 3 && memcmp(line, "+OK", 3) == 0)
            pop3->inReply = pop3->replies[0];
        pop3->repliesNum--;
        memmove(pop3->replies, pop3->replies + 1, pop3->repliesNum);
    } else if (pop3->repliesLost > 0 && ((len >= 3 && memcmp(line, "+OK", 3) == 0) || (len >= 4 && memcmp(line, "-ERR", 4) == 0))) {
        pop3->repliesLost--;
    }

    /* Client: "STLS" (RFC 2595), the TLS handshake starts after the server's
     * +OK. Replies have no tag to match to their command, so count the client
     * lines the server hasn't answered yet, commands pipelined before the STLS,
     * and let that many replies go by before the one that decides */
    if (which != pop3->serverWhich) {
        const uint8_t pending = pop3->pending;
        if (pop3->pending < 255)
            pop3->pending++;

        if (len >= 4 && strncasecmp(line, "STLS", 4) == 0 && (len == 4 || isspace((unsigned char)line[4]))) {
            arkime_session_add_tag(session, "pop3:starttls");
            pop3->startTls = 1;
            pop3->startTlsSkip = pending;
            return;
        }
    } else {
        pop3->pending = 0;

        const gboolean ok = len >= 3 && memcmp(line, "+OK", 3) == 0;
        if (pop3->startTls == 1 && (ok || (len >= 4 && memcmp(line, "-ERR", 4) == 0))) {
            if (pop3->startTlsSkip == 0) {
                pop3->startTls = ok ? 2 : 0;
                return;
            }
            pop3->startTlsSkip--;
        }
    }

    /* Client: "AUTH NTLM [<base64>]" */
    if (which != pop3->serverWhich && len >= 9 &&
        strncasecmp(line, "AUTH NTLM", 9) == 0) {
        arkime_session_add_tag(session, "pop3:authntlm");
        pop3->inNtlmAuth = 1;
        if (len > 10 && line[9] == ' ') {
            arkime_parsers_ntlm_decode_base64(session, line + 10, len - 10);
        }
        return;
    }

    if (pop3->inNtlmAuth) {
        const char *b = line;
        int blen = len;
        /* Server continuation: "+ TlRMTVN..." */
        if (which == pop3->serverWhich && blen > 2 && b[0] == '+' && b[1] == ' ') {
            b += 2;
            blen -= 2;
        }
        const int type = arkime_parsers_ntlm_decode_base64(session, b, blen);
        if (type) {
            if (type == 2 && which == pop3->serverWhich)
                pop3->inNtlmAuth = 2;
            else if (type == 3 && which != pop3->serverWhich && pop3->inNtlmAuth == 2) {
                pop3->ntlmAuth = 1;
                pop3->inNtlmAuth = 1;
            }
            return;
        }
        const gboolean ok = len >= 3 && memcmp(line, "+OK", 3) == 0;
        if (pop3->ntlmAuth && which == pop3->serverWhich && (ok || (len >= 4 && memcmp(line, "-ERR", 4) == 0))) {
            arkime_parsers_ntlm_result(session, ok);
            pop3->ntlmAuth = 0;
            pop3->inNtlmAuth = 0;
        } else if (pop3->inNtlmAuth == 2) {
            // Anything but the answer cancels the login
            pop3->inNtlmAuth = 1;
        }
    }

    /* Client: "USER <name>" */
    if (which != pop3->serverWhich && len > 5 &&
        strncasecmp(line, "USER ", 5) == 0) {
        const char *u = line + 5;
        int ulen = len - 5;
        while (ulen > 0 && isspace((unsigned char) *u)) {
            u++;
            ulen--;
        }
        while (ulen > 0 && isspace((unsigned char)u[ulen - 1])) ulen--;
        if (ulen > 0)
            arkime_field_string_add_lower(userField, session, u, ulen);
    }
}
/******************************************************************************/
LOCAL int pop3_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int remaining, int which)
{
    POP3Info_t *pop3 = uw;
    GString *line = pop3->line[which];

    /* After an accepted STLS the TLS handshake follows, hand it to the
     * classifiers so the TLS parser takes over. Anything else is still parsed
     * as POP3 until the handshake shows up */
    if (pop3->startTls == 2 && arkime_parsers_classify_starttls(session, data, remaining, which))
        return ARKIME_PARSER_UNREGISTER;

    while (remaining > 0) {
        const uint8_t *lineEnd = memchr(data, '\n', remaining);
        int lineLen;

        if (lineEnd) {
            lineLen = lineEnd - data;
            if (lineLen > 0 && data[lineLen - 1] == '\r')
                lineLen--;
        } else {
            if (line->len + remaining > 16384) {
                arkime_session_add_tag(session, "pop3:line-too-long");
                return ARKIME_PARSER_UNREGISTER;
            }
            g_string_append_len(line, (const char *)data, remaining);
            return 0;
        }

        if (line->len > 0) {
            if (line->len + lineLen > 16384) {
                arkime_session_add_tag(session, "pop3:line-too-long");
                return ARKIME_PARSER_UNREGISTER;
            }
            g_string_append_len(line, (const char *)data, lineLen);
            // The CR can be the end of what was buffered
            if (line->len > 0 && line->str[line->len - 1] == '\r')
                g_string_truncate(line, line->len - 1);
            pop3_process_line(pop3, session, line->str, line->len, which);
            g_string_truncate(line, 0);
        } else {
            pop3_process_line(pop3, session, (const char *)data, lineLen, which);
        }

        remaining -= (lineEnd - data) + 1;
        data = lineEnd + 1;
    }

    return 0;
}
/******************************************************************************/
LOCAL void pop3_free(ArkimeSession_t *session, void *uw)
{
    POP3Info_t *pop3 = uw;
    if (pop3->mail)
        arkime_parsers_call_named_func(mailLineFunc, session, NULL, 0, &pop3->mail);
    g_string_free(pop3->line[0], TRUE);
    g_string_free(pop3->line[1], TRUE);
    ARKIME_TYPE_FREE(POP3Info_t, pop3);
}
/******************************************************************************/
LOCAL void pop3_classify(ArkimeSession_t *session, const uint8_t *data, int len, int which, void *UNUSED(uw))
{
    if (arkime_session_has_protocol(session, "pop3"))
        return;

    // The greeting is any text or none on the POP3 port. On other ports it must have pop somewhere
    // in it, since other protocols start with a +OK too.
    if ((which == 0 ? session->port1 : session->port2) == 110) {
        if (len < 5 || (data[3] != ' ' && data[3] != '\r' && data[3] != '\n'))
            return;
    } else if (len < 8 || data[3] != ' ' || !arkime_memcasestr((const char *)data + 4, len - 4, "pop", 3)) {
        return;
    }

    // Only the server sends the greeting
    arkime_session_confirm_protocol(session, "pop3");

    POP3Info_t *pop3 = ARKIME_TYPE_ALLOC0(POP3Info_t);
    pop3->line[0] = g_string_sized_new(256);
    pop3->line[1] = g_string_sized_new(256);
    pop3->serverWhich = which;

    arkime_parsers_register(session, pop3_parser, pop3, pop3_free);
}
/******************************************************************************/
void arkime_parser_init()
{
    mailLineFunc = arkime_parsers_get_named_func("smtp_mail_line");

    arkime_parsers_classifier_register_tcp("pop3", NULL, 0, (const uint8_t *)"+OK", 3, pop3_classify);
}
