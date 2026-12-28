/* udp.c
 *
 * Copyright 2019 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "arkime.h"
#include "patricia.h"
#include <inttypes.h>
#include <arpa/inet.h>
#include <errno.h>


/******************************************************************************/
extern ArkimeConfig_t        config;

extern uint32_t              pluginsCbs;
LOCAL int                    udp_raw_packet_func;

/******************************************************************************/
SUPPRESS_ALIGNMENT
LOCAL void udp_create_sessionid(uint8_t *sessionId, ArkimePacket_t *packet)
{
    const struct ip         *ip4 = (struct ip *)(packet->pkt + packet->ipOffset);
    const struct ip6_hdr    *ip6 = (struct ip6_hdr *)(packet->pkt + packet->ipOffset);
    const struct udphdr     *udphdr = (struct udphdr *)(packet->pkt + packet->payloadOffset);

    if (packet->v6) {
        arkime_session_id6(sessionId, ip6->ip6_src.s6_addr, udphdr->uh_sport,
                           ip6->ip6_dst.s6_addr, udphdr->uh_dport,
                           packet->vlan, packet->vni);
    } else {
        arkime_session_id(sessionId, ip4->ip_src.s_addr, udphdr->uh_sport,
                          ip4->ip_dst.s_addr, udphdr->uh_dport, packet->vlan, packet->vni);
    }
}
/******************************************************************************/
SUPPRESS_ALIGNMENT
LOCAL int udp_pre_process(ArkimeSession_t *session, ArkimePacket_t *const packet, int isNewSession)
{
    const struct ip           *ip4 = (struct ip *)(packet->pkt + packet->ipOffset);
    const struct ip6_hdr      *ip6 = (struct ip6_hdr *)(packet->pkt + packet->ipOffset);
    const struct udphdr       *udphdr = (struct udphdr *)(packet->pkt + packet->payloadOffset);

    if (isNewSession) {
        session->port1 = ntohs(udphdr->uh_sport);
        session->port2 = ntohs(udphdr->uh_dport);
        arkime_session_add_protocol(session, "udp");
    }

    int dir;
    if (ip4->ip_v == 4) {
        dir = (ARKIME_V6_TO_V4(session->addr1) == ip4->ip_src.s_addr &&
               ARKIME_V6_TO_V4(session->addr2) == ip4->ip_dst.s_addr);
    } else {
        dir = (memcmp(session->addr1.s6_addr, ip6->ip6_src.s6_addr, 16) == 0 &&
               memcmp(session->addr2.s6_addr, ip6->ip6_dst.s6_addr, 16) == 0);
    }

    packet->direction = (dir &&
                         session->port1 == ntohs(udphdr->uh_sport) &&
                         session->port2 == ntohs(udphdr->uh_dport)) ? 0 : 1;
    const int dblen = MIN(ntohs(udphdr->uh_ulen),
                          packet->pktlen - packet->payloadOffset) - 8;
    if (dblen > 0)
        session->databytes[packet->direction] += dblen;

    return 0;
}
/******************************************************************************/
LOCAL int udp_process(ArkimeSession_t *session, ArkimePacket_t *const packet)
{
    const uint8_t *data = packet->pkt + packet->payloadOffset + 8;
    int            len = MIN((packet->pkt[packet->payloadOffset + 4] << 8 | packet->pkt[packet->payloadOffset + 5]),
                             packet->payloadLen) - 8;

    if (len <= 0)
        return 1;

    if (session->firstBytesLen[packet->direction] == 0) {
        session->firstBytesLen[packet->direction] = MIN(8, len);
        memcpy(session->firstBytes[packet->direction], data, session->firstBytesLen[packet->direction]);

        arkime_parsers_classify_udp(session, data, len, packet->direction);

        if (config.yara && config.yaraEveryPacket && !session->stopYara) {
            arkime_yara_execute(session, data, len, packet->direction);
        }
    }

    arkime_packet_process_data(session, data, len, packet->direction);

    if (pluginsCbs & ARKIME_PLUGIN_UDP)
        arkime_plugins_cb_udp(session, data, len, packet->direction);

    // Called after classify so the protocols are set, the packet gives
    // access to the ip header and timestamp
    if (ARKIME_PARSERS_HAS_NAMED_FUNC(udp_raw_packet_func)) {
        arkime_parsers_call_named_func(udp_raw_packet_func, session, data, len, packet);
    }

    return 1;
}
/******************************************************************************/
void arkime_parser_init()
{
    udp_raw_packet_func = arkime_parsers_get_named_func("udp_raw_packet");

    mProtocolUdp = arkime_mprotocol_register("udp",
                                             ARKIME_MPROTOCOL_FLAG_COMMUNITYID | ARKIME_MPROTOCOL_FLAG_STREAMS_MED,
                                             udp_create_sessionid,
                                             udp_pre_process,
                                             udp_process,
                                             NULL,
                                             NULL,
                                             arkime_config_int(NULL, "udpTimeout", 60, 10, 0xffff));
}
