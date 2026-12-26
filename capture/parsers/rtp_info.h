/* Copyright 2026 All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Static RTP payload types from RFC 3551 section 6, shared by rtp.c and the
 * SDP parsing in sip.c
 */
#ifndef _RTP_INFO_H
#define _RTP_INFO_H

#define RTP_STATIC_PT_MAX 35

typedef struct {
    const char *name;
    uint32_t    clockRate;
} RTPStaticPT_t;

LOCAL const RTPStaticPT_t rtpStaticPT[RTP_STATIC_PT_MAX] = {
    [0]  = {"PCMU",  8000},
    [3]  = {"GSM",   8000},
    [4]  = {"G723",  8000},
    [5]  = {"DVI4",  8000},
    [6]  = {"DVI4",  16000},
    [7]  = {"LPC",   8000},
    [8]  = {"PCMA",  8000},
    [9]  = {"G722",  8000},
    [10] = {"L16",   44100},
    [11] = {"L16",   44100},
    [12] = {"QCELP", 8000},
    [13] = {"CN",    8000},
    [14] = {"MPA",   90000},
    [15] = {"G728",  8000},
    [16] = {"DVI4",  11025},
    [17] = {"DVI4",  22050},
    [18] = {"G729",  8000},
    [25] = {"CELB",  90000},
    [26] = {"JPEG",  90000},
    [28] = {"NV",    90000},
    [31] = {"H261",  90000},
    [32] = {"MPV",   90000},
    [33] = {"MP2T",  90000},
    [34] = {"H263",  90000}
};

#endif
