#!/usr/bin/env python3
"""Regenerate tests/pcap/tunnel_synthetic.pcap, the tunnel and encapsulation
sessions, and the cases real captures of them don't have.

Moved from gen_arkime_synthetic.py, with the times they had there:
  - gre_icmp, gre_icmp_payload: an echo request tunnelled in GRE
  - vxlan, vxlan_other_macs: an echo request inside VXLAN
  - ah: an authentication header over a tunnelled echo request
  - erspan_on_ethernet: ERSPAN straight on the wire under its own ethertype
  - gtp: an echo request inside GTP-U
  - geneve, geneve_with_vni, geneve_dns: GENEVE with and without a network id
  - nsh: a network service header wrapping an echo request
  - mpls: one MPLS label over an echo request
  - pppoe: PPPoE carrying IPv4
  - ether_8909: Cisco metadata, a six byte header ahead of an inner frame
  - gre_erspan: a TCP SYN mirrored through ERSPAN in GRE, with an ERSPAN
    header that is 4 bytes short, so the session is corrupt-ip
  - vxlan_gpe: VXLAN on the GPE port
  - udp_tunnel_port_fallback (2 sessions, 4 packets)
  - gre_undecodable (2 sessions, 4 packets)
  - tunnel_outer_sides (2 sessions, 9 packets, VXLAN tunnel starting with the SYN-ACK, VXLAN mirror)

L2TPv2 (RFC 2661) over UDP:
  - l2tp_tunnel: 1701 on both ends, control messages, LCP, then a ping and an
    HTTP exchange inside, with the PPP address and control bytes
  - l2tp_lac_port: the LAC uses another port and the LNS answers from 1701, so
    the replies only have 1701 as the source port. Length, sequence numbers and
    an offset, PPP without the address and control bytes and a one byte
    protocol, IPv6 DNS inside, and bytes after the message that the length
    leaves out
  - l2tp_not: L2TPv3 on port 1701 and DNS from source port 1701, neither
    decapsulated

VXLAN and GENEVE network ids:
  - vni_nested: VXLAN inside GENEVE, the outer network id is the one saved
  - vni_frags: the same fragmented datagram in two networks at once, each
    reassembled on its own

Fragments inside tunnels:
  - frags_in_tunnels: a fragmented DNS question inside GENEVE, GTP-U, L2TP
    and PPPoE, which all have a length that is still the first fragment's when
    the datagram is put back together
  - frags_tiny: a 16 byte datagram in two fragments inside VXLAN over IPv4 and
    over IPv6, the inner frames are padded so the lengths around the datagram
    are more than it is once it is put back together
  - frags_given_up: fragments inside a tunnel whose datagram times out or has
    too many fragments are put in the tunnel's own session, including a UDP
    flow from port 1701 with a packet that only looks like L2TP, one whose inner
    frame has a vlan, and one still waiting when the file ends. An L2TP tunnel
    whose control message comes after the fragment that is given up on, the
    session's first packet is still the fragment's

Control and newer encapsulations:
  - erspan3: ERSPAN Type III in GRE, with and without the platform subheader
  - gtp_control: GTPv2-C, GTPv1-C and GTP' echo requests and responses
  - nsh_next_protocols: NSH carrying IPv6, Ethernet, NSH and MPLS

Run from the tests directory:  python3 gen/gen_tunnel_synthetic.py
"""

import socket
import struct
import sys


def rec(sec, usec, data, origlen=None):
    """One pcap record. origlen differs from len(data) only when the
    packet was captured truncated."""
    return (struct.pack("<IIII", sec, usec, len(data),
                        len(data) if origlen is None else origlen) + data)


###############################################################################
# Builders for the plainer packets that used to be hex in the LEGACY block
###############################################################################
# The pair of addresses most of these synthetic packets use
MAC_CLIENT = bytes.fromhex('6a70c5aff1f9')


MAC_SERVER = bytes.fromhex('942a6fee8c83')


def _csum(data):
    """The ones complement checksum IP, ICMP, UDP and IGMP all use"""
    if len(data) & 1:
        data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return (~s) & 0xffff


def _eth(dmac, smac, ethertype, body):
    return dmac + smac + struct.pack('>H', ethertype) + body


def _icmp(icmpType, code, body, checksum=None):
    """ICMP header with its checksum over type, code and body"""
    head = bytes([icmpType, code]) + b'\0\0'
    if checksum is None:
        checksum = _csum(head + body)
    return bytes([icmpType, code]) + struct.pack('>H', checksum) + body


def _icmp_echo(data=b'', ident=0, sequence=0):
    """An echo request, which is type 8 with an identifier and sequence"""
    return _icmp(8, 0, struct.pack('>HH', ident, sequence) + data)


def _ip4_raw(src, dst, proto, payload, ipid=1, ttl=64, tos=0):
    """Just the IPv4 header and payload, for the ones that go inside something
    else or behind a VLAN tag"""
    ip = struct.pack('>BBHHHBBH4s4s', 0x45, tos, 20 + len(payload), ipid, 0, ttl,
                     proto, 0, socket.inet_aton(src), socket.inet_aton(dst))
    return ip[:10] + struct.pack('>H', _csum(ip)) + ip[12:] + payload


def _udp4(src, dst, smac, dmac, sport, dport, payload, checksum=None, tos=0,
          ipid=1):
    """Ethernet, IPv4 and UDP with the checksum filled in"""
    return _eth_ip(src, dst, smac, dmac, 17,
                   _udp(src, dst, sport, dport, payload, checksum), tos=tos,
                   ipid=ipid)


def _udp(src, dst, sport, dport, payload, checksum=None):
    """Just the UDP header and payload, for the ones inside a tunnel"""
    u = struct.pack('>HHHH', sport, dport, 8 + len(payload), 0)
    if checksum is None:
        pseudo = (socket.inet_aton(src) + socket.inet_aton(dst) +
                  struct.pack('>BBH', 0, 17, 8 + len(payload)))
        checksum = _csum(pseudo + u + payload)
    return u[:6] + struct.pack('>H', checksum) + payload


def _tcp(sport, dport, seq, ack, flags, payload=b'', window=8192,
         checksum=0, urgent=0):
    """A TCP header with no options. The checksums in these captures are not
    all computed, so they are passed in."""
    return (struct.pack('>HHIIBBHHH', sport, dport, seq, ack, 5 << 4, flags,
                        window, checksum, urgent) + payload)


def _vxlan(vni, frame, reserved=0):
    """VXLAN: the one flag that says the id is valid, then the 24 bit id"""
    return struct.pack('>II', 0x08000000 | reserved, vni << 8) + frame


def _geneve(vni, frame, protocol=0x6558):
    """GENEVE with no options. 0x6558 means an ethernet frame follows."""
    return struct.pack('>BBHI', 0, 0, protocol, vni << 8) + frame


