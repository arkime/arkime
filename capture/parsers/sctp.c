/* sctp.c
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

#define SCTP_DATA_FLAG_E  0x01  /* End bit */
#define SCTP_DATA_FLAG_B  0x02  /* Beginning bit */
#define SCTP_DATA_FLAG_BE 0x03
#define SCTP_DATA_FLAG_U  0x04  /* Unordered bit */
#define SCTP_DATA_FLAG_I  0x08  /* Immediate SACK bit */

#define SCTP_DATA_FLAG_SEND_NOW(_f) (((_f) & (SCTP_DATA_FLAG_U)) || (((_f) & (SCTP_DATA_FLAG_BE)) == SCTP_DATA_FLAG_BE))

struct sctphdr {
    uint16_t sctp_sport;
    uint16_t sctp_dport;
    uint32_t sctp_verification_tag;
    uint32_t sctp_checksum;
} __attribute__((__packed__));

/******************************************************************************/
extern ArkimeConfig_t        config;

extern int                   mProtocolSctp;
LOCAL int                    sctp_raw_packet_func;
LOCAL int                    protoIdField;
LOCAL int                    maxSctpOutOfOrderPackets;
/******************************************************************************/
SUPPRESS_ALIGNMENT
LOCAL ArkimePacketRC sctp_packet_enqueue(ArkimePacketBatch_t *UNUSED(batch), ArkimePacket_t *const packet, const uint8_t *UNUSED(data), int UNUSED(len))
{
    uint8_t               sessionId[ARKIME_SESSIONID_LEN];
    const struct sctphdr *sctphdr = (struct sctphdr *)(packet->pkt + packet->payloadOffset);

    if (packet->payloadLen < (int)sizeof(struct sctphdr))
        return ARKIME_PACKET_CORRUPT;

    if (packet->v6) {
        const struct ip6_hdr *ip6 = (struct ip6_hdr *)(packet->pkt + packet->ipOffset);
        arkime_session_id6(sessionId, ip6->ip6_src.s6_addr, sctphdr->sctp_sport,
                           ip6->ip6_dst.s6_addr, sctphdr->sctp_dport,
                           packet->vlan, packet->vni);
    } else {
        const struct ip *ip4 = (struct ip *)(packet->pkt + packet->ipOffset);
        arkime_session_id(sessionId, ip4->ip_src.s_addr, sctphdr->sctp_sport,
                          ip4->ip_dst.s_addr, sctphdr->sctp_dport, packet->vlan, packet->vni);
    }
    packet->mProtocol = mProtocolSctp;
    packet->hash = arkime_session_hash(sessionId);
    return ARKIME_PACKET_DO_PROCESS;
}
/******************************************************************************/
SUPPRESS_ALIGNMENT
LOCAL void sctp_create_sessionid(uint8_t *sessionId, ArkimePacket_t *packet)
{
    const struct sctphdr    *sctphdr = (struct sctphdr *)(packet->pkt + packet->payloadOffset);

    if (packet->v6) {
        const struct ip6_hdr *ip6 = (struct ip6_hdr *)(packet->pkt + packet->ipOffset);
        arkime_session_id6(sessionId, ip6->ip6_src.s6_addr, sctphdr->sctp_sport,
                           ip6->ip6_dst.s6_addr, sctphdr->sctp_dport,
                           packet->vlan, packet->vni);
    } else {
        const struct ip *ip4 = (struct ip *)(packet->pkt + packet->ipOffset);
        arkime_session_id(sessionId, ip4->ip_src.s_addr, sctphdr->sctp_sport,
                          ip4->ip_dst.s_addr, sctphdr->sctp_dport, packet->vlan, packet->vni);
    }
}
/******************************************************************************/
SUPPRESS_ALIGNMENT
LOCAL int sctp_pre_process(ArkimeSession_t *session, ArkimePacket_t *const packet, int isNewSession)
{
    const struct ip        *ip4 = (struct ip *)(packet->pkt + packet->ipOffset);
    const struct ip6_hdr   *ip6 = (struct ip6_hdr *)(packet->pkt + packet->ipOffset);
    const struct sctphdr   *sctphdr = (struct sctphdr *)(packet->pkt + packet->payloadOffset);
    if (isNewSession) {
        session->port1 = ntohs(sctphdr->sctp_sport);
        session->port2 = ntohs(sctphdr->sctp_dport);
        arkime_session_add_protocol(session, "sctp");

        DLL_INIT(sd_, &session->sctpData);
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
                         session->port1 == ntohs(sctphdr->sctp_sport) &&
                         session->port2 == ntohs(sctphdr->sctp_dport)) ? 0 : 1;
    session->databytes[packet->direction] += (packet->payloadLen - sizeof(struct sctphdr));

    return 0;
}
/******************************************************************************/
// Idea from gopacket tcpassembly/assembly.go
LOCAL int64_t sctp_tsn_diff(int64_t a, int64_t b)
{
    if (a > 0xc0000000 && b < 0x40000000)
        return b + 0x100000000LL - a;

    if (b > 0xc0000000 && a < 0x40000000)
        return b - a - 0x100000000LL;

    return b - a;
}
/******************************************************************************/
/* Add to the list of data chunk we have sorted by tsn */
LOCAL void sctp_add_data(ArkimeSCTP_t *sctp, uint32_t tsn, int which, BSB *const cbsb, int chunkFlags, uint32_t protoId)
{
    int addBefore = 0;
    ArkimeSctpData_t *fsd = 0;
    DLL_FOREACH(sd_, sctp, fsd) {
        if (tsn == fsd->tsn && which == fsd->which) { // Already have this tsn
            return;
        }
        if (sctp_tsn_diff(tsn, fsd->tsn) > 0) {
            addBefore = 1;
            break;
        }
    }

    ArkimeSctpData_t *sd = ARKIME_TYPE_ALLOC0(ArkimeSctpData_t);
    sd->tsn = tsn;
    sd->which = which;
    sd->data = g_memdup(BSB_WORK_PTR(*cbsb), BSB_REMAINING(*cbsb));
    sd->len = BSB_REMAINING(*cbsb);
    sd->flags = chunkFlags;
    sd->protoId = protoId;

    if (addBefore) {
        DLL_ADD_BEFORE(sd_, sctp, fsd, sd);
    } else {
        DLL_PUSH_TAIL(sd_, sctp, sd);
    }

#ifdef DEBUG
    DLL_FOREACH(sd_, sctp, fsd) {
        printf(" tsn %u flags %x which: %d len %u\n", fsd->tsn, fsd->flags, fsd->which, fsd->len);
    }
#endif
}
/******************************************************************************/
// Limit the parser state one session can create
#define SCTP_MAX_STREAMS 1024

