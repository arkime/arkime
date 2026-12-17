#!/usr/bin/env python3
"""Regenerate tests/pcap/synchrophasor_synthetic.pcap in full.

Layout:
  - LEGACY blob: all 34 packets (predate generator code; add new
    sessions as section functions below)

Run from the tests directory:  python3 gen/gen_synchrophasor_synthetic.py
Each section function below documents the session(s) it generates.
"""

import struct
import sys

# Packets accumulated before per-session generator code existed
# (zlib-compressed pcap prefix, including the 24-byte global header)
# Packets that predate the per-session generator code. They were a base64
# zlib blob, converted to hex by gen/pcap2py.py so each one can be edited.
LEGACY_LINKTYPE = 1
LEGACY_SNAPLEN = 65535


def rec(sec, usec, data, origlen=None):
    """One pcap record. origlen differs from len(data) only when the
    packet was captured truncated."""
    return (struct.pack("<IIII", sec, usec, len(data),
                        len(data) if origlen is None else origlen) + data)


def legacy_01_tcp_10_0_0_1_50000_10_0_0_2_4712():
    """TCP 10.0.0.1:50000 <-> 10.0.0.2:4712, 11 packets"""
    return [
        rec(1700000000, 0, bytes.fromhex(
            "aabbcc000002aabbcc00000108004500002800010000400666cd0a0000010a000002c3501268000003e8000000005002"
            "2000a23f0000"
        )),
        rec(1700000001, 0, bytes.fromhex(
            "aabbcc000001aabbcc00000208004500002800010000400666cd0a0000020a0000011268c350000007d0000003e95012"
            "20009a5e0000"
        )),
        rec(1700000002, 0, bytes.fromhex(
            "aabbcc000002aabbcc00000108004500002800010000400666cd0a0000010a000002c3501268000003e9000007d15010"
            "20009a5f0000"
        )),
        rec(1700000003, 0, bytes.fromhex(
            "aabbcc000002aabbcc00000108004500003a00010000400666bb0a0000010a000002c3501268000003e9000007d15018"
            "2000a09f0000aa41001200646553f103000000000005f891"
        )),
        rec(1700000004, 0, bytes.fromhex(
            "aabbcc000001aabbcc00000208004500020c00010000400664e90a0000020a0000011268c350000007d1000003fb5018"
            "2000d6750000aa3101e400646553f10400000000000f4240000253746174696f6e416c706861202020200064000f0003"
            "00010001506861736f7231202020202020202020506861736f7232202020202020202020506861736f72332020202020"
            "20202020416e616c6f673120202020202020202044696731202020202020202020202020446967322020202020202020"
            "202020204469673320202020202020202020202044696734202020202020202020202020446967352020202020202020"
            "202020204469673620202020202020202020202044696737202020202020202020202020446967382020202020202020"
            "202020204469673920202020202020202020202044696731302020202020202020202020446967313120202020202020"
            "202020204469673132202020202020202020202044696731332020202020202020202020446967313420202020202020"
            "202020204469673135202020202020202020202044696731362020202020202020202020000000010000000100000001"
            "00000001ffffffff0000000153746174696f6e4265746120202020200065000f000200010000506861736f7231202020"
            "202020202020506861736f7232202020202020202020416e616c6f673120202020202020202000000001000000010000"
            "000100000001001e514c"
        )),
        rec(1700000005, 0, bytes.fromhex(
            "aabbcc000002aabbcc00000108004500003a00010000400666bb0a0000010a000002c3501268000003fb000009b55018"
            "20006de90000aa41001200646553f1050000000000022953"
        )),
        rec(1700000006, 0, bytes.fromhex(
            "aabbcc000001aabbcc00000208004500007e00010000400666770a0000020a0000011268c350000009b50000040d5018"
            "2000a4690000aa01005600646553f10600000000000042f100000000000042f300003dcccccd42f500003e4ccccd4270"
            "0000000000003f8000000000000042f100000000000042f300003dcccccd42700000000000003f8000007f8c"
        )),
        rec(1700000007, 0, bytes.fromhex(
            "aabbcc000001aabbcc00000208004500007e00010000400666770a0000020a0000011268c35000000a0b0000040d5018"
            "20009c070000aa01005600646553f10700008235000042f100000000000042f300003dcccccd42f500003e4ccccd4270"
            "0000000000003f8000000000000042f100000000000042f300003dcccccd42700000000000003f8000000562"
        )),
        rec(1700000008, 0, bytes.fromhex(
            "aabbcc000001aabbcc00000208004500007e00010000400666770a0000020a0000011268c35000000a610000040d5018"
            "20007f000000aa01005600646553f1080001046a000042f100000000000042f300003dcccccd42f500003e4ccccd4270"
            "0000000000003f8000000000000042f100000000000042f300003dcccccd42700000000000003f8000009fdc"
        )),
        rec(1700000009, 0, bytes.fromhex(
            "aabbcc000001aabbcc000002080045000058000100004006669d0a0000020a0000011268c35000000ab70000040d5018"
            "2000584a0000aa11003000646553f109000000005465737420504d552053746174696f6e20416c7068612f4265746120"
            "76312e300079"
        )),
        rec(1700000010, 0, bytes.fromhex(
            "aabbcc000002aabbcc00000108004500003a00010000400666bb0a0000010a000002c35012680000040d00000ae75018"
            "2000021b0000aa41001200646553f10a00000000000193d9"
        )),
    ]


