/* Copyright 2019 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"
#include <net/ethernet.h>

extern ArkimeConfig_t        config;

/******************************************************************************/
SUPPRESS_ALIGNMENT
LOCAL ArkimePacketRC gtp_packet_enqueue(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len)
{
    if (len <= 12)
        return ARKIME_PACKET_UNKNOWN_IP;

    if ((data[0] & 0xf0) != 0x30 || data[1] != 0xff)
        return ARKIME_PACKET_UNKNOWN_IP;

    if ((data[2] << 8 | data[3]) != len - 8 && !ARKIME_PACKET_OUTER_LEN_STALE(packet))
        return ARKIME_PACKET_UNKNOWN_IP;

    BSB bsb;
    BSB_INIT(bsb, data, len);

    uint8_t  flags = 0;
    uint8_t  next = 0;

    BSB_IMPORT_u08(bsb, flags);
    BSB_IMPORT_skip(bsb, 1); // mtype
    BSB_IMPORT_skip(bsb, 2); // mlen
    BSB_IMPORT_skip(bsb, 4); // teid
    if (flags & 0x7) {
        BSB_IMPORT_skip(bsb, 3);
        BSB_IMPORT_u08(bsb, next);
    }

    while (next != 0 && !BSB_IS_ERROR(bsb)) {
        uint8_t extlen = 0;
        BSB_IMPORT_u08(bsb, extlen);
        if (extlen == 0) {
            return ARKIME_PACKET_UNKNOWN_IP;
        }
        BSB_IMPORT_skip(bsb, extlen * 4 - 2);
        BSB_IMPORT_u08(bsb, next);
    }

    if (BSB_IS_ERROR(bsb)) {
        return ARKIME_PACKET_UNKNOWN_IP;
    }

    packet->tunnel |= ARKIME_PACKET_TUNNEL_GTP;

    BSB_IMPORT_u08(bsb, flags);
    BSB_IMPORT_rewind(bsb, 1);

    if ((flags & 0xf0) == 0x60)
        return arkime_packet_run_ethernet_cb(batch, packet, BSB_WORK_PTR(bsb), BSB_REMAINING(bsb), ETHERTYPE_IPV6, "gtp");
    return arkime_packet_run_ethernet_cb(batch, packet, BSB_WORK_PTR(bsb), BSB_REMAINING(bsb), ETHERTYPE_IP, "gtp");
}
/******************************************************************************/
LOCAL void gtp_control_udp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (len < 8)
        return;

    uint8_t version = (data[0] >> 5) & 0x07;
    uint16_t msgLen = (data[2] << 8) | data[3];

    if (version == 2 && msgLen <= len - 4) {
        arkime_session_add_protocol(session, "gtp");
    } else if (version == 1 && data[1] != 0xff && msgLen <= len - 8) {
        arkime_session_add_protocol(session, "gtp");
    } else if (version == 0 && msgLen <= len - 4) {
        arkime_session_add_protocol(session, "gtp");
    }
}
/******************************************************************************/
void arkime_parser_init()
{
    arkime_packet_set_udpport_enqueue_cb(2152, gtp_packet_enqueue);

    arkime_parsers_classifier_register_port("gtp", NULL, 2123, ARKIME_PARSERS_PORT_UDP_DST, gtp_control_udp_classify);
    arkime_parsers_classifier_register_port("gtp", NULL, 3386, ARKIME_PARSERS_PORT_UDP, gtp_control_udp_classify);
    arkime_parsers_classifier_register_port("gtp", NULL, 2152, ARKIME_PARSERS_PORT_UDP, gtp_control_udp_classify);
}
