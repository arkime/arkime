/* Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"
#include <sys/socket.h>
#include <arpa/inet.h>

#define OPENSSL_SUPPRESS_DEPRECATED
#include <openssl/md5.h>
#include "http_info.h"

//#define HTTPDEBUG 1

#define MAX_URL_LENGTH 4096
#define HTTP_FIELD_MAX 8192
#define HTTP_GSTR_APPEND(gs, at, length) do { \
    if ((gs)->len < HTTP_FIELD_MAX) { \
        size_t _avail = HTTP_FIELD_MAX - (gs)->len; \
        size_t _add = (length) < _avail ? (length) : _avail; \
        g_string_append_len((gs), (at), _add); \
    } \
} while (0)

// Longer header names are cut
#define HTTP_HEADER_NAME_MAX 256

// Only track DELETE, GET, HEAD, POST, PUT, CONNECT, OPTIONS
#define HTTP_MAX_METHOD 6

// Scans a multipart body for the headers of each part, only for the part header events
typedef struct {
    char             boundary[80];    // "--" + boundary
    char             line[1024];
    char           **filename;        // Where to keep the first file name
    uint16_t         lineLen;
    uint16_t         part;
    uint8_t          boundaryLen;
    uint8_t          state;
    uint8_t          noEvents;        // Only looking for file names
} HTTPMultipart_t;

// Bodies this small when decompressed can be any ratio, after that more than the ratio is a bomb
#define HTTP_RATIO_FREE 0x10000
#define HTTP_MAX_RATIO  100
// All the bodies of a session together can be over the ratio until this much was decompressed
#define HTTP_SESSION_RATIO_FREE 0x100000

// A compressed body, hashed again as what it decompresses to
typedef struct {
    ArkimeDecompress_t *decompress;
    ArkimeSession_t    *session;
    MD5_CTX             md5Ctx;
    GChecksum          *sha256;
    const char         *magicString;
    uint64_t            len;
    uint64_t            inLen;
    uint64_t           *totals;       // In and out for the session
    int                 bodyEvent;    // Gets what it decompresses to, 0 for none
    int                 reqNum;       // Which request the body is of, or is the response to, the body event's num
    uint8_t             stopped;      // Not valid, or decompresses to too much
    uint8_t             asSent;       // Wasn't compressed after all, the body event gets it as it is
    uint8_t             hashes;       // httpDecompressBodies, not just for the body event
    uint8_t             zstd;
} HTTPDecode_t;

typedef struct {
    ArkimeSession_t *session;
    GString         *urlString;
    GString         *hostString;
    GString         *cookieString;
    GString         *authString[2];
    GString         *proxyAuthString[2];
    GString         *statusMsgString[2]; // The reason phrase of the response each side is parsing

    GString         *valueString[2];
    GString         *evValue[2];      // Header value being collected for a header event
    HTTPMultipart_t *multipart[2];
    HTTPDecode_t    *decode[2];
    char            *filename[2];     // The first file name of the message, for the done events

    GString         *header[2];       // The name of the header each side is parsing
    short            pos[2];
    http_parser      parsers[2];
    uint16_t         methodCounts[HTTP_MAX_METHOD + 1];

    MD5_CTX          md5Ctx[2];
    GChecksum       *sha256[2];
    const char      *magicString[2];
    uint32_t         bodyLen[2];
    uint32_t         reqNum;          // Requests seen
    uint32_t         resNum;          // Final responses seen
    uint32_t         resEventNum;     // Request number the current response answers

    uint16_t         wParsers: 2;
    uint16_t         inHeader: 2;
    uint16_t         inValue: 2;
    uint16_t         inBody: 2;
    uint16_t         urlWhich: 1;
    uint16_t         which: 1;
    uint16_t         isConnect: 2; // Keep track of each side that is CONNECT and completed headers
    uint16_t         reclassify: 2; // Keep track of each side that needs to reclassify still
    uint16_t         classified: 2; // Sides already handed to the classifiers before the CONNECT reply
    uint16_t         tunnelHttp: 1; // Tunnel bytes looked like http, so a parse error still gets classified
    uint16_t         http2Upgrade: 2; // 1 offered in response headers, 2 switched by a 101
    uint16_t         websocketUpgrade: 2;
    uint16_t         evWant: 2;       // Sides whose current header has a header event listener
    uint16_t         evContentType: 2; // Sides whose current header is a content-type to check for multipart
    uint16_t         evEncoding: 2;    // Sides whose current header is a content-encoding
    uint16_t         evDisposition: 2; // Sides whose current header is a content-disposition
    uint16_t         clientRequest: 1; // The client side sent a request
    uint16_t         requestSides: 2;  // The sides that sent a request
    uint16_t         repeatHost: 1;    // The current header is another Host of the same request
    uint32_t         reqSeen[2];      // Requests of each side
    uint32_t         resSeen[2];      // Final responses of each side
    uint64_t         headReqs[2];     // Which of the last 64 requests of each side were a HEAD, the lowest bit is the newest
    uint32_t         ntlmReq;         // The request with the NTLM answer
    uint64_t         decodeTotals[2]; // Compressed body bytes in and out for all of the connection, or SCTP stream
    uint16_t         ntlmChallenge: 2; // Sides that sent an NTLM challenge
    uint16_t         ntlmAuth: 2;      // Sides that sent an NTLM answer, the response says if it worked
} HTTPInfo_t;

extern ArkimeConfig_t        config;
LOCAL  http_parser_settings  parserSettings;
extern uint32_t              pluginsCbs;
LOCAL  ArkimeStringHashStd_t httpReqHeaders;
LOCAL  ArkimeStringHashStd_t httpResHeaders;
LOCAL  GHashTable           *httpSubParsers;

LOCAL  int cookieKeyField;
LOCAL  int cookieValueField;
LOCAL  int hostField;
LOCAL  int userField;
LOCAL  int atField;
LOCAL  int urlsField;
LOCAL  int xffField;
LOCAL  int uaField;
LOCAL  int tagsReqField;
LOCAL  int tagsResField;
LOCAL  int md5Field;
LOCAL  int sha256Field;
LOCAL  int verReqField;
LOCAL  int verResField;
LOCAL  int pathField;
LOCAL  int keyField;
LOCAL  int valueField;
LOCAL  int magicField;
LOCAL  int filenameField;
LOCAL  int statuscodeField;
LOCAL  int statusMsgField;
LOCAL  int reqBodyLenField;
LOCAL  int resBodyLenField;
LOCAL  int methodField;
LOCAL  int reqBodyField;
LOCAL  int headerReqField;
LOCAL  int headerReqValue;
LOCAL  int headerResField;
LOCAL  int headerResValue;
LOCAL  int methodCountFields[HTTP_MAX_METHOD + 1];

LOCAL  int parseHTTPHeaderValueMaxLen;
LOCAL  gboolean httpDecompressBodies;
LOCAL  int httpMaxDecompressedSize;

LOCAL  int requestEvent;
LOCAL  int responseEvent;
LOCAL  int headerEvents[2];          // 0 request, 1 response
LOCAL  int partHeaderEvents[2];      // 0 request, 1 response
LOCAL  int bodyEvents[2];            // 0 request, 1 response
LOCAL  int doneEvents[2];            // 0 request, 1 response

/******************************************************************************/
void http_common_parse_cookie(ArkimeSession_t *session, char *cookie, int len)
{
    char *start = cookie;
    char *end = cookie + len;
    while (start < end) {
        while (start < end && isspace((unsigned char) *start)) start++;
        // A cookie without an = is skipped, not merged into the next cookie name
        char *semi = memchr(start, ';', end - start);
        char *cend = semi ? semi : end;
        char *equal = memchr(start, '=', cend - start);
        if (equal) {
            arkime_field_string_add(cookieKeyField, session, start, equal - start, TRUE);
            if (config.parseCookieValue) {
                equal++;
                while (equal < cend && isspace((unsigned char) *equal)) equal++;
                if (equal < cend)
                    arkime_field_string_add(cookieValueField, session, equal, cend - equal, TRUE);
            }
        }

        if (!semi)
            break;
        start = semi + 1;
    }
}
/******************************************************************************/
LOCAL void http_common_add_header_value(ArkimeSession_t *session, int pos, const char *s, int l)
{
    while (l > 0 && isspace((unsigned char) *s)) {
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
        if (pos == headerReqValue || pos == headerResValue)
            arkime_field_string_add_lower(pos, session, s, MIN(l, parseHTTPHeaderValueMaxLen));
        else
            arkime_field_string_add(pos, session, s, l, TRUE);
        break;
    case ARKIME_FIELD_TYPE_IP:
    case ARKIME_FIELD_TYPE_IP_GHASH: {
        char *ipstr = g_strndup(s, l);
        gchar **parts = g_strsplit(ipstr, ",", 0);

        for (int i = 0; parts[i]; i++) {
            arkime_field_ip_add_str(pos, session, parts[i]);

            /* Add back maybe
            if (ia == 0 || ia == 0xffffffff) {
                arkime_session_add_tag(session, "http:bad-xff");
                if (config.debug)
                    LOG("INFO - Didn't understand ip: %s %s %d", s, ip, ia);
                continue;
            }
            */
        }

        g_strfreev(parts);
        g_free(ipstr);
        break;
    }
    case ARKIME_FIELD_TYPE_OBJECT:
        // Unsupported
        break;
    } /* SWITCH */
}
/******************************************************************************/
void http_common_add_header(ArkimeSession_t *session, int pos, int isReq, const char *name, int namelen, const char *value, int valuelen)
{
    ArkimeString_t        *hstring;

    char *lower = g_ascii_strdown(name, namelen);

    if (isReq)
        arkime_field_string_add(tagsReqField, session, (const char *)lower, namelen, TRUE);
    else
        arkime_field_string_add(tagsResField, session, (const char *)lower, namelen, TRUE);

    if (pos == 0) {
        if (isReq)
            HASH_FIND(s_, httpReqHeaders, lower, hstring);
        else
            HASH_FIND(s_, httpResHeaders, lower, hstring);

        if (hstring) {
            pos = (long)hstring->uw;
        } else if (isReq && config.parseHTTPHeaderRequestAll) { // Header in request
            arkime_field_string_add(headerReqField, session, lower, -1, TRUE);
            pos = headerReqValue;
        } else if (!isReq && config.parseHTTPHeaderResponseAll) { // Header in response
            arkime_field_string_add(headerResField, session, lower, -1, TRUE);
            pos = headerResValue;
        }
    }

    g_free(lower);

    if (pos == 0)
        return;

    http_common_add_header_value(session, pos, (char *)value, valuelen);
}
/******************************************************************************/
// Percent decode in place, returns the new length
LOCAL int http_percent_decode(char *s, int len)
{
    int out = 0;
    for (int i = 0; i < len; i++) {
        if (s[i] == '%' && i + 2 < len && g_ascii_isxdigit(s[i + 1]) && g_ascii_isxdigit(s[i + 2])) {
            s[out++] = (char)((g_ascii_xdigit_value(s[i + 1]) << 4) | g_ascii_xdigit_value(s[i + 2]));
            i += 2;
        } else {
            s[out++] = s[i];
        }
    }
    return out;
}
/******************************************************************************/
// Sub-parser lookup key for a request path: no scheme or host, percent decoded (twice, for
// double encoded paths), lowercased, \ treated as /, repeated / collapsed and . and .. segments resolved
LOCAL int http_subparser_key(const char *path, int len, char *key, int keySize)
{
    if (len > 0 && path[0] != '/') {
        const char *sep = g_strstr_len(path, len, "://");
        if (sep) {
            const char *slash = memchr(sep + 3, '/', len - (sep + 3 - path));
            if (!slash)
                return -1;
            len -= slash - path;
            path = slash;
        }
    }

    char dec[256];
    if (len >= (int)sizeof(dec))
        return -1;
    memcpy(dec, path, len);
    int dlen = http_percent_decode(dec, len);
    if (memchr(dec, '%', dlen))
        dlen = http_percent_decode(dec, dlen);

    for (int i = 0; i < dlen; i++)
        dec[i] = dec[i] == '\\' ? '/' : g_ascii_tolower(dec[i]);

    int klen = 0;
    for (int i = 0; i < dlen;) {
        while (i < dlen && dec[i] == '/')
            i++;
        const int start = i;
        while (i < dlen && dec[i] != '/')
            i++;
        const int slen = i - start;

        if (slen == 0 || (slen == 1 && dec[start] == '.'))
            continue;

        if (slen == 2 && dec[start] == '.' && dec[start + 1] == '.') {
            while (klen > 0 && key[klen - 1] != '/')
                klen--;
            if (klen > 0)
                klen--;
            continue;
        }

        if (klen + 1 + slen >= keySize)
            return -1;
        key[klen++] = '/';
        memcpy(key + klen, dec + start, slen);
        klen += slen;
    }

    if (dlen > 0 && dec[dlen - 1] == '/') {
        if (klen + 1 >= keySize)
            return -1;
        key[klen++] = '/';
    }
    key[klen] = 0;
    return klen;
}
/******************************************************************************/
void http_common_parse_url(ArkimeSession_t *session, char *url, int len)
{
    const char *end = url + len;
    char *question = memchr(url, '?', len);
    const char *pathStart = url;
    int pathLen = question ? (int)(question - url) : len;

    if (question) {
        arkime_field_string_add(pathField, session, url, question - url, TRUE);
        char *start = question + 1;
        char *ch;
        int   field = keyField;
        for (ch = start; ch < end; ch++) {
            if (*ch == '&') {
                if (ch != start && (config.parseQSValue || field == keyField)) {
                    char *str = g_uri_unescape_segment(start, ch, NULL);
                    if (!str) {
                        arkime_field_string_add(field, session, start, ch - start, TRUE);
                    } else if (!arkime_field_string_add(field, session, str, -1, FALSE)) {
                        g_free(str);
                    }
                }
                start = ch + 1;
                field = keyField;
                continue;
            } else if (*ch == '=') {
                if (ch != start && (config.parseQSValue || field == keyField)) {
                    char *str = g_uri_unescape_segment(start, ch, NULL);
                    if (!str) {
                        arkime_field_string_add(field, session, start, ch - start, TRUE);
                    } else if (!arkime_field_string_add(field, session, str, -1, FALSE)) {
                        g_free(str);
                    }
                }
                start = ch + 1;
                field = valueField;
            }
        }
        if (config.parseQSValue && field == valueField && ch > start) {
            char *str = g_uri_unescape_segment(start, ch, NULL);
            if (!str) {
                arkime_field_string_add(field, session, start, ch - start, TRUE);
            } else if (!arkime_field_string_add(field, session, str, -1, FALSE)) {
                g_free(str);
            }
        }
    } else {
        arkime_field_string_add(pathField, session, url, len, TRUE);
    }

    // Lookup http sub-parser by normalized path
    if (pathLen > 0 && g_hash_table_size(httpSubParsers) > 0) {
        char key[256];
        if (http_subparser_key(pathStart, pathLen, key, sizeof(key)) > 0) {
            ArkimeParserInfo_t *info = g_hash_table_lookup(httpSubParsers, key);
            if (info && info->parserFunc) {
                info->parserFunc(session, info->uw, (const uint8_t *)url, len, 0);
            }
        }
    }
}
/*############################## BODIES ##############################*/
/******************************************************************************/
// The file name of a content-disposition header, filename*=charset'lang'percent-encoded
// is preferred over filename= when there are both, RFC 6266
// Keeps the name in filename too, unless it is NULL or already has one
void http_common_disposition(ArkimeSession_t *session, const char *value, int len, char **filename)
{
    const char *end = value + len;
    const char *name = NULL;
    int         nameLen = 0;
    gboolean    extended = FALSE;

    // Skip the disposition type
    const char *p = memchr(value, ';', len);
    while (p && p < end && !extended) {
        p++;
        while (p < end && isspace((uint8_t) * p)) p++;
        const char *param = p;
        while (p < end && *p != '=' && *p != ';') p++;
        if (p == end)
            break;
        if (*p == ';')
            continue;
        int paramLen = p - param;
        while (paramLen > 0 && isspace((uint8_t)param[paramLen - 1])) paramLen--;

        p++;
        while (p < end && isspace((uint8_t) * p)) p++;
        const char *start = p, *stop;
        if (p < end && *p == '"') {
            start = ++p;
            while (p < end && *p != '"') {
                if (*p == '\\' && p + 1 < end)
                    p++;
                p++;
            }
            stop = p;
        } else {
            while (p < end && *p != ';') p++;
            stop = p;
            while (stop > start && isspace((uint8_t)stop[-1])) stop--;
        }
        if (paramLen == 8 && !name && strncasecmp(param, "filename", 8) == 0) {
            name = start;
            nameLen = stop - start;
        } else if (paramLen == 9 && !extended && strncasecmp(param, "filename*", 9) == 0) {
            // charset'language'value
            const char *quote = memchr(start, '\'', stop - start);
            if (quote)
                quote = memchr(quote + 1, '\'', stop - quote - 1);
            if (quote) {
                name = quote + 1;
                nameLen = stop - name;
                extended = TRUE;
            }
        }
        while (p < end && *p != ';') p++;
    }

    if (nameLen <= 0)
        return;

    char *copy = g_strndup(name, MIN(nameLen, 1024));
    int   copyLen = strlen(copy);
    if (extended) {
        copyLen = http_percent_decode(copy, copyLen);
    } else {
        // A \" in a quoted name, browsers send a \ in a path as is
        int o = 0;
        for (int i = 0; i < copyLen; i++) {
            if (copy[i] == '\\' && i + 1 < copyLen && copy[i + 1] == '"')
                i++;
            copy[o++] = copy[i];
        }
        copyLen = o;
    }
    if (copyLen > 0) {
        arkime_field_string_add(filenameField, session, copy, copyLen, TRUE);
        if (filename && !*filename)
            *filename = g_strndup(copy, copyLen);
    }
    g_free(copy);
}
/******************************************************************************/
void http_common_decode_free(void *uw)
{
    HTTPDecode_t *decode = uw;
    if (!decode)
        return;
    arkime_decompress_free(decode->decompress);
    if (decode->sha256)
        g_checksum_free(decode->sha256);
    ARKIME_TYPE_FREE(HTTPDecode_t, decode);
}
/******************************************************************************/
// A lot of small bodies cost as much as a big one
LOCAL gboolean http_decode_too_much(const uint64_t *totals)
{
    return totals[1] > HTTP_SESSION_RATIO_FREE && totals[1] / HTTP_MAX_RATIO > totals[0];
}
/******************************************************************************/
// encoding is the content-encoding header, NULL when it isn't one that is decompressed
void *http_common_decode_start(ArkimeSession_t *session, int isRes, const char *encoding, int len, uint64_t *totals)
{
    if (http_decode_too_much(totals))
        return NULL;

    if (!httpDecompressBodies && !ARKIME_EVENT_HAS_LISTENERS(bodyEvents[isRes]))
        return NULL;

    ArkimeDecompress_t *decompress = arkime_decompress_new(encoding, len);
    if (!decompress)
        return NULL;

    HTTPDecode_t *decode = ARKIME_TYPE_ALLOC0(HTTPDecode_t);
    decode->session = session;
    decode->totals = totals;
    decode->decompress = decompress;
    decode->zstd = arkime_memcasestr(encoding, len, "zstd", 4) != NULL;
    decode->hashes = httpDecompressBodies;
    MD5_Init(&decode->md5Ctx);
    if (config.supportSha256 && decode->hashes)
        decode->sha256 = g_checksum_new(G_CHECKSUM_SHA256);
    return decode;
}
/******************************************************************************/
// Holding on to a zstd window, which can be 8MB
gboolean http_common_decode_big(const void *uw)
{
    const HTTPDecode_t *decode = uw;
    return decode && decode->decompress && decode->zstd;
}
/******************************************************************************/
LOCAL gboolean http_decode_cb(const uint8_t *data, int len, void *uw)
{
    HTTPDecode_t *decode = uw;

    if (decode->len == 0 && decode->hashes)
        decode->magicString = arkime_parsers_magic(decode->session, magicField, (const char *)data, len);

    const uint64_t offset = decode->len;
    decode->len += len;
    decode->totals[1] += len;
    if (http_decode_too_much(decode->totals) || decode->len > (uint64_t)httpMaxDecompressedSize ||
        (decode->len > HTTP_RATIO_FREE && decode->len / HTTP_MAX_RATIO > decode->inLen))
        return FALSE;

    ARKIME_EVENT_FIRE(decode->bodyEvent, decode->session, ARKIME_EVENT_BYTES(data, len), ARKIME_EVENT_INT(offset), ARKIME_EVENT_INT(decode->reqNum));

    if (!decode->hashes)
        return TRUE;

    MD5_Update(&decode->md5Ctx, data, len);
    if (decode->sha256)
        g_checksum_update(decode->sha256, data, len);
    return TRUE;
}
/******************************************************************************/
LOCAL void http_decode_feed(HTTPDecode_t *decode, const char *data, int len)
{
    if (decode->stopped)
        return;

    decode->inLen += len;
    decode->totals[0] += len;
    if (!arkime_decompress_data(decode->decompress, (const uint8_t *)data, len, http_decode_cb, decode)) {
        decode->stopped = 1;
        arkime_decompress_free(decode->decompress);
        decode->decompress = NULL;
    }
}
/******************************************************************************/
// A piece of a body for the body event and the hashes of what it decompresses to, uw is its decode or
// NULL, offset where in the body as sent it is.  reqNum is the body event's num, 0 when this side doesn't fire events.
void http_common_body_data(ArkimeSession_t *session, void *uw, int isRes, int reqNum, uint32_t offset, const char *data, int len)
{
    HTTPDecode_t *decode = uw;

    if (len <= 0)
        return;

    if (decode && !decode->asSent) {
        decode->bodyEvent = reqNum ? bodyEvents[isRes] : 0;
        decode->reqNum = reqNum;
        const gboolean first = decode->inLen == 0;
        http_decode_feed(decode, data, len);
        // Says it is compressed but the start of it isn't
        if (!first || !decode->stopped || decode->len > 0)
            return;
        decode->asSent = 1;
    }

    if (reqNum)
        ARKIME_EVENT_FIRE(bodyEvents[isRes], session, ARKIME_EVENT_BYTES(data, len), ARKIME_EVENT_INT(offset), ARKIME_EVENT_INT(reqNum));
}
/******************************************************************************/
// Sets the hash fields once all of a body was seen, sha256 is NULL when not supported
void http_common_body_done(ArkimeSession_t *session, MD5_CTX *md5Ctx, GChecksum *sha256, const char *magic, HTTPBody_t *body)
{
    uint8_t digest[MD5_DIGEST_LENGTH];

    MD5_Final(digest, md5Ctx);
    arkime_sprint_hex_string(body->md5, digest, MD5_DIGEST_LENGTH);
    arkime_field_string_uw_add(md5Field, session, body->md5, 32, (gpointer)magic, TRUE);

    if (sha256) {
        g_strlcpy(body->sha256, g_checksum_get_string(sha256), sizeof(body->sha256));
        arkime_field_string_uw_add(sha256Field, session, body->sha256, 64, (gpointer)magic, TRUE);
    }
    body->magic = magic;
}
/******************************************************************************/
// The body is over, only a whole one gets the hashes of what it decompressed to, besides those as sent
void http_common_decode_done(ArkimeSession_t *session, void *uw, HTTPBody_t *body)
{
    HTTPDecode_t *decode = uw;

    if (decode->hashes && !decode->stopped && decode->len > 0 && arkime_decompress_finished(decode->decompress)) {
        http_common_body_done(session, &decode->md5Ctx, decode->sha256, decode->magicString, body);
    }
    http_common_decode_free(decode);
}
/*############################## EVENTS ##############################*/
/******************************************************************************/
// The name as it was sent, the events' name filters ignore case
LOCAL void http_event_header(ArkimeSession_t *session, int event, const char *name, int nameLen, const char *value, int valueLen, int part)
{
    if (part < 0)
        ARKIME_EVENT_FIRE(event, session, ARKIME_EVENT_STR(name, nameLen), ARKIME_EVENT_STR(value, valueLen));
    else
        ARKIME_EVENT_FIRE(event, session, ARKIME_EVENT_STR(name, nameLen), ARKIME_EVENT_STR(value, valueLen), ARKIME_EVENT_INT(part));
}
/******************************************************************************/
// A multipart content-type starts the body scan, for its part header events and file names
LOCAL void http_multipart_start(HTTPMultipart_t **mpp, const char *value, int len, gboolean events, char **filename)
{
    if (len < 10 || g_ascii_strncasecmp(value, "multipart/", 10) != 0)
        return;

    const char *end = value + len;
    const char *b = value + 10;
    for (; b + 9 <= end; b++) {
        if (g_ascii_strncasecmp(b, "boundary=", 9) == 0)
            break;
    }
    if (b + 9 > end)
        return;
    b += 9;

    const char *e;
    if (b < end && *b == '"') {
        b++;
        e = memchr(b, '"', end - b);
        if (!e)
            e = end;
    } else {
        for (e = b; e < end && *e != ';' && !g_ascii_isspace(*e); e++);
    }

    HTTPMultipart_t *mp = *mpp;
    if (e == b || e - b > (int)sizeof(mp->boundary) - 3)
        return;

    if (!mp)
        mp = *mpp = ARKIME_TYPE_ALLOC(HTTPMultipart_t);

    mp->boundary[0] = mp->boundary[1] = '-';
    memcpy(mp->boundary + 2, b, e - b);
    mp->boundaryLen = e - b + 2;
    mp->lineLen = 0;
    mp->part = 0;
    mp->state = 0;
    mp->noEvents = !events;
    mp->filename = filename;
}
/******************************************************************************/
// Body bytes of a multipart message, fire a part header event for each header of each part
LOCAL void http_multipart_feed(ArkimeSession_t *session, HTTPMultipart_t *mp, int event, const char *data, int len)
{
    enum { MP_BODY, MP_BOUNDARY, MP_HEADERS, MP_DONE };

    const char *end = data + len;
    while (data < end && mp->state != MP_DONE) {
        if (mp->state == MP_BODY && mp->lineLen >= mp->boundaryLen) {
            // This line isn't a boundary, nothing to look at until the next line
            data = memchr(data, '\n', end - data);
            if (!data)
                return;
            data++;
            mp->lineLen = 0;
            continue;
        }

        const char ch = *data++;

        switch (mp->state) {
        case MP_BODY:
            if (ch == '\n') {
                mp->lineLen = 0;
                break;
            }
            mp->line[mp->lineLen++] = ch;
            if (mp->lineLen == mp->boundaryLen) {
                if (memcmp(mp->line, mp->boundary, mp->boundaryLen) == 0) {
                    mp->state = MP_BOUNDARY;
                    mp->lineLen = 0;
                }
            }
            break;
        case MP_BOUNDARY:
            // Rest of the boundary line, -- right after the boundary is the end of the last part,
            // only whitespace can follow, anything else means the line just started with it
            if (ch == '\n') {
                mp->state = MP_HEADERS;
                mp->lineLen = 0;
                mp->part++;
            } else if (ch == '-' && (mp->lineLen == 0 || (mp->lineLen == 1 && mp->line[0] == '-'))) {
                mp->line[mp->lineLen++] = ch;
                if (mp->lineLen == 2)
                    mp->state = MP_DONE;
            } else if (ch == ' ' || ch == '\t' || ch == '\r') {
                mp->line[0] = ' ';
                mp->lineLen = 2;
            } else {
                mp->state = MP_BODY;
                mp->lineLen = mp->boundaryLen;
            }
            break;
        case MP_HEADERS:
            if (ch != '\n') {
                if (mp->lineLen < sizeof(mp->line))
                    mp->line[mp->lineLen++] = ch;
                break;
            }

            if (mp->lineLen > 0 && mp->line[mp->lineLen - 1] == '\r')
                mp->lineLen--;

            if (mp->lineLen == 0) {
                mp->state = MP_BODY;
                break;
            }

            const char *colon = memchr(mp->line, ':', mp->lineLen);
            if (colon && colon != mp->line) {
                const char *value = colon + 1;
                const char *valueEnd = mp->line + mp->lineLen;
                while (value < valueEnd && (*value == ' ' || *value == '\t'))
                    value++;
                while (valueEnd > value && (valueEnd[-1] == ' ' || valueEnd[-1] == '\t'))
                    valueEnd--;
                if (!mp->noEvents)
                    http_event_header(session, event, mp->line, colon - mp->line, value, valueEnd - value, mp->part);
                if (colon - mp->line == 19 && strncasecmp(mp->line, "content-disposition", 19) == 0)
                    http_common_disposition(session, value, valueEnd - value, mp->filename);
            }
            mp->lineLen = 0;
            break;
        }
    }
}
/******************************************************************************/
// The multipart scan for http2.c, NULL when it isn't multipart or is a response nothing listens
// for the part headers of. Requests can upload files. events is if this side can have events.
void *http_common_multipart_start(int isRes, const char *contentType, int len, int events, char **filename)
{
    events = events && ARKIME_EVENT_HAS_LISTENERS(partHeaderEvents[isRes]);
    if (isRes && !events)
        return NULL;
    HTTPMultipart_t *mp = NULL;
    http_multipart_start(&mp, contentType, len, events, filename);
    return mp;
}
/******************************************************************************/
void http_common_multipart_feed(ArkimeSession_t *session, void *mp, int isRes, const char *data, int len)
{
    http_multipart_feed(session, mp, partHeaderEvents[isRes], data, len);
}
/******************************************************************************/
void http_common_multipart_free(void *mp)
{
    if (mp)
        ARKIME_TYPE_FREE(HTTPMultipart_t, mp);
}
/******************************************************************************/
// Request events only from the client side and response events only from the server side
// once the client sent a request, so neither side can make the other's events
LOCAL inline gboolean http_event_side_ok(const HTTPInfo_t *http, int isRes)
{
    return isRes ? http->which == 1 && http->clientRequest : http->which == 0;
}
/******************************************************************************/
// The header value for this side is complete
LOCAL void http_event_header_done(ArkimeSession_t *session, HTTPInfo_t *http, int isRes)
{
    const int bit = 1 << http->which;

    if (((http->evWant | http->evContentType | http->evEncoding | http->evDisposition) & bit) == 0)
        return;

    const GString *value = http->evValue[http->which];
    const GString *header = http->header[http->which];

    if (http->evWant & bit)
        http_event_header(session, headerEvents[isRes], header->str, header->len, value->str, value->len, -1);

    if (http->evContentType & bit)
        http_multipart_start(&http->multipart[http->which], value->str, value->len,
                             http_event_side_ok(http, isRes) && ARKIME_EVENT_HAS_LISTENERS(partHeaderEvents[isRes]), &http->filename[http->which]);

    if (http->evEncoding & bit && !http->decode[http->which])
        http->decode[http->which] = http_common_decode_start(session, isRes, value->str, value->len, http->decodeTotals);

    if (http->evDisposition & bit)
        http_common_disposition(session, value->str, value->len, &http->filename[http->which]);

    http->evWant &= ~bit;
    http->evContentType &= ~bit;
    http->evEncoding &= ~bit;
    http->evDisposition &= ~bit;
    g_string_truncate(http->evValue[http->which], 0);
}
/******************************************************************************/
// The http events, also fired by http2.c so detections see every http version
void http_common_event_request(ArkimeSession_t *session, const char *method, int methodLen, const char *url, int urlLen,
                               const char *host, int hostLen, const char *version, int num)
{
    if (!ARKIME_EVENT_HAS_LISTENERS(requestEvent))
        return;

    const char *question = memchr(url, '?', urlLen);
    int         pathLen = question ? (int)(question - url) : urlLen;
    char       *path = g_strndup(url, pathLen);

    pathLen = http_percent_decode(path, pathLen);

    ARKIME_EVENT_FIRE(requestEvent, session,
                      ARKIME_EVENT_STR(method, methodLen),
                      ARKIME_EVENT_STR(url, urlLen),
                      ARKIME_EVENT_STR(path, pathLen),
                      host ? (ArkimeEventArg_t)ARKIME_EVENT_STR(host, hostLen) : ARKIME_EVENT_CSTR(NULL),
                      ARKIME_EVENT_CSTR(version),
                      ARKIME_EVENT_INT(num));

    g_free(path);
}
/******************************************************************************/
// msg is the reason phrase, NULL for http versions that have none, which scripts get as ""
void http_common_event_response(ArkimeSession_t *session, int status, const char *msg, int msgLen, const char *version, int num)
{
    ARKIME_EVENT_FIRE(responseEvent, session,
                      ARKIME_EVENT_INT(status),
                      ARKIME_EVENT_CSTR(version),
                      ARKIME_EVENT_INT(num),
                      msg ? (ArkimeEventArg_t)ARKIME_EVENT_STR(msg, msgLen) : ARKIME_EVENT_CSTR(NULL));
}
/******************************************************************************/
// The number of the http/1 request that asked for an h2c upgrade, uw is the http parser's state
uint32_t http_common_req_num(const void *uw)
{
    return ((const HTTPInfo_t *)uw)->reqNum;
}
/******************************************************************************/
// The side, 0 or 1, that sent the http/1 request that asked for an h2c upgrade
int http_common_req_side(const void *uw)
{
    return ((const HTTPInfo_t *)uw)->urlWhich;
}
/******************************************************************************/
void http_common_event_header(ArkimeSession_t *session, int isRes, const char *name, int nameLen, const char *value, int valueLen)
{
    if (ARKIME_EVENT_HAS_LISTENERS(headerEvents[isRes]) && arkime_event_wants_str(headerEvents[isRes], 0, name, nameLen))
        http_event_header(session, headerEvents[isRes], name, nameLen, value, valueLen, -1);
}
/******************************************************************************/
void http_common_event_done(ArkimeSession_t *session, int isRes, int status, int64_t bodyLen, int num, const HTTPBody_t *body)
{
    if (isRes)
        ARKIME_EVENT_FIRE(doneEvents[1], session, ARKIME_EVENT_INT(status), ARKIME_EVENT_INT(bodyLen), ARKIME_EVENT_INT(num),
                          ARKIME_EVENT_CSTR(body->md5), ARKIME_EVENT_CSTR(body->sha256), ARKIME_EVENT_CSTR(body->magic), ARKIME_EVENT_CSTR(body->filename));
    else
        ARKIME_EVENT_FIRE(doneEvents[0], session, ARKIME_EVENT_INT(bodyLen), ARKIME_EVENT_INT(num),
                          ARKIME_EVENT_CSTR(body->md5), ARKIME_EVENT_CSTR(body->sha256), ARKIME_EVENT_CSTR(body->magic), ARKIME_EVENT_CSTR(body->filename));
}
/******************************************************************************/
LOCAL void http_event_request(ArkimeSession_t *session, const HTTPInfo_t *http, const http_parser *parser, const char *version)
{
    const char *method = http_method_str(parser->method);

    http_common_event_request(session, method, strlen(method), http->urlString->str, http->urlString->len,
                              http->hostString ? http->hostString->str : NULL, http->hostString ? http->hostString->len : 0,
                              version, http->reqNum);
}
/*############################## PARSER ##############################*/
/******************************************************************************/
LOCAL int arkime_hp_cb_on_message_begin(http_parser *parser)
{
    HTTPInfo_t            *http = parser->data;
    ArkimeSession_t       *session = http->session;

#ifdef HTTPDEBUG
    LOG("HTTPDEBUG: which: %d", http->which);
#endif

    http->magicString[http->which] = NULL;
    http->inHeader &= ~(1 << http->which);
    http->inValue  &= ~(1 << http->which);
    http->inBody   &= ~(1 << http->which);
    http->evWant   &= ~(1 << http->which);
    http->evContentType &= ~(1 << http->which);
    http->evEncoding &= ~(1 << http->which);
    http->evDisposition &= ~(1 << http->which);
    http_common_decode_free(http->decode[http->which]);
    http->decode[http->which] = NULL;
    if (http->evValue[http->which])
        g_string_truncate(http->evValue[http->which], 0);
    if (http->statusMsgString[http->which])
        g_string_truncate(http->statusMsgString[http->which], 0);
    if (http->multipart[http->which]) {
        ARKIME_TYPE_FREE(HTTPMultipart_t, http->multipart[http->which]);
        http->multipart[http->which] = NULL;
    }
    g_clear_pointer(&http->filename[http->which], g_free);
    MD5_Init(&http->md5Ctx[http->which]);
    if (config.supportSha256) {
        g_checksum_reset(http->sha256[http->which]);
    }

    if (pluginsCbs & ARKIME_PLUGIN_HP_OMB)
        arkime_plugins_cb_hp_omb(session, parser);

    return 0;
}
/******************************************************************************/
// The reason phrase of a status line, such as Not Found, can come in pieces
LOCAL int arkime_hp_cb_on_status(http_parser *parser, const char *at, size_t length)
{
    HTTPInfo_t            *http = parser->data;
    GString              **msg = &http->statusMsgString[http->which];

    if (!*msg)
        *msg = g_string_new_len(at, MIN(length, (size_t)parseHTTPHeaderValueMaxLen));
    else if ((*msg)->len < (gsize)parseHTTPHeaderValueMaxLen)
        g_string_append_len(*msg, at, MIN(length, parseHTTPHeaderValueMaxLen - (*msg)->len));

    return 0;
}
/******************************************************************************/
LOCAL int arkime_hp_cb_on_url(http_parser *parser, const char *at, size_t length)
{
    HTTPInfo_t            *http = parser->data;

#ifdef HTTPDEBUG
    LOG("HTTPDEBUG: which:%d url %.*s", http->which, (int)length, at);
#endif

    if (!http->urlString) {
        http->urlString = g_string_new_len(at, length);
        http->urlWhich = http->which;
    } else
        HTTP_GSTR_APPEND(http->urlString, at, length);

    return 0;
}

