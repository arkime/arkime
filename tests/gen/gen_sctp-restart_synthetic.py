#!/usr/bin/env python3
"""Generate pcap/sctp-restart_synthetic.pcap, SCTP INIT on an association that is already up.

  - 10.80.0.1:5000 <-> 10.80.0.2:80, tags 0x11111111/0x22222222, carries GET /legit. Then a
    spoofed packet with vtag 0, an INIT with a new tag and tsn and a DATA with GET /injected
    bundled after it. Nobody answers it, so it's ignored and GET /legit2 that follows is kept.
  - 10.80.0.1:5001 <-> 10.80.0.2:80 carries GET /before, then restarts: an INIT with tag
    0x33333333, an INIT ACK carrying that tag, then a COOKIE ECHO with the INIT ACK's tag and
    GET /after bundled, and a COOKIE ACK. GET /after and the reply with the new tags are kept.
  - 10.80.0.1:5002 <-> 10.80.0.2:80 carries GET /legit, then a spoofed INIT that the server
    answers with an INIT ACK, as it does for any INIT. No COOKIE ECHO follows, so GET /legit2
    and its reply with the original tags are still kept.
"""
import os
import socket
import struct

A, B = '10.80.0.1', '10.80.0.2'


def _csum(data):
    if len(data) % 2:
        data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return ~s & 0xffff


def _chunk(ctype, flags, body):
    pad = (4 - (len(body) & 3)) & 3
    return struct.pack('>BBH', ctype, flags, 4 + len(body)) + body + b'\0' * pad


def _init(ctype, itag, tsn):
    """INIT (1) or INIT ACK (2)"""
    return _chunk(ctype, 0, struct.pack('>IIHHI', itag, 65535, 10, 10, tsn))


def _data(tsn, payload):
    return _chunk(0, 0x03, struct.pack('>IHHI', tsn, 0, 0, 0) + payload)


def _cookie_echo(cookie):
    return _chunk(10, 0, cookie)


def _cookie_ack():
    return _chunk(11, 0, b'')


def _sctp(src, dst, sport, dport, vtag, chunks):
    """Ethernet, IPv4 and SCTP. Arkime doesn't check the SCTP crc32c, so it is left 0"""
    sctp = struct.pack('>HHII', sport, dport, vtag, 0) + b''.join(chunks)
    ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + len(sctp), 1, 0, 64, 132, 0,
                     socket.inet_aton(src), socket.inet_aton(dst))
    ip = ip[:10] + struct.pack('>H', _csum(ip)) + ip[12:]
    smac, dmac = (b'\x02\0\0\0\0\x01', b'\x02\0\0\0\0\x02') if src == A else (b'\x02\0\0\0\0\x02', b'\x02\0\0\0\0\x01')
    return dmac + smac + struct.pack('>H', 0x0800) + ip + sctp


def _get(host, path):
    return b'GET ' + path + b' HTTP/1.1\r\nHost: ' + host + b'\r\n\r\n'


def _ok(code):
    return b'HTTP/1.1 ' + code + b'\r\nContent-Length: 0\r\n\r\n'


def _spoofed():
    pa, ta, tb = 5000, 0x11111111, 0x22222222
    return [_sctp(A, B, pa, 80, 0, [_init(1, ta, 100)]),
            _sctp(B, A, 80, pa, ta, [_init(2, tb, 500)]),
            _sctp(A, B, pa, 80, tb, [_data(100, _get(b'legit.example', b'/legit'))]),
            _sctp(B, A, 80, pa, ta, [_data(500, _ok(b'200 OK'))]),
            _sctp(A, B, pa, 80, 0, [_init(1, 0xdeadbeef, 9000), _data(9000, _get(b'injected.example', b'/injected'))]),
            _sctp(A, B, pa, 80, tb, [_data(101, _get(b'legit2.example', b'/legit2'))]),
            _sctp(B, A, 80, pa, ta, [_data(501, _ok(b'404 Nope'))])]


def _restart():
    pa, ta, tb, ta2, tb2 = 5001, 0x11111112, 0x22222223, 0x33333333, 0x44444444
    return [_sctp(A, B, pa, 80, 0, [_init(1, ta, 100)]),
            _sctp(B, A, 80, pa, ta, [_init(2, tb, 500)]),
            _sctp(A, B, pa, 80, tb, [_data(100, _get(b'before.example', b'/before'))]),
            _sctp(B, A, 80, pa, ta, [_data(500, _ok(b'200 OK'))]),
            _sctp(A, B, pa, 80, 0, [_init(1, ta2, 700)]),
            _sctp(B, A, 80, pa, ta2, [_init(2, tb2, 900)]),
            _sctp(A, B, pa, 80, tb2, [_cookie_echo(b'cookie-restart!!'), _data(700, _get(b'after.example', b'/after'))]),
            _sctp(B, A, 80, pa, ta2, [_cookie_ack()]),
            _sctp(B, A, 80, pa, ta2, [_data(900, _ok(b'201 Created'))])]


def _answered_spoof():
    pa, ta, tb = 5002, 0x11111113, 0x22222224
    return [_sctp(A, B, pa, 80, 0, [_init(1, ta, 100)]),
            _sctp(B, A, 80, pa, ta, [_init(2, tb, 500)]),
            _sctp(A, B, pa, 80, tb, [_data(100, _get(b'legit.example', b'/legit'))]),
            _sctp(B, A, 80, pa, ta, [_data(500, _ok(b'200 OK'))]),
            _sctp(A, B, pa, 80, 0, [_init(1, 0xdeadbeef, 9000)]),
            _sctp(B, A, 80, pa, 0xdeadbeef, [_init(2, 0x55555555, 7000)]),
            _sctp(A, B, pa, 80, tb, [_data(101, _get(b'legit2.example', b'/legit2'))]),
            _sctp(B, A, 80, pa, ta, [_data(501, _ok(b'404 Nope'))])]


def _write(path, pkts, ts):
    out = struct.pack('<IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 65535, 1)
    for p in pkts:
        sec = int(ts)
        out += struct.pack('<IIII', sec, int(round((ts - sec) * 1e6)), len(p), len(p)) + p
        ts += 0.01
    with open(path, 'wb') as f:
        f.write(out)
    print('Created ' + path)


def main():
    pcapdir = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'pcap')
    _write(os.path.join(pcapdir, 'sctp-restart_synthetic.pcap'), _spoofed() + _restart() + _answered_spoof(), 1766200000)


if __name__ == '__main__':
    main()
