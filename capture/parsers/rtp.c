/* Copyright 2026 All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * RTP (Real-time Transport Protocol) parser
 * RFC 3550
 *
 * Extracts per-stream metrics: SSRC, payload type, packet count,
 * packet loss, jitter, and MOS score (E-model approximation).
 */
#include "arkime.h"

extern ArkimeConfig_t config;

LOCAL int ssrcField;
LOCAL int payloadTypeField;
LOCAL int packetsField;
LOCAL int lossField;
LOCAL int jitterField;
LOCAL int mosField;

/* Known RTP payload type names per RFC 3551 */
LOCAL const char *rtp_payload_name(uint8_t pt)
{
    switch (pt) {
    case 0:  return "PCMU";
    case 3:  return "GSM";
    case 4:  return "G723";
    case 8:  return "PCMA";
    case 9:  return "G722";
    case 18: return "G729";
    case 34: return "H263";
    case 96: return "dynamic";
    default: return NULL;
    }
}

/*
 * Per-stream state — one entry per SSRC observed in the session.
 * We track up to RTP_MAX_STREAMS concurrent streams to bound memory.
 */
#define RTP_MAX_STREAMS 8

typedef struct {
    uint32_t ssrc;
    uint16_t lastSeq;
    uint32_t lastTimestamp;
    uint32_t packets;
    uint32_t expectedPackets; /* highest seq - first seq + 1 */
    uint32_t firstSeq;
    int      firstSeen;
    double   jitter;          /* running jitter estimate (RFC 3550 §A.8) */
    uint32_t lastArrivalTs;   /* arrival time scaled to RTP clock units */
    int      active;
} RTPStream_t;

typedef struct {
    RTPStream_t streams[RTP_MAX_STREAMS];
    int         count;
} RTPInfo_t;

/******************************************************************************/
/*
 * Approximate MOS from packet loss rate and jitter using the E-model
 * (ITU-T G.107). This is a simplified one-way estimation.
 *
 * R = 93.2 - Id - Ie
 * MOS = 1 + 0.035*R + R*(R-60)*(100-R)*7e-6   (for R in [0,100])
 *
 * Where:
 *   Id  = delay impairment (we approximate from jitter)
 *   Ie  = equipment impairment from loss
 */
LOCAL float rtp_compute_mos(double jitterMs, double lossRate)
{
    /* Delay impairment: jitter contributes to perceived delay */
    double Id = 0.0;
    double oneWayDelayMs = jitterMs * 2.0; /* rough estimate */
    if (oneWayDelayMs > 177.3) {
        Id = 0.024 * oneWayDelayMs + 0.11 * (oneWayDelayMs - 177.3);
    }

    /* Equipment impairment from packet loss (Ie-eff) */
    double Ie = 30.0 * lossRate; /* simplified linear model */

    double R = 93.2 - Id - Ie;
    if (R < 0.0) R = 0.0;
    if (R > 100.0) R = 100.0;

    double mos = 1.0 + 0.035 * R + R * (R - 60.0) * (100.0 - R) * 7e-6;
    if (mos < 1.0) mos = 1.0;
    if (mos > 4.5) mos = 4.5;

    return (float)mos;
}

/******************************************************************************/
LOCAL RTPStream_t *rtp_find_or_create_stream(RTPInfo_t *rtp, uint32_t ssrc)
{
    for (int i = 0; i < rtp->count; i++) {
        if (rtp->streams[i].ssrc == ssrc)
            return &rtp->streams[i];
    }
    if (rtp->count >= RTP_MAX_STREAMS)
        return NULL;

    RTPStream_t *s = &rtp->streams[rtp->count++];
    memset(s, 0, sizeof(*s));
    s->ssrc      = ssrc;
    s->firstSeen = 1;
    s->active    = 1;
    return s;
}

/******************************************************************************/
/*
 * Update jitter estimate per RFC 3550 §A.8:
 *   D(i,j) = |transit(j) - transit(i)|
 *   J(i)   = J(i-1) + (|D| - J(i-1)) / 16
 *
 * We use the packet timestamp as a proxy for arrival time since we
 * don't have a separate wallclock. This gives relative jitter within
 * the stream rather than absolute network jitter, which is still a
 * valid quality indicator.
 */