/******************************************************************************/
LOCAL int arkime_hp_cb_on_body(http_parser *parser, const char *at, size_t length)
{
    HTTPInfo_t            *http = parser->data;
    ArkimeSession_t       *session = http->session;

#ifdef HTTPDEBUG
    LOG("HTTPDEBUG: which: %d", http->which);
#endif

    if (!(http->inBody & (1 << http->which))) {
        if (arkime_memcasestr(at, length, "password=", 9) ||
            arkime_memcasestr(at, length, "passwd=", 7) ||
            arkime_memcasestr(at, length, "pass=", 5)
           ) {
            arkime_session_add_tag(session, "http:password");
        }

        http->magicString[http->which] = arkime_parsers_magic(session, magicField, at, length);
        http->inBody |= (1 << http->which);

        /* Put small requests in a field. */
        if (http->which == http->urlWhich && length <= config.maxReqBody && length > 0) {
            if (!config.reqBodyOnlyUtf8 || g_utf8_validate(at, length, NULL) == TRUE) {
                arkime_field_string_add(reqBodyField, session, at, length, TRUE);
            }
        }

    }

    const int isRes = parser->status_code != 0;
    if (http->decode[http->which] || ARKIME_EVENT_HAS_LISTENERS(bodyEvents[isRes]))
        http_common_body_data(session, http->decode[http->which], isRes, !http_event_side_ok(http, isRes) ? 0 : isRes ? http->resEventNum : http->reqNum,
                              http->bodyLen[http->which], at, length);

    http->bodyLen[http->which] += length;
    MD5_Update(&http->md5Ctx[http->which], at, length);
    if (config.supportSha256) {
        g_checksum_update(http->sha256[http->which], (guchar *)at, length);
    }

    if (http->multipart[http->which])
        http_multipart_feed(session, http->multipart[http->which], partHeaderEvents[isRes], at, length);

    if (pluginsCbs & ARKIME_PLUGIN_HP_OB)
        arkime_plugins_cb_hp_ob(session, parser, at, length);

    return 0;
}

