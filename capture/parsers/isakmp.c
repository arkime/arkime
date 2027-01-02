/* Copyright 2026 Andy Wick. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"

/*
 * IKE (Internet Key Exchange) - RFC 2409 (IKEv1), RFC 7296 (IKEv2)
 *
 * ISAKMP Header (28 bytes):
 *   Bytes 0-7:   Initiator SPI
 *   Bytes 8-15:  Responder SPI
 *   Byte 16:     Next Payload
 *   Byte 17:     Version (major 4 bits | minor 4 bits)
 *   Byte 18:     Exchange Type
 *   Byte 19:     Flags
 *   Bytes 20-23: Message ID
 *   Bytes 24-27: Length
 *
 * Payload Header (4 bytes):
 *   Byte 0:      Next Payload
 *   Byte 1:      Critical bit (IKEv2) / Reserved (IKEv1)
 *   Bytes 2-3:   Payload Length
 */

extern ArkimeConfig_t        config;

LOCAL int initiatorSpiField;
LOCAL int responderSpiField;
LOCAL int versionField;
LOCAL int exchangeTypeField;
LOCAL int vendorIdField;
LOCAL int encryptionField;
LOCAL int hashField;
LOCAL int dhGroupField;
LOCAL int authMethodField;

LOCAL uint32_t tls_process_single_certificate_func;

LOCAL const char *ikev1ExchangeTypes[] = {
    [0] = "none",
    [1] = "base",
    [2] = "identity-protection",
    [3] = "authentication-only",
    [4] = "aggressive",
    [5] = "informational",
    [32] = "quick-mode",
    [33] = "new-group-mode"
};

LOCAL const char *ikev2ExchangeTypes[] = {
    [34] = "ike-sa-init",
    [35] = "ike-auth",
    [36] = "create-child-sa",
    [37] = "informational"
};

// IKEv1 attribute type 1 values (RFC 2409 Appendix A)
LOCAL const char *encryptionAlgorithms[] = {
    [1] = "des-cbc",
    [2] = "idea-cbc",
    [3] = "blowfish-cbc",
    [4] = "rc5-r16-b64-cbc",
    [5] = "3des-cbc",
    [6] = "cast-cbc",
    [7] = "aes-cbc",
    [8] = "camellia-cbc"
};

// IKEv2 Transform Type 1 (ENCR) IDs (IANA IKEv2 Parameters)
LOCAL const char *encryptionAlgorithmsV2[] = {
    [1]  = "des-iv64",
    [2]  = "des",
    [3]  = "3des",
    [4]  = "rc5",
    [5]  = "idea",
    [6]  = "cast",
    [7]  = "blowfish",
    [8]  = "3idea",
    [9]  = "des-iv32",
    [11] = "null",
    [12] = "aes-cbc",
    [13] = "aes-ctr",
    [14] = "aes-ccm-8",
    [15] = "aes-ccm-12",
    [16] = "aes-ccm-16",
    [18] = "aes-gcm-8",
    [19] = "aes-gcm-12",
    [20] = "aes-gcm-16",
    [21] = "null-auth-aes-gmac",
    [23] = "camellia-cbc",
    [24] = "camellia-ctr",
    [25] = "camellia-ccm-8",
    [26] = "camellia-ccm-12",
    [27] = "camellia-ccm-16",
    [28] = "chacha20-poly1305"
};

LOCAL const char *hashAlgorithms[] = {
    [1] = "md5",
    [2] = "sha1",
    [3] = "tiger",
    [4] = "sha2-256",
    [5] = "sha2-384",
    [6] = "sha2-512"
};

LOCAL const char *prfAlgorithms[] = {
    [1] = "prf-hmac-md5",
    [2] = "prf-hmac-sha1",
    [3] = "prf-hmac-tiger",
    [4] = "prf-aes128-xcbc",
    [5] = "prf-hmac-sha2-256",
    [6] = "prf-hmac-sha2-384",
    [7] = "prf-hmac-sha2-512"
};

