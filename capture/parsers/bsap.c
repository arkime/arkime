/* bsap.c
 *
 * Copyright 2026 Andy Wick. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * BSAP (Bristol Standard Asynchronous Protocol) over IP parser.
 * Emerson/Bristol SCADA, UDP 1234. Everything is little endian.
 *
 * Layout confirmed against real traffic:
 *   header   headerSize(2)=14, numMessages(2), messageFunc(2),
 *            mesSeq(4), resSeq(4)
 *   message  dataLen(4), headerSize(1), sequence(4), then either
 *            appFunc(1) nodeStatus(1) funcCode(1) for a request or
 *            respStatus(1) nme(1) for a response
 * A poll is the 14 byte header on its own with numMessages 0.
 */
#include <string.h>
#include "arkimeconfig.h"
#include "arkime.h"

extern ArkimeConfig_t        config;

LOCAL  int msgFuncField;
LOCAL  int appFuncField;
LOCAL  int funcField;
LOCAL  int sequenceField;
LOCAL  int nodeStatusField;
LOCAL  int respStatusField;
LOCAL  int variableField;

#define BSAP_PORT        1234
#define BSAP_IP_HDR_LEN  14    /* sizes, counts and the two sequence numbers */
#define BSAP_SERIAL_ID   0x0210 /* DLE STX serial framing, a different parser */

/* Signal names are only recorded for the by name functions, and only this
 * many per message so one request can't fill the session */
#define BSAP_MAX_NAMES   16
#define BSAP_MAX_NAME    64

/* BSAP is a continuous poll and the sequence number moves every message, so a
 * long session would otherwise store thousands of them. Enough to tie up the
 * start of a conversation without filling the session. */
#define BSAP_MAX_SEQUENCES 16

typedef struct {
    uint16_t sequences;
} BSAPInfo_t;

/* Message functions */
#define BSAP_CMD_POLL       0x0000
#define BSAP_CMD_RESPONSE_1 0x0001
#define BSAP_CMD_RESPONSE   0x0005
#define BSAP_CMD_REQUEST    0x0006
#define BSAP_CMD_REQUEST_1  0x0084
#define BSAP_CMD_REQUEST_2  0x0086

/* Application function that carries the remote database (RDB) messages */
#define BSAP_APP_RDB        0xa0

/******************************************************************************/
LOCAL const char *bsap_msg_func_name(uint16_t func)
{
    switch (func) {
    case BSAP_CMD_POLL:
        return "poll";
    case BSAP_CMD_RESPONSE_1:
        return "response1";
    case BSAP_CMD_RESPONSE:
        return "response";
    case BSAP_CMD_REQUEST:
        return "request";
    case BSAP_CMD_REQUEST_1:
        return "request1";
    case BSAP_CMD_REQUEST_2:
        return "request2";
    default:
        return NULL;
    }
}
/******************************************************************************/
LOCAL const char *bsap_app_func_name(uint8_t func)
{
    switch (func) {
    case 0x00:
        return "illegal";
    case 0x03:
        return "pei-pc";
    case 0x40:
        return "pei-rtu";
    case 0x48:
        return "diagnostics";
    case 0x60:
        return "cbo";
    case 0x68:
        return "flash-download";
    case 0x6a:
        return "flash-config";
    case 0xa0:
        return "rdb";
    case 0xa1:
        return "rdb-extension";
    case 0xa2:
        return "rbe-firmware";
    case 0xa3:
        return "rbe-manager";
    case 0xc0:
        return "ip-processing-task";
    default:
        return NULL;
    }
}
/******************************************************************************/
LOCAL const char *bsap_rdb_func_name(uint8_t func)
{
    switch (func) {
    case 0x00:
        return "read-signal-by-address";
    case 0x02:
        return "read-logical-by-address";
    case 0x04:
        return "read-signal-by-name";
    case 0x06:
        return "read-logical-by-name";
    case 0x0c:
        return "read-signal-by-list-start";
    case 0x0d:
        return "read-signal-by-list-continue";
    case 0x0e:
        return "read-logical-by-list-start";
    case 0x0f:
        return "read-logical-by-list-continue";
    case 0x80:
        return "write-signal-by-address";
    case 0x84:
        return "write-signal-by-name";
    case 0x8c:
        return "write-signal-by-list-start";
    case 0x8d:
        return "write-signal-by-list-continue";
    default:
        return NULL;
    }
}
/******************************************************************************/
LOCAL gboolean bsap_header(const uint8_t *data, int len, uint16_t *msgFunc)
{
    if (len < BSAP_IP_HDR_LEN)
        return FALSE;

    const uint16_t headerSize = data[0] | (data[1] << 8);

    /* Serial framing starts with DLE STX, which lands here as 0x0210 */
    if (headerSize != BSAP_IP_HDR_LEN)
        return FALSE;

    *msgFunc = data[4] | (data[5] << 8);

    return bsap_msg_func_name(*msgFunc) != NULL;
}
/******************************************************************************/
/* The by name functions carry NUL terminated signal names after the function
 * code, behind a few bytes whose meaning isn't documented, so the names are
 * found by scanning for printable runs rather than a fixed offset */
