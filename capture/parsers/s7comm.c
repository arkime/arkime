/* s7comm.c
 *
 * Copyright 2026 Andy Wick. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * S7comm/S7comm-plus parser for Siemens S7 PLC communication
 * Protocol stack: TCP -> TPKT -> COTP -> S7comm/S7comm-plus
 */
#include <string.h>
#include "arkimeconfig.h"
#include "arkime.h"

extern ArkimeConfig_t        config;

LOCAL  int rosctrField;
LOCAL  int funcField;
LOCAL  int funcNameField;
LOCAL  int pduRefField;
LOCAL  int errorClassField;
LOCAL  int errorCodeField;
LOCAL  int s7plusOpcodeField;
LOCAL  int cotpPduTypeField;
LOCAL  int cotpSrcTsapField;
LOCAL  int cotpDstTsapField;
LOCAL  int cotpClassField;

/* Set when the session should be tagged as COTP/ISO-on-TCP even if no
 * S7comm payload is ever seen (ISO-on-TCP registered port) */
#define S7COMM_FLAG_COTP 0x01

/* TPKT header: version(1) + reserved(1) + length(2) = 4 bytes */
#define TPKT_HDR_LEN    4

/* Minimum S7comm header: protocol_id(1) + rosctr(1) + redundancy(2) + pdu_ref(2) + param_len(2) + data_len(2) = 10 */
#define S7COMM_HDR_LEN  10

/* S7comm protocol IDs */
#define S7COMM_PROTOCOL_ID      0x32
#define S7COMM_PLUS_PROTOCOL_ID 0x72

// COTP/ISO 8073 TPDU codes (high nibble of the TPDU code byte)
LOCAL const char *cotp_pdu_name(uint8_t pduType)
{
    switch (pduType) {
    case 0x01:
        return "ED";
    case 0x02:
        return "EA";
    case 0x05:
        return "RJ";
    case 0x06:
        return "AK";
    case 0x07:
        return "ER";
    case 0x08:
        return "DR";
    case 0x0c:
        return "DC";
    case 0x0d:
        return "CC";
    case 0x0e:
        return "CR";
    case 0x0f:
        return "DT";
    default:
        return NULL;
    }
}
/******************************************************************************/
// hdr/hdrLen is the COTP header after the length indicator and TPDU code bytes
LOCAL void s7comm_cotp_parse(ArkimeSession_t *session, ArkimeParserBuf_t *buf, uint8_t pduType, const uint8_t *hdr, int hdrLen)
{
    // Only claim COTP on the ISO-on-TCP port or once S7comm is confirmed, so
    // that RDP and other TPKT users aren't tagged
    if (!(buf->flags & S7COMM_FLAG_COTP) &&
        !arkime_session_has_protocol(session, "s7comm") &&
        !arkime_session_has_protocol(session, "s7comm-plus"))
        return;

    if (!arkime_session_has_protocol(session, "cotp"))
        arkime_session_add_protocol(session, "cotp");

    const char *name = cotp_pdu_name(pduType);
    if (name)
        arkime_field_string_add(cotpPduTypeField, session, name, -1, TRUE);

    // Only CR/CC carry refs, class and the variable part with the TSAPs
    if (pduType != 0x0e && pduType != 0x0d)
        return;

    // dst_ref(2) + src_ref(2) + class/option(1)
    if (hdrLen < 5)
        return;

    arkime_field_int_add(cotpClassField, session, hdr[4] >> 4);

    int offset = 5;
    while (offset + 2 <= hdrLen) {
        uint8_t paramCode = hdr[offset];
        uint8_t paramLen  = hdr[offset + 1];

        if (offset + 2 + paramLen > hdrLen)
            return;

        if ((paramCode == 0xc1 || paramCode == 0xc2) && paramLen > 0) {
            // TSAPs are normally 2 bytes (rack/slot), cap so a long one
            // can't overflow the hex buffer
            int tsapLen = MIN(paramLen, 8);
            char tsap[17];
            for (int i = 0; i < tsapLen; i++) {
                snprintf(tsap + i * 2, 3, "%02x", hdr[offset + 2 + i]);
            }
            arkime_field_string_add(paramCode == 0xc1 ? cotpSrcTsapField : cotpDstTsapField,
                                    session, tsap, tsapLen * 2, TRUE);
        }

        offset += 2 + paramLen;
    }
}
/******************************************************************************/
// S7comm Job/Ack_Data function codes
LOCAL const char *s7comm_func_name(uint8_t code)
{
    switch (code) {
    case 0x00:
        return "CPU services";
    case 0x04:
        return "Read Var";
    case 0x05:
        return "Write Var";
    case 0x1a:
        return "Request download";
    case 0x1b:
        return "Download block";
    case 0x1c:
        return "Download ended";
    case 0x1d:
        return "Start upload";
    case 0x1e:
        return "Upload";
    case 0x1f:
        return "End upload";
    case 0x28:
        return "PLC Control";
    case 0x29:
        return "PLC Stop";
    case 0xf0:
        return "Setup communication";
    default:
        return NULL;
    }
}

