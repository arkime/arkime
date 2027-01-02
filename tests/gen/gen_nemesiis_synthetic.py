#!/usr/bin/env python3
# Copyright Andy Wick
# SPDX-License-Identifier: Apache-2.0
#
# Writes tests/pcap/nemesiis_synthetic.pcap, requests with the shape of the NemesIIS (CVE-2026-142748)
# requests in https://slcyber.io/research/nemesiis-writeup against a made up IIS server, for
# capture/detections/samples/nemesiis.lua. Only the markers, the breakout carries a fixed
# text and no code, and the replies are invented.
#
# 10.9.91.1 -> 10.9.91.2:80, HTTP/1.1:
#   50200  the chain: cookieless token, curly quote and U+2028, padding, ... segments, the WinSxS
#          default.aspx and backslash dots in the query, answered 200 with a marker header
#   50201  the breakout alone at an existing page, double encoded full-width quote and U+2029, 500
#   50202  three chain requests for different WinSxS folders, NemesIIS user agent, 404 404 200
#   50203  near misses: quotes alone, a cookieless app, a separator before the quote, an old
#          ...\ traversal scan without the cookieless token or WinSxS
# 10.9.91.1 -> 192.0.2.80:80, not $internal:
#   50204  the breakout, only seen with nemesiisAllDirections=true
import struct
import sys

CLI_IP, SRV_IP, EXT_IP = '10.9.91.1', '10.9.91.2', '192.0.2.80'
CLI_MAC, SRV_MAC = bytes.fromhex('02aa00005b01'), bytes.fromhex('02aa00005b02')
TS_START = 1765100000.0

QUOTE, FW_QUOTE, LS, PS = '%E2%80%9C', '%EF%BC%82', '%E2%80%A8', '%E2%80%A9'
MARK = 'ARKIME-TEST-NOT-CODE'
COOKIELESS = '/(X(1)S(arkimetest))'
WINSXS = '/Windows/WinSxS/x86_netfx4-aspnet_webadmin_b03f5f7f11d50a3a_4.0.15920.100_none_test%d/default.aspx'


def csum(data):
    if len(data) & 1:
        data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return (~s) & 0xffff


def eth_ip_tcp(src, dst, smac, dmac, sport, dport, seq, ack, flags, payload=b''):
    opts = struct.pack('>BBH', 2, 4, 1460) if flags & 0x02 else b''
    tcplen = 20 + len(opts)
    ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + tcplen + len(payload), 1, 0, 64, 6, 0,
                     bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
    ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
    tcp = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, (tcplen // 4) << 4, flags, 65535, 0, 0) + opts
    pseudo = ip[12:20] + struct.pack('>BBH', 0, 6, tcplen + len(payload))
    tcp = tcp[:16] + struct.pack('>H', csum(pseudo + tcp + payload)) + tcp[18:]
    return dmac + smac + b'\x08\x00' + ip + tcp + payload


class Flow:
    def __init__(self, cport, start, srv=SRV_IP):
        self.cport, self.ts, self.srv, self.pkts = cport, start, srv, []
        self.cseq, self.sseq = 0x10000, 0x20000
        self.add(True, 0x02)
        self.cseq += 1
        self.add(False, 0x12)
        self.sseq += 1
        self.add(True, 0x10)

    def add(self, client, flags, payload=b''):
        if client:
            pkt = eth_ip_tcp(CLI_IP, self.srv, CLI_MAC, SRV_MAC, self.cport, 80, self.cseq, self.sseq, flags, payload)
            self.cseq += len(payload)
        else:
            pkt = eth_ip_tcp(self.srv, CLI_IP, SRV_MAC, CLI_MAC, 80, self.cport, self.sseq, self.cseq, flags, payload)
            self.sseq += len(payload)
        self.pkts.append((self.ts, pkt))
        self.ts += 0.001

    def get(self, target, status, headers=(), ua='Mozilla/5.0'):
        req = 'GET %s HTTP/1.1\r\nHost: iis.example\r\nUser-Agent: %s\r\n\r\n' % (target, ua)
        self.add(True, 0x18, req.encode())
        self.add(False, 0x10)
        reason = {200: 'OK', 404: 'Not Found', 500: 'Internal Server Error'}[status]
        res = 'HTTP/1.1 %d %s\r\nServer: Microsoft-IIS/10.0\r\nX-AspNet-Version: 4.0.30319\r\nX-Powered-By: ASP.NET\r\n' % (status, reason)
        res += ''.join('%s: %s\r\n' % h for h in headers) + 'Content-Length: 0\r\n\r\n'
        self.add(False, 0x18, res.encode())
        self.add(True, 0x10)

    def close(self):
        self.add(True, 0x11)
        self.cseq += 1
        self.add(False, 0x11)
        self.sseq += 1
        self.add(True, 0x10)
        return self.pkts


def chain(n, breakout):
    return COOKIELESS + ('/' + QUOTE + 'x' + LS + MARK + LS + '%23' if breakout else '') + \
        '/' + 'a' * 240 + '/.../...' + WINSXS % n + '/b/..?%5C..%5C..%5Cc'


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else 'nemesiis_synthetic.pcap'
    pkts = []

    f = Flow(50200, TS_START)
    f.get(chain(1, True), 200, [('X-Marker', 'arkime-test')])
    pkts += f.close()

    f = Flow(50201, TS_START + 1)
    double = FW_QUOTE.replace('%', '%25') + 'x' + PS.replace('%', '%25') + MARK
    f.get('/app/report.aspx/' + double, 500)
    pkts += f.close()

    f = Flow(50202, TS_START + 2)
    for n, status in ((2, 404), (3, 404), (4, 200)):
        f.get(chain(n, False), status, ua='Mozilla/5.0 (NemesIIS)')
    pkts += f.close()

    f = Flow(50203, TS_START + 3)
    f.get('/blog/' + QUOTE + 'hello%E2%80%9D', 200)
    f.get('/(S(abc123xyz))/default.aspx', 200)
    f.get('/notes/a' + LS + 'b' + QUOTE, 404)
    f.get('/scripts/...%5C.%5C...%5C.%5Cwinnt%5Csystem32%5Cipconfig.exe', 404)
    pkts += f.close()

    f = Flow(50204, TS_START + 4, EXT_IP)
    f.get('/app/report.aspx/' + QUOTE + 'x' + LS + MARK, 500)
    pkts += f.close()

    with open(out, 'wb') as fp:
        fp.write(struct.pack('<IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 65535, 1))
        for ts, pkt in pkts:
            fp.write(struct.pack('<IIII', int(ts), int(round((ts % 1) * 1e6)), len(pkt), len(pkt)) + pkt)


if __name__ == '__main__':
    main()
