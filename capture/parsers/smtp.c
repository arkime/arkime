/* Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"
#include <sys/socket.h>
#include <arpa/inet.h>

#define OPENSSL_SUPPRESS_DEPRECATED
#include <openssl/md5.h>

//#define EMAILDEBUG

#define SMTP_MAX_LINE_LEN 10000
#define SMTP_MAX_BOUNDARIES 128

extern ArkimeConfig_t   config;
extern char            *arkime_char_to_hex;
extern uint8_t          arkime_char_to_hexstr[256][3];
extern uint8_t          arkime_hex_to_char[256][256];
extern uint32_t         pluginsCbs;

LOCAL  ArkimeStringHashStd_t emailHeaders;

// Not a real field, just a sentinel for the emailHeaders dispatch; -1 can
// never collide with a defined field id
LOCAL  int receivedField = -1;
LOCAL  int dateField = -2;
LOCAL  int replyToField = -2;
LOCAL  int inReplyToField = -2;
LOCAL  int replyField;
LOCAL  int idField;
LOCAL  int ipField;
LOCAL  int hostField;
LOCAL  int srcField;
LOCAL  int dstField;
extern int userField;
LOCAL  int hhField;
LOCAL  int subField;
LOCAL  int ctField;
LOCAL  int md5Field;
LOCAL  int sha256Field;
LOCAL  int fnField;
LOCAL  int uaField;
LOCAL  int mvField;
LOCAL  int fctField;
LOCAL  int magicField;
LOCAL  int headerField;
LOCAL  int headerValue;
LOCAL  int helloField;
LOCAL  int urlField;

#define SMTP_MAX_URLS    100
#define SMTP_MAX_URL_LEN 4096

typedef struct {
    ArkimeStringHead_t boundaries;
    char               state[2];
    char               needStatus[2];
    uint32_t           resetOk[2];   // bit n is for the n'th reply still owed, a 2xx means the message being sent in BDAT chunks is dropped
    uint32_t           resetBad[2];  // the same for a 4xx or 5xx
    uint8_t            owed[2];      // replies the other side still has to send
    char               bdatState[2]; // where the last BDAT chunk stopped, 0 when the next one starts a message
    uint8_t            pending[2];   // command lines since the other side last said anything
    uint8_t            tlsSkip;      // replies still owed for commands pipelined before the STARTTLS
    GString           *line[2];
    GString           *bdatLine[2];  // the unfinished line of a BDAT chunk, its message carries on in the next one
    gint               state64[2];
    guint              save64[2];
    guint              bdatRemaining[2];
    GString           *text[2];      // decoded text not looked at for URLs yet, just what can be the start of one
    char               partType[2][80]; // Content-Type of the MIME part
    uint16_t           urlChecked[2]; // how much of the URL that starts text was already looked at
    uint8_t            urls[2];      // found in this message
    MD5_CTX            md5Ctx[2];
    GChecksum         *sha256[2];

    uint16_t           base64Decode: 2;
    uint16_t           firstInContent: 2;
    uint16_t           inBDAT: 2;
    uint16_t           bdatLast: 2;
    uint16_t           inNtlmAuth: 1;
    uint16_t           ntlmChallenge: 2;      // The side that sent an NTLM challenge
    uint16_t           ntlmAuth: 2;           // The side that sent its NTLM answer, the other side's next reply says if it worked
    uint16_t           commandSides: 2; // the sides that have sent a command, the client
    uint16_t           inText: 2;       // the body or MIME part is text to look for URLs in
    uint16_t           textQP: 2;       // it is quoted-printable
    uint16_t           textBase64: 2;   // it is base64, only a body without MIME parts, see base64Decode
    uint16_t           partFile: 2;     // the MIME part has a file name
    uint16_t           embedded: 1;     // only messages, from another parser, not an SMTP session
} SMTPInfo_t;

LOCAL const char *smtpCommands[] = {"HELO", "EHLO", "MAIL", "RCPT", "DATA", "RSET", "QUIT", "NOOP", "VRFY", "EXPN",
                                    "AUTH", "BDAT", "ETRN", "STARTTLS", NULL
                                   };

/******************************************************************************/
enum {
    EMAIL_CMD,
    EMAIL_CMD_RETURN,

    EMAIL_AUTHLOGIN,
    EMAIL_AUTHLOGIN_RETURN,

    EMAIL_AUTHPLAIN,
    EMAIL_AUTHPLAIN_RETURN,

    EMAIL_DATA_HEADER,
    EMAIL_DATA_HEADER_RETURN,
    EMAIL_DATA_HEADER_DONE,
    EMAIL_DATA,
    EMAIL_DATA_RETURN,
    EMAIL_IGNORE,
    EMAIL_TLS_OK,
    EMAIL_TLS_OK_RETURN,
    EMAIL_TLS,
    EMAIL_MIME,
    EMAIL_MIME_RETURN,
    EMAIL_MIME_DONE,
    EMAIL_MIME_DATA,
    EMAIL_MIME_DATA_RETURN
};
/******************************************************************************/
// In the headers, body or parts of a message
LOCAL gboolean smtp_state_message(int state)
{
    return (state >= EMAIL_DATA_HEADER && state <= EMAIL_DATA_RETURN) || state >= EMAIL_MIME;
}
/******************************************************************************/
// Forget an unfinished message sent in BDAT chunks, the next chunk starts a new one
LOCAL void smtp_bdat_drop(SMTPInfo_t *email, int which)
{
    email->bdatState[which] = 0;
    if (email->bdatLine[which])
        g_string_truncate(email->bdatLine[which], 0);
}
/******************************************************************************/
// This side sent something that gets a reply
LOCAL void smtp_reply_owed(SMTPInfo_t *email, int which)
{
    if (email->owed[which] < 255)
        email->owed[which]++;
}
/******************************************************************************/
// Mark what the reply to the command just sent does to an unfinished BDAT message
LOCAL void smtp_bdat_reset_on(const SMTPInfo_t *email, uint32_t *mask, int which)
{
    if (email->owed[which] >= 1 && email->owed[which] <= 32)
        mask[which] |= 1U << (email->owed[which] - 1);
}
/******************************************************************************/
// A line from this side, when it is a reply it answers the oldest command of the other side
LOCAL void smtp_reply(SMTPInfo_t *email, const GString *line, int which)
{
    const char *s = line->str;
    if (line->len < 3 || !isdigit((uint8_t)s[0]) || !isdigit((uint8_t)s[1]) || !isdigit((uint8_t)s[2]) || s[3] == '-')
        return;

    if (s[0] != '3' && email->ntlmChallenge == (1 << which))
        email->ntlmChallenge = 0;

    const int other = !which;
    if (email->owed[other] == 0)
        return;
    email->owed[other]--;

    if ((email->resetOk[other] & 1 && s[0] == '2') || (email->resetBad[other] & 1 && (s[0] == '4' || s[0] == '5')))
        smtp_bdat_drop(email, other);
    email->resetOk[other] >>= 1;
    email->resetBad[other] >>= 1;
}
/******************************************************************************/
LOCAL char *smtp_remove_matching(char *str, char start, char stop)
{
    while (isspace((uint8_t) *str))
        str++;

    if (*str == start)
        str++;

    char *startstr = str;

    while (*str && *str != stop)
        str++;
    *str = 0;

    return startstr;
}
/******************************************************************************/
// Parse a MIME parameter value (RFC 2045): either a quoted-string ("...") or a
// bare token terminated by ';', whitespace, or end-of-string. NUL-terminates the
// value in place and returns a pointer to its start.
LOCAL char *smtp_parse_param_value(char *str)
{
    while (isspace((uint8_t) *str))
        str++;

    if (*str == '"') {
        str++;
        char *startstr = str;
        while (*str && *str != '"')
            str++;
        *str = 0;
        return startstr;
    }

    char *startstr = str;
    while (*str && *str != ';' && !isspace((uint8_t) *str))
        str++;
    *str = 0;

    return startstr;
}
/******************************************************************************/
LOCAL void smtp_email_add_value(ArkimeSession_t *session, int pos, const char *s, int l)
{
    while (l > 0 && isspace((uint8_t) *s)) {
        s++;
        l--;
    }

    switch (config.fields[pos]->type) {
    case ARKIME_FIELD_TYPE_INT:
    case ARKIME_FIELD_TYPE_INT_ARRAY:
    case ARKIME_FIELD_TYPE_INT_ARRAY_UNIQUE:
    case ARKIME_FIELD_TYPE_INT_HASH:
    case ARKIME_FIELD_TYPE_INT_GHASH:
        arkime_field_int_add(pos, session, arkime_atoin(s, l));
        break;
    case ARKIME_FIELD_TYPE_FLOAT:
    case ARKIME_FIELD_TYPE_FLOAT_ARRAY:
    case ARKIME_FIELD_TYPE_FLOAT_GHASH: {
        char fbuf[32];
        int flen = MIN(l, (int)sizeof(fbuf) - 1);
        memcpy(fbuf, s, flen);
        fbuf[flen] = 0;
        arkime_field_float_add(pos, session, atof(fbuf));
        break;
    }
    case ARKIME_FIELD_TYPE_STR:
    case ARKIME_FIELD_TYPE_STR_ARRAY:
    case ARKIME_FIELD_TYPE_STR_HASH:
    case ARKIME_FIELD_TYPE_STR_GHASH:
        arkime_field_string_add(pos, session, s, l, TRUE);
        break;
    case ARKIME_FIELD_TYPE_IP:
    case ARKIME_FIELD_TYPE_IP_GHASH: {
        gchar **parts = g_strsplit(s, ",", 0);

        for (int i = 0; parts[i]; i++) {
            arkime_field_ip_add_str(pos, session, parts[i]);
        }

        g_strfreev(parts);
        break;
    }
    case ARKIME_FIELD_TYPE_OBJECT:
        // Unsupported
        break;
    } /* SWITCH */
}
/******************************************************************************/
LOCAL char *smtp_quoteable_decode_inplace(char *str, gsize *olen)
{
    char *start = str;
    int   ipos = 0;
    int   opos = 0;
    int   done = 0;

    while (str[ipos] && !done) {
        switch (str[ipos]) {
        case '=':
            if (str[ipos + 1] && str[ipos + 2] && str[ipos + 1] != '\n') {
                str[opos] = (char)arkime_hex_to_char[(uint8_t)str[ipos + 1]][(uint8_t)str[ipos + 2]];
                ipos += 2;
            } else {
                done = 1;
                continue;
            }
            break;
        case '_':
            str[opos] = ' ';
            break;
        case '?':
            if (str[ipos + 1] == '=') {
                done = 1;
                continue;
            }
            str[opos] = str[ipos];
            break;
        default:
            str[opos] = str[ipos];
        }
        opos++;
        ipos++;
    }

    *olen = opos;
    str[opos] = 0;
    return start;
}

