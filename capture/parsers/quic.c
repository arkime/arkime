/* Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * https://www.chromium.org/quic
 * https://docs.google.com/document/d/1WJvyZflAO2pq77yOLbp9NsGjC1CHetAXV8I0fQe-B_U
 *
 */
#include "arkime.h"
#include <arpa/inet.h>
#include <dlfcn.h>
#include "openssl/evp.h"

extern ArkimeConfig_t        config;
LOCAL  int hostField;
LOCAL  int uaField;
LOCAL  int versionField;

typedef struct {
    int            packets;
    int            which;
} QUIC5xInfo_t;

#define QUIC_CRYPTO_MAX 8192     // The most of a side's CRYPTO stream that is kept

typedef struct {
    ArkimeParserBuf_t *crypto;   // Each side's CRYPTO stream, the ClientHello and the ServerHello
    uint8_t        map[2][QUIC_CRYPTO_MAX / 8]; // A bit for each byte of a side's CRYPTO stream that has arrived
    uint8_t        cid[20];      // Destination Connection ID of the client's Initial, both sides derive their keys from it
    uint16_t       spos;         // Where in the server's stream the next hello starts, after a HelloRetryRequest
    uint8_t        cidLen;
    uint8_t        packets;
    uint8_t        serverPackets;
    uint8_t        totalPackets;
    uint8_t        helloDone;    // ClientHello decoded or given up on
    uint8_t        serverDone;   // ServerHello decoded or given up on
    uint8_t        haveCid;      // cid and clientWhich are set
    uint8_t        clientWhich;
    uint8_t        serverOk;     // an Initial from the server decrypted, so it does speak QUIC
    uint8_t        shortSeen;    // bit per direction that has sent a short header (1-RTT) packet
} QUICIetfInfo_t;

LOCAL uint32_t tls_process_client_hello_func;
LOCAL uint32_t tls_process_server_hello_func;

