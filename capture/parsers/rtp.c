/* Copyright 2026 All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * RTP (Real-time Transport Protocol) parser
 * RFC 3550, RFC 3551, RFC 5761
 *
 * RTP has no magic number, so a session is only tagged rtp once a stream
 * (one SSRC) has produced several packets with consecutive sequence numbers.
 * Per stream the packets, loss, jitter and an estimated MOS are saved with
 * the session. The values of each field are in the same stream order.
 */
#include "arkime.h"
#include "rtp_info.h"
#include <math.h>

LOCAL int ssrcField;
LOCAL int payloadTypeField;
LOCAL int packetsField;
LOCAL int lostField;
LOCAL int lossField;
LOCAL int jitterField;
LOCAL int jitterMaxField;
LOCAL int mosField;

#define RTP_MAX_STREAMS    8
// SSRCs seen once remembered at a time, see RTPCandidate_t
#define RTP_MAX_CANDIDATES 4
// In order packets needed after the first before a stream is believed
#define RTP_MIN_SEQUENTIAL 3
// Packets looked at before giving up on a session that hasn't produced a stream.
// Both directions count, as do duplicates, so a stream captured three times
// needs about 10.
#define RTP_MAX_PROBE      16
// Packets that can't be RTP, such as ICE and DTLS before WebRTC media, have their own limit
#define RTP_MAX_OTHER      200
// Recent sequence numbers remembered so a packet captured again later isn't counted twice
#define RTP_SEEN_WINDOW    64
// RFC 3550 A.1
#define RTP_MAX_DROPOUT    3000
#define RTP_MAX_MISORDER   100
#define RTP_SEQ_MOD        (1 << 16)
// Arrival time needed before guessing the clock rate of a dynamic payload type,
// and how long the guess is refined for
#define RTP_RATE_MIN_USEC  100000
#define RTP_RATE_MAX_USEC  5000000

typedef struct {
    uint64_t seen;           // bit n is set when maxSeq - n was received
    uint64_t firstArrival;   // usec
    uint64_t lastArrival;    // usec
    double   jitter;         // ms, RFC 3550 running estimate
    double   jitterSum;      // since the last save
    double   jitterMax;      // since the last save
    uint32_t jitterCnt;      // since the last save
    uint32_t ssrc;
    uint32_t firstTs;
    uint32_t lastTs;
    uint32_t clockRate;      // 0 until known
    uint32_t cycles;         // sequence number wraps, shifted
    uint32_t baseSeq;
    uint32_t badSeq;
    uint32_t received;
    uint32_t expectedPrior;  // at the last save
    uint32_t receivedPrior;  // at the last save
    uint32_t expectedCarry;  // since the last save, from before a restart
    uint32_t receivedCarry;  // since the last save, from before a restart
    uint16_t maxSeq;
    uint8_t  pt;
    uint8_t  probation;      // in order packets still needed, 0 once believed
    uint8_t  guessRate;      // clockRate isn't from the payload type
    uint8_t  haveBase;       // firstArrival, lastArrival, firstTs and lastTs are set
} RTPStream_t;

// The first packet of a SSRC. Data that only looks like a RTP header has a new
// SSRC in every packet, so a stream isn't allocated until its SSRC comes back.
typedef struct {
    uint64_t arrival;        // usec
    uint32_t ssrc;
    uint32_t ts;
    uint16_t seq;
    uint8_t  pt;
    uint8_t  used;
} RTPCandidate_t;

typedef struct {
    RTPStream_t   *streams;  // RTP_MAX_STREAMS of them, NULL until a SSRC is seen twice
    RTPCandidate_t candidates[RTP_MAX_CANDIDATES];
    uint8_t        num;
    uint8_t        nextCandidate;
    uint8_t        probed;
    uint8_t        other;
    uint8_t        isRtp;
    uint8_t        isRtcp;
} RTPInfo_t;

