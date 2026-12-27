/* Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#define OPENSSL_SUPPRESS_DEPRECATED
#include <openssl/sha.h>
#include "arkime.h"
#include "tls-cipher.h"
#include "openssl/objects.h"

// Real clients offer a few protocols
#define TLS_MAX_ALPN 64

extern ArkimeConfig_t        config;
LOCAL  int                   hostField;
LOCAL  int                   verField;
LOCAL  int                   cipherField;
LOCAL  int                   ja3Field;
LOCAL  int                   ja3sField;
LOCAL  int                   srcIdField;
LOCAL  int                   dstIdField;
LOCAL  int                   ja3StrField;
LOCAL  int                   ja3sStrField;
LOCAL  int                   ja4Field;
LOCAL  int                   ja4RawField;

LOCAL  gboolean              ja4Raw;


extern uint8_t    arkime_char_to_hexstr[256][3];

LOCAL int clientHelloEvent;
LOCAL int serverHelloEvent;
LOCAL uint32_t tls_process_client_hello_func;
LOCAL uint32_t tls_process_server_hello_func;
LOCAL int alpnField;
LOCAL int clientAlpnField;
LOCAL int groupField;
LOCAL int clientGroupField;
#define TLS_MAX_CLIENT_GROUPS 64
LOCAL int alertField;
LOCAL int handshakeField;
LOCAL uint32_t tls_process_server_certificate_func;
LOCAL uint32_t tls_process_client_certificate_func;
LOCAL uint32_t tls_process_single_certificate_func;

// ArkimeParserBuf_t version, what the server's side of the handshake had
#define TLS_HS_HELLO   0x01 // a ServerHello
#define TLS_HS_13      0x02 // it picked TLS 1.3
#define TLS_HS_RESUMED 0x04 // it took the client's TLS 1.3 session ticket
#define TLS_HS_FULL    0x08 // messages only a full handshake has, before TLS 1.3

/******************************************************************************/
// https://tools.ietf.org/html/draft-davidben-tls-grease-00
LOCAL int tls_is_grease_value(uint32_t val)
{
    if ((val & 0x0f) != 0x0a)
        return 0;

    if ((val & 0xff) != ((val >> 8) & 0xff))
        return 0;

    return 1;
}
/******************************************************************************/
LOCAL const char *tls_version_name(uint16_t ver, char *buf, int bufLen)
{
    switch (ver) {
    case 0x0002:
        return "SSLv2";
    case 0x0300:
        return "SSLv3";
    case 0x0301:
        return "TLSv1";
    case 0x0302:
        return "TLSv1.1";
    case 0x0303:
        return "TLSv1.2";
    case 0x0304:
        return "TLSv1.3";
    case 0x7f00 ... 0x7fff:
        snprintf(buf, bufLen, "TLSv1.3-draft-%02d", ver & 0xff);
        return buf;
    default:
        snprintf(buf, bufLen, "0x%04x", ver);
        return buf;
    }
}
/******************************************************************************/
LOCAL void tls_session_version(ArkimeSession_t *session, uint16_t ver)
{
    char str[100];
    arkime_field_string_add(verField, session, tls_version_name(ver, str, sizeof(str)), -1, TRUE);
}
/******************************************************************************/
LOCAL void tls_ja4_version(uint16_t ver, char vstr[3])
{
    switch (ver) {
    case 0x0002:
        memcpy(vstr, "s2", 3);
        break;
    case 0x0300:
        memcpy(vstr, "s3", 3);
        break;
    case 0x0301:
        memcpy(vstr, "10", 3);
        break;
    case 0x0302:
        memcpy(vstr, "11", 3);
        break;
    case 0x0303:
        memcpy(vstr, "12", 3);
        break;
    case 0x0304:
        memcpy(vstr, "13", 3);
        break;
    /*    case 0x7f00 ... 0x7fff:
            memcpy(vstr, "13", 3);
            break;*/
    default:
        memcpy(vstr, "00", 3);
        break;
    }
}
/******************************************************************************/
// The name of a key exchange group, unknown ones are formatted into buf. NULL for a GREASE value
LOCAL const char *tls_group_name(uint16_t group, char *buf, int bufLen)
{
    const char *name;

    switch (group) {
    case 0x01:
        name = "sect163k1";
        break;
    case 0x02:
        name = "sect163r1";
        break;
    case 0x03:
        name = "sect163r2";
        break;
    case 0x04:
        name = "sect193r1";
        break;
    case 0x05:
        name = "sect193r2";
        break;
    case 0x06:
        name = "sect233k1";
        break;
    case 0x07:
        name = "sect233r1";
        break;
    case 0x08:
        name = "sect239k1";
        break;
    case 0x09:
        name = "sect283k1";
        break;
    case 0x0a:
        name = "sect283r1";
        break;
    case 0x0b:
        name = "sect409k1";
        break;
    case 0x0c:
        name = "sect409r1";
        break;
    case 0x0d:
        name = "sect571k1";
        break;
    case 0x0e:
        name = "sect571r1";
        break;
    case 0x0f:
        name = "secp160k1";
        break;
    case 0x10:
        name = "secp160r1";
        break;
    case 0x11:
        name = "secp160r2";
        break;
    case 0x12:
        name = "secp192k1";
        break;
    case 0x13:
        name = "secp192r1";
        break;
    case 0x14:
        name = "secp224k1";
        break;
    case 0x15:
        name = "secp224r1";
        break;
    case 0x16:
        name = "secp256k1";
        break;
    case 0x17:
        name = "secp256r1";
        break;
    case 0x18:
        name = "secp384r1";
        break;
    case 0x19:
        name = "secp521r1";
        break;
    case 0x1a:
        name = "brainpoolP256r1";
        break;
    case 0x1b:
        name = "brainpoolP384r1";
        break;
    case 0x1c:
        name = "brainpoolP512r1";
        break;
    case 0x1d:
        name = "x25519";
        break;
    case 0x1e:
        name = "x448";
        break;
    case 0x1f:
        name = "brainpoolP256r1tls13";
        break;
    case 0x20:
        name = "brainpoolP384r1tls13";
        break;
    case 0x21:
        name = "brainpoolP512r1tls13";
        break;
    case 0x22:
        name = "GC256A";
        break;
    case 0x23:
        name = "GC256B";
        break;
    case 0x24:
        name = "GC256C";
        break;
    case 0x25:
        name = "GC256D";
        break;
    case 0x26:
        name = "GC512A";
        break;
    case 0x27:
        name = "GC512B";
        break;
    case 0x28:
        name = "GC512C";
        break;
    case 0x29:
        name = "curveSM2";
        break;
    case 0x2a:
        name = "bign-curve256v1";
        break;
    case 0x2b:
        name = "bign-curve384v1";
        break;
    case 0x2c:
        name = "bign-curve512v1";
        break;
    case 0x100:
        name = "ffdhe2048";
        break;
    case 0x101:
        name = "ffdhe3072";
        break;
    case 0x102:
        name = "ffdhe4096";
        break;
    case 0x103:
        name = "ffdhe6144";
        break;
    case 0x104:
        name = "ffdhe8192";
        break;
    case 0x200:
        name = "MLKEM512";
        break;
    case 0x201:
        name = "MLKEM768";
        break;
    case 0x202:
        name = "MLKEM1024";
        break;
    case 0x11e9:
        name = "SecP256r1MLKEM512";
        break;
    case 0x11ea:
        name = "MLKEM512X25519";
        break;
    case 0x11eb:
        name = "SecP256r1MLKEM768";
        break;
    case 0x11ec:
        name = "X25519MLKEM768";
        break;
    case 0x11ed:
        name = "SecP384r1MLKEM1024";
        break;
    case 0x11ee:
        name = "curveSM2MLKEM768";
        break;
    case 0x11ef:
        name = "MLKEM1024X448";
        break;
    case 0x6399:
        name = "X25519Kyber768Draft00";
        break;
    case 0x639a:
        name = "SecP256r1Kyber768Draft00";
        break;
    case 0xfe30:
        name = "X25519Kyber512Draft00";
        break;
    case 0xfe31:
        name = "X25519Kyber768Draft00"; // The id it had first
        break;
    case 0xff01:
        name = "arbitrary_explicit_prime_curves";
        break;
    case 0xff02:
        name = "arbitrary_explicit_char2_curves";
        break;
    default:
        if (tls_is_grease_value(group))
            return NULL;
        snprintf(buf, bufLen, "0x%04x", group);
        name = buf;
        break;
    }
    return name;
}
/******************************************************************************/
// The ARKIME_KEX_ value of a key exchange group, a private or experimental group is unknown
// instead of classical since it could well be post-quantum
LOCAL int tls_group_kex(uint16_t group)
{
    if (group >= 0x200 && group <= 0x202) // ML-KEM alone
        return ARKIME_KEX_PQC;
    if (group >= 0x11e9 && group <= 0x11ef) // ML-KEM with ECDHE
        return ARKIME_KEX_HYBRID;
    if (group == 0x6399 || group == 0x639a || group == 0xfe30 || group == 0xfe31) // The Kyber drafts
        return ARKIME_KEX_HYBRID;
    // The named curves, ffdhe and the explicit curves
    if ((group >= 0x01 && group <= 0x2c) || (group >= 0x100 && group <= 0x1ff) || group == 0xff01 || group == 0xff02)
        return ARKIME_KEX_CLASSICAL;
    return ARKIME_KEX_UNKNOWN;
}
/******************************************************************************/
// The group the server selected
LOCAL void tls_add_group(ArkimeSession_t *session, uint16_t group)
{
    char        buf[32];
    const char *name = tls_group_name(group, buf, sizeof(buf));

    if (!name)
        return;
    arkime_field_string_add(groupField, session, name, -1, TRUE);
    arkime_session_add_kex(session, tls_group_kex(group));
}
/******************************************************************************/
LOCAL const char *tls_alert_name(uint8_t desc)
{
    switch (desc) {
    case 0:
        return "close_notify";
    case 10:
        return "unexpected_message";
    case 20:
        return "bad_record_mac";
    case 21:
        return "decryption_failed";
    case 22:
        return "record_overflow";
    case 30:
        return "decompression_failure";
    case 40:
        return "handshake_failure";
    case 41:
        return "no_certificate";
    case 42:
        return "bad_certificate";
    case 43:
        return "unsupported_certificate";
    case 44:
        return "certificate_revoked";
    case 45:
        return "certificate_expired";
    case 46:
        return "certificate_unknown";
    case 47:
        return "illegal_parameter";
    case 48:
        return "unknown_ca";
    case 49:
        return "access_denied";
    case 50:
        return "decode_error";
    case 51:
        return "decrypt_error";
    case 60:
        return "export_restriction";
    case 70:
        return "protocol_version";
    case 71:
        return "insufficient_security";
    case 80:
        return "internal_error";
    case 86:
        return "inappropriate_fallback";
    case 90:
        return "user_canceled";
    case 100:
        return "no_renegotiation";
    case 109:
        return "missing_extension";
    case 110:
        return "unsupported_extension";
    case 111:
        return "certificate_unobtainable";
    case 112:
        return "unrecognized_name";
    case 113:
        return "bad_certificate_status_response";
    case 114:
        return "bad_certificate_hash_value";
    case 115:
        return "unknown_psk_identity";
    case 116:
        return "certificate_required";
    case 120:
        return "no_application_protocol";
    default:
        return NULL;
    }
}
/******************************************************************************/
// uw is the ArkimeParserBuf_t from tls_parser, other callers pass NULL
LOCAL uint32_t tls_process_server_hello(ArkimeSession_t *session, const uint8_t *data, int len, void *uw)
{
    ArkimeParserBuf_t *tls = uw;
    int                psk = FALSE;
    BSB bsb;
    BSB_INIT(bsb, data, len);

    uint16_t ver = 0;
    BSB_IMPORT_u16(bsb, ver);
    BSB_IMPORT_skip(bsb, 32);     // Random

    if (BSB_IS_ERROR(bsb))
        return -1;

    int  add12Later = FALSE;
    int  is13 = (ver >= 0x7f00 && ver <= 0x7fff); // The TLS 1.3 drafts
    uint16_t finalVer = ver;

    // If ver is 0x303 that means there should be an extended header with actual version
    if (ver != 0x0303)
        tls_session_version(session, ver);
    else
        add12Later = TRUE;

    /* Parse sessionid, only for SSLv3 - TLSv1.2 */
    if (ver >= 0x0300 && ver <= 0x0303) {
        int skiplen = 0;
        BSB_IMPORT_u08(bsb, skiplen);   // Session Id Length
        if (skiplen > 0 && BSB_REMAINING(bsb) > skiplen) {
            const uint8_t *ptr = BSB_WORK_PTR(bsb);
            char sessionId[513];
            for (int i = 0; i < skiplen; i++) {
                sessionId[i * 2] = arkime_char_to_hexstr[ptr[i]][0];
                sessionId[i * 2 + 1] = arkime_char_to_hexstr[ptr[i]][1];
            }
            sessionId[skiplen * 2] = 0;
            arkime_field_string_add(dstIdField, session, sessionId, skiplen * 2, TRUE);
        }
        BSB_IMPORT_skip(bsb, skiplen);  // Session Id
    }

    uint16_t cipher = 0;
    BSB_IMPORT_u16(bsb, cipher);

    /* Parse cipher */
    const char *cipherStr = ciphers[cipher >> 8][cipher & 0xff];
    if (cipherStr)
        arkime_field_string_add(cipherField, session, cipherStr, -1, TRUE);
    else {
        char str[100];
        snprintf(str, sizeof(str), "0x%04x", cipher);
        arkime_field_string_add(cipherField, session, str, 6, TRUE);
    }

    /* Thanks wireshark - No compression with TLS 1.3 before draft -22 */
    if (ver < 0x0700 || ver >= 0x7f16) {
        BSB_IMPORT_skip(bsb, 1);
    }


    char ja3[13000];
    BSB ja3bsb;
    char eja3[13000];
    BSB eja3bsb;

    BSB_INIT(ja3bsb, ja3, sizeof(ja3));
    BSB_INIT(eja3bsb, eja3, sizeof(eja3));

    if (BSB_REMAINING(bsb) > 2) {
        int etotlen = 0;
        BSB_IMPORT_u16(bsb, etotlen);  // Extensions Length

        etotlen = MIN(etotlen, BSB_REMAINING(bsb));

        BSB ebsb;
        BSB_IMPORT_bsb(bsb, ebsb, etotlen);

        while (BSB_REMAINING(ebsb) >= 4) {
            int etype = 0, elen = 0;

            BSB_IMPORT_u16(ebsb, etype);
            BSB_IMPORT_u16(ebsb, elen);

            BSB_EXPORT_sprintf(eja3bsb, "%d-", etype);

            if (elen > BSB_REMAINING(ebsb))
                break;

            if (etype == 0x29) // pre_shared_key, the server took the client's TLS 1.3 session ticket
                psk = TRUE;

            if (etype == 0x2b && elen == 2) { // etype 0x2b is supported version
                uint16_t supported_version = 0;
                BSB_IMPORT_u16(ebsb, supported_version);

                if (supported_version == 0x0304) {
                    tls_session_version(session, supported_version);
                    finalVer = supported_version;
                    add12Later = FALSE;
                }
                if (supported_version >= 0x0304)
                    is13 = TRUE;
                continue; // Already processed ebsb above
            }

            if (etype == 0x10) { // etype 0x10 is alpn
                BSB abs;
                BSB_IMPORT_bsb(ebsb, abs, elen);

                uint16_t llen = 0;
                BSB_IMPORT_u16(abs, llen);
                BSB_SHRINK_REMAINING(abs, llen);
                uint8_t alen = 0;
                BSB_IMPORT_u08(abs, alen);
                const uint8_t *astr = NULL;
                BSB_IMPORT_ptr(abs, astr, alen);
                if (alen > 0 && astr && !BSB_IS_ERROR(abs)) {
                    arkime_field_string_add(alpnField, session, (char *)astr, alen, TRUE);
                    if (alen == 2 && memcmp(astr, "h2", 2) == 0)
                        arkime_session_confirm_protocol(session, "http2");
                }
                continue; // Already processed ebsb above
            }

            if ((etype == 0x33 || etype == 0x28) && elen >= 4) { // key_share (0x28 in TLS 1.3 drafts), the server picks one group
                uint16_t group = 0;
                BSB_IMPORT_u16(ebsb, group);
                BSB_IMPORT_skip(ebsb, elen - 2);
                tls_add_group(session, group);
                continue; // Already processed ebsb above
            }

            BSB_IMPORT_skip(ebsb, elen);
        }
        if (BSB_LENGTH(eja3bsb) > 0)
            BSB_EXPORT_rewind(eja3bsb, 1); // Remove last -
    }

    if (add12Later)
        tls_session_version(session, 0x303);

    if (tls)
        tls->version |= TLS_HS_HELLO | (is13 ? TLS_HS_13 : 0) | (is13 && psk ? TLS_HS_RESUMED : 0);

    // Only TLS 1.3 has post-quantum groups, every earlier key exchange (and the one a resumed
    // session came from) is rsa, dhe or ecdhe. A TLS 1.3 server names its group in key_share
    if (!is13)
        arkime_session_add_kex(session, ARKIME_KEX_CLASSICAL);

    BSB_EXPORT_sprintf(ja3bsb, "%d,%d,%.*s", ver, cipher, (int)BSB_LENGTH(eja3bsb), eja3);

    if (BSB_NOT_ERROR(ja3bsb) && BSB_NOT_ERROR(eja3bsb)) {
        if (config.ja3Strings) {
            arkime_field_string_add(ja3sStrField, session, ja3, BSB_LENGTH(ja3bsb), TRUE);
        }

        gchar *md5 = g_compute_checksum_for_data(G_CHECKSUM_MD5, (guchar *)ja3, BSB_LENGTH(ja3bsb));
        if (config.debug > 1) {
            LOG("JA3s: %s => %s", ja3, md5);
        }
        if (!arkime_field_string_add(ja3sField, session, md5, 32, FALSE)) {
            g_free(md5);
        }
    }

    // After the JA3S is set, so a listener can read it
    if (ARKIME_EVENT_HAS_LISTENERS(serverHelloEvent)) {
        char vbuf[30], cbuf[10];
        const char *verStr = tls_version_name(finalVer, vbuf, sizeof(vbuf));
        if (!cipherStr) {
            snprintf(cbuf, sizeof(cbuf), "0x%04x", cipher);
            cipherStr = cbuf;
        }
        ARKIME_EVENT_FIRE(serverHelloEvent, session, ARKIME_EVENT_CSTR(verStr), ARKIME_EVENT_CSTR(cipherStr));
    }
    return 0;
}

