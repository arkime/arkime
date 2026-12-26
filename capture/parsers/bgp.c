/* Copyright 2019 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "arkime.h"

//#define BGPDEBUG 1

extern ArkimeConfig_t        config;

LOCAL ArkimePQ_t            *bgpPq;
LOCAL  int                   typeField;

typedef struct {
    uint8_t seen; // bit per direction
} BGPInfo_t;

/******************************************************************************/
LOCAL int bgp_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int len, int which)
{
    BGPInfo_t *bgp = uw;

    if (len < 19 || memcmp("\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff", data, 16) != 0)
        return 0;

    uint16_t bgpLen = (data[16] << 8) | data[17];
    if (bgpLen < 19 || bgpLen > 4096 || bgpLen > len)
        return ARKIME_PARSER_UNREGISTER;

    static const char *types[] = {NULL, "OPEN", "UPDATE", "NOTIFICATION", "KEEPALIVE"};
    if (data[18] > 0 && data[18] < ARRAY_LEN(types)) {
        arkime_field_string_add(typeField, session, types[data[18]], -1, TRUE);

        // Peer to peer, confirm once both sides have sent a message
        bgp->seen |= (1 << which);
        if (bgp->seen == 0x3)
            arkime_session_confirm_protocol(session, "bgp");
    }

    arkime_pq_upsert(bgpPq, session, NULL);
    return 0;
}
/******************************************************************************/
LOCAL void bgp_free(ArkimeSession_t *UNUSED(session), void *uw)
{
    ARKIME_TYPE_FREE(BGPInfo_t, uw);
}
/******************************************************************************/
LOCAL void bgp_tcp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (len < 19 || memcmp("\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff\xff", data, 16) != 0)
        return;

    arkime_session_add_protocol(session, "bgp");
    BGPInfo_t *bgp = ARKIME_TYPE_ALLOC0(BGPInfo_t);
    arkime_parsers_register(session, bgp_parser, bgp, bgp_free);
}
/******************************************************************************/
LOCAL void bgp_pq_cb(ArkimeSession_t *session, void UNUSED(*uw))
{
    session->midSave = 1;
}
/******************************************************************************/
void arkime_parser_init()
{
    arkime_parsers_classifier_register_port("bgp",  NULL, 179, ARKIME_PARSERS_PORT_TCP, bgp_tcp_classify);
    bgpPq = arkime_pq_alloc(10, bgp_pq_cb);

    typeField = arkime_field_define("bgp", "uptermfield",
                                    "bgp.type", "Type", "bgp.type",
                                    "BGP Type field",
                                    ARKIME_FIELD_TYPE_STR_GHASH, 0,
                                    (char *)NULL);
}
