/* dnp3.c
 *
 * Copyright 2026 Andy Wick. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * DNP3 (Distributed Network Protocol 3) parser for SCADA/ICS systems
 */
#include <string.h>
#include "arkimeconfig.h"
#include "arkime.h"

extern ArkimeConfig_t        config;

LOCAL  int srcField;
LOCAL  int dstField;
LOCAL  int funcField;
LOCAL  int funcNameField;
LOCAL  int objectField;

#define DNP3_START_BYTES    0x0564
#define DNP3_MIN_LEN        10      // Start(2) + Len(1) + Ctrl(1) + Dst(2) + Src(2) + CRC(2)

// DNP3 Application Function Codes (IEEE 1815)
LOCAL const char *dnp3_func_name(uint8_t code)
{
    switch (code) {
    case 0:
        return "Confirm";
    case 1:
        return "Read";
    case 2:
        return "Write";
    case 3:
        return "Select";
    case 4:
        return "Operate";
    case 5:
        return "DirectOperate";
    case 6:
        return "DirectOperateNoAck";
    case 7:
        return "ImmediateFreeze";
    case 8:
        return "ImmediateFreezeNoAck";
    case 9:
        return "FreezeClear";
    case 10:
        return "FreezeClearNoAck";
    case 11:
        return "FreezeAtTime";
    case 12:
        return "FreezeAtTimeNoAck";
    case 13:
        return "ColdRestart";
    case 14:
        return "WarmRestart";
    case 15:
        return "InitializeData";
    case 16:
        return "InitializeApplication";
    case 17:
        return "StartApplication";
    case 18:
        return "StopApplication";
    case 19:
        return "SaveConfiguration";
    case 20:
        return "EnableUnsolicited";
    case 21:
        return "DisableUnsolicited";
    case 22:
        return "AssignClass";
    case 23:
        return "DelayMeasure";
    case 24:
        return "RecordCurrentTime";
    case 25:
        return "OpenFile";
    case 26:
        return "CloseFile";
    case 27:
        return "DeleteFile";
    case 28:
        return "GetFileInfo";
    case 29:
        return "AuthenticateFile";
    case 30:
        return "AbortFile";
    case 31:
        return "ActivateConfig";
    case 32:
        return "AuthenticateRequest";
    case 33:
        return "AuthenticateError";
    case 129:
        return "Response";
    case 130:
        return "UnsolicitedResponse";
    case 131:
        return "AuthenticateResponse";
    default:
        return NULL;
    }
}