/******************************************************************************/
// A server that never sent a challenge, like for a page that needs no login, ignores the answer to it
LOCAL void http_ntlm(HTTPInfo_t *http, const http_parser *parser, int ntlmType)
{
    if (ntlmType == 2 && parser->status_code != 0)
        http->ntlmChallenge |= 1 << http->which;
    else if (ntlmType == 3 && parser->status_code == 0 && http->ntlmChallenge & (1 << !http->which)) {
        http->ntlmAuth = 1 << http->which;
        http->ntlmReq = http->reqSeen[http->which];
        http->ntlmChallenge = 0;
    }
}
/******************************************************************************/
// Returns the NTLM message type if there was one
LOCAL int arkime_http_parse_authorization(ArkimeSession_t *session, char *str, gboolean isResponse)
{
    gsize olen;

    while (isspace((unsigned char) *str)) str++;

    const char *space = strchr(str, ' ');

    if (!space)
        return 0;

    // The scheme a server offers in WWW-Authenticate isn't one the client used
    if (!isResponse)
        arkime_field_string_add_lower(atField, session, str, space - str);

    if (strncasecmp("ntlm", str, 4) == 0 || strncasecmp("negotiate", str, 9) == 0) {
        const char *scheme_end = space;
        const char *b64 = scheme_end;
        while (*b64 && isspace((unsigned char) *b64)) b64++;
        if (*b64)
            return arkime_parsers_ntlm_decode_base64(session, b64, strlen(b64));
        return 0;
    }

    // Server challenges have no user
    if (isResponse)
        return 0;

    if (strncasecmp("basic", str, 5) == 0) {
        str += 5;
        while (isspace((unsigned char) *str)) str++;

        int len = strlen(str);
        if (len < 2)
            return 0;

        // Yahoo reused Basic
        if (len < 6 || memcmp("token=", str, 6) != 0) {
            g_base64_decode_inplace(str, &olen);
            if (olen == 0)
                return 0;
            char *colon = strchr(str, ':');
            if (colon)
                *colon = 0;
            arkime_field_string_add(userField, session, str, -1, TRUE);
        }
    } else if (strncasecmp("digest", str, 6) == 0) {
        str += 5;
        while (isspace((unsigned char) *str)) str++;

        char *username = strstr(str, "username");
        if (!username) return 0;
        str = username + 8;
        while (isspace((unsigned char) *str)) str++;
        if (*str != '=') return 0;
        str++; // equal
        while (isspace((unsigned char) *str)) str++;

        int quote = 0;
        if (*str == '"') {
            quote = 1;
            str++;
        }
        const char *end = str;
        while (*end && (*end != '"' || !quote) && (*end != ',' || quote)) {
            end++;
        }
        arkime_field_string_add(userField, session, str, end - str, TRUE);
    }
    return 0;
}
/******************************************************************************/
LOCAL void http_add_value(ArkimeSession_t *session, HTTPInfo_t *http)
{
    int                     pos  = http->pos[http->which];
    const char             *s    = http->valueString[http->which]->str;
    int                     l    = http->valueString[http->which]->len;

    http_common_add_header_value(session, pos, s, l);

    g_string_truncate(http->valueString[http->which], 0);
    http->pos[http->which] = 0;
}
/******************************************************************************/
LOCAL int arkime_hp_cb_on_message_complete(http_parser *parser)
{
    HTTPInfo_t            *http = parser->data;
    ArkimeSession_t       *session = http->session;

#ifdef HTTPDEBUG
    LOG("HTTPDEBUG: which: %d", http->which);
#endif

    if (pluginsCbs & ARKIME_PLUGIN_HP_OMC)
        arkime_plugins_cb_hp_omc(session, parser);

    // Only an error inside a message is tagged, not junk after a whole one
    http->inHeader &= ~(1 << http->which);

    // The last trailer is done too, and isn't part of the next message's first header
    if (http->inValue & (1 << http->which)) {
        http->inValue &= ~(1 << http->which);
        http_event_header_done(session, http, parser->status_code != 0);
        g_string_truncate(http->header[http->which], 0);
        if (http->pos[http->which])
            http_add_value(session, http);
    }

    HTTPBody_t body = {.filename = http->filename[http->which]};

    if (http->inBody & (1 << http->which))
        http_common_body_done(session, &http->md5Ctx[http->which], config.supportSha256 ? http->sha256[http->which] : NULL, http->magicString[http->which], &body);

    if (http->decode[http->which]) {
        http_common_decode_done(session, http->decode[http->which], &body);
        http->decode[http->which] = NULL;
    }

    // After the hashes are known
    const int isRes = parser->status_code != 0;
    if (http_event_side_ok(http, isRes) && (isRes || parser->http_major < 2))
        http_common_event_done(session, isRes, parser->status_code, http->bodyLen[http->which], isRes ? http->resEventNum : http->reqNum, &body);

    arkime_field_int_add(http->which == http->urlWhich ? reqBodyLenField : resBodyLenField, session, http->bodyLen[http->which]);
    http->bodyLen[http->which] = 0;

    // A Host in the trailers isn't the next request's
    if (!isRes && http->hostString) {
        g_string_free(http->hostString, TRUE);
        http->hostString = NULL;
    }

    return 0;
}