def _gtp(teid, payload, msgType=0xff):
    """GTP-U version 1. Message type 0xff is a user data packet."""
    return struct.pack('>BBHI', 0x30, msgType, len(payload), teid) + payload


def _gre(protocol, body, sequence=None):
    """A GRE header. The only flag ever set here is the sequence number one,
    which ERSPAN requires."""
    if sequence is None:
        return struct.pack('>HH', 0, protocol) + body
    return struct.pack('>HHI', 0x1000, protocol, sequence) + body


def _mpls(label, body, exp=0, bottomOfStack=1, ttl=0):
    return struct.pack('>I', (label << 12) | (exp << 9) |
                       (bottomOfStack << 8) | ttl) + body


def _pppoe(sessionId, protocol, body, code=0x00):
    """A PPPoE session header and the PPP protocol that follows it"""
    return (bytes([0x11, code]) + struct.pack('>HH', sessionId,
                                              len(body) + 2) +
            struct.pack('>H', protocol) + body)


def _ah(nextHeader, spi, sequence, icv):
    """An AH header. The payload length counts 32 bit words beyond the first
    two, which is why it is len/4 - 2 of the whole header."""
    hdr = struct.pack('>BBHII', nextHeader, 0, 0, spi, sequence) + icv
    return bytes([nextHeader, len(hdr) // 4 - 2]) + hdr[2:]


_DNS_TYPE = {'A': 1, 'NS': 2, 'CNAME': 5, 'SOA': 6, 'PTR': 12, 'MX': 15,
             'TXT': 16, 'NB': 32, 'AAAA': 28, 'SRV': 33, 'OPT': 41, 'DS': 43,
             'RRSIG': 46, 'NSEC': 47, 'HTTPS': 65, 'CAA': 257}


# A compression pointer to offset 12, which is where the question name starts
DNS_QUESTION_NAME = b'\xc0\x0c'


def _dns_name(name):
    """A DNS name as length prefixed labels ending in a zero byte. Bytes are
    passed through so a compression pointer can be given instead."""
    if isinstance(name, bytes):
        return name
    if name == '':
        return b'\0'                    # the root, one empty label
    out = b''
    for label in name.split('.'):
        out += bytes([len(label)]) + label.encode()
    return out + b'\0'


def _dns_question(name, qtype='A', qclass=1):
    return _dns_name(name) + struct.pack('>HH', _DNS_TYPE[qtype], qclass)


def _dns_rr(name, rtype, rdata, ttl=300, rclass=1):
    """One resource record: name, type, class, ttl and the length prefixed
    record data"""
    return (_dns_name(name) +
            struct.pack('>HHIH', _DNS_TYPE[rtype], rclass, ttl, len(rdata)) +
            rdata)


def _dns(txid, flags, questions=(), answers=(), authority=(), additional=(),
         counts=None):
    """A DNS message. The counts normally come from the sections given, but
    can be overridden where a capture deliberately disagrees with them."""
    if counts is None:
        counts = (len(questions), len(answers), len(authority), len(additional))
    return (struct.pack('>HHHHHH', txid, flags, *counts) +
            b''.join(questions) + b''.join(answers) +
            b''.join(authority) + b''.join(additional))


def _dns_query(txid, name, qtype='A', qclass=1, flags=0x0100):
    """The common case: one question and nothing else"""
    return _dns(txid, flags, [_dns_question(name, qtype, qclass)])


def _dns_a(ip):
    return socket.inet_aton(ip)


def _eth_ip(src, dst, smac, dmac, proto, payload, ipid=1, ttl=64, tos=0):
    """Ethernet and IPv4 around a payload"""
    return _eth(dmac, smac, 0x0800,
                _ip4_raw(src, dst, proto, payload, ipid=ipid, ttl=ttl, tos=tos))


def _records(pkts, ts):
    out = b''
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05
    return out


def sec_gre_icmp():
    """An echo request tunnelled in GRE"""
    inner = _ip4_raw('192.168.1.1', '192.168.1.2', 1, _icmp_echo())
    return [rec(1737752462, 0,
                _eth_ip('10.0.19.100', '10.0.19.1', MAC_CLIENT, MAC_SERVER,
                        47, _gre(0x0800, inner)))]


def sec_vxlan():
    """An echo request inside VXLAN"""
    frame = _eth(MAC_SERVER, MAC_CLIENT, 0x0800,
                 _ip4_raw('192.168.2.1', '192.168.2.2', 1, _icmp_echo()))
    return [rec(1737752469, 0,
                _udp4('10.0.23.100', '10.0.23.1', MAC_CLIENT, MAC_SERVER,
                      54336, 4789, _vxlan(12345, frame)))]


def sec_ah():
    """An authentication header over a tunnelled echo request"""
    inner = _ip4_raw('192.168.3.1', '192.168.3.2', 1, _icmp_echo())
    return [rec(1737752481, 0,
                _eth_ip('10.0.32.100', '10.0.32.1', MAC_CLIENT, MAC_SERVER,
                        51, _ah(4, 0, 0, bytes(12)) + inner))]


def sec_erspan_on_ethernet():
    """ERSPAN straight on the wire under its own ethertype"""
    inner = _ip4_raw('192.168.4.1', '192.168.4.2', 1, _icmp_echo())
    erspan = struct.pack('>HHI', 0x1000, 0, 0)         # version 1, session 0
    return [rec(1737752483, 0,
                _eth(bytes.fromhex('001122334435'), bytes.fromhex('001122334434'),
                     0x88be, erspan + _eth(MAC_SERVER, MAC_CLIENT, 0x0800, inner)))]


def sec_gtp():
    """An echo request inside GTP-U"""
    return [rec(1737752484, 0,
                _udp4('10.0.35.100', '10.0.35.1', MAC_CLIENT, MAC_SERVER, 2152, 2152,
                      _gtp(0x12345678,
                           _ip4_raw('192.168.5.1', '192.168.5.2', 1, _icmp_echo()))))]


def sec_geneve():
    """An echo request inside GENEVE, network id zero"""
    frame = _eth(MAC_SERVER, MAC_CLIENT, 0x0800,
                 _ip4_raw('192.168.6.1', '192.168.6.2', 1, _icmp_echo()))
    return [rec(1737752485, 0,
                _udp4('10.0.36.100', '10.0.36.1', MAC_CLIENT, MAC_SERVER,
                      54343, 6081, _geneve(0, frame)))]


def sec_nsh():
    """A network service header wrapping an echo request. The service path and
    index here read like a stray IP header, but that is what the capture has."""
    inner = _ip4_raw('192.168.10.1', '192.168.10.2', 1, _icmp_echo(b'nsh payload'))
    nsh = (struct.pack('>HBB', 0x0fc6, 1, 1) +         # ttl 63, length 6, md type 1, IPv4
           struct.pack('>I', (0x004500 << 8) | 0x1c) +  # service path, service index
           bytes(16))                                   # the four metadata words
    return [rec(1737752486, 0,
                _eth(bytes.fromhex('001122334443'), bytes.fromhex('001122334442'),
                     0x894f, nsh + inner))]


def sec_mpls():
    """One MPLS label at the bottom of the stack over an echo request"""
    inner = _ip4_raw('192.168.8.1', '192.168.8.2', 1, _icmp_echo())
    return [rec(1737752492, 0,
                _eth(bytes.fromhex('001122334441'), bytes.fromhex('001122334440'),
                     0x8847, _mpls(100, inner)))]


def sec_pppoe():
    """PPPoE carrying IPv4"""
    inner = _ip4_raw('192.168.9.1', '192.168.9.2', 1, _icmp_echo(b'pppoe test data'))
    return [rec(1737752493, 0,
                _eth(bytes.fromhex('001122334461'), bytes.fromhex('001122334460'),
                     0x8864, _pppoe(1, 0x0021, inner)))]


def sec_ether_8909():
    """Ethertype 0x8909 with a six byte header ahead of an inner frame"""
    inner = _ip4_raw('192.168.10.1', '192.168.10.2', 1, _icmp_echo())
    return [rec(1737752494, 0,
                _eth(bytes.fromhex('001122334443'), bytes.fromhex('001122334442'),
                     0x8909, bytes(6) + struct.pack('>H', 0x0800) + inner))]


def sec_vxlan_other_macs():
    """The same with addresses of its own inside and out"""
    frame = _eth(bytes.fromhex('aabbccddee02'), bytes.fromhex('aabbccddee01'), 0x0800,
                 _ip4_raw('192.168.100.1', '192.168.100.2', 1, _icmp_echo()))
    return [rec(1737752693, 0,
                _udp4('10.5.3.100', '10.5.3.1',
                      bytes.fromhex('001122334457'), bytes.fromhex('66778899aabd'),
                      12345, 4789, _vxlan(12345, frame)))]


def sec_gre_icmp_payload():
    """The same, with something to look at in the inner payload"""
    inner = _ip4_raw('172.16.1.1', '172.16.1.2', 1, _icmp_echo(b'gre inner'))
    return [rec(1737752694, 0,
                _eth_ip('10.5.4.100', '10.5.4.1',
                        bytes.fromhex('001122334458'), bytes.fromhex('66778899aabe'),
                        47, _gre(0x0800, inner)))]


def sec_geneve_with_vni():
    """GENEVE again, this time with a network id set"""
    frame = _eth(MAC_SERVER, MAC_CLIENT, 0x0800,
                 _ip4_raw('192.168.200.1', '192.168.200.2', 1, _icmp_echo()))
    return [rec(1737752706, 0,
                _udp4('10.5.9.100', '10.5.9.1', MAC_CLIENT, MAC_SERVER,
                      12347, 6081, _geneve(54321, frame)))]


def sec_gre_erspan():
    """A TCP SYN mirrored through ERSPAN, which rides in GRE with a sequence number.
    The ERSPAN header here is only its first 4 bytes, not the 8 it should be, so the
    captured frame is read from 4 bytes in and the session is corrupt-ip. A whole
    header is covered by gre-erspan.pcap and gre-erspan-vxlan.pcap."""
    tcp = struct.pack('>HHIIHHHH', 80, 12345, 0, 0, 0x5002, 8192, 0x0534, 0)
    frame = _eth(MAC_SERVER, MAC_CLIENT, 0x0800,
                 _ip4_raw('172.17.1.1', '172.17.1.2', 6, tcp))
    erspan = struct.pack('>HH', 0x1000, 100) + frame   # version 1, session 100, the last 4 bytes left off
    return [rec(1737752707, 0,
                _eth_ip('10.5.10.100', '10.5.10.1', MAC_CLIENT, MAC_SERVER,
                        47, _gre(0x88be, erspan, sequence=1)))]


def sec_vxlan_gpe():
    """A DNS-shaped packet inside VXLAN on the GPE port, sent once each way.
    There is no inner ethernet frame here, just the inner IP, and the reserved
    field of the VXLAN header is set to one."""
    inner = _ip4_raw('192.0.2.10', '192.0.2.20', 17,
                     _udp('192.0.2.10', '192.0.2.20', 12345, 53, bytes(12)))
    body = _vxlan(54321, inner, reserved=1)
    macs = (bytes.fromhex('001122334455'), bytes.fromhex('aabbccddeeff'))
    return [
        rec(1748736300, 0, _udp4('10.40.9.1', '10.40.9.100', macs[0], macs[1],
                                 40000, 4790, body)),
        rec(1748736300, 10000, _udp4('10.40.9.100', '10.40.9.1', macs[0], macs[1],
                                     4790, 40000, body)),
    ]


def sec_geneve_dns():
    """A DNS question and answer tunnelled through GENEVE. Neither the outer
    nor the inner UDP checksum is filled in here."""
    def tunnel(innerSrc, innerDst, sport, dport, dns, smac, dmac, ipid):
        inner = _ip4_raw(innerSrc, innerDst, 17,
                         _udp(innerSrc, innerDst, sport, dport, dns, checksum=0),
                         ipid=ipid)
        return _geneve(0x123456, _eth(dmac, smac, 0x0800, inner))

    innerMacs = (bytes.fromhex('aabbcc111101'), bytes.fromhex('aabbcc111102'))
    query = _dns_query(0x1234, 'example.com')
    answer = _dns(0x1234, 0x8180, [_dns_question('example.com')],
                  [_dns_rr(DNS_QUESTION_NAME, 'A', _dns_a('93.184.216.34'), ttl=60)])
    return [
        rec(1748736303, 0,
            _eth_ip('10.222.222.10', '10.222.222.20',
                    bytes.fromhex('02dead010001'), bytes.fromhex('02dead010002'), 17,
                    _udp('10.222.222.10', '10.222.222.20', 12345, 6081,
                         tunnel('10.111.111.10', '10.111.111.20', 5353, 53, query,
                                innerMacs[0], innerMacs[1], 1), checksum=0))),
        rec(1748736304, 0,
            _eth_ip('10.222.222.20', '10.222.222.10',
                    bytes.fromhex('02dead010002'), bytes.fromhex('02dead010001'), 17,
                    _udp('10.222.222.20', '10.222.222.10', 6081, 12345,
                         tunnel('10.111.111.20', '10.111.111.10', 53, 5353, answer,
                                innerMacs[1], innerMacs[0], 2), checksum=0), ipid=2)),
    ]


def sec_udp_tunnel_port_fallback():
    # Append UDP tunnel port fallback regression sessions to arkime_synthetic.pcap.
    #
    # Session 10.9.30.1:40001 -> 10.9.30.2:4789 UDP (Ethernet linktype):
    #   VXLAN header whose inner frame has a bad IPv4 header, so decap fails
    #   and the packets must still be a UDP session.
    #
    # Session 10.9.31.1:40002 -> 10.9.31.2:6081 UDP (Ethernet linktype):
    #   Geneve header (ethernet protocol) with a truncated inner frame.

    TS_START = 1700021800.0

    CLI_MAC = bytes.fromhex('02aa00001e01')
    SRV_MAC = bytes.fromhex('02aa00001e02')


    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff


    def eth_ip_udp(src, dst, smac, dmac, sport, dport, payload=b''):
        udplen = 8 + len(payload)
        iplen = 20 + udplen
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 1, 0, 64, 17, 0,
                         bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        udp = struct.pack('>HHHH', sport, dport, udplen, 0)
        pseudo = ip[12:20] + struct.pack('>BBH', 0, 17, udplen)
        ck = csum(pseudo + udp + payload)
        udp = udp[:6] + struct.pack('>H', ck if ck else 0xffff)
        return dmac + smac + b'\x08\x00' + ip + udp + payload


    def build():
        inner_eth = bytes.fromhex('02bb000000010200bb000002') + b'\x08\x00'
        vxlan = b'\x08\x00\x00\x00\x00\x00\x2a\x00' + inner_eth + b'\x15' + bytes(39)
        geneve = b'\x00\x00\x65\x58\x00\x00\x2b\x00' + b'\x02\xbb\x00\x00'
        reply = b'tunnel-port-reply'
        pkts = [
            eth_ip_udp('10.9.30.1', '10.9.30.2', CLI_MAC, SRV_MAC, 40001, 4789, vxlan),
            eth_ip_udp('10.9.30.2', '10.9.30.1', SRV_MAC, CLI_MAC, 4789, 40001, reply),
            eth_ip_udp('10.9.31.1', '10.9.31.2', CLI_MAC, SRV_MAC, 40002, 6081, geneve),
            eth_ip_udp('10.9.31.2', '10.9.31.1', SRV_MAC, CLI_MAC, 6081, 40002, reply),
        ]

        out = b''
        ts = TS_START
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05
        return out
    return build()


def sec_gre_undecodable():
    # Append GRE regression sessions to arkime_synthetic.pcap.
    #
    # 10.9.53.1 <-> 10.9.53.2: GRE keepalives (protocol type 0) both ways.
    # 10.9.54.1 <-> 10.9.54.2: GRE version 2 headers, which aren't defined.
    # Neither can be decapsulated, expect an ip protocol 47 session for each.
    amac = bytes.fromhex('02aa00002501')
    bmac = bytes.fromhex('02aa00002502')
    keepalive = b'\x00\x00\x00\x00'
    v2 = b'\x00\x02\x08\x00' + bytes(20)
    pkts = [
        _eth_ip('10.9.53.1', '10.9.53.2', amac, bmac, 47, keepalive),
        _eth_ip('10.9.53.2', '10.9.53.1', bmac, amac, 47, keepalive),
        _eth_ip('10.9.54.1', '10.9.54.2', amac, bmac, 47, v2),
        _eth_ip('10.9.54.2', '10.9.54.1', bmac, amac, 47, v2),
    ]
    return _records(pkts, 1700023400.0)


def sec_tunnel_outer_sides():
    # Append VXLAN sessions that check which outer addresses land on which side
    # (Ethernet linktype, inner 10.9.150.x):
    #   1. 10.9.150.1:50300 -> 10.9.150.2:80 through a VXLAN tunnel between 10.9.151.1 (on the
    #      client side) and 10.9.151.2, the capture starts with the SYN-ACK, expect srcOuterIp
    #      10.9.151.1 and srcOuterMac 02:aa:00:01:51:01, dstOuterIp 10.9.151.2 and dstOuterMac
    #      02:aa:00:01:51:02
    #   2. 10.9.150.3:50301 -> 10.9.150.4:80 mirrored both ways from 10.9.152.1 to the
    #      collector 10.9.152.2, like VPC traffic mirroring, expect srcOuterIp 10.9.152.1 and
    #      dstOuterIp 10.9.152.2 only
    TS_START = 1700073000.0
    VTEP1_MAC = bytes.fromhex('02aa00015101')
    VTEP2_MAC = bytes.fromhex('02aa00015102')
    CLI_MAC = bytes.fromhex('02aa00015001')
    SRV_MAC = bytes.fromhex('02aa00015002')

    def inner(src, dst, smac, dmac, sport, dport, seq, ack, flags, payload=b''):
        seg = _tcp(sport, dport, seq, ack, flags, payload)
        pseudo = socket.inet_aton(src) + socket.inet_aton(dst) + struct.pack('>BBH', 0, 6, len(seg))
        seg = seg[:16] + struct.pack('>H', _csum(pseudo + seg)) + seg[18:]
        return _eth(dmac, smac, 0x0800, _ip4_raw(src, dst, 6, seg))

    def vxlan(osrc, odst, osmac, odmac, frame):
        return _udp4(osrc, odst, osmac, odmac, 49152, 4789, _vxlan(5001, frame))

    request = b'GET /outer HTTP/1.1\r\nHost: outer.example\r\n\r\n'
    response = b'HTTP/1.1 204 No Content\r\n\r\n'
    out = b''

    # 1: two way tunnel, starts with the SYN-ACK
    c, s = '10.9.150.1', '10.9.150.2'
    toSrv = ('10.9.151.1', '10.9.151.2', VTEP1_MAC, VTEP2_MAC)
    toCli = ('10.9.151.2', '10.9.151.1', VTEP2_MAC, VTEP1_MAC)
    out += _records([
        vxlan(*toCli, inner(s, c, SRV_MAC, CLI_MAC, 80, 50300, 0x2000, 0x1001, 0x12)),
        vxlan(*toSrv, inner(c, s, CLI_MAC, SRV_MAC, 50300, 80, 0x1001, 0x2001, 0x10)),
        vxlan(*toSrv, inner(c, s, CLI_MAC, SRV_MAC, 50300, 80, 0x1001, 0x2001, 0x18, request)),
        vxlan(*toCli, inner(s, c, SRV_MAC, CLI_MAC, 80, 50300, 0x2001, 0x1001 + len(request), 0x18, response)),
    ], TS_START)

    # 2: both directions mirrored from the same place to a collector
    c, s = '10.9.150.3', '10.9.150.4'
    mirror = ('10.9.152.1', '10.9.152.2', VTEP1_MAC, VTEP2_MAC)
    out += _records([
        vxlan(*mirror, inner(c, s, CLI_MAC, SRV_MAC, 50301, 80, 0x3000, 0, 0x02)),
        vxlan(*mirror, inner(s, c, SRV_MAC, CLI_MAC, 80, 50301, 0x4000, 0x3001, 0x12)),
        vxlan(*mirror, inner(c, s, CLI_MAC, SRV_MAC, 50301, 80, 0x3001, 0x4001, 0x10)),
        vxlan(*mirror, inner(c, s, CLI_MAC, SRV_MAC, 50301, 80, 0x3001, 0x4001, 0x18, request)),
        vxlan(*mirror, inner(s, c, SRV_MAC, CLI_MAC, 80, 50301, 0x4001, 0x3001 + len(request), 0x18, response)),
    ], TS_START + 10)
    return out


# ---------------------------------------------------------------------------
# L2TPv2 (RFC 2661) over UDP

L2TP_LAC_MAC = bytes.fromhex('020000000a01')
L2TP_LNS_MAC = bytes.fromhex('020000000a02')


def _ip6_raw(src, dst, nxt, payload):
    return (struct.pack('>IHBB', 0x60000000, len(payload), nxt, 64) +
            socket.inet_pton(socket.AF_INET6, src) + socket.inet_pton(socket.AF_INET6, dst) + payload)


def _udp6(src, dst, sport, dport, payload):
    """UDP over IPv6, where the checksum isn't optional"""
    u = struct.pack('>HHHH', sport, dport, 8 + len(payload), 0) + payload
    pseudo = (socket.inet_pton(socket.AF_INET6, src) + socket.inet_pton(socket.AF_INET6, dst) +
              struct.pack('>IxxxB', len(u), 17))
    return u[:6] + struct.pack('>H', _csum(pseudo + u) or 0xffff) + u[8:]


def _tcp4(src, dst, sport, dport, seq, ack, flags, payload=b''):
    """TCP with its checksum, and an MSS on the SYN and SYN-ACK so tshark doesn't call it a scanner"""
    opts = bytes.fromhex('020405a0') if flags & 0x02 else b''
    t = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, (5 + len(opts) // 4) << 4, flags, 65535, 0, 0) + opts + payload
    pseudo = socket.inet_aton(src) + socket.inet_aton(dst) + struct.pack('>xBH', 6, len(t))
    return t[:16] + struct.pack('>H', _csum(pseudo + t)) + t[18:]


def _ping(icmpType, ident, sequence):
    return _icmp(icmpType, 0, struct.pack('>HH', ident, sequence) + bytes(range(8, 40)))


def _l2tp_data(tid, sid, ppp, length=False, seq=None, offset=None, trailer=b''):
    """A data message, length, seq and offset add those fields and set their bits"""
    flags = 0x0002
    body = struct.pack('>HH', tid, sid)
    if seq is not None:
        flags |= 0x0800
        body += struct.pack('>HH', *seq)
    if offset is not None:
        flags |= 0x0200
        body += struct.pack('>H', len(offset)) + offset
    body += ppp
    if length:
        flags |= 0x4000
        return struct.pack('>HH', flags, 4 + len(body)) + body + trailer
    return struct.pack('>H', flags) + body + trailer


def _l2tp_avp(attr, value):
    return struct.pack('>HHH', 0x8000 | (6 + len(value)), 0, attr) + value


def _l2tp_control(tid, sid, ns, nr, avps):
    body = struct.pack('>HHHH', tid, sid, ns, nr) + avps
    return struct.pack('>HH', 0xc802, 4 + len(body)) + body


def _ppp(proto, payload, acfc=False, pfc=False):
    """PPP as L2TP carries it, with the address and control bytes unless acfc"""
    head = b'' if acfc else b'\xff\x03'
    head += struct.pack('>B', proto) if pfc and proto < 0x100 else struct.pack('>H', proto)
    return head + payload


def sec_l2tp_tunnel():
    """LAC 192.0.2.10:1701 <-> LNS 198.51.100.1:1701"""
    lac, lns = '192.0.2.10', '198.51.100.1'
    frames = []

    def send(fromLac, payload):
        s, d = (lac, lns) if fromLac else (lns, lac)
        sm, dm = (L2TP_LAC_MAC, L2TP_LNS_MAC) if fromLac else (L2TP_LNS_MAC, L2TP_LAC_MAC)
        frames.append(_eth_ip(s, d, sm, dm, 17, _udp(s, d, 1701, 1701, payload, checksum=0)))

    # SCCRQ and SCCRP, the tunnel's control messages
    send(True, _l2tp_control(0, 0, 0, 0, _l2tp_avp(0, struct.pack('>H', 1)) + _l2tp_avp(2, struct.pack('>H', 0x0100)) +
                             _l2tp_avp(7, b'lac.example') + _l2tp_avp(9, struct.pack('>H', 11))))
    send(False, _l2tp_control(11, 0, 0, 1, _l2tp_avp(0, struct.pack('>H', 2)) + _l2tp_avp(2, struct.pack('>H', 0x0100)) +
                              _l2tp_avp(7, b'lns.example') + _l2tp_avp(9, struct.pack('>H', 22))))

    # LCP Configure-Request, PPP that isn't IP stays in the tunnel's session
    send(True, _l2tp_data(22, 33, _ppp(0xc021, bytes.fromhex('0101000801040578'))))

    # Ping inside
    a, b = '10.10.0.2', '10.10.0.1'
    send(True, _l2tp_data(22, 33, _ppp(0x0021, _ip4_raw(a, b, 1, _ping(8, 0x4242, 1)))))
    send(False, _l2tp_data(11, 44, _ppp(0x0021, _ip4_raw(b, a, 1, _ping(0, 0x4242, 1)))))

    # HTTP inside
    c, w = '10.10.0.2', '203.0.113.80'

    def tsend(fromC, seq, ack, flags, payload=b''):
        s, d, sp, dp = (c, w, 40000, 80) if fromC else (w, c, 80, 40000)
        ip = _ip4_raw(s, d, 6, _tcp4(s, d, sp, dp, seq, ack, flags, payload))
        send(fromC, _l2tp_data(22, 33, _ppp(0x0021, ip)) if fromC else _l2tp_data(11, 44, _ppp(0x0021, ip)))

    req = b'GET /l2tp.txt HTTP/1.1\r\nHost: inside.example\r\nUser-Agent: arkime-l2tp\r\n\r\n'
    rsp = b'HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: 12\r\n\r\nhello inside'
    tsend(True, 1000, 0, 0x02)
    tsend(False, 5000, 1001, 0x12)
    tsend(True, 1001, 5001, 0x10)
    tsend(True, 1001, 5001, 0x18, req)
    tsend(False, 5001, 1001 + len(req), 0x18, rsp)
    tsend(True, 1001 + len(req), 5001 + len(rsp), 0x11)
    tsend(False, 5001 + len(rsp), 1002 + len(req), 0x11)
    tsend(True, 1002 + len(req), 5002 + len(rsp), 0x10)
    return _records(frames, 1765000000)


def sec_l2tp_lac_port():
    """LAC 192.0.2.20:50000 -> LNS 198.51.100.1:1701, the LNS answers from 1701"""
    lac, lns = '192.0.2.20', '198.51.100.1'
    a, b = '2001:db8:10::2', '2001:db8:10::53'
    frames = []

    def send(fromLac, ns, payload, trailer=b''):
        s, d, sp, dp = (lac, lns, 50000, 1701) if fromLac else (lns, lac, 1701, 50000)
        sm, dm = (L2TP_LAC_MAC, L2TP_LNS_MAC) if fromLac else (L2TP_LNS_MAC, L2TP_LAC_MAC)
        msg = _l2tp_data(5, 6, _ppp(0x0057, payload, acfc=True, pfc=True), length=True, seq=(ns, 0),
                         offset=b'\0\0', trailer=trailer)
        frames.append(_eth_ip(s, d, sm, dm, 17, _udp(s, d, sp, dp, msg, checksum=0)))

    q = bytes.fromhex('abcd01000001000000000000') + b'\x06inside\x07example\x00\x00\x01\x00\x01'
    r = (bytes.fromhex('abcd81800001000100000000') + b'\x06inside\x07example\x00\x00\x01\x00\x01' +
         bytes.fromhex('c00c000100010000012c0004') + socket.inet_aton('203.0.113.80'))
    # Bytes after the message, left out by its length
    send(True, 0, _ip6_raw(a, b, 17, _udp6(a, b, 53000, 53, q)), trailer=b'\xde\xad\xbe\xef')
    send(False, 0, _ip6_raw(b, a, 17, _udp6(b, a, 53, 53000, r)))
    return _records(frames, 1765000100)


def sec_l2tp_not():
    """L2TPv3 over UDP on 1701 and DNS from source port 1701, neither decapsulated"""
    s, d = '192.0.2.30', '198.51.100.1'
    v3 = bytes.fromhex('000300000000abcdff030021') + b'\0' * 20
    frames = [_eth_ip(s, d, L2TP_LAC_MAC, L2TP_LNS_MAC, 17, _udp(s, d, 1701, 1701, v3, checksum=0))]

    s, d = '192.0.2.40', '198.51.100.53'
    q = bytes.fromhex('ab1201000001000000000000') + b'\x07outside\x07example\x00\x00\x01\x00\x01'
    frames.append(_eth_ip(s, d, L2TP_LAC_MAC, L2TP_LNS_MAC, 17, _udp(s, d, 1701, 53, q, checksum=0)))
    return _records(frames, 1765000200)


# ---------------------------------------------------------------------------
# VXLAN and GENEVE network ids

def _ip4_frag(src, dst, proto, part, ipid, offset, more):
    """One fragment, offset in bytes"""
    ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + len(part), ipid, (0x2000 if more else 0) | (offset // 8), 64,
                     proto, 0, socket.inet_aton(src), socket.inet_aton(dst))
    return ip[:10] + struct.pack('>H', _csum(ip)) + ip[12:] + part


def sec_vni_nested():
    """VXLAN network 200 inside GENEVE network 100, the outer network is the session's"""
    def frame(a, b, icmpType):
        inner = _eth(MAC_SERVER, MAC_CLIENT, 0x0800, _ip4_raw(a, b, 1, _ping(icmpType, 0x0100, 1)))
        vx = _eth(MAC_SERVER, MAC_CLIENT, 0x0800, _ip4_raw('10.9.200.1', '10.9.200.2', 17,
                                                          _udp('10.9.200.1', '10.9.200.2', 40200, 4789, _vxlan(200, inner))))
        return _udp4('10.9.100.1', '10.9.100.2', MAC_CLIENT, MAC_SERVER, 40100, 6081, _geneve(100, vx))
    return _records([frame('172.16.200.1', '172.16.200.2', 8), frame('172.16.200.2', '172.16.200.1', 0)], 1765000300)


def sec_vni_frags():
    """The same fragmented datagram, addresses and id, in VXLAN networks 10 and 20 at once. Each
    network reassembles its own, so both questions are there."""
    a, b = '172.16.10.1', '172.16.10.53'
    frames = []
    pieces = {}
    for vni, name in ((10, b'\x07ten-vni\x07example\x00'), (20, b'\x07two-vni\x07example\x00')):
        dns = bytes.fromhex('beef01000001000000000000') + name + b'\x00\x01\x00\x01'
        udp = _udp(a, b, 53053, 53, dns)
        pieces[vni] = [_ip4_frag(a, b, 17, udp[:24], 0x7777, 0, True), _ip4_frag(a, b, 17, udp[24:], 0x7777, 24, False)]
    for n in range(2):
        for vni in (10, 20):
            inner = _eth(MAC_SERVER, MAC_CLIENT, 0x0800, pieces[vni][n])
            frames.append(_udp4('10.9.10.1', '10.9.10.2', MAC_CLIENT, MAC_SERVER, 40000 + vni, 4789, _vxlan(vni, inner)))
    return _records(frames, 1765000400)


def sec_frags_in_tunnels():
    """A fragmented DNS question inside each tunnel that has a length, which is still the first
    fragment's when the datagram is put back together"""
    frames = []

    def pieces(net, name):
        a, b = '172.16.%d.1' % net, '172.16.%d.53' % net
        dns = bytes.fromhex('cafe01000001000000000000') + name + b'\x00\x01\x00\x01'
        udp = _udp(a, b, 53053, 53, dns)
        return [_ip4_frag(a, b, 17, udp[:24], 0x5555, 0, True), _ip4_frag(a, b, 17, udp[24:], 0x5555, 24, False)]

    for ip in pieces(20, b'\x06geneve\x07example\x00'):
        inner = _eth(MAC_SERVER, MAC_CLIENT, 0x0800, ip)
        frames.append(_udp4('10.9.20.1', '10.9.20.2', MAC_CLIENT, MAC_SERVER, 40020, 6081, _geneve(0, inner)))
    for ip in pieces(21, b'\x03gtp\x07example\x00'):
        frames.append(_udp4('10.9.21.1', '10.9.21.2', MAC_CLIENT, MAC_SERVER, 2152, 2152, _gtp(0x21, ip)))
    for ip in pieces(22, b'\x04l2tp\x07example\x00'):
        frames.append(_udp4('10.9.22.1', '10.9.22.2', MAC_CLIENT, MAC_SERVER, 1701, 1701,
                            _l2tp_data(1, 2, _ppp(0x0021, ip), length=True), checksum=0))
    for ip in pieces(23, b'\x05pppoe\x07example\x00'):
        frames.append(_eth(MAC_SERVER, MAC_CLIENT, 0x8864, _pppoe(1, 0x0021, ip)))
    return _records(frames, 1765000500)


def sec_frags_tiny():
    """A 16 byte datagram in two 8 byte fragments inside VXLAN. Each inner frame is padded to the
    ethernet minimum, so the outer IP and UDP lengths of the fragment that finishes the datagram
    are more than the datagram is once it is put back together."""
    frames = []
    for net, v6 in ((110, False), (111, True)):
        a, b = '172.16.%d.1' % net, '172.16.%d.2' % net
        udp = _udp(a, b, 53000 + net, 9, b'tinydata')
        for ip in (_ip4_frag(a, b, 17, udp[:8], 0x1100 + net, 0, True), _ip4_frag(a, b, 17, udp[8:], 0x1100 + net, 8, False)):
            inner = _eth(MAC_SERVER, MAC_CLIENT, 0x0800, ip)
            inner += b'\0' * (60 - len(inner))
            if v6:
                o1, o2 = '2001:db8:111::1', '2001:db8:111::2'
                frames.append(_eth(MAC_SERVER, MAC_CLIENT, 0x86dd,
                                   _ip6_raw(o1, o2, 17, _udp6(o1, o2, 40000 + net, 4789, _vxlan(net, inner)))))
            else:
                frames.append(_udp4('10.9.%d.1' % net, '10.9.%d.2' % net, MAC_CLIENT, MAC_SERVER, 40000 + net, 4789,
                                    _vxlan(net, inner)))
    return _records(frames, 1765000550)


def sec_frags_given_up():
    """Fragments inside a tunnel whose datagram is given up on, when it times out or has
    too many fragments, are put in the tunnel's own session. A fragment that never completes
    can't hide the tunnel's packets."""
    t0 = 1765000600
    recs = []

    # A lone first fragment inside VXLAN
    ip = _ip4_frag('172.16.30.1', '172.16.30.2', 17, _udp('172.16.30.1', '172.16.30.2', 53030, 53, b'\0' * 24)[:16],
                   0x3030, 0, True)
    recs.append((t0, _udp4('10.9.30.1', '10.9.30.2', MAC_CLIENT, MAC_SERVER, 40030, 4789,
                           _vxlan(30, _eth(MAC_SERVER, MAC_CLIENT, 0x0800, ip)))))

    # An ordinary UDP flow from source port 1701 with one packet that looks like an L2TP data
    # message carrying a fragment, which used to take the packet out of the flow
    recs.append((t0 + 0.1, _udp4('10.9.31.1', '10.9.31.2', MAC_CLIENT, MAC_SERVER, 1701, 5000, b'flow from 1701')))
    ip = _ip4_frag('172.16.31.1', '172.16.31.2', 17, b'\0' * 16, 0x3131, 0, True)
    recs.append((t0 + 0.2, _udp4('10.9.31.1', '10.9.31.2', MAC_CLIENT, MAC_SERVER, 1701, 5000,
                                 _l2tp_data(1, 2, _ppp(0x0021, ip)))))

    # A lone IPv6 fragment inside GENEVE
    frag = struct.pack('>BBHI', 17, 0, 0x0001, 0x32323232) + b'\0' * 16
    ip6 = _ip6_raw('2001:db8:32::1', '2001:db8:32::2', 44, frag)
    recs.append((t0 + 0.3, _udp4('10.9.32.1', '10.9.32.2', MAC_CLIENT, MAC_SERVER, 40032, 6081,
                                 _geneve(32, _eth(MAC_SERVER, MAC_CLIENT, 0x86dd, ip6)))))

    # A VXLAN packet that can't be decapsulated, its reserved bits are set, then one whose inner
    # frame has vlan 50 and a lone fragment. Both are the tunnel's, the inner vlan isn't the session's.
    recs.append((t0 + 0.4, _udp4('10.9.36.1', '10.9.36.2', MAC_CLIENT, MAC_SERVER, 40036, 4789,
                                 _vxlan(36, _eth(MAC_SERVER, MAC_CLIENT, 0x0800, _ip4_raw('172.16.36.1', '172.16.36.2', 1, _ping(8, 0x36, 1))),
                                        reserved=0x01000000))))
    ip = _ip4_frag('172.16.36.1', '172.16.36.2', 17, b'\0' * 16, 0x3636, 0, True)
    recs.append((t0 + 0.5, _udp4('10.9.36.1', '10.9.36.2', MAC_CLIENT, MAC_SERVER, 40036, 4789,
                                 _vxlan(36, _eth(MAC_SERVER, MAC_CLIENT, 0x8100, struct.pack('>HH', 50, 0x0800) + ip)))))

    # An L2TP data message with a lone fragment, then a control message of the same tunnel. The
    # fragment is given up on long after the control message was processed, the session's first
    # packet is still the fragment's and its last the control message's.
    ip = _ip4_frag('172.16.112.1', '172.16.112.2', 17, b'\0' * 16, 0x1212, 0, True)
    recs.append((t0 + 0.6, _udp4('10.9.112.1', '10.9.112.2', MAC_CLIENT, MAC_SERVER, 1701, 1701,
                                 _l2tp_data(1, 2, _ppp(0x0021, ip)), checksum=0)))
    recs.append((t0 + 0.7, _udp4('10.9.112.1', '10.9.112.2', MAC_CLIENT, MAC_SERVER, 1701, 1701,
                                 _l2tp_control(1, 0, 3, 3, _l2tp_avp(0, struct.pack('>H', 6))), checksum=0)))

    # One more fragment than a datagram can have inside GENEVE, given up right away
    for i in range(129):
        ip = _ip4_frag('172.16.33.1', '172.16.33.2', 17, bytes([i]) * 8, 0x3333, i * 8, True)
        recs.append((t0 + 1 + i * 0.001, _udp4('10.9.33.1', '10.9.33.2', MAC_CLIENT, MAC_SERVER, 40033, 6081,
                                               _geneve(33, _eth(MAC_SERVER, MAC_CLIENT, 0x0800, ip)))))

    # After the timeout a fragmented question inside VXLAN, whose first fragment times out the
    # ones above that are still waiting, then completes
    a, b = '172.16.34.1', '172.16.34.53'
    dns = bytes.fromhex('cafe01000001000000000000') + b'\x05later\x07example\x00\x00\x01\x00\x01'
    udp = _udp(a, b, 53034, 53, dns)
    for i, ip in enumerate([_ip4_frag(a, b, 17, udp[:24], 0x3434, 0, True), _ip4_frag(a, b, 17, udp[24:], 0x3434, 24, False)]):
        recs.append((t0 + 600 + i * 0.1, _udp4('10.9.34.1', '10.9.34.2', MAC_CLIENT, MAC_SERVER, 40034, 4789,
                                               _vxlan(34, _eth(MAC_SERVER, MAC_CLIENT, 0x0800, ip)))))

    # A lone fragment inside VXLAN at the end of the file, nothing comes after it to time it out,
    # it is put in the tunnel's session when the file ends
    ip = _ip4_frag('172.16.35.1', '172.16.35.2', 17, b'\0' * 16, 0x3535, 0, True)
    recs.append((t0 + 601, _udp4('10.9.35.1', '10.9.35.2', MAC_CLIENT, MAC_SERVER, 40035, 4789,
                                 _vxlan(35, _eth(MAC_SERVER, MAC_CLIENT, 0x0800, ip)))))

    out = b''
    for ts, frame in recs:
        sec = int(ts)
        out += struct.pack('<IIII', sec, int(round((ts - sec) * 1e6)), len(frame), len(frame)) + frame
    return out


def sec_erspan3():
    """ERSPAN Type III in GRE (protocol 0x22eb), vlan 182, one with the 8 byte platform
    specific subheader (the O bit). Expect two icmp sessions with vlan 182."""
    t0 = 1765001000
    frames = []
    for i, platform in enumerate((None, struct.pack('>II', 3 << 26, 0x00001234))):
        inner = _eth(MAC_SERVER, MAC_CLIENT, 0x0800,
                     _ip4_raw('192.168.182.%d' % (1 + 2 * i), '192.168.182.%d' % (2 + 2 * i), 1,
                              _icmp_echo(b'erspan3', ident=0x182, sequence=i)))
        erspan = struct.pack('>HHIHH', 0x2000 | 182, 0x0100 | i, 0x12345678, 0,
                             (0x0001 if platform else 0) | (3 << 1))  # granularity 3, O bit
        erspan += platform or b''
        frames.append((t0 + i, _eth_ip('10.9.182.1', '10.9.182.2', MAC_CLIENT, MAC_SERVER,
                                       47, _gre(0x22eb, erspan + inner, sequence=i))))
    return b''.join(rec(t, 0, f) for t, f in frames)


def sec_gtp_control():
    """GTP control messages, which only add the gtp protocol: GTPv2-C and GTPv1-C echo
    request and response on 2123, and a GTP' (version 0) echo request and response on 3386"""
    t0 = 1765001100
    v2req = struct.pack('>BBHI', 0x40, 1, 9, 0x00000100) + struct.pack('>BHBB', 3, 1, 0, 7)
    v2rsp = struct.pack('>BBHI', 0x40, 2, 9, 0x00000100) + struct.pack('>BHBB', 3, 1, 0, 9)
    v1req = struct.pack('>BBHIHBB', 0x32, 1, 4, 0, 0x0101, 0, 0)
    v1rsp = struct.pack('>BBHIHBB', 0x32, 2, 6, 0, 0x0101, 0, 0) + struct.pack('>BB', 14, 7)
    v0req = struct.pack('>BBHH', 0x0f, 1, 0, 0x0201)
    v0rsp = struct.pack('>BBHH', 0x0f, 2, 2, 0x0201) + struct.pack('>BB', 14, 7)
    pkts = [
        _udp4('10.9.183.1', '10.9.183.2', MAC_CLIENT, MAC_SERVER, 2123, 2123, v2req),
        _udp4('10.9.183.2', '10.9.183.1', MAC_SERVER, MAC_CLIENT, 2123, 2123, v2rsp),
        _udp4('10.9.183.3', '10.9.183.4', MAC_CLIENT, MAC_SERVER, 2123, 2123, v1req),
        _udp4('10.9.183.4', '10.9.183.3', MAC_SERVER, MAC_CLIENT, 2123, 2123, v1rsp),
        _udp4('10.9.183.5', '10.9.183.6', MAC_CLIENT, MAC_SERVER, 3386, 3386, v0req),
        _udp4('10.9.183.6', '10.9.183.5', MAC_SERVER, MAC_CLIENT, 3386, 3386, v0rsp),
    ]
    return b''.join(rec(t0 + i, 0, p) for i, p in enumerate(pkts))


def sec_nsh_next_protocols():
    """NSH whose next protocol is IPv6, Ethernet, NSH and MPLS, each with an echo request inside"""
    t0 = 1765001200

    def nsh(nextProto, body):
        return struct.pack('>HBBI', 0x0fc2, 2, nextProto, (190 << 8) | 255) + body   # ttl 63, length 2, md type 2

    src6, dst6 = '2001:db8:190::1', '2001:db8:190::2'
    echo6 = struct.pack('>BBHHH', 128, 0, 0, 0x190, 1) + b'nsh ipv6'
    pseudo = (socket.inet_pton(socket.AF_INET6, src6) + socket.inet_pton(socket.AF_INET6, dst6) +
              struct.pack('>IxxxB', len(echo6), 58))
    echo6 = echo6[:2] + struct.pack('>H', _csum(pseudo + echo6)) + echo6[4:]

    def ip4(n):
        return _ip4_raw('192.168.190.%d' % (2 * n + 1), '192.168.190.%d' % (2 * n + 2), 1,
                        _icmp_echo(b'nsh', ident=0x190, sequence=n))

    bodies = [
        nsh(2, _ip6_raw(src6, dst6, 58, echo6)),
        nsh(3, _eth(MAC_SERVER, MAC_CLIENT, 0x0800, ip4(1))),
        nsh(4, nsh(1, ip4(2))),
        nsh(5, _mpls(190, ip4(3), ttl=64)),
    ]
    return b''.join(rec(t0 + i, 0, _eth(MAC_SERVER, MAC_CLIENT, 0x894f, b)) for i, b in enumerate(bodies))


# ---------------------------------------------------------------------------

def _at(blob, start):
    """Move a section's records so the first second is start, keeping their spacing"""
    recs = []
    pos = 0
    while pos + 16 <= len(blob):
        sec, usec, caplen, wirelen = struct.unpack('<IIII', blob[pos:pos + 16])
        recs.append((sec, usec, blob[pos + 16:pos + 16 + caplen], wirelen))
        pos += 16 + caplen
    shift = start - min(r[0] for r in recs)
    return b''.join(struct.pack('<IIII', sec + shift, usec, len(pkt), wirelen) + pkt for sec, usec, pkt, wirelen in recs)


def main():
    outpath = sys.argv[1] if len(sys.argv) > 1 else 'pcap/tunnel_synthetic.pcap'
    out = struct.pack('<IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 65535, 1)
    for section in [
        sec_gre_icmp,
        sec_vxlan,
        sec_ah,
        sec_erspan_on_ethernet,
        sec_gtp,
        sec_geneve,
        sec_nsh,
        sec_mpls,
        sec_pppoe,
        sec_ether_8909,
        sec_vxlan_other_macs,
        sec_gre_icmp_payload,
        sec_geneve_with_vni,
        sec_gre_erspan,
        sec_vxlan_gpe,
        sec_geneve_dns,
    ]:
        out += b''.join(section())
    # Where gen_arkime_synthetic.py had put them
    out += _at(sec_udp_tunnel_port_fallback(), 1748736644)
    out += _at(sec_gre_undecodable(), 1748737156)
    out += _at(sec_tunnel_outer_sides(), 1748738452)
    out += sec_l2tp_tunnel()
    out += sec_l2tp_lac_port()
    out += sec_l2tp_not()
    out += sec_vni_nested()
    out += sec_vni_frags()
    out += sec_frags_in_tunnels()
    out += sec_frags_tiny()
    out += sec_frags_given_up()
    out += sec_erspan3()
    out += sec_gtp_control()
    out += sec_nsh_next_protocols()
    with open(outpath, 'wb') as f:
        f.write(out)
    print('Created ' + outpath)


if __name__ == '__main__':
    main()