/******************************************************************************/
/* @data the data inside the record layer
 * @len  the length of data inside record layer
 * @left set to the length of a message at the end that isn't all here, NULL to process what there is
 *       of it. The first message is always processed, tls_merge_records has already tried to finish it.
 * Returns 1 after the ServerHelloDone
 */
LOCAL int tls_process_server_handshake_record(ArkimeSession_t *session, ArkimeParserBuf_t *tls, const uint8_t *data, int len, int *left)
{
    BSB rbsb;

    BSB_INIT(rbsb, data, len);

    while (BSB_REMAINING(rbsb) >= 4) {
        const uint8_t *hdata = BSB_WORK_PTR(rbsb);
        int hlen = (hdata[1] << 16 | hdata[2] << 8 | hdata[3]) + 4;
        if (hlen > BSB_REMAINING(rbsb)) {
            if (left && hdata != data)
                break;
            hlen = BSB_REMAINING(rbsb);
        }

        // Certificate, ServerKeyExchange and ServerHelloDone are never in a resumed handshake
        if (hdata[0] == 11 || hdata[0] == 12 || hdata[0] == 14)
            tls->version |= TLS_HS_FULL;

        switch (hdata[0]) {
        case 2:
            // version(2) random(32)
            if (hlen >= 4 + 34)
                arkime_session_confirm_protocol(session, "tls");
            arkime_parsers_call_named_func(tls_process_server_hello_func, session, hdata + 4, hlen - 4, tls);
            break;
        case 11:
            arkime_parsers_call_named_func(tls_process_server_certificate_func, session, hdata + 4, hlen - 4, NULL);
            break;
        case 12: {
            // ServerKeyExchange, for ECDHE it starts with curve_type named_curve(3), the group and the point length.
            // A DHE message starts with the prime length, a 0x03xx byte prime needs a far longer message and
            // its first byte has the high bit set, while an EC point is at most 133 bytes
            uint32_t declared = hdata[1] << 16 | hdata[2] << 8 | hdata[3];
            if (hlen >= 8 && hdata[4] == 3 &&
                (declared < (uint32_t)(2 + (hdata[4] << 8 | hdata[5]) + 6) || hdata[7] < 0x80))
                tls_add_group(session, hdata[5] << 8 | hdata[6]);
            break;
        }
        case 14:
            return 1;
        }

        BSB_IMPORT_skip(rbsb, hlen);
    }

    if (left && BSB_WORK_PTR(rbsb) != data)
        *left = BSB_REMAINING(rbsb);
    return 0;
}
/******************************************************************************/
// Comparison function for qsort
LOCAL int compare_uint16_t(const void *a, const void *b)
{
    return (*(const uint16_t *)a < * (const uint16_t *)b ? -1 : * (const uint16_t *)a > *(const uint16_t *)b);
}
/******************************************************************************/
LOCAL void tls_2digit_to_string(int val, char *str)
{
    if (val >= 99) {
        str[0] = '9';
        str[1] = '9';
        return;
    }
    str[0] = (val / 10) + '0';
    str[1] = (val % 10) + '0';
}
/******************************************************************************/
LOCAL void tls_alpn_to_ja4alpn(const uint8_t *alpn, int len, uint8_t *ja4alpn)
{
    if (len == 0)
        return;

    len--;  // len now the offset of last byte, which could be 0
    if (isalnum(alpn[0]) && isalnum(alpn[len])) {
        ja4alpn[0] = alpn[0];
        ja4alpn[1] = alpn[len];
    } else {
        ja4alpn[0] = arkime_char_to_hexstr[alpn[0]][0];
        ja4alpn[1] = arkime_char_to_hexstr[alpn[len]][1];
    }
}
/******************************************************************************/
LOCAL uint32_t tls_process_client_hello_data(ArkimeSession_t *session, const uint8_t *data, int len, void UNUSED(*uw))
{
#define JA4_MAX_CIPHERS 500

    if (len < 7)
        return -1;

    char ja3[13000];
    BSB ja3bsb;
    char ecfja3[1024];
    BSB ecfja3bsb;
    char eja3[13000];
    BSB eja3bsb;
    char ecja3[13000];
    BSB ecja3bsb;

    char     ja4HasSNI = 'i';
    const char *sniStr = "";
    int      sniLen = 0;
    uint16_t ja4Ciphers[JA4_MAX_CIPHERS];
    uint16_t ja4NumCiphers = 0;
    uint16_t ja4NumExtensions = 0;
    uint16_t ja4Extensions[256];
    uint16_t ja4NumExtensionsSome = 0;
    uint16_t ja4NumAlgos = 0;
    uint16_t ja4Algos[256];
    uint8_t  ja4ALPN[2] = {'0', '0'};
    int      kexOffer = 0;
    int      numGroups = 0;

    BSB_INIT(ja3bsb, ja3, sizeof(ja3));
    BSB_INIT(ecja3bsb, ecja3, sizeof(ecja3));
    BSB_INIT(ecfja3bsb, ecfja3, sizeof(ecfja3));
    BSB_INIT(eja3bsb, eja3, sizeof(eja3));

    BSB pbsb;
    BSB_INIT(pbsb, data, len);

    uint8_t *pdata = BSB_WORK_PTR(pbsb);
    int      plen = MIN(BSB_REMAINING(pbsb) - 4, pdata[2] << 8 | pdata[3]);

    uint16_t ver = 0;
    BSB_IMPORT_skip(pbsb, 4); // type + len
    BSB_IMPORT_u16(pbsb, ver);

    BSB_EXPORT_sprintf(ja3bsb, "%d,", ver);


    BSB cbsb;
    BSB_INIT(cbsb, pdata + 6, plen - 2); // The - 4 for plen is done above, confusing

    if (BSB_REMAINING(cbsb) > 32) {
        BSB_IMPORT_skip(cbsb, 32);     // Random

        int skiplen = 0;
        BSB_IMPORT_u08(cbsb, skiplen);   // Session Id Length
        if (skiplen > 0 && BSB_REMAINING(cbsb) > skiplen) {
            const uint8_t *ptr = BSB_WORK_PTR(cbsb);
            char sessionId[513];
            for (int i = 0; i < skiplen; i++) {
                sessionId[i * 2] = arkime_char_to_hexstr[ptr[i]][0];
                sessionId[i * 2 + 1] = arkime_char_to_hexstr[ptr[i]][1];
            }
            sessionId[skiplen * 2] = 0;
            arkime_field_string_add(srcIdField, session, sessionId, skiplen * 2, TRUE);
        }
        BSB_IMPORT_skip(cbsb, skiplen);  // Session Id

        BSB_IMPORT_u16(cbsb, skiplen);   // Cipher Suites Length
        while (BSB_NOT_ERROR(cbsb) && skiplen >= 2) {
            uint16_t c = 0;
            BSB_IMPORT_u16(cbsb, c);
            if (!tls_is_grease_value(c)) {
                BSB_EXPORT_sprintf(ja3bsb, "%d-", c);
                if (ja4NumCiphers < JA4_MAX_CIPHERS) {
                    ja4Ciphers[ja4NumCiphers] = c;
                    ja4NumCiphers++;
                }
            }
            skiplen -= 2;
        }
        BSB_IMPORT_skip(cbsb, skiplen);  // Odd declared length leaves a trailing byte
        BSB_EXPORT_rewind(ja3bsb, 1); // Remove last -
        BSB_EXPORT_u08(ja3bsb, ',');

        BSB_IMPORT_u08(cbsb, skiplen);   // Compression Length
        BSB_IMPORT_skip(cbsb, skiplen);  // Compressions

        if (BSB_REMAINING(cbsb) >= 6) {
            int etotlen = 0;
            BSB_IMPORT_u16(cbsb, etotlen);  // Extensions Length

            etotlen = MIN(etotlen, BSB_REMAINING(cbsb));

            BSB ebsb;
            BSB_IMPORT_bsb(cbsb, ebsb, etotlen);

            while (BSB_REMAINING(ebsb) >= 4) {
                uint16_t etype = 0, elen = 0;

                BSB_IMPORT_u16(ebsb, etype);
                BSB_IMPORT_u16(ebsb, elen);

                if (tls_is_grease_value(etype)) {
                    BSB_IMPORT_skip(ebsb, elen);
                    continue;
                }

                ja4NumExtensions++;
                if (ja4NumExtensionsSome < ARRAY_LEN(ja4Extensions)) {
                    ja4Extensions[ja4NumExtensionsSome] = etype;
                    ja4NumExtensionsSome++;
                }

                BSB_EXPORT_sprintf(eja3bsb, "%d-", etype);

                if (elen > BSB_REMAINING(ebsb))
                    break;


                if (etype == 0) { // SNI
                    if (ja4NumExtensionsSome > 0)
                        ja4NumExtensionsSome--;
                    BSB bsb;
                    BSB_IMPORT_bsb(ebsb, bsb, elen);

                    int sni = 0;
                    BSB_IMPORT_u16(bsb, sni); // list len
                    if (sni != BSB_REMAINING(bsb))
                        continue;

                    BSB_IMPORT_u08(bsb, sni); // type
                    if (sni != 0)
                        continue;

                    BSB_IMPORT_u16(bsb, sni); // len
                    if (sni != BSB_REMAINING(bsb))
                        continue;

                    arkime_field_string_add(hostField, session, (char *)BSB_WORK_PTR(bsb), sni, TRUE);
                    sniStr = (const char *)BSB_WORK_PTR(bsb);
                    sniLen = sni;
                    ja4HasSNI = 'd';
                } else if (etype == 0x000a) { // Elliptic Curves
                    BSB bsb;
                    BSB_IMPORT_bsb(ebsb, bsb, elen);

                    uint16_t llen = 0;
                    BSB_IMPORT_u16(bsb, llen); // list len
                    BSB_SHRINK_REMAINING(bsb, llen);
                    while (BSB_REMAINING(bsb) >= 2) {
                        uint16_t c = 0;
                        BSB_IMPORT_u16(bsb, c);
                        if (!tls_is_grease_value(c)) {
                            BSB_EXPORT_sprintf(ecja3bsb, "%d-", c);

                            // Every group is classified, a hello with an absurd number only has the first ones saved
                            if (numGroups++ < TLS_MAX_CLIENT_GROUPS) {
                                char        gbuf[32];
                                const char *gname = tls_group_name(c, gbuf, sizeof(gbuf));
                                arkime_field_string_add(clientGroupField, session, gname, -1, TRUE);
                            }
                            kexOffer |= tls_group_kex(c);
                        }
                    }
                    if (BSB_LENGTH(ecja3bsb) > 0)
                        BSB_EXPORT_rewind(ecja3bsb, 1); // Remove last -
                } else if (etype == 0x000b) { // Elliptic Curves point formats
                    BSB bsb;
                    BSB_IMPORT_bsb(ebsb, bsb, elen);

                    uint16_t llen = 0;
                    BSB_IMPORT_u08(bsb, llen); // list len
                    BSB_SHRINK_REMAINING(bsb, llen);
                    while (BSB_REMAINING(bsb) >= 1) {
                        uint8_t c = 0;
                        BSB_IMPORT_u08(bsb, c);
                        BSB_EXPORT_sprintf(ecfja3bsb, "%d-", c);
                    }
                    if (BSB_LENGTH(ecfja3bsb) > 0)
                        BSB_EXPORT_rewind(ecfja3bsb, 1); // Remove last -
                } else if (etype == 0x000d) { // Signature Algorithms
                    BSB bsb;
                    BSB_IMPORT_bsb(ebsb, bsb, elen);

                    uint16_t llen = 0;
                    BSB_IMPORT_u16(bsb, llen); // list len
                    BSB_SHRINK_REMAINING(bsb, llen);
                    while (BSB_REMAINING(bsb) >= 2) {
                        uint16_t a = 0;
                        BSB_IMPORT_u16(bsb, a);
                        if (!tls_is_grease_value(a) && ja4NumAlgos < ARRAY_LEN(ja4Algos))
                            ja4Algos[ja4NumAlgos++] = a;
                    }
                } else if (etype == 0x10) { // ALPN
                    if (ja4NumExtensionsSome > 0)
                        ja4NumExtensionsSome--;
                    BSB bsb;
                    BSB_IMPORT_bsb(ebsb, bsb, elen);

                    uint16_t llen = 0;
                    BSB_IMPORT_u16(bsb, llen);  // list len
                    BSB_SHRINK_REMAINING(bsb, llen);
                    gboolean first = TRUE;
                    for (int numAlpn = 0; numAlpn < TLS_MAX_ALPN && BSB_REMAINING(bsb) >= 2; numAlpn++) {
                        uint8_t alen = 0;
                        BSB_IMPORT_u08(bsb, alen);  // len
                        const uint8_t *astr = NULL;
                        BSB_IMPORT_ptr(bsb, astr, alen);
                        if (alen == 0 || !astr || BSB_IS_ERROR(bsb))
                            break;
                        if (first)
                            tls_alpn_to_ja4alpn(astr, alen, ja4ALPN);
                        first = FALSE;
                        arkime_field_string_add(clientAlpnField, session, (char *)astr, alen, TRUE);
                    }
                } else if (etype == 0x2b) { // etype 0x2b is supported version
                    BSB bsb;
                    BSB_IMPORT_bsb(ebsb, bsb, elen);

                    uint16_t llen = 0;
                    BSB_IMPORT_u08(bsb, llen); // list len
                    BSB_SHRINK_REMAINING(bsb, llen);
                    while (BSB_REMAINING(bsb) >= 2) {
                        uint16_t supported_version = 0;
                        BSB_IMPORT_u16(bsb, supported_version);
                        if (!tls_is_grease_value(supported_version)) {
                            ver = MAX(supported_version, ver);
                        }
                    }
                } else if (etype == 0xffce) { // esni
                    arkime_session_add_tag(session, "tls:has_esni");
                    BSB_IMPORT_skip(ebsb, elen);
                } else if (etype == 0xfe0d) { // encrypted_client_hello
                    arkime_session_add_tag(session, "tls:has_ech");
                    BSB_IMPORT_skip(ebsb, elen);
                } else {
                    BSB_IMPORT_skip(ebsb, elen);
                }
            }
            if (BSB_LENGTH(eja3bsb) > 0)
                BSB_EXPORT_rewind(eja3bsb, 1); // Remove last -
        }
    }

    // A client that lists no groups can still only do rsa or dhe
    if (numGroups == 0)
        kexOffer = ARKIME_KEX_CLASSICAL;
    arkime_session_add_kex_offer(session, kexOffer);

    if (BSB_LENGTH(ja3bsb) > 0 && BSB_NOT_ERROR(ja3bsb) && BSB_NOT_ERROR(ecja3bsb) && BSB_NOT_ERROR(eja3bsb) && BSB_NOT_ERROR(ecfja3bsb)) {
        BSB_EXPORT_sprintf(ja3bsb, "%.*s,%.*s,%.*s", (int)BSB_LENGTH(eja3bsb), eja3, (int)BSB_LENGTH(ecja3bsb), ecja3, (int)BSB_LENGTH(ecfja3bsb), ecfja3);

        if (config.ja3Strings) {
            arkime_field_string_add(ja3StrField, session, ja3, BSB_LENGTH(ja3bsb), TRUE);
        }

        gchar *md5 = g_compute_checksum_for_data(G_CHECKSUM_MD5, (guchar *)ja3, BSB_LENGTH(ja3bsb));

        if (config.debug > 1) {
            LOG("JA3: %s => %s", ja3, md5);
        }
        if (!arkime_field_string_add(ja3Field, session, md5, 32, FALSE)) {
            g_free(md5);
        }
    }

    char vstr[3];
    tls_ja4_version(ver, vstr);

    char ja4_r[4096];
    BSB ja4_rbsb;
    BSB_INIT(ja4_rbsb, ja4_r, sizeof(ja4_r));

    char ja4[37];
    ja4[36] = 0;
    ja4[0] = (session->ipProtocol == IPPROTO_TCP) ? 't' : 'q';
    ja4[1] = vstr[0];
    ja4[2] = vstr[1];
    ja4[3] = ja4HasSNI;
    tls_2digit_to_string(ja4NumCiphers, ja4 + 4);
    tls_2digit_to_string(ja4NumExtensions, ja4 + 6);
    ja4[8] = ja4ALPN[0];
    ja4[9] = ja4ALPN[1];
    ja4[10] = '_';

    BSB_EXPORT_ptr(ja4_rbsb, ja4, 11);

    // Sized for the larger of the cipher leg and the extensions+algos leg
    char tmpBuf[5 * ARRAY_LEN(ja4Extensions) + 1 + 5 * ARRAY_LEN(ja4Algos) + 5 * JA4_MAX_CIPHERS];
    BSB tmpBSB;

    // Sort ciphers, convert to hex, first 12 bytes of sha256
    qsort(ja4Ciphers, ja4NumCiphers, 2, compare_uint16_t);
    BSB_INIT(tmpBSB, tmpBuf, sizeof(tmpBuf));
    for (int i = 0; i < ja4NumCiphers; i++) {
        BSB_EXPORT_sprintf(tmpBSB, "%04x,", ja4Ciphers[i]);
    }
    if (ja4NumCiphers > 0) {
        BSB_EXPORT_rewind(tmpBSB, 1); // Remove last ,
        BSB_EXPORT_ptr(ja4_rbsb, tmpBuf, BSB_LENGTH(tmpBSB));
    }

    BSB_EXPORT_u08(ja4_rbsb, '_');

    uint8_t digest[SHA256_DIGEST_LENGTH];
    char    hex[SHA256_DIGEST_LENGTH * 2 + 1];

    if (BSB_LENGTH(tmpBSB) > 0) {
        SHA256((uint8_t *)tmpBuf, BSB_LENGTH(tmpBSB), digest);
        arkime_sprint_hex_string(hex, digest, 6);
        memcpy(ja4 + 11, hex, 12);
    } else {
        memcpy(ja4 + 11, "000000000000", 12);
    }

    ja4[23] = '_';

    // Sort the extensions, convert to hex, add unsorted Algos, first 12 bytes of sha256
    qsort(ja4Extensions, ja4NumExtensionsSome, 2, compare_uint16_t);
    BSB_INIT(tmpBSB, tmpBuf, sizeof(tmpBuf));
    for (int i = 0; i < ja4NumExtensionsSome; i++) {
        BSB_EXPORT_sprintf(tmpBSB, "%04x,", ja4Extensions[i]);
    }
    if (ja4NumExtensionsSome > 0) {
        BSB_EXPORT_rewind(tmpBSB, 1); // Remove last ,
    }
    if (ja4NumAlgos > 0) {
        BSB_EXPORT_u08(tmpBSB, '_');
        for (int i = 0; i < ja4NumAlgos; i++) {
            BSB_EXPORT_sprintf(tmpBSB, "%04x,", ja4Algos[i]);
        }
        BSB_EXPORT_rewind(tmpBSB, 1); // Remove last ,
    }

    BSB_EXPORT_ptr(ja4_rbsb, tmpBuf, BSB_LENGTH(tmpBSB));
    BSB_EXPORT_u08(ja4_rbsb, 0);

    if (BSB_LENGTH(tmpBSB) > 0) {
        SHA256((uint8_t *)tmpBuf, BSB_LENGTH(tmpBSB), digest);
        arkime_sprint_hex_string(hex, digest, 6);
        memcpy(ja4 + 24, hex, 12);
    } else {
        memcpy(ja4 + 24, "000000000000", 12);
    }

    // Add the field
    arkime_field_string_add(ja4Field, session, ja4, 36, TRUE);

    ARKIME_EVENT_FIRE(clientHelloEvent, session, ARKIME_EVENT_STR(sniStr, sniLen), ARKIME_EVENT_STR(ja4, 36));
    if (ja4Raw && BSB_NOT_ERROR(ja4_rbsb)) {
        arkime_field_string_add(ja4RawField, session, ja4_r, BSB_LENGTH(ja4_rbsb) - 1, TRUE);
    }

    return 0;
}
/******************************************************************************/
LOCAL void tls_process_client(ArkimeSession_t *session, const uint8_t *data, int len)
{
    BSB sslbsb;

    BSB_INIT(sslbsb, data, len);

    if (BSB_REMAINING(sslbsb) > 5) {
        const uint8_t *ssldata = BSB_WORK_PTR(sslbsb);
        int            ssllen = MIN(BSB_REMAINING(sslbsb) - 5, ssldata[3] << 8 | ssldata[4]);

        arkime_parsers_call_named_func(tls_process_client_hello_func, session, ssldata + 5, ssllen, NULL);
    }
}

