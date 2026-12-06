/* Copyright 2021 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * NFS, registered as the rpc sub parser for program 100003. rpc.c owns the
 * framing and hands over the whole RPC message, starting at the xid.
 *
 * Procedure numbers come from Wireshark's nfs2_proc_vals and nfs3_proc_vals.
 * Version 4 puts every operation inside a COMPOUND, so only the procedure
 * itself is named for it, not the operations in the batch.
 *
 * File names are read out of version 3 calls only. Version 2 encodes its file
 * handle as a fixed 32 byte opaque where version 3 gives it a length, and the
 * version 4 names are inside a COMPOUND, so neither is walked here.
 */
#include <string.h>
#include "arkimeconfig.h"
#include "arkime.h"

extern ArkimeConfig_t        config;

LOCAL  int versionField;
LOCAL  int procedureField;
LOCAL  int procedureNameField;
LOCAL  int filenameField;

/* xid(4) msg_type(4) rpcvers(4) prog(4) vers(4) proc(4) */
#define NFS_RPC_VERS_OFF    16
#define NFS_RPC_PROC_OFF    20
#define NFS_RPC_CRED_OFF    24

/* An NFS file name is a string<>, and the protocol caps a component at 255 */
#define NFS_MAX_NAME        255

/******************************************************************************/
LOCAL const char *nfs2_proc_name(uint32_t proc)
{
    static const char *names[] = {
        "NULL", "GETATTR", "SETATTR", "ROOT", "LOOKUP", "READLINK", "READ",
        "WRITECACHE", "WRITE", "CREATE", "REMOVE", "RENAME", "LINK", "SYMLINK",
        "MKDIR", "RMDIR", "READDIR", "STATFS"
    };

    return proc < sizeof(names) / sizeof(names[0]) ? names[proc] : NULL;
}
/******************************************************************************/
LOCAL const char *nfs3_proc_name(uint32_t proc)
{
    static const char *names[] = {
        "NULL", "GETATTR", "SETATTR", "LOOKUP", "ACCESS", "READLINK", "READ",
        "WRITE", "CREATE", "MKDIR", "SYMLINK", "MKNOD", "REMOVE", "RMDIR",
        "RENAME", "LINK", "READDIR", "READDIRPLUS", "FSSTAT", "FSINFO",
        "PATHCONF", "COMMIT"
    };

    return proc < sizeof(names) / sizeof(names[0]) ? names[proc] : NULL;
}
/******************************************************************************/
LOCAL const char *nfs4_proc_name(uint32_t proc)
{
    switch (proc) {
    case 0:
        return "NULL";
    case 1:
        return "COMPOUND";
    default:
        return NULL;
    }
}
/******************************************************************************/
/* TRUE when a version 3 procedure's arguments start with a diropargs3, a file
 * handle and then the name inside that directory. RENAME carries two of them,
 * the from and the to. LINK is left out: it puts a file handle in front of
 * its diropargs3, so the name isn't where this expects it. */
LOCAL int nfs3_diropargs_count(uint32_t proc)
{
    switch (proc) {
    case 3:  /* LOOKUP */
    case 8:  /* CREATE */
    case 9:  /* MKDIR */
    case 10: /* SYMLINK */
    case 11: /* MKNOD */
    case 12: /* REMOVE */
    case 13: /* RMDIR */
        return 1;
    case 14: /* RENAME */
        return 2;
    default:
        return 0;
    }
}
/******************************************************************************/
LOCAL uint32_t nfs_u32(const uint8_t *data)
{
    return ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) | ((uint32_t)data[2] << 8) | data[3];
}
/******************************************************************************/
/* XDR rounds every variable length field up to a multiple of four */
LOCAL int nfs_xdr_roundup(uint32_t len)
{
    return (int)((len + 3) & ~3u);
}
/******************************************************************************/
/* Step over one XDR opaque or string: a four byte length and that many bytes,
 * padded out to four. Returns the new offset, or -1 when it runs off the end. */
LOCAL int nfs_skip_opaque(const uint8_t *data, int len, int offset, uint32_t max)
{
    if (offset < 0 || offset + 4 > len)
        return -1;

    const uint32_t n = nfs_u32(data + offset);

    if (n > max)
        return -1;

    const int next = offset + 4 + nfs_xdr_roundup(n);

    return next > len ? -1 : next;
}
/******************************************************************************/
/* The credential and the verifier each have a flavor, a length, and that many
 * bytes. Returns the offset of the procedure arguments, or -1. */
