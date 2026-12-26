/* Copyright 2021 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * ONC RPC (RFC 5531), the layer NFS, mount, portmap and friends ride on.
 *
 * This parser owns the RPC framing and hands each message to whatever has
 * registered as an rpc sub parser for its program number, written as eight
 * hex digits. nfs.c is one of those. The whole message is handed over, from
 * the xid, so a sub parser can read the version and procedure it cares about
 * without this file having to describe them.
 */
#include <string.h>
#include "arkimeconfig.h"
#include "arkime.h"

extern ArkimeConfig_t        config;

LOCAL GHashTable            *rpcSubParsers;

LOCAL  int programField;

/* xid(4) msg_type(4) rpcvers(4) prog(4) vers(4) proc(4) = 24, then the
 * credential and the verifier, each a flavor and a length and that many bytes */
#define RPC_CALL_HDR_LEN    24

/* xid(4) msg_type(4) reply_stat(4), then a denied reply's reject_stat and
 * auth_stat is the shortest reply */
#define RPC_REPLY_MIN_LEN   20

/* A record marking header, TCP only: the top bit says this is the last
 * fragment of the message and the rest is the fragment's length */
#define RPC_RM_LEN          4

/* How much of a record is kept to read. Everything this parser and its sub
 * parsers look at is near the front: the call header, then the credential and
 * the verifier, each capped at 400 bytes by RFC 5531, then a file handle and
 * a name. The rest of a record is the payload of a read or a write, which is
 * skipped rather than buffered, so a megabyte NFS write doesn't end parsing
 * for the rest of the session. */
#define RPC_PEEK_MAX        2048

/* A record longer than this isn't RPC, it is this parser having lost the
 * framing. Nothing in the protocol caps a record, but the read and write
 * sizes servers allow do: a megabyte for most, four for the largest, and the
 * record is that plus its headers. */
#define RPC_FRAG_MAX        0x1000000

#define RPC_MSG_CALL        0
#define RPC_MSG_REPLY       1

/* Per direction state for a TCP stream: the record marking buffer, and
 * whether the record before this one was a fragment that said more of its
 * message was still to come */
typedef struct {
    ArkimeParserBuf_t   *buf;
    gboolean             continuation[2];
} RPCInfo_t;

/******************************************************************************/
/* The RPC programs worth naming on sight. Keyed on the low byte, which is how
 * this parser has always matched them, under program numbers 0x000186xx. */
LOCAL const char *rpc_program_name(uint8_t low)
{
    switch (low) {
    case 0xa0:
        return "portmap";
    case 0xa1:
        return "rstat";
    case 0xa2:
        return "rusers";
    case 0xa3:
        return "nfs";
    case 0xa4:
        return "ypprog";
    case 0xa5:
        return "mount";
    case 0xa7:
        return "ypbind";
    case 0xa8:
        return "wall";
    case 0xa9:
        return "yppasswd";
    case 0xab:
        return "rquota";
    case 0xb1:
        return "rexec";
    case 0xc5:
        return "tfs";
    default:
        return NULL;
    }
}
/******************************************************************************/
/* A reply from the server, after xid and msg_type: MSG_ACCEPTED with a
 * verifier and an accept_stat, or MSG_DENIED with a reject_stat */
LOCAL gboolean rpc_is_reply(const uint8_t *data, int len)
{
    BSB bsb;
    BSB_INIT(bsb, data + 8, len - 8);

    uint32_t replyStat = 0, stat = 0;
    BSB_IMPORT_u32(bsb, replyStat);

    if (replyStat == 0) {
        uint32_t verfLen = 0;
        BSB_IMPORT_skip(bsb, 4); // verifier flavor
        BSB_IMPORT_u32(bsb, verfLen);
        if (verfLen > 400)
            return FALSE;
        BSB_IMPORT_skip(bsb, (verfLen + 3) & ~3);
        BSB_IMPORT_u32(bsb, stat);
        return BSB_NOT_ERROR(bsb) && stat <= 5;
    }

    if (replyStat == 1) {
        BSB_IMPORT_u32(bsb, stat);
        return BSB_NOT_ERROR(bsb) && stat <= 1;
    }

    return FALSE;
}
/******************************************************************************/
/* One whole RPC message, starting at the xid. Names the program and hands the
 * message to that program's sub parser, if one registered. */
