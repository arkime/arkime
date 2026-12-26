/******************************************************************************/
/* session.c  -- Session functions
 *
 * Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <arpa/inet.h>
#include <sys/socket.h>
#include "arkimeconfig.h"
#include "arkime.h"
#include "siphash.h"

/******************************************************************************/
extern ArkimeConfig_t        config;
extern uint32_t              pluginsCbs;
extern int                   mProtocolCnt;
extern ArkimeProtocol_t      mProtocols[ARKIME_MPROTOCOL_MAX];

/******************************************************************************/

LOCAL int                   protocolField;
LOCAL int                   confirmedField;
LOCAL int                   encryptedField;
LOCAL int                   kexField;
LOCAL int                   kexOfferField;
extern uint64_t             hashKey[2];

#if ARKIME_SESSION_HASH == ARKIME_SESSION_HASH_CTRL_PROBE
#define PROBE_EMPTY   0x80
#define PROBE_DELETED 0xFF
typedef struct {
    uint8_t *ctrl;
    ArkimeSession_t **sessions;
    uint32_t count;
    uint32_t mask;
    uint32_t size;
} ArkimeSessionHash_t;
#elif ARKIME_SESSION_HASH == ARKIME_SESSION_HASH_SLL
typedef struct {
    ArkimeSession_t **sessions;
    uint32_t count;
    uint32_t mask;
    uint32_t size;
} ArkimeSessionHash_t;
#elif ARKIME_SESSION_HASH == ARKIME_SESSION_HASH_DLL
typedef struct {
    ArkimeSessionHead_t *buckets;
    uint32_t count;
    uint32_t mask;
    uint32_t size;
} ArkimeSessionHash_t;
#endif

typedef struct arkimesescmd {
    struct arkimesescmd *cmd_next, *cmd_prev;

    ArkimeSession_t *session;
    ArkimeSesCmd     cmd;
    gpointer         uw1;
    gpointer         uw2;
    ArkimeCmd_func   func;
} ArkimeSesCmd_t;

typedef struct {
    struct arkimesescmd *cmd_next, *cmd_prev;
    int                  cmd_count;
    ARKIME_LOCK_EXTERN(lock);
} ArkimeSesCmdHead_t;

LOCAL char                 stoppedFilename[PATH_MAX];
LOCAL gboolean             stoppedOldLoaded;

typedef struct {
    ArkimeSesCmdHead_t    sessionCmds;
    ArkimeSessionHead_t   closingQ[ARKIME_MPROTOCOL_MAX];
    ArkimeSessionHead_t   sessionsQ[ARKIME_MPROTOCOL_MAX];
    ArkimeSessionHead_t   saveQ[ARKIME_MPROTOCOL_MAX];
    ArkimeSessionHash_t   sessions[ARKIME_MPROTOCOL_MAX];
    int needSave;
    struct {
        GHashTable  *old[ARKIME_MPROTOCOL_MAX];
        GHashTable  *new[ARKIME_MPROTOCOL_MAX];
        ARKIME_LOCK_EXTERN(lock);
    } stoppedSessions;
} ARKIME_CACHE_ALIGN SessionThreadData_t;

LOCAL SessionThreadData_t sessionThreadData[ARKIME_MAX_PACKET_THREADS];

ArkimeSessionIdTracking sessionIdTracking = ARKIME_TRACKING_NONE;
GHashTable *collapseTable;

LOCAL int arkime_session_pre_save_func;
LOCAL int sessionCloseEvent;
int       arkimeSessionNewEvent;

void arkime_session_save(ArkimeSession_t *session);
/******************************************************************************/
// The 3 bytes of the session id that tell apart networks that use the same addresses,
// the vlan or vni when sessionIdTracking says so, otherwise 0. The drop keys use them too.
void arkime_session_id_tracking(uint8_t *out, uint16_t vlan, uint32_t vni)
{
    switch (sessionIdTracking) {
    case ARKIME_TRACKING_NONE:
        out[0] = out[1] = out[2] = 0;
        break;
    case ARKIME_TRACKING_VLAN:
        out[0] = 0;
        if (collapseTable) {
            uint16_t value = GPOINTER_TO_UINT(g_hash_table_lookup(collapseTable, GINT_TO_POINTER(vlan)));
            if (value) {
                value--;
                out[1] = value & 0xff;
                out[2] = (value >> 8) & 0xff;
                break;
            }
        }
        out[1] = vlan & 0xff;
        out[2] = (vlan >> 8) & 0xff;
        break;
    case ARKIME_TRACKING_VNI:
        if (collapseTable) {
            uint32_t value = GPOINTER_TO_UINT(g_hash_table_lookup(collapseTable, GINT_TO_POINTER(vni)));
            if (value) {
                value--;
                out[0] = value & 0xff;
                out[1] = (value >> 8) & 0xff;
                out[2] = (value >> 16) & 0xff;
                break;
            }
        }
        out[0] = vni & 0xff;
        out[1] = (vni >> 8) & 0xff;
        out[2] = (vni >> 16) & 0xff;
        break;
    } /* switch */
}
/******************************************************************************/
// Called by whoever needs sessionIdTracking first, arkime_packet_init sets up the drops before
// arkime_session_init runs
void arkime_session_id_tracking_init()
{
    LOCAL gboolean done;
    if (done)
        return;
    done = TRUE;

    char *str = arkime_config_str(NULL, "sessionIdTracking", "none");
    if (strcmp(str, "none") == 0) {
        sessionIdTracking = ARKIME_TRACKING_NONE;
    } else if (strcmp(str, "vlan") == 0) {
        sessionIdTracking = ARKIME_TRACKING_VLAN;
    } else if (strcmp(str, "vni") == 0) {
        sessionIdTracking = ARKIME_TRACKING_VNI;
    } else {
        CONFIGEXIT("sessionIdTracking must be none, vlan or vni not '%s'", str);
    }
    g_free(str);
}
/******************************************************************************/
#if defined(FUZZLOCH) && !defined(SFUZZLOCH)
// If FUZZLOCH mode we just use a unique sessionid for each input
extern uint64_t fuzzloch_sessionid;
void arkime_session_id(uint8_t *buf, uint32_t UNUSED(addr1), uint16_t UNUSED(port1), uint32_t UNUSED(addr2), uint16_t UNUSED(port2), uint16_t UNUSED(vlan), uint32_t UNUSED(vni))
{
    buf[0] = ARKIME_SESSIONID4_LEN;
    memcpy(buf + 1, &fuzzloch_sessionid, sizeof(fuzzloch_sessionid));
    memset(buf + 1 + sizeof(fuzzloch_sessionid), 0, ARKIME_SESSIONID4_LEN - 1 - sizeof(fuzzloch_sessionid));
}
void arkime_session_id6(uint8_t *buf, const uint8_t UNUSED(*addr1), uint16_t UNUSED(port1), const uint8_t UNUSED(*addr2), uint16_t UNUSED(port2), uint16_t UNUSED(vlan), uint32_t UNUSED(vni))
{
    buf[0] = ARKIME_SESSIONID6_LEN;
    memcpy(buf + 1, &fuzzloch_sessionid, sizeof(fuzzloch_sessionid));
    memset(buf + 1 + sizeof(fuzzloch_sessionid), 0, ARKIME_SESSIONID6_LEN - 1 - sizeof(fuzzloch_sessionid));
}
#else
/******************************************************************************/
void arkime_session_id(uint8_t *buf, uint32_t addr1, uint16_t port1, uint32_t addr2, uint16_t port2, uint16_t vlan, uint32_t vni)
{
    // Layout: [len:1][vlan/vni:3][addr1:4][addr2:4][port1:2][port2:2] = 16 bytes
    // This layout ensures 4-byte values are aligned at offsets 4 and 8
    buf[0] = ARKIME_SESSIONID4_LEN;

    // Write vlan/vni at bytes 1-3 (unaligned, but only 3 bytes)
    arkime_session_id_tracking(buf + 1, vlan, vni);

    // Write addresses and ports at aligned offsets
    if (addr1 < addr2) {
        *(uint32_t *)(buf + 4) = addr1;
        *(uint32_t *)(buf + 8) = addr2;
        *(uint16_t *)(buf + 12) = port1;
        *(uint16_t *)(buf + 14) = port2;
    } else if (addr1 > addr2) {
        *(uint32_t *)(buf + 4) = addr2;
        *(uint32_t *)(buf + 8) = addr1;
        *(uint16_t *)(buf + 12) = port2;
        *(uint16_t *)(buf + 14) = port1;
    } else if (ntohs(port1) < ntohs(port2)) {
        *(uint32_t *)(buf + 4) = addr1;
        *(uint32_t *)(buf + 8) = addr2;
        *(uint16_t *)(buf + 12) = port1;
        *(uint16_t *)(buf + 14) = port2;
    } else {
        *(uint32_t *)(buf + 4) = addr2;
        *(uint32_t *)(buf + 8) = addr1;
        *(uint16_t *)(buf + 12) = port2;
        *(uint16_t *)(buf + 14) = port1;
    }
}
/******************************************************************************/
void arkime_session_id6(uint8_t *buf, const uint8_t *addr1, uint16_t port1, const uint8_t *addr2, uint16_t port2, uint16_t vlan, uint32_t vni)
{
    // Layout: [len:1][vlan/vni:3][addr1:16][addr2:16][port1:2][port2:2] = 40 bytes
    // This layout ensures addresses start at offset 4 (aligned) and ports at 36/38 (aligned)
    buf[0] = ARKIME_SESSIONID6_LEN;

    // Write vlan/vni at bytes 1-3 (unaligned, but only 3 bytes)
    arkime_session_id_tracking(buf + 1, vlan, vni);

    // Write addresses and ports at aligned offsets
    int cmp = memcmp(addr1, addr2, 16);
    if (cmp < 0) {
        memcpy(buf + 4, addr1, 16);
        memcpy(buf + 20, addr2, 16);
        *(uint16_t *)(buf + 36) = port1;
        *(uint16_t *)(buf + 38) = port2;
    } else if (cmp > 0) {
        memcpy(buf + 4, addr2, 16);
        memcpy(buf + 20, addr1, 16);
        *(uint16_t *)(buf + 36) = port2;
        *(uint16_t *)(buf + 38) = port1;
    } else if (ntohs(port1) < ntohs(port2)) {
        memcpy(buf + 4, addr1, 16);
        memcpy(buf + 20, addr2, 16);
        *(uint16_t *)(buf + 36) = port1;
        *(uint16_t *)(buf + 38) = port2;
    } else {
        memcpy(buf + 4, addr2, 16);
        memcpy(buf + 20, addr1, 16);
        *(uint16_t *)(buf + 36) = port2;
        *(uint16_t *)(buf + 38) = port1;
    }
}
#endif
/******************************************************************************/
/* Session id for the ethernet only protocols, one session per talker pair.
 * nbytes is 12 for the src/dst MACs, 14 to also include the ethertype. Copies
 * what is actually captured and zero fills the rest, so a short packet gives a
 * degenerate id instead of reading past the packet. Protocols that treat a
 * short packet as corrupt still need their own check before calling this.
 */