def legacy_02_tcp_10_0_1_1_51000_10_0_1_2_4712():
    """TCP 10.0.1.1:51000 <-> 10.0.1.2:4712, 7 packets"""
    return [
        rec(1700000011, 0, bytes.fromhex(
            "aabbcc000102aabbcc00010108004500002800010000400664cd0a0001010a000102c738126800000bb8000000005002"
            "200094870000"
        )),
        rec(1700000012, 0, bytes.fromhex(
            "aabbcc000101aabbcc00010208004500002800010000400664cd0a0001020a0001011268c73800000fa000000bb95012"
            "200084d60000"
        )),
        rec(1700000013, 0, bytes.fromhex(
            "aabbcc000102aabbcc00010108004500002800010000400664cd0a0001010a000102c738126800000bb900000fa15010"
            "200084d70000"
        )),
        rec(1700000014, 0, bytes.fromhex(
            "aabbcc000102aabbcc00010108004500003a00010000400664bb0a0001010a000102c738126800000bb900000fa15018"
            "2000e0f70000aa41001200c86553f10e000000000003a244"
        )),
        rec(1700000015, 0, bytes.fromhex(
            "aabbcc000101aabbcc0001020800450000ae00010000400664470a0001020a0001011268c73800000fa100000bcb5018"
            "20000c2c0000aa21008600c86553f10f00000000000f4240000147616d6d61504d55202020202020202000c8000f0002"
            "000200005068312020202020202020202020202050683220202020202020202020202020416e31202020202020202020"
            "20202020416e322020202020202020202020202000000001000000010000000100000001000000010078616a"
        )),
        rec(1700000016, 0, bytes.fromhex(
            "aabbcc000101aabbcc00010208004500005a000100004006649b0a0001020a0001011268c7380000102700000bcb5018"
            "20007ef30000aa01003200c86553f11000000000000042f100000000000042f300003dcccccd42700000000000003f80"
            "00003fc00000b182"
        )),
        rec(1700000017, 0, bytes.fromhex(
            "aabbcc000101aabbcc00010208004500005a000100004006649b0a0001020a0001011268c7380000105900000bcb5018"
            "20007e9f0000aa01003200c86553f1110000208d000042f100000000000042f300003dcccccd42700000000000003f80"
            "00003fc000009116"
        )),
    ]


def legacy_03_udp_10_0_2_1_4712_10_0_2_2_4713():
    """UDP 10.0.2.1:4712 <-> 10.0.2.2:4713, 8 packets"""
    return [
        rec(1700000018, 0, bytes.fromhex(
            "aabbcc000202aabbcc00020108004500002e00010000401162bc0a0002010a00020212681269001a2e56aa410012012c"
            "6553f11200000000000592a5"
        )),
        rec(1700000019, 0, bytes.fromhex(
            "aabbcc000201aabbcc00020208004500006600010000401162840a0002020a0002011269126800529977aa31004a012c"
            "6553f11300000000000f4240000144656c7461504d552020202020202020012c000f000100000000506861736f723120"
            "20202020202020200000000100000001003c3037"
        )),
        rec(1700000020, 0, bytes.fromhex(
            "aabbcc000202aabbcc00020108004500002e00010000401162bc0a0002010a00020212681269001a7d95aa410012012c"
            "6553f1140000000000024367"
        )),
        rec(1700000021, 0, bytes.fromhex(
            "aabbcc000201aabbcc00020208004500003e00010000401162ac0a0002020a00020112691268002ae7adaa010022012c"
            "6553f11500000000000042f1000000000000427000000000000053fe"
        )),
        rec(1700000022, 0, bytes.fromhex(
            "aabbcc000201aabbcc00020208004500003e00010000401162ac0a0002020a00020112691268002a5431aa010022012c"
            "6553f1160000411b000042f10000000000004270000000000000a65e"
        )),
        rec(1700000023, 0, bytes.fromhex(
            "aabbcc000201aabbcc00020208004500003e00010000401162ac0a0002020a00020112691268002a8ce1aa010022012c"
            "6553f11700008236000042f100000000000042700000000000002c92"
        )),
        rec(1700000024, 0, bytes.fromhex(
            "aabbcc000201aabbcc00020208004500003e00010000401162ac0a0002020a00020112691268002a6ba1aa010022012c"
            "6553f1180000c351000042f100000000000042700000000000000cb6"
        )),
        rec(1700000025, 0, bytes.fromhex(
            "aabbcc000202aabbcc00020108004500002e00010000401162bc0a0002010a00020212681269001a27eaaa410012012c"
            "6553f119000000000001990e"
        )),
    ]


