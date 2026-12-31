/* Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * https://http2.github.io/http2-spec/
 */
#include "arkime.h"
#include <sys/socket.h>
#include <arpa/inet.h>
#include "nghttp2/nghttp2.h"

#define OPENSSL_SUPPRESS_DEPRECATED
#include <openssl/md5.h>
#include "http_info.h"

//#define HTTPDEBUG 1

#define MAX_URL_LENGTH 4096
#define MAX_HTTP2_SIZE 20000
#define MAX_STREAMS 16
// Limits on the decompressed headers recorded from one packet
#define MAX_PACKET_HEADERS      1024
#define MAX_PACKET_HEADER_BYTES 0x40000

typedef struct {
    uint32_t                 id;
    uint8_t                  ended;
    uint8_t                  md5Started;    // bit per which, streams are memset when reused
    const char              *magicString[2];
    MD5_CTX                  md5Ctx[2];
    GChecksum               *sha256[2];
    char                    *blockPath;     // the header block being read, it fires its events once complete
    void                    *multipart[2];  // the part header scan of a multipart body
    void                    *decode[2];     // a compressed body being decompressed
    char                    *filename[2];   // the first file name of each side, for the done events
    uint8_t                  authorityLen;  // lowercased :authority, used to build http.uri
    char                     authority[255];
    // For the http events
    uint32_t                 num;
    uint32_t                 bodyLen[2];
    uint16_t                 status;
    uint8_t                  reqWhich;      // which + 1 the request came from, 0 not known
    uint8_t                  methodLen;
    char                     method[24];
    uint16_t                 blockPathLen;
    uint16_t                 blockStatus;
    uint8_t                  blockSide;     // 1 request, 2 response, 0 not known
    uint8_t                  endAfterHeaders;
} HTTP2Stream_t;

typedef enum {
    HTTP2_STATE_NORMAL,
    HTTP2_STATE_IN_DATA
} HTTP2InfoState_t;

typedef struct {
    nghttp2_hd_inflater     *hd_inflater[2];
    uint8_t                  data[2][MAX_HTTP2_SIZE];
    int                      used[2];
    uint8_t                  lastType[2];
    uint8_t                  dataPadding[2];
    uint8_t                  isEnd[2];
    int                      dataNeeded[2];
    uint32_t                 dataStreamId[2];
    int                      which;
    uint32_t                 reqNum;
    uint64_t                 decodeTotals[2]; // compressed body bytes in and out for all of the session

    // Headers seen in the current packet, HPACK lets a few bytes stand for a large header
    uint32_t                 headerCount;
    uint32_t                 headerBytes;
    // The last :path parsed for each side, parsing the same one again adds nothing
    char                    *lastPath[2];
    uint32_t                 lastPathLen[2];
    uint16_t                 lastPathSegments[2];

    int                      numStreams;
    HTTP2Stream_t            streams[MAX_STREAMS];
} HTTP2Info_t;

#ifdef HTTPDEBUG
LOCAL const char *http2_frameNames[] = {"DATA", "HEADERS", "PRIORITY", "RST_STREAM", "SETTINGS", "PUSH_PROMISE", "PING", "GOAWAY", "WINDOW_UPDATE", "CONTINUATION", "ALTSVC", "ORIGIN"};
#endif


extern ArkimeConfig_t        config;

LOCAL  int statuscodeField;
LOCAL  int methodField;
LOCAL  int hostField;
LOCAL  int magicField;
LOCAL  int urlsField;


void http_common_parse_cookie(ArkimeSession_t *session, char *cookie, int len);
void http_common_add_header(ArkimeSession_t *session, int pos, int isReq, const char *name, int namelen, const char *value, int valuelen);
void http_common_parse_url(ArkimeSession_t *session, char *url, int len);
void http_common_event_request(ArkimeSession_t *session, const char *method, int methodLen, const char *url, int urlLen,
                               const char *host, int hostLen, const char *version, int num);
void http_common_event_response(ArkimeSession_t *session, int status, const char *msg, int msgLen, const char *version, int num);
void http_common_event_header(ArkimeSession_t *session, int isRes, const char *name, int nameLen, const char *value, int valueLen);
uint32_t http_common_req_num(const void *uw);
int http_common_req_side(const void *uw);
void http_common_event_done(ArkimeSession_t *session, int isRes, int status, int64_t bodyLen, int num, const HTTPBody_t *body);
void *http_common_multipart_start(int isRes, const char *contentType, int len, int events, char **filename);
void http_common_multipart_feed(ArkimeSession_t *session, void *mp, int isRes, const char *data, int len);
void http_common_multipart_free(void *mp);
void http_common_disposition(ArkimeSession_t *session, const char *value, int len, char **filename);
void *http_common_decode_start(ArkimeSession_t *session, int isRes, const char *encoding, int len, uint64_t *totals);
gboolean http_common_decode_big(const void *uw);
void http_common_body_data(ArkimeSession_t *session, void *uw, int isRes, int reqNum, uint32_t offset, const char *data, int len);
void http_common_decode_done(ArkimeSession_t *session, void *uw, HTTPBody_t *body);
void http_common_body_done(ArkimeSession_t *session, MD5_CTX *md5Ctx, GChecksum *sha256, const char *magic, HTTPBody_t *body);
void http_common_decode_free(void *uw);

