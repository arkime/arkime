/* Copyright 2018, Oath Inc.. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"
#include <arpa/inet.h>
#include <sys/socket.h>

extern ArkimeConfig_t        config;

LOCAL int mProtocolDhcp;
LOCAL int mProtocolDhcpv6;

LOCAL int typeField;
LOCAL int hostField;
LOCAL int macField;
LOCAL int ouiField;
LOCAL int idField;
LOCAL int classIdField;
LOCAL int requestIpField;
LOCAL int yiaddrField;
LOCAL  int serverIpField;
LOCAL  int leaseTimeField;
LOCAL  int domainField;
LOCAL int paramReqListField;
LOCAL int prefixField;

LOCAL int dhcp_packet_func;

LOCAL const char *const namesv6[] = {
    "",
    "SOLICIT",
    "ADVERTISE",
    "REQUEST",
    "CONFIRM",
    "RENEW",
    "REBIND",
    "REPLY",
    "RELEASE",
    "DECLINE",
    "RECONFIGURE",
    "INFORMATION_REQUEST",
    "RELAY_FORW",
    "RELAY_REPL",
    "LEASEQUERY",
    "LEASEQUERY_REPLY",
    "LEASEQUERY_DONE",
    "LEASEQUERY_DATA",
    "RECONFIGURE_REQUEST",
    "RECONFIGURE_REPLY",
    "DHCPV4_QUERY",
    "DHCPV4_RESPONSE"
};

LOCAL char *const namesv4[] = {
    "",
    "DISCOVER",
    "OFFER",
    "REQUEST",
    "DECLINE",
    "ACK",
    "NAK",
    "RELEASE",
    "INFORM",
    "FORCERENEW",
    "LEASEQUERY",
    "LEASEUNASSIGNED",
    "LEASEUNKNOWN",
    "LEASEACTIVE",
    "BULKLEASEQUERY",
    "LEASEQUERYDONE",
    "ACTIVELEASEQUERY",
    "LEASEQUERYSTATUS",
    "TLS"
};

/******************************************************************************/
// Between two routable addresses, like a relay and server, the addresses stay the same for the whole
// exchange so it is a normal session. On a link they change, so the transaction id links it.
SUPPRESS_ALIGNMENT
LOCAL void dhcpv6_create_sessionid(uint8_t *sessionId, ArkimePacket_t *packet)
{
    const uint8_t *data = packet->pkt + packet->payloadOffset;
    const struct udphdr *udphdr = (struct udphdr *)(data - 8);

    if (packet->v6) {
        const struct ip6_hdr *ip6 = (struct ip6_hdr *)(packet->pkt + packet->ipOffset);
        const struct in6_addr src = ip6->ip6_src; // copies, the header might not be aligned
        const struct in6_addr dst = ip6->ip6_dst;
        if (!IN6_IS_ADDR_MULTICAST(&dst) && !IN6_IS_ADDR_LINKLOCAL(&src) && !IN6_IS_ADDR_LINKLOCAL(&dst)) {
            arkime_session_id6(sessionId, ip6->ip6_src.s6_addr, udphdr->uh_sport,
                               ip6->ip6_dst.s6_addr, udphdr->uh_dport, packet->vlan, packet->vni);
            return;
        }
    } else {
        // DHCPv6 has no reason to be over ip4, so there is no exchange to link
        const struct ip *ip4 = (struct ip *)(packet->pkt + packet->ipOffset);
        arkime_session_id(sessionId, ip4->ip_src.s_addr, udphdr->uh_sport,
                          ip4->ip_dst.s_addr, udphdr->uh_dport, packet->vlan, packet->vni);
        return;
    }

    sessionId[0] = 8;
    memcpy(sessionId + 1, data + 1, 3);
    arkime_session_id_tracking(sessionId + 4, packet->vlan, packet->vni);
    sessionId[7] = 0;
}
/******************************************************************************/
LOCAL int dhcpv6_pre_process(ArkimeSession_t *session, ArkimePacket_t *const packet, int isNewSession)
{
    const struct udphdr *udphdr = (struct udphdr *)(packet->pkt + packet->payloadOffset - 8);

    if (isNewSession) {
        session->port1 = ntohs(udphdr->uh_sport);
        session->port2 = ntohs(udphdr->uh_dport);
        arkime_session_add_protocol(session, "udp");
        arkime_session_add_protocol(session, "dhcpv6");
    }

    // Determine direction based on ports matching session->port1/port2
    packet->direction = (session->port1 == ntohs(udphdr->uh_sport) &&
                         session->port2 == ntohs(udphdr->uh_dport)) ? 0 : 1;

    // Count databytes
    session->databytes[packet->direction] += packet->payloadLen;

    return 0;
}
/******************************************************************************/
/* The options inside an IA_NA, IA_TA or IA_PD. A server's ADVERTISE or REPLY
 * hands out the addresses and prefixes, a client's messages name the addresses
 * it wants or already holds, and its prefixes are only hints.
 *   IAADDR (5):    address(16), preferred lifetime(4), valid lifetime(4), options
 *   IAPREFIX (26): preferred lifetime(4), valid lifetime(4), prefix length(1), prefix(16), options
 */