def legacy_04_udp_10_0_3_1_5000_10_0_3_2_5001():
    """UDP 10.0.3.1:5000 <-> 10.0.3.2:5001, 8 packets"""
    return [
        rec(1700000026, 0, bytes.fromhex(
            "aabbcc000302aabbcc00030108004500002e00010000401160bc0a0003010a00030213881389001a3823aa4100120190"
            "6553f11a000000000005842c"
        )),
        rec(1700000027, 0, bytes.fromhex(
            "aabbcc000301aabbcc0003020800450001920001000040115f580a0003020a00030113891388017e5249aa3101760190"
            "6553f11b00000000000f42400001457073696c6f6e504d552020202020200190000f000200010001506861736f723120"
            "2020202020202020506861736f7232202020202020202020416e616c6f67312020202020202020204469673120202020"
            "202020202020202044696732202020202020202020202020446967332020202020202020202020204469673420202020"
            "202020202020202044696735202020202020202020202020446967362020202020202020202020204469673720202020"
            "202020202020202044696738202020202020202020202020446967392020202020202020202020204469673130202020"
            "202020202020202044696731312020202020202020202020446967313220202020202020202020204469673133202020"
            "202020202020202044696731342020202020202020202020446967313520202020202020202020204469673136202020"
            "2020202020202020000000010000000100000001ffffffff0000000100192af3"
        )),
        rec(1700000028, 0, bytes.fromhex(
            "aabbcc000301aabbcc00030208004500004100010000401160a90a0003020a00030113891388002da5acaa1100250190"
            "6553f11c00000000457073696c6f6e20504d55204d6f64656c2058595a770d"
        )),
        rec(1700000029, 0, bytes.fromhex(
            "aabbcc000302aabbcc00030108004500002e00010000401160bc0a0003010a00030213881389001acebfaa4100120190"
            "6553f11d000000000002ed8f"
        )),
        rec(1700000030, 0, bytes.fromhex(
            "aabbcc000301aabbcc00030208004500004c000100004011609e0a0003020a000301138913880038c778aa0100300190"
            "6553f11e00000000000042f100000000000042f300003dcccccd42700000000000003f8000000000e24e"
        )),
        rec(1700000031, 0, bytes.fromhex(
            "aabbcc000301aabbcc00030208004500004c000100004011609e0a0003020a000301138913880038a0f8aa0100300190"
            "6553f11f00009c40000042f100000000000042f300003dcccccd42700000000000003f80000000006c8d"
        )),
        rec(1700000032, 0, bytes.fromhex(
            "aabbcc000301aabbcc00030208004500004c000100004011609e0a0003020a0003011389138800385d6baa0100300190"
            "6553f12000013880000042f100000000000042f300003dcccccd42700000000000003f800000000013d9"
        )),
        rec(1700000033, 0, bytes.fromhex(
            "aabbcc000302aabbcc00030108004500002e00010000401160bc0a0003010a00030213881389001ae641aa4100120190"
            "6553f121000000000001d60a"
        )),
    ]


LEGACY_SECTIONS = [
    legacy_01_tcp_10_0_0_1_50000_10_0_0_2_4712,
    legacy_02_tcp_10_0_1_1_51000_10_0_1_2_4712,
    legacy_03_udp_10_0_2_1_4712_10_0_2_2_4713,
    legacy_04_udp_10_0_3_1_5000_10_0_3_2_5001,
]


