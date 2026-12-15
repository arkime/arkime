/* profinet.c
 *
 * Copyright 2026 Andy Wick. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * PROFINET parser, two pieces:
 *   - PN-DCP (Discovery and Configuration Protocol) on ethertype 0x8892,
 *     which is layer 2 so it gets its own mProtocol like arp/lldp
 *   - PROFINET IO Context Manager (CM) on DCE/RPC connectionless over
 *     UDP 34964
 * Cyclic RT data frames on 0x8892 are left alone, they are high rate and
 * carry no metadata worth a session.
 */
#include <string.h>
#include "arkimeconfig.h"
#include "arkime.h"

extern ArkimeConfig_t        config;

LOCAL  int mProtocolProfinet;

LOCAL  int frameField;
LOCAL  int serviceField;
LOCAL  int optionField;
LOCAL  int stationNameField;
LOCAL  int vendorValueField;
LOCAL  int vendorIdField;
LOCAL  int deviceIdField;
LOCAL  int ipField;
LOCAL  int cmServiceField;
LOCAL  int cmInterfaceField;

/* DCP frame ids */
#define PN_FRAMEID_DCP_HELLO      0xfefc
#define PN_FRAMEID_DCP_GETSET     0xfefd
#define PN_FRAMEID_DCP_IDENT_REQ  0xfefe
#define PN_FRAMEID_DCP_IDENT_RES  0xfeff

/* DCP service ids */
#define PN_DCP_GET      0x03
#define PN_DCP_SET      0x04
#define PN_DCP_IDENTIFY 0x05
#define PN_DCP_HELLO    0x06

/* DCP service types */
#define PN_DCP_REQUEST  0x00

/* DCP header after the 2 byte frame id */
#define PN_DCP_HDR_LEN  10

/* Strings in DCP blocks, long enough for NameOfStation (240 max) */
#define PN_DCP_MAX_STR  256

