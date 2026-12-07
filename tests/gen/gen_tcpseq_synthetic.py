#!/usr/bin/env python3
"""Regenerate tests/pcap/tcpseq_synthetic.pcap in full.

Layout:
  - LEGACY blob: all 39 packets (predate generator code; add new
    sessions as section functions below)
  - out_of_window_rst_syn (12 packets)
  - rst_loss_direction (4 sessions, 58 packets)
  - no_syn (4 sessions, 49 packets)

Run from the tests directory:  python3 gen/gen_tcpseq_synthetic.py
Each section function below documents the session(s) it generates.
"""

import struct
import sys

# Packets accumulated before per-session generator code existed
# (zlib-compressed pcap prefix, including the 24-byte global header)
# Packets that predate the per-session generator code. They were a base64
# zlib blob, converted to hex by gen/pcap2py.py so each one can be edited.
LEGACY_LINKTYPE = 1
LEGACY_SNAPLEN = 262144


def rec(sec, usec, data, origlen=None):
    """One pcap record. origlen differs from len(data) only when the
    packet was captured truncated."""
    return (struct.pack("<IIII", sec, usec, len(data),
                        len(data) if origlen is None else origlen) + data)


def legacy_01_tcp_0_0_3_0_0_30_0_0_0_0():
    """TCP 30.0.0.0:0 <-> 0.0.3.0:0, 2 packets"""
    return [
        rec(1748736000, 40000, bytes.fromhex(
            "0001ff0000f7a7000100100008004c2e004c00000000000600001e0000000000030000000000000000003a4c4c4c4c4c"
            "4c4c44df6300000000000000000000000000ff00008000266a635c0200010000009a30010000003a2fffff"
        )),
        rec(1748736000, 41000, bytes.fromhex(
            "0001ff0000f7a7000100100008004c2e004c00000000000600001e0000000000030000000000000000003a4c4c4c4c4c"
            "4c4c44df63000000000000000000000000000e00000000266a635c30000000019a0200010000283a2fffff"
        )),
    ]


def legacy_02_tcp_10_0_0_1_40001_10_0_0_2_8000():
    """TCP 10.0.0.1:40001 <-> 10.0.0.2:8000, 7 packets"""
    return [
        rec(1748736000, 0, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002800010000400666cd0a0000010a0000029c411f40000003e8000000005002"
            "2000bc760000"
        )),
        rec(1748736000, 1000, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002800010000400666cd0a0000020a0000011f409c41000007d0000003e95012"
            "2000b4950000"
        )),
        rec(1748736000, 2000, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002800010000400666cd0a0000010a0000029c411f40000003e9000007d15010"
            "2000b4960000"
        )),
        rec(1748736000, 3000, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002c00010000400666c90a0000010a0000029c411f40000003e9000007d15018"
            "20003208000041414141"
        )),
        rec(1748736000, 4000, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002800010000400666cd0a0000020a0000011f409c41000007d1000003ed5010"
            "2000b4920000"
        )),
        rec(1748736000, 5000, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002c00010000400666c90a0000010a0000029c411f40000003ed000007d15018"
            "20003002000042424242"
        )),
        rec(1748736000, 6000, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002800010000400666cd0a0000020a0000011f409c41000007d1000003f15010"
            "2000b48e0000"
        )),
    ]


def legacy_03_tcp_10_0_0_3_40002_10_0_0_4_8001():
    """TCP 10.0.0.3:40002 <-> 10.0.0.4:8001, 6 packets"""
    return [
        rec(1748736000, 6999, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002800010000400666c90a0000030a0000049c421f4100000bb8000000005002"
            "2000b4a00000"
        )),
        rec(1748736000, 7999, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002800010000400666c90a0000040a0000031f419c4200000fa000000bb95012"
            "2000a4ef0000"
        )),
        rec(1748736000, 8999, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002800010000400666c90a0000030a0000049c421f4100000bb900000fa15010"
            "2000a4f00000"
        )),
        rec(1748736000, 9999, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002c00010000400666c50a0000030a0000049c421f4100000bbd00000fa15018"
            "2000f22d000059595959"
        )),
        rec(1748736000, 10999, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002c00010000400666c50a0000030a0000049c421f4100000bb900000fa15018"
            "2000f433000058585858"
        )),
        rec(1748736000, 11999, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002800010000400666c90a0000040a0000031f419c4200000fa100000bc15010"
            "2000a4e80000"
        )),
    ]