/******************************************************************************/
// Each zstd body can hold on to a lot of memory until it ends, so only a few at once
#define MAX_BIG_DECODES 4
LOCAL gboolean http2_decode_ok(const HTTP2Info_t *http2)
{
    int big = 0;
    for (int i = 0; i < http2->numStreams; i++)
        big += http_common_decode_big(http2->streams[i].decode[0]) + http_common_decode_big(http2->streams[i].decode[1]);
    return big < MAX_BIG_DECODES;
}
/******************************************************************************/
LOCAL int http2_spos_get(HTTP2Info_t *http2, uint32_t streamId, int create)
{
    streamId &= 0x7fffffff;
    streamId++;

    for (int i = 0; i < http2->numStreams; i++) {
        if (streamId == http2->streams[i].id)
            return i;
    }

    // Not found, if we aren't creating then return error
    if (!create)
        return -1;

    // See if any slots are free and use that
    for (int i = 0; i < http2->numStreams; i++) {
        if (http2->streams[i].id == 0) {
            http2->streams[i].id = streamId;
            return i;
        }
    }

    // See if we can add to the end
    if (http2->numStreams == MAX_STREAMS)
        return -1;
    http2->streams[http2->numStreams].id = streamId;
    http2->numStreams++;
    return http2->numStreams - 1;
}
/******************************************************************************/
LOCAL void http2_spos_free(HTTP2Info_t *http2, uint32_t streamId)
{
    streamId &= 0x7fffffff;
    streamId++;

    for (int i = 0; i < http2->numStreams; i++) {
        if (streamId == http2->streams[i].id) {
            g_free(http2->streams[i].blockPath);
            http_common_multipart_free(http2->streams[i].multipart[0]);
            http_common_multipart_free(http2->streams[i].multipart[1]);
            http_common_decode_free(http2->streams[i].decode[0]);
            http_common_decode_free(http2->streams[i].decode[1]);
            g_free(http2->streams[i].filename[0]);
            g_free(http2->streams[i].filename[1]);
            if (http2->streams[i].sha256[0])
                g_checksum_free(http2->streams[i].sha256[0]);
            if (http2->streams[i].sha256[1])
                g_checksum_free(http2->streams[i].sha256[1]);
            memset(&http2->streams[i], 0, sizeof(http2->streams[i]));
            return;
        }
    }
}
/******************************************************************************/
// Request events only from the client side and response events only from the server side
// to a request the client sent, so neither side can make the other's events
LOCAL inline gboolean http2_event_side_ok(const HTTP2Stream_t *stream, int which, int isRes)
{
    return isRes ? which == 1 && stream && stream->num && stream->reqWhich == 1 : which == 0;
}
/******************************************************************************/
LOCAL void http2_stream_end(ArkimeSession_t *session, HTTP2Info_t *http2, uint32_t streamId, int which)
{
    int spos = http2_spos_get(http2, streamId, FALSE);
    if (spos == -1)
        return;

    HTTP2Stream_t *stream = &http2->streams[spos];
    HTTPBody_t     body = {.filename = stream->filename[which]};

    // Here and not at the last DATA frame, since trailers can end the stream
    if (stream->md5Started & (1 << which)) {
        http_common_body_done(session, &stream->md5Ctx[which], config.supportSha256 ? stream->sha256[which] : NULL, stream->magicString[which], &body);
        stream->md5Started &= ~(1 << which);   // re-init on the next body
        if (config.supportSha256)
            g_checksum_reset(stream->sha256[which]);
        if (stream->decode[which]) {
            http_common_decode_done(session, stream->decode[which], &body);
            stream->decode[which] = NULL;
        }
    }

    if (stream->reqWhich && !(stream->ended & (1 << which))) {
        const int isRes = which + 1 != stream->reqWhich;
        if (http2_event_side_ok(stream, which, isRes))
            http_common_event_done(session, isRes, stream->status, stream->bodyLen[which], stream->num, &body);
    }

    http2->streams[spos].ended |= (1 << which);
    if (http2->streams[spos].ended == 0x3)
        http2_spos_free(http2, streamId);
}
/******************************************************************************/
// http.uri is authority + path, matching what http/1 builds from Host + url
LOCAL void http2_add_uri(ArkimeSession_t *session, const HTTP2Stream_t *stream, const char *path, int pathLen, gboolean truncated)
{
    char                 uri[MAX_URL_LENGTH];
    int                  uriLen = stream->authorityLen;

    memcpy(uri, stream->authority, uriLen);

    const int copyLen = MIN(pathLen, (int)sizeof(uri) - uriLen);
    if (copyLen != pathLen)
        truncated = TRUE;
    memcpy(uri + uriLen, path, copyLen);
    uriLen += copyLen;

    arkime_field_string_add(urlsField, session, uri, uriLen, TRUE);

    if (truncated)
        arkime_session_add_tag(session, "http:url-truncated");
}
/******************************************************************************/
// A complete header block fires the http events, like http/1 once its headers are read
LOCAL void http2_block_events(ArkimeSession_t *session, HTTP2Info_t *http2, HTTP2Stream_t *stream, int which)
{
    if (stream->blockSide == 2 && stream->blockStatus) {
        if (!stream->reqWhich)
            stream->reqWhich = (which ^ 1) + 1;
        if (stream->blockStatus >= 200)
            stream->status = stream->blockStatus;
        if (http2_event_side_ok(stream, which, 1))
            http_common_event_response(session, stream->blockStatus, NULL, 0, "2", stream->num);
    } else if (stream->blockSide == 1) {
        if (!stream->num) {
            stream->num = ++http2->reqNum;
            stream->reqWhich = which + 1;
        }
        // Its headers already fired, so always fire. CONNECT has no :path, its target is the authority like http/1
        const char *target = stream->blockPath ? stream->blockPath : stream->authority;
        const int   targetLen = stream->blockPath ? stream->blockPathLen : stream->authorityLen;
        if (http2_event_side_ok(stream, which, 0))
            http_common_event_request(session, stream->method, stream->methodLen, target, targetLen,
                                      stream->authorityLen ? stream->authority : NULL, stream->authorityLen, "2", stream->num);
    }
}
/******************************************************************************/
LOCAL void http2_parse_path(ArkimeSession_t *session, HTTP2Info_t *http2, int which, char *path, uint32_t len)
{
    // A mid save clears the fields, so segments has to match too
    if (http2->lastPath[which] && http2->lastPathLen[which] == len &&
        http2->lastPathSegments[which] == session->segments &&
        memcmp(http2->lastPath[which], path, len) == 0) {
        return;
    }

    g_free(http2->lastPath[which]);
    http2->lastPath[which] = g_memdup(path, len);
    http2->lastPathLen[which] = len;
    http2->lastPathSegments[which] = session->segments;
    http_common_parse_url(session, path, len);
}
/******************************************************************************/
LOCAL void http2_parse_header_block(ArkimeSession_t *session, HTTP2Info_t *http2, int which, uint8_t flags, uint32_t streamId, uint8_t *in, int inlen, gboolean events)
{
    int spos = http2_spos_get(http2, streamId, TRUE);
    if (spos == -1)
        arkime_session_add_tag(session, "http2:too-many-streams");
    HTTP2Stream_t *stream = spos == -1 ? NULL : &http2->streams[spos];

    // With too many streams a request that is all in this block still has its events, just not a response
    HTTP2Stream_t  untracked;
    if (!stream)
        memset(&untracked, 0, sizeof(untracked));
    HTTP2Stream_t *block = stream ? stream : &untracked;

    // The pseudo headers come first and say which side this is, trailers have none
    int isRes = -1;
    if (stream && stream->blockSide)
        isRes = stream->blockSide - 1;
    else if (stream && stream->reqWhich)
        isRes = which + 1 != stream->reqWhich;

    if (!http2->hd_inflater[which])
        nghttp2_hd_inflate_new(&http2->hd_inflater[which]);

    int final = flags & NGHTTP2_FLAG_END_HEADERS;

    // :authority and :path can arrive in either order, buffer the path and
    // combine once the fragment is done
    char     path[MAX_URL_LENGTH];
    int      pathLen = 0;
    gboolean truncated = FALSE;
    gboolean overBudget = FALSE;

#ifdef HTTPDEBUG
    LOG("%u,%d: which:%d inlen:%d final:%d %.*s", streamId, spos, which, inlen, final, inlen, in);
    //arkime_print_hex_string(in, inlen);
#endif

    // https://nghttp2.org/documentation/nghttp2_hd_inflate_hd2.html
    for (;;) {
        nghttp2_nv nv;
        int inflate_flags = 0;

        ssize_t rv = nghttp2_hd_inflate_hd2(http2->hd_inflater[which], &nv, &inflate_flags,
                                            in, inlen, final);

        if (rv < 0) {
            LOG_RATE(5, "inflate failed with error code %zd", rv);
            if (!stream)
                g_free(untracked.blockPath);
            return;
        }

        in += rv;
        inlen -= rv;

        if ((inflate_flags & NGHTTP2_HD_INFLATE_EMIT) && !overBudget) {
            http2->headerCount++;
            http2->headerBytes += nv.namelen + nv.valuelen;
            if (http2->headerCount > MAX_PACKET_HEADERS || http2->headerBytes > MAX_PACKET_HEADER_BYTES) {
                // Stop recording, but keep inflating
                arkime_session_add_tag(session, "http2:hpack-budget-exceeded");
                overBudget = TRUE;
            } else if (nv.name[0] == ':') {
                if (nv.namelen == 7 && memcmp(nv.name, ":method", 7) == 0) {
                    arkime_field_string_add(methodField, session, (char *)nv.value, nv.valuelen, TRUE);
                    isRes = 0;
                    block->blockSide = 1;
                    block->methodLen = MIN(nv.valuelen, sizeof(block->method));
                    memcpy(block->method, nv.value, block->methodLen);
                } else if (nv.namelen == 10 && memcmp(nv.name, ":authority", 10) == 0) {
                    isRes = 0;
                    block->blockSide = 1;
                    // Like Suricata, :authority is the host header for the http events
                    if (events && (stream || final) && http2_event_side_ok(block, which, 0))
                        http_common_event_header(session, 0, "host", 4, (const char *)nv.value, nv.valuelen);

                    const uint8_t *colon = memchr(nv.value, ':', nv.valuelen);
                    if (colon) {
                        arkime_field_string_add(hostField, session, (char *)nv.value, colon - nv.value, TRUE);
                    } else {
                        arkime_field_string_add(hostField, session, (char *)nv.value, nv.valuelen, TRUE);
                    }

                    // http.uri keeps any port, like http/1 does
                    block->authorityLen = MIN(nv.valuelen, sizeof(block->authority));
                    for (int i = 0; i < block->authorityLen; i++)
                        block->authority[i] = g_ascii_tolower(nv.value[i]);
                } else if (nv.namelen == 5 && memcmp(nv.name, ":path", 5) == 0) {
                    http2_parse_path(session, http2, which, (char *)nv.value, nv.valuelen);
                    isRes = 0;
                    if (events && !block->blockPath) {
                        block->blockSide = 1;
                        block->blockPathLen = MIN(nv.valuelen, MAX_URL_LENGTH);
                        block->blockPath = g_strndup((const char *)nv.value, block->blockPathLen);
                    }

                    pathLen = MIN(nv.valuelen, sizeof(path));
                    if ((size_t)pathLen != nv.valuelen)
                        truncated = TRUE;
                    memcpy(path, nv.value, pathLen);
                } else if (nv.namelen == 7 && memcmp(nv.name, ":status", 7) == 0) {
                    const int status = arkime_atoin((const char *)nv.value, nv.valuelen);
                    arkime_field_int_add(statuscodeField, session, status);
                    // Only from the server, the side that didn't send the preface
                    if (ARKIME_SESSION_CAN_REPLY(session, which, http2->which == -1 ? 0 : 1 << http2->which))
                        arkime_session_confirm_protocol(session, "http2");
                    isRes = 1;
                    if (stream) {
                        stream->blockSide = 2;
                        stream->blockStatus = status;
                    }
                }
            } else {
                http_common_add_header(session, 0, which == http2->which, (const char *)nv.name, nv.namelen, (const char *)nv.value, nv.valuelen);
                const int side = isRes == -1 ? which != http2->which : isRes;
                const gboolean sideEvents = events && (stream || (final && untracked.blockSide == 1)) && http2_event_side_ok(block, which, side);
                if (sideEvents)
                    http_common_event_header(session, side, (const char *)nv.name, nv.namelen, (const char *)nv.value, nv.valuelen);

                if (stream && !stream->multipart[which] && nv.namelen == 12 && memcmp(nv.name, "content-type", 12) == 0)
                    stream->multipart[which] = http_common_multipart_start(side, (const char *)nv.value, nv.valuelen, sideEvents, &stream->filename[which]);
                else if (stream && !stream->decode[which] && nv.namelen == 16 && memcmp(nv.name, "content-encoding", 16) == 0 &&
                         (http2_decode_ok(http2) || !arkime_memcasestr((const char *)nv.value, nv.valuelen, "zstd", 4)))
                    stream->decode[which] = http_common_decode_start(session, side, (const char *)nv.value, nv.valuelen, http2->decodeTotals);
                else if (nv.namelen == 19 && memcmp(nv.name, "content-disposition", 19) == 0)
                    http_common_disposition(session, (const char *)nv.value, nv.valuelen, stream ? &stream->filename[which] : NULL);

                if (nv.namelen == 6 && memcmp(nv.name, "cookie", 6) == 0) {
                    http_common_parse_cookie(session, (char *)nv.value, nv.valuelen);
                }

                // A request with no :authority uses its host header, RFC 9113 8.3.1
                if (side == 0 && block->authorityLen == 0 && nv.namelen == 4 && memcmp(nv.name, "host", 4) == 0) {
                    block->authorityLen = MIN(nv.valuelen, sizeof(block->authority));
                    for (int i = 0; i < block->authorityLen; i++)
                        block->authority[i] = g_ascii_tolower(nv.value[i]);
                }
            }
#ifdef HTTPDEBUG
            fwrite(nv.name, nv.namelen, 1, stderr);
            fprintf(stderr, ": ");
            fwrite(nv.value, nv.valuelen, 1, stderr);
            fprintf(stderr, "\n");
#endif
        }
        if (inflate_flags & NGHTTP2_HD_INFLATE_FINAL) {
            nghttp2_hd_inflate_end_headers(http2->hd_inflater[which]);
            break;
        }
        if ((inflate_flags & NGHTTP2_HD_INFLATE_EMIT) == 0 &&
            inlen == 0) {
            break;
        }
    }

    if (stream && final) {
        if (events)
            http2_block_events(session, http2, stream, which);
        g_free(stream->blockPath);
        stream->blockPath = NULL;
        stream->blockSide = 0;
        stream->blockStatus = 0;
    } else if (!stream) {
        if (events && final && untracked.blockSide == 1)
            http2_block_events(session, http2, &untracked, which);
        g_free(untracked.blockPath);
    }

    if (pathLen)
        http2_add_uri(session, block, path, pathLen, truncated);

    // END_STREAM on a HEADERS frame takes effect once its CONTINUATION frames are read
    if (stream && final && (stream->endAfterHeaders & (1 << which))) {
        stream->endAfterHeaders &= ~(1 << which);
        http2_stream_end(session, http2, streamId, which);
    }
}
/******************************************************************************/
/*
 * https://http2.github.io/http2-spec/#HEADERS
 * +---------------+
 * |Pad Length? (8)|
 * +-+-------------+-----------------------------------------------+
 * |E|                 Stream Dependency? (31)                     |
 * +-+-------------+-----------------------------------------------+
 * |  Weight? (8)  |
 * +-+-------------+-----------------------------------------------+
 * |                   Header Block Fragment (*)                 ...
 * +---------------------------------------------------------------+
 * |                           Padding (*)                       ...
 * +---------------------------------------------------------------+
 */