/******************************************************************************/
// The SNI of a ClientHello record, for the second ClientHello after a HelloRetryRequest,
// where nothing else is decoded so JA3 and JA4 stay those of the first one
LOCAL void tls_process_client_sni(ArkimeSession_t *session, const uint8_t *data, int len)
{
    BSB bsb;
    BSB_INIT(bsb, data, len);

    // record header(5), handshake type(1) length(3), version(2), random(32)
    BSB_IMPORT_skip(bsb, 5 + 4 + 2 + 32);

    int skiplen = 0;
    BSB_IMPORT_u08(bsb, skiplen);   // Session Id
    BSB_IMPORT_skip(bsb, skiplen);
    BSB_IMPORT_u16(bsb, skiplen);   // Cipher Suites
    BSB_IMPORT_skip(bsb, skiplen);
    BSB_IMPORT_u08(bsb, skiplen);   // Compressions
    BSB_IMPORT_skip(bsb, skiplen);

    int etotlen = 0;
    BSB_IMPORT_u16(bsb, etotlen);   // Extensions
    if (BSB_IS_ERROR(bsb))
        return;

    BSB ebsb;
    BSB_IMPORT_bsb(bsb, ebsb, MIN(etotlen, BSB_REMAINING(bsb)));

    while (BSB_REMAINING(ebsb) >= 4) {
        uint16_t etype = 0, elen = 0;
        BSB_IMPORT_u16(ebsb, etype);
        BSB_IMPORT_u16(ebsb, elen);
        if (elen > BSB_REMAINING(ebsb))
            return;

        if (etype != 0) {
            BSB_IMPORT_skip(ebsb, elen);
            continue;
        }

        BSB nbsb;
        BSB_IMPORT_bsb(ebsb, nbsb, elen);

        int sni = 0;
        BSB_IMPORT_u16(nbsb, sni); // list len
        if (sni != BSB_REMAINING(nbsb))
            return;

        BSB_IMPORT_u08(nbsb, sni); // type
        if (sni != 0)
            return;

        BSB_IMPORT_u16(nbsb, sni); // len
        if (sni != BSB_REMAINING(nbsb))
            return;

        arkime_field_string_add(hostField, session, (char *)BSB_WORK_PTR(nbsb), sni, TRUE);
        return;
    }
}

