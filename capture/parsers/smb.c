/* Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"

//#define SMBDEBUG

extern ArkimeConfig_t   config;

LOCAL  int domainField;
LOCAL  int userField;
LOCAL  int hostField;
LOCAL  int osField;
LOCAL  int verField;
LOCAL  int fnField;
LOCAL  int shareField;
LOCAL  int dialectField;

LOCAL  uint32_t dcerpcPipeFunc;

#define MAX_SMB_BUFFER 8192
#define MAX_SMB1_DIALECTS 10
#define MAX_SMB_PIPES 8
#define MAX_SMB_TREES 16
#define MAX_SMB_CONNECTS 4

typedef struct {
    uint64_t           fid;
    void              *dcerpc;
} SMBPipe_t;

typedef struct {
    uint64_t           sid;
    uint32_t           tid;
    uint8_t            ipc;
} SMBTree_t;

typedef struct {
    uint64_t           mid;
    uint8_t            ipc;
} SMBTreeConnect_t;

typedef struct {
    char               buf[2][MAX_SMB_BUFFER];
    SMBPipe_t          pipes[MAX_SMB_PIPES];
    SMBTree_t          trees[MAX_SMB_TREES];
    SMBTreeConnect_t   connects[MAX_SMB_CONNECTS];
    uint64_t           mid[2];
    uint64_t           sid[2];
    uint32_t           remlen[2];
    uint32_t           tid[2];
    short              buflen[2];
    uint16_t           flags2[2];
    uint8_t            version[2];
    uint8_t            pipesNum;
    uint8_t            pipesNext;
    uint8_t            treesNum;
    uint8_t            treesNext;
    uint8_t            connectsNum;
    uint8_t            connectsNext;
    char               state[2];
    char               nextState[2];
    uint32_t           nextRemlen[2];
    uint16_t           andxOffset[2];
    char              *dialects[MAX_SMB1_DIALECTS];
    uint8_t            dialectsLen;
    uint8_t            requestSides; // the sides that have sent a request, the client
    uint8_t            replySides;   // the sides whose current SMB1 message is a reply
    uint32_t           status[2];    // the current SMB1 reply's status
} SMBInfo_t;

// States
#define SMB_NETBIOS             0
#define SMB_SMBHEADER           1
#define SMB_SKIP                2
#define SMB1_TREE_CONNECT_ANDX 10
#define SMB1_DELETE            11
#define SMB1_OPEN_ANDX         12
#define SMB1_CREATE_ANDX       13
#define SMB1_SETUP_ANDX        14
#define SMB1_NEGOTIATE_REQ     15
#define SMB1_NEGOTIATE_RSP     16
#define SMB1_ANDX_SKIP         17
#define SMB1_WRITE_ANDX        18
#define SMB1_TRANSACTION       19

#define SMB2_TREE_CONNECT      20
#define SMB2_CREATE            21
#define SMB2_NEGOTIATE         22
#define SMB2_SESSION_SETUP     23
#define SMB2_WRITE             24
#define SMB2_IOCTL             25
#define SMB2_READ_RSP          26
#define SMB2_IOCTL_RSP         27
#define SMB1_READ_ANDX_RSP     28
#define SMB1_TRANSACTION_RSP   29

#define SMB2_FSCTL_PIPE_TRANSCEIVE 0x0011c017
#define SMB1_TRANS_NMPIPE          0x0026

// SMB1 Flags
#define SMB1_FLAGS_REPLY       0x80
#define SMB1_FLAGS2_UNICODE    0x8000

// SMB2 Flags
#define SMB2_FLAGS_SERVER_TO_REDIR 0x00000001
#define SMB2_FLAGS_RELATED         0x00000004

/******************************************************************************/
// The sides that started with a NetBIOS session request
LOCAL int smb_netbios_requests(const ArkimeSession_t *session)
{
    int sides = 0;
    for (int w = 0; w < 2; w++) {
        if (session->firstBytesLen[w] >= 1 && (uint8_t)session->firstBytes[w][0] == 0x81)
            sides |= 1 << w;
    }
    return sides;
}
/******************************************************************************/
// Is this side the server, a client can send what looks like a reply too
LOCAL gboolean smb_is_server(const ArkimeSession_t *session, const SMBInfo_t *smb, int which)
{
    return ARKIME_SESSION_CAN_REPLY(session, which, smb->requestSides);
}
/******************************************************************************/
// A tree connect waiting for its reply, and whether it named IPC$
LOCAL void smb_tree_connect(SMBInfo_t *smb, uint64_t mid, gboolean ipc)
{
    int i;
    if (smb->connectsNum < MAX_SMB_CONNECTS) {
        i = smb->connectsNum++;
    } else {
        i = smb->connectsNext;
        smb->connectsNext = (i + 1) % MAX_SMB_CONNECTS;
    }
    smb->connects[i].mid = mid;
    smb->connects[i].ipc = ipc;
}
/******************************************************************************/
// The reply to a tree connect names the tree, a login session's tree ids are its own
LOCAL void smb_tree_connected(SMBInfo_t *smb, uint64_t mid, uint32_t status, uint64_t sid, uint32_t tid)
{
    int i;
    for (i = 0; i < smb->connectsNum && smb->connects[i].mid != mid; i++);
    if (i == smb->connectsNum)
        return;

    const uint8_t ipc = smb->connects[i].ipc;
    smb->connects[i] = smb->connects[--smb->connectsNum];
    smb->connectsNext = 0;
    if (status != 0)
        return;

    int t;
    for (t = 0; t < smb->treesNum && (smb->trees[t].sid != sid || smb->trees[t].tid != tid); t++);
    if (t == smb->treesNum) {
        if (smb->treesNum < MAX_SMB_TREES) {
            smb->treesNum++;
        } else {
            t = smb->treesNext;
            smb->treesNext = (t + 1) % MAX_SMB_TREES;
        }
    }
    smb->trees[t].sid = sid;
    smb->trees[t].tid = tid;
    smb->trees[t].ipc = ipc;
}
/******************************************************************************/
// Writes are read on IPC$ and on trees whose connect wasn't seen, like when capture
// started after it, and stepped over on file shares
LOCAL gboolean smb_tree_writes(const SMBInfo_t *smb, int which)
{
    for (int t = 0; t < smb->treesNum; t++) {
        if (smb->trees[t].sid == smb->sid[which] && smb->trees[t].tid == smb->tid[which])
            return smb->trees[t].ipc;
    }
    return TRUE;
}
/******************************************************************************/
// Does a tree connect path, like \\server\IPC$, name the IPC$ share
LOCAL gboolean smb_path_is_ipc(const uint8_t *path, int len, gboolean unicode)
{
    const int cw = unicode ? 2 : 1;
    int n = 0;
    while (n + cw <= len && (path[n] || (unicode && path[n + 1])))
        n += cw;

    if (n < 4 * cw)
        return FALSE;

    const uint8_t *e = path + n - 4 * cw;
    if (unicode && (e[1] | e[3] | e[5] | e[7]))
        return FALSE;
    return g_ascii_toupper(e[0]) == 'I' && g_ascii_toupper(e[cw]) == 'P' && g_ascii_toupper(e[2 * cw]) == 'C' && e[3 * cw] == '$';
}

