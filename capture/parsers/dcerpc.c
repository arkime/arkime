/* Copyright 2026 Andy Wick. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"
#include "dcerpc_info.h"

/*
 * DCE/RPC - Distributed Computing Environment / Remote Procedure Call
 *
 * Used by Windows for many services including:
 *   - DRSUAPI (Active Directory replication)
 *   - SAMR (Security Account Manager)
 *   - NETLOGON (Domain authentication)
 *   - SVCCTL (Service Control Manager)
 *   - SRVSVC (Server Service)
 *
 * Header (16 bytes):
 *   Byte 0:      Version (5)
 *   Byte 1:      Version Minor (0)
 *   Byte 2:      Packet Type
 *   Byte 3:      Flags
 *   Bytes 4-7:   Data Representation
 *   Bytes 8-9:   Frag Length (little-endian)
 *   Bytes 10-11: Auth Length
 *   Bytes 12-15: Call ID
 */

extern ArkimeConfig_t        config;

LOCAL int uuidField;
LOCAL int interfaceField;
LOCAL int opnumField;
LOCAL int versionField;
LOCAL int callField;
LOCAL int operationField;

LOCAL GHashTable *subParsers;
LOCAL GHashTable *interfaceOps; // interface name to DcerpcOps_t

LOCAL int msgTypeField;

// Packet types
#define DCERPC_REQUEST       0
#define DCERPC_RESPONSE      2
#define DCERPC_FAULT         3
#define DCERPC_BIND          11
#define DCERPC_BIND_ACK      12
#define DCERPC_BIND_NAK      13
#define DCERPC_ALTER_CTX     14
#define DCERPC_ALTER_CTX_RSP 15
#define DCERPC_SHUTDOWN      17
#define DCERPC_CO_CANCEL     18
#define DCERPC_ORPHANED      19

// The interfaces a connection or SMB pipe bound, by context id
#define DCERPC_MAX_CTX 8
typedef struct {
    char      names[DCERPC_MAX_CTX][37];
    uint16_t  ids[DCERPC_MAX_CTX];
    uint8_t   num;
    uint8_t   next;
} DcerpcCtx_t;

typedef struct {
    ArkimeParserBuf_t *pb;
    DcerpcCtx_t       *ctx;
} DcerpcInfo_t;

LOCAL const char *msgTypes[] = {
    [DCERPC_REQUEST]       = "request",
    [DCERPC_RESPONSE]      = "response",
    [DCERPC_FAULT]         = "fault",
    [DCERPC_BIND]          = "bind",
    [DCERPC_BIND_ACK]      = "bind-ack",
    [DCERPC_BIND_NAK]      = "bind-nak",
    [DCERPC_ALTER_CTX]     = "alter-context",
    [DCERPC_ALTER_CTX_RSP] = "alter-context-resp",
    [DCERPC_SHUTDOWN]      = "shutdown",
    [DCERPC_CO_CANCEL]     = "co-cancel",
    [DCERPC_ORPHANED]      = "orphaned"
};

/******************************************************************************/
// Format UUID from wire format to string
LOCAL void dcerpc_format_uuid(BSB *bsb, char *out, gboolean le)
{
    uint32_t data1 = 0;
    uint16_t data2 = 0, data3 = 0;
    const uint8_t *data4;

    if (le) {
        BSB_LIMPORT_u32(*bsb, data1);
        BSB_LIMPORT_u16(*bsb, data2);
        BSB_LIMPORT_u16(*bsb, data3);
    } else {
        BSB_IMPORT_u32(*bsb, data1);
        BSB_IMPORT_u16(*bsb, data2);
        BSB_IMPORT_u16(*bsb, data3);
    }
    BSB_IMPORT_ptr(*bsb, data4, 8);

    if (BSB_IS_ERROR(*bsb))
        return;

    snprintf(out, 37, "%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x",
             data1, data2, data3,
             data4[0], data4[1],
             data4[2], data4[3], data4[4], data4[5], data4[6], data4[7]);
}

/******************************************************************************/
// Parse BIND request to extract interface UUID
LOCAL void dcerpc_ctx_set(DcerpcCtx_t **ctxp, uint16_t id, const char *name)
{
    if (!*ctxp)
        *ctxp = g_malloc0(sizeof(DcerpcCtx_t));
    DcerpcCtx_t *ctx = *ctxp;

    int i;
    for (i = 0; i < ctx->num && ctx->ids[i] != id; i++);
    if (i == DCERPC_MAX_CTX) {
        // Full, DCOM and WMI keep adding contexts, the oldest goes
        i = ctx->next;
        ctx->next = (i + 1) % DCERPC_MAX_CTX;
    } else if (i == ctx->num) {
        ctx->num++;
    }
    ctx->ids[i] = id;
    g_strlcpy(ctx->names[i], name, sizeof(ctx->names[i]));
}