def legacy_04_tcp_10_0_0_5_40003_10_0_0_6_8002():
    """TCP 10.0.0.5:40003 <-> 10.0.0.6:8002, 6 packets"""
    return [
        rec(1748736000, 12999, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002800010000400666c50a0000050a0000069c431f4200001388000000005002"
            "2000acca0000"
        )),
        rec(1748736000, 13999, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002800010000400666c50a0000060a0000051f429c4300001770000013895012"
            "200095490000"
        )),
        rec(1748736000, 14999, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002800010000400666c50a0000050a0000069c431f4200001389000017715010"
            "2000954a0000"
        )),
        rec(1748736000, 15999, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002c00010000400666c10a0000050a0000069c431f4200001389000017715018"
            "2000e08900005a5a5a5a"
        )),
        rec(1748736000, 16999, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002c00010000400666c10a0000050a0000069c431f4200001389000017715018"
            "2000e08900005a5a5a5a"
        )),
        rec(1748736000, 17999, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002800010000400666c50a0000060a0000051f429c43000017710000138d5010"
            "200095460000"
        )),
    ]


def legacy_05_tcp_10_0_0_7_40004_10_0_0_8_8003():
    """TCP 10.0.0.7:40004 <-> 10.0.0.8:8003, 11 packets"""
    return [
        rec(1748736000, 18999, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002800010000400666c10a0000070a0000089c441f43ffffffe0000000005002"
            "2000c06b0000"
        )),
        rec(1748736000, 19999, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002800010000400666c10a0000080a0000071f439c4400000010ffffffe15012"
            "2000c04a0000"
        )),
        rec(1748736000, 20998, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002800010000400666c10a0000070a0000089c441f43ffffffe1000000115010"
            "2000c04b0000"
        )),
        rec(1748736000, 21998, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500003000010000400666b90a0000070a0000089c441f43ffffffe1000000115018"
            "2000bb3600004141414141414141"
        )),
        rec(1748736000, 22998, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002800010000400666c10a0000080a0000071f439c4400000011ffffffe95010"
            "2000c0430000"
        )),
        rec(1748736000, 23998, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500003000010000400666b90a0000070a0000089c441f43ffffffe9000000115018"
            "2000b72a00004242424242424242"
        )),
        rec(1748736000, 24998, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002800010000400666c10a0000080a0000071f439c4400000011fffffff15010"
            "2000c03b0000"
        )),
        rec(1748736000, 25998, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500003800010000400666b10a0000070a0000089c441f43fffffff1000000115018"
            "20002589000043434343434343436363636363636363"
        )),
        rec(1748736000, 26998, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002800010000400666c10a0000080a0000071f439c4400000011000000015010"
            "2000c02c0000"
        )),
        rec(1748736000, 27998, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500003000010000400666b90a0000070a0000089c441f4300000001000000115018"
            "2000af0b00004444444444444444"
        )),
        rec(1748736000, 28998, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002800010000400666c10a0000080a0000071f439c4400000011000000095010"
            "2000c0240000"
        )),
    ]


def legacy_06_tcp_10_0_0_10_8004_10_0_0_9_40005():
    """TCP 10.0.0.9:40005 <-> 10.0.0.10:8004, 7 packets"""
    return [
        rec(1748736000, 29998, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002800010000400666bd0a0000090a00000a9c451f44fffffff0000000005002"
            "2000c0550000"
        )),
        rec(1748736000, 30998, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002800010000400666bd0a00000a0a0000091f449c4500000100fffffff15012"
            "2000bf440000"
        )),
        rec(1748736000, 31998, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002800010000400666bd0a0000090a00000a9c451f44fffffff1000001015010"
            "2000bf450000"
        )),
        rec(1748736000, 32998, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500003000010000400666b50a0000090a00000a9c451f44fffffff1000001015018"
            "2000fa7000003131313131313131"
        )),
        rec(1748736000, 33998, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500003000010000400666b50a0000090a00000a9c451f4400000001000001015018"
            "2000f25900003333333333333333"
        )),
        rec(1748736000, 34997, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500003000010000400666b50a0000090a00000a9c451f44fffffff9000001015018"
            "2000f66400003232323232323232"
        )),
        rec(1748736000, 35997, bytes.fromhex(
            "942a6fee8c826a70c5aff1f908004500002800010000400666bd0a00000a0a0000091f449c4500000101000000095010"
            "2000bf2e0000"
        )),
    ]