/******************************************************************************/
LOCAL const char *profinet_frame_name(uint16_t frameId)
{
    switch (frameId) {
    case PN_FRAMEID_DCP_HELLO:
        return "DCP Hello";
    case PN_FRAMEID_DCP_GETSET:
        return "DCP Get/Set";
    case PN_FRAMEID_DCP_IDENT_REQ:
        return "DCP Identify Request";
    case PN_FRAMEID_DCP_IDENT_RES:
        return "DCP Identify Response";
    default:
        return NULL;
    }
}
/******************************************************************************/
LOCAL const char *profinet_service_name(uint8_t serviceId, uint8_t serviceType)
{
    const char *base;

    switch (serviceId) {
    case PN_DCP_GET:
        base = "Get";
        break;
    case PN_DCP_SET:
        base = "Set";
        break;
    case PN_DCP_IDENTIFY:
        base = "Identify";
        break;
    case PN_DCP_HELLO:
        base = "Hello";
        break;
    default:
        return NULL;
    }

    switch (serviceType) {
    case 0x00:
        return serviceId == PN_DCP_GET ? "Get Request"
               : serviceId == PN_DCP_SET ? "Set Request"
               : serviceId == PN_DCP_IDENTIFY ? "Identify Request"
               : "Hello Request";
    case 0x01:
        return serviceId == PN_DCP_GET ? "Get Response"
               : serviceId == PN_DCP_SET ? "Set Response"
               : serviceId == PN_DCP_IDENTIFY ? "Identify Response"
               : "Hello Response";
    case 0x05:
        return "Response Unsupported";
    default:
        return base;
    }
}
/******************************************************************************/
LOCAL const char *profinet_option_name(uint8_t option)
{
    switch (option) {
    case 0x01:
        return "IP";
    case 0x02:
        return "DeviceProperties";
    case 0x03:
        return "DHCP";
    case 0x05:
        return "Control";
    case 0x06:
        return "DeviceInitiative";
    case 0xff:
        return "All";
    default:
        return NULL;
    }
}
/******************************************************************************/
LOCAL void profinet_dcp_blocks(ArkimeSession_t *session, BSB *bsb, uint8_t serviceId, uint8_t serviceType)
{
    /* A Get request is only a list of option/suboption pairs */
    if (serviceId == PN_DCP_GET && serviceType == PN_DCP_REQUEST) {
        while (BSB_REMAINING(*bsb) >= 2) {
            uint8_t option = 0;
            BSB_IMPORT_u08(*bsb, option);
            BSB_IMPORT_skip(*bsb, 1);

            const char *oname = profinet_option_name(option);
            if (oname)
                arkime_field_string_add(optionField, session, oname, -1, TRUE);
        }
        return;
    }

    /* Responses carry a BlockInfo and a Set request carries a BlockQualifier,
     * both 2 bytes at the front of the block payload. Only an Identify
     * request puts the bare value in the block. */
    const int lead = (serviceType == PN_DCP_REQUEST && serviceId == PN_DCP_IDENTIFY) ? 0 : 2;

    while (BSB_REMAINING(*bsb) >= 4) {
        uint8_t option = 0, suboption = 0;
        uint16_t blockLen = 0;

        BSB_IMPORT_u08(*bsb, option);
        BSB_IMPORT_u08(*bsb, suboption);
        BSB_IMPORT_u16(*bsb, blockLen);

        if (BSB_IS_ERROR(*bsb) || blockLen > BSB_REMAINING(*bsb))
            return;

        const char *oname = profinet_option_name(option);
        if (oname)
            arkime_field_string_add(optionField, session, oname, -1, TRUE);

        const uint8_t *value = BSB_WORK_PTR(*bsb);
        int valueLen = blockLen;

        if (valueLen >= lead) {
            value += lead;
            valueLen -= lead;
        } else {
            valueLen = 0;
        }

        if (option == 0x02 && valueLen > 0) {
            switch (suboption) {
            case 0x01: /* device vendor value, eg "S7-300" */
            case 0x02: /* NameOfStation */
            case 0x06: /* alias name */
                if (valueLen < PN_DCP_MAX_STR) {
                    char str[PN_DCP_MAX_STR];
                    memcpy(str, value, valueLen);
                    str[valueLen] = 0;
                    if (suboption == 0x01) {
                        /* vendor value is a termfield, kept as sent */
                        arkime_field_string_add(vendorValueField, session, str, valueLen, TRUE);
                    } else {
                        /* station and alias names are a lotermfield, whose query
                         * term is lowercased, so the value has to be too */
                        arkime_field_string_add_lower(stationNameField, session, str, valueLen);
                    }
                }
                break;
            case 0x03: /* device id, vendor id + device id */
                if (valueLen >= 4) {
                    arkime_field_int_add(vendorIdField, session, (value[0] << 8) | value[1]);
                    arkime_field_int_add(deviceIdField, session, (value[2] << 8) | value[3]);
                }
                break;
            default:
                break;
            }
        } else if (option == 0x01 && suboption == 0x02 && valueLen >= 4) {
            /* IP parameter block: ip, subnet mask, gateway */
            uint32_t ip;
            memcpy(&ip, value, 4);
            arkime_field_ip4_add(ipField, session, ip);
        }

        /* Blocks are padded to an even length */
        BSB_IMPORT_skip(*bsb, blockLen + (blockLen & 1));
    }
}
/******************************************************************************/
LOCAL void profinet_create_sessionid(uint8_t *sessionId, ArkimePacket_t *packet)
{
    /* One session per talker pair, DCP is mostly multicast */
    arkime_session_id_ether(sessionId, packet, 12);
}
/******************************************************************************/
LOCAL int profinet_pre_process(ArkimeSession_t *session, ArkimePacket_t *const packet, int isNewSession)
{
    const uint8_t *data = packet->pkt + packet->payloadOffset;
    const int      len  = packet->payloadLen;

    if (isNewSession)
        arkime_session_add_protocol(session, "profinet");

    if (len < 2 + PN_DCP_HDR_LEN)
        return 0;

    const uint16_t frameId = (data[0] << 8) | data[1];

    const char *fname = profinet_frame_name(frameId);
    if (fname)
        arkime_field_string_add(frameField, session, fname, -1, TRUE);

    BSB bsb;
    BSB_INIT(bsb, data + 2, len - 2);

    uint8_t serviceId = 0, serviceType = 0;
    BSB_IMPORT_u08(bsb, serviceId);
    BSB_IMPORT_u08(bsb, serviceType);
    BSB_IMPORT_skip(bsb, 4);  /* xid */
    BSB_IMPORT_skip(bsb, 2);  /* response delay / reserved */

    uint16_t dataLen = 0;
    BSB_IMPORT_u16(bsb, dataLen);

    if (BSB_IS_ERROR(bsb))
        return 0;

    const char *sname = profinet_service_name(serviceId, serviceType);
    if (sname)
        arkime_field_string_add(serviceField, session, sname, -1, TRUE);

    /* A Get/Set/Identify response, success or unsupported, only a device sends */
    if (sname && serviceId != PN_DCP_HELLO && (serviceType == 0x01 || serviceType == 0x05))
        arkime_session_confirm_protocol(session, "profinet");

    /* A Set writes device configuration, worth finding later */
    if (serviceId == PN_DCP_SET && serviceType == PN_DCP_REQUEST)
        arkime_session_add_tag(session, "profinet:dcp-set");

    if (dataLen > BSB_REMAINING(bsb))
        dataLen = BSB_REMAINING(bsb);

    BSB blocks;
    BSB_INIT(blocks, BSB_WORK_PTR(bsb), dataLen);

    profinet_dcp_blocks(session, &blocks, serviceId, serviceType);

    return 0;
}
/******************************************************************************/
LOCAL int profinet_process(ArkimeSession_t *UNUSED(session), ArkimePacket_t *const UNUSED(packet))
{
    return 1;
}
/******************************************************************************/
LOCAL ArkimePacketRC profinet_packet_enqueue(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len)
{
    uint8_t sessionId[ARKIME_SESSIONID_LEN];

    if (len < 2)
        return ARKIME_PACKET_CORRUPT;

    /* Only DCP is parsed. Cyclic RT and alarm frames go back to the unknown
     * ethertype handling, which registering this callback would otherwise
     * bypass, so saveUnknownPackets still decides what happens to them. */
    const uint16_t frameId = (data[0] << 8) | data[1];
    if (profinet_frame_name(frameId) == NULL)
        return arkime_packet_unknown_ether(batch, packet, data, len, 0x8892, "Ether");

    /* Need src/dst MACs for the session id */
    if ((int)packet->pktlen - (int)packet->etherOffset < 12)
        return ARKIME_PACKET_CORRUPT;

    packet->payloadOffset = data - packet->pkt;
    packet->payloadLen = len;

    profinet_create_sessionid(sessionId, packet);

    packet->hash = arkime_session_hash(sessionId);
    packet->mProtocol = mProtocolProfinet;

    return ARKIME_PACKET_DO_PROCESS;
}
/******************************************************************************/
/* PROFINET IO CM over DCE/RPC connectionless, UDP 34964 */