def legacy():
    """The old LEGACY blob, byte for byte"""
    out = struct.pack("<IHHiIII", 0xa1b2c3d4, 2, 4, 0, 0, LEGACY_SNAPLEN, LEGACY_LINKTYPE)
    for section in LEGACY_SECTIONS:
        for record in section():
            out += record
    return out




def sec_cfg3():
    # CFG-3 frame (IEEE C37.118.2) with 2 PMUs, spec-correct layout:
    #   PMU-ALPHA: 1 phasor, 1 analog, 1 digital word -> CHNAM has
    #   1+1+16 names, PHSCALE is 12 bytes/phasor
    #   PMU-BRAVO: 0/0/0, then DATA_RATE 30
    # Regression for synchrophasor.c CFG-3 using dgnmr (not 16*dgnmr) name
    # count and 8-byte (not 12) PHSCALE: the buggy parser desyncs and never
    # reaches PMU-BRAVO / DATA_RATE.
    # Session 10.0.0.3:50001 -> 10.0.0.4:4712, frame sent twice (classify+parse).
    import struct

    CFG3 = bytes.fromhex(
        'aa5200f400076553f100000000000000000f4240000209504d552d414c5048410001'
        '0000000000000000000000000000000000000001000100010350483003414e300344'
        '30300344303103443032034430330344303403443035034430360344303703443038'
        '03443039034431300344313103443132034431330344313403443135000000000000'
        '0000000000000000000000000000000000000000000000000000000000004d000000'
        '00000000000000000109504d552d425241564f000100000000000000000000000000'
        '00000000000000000000000000000000000000000000004d00000000000000000000'
        '0001001e0a0a')

    CLI_IP = '10.0.0.3'
    SRV_IP = '10.0.0.4'
    CLI_PORT = 50001
    SRV_PORT = 4712
    TS_START = 1700008000.0
    CLI_MAC = bytes.fromhex('02aa00001001')
    SRV_MAC = bytes.fromhex('02aa00001002')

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
        tcp = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, 0x50, flags, 8192, 0, 0)
        pseudo = ip[12:20] + struct.pack('>BBH', 0, 6, 20 + len(payload))
        tcp = tcp[:16] + struct.pack('>H', csum(pseudo + tcp + payload)) + tcp[18:]
        return dmac + smac + b'\x08\x00' + ip + tcp + payload

    pkts = []
    cseq, sseq = 0x1000, 0x2000
    pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT, cseq, 0, 0x02))
    cseq += 1
    pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, CLI_PORT, sseq, cseq, 0x12))
    sseq += 1
    pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT, cseq, sseq, 0x10))
    pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, CLI_PORT, sseq, cseq, 0x18, CFG3))
    sseq += len(CFG3)
    pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT, cseq, sseq, 0x10))
    pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT, cseq, sseq, 0x11))
    cseq += 1
    pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, CLI_PORT, sseq, cseq, 0x11))
    sseq += 1
    pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT, cseq, sseq, 0x10))

    out = b''
    ts = TS_START
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05
    return out


