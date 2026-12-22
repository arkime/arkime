#!/usr/bin/env python3
# Copyright Andy Wick
#
# SPDX-License-Identifier: Apache-2.0
"""Regenerate tests/pcap/client-cert_synthetic.pcap in full.

Handshakes where the client sends a certificate too, the two certificates come
from pcap/ssl-selfsign.pcap. The server's CN is molochftw and the client's mo.

  52001 DTLS 1.2
  52002 DTLS 1.2, client Certificate in 3 handshake fragments
  52003 DTLS 1.2, capture starts at the ServerHello
  52004 TLS 1.2, client Certificate split over 2 records
  52005 TLS 1.2, client answers with an empty Certificate
  52006 TDS, the handshake is inside PRELOGIN packets
  52007 DTLS 1.2, the client sends a ServerHello before its ClientHello
  52008 TLS 1.2, capture starts at the ServerHello
  52009 TLS 1.2, the client sends a ServerHello before its ClientHello
  52010 TLS 1.2, the same without the TCP handshake
  52011 DTLS 1.2, client Certificate with alternative names
  52012 DTLS 1.2, 52007 with the ClientHello in 2 fragments sent out of order
  52013 TLS 1.2, 52008 with a server Certificate split over 2 records, the second starts with 0x01 like a ClientHello
  52014 SSLv2, the client sends a ServerHello with a certificate

Run from the tests directory:  python3 gen/gen_client-cert_synthetic.py
"""

import struct
import sys

TS_START = 1700300000

CLI, SRV = '10.1.0.1', '10.1.0.2'
CMAC, SMAC = bytes.fromhex('02dc00000001'), bytes.fromhex('02dc00000002')


def csum(data):
    if len(data) & 1:
        data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return (~s) & 0xffff


def frame(fromclient, proto, l4, csumoff):
    src, dst = (CLI, SRV) if fromclient else (SRV, CLI)
    smac, dmac = (CMAC, SMAC) if fromclient else (SMAC, CMAC)
    addrs = bytes(map(int, (src + '.' + dst).split('.')))
    ip = struct.pack('>BBHHHBBH', 0x45, 0, 20 + len(l4), 1, 0, 64, proto, 0) + addrs
    ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
    c = csum(addrs + struct.pack('>BBH', 0, proto, len(l4)) + l4)
    return dmac + smac + b'\x08\x00' + ip + l4[:csumoff] + struct.pack('>H', c) + l4[csumoff + 2:]


class Udp:
    def __init__(self, port, sport):
        self.port, self.sport, self.pkts = port, sport, []

    def send(self, fromclient, data):
        ports = (self.port, self.sport) if fromclient else (self.sport, self.port)
        self.pkts.append(frame(fromclient, 17, struct.pack('>HHHH', *ports, 8 + len(data), 0) + data, 6))


class Tcp:
    def __init__(self, port, sport, syn=True):
        self.port, self.sport, self.pkts, self.seq = port, sport, [], {True: 0x1000, False: 0x2000}
        if not syn:
            return
        self.send(True, b'', 0x02)
        self.send(False, b'', 0x12)
        self.send(True, b'', 0x10)

    def send(self, fromclient, data, flags=0x18):
        ports = (self.port, self.sport) if fromclient else (self.sport, self.port)
        ack = self.seq[not fromclient] if flags != 0x02 else 0
        hdr = struct.pack('>HHIIBBHHH', *ports, self.seq[fromclient], ack, 0x50, flags, 8192, 0, 0)
        self.pkts.append(frame(fromclient, 6, hdr + data, 16))
        self.seq[fromclient] += len(data) + (1 if flags & 0x02 else 0)


###############################################################################
def u24(n):
    return struct.pack('>I', n)[1:]