/******************************************************************************/
// Is this a RTCP compound packet: every header is version 2 with a RTCP packet
// type and the lengths add up to the datagram, or leave room for a SRTCP trailer
LOCAL int rtp_is_rtcp(const uint8_t *data, int len)
{
    // A compound packet starts with a sender or receiver report
    if (len < 8 || (data[1] != 200 && data[1] != 201))
        return 0;

    int pos = 0;
    while (pos + 4 <= len && (data[pos] & 0xc0) == 0x80 && data[pos + 1] >= 200 && data[pos + 1] <= 207) {
        pos += 4 + 4 * ((data[pos + 2] << 8) | data[pos + 3]);
    }

    // SRTCP adds a 4 byte index and usually a 4 or 10 byte tag
    const int left = len - pos;
    return pos >= 8 && (left == 0 || left == 8 || left == 14);
}

/******************************************************************************/
// Length of the RTP header or 0 if this can't be a RTP packet
LOCAL int rtp_header_len(const uint8_t *data, int len)
{
    if (len < 12 || (data[0] & 0xc0) != 0x80)
        return 0;

    int hlen = 12 + 4 * (data[0] & 0x0f);
    if (data[0] & 0x10) {
        if (hlen + 4 > len)
            return 0;
        hlen += 4 + 4 * ((data[hlen + 2] << 8) | data[hlen + 3]);
    }

    return hlen <= len ? hlen : 0;
}

/******************************************************************************/
// Start the sequence numbers over, keeping what was received since the last save
LOCAL void rtp_init_seq(RTPStream_t *stream, uint16_t seq)
{
    if (stream->received) {
        stream->expectedCarry += stream->cycles + stream->maxSeq - stream->baseSeq + 1 - stream->expectedPrior;
        stream->receivedCarry += stream->received - stream->receivedPrior;
    }

    stream->baseSeq = seq;
    stream->maxSeq = seq;
    stream->badSeq = RTP_SEQ_MOD + 1;
    stream->cycles = 0;
    stream->received = 0;
    stream->expectedPrior = 0;
    stream->receivedPrior = 0;
    stream->seen = 1;
    // The timestamps start over too
    stream->haveBase = 0;
}

/******************************************************************************/
// Move the seen window forward n sequence numbers to a new maxSeq, which was received.
// The shift drops the oldest bits off the top on purpose, that being what makes it a
// window, so the integer sanitizer's unsigned shift base check is not wanted here.
SUPPRESS_UNSIGNED_INTEGER_OVERFLOW
LOCAL void rtp_seen_advance(RTPStream_t *stream, uint16_t n)
{
    stream->seen = (n >= RTP_SEEN_WINDOW ? 0 : stream->seen << n) | 1;
}

/******************************************************************************/
// Was the packet this far behind maxSeq received
LOCAL int rtp_seen(const RTPStream_t *stream, uint16_t behind)
{
    return behind < RTP_SEEN_WINDOW && ((stream->seen >> behind) & 1);
}

