#!/usr/bin/env python3
# Copyright Andy Wick
# SPDX-License-Identifier: Apache-2.0
#
# Writes tests/pcap/http-body_synthetic.pcap, bodies whose hash, type and file name the http done
# events have, for tests/nsmlog.t and tests/lua.t
#
# Session 10.9.91.1:50200 -> 10.9.91.2:80, HTTP/1.1:
#   1 POST /upload  a multipart body with the files first.txt and second.txt, a text reply
#   2 GET /report   a gzip compressed attachment named report.html
#   3 GET /none     a 304 with a file name but no body
# Session 10.9.91.1:50201 -> 10.9.91.2:80, h2c with prior knowledge:
#   stream 1 POST /rpc  a request and an attachment named reply.txt, trailers end the reply not its
#                       last DATA frame, like gRPC
import gzip
import os
import struct

CLI_IP, SRV_IP = '10.9.91.1', '10.9.91.2'
CLI_MAC, SRV_MAC = bytes.fromhex('02aa00005b01'), bytes.fromhex('02aa00005b02')
HTML = b'<html><head><title>Report</title></head><body>' + b'<p>row</p>' * 20 + b'</body></html>\n'


def csum(data):
    if len(data) & 1:
        data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return (~s) & 0xffff


def eth_ip_tcp(src, dst, smac, dmac, sport, dport, seq, ack, flags, payload=b''):
    ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 40 + len(payload), 1, 0, 64, 6, 0,
                     bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
    ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
    tcp = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, 5 << 4, flags, 65535, 0, 0)
    pseudo = ip[12:20] + struct.pack('>BBH', 0, 6, 20 + len(payload))
    tcp = tcp[:16] + struct.pack('>H', csum(pseudo + tcp + payload)) + tcp[18:]
    return dmac + smac + b'\x08\x00' + ip + tcp + payload


def hdrs(*pairs):
    # HPACK literals without indexing, new name, no huffman, all shorter than 127
    return b''.join(b'\x00' + bytes([len(n)]) + n + bytes([len(v)]) + v for n, v in pairs)


def frame(ftype, flags, streamid, body=b''):
    return struct.pack('>BHBBI', len(body) >> 16, len(body) & 0xffff, ftype, flags, streamid) + body


class Flow:
    def __init__(self, cport, start):
        self.cport, self.ts, self.pkts = cport, start, []
        self.seq = {True: 0x10000, False: 0x20000}
        self.add(True, 0x02)
        self.seq[True] += 1
        self.add(False, 0x12)
        self.seq[False] += 1
        self.add(True, 0x10)

    def add(self, client, flags, payload=b''):
        a, b = (CLI_IP, CLI_MAC, self.cport), (SRV_IP, SRV_MAC, 80)
        if not client:
            a, b = b, a
        self.pkts.append((self.ts, eth_ip_tcp(a[0], b[0], a[1], b[1], a[2], b[2], self.seq[client], self.seq[not client], flags, payload)))
        self.seq[client] += len(payload)
        self.ts += 0.001

    def close(self):
        self.add(True, 0x11)
        self.seq[True] += 1
        self.add(False, 0x11)
        self.seq[False] += 1
        self.add(True, 0x10)
        return self.pkts


def http1():
    f = Flow(50200, 1767000000.0)
    up = b''.join(b'--XyZ\r\nContent-Disposition: form-data; name="f%d"; filename="%s"\r\nContent-Type: text/plain\r\n\r\ncontents of %s\r\n' % (i, n, n)
                  for i, n in enumerate((b'first.txt', b'second.txt'))) + b'--XyZ--\r\n'
    f.add(True, 0x18, b'POST /upload HTTP/1.1\r\nHost: body.example\r\nContent-Type: multipart/form-data; boundary=XyZ\r\nContent-Length: %d\r\n\r\n' % len(up) + up)
    f.add(False, 0x18, b'HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: 9\r\n\r\nuploaded\n')
    f.add(True, 0x18, b'GET /report HTTP/1.1\r\nHost: body.example\r\n\r\n')
    z = gzip.compress(HTML, mtime=0)
    f.add(False, 0x18, b'HTTP/1.1 200 OK\r\nContent-Encoding: gzip\r\nContent-Disposition: attachment; filename="report.html"\r\nContent-Length: %d\r\n\r\n' % len(z) + z)
    f.add(True, 0x18, b'GET /none HTTP/1.1\r\nHost: body.example\r\n\r\n')
    f.add(False, 0x18, b'HTTP/1.1 304 Not Modified\r\nContent-Disposition: attachment; filename="none.txt"\r\n\r\n')
    return f.close()


def http2():
    f = Flow(50201, 1767000010.0)
    f.add(True, 0x18, b'PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n' + frame(4, 0, 0))
    f.add(False, 0x18, frame(4, 0, 0) + frame(4, 1, 0))
    f.add(True, 0x18, frame(4, 1, 0))
    f.add(True, 0x18, frame(1, 4, 1, hdrs((b':method', b'POST'), (b':scheme', b'http'), (b':path', b'/rpc'), (b':authority', b'body.example'))) +
          frame(0, 1, 1, b'the request\n'))
    f.add(False, 0x18, frame(1, 4, 1, hdrs((b':status', b'200'), (b'content-disposition', b'attachment; filename="reply.txt"'))) +
          frame(0, 0, 1, b'the reply, ') + frame(0, 0, 1, b'in two frames\n'))
    f.add(False, 0x18, frame(1, 5, 1, hdrs((b'grpc-status', b'0'))))
    return f.close()


with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'pcap', 'http-body_synthetic.pcap'), 'wb') as out:
    out.write(struct.pack('<IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 65535, 1))
    for ts, pkt in http1() + http2():
        out.write(struct.pack('<IIII', int(ts), round((ts - int(ts)) * 1000000), len(pkt), len(pkt)) + pkt)