/******************************************************************************/
LOCAL void dcerpc_parse_bind(ArkimeSession_t *session, BSB *bsb, gboolean le, DcerpcCtx_t **ctxp)
{
    // BIND structure after 16-byte header:
    // Bytes 0-1:   Max Xmit Frag
    // Bytes 2-3:   Max Recv Frag
    // Bytes 4-7:   Assoc Group
    // Byte 8:      Num Context Items
    // Bytes 9-11:  Reserved

    uint8_t numCtx;

    BSB_IMPORT_skip(*bsb, 8);  // Max Xmit/Recv Frag, Assoc Group
    BSB_IMPORT_u08(*bsb, numCtx);
    BSB_IMPORT_skip(*bsb, 3);  // Reserved

    if (BSB_IS_ERROR(*bsb))
        return;

    for (int i = 0; i < numCtx && BSB_REMAINING(*bsb) >= 44; i++) {
        // Context item:
        // Bytes 0-1:   Context ID
        // Byte 2:      Num Trans Items
        // Byte 3:      Reserved
        // Bytes 4-19:  Abstract Syntax UUID (interface)
        // Bytes 20-23: Abstract Syntax Version
        // Then transfer syntaxes (20 bytes each)

        uint16_t ctxId = 0;
        uint8_t numTrans;

        if (le) {
            BSB_LIMPORT_u16(*bsb, ctxId);
        } else {
            BSB_IMPORT_u16(*bsb, ctxId);
        }
        BSB_IMPORT_u08(*bsb, numTrans);
        BSB_IMPORT_skip(*bsb, 1);  // Reserved

        if (BSB_IS_ERROR(*bsb))
            return;

        char uuid[37];
        dcerpc_format_uuid(bsb, uuid, le);

        uint16_t ifaceVer;
        if (le) {
            BSB_LIMPORT_u16(*bsb, ifaceVer);
        } else {
            BSB_IMPORT_u16(*bsb, ifaceVer);
        }
        BSB_IMPORT_skip(*bsb, 2);  // Minor version

        if (BSB_IS_ERROR(*bsb))
            return;

        arkime_field_string_add(uuidField, session, uuid, 36, TRUE);

        const ArkimeParserInfo_t *info = g_hash_table_lookup(subParsers, uuid);
        if (info) {
            arkime_field_string_add(interfaceField, session, info->uw, -1, TRUE);
            arkime_session_add_protocol(session, info->uw);
        }
        dcerpc_ctx_set(ctxp, ctxId, info ? info->uw : uuid);

        char verStr[8];
        snprintf(verStr, sizeof(verStr), "%u", ifaceVer);
        arkime_field_string_add(versionField, session, verStr, -1, TRUE);

        // Skip transfer syntaxes (20 bytes each: 16 UUID + 4 version)
        BSB_IMPORT_skip(*bsb, numTrans * 20);
    }
}

/******************************************************************************/
// Parse REQUEST to extract opnum
LOCAL void dcerpc_parse_request(ArkimeSession_t *session, BSB *bsb, gboolean le, const DcerpcCtx_t *ctx)
{
    // REQUEST structure after 16-byte header:
    // Bytes 0-3:   Alloc Hint
    // Bytes 4-5:   Context ID
    // Bytes 6-7:   Opnum

    uint16_t ctxId = 0, opnum = 0;

    BSB_IMPORT_skip(*bsb, 4);  // Alloc Hint
    if (le) {
        BSB_LIMPORT_u16(*bsb, ctxId);
        BSB_LIMPORT_u16(*bsb, opnum);
    } else {
        BSB_IMPORT_u16(*bsb, ctxId);
        BSB_IMPORT_u16(*bsb, opnum);
    }

    if (BSB_IS_ERROR(*bsb))
        return;

    arkime_field_int_add(opnumField, session, opnum);

    for (int i = 0; ctx && i < ctx->num; i++) {
        if (ctx->ids[i] == ctxId) {
            char call[48];
            snprintf(call, sizeof(call), "%s:%u", ctx->names[i], opnum);
            arkime_field_string_add(callField, session, call, -1, TRUE);

            const DcerpcOps_t *ops = g_hash_table_lookup(interfaceOps, ctx->names[i]);
            if (ops && opnum < ops->num && ops->names[opnum])
                arkime_field_string_add(operationField, session, ops->names[opnum], -1, TRUE);
            break;
        }
    }
}