/******************************************************************************/
// RFC 3550 A.1, except the packets seen during probation and a gap or a
// reordered packet during probation are counted, the first packet of a restart is counted and a packet
// received again is ignored. Returns 1 if the packet belongs to the stream.
LOCAL int rtp_update_seq(RTPStream_t *stream, uint16_t seq)
{
    // Both differences are meant to wrap: the sequence number space is mod
    // 2^16, so a packet one before maxSeq gives a behind of 1 and a udelta of
    // 65535. C promotes the uint16_t operands to int first, so that wrap
    // arrives as a narrowing conversion of a negative value. The casts say it
    // is intended, which is also what keeps the integer sanitizer quiet: the
    // conversion both truncates and changes sign, so it is not the check
    // SUPPRESS_INT_CONVERSION covers.
    const uint16_t udelta = (uint16_t)(seq - stream->maxSeq);
    const uint16_t behind = (uint16_t)(stream->maxSeq - seq);

    // A packet received again, common when traffic is captured at several points.
    // The copy may come right after it or a few packets later.
    if (rtp_seen(stream, behind))
        return 0;

    if (stream->probation) {
        if (udelta == 1) {
            if (seq < stream->maxSeq)
                stream->cycles += RTP_SEQ_MOD;
            stream->maxSeq = seq;
            rtp_seen_advance(stream, 1);
            stream->probation--;
        } else if (udelta < RTP_MAX_DROPOUT) {
            // A permissible gap is loss, like it is once the stream is believed,
            // but the in order packets needed and the timing start over
            if (seq < stream->maxSeq)
                stream->cycles += RTP_SEQ_MOD;
            stream->maxSeq = seq;
            rtp_seen_advance(stream, udelta);
            stream->probation = RTP_MIN_SEQUENTIAL;
            stream->haveBase = 0;
        } else if (behind < RTP_SEEN_WINDOW) {
            // Reordered packet, the stream starts at it if it is from before the first packet seen
            if (behind > stream->cycles + stream->maxSeq - stream->baseSeq)
                stream->baseSeq = stream->cycles + stream->maxSeq - behind;
            stream->seen |= (uint64_t)1 << behind;
        } else {
            rtp_init_seq(stream, seq);
            stream->probation = RTP_MIN_SEQUENTIAL;
        }
    } else if (udelta < RTP_MAX_DROPOUT) {
        // In order, with a permissible gap
        if (seq < stream->maxSeq)
            stream->cycles += RTP_SEQ_MOD;
        stream->maxSeq = seq;
        rtp_seen_advance(stream, udelta);
    } else if (udelta <= RTP_SEQ_MOD - RTP_MAX_MISORDER) {
        // A very large jump, two in a row means the sender restarted
        if (seq != stream->badSeq) {
            stream->badSeq = (seq + 1) & (RTP_SEQ_MOD - 1);
            return 0;
        }
        rtp_init_seq(stream, seq);
        // The packet before this one started the new sequence, count it too.
        // baseSeq wraps below 0 when seq is 0, which expected wraps back from.
        stream->baseSeq = (uint32_t)seq - 1;
        stream->seen |= 2;
        stream->received++;
    } else if (behind < RTP_SEEN_WINDOW) {
        // Reordered packet
        stream->seen |= (uint64_t)1 << behind;
    }
    // else reordered further back than the window remembers, counted like RFC 3550 does

    stream->received++;
    return 1;
}

/******************************************************************************/
// Dynamic payload types don't say what their clock rate is, so use the rate the
// timestamps advance at compared to the arrival times and pick the closest real one
LOCAL uint32_t rtp_guess_clock_rate(double rate)
{
    static const uint32_t rates[] = {8000, 16000, 32000, 48000, 90000};

    uint32_t best = rates[0];
    for (int i = 1; i < (int)ARRAY_LEN(rates); i++) {
        // Compare ratios, so the midpoint between two rates is the geometric mean
        if (rate * rate > (double)rates[i - 1] * rates[i])
            best = rates[i];
    }
    return best;
}

/******************************************************************************/
// RFC 3550 A.8, in ms using the packet arrival time
LOCAL void rtp_update_jitter(RTPStream_t *stream, uint64_t arrival, uint32_t ts)
{
    // The first media packet of the stream, or since it restarted
    if (!stream->haveBase) {
        stream->haveBase = 1;
        stream->firstArrival = stream->lastArrival = arrival;
        stream->firstTs = stream->lastTs = ts;
        return;
    }

    // Packets arriving in bursts can make an early guess wrong, a better guess starts the jitter over
    if (stream->guessRate && arrival - stream->firstArrival >= RTP_RATE_MIN_USEC && arrival - stream->firstArrival <= RTP_RATE_MAX_USEC) {
        const int32_t media = (int32_t)(ts - stream->firstTs);
        if (media > 0) {
            const uint32_t clockRate = rtp_guess_clock_rate(media * 1000000.0 / (arrival - stream->firstArrival));
            if (clockRate != stream->clockRate) {
                stream->clockRate = clockRate;
                stream->jitter = 0;
                stream->jitterSum = 0;
                stream->jitterMax = 0;
                stream->jitterCnt = 0;
            }
        }
    }

    // How much longer, or shorter, the packet took to arrive than the one before it
    const double arrivalDiff = (double)(int64_t)(arrival - stream->lastArrival) / 1000.0;
    const double mediaDiff = (int32_t)(ts - stream->lastTs) * 1000.0;
    stream->lastArrival = arrival;
    stream->lastTs = ts;

    if (stream->clockRate == 0)
        return;

    const double d = fabs(arrivalDiff - mediaDiff / stream->clockRate);
    stream->jitter += (d - stream->jitter) / 16.0;
    stream->jitterSum += stream->jitter;
    stream->jitterCnt++;
    if (stream->jitter > stream->jitterMax)
        stream->jitterMax = stream->jitter;
}