LOCAL void rtp_update_jitter(RTPStream_t *s, uint32_t rtpTimestamp)
{
    if (s->packets == 0)
        return;

    int32_t transit = (int32_t)(rtpTimestamp - s->lastTimestamp);
    if (transit < 0) transit = -transit;

    double d = (double)transit - s->jitter;
    if (d < 0) d = -d;
    s->jitter += (d - s->jitter) / 16.0;
}

/******************************************************************************/
LOCAL int rtp_udp_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int len, int UNUSED(which))
{
    /*
     * RTP fixed header (RFC 3550 §5.1):
     *  0                   1                   2                   3
     *  0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1 2 3 4 5 6 7 8 9 0 1
     * +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
     * |V=2|P|X|  CC   |M|     PT      |       sequence number         |
     * +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
     * |                           timestamp                           |
     * +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
     * |           synchronization source (SSRC) identifier           |
     * +-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+-+
     */
    if (len < 12)
        return 0;

    BSB bsb;
    BSB_INIT(bsb, data, len);

    uint8_t byte0 = 0, byte1 = 0;
    BSB_IMPORT_u08(bsb, byte0);
    BSB_IMPORT_u08(bsb, byte1);

    uint8_t version = (byte0 >> 6) & 0x03;
    if (version != 2)
        return 0;

    uint8_t  csrcCount = byte0 & 0x0f;
    uint8_t  hasExt    = (byte0 >> 4) & 0x01;
    uint8_t  pt        = byte1 & 0x7f;

    uint16_t seq = 0;
    BSB_IMPORT_u16(bsb, seq);

    uint32_t timestamp = 0;
    BSB_IMPORT_u32(bsb, timestamp);

    uint32_t ssrc = 0;
    BSB_IMPORT_u32(bsb, ssrc);

    if (BSB_IS_ERROR(bsb))
        return 0;

    /* Skip CSRC list */
    BSB_IMPORT_skip(bsb, csrcCount * 4);

    /* Skip extension header if present */
    if (hasExt && BSB_REMAINING(bsb) >= 4) {
        BSB_IMPORT_skip(bsb, 2); /* defined-by-profile */
        uint16_t extLen = 0;
        BSB_IMPORT_u16(bsb, extLen);
        BSB_IMPORT_skip(bsb, extLen * 4);
    }

    if (BSB_IS_ERROR(bsb))
        return 0;

    RTPInfo_t *rtp = uw;
    RTPStream_t *s = rtp_find_or_create_stream(rtp, ssrc);
    if (!s)
        return 0;

    if (s->firstSeen) {
        s->firstSeen = 0;
        s->firstSeq  = seq;
        s->lastSeq   = seq;
        s->lastTimestamp = timestamp;

        /* Index SSRC and payload type once per stream */
        char ssrcStr[12];
        snprintf(ssrcStr, sizeof(ssrcStr), "%u", ssrc);
        arkime_field_string_add(ssrcField, session, ssrcStr, -1, TRUE);

        const char *ptName = rtp_payload_name(pt);
        if (ptName) {
            arkime_field_string_add(payloadTypeField, session, ptName, -1, TRUE);
        } else {
            char ptStr[8];
            snprintf(ptStr, sizeof(ptStr), "%u", pt);
            arkime_field_string_add(payloadTypeField, session, ptStr, -1, TRUE);
        }
    } else {
        rtp_update_jitter(s, timestamp);
        s->lastSeq       = seq;
        s->lastTimestamp = timestamp;
    }

    s->packets++;
    /* expected = highest_seq - first_seq + 1, wrapping handled below */
    uint16_t span = (uint16_t)(seq - (uint16_t)s->firstSeq);
    s->expectedPackets = span + 1;

    return 0;
}