LOCAL const char *dhGroups[] = {
    [1] = "modp768",
    [2] = "modp1024",
    [5] = "modp1536",
    [14] = "modp2048",
    [15] = "modp3072",
    [16] = "modp4096",
    [17] = "modp6144",
    [18] = "modp8192",
    [19] = "ecp256",
    [20] = "ecp384",
    [21] = "ecp521",
    [22] = "modp1024s160",
    [23] = "modp2048s224",
    [24] = "modp2048s256",
    [25] = "ecp192",
    [26] = "ecp224",
    [27] = "brainpoolp224",
    [28] = "brainpoolp256",
    [29] = "brainpoolp384",
    [30] = "brainpoolp512",
    [31] = "curve25519",
    [32] = "curve448",
    [33] = "gost3410-2012-256",
    [34] = "gost3410-2012-512",
    [35] = "ml-kem-512",
    [36] = "ml-kem-768",
    [37] = "ml-kem-1024"
};

// What the transforms of one IKEv2 proposal say about its key exchange. RFC 9370 adds up to
// 7 additional key exchanges (transform types 6 to 12) to the first one (type 4), and a
// proposal can list several choices for each
typedef struct {
    uint8_t   keClassical: 1; // a classical first key exchange
    uint8_t   kePqc: 1;       // a post-quantum first key exchange
    uint8_t   unknown: 1;     // a key exchange method there is no name for
    uint16_t  addkePqc;       // bit per additional key exchange type that has a post-quantum method
    uint16_t  addkeClassical; // bit per additional key exchange type that has a classical method
    uint16_t  addkeNone;      // bit per additional key exchange type that can be left out
} IKEKex_t;

#define PAYLOAD_SA          1
#define PAYLOAD_CERT        6
#define PAYLOAD_VENDOR_ID   13
#define PAYLOAD_SA_V2       33
#define PAYLOAD_CERT_V2     37
#define PAYLOAD_NOTIFY_V2   41
#define PAYLOAD_VENDOR_ID_V2 43

typedef struct {
    const uint8_t *pattern;
    int            len;
    const char    *name;
} VendorID;

LOCAL VendorID knownVendors[] = {
    {(const uint8_t *)"\x4a\x13\x1c\x81\x07\x03\x58\x45", 8, "rfc3947-nat-t"},
    {(const uint8_t *)"\x90\xcb\x80\x91\x3e\xbb\x69\x6e", 8, "draft-ietf-nat-t-02"},
    {(const uint8_t *)"\xcd\x60\x46\x43\x35\xdf\x21\xf8", 8, "draft-ietf-nat-t-03"},
    {(const uint8_t *)"\x7d\x94\x19\xa6\x53\x10\xca\x6f", 8, "draft-ietf-nat-t-rfc"},
    {(const uint8_t *)"\xaf\xca\xd7\x13\x68\xa1\xf1\xc9", 8, "dpd"},
    {(const uint8_t *)"\x12\xf5\xf2\x8c\x45\x71\x68\xa9", 8, "cisco-unity"},
    {(const uint8_t *)"\x09\x00\x26\x89\xdf\xd6\xb7\x12", 8, "xauth"},
    {(const uint8_t *)"\x1f\x07\xf7\x0e\xaa\x65\x14\xd3", 8, "cisco-concentrator"},
    {(const uint8_t *)"\x40\x48\xb7\xd5\x6e\xbc\xe8\x85", 8, "ikev2"},
    {(const uint8_t *)"\x4d\x53\x2d\x4d\x61\x6d\x69\x65", 8, "ms-ikev2"},
    {(const uint8_t *)"\x1e\x2b\x51\x69\x05\x99\x1c\x7d", 8, "windows"},
    {(const uint8_t *)"\x4f\x45\x2e\x48\x4a\x52\x41\x4e", 8, "fortigate"},
    {(const uint8_t *)"\x16\x6f\x93\x2d\x55\xeb\x64\xd8", 8, "strongswan"},
    {(const uint8_t *)"\x69\x93\x69\x22\x87\x41\xc6\xd4", 8, "openswan"},
    {(const uint8_t *)"\x4f\x50\x45\x4e\x53\x77\x61\x6e", 8, "openswan2"},
    {(const uint8_t *)"\xfb\xf4\x76\x14\x98\x40\x31\xfa", 8, "checkpoint"},
    {(const uint8_t *)"\xf4\xed\x19\xe0\xc1\x14\xeb\x51", 8, "checkpoint-ng"},
    {NULL, 0, NULL}
};