def tcp_payloads(pcap):
    """The TCP payloads of a pcap joined, so a message over several packets is in one piece"""
    with open('pcap/' + pcap + '.pcap', 'rb') as f:
        data = f.read()
    link = {0: 4, 1: 14}[struct.unpack('<I', data[20:24])[0]]
    out, pos = b'', 24
    while pos < len(data):
        caplen = struct.unpack('<I', data[pos + 8:pos + 12])[0]
        ip = data[pos + 16 + link:pos + 16 + caplen]
        ip = ip[:struct.unpack('>H', ip[2:4])[0]]
        tcp = ip[(ip[0] & 0xf) * 4:]
        out += tcp[(tcp[12] >> 4) * 4:]
        pos += 16 + caplen
    return out


def fixture_cert(prefix, pcap='ssl-selfsign'):
    """The first certificate of the Certificate message starting with prefix"""
    data = tcp_payloads(pcap)
    pos = data.index(bytes.fromhex(prefix))
    clen = int.from_bytes(data[pos + 7:pos + 10], 'big')
    return data[pos + 10:pos + 10 + clen]


SERVER_CERT = fixture_cert('0b00022500022200021f')
CLIENT_CERT = fixture_cert('0b00026000025d00025a')
ALT_CERT = fixture_cert('0b000ef2000eef000771', 'openssl-tls1')


def certificate(*certs):
    chain = b''.join(u24(len(c)) + c for c in certs)
    return u24(len(chain)) + chain


def client_hello(ver, cookie=b''):
    return struct.pack('>H', ver) + bytes(range(32)) + b'\0' + cookie + bytes.fromhex('0004c02f009c') + b'\x01\0'


def server_hello(ver):
    return struct.pack('>H', ver) + bytes(range(32, 64)) + b'\0' + bytes.fromhex('009c') + b'\0'


CERT_REQUEST = bytes.fromhex('0101000204010000')
KEY_EXCHANGE = b'\0\x80' + b'\x5a' * 128


def rec(payload, ctype=0x16):
    return struct.pack('>BHH', ctype, 0x0303, len(payload)) + payload


def hs(mtype, body):
    return bytes([mtype]) + u24(len(body)) + body


def drec(seq, payload, ctype=0x16, epoch=0):
    return struct.pack('>BHHHIH', ctype, 0xfefd, epoch, 0, seq, len(payload)) + payload


def dhs(mtype, mseq, body, off=0, end=None):
    frag = body[off:end]
    return bytes([mtype]) + u24(len(body)) + struct.pack('>H', mseq) + u24(off) + u24(len(frag)) + frag