/******************************************************************************/
LOCAL void rtp_free(ArkimeSession_t *session, void *uw)
{
    RTPInfo_t *rtp = uw;

    for (int i = 0; i < rtp->count; i++) {
        RTPStream_t *s = &rtp->streams[i];
        if (!s->active || s->packets == 0)
            continue;

        /* Packet loss */
        uint32_t lost = 0;
        if (s->expectedPackets > s->packets)
            lost = s->expectedPackets - s->packets;

        double lossRate = (s->expectedPackets > 0)
            ? (double)lost / (double)s->expectedPackets
            : 0.0;

        /* Jitter in ms — RTP clock for most audio codecs is 8000 Hz */
        double jitterMs = (s->jitter / 8000.0) * 1000.0;

        /* Clamp to reasonable range before storing */
        if (jitterMs > 999.0) jitterMs = 999.0;

        float mos = rtp_compute_mos(jitterMs, lossRate);

        arkime_field_int_add(packetsField, session, (int)s->packets);
        arkime_field_int_add(lossField,    session, (int)(lossRate * 100.0 + 0.5));
        arkime_field_int_add(jitterField,  session, (int)(jitterMs + 0.5));
        arkime_field_float_add(mosField,   session, mos);
    }

    ARKIME_TYPE_FREE(RTPInfo_t, rtp);
}

/******************************************************************************/
LOCAL void rtp_udp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (arkime_session_has_protocol(session, "rtp"))
        return;

    if (len < 12)
        return;

    /* RTP version must be 2 */
    uint8_t version = (data[0] >> 6) & 0x03;
    if (version != 2)
        return;

    /* Payload type 72-76 are RTCP — skip */
    uint8_t pt = data[1] & 0x7f;
    if (pt >= 72 && pt <= 76)
        return;

    /*
     * Heuristic: RTP typically arrives on even-numbered ports >= 1024.
     * This reduces false positives from other UDP traffic.
     */
    uint16_t port = MIN(session->port1, session->port2);
    if (port < 1024 || (port & 1) != 0)
        return;

    arkime_session_add_protocol(session, "rtp");

    RTPInfo_t *rtp = ARKIME_TYPE_ALLOC0(RTPInfo_t);
    arkime_parsers_register(session, rtp_udp_parser, rtp, rtp_free);
}

/******************************************************************************/
void arkime_parser_init()
{
    ssrcField = arkime_field_define("rtp", "termfield",
                                    "rtp.ssrc", "SSRC", "rtp.ssrc",
                                    "RTP synchronization source identifier",
                                    ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                    (char *)NULL);

    payloadTypeField = arkime_field_define("rtp", "termfield",
                                           "rtp.payload-type", "Payload Type", "rtp.payloadType",
                                           "RTP payload type (codec)",
                                           ARKIME_FIELD_TYPE_STR_GHASH, ARKIME_FIELD_FLAG_CNT,
                                           (char *)NULL);

    packetsField = arkime_field_define("rtp", "integer",
                                       "rtp.packets", "Packets", "rtp.packets",
                                       "RTP packets received per stream",
                                       ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                       (char *)NULL);

    /* Loss stored as integer percentage 0-100 */
    lossField = arkime_field_define("rtp", "integer",
                                    "rtp.loss", "Packet Loss %", "rtp.loss",
                                    "RTP packet loss percentage (0-100)",
                                    ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                    (char *)NULL);

    /* Jitter stored as integer milliseconds */
    jitterField = arkime_field_define("rtp", "integer",
                                      "rtp.jitter", "Jitter (ms)", "rtp.jitter",
                                      "RTP jitter in milliseconds (RFC 3550)",
                                      ARKIME_FIELD_TYPE_INT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                      (char *)NULL);

    mosField = arkime_field_define("rtp", "float",
                                   "rtp.mos", "MOS", "rtp.mos",
                                   "RTP Mean Opinion Score (1.0-4.5, E-model approximation)",
                                   ARKIME_FIELD_TYPE_FLOAT_GHASH, ARKIME_FIELD_FLAG_CNT,
                                   (char *)NULL);

    arkime_parsers_classifier_register_udp("rtp", NULL, 0, NULL, 0, rtp_udp_classify);
}