/******************************************************************************/
LOCAL void s7comm_parse_pdu(ArkimeSession_t *session, BSB *bsb)
{
    const int pduLen = BSB_REMAINING(*bsb);

    uint8_t protocolId = 0;
    BSB_IMPORT_u08(*bsb, protocolId);

    if (BSB_IS_ERROR(*bsb))
        return;

    if (protocolId == S7COMM_PROTOCOL_ID) {
        if (pduLen < S7COMM_HDR_LEN)
            return;

        /* Check the header adds up before claiming the protocol. Plenty of
         * other things ride on ISO-on-TCP, MMS and ICCP/TASE.2 among them, and
         * a payload that happens to start with 0x32 would otherwise be called
         * S7comm and have nonsense read out of it. */
        const uint8_t *h = BSB_WORK_PTR(*bsb); /* rosctr onwards */

        if (h[0] != 0x01 && h[0] != 0x02 && h[0] != 0x03 && h[0] != 0x07)
            return;

        const uint16_t hdrParamLen = (h[5] << 8) | h[6];
        const uint16_t hdrDataLen  = (h[7] << 8) | h[8];
        /* Ack and Ack_Data carry two more header bytes */
        const int hdrLen = S7COMM_HDR_LEN + ((h[0] == 0x02 || h[0] == 0x03) ? 2 : 0);

        if (hdrLen + hdrParamLen + hdrDataLen != pduLen)
            return;

        if (!arkime_session_has_protocol(session, "s7comm"))
            arkime_session_add_protocol(session, "s7comm");

        uint8_t rosctr = 0;
        BSB_IMPORT_u08(*bsb, rosctr);
        arkime_field_int_add(rosctrField, session, rosctr);

        BSB_IMPORT_skip(*bsb, 2); // redundancy identification

        uint16_t pduRef = 0;
        BSB_IMPORT_u16(*bsb, pduRef);
        arkime_field_int_add(pduRefField, session, pduRef);

        uint16_t paramLen = 0;
        BSB_IMPORT_u16(*bsb, paramLen);
        BSB_IMPORT_skip(*bsb, 2); // data length

        if (BSB_IS_ERROR(*bsb))
            return;

        // Ack (0x02) and Ack_Data (0x03) have error class and error code
        if (rosctr == 0x02 || rosctr == 0x03) {
            uint8_t errorClass = 0, errorCode = 0;
            BSB_IMPORT_u08(*bsb, errorClass);
            BSB_IMPORT_u08(*bsb, errorCode);
            if (errorClass != 0)
                arkime_field_int_add(errorClassField, session, errorClass);
            if (errorCode != 0)
                arkime_field_int_add(errorCodeField, session, errorCode);
        }

        // Parse function code from parameter area
        if (paramLen >= 1 && BSB_REMAINING(*bsb) >= 1) {
            uint8_t funcCode = 0;
            BSB_IMPORT_u08(*bsb, funcCode);
            arkime_field_int_add(funcField, session, funcCode);
            const char *fname = s7comm_func_name(funcCode);
            if (fname) {
                arkime_field_string_add(funcNameField, session, fname, -1, TRUE);
            }
        }
    } else if (protocolId == S7COMM_PLUS_PROTOCOL_ID) {
        /* Same again: version plus a length that has to match the PDU */
        if (pduLen < 4)
            return;

        const uint8_t *h = BSB_WORK_PTR(*bsb); /* version onwards */

        /* Versions 1 to 3 are what every S7comm-plus PDU in the captures we
         * have uses. Keeping it narrow is what stops MMS and ICCP/TASE.2
         * payloads that happen to start with 0x72 being claimed, so don't
         * widen it without traffic that shows another version is real. */
        if (h[0] < 1 || h[0] > 3)
            return;

        /* The 4 byte header plus the data, and usually a 4 byte trailer as
         * well, which real S7comm-plus frames nearly always carry */
        const uint16_t plusDataLen = (h[1] << 8) | h[2];

        if (pduLen != 4 + plusDataLen && pduLen != 8 + plusDataLen)
            return;

        if (!arkime_session_has_protocol(session, "s7comm-plus"))
            arkime_session_add_protocol(session, "s7comm-plus");

        BSB_IMPORT_skip(*bsb, 1); // version
        BSB_IMPORT_skip(*bsb, 2); // length

        /* Only version 3 carries the integrity part, a digest length byte
         * and that many digest bytes, in front of the opcode. Versions 1 and
         * 2 start with the opcode, so reading a digest length there took the
         * opcode itself as a length and skipped past the data. */
        if (h[0] == 3) {
            uint8_t digestLen = 0;
            BSB_IMPORT_u08(*bsb, digestLen);

            if (BSB_IS_ERROR(*bsb))
                return;

            BSB_IMPORT_skip(*bsb, digestLen);
        }

        if (BSB_REMAINING(*bsb) >= 1) {
            uint8_t opcode = 0;
            BSB_IMPORT_u08(*bsb, opcode);
            arkime_field_int_add(s7plusOpcodeField, session, opcode);
        }
    }
}
/******************************************************************************/
LOCAL int s7comm_tcp_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int len, int which)
{
    ArkimeParserBuf_t *buf = uw;

    if (arkime_parser_buf_add(buf, which, data, len) < 0) {
        arkime_session_add_tag(session, "s7comm:frame-too-long");
        return ARKIME_PARSER_UNREGISTER;
    }

    while (buf->len[which] >= TPKT_HDR_LEN) {
        BSB bsb;
        BSB_INIT(bsb, buf->buf[which], buf->len[which]);

        uint8_t version = 0;
        BSB_IMPORT_u08(bsb, version);

        if (version != 3) {
            return ARKIME_PARSER_UNREGISTER;
        }

        BSB_IMPORT_skip(bsb, 1); // reserved

        uint16_t tpktLen = 0;
        BSB_IMPORT_u16(bsb, tpktLen);

        if (tpktLen < TPKT_HDR_LEN) {
            return ARKIME_PARSER_UNREGISTER;
        }

        if (tpktLen > buf->bufMax) {
            return ARKIME_PARSER_UNREGISTER;
        }

        if (tpktLen > buf->len[which]) {
            return 0; // Need more data
        }

        // Clamp parsing to this TPKT frame so bogus COTP/S7 lengths can't
        // read into the next buffered frame
        BSB_INIT(bsb, buf->buf[which] + TPKT_HDR_LEN, tpktLen - TPKT_HDR_LEN);

        // Parse COTP header
        if (BSB_REMAINING(bsb) < 2) {
            arkime_parser_buf_del(buf, which, tpktLen);
            continue;
        }

        uint8_t cotpLen = 0;
        BSB_IMPORT_u08(bsb, cotpLen);

        uint8_t cotpPduType = 0;
        BSB_IMPORT_u08(bsb, cotpPduType);
        cotpPduType >>= 4;

        // Rest of the COTP header. The length indicator counts the bytes
        // after itself, so the TPDU code byte already consumed is included.
        int cotpHdrLen = cotpLen > 1 ? cotpLen - 1 : 0;
        if (cotpHdrLen > BSB_REMAINING(bsb)) {
            arkime_parser_buf_del(buf, which, tpktLen);
            continue;
        }

        s7comm_cotp_parse(session, buf, cotpPduType, BSB_WORK_PTR(bsb), cotpHdrLen);

        BSB_IMPORT_skip(bsb, cotpHdrLen);

        if (BSB_IS_ERROR(bsb)) {
            arkime_parser_buf_del(buf, which, tpktLen);
            continue;
        }

        // Only parse S7comm data for DT Data PDUs (0x0f)
        if (cotpPduType == 0x0f && BSB_REMAINING(bsb) >= 1) {
            s7comm_parse_pdu(session, &bsb);
        }

        arkime_parser_buf_del(buf, which, tpktLen);
    }

    return 0;
}
/******************************************************************************/
LOCAL void s7comm_tcp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void UNUSED(*uw))
{
    if (arkime_session_has_protocol(session, "s7comm") || arkime_session_has_protocol(session, "s7comm-plus") ||
        arkime_session_has_protocol(session, "cotp")) {
        return;
    }

    /* ISO-on-TCP registered port. COTP there is worth tracking even when the
     * payload turns out to be something other than S7comm. */
    const gboolean isoOnTcp = (session->port1 == 102 || session->port2 == 102);
    gboolean tsapFound = FALSE;

    /* TPKT header starts with version=3, reserved=0, then 2-byte length */
    if (len < TPKT_HDR_LEN + 3) {
        return;
    }

    if (data[0] != 0x03 || data[1] != 0x00) {
        return;
    }

    uint16_t tpktLen = (data[2] << 8) | data[3];
    if (tpktLen < 7 || tpktLen > len) {
        return;
    }

    /* COTP header follows TPKT */
    uint8_t cotpLen = data[4];
    uint8_t cotpPduType = data[5] >> 4;

    if (cotpPduType == 0x0e || cotpPduType == 0x0d) {
        /* COTP Connection Request/Confirm - check for TSAP parameters (c1/c2)
         * which distinguish S7comm COTP from RDP COTP */
        int offset = 4 + 2 + 5; // TPKT(4) + pdu_type+len(2) + dst_ref(2)+src_ref(2)+class(1)
        gboolean found = FALSE;
        while (offset + 2 < len && offset < 4 + 1 + cotpLen) {
            uint8_t paramCode = data[offset];
            uint8_t paramLen = data[offset + 1];
            if (paramCode == 0xc1 || paramCode == 0xc2) {
                found = TRUE;
                tsapFound = TRUE;
                break;
            }
            offset += 2 + paramLen;
        }
        if (!found && !isoOnTcp)
            return;
    } else if (cotpPduType == 0x0f) {
        /* DT Data - verify S7comm or S7comm-plus protocol ID */
        int s7offset = 4 + 1 + cotpLen;
        if (s7offset >= len)
            return;
        if (data[s7offset] != S7COMM_PROTOCOL_ID && data[s7offset] != S7COMM_PLUS_PROTOCOL_ID) {
            if (!isoOnTcp)
                return;
        }
    } else if (cotp_pdu_name(cotpPduType) == NULL || !isoOnTcp) {
        return;
    }

    ArkimeParserBuf_t *info = arkime_parser_buf_create();

    /* The TSAPs and class are in the CR/CC, which arrives before any S7comm
     * payload confirms the protocol, so a CR/CC carrying TSAP parameters is
     * enough to keep the COTP fields even when the PLC isn't on port 102 */
    if (isoOnTcp || tsapFound)
        info->flags |= S7COMM_FLAG_COTP;
    arkime_parsers_register(session, s7comm_tcp_parser, info, arkime_parser_buf_session_free);
}
/******************************************************************************/
void arkime_parser_init()
{
    /* TPKT always starts with 0x03 0x00 */
    arkime_parsers_classifier_register_tcp("s7comm", NULL, 0, (const uint8_t *)"\x03\x00", 2, s7comm_tcp_classify);

    rosctrField = arkime_field_define("s7comm", "integer",
                                      "s7comm.rosctr", "S7comm ROSCTR", "s7comm.rosctr",
                                      "S7comm Remote Operating Service Control (1=Job, 2=Ack, 3=Ack_Data, 7=Userdata)",
                                      ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    funcField = arkime_field_define("s7comm", "integer",
                                    "s7comm.func", "S7comm Function Code", "s7comm.func",
                                    "S7comm Function Codes",
                                    ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                    (char *)NULL);

    funcNameField = arkime_field_define("s7comm", "termfield",
                                        "s7comm.funcName", "S7comm Function Name", "s7comm.funcName",
                                        "S7comm Function Names (Read Var, Write Var, PLC Stop, etc)",
                                        ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                        (char *)NULL);

    pduRefField = arkime_field_define("s7comm", "integer",
                                      "s7comm.pduref", "S7comm PDU Reference", "s7comm.pduref",
                                      "S7comm PDU Reference IDs",
                                      ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    errorClassField = arkime_field_define("s7comm", "integer",
                                          "s7comm.errorClass", "S7comm Error Class", "s7comm.errorClass",
                                          "S7comm Error Classes",
                                          ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                          (char *)NULL);

    errorCodeField = arkime_field_define("s7comm", "integer",
                                         "s7comm.errorCode", "S7comm Error Code", "s7comm.errorCode",
                                         "S7comm Error Codes",
                                         ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                         (char *)NULL);

    s7plusOpcodeField = arkime_field_define("s7comm", "integer",
                                            "s7comm.opcode", "S7comm-plus Opcode", "s7comm.opcode",
                                            "S7comm-plus Opcodes (0x31=Request, 0x32=Response, 0x33=Notification)",
                                            ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                            (char *)NULL);

    cotpPduTypeField = arkime_field_define("cotp", "termfield",
                                           "cotp.pdutype", "COTP PDU Type", "cotp.pdutype",
                                           "COTP/ISO 8073 TPDU types (CR, CC, DT, DR, DC, ER, ...)",
                                           ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                           (char *)NULL);

    cotpSrcTsapField = arkime_field_define("cotp", "termfield",
                                           "cotp.srcTsap", "COTP Source TSAP", "cotp.srcTsap",
                                           "COTP calling TSAP in hex, for S7 the rack/slot of the caller",
                                           ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                           (char *)NULL);

    cotpDstTsapField = arkime_field_define("cotp", "termfield",
                                           "cotp.dstTsap", "COTP Destination TSAP", "cotp.dstTsap",
                                           "COTP called TSAP in hex, for S7 the rack/slot of the PLC",
                                           ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                           (char *)NULL);

    cotpClassField = arkime_field_define("cotp", "integer",
                                         "cotp.class", "COTP Class", "cotp.class",
                                         "COTP transport class from the connection request/confirm",
                                         ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                         (char *)NULL);
}
