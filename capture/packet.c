/******************************************************************************/
/* packet.c  -- Functions for acquiring data
 *
 * Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "arkime.h"
#include "patricia.h"
#include <inttypes.h>
#include <arpa/inet.h>
#include <net/ethernet.h>
#include <errno.h>
#include "pcap.h"
#include "arkimeconfig.h"

//#define DEBUG_PACKET

/******************************************************************************/
extern ArkimeConfig_t        config;
extern ArkimeFileInfo_t      fileInfo[256];

ArkimeCounters_t             arkimeCounters;

LOCAL uint64_t               initialDropped = 0;
LOCAL uint8_t                firstPacket = 0;
struct timeval               initialPacket; // Don't make LOCAL for now because of netflow plugin

extern uint32_t              pluginsCbs;

int                          mac1Field;
int                          mac2Field;
int                          vlanField;
LOCAL int                    dot1qField;
LOCAL int                    dot1adField;
int                          vniField;
LOCAL int                    oui1Field;
LOCAL int                    oui2Field;
LOCAL int                    outermac1Field;
LOCAL int                    outermac2Field;
LOCAL int                    outeroui1Field;
LOCAL int                    outeroui2Field;
LOCAL int                    outerip1Field;
LOCAL int                    outerip2Field;
LOCAL int                    dscpField[2];
LOCAL int                    ttlField[2];

LOCAL uint64_t               droppedFrags;
LOCAL uint32_t               fragsPackets;  // packets from the wire held across all frags, under the frags lock
LOCAL gboolean               trimEthernetPadding;

LOCAL patricia_tree_t       *ipTree4 = 0;
LOCAL patricia_tree_t       *ipTree6 = 0;
LOCAL patricia_tree_t       *newipTree4 = 0;
LOCAL patricia_tree_t       *newipTree6 = 0;

extern ArkimeFieldOps_t      readerFieldOps[256];
extern ArkimeSchemeAction_t *schemeActions[256];

typedef struct {
    union {
        ArkimePacketEnqueue_cb  cb;
        ArkimePacketEnqueue_cb2 cb2;
    };
    void *cbuw;
    int   isCb2;
    int   udpType; // ARKIME_PARSERS_PORT_UDP_SRC and/or _DST, which udp ports it is tried on
} ArkimePacketEnqueue_t;

LOCAL ArkimePacketEnqueue_t *udpPortCbs[0x10000];
LOCAL ArkimePacketEnqueue_t *ethernetCbs[0x10000];
LOCAL ArkimePacketEnqueue_t *ipCbs[ARKIME_IPPROTO_MAX];

int                          mProtocolTcp;
int                          mProtocolUdp;
int                          mProtocolIcmp;
int                          mProtocolIcmpv6;
int                          mProtocolSctp;
int                          mProtocolEsp;

extern ArkimeProtocol_t      mProtocols[ARKIME_MPROTOCOL_MAX];

ARKIME_LOCK_DEFINE(fileInfoLock);

/******************************************************************************/

typedef struct {
    ArkimePacketHead_t    packetQ;
    GThread              *thread;
    uint64_t              overloadDrops;
    uint32_t              overloadDropTimes;
    uint64_t              writtenBytes;
    uint64_t              unwrittenBytes;
    int                   inProgress;
} ARKIME_CACHE_ALIGN PacketThreadData_t;
LOCAL PacketThreadData_t packetThreadData[ARKIME_MAX_PACKET_THREADS];

LOCAL  ARKIME_LOCK_DEFINE(frags);

LOCAL ArkimePacketRC arkime_packet_ip4(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len);
LOCAL ArkimePacketRC arkime_packet_ip6(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len);
LOCAL ArkimePacketRC arkime_packet_frame_relay(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len);
LOCAL ArkimePacketRC arkime_packet_ether(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len);
LOCAL int arkime_packet_dlt(const ArkimePacket_t *const packet);

// ip version, src, dst, id (ip4 uses 4/4/2 bytes and 1 for the protocol, ip6 16/16/4), vlan
#define ARKIME_FRAG_KEY_LEN 42
// Same as the BSD stacks, a smaller cap would let fragments hide from us but not the host
#define ARKIME_FRAG_MAX_PER_DATAGRAM 128

// How much of the tcp/udp payload is part of the dedup hash, checksums alone are easy to match
#define ARKIME_DEDUP_PAYLOAD_LEN 32

typedef struct arkimefrags_t {
    ArkimePacketHead_t     packets;
    struct arkimefrags_t  *fragh_next, *fragh_prev;
    struct arkimefrags_t  *fragl_next, *fragl_prev;
    uint32_t               fragh_bucket;
    uint32_t               fragh_hash;
    uint8_t                key[ARKIME_FRAG_KEY_LEN];
    ArkimePacket_t        *dups;        // exact duplicate fragments, only kept so they can be saved
    uint32_t               secs;
    uint32_t               dataEnd;     // where the last fragment says the datagram ends, if haveNoFlags
    uint32_t               held;        // packets from the wire held in packets and dups, this datagram's share of fragsPackets
    uint16_t               dupCount;
    char                   haveNoFlags;
    char                   tooMany;     // hit ARKIME_FRAG_MAX_PER_DATAGRAM, only waiting for the start
} ArkimeFrags_t;

typedef struct {
    ArkimePacketHead_t     packets;
    struct arkimefrags_t  *fragh_next, *fragh_prev;
    struct arkimefrags_t  *fragl_next, *fragl_prev;
    uint32_t               fragh_count;
    uint32_t               fragl_count;
} ArkimeFragsHead_t;

typedef HASH_VAR(h_, ArkimeFragsHash_t, ArkimeFragsHead_t, 10007);

LOCAL ArkimeFragsHash_t          fragsHash;
LOCAL ArkimeFragsHead_t          fragsList;

// These are in network byte order
LOCAL ArkimeDropHashGroup_t      packetDrop4;
LOCAL ArkimeDropHashGroup_t      packetDrop6;
LOCAL ArkimeDropHashGroup_t      packetDrop4S;
LOCAL ArkimeDropHashGroup_t      packetDrop6S;
extern ArkimeSessionIdTracking   sessionIdTracking;
// A session drop is the whole session id, or without its first 4 bytes, the length and the vlan/vni,
// when sessions aren't told apart by the vlan/vni, which keeps the saved drops the same as before.
// Either way the key is a multiple of 4 bytes, so the hash uses all of it.
#define ARKIME_PACKET_DROP_SESSION_KEY(sessionId) ((sessionId) + (sessionIdTracking == ARKIME_TRACKING_NONE ? 4 : 0))
// The 4 bytes an address drop key has after the address when sessions are told apart by vlan/vni
#define ARKIME_PACKET_DROP_TRACK_LEN 4


LOCAL int runThreads = 1;
LOCAL int packetThreadsRunning;

LOCAL int arkime_packet_thread_init_func;
LOCAL int arkime_packet_thread_exit_func;

#ifndef IPPROTO_IPV4
#define IPPROTO_IPV4            4
#endif

/******************************************************************************/
ArkimePacket_t *arkime_packet_alloc()
{
    return ARKIME_TYPE_ALLOC0(ArkimePacket_t);
}

/******************************************************************************/
LOCAL void arkime_packet_freelist_init()
{
}

/******************************************************************************/
void arkime_packet_free(ArkimePacket_t *packet)
{
    // fragPackets shares space with readerFilePos, it is only a list when wasfrag is set
    if (unlikely(packet->wasfrag)) {
        ArkimePacket_t *fpacket;
        while ((fpacket = packet->fragPackets)) {
            packet->fragPackets = fpacket->packet_next;
            arkime_packet_free(fpacket);
        }
    }

    if (packet->copied) {
        free(packet->pkt);
    }

    ARKIME_TYPE_FREE(ArkimePacket_t, packet);
}

/******************************************************************************/
void arkime_packet_process_data(ArkimeSession_t *session, const uint8_t *data, int len, int which)
{
    for (int i = 0; i < session->parserNum; i++) {
        if (session->parserInfo[i].parserFunc) {
            int consumed = session->parserInfo[i].parserFunc(session, session->parserInfo[i].uw, data, len, which);
            if (consumed) {
                if (consumed == ARKIME_PARSER_UNREGISTER) {
                    if (session->parserInfo[i].parserFreeFunc) {
                        session->parserInfo[i].parserFreeFunc(session, session->parserInfo[i].uw);
                    }
                    memset(&session->parserInfo[i], 0, sizeof(session->parserInfo[i]));
                    continue;
                }
                session->consumed[which] += consumed;
            }

            if (consumed >= len)
                break;
        }
    }
}
/******************************************************************************/
void arkime_packet_thread_wake(int thread)
{
    if (thread >= config.packetThreads) {
        LOGEXIT("ERROR - arkime_packet_thread_wake called with invalid thread %d", thread);
    }

    if (thread < 0) {
        for (thread = 0; thread < config.packetThreads; thread++) {
            ARKIME_LOCK(packetThreadData[thread].packetQ.lock);
            ARKIME_COND_SIGNAL(packetThreadData[thread].packetQ.lock);
            ARKIME_UNLOCK(packetThreadData[thread].packetQ.lock);
        }
        return;
    }

    ARKIME_LOCK(packetThreadData[thread].packetQ.lock);
    ARKIME_COND_SIGNAL(packetThreadData[thread].packetQ.lock);
    ARKIME_UNLOCK(packetThreadData[thread].packetQ.lock);
}
/******************************************************************************/
/* Only called on main thread, we busy block until all packet threads are empty.
 * Should only be used by tests and at end
 */