#define PN_RPC_HDR_LEN  80
#define PN_RPC_IF_UUID  24

/* Interface UUIDs with the first three fields in little endian order */
LOCAL const uint8_t pnioDeviceUuid[16]     = {0x01, 0x00, 0xa0, 0xde, 0x97, 0x6c, 0xd1, 0x11, 0x82, 0x71, 0x00, 0xa0, 0x24, 0x42, 0xdf, 0x7d};
LOCAL const uint8_t pnioControllerUuid[16] = {0x02, 0x00, 0xa0, 0xde, 0x97, 0x6c, 0xd1, 0x11, 0x82, 0x71, 0x00, 0xa0, 0x24, 0x42, 0xdf, 0x7d};
LOCAL const uint8_t pnioSupervisorUuid[16] = {0x03, 0x00, 0xa0, 0xde, 0x97, 0x6c, 0xd1, 0x11, 0x82, 0x71, 0x00, 0xa0, 0x24, 0x42, 0xdf, 0x7d};
LOCAL const uint8_t pnioParamUuid[16]      = {0x04, 0x00, 0xa0, 0xde, 0x97, 0x6c, 0xd1, 0x11, 0x82, 0x71, 0x00, 0xa0, 0x24, 0x42, 0xdf, 0x7d};

/******************************************************************************/
/* DCE/RPC encodes the first three UUID fields (4, 2 and 2 bytes) in whichever
 * byte order the drep at offset 4 asks for. PROFINET stacks send little endian
 * in practice, but a big endian drep is legal, so put the bytes in one order
 * before comparing instead of only matching the little endian form. */
