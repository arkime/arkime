/* SPDX-License-Identifier: Apache-2.0
 *
 * Minimal XMPP parser - classifies XMPP (protocol jabber) from the stream
 * header and follows STARTTLS (RFC 6120 5.4) so the TLS that follows is parsed
 */
#include "arkime.h"

extern ArkimeConfig_t   config;

// STARTTLS is negotiated right after the stream headers, give up on sessions
// that have gone this many packets without it
#define XMPP_MAX_PACKETS 16

typedef struct {
    uint8_t   startTls;     // 1 initiator sent <starttls/>, 2 receiver sent <proceed/>
    uint8_t   startTlsWhich; // the direction that asked
    uint8_t   packets;
    uint8_t   confirmed;
} XMPPInfo_t;

/******************************************************************************/
LOCAL int xmpp_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int remaining, int which)
{
    XMPPInfo_t *xmpp = uw;

    // After <proceed/> the TLS handshake follows, hand it to the classifiers so
    // the TLS parser takes over
    if (xmpp->startTls == 2 && arkime_parsers_classify_starttls(session, data, remaining, which))
        return ARKIME_PARSER_UNREGISTER;

    // Only the receiving entity, the server, sends stream features
    if (!xmpp->confirmed && arkime_memstr((const char *)data, remaining, "<stream:features", 16)) {
        xmpp->confirmed = 1;
        arkime_session_confirm_protocol(session, "jabber");
    }

    // The initiating entity, client or server, asks with a <starttls/> of its
    // own. The receiving one lists <starttls> too, but inside the stream
    // features that follow its stream header, so only an element that starts
    // the packet is the request. Which direction asks isn't assumed, a capture
    // can be missing the start of either side
    const uint8_t *start = data;
    int            startLen = remaining;
    while (startLen > 0 && isspace(*start)) {
        start++;
        startLen--;
    }

    if (startLen >= 9 && memcmp(start, "<starttls", 9) == 0 &&
        arkime_memstr((const char *)start, startLen, "xmpp-tls", 8)) {
        arkime_session_add_tag(session, "jabber:starttls");
        xmpp->startTls = 1;
        xmpp->startTlsWhich = which;
        return 0;
    }

    if (xmpp->startTls == 1 && which != xmpp->startTlsWhich) {
        if (arkime_memstr((const char *)data, remaining, "<proceed", 8))
            xmpp->startTls = 2;
        else if (arkime_memstr((const char *)data, remaining, "<failure", 8))
            xmpp->startTls = 0;
        else
            return 0;
        arkime_session_confirm_protocol(session, "jabber");
        return 0;
    }

    if (++xmpp->packets >= XMPP_MAX_PACKETS)
        return ARKIME_PARSER_UNREGISTER;

    return 0;
}
/******************************************************************************/
LOCAL void xmpp_free(ArkimeSession_t UNUSED(*session), void *uw)
{
    XMPPInfo_t *xmpp = uw;
    ARKIME_TYPE_FREE(XMPPInfo_t, xmpp);
}
/******************************************************************************/
// A stream header, with or without the <?xml?> prolog, in the jabber:client
// or jabber:server namespace
LOCAL void xmpp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (arkime_session_has_protocol(session, "jabber"))
        return;

    if (!arkime_memstr((const char *)data, len, "jabber", 6))
        return;

    arkime_session_add_protocol(session, "jabber");

    XMPPInfo_t *xmpp = ARKIME_TYPE_ALLOC0(XMPPInfo_t);
    arkime_parsers_register(session, xmpp_parser, xmpp, xmpp_free);
}
/******************************************************************************/
void arkime_parser_init()
{
    arkime_parsers_classifier_register_tcp("jabber", NULL, 0, (const uint8_t *)"<?xml", 5, xmpp_classify);
    arkime_parsers_classifier_register_tcp("jabber", NULL, 0, (const uint8_t *)"<stream:stream", 14, xmpp_classify);
}
