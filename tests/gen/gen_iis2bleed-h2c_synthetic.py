#!/usr/bin/env python3
# Copyright Andy Wick
# SPDX-License-Identifier: Apache-2.0
#
# Writes tests/pcap/iis2bleed-h2c_synthetic.pcap, the request sequence from https://iis2bleed.com/
# against a made up IIS server, for capture/detections/samples/iis2bleed.c, its python version and the
# http events http2.c fires. No real server or leaked memory, the replies are invented.
#
# Session 10.9.90.1:50100 -> 10.9.90.2:80, h2c with prior knowledge:
#   streams 1, 3  GET /assets/logo.png, 200
#   streams 5, 7  GET /WEB~1.CON, 404
#   stream 9      GET /assets/logo.png range bytes=5000-, 256-, a multipart/byteranges 206
#   stream 11     GET /assets/logo.png range bytes=300-, a 206 with content-range bytes 300-298/5000
# Session 10.9.90.1:50101 -> 10.9.90.2:80, HTTP/1.1:
#   an Apache Killer style Range: bytes=0-,5-0,5-1,5-2,5- that isn't only open ended ranges, then
#   GET /assets/logo.png with Range: bytes=5000-, 256-, a multipart/byteranges 206 whose
#   second part has Content-Range: bytes 256-254/5000
# Sessions 50102 and 50103, h2c, a plain 206 5 and 12 minutes after the short name 404s,
# only the first is within the 10 minutes the probes are remembered
# Session 10.9.90.3:50104, h2c, the same plain 206 to a client that never probed
# Sessions where one side sends what only the other side can, none of its rules fire:
#   10.9.90.4:50105 -> 10.9.90.6, HTTP/1.1, the client sends an inverted Content-Range reply
#   10.9.90.4:50106 -> 10.9.90.6, h2c, the client answers its own open ranges and short name
#     requests with a multipart 206, a 404 and a 206, only its requests' rules fire
#   10.9.90.7:50107 -> 10.9.90.8, HTTP/1.1, the server sends a short name request with open ranges
#   10.9.90.7:50108 -> 10.9.90.8, h2c, the server sends the same request on stream 2
#   198.51.100.9:50109 -> 10.9.90.8, HTTP/1.1, a SYN-ACK from the client before its SYN, then a
#     short name request, it is still the client
# Sessions from 10.9.90.9 -> 10.9.90.2, HTTP/1.1, at the limits of what is kept of a request:
#   50110  a Range of 25 open ended ranges and a closed one past the first 96 characters, not
#          only open ended ranges
#   50111  GET /ABCDEF~123456.CON, the longest short name, 17 characters, a 404
import struct
import sys

CLI_IP, SRV_IP = '10.9.90.1', '10.9.90.2'
CLI_MAC, SRV_MAC = bytes.fromhex('02aa00005a01'), bytes.fromhex('02aa00005a02')
TS_START = 1765000000.0
SIZE = 5000
BOUNDARY = '3d6b6a416f9b5'


def csum(data):
    if len(data) & 1:
        data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return (~s) & 0xffff