LOCAL ArkimeSctpStream_t *sctp_get_stream(ArkimeSession_t *session, uint16_t id)
{
    if (!session->sctpData.streams)
        session->sctpData.streams = g_ptr_array_new();

    GPtrArray *streams = session->sctpData.streams;
    for (guint i = 0; i < streams->len; i++) {
        ArkimeSctpStream_t *stream = g_ptr_array_index(streams, i);
        if (stream->id == id)
            return stream;
    }

    if (streams->len >= SCTP_MAX_STREAMS)
        return NULL;

    ArkimeSctpStream_t *stream = ARKIME_TYPE_ALLOC0(ArkimeSctpStream_t);
    stream->id = id;
    g_ptr_array_add(streams, stream);
    return stream;
}
/******************************************************************************/
/* Exchange the session's parsers with the stream's, call again to put them back */
LOCAL void sctp_swap_parsers(ArkimeSession_t *session, ArkimeSctpStream_t *stream)
{
    ArkimeParserInfo_t *parserInfo = session->parserInfo;
    const uint8_t       parserLen = session->parserLen;
    const uint8_t       parserNum = session->parserNum;

    session->parserInfo = stream->parserInfo;
    session->parserLen = stream->parserLen;
    session->parserNum = stream->parserNum;

    stream->parserInfo = parserInfo;
    stream->parserLen = parserLen;
    stream->parserNum = parserNum;
}
/******************************************************************************/
LOCAL void sctp_save_streams(ArkimeSession_t *session, int final)
{
    GPtrArray *streams = session->sctpData.streams;

    for (guint s = 0; streams && s < streams->len; s++) {
        ArkimeSctpStream_t *stream = g_ptr_array_index(streams, s);
        sctp_swap_parsers(session, stream);
        for (int i = 0; i < session->parserNum; i++) {
            if (session->parserInfo[i].parserSaveFunc)
                session->parserInfo[i].parserSaveFunc(session, session->parserInfo[i].uw, final);
        }
        sctp_swap_parsers(session, stream);
    }
}
/******************************************************************************/
/* Send the data to the session's parsers and then to the stream's */
LOCAL void sctp_send_data(ArkimeSession_t *const session, const uint8_t *data, int len, uint32_t protoId, int which)
{
    int dir = ARKIME_WHICH_GET_DIR(which);
    if (session->firstBytesLen[dir] == 0) {
        session->firstBytesLen[dir] = MIN(8, len);
        memcpy(session->firstBytes[dir], data, session->firstBytesLen[dir]);
    }
    arkime_field_int_add(protoIdField, session, (int)protoId);

    // Parsers get just the direction, they use it to index [2] arrays
    arkime_packet_process_data(session, data, len, dir);

    ArkimeSctpStream_t *stream = sctp_get_stream(session, ARKIME_WHICH_GET_ID(which));
    if (!stream) {
        arkime_session_add_tag(session, "sctp:too-many-streams");
        return;
    }

    sctp_swap_parsers(session, stream);
    if ((stream->classified & (1 << dir)) == 0) {
        stream->classified |= (1 << dir);
        arkime_parsers_classify_sctp(session, protoId, data, len, dir);
    }
    arkime_packet_process_data(session, data, len, dir);
    sctp_swap_parsers(session, stream);
}

