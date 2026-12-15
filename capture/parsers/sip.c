/* Copyright 2026 Andy Wick. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * SIP (Session Initiation Protocol) parser
 * RFC 3261
 *
 * SDP body parsing (RFC 8866):
 * When a SIP message has an application/sdp body, on its own or as a
 * part of a multipart body, the connection (c=), media (m=) and
 * rtpmap attribute lines are used to save the offered or answered
 * RTP media addresses, ports and codecs.
 */
#include "arkime.h"
#include "rtp_info.h"

extern ArkimeConfig_t config;

LOCAL int methodField;
LOCAL int statusCodeField;
LOCAL int callIdField;
LOCAL int fromField;
LOCAL int toField;
LOCAL int userAgentField;
LOCAL int viaField;
LOCAL int contactField;
LOCAL int userField;

LOCAL int mediaIpField;
LOCAL int mediaPortField;
LOCAL int codecField;

// What the Content-Type header says the body is
#define SIP_BODY_SDP       1
#define SIP_BODY_MULTIPART 2

/******************************************************************************/
// Find end of line, return length including CRLF or -1 if not found
LOCAL int sip_find_line(const uint8_t *data, int len, int *lineLen)
{
    for (int i = 0; i < len; i++) {
        if (data[i] == '\r' && i + 1 < len && data[i + 1] == '\n') {
            *lineLen = i;
            return i + 2;
        }
        if (data[i] == '\n') {
            *lineLen = i;
            return i + 1;
        }
    }
    return -1;
}

/******************************************************************************/
// Extract user part from SIP URI: sip:user@host or "Name" <sip:user@host>
LOCAL void sip_extract_user(ArkimeSession_t *session, const char *value, int valueLen)
{
    // Find sip: or sips:
    const char *sipUri = arkime_memcasestr(value, valueLen, "sip:", 4);
    if (!sipUri) {
        sipUri = arkime_memcasestr(value, valueLen, "sips:", 5);
        if (!sipUri)
            return;
        sipUri += 5;
    } else {
        sipUri += 4;
    }

    int remaining = valueLen - (sipUri - value);
    if (remaining <= 0)
        return;

    // Find @ to get user part
    int userLen = 0;
    for (int i = 0; i < remaining; i++) {
        if (sipUri[i] == '@') {
            userLen = i;
            break;
        }
        if (sipUri[i] == '>' || sipUri[i] == ';' || sipUri[i] == ' ')
            break;
    }

    if (userLen > 0) {
        arkime_field_string_add(userField, session, sipUri, userLen, TRUE);
    }
}

/******************************************************************************/
// Next space separated token, returns its length and moves str past it
LOCAL int sip_sdp_token(const char **str, int *len, const char **token)
{
    while (*len > 0 && **str == ' ') {
        (*str)++;
        (*len)--;
    }

    *token = *str;

    int n = 0;
    while (n < *len && (*str)[n] != ' ')
        n++;

    *str += n;
    *len -= n;
    return n;
}

/******************************************************************************/
// Encoding names aren't case sensitive, save them in upper case
LOCAL void sip_sdp_codec(ArkimeSession_t *session, const char *name, int len)
{
    char codec[32];

    if (len <= 0 || len >= (int)sizeof(codec))
        return;

    for (int i = 0; i < len; i++)
        codec[i] = g_ascii_toupper(name[i]);
    codec[len] = 0;

    // DTMF and comfort noise ride along with a codec, they aren't one
    if (strcmp(codec, "TELEPHONE-EVENT") == 0 || strcmp(codec, "CN") == 0)
        return;

    arkime_field_string_add(codecField, session, codec, len, TRUE);
}

/******************************************************************************/
// c=IN IP4 <address>[/<ttl>[/<count>]] or c=IN IP6 <address>[/<count>]
LOCAL void sip_sdp_connection(ArkimeSession_t *session, const char *val, int valLen)
{
    const char *token;
    int         n;

    n = sip_sdp_token(&val, &valLen, &token);
    if (n != 2 || memcmp(token, "IN", 2) != 0)
        return;

    n = sip_sdp_token(&val, &valLen, &token);
    if (n != 3 || (memcmp(token, "IP4", 3) != 0 && memcmp(token, "IP6", 3) != 0))
        return;

    n = sip_sdp_token(&val, &valLen, &token);

    char addr[INET6_ADDRSTRLEN];
    int  addrLen = 0;
    while (addrLen < n && token[addrLen] != '/')
        addrLen++;

    if (addrLen == 0 || addrLen >= (int)sizeof(addr))
        return;

    memcpy(addr, token, addrLen);
    addr[addrLen] = 0;

    // The address can be a hostname, which isn't saved
    arkime_field_ip_add_str(mediaIpField, session, addr);
}