/******************************************************************************/
LOCAL RTPStream_t *rtp_find_stream(RTPInfo_t *rtp, uint32_t ssrc)
{
    for (int i = 0; i < rtp->num; i++) {
        if (rtp->streams[i].ssrc == ssrc)
            return &rtp->streams[i];
    }
    return NULL;
}

/******************************************************************************/
LOCAL RTPCandidate_t *rtp_find_candidate(RTPInfo_t *rtp, uint32_t ssrc)
{
    for (int i = 0; i < RTP_MAX_CANDIDATES; i++) {
        if (rtp->candidates[i].used && rtp->candidates[i].ssrc == ssrc)
            return &rtp->candidates[i];
    }
    return NULL;
}

/******************************************************************************/
// Remember the first packet of a SSRC, replacing the others in turn when full
LOCAL void rtp_add_candidate(RTPInfo_t *rtp, uint32_t ssrc, uint8_t pt, uint16_t seq, uint32_t ts, uint64_t arrival)
{
    RTPCandidate_t *cand = NULL;

    for (int i = 0; i < RTP_MAX_CANDIDATES; i++) {
        if (!rtp->candidates[i].used) {
            cand = &rtp->candidates[i];
            break;
        }
    }

    if (!cand) {
        cand = &rtp->candidates[rtp->nextCandidate];
        rtp->nextCandidate = (rtp->nextCandidate + 1) % RTP_MAX_CANDIDATES;
    }

    cand->arrival = arrival;
    cand->ssrc = ssrc;
    cand->ts = ts;
    cand->seq = seq;
    cand->pt = pt;
    cand->used = 1;
}

/******************************************************************************/
// Start a stream with its first packet, NULL if there is no room
LOCAL RTPStream_t *rtp_new_stream(RTPInfo_t *rtp, uint32_t ssrc, uint8_t pt, uint16_t seq)
{
    RTPStream_t *stream = NULL;

    if (!rtp->streams)
        rtp->streams = ARKIME_SIZE_ALLOC0("rtp streams", sizeof(RTPStream_t) * RTP_MAX_STREAMS);

    if (rtp->num < RTP_MAX_STREAMS) {
        stream = &rtp->streams[rtp->num++];
    } else {
        // Reuse a slot that never became a stream
        for (int i = 0; i < RTP_MAX_STREAMS; i++) {
            if (rtp->streams[i].probation) {
                stream = &rtp->streams[i];
                break;
            }
        }
        if (!stream)
            return NULL;
    }

    memset(stream, 0, sizeof(*stream));
    stream->ssrc = ssrc;
    stream->pt = pt;
    if (pt < RTP_STATIC_PT_MAX)
        stream->clockRate = rtpStaticPT[pt].clockRate;
    stream->guessRate = stream->clockRate == 0;
    rtp_init_seq(stream, seq);
    stream->probation = RTP_MIN_SEQUENTIAL;
    stream->received = 1;
    return stream;
}

