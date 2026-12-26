/* Copyright 2019 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"
#include <net/ethernet.h>

extern ArkimeConfig_t        config;

/******************************************************************************/
// Whether the 2 bytes are an ethertype an Ethernet frame inside a pseudowire would have
LOCAL gboolean mpls_is_ethertype(const uint8_t *data)
{
    switch (data[0] << 8 | data[1]) {
    case ETHERTYPE_IP:
    case ETHERTYPE_IPV6:
    case ETHERTYPE_ARP:
    case ETHERTYPE_VLAN:
    case ARKIME_ETHERTYPE_QINQ:
    case ARKIME_ETHERTYPE_MPLS:
        return TRUE;
    }
    return FALSE;
}
/******************************************************************************/
SUPPRESS_ALIGNMENT
LOCAL ArkimePacketRC mpls_packet_enqueue(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len)
{
    while (1) {
        if (len < 4 + (int)sizeof(struct ip)) {
            return ARKIME_PACKET_CORRUPT;
        }

        int S = data[2] & 0x1;

        data += 4;
        len -= 4;

        if (S) {
            packet->tunnel |= ARKIME_PACKET_TUNNEL_MPLS;
            switch (data[0] >> 4) {
            case 4:
                if (len < (int)sizeof(struct ip))
                    return ARKIME_PACKET_CORRUPT;
                return arkime_packet_run_ethernet_cb(batch, packet, data, len, ETHERTYPE_IP, "MPLS");
            case 6:
                if (len < (int)sizeof(struct ip6_hdr))
                    return ARKIME_PACKET_CORRUPT;
                return arkime_packet_run_ethernet_cb(batch, packet, data, len, ETHERTYPE_IPV6, "MPLS");
            case 0:
                // An Ethernet pseudowire with a control word (RFC 4385) before the frame. A
                // frame with no control word, or another kind of pseudowire, can start with
                // a 0 nibble too, so the control word's reserved bits have to be 0 and only
                // the frame after it can have an ethertype
                if (data[0] == 0 && data[1] == 0 && mpls_is_ethertype(data + 4 + 12) && !mpls_is_ethertype(data + 12))
                    return arkime_packet_run_ethernet_cb(batch, packet, data + 4, len - 4, ARKIME_ETHERTYPE_ETHER, "MPLS");
                return ARKIME_PACKET_UNKNOWN_ETHER;
            default:
#ifdef DEBUG_PACKET
                LOG("BAD PACKET: Unknown mpls type %d", data[0] >> 4);
#endif
                return ARKIME_PACKET_UNKNOWN_ETHER;
            }
        }
    }
    return ARKIME_PACKET_CORRUPT;
}
/******************************************************************************/
void arkime_parser_init()
{
    arkime_packet_set_ethernet_cb(ARKIME_ETHERTYPE_MPLS, mpls_packet_enqueue);
}