void arkime_session_id_ether(uint8_t *sessionId, const ArkimePacket_t *packet, int nbytes)
{
    int avail = (int)packet->pktlen - (int)packet->etherOffset;

    if (avail < 0)
        avail = 0;
    else if (avail > nbytes)
        avail = nbytes;

    sessionId[0] = 16;
    memcpy(sessionId + 1, packet->pkt + packet->etherOffset, avail);
    memset(sessionId + 1 + avail, 0, 15 - avail);
}
/******************************************************************************/
char *arkime_session_id_string(const uint8_t *sessionId, char *buf)
{
    // ALW: Rewrite to make pretty
    return arkime_sprint_hex_string(buf, sessionId, sessionId[0]);
}
/******************************************************************************/
char *arkime_session_pretty_string(ArkimeSession_t *session, char *buf, int len)
{
    BSB bsb;
    BSB_INIT(bsb, buf, len);

    if (ARKIME_SESSION_IS_v4(session)) {
        BSB_EXPORT_ip4tostr(bsb, ARKIME_V6_TO_V4(session->addr1));
        BSB_EXPORT_sprintf(bsb, ":%u", session->port1);
        BSB_EXPORT_cstr(bsb, " => ");
        BSB_EXPORT_ip4tostr(bsb, ARKIME_V6_TO_V4(session->addr2));
        BSB_EXPORT_sprintf(bsb, ":%u", session->port2);
    } else {
        BSB_EXPORT_inet_ntop(bsb, AF_INET6, &session->addr1);
        BSB_EXPORT_sprintf(bsb, ".%u", session->port1);
        BSB_EXPORT_cstr(bsb, " => ");
        BSB_EXPORT_inet_ntop(bsb, AF_INET6, &session->addr2);
        BSB_EXPORT_sprintf(bsb, ".%u", session->port2);
    }
    return buf;
}

/******************************************************************************/
/* Keyed SipHash-1-3, so traffic can't be crafted to pile into one packet thread
 * and bucket.
 */
uint32_t arkime_session_hash(const void *key)
{
    return (uint32_t)arkime_siphash(hashKey, key, ((const uint8_t *)key)[0]);
}

