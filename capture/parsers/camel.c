/* camel.c - CAMEL/CAP parser for SS7/SIGTRAN
 *
 * Handles TCAP messages containing CAP/CAMEL operations.
 * Registers as a sub-parser with tcap using CAMEL application context OIDs.
 *
 * Copyright 2026 Andy Wick. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "arkime.h"

extern ArkimeConfig_t        config;

LOCAL int camelOpField;
LOCAL int camelCallingField;
LOCAL int camelCalledField;
LOCAL int camelImsiField;

// CAP/CAMEL Operation Codes (from 3GPP TS 29.078, CAP-operationcodes)
LOCAL const char *camel_op_names[] = {
    [0]  = "initialDP",
    [16] = "assistRequestInstructions",
    [17] = "establishTemporaryConnection",
    [18] = "disconnectForwardConnection",
    [19] = "connectToResource",
    [20] = "connect",
    [22] = "releaseCall",
    [23] = "requestReportBCSMEvent",
    [24] = "eventReportBCSM",
    [27] = "collectInformation",
    [31] = "continue",
    [32] = "initiateCallAttempt",
    [33] = "resetTimer",
    [34] = "furnishChargingInformation",
    [35] = "applyCharging",
    [36] = "applyChargingReport",
    [41] = "callGap",
    [44] = "callInformationReport",
    [45] = "callInformationRequest",
    [46] = "sendChargingInformation",
    [47] = "playAnnouncement",
    [48] = "promptAndCollectUserInformation",
    [49] = "specializedResourceReport",
    [53] = "cancel",
    [55] = "activityTest",
    [60] = "initialDPSMS",               // SMS operations
    [61] = "furnishChargingInformationSMS",
    [62] = "connectSMS",
    [63] = "requestReportSMSEvent",
    [64] = "eventReportSMS",
    [65] = "continueSMS",
    [66] = "releaseSMS",
    [67] = "resetTimerSMS",
    [70] = "activityTestGPRS",           // GPRS operations
    [71] = "applyChargingGPRS",
    [72] = "applyChargingReportGPRS",
    [73] = "cancelGPRS",
    [74] = "connectGPRS",
    [75] = "continueGPRS",
    [76] = "entityReleasedGPRS",
    [77] = "furnishChargingInformationGPRS",
    [78] = "initialDPGPRS",
    [79] = "releaseGPRS",
    [80] = "eventReportGPRS",
    [81] = "requestReportGPRSEvent",
    [82] = "resetTimerGPRS",
    [83] = "sendChargingInformationGPRS",
    [86] = "dFCWithArgument",
    [88] = "continueWithArgument",
    [90] = "disconnectLeg",
    [93] = "moveLeg",
    [95] = "splitLeg",
    [96] = "entityReleased",
    [97] = "playTone",
};

/******************************************************************************/
// Decode TBCD (Telephony BCD) to string
LOCAL void decode_tbcd(const uint8_t *data, int len, BSB *bsb)
{
    for (int i = 0; i < len && !BSB_IS_ERROR(*bsb) && BSB_REMAINING(*bsb) > 0; i++) {
        uint8_t lo = data[i] & 0x0f;
        uint8_t hi = (data[i] >> 4) & 0x0f;

        if (lo < 10) {
            BSB_EXPORT_u08(*bsb, '0' + lo);
        } else if (lo == 0x0a) {
            BSB_EXPORT_u08(*bsb, '*');
        } else if (lo == 0x0b) {
            BSB_EXPORT_u08(*bsb, '#');
        } else if (lo == 0x0f) {
            break;
        }

        if (hi < 10) {
            BSB_EXPORT_u08(*bsb, '0' + hi);
        } else if (hi == 0x0a) {
            BSB_EXPORT_u08(*bsb, '*');
        } else if (hi == 0x0b) {
            BSB_EXPORT_u08(*bsb, '#');
        } else if (hi == 0x0f) {
            break;
        }
    }
    BSB_EXPORT_u08(*bsb, 0);
}