/******************************************************************************/
// m=<media> <port>[/<count>] <proto> <fmt> ...
// Returns 1 if this is a RTP media description that is in use
LOCAL int sip_sdp_media(ArkimeSession_t *session, const char *val, int valLen)
{
    const char *token;
    int         n;

    // audio, video, text, ...
    sip_sdp_token(&val, &valLen, &token);

    n = sip_sdp_token(&val, &valLen, &token);
    const int port = arkime_atoin(token, n);

    // RTP/AVP, RTP/SAVP, RTP/AVPF, RTP/SAVPF, UDP/TLS/RTP/SAVPF, TCP/RTP/AVP, ...
    n = sip_sdp_token(&val, &valLen, &token);
    if (!arkime_memstr(token, n, "RTP/", 4))
        return 0;

    // A port of 0 is a rejected or disabled stream
    if (port <= 0 || port > 65535)
        return 0;

    arkime_field_int_add(mediaPortField, session, port);

    // Static payload types don't need a rtpmap
    while ((n = sip_sdp_token(&val, &valLen, &token)) > 0) {
        if (n > 2 || !isdigit((uint8_t)token[0]) || !isdigit((uint8_t)token[n - 1]))
            continue;
        const int pt = arkime_atoin(token, n);
        if (pt < RTP_STATIC_PT_MAX && rtpStaticPT[pt].name)
            sip_sdp_codec(session, rtpStaticPT[pt].name, strlen(rtpStaticPT[pt].name));
    }

    return 1;
}

/******************************************************************************/
// a=rtpmap:<payload type> <encoding name>/<clock rate>[/<encoding parameters>]
LOCAL void sip_sdp_rtpmap(ArkimeSession_t *session, const char *val, int valLen)
{
    const char *token;
    int         n;

    sip_sdp_token(&val, &valLen, &token);
    n = sip_sdp_token(&val, &valLen, &token);

    int nameLen = 0;
    while (nameLen < n && token[nameLen] != '/')
        nameLen++;

    sip_sdp_codec(session, token, nameLen);
}

/******************************************************************************/
// Save the address, port and codecs of the RTP media in a SDP body
LOCAL void sip_parse_sdp(ArkimeSession_t *session, const uint8_t *body, int bodyLen)
{
    int offset = 0;
    int inMedia = 0;
    int isRtp = 0;

    while (offset < bodyLen) {
        const char *line = (const char *)body + offset;
        int         lineLen = 0;
        int         consumed = sip_find_line(body + offset, bodyLen - offset, &lineLen);

        // The last line might not have a line ending
        if (consumed < 0)
            consumed = lineLen = bodyLen - offset;
        offset += consumed;

        if (lineLen < 3 || line[1] != '=')
            continue;

        const char *val = line + 2;
        const int   valLen = lineLen - 2;

        switch (line[0]) {
        case 'c':
            // Session level, or for a RTP media description
            if (!inMedia || isRtp)
                sip_sdp_connection(session, val, valLen);
            break;
        case 'm':
            inMedia = 1;
            isRtp = sip_sdp_media(session, val, valLen);
            break;
        case 'a':
            if (isRtp && valLen > 7 && memcmp(val, "rtpmap:", 7) == 0)
                sip_sdp_rtpmap(session, val + 7, valLen - 7);
            break;
        }
    }
}

/******************************************************************************/
LOCAL void sip_parse_body(ArkimeSession_t *session, const uint8_t *body, int bodyLen, int bodyType)
{
    if (bodyType == SIP_BODY_MULTIPART) {
        // Start at the SDP part, lines of any later parts aren't SDP lines
        const uint8_t *sdp = (const uint8_t *)arkime_memcasestr((const char *)body, bodyLen, "application/sdp", 15);
        if (!sdp)
            return;
        bodyLen -= sdp - body;
        body = sdp;
    }

    sip_parse_sdp(session, body, bodyLen);
}