def eth_ip_tcp(src, dst, smac, dmac, sport, dport, seq, ack, flags, payload=b''):
    opts = struct.pack('>BBH', 2, 4, 1460) if flags & 0x02 else b''   # MSS on the SYNs
    tcplen = 20 + len(opts)
    ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + tcplen + len(payload), 1, 0, 64, 6, 0,
                     bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
    ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
    tcp = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, (tcplen // 4) << 4, flags, 65535, 0, 0) + opts
    pseudo = ip[12:20] + struct.pack('>BBH', 0, 6, tcplen + len(payload))
    tcp = tcp[:16] + struct.pack('>H', csum(pseudo + tcp + payload)) + tcp[18:]
    return dmac + smac + b'\x08\x00' + ip + tcp + payload


def hpack_int(value, prefix):
    limit = (1 << prefix) - 1
    if value < limit:
        return bytes([value])
    out = [limit]
    value -= limit
    while value >= 128:
        out.append((value & 0x7f) | 0x80)
        value >>= 7
    out.append(value)
    return bytes(out)


def hdr(name, value):
    # HPACK literal without indexing, new name, no huffman
    n, v = name.encode(), value.encode()
    return b'\x00' + hpack_int(len(n), 7) + n + hpack_int(len(v), 7) + v


def frame(ftype, flags, streamid, body=b''):
    return struct.pack('>BHBBI', len(body) >> 16, len(body) & 0xffff, ftype, flags, streamid) + body


def body(n, fill=b'\x89PNG'):
    return (fill * (n // len(fill) + 1))[:n]


def multipart(parts):
    out = b''
    for crange, data in parts:
        out += ('--%s\r\nContent-Type: image/png\r\nContent-Range: bytes %s\r\n\r\n' % (BOUNDARY, crange)).encode() + data + b'\r\n'
    return out + ('--%s--\r\n' % BOUNDARY).encode()


class Flow:
    def __init__(self, cport, start, cli=None, srv=None, synack_first=False):
        self.cport, self.ts, self.cli, self.srv, self.pkts = cport, start, cli or CLI_IP, srv or SRV_IP, []
        self.cseq, self.sseq = 0x10000, 0x20000
        if synack_first:
            self.add(True, 0x12)
        self.add(True, 0x02)
        self.cseq += 1
        self.add(False, 0x12)
        self.sseq += 1
        self.add(True, 0x10)

    def add(self, client, flags, payload=b''):
        if client:
            pkt = eth_ip_tcp(self.cli, self.srv, CLI_MAC, SRV_MAC, self.cport, 80, self.cseq, self.sseq, flags, payload)
            self.cseq += len(payload)
        else:
            pkt = eth_ip_tcp(self.srv, self.cli, SRV_MAC, CLI_MAC, 80, self.cport, self.sseq, self.cseq, flags, payload)
            self.sseq += len(payload)
        self.pkts.append((self.ts, pkt))
        self.ts += 0.001

    def c(self, payload):
        self.add(True, 0x18, payload)
        self.add(False, 0x10)

    def s(self, payload):
        self.add(False, 0x18, payload)
        self.add(True, 0x10)

    def close(self):
        self.add(True, 0x11)
        self.cseq += 1
        self.add(False, 0x11)
        self.sseq += 1
        self.add(True, 0x10)


def h2c_session():
    f = Flow(50100, TS_START)
    f.c(b'PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n' + frame(0x04, 0, 0))
    f.s(frame(0x04, 0, 0) + frame(0x04, 0x01, 0))
    f.c(frame(0x04, 0x01, 0))

    def get(stream, path, *extra):
        f.c(frame(0x01, 0x05, stream, hdr(':method', 'GET') + hdr(':scheme', 'http') +
                  hdr(':authority', 'iis.example') + hdr(':path', path) + b''.join(extra)))

    def reply(stream, status, headers, data):
        f.s(frame(0x01, 0x04, stream, hdr(':status', str(status)) + hdr('server', 'Microsoft-IIS/10.0') +
                  b''.join(hdr(n, v) for n, v in headers)) + frame(0x00, 0x01, stream, data))

    for stream in (1, 3):
        get(stream, '/assets/logo.png')
        reply(stream, 200, [('content-type', 'image/png'), ('content-length', str(SIZE))], body(SIZE))
    for stream in (5, 7):
        get(stream, '/WEB~1.CON')
        reply(stream, 404, [('content-type', 'text/html')], b'<h1>404</h1>')

    get(9, '/assets/logo.png', hdr('range', 'bytes=%d-, 256-' % SIZE))
    mp = multipart([('%d-%d/%d' % (SIZE - 1, SIZE - 1, SIZE), b'\x82'), ('256-254/%d' % SIZE, body(SIZE))])
    reply(9, 206, [('content-type', 'multipart/byteranges; boundary=' + BOUNDARY)], mp)

    get(11, '/assets/logo.png', hdr('range', 'bytes=300-'))
    reply(11, 206, [('content-type', 'image/png'), ('content-range', 'bytes 300-298/%d' % SIZE)], body(SIZE))

    f.c(frame(0x07, 0, 0, struct.pack('>II', 11, 0)))
    f.close()
    return f.pkts


def h2c_later(cport, start, cli=None):
    f = Flow(cport, start, cli)
    f.c(b'PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n' + frame(0x04, 0, 0))
    f.s(frame(0x04, 0, 0) + frame(0x04, 0x01, 0))
    f.c(frame(0x04, 0x01, 0) + frame(0x01, 0x05, 1, hdr(':method', 'GET') + hdr(':scheme', 'http') +
        hdr(':authority', 'iis.example') + hdr(':path', '/assets/logo.png') + hdr('range', 'bytes=0-99')))
    f.s(frame(0x01, 0x04, 1, hdr(':status', '206') + hdr('server', 'Microsoft-IIS/10.0') + hdr('content-type', 'image/png') +
        hdr('content-range', 'bytes 0-99/%d' % SIZE)) + frame(0x00, 0x01, 1, body(100)))
    f.close()
    return f.pkts


def http1_session():
    f = Flow(50101, TS_START + 5)
    f.c(b'GET /assets/logo.png HTTP/1.1\r\nHost: iis.example\r\nRange: bytes=0-,5-0,5-1,5-2,5-\r\n\r\n')
    f.s(('HTTP/1.1 206 Partial Content\r\nServer: Microsoft-IIS/10.0\r\nContent-Type: image/png\r\n'
         'Content-Range: bytes 0-99/%d\r\nContent-Length: 100\r\n\r\n' % SIZE).encode() + body(100))
    f.c(('GET /assets/logo.png HTTP/1.1\r\nHost: iis.example\r\nRange: bytes=%d-, 256-\r\n\r\n' % SIZE).encode())
    mp = multipart([('%d-%d/%d' % (SIZE - 1, SIZE - 1, SIZE), b'\x82'), ('256-254/%d' % SIZE, body(1000))])
    f.s(('HTTP/1.1 206 Partial Content\r\nServer: Microsoft-IIS/10.0\r\n'
         'Content-Type: multipart/byteranges; boundary=%s\r\nContent-Length: %d\r\n\r\n' % (BOUNDARY, len(mp))).encode() + mp)
    f.close()
    return f.pkts


def get_hdrs(path, *extra):
    return hdr(':method', 'GET') + hdr(':scheme', 'http') + hdr(':authority', 'iis.example') + hdr(':path', path) + b''.join(extra)


def forged_sessions(start):
    pkts = []

    f = Flow(50105, start, '10.9.90.4', '10.9.90.6')
    f.c(b'HTTP/1.1 206 Partial Content\r\nContent-Range: bytes 500-100/1000\r\nContent-Length: 0\r\n\r\n')
    f.close()
    pkts += f.pkts

    f = Flow(50106, start + 1, '10.9.90.4', '10.9.90.6')
    f.c(b'PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n' + frame(0x04, 0, 0))
    f.s(frame(0x04, 0, 0) + frame(0x04, 0x01, 0))
    f.c(frame(0x04, 0x01, 0) + frame(0x01, 0x04, 1, get_hdrs('/assets/logo.png', hdr('range', 'bytes=%d-, 256-' % SIZE))))
    f.c(frame(0x01, 0x05, 1, hdr(':status', '206') + hdr('content-type', 'multipart/byteranges; boundary=' + BOUNDARY)))
    f.c(frame(0x01, 0x05, 3, get_hdrs('/ABCDEF~1')))
    f.c(frame(0x01, 0x05, 3, hdr(':status', '404')))
    f.c(frame(0x01, 0x05, 5, get_hdrs('/assets/logo.png')))
    f.c(frame(0x01, 0x05, 5, hdr(':status', '206') + hdr('content-range', 'bytes 0-99/%d' % SIZE)))
    f.close()
    pkts += f.pkts

    f = Flow(50107, start + 2, '10.9.90.7', '10.9.90.8')
    f.s(b'GET /WEB~1.CON HTTP/1.1\r\nHost: iis.example\r\nRange: bytes=1-, 2-\r\n\r\n')
    f.close()
    pkts += f.pkts

    f = Flow(50108, start + 3, '10.9.90.7', '10.9.90.8')
    f.c(b'PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n' + frame(0x04, 0, 0))
    f.s(frame(0x04, 0, 0) + frame(0x04, 0x01, 0) + frame(0x01, 0x05, 2, get_hdrs('/WEB~1.CON', hdr('range', 'bytes=1-, 2-'))))
    f.close()
    pkts += f.pkts

    f = Flow(50109, start + 4, '198.51.100.9', '10.9.90.8', synack_first=True)
    f.c(b'GET /abcd~1 HTTP/1.1\r\nHost: iis.example\r\n\r\n')
    f.s(b'HTTP/1.1 404 Not Found\r\nServer: Microsoft-IIS/10.0\r\nContent-Length: 0\r\n\r\n')
    f.close()
    pkts += f.pkts
    return pkts


def long_sessions(start):
    pkts = []

    f = Flow(50110, start, '10.9.90.9')
    rng = 'bytes=' + ', '.join('%d-' % (100 + i) for i in range(25)) + ', 0-5'
    f.c(('GET /assets/logo.png HTTP/1.1\r\nHost: iis.example\r\nRange: %s\r\n\r\n' % rng).encode())
    f.s(b'HTTP/1.1 200 OK\r\nServer: Microsoft-IIS/10.0\r\nContent-Length: 0\r\n\r\n')
    f.close()
    pkts += f.pkts

    f = Flow(50111, start + 1, '10.9.90.9')
    f.c(b'GET /ABCDEF~123456.CON HTTP/1.1\r\nHost: iis.example\r\n\r\n')
    f.s(b'HTTP/1.1 404 Not Found\r\nServer: Microsoft-IIS/10.0\r\nContent-Length: 0\r\n\r\n')
    f.close()
    pkts += f.pkts
    return pkts


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else 'iis2bleed-h2c_synthetic.pcap'
    with open(out, 'wb') as fp:
        fp.write(struct.pack('<IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 65535, 1))
        for ts, pkt in h2c_session() + http1_session() + h2c_later(50102, TS_START + 300) + h2c_later(50103, TS_START + 720) + \
                h2c_later(50104, TS_START + 300, '10.9.90.3') + forged_sessions(TS_START + 800) + long_sessions(TS_START + 900):
            fp.write(struct.pack('<IIII', int(ts), int(round((ts % 1) * 1e6)), len(pkt), len(pkt)) + pkt)


if __name__ == '__main__':
    main()