###############################################################################
def dtls(port, fragments=1, hello=True, pose=False, split=False, cert=CLIENT_CERT):
    f = Udp(port, 4433)
    if pose:
        f.send(True, drec(0, dhs(2, 0, server_hello(0xfefd))))
    if split:
        f.send(True, drec(1, dhs(1, 0, client_hello(0xfefd, b'\0'), 20)))
        f.send(True, drec(2, dhs(1, 0, client_hello(0xfefd, b'\0'), 0, 20)))
    elif hello:
        f.send(True, drec(0, dhs(1, 0, client_hello(0xfefd, b'\0'))))
    f.send(False, drec(0, dhs(2, 0, server_hello(0xfefd))) + drec(1, dhs(11, 1, certificate(SERVER_CERT))) +
           drec(2, dhs(13, 2, CERT_REQUEST)) + drec(3, dhs(14, 3, b'')))
    body = certificate(cert)
    size = -(-len(body) // fragments)
    for i in range(fragments):
        f.send(True, drec(1 + i, dhs(11, 1, body, i * size, (i + 1) * size)))
    f.send(True, drec(8, dhs(16, 2, KEY_EXCHANGE)) + drec(9, b'\x01', 0x14) + drec(0, b'\xee' * 40, 0x16, 1))
    f.send(False, drec(4, b'\x01', 0x14) + drec(0, b'\xee' * 40, 0x16, 1))
    return f.pkts


SERVER_FLIGHT = rec(hs(2, server_hello(0x0303)) + hs(11, certificate(SERVER_CERT)) + hs(13, CERT_REQUEST) + hs(14, b''))
FINISH = rec(b'\x01', 0x14) + rec(b'\xee' * 40)


def tls(port, client_records, syn=True, hello=True, pose=False, server_records=(SERVER_FLIGHT,)):
    f = Tcp(port, 443, syn)
    if pose:
        f.send(True, rec(hs(2, server_hello(0x0303)) + hs(14, b'')))
    if hello:
        f.send(True, rec(hs(1, client_hello(0x0303))))
    for r in server_records:
        f.send(False, r)
    for r in client_records:
        f.send(True, r)
    f.send(True, FINISH)
    f.send(False, FINISH)
    return f.pkts


def tls_split():
    flight = hs(11, certificate(CLIENT_CERT)) + hs(16, KEY_EXCHANGE)
    return tls(52004, [rec(flight[:200]), rec(flight[200:])])


CLIENT_FLIGHT = [rec(hs(11, certificate(CLIENT_CERT)) + hs(16, KEY_EXCHANGE))]


def tls_empty():
    return tls(52005, [rec(hs(11, certificate()) + hs(16, KEY_EXCHANGE))])


def tls_server_split():
    cert = hs(11, certificate(SERVER_CERT, ALT_CERT))
    pos = cert.index(b'\x01', len(SERVER_CERT) + 200)
    return tls(52013, CLIENT_FLIGHT, syn=False, hello=False,
               server_records=[rec(hs(2, server_hello(0x0303))), rec(cert[:pos]), rec(cert[pos:]),
                               rec(hs(13, CERT_REQUEST) + hs(14, b''))])


def sslv2_server_hello():
    f = Tcp(52014, 443)
    body = struct.pack('>BBBHHHH', 4, 0, 1, 2, len(CLIENT_CERT), 3, 16) + CLIENT_CERT + b'\x01\0\x80' + bytes(range(16))
    f.send(True, struct.pack('>H', 0x8000 | len(body)) + body)
    return f.pkts


def tds_pkt(ptype, payload):
    return struct.pack('>BBHHBB', ptype, 1, 8 + len(payload), 0, 1, 0) + payload


def tds():
    # VERSION and ENCRYPTION on
    prelogin = bytes.fromhex('00000b00060100110001ff' '0f0010390000' '01')
    f = Tcp(52006, 1433)
    f.send(True, tds_pkt(0x12, prelogin))
    f.send(False, tds_pkt(0x04, prelogin))
    f.send(True, tds_pkt(0x12, rec(hs(1, client_hello(0x0303)))))
    f.send(False, tds_pkt(0x12, SERVER_FLIGHT))
    f.send(True, tds_pkt(0x12, rec(hs(11, certificate(CLIENT_CERT)) + hs(16, KEY_EXCHANGE)) + FINISH))
    f.send(False, tds_pkt(0x12, FINISH))
    return f.pkts


def main():
    outpath = sys.argv[1] if len(sys.argv) > 1 else 'pcap/client-cert_synthetic.pcap'
    out = struct.pack('<IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 65535, 1)
    flows = [dtls(52001), dtls(52002, fragments=3), dtls(52003, hello=False), tls_split(), tls_empty(), tds(),
             dtls(52007, pose=True), tls(52008, CLIENT_FLIGHT, syn=False, hello=False), tls(52009, CLIENT_FLIGHT, pose=True),
             tls(52010, CLIENT_FLIGHT, syn=False, pose=True), dtls(52011, cert=ALT_CERT),
             dtls(52012, pose=True, split=True), tls_server_split(), sslv2_server_hello()]
    for i, pkts in enumerate(flows):
        for j, p in enumerate(pkts):
            out += struct.pack('<IIII', TS_START + i, j * 1000, len(p), len(p)) + p
    with open(outpath, 'wb') as f:
        f.write(out)
    print('Created ' + outpath)


if __name__ == '__main__':
    main()
