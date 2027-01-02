#!/usr/bin/env python3
# Copyright Andy Wick
# SPDX-License-Identifier: Apache-2.0
"""Generate tests/pcap/tcp-ip-options_synthetic.pcap, SYNs with IPv4 options like the
CVE-2026-98432 toolkits send: a 38 byte Security option with a 4 byte marker and A's,
no TCP options, and a raw socket client that resets what the server answers.

  - 10.45.0.1:40001 -> 10.45.0.2:80  SYN with options sent twice, the SYN-ACK echoes them
  - 10.45.0.1:40002 -> 10.45.0.2:80  the SYN-ACK has 40001's marker, memory reused across flows
  - 10.45.0.1:40003 -> 10.45.0.2:80  the SYN-ACK has a kernel text pointer in the padding
  - 10.45.0.1:40004 -> 10.45.0.2:80  plain SYN, nothing to find
  - 10.45.0.1:40005 -> 10.45.0.2:80  Timestamp option, the server fills in two slots of the echo
  - 10.45.0.1:40006 -> 10.45.0.2:80  Timestamp option, the SYN-ACK is the one in
    https://github.com/H1z3-br0/CVE-2026-98432 docs/verified-hit.md, another flow's magic
  - 10.45.0.1:40007 -> 10.45.0.2:80  only that SYN-ACK, as in their capture
  - 10.45.0.1:40008 -> 10.45.0.3:80  plain SYN, the SYN-ACK has options, like a CIPSO labeled server
  - 10.45.0.1:40009 -> 10.45.0.4:80  the SYN has a kernel pointer, the SYN-ACK only echoes it
  - 10.45.0.1:40010 -> 10.45.0.5:80  the client sends a SYN-ACK of its own with other options, not a leak
  - 10.45.0.1:40011 -> 10.45.0.5:80  the client sends a SYN-ACK of its own echoing its SYN, not an echo
  - 10.45.0.1:40012 -> 10.45.0.6:80  the client sends a SYN-ACK before its SYN, it stays the client

Run from the tests directory:  python3 gen/gen_tcp-ip-options_synthetic.py
"""

import struct

SYN, ACK, RST = 0x02, 0x10, 0x04
T0 = 1765100000