/******************************************************************************/
LOCAL void dcerpc_process_pdu(ArkimeSession_t *session, const uint8_t *data, int len, DcerpcCtx_t **ctxp)
{
    BSB bsb;
    BSB_INIT(bsb, data, len);

    uint8_t pktType = 0, dataRep;

    BSB_IMPORT_skip(bsb, 2);  // Version
    BSB_IMPORT_u08(bsb, pktType);
    BSB_IMPORT_skip(bsb, 1);  // Flags
    BSB_IMPORT_u08(bsb, dataRep);  // First byte of data representation
    BSB_IMPORT_skip(bsb, 11);  // Rest of data rep, frag len, auth len, call id

    if (BSB_IS_ERROR(bsb))
        return;

    // Add message type
    if (pktType < ARRAY_LEN(msgTypes) && msgTypes[pktType]) {
        arkime_field_string_add(msgTypeField, session, msgTypes[pktType], -1, TRUE);
    }

    // Bit 4 of dataRep: 0 = big-endian, 1 = little-endian
    gboolean le = (dataRep & 0x10) != 0;

    switch (pktType) {
    case DCERPC_BIND:
    case DCERPC_ALTER_CTX:
        dcerpc_parse_bind(session, &bsb, le, ctxp);
        break;
    case DCERPC_REQUEST:
        dcerpc_parse_request(session, &bsb, le, *ctxp);
        break;
    case DCERPC_RESPONSE:
    case DCERPC_FAULT:
    case DCERPC_BIND_ACK:
    case DCERPC_BIND_NAK:
    case DCERPC_ALTER_CTX_RSP:
        if (data[0] == 5 && data[1] == 0)
            arkime_session_confirm_protocol(session, "dcerpc");
        break;
    }

    // Auth trailer (sec_trailer): present when auth_length > 0 in header.
    // Located at offset (fragLen - 8 - authLen). The 8-byte sec_trailer
    // header is followed by authLen bytes of auth data (e.g. NTLMSSP).
    uint16_t authLen;
    if (le) {
        authLen = data[10] | (data[11] << 8);
    } else {
        authLen = (data[10] << 8) | data[11];
    }
    if (authLen > 0 && len >= 16 + 8 + authLen) {
        uint32_t trailerOff = len - authLen - 8;
        uint8_t authType = data[trailerOff];
        // 10 is NTLMSSP itself, 9 is SPNEGO, which Windows clients wrap it in
        if (authType == 9 || authType == 10) {
            uint32_t ntlmLen = 0;
            const uint8_t *ntlm = arkime_parsers_spnego_ntlmssp(data + trailerOff + 8, authLen, &ntlmLen);
            if (ntlm)
                arkime_parsers_ntlm_decode(session, ntlm, ntlmLen);
        }
    }
}

/******************************************************************************/
// Data an SMB client wrote to a named pipe, only binds and requests matter.
// uw points at the pipe's context table, which SMB frees with g_free.
LOCAL uint32_t dcerpc_smb_pipe(ArkimeSession_t *session, const uint8_t *data, int len, void *uw)
{
    while (len >= 16) {
        if (data[0] != 5 || data[1] != 0 || data[4] & 0xee || data[5] > 3)
            return 0;
        if (data[2] != DCERPC_BIND && data[2] != DCERPC_ALTER_CTX && data[2] != DCERPC_REQUEST)
            return 0;

        const uint16_t fragLen = (data[4] & 0x10) ? (data[9] << 8 | data[8]) : (data[8] << 8 | data[9]);
        if (fragLen < 16 || fragLen > len)
            return 0;

        arkime_session_add_protocol(session, "dcerpc");
        dcerpc_process_pdu(session, data, fragLen, uw);
        data += fragLen;
        len -= fragLen;
    }
    return 0;
}