/******************************************************************************/
// Parse CAP InitialDP parameters
LOCAL void camel_parse_cap_params(ArkimeSession_t *session, const uint8_t *data, int len)
{
    BSB bsb;
    BSB_INIT(bsb, data, len);
    char numBuf[32];
    BSB numbsb;

    while (BSB_REMAINING(bsb) >= 2) {
        int tag = 0;
        uint8_t tagByte = 0, tagLen = 0;
        BSB_IMPORT_u08(bsb, tagByte);

        if ((tagByte & 0x1f) == 0x1f) {
            tag = tagByte;
            do {
                if (BSB_IS_ERROR(bsb) || BSB_REMAINING(bsb) == 0)
                    return;
                BSB_IMPORT_u08(bsb, tagByte);
                tag = (tag << 8) | tagByte;
            } while (tagByte & 0x80);
        } else {
            tag = tagByte;
        }

        BSB_IMPORT_u08(bsb, tagLen);

        uint32_t ulen = tagLen;
        if (tagLen & 0x80) {
            int numBytes = tagLen & 0x7f;
            if (numBytes > 4)
                break;
            ulen = 0;
            for (int i = 0; i < numBytes && BSB_REMAINING(bsb) > 0; i++) {
                uint8_t b = 0;
                BSB_IMPORT_u08(bsb, b);
                ulen = (ulen << 8) | b;
            }
        }

        if (BSB_IS_ERROR(bsb) || ulen > (uint32_t)BSB_REMAINING(bsb))
            break;
        int lenVal = ulen;

        const uint8_t *valData = BSB_WORK_PTR(bsb);

        switch (tag) {
        case 0x82: // [2] calledPartyNumber
        case 0xA2:
            if (lenVal > 2) {
                // ISUP Q.763 format: 2 fixed header bytes; 0x80 in byte 0 is the
                // odd digit-count indicator (last high nibble is filler)
                BSB_INIT(numbsb, numBuf, sizeof(numBuf));
                decode_tbcd(valData + 2, lenVal - 2, &numbsb);
                int digits = (lenVal - 2) * 2 - ((valData[0] & 0x80) ? 1 : 0);
                if (digits < (int)sizeof(numBuf))
                    numBuf[digits] = 0;
                if (numBuf[0] && !BSB_IS_ERROR(numbsb))
                    arkime_field_string_add(camelCalledField, session, numBuf, -1, TRUE);
            }
            break;

        case 0x83: // [3] callingPartyNumber
        case 0xA3:
            if (lenVal > 2) {
                // ISUP Q.763 format, same as calledPartyNumber above
                BSB_INIT(numbsb, numBuf, sizeof(numBuf));
                decode_tbcd(valData + 2, lenVal - 2, &numbsb);
                int digits = (lenVal - 2) * 2 - ((valData[0] & 0x80) ? 1 : 0);
                if (digits < (int)sizeof(numBuf))
                    numBuf[digits] = 0;
                if (numBuf[0] && !BSB_IS_ERROR(numbsb))
                    arkime_field_string_add(camelCallingField, session, numBuf, -1, TRUE);
            }
            break;

        case 0x8A: // [10] iMSI
        case 0xAA:
        case 0x9f32: // [50] iMSI (long form)
            if (lenVal >= 3 && lenVal <= 8) {
                BSB_INIT(numbsb, numBuf, sizeof(numBuf));
                decode_tbcd(valData, lenVal, &numbsb);
                if (numBuf[0] && !BSB_IS_ERROR(numbsb))
                    arkime_field_string_add(camelImsiField, session, numBuf, -1, TRUE);
            }
            break;
        }

        BSB_IMPORT_skip(bsb, lenVal);
    }
}

