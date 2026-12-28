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
LOCAL  int statusField;
LOCAL  int fnDeletedField;
LOCAL  int fnRenamedField;

LOCAL  uint32_t dcerpcPipeFunc;

#define MAX_SMB_BUFFER 8192
#define MAX_SMB1_DIALECTS 10
#define MAX_SMB_PIPES 8
#define MAX_SMB_TREES 16
#define MAX_SMB_CONNECTS 4
#define MAX_SMB_OPS 32
#define MAX_SMB_OPENS 64
#define MAX_SMB_LOGINS 8
#define MAX_SMB_NAME 1024

typedef struct {
    uint64_t           fid[2];       // persistent and volatile, SMB1 only has the first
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

// A file opened, so a delete of its handle can be named
typedef struct {
    uint64_t           fid[2];       // persistent and volatile
    char              *name;
} SMBOpen_t;

// A create, delete or rename request, it only counts when its reply says it worked
typedef struct {
    uint64_t           mid;
    char              *name;         // the file, or the new name for a rename
    uint8_t            type;
    uint8_t            deleted;      // a create that deletes the file when it is closed
} SMBOp_t;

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
    SMBOp_t            ops[MAX_SMB_OPS];
    SMBOpen_t          opens[MAX_SMB_OPENS];
    uint64_t           ntlmMid[MAX_SMB_LOGINS]; // the session setups with an NTLM answer
    char              *lastName;     // the file the first SMB2 command of this compound is about, a related command in the compound is about it
    uint8_t            opsNext;
    uint8_t            opensNext;
    uint8_t            ntlmNext;
    uint8_t            ntlmAuth;     // bit n is set when ntlmMid[n] is, its reply says if the login worked
    uint8_t            related;      // the sides whose current SMB2 command is a related one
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
#define SMB1_RENAME            30
#define SMB1_NT_RENAME         31
#define SMB2_SET_INFO          32
#define SMB2_CREATE_RSP        33

// Types of SMBOp_t
#define SMB_OP_NONE             0
#define SMB_OP_CREATE           1
#define SMB_OP_DELETE           2
#define SMB_OP_RENAME           3

#define SMB_CREATE_DELETE_ON_CLOSE 0x00001000

// SMB2 SET_INFO file information classes
#define SMB2_FILE_RENAME          10
#define SMB2_FILE_DISPOSITION     13
#define SMB2_FILE_DISPOSITION_EX  64
#define SMB2_FILE_RENAME_EX       65

#define SMB_STATUS_PENDING                  0x00000103
#define SMB_STATUS_MORE_PROCESSING_REQUIRED 0xc0000016

#define SMB2_FSCTL_PIPE_TRANSCEIVE 0x0011c017
#define SMB1_TRANS_NMPIPE          0x0026

// SMB1 Flags
#define SMB1_FLAGS_REPLY       0x80
#define SMB1_FLAGS2_UNICODE    0x8000
#define SMB1_FLAGS2_NT_STATUS  0x4000

// SMB2 Flags
#define SMB2_FLAGS_SERVER_TO_REDIR 0x00000001
#define SMB2_FLAGS_RELATED         0x00000004

LOCAL const struct {
    uint32_t    status;
    const char *name;
} smbStatuses[] = {
    {0xc0000001, "STATUS_UNSUCCESSFUL"},
    {0xc0000002, "STATUS_NOT_IMPLEMENTED"},
    {0xc0000003, "STATUS_INVALID_INFO_CLASS"},
    {0xc0000004, "STATUS_INFO_LENGTH_MISMATCH"},
    {0xc0000008, "STATUS_INVALID_HANDLE"},
    {0xc000000d, "STATUS_INVALID_PARAMETER"},
    {0xc000000e, "STATUS_NO_SUCH_DEVICE"},
    {0xc000000f, "STATUS_NO_SUCH_FILE"},
    {0xc0000010, "STATUS_INVALID_DEVICE_REQUEST"},
    {0xc0000011, "STATUS_END_OF_FILE"},
    {0xc0000022, "STATUS_ACCESS_DENIED"},
    {0xc0000023, "STATUS_BUFFER_TOO_SMALL"},
    {0xc0000033, "STATUS_OBJECT_NAME_INVALID"},
    {0xc0000034, "STATUS_OBJECT_NAME_NOT_FOUND"},
    {0xc0000035, "STATUS_OBJECT_NAME_COLLISION"},
    {0xc000003a, "STATUS_OBJECT_PATH_NOT_FOUND"},
    {0xc0000043, "STATUS_SHARING_VIOLATION"},
    {0xc0000054, "STATUS_FILE_LOCK_CONFLICT"},
    {0xc0000055, "STATUS_LOCK_NOT_GRANTED"},
    {0xc0000056, "STATUS_DELETE_PENDING"},
    {0xc0000061, "STATUS_PRIVILEGE_NOT_HELD"},
    {0xc0000064, "STATUS_NO_SUCH_USER"},
    {0xc000006a, "STATUS_WRONG_PASSWORD"},
    {0xc000006d, "STATUS_LOGON_FAILURE"},
    {0xc000006e, "STATUS_ACCOUNT_RESTRICTION"},
    {0xc000006f, "STATUS_INVALID_LOGON_HOURS"},
    {0xc0000070, "STATUS_INVALID_WORKSTATION"},
    {0xc0000071, "STATUS_PASSWORD_EXPIRED"},
    {0xc0000072, "STATUS_ACCOUNT_DISABLED"},
    {0xc000007e, "STATUS_RANGE_NOT_LOCKED"},
    {0xc000007f, "STATUS_DISK_FULL"},
    {0xc000009a, "STATUS_INSUFFICIENT_RESOURCES"},
    {0xc00000ac, "STATUS_PIPE_NOT_AVAILABLE"},
    {0xc00000ae, "STATUS_PIPE_BUSY"},
    {0xc00000b0, "STATUS_PIPE_DISCONNECTED"},
    {0xc00000b5, "STATUS_IO_TIMEOUT"},
    {0xc00000ba, "STATUS_FILE_IS_A_DIRECTORY"},
    {0xc00000bb, "STATUS_NOT_SUPPORTED"},
    {0xc00000c9, "STATUS_NETWORK_NAME_DELETED"},
    {0xc00000ca, "STATUS_NETWORK_ACCESS_DENIED"},
    {0xc00000cc, "STATUS_BAD_NETWORK_NAME"},
    {0xc00000d0, "STATUS_REQUEST_NOT_ACCEPTED"},
    {0xc0000101, "STATUS_DIRECTORY_NOT_EMPTY"},
    {0xc0000103, "STATUS_NOT_A_DIRECTORY"},
    {0xc0000120, "STATUS_CANCELLED"},
    {0xc0000121, "STATUS_CANNOT_DELETE"},
    {0xc0000128, "STATUS_FILE_CLOSED"},
    {0xc000014b, "STATUS_PIPE_BROKEN"},
    {0xc000015b, "STATUS_LOGON_TYPE_NOT_GRANTED"},
    {0xc000018d, "STATUS_TRUSTED_RELATIONSHIP_FAILURE"},
    {0xc0000193, "STATUS_ACCOUNT_EXPIRED"},
    {0xc0000203, "STATUS_USER_SESSION_DELETED"},
    {0xc0000205, "STATUS_INSUFF_SERVER_RESOURCES"},
    {0xc0000224, "STATUS_PASSWORD_MUST_CHANGE"},
    {0xc0000225, "STATUS_NOT_FOUND"},
    {0xc0000234, "STATUS_ACCOUNT_LOCKED_OUT"},
    {0xc0000257, "STATUS_PATH_NOT_COVERED"},
    {0xc0000275, "STATUS_NOT_A_REPARSE_POINT"},
    {0xc000035c, "STATUS_NETWORK_SESSION_EXPIRED"},
    {0xc0000388, "STATUS_DOWNGRADE_DETECTED"}
};

/******************************************************************************/
// The errors a server replied with, not the warnings and other statuses
LOCAL void smb_add_status(ArkimeSession_t *session, uint32_t status)
{
    if ((status >> 30) != 3 || status == SMB_STATUS_MORE_PROCESSING_REQUIRED)
        return;

    for (int i = 0; i < ARRAY_LEN(smbStatuses); i++) {
        if (smbStatuses[i].status == status) {
            arkime_field_string_add(statusField, session, smbStatuses[i].name, -1, TRUE);
            return;
        }
    }

    char str[12];
    snprintf(str, sizeof(str), "0x%08x", status);
    arkime_field_string_add(statusField, session, str, 10, TRUE);
}
/******************************************************************************/
// A file name as utf-8, NULL when there isn't a usable one. Stops at a NUL.
LOCAL char *smb_name(const uint8_t *buf, int len, gboolean unicode)
{
    if (unicode) {
        int n = 0;
        while (n + 2 <= len && (buf[n] || buf[n + 1]))
            n += 2;
        if (n == 0 || n > MAX_SMB_NAME * 2)
            return NULL;
        return g_convert((const char *)buf, n, "utf-8", "utf-16le", NULL, NULL, NULL);
    }

    const int n = strnlen((const char *)buf, len);
    if (n == 0 || n > MAX_SMB_NAME)
        return NULL;
    return g_strndup((const char *)buf, n);
}
/******************************************************************************/
// Wait for the reply to a create, delete or rename. Takes name.
LOCAL void smb_op_add(SMBInfo_t *smb, uint64_t mid, int type, char *name, gboolean deleted)
{
    if (!name)
        return;

    int i;
    for (i = 0; i < MAX_SMB_OPS && smb->ops[i].type != SMB_OP_NONE; i++);
    // A create is the least of a loss
    if (i == MAX_SMB_OPS)
        for (i = 0; i < MAX_SMB_OPS && (smb->ops[i].type != SMB_OP_CREATE || smb->ops[i].deleted); i++);
    if (i == MAX_SMB_OPS) {
        i = smb->opsNext;
        smb->opsNext = (i + 1) % MAX_SMB_OPS;
    }

    g_free(smb->ops[i].name);
    smb->ops[i].mid = mid;
    smb->ops[i].type = type;
    smb->ops[i].name = name;
    smb->ops[i].deleted = deleted;
}
/******************************************************************************/
LOCAL SMBOpen_t *smb_open_find(SMBInfo_t *smb, const uint64_t *fid)
{
    for (int i = 0; i < MAX_SMB_OPENS; i++) {
        if (smb->opens[i].name && smb->opens[i].fid[0] == fid[0] && smb->opens[i].fid[1] == fid[1])
            return &smb->opens[i];
    }
    return NULL;
}
/******************************************************************************/
// The reply to a request, fid is what a create opened or NULL
LOCAL void smb_op_reply(ArkimeSession_t *session, SMBInfo_t *smb, uint64_t mid, uint32_t status, const uint64_t *fid)
{
    int i;
    for (i = 0; i < MAX_SMB_OPS && (smb->ops[i].type == SMB_OP_NONE || smb->ops[i].mid != mid); i++);
    if (i == MAX_SMB_OPS || status == SMB_STATUS_PENDING)
        return;

    SMBOp_t *op = &smb->ops[i];
    if (status == 0) {
        if (op->type == SMB_OP_DELETE || op->deleted)
            arkime_field_string_add(fnDeletedField, session, op->name, -1, TRUE);
        else if (op->type == SMB_OP_RENAME)
            arkime_field_string_add(fnRenamedField, session, op->name, -1, TRUE);

        if (op->type == SMB_OP_CREATE && fid) {
            // The server can use the id of a closed file again
            SMBOpen_t *file = smb_open_find(smb, fid);
            if (!file) {
                file = &smb->opens[smb->opensNext];
                smb->opensNext = (smb->opensNext + 1) % MAX_SMB_OPENS;
            }
            g_free(file->name);
            file->fid[0] = fid[0];
            file->fid[1] = fid[1];
            file->name = op->name;
            op->name = NULL;
        }
    }
    g_free(op->name);
    op->name = NULL;
    op->type = SMB_OP_NONE;
}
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
LOCAL void smb_security_blob(ArkimeSession_t *session, SMBInfo_t *smb, uint64_t mid, const uint8_t *data, int len)
{
    uint32_t alen = 0;
    const uint8_t *value = arkime_parsers_spnego_ntlmssp(data, len, &alen);
    if (!value)
        return;

    /* The shared decoder fills the global ntlm.* fields */
    if (arkime_parsers_ntlm_decode(session, value, alen) == 3) {
        smb->ntlmAuth |= 1 << smb->ntlmNext;
        smb->ntlmMid[smb->ntlmNext] = mid;
        smb->ntlmNext = (smb->ntlmNext + 1) % MAX_SMB_LOGINS;
    }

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
    case 0x07:
        return SMB1_RENAME;
    case 0xa5:
        return SMB1_NT_RENAME;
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
LOCAL void **smb_pipe_dcerpc(SMBInfo_t *smb, const uint64_t *fid, const uint8_t *data)
{
    int i;
    for (i = 0; i < smb->pipesNum; i++) {
        if (smb->pipes[i].fid[0] == fid[0] && smb->pipes[i].fid[1] == fid[1])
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
    smb->pipes[i].fid[0] = fid[0];
    smb->pipes[i].fid[1] = fid[1];
    return &smb->pipes[i].dcerpc;
}
/******************************************************************************/
// Data written to a named pipe, offset is from the start of msg
LOCAL void smb_pipe_data(ArkimeSession_t *session, SMBInfo_t *smb, const uint64_t *fid, const BSB *msg, uint32_t offset, uint32_t len)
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
// The reply to a session setup with the NTLM answer says if the login worked
LOCAL void smb_session_reply(ArkimeSession_t *session, SMBInfo_t *smb, gboolean setup, uint64_t mid, uint32_t status)
{
    if (!setup || !smb->ntlmAuth || status == SMB_STATUS_PENDING || status == SMB_STATUS_MORE_PROCESSING_REQUIRED)
        return;
    for (int i = 0; i < MAX_SMB_LOGINS; i++) {
        if (smb->ntlmAuth & (1 << i) && smb->ntlmMid[i] == mid) {
            arkime_parsers_ntlm_result(session, status == 0);
            smb->ntlmAuth &= ~(1 << i);
            return;
        }
    }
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
        uint16_t tid = 0, pid = 0, uid = 0, mid16 = 0;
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
        BSB_LIMPORT_u16(*bsb, pid);
        BSB_LIMPORT_u16(*bsb, uid);
        BSB_LIMPORT_u16(*bsb, mid16);
        // Processes can use the same mid
        const uint64_t mid = ((uint32_t)pid << 16) | mid16;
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

            // Without the flag it is a DOS error, 0 is still success
            if (smb_is_server(session, smb, which)) {
                if (smb->flags2[which] & SMB1_FLAGS2_NT_STATUS)
                    smb_add_status(session, status);
                smb_session_reply(session, smb, cmd == 0x73, mid, status);
                smb_op_reply(session, smb, mid, status, NULL);
            }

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
        // WordCount(1) AndX(4) Reserved(1) NameLength(2) Flags(4) RootDirectoryFID(4) DesiredAccess(4) AllocationSize(8)
        // ExtFileAttributes(4) ShareAccess(4) CreateDisposition(4) CreateOptions(4)
        const gboolean isCreate = *state == SMB1_CREATE_ANDX;
        smb1_andx_next(smb, bsb, remlen, which);
        BSB mbsb; // clamp parsing to this message so bogus lengths can't reach the next one
        BSB_IMPORT_bsb(*bsb, mbsb, *remlen);
        *remlen = 0;
        *state = SMB_NETBIOS;

        int wordcount = 0;
        uint32_t options = 0;
        if (isCreate && BSB_REMAINING(mbsb) > 48) {
            BSB obsb = mbsb;
            BSB_IMPORT_skip(obsb, 40);
            BSB_LIMPORT_u32(obsb, options);
        }
        BSB_IMPORT_u08(mbsb, wordcount);
        BSB_IMPORT_skip(mbsb, wordcount * 2 + 2);
        // Only UTF-16 names are aligned
        if (smb->flags2[which] & SMB1_FLAGS2_UNICODE)
            BSB_IMPORT_skip(mbsb, 1);
        if (BSB_IS_ERROR(mbsb))
            break;
        smb_add_string(session, fnField, (char *)BSB_WORK_PTR(mbsb), BSB_REMAINING(mbsb), smb->flags2[which] & SMB1_FLAGS2_UNICODE);
        if (options & SMB_CREATE_DELETE_ON_CLOSE)
            smb_op_add(smb, smb->mid[which], SMB_OP_CREATE, smb_name(BSB_WORK_PTR(mbsb), BSB_REMAINING(mbsb), (smb->flags2[which] & SMB1_FLAGS2_UNICODE) != 0), TRUE);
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
        if (BSB_IS_ERROR(mbsb))
            break;
        smb_add_string(session, fnField, (char *)BSB_WORK_PTR(mbsb), BSB_REMAINING(mbsb), smb->flags2[which] & SMB1_FLAGS2_UNICODE);
        smb_op_add(smb, smb->mid[which], SMB_OP_DELETE, smb_name(BSB_WORK_PTR(mbsb), BSB_REMAINING(mbsb), (smb->flags2[which] & SMB1_FLAGS2_UNICODE) != 0), FALSE);
        break;
    }
    case SMB1_RENAME:
    case SMB1_NT_RENAME: {
        // RENAME: WordCount(1)=1 SearchAttributes(2) ByteCount(2)
        // NT_RENAME: WordCount(1)=4 SearchAttributes(2) InformationLevel(2) Reserved(4) ByteCount(2)
        // then BufferFormat1(1) OldFileName BufferFormat2(1) NewFileName, NUL terminated
        if (BSB_REMAINING(*bsb) < *remlen) {
            return 1;
        }
        const gboolean unicode = (smb->flags2[which] & SMB1_FLAGS2_UNICODE) != 0;
        BSB mbsb;
        BSB_IMPORT_bsb(*bsb, mbsb, *remlen);
        *remlen = 0;
        *state = SMB_NETBIOS;

        int wordcount = 0;
        BSB_IMPORT_u08(mbsb, wordcount);
        BSB_IMPORT_skip(mbsb, wordcount * 2 + 2);

        for (int i = 0; i < 2; i++) {
            BSB_IMPORT_skip(mbsb, 1);
            // The block starts at an even offset from the header, UTF-16 names are aligned
            if (unicode && BSB_POSITION(mbsb) % 2 != 0)
                BSB_IMPORT_skip(mbsb, 1);
            if (BSB_IS_ERROR(mbsb) || BSB_REMAINING(mbsb) == 0)
                break;

            const uint8_t *start2 = BSB_WORK_PTR(mbsb);
            const int remaining = BSB_REMAINING(mbsb);
            int n = 0;
            const int cw = unicode ? 2 : 1;
            while (n + cw <= remaining && (start2[n] || (unicode && start2[n + 1])))
                n += cw;

            smb_add_string(session, fnField, (const char *)start2, n, unicode);
            if (i == 1)
                smb_op_add(smb, smb->mid[which], SMB_OP_RENAME, smb_name(start2, n, unicode), FALSE);
            BSB_IMPORT_skip(mbsb, MIN(n + cw, remaining));
        }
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
            smb_security_blob(session, smb, smb->mid[which], BSB_WORK_PTR(mbsb), securitylen);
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
            smb_security_blob(session, smb, smb->mid[which], BSB_WORK_PTR(mbsb), securitylen);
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

        const uint64_t pipeFid[2] = {fid, 0};
        smb_pipe_data(session, smb, pipeFid, &mbsb, dataOffset - blockOffset, dataLen);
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

        const uint64_t pipeFid[2] = {fid, 0};
        smb_pipe_data(session, smb, pipeFid, &mbsb, dataOffset - blockOffset, dataLen);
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
// Keep the name of the file a command is about for the related ones after it, bsb is after the header
LOCAL void smb2_compound_start(SMBInfo_t *smb, uint16_t cmd, const BSB *bsb)
{
    // Where the FileId is in CLOSE, FLUSH, READ, WRITE, LOCK, IOCTL, QUERY_DIRECTORY, CHANGE_NOTIFY, QUERY_INFO and SET_INFO
    static const uint8_t fidOffset[0x12] = {[6] = 8, [7] = 8, [8] = 16, [9] = 16, [10] = 8, [11] = 8, [14] = 8, [15] = 8, [16] = 24, [17] = 16};

    g_clear_pointer(&smb->lastName, g_free);
    if (cmd >= ARRAY_LEN(fidOffset) || !fidOffset[cmd])
        return;

    BSB fbsb = *bsb;
    uint64_t fid[2] = {0, 0};
    BSB_IMPORT_skip(fbsb, fidOffset[cmd]);
    BSB_LIMPORT_u64(fbsb, fid[0]);
    BSB_LIMPORT_u64(fbsb, fid[1]);
    const SMBOpen_t *file = BSB_IS_ERROR(fbsb) ? NULL : smb_open_find(smb, fid);
    if (file)
        smb->lastName = g_strdup(file->name);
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
        if (flags & SMB2_FLAGS_RELATED) {
            smb->related |= 1 << which;
        } else {
            smb->related &= ~(1 << which);
            smb->tid[which] = tid;
            smb->sid[which] = sid;
        }

        if ((flags & SMB2_FLAGS_SERVER_TO_REDIR) == 0) {
            smb->requestSides |= 1 << which;
            if (!(smb->related & (1 << which)))
                smb2_compound_start(smb, cmd, bsb);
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
            case 0x11:
                *state = SMB2_SET_INFO;
                break;
            default:
                *state = SMB_SKIP;
            }
        } else {
            if (memcmp(start, "\xfeSMB", 4) == 0 && smb_is_server(session, smb, which)) {
                arkime_session_confirm_protocol(session, "smb");
                smb_add_status(session, status);
                smb_session_reply(session, smb, cmd == 0x01, mid, status);
                if (cmd != 0x05 || status != 0)
                    smb_op_reply(session, smb, mid, status, NULL);
            }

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
            case 0x05:
                *state = status == 0 && smb_is_server(session, smb, which) ? SMB2_CREATE_RSP : SMB_SKIP;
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
            smb_security_blob(session, smb, smb->mid[which], BSB_WORK_PTR(mbsb), secLen);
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

        const uint64_t pipeFid[2] = {persistent, volatileId};
        smb_pipe_data(session, smb, pipeFid, &mbsb, dataOffset - 64, dataLen);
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

        const uint64_t pipeFid[2] = {persistent, volatileId};
        smb_pipe_data(session, smb, pipeFid, &mbsb, inputOffset - 64, inputLen);
        break;
    }
    case SMB2_CREATE_RSP: {
        // StructureSize(2)=89 OplockLevel(1) Flags(1) CreateAction(4) times(32) AllocationSize(8) EndOfFile(8) FileAttributes(4) Reserved(4) FileId(16)
        if (BSB_REMAINING(*bsb) < *remlen) {
            return 1;
        }
        BSB mbsb;
        BSB_IMPORT_bsb(*bsb, mbsb, *remlen);
        *remlen = 0;
        *state = SMB_NETBIOS;

        uint64_t fid[2] = {0, 0};
        BSB_IMPORT_skip(mbsb, 64);
        BSB_LIMPORT_u64(mbsb, fid[0]);
        BSB_LIMPORT_u64(mbsb, fid[1]);
        smb_op_reply(session, smb, smb->mid[which], 0, BSB_IS_ERROR(mbsb) ? NULL : fid);
        break;
    }
    case SMB2_SET_INFO: {
        // StructureSize(2)=33 InfoType(1) FileInfoClass(1) BufferLength(4) BufferOffset(2) Reserved(2) AdditionalInformation(4) FileId(16)
        if (BSB_REMAINING(*bsb) < *remlen) {
            return 1;
        }
        BSB mbsb;
        BSB_IMPORT_bsb(*bsb, mbsb, *remlen);
        *remlen = 0;
        *state = SMB_NETBIOS;

        uint8_t  infoType = 0, infoClass = 0;
        uint16_t structSize = 0, infoOffset = 0;
        uint32_t infoLen = 0;
        uint64_t fid[2] = {0, 0};
        BSB_LIMPORT_u16(mbsb, structSize);
        BSB_IMPORT_u08(mbsb, infoType);
        BSB_IMPORT_u08(mbsb, infoClass);
        BSB_LIMPORT_u32(mbsb, infoLen);
        BSB_LIMPORT_u16(mbsb, infoOffset);
        BSB_IMPORT_skip(mbsb, 6);
        BSB_LIMPORT_u64(mbsb, fid[0]);
        BSB_LIMPORT_u64(mbsb, fid[1]);
        if (BSB_IS_ERROR(mbsb) || structSize != 33 || infoType != 1 || infoOffset < 64 + 32)
            break;

        BSB_IMPORT_skip(mbsb, infoOffset - (64 + 32));
        if (BSB_IS_ERROR(mbsb) || infoLen > BSB_REMAINING(mbsb) || infoLen == 0)
            break;

        const uint8_t *info = BSB_WORK_PTR(mbsb);
        if (infoClass == SMB2_FILE_DISPOSITION || infoClass == SMB2_FILE_DISPOSITION_EX) {
            if ((info[0] & 0x01) == 0)
                break;
            // A file id of all ones is the one a create before it in the compound opens
            const gboolean compound = (smb->related & (1 << which)) && fid[0] == UINT64_MAX && fid[1] == UINT64_MAX;
            const SMBOpen_t *file = compound ? NULL : smb_open_find(smb, fid);
            smb_op_add(smb, smb->mid[which], SMB_OP_DELETE, g_strdup(compound ? smb->lastName : (file ? file->name : NULL)), FALSE);
        } else if ((infoClass == SMB2_FILE_RENAME || infoClass == SMB2_FILE_RENAME_EX) && infoLen >= 20) {
            // ReplaceIfExists or Flags(4) Reserved(4) RootDirectory(8) FileNameLength(4) FileName
            const uint32_t nameLen = info[16] | info[17] << 8 | info[18] << 16 | (uint32_t)info[19] << 24;
            if (nameLen <= infoLen - 20) {
                char *name = smb_name(info + 20, nameLen, TRUE);
                if (name) {
                    arkime_field_string_add(fnField, session, name, -1, TRUE);
                    smb_op_add(smb, smb->mid[which], SMB_OP_RENAME, name, FALSE);
                }
            }
        }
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

        uint32_t  options = 0;
        BSB_IMPORT_skip(mbsb, 40);
        BSB_LIMPORT_u32(mbsb, options);
        BSB_LIMPORT_u16(mbsb, nameoffset);
        BSB_LIMPORT_u16(mbsb, namelen);
        if (BSB_IS_ERROR(mbsb) || nameoffset < (64 + 48)) {
            break;
        }
        nameoffset -= (64 + 48);
        BSB_IMPORT_skip(mbsb, nameoffset);

        if (!BSB_IS_ERROR(mbsb) && namelen <= BSB_REMAINING(mbsb)) {
            g_free(smb->lastName);
            smb->lastName = smb_name(BSB_WORK_PTR(mbsb), namelen, TRUE);
            smb_op_add(smb, smb->mid[which], SMB_OP_CREATE, g_strdup(smb->lastName), (options & SMB_CREATE_DELETE_ON_CLOSE) != 0);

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
                            *state != SMB2_READ_RSP && *state != SMB2_IOCTL_RSP && *state != SMB2_SET_INFO && *state != SMB1_READ_ANDX_RSP && *state != SMB1_TRANSACTION_RSP)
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

    for (int i = 0; i < MAX_SMB_OPS; i++) {
        g_free(smb->ops[i].name);
    }

    for (int i = 0; i < MAX_SMB_OPENS; i++) {
        g_free(smb->opens[i].name);
    }
    g_free(smb->lastName);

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

    fnDeletedField = arkime_field_define("smb", "termfield",
                                         "smb.fn.deleted", "Deleted Filename", "smb.filenameDeleted",
                                         "SMB files deleted, when the server said it worked",
                                         ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                         (char *)NULL);

    fnRenamedField = arkime_field_define("smb", "termfield",
                                         "smb.fn.renamed", "Renamed Filename", "smb.filenameRenamed",
                                         "The new names of SMB files renamed, when the server said it worked",
                                         ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                         (char *)NULL);

    statusField = arkime_field_define("smb", "termfield",
                                      "smb.status", "Error Status", "smb.status",
                                      "The errors an SMB server replied with, like STATUS_ACCESS_DENIED",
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