/******************************************************************************/
LOCAL int arkime_hp_cb_on_header_field(http_parser *parser, const char *at, size_t length)
{
    HTTPInfo_t            *http = parser->data;
    ArkimeSession_t       *session = http->session;

#ifdef HTTPDEBUG
    LOG("HTTPDEBUG: which: %d field: %.*s", http->which, (int)length, at);
#endif

    if (http->inValue & (1 << http->which)) {
        http->inValue &= ~(1 << http->which);

        http_event_header_done(session, http, parser->status_code != 0);

        g_string_truncate(http->header[http->which], 0);

        if (http->pos[http->which]) {
            http_add_value(session, http);
        }
    }

    if ((http->inHeader & (1 << http->which)) == 0) {
        http->inHeader |= (1 << http->which);
        if (http->urlString && parser->status_code == 0 && pluginsCbs & ARKIME_PLUGIN_HP_OU) {
            arkime_plugins_cb_hp_ou(session, parser, http->urlString->str, http->urlString->len);
        }
    }

    if (!http->header[http->which])
        http->header[http->which] = g_string_sized_new(32);
    GString *header = http->header[http->which];
    if (header->len < HTTP_HEADER_NAME_MAX)
        g_string_append_len(header, at, MIN(length, HTTP_HEADER_NAME_MAX - header->len));

    return 0;
}