/******************************************************************************/
LOCAL int quic_chlo_parser(ArkimeSession_t *session, BSB dbsb)
{

    const guchar *tag = 0;
    uint16_t      tagLen = 0;

    BSB_LIMPORT_ptr(dbsb, tag, 4);
    BSB_LIMPORT_u16(dbsb, tagLen);
    BSB_LIMPORT_skip(dbsb, 2);

    if (BSB_IS_ERROR(dbsb)) {
        return 0;
    }

    arkime_session_add_protocol(session, "quic");

    if (!tag || memcmp(tag, "CHLO", 4) != 0 || BSB_REMAINING(dbsb) < tagLen * 8 + 8) {
        return 0;
    }

    guchar *tagDataStart = BSB_WORK_PTR(dbsb) + tagLen * 8;
    uint32_t dlen = BSB_REMAINING(dbsb) - tagLen * 8;

    uint32_t start = 0;
    while (!BSB_IS_ERROR(dbsb) && BSB_REMAINING(dbsb) && tagLen > 0) {
        const guchar *subTag = 0;
        uint32_t      endOffset = 0;

        BSB_LIMPORT_ptr(dbsb, subTag, 4);
        BSB_LIMPORT_u32(dbsb, endOffset);

        if (endOffset > dlen || start > dlen || start > endOffset) {
            return 1;
        }

        if (!subTag)
            return 1;

        if (start == endOffset) {
            // Zero-length value (cumulative offsets equal), nothing to extract
        } else if (memcmp(subTag, "SNI\x00", 4) == 0) {
            arkime_field_string_add(hostField, session, (char *)tagDataStart + start, endOffset - start, TRUE);
        } else if (memcmp(subTag, "UAID", 4) == 0) {
            arkime_field_string_add(uaField, session, (char *)tagDataStart + start, endOffset - start, TRUE);
        } else if (memcmp(subTag, "VER\x00", 4) == 0) {
            arkime_field_string_add(versionField, session, (char *)tagDataStart + start, endOffset - start, TRUE);
        } else {
            //LOG("Subtag: %4.4s len: %d %.*s", subTag, endOffset-start, endOffset-start, tagDataStart+start);
        }
        start = endOffset;
        tagLen--;
    }
    return 1;
}
/******************************************************************************/
LOCAL int quic_2445_udp_parser(ArkimeSession_t *session, void *UNUSED(uw), const uint8_t *data, int len, int UNUSED(which))
{
    uint32_t version = 0;
    uint32_t offset = 1;

    if (len < 9) {
        return 0;
    }

    // PUBLIC_FLAG_RESET
    if (data[0] & 0x02) {
        return 0;
    }

    // CID
    if (data[0] & 0x08) {
        offset += 8;
    }

    if ((uint32_t)len < offset + 5) {
        return 0;
    }

    // Get version
    if (data[0] & 0x01 && data[offset] == 'Q') {
        version = (data[offset + 1] - '0') * 100 +
                  (data[offset + 2] - '0') * 10 +
                  (data[offset + 3] - '0');
        offset += 4;
    }

    // Unsupported version
    if (version < 24) {
        return ARKIME_PARSER_UNREGISTER;
    }

    // Diversification only is from server to client, so we can ignore

    // Packet number size
    if ((data[0] & 0x30) == 0) {
        offset++;
    } else {
        offset += ((data[0] & 0x30) >> 4) * 2;
    }

    // Hash
    offset += 12;

    // Private Flags
    if (version < 34)
        offset++;

    if (offset > (uint32_t)len)
        return 0;

    BSB bsb;
    BSB_INIT(bsb, data + offset, len - offset);

    while (!BSB_IS_ERROR(bsb) && BSB_REMAINING(bsb)) {
        uint8_t type = 0;
        BSB_LIMPORT_u08(bsb, type);

        //1fdooossB
        if ((type & 0x80) == 0) {
            return 0;
        }

        uint32_t offsetLen = 0;
        if (type & 0x1C) {
            offsetLen = ((type & 0x1C) >> 2) + 1;
        }

        int streamLen = (type & 0x03) + 1;

        BSB_LIMPORT_skip(bsb, streamLen + offsetLen);

        int dataLen = BSB_REMAINING(bsb);
        if (type & 0x20) {
            BSB_LIMPORT_u16(bsb, dataLen);
            if (dataLen == 4) // Sometimes dataLen is BE, not sure why
                dataLen = 1024;
        }

        if (BSB_IS_ERROR(bsb)) {
            return 0;
        }

        BSB dbsb;
        BSB_INIT(dbsb, BSB_WORK_PTR(bsb), MIN(dataLen, BSB_REMAINING(bsb)));
        BSB_IMPORT_skip(bsb, dataLen);

        quic_chlo_parser(session, dbsb);
        return ARKIME_PARSER_UNREGISTER;
    }

    return 0;
}
/******************************************************************************/
// Couldn't figure out this document, brute force
// https://docs.google.com/document/d/1FcpCJGTDEMblAs-Bm5TYuqhHyUqeWpqrItw2vkMFsdY/edit
LOCAL int quic_4648_udp_parser(ArkimeSession_t *session, void *UNUSED(uw), const uint8_t *data, int len, int UNUSED(which))
{
    if (len < 20 || data[1] != 'Q' || (data[0] & 0xc0) != 0xc0) {
        return ARKIME_PARSER_UNREGISTER;
    }

    // Get version
    uint32_t version = (data[2] - '0') * 100 +
                       (data[3] - '0') * 10 +
                       (data[4] - '0');

    if (version < 46 || version > 48) {
        return ARKIME_PARSER_UNREGISTER;
    }

    for (uint32_t offset = 5; offset < (uint32_t)len - 20; offset++) {
        if (data[offset] == 'C' && memcmp(data + offset, "CHLO", 4) == 0) {
            BSB bsb;
            BSB_INIT(bsb, data + offset, len - offset);
            quic_chlo_parser(session, bsb);
            return ARKIME_PARSER_UNREGISTER;
        }
    }
    return 0;
}
/******************************************************************************/
// Headers are encrypted?
LOCAL int quic_5x_udp_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int len, int which)
{
    if (len < 20 || memcmp(data + 1, "Q05", 3) != 0) {
        return ARKIME_PARSER_UNREGISTER;
    }

    QUIC5xInfo_t *info = (QUIC5xInfo_t *)uw;

    info->which |= (1 << which);

    if (info->which == 0x3) {
        arkime_session_confirm_protocol(session, "quic");
        return ARKIME_PARSER_UNREGISTER;
    }
    info->packets++;
    if (info->packets > 20)
        return ARKIME_PARSER_UNREGISTER;

    return 0;
}
/******************************************************************************/
LOCAL void quic_2445_udp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (len > 100 && (data[0] & 0x83) == 0x01) {
        arkime_parsers_register(session, quic_2445_udp_parser, 0, 0);
    }
}
/******************************************************************************/
LOCAL void quic_4648_udp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (len > 100 && (data[0] & 0xc0) == 0xc0) {
        arkime_parsers_register(session, quic_4648_udp_parser, 0, 0);
    }
}
/******************************************************************************/
LOCAL void quic_5x_free(ArkimeSession_t UNUSED(*session), void *uw)
{
    QUIC5xInfo_t            *info          = uw;

    ARKIME_TYPE_FREE(QUIC5xInfo_t, info);
}
/******************************************************************************/
LOCAL void quic_5x_udp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (len > 100 && (data[0] & 0xc0) == 0xc0) {
        QUIC5xInfo_t *info = ARKIME_TYPE_ALLOC(QUIC5xInfo_t);
        info->packets = 0;
        info->which = 1 << which;
        arkime_parsers_register(session, quic_5x_udp_parser, info, quic_5x_free);
    }
}
/******************************************************************************/
LOCAL void quic_add(ArkimeSession_t *session, const uint8_t *UNUSED(data), int UNUSED(len), int UNUSED(which), void *UNUSED(uw))
{
    arkime_session_add_protocol(session, "quic");
}
/******************************************************************************/
LOCAL int quic_fb_tcp_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int remaining, int which)
{
    if (which != 0)
        return 0;

    ArkimeParserBuf_t *fbzero = uw;

    arkime_parser_buf_add(fbzero, 0, data, remaining);

    if (fbzero->len[0] < 7)
        return 0;

    int len = (fbzero->buf[0][6] << 8) | fbzero->buf[0][5];
    if (len + 9 > fbzero->bufMax)
        return ARKIME_PARSER_UNREGISTER;
    if (fbzero->len[0] < len + 9)
        return 0;

    BSB dbsb;
    BSB_INIT(dbsb, fbzero->buf[0] + 9, len);

    if (quic_chlo_parser(session, dbsb))
        arkime_session_add_protocol(session, "fbzero");

    return ARKIME_PARSER_UNREGISTER;
}