/******************************************************************************/
LOCAL int rtp_udp_parser(ArkimeSession_t *session, void *uw, const uint8_t *data, int len, int UNUSED(which))
{
    RTPInfo_t *rtp = uw;

    // STUN, DTLS and so on can share the port, RFC 7983
    const int maybeRtp = len >= 8 && (data[0] & 0xc0) == 0x80;

    // Until there is a stream only look at so many packets. ICE and DTLS before
    // WebRTC media don't use up the RTP limit.
    if (!rtp->isRtp) {
        if (maybeRtp ? ++rtp->probed > RTP_MAX_PROBE : ++rtp->other > RTP_MAX_OTHER)
            return ARKIME_PARSER_UNREGISTER;
    }

    if (!maybeRtp)
        return 0;

    // RTCP shares the port when multiplexed, RFC 5761
    if (data[1] >= 192 && data[1] <= 223) {
        if (!rtp->isRtcp && rtp_is_rtcp(data, len)) {
            rtp->isRtcp = 1;
            arkime_session_add_protocol(session, "rtcp");
        }
        return 0;
    }

    if (!rtp_header_len(data, len))
        return 0;

    const uint8_t  pt = data[1] & 0x7f;
    const uint16_t seq = (data[2] << 8) | data[3];
    const uint32_t ts = ((uint32_t)data[4] << 24) | (data[5] << 16) | (data[6] << 8) | data[7];
    const uint32_t ssrc = ((uint32_t)data[8] << 24) | (data[9] << 16) | (data[10] << 8) | data[11];

    const uint64_t arrival = (uint64_t)session->lastPacket.tv_sec * 1000000 + session->lastPacket.tv_usec;

    RTPStream_t *stream = rtp_find_stream(rtp, ssrc);
    if (!stream) {
        RTPCandidate_t *cand = rtp_find_candidate(rtp, ssrc);
        if (!cand) {
            rtp_add_candidate(rtp, ssrc, pt, seq, ts, arrival);
            return 0;
        }

        // The SSRC came back, start the stream with its first packet then add this one
        stream = rtp_new_stream(rtp, ssrc, cand->pt, cand->seq);
        if (!stream)
            return 0;
        rtp_update_jitter(stream, cand->arrival, cand->ts);
        cand->used = 0;
    }

    if (!rtp_update_seq(stream, seq))
        return 0;

    // Other payload types in the stream, such as telephone-event or comfort noise,
    // don't follow the media clock
    if (pt == stream->pt)
        rtp_update_jitter(stream, arrival, ts);

    if (!rtp->isRtp && stream->probation == 0) {
        rtp->isRtp = 1;
        arkime_session_add_protocol(session, "rtp");
    }

    return 0;
}

/******************************************************************************/
// Estimate the MOS from the loss and jitter with the ITU-T G.107 E-model:
//   R = 93.2 - Id - Ie-eff
//   Ie-eff = Ie + (95 - Ie) * Ppl / (Ppl + Bpl)
// Ie and Bpl are the G.113 Appendix I values for the codec, anything else is
// scored as G.711 with packet loss concealment. Only one direction is seen and
// the network delay isn't known, so the delay is the jitter buffer, taken as
// twice the jitter.
LOCAL float rtp_mos(uint8_t pt, double lossPct, double jitterMs)
{
    double ie = 0;
    double bpl = 25.1;

    switch (pt) {
    case 4: // G.723.1
        ie = 15;
        bpl = 16.1;
        break;
    case 18: // G.729A
        ie = 11;
        bpl = 19;
        break;
    }

    const double delay = 2 * jitterMs;
    double       id = 0.024 * delay;
    if (delay > 177.3)
        id += 0.11 * (delay - 177.3);

    const double r = 93.2 - id - (ie + (95 - ie) * lossPct / (lossPct + bpl));

    if (r <= 0)
        return 1.0;
    if (r >= 100)
        return 4.5;

    return 1 + 0.035 * r + r * (r - 60) * (100 - r) * 7e-6;
}