LEGACY_SECTIONS = [
    legacy_01_tcp_0_0_3_0_0_30_0_0_0_0,
    legacy_02_tcp_10_0_0_1_40001_10_0_0_2_8000,
    legacy_03_tcp_10_0_0_3_40002_10_0_0_4_8001,
    legacy_04_tcp_10_0_0_5_40003_10_0_0_6_8002,
    legacy_05_tcp_10_0_0_7_40004_10_0_0_8_8003,
    legacy_06_tcp_10_0_0_10_8004_10_0_0_9_40005,
]


def legacy():
    """The old LEGACY blob, byte for byte"""
    out = struct.pack("<IHHiIII", 0xa1b2c3d4, 2, 4, 0, 0, LEGACY_SNAPLEN, LEGACY_LINKTYPE)
    for section in LEGACY_SECTIONS:
        for record in section():
            out += record
    return out




def sec_out_of_window_rst_syn():
    # Session 10.9.34.1:49960 -> 10.9.34.2:80 (Ethernet linktype):
    #   After GET /before-rst, a spoofed server RST far outside the window and
    #   a spoofed client SYN with a new ISN arrive, then the real client sends
    #   GET /after-rst on the original sequence. Expect one session with both
    #   urls, not a split.
    TS_START = 1748736100.0
    CLI, SRV = '10.9.34.1', '10.9.34.2'
    CMAC = bytes.fromhex('02aa00002201')
    SMAC = bytes.fromhex('02aa00002202')

    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff

    def eth_ip_tcp(src, dst, smac, dmac, sport, dport, seq, ack, flags, payload=b''):
        iplen = 20 + 20 + len(payload)
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 1, 0, 64, 6, 0,
                         bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        tcp = struct.pack('>HHIIBBHHH', sport, dport, seq & 0xffffffff, ack & 0xffffffff, 0x50, flags, 8192, 0, 0)
        pseudo = ip[12:20] + struct.pack('>BBH', 0, 6, 20 + len(payload))
        tcp = tcp[:16] + struct.pack('>H', csum(pseudo + tcp + payload)) + tcp[18:]
        return dmac + smac + b'\x08\x00' + ip + tcp + payload

    def build():
        pkts = []
        cseq, sseq = 0x10000, 0x20000
        c = lambda flags, seq, ack, p=b'': pkts.append(eth_ip_tcp(CLI, SRV, CMAC, SMAC, 49960, 80, seq, ack, flags, p))
        s = lambda flags, seq, ack, p=b'': pkts.append(eth_ip_tcp(SRV, CLI, SMAC, CMAC, 80, 49960, seq, ack, flags, p))

        c(0x02, cseq, 0); cseq += 1
        s(0x12, sseq, cseq); sseq += 1
        c(0x10, cseq, sseq)
        req1 = b'GET /before-rst HTTP/1.1\r\nHost: tcpsplit.example\r\n\r\n'
        c(0x18, cseq, sseq, req1); cseq += len(req1)
        resp = b'HTTP/1.1 204 No Content\r\n\r\n'
        s(0x18, sseq, cseq, resp); sseq += len(resp)

        s(0x04, sseq + 0x40000000, 0)       # spoofed RST, out of window
        c(0x02, 0x55550000, 0)              # spoofed SYN, new ISN

        req2 = b'GET /after-rst HTTP/1.1\r\nHost: tcpsplit.example\r\n\r\n'
        c(0x18, cseq, sseq, req2); cseq += len(req2)
        s(0x18, sseq, cseq, resp); sseq += len(resp)
        c(0x11, cseq, sseq); cseq += 1
        s(0x11, sseq, cseq); sseq += 1
        c(0x10, cseq, sseq)

        out = b''
        ts = TS_START
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05
        return out
    return build()