def csum(data):
    if len(data) % 2:
        data += b"\0"
    s = sum(struct.unpack("!%dH" % (len(data) // 2), data))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return ~s & 0xffff


def ip4(a):
    return bytes(int(x) for x in a.split("."))


def marker(token):
    return bytes([0x82, 38]) + struct.pack("!I", token) + b"A" * 32 + b"\0\0"


def timestamp(ptr, slots, magic, fill):
    return bytes([0x44, 40, ptr, 0]) + slots + bytes(16 - len(slots)) + struct.pack("!I", magic) + fill * 16


def packet(src, dst, sport, dport, seq, ack, flags, ipopts=b""):
    tcp = struct.pack("!HHIIBBHHH", sport, dport, seq, ack, 5 << 4, flags, 65535, 0, 0)
    pseudo = ip4(src) + ip4(dst) + struct.pack("!BBH", 0, 6, len(tcp))
    tcp = tcp[:16] + struct.pack("!H", csum(pseudo + tcp)) + tcp[18:]
    ihl = 5 + len(ipopts) // 4
    ip = struct.pack("!BBHHHBBH4s4s", 0x40 | ihl, 0, ihl * 4 + len(tcp), 1, 0x4000, 64, 6, 0, ip4(src), ip4(dst)) + ipopts
    ip = ip[:10] + struct.pack("!H", csum(ip)) + ip[12:]
    return b"\x00\x00\x00\x00\x00\x02\x00\x00\x00\x00\x00\x01\x08\x00" + ip + tcp


def main():
    c, s = "10.45.0.1", "10.45.0.2"
    m1, m2, m3 = marker(0xdeadbeef), marker(0x01020304), marker(0x0a0b0c0d)
    leak = m3[:10] + struct.pack("<Q", 0xffffffff81a2b3c4) + m3[18:]
    stamps = bytes.fromhex("0519abd80519abd9")
    hit = timestamp(13, stamps, 0x31615624, b"e")
    pkts = [
        (0, packet(c, s, 40001, 80, 1000, 0, SYN, m1)),
        (1, packet(c, s, 40001, 80, 1000, 0, SYN, m1)),
        (2, packet(s, c, 80, 40001, 5000, 1001, SYN | ACK, m1)),
        (3, packet(c, s, 40001, 80, 1001, 0, RST)),
        (1000, packet(c, s, 40002, 80, 2000, 0, SYN, m2)),
        (1001, packet(s, c, 80, 40002, 6000, 2001, SYN | ACK, m1)),
        (1002, packet(c, s, 40002, 80, 2001, 0, RST)),
        (2000, packet(c, s, 40003, 80, 3000, 0, SYN, m3)),
        (2001, packet(s, c, 80, 40003, 7000, 3001, SYN | ACK, leak)),
        (2002, packet(c, s, 40003, 80, 3001, 0, RST)),
        (3000, packet(c, s, 40004, 80, 4000, 0, SYN)),
        (3001, packet(s, c, 80, 40004, 8000, 4001, SYN | ACK)),
        (3002, packet(c, s, 40004, 80, 4001, 0, RST)),
        (4000, packet(c, s, 40005, 80, 5000, 0, SYN, timestamp(5, b"", 0x31615624, b"e"))),
        (4001, packet(s, c, 80, 40005, 9000, 5001, SYN | ACK, hit)),
        (4002, packet(c, s, 40005, 80, 5001, 0, RST)),
        (5000, packet(c, s, 40006, 80, 6000, 0, SYN, timestamp(5, b"", 0x9293b4f6, b"f"))),
        (5001, packet(s, c, 80, 40006, 10000, 6001, SYN | ACK, hit)),
        (5002, packet(c, s, 40006, 80, 6001, 0, RST)),
        (6001, packet(s, c, 80, 40007, 11000, 7001, SYN | ACK, hit)),
        (7000, packet(c, "10.45.0.3", 40008, 80, 8000, 0, SYN)),
        (7001, packet("10.45.0.3", c, 80, 40008, 12000, 8001, SYN | ACK, m1)),
        (7002, packet(c, "10.45.0.3", 40008, 80, 8001, 0, RST)),
        (8000, packet(c, "10.45.0.4", 40009, 80, 9000, 0, SYN, leak)),
        (8001, packet("10.45.0.4", c, 80, 40009, 13000, 9001, SYN | ACK, leak)),
        (8002, packet(c, "10.45.0.4", 40009, 80, 9001, 0, RST)),
        (9000, packet(c, "10.45.0.5", 40010, 80, 10000, 0, SYN, m2)),
        (9001, packet(c, "10.45.0.5", 40010, 80, 10000, 10001, SYN | ACK, m1)),
        (9002, packet("10.45.0.5", c, 80, 40010, 14000, 10001, SYN | ACK)),
        (9003, packet(c, "10.45.0.5", 40010, 80, 10001, 0, RST)),
        (10000, packet(c, "10.45.0.5", 40011, 80, 11000, 0, SYN, m1)),
        (10001, packet(c, "10.45.0.5", 40011, 80, 11000, 11001, SYN | ACK, m1)),
        (10002, packet(c, "10.45.0.5", 40011, 80, 11001, 0, RST)),
        (11000, packet(c, "10.45.0.6", 40012, 80, 7000, 15000, SYN | ACK)),
        (11001, packet(c, "10.45.0.6", 40012, 80, 12000, 0, SYN)),
        (11002, packet("10.45.0.6", c, 80, 40012, 16000, 12001, SYN | ACK)),
        (11003, packet(c, "10.45.0.6", 40012, 80, 12001, 0, RST)),
    ]
    with open("pcap/tcp-ip-options_synthetic.pcap", "wb") as f:
        f.write(struct.pack("<IHHiIII", 0xa1b2c3d4, 2, 4, 0, 0, 65535, 1))
        for ms, data in pkts:
            f.write(struct.pack("<IIII", T0 + ms // 1000, (ms % 1000) * 1000, len(data), len(data)) + data)


if __name__ == "__main__":
    main()