/******************************************************************************/
// The fields are added at save time and cover the packets since the last save,
// so each linked session of a long call has its own values
LOCAL void rtp_save(ArkimeSession_t *session, void *uw, int UNUSED(final))
{
    RTPInfo_t *rtp = uw;

    for (int i = 0; i < rtp->num; i++) {
        RTPStream_t *stream = &rtp->streams[i];

        if (stream->probation)
            continue;

        const uint32_t expected = stream->cycles + stream->maxSeq - stream->baseSeq + 1;
        const uint32_t expectedInterval = stream->expectedCarry + expected - stream->expectedPrior;
        const uint32_t receivedInterval = stream->receivedCarry + stream->received - stream->receivedPrior;

        if (receivedInterval == 0)
            continue;

        // Duplicates can make received larger than expected
        const uint32_t lost = (int32_t)expectedInterval > (int32_t)receivedInterval ? expectedInterval - receivedInterval : 0;
        const double   loss = lost ? 100.0 * lost / expectedInterval : 0;
        const double   jitter = stream->jitterCnt ? stream->jitterSum / stream->jitterCnt : 0;

        char str[12];
        snprintf(str, sizeof(str), "%u", stream->ssrc);
        arkime_field_string_add(ssrcField, session, str, -1, TRUE);

        if (stream->pt < RTP_STATIC_PT_MAX && rtpStaticPT[stream->pt].name) {
            arkime_field_string_add(payloadTypeField, session, rtpStaticPT[stream->pt].name, -1, TRUE);
        } else {
            snprintf(str, sizeof(str), "%u", stream->pt);
            arkime_field_string_add(payloadTypeField, session, str, -1, TRUE);
        }

        arkime_field_int_add(packetsField, session, receivedInterval);
        arkime_field_int_add(lostField, session, lost);
        arkime_field_float_add(lossField, session, round(loss * 100) / 100);
        arkime_field_float_add(jitterField, session, round(jitter * 100) / 100);
        arkime_field_float_add(jitterMaxField, session, round(stream->jitterMax * 100) / 100);
        arkime_field_float_add(mosField, session, round(rtp_mos(stream->pt, loss, jitter) * 100) / 100);

        stream->expectedPrior = expected;
        stream->receivedPrior = stream->received;
        stream->expectedCarry = 0;
        stream->receivedCarry = 0;
        stream->jitterSum = 0;
        stream->jitterMax = 0;
        stream->jitterCnt = 0;
    }
}

/******************************************************************************/
LOCAL void rtp_free(ArkimeSession_t *UNUSED(session), void *uw)
{
    RTPInfo_t *rtp = uw;

    if (rtp->streams)
        ARKIME_SIZE_FREE("rtp streams", rtp->streams);
    ARKIME_TYPE_FREE(RTPInfo_t, rtp);
}

/******************************************************************************/
LOCAL void rtp_register(ArkimeSession_t *session)
{
    // Called for the first packet in each direction
    if (arkime_parsers_has_registered(session, rtp_udp_parser))
        return;

    RTPInfo_t *rtp = ARKIME_TYPE_ALLOC0(RTPInfo_t);
    arkime_parsers_register2(session, rtp_udp_parser, rtp, rtp_free, rtp_save);
}

/******************************************************************************/
// First byte is version 2 with any of the padding, extension and CSRC count bits
LOCAL void rtp_udp_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (session->port1 < 1024 || session->port2 < 1024)
        return;

    if (len >= 2 && data[1] >= 192 && data[1] <= 223) {
        if (!rtp_is_rtcp(data, len))
            return;
        arkime_session_add_protocol(session, "rtcp");
    } else {
        const int hlen = rtp_header_len(data, len);
        if (!hlen)
            return;

        // Only the first packet is checked this closely, so a stream with an
        // unusual one later is still counted.
        // Payload types RFC 3551 leaves unassigned (35-71, 77-95) or reserves for RTCP (72-76)
        const uint8_t pt = data[1] & 0x7f;
        if (pt >= RTP_STATIC_PT_MAX && pt < 96)
            return;

        // The last byte of a padded packet is the padding length, counting itself.
        // SRTP puts its tag after the padding, so a padded first SRTP packet is
        // missed here, but not the first packet the other way or STUN before it.
        if ((data[0] & 0x20) && (data[len - 1] == 0 || data[len - 1] > len - hlen))
            return;
    }

    // Not tagged rtp until the parser has seen a stream
    rtp_register(session);
}