void arkime_packet_flush()
{
    gboolean mainThread = arkime_is_main_thread();
    int flushed = 0;
    while (!flushed) {
        flushed = !arkime_session_cmd_outstanding();

        for (int t = 0; t < config.packetThreads; t++) {
            ARKIME_LOCK(packetThreadData[t].packetQ.lock);
            if (DLL_COUNT(packet_, &packetThreadData[t].packetQ) > 0) {
                flushed = 0;
            }
            ARKIME_UNLOCK(packetThreadData[t].packetQ.lock);
            if (mainThread) {
                g_main_context_iteration(NULL, FALSE);
            } else {
                usleep(10000);
            }
        }
    }
}
/******************************************************************************/
// Count a packet as it was seen on the wire, and write it to disk if save is set
LOCAL void arkime_packet_save(ArkimeSession_t *session, ArkimePacket_t *packet, int direction, int thread, gboolean save)
{
    session->packets[direction]++;
    session->bytes[direction] += packet->pktlen;

    uint32_t packets = session->packets[0] + session->packets[1];

    if (save) {
        arkime_writer_write(session, packet);

        // If writerFilePos is 0, then the writer couldn't save the packet
        if (packet->writerFilePos == 0) {
            if (!session->diskOverload) {
                arkime_session_add_tag(session, "pcap-disk-overload");
                session->diskOverload = 1;
            }
            packetThreadData[thread].unwrittenBytes += packet->pktlen;
        } else {

            packetThreadData[thread].writtenBytes += packet->pktlen;

            // If the last fileNum used in the session isn't the same as the
            // latest packets fileNum then we need to add to the filePos and
            // fileNum arrays.
            uint16_t len;
            if (session->lastFileNum != packet->writerFileNum) {
                session->lastFileNum = packet->writerFileNum;
                g_array_append_val(session->fileNumArray, packet->writerFileNum);
                int64_t pos = -1LL * packet->writerFileNum;
                g_array_append_val(session->filePosArray, pos);

                if (config.enablePacketLen) {
                    len = 0;
                    g_array_append_val(session->fileLenArray, len);
                }
            }

            g_array_append_val(session->filePosArray, packet->writerFilePos);

            if (config.enablePacketLen) {
                len = MIN(16 + packet->pktlen, 0xffff);
                g_array_append_val(session->fileLenArray, len);
            }
        }
    } else {
        // If we hit stopSaving for this session and try and save 1 more packet then
        // add truncated-pcap tag to the session. A stopSaving of 0 is checked too, a mid save
        // that lands right on the limit leaves 0 before any packet has been skipped
        if (packets - 1 == session->stopSaving) {
            arkime_session_set_stop_saving(session);
        }
        packetThreadData[thread].unwrittenBytes += packet->pktlen;
    }
}
/******************************************************************************/
// Save a tunneled packet's outer macs and ips. A tunnel that carries both directions sends the
// reply back to where the request came from, so those are kept by the session's side like the
// inner addresses. A mirror, such as ERSPAN or VXLAN traffic mirroring, sends both directions
// from the mirror to the collector, so those are kept as they are on the wire. Until a packet
// shows the tunnel carries both directions they are kept as on the wire.
SUPPRESS_ALIGNMENT
LOCAL void arkime_packet_outer_add(ArkimeSession_t *session, const ArkimePacket_t *packet, gboolean hasOuterMac, gboolean hasOuterIp)
{
    const uint8_t *dstMac = packet->pkt + packet->outerEtherOffset;
    const uint8_t *srcMac = dstMac + 6;
    struct in6_addr srcIp, dstIp;

    if (hasOuterIp) {
        if (packet->outerv6 == 0) {
            const struct ip *ip4 = (struct ip *)(packet->pkt + packet->outerIpOffset);
            memset(&srcIp, 0, sizeof(srcIp));
            ((uint32_t *)srcIp.s6_addr)[2] = htonl(0xffff);
            dstIp = srcIp;
            ((uint32_t *)srcIp.s6_addr)[3] = ip4->ip_src.s_addr;
            ((uint32_t *)dstIp.s6_addr)[3] = ip4->ip_dst.s_addr;
        } else {
            const struct ip6_hdr *ip6 = (struct ip6_hdr *)(packet->pkt + packet->outerIpOffset);
            srcIp = ip6->ip6_src;
            dstIp = ip6->ip6_dst;
        }
    }

    // Decided by the first packet from the second side, a reply to a saved outer source, or a
    // request from a saved outer destination. Sessions that never set a direction, like arp,
    // only have the one side
    const int seen = 1 << packet->direction;
    if (!session->outerTwoWay && session->outerSeen && !(session->outerSeen & seen)) {
        if (packet->direction == 1) {
            session->outerTwoWay = hasOuterIp ? arkime_field_ip_has(outerip1Field, session, &dstIp)
                                   : arkime_field_mac_has(outermac1Field, session, dstMac);
        } else if (hasOuterIp ? arkime_field_ip_has(outerip2Field, session, &srcIp)
                   : arkime_field_mac_has(outermac2Field, session, srcMac)) {
            // What was saved came from replies, which are backwards by session side
            session->outerTwoWay = 1;
            arkime_field_swap(outermac1Field, outermac2Field, session);
            arkime_field_swap(outeroui1Field, outeroui2Field, session);
            arkime_field_swap(outerip1Field, outerip2Field, session);
        }
    }
    session->outerSeen |= seen;

    const gboolean swap = session->outerTwoWay && packet->direction == 1;

    if (hasOuterMac) {
        arkime_field_macoui_add(session, outermac1Field, outeroui1Field, swap ? dstMac : srcMac);
        arkime_field_macoui_add(session, outermac2Field, outeroui2Field, swap ? srcMac : dstMac);
    }

    if (hasOuterIp) {
        arkime_field_ip6_add(outerip1Field, session, (swap ? &dstIp : &srcIp)->s6_addr);
        arkime_field_ip6_add(outerip2Field, session, (swap ? &srcIp : &dstIp)->s6_addr);
    }
}
/******************************************************************************/
SUPPRESS_ALIGNMENT
LOCAL void arkime_packet_process(ArkimePacket_t *packet, int thread)
{
#ifdef DEBUG_PACKET
    LOG("Processing %p %d", packet, packet->pktlen);
#endif

    // A packet of a datagram that was given up on is processed long after it was read, the
    // packets around it are newer, so it doesn't turn the time back
    if (likely(!packet->fragGiveUp) || packet->ts.tv_sec > arkimeThreadData[thread].lastPacketSecs)
        arkimeThreadData[thread].lastPacketSecs = packet->ts.tv_sec;

    arkime_pq_run(thread, 10);

    ArkimeSession_t      *session;
    struct ip            *ip4 = (struct ip *)(packet->pkt + packet->ipOffset);
    const struct ip6_hdr *ip6 = (struct ip6_hdr *)(packet->pkt + packet->ipOffset);
    uint8_t               sessionId[ARKIME_SESSIONID_LEN];


    mProtocols[packet->mProtocol].createSessionId(sessionId, packet);

    if ((sessionId[0] & 0x03) != 0 || sessionId[0] > ARKIME_SESSIONID_LEN) {
        LOGEXIT("ERROR - Session ID must be aligned to 4 bytes and <= %d, protocol %s is not (%d)", ARKIME_SESSIONID_LEN, mProtocols[packet->mProtocol].name, sessionId[0]);
    }

    // Try at most 2 times
    int isNew;

    for (int i = 0; i < 2; i++) {
        session = arkime_session_find_or_create(packet->mProtocol, packet->hash, sessionId, &isNew);

        if (isNew) {
            session->saveTime = packet->ts.tv_sec + mProtocols[packet->mProtocol].saveTimeout;
            // The first packet on the wire of a reassembled packet is earlier than the reassembled one
            session->firstPacket = packet->ts;
            if (packet->wasfrag) {
                for (const ArkimePacket_t *fpacket = packet->fragPackets; fpacket; fpacket = fpacket->packet_next) {
                    if (timercmp(&fpacket->ts, &session->firstPacket, <))
                        session->firstPacket = fpacket->ts;
                }
            }
            session->thread = thread;

            if (packet->ipProtocol) {
                session->ipProtocol = packet->ipProtocol;
                if (ip4->ip_v == 4) {
                    ((uint32_t *)session->addr1.s6_addr)[2] = htonl(0xffff);
                    ((uint32_t *)session->addr1.s6_addr)[3] = ip4->ip_src.s_addr;
                    ((uint32_t *)session->addr2.s6_addr)[2] = htonl(0xffff);
                    ((uint32_t *)session->addr2.s6_addr)[3] = ip4->ip_dst.s_addr;
                    session->ip_tos = ip4->ip_tos;
                } else {
                    session->addr1 = ip6->ip6_src;
                    session->addr2 = ip6->ip6_dst;
                    session->ip_tos = 0;
                    session->v6 = 1;
                }
            }
        }

        int rc = mProtocols[packet->mProtocol].preProcess(session, packet, isNew);

        // Close out the old session and create a new one
        if (rc == 1) {
            void arkime_session_save(ArkimeSession_t *session);
            arkime_session_save(session);
            continue;
        }
        break;
    }

    if (session->stopSPI) {
        arkime_packet_free(packet);
        return;
    }
    if (unlikely(packet->fragGiveUp)) {
        // See above, it can be from before the session's other packets
        if (timercmp(&session->lastPacket, &packet->ts, <))
            session->lastPacket = packet->ts;
        if (timercmp(&packet->ts, &session->firstPacket, <))
            session->firstPacket = packet->ts;
    } else {
        session->lastPacket = packet->ts;
    }

    if (isNew) {
        arkime_parsers_initial_tag(session);
        if (readerFieldOps[packet->readerPos].num)
            arkime_field_ops_run(session, &readerFieldOps[packet->readerPos]);

        if (schemeActions[packet->readerPos] && schemeActions[packet->readerPos]->ops.num) {
            arkime_field_ops_run(session, &schemeActions[packet->readerPos]->ops);
        }

        if (pluginsCbs & ARKIME_PLUGIN_NEW)
            arkime_plugins_cb_new(session);

        if (ARKIME_EVENT_HAS_LISTENERS(arkimeSessionNewEvent))
            arkime_event_fire(arkimeSessionNewEvent, session, NULL, 0);

        arkime_rules_session_create(session);
    }

    /* Check if the stop saving bpf filters match */
    if (session->packets[packet->direction] == 0 && session->stopSaving == 0xffff) {
        arkime_rules_run_session_setup(session, packet);
    }

    // A reassembled packet counts every packet it was made from, so remember where we were
    const uint32_t prevPackets = session->packets[packet->direction];

    // Packets are saved until stopSaving of them have been
    const gboolean save = session->packets[0] + session->packets[1] < session->stopSaving;

    if (unlikely(packet->wasfrag)) {
        // A reassembled packet never existed on the wire, count and save the packets it was made
        // from. Part of a datagram can't be put back together, so they are all saved or none are.
        ArkimePacket_t *fpacket;
        while ((fpacket = packet->fragPackets)) {
            packet->fragPackets = fpacket->packet_next;
            arkime_packet_save(session, fpacket, packet->direction, thread, save);
            packet->writerFileNum = fpacket->writerFileNum;
            packet->writerFilePos = fpacket->writerFilePos;
            arkime_packet_free(fpacket);
        }

        // Saving them all can go past the limit, move it to where we are so the next
        // packet is still the first one not saved. 0xffff is no limit.
        const uint32_t packets = session->packets[0] + session->packets[1];
        if (save && session->stopSaving != 0xffff && packets > session->stopSaving) {
            session->stopSaving = MIN(packets, 0xfffe);
        }
    } else {
        arkime_packet_save(session, packet, packet->direction, thread, save);
    }

    // Done after all the packets of a reassembled packet are saved so they stay in the same session doc
    if (session->packets[0] + session->packets[1] >= session->maxPackets || session->midSave) {
        arkime_session_mid_save(session, packet->ts.tv_sec);
    }

    // Check the first 10 packets for dscp, vlans, tunnels, and macs
    if (prevPackets < 10) {
        const uint8_t *pcapData = packet->pkt;
        const int dlt = arkime_packet_dlt(packet);

        if (packet->ipProtocol) {
            int tc = ip4->ip_v == 4 ? ip4->ip_tos >> 2 : (int)((ntohl(ip6->ip6_flow) >> 22) & 0x3f);
            if (tc != 0) {
                arkime_field_int_add(dscpField[packet->direction], session, tc);
            }

            int ttl = ip4->ip_v == 4 ? ip4->ip_ttl : ip6->ip6_hops;
            arkime_field_int_add(ttlField[packet->direction], session, ttl);
        }

        if (dlt == DLT_EN10MB) {
            if (packet->direction == 1) {
                arkime_field_macoui_add(session, mac1Field, oui1Field, packet->pkt + packet->etherOffset);
                arkime_field_macoui_add(session, mac2Field, oui2Field, packet->pkt + packet->etherOffset + 6);
            } else {
                arkime_field_macoui_add(session, mac1Field, oui1Field, packet->pkt + packet->etherOffset + 6);
                arkime_field_macoui_add(session, mac2Field, oui2Field, packet->pkt + packet->etherOffset);
            }

            int n = 12;
            while (n + 3 < packet->pktlen &&
                   ((pcapData[n] == 0x81 && pcapData[n + 1] == 0x00) || (pcapData[n] == 0x88 && pcapData[n + 1] == 0xa8))) {
                uint16_t vlan = ((uint16_t)(pcapData[n + 2] << 8 | pcapData[n + 3])) & 0xfff;
                arkime_field_int_add(vlanField, session, vlan);
                if (pcapData[n] == 0x81 && pcapData[n + 1] == 0x00) {
                    arkime_field_int_add(dot1qField, session, vlan);
                } else {
                    arkime_field_int_add(dot1adField, session, vlan);
                }
                n += 4;
            }

            if (session->ethertype == 0 && n + 1 < packet->pktlen) {
                session->ethertype = (pcapData[n] << 8) | pcapData[n + 1];
            }
        } else if (dlt == DLT_ETHERNET_MPACKET) {
            // mPacket inner Ethernet frame starts at etherOffset (past the preamble)
            const uint8_t *ed = packet->pkt + packet->etherOffset;
            int eavail = (int)packet->pktlen - (int)packet->etherOffset;
            if (packet->direction == 1) {
                arkime_field_macoui_add(session, mac1Field, oui1Field, ed);
                arkime_field_macoui_add(session, mac2Field, oui2Field, ed + 6);
            } else {
                arkime_field_macoui_add(session, mac1Field, oui1Field, ed + 6);
                arkime_field_macoui_add(session, mac2Field, oui2Field, ed);
            }

            int n = 12;
            while (n + 3 < eavail &&
                   ((ed[n] == 0x81 && ed[n + 1] == 0x00) || (ed[n] == 0x88 && ed[n + 1] == 0xa8))) {
                uint16_t vlan = ((uint16_t)(ed[n + 2] << 8 | ed[n + 3])) & 0xfff;
                arkime_field_int_add(vlanField, session, vlan);
                if (ed[n] == 0x81 && ed[n + 1] == 0x00) {
                    arkime_field_int_add(dot1qField, session, vlan);
                } else {
                    arkime_field_int_add(dot1adField, session, vlan);
                }
                n += 4;
            }

            if (session->ethertype == 0 && n + 1 < eavail) {
                session->ethertype = (ed[n] << 8) | ed[n + 1];
            }
        }

        if (packet->vlan) {
            arkime_field_int_add(vlanField, session, packet->vlan);
            if (!packet->vlanCopy)
                arkime_field_int_add(dot1qField, session, packet->vlan);
        }

        if (packet->vni)
            arkime_field_int_add(vniField, session, packet->vni);

        const gboolean hasOuterMac = packet->etherOffset != 0 && packet->outerEtherOffset != packet->etherOffset;
        const gboolean hasOuterIp = packet->outerIpOffset != 0 && packet->outerIpOffset != packet->ipOffset;
        if (hasOuterMac || hasOuterIp)
            arkime_packet_outer_add(session, packet, hasOuterMac, hasOuterIp);

        if (packet->tunnel & ARKIME_PACKET_TUNNEL_GRE) {
            arkime_session_add_protocol(session, "gre");
        }

        if (packet->tunnel & ARKIME_PACKET_TUNNEL_PPPOE) {
            arkime_session_add_protocol(session, "pppoe");
        }

        if (packet->tunnel & ARKIME_PACKET_TUNNEL_PPP) {
            arkime_session_add_protocol(session, "ppp");
        }

        if (packet->tunnel & ARKIME_PACKET_TUNNEL_MPLS) {
            arkime_session_add_protocol(session, "mpls");
        }

        if (packet->tunnel & ARKIME_PACKET_TUNNEL_GTP) {
            arkime_session_add_protocol(session, "gtp");
        }

        if (packet->tunnel & ARKIME_PACKET_TUNNEL_VXLAN) {
            arkime_session_add_protocol(session, "vxlan");
        }

        if (packet->tunnel & ARKIME_PACKET_TUNNEL_VXLAN_GPE) {
            arkime_session_add_protocol(session, "vxlan-gpe");
        }

        if (packet->tunnel & ARKIME_PACKET_TUNNEL_GENEVE) {
            arkime_session_add_protocol(session, "geneve");
        }

        if (packet->tunnel & ARKIME_PACKET_TUNNEL_AH) {
            arkime_session_add_protocol(session, "ah");
        }

        if (packet->tunnel & ARKIME_PACKET_TUNNEL_ERSPAN) {
            arkime_session_add_protocol(session, "erspan");
        }

        if (packet->tunnel & ARKIME_PACKET_TUNNEL_L2TP) {
            arkime_session_add_protocol(session, "l2tp");
        }
    }

    if (mProtocols[packet->mProtocol].process) {
        // If there is a process callback, call and determine if we free the packet.

        if (mProtocols[packet->mProtocol].process(session, packet))
            arkime_packet_free(packet);

    } else {
        // No process callback, always free

        arkime_packet_free(packet);
    }
}
/******************************************************************************/
__thread int arkimePacketThread = -1;
#ifndef FUZZLOCH
LOCAL void *arkime_packet_thread(void *threadp)
{
    int thread = (long)threadp;
    arkimePacketThread = thread;
    // Reading files processes commands before every packet, so which sessions time out doesn't depend on the queue
    const uint32_t maxPacketsInQueue75 = config.pcapReadOffline ? UINT32_MAX : config.maxPacketsInQueue * 0.75;
    uint32_t skipCount = 0;

    arkime_call_named_func(arkime_packet_thread_init_func, thread, NULL);

    // Continue while packet_exit hasn't been called and we still have outstanding packets
    while (likely(ARKIME_THREAD_ATOMIC_LOAD_RELAXED(runThreads) || DLL_COUNT(packet_, &packetThreadData[thread].packetQ))) {
        ArkimePacket_t  *packet;

        ARKIME_LOCK(packetThreadData[thread].packetQ.lock);
        ARKIME_THREAD_ATOMIC_STORE_RELAXED(packetThreadData[thread].inProgress, 0);
        // Re-check runThreads under the lock so a wake from arkime_packet_exit can't be lost
        if (DLL_COUNT(packet_, &packetThreadData[thread].packetQ) == 0 && ARKIME_THREAD_ATOMIC_LOAD_RELAXED(runThreads)) {
            struct timespec ts;
            clock_gettime(CLOCK_REALTIME_COARSE, &ts);
            arkimeThreadData[thread].currentTime = ts.tv_sec;
            ts.tv_sec++;
            ARKIME_COND_TIMEDWAIT(packetThreadData[thread].packetQ.lock, ts);

            /* If we are in live capture mode and we haven't received any packets for 10 seconds we set current time to 10
             * seconds in the past so arkime_session_process_commands will clean things up.  10 seconds is arbitrary but
             * we want to make sure we don't set the time ahead of any packets that are currently being read off the wire
             */
            if (!config.pcapReadOffline && DLL_COUNT(packet_, &packetThreadData[thread].packetQ) == 0 && ts.tv_sec - 10 > arkimeThreadData[thread].lastPacketSecs) {
                arkimeThreadData[thread].lastPacketSecs = ts.tv_sec - 10;
            }
        }
        ARKIME_THREAD_ATOMIC_STORE_RELAXED(packetThreadData[thread].inProgress, 1);
        DLL_POP_HEAD(packet_, &packetThreadData[thread].packetQ, packet);
        ARKIME_UNLOCK(packetThreadData[thread].packetQ.lock);

        // Only process commands if the packetQ is less than 75% full or every 8 packets
        if (likely(DLL_COUNT(packet_, &packetThreadData[thread].packetQ) < maxPacketsInQueue75) || (++skipCount & 0x7) == 0) {
            arkime_session_process_commands(thread);
        }

        if (!packet)
            continue;

        if (unlikely(packet->pktlen == ARKIME_PACKET_LEN_FILE_DONE)) {
            // Make sure no best http requests are in the queue, like the file create
            while (arkime_db_queue_length_best() > 0) {
                usleep(5000);
            }

            // Could do a lock per file pos but this shouldn't happen too often
            ARKIME_LOCK(fileInfoLock);
            ArkimeFileInfo_t *oi = &fileInfo[packet->readerPos];
            ARKIME_THREAD_DECR(oi->finishWaiting);
            if (oi->finishWaiting == 0) {
                // Only the inplace writer has a files entry for the file read, --copy
                // writes its own files and their entries
                if (oi->outputId)
                    arkime_db_update_file(oi->outputId, oi->lastBytes, oi->lastBytes, oi->lastPackets, &oi->lastPacketTime, oi->sessionsStarted, oi->sessionsPresent);
                if (oi->notifyClientRef) {
                    arkime_command_notify_file_done(oi->notifyClientRef, oi->notifyFilename, oi->notifyBytes, oi->notifyPackets);
                    arkime_command_client_decref(oi->notifyClientRef);
                    g_free(oi->notifyFilename);
                    oi->notifyClientRef = NULL;
                    oi->notifyFilename = NULL;
                }
            }
            ARKIME_UNLOCK(fileInfoLock);
            arkime_packet_free(packet);
            continue;
        }
        arkime_packet_process(packet, thread);
    }

    arkime_call_named_func(arkime_packet_thread_exit_func, thread, NULL);
    ARKIME_THREAD_ATOMIC_STORE_RELAXED(packetThreadData[thread].inProgress, 0); // Clear after calling exit function delaying can quit
    ARKIME_THREAD_DECR(packetThreadsRunning);

    return NULL;
}
#endif
/******************************************************************************/
LOCAL void arkime_packet_frags_free(ArkimeFrags_t *const frags)
{
    ArkimePacket_t *packet;

    fragsPackets -= frags->held;
    while (DLL_POP_HEAD(packet_, &frags->packets, packet)) {
        arkime_packet_free(packet);
    }
    while ((packet = frags->dups)) {
        frags->dups = packet->packet_next;
        arkime_packet_free(packet);
    }
    HASH_REMOVE(fragh_, fragsHash, frags);
    DLL_REMOVE(fragl_, &fragsList, frags);
    ARKIME_TYPE_FREE(ArkimeFrags_t, frags);
}
/******************************************************************************/
// Move a datagram's packets to giveUp in time order, to be parsed again with the fragment left as it
// is. Inside a tunnel the packet then belongs to the tunnel, otherwise it is an unknown ip packet, so
// a fragment that never completes can't hide what was on the wire.
LOCAL void arkime_packet_frags_give_up_packets(ArkimeFrags_t *const frags, ArkimePacketHead_t *const giveUp)
{
    // The duplicates go in the same list, then it is put in time order after the end of
    // the datagrams given up before this one
    ArkimePacket_t *packet;
    while ((packet = frags->dups)) {
        frags->dups = packet->packet_next;
        DLL_PUSH_TAIL(packet_, &frags->packets, packet);
    }

    ArkimePacket_t *const before = giveUp->packet_prev;
    while (DLL_POP_HEAD(packet_, &frags->packets, packet)) {
        ArkimePacket_t *after = giveUp->packet_prev;
        while (after != before && timercmp(&packet->ts, &after->ts, <))
            after = after->packet_prev;
        DLL_ADD_AFTER(packet_, giveUp, after, packet);
    }

    fragsPackets -= frags->held;
    frags->held = 0;
    frags->dupCount = 0;
}
/******************************************************************************/
// A datagram that will never be put back together
LOCAL void arkime_packet_frags_give_up(ArkimeFrags_t *const frags, ArkimePacketHead_t *const giveUp)
{
    droppedFrags++;
    arkime_packet_frags_give_up_packets(frags, giveUp);
    arkime_packet_frags_free(frags);
}
/******************************************************************************/
// Parse again the packets of datagrams that were given up on, the tunnel the fragment was in
// is then processed as if it couldn't be decapsulated
LOCAL void arkime_packet_frags_give_up_process(ArkimePacketBatch_t *batch, ArkimePacketHead_t *const giveUp)
{
    ArkimePacket_t *packet;
    while (DLL_POP_HEAD(packet_, giveUp, packet)) {
        // Parsing sets these again from the start. A vlan the reader gave is kept, one copied
        // while parsing could be from inside the tunnel left as it is, like the vni.
        packet->fragGiveUp = 1;
        if (packet->vlanCopy) {
            packet->vlan = 0;
            packet->vlanCopy = 0;
        }
        packet->tunnel = 0;
        packet->vni = 0;
        packet->tunnelDepth = 0;
        packet->ipDepth = 0;
        packet->ipOffset = 0;
        packet->outerIpOffset = 0;
        packet->etherOffset = 0;
        packet->outerEtherOffset = 0;
        packet->mProtocol = 0;

        // It was counted as dontProcessOrFree when it was held, now it is counted as what it is.
        // The count can go below 0 in this batch, it nets out once the batches are added up.
        batch->packetStats[ARKIME_PACKET_DONT_PROCESS_OR_FREE]--;
        arkime_packet_batch(batch, packet);
    }
}
/******************************************************************************/
// How many packets from the wire a held packet is. A packet reassembled at an outer layer
// still has all the packets it was made from, so it is that many.
LOCAL uint32_t arkime_packet_frags_held(const ArkimePacket_t *packet)
{
    if (!packet->wasfrag)
        return 1;

    uint32_t held = 0;
    for (const ArkimePacket_t *fpacket = packet->fragPackets; fpacket; fpacket = fpacket->packet_next) {
        held++;
    }
    return held;
}
/******************************************************************************/
// A packet that was kept as the list of packets from the wire it is. A packet reassembled
// at an outer layer is the list it was made from, which is already in order.
LOCAL ArkimePacket_t *arkime_packet_frags_block(ArkimePacket_t *add)
{
    if (add->wasfrag) {
        ArkimePacket_t *list = add->fragPackets;
        add->fragPackets = NULL;
        arkime_packet_free(add);
        return list;
    }

    add->packet_next = NULL;
    add->packet_prev = NULL;
    add->isfrag = 1;
    return add;
}
/******************************************************************************/
// Merge two packet_next lists into time order without changing the order inside either
// list, a goes first when packets have the same time.
LOCAL ArkimePacket_t *arkime_packet_frags_merge(ArkimePacket_t *a, ArkimePacket_t *b)
{
    ArkimePacket_t *head = NULL;
    ArkimePacket_t **tail = &head;
    while (a && b) {
        if (timercmp(&b->ts, &a->ts, <)) {
            *tail = b;
            b = b->packet_next;
        } else {
            *tail = a;
            a = a->packet_next;
        }
        tail = &(*tail)->packet_next;
    }
    *tail = a ? a : b;
    return head;
}
/******************************************************************************/
// Fragment offset in 8 byte units and the more fragments flag, from the ip4 header or
// from the ip6 fragment header, which is the 8 bytes right before the payload
SUPPRESS_ALIGNMENT
LOCAL void arkime_packet_frag_info(const ArkimePacket_t *const packet, int v6, uint16_t *off, int *more)
{
    if (v6) {
        const uint8_t *fh = packet->pkt + packet->payloadOffset - 8;
        const uint16_t offFlags = (fh[2] << 8) | fh[3];
        *off = offFlags >> 3;
        *more = offFlags & 1;
    } else {
        const struct ip *ip4 = (struct ip *)(packet->pkt + packet->ipOffset);
        const uint16_t ipOff = ntohs(ip4->ip_off);
        *off = ipOff & IP_OFFMASK;
        *more = (ipOff & IP_MF) != 0;
    }
}
/******************************************************************************/
// Offset in pkt of the ip6 next header byte that points at the fragment header, from
// walking the extension headers before it, which arkime_packet_ip6 already checked
LOCAL int arkime_packet_frag_ip6_nxtpos(const ArkimePacket_t *const packet)
{
    const int fragPos = packet->payloadOffset - 8;
    int nxtPos = packet->ipOffset + offsetof(struct ip6_hdr, ip6_nxt);
    int pos = packet->ipOffset + sizeof(struct ip6_hdr);
    while (pos < fragPos) {
        // pkt[nxtPos] is what the header at pos is. An atomic fragment header is always
        // 8 bytes, its second byte is reserved and hosts ignore it, it isn't a length.
        const int len = packet->pkt[nxtPos] == IPPROTO_FRAGMENT ? 8 : (packet->pkt[pos + 1] + 1) << 3;
        nxtPos = pos;
        pos += len;
    }
    return nxtPos;
}
/******************************************************************************/
SUPPRESS_ALIGNMENT
LOCAL gboolean arkime_packet_frags_process(ArkimePacket_t *const packet, int v6, ArkimePacketHead_t *const giveUp)
{
    ArkimePacket_t  *fpacket;
    ArkimeFrags_t   *frags;
    uint8_t          key[ARKIME_FRAG_KEY_LEN];

    memset(key, 0, sizeof(key));
    struct ip *const ip4 = (struct ip *)(packet->pkt + packet->ipOffset);
    // Like hosts, which reassemble a tunnel's inner datagrams apart from the outer ones, only
    // fragments at the same ip layer go together, an outer and inner header can have the same id
    if (v6) {
        const struct ip6_hdr *ip6 = (struct ip6_hdr *)(packet->pkt + packet->ipOffset);
        key[0] = 6 | (packet->ipDepth << 4);
        memcpy(key + 1, &ip6->ip6_src, 16);
        memcpy(key + 17, &ip6->ip6_dst, 16);
        memcpy(key + 33, packet->pkt + packet->payloadOffset - 4, 4); // identification
    } else {
        key[0] = 4 | (packet->ipDepth << 4);
        memcpy(key + 1, &ip4->ip_src.s_addr, 4);
        memcpy(key + 5, &ip4->ip_dst.s_addr, 4);
        memcpy(key + 9, &ip4->ip_id, 2);
        key[11] = ip4->ip_p; // RFC 791, the id is per protocol
    }
    // Networks behind different vlans or vxlan/geneve ids can use the same addresses
    key[37] = packet->vlan >> 8;
    key[38] = packet->vlan & 0xff;
    key[39] = packet->vni >> 16;
    key[40] = (packet->vni >> 8) & 0xff;
    key[41] = packet->vni & 0xff;

    uint16_t ip_off;
    int      more;
    arkime_packet_frag_info(packet, v6, &ip_off, &more);
    const uint32_t held = arkime_packet_frags_held(packet);

    HASH_FIND(fragh_, fragsHash, key, frags);

    if (!frags) {
        frags = ARKIME_TYPE_ALLOC0_ALIGNED(ArkimeFrags_t);
        memcpy(frags->key, key, ARKIME_FRAG_KEY_LEN);
        frags->secs = packet->ts.tv_sec;
        // The last fragment (MF clear) may be the first one seen
        if (!more) {
            frags->haveNoFlags = 1;
            frags->dataEnd = ip_off * 8 + packet->payloadLen;
        }
        HASH_ADD(fragh_, fragsHash, key, frags);
        DLL_PUSH_TAIL(fragl_, &fragsList, frags);
        DLL_INIT(packet_, &frags->packets);
        DLL_PUSH_TAIL(packet_, &frags->packets, packet);
        frags->held = held;
        fragsPackets += held;

        if (DLL_COUNT(fragl_, &fragsList) > config.maxFrags) {
            arkime_packet_frags_give_up(DLL_PEEK_HEAD(fragl_, &fragsList), giveUp);
        }
        return FALSE;
    } else {
        DLL_MOVE_TAIL(fragl_, &fragsList, frags);
    }

    if (frags->tooMany && ip_off != 0) {
        DLL_PUSH_TAIL(packet_, giveUp, packet);
        return FALSE;
    }

    uint16_t fip_off;
    int      fmore;

    const int start = ip_off * 8;
    const int end = start + packet->payloadLen;
    DLL_FOREACH(packet_, &frags->packets, fpacket) {
        arkime_packet_frag_info(fpacket, v6, &fip_off, &fmore);
        const int fstart = fip_off * 8;
        if (start >= fstart + fpacket->payloadLen || fstart >= end)
            continue;

        // An exact duplicate, more fragments flag too, is a retransmit, don't let it count against the datagram.
        // It isn't used for reassembly but was on the wire, so unless duplicate packets
        // are being dropped hold on to it to be saved.
        if (start == fstart && packet->payloadLen == fpacket->payloadLen && more == fmore &&
            memcmp(packet->pkt + packet->payloadOffset, fpacket->pkt + fpacket->payloadOffset, packet->payloadLen) == 0) {
            if (!config.enablePacketDedup && frags->dupCount < ARKIME_FRAG_MAX_PER_DATAGRAM) {
                packet->packet_next = frags->dups;
                frags->dups = packet;
                frags->dupCount++;
                frags->held += held;
                fragsPackets += held;
            } else {
                arkime_packet_free(packet);
            }
            return FALSE;
        }

        // Any other overlap is kept. Hosts differ on overlaps, most now drop the datagram,
        // we are permissive and still put it together, see the copy below for which bytes.
    }

    // Last fragment = MF clear; ignore DF/reserved bits. The first last fragment seen says
    // where the datagram ends, another one that disagrees or data past the end is ignored.
    if (!more && !frags->haveNoFlags) {
        frags->haveNoFlags = 1;
        frags->dataEnd = end;
    }

    // Insert this packet in correct location sorted by offset
    DLL_FOREACH_REVERSE(packet_, &frags->packets, fpacket) {
        arkime_packet_frag_info(fpacket, v6, &fip_off, &fmore);
        if (ip_off >= fip_off) {
            DLL_ADD_AFTER(packet_, &frags->packets, fpacket, packet);
            break;
        }
    }
    if ((void *)fpacket == (void *)&frags->packets) {
        DLL_PUSH_HEAD(packet_, &frags->packets, packet);
    }
    frags->held += held;
    fragsPackets += held;

    // Once there are too many fragments stop waiting. Something is around an inner datagram, so
    // give up on it and keep that, for an outermost one process what there is from the start.
    const gboolean outermost = (frags->key[0] >> 4) <= 1;
    const gboolean tooMany = frags->tooMany || DLL_COUNT(packet_, &frags->packets) > ARKIME_FRAG_MAX_PER_DATAGRAM;
    if (tooMany && !outermost) {
        arkime_packet_frags_give_up(frags, giveUp);
        return FALSE;
    }

    // Don't bother checking until we get a packet with no flags
    if (!frags->haveNoFlags && !tooMany) {
        return FALSE;
    }

    // The list is in offset order, look for a hole before where the datagram ends
    int payloadLen = frags->haveNoFlags ? (int)frags->dataEnd : INT_MAX;
    int covered = 0;
    DLL_FOREACH(packet_, &frags->packets, fpacket) {
        arkime_packet_frag_info(fpacket, v6, &fip_off, &fmore);
        if (fip_off * 8 > covered)
            break;
        covered = MAX(covered, fip_off * 8 + fpacket->payloadLen);
        if (covered >= payloadLen)
            break;
    }
    // We have a hole
    gboolean partial = FALSE;
    if (covered < payloadLen) {
        if (!tooMany) {
            return FALSE;
        }

        // Don't have the start of the datagram yet, keep waiting for it but not holding the rest
        if (covered == 0) {
            arkime_packet_frags_give_up_packets(frags, giveUp);
            frags->tooMany = 1;
            return FALSE;
        }

        droppedFrags++;
        payloadLen = covered;
        partial = TRUE;
    }

    // Like hosts the ip header, for ip6 everything before the fragment header, comes from the
    // first fragment (RFC 791, RFC 8200). The link layer is packet's, the viewer does the same
    // when it puts the saved fragments back together.
    const ArkimePacket_t *first = DLL_PEEK_HEAD(packet_, &frags->packets);
    const int ipHdrLen = (v6 ? first->payloadOffset - 8 : first->payloadOffset) - first->ipOffset;
    const int hdrLen = packet->ipOffset + ipHdrLen;

    if (payloadLen + hdrLen > ARKIME_PACKET_MAX_LEN) {
        // The ip datagram itself is too large, hacker. The ip6 length doesn't include the ip6 header.
        if (payloadLen + ipHdrLen - (v6 ? (int)sizeof(struct ip6_hdr) : 0) > IP_MAXPACKET) {
            arkime_packet_frags_give_up(frags, giveUp);
            return FALSE;
        }

        // A valid ip datagram can be too large once the headers before it are included, leave off the end
        payloadLen = ARKIME_PACKET_MAX_LEN - hdrLen;
        partial = TRUE;
    }

    // Now alloc the full packet. packet->pktlen is left alone until packet is copied below,
    // that copy is what was on the wire and must be saved with the length it was read with
    const int pktlen = hdrLen + payloadLen;
    uint8_t *pkt = malloc(pktlen);

    // Copy the link layer and ip header
    memcpy(pkt, packet->pkt, packet->ipOffset);
    memcpy(pkt + packet->ipOffset, first->pkt + first->ipOffset, ipHdrLen);

    // Fix header of new packet
    if (v6) {
        struct ip6_hdr *fip6 = (struct ip6_hdr *)(pkt + packet->ipOffset);
        fip6->ip6_plen = htons(ipHdrLen - sizeof(struct ip6_hdr) + payloadLen);
        // The upper layer protocol comes from the first fragment's fragment header
        pkt[packet->ipOffset + arkime_packet_frag_ip6_nxtpos(first) - first->ipOffset] = first->pkt[first->payloadOffset - 8];
    } else {
        struct ip *fip4 = (struct ip *)(pkt + packet->ipOffset);
        fip4->ip_len = htons(ipHdrLen + payloadLen);
        fip4->ip_off = 0;
    }

    // Copy payload. Where fragments overlap the one with the lowest offset wins, the first
    // seen when they start at the same place, which is what wireshark does. The viewer
    // (Pcap.defrag) has to make the same choice.
    covered = 0;
    DLL_FOREACH(packet_, &frags->packets, fpacket) {
        arkime_packet_frag_info(fpacket, v6, &fip_off, &fmore);

        const int fstart = fip_off * 8;
        const int fend = MIN(fstart + fpacket->payloadLen, payloadLen);
        if (fend <= covered)
            continue;
        const int from = MAX(fstart, covered);
        memcpy(pkt + hdrLen + from, fpacket->pkt + fpacket->payloadOffset + (from - fstart), fend - from);
        covered = fend;
    }

    // The udp length has to match what we have or it will be treated as corrupt
    const uint8_t upper = v6 ? first->pkt[first->payloadOffset - 8] : ((struct ip *)(first->pkt + first->ipOffset))->ip_p;
    if (partial && upper == IPPROTO_UDP && payloadLen >= (int)sizeof(struct udphdr)) {
        struct udphdr *const udphdr = (struct udphdr *)(pkt + hdrLen);
        if (ntohs(udphdr->uh_ulen) > payloadLen)
            udphdr->uh_ulen = htons(payloadLen);
    }

    // The reassembled packet is what gets parsed, the packets it was made from are what
    // was on the wire and what gets saved, so move them all from frags to fragPackets.
    // They go in time order, except a list reassembled at an outer layer keeps its order and
    // the packet that completed the datagram goes last. The viewer puts the fragments back
    // together where the last one is, so a duplicate with a later time, from time going
    // backwards, can't end up after it. Both are at most ARKIME_FRAG_MAX_PER_DATAGRAM.
    ArkimePacket_t *blocks[2 * ARKIME_FRAG_MAX_PER_DATAGRAM];
    int             nblocks = 0;
    fragsPackets -= frags->held;
    frags->held = 0;
    DLL_REMOVE(packet_, &frags->packets, packet); // packet is reused for the reassembled packet
    while (DLL_POP_HEAD(packet_, &frags->packets, fpacket)) {
        blocks[nblocks++] = arkime_packet_frags_block(fpacket);
    }

    // dups has the newest first, turn it around so they are in the order they were seen
    ArkimePacket_t *dups = NULL;
    while ((fpacket = frags->dups)) {
        frags->dups = fpacket->packet_next;
        fpacket->packet_next = dups;
        dups = fpacket;
    }
    while ((fpacket = dups)) {
        dups = fpacket->packet_next;
        blocks[nblocks++] = arkime_packet_frags_block(fpacket);
    }
    frags->dupCount = 0;

    // Merge neighbors until there is one list
    while (nblocks > 1) {
        int n = 0;
        for (int i = 0; i < nblocks; i += 2) {
            blocks[n++] = (i + 1 < nblocks) ? arkime_packet_frags_merge(blocks[i], blocks[i + 1]) : blocks[i];
        }
        nblocks = n;
    }
    ArkimePacket_t *origs = nblocks ? blocks[0] : NULL;
    ArkimePacket_t **otail = &origs;
    while (*otail) {
        otail = &(*otail)->packet_next;
    }

    if (packet->wasfrag) {
        // Was already reassembled at an outer layer, that list is what was on the wire
        *otail = packet->fragPackets;
        packet->fragPackets = NULL;
        free(packet->pkt);
    } else {
        // Takes over the pkt that packet had
        fpacket = arkime_packet_alloc();
        *fpacket = *packet;
        *otail = arkime_packet_frags_block(fpacket);
    }

    // Set all the vars in the current packet to new defragged packet
    packet->pkt = pkt;
    packet->pktlen = pktlen;
    packet->copied = 1;
    packet->fragDepth = packet->wasfrag ? MAX(packet->fragDepth, packet->ipDepth) : packet->ipDepth;
    packet->wasfrag = 1;
    packet->fragCount++;
    packet->tunnelDepth = 0; // it is parsed again from the start
    packet->ipDepth = 0;
    packet->payloadOffset = hdrLen;
    packet->payloadLen = payloadLen;
    packet->fragPackets = origs;
    arkime_packet_frags_free(frags);
    return TRUE;
}
/******************************************************************************/
LOCAL void arkime_packet_frags(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, int v6)
{
    ArkimeFrags_t *frags;

    // ALW - Should change frags_process to make the copy when needed
    if (!packet->copied) {
        uint8_t *pkt = malloc(packet->pktlen);
        memcpy(pkt, packet->pkt, packet->pktlen);
        packet->pkt = pkt;
        packet->copied = 1;
    }

    ArkimePacketHead_t giveUp;
    DLL_INIT(packet_, &giveUp);

    ARKIME_LOCK(frags);
    // Remove expired entries
    while ((frags = DLL_PEEK_HEAD(fragl_, &fragsList)) && (frags->secs + config.fragsTimeout < packet->ts.tv_sec)) {
        arkime_packet_frags_give_up(frags, &giveUp);
    }

    // Bound the memory many tiny fragments can hold, oldest datagrams go first
    while (fragsPackets >= config.maxFrags * 5 && (frags = DLL_PEEK_HEAD(fragl_, &fragsList))) {
        arkime_packet_frags_give_up(frags, &giveUp);
    }

    gboolean process = arkime_packet_frags_process(packet, v6, &giveUp);
    ARKIME_UNLOCK(frags);

    // Not while holding the lock, parsing them again can come back here
    arkime_packet_frags_give_up_process(batch, &giveUp);

    if (process)
        arkime_packet_batch(batch, packet);
}
/******************************************************************************/
// At the end of an offline file, or when capture stops, nothing more comes for the datagrams
// still waiting inside tunnels, so their packets go to the tunnel's own session now, while the
// file's reader slot is still theirs. The outermost ones keep waiting, the next file can complete
// them, until all is set when capture stops. Returns how many packets were queued.
int arkime_packet_frags_flush(gboolean all)
{
    ArkimePacketHead_t giveUp;
    DLL_INIT(packet_, &giveUp);

    ArkimeFrags_t *frags, *next;
    ARKIME_LOCK(frags);
    DLL_FOREACH_REMOVABLE(fragl_, &fragsList, frags, next) {
        if (all || (frags->key[0] >> 4) > 1)
            arkime_packet_frags_give_up(frags, &giveUp);
    }
    ARKIME_UNLOCK(frags);

    const int count = DLL_COUNT(packet_, &giveUp);
    if (count == 0)
        return 0;

    ArkimePacketBatch_t batch;
    arkime_packet_batch_init(&batch);
    arkime_packet_frags_give_up_process(&batch, &giveUp);
    arkime_packet_batch_flush(&batch);
    return count;
}
/******************************************************************************/
int arkime_packet_frags_size()
{
    return DLL_COUNT(fragl_, &fragsList);
}
/******************************************************************************/
int arkime_packet_frags_outstanding()
{
    return 0;
}
/******************************************************************************/
LOCAL void arkime_packet_log(int mProtocol)
{
    ArkimeReaderStats_t stats;
    if (arkime_reader_stats(&stats)) {
        stats.dropped = 0;
        stats.total = arkimeCounters.totalPackets;
    }

    uint32_t wql = arkime_writer_queue_length();

    float memPercent;
    arkime_db_memory_info(FALSE, NULL, &memPercent);

    LOG("packets: %" PRIu64 " current sessions: %u/%u oldest: %d - recv: %" PRIu64 " drop: %" PRIu64 " (%0.2f) queue: %d disk: %d packet: %d close: %d ns: %d frags: %d/%d pstats: %" PRIu64 "/%" PRIu64 "/%" PRIu64 "/%" PRIu64 "/%" PRIu64 "/%" PRIu64 "/%" PRIu64 " ver: %s mem: %.2f%%",
        arkimeCounters.totalPackets,
        arkime_session_watch_count(mProtocol),
        arkime_session_monitoring(),
        arkime_session_idle_seconds(mProtocol),
        stats.total,
        stats.dropped - initialDropped,
        (stats.total ? (stats.dropped - initialDropped) * (double)100.0 / stats.total : 0),
        arkime_db_queue_length(),
        wql,
        arkime_packet_outstanding(),
        arkime_session_close_outstanding(),
        arkime_session_need_save_outstanding(),
        arkime_packet_frags_outstanding(),
        arkime_packet_frags_size(),
        arkimeCounters.packetStats[ARKIME_PACKET_DO_PROCESS],
        arkimeCounters.packetStats[ARKIME_PACKET_IP_DROPPED],
        arkimeCounters.packetStats[ARKIME_PACKET_OVERLOAD_DROPPED],
        arkimeCounters.packetStats[ARKIME_PACKET_CORRUPT],
        arkimeCounters.packetStats[ARKIME_PACKET_UNKNOWN_ETHER] + arkimeCounters.packetStats[ARKIME_PACKET_UNKNOWN_IP],
        arkimeCounters.packetStats[ARKIME_PACKET_IPPORT_DROPPED],
        arkimeCounters.packetStats[ARKIME_PACKET_DUPLICATE_DROPPED],
        PACKAGE_VERSION,
        memPercent
       );

    if (config.debug > 0) {
        arkime_rules_stats();
    }
}
/******************************************************************************/
LOCAL void arkime_packet_cmd_stats(int UNUSED(argc), char **UNUSED(argv), gpointer cc)
{
    char output[20000];
    BSB bsb;
    BSB_INIT(bsb, output, sizeof(output));

    ArkimeReaderStats_t stats;
    if (arkime_reader_stats(&stats)) {
        stats.dropped = 0;
        stats.total = arkimeCounters.totalPackets;
    }

    uint32_t wql = arkime_writer_queue_length();


    BSB_EXPORT_sprintf(bsb,
                       "Arkime Version: %s\n"
                       "Packets Processed: %" PRIu64 "\n"
                       "Packets Received: %" PRIu64 "\n"
                       "Packets Dropped: %" PRIu64 " (%0.2f)\n"
                       "\n"
                       "Current Sessions: %u\n"
                       "Current TCP Sessions: %u\n"
                       "Current UDP Sessions: %u\n"
                       "Current ICMP Sessions: %u\n"
                       "Oldest TCP Session: %d\n"
                       "Oldest UDP Session: %d\n"
                       "Oldest ICMP Session: %d\n"
                       "\n"
                       "ES Queue: %d\n"
                       "Disk Queue: %d\n"
                       "Packet Queue: %d\n"
                       "Close Queue: %d\n"
                       "Need Saving Queue: %d\n"
                       "Frags: %d/%d\n"
                       "\n"
                       "Packets Processed: %" PRIu64 "\n"
                       "Packets IP Dropped: %" PRIu64 "\n"
                       "Packets Overload Dropped: %" PRIu64 "\n"
                       "Packets Corrupt: %" PRIu64 "\n"
                       "Packets Unknown Ether: %" PRIu64 "\n"
                       "Packets Unknown IP: %" PRIu64 "\n"
                       "Packets IPPort Dropped: %" PRIu64 "\n"
                       "Packets Duplicate Dropped: %" PRIu64 "\n",

                       PACKAGE_VERSION,
                       arkimeCounters.totalPackets,
                       stats.total,
                       stats.dropped - initialDropped,
                       (stats.total ? (stats.dropped - initialDropped) * (double)100.0 / stats.total : 0),

                       arkime_session_monitoring(),
                       arkime_session_watch_count(mProtocolTcp),
                       arkime_session_watch_count(mProtocolUdp),
                       arkime_session_watch_count(mProtocolIcmp) +
                       arkime_session_watch_count(mProtocolIcmpv6),

                       arkime_session_idle_seconds(mProtocolTcp),
                       arkime_session_idle_seconds(mProtocolUdp),
                       MAX(arkime_session_idle_seconds(mProtocolIcmp),
                           arkime_session_idle_seconds(mProtocolIcmpv6)),

                       arkime_db_queue_length(),
                       wql,
                       arkime_packet_outstanding(),
                       arkime_session_close_outstanding(),
                       arkime_session_need_save_outstanding(),
                       arkime_packet_frags_outstanding(),
                       arkime_packet_frags_size(),

                       arkimeCounters.packetStats[ARKIME_PACKET_DO_PROCESS],
                       arkimeCounters.packetStats[ARKIME_PACKET_IP_DROPPED],
                       arkimeCounters.packetStats[ARKIME_PACKET_OVERLOAD_DROPPED],
                       arkimeCounters.packetStats[ARKIME_PACKET_CORRUPT],
                       arkimeCounters.packetStats[ARKIME_PACKET_UNKNOWN_ETHER],
                       arkimeCounters.packetStats[ARKIME_PACKET_UNKNOWN_IP],
                       arkimeCounters.packetStats[ARKIME_PACKET_IPPORT_DROPPED],
                       arkimeCounters.packetStats[ARKIME_PACKET_DUPLICATE_DROPPED]
                      );

    arkime_command_respond(cc, output, BSB_LENGTH(bsb));
}
#define ARKIME_PACKET_DECAP_FAILED(rc) ((rc) == ARKIME_PACKET_UNKNOWN_IP || (rc) == ARKIME_PACKET_UNKNOWN_ETHER || (rc) == ARKIME_PACKET_CORRUPT)
/******************************************************************************/
LOCAL ArkimePacketRC arkime_packet_call_enqueue(const ArkimePacketEnqueue_t *cb, ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len)
{
    if (cb->isCb2)
        return cb->cb2(batch, packet, data, len, cb->cbuw);
    else
        return cb->cb(batch, packet, data, len);
}
/******************************************************************************/
// Decapsulate a tunnel found by its UDP destination port, or source port for the tunnels that
// asked for it. If neither decapsulates the packet is left as it was, a plain UDP packet.
SUPPRESS_ALIGNMENT
LOCAL ArkimePacketRC arkime_packet_udp_tunnel(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const struct udphdr *udphdr, const uint8_t *data, int len)
{
    const ArkimePacketEnqueue_t *dst = udpPortCbs[udphdr->uh_dport];
    const ArkimePacketEnqueue_t *src = udpPortCbs[udphdr->uh_sport];
    const ArkimePacketEnqueue_t *cbs[2] = {
        dst && (dst->udpType & ARKIME_PARSERS_PORT_UDP_DST) ? dst : NULL,
        // When both ports are the tunnel's it was already tried
        src && src != dst && (src->udpType & ARKIME_PARSERS_PORT_UDP_SRC) ? src : NULL
    };

    for (int i = 0; i < 2; i++) {
        if (!cbs[i])
            continue;

        const ArkimePacket_t saved = *packet;
        ArkimePacketRC rc = arkime_packet_call_enqueue(cbs[i], batch, packet, data, len);
        if (!ARKIME_PACKET_DECAP_FAILED(rc))
            return rc;
        *packet = saved;
    }
    return ARKIME_PACKET_UNKNOWN_IP;
}
/******************************************************************************/
// When sessions are told apart by vlan or vni so are the drops, the key is the address followed
// by a 0 and the same 3 bytes the session id has, so it stays a multiple of 4 bytes
LOCAL const void *arkime_packet_drop_key(uint8_t *key, const void *addr, int addrLen, const ArkimePacket_t *packet)
{
    if (sessionIdTracking == ARKIME_TRACKING_NONE)
        return addr;

    memcpy(key, addr, addrLen);
    key[addrLen] = 0;
    arkime_session_id_tracking(key + addrLen + 1, packet->vlan, packet->vni);
    return key;
}
/******************************************************************************/
// A fragment whose datagram was given up on. Inside a tunnel the tunnel is left as it is, an
// outermost one is saved like a packet of an unknown ip protocol, it can't be parsed on its own.
LOCAL ArkimePacketRC arkime_packet_ip_frag_given_up(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len, uint8_t ipProtocol)
{
    if (packet->ipDepth != 1 || !BIT_ISSET(ipProtocol, config.ipSavePcap) || !ipCbs[ARKIME_IPPROTO_UNKNOWN])
        return ARKIME_PACKET_UNKNOWN_IP;

    packet->ipProtocol = ipProtocol;
    return arkime_packet_call_enqueue(ipCbs[ARKIME_IPPROTO_UNKNOWN], batch, packet, data, len);
}
/******************************************************************************/
SUPPRESS_ALIGNMENT
LOCAL ArkimePacketRC arkime_packet_ip4(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len)
{
    struct ip           *ip4 = (struct ip *)data;
    const struct tcphdr *tcphdr = 0;
    const struct udphdr *udphdr = 0;
    uint8_t              sessionId[ARKIME_SESSIONID_LEN];

#ifdef DEBUG_PACKET
    LOG("enter %p %p %d", packet, data, len);
#endif

    if (++packet->tunnelDepth > ARKIME_PACKET_MAX_TUNNEL_DEPTH)
        return ARKIME_PACKET_CORRUPT;
    packet->ipDepth++; // can't wrap, tunnelDepth stops it first

    if (len < (int)sizeof(struct ip)) {
#ifdef DEBUG_PACKET
        LOG("BAD PACKET: too small for header %p %d", packet, len);
#endif
        return ARKIME_PACKET_CORRUPT;
    }

    if (ip4->ip_v != 4) {
#ifdef DEBUG_PACKET
        LOG("BAD PACKET: ip4->ip_v %d != 4", ip4->ip_v);
#endif
        return ARKIME_PACKET_CORRUPT;
    }

    int ip_len = ntohs(ip4->ip_len);
    // Segmentation offload on the capturing host leaves the length 0 for the card to fill in,
    // what was captured is all of it
    if (ip_len == 0)
        ip_len = len;
    // Around a reassembled datagram the length is the one of the fragment that finished it,
    // which with padding can even be more than the datagram, what is left is all of it
    if (ARKIME_PACKET_OUTER_LEN_STALE(packet))
        ip_len = len;
    if (len < ip_len) {
#ifdef DEBUG_PACKET
        LOG("BAD PACKET: incomplete %p %d %d", packet, len, ip_len);
#endif
        return ARKIME_PACKET_CORRUPT;
    }

    int ip_hdr_len = 4 * ip4->ip_hl;
    if (ip_hdr_len < 4 * 5 || len < ip_hdr_len || ip_len < ip_hdr_len) {
#ifdef DEBUG_PACKET
        LOG("BAD PACKET: too small for header and options %p %d %d", packet, len, ip_hdr_len);
#endif
        return ARKIME_PACKET_CORRUPT;
    }

    // Optionally strip Ethernet padding/FCS at the outermost IP layer so
    // saved pcap and byte counts match the on-wire IP datagram length.
    // ipOffset is still 0 here on the first IP layer; tunneled inner IPs
    // already have it set by the enclosing call. Done after structural
    // validation so we don't mutate pktlen for packets we'd reject.
    if (trimEthernetPadding && packet->ipOffset == 0 && len > ip_len) {
        int trim = len - ip_len;
        if (packet->pktlen > trim) {
            packet->pktlen -= trim;
            len = ip_len;
        }
    }

    if (ipTree4) {
        const patricia_node_t *node;

        if ((node = patricia_search_best3(ipTree4, (u_char *)&ip4->ip_src, 32)) && node->data == NULL)
            return ARKIME_PACKET_IP_DROPPED;

        if ((node = patricia_search_best3(ipTree4, (u_char *)&ip4->ip_dst, 32)) && node->data == NULL)
            return ARKIME_PACKET_IP_DROPPED;
    }

    if ((uint8_t *)data - packet->pkt >= 2048)
        return ARKIME_PACKET_CORRUPT;

    packet->outerv6 = packet->v6; // v6 will get reset
    packet->v6 = 0;
    packet->outerIpOffset = packet->ipOffset; // ipOffset will get reset
    packet->ipOffset = (uint8_t *)data - packet->pkt;
    packet->payloadOffset = packet->ipOffset + ip_hdr_len;
    packet->payloadLen = ip_len - ip_hdr_len;

    uint16_t ip_off = ntohs(ip4->ip_off);
    uint16_t ip_flags = ip_off & ~IP_OFFMASK;
    ip_off &= IP_OFFMASK;


    if ((ip_flags & IP_MF) || ip_off > 0) {
        // Its datagram was given up on, whatever it is inside is left as it is
        if (packet->fragGiveUp)
            return arkime_packet_ip_frag_given_up(batch, packet, data + ip_hdr_len, len - ip_hdr_len, ip4->ip_p);

        // Each time it is reassembled it is parsed again from inside the last time
        if (packet->fragCount >= ARKIME_PACKET_MAX_TUNNEL_DEPTH)
            return ARKIME_PACKET_CORRUPT;

        arkime_packet_frags(batch, packet, 0);
        return ARKIME_PACKET_DONT_PROCESS_OR_FREE;
    }

    packet->mProtocol = 0;
    packet->ipProtocol = ip4->ip_p;
    switch (ip4->ip_p) {
    case IPPROTO_IPV4:
        return arkime_packet_ip4(batch, packet, data + ip_hdr_len, len - ip_hdr_len);
        break;
    case IPPROTO_TCP:
        if (len < ip_hdr_len + (int)sizeof(struct tcphdr)) {
#ifdef DEBUG_PACKET
            LOG("BAD PACKET: too small for tcp hdr %p %d", packet, len);
#endif
            return ARKIME_PACKET_CORRUPT;
        }

        tcphdr = (struct tcphdr *)((char *)ip4 + ip_hdr_len);

        // th_off is the TCP header length in 32-bit words. Must be >= 5 (20 bytes)
        // and the full TCP header must fit within the IP payload.
        if (tcphdr->th_off < 5 || ip_hdr_len + 4 * tcphdr->th_off > len) {
#ifdef DEBUG_PACKET
            LOG("BAD PACKET: invalid TCP th_off %u (len=%d ip_hdr_len=%d)", tcphdr->th_off, len, ip_hdr_len);
#endif
            return ARKIME_PACKET_CORRUPT;
        }

        uint32_t dropKey[(16 + ARKIME_PACKET_DROP_TRACK_LEN) / 4]; // aligned for the hash
        if (packetDrop4.drops[tcphdr->th_sport] &&
            arkime_drophash_should_drop(&packetDrop4, tcphdr->th_sport, arkime_packet_drop_key((uint8_t *)dropKey, &ip4->ip_src.s_addr, 4, packet), packet->ts.tv_sec)) {

            return ARKIME_PACKET_IPPORT_DROPPED;
        }

        if (packetDrop4.drops[tcphdr->th_dport] &&
            arkime_drophash_should_drop(&packetDrop4, tcphdr->th_dport, arkime_packet_drop_key((uint8_t *)dropKey, &ip4->ip_dst.s_addr, 4, packet), packet->ts.tv_sec)) {

            return ARKIME_PACKET_IPPORT_DROPPED;
        }

        if (config.enablePacketDedup) {
            // By the ip length, only one of the copies might have padding
            const int hashLen = MIN(ip_hdr_len + 4 * tcphdr->th_off + ARKIME_DEDUP_PAYLOAD_LEN, MIN(len, ip_len));
            if (arkime_dedup_should_drop(packet, MAX(hashLen, ip_hdr_len + (int)sizeof(struct tcphdr))))
                return ARKIME_PACKET_DUPLICATE_DROPPED;
        }

        arkime_session_id(sessionId, ip4->ip_src.s_addr, tcphdr->th_sport,
                          ip4->ip_dst.s_addr, tcphdr->th_dport, packet->vlan, packet->vni);
        packet->mProtocol = mProtocolTcp;

        const int dropPort = ((uint32_t)tcphdr->th_dport * (uint32_t)tcphdr->th_sport) & 0xffff;
        if (packetDrop4S.drops[dropPort] &&
            arkime_drophash_should_drop(&packetDrop4S, dropPort, ARKIME_PACKET_DROP_SESSION_KEY(sessionId), packet->ts.tv_sec)) {

            return ARKIME_PACKET_IPPORT_DROPPED;
        }

        break;
    case IPPROTO_UDP:
        if (len < ip_hdr_len + (int)sizeof(struct udphdr)) {
#ifdef DEBUG_PACKET
            LOG("BAD PACKET: too small for udp header %p %d", packet, len);
#endif
            return ARKIME_PACKET_CORRUPT;
        }

        udphdr = (struct udphdr *)((char *)ip4 + ip_hdr_len);

        const int udpUlen = ntohs(udphdr->uh_ulen);
        if (udpUlen < (int)sizeof(struct udphdr) || (udpUlen > ip_len - ip_hdr_len && !ARKIME_PACKET_OUTER_LEN_STALE(packet)))
            return ARKIME_PACKET_CORRUPT;

        if (len > ip_hdr_len + (int)sizeof(struct udphdr) + 8) {
            // Use the UDP datagram length, not the IP remainder, so trailing
            // padding is not fed to tunnel decapsulators as smuggled payload.
            int cbLen = (ARKIME_PACKET_OUTER_LEN_STALE(packet) ? len - ip_hdr_len : MIN(udpUlen, len - ip_hdr_len)) - (int)sizeof(struct udphdr);
            ArkimePacketRC rc = arkime_packet_udp_tunnel(batch, packet, udphdr, (uint8_t *)udphdr + sizeof(struct udphdr), cbLen);
            if (!ARKIME_PACKET_DECAP_FAILED(rc))
                return rc;
        }

        if (config.enablePacketDedup) {
            const int extra = MIN(ARKIME_DEDUP_PAYLOAD_LEN, MIN(udpUlen, len - ip_hdr_len) - (int)sizeof(struct udphdr));
            if (arkime_dedup_should_drop(packet, ip_hdr_len + sizeof(struct udphdr) + extra))
                return ARKIME_PACKET_DUPLICATE_DROPPED;
        }

        arkime_session_id(sessionId, ip4->ip_src.s_addr, udphdr->uh_sport,
                          ip4->ip_dst.s_addr, udphdr->uh_dport, packet->vlan, packet->vni);
        packet->mProtocol = mProtocolUdp;
        break;
    case IPPROTO_IPV6:
        return arkime_packet_ip6(batch, packet, data + ip_hdr_len, len - ip_hdr_len);
    default:
        return arkime_packet_run_ip_cb(batch, packet, data + ip_hdr_len, len - ip_hdr_len, ip4->ip_p, "IP4");
    }
    packet->hash = arkime_session_hash(sessionId);
    return ARKIME_PACKET_DO_PROCESS;
}
/******************************************************************************/
SUPPRESS_ALIGNMENT
LOCAL ArkimePacketRC arkime_packet_ip6(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len)
{
    const struct ip6_hdr *ip6 = (struct ip6_hdr *)data;
    const struct tcphdr  *tcphdr = 0;
    const struct udphdr  *udphdr = 0;
    uint8_t               sessionId[ARKIME_SESSIONID_LEN];

#ifdef DEBUG_PACKET
    LOG("enter %p %p %d", packet, data, len);
#endif

    if (++packet->tunnelDepth > ARKIME_PACKET_MAX_TUNNEL_DEPTH)
        return ARKIME_PACKET_CORRUPT;
    packet->ipDepth++; // can't wrap, tunnelDepth stops it first

    if (len < (int)sizeof(struct ip6_hdr)) {
        return ARKIME_PACKET_CORRUPT;
    }

    // Make sure the offset of the ip header fits in the 11 bit ipOffset field
    if ((uint8_t *)data - packet->pkt >= 2048)
        return ARKIME_PACKET_CORRUPT;

    int ip_len = ntohs(ip6->ip6_plen);
    // 0 is a jumbogram or, as in arkime_packet_ip4, segmentation offload
    if (ip_len == 0 && ip6->ip6_nxt != IPPROTO_NONE)
        ip_len = len - (int)sizeof(struct ip6_hdr);
    // See arkime_packet_ip4, what is left is all of it
    if (ARKIME_PACKET_OUTER_LEN_STALE(packet))
        ip_len = len - (int)sizeof(struct ip6_hdr);
    if (len < ip_len + (int)sizeof(struct ip6_hdr)) {
        return ARKIME_PACKET_CORRUPT;
    }

    // Corrupt ip6 header
    if ((ip6->ip6_vfc & 0xf0) != 0x60) {
        return ARKIME_PACKET_CORRUPT;
    }

    // Optionally strip Ethernet padding/FCS at the outermost IP layer so
    // saved pcap and byte counts match the on-wire IP datagram length.
    // Done after structural validation so we don't mutate pktlen for
    // packets we'd reject. ip_len > 0 skips RFC 2675 jumbograms.
    if (trimEthernetPadding && packet->ipOffset == 0 && ip_len > 0 &&
        len > ip_len + (int)sizeof(struct ip6_hdr)) {
        int trim = len - (ip_len + (int)sizeof(struct ip6_hdr));
        if (packet->pktlen > trim) {
            packet->pktlen -= trim;
            len = ip_len + (int)sizeof(struct ip6_hdr);
        }
    }

    if (ipTree6) {
        const patricia_node_t *node;

        if ((node = patricia_search_best3(ipTree6, (u_char *)&ip6->ip6_src, 128)) && node->data == NULL)
            return ARKIME_PACKET_IP_DROPPED;

        if ((node = patricia_search_best3(ipTree6, (u_char *)&ip6->ip6_dst, 128)) && node->data == NULL)
            return ARKIME_PACKET_IP_DROPPED;
    }

    int ip_hdr_len = sizeof(struct ip6_hdr);

    packet->outerv6 = packet->v6; // v6 will get reset
    packet->v6 = 1;
    packet->outerIpOffset = packet->ipOffset; // ipOffset will get reset
    packet->ipOffset = (uint8_t *)data - packet->pkt;
    packet->payloadOffset = packet->ipOffset + ip_hdr_len;

    if (ip_len + (int)sizeof(struct ip6_hdr) < ip_hdr_len) {
#ifdef DEBUG_PACKET
        LOG("ERROR - %d + %ld < %d", ip_len, (long)sizeof(struct ip6_hdr), ip_hdr_len);
#endif
        return ARKIME_PACKET_CORRUPT;
    }
    packet->payloadLen = ip_len + sizeof(struct ip6_hdr) - ip_hdr_len;

    if (packet->pktlen < packet->payloadOffset + packet->payloadLen) {
#ifdef DEBUG_PACKET
        LOG("ERROR - %d < %d + %d", packet->pktlen, packet->payloadOffset, packet->payloadLen);
#endif
        return ARKIME_PACKET_CORRUPT;
    }


    packet->mProtocol = 0;
    int nxt = ip6->ip6_nxt;
    int done = 0;
    int extHdrCount = 0;

#ifdef DEBUG_PACKET
    LOG("Got ip6 header %p %d nxt: %d", packet, packet->pktlen, nxt);
#endif
    do {
        packet->ipProtocol = nxt;

        switch (nxt) {
        case IPPROTO_HOPOPTS:
        case IPPROTO_DSTOPTS:
        case IPPROTO_ROUTING:
            if (++extHdrCount > 16) {
#ifdef DEBUG_PACKET
                LOG("ERROR - Too many IPv6 extension headers");
#endif
                return ARKIME_PACKET_CORRUPT;
            }
            if (len < ip_hdr_len + 2) {
#ifdef DEBUG_PACKET
                LOG("ERROR - %d < %d + 2", len, ip_hdr_len);
#endif
                return ARKIME_PACKET_CORRUPT;
            }

            // Validate the candidate header length BEFORE mutating any state.
            // ext header length = (length-byte + 1) * 8, max 2048 bytes.
            const int extLen = (data[ip_hdr_len + 1] + 1) << 3;
            const int newHdrLen = ip_hdr_len + extLen;

            if (newHdrLen > ip_len + (int)sizeof(struct ip6_hdr) || newHdrLen > len) {
#ifdef DEBUG_PACKET
                LOG("ERROR - ext header overruns packet: %d > min(%d, %d)",
                    newHdrLen, ip_len + (int)sizeof(struct ip6_hdr), len);
#endif
                return ARKIME_PACKET_CORRUPT;
            }

            nxt = data[ip_hdr_len];
            ip_hdr_len = newHdrLen;

            packet->payloadOffset = packet->ipOffset + ip_hdr_len;
            packet->payloadLen = ip_len + sizeof(struct ip6_hdr) - ip_hdr_len;

            if (packet->pktlen < packet->payloadOffset + packet->payloadLen) {
#ifdef DEBUG_PACKET
                LOG("ERROR - %d < %d + %d", packet->pktlen, packet->payloadOffset, packet->payloadLen);
#endif
                return ARKIME_PACKET_CORRUPT;
            }

            break;
        case IPPROTO_FRAGMENT: {
            if (++extHdrCount > 16 || len < ip_hdr_len + 8 ||
                ip_hdr_len + 8 > ip_len + (int)sizeof(struct ip6_hdr)) {
                return ARKIME_PACKET_CORRUPT;
            }

            const uint8_t *fh = data + ip_hdr_len;
            const uint16_t offFlags = (fh[2] << 8) | fh[3];

            nxt = fh[0];
            ip_hdr_len += 8;
            packet->payloadOffset = packet->ipOffset + ip_hdr_len;
            packet->payloadLen = ip_len + sizeof(struct ip6_hdr) - ip_hdr_len;

            if (packet->pktlen < packet->payloadOffset + packet->payloadLen) {
                return ARKIME_PACKET_CORRUPT;
            }

            // Atomic fragment (offset 0, no more fragments, RFC 6946) is just the inner packet
            if ((offFlags & 0xfff9) == 0) {
                break;
            }

            // Its datagram was given up on, whatever it is inside is left as it is
            if (packet->fragGiveUp)
                return arkime_packet_ip_frag_given_up(batch, packet, data + ip_hdr_len, len - ip_hdr_len, nxt);

            // Each time it is reassembled it is parsed again from inside the last time
            if (packet->fragCount >= ARKIME_PACKET_MAX_TUNNEL_DEPTH)
                return ARKIME_PACKET_CORRUPT;

            arkime_packet_frags(batch, packet, 1);
            return ARKIME_PACKET_DONT_PROCESS_OR_FREE;
        }

        case IPPROTO_TCP:
            if (len < ip_hdr_len + (int)sizeof(struct tcphdr)) {
                return ARKIME_PACKET_CORRUPT;
            }

            tcphdr = (struct tcphdr *)(data + ip_hdr_len);

            // th_off is the TCP header length in 32-bit words. Must be >= 5 (20 bytes)
            // and the full TCP header must fit within the IP payload.
            if (tcphdr->th_off < 5 || ip_hdr_len + 4 * tcphdr->th_off > len) {
#ifdef DEBUG_PACKET
                LOG("BAD PACKET: invalid TCP th_off %u (len=%d ip_hdr_len=%d)", tcphdr->th_off, len, ip_hdr_len);
#endif
                return ARKIME_PACKET_CORRUPT;
            }


            uint32_t dropKey[(16 + ARKIME_PACKET_DROP_TRACK_LEN) / 4]; // aligned for the hash
            if (packetDrop6.drops[tcphdr->th_sport] &&
                arkime_drophash_should_drop(&packetDrop6, tcphdr->th_sport, arkime_packet_drop_key((uint8_t *)dropKey, &ip6->ip6_src, 16, packet), packet->ts.tv_sec)) {

                return ARKIME_PACKET_IPPORT_DROPPED;
            }

            if (packetDrop6.drops[tcphdr->th_dport] &&
                arkime_drophash_should_drop(&packetDrop6, tcphdr->th_dport, arkime_packet_drop_key((uint8_t *)dropKey, &ip6->ip6_dst, 16, packet), packet->ts.tv_sec)) {

                return ARKIME_PACKET_IPPORT_DROPPED;
            }

            if (config.enablePacketDedup) {
                // By the ip length, only one of the copies might have padding
                const int hashLen = MIN(ip_hdr_len + 4 * tcphdr->th_off + ARKIME_DEDUP_PAYLOAD_LEN, MIN(len, ip_len + (int)sizeof(struct ip6_hdr)));
                if (arkime_dedup_should_drop(packet, MAX(hashLen, ip_hdr_len + (int)sizeof(struct tcphdr))))
                    return ARKIME_PACKET_DUPLICATE_DROPPED;
            }

            arkime_session_id6(sessionId, ip6->ip6_src.s6_addr, tcphdr->th_sport,
                               ip6->ip6_dst.s6_addr, tcphdr->th_dport, packet->vlan, packet->vni);

            const int dropPort = ((uint32_t)tcphdr->th_dport * (uint32_t)tcphdr->th_sport) & 0xffff;
            if (packetDrop6S.drops[dropPort] &&
                arkime_drophash_should_drop(&packetDrop6S, dropPort, ARKIME_PACKET_DROP_SESSION_KEY(sessionId), packet->ts.tv_sec)) {

                return ARKIME_PACKET_IPPORT_DROPPED;
            }
            packet->mProtocol = mProtocolTcp;
            done = 1;
            break;
        case IPPROTO_UDP:
            if (len < ip_hdr_len + (int)sizeof(struct udphdr)) {
                return ARKIME_PACKET_CORRUPT;
            }

            udphdr = (struct udphdr *)(data + ip_hdr_len);

            const int udpUlen = ntohs(udphdr->uh_ulen);
            if (udpUlen < (int)sizeof(struct udphdr) || (udpUlen > ip_len + (int)sizeof(struct ip6_hdr) - ip_hdr_len && !ARKIME_PACKET_OUTER_LEN_STALE(packet)))
                return ARKIME_PACKET_CORRUPT;

            arkime_session_id6(sessionId, ip6->ip6_src.s6_addr, udphdr->uh_sport,
                               ip6->ip6_dst.s6_addr, udphdr->uh_dport, packet->vlan, packet->vni);

            if (len > ip_hdr_len + (int)sizeof(struct udphdr) + 8) {
                // Use the UDP datagram length, not the IP remainder, so trailing
                // padding is not fed to tunnel decapsulators as smuggled payload.
                int cbLen = (ARKIME_PACKET_OUTER_LEN_STALE(packet) ? len - ip_hdr_len : MIN(udpUlen, len - ip_hdr_len)) - (int)sizeof(struct udphdr);
                ArkimePacketRC rc = arkime_packet_udp_tunnel(batch, packet, udphdr, (uint8_t *)udphdr + sizeof(struct udphdr), cbLen);
                if (!ARKIME_PACKET_DECAP_FAILED(rc))
                    return rc;
            }

            if (config.enablePacketDedup) {
                const int extra = MIN(ARKIME_DEDUP_PAYLOAD_LEN, MIN(udpUlen, len - ip_hdr_len) - (int)sizeof(struct udphdr));
                if (arkime_dedup_should_drop(packet, ip_hdr_len + sizeof(struct udphdr) + extra))
                    return ARKIME_PACKET_DUPLICATE_DROPPED;
            }

            packet->mProtocol = mProtocolUdp;
            done = 1;
            break;
        case IPPROTO_IPV4:
            return arkime_packet_ip4(batch, packet, data + ip_hdr_len, len - ip_hdr_len);
        case IPPROTO_IPV6:
            return arkime_packet_ip6(batch, packet, data + ip_hdr_len, len - ip_hdr_len);
        default:
            return arkime_packet_run_ip_cb(batch, packet, data + ip_hdr_len, len - ip_hdr_len, nxt, "IP6");
        }
        if (ip_hdr_len > len) {
#ifdef DEBUG_PACKET
            LOG("ERROR - Corrupt packet ip_hdr_len = %d nxt = %d len = %d", ip_hdr_len, nxt, len);
#endif
            return ARKIME_PACKET_CORRUPT;
        }
    } while (!done);

    packet->hash = arkime_session_hash(sessionId);
    return ARKIME_PACKET_DO_PROCESS;
}
/******************************************************************************/
LOCAL ArkimePacketRC arkime_packet_frame_relay(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len)
{
    if (len < 4)
        return ARKIME_PACKET_CORRUPT;

    uint16_t type = data[2] << 8 | data[3];

    if (type == 0x03cc)
        return arkime_packet_ip4(batch, packet, data + 4, len - 4);

    return arkime_packet_run_ethernet_cb(batch, packet, data + 4, len - 4, type, "FrameRelay");
}
/******************************************************************************/
LOCAL ArkimePacketRC arkime_packet_ieee802(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len)
{
#ifdef DEBUG_PACKET
    LOG("enter %p %p %d", packet, data, len);
#endif

    if (len < 5)
        return ARKIME_PACKET_CORRUPT;

    int etherlen = data[0] << 8 | data[1];

    if (etherlen > len - 2)
        return ARKIME_PACKET_CORRUPT;

    // Check for XID frame: control byte is 0xAF (response) or 0xBF (command)
    uint8_t control = data[4] & 0xef; // Mask out P/F bit
    if (control == 0xaf) {
        return arkime_packet_run_ethernet_cb(batch, packet, data + 2, len - 2, ARKIME_ETHERTYPE_XID, "ieee802-xid");
    }

    // IPX: 0xfe 0xfe 0x03
    if (len >= 6 && memcmp(data + 2, "\xfe\xfe\x03", 3) == 0) {
        return arkime_packet_run_ethernet_cb(batch, packet, data + 6, len - 6, data[5], "ieee802-ipx");
    }

    return ARKIME_PACKET_CORRUPT;
}
/******************************************************************************/
LOCAL ArkimePacketRC arkime_packet_ether(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len)
{
#ifdef DEBUG_PACKET
    LOG("enter %p %p %d", packet, data, len);
#endif

    if (len < 14) {
#ifdef DEBUG_PACKET
        LOG("BAD PACKET: Too short %d", len);
#endif
        return ARKIME_PACKET_CORRUPT;
    }

    // Make sure the offset of the ethernet header fits in the 11 bit etherOffset field
    if ((uint8_t *)data - packet->pkt >= 2048)
        return ARKIME_PACKET_CORRUPT;

    packet->outerEtherOffset = packet->etherOffset; // we need to keep track of the current and the previous mac offset, we don't know if this is the last etherframe here
    packet->etherOffset = (uint8_t *)data - packet->pkt;
#ifdef DEBUG_PACKET
    char str[20];
    snprintf(str, sizeof(str), "%02x:%02x:%02x:%02x:%02x:%02x",
             data[0],
             data[1],
             data[2],
             data[3],
             data[4],
             data[5]);

    LOG("arkime_packet_ether MAC A: %s, %u", str, packet->etherOffset);
    snprintf(str, sizeof(str), "%02x:%02x:%02x:%02x:%02x:%02x",
             data[6],
             data[7],
             data[8],
             data[9],
             data[10],
             data[11]);
    LOG("arkime_packet_ether MAC B: %s, %u", str, packet->etherOffset);
#endif


    int n = 12;
    int vlanDepth = 0;
    while (n + 2 < len) {
        int ethertype = data[n] << 8 | data[n + 1];
        if (ethertype <= 1500) {
            return arkime_packet_ieee802(batch, packet, data + n, len - n);
        }
        n += 2;
        switch (ethertype) {
        case ETHERTYPE_VLAN:
        case ARKIME_ETHERTYPE_QINQ:
            if (++vlanDepth > 8) {
                return ARKIME_PACKET_CORRUPT;
            }
            if (!packet->vlan && n + 2 < len) {
                packet->vlan = (data[n] << 8 | data[n + 1]) & 0xfff;
                packet->vlanCopy = 1;
            }
            n += 2;
            break;
        default:
            return arkime_packet_run_ethernet_cb(batch, packet, data + n, len - n, ethertype, "Ether");
        } // switch
    }
#ifdef DEBUG_PACKET
    LOG("BAD PACKET: bad len %d < %d", n + 2, len);
#endif
    return ARKIME_PACKET_CORRUPT;
}
/******************************************************************************/
LOCAL ArkimePacketRC arkime_packet_sll(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len)
{
    if (len < 16) {
#ifdef DEBUG_PACKET
        LOG("BAD PACKET: Too short %d", len);
#endif
        return ARKIME_PACKET_CORRUPT;
    }

    int ethertype = data[14] << 8 | data[15];
    switch (ethertype) {
    case ETHERTYPE_VLAN:
        if (len < 20) {
#ifdef DEBUG_PACKET
            LOG("BAD PACKET: Too short for VLAN %d", len);
#endif
            return ARKIME_PACKET_CORRUPT;
        }
        if (!packet->vlan) {
            packet->vlan = (data[16] << 8 | data[17]) & 0xfff;
            packet->vlanCopy = 1;
        }
        // dispatch the VLAN payload by its encapsulated ethertype (bytes 18-19)
        return arkime_packet_run_ethernet_cb(batch, packet, data + 20, len - 20, data[18] << 8 | data[19], "SLL");
    default:
        return arkime_packet_run_ethernet_cb(batch, packet, data + 16, len - 16, ethertype, "SLL");
    } // switch
    return ARKIME_PACKET_CORRUPT;
}
/******************************************************************************/
LOCAL ArkimePacketRC arkime_packet_sll2(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len)
{
    if (len < 20) {
#ifdef DEBUG_PACKET
        LOG("BAD PACKET: Too short %d", len);
#endif
        return ARKIME_PACKET_CORRUPT;
    }

    int ethertype = data[0] << 8 | data[1];
    return arkime_packet_run_ethernet_cb(batch, packet, data + 20, len - 20, ethertype, "SLL2");
}
/******************************************************************************/
LOCAL ArkimePacketRC arkime_packet_nflog(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len)
{
    if (len < 14 ||
        (data[0] != AF_INET && data[0] != AF_INET6) ||
        data[1] != 0) {
#ifdef DEBUG_PACKET
        LOG("BAD PACKET: Wrong type %d", data[0]);
#endif
        return ARKIME_PACKET_CORRUPT;
    }
    int n = 4;
    while (n + 4 < len) {
        int length = data[n + 1] << 8 | data[n];

        // Make sure length is at least header and not bigger than remaining packet
        if (length < 4 || length > len - n) {
#ifdef DEBUG_PACKET
            LOG("BAD PACKET: Wrong len %d", length);
#endif
            return ARKIME_PACKET_CORRUPT;
        }

        if (data[n + 3] == 0 && data[n + 2] == 9) {
            if (data[0] == AF_INET) {
                return arkime_packet_ip4(batch, packet, data + n + 4, length - 4);
            } else {
                return arkime_packet_ip6(batch, packet, data + n + 4, length - 4);
            }
        } else {
            n += ((length + 3) & 0xfffffc);
        }
    }
#ifdef DEBUG_PACKET
    LOG("BAD PACKET: Not sure");
#endif
    return ARKIME_PACKET_CORRUPT;
}
/******************************************************************************/
// IEEE 802.3br Frame Preemption mPacket (DLT_ETHERNET_MPACKET / linktype 274)
// Layout: [optional 0x50 align octet][0x55... preamble][SMD octet][Ethernet mData][4-byte CRC]
// SMD (Start mPacket Delimiter) values per IEEE 802.3br (see Wireshark packet-fpp.c)
LOCAL ArkimePacketRC arkime_packet_mpacket(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len)
{
    if (len < 14) {
#ifdef DEBUG_PACKET
        LOG("BAD PACKET: Too short %d", len);
#endif
        return ARKIME_PACKET_CORRUPT;
    }

    int offset = 0;

    // An optional leading octet (0x50) carries preamble alignment bits
    if (data[0] == 0x50)
        offset = 1;

    // Skip the 0x55 preamble octets, leaving room for the SMD and a frame
    while (offset + 2 < len && data[offset] == 0x55)
        offset++;

    switch (data[offset]) {
    case 0xd5: // SMD-E  Express frame
    case 0xe6: // SMD-S0 preemptable start / non-fragmented frame
    case 0x4c: // SMD-S1
    case 0x7f: // SMD-S2
    case 0xb3: // SMD-S3
        offset++;
        break;
    default:
        // SMD-V/SMD-R control frames have no Ethernet payload, and SMD-Cx
        // continuation fragments require reassembly we don't perform here
#ifdef DEBUG_PACKET
        LOG("Unsupported mPacket SMD 0x%02x", data[offset]);
#endif
        return ARKIME_PACKET_CORRUPT;
    }

    // What remains is the Ethernet mData followed by a trailing 4-byte CRC
    int elen = len - offset - 4;
    if (elen < 14) {
#ifdef DEBUG_PACKET
        LOG("BAD PACKET: Too short after preamble %d", elen);
#endif
        return ARKIME_PACKET_CORRUPT;
    }

    // Treat the inner Ethernet frame as the sole frame: pre-seeding etherOffset
    // makes arkime_packet_ether set outerEtherOffset == etherOffset, so the
    // preamble bytes are not mistaken for an outer MAC.
    packet->etherOffset = offset;
    return arkime_packet_ether(batch, packet, data + offset, elen);
}
/******************************************************************************/
// If the radiotap flags field says the 802.11 header is padded to 4 bytes, len is the whole radiotap header
LOCAL gboolean arkime_packet_radiotap_padded(const uint8_t *data, int len)
{
    // The flags are the second field, after an 8 byte aligned time. Bit 31 says another word of present bits follows.
    const uint8_t present = data[4];
    int offset = 4;
    while (offset + 4 <= len && (data[offset + 3] & 0x80))
        offset += 4;
    offset += 4;

    if (!(present & 0x02))
        return FALSE;
    if (present & 0x01)
        offset = ((offset + 7) & ~7) + 8;
    return offset < len && (data[offset] & 0x20);
}
/******************************************************************************/
LOCAL ArkimePacketRC arkime_packet_radiotap(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len)
{
    if (data[0] != 0 || len < 36)
        return ARKIME_PACKET_UNKNOWN_ETHER;

    int hl = data[2] | (data[3] << 8); // it_len is a little-endian uint16 at bytes 2-3
    if (hl < 8 || hl + 24 + 8 >= len)
        return ARKIME_PACKET_UNKNOWN_ETHER;

    // Data frames that carry data, the subtype's 0x40 is the ones that don't and 0x80 is QoS
    const uint8_t type = data[hl];
    const uint8_t flags = data[hl + 1];
    if ((type & 0x4f) != 0x08)
        return ARKIME_PACKET_UNKNOWN_ETHER;

    int macLen = 24;
    if ((flags & 0x03) == 0x03) // between access points, has a 4th address
        macLen += 6;
    if (type & 0x80) {
        if (data[hl + macLen] & 0x80) // A-MSDU, several packets in one frame
            return ARKIME_PACKET_UNKNOWN_ETHER;
        macLen += 2;
        if (flags & 0x80) // HT control
            macLen += 4;
    }
    if (macLen % 4 != 0 && arkime_packet_radiotap_padded(data, hl))
        macLen += 2;

    hl += macLen;
    if (hl + 8 >= len)
        return ARKIME_PACKET_UNKNOWN_ETHER;

    // LLC/SNAP header, encrypted frames don't have one
    if (memcmp(data + hl, "\xaa\xaa\x03\x00\x00\x00", 6) != 0)
        return ARKIME_PACKET_UNKNOWN_ETHER;

    hl += 6;

    uint16_t ethertype = (data[hl] << 8) | data[hl + 1];
    hl += 2;

    return arkime_packet_run_ethernet_cb(batch, packet, data + hl, len - hl, ethertype, "RadioTap");
}
/******************************************************************************/
void arkime_packet_batch_init(ArkimePacketBatch_t *batch)
{
    for (int t = 0; t < config.packetThreads; t++) {
        DLL_INIT(packet_, &batch->packetQ[t]);
    }
    memset(batch->packetStats, 0, sizeof(batch->packetStats));
    batch->totalPackets = 0;
    batch->totalBytes = 0;
    batch->count = 0;
}
/******************************************************************************/
void arkime_packet_batch_flush(ArkimePacketBatch_t *batch)
{
    for (int t = 0; t < config.packetThreads; t++) {
        if (DLL_COUNT(packet_, &batch->packetQ[t]) > 0) {
            ARKIME_LOCK(packetThreadData[t].packetQ.lock);
            DLL_PUSH_TAIL_DLL(packet_, &packetThreadData[t].packetQ, &batch->packetQ[t]);
            ARKIME_COND_SIGNAL(packetThreadData[t].packetQ.lock);
            ARKIME_UNLOCK(packetThreadData[t].packetQ.lock);
        }
    }
    for (int i = 0; i < ARKIME_PACKET_MAX; i++) {
        if (batch->packetStats[i]) {
            ARKIME_THREAD_INCR_NUM(arkimeCounters.packetStats[i], (uint64_t)(int64_t)batch->packetStats[i]);
            batch->packetStats[i] = 0;
        }
    }
    if (batch->totalBytes) {
        ARKIME_THREAD_INCR_NUM(arkimeCounters.totalBytes, batch->totalBytes);
        batch->totalBytes = 0;
    }
    if (batch->totalPackets) {
        const uint64_t totalPackets = ARKIME_THREAD_INCR_NUM(arkimeCounters.totalPackets, batch->totalPackets);
        batch->totalPackets = 0;
        if (unlikely(totalPackets >= ARKIME_THREAD_ATOMIC_LOAD(arkimeCounters.nextLogPackets))) {
            ARKIME_THREAD_ATOMIC_STORE(arkimeCounters.nextLogPackets, totalPackets + config.logEveryXPackets);
            arkime_packet_log(mProtocolTcp);
        }
    }
    batch->count = 0;
}
/******************************************************************************/
void arkime_packet_batch(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet)
{
    ArkimePacketRC rc;
    const int dlt = arkime_packet_dlt(packet);

#ifdef DEBUG_PACKET
    LOG("enter %p %u %d", packet, dlt, packet->pktlen);
    arkime_print_hex_string(packet->pkt, packet->pktlen);
#endif

    if (unlikely(packet->pktlen <= 4)) {
#ifdef DEBUG_PACKET
        LOG("BAD PACKET: Too short %d", packet->pktlen);
#endif
        rc = ARKIME_PACKET_CORRUPT;
        goto skip_switch;
    }

    switch (dlt) {
    case DLT_NULL: // NULL
        if (packet->pkt[0] == 30)
            rc = arkime_packet_ip6(batch, packet, packet->pkt + 4, packet->pktlen - 4);
        else
            rc = arkime_packet_ip4(batch, packet, packet->pkt + 4, packet->pktlen - 4);
        break;
    case DLT_EN10MB: // Ether
        rc = arkime_packet_ether(batch, packet, packet->pkt, packet->pktlen);
        break;
    case DLT_RAW: // RAW
    case 101:     // LINKTYPE_RAW (standardized pcap file format value)
        if ((packet->pkt[0] & 0xF0) == 0x60)
            rc = arkime_packet_ip6(batch, packet, packet->pkt, packet->pktlen);
        else
            rc = arkime_packet_ip4(batch, packet, packet->pkt, packet->pktlen);
        break;
    case DLT_FRELAY: // Frame Relay
        rc = arkime_packet_frame_relay(batch, packet, packet->pkt, packet->pktlen);
        break;
    case DLT_LINUX_SLL: // SLL
        if (packet->pkt[0] == 0 && packet->pkt[1] <= 4)
            rc = arkime_packet_sll(batch, packet, packet->pkt, packet->pktlen);
        else
            rc = arkime_packet_ip4(batch, packet, packet->pkt, packet->pktlen);
        break;
    case DLT_LINUX_SLL2: // SLL2
        rc = arkime_packet_sll2(batch, packet, packet->pkt, packet->pktlen);
        break;
    case DLT_IEEE802_11_RADIO: // radiotap
        rc = arkime_packet_radiotap(batch, packet, packet->pkt, packet->pktlen);
        break;
    case DLT_IPV4: // RAW IPv4
        rc = arkime_packet_ip4(batch, packet, packet->pkt, packet->pktlen);
        break;
    case DLT_IPV6: // RAW IPv6
        rc = arkime_packet_ip6(batch, packet, packet->pkt, packet->pktlen);
        break;
    case DLT_NFLOG: // NFLOG
        rc = arkime_packet_nflog(batch, packet, packet->pkt, packet->pktlen);
        break;
    case DLT_ETHERNET_MPACKET: // IEEE 802.3br mPackets
        rc = arkime_packet_mpacket(batch, packet, packet->pkt, packet->pktlen);
        break;
    default:
        if (config.ignoreErrors) {
            rc = ARKIME_PACKET_CORRUPT;
        } else if (config.pcapReadOffline && arkime_readers_skip_bad_file(fileInfo[packet->readerPos].filename)) {
            LOG_RATE(60, "ERROR - Unsupported pcap link type %u in file %s, ignoring its packets", dlt, fileInfo[packet->readerPos].filename);
            rc = ARKIME_PACKET_CORRUPT;
        } else if (config.pcapReadOffline)
            LOGEXIT("ERROR - Unsupported pcap link type %u in file %s", dlt, fileInfo[packet->readerPos].filename);
        else
            LOGEXIT("ERROR - Unsupported pcap link type %u on interface %s", dlt, config.interface ? config.interface[packet->readerPos] : NULL);
    }

    if (likely(rc == ARKIME_PACKET_DO_PROCESS) && unlikely(packet->mProtocol == 0)) {
        if (config.debug)
            LOG("Packet was marked as do process but no mProtocol was set");
        rc = ARKIME_PACKET_CORRUPT;
    }

skip_switch:
    batch->packetStats[rc]++;

    if (unlikely(rc)) {
        if (rc == ARKIME_PACKET_CORRUPT) {
            // If we have at least 14 bytes (ethernet header) and corruptSavePcap is enabled, create a session
            if (config.corruptSavePcap && packet->pktlen >= packet->etherOffset + 14) {
                packet->tunnelDepth = 0;
                rc = arkime_packet_run_ethernet_cb(batch, packet, packet->pkt, packet->pktlen, ARKIME_ETHERTYPE_CORRUPT, "CORRUPT");
                // A plugin or script can replace the corrupt handler and not claim the packet
                if (rc != ARKIME_PACKET_DO_PROCESS || packet->mProtocol == 0) {
                    if (rc != ARKIME_PACKET_DONT_PROCESS_OR_FREE)
                        arkime_packet_free(packet);
                    return;
                }
                goto process_packet;
            } else {
                arkime_packet_free(packet);
            }
        } else if (rc != ARKIME_PACKET_DONT_PROCESS_OR_FREE) {
            arkime_packet_free(packet);
        }
        return;
    }

process_packet:
    /* This packet we are going to process */

    if (unlikely(!ARKIME_THREAD_ATOMIC_LOAD(firstPacket)) && ARKIME_THREAD_INCROLD(firstPacket) == 0) {
        ArkimeReaderStats_t stats;
        if (!arkime_reader_stats(&stats)) {
            initialDropped = stats.dropped;
        }
        initialPacket = packet->ts;
        if (!config.pcapReadOffline)
            LOG("Initial Packet = %ld Initial Dropped = %" PRIu64, initialPacket.tv_sec, initialDropped);
    }

    batch->totalPackets++;

    uint32_t thread = ARKIME_SESSION_HASH_THREAD(packet->hash);

    batch->totalBytes += packet->pktlen;

    if (unlikely(DLL_COUNT(packet_, &packetThreadData[thread].packetQ) >= config.maxPacketsInQueue)) {
        ARKIME_LOCK(packetThreadData[thread].packetQ.lock);
        packetThreadData[thread].overloadDrops++;
        if ((packetThreadData[thread].overloadDrops % 10000) == 1 && (packetThreadData[thread].overloadDropTimes + 60) < packet->ts.tv_sec) {
            packetThreadData[thread].overloadDropTimes = packet->ts.tv_sec;
            LOG("WARNING - Packet Q %u is overflowing, total dropped so far %" PRIu64 ".  See https://arkime.com/faq#why-am-i-dropping-packets and modify %s", thread, packetThreadData[thread].overloadDrops, config.debug ? config.configFile : "the config file");
        }
        ARKIME_COND_SIGNAL(packetThreadData[thread].packetQ.lock);
        ARKIME_UNLOCK(packetThreadData[thread].packetQ.lock);
        batch->packetStats[ARKIME_PACKET_OVERLOAD_DROPPED]++;
        arkime_packet_free(packet);
        return;
    }

    if (likely(!packet->copied)) {
        uint8_t *pkt = malloc(packet->pktlen);
        memcpy(pkt, packet->pkt, packet->pktlen);
        packet->pkt = pkt;
        packet->copied = 1;
    }

#ifdef FUZZLOCH
    arkime_session_process_commands(thread);
    arkime_packet_process(packet, thread);
#else
    DLL_PUSH_TAIL(packet_, &batch->packetQ[thread], packet);
#endif
    batch->count++;
}
/******************************************************************************/
/*
 * When finished reading an inplace file this is called to schedule a synchronized
 * event when all packets are processed to update the file db.
 */
