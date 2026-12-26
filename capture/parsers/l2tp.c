/* SPDX-License-Identifier: Apache-2.0
 *
 * L2TPv2 (RFC 2661) over UDP port 1701. Data messages carry PPP, which is decapsulated so
 * the IP inside is its own session. Control messages, and PPP that isn't IP like LCP and
 * the authentication, stay in the tunnel's UDP session, which is classified l2tp.
 */
#include "arkime.h"

extern ArkimeConfig_t        config;

#define L2TP_TYPE     0x80 // control message
#define L2TP_LENGTH   0x40
#define L2TP_SEQUENCE 0x08
#define L2TP_OFFSET   0x02
#define L2TP_PRIORITY 0x01

/******************************************************************************/
// Flags T L x x S x O P, then x x x x Ver. The reserved bits are 0 and the version is 2,
// L2F (1) and L2TPv3 (3) use the same port. A control message always has the length and
// sequence numbers, and never an offset or priority.
LOCAL gboolean l2tp_header_ok(const uint8_t *data, int len)
{
    if (len < 6 || (data[0] & 0x34) || data[1] != 2)
        return FALSE;

    if ((data[0] & L2TP_TYPE) &&
        (data[0] & (L2TP_TYPE | L2TP_LENGTH | L2TP_SEQUENCE | L2TP_OFFSET | L2TP_PRIORITY)) != (L2TP_TYPE | L2TP_LENGTH | L2TP_SEQUENCE))
        return FALSE;

    return TRUE;
}
/******************************************************************************/
LOCAL ArkimePacketRC l2tp_packet_enqueue(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len)
{
    // A control message is a plain UDP packet of the tunnel's session
    if (!l2tp_header_ok(data, len) || (data[0] & L2TP_TYPE))
        return ARKIME_PACKET_UNKNOWN_IP;

    int headerLen = 6; // flags and version, tunnel id, session id
    if (data[0] & L2TP_LENGTH) {
        if (len < 8)
            return ARKIME_PACKET_UNKNOWN_IP;

        // The length is the whole message, it can be more than was captured
        const int length = (data[2] << 8) | data[3];
        if (length < 8)
            return ARKIME_PACKET_UNKNOWN_IP;
        if (!ARKIME_PACKET_OUTER_LEN_STALE(packet))
            len = MIN(len, length);
        headerLen += 2;
    }

    BSB bsb;
    BSB_INIT(bsb, data, len);
    BSB_IMPORT_skip(bsb, headerLen);

    if (data[0] & L2TP_SEQUENCE)
        BSB_IMPORT_skip(bsb, 4); // Ns, Nr

    if (data[0] & L2TP_OFFSET) {
        uint16_t offset = 0;
        BSB_IMPORT_u16(bsb, offset);
        BSB_IMPORT_skip(bsb, offset);
    }

    if (BSB_IS_ERROR(bsb) || BSB_REMAINING(bsb) < 2)
        return ARKIME_PACKET_UNKNOWN_IP;

    packet->tunnel |= ARKIME_PACKET_TUNNEL_L2TP;

    // The same PPP as PPTP's, with or without the address and control bytes
    return arkime_packet_run_ethernet_cb(batch, packet, BSB_WORK_PTR(bsb), BSB_REMAINING(bsb), 0x880b, "l2tp");
}
/******************************************************************************/
LOCAL void l2tp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (l2tp_header_ok(data, len))
        arkime_session_add_protocol(session, "l2tp");
}
/******************************************************************************/
void arkime_parser_init()
{
    // Only one side has to use port 1701, the other can answer from any port
    arkime_packet_set_udpport_type_enqueue_cb(1701, ARKIME_PARSERS_PORT_UDP, l2tp_packet_enqueue);

    arkime_parsers_classifier_register_port("l2tp", NULL, 1701, ARKIME_PARSERS_PORT_UDP, l2tp_classify);
}
