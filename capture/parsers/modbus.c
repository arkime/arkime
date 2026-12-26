/* modbus.c
 *
 * Copyright 2020 Sqooba AG. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <string.h>
#include "arkimeconfig.h"
#include "arkime.h"

extern ArkimeConfig_t        config;

LOCAL  int unitIdField;
LOCAL  int transactionIdField;
LOCAL  int protocolIdField;
LOCAL  int functionCodeField;
LOCAL  int exceptionCodeField;
LOCAL  int addressField;
LOCAL  int valueField;

#define MODBUS_TCP_HEADER_LEN 7

// A session that writes measurements can have a lot of different values
#define MODBUS_MAX_VALUES 1000

/******************************************************************************/
LOCAL void modbus_add_int(ArkimeSession_t *session, int field, int value)
{
    if (arkime_field_count(field, session) < MODBUS_MAX_VALUES)
        arkime_field_int_add(field, session, value);
}
/******************************************************************************/
// What a request reads or writes, bsb is what follows the function code
LOCAL void modbus_request(ArkimeSession_t *session, uint8_t functionCode, BSB *bsb)
{
    uint16_t address = 0, value = 0;

    BSB_IMPORT_u16(*bsb, address);
    BSB_IMPORT_u16(*bsb, value);  // a quantity for the read and write multiple functions

    switch (functionCode) {
    case 1:  // Read Coils
    case 2:  // Read Discrete Inputs
    case 3:  // Read Holding Registers
    case 4:  // Read Input Registers
    case 22: // Mask Write Register, what is written depends on the current value
        if (BSB_NOT_ERROR(*bsb))
            modbus_add_int(session, addressField, address);
        return;
    case 5:  // Write Single Coil
    case 6:  // Write Single Register
        if (BSB_NOT_ERROR(*bsb)) {
            modbus_add_int(session, addressField, address);
            modbus_add_int(session, valueField, functionCode == 5 ? value == 0xff00 : value);
        }
        return;
    case 15: // Write Multiple Coils
    case 16: // Write Multiple Registers
        break;
    case 23: // Read/Write Multiple Registers, the read address and quantity are first
        if (BSB_NOT_ERROR(*bsb))
            modbus_add_int(session, addressField, address);
        BSB_IMPORT_u16(*bsb, address);
        BSB_IMPORT_u16(*bsb, value);
        break;
    default:
        return;
    }

    uint8_t byteCount = 0;
    BSB_IMPORT_u08(*bsb, byteCount);
    if (BSB_IS_ERROR(*bsb))
        return;

    modbus_add_int(session, addressField, address);
    const uint8_t *values = BSB_WORK_PTR(*bsb);
    const int      bytes = MIN(byteCount, BSB_REMAINING(*bsb));

    if (functionCode == 15) {
        int seen = 0;
        for (int i = 0; i < value && i < bytes * 8 && seen != 3; i++)
            seen |= 1 << ((values[i / 8] >> (i % 8)) & 1);
        for (int v = 0; v < 2; v++) {
            if (seen & (1 << v))
                modbus_add_int(session, valueField, v);
        }
    } else {
        for (int i = 0; i < value && i * 2 + 1 < bytes; i++)
            modbus_add_int(session, valueField, values[i * 2] << 8 | values[i * 2 + 1]);
    }
}
/******************************************************************************/
LOCAL int modbus_tcp_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int len, int which)
{
    ArkimeParserBuf_t *modbus = uw;

    modbus->state[which]++;

    if (arkime_parser_buf_add(modbus, which, data, len) < 0) {
        arkime_session_add_tag(session, "modbus:frame-too-long");
        return ARKIME_PARSER_UNREGISTER;
    }

    while (modbus->len[which] >= MODBUS_TCP_HEADER_LEN) {
        BSB bsb;
        BSB_INIT(bsb, modbus->buf[which], modbus->len[which]);

        uint16_t transactionId = 0;
        BSB_IMPORT_u16(bsb, transactionId);

        uint16_t protocolId = 0;
        BSB_IMPORT_u16(bsb, protocolId);

        uint16_t modbusLen = 0;
        BSB_IMPORT_u16(bsb, modbusLen);

        // Protocol ID should always be 0, once frames have decoded skip a bad one
        if (protocolId != 0 || modbusLen < 2 || modbusLen > 255) {
            if (!(modbus->flags & ARKIME_PARSER_BUF_FLAG_DECODED))
                return ARKIME_PARSER_UNREGISTER;
            arkime_session_add_tag(session, "modbus:bad-header");
            arkime_parser_buf_skip(modbus, which, 6 + modbusLen);
            continue;
        }

        if (modbusLen > BSB_REMAINING(bsb)) {
            return 0;
        }

        uint8_t unitId = 0;
        BSB_IMPORT_u08(bsb, unitId);

        uint8_t functionCode = 0;
        BSB_IMPORT_u08(bsb, functionCode);

        if (which == modbus->serverWhich && functionCode & 0x80) {
            functionCode = functionCode & 0x7f;
            // A real exception response has modbusLen == 3; don't read the
            // exception code from beyond a malformed shorter frame
            if (modbusLen >= 3) {
                uint8_t exceptionCode = 0;
                BSB_IMPORT_u08(bsb, exceptionCode);
                arkime_field_int_add(exceptionCodeField, session, exceptionCode);
            }
        }

        if (which != modbus->serverWhich) {
            arkime_field_int_add(transactionIdField, session, transactionId);
            arkime_field_int_add(functionCodeField, session, functionCode);

            BSB rbsb;
            BSB_INIT(rbsb, BSB_WORK_PTR(bsb), modbusLen - 2);
            modbus_request(session, functionCode, &rbsb);
        }

        if (modbus->state[which] == 1) {
            arkime_field_int_add(unitIdField, session, unitId);
            arkime_field_int_add(protocolIdField, session, protocolId);
        }

        // Requests and responses share a format, confirm once both sides sent a valid frame
        if (!(modbus->flags & (1 << which))) {
            modbus->flags |= (1 << which);
            if ((modbus->flags & 0x03) == 0x03)
                arkime_session_confirm_protocol(session, "modbus");
        }

        arkime_parser_buf_del(modbus, which, 6 + modbusLen);
        modbus->flags |= ARKIME_PARSER_BUF_FLAG_DECODED;
    }

    return 0;
}
/******************************************************************************/
LOCAL void modbus_tcp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void UNUSED(*uw))
{
    // Checks that the Modbus data has at least the length of a full header
    if (len < MODBUS_TCP_HEADER_LEN) {
        return;
    }

    BSB bsb;
    BSB_INIT(bsb, data, len);

    uint16_t protocolId = 0, modbusLen = 0;
    BSB_IMPORT_skip(bsb, 2);
    BSB_IMPORT_u16(bsb, protocolId);
    BSB_IMPORT_u16(bsb, modbusLen);

    if (protocolId != 0 || (modbusLen - 1) != (len - 7)) {
        return;
    }

    if (arkime_session_has_protocol(session, "modbus")) {
        return;
    }
    arkime_session_add_protocol(session, "modbus");

    ArkimeParserBuf_t *info = arkime_parser_buf_create();
    // Pin the server direction by port so mid-stream captures whose first
    // packet is server->client still label requests/responses correctly
    info->serverWhich = (session->port2 == 502) ? 1 : 0;
    arkime_parsers_register(session, modbus_tcp_parser, info, arkime_parser_buf_session_free);
}
/******************************************************************************/
void arkime_parser_init()
{
    // All packets to/from port 502 likely to be Modbus TCP, can cause false positives
    arkime_parsers_classifier_register_port("modbus", NULL, 502, ARKIME_PARSERS_PORT_TCP, modbus_tcp_classify);

    unitIdField = arkime_field_define("modbus", "integer",
                                      "modbus.unitid", "Modbus Unit ID", "modbus.unitid",
                                      "Modbus Unit ID",
                                      ARKIME_FIELD_TYPE_INT, 0,
                                      (char *) NULL);

    transactionIdField = arkime_field_define("modbus", "integer",
                                             "modbus.transactionid", "Modbus Transaction IDs", "modbus.transactionid",
                                             "Modbus Transaction IDs",
                                             ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                             (char *) NULL);

    protocolIdField = arkime_field_define("modbus", "integer",
                                          "modbus.protocolid", "Modbus Protocol ID", "modbus.protocolid",
                                          "Modbus Protocol ID (should always be 0)",
                                          ARKIME_FIELD_TYPE_INT, 0,
                                          (char *) NULL);

    functionCodeField = arkime_field_define("modbus", "integer",
                                            "modbus.funccode", "Modbus Function Code", "modbus.funccode",
                                            "Modbus Function Codes",
                                            ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                            (char *)NULL);

    exceptionCodeField = arkime_field_define("modbus", "integer",
                                             "modbus.exccode", "Modbus Exception Code", "modbus.exccode",
                                             "Modbus Exception Codes",
                                             ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                             (char *)NULL);

    addressField = arkime_field_define("modbus", "integer",
                                       "modbus.address", "Modbus Address", "modbus.address",
                                       "First coil or register address of each Modbus read and write request",
                                       ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    valueField = arkime_field_define("modbus", "integer",
                                     "modbus.value", "Modbus Value", "modbus.value",
                                     "Values written to Modbus coils and registers",
                                     ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                     (char *)NULL);
}
