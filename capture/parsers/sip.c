/* Copyright 2026 Andy Wick. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * SIP (Session Initiation Protocol) parser
 * RFC 3261
 *
 * SDP body parsing (RFC 4566):
 * When a SIP message carries a session/sdp body (Content-Type:
 * application/sdp), the body is scanned for the connection field
 * (c=) and media description lines (m=) so that the negotiated
 * media IP, port, and codec can be indexed.
 */
#include "arkime.h"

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

/* SDP fields */
LOCAL int sdpMediaIpField;
LOCAL int sdpMediaPortField;
LOCAL int sdpCodecField;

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
/*
 * Parse an SDP body (RFC 4566) for media IP, port, and codec.
 *
 * We look for three line types:
 *   c=IN IP4 <addr>        — connection data (session or media level)
 *   c=IN IP6 <addr>        — same for IPv6
 *   m=audio <port> RTP/AVP <pt> [<pt> ...]  — media description
 *   a=rtpmap:<pt> <encoding>/<clock>         — payload type name
 *
 * Only audio media lines are indexed (video excluded to keep noise low).
 */
LOCAL void sip_parse_sdp(ArkimeSession_t *session, const uint8_t *body, int bodyLen)
{
    int offset = 0;

    /* Track the most recent connection address (may be overridden at
     * media level) and the first audio media port we see. */
    char  connAddr[64] = {0};
    int   mediaPort    = -1;
    int   inAudio      = 0; /* inside an audio m= block */

    while (offset < bodyLen) {
        /* Find end of line */
        int lineEnd = offset;
        while (lineEnd < bodyLen && body[lineEnd] != '\n')
            lineEnd++;

        int lineLen = lineEnd - offset;
        /* Strip trailing CR */
        if (lineLen > 0 && body[offset + lineLen - 1] == '\r')
            lineLen--;

        if (lineLen < 2 || body[offset + 1] != '=') {
            offset = lineEnd + 1;
            continue;
        }

        char type    = (char)body[offset];
        const char *val    = (const char *)body + offset + 2;
        int   valLen = lineLen - 2;

        if (type == 'c') {
            /* c=IN IP4 addr  or  c=IN IP6 addr */
            const char *ip4 = arkime_memstr(val, valLen, "IN IP4 ", 7);
            const char *ip6 = arkime_memstr(val, valLen, "IN IP6 ", 7);
            const char *addrStart = ip4 ? ip4 + 7 : (ip6 ? ip6 + 7 : NULL);
            if (addrStart) {
                int addrLen = 0;
                int remaining = valLen - (addrStart - val);
                while (addrLen < remaining && addrLen < (int)sizeof(connAddr) - 1 &&
                       addrStart[addrLen] != ' ' && addrStart[addrLen] != '\r') {
                    addrLen++;
                }
                memcpy(connAddr, addrStart, addrLen);
                connAddr[addrLen] = '\0';
            }

        } else if (type == 'm') {
            /* m=<media> <port> <proto> <fmt list> */
            inAudio = (valLen >= 5 && memcmp(val, "audio", 5) == 0);
            if (!inAudio) {
                offset = lineEnd + 1;
                continue;
            }

            /* Skip "audio " */
            const char *portStr = val + 6;
            int portStrLen      = valLen - 6;
            if (portStrLen <= 0) {
                offset = lineEnd + 1;
                continue;
            }

            mediaPort = arkime_atoin(portStr, portStrLen);
            if (mediaPort > 0 && mediaPort <= 65535) {
                arkime_field_int_add(sdpMediaPortField, session, mediaPort);
            }

            /* Index connection address collected so far for this stream */
            if (connAddr[0]) {
                arkime_field_string_add(sdpMediaIpField, session, connAddr, -1, TRUE);
            }

            /* Payload types follow proto token: "RTP/AVP 0 8 96 ..." */
            const char *avp = arkime_memstr(portStr, portStrLen, "RTP/AVP ", 8);
            if (!avp) avp = arkime_memstr(portStr, portStrLen, "RTP/SAVP ", 9);
            if (avp) {
                /* skip past the proto token */
                while (avp < portStr + portStrLen && *avp != ' ') avp++;
                while (avp < portStr + portStrLen && *avp == ' ')  avp++;
                /* first payload type — name resolved by a=rtpmap or well-known */
                int ptRemaining = portStrLen - (avp - portStr);
                int firstPt = arkime_atoin(avp, ptRemaining);
                /* well-known static mappings */
                const char *ptName = NULL;
                switch (firstPt) {
                case 0:  ptName = "PCMU";  break;
                case 3:  ptName = "GSM";   break;
                case 4:  ptName = "G723";  break;
                case 8:  ptName = "PCMA";  break;
                case 9:  ptName = "G722";  break;
                case 18: ptName = "G729";  break;
                default: break;
                }
                if (ptName)
                    arkime_field_string_add(sdpCodecField, session, ptName, -1, TRUE);
            }

        } else if (type == 'a' && inAudio) {
            /* a=rtpmap:<pt> <encoding>/<clockrate>[/<channels>] */
            if (valLen > 7 && memcmp(val, "rtpmap:", 7) == 0) {
                /* skip payload type number */
                const char *enc = val + 7;
                int encRemaining = valLen - 7;
                while (encRemaining > 0 && *enc != ' ') { enc++; encRemaining--; }
                while (encRemaining > 0 && *enc == ' ') { enc++; encRemaining--; }
                /* enc now points at "G729/8000" — take part before '/' */
                int encLen = 0;
                while (encLen < encRemaining && enc[encLen] != '/' && enc[encLen] != '\r')
                    encLen++;
                if (encLen > 0)
                    arkime_field_string_add(sdpCodecField, session, enc, encLen, TRUE);
            }
        }

        offset = lineEnd + 1;
    }
}

