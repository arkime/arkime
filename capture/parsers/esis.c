/* esis.c  -- ES-IS (End System to Intermediate System) Protocol
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"

extern ArkimeConfig_t        config;

LOCAL int mProtocolEsis;
LOCAL int typeField;

/******************************************************************************/
LOCAL void esis_create_sessionid(uint8_t *sessionId, ArkimePacket_t *const packet)
{
    // One session per talker pair instead of one session for everything
    arkime_session_id_ether(sessionId, packet, 12);
}
/******************************************************************************/
LOCAL int esis_pre_process(ArkimeSession_t *session, ArkimePacket_t *const packet, int isNewSession)
{
    char msg[32];

    if (isNewSession)
        arkime_session_add_protocol(session, "esis");

    // The 0x82 NLPID byte is consumed by the ethernet dispatch, so the payload starts
    // at the length indicator and the PDU type is the 4th byte, like isis.c
    if (packet->payloadLen < 4) {
        return 0;
    }

    const uint8_t *data = packet->pkt + packet->payloadOffset;

    switch (data[3] & 0x1f) {
    case 2:
        arkime_field_string_add(typeField, session, "esh", -1, TRUE);
        break;
    case 4:
        arkime_field_string_add(typeField, session, "ish", -1, TRUE);
        break;
    case 6:
        arkime_field_string_add(typeField, session, "rd", -1, TRUE);
        break;
    default:
        snprintf(msg, sizeof(msg), "unknown-%d", data[3] & 0x1f);
        if (config.debug)
            LOG("esis %s\n", msg);
        arkime_field_string_add(typeField, session, msg, -1, TRUE);
    }

    return 0;
}
/******************************************************************************/
LOCAL int esis_process(ArkimeSession_t *UNUSED(session), ArkimePacket_t *const UNUSED(packet))
{
    return 1;
}
/******************************************************************************/
LOCAL ArkimePacketRC esis_packet_enqueue(ArkimePacketBatch_t *UNUSED(batch), ArkimePacket_t *const packet, const uint8_t *data, int len)
{
    uint8_t sessionId[ARKIME_SESSIONID_LEN];

    // Need src/dst MACs for the session id
    if ((int)packet->pktlen - (int)packet->etherOffset < 12)
        return ARKIME_PACKET_CORRUPT;

    packet->payloadOffset = data - packet->pkt;
    packet->payloadLen = len;

    esis_create_sessionid(sessionId, packet);

    packet->hash = arkime_session_hash(sessionId);
    packet->mProtocol = mProtocolEsis;

    return ARKIME_PACKET_DO_PROCESS;
}
/******************************************************************************/
void arkime_parser_init()
{
    // 802.3 LLC frames (fe fe 03) are dispatched on their OSI NLPID
    arkime_packet_set_ethernet_cb(0x82, esis_packet_enqueue);
    mProtocolEsis = arkime_mprotocol_register("esis",
                                              0,
                                              esis_create_sessionid,
                                              esis_pre_process,
                                              esis_process,
                                              NULL,
                                              NULL,
                                              600);


    typeField = arkime_field_define("esis", "lotermfield",
                                    "esis.type", "Type", "esis.type",
                                    "ES-IS PDU Type",
                                    ARKIME_FIELD_TYPE_STR_GHASH, 0,
                                    (char *)NULL);
}
