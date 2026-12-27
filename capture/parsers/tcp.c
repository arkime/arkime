/* tcp.c
 *
 * Since this used to be part of packet.c still a little more coupled than we would like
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

// Define TCP ECN flags if not provided by system headers
#ifndef TH_ECE
#define TH_ECE 0x40
#endif
#ifndef TH_CWR
#define TH_CWR 0x80
#endif


/******************************************************************************/
extern ArkimeConfig_t        config;
LOCAL int                    establishedEvent;
LOCAL int                    synEvent;


LOCAL int                    maxTcpOutOfOrderPackets;
LOCAL int                    maxTcpNoSynPackets;
extern uint32_t              pluginsCbs;
LOCAL int                    tcp_raw_packet_func;

void arkime_packet_free(ArkimePacket_t *packet);

LOCAL int tcpflagsSynField;
LOCAL int tcpflagsSynAckField;
LOCAL int tcpflagsAckField;
LOCAL int tcpflagsPshField;
LOCAL int tcpflagsRstField;
LOCAL int tcpflagsFinField;
LOCAL int tcpflagsUrgField;
LOCAL int tcpflagsEceField;
LOCAL int tcpflagsCwrField;
LOCAL int tcpflagsAeField;

/******************************************************************************/
LOCAL void tcp_mid_save(ArkimeSession_t *session)
{
    session->tcpData.ackTime = 0;
    session->tcpData.synTime = 0;
    session->tcpData.synAckSeq[0] = 0;
    session->tcpData.synAckSeq[1] = 0;
    session->tcpData.synSeen = 0;
    session->tcpData.synAckSeen = 0;
    session->tcpData.synValidated = 0;
    session->tcpData.synAckValidated = 0;
    session->tcpData.srcISNCnt = 0;
    session->closeValidated = 0;
    memset(session->tcpData.tcpFlagCnt, 0, sizeof(session->tcpData.tcpFlagCnt));
}
/******************************************************************************/
// Idea from gopacket tcpassembly/assembly.go
LOCAL int64_t tcp_sequence_diff(int64_t a, int64_t b)
{
    if (a > 0xc0000000 && b < 0x40000000)
        return b + 0x100000000LL - a;

    if (b > 0xc0000000 && a < 0x40000000)
        return b - a - 0x100000000LL;

    return b - a;
}
/******************************************************************************/
// Mark this direction closed if the RST/FIN seq is near the expected seq, or seq can't be checked
#define TCP_CLOSE_WINDOW 0x100000
// How far past the window data can start, an ack can be seen after the data it allowed
#define TCP_WINDOW_SLACK 0x40000
LOCAL void tcp_close_check(ArkimeSession_t *session, int dir, uint32_t seq)
{
    // Loss in this direction shows up as out of order here, or as the other side acking bytes never seen
    if ((session->synSet & (1 << dir)) == 0 || (session->outOfOrder & (1 << dir)) || (session->ackedUnseenSegment & (1 << (dir ^ 1)))) {
        session->closeValidated |= (1 << dir);
        return;
    }

    int64_t diff = tcp_sequence_diff(seq, session->tcpData.tcpSeq[dir]);
    if (diff >= -TCP_CLOSE_WINDOW && diff <= TCP_CLOSE_WINDOW)
        session->closeValidated |= (1 << dir);
}
/******************************************************************************/
LOCAL void tcp_packet_finish(ArkimeSession_t *session)
{
    ArkimeTcpData_t            *ftd;
    ArkimeTcpData_t            *next;

    ArkimeTcpDataHead_t *const tcpData = &session->tcpData;

    /* Until a SYN or tcp_sync_no_syn there is no tcpSeq to compare with */
    if (!session->haveTcpSession)
        return;

#ifdef DEBUG_TCP
    LOG("START %u %u", session->tcpData.tcpSeq[0], session->tcpData.tcpSeq[1]);
    DLL_FOREACH(td_, tcpData, ftd) {
        LOG("dir: %u seq: %8u ack: %8u len: %4u", ftd->packet->direction, ftd->seq, ftd->ack, ftd->len);
    }
#endif

    DLL_FOREACH_REMOVABLE(td_, tcpData, ftd, next) {
        const int which = ftd->packet->direction;
        const uint32_t tcpSeq = session->tcpData.tcpSeq[which];

        /* The sequence number we are looking for is past the start of the packet.
         * Wrap aware, a packet that starts before the wrap is not ahead of a tcpSeq after it. */
        if (tcp_sequence_diff(ftd->seq, tcpSeq) >= 0) {

            /* The sequence number we are looking for is past the end of the packet, free it */
            if (tcp_sequence_diff(tcpSeq, (uint32_t)(ftd->seq + ftd->len)) <= 0) {
                DLL_REMOVE(td_, tcpData, ftd);
                arkime_packet_free(ftd->packet);
                ARKIME_TYPE_FREE(ArkimeTcpData_t, ftd);
                continue;
            }

            /* Compute wrap-aware offset within the packet. If it falls outside
             * [0, ftd->len) the entry is stale across a wrap; skip without
             * dereferencing past the packet bounds. */
            const int64_t offsetDiff = tcp_sequence_diff(ftd->seq, tcpSeq);
            if (offsetDiff < 0 || offsetDiff >= ftd->len) {
                continue;
            }

            /* This packet has the sequence number we are looking for */
            const int offset = (int)offsetDiff;
            const uint8_t *data = ftd->packet->pkt + ftd->dataOffset + offset;
            const int len = ftd->len - offset;

            const int prior = session->firstBytesLen[which];
            if (session->firstBytesLen[which] < 8) {
                int copy = MIN(8 - session->firstBytesLen[which], len);
                memcpy(session->firstBytes[which] + session->firstBytesLen[which], data, copy);
                session->firstBytesLen[which] += copy;
            }

            gboolean processed = FALSE;
            if (session->totalDatabytes[which] == session->consumed[which]) {
                arkime_parsers_classify_tcp(session, data, len, which);
            } else if (prior > 0 && prior < 8 && session->totalDatabytes[which] == (uint32_t)prior &&
                       session->consumed[which] == 0 && session->parserNum == 0) {
                /* The direction started with a few bytes, too few to tell what it is, and
                 * nothing has claimed the session. firstBytes still has all of them, so
                 * classify again with them in front, and a parser that is added starts
                 * from the first byte. */
                uint8_t *both = malloc(prior + len);
                memcpy(both, session->firstBytes[which], prior);
                memcpy(both + prior, data, len);
                arkime_parsers_classify_tcp(session, both, prior + len, which);
                if (session->parserNum > 0) {
                    arkime_packet_process_data(session, both, prior + len, which);
                    processed = TRUE;
                }
                free(both);
            }

            if (!processed)
                arkime_packet_process_data(session, data, len, which);
            session->tcpData.tcpSeq[which] += len;
            session->databytes[which] += len;
            session->totalDatabytes[which] += len;

            if (config.yara && config.yaraEveryPacket && !session->stopYara) {
                arkime_yara_execute(session, data, len, which);
            }

            if (pluginsCbs & ARKIME_PLUGIN_TCP)
                arkime_plugins_cb_tcp(session, data, len, which);

            DLL_REMOVE(td_, tcpData, ftd);
            arkime_packet_free(ftd->packet);
            ARKIME_TYPE_FREE(ArkimeTcpData_t, ftd);
        } else {
            return;
        }
    }
}
/******************************************************************************/
// Data sent with a SYN or SYN-ACK is the first data of its direction, whether or not the
// other side ends up taking it: fast open acks it in the SYN-ACK, some stacks ack it after
// the handshake and others make the sender send it again, which is then a retransmit of
// bytes we already have. Returns if the packet should be freed.
SUPPRESS_ALIGNMENT
LOCAL int tcp_syn_data(ArkimeSession_t *session, ArkimePacket_t *const packet, const struct tcphdr *tcphdr, uint32_t seq, int len)
{
    ArkimeTcpDataHead_t *const tcpData = &session->tcpData;

    // Already have these bytes, a SYN sent again
    if (tcp_sequence_diff(tcpData->tcpSeq[packet->direction], (uint32_t)(seq + len)) <= 0)
        return 1;

    // SYN data starts at or before tcpSeq, the SYN that carries it is what set tcpSeq.
    // A SYN with another ISN ahead of that isn't this connection's data, and queued it
    // would never drain and would hold up everything behind it.
    if (tcp_sequence_diff(tcpData->tcpSeq[packet->direction], seq) > 0)
        return 1;

    if (DLL_COUNT(td_, tcpData) > maxTcpOutOfOrderPackets)
        return 1;

    ArkimeTcpData_t            *ftd, *after = NULL;
    ArkimeTcpData_t            *td = ARKIME_TYPE_ALLOC(ArkimeTcpData_t);

    td->packet = packet;
    td->ack = ntohl(tcphdr->th_ack);
    td->seq = seq;
    td->len = len;
    td->dataOffset = packet->payloadOffset + 4 * tcphdr->th_off;

    // SYN data is the first data of its direction, so a plain SYN goes at the head.
    // A SYN-ACK answers a SYN, so it goes after the other direction's data that is
    // already queued whether or not its ack covers it: a server that declines the
    // fast open data still sent its SYN-ACK after that data was on the wire. Going
    // by the ack instead would put it in front of the data it had not acked, and
    // tcp_packet_finish returns at the first entry that isn't contiguous, so the
    // order it is queued in is the order parsers see it in.
    if (tcphdr->th_flags & TH_ACK) {
        DLL_FOREACH(td_, tcpData, ftd) {
            if (ftd->packet->direction == packet->direction)
                break;
            after = ftd;
        }
    }

    if (after) {
        DLL_ADD_AFTER(td_, tcpData, after, td);
    } else {
        DLL_PUSH_HEAD(td_, tcpData, td);
    }
    return 0;
}
/******************************************************************************/
// Never saw the handshake, start each direction at its lowest queued seq, tcp_packet_finish processes what is contiguous
LOCAL void tcp_sync_no_syn(ArkimeSession_t *session)
{
    int have = 0;
    ArkimeTcpData_t *ftd;
    DLL_FOREACH(td_, &session->tcpData, ftd) {
        const int which = ftd->packet->direction;
        if (!(have & (1 << which)) || tcp_sequence_diff(session->tcpData.tcpSeq[which], ftd->seq) < 0) {
            session->tcpData.tcpSeq[which] = ftd->seq;
            have |= 1 << which;
        }
    }
    session->haveTcpSession = 1;
}
/******************************************************************************/
LOCAL void tcp_session_free(ArkimeSession_t *session)
{
    if (!session->haveTcpSession && session->tcpData.td_count > 0) {
        tcp_sync_no_syn(session);
        tcp_packet_finish(session);
    } else if (session->tcpData.td_count == 1 && session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_PSH] == 1) {
        ArkimeTcpData_t *ftd = DLL_PEEK_HEAD(td_, &session->tcpData);
        const int which = ftd->packet->direction;
        const uint8_t *data = ftd->packet->pkt + ftd->dataOffset;
        const int len = ftd->len;

        arkime_parsers_classify_tcp(session, data, len, which);
        arkime_packet_process_data(session, data, len, which);
    }

    ArkimeTcpData_t *td;
    while (DLL_POP_HEAD(td_, &session->tcpData, td)) {
        arkime_packet_free(td->packet);
        ARKIME_TYPE_FREE(ArkimeTcpData_t, td);
    }
}
/******************************************************************************/
// The window scale of a syn or syn-ack, 0xff if it has none
SUPPRESS_ALIGNMENT
LOCAL uint8_t tcp_window_scale(const struct tcphdr *tcphdr)
{
    BSB bsb;
    BSB_INIT(bsb, (uint8_t *)tcphdr + 20, 4 * tcphdr->th_off - 20);
    while (BSB_REMAINING(bsb) > 0) {
        uint8_t kind = 0, olen = 0;
        BSB_IMPORT_u08(bsb, kind);
        if (kind == 0)
            break;
        if (kind == 1)
            continue;
        BSB_IMPORT_u08(bsb, olen);
        if (BSB_IS_ERROR(bsb) || olen < 2)
            break;
        if (kind == 3 && olen == 3) {
            uint8_t scale = 0;
            BSB_IMPORT_u08(bsb, scale);
            return BSB_IS_ERROR(bsb) ? 0xff : MIN(scale, 14);
        }
        BSB_IMPORT_skip(bsb, olen - 2);
    }
    return 0xff;
}
/******************************************************************************/
// Remember how far the other side may send, from this packet's ack and window
SUPPRESS_ALIGNMENT
LOCAL void tcp_window_update(ArkimeSession_t *session, const struct tcphdr *tcphdr, int dir)
{
    ArkimeTcpDataHead_t *const td = &session->tcpData;
    const int other = dir ^ 1;

    if (tcphdr->th_flags & TH_SYN)
        td->wscale[dir] = tcp_window_scale(tcphdr);

    // Without both syns the scale isn't known, so nothing is checked
    if (session->synSet != 3 || !(tcphdr->th_flags & TH_ACK) || (tcphdr->th_flags & TH_RST))
        return;

    uint32_t win = ntohs(tcphdr->th_win);
    if (!(tcphdr->th_flags & TH_SYN) && td->wscale[0] != 0xff && td->wscale[1] != 0xff)
        win <<= td->wscale[dir];

    const uint32_t end = ntohl(tcphdr->th_ack) + win;
    if (!(td->wndSeen & (1 << other)) || tcp_sequence_diff(td->wndEnd[other], end) > 0) {
        td->wndEnd[other] = end;
        td->wndSeen |= 1 << other;
    }
}
/******************************************************************************/
SUPPRESS_ALIGNMENT
LOCAL int tcp_packet_process(ArkimeSession_t *const session, ArkimePacket_t *const packet)
{
    struct tcphdr       *tcphdr = (struct tcphdr *)(packet->pkt + packet->payloadOffset);


    int            len = packet->payloadLen - 4 * tcphdr->th_off;

    const uint32_t seq = ntohl(tcphdr->th_seq);

#ifdef DEBUG_TCP
    LOG("poffset: %d plen: %d len: %d seq: %u ack: %u", packet->payloadOffset, packet->payloadLen, len, seq, ntohl(tcphdr->th_ack));
#endif

    if (tcphdr->th_win == 0 && (tcphdr->th_flags & TH_RST) == 0) {
        session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_SRC_ZERO + packet->direction]++;
    }

    if (len < 0)
        return 1;

    // The other side drops data past the window it gave, so it can't be what is parsed. Data that
    // continues what was already seen is always fine, the acks could be what is missing.
    // Before the flags below, a rule on them can flip the session's sides.
    gboolean outOfWindow = FALSE;
    if (!(tcphdr->th_flags & TH_SYN)) {
        outOfWindow = len > 0 && (session->tcpData.wndSeen & (1 << packet->direction)) &&
                      tcp_sequence_diff(session->tcpData.tcpSeq[packet->direction], seq) > 0 &&
                      tcp_sequence_diff(session->tcpData.wndEnd[packet->direction], seq) > TCP_WINDOW_SLACK;
        tcp_window_update(session, tcphdr, packet->direction);
    }

    if (tcphdr->th_flags & TH_URG) {
        session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_URG]++;
        ARKIME_RULES_RUN_FIELD_SET(session, tcpflagsUrgField, (gpointer)(long)session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_URG]);
    }

    if (tcphdr->th_flags & TH_ECE) {
        session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_ECE]++;
        ARKIME_RULES_RUN_FIELD_SET(session, tcpflagsEceField, (gpointer)(long)session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_ECE]);
    }

    if (tcphdr->th_flags & TH_CWR) {
        session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_CWR]++;
        ARKIME_RULES_RUN_FIELD_SET(session, tcpflagsCwrField, (gpointer)(long)session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_CWR]);
    }