/******************************************************************************/
LOCAL void smb_add_string(ArkimeSession_t *session, int field, const char *buf, int len, int useunicode)
{
    if (len == 0)
        return;

    GError *error = 0;
    gsize bread, bwritten;

    if (useunicode) {
        char *out = g_convert(buf, len, "utf-8", "ucs-2le", &bread, &bwritten, &error);
        if (error) {
            if (config.debug)
                LOG("ERROR %s", arkime_gerror_message(error));
            g_error_free(error);
        } else {
            if (!arkime_field_string_add(field, session, out, -1, FALSE)) {
                g_free(out);
            }
        }
    } else {
        arkime_field_string_add(field, session, buf, len, TRUE);
    }
}
/******************************************************************************/
// 2.2.13 AUTHENTICATE_MESSAGE from  http://download.microsoft.com/download/9/5/E/95EF66AF-9026-4BB0-A41D-A4F81802D92C/[MS-NLMP].pdf
LOCAL void smb_security_blob(ArkimeSession_t *session, const uint8_t *data, int len)
{
    uint32_t alen = 0;
    const uint8_t *value = arkime_parsers_spnego_ntlmssp(data, len, &alen);
    if (!value)
        return;

    /* The shared decoder fills the global ntlm.* fields */
    arkime_parsers_ntlm_decode(session, value, alen);

    /* Some clients put raw NTLMSSP directly in the SMB security blob (no
     * GSS-API/SPNEGO wrapping), which only goes in the ntlm.* fields */
    if (value == data)
        return;

    /* Woot, have the part we need to decode for the legacy smb.* fields */
    BSB bsb;
    BSB_INIT(bsb, value, alen);
    BSB_IMPORT_skip(bsb, 8);

    int type = 0;
    BSB_LIMPORT_u32(bsb, type);

    if (type != 3) // auth type
        return;

    uint32_t lens[6], offsets[6];
    for (int i = 0; i < ARRAY_LEN(lens); i++) {
        BSB_LIMPORT_u16(bsb, lens[i]);
        BSB_IMPORT_skip(bsb, 2);
        BSB_LIMPORT_u32(bsb, offsets[i]);

        if (BSB_IS_ERROR(bsb) || offsets[i] > BSB_SIZE(bsb) || lens[i] > BSB_SIZE(bsb) - offsets[i]) {
            arkime_session_add_tag(session, "smb:bad-security-blob");
            return;
        }
    }

    // The strings are UTF-16 only when NTLMSSP_NEGOTIATE_UNICODE is set, OEM otherwise
    uint32_t flags = 0;
    BSB_LIMPORT_u32(bsb, flags);

    if (BSB_IS_ERROR(bsb))
        return;

    const int unicode = (flags & 0x00000001) ? TRUE : FALSE;
    if (lens[2]) {
        smb_add_string(session, domainField, (char *)value + offsets[2], lens[2], unicode);
    }
    if (lens[3]) {
        smb_add_string(session, userField, (char *)value + offsets[3], lens[3], unicode);
    }
    if (lens[4]) {
        smb_add_string(session, hostField, (char *)value + offsets[4], lens[4], unicode);
    }
}
/******************************************************************************/
LOCAL void smb1_str_null_split(char *buf, int len, char **out, int max)
{
    memset(out, 0, max * sizeof(char *));
    int start = 0;
    for (int i = 0, p = 0; i < len && p < max; i++) {
        if (buf[i] == 0) {
            out[p] = buf + start;
            start = i + 1;
            p++;
        }
    }
}
/******************************************************************************/
LOCAL void smb1_parse_osverdomain(ArkimeSession_t *session, char *buf, int len, int useunicode)
{
    char        *out;
    gsize        bread, bwritten;
    GError      *error = 0;

    if (useunicode)
        out = g_convert(buf, len, "utf-8", "ucs-2le", &bread, &bwritten, &error);
    else {
        out = buf;
        bwritten = len;
    }

    if (error) {
        if (config.debug)
            LOG("ERROR %s", arkime_gerror_message(error));
        g_error_free(error);
        return;
    }

    char *outs[3];
    smb1_str_null_split(out, bwritten, outs, 3);

    if (outs[0] && *outs[0])
        arkime_field_string_add(osField, session, outs[0], -1, TRUE);
    if (outs[1] && *outs[1])
        arkime_field_string_add(verField, session, outs[1], -1, TRUE);
    if (outs[2] && *outs[2])
        arkime_field_string_add(domainField, session, outs[2], -1, TRUE);

    if (useunicode) {
        g_free(out);
    }
}
/******************************************************************************/
LOCAL void smb1_parse_userdomainosver(ArkimeSession_t *session, char *buf, int len, int useunicode)
{
    char        *out;
    gsize        bread, bwritten;
    GError      *error = 0;

    if (useunicode)
        out = g_convert(buf, len, "utf-8", "ucs-2le", &bread, &bwritten, &error);
    else {
        out = buf;
        bwritten = len;
    }

    if (error) {
        if (config.debug)
            LOG("ERROR %s", arkime_gerror_message(error));
        g_error_free(error);
        return;
    }

    char *outs[4];
    smb1_str_null_split(out, bwritten, outs, 4);

    if (outs[0] && *outs[0])
        arkime_field_string_add(userField, session, outs[0], -1, TRUE);
    if (outs[1] && *outs[1])
        arkime_field_string_add(domainField, session, outs[1], -1, TRUE);
    if (outs[2] && *outs[2])
        arkime_field_string_add(osField, session, outs[2], -1, TRUE);
    if (outs[3] && *outs[3])
        arkime_field_string_add(verField, session, outs[3], -1, TRUE);

    if (useunicode) {
        g_free(out);
    }
}
/******************************************************************************/
LOCAL void smb1_parse_negotiate_request(SMBInfo_t *smb, char *buf, int len)
{
    BSB bsb;
    BSB_INIT(bsb, buf, len);

    if (smb->dialectsLen >= MAX_SMB1_DIALECTS)
        return;

    while (BSB_REMAINING(bsb) > 0) {
        BSB_IMPORT_skip(bsb, 1);
        const char *start = (char *)BSB_WORK_PTR(bsb);
        while (BSB_REMAINING(bsb) > 0 && *(BSB_WORK_PTR(bsb)) != 0)
            BSB_IMPORT_skip(bsb, 1);
        if (BSB_REMAINING(bsb) == 0)
            break;
        smb->dialects[smb->dialectsLen] = g_strdup(start);
        smb->dialectsLen++;
        if (smb->dialectsLen >= MAX_SMB1_DIALECTS)
            break;
        BSB_IMPORT_skip(bsb, 1);
    }
}
/******************************************************************************/
/* Subtract the bytes a command handler consumed from the declared NetBIOS
 * message length. Malformed messages (bogus wordcount/offset/length fields)
 * can consume past the message end; clamp instead of underflowing *remlen. */