/******************************************************************************/
// Parse TCAP components and extract operation codes
LOCAL int camel_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int len, int UNUSED(which))
{
    const int *opcodeField = uw;

    if (len < 2)
        return 0;

    int foundOpcode = 0;
    BSB bsb;
    BSB_INIT(bsb, data, len);

    // Skip transaction portion tag and length
    uint8_t tag = 0, lenByte = 0;
    BSB_IMPORT_u08(bsb, tag);
    const uint8_t txTag = tag;
    BSB_IMPORT_u08(bsb, lenByte);
    if (lenByte & 0x80) {
        int numBytes = lenByte & 0x7f;
        BSB_IMPORT_skip(bsb, numBytes);
    }

    // Look for component portion (tag 0x6C)
    while (BSB_REMAINING(bsb) >= 2) {
        BSB_IMPORT_u08(bsb, tag);
        BSB_IMPORT_u08(bsb, lenByte);

        uint32_t elemLen = lenByte;
        if (lenByte & 0x80) {
            int numBytes = lenByte & 0x7f;
            if (numBytes == 0 || numBytes > 3)
                return 0;
            elemLen = 0;
            for (int i = 0; i < numBytes && BSB_REMAINING(bsb) > 0; i++) {
                uint8_t b = 0;
                BSB_IMPORT_u08(bsb, b);
                elemLen = (elemLen << 8) | b;
            }
        }

        if (BSB_IS_ERROR(bsb))
            return 0;

        if (tag == 0x6C) {
            BSB compBsb;
            BSB_IMPORT_bsb(bsb, compBsb, MIN(elemLen, BSB_REMAINING(bsb)));

            while (BSB_REMAINING(compBsb) >= 4) {
                uint8_t compTag = 0;
                BSB_IMPORT_u08(compBsb, compTag);
                BSB_IMPORT_u08(compBsb, lenByte);

                uint32_t compLen = lenByte;
                if (lenByte & 0x80) {
                    int numBytes = lenByte & 0x7f;
                    if (numBytes == 0 || numBytes > 3)
                        break;
                    compLen = 0;
                    for (int i = 0; i < numBytes && BSB_REMAINING(compBsb) > 0; i++) {
                        uint8_t b = 0;
                        BSB_IMPORT_u08(compBsb, b);
                        compLen = (compLen << 8) | b;
                    }
                }

                if (compTag == 0xA1 || compTag == 0xA2) {
                    BSB invBsb;
                    BSB_IMPORT_bsb(compBsb, invBsb, MIN(compLen, BSB_REMAINING(compBsb)));

                    int currentOpcode = -1;
                    int sawInvokeId = 0;
                    while (BSB_REMAINING(invBsb) >= 3) {
                        uint8_t invTag = 0;
                        BSB_IMPORT_u08(invBsb, invTag);
                        BSB_IMPORT_u08(invBsb, lenByte);

                        uint32_t invLen = lenByte;
                        if (lenByte & 0x80) {
                            int numBytes = lenByte & 0x7f;
                            if (numBytes == 0 || numBytes > 3)
                                break;
                            invLen = 0;
                            for (int i = 0; i < numBytes && BSB_REMAINING(invBsb) > 0; i++) {
                                uint8_t b = 0;
                                BSB_IMPORT_u08(invBsb, b);
                                invLen = (invLen << 8) | b;
                            }
                        }

                        if (invTag == 0x02 && invLen >= 1 && invLen <= 2 && !sawInvokeId) {
                            // The first INTEGER in an Invoke/ReturnResult component is the
                            // invokeID (ITU-T Q.773), not the operationCode; skip it so it
                            // isn't mis-recorded as a camel.op / tcap.opcode value.
                            sawInvokeId = 1;
                            BSB_IMPORT_skip(invBsb, invLen);
                        } else if (invTag == 0x02 && invLen >= 1 && invLen <= 2) {
                            int opcode = 0;
                            for (uint32_t i = 0; i < invLen && BSB_REMAINING(invBsb) > 0; i++) {
                                uint8_t b = 0;
                                BSB_IMPORT_u08(invBsb, b);
                                opcode = (opcode << 8) | b;
                            }
                            if (opcodeField)
                                arkime_field_int_add(*opcodeField, session, opcode);
                            if (opcode >= 0 && (size_t)opcode < ARRAY_LEN(camel_op_names) && camel_op_names[opcode]) {
                                arkime_field_string_add(camelOpField, session, camel_op_names[opcode], -1, TRUE);
                            }
                            currentOpcode = opcode;
                            foundOpcode = 1;
                        } else if (invTag == 0x30 && invLen > 0) {
                            const uint8_t *caps = 0;
                            BSB_IMPORT_ptr(invBsb, caps, invLen);
                            if (caps && (currentOpcode == 0 || currentOpcode == 60 || currentOpcode == 78)) {
                                camel_parse_cap_params(session, caps, invLen);
                            }
                        } else {
                            BSB_IMPORT_skip(invBsb, invLen);
                        }
                    }
                    continue;
                }

                BSB_IMPORT_skip(compBsb, compLen);
            }

            if (foundOpcode) {
                arkime_session_add_protocol(session, "camel");
                // TCAP End or Continue, the responder answered in the CAMEL dialogue
                if (txTag == 0x64 || txTag == 0x65)
                    arkime_session_confirm_protocol(session, "camel");
            }
            return 0;
        }

        BSB_IMPORT_skip(bsb, elemLen);
    }
    return 0;
}

/******************************************************************************/
void arkime_parser_init()
{
    // Register for CAMEL application contexts with tcap
    // CAP v1: 0.4.0.0.1.0.50.0 = 04000001003200
    // CAP v2: 0.4.0.0.1.0.50.1 = 04000001003201
    // CAP v3: 0.4.0.0.1.21.3.4 = 04000001150304
    // CAP v4: 0.4.0.0.1.23.3.4 = 04000001170304
    arkime_parsers_register_sub("tcap", "04000001003200", camel_parser, NULL);
    arkime_parsers_register_sub("tcap", "04000001003201", camel_parser, NULL);
    arkime_parsers_register_sub("tcap", "04000001150304", camel_parser, NULL);
    arkime_parsers_register_sub("tcap", "04000001170304", camel_parser, NULL);

    camelOpField = arkime_field_define("camel", "lotermfield",
                                       "camel.op", "Operation", "camel.op",
                                       "CAP/CAMEL Operation Name",
                                       ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    camelCallingField = arkime_field_define("camel", "termfield",
                                            "camel.calling", "Calling", "camel.calling",
                                            "CAP Calling Party Number",
                                            ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                            (char *)NULL);

    camelCalledField = arkime_field_define("camel", "termfield",
                                           "camel.called", "Called", "camel.called",
                                           "CAP Called Party Number",
                                           ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                           (char *)NULL);

    camelImsiField = arkime_field_define("camel", "termfield",
                                         "camel.imsi", "IMSI", "camel.imsi",
                                         "CAP IMSI",
                                         ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                         (char *)NULL);
}