#if defined(__linux__)
    if (tcphdr->res1 & 0x01) {
#else
    if (tcphdr->th_x2 & 0x01) {
#endif
        session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_AE]++;
        ARKIME_RULES_RUN_FIELD_SET(session, tcpflagsAeField, (gpointer)(long)session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_AE]);
    }

    if (tcphdr->th_flags & TH_SYN) {
        if (tcphdr->th_flags & TH_ACK) {
            session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_SYN_ACK]++;
            ARKIME_RULES_RUN_FIELD_SET(session, tcpflagsSynAckField, (gpointer)(long)session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_SYN_ACK]);
            if (session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_SYN_ACK] == 1 && ARKIME_EVENT_HAS_LISTENERS(establishedEvent))
                arkime_event_fire(establishedEvent, session, NULL, 0);

            // The value a peer must ack to prove it received THIS side's ISN. Recorded per
            // direction so a forged syn-ack cannot supply both halves of the comparison.
            // Retransmits repeat the same ISN, so only record it once. A separate seen bit
            // tracks that, because seq+1 can legitimately be 0 (ISN 0xFFFFFFFF) and can't
            // itself signal "unset".
            if (!(session->tcpData.synAckSeen & (1 << packet->direction))) {
                session->tcpData.synAckSeq[packet->direction] = seq + 1;
                session->tcpData.synAckSeen |= (1 << packet->direction);

                // Linkage 1: this syn-ack acknowledges the syn we actually observed, so the
                // responder demonstrably received it. A fast open syn-ack also acks the
                // data that was on the syn, which is as far as tcpSeq has got.
                const int saOther = (packet->direction + 1) & 1;
                if ((session->tcpData.synSeen & (1 << saOther)) &&
                    (ntohl(tcphdr->th_ack) == session->tcpData.synISN[saOther] + 1 ||
                     ((session->synSet & (1 << saOther)) && ntohl(tcphdr->th_ack) == session->tcpData.tcpSeq[saOther])))
                    session->tcpData.synValidated |= (1 << saOther);
            }

            if (!session->haveTcpSession) {
#ifdef DEBUG_TCP
                LOG("syn-ack first");
#endif
                session->tcpData.tcpSeq[(packet->direction + 1) % 2] = ntohl(tcphdr->th_ack);
                session->tcpData.synSeq[1] = seq;
                // Record the client's initial seq (ISN) that this syn-ack acknowledges, so a
                // reordered/retransmitted original client SYN can be recognized as belonging to
                // this session instead of being mistaken for a port reuse.
                session->tcpData.synSeq[0] = ntohl(tcphdr->th_ack) - 1;
            }
        } else {
            session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_SYN]++;
            ARKIME_RULES_RUN_FIELD_SET(session, tcpflagsSynField, (gpointer)(long)session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_SYN]);
            if (!(session->tcpData.synSeen & (1 << packet->direction))) {
                session->tcpData.synISN[packet->direction] = seq;
                session->tcpData.synSeen |= (1 << packet->direction);
            }

            // Reordering catch: a syn-ack observed before this syn already reconstructed
            // synSeq[0] = its ack - 1. If this syn's ISN matches, that syn-ack acknowledged
            // it - validate now, since the syn-ack-time check ran before the syn was seen.
            const int synOther = (packet->direction + 1) & 1;
            if ((session->tcpData.synAckSeen & (1 << synOther)) &&
                seq == session->tcpData.synSeq[0])
                session->tcpData.synValidated |= (1 << packet->direction);

            if (session->tcpData.synTime == 0) {
                session->tcpData.synSeq[0] = seq;
                session->tcpData.srcISNCnt = 1;
                session->tcpData.synTime = (uint32_t)((packet->ts.tv_sec - session->firstPacket.tv_sec) * 1000 +
                                                      (packet->ts.tv_usec - session->firstPacket.tv_usec) / 1000 + 1);
                session->tcpData.ackTime = 0;
            }
        }

        session->haveTcpSession = 1;

        // SYNs from the client and SYN-ACKs from the server, so neither side can make the other's
        if (packet->direction == ((tcphdr->th_flags & TH_ACK) ? 1 : 0))
            ARKIME_EVENT_FIRE(synEvent, session,
                              ARKIME_EVENT_INT((tcphdr->th_flags & TH_ACK) ? 1 : 0),
                              ARKIME_EVENT_INT(ntohs(tcphdr->th_win)),
                              ARKIME_EVENT_BYTES((uint8_t *)tcphdr + 20, 4 * tcphdr->th_off - 20),
                              ARKIME_EVENT_BYTES(packet->pkt + packet->ipOffset + 20, packet->v6 ? 0 : packet->payloadOffset - packet->ipOffset - 20));

        // Only reset the initial SYN if we haven't set it before in each direction
        if ((session->synSet & (1 << packet->direction)) == 0) {
            session->tcpData.tcpSeq[packet->direction] = seq + 1;
            session->synSet |= (1 << packet->direction);
        }

        tcp_window_update(session, tcphdr, packet->direction);

        if (len > 0 && !session->stopTCP)
            return tcp_syn_data(session, packet, tcphdr, seq + 1, len);
        return 1;
    }

    if (tcphdr->th_flags & (TH_RST | TH_FIN)) {
        tcp_close_check(session, packet->direction, seq);
    }

    if (tcphdr->th_flags & TH_RST) {
        session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_RST]++;
        ARKIME_RULES_RUN_FIELD_SET(session, tcpflagsRstField, (gpointer)(long)session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_RST]);
        int64_t diff = tcp_sequence_diff(seq, session->tcpData.tcpSeq[packet->direction]);
        if (diff  <= 0) {
            if (diff == 0 && !session->closingQ) {
                arkime_session_mark_for_close(session);
            }
            return 1;
        }

        session->tcpData.tcpState[packet->direction] = ARKIME_TCP_STATE_FIN_ACK;
    }

    if (tcphdr->th_flags & TH_FIN) {
        session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_FIN]++;
        ARKIME_RULES_RUN_FIELD_SET(session, tcpflagsFinField, (gpointer)(long)session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_FIN]);
        session->tcpData.tcpState[packet->direction] = ARKIME_TCP_STATE_FIN;
    }

    if ((tcphdr->th_flags & (TH_FIN | TH_RST | TH_PUSH | TH_SYN | TH_ACK)) == TH_ACK) {
        session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_ACK]++;
        if (session->tcpFlagAckCnt[packet->direction] < 0xff) {
            session->tcpFlagAckCnt[packet->direction]++;
        }
        ARKIME_RULES_RUN_FIELD_SET(session, tcpflagsAckField, (gpointer)(long)session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_ACK]);
        if (session->tcpData.ackTime == 0) {
            session->tcpData.ackTime = (uint32_t)((packet->ts.tv_sec - session->firstPacket.tv_sec) * 1000 +
                                                  (packet->ts.tv_usec - session->firstPacket.tv_usec) / 1000 + 1);
        }
    }

    if (tcphdr->th_flags & TH_PUSH) {
        session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_PSH]++;
        ARKIME_RULES_RUN_FIELD_SET(session, tcpflagsPshField, (gpointer)(long)session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_PSH]);
    }

    // Synchronization check. Runs for any ack-bearing segment, not just a bare ack - a peer
    // may complete the handshake on a segment that also carries data, and a server that
    // speaks first makes the client's ack cover the syn-ack plus that data.
    //
    // Both tests are windows bounded by what we have actually seen each side send, which is
    // what makes them unforgeable off-path: the ack must land inside the peer's send space,
    // starting at its ISN+1 (RFC 6528 makes that unguessable) and reaching no further than
    // the last byte we saw it send. An unbounded ">=" would be satisfied by roughly half of
    // all random guesses, so the upper bound carries the security property.
    //
    // Fails closed - with no syn-ack observed from the other side, nothing is claimed.
    if ((tcphdr->th_flags & TH_ACK) && !(tcphdr->th_flags & (TH_SYN | TH_RST))) {
        const int otherDir = (packet->direction + 1) & 1;
        if (!(session->tcpData.synAckValidated & (1 << packet->direction)) &&
            (session->tcpData.synAckSeen & (1 << otherDir))) {
            const uint32_t ack = ntohl(tcphdr->th_ack);

            // synAckSeq[otherDir] <= ack <= tcpSeq[otherDir]
            const gboolean ackOK = tcp_sequence_diff(ack, session->tcpData.synAckSeq[otherDir]) <= 0 &&
                                   tcp_sequence_diff(ack, session->tcpData.tcpSeq[otherDir]) >= 0;

            // synISN[direction]+1 <= seq <= tcpSeq[direction], when a syn was observed.
            gboolean seqOK = TRUE;
            if (session->tcpData.synSeen & (1 << packet->direction)) {
                seqOK = tcp_sequence_diff(seq, session->tcpData.synISN[packet->direction] + 1) <= 0 &&
                        tcp_sequence_diff(seq, session->tcpData.tcpSeq[packet->direction]) >= 0;
            }

            if (ackOK && seqOK)
                session->tcpData.synAckValidated |= (1 << packet->direction);
        }
    }

    if (outOfWindow) {
        arkime_session_add_tag(session, "tcp-out-of-window");
        return 1;
    }

    if (session->stopTCP)
        return 1;

    // If we've seen SYN but no SYN_ACK and no tcpSeq set, then just assume we've missed the syn-ack
    if (session->haveTcpSession && session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_SYN_ACK] == 0 && session->tcpData.tcpSeq[packet->direction] == 0) {
        // A session started by tcp_sync_no_syn didn't see a syn either
        if (session->synSet)
            arkime_session_add_tag(session, "no-syn-ack");
        session->tcpData.tcpSeq[packet->direction] = seq;
    }

    ArkimeTcpDataHead_t *const tcpData = &session->tcpData;

    if (DLL_COUNT(td_, tcpData) > maxTcpOutOfOrderPackets) {
        tcp_session_free(session);
        arkime_session_add_tag(session, "incomplete-tcp");
        session->stopTCP = 1;
        return 1;
    }

    if (tcphdr->th_flags & (TH_ACK | TH_RST)) {
        int owhich = (packet->direction + 1) & 1;
        if (session->tcpData.tcpState[owhich] == ARKIME_TCP_STATE_FIN) {
            session->tcpData.tcpState[owhich] = ARKIME_TCP_STATE_FIN_ACK;
            if (session->tcpData.tcpState[packet->direction] == ARKIME_TCP_STATE_FIN_ACK) {

                if (!session->closingQ) {
                    arkime_session_mark_for_close(session);
                }
                return 1;
            }
        }
    }

    if (tcphdr->th_flags & TH_ACK) {
        if (session->haveTcpSession &&  // Seen a SYN
            (session->ackedUnseenSegment & (1 << packet->direction)) == 0 &&  // Haven't already tagged
            session->tcpData.tcpSeq[(packet->direction + 1) % 2] != 0 &&                  // The syn-ack isn't what is missing
            (tcp_sequence_diff(session->tcpData.tcpSeq[(packet->direction + 1) % 2], ntohl(tcphdr->th_ack)) > 1)) { // more than one byte missing

            static const char *tags[2] = {"acked-unseen-segment-src", "acked-unseen-segment-dst"};
            arkime_session_add_tag(session, tags[packet->direction]);
            session->ackedUnseenSegment |= (1 << packet->direction);
        }
    }

    // Empty packet, drop from tcp processing
    if (len <= 0 || tcphdr->th_flags & TH_RST)
        return 1;

    // This packet is before what we are processing
    int64_t diff = tcp_sequence_diff(session->tcpData.tcpSeq[packet->direction], seq + len);
    if (session->haveTcpSession && diff <= 0)
        return 1;

    ArkimeTcpData_t *ftd, *td = ARKIME_TYPE_ALLOC(ArkimeTcpData_t);
    const uint32_t ack = ntohl(tcphdr->th_ack);

    td->packet = packet;
    td->ack = ack;
    td->seq = seq;
    td->len = len;
    td->dataOffset = packet->payloadOffset + 4 * tcphdr->th_off;