/******************************************************************************/
LOCAL void quic_fb_tcp_classify(ArkimeSession_t *session, const uint8_t *UNUSED(data), int len, int which, void *UNUSED(uw))
{
    if (which == 0 && len > 13) {
        ArkimeParserBuf_t *fbzero = arkime_parser_buf_create();
        arkime_parsers_register(session, quic_fb_tcp_parser, fbzero, arkime_parser_buf_session_free);
    }
}
/******************************************************************************/
LOCAL uint64_t quic_get_number(BSB *bsb)
{
    uint64_t result = 0;
    int      tmp = 0;

    // Top 2 bits of first value maps to 1/2/4/8 bytes
    BSB_IMPORT_u08(*bsb, tmp);
    if (BSB_IS_ERROR(*bsb))
        return 0;
    if ((tmp & 0xc0) == 0)
        return tmp & 0x3f;

    BSB_IMPORT_rewind(*bsb, 1);
    switch (tmp & 0xc0) {
    case 0x40:
        BSB_IMPORT_u16(*bsb, result);
        result &= 0x3FFF;
        break;
    case 0x80:
        BSB_IMPORT_u32(*bsb, result);
        result &= 0x3FFFFFFF;
        break;
    case 0xc0:
        BSB_IMPORT_u64(*bsb, result);
        result &= 0x3FFFFFFFFFFFFFFFL;
        break;
    }
    return result;
}
/******************************************************************************/
LOCAL void hkdfExpandLabel(const uint8_t *secret, int secretLen, const char *label, uint8_t *okm, gsize okmLen)
{
    uint8_t data[100];
    BSB bsb;
    BSB_INIT(bsb, data, sizeof(data));

    int labelLen = strlen(label);
    BSB_EXPORT_u16(bsb, okmLen);
    BSB_EXPORT_u08(bsb, labelLen);
    BSB_EXPORT_ptr(bsb, label, labelLen);
    BSB_EXPORT_u08(bsb, 0); //contextLength

    // I think there is supposed to be a complex loop here, not sure if needed for what we are doing
    GHmac *hmac = g_hmac_new(G_CHECKSUM_SHA256, secret, secretLen);
    g_hmac_update(hmac, data, BSB_LENGTH(bsb));
    uint8_t one = 1;
    g_hmac_update(hmac, &one, 1);

    // If we are truncating the digest get the whole thing and copy just the first part
    if (okmLen < 32) {
        uint8_t digest[32];
        gsize len = 32;
        g_hmac_get_digest(hmac, digest, &len);
        memcpy(okm, digest, okmLen);
    } else {
        g_hmac_get_digest(hmac, okm, &okmLen);
    }
    g_hmac_unref(hmac);
}
/******************************************************************************/
LOCAL void quic_ietf_free(ArkimeSession_t UNUSED(*session), void *uw)
{
    QUICIetfInfo_t *info = (QUICIetfInfo_t *)uw;

    arkime_parser_buf_free(info->crypto);
    ARKIME_TYPE_FREE(QUICIetfInfo_t, info);
}
/******************************************************************************/
// Have all the CRYPTO bytes from 0 to len been received, map has a bit for each byte that has
LOCAL gboolean quic_crypto_have(const uint8_t *map, uint32_t have, uint32_t len)
{
    if (len > have)
        return FALSE;

    uint32_t full = len >> 3;
    for (uint32_t i = 0; i < full; i++) {
        if (map[i] != 0xff)
            return FALSE;
    }
    for (uint32_t i = full << 3; i < len; i++) {
        if ((map[i >> 3] & (1 << (i & 7))) == 0)
            return FALSE;
    }
    return TRUE;
}
/******************************************************************************/
// Google's T050 and T051 carry TLS in an IETF Initial but keep their own frame types
LOCAL gboolean quic_ietf_gquic(uint32_t version)
{
    return version == 0x54303530 || version == 0x54303531;
}
/******************************************************************************/
// Copy the CRYPTO frames of a decrypted Initial packet into the sender's side of pb. The
// frames can be out of order and a hello can be split across several Initial packets, so they
// are placed by their CRYPTO offset and map gets a bit for each byte received. Google's T050
// and T051 (gquic) use their own frame types, where CRYPTO is 0x08 and PADDING runs to the end
LOCAL void quic_crypto_frames(ArkimeSession_t *session, const uint8_t *data, int len, ArkimeParserBuf_t *pb, int which, uint8_t *map, gboolean gquic)
{
    BSB bsb;
    BSB_INIT(bsb, data, len);

    while (!BSB_IS_ERROR(bsb) && BSB_REMAINING(bsb) > 1) {
        uint8_t type = 0;
        BSB_IMPORT_u08(bsb, type);

        if (gquic) {
            if (type == 0x07) // PING
                continue;
            if (type != 0x08) // Their ACK isn't parsed, so a ServerHello after one is missed
                break;
            type = 6;
        }
        if (type == 0 || type == 1) // PADDING or PING
            continue;

        if (type == 2 || type == 3) { // ACK, a server sends one ahead of its ServerHello
            quic_get_number(&bsb); // Largest Acknowledged
            quic_get_number(&bsb); // ACK Delay
            uint64_t ranges = quic_get_number(&bsb);
            quic_get_number(&bsb); // First ACK Range
            for (uint64_t i = 0; i < ranges && !BSB_IS_ERROR(bsb); i++) {
                quic_get_number(&bsb); // Gap
                quic_get_number(&bsb); // ACK Range Length
            }
            if (type == 3) { // ECN Counts
                quic_get_number(&bsb);
                quic_get_number(&bsb);
                quic_get_number(&bsb);
            }
            continue;
        }

        if (type == 6) { // CRYPTO
            arkime_session_add_protocol(session, "quic");
            uint64_t offset = quic_get_number(&bsb);
            uint64_t length = quic_get_number(&bsb);

            if (BSB_IS_ERROR(bsb) || length > (uint64_t)BSB_REMAINING(bsb))
                break;

            if (offset < QUIC_CRYPTO_MAX) {
                uint32_t toCopy = MIN(length, QUIC_CRYPTO_MAX - offset);
                if (arkime_parser_buf_put(pb, which, offset, BSB_WORK_PTR(bsb), toCopy) == 0) {
                    for (uint32_t i = offset; i < offset + toCopy; i++)
                        map[i >> 3] |= 1 << (i & 7);
                }
            }

            BSB_IMPORT_skip(bsb, length);

            continue;
        }
        break;
    }
}
/******************************************************************************/
// The Initial salt for a version, NULL if it isn't one we can decrypt
// Salts from https://github.com/wireshark/wireshark/blob/master/epan/dissectors/packet-quic.c
LOCAL const uint8_t *quic_ietf_salt(uint32_t version)
{
    static const uint8_t salt_draft_22[20] = { 0x7f, 0xbc, 0xdb, 0x0e, 0x7c, 0x66, 0xbb, 0xe9, 0x19, 0x3a, 0x96, 0xcd, 0x21, 0x51, 0x9e, 0xbd, 0x7a, 0x02, 0x64, 0x4a };
    static const uint8_t salt_draft_23[20] = { 0xc3, 0xee, 0xf7, 0x12, 0xc7, 0x2e, 0xbb, 0x5a, 0x11, 0xa7, 0xd2, 0x43, 0x2b, 0xb4, 0x63, 0x65, 0xbe, 0xf9, 0xf5, 0x02 };
    static const uint8_t salt_draft_29[20] = { 0xaf, 0xbf, 0xec, 0x28, 0x99, 0x93, 0xd2, 0x4c, 0x9e, 0x97, 0x86, 0xf1, 0x9c, 0x61, 0x11, 0xe0, 0x43, 0x90, 0xa8, 0x99 };
    static const uint8_t salt_v1[20] = { 0x38, 0x76, 0x2c, 0xf7, 0xf5, 0x59, 0x34, 0xb3, 0x4d, 0x17, 0x9a, 0xe6, 0xa4, 0xc8, 0x0c, 0xad, 0xcc, 0xbb, 0x7f, 0x0a };
    static const uint8_t salt_v2[20] = { 0x0d, 0xed, 0xe3, 0xde, 0xf7, 0x00, 0xa6, 0xdb, 0x81, 0x93, 0x81, 0xbe, 0x6e, 0x26, 0x9d, 0xcb, 0xf9, 0xbd, 0x2e, 0xd9 };
    static const uint8_t salt_q050[20] = { 0x50, 0x45, 0x74, 0xef, 0xd0, 0x66, 0xfe, 0x2f, 0x9d, 0x94, 0x5c, 0xfc, 0xdb, 0xd3, 0xa7, 0xf0, 0xd3, 0xb5, 0x6b, 0x45 };
    static const uint8_t salt_t050[20] = { 0x7f, 0xf5, 0x79, 0xe5, 0xac, 0xd0, 0x72, 0x91, 0x55, 0x80, 0x30, 0x4c, 0x43, 0xa2, 0x36, 0x7c, 0x60, 0x48, 0x83, 0x10 };
    static const uint8_t salt_t051[20] = { 0x7a, 0x4e, 0xde, 0xf4, 0xe7, 0xcc, 0xee, 0x5f, 0xa4, 0x50, 0x6c, 0x19, 0x12, 0x4f, 0xc8, 0xcc, 0xda, 0x6e, 0x03, 0x3d };

    switch (version) {
    case 0x00000001:
        return salt_v1;
    case 0x6b3343cf:
        return salt_v2;
    case 0xfaceb001: // Facebook mvfst, draft-22 based
        return salt_draft_22;
    case 0xfaceb002: // Facebook mvfst, draft-27 based
    case 0xfaceb00e:
        return salt_draft_23;
    case 0x51303530: // Google Q050, QUIC crypto inside the IETF Initial
        return salt_q050;
    case 0x54303530: // Google T050, TLS inside
        return salt_t050;
    case 0x54303531: // Google T051, TLS inside
        return salt_t051;
    }

    if ((version >> 8) != 0xff0000)
        return NULL;

    const uint8_t draft = version & 0xff;
    if (draft >= 33)
        return salt_v1;
    if (draft >= 29)
        return salt_draft_29;
    if (draft >= 23)
        return salt_draft_23;
    if (draft == 22)
        return salt_draft_22;
    return NULL; // Older drafts packed the connection ID lengths into one byte
}
/******************************************************************************/
// The quic.version of a version quic_ietf_salt knows: 1, 2, draft-NN, Google's own (Q050,
// T050 and T051, as the gQUIC hello's VER tag has them) or mvfst-faceb00N
LOCAL void quic_ietf_add_version(ArkimeSession_t *session, uint32_t version)
{
    char str[20];
    if (version == 0x00000001)
        g_strlcpy(str, "1", sizeof(str));
    else if (version == 0x6b3343cf)
        g_strlcpy(str, "2", sizeof(str));
    else if ((version >> 8) == 0xff0000)
        snprintf(str, sizeof(str), "draft-%u", version & 0xff);
    else if ((version >> 8) == 0xfaceb0)
        snprintf(str, sizeof(str), "mvfst-%08x", version);
    else
        snprintf(str, sizeof(str), "%c%c%c%c", version >> 24, (version >> 16) & 0xff, (version >> 8) & 0xff, version & 0xff);
    arkime_field_string_add(versionField, session, str, -1, TRUE);
}
/******************************************************************************/
// Remove the header and packet protection of an Initial packet. Both sides derive their
// Initial keys from the Destination Connection ID of the client's first Initial (cid),
// server selects which side's keys. bsb is at the packet number and packet_len is the
// header's Length. Returns the length of the frames written to out, or -1
LOCAL int quic_ietf_decrypt_initial(const uint8_t *data, BSB *bsbp, uint64_t packet_len, uint8_t flags, uint32_t version, const uint8_t *cid, int cidLen, gboolean server, uint8_t *out, int outSize)
{
    BSB bsb = *bsbp;
    int rc;

    const gboolean isV2 = (version == 0x6b3343cf);

    // HKDF - HMAC-based Key Derivation Function
    // https://datatracker.ietf.org/doc/html/rfc5869
    const uint8_t *salt = quic_ietf_salt(version);
    if (!salt)
        return -1;

    // HKDF-Extract(salt, IKM) -> PRK
    GHmac *hmac = g_hmac_new(G_CHECKSUM_SHA256, salt, 20);
    g_hmac_update(hmac, (guchar *)cid, cidLen);
    uint8_t prk[65];
    gsize   prkLen = sizeof(prk);
    g_hmac_get_digest(hmac, (guchar *)prk, &prkLen);
    g_hmac_unref(hmac);

    // Calculate secrets for later
    uint8_t sideOkm[32];
    hkdfExpandLabel(prk, prkLen, server ? "tls13 server in" : "tls13 client in", sideOkm, sizeof(sideOkm));

    uint8_t hpOkm[16];
    hkdfExpandLabel(sideOkm, sizeof(sideOkm), isV2 ? "tls13 quicv2 hp" : "tls13 quic hp", hpOkm, sizeof(hpOkm));

    uint8_t keyOkm[16];
    hkdfExpandLabel(sideOkm, sizeof(sideOkm), isV2 ? "tls13 quicv2 key" : "tls13 quic key", keyOkm, sizeof(keyOkm));

    uint8_t ivOkm[12];
    hkdfExpandLabel(sideOkm, sizeof(sideOkm), isV2 ? "tls13 quicv2 iv" : "tls13 quic iv", ivOkm, sizeof(ivOkm));

    // Get mask input data
    BSB_IMPORT_skip(bsb, 4);
    uint8_t maskInput[16];
    BSB_IMPORT_byte(bsb, maskInput, 16);

    if (BSB_IS_ERROR(bsb))
        return -1;

    BSB_IMPORT_rewind(bsb, 20); // Go back

    // Calculate mask for packet number
    uint8_t mask[100];
    int     maskLen = sizeof(mask);

    EVP_CIPHER_CTX      *hp_cipher_ctx;
    const EVP_CIPHER    *hp_cipher = EVP_aes_128_ecb();
    hp_cipher_ctx = EVP_CIPHER_CTX_new();
    rc = EVP_EncryptInit(hp_cipher_ctx, hp_cipher, hpOkm, NULL);
    rc += EVP_EncryptUpdate(hp_cipher_ctx, mask, &maskLen, maskInput, 16);
    // EVP_EncryptFinal(hp_cipher_ctx, mask, &maskLen); --> Not sure why this isn't needed
    EVP_CIPHER_CTX_free(hp_cipher_ctx);

    if (rc != 2) {
        if (config.debug)
            LOG("Couldn't encrypt mask: %d", rc);
        return -1;
    }

    // Decrypt Packet Number using mask
    // https://datatracker.ietf.org/doc/html/draft-ietf-quic-tls-33#section-5.4.1
    uint8_t packet0 = flags;
    if ((packet0 & 0x80) == 0x80) {
        packet0 ^= mask[0] & 0x0f;
    } else {
        packet0 ^= mask[0] & 0x1f;
    }
    int pn_length = (packet0 & 0x03) + 1;
    uint64_t pn = 0;
    const int pnOffset = BSB_WORK_PTR(bsb) - data;

    for (int i = 0; i < pn_length; i++) {
        uint8_t tmp = 0;
        BSB_IMPORT_u08(bsb, tmp);
        pn |= (uint64_t)(tmp ^ mask[i + 1]) << (8 * (pn_length - 1 - i));
    }

    // Make nonce - XOR packet number into the last bytes of IV
    uint8_t nonce[12];
    memcpy(nonce, ivOkm, sizeof(nonce));
    for (int i = 0; i < pn_length; i++) {
        nonce[12 - pn_length + i] ^= (pn >> (8 * (pn_length - 1 - i))) & 0xff;
    }

    // Decrypt Packet
    EVP_CIPHER_CTX      *pp_cipher_ctx;
    const EVP_CIPHER    *pp_cipher = EVP_aes_128_gcm();
    int outLen = outSize;

    // Only decrypt this packet's ciphertext (packet_len covers pn + payload + 16 byte tag),
    // not the rest of the datagram which may hold coalesced packets
    int cipherLen = (int)(packet_len - pn_length - 16);
    if (cipherLen <= 0 || cipherLen > outSize)
        return -1;
    const uint8_t *tag = BSB_WORK_PTR(bsb) + cipherLen;

    // AAD is the header with header protection removed
    uint8_t aad[3000];
    const int aadLen = pnOffset + pn_length;
    if (aadLen > (int)sizeof(aad))
        return -1;
    memcpy(aad, data, aadLen);
    aad[0] = packet0;
    for (int i = 0; i < pn_length; i++) {
        aad[pnOffset + i] ^= mask[i + 1];
    }

    int tmpLen = 0;
    pp_cipher_ctx = EVP_CIPHER_CTX_new();
    rc = EVP_DecryptInit(pp_cipher_ctx, pp_cipher, keyOkm, nonce);
    rc += EVP_DecryptUpdate(pp_cipher_ctx, NULL, &tmpLen, aad, aadLen);
    rc += EVP_DecryptUpdate(pp_cipher_ctx, out, &outLen, BSB_WORK_PTR(bsb), cipherLen);
    rc += EVP_CIPHER_CTX_ctrl(pp_cipher_ctx, EVP_CTRL_GCM_SET_TAG, 16, (void *)tag);
    rc += EVP_DecryptFinal(pp_cipher_ctx, out + outLen, &tmpLen) > 0;
    EVP_CIPHER_CTX_free(pp_cipher_ctx);
    if (rc != 5) {
        if (config.debug)
            LOG("Couldn't decrypt packet: %d", rc);
        return -1;
    }

    return outLen;
}
/******************************************************************************/
// Done with the ClientHello, keep watching until both sides have sent 1-RTT packets
LOCAL int quic_ietf_hello_done(QUICIetfInfo_t *info)
{
    info->helloDone = 1;
    return info->shortSeen == 3 ? ARKIME_PARSER_UNREGISTER : 0;
}
/******************************************************************************/
LOCAL int quic_ietf_udp_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int len, int which)
{
    QUICIetfInfo_t *info = (QUICIetfInfo_t *)uw;

    // Give up if the hellos and handshake haven't finished within the session's first packets
    if (++info->totalPackets >= 64)
        return ARKIME_PARSER_UNREGISTER;

    // A side only sends short header (1-RTT) packets once it has finished its part of
    // the handshake, once both sides have the session is encrypted. The fixed bit is
    // required so other traffic on the same ports isn't counted
    if (len > 0 && (data[0] & 0xc0) == 0x40) {
        // Until the server has shown it speaks QUIC this can be any other protocol
        if (info->serverOk && (info->shortSeen & (1 << which)) == 0) {
            info->shortSeen |= 1 << which;
            if (info->shortSeen == 3) {
                arkime_session_add_encrypted(session, "quic");
                if (info->helloDone)
                    return ARKIME_PARSER_UNREGISTER;
            }
        }
        return 0;
    }

    // The ServerHello comes from the other side than the ClientHello did
    const gboolean server = info->haveCid && which != info->clientWhich;

    if (server ? info->serverDone : info->helloDone)
        return 0;

    // Min length for quic packets because of padding, which a Retry and some servers don't do
    if (len < (server ? 40 : 1100) || len > 3000)
        return 0;

    // Only look for long form, a server can grease the fixed bit (RFC 9287)
    if ((data[0] & 0x80) == 0 || (!server && (data[0] & 0x40) == 0))
        return 0;

    BSB bsb;
    BSB_INIT(bsb, data, len);

    // Decode Header
    uint8_t flags = 0;
    BSB_IMPORT_u08(bsb, flags); // Still partially encrypted
    uint32_t version = 0;
    BSB_IMPORT_u32(bsb, version);

    // A Version Negotiation packet, the rest of its first byte has no meaning
    if (version == 0)
        return 0;

    const gboolean isV2 = (version == 0x6b3343cf);
    const int      type = (flags >> 4) & 0x03;

    int dlen = 0;
    // Destination
    BSB_IMPORT_u08(bsb, dlen);
    uint8_t *did = BSB_WORK_PTR(bsb);
    BSB_IMPORT_skip(bsb, dlen);

    // After a Retry (type 3 in v1 and 0 in v2) the client starts over using the Retry's Source
    // Connection ID as its Destination Connection ID, so that is what the keys come from now
    if (server && type == (isV2 ? 0 : 3)) {
        int rlen = 0;
        BSB_IMPORT_u08(bsb, rlen);
        if (!BSB_IS_ERROR(bsb) && rlen <= (int)sizeof(info->cid) && rlen <= BSB_REMAINING(bsb)) {
            memcpy(info->cid, BSB_WORK_PTR(bsb), rlen);
            info->cidLen = rlen;
        }
        return 0;
    }

    // Initial packet type is 0 in v1 and 1 in v2
    if (type != (isV2 ? 1 : 0))
        return 0;

    if (server) {
        // Give up if the ServerHello hasn't been assembled within a few server initials
        if (++info->serverPackets >= 8) {
            info->serverDone = 1;
            return 0;
        }
    } else {
        // Skip server packets (dlen == 0) since we only want client initials
        if (dlen == 0)
            return 0;

        // Give up if the ClientHello hasn't been assembled within a few client initials
        if (++info->packets >= 32)
            return quic_ietf_hello_done(info);
    }

    // Source
    int slen = 0;
    BSB_IMPORT_u08(bsb, slen);
    if (slen > 20)
        return 0;
    BSB_IMPORT_skip(bsb, slen);

    // Token
    uint64_t tlen = quic_get_number(&bsb);
    if (tlen > (uint64_t)BSB_REMAINING(bsb))
        return 0;
    BSB_IMPORT_skip(bsb, tlen);

    // Length
    uint64_t packet_len = quic_get_number(&bsb);

    // A HelloRetryRequest is far smaller than a ClientHello
    if (packet_len < (server ? 40 : 100) || packet_len > (uint64_t)BSB_REMAINING(bsb)) {
        if (!config.debug)
            return 0;

        char ipStr[200];
        arkime_session_pretty_string(session, ipStr, sizeof(ipStr));
        LOG("Couldn't parse header packet len %" PRIu64 " remaining %ld %s", packet_len, (long)BSB_REMAINING(bsb), ipStr);
        return 0;
    }

    if (BSB_IS_ERROR(bsb))
        return 0;

    uint8_t out[3000];
    int outLen;

    if (server) {
        outLen = quic_ietf_decrypt_initial(data, &bsb, packet_len, flags, version, info->cid, info->cidLen, TRUE, out, sizeof(out));
        if (outLen < 0)
            return 0;
        info->serverOk = 1;

        quic_crypto_frames(session, out, outLen, info->crypto, which, info->map[which], quic_ietf_gquic(version));

        // Decode the ServerHello once all of it has arrived, give up if it is more than is kept
        while (!info->serverDone && quic_crypto_have(info->map[which], info->crypto->len[which], info->spos + 4)) {
            const uint8_t *hs = info->crypto->buf[which] + info->spos;
            uint32_t       hsLen = 4 + ((hs[1] << 16) | (hs[2] << 8) | hs[3]);
            if (hs[0] != 0x02 || info->spos + hsLen > QUIC_CRYPTO_MAX) {
                info->serverDone = 1;
                break;
            }
            if (!quic_crypto_have(info->map[which], info->crypto->len[which], info->spos + hsLen))
                break;
            arkime_session_confirm_protocol(session, "quic");
            arkime_parsers_call_named_func(tls_process_server_hello_func, session, hs + 4, hsLen - 4, NULL);

            // A HelloRetryRequest is a ServerHello with a fixed random (the SHA-256 of
            // "HelloRetryRequest"), the ServerHello that names the group follows it
            if (hsLen >= 4 + 2 + 8 && memcmp(hs + 6, "\xcf\x21\xad\x74\xe5\x9a\x61\x11", 8) == 0)
                info->spos += hsLen;
            else
                info->serverDone = 1;
        }
        return 0;
    }

    outLen = quic_ietf_decrypt_initial(data, &bsb, packet_len, flags, version, did, dlen, FALSE, out, sizeof(out));
    if (outLen < 0)
        return 0;

    // The keys worked, so this is the client and the version is real
    if (!info->haveCid)
        quic_ietf_add_version(session, version);

    // and the connection ID the server's keys come from too
    if (dlen <= (int)sizeof(info->cid)) {
        memcpy(info->cid, did, dlen);
        info->cidLen = dlen;
        info->clientWhich = which;
        info->haveCid = 1;
    }

    // Q050 carries a QUIC crypto CHLO in its own framing instead of a TLS ClientHello
    if (version == 0x51303530) {
        arkime_session_add_protocol(session, "quic");
        const uint8_t *chlo = (const uint8_t *)arkime_memstr((const char *)out, outLen, "CHLO", 4);
        if (chlo) {
            BSB cbsb;
            BSB_INIT(cbsb, chlo, out + outLen - chlo);
            quic_chlo_parser(session, cbsb);
            return quic_ietf_hello_done(info);
        }
        return 0;
    }

    quic_crypto_frames(session, out, outLen, info->crypto, which, info->map[which], quic_ietf_gquic(version));

    // Decode the ClientHello once all of it has arrived, give up if it is more than is kept
    const uint8_t *cbuf = info->crypto->buf[which];
    if (quic_crypto_have(info->map[which], info->crypto->len[which], 4) && cbuf[0] == 0x01) {
        uint32_t hsLen = 4 + ((cbuf[1] << 16) | (cbuf[2] << 8) | cbuf[3]);
        if (hsLen > QUIC_CRYPTO_MAX)
            return quic_ietf_hello_done(info);
        if (quic_crypto_have(info->map[which], info->crypto->len[which], hsLen)) {
            arkime_parsers_call_named_func(tls_process_client_hello_func, session, cbuf, hsLen, NULL);
            return quic_ietf_hello_done(info);
        }
    }
    return 0;
}
/******************************************************************************/
LOCAL void quic_ietf_udp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
// This is the most obfuscated protocol ever
// Thank you wireshark/tshark/quicgo and other tools to verify (kind of) implementation

    // Some classifiers match a prefix of the version, only versions with known keys go on
    if (len < 5 || (data[0] & 0x80) == 0 || !quic_ietf_salt(((uint32_t)data[1] << 24) | ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 8) | data[4]))
        return;

    if (arkime_parsers_has_registered(session, quic_ietf_udp_parser))
        return;

    QUICIetfInfo_t *info = ARKIME_TYPE_ALLOC0(QUICIetfInfo_t);
    info->crypto = arkime_parser_buf_create2(2048, QUIC_CRYPTO_MAX);
    arkime_parsers_register(session, quic_ietf_udp_parser, info, quic_ietf_free);
}
/******************************************************************************/
// A long header packet with a reserved version (0x?a?a?a?a) makes the server answer with a
// Version Negotiation packet, clients and scanners send them to learn a server's versions.
// Initials have to be padded to 1200 bytes, which keeps other protocols out
LOCAL void quic_grease_udp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (len < 1200 || (data[1] & 0x0f) != 0x0a || (data[2] & 0x0f) != 0x0a || (data[3] & 0x0f) != 0x0a || (data[4] & 0x0f) != 0x0a)
        return;

    if (data[5] > 20 || data[6 + data[5]] > 20)
        return;

    arkime_session_add_protocol(session, "quic");
}
/******************************************************************************/
void arkime_parser_init()
{
    arkime_parsers_classifier_register_udp("quic", NULL, 1, (const uint8_t *)"Q05", 3, quic_5x_udp_classify);
    arkime_parsers_classifier_register_udp("quic", NULL, 1, (const uint8_t *)"Q04", 3, quic_4648_udp_classify);
    arkime_parsers_classifier_register_udp("quic", NULL, 9, (const uint8_t *)"Q04", 3, quic_2445_udp_classify);
    arkime_parsers_classifier_register_udp("quic", NULL, 9, (const uint8_t *)"Q03", 3, quic_2445_udp_classify);
    arkime_parsers_classifier_register_udp("quic", NULL, 9, (const uint8_t *)"Q02", 3, quic_2445_udp_classify);
    arkime_parsers_classifier_register_tcp("fbzero", NULL, 0, (const uint8_t *)"\x31QTV", 4, quic_fb_tcp_classify);
    arkime_parsers_classifier_register_udp("quic", NULL, 9, (const uint8_t *)"PRST", 4, quic_add);

    // IETF QUIC versions
    arkime_parsers_classifier_register_udp("quic", NULL, 1, (const uint8_t *)"\x00\x00\x00\x01", 4, quic_ietf_udp_classify);  // QUIC v1
    arkime_parsers_classifier_register_udp("quic", NULL, 1, (const uint8_t *)"\x6b\x33\x43\xcf", 4, quic_ietf_udp_classify);  // QUIC v2
    arkime_parsers_classifier_register_udp("quic", NULL, 1, (const uint8_t *)"\xff\x00\x00", 3, quic_ietf_udp_classify);      // drafts
    arkime_parsers_classifier_register_udp("quic", NULL, 1, (const uint8_t *)"\xfa\xce\xb0", 3, quic_ietf_udp_classify);      // Facebook mvfst
    arkime_parsers_classifier_register_udp("quic", NULL, 1, (const uint8_t *)"Q050", 4, quic_ietf_udp_classify);                // Google Q050
    arkime_parsers_classifier_register_udp("quic", NULL, 1, (const uint8_t *)"T05", 3, quic_ietf_udp_classify);                 // Google T050 and T051

    // Long header first bytes, for the reserved versions
    static uint8_t longHeader[64];
    for (int i = 0; i < 64; i++) {
        longHeader[i] = 0xc0 + i;
        arkime_parsers_classifier_register_udp("quic", NULL, 0, longHeader + i, 1, quic_grease_udp_classify);
    }

    hostField = arkime_field_define("quic", "lotermfield",
                                    "host.quic", "QUIC Hostname", "quic.host",
                                    "QUIC host header field",
                                    ARKIME_FIELD_TYPE_STR_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                    "category", "host",
                                    "aliases", "[\"quic.host\"]",
                                    (char *)NULL);

    arkime_field_define("quic", "lotextfield",
                        "host.quic.tokens", "Hostname Tokens", "quic.hostTokens",
                        "QUIC host tokens header field",
                        ARKIME_FIELD_TYPE_STR_GHASH,  ARKIME_FIELD_FLAG_FAKE,
                        "aliases", "[\"quic.host.tokens\"]",
                        (char *)NULL);

    uaField = arkime_field_define("quic", "termfield",
                                  "quic.user-agent", "User-Agent", "quic.useragent",
                                  "User-Agent",
                                  ARKIME_FIELD_TYPE_STR_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                  (char *)NULL);

    versionField = arkime_field_define("quic", "termfield",
                                       "quic.version", "Version", "quic.version",
                                       "QUIC Version",
                                       ARKIME_FIELD_TYPE_STR_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    tls_process_client_hello_func = arkime_parsers_get_named_func("tls_process_client_hello");
    tls_process_server_hello_func = arkime_parsers_get_named_func("tls_process_server_hello");
}