void arkime_packet_batch_end_of_file(int readerPos)
{
    fileInfo[readerPos].finishWaiting = config.packetThreads;
    for (int t = 0; t < config.packetThreads; t++) {
        ArkimePacket_t *packet = arkime_packet_alloc();
        packet->pktlen = ARKIME_PACKET_LEN_FILE_DONE;
        packet->readerPos = readerPos;

        ARKIME_LOCK(packetThreadData[t].packetQ.lock);
        DLL_PUSH_TAIL(packet_, &packetThreadData[t].packetQ, packet);
        ARKIME_COND_SIGNAL(packetThreadData[t].packetQ.lock);
        ARKIME_UNLOCK(packetThreadData[t].packetQ.lock);
    }
}
/******************************************************************************/
int arkime_packet_outstanding()
{
    int count = 0;

    for (int t = 0; t < config.packetThreads; t++) {
        count += DLL_COUNT(packet_, &packetThreadData[t].packetQ);
        count += ARKIME_THREAD_ATOMIC_LOAD_RELAXED(packetThreadData[t].inProgress);
    }
    return count;
}
/******************************************************************************/
// Keyed, since the fragment keys come straight off the wire
LOCAL uint32_t arkime_packet_frag_hash(const void *key)
{
    return arkime_string_hash_keyed_len(key, ARKIME_FRAG_KEY_LEN);
}
/******************************************************************************/
LOCAL int arkime_packet_frag_cmp(const void *keyv, const ArkimeFrags_t *element)
{
    return memcmp(keyv, element->key, ARKIME_FRAG_KEY_LEN) == 0;
}
/******************************************************************************/
LOCAL gboolean arkime_packet_save_drophash(gpointer UNUSED(user_data))
{
    // Drops expire by packet time like arkime_drophash_should_drop does, so reading old pcaps
    // expires them by the pcap's times. The thread furthest behind, one packet with a time far
    // ahead mustn't expire every drop, keeping one longer only costs memory.
    uint32_t current = 0;
    for (int t = 0; t < config.packetThreads; t++) {
        const uint32_t secs = arkimeThreadData[t].lastPacketSecs;
        if (secs && (current == 0 || secs < current))
            current = secs;
    }
    arkime_drophash_expire(&packetDrop4, current);
    arkime_drophash_expire(&packetDrop6, current);
    arkime_drophash_expire(&packetDrop4S, current);
    arkime_drophash_expire(&packetDrop6S, current);

    if (packetDrop4.changed)
        arkime_drophash_save(&packetDrop4);

    if (packetDrop6.changed)
        arkime_drophash_save(&packetDrop6);

    if (packetDrop4S.changed)
        arkime_drophash_save(&packetDrop4S);

    if (packetDrop6S.changed)
        arkime_drophash_save(&packetDrop6S);

    return G_SOURCE_CONTINUE;
}
/******************************************************************************/
ArkimePacketRC arkime_packet_run_ethernet_cb(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len, uint16_t type, const char *str)
{
#ifdef DEBUG_PACKET
    LOG("enter %p type:%u (0x%x) %s %p %d", packet, type, type, str, data, len);
#endif

    if (++packet->tunnelDepth > ARKIME_PACKET_MAX_TUNNEL_DEPTH)
        return ARKIME_PACKET_CORRUPT;

    if (type == ARKIME_ETHERTYPE_DETECT) {
        if (len < 2)
            return ARKIME_PACKET_CORRUPT;
        type = data[0] << 8 | data[1];
        data += 2;
        len -= 2;
    }

    if (ethernetCbs[type]) {
        return arkime_packet_call_enqueue(ethernetCbs[type], batch, packet, data, len);
    }

    return arkime_packet_unknown_ether(batch, packet, data, len, type, str);
}
/******************************************************************************/
/* What happens to an ethertype nothing claimed: log it if asked and save it as
 * a session when saveUnknownPackets covers it. A parser registered for an
 * ethertype takes that decision away from this function, since its return value
 * is used as is, so one that only wants some of the frames for its ethertype
 * calls this for the rest instead of returning ARKIME_PACKET_UNKNOWN_ETHER.
 */