/******************************************************************************/
LOCAL char *smtp_gformat(char *format)
{
    switch (format[0]) {
    case 'k':
    case 'K':
        if (strcasecmp(format, "ks_c_5601-1987") == 0)
            return "CP949";
        break;
#ifdef OLD
    case 'g':
    case 'G':
        if (strcasecmp(format, "gb2312") == 0)
            return "CP936";
        break;
#endif
    case 'w':
    case 'W':
        if (strcasecmp(format, "windows-1251") == 0)
            return "CP1251";
        if (strcasecmp(format, "windows-1252") == 0)
            return "CP1252";
        break;
    }
    return format;
}
/******************************************************************************/
LOCAL void smtp_email_decode_encoded(ArkimeSession_t *session, int pos, const char *string, char *copy, int len)
{
    /* Decode this nightmare - https://www.rfc-editor.org/rfc/rfc2047.txt */
    /* =?charset?encoding?encoded-text?= */

    char  output[0xfff];
    char *str = copy;
    char *end = str + len;
    GError  *error = 0;
    gsize    bread, bwritten, olen;

    BSB bsb;
    BSB_INIT(bsb, output, sizeof(output));

    while (str < end) {
        char *startquestion = strstr(str, "=?");

        /* No encoded text, or normal text in front of encoded */
        if (!startquestion || str != startquestion) {
            int extra = 0;
            if (!startquestion)
                startquestion = end;
            else if (str + 1 == startquestion && *str == ' ') {
                // If we have " =?" don't encode space, this helps with "?= =?"
                extra = 1;
            }

            char *out = g_convert((char *)str + extra, startquestion - str - extra, "utf-8", "CP1252", &bread, &bwritten, &error);
            if (error) {
                LOG_RATE(60, "WARNING - failed converting %s to utf-8 %s ", "CP1252", arkime_gerror_message(error));
                arkime_field_string_add(pos, session, string, len, TRUE);
                g_error_free(error);
                return;
            }

            BSB_EXPORT_ptr_some(bsb, out, bwritten);
            g_free(out);

            str = startquestion;
            continue;
        }

        /* Start of encoded token */
        char *question = strchr(str + 2, '?');
        if (!question || strlen(question) < 5) { /* ?[qQbB]?<encoded-text>?= support empty text*/
            arkime_field_string_add(pos, session, string, len, TRUE);
            return;
        }

        char *endquestion = strstr(question + 3, "?=");
        if (!endquestion) {
            arkime_field_string_add(pos, session, string, len, TRUE);
            return;
        }

        /* str+2 - question         = charset */
        /* question+1               = encoding */
        /* question+3 - endquestion = encoded-text */

        if (question + 3 == endquestion) {
            // The encoded text is empty
        } else if (*(question + 1) == 'B' || *(question + 1) == 'b') {
            *question = 0;
            *endquestion = 0; // g_base64_decode_inplace expected null terminated string

            if (question[3] && question[4]) {
                g_base64_decode_inplace(question + 3, &olen);
            } else {
                olen = 0;
            }

            char *fmt = smtp_gformat(str + 2);
            if (strcasecmp(fmt, "utf-8") == 0) {
                // No need to convert, will validate at the end
                BSB_EXPORT_ptr_some(bsb, question + 3, olen);
            } else {
                char *out = g_convert((char *)question + 3, olen, "utf-8", fmt, &bread, &bwritten, &error);
                if (error) {
                    LOG_RATE(60, "WARNING - failed converting %s to utf-8 %s ", str + 2, arkime_gerror_message(error));
                    arkime_field_string_add(pos, session, string, len, TRUE);
                    g_error_free(error);
                    return;
                }

                BSB_EXPORT_ptr_some(bsb, out, bwritten);
                g_free(out);
            }
        } else if (*(question + 1) == 'Q' || *(question + 1) == 'q') {
            *question = 0;

            if (question[3] && question[4]) {
                smtp_quoteable_decode_inplace(question + 3, &olen);
            } else {
                olen = 0;
            }

            char *fmt = smtp_gformat(str + 2);
            if (strcasecmp(fmt, "utf-8") == 0) {
                // No need to convert, will validate at the end
                BSB_EXPORT_ptr_some(bsb, question + 3, olen);
            } else {
                char *out = g_convert((char *)question + 3, olen, "utf-8", fmt, &bread, &bwritten, &error);
                if (error) {
                    LOG_RATE(60, "WARNING - failed converting %s to utf-8 %s ", str + 2, arkime_gerror_message(error));
                    arkime_field_string_add(pos, session, string, len, TRUE);
                    g_error_free(error);
                    return;
                }

                BSB_EXPORT_ptr_some(bsb, out, bwritten);
                g_free(out);
            }
        } else {
            arkime_field_string_add(pos, session, string, len, TRUE);
            return;
        }
        str = endquestion + 2;
    }

    if (BSB_IS_ERROR(bsb)) {
        // Shouldn't happen since the appends truncate, output what we have
        arkime_field_string_add(pos, session, output, BSB_LENGTH(bsb), TRUE);
        return;
    }

    gboolean good = g_utf8_validate(output, BSB_LENGTH(bsb), (const char **)&end);

    if (!good) {
        arkime_field_string_add(pos, session, "Error Decoding", 14, TRUE);
        return;
    }
    arkime_field_string_add(pos, session, output, BSB_LENGTH(bsb), TRUE);
}
/******************************************************************************/
// Decoding works in place, so the fallbacks that save the text as sent get the original
LOCAL void smtp_email_add_encoded(ArkimeSession_t *session, int pos, char *string, int len)
{
    char *copy = g_strndup(string, len);
    smtp_email_decode_encoded(session, pos, string, copy, len);
    g_free(copy);
}
/******************************************************************************/
LOCAL void smtp_parse_email_addresses(int field, ArkimeSession_t *session, char *data, int len)
{
    const char *end = data + len;

    while (data < end) {
        while (data < end && isspace((uint8_t) *data)) data++;
        const char *start = data;

        /* Starts with quote is easy */
        if (data < end && *data == '"') {
            data++;
            while (data < end && *data != '"') data++;
            data++;
            while (data < end && isspace((uint8_t) *data)) data++;
            start = data;
        }

        while (data < end && *data != '<' && *data != ',') data++;

        if (data < end && *data == '<') {
            data++;
            start = data;
            while (data < end && *data != '>') data++;
        }

        arkime_field_string_add_lower(field, session, start, data - start);

        while (data < end && *data != ',') data++;
        if (data < end && *data == ',') data++;
    }
}
/******************************************************************************/
LOCAL void smtp_parse_email_received(ArkimeSession_t *session, char *data, int len)
{
    const char *start = data;
    const char *end = data + len;

    while (data < end) {
        if (end - data > 10) {
            if (memcmp("from ", data, 5) == 0 && (data == start || data[-1] != '-')) {
                data += 5;
                while (data < end && isspace((uint8_t) *data)) data++;

                if (*data == '[') {
                    data++;
                    const char *ipstart = data;
                    while (data < end && *data != ']') data++;
                    *data = 0;
                    data++;
                    arkime_field_ip_add_str(ipField, session, ipstart);
                    continue;
                }

                char *fromstart = data;
                while (data < end && *data != ' ' && *data != ')') {
                    if (*data == '@')
                        fromstart = data + 1;
                    data++;
                }

                arkime_field_string_add_lower(hostField, session, (char *)fromstart, data - fromstart);
            } else if (memcmp("by ", data, 3) == 0) {
                data += 3;
                while (data < end && isspace((uint8_t) *data)) data++;
                char *fromstart = data;
                while (data < end && *data != ' ' && *data != ')') {
                    if (*data == '@')
                        fromstart = data + 1;
                    data++;
                }
                arkime_field_string_add_lower(hostField, session, (char *)fromstart, data - fromstart);
            }
        }

        if (*data == '[') {
            data++;
            const char *ipstart = data;
            while (data < end && *data != ']') data++;
            *data = 0;
            arkime_field_ip_add_str(ipField, session, ipstart);
        }
        data++;
    }
}
/******************************************************************************/
LOCAL void smtp_add_url(ArkimeSession_t *session, SMTPInfo_t *email, int which, const char *url, int len)
{
    // Punctuation after the URL, a ) can be part of one with a (
    const gboolean paren = memchr(url, '(', len) != NULL;
    while (len > 0 && (strchr(".,;:!?*_]}", url[len - 1]) || (url[len - 1] == ')' && !paren)))
        len--;

    if (len > SMTP_MAX_URL_LEN)
        len = SMTP_MAX_URL_LEN;

    // The only entity in most HTML links
    GString *str = g_string_sized_new(len);
    for (int i = 0; i < len; i++) {
        g_string_append_c(str, url[i]);
        if (url[i] == '&' && i + 4 < len && strncasecmp(url + i, "&amp;", 5) == 0)
            i += 4;
    }
    arkime_field_string_add(urlField, session, str->str, str->len, TRUE);
    g_string_free(str, TRUE);
    email->urls[which]++;
}
/******************************************************************************/
// Look for URLs in the decoded text, one at the very end might not all be here yet unless final
LOCAL void smtp_text_scan(ArkimeSession_t *session, SMTPInfo_t *email, int which, gboolean final)
{
    GString *text = email->text[which];
    if (!text || text->len == 0)
        return;

    const char *p = text->str;
    const char *end = p + text->len;
    const char *keep = NULL;
    const char *colon;
    const int   checked = email->urlChecked[which];
    email->urlChecked[which] = 0;

    while (email->urls[which] < SMTP_MAX_URLS && (colon = arkime_memstr(p, end - p, "://", 3))) {
        const char *start = colon;
        while (start > p && colon - start < 6 && g_ascii_isalpha(start[-1])) start--;

        const int slen = colon - start;
        const char *stop = colon + 3;
        if (!(slen == 4 && strncasecmp(start, "http", 4) == 0) && !(slen == 5 && strncasecmp(start, "https", 5) == 0) &&
            !(slen == 3 && strncasecmp(start, "ftp", 3) == 0)) {
            p = stop;
            continue;
        }

        if (start == text->str && checked > stop - start)
            stop = start + checked;
        while (stop < end && (uint8_t) * stop > ' ' && *stop != 0x7f && !strchr("<>\"'`\\", *stop)) stop++;

        if (stop == end && !final && stop - start <= SMTP_MAX_URL_LEN) {
            keep = start;
            email->urlChecked[which] = stop - start;
            break;
        }

        if (stop > colon + 3)
            smtp_add_url(session, email, which, start, stop - start);
        p = stop;
    }

    if (final) {
        g_string_truncate(text, 0);
        return;
    }

    // The text can stop in the middle of https://
    if (!keep)
        keep = MAX(p, end - 7);
    g_string_erase(text, 0, keep - text->str);
}
/******************************************************************************/
LOCAL void smtp_text_add(ArkimeSession_t *session, SMTPInfo_t *email, int which, const char *str, int len)
{
    if (len <= 0 || email->urls[which] >= SMTP_MAX_URLS)
        return;

    if (!email->text[which])
        email->text[which] = g_string_sized_new(200);
    g_string_append_len(email->text[which], str, len);
    smtp_text_scan(session, email, which, FALSE);
}
/******************************************************************************/
// A line of a text body or MIME part
LOCAL void smtp_text_line(ArkimeSession_t *session, SMTPInfo_t *email, int which, const char *str, int len)
{
    if ((email->inText & (1 << which)) == 0)
        return;

    if (email->textBase64 & (1 << which)) {
        guchar buf[20000];
        if (len < (int)sizeof(buf)) {
            const gsize b = g_base64_decode_step(str, len, buf, &email->state64[which], &email->save64[which]);
            smtp_text_add(session, email, which, (char *)buf, b);
        }
        return;
    }

    if ((email->textQP & (1 << which)) == 0) {
        smtp_text_add(session, email, which, str, len);
        smtp_text_add(session, email, which, "\n", 1);
        return;
    }

    // Quoted-printable, a = at the end of the line joins it with the next one
    while (len > 0 && (str[len - 1] == ' ' || str[len - 1] == '\t'))
        len--;
    GString *out = g_string_sized_new(len + 1);
    int i;
    for (i = 0; i < len; i++) {
        if (str[i] == '=') {
            if (i + 1 == len)
                break;
            if (i + 2 < len && g_ascii_isxdigit(str[i + 1]) && g_ascii_isxdigit(str[i + 2])) {
                g_string_append_c(out, (char)(g_ascii_xdigit_value(str[i + 1]) << 4 | g_ascii_xdigit_value(str[i + 2])));
                i += 2;
                continue;
            }
        }
        g_string_append_c(out, str[i]);
    }
    if (i == len)
        g_string_append_c(out, '\n');
    smtp_text_add(session, email, which, out->str, out->len);
    g_string_free(out, TRUE);
}
/******************************************************************************/
// The body or a MIME part starts, it is plain text until its headers say something else
LOCAL void smtp_text_start(ArkimeSession_t *session, SMTPInfo_t *email, int which)
{
    smtp_text_scan(session, email, which, TRUE);
    email->inText |= 1 << which;
    email->textQP &= ~(1 << which);
    email->textBase64 &= ~(1 << which);
    email->partFile &= ~(1 << which);
    email->partType[which][0] = 0;
}
/******************************************************************************/
LOCAL void smtp_free_boundaries(SMTPInfo_t *email)
{
    ArkimeString_t *string;
    while (DLL_POP_HEAD(s_, &email->boundaries, string)) {
        g_free(string->str);
        ARKIME_TYPE_FREE(ArkimeString_t, string);
    }
}
/******************************************************************************/
LOCAL void smtp_message_start(ArkimeSession_t *session, SMTPInfo_t *email, int which)
{
    smtp_text_start(session, email, which);
    smtp_free_boundaries(email);
    email->urls[which] = 0;
    email->state64[which] = 0;
    email->save64[which] = 0;
}
/******************************************************************************/
// The value of the Content-Type and Content-Transfer-Encoding headers
LOCAL void smtp_text_type(SMTPInfo_t *email, int which, const char *type)
{
    while (isspace((uint8_t) * type)) type++;
    if (*type && strncasecmp(type, "text", 4) != 0 && strncasecmp(type, "message/", 8) != 0)
        email->inText &= ~(1 << which);
}
/******************************************************************************/
LOCAL void smtp_text_encoding(SMTPInfo_t *email, int which, const char *encoding, gboolean part)
{
    while (isspace((uint8_t) * encoding)) encoding++;
    if (strncasecmp(encoding, "quoted-printable", 16) == 0)
        email->textQP |= 1 << which;
    else if (!part && strncasecmp(encoding, "base64", 6) == 0)
        email->textBase64 |= 1 << which;
}
/******************************************************************************/
// Does the line start with a command
LOCAL gboolean smtp_is_command(const uint8_t *data, int len)
{
    for (int i = 0; smtpCommands[i]; i++) {
        const int clen = strlen(smtpCommands[i]);
        if (len >= clen && strncasecmp(smtpCommands[i], (const char *)data, clen) == 0 &&
            (len == clen || data[clen] == ' ' || data[clen] == '\r' || data[clen] == '\n'))
            return TRUE;
    }
    return FALSE;
}
/******************************************************************************/
// A reply line, which only the server sends, not a side that sent commands, a client sending lines
// that look like replies isn't one.
// Not while ftp.c is still deciding whether the session is FTP, an FTP server answers a HELO too
LOCAL void smtp_confirm_reply(ArkimeSession_t *session, SMTPInfo_t *email, const GString *line, int which)
{
    if (smtp_is_command((const uint8_t *)line->str, line->len))
        email->commandSides |= 1 << which;

    if (!ARKIME_SESSION_CAN_REPLY(session, which, email->commandSides))
        return;

    if (line->len >= 3 && line->str[0] >= '2' && line->str[0] <= '5' &&
        isdigit((uint8_t)line->str[1]) && isdigit((uint8_t)line->str[2]) &&
        (line->len == 3 || line->str[3] == ' ' || line->str[3] == '-') &&
        !arkime_session_has_protocol(session, "ftp"))
        arkime_session_confirm_protocol(session, "smtp");
}
/******************************************************************************/
LOCAL int smtp_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int remaining, int which)
{
    SMTPInfo_t           *email        = uw;
    GString              *line         = email->line[which];
    char                 *state        = &email->state[which];
    ArkimeString_t       *emailHeader  = 0;

#ifdef EMAILDEBUG
    LOG("EMAILDEBUG: enter w:%d s:%d n:%d r:%d %.*s", which, *state, email->needStatus[(which + 1) % 2], remaining, remaining, data);
#endif

    // ftp.c removes the label when the server shows the session is FTP after all
    if (!email->embedded && !arkime_session_has_protocol(session, "smtp"))
        return ARKIME_PARSER_UNREGISTER;

    // Whatever this side says answers the other side's lines so far
    email->pending[(which + 1) % 2] = 0;

    while (remaining > 0) {
        switch (*state) {
        case EMAIL_AUTHPLAIN:
        case EMAIL_AUTHLOGIN:
        case EMAIL_CMD: {
            if (*data == '\r') {
                (*state)++;
                break;
            }
            g_string_append_c(line, (gchar)*data);
            break;
        }
        case EMAIL_CMD_RETURN: {
#ifdef EMAILDEBUG
            printf("%d %d cmd => %s\n", which, *state, line->str);
#endif
            const uint8_t pending = email->pending[which];
            if (email->pending[which] < 255)
                email->pending[which]++;

            smtp_confirm_reply(session, email, line, which);

            if (email->ntlmAuth & (1 << !which)) {
                if (line->str[0] == '2')
                    arkime_parsers_ntlm_result(session, TRUE);
                else if (line->str[0] == '4' || line->str[0] == '5')
                    arkime_parsers_ntlm_result(session, FALSE);
                email->ntlmAuth = 0;
            }

            smtp_reply(email, line, which);
            smtp_reply_owed(email, which);

            if (email->inNtlmAuth) {
                /* Server "334 TlRMTVN..." or bare client base64 line */
                const char *b = line->str;
                int blen = line->len;
                if (blen > 4 && b[0] == '3' && b[1] == '3' && b[2] == '4' && b[3] == ' ') {
                    b += 4;
                    blen -= 4;
                }
                const int ntlmType = arkime_parsers_ntlm_decode_base64(session, b, blen);
                if (ntlmType) {
                    // The server's reply to an earlier command isn't about a login it hasn't asked for
                    if (ntlmType == 2)
                        email->ntlmChallenge = 1 << which;
                    else if (ntlmType == 3 && email->ntlmChallenge == (1 << !which)) {
                        email->ntlmAuth = 1 << which;
                        email->ntlmChallenge = 0;
                    }
                    *state = EMAIL_CMD;
                    g_string_truncate(line, 0);
                    if (*data != '\n')
                        continue;
                    else
                        break;
                }
                // Anything but the answer cancels the login
                if (email->ntlmChallenge == (1 << !which))
                    email->ntlmChallenge = 0;
            }
            if (email->needStatus[(which + 1) % 2]) {
                email->needStatus[(which + 1) % 2] = 0;
                char tag[200];
                snprintf(tag, sizeof(tag), "smtp:statuscode:%d", atoi(line->str));
                arkime_session_add_tag(session, tag);
                if (line->len > 0)
                    arkime_field_string_add(replyField, session, line->str, MIN((int)line->len, 200), TRUE);
            } else if (strcasecmp(g_strchomp(line->str), "RSET") == 0) {
                // Has no reason to be refused
                smtp_bdat_drop(email, which);
                *state = EMAIL_CMD;
            } else if (strncasecmp(line->str, "MAIL FROM:", 10) == 0) {
                smtp_bdat_reset_on(email, email->resetOk, which);
                *state = EMAIL_CMD;
                arkime_field_string_add_lower(srcField, session, smtp_remove_matching(line->str + 10, '<', '>'), -1);
            } else if (strncasecmp(line->str, "RCPT TO:", 8) == 0) {
                *state = EMAIL_CMD;
                arkime_field_string_add_lower(dstField, session, smtp_remove_matching(line->str + 8, '<', '>'), -1);
            } else if (strncasecmp(line->str, "DATA", 4) == 0) {
                *state = EMAIL_DATA_HEADER;
                smtp_message_start(session, email, which);
            } else if (strncasecmp(line->str, "BDAT", 4) == 0 &&
                       line->len > 5 &&
                       (line->str[4] == ' ' || line->str[4] == '\t')) {
                int bdatN = arkime_atoin(line->str + 5, line->len - 5);
                if (bdatN < 0 || bdatN > (1 << 30)) {
                    arkime_session_add_tag(session, "smtp:bad-bdat");
                    return ARKIME_PARSER_UNREGISTER;
                }
                smtp_bdat_reset_on(email, email->resetBad, which);
                email->inBDAT |= (1 << which);
                email->bdatRemaining[which] = (guint)bdatN + 1;

                // The size can be followed by LAST, on the final chunk of a message
                const char *last = line->str + 5;
                while (*last == ' ' || *last == '\t') last++;
                while (isdigit((uint8_t) * last)) last++;
                while (*last == ' ' || *last == '\t') last++;
                if (strncasecmp(last, "LAST", 4) == 0)
                    email->bdatLast |= (1 << which);
                else
                    email->bdatLast &= ~(1 << which);

                // Carry on where the chunk before stopped, that can be in the middle of a line
                g_string_truncate(line, 0);
                if (email->bdatState[which]) {
                    *state = email->bdatState[which];
                    email->bdatState[which] = 0;
                    if (email->bdatLine[which]) {
                        g_string_append_len(line, email->bdatLine[which]->str, email->bdatLine[which]->len);
                        g_string_truncate(email->bdatLine[which], 0);
                    }
                } else {
                    *state = EMAIL_DATA_HEADER;
                    smtp_message_start(session, email, which);
                }
                if (*data != '\n')
                    continue;
                break;
            } else if (strncasecmp(line->str, "AUTH LOGIN", 10) == 0) {
                arkime_session_add_tag(session, "smtp:authlogin");
                if (line->len > 11) {
                    gsize out_len = 0;
                    if (line->str[11] && line->str[12]) {
                        g_base64_decode_inplace(line->str + 11, &out_len);
                    }
                    if (out_len > 0) {
                        arkime_field_string_add_lower(userField, session, line->str + 11, out_len);
                    }
                    *state = EMAIL_CMD;
                } else {
                    *state = EMAIL_AUTHLOGIN;
                }
            } else if (strncasecmp(line->str, "AUTH PLAIN", 10) == 0) {
                arkime_session_add_tag(session, "smtp:authplain");
                if (line->len > 11) {
                    gsize out_len = 0;
                    if (line->str[11] && line->str[12]) {
                        g_base64_decode_inplace(line->str + 11, &out_len);
                    }
                    const char *base = line->str + 11;
                    const char *nul1 = memchr(base, 0, out_len);
                    if (nul1) {
                        gsize zation = nul1 - base;
                        const char *user = base + zation + 1;
                        gsize auth_remaining = out_len - zation - 1;
                        const char *nul2 = memchr(user, 0, auth_remaining);
                        if (nul2) {
                            arkime_field_string_add_lower(userField, session, (char *)user, nul2 - user);
                        }
                    }
                    *state = EMAIL_CMD;
                } else {
                    *state = EMAIL_AUTHPLAIN;
                }
            } else if (strncasecmp(line->str, "AUTH NTLM", 9) == 0) {
                arkime_session_add_tag(session, "smtp:authntlm");
                email->inNtlmAuth = 1;
                email->ntlmChallenge = 0;
                if (line->len > 10)
                    arkime_parsers_ntlm_decode_base64(session, line->str + 10, line->len - 10);
                *state = EMAIL_CMD;
            } else if (strncasecmp(line->str, "STARTTLS", 8) == 0) {
                arkime_session_add_tag(session, "smtp:starttls");
                *state = EMAIL_TLS;
                email->state[(which + 1) % 2] = EMAIL_TLS_OK;
                email->tlsSkip = pending;
                return 0;
            } else if (strncasecmp(line->str, "HELO ", 5) == 0 ||
                       strncasecmp(line->str, "EHLO ", 5) == 0) {
                smtp_bdat_reset_on(email, email->resetOk, which);
                // ftp.c drops itself when the server answers this as SMTP, a 250 or an enhanced status code
                arkime_field_string_add_lower(helloField, session, line->str + 5, -1);
                *state = EMAIL_CMD;
            } else {
                *state = EMAIL_CMD;
            }

            g_string_truncate(line, 0);
            if (*data != '\n')
                continue;
            break;
        }
        case EMAIL_AUTHLOGIN_RETURN: {
            smtp_reply_owed(email, which);
            gsize out_len = 0;
            if (line->str[0] && line->str[1]) {
                g_base64_decode_inplace(line->str, &out_len);
            }
            if (out_len > 0) {
                arkime_field_string_add_lower(userField, session, line->str, out_len);
            }
            g_string_truncate(line, 0);
            *state = EMAIL_CMD;
            break;
        }
        case EMAIL_AUTHPLAIN_RETURN: {
            smtp_reply_owed(email, which);
            gsize out_len = 0;
            if (line->str[0] && line->str[1]) {
                g_base64_decode_inplace(line->str, &out_len);
            }
            const char *nul1 = memchr(line->str, 0, out_len);
            if (nul1) {
                gsize zation = nul1 - line->str;
                const char *user = line->str + zation + 1;
                gsize auth_remaining = out_len - zation - 1;
                const char *nul2 = memchr(user, 0, auth_remaining);
                if (nul2) {
                    arkime_field_string_add_lower(userField, session, (char *)user, nul2 - user);
                }
            }
            g_string_truncate(line, 0);
            *state = EMAIL_CMD;
            break;
        }
        case EMAIL_DATA_HEADER: {
            if (*data == '\r') {
                *state = EMAIL_DATA_HEADER_RETURN;
                break;
            }
            g_string_append_c(line, (gchar)*data);
            break;
        }
        case EMAIL_DATA_HEADER_RETURN: {
#ifdef EMAILDEBUG
            printf("%d %d header => %s\n", which, *state, line->str);
#endif
            if (!(email->inBDAT & 1 << which) && line->len == 1 && line->str[0] == '.') {
                email->needStatus[which] = 1;
                smtp_reply_owed(email, which);
                *state = EMAIL_CMD;
            } else if (*line->str == 0) {
                *state = EMAIL_DATA;
                if (pluginsCbs & ARKIME_PLUGIN_SMTP_OHC) {
                    arkime_plugins_cb_smtp_ohc(session);
                }
            } else {
                *state = EMAIL_DATA_HEADER_DONE;
            }

            if (*data != '\n')
                continue;
            break;
        }
        case EMAIL_DATA_HEADER_DONE: {
#ifdef EMAILDEBUG
            printf("%d %d header done => %s (%c)\n", which, *state, line->str, *data);
#endif
            *state = EMAIL_DATA_HEADER;

            if (*data == ' ' || *data == '\t') {
                g_string_append_c(line, ' ');
                break;
            }

            const char *colon = strchr(line->str, ':');
            if (!colon) {
                g_string_truncate(line, 0);
                break;
            }

            char *lower = g_ascii_strdown(line->str, colon - line->str);
            HASH_FIND(s_, emailHeaders, lower, emailHeader);

            arkime_field_string_add(hhField, session, lower, colon - line->str, TRUE);

            gboolean is_header_value_consumed = FALSE;

            if (strcmp(lower, "content-transfer-encoding") == 0)
                smtp_text_encoding(email, which, colon + 1, FALSE);

            if (emailHeader) {
                int cpos = colon - line->str + 1;

                if ((long)emailHeader->uw == subField) {
                    if (line->str[8] != ' ') {
                        arkime_session_add_tag(session, "smtp:missing-subject-space");
                        smtp_email_add_encoded(session, subField, line->str + 8, line->len - 8);
                    } else {
                        smtp_email_add_encoded(session, subField, line->str + 9, line->len - 9);
                    }
                } else if ((long)emailHeader->uw == dstField) {
                    smtp_parse_email_addresses(dstField, session, line->str + cpos, line->len - cpos);
                } else if ((long)emailHeader->uw == srcField) {
                    smtp_parse_email_addresses(srcField, session, line->str + cpos, line->len - cpos);
                } else if ((long)emailHeader->uw == replyToField) {
                    smtp_parse_email_addresses(replyToField, session, line->str + cpos, line->len - cpos);
                } else if ((long)emailHeader->uw == idField) {
                    arkime_field_string_add(idField, session, smtp_remove_matching(line->str + cpos, '<', '>'), -1, TRUE);
                } else if ((long)emailHeader->uw == receivedField) {
                    smtp_parse_email_received(session, line->str + cpos, line->len - cpos);
                } else if ((long)emailHeader->uw == ctField) {
                    const char *s = line->str + 13;
                    while (isspace((uint8_t) *s)) s++;

                    arkime_field_string_add(ctField, session, s, -1, TRUE);
                    smtp_text_type(email, which, s);
                    char *boundary = (char *)arkime_memcasestr(s, line->len - (s - line->str), "boundary=", 9);
                    if (boundary && DLL_COUNT(s_, &email->boundaries) < SMTP_MAX_BOUNDARIES) {
                        const char *value = smtp_parse_param_value(boundary + 9);
                        // An empty one would match every line that starts with --
                        if (*value) {
                            ArkimeString_t *string = ARKIME_TYPE_ALLOC0(ArkimeString_t);
                            string->str = g_strdup(value);
                            string->len = strlen(string->str);
                            DLL_PUSH_TAIL(s_, &email->boundaries, string);
                        }
                    }
                } else {
                    smtp_email_add_value(session, (long)emailHeader->uw, line->str + cpos, line->len - cpos);
                }
                is_header_value_consumed = TRUE;
            }

            if (config.smtpIpHeaders && is_header_value_consumed == FALSE) {
                for (int i = 0; config.smtpIpHeaders && config.smtpIpHeaders[i]; i++) {
                    if (strcasecmp(lower, config.smtpIpHeaders[i]) == 0) {
                        int l = strlen(config.smtpIpHeaders[i]);
                        const char *ip = smtp_remove_matching(line->str + l + 1, '[', ']');
                        arkime_field_ip_add_str(ipField, session, ip);
                        is_header_value_consumed = TRUE;
                    }
                }
            }

            if (config.parseSMTPHeaderAll && is_header_value_consumed == FALSE) {
                int cpos = colon - line->str + 1;
                arkime_field_string_add(headerField, session, lower, colon - line->str, TRUE);
                smtp_email_add_value(session, (long)headerValue, line->str + cpos, line->len - cpos);
            }

            if (pluginsCbs & ARKIME_PLUGIN_SMTP_OH) {
                arkime_plugins_cb_smtp_oh(session, lower, colon - line->str, colon + 1, line->len - (colon - line->str) - 1);
            }

            g_free(lower);

            g_string_truncate(line, 0);
            if (*data != '\n')
                continue;
            break;
        }
        case EMAIL_MIME_DATA:
        case EMAIL_DATA: {

            if (*data == '\r') {
                (*state)++;
                break;
            }
            g_string_append_c(line, (gchar)*data);
            break;
        }
        case EMAIL_MIME_DATA_RETURN:
        case EMAIL_DATA_RETURN: {
#ifdef EMAILDEBUG
            printf("%d %d %sdata => %s\n", which, *state, (*state == EMAIL_MIME_DATA_RETURN ? "mime " : ""), line->str);
#endif

            // If not in BDAT end DATA on single .
            if (!(email->inBDAT & 1 << which) && line->len == 1 && line->str[0] == '.') {
                smtp_text_scan(session, email, which, TRUE);
                email->needStatus[which] = 1;
                smtp_reply_owed(email, which);
                *state = EMAIL_CMD;
            } else {
                gboolean        found = FALSE;

                if (line->str[0] == '-' && line->str[1] == '-') {
                    const ArkimeString_t *string;
                    DLL_FOREACH(s_, &email->boundaries, string) {
                        if ((int)line->len >= (int)(string->len + 2) && memcmp(line->str + 2, string->str, string->len) == 0) {
                            found = TRUE;
                            break;
                        }
                    }
                }

                if (found) {
                    if (email->base64Decode & (1 << which)) {
                        uint8_t digest[MD5_DIGEST_LENGTH];
                        char    md5[MD5_DIGEST_LENGTH * 2 + 1];
                        MD5_Final(digest, &email->md5Ctx[which]);
                        arkime_sprint_hex_string(md5, digest, MD5_DIGEST_LENGTH);
                        arkime_field_string_add(md5Field, session, md5, 32, TRUE);
                        if (config.supportSha256) {
                            const char *sha256 = g_checksum_get_string(email->sha256[which]);
                            arkime_field_string_add(sha256Field, session, (char *)sha256, 64, TRUE);
                        }
                    }
                    email->firstInContent |= (1 << which);
                    email->base64Decode &= ~(1 << which);
                    email->state64[which] = 0;
                    email->save64[which] = 0;
                    MD5_Init(&email->md5Ctx[which]);
                    if (config.supportSha256) {
                        g_checksum_reset(email->sha256[which]);
                    }
                    smtp_text_start(session, email, which);
                    *state = EMAIL_MIME;
                } else if (*state == EMAIL_MIME_DATA_RETURN) {
                    if (!(email->base64Decode & (1 << which))) {
                        smtp_text_line(session, email, which, line->str, line->len);
                    } else {
                        guchar buf[20000];
                        if (sizeof(buf) > line->len) {
                            gsize  b = g_base64_decode_step(line->str, line->len, buf,
                                                            &(email->state64[which]),
                                                            &(email->save64[which]));
                            MD5_Update(&email->md5Ctx[which], buf, b);
                            if (config.supportSha256) {
                                g_checksum_update(email->sha256[which], buf, b);
                            }

                            if (email->firstInContent & (1 << which)) {
                                email->firstInContent &= ~(1 << which);
                                arkime_parsers_magic(session, magicField, (char *)buf, b);
                            }
                            if (email->inText & (1 << which))
                                smtp_text_add(session, email, which, (char *)buf, b);
                        }

                    }
                    *state = EMAIL_MIME_DATA;
                } else {
                    smtp_text_line(session, email, which, line->str, line->len);
                    *state = EMAIL_DATA;
                }
            }

            g_string_truncate(line, 0);
            if (*data != '\n')
                continue;
            break;
        }
        case EMAIL_IGNORE: {
            return 0;
        }
        case EMAIL_TLS_OK: {
            if (*data == '\r') {
                *state = EMAIL_TLS_OK_RETURN;
                break;
            }
            g_string_append_c(line, *data);
            break;
        }
        case EMAIL_TLS_OK_RETURN: {
#ifdef EMAILDEBUG
            printf("%d %d tls_ok => %s\n", which, *state, line->str);
#endif
            // 220 goes ahead with TLS, a final 4xx or 5xx refuses it and both
            // sides carry on in the clear. Replies have no tag to match to
            // their command, so the replies owed for commands pipelined before
            // the STARTTLS go by first, whatever they say. Any other line
            // isn't the answer either, so keep waiting
            smtp_confirm_reply(session, email, line, which);
            const gboolean final = line->len >= 3 && (line->len == 3 || line->str[3] != '-');
            if (final && email->tlsSkip > 0) {
                email->tlsSkip--;
                *state = EMAIL_TLS_OK;
            } else if (final && memcmp(line->str, "220", 3) == 0) {
                *state = EMAIL_TLS;
            } else if (final && (line->str[0] == '4' || line->str[0] == '5')) {
                g_string_truncate(email->line[(which + 1) % 2], 0);
                *state = EMAIL_CMD;
                email->state[(which + 1) % 2] = EMAIL_CMD;
            } else {
                *state = EMAIL_TLS_OK;
            }
            g_string_truncate(line, 0);
            if (*data != '\n')
                continue;
            break;
        }
        case EMAIL_TLS: {
#ifdef EMAILDEBUG
            printf("%d %d tls => %d %s\n", which, *state, remaining, data);
#endif
            if (remaining > 5 && memcmp(data, "EHLO ", 5) == 0) {
                g_string_truncate(line, 0);
                *state = EMAIL_CMD;
                email->state[(which + 1) % 2] = EMAIL_CMD_RETURN;
                continue;
            }
            *state = EMAIL_IGNORE;
            arkime_parsers_classify_tcp(session, data, remaining, which);
            return ARKIME_PARSER_UNREGISTER;
        }
        case EMAIL_MIME: {

            if (*data == '\r') {
                *state = EMAIL_MIME_RETURN;
                break;
            }
            g_string_append_c(line, *data);
            break;
        }
        case EMAIL_MIME_RETURN: {
#ifdef EMAILDEBUG
            printf("%d %d mime => %s\n", which, *state, line->str);
#endif
            if (*line->str == 0) {
                *state = EMAIL_MIME_DATA;
                if (email->partFile & (1 << which) && email->partType[which][0])
                    arkime_field_string_add(fctField, session, email->partType[which], -1, TRUE);
            } else if (!(email->inBDAT & 1 << which) && line->len == 1 && line->str[0] == '.') {
                email->needStatus[which] = 1;
                smtp_reply_owed(email, which);
                *state = EMAIL_CMD;
            } else {
                *state = EMAIL_MIME_DONE;
            }

            if (*data != '\n')
                continue;
            break;
        }
        case EMAIL_MIME_DONE: {
#ifdef EMAILDEBUG
            printf("%d %d mime done => %s (%c)\n", which, *state, line->str, *data);
#endif
            *state = EMAIL_MIME;

            if (*data == ' ' || *data == '\t') {
                g_string_append_c(line, *data);
                break;
            }

            if (strncasecmp(line->str, "content-type:", 13) == 0) {
                const char *s = line->str + 13;
                while (isspace((uint8_t) *s)) s++;
                smtp_text_type(email, which, s);
                int typeLen = 0;
                for (; s[typeLen] && s[typeLen] != ';' && !isspace((uint8_t)s[typeLen]) && typeLen < (int)sizeof(email->partType[which]) - 1; typeLen++)
                    email->partType[which][typeLen] = g_ascii_tolower(s[typeLen]);
                email->partType[which][typeLen] = 0;
                char *boundary = (char *)arkime_memcasestr(s, line->len - (s - line->str), "boundary=", 9);
                if (boundary && DLL_COUNT(s_, &email->boundaries) < SMTP_MAX_BOUNDARIES) {
                    const char *value = smtp_parse_param_value(boundary + 9);
                    // An empty one would match every line that starts with --
                    if (*value) {
                        ArkimeString_t *string = ARKIME_TYPE_ALLOC0(ArkimeString_t);
                        string->str = g_strdup(value);
                        string->len = strlen(string->str);
                        DLL_PUSH_TAIL(s_, &email->boundaries, string);
                    }
                }
            } else if (strncasecmp(line->str, "content-disposition:", 20) == 0) {
                const char *s = line->str + 20;
                while (isspace((uint8_t) *s)) s++;
                char *filename = (char *)arkime_memcasestr(s, line->len - (s - line->str), "filename=", 9);
                if (filename) {
                    char *matching = smtp_remove_matching(filename + 9, '"', '"');
                    smtp_email_add_encoded(session, fnField, matching, strlen(matching));
                    email->partFile |= 1 << which;
                }
            } else if (strncasecmp(line->str, "content-transfer-encoding:", 26) == 0) {
                if (arkime_memcasestr(line->str + 26, line->len - 26, "base64", 6)) {
                    email->base64Decode |= (1 << which);
                }
                smtp_text_encoding(email, which, line->str + 26, TRUE);
            }

            g_string_truncate(line, 0);
            if (*data != '\n')
                continue;
            break;
        }
        }

        if (line->len > SMTP_MAX_LINE_LEN) {
            arkime_session_add_tag(session, "smtp:line-too-long");
            return ARKIME_PARSER_UNREGISTER;
        }

        data++;
        remaining--;

        if (email->inBDAT & 1 << which) {
            email->bdatRemaining[which]--;
            if (email->bdatRemaining[which] == 0) {
#ifdef EMAILDEBUG
                printf("%d %d resetting to CMD %s\n", which, *state, line->str);
#endif
                // The other side can change our state in the middle of a chunk with a STARTTLS
                if (!smtp_state_message(*state)) {
                    email->bdatState[which] = 0;
                } else if (email->bdatLast & (1 << which)) {
                    // The message is over but its last line might not have an end, or be a header waiting
                    // to see if the next line continues it, so end the line and add an empty one
                    email->bdatRemaining[which] = 5;
                    if (smtp_parser(session, email, (const uint8_t *)"\r\n\r\n", 4, which) == ARKIME_PARSER_UNREGISTER)
                        return ARKIME_PARSER_UNREGISTER;
                    smtp_text_scan(session, email, which, TRUE);
                } else {
                    email->bdatState[which] = *state;
                    if (!email->bdatLine[which])
                        email->bdatLine[which] = g_string_sized_new(100);
                    g_string_truncate(email->bdatLine[which], 0);
                    g_string_append_len(email->bdatLine[which], line->str, line->len);
                }
                g_string_truncate(line, 0);
                *state = EMAIL_CMD;
                email->inBDAT &=  ~(1 << which);
            }
        }
    }

    return 0;
}
/******************************************************************************/
LOCAL void smtp_free(ArkimeSession_t UNUSED(*session), void *uw)
{
    SMTPInfo_t            *email          = uw;

    g_string_free(email->line[0], TRUE);
    g_string_free(email->line[1], TRUE);
    for (int i = 0; i < 2; i++) {
        if (email->bdatLine[i])
            g_string_free(email->bdatLine[i], TRUE);
        if (email->text[i])
            g_string_free(email->text[i], TRUE);
    }

    if (config.supportSha256) {
        g_checksum_free(email->sha256[0]);
        g_checksum_free(email->sha256[1]);
    }

    smtp_free_boundaries(email);

    ARKIME_TYPE_FREE(SMTPInfo_t, email);
}
/******************************************************************************/
LOCAL SMTPInfo_t *smtp_alloc()
{
    SMTPInfo_t *email = ARKIME_TYPE_ALLOC0(SMTPInfo_t);

    email->line[0] = g_string_sized_new(100);
    email->line[1] = g_string_sized_new(100);

    MD5_Init(&email->md5Ctx[0]);
    MD5_Init(&email->md5Ctx[1]);
    if (config.supportSha256) {
        email->sha256[0] = g_checksum_new(G_CHECKSUM_SHA256);
        email->sha256[1] = g_checksum_new(G_CHECKSUM_SHA256);
    }

    DLL_INIT(s_, &(email->boundaries));
    return email;
}
/******************************************************************************/
LOCAL void smtp_register(ArkimeSession_t *session)
{
    if (arkime_session_has_protocol(session, "smtp"))
        return;

    arkime_session_add_protocol(session, "smtp");

    arkime_parsers_register(session, smtp_parser, smtp_alloc(), smtp_free);
}
/******************************************************************************/
// Another protocol has a mail message that ends with a line with a single ., like POP3.
// Called with a line at a time without its CRLF, uw is a void ** to keep our state in.
// A NULL line frees it.
LOCAL uint32_t smtp_mail_line(ArkimeSession_t *session, const uint8_t *data, int len, void *uw)
{
    SMTPInfo_t **emailp = uw;

    if (!data) {
        if (*emailp)
            smtp_free(session, *emailp);
        *emailp = NULL;
        return 0;
    }

    if (!*emailp) {
        *emailp = smtp_alloc();
        (*emailp)->embedded = 1;
    }

    SMTPInfo_t *email = *emailp;
    if (email->state[0] == EMAIL_CMD) {
        smtp_message_start(session, email, 0);
        email->state[0] = EMAIL_DATA_HEADER;
    }

    // A CR in the middle of a line doesn't end it, or the message could end early and have SMTP commands.
    // A space instead, without it a CR and a dot would look like the end too
    const uint8_t *end = data + len;
    for (const uint8_t *p = data; p < end;) {
        const uint8_t *cr = memchr(p, '\r', end - p);
        if (!cr)
            cr = end;
        if (cr > p && smtp_parser(session, email, p, cr - p, 0) == ARKIME_PARSER_UNREGISTER)
            email->state[0] = EMAIL_IGNORE;
        if (cr < end)
            smtp_parser(session, email, (const uint8_t *)" ", 1, 0);
        p = cr + 1;
    }
    if (smtp_parser(session, email, (const uint8_t *)"\r\n", 2, 0) == ARKIME_PARSER_UNREGISTER)
        email->state[0] = EMAIL_IGNORE;

    if (len == 1 && data[0] == '.') {
        g_string_truncate(email->line[0], 0);
        email->state[0] = EMAIL_CMD;
    }
    return 0;
}
/******************************************************************************/
// Whether a banner has the 4 letter word, in any case and with or without a leading e, as a
// word of its own. Inside a host name doesn't count, an FTP server can be named after one
LOCAL gboolean smtp_banner_word(const uint8_t *data, int len, const char *word)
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
LOCAL void smtp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (len < 5)
        return;

    // Commands are case insensitive, a banner has to say SMTP, or smtp or esmtp as a word
    if (strncasecmp("HELO ", (const char *)data, 5) == 0 ||
        strncasecmp("EHLO ", (const char *)data, 5) == 0 ||
        ((memcmp("220 ", data, 4) == 0 || memcmp("220-", data, 4) == 0) &&
         (g_strstr_len((const char *)data, len, "SMTP") != NULL || smtp_banner_word(data, len, "smtp")))) {
        smtp_register(session);
    }
}
/******************************************************************************/
// On the SMTP ports a session that starts with a reply or a command is SMTP,
// that covers servers that greet with a rejection such as 554 or 421, banners
// that don't mention SMTP, and captures that missed the start of the session
LOCAL void smtp_port_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (len < 4 || arkime_session_has_protocol(session, "smtp"))
        return;

    if (data[0] >= '2' && data[0] <= '5' && isdigit(data[1]) && isdigit(data[2]) && (data[3] == ' ' || data[3] == '-')) {
        smtp_register(session);
        return;
    }

    if (smtp_is_command(data, len))
        smtp_register(session);
}
/******************************************************************************/
void arkime_parser_init()
{
    hostField = arkime_field_define("email", "lotermfield",
                                    "host.email", "Email Hostname", "email.host",
                                    "Email hostnames",
                                    ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                    "aliases", "[\"email.host\"]",
                                    "requiredRight", "emailSearch",
                                    "category", "host",
                                    (char *)NULL);

    arkime_field_define("email", "lotextfield",
                        "host.email.tokens", "Hostname Tokens", "email.hostTokens",
                        "Email Hostname Tokens",
                        ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_FAKE,
                        "aliases", "[\"email.host.tokens\"]",
                        "requiredRight", "emailSearch",
                        (char *)NULL);

    uaField = arkime_field_define("email", "termfield",
                                  "email.x-mailer", "X-Mailer Header", "email.useragent",
                                  "Email X-Mailer header",
                                  ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                  "requiredRight", "emailSearch",
                                  (char *)NULL);

    srcField = arkime_field_define("email", "lotermfield",
                                   "email.src", "Sender", "email.src",
                                   "Email from address",
                                   ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                   "requiredRight", "emailSearch",
                                   "category", "user",
                                   (char *)NULL);

    dstField = arkime_field_define("email", "lotermfield",
                                   "email.dst", "Receiver", "email.dst",
                                   "Email to address",
                                   ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                   "requiredRight", "emailSearch",
                                   "category", "user",
                                   (char *)NULL);

    subField = arkime_field_define("email", "termfield",
                                   "email.subject", "Subject", "email.subject",
                                   "Email subject header",
                                   ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_FORCE_UTF8,
                                   "requiredRight", "emailSearch",
                                   (char *)NULL);

    idField = arkime_field_define("email", "termfield",
                                  "email.message-id", "Id", "email.id",
                                  "Email Message-Id header",
                                  ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                  "requiredRight", "emailSearch",
                                  (char *)NULL);

    ctField = arkime_field_define("email", "termfield",
                                  "email.content-type", "Content-Type", "email.contentType",
                                  "Email content-type header",
                                  ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                  (char *)NULL);

    mvField = arkime_field_define("email", "termfield",
                                  "email.mime-version", "Mime-Version", "email.mimeVersion",
                                  "Email Mime-Version header",
                                  ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                  (char *)NULL);

    fnField = arkime_field_define("email", "termfield",
                                  "email.fn", "Filenames", "email.filename",
                                  "Email attachment filenames",
                                  ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_FORCE_UTF8,
                                  "requiredRight", "emailSearch",
                                  (char *)NULL);

    md5Field = arkime_field_define("email", "termfield",
                                   "email.md5", "Attach MD5s", "email.md5",
                                   "Email attachment MD5s",
                                   ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                   "requiredRight", "emailSearch",
                                   "category", "md5",
                                   (char *)NULL);

    if (config.supportSha256) {
        sha256Field = arkime_field_define("email", "termfield",
                                          "email.sha256", "Attach SHA256s", "email.sha256",
                                          "Email attachment SHA256s",
                                          ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                          "requiredRight", "emailSearch",
                                          "category", "sha256",
                                          "disabled", "true",
                                          (char *)NULL);
    }

    urlField = arkime_field_define("email", "termfield",
                                   "email.url", "URL", "email.url",
                                   "URLs in the text and HTML of emails",
                                   ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_FORCE_UTF8,
                                   "requiredRight", "emailSearch",
                                   (char *)NULL);

    arkime_parsers_add_named_func("smtp_mail_line", smtp_mail_line);

    fctField = arkime_field_define("email", "termfield",
                                   "email.file-content-type", "Attach Content-Type", "email.fileContentType",
                                   "Email attachment content types",
                                   ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                   "requiredRight", "emailSearch",
                                   (char *)NULL);

    ipField = arkime_field_define("email", "ip",
                                  "ip.email", "IP", "email.ip",
                                  "Email IP address",
                                  ARKIME_FIELD_TYPE_IP_GHASH,   ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_IPPRE,
                                  "requiredRight", "emailSearch",
                                  "category", "ip",
                                  (char *)NULL);

    hhField = arkime_field_define("email", "lotermfield",
                                  "email.has-header", "Header", "email.header",
                                  "Email has the header set",
                                  ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                  "requiredRight", "emailSearch",
                                  (char *)NULL);

    headerField = arkime_field_define("email", "termfield",
                                      "email.has-header.name", "Header Field", "email.headerField", "Email has the header field set",
                                      ARKIME_FIELD_TYPE_STR_ARRAY, ARKIME_FIELD_FLAG_NODB,
                                      (char *)NULL);

    headerValue = arkime_field_define("email", "termfield",
                                      "email.has-header.value", "Header Value", "email.headerValue", "Email has the header value",
                                      ARKIME_FIELD_TYPE_STR_ARRAY, ARKIME_FIELD_FLAG_CNT,
                                      "requiredRight", "emailSearch",
                                      (char *)NULL);

    magicField = arkime_field_define("email", "termfield",
                                     "email.bodymagic", "Body Magic", "email.bodyMagic",
                                     "The content type of body determined by libfile/magic",
                                     ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                     (char *)NULL);

    replyField = arkime_field_define("email", "termfield",
                                     "email.reply", "Server Reply", "email.reply",
                                     "SMTP server reply lines to MAIL, RCPT and DATA",
                                     ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                     "requiredRight", "emailSearch",
                                     (char *)NULL);

    helloField = arkime_field_define("email", "lotermfield",
                                     "email.smtp-hello", "SMTP Hello", "email.smtpHello",
                                     "SMTP HELO/EHLO",
                                     ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                     "requiredRight", "emailSearch",
                                     (char *)NULL);

    HASH_INIT(s_, emailHeaders, arkime_string_hash, arkime_string_cmp);
    arkime_config_add_header(&emailHeaders, "cc", dstField);
    arkime_config_add_header(&emailHeaders, "to", dstField);
    arkime_config_add_header(&emailHeaders, "from", srcField);
    arkime_config_add_header(&emailHeaders, "message-id", idField);
    arkime_config_add_header(&emailHeaders, "content-type", ctField);
    arkime_config_add_header(&emailHeaders, "subject", subField);
    arkime_config_add_header(&emailHeaders, "x-mailer", uaField);
    arkime_config_add_header(&emailHeaders, "user-agent", uaField);
    arkime_config_add_header(&emailHeaders, "mime-version", mvField);
    arkime_config_add_header(&emailHeaders, "received", receivedField);
    arkime_config_load_header("headers-email", "email", "Email header ", "email.", NULL, "email.header-", &emailHeaders, 0);

    // Built in after the config so an existing [headers-email] definition keeps its field
    ArkimeString_t *hstring;
    HASH_FIND(s_, emailHeaders, "date", hstring);
    if (!hstring) {
        dateField = arkime_field_define("email", "termfield",
                                        "email.date", "Date", "email.date",
                                        "Email Date header",
                                        ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                        "requiredRight", "emailSearch",
                                        (char *)NULL);
        arkime_config_add_header(&emailHeaders, "date", dateField);
    }

    HASH_FIND(s_, emailHeaders, "reply-to", hstring);
    if (!hstring) {
        replyToField = arkime_field_define("email", "lotermfield",
                                           "email.reply-to", "Reply-To", "email.replyTo",
                                           "Email Reply-To address",
                                           ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                           "requiredRight", "emailSearch",
                                           (char *)NULL);
        arkime_config_add_header(&emailHeaders, "reply-to", replyToField);
    }

    HASH_FIND(s_, emailHeaders, "in-reply-to", hstring);
    if (!hstring) {
        inReplyToField = arkime_field_define("email", "termfield",
                                             "email.in-reply-to", "In-Reply-To", "email.inReplyTo",
                                             "Email In-Reply-To header",
                                             ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                             "requiredRight", "emailSearch",
                                             (char *)NULL);
        arkime_config_add_header(&emailHeaders, "in-reply-to", inReplyToField);
    }

    arkime_parsers_classifier_register_tcp("smtp", NULL, 0, (uint8_t *)"HELO", 4, smtp_classify);
    arkime_parsers_classifier_register_tcp("smtp", NULL, 0, (uint8_t *)"EHLO", 4, smtp_classify);
    arkime_parsers_classifier_register_tcp("smtp", NULL, 0, (uint8_t *)"helo", 4, smtp_classify);
    arkime_parsers_classifier_register_tcp("smtp", NULL, 0, (uint8_t *)"ehlo", 4, smtp_classify);
    arkime_parsers_classifier_register_port("smtp", NULL, 25, ARKIME_PARSERS_PORT_TCP, smtp_port_classify);
    arkime_parsers_classifier_register_port("smtp", NULL, 587, ARKIME_PARSERS_PORT_TCP, smtp_port_classify);
    arkime_parsers_classifier_register_tcp("smtp", NULL, 0, (uint8_t *)"220 ", 4, smtp_classify);
    arkime_parsers_classifier_register_tcp("smtp", NULL, 0, (uint8_t *)"220-", 4, smtp_classify);
}
