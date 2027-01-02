/******************************************************************************/
/* reader-pcapoverip.c  -- Reader supporting pcap-over-ip
 *
 * readerMethod=pcap-over-ip-client will connect out to host:port list in interface
 *   and expect to receive 1 PCAP file to process
 *   Test with nc -l 57013 < tests/pcap/bigendian.pcap
 * readerMethod=pcap-over-ip-server will listen to pcapOverIpPort
 *   and expect to receive 1 PCAP file to process per connection
 *   Test with nc localhost:57012 < tests/pcap/bigendian.pcap
 *
 * Copyright 2020 AOL Inc. All rights reserved.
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

LOCAL ArkimePacketBatch_t   batch;
LOCAL uint64_t              packets;

LOCAL int                   port;

// Peers can send different link types, so the bpf is compiled for each one seen
LOCAL struct bpf_program    bpfp[ARKIME_DLT_MAX];
LOCAL uint8_t               bpfState[ARKIME_DLT_MAX]; // 0 not tried, 1 compiled, 2 failed

typedef struct {
    GSocket                *socket;
    char                    data[ARKIME_PACKET_MAX_LEN + 16 + 24];
    uint32_t                len;
    int                     readWatch;
    int                     interface;
    int                     interfaceIndex;
    int                     dltIndex;
    uint16_t                state: 1;
    uint16_t                needSwap: 1;
    uint16_t                isClient: 1;
    uint16_t                isNanosecond: 1;
} POIClient_t;

LOCAL int                   isConnected[MAX_INTERFACES];
LOCAL GHashTable           *clients;     // all live POIClient_t so stop can close them
LOCAL gint                  serverWatch;
LOCAL GSocket              *serverSocket; // listening socket so stop can close it
LOCAL guint                 checkTimer;

// Server connections share reader slot 0, each gets its own interface so one peer's DLT can't change another's
LOCAL uint8_t               serverIfaceInUse[ARKIME_MAX_INTERFACES_PER_FILE];
LOCAL int                   serverIfaceNext;

#define SWAP32(x) ((((x)&0xff000000) >> 24) | (((x)&0x00ff0000) >> 8) | (((x)&0x0000ff00) << 8) | (((x)&0x000000ff) << 24))
#define SWAP16(x) ((((x)&0xff00) >> 8) | (((x)&0x00ff) << 8))

/******************************************************************************/
LOCAL void pcapoverip_client_free(POIClient_t *poic)
{
    if (poic->isClient) {
        isConnected[poic->interface] = 0;
    } else {
        serverIfaceInUse[poic->interfaceIndex] = 0;
    }
    g_hash_table_remove(clients, poic);
    g_source_remove(poic->readWatch);
    g_object_unref(poic->socket);

    ARKIME_TYPE_FREE(POIClient_t, poic);
}
/******************************************************************************/
LOCAL gboolean pcapoverip_bpf_compile(int dltIndex, int dlt)
{
    if (bpfState[dltIndex] == 0) {
        pcap_t *dead = pcap_open_dead(dlt, config.snapLen);
        if (dead && pcap_compile(dead, &bpfp[dltIndex], config.bpf, 1, PCAP_NETMASK_UNKNOWN) == 0) {
            bpfState[dltIndex] = 1;
        } else {
            LOG("ERROR - PcapOverIP: Couldn't compile bpf filter '%s' for link type %d: %s", config.bpf, dlt, dead ? pcap_geterr(dead) : "no pcap handle");
            bpfState[dltIndex] = 2;
        }
        if (dead)
            pcap_close(dead);
    }
    return bpfState[dltIndex] == 1;
}
/******************************************************************************/
SUPPRESS_ALIGNMENT
LOCAL gboolean pcapoverip_client_read_cb(gint UNUSED(fd), GIOCondition cond, gpointer data)
{
    POIClient_t *poic = (POIClient_t *)data;

    // LOG("fd: %d cond: %x data: %p", fd, cond, data);
    GError              *error = 0;

    int len = g_socket_receive(poic->socket, poic->data + poic->len, sizeof(poic->data) - poic->len, NULL, &error);

    if (error || cond & (G_IO_HUP | G_IO_ERR) || len <= 0) {
        if (error) {
            LOG("ERROR - Receive Error: %s", arkime_gerror_message(error));
            g_error_free(error);
        }
        pcapoverip_client_free(poic);
        return FALSE;
    }
    poic->len += len;
    uint32_t pos = 0;
    while (pos < poic->len) {
        if (poic->state == 0) {
            if (poic->len - pos < 24) // Not enough for pcap file header
                break;

            ArkimePcapFileHdr_t *h = (ArkimePcapFileHdr_t *)(poic->data + pos);

            if (h->magic != 0xa1b2c3d4 && h->magic != 0xd4c3b2a1 &&
                h->magic != 0xa1b23c4d && h->magic != 0x4d3cb2a1) {
                LOG("ERROR - Unknown magic 0x%x", h->magic);
                pcapoverip_client_free(poic);
                return FALSE;
            }

            poic->needSwap = (h->magic == 0xd4c3b2a1 || h->magic == 0x4d3cb2a1);
            poic->isNanosecond = (h->magic == 0xa1b23c4d || h->magic == 0x4d3cb2a1);

            if (poic->needSwap) {
                h->dlt = SWAP32(h->dlt);
            }

            // Don't exit, a remote peer shouldn't be able to kill the capture process
            poic->dltIndex = arkime_packet_dlt_to_index(h->dlt);
            if (poic->dltIndex < 0) {
                LOG_RATE(60, "ERROR - Unsupported pcap link type %u from pcap-over-ip peer, closing connection", h->dlt);
                pcapoverip_client_free(poic);
                return FALSE;
            }
            if (config.bpf && !pcapoverip_bpf_compile(poic->dltIndex, h->dlt)) {
                LOG_RATE(60, "ERROR - No bpf filter for link type %u from pcap-over-ip peer, closing connection", h->dlt);
                pcapoverip_client_free(poic);
                return FALSE;
            }
            arkime_packet_set_interface(poic->interface, poic->interfaceIndex, h->dlt, config.snapLen);

            poic->state = 1;
            pos += 24;
            continue;
        }

        if (poic->len - pos < 16) // Not enough for packet header
            break;

        struct arkime_pcap_sf_pkthdr *ph = (struct arkime_pcap_sf_pkthdr *)(poic->data + pos);

        ArkimePacket_t *packet = arkime_packet_alloc();
        uint32_t origlen = 0;
        uint32_t caplen = 0;
        if (poic->needSwap) {
            caplen = SWAP32(ph->caplen);
            origlen = SWAP32(ph->pktlen);
            packet->ts.tv_sec = SWAP32(ph->ts.tv_sec);
            packet->ts.tv_usec = SWAP32(ph->ts.tv_usec);
        } else {
            caplen = ph->caplen;
            origlen = ph->pktlen;
            packet->ts.tv_sec = ph->ts.tv_sec;
            packet->ts.tv_usec = ph->ts.tv_usec;
        }

        if (poic->isNanosecond)
            packet->ts.tv_usec = packet->ts.tv_usec / 1000;

        if (unlikely(caplen != origlen) && !config.readTruncatedPackets && !config.ignoreErrors) {
            // Don't exit, a remote peer shouldn't be able to kill the capture process
            if (unlikely(caplen > ARKIME_PACKET_MAX_LEN)) {
                // Packet too large to ever fit in pktlen, can't skip it, close connection
                LOG("ERROR - Arkime requires full packet captures caplen: %u pktlen: %u, closing connection\n"
                    "See https://arkime.com/faq#arkime_requires_full_packet_captures_error",
                    caplen, origlen);
                arkime_packet_free(packet);
                pcapoverip_client_free(poic);
                return FALSE;
            }
            if (poic->len - pos < 16 + caplen) { // Not enough data to skip packet yet
                arkime_packet_free(packet);
                break;
            }
            LOG_RATE(60, "ERROR - Arkime requires full packet captures caplen: %u pktlen: %u, skipping packet\n"
                         "See https://arkime.com/faq#arkime_requires_full_packet_captures_error",
                     caplen, origlen);
            arkime_packet_free(packet);
            pos += 16 + caplen;
            continue;
        }

        if (unlikely(caplen > ARKIME_PACKET_MAX_LEN)) {
            // Don't exit, a remote peer shouldn't be able to kill the capture process
            if (!config.ignoreErrors)
                LOG("ERROR - The packet length %u is too large, closing connection.", caplen);
            arkime_packet_free(packet);
            pcapoverip_client_free(poic);
            return FALSE;
        }

        if (poic->len - pos < 16 + caplen) { // Not enough data for packet
            arkime_packet_free(packet);
            break;
        }

        packet->pktlen        = caplen;
        packet->pkt           = (u_char *)poic->data + pos + 16;
        packet->readerPos     = poic->interface;
        packet->interfaceIndex = poic->interfaceIndex;

        if (config.bpf && !pcap_offline_filter(&bpfp[poic->dltIndex], &(struct pcap_pkthdr){.caplen = packet->pktlen, .len = packet->pktlen}, packet->pkt)) {
            arkime_packet_free(packet);
        } else {
            arkime_packet_batch(&batch, packet);
        }

        pos += 16 + caplen;
        packets++;
    }

    if (pos > 0) { // We processed some of the buffer!
        if (poic->state == 1) {
            arkime_packet_batch_flush(&batch);
        }
        memmove(poic->data, poic->data + pos, poic->len - pos);
        poic->len -= pos;
    }

    return TRUE;
}
/******************************************************************************/
LOCAL void pcapoverip_client_connect(int interface)
{
    GError                   *error = NULL;
    GSocketConnectable       *connectable;
    GSocketAddressEnumerator *enumerator;
    GSocketAddress           *sockaddr;

    connectable = g_network_address_parse(config.interface[interface], port, &error);

    if (error) {
        LOGEXIT("ERROR - Couldn't parse connect string of %s", config.interface[interface]);
    }

    enumerator = g_socket_connectable_enumerate(connectable);
    g_object_unref(connectable);

    GSocket *conn = NULL;
    while (!conn && (sockaddr = g_socket_address_enumerator_next(enumerator, NULL, &error))) {
        GSocketFamily family = g_socket_address_get_family(sockaddr);
        conn = g_socket_new(family, G_SOCKET_TYPE_STREAM, G_SOCKET_PROTOCOL_TCP, &error);

        if (!error) {
            g_socket_set_blocking(conn, TRUE);
            g_socket_connect(conn, sockaddr, NULL, &error);
        }

        if (error && error->code != G_IO_ERROR_PENDING) {
            g_clear_error(&error);
            g_clear_object(&conn);
        } else {
            g_socket_set_blocking(conn, FALSE);
            if (config.debug > 0)
                LOG("connected %s:%d", config.interface[interface], port);
        }
        g_object_unref(sockaddr);
    }
    g_object_unref(enumerator);

    if (conn) {
        g_clear_error(&error);
    } else if (error) {
        if (config.debug > 0)
            LOG("%s Error: %s", config.interface[interface], arkime_gerror_message(error));
        g_clear_error(&error);
        return;
    }

    if (!conn) {
        return;
    }

    g_socket_set_keepalive(conn, TRUE);
    int fd = g_socket_get_fd(conn);

    POIClient_t *poic = ARKIME_TYPE_ALLOC0(POIClient_t);
    poic->interface = interface;
    poic->isClient = 1;
    poic->socket = conn;
    poic->readWatch = arkime_watch_fd(fd, ARKIME_GIO_READ_COND, pcapoverip_client_read_cb, poic);
    g_hash_table_add(clients, poic);
    isConnected[poic->interface] = 1;
}
/******************************************************************************/
LOCAL gboolean pcapoverip_client_check_connections(gpointer UNUSED(user_data))
{
    for (int i = 0; config.interface[i]; i++) {
        if (!isConnected[i])
            pcapoverip_client_connect(i);
    }
    return G_SOURCE_CONTINUE;
}
/******************************************************************************/
LOCAL void pcapoverip_client_start()
{
    int initFunc = arkime_get_named_func("arkime_reader_thread_init");
    arkime_call_named_func(initFunc, 0, NULL);

    pcapoverip_client_check_connections(NULL);
    checkTimer = g_timeout_add_seconds(5, pcapoverip_client_check_connections, NULL);
    arkime_packet_set_interface(0, 0, DLT_EN10MB, config.snapLen);
}
/******************************************************************************/
LOCAL gboolean pcapoverip_server_read_cb(gint UNUSED(fd), GIOCondition UNUSED(cond), gpointer data)
{
    GError                   *error = NULL;

    GSocket *client = g_socket_accept((GSocket *)data, NULL, &error);
    if (!client || error) {
        if (error) {
            LOG("ERROR - Error accepting pcap-over-ip: %s", arkime_gerror_message(error));
            g_error_free(error);
        } else {
            LOG("ERROR - Error accepting pcap-over-ip");
        }
        // Transient accept errors (e.g. ECONNABORTED, EMFILE/ENFILE) shouldn't take down
        // the whole capture process - keep the listening socket watch alive so future
        // connections can still be accepted.
        return TRUE;
    }

    // Round robin so a just freed interface isn't reused while its packets may still be queued
    int iface = -1;
    for (int i = 0; i < ARKIME_MAX_INTERFACES_PER_FILE; i++) {
        int pos = (serverIfaceNext + i) % ARKIME_MAX_INTERFACES_PER_FILE;
        if (!serverIfaceInUse[pos]) {
            iface = pos;
            break;
        }
    }
    if (iface < 0) {
        LOG_RATE(60, "ERROR - Too many pcap-over-ip connections, max %d, closing connection", ARKIME_MAX_INTERFACES_PER_FILE);
        g_socket_close(client, NULL);
        g_object_unref(client);
        return TRUE;
    }
    serverIfaceInUse[iface] = 1;
    serverIfaceNext = (iface + 1) % ARKIME_MAX_INTERFACES_PER_FILE;

    POIClient_t *poic = ARKIME_TYPE_ALLOC0(POIClient_t);
    poic->socket = client;
    poic->interfaceIndex = iface;

    int cfd = g_socket_get_fd(client);
    poic->readWatch = arkime_watch_fd(cfd, ARKIME_GIO_READ_COND, pcapoverip_client_read_cb, poic);
    g_hash_table_add(clients, poic);
    return TRUE;
}
/******************************************************************************/
LOCAL void pcapoverip_server_start()
{
    GError                   *error = NULL;
    GSocket                  *socket;
    GSocketAddress           *addr;

    int initFunc = arkime_get_named_func("arkime_reader_thread_init");
    arkime_call_named_func(initFunc, 0, NULL);

    socket = g_socket_new(G_SOCKET_FAMILY_IPV4, G_SOCKET_TYPE_STREAM, 0, &error);

    if (!socket || error) {
        CONFIGEXIT("Error creating pcap-over-ip: %s", arkime_gerror_message(error));
    }

    g_socket_set_blocking(socket, FALSE);
    addr = g_inet_socket_address_new(g_inet_address_new_any(G_SOCKET_FAMILY_IPV4), port);

    if (!g_socket_bind(socket, addr, TRUE, &error)) {
        CONFIGEXIT("Error binding pcap-over-ip: %s", arkime_gerror_message(error));
    }
    g_object_unref(addr);

    if (!g_socket_listen(socket, &error)) {
        CONFIGEXIT("Error listening pcap-over-ip: %s", arkime_gerror_message(error));
    }

    int fd = g_socket_get_fd(socket);

    serverSocket = socket;
    serverWatch = arkime_watch_fd(fd, ARKIME_GIO_READ_COND, pcapoverip_server_read_cb, socket);
    arkime_packet_set_interface(0, 0, DLT_EN10MB, config.snapLen);
}
/******************************************************************************/
LOCAL int pcapoverip_stats(ArkimeReaderStats_t *stats)
{
    stats->dropped = 0;
    stats->total = packets;
    return 0;
}
/******************************************************************************/
LOCAL void pcapoverip_stop()
{
    // Stop accepting, reconnecting and reading so no packets arrive after the reader exit hook
    if (serverWatch) {
        g_source_remove(serverWatch);
        serverWatch = 0;
    }
    if (serverSocket) {
        g_socket_close(serverSocket, NULL);
        g_object_unref(serverSocket);
        serverSocket = NULL;
    }
    if (checkTimer) {
        g_source_remove(checkTimer);
        checkTimer = 0;
    }

    GList *list = g_hash_table_get_keys(clients);
    for (GList *l = list; l; l = l->next) {
        pcapoverip_client_free(l->data);
    }
    g_list_free(list);

    int exitFunc = arkime_get_named_func("arkime_reader_thread_exit");
    arkime_call_named_func(exitFunc, 0, NULL);
}
/******************************************************************************/
void reader_pcapoverip_init(const char *name)
{
    port        = arkime_config_int(NULL, "pcapOverIpPort", 57012, 1, 0xffff);
    clients     = g_hash_table_new(g_direct_hash, g_direct_equal);

    if (strcmp(name, "pcapoveripclient") == 0 || strcmp(name, "pcap-over-ip-client") == 0) {
        arkime_reader_start         = pcapoverip_client_start;
    } else {
        arkime_reader_start         = pcapoverip_server_start;
    }
    arkime_reader_stats             = pcapoverip_stats;
    arkime_reader_stop              = pcapoverip_stop;
    arkime_packet_batch_init(&batch);
}
