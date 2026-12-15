/* Copyright 2026 Andy Wick. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"

extern ArkimeConfig_t        config;

LOCAL int originHostField;
LOCAL int originRealmField;
LOCAL int destHostField;
LOCAL int destRealmField;
LOCAL int sessionIdField;
LOCAL int userNameField;
LOCAL int cmdCodeField;
LOCAL int appIdField;
LOCAL int resultCodeField;

#define DIAMETER_FLAG_CER_TLS 0x01  // the CER offered TLS
#define DIAMETER_FLAG_TLS     0x02  // the CEA chose it, TLS follows

#define DIAMETER_MAX_MSG_LEN 8192

// Common Diameter command codes (RFC 6733)
LOCAL const char *diameter_cmd_name(uint32_t code)
{
    switch (code) {
    case 257:
        return "Capabilities-Exchange";
    case 258:
        return "Re-Auth";
    case 271:
        return "Accounting";
    case 272:
        return "Credit-Control";
    case 274:
        return "Abort-Session";
    case 275:
        return "Session-Termination";
    case 280:
        return "Device-Watchdog";
    case 282:
        return "Disconnect-Peer";
    // 3GPP commands
    case 300:
        return "User-Authorization";
    case 301:
        return "Server-Assignment";
    case 302:
        return "Location-Info";
    case 303:
        return "Multimedia-Auth";
    case 304:
        return "Registration-Termination";
    case 305:
        return "Push-Profile";
    case 306:
        return "User-Data";
    case 307:
        return "Profile-Update";
    case 308:
        return "Subscribe-Notifications";
    case 309:
        return "Push-Notification";
    case 316:
        return "Update-Location";
    case 317:
        return "Cancel-Location";
    case 318:
        return "Authentication-Information";
    case 319:
        return "Insert-Subscriber-Data";
    case 320:
        return "Delete-Subscriber-Data";
    case 321:
        return "Purge-UE";
    case 322:
        return "Reset";
    case 323:
        return "Notify";
    default:
        return NULL;
    }
}

// Common Diameter application IDs
LOCAL const char *diameter_app_name(uint32_t appId)
{
    switch (appId) {
    case 0:
        return "Common";
    case 1:
        return "NASREQ";
    case 2:
        return "Mobile-IPv4";
    case 3:
        return "Base-Accounting";
    case 4:
        return "Credit-Control";
    case 5:
        return "EAP";
    case 6:
        return "SIP";
    case 7:
        return "MIP6I";
    case 8:
        return "MIP6A";
    case 9:
        return "QoS";
    case 0xffffffff:
        return "Relay";
    // 3GPP applications
    case 16777216:
        return "3GPP-Cx";
    case 16777217:
        return "3GPP-Sh";
    case 16777236:
        return "3GPP-Rx";
    case 16777238:
        return "3GPP-Gx";
    case 16777251:
        return "3GPP-S6a";
    case 16777252:
        return "3GPP-S13";
    case 16777255:
        return "3GPP-SLg";
    case 16777264:
        return "3GPP-SWm";
    case 16777265:
        return "3GPP-SWx";
    case 16777272:
        return "3GPP-S6b";
    case 16777291:
        return "3GPP-SLh";
    default:
        return NULL;
    }
}

/******************************************************************************/
// Parse AVPs from Diameter message
LOCAL void diameter_parse_avps(ArkimeSession_t *session, const uint8_t *data, int len, uint32_t *inbandSecurity)
{
    BSB bsb;
    BSB_INIT(bsb, data, len);

    while (BSB_REMAINING(bsb) >= 8) {
        uint32_t avpCode = 0;
        uint8_t flags = 0;
        uint32_t avpLen = 0;

        BSB_IMPORT_u32(bsb, avpCode);
        BSB_IMPORT_u08(bsb, flags);
        BSB_IMPORT_u24(bsb, avpLen);

        if (avpLen < 8 || BSB_IS_ERROR(bsb))
            break;

        // Skip Vendor-ID if V flag is set
        uint32_t dataLen = avpLen - 8;
        if (flags & 0x80) {
            if (avpLen < 12)
                break;
            BSB_IMPORT_skip(bsb, 4);
            dataLen = avpLen - 12;
        }

        if (BSB_REMAINING(bsb) < (int)dataLen)
            break;

        const uint8_t *avpData = BSB_WORK_PTR(bsb);
        BSB_IMPORT_skip(bsb, dataLen);

        // AVPs are padded to 4-byte boundary
        uint32_t padding = (4 - (avpLen & 3)) & 3;
        BSB_IMPORT_skip(bsb, padding);

        if (BSB_IS_ERROR(bsb))
            break;

        switch (avpCode) {
        case 1:   // User-Name
            arkime_field_string_add(userNameField, session, (char *)avpData, dataLen, TRUE);
            break;
        case 263: // Session-Id
            arkime_field_string_add(sessionIdField, session, (char *)avpData, dataLen, TRUE);
            break;
        case 264: // Origin-Host
            arkime_field_string_add(originHostField, session, (char *)avpData, dataLen, TRUE);
            break;
        case 283: // Destination-Realm
            arkime_field_string_add(destRealmField, session, (char *)avpData, dataLen, TRUE);
            break;
        case 293: // Destination-Host
            arkime_field_string_add(destHostField, session, (char *)avpData, dataLen, TRUE);
            break;
        case 296: // Origin-Realm
            arkime_field_string_add(originRealmField, session, (char *)avpData, dataLen, TRUE);
            break;
        case 299: // Inband-Security-Id, 1 is TLS. A CER can list several, TLS anywhere in the list counts
            if (dataLen == 4 && *inbandSecurity != 1)
                *inbandSecurity = (avpData[0] << 24) | (avpData[1] << 16) | (avpData[2] << 8) | avpData[3];
            break;
        case 268: // Result-Code
            if (dataLen == 4) {
                uint32_t resultCode = (avpData[0] << 24) | (avpData[1] << 16) | (avpData[2] << 8) | avpData[3];
                arkime_field_int_add(resultCodeField, session, resultCode);
            }
            break;
        }
    }
}