/******************************************************************************/
// Parse SIP header, return Content-Length value if found, -1 otherwise
// Sets bodyType if the header is a Content-Type that has SDP
LOCAL int sip_parse_header(ArkimeSession_t *session, const uint8_t *line, int lineLen, int *bodyType)
{
    // Find colon
    int colonPos = -1;
    for (int i = 0; i < lineLen; i++) {
        if (line[i] == ':') {
            colonPos = i;
            break;
        }
    }

    // Header name may have whitespace before the colon
    int nameLen = colonPos;
    while (nameLen > 0 && (line[nameLen - 1] == ' ' || line[nameLen - 1] == '\t'))
        nameLen--;

    if (nameLen <= 0)
        return -1;

    // Skip whitespace after colon
    int valueStart = colonPos + 1;
    while (valueStart < lineLen && (line[valueStart] == ' ' || line[valueStart] == '\t'))
        valueStart++;

    // Check for empty value
    if (valueStart >= lineLen)
        return -1;

    int valueLen = lineLen - valueStart;

    const char *name = (char *)line;
    const char *value = (char *)line + valueStart;

    // Match headers (including compact forms from RFC 3261)
    if ((nameLen == 7 && strncasecmp(name, "Call-ID", 7) == 0) ||
        (nameLen == 1 && (*name == 'i' || *name == 'I'))) {
        arkime_field_string_add(callIdField, session, value, valueLen, TRUE);
    } else if ((nameLen == 4 && strncasecmp(name, "From", 4) == 0) ||
               (nameLen == 1 && (*name == 'f' || *name == 'F'))) {
        arkime_field_string_add(fromField, session, value, valueLen, TRUE);
        sip_extract_user(session, value, valueLen);
    } else if ((nameLen == 2 && strncasecmp(name, "To", 2) == 0) ||
               (nameLen == 1 && (*name == 't' || *name == 'T'))) {
        arkime_field_string_add(toField, session, value, valueLen, TRUE);
        sip_extract_user(session, value, valueLen);
    } else if (nameLen == 10 && strncasecmp(name, "User-Agent", 10) == 0) {
        arkime_field_string_add(userAgentField, session, value, valueLen, TRUE);
    } else if ((nameLen == 3 && strncasecmp(name, "Via", 3) == 0) ||
               (nameLen == 1 && (*name == 'v' || *name == 'V'))) {
        arkime_field_string_add(viaField, session, value, valueLen, TRUE);
    } else if ((nameLen == 7 && strncasecmp(name, "Contact", 7) == 0) ||
               (nameLen == 1 && (*name == 'm' || *name == 'M'))) {
        arkime_field_string_add(contactField, session, value, valueLen, TRUE);
    } else if (nameLen == 13 && strncasecmp(name, "Authorization", 13) == 0) {
        // Extract username from Digest auth
        const char *userPtr = arkime_memcasestr(value, valueLen, "username=\"", 10);
        if (userPtr) {
            userPtr += 10;
            int remaining = valueLen - (userPtr - value);
            for (int i = 0; i < remaining; i++) {
                if (userPtr[i] == '"') {
                    arkime_field_string_add(userField, session, userPtr, i, TRUE);
                    break;
                }
            }
        }
    } else if ((nameLen == 14 && strncasecmp(name, "Content-Length", 14) == 0) ||
               (nameLen == 1 && (*name == 'l' || *name == 'L'))) {
        return arkime_atoin(value, valueLen);
    } else if ((nameLen == 12 && strncasecmp(name, "Content-Type", 12) == 0) ||
               (nameLen == 1 && (*name == 'c' || *name == 'C'))) {
        if (valueLen >= 15 && strncasecmp(value, "application/sdp", 15) == 0)
            *bodyType = SIP_BODY_SDP;
        else if (valueLen >= 10 && strncasecmp(value, "multipart/", 10) == 0)
            *bodyType = SIP_BODY_MULTIPART;
    }

    return -1;
}