/******************************************************************************/
LOCAL int dcerpc_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int remaining, int which)
{
    DcerpcInfo_t *info = uw;
    ArkimeParserBuf_t *pb = info->pb;

    if (arkime_parser_buf_add(pb, which, data, remaining) < 0)
        return ARKIME_PARSER_UNREGISTER;

    while (pb->len[which] >= 16) {
        // Check byte order from data representation (byte 4, bit 4: 0=BE, 1=LE)
        gboolean le = (pb->buf[which][4] & 0x10) != 0;

        // Get frag length from header (bytes 8-9)
        uint16_t fragLen;
        if (le) {
            fragLen = pb->buf[which][8] | (pb->buf[which][9] << 8);
        } else {
            fragLen = (pb->buf[which][8] << 8) | pb->buf[which][9];
        }

        if (fragLen < 16) {
            arkime_session_add_tag(session, "dcerpc:bad-fraglen");
            return ARKIME_PARSER_UNREGISTER;
        }
        if (fragLen > pb->bufMax) {
            arkime_session_add_tag(session, "dcerpc:fragment-too-long");
            return ARKIME_PARSER_UNREGISTER;
        }

        if (pb->len[which] < fragLen)
            return 0;

        dcerpc_process_pdu(session, pb->buf[which], fragLen, &info->ctx);
        arkime_parser_buf_del(pb, which, fragLen);
    }

    return 0;
}

/******************************************************************************/
LOCAL void dcerpc_free(ArkimeSession_t UNUSED(*session), void *uw)
{
    DcerpcInfo_t *info = uw;

    arkime_parser_buf_free(info->pb);
    g_free(info->ctx);
    ARKIME_TYPE_FREE(DcerpcInfo_t, info);
}

/******************************************************************************/
LOCAL void dcerpc_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (len < 16)
        return;

    // DCE/RPC header check:
    // Byte 0: Version = 5
    // Byte 1: Version Minor = 0
    // Byte 2: Packet Type (0-19)
    if (data[0] != 5 || data[1] != 0)
        return;

    if (data[2] > 19)
        return;

    // Byte 4: data representation, integer order 0/1 in the high nibble, char set 0/1 in the low nibble
    // Byte 5: floating point representation, IEEE/VAX/Cray/IBM are 0-3
    if (data[4] & 0xee || data[5] > 3)
        return;

    // Bytes 8-9: frag_length covers at least the 16 byte header
    uint16_t fragLen = (data[4] & 0x10) ? (data[9] << 8 | data[8]) : (data[8] << 8 | data[9]);
    if (fragLen < 16)
        return;

    if (arkime_session_has_protocol(session, "dcerpc"))
        return;

    arkime_session_add_protocol(session, "dcerpc");

    DcerpcInfo_t *info = ARKIME_TYPE_ALLOC0(DcerpcInfo_t);
    info->pb = arkime_parser_buf_create();
    arkime_parsers_register(session, dcerpc_parser, info, dcerpc_free);
}