ArkimePacketRC arkime_packet_unknown_ether(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len, uint16_t type, const char *str)
{
    if (config.logUnknownProtocols)
        LOG("Unknown %s ethernet protocol 0x%04x(%u)", str ? str : "Ether", type, type);

    // Check if we should capture this unknown ethernet type as a session
    if (BIT_ISSET(type, config.etherSavePcap) && ethernetCbs[ARKIME_ETHERTYPE_UNKNOWN]) {
        return arkime_packet_call_enqueue(ethernetCbs[ARKIME_ETHERTYPE_UNKNOWN], batch, packet, data, len);
    }

    return ARKIME_PACKET_UNKNOWN_ETHER;
}
/******************************************************************************/
LOCAL ArkimePacketEnqueue_t *arkime_packet_set_enqueue_cb(ArkimePacketEnqueue_cb enqueueCb)
{
    ArkimePacketEnqueue_t *cb = ARKIME_TYPE_ALLOC0(ArkimePacketEnqueue_t);
    cb->cb = enqueueCb;
    return cb;
}
/******************************************************************************/
LOCAL ArkimePacketEnqueue_t *arkime_packet_set_enqueue_cb2(ArkimePacketEnqueue_cb2 enqueueCb, void *cbuw)
{
    ArkimePacketEnqueue_t *cb = ARKIME_TYPE_ALLOC0(ArkimePacketEnqueue_t);
    cb->cb2 = enqueueCb;
    cb->cbuw = cbuw;
    cb->isCb2 = 1;
    return cb;
}
/******************************************************************************/
void arkime_packet_set_ethernet_cb2(uint16_t type, ArkimePacketEnqueue_cb2 enqueueCb, void *cbuw)
{
    if (ethernetCbs[type])
        LOG("redefining existing callback type %u", type);

    ethernetCbs[type] = arkime_packet_set_enqueue_cb2(enqueueCb, cbuw);
}
/******************************************************************************/
void arkime_packet_set_ethernet_cb(uint16_t type, ArkimePacketEnqueue_cb enqueueCb)
{
    if (ethernetCbs[type])
        LOG("redefining existing callback type %u", type);

    ethernetCbs[type] = arkime_packet_set_enqueue_cb(enqueueCb);
}
/******************************************************************************/
/* A script's packet callback can change the offsets after a decode set them, which
 * the protocol's functions then use to read the packet. Check what they read is
 * still inside it, like the decode did. */
