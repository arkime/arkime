/******************************************************************************/
/* reader-netmap.c  -- Reader using NETMAP
 *
 * For FreeBSD
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define _FILE_OFFSET_BITS 64
#include "arkime.h"

#if !defined(__FreeBSD__)
void reader_netmap_init(const char *UNUSED(name))
{
    CONFIGEXIT("Netmap reader only supported on FreeBSD");
}
#else

#include <errno.h>
#include <net/if.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <poll.h>
#include <net/netmap.h>
#include "pcap.h"
#define NETMAP_WITH_LIBS
#undef strncpy
#include <net/netmap_user.h>

extern ArkimeConfig_t        config;

typedef struct {
    struct nm_desc          *nmd;
    uint8_t                  interfacePos;
    uint8_t                  threadNum;
    uint16_t                 ringStart;
    uint16_t                 ringEnd;
    uint64_t                 packets;
} ArkimeNetmap_t;

#define MAX_NETMAP_READERS (MAX_INTERFACES * MAX_THREADS_PER_INTERFACE)

LOCAL ArkimeNetmap_t         readers[MAX_NETMAP_READERS];
LOCAL int                    numReaders;
LOCAL int                    threadsPerInterface;
LOCAL struct nm_desc        *nmdPerInterface[MAX_INTERFACES];
LOCAL ArkimeReaderStats_t    gStats;
LOCAL ARKIME_LOCK_DEFINE(gStats);
LOCAL struct bpf_program     bpf;
LOCAL gboolean               useBpf;

/******************************************************************************/
LOCAL int reader_netmap_stats(ArkimeReaderStats_t *stats)
{
    ARKIME_LOCK(gStats);
    memset(&gStats, 0, sizeof(gStats));

    // nm_desc.st is only maintained by libnetmap's nm_dispatch/nm_nextpkt;
    // we read the rings directly, so count packets ourselves
    for (int i = 0; i < numReaders; i++) {
        gStats.total += readers[i].packets;
    }
    *stats = gStats;
    ARKIME_UNLOCK(gStats);
    return 0;
}

/******************************************************************************/
LOCAL void *reader_netmap_thread(gpointer readerv)
{
    ArkimeNetmap_t *reader = (ArkimeNetmap_t *)readerv;
    int initFunc = arkime_get_named_func("arkime_reader_thread_init");
    arkime_call_named_func(initFunc, reader->interfacePos, NULL);

    ArkimePacketBatch_t batch;
    arkime_packet_batch_init(&batch);

    struct pollfd pfd;
    memset(&pfd, 0, sizeof(pfd));
    pfd.fd = NETMAP_FD(reader->nmd);
    pfd.events = POLLIN;

    while (!config.quitting) {
        int poll_result = poll(&pfd, 1, 100);
        if (poll_result == 0 || poll_result < 0) {
            if (poll_result < 0 && errno != EINTR && errno != EAGAIN) {
                LOG("Netmap poll error on %s (thread %d): %s", config.interface[reader->interfacePos], reader->threadNum, strerror(errno));
            }
            continue;
        }

        // Process received packets from assigned rings
        for (uint16_t ring_idx = reader->ringStart; ring_idx <= reader->ringEnd; ring_idx++) {
            struct netmap_ring *ring = NETMAP_RXRING(reader->nmd->nifp, ring_idx);

            while (!nm_ring_empty(ring)) {
                uint32_t i = ring->cur;
                struct netmap_slot *slot = &ring->slot[i];
                unsigned char *buf = (unsigned char *)NETMAP_BUF(ring, slot->buf_idx);

                if (!useBpf || pcap_offline_filter(&bpf, &(struct pcap_pkthdr){.caplen = slot->len, .len = slot->len}, buf) != 0) {
                    ArkimePacket_t *packet = arkime_packet_alloc();
                    packet->pkt = buf;
                    packet->pktlen = slot->len;

                    // Get current time for packet timestamp
                    struct timeval tv;
                    gettimeofday(&tv, NULL);
                    packet->ts = tv;

                    packet->readerPos = reader->interfacePos;

                    arkime_packet_batch(&batch, packet);
                    reader->packets++;
                }

                ring->head = ring->cur = nm_ring_next(ring, i);
            }
        }

        arkime_packet_batch_flush(&batch);
    }

    int exitFunc = arkime_get_named_func("arkime_reader_thread_exit");
    arkime_call_named_func(exitFunc, reader->interfacePos, NULL);
    return NULL;
}