def sec_resync():
    # A frame that doesn't decode doesn't end parsing (Ethernet linktype):
    #   1. 10.0.4.1:50002 -> 10.0.4.2:4712 TCP command frame 2 (turn on), 20 bytes with
    #      no sync byte, then command frame 5 (send CFG-2). Expect cmd 2 and 5
    #   2. 10.0.5.1:4713 -> 10.0.5.2:4712 UDP command frame 2, a datagram with no sync
    #      byte, then command frame 5. Expect cmd 2 and 5
    #   3. 10.0.6.1:50003 -> 10.0.6.2:4712 TCP command frame 2, a 9000 byte data frame,
    #      over the 8192 Arkime buffers, then command frame 5. Expect cmd 2 and 5 and the
    #      tag synchrophasor:frame-too-long
    TS_START = 1700008100.0
    CLI_MAC = bytes.fromhex('02aa00001101')
    SRV_MAC = bytes.fromhex('02aa00001102')

    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff

    def crc_ccitt(data):
        crc = 0xffff
        for b in data:
            crc ^= b << 8
            for _ in range(8):
                crc = ((crc << 1) ^ 0x1021) if crc & 0x8000 else crc << 1
                crc &= 0xffff
        return crc

    def command(cmd):
        frame = struct.pack('>BBHHII', 0xaa, 0x41, 18, 7, 1700008100, 0) + struct.pack('>H', cmd)
        return frame + struct.pack('>H', crc_ccitt(frame))

    def ip(src, dst, proto, body):
        hdr = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + len(body), 1, 0, 64, proto, 0,
                          bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
        return hdr[:10] + struct.pack('>H', csum(hdr)) + hdr[12:] + body

    def eth_ip_tcp(src, dst, smac, dmac, sport, dport, seq, ack, flags, payload=b''):
        tcp = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, 0x50, flags, 8192, 0, 0)
        pseudo = bytes(map(int, src.split('.'))) + bytes(map(int, dst.split('.'))) + struct.pack('>BBH', 0, 6, 20 + len(payload))
        tcp = tcp[:16] + struct.pack('>H', csum(pseudo + tcp + payload)) + tcp[18:]
        return dmac + smac + b'\x08\x00' + ip(src, dst, 6, tcp + payload)

    def eth_ip_udp(src, dst, smac, dmac, sport, dport, payload):
        udp = struct.pack('>HHHH', sport, dport, 8 + len(payload), 0)
        pseudo = bytes(map(int, src.split('.'))) + bytes(map(int, dst.split('.'))) + struct.pack('>BBH', 0, 17, 8 + len(payload))
        udp = udp[:6] + struct.pack('>H', csum(pseudo + udp + payload)) + payload
        return dmac + smac + b'\x08\x00' + ip(src, dst, 17, udp)

    junk = bytes([0x55]) * 20
    cli, srv, cport, sport = '10.0.4.1', '10.0.4.2', 50002, 4712
    cseq, sseq = 0x1000, 0x2000
    pkts = [eth_ip_tcp(cli, srv, CLI_MAC, SRV_MAC, cport, sport, cseq, 0, 0x02)]
    cseq += 1
    pkts.append(eth_ip_tcp(srv, cli, SRV_MAC, CLI_MAC, sport, cport, sseq, cseq, 0x12))
    sseq += 1
    pkts.append(eth_ip_tcp(cli, srv, CLI_MAC, SRV_MAC, cport, sport, cseq, sseq, 0x10))
    for payload in (command(2), junk, command(5)):
        pkts.append(eth_ip_tcp(cli, srv, CLI_MAC, SRV_MAC, cport, sport, cseq, sseq, 0x18, payload))
        cseq += len(payload)
    pkts.append(eth_ip_tcp(cli, srv, CLI_MAC, SRV_MAC, cport, sport, cseq, sseq, 0x11))
    pkts.append(eth_ip_tcp(srv, cli, SRV_MAC, CLI_MAC, sport, cport, sseq, cseq + 1, 0x11))
    pkts.append(eth_ip_tcp(cli, srv, CLI_MAC, SRV_MAC, cport, sport, cseq + 1, sseq + 1, 0x10))

    for payload in (command(2), junk, command(5)):
        pkts.append(eth_ip_udp('10.0.5.1', '10.0.5.2', CLI_MAC, SRV_MAC, 4713, 4712, payload))

    big = struct.pack('>BBHHII', 0xaa, 0x01, 9000, 7, 1700008100, 0) + bytes(9000 - 16)
    big += struct.pack('>H', crc_ccitt(big))
    stream = command(2) + big + command(5)
    cli, srv, cport = '10.0.6.1', '10.0.6.2', 50003
    cseq, sseq = 0x3000, 0x4000
    pkts.append(eth_ip_tcp(cli, srv, CLI_MAC, SRV_MAC, cport, sport, cseq, 0, 0x02))
    cseq += 1
    pkts.append(eth_ip_tcp(srv, cli, SRV_MAC, CLI_MAC, sport, cport, sseq, cseq, 0x12))
    sseq += 1
    pkts.append(eth_ip_tcp(cli, srv, CLI_MAC, SRV_MAC, cport, sport, cseq, sseq, 0x10))
    for i in range(0, len(stream), 1460):
        pkts.append(eth_ip_tcp(cli, srv, CLI_MAC, SRV_MAC, cport, sport, cseq, sseq, 0x18, stream[i:i + 1460]))
        cseq += len(stream[i:i + 1460])

    out = b''
    ts = TS_START
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05
    return out


def main():
    outpath = sys.argv[1] if len(sys.argv) > 1 else 'pcap/synchrophasor_synthetic.pcap'
    out = legacy()
    out += sec_cfg3()
    out += sec_resync()
    with open(outpath, 'wb') as f:
        f.write(out)
    print('Created ' + outpath)


if __name__ == '__main__':
    main()