#ifdef DEBUG_TCP
    LOG("dir: %u seq: %u ack: %u len: %d diff0: %" PRId64, packet->direction, seq, ack, len, diff);
#endif

    if (DLL_COUNT(td_, tcpData) == 0) {
        DLL_PUSH_TAIL(td_, tcpData, td);
    } else {
        uint32_t sortA, sortB;
        DLL_FOREACH_REVERSE(td_, tcpData, ftd) {
            if (packet->direction == ftd->packet->direction) {
                sortA = seq;
                sortB = ftd->seq;
            } else {
                sortA = seq;
                sortB = ftd->ack;
            }

            diff = tcp_sequence_diff(sortB, sortA);
            if (diff == 0) {
                if (packet->direction == ftd->packet->direction) {
                    if (td->len > ftd->len) {
                        DLL_ADD_AFTER(td_, tcpData, ftd, td);

                        DLL_REMOVE(td_, tcpData, ftd);
                        arkime_packet_free(ftd->packet);
                        ARKIME_TYPE_FREE(ArkimeTcpData_t, ftd);
                        ftd = td;
                    } else {
                        ARKIME_TYPE_FREE(ArkimeTcpData_t, td);
                        return 1;
                    }
                    break;
                } else if (tcp_sequence_diff(ack, ftd->seq) < 0) {
                    DLL_ADD_AFTER(td_, tcpData, ftd, td);
                    break;
                }
            } else if (diff > 0) {
                DLL_ADD_AFTER(td_, tcpData, ftd, td);
                break;
            }
        }

        if ((void *)ftd == (void *)tcpData) {
            DLL_PUSH_HEAD(td_, tcpData, td);
        }

        if (session->haveTcpSession && (session->outOfOrder & (1 << packet->direction)) == 0) {
            static const char *tags[2] = {"out-of-order-src", "out-of-order-dst"};
            arkime_session_add_tag(session, tags[packet->direction]);
            session->outOfOrder |= (1 << packet->direction);
        }
    }

    // Without a syn or syn-ack nothing drains, so only hold enough to catch a reordered handshake
    if (!session->haveTcpSession && DLL_COUNT(td_, tcpData) > maxTcpNoSynPackets) {
        tcp_sync_no_syn(session);
    }

    return 0;
}

