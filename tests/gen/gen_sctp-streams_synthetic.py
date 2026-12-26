#!/usr/bin/env python3
# Copyright Andy Wick
# SPDX-License-Identifier: Apache-2.0
"""Regenerate tests/pcap/sctp-streams_synthetic.pcap in full.

SCTP associations with several streams, 10.80.<n>.1:9999 -> 10.80.<n>.2, each
function below makes the one of its number and says what to expect of it.
tests/rules.yaml sets _maxPackets for 10.80.2.1 and _flipSrcDst for 10.80.11.1.

Run from the tests directory:  python3 gen/gen_sctp-streams_synthetic.py
"""

import struct
import sys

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


def packet(fromClient, vtag, data, n, port):
    cli, srv = '10.80.%d.1' % n, '10.80.%d.2' % n
    src, dst, ports, eth = ((cli, srv, (CLI_PORT, port), SRV_MAC + CLI_MAC) if fromClient else
                            (srv, cli, (port, CLI_PORT), CLI_MAC + SRV_MAC))
    data += b'\0' * (-len(data) % 4)
    head = struct.pack('>HHI', *ports, vtag)
    sctp = head + struct.pack('<I', crc32c(head + b'\0\0\0\0' + data)) + data
    ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + len(sctp), 1, 0, 64, 132, 0,
                     bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
    ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
    return eth + b'\x08\x00' + ip + sctp


def m3ua(calling=9):
    """M3UA with the CAMEL InitialDP, calling is the digit of its 9 digit number"""
    pd = struct.pack('>IIBBBB', 0x258, 0x1f4, 3, 0, 0, 0) + sccp(calling)
    body = struct.pack('>HH', 0x0210, 4 + len(pd)) + pd + b'\0' * (-len(pd) % 4)
    return struct.pack('>BBBBI', 1, 0, 1, 1, 8 + len(body)) + body


def m2ua():
    pd = b'\x03\0\0\0\0' + sccp(9)
    body = struct.pack('>HH', 0x0300, 4 + len(pd)) + pd + b'\0' * (-len(pd) % 4)
    return struct.pack('>BBBBI', 1, 0, 6, 1, 8 + len(body)) + body


def sccp(calling):
    return SCCP_CAMEL.replace(b'\x99' * 4 + b'\xf9', bytes([calling * 17]) * 4 + bytes([0xf0 | calling]))


def diameter(host):
    avp = struct.pack('>II', 264, 0x40000000 | (8 + len(host))) + host + b'\0' * (-len(host) % 4)
    return struct.pack('>IIIII', 0x01000000 | (20 + len(avp)), 0x80000000 | 280, 0, 1, 2) + avp


def get(uri, more=b''):
    return b'GET ' + uri + b' HTTP/1.1\r\nHost: sctp.test\r\n' + more + b'\r\n'


def response(status):
    return b'HTTP/1.1 ' + status + b'\r\nContent-Length: 0\r\n\r\n'


ASP_UP = bytes.fromhex('0100030100000008')
ASP_UP_ACK = bytes.fromhex('0100030400000008')
JUNK = b'\xffjunk!!!'


class Assoc:
    """One association, starts with the INIT and INIT ACK"""

    def __init__(self, n, port=SRV_PORT):
        self.n, self.port = n, port
        self.tsn = {True: 100, False: 200}
        self.ssn = {}
        self.waits = {}
        self.pkts = [
            packet(True, 0, chunk(1, 0, struct.pack('>IIHHI', CLI_TAG, 65535, 2000, 2000, 100)), n, port),
            packet(False, CLI_TAG, chunk(2, 0, struct.pack('>IIHHI', SRV_TAG, 65535, 2000, 2000, 200)), n, port),
        ]

    def data(self, fromClient, stream, ppid, msg, flags=3):
        """A DATA chunk with the next TSN, flags are 1 end, 2 beginning, 4 unordered"""
        tsn = self.tsn[fromClient]
        self.tsn[fromClient] += 1
        seq = self.ssn.get((fromClient, stream), 0)
        if flags & 5 == 1:
            self.ssn[(fromClient, stream)] = seq + 1
        c = chunk(0, flags, struct.pack('>IHHI', tsn, stream, seq, ppid) + msg)
        return c + b'\0' * (-len(c) % 4)

    def packet(self, fromClient, *chunks):
        self.pkts.append(packet(fromClient, SRV_TAG if fromClient else CLI_TAG, b''.join(chunks), self.n, self.port))

    def wait(self, seconds):
        """The next packet is this much later"""
        self.waits[len(self.pkts)] = seconds

    def send(self, fromClient, stream, ppid, msg, flags=3):
        self.packet(fromClient, self.data(fromClient, stream, ppid, msg, flags))