/******************************************************************************/
LOCAL const char *ike_lookup_vendor(const uint8_t *data, int len)
{
    for (int i = 0; knownVendors[i].pattern != NULL; i++) {
        if (len >= knownVendors[i].len &&
            memcmp(data, knownVendors[i].pattern, knownVendors[i].len) == 0) {
            return knownVendors[i].name;
        }
    }
    return NULL;
}

/******************************************************************************/
LOCAL void ike_parse_transform_v1(ArkimeSession_t *session, BSB *bsb)
{
    // IKEv1 Transform: Transform# (1) | TransformID (1) | Reserved (2) | Attributes...
    if (BSB_REMAINING(*bsb) < 4)
        return;

    BSB_IMPORT_skip(*bsb, 4);

    while (BSB_REMAINING(*bsb) >= 4 && !BSB_IS_ERROR(*bsb)) {
        uint16_t attrType = 0;
        BSB_IMPORT_u16(*bsb, attrType);

        int af = (attrType >> 15) & 0x01;
        int type = attrType & 0x7fff;

        if (af == 1) {
            // TV format - 2 byte value
            uint16_t value = 0;
            BSB_IMPORT_u16(*bsb, value);

            switch (type) {
            case 1: // Encryption
                if (value < ARRAY_LEN(encryptionAlgorithms) && encryptionAlgorithms[value])
                    arkime_field_string_add(encryptionField, session, encryptionAlgorithms[value], -1, TRUE);
                break;
            case 2: // Hash
                if (value < ARRAY_LEN(hashAlgorithms) && hashAlgorithms[value])
                    arkime_field_string_add(hashField, session, hashAlgorithms[value], -1, TRUE);
                break;
            case 3: // Auth Method
                switch (value) {
                case 1:
                    arkime_field_string_add(authMethodField, session, "psk", -1, TRUE);
                    break;
                case 2:
                    arkime_field_string_add(authMethodField, session, "dss-sig", -1, TRUE);
                    break;
                case 3:
                    arkime_field_string_add(authMethodField, session, "rsa-sig", -1, TRUE);
                    break;
                case 4:
                case 5:
                    arkime_field_string_add(authMethodField, session, "rsa-enc", -1, TRUE);
                    break;
                case 64221:
                    arkime_field_string_add(authMethodField, session, "hybrid-rsa", -1, TRUE);
                    break;
                case 65001:
                    arkime_field_string_add(authMethodField, session, "xauth-psk", -1, TRUE);
                    break;
                case 65005:
                    arkime_field_string_add(authMethodField, session, "xauth-rsa", -1, TRUE);
                    break;
                }
                break;
            case 4: // DH Group
                if (value < ARRAY_LEN(dhGroups) && dhGroups[value])
                    arkime_field_string_add(dhGroupField, session, dhGroups[value], -1, TRUE);
                break;
            }
        } else {
            // TLV format
            uint16_t attrLen = 0;
            BSB_IMPORT_u16(*bsb, attrLen);
            BSB_IMPORT_skip(*bsb, attrLen);
        }
    }
}