/******************************************************************************/
// Most records joined into one handshake message
#define TLS_MAX_MERGE 2048
// The first handshake message of a record can be longer than the record and continue in the
// following records, even its type and length. Once they have all arrived join their payloads
// onto the first record. With final no more data is coming, join the whole records that arrived.
// Returns the length of the record to process, 0 if more data is needed
LOCAL int tls_merge_records(ArkimeSession_t *session, ArkimeParserBuf_t *tls, int which, int need, gboolean final)
{
    uint8_t *buf = tls->buf[which];

    if (need < 6)
        return need;

    uint8_t header[4]; // type and length of the message
    int     headerLen = MIN(need - 5, 4);
    memcpy(header, buf + 5, headerLen);

    int hsLen = 4;    // length of the message, only its header until that has all been seen
    int total = need; // length of the joined record
    int end = need;   // end of the records being joined
    int cnt;
    for (cnt = 0; cnt < TLS_MAX_MERGE; cnt++) {
        if (headerLen == 4) {
            hsLen = ((header[1] << 16) | (header[2] << 8) | header[3]) + 4;
            if (hsLen + 5 > tls->bufMax)
                return need;
        }
        if (headerLen == 4 && hsLen <= total - 5)
            break;

        if (tls->len[which] < end + 5) {
            if (final)
                break;
            return 0;
        }

        if (buf[end] != 0x16 || buf[end + 1] != 0x03 || buf[end + 2] > 0x03)
            break;

        const int recLen = (buf[end + 3] << 8) | buf[end + 4];
        if (total + recLen > tls->bufMax)
            break;

        if (tls->len[which] < end + 5 + recLen) {
            if (final)
                break;
            return 0;
        }

        if (headerLen < 4) {
            const int l = MIN(4 - headerLen, recLen);
            memcpy(header + headerLen, buf + end + 5, l);
            headerLen += l;
        }
        total += recLen;
        end += 5 + recLen;
    }

    if (cnt == 0)
        return need;

    if (cnt == TLS_MAX_MERGE && (headerLen < 4 || hsLen > total - 5))
        arkime_session_add_tag(session, "tls:too-many-records");

    // Slide each payload down over the record headers in front of it
    int dst = need;
    int src = need;
    for (int i = 0; i < cnt; i++) {
        const int recLen = (buf[src + 3] << 8) | buf[src + 4];
        memmove(buf + dst, buf + src + 5, recLen);
        dst += recLen;
        src += 5 + recLen;
    }
    buf[3] = (total - 5) >> 8;
    buf[4] = (total - 5) & 0xff;

    // Then move the joined record up against what follows, so the rest of the buffer stays put
    const int gap = end - total;
    memmove(buf + gap, buf, total);
    arkime_parser_buf_del(tls, which, gap);
    return total;
}
/******************************************************************************/
// ArkimeParserBuf_t flags
#define TLS_FLAG_DONE(which)      (0x01 << (which)) // nothing more to look at on this side
#define TLS_FLAG_ENCRYPTED(which) (0x04 << (which)) // this side has switched to encrypted records
#define TLS_FLAG_HRR              0x10              // server sent a TLS 1.3 HelloRetryRequest
#define TLS_FLAG_WATCH(which)     (0x20 << (which)) // done decoding this side, only watching for encrypted
#define TLS_FLAG_HRR_HELLO        0x80              // server sent the ServerHello that follows its HelloRetryRequest

