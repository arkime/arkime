/* Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"

extern ArkimeConfig_t        config;
LOCAL  int userField;
LOCAL  int versionField;
LOCAL  int encryptionField;
LOCAL  int instanceField;

/* PRELOGIN packet types: the client sends 0x12, the server answers with a
 * 0x04 tabular response, so only the first server 0x04 is a PRELOGIN */
#define TDS_PKT_PRELOGIN      0x12
#define TDS_PKT_RESPONSE      0x04
#define TDS_FLAG_PRELOGIN_SRV 0x01
#define TDS_FLAG_PRELOGIN_CLI 0x02
#define TDS_FLAG_CLI_WHICH1   0x04
#define TDS_FLAG_TLS          0x08  // the TLS handshake is carried in the packets now
#define TDS_FLAG_LOGIN        0x10  // the TDS 4.2/5.0 login was read
#define TDS_FLAG_SRV_SEEN     0x20  // the TDS 4.2/5.0 server has sent
#define TDS_FLAG_CLI_GUESSED  0x40  // the client side is the one that didn't send the first response

typedef struct {
    ArkimeParserBuf_t *pb;          // TDS packets per direction
    ArkimeParserBuf_t *tls;         // the TLS records unwrapped from them
    uint8_t            ntlmChallenge; // the server sent its NTLM challenge
    uint8_t            ntlmAuth;    // the client sent its NTLM answer, the next response says if it worked
} TDSInfo_t;

/* PRELOGIN option tokens */
#define TDS_PRELOGIN_VERSION    0x00
#define TDS_PRELOGIN_ENCRYPTION 0x01
#define TDS_PRELOGIN_INSTOPT    0x02
#define TDS_PRELOGIN_TERMINATOR 0xff

/* Each option is type(1) + offset(2) + length(2) */
#define TDS_PRELOGIN_OPT_LEN    5

/* Instance names are at most 255 bytes including the terminating NUL */
#define TDS_MAX_INSTANCE        256