/******************************************************************************/
// Decode a single complete diameter message (msg, length msgLen).
// msgLen must already be validated to be >= 20 and msg must contain at least
// msgLen bytes.
// Returns the Inband-Security-Id the message carries, 1 if any of them is TLS,
// 0 if there is none
LOCAL uint32_t diameter_decode_message(ArkimeSession_t *session, const uint8_t *msg, uint32_t msgLen)
{
    // Command Flags (1 byte) + Command Code (3 bytes)
    uint8_t cmdFlags = msg[4];
    uint32_t cmdCode = (msg[5] << 16) | (msg[6] << 8) | msg[7];

    // Application-ID (4 bytes)
    uint32_t appId = (msg[8] << 24) | (msg[9] << 16) | (msg[10] << 8) | msg[11];

    // Skip Hop-by-Hop (msg[12..15]) and End-to-End (msg[16..19])

    // R flag (bit 7) indicates request vs answer
    const char *reqAns = (cmdFlags & 0x80) ? "Request" : "Answer";
    if (!(cmdFlags & 0x80))
        arkime_session_confirm_protocol(session, "diameter");

    // Add command code with name if known
    const char *cmdName = diameter_cmd_name(cmdCode);
    if (cmdName) {
        char cmdStr[80];
        snprintf(cmdStr, sizeof(cmdStr), "%s-%s (%u)", cmdName, reqAns, cmdCode);
        arkime_field_string_add(cmdCodeField, session, cmdStr, -1, TRUE);
    } else {
        char cmdStr[32];
        snprintf(cmdStr, sizeof(cmdStr), "%s (%u)", reqAns, cmdCode);
        arkime_field_string_add(cmdCodeField, session, cmdStr, -1, TRUE);
    }

    // Add application ID with name if known
    const char *appName = diameter_app_name(appId);
    if (appName) {
        char appStr[64];
        snprintf(appStr, sizeof(appStr), "%s (%u)", appName, appId);
        arkime_field_string_add(appIdField, session, appStr, -1, TRUE);
    } else {
        char appStr[16];
        snprintf(appStr, sizeof(appStr), "%u", appId);
        arkime_field_string_add(appIdField, session, appStr, -1, TRUE);
    }

    // Parse AVPs (remaining bytes in message)
    uint32_t inbandSecurity = 0;
    if (msgLen > 20) {
        diameter_parse_avps(session, msg + 20, msgLen - 20, &inbandSecurity);
    }
    return inbandSecurity;
}