LOCAL void bsap_names(ArkimeSession_t *session, const uint8_t *data, int len)
{
    int pos = 0, found = 0;

    while (pos < len && found < BSAP_MAX_NAMES) {
        int end = pos;

        while (end < len && data[end] >= 0x20 && data[end] <= 0x7e)
            end++;

        const int nameLen = end - pos;

        /* Must be a run of printable bytes that ends with a NUL */
        if (nameLen >= 3 && nameLen < BSAP_MAX_NAME && end < len && data[end] == 0) {
            char name[BSAP_MAX_NAME];
            memcpy(name, data + pos, nameLen);
            name[nameLen] = 0;
            arkime_field_string_add_lower(variableField, session, name, nameLen);
            found++;
        }

        pos = end + 1;
    }
}
/******************************************************************************/
LOCAL void bsap_free(ArkimeSession_t *UNUSED(session), void *uw)
{
    ARKIME_TYPE_FREE(BSAPInfo_t, (BSAPInfo_t *)uw);
}
/******************************************************************************/
LOCAL int bsap_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int len, int UNUSED(which))
{
    BSAPInfo_t *info = uw;

    uint16_t msgFunc = 0;

    if (!bsap_header(data, len, &msgFunc))
        return 0;

    arkime_field_string_add(msgFuncField, session, bsap_msg_func_name(msgFunc), -1, TRUE);

    const uint16_t numMessages = data[2] | (data[3] << 8);

    /* A poll is the header on its own */
    if (msgFunc == BSAP_CMD_POLL || numMessages == 0)
        return 0;

    /* data length(4) + header size(1) + sequence(4) + status/app func(1) */
    if (len < BSAP_IP_HDR_LEN + 10)
        return 0;

    const uint8_t *body = data + BSAP_IP_HDR_LEN;

    if (info->sequences < BSAP_MAX_SEQUENCES) {
        const uint32_t sequence = body[5] | (body[6] << 8) | (body[7] << 16) | ((uint32_t)body[8] << 24);
        arkime_field_int_add(sequenceField, session, sequence);
        info->sequences++;
    }

    if (msgFunc == BSAP_CMD_RESPONSE || msgFunc == BSAP_CMD_RESPONSE_1) {
        arkime_session_confirm_protocol(session, "bsap");
        arkime_field_int_add(respStatusField, session, body[9]);
        return 0;
    }

    /* Requests carry the application function and, for RDB, the function code */
    const uint8_t appFunc = body[9];

    const char *aname = bsap_app_func_name(appFunc);
    if (aname)
        arkime_field_string_add(appFuncField, session, aname, -1, TRUE);

    if (appFunc != BSAP_APP_RDB || len < BSAP_IP_HDR_LEN + 12)
        return 0;

    arkime_field_int_add(nodeStatusField, session, body[10]);

    const uint8_t funcCode = body[11];

    const char *fname = bsap_rdb_func_name(funcCode);
    if (fname)
        arkime_field_string_add(funcField, session, fname, -1, TRUE);

    /* The write function codes have the high bit set */
    if (funcCode & 0x80)
        arkime_session_add_tag(session, "bsap:write");

    /* read/write signal or logical by name */
    if (funcCode == 0x04 || funcCode == 0x06 || funcCode == 0x84) {
        const int bodyLen = len - BSAP_IP_HDR_LEN;

        if (bodyLen > 12)
            bsap_names(session, body + 12, bodyLen - 12);
    }

    return 0;
}
/******************************************************************************/
LOCAL void bsap_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (arkime_session_has_protocol(session, "bsap"))
        return;

    uint16_t msgFunc = 0;

    if (!bsap_header(data, len, &msgFunc))
        return;

    const uint16_t numMessages = data[2] | (data[3] << 8);

    /* Anything carrying messages needs room for one */
    if (numMessages > 0 && msgFunc != BSAP_CMD_POLL && len < BSAP_IP_HDR_LEN + 10)
        return;

    arkime_session_add_protocol(session, "bsap");

    /* The parser runs for this packet too, classify happens first */
    arkime_parsers_register(session, bsap_parser, ARKIME_TYPE_ALLOC0(BSAPInfo_t), bsap_free);
}
/******************************************************************************/
void arkime_parser_init()
{
    arkime_parsers_classifier_register_port("bsap", NULL, BSAP_PORT, ARKIME_PARSERS_PORT_UDP, bsap_classify);

    msgFuncField = arkime_field_define("bsap", "termfield",
                                       "bsap.msgFunc", "BSAP Message Function", "bsap.msgFunc",
                                       "BSAP over IP message functions (poll, request, response)",
                                       ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    appFuncField = arkime_field_define("bsap", "termfield",
                                       "bsap.appFunc", "BSAP Application Function", "bsap.appFunc",
                                       "BSAP application functions (rdb, diagnostics, flash-download, etc)",
                                       ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    funcField = arkime_field_define("bsap", "termfield",
                                    "bsap.func", "BSAP RDB Function", "bsap.func",
                                    "BSAP remote database functions (read/write signal or logical by address, name or list)",
                                    ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                    (char *)NULL);

    sequenceField = arkime_field_define("bsap", "integer",
                                        "bsap.sequence", "BSAP Sequence", "bsap.sequence",
                                        "BSAP message sequence numbers, the first few of a session",
                                        ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                        (char *)NULL);

    nodeStatusField = arkime_field_define("bsap", "integer",
                                          "bsap.nodeStatus", "BSAP Node Status", "bsap.nodeStatus",
                                          "BSAP node status from RDB requests",
                                          ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                          (char *)NULL);

    respStatusField = arkime_field_define("bsap", "integer",
                                          "bsap.respStatus", "BSAP Response Status", "bsap.respStatus",
                                          "BSAP response status codes",
                                          ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                          (char *)NULL);

    variableField = arkime_field_define("bsap", "lotermfield",
                                        "bsap.variable", "BSAP Signal Name", "bsap.variable",
                                        "Signal names read or written by name in BSAP RDB requests",
                                        ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                        (char *)NULL);
}
