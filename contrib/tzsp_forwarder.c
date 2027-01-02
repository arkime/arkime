/******************************************************************************/
/* tzsp_forwarder.c
 *
 *
 * Simple TZSP forwarder that reads from the interface and sends to one or more hostnames
 *
 * Usage: tzsp_forwarder <interface> <hostname>[:<port>][,<hostname>[:<port>]...] [bpf_filter]
 *    Each packet is sent to every hostname in the comma separated list.
 *    Each hostname can have an optional :<port>, otherwise port 37008 is used.
 *    bpf_filter defaults to
 *      "not ((host <hostname> and udp and (port <port> or (src host <our ip> and ip[6:2] & 0x1fff != 0))) or ...)"
 *    if not provided, which prevents forwarding packets that are already being sent to any destination.
 *    A full size packet sent out the interface being read is fragmented, and only its first fragment
 *    has the port, so the other udp fragments we send to a destination are left out too. A bpf_filter
 *    that is provided replaces the default, so it needs to leave them out itself.
 *    Only Ethernet interfaces are supported, TZSP's header says the frames are Ethernet.
 *
 * Compile: cc tzsp_forwarder.c -o tzsp_forwarder -lpcap
 *
 * Copyright 2025 All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pcap.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <netdb.h>
#include <unistd.h>

#define TZSP_PORT 37008
#define TZSP_VERSION 1
#define TZSP_TYPE_RX_PACKET 0
#define SNAP_LEN 64000
#define MAX_DESTS 16

int sock_fd;
struct sockaddr_in dest_addrs[MAX_DESTS];
char *dest_names[MAX_DESTS];
int dest_ports[MAX_DESTS];
int num_dests;

void packet_handler(u_char *user_data, const struct pcap_pkthdr *pkthdr, const u_char *packet) {
    unsigned char tzsp_packet[SNAP_LEN + 6]; // 6 bytes for TZSP header
    int offset = 0;

    // Build TZSP header
    tzsp_packet[offset++] = TZSP_VERSION;  // Version
    tzsp_packet[offset++] = TZSP_TYPE_RX_PACKET;  // Type
    tzsp_packet[offset++] = (1 >> 8) & 0xff;  // Protocol (Ethernet) - MSB
    tzsp_packet[offset++] = 1 & 0xff;  // Protocol - LSB

    // Add END tag (0x01)
    tzsp_packet[offset++] = 0x01;

    // Defensive bound: cap caplen to actual remaining buffer space after header offset
    unsigned int caplen = pkthdr->caplen;
    unsigned int max_caplen = (unsigned int)(sizeof(tzsp_packet) - offset);
    if (caplen > max_caplen)
        caplen = max_caplen;

    // Copy packet data
    memcpy(tzsp_packet + offset, packet, caplen);

    // Send TZSP packet to each destination
    for (int i = 0; i < num_dests; i++) {
        sendto(sock_fd, tzsp_packet, caplen + offset, 0,
               (struct sockaddr *)&dest_addrs[i], sizeof(dest_addrs[i]));
    }
}

// The ip address packets to dest are sent from, connecting a UDP socket doesn't send anything
int source_ip(const struct sockaddr_in *dest, char *ip, socklen_t iplen) {
    struct sockaddr_in src;
    socklen_t srclen = sizeof(src);

    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return -1;

    int ok = connect(fd, (const struct sockaddr *)dest, sizeof(*dest)) == 0 &&
             getsockname(fd, (struct sockaddr *)&src, &srclen) == 0 &&
             inet_ntop(AF_INET, &src.sin_addr, ip, iplen) != NULL;
    close(fd);
    return ok ? 0 : -1;
}

int main(int argc, char *argv[]) {
    if (argc < 3 || argc > 4) {
        fprintf(stderr, "Usage: %s <interface> <hostname>[:<port>][,<hostname>[:<port>]...] [bpf_filter]\n", argv[0]);
        return 1;
    }

    char *interface = argv[1];
    char *hostnames = argv[2];
    char errbuf[PCAP_ERRBUF_SIZE];
    pcap_t *handle;
    struct addrinfo hints, *res;

    char *default_filter_exp = NULL;
    char *filter_exp = NULL;
    struct bpf_program fp;

    // Split the comma separated hostname[:port] list and resolve each (needed for socket setup)
    char *hostlist = strdup(hostnames);
    if (!hostlist) {
        perror("strdup");
        return 1;
    }

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;

    char *saveptr = NULL;
    for (char *hostname = strtok_r(hostlist, ",", &saveptr); hostname; hostname = strtok_r(NULL, ",", &saveptr)) {
        if (num_dests >= MAX_DESTS) {
            fprintf(stderr, "Too many hostnames, max is %d\n", MAX_DESTS);
            return 1;
        }

        // Optional :port after the hostname, otherwise the default port
        int port = TZSP_PORT;
        char *colon = strrchr(hostname, ':');
        if (colon) {
            char *end;
            long value = strtol(colon + 1, &end, 10);
            if (end == colon + 1 || *end != 0 || value < 1 || value > 65535) {
                fprintf(stderr, "Invalid port: %s\n", hostname);
                return 1;
            }
            port = (int)value;
            *colon = 0;
        }

        if (*hostname == 0) {
            fprintf(stderr, "Missing hostname before port %d\n", port);
            return 1;
        }

        if (getaddrinfo(hostname, NULL, &hints, &res) != 0) {
            fprintf(stderr, "Failed to resolve hostname: %s\n", hostname);
            return 1;
        }

        memcpy(&dest_addrs[num_dests], res->ai_addr, sizeof(struct sockaddr_in));
        dest_addrs[num_dests].sin_port = htons(port);
        dest_names[num_dests] = hostname;
        dest_ports[num_dests] = port;
        num_dests++;
        freeaddrinfo(res);
    }

    if (num_dests == 0) {
        fprintf(stderr, "No hostnames provided\n");
        return 1;
    }

    // Determine BPF filter
    if (argc == 4) {
        filter_exp = argv[3]; // Use provided filter
    } else {
        // "not ((host a and udp and (port 37008 or (src host 10.0.0.1 and ip[6:2] & 0x1fff != 0))) or (host b ...) ...)"
        // The port isn't tied to our ip, so if our ip changes we still never forward what we send in a loop.
        // Each destination adds less than 128 bytes plus its hostname
        size_t len = strlen(hostnames) + num_dests * 128 + 16;
        default_filter_exp = malloc(len);
        if (!default_filter_exp) {
            perror("malloc");
            return 1;
        }

        int pos = snprintf(default_filter_exp, len, "not (");
        for (int i = 0; i < num_dests; i++) {
            // If our ip isn't known leave out all the udp fragments of the destination
            char ip[INET_ADDRSTRLEN];
            char src[INET_ADDRSTRLEN + 16] = "";
            if (source_ip(&dest_addrs[i], ip, sizeof(ip)) == 0)
                snprintf(src, sizeof(src), "src host %s and ", ip);

            int n = snprintf(default_filter_exp + pos, len - pos, "%s(host %s and udp and (port %d or (%sip[6:2] & 0x1fff != 0)))", i > 0 ? " or " : "", dest_names[i], dest_ports[i], src);
            if (n < 0 || (size_t)n >= len - pos) {
                fprintf(stderr, "Hostnames too long\n");
                return 1;
            }
            pos += n;
        }
        snprintf(default_filter_exp + pos, len - pos, ")");
        filter_exp = default_filter_exp;
    }

    // Create UDP socket
    sock_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock_fd < 0) {
        perror("socket");
        return 1;
    }

    printf("Forwarding packets from %s to", interface);
    for (int i = 0; i < num_dests; i++) {
        printf("%s %s:%d", i > 0 ? "," : "", dest_names[i], dest_ports[i]);
    }
    printf(" with bpf '%s'\n", filter_exp);

    // Open pcap handle
    handle = pcap_open_live(interface, SNAP_LEN, 1, 1000, errbuf);
    if (handle == NULL) {
        fprintf(stderr, "pcap_open_live failed: %s\n", errbuf);
        close(sock_fd);
        return 1;
    }

    // TZSP's header says Ethernet, other link types would be misparsed by whatever reads them
    int datalink = pcap_datalink(handle);
    if (datalink != DLT_EN10MB) {
        const char *name = pcap_datalink_val_to_name(datalink);
        fprintf(stderr, "%s has link type %s (%d), only Ethernet interfaces are supported\n", interface, name ? name : "unknown", datalink);
        pcap_close(handle);
        close(sock_fd);
        return 1;
    }

    if (pcap_compile(handle, &fp, filter_exp, 0, PCAP_NETMASK_UNKNOWN) == -1) {
        fprintf(stderr, "Couldn't parse filter %s: %s\n", filter_exp, pcap_geterr(handle));
        pcap_close(handle);
        close(sock_fd);
        return 1;
    }

    // Apply BPF filter
    if (pcap_setfilter(handle, &fp) == -1) {
        fprintf(stderr, "Couldn't install filter %s: %s\n", filter_exp, pcap_geterr(handle));
        pcap_freecode(&fp);
        pcap_close(handle);
        close(sock_fd);
        return 1;
    }

    pcap_freecode(&fp); // Free the compiled filter

    // Start capture loop
    pcap_loop(handle, 0, packet_handler, NULL);

    // Cleanup (never reached in normal operation)
    pcap_close(handle);
    close(sock_fd);
    free(default_filter_exp);
    free(hostlist);

    return 0;
}