/******************************************************************************/
LOCAL int ike_group_is_pqc(uint16_t group)
{
    return group >= 35 && group <= 37;
}
/******************************************************************************/
// Every ARKIME_KEX_ value an IKEv2 proposal allows, a selected proposal has just one
LOCAL int ike_kex_class(const IKEKex_t *kex)
{
    const int types = kex->addkePqc | kex->addkeClassical | kex->addkeNone;
    // Can every additional key exchange be post-quantum or left out, and the same for classical
    const int allPqc = (types & ~(kex->addkePqc | kex->addkeNone)) == 0;
    const int allClassical = (types & ~(kex->addkeClassical | kex->addkeNone)) == 0;
    int       kexs = 0;

    if (kex->kePqc) {
        if (allPqc)
            kexs |= ARKIME_KEX_PQC;
        if (kex->addkeClassical)
            kexs |= ARKIME_KEX_HYBRID;
    }
    if (kex->keClassical) {
        if (allClassical)
            kexs |= ARKIME_KEX_CLASSICAL;
        if (kex->addkePqc)
            kexs |= ARKIME_KEX_HYBRID;
    }
    if (kex->unknown)
        kexs |= ARKIME_KEX_UNKNOWN;
    return kexs;
}
/******************************************************************************/
// A key exchange method Arkime knows and that isn't post-quantum
LOCAL int ike_group_is_classical(uint16_t group)
{
    return group < ARRAY_LEN(dhGroups) && dhGroups[group] && !ike_group_is_pqc(group);
}
/******************************************************************************/
LOCAL void ike_parse_transform_v2(ArkimeSession_t *session, BSB *bsb, IKEKex_t *kex)
{
    // IKEv2 Transform: Last (1) | Reserved (1) | Length (2) | Type (1) | Reserved (1) | ID (2)
    // Caller has already consumed Last/Reserved/Length, so 4 bytes remain.
    if (BSB_REMAINING(*bsb) < 4)
        return;

    uint8_t transformType = 0;
    uint16_t transformId = 0;

    BSB_IMPORT_u08(*bsb, transformType);
    BSB_IMPORT_skip(*bsb, 1);
    BSB_IMPORT_u16(*bsb, transformId);

    switch (transformType) {
    case 1: // ENCR
        if (transformId < ARRAY_LEN(encryptionAlgorithmsV2) && encryptionAlgorithmsV2[transformId])
            arkime_field_string_add(encryptionField, session, encryptionAlgorithmsV2[transformId], -1, TRUE);
        break;
    case 2: // PRF
        if (transformId < ARRAY_LEN(prfAlgorithms) && prfAlgorithms[transformId])
            arkime_field_string_add(hashField, session, prfAlgorithms[transformId], -1, TRUE);
        break;
    case 4: // Key Exchange Method
        if (transformId < ARRAY_LEN(dhGroups) && dhGroups[transformId])
            arkime_field_string_add(dhGroupField, session, dhGroups[transformId], -1, TRUE);
        if (ike_group_is_pqc(transformId))
            kex->kePqc = 1;
        else if (ike_group_is_classical(transformId))
            kex->keClassical = 1;
        else if (transformId != 0)
            kex->unknown = 1;
        break;
    default:
        // Additional Key Exchange 1 to 7 (RFC 9370), the same methods as type 4 and 0 for none
        if (transformType < 6 || transformType > 12)
            break;
        if (transformId < ARRAY_LEN(dhGroups) && dhGroups[transformId])
            arkime_field_string_add(dhGroupField, session, dhGroups[transformId], -1, TRUE);
        if (transformId == 0)
            kex->addkeNone |= 1 << transformType;
        else if (ike_group_is_pqc(transformId))
            kex->addkePqc |= 1 << transformType;
        else if (ike_group_is_classical(transformId))
            kex->addkeClassical |= 1 << transformType;
        else
            kex->unknown = 1;
        break;
    }
}

/******************************************************************************/
LOCAL void ike_parse_proposal_v1(ArkimeSession_t *session, BSB *bsb)
{
    // Proposal: Proposal# (1) | ProtocolID (1) | SPISize (1) | NumTransforms (1)
    if (BSB_REMAINING(*bsb) < 4)
        return;

    uint8_t spiSize = 0;
    uint8_t numTransforms = 0;

    BSB_IMPORT_skip(*bsb, 2);
    BSB_IMPORT_u08(*bsb, spiSize);
    BSB_IMPORT_u08(*bsb, numTransforms);

    if (spiSize > 0)
        BSB_IMPORT_skip(*bsb, spiSize);

    for (int i = 0; i < numTransforms && BSB_REMAINING(*bsb) >= 4 && !BSB_IS_ERROR(*bsb); i++) {
        uint16_t transformLen = 0;

        BSB_IMPORT_skip(*bsb, 2);  // next, reserved
        BSB_IMPORT_u16(*bsb, transformLen);

        if (transformLen < 4 || transformLen > BSB_REMAINING(*bsb) + 4)
            break;

        BSB tbsb;
        BSB_IMPORT_bsb(*bsb, tbsb, transformLen - 4);
        ike_parse_transform_v1(session, &tbsb);
    }
}