def sec_rst_loss_direction():
    # Only loss in the RST's own direction lets an out of window RST count as a close.
    # Each session: GET /before-rst, a loss marker, an out of window client RST and a
    # client SYN with a new ISN, then either a new connection or the old one continuing.
    #   10.9.47.1:49961 client segments past a gap arrive out of order (the RST's direction):
    #                   split, second session has GET /new-conn
    #   10.9.48.1:49962 server segments past a gap arrive out of order (other direction):
    #                   no split, GET /after-rst kept
    #   10.9.49.1:49963 server acks unseen client bytes (loss in the RST's direction): split
    #   10.9.50.1:49964 client acks unseen server bytes (other direction): no split
    TS_START = 1748736200.0
    CMAC = bytes.fromhex('02aa00002401')
    SMAC = bytes.fromhex('02aa00002402')

    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff

    def eth_ip_tcp(src, dst, smac, dmac, sport, dport, seq, ack, flags, payload=b''):
        iplen = 20 + 20 + len(payload)
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 1, 0, 64, 6, 0,
                         bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        tcp = struct.pack('>HHIIBBHHH', sport, dport, seq & 0xffffffff, ack & 0xffffffff, 0x50, flags, 8192, 0, 0)
        pseudo = ip[12:20] + struct.pack('>BBH', 0, 6, 20 + len(payload))
        tcp = tcp[:16] + struct.pack('>H', csum(pseudo + tcp + payload)) + tcp[18:]
        return dmac + smac + b'\x08\x00' + ip + tcp + payload

    def session(n, port, loss, split):
        cli, srv = '10.9.%d.1' % n, '10.9.%d.2' % n
        pkts = []
        c = lambda flags, seq, ack, p=b'': pkts.append(eth_ip_tcp(cli, srv, CMAC, SMAC, port, 80, seq, ack, flags, p))
        s = lambda flags, seq, ack, p=b'': pkts.append(eth_ip_tcp(srv, cli, SMAC, CMAC, 80, port, seq, ack, flags, p))
        req = lambda path: b'GET /%s HTTP/1.1\r\nHost: rstdir.example\r\n\r\n' % path
        resp = b'HTTP/1.1 204 No Content\r\n\r\n'

        cseq, sseq = 0x30000, 0x40000
        c(0x02, cseq, 0); cseq += 1
        s(0x12, sseq, cseq); sseq += 1
        c(0x10, cseq, sseq)
        c(0x18, cseq, sseq, req(b'before-rst')); cseq += len(req(b'before-rst'))
        s(0x18, sseq, cseq, resp); sseq += len(resp)

        if loss == 'client-gap':
            c(0x18, cseq + 2000, sseq, b'second-after-gap')
            c(0x18, cseq + 1000, sseq, b'first-after-gap')
        elif loss == 'server-gap':
            s(0x18, sseq + 2000, cseq, b'second-after-gap')
            s(0x18, sseq + 1000, cseq, b'first-after-gap')
        elif loss == 'server-acks-unseen':
            s(0x10, sseq, cseq + 5000)
        elif loss == 'client-acks-unseen':
            c(0x10, cseq, sseq + 5000)

        c(0x04, cseq + 0x40000000, 0)       # out of window client RST
        nseq = 0x77770000
        c(0x02, nseq, 0)                    # client SYN, new ISN

        if split:
            nsseq = 0x88880000
            nseq += 1
            s(0x12, nsseq, nseq); nsseq += 1
            c(0x10, nseq, nsseq)
            c(0x18, nseq, nsseq, req(b'new-conn')); nseq += len(req(b'new-conn'))
            s(0x18, nsseq, nseq, resp); nsseq += len(resp)
            c(0x11, nseq, nsseq); nseq += 1
            s(0x11, nsseq, nseq); nsseq += 1
            c(0x10, nseq, nsseq)
        else:
            c(0x18, cseq, sseq, req(b'after-rst')); cseq += len(req(b'after-rst'))
            s(0x18, sseq, cseq, resp); sseq += len(resp)
            c(0x11, cseq, sseq); cseq += 1
            s(0x11, sseq, cseq); sseq += 1
            c(0x10, cseq, sseq)
        return pkts

    pkts = session(47, 49961, 'client-gap', True)
    pkts += session(48, 49962, 'server-gap', False)
    pkts += session(49, 49963, 'server-acks-unseen', True)
    pkts += session(50, 49964, 'client-acks-unseen', False)

    out = b''
    ts = TS_START
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05
    return out