/******************************************************************************/
// Check if valid SIP method, switch on first char for efficiency
LOCAL int sip_is_method(const char *method, int methodLen)
{
    switch (method[0]) {
    case 'A':
        if (methodLen == 3 && memcmp(method, "ACK", 3) == 0)
            return 1;
        break;
    case 'B':
        if (methodLen == 3 && memcmp(method, "BYE", 3) == 0)
            return 1;
        break;
    case 'C':
        if (methodLen == 6 && memcmp(method, "CANCEL", 6) == 0)
            return 1;
        break;
    case 'I':
        if (methodLen == 6 && memcmp(method, "INVITE", 6) == 0)
            return 1;
        if (methodLen == 4 && memcmp(method, "INFO", 4) == 0)
            return 1;
        break;
    case 'M':
        if (methodLen == 7 && memcmp(method, "MESSAGE", 7) == 0)
            return 1;
        break;
    case 'N':
        if (methodLen == 6 && memcmp(method, "NOTIFY", 6) == 0)
            return 1;
        break;
    case 'O':
        if (methodLen == 7 && memcmp(method, "OPTIONS", 7) == 0)
            return 1;
        break;
    case 'P':
        if (methodLen == 5 && memcmp(method, "PRACK", 5) == 0)
            return 1;
        if (methodLen == 7 && memcmp(method, "PUBLISH", 7) == 0)
            return 1;
        break;
    case 'R':
        if (methodLen == 8 && memcmp(method, "REGISTER", 8) == 0)
            return 1;
        if (methodLen == 5 && memcmp(method, "REFER", 5) == 0)
            return 1;
        break;
    case 'S':
        if (methodLen == 9 && memcmp(method, "SUBSCRIBE", 9) == 0)
            return 1;
        break;
    case 'U':
        if (methodLen == 6 && memcmp(method, "UPDATE", 6) == 0)
            return 1;
        break;
    }
    return 0;
}

/******************************************************************************/
// Parse SIP request line: "METHOD uri SIP/2.0"
LOCAL int sip_parse_request(ArkimeSession_t *session, const uint8_t *line, int lineLen)
{
    // Find first space
    int methodEnd = -1;
    for (int i = 0; i < lineLen && i < 20; i++) {
        if (line[i] == ' ') {
            methodEnd = i;
            break;
        }
    }

    if (methodEnd <= 0)
        return -1;

    const char *method = (char *)line;
    if (!sip_is_method(method, methodEnd))
        return -1;

    // Verify the request line contains SIP/2.0
    if (lineLen < methodEnd + 10)
        return -1;

    if (!arkime_memstr((char *)line, lineLen, "SIP/2.0", 7))
        return -1;

    arkime_field_string_add(methodField, session, method, methodEnd, TRUE);
    return 0;
}

/******************************************************************************/
// Parse SIP response line: "SIP/2.0 200 OK"
LOCAL int sip_parse_response(ArkimeSession_t *session, const uint8_t *line, int lineLen)
{
    if (lineLen < 12)
        return -1;

    if (memcmp(line, "SIP/2.0 ", 8) != 0)
        return -1;

    int statusCode = arkime_atoin((char *)line + 8, lineLen - 8);
    if (statusCode >= 100 && statusCode < 700) {
        arkime_field_int_add(statusCodeField, session, statusCode);
        arkime_session_confirm_protocol(session, "sip");
    }

    return 0;
}

/******************************************************************************/
// Process SIP message headers, return Content-Length (0 if not found), set isResponse,
// bodyType if the body has SDP and bodyOffset to where the body starts in data
LOCAL int sip_process(ArkimeSession_t *session, const uint8_t *data, int len, int *isResponse, int *bodyType, int *bodyOffset)
{
    int offset = 0;
    int isFirst = 1;
    int contentLength = 0;
    *isResponse = 0;
    *bodyType = 0;
    *bodyOffset = len;

    // Skip CRLF keepalives before the start line
    while (offset < len && (data[offset] == '\r' || data[offset] == '\n'))
        offset++;

    while (offset < len) {
        int lineLen = 0;
        int consumed = sip_find_line(data + offset, len - offset, &lineLen);

        if (consumed < 0)
            break;

        if (lineLen == 0) {
            // Empty line - end of headers
            *bodyOffset = offset + consumed;
            break;
        }

        if (isFirst) {
            isFirst = 0;
            if (lineLen >= 7 && memcmp(data + offset, "SIP/2.0", 7) == 0) {
                sip_parse_response(session, data + offset, lineLen);
                *isResponse = 1;
            } else {
                sip_parse_request(session, data + offset, lineLen);
            }
        } else {
            int cl = sip_parse_header(session, data + offset, lineLen, bodyType);
            if (cl >= 0)
                contentLength = cl;
        }

        offset += consumed;
    }

    return contentLength;
}