/******************************************************************************/
// Parse SIP header, return Content-Length value if found, -1 otherwise
LOCAL int sip_parse_header(ArkimeSession_t *session, const uint8_t *line, int lineLen)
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
    } else if (colonPos == 12 && strncasecmp(name, "Content-Type", 12) == 0) {
        /* Signal SDP body by returning -2 when content-type is application/sdp */
        if (valueLen >= 15 && strncasecmp(value, "application/sdp", 15) == 0)
            return -2;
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
    }

    return 0;
}

/******************************************************************************/
// Process SIP message headers, return Content-Length (0 if not found), set isResponse
// If the body is application/sdp and data contains it, also parse the SDP.
LOCAL int sip_process(ArkimeSession_t *session, const uint8_t *data, int len, int *isResponse)
{
    int offset = 0;
    int isFirst = 1;
    int contentLength = 0;
    int isSdpBody = 0;
    *isResponse = 0;

    // Skip CRLF keepalives before the start line
    while (offset < len && (data[offset] == '\r' || data[offset] == '\n'))
        offset++;

    while (offset < len) {
        int lineLen = 0;
        int consumed = sip_find_line(data + offset, len - offset, &lineLen);

        if (consumed < 0)
            break;

        if (lineLen == 0) {
            // Empty line - end of headers; body follows
            offset += consumed;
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
            int cl = sip_parse_header(session, data + offset, lineLen);
            if (cl >= 0)
                contentLength = cl;
            else if (cl == -2)
                isSdpBody = 1;
        }

        offset += consumed;
    }

    /* Parse SDP body if present and content-type was application/sdp */
    if (isSdpBody && contentLength > 0 && offset < len) {
        int bodyAvail = len - offset;
        int bodyLen   = (contentLength < bodyAvail) ? contentLength : bodyAvail;
        sip_parse_sdp(session, data + offset, bodyLen);
    }

    return contentLength;
}

/******************************************************************************/
LOCAL int sip_udp_parser(ArkimeSession_t *session, void *UNUSED(uw), const uint8_t *data, int len, int UNUSED(which))
{
    int isResponse;
    sip_process(session, data, len, &isResponse);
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
    while (sip->len[which] > 4) {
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
        int contentLength = sip_process(session, sip->buf[which], endPos, &isResponse);
        messages++;

        // Delete headers
        arkime_parser_buf_del(sip, which, endPos);

        // Skip body if present
        if (contentLength > 0) {
            arkime_parser_buf_skip(sip, which, contentLength);
        }
    }

    // Give up on streams that stop producing sip messages, a body being skipped is still progress
    if (messages > 0 || sip->skipping[which] > 0) {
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

    sdpMediaIpField = arkime_field_define("sip", "ip",
                                          "sip.media-ip", "Media IP", "sip.mediaIp",
                                          "SDP connection address for media stream",
                                          ARKIME_FIELD_TYPE_IP_GHASH, ARKIME_FIELD_FLAG_CNT,
                                          (char *)NULL);

    sdpMediaPortField = arkime_field_define("sip", "integer",
                                            "sip.media-port", "Media Port", "sip.mediaPort",
                                            "SDP media port for RTP stream",
                                            ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                            (char *)NULL);

    sdpCodecField = arkime_field_define("sip", "termfield",
                                        "sip.codec", "Codec", "sip.codec",
                                        "Audio codec negotiated in SDP",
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