// The server is the other side of a ClientHello, or the side that sent a ServerHello unless the TCP
// handshake says it is the client. Without a hello it is the session's server side.
#define TLS_SERVER_WHICH(session, clientHello, serverHello, which) \
    ((clientHello) ? ((which) + 1) % 2 : ((serverHello) && ARKIME_SESSION_CAN_REPLY(session, which, 0)) ? (which) : 1)

// SHA-256 of "HelloRetryRequest", the ServerHello random that marks a HelloRetryRequest
LOCAL const uint8_t tlsHrrRandom[32] = {
    0xcf, 0x21, 0xad, 0x74, 0xe5, 0x9a, 0x61, 0x11, 0xbe, 0x1d, 0x8c, 0x02, 0x1e, 0x65, 0xb8, 0x91,
    0xc2, 0xa2, 0x11, 0x16, 0x7a, 0xbb, 0x8c, 0x5e, 0x07, 0x9e, 0x09, 0xe2, 0xc8, 0xa8, 0x33, 0x9c
};

/******************************************************************************/
// This side has nothing more in the clear, it sent a ChangeCipherSpec or application data
// record. Once both sides have, the session is encrypted.
LOCAL void tls_side_encrypted(ArkimeSession_t *session, ArkimeParserBuf_t *tls, int which)
{
    tls->flags |= TLS_FLAG_ENCRYPTED(which);
    if ((tls->flags & (TLS_FLAG_ENCRYPTED(0) | TLS_FLAG_ENCRYPTED(1))) == (TLS_FLAG_ENCRYPTED(0) | TLS_FLAG_ENCRYPTED(1))) {
        arkime_session_add_encrypted(session, "tls");

        // Before TLS 1.3 a server that resumes goes from its ServerHello straight to ChangeCipherSpec,
        // whether the client used a session id or a ticket
        if (tls->version & TLS_HS_HELLO) {
            const gboolean resumed = (tls->version & TLS_HS_13) ? (tls->version & TLS_HS_RESUMED) != 0 : (tls->version & TLS_HS_FULL) == 0;
            arkime_field_string_add(handshakeField, session, resumed ? "resumed" : "full", -1, TRUE);
        }
    }
}
/******************************************************************************/
// SSLv2 cipher kinds are 3 bytes, named as Wireshark names them
LOCAL void tls_sslv2_add_cipher(ArkimeSession_t *session, const uint8_t *kind)
{
    const char *name = NULL;

    switch (kind[0] << 16 | kind[1] << 8 | kind[2]) {
    case 0x010080:
        name = "SSL2_RC4_128_WITH_MD5";
        break;
    case 0x020080:
        name = "SSL2_RC4_128_EXPORT40_WITH_MD5";
        break;
    case 0x030080:
        name = "SSL2_RC2_128_CBC_WITH_MD5";
        break;
    case 0x040080:
        name = "SSL2_RC2_128_CBC_EXPORT40_WITH_MD5";
        break;
    case 0x050080:
        name = "SSL2_IDEA_128_CBC_WITH_MD5";
        break;
    case 0x060040:
        name = "SSL2_DES_64_CBC_WITH_MD5";
        break;
    case 0x0700c0:
        name = "SSL2_DES_192_EDE3_CBC_WITH_MD5";
        break;
    case 0x080080:
        name = "SSL2_RC4_64_WITH_MD5";
        break;
    }

    if (name) {
        arkime_field_string_add(cipherField, session, name, -1, TRUE);
    } else {
        char str[16];
        snprintf(str, sizeof(str), "0x%02x%02x%02x", kind[0], kind[1], kind[2]);
        arkime_field_string_add(cipherField, session, str, 8, TRUE);
    }
}
/******************************************************************************/
/* An SSLv2 record has a 2 byte header, the high bit set and a 15 bit length,
 * and the messages sent in the clear are
 *   ClientHello     type 1, version(2), cipher specs length(2), session id length(2),
 *                   challenge length(2), cipher specs, session id, challenge
 *   ClientMasterKey type 2, cipher kind(3), ...
 *   ServerHello     type 4, session id hit(1), certificate type(1), version(2),
 *                   certificate length(2), cipher specs length(2), connection id length(2),
 *                   certificate, cipher specs, connection id
 * A client that also speaks SSLv3 or TLS can send its ClientHello in this format,
 * then the rest of the handshake uses normal records.
 */
