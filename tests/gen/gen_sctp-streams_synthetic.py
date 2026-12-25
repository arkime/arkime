#!/usr/bin/env python3
# Copyright Andy Wick
# SPDX-License-Identifier: Apache-2.0
"""Regenerate tests/pcap/sctp-streams_synthetic.pcap in full.

One SCTP association 10.80.0.1:9999 -> 10.80.0.2:80 with three streams active
at once. Every HTTP message is cut in two and interleaved with the other
stream's, so one parser fed by both streams can't read either:
  stream 1  GET http://one.sctp.test/one (ppid 0), 200 with a 9 byte body
  stream 2  GET http://two.sctp.test/two (ppid 0), 404 with a 9 byte body
  stream 3  M3UA carrying a CAMEL initialDP (ppid 3), after HTTP was classified
Expect protocols http, m3ua and camel, both hosts, uris and status codes,
sctp.protoId 0 and 3, and camel.calling 999999999.

Run from the tests directory:  python3 gen/gen_sctp-streams_synthetic.py
"""

import struct
import sys

CLI, SRV = '10.80.0.1', '10.80.0.2'
CLI_PORT, SRV_PORT = 9999, 80
CLI_TAG, SRV_TAG = 0x71717171, 0x72727272
CLI_MAC, SRV_MAC = bytes.fromhex('02aa00008001'), bytes.fromhex('02aa00008002')

# SCCP UDT carrying a TCAP Begin with a CAMEL InitialDP, calling 999999999
SCCP_CAMEL = bytes.fromhex(
    '090003070b044364000a044314000a4e'
    '624c4804123456786b262824060700118605010101a019601780020780a109060704'
    '000001003201be062804060251016c1ca11a020110020100301280079199999999'
    '99f98307919999999999f9')


def crc32c(data):
    c = 0xffffffff
    for b in data:
        c ^= b
        for _ in range(8):
            c = (c >> 1) ^ 0x82F63B78 if c & 1 else c >> 1
    return c ^ 0xffffffff


def csum(data):
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return (~s) & 0xffff


def chunk(ctype, flags, body):
    return struct.pack('>BBH', ctype, flags, 4 + len(body)) + body


def packet(fromClient, vtag, data):
    src, dst, ports, eth = ((CLI, SRV, (CLI_PORT, SRV_PORT), SRV_MAC + CLI_MAC) if fromClient else
                            (SRV, CLI, (SRV_PORT, CLI_PORT), CLI_MAC + SRV_MAC))
    data += b'\0' * (-len(data) % 4)
    head = struct.pack('>HHI', *ports, vtag)
    sctp = head + struct.pack('<I', crc32c(head + b'\0\0\0\0' + data)) + data
    ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + len(sctp), 1, 0, 64, 132, 0,
                     bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
    ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
    return eth + b'\x08\x00' + ip + sctp


def m3ua():
    pd = struct.pack('>IIBBBB', 0x258, 0x1f4, 3, 0, 0, 0) + SCCP_CAMEL
    body = struct.pack('>HH', 0x0210, 4 + len(pd)) + pd + b'\0' * (-len(pd) % 4)
    return struct.pack('>BBBBI', 1, 0, 1, 1, 8 + len(body)) + body


def main():
    outpath = sys.argv[1] if len(sys.argv) > 1 else 'pcap/sctp-streams_synthetic.pcap'

    # fromClient, stream id, ppid, message
    messages = [
        (True, 1, 0, b'GET /one HTTP/1.1\r\nHost: one.'),
        (True, 2, 0, b'GET /two HTTP/1.1\r\nHost: two.'),
        (True, 1, 0, b'sctp.test\r\nUser-Agent: agent-one\r\n\r\n'),
        (True, 2, 0, b'sctp.test\r\nUser-Agent: agent-two\r\n\r\n'),
        (True, 3, 3, m3ua()),
        (False, 2, 0, b'HTTP/1.1 404 Not Found\r\nContent-Length: 9\r\n\r\nbody'),
        (False, 1, 0, b'HTTP/1.1 200 OK\r\nContent-Length: 9\r\n\r\nbody'),
        (False, 2, 0, b' two\n'),
        (False, 1, 0, b' one\n'),
    ]

    pkts = [
        packet(True, 0, chunk(1, 0, struct.pack('>IIHHI', CLI_TAG, 65535, 4, 4, 100))),
        packet(False, CLI_TAG, chunk(2, 0, struct.pack('>IIHHI', SRV_TAG, 65535, 4, 4, 200))),
    ]
    tsn = {True: 100, False: 200}
    ssn = {}
    for fromClient, stream, ppid, msg in messages:
        seq = ssn.get((fromClient, stream), 0)
        ssn[(fromClient, stream)] = seq + 1
        data = struct.pack('>IHHI', tsn[fromClient], stream, seq, ppid) + msg
        tsn[fromClient] += 1
        pkts.append(packet(fromClient, SRV_TAG if fromClient else CLI_TAG, chunk(0, 3, data)))

    with open(outpath, 'wb') as f:
        f.write(struct.pack('<IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 65535, 1))
        for i, p in enumerate(pkts):
            f.write(struct.pack('<IIII', 1781050000, i * 50000, len(p), len(p)) + p)
    print('Created ' + outpath)


if __name__ == '__main__':
    main()
