/* iec104.c
 *
 * Copyright 2026 Andy Wick. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * IEC 60870-5-104 parser
 * Protocol stack: TCP (port 2404) -> APCI -> ASDU
 */
#include <string.h>
#include "arkimeconfig.h"
#include "arkime.h"

extern ArkimeConfig_t        config;

LOCAL  int apduTypeField;
LOCAL  int funcField;
LOCAL  int typeIdField;
LOCAL  int typeNameField;
LOCAL  int cotField;
LOCAL  int cotNameField;
LOCAL  int asduAddrField;
LOCAL  int ioaField;

#define IEC104_START    0x68
#define IEC104_APCI_LEN 6           /* start + length + 4 control octets */
#define IEC104_MIN_APDU 4           /* smallest value of the length octet */
#define IEC104_MAX_APDU 253         /* largest value of the length octet */

/* Information object addresses are only recorded up to this many per frame so
 * that a large sequence of objects can't fill the session with one field */
#define IEC104_MAX_IOA  16

/******************************************************************************/
/* ASDU type identifications, IEC 60870-5-101/104 */
LOCAL const char *iec104_type_name(uint8_t typeId)
{
    switch (typeId) {
    case 1:
        return "M_SP_NA_1";
    case 2:
        return "M_SP_TA_1";
    case 3:
        return "M_DP_NA_1";
    case 4:
        return "M_DP_TA_1";
    case 5:
        return "M_ST_NA_1";
    case 6:
        return "M_ST_TA_1";
    case 7:
        return "M_BO_NA_1";
    case 8:
        return "M_BO_TA_1";
    case 9:
        return "M_ME_NA_1";
    case 10:
        return "M_ME_TA_1";
    case 11:
        return "M_ME_NB_1";
    case 12:
        return "M_ME_TB_1";
    case 13:
        return "M_ME_NC_1";
    case 14:
        return "M_ME_TC_1";
    case 15:
        return "M_IT_NA_1";
    case 16:
        return "M_IT_TA_1";
    case 17:
        return "M_EP_TA_1";
    case 18:
        return "M_EP_TB_1";
    case 19:
        return "M_EP_TC_1";
    case 20:
        return "M_PS_NA_1";
    case 21:
        return "M_ME_ND_1";
    case 30:
        return "M_SP_TB_1";
    case 31:
        return "M_DP_TB_1";
    case 32:
        return "M_ST_TB_1";
    case 33:
        return "M_BO_TB_1";
    case 34:
        return "M_ME_TD_1";
    case 35:
        return "M_ME_TE_1";
    case 36:
        return "M_ME_TF_1";
    case 37:
        return "M_IT_TB_1";
    case 38:
        return "M_EP_TD_1";
    case 39:
        return "M_EP_TE_1";
    case 40:
        return "M_EP_TF_1";
    case 45:
        return "C_SC_NA_1";
    case 46:
        return "C_DC_NA_1";
    case 47:
        return "C_RC_NA_1";
    case 48:
        return "C_SE_NA_1";
    case 49:
        return "C_SE_NB_1";
    case 50:
        return "C_SE_NC_1";
    case 51:
        return "C_BO_NA_1";
    case 58:
        return "C_SC_TA_1";
    case 59:
        return "C_DC_TA_1";
    case 60:
        return "C_RC_TA_1";
    case 61:
        return "C_SE_TA_1";
    case 62:
        return "C_SE_TB_1";
    case 63:
        return "C_SE_TC_1";
    case 64:
        return "C_BO_TA_1";
    case 70:
        return "M_EI_NA_1";
    case 100:
        return "C_IC_NA_1";
    case 101:
        return "C_CI_NA_1";
    case 102:
        return "C_RD_NA_1";
    case 103:
        return "C_CS_NA_1";
    case 104:
        return "C_TS_NA_1";
    case 105:
        return "C_RP_NA_1";
    case 106:
        return "C_CD_NA_1";
    case 107:
        return "C_TS_TA_1";
    case 110:
        return "P_ME_NA_1";
    case 111:
        return "P_ME_NB_1";
    case 112:
        return "P_ME_NC_1";
    case 113:
        return "P_AC_NA_1";
    case 120:
        return "F_FR_NA_1";
    case 121:
        return "F_SR_NA_1";
    case 122:
        return "F_SC_NA_1";
    case 123:
        return "F_LS_NA_1";
    case 124:
        return "F_AF_NA_1";
    case 125:
        return "F_SG_NA_1";
    case 126:
        return "F_DR_TA_1";
    case 127:
        return "F_SC_NB_1";
    default:
        return NULL;
    }
}
/******************************************************************************/
/* Causes of transmission */
LOCAL const char *iec104_cot_name(uint8_t cot)
{
    switch (cot) {
    case 1:
        return "periodic";
    case 2:
        return "background scan";
    case 3:
        return "spontaneous";
    case 4:
        return "initialized";
    case 5:
        return "request";
    case 6:
        return "activation";
    case 7:
        return "activation confirmation";
    case 8:
        return "deactivation";
    case 9:
        return "deactivation confirmation";
    case 10:
        return "activation termination";
    case 11:
        return "return info remote command";
    case 12:
        return "return info local command";
    case 13:
        return "file transfer";
    case 14:
        return "authentication";
    case 15:
        return "session key maintenance";
    case 16:
        return "user role and update key maintenance";
    case 20:
        return "interrogated by station";
    case 37:
        return "requested by general counter";
    case 38:
        return "requested by group 1 counter";
    case 39:
        return "requested by group 2 counter";
    case 40:
        return "requested by group 3 counter";
    case 41:
        return "requested by group 4 counter";
    case 44:
        return "unknown type identification";
    case 45:
        return "unknown cause of transmission";
    case 46:
        return "unknown common address of ASDU";
    case 47:
        return "unknown information object address";
    default:
        if (cot >= 21 && cot <= 36)
            return "interrogated by group";
        return NULL;
    }
}
/******************************************************************************/
/* U-format control functions, the low 2 bits are the format marker */
LOCAL const char *iec104_u_name(uint8_t cf1)
{
    switch (cf1) {
    case 0x07:
        return "STARTDT act";
    case 0x0b:
        return "STARTDT con";
    case 0x13:
        return "STOPDT act";
    case 0x23:
        return "STOPDT con";
    case 0x43:
        return "TESTFR act";
    case 0x83:
        return "TESTFR con";
    default:
        return NULL;
    }
}
/******************************************************************************/
/* Size in bytes of one information element, not counting the 3 byte IOA.
 * Returns 0 when the type isn't one we walk objects for. */