LOCAL const char *profinet_cm_interface(const uint8_t *data)
{
    const uint8_t *in = data + PN_RPC_IF_UUID;
    uint8_t        uuid[16];

    if ((data[4] >> 4) == 1) {
        memcpy(uuid, in, 16);
    } else {
        uuid[0] = in[3];
        uuid[1] = in[2];
        uuid[2] = in[1];
        uuid[3] = in[0];
        uuid[4] = in[5];
        uuid[5] = in[4];
        uuid[6] = in[7];
        uuid[7] = in[6];
        memcpy(uuid + 8, in + 8, 8);
    }

    if (memcmp(uuid, pnioDeviceUuid, 16) == 0)
        return "Device";
    if (memcmp(uuid, pnioControllerUuid, 16) == 0)
        return "Controller";
    if (memcmp(uuid, pnioSupervisorUuid, 16) == 0)
        return "Supervisor";
    if (memcmp(uuid, pnioParamUuid, 16) == 0)
        return "ParameterServer";
    return NULL;
}
/******************************************************************************/
LOCAL const char *profinet_cm_service(uint16_t opnum)
{
    switch (opnum) {
    case 0:
        return "Connect";
    case 1:
        return "Release";
    case 2:
        return "Read";
    case 3:
        return "Write";
    case 4:
        return "Control";
    case 5:
        return "ReadImplicit";
    default:
        return NULL;
    }
}
/******************************************************************************/
LOCAL int profinet_cm_parser(ArkimeSession_t *session, void *UNUSED(uw), const uint8_t *data, int len, int UNUSED(which))
{
    if (len < PN_RPC_HDR_LEN || data[0] != 4)
        return 0;

    const char *iname = profinet_cm_interface(data);
    if (!iname)
        return 0;

    arkime_field_string_add(cmInterfaceField, session, iname, -1, TRUE);

    /* RPC response or fault from the side that was called */
    if (data[1] == 0x02 || data[1] == 0x03)
        arkime_session_confirm_protocol(session, "profinet-cm");

    /* opnum is drep dependent, same as the interface UUID above */
    const uint16_t opnum = (data[4] >> 4) == 1 ? (data[68] | (data[69] << 8))
                           : ((data[68] << 8) | data[69]);

    const char *sname = profinet_cm_service(opnum);
    if (sname)
        arkime_field_string_add(cmServiceField, session, sname, -1, TRUE);

    return 0;
}
/******************************************************************************/
LOCAL void profinet_cm_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (arkime_session_has_protocol(session, "profinet-cm"))
        return;

    if (len < PN_RPC_HDR_LEN)
        return;

    /* DCE/RPC connectionless version 4, request/response/fault */
    if (data[0] != 4)
        return;

    if (data[1] != 0x00 && data[1] != 0x02 && data[1] != 0x03)
        return;

    if (profinet_cm_interface(data) == NULL)
        return;

    arkime_session_add_protocol(session, "profinet-cm");
    /* The parser runs for this packet too, classify happens first */
    arkime_parsers_register(session, profinet_cm_parser, 0, 0);
}
/******************************************************************************/
void arkime_parser_init()
{
    frameField = arkime_field_define("profinet", "termfield",
                                     "profinet.frame", "PROFINET Frame", "profinet.frame",
                                     "PROFINET DCP frame types (DCP Hello, DCP Get/Set, DCP Identify Request/Response)",
                                     ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                     (char *)NULL);

    serviceField = arkime_field_define("profinet", "termfield",
                                       "profinet.service", "PROFINET DCP Service", "profinet.service",
                                       "PROFINET DCP services (Get, Set, Identify, Hello) and their responses",
                                       ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    optionField = arkime_field_define("profinet", "termfield",
                                      "profinet.option", "PROFINET DCP Option", "profinet.option",
                                      "PROFINET DCP block options (IP, DeviceProperties, DHCP, Control, DeviceInitiative, All)",
                                      ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    stationNameField = arkime_field_define("profinet", "lotermfield",
                                           "profinet.stationName", "PROFINET Station Name", "profinet.stationName",
                                           "PROFINET NameOfStation and alias names from DCP",
                                           ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                           (char *)NULL);

    vendorValueField = arkime_field_define("profinet", "termfield",
                                           "profinet.vendorValue", "PROFINET Device Vendor", "profinet.vendorValue",
                                           "PROFINET device vendor value from DCP, the device type string",
                                           ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                           (char *)NULL);

    vendorIdField = arkime_field_define("profinet", "integer",
                                        "profinet.vendorId", "PROFINET Vendor ID", "profinet.vendorId",
                                        "PROFINET vendor IDs from the DCP device id block",
                                        ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                        (char *)NULL);

    deviceIdField = arkime_field_define("profinet", "integer",
                                        "profinet.deviceId", "PROFINET Device ID", "profinet.deviceId",
                                        "PROFINET device IDs from the DCP device id block",
                                        ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                        (char *)NULL);

    ipField = arkime_field_define("profinet", "ip",
                                  "profinet.ip", "PROFINET DCP IP", "profinet.ip",
                                  "IP addresses carried in PROFINET DCP IP parameter blocks",
                                  ARKIME_FIELD_TYPE_IP_GHASH, ARKIME_FIELD_FLAG_CNT,
                                  (char *)NULL);

    cmInterfaceField = arkime_field_define("profinet", "termfield",
                                           "profinet.cmInterface", "PROFINET CM Interface", "profinet.cmInterface",
                                           "PROFINET IO CM RPC interfaces (Device, Controller, Supervisor, ParameterServer)",
                                           ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                           (char *)NULL);

    cmServiceField = arkime_field_define("profinet", "termfield",
                                         "profinet.cmService", "PROFINET CM Service", "profinet.cmService",
                                         "PROFINET IO CM services (Connect, Release, Read, Write, Control, ReadImplicit)",
                                         ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                         (char *)NULL);

    arkime_packet_set_ethernet_cb(0x8892, profinet_packet_enqueue);

    mProtocolProfinet = arkime_mprotocol_register("profinet",
                                                  0,
                                                  profinet_create_sessionid,
                                                  profinet_pre_process,
                                                  profinet_process,
                                                  NULL,
                                                  NULL,
                                                  600);

    arkime_parsers_classifier_register_port("profinet-cm", NULL, 34964, ARKIME_PARSERS_PORT_UDP, profinet_cm_classify);
    arkime_parsers_classifier_register_udp("profinet-cm", NULL, 0, (const uint8_t *)"\x04", 1, profinet_cm_classify);
}