LOCAL void rpc_message(ArkimeSession_t *session, const uint8_t *data, int len, int which)
{
    if (len < RPC_REPLY_MIN_LEN)
        return;

    const uint32_t msgType = (data[4] << 24) | (data[5] << 16) | (data[6] << 8) | data[7];

    /* Only a call names its program. A reply is matched to its call by xid,
     * which this parser doesn't track, so there is nothing to dispatch on. */
    if (msgType != RPC_MSG_CALL) {
        if (msgType == RPC_MSG_REPLY && rpc_is_reply(data, len))
            arkime_session_confirm_protocol(session, "rpc");
        return;
    }

    if (len < RPC_CALL_HDR_LEN)
        return;

    const uint32_t rpcvers = (data[8] << 24) | (data[9] << 16) | (data[10] << 8) | data[11];

    if (rpcvers != 2)
        return;

    const uint32_t program = (data[12] << 24) | (data[13] << 16) | (data[14] << 8) | data[15];

    arkime_field_int_add(programField, session, program);

    /* The names this parser has always used are the 0x000186xx block */
    if ((program & 0xffffff00) == 0x00018600) {
        const char *name = rpc_program_name(program & 0xff);

        if (name && !arkime_session_has_protocol(session, name))
            arkime_session_add_protocol(session, name);
    }

    if (!rpcSubParsers)
        return;

    char key[9];

    snprintf(key, sizeof(key), "%08x", program);

    ArkimeParserInfo_t *sub = g_hash_table_lookup(rpcSubParsers, key);

    /* A sub parser's return is ignored, so one of them deciding it has seen
     * enough can't unregister this parser and take the others with it */
    if (sub && sub->parserFunc)
        sub->parserFunc(session, sub->uw, data, len, which);
}
/******************************************************************************/
LOCAL int rpc_udp_parser(ArkimeSession_t *session, void *UNUSED(uw), const uint8_t *data, int len, int which)
{
    /* One datagram is one RPC message, with no record marking */
    rpc_message(session, data, len, which);

    return 0;
}
/******************************************************************************/
LOCAL int rpc_tcp_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int len, int which)
{
    RPCInfo_t         *info = uw;
    ArkimeParserBuf_t *buf  = info->buf;

    if (arkime_parser_buf_add(buf, which, data, len) < 0) {
        arkime_session_add_tag(session, "rpc:record-too-long");
        return ARKIME_PARSER_UNREGISTER;
    }

    while (buf->len[which] >= RPC_RM_LEN) {
        const uint8_t *p = buf->buf[which];

        /* Record marking: the top bit is the last fragment flag, the rest is
         * this fragment's length. A message split over several fragments is
         * not put back together here, so only a lone last fragment parses. */
        const gboolean last    = (p[0] & 0x80) != 0;
        const uint32_t fragLen = ((p[0] & 0x7f) << 24) | (p[1] << 16) | (p[2] << 8) | p[3];

        if (fragLen > RPC_FRAG_MAX) {
            arkime_session_add_tag(session, "rpc:record-too-long");
            return ARKIME_PARSER_UNREGISTER;
        }

        /* Only the front of the record is needed, and the rest is skipped
         * without ever being buffered */
        const uint32_t want = MIN(fragLen, RPC_PEEK_MAX);

        if (buf->len[which] < RPC_RM_LEN + (int)want)
            return 0; /* need more data */

        /* A record that finishes a message split over fragments starts in the
         * middle of that message, not at an xid, so there is no header to
         * read at the front of it. A short record is too small to be a
         * reply, or an empty fragment. None of the three is a reason to stop
         * reading the session. */
        if (last && !info->continuation[which] && fragLen >= RPC_REPLY_MIN_LEN)
            rpc_message(session, p + RPC_RM_LEN, (int)want, which);

        info->continuation[which] = !last;

        arkime_parser_buf_skip(buf, which, RPC_RM_LEN + (int)fragLen);
    }

    return 0;
}
/******************************************************************************/
LOCAL void rpc_tcp_free(ArkimeSession_t *UNUSED(session), void *uw)
{
    RPCInfo_t *info = uw;

    arkime_parser_buf_free(info->buf);
    ARKIME_TYPE_FREE(RPCInfo_t, info);
}
/******************************************************************************/
LOCAL void rpc_classify_udp(ArkimeSession_t *session, const uint8_t *UNUSED(data), int len, int UNUSED(which), void *UNUSED(uw))
{
    if (len < RPC_CALL_HDR_LEN)
        return;

    if (arkime_session_has_protocol(session, "rpc"))
        return;

    arkime_session_add_protocol(session, "rpc");

    /* The parser is handed this same datagram once classify returns, so this
     * message is not read here */
    arkime_parsers_register(session, rpc_udp_parser, NULL, NULL);
}
/******************************************************************************/
LOCAL void rpc_classify_tcp(ArkimeSession_t *session, const uint8_t *UNUSED(data), int len, int UNUSED(which), void *UNUSED(uw))
{
    if (len < RPC_RM_LEN + RPC_CALL_HDR_LEN)
        return;

    if (arkime_session_has_protocol(session, "rpc"))
        return;

    arkime_session_add_protocol(session, "rpc");

    RPCInfo_t *info = ARKIME_TYPE_ALLOC0(RPCInfo_t);
    info->buf = arkime_parser_buf_create();
    arkime_parsers_register(session, rpc_tcp_parser, info, rpc_tcp_free);
}
/******************************************************************************/
void arkime_parser_init()
{
    rpcSubParsers = arkime_parsers_get_sub("rpc");

    /* An RPC version 2 call, matched on msg_type 0 and rpcvers 2 followed by
     * a program in the 0x000186xx block. On TCP the record marking header
     * pushes all of that four bytes later. */
    arkime_parsers_classifier_register_udp("rpc", NULL, 4, (uint8_t *)"\x00\x00\x00\x00\x00\x00\x00\x02\x00\x01\x86", 11, rpc_classify_udp);
    arkime_parsers_classifier_register_tcp("rpc", NULL, 8, (uint8_t *)"\x00\x00\x00\x00\x00\x00\x00\x02\x00\x01\x86", 11, rpc_classify_tcp);

    programField = arkime_field_define("rpc", "integer",
                                       "rpc.program", "RPC Program", "rpc.program",
                                       "ONC RPC program numbers, 100003 for NFS and 100005 for mount",
                                       ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);
}
