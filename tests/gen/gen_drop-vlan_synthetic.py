#!/usr/bin/env python3
"""Generate the pcaps for tests/drops.t, the drop rules when sessions are told apart by vlan.

pcap/drop-vlan-1_synthetic.pcap
  - 10.78.0.1:40001 -> 10.78.0.2:80 on vlan 100, an HTTP request and its reply. The test's
    rule drops this session, or its server, for vlan 100 only.

pcap/drop-vlan-2_synthetic.pcap, read after the first so the drops are in place
  - the same connection on vlan 100 again, which the drop matches
  - the same connection on vlan 200, which it doesn't when sessionIdTracking is vlan
  - 10.78.0.1:40002 -> 10.78.0.2:80 on vlan 100, a new connection to the same server
"""
import os
import socket
import struct

MAC_CLIENT = bytes.fromhex('020000000001')
MAC_SERVER = bytes.fromhex('020000000002')
CLIENT, SERVER = '10.78.0.1', '10.78.0.2'


def _csum(data):
    if len(data) % 2:
        data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return ~s & 0xffff


def _frame(vlan, src, dst, sport, dport, seq, ack, flags, payload=b''):
    """Ethernet with a vlan tag, IPv4 and TCP, checksums filled in"""
    opts = struct.pack('>BBH', 2, 4, 1460) if flags & 0x02 else b''  # MSS on a SYN, like a real stack
    tcp = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, (5 + len(opts) // 4) << 4, flags, 8192, 0, 0) + opts + payload
    pseudo = socket.inet_aton(src) + socket.inet_aton(dst) + struct.pack('>BBH', 0, 6, len(tcp))
    tcp = tcp[:16] + struct.pack('>H', _csum(pseudo + tcp)) + tcp[18:]
    ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + len(tcp), 1, 0, 64, 6, 0,
                     socket.inet_aton(src), socket.inet_aton(dst))
    ip = ip[:10] + struct.pack('>H', _csum(ip)) + ip[12:]
    smac, dmac = (MAC_CLIENT, MAC_SERVER) if src == CLIENT else (MAC_SERVER, MAC_CLIENT)
    return dmac + smac + struct.pack('>HH', 0x8100, vlan) + struct.pack('>H', 0x0800) + ip + tcp


def _connection(vlan, sport, iss=1000, irs=5000):
    """A whole HTTP exchange, handshake to close"""
    req = b'GET / HTTP/1.1\r\nHost: drop.example\r\n\r\n'
    rsp = b'HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok'
    c, s = iss, irs
    pkts = [_frame(vlan, CLIENT, SERVER, sport, 80, c, 0, 0x02),
            _frame(vlan, SERVER, CLIENT, 80, sport, s, c + 1, 0x12),
            _frame(vlan, CLIENT, SERVER, sport, 80, c + 1, s + 1, 0x10),
            _frame(vlan, CLIENT, SERVER, sport, 80, c + 1, s + 1, 0x18, req),
            _frame(vlan, SERVER, CLIENT, 80, sport, s + 1, c + 1 + len(req), 0x18, rsp),
            _frame(vlan, CLIENT, SERVER, sport, 80, c + 1 + len(req), s + 1 + len(rsp), 0x11),
            _frame(vlan, SERVER, CLIENT, 80, sport, s + 1 + len(rsp), c + 2 + len(req), 0x11),
            _frame(vlan, CLIENT, SERVER, sport, 80, c + 2 + len(req), s + 2 + len(rsp), 0x10)]
    return pkts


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
    _write(os.path.join(pcapdir, 'drop-vlan-1_synthetic.pcap'), _connection(100, 40001), 1766000000)
    _write(os.path.join(pcapdir, 'drop-vlan-2_synthetic.pcap'),
           _connection(100, 40001, 2000, 6000) + _connection(200, 40001, 3000, 7000) + _connection(100, 40002, 4000, 8000),
           1766000010)


if __name__ == '__main__':
    main()