LOCAL int nfs_skip_auth(const uint8_t *data, int len, int offset)
{
    for (int i = 0; i < 2; i++) {
        if (offset + 4 > len)
            return -1;

        offset += 4; /* flavor */

        /* RFC 5531 caps an opaque_auth body at 400 bytes */
        offset = nfs_skip_opaque(data, len, offset, 400);

        if (offset < 0)
            return -1;
    }

    return offset;
}
/******************************************************************************/
/* A name is kept only when every byte of it is printable. A file handle is
 * opaque bytes and a short one can be mistaken for a length, so a name full
 * of control characters means the walk has lost its place. */
LOCAL gboolean nfs_printable(const uint8_t *data, uint32_t len)
{
    for (uint32_t i = 0; i < len; i++) {
        if (data[i] < 0x20 || data[i] > 0x7e)
            return FALSE;
    }

    return TRUE;
}
/******************************************************************************/
/* One diropargs3: the directory's file handle, then the name in it. Returns
 * the offset after the pair, or -1. */
LOCAL int nfs3_diropargs(ArkimeSession_t *session, const uint8_t *data, int len, int offset)
{
    /* nfs_fh3 is an opaque the protocol caps at 64 bytes */
    offset = nfs_skip_opaque(data, len, offset, 64);

    if (offset < 0 || offset + 4 > len)
        return -1;

    const uint32_t nameLen = nfs_u32(data + offset);

    if (nameLen < 1 || nameLen > NFS_MAX_NAME || offset + 4 + (int)nameLen > len)
        return -1;

    if (nfs_printable(data + offset + 4, nameLen))
        arkime_field_string_add(filenameField, session, (const char *)data + offset + 4, nameLen, TRUE);

    return offset + 4 + nfs_xdr_roundup(nameLen);
}
/******************************************************************************/
LOCAL int nfs_rpc_sub(ArkimeSession_t *session, void *UNUSED(uw), const uint8_t *data, int len, int UNUSED(which))
{
    if (len < NFS_RPC_CRED_OFF)
        return 0;

    const uint32_t version = nfs_u32(data + NFS_RPC_VERS_OFF);
    const uint32_t proc    = nfs_u32(data + NFS_RPC_PROC_OFF);

    const char *name = version == 3 ? nfs3_proc_name(proc)
                       : version == 4 ? nfs4_proc_name(proc)
                       : version == 2 ? nfs2_proc_name(proc)
                       : NULL;

    /* A version this parser doesn't know still records its numbers, the same
     * as a procedure outside the tables */
    arkime_field_int_add(versionField, session, version);
    arkime_field_int_add(procedureField, session, proc);

    if (name)
        arkime_field_string_add(procedureNameField, session, name, -1, TRUE);

    int count = version == 3 ? nfs3_diropargs_count(proc) : 0;

    if (count == 0)
        return 0;

    int offset = nfs_skip_auth(data, len, NFS_RPC_CRED_OFF);

    while (count-- > 0 && offset >= 0)
        offset = nfs3_diropargs(session, data, len, offset);

    return 0;
}
/******************************************************************************/
void arkime_parser_init()
{
    /* rpc.c owns the framing and dispatches on the program number */
    arkime_parsers_register_sub("rpc", "000186a3", nfs_rpc_sub, NULL);

    versionField = arkime_field_define("nfs", "integer",
                                       "nfs.version", "NFS Version", "nfs.version",
                                       "NFS protocol versions seen in the session's calls",
                                       ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    procedureField = arkime_field_define("nfs", "integer",
                                         "nfs.procedure", "NFS Procedure", "nfs.procedure",
                                         "NFS procedure numbers; the numbering differs between versions",
                                         ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                         (char *)NULL);

    procedureNameField = arkime_field_define("nfs", "termfield",
                                             "nfs.procedureName", "NFS Procedure Name", "nfs.procedureName",
                                             "NFS procedure names (LOOKUP, READ, WRITE, CREATE, REMOVE, COMPOUND, etc)",
                                             ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                             (char *)NULL);

    filenameField = arkime_field_define("nfs", "termfield",
                                        "nfs.filename", "NFS Filename", "nfs.filename",
                                        "File and directory names from NFS version 3 calls that name one",
                                        ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                        (char *)NULL);
}