LOCAL void tls_sslv2_record(ArkimeSession_t *session, const uint8_t *msg, int len, gboolean serverHello, gboolean isServer)
{
    switch (msg[0]) {
    case 1:
        arkime_session_add_protocol(session, "tls");
        break;
    case 2:
        // The client picks the cipher, it only counts from the ones a ServerHello offered
        if (len >= 4 && serverHello)
            tls_sslv2_add_cipher(session, msg + 1);
        break;
    case 4:
        // A client can send a ServerHello too, only the server's confirms
        if (isServer)
            arkime_session_confirm_protocol(session, "tls");
        else
            arkime_session_add_protocol(session, "tls");
        if (len >= 11) {
            tls_session_version(session, msg[3] << 8 | msg[4]);

            // Certificate type 1 is a single X.509 certificate
            const int certLen = msg[5] << 8 | msg[6];
            if (isServer && msg[2] == 1 && certLen > 0 && 11 + certLen <= len)
                arkime_parsers_call_named_func(tls_process_single_certificate_func, session, msg + 11, certLen, NULL);
        }
        break;
    }
}
/******************************************************************************/
// Whether data starts an SSLv2 record holding a ClientHello (type 1) or ServerHello (type 4)
// whose lengths add up to the record. Only the headers are looked at, 11 bytes of a
// ClientHello and 13 of a ServerHello
LOCAL gboolean tls_sslv2_hello_ok(const uint8_t *data, int len)
{
    if (len < 11 || !(data[0] & 0x80))
        return FALSE;

    const int recordLen = ((data[0] & 0x7f) << 8) | data[1];

    if (data[2] == 1) {
        // Cipher specs are 3 bytes each, the session id is empty or 16 bytes, the challenge 16 to 32
        const int specsLen = data[5] << 8 | data[6];
        const int idLen = data[7] << 8 | data[8];
        const int challengeLen = data[9] << 8 | data[10];
        return specsLen != 0 && specsLen % 3 == 0 && (idLen == 0 || idLen == 16) && challengeLen >= 16 && challengeLen <= 32 &&
               recordLen == 9 + specsLen + idLen + challengeLen;
    }

    if (data[2] == 4 && len >= 13) {
        // The connection id is 16 to 32 bytes
        const int certLen = data[7] << 8 | data[8];
        const int specsLen = data[9] << 8 | data[10];
        const int idLen = data[11] << 8 | data[12];
        return specsLen % 3 == 0 && idLen >= 16 && idLen <= 32 && recordLen == 11 + certLen + specsLen + idLen;
    }

    return FALSE;
}
/******************************************************************************/
// ArkimeParserBuf_t state of each side, an SSLv2 record is only looked for where one can be
#define TLS_STATE_START   0 // nothing read yet, a side can start with an SSLv2 hello
#define TLS_STATE_SSLV2   1 // sent an SSLv2 ClientHello, a ClientMasterKey can follow
#define TLS_STATE_RECORDS 2 // reading TLS records
#define TLS_STATE_CLIENT  3 // reading TLS records, sent a ClientHello
#define TLS_STATE_SERVER  4 // reading TLS records, sent a ServerHello as the server

/******************************************************************************/
// This side sent a ClientHello. The first one decides, whatever a ServerHello before it said.
LOCAL void tls_set_client(ArkimeParserBuf_t *tls, int which, int state)
{
    const int other = (which + 1) % 2;
    if (tls->state[other] == TLS_STATE_SSLV2 || tls->state[other] == TLS_STATE_CLIENT)
        return;

    if (tls->serverWhich == which)
        tls->flags &= ~(TLS_FLAG_WATCH(which) | TLS_FLAG_HRR | TLS_FLAG_HRR_HELLO);
    tls->serverWhich = other;
    tls->state[which] = state;
}
/******************************************************************************/
// Whether a handshake record starts with a ClientHello. The rest of a server message that
// carries on from the record before can start with a 1 too, so check the length and version.
LOCAL gboolean tls_is_client_hello(const ArkimeParserBuf_t *tls, int which, int need)
{
    const uint8_t *buf = tls->buf[which];

    if (need < 6 || buf[5] != 1)
        return FALSE;

    // Too short to check, after a ServerHello it isn't one
    if (need < 11)
        return tls->state[which] != TLS_STATE_SERVER;

    // version(2) random(32) session id length(1) ciphers length(2) cipher(2) compression(2)
    const int hsLen = (buf[6] << 16) | (buf[7] << 8) | buf[8];
    return hsLen >= 41 && hsLen + 9 <= tls->bufMax && buf[9] == 3 && buf[10] <= 4;
}
/******************************************************************************/