/******************************************************************************/
LOCAL int arkime_hp_cb_on_header_value(http_parser *parser, const char *at, size_t length)
{
    HTTPInfo_t            *http = parser->data;
    ArkimeSession_t       *session = http->session;
    ArkimeString_t        *hstring;
    const char            *header = http->header[http->which]->str;

#ifdef HTTPDEBUG
    LOG("HTTPDEBUG: which: %d value: %.*s", http->which, (int)length, at);
#endif

    if ((http->inValue & (1 << http->which)) == 0) {
        http->inValue |= (1 << http->which);

        const int headerLen = http->header[http->which]->len;
        arkime_plugins_cb_hp_ohfr(session, parser, header, headerLen);
        char *lower = g_ascii_strdown(header, headerLen);
        arkime_plugins_cb_hp_ohf(session, parser, lower, headerLen);

        if (http->which == http->urlWhich)
            HASH_FIND(s_, httpReqHeaders, lower, hstring);
        else
            HASH_FIND(s_, httpResHeaders, lower, hstring);

        http->pos[http->which] = (long)(hstring ? hstring->uw : 0);

        if (http->pos[http->which] == 0) { // Header was not defined
            if ((http->which == http->urlWhich) && config.parseHTTPHeaderRequestAll) { // Header in request
                arkime_field_string_add(headerReqField, session, lower, -1, TRUE);
                http->pos[http->which] = (long) headerReqValue;
            } else if ((http->which != http->urlWhich) && config.parseHTTPHeaderResponseAll) { // Header in response
                arkime_field_string_add(headerResField, session, lower, -1, TRUE);
                http->pos[http->which] = (long) headerResValue;
            }
        }

        if (http->which == http->urlWhich)
            arkime_field_string_add(tagsReqField, session, lower, -1, TRUE);
        else {
            arkime_field_string_add(tagsResField, session, lower, -1, TRUE);
            if (strcmp(lower, "upgrade") == 0 && length >= 3 && memcmp(at, "h2c", 3) == 0 && http->http2Upgrade == 0) {
                http->http2Upgrade = 1;
            }
        }
        // Only the first Host counts, joined they would be a name that wasn't sent
        if (http->which == http->urlWhich && strcmp(lower, "host") == 0) {
            http->repeatHost = http->hostString && http->hostString->len > 0;
            if (http->repeatHost)
                arkime_session_add_tag(session, "http:multiple-hosts");
        }
        if (strcmp(lower, "upgrade") == 0 && length >= 9 && strncasecmp((const char *)at, "websocket", 9) == 0) {
            http->websocketUpgrade = 1;
        }

        const int isRes = parser->status_code != 0;
        if (http_event_side_ok(http, isRes)) {
            if (ARKIME_EVENT_HAS_LISTENERS(headerEvents[isRes]) && arkime_event_wants_str(headerEvents[isRes], 0, lower, headerLen))
                http->evWant |= (1 << http->which);
            if (isRes && ARKIME_EVENT_HAS_LISTENERS(partHeaderEvents[isRes]) && strcmp(lower, "content-type") == 0)
                http->evContentType |= (1 << http->which);
        }
        if (strncmp(lower, "content-", 8) == 0) {
            if (!isRes && strcmp(lower + 8, "type") == 0)
                http->evContentType |= (1 << http->which);
            else if (strcmp(lower + 8, "encoding") == 0)
                http->evEncoding |= (1 << http->which);
            else if (strcmp(lower + 8, "disposition") == 0)
                http->evDisposition |= (1 << http->which);
        }
        g_free(lower);
    }

    if ((http->evWant | http->evContentType | http->evEncoding | http->evDisposition) & (1 << http->which)) {
        if (!http->evValue[http->which])
            http->evValue[http->which] = g_string_new_len(at, length);
        else
            HTTP_GSTR_APPEND(http->evValue[http->which], at, length);
    }

    arkime_plugins_cb_hp_ohv(session, parser, at, length);

    // Request side
    if (http->which == http->urlWhich) {
        if (strcasecmp("host", header) == 0) {
            if (!http->hostString)
                http->hostString = g_string_new_len(at, length);
            else if (!http->repeatHost)
                HTTP_GSTR_APPEND(http->hostString, at, length);
        } else if (strcasecmp("cookie", header) == 0) {
            if (!http->cookieString)
                http->cookieString = g_string_new_len(at, length);
            else
                HTTP_GSTR_APPEND(http->cookieString, at, length);
        } else if (strcasecmp("authorization", header) == 0) {
            if (!http->authString[http->which])
                http->authString[http->which] = g_string_new_len(at, length);
            else
                HTTP_GSTR_APPEND(http->authString[http->which], at, length);
        } else if (strcasecmp("proxy-authorization", header) == 0) {
            if (!http->proxyAuthString[http->which])
                http->proxyAuthString[http->which] = g_string_new_len(at, length);
            else
                HTTP_GSTR_APPEND(http->proxyAuthString[http->which], at, length);
        }
    } else {
        if (strcasecmp("www-authenticate", header) == 0) {
            if (!http->authString[http->which])
                http->authString[http->which] = g_string_new_len(at, length);
            else
                HTTP_GSTR_APPEND(http->authString[http->which], at, length);
        } else if (strcasecmp("proxy-authenticate", header) == 0) {
            if (!http->proxyAuthString[http->which])
                http->proxyAuthString[http->which] = g_string_new_len(at, length);
            else
                HTTP_GSTR_APPEND(http->proxyAuthString[http->which], at, length);
        }
    }

    if (http->pos[http->which]) {
        if (!http->valueString[http->which])
            http->valueString[http->which] = g_string_new_len(at, length);
        else
            HTTP_GSTR_APPEND(http->valueString[http->which], at, length);
    }

    return 0;
}
/******************************************************************************/
LOCAL int arkime_hp_cb_on_headers_complete(http_parser *parser)
{
    HTTPInfo_t            *http = parser->data;
    ArkimeSession_t       *session = http->session;
    char                   version[20];
    int                    skipBody = 0;

#ifdef HTTPDEBUG
    LOG("HTTPDEBUG: which: %d code: %d method: %d upgrade: %d", http->which, parser->status_code, parser->method, parser->upgrade);
#endif

    // Only CONNECT or a 101 response switches protocols, any other Upgrade header stays http
    if (parser->upgrade && parser->method != HTTP_CONNECT && parser->status_code != 101)
        parser->upgrade = 0;

    if (http->http2Upgrade == 1 && parser->status_code != 0)
        http->http2Upgrade = (parser->status_code == 101) ? 2 : 0;

    if (parser->method == HTTP_CONNECT && parser->status_code == 0) {
        // Wait for the proxy's response before reclassifying
        http->isConnect |= (1 << http->which);
    } else if (http->isConnect && parser->status_code >= 200) {
        if (parser->status_code < 300) {
            // Both directions become tunnel bytes after the headers, skip the fake
            // EOF-terminated body so tunnel bytes aren't hashed as http body
            http->reclassify = 0x3 & ~http->classified;
            http->isConnect = 0x3;
            skipBody = 1;
        } else {
            http->isConnect = 0;
        }
    }

    int len = arkime_snprintf_len(version, sizeof(version), "%d.%d", parser->http_major, parser->http_minor);

    if (parser->status_code == 0) {
        if (parser->method <= HTTP_MAX_METHOD)
            http->methodCounts[parser->method]++;
        arkime_field_string_add(methodField, session, http_method_str(parser->method), -1, TRUE);
        arkime_field_string_add(verReqField, session, version, len, TRUE);
    } else {
        arkime_field_int_add(statuscodeField, session, parser->status_code);
        arkime_field_string_add(verResField, session, version, len, TRUE);
        GString **msg = &http->statusMsgString[http->which];
        if (!*msg)
            *msg = g_string_new("");
        g_strstrip((*msg)->str);
        g_string_set_size(*msg, strlen((*msg)->str));
        if ((*msg)->len)
            arkime_field_string_add(statusMsgField, session, (*msg)->str, (*msg)->len, TRUE);
    }

    if (http->inValue & (1 << http->which) && http->pos[http->which]) {
        http_add_value(session, http);
    }

    if (http->inValue & (1 << http->which))
        http_event_header_done(session, http, parser->status_code != 0);

    if (http->header[http->which])
        g_string_truncate(http->header[http->which], 0);

    // The next request can be partly read already when a response is done, then what is kept of it isn't
    // complete. With no request to answer it is from one that broke, there won't be more of it.
    const gboolean answers = parser->status_code != 0 && http->resSeen[http->which] < http->reqSeen[!http->which];

    if (http->urlString && !answers) {
        const char *ch = http->urlString->str;
        while (*ch) {
            if (*ch < 32) {
                arkime_session_add_tag(session, "http:control-char");
                break;
            }
            ch++;
        }
    }

    if (http->cookieString && http->cookieString->str[0] && !answers) {
        http_common_parse_cookie(session, http->cookieString->str, http->cookieString->len);
        g_string_truncate(http->cookieString, 0);
    }

    // These never have a body, whatever length they say. Reading one would lose the responses after it
    if ((parser->status_code >= 100 && parser->status_code < 200) || parser->status_code == 204 || parser->status_code == 304)
        skipBody = 1;

    if (parser->status_code == 0) {
        http->reqSeen[http->which]++;
        http->headReqs[http->which] = http->headReqs[http->which] << 1 | (parser->method == HTTP_HEAD);
    } else if (parser->status_code >= 200 && answers) {
        // Nor does the response to a HEAD
        const uint32_t back = http->reqSeen[!http->which] - http->resSeen[http->which] - 1;
        if (back < 64 && (http->headReqs[!http->which] >> back) & 1)
            skipBody = 1;
        http->resSeen[http->which]++;
    }

    // Requests can be pipelined before the one with the answer
    if (parser->status_code >= 200 && http->ntlmAuth & (1 << !http->which) && http->resSeen[http->which] >= http->ntlmReq) {
        // Answered before or without looking at the login
        if (parser->status_code != 400 && parser->status_code < 500)
            arkime_parsers_ntlm_result(session, parser->status_code != 401 && parser->status_code != 407);
        http->ntlmAuth = 0;
    }

    if (http->authString[http->which] && http->authString[http->which]->str[0]) {
        http_ntlm(http, parser, arkime_http_parse_authorization(session, http->authString[http->which]->str, parser->status_code != 0));
        g_string_truncate(http->authString[http->which], 0);
    }

    /* Adding an additional check for proxy-authorization string*/
    if (http->proxyAuthString[http->which] && http->proxyAuthString[http->which]->str[0]) {
        http_ntlm(http, parser, arkime_http_parse_authorization(session, http->proxyAuthString[http->which]->str, parser->status_code != 0));
        g_string_truncate(http->proxyAuthString[http->which], 0);
    }

    if (http->hostString && !answers) {
        g_string_ascii_down(http->hostString);
    }

    // Events fire here, with all the headers seen, so a request event has its host
    if (parser->status_code == 0) {
        // Only the client's requests are numbered, as only they fire events
        if (http->which == 0) {
            http->reqNum++;
            http->clientRequest = 1;
        }
        http->requestSides |= 1 << http->which;
        // Not the PRI preface of http2, which fires its own
        if (http->urlString && parser->http_major < 2 && http_event_side_ok(http, 0) && ARKIME_EVENT_HAS_LISTENERS(requestEvent))
            http_event_request(session, http, parser, version);
    } else if (http_event_side_ok(http, 1)) {
        // Only counted once the client sent a request, one before that answers a request that wasn't captured
        // An interim 1xx response is for the same request as the final response after it
        const int num = http->resEventNum = http->resNum + 1;
        if (parser->status_code >= 200)
            http->resNum = num;
        http_common_event_response(session, parser->status_code, http->statusMsgString[http->which]->str, http->statusMsgString[http->which]->len, version, num);
    }

    gboolean truncated = FALSE;
    if (answers) {
        // The url and host of the next request
    } else if (http->urlString && http->hostString) {
        const char *colon = strchr(http->hostString->str, ':');
        if (colon) {
            arkime_field_string_add(hostField, session, http->hostString->str, colon - http->hostString->str, TRUE);
        } else {
            arkime_field_string_add(hostField, session, http->hostString->str, http->hostString->len, TRUE);
        }

        http_common_parse_url(session, http->urlString->str, http->urlString->len);

        if (http->urlString->str[0] != '/') {
            const char *result = strstr(http->urlString->str, http->hostString->str);

            /* If the host header is in the first 8 bytes of url then just use the url */
            if (result && result - http->urlString->str <= 8) {
                if (http->urlString->len > MAX_URL_LENGTH) {
                    truncated = TRUE;
                    g_string_truncate(http->urlString, MAX_URL_LENGTH);
                }
                if (!arkime_field_string_add(urlsField, session, http->urlString->str, http->urlString->len, FALSE))
                    g_free(http->urlString->str);
                (g_string_free)(http->urlString, FALSE);
                g_string_free(http->hostString, TRUE);
            } else {
                /* Host header doesn't match the url */
                g_string_append(http->hostString, ";");
                g_string_append(http->hostString, http->urlString->str);

                if (http->hostString->len > MAX_URL_LENGTH) {
                    truncated = TRUE;
                    g_string_truncate(http->hostString, MAX_URL_LENGTH);
                }
                if (!arkime_field_string_add(urlsField, session, http->hostString->str, http->hostString->len, FALSE))
                    g_free(http->hostString->str);

                g_string_free(http->urlString, TRUE);
                (g_string_free)(http->hostString, FALSE);
            }
        } else {
            /* Normal case, url starts with /, so no extra host in url */
            g_string_append(http->hostString, http->urlString->str);

            if (http->hostString->len > MAX_URL_LENGTH) {
                truncated = TRUE;
                g_string_truncate(http->hostString, MAX_URL_LENGTH);
            }
            if (!arkime_field_string_add(urlsField, session, http->hostString->str, http->hostString->len, FALSE))
                g_free(http->hostString->str);
            g_string_free(http->urlString, TRUE);
            (g_string_free)(http->hostString, FALSE);
        }

        http->urlString = NULL;
        http->hostString = NULL;
    } else if (http->urlString) {
        http_common_parse_url(session, http->urlString->str, http->urlString->len);

        if (http->urlString->len > MAX_URL_LENGTH) {
            truncated = TRUE;
            g_string_truncate(http->urlString, MAX_URL_LENGTH);
        }
        if (!arkime_field_string_add(urlsField, session, http->urlString->str, http->urlString->len, FALSE))
            g_free(http->urlString->str);
        (g_string_free)(http->urlString, FALSE);

        http->urlString = NULL;
    } else if (http->hostString) {
        const char *colon = strchr(http->hostString->str, ':');
        if (colon) {
            arkime_field_string_add(hostField, session, http->hostString->str, colon - http->hostString->str, TRUE);
        } else {
            arkime_field_string_add(hostField, session, http->hostString->str, http->hostString->len, TRUE);
        }

        g_string_free(http->hostString, TRUE);
        http->hostString = NULL;
    }

    if (truncated)
        arkime_session_add_tag(session, "http:url-truncated");

    // Only the server's response confirms, a client can send a response too
    const gboolean serverResponse = parser->status_code != 0 && ARKIME_SESSION_CAN_REPLY(session, http->which, http->requestSides);
    if (serverResponse) {
        arkime_session_confirm_protocol(session, "http");
        if (arkime_session_has_protocol(session, "winrm"))
            arkime_session_confirm_protocol(session, "winrm");
    } else {
        arkime_session_add_protocol(session, "http");
    }

    if (http->websocketUpgrade && parser->status_code == 101) {
        if (serverResponse)
            arkime_session_confirm_protocol(session, "websocket");
        http->websocketUpgrade = 2; // signal http_parse to hand off to websocket parser
    }

    if (pluginsCbs & ARKIME_PLUGIN_HP_OHC)
        arkime_plugins_cb_hp_ohc(session, parser);

    return skipBody;
}