/******************************************************************************/
LOCAL int sip_udp_parser(ArkimeSession_t *session, void *UNUSED(uw), const uint8_t *data, int len, int UNUSED(which))
{
    int isResponse;
    int bodyType;
    int bodyOffset;
    int contentLength = sip_process(session, data, len, &isResponse, &bodyType, &bodyOffset);

    if (bodyType && bodyOffset < len) {
        // Without a Content-Length the body is the rest of the datagram
        int bodyLen = len - bodyOffset;
        if (contentLength > 0 && contentLength < bodyLen)
            bodyLen = contentLength;
        sip_parse_body(session, data + bodyOffset, bodyLen, bodyType);
    }

    return 0;
}

/******************************************************************************/
LOCAL int sip_tcp_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int len, int which)
{
    ArkimeParserBuf_t *sip = uw;

    if (arkime_parser_buf_add(sip, which, data, len) < 0) {
        arkime_session_add_tag(session, "sip:headers-too-long");
        return ARKIME_PARSER_UNREGISTER;
    }

    int messages = 0;

    // Find double CRLF to detect end of message headers
    while (sip->len[which] > 0) {
        // Waiting on the whole SDP body of the last message, state is its length and type
        if (sip->state[which]) {
            const int bodyLen = sip->state[which] >> 2;
            if (sip->len[which] < bodyLen)
                break;
            sip_parse_body(session, sip->buf[which], bodyLen, sip->state[which] & 0x3);
            arkime_parser_buf_del(sip, which, bodyLen);
            sip->state[which] = 0;
            continue;
        }

        if (sip->len[which] <= 4)
            break;

        // Skip CRLF keepalives between messages
        int skip = 0;
        while (skip < sip->len[which] && (sip->buf[which][skip] == '\r' || sip->buf[which][skip] == '\n'))
            skip++;
        if (skip > 0) {
            arkime_parser_buf_del(sip, which, skip);
            continue;
        }

        // Look for end of headers
        int endPos = -1;
        for (int i = 0; i < sip->len[which] - 3; i++) {
            if (sip->buf[which][i] == '\r' && sip->buf[which][i + 1] == '\n' &&
                sip->buf[which][i + 2] == '\r' && sip->buf[which][i + 3] == '\n') {
                endPos = i + 4;
                break;
            }
        }

        if (endPos < 0) {
            // No header terminator yet; if the buffer is full it never will fit
            if (sip->len[which] >= sip->bufMax) {
                arkime_session_add_tag(session, "sip:headers-too-long");
                return ARKIME_PARSER_UNREGISTER;
            }
            break;
        }

        int isResponse = 0;
        int bodyType = 0;
        int bodyOffset = 0;
        int contentLength = sip_process(session, sip->buf[which], endPos, &isResponse, &bodyType, &bodyOffset);
        messages++;

        // Delete headers
        arkime_parser_buf_del(sip, which, endPos);

        // Buffer a SDP body that will fit, skip any other body
        if (bodyType && contentLength > 0 && contentLength <= sip->bufMax / 2) {
            sip->state[which] = (contentLength << 2) | bodyType;
        } else if (contentLength > 0) {
            arkime_parser_buf_skip(sip, which, contentLength);
        }
    }

    // Give up on streams that stop producing sip messages, a body being skipped is still progress
    if (messages > 0 || sip->skipping[which] > 0 || sip->state[which]) {
        sip->version = 0;
    } else if (++sip->version > 200) {
        return ARKIME_PARSER_UNREGISTER;
    }

    return 0;
}

/******************************************************************************/
LOCAL void sip_udp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (arkime_session_has_protocol(session, "sip"))
        return;

    if (len < 12)
        return;

    // Verify SIP/2.0 is on the request/status line, skipping leading CRLF keepalives
    const char *start = (const char *)data;
    const char *end = start + MIN(len, 200);
    while (start + 2 <= end && start[0] == '\r' && start[1] == '\n')
        start += 2;
    const char *sip20 = arkime_memstr(start, end - start, "SIP/2.0", 7);
    const char *crlf = arkime_memstr(start, end - start, "\r\n", 2);
    if (!sip20 || (crlf && crlf < sip20))
        return;

    arkime_session_add_protocol(session, "sip");
    arkime_parsers_register(session, sip_udp_parser, NULL, NULL);
}

