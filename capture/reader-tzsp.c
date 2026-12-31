/******************************************************************************/
/* reader-tzsp.c  -- Reader supporting tzsp
 *
 * readerMethod=tzsp
 *
 * Copyright 2022 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <sys/socket.h>
#include <arpa/inet.h>
#include "gio/gio.h"
#include "glib-object.h"
#include "pcap.h"
#include "arkime.h"
extern ArkimeConfig_t        config;

LOCAL uint64_t              dropped;
LOCAL uint64_t              packets;

LOCAL int                   tzspPort;

LOCAL struct bpf_program    bpfp;

/******************************************************************************/
LOCAL void *tzsp_thread(gpointer UNUSED(uw))
{
    GError                   *error = NULL;
    GSocket                  *socket;
    GSocketAddress           *addr;

    int initFunc = arkime_get_named_func("arkime_reader_thread_init");
    arkime_call_named_func(initFunc, 0, NULL);

    socket = g_socket_new(G_SOCKET_FAMILY_IPV4, G_SOCKET_TYPE_DATAGRAM, G_SOCKET_PROTOCOL_UDP, &error);

    if (!socket || error) {
        CONFIGEXIT("Error creating tzsp: %s", arkime_gerror_message(error));
    }

    addr = g_inet_socket_address_new(g_inet_address_new_any(G_SOCKET_FAMILY_IPV4), tzspPort);

    if (!g_socket_bind(socket, addr, TRUE, &error)) {
        CONFIGEXIT("Error binding tzsp: %s", arkime_gerror_message(error));
    }

    g_object_unref(addr);

    // Timeout the receive so the loop notices config.quitting on a quiet link
    g_socket_set_timeout(socket, 1);

    ArkimePacketBatch_t   batch;
    arkime_packet_batch_init(&batch);
    while (!config.quitting) {
        gchar             buf[0xffff];

        gsize len = g_socket_receive(socket, buf, sizeof(buf), NULL, &error);
        if (error) {
            if (g_error_matches(error, G_IO_ERROR, G_IO_ERROR_TIMED_OUT)) {
                g_clear_error(&error);
                continue;
            }
            LOG("Error: %s", arkime_gerror_message(error));
            g_clear_error(&error);
            dropped++;
            continue;
        }

        if (len <= 10) {
            dropped++;
            continue;
        }

        BSB bsb;
        BSB_INIT(bsb, buf, len);

        int version = 0;
        BSB_IMPORT_u08(bsb, version);
        if (version != 1) { // Only support version 1
            dropped++;
            continue;
        }

        int type = 0;
        BSB_IMPORT_u08(bsb, type);

        if (type > 1) { // Only support RECEIVED/TRANSMIT
            dropped++;
            continue;
        }

        int encap = 0;
        BSB_IMPORT_u16(bsb, encap);
        if (encap != 1) { // Only support 1 Ethernet
            dropped++;
            continue;
        }

        while (!BSB_IS_ERROR(bsb) && BSB_REMAINING(bsb) > 2) {
            int tag = 0;
            BSB_IMPORT_u08(bsb, tag);
            if (tag == 0) // PADDING
                continue;
            if (tag == 1) // END
                break;

            int taglen = 0;
            BSB_IMPORT_u08(bsb, taglen);
            BSB_IMPORT_skip(bsb, taglen);
        }

        if (BSB_IS_ERROR(bsb) || BSB_REMAINING(bsb) < 6) {
            dropped++;
            continue;
        }

        packets++;

        if (config.bpf && !pcap_offline_filter(&bpfp, &(struct pcap_pkthdr){.caplen = BSB_REMAINING(bsb), .len = BSB_REMAINING(bsb)}, BSB_WORK_PTR(bsb))) {
            continue;
        }

        ArkimePacket_t *packet = arkime_packet_alloc();
        packet->pktlen        = BSB_REMAINING(bsb);
        packet->pkt           = BSB_WORK_PTR(bsb);
        packet->readerPos     = 0;
        gettimeofday(&packet->ts, NULL);

        arkime_packet_batch(&batch, packet);
        arkime_packet_batch_flush(&batch);
    }

    int exitFunc = arkime_get_named_func("arkime_reader_thread_exit");
    arkime_call_named_func(exitFunc, 0, NULL);

    return NULL;
}

/******************************************************************************/
LOCAL void tzsp_server_start()
{
    g_thread_unref(g_thread_new("reader-tzsp", &tzsp_thread, NULL));
}
/******************************************************************************/
LOCAL int tzsp_stats(ArkimeReaderStats_t *stats)
{
    stats->dropped = dropped;
    stats->total = packets;
    return 0;
}
/******************************************************************************/
void reader_tzsp_init(const char *UNUSED(name))
{
    tzspPort = arkime_config_int(NULL, "tzspPort", 37008, 1, 0xffff);

    arkime_reader_start         = tzsp_server_start;
    arkime_reader_stats         = tzsp_stats;
    if (config.bpf) {
        arkime_readers_compile_bpf("TZSP", DLT_EN10MB, config.snapLen, config.bpf, &bpfp);
    }

    arkime_packet_set_interface(0, 0, DLT_EN10MB, config.snapLen);
}