/******************************************************************************/
/* See if we can reassemble any data */
LOCAL void sctp_maybe_send(ArkimeSession_t *const session, int which)
{
    int               dir = ARKIME_WHICH_GET_DIR(which);
    ArkimeSctpData_t *sd;

    /* Advance the expected tsn past queued chunks that are now contiguous,
     * so chunks that arrived out of order are counted as received */
    DLL_FOREACH(sd_, &session->sctpData, sd) {
        if (ARKIME_WHICH_GET_DIR(sd->which) != dir)
            continue;
        if (sd->tsn == session->sctpData.tsn[dir]) {
            session->sctpData.tsn[dir]++;
        } else if (sctp_tsn_diff(session->sctpData.tsn[dir], sd->tsn) > 0) {
            break; // Gap before this chunk, can't advance further
        }
    }

    /* Deliver as many complete in-order messages as possible */
    while (1) {
        ArkimeSctpData_t *fsd = 0;
        int               totalsize = 0;
        int               state = 0;

        DLL_FOREACH(sd_, &session->sctpData, sd) {
            if (ARKIME_WHICH_GET_DIR(sd->which) != dir)
                continue;

            // Stop if the expected tsn hasn't passed this chunk yet - earlier chunks are missing
            if (sctp_tsn_diff(sd->tsn, session->sctpData.tsn[dir]) <= 0)
                return;

            if (state == 0) { // Looking for start
                if (!(sd->flags & SCTP_DATA_FLAG_B))
                    return;
                fsd = sd;
                totalsize = sd->len;
                state = 1;
            } else { // Have start, looking for end on the same stream
                // Fragments of messages on other streams may interleave TSN-wise
                if (sd->which != fsd->which)
                    continue;
                totalsize += sd->len;
            }
            if (sd->flags & SCTP_DATA_FLAG_E) {
                state = 2;
                break;
            }
        }

        // No complete message at the head of the queue
        if (state != 2)
            return;

        uint8_t *data = ARKIME_SIZE_ALLOC("sctp data", totalsize);
        int     off = 0;
        uint32_t protoId = fsd->protoId;
        int      fwhich = fsd->which;
        sd = fsd;

        ArkimeSctpData_t *tmpsd;
        DLL_FOREACH_REMOVABLE_START(sd_, &session->sctpData, sd, tmpsd) {
            // Only chunks of this message's direction+stream
            if (sd->which != fwhich) {
                continue;
            }
            memcpy(data + off, sd->data, sd->len);
            off += sd->len;
            DLL_REMOVE(sd_, &session->sctpData, sd);
            ARKIME_SIZE_FREE("sctp data", sd->data);
            if (sd->flags & SCTP_DATA_FLAG_E) {
                ARKIME_TYPE_FREE(ArkimeSctpData_t, sd);
                break;
            }
            ARKIME_TYPE_FREE(ArkimeSctpData_t, sd);
        }
        sctp_send_data(session, data, totalsize, protoId, fwhich);
        ARKIME_SIZE_FREE("sctp data", data);
    }
}
/******************************************************************************/
// A packet must carry the tag the other side chose once it is known. INIT carries 0,
// ABORT and SHUTDOWN COMPLETE with the T bit carry the sender's own tag. During a restart
// the INIT ACK carries the tag from the restart INIT, and the COOKIE ECHO the INIT ACK's.
LOCAL gboolean sctp_vtag_ok(const ArkimeSession_t *session, int dir, uint32_t vtag, const uint8_t *chunk, int chunkLen)
{
    const ArkimeSCTP_t *sctp = &session->sctpData;

    if (chunkLen >= 4 && chunk[0] == 1)
        return vtag == 0;

    if (chunkLen >= 4 && chunk[0] == 2 && sctp->pendingInitTag != 0 && dir != sctp->pendingDir && vtag == sctp->pendingInitTag)
        return TRUE;

    if (chunkLen >= 4 && chunk[0] == 10 && sctp->pendingPeerTag != 0 && dir == sctp->pendingDir && vtag == sctp->pendingPeerTag)
        return TRUE;

    const uint32_t expected = session->sctpData.initTag[dir ^ 1];
    if (expected == 0 || vtag == expected)
        return TRUE;

    if (chunkLen >= 4 && (chunk[0] == 6 || chunk[0] == 14) && (chunk[1] & 0x01)) {
        const uint32_t own = session->sctpData.initTag[dir];
        return own == 0 || vtag == own;
    }

    return FALSE;
}
/******************************************************************************/
SUPPRESS_ALIGNMENT
LOCAL int sctp_packet_process(ArkimeSession_t *const session, ArkimePacket_t *const packet)
{
    if (packet->payloadLen < (int)sizeof(struct sctphdr))
        return 1;

    if (session->stopTCP)
        return 1;

    const struct sctphdr *sctphdr = (struct sctphdr *)(packet->pkt + packet->payloadOffset);
    const uint8_t *chunks = packet->pkt + packet->payloadOffset + sizeof(struct sctphdr);
    const int chunksLen = packet->payloadLen - sizeof(struct sctphdr);

    const uint32_t vtag = ntohl(sctphdr->sctp_verification_tag);
    if (!sctp_vtag_ok(session, packet->direction, vtag, chunks, chunksLen)) {
        arkime_session_add_tag(session, "sctp:bad-vtag");
        return 1;
    }

    BSB bsb;
    BSB_INIT(bsb, chunks, chunksLen);

    //LOG("SCTP: len %d dir %d", packet->payloadLen, packet->direction);
    while (BSB_REMAINING(bsb) >= 4) {
        int chunkType = 0, chunkFlags = 0, chunkLen = 0;
        BSB_IMPORT_u08(bsb, chunkType);
        BSB_IMPORT_u08(bsb, chunkFlags);
        BSB_IMPORT_u16(bsb, chunkLen);

        if (chunkLen < 4) {
            return 1;
        }

        int dataLen = chunkLen - 4;

        BSB cbsb;
        BSB_IMPORT_bsb(bsb, cbsb, dataLen);
        // SCTP chunks are padded to 4-byte boundaries
        int padding = (4 - (dataLen & 3)) & 3;
        BSB_IMPORT_skip(bsb, padding);

        if (BSB_IS_ERROR(bsb) || BSB_IS_ERROR(cbsb)) {
            return 1;
        }

        switch (chunkType) {
        case 0: { // DATA
            // DATA chunk
            uint32_t tsn = 0;
            uint16_t streamId = 0;
            uint32_t payloadProtoId = 0;

            BSB_IMPORT_u32(cbsb, tsn);
            BSB_IMPORT_u16(cbsb, streamId);
            BSB_IMPORT_skip(cbsb, 2); // streamSeq
            BSB_IMPORT_u32(cbsb, payloadProtoId);

            if (BSB_IS_ERROR(cbsb))
                break;

            int which = ARKIME_WHICH_SET_ID(packet->direction, streamId);

            // Only reset the initial TSN if we haven't set it before in each direction
            if ((session->synSet & (1 << packet->direction)) == 0) {
                session->sctpData.tsn[packet->direction] = tsn;
                session->synSet |= (1 << packet->direction);
            }

            if (tsn == session->sctpData.tsn[packet->direction]) {
                session->sctpData.tsn[packet->direction]++;

                if (SCTP_DATA_FLAG_SEND_NOW(chunkFlags)) {
                    sctp_send_data(session, BSB_WORK_PTR(cbsb), BSB_REMAINING(cbsb), payloadProtoId, which);
                } else {
                    if (DLL_COUNT(sd_, &session->sctpData) > maxSctpOutOfOrderPackets) {
                        arkime_session_add_tag(session, "incomplete-sctp");
                        session->stopTCP = 1;
                        return 1;
                    }
                    sctp_add_data(&session->sctpData, tsn, which, &cbsb, chunkFlags, payloadProtoId);
                }

                sctp_maybe_send(session, which);
            } else if (sctp_tsn_diff(tsn, session->sctpData.tsn[packet->direction]) > 0)  {
                // ALW duplicate tsn drop
            } else {
                if (DLL_COUNT(sd_, &session->sctpData) > maxSctpOutOfOrderPackets) {
                    arkime_session_add_tag(session, "incomplete-sctp");
                    session->stopTCP = 1;
                    return 1;
                }
                sctp_add_data(&session->sctpData, tsn, which, &cbsb, chunkFlags, payloadProtoId);
                sctp_maybe_send(session, which);
            }
            break;

        }
        case 1: { // INIT
            uint32_t initTag = 0;
            uint32_t tsn = 0;
            BSB_IMPORT_u32(cbsb, initTag);
            BSB_IMPORT_skip(cbsb, 8); // a_rwnd, numOutStreams, numInStreams
            BSB_IMPORT_u32(cbsb, tsn);

            if (BSB_IS_ERROR(cbsb))
                return 1;

            // Anyone can send an INIT, it carries no tag. Once both tags are known a new one is
            // a restart. The other side answers any INIT with an INIT ACK, even a spoofed one,
            // so the new tags are only used once the restarting side sends a COOKIE ECHO with
            // the INIT ACK's tag, which an off path spoofer never sees.
            if (session->sctpData.initTag[0] != 0 && session->sctpData.initTag[1] != 0 &&
                initTag != session->sctpData.initTag[packet->direction]) {
                session->sctpData.pendingInitTag = initTag;
                session->sctpData.pendingPeerTag = 0;
                session->sctpData.pendingTsn[packet->direction] = tsn;
                session->sctpData.pendingDir = packet->direction;
                return 1;
            }

            session->sctpData.tsn[packet->direction] = tsn;
            session->synSet |= (1 << packet->direction);
            session->sctpData.initTag[packet->direction] = initTag;

            // INIT is never bundled with other chunks, so don't use any after it
            return 1;
        }
        case 2: { // INIT ACK
            uint32_t initTag = 0;
            uint32_t tsn = 0;
            BSB_IMPORT_u32(cbsb, initTag);
            BSB_IMPORT_skip(cbsb, 8); // a_rwnd, numOutStreams, numInStreams
            BSB_IMPORT_u32(cbsb, tsn);

            if (BSB_IS_ERROR(cbsb))
                break;

            /*
            if (session->sctpData.initTag != 0 && session->sctpData.initTag != initTag) {
                LOG("INIT ACK: initTag mismatch: %u != %u", session->sctpData.initTag, initTag);
                break;
            } */

            // The answer to a restart INIT, only remembered until the COOKIE ECHO
            if (session->sctpData.pendingInitTag != 0 && packet->direction != session->sctpData.pendingDir &&
                vtag == session->sctpData.pendingInitTag) {
                session->sctpData.pendingPeerTag = initTag;
                session->sctpData.pendingTsn[packet->direction] = tsn;
                break;
            }

            session->sctpData.initTag[packet->direction] = initTag;
            session->sctpData.tsn[packet->direction] = tsn;
            session->synSet |= (1 << packet->direction);
            break;
        }
        case 3: { // SACK
            // TODO - track it
            break;
        }
        case 7: { // SHUTDOWN
            break;
        }
        case 8: { // SHUTDOWN ACK
            break;
        }
        case 9: { // SHUTDOWN COMPLETE
            arkime_session_mark_for_close(session);
            break;
        }
        case 10: { // COOKIE ECHO
            // The restarting side used the tag from the INIT ACK, so the restart is real.
            // Switch now, DATA can be bundled after it.
            ArkimeSCTP_t *sctp = &session->sctpData;
            if (sctp->pendingPeerTag != 0 && packet->direction == sctp->pendingDir && vtag == sctp->pendingPeerTag) {
                const int dir = sctp->pendingDir;
                sctp->initTag[dir] = sctp->pendingInitTag;
                sctp->initTag[dir ^ 1] = sctp->pendingPeerTag;
                sctp->tsn[0] = sctp->pendingTsn[0];
                sctp->tsn[1] = sctp->pendingTsn[1];
                session->synSet |= 3;
                sctp->pendingInitTag = 0;
                sctp->pendingPeerTag = 0;
            }
            break;
        }
        case 11: { // COOKIE ACK
            break;
        }
        } /* switch */
    }

    return 1;
}
/******************************************************************************/
LOCAL int sctp_process(ArkimeSession_t *session, ArkimePacket_t *const packet)
{
    int freePacket = sctp_packet_process(session, packet);
    if (ARKIME_PARSERS_HAS_NAMED_FUNC(sctp_raw_packet_func)) {
        arkime_parsers_call_named_func(sctp_raw_packet_func, session, NULL, 0, packet);
    }
    return freePacket;
}
/******************************************************************************/
LOCAL void sctp_session_free(ArkimeSession_t *session)
{
    ArkimeSctpData_t *sd = 0;
    while (DLL_POP_HEAD(sd_, &session->sctpData, sd)) {
        ARKIME_SIZE_FREE("sctp data", sd->data);
        ARKIME_TYPE_FREE(ArkimeSctpData_t, sd);
    }

    GPtrArray *streams = session->sctpData.streams;
    if (!streams)
        return;

    // The final save of the session's own parsers is right after this
    sctp_save_streams(session, TRUE);

    for (guint s = 0; s < streams->len; s++) {
        ArkimeSctpStream_t *stream = g_ptr_array_index(streams, s);
        for (int i = 0; i < stream->parserNum; i++) {
            if (stream->parserInfo[i].parserFreeFunc)
                stream->parserInfo[i].parserFreeFunc(session, stream->parserInfo[i].uw);
        }
        if (stream->parserInfo)
            ARKIME_SIZE_FREE("parserInfo", stream->parserInfo);
        ARKIME_TYPE_FREE(ArkimeSctpStream_t, stream);
    }
    g_ptr_array_free(streams, TRUE);
    session->sctpData.streams = NULL;
}
/******************************************************************************/
/* The midSave callback is after the record is written, this is before */
LOCAL uint32_t sctp_pre_save(ArkimeSession_t *session, const uint8_t *UNUSED(data), int final, void *UNUSED(uw))
{
    if (!final && session->mProtocol == mProtocolSctp)
        sctp_save_streams(session, FALSE);
    return 0;
}
/******************************************************************************/
void arkime_parser_init()
{
    arkime_parsers_add_named_func("arkime_session_pre_save", sctp_pre_save);
    sctp_raw_packet_func = arkime_parsers_get_named_func("sctp_raw_packet");
    maxSctpOutOfOrderPackets = arkime_config_int(NULL, "maxSctpOutOfOrderPackets", 256, 64, 10000);

    arkime_packet_set_ip_cb(IPPROTO_SCTP, sctp_packet_enqueue);
    mProtocolSctp = arkime_mprotocol_register("sctp",
                                              ARKIME_MPROTOCOL_FLAG_COMMUNITYID | ARKIME_MPROTOCOL_FLAG_STREAMS_MED,
                                              sctp_create_sessionid,
                                              sctp_pre_process,
                                              sctp_process,
                                              sctp_session_free,
                                              NULL,
                                              arkime_config_int(NULL, "sctpTimeout", 60, 10, 0xffff));

    protoIdField = arkime_field_define("sctp", "integer",
                                       "sctp.protoId", "Proto Id", "sctp.protoId",
                                       "SCTP protocol id",
                                       ARKIME_FIELD_TYPE_INT_GHASH,       0,
                                       (char *)NULL);
}