/******************************************************************************/
LOCAL void sip_tcp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (arkime_session_has_protocol(session, "sip"))
        return;

    if (len < 12)
        return;

    // Verify SIP/2.0 is on the request/status line, skipping leading CRLF keepalives
    const char *start = (const char *)data;
    const char *end = start + MIN(len, 200);
    while (start + 2 <= end && start[0] == '\r' && start[1] == '\n')
        start += 2;
    const char *sip20 = arkime_memstr(start, end - start, "SIP/2.0", 7);
    const char *crlf = arkime_memstr(start, end - start, "\r\n", 2);
    if (!sip20 || (crlf && crlf < sip20))
        return;

    arkime_session_add_protocol(session, "sip");

    ArkimeParserBuf_t *sip = arkime_parser_buf_create();
    arkime_parsers_register(session, sip_tcp_parser, sip, arkime_parser_buf_session_free);
}

/******************************************************************************/
void arkime_parser_init()
{
    methodField = arkime_field_define("sip", "termfield",
                                      "sip.method", "Method", "sip.method",
                                      "SIP method (INVITE, BYE, REGISTER, etc.)",
                                      ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    statusCodeField = arkime_field_define("sip", "integer",
                                          "sip.statuscode", "Status Code", "sip.statuscode",
                                          "SIP response status codes",
                                          ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                          (char *)NULL);

    callIdField = arkime_field_define("sip", "termfield",
                                      "sip.callid", "Call ID", "sip.callid",
                                      "SIP Call-ID header",
                                      ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    fromField = arkime_field_define("sip", "termfield",
                                    "sip.from", "From", "sip.from",
                                    "SIP From header",
                                    ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                    (char *)NULL);

    toField = arkime_field_define("sip", "termfield",
                                  "sip.to", "To", "sip.to",
                                  "SIP To header",
                                  ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                  (char *)NULL);

    userAgentField = arkime_field_define("sip", "termfield",
                                         "sip.user-agent", "User-Agent", "sip.useragent",
                                         "SIP User-Agent header",
                                         ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                         (char *)NULL);

    viaField = arkime_field_define("sip", "termfield",
                                   "sip.via", "Via", "sip.via",
                                   "SIP Via headers",
                                   ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                   (char *)NULL);

    contactField = arkime_field_define("sip", "termfield",
                                       "sip.contact", "Contact", "sip.contact",
                                       "SIP Contact header",
                                       ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    userField = arkime_field_define("sip", "termfield",
                                    "sip.user", "User", "sip.user",
                                    "SIP user from URI or auth",
                                    ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                    "category", "user",
                                    (char *)NULL);

    mediaIpField = arkime_field_define("sip", "ip",
                                       "sip.media-ip", "Media IP", "sip.mediaIp",
                                       "RTP media addresses offered or answered in SDP",
                                       ARKIME_FIELD_TYPE_IP_GHASH, ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    mediaPortField = arkime_field_define("sip", "integer",
                                         "sip.media-port", "Media Port", "sip.mediaPort",
                                         "RTP media ports offered or answered in SDP",
                                         ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                         "category", "port",
                                         (char *)NULL);

    codecField = arkime_field_define("sip", "uptermfield",
                                     "sip.codec", "Codec", "sip.codec",
                                     "RTP codecs offered or answered in SDP",
                                     ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                     (char *)NULL);

    // UDP classifiers
    arkime_parsers_classifier_register_udp("sip", NULL, 0, (uint8_t *)"SIP/2.0", 7, sip_udp_classify);
    // Any request line, the classify functions verify SIP/2.0 is present
    arkime_parsers_classifier_register_udp("sip", NULL, 0, (uint8_t *)"INVITE ", 7, sip_udp_classify);
    arkime_parsers_classifier_register_udp("sip", NULL, 0, (uint8_t *)"ACK ", 4, sip_udp_classify);
    arkime_parsers_classifier_register_udp("sip", NULL, 0, (uint8_t *)"BYE ", 4, sip_udp_classify);
    arkime_parsers_classifier_register_udp("sip", NULL, 0, (uint8_t *)"CANCEL ", 7, sip_udp_classify);
    arkime_parsers_classifier_register_udp("sip", NULL, 0, (uint8_t *)"OPTIONS ", 8, sip_udp_classify);
    arkime_parsers_classifier_register_udp("sip", NULL, 0, (uint8_t *)"REGISTER ", 9, sip_udp_classify);
    arkime_parsers_classifier_register_udp("sip", NULL, 0, (uint8_t *)"PRACK ", 6, sip_udp_classify);
    arkime_parsers_classifier_register_udp("sip", NULL, 0, (uint8_t *)"SUBSCRIBE ", 10, sip_udp_classify);
    arkime_parsers_classifier_register_udp("sip", NULL, 0, (uint8_t *)"NOTIFY ", 7, sip_udp_classify);
    arkime_parsers_classifier_register_udp("sip", NULL, 0, (uint8_t *)"PUBLISH ", 8, sip_udp_classify);
    arkime_parsers_classifier_register_udp("sip", NULL, 0, (uint8_t *)"INFO ", 5, sip_udp_classify);
    arkime_parsers_classifier_register_udp("sip", NULL, 0, (uint8_t *)"REFER ", 6, sip_udp_classify);
    arkime_parsers_classifier_register_udp("sip", NULL, 0, (uint8_t *)"MESSAGE ", 8, sip_udp_classify);
    arkime_parsers_classifier_register_udp("sip", NULL, 0, (uint8_t *)"UPDATE ", 7, sip_udp_classify);
    arkime_parsers_classifier_register_udp("sip", NULL, 0, (uint8_t *)"\r\n", 2, sip_udp_classify);

    // TCP classifiers
    arkime_parsers_classifier_register_tcp("sip", NULL, 0, (uint8_t *)"SIP/2.0", 7, sip_tcp_classify);
    // Any request line, the classify functions verify SIP/2.0 is present
    arkime_parsers_classifier_register_tcp("sip", NULL, 0, (uint8_t *)"INVITE ", 7, sip_tcp_classify);
    arkime_parsers_classifier_register_tcp("sip", NULL, 0, (uint8_t *)"ACK ", 4, sip_tcp_classify);
    arkime_parsers_classifier_register_tcp("sip", NULL, 0, (uint8_t *)"BYE ", 4, sip_tcp_classify);
    arkime_parsers_classifier_register_tcp("sip", NULL, 0, (uint8_t *)"CANCEL ", 7, sip_tcp_classify);
    arkime_parsers_classifier_register_tcp("sip", NULL, 0, (uint8_t *)"OPTIONS ", 8, sip_tcp_classify);
    arkime_parsers_classifier_register_tcp("sip", NULL, 0, (uint8_t *)"REGISTER ", 9, sip_tcp_classify);
    arkime_parsers_classifier_register_tcp("sip", NULL, 0, (uint8_t *)"PRACK ", 6, sip_tcp_classify);
    arkime_parsers_classifier_register_tcp("sip", NULL, 0, (uint8_t *)"SUBSCRIBE ", 10, sip_tcp_classify);
    arkime_parsers_classifier_register_tcp("sip", NULL, 0, (uint8_t *)"NOTIFY ", 7, sip_tcp_classify);
    arkime_parsers_classifier_register_tcp("sip", NULL, 0, (uint8_t *)"PUBLISH ", 8, sip_tcp_classify);
    arkime_parsers_classifier_register_tcp("sip", NULL, 0, (uint8_t *)"INFO ", 5, sip_tcp_classify);
    arkime_parsers_classifier_register_tcp("sip", NULL, 0, (uint8_t *)"REFER ", 6, sip_tcp_classify);
    arkime_parsers_classifier_register_tcp("sip", NULL, 0, (uint8_t *)"MESSAGE ", 8, sip_tcp_classify);
    arkime_parsers_classifier_register_tcp("sip", NULL, 0, (uint8_t *)"UPDATE ", 7, sip_tcp_classify);
    arkime_parsers_classifier_register_tcp("sip", NULL, 0, (uint8_t *)"\r\n", 2, sip_tcp_classify);
}