def interleaved():
    """0: HTTP on streams 1 and 2, every message cut in two and mixed with the other
    stream's, and M3UA/CAMEL on 3. Two of each http field, camel.calling 999999999"""
    a = Assoc(0)
    a.send(True, 1, 0, b'GET /one HTTP/1.1\r\nHost: one.')
    a.send(True, 2, 0, b'GET /two HTTP/1.1\r\nHost: two.')
    a.send(True, 1, 0, b'sctp.test\r\nUser-Agent: agent-one\r\n\r\n')
    a.send(True, 2, 0, b'sctp.test\r\nUser-Agent: agent-two\r\n\r\n')
    a.send(True, 3, 3, m3ua())
    a.send(False, 2, 0, b'HTTP/1.1 404 Not Found\r\nContent-Length: 9\r\n\r\nbody')
    a.send(False, 1, 0, b'HTTP/1.1 200 OK\r\nContent-Length: 9\r\n\r\nbody')
    a.send(False, 2, 0, b' two\n')
    a.send(False, 1, 0, b' one\n')
    return a


def too_many_streams():
    """1: 1024 streams get parsers. The one after is tagged sctp:too-many-streams and its
    /hidden and the M3UA of another aren't parsed, but /still on the first is,
    method-GET 1024, protocol m3ua but no camel"""
    a = Assoc(1)
    a.send(True, 0, 0, get(b'/first'))
    a.send(True, 1, 3, ASP_UP)
    for i in range(2, 1024, 14):
        a.packet(True, *[a.data(True, s, 0, get(b'/many')) for s in range(i, min(i + 14, 1024))])
    a.send(True, 1024, 0, get(b'/hidden'))
    a.send(True, 1025, 3, m3ua())
    a.send(True, 0, 0, get(b'/still'))
    return a


def mid_saves():
    """2: saved every 10 packets, the method-GET of its records add up to 24"""
    a = Assoc(2)
    for _ in range(12):
        for stream in (1, 2):
            a.send(True, stream, 0, get(b'/s%d' % stream))
    return a


def answer_on_other_stream():
    """3: the response is on another stream than the request, statuscode 404"""
    a = Assoc(3)
    a.send(True, 1, 0, get(b'/ask'))
    a.send(False, 7, 0, response(b'404 Not Found'))
    return a


def one_id_two_protocols():
    """4: stream 1 is HTTP from the client and M3UA from the server, both are parsed"""
    a = Assoc(4)
    a.send(True, 1, 0, get(b'/both'))
    a.send(False, 1, 3, m3ua())
    return a


def delivery():
    """5: fragments of three streams mixed, out of order and sent twice, and an unordered
    message. uris /f1 /f2 /f3 /late /unordered, method-GET 5"""
    a = Assoc(5)
    m = {s: get(b'/f%d' % s) for s in (1, 2, 3)}
    c = [a.data(True, s, 0, m[s][:10], 2) for s in m]
    c += [a.data(True, s, 0, m[s][10:20], 0) for s in m]
    c += [a.data(True, s, 0, m[s][20:], 1) for s in m]
    for i in (0, 2, 1, 4, 3, 3, 8, 5, 7, 0, 6):
        a.packet(True, c[i])
    late = a.data(True, 4, 0, get(b'/late'))
    a.send(True, 5, 0, get(b'/unordered'), 7)
    a.packet(True, late)
    a.packet(True, late)
    return a


def junk_first():
    """6: a stream's first message is junk, 1 byte or empty. What comes after the last
    two is parsed, camel.calling 222222222 333333333 and uris /after-byte /after-empty, a
    stream that starts with junk isn't classified again"""
    a = Assoc(6)
    a.send(True, 0, 3, ASP_UP)
    a.send(False, 0, 3, ASP_UP_ACK)
    for i, first in enumerate((JUNK, b'\x01', b'')):
        a.send(True, i + 1, 3, first)
        a.send(True, i + 1, 3, m3ua(i + 1))
    for i, (first, uri) in enumerate(((JUNK, b'/after-junk'), (b'\xff', b'/after-byte'), (b'', b'/after-empty'))):
        a.send(True, i + 4, 0, first)
        a.send(True, i + 4, 0, get(uri))
    return a


def diameter_streams():
    """7: Diameter on three streams, the last after 1 byte. originHost one two three"""
    a = Assoc(7, 3868)
    a.send(True, 1, 0, diameter(b'one.test'))
    a.send(True, 2, 0, diameter(b'two.test'))
    a.send(True, 3, 0, b'\x01')
    a.send(True, 3, 0, diameter(b'three.test'))
    return a


def other_ppid():
    """8: after an M3UA handshake with ppid 3 the M3UA of another stream has ppid 0,
    and a stream's ppid changes from 0 to 3. Neither is parsed, protocol m3ua but no camel"""
    a = Assoc(8)
    a.send(True, 0, 3, ASP_UP)
    a.send(False, 0, 3, ASP_UP_ACK)
    a.send(True, 1, 0, m3ua(1))
    a.send(True, 2, 0, b'other')
    a.send(True, 2, 3, m3ua(2))
    return a