LOCAL void http2_parse_frame_headers(ArkimeSession_t *session, HTTP2Info_t *http2, int which, uint8_t flags, uint32_t streamId, uint8_t *in, int inlen)
{
    if (flags & NGHTTP2_FLAG_PADDED) {
        if (inlen < 1)
            return;
        uint8_t padding = in[0];
        if (padding >= inlen)
            return;
        in++;
        inlen -= (1 + padding);
    }

    if (flags & NGHTTP2_FLAG_PRIORITY) {
        if (inlen < 5)
            return;
        in += 5;
        inlen -= 5;
    }

    http2_parse_header_block(session, http2, which, flags, streamId, in, inlen, TRUE);
}
/******************************************************************************/
/* https://http2.github.io/http2-spec/#PUSH_PROMISE
 * +---------------+
 * |Pad Length? (8)|
 * +-+-------------+-----------------------------------------------+
 * |R|                  Promised Stream ID (31)                    |
 * +-+-----------------------------+-------------------------------+
 * |                   Header Block Fragment (*)                 ...
 * +---------------------------------------------------------------+
 * |                           Padding (*)                       ...
 * +---------------------------------------------------------------+
 */
LOCAL void http2_parse_frame_push_promise(ArkimeSession_t *session, HTTP2Info_t *http2, int which, uint8_t flags, uint32_t streamId, uint8_t *in, int inlen)
{
    if (flags & NGHTTP2_FLAG_PADDED) {
        if (inlen < 1)
            return;
        uint8_t padding = in[0];
        if (padding >= inlen)
            return;
        in++;
        inlen -= (1 + padding);
    }

    // Promised Stream ID
    if (inlen < 4)
        return;
    in += 4;
    inlen -= 4;

    // A pushed request, not one the client sent
    http2_parse_header_block(session, http2, which, flags, streamId, in, inlen, FALSE);
}
/******************************************************************************/
/* https://http2.github.io/http2-spec/#DATA
 * +---------------+
 * |Pad Length? (8)|
 * +---------------+-----------------------------------------------+
 * |                            Data (*)                         ...
 * +---------------------------------------------------------------+
 * |                           Padding (*)                       ...
 * +---------------------------------------------------------------+
 */