/******************************************************************************/
LOCAL gboolean arkime_session_equal(const uint8_t *a, const uint8_t *b)
{
    if (a[0] != b[0])
        return FALSE;

    return memcmp(a, b, a[0]) == 0;
}
/******************************************************************************/
void arkime_session_add_cmd(ArkimeSession_t *session, ArkimeSesCmd sesCmd, gpointer uw1, gpointer uw2, ArkimeCmd_func func)
{
    ArkimeSesCmd_t *cmd = ARKIME_TYPE_ALLOC(ArkimeSesCmd_t);
    cmd->cmd = sesCmd;
    cmd->session = session;
    cmd->uw1 = uw1;
    cmd->uw2 = uw2;
    cmd->func = func;
    ARKIME_LOCK(sessionThreadData[session->thread].sessionCmds.lock);
    DLL_PUSH_TAIL(cmd_, &sessionThreadData[session->thread].sessionCmds, cmd);
    arkime_packet_thread_wake(session->thread);
    ARKIME_UNLOCK(sessionThreadData[session->thread].sessionCmds.lock);
}
/******************************************************************************/
void arkime_session_add_cmd_thread(int thread, gpointer uw1, gpointer uw2, ArkimeCmd_func func)
{
    ArkimeSesCmd_t *cmd = ARKIME_TYPE_ALLOC(ArkimeSesCmd_t);
    cmd->cmd = ARKIME_SES_CMD_FUNC;
    cmd->session = NULL;
    cmd->uw1 = uw1;
    cmd->uw2 = uw2;
    cmd->func = func;

    ARKIME_LOCK(sessionThreadData[thread].sessionCmds.lock);
    DLL_PUSH_TAIL(cmd_, &sessionThreadData[thread].sessionCmds, cmd);
    arkime_packet_thread_wake(thread);
    ARKIME_UNLOCK(sessionThreadData[thread].sessionCmds.lock);
}
/******************************************************************************/
void arkime_session_add_protocol(ArkimeSession_t *session, const char *protocol)
{
    arkime_field_string_add(protocolField, session, protocol, -1, TRUE);
}
/******************************************************************************/
// A parser calls this when it sees a reply only a server of the protocol sends,
// so a client probing a port that doesn't speak it isn't confirmed
void arkime_session_confirm_protocol(ArkimeSession_t *session, const char *protocol)
{
    if (session->fields[confirmedField]) {
        ArkimeString_t *hstring;
        HASH_FIND(s_, *(session->fields[confirmedField]->shash), protocol, hstring);
        if (hstring)
            return;
    }
    arkime_field_string_add(protocolField, session, protocol, -1, TRUE);
    arkime_field_string_add(confirmedField, session, protocol, -1, TRUE);
}
/******************************************************************************/
// A parser calls this once both directions have finished the cleartext part of a
// handshake and switched to encrypted traffic, protocol is tls, quic, ssh, ...
void arkime_session_add_encrypted(ArkimeSession_t *session, const char *protocol)
{
    arkime_field_string_add(encryptedField, session, protocol, -1, TRUE);
}
/******************************************************************************/
LOCAL void arkime_session_add_kex_field(int field, ArkimeSession_t *session, int kexs)
{
    if (kexs & ARKIME_KEX_CLASSICAL)
        arkime_field_string_add(field, session, "classical", 9, TRUE);
    if (kexs & ARKIME_KEX_HYBRID)
        arkime_field_string_add(field, session, "hybrid", 6, TRUE);
    if (kexs & ARKIME_KEX_PQC)
        arkime_field_string_add(field, session, "pqc", 3, TRUE);
    if (kexs & ARKIME_KEX_UNKNOWN)
        arkime_field_string_add(field, session, "unknown", 7, TRUE);
}
/******************************************************************************/
// A parser calls this with the ARKIME_KEX_ value of the key exchange the two sides agreed on,
// so tls, quic, ssh, ike, ... sessions can be compared without knowing each one's algorithm names
void arkime_session_add_kex(ArkimeSession_t *session, int kex)
{
    arkime_session_add_kex_field(kexField, session, kex);
}
/******************************************************************************/
// A parser calls this with every ARKIME_KEX_ value the client or initiator offered, which
// with arkime_session_add_kex shows which side kept a session from being post-quantum
void arkime_session_add_kex_offer(ArkimeSession_t *session, int kexs)
{
    arkime_session_add_kex_field(kexOfferField, session, kexs);
}
/******************************************************************************/
gboolean arkime_session_has_protocol(ArkimeSession_t *session, const char *protocol)
{
    if (!session->fields[protocolField])
        return FALSE;

    ArkimeString_t          *hstring;
    HASH_FIND(s_, *(session->fields[protocolField]->shash), protocol, hstring);
    return hstring != 0;
}
/******************************************************************************/
LOCAL gboolean arkime_session_rm_string(ArkimeSession_t *session, int pos, const char *protocol)
{
    if (!session->fields[pos])
        return FALSE;

    ArkimeStringHashStd_t   *shash = session->fields[pos]->shash;
    ArkimeString_t          *hstring;
    HASH_FIND(s_, *shash, protocol, hstring);
    if (!hstring)
        return FALSE;

    HASH_REMOVE(s_, *shash, hstring);
    g_free(hstring->str);
    ARKIME_TYPE_FREE(ArkimeString_t, hstring);
    if (pos == confirmedField && HASH_COUNT(s_, *shash) == 0)
        arkime_field_free_one(session, pos);
    return TRUE;
}
/******************************************************************************/
gboolean arkime_session_rm_protocol(ArkimeSession_t *session, const char *protocol)
{
    arkime_session_rm_string(session, confirmedField, protocol);
    return arkime_session_rm_string(session, protocolField, protocol);
}
/******************************************************************************/
void arkime_session_add_tag(ArkimeSession_t *session, const char *tag)
{
    arkime_field_string_add(config.tagsStringField, session, tag, -1, TRUE);
}
/******************************************************************************/
void arkime_session_mark_for_close(ArkimeSession_t *session)
{
    // Already closing, or already unlinked because it's being saved
    if (session->closingQ || !session->q_next)
        return;

    session->closingQ = 1;
    session->saveTime = session->lastPacket.tv_sec + mProtocols[session->mProtocol].closingTimeout;
    DLL_REMOVE(q_, &sessionThreadData[session->thread].sessionsQ[session->mProtocol], session);
    DLL_PUSH_TAIL(q_, &sessionThreadData[session->thread].closingQ[session->mProtocol], session);

    if (session->save_next) {
        DLL_REMOVE(save_, &sessionThreadData[session->thread].saveQ[session->mProtocol], session);
    }
}
/******************************************************************************/
#define FLIP_SWAP(_type, _a, _b) do { _type _tmp = (_a); (_a) = (_b); (_b) = _tmp; } while (0)
#define FLIP_SWAP2(_type, _arr) FLIP_SWAP(_type, (_arr)[0], (_arr)[1])
#define FLIP_BITS(_f) (_f) = ((((_f) & 1) << 1) | (((_f) >> 1) & 1))
void arkime_session_flip_src_dst(ArkimeSession_t *session)
{
    FLIP_SWAP(struct in6_addr, session->addr1, session->addr2);
    FLIP_SWAP(uint16_t, session->port1, session->port2);

    FLIP_SWAP2(uint64_t, session->bytes);
    FLIP_SWAP2(uint64_t, session->databytes);
    FLIP_SWAP2(uint64_t, session->totalDatabytes);
    FLIP_SWAP2(uint32_t, session->packets);
    FLIP_SWAP2(uint8_t, session->consumed);
    FLIP_SWAP2(uint8_t, session->firstBytesLen);

    char firstBytes[sizeof(session->firstBytes[0])];
    memcpy(firstBytes, session->firstBytes[0], sizeof(firstBytes));
    memcpy(session->firstBytes[0], session->firstBytes[1], sizeof(firstBytes));
    memcpy(session->firstBytes[1], firstBytes, sizeof(firstBytes));

    FLIP_BITS(session->synSet);
    FLIP_BITS(session->outOfOrder);
    FLIP_BITS(session->ackedUnseenSegment);
    FLIP_BITS(session->outerSeen);

    // tcpData/sctpData are a union, and tcpFlagAckCnt shares one with the
    // non-directional icmpInfo, so only flip what the ip protocol says is there.
    // Corrupt ip sessions can be ipProtocol TCP without tcp ever initializing tcpData.
    if (session->ipProtocol == IPPROTO_TCP && session->mProtocol == mProtocolTcp) {
        FLIP_SWAP2(uint8_t, session->tcpFlagAckCnt);
        FLIP_SWAP2(uint32_t, session->tcpData.synSeq);
        FLIP_SWAP2(uint32_t, session->tcpData.tcpSeq);
        FLIP_SWAP2(uint32_t, session->tcpData.synAckSeq);
        FLIP_SWAP2(uint32_t, session->tcpData.synISN);
        FLIP_SWAP2(char, session->tcpData.tcpState);
        FLIP_SWAP(uint16_t, session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_SRC_ZERO], session->tcpData.tcpFlagCnt[ARKIME_TCPFLAG_DST_ZERO]);
        FLIP_BITS(session->tcpData.synSeen);
        FLIP_BITS(session->tcpData.synAckSeen);
        FLIP_BITS(session->tcpData.synValidated);
        FLIP_BITS(session->tcpData.synAckValidated);

        // Queued out of order packets cached their direction
        ArkimeTcpData_t *ftd;
        DLL_FOREACH(td_, &session->tcpData, ftd) {
            ftd->packet->direction ^= 1;
        }
    } else if (session->ipProtocol == IPPROTO_SCTP && session->mProtocol == mProtocolSctp) {
        FLIP_SWAP2(uint32_t, session->sctpData.tsn);
        FLIP_SWAP2(uint32_t, session->sctpData.initTag);
        FLIP_SWAP2(uint32_t, session->sctpData.pendingTsn);
        session->sctpData.pendingDir ^= 1;

        // Queued data chunks keep their direction in the low bit of which
        ArkimeSctpData_t *fsd;
        DLL_FOREACH(sd_, &session->sctpData, fsd) {
            fsd->which ^= 1;
        }

        for (guint i = 0; session->sctpData.streams && i < session->sctpData.streams->len; i++) {
            ArkimeSctpStream_t *stream = g_ptr_array_index(session->sctpData.streams, i);
            FLIP_BITS(stream->classified);
        }
    }

    arkime_packet_flip_src_dst(session);
}
/******************************************************************************/
LOCAL void arkime_session_free_sctp_streams(ArkimeSession_t *session)
{
    GPtrArray *streams = session->sctpData.streams;
    if (!streams)
        return;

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
LOCAL void arkime_session_free(ArkimeSession_t *session)
{
    if (session->save_next) {
        DLL_REMOVE(save_, &sessionThreadData[session->thread].saveQ[session->mProtocol], session);
    }

    g_array_free(session->filePosArray, TRUE);
    if (config.enablePacketLen) {
        g_array_free(session->fileLenArray, TRUE);
    }
    g_array_free(session->fileNumArray, TRUE);

    if (session->rootId && session->rootId != GINT_TO_POINTER(1))
        g_free(session->rootId);

    if (session->parserInfo) {
        for (int i = 0; i < session->parserNum; i++) {
            if (session->parserInfo[i].parserFreeFunc)
                session->parserInfo[i].parserFreeFunc(session, session->parserInfo[i].uw);
        }
        ARKIME_SIZE_FREE("parserInfo", session->parserInfo);
    }
    if (session->mProtocol == mProtocolSctp)
        arkime_session_free_sctp_streams(session);

    if (session->pluginData)
        ARKIME_SIZE_FREE("pluginData", session->pluginData);
    arkime_field_free(session);

    if (session->pq)
        arkime_pq_free(session);

    if (session->inStoppedSave) {
        ARKIME_LOCK(sessionThreadData[session->thread].stoppedSessions.lock);
        g_hash_table_remove(sessionThreadData[session->thread].stoppedSessions.new[session->mProtocol], session->sessionId);
        ARKIME_UNLOCK(sessionThreadData[session->thread].stoppedSessions.lock);
    }

#ifdef HAVE_PYTHON
    if (session->pythonAttrs)
        arkime_python_session_free(session);
#endif

    ARKIME_TYPE_FREE(ArkimeSession_t, session);
}
/******************************************************************************/
/** CTRL_PROBE Hash Implementation **/
/******************************************************************************/
#if ARKIME_SESSION_HASH == ARKIME_SESSION_HASH_CTRL_PROBE
#define IN_SESSION_TABLE(s) ((s)->ses_slot != 0xffffffff)
LOCAL void arkime_session_hash_init(ArkimeSessionHash_t *hash, uint32_t size)
{
    size = MAX(32, arkime_get_next_powerof2(size));
    hash->ctrl = ARKIME_SIZE_ALLOC("ctrl", size);
    memset(hash->ctrl, PROBE_EMPTY, size);
    hash->sessions = ARKIME_SIZE_ALLOC0("sessions", sizeof(ArkimeSessionHead_t *) * size);
    hash->size = size;
    hash->mask = size - 1;
    hash->count = 0;
}
/******************************************************************************/
LOCAL void arkime_session_hash_remove(ArkimeSessionHash_t *hash, ArkimeSession_t *session)
{
    hash->ctrl[session->ses_slot] = PROBE_DELETED;
    session->ses_slot = 0xffffffff;
    hash->count--;
}
/******************************************************************************/
LOCAL void arkime_session_hash_add(ArkimeSessionHash_t *hash, uint32_t h, ArkimeSession_t *session);
LOCAL void arkime_session_hash_resize(ArkimeSessionHash_t *hash)
{
    if (config.debug)
        LOG("Resizing session hash table from %u to %u with %u items", hash->size, hash->size << 1, hash->count);
    ArkimeSession_t **oldSessions = hash->sessions;
    uint8_t *oldCtrl = hash->ctrl;
    const uint32_t oldSize = hash->size;
    const uint32_t size = MAX(1024, hash->size << 1);

    hash->ctrl = ARKIME_SIZE_ALLOC("ctrl", size);
    memset(hash->ctrl, PROBE_EMPTY, size);
    hash->sessions = ARKIME_SIZE_ALLOC0("sessions", sizeof(ArkimeSessionHead_t *) * size);
    hash->size = size;
    hash->mask = size - 1;
    hash->count = 0;

    for (uint32_t s = 0; s < oldSize; s++) {
        if (oldCtrl[s] & PROBE_EMPTY)
            continue;
        arkime_session_hash_add(hash, oldSessions[s]->ses_hash, oldSessions[s]);
    }
    // Free later since perf-stats may be scanning the old arrays from the main thread
    arkime_free_later(oldSessions, free);
    arkime_free_later(oldCtrl, free);
}
/******************************************************************************/
LOCAL void arkime_session_hash_add(ArkimeSessionHash_t *hash, uint32_t h, ArkimeSession_t *session)
{
    // Resize when 50% full
    if (hash->count >= hash->size >> 1) {
        arkime_session_hash_resize(hash);
    }

    session->ses_hash = h;
    uint32_t s = (h >> 7) & hash->mask;
    for (uint32_t i = 0; i < hash->size; i++) {
        if (hash->ctrl[s] & PROBE_EMPTY) {
            hash->ctrl[s] = (uint8_t)(h & 0x7f);
            session->ses_slot = s;
            hash->sessions[s] = session;
            hash->count++;
            return;
        }
        s = (s + 1) & hash->mask;
    }
}
/******************************************************************************/
LOCAL ArkimeSession_t *arkime_session_hash_find(const ArkimeSessionHash_t *hash, uint32_t h, const uint8_t *sessionId)
{
    const uint8_t h2 = (uint8_t)(h & 0x7F);

    uint32_t s = (h >> 7) & hash->mask;
    for (uint32_t i = 0; i < hash->size; i++) {
        if (hash->ctrl[s] == PROBE_EMPTY) {
            return NULL;
        }
        if (h2 == hash->ctrl[s] && h == hash->sessions[s]->ses_hash && memcmp(sessionId, hash->sessions[s]->sessionId, sessionId[0]) == 0) {
            return hash->sessions[s];
        }
        s = (s + 1) & hash->mask;
    }

    return NULL;
}
/******************************************************************************/
LOCAL void arkime_session_flush_close(ArkimeSession_t *UNUSED(session), gpointer uw1, gpointer UNUSED(uw2))
{
    int thread = GPOINTER_TO_INT(uw1);

    for (int i = ARKIME_MPROTOCOL_MIN; i < mProtocolCnt; i++) {
        ArkimeSessionHash_t *hash = &sessionThreadData[thread].sessions[i];
        for (uint32_t s = 0; s < hash->size; s++) {
            if (hash->ctrl[s] & PROBE_EMPTY)
                continue;
            hash->ctrl[s] = PROBE_DELETED;
            hash->sessions[s]->ses_slot = 0xffffffff;
            hash->count--;
            arkime_session_save(hash->sessions[s]);
        }
    }
    arkime_pq_flush(thread);
}
/******************************************************************************/
/** SLL Hash Implementation **/
/******************************************************************************/
#elif ARKIME_SESSION_HASH == ARKIME_SESSION_HASH_SLL
#define IN_SESSION_TABLE(s) ((s)->inSessionTable)
LOCAL void arkime_session_hash_init(ArkimeSessionHash_t *hash, uint32_t size)
{
    size = MAX(32, arkime_get_next_powerof2(size));
    hash->sessions = ARKIME_SIZE_ALLOC0("sessions", sizeof(ArkimeSession_t *) * size);
    hash->size = size;
    hash->mask = size - 1;
    hash->count = 0;
}
/******************************************************************************/
LOCAL void arkime_session_hash_remove(ArkimeSessionHash_t *hash, ArkimeSession_t *session)
{
    uint32_t b = session->ses_hash & hash->mask;

    if (hash->sessions[b] == NULL) {
        return;
    }

    if (hash->sessions[b] == session) {
        hash->sessions[b] = session->ses_next;
        session->inSessionTable = 0;
        hash->count--;
        return;
    }

    ArkimeSession_t *s = hash->sessions[b];
    while (s->ses_next && s->ses_next != session) {
        s = s->ses_next;
    }

    if (!s->ses_next)
        return;

    s->ses_next = session->ses_next;
    session->inSessionTable = 0;
    hash->count--;
}
/******************************************************************************/
LOCAL void arkime_session_hash_resize(ArkimeSessionHash_t *hash)
{
    if (config.debug)
        LOG("Resizing session hash table from %u to %u with %u items", hash->size, hash->size << 1, hash->count);
    ArkimeSession_t **oldSessions = hash->sessions;
    const uint32_t oldSize = hash->size;
    const uint32_t size = MAX(1024, hash->size << 1);

    hash->sessions = ARKIME_SIZE_ALLOC0("sessions", sizeof(ArkimeSession_t *) * size);
    hash->size = size;
    hash->mask = size - 1;

    for (uint32_t i = 0; i < oldSize; i++) {
        if (!oldSessions[i])
            continue;

        ArkimeSession_t *session = oldSessions[i], *next;
        while (session) {
            next = session->ses_next;

            uint32_t b2 = session->ses_hash & hash->mask;
            session->ses_next = hash->sessions[b2];
            hash->sessions[b2] = session;

            session = next;
        }
    }
    // Free later since perf-stats may be scanning the old array from the main thread
    arkime_free_later(oldSessions, free);
}
/******************************************************************************/
LOCAL void arkime_session_hash_add(ArkimeSessionHash_t *hash, uint32_t h, ArkimeSession_t *session)
{
    // Resize when there are 2 entries per bucket on average
    if (hash->count >= hash->size << 1) {
        arkime_session_hash_resize(hash);
    }

    uint32_t b = h & hash->mask;

    session->ses_next = hash->sessions[b];
    hash->sessions[b] = session;

    session->ses_hash = h;
    session->inSessionTable = 1;
    hash->count++;
}
/******************************************************************************/
LOCAL ArkimeSession_t *arkime_session_hash_find(const ArkimeSessionHash_t *hash, uint32_t h, const uint8_t *sessionId)
{
    uint32_t b = h & hash->mask;

    ArkimeSession_t *session = hash->sessions[b];
    while (session) {
        if (h == session->ses_hash && memcmp(sessionId, session->sessionId, sessionId[0]) == 0) {
            return session;
        }
        session = session->ses_next;
    }

    return NULL;
}
/******************************************************************************/
LOCAL void arkime_session_flush_close(ArkimeSession_t *session, gpointer uw1, gpointer UNUSED(uw2))
{
    int thread = GPOINTER_TO_INT(uw1);

    for (int i = ARKIME_MPROTOCOL_MIN; i < mProtocolCnt; i++) {
        ArkimeSessionHash_t *hash = &sessionThreadData[thread].sessions[i];
        for (uint32_t b = 0; b < hash->size; b++) {
            while (hash->sessions[b]) {
                session = hash->sessions[b];
                hash->sessions[b] = session->ses_next;
                session->ses_next = NULL;
                hash->count--;
                session->inSessionTable = 0;
                arkime_session_save(session);
            }
        }
    }
    arkime_pq_flush(thread);
}
/******************************************************************************/
/** DLL Hash Implementation **/
/******************************************************************************/
#elif ARKIME_SESSION_HASH == ARKIME_SESSION_HASH_DLL
#define IN_SESSION_TABLE(s) ((s)->ses_next)
LOCAL void arkime_session_hash_init(ArkimeSessionHash_t *hash, uint32_t size)
{
    size = MAX(32, arkime_get_next_powerof2(size));
    hash->buckets = ARKIME_SIZE_ALLOC0("buckets", sizeof(ArkimeSessionHead_t) * size);
    hash->size = size;
    hash->mask = size - 1;
    hash->count = 0;
}
/******************************************************************************/
LOCAL void arkime_session_hash_remove(ArkimeSessionHash_t *hash, ArkimeSession_t *session)
{
    uint32_t b = session->ses_hash & hash->mask;

    if (hash->buckets[b].ses_next == NULL)
        return;

    DLL_REMOVE(ses_, &hash->buckets[b], session);
    hash->count--;
}
/******************************************************************************/
LOCAL void arkime_session_hash_resize(ArkimeSessionHash_t *hash)
{
    if (config.debug)
        LOG("Resizing session hash table from %u to %u with %u items", hash->size, hash->size << 1, hash->count);
    ArkimeSessionHead_t *oldBuckets = hash->buckets;
    const uint32_t oldSize = hash->size;
    const uint32_t size = MAX(1024, hash->size << 1);

    hash->buckets = ARKIME_SIZE_ALLOC0("buckets", sizeof(ArkimeSessionHead_t) * size);
    hash->size = size;
    hash->mask = size - 1;

    for (uint32_t i = 0; i < oldSize; i++) {
        if (oldBuckets[i].ses_next == NULL)
            continue;

        ArkimeSession_t *session;
        while (DLL_POP_HEAD(ses_, &oldBuckets[i], session)) {
            uint32_t b2 = session->ses_hash & hash->mask;
            if (hash->buckets[b2].ses_next == NULL)
                DLL_INIT(ses_, &hash->buckets[b2]);
            DLL_PUSH_HEAD(ses_, &hash->buckets[b2], session);
        }
    }
    // Free later since perf-stats may be scanning the old array from the main thread
    arkime_free_later(oldBuckets, free);
}
/******************************************************************************/
LOCAL void arkime_session_hash_add(ArkimeSessionHash_t *hash, uint32_t h, ArkimeSession_t *session)
{
    // Resize when there are 2 entries per bucket on average
    if (hash->count >= hash->size << 1) {
        arkime_session_hash_resize(hash);
    }

    uint32_t b = h & hash->mask;

    session->ses_hash = h;
    if (hash->buckets[b].ses_next == NULL)
        DLL_INIT(ses_, &hash->buckets[b]);
    DLL_PUSH_HEAD(ses_, &hash->buckets[b], session);
    hash->count++;
}
/******************************************************************************/
LOCAL ArkimeSession_t *arkime_session_hash_find(const ArkimeSessionHash_t *hash, uint32_t h, const uint8_t *sessionId)
{
    ArkimeSession_t *session;

    uint32_t b = h & hash->mask;

    if (hash->buckets[b].ses_next == NULL)
        return NULL;

    DLL_FOREACH(ses_, &hash->buckets[b], session) {
        if (h == session->ses_hash && memcmp(sessionId, session->sessionId, sessionId[0]) == 0)
            return session;
    }

    return NULL;
}
/******************************************************************************/
LOCAL void arkime_session_flush_close(ArkimeSession_t *session, gpointer uw1, gpointer UNUSED(uw2))
{
    int thread = GPOINTER_TO_INT(uw1);

    for (int i = ARKIME_MPROTOCOL_MIN; i < mProtocolCnt; i++) {
        ArkimeSessionHash_t *hash = &sessionThreadData[thread].sessions[i];
        for (uint32_t b = 0; b < hash->size; b++) {
            if (hash->buckets[b].ses_next == NULL)
                continue;
            while (DLL_POP_HEAD(ses_, &hash->buckets[b], session)) {
                hash->count--;
                arkime_session_save(session);
            }
        }
    }
    arkime_pq_flush(thread);
}
#endif
/******************************************************************************/
// How a tcp session went, like zeek's connection events
LOCAL const char *arkime_session_state(const ArkimeSession_t *session)
{
    if (session->ipProtocol != IPPROTO_TCP)
        return "none";
    const uint16_t *flags = session->tcpData.tcpFlagCnt;
    if (flags[ARKIME_TCPFLAG_SYN_ACK]) {
        if (flags[ARKIME_TCPFLAG_RST])
            return "reset";
        if (flags[ARKIME_TCPFLAG_FIN])
            return "closed";
        return "established";
    }
    if (flags[ARKIME_TCPFLAG_SYN])
        return flags[ARKIME_TCPFLAG_RST] ? "rejected" : "attempt";
    return "partial";
}
/******************************************************************************/
LOCAL void arkime_session_close_event(ArkimeSession_t *session)
{
    ARKIME_EVENT_FIRE(sessionCloseEvent, session,
                      ARKIME_EVENT_CSTR(arkime_session_state(session)),
                      ARKIME_EVENT_INT(session->totalDatabytes[0]),
                      ARKIME_EVENT_INT(session->totalDatabytes[1]),
                      ARKIME_EVENT_INT(((int64_t)session->lastPacket.tv_sec - session->firstPacket.tv_sec) * 1000 + (session->lastPacket.tv_usec - session->firstPacket.tv_usec) / 1000));
}
/******************************************************************************/
/* Exchange the session's parsers with an SCTP stream's, call again to put them back */
void arkime_session_swap_sctp_parsers(ArkimeSession_t *session, ArkimeSctpStream_t *stream)
{
    FLIP_SWAP(ArkimeParserInfo_t *, session->parserInfo, stream->parserInfo);
    FLIP_SWAP(uint8_t, session->parserLen, stream->parserLen);
    FLIP_SWAP(uint8_t, session->parserNum, stream->parserNum);
}
/******************************************************************************/
// Only for SCTP classifiers. The parser sees the messages of every stream, not just the
// one being classified, so it can't keep state between messages.
void arkime_session_register_sctp_parser(ArkimeSession_t *session, ArkimeParserFunc func, void *uw)
{
    ArkimeSctpStream_t *stream = session->sctpData.classifying;

    if (stream)
        arkime_session_swap_sctp_parsers(session, stream);
    arkime_parsers_register(session, func, uw, NULL);
    if (stream)
        arkime_session_swap_sctp_parsers(session, stream);
}
/******************************************************************************/
LOCAL void arkime_session_save_parsers(ArkimeSession_t *session, int final)
{
    for (int i = 0; i < session->parserNum; i++) {
        if (session->parserInfo[i].parserSaveFunc)
            session->parserInfo[i].parserSaveFunc(session, session->parserInfo[i].uw, final);
    }
}
/******************************************************************************/
void arkime_session_save_sctp_streams(ArkimeSession_t *session, int final)
{
    GPtrArray *streams = session->sctpData.streams;

    for (guint s = 0; streams && s < streams->len; s++) {
        ArkimeSctpStream_t *stream = g_ptr_array_index(streams, s);
        arkime_session_swap_sctp_parsers(session, stream);
        arkime_session_save_parsers(session, final);
        arkime_session_swap_sctp_parsers(session, stream);
    }
}
/******************************************************************************/
void arkime_session_save(ArkimeSession_t *session)
{
    if (IN_SESSION_TABLE(session)) {
        arkime_session_hash_remove(&sessionThreadData[session->thread].sessions[session->mProtocol], session);
    }

    if (session->closingQ) {
        DLL_REMOVE(q_, &sessionThreadData[session->thread].closingQ[session->mProtocol], session);
    } else
        DLL_REMOVE(q_, &sessionThreadData[session->thread].sessionsQ[session->mProtocol], session);

    if (mProtocols[session->mProtocol].sFree)
        mProtocols[session->mProtocol].sFree(session);

    arkime_session_save_parsers(session, TRUE);

    arkime_session_close_event(session);

    if (pluginsCbs & ARKIME_PLUGIN_PRE_SAVE)
        arkime_plugins_cb_pre_save(session, TRUE);

    arkime_parsers_call_named_func(arkime_session_pre_save_func, session, NULL, 1, NULL);

    if (session->save_next) {
        DLL_REMOVE(save_, &sessionThreadData[session->thread].saveQ[session->mProtocol], session);
    }

    if (session->outstandingQueries > 0) {
        session->needSave = 1;
        sessionThreadData[session->thread].needSave++;
        return;
    }

    arkime_rules_run_before_save(session, 1);
    arkime_db_save_session(session, TRUE);
    arkime_session_free(session);
}
/******************************************************************************/
void arkime_session_mid_save(ArkimeSession_t *session, uint32_t tv_sec)
{
    if (session->mProtocol == mProtocolSctp)
        arkime_session_save_sctp_streams(session, FALSE);
    arkime_session_save_parsers(session, FALSE);

    if (pluginsCbs & ARKIME_PLUGIN_PRE_SAVE)
        arkime_plugins_cb_pre_save(session, FALSE);

    arkime_parsers_call_named_func(arkime_session_pre_save_func, session, NULL, 0, NULL);

    if (!session->rootId) {
        session->rootId = GINT_TO_POINTER(1);
    }

    arkime_rules_run_before_save(session, 0);
    arkime_db_save_session(session, FALSE);
    g_array_set_size(session->filePosArray, 0);
    if (config.enablePacketLen) {
        g_array_set_size(session->fileLenArray, 0);
    }
    g_array_set_size(session->fileNumArray, 0);
    session->lastFileNum = 0;

    if (session->save_next) {
        DLL_MOVE_TAIL(save_, &sessionThreadData[session->thread].saveQ[session->mProtocol], session);
    }

    // Don't change saveTime if already closing
    if (!session->closingQ) {
        session->saveTime = tv_sec + mProtocols[session->mProtocol].saveTimeout;
    }

    // The packet counts restart at 0, so take the packets already counted off the save limit
    if (session->stopSaving != 0xffff) {
        const uint32_t packets = session->packets[0] + session->packets[1];
        session->stopSaving = packets >= session->stopSaving ? 0 : session->stopSaving - packets;
    }

    session->bytes[0] = 0;
    session->bytes[1] = 0;
    session->databytes[0] = 0;
    session->databytes[1] = 0;
    session->packets[0] = 0;
    session->packets[1] = 0;
    session->midSave = 0;


    if (mProtocols[session->mProtocol].midSave)
        mProtocols[session->mProtocol].midSave(session);
}
/******************************************************************************/
gboolean arkime_session_decr_outstanding(ArkimeSession_t *session)
{
    session->outstandingQueries--;
    if (session->needSave && session->outstandingQueries == 0) {
        sessionThreadData[session->thread].needSave--;
        session->needSave = 0; /* Stop endless loop if plugins add tags */

        arkime_rules_run_before_save(session, 1);
        arkime_db_save_session(session, TRUE);
        arkime_session_free(session);
        return FALSE;
    }

    return TRUE;
}
/******************************************************************************/
int arkime_session_close_outstanding()
{
    int count = 0;
    for (int t = 0; t < config.packetThreads; t++) {
        for (int mProtocol = ARKIME_MPROTOCOL_MIN; mProtocol < mProtocolCnt; mProtocol++) {
            count += DLL_COUNT(q_, &sessionThreadData[t].closingQ[mProtocol]);
        }
    }
    return count;
}
/******************************************************************************/
int arkime_session_cmd_outstanding()
{
    int count = 0;
    for (int t = 0; t < config.packetThreads; t++) {
        if (DLL_COUNT(cmd_, &sessionThreadData[t].sessionCmds))
            arkime_packet_thread_wake(t);
        count += DLL_COUNT(cmd_, &sessionThreadData[t].sessionCmds);
    }
    return count;
}
/******************************************************************************/
int arkime_session_need_save_outstanding()
{
    int count = 0;
    for (int t = 0; t < config.packetThreads; t++) {
        count += sessionThreadData[t].needSave;
    }
    return count;
}
/******************************************************************************/
void arkime_session_set_stop_saving(ArkimeSession_t *session)
{
    arkime_session_add_tag(session, "truncated-pcap");

    ARKIME_LOCK(sessionThreadData[session->thread].stoppedSessions.lock);
    uint64_t result = (uint64_t)g_hash_table_lookup(sessionThreadData[session->thread].stoppedSessions.new[session->mProtocol], session->sessionId);
    if ((result & 0x02) == 0) {
        result |= 0x02;
        g_hash_table_insert(sessionThreadData[session->thread].stoppedSessions.new[session->mProtocol], session->sessionId, (gpointer)result);
        session->inStoppedSave = 1;
    }
    ARKIME_UNLOCK(sessionThreadData[session->thread].stoppedSessions.lock);
}
/******************************************************************************/
void arkime_session_set_stop_spi(ArkimeSession_t *session, int value)
{
    session->stopSPI = value;

    ARKIME_LOCK(sessionThreadData[session->thread].stoppedSessions.lock);
    uint64_t result = (uint64_t)g_hash_table_lookup(sessionThreadData[session->thread].stoppedSessions.new[session->mProtocol], session->sessionId);
    if (value) {
        if ((result & 0x01) == 0) {
            result |= 0x01;
            g_hash_table_insert(sessionThreadData[session->thread].stoppedSessions.new[session->mProtocol], session->sessionId, (gpointer)result);
            session->inStoppedSave = 1;
        }
    } else {
        if ((result & 0x01) == 0x01) {
            result &= ~0x01;
            if (result) {
                g_hash_table_insert(sessionThreadData[session->thread].stoppedSessions.new[session->mProtocol], session->sessionId, (gpointer)result);
                session->inStoppedSave = 1;
            } else {
                g_hash_table_remove(sessionThreadData[session->thread].stoppedSessions.new[session->mProtocol], session->sessionId);
                session->inStoppedSave = 0;
            }
        }
    }
    ARKIME_UNLOCK(sessionThreadData[session->thread].stoppedSessions.lock);
}
/******************************************************************************/
LOCAL void arkime_session_load_stopped()
{
    FILE *fp = arkime_state_file_open(stoppedFilename, "r");
    if (!fp)
        return;

    int ver;
    if (!fread(&ver, 4, 1, fp)) {
        fclose(fp);
        LOG("ERROR - `%s` corrupt", stoppedFilename);
        return;
    }

    if (ver != 2) {
        fclose(fp);
        // Version 1 is what 6.x saved, expected once after an upgrade and replaced on the next save
        if (ver == 1)
            LOG("INFO - Ignoring `%s` saved by an older Arkime version", stoppedFilename);
        else
            LOG("ERROR - Unknown save file version %d for `%s`", ver, stoppedFilename);
        return;
    }

    uint32_t cnt;
    if (!fread(&cnt, 4, 1, fp)) {
        fclose(fp);
        LOG("ERROR - `%s` corrupt", stoppedFilename);
        return;
    }

    if (config.debug)
        LOG("Load %u", cnt);
    for (uint32_t i = 0; i < cnt; i++) {
        int      read = 0;
        uint8_t  nameLen;
        char     name[256];
        uint8_t  key[ARKIME_SESSIONID_LEN];
        uint32_t value;

        if (!fread(&nameLen, 1, 1, fp) || nameLen == 0 || !fread(name, nameLen, 1, fp)) {
            LOG("WARNING - `%s` corrupt", stoppedFilename);
            break;
        }
        name[nameLen] = 0;

        read += fread(key, 1, 1, fp);
        if (read != 1 || key[0] < 1 || key[0] > ARKIME_SESSIONID_LEN) {
            LOG("WARNING - `%s` corrupt", stoppedFilename);
            break;
        }
        read += fread(key + 1, key[0] - 1, 1, fp);
        read += fread(&value, 4, 1, fp);

        if (read != 3) {
            LOG("WARNING - `%s` corrupt %d", stoppedFilename, read);
            break;
        }

        // The parser may not be loaded any more, just drop the entry
        const int mProtocol = arkime_mprotocol_get(name);
        if (mProtocol == 0)
            continue;

        const uint32_t hash = arkime_session_hash(key);
        const int      thread = ARKIME_SESSION_HASH_THREAD(hash);

        if (!sessionThreadData[thread].stoppedSessions.old[mProtocol])
            sessionThreadData[thread].stoppedSessions.old[mProtocol] = g_hash_table_new_full(arkime_session_hash, (GEqualFunc)arkime_session_equal, g_free, NULL);

        stoppedOldLoaded = TRUE;
        g_hash_table_insert(sessionThreadData[thread].stoppedSessions.old[mProtocol], g_memdup(key, key[0]), (gpointer)(long)value);
    }
    fclose(fp);
}
/******************************************************************************/
LOCAL gboolean arkime_session_save_stopped(gpointer UNUSED(user_data))
{
    // If quitting don't update since sessions are removed when not actually done
    if (config.quitting)
        return G_SOURCE_REMOVE;

    // Free old tables first time this is called
    if (stoppedOldLoaded) {
        for (int t = 0; t < config.packetThreads; t++) {
            for (int mProtocol = ARKIME_MPROTOCOL_MIN; mProtocol < mProtocolCnt; mProtocol++) {
                if (sessionThreadData[t].stoppedSessions.old[mProtocol]) {
                    arkime_free_later(sessionThreadData[t].stoppedSessions.old[mProtocol], (GDestroyNotify)g_hash_table_destroy);
                    sessionThreadData[t].stoppedSessions.old[mProtocol] = NULL;
                }
            }
        }
        stoppedOldLoaded = FALSE;
    }

    FILE *fp = arkime_state_file_open(stoppedFilename, "w");
    if (!fp) {
        return G_SOURCE_CONTINUE;
    }
    uint32_t ver = 2;
    uint32_t cnt = 0;
    fwrite(&ver, 4, 1, fp);

    // Skip the count
    fseek(fp, 4, SEEK_CUR);

    for (int t = 0; t < config.packetThreads; t++) {
        ARKIME_LOCK(sessionThreadData[t].stoppedSessions.lock);

        for (int mProtocol = ARKIME_MPROTOCOL_MIN; mProtocol < mProtocolCnt; mProtocol++) {
            // The name is written, not the number, since the number depends on which
            // parsers loaded and in what order
            const uint8_t nameLen = strlen(mProtocols[mProtocol].name);

            GHashTableIter iter;
            g_hash_table_iter_init(&iter, sessionThreadData[t].stoppedSessions.new[mProtocol]);
            uint8_t *ikey;
            gpointer ivalue;
            while (g_hash_table_iter_next(&iter, (gpointer *)&ikey, &ivalue)) {
                cnt++;
                fwrite(&nameLen, 1, 1, fp);
                fwrite(mProtocols[mProtocol].name, nameLen, 1, fp);
                fwrite(ikey, ikey[0], 1, fp);
                uint32_t val = (long)ivalue;
                fwrite(&val, 4, 1, fp);
            }
        }
        ARKIME_UNLOCK(sessionThreadData[t].stoppedSessions.lock);
    }

    // Now write the count
    fseek(fp, 4, SEEK_SET);
    fwrite(&cnt, 4, 1, fp);

    if (config.debug)
        LOG("Saved %u", cnt);

    fclose(fp);
    return G_SOURCE_CONTINUE;
}
/******************************************************************************/
// Should only be used by packet, lots of side effects
ArkimeSession_t *arkime_session_find_or_create(int mProtocol, uint32_t hash, const uint8_t *sessionId, int *isNew)
{
    ArkimeSession_t *session;

    if (hash == 0) {
        hash = arkime_session_hash(sessionId);
    }

    int thread = ARKIME_SESSION_HASH_THREAD(hash);

    session = arkime_session_hash_find(&sessionThreadData[thread].sessions[mProtocol], hash, sessionId);

    if (session) {
        if (!session->closingQ) {
            DLL_MOVE_TAIL(q_, &sessionThreadData[thread].sessionsQ[session->mProtocol], session);
        }
        *isNew = 0;
        return session;
    }
    *isNew = 1;

    session = ARKIME_TYPE_ALLOC0(ArkimeSession_t);
    session->mProtocol = mProtocol;
    session->stopSaving = 0xffff;
    session->maxPackets = mProtocols[mProtocol].maxPackets;

    memcpy(session->sessionId, sessionId, sessionId[0]);

    arkime_session_hash_add(&sessionThreadData[thread].sessions[mProtocol], hash, session);
    DLL_PUSH_TAIL(q_, &sessionThreadData[thread].sessionsQ[session->mProtocol], session);
    if (mProtocols[mProtocol].saveTimeout)
        DLL_PUSH_TAIL(save_, &sessionThreadData[thread].saveQ[session->mProtocol], session);

    session->filePosArray = g_array_sized_new(FALSE, FALSE, sizeof(uint64_t), 100);
    if (config.enablePacketLen) {
        session->fileLenArray = g_array_sized_new(FALSE, FALSE, sizeof(uint16_t), 100);
    }
    session->fileNumArray = g_array_sized_new(FALSE, FALSE, sizeof(uint32_t), 2);
    session->fields = ARKIME_SIZE_ALLOC0("fields", sizeof(ArkimeField_t *) * config.maxDbField);
    session->maxFields = config.maxDbField;
    session->thread = thread;
    if (config.numPlugins > 0)
        session->pluginData = ARKIME_SIZE_ALLOC0("pluginData", sizeof(void *) * config.numPlugins);

    if (stoppedOldLoaded && sessionThreadData[thread].stoppedSessions.old[mProtocol]) {
        uint64_t result = (uint64_t)g_hash_table_lookup(sessionThreadData[thread].stoppedSessions.old[mProtocol], session->sessionId);
        if (result & 0x01) {
            session->stopSPI = 1;
        }
        if (result & 0x02) {
            session->stopSaving = 0;
        }
    }

    return session;
}
/******************************************************************************/
uint32_t arkime_session_monitoring()
{
    uint32_t count = 0;

    for (int t = 0; t < config.packetThreads; t++) {
        for (int mProtocol = ARKIME_MPROTOCOL_MIN; mProtocol < mProtocolCnt; mProtocol++) {
            count += HASH_COUNT(h_, sessionThreadData[t].sessions[mProtocol]);
        }
    }
    return count;
}
/******************************************************************************/
#if ARKIME_SESSION_HASH == ARKIME_SESSION_HASH_CTRL_PROBE
#define ARKIME_SESSION_HASH_NAME "ctrl-probe"
#define ARKIME_SESSION_HASH_HEADER " %10s %6s %10s %11s", "used", "used%", "deleted", "maxProbeRun"
#define ARKIME_SESSION_HASH_EMPTY  " %10s %6s %10s %11s", "-", "-", "-", "-"
#elif ARKIME_SESSION_HASH == ARKIME_SESSION_HASH_SLL
#define ARKIME_SESSION_HASH_NAME "sll"
#define ARKIME_SESSION_HASH_HEADER " %11s %6s %8s", "usedBuckets", "used%", "avgChain"
#define ARKIME_SESSION_HASH_EMPTY  " %11s %6s %8s", "-", "-", "-"
#else
#define ARKIME_SESSION_HASH_NAME "dll"
#define ARKIME_SESSION_HASH_HEADER " %11s %6s %8s", "usedBuckets", "used%", "maxChain"
#define ARKIME_SESSION_HASH_EMPTY  " %11s %6s %8s", "-", "-", "-"
#endif
/* Bucket usage of one session hash. This runs on the main thread while the
 * owning packet thread mutates the table, so it only reads the table's own
 * arrays and never follows a session pointer. A resize frees the old arrays
 * with arkime_free_later so they stay readable, but a concurrent resize can
 * still make the numbers garbage, which is acceptable for a debug command. */
LOCAL void arkime_session_hash_perf_stats(const ArkimeSessionHash_t *hash, GString *out)
{
    const uint32_t size = hash->size;
#if ARKIME_SESSION_HASH == ARKIME_SESSION_HASH_CTRL_PROBE
    const uint8_t *ctrl = hash->ctrl;
    uint32_t used = 0, deleted = 0, run = 0, maxRun = 0;
    // Probing wraps, so start after an empty slot to count a run that wraps as one
    uint32_t start = 0;
    while (start < size && ctrl[start] != PROBE_EMPTY)
        start++;
    for (uint32_t i = 0; i < size; i++) {
        const uint32_t s = (start + i) & (size - 1);
        if (ctrl[s] == PROBE_EMPTY) {
            run = 0;
            continue;
        }
        // Tombstones extend a probe run too
        if (++run > maxRun)
            maxRun = run;
        if (ctrl[s] == PROBE_DELETED)
            deleted++;
        else
            used++;
    }
    g_string_append_printf(out, " %10u %5.1f%% %10u %11u", used, hash->size ? 100.0 * used / hash->size : 0.0, deleted, maxRun);
#elif ARKIME_SESSION_HASH == ARKIME_SESSION_HASH_SLL
    ArkimeSession_t *const *sessions = hash->sessions;
    uint32_t used = 0;
    for (uint32_t b = 0; b < size; b++) {
        if (sessions[b])
            used++;
    }
    g_string_append_printf(out, " %11u %5.1f%% %8.2f", used, hash->size ? 100.0 * used / hash->size : 0.0, used ? (double)hash->count / used : 0.0);
#else
    const ArkimeSessionHead_t *buckets = hash->buckets;
    uint32_t used = 0;
    int maxChain = 0;
    for (uint32_t b = 0; b < size; b++) {
        if (buckets[b].ses_count == 0)
            continue;
        used++;
        if (buckets[b].ses_count > maxChain)
            maxChain = buckets[b].ses_count;
    }
    g_string_append_printf(out, " %11u %5.1f%% %8d", used, hash->size ? 100.0 * used / hash->size : 0.0, maxChain);
#endif
}
/******************************************************************************/
void arkime_session_perf_stats(GString *out, gboolean all)
{
    g_string_append(out, "\n== sessions ==\n");
    g_string_append_printf(out, "%-18s %s\n", "hashImpl:", ARKIME_SESSION_HASH_NAME);
    g_string_append_printf(out, "%-18s %s\n", "tracking:",
                           sessionIdTracking == ARKIME_TRACKING_VLAN ? "vlan" : sessionIdTracking == ARKIME_TRACKING_VNI ? "vni" : "none");
    g_string_append_printf(out, "%-18s %u\n", "monitoring:", arkime_session_monitoring());
    g_string_append_printf(out, "%-18s %d\n", "closeOutstanding:", arkime_session_close_outstanding());
    g_string_append_printf(out, "%-18s %d\n", "needSave:", arkime_session_need_save_outstanding());

    g_string_append_printf(out, "\n%-14s %9s %6s %10s %10s %14s %11s %14s\n",
                           "protocol", "sessions", "idle", "maxStreams", "maxPackets", "sessionTimeout", "saveTimeout", "closingTimeout");
    for (int mProtocol = ARKIME_MPROTOCOL_MIN; mProtocol < mProtocolCnt; mProtocol++) {
        const int count = arkime_session_watch_count(mProtocol);
        if (!all && count == 0)
            continue;
        g_string_append_printf(out, "%-14s %9d %6d %10u %10u %14d %11d %14d\n",
                               mProtocols[mProtocol].name, count, arkime_session_idle_seconds(mProtocol),
                               mProtocols[mProtocol].maxStreams, mProtocols[mProtocol].maxPackets,
                               mProtocols[mProtocol].sessionTimeout, mProtocols[mProtocol].saveTimeout,
                               mProtocols[mProtocol].closingTimeout);
    }

    g_string_append_printf(out, "\n%-6s %6s %8s\n", "thread", "cmds", "needSave");
    for (int t = 0; t < config.packetThreads; t++) {
        g_string_append_printf(out, "pkt%-3d %6d %8d\n", t, DLL_COUNT(cmd_, &sessionThreadData[t].sessionCmds), sessionThreadData[t].needSave);
    }

    g_string_append_printf(out, "\n%-6s %-14s %9s %9s %6s", "thread", "protocol", "hashCount", "hashSize", "load%");
    g_string_append_printf(out, ARKIME_SESSION_HASH_HEADER);
    g_string_append_printf(out, " %9s %8s %6s %10s %10s\n", "sessionsQ", "closingQ", "saveQ", "stoppedNew", "stoppedOld");
    for (int t = 0; t < config.packetThreads; t++) {
        const SessionThreadData_t *td = &sessionThreadData[t];
        for (int mProtocol = ARKIME_MPROTOCOL_MIN; mProtocol < mProtocolCnt; mProtocol++) {
            const ArkimeSessionHash_t *hash = &td->sessions[mProtocol];
            const int sessionsQ = DLL_COUNT(q_, &td->sessionsQ[mProtocol]);
            const int closingQ  = DLL_COUNT(q_, &td->closingQ[mProtocol]);
            const int saveQ     = DLL_COUNT(save_, &td->saveQ[mProtocol]);
            const uint32_t stoppedNew = td->stoppedSessions.new[mProtocol] ? g_hash_table_size(td->stoppedSessions.new[mProtocol]) : 0;
            const uint32_t stoppedOld = td->stoppedSessions.old[mProtocol] ? g_hash_table_size(td->stoppedSessions.old[mProtocol]) : 0;

            if (!all && hash->count == 0 && sessionsQ == 0 && closingQ == 0 && saveQ == 0 && stoppedNew == 0 && stoppedOld == 0)
                continue;

            g_string_append_printf(out, "pkt%-3d %-14s %9u %9u %5.1f%%",
                                   t, mProtocols[mProtocol].name, hash->count, hash->size,
                                   hash->size ? hash->count * 100.0 / hash->size : 0.0);
            // Scanning every bucket array can stall the main thread with many threads, so only with --all
            if (all && hash->count)
                arkime_session_hash_perf_stats(hash, out);
            else
                g_string_append_printf(out, ARKIME_SESSION_HASH_EMPTY);
            g_string_append_printf(out, " %9d %8d %6d %10u %10u\n", sessionsQ, closingQ, saveQ, stoppedNew, stoppedOld);
        }
    }
}
/******************************************************************************/
void arkime_session_process_commands(int thread)
{
    // Reading files does all that is due, so an extra call while the queue is empty can't change the results
    const int closeMax = config.pcapReadOffline ? INT_MAX : 10;
    const int saveMax = config.pcapReadOffline ? INT_MAX : 50;

    // Commands
    for (int count = 0; count < 50; count++) {
        ArkimeSesCmd_t *cmd = 0;
        ARKIME_LOCK(sessionThreadData[thread].sessionCmds.lock);
        DLL_POP_HEAD(cmd_, &sessionThreadData[thread].sessionCmds, cmd);
        ARKIME_UNLOCK(sessionThreadData[thread].sessionCmds.lock);
        if (!cmd)
            break;

        switch (cmd->cmd) {
        case ARKIME_SES_CMD_FUNC:
            cmd->func(cmd->session, cmd->uw1, cmd->uw2);
            break;
        default:
            LOG("Unknown cmd %d", cmd->cmd);
        }
        ARKIME_TYPE_FREE(ArkimeSesCmd_t, cmd);
    }

    // Closing Q
    for (int mProtocol = ARKIME_MPROTOCOL_MIN; mProtocol < mProtocolCnt; mProtocol++) {
        for (int count = 0; count < closeMax; count++) {
            ArkimeSession_t *session = DLL_PEEK_HEAD(q_, &sessionThreadData[thread].closingQ[mProtocol]);

            if (session && session->saveTime < (uint64_t)arkimeThreadData[thread].lastPacketSecs) {
                arkime_session_save(session);
            } else {
                break;
            }
        }
    }

    // Sessions Idle Long Time
    for (int mProtocol = ARKIME_MPROTOCOL_MIN; mProtocol < mProtocolCnt; mProtocol++) {
        for (int count = 0; count < closeMax; count++) {
            ArkimeSession_t *session = DLL_PEEK_HEAD(q_, &sessionThreadData[thread].sessionsQ[mProtocol]);

            if (!session)
                break;

            if (DLL_COUNT(q_, &sessionThreadData[thread].sessionsQ[mProtocol]) > (int)mProtocols[mProtocol].maxStreams) {
                LOG_RATE(60, "ERROR - closing session early, increase maxStreams; see https://arkime.com/settings#maxStreams");
                arkime_session_save(session);
            } else if (((uint64_t)session->lastPacket.tv_sec + mProtocols[mProtocol].sessionTimeout < (uint64_t)arkimeThreadData[thread].lastPacketSecs)) {
                arkime_session_save(session);
            } else {
                break;
            }
        }
    }

    // Sessions Open Long Time
    for (int mProtocol = ARKIME_MPROTOCOL_MIN; mProtocol < mProtocolCnt; mProtocol++) {
        for (int count = 0; count < saveMax; count++) {
            ArkimeSession_t *session = DLL_PEEK_HEAD(save_, &sessionThreadData[thread].saveQ[mProtocol]);

            if (session && (uint64_t)session->saveTime < (uint64_t)arkimeThreadData[thread].lastPacketSecs) {
                arkime_session_mid_save(session, arkimeThreadData[thread].lastPacketSecs);
            } else {
                break;
            }
        }
    }
}

/******************************************************************************/
/* A mProtocol of -1 counts them all */
int arkime_session_watch_count(int mProtocol)
{
    int count = 0;

    for (int t = 0; t < config.packetThreads; t++) {
        if (mProtocol == -1) {
            for (int m = ARKIME_MPROTOCOL_MIN; m < mProtocolCnt; m++) {
                count += DLL_COUNT(q_, &sessionThreadData[t].sessionsQ[m]);
            }
        } else {
            count += DLL_COUNT(q_, &sessionThreadData[t].sessionsQ[mProtocol]);
        }
    }
    return count;
}

/******************************************************************************/
int arkime_session_idle_seconds(int mProtocol)
{
    int idle = 0;
    int tmp;

    for (int t = 0; t < config.packetThreads; t++) {
        ArkimeSession_t *session = DLL_PEEK_HEAD(q_, &sessionThreadData[t].sessionsQ[mProtocol]);
        if (!session || session->lastPacket.tv_sec == 0)
            continue;

        tmp = (int)(arkimeThreadData[t].lastPacketSecs - session->lastPacket.tv_sec) - mProtocols[mProtocol].sessionTimeout;
        if (tmp > idle)
            idle = tmp;
    }
    return idle;
}

/******************************************************************************/
LOCAL void arkime_session_load_collapse()
{
    gsize keys_len;
    gchar **keys = arkime_config_section_keys(NULL, "vlan-vni-collapse", &keys_len);
    if (keys_len > 0) {
        collapseTable = g_hash_table_new(g_direct_hash, g_direct_equal);
    }
    for (int i = 0; i < (int)keys_len; i++) {
        char *value = arkime_config_section_str(NULL, "vlan-vni-collapse", keys[i], NULL);
        if (!value)
            CONFIGEXIT("Invalid value for '%s' in section [vlan-vni-collapse]", keys[i]);

        char **values = g_strsplit(value, ",", 0);

        uint64_t key = atoi(keys[i]) + 1;
        for (int j = 0; values[j]; j++) {
            uint64_t ivalue = atoi(values[j]);
            g_hash_table_insert(collapseTable, GINT_TO_POINTER(ivalue), GINT_TO_POINTER(key));
        }
        g_strfreev(values);
        g_free(value);
    }
    g_strfreev(keys);
}
/******************************************************************************/
void arkime_session_init()
{
    arkimeSessionNewEvent = arkime_event_define("session.new", "");
    sessionCloseEvent = arkime_event_define("session.close", "state:s,databytes_src:i,databytes_dst:i,length:i");

    protocolField = arkime_field_define("general", "termfield",
                                        "protocols", "Protocols", "protocol",
                                        "Protocols set for session",
                                        ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT | ARKIME_FIELD_FLAG_LINKED_SESSIONS,
                                        (char *)NULL);

    confirmedField = arkime_field_define("general", "termfield",
                                         "protocols.confirmed", "Confirmed Protocols", "protocolConfirmed",
                                         "Protocols the server was seen speaking, only those whose parser checks the server's reply are listed",
                                         ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_LINKED_SESSIONS,
                                         (char *)NULL);

    encryptedField = arkime_field_define("general", "termfield",
                                         "encrypted", "Encrypted", "encrypted",
                                         "Protocols that finished their handshake and switched the session to encrypted traffic",
                                         ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_LINKED_SESSIONS,
                                         (char *)NULL);

    kexField = arkime_field_define("general", "termfield",
                                   "crypto.kex", "Key Exchange", "crypto.kex",
                                   "Quantum resistance of the key exchange the two sides agreed on: classical (none), hybrid (post-quantum combined with classical), pqc (post-quantum alone) or unknown (a method Arkime has no name for)",
                                   ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_LINKED_SESSIONS,
                                   (char *)NULL);

    kexOfferField = arkime_field_define("general", "termfield",
                                        "crypto.kex.offer", "Key Exchange Offered", "crypto.kexOffer",
                                        "Quantum resistance of the key exchanges the client or initiator offered: classical, hybrid, pqc and unknown",
                                        ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_LINKED_SESSIONS,
                                        (char *)NULL);

    arkime_session_id_tracking_init();

    for (int t = 0; t < config.packetThreads; t++) {
        for (int mProtocol = ARKIME_MPROTOCOL_MIN; mProtocol < ARKIME_MPROTOCOL_MAX; mProtocol++) {
            DLL_INIT(q_, &sessionThreadData[t].sessionsQ[mProtocol]);
            DLL_INIT(save_, &sessionThreadData[t].saveQ[mProtocol]);
            DLL_INIT(q_, &sessionThreadData[t].closingQ[mProtocol]);
        }

        DLL_INIT(cmd_, &sessionThreadData[t].sessionCmds);
        ARKIME_LOCK_INIT(sessionThreadData[t].sessionCmds.lock);


        ARKIME_LOCK_INIT(sessionThreadData[t].stoppedSessions.lock);
    }

    arkime_add_can_quit(arkime_session_cmd_outstanding, "session commands outstanding");
    arkime_add_can_quit(arkime_session_close_outstanding, "session close outstanding");
    arkime_add_can_quit(arkime_session_need_save_outstanding, "session save outstanding");

    // The stopped-sessions state file persists "stop saving" decisions across
    // restarts. Only write for live captures.
    snprintf(stoppedFilename, sizeof(stoppedFilename), "%s.stoppedsessions", config.nodeName);
    arkime_session_load_collapse();

    arkime_session_pre_save_func = arkime_parsers_get_named_func("arkime_session_pre_save");
}
/******************************************************************************/
/* Called by arkime_mprotocol_register() once the settings for a mProtocol are
 * known, so a mProtocol registered at any time always has its tables
 */
void arkime_session_mprotocol_init(int mProtocol)
{
    for (int t = 0; t < config.packetThreads; t++) {
        arkime_session_hash_init(&sessionThreadData[t].sessions[mProtocol], mProtocols[mProtocol].maxStreams);
        sessionThreadData[t].stoppedSessions.new[mProtocol] = g_hash_table_new(arkime_session_hash, (GEqualFunc)arkime_session_equal);
    }
}
/******************************************************************************/
/* Anything that needs every mProtocol registered, so after plugins are loaded */
void arkime_session_config()
{
    if (!config.dryRun && !config.pcapReadOffline) {
        g_timeout_add_seconds(10, arkime_session_save_stopped, 0);
        arkime_session_load_stopped();
    }
}
/******************************************************************************/
/* Only called on main thread. Wait for all packet threads to be empty and then
 * start the save process on sessions.
 */
void arkime_session_flush()
{
    arkime_packet_flush();

    for (int thread = 0; thread < config.packetThreads; thread++) {
        arkime_session_add_cmd_thread(thread, GINT_TO_POINTER(thread), NULL, arkime_session_flush_close);
    }
}
/******************************************************************************/
void arkime_session_exit()
{
    if (!config.pcapReadOffline || config.debug) {
        GString *str = g_string_new(NULL);
        g_string_append_printf(str, "sessions: %u", arkime_session_monitoring());

        for (int mProtocol = ARKIME_MPROTOCOL_MIN; mProtocol < mProtocolCnt; mProtocol++) {
            int count = arkime_session_watch_count(mProtocol);
            if (count)
                g_string_append_printf(str, " %s: %d", mProtocols[mProtocol].name, count);
        }

        LOG("%s", str->str);
        g_string_free(str, TRUE);
    }

    arkime_session_flush();
}