/******************************************************************************/
LOCAL int diameter_tcp_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int remaining, int which)
{
    ArkimeParserBuf_t *pb = uw;

    // Both peers chose TLS in the CER/CEA exchange (RFC 6733 2.1 and 6.10),
    // the TLS handshake follows, hand it to the classifiers so the TLS parser
    // takes over
    if ((pb->flags & DIAMETER_FLAG_TLS) && arkime_parsers_classify_starttls(session, data, remaining, which))
        return ARKIME_PARSER_UNREGISTER;

    if (arkime_parser_buf_add(pb, which, data, remaining) < 0)
        return ARKIME_PARSER_UNREGISTER;

    while (pb->len[which] >= 20) {
        const uint8_t *msg = pb->buf[which];

        // Message Length (3 bytes, big-endian)
        uint32_t msgLen = (msg[1] << 16) | (msg[2] << 8) | msg[3];

        // There's no way to find the next message, after messages have decoded tag it
        if (msgLen < 20) {
            if (pb->flags & ARKIME_PARSER_BUF_FLAG_DECODED)
                arkime_session_add_tag(session, "diameter:bad-length");
            return ARKIME_PARSER_UNREGISTER;
        }

        // Version (1 byte), once messages have decoded a bad one is skipped by its length
        // After TLS was chosen a bad version is a TLS record the starttls hand off missed
        if (msg[0] != 1) {
            if (!(pb->flags & ARKIME_PARSER_BUF_FLAG_DECODED) || (pb->flags & DIAMETER_FLAG_TLS))
                return ARKIME_PARSER_UNREGISTER;
            arkime_session_add_tag(session, "diameter:bad-version");
            arkime_parser_buf_skip(pb, which, msgLen);
            continue;
        }

        if (msgLen > pb->bufMax) {
            arkime_session_add_tag(session, "diameter:message-too-long");
            arkime_parser_buf_skip(pb, which, msgLen);
            continue;
        }

        // Wait for full message
        if (pb->len[which] < (int)msgLen)
            return 0;

        const uint32_t inbandSecurity = diameter_decode_message(session, msg, msgLen);

        // Capabilities-Exchange: the request offering TLS, then the answer
        // choosing it, switch the connection to TLS
        const uint32_t cmdCode = (msg[5] << 16) | (msg[6] << 8) | msg[7];
        if (cmdCode == 257 && inbandSecurity == 1) {
            if (msg[4] & 0x80) {
                arkime_session_add_tag(session, "diameter:starttls");
                pb->flags |= DIAMETER_FLAG_CER_TLS;
            } else if (pb->flags & DIAMETER_FLAG_CER_TLS) {
                pb->flags |= DIAMETER_FLAG_TLS;
                arkime_parser_buf_del(pb, which, msgLen);
                return 0;
            }
        }

        arkime_parser_buf_del(pb, which, msgLen);
        pb->flags |= ARKIME_PARSER_BUF_FLAG_DECODED;
    }

    return 0;
}

/******************************************************************************/
// SCTP is message oriented: each invocation delivers a fully reassembled
// diameter message, so we don't need the TCP-style framing buffer.
LOCAL int diameter_sctp_parser(ArkimeSession_t *session, void *UNUSED(uw), const uint8_t *data, int remaining, int UNUSED(which))
{
    if (remaining < 20)
        return 0;

    // SCTP delivers each message whole, so a bad one is skipped on its own
    if (data[0] != 1) {
        arkime_session_add_tag(session, "diameter:bad-version");
        return 0;
    }

    uint32_t msgLen = (data[1] << 16) | (data[2] << 8) | data[3];

    if (msgLen < 20 || (int)msgLen > remaining) {
        arkime_session_add_tag(session, "diameter:bad-length");
        return 0;
    }

    diameter_decode_message(session, data, msgLen);   // over SCTP TLS would be DTLS
    return 0;
}