/******************************************************************************/
LOCAL void netmap_set_filter(const char *filterstr)
{
    arkime_readers_compile_bpf("Netmap", DLT_EN10MB, config.snapLen, filterstr, &bpf);
    useBpf = TRUE;
}

/******************************************************************************/
LOCAL void reader_netmap_start()
{
    char name[100];
    for (int i = 0; i < numReaders; i++) {
        snprintf(name, sizeof(name), "arkime-netmap%d-%d", readers[i].interfacePos, readers[i].threadNum);
        g_thread_unref(g_thread_new(name, &reader_netmap_thread, &readers[i]));
    }
}

/******************************************************************************/
LOCAL void reader_netmap_exit()
{
    for (int i = 0; config.interface[i]; i++) {
        if (nmdPerInterface[i]) {
            nm_close(nmdPerInterface[i]);
            nmdPerInterface[i] = NULL;
        }
    }
}

/******************************************************************************/
void reader_netmap_init(const char *UNUSED(name))
{
    arkime_config_check("netmap", "netmapThreads", NULL);

    threadsPerInterface = arkime_config_int(NULL, "netmapThreads", 1, 1, MAX_THREADS_PER_INTERFACE);
    for (int i = 0; config.interface[i]; i++)
        arkime_packet_set_interface(i, 0, DLT_EN10MB, config.snapLen);

    if (config.bpf) {
        netmap_set_filter(config.bpf);
    }

    char nmspec[256];
    numReaders = 0;

    for (int i = 0; config.interface[i]; i++) {
        // Open a single netmap descriptor per interface
        snprintf(nmspec, sizeof(nmspec), "netmap:%s", config.interface[i]);

        struct nm_desc *nmd = nm_open(nmspec, NULL, 0, NULL);
        if (!nmd) {
            CONFIGEXIT("Failed to open netmap on interface %s: %s", config.interface[i], strerror(errno));
        }

        nmdPerInterface[i] = nmd;

        if (config.debug) {
            LOG("Netmap opened on interface %s with %d RX rings", config.interface[i], nmd->nifp->ni_rx_rings);
        }

        if (nmd->nifp->ni_rx_rings == 0) {
            CONFIGEXIT("Interface %s reports 0 RX rings", config.interface[i]);
        }

        // Don't create more threads than there are rings - any extra threads
        // would have no rings to read from
        int numThreads = threadsPerInterface;
        if (numThreads > nmd->nifp->ni_rx_rings) {
            LOG("WARNING - netmapThreads (%d) is more than the %d RX rings available on %s, using %d threads instead",
                numThreads, nmd->nifp->ni_rx_rings, config.interface[i], nmd->nifp->ni_rx_rings);
            numThreads = nmd->nifp->ni_rx_rings;
        }

        // Evenly distribute rings across threads - the first `extraRings` threads
        // get one extra ring each so no single thread is overloaded and every
        // ring index handed out is guaranteed to be < ni_rx_rings
        const uint16_t ringsPerThread = nmd->nifp->ni_rx_rings / numThreads;
        const uint16_t extraRings = nmd->nifp->ni_rx_rings % numThreads;

        // Create reader threads with assigned rings
        uint16_t nextRing = 0;
        for (int t = 0; t < numThreads; t++) {
            if (numReaders >= MAX_NETMAP_READERS) {
                CONFIGEXIT("Too many reader threads, max is %d", MAX_NETMAP_READERS);
            }

            const uint16_t thisThreadRings = ringsPerThread + (t < extraRings ? 1 : 0);

            ArkimeNetmap_t *reader = &readers[numReaders];
            reader->nmd = nmd;
            reader->interfacePos = i;
            reader->threadNum = t;
            reader->ringStart = nextRing;
            reader->ringEnd = nextRing + thisThreadRings - 1;
            nextRing += thisThreadRings;

            if (config.debug) {
                LOG("Thread %d for interface %s assigned rings %u-%u", t, config.interface[i], reader->ringStart, reader->ringEnd);
            }

            numReaders++;
        }
    }

    arkime_reader_start = reader_netmap_start;
    arkime_reader_exit = reader_netmap_exit;
    arkime_reader_stats = reader_netmap_stats;
}

#endif // __FreeBSD__