/******************************************************************************/
// CRC-16/DNP: polynomial 0x3D65 reflected, init 0, inverted, sent low byte first
LOCAL int dnp3_crc_ok(const uint8_t *data, int len)
{
    uint16_t crc = 0;
    for (int i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++)
            crc = (crc & 1) ? (crc >> 1) ^ 0xA6BC : crc >> 1;
    }
    crc ^= 0xffff;
    return data[len] == (crc & 0xff) && data[len + 1] == (crc >> 8);
}
/******************************************************************************/
// Bits each object of a group and variation takes, 0 for the ones not known. From the object library
// of IEEE 1815-2012 (DNP3), which isn't free, Wireshark's packet-dnp.c has the same objects.
#define DNP3_MAX_VARIATION 12
LOCAL const uint8_t dnp3ObjectBits[][DNP3_MAX_VARIATION] = {
    [1] = {1, 8},
    [2] = {8, 56, 24},
    [3] = {2, 8},
    [4] = {8, 56, 24},
    [10] = {1, 8},
    [11] = {8, 56},
    [12] = {88, 88, 1},
    [13] = {8, 56},
    [20] = {40, 24, 40, 24, 32, 16, 32, 16},
    [21] = {40, 24, 40, 24, 88, 72, 88, 72, 32, 16, 32, 16},
    [22] = {40, 24, 40, 24, 88, 72, 88, 72},
    [23] = {40, 24, 40, 24, 88, 72, 88, 72},
    [30] = {40, 24, 32, 16, 40, 72},
    [31] = {40, 24, 88, 72, 32, 16, 40, 72},
    [32] = {40, 24, 88, 72, 40, 72, 88, 120},
    [33] = {40, 24, 88, 72, 40, 72, 88, 120},
    [34] = {16, 32, 32},
    [40] = {40, 24, 40, 72},
    [41] = {40, 24, 40, 72},
    [42] = {40, 24, 88, 72, 40, 72, 88, 120},
    [43] = {40, 24, 88, 72, 40, 72, 88, 120},
    [50] = {48, 80, 48, 88},
    [51] = {48, 48},
    [52] = {16, 16},
    [80] = {1},
    [101] = {16, 32, 64},
};
LOCAL int dnp3_object_bits(uint8_t group, uint8_t variation)
{
    // Octet strings and virtual terminal data, the variation is the length
    if (group >= 110 && group <= 113)
        return variation * 8;
    if (group >= ARRAY_LEN(dnp3ObjectBits) || variation == 0 || variation > DNP3_MAX_VARIATION)
        return 0;
    return dnp3ObjectBits[group][variation - 1];
}
/******************************************************************************/
// The object headers of a whole application fragment, data starts with the application control
LOCAL void dnp3_objects(ArkimeSession_t *session, const uint8_t *data, int len)
{
    BSB bsb;
    BSB_INIT(bsb, data, len);

    uint8_t func = 0;
    BSB_IMPORT_skip(bsb, 1);
    BSB_IMPORT_u08(bsb, func);
    if (func >= 129)
        BSB_IMPORT_skip(bsb, 2);  // internal indications

    // A read, freeze or assign class only names objects, a write, control or response has their data
    const gboolean hasData = (func >= 2 && func <= 6) || func >= 25;

    while (BSB_NOT_ERROR(bsb) && BSB_REMAINING(bsb) >= 3) {
        uint8_t group = 0, variation = 0, qualifier = 0;
        BSB_IMPORT_u08(bsb, group);
        BSB_IMPORT_u08(bsb, variation);
        BSB_IMPORT_u08(bsb, qualifier);

        const uint8_t prefix = (qualifier >> 4) & 0x07;
        const uint8_t range = qualifier & 0x0f;
        uint32_t      start = 0, stop = 0;
        uint64_t      count = 0;

        switch (range) {
        case 0: // start and stop
        case 3:
            BSB_IMPORT_u08(bsb, start);
            BSB_IMPORT_u08(bsb, stop);
            break;
        case 1:
        case 4:
            BSB_LIMPORT_u16(bsb, start);
            BSB_LIMPORT_u16(bsb, stop);
            break;
        case 2:
        case 5:
            BSB_LIMPORT_u32(bsb, start);
            BSB_LIMPORT_u32(bsb, stop);
            break;
        case 6: // every object
            break;
        case 7: // count
        case 0x0b:
            BSB_IMPORT_u08(bsb, count);
            break;
        case 8:
            BSB_LIMPORT_u16(bsb, count);
            break;
        case 9:
            BSB_LIMPORT_u32(bsb, count);
            break;
        default:
            return;
        }
        if (range < 6) {
            if (stop < start)
                return;
            count = (uint64_t)stop - start + 1;
        }

        if (BSB_IS_ERROR(bsb) || prefix == 7)
            return;

        char object[20];
        snprintf(object, sizeof(object), "g%uv%u", group, variation);
        arkime_field_string_add(objectField, session, object, -1, TRUE);

        // Each object has its size in front
        if (prefix >= 4) {
            for (uint64_t i = 0; i < count && BSB_NOT_ERROR(bsb) && BSB_REMAINING(bsb) > 0; i++) {
                uint32_t size = 0;
                if (prefix == 4)
                    BSB_IMPORT_u08(bsb, size);
                else if (prefix == 5)
                    BSB_LIMPORT_u16(bsb, size);
                else
                    BSB_LIMPORT_u32(bsb, size);
                if (size > BSB_REMAINING(bsb))
                    return;
                BSB_IMPORT_skip(bsb, size);
            }
            continue;
        }

        // The time of a freeze at time is data, the counters to freeze aren't
        int bits = 0;
        if ((hasData || (group == 50 && (func == 11 || func == 12))) && count > 0) {
            bits = dnp3_object_bits(group, variation);
            if (bits == 0)
                return;
        }

        const int indexLen = prefix == 3 ? 4 : prefix;
        uint64_t  size;
        if (indexLen)
            size = count * (indexLen + (bits + 7) / 8);
        else
            size = (count * bits + 7) / 8;
        if (size > (uint64_t)BSB_REMAINING(bsb))
            return;
        BSB_IMPORT_skip(bsb, size);
    }
}
/******************************************************************************/
// An application fragment is at most 2048 bytes by default, larger ones only have what fits decoded
#define DNP3_MAX_FRAGMENT 4096
typedef struct {
    ArkimeParserBuf_t *pb;           // TCP only
    GByteArray        *fragment[2];  // application fragment being put back together
    uint8_t            seq[2];       // transport sequence number the next segment has
} DNP3Info_t;
/******************************************************************************/
LOCAL void dnp3_free(ArkimeSession_t UNUSED(*session), void *uw)
{
    DNP3Info_t *info = uw;

    if (info->pb)
        arkime_parser_buf_free(info->pb);
    for (int i = 0; i < 2; i++) {
        if (info->fragment[i])
            g_byte_array_free(info->fragment[i], TRUE);
    }
    ARKIME_TYPE_FREE(DNP3Info_t, info);
}
/******************************************************************************/
// Put the segments of an application fragment back together, user is the transport header,
// the segment and a CRC after every 16 bytes
LOCAL void dnp3_segment(ArkimeSession_t *session, DNP3Info_t *info, int which, const uint8_t *user, int userDataLen)
{
    uint8_t segment[256];
    int     len = 0;

    while (len < userDataLen) {
        const int blockLen = MIN(userDataLen - len, 16);
        // Without a block the rest of the fragment can't be decoded
        if (!dnp3_crc_ok(user, blockLen))
            break;
        memcpy(segment + len, user, blockLen);
        user += blockLen + 2;
        len += blockLen;
    }
    if (len == 0)
        return;

    const gboolean first = (segment[0] & 0x40) != 0;
    // A bad one in the middle is sent again
    if (!first && len < userDataLen)
        return;
    const gboolean final = (segment[0] & 0x80) != 0 || len < userDataLen;
    const uint8_t  seq = segment[0] & 0x3f;
    GByteArray    *fragment = info->fragment[which];

    if (first) {
        if (final) {
            dnp3_objects(session, segment + 1, len - 1);
            return;
        }
        if (!fragment)
            fragment = info->fragment[which] = g_byte_array_new();
        g_byte_array_set_size(fragment, 0);
    } else if (!fragment || fragment->len == 0) {
        return;
    } else if (seq != info->seq[which]) {
        // A repeated segment is ignored, a missing one ends what can be decoded
        if (seq == ((info->seq[which] - 1) & 0x3f))
            return;
        dnp3_objects(session, fragment->data, fragment->len);
        g_byte_array_set_size(fragment, 0);
        return;
    }

    g_byte_array_append(fragment, segment + 1, len - 1);
    info->seq[which] = (seq + 1) & 0x3f;

    if (final || fragment->len >= DNP3_MAX_FRAGMENT) {
        dnp3_objects(session, fragment->data, fragment->len);
        g_byte_array_set_size(fragment, 0);
    }
}
/******************************************************************************/
LOCAL void dnp3_parse_frame(ArkimeSession_t *session, DNP3Info_t *info, int which, const uint8_t *frame, BSB *bsb, int userDataLen)
{
    uint8_t ctrl = 0;
    BSB_IMPORT_u08(*bsb, ctrl);

    // DIR and PRM clear is a secondary frame from an outstation, like a link status reply
    if (!(ctrl & 0xc0) && dnp3_crc_ok(frame, 8))
        arkime_session_confirm_protocol(session, "dnp3");

    uint16_t dst = 0, src = 0;
    BSB_LIMPORT_u16(*bsb, dst);
    BSB_LIMPORT_u16(*bsb, src);

    arkime_field_int_add(srcField, session, src);
    arkime_field_int_add(dstField, session, dst);

    // Skip header CRC (2 bytes) to get to transport + application layer
    BSB_IMPORT_skip(*bsb, 2);

    // Only primary frames with a user data link function (3 confirmed, 4
    // unconfirmed) carry a transport segment. The transport header, app control
    // and function code all fall in the first 16 byte block, ahead of its CRC.
    const uint8_t linkFunc = ctrl & 0x0f;
    if (!(ctrl & 0x40) || (linkFunc != 3 && linkFunc != 4) || userDataLen < 2)
        return;

    // A first block that fails its CRC is dropped, as Wireshark and Zeek do
    const int blockLen = MIN(userDataLen, 16);
    if (BSB_REMAINING(*bsb) < blockLen + 2 || !dnp3_crc_ok(BSB_WORK_PTR(*bsb), blockLen))
        return;

    dnp3_segment(session, info, which, BSB_WORK_PTR(*bsb), userDataLen);
    if (userDataLen < 3)
        return;

    uint8_t transport = 0;
    BSB_IMPORT_u08(*bsb, transport);

    // Only the first segment (FIR) of an application fragment starts with the
    // application header, the rest continue the fragment's objects
    if (transport & 0x40) {
        BSB_IMPORT_skip(*bsb, 1);  // app control

        uint8_t funcCode = 0;
        BSB_IMPORT_u08(*bsb, funcCode);

        if (BSB_IS_ERROR(*bsb))
            return;

        arkime_field_int_add(funcField, session, funcCode);
        if (funcCode >= 129 && funcCode <= 131)
            arkime_session_confirm_protocol(session, "dnp3");
        const char *fname = dnp3_func_name(funcCode);
        if (fname) {
            arkime_field_string_add(funcNameField, session, fname, -1, TRUE);
        }
    }
}
/******************************************************************************/
LOCAL int dnp3_tcp_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int len, int which)
{
    DNP3Info_t        *info = uw;
    ArkimeParserBuf_t *dnp3 = info->pb;

    if (arkime_parser_buf_add(dnp3, which, data, len) < 0) {
        arkime_session_add_tag(session, "dnp3:frame-too-long");
        return ARKIME_PARSER_UNREGISTER;
    }

    while (dnp3->len[which] >= DNP3_MIN_LEN) {
        BSB bsb;
        BSB_INIT(bsb, dnp3->buf[which], dnp3->len[which]);

        uint16_t start = 0;
        BSB_IMPORT_u16(bsb, start);

        if (start != DNP3_START_BYTES) {
            // Lost sync, try to find start bytes
            const uint8_t *buf = dnp3->buf[which];
            int bufLen = dnp3->len[which];
            int i;
            for (i = 1; i < bufLen - 1; i++) {
                if (buf[i] == 0x05 && buf[i + 1] == 0x64) {
                    break;
                }
            }
            if (i >= bufLen - 1) {
                arkime_parser_buf_del(dnp3, which, bufLen - 1);
                return 0;
            }
            arkime_parser_buf_del(dnp3, which, i);
            continue;
        }

        uint8_t pduLen = 0;
        BSB_IMPORT_u08(bsb, pduLen);

        if (pduLen < 5) {
            // Invalid length
            arkime_parser_buf_del(dnp3, which, 2);
            continue;
        }

        // Calculate total frame length: 10 bytes header + user data with CRCs
        // Every 16 bytes of user data has a 2-byte CRC
        int userDataLen = pduLen - 5;  // Subtract ctrl(1) + dst(2) + src(2)
        int numCrcBlocks = (userDataLen + 15) / 16;
        int totalLen = 10 + userDataLen + (numCrcBlocks * 2);

        if (totalLen > (int)dnp3->len[which]) {
            return 0;  // Need more data
        }

        // Bound a BSB to just this frame so the parser can't read into the next
        // buffered frame, then skip the start bytes (2) and length (1).
        BSB fbsb;
        BSB_INIT(fbsb, dnp3->buf[which], totalLen);
        BSB_IMPORT_skip(fbsb, 3);
        dnp3_parse_frame(session, info, which, dnp3->buf[which], &fbsb, userDataLen);

        arkime_parser_buf_del(dnp3, which, totalLen);
    }

    return 0;
}
/******************************************************************************/
LOCAL int dnp3_udp_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int len, int which)
{
    if (len < DNP3_MIN_LEN) {
        return 0;
    }

    BSB bsb;
    BSB_INIT(bsb, data, len);

    uint16_t start = 0;
    BSB_IMPORT_u16(bsb, start);

    if (start != DNP3_START_BYTES) {
        return 0;
    }

    uint8_t pduLen = 0;
    BSB_IMPORT_u08(bsb, pduLen);

    if (pduLen < 5) {
        return 0;
    }

    int userDataLen = pduLen - 5;
    int numCrcBlocks = (userDataLen + 15) / 16;
    int totalLen = 10 + userDataLen + (numCrcBlocks * 2);
    if (totalLen > len) {
        return 0;
    }

    // Bound a BSB to just this frame, then skip start bytes (2) and length (1).
    BSB fbsb;
    BSB_INIT(fbsb, data, totalLen);
    BSB_IMPORT_skip(fbsb, 3);
    dnp3_parse_frame(session, uw, which, data, &fbsb, userDataLen);

    return 0;
}
/******************************************************************************/
LOCAL void dnp3_tcp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void UNUSED(*uw))
{
    if (len < DNP3_MIN_LEN) {
        return;
    }

    // Check for DNP3 start bytes: 0x05 0x64
    if (data[0] != 0x05 || data[1] != 0x64) {
        return;
    }

    uint8_t pduLen = data[2];
    if (pduLen < 5) {
        return;
    }

    if (arkime_session_has_protocol(session, "dnp3")) {
        return;
    }
    arkime_session_add_protocol(session, "dnp3");

    DNP3Info_t *info = ARKIME_TYPE_ALLOC0(DNP3Info_t);
    info->pb = arkime_parser_buf_create();
    arkime_parsers_register(session, dnp3_tcp_parser, info, dnp3_free);
}
/******************************************************************************/
LOCAL void dnp3_udp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void UNUSED(*uw))
{
    if (len < DNP3_MIN_LEN) {
        return;
    }

    // Check for DNP3 start bytes: 0x05 0x64
    if (data[0] != 0x05 || data[1] != 0x64) {
        return;
    }

    uint8_t pduLen = data[2];
    if (pduLen < 5) {
        return;
    }

    if (arkime_session_has_protocol(session, "dnp3")) {
        return;
    }
    arkime_session_add_protocol(session, "dnp3");

    arkime_parsers_register(session, dnp3_udp_parser, ARKIME_TYPE_ALLOC0(DNP3Info_t), dnp3_free);
}
/******************************************************************************/
void arkime_parser_init()
{
    // Byte-based classifier for DNP3 on any port
    arkime_parsers_classifier_register_tcp("dnp3", NULL, 0, (const uint8_t *)"\x05\x64", 2, dnp3_tcp_classify);
    arkime_parsers_classifier_register_udp("dnp3", NULL, 0, (const uint8_t *)"\x05\x64", 2, dnp3_udp_classify);

    srcField = arkime_field_define("dnp3", "integer",
                                   "dnp3.src", "DNP3 Source Address", "dnp3.src",
                                   "DNP3 Source Addresses",
                                   ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                   (char *)NULL);

    dstField = arkime_field_define("dnp3", "integer",
                                   "dnp3.dst", "DNP3 Destination Address", "dnp3.dst",
                                   "DNP3 Destination Addresses",
                                   ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                   (char *)NULL);

    funcField = arkime_field_define("dnp3", "integer",
                                    "dnp3.func", "DNP3 Function Code", "dnp3.func",
                                    "DNP3 Function Codes",
                                    ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                    (char *)NULL);

    funcNameField = arkime_field_define("dnp3", "termfield",
                                        "dnp3.funcName", "DNP3 Function Name", "dnp3.funcName",
                                        "DNP3 Function Code Names (Read, Write, DirectOperate, Response, etc)",
                                        ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                        (char *)NULL);

    objectField = arkime_field_define("dnp3", "termfield",
                                      "dnp3.object", "DNP3 Object", "dnp3.object",
                                      "DNP3 objects by group and variation, g12v1 is a control relay output block",
                                      ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);
}