LOCAL void dhcpv6_ia_options(ArkimeSession_t *session, int fromServer, const uint8_t *data, int len)
{
    BSB bsb;
    BSB_INIT(bsb, data, len);
    while (BSB_REMAINING(bsb) >= 4) {
        uint16_t optionCode = 0;
        uint16_t optionLen = 0;
        BSB_IMPORT_u16(bsb, optionCode);
        BSB_IMPORT_u16(bsb, optionLen);
        if (BSB_IS_ERROR(bsb) || optionLen > BSB_REMAINING(bsb))
            break;
        const uint8_t *option = BSB_WORK_PTR(bsb);
        BSB_IMPORT_skip(bsb, optionLen);

        if (optionCode == 5 && optionLen >= 24) {
            const uint32_t valid = (uint32_t)option[20] << 24 | option[21] << 16 | option[22] << 8 | option[23];
            if (!fromServer) {
                arkime_field_ip6_add(requestIpField, session, option);
            } else if (valid > 0) { // A zero valid lifetime takes the address away
                arkime_field_ip6_add(yiaddrField, session, option);
                arkime_field_int_add(leaseTimeField, session, MIN(valid, (uint32_t)INT32_MAX));
            }
        } else if (optionCode == 26 && optionLen >= 25 && fromServer) {
            const uint32_t valid = (uint32_t)option[4] << 24 | option[5] << 16 | option[6] << 8 | option[7];
            if (valid == 0 || option[8] > 128)
                continue;
            char str[INET6_ADDRSTRLEN + 4];
            inet_ntop(AF_INET6, option + 9, str, INET6_ADDRSTRLEN);
            int slen = strlen(str);
            slen += snprintf(str + slen, sizeof(str) - slen, "/%u", option[8]);
            arkime_field_string_add(prefixField, session, str, slen, TRUE);
            arkime_field_int_add(leaseTimeField, session, MIN(valid, (uint32_t)INT32_MAX));
        }
    }
}
/******************************************************************************/
// One DHCPv6 message, a relay's Relay Message option (9) holds the message it relays
LOCAL void dhcpv6_message(ArkimeSession_t *session, const uint8_t *data, int len, int depth)
{
    if (len < 4 || data[0] == 0 || data[0] >= ARRAY_LEN(namesv6))
        return;

    arkime_field_string_add(typeField, session, namesv6[data[0]], -1, TRUE);

    const int relay = (data[0] == 12 || data[0] == 13);
    const int fromServer = (data[0] == 2 || data[0] == 7); // ADVERTISE, REPLY
    if (fromServer)
        arkime_session_confirm_protocol(session, "dhcpv6");

    int optionsOffset;
    if (relay) {
        // Relay-forward / Relay-reply: msg-type(1) + hop-count(1) + link-addr(16) + peer-addr(16)
        if (len < 34)
            return;
        optionsOffset = 34;
    } else {
        // Standard client/server message: msg-type(1) + transaction-id(3)
        char str[100];
        uint32_t id = (data[1] << 16) | (data[2] << 8) | data[3];
        snprintf(str, sizeof(str), "%x", id);
        arkime_field_string_add(idField, session, str, -1, TRUE);
        optionsOffset = 4;
    }

    // Parse DHCPv6 options
    BSB bsb;
    BSB_INIT(bsb, data + optionsOffset, len - optionsOffset);
    while (BSB_REMAINING(bsb) >= 4) {
        uint16_t optionCode = 0;
        uint16_t optionLen = 0;
        BSB_IMPORT_u16(bsb, optionCode);
        BSB_IMPORT_u16(bsb, optionLen);
        if (BSB_IS_ERROR(bsb) || optionLen > BSB_REMAINING(bsb))
            break;
        const uint8_t *option = BSB_WORK_PTR(bsb);
        BSB_IMPORT_skip(bsb, optionLen);

        switch (optionCode) {
        case 3:  // IA_NA: IAID(4), T1(4), T2(4), options
        case 25: // IA_PD: IAID(4), T1(4), T2(4), options
            if (optionLen >= 12)
                dhcpv6_ia_options(session, fromServer, option + 12, optionLen - 12);
            break;
        case 4: // IA_TA: IAID(4), options
            if (optionLen >= 4)
                dhcpv6_ia_options(session, fromServer, option + 4, optionLen - 4);
            break;
        case 9: // Relay Message, relays nest at most 8 deep
            if (relay && depth < 8)
                dhcpv6_message(session, option, optionLen, depth + 1);
            break;
        case 16: { // Vendor Class: enterprise number(4), then u16 length prefixed strings
            BSB vbsb;
            BSB_INIT(vbsb, option, optionLen);
            BSB_IMPORT_skip(vbsb, 4);
            while (BSB_REMAINING(vbsb) >= 2) {
                uint16_t vlen = 0;
                const uint8_t *vdata = NULL;
                BSB_IMPORT_u16(vbsb, vlen);
                BSB_IMPORT_ptr(vbsb, vdata, vlen);
                if (BSB_IS_ERROR(vbsb))
                    break;
                if (vlen > 0)
                    arkime_field_string_add(classIdField, session, (const char *)vdata, vlen, TRUE);
            }
            break;
        }
        }
    }
}
/******************************************************************************/
LOCAL int dhcpv6_process(ArkimeSession_t *session, ArkimePacket_t *const packet)
{
    const uint8_t *data = packet->pkt + packet->payloadOffset;
    int len = packet->payloadLen;

    if (len < 4 || data[0] == 0 || data[0] >= ARRAY_LEN(namesv6))
        return 0;

    dhcpv6_message(session, data, len, 0);

    arkime_parsers_call_named_func(dhcp_packet_func, session, data, len, NULL);

    return 1;
}
/******************************************************************************/
SUPPRESS_ALIGNMENT
LOCAL void dhcp_create_sessionid(uint8_t *sessionId, ArkimePacket_t *packet)
{
    const uint8_t *data = packet->pkt + packet->payloadOffset;

    sessionId[0] = 8;
    memcpy(sessionId + 1, data + 28, 6);   // Copy 6-byte client MAC address
    sessionId[7] = 0;
}
/******************************************************************************/
LOCAL int dhcp_pre_process(ArkimeSession_t *session, ArkimePacket_t *const packet, int isNewSession)
{
    const struct udphdr *udphdr = (struct udphdr *)(packet->pkt + packet->payloadOffset - 8);

    if (isNewSession) {
        session->port1 = ntohs(udphdr->uh_sport);
        session->port2 = ntohs(udphdr->uh_dport);
        arkime_session_add_protocol(session, "udp");
        arkime_session_add_protocol(session, "dhcp");
    }

    // Determine direction based on ports matching session->port1/port2
    packet->direction = (session->port1 == ntohs(udphdr->uh_sport) &&
                         session->port2 == ntohs(udphdr->uh_dport)) ? 0 : 1;

    // Count databytes (DHCP payload length)
    session->databytes[packet->direction] += packet->payloadLen;

    return 0;
}
/******************************************************************************/
// The name of a Client FQDN option (RFC 4702), dns labels if the E flag is set or else ascii. A
// client that doesn't know its domain sends only its host name, without the empty label at the end.
LOCAL void dhcp_process_fqdn(ArkimeSession_t *session, const uint8_t *data, int len, gboolean labels)
{
    char name[256];
    int  nameLen = 0;

    if (!labels) {
        if (len > 0)
            arkime_field_string_add_lower(hostField, session, (const char *)data, len);
        return;
    }

    int pos = 0;
    while (pos < len && data[pos] != 0) {
        const int l = data[pos++];
        // Compression isn't allowed here
        if (l > 63 || l > len - pos || nameLen + l + 1 > (int)sizeof(name))
            return;
        if (nameLen > 0)
            name[nameLen++] = '.';
        memcpy(name + nameLen, data + pos, l);
        nameLen += l;
        pos += l;
    }
    if (nameLen > 0)
        arkime_field_string_add_lower(hostField, session, name, nameLen);
}
/******************************************************************************/
LOCAL int dhcp_process(ArkimeSession_t *session, ArkimePacket_t *const packet)
{
    const uint8_t *data = packet->pkt + packet->payloadOffset;
    int len = packet->payloadLen;

    if (len < 244)
        return 0;

    BSB bsb;
    BSB_INIT(bsb, data, len);

    int hardwareType = data[1];
    if (hardwareType == 1) {
        arkime_field_macoui_add(session, macField, ouiField, data + 28);
    }

    // yiaddr (offset 16): server-assigned IP in DHCPOFFER/ACK. 0 in REQUEST/DISCOVER.
    if (data[16] || data[17] || data[18] || data[19]) {
        uint32_t yip;
        memcpy(&yip, data + 16, 4);
        arkime_field_ip4_add(yiaddrField, session, yip);
    }

    char str[100];
    uint32_t id = 0;
    BSB_IMPORT_skip(bsb, 4);
    BSB_IMPORT_u32(bsb, id);
    snprintf(str, sizeof(str), "%x", id);
    arkime_field_string_add(idField, session, str, -1, TRUE);

    // 236 offset + magic len - 4 skip - u32 import
    BSB_IMPORT_skip(bsb, 236 + 4 - 4 - 4);
    while (BSB_REMAINING(bsb) >= 2) {
        int t = 0;
        int l = 0;
        uint32_t value = 0;
        uint8_t *valueStr = 0;
        BSB_IMPORT_u08(bsb, t);
        if (t == 255) // End Tag, no length
            break;
        if (t == 0) // Pad, no length
            continue;
        BSB_IMPORT_u08(bsb, l);
        if (BSB_IS_ERROR(bsb) || l > BSB_REMAINING(bsb))
            break;
        if (l == 0) // Zero-length option (e.g. a flag option), nothing to read
            continue;
        switch (t) {
        case 12: // Host Name
            BSB_IMPORT_ptr(bsb, valueStr, l);
            while (valueStr && l > 0 && valueStr[l - 1] == 0)
                l--;
            if (valueStr && l > 0)
                arkime_field_string_add_lower(hostField, session, (char *)valueStr, l);
            break;
        case 53: // Message Type
            if (l == 1) {
                BSB_IMPORT_u08(bsb, value);
                if (value > 0 && value < ARRAY_LEN(namesv4))
                    arkime_field_string_add(typeField, session, namesv4[value], -1, TRUE);
                if (value == 2 || value == 5 || value == 6) // OFFER, ACK, NAK
                    arkime_session_confirm_protocol(session, "dhcp");
            } else {
                BSB_IMPORT_skip(bsb, l);
            }
            break;
        case 60: // Vendor Class Identifier
            BSB_IMPORT_ptr(bsb, valueStr, l);
            if (valueStr)
                arkime_field_string_add(classIdField, session, (char *)valueStr, l, TRUE);
            break;
        case 50: // Requested IP Address
            if (l == 4) {
                BSB_IMPORT_ptr(bsb, valueStr, 4);
                if (valueStr) {
                    uint32_t ip;
                    memcpy(&ip, valueStr, 4);
                    arkime_field_ip4_add(requestIpField, session, ip);
                }
            } else {
                BSB_IMPORT_skip(bsb, l);
            }
            break;
        case 61: // Client identifier
            BSB_IMPORT_u08(bsb, value);
            if (l == 7 && value == 1) {
                BSB_IMPORT_ptr(bsb, valueStr, 6);
                if (valueStr)
                    arkime_field_macoui_add(session, macField, ouiField, valueStr);
            } else {
                BSB_IMPORT_skip(bsb, l - 1);
            }
            break;
        case 55: { // Parameter Request List
            BSB_IMPORT_ptr(bsb, valueStr, l);
            if (valueStr && l > 0 && l <= 64) {
                char prl[256];
                BSB pbsb;
                BSB_INIT(pbsb, prl, sizeof(prl));
                for (int i = 0; i < l; i++) {
                    BSB_EXPORT_sprintf(pbsb, "%s%u", i ? "," : "", valueStr[i]);
                }
                if (!BSB_IS_ERROR(pbsb)) {
                    arkime_field_string_add(paramReqListField, session, prl, BSB_LENGTH(pbsb), TRUE);
                }
            }
            break;
        }
        case 15: // Domain Name
            BSB_IMPORT_ptr(bsb, valueStr, l);
            while (valueStr && l > 0 && valueStr[l - 1] == 0)
                l--;
            if (valueStr && l > 0)
                arkime_field_string_add_lower(domainField, session, (char *)valueStr, l);
            break;
        case 51: // IP Address Lease Time
            if (l == 4) {
                uint32_t lease = 0;
                BSB_IMPORT_u32(bsb, lease);
                arkime_field_int_add(leaseTimeField, session, MIN(lease, (uint32_t)INT32_MAX));
            } else {
                BSB_IMPORT_skip(bsb, l);
            }
            break;
        case 54: // Server Identifier
            if (l == 4) {
                BSB_IMPORT_ptr(bsb, valueStr, 4);
                if (valueStr) {
                    uint32_t ip;
                    memcpy(&ip, valueStr, 4);
                    arkime_field_ip4_add(serverIpField, session, ip);
                }
            } else {
                BSB_IMPORT_skip(bsb, l);
            }
            break;
        case 81: // FQDN
            if (l < 3) {
                BSB_IMPORT_skip(bsb, l);
                break;
            }
            BSB_IMPORT_u08(bsb, value);
            BSB_IMPORT_skip(bsb, 2);
            BSB_IMPORT_ptr(bsb, valueStr, l - 3);
            if (valueStr)
                dhcp_process_fqdn(session, valueStr, l - 3, value & 0x04);
            break;

        default:
            BSB_IMPORT_skip(bsb, l);
        }
    }

    arkime_parsers_call_named_func(dhcp_packet_func, session, data, len, NULL);
    return 1;
}
/******************************************************************************/
SUPPRESS_ALIGNMENT
LOCAL ArkimePacketRC dhcp_packet_enqueue(ArkimePacketBatch_t *UNUSED(batch), ArkimePacket_t *const packet, const uint8_t *data, int len)
{
    uint8_t sessionId[ARKIME_SESSIONID_LEN];

    // Validate: minimum size, op field (1=request, 2=reply), magic cookie
    if (len < 244 || (data[0] != 1 && data[0] != 2) || memcmp(data + 236, "\x63\x82\x53\x63", 4) != 0)
        return ARKIME_PACKET_UNKNOWN_IP;

    // Validate hardware type (1=Ethernet) and address length (6 bytes)
    if (data[1] != 1 || data[2] != 6)
        return ARKIME_PACKET_UNKNOWN_IP;

    packet->payloadOffset = data - packet->pkt;
    packet->payloadLen = len;

    dhcp_create_sessionid(sessionId, packet);

    packet->hash = arkime_session_hash(sessionId);
    packet->mProtocol = mProtocolDhcp;

    return ARKIME_PACKET_DO_PROCESS;
}
/******************************************************************************/
SUPPRESS_ALIGNMENT
LOCAL ArkimePacketRC dhcpv6_packet_enqueue(ArkimePacketBatch_t *UNUSED(batch), ArkimePacket_t *const packet, const uint8_t *data, int len)
{
    uint8_t sessionId[ARKIME_SESSIONID_LEN];

    if (len < 4 || data[0] == 0 || data[0] >= ARRAY_LEN(namesv6))
        return ARKIME_PACKET_UNKNOWN_IP;

    packet->payloadOffset = data - packet->pkt;
    packet->payloadLen = len;

    dhcpv6_create_sessionid(sessionId, packet);

    packet->hash = arkime_session_hash(sessionId);
    packet->mProtocol = mProtocolDhcpv6;

    return ARKIME_PACKET_DO_PROCESS;
}
/******************************************************************************/
void arkime_parser_init()
{
    typeField = arkime_field_define("dhcp", "uptermfield",
                                    "dhcp.type", "DHCP Type", "dhcp.type",
                                    "DHCP Type",
                                    ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                    (char *)NULL);

    hostField = arkime_field_define("dhcp", "lotermfield",
                                    "dhcp.host", "DHCP Host", "dhcp.host",
                                    "DHCP Host",
                                    ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                    "aliases", "[\"host.dhcp\"]",
                                    "category", "host",
                                    (char *)NULL);

    arkime_field_define("dhcp", "lotextfield",
                        "dhcp.host.tokens", "Hostname Tokens", "dhcp.hostTokens",
                        "DHCP Hostname Tokens",
                        ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_FAKE,
                        "aliases", "[\"host.dhcp.tokens\"]",
                        (char *)NULL);

    macField = arkime_field_define("dhcp", "lotermfield",
                                   "dhcp.mac", "DHCP Client MAC", "dhcp.mac",
                                   "Client ethernet MAC",
                                   ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                   (char *)NULL);

    ouiField = arkime_field_define("dhcp", "termfield",
                                   "dhcp.oui", "DHCP Client OUI", "dhcp.oui",
                                   "Client ethernet OUI",
                                   ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                   (char *)NULL);

    idField = arkime_field_define("dhcp", "lotermfield",
                                  "dhcp.id", "DHCP Transaction id", "dhcp.id",
                                  "DHCP Transaction Id",
                                  ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                  (char *)NULL);

    classIdField = arkime_field_define("dhcp", "termfield",
                                       "dhcp.classId", "DHCP Vendor Class", "dhcp.classId",
                                       "DHCP Vendor Class Identifier",
                                       ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    requestIpField = arkime_field_define("dhcp", "ip",
                                         "dhcp.requestIp", "DHCP Request IP", "dhcp.requestIp",
                                         "DHCP Requested IP Address, option 50 or a DHCPv6 client's IA address",
                                         ARKIME_FIELD_TYPE_IP_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                         (char *)NULL);

    yiaddrField = arkime_field_define("dhcp", "ip",
                                      "dhcp.yiaddr", "DHCP Assigned IP", "dhcp.yiaddrIp",
                                      "DHCP Server-Assigned IP Address, yiaddr from OFFER/ACK or a DHCPv6 IA address from ADVERTISE/REPLY",
                                      ARKIME_FIELD_TYPE_IP_GHASH,  ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    serverIpField = arkime_field_define("dhcp", "ip",
                                        "dhcp.serverIp", "Server IP", "dhcp.serverIp",
                                        "DHCP server identifier (option 54)",
                                        ARKIME_FIELD_TYPE_IP_GHASH, ARKIME_FIELD_FLAG_CNT,
                                        "category", "ip",
                                        (char *)NULL);

    leaseTimeField = arkime_field_define("dhcp", "integer",
                                         "dhcp.leaseTime", "Lease Time", "dhcp.leaseTime",
                                         "DHCP lease time in seconds, option 51 or a DHCPv6 address or prefix valid lifetime",
                                         ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                         (char *)NULL);

    domainField = arkime_field_define("dhcp", "lotermfield",
                                      "dhcp.domain", "Domain", "dhcp.domain",
                                      "DHCP domain name (option 15)",
                                      ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    paramReqListField = arkime_field_define("dhcp", "termfield",
                                            "dhcp.paramReqList", "DHCP Param Req List", "dhcp.paramReqList",
                                            "DHCP Parameter Request List (option 55), comma-separated option codes",
                                            ARKIME_FIELD_TYPE_STR_HASH,  ARKIME_FIELD_FLAG_CNT,
                                            (char *)NULL);

    prefixField = arkime_field_define("dhcp", "lotermfield",
                                      "dhcp.prefix", "DHCPv6 Delegated Prefix", "dhcp.prefix",
                                      "DHCPv6 prefix a server delegated in an IA_PD, as prefix/length",
                                      ARKIME_FIELD_TYPE_STR_HASH, ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    arkime_packet_set_udpport_enqueue_cb(67, dhcp_packet_enqueue);
    arkime_packet_set_udpport_enqueue_cb(68, dhcp_packet_enqueue);
    arkime_packet_set_udpport_enqueue_cb(546, dhcpv6_packet_enqueue);
    arkime_packet_set_udpport_enqueue_cb(547, dhcpv6_packet_enqueue);

    mProtocolDhcp = arkime_mprotocol_register("dhcp",
                                              0,
                                              dhcp_create_sessionid,
                                              dhcp_pre_process,
                                              dhcp_process,
                                              NULL,
                                              NULL,
                                              arkime_config_int(NULL, "dhcpTimeout", 60, 10, 0xffff));

    mProtocolDhcpv6 = arkime_mprotocol_register("dhcpv6",
                                                0,
                                                dhcpv6_create_sessionid,
                                                dhcpv6_pre_process,
                                                dhcpv6_process,
                                                NULL,
                                                NULL,
                                                arkime_config_int(NULL, "dhcpTimeout", 60, 10, 0xffff));

    dhcp_packet_func = arkime_parsers_get_named_func("dhcp_packet");
}
