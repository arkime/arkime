#!/usr/bin/env python3
"""Generate pcap/claimed-ip_synthetic.pcap for tests/claimed-ip.t, special ops on ips the traffic claims.

tests/ip.wise lists 203.0.113.99 and 203.0.113.88 with _dontSaveSPI=1 and tags=claimedwise.

  - 10.79.0.1:40001 -> 10.79.0.2:80, X-Forwarded-For: 203.0.113.99. The claimed ip gets the
    tag, but not the _dontSaveSPI, so the session is saved.
  - 10.79.0.1:40002 -> 10.79.0.2:80, Host: 203.0.113.99. An ip used as a Host is looked up as an
    ip, the same as above.
  - 203.0.113.88:40003 -> 10.79.0.2:80, the session's own ip is listed, so _dontSaveSPI still
    applies and it isn't saved.
"""
import os
import socket
import struct

MAC_CLIENT = bytes.fromhex('020000000001')
MAC_SERVER = bytes.fromhex('020000000002')
SERVER = '10.79.0.2'


def _csum(data):
    if len(data) % 2:
        data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return ~s & 0xffff


def _frame(src, dst, sport, dport, seq, ack, flags, payload=b''):
    """Ethernet, IPv4 and TCP, checksums filled in"""
    opts = struct.pack('>BBH', 2, 4, 1460) if flags & 0x02 else b''  # MSS on a SYN, like a real stack
    tcp = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, (5 + len(opts) // 4) << 4, flags, 8192, 0, 0) + opts + payload
    pseudo = socket.inet_aton(src) + socket.inet_aton(dst) + struct.pack('>BBH', 0, 6, len(tcp))
    tcp = tcp[:16] + struct.pack('>H', _csum(pseudo + tcp)) + tcp[18:]
    ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + len(tcp), 1, 0, 64, 6, 0,
                     socket.inet_aton(src), socket.inet_aton(dst))
    ip = ip[:10] + struct.pack('>H', _csum(ip)) + ip[12:]
    smac, dmac = (MAC_SERVER, MAC_CLIENT) if src == SERVER else (MAC_CLIENT, MAC_SERVER)
    return dmac + smac + struct.pack('>H', 0x0800) + ip + tcp


def _connection(client, sport, headers, iss=1000, irs=5000):
    """A whole HTTP exchange, handshake to close"""
    req = b'GET / HTTP/1.1\r\n' + headers + b'\r\n'
    rsp = b'HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok'
    c, s = iss, irs
    return [_frame(client, SERVER, sport, 80, c, 0, 0x02),
            _frame(SERVER, client, 80, sport, s, c + 1, 0x12),
            _frame(client, SERVER, sport, 80, c + 1, s + 1, 0x10),
            _frame(client, SERVER, sport, 80, c + 1, s + 1, 0x18, req),
            _frame(SERVER, client, 80, sport, s + 1, c + 1 + len(req), 0x18, rsp),
            _frame(client, SERVER, sport, 80, c + 1 + len(req), s + 1 + len(rsp), 0x11),
            _frame(SERVER, client, 80, sport, s + 1 + len(rsp), c + 2 + len(req), 0x11),
            _frame(client, SERVER, sport, 80, c + 2 + len(req), s + 2 + len(rsp), 0x10)]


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
    _write(os.path.join(pcapdir, 'claimed-ip_synthetic.pcap'),
           _connection('10.79.0.1', 40001, b'Host: claimed.example\r\nX-Forwarded-For: 203.0.113.99\r\n') +
           _connection('10.79.0.1', 40002, b'Host: 203.0.113.99\r\n') +
           _connection('203.0.113.88', 40003, b'Host: real.example\r\n'),
           1766100000)


if __name__ == '__main__':
    main()