def sec_no_syn():
    # Sessions that never show a clean handshake, all GET / with a unique Host:
    #   10.9.51.1:49965 request arrives before the SYN, then the handshake: request parsed
    #   10.9.52.1:49966 no handshake, request then response: both parsed
    #   10.9.53.1:49967 no handshake, 40 client segments, past the no syn queue limit: parsed
    #   10.9.54.1:49968 no handshake, a gap after the request: only the request parsed
    TS_START = 1748736300.0
    CMAC = bytes.fromhex('02aa00002501')
    SMAC = bytes.fromhex('02aa00002502')

    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff

    def eth_ip_tcp(src, dst, smac, dmac, sport, dport, seq, ack, flags, payload=b''):
        iplen = 20 + 20 + len(payload)
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 1, 0, 64, 6, 0,
                         bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        tcp = struct.pack('>HHIIBBHHH', sport, dport, seq & 0xffffffff, ack & 0xffffffff, 0x50, flags, 8192, 0, 0)
        pseudo = ip[12:20] + struct.pack('>BBH', 0, 6, 20 + len(payload))
        tcp = tcp[:16] + struct.pack('>H', csum(pseudo + tcp + payload)) + tcp[18:]
        return dmac + smac + b'\x08\x00' + ip + tcp + payload

    def req(host):
        return b'GET / HTTP/1.1\r\nHost: ' + host + b'.nosyn.test\r\nUser-Agent: nosyn-test\r\n\r\n'

    resp = b'HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok'

    def session(n, port, kind):
        cli, srv = '10.9.%d.1' % n, '10.9.%d.2' % n
        pkts = []
        c = lambda flags, seq, ack, p=b'': pkts.append(eth_ip_tcp(cli, srv, CMAC, SMAC, port, 80, seq, ack, flags, p))
        s = lambda flags, seq, ack, p=b'': pkts.append(eth_ip_tcp(srv, cli, SMAC, CMAC, 80, port, seq, ack, flags, p))
        cseq, sseq = 0x30000 + n, 0x40000 + n
        r = req(kind.encode())

        if kind == 'late-syn':
            c(0x18, cseq + 1, sseq + 1, r)
            c(0x02, cseq, 0)
            s(0x12, sseq, cseq + 1)
            c(0x10, cseq + 1, sseq + 1)
            s(0x18, sseq + 1, cseq + 1 + len(r), resp)
        elif kind == 'midstream':
            c(0x18, cseq, sseq, r)
            s(0x18, sseq, cseq + len(r), resp)
        elif kind == 'limit':
            c(0x18, cseq, sseq, r)
            cseq += len(r)
            for _ in range(39):
                c(0x10, cseq, sseq, b'x' * 100)
                cseq += 100
        elif kind == 'gap':
            c(0x18, cseq, sseq, r)
            c(0x18, cseq + len(r) + 500, sseq, b'y' * 100)
        return pkts

    pkts = session(51, 49965, 'late-syn')
    pkts += session(52, 49966, 'midstream')
    pkts += session(53, 49967, 'limit')
    pkts += session(54, 49968, 'gap')

    out = b''
    ts = TS_START
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05
    return out


def _max_ts(blob):
    # Latest timestamp among the pcap records in blob (header already stripped for sections)
    pos = 24 if blob[:4] in (b'\xd4\xc3\xb2\xa1', b'\xa1\xb2\xc3\xd4') else 0
    best = 0.0
    while pos + 16 <= len(blob):
        sec, usec, caplen, _ = struct.unpack('<IIII', blob[pos:pos + 16])
        best = max(best, sec + usec / 1e6)
        pos += 16 + caplen
    return best


def _after(blob, tmax):
    # Shift a section's records so they start after tmax, keeping their relative spacing.
    # Sections were written with independent clocks; without this the file runs backwards in
    # time and tools that expire sessions on the capture clock (Zeek, Arkime) tear every
    # session apart packet by packet.
    recs = []
    pos = 0
    while pos + 16 <= len(blob):
        sec, usec, caplen, wirelen = struct.unpack('<IIII', blob[pos:pos + 16])
        recs.append([sec, usec, blob[pos + 16:pos + 16 + caplen], wirelen])
        pos += 16 + caplen
    if not recs:
        return blob, tmax
    lowest = min(r[0] + r[1] / 1e6 for r in recs)
    shift = int(tmax) + 1 - int(lowest) if lowest <= tmax else 0
    out = b''
    for sec, usec, pkt, wirelen in recs:
        out += struct.pack('<IIII', sec + shift, usec, len(pkt), wirelen) + pkt
        tmax = max(tmax, sec + shift + usec / 1e6)
    return out, tmax


def main():
    outpath = sys.argv[1] if len(sys.argv) > 1 else 'pcap/tcpseq_synthetic.pcap'
    out = legacy()
    tmax = _max_ts(legacy())
    for blob in [
        sec_out_of_window_rst_syn(),
        sec_rst_loss_direction(),
        sec_no_syn(),
    ]:
        blob, tmax = _after(blob, tmax)
        out += blob
    with open(outpath, 'wb') as f:
        f.write(out)
    print('Created ' + outpath)


if __name__ == '__main__':
    main()
