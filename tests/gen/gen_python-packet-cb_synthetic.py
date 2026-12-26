#!/usr/bin/env python3
"""Generate python-packet-cb_synthetic.pcap for tests/python-packet-cb.t

4 ethernet frames with experimental ethertype 0x88B5, each carrying a
complete IPv4/UDP datagram (same flow, different payloads).

Before them, also behind 0x88B5, a UDP datagram 10.0.0.3:3333 -> 10.0.0.4:4444
in 2 IPv4 fragments and an empty UDP datagram 10.0.0.5:1111 -> 10.0.0.6:2222
that is only 42 bytes. tests/plugins/pythonpacketown.py and luapacketown.lua
check that a script can't use or free a fragment capture took, and can't set
v6 on the short packet so capture reads past it.

Without the python plugin the frames are unknown-ether (no sessions).
tests/plugins/pythonpacketcb.py registers an ethernet cb for 0x88B5 that
hands the payload to the real IPv4 handler and returns None (a non-int)
for the first packet, exercising the PyLong_Check fix in
capture/python.c:arkime_python_packet_cb. All 4 packets must end up in
the session.
"""

import struct
import sys


def ip_checksum(hdr):
    s = 0
    for i in range(0, len(hdr), 2):
        s += (hdr[i] << 8) | hdr[i + 1]
    while s > 0xffff:
        s = (s & 0xffff) + (s >> 16)
    return (~s) & 0xffff


def frame(payload_str, ident):
    udp = struct.pack('>HHHH', 12345, 54321, 8 + len(payload_str), 0) + payload_str
    totlen = 20 + len(udp)
    iph = struct.pack('>BBHHHBBH4s4s', 0x45, 0, totlen, ident, 0, 64, 17, 0,
                      bytes([10, 0, 0, 1]), bytes([10, 0, 0, 2]))
    iph = iph[:10] + struct.pack('>H', ip_checksum(iph)) + iph[12:]
    ether = bytes.fromhex('667788990011001122334455') + struct.pack('>H', 0x88B5)
    return ether + iph + udp


def ipv4(src, dst, ident, frag, payload):
    totlen = 20 + len(payload)
    iph = struct.pack('>BBHHHBBH4s4s', 0x45, 0, totlen, ident, frag, 64, 17, 0,
                      bytes(src), bytes(dst))
    iph = iph[:10] + struct.pack('>H', ip_checksum(iph)) + iph[12:]
    ether = bytes.fromhex('667788990011001122334455') + struct.pack('>H', 0x88B5)
    return ether + iph + payload


def extra_frames():
    # A 48 byte udp datagram in 2 fragments of 24
    data = b'fragmented packet cb ownership!!'
    data += b'.' * (40 - len(data))
    udp = struct.pack('>HHHH', 3333, 4444, 8 + len(data), 0) + data
    frags = [ipv4([10, 0, 0, 3], [10, 0, 0, 4], 200, 0x2000, udp[:24]),
             ipv4([10, 0, 0, 3], [10, 0, 0, 4], 200, 24 // 8, udp[24:])]
    # A udp datagram with no payload, 42 bytes in all
    short = ipv4([10, 0, 0, 5], [10, 0, 0, 6], 300, 0, struct.pack('>HHHH', 1111, 2222, 8, 0))
    return frags + [short]


def main():
    outpath = sys.argv[1] if len(sys.argv) > 1 else '../pcap/python-packet-cb_synthetic.pcap'
    with open(outpath, 'wb') as f:
        f.write(struct.pack('<IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 65535, 1))
        ts = 1704067200
        for i, pkt in enumerate(extra_frames()):
            f.write(struct.pack('<IIII', ts - 10, i * 1000, len(pkt), len(pkt)))
            f.write(pkt)
        for i in range(4):
            pkt = frame(b'python packet cb test %d' % i, 100 + i)
            f.write(struct.pack('<IIII', ts, i * 1000, len(pkt), len(pkt)))
            f.write(pkt)
    print(f'Created {outpath}')


if __name__ == '__main__':
    main()