def m2ua_and_m3ua():
    """9: M2UA on stream 1 and M3UA on 2. Both protocols, camel.calling 999999999 111111111"""
    a = Assoc(9)
    a.send(True, 1, 2, m2ua())
    a.send(True, 2, 3, m3ua(1))
    return a


def websockets():
    """10: WebSocket on two streams, 5 frames of 10 bytes and a close on the first and 1 of
    3 bytes on the second. frameCnt 7, payloadBytes 53, maskedFromClient 7"""
    a = Assoc(10)
    for stream, frames in ((1, [b'0123456789'] * 5), (2, [b'abc'])):
        a.send(True, stream, 0, get(b'/ws%d' % stream, b'Upgrade: websocket\r\nConnection: Upgrade\r\n'
                                    b'Sec-WebSocket-Version: 13\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n'))
        a.send(False, stream, 0, b'HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n\r\n')
        for f in frames:
            a.send(True, stream, 0, bytes([0x81, 0x80 | len(f), 0, 0, 0, 0]) + f)
    a.send(True, 1, 0, b'\x88\x80\0\0\0\0')
    return a


def flipped():
    """11: src and dst are flipped at the first classify, with a fragment of the other side
    queued. source is 10.80.11.2, uris /flip1 /flip2, statuscode 404. A parser started before
    the flip still has its sides the old way around, as in TCP, so /flip1 has no response"""
    a = Assoc(11)
    r = response(b'404 Not Found')
    a.send(False, 2, 0, r[:20], 2)
    a.send(True, 1, 0, get(b'/flip1'))
    a.send(True, 2, 0, get(b'/flip2'))
    a.send(False, 2, 0, r[20:], 1)
    return a


def error_chunk():
    """12: an ERROR chunk doesn't close the session. One session, uris /before /open
    /later /after-error"""
    a = Assoc(12)
    a.send(True, 1, 0, get(b'/before'))
    a.packet(False, chunk(9, 0, struct.pack('>HHHH', 1, 8, 99, 0)))
    a.wait(3)
    a.send(True, 2, 0, get(b'/open'))
    a.wait(5)
    a.send(True, 3, 0, get(b'/later'))
    a.send(True, 1, 0, get(b'/after-error'))
    return a


def shutdown_complete():
    """13: SHUTDOWN COMPLETE does. Two sessions, uri /first and /second"""
    a = Assoc(13)
    a.send(True, 1, 0, get(b'/first'))
    a.packet(True, chunk(7, 0, struct.pack('>I', 199)))
    a.packet(False, chunk(8, 0, b''))
    a.packet(True, chunk(14, 0, b''))
    a.wait(7)
    a.packet(True, chunk(4, 0, struct.pack('>HHI', 1, 8, 0)))  # a session closes after a packet is added
    b = Assoc(13)
    b.send(True, 1, 0, get(b'/second'))
    a.pkts += b.pkts
    return a


def repeated_init():
    """14: the INIT and INIT ACK are sent again with another TSN, which is ignored.
    uris /one /two, statuscode 200 404"""
    a = Assoc(14)
    a.send(True, 1, 0, get(b'/one'))
    a.send(False, 1, 0, response(b'200 OK'))
    a.pkts.append(packet(True, 0, chunk(1, 0, struct.pack('>IIHHI', CLI_TAG, 65535, 2000, 2000, 50000)), a.n, a.port))
    a.pkts.append(packet(False, CLI_TAG, chunk(2, 0, struct.pack('>IIHHI', SRV_TAG, 65535, 2000, 2000, 50000)), a.n, a.port))
    a.send(True, 1, 0, get(b'/two'))
    a.send(False, 1, 0, response(b'404 Not Found'))
    return a


def main():
    outpath = sys.argv[1] if len(sys.argv) > 1 else 'pcap/sctp-streams_synthetic.pcap'

    with open(outpath, 'wb') as f:
        f.write(struct.pack('<IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 65535, 1))
        for assoc in (interleaved, too_many_streams, mid_saves, answer_on_other_stream, one_id_two_protocols,
                      delivery, junk_first, diameter_streams, other_ppid, m2ua_and_m3ua, websockets, flipped,
                      error_chunk, shutdown_complete, repeated_init):
            a = assoc()
            waited = 0
            for i, p in enumerate(a.pkts):
                waited += a.waits.get(i, 0)
                usec = i * 50000 + waited * 1000000
                f.write(struct.pack('<IIII', 1781050000 + a.n * 10 + usec // 1000000, usec % 1000000, len(p), len(p)) + p)
    print('Created ' + outpath)


if __name__ == '__main__':
    main()
