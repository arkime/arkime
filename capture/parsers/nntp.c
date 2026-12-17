/* SPDX-License-Identifier: Apache-2.0
 *
 * Minimal NNTP parser - classifies NNTP from the server greeting and follows
 * STARTTLS (RFC 4642) so the TLS that follows is parsed
 */
#include "arkime.h"

extern ArkimeConfig_t   config;

// STARTTLS has to come before authentication, so only the start of the session
// is worth looking at
#define NNTP_MAX_PACKETS 32

typedef struct {
    uint8_t   serverWhich;
    uint8_t   startTls;     // 1 client sent STARTTLS, 2 server said 382
    uint8_t   packets;
} NNTPInfo_t;

/******************************************************************************/
LOCAL int nntp_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int remaining, int which)
{
    NNTPInfo_t *nntp = uw;

    // After an accepted STARTTLS the TLS handshake follows, hand it to the
    // classifiers so the TLS parser takes over
    if (nntp->startTls == 2 && arkime_parsers_classify_starttls(session, data, remaining, which))
        return ARKIME_PARSER_UNREGISTER;

    if (++nntp->packets > NNTP_MAX_PACKETS)
        return ARKIME_PARSER_UNREGISTER;

    // The server only matters while a STARTTLS is waiting for its answer
    const int isServer = (which == nntp->serverWhich);
    if (isServer && nntp->startTls != 1)
        return 0;

    // Commands and replies are short single lines, look at each line start in
    // this packet without reassembling across packets
    const uint8_t *end = data + remaining;
    while (data < end) {
        const uint8_t *nl = memchr(data, '\n', end - data);
        int len = (nl ? nl : end) - data;
        if (len > 0 && data[len - 1] == '\r')
            len--;

        if (isServer) {
            // 382 goes ahead, 580 or 502 refuses. Anything else is the reply
            // to an earlier pipelined command, so keep waiting
            if (len >= 3 && memcmp(data, "382", 3) == 0) {
                nntp->startTls = 2;
                return 0;
            }
            if (len >= 3 && (memcmp(data, "580", 3) == 0 || memcmp(data, "502", 3) == 0)) {
                nntp->startTls = 0;
                return 0;
            }
        } else if (len == 8 && strncasecmp((const char *)data, "STARTTLS", 8) == 0) {
            arkime_session_add_tag(session, "nntp:starttls");
            nntp->startTls = 1;
            return 0;
        }

        if (!nl)
            break;
        data = nl + 1;
    }

    return 0;
}
/******************************************************************************/
LOCAL void nntp_free(ArkimeSession_t UNUSED(*session), void *uw)
{
    NNTPInfo_t *nntp = uw;
    ARKIME_TYPE_FREE(NNTPInfo_t, nntp);
}
/******************************************************************************/
// Greeting "200 " (posting allowed) or "201 " (no posting) that says what it
// is, or any 20x greeting on the NNTP port
LOCAL void nntp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int which, void *UNUSED(uw))
{
    if (arkime_session_has_protocol(session, "nntp"))
        return;

    if (len < 6 || data[len - 1] != '\n')
        return;

    if (!arkime_memcasestr((const char *)data, len, "nntp", 4) &&
        !arkime_memcasestr((const char *)data, len, "nnrp", 4) &&
        !arkime_memcasestr((const char *)data, len, "news", 4) &&
        session->port1 != 119 && session->port2 != 119)
        return;

    // Only the server sends the greeting
    arkime_session_confirm_protocol(session, "nntp");

    NNTPInfo_t *nntp = ARKIME_TYPE_ALLOC0(NNTPInfo_t);
    nntp->serverWhich = which;
    arkime_parsers_register(session, nntp_parser, nntp, nntp_free);
}
/******************************************************************************/
void arkime_parser_init()
{
    arkime_parsers_classifier_register_tcp("nntp", NULL, 0, (const uint8_t *)"200 ", 4, nntp_classify);
    arkime_parsers_classifier_register_tcp("nntp", NULL, 0, (const uint8_t *)"201 ", 4, nntp_classify);
}