/******************************************************************************/
// Returns every ARKIME_KEX_ value the proposal allows
LOCAL int ike_parse_proposal_v2(ArkimeSession_t *session, BSB *bsb)
{
    IKEKex_t kex = {0};

    // IKEv2 Proposal: Last (1) | Reserved (1) | Length (2) | Proposal# (1) | ProtocolID (1) | SPISize (1) | NumTransforms (1)
    if (BSB_REMAINING(*bsb) < 8)
        return 0;

    uint8_t spiSize = 0;
    uint8_t numTransforms = 0;

    BSB_IMPORT_skip(*bsb, 2);  // proposal#, protocolID
    BSB_IMPORT_u08(*bsb, spiSize);
    BSB_IMPORT_u08(*bsb, numTransforms);

    if (spiSize > 0)
        BSB_IMPORT_skip(*bsb, spiSize);

    for (int i = 0; i < numTransforms && BSB_REMAINING(*bsb) >= 8 && !BSB_IS_ERROR(*bsb); i++) {
        uint16_t transformLen = 0;

        BSB_IMPORT_skip(*bsb, 2);  // last, reserved
        BSB_IMPORT_u16(*bsb, transformLen);

        if (transformLen < 8 || transformLen > BSB_REMAINING(*bsb) + 4)
            break;

        BSB tbsb;
        BSB_IMPORT_bsb(*bsb, tbsb, transformLen - 4);
        ike_parse_transform_v2(session, &tbsb, &kex);
    }
    return ike_kex_class(&kex);
}

/******************************************************************************/
LOCAL void ike_parse_sa_v1(ArkimeSession_t *session, BSB *bsb)
{
    // SA Payload: DOI (4) | Situation (4) | Proposals...
    if (BSB_REMAINING(*bsb) < 8)
        return;

    uint32_t doi = 0;
    BSB_IMPORT_u32(*bsb, doi);
    BSB_IMPORT_skip(*bsb, 4);  // situation

    if (doi != 1)  // IPSEC DOI
        return;

    while (BSB_REMAINING(*bsb) >= 4 && !BSB_IS_ERROR(*bsb)) {
        uint8_t nextPayload = 0;
        uint16_t proposalLen = 0;

        BSB_IMPORT_u08(*bsb, nextPayload);
        BSB_IMPORT_skip(*bsb, 1);
        BSB_IMPORT_u16(*bsb, proposalLen);

        if (proposalLen < 4 || proposalLen > BSB_REMAINING(*bsb) + 4)
            break;

        BSB pbsb;
        BSB_IMPORT_bsb(*bsb, pbsb, proposalLen - 4);
        ike_parse_proposal_v1(session, &pbsb);

        if (nextPayload == 0)
            break;
    }
}

/******************************************************************************/
// Returns every ARKIME_KEX_ value the SA's proposals allow
LOCAL int ike_parse_sa_v2(ArkimeSession_t *session, BSB *bsb)
{
    int kexs = 0;

    while (BSB_REMAINING(*bsb) >= 8 && !BSB_IS_ERROR(*bsb)) {
        uint8_t lastSubstruc = 0;
        uint16_t proposalLen = 0;

        BSB_IMPORT_u08(*bsb, lastSubstruc);
        BSB_IMPORT_skip(*bsb, 1);
        BSB_IMPORT_u16(*bsb, proposalLen);

        if (proposalLen < 8 || proposalLen > BSB_REMAINING(*bsb) + 4)
            break;

        BSB pbsb;
        BSB_IMPORT_bsb(*bsb, pbsb, proposalLen - 4);
        kexs |= ike_parse_proposal_v2(session, &pbsb);

        if (lastSubstruc == 0)
            break;
    }

    return kexs;
}