LOCAL int tls_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int remaining, int which)
{
    ArkimeParserBuf_t    *tls          = uw;

    // This side is done
    if (tls->flags & TLS_FLAG_DONE(which))
        return 0;

    // Copy the data we have
    if (arkime_parser_buf_add(tls, which, data, remaining) < 0) {
        arkime_session_add_tag(session, "tls:record-too-long");
        return ARKIME_PARSER_UNREGISTER;
    }

    while (tls->len[which] >= 5) {
        // No TLS content type has the high bit set, this is an SSLv2 record. A side can only
        // start with a hello, and only a client that sent an SSLv2 ClientHello follows it with
        // a ClientMasterKey. Anything else with the high bit set isn't TLS, so that side is done
        if ((tls->buf[which][0] & 0x80) && tls->state[which] < TLS_STATE_RECORDS) {
            const uint8_t *record = tls->buf[which];
            uint8_t        type = 0;

            if (tls->state[which] == TLS_STATE_SSLV2) {
                if (record[2] == 2)
                    type = 2;
            } else if (record[2] == 1 || record[2] == 4) {
                // Wait for the hello's headers, then they have to add up
                if (tls->len[which] < (record[2] == 1 ? 11 : 13))
                    return 0;
                if (tls_sslv2_hello_ok(record, tls->len[which]))
                    type = record[2];
            }

            if (type) {
                const int need = (((record[0] & 0x7f) << 8) | record[1]) + 2;
                if (need > tls->len[which])
                    return 0;

                if (type == 1)
                    tls_set_client(tls, which, TLS_STATE_SSLV2);
                else if (tls->serverWhich == -1 && type != 2)
                    tls->serverWhich = TLS_SERVER_WHICH(session, FALSE, TRUE, which);

                tls_sslv2_record(session, record + 2, need - 2, (tls->flags & TLS_FLAG_ENCRYPTED((which + 1) % 2)) != 0, which == tls->serverWhich);
                arkime_parser_buf_del(tls, which, need);

                // After its ClientHello the client sends a ClientMasterKey or normal records
                if (type == 1) {
                    tls->state[which] = TLS_STATE_SSLV2;
                    continue;
                }

                // Everything after the ClientMasterKey and ServerHello is encrypted
                tls_side_encrypted(session, tls, which);
            }
            tls->len[which] = 0;
            tls->flags |= TLS_FLAG_DONE(which);
            if ((tls->flags & (TLS_FLAG_DONE(0) | TLS_FLAG_DONE(1))) == (TLS_FLAG_DONE(0) | TLS_FLAG_DONE(1)))
                return ARKIME_PARSER_UNREGISTER;
            return 0;
        }
        if (tls->state[which] < TLS_STATE_RECORDS)
            tls->state[which] = tls->state[which] == TLS_STATE_SSLV2 ? TLS_STATE_CLIENT : TLS_STATE_RECORDS;

        const int isHandshake = tls->buf[which][0] == 0x16;

        // After a HelloRetryRequest each side's compatibility ChangeCipherSpec comes before the
        // second ClientHello and the real ServerHello, so that side isn't encrypted yet. Only
        // the SNI of the second ClientHello is decoded, the server still has the ServerHello
        // that names the group it selected to decode.
        const int isHrrCCS = tls->buf[which][0] == 0x14 && (tls->flags & TLS_FLAG_HRR);

        // Not handshake protocol, stop looking on this direction
        if (!isHandshake && !isHrrCCS) {
            // Alerts before ChangeCipherSpec are in the clear
            if (tls->buf[which][0] == 0x15 && tls->len[which] >= 7 && tls->buf[which][3] == 0 && tls->buf[which][4] == 2) {
                const char *name = tls_alert_name(tls->buf[which][6]);
                if (name) {
                    arkime_field_string_add(alertField, session, name, -1, TRUE);
                    if (which == tls->serverWhich)
                        arkime_session_confirm_protocol(session, "tls");
                }

                // A warning, like unrecognized_name before the ServerHello, doesn't stop the handshake
                if (tls->buf[which][5] == 1 && tls->buf[which][6] != 0) {
                    arkime_parser_buf_del(tls, which, 7);
                    continue;
                }
            } else if (tls->buf[which][0] == 0x14 || tls->buf[which][0] == 0x17) {
                tls_side_encrypted(session, tls, which);
            }
            tls->len[which] = 0;
            tls->flags |= TLS_FLAG_DONE(which);
            if ((tls->flags & (TLS_FLAG_DONE(0) | TLS_FLAG_DONE(1))) == (TLS_FLAG_DONE(0) | TLS_FLAG_DONE(1)))
                return ARKIME_PARSER_UNREGISTER;
            return 0;
        }

        // Need the whole record
        int need = ((tls->buf[which][3] << 8) | tls->buf[which][4]) + 5;
        if (need > tls->bufMax) {
            arkime_session_add_tag(session, "tls:record-too-long");
            return ARKIME_PARSER_UNREGISTER;
        }
        if (need > tls->len[which])
            return 0;

        if (isHrrCCS) {
            if (which != tls->serverWhich || !(tls->flags & TLS_FLAG_HRR_HELLO)) {
                arkime_parser_buf_del(tls, which, need);
                continue;
            }
            tls->flags |= TLS_FLAG_WATCH(which);
        }

        if (isHandshake && tls_is_client_hello(tls, which, need))
            tls_set_client(tls, which, TLS_STATE_CLIENT);

        // Only watching this side for when it switches to encrypted
        if (tls->flags & TLS_FLAG_WATCH(which)) {
            arkime_parser_buf_del(tls, which, need);
            continue;
        }

        int left = 0;

        // Confirm sessions that were classified on a short first segment
        if (need >= 6 && (tls->buf[which][5] == 1 || tls->buf[which][5] == 2))
            arkime_session_add_protocol(session, "tls");

        // Direction wasn't known at classify time, a Client Hello has set it above
        if (tls->serverWhich == -1 && need >= 6)
            tls->serverWhich = TLS_SERVER_WHICH(session, FALSE, tls->buf[which][5] == 2, which);

        // Now actually process server or client records
        if (which == tls->serverWhich) {
            need = tls_merge_records(session, tls, which, need, FALSE);
            if (need == 0)
                return 0;

            // ServerHello: type(1) length(3) version(2) random(32)
            if (need >= 5 + 38 && tls->buf[which][5] == 2) {
                if (tls->state[which] == TLS_STATE_RECORDS)
                    tls->state[which] = TLS_STATE_SERVER;
                if (memcmp(tls->buf[which] + 11, tlsHrrRandom, sizeof(tlsHrrRandom)) == 0)
                    tls->flags |= TLS_FLAG_HRR;
                else if (tls->flags & TLS_FLAG_HRR)
                    tls->flags |= TLS_FLAG_HRR_HELLO;
            }

            // After ServerHelloDone there is nothing more to decode, but the server isn't
            // encrypted until its own ChangeCipherSpec
            if (tls_process_server_handshake_record(session, tls, tls->buf[which] + 5, need - 5, &left))
                tls->flags |= TLS_FLAG_WATCH(which);
        } else {
            // need >= 6 so we don't read byte 5 of a zero length record
            if (need >= 6 && tls->buf[which][5] == 1) {
                need = tls_merge_records(session, tls, which, need, FALSE);
                if (need == 0)
                    return 0;

                // A ClientHello after a HelloRetryRequest is the second one, it must have the
                // same SNI as the first one (RFC 8446 4.1.2), some servers accept another one
                if (tls->flags & TLS_FLAG_HRR) {
                    const int hosts = arkime_field_count(hostField, session);
                    tls_process_client_sni(session, tls->buf[which], need);
                    if (arkime_field_count(hostField, session) != hosts)
                        arkime_session_add_tag(session, "tls:hrr-sni-mismatch");
                } else {
                    tls_process_client(session, tls->buf[which], need);
                }
            } else if (need >= 9 && tls->buf[which][5] == 11 &&
                       (tls->state[which] == TLS_STATE_CLIENT || tls->state[tls->serverWhich] == TLS_STATE_SERVER)) {
                // The client's Certificate starts its second flight, a hello has to say this is the client
                need = tls_merge_records(session, tls, which, need, FALSE);
                if (need == 0)
                    return 0;

                const uint8_t *msg = tls->buf[which] + 5;
                const int msgLen = msg[1] << 16 | msg[2] << 8 | msg[3];
                if (msgLen <= need - 9)
                    arkime_parsers_call_named_func(tls_process_client_certificate_func, session, msg + 4, msgLen, NULL);
            }
        }

        // The last message isn't all here, make what there is of it the start of a record
        // that tls_merge_records can join the next one to
        if (left > 0) {
            uint8_t *record = tls->buf[which] + need - left - 5;
            memmove(record, tls->buf[which], 3);
            record[3] = left >> 8;
            record[4] = left & 0xff;
            need -= left + 5;
        }

        // Remove current frame
        arkime_parser_buf_del(tls, which, need);
    }

    return 0;
}
/******************************************************************************/
LOCAL void tls_save(ArkimeSession_t *session, void *uw, int final)
{
    ArkimeParserBuf_t    *tls          = uw;

    if (tls->serverWhich == -1)
        return;

    int which = tls->serverWhich;
    if (final && tls->len[which] > 5 && tls->buf[which][0] == 0x16 && !(tls->flags & TLS_FLAG_WATCH(which))) {
        int need = ((tls->buf[which][3] << 8) | tls->buf[which][4]) + 5;
        if (need > tls->len[which])
            need = tls->len[which];
        else
            need = tls_merge_records(session, tls, which, need, TRUE);
        tls_process_server_handshake_record(session, tls, tls->buf[which] + 5, need - 5, NULL);
        tls->len[which] = 0;
    }

    // A complete Client Hello record still waiting for its next record won't get it now
    which = (which + 1) % 2;
    if (final && tls->len[which] >= 6 && tls->buf[which][0] == 0x16 && tls->buf[which][5] == 1 && !(tls->flags & TLS_FLAG_WATCH(which))) {
        int need = ((tls->buf[which][3] << 8) | tls->buf[which][4]) + 5;
        if (need <= tls->len[which]) {
            tls_process_client(session, tls->buf[which], need);
            tls->len[which] = 0;
        }
    }
}
/******************************************************************************/
LOCAL void tls_register(ArkimeSession_t *session, int serverWhich)
{
    // A record is at most 18437 bytes, but a Client Hello merged from several records can be longer
    ArkimeParserBuf_t  *tls = arkime_parser_buf_create2(2048, 65535);
    tls->serverWhich = serverWhich;
    arkime_parsers_register2(session, tls_parser, tls, arkime_parser_buf_session_free, tls_save);
}
/******************************************************************************/
LOCAL void tls_classify(ArkimeSession_t *session, const uint8_t *data, int len, int which, void *UNUSED(uw))
{
    /* 1 Content Type - 0x16
     * 2 Version 0x0301 - 0x03 - 03
     * 2 Length
     * 1 Message Type 1 - Client Hello, 2 Server Hello
     */
    if (len >= 3 && data[2] > 0x03)
        return;

    if (len >= 6 && data[5] != 1 && data[5] != 2)
        return;

    if (arkime_session_has_protocol(session, "tls") || arkime_parsers_has_registered(session, tls_parser))
        return;

    // A short first segment can't be confirmed yet, tls_parser adds the protocol once it sees a hello
    if (len >= 6)
        arkime_session_add_protocol(session, "tls");

    // A short first segment can't tell which side this is, tls_parser decides when it sees a hello
    if (len < 6) {
        tls_register(session, -1);
    } else {
        tls_register(session, TLS_SERVER_WHICH(session, data[5] == 1, data[5] == 2, which));
    }
}
/******************************************************************************/
// Matched a ClientHello (type 1) or ServerHello (type 4) at offset 2, check the
// SSLv2 record header and that the message's lengths add up to the record
LOCAL void tls_sslv2_classify(ArkimeSession_t *session, const uint8_t *data, int len, int which, void *UNUSED(uw))
{
    if (arkime_session_has_protocol(session, "tls") || arkime_parsers_has_registered(session, tls_parser))
        return;

    if (!tls_sslv2_hello_ok(data, len))
        return;

    arkime_session_add_protocol(session, "tls");
    tls_register(session, TLS_SERVER_WHICH(session, data[2] == 1, data[2] == 4, which));
}
/******************************************************************************/
void arkime_parser_init()
{
    ja4Raw = arkime_config_boolean(NULL, "ja4Raw", FALSE);

    clientHelloEvent = arkime_event_define("tls.client_hello", "host_http:s,ja4:s");
    serverHelloEvent = arkime_event_define("tls.server_hello", "version:s,cipher:s");

    hostField = arkime_field_by_exp("host.http");

    verField = arkime_field_define("tls", "termfield",
                                   "tls.version", "Version", "tls.version",
                                   "SSL/TLS version field",
                                   ARKIME_FIELD_TYPE_STR_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                   (char *)NULL);

    cipherField = arkime_field_define("tls", "uptermfield",
                                      "tls.cipher", "Cipher", "tls.cipher",
                                      "SSL/TLS cipher field",
                                      ARKIME_FIELD_TYPE_STR_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    ja3Field = arkime_field_define("tls", "lotermfield",
                                   "tls.ja3", "JA3", "tls.ja3",
                                   "SSL/TLS JA3 field",
                                   ARKIME_FIELD_TYPE_STR_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                   (char *)NULL);

    ja4Field = arkime_field_define("tls", "lotermfield",
                                   "tls.ja4", "JA4", "tls.ja4",
                                   "SSL/TLS JA4 field",
                                   ARKIME_FIELD_TYPE_STR_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                   (char *)NULL);

    ja4RawField = arkime_field_define("tls", "lotermfield",
                                      "tls.ja4_r", "JA4_r", "tls.ja4_r",
                                      "SSL/TLS JA4_r field",
                                      ARKIME_FIELD_TYPE_STR_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    ja3sField = arkime_field_define("tls", "lotermfield",
                                    "tls.ja3s", "JA3S", "tls.ja3s",
                                    "SSL/TLS JA3S field",
                                    ARKIME_FIELD_TYPE_STR_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                    (char *)NULL);

    dstIdField = arkime_field_define("tls", "lotermfield",
                                     "tls.sessionid.dst", "Dst Session Id", "tls.dstSessionId",
                                     "SSL/TLS Dst Session Id",
                                     ARKIME_FIELD_TYPE_STR_GHASH,  0,
                                     (char *)NULL);

    srcIdField = arkime_field_define("tls", "lotermfield",
                                     "tls.sessionid.src", "Src Session Id", "tls.srcSessionId",
                                     "SSL/TLS Src Session Id",
                                     ARKIME_FIELD_TYPE_STR_GHASH,  0,
                                     (char *)NULL);

    arkime_field_define("general", "lotermfield",
                        "tls.sessionid", "Src or Dst Session Id", "tlsidall",
                        "Shorthand for tls.sessionid.src or tls.sessionid.dst",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        "regex", "^tls\\\\.sessionid\\\\.(?:(?!\\\\.cnt$).)*$",
                        (char *)NULL);

    if (config.ja3Strings) {
        ja3sStrField = arkime_field_define("tls", "lotermfield",
                                           "tls.ja3sstring", "JA3SSTR", "tls.ja3sstring",
                                           "SSL/TLS JA3S String field",
                                           ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                           (char *)NULL);

        ja3StrField = arkime_field_define("tls", "lotermfield",
                                          "tls.ja3string", "JA3STR", "tls.ja3string",
                                          "SSL/TLS JA3 String field",
                                          ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                          (char *)NULL);
    }

    alpnField = arkime_field_define("tls", "termfield",
                                    "tls.alpn", "ALPN", "tls.alpn",
                                    "SSL/TLS application protocol selected by the server",
                                    ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                    (char *)NULL);

    clientAlpnField = arkime_field_define("tls", "termfield",
                                          "tls.alpn.src", "Client ALPN", "tls.clientAlpn",
                                          "SSL/TLS application protocols offered by the client",
                                          ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                          (char *)NULL);

    groupField = arkime_field_define("tls", "termfield",
                                     "tls.group", "Group", "tls.group",
                                     "SSL/TLS key exchange group selected by the server",
                                     ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                     (char *)NULL);

    clientGroupField = arkime_field_define("tls", "termfield",
                                           "tls.group.src", "Client Groups", "tls.clientGroup",
                                           "SSL/TLS key exchange groups offered by the client",
                                           ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                           (char *)NULL);

    handshakeField = arkime_field_define("tls", "termfield",
                                         "tls.handshake", "Handshake", "tls.handshake",
                                         "SSL/TLS handshake, full or resumed, set once both sides have switched to encryption",
                                         ARKIME_FIELD_TYPE_STR_HASH,  0,
                                         (char *)NULL);

    alertField = arkime_field_define("tls", "termfield",
                                     "tls.alert", "Alert", "tls.alert",
                                     "SSL/TLS alerts seen during the handshake",
                                     ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                     (char *)NULL);

    arkime_parsers_classifier_register_tcp("tls", NULL, 0, (uint8_t *)"\x16\x03", 2, tls_classify);

    // SSLv2 ClientHello offering SSLv2, or SSLv3 and later, and SSLv2 ServerHello with an X.509 certificate,
    // or resuming a session, when the certificate type and lengths are 0
    arkime_parsers_classifier_register_tcp("tls", NULL, 2, (uint8_t *)"\x01\x00\x02", 3, tls_sslv2_classify);
    arkime_parsers_classifier_register_tcp("tls", NULL, 2, (uint8_t *)"\x01\x03", 2, tls_sslv2_classify);
    arkime_parsers_classifier_register_tcp("tls", NULL, 2, (uint8_t *)"\x04\x00\x01\x00\x02", 5, tls_sslv2_classify);
    arkime_parsers_classifier_register_tcp("tls", NULL, 2, (uint8_t *)"\x04\x01\x00\x00\x02", 5, tls_sslv2_classify);

    tls_process_client_hello_func = arkime_parsers_add_named_func("tls_process_client_hello", tls_process_client_hello_data);
    tls_process_server_hello_func = arkime_parsers_add_named_func("tls_process_server_hello", tls_process_server_hello);
    tls_process_server_certificate_func = arkime_parsers_get_named_func("tls_process_server_certificate");
    tls_process_client_certificate_func = arkime_parsers_get_named_func("tls_process_client_certificate");
    tls_process_single_certificate_func = arkime_parsers_get_named_func("tls_process_single_certificate");
}