LOCAL void smb_remlen_consume(uint32_t *remlen, const uint8_t *start, const uint8_t *now)
{
    uint32_t consumed = (uint32_t)(now - start);
    if (consumed > *remlen)
        *remlen = 0;
    else
        *remlen -= consumed;
}
/******************************************************************************/
LOCAL char smb1_request_state(const SMBInfo_t *smb, uint8_t cmd, int which)
{
    switch (cmd) {
    case 0x06:
        return SMB1_DELETE;
    case 0x2d:
        return SMB1_OPEN_ANDX;
    case 0x72:
        return SMB1_NEGOTIATE_REQ;
    case 0x73:
        return SMB1_SETUP_ANDX;
    case 0x75:
        return SMB1_TREE_CONNECT_ANDX;
    case 0xa2:
        return SMB1_CREATE_ANDX;
    case 0x25:
        return SMB1_TRANSACTION;
    case 0x2f: // only pipe writes are read, file writes are stepped over
        return smb_tree_writes(smb, which) ? SMB1_WRITE_ANDX : SMB1_ANDX_SKIP;
    case 0x24: // LOCKING_ANDX
    case 0x2e: // READ_ANDX
    case 0x74: // LOGOFF_ANDX
        return SMB1_ANDX_SKIP;
    default:
        return SMB_SKIP;
    }
}
/******************************************************************************/
// The state for an SMB1 reply, pipe replies are read and file reads stepped over. A chained
// AndX reply that isn't read is stepped over to the one after it.
LOCAL char smb1_reply_state(const SMBInfo_t *smb, uint8_t cmd, uint32_t status, int which, gboolean chained)
{
    const gboolean ok = status == 0 || status == 0x80000005;
    switch (cmd) {
    case 0x72:
        return SMB1_NEGOTIATE_RSP;
    case 0x73:
        return SMB1_SETUP_ANDX;
    case 0x25:
        return ok && smb_tree_writes(smb, which) ? SMB1_TRANSACTION_RSP : SMB_SKIP;
    case 0x2e:
        if (ok && smb_tree_writes(smb, which))
            return SMB1_READ_ANDX_RSP;
        return chained ? SMB1_ANDX_SKIP : SMB_SKIP;
    case 0x24: // LOCKING_ANDX
    case 0x2d: // OPEN_ANDX
    case 0x2f: // WRITE_ANDX
    case 0x74: // LOGOFF_ANDX
    case 0x75: // TREE_CONNECT_ANDX
    case 0xa2: // NT_CREATE_ANDX
        return chained ? SMB1_ANDX_SKIP : SMB_SKIP;
    default:
        return SMB_SKIP;
    }
}
/******************************************************************************/
// An AndX block names the next command and its offset from the SMB header, limit this
// block to the bytes before it and queue the next one
LOCAL void smb1_andx_next(SMBInfo_t *smb, const BSB *bsb, uint32_t *remlen, int which)
{
    if (*remlen < 5 || BSB_REMAINING(*bsb) < 5 || BSB_WORK_PTR(*bsb)[0] < 2)
        return;

    const uint8_t *p = BSB_WORK_PTR(*bsb);
    const uint8_t  cmd = p[1];
    const uint16_t offset = p[3] | (p[4] << 8);

    if (cmd == 0xff || offset <= smb->andxOffset[which] || (uint32_t)(offset - smb->andxOffset[which]) > *remlen)
        return;

    smb->nextRemlen[which] = *remlen - (offset - smb->andxOffset[which]);
    // A reply's chain holds replies, they aren't parsed as requests
    if (smb->replySides & (1 << which))
        smb->nextState[which] = smb1_reply_state(smb, cmd, smb->status[which], which, TRUE);
    else
        smb->nextState[which] = smb1_request_state(smb, cmd, which);
    *remlen = offset - smb->andxOffset[which];
    smb->andxOffset[which] = offset;
}
/******************************************************************************/
// Each pipe keeps the DCE/RPC contexts it bound. Only a pipe that carries DCE/RPC gets one,
// other pipe writes would push out the pipes that do.
LOCAL void **smb_pipe_dcerpc(SMBInfo_t *smb, uint64_t fid, const uint8_t *data)
{
    int i;
    for (i = 0; i < smb->pipesNum; i++) {
        if (smb->pipes[i].fid == fid)
            return &smb->pipes[i].dcerpc;
    }

    // request, bind and alter_context
    if (data[0] != 5 || data[1] != 0 || (data[2] != 0 && data[2] != 11 && data[2] != 14))
        return NULL;

    if (smb->pipesNum < MAX_SMB_PIPES) {
        i = smb->pipesNum++;
    } else {
        i = smb->pipesNext;
        smb->pipesNext = (i + 1) % MAX_SMB_PIPES;
    }
    g_free(smb->pipes[i].dcerpc);
    smb->pipes[i].dcerpc = NULL;
    smb->pipes[i].fid = fid;
    return &smb->pipes[i].dcerpc;
}
/******************************************************************************/
// Data written to a named pipe, offset is from the start of msg
LOCAL void smb_pipe_data(ArkimeSession_t *session, SMBInfo_t *smb, uint64_t fid, const BSB *msg, uint32_t offset, uint32_t len)
{
    if (offset > BSB_SIZE(*msg) || len > BSB_SIZE(*msg) - offset || len < 16)
        return;

    const uint8_t *data = msg->buf + offset;

    // SMB1 raw mode pipe writes start with a 2 byte length
    if (data[0] != 5 && len >= 18 && data[2] == 5) {
        data += 2;
        len -= 2;
    }

    void **dcerpc = smb_pipe_dcerpc(smb, fid, data);
    if (dcerpc)
        arkime_parsers_call_named_func(dcerpcPipeFunc, session, data, len, dcerpc);
}
/******************************************************************************/
// Data the server read from a named pipe, a DCE/RPC reply confirms dcerpc
LOCAL void smb_pipe_reply(ArkimeSession_t *session, const SMBInfo_t *smb, int which, const BSB *msg, uint32_t offset, uint32_t len)
{
    if (!smb_is_server(session, smb, which))
        return;

    if (offset > BSB_SIZE(*msg) || len > BSB_SIZE(*msg) - offset || len < 16)
        return;

    const uint8_t *data = msg->buf + offset;

    // SMB1 raw mode pipe reads start with a 2 byte length
    if (data[0] != 5 && len >= 18 && data[2] == 5) {
        data += 2;
        len -= 2;
    }

    if (data[0] != 5 || data[1] != 0 || data[4] & 0xee || data[5] > 3)
        return;

    const uint16_t fragLen = (data[4] & 0x10) ? (data[9] << 8 | data[8]) : (data[8] << 8 | data[9]);
    if (fragLen < 16 || fragLen > len)
        return;

    // response, fault, bind_ack, bind_nak and alter_context_resp
    if (data[2] == 2 || data[2] == 3 || data[2] == 12 || data[2] == 13 || data[2] == 15)
        arkime_session_confirm_protocol(session, "dcerpc");
}
/******************************************************************************/
LOCAL int smb1_parse(ArkimeSession_t *session, SMBInfo_t *smb, BSB *bsb, char *state, uint32_t *remlen, int which)
{
    const uint8_t *start = BSB_WORK_PTR(*bsb);

    switch (*state) {
    case SMB_SMBHEADER: {
        uint8_t  cmd    = 0;
        uint8_t  flags = 0;
        uint32_t status = 0;
        uint16_t tid = 0, uid = 0, mid = 0;
        if (BSB_REMAINING(*bsb) < 32) {
            return 1;
        }
        BSB_IMPORT_skip(*bsb, 4);
        BSB_IMPORT_u08(*bsb, cmd);
        BSB_LIMPORT_u32(*bsb, status);
        BSB_IMPORT_u08(*bsb, flags);
        BSB_LIMPORT_u16(*bsb, smb->flags2[which]);
        BSB_IMPORT_skip(*bsb, 12);
        BSB_LIMPORT_u16(*bsb, tid);
        BSB_IMPORT_skip(*bsb, 2);
        BSB_LIMPORT_u16(*bsb, uid);
        BSB_LIMPORT_u16(*bsb, mid);
        smb->andxOffset[which] = 32;
        smb->tid[which] = tid;
        smb->sid[which] = uid;
        smb->mid[which] = mid;
        if ((flags & SMB1_FLAGS_REPLY) == 0) {
            smb->requestSides |= 1 << which;
            smb->replySides &= ~(1 << which);
            *state = smb1_request_state(smb, cmd, which);
        } else {
            smb->replySides |= 1 << which;
            smb->status[which] = status;
            if (memcmp(start, "\xffSMB", 4) == 0 && smb_is_server(session, smb, which))
                arkime_session_confirm_protocol(session, "smb");

            // A tree connect can be chained after a session setup
            if (cmd == 0x73 || cmd == 0x75)
                smb_tree_connected(smb, mid, status, uid, tid);

            *state = smb1_reply_state(smb, cmd, status, which, FALSE);
        }
#ifdef SMBDEBUG
        LOG("%d cmd: %x flags2: %x newstate: %d remlen: %u", which, cmd, smb->flags2[which], *state, *remlen);
#endif
        break;
    }
    case SMB1_CREATE_ANDX:
    case SMB1_OPEN_ANDX: {
        if (BSB_REMAINING(*bsb) < *remlen) {
            return 1;
        }
        smb1_andx_next(smb, bsb, remlen, which);
        BSB mbsb; // clamp parsing to this message so bogus lengths can't reach the next one
        BSB_IMPORT_bsb(*bsb, mbsb, *remlen);
        *remlen = 0;
        *state = SMB_NETBIOS;

        int wordcount = 0;
        BSB_IMPORT_u08(mbsb, wordcount);
        BSB_IMPORT_skip(mbsb, wordcount * 2 + 3);
        if (!BSB_IS_ERROR(mbsb))
            smb_add_string(session, fnField, (char *)BSB_WORK_PTR(mbsb), BSB_REMAINING(mbsb), smb->flags2[which] & SMB1_FLAGS2_UNICODE);
        break;
    }
    case SMB1_DELETE: {
        if (BSB_REMAINING(*bsb) < *remlen) {
            return 1;
        }
        BSB mbsb;
        BSB_IMPORT_bsb(*bsb, mbsb, *remlen);
        *remlen = 0;
        *state = SMB_NETBIOS;

        int wordcount = 0;
        BSB_IMPORT_u08(mbsb, wordcount);
        BSB_IMPORT_skip(mbsb, wordcount * 2 + 3);
        if (!BSB_IS_ERROR(mbsb))
            smb_add_string(session, fnField, (char *)BSB_WORK_PTR(mbsb), BSB_REMAINING(mbsb), smb->flags2[which] & SMB1_FLAGS2_UNICODE);
        break;
    }
    case SMB1_TREE_CONNECT_ANDX: {
        if (BSB_REMAINING(*bsb) < *remlen) {
            return 1;
        }
        smb1_andx_next(smb, bsb, remlen, which);
        BSB mbsb;
        BSB_IMPORT_bsb(*bsb, mbsb, *remlen);
        *remlen = 0;
        *state = SMB_NETBIOS;

        int passlength = 0;
        BSB_IMPORT_skip(mbsb, 6);
        BSB_IMPORT_u16(mbsb, passlength);
        BSB_IMPORT_skip(mbsb, 2 + passlength);

        uint32_t offset = (BSB_POSITION(mbsb) % 2 == 0) ? 2 : 1;

        if (BSB_IS_ERROR(mbsb) || offset > BSB_REMAINING(mbsb)) {
            break;
        }
        smb_add_string(session, shareField, (char *)BSB_WORK_PTR(mbsb) + offset, BSB_REMAINING(mbsb) - offset, smb->flags2[which] & SMB1_FLAGS2_UNICODE);
        smb_tree_connect(smb, smb->mid[which], smb_path_is_ipc(BSB_WORK_PTR(mbsb) + offset, BSB_REMAINING(mbsb) - offset, (smb->flags2[which] & SMB1_FLAGS2_UNICODE) != 0));
        break;
    }

    case SMB1_SETUP_ANDX: { // http://msdn.microsoft.com/en-us/library/ee441849.aspx
        if (BSB_REMAINING(*bsb) < *remlen) {
            return 1;
        }
        smb1_andx_next(smb, bsb, remlen, which);
        BSB mbsb;
        BSB_IMPORT_bsb(*bsb, mbsb, *remlen);
        *remlen = 0;
        *state = SMB_NETBIOS;

        int wordcount = 0;
        BSB_IMPORT_u08(mbsb, wordcount);

        if (wordcount == 12) {
            BSB_IMPORT_skip(mbsb, 14);

            int securitylen = 0;
            BSB_LIMPORT_u16(mbsb, securitylen);

            BSB_IMPORT_skip(mbsb, 10);

            if (BSB_IS_ERROR(mbsb) || securitylen > (int)BSB_REMAINING(mbsb)) {
                break;
            }
            smb_security_blob(session, BSB_WORK_PTR(mbsb), securitylen);
            BSB_IMPORT_skip(mbsb, securitylen);

            uint32_t offset = (BSB_POSITION(mbsb) % 2 == 0) ? 0 : 1;
            BSB_IMPORT_skip(mbsb, offset);

            if (!BSB_IS_ERROR(mbsb)) {
                smb1_parse_osverdomain(session, (char *)BSB_WORK_PTR(mbsb), BSB_REMAINING(mbsb), smb->flags2[which] & SMB1_FLAGS2_UNICODE);
            }
        } else if (wordcount == 4) {
            // Session Setup AndX response with extended security: AndX(4) Action(2) SecurityBlobLength(2) ByteCount(2) blob
            BSB_IMPORT_skip(mbsb, 6);

            int securitylen = 0;
            BSB_LIMPORT_u16(mbsb, securitylen);

            BSB_IMPORT_skip(mbsb, 2);

            if (BSB_IS_ERROR(mbsb) || securitylen > (int)BSB_REMAINING(mbsb)) {
                break;
            }
            smb_security_blob(session, BSB_WORK_PTR(mbsb), securitylen);
        } else if (wordcount == 13) {
            BSB_IMPORT_skip(mbsb, 14);

            int ansipw = 0;
            BSB_LIMPORT_u16(mbsb, ansipw);
            int upw = 0;
            BSB_LIMPORT_u16(mbsb, upw);

            BSB_IMPORT_skip(mbsb, 10 + ansipw + upw);

            uint32_t offset = (BSB_POSITION(mbsb) % 2 == 0) ? 0 : 1;
            BSB_IMPORT_skip(mbsb, offset);

            if (!BSB_IS_ERROR(mbsb)) {
                smb1_parse_userdomainosver(session, (char *)BSB_WORK_PTR(mbsb), BSB_REMAINING(mbsb), smb->flags2[which] & SMB1_FLAGS2_UNICODE);
            }
        }

        break;
    }
    case SMB1_WRITE_ANDX: {
        // WordCount(1) AndX(4) FID(2) Offset(4) Timeout(4) WriteMode(2) Remaining(2) DataLengthHigh(2) DataLength(2) DataOffset(2)
        if (BSB_REMAINING(*bsb) < *remlen) {
            return 1;
        }
        const uint16_t blockOffset = smb->andxOffset[which];
        smb1_andx_next(smb, bsb, remlen, which);
        BSB mbsb;
        BSB_IMPORT_bsb(*bsb, mbsb, *remlen);
        *remlen = 0;
        *state = SMB_NETBIOS;

        uint8_t wordcount = 0;
        uint16_t fid = 0, dataLen = 0, dataOffset = 0;
        BSB_IMPORT_u08(mbsb, wordcount);
        BSB_IMPORT_skip(mbsb, 4);
        BSB_LIMPORT_u16(mbsb, fid);
        BSB_IMPORT_skip(mbsb, 14);
        BSB_LIMPORT_u16(mbsb, dataLen);
        BSB_LIMPORT_u16(mbsb, dataOffset);
        if (BSB_IS_ERROR(mbsb) || (wordcount != 12 && wordcount != 14) || dataOffset < blockOffset)
            break;

        smb_pipe_data(session, smb, fid, &mbsb, dataOffset - blockOffset, dataLen);
        break;
    }
    case SMB1_TRANSACTION: {
        // WordCount(1) TotalParameterCount(2) TotalDataCount(2) MaxParameterCount(2) MaxDataCount(2) MaxSetupCount(1)
        // Reserved(1) Flags(2) Timeout(4) Reserved(2) ParameterCount(2) ParameterOffset(2) DataCount(2) DataOffset(2)
        // SetupCount(1) Reserved(1) Setup, which for TransactNmPipe is the subcommand and FID
        if (BSB_REMAINING(*bsb) < *remlen) {
            return 1;
        }
        const uint16_t blockOffset = smb->andxOffset[which];
        BSB mbsb;
        BSB_IMPORT_bsb(*bsb, mbsb, *remlen);
        *remlen = 0;
        *state = SMB_NETBIOS;

        uint8_t wordcount = 0, setupCount = 0;
        uint16_t dataLen = 0, dataOffset = 0, subcommand = 0, fid = 0;
        BSB_IMPORT_u08(mbsb, wordcount);
        BSB_IMPORT_skip(mbsb, 22);
        BSB_LIMPORT_u16(mbsb, dataLen);
        BSB_LIMPORT_u16(mbsb, dataOffset);
        BSB_IMPORT_u08(mbsb, setupCount);
        BSB_IMPORT_skip(mbsb, 1);
        BSB_LIMPORT_u16(mbsb, subcommand);
        BSB_LIMPORT_u16(mbsb, fid);
        if (BSB_IS_ERROR(mbsb) || wordcount < 16 || setupCount < 2 || subcommand != SMB1_TRANS_NMPIPE || dataOffset < blockOffset)
            break;

        smb_pipe_data(session, smb, fid, &mbsb, dataOffset - blockOffset, dataLen);
        break;
    }
    case SMB1_ANDX_SKIP: {
        // Unhandled AndX request, find the chained command before skipping this one
        if (*remlen >= 5 && BSB_REMAINING(*bsb) < 5) {
            return 1;
        }
        smb1_andx_next(smb, bsb, remlen, which);
        *state = SMB_SKIP;
        break;
    }
    case SMB1_NEGOTIATE_REQ: {
        if (BSB_REMAINING(*bsb) < *remlen) {
            return 1;
        }
        BSB mbsb;
        BSB_IMPORT_bsb(*bsb, mbsb, *remlen);
        *remlen = 0;
        *state = SMB_NETBIOS;

        BSB_LIMPORT_skip(mbsb, 1); // wordcount

        int bytecount = 0;
        BSB_LIMPORT_u16(mbsb, bytecount);

        if (bytecount > 0 && !BSB_IS_ERROR(mbsb))
            smb1_parse_negotiate_request(smb, (char *)BSB_WORK_PTR(mbsb), BSB_REMAINING(mbsb));

        break;
    }
    case SMB1_READ_ANDX_RSP:
    case SMB1_TRANSACTION_RSP: {
        // READ_ANDX: WordCount(1) AndX(4) Available(2) DataCompactionMode(2) Reserved(2) DataLength(2) DataOffset(2)
        // TRANSACTION: WordCount(1) TotalParameterCount(2) TotalDataCount(2) Reserved(2) ParameterCount(2)
        //              ParameterOffset(2) ParameterDisplacement(2) DataCount(2) DataOffset(2)
        if (BSB_REMAINING(*bsb) < *remlen) {
            return 1;
        }
        const uint16_t blockOffset = smb->andxOffset[which];
        const int isRead = *state == SMB1_READ_ANDX_RSP;
        if (isRead)
            smb1_andx_next(smb, bsb, remlen, which);
        BSB mbsb;
        BSB_IMPORT_bsb(*bsb, mbsb, *remlen);
        *remlen = 0;
        *state = SMB_NETBIOS;

        uint8_t wordcount = 0;
        uint16_t dataLen = 0, dataOffset = 0;
        BSB_IMPORT_u08(mbsb, wordcount);
        BSB_IMPORT_skip(mbsb, isRead ? 10 : 12);
        BSB_LIMPORT_u16(mbsb, dataLen);
        BSB_LIMPORT_u16(mbsb, dataOffset);
        if (BSB_IS_ERROR(mbsb) || wordcount < (isRead ? 12 : 10) || dataOffset < blockOffset)
            break;

        smb_pipe_reply(session, smb, which, &mbsb, dataOffset - blockOffset, dataLen);
        break;
    }
    case SMB1_NEGOTIATE_RSP: {
        if (BSB_REMAINING(*bsb) < *remlen) {
            return 1;
        }
        BSB mbsb;
        BSB_IMPORT_bsb(*bsb, mbsb, *remlen);
        *remlen = 0;
        *state = SMB_NETBIOS;

        int wordcount = 0;
        BSB_IMPORT_u08(mbsb, wordcount);

        if (wordcount < 13) {
            break;
        }

        uint16_t dialect = 0;
        BSB_LIMPORT_u16(mbsb, dialect);
        if (!BSB_IS_ERROR(mbsb) && dialect < smb->dialectsLen) {
            arkime_field_string_add(dialectField, session, smb->dialects[dialect], -1, TRUE);
        }

        break;
    }
    } /* switch */

    smb_remlen_consume(remlen, start, BSB_WORK_PTR(*bsb));
    return 0;
}
/******************************************************************************/
LOCAL int smb2_parse(ArkimeSession_t *session, SMBInfo_t *smb, BSB *bsb, char *state, uint32_t *remlen, int which)
{
    const uint8_t *start = BSB_WORK_PTR(*bsb);

    switch (*state) {
    case SMB_SMBHEADER: {
        uint32_t  flags = 0;
        uint16_t  cmd = 0;
        uint32_t  nextCommand = 0;
        uint32_t  status = 0;
        uint32_t  tid = 0;
        uint64_t  mid = 0;
        uint64_t  sid = 0;

        if (BSB_REMAINING(*bsb) < 64) {
            return 1;
        }
        if (*remlen < 64) {
            // Message declared less data (via the NETBIOS length) than a full SMB2 header
            // needs - malformed/too short. Skip it rather than reading past remlen and
            // underflowing *remlen below.
            *state = SMB_SKIP;
            break;
        }
        BSB_IMPORT_skip(*bsb, 8);
        BSB_LIMPORT_u32(*bsb, status);
        BSB_LIMPORT_u16(*bsb, cmd);
        BSB_IMPORT_skip(*bsb, 2);
        BSB_LIMPORT_u32(*bsb, flags);
        BSB_LIMPORT_u32(*bsb, nextCommand);
        BSB_LIMPORT_u64(*bsb, mid);
        BSB_IMPORT_skip(*bsb, 4);
        BSB_LIMPORT_u32(*bsb, tid);
        BSB_LIMPORT_u64(*bsb, sid);
        BSB_IMPORT_skip(*bsb, 16);

        smb->mid[which] = mid;
        // A related command in a compound uses the session and tree of the one before it
        if ((flags & SMB2_FLAGS_RELATED) == 0) {
            smb->tid[which] = tid;
            smb->sid[which] = sid;
        }

        if ((flags & SMB2_FLAGS_SERVER_TO_REDIR) == 0) {
            smb->requestSides |= 1 << which;
            switch (cmd) {
            case 0x01:
                *state = SMB2_SESSION_SETUP;
                break;
            case 0x03:
                *state = SMB2_TREE_CONNECT;
                break;
            case 0x05:
                *state = SMB2_CREATE;
                break;
            case 0x09: // only pipe writes are read, file writes are stepped over
                *state = smb_tree_writes(smb, which) ? SMB2_WRITE : SMB_SKIP;
                break;
            case 0x0b:
                *state = SMB2_IOCTL;
                break;
            default:
                *state = SMB_SKIP;
            }
        } else {
            if (memcmp(start, "\xfeSMB", 4) == 0 && smb_is_server(session, smb, which))
                arkime_session_confirm_protocol(session, "smb");

            switch (cmd) {
            case 0x00:
                *state = SMB2_NEGOTIATE;
                break;
            case 0x01:
                *state = SMB2_SESSION_SETUP;
                break;
            case 0x03:
                smb_tree_connected(smb, mid, status, sid, tid);
                *state = SMB_SKIP;
                break;
            case 0x08: // pipe replies, file reads are stepped over
                *state = (status == 0 || status == 0x80000005) && smb_tree_writes(smb, which) ? SMB2_READ_RSP : SMB_SKIP;
                break;
            case 0x0b:
                *state = (status == 0 || status == 0x80000005) ? SMB2_IOCTL_RSP : SMB_SKIP;
                break;
            default:
                *state = SMB_SKIP;
            }
        }
#ifdef SMBDEBUG
        LOG("%d cmd: %x flags: %x newstate: %d remlen: %u", which, cmd, flags, *state, *remlen);
#endif
        smb_remlen_consume(remlen, start, BSB_WORK_PTR(*bsb));

        // Compound request or response, the next header is nextCommand bytes from this one
        if (nextCommand >= 64 && nextCommand - 64 <= *remlen) {
            smb->nextRemlen[which] = *remlen - (nextCommand - 64);
            smb->nextState[which] = SMB_SMBHEADER;
            *remlen = nextCommand - 64;
        }
        break;
    }
    case SMB2_NEGOTIATE: {
        if (BSB_REMAINING(*bsb) < *remlen) {
            return 1;
        }
        BSB mbsb; // clamp parsing to this message so bogus lengths can't reach the next one
        BSB_IMPORT_bsb(*bsb, mbsb, *remlen);
        *remlen = 0;
        *state = SMB_NETBIOS;

        BSB_IMPORT_skip(mbsb, 4);

        uint16_t  dialect = 0;
        BSB_LIMPORT_u16(mbsb, dialect);
        if (!BSB_IS_ERROR(mbsb) && dialect != 0 && dialect != 0x02FF) {
            char str[13];
            snprintf(str, sizeof(str), "SMB %d.%d.%d", (dialect >> 8) & 0xf, (dialect >> 4) & 0xf, dialect & 0xf);
            arkime_field_string_add(dialectField, session, str, -1, TRUE);
        }

        break;
    }
    case SMB2_SESSION_SETUP: {
        // Request: StructureSize(2)=25 Flags(1) SecurityMode(1) Capabilities(4) Channel(4) SecurityBufferOffset(2) SecurityBufferLength(2)
        // Response: StructureSize(2)=9 SessionFlags(2) SecurityBufferOffset(2) SecurityBufferLength(2)
        // The offset is from the start of the 64 byte SMB2 header
        if (BSB_REMAINING(*bsb) < *remlen) {
            return 1;
        }
        BSB mbsb;
        BSB_IMPORT_bsb(*bsb, mbsb, *remlen);
        *remlen = 0;
        *state = SMB_NETBIOS;

        uint16_t structSize = 0, secOffset = 0, secLen = 0;
        BSB_LIMPORT_u16(mbsb, structSize);
        if (structSize == 25)
            BSB_IMPORT_skip(mbsb, 10);
        else if (structSize == 9)
            BSB_IMPORT_skip(mbsb, 2);
        else
            break;
        BSB_LIMPORT_u16(mbsb, secOffset);
        BSB_LIMPORT_u16(mbsb, secLen);
        if (BSB_IS_ERROR(mbsb) || secOffset < 64 || secLen == 0)
            break;

        BSB_IMPORT_rewind(mbsb, BSB_POSITION(mbsb));
        BSB_IMPORT_skip(mbsb, secOffset - 64);
        if (!BSB_IS_ERROR(mbsb) && BSB_REMAINING(mbsb) >= secLen)
            smb_security_blob(session, BSB_WORK_PTR(mbsb), secLen);
        break;
    }
    case SMB2_TREE_CONNECT: {
        uint16_t  pathoffset = 0;
        uint16_t  pathlen = 0;

        if (BSB_REMAINING(*bsb) < *remlen) {
            return 1;
        }
        BSB mbsb;
        BSB_IMPORT_bsb(*bsb, mbsb, *remlen);
        *remlen = 0;
        *state = SMB_NETBIOS;

        BSB_IMPORT_skip(mbsb, 4);
        BSB_LIMPORT_u16(mbsb, pathoffset);
        BSB_LIMPORT_u16(mbsb, pathlen);
        if (BSB_IS_ERROR(mbsb) || pathoffset < (64 + 8)) {
            break;
        }
        pathoffset -= (64 + 8);
        BSB_IMPORT_skip(mbsb, pathoffset);

        if (!BSB_IS_ERROR(mbsb) && pathlen <= BSB_REMAINING(mbsb)) {
            smb_add_string(session, shareField, (char *)BSB_WORK_PTR(mbsb), pathlen, TRUE); // SMB2 strings are always UTF-16LE
            smb_tree_connect(smb, smb->mid[which], smb_path_is_ipc(BSB_WORK_PTR(mbsb), pathlen, TRUE));
        }

        break;
    }
    case SMB2_WRITE: {
        // StructureSize(2)=49 DataOffset(2) Length(4) Offset(8) FileId(16), DataOffset is from the start of the 64 byte SMB2 header
        if (BSB_REMAINING(*bsb) < *remlen) {
            return 1;
        }
        BSB mbsb;
        BSB_IMPORT_bsb(*bsb, mbsb, *remlen);
        *remlen = 0;
        *state = SMB_NETBIOS;

        uint16_t structSize = 0, dataOffset = 0;
        uint32_t dataLen = 0;
        uint64_t persistent = 0, volatileId = 0;
        BSB_LIMPORT_u16(mbsb, structSize);
        BSB_LIMPORT_u16(mbsb, dataOffset);
        BSB_LIMPORT_u32(mbsb, dataLen);
        BSB_IMPORT_skip(mbsb, 8);
        BSB_LIMPORT_u64(mbsb, persistent);
        BSB_LIMPORT_u64(mbsb, volatileId);
        if (BSB_IS_ERROR(mbsb) || structSize != 49 || dataOffset < 64)
            break;

        smb_pipe_data(session, smb, persistent ^ volatileId, &mbsb, dataOffset - 64, dataLen);
        break;
    }
    case SMB2_READ_RSP:
    case SMB2_IOCTL_RSP: {
        // READ: StructureSize(2)=17 DataOffset(1) Reserved(1) DataLength(4)
        // IOCTL: StructureSize(2)=49 Reserved(2) CtlCode(4) FileId(16) InputOffset(4) InputCount(4) OutputOffset(4) OutputCount(4)
        if (BSB_REMAINING(*bsb) < *remlen) {
            return 1;
        }
        const int isRead = *state == SMB2_READ_RSP;
        BSB mbsb;
        BSB_IMPORT_bsb(*bsb, mbsb, *remlen);
        *remlen = 0;
        *state = SMB_NETBIOS;

        uint16_t structSize = 0;
        uint32_t ctlCode = 0, dataOffset = 0, dataLen = 0;
        BSB_LIMPORT_u16(mbsb, structSize);
        if (isRead) {
            uint8_t offset8 = 0;
            BSB_IMPORT_u08(mbsb, offset8);
            BSB_IMPORT_skip(mbsb, 1);
            BSB_LIMPORT_u32(mbsb, dataLen);
            dataOffset = offset8;
        } else {
            BSB_IMPORT_skip(mbsb, 2);
            BSB_LIMPORT_u32(mbsb, ctlCode);
            BSB_IMPORT_skip(mbsb, 24);
            BSB_LIMPORT_u32(mbsb, dataOffset);
            BSB_LIMPORT_u32(mbsb, dataLen);
        }
        if (BSB_IS_ERROR(mbsb) || structSize != (isRead ? 17 : 49) || (!isRead && ctlCode != SMB2_FSCTL_PIPE_TRANSCEIVE) || dataOffset < 64)
            break;

        smb_pipe_reply(session, smb, which, &mbsb, dataOffset - 64, dataLen);
        break;
    }
    case SMB2_IOCTL: {
        // StructureSize(2)=57 Reserved(2) CtlCode(4) FileId(16) InputOffset(4) InputCount(4)
        if (BSB_REMAINING(*bsb) < *remlen) {
            return 1;
        }
        BSB mbsb;
        BSB_IMPORT_bsb(*bsb, mbsb, *remlen);
        *remlen = 0;
        *state = SMB_NETBIOS;

        uint16_t structSize = 0;
        uint32_t ctlCode = 0, inputOffset = 0, inputLen = 0;
        uint64_t persistent = 0, volatileId = 0;
        BSB_LIMPORT_u16(mbsb, structSize);
        BSB_IMPORT_skip(mbsb, 2);
        BSB_LIMPORT_u32(mbsb, ctlCode);
        BSB_LIMPORT_u64(mbsb, persistent);
        BSB_LIMPORT_u64(mbsb, volatileId);
        BSB_LIMPORT_u32(mbsb, inputOffset);
        BSB_LIMPORT_u32(mbsb, inputLen);
        if (BSB_IS_ERROR(mbsb) || structSize != 57 || ctlCode != SMB2_FSCTL_PIPE_TRANSCEIVE || inputOffset < 64)
            break;

        smb_pipe_data(session, smb, persistent ^ volatileId, &mbsb, inputOffset - 64, inputLen);
        break;
    }
    case SMB2_CREATE: {
        uint16_t  nameoffset = 0;
        uint16_t  namelen = 0;

        if (BSB_REMAINING(*bsb) < *remlen) {
            return 1;
        }
        BSB mbsb;
        BSB_IMPORT_bsb(*bsb, mbsb, *remlen);
        *remlen = 0;
        *state = SMB_NETBIOS;

        BSB_IMPORT_skip(mbsb, 44);
        BSB_LIMPORT_u16(mbsb, nameoffset);
        BSB_LIMPORT_u16(mbsb, namelen);
        if (BSB_IS_ERROR(mbsb) || nameoffset < (64 + 48)) {
            break;
        }
        nameoffset -= (64 + 48);
        BSB_IMPORT_skip(mbsb, nameoffset);

        if (!BSB_IS_ERROR(mbsb) && namelen <= BSB_REMAINING(mbsb)) {
            gsize bread, bwritten;
            GError      *error = 0;
            char *out = g_convert((char *)BSB_WORK_PTR(mbsb), namelen, "utf-8", "ucs-2le", &bread, &bwritten, &error);
            if (error) {
                LOG_RATE(5, "ERROR %s", arkime_gerror_message(error));
                g_error_free(error);
            } else {
                if (!arkime_field_string_add(fnField, session, out, -1, FALSE)) {
                    g_free(out);
                }
            }
        }

        break;
    }
    }

    return 0;
}
/******************************************************************************/
LOCAL int smb_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int remaining, int which)
{
    SMBInfo_t            *smb          = uw;
    char                 *state        = &smb->state[which];
    char                 *buf          = smb->buf[which];
    short                *buflen       = &smb->buflen[which];
    uint32_t             *remlen       = &smb->remlen[which];

#ifdef SMBDEBUG
    LOG("ENTER: remaining: %d state: %d buflen: %d remlen: %u", remaining, *state, *buflen, *remlen);
#endif

    while (remaining > 0) {
        BSB bsb;
        int done = 0;

        if (*buflen == 0) {
            BSB_INIT(bsb, data, remaining);
            data += remaining;
            remaining = 0;
        } else {
            int len = MIN(remaining, MAX_SMB_BUFFER - (*buflen));
            memcpy(buf + (*buflen), data, len);
            (*buflen) += len;
            remaining -= len;
            data += len;
            BSB_INIT(bsb, buf, *buflen);
        }

        while (!done && BSB_REMAINING(bsb) > 0) {
#ifdef SMBDEBUG
            LOG(" S: bsbremaining: %u remaining: %d state: %d buflen: %d remlen: %u done: %d", (uint32_t)BSB_REMAINING(bsb), remaining, *state, *buflen, *remlen, done);
#endif
            switch (*state) {
            case SMB_NETBIOS:
                // NetBIOS positive session response, the server's answer to a session request
                // Only from the server, not the side that asked for the session
                if (BSB_REMAINING(bsb) >= 4 && memcmp(BSB_WORK_PTR(bsb), "\x82\x00\x00\x00", 4) == 0 &&
                    ARKIME_SESSION_CAN_REPLY(session, which, smb_netbios_requests(session)))
                    arkime_session_confirm_protocol(session, "smb");

                if (BSB_REMAINING(bsb) < 5) {
                    done = 1;
                    break;
                }

                uint8_t nbType = 0;
                BSB_IMPORT_u08(bsb, nbType);
                BSB_IMPORT_u24(bsb, *remlen);
                if (nbType != 0 || *remlen < 32) {
                    // Too short to contain even a minimal SMB header; skip the bytes.
                    *state = SMB_SKIP;
                    break;
                }
                // Peek at SMBHEADER for version
                smb->version[which] = *(BSB_WORK_PTR(bsb));
                *state = SMB_SMBHEADER;
                break;
            case SMB_SKIP:
                if (BSB_REMAINING(bsb) < *remlen) {
                    *remlen -= BSB_REMAINING(bsb);
                    BSB_IMPORT_skip(bsb, BSB_REMAINING(bsb));
                } else {
                    BSB_IMPORT_skip(bsb, *remlen);
                    *remlen = 0;
                    *state = SMB_NETBIOS;
                }
                break;
            case SMB_SMBHEADER:
                if (smb->version[which] == 0xff) {
                    done = smb1_parse(session, smb, &bsb, state, remlen, which);
                } else {
                    done = smb2_parse(session, smb, &bsb, state, remlen, which);
                }
                break;
            default:
                // A command we decode needs the whole message buffered, one that
                // won't fit is skipped and the next message parsed as usual
                if (*state != SMB1_ANDX_SKIP && *remlen > MAX_SMB_BUFFER) {
                    // Large file writes are common, pipe messages are never this big
                    if (*state == SMB1_WRITE_ANDX) {
                        *state = SMB1_ANDX_SKIP;
                    } else {
                        if (*state != SMB2_WRITE && *state != SMB2_IOCTL && *state != SMB1_TRANSACTION &&
                            *state != SMB2_READ_RSP && *state != SMB2_IOCTL_RSP && *state != SMB1_READ_ANDX_RSP && *state != SMB1_TRANSACTION_RSP)
                            arkime_session_add_tag(session, "smb:message-too-long");
                        *state = SMB_SKIP;
                        break;
                    }
                }
                if (smb->version[which] == 0xff) {
                    done = smb1_parse(session, smb, &bsb, state, remlen, which);
                } else {
                    done = smb2_parse(session, smb, &bsb, state, remlen, which);
                }
            }

            // Continue with the next command of a compound or AndX chain
            if (*state == SMB_NETBIOS && smb->nextRemlen[which]) {
                *remlen = smb->nextRemlen[which];
                *state = smb->nextState[which];
                smb->nextRemlen[which] = 0;
            }

#ifdef SMBDEBUG
            LOG(" E: bsbremaining: %u remaining: %d state: %d buflen: %d remlen: %u done: %d", (uint32_t)BSB_REMAINING(bsb), remaining, *state, *buflen, *remlen, done);
#endif
        }

        if (BSB_IS_ERROR(bsb)) {
            arkime_parsers_unregister(session, smb);
            return 0;
        }

        if (BSB_REMAINING(bsb) > 0 && BSB_WORK_PTR(bsb) != (uint8_t *)buf) {
#ifdef SMBDEBUG
            //LOG("  Moving data %ld %s", BSB_REMAINING(bsb), arkime_session_id_string(session->protocol, session->addr1, session->port1, session->addr2, session->port2));
#endif
            if (BSB_REMAINING(bsb) > MAX_SMB_BUFFER) {
                LOG("WARNING - Not enough room to parse SMB packet of size %u", (uint32_t)BSB_REMAINING(bsb));
                arkime_parsers_unregister(session, smb);
                return 0;
            }
            memmove(buf, BSB_WORK_PTR(bsb), BSB_REMAINING(bsb));
        }
        *buflen = BSB_REMAINING(bsb);
    }
    return 0;
}
/******************************************************************************/
LOCAL void smb_free(ArkimeSession_t UNUSED(*session), void *uw)
{
    SMBInfo_t            *smb          = uw;

    for (int i = 0; i < smb->dialectsLen; i++) {
        g_free(smb->dialects[i]);
    }

    for (int i = 0; i < smb->pipesNum; i++) {
        g_free(smb->pipes[i].dcerpc);
    }

    ARKIME_TYPE_FREE(SMBInfo_t, smb);
}
/******************************************************************************/
LOCAL void smb_register(ArkimeSession_t *session)
{
    if (arkime_session_has_protocol(session, "smb"))
        return;

    arkime_session_add_protocol(session, "smb");

    SMBInfo_t            *smb          = ARKIME_TYPE_ALLOC0(SMBInfo_t);

    arkime_parsers_register(session, smb_parser, smb, smb_free);
}
/******************************************************************************/
LOCAL void smb_classify(ArkimeSession_t *session, const uint8_t *data, int UNUSED(len), int UNUSED(which), void *UNUSED(uw))
{
    if (data[4] != 0xff && data[4] != 0xfe)
        return;

    smb_register(session);
}
/******************************************************************************/
// NetBIOS session request, SMB over TCP/139 starts with this instead of an SMB message
LOCAL void smb_nbss_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (len < 72 || data[4] != 0x20)
        return;

    smb_register(session);
}
/******************************************************************************/
void arkime_parser_init()
{
    shareField = arkime_field_define("smb", "termfield",
                                     "smb.share", "Share", "smb.share",
                                     "SMB shares connected to",
                                     ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                     (char *)NULL);

    fnField = arkime_field_define("smb", "termfield",
                                  "smb.fn", "Filename", "smb.filename",
                                  "SMB files opened, created, deleted",
                                  ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                  (char *)NULL);

    osField = arkime_field_define("smb", "termfield",
                                  "smb.os", "OS", "smb.os",
                                  "SMB OS information",
                                  ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                  (char *)NULL);

    domainField = arkime_field_define("smb", "termfield",
                                      "smb.domain", "Domain", "smb.domain",
                                      "SMB domain",
                                      ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    verField = arkime_field_define("smb", "termfield",
                                   "smb.ver", "Version", "smb.version",
                                   "SMB Version information",
                                   ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                   (char *)NULL);

    dialectField = arkime_field_define("smb", "termfield",
                                       "smb.dialect", "Dialect", "smb.dialect",
                                       "SMB Dialect information",
                                       ARKIME_FIELD_TYPE_STR,  0,
                                       (char *)NULL);

    userField = arkime_field_define("smb", "termfield",
                                    "smb.user", "User", "smb.user",
                                    "SMB User",
                                    ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                    "category", "user",
                                    (char *)NULL);

    hostField = arkime_field_define("smb", "termfield",
                                    "host.smb", "SMB Host", "smb.host",
                                    "SMB Host name",
                                    ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                    "category", "host",
                                    "aliases", "[\"smb.host\"]",
                                    (char *)NULL);

    arkime_field_define("smb", "lotextfield",
                        "host.smb.tokens", "Hostname Tokens", "smb.hostTokens",
                        "SMB Host Tokens",
                        ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_FAKE,
                        "aliases", "[\"smb.host.tokens\"]",
                        (char *)NULL);

    dcerpcPipeFunc = arkime_parsers_get_named_func("dcerpc_smb_pipe");

    arkime_parsers_classifier_register_tcp("smb", NULL, 5, (uint8_t *)"SMB", 3, smb_classify);
    arkime_parsers_classifier_register_tcp("smb", NULL, 0, (uint8_t *)"\x81\x00", 2, smb_nbss_classify);
}
