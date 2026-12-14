/* tcp-ip-options.c -- TCP handshakes with IPv4 options, CVE-2026-98432
 *
 * CVE-2026-98432 is a Linux use-after-free reached with SYNs that carry IPv4
 * options.  The server keeps the SYN's options and echoes them in its SYN-ACK,
 * after the free it sends whatever reused the memory, another SYN's options or
 * kernel pointers.  Normal TCP clients never send IPv4 options, the mitigation
 * is to drop them, systems using CIPSO or other labeled networking do send them.
 *
 * A SYN with options is the attempt, a SYN-ACK echoing them is a server that
 * processes them, and a SYN-ACK with other bytes or kernel pointers is the
 * leak.  A server fills in the timestamp and record route slots up to their
 * pointer and reverses source routes, the rest of an echo is the SYN's bytes.  Uses the tcp.syn event, so it only looks at SYN and SYN-ACK packets.
 *
 * Copyright Andy Wick
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"

#define OPT_EOL      0
#define OPT_NOP      1
#define OPT_RR       0x07
#define OPT_TS       0x44
#define OPT_LSRR     0x83
#define OPT_SSRR     0x89
#define OPT_MAX_LEN 40

enum { SYN_SYNACK, SYN_WINDOW, SYN_OPTIONS, SYN_IP_OPTIONS };

// The options of a session's SYN, only kept for a SYN that has them
typedef struct {
    uint8_t opts[OPT_MAX_LEN];
    uint8_t len;
} TcpIpOptionsSyn_t;

LOCAL int synRule;
LOCAL int echoRule;
LOCAL int leakRule;
LOCAL int pluginNum;

/******************************************************************************/
// The kinds of the options, as many as fit
LOCAL int tcp_ip_options_kinds(const uint8_t *opts, int len, int64_t *kinds, int max)
{
    int n = 0;
    for (int i = 0; i < len && n < max;) {
        if (opts[i] == OPT_EOL)
            break;
        kinds[n++] = opts[i];
        if (opts[i] == OPT_NOP) {
            i++;
            continue;
        }
        if (i + 1 >= len || opts[i + 1] < 2)
            break;
        i += opts[i + 1];
    }
    return n;
}
/******************************************************************************/
// Little endian x86_64 kernel text, direct map, vmalloc and vmemmap addresses, not
// counting ones that are the SYN's own bytes at the same place
LOCAL int tcp_ip_options_kernel_pointers(const uint8_t *opts, int len, const uint8_t *syn, int synLen)
{
    int n = 0;
    for (int i = 0; i + 8 <= len; i++) {
        if (i + 8 <= synLen && memcmp(opts + i, syn + i, 8) == 0)
            continue;
        uint64_t v;
        memcpy(&v, opts + i, 8);
        v = GUINT64_FROM_LE(v);
        if ((v >= 0xffffffff80000000ULL && v < 0xffffffffc0000000ULL) ||
            (v >= 0xffff888000000000ULL && v < 0xffffc88000000000ULL) ||
            (v >= 0xffffc90000000000ULL && v < 0xffffe90000000000ULL) ||
            (v >= 0xffffea0000000000ULL && v < 0xffffeb0000000000ULL))
            n++;
    }
    return n;
}
/******************************************************************************/
// Whether the SYN-ACK's options are the SYN's, as the server echoes them
LOCAL gboolean tcp_ip_options_echoed(const uint8_t *syn, int synLen, const uint8_t *ack, int ackLen)
{
    if (synLen != ackLen)
        return FALSE;

    for (int i = 0; i < ackLen;) {
        if (syn[i] != ack[i])
            return FALSE;
        if (ack[i] == OPT_EOL)
            return memcmp(syn + i, ack + i, ackLen - i) == 0;
        if (ack[i] == OPT_NOP) {
            i++;
            continue;
        }
        if (i + 1 >= ackLen || ack[i + 1] < 2 || i + ack[i + 1] > ackLen || syn[i + 1] != ack[i + 1])
            return memcmp(syn + i, ack + i, ackLen - i) == 0;

        const int len = ack[i + 1];
        switch (ack[i]) {
        case OPT_RR:
        case OPT_TS:
            // The slots from the pointer on aren't written
            if (len > 2) {
                const int start = MIN(MAX(ack[i + 2] - 1, 3), len);
                if (memcmp(syn + i + start, ack + i + start, len - start) != 0)
                    return FALSE;
            }
            break;
        case OPT_LSRR:
        case OPT_SSRR:
            break;
        default:
            if (memcmp(syn + i, ack + i, len) != 0)
                return FALSE;
        }
        i += len;
    }
    return TRUE;
}
/******************************************************************************/
LOCAL void tcp_ip_options_evidence(ArkimeDetectionEvidence_t *ev, const char *key, const uint8_t *opts, int len)
{
    char hex[OPT_MAX_LEN * 2 + 1];
    for (int i = 0; i < len && i < OPT_MAX_LEN; i++)
        snprintf(hex + i * 2, 3, "%02x", opts[i]);
    arkime_detection_evidence_str(ev, key, hex, MIN(len, OPT_MAX_LEN) * 2);
}
/******************************************************************************/
LOCAL void tcp_ip_options_syn(ArkimeSession_t *session, int UNUSED(event), const ArkimeEventArg_t *args, int UNUSED(nargs), void UNUSED(*uw))
{
    const uint8_t *opts = (const uint8_t *)args[SYN_IP_OPTIONS].str;
    const int      len = args[SYN_IP_OPTIONS].len;
    if (len == 0)
        return;

    TcpIpOptionsSyn_t *syn = session->pluginData[pluginNum];

    int64_t   kinds[20];
    const int numKinds = tcp_ip_options_kinds(opts, len, kinds, 20);

    ArkimeDetectionEvidence_t ev;
    arkime_detection_evidence_init(&ev);
    arkime_detection_evidence_int(&ev, "length", len);
    arkime_detection_evidence_int_array(&ev, "kinds", kinds, numKinds);

    char msg[150];
    int  msgLen;

    if (!args[SYN_SYNACK].num) {
        // Keep the first SYN's options, a retransmit is the same SYN
        if (!syn) {
            syn = session->pluginData[pluginNum] = ARKIME_TYPE_ALLOC0(TcpIpOptionsSyn_t);
            syn->len = MIN(len, OPT_MAX_LEN);
            memcpy(syn->opts, opts, syn->len);
        }
        msgLen = snprintf(msg, sizeof(msg), "A SYN with %d bytes of IPv4 options", len);
        arkime_detection_add(session, synRule, msg, msgLen, &ev, NULL, 0);
        return;
    }

    const int pointers = tcp_ip_options_kernel_pointers(opts, len, syn ? syn->opts : NULL, syn ? syn->len : 0);

    // Without the SYN, only kernel pointers show memory that wasn't the client's
    if (!pointers && (!syn || tcp_ip_options_echoed(syn->opts, syn->len, opts, len))) {
        if (syn)
            msgLen = snprintf(msg, sizeof(msg), "A server echoed the %d bytes of IPv4 options of the SYN in its SYN-ACK", len);
        else if (session->tcpData.synSeen)
            msgLen = snprintf(msg, sizeof(msg), "A server sent %d bytes of IPv4 options in a SYN-ACK to a SYN without any", len);
        else
            msgLen = snprintf(msg, sizeof(msg), "A server sent %d bytes of IPv4 options in a SYN-ACK, its SYN wasn't seen", len);
        arkime_detection_add(session, echoRule, msg, msgLen, &ev, NULL, 0);
        return;
    }

    tcp_ip_options_evidence(&ev, "synack_options", opts, len);
    if (syn)
        tcp_ip_options_evidence(&ev, "syn_options", syn->opts, syn->len);
    arkime_detection_evidence_int(&ev, "kernel_pointers", pointers);
    if (pointers)
        msgLen = snprintf(msg, sizeof(msg), "A SYN-ACK has %d kernel pointers in its IPv4 options, CVE-2026-98432 leaking memory", pointers);
    else
        msgLen = snprintf(msg, sizeof(msg), "A SYN-ACK has IPv4 options the SYN didn't send, CVE-2026-98432 leaking memory");
    arkime_detection_add(session, leakRule, msg, msgLen, &ev, NULL, 0);
}
/******************************************************************************/
LOCAL void tcp_ip_options_pre_save(ArkimeSession_t *session, int final)
{
    if (!final || !session->pluginData[pluginNum])
        return;
    ARKIME_TYPE_FREE(TcpIpOptionsSyn_t, session->pluginData[pluginNum]);
    session->pluginData[pluginNum] = NULL;
}
/******************************************************************************/
void arkime_detection_init()
{
    const char *common = "ruleset:tcp-ip-options;category:attempted-admin;cve:CVE-2026-98432;mitre:T1190";
    char spec[300];
    snprintf(spec, sizeof(spec), "name:TCP SYN with IPv4 options;severity:medium;scope:pair;suppress:3600;%s", common);
    synRule = arkime_detection_define("arkime.tcp-ip-options-syn", spec);
    snprintf(spec, sizeof(spec), "name:TCP SYN-ACK with IPv4 options;severity:medium;scope:pair;suppress:3600;%s", common);
    echoRule = arkime_detection_define("arkime.tcp-ip-options-echo", spec);
    snprintf(spec, sizeof(spec), "name:TCP SYN-ACK leaking memory in IPv4 options;severity:high;scope:session;%s", common);
    leakRule = arkime_detection_define("arkime.tcp-ip-options-leak", spec);

    pluginNum = arkime_plugins_register("tcp-ip-options", TRUE);
    arkime_plugins_set_cb("tcp-ip-options", NULL, NULL, NULL, tcp_ip_options_pre_save, NULL, NULL, NULL, NULL);

    arkime_event_subscribe("tcp.syn", 0, NULL, NULL, tcp_ip_options_syn, NULL);
}