/******************************************************************************/
// WebRTC and ICE media starts with STUN on the same ports, RFC 7983
LOCAL void rtp_stun_classify(ArkimeSession_t *session, const uint8_t *data, int len, int UNUSED(which), void *UNUSED(uw))
{
    if (session->port1 < 1024 || session->port2 < 1024)
        return;

    if (len < 20 || memcmp(data + 4, "\x21\x12\xa4\x42", 4) != 0)
        return;

    rtp_register(session);
}

/******************************************************************************/
void arkime_parser_init()
{
    ssrcField = arkime_field_define("rtp", "termfield",
                                    "rtp.ssrc", "SSRC", "rtp.ssrc",
                                    "RTP synchronization source of each stream",
                                    ARKIME_FIELD_TYPE_STR_ARRAY, ARKIME_FIELD_FLAG_CNT,
                                    (char *)NULL);

    payloadTypeField = arkime_field_define("rtp", "uptermfield",
                                           "rtp.payload-type", "Payload Type", "rtp.payloadType",
                                           "RTP payload type of each stream, the RFC 3551 name or the number",
                                           ARKIME_FIELD_TYPE_STR_ARRAY, ARKIME_FIELD_FLAG_CNT,
                                           (char *)NULL);

    packetsField = arkime_field_define("rtp", "integer",
                                       "rtp.packets", "Packets", "rtp.packets",
                                       "RTP packets seen for each stream",
                                       ARKIME_FIELD_TYPE_INT_ARRAY, 0,
                                       (char *)NULL);

    lostField = arkime_field_define("rtp", "integer",
                                    "rtp.lost", "Lost", "rtp.lost",
                                    "RTP packets missing from the sequence numbers of each stream",
                                    ARKIME_FIELD_TYPE_INT_ARRAY, 0,
                                    (char *)NULL);

    lossField = arkime_field_define("rtp", "float",
                                    "rtp.loss", "Loss %", "rtp.loss",
                                    "RTP packet loss percentage (0-100) of each stream",
                                    ARKIME_FIELD_TYPE_FLOAT_ARRAY, 0,
                                    (char *)NULL);

    jitterField = arkime_field_define("rtp", "float",
                                      "rtp.jitter", "Jitter", "rtp.jitter",
                                      "RTP mean interarrival jitter in milliseconds of each stream (RFC 3550)",
                                      ARKIME_FIELD_TYPE_FLOAT_ARRAY, 0,
                                      (char *)NULL);

    jitterMaxField = arkime_field_define("rtp", "float",
                                         "rtp.jitter-max", "Max Jitter", "rtp.jitterMax",
                                         "RTP maximum interarrival jitter in milliseconds of each stream (RFC 3550)",
                                         ARKIME_FIELD_TYPE_FLOAT_ARRAY, 0,
                                         (char *)NULL);

    mosField = arkime_field_define("rtp", "float",
                                   "rtp.mos", "MOS", "rtp.mos",
                                   "Estimated mean opinion score (1.0-4.5) of each stream from its loss and jitter (ITU-T G.107 E-model)",
                                   ARKIME_FIELD_TYPE_FLOAT_ARRAY, 0,
                                   (char *)NULL);

    // Version 2 with any padding, extension and CSRC count bits
    static uint8_t firstByte[64];
    for (int i = 0; i < 64; i++) {
        firstByte[i] = 0x80 | i;
        arkime_parsers_classifier_register_udp("rtp", NULL, 0, firstByte + i, 1, rtp_udp_classify);
    }

    // The same first bytes stun.c uses
    arkime_parsers_classifier_register_udp("rtp", NULL, 0, (uint8_t *)"\x00\x01\x00", 3, rtp_stun_classify);
    arkime_parsers_classifier_register_udp("rtp", NULL, 0, (uint8_t *)"\x01\x01\x00", 3, rtp_stun_classify);
}