LOCAL void http2_parse_frame_data(ArkimeSession_t *session, HTTP2Info_t *http2, int which, uint8_t flags, uint32_t streamId, const uint8_t *in, int inlen, int initial)
{
    // If first packet check for padding/end and save it for when dataNeeded is 0
    if (initial) {
        if (flags & NGHTTP2_FLAG_PADDED) {
            if (inlen < 1)
                return;
            http2->dataPadding[which] = in[0];
            in++;
            inlen--;
        } else {
            http2->dataPadding[which] = 0;
        }
        http2->isEnd[which] = (flags & NGHTTP2_FLAG_END_STREAM) != 0;
    }

    // Leave out the padding at the end of the frame, it can start in an earlier packet than it ends
    if (http2->dataPadding[which] > http2->dataNeeded[which])
        inlen = MAX(0, inlen - (http2->dataPadding[which] - http2->dataNeeded[which]));

    int spos = http2_spos_get(http2, streamId, FALSE);
    if (spos == -1) {
        arkime_session_add_tag(session, "http2:data-frame-after-close");
        return;
    }

    // Only get magic string on the first data of the body, not of each frame
    if (http2->streams[spos].bodyLen[which] == 0 && inlen > 0) {
        http2->streams[spos].magicString[which] = arkime_parsers_magic(session, magicField, (char *)in, inlen);
    }

    // Start the hashes on the first data for this stream/direction
    if (!(http2->streams[spos].md5Started & (1 << which))) {
        MD5_Init(&http2->streams[spos].md5Ctx[which]);
        http2->streams[spos].md5Started |= (1 << which);
        if (config.supportSha256 && !http2->streams[spos].sha256[which]) {
            http2->streams[spos].sha256[which] = g_checksum_new(G_CHECKSUM_SHA256);
        }
    }

    HTTP2Stream_t *stream = &http2->streams[spos];
    const int      isRes = which + 1 != stream->reqWhich;
    const gboolean events = http2_event_side_ok(stream, which, isRes) && !(stream->ended & (1 << which));
    http_common_body_data(session, stream->decode[which], isRes, events ? stream->num : 0, stream->bodyLen[which], (const char *)in, inlen);

    http2->streams[spos].bodyLen[which] += inlen;
    if (http2->streams[spos].multipart[which])
        http_common_multipart_feed(session, http2->streams[spos].multipart[which], isRes, (const char *)in, inlen);
    MD5_Update(&http2->streams[spos].md5Ctx[which], in, inlen);
    if (config.supportSha256) {
        g_checksum_update(http2->streams[spos].sha256[which], (guchar *)in, inlen);
    }
}
/******************************************************************************/
// Parse the frame at pos, which moves past it.  more is when the packet has data that didn't fit yet.
// Returns 1 when the frame needs more data.
LOCAL int http2_parse_frame(ArkimeSession_t *session, HTTP2Info_t *http2, int which, int *pos, gboolean more)
{
    BSB bsb;
    BSB_INIT(bsb, http2->data[which] + *pos, http2->used[which] - *pos);

    uint32_t            len = 0;
    nghttp2_frame_type  type = 0;
    uint8_t             flags = 0;
    uint32_t            streamId = 0;

    BSB_IMPORT_u24(bsb, len);
    BSB_IMPORT_u08(bsb, type);
    BSB_IMPORT_u08(bsb, flags);
    BSB_IMPORT_u32(bsb, streamId);

    if (BSB_IS_ERROR(bsb))
        goto cleanup;

    // type will only be DATA if this is the first part of a data frame, anything else will be shortcutted in http_parse
    if (type == NGHTTP2_DATA) {
        if (len > (1 << 20)) {
            arkime_session_add_tag(session, "http2:data-frame-too-large");
            return 1;
        }
        // Start a body with as much of it as fits, not what was left at the end of the buffer
        if (more && *pos > 0 && len > BSB_REMAINING(bsb))
            return 1;
        // How much padding there is comes first
        if ((flags & NGHTTP2_FLAG_PADDED) && len > 0 && BSB_REMAINING(bsb) == 0)
            return 1;
        int dataLen = MIN((int)len, BSB_REMAINING(bsb));
        http2->dataStreamId[which] = streamId;
        if (len > BSB_REMAINING(bsb)) {
            *pos = http2->used[which];
            http2->dataNeeded[which] = len - BSB_REMAINING(bsb);
        } else {
            http2->dataNeeded[which] = 0;
        }
        http2_parse_frame_data(session, http2, which, flags, streamId, BSB_WORK_PTR(bsb), dataLen, TRUE);

        // The rest of the frame isn't kept
        if (http2->dataNeeded[which] != 0)
            return 0;
    }

    if (len > BSB_REMAINING(bsb) && type != NGHTTP2_DATA) {
        return 1;
    }

    // Other frames don't have this flag, whatever they set is ignored
    const gboolean isEnd = (flags & NGHTTP2_FLAG_END_STREAM) && (type == NGHTTP2_DATA || type == NGHTTP2_HEADERS);

    if (type == NGHTTP2_CONTINUATION) {
        type = http2->lastType[which];
    }

#ifdef HTTPDEBUG
    LOG("which: %d len: %u, type: %u (%s), flags: 0x%x, streamId: %u", which, len, type, http2_frameNames[type], flags, streamId);
#endif
    switch (type) {
    case NGHTTP2_HEADERS:
        http2_parse_frame_headers(session, http2, which, flags, streamId, BSB_WORK_PTR(bsb), len);
        break;
    case NGHTTP2_PUSH_PROMISE:
        http2_parse_frame_push_promise(session, http2, which, flags, streamId, BSB_WORK_PTR(bsb), len);
        break;
    case NGHTTP2_RST_STREAM:
        http2_spos_free(http2, streamId);
        break;
    case NGHTTP2_SETTINGS:
        // The side that didn't send the preface is the server
        if (streamId == 0 && http2->which != -1 && which != http2->which)
            arkime_session_confirm_protocol(session, "http2");
        break;
    default:
        break;
    }
    http2->lastType[which] = type;

    if (isEnd) {
        const int spos = type == NGHTTP2_HEADERS && !(flags & NGHTTP2_FLAG_END_HEADERS) ? http2_spos_get(http2, streamId, FALSE) : -1;
        if (spos != -1)
            http2->streams[spos].endAfterHeaders |= (1 << which);
        else
            http2_stream_end(session, http2, streamId, which);
    }

cleanup:
    *pos += 9 + len;
    return 0;
}
/******************************************************************************/
LOCAL int http2_parse(ArkimeSession_t *session, void *uw, const uint8_t *data, int len, int which)
{
    HTTP2Info_t            *http2          = uw;

    http2->headerCount = 0;
    http2->headerBytes = 0;

#ifdef HTTPDEBUG
    LOG("HTTPDEBUG which: %d used: %d len: %d", which, http2->used[which], len);
#endif

    // A packet can be larger than the buffer, network cards merge them
    while (len > 0) {
        if (http2->dataNeeded[which] > 0) {
            int used = MIN(http2->dataNeeded[which], len);
            http2->dataNeeded[which] -= used;
            http2_parse_frame_data(session, http2, which, 0, http2->dataStreamId[which], data, used, FALSE);
            if (http2->dataNeeded[which] == 0 && http2->isEnd[which])
                http2_stream_end(session, http2, http2->dataStreamId[which], which);
            data += used;
            len -= used;
            continue;
        }

        const int add = MIN(len, MAX_HTTP2_SIZE - http2->used[which]);
        if (add == 0) {
#ifdef HTTPDEBUG
            arkime_print_hex_string(http2->data[which], http2->used[which]);
            LOG("FRAME TOO LARGE");
#endif
            return ARKIME_PARSER_UNREGISTER;
        }
        memcpy(http2->data[which] + http2->used[which], data, add);
        http2->used[which] += add;
        data += add;
        len -= add;

        int pos = 0;
        if (http2->used[which] > 24 && http2->data[which][0] == 'P' && memcmp(http2->data[which], "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n", 24) == 0) {
            http2->which = which; // only the client sends the preface
            pos = 24;
        }

        while (http2->used[which] - pos >= 9) {
            if (http2_parse_frame(session, http2, which, &pos, len > 0))
                break;
        }

        http2->used[which] -= pos;
        memmove(http2->data[which], http2->data[which] + pos, http2->used[which]);
    }

    return 0;
}
/******************************************************************************/
LOCAL void http2_save(ArkimeSession_t UNUSED(*session), void *UNUSED(uw), int final)
{
    if (!final)
        return;

//    HTTP2Info_t            *http2          = uw;

#ifdef HTTPDEBUG
    LOG("Save callback %d", final);
#endif
}
/******************************************************************************/
LOCAL void http2_free(ArkimeSession_t UNUSED(*session), void *uw)
{
    HTTP2Info_t            *http2          = uw;

    if (http2->hd_inflater[0]) {
        nghttp2_hd_inflate_del(http2->hd_inflater[0]);
    }
    if (http2->hd_inflater[1]) {
        nghttp2_hd_inflate_del(http2->hd_inflater[1]);
    }
    g_free(http2->lastPath[0]);
    g_free(http2->lastPath[1]);
    for (int i = 0; i < http2->numStreams; i++) {
        g_free(http2->streams[i].blockPath);
        http_common_multipart_free(http2->streams[i].multipart[0]);
        http_common_multipart_free(http2->streams[i].multipart[1]);
        http_common_decode_free(http2->streams[i].decode[0]);
        http_common_decode_free(http2->streams[i].decode[1]);
        g_free(http2->streams[i].filename[0]);
        g_free(http2->streams[i].filename[1]);
        if (http2->streams[i].sha256[0])
            g_checksum_free(http2->streams[i].sha256[0]);
        if (http2->streams[i].sha256[1])
            g_checksum_free(http2->streams[i].sha256[1]);
    }
    ARKIME_TYPE_FREE(HTTP2Info_t, http2);
}
/******************************************************************************/
LOCAL void http2_classify(ArkimeSession_t *session, const uint8_t *UNUSED(data), int UNUSED(len), int which, void *UNUSED(uw))
{
    if (arkime_session_has_protocol(session, "http2"))
        return;
    arkime_session_add_protocol(session, "http2");

    HTTP2Info_t            *http2          = ARKIME_TYPE_ALLOC0(HTTP2Info_t);
    http2->which = which;

    arkime_parsers_register2(session, http2_parse, http2, http2_free, http2_save);
}
/******************************************************************************/
// Called by the http parser after a 101 h2c upgrade, uw is the http parser's state which this
// takes over from. The data is from either side, the server's first frames or the client's
// preface, so the request's side comes from the http parser, not which
LOCAL int http2_upgrade_sub(ArkimeSession_t *session, void *uw, const uint8_t *data, int remaining, int which)
{
    HTTP2Info_t            *http2          = ARKIME_TYPE_ALLOC0(HTTP2Info_t);
    http2->which = -1;

    // Read before the replace frees the http parser's state
    const uint32_t reqNum = MAX(http_common_req_num(uw), 1);
    const int reqSide = http_common_req_side(uw);

    if (!arkime_parsers_replace(session, uw, http2_parse, http2, http2_free, http2_save))
        return 0;

    // Stream 1 answers the http/1 request that asked for the upgrade, which sent its events
    // with its number among the session's requests, later streams count on from it
    const int spos = http2_spos_get(http2, 1, TRUE);
    http2->streams[spos].num = http2->reqNum = reqNum;
    http2->streams[spos].reqWhich = reqSide + 1;
    http2->streams[spos].ended = 1 << reqSide;

    arkime_session_add_protocol(session, "http2");

    if (remaining > 0 && http2_parse(session, http2, data, remaining, which) == ARKIME_PARSER_UNREGISTER)
        arkime_parsers_unregister(session, http2);
    return 0;
}
/******************************************************************************/
void arkime_parser_init()
{
    arkime_parsers_classifier_register_tcp("http2", NULL, 0, (uint8_t *)"PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n", 24, http2_classify);
    arkime_parsers_register_sub("http", "http2", http2_upgrade_sub, NULL);

    methodField = arkime_field_define("http", "termfield",
                                      "http.method", "HTTP Request Method", "http.method",
                                      "HTTP Request Method",
                                      ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);
    statuscodeField = arkime_field_define("http", "integer",
                                          "http.statuscode", "HTTP Status Code", "http.statuscode",
                                          "Response HTTP numeric status code",
                                          ARKIME_FIELD_TYPE_INT_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                          (char *)NULL);
    hostField = arkime_field_define("http", "lotermfield",
                                    "host.http", "HTTP Host", "http.host",
                                    "HTTP host header field",
                                    ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                    "aliases", "[\"http.host\"]",
                                    "category", "host",
                                    (char *)NULL);
    magicField = arkime_field_define("http", "termfield",
                                     "http.bodymagic", "HTTP Body Magic", "http.bodyMagic",
                                     "The content type of body determined by libfile/magic",
                                     ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                     (char *)NULL);
    urlsField = arkime_field_define("http", "termfield",
                                    "http.uri", "HTTP URI", "http.uri",
                                    "URIs for request",
                                    ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                    "category", "[\"url\",\"host\"]",
                                    (char *)NULL);
}