/******************************************************************************/
SUPPRESS_ALIGNMENT
LOCAL void tcp_create_sessionid(uint8_t *sessionId, ArkimePacket_t *packet)
{
    const struct ip           *ip4 = (struct ip *)(packet->pkt + packet->ipOffset);
    const struct ip6_hdr      *ip6 = (struct ip6_hdr *)(packet->pkt + packet->ipOffset);
    const struct tcphdr       *tcphdr = (struct tcphdr *)(packet->pkt + packet->payloadOffset);

    if (packet->v6) {
        arkime_session_id6(sessionId, ip6->ip6_src.s6_addr, tcphdr->th_sport,
                           ip6->ip6_dst.s6_addr, tcphdr->th_dport,
                           packet->vlan, packet->vni);
    } else {
        arkime_session_id(sessionId, ip4->ip_src.s_addr, tcphdr->th_sport,
                          ip4->ip_dst.s_addr, tcphdr->th_dport, packet->vlan, packet->vni);
    }
}
/******************************************************************************/
SUPPRESS_ALIGNMENT
LOCAL int tcp_pre_process(ArkimeSession_t *session, ArkimePacket_t *const packet, int isNewSession)
{
    const struct ip           *ip4 = (struct ip *)(packet->pkt + packet->ipOffset);
    const struct ip6_hdr      *ip6 = (struct ip6_hdr *)(packet->pkt + packet->ipOffset);
    const struct tcphdr       *tcphdr = (struct tcphdr *)(packet->pkt + packet->payloadOffset);

    // If this is an old session that has RSTs/FINs and we get a syn, probably a port reuse, close old session.
    // But if the syn's seq matches the original client ISN we already know about, this is just the original
    // SYN arriving reordered (e.g. spread across capture interfaces/reader threads) or a retransmit - keep it
    // in the same session instead of splitting one flow into two.
    if (!isNewSession && (tcphdr->th_flags & TH_SYN) && ((tcphdr->th_flags & TH_ACK) == 0) &&
        ntohl(tcphdr->th_seq) != session->tcpData.synSeq[0]) {
        if (session->closeValidated) {
            return 1;
        }

        // A bare SYN with a different ISN is a distinct connection attempt, not a retransmit
        // (RFC 9293 3.4, RFC 6528). Counted only once we know the packet stays in this
        // session, so a split does not credit the flow being left behind.
        if (session->tcpData.srcISNCnt < 0xff)
            session->tcpData.srcISNCnt++;
    }

    if (isNewSession) {
        DLL_INIT(td_, &session->tcpData);

        /* if the syn-ack was captured first then the syn probably got dropped.*/
        if ((tcphdr->th_flags & TH_SYN) && (tcphdr->th_flags & TH_ACK)) {
            struct in6_addr tmp;
            tmp = session->addr1;
            session->addr1 = session->addr2;
            session->addr2 = tmp;
            session->port1 = ntohs(tcphdr->th_dport);
            session->port2 = ntohs(tcphdr->th_sport);
        } else {
            session->port1 = ntohs(tcphdr->th_sport);
            session->port2 = ntohs(tcphdr->th_dport);
        }
        if (arkime_http_is_arkime(session->ses_hash, session->sessionId)) {
            if (config.debug) {
                char buf[1000];
                LOG("Ignoring connection %s", arkime_session_id_string(session->sessionId, buf));
            }
            session->stopSPI = 1;
        }
        arkime_session_add_protocol(session, "tcp");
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
                         session->port1 == ntohs(tcphdr->th_sport) &&
                         session->port2 == ntohs(tcphdr->th_dport)) ? 0 : 1;

    // A first SYN-ACK made its sender the server, a SYN from that side before any from the
    // other means it was the client, so a forged SYN-ACK can't swap the sides
    if (packet->direction == 1 && (tcphdr->th_flags & (TH_SYN | TH_ACK)) == TH_SYN &&
        (session->tcpData.synAckSeen & 0x2) && !session->tcpData.synSeen) {
        arkime_session_flip_src_dst(session);
        packet->direction = 0;
    }
    session->tcp_flags |= tcphdr->th_flags;

    return 0;
}
/******************************************************************************/
LOCAL int tcp_process(ArkimeSession_t *session, ArkimePacket_t *const packet)
{
    int freePacket = tcp_packet_process(session, packet);
    if (ARKIME_PARSERS_HAS_NAMED_FUNC(tcp_raw_packet_func)) {
        arkime_parsers_call_named_func(tcp_raw_packet_func, session, NULL, 0, packet);
    }
    tcp_packet_finish(session);
    return freePacket;
}
/******************************************************************************/
void arkime_parser_init()
{
    establishedEvent = arkime_event_define("session.established", "");
    synEvent = arkime_event_define("tcp.syn", "synack:i,window:i,options:b,ip_options:b");
    maxTcpOutOfOrderPackets = arkime_config_int(NULL, "maxTcpOutOfOrderPackets", 256, 64, 10000);
    maxTcpNoSynPackets = maxTcpOutOfOrderPackets / 8;
    tcp_raw_packet_func = arkime_parsers_get_named_func("tcp_raw_packet");

    mProtocolTcp = arkime_mprotocol_register("tcp",
                                             ARKIME_MPROTOCOL_FLAG_COMMUNITYID | ARKIME_MPROTOCOL_FLAG_STREAMS_HIGH,
                                             tcp_create_sessionid,
                                             tcp_pre_process,
                                             tcp_process,
                                             tcp_session_free,
                                             tcp_mid_save,
                                             arkime_config_int(NULL, "tcpTimeout", 60 * 8, 10, 0xffff));

    arkime_mprotocol_set_timeouts(mProtocolTcp,
                                  arkime_config_int(NULL, "tcpSaveTimeout", 60 * 8, 10, 60 * 120),
                                  arkime_config_int(NULL, "tcpClosingTimeout", 5, 1, 255));

    tcpflagsSynField = arkime_field_by_exp("tcpflags.syn");
    tcpflagsSynAckField = arkime_field_by_exp("tcpflags.syn-ack");
    tcpflagsAckField = arkime_field_by_exp("tcpflags.ack");
    tcpflagsPshField = arkime_field_by_exp("tcpflags.psh");
    tcpflagsRstField = arkime_field_by_exp("tcpflags.rst");
    tcpflagsFinField = arkime_field_by_exp("tcpflags.fin");
    tcpflagsUrgField = arkime_field_by_exp("tcpflags.urg");
    tcpflagsEceField = arkime_field_by_exp("tcpflags.ece");
    tcpflagsCwrField = arkime_field_by_exp("tcpflags.cwr");
    tcpflagsAeField = arkime_field_by_exp("tcpflags.ae");
}