/******************************************************************************/
// Common diameter validation used by both TCP and SCTP classifiers
LOCAL int diameter_validate(const uint8_t *data, int len)
{
    // Diameter header: Version (1) + Length (3) + Flags (1) + Code (3) + AppId (4) + H2H (4) + E2E (4) = 20 bytes
    if (len < 20)
        return 0;

    // Version must be 1
    if (data[0] != 1)
        return 0;

    // Message length (3 bytes, big-endian)
    uint32_t msgLen = (data[1] << 16) | (data[2] << 8) | data[3];

    // Length must be at least 20 and reasonable
    if (msgLen < 20 || msgLen > DIAMETER_MAX_MSG_LEN)
        return 0;

    // Command flags - check reserved bits are zero
    uint8_t flags = data[4];
    if (flags & 0x0f)
        return 0;

    // Command code must be non-zero
    uint32_t cmdCode = (data[5] << 16) | (data[6] << 8) | data[7];
    if (cmdCode == 0)
        return 0;

    return 1;
}

/******************************************************************************/
LOCAL void diameter_tcp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (!diameter_validate(data, len) || arkime_session_has_protocol(session, "diameter"))
        return;

    arkime_session_add_protocol(session, "diameter");
    ArkimeParserBuf_t *pb = arkime_parser_buf_create2(2048, DIAMETER_MAX_MSG_LEN);
    arkime_parsers_register(session, diameter_tcp_parser, pb, arkime_parser_buf_session_free);
}

/******************************************************************************/
LOCAL void diameter_sctp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (!diameter_validate(data, len) || arkime_session_has_protocol(session, "diameter"))
        return;

    arkime_session_add_protocol(session, "diameter");
    arkime_parsers_register(session, diameter_sctp_parser, NULL, NULL);
}

/******************************************************************************/
void arkime_parser_init()
{
    originHostField = arkime_field_define("diameter", "termfield",
                                          "diameter.origin-host", "Origin Host", "diameter.originHost",
                                          "Diameter Origin-Host AVP",
                                          ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                          (char *)NULL);

    originRealmField = arkime_field_define("diameter", "termfield",
                                           "diameter.origin-realm", "Origin Realm", "diameter.originRealm",
                                           "Diameter Origin-Realm AVP",
                                           ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                           (char *)NULL);

    destHostField = arkime_field_define("diameter", "termfield",
                                        "diameter.dest-host", "Dest Host", "diameter.destHost",
                                        "Diameter Destination-Host AVP",
                                        ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                        (char *)NULL);

    destRealmField = arkime_field_define("diameter", "termfield",
                                         "diameter.dest-realm", "Dest Realm", "diameter.destRealm",
                                         "Diameter Destination-Realm AVP",
                                         ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                         (char *)NULL);

    sessionIdField = arkime_field_define("diameter", "termfield",
                                         "diameter.session-id", "Session ID", "diameter.sessionId",
                                         "Diameter Session-Id AVP",
                                         ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                         (char *)NULL);

    userNameField = arkime_field_define("diameter", "termfield",
                                        "diameter.user", "User", "diameter.user",
                                        "Diameter User-Name AVP",
                                        ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                        "category", "user",
                                        (char *)NULL);

    cmdCodeField = arkime_field_define("diameter", "termfield",
                                       "diameter.cmd", "Command", "diameter.cmd",
                                       "Diameter Command Code",
                                       ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    appIdField = arkime_field_define("diameter", "termfield",
                                     "diameter.app", "Application", "diameter.app",
                                     "Diameter Application ID",
                                     ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                     (char *)NULL);

    resultCodeField = arkime_field_define("diameter", "integer",
                                          "diameter.resultCode", "Result Code", "diameter.resultCode",
                                          "Diameter Result-Code AVP (268): 2xxx success, 3xxx protocol error, 4xxx transient failure, 5xxx permanent failure",
                                          ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                          (char *)NULL);

    // Register for TCP port 3868
    arkime_parsers_classifier_register_port("diameter", NULL, 3868, ARKIME_PARSERS_PORT_TCP, diameter_tcp_classify);
    // Also register for TLS/TCP port 5658
    arkime_parsers_classifier_register_port("diameter", NULL, 5658, ARKIME_PARSERS_PORT_TCP, diameter_tcp_classify);

    // Register for SCTP port 3868 - Diameter commonly uses SCTP
    arkime_parsers_classifier_register_port("diameter", NULL, 3868, ARKIME_PARSERS_PORT_SCTP, diameter_sctp_classify);
    arkime_parsers_classifier_register_port("diameter", NULL, 5658, ARKIME_PARSERS_PORT_SCTP, diameter_sctp_classify);
}