SUPPRESS_ALIGNMENT
gboolean arkime_packet_offsets_valid(const ArkimePacket_t *packet)
{
    const uint32_t pktlen = packet->pktlen;
    if ((uint32_t)packet->payloadOffset + packet->payloadLen > pktlen)
        return FALSE;

    if (packet->outerIpOffset && (uint32_t)packet->outerIpOffset + (packet->outerv6 ? 40 : 20) > pktlen)
        return FALSE;

    if (!packet->mProtocol)
        return TRUE;

    // The protocol reads the ip header and, for these, its own header at payloadOffset after it
    const uint32_t ipEnd = (uint32_t)packet->ipOffset + (packet->v6 ? 40 : 20);
    if (ipEnd > pktlen)
        return FALSE;

    uint32_t hdrLen = 0;
    if (packet->mProtocol == mProtocolTcp) {
        if (packet->payloadLen < 20)
            return FALSE;
        const struct tcphdr *tcphdr = (const struct tcphdr *)(packet->pkt + packet->payloadOffset);
        hdrLen = 4 * tcphdr->th_off;
        if (hdrLen < 20)
            return FALSE;
    } else if (packet->mProtocol == mProtocolUdp) {
        hdrLen = 8;
    } else if (packet->mProtocol == mProtocolSctp) {
        hdrLen = 12;
    } else {
        return TRUE;
    }
    return packet->payloadOffset >= ipEnd && hdrLen <= packet->payloadLen;
}
/******************************************************************************/
ArkimePacketRC arkime_packet_run_ip_cb(ArkimePacketBatch_t *batch, ArkimePacket_t *const packet, const uint8_t *data, int len, uint16_t type, const char *str)
{
#ifdef DEBUG_PACKET
    LOG("enter %p %d %s %p %d", packet, type, str, data, len);
#endif

    if (++packet->tunnelDepth > ARKIME_PACKET_MAX_TUNNEL_DEPTH)
        return ARKIME_PACKET_CORRUPT;

    if (type >= ARKIME_IPPROTO_MAX) {
        return ARKIME_PACKET_CORRUPT;
    }

    if (ipCbs[type]) {
        if (type != IPPROTO_GRE || !ipCbs[ARKIME_IPPROTO_UNKNOWN] || !BIT_ISSET(type, config.ipSavePcap))
            return arkime_packet_call_enqueue(ipCbs[type], batch, packet, data, len);

        // With saveUnknownPackets ip:gre, GRE that can't be decapsulated is still a session
        // of its own IP protocol, unless it will be saved as a corrupt session instead
        const ArkimePacket_t saved = *packet;
        ArkimePacketRC rc = arkime_packet_call_enqueue(ipCbs[type], batch, packet, data, len);
        if (!ARKIME_PACKET_DECAP_FAILED(rc) || (rc == ARKIME_PACKET_CORRUPT && config.corruptSavePcap))
            return rc;

        *packet = saved;
        packet->tunnel |= ARKIME_PACKET_TUNNEL_GRE;
        return arkime_packet_call_enqueue(ipCbs[ARKIME_IPPROTO_UNKNOWN], batch, packet, data, len);
    }

    if (config.logUnknownProtocols)
        LOG("Unknown %s protocol %u", str, type);

    // Check if we should capture this unknown IP protocol as a session
    if (BIT_ISSET(type, config.ipSavePcap) && ipCbs[ARKIME_IPPROTO_UNKNOWN]) {
        return arkime_packet_call_enqueue(ipCbs[ARKIME_IPPROTO_UNKNOWN], batch, packet, data, len);
    }

    return ARKIME_PACKET_UNKNOWN_IP;
}
/******************************************************************************/
void arkime_packet_set_ip_cb2(uint16_t type, ArkimePacketEnqueue_cb2 enqueueCb, void *cbuw)
{
    if (type >= ARKIME_IPPROTO_MAX)
        LOGEXIT("ERROR - type value too large %u", type);

    if (ipCbs[type])
        LOG("redefining existing callback type %u", type);

    ipCbs[type] = arkime_packet_set_enqueue_cb2(enqueueCb, cbuw);
}
/******************************************************************************/
void arkime_packet_set_ip_cb(uint16_t type, ArkimePacketEnqueue_cb enqueueCb)
{
    if (type >= ARKIME_IPPROTO_MAX)
        LOGEXIT("ERROR - type value too large %u", type);

    if (ipCbs[type])
        LOG("redefining existing callback type %u", type);

    ipCbs[type] = arkime_packet_set_enqueue_cb(enqueueCb);
}
/******************************************************************************/
LOCAL void arkime_packet_set_udpport(uint16_t port, int type, ArkimePacketEnqueue_t *cb)
{
    if (udpPortCbs[htons(port)])
        LOG("redefining existing callback type %u", port);

    cb->udpType = type;
    udpPortCbs[htons(port)] = cb;
}
/******************************************************************************/
void arkime_packet_set_udpport_enqueue_cb2(uint16_t port, ArkimePacketEnqueue_cb2 enqueueCb, void *cbuw)
{
    arkime_packet_set_udpport(port, ARKIME_PARSERS_PORT_UDP_DST, arkime_packet_set_enqueue_cb2(enqueueCb, cbuw));
}
/******************************************************************************/
void arkime_packet_set_udpport_enqueue_cb(uint16_t port, ArkimePacketEnqueue_cb enqueueCb)
{
    arkime_packet_set_udpport(port, ARKIME_PARSERS_PORT_UDP_DST, arkime_packet_set_enqueue_cb(enqueueCb));
}
/******************************************************************************/
// type is ARKIME_PARSERS_PORT_UDP_DST and/or _SRC. The source port is for tunnels where only
// one side has to use the well known port. Not for tunnels that are found by port alone, any
// flow that picks the port as its source would match.
void arkime_packet_set_udpport_type_enqueue_cb(uint16_t port, int type, ArkimePacketEnqueue_cb enqueueCb)
{
    arkime_packet_set_udpport(port, type, arkime_packet_set_enqueue_cb(enqueueCb));
}
/******************************************************************************/
void arkime_packet_init()
{
    arkime_packet_freelist_init();

    arkimeCounters.nextLogPackets = config.logEveryXPackets;

    trimEthernetPadding = arkime_config_boolean(NULL, "trimEthernetPadding", FALSE);

    arkime_packet_thread_init_func = arkime_get_named_func("arkime_packet_thread_init");
    arkime_packet_thread_exit_func = arkime_get_named_func("arkime_packet_thread_exit");

    // The drop keys have the vlan/vni when the session ids do, a saved file made with the
    // other setting has a different key length and isn't loaded
    arkime_session_id_tracking_init();
    const int track = sessionIdTracking == ARKIME_TRACKING_NONE ? 0 : 4;

    char filename[PATH_MAX];
    snprintf(filename, sizeof(filename), "%s.tcp.drops.4", config.nodeName);
    arkime_drophash_init(&packetDrop4, filename, 4 + track);

    snprintf(filename, sizeof(filename), "%s.tcp.drops.6", config.nodeName);
    arkime_drophash_init(&packetDrop6, filename, 16 + track);

    snprintf(filename, sizeof(filename), "%s.tcp.drops.4S", config.nodeName);
    arkime_drophash_init(&packetDrop4S, filename, 12 + track);

    snprintf(filename, sizeof(filename), "%s.tcp.drops.6S", config.nodeName);
    arkime_drophash_init(&packetDrop6S, filename, 36 + track);

    g_timeout_add_seconds(10, arkime_packet_save_drophash, 0);

    mac1Field = arkime_field_define("general", "lotermfield",
                                    "mac.src", "Src MAC", "source.mac",
                                    "Source ethernet mac addresses set for session",
                                    ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_ECS_CNT | ARKIME_FIELD_FLAG_LINKED_SESSIONS | ARKIME_FIELD_FLAG_NOSAVE,
                                    "transform", "dash2Colon",
                                    "fieldECS", "source.mac",
                                    (char *)NULL);

    mac2Field = arkime_field_define("general", "lotermfield",
                                    "mac.dst", "Dst MAC", "destination.mac",
                                    "Destination ethernet mac addresses set for session",
                                    ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_ECS_CNT | ARKIME_FIELD_FLAG_LINKED_SESSIONS | ARKIME_FIELD_FLAG_NOSAVE,
                                    "transform", "dash2Colon",
                                    "fieldECS", "destination.mac",
                                    (char *)NULL);

    outermac1Field = arkime_field_define("general", "lotermfield",
                                         "outermac.src", "Src Outer MAC", "srcOuterMac",
                                         "Source ethernet outer mac addresses set for session",
                                         ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_ECS_CNT | ARKIME_FIELD_FLAG_LINKED_SESSIONS,
                                         "transform", "dash2Colon",
                                         (char *)NULL);

    outermac2Field = arkime_field_define("general", "lotermfield",
                                         "outermac.dst", "Dst Outer MAC", "dstOuterMac",
                                         "Destination ethernet outer mac addresses set for session",
                                         ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_ECS_CNT | ARKIME_FIELD_FLAG_LINKED_SESSIONS,
                                         "transform", "dash2Colon",
                                         (char *)NULL);

    dscpField[0] = arkime_field_define("general", "integer",
                                       "dscp.src", "Src DSCP", "srcDscp",
                                       "Source non zero differentiated services class selector set for session",
                                       ARKIME_FIELD_TYPE_INT_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    dscpField[1] = arkime_field_define("general", "integer",
                                       "dscp.dst", "Dst DSCP", "dstDscp",
                                       "Destination non zero differentiated services class selector set for session",
                                       ARKIME_FIELD_TYPE_INT_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    ttlField[0] = arkime_field_define("general", "integer",
                                      "ttl.src", "TTL Src", "srcTTL",
                                      "Source IP TTL for first few packets",
                                      ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    ttlField[1] = arkime_field_define("general", "integer",
                                      "ttl.dst", "TTL Dst", "dstTTL",
                                      "Destination IP TTL for first few packets",
                                      ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    arkime_field_define("general", "lotermfield",
                        "mac", "Src or Dst MAC", "macall",
                        "Shorthand for mac.src or mac.dst",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        "regex", "^mac\\\\.(?:(?!\\\\.cnt$).)*$",
                        "transform", "dash2Colon",
                        (char *)NULL);

    arkime_field_define("general", "lotermfield",
                        "outermac", "Src or Dst Outer MAC", "outermacall",
                        "Shorthand for outermac.src or outermac.dst",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        "regex", "^outermac\\\\.(?:(?!\\\\.cnt$).)*$",
                        "transform", "dash2Colon",
                        (char *)NULL);

    oui1Field = arkime_field_define("general", "termfield",
                                    "oui.src", "Src OUI", "srcOui",
                                    "Source ethernet oui for session",
                                    ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_LINKED_SESSIONS,
                                    (char *)NULL);

    oui2Field = arkime_field_define("general", "termfield",
                                    "oui.dst", "Dst OUI", "dstOui",
                                    "Destination ethernet oui for session",
                                    ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_LINKED_SESSIONS,
                                    (char *)NULL);

    outeroui1Field = arkime_field_define("general", "termfield",
                                         "outeroui.src", "Src Outer OUI", "srcOuterOui",
                                         "Source ethernet outer oui for session",
                                         ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_LINKED_SESSIONS,
                                         (char *)NULL);

    outeroui2Field = arkime_field_define("general", "termfield",
                                         "outeroui.dst", "Dst Outer OUI", "dstOuterOui",
                                         "Destination ethernet outer oui for session",
                                         ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_LINKED_SESSIONS,
                                         (char *)NULL);

    vlanField = arkime_field_define("general", "integer",
                                    "vlan", "VLAN", "network.vlan.id",
                                    "vlan value",
                                    ARKIME_FIELD_TYPE_INT_ARRAY_UNIQUE,  ARKIME_FIELD_FLAG_ECS_CNT | ARKIME_FIELD_FLAG_LINKED_SESSIONS | ARKIME_FIELD_FLAG_NOSAVE,
                                    (char *)NULL);

    dot1qField = arkime_field_define("general", "integer",
                                     "vlan.dot1q", "VLAN dot1q", "dot1q.id",
                                     "vlan dot1q",
                                     ARKIME_FIELD_TYPE_INT_ARRAY_UNIQUE,  ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_LINKED_SESSIONS,
                                     (char *)NULL);

    dot1adField = arkime_field_define("general", "integer",
                                      "vlan.dot1ad", "VLAN dot1ad", "dot1ad.id",
                                      "vlan dot1ad",
                                      ARKIME_FIELD_TYPE_INT_ARRAY_UNIQUE,  ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_LINKED_SESSIONS,
                                      (char *)NULL);

    vniField = arkime_field_define("general", "integer",
                                   "vni", "VNI", "vni",
                                   "vni value",
                                   ARKIME_FIELD_TYPE_INT_GHASH,  ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_LINKED_SESSIONS,
                                   (char *)NULL);


    outerip1Field = arkime_field_define("general", "ip",
                                        "outerip.src", "Src Outer IP", "srcOuterIp",
                                        "Source ethernet outer ip for session",
                                        ARKIME_FIELD_TYPE_IP_GHASH,  ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_LINKED_SESSIONS,
                                        (char *)NULL);

    outerip2Field = arkime_field_define("general", "ip",
                                        "outerip.dst", "Dst Outer IP", "dstOuterIp",
                                        "Destination outer ip for session",
                                        ARKIME_FIELD_TYPE_IP_GHASH,  ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_LINKED_SESSIONS,
                                        (char *)NULL);

    arkime_field_define("general", "lotermfield",
                        "outerip", "Src or Dst Outer IP", "outeripall",
                        "Shorthand for outerip.src or outerip.dst",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        "regex", "^outerip\\\\.(?:(?!\\\\.cnt$).)*$",
                        (char *)NULL);

    arkime_field_define("general", "integer",
                        "tcpflags.syn", "TCP Flag SYN", "tcpflags.syn",
                        "Count of packets with SYN and no ACK flag set",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("general", "integer",
                        "tcpflags.syn-ack", "TCP Flag SYN-ACK", "tcpflags.syn-ack",
                        "Count of packets with SYN and ACK flag set",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("general", "integer",
                        "tcpflags.ack", "TCP Flag ACK", "tcpflags.ack",
                        "Count of packets with only the ACK flag set",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("general", "integer",
                        "tcpflags.psh", "TCP Flag PSH", "tcpflags.psh",
                        "Count of packets with PSH flag set",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("general", "integer",
                        "tcpflags.fin", "TCP Flag FIN", "tcpflags.fin",
                        "Count of packets with FIN flag set",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("general", "integer",
                        "tcpflags.rst", "TCP Flag RST", "tcpflags.rst",
                        "Count of packets with RST flag set",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("general", "integer",
                        "tcpflags.urg", "TCP Flag URG", "tcpflags.urg",
                        "Count of packets with URG flag set",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("general", "integer",
                        "tcpflags.ece", "TCP Flag ECE", "tcpflags.ece",
                        "Count of packets with ECE flag set",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("general", "integer",
                        "tcpflags.cwr", "TCP Flag CWR", "tcpflags.cwr",
                        "Count of packets with CWR flag set",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("general", "integer",
                        "tcpflags.ae", "TCP Flag AE", "tcpflags.ae",
                        "Count of packets with AE (Accurate ECN) flag set",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("general", "integer",
                        "tcpflags.srcZero", "TCP Src Zero Window", "tcpflags.srcZero",
                        "Count of packets from the source advertising a zero receive window, not counting RSTs",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("general", "integer",
                        "tcpflags.dstZero", "TCP Dst Zero Window", "tcpflags.dstZero",
                        "Count of packets from the destination advertising a zero receive window, not counting RSTs",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("general", "termfield",
                        "tcp.synValidated", "TCP SYN Validated", "tcpSynValidated",
                        "True if a syn-ack acknowledged the initial sequence number of a syn actually observed in this session",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("general", "termfield",
                        "tcp.synAckValidated", "TCP SYN-ACK Validated", "tcpSynAckValidated",
                        "True if an ack acknowledged the other side's syn-ack initial sequence number, which flag counts alone do not prove",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("general", "integer",
                        "tcp.srcISNCnt", "TCP Src ISN Count", "srcISNCnt",
                        "Count of source SYNs whose initial sequence number differs from the first, plus the initial SYN; greater than one indicates multiple connection attempts merged into this session. Retransmits of the first SYN are not counted, but retransmits of a later attempt are",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("general", "integer",
                        "packets.src", "Src Packets", "srcPackets",
                        "Total number of packets sent by source in a session",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        "fieldECS", "source.packets",
                        (char *)NULL);

    arkime_field_define("general", "integer",
                        "packets.dst", "Dst Packets", "dstPackets",
                        "Total number of packets sent by destination in a session",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        "fieldECS", "destination.packets",
                        (char *)NULL);

    arkime_field_define("general", "integer",
                        "initRTT", "Initial RTT", "initRTT",
                        "Initial round trip time, difference between SYN and ACK timestamp divided by 2 in ms",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("general", "termfield",
                        "communityId", "Community ID", "communityId",
                        "Community id flow hash",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        "fieldECS", "network.community_id",
                        (char *)NULL);

    arkime_field_define("general", "integer",
                        "tcpseq.src", "TCP Src Seq", "tcpseq.src",
                        "Source SYN sequence number",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("general", "integer",
                        "tcpseq.dst", "TCP Dst Seq", "tcpseq.dst",
                        "Destination SYN-ACK sequence number",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("general", "integer",
                        "ethertype", "Ethertype", "ethertype",
                        "The ethernet protocol type",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        "transform", "ethertypeLookup",
                        (char *)NULL);

    arkime_field_define("general", "termfield",
                        "region.src", "Src Region", "source.geo.region_iso_code",
                        "Source IP Region ISO",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("general", "termfield",
                        "city.src", "Src City", "source.geo.city_name",
                        "Source IP City Name",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("general", "termfield",
                        "region.dst", "Dst Region", "destination.geo.region_iso_code",
                        "Destination IP Region ISO",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    arkime_field_define("general", "termfield",
                        "city.dst", "Dst City", "destination.geo.city_name",
                        "Destination IP City Name",
                        0,  ARKIME_FIELD_FLAG_FAKE,
                        (char *)NULL);

    for (int t = 0; t < config.packetThreads; t++) {
        char name[100];
        DLL_INIT(packet_, &packetThreadData[t].packetQ);
        ARKIME_LOCK_INIT(packetThreadData[t].packetQ.lock);
        ARKIME_COND_INIT(packetThreadData[t].packetQ.lock);
        snprintf(name, sizeof(name), "arkime-pkt%d", t);
#ifndef FUZZLOCH
        ARKIME_THREAD_INCR(packetThreadsRunning);
        packetThreadData[t].thread = g_thread_new(name, &arkime_packet_thread, (gpointer)(long)t);
#endif
    }

    HASH_INIT(fragh_, fragsHash, arkime_packet_frag_hash, (HASH_CMP_FUNC)arkime_packet_frag_cmp);
    DLL_INIT(fragl_, &fragsList);

    arkime_add_can_quit(arkime_packet_outstanding, "packet outstanding");
    arkime_add_can_quit(arkime_packet_frags_outstanding, "packet frags outstanding");

    arkime_packet_set_ethernet_cb(ARKIME_ETHERTYPE_ETHER, arkime_packet_ether);
    arkime_packet_set_ethernet_cb(ARKIME_ETHERTYPE_TEB, arkime_packet_ether); // ETH_P_TEB - Trans Ether Bridging
    arkime_packet_set_ethernet_cb(ARKIME_ETHERTYPE_RAWFR, arkime_packet_frame_relay);
    arkime_packet_set_ethernet_cb(ETHERTYPE_IP, arkime_packet_ip4);
    arkime_packet_set_ethernet_cb(ETHERTYPE_IPV6, arkime_packet_ip6);

    arkime_command_register("packet-stats", arkime_packet_cmd_stats, "Packet Stats");
}
/******************************************************************************/
uint64_t arkime_packet_dropped_packets()
{
    ArkimeReaderStats_t stats;
    if (arkime_reader_stats(&stats)) {
        return 0;
    }
    return stats.dropped - initialDropped;
}
/******************************************************************************/
uint64_t arkime_packet_dropped_frags()
{
    return droppedFrags;
}
/******************************************************************************/
uint64_t arkime_packet_dropped_overload()
{
    uint64_t count = 0;

    for (int t = 0; t < config.packetThreads; t++) {
        count += packetThreadData[t].overloadDrops;
    }
    return count;
}
/******************************************************************************/
uint64_t arkime_packet_total_bytes()
{
    return arkimeCounters.totalBytes;
}
/******************************************************************************/
void arkime_packet_perf_stats(GString *out, gboolean human)
{
    ArkimeReaderStats_t stats;
    if (!arkime_reader_stats || arkime_reader_stats(&stats)) {
        stats.dropped = 0;
        stats.total = arkimeCounters.totalPackets;
    } else {
        // Same baseline as the packet log and stats
        stats.dropped -= initialDropped;
    }

    g_string_append(out, "\n== packets ==\n");
    g_string_append_printf(out, "%-18s %" PRIu64 "\n", "totalPackets:", arkimeCounters.totalPackets);
    g_string_append_printf(out, "%-18s %" PRIu64 "\n", "totalBytes:", arkimeCounters.totalBytes);
    g_string_append_printf(out, "%-18s %" PRIu64 "\n", "readerRecv:", stats.total);
    g_string_append_printf(out, "%-18s %" PRIu64 "\n", "readerDrop:", stats.dropped);
    g_string_append_printf(out, "%-18s %" PRIu64 "\n", "totalSessions:", arkimeCounters.totalSessions);
    g_string_append_printf(out, "%-18s %" PRIu64 "\n", "totalSessionBytes:", arkimeCounters.totalSessionBytes);
    g_string_append_printf(out, "%-18s %d/%u\n", "frags:", DLL_COUNT(fragl_, &fragsList), config.maxFrags);
    g_string_append_printf(out, "%-18s %" PRIu64 "\n", "droppedFrags:", droppedFrags);
    g_string_append_printf(out, "%-18s %u\n", "maxPacketsInQueue:", config.maxPacketsInQueue);
    g_string_append_printf(out, "%-18s %d\n", "outstanding:", arkime_packet_outstanding());

    static const char *pstatNames[ARKIME_PACKET_MAX] = {
        [ARKIME_PACKET_DO_PROCESS]        = "process",
        [ARKIME_PACKET_IP_DROPPED]        = "ipDropped",
        [ARKIME_PACKET_OVERLOAD_DROPPED]  = "overloadDropped",
        [ARKIME_PACKET_CORRUPT]           = "corrupt",
        [ARKIME_PACKET_UNKNOWN_ETHER]     = "unknownEther",
        [ARKIME_PACKET_UNKNOWN_IP]        = "unknownIp",
        [ARKIME_PACKET_IPPORT_DROPPED]    = "ipPortDropped",
        [ARKIME_PACKET_DUPLICATE_DROPPED] = "duplicateDropped",
        [ARKIME_PACKET_DONT_PROCESS]      = "dontProcess",
        [ARKIME_PACKET_DONT_PROCESS_OR_FREE] = "dontProcessOrFree",
    };
    g_string_append_printf(out, "\n%-18s %12s\n", "pstat", "count");
    for (int i = 0; i < ARKIME_PACKET_MAX; i++) {
        char fallback[16];
        if (!pstatNames[i])
            snprintf(fallback, sizeof(fallback), "pstat%d", i);
        g_string_append_printf(out, "%-18s %12" PRIu64 "\n", pstatNames[i] ? pstatNames[i] : fallback, arkimeCounters.packetStats[i]);
    }

    const int tw = human ? ARKIME_PERF_TIME_LEN - 1 : 11;
    char lastBuf[ARKIME_PERF_TIME_LEN];
    char curBuf[ARKIME_PERF_TIME_LEN];
    g_string_append_printf(out, "\n%-6s %9s %4s %13s %16s %16s %*s %*s\n",
                           "thread", "queued", "busy", "overloadDrops", "writtenBytes", "unwrittenBytes", tw, "lastPacket", tw, "currentTime");
    for (int t = 0; t < config.packetThreads; t++) {
        g_string_append_printf(out, "pkt%-3d %9d %4s %13" PRIu64 " %16" PRIu64 " %16" PRIu64 " %*s %*s\n",
                               t,
                               DLL_COUNT(packet_, &packetThreadData[t].packetQ),
                               ARKIME_THREAD_ATOMIC_LOAD_RELAXED(packetThreadData[t].inProgress) ? "yes" : "no",
                               packetThreadData[t].overloadDrops,
                               packetThreadData[t].writtenBytes,
                               packetThreadData[t].unwrittenBytes,
                               tw, arkime_perf_time(lastBuf, arkimeThreadData[t].lastPacketSecs, human),
                               tw, arkime_perf_time(curBuf, arkimeThreadData[t].currentTime, human));
    }
}
/******************************************************************************/
uint64_t arkime_packet_written_bytes()
{
    uint64_t count = 0;

    for (int t = 0; t < config.packetThreads; t++) {
        count += packetThreadData[t].writtenBytes;
    }
    return count;
}
/******************************************************************************/
uint64_t arkime_packet_unwritten_bytes()
{
    uint64_t count = 0;

    for (int t = 0; t < config.packetThreads; t++) {
        count += packetThreadData[t].unwrittenBytes;
    }
    return count;
}
/******************************************************************************/
void arkime_packet_add_packet_ip(char *ipstr, int mode)
{
    patricia_node_t *node;
    if (strchr(ipstr, '.') != 0) {
        if (!newipTree4)
            newipTree4 = New_Patricia(32);
        node = make_and_lookup(newipTree4, ipstr);
    } else {
        if (!newipTree6)
            newipTree6 = New_Patricia(128);
        node = make_and_lookup(newipTree6, ipstr);
    }
    node->data = (void *)(long)mode;
}
/******************************************************************************/
LOCAL void arkime_packet_free_packet_ips(patricia_tree_t *tree)
{
    Destroy_Patricia(tree, NULL);
}
/******************************************************************************/
void arkime_packet_install_packet_ip()
{
    arkime_free_later(ipTree4, (GDestroyNotify) arkime_packet_free_packet_ips);
    ipTree4 = newipTree4;
    newipTree4 = 0;

    arkime_free_later(ipTree6, (GDestroyNotify) arkime_packet_free_packet_ips);
    ipTree6 = newipTree6;
    newipTree6 = 0;
}
/******************************************************************************/
// The set of data link types Arkime can dispatch (see the switch in
// arkime_packet_batch). Each entry has a dense index used to select a
// precompiled BPF program per DLT and cached in ArkimeInterfaceInfo_t.dltIndex.
LOCAL const int arkimeSupportedDLTs[] = {
    DLT_NULL,
    DLT_EN10MB,
    DLT_RAW,
    DLT_FRELAY,
    DLT_LINUX_SLL,
    DLT_LINUX_SLL2,
    DLT_IEEE802_11_RADIO,
    DLT_IPV4,
    DLT_IPV6,
    DLT_NFLOG,
    DLT_ETHERNET_MPACKET
};

/******************************************************************************/
int arkime_packet_dlt_to_index(int dlt)
{
    // LINKTYPE_RAW (101) is stored in classic pcap headers for DLT_RAW
    if (dlt == 101)
        dlt = DLT_RAW;
    for (int i = 0; i < ARRAY_LEN(arkimeSupportedDLTs); i++) {
        if (arkimeSupportedDLTs[i] == dlt)
            return i;
    }
    return -1;
}
/******************************************************************************/
int arkime_packet_index_to_dlt(int dltIndex)
{
    if (dltIndex < 0 || dltIndex >= ARRAY_LEN(arkimeSupportedDLTs))
        return -1;
    return arkimeSupportedDLTs[dltIndex];
}
/******************************************************************************/
int arkime_packet_dlt_index_count(void)
{
    return ARRAY_LEN(arkimeSupportedDLTs);
}
/******************************************************************************/
// Record the link layer type/snaplen for one interface of a reader slot.
// readerPos identifies the file/interface slot (fileInfo[readerPos]) and
// interfaceIndex selects an interface within it (always 0 for classic pcap and
// live interfaces, the pcapng EPB interface_id otherwise). Returns the
// interfaceIndex on success, -1 on error.
int arkime_packet_set_interface(int readerPos, int interfaceIndex, int dlt, int snaplen)
{
    if (interfaceIndex < 0 || interfaceIndex >= ARKIME_MAX_INTERFACES_PER_FILE)
        return -1;

    ArkimeFileInfo_t      *fi = &fileInfo[readerPos & 0xff];
    ArkimeInterfaceInfo_t *iface = &fi->interfaces[interfaceIndex];

    iface->dlt = dlt;
    // libpcap truncates packets to near snaplen when reading back, so make sure
    // the stored snaplen is large enough.
    iface->snaplen = MAX(snaplen, (int)config.snapLen);
    iface->dltIndex = arkime_packet_dlt_to_index(dlt);

    if (interfaceIndex >= fi->numInterfaces)
        fi->numInterfaces = interfaceIndex + 1;

    return interfaceIndex;
}
/******************************************************************************/
// Serialize the IDB file offsets of a file's interfaces as a JSON array,
// indexed by pcapng interface_id, e.g. "[148,168,188]". Stored on the files
// index doc so the viewer can locate each interface's IDB for read-back/export
// without scanning the file. Returns the number of bytes written.
int arkime_packet_interface_offsets_json(char *buf, int buflen, const ArkimeInterfaceInfo_t *interfaces, int count)
{
    BSB bsb;
    BSB_INIT(bsb, buf, buflen);
    BSB_EXPORT_u08(bsb, '[');
    for (int i = 0; i < count; i++) {
        if (i)
            BSB_EXPORT_u08(bsb, ',');
        BSB_EXPORT_sprintf(bsb, "%" PRIu64, interfaces[i].blockOffset);
    }
    BSB_EXPORT_u08(bsb, ']');
    BSB_EXPORT_u08(bsb, 0);
    return BSB_LENGTH(bsb) - 1;
}
/******************************************************************************/
// Resolve the data link type for a packet from its reader slot/interface.
LOCAL int arkime_packet_dlt(const ArkimePacket_t *const packet)
{
    const ArkimeFileInfo_t *const fi = &fileInfo[packet->readerPos];
    return (int)fi->interfaces[packet->interfaceIndex].dlt;
}
/******************************************************************************/
// Resolve the supported-DLT index for a packet (-1 if its DLT is unsupported).
int arkime_packet_dlt_index(const ArkimePacket_t *const packet)
{
    const ArkimeFileInfo_t *const fi = &fileInfo[packet->readerPos];
    return fi->interfaces[packet->interfaceIndex].dltIndex;
}
/******************************************************************************/
// PCAP Header needs linktype when written
// Code based on https://github.com/arkime/arkime/issues/1303#issuecomment-554684749
// Values from libpcap pcap-common.c
uint32_t arkime_packet_dlt_to_linktype(int dlt)
{
    if (dlt <= 10 || dlt >= 104)
        return dlt;

    switch (dlt) {
#ifdef DLT_FR
    case DLT_FR:
        return 107; // LINKTYPE_FRELAY;
#endif
    case DLT_ATM_RFC1483:
        return 100; // LINKTYPE_ATM_RFC1483;
    case DLT_RAW:
        return 101; // LINKTYPE_RAW;
    case DLT_SLIP_BSDOS:
        return 102; // LINKTYPE_SLIP_BSDOS;
    case DLT_PPP_BSDOS:
        return 103; // LINKTYPE_PPP_BSDOS;
    case DLT_C_HDLC:
        return 104; // LINKTYPE_C_HDLC;
    case DLT_ATM_CLIP:
        return 106; // LINKTYPE_ATM_CLIP;
    case DLT_PPP_SERIAL:
        return 50; // LINKTYPE_PPP_HDLC
    case DLT_PPP_ETHER:
        return 51; // LINKTYPE_PPP_ETHER;
    case DLT_PFSYNC:
        return 246; // LINKTYPE_PFSYNC;
    case DLT_PKTAP:
        return 258; // LINKTYPE_PKTAP
    }
    return dlt;
}
/******************************************************************************/
uint32_t arkime_packet_linktype_to_dlt(int linktype)
{
    if (linktype <= 10)
        return linktype;

    switch (linktype) {
    case 100: // LINKTYPE_ATM_RFC1483
        return DLT_ATM_RFC1483;
    case 101: // LINKTYPE_RAW
        return DLT_RAW;
    case 102: // LINKTYPE_SLIP_BSDOS
        return DLT_SLIP_BSDOS;
    case 103: // LINKTYPE_PPP_BSDOS
        return DLT_PPP_BSDOS;
    case 104: // LINKTYPE_C_HDLC
        return DLT_C_HDLC;
    case 106: // LINKTYPE_ATM_CLIP
        return DLT_ATM_CLIP;
    case 50: // LINKTYPE_PPP_HDLC
        return DLT_PPP_SERIAL;
    case 51: // LINKTYPE_PPP_ETHER
        return DLT_PPP_ETHER;
    case 246: // LINKTYPE_PFSYNC
        return DLT_PFSYNC;
    case 258: // LINKTYPE_PKTAP
        return DLT_PKTAP;
    }
    return linktype;
}

/******************************************************************************/
void arkime_packet_drophash_add(ArkimeSession_t *session, int which, int min)
{
    if (session->mProtocol != mProtocolTcp)
        return;

    if (which == -1) {
        const int port = ((uint32_t)htons(session->port1) * (uint32_t)htons(session->port2)) & 0xffff;
        if (ARKIME_SESSION_IS_v6(session)) {
            arkime_drophash_add(&packetDrop6S, port, ARKIME_PACKET_DROP_SESSION_KEY(session->sessionId), session->lastPacket.tv_sec, min * 60);
        } else {
            arkime_drophash_add(&packetDrop4S, port, ARKIME_PACKET_DROP_SESSION_KEY(session->sessionId), session->lastPacket.tv_sec, min * 60);
        }
    } else {
        // packetDrop is kept in network byte order
        const int port = (which == 0) ? htons(session->port1) : htons(session->port2);
        const struct in6_addr *addr = (which == 0) ? &session->addr1 : &session->addr2;

        // The address, then a 0 and the vlan/vni bytes of the session id when they are part of the key
        uint32_t  keyWords[(16 + ARKIME_PACKET_DROP_TRACK_LEN) / 4]; // aligned for the hash
        uint8_t  *key = (uint8_t *)keyWords;
        const int addrLen = ARKIME_SESSION_IS_v6(session) ? 16 : 4;
        memcpy(key, ARKIME_SESSION_IS_v6(session) ? addr->s6_addr : addr->s6_addr + 12, addrLen);
        key[addrLen] = 0;
        memcpy(key + addrLen + 1, session->sessionId + 1, 3);

        arkime_drophash_add(ARKIME_SESSION_IS_v6(session) ? &packetDrop6 : &packetDrop4, port, key, session->lastPacket.tv_sec, min * 60);
    }
}
/******************************************************************************/
void arkime_packet_flip_src_dst(ArkimeSession_t *session)
{
    arkime_field_swap(mac1Field, mac2Field, session);
    arkime_field_swap(oui1Field, oui2Field, session);
    arkime_field_swap(dscpField[0], dscpField[1], session);
    arkime_field_swap(ttlField[0], ttlField[1], session);

    // Outer addresses kept as they are on the wire don't depend on the session's sides
    if (session->outerTwoWay) {
        arkime_field_swap(outermac1Field, outermac2Field, session);
        arkime_field_swap(outeroui1Field, outeroui2Field, session);
        arkime_field_swap(outerip1Field, outerip2Field, session);
    }
}
/******************************************************************************/
void arkime_packet_exit()
{
    ARKIME_THREAD_ATOMIC_STORE_RELAXED(runThreads, 0);

    // The wake takes each packetQ lock, and the threads re-check runThreads under that lock
    // before waiting, so the wake can't be lost.
    arkime_packet_thread_wake(-1);

    // A reader that was still mid file when the can quits passed can still send packets and a
    // FILE_DONE, and a packet thread processing FILE_DONE waits on the http queue, which is
    // driven by the main loop. So keep the main loop running until the threads are done.
    while (ARKIME_THREAD_ATOMIC_LOAD_RELAXED(packetThreadsRunning) > 0) {
        g_main_context_iteration(NULL, FALSE);
        usleep(1000);
    }

    // Join to also wait for their thread local destructors
    for (int t = 0; t < config.packetThreads; t++) {
        if (packetThreadData[t].thread) {
            g_thread_join(packetThreadData[t].thread);
            packetThreadData[t].thread = NULL;
        }
    }

    // Save the drops added since the last 10 second save, so a restart keeps them
    arkime_packet_save_drophash(NULL);

    if (ipTree4) {
        Destroy_Patricia(ipTree4, NULL);
        ipTree4 = 0;
    }

    if (ipTree6) {
        Destroy_Patricia(ipTree6, NULL);
        ipTree6 = 0;
    }
    arkime_packet_log(mProtocolTcp);
}