/******************************************************************************/
LOCAL int ike_udp_parser(ArkimeSession_t *session, void *UNUSED(uw), const uint8_t *data, int len, int UNUSED(which))
{
    BSB bsb;
    int offset = 0;

    // NAT-T on port 4500 - require 4-byte non-ESP marker; otherwise this is ESP
    if (session->port1 == 4500 || session->port2 == 4500) {
        if (len < 4 || data[0] != 0 || data[1] != 0 || data[2] != 0 || data[3] != 0)
            return 0;
        offset = 4;
    }

    BSB_INIT(bsb, data + offset, len - offset);

    if (BSB_REMAINING(bsb) < 28)
        return 0;

    // ISAKMP header
    const uint8_t *initiatorSpi = BSB_WORK_PTR(bsb);
    BSB_IMPORT_skip(bsb, 8);

    const uint8_t *responderSpi = BSB_WORK_PTR(bsb);
    BSB_IMPORT_skip(bsb, 8);

    uint8_t nextPayload = 0;
    uint8_t version = 0;
    uint8_t exchangeType = 0;
    uint8_t flags = 0;

    BSB_IMPORT_u08(bsb, nextPayload);
    BSB_IMPORT_u08(bsb, version);
    BSB_IMPORT_u08(bsb, exchangeType);
    BSB_IMPORT_u08(bsb, flags);
    BSB_IMPORT_skip(bsb, 8);  // message ID + length

    if (BSB_IS_ERROR(bsb))
        return 0;

    int majorVersion = (version >> 4) & 0x0f;
    int isV2 = (majorVersion == 2);

    // Initiator SPI
    char spiStr[20];
    arkime_sprint_hex_string(spiStr, initiatorSpi, 8);
    arkime_field_string_add(initiatorSpiField, session, spiStr, 16, TRUE);

    // Responder SPI (if not zero)
    int hasResponder = 0;
    for (int i = 0; i < 8; i++) {
        if (responderSpi[i] != 0) {
            hasResponder = 1;
            break;
        }
    }
    if (hasResponder) {
        arkime_sprint_hex_string(spiStr, responderSpi, 8);
        arkime_field_string_add(responderSpiField, session, spiStr, 16, TRUE);
    }

    // Version (major.minor)
    int minorVersion = version & 0x0f;
    char versionStr[8];
    snprintf(versionStr, sizeof(versionStr), "%d.%d", majorVersion, minorVersion);
    arkime_field_string_add(versionField, session, versionStr, -1, TRUE);

    // IKEv2 Response flag, IKEv1 only has the responder cookie once the responder has replied
    if ((isV2 && (flags & 0x20)) || (majorVersion == 1 && hasResponder))
        arkime_session_confirm_protocol(session, "isakmp");

    // Exchange type
    const char *exchangeStr = NULL;
    if (isV2) {
        if (exchangeType >= 34 && exchangeType <= 37)
            exchangeStr = ikev2ExchangeTypes[exchangeType];
    } else {
        if (exchangeType <= 5)
            exchangeStr = ikev1ExchangeTypes[exchangeType];
        else if (exchangeType == 32)
            exchangeStr = "quick-mode";
        else if (exchangeType == 33)
            exchangeStr = "new-group-mode";
    }
    if (exchangeStr)
        arkime_field_string_add(exchangeTypeField, session, exchangeStr, -1, TRUE);

    // Check if encrypted. IKEv2 has no header-level encrypted bit (0x08 is the
    // Initiator flag); only IKE_SA_INIT (34) exchanges are cleartext.
    int encrypted = isV2 ? (exchangeType != 34) : (flags & 0x01);
    if (encrypted)
        return 0;

    int kexs = 0; // What the IKEv2 SA payload allows
    int ppk = 0;  // USE_PPK notify

    // Parse payloads
    while (nextPayload != 0 && BSB_REMAINING(bsb) >= 4 && !BSB_IS_ERROR(bsb)) {
        uint8_t currentPayload = nextPayload;
        uint16_t payloadLen = 0;

        BSB_IMPORT_u08(bsb, nextPayload);
        BSB_IMPORT_skip(bsb, 1);
        BSB_IMPORT_u16(bsb, payloadLen);

        if (payloadLen < 4 || payloadLen > BSB_REMAINING(bsb) + 4)
            break;

        BSB pbsb;
        BSB_IMPORT_bsb(bsb, pbsb, payloadLen - 4);

        switch (currentPayload) {
        case PAYLOAD_SA:
            if (!isV2) {
                ike_parse_sa_v1(session, &pbsb);
                // IKEv1 has no post-quantum key exchange, the responder's cookie is only set in its reply
                if (hasResponder)
                    arkime_session_add_kex(session, ARKIME_KEX_CLASSICAL);
                else
                    arkime_session_add_kex_offer(session, ARKIME_KEX_CLASSICAL);
            }
            break;

        case PAYLOAD_SA_V2:
            if (isV2)
                kexs |= ike_parse_sa_v2(session, &pbsb);
            break;

        case PAYLOAD_NOTIFY_V2:
            // Notify: Protocol ID (1) | SPI Size (1) | Notify Message Type (2)
            if (isV2 && BSB_REMAINING(pbsb) >= 4) {
                uint16_t notifyType = 0;
                BSB_IMPORT_skip(pbsb, 2);
                BSB_IMPORT_u16(pbsb, notifyType);
                if (notifyType == 16435) // USE_PPK
                    ppk = 1;
            }
            break;

        case PAYLOAD_VENDOR_ID:
        case PAYLOAD_VENDOR_ID_V2:
            if (BSB_REMAINING(pbsb) > 0) {
                const uint8_t *vendorData = BSB_WORK_PTR(pbsb);
                int vendorLen = BSB_REMAINING(pbsb);
                const char *vendorName = ike_lookup_vendor(vendorData, vendorLen);
                if (vendorName) {
                    arkime_field_string_add(vendorIdField, session, vendorName, -1, TRUE);
                } else {
                    int hexLen = (vendorLen > 16) ? 16 : vendorLen;
                    char hexStr[33];
                    arkime_sprint_hex_string(hexStr, vendorData, hexLen);
                    arkime_field_string_add(vendorIdField, session, hexStr, hexLen * 2, TRUE);
                }
            }
            break;

        case PAYLOAD_CERT:
        case PAYLOAD_CERT_V2:
            // CERT payload: Cert Encoding (1 byte) | Certificate Data
            if (BSB_REMAINING(pbsb) > 1) {
                uint8_t certEncoding = 0;
                BSB_IMPORT_u08(pbsb, certEncoding);
                // Encoding 4 = X.509 Certificate - Signature (DER)
                if (certEncoding == 4 && BSB_REMAINING(pbsb) > 0) {
                    arkime_parsers_call_named_func(tls_process_single_certificate_func,
                                                   session, BSB_WORK_PTR(pbsb), BSB_REMAINING(pbsb), NULL);
                }
            }
            break;
        }
    }

    // The IKEv2 initiator's SA lists the proposals it offers, the responder's has the one it selected.
    // With USE_PPK (RFC 8784) a preshared key is mixed into the keys, which makes a classical key
    // exchange hold up like a hybrid. That both ends have the same key is only settled in IKE_AUTH,
    // which is encrypted, so the notify from the responder is taken as it being used. The tag is
    // only for that, an initiator's USE_PPK shows in crypto.kex.offer
    if (kexs) {
        if (flags & 0x20) {
            if (ppk)
                arkime_session_add_tag(session, "isakmp:use-ppk");
            if (ppk && (kexs & ARKIME_KEX_CLASSICAL))
                kexs = (kexs & ~ARKIME_KEX_CLASSICAL) | ARKIME_KEX_HYBRID;
            arkime_session_add_kex(session, kexs);
        } else {
            if (ppk && (kexs & ARKIME_KEX_CLASSICAL))
                kexs |= ARKIME_KEX_HYBRID;
            arkime_session_add_kex_offer(session, kexs);
        }
    }

    return 0;
}