/******************************************************************************/
void arkime_parser_init()
{
    // Get sub-parser table and register known interfaces
    subParsers = arkime_parsers_get_sub("dcerpc");
    arkime_parsers_register_sub("dcerpc", "e3514235-4b06-11d1-ab04-00c04fc2dcd2", NULL, "drsuapi");      // AD replication, DCSync
    arkime_parsers_register_sub("dcerpc", "12345778-1234-abcd-ef00-0123456789ac", NULL, "samr");         // SAM enumeration
    arkime_parsers_register_sub("dcerpc", "12345678-1234-abcd-ef00-01234567cffb", NULL, "netlogon");     // Domain auth, ZeroLogon
    arkime_parsers_register_sub("dcerpc", "367abb81-9844-35f1-ad32-98f038001003", NULL, "svcctl");       // Service control, PSExec
    arkime_parsers_register_sub("dcerpc", "4b324fc8-1670-01d3-1278-5a47bf6ee188", NULL, "srvsvc");       // Server service, shares
    arkime_parsers_register_sub("dcerpc", "1ff70682-0a51-30e8-076d-740be8cee98b", NULL, "atsvc");        // Task scheduler
    arkime_parsers_register_sub("dcerpc", "338cd001-2244-31f1-aaaa-900038001003", NULL, "winreg");       // Remote registry
    arkime_parsers_register_sub("dcerpc", "c681d488-d850-11d0-8c52-00c04fd90f7e", NULL, "efsrpc");       // EFS, PetitPotam
    arkime_parsers_register_sub("dcerpc", "df1941c5-fe89-4e79-bf10-463657acf44d", NULL, "efsr");         // EFS alt
    arkime_parsers_register_sub("dcerpc", "12345678-1234-abcd-ef00-0123456789ab", NULL, "rprn");         // Print Spooler, PrinterBug/PrintNightmare
    arkime_parsers_register_sub("dcerpc", "76f03f96-cdfd-44fc-a22c-64950a001209", NULL, "par");          // Print Async Remote, PrintNightmare
    arkime_parsers_register_sub("dcerpc", "4fc742e0-4a10-11cf-8273-00aa004ae673", NULL, "dfsnm");        // DFS namespace, DfsCoerce
    arkime_parsers_register_sub("dcerpc", "a8e0653c-2744-4389-a61d-7373df8b2292", NULL, "fsrvp");        // FS VSS, ShadowCoerce
    arkime_parsers_register_sub("dcerpc", "9556dc99-828c-11cf-a37e-00aa003240c7", NULL, "wmi");          // WMI IWbemServices, wmiexec
    arkime_parsers_register_sub("dcerpc", "91ae6020-9e3c-11cf-8d7c-00aa00c091be", NULL, "icertpassage"); // AD CS ICertPassage (MS-ICPR)
    arkime_parsers_register_sub("dcerpc", "d99e6e70-fc88-11d0-b498-00a0c90312f3", NULL, "icertrequestd"); // AD CS ICertRequestD (MS-WCCE), ESC1-ESC15
    arkime_parsers_register_sub("dcerpc", "5422fd3a-d4b8-4cef-a12e-e87d4ca22e90", NULL, "icertrequestd2"); // AD CS ICertRequestD2 (MS-WCCE)
    arkime_parsers_register_sub("dcerpc", "d99e6e71-fc88-11d0-b498-00a0c90312f3", NULL, "icertadmind");  // AD CS ICertAdminD (MS-CSRA), ESC7
    arkime_parsers_register_sub("dcerpc", "7fe0d935-dda6-443f-85d0-1cfb58fe41dd", NULL, "icertadmind2"); // AD CS ICertAdminD2 (MS-CSRA)
    arkime_parsers_register_sub("dcerpc", "3dde7c30-165d-11d1-ab8f-00805f14db40", NULL, "bkrp");         // Backup Key Remote Protocol, DPAPI/Mimikatz
    arkime_parsers_register_sub("dcerpc", "f6beaff7-1e19-4fbb-9f8f-b89e2018337c", NULL, "even6");        // Modern EventLog (MS-EVEN6)
    arkime_parsers_register_sub("dcerpc", "897e2e5f-93f3-4376-9c9c-fd2277495c27", NULL, "frs2");         // DFS Replication (MS-FRS2)
    arkime_parsers_register_sub("dcerpc", "99fcfec4-5260-101b-bbcb-00aa0021347a", NULL, "ioxidresolver");  // DCOM IObjectExporter / OXID resolver
    arkime_parsers_register_sub("dcerpc", "12345778-1234-abcd-ef00-0123456789ab", NULL, "lsarpc");       // LSA
    arkime_parsers_register_sub("dcerpc", "6bffd098-a112-3610-9833-46c3f87e345a", NULL, "wkssvc");       // Workstation service
    arkime_parsers_register_sub("dcerpc", "3919286a-b10c-11d0-9ba8-00c04fd92ef5", NULL, "dssetup");      // Domain setup
    arkime_parsers_register_sub("dcerpc", "e1af8308-5d1f-11c9-91a4-08002b14a0fa", NULL, "epmapper");     // Endpoint mapper
    arkime_parsers_register_sub("dcerpc", "86d35949-83c9-4044-b424-db363231fd0c", NULL, "itaskscheduler"); // Task scheduler v2
    arkime_parsers_register_sub("dcerpc", "00000131-0000-0000-c000-000000000046", NULL, "iremunknown");     // DCOM IRemUnknown (MS-DCOM)
    arkime_parsers_register_sub("dcerpc", "00000143-0000-0000-c000-000000000046", NULL, "iremunknown2");    // DCOM IRemUnknown2 (MS-DCOM)
    arkime_parsers_register_sub("dcerpc", "000001a0-0000-0000-c000-000000000046", NULL, "isystemactivator"); // DCOM ISystemActivator (MS-DCOM), DCOMExec
    arkime_parsers_register_sub("dcerpc", "ccd8c074-d0e5-4a40-92b4-d074faa6ba28", NULL, "witness");       // SMB Witness Service
    arkime_parsers_register_sub("dcerpc", "afa8bd80-7d8a-11c9-bef4-08002b102989", NULL, "mgmt");          // RPC management
    arkime_parsers_register_sub("dcerpc", "f5cc5a18-4264-101a-8c59-08002b2f8426", NULL, "nspi");          // Name Service Provider Interface
    arkime_parsers_register_sub("dcerpc", "82273fdc-e32a-18c3-3f78-827929dc23ea", NULL, "even");          // Legacy EventLog (MS-EVEN)
    arkime_parsers_register_sub("dcerpc", "a4f1db00-ca47-1067-b31f-00dd010662da", NULL, "mapi");          // Exchange MAPI (MS-OXCRPC)
    arkime_parsers_register_sub("dcerpc", "f309ad18-d86a-11d0-a075-00c04fb68820", NULL, "iwbemlevel1login"); // WMI auth (MS-WMI)
    arkime_parsers_register_sub("dcerpc", "5a7b91f8-ff00-11d0-a9b2-00c04fb6e6fc", NULL, "msrp");          // Messenger Service (MS-MSRP), net send
    arkime_parsers_register_sub("dcerpc", "50abc2a4-574d-40b3-9d66-ee4fd5fba076", NULL, "dnsserver");     // DNS Server management (MS-DNSP)

    uuidField = arkime_field_define("dcerpc", "termfield",
                                    "dcerpc.uuid", "UUID", "dcerpc.uuid",
                                    "DCE/RPC interface UUID",
                                    ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                    (char *)NULL);

    interfaceField = arkime_field_define("dcerpc", "termfield",
                                         "dcerpc.interface", "Interface", "dcerpc.interface",
                                         "DCE/RPC interface name",
                                         ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                         (char *)NULL);

    msgTypeField = arkime_field_define("dcerpc", "termfield",
                                       "dcerpc.msgType", "Message Type", "dcerpc.msgType",
                                       "DCE/RPC message type",
                                       ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    opnumField = arkime_field_define("dcerpc", "integer",
                                     "dcerpc.opnum", "Opnum", "dcerpc.opnum",
                                     "DCE/RPC operation number",
                                     ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                     (char *)NULL);

    versionField = arkime_field_define("dcerpc", "termfield",
                                       "dcerpc.version", "Version", "dcerpc.version",
                                       "DCE/RPC interface version",
                                       ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    callField = arkime_field_define("dcerpc", "termfield",
                                    "dcerpc.call", "Call", "dcerpc.call",
                                    "DCE/RPC interface and opnum of each request, like svcctl:12",
                                    ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                    (char *)NULL);

    operationField = arkime_field_define("dcerpc", "termfield",
                                         "dcerpc.operation", "Operation", "dcerpc.operation",
                                         "DCE/RPC operation name of each request on a known interface, like CreateServiceW",
                                         ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                         (char *)NULL);

    interfaceOps = g_hash_table_new(g_str_hash, g_str_equal);
    for (int i = 0; i < (int)ARRAY_LEN(dcerpcOps); i++)
        g_hash_table_insert(interfaceOps, (gpointer)dcerpcOps[i].interface, (gpointer)&dcerpcOps[i]);

    arkime_parsers_add_named_func("dcerpc_smb_pipe", dcerpc_smb_pipe);

    // Register for DCE/RPC signature: version 5.0, bind request
    arkime_parsers_classifier_register_tcp("dcerpc", NULL, 0, (uint8_t *)"\x05\x00\x0b", 3, dcerpc_classify);

    // Also match request packets (type 0)
    arkime_parsers_classifier_register_tcp("dcerpc", NULL, 0, (uint8_t *)"\x05\x00\x00", 3, dcerpc_classify);

    // And response packets (type 2)
    arkime_parsers_classifier_register_tcp("dcerpc", NULL, 0, (uint8_t *)"\x05\x00\x02", 3, dcerpc_classify);

    // Bind Ack (type 12)
    arkime_parsers_classifier_register_tcp("dcerpc", NULL, 0, (uint8_t *)"\x05\x00\x0c", 3, dcerpc_classify);

    // Alter Context and its response (types 14 and 15), a client that already
    // bound on another connection can start with these
    arkime_parsers_classifier_register_tcp("dcerpc", NULL, 0, (uint8_t *)"\x05\x00\x0e", 3, dcerpc_classify);
    arkime_parsers_classifier_register_tcp("dcerpc", NULL, 0, (uint8_t *)"\x05\x00\x0f", 3, dcerpc_classify);
}