LOCAL int iec104_element_size(uint8_t typeId)
{
    switch (typeId) {
    case 1:
        return 1;  /* SIQ */
    case 3:
        return 1;  /* DIQ */
    case 5:
        return 2;  /* VTI + QDS */
    case 7:
        return 5;  /* BSI + QDS */
    case 9:
        return 3;  /* NVA + QDS */
    case 11:
        return 3;  /* SVA + QDS */
    case 13:
        return 5;  /* IEEE 754 + QDS */
    case 15:
        return 5;  /* BCR */
    case 21:
        return 2;  /* NVA without quality */
    case 30:
        return 8;  /* SIQ + CP56Time2a */
    case 31:
        return 8;  /* DIQ + CP56Time2a */
    case 34:
        return 10; /* NVA + QDS + CP56Time2a */
    case 35:
        return 10; /* SVA + QDS + CP56Time2a */
    case 36:
        return 12; /* IEEE 754 + QDS + CP56Time2a */
    case 45:
        return 1;  /* SCO */
    case 46:
        return 1;  /* DCO */
    case 47:
        return 1;  /* RCO */
    case 48:
        return 3;  /* NVA + QOS */
    case 49:
        return 3;  /* SVA + QOS */
    case 50:
        return 5;  /* IEEE 754 + QOS */
    case 51:
        return 4;  /* BSI */
    case 100:
        return 1;  /* QOI */
    case 101:
        return 1;  /* QCC */
    case 102:
        return 1;  /* QRP, read has none but keep the walk simple */
    case 103:
        return 7;  /* CP56Time2a */
    case 104:
        return 2;  /* FBP */
    case 105:
        return 1;  /* QRP */
    default:
        return 0;
    }
}
/******************************************************************************/
LOCAL void iec104_parse_asdu(ArkimeSession_t *session, BSB *bsb)
{
    uint8_t typeId = 0, vsq = 0, cot = 0;

    BSB_IMPORT_u08(*bsb, typeId);
    BSB_IMPORT_u08(*bsb, vsq);
    BSB_IMPORT_u08(*bsb, cot);
    BSB_IMPORT_skip(*bsb, 1); /* originator address */

    uint16_t asduAddr = 0;
    BSB_LIMPORT_u16(*bsb, asduAddr);

    if (BSB_IS_ERROR(*bsb))
        return;

    arkime_field_int_add(typeIdField, session, typeId);

    const char *tname = iec104_type_name(typeId);
    if (tname)
        arkime_field_string_add(typeNameField, session, tname, -1, TRUE);

    arkime_field_int_add(cotField, session, cot & 0x3f);

    const char *cname = iec104_cot_name(cot & 0x3f);
    if (cname)
        arkime_field_string_add(cotNameField, session, cname, -1, TRUE);

    /* Monitor direction types, end of init and act con/term only come from the controlled station */
    const uint8_t cause = cot & 0x3f;
    if ((tname && typeId < 45) || typeId == 70 || cause == 7 || cause == 9 || cause == 10)
        arkime_session_confirm_protocol(session, "iec104");

    if (cot & 0x40)
        arkime_session_add_tag(session, "iec104:negative-confirm");

    if (cot & 0x80)
        arkime_session_add_tag(session, "iec104:test");

    arkime_field_int_add(asduAddrField, session, asduAddr);

    /* Information object addresses. With SQ set only the first object carries
     * an address, the rest are implied. */
    const gboolean sq = (vsq & 0x80) != 0;
    int numObjects = vsq & 0x7f;
    const int elementSize = iec104_element_size(typeId);

    if (numObjects < 1)
        return;

    if (sq)
        numObjects = 1;
    else if (numObjects > IEC104_MAX_IOA)
        numObjects = IEC104_MAX_IOA;

    for (int i = 0; i < numObjects; i++) {
        if (BSB_REMAINING(*bsb) < 3)
            return;

        uint32_t ioa = 0;
        BSB_LIMPORT_u24(*bsb, ioa);

        if (BSB_IS_ERROR(*bsb))
            return;

        arkime_field_int_add(ioaField, session, ioa);

        if (elementSize == 0 || sq)
            return;

        BSB_IMPORT_skip(*bsb, elementSize);

        if (BSB_IS_ERROR(*bsb))
            return;
    }
}
/******************************************************************************/
LOCAL void iec104_parse_apdu(ArkimeSession_t *session, const uint8_t *data, int len)
{
    /* data points at the start byte, len is the whole APDU */
    const uint8_t cf1 = data[2];

    if ((cf1 & 0x01) == 0) {
        arkime_field_string_add(apduTypeField, session, "I", 1, TRUE);

        if (len > IEC104_APCI_LEN) {
            BSB bsb;
            BSB_INIT(bsb, data + IEC104_APCI_LEN, len - IEC104_APCI_LEN);
            iec104_parse_asdu(session, &bsb);
        }
    } else if ((cf1 & 0x03) == 0x01) {
        arkime_field_string_add(apduTypeField, session, "S", 1, TRUE);
    } else {
        arkime_field_string_add(apduTypeField, session, "U", 1, TRUE);

        const char *uname = iec104_u_name(cf1);
        if (uname)
            arkime_field_string_add(funcField, session, uname, -1, TRUE);

        /* STARTDT con and STOPDT con */
        if (cf1 == 0x0b || cf1 == 0x23)
            arkime_session_confirm_protocol(session, "iec104");
    }
}
/******************************************************************************/
LOCAL int iec104_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int len, int which)
{
    ArkimeParserBuf_t *buf = uw;

    if (arkime_parser_buf_add(buf, which, data, len) < 0) {
        arkime_session_add_tag(session, "iec104:apdu-too-long");
        return ARKIME_PARSER_UNREGISTER;
    }

    while (buf->len[which] >= 2) {
        if (buf->buf[which][0] != IEC104_START)
            return ARKIME_PARSER_UNREGISTER;

        const uint8_t apduLen = buf->buf[which][1];

        if (apduLen < IEC104_MIN_APDU)
            return ARKIME_PARSER_UNREGISTER;

        /* The length octet can hold more than the protocol allows. Only the
         * classifier checked this, so until now a session that started out
         * legal could carry an over long APDU without being noticed. */
        if (apduLen > IEC104_MAX_APDU) {
            arkime_session_add_tag(session, "iec104:apdu-too-long");
            return ARKIME_PARSER_UNREGISTER;
        }

        const int total = apduLen + 2;

        if (total > buf->len[which])
            return 0; /* need more data */

        iec104_parse_apdu(session, buf->buf[which], total);

        arkime_parser_buf_del(buf, which, total);
    }

    return 0;
}
/******************************************************************************/
LOCAL void iec104_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (arkime_session_has_protocol(session, "iec104"))
        return;

    if (len < IEC104_APCI_LEN || data[0] != IEC104_START)
        return;

    const uint8_t apduLen = data[1];

    if (apduLen < IEC104_MIN_APDU || apduLen > IEC104_MAX_APDU)
        return;

    const gboolean onPort = (session->port1 == 2404 || session->port2 == 2404);
    const uint8_t cf1 = data[2];

    if ((cf1 & 0x03) == 0x03) {
        /* U-format, self identifying enough to trust off port. The unused
         * control octets must be zero. */
        if (iec104_u_name(cf1) == NULL)
            return;
        if (data[3] != 0 || data[4] != 0 || data[5] != 0)
            return;
    } else if (!onPort) {
        /* I and S format are just sequence numbers, too weak on their own */
        return;
    } else if ((cf1 & 0x01) == 0) {
        /* I-format on the right port, require a known type identification */
        if (len < IEC104_APCI_LEN + 1 || iec104_type_name(data[IEC104_APCI_LEN]) == NULL)
            return;
    } else {
        /* S-format carries no payload, the length octet is always 4 */
        if (apduLen != IEC104_MIN_APDU)
            return;
    }

    arkime_session_add_protocol(session, "iec104");

    ArkimeParserBuf_t *buf = arkime_parser_buf_create();
    arkime_parsers_register(session, iec104_parser, buf, arkime_parser_buf_session_free);
}
/******************************************************************************/
void arkime_parser_init()
{
    arkime_parsers_classifier_register_tcp("iec104", NULL, 0, (const uint8_t *)"\x68", 1, iec104_classify);
    arkime_parsers_classifier_register_port("iec104", NULL, 2404, ARKIME_PARSERS_PORT_TCP, iec104_classify);

    apduTypeField = arkime_field_define("iec104", "termfield",
                                        "iec104.apdu", "IEC104 APDU Format", "iec104.apdu",
                                        "IEC 60870-5-104 APDU formats (I=information, S=supervisory, U=unnumbered)",
                                        ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                        (char *)NULL);

    funcField = arkime_field_define("iec104", "termfield",
                                    "iec104.func", "IEC104 U Function", "iec104.func",
                                    "IEC 60870-5-104 U-format functions (STARTDT, STOPDT, TESTFR)",
                                    ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                    (char *)NULL);

    typeIdField = arkime_field_define("iec104", "integer",
                                      "iec104.typeid", "IEC104 Type ID", "iec104.typeid",
                                      "IEC 60870-5-104 ASDU type identifications",
                                      ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    typeNameField = arkime_field_define("iec104", "termfield",
                                        "iec104.typeName", "IEC104 Type Name", "iec104.typeName",
                                        "IEC 60870-5-104 ASDU type names (M_SP_NA_1, C_SC_NA_1, C_IC_NA_1, etc)",
                                        ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                        (char *)NULL);

    cotField = arkime_field_define("iec104", "integer",
                                   "iec104.cot", "IEC104 Cause of Transmission", "iec104.cot",
                                   "IEC 60870-5-104 causes of transmission",
                                   ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                   (char *)NULL);

    cotNameField = arkime_field_define("iec104", "termfield",
                                       "iec104.cotName", "IEC104 Cause Name", "iec104.cotName",
                                       "IEC 60870-5-104 cause of transmission names",
                                       ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    asduAddrField = arkime_field_define("iec104", "integer",
                                        "iec104.asduAddr", "IEC104 ASDU Address", "iec104.asduAddr",
                                        "IEC 60870-5-104 common address of ASDU, the station address",
                                        ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                        (char *)NULL);

    ioaField = arkime_field_define("iec104", "integer",
                                   "iec104.ioa", "IEC104 Information Object Address", "iec104.ioa",
                                   "IEC 60870-5-104 information object addresses",
                                   ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                   (char *)NULL);
}