/******************************************************************************/
LOCAL const char *tds_encryption_name(uint8_t encryption)
{
    switch (encryption) {
    case 0x00:
        return "off";
    case 0x01:
        return "on";
    case 0x02:
        return "not-supported";
    case 0x03:
        return "required";
    case 0x80:
        return "client-cert-off";
    case 0x81:
        return "client-cert-on";
    case 0x83:
        return "client-cert-required";
    default:
        return NULL;
    }
}
/******************************************************************************/
// Walk the PRELOGIN option list. data/len is the payload after the 8 byte TDS
// packet header, isServer says which side sent it, taken from the packet type
// rather than the direction so a capture with no handshake still works.
// Returns TRUE when everything from here on is inside TLS. Option offsets are
// relative to the start of this payload.
LOCAL gboolean tds_prelogin(ArkimeSession_t *session, int isServer, const uint8_t *data, int len)
{
    gboolean encrypted = FALSE;
    int pos = 0;

    while (pos < len) {
        const uint8_t token = data[pos];

        if (token == TDS_PRELOGIN_TERMINATOR)
            break;

        if (pos + TDS_PRELOGIN_OPT_LEN > len)
            break;

        const uint32_t tokOffset = (data[pos + 1] << 8) | data[pos + 2];
        const uint32_t tokLen    = (data[pos + 3] << 8) | data[pos + 4];

        pos += TDS_PRELOGIN_OPT_LEN;

        // A bad offset or length only invalidates this option
        if (tokOffset > (uint32_t)len || tokLen > (uint32_t)len - tokOffset)
            continue;

        const uint8_t *value = data + tokOffset;

        switch (token) {
        case TDS_PRELOGIN_VERSION:
            // major(1) minor(1) build(2) subbuild(2)
            if (tokLen >= 4) {
                char version[32];
                const int vlen = snprintf(version, sizeof(version), "%u.%u.%u",
                                          value[0], value[1], (value[2] << 8) | value[3]);
                arkime_field_string_add(versionField, session, version, vlen, TRUE);
            }
            break;
        case TDS_PRELOGIN_ENCRYPTION:
            if (tokLen >= 1) {
                const char *name = tds_encryption_name(value[0]);
                if (name)
                    arkime_field_string_add(encryptionField, session, name, -1, TRUE);

                // The server's answer decides what happens on the wire.
                // ENCRYPT_OFF still puts the login inside TLS and only then
                // reverts to cleartext, so it isn't the same as the server
                // having no encryption at all.
                if (isServer) {
                    if (value[0] == 0x02) {
                        // No encryption at all, so the login and everything
                        // after it stay in the clear and are worth reading
                        arkime_session_add_tag(session, "tds:unencrypted");
                    } else {
                        // Every other answer puts the LOGIN7 inside TLS. Only
                        // the handshake is wrapped in TDS packets, the records
                        // after it are bare, so there is nothing left here to
                        // read and walking on would misread a record header as
                        // a TDS header.
                        if (value[0] == 0x00 || value[0] == 0x80)
                            arkime_session_add_tag(session, "tds:login-only-encryption");
                        encrypted = TRUE;
                    }
                }
            }
            break;
        case TDS_PRELOGIN_INSTOPT: {
            // MBCS string, normally NUL terminated, empty for the default instance
            uint32_t slen = 0;
            while (slen < tokLen && value[slen] != 0)
                slen++;

            if (slen > 0 && slen < TDS_MAX_INSTANCE) {
                char instance[TDS_MAX_INSTANCE];
                memcpy(instance, value, slen);
                instance[slen] = 0;
                arkime_field_string_add_lower(instanceField, session, instance, slen);
            }
            break;
        }
        default:
            break;
        }
    }

    return encrypted;
}
/******************************************************************************/
// Does this payload look like a PRELOGIN option list? Used to tell the
// server's PRELOGIN answer from any other tabular response.
LOCAL gboolean tds_is_prelogin(const uint8_t *data, int len)
{
    int pos = 0;
    int options = 0;

    while (pos < len) {
        if (data[pos] == TDS_PRELOGIN_TERMINATOR)
            return options > 0;

        if (pos + TDS_PRELOGIN_OPT_LEN > len)
            return FALSE;

        // MS-TDS defines tokens up to 0x08 today, allow a little room for new
        // ones. Every tabular response token is 0x79 or above, so this still
        // tells a PRELOGIN answer from a result set.
        if (data[pos] > 0x0f)
            return FALSE;

        const uint32_t tokOffset = (data[pos + 1] << 8) | data[pos + 2];
        const uint32_t tokLen    = (data[pos + 3] << 8) | data[pos + 4];

        if (tokOffset > (uint32_t)len || tokLen > (uint32_t)len - tokOffset)
            return FALSE;

        options++;
        pos += TDS_PRELOGIN_OPT_LEN;
    }

    // Ran out of payload without a terminator
    return FALSE;
}
/******************************************************************************/
// Extract a UCS-2LE string from TDS 7 packet, convert to UTF-8 lowercase
LOCAL void tds7_add_string_field(ArkimeSession_t *session, int field, const uint8_t *data, int dataLen, int offset, int charLen)
{
    if (charLen <= 0 || offset < 0)
        return;

    int byteLen = charLen * 2;  // UCS-2LE is 2 bytes per character

    if (offset + byteLen > dataLen)
        return;

    // Convert UCS-2LE to UTF-8
    gsize bread, bwritten;
    GError *error = NULL;
    char *utf8 = g_convert((const char *)data + offset, byteLen, "utf-8", "ucs-2le", &bread, &bwritten, &error);
    if (error) {
        g_error_free(error);
        return;
    }
    if (utf8) {
        arkime_field_string_add_lower(field, session, utf8, bwritten);
        g_free(utf8);
    }
}
/******************************************************************************/
// Is this byte a TDS packet type? Has to be checked before the length in bytes
// 2 and 3 is trusted: a bare TLS record (0x16 handshake, 0x17 application
// data) and a MARS/SMP frame (0x53) both keep something else there, so walking
// one as a TDS header reads a length that means nothing.
LOCAL gboolean tds_valid_type(uint8_t type)
{
    switch (type) {
    case 0x01: // SQL batch
    case 0x02: // pre TDS7 login
    case 0x03: // RPC
    case 0x04: // tabular result
    case 0x06: // attention
    case 0x07: // bulk load
    case 0x08: // federated authentication token
    case 0x0e: // transaction manager request
    case 0x10: // LOGIN7
    case 0x11: // SSPI
    case 0x12: // PRELOGIN
        return TRUE;
    default:
        return FALSE;
    }
}
/******************************************************************************/
// The TLS handshake of an encrypted login is carried in PRELOGIN packets
// (responses from some servers), the records after it are bare. Unwrap the
// handshake records and hand them to the TLS parser.
LOCAL int tds_tls(ArkimeSession_t *session, TDSInfo_t *info, int which)
{
    ArkimeParserBuf_t *tds = info->pb;

    while (tds->len[which] >= 8) {
        const uint8_t *pkt = tds->buf[which];

        // A bare TLS record means the handshake is over
        if (pkt[0] != TDS_PKT_PRELOGIN && pkt[0] != TDS_PKT_RESPONSE)
            return ARKIME_PARSER_UNREGISTER;

        const int pktLen = (pkt[2] << 8) | pkt[3];
        if (pktLen < 8 || pktLen > tds->bufMax)
            return ARKIME_PARSER_UNREGISTER;
        if (pktLen > tds->len[which])
            return 0;

        // A Client or Server Hello says this really is TLS
        if (pktLen >= 14 && pkt[8] == 0x16 && pkt[9] == 0x03 && (pkt[13] == 1 || pkt[13] == 2))
            arkime_session_add_protocol(session, "tls");

        if (pktLen > 8 && arkime_parser_buf_add(info->tls, which, pkt + 8, pktLen - 8) < 0)
            return ARKIME_PARSER_UNREGISTER;
        arkime_parser_buf_del(tds, which, pktLen);

        if (arkime_parsers_tls_handshake(session, info->tls, which) == ARKIME_PARSER_UNREGISTER)
            return ARKIME_PARSER_UNREGISTER;
    }
    return 0;
}
/******************************************************************************/
LOCAL gboolean tds_valid_header(const uint8_t *data, int len);
/******************************************************************************/
// Is this side the server. The client is known when it sent a client's packet, not when it was
// only guessed from the other side's response.
LOCAL gboolean tds_is_server(const ArkimeSession_t *session, const ArkimeParserBuf_t *tds, int which)
{
    const int cw = (tds->flags & TDS_FLAG_CLI_WHICH1) ? 1 : 0;
    if (tds->flags & TDS_FLAG_CLI_GUESSED)
        return which != cw && ARKIME_SESSION_CAN_REPLY(session, which, 0);
    return which != cw;
}
/******************************************************************************/
LOCAL int tds_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int remaining, int which)
{
    TDSInfo_t *info = uw;
    ArkimeParserBuf_t *tds = info->pb;

    if (arkime_parser_buf_add(tds, which, data, remaining) < 0) {
        arkime_session_add_tag(session, "tds:packet-too-long");
        return ARKIME_PARSER_UNREGISTER;
    }

    if (tds->flags & TDS_FLAG_TLS)
        return tds_tls(session, info, which);

    // Lots of info from http://www.freetds.org/tds.html
    if (tds->version == 7) {
        // TDS 7.0+: walk packets in this direction's buffer. The packet type
        // says who sent it, so this works whichever direction Arkime picked:
        // PRELOGIN(0x12), LOGIN7(0x10) and SSPI Type 3 come from the client,
        // the PRELOGIN answer(0x04) and SSPI Type 2 from the server.
        const uint8_t *ptr = tds->buf[which];
        int pos = 0;

        while (pos + 8 <= tds->len[which]) {
            uint8_t pktType = ptr[pos];
            uint16_t pktLen = (ptr[pos + 2] << 8) | ptr[pos + 3];

            // Not TDS framing, so the length isn't one. Happens when the
            // server's PRELOGIN answer isn't in the capture and the TLS
            // records that follow get walked, and for MARS in the clear.
            // Neither is a too long packet, so leave quietly and don't tag.
            if (!tds_valid_type(pktType)) {
                arkime_parsers_unregister(session, uw);
                return 0;
            }

            if (pktLen < 8 || pktLen > tds->bufMax) {
                arkime_session_add_tag(session, "tds:packet-too-long");
                arkime_parsers_unregister(session, uw);
                return 0;
            }
            if (pos + pktLen > tds->len[which]) {
                break;
            }

            // An SSPI token first is the challenge
            if (pktType == TDS_PKT_RESPONSE && pktLen > 8 && ptr[pos + 8] == 0xed && tds_is_server(session, tds, which))
                info->ntlmChallenge = 1;

            if (pktType == 0x10) {
                // LOGIN7
                if (pktLen >= 8 + 86) {
                    const uint8_t *pkt = ptr + pos + 8;
                    int pktDataLen = pktLen - 8;

                    uint16_t userOffset = pkt[40] | (pkt[41] << 8);
                    uint16_t userLen    = pkt[42] | (pkt[43] << 8);
                    tds7_add_string_field(session, userField, pkt, pktDataLen, userOffset, userLen);

                    // SSPI: offset@78, length@80. cbSSPI==0xFFFF -> use cbSSPILong@90.
                    uint16_t sspiOffset = pkt[78] | (pkt[79] << 8);
                    uint32_t sspiLen    = pkt[80] | (pkt[81] << 8);
                    if (sspiLen == 0xFFFF && pktDataLen >= 94) {
                        sspiLen = pkt[90] | (pkt[91] << 8) |
                                  (pkt[92] << 16) | (pkt[93] << 24);
                    }
                    if (sspiLen >= 12 && sspiOffset <= (uint32_t)pktDataLen &&
                        sspiLen <= (uint32_t)pktDataLen - sspiOffset) {
                        arkime_parsers_ntlm_decode(session, pkt + sspiOffset, sspiLen);
                    }
                }
            } else if (pktType == 0x11) {
                // SSPI message - raw NTLMSSP payload
                if (pktLen > 8 && arkime_parsers_ntlm_decode(session, ptr + pos + 8, pktLen - 8) == 3 && info->ntlmChallenge) {
                    info->ntlmAuth = 1;
                    info->ntlmChallenge = 0;
                }
            } else if (pktType == TDS_PKT_RESPONSE && info->ntlmAuth) {
                // An ERROR token comes first when the login is refused, an SSPI one is still the challenge
                if (pktLen > 8 && ptr[pos + 8] != 0xed && tds_is_server(session, tds, which)) {
                    arkime_parsers_ntlm_result(session, ptr[pos + 8] != 0xaa);
                    info->ntlmAuth = 0;
                }
            } else if (pktType == TDS_PKT_PRELOGIN && !(tds->flags & TDS_FLAG_PRELOGIN_CLI)) {
                // Always from the client, and only the first one is an option
                // list: the TLS handshake that follows is carried in 0x12
                // packets too. Check it really is an option list, since a
                // capture can start after the client's own PRELOGIN and a
                // wrapped ClientHello would otherwise be walked as one.
                tds->flags |= TDS_FLAG_PRELOGIN_CLI;

                if (pktLen > 8 && tds_is_prelogin(ptr + pos + 8, pktLen - 8))
                    tds_prelogin(session, 0, ptr + pos + 8, pktLen - 8);
            } else if (pktType == TDS_PKT_RESPONSE && !(tds->flags & TDS_FLAG_PRELOGIN_SRV)) {
                // Only the first tabular response can be the PRELOGIN answer
                tds->flags |= TDS_FLAG_PRELOGIN_SRV;

                // A client can send a response type too, only the server's confirms
                if (tds_is_server(session, tds, which) && tds_valid_header(ptr + pos, pktLen))
                    arkime_session_confirm_protocol(session, "tds");

                if (pktLen > 8 && tds_is_prelogin(ptr + pos + 8, pktLen - 8)) {
                    // Always from the server
                    if (tds_prelogin(session, 1, ptr + pos + 8, pktLen - 8)) {
                        // Everything after this is TLS, the handshake still
                        // in TDS packets, so stop walking them as TDS
                        arkime_parser_buf_del(tds, which, pos + pktLen);
                        tds->flags |= TDS_FLAG_TLS;
                        info->tls = arkime_parser_buf_create2(2048, 65535);
                        return 0;
                    }
                } else if (!(tds->flags & TDS_FLAG_PRELOGIN_CLI) && !(pktLen > 8 && ptr[pos + 8] == 0xed)) {
                    // A result set as the first response, and no PRELOGIN from
                    // the client either, means the login happened before the
                    // capture started so there is nothing left to wait for.
                    // After a client PRELOGIN the LOGIN7 is still to come, and
                    // after an SSPI challenge the client's NTLM answer is.
                    return ARKIME_PARSER_UNREGISTER;
                }
            }

            pos += pktLen;
        }

        // Drop the packets we've fully processed; keep any trailing partial
        // packet. Without this the buffer only grows, already-seen packets are
        // reparsed on every call, and long sessions eventually hit a false
        // tds:packet-too-long and unregister.
        if (pos > 0) {
            arkime_parser_buf_del(tds, which, pos);
        }
    } else {
        // TDS 4.2/5.0 login packet, in whichever direction the client is on
        const int cw = (tds->flags & TDS_FLAG_CLI_WHICH1) ? 1 : 0;

        // The server answers the login with a tabular response, which can come before
        // the client's next packet finishes the login here
        if (which != cw) {
            if (!(tds->flags & TDS_FLAG_SRV_SEEN) && tds_is_server(session, tds, which) &&
                tds->buf[which][0] == TDS_PKT_RESPONSE && tds_valid_header(tds->buf[which], tds->len[which]))
                arkime_session_confirm_protocol(session, "tds");
            tds->flags |= TDS_FLAG_SRV_SEEN;
            arkime_parser_buf_del(tds, which, tds->len[which]);
            return (tds->flags & TDS_FLAG_LOGIN) ? ARKIME_PARSER_UNREGISTER : 0;
        }

        if (tds->flags & TDS_FLAG_LOGIN) {
            arkime_parser_buf_del(tds, cw, tds->len[cw]);
            return 0;
        }

        if (tds->len[cw] > 598) {
#if 0
            LOG("host:%.*s user:%.*s pass:%.*s process:%.*s app:%.*s server:%.*s lib:%.*s",
                tds->buf[cw][38], tds->buf[cw] + 8,
                tds->buf[cw][69], tds->buf[cw] + 39,
                tds->buf[cw][100], tds->buf[cw] + 70,
                tds->buf[cw][131], tds->buf[cw] + 101,
                tds->buf[cw][178], tds->buf[cw] + 148,
                tds->buf[cw][209], tds->buf[cw] + 179,
                tds->buf[cw][480], tds->buf[cw] + 470
               );
#endif
            arkime_field_string_add_lower(userField, session, (const char *)tds->buf[cw] + 39, tds->buf[cw][69]);
            tds->flags |= TDS_FLAG_LOGIN;
            if (tds->flags & TDS_FLAG_SRV_SEEN)
                return ARKIME_PARSER_UNREGISTER;
        }
    }

    return 0;
}
/******************************************************************************/
LOCAL void tds_free(ArkimeSession_t UNUSED(*session), void *uw)
{
    TDSInfo_t *info = uw;

    arkime_parser_buf_free(info->pb);
    if (info->tls)
        arkime_parser_buf_free(info->tls);
    ARKIME_TYPE_FREE(TDSInfo_t, info);
}
/******************************************************************************/
LOCAL void tds_classify(ArkimeSession_t *session, const uint8_t *data, int len, int which, void *UNUSED(uw))
{
    if (arkime_session_has_protocol(session, "tds"))
        return;

    // A TDS packet can be as big as the negotiated packet size, up to 32767
    ArkimeParserBuf_t *tds = arkime_parser_buf_create2(1024, 32767);

    // Everything the content classifiers match is a client packet, so this is
    // the client's direction, which isn't always 0 without a handshake
    if (which == 1)
        tds->flags |= TDS_FLAG_CLI_WHICH1;

    // Determine TDS version based on packet type
    if (data[0] == 0x10 || data[0] == 0x12) {
        // TDS 7.0+ LOGIN7 packet (0x10) or prelogin packet (0x12).
        //
        // The content classifiers for these match on two bytes, so this can
        // be reached with less payload than the 8 byte header, and the length
        // at offset 2 has to be in bounds before it is read. Neither type is
        // accepted below a length well past 8, so requiring the header here
        // turns none of them away that the checks after it would have kept.
        if (len < 8) {
            arkime_parser_buf_free(tds);
            return;
        }

        const uint16_t pktLen = (data[2] << 8) | data[3];

        if (data[0] == TDS_PKT_PRELOGIN) {
            // A PRELOGIN must hold a whole option list, which is a much better
            // test than a minimum length and lets small ones through
            if (len < 14 || pktLen < 14 || pktLen > len ||
                !tds_is_prelogin(data + 8, pktLen - 8)) {
                arkime_parser_buf_free(tds);
                return;
            }
        } else if (len < 50) {
            // LOGIN7, which can be split across segments so only the start of
            // it may be here
            arkime_parser_buf_free(tds);
            return;
        }

        tds->version = 7;
    } else if (data[0] == 0x02) {
        // TDS 4.2/5.0 login packet - need at least 512 bytes
        if (len < 512) {
            arkime_parser_buf_free(tds);
            return;
        }
        tds->version = 0;
    } else {
        arkime_parser_buf_free(tds);
        return;
    }

    arkime_session_add_protocol(session, "tds");

    TDSInfo_t *info = ARKIME_TYPE_ALLOC0(TDSInfo_t);
    info->pb = tds;
    arkime_parsers_register(session, tds_parser, info, tds_free);
}
/******************************************************************************/
LOCAL void tds7_classify(ArkimeSession_t *session, const uint8_t *data, int len, int which, void *uw)
{
    tds_classify(session, data, len, which, uw);
}
/******************************************************************************/
// Does this look like any TDS packet header? Used on port 1433 so a capture
// that starts in the middle of a conversation is still identified as TDS.
LOCAL gboolean tds_valid_header(const uint8_t *data, int len)
{
    if (len < 8)
        return FALSE;

    if (!tds_valid_type(data[0]))
        return FALSE;

    // Status is a bit field, only the low 5 bits are defined
    if (data[1] > 0x1f)
        return FALSE;

    // Window is reserved and always zero
    if (data[7] != 0)
        return FALSE;

    const uint16_t pktLen = (data[2] << 8) | data[3];

    return pktLen >= 8;
}
/******************************************************************************/
LOCAL void tds_port_classify(ArkimeSession_t *session, const uint8_t *data, int len, int which, void *uw)
{
    if (arkime_session_has_protocol(session, "tds")) {
        // The server's side of a session that started after the login. A client can send a
        // response type too.
        const int other = which ^ 1;
        const gboolean otherClient = session->firstBytesLen[other] >= 8 &&
                                     (uint8_t)session->firstBytes[other][0] != TDS_PKT_RESPONSE &&
                                     tds_valid_header((const uint8_t *)session->firstBytes[other], 8);
        if (data[0] == TDS_PKT_RESPONSE && tds_valid_header(data, len) &&
            ARKIME_SESSION_CAN_REPLY(session, which, otherClient ? 1 << other : 0))
            arkime_session_confirm_protocol(session, "tds");
        return;
    }

    if (!tds_valid_header(data, len))
        return;

    // A login or PRELOGIN goes through the content path so the TDS version is
    // worked out and the parser gets registered
    if (data[0] == 0x02 || data[0] == 0x10 || data[0] == 0x12) {
        tds_classify(session, data, len, which, uw);
        return;
    }

    arkime_session_add_protocol(session, "tds");

    // With no handshake the server's PRELOGIN answer can be the first packet
    // Arkime sees, so that case still needs a parser. Every other type means
    // the capture starts after the login and only the protocol is named.
    if (data[0] != TDS_PKT_RESPONSE)
        return;

    ArkimeParserBuf_t *tds = arkime_parser_buf_create2(1024, 32767);
    tds->version = 7;

    // This is the server's PRELOGIN answer, so the client is the other side
    tds->flags |= TDS_FLAG_CLI_GUESSED;
    if (which == 0)
        tds->flags |= TDS_FLAG_CLI_WHICH1;

    TDSInfo_t *info = ARKIME_TYPE_ALLOC0(TDSInfo_t);
    info->pb = tds;
    arkime_parsers_register(session, tds_parser, info, tds_free);
}
/******************************************************************************/
void arkime_parser_init()
{

    userField = arkime_field_by_db("user");

    versionField = arkime_field_define("tds", "termfield",
                                       "tds.version", "TDS Version", "tds.version",
                                       "Product build version from the PRELOGIN VERSION option, in the clear before any TLS. The client driver and the server each send one, so a session can hold both",
                                       ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    encryptionField = arkime_field_define("tds", "termfield",
                                          "tds.encryption", "TDS Encryption", "tds.encryption",
                                          "TDS PRELOGIN encryption negotiation (off, on, not-supported, required)",
                                          ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                          (char *)NULL);

    instanceField = arkime_field_define("tds", "lotermfield",
                                        "tds.instance", "TDS Instance", "tds.instance",
                                        "SQL Server named instance from the TDS PRELOGIN INSTOPT option",
                                        ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                        (char *)NULL);

    // TDS 4.2/5.0 login packet (type 0x02)
    arkime_parsers_classifier_register_tcp("tds", NULL, 0, (uint8_t *)"\x02\x00\x02\x00\x00\x00\x01\x00", 8, tds_classify);

    // TDS 7.0+ LOGIN7 packet (type 0x10)
    // Header: type=0x10, status=0x01 (last packet), followed by length
    arkime_parsers_classifier_register_tcp("tds7", NULL, 0, (uint8_t *)"\x10\x01", 2, tds7_classify);

    // TDS 7.0+ prelogin packet (type 0x12) - comes before LOGIN7
    arkime_parsers_classifier_register_tcp("tds7", NULL, 0, (uint8_t *)"\x12\x01", 2, tds7_classify);

    // Captures that start mid conversation never show a login, so fall back to
    // the registered port with a header check
    arkime_parsers_classifier_register_port("tds", NULL, 1433, ARKIME_PARSERS_PORT_TCP, tds_port_classify);
}