/******************************************************************************/
LOCAL void ike_udp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (arkime_session_has_protocol(session, "isakmp"))
        return;

    BSB bsb;
    BSB_INIT(bsb, data, len);

    // NAT-T on port 4500
    if (session->port1 == 4500 || session->port2 == 4500) {
        uint32_t nattMarker = 0;
        BSB_IMPORT_u32(bsb, nattMarker);
        if (BSB_IS_ERROR(bsb) || nattMarker != 0)
            return;
    }

    if (BSB_REMAINING(bsb) < 28)
        return;

    BSB_IMPORT_skip(bsb, 17);
    uint8_t version = 0;
    BSB_IMPORT_u08(bsb, version);
    int majorVersion = (version >> 4) & 0x0f;
    if (majorVersion != 1 && majorVersion != 2)
        return;

    uint8_t exchangeType = 0;
    BSB_IMPORT_u08(bsb, exchangeType);
    if (majorVersion == 1) {
        if (exchangeType > 5 && exchangeType < 32)
            return;
        if (exchangeType > 33 && exchangeType < 240)
            return;
    } else {
        if (exchangeType < 34 || exchangeType > 37)
            return;
    }

    uint8_t flags = 0;
    BSB_IMPORT_u08(bsb, flags);
    if (majorVersion == 1) {
        if (flags & 0xf8)
            return;
    } else {
        if (flags & 0xc7)
            return;
    }

    arkime_session_add_protocol(session, "isakmp");
    arkime_parsers_register(session, ike_udp_parser, 0, 0);
}