/*############################## SHARED ##############################*/
/******************************************************************************/
LOCAL void http_save(ArkimeSession_t *session, void *uw, int final);
/******************************************************************************/
// A status line starts with HTTP/1., a request line of any method ends with it.
// Without a whole line yet, an uppercase method token is enough
LOCAL gboolean http_is_message_start(const uint8_t *data, int len)
{
    if (len <= 0)
        return FALSE;

    if (memcmp(data, "HTTP/1.", MIN(len, 7)) == 0)
        return TRUE;

    if (!g_ascii_isupper(data[0]))
        return FALSE;

    const uint8_t *eol = memchr(data, '\n', len);
    if (eol)
        return arkime_memstr((const char *)data, eol - data, " HTTP/1.", 8) != NULL;

    int i = 1;
    while (i < len && g_ascii_isupper(data[i]))
        i++;
    return i == len || data[i] == ' ';
}
/******************************************************************************/
// After a 101 the rest of the connection belongs to the upgraded protocol. Its hook
// takes over this parser's slot and gets data, so http must not be used after this returns TRUE
LOCAL gboolean http_handoff(ArkimeSession_t *session, HTTPInfo_t *http, const uint8_t *data, int remaining, int which)
{
    const char *name;

    if (http->http2Upgrade == 2)
        name = "http2";
    else if (http->websocketUpgrade == 2)
        name = "websocket";
    else
        return FALSE;

    http_save(session, http, FALSE); // flush method counts before http is freed

    ArkimeParserInfo_t *info = g_hash_table_lookup(httpSubParsers, name);
    if (info && info->parserFunc) {
        info->parserFunc(session, http, data, remaining, which);
    } else {
        arkime_parsers_classify_tcp(session, data, remaining, which);
        arkime_parsers_unregister(session, http);
    }
    return TRUE;
}
/******************************************************************************/
LOCAL int http_parse(ArkimeSession_t *session, void *uw, const uint8_t *data, int remaining, int which)
{
    HTTPInfo_t            *http          = uw;

    if (http_handoff(session, http, data, remaining, which))
        return 0;

    http->which = which;
#ifdef HTTPDEBUG
    LOG("HTTPDEBUG: enter %d - %d %.*s", which, remaining, remaining, data);
#endif

    if (http->isConnect) {
        // Check if either side needs to be classified
        if (http->reclassify & (1 << which)) {
            http->reclassify &= ~(1 << which);

            // Plain http through the tunnel, keep parsing it here
            if (http_is_message_start(data, remaining)) {
                http->isConnect = 0;
                http->reclassify = 0;
                http->tunnelHttp = 1;
            } else {
                arkime_parsers_classify_tcp(session, data, remaining, which);

                // Both sides have been reclassified, remove http parser
                if (http->reclassify == 0 && http->isConnect == 0x3) {
                    http_save(session, http, FALSE); // flush method counts before unregister
                    arkime_parsers_unregister(session, uw);
                }
                return 0;
            }
        }
    }

    if ((http->wParsers & (1 << which)) == 0) {
        return 0;
    }

    while (remaining > 0) {
        int len = http_parser_execute(&http->parsers[which], &parserSettings, (char *)data, remaining);
#ifdef HTTPDEBUG
        LOG("HTTPDEBUG: parse result: %d input: %d errno: %d", len, remaining, http->parsers[which].http_errno);
#endif
        if (len <= 0) {
            // Tunnel bytes after a CONNECT whose reply hasn't been seen, or that only looked
            // like http, let the classifiers have them
            if (((http->isConnect & (1 << which)) && http->isConnect != 0x3) || http->tunnelHttp) {
                arkime_parsers_classify_tcp(session, data, remaining, which);
                http->classified |= (1 << which);
            } else if (http->inHeader & (1 << which)) {
                // A message broke after its first header, in the headers or the body framing.
                // Where it ends isn't known so the rest of this direction isn't parsed, tag
                // the gap. Errors before a header are other protocols, HTTP/2 or junk
                arkime_session_add_tag(session, "http:parse-error");
            }
            http->wParsers &= ~(1 << which);
            if (!http->wParsers) {
                arkime_parsers_unregister(session, uw);
            }
            break;
        }
        data += len;
        remaining -= len;

        // A 101 switched protocols, the rest of this segment is the new protocol
        if (remaining > 0 && http_handoff(session, http, data, remaining, which))
            return 0;
    }
    return 0;
}
/******************************************************************************/
LOCAL void http_save(ArkimeSession_t *session, void *uw, int final)
{
    HTTPInfo_t            *http          = uw;

    for (int i = 0; i <= HTTP_MAX_METHOD; i++) {
        if (!http->methodCounts[i])
            continue;

        // Each SCTP stream has its own count, the field has the total
        arkime_field_int_sum(methodCountFields[i], session, http->methodCounts[i]);
        http->methodCounts[i] = 0;
    }
    if (!final)
        return;

#ifdef HTTPDEBUG
    LOG("Save callback %d", final);
#endif
    if (http->wParsers & 0x1) {
        http_parser_execute(&http->parsers[0], &parserSettings, 0, 0);
    }

    if (http->wParsers & 0x2) {
        http_parser_execute(&http->parsers[1], &parserSettings, 0, 0);
    }

}
/******************************************************************************/
LOCAL void http_free(ArkimeSession_t UNUSED(*session), void *uw)
{
    HTTPInfo_t            *http          = uw;

    if (http->urlString)
        g_string_free(http->urlString, TRUE);
    if (http->hostString)
        g_string_free(http->hostString, TRUE);
    if (http->cookieString)
        g_string_free(http->cookieString, TRUE);
    for (int i = 0; i < 2; i++) {
        if (http->header[i])
            g_string_free(http->header[i], TRUE);
        if (http->authString[i])
            g_string_free(http->authString[i], TRUE);
        if (http->proxyAuthString[i])
            g_string_free(http->proxyAuthString[i], TRUE);
        if (http->statusMsgString[i])
            g_string_free(http->statusMsgString[i], TRUE);
    }
    if (http->valueString[0])
        g_string_free(http->valueString[0], TRUE);
    if (http->valueString[1])
        g_string_free(http->valueString[1], TRUE);
    for (int i = 0; i < 2; i++) {
        if (http->evValue[i])
            g_string_free(http->evValue[i], TRUE);
        if (http->multipart[i])
            ARKIME_TYPE_FREE(HTTPMultipart_t, http->multipart[i]);
        http_common_decode_free(http->decode[i]);
        g_free(http->filename[i]);
    }
    if (config.supportSha256) {
        g_checksum_free(http->sha256[0]);
        g_checksum_free(http->sha256[1]);
    }

    ARKIME_TYPE_FREE(HTTPInfo_t, http);
}
/******************************************************************************/
LOCAL void http_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    // Each SCTP stream has its own parsers, so the session having http isn't enough
    if (session->mProtocol == mProtocolSctp ? arkime_parsers_has_registered(session, http_parse) : arkime_session_has_protocol(session, "http"))
        return;

    // SIP shares the method names, its request line ends in SIP/2.0
    const char *crlf = arkime_memstr((const char *)data, MIN(len, 200), "\r\n", 2);
    if (crlf && crlf - (const char *)data >= 8 && memcmp(crlf - 8, " SIP/2.0", 8) == 0)
        return;

    arkime_session_add_protocol(session, "http");

    HTTPInfo_t            *http          = ARKIME_TYPE_ALLOC0(HTTPInfo_t);

    if (config.supportSha256) {
        http->sha256[0] = g_checksum_new(G_CHECKSUM_SHA256);
        http->sha256[1] = g_checksum_new(G_CHECKSUM_SHA256);
    }

    http_parser_init(&http->parsers[0], HTTP_BOTH);
    http_parser_init(&http->parsers[1], HTTP_BOTH);
    http->wParsers = 3;
    http->parsers[0].data = http;
    http->parsers[1].data = http;

    http->session = session;

    arkime_parsers_register2(session, http_parse, http, http_free, http_save);
}
/******************************************************************************/
void arkime_parser_init()
{
    httpSubParsers = arkime_parsers_get_sub("http");

    // num is the request's number in the session, or in the stream on SCTP, a response has the num of the request it answers
    requestEvent        = arkime_event_define("http.request", "method:s,target:s,uri_path:s,host_http:s,version:s,num:i");
    responseEvent       = arkime_event_define("http.response", "statuscode:i,version:s,num:i,statusmsg:s");
    headerEvents[0]     = arkime_event_define("http.request.header", "name:s,value:s");
    headerEvents[1]     = arkime_event_define("http.response.header", "name:s,value:s");
    partHeaderEvents[0] = arkime_event_define("http.request.part_header", "name:s,value:s,part:i");
    partHeaderEvents[1] = arkime_event_define("http.response.part_header", "name:s,value:s,part:i");
    bodyEvents[0]       = arkime_event_define("http.request.body", "data:b,offset:i,num:i");
    bodyEvents[1]       = arkime_event_define("http.response.body", "data:b,offset:i,num:i");
    doneEvents[0]       = arkime_event_define("http.request.done", "bodylen_src:i,num:i,md5:s,sha256:s,bodymagic:s,filename:s");
    doneEvents[1]       = arkime_event_define("http.response.done", "statuscode:i,bodylen_dst:i,num:i,md5:s,sha256:s,bodymagic:s,filename:s");

    static const char *method_strings[] = {
#define XX(num, name, string) #string,
        HTTP_METHOD_MAP(XX)
#undef XX
        0
    };

    hostField = arkime_field_define("http", "lotermfield",
                                    "host.http", "HTTP Host", "http.host",
                                    "HTTP host header field",
                                    ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                    "aliases", "[\"http.host\"]",
                                    "category", "host",
                                    (char *)NULL);

    arkime_field_define("http", "lotextfield",
                        "host.http.tokens", "HTTP Host Tokens", "http.hostTokens",
                        "HTTP host Tokens header field",
                        ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_FAKE,
                        "aliases", "[\"http.host.tokens\"]",
                        (char *)NULL);

    urlsField = arkime_field_define("http", "termfield",
                                    "http.uri", "HTTP URI", "http.uri",
                                    "URIs for request",
                                    ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                    "category", "[\"url\",\"host\"]",
                                    (char *)NULL);

    arkime_field_define("http", "lotextfield",
                        "http.uri.tokens", "HTTP URI Tokens", "http.uriTokens",
                        "URI tokens for request",
                        ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    xffField = arkime_field_define("http", "ip",
                                   "ip.xff", "HTTP XFF IP", "http.xffIp",
                                   "X-Forwarded-For Header",
                                   ARKIME_FIELD_TYPE_IP_GHASH, ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_IPPRE,
                                   "category", "ip",
                                   (char *)NULL);

    uaField = arkime_field_define("http", "termfield",
                                  "http.user-agent", "HTTP Useragent", "http.useragent",
                                  "User-Agent Header",
                                  ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                  (char *)NULL);

    arkime_field_define("http", "lotextfield",
                        "http.user-agent.tokens", "HTTP Useragent Tokens", "http.useragentTokens",
                        "User-Agent Header Tokens",
                        ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    tagsReqField = arkime_field_define("http", "lotermfield",
                                       "http.hasheader.src", "HTTP Src Header", "http.requestHeader",
                                       "Request has header present",
                                       ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    tagsResField = arkime_field_define("http", "lotermfield",
                                       "http.hasheader.dst", "HTTP Dst Header", "http.responseHeader",
                                       "Response has header present",
                                       ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    headerReqField = arkime_field_define("http", "lotermfield",
                                         "http.header.request.field", "Request Header Fields", "http.requestHeaderField",
                                         "Contains Request header fields",
                                         ARKIME_FIELD_TYPE_STR_ARRAY, ARKIME_FIELD_FLAG_NODB,
                                         (char *)NULL);

    headerReqValue = arkime_field_define("http", "lotermfield",
                                         "http.hasheader.src.value", "Request Header Values", "http.requestHeaderValue",
                                         "Contains request header values",
                                         ARKIME_FIELD_TYPE_STR_ARRAY, ARKIME_FIELD_FLAG_CNT,
                                         (char *)NULL);

    headerResField = arkime_field_define("http", "lotermfield",
                                         "http.header.response.field", "Response Header fields", "http.responseHeaderField",
                                         "Contains response header fields",
                                         ARKIME_FIELD_TYPE_STR_ARRAY, ARKIME_FIELD_FLAG_NODB,
                                         (char *)NULL);

    headerResValue = arkime_field_define("http", "lotermfield",
                                         "http.hasheader.dst.value", "Response Header Values", "http.responseHeaderValue",
                                         "Contains response header values",
                                         ARKIME_FIELD_TYPE_STR_ARRAY, ARKIME_FIELD_FLAG_CNT,
                                         (char *)NULL);

    arkime_field_define("http", "lotermfield",
                        "http.hasheader", "Has Src or Dst Header", "hhall",
                        "Shorthand for http.hasheader.src or http.hasheader.dst",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        "regex", "^http\\\\.hasheader\\\\.(?:(?!(cnt|value)$).)*$",
                        (char *)NULL);

    arkime_field_define("http", "lotermfield",
                        "http.hasheader.value", "Has Value in Src or Dst Header", "hhvalueall",
                        "Shorthand for http.hasheader.src.value or http.hasheader.dst.value",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        "regex", "^http\\\\.hasheader\\\\.(src|dst)\\\\.value$",
                        (char *)NULL);

    md5Field = arkime_field_define("http", "lotermfield",
                                   "http.md5", "HTTP Body MD5", "http.md5",
                                   "MD5 of http body response",
                                   ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                   "category", "md5",
                                   (char *)NULL);

    if (config.supportSha256) {
        sha256Field = arkime_field_define("http", "lotermfield",
                                          "http.sha256", "HTTP Body SHA256", "http.sha256",
                                          "SHA256 of http body response",
                                          ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                          "category", "sha256",
                                          (char *)NULL);
    }

    filenameField = arkime_field_define("http", "termfield",
                                        "http.filename", "HTTP Filename", "http.filename",
                                        "File names of HTTP downloads and uploads, from the Content-Disposition header",
                                        ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_FORCE_UTF8,
                                        (char *)NULL);

    arkime_field_define("http", "termfield",
                        "http.version", "HTTP Version", "httpversion",
                        "HTTP version number",
                        0, ARKIME_FIELD_FLAG_FAKE,
                        "regex", "^http.version.[a-z]+$",
                        (char *)NULL);

    verReqField = arkime_field_define("http", "termfield",
                                      "http.version.src", "HTTP Src Version", "http.clientVersion",
                                      "Request HTTP version number",
                                      ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    verResField = arkime_field_define("http", "termfield",
                                      "http.version.dst", "HTTP Dst Version", "http.serverVersion",
                                      "Response HTTP version number",
                                      ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    pathField = arkime_field_define("http", "termfield",
                                    "http.uri.path", "HTTP URI Path", "http.path",
                                    "Path portion of URI",
                                    ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                    (char *)NULL);

    keyField = arkime_field_define("http", "termfield",
                                   "http.uri.key", "HTTP QS Keys", "http.key",
                                   "Keys from query string of URI",
                                   ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                   (char *)NULL);

    valueField = arkime_field_define("http", "termfield",
                                     "http.uri.value", "HTTP QS Values", "http.value",
                                     "Values from query string of URI",
                                     ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                     (char *)NULL);

    cookieKeyField = arkime_field_define("http", "termfield",
                                         "http.cookie.key", "HTTP Cookie Keys", "http.cookieKey",
                                         "The keys to cookies sent up in requests",
                                         ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                         (char *)NULL);

    cookieValueField = arkime_field_define("http", "termfield",
                                           "http.cookie.value", "HTTP Cookie Values", "http.cookieValue",
                                           "The values of cookies sent in requests",
                                           ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                           (char *)NULL);

    methodField = arkime_field_define("http", "termfield",
                                      "http.method", "HTTP Request Method", "http.method",
                                      "HTTP Request Method",
                                      ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    magicField = arkime_field_define("http", "termfield",
                                     "http.bodymagic", "HTTP Body Magic", "http.bodyMagic",
                                     "The content type of body determined by libfile/magic",
                                     ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                     (char *)NULL);

    userField = arkime_field_define("http", "termfield",
                                    "http.user", "HTTP User", "http.user",
                                    "HTTP Auth User",
                                    ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                    "category", "user",
                                    (char *)NULL);

    atField = arkime_field_define("http", "lotermfield",
                                  "http.authtype", "HTTP Auth Type", "http.authType",
                                  "HTTP Auth Type",
                                  ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                  (char *)NULL);

    reqBodyLenField = arkime_field_define("http", "integer",
                                          "http.bodylen.src", "Request Body Length", "http.requestBodyLen",
                                          "Length of the request body in bytes",
                                          ARKIME_FIELD_TYPE_INT_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                          (char *)NULL);

    resBodyLenField = arkime_field_define("http", "integer",
                                          "http.bodylen.dst", "Response Body Length", "http.responseBodyLen",
                                          "Length of the response body in bytes",
                                          ARKIME_FIELD_TYPE_INT_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                          (char *)NULL);

    statuscodeField = arkime_field_define("http", "integer",
                                          "http.statuscode", "HTTP Status Code", "http.statuscode",
                                          "Response HTTP numeric status code",
                                          ARKIME_FIELD_TYPE_INT_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                          (char *)NULL);

    statusMsgField = arkime_field_define("http", "termfield",
                                         "http.statusmsg", "HTTP Status Message", "http.statusMsg",
                                         "Response HTTP status message, such as Not Found",
                                         ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                         (char *)NULL);

    reqBodyField = arkime_field_define("http", "termfield",
                                       "http.reqbody", "HTTP Request Body", "http.requestBody",
                                       "HTTP Request Body",
                                       ARKIME_FIELD_TYPE_STR_HASH, 0,
                                       (char *)NULL);

    for (int i = 0; i <= HTTP_MAX_METHOD; i++) {
        char exp[100];
        char name[100];
        char db[100];
        char help[100];
        snprintf(exp, sizeof(exp), "http.method.%s", http_method_str(i));
        snprintf(name, sizeof(name), "Method %s Count", http_method_str(i));
        snprintf(db, sizeof(db), "http.method-%s", http_method_str(i));
        snprintf(help, sizeof(help), "Number of %s method calls in session", http_method_str(i));

        methodCountFields[i] = arkime_field_define("http", "integer",
                                                   exp, name, db,
                                                   help,
                                                   ARKIME_FIELD_TYPE_INT,  0,
                                                   (char *)NULL);
    }

    HASH_INIT(s_, httpReqHeaders, arkime_string_hash, arkime_string_cmp);
    HASH_INIT(s_, httpResHeaders, arkime_string_hash, arkime_string_cmp);

    arkime_config_add_header(&httpReqHeaders, "x-forwarded-for", xffField);
    arkime_config_add_header(&httpReqHeaders, "user-agent", uaField);
    arkime_config_add_header(&httpReqHeaders, "host", hostField);
    arkime_config_load_header("headers-http-request", "http", "Request header ", "http.request.", "http.", "http.request-", &httpReqHeaders, 0);
    arkime_config_load_header("headers-http-response", "http", "Response header ", "http.response.", "http.", "http.response-", &httpResHeaders, 0);

    // A method is followed by a space or ends the line, so IRC's PRIVMSG doesn't match PRI
    static const char *methodEnds[] = {" ", "\r", "\n"};
    int i;
    for (i = 0; method_strings[i]; i++) {
        for (int e = 0; e < 3; e++) {
            const char *method = g_strconcat(method_strings[i], methodEnds[e], NULL);
            arkime_parsers_classifier_register_tcp("http", NULL, 0, (uint8_t *)method, strlen(method), http_classify);
            arkime_parsers_classifier_register_sctp("http", NULL, 0, (uint8_t *)method, strlen(method), http_classify);
        }
    }

    arkime_parsers_classifier_register_tcp("http", NULL, 0, (uint8_t *)"HTTP", 4, http_classify);
    arkime_parsers_classifier_register_sctp("http", NULL, 0, (uint8_t *)"HTTP", 4, http_classify);

    memset(&parserSettings, 0, sizeof(parserSettings));
    parserSettings.on_message_begin = arkime_hp_cb_on_message_begin;
    parserSettings.on_url = arkime_hp_cb_on_url;
    parserSettings.on_status = arkime_hp_cb_on_status;
    parserSettings.on_body = arkime_hp_cb_on_body;
    parserSettings.on_headers_complete = arkime_hp_cb_on_headers_complete;
    parserSettings.on_message_complete = arkime_hp_cb_on_message_complete;
    parserSettings.on_header_field = arkime_hp_cb_on_header_field;
    parserSettings.on_header_value = arkime_hp_cb_on_header_value;

    parseHTTPHeaderValueMaxLen = arkime_config_int(NULL, "parseHTTPHeaderValueMaxLen", 1024, 1, 2048);
    httpDecompressBodies = arkime_config_boolean(NULL, "httpDecompressBodies", FALSE);
    httpMaxDecompressedSize = arkime_config_int(NULL, "httpMaxDecompressedSize", 64 * 1024 * 1024, 1, 0x7fffffff);
}
