/* reader-snf.c  -- snf instead of libpcap
 *
 * Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "arkime.h"
#include <errno.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "snf.h"
#include "pcap.h"


extern ArkimeConfig_t        config;

#define MAX_RINGS 10
#define MAX_PROCS 10

LOCAL snf_handle_t           handles[MAX_INTERFACES];
LOCAL snf_ring_t             rings[MAX_INTERFACES][MAX_RINGS];
LOCAL int                    portnums[MAX_INTERFACES];
LOCAL int                    snfNumRings;
LOCAL int                    snfNumProcs;
LOCAL int                    snfProcNum;
LOCAL uint64_t               totalPktsRead[MAX_INTERFACES][MAX_RINGS];
LOCAL struct bpf_program     bpf;
LOCAL gboolean               useBpf;

/******************************************************************************/
LOCAL int reader_snf_stats(ArkimeReaderStats_t *stats)
{
    struct snf_ring_stats ss;

    stats->dropped = 0;
    stats->total = 0;

    int i, r;
    int ringStartOffset = (snfProcNum - 1) * snfNumRings;
    for (i = 0; config.interface[i]; i++) {
        for (r = ringStartOffset; r < (ringStartOffset + snfNumRings); r++) {

            // Use the packets read stats accumulated in capture
            stats->total += totalPktsRead[i][r];

            int err = snf_ring_getstats(rings[i][r], &ss);

            if (err)
                continue;
            //
            // Myricom reports drops at the NIC level
            // not by ring, so we need to distribute
            // the drops across all rings so we don't overstate.
            // Unfortunately, in multi-process mode you can't tell
            // which process is responsible for the drops, but the
            // inability to tie overrun drops to a particular ring
            // is not possible in the current SNF implementation
            //
            if (r == ringStartOffset) { // Overflows are not reported per ring...
                stats->dropped += (ss.ring_pkt_overflow / snfNumProcs);
            }
            // The previous implementation read this statistic
            // from Myricom, but this is documented to be an estimate.
            // We instead use actual/observed packet counts
            // stats->total += ss.ring_pkt_recv;
        }
    }
    return 0;
}
/******************************************************************************/
LOCAL void *reader_snf_thread(gpointer posv)
{

    long full = (long)posv;
    long pos = full & 0xff;
    long offset = (full >> 8) & 0xff;
    gpointer ring = rings[pos][offset];
    struct snf_recv_req req;

    ArkimePacketBatch_t batch;
    arkime_packet_batch_init(&batch);
    while (!config.quitting) {
        int err = snf_ring_recv(ring, 1000, &req);
        if (err) {
            if (err == EBUSY || err == EAGAIN || err == EINTR) {
                // Idle, make sure any batched packets are processed
                arkime_packet_batch_flush(&batch);
                continue;
            }
            LOG("SNF quitting %d", err);
            arkime_quit();
            break;
        }

        if (useBpf && pcap_offline_filter(&bpf, &(struct pcap_pkthdr){.caplen = req.length, .len = req.length}, (u_char *)req.pkt_addr) == 0)
            continue;

        // pktlen is 16 bits, usually LRO is still enabled
        if (unlikely(req.length > ARKIME_PACKET_MAX_LEN)) {
            LOG_RATE(60, "WARNING - Skipping packet of %u bytes, max is %d\n"
                     "See https://arkime.com/faq#arkime_requires_full_packet_captures_error",
                     req.length, ARKIME_PACKET_MAX_LEN);
            continue;
        }

        ArkimePacket_t *packet = arkime_packet_alloc();

        packet->pkt           = (u_char *)req.pkt_addr;
        packet->ts.tv_sec     = req.timestamp / 1000000000;
        packet->ts.tv_usec    = (req.timestamp / 1000) % 1000000;
        packet->pktlen        = req.length;
        packet->readerPos     = pos;

        //
        // Add a packet read to the stats accumulator for this ring.
        totalPktsRead[pos][offset] += 1;

        arkime_packet_batch(&batch, packet);

        if (batch.count > 10000)
            arkime_packet_batch_flush(&batch);
    }
    arkime_packet_batch_flush(&batch);
    return NULL;
}
/******************************************************************************/
LOCAL void reader_snf_start()
{
    for (int i = 0; config.interface[i]; i++)
        arkime_packet_set_interface(i, 0, DLT_EN10MB, config.snapLen);

    int ringStartOffset = (snfProcNum - 1) * snfNumRings;
    int i, r;
    for (i = 0; config.interface[i]; i++) {
        for (r = ringStartOffset; r < (ringStartOffset + snfNumRings); r++) {

            totalPktsRead[i][r] = 0;

            char name[100];
            snprintf(name, sizeof(name), "arkime-snf%d-%d", i, r);
            g_thread_unref(g_thread_new(name, &reader_snf_thread, (gpointer)(long)(i | r << 8)));
        }
        snf_start(handles[i]);
    }
}
/******************************************************************************/
LOCAL void reader_snf_init(const char *UNUSED(name))
{
    struct snf_ifaddrs *ifaddrs;

    snfNumRings = arkime_config_int(NULL, "snfNumRings", 1, 1, MAX_RINGS);
    snfNumProcs = arkime_config_int(NULL, "snfNumProcs", 1, 1, MAX_PROCS);
    snfProcNum  = arkime_config_int(NULL, "snfProcNum", 0, 0, MAX_PROCS);

    // Quick config sanity check for clustered processes
    if (snfNumProcs > 1) {
        if (snfProcNum == 0) {
            CONFIGEXIT("Myricom: snfNumProcs set > 1 but snfProcNum not present in config");
        }
    } else {
        snfProcNum = 1;
    }

    int snfDataRingSize = arkime_config_int(NULL, "snfDataRingSize", 0, 0, 0x7fffffff);
    int snfFlags = arkime_config_int(NULL, "snfFlags", -1, 0, -1);

    if (config.bpf) {
        arkime_readers_compile_bpf("Myricom", DLT_EN10MB, config.snapLen, config.bpf, &bpf);
        useBpf = TRUE;
    }

    int err;
    if ((err = snf_init(SNF_VERSION_API)) != 0) {
        CONFIGEXIT("Myricom: failed in snf_init(%d) = %d", SNF_VERSION_API, err);
    }

    if ((err = snf_getifaddrs(&ifaddrs)) || ifaddrs == NULL) {
        CONFIGEXIT("Myricom: failed in snf_getifaddrs %d", err);
    }

    int ringStartOffset = (snfProcNum - 1) * snfNumRings;
    if (ringStartOffset + snfNumRings > MAX_RINGS) {
        CONFIGEXIT("Myricom: snfProcNum * snfNumRings (%d) exceeds MAX_RINGS (%d)", ringStartOffset + snfNumRings, MAX_RINGS);
    }
    int i, r;
    for (i = 0; config.interface[i]; i++) {
        const struct snf_ifaddrs *ifa = ifaddrs;
        portnums[i] = -1;

        while (ifa) {
            if (strcmp(config.interface[i], ifa->snf_ifa_name) == 0) {
                portnums[i] = ifa->snf_ifa_portnum;
                break;
            }
            ifa = ifa->snf_ifa_next;
        }

        if (portnums[i] == -1 && sscanf(config.interface[i], "snf%d", &portnums[i]) != 1) {
            CONFIGEXIT("Myricom: Couldn't find interface '%s'", config.interface[i]);
        }

        err  = snf_open(portnums[i], snfNumRings * snfNumProcs, NULL, snfDataRingSize, snfFlags, &handles[i]);
        if (err != 0) {
            CONFIGEXIT("Myricom: Couldn't open interface '%s' %d", config.interface[i], err);
        }

        for (r = ringStartOffset; r < (ringStartOffset + snfNumRings); r++) {
            err = snf_ring_open(handles[i], &rings[i][r]);
            if (err != 0) {
                CONFIGEXIT("Myricom: Couldn't open ring %d for interface '%s' %d", r, config.interface[i], err);
            }
        }

    }

    snf_freeifaddrs(ifaddrs);

    arkime_reader_start         = reader_snf_start;
    arkime_reader_stats         = reader_snf_stats;
}
/******************************************************************************/
void arkime_plugin_init()
{
    arkime_readers_add("snf", reader_snf_init);
}