/******************************************************************************/
void arkime_parser_init()
{
    initiatorSpiField = arkime_field_define("isakmp", "termfield",
                                            "isakmp.initiator-spi", "Initiator SPI", "isakmp.initiatorSpi",
                                            "ISAKMP initiator security parameter index",
                                            ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT, (char *)NULL);

    responderSpiField = arkime_field_define("isakmp", "termfield",
                                            "isakmp.responder-spi", "Responder SPI", "isakmp.responderSpi",
                                            "ISAKMP responder security parameter index",
                                            ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT, (char *)NULL);

    versionField = arkime_field_define("isakmp", "termfield",
                                       "isakmp.version", "Version", "isakmp.version",
                                       "ISAKMP version",
                                       ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT, (char *)NULL);

    exchangeTypeField = arkime_field_define("isakmp", "termfield",
                                            "isakmp.exchange-type", "Exchange Type", "isakmp.exchangeType",
                                            "ISAKMP exchange type",
                                            ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT, (char *)NULL);

    vendorIdField = arkime_field_define("isakmp", "termfield",
                                        "isakmp.vendor-id", "Vendor ID", "isakmp.vendorId",
                                        "ISAKMP vendor identifier",
                                        ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT, (char *)NULL);

    encryptionField = arkime_field_define("isakmp", "termfield",
                                          "isakmp.encryption", "Encryption", "isakmp.encryption",
                                          "ISAKMP encryption algorithm",
                                          ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT, (char *)NULL);

    hashField = arkime_field_define("isakmp", "termfield",
                                    "isakmp.hash", "Hash/PRF", "isakmp.hash",
                                    "ISAKMP hash or PRF algorithm",
                                    ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT, (char *)NULL);

    dhGroupField = arkime_field_define("isakmp", "termfield",
                                       "isakmp.dh-group", "DH Group", "isakmp.dhGroup",
                                       "ISAKMP Diffie-Hellman group or key exchange method, including IKEv2 additional key exchanges",
                                       ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT, (char *)NULL);

    authMethodField = arkime_field_define("isakmp", "termfield",
                                          "isakmp.auth-method", "Auth Method", "isakmp.authMethod",
                                          "ISAKMP authentication method",
                                          ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT, (char *)NULL);

    tls_process_single_certificate_func = arkime_parsers_get_named_func("tls_process_single_certificate");

    arkime_parsers_classifier_register_port("isakmp", NULL, 500, ARKIME_PARSERS_PORT_UDP, ike_udp_classify);
    arkime_parsers_classifier_register_port("isakmp", NULL, 4500, ARKIME_PARSERS_PORT_UDP, ike_udp_classify);
}
