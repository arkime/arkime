#!/usr/bin/env python3
"""Regenerate tests/pcap/m3ua_synthetic.pcap in full.

Layout:
  - LEGACY blob: packets 1-60 (original m3ua/camel sessions)
  - m3ua_sctp_ooo (15 packets)
  - camel_long_forms (1 session, long form TCAP lengths and tags, * and # digits)

Run from the tests directory:  python3 gen/gen_m3ua_synthetic.py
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


def legacy_01_sctp_10_1_1_1_2904_10_2_2_2_2904():
    """SCTP 10.1.1.1:2904 <-> 10.2.2.2:2904, 5 packets"""
    return [
        rec(1781048076, 732155, bytes.fromhex(
            "0066778899aa00112233445508004500003400010000408463400a0101010a0202020b580b5800000000e703be6f0100"
            "0014123456780000ffff000a000a000003e8"
        )),
        rec(1781048076, 732243, bytes.fromhex(
            "0066778899aa00112233445508004500003400010000408463400a0202020a0101010b580b5812345678a5834d960200"
            "0014876543210000ffff000a000a000007d0"
        )),
        rec(1781048076, 732324, bytes.fromhex(
            "0066778899aa00112233445508004500003400010000408463400a0101010a0202020b580b588765432199973cac0a00"
            "001400000000000000000000000000000000"
        )),
        rec(1781048076, 732402, bytes.fromhex(
            "0066778899aa00112233445508004500002400010000408463500a0202020a0101010b580b581234567893db20ac0b00"
            "0004"
        )),
        rec(1781048076, 732587, bytes.fromhex(
            "0066778899aa0011223344550800450000a000010000408462d40a0101010a0202020b580b588765432120016ba90003"
            "0080000003e800000000000000020100060100000070030000678314006400090003070b044364000a044314000a4e62"
            "4c4804123456786b262824060700118605010101a019601780020780a109060704000001003201be062804060251016c"
            "1ca11a02011002010030128007912143658709f18307919876543210f000"
        )),
    ]


def legacy_02_sctp_10_1_1_1_2905_10_2_2_2_2905():
    """SCTP 10.1.1.1:2905 <-> 10.2.2.2:2905, 5 packets"""
    return [
        rec(1781048076, 732681, bytes.fromhex(
            "0066778899aa00112233445508004500003400010000408463400a0101010a0202020b590b59000000005ac41e230100"
            "0014aabbccdd0000ffff000a000a00000bb8"
        )),
        rec(1781048076, 732762, bytes.fromhex(
            "0066778899aa00112233445508004500003400010000408463400a0202020a0101010b590b59aabbccdd170ba69f0200"
            "0014ddccbbaa0000ffff000a000a00000fa0"
        )),
        rec(1781048076, 732842, bytes.fromhex(
            "0066778899aa00112233445508004500003400010000408463400a0101010a0202020b590b59ddccbbaa6b5a4f390a00"
            "001401010101010101010101010101010101"
        )),
        rec(1781048076, 732921, bytes.fromhex(
            "0066778899aa00112233445508004500002400010000408463500a0202020a0101010b590b59aabbccddbabf96720b00"
            "0004"
        )),
        rec(1781048076, 733047, bytes.fromhex(
            "0066778899aa00112233445508004500005400010000408463200a0101010a0202020b590b59ddccbbaae35398390003"
            "003400000bb80000000000000003010001010000002402100019000000c80000019005000000010006110000020a0000"
            "0000"
        )),
    ]


def legacy_03_sctp_10_1_1_1_2906_10_2_2_2_2906():
    """SCTP 10.1.1.1:2906 <-> 10.2.2.2:2906, 5 packets"""
    return [
        rec(1781048076, 733133, bytes.fromhex(
            "0066778899aa00112233445508004500003400010000408463400a0101010a0202020b5a0b5a00000000bfdaf8a40100"
            "0014112233440000ffff000a000a00001388"
        )),
        rec(1781048076, 733212, bytes.fromhex(
            "0066778899aa00112233445508004500003400010000408463400a0202020a0101010b5a0b5a112233446e6eb7a00200"
            "0014443322110000ffff000a000a00001770"
        )),
        rec(1781048076, 733291, bytes.fromhex(
            "0066778899aa00112233445508004500003400010000408463400a0101010a0202020b5a0b5a44332211d86e0f670a00"
            "001402020202020202020202020202020202"
        )),
        rec(1781048076, 733367, bytes.fromhex(
            "0066778899aa00112233445508004500002400010000408463500a0202020a0101010b5a0b5a112233444bde98430b00"
            "0004"
        )),
        rec(1781048076, 733495, bytes.fromhex(
            "0066778899aa00112233445508004500004c00010000408463280a0101010a0202020b5a0b5a443322113a4d26df0003"
            "002c000013880000000000000003010001010000001c021000140000012c000002580400000001020304"
        )),
    ]


def legacy_04_sctp_10_1_1_1_2907_10_2_2_2_2907():
    """SCTP 10.1.1.1:2907 <-> 10.2.2.2:2907, 5 packets"""
    return [
        rec(1781048076, 733610, bytes.fromhex(
            "0066778899aa00112233445508004500003400010000408463400a0101010a0202020b5b0b5b00000000da4a90bb0100"
            "0014556677880000ffff000a000a00001b58"
        )),
        rec(1781048076, 733694, bytes.fromhex(
            "0066778899aa00112233445508004500003400010000408463400a0202020a0101010b5b0b5b55667788b5ac981f0200"
            "0014887766550000ffff000a000a00001f40"
        )),
        rec(1781048076, 733773, bytes.fromhex(
            "0066778899aa00112233445508004500003400010000408463400a0101010a0202020b5b0b5b8877665579197a0b0a00"
            "001403030303030303030303030303030303"
        )),
        rec(1781048076, 733852, bytes.fromhex(
            "0066778899aa00112233445508004500002400010000408463500a0202020a0101010b5b0b5b55667788c756619f0b00"
            "0004"
        )),
        rec(1781048076, 734134, bytes.fromhex(
            "0066778899aa0011223344550800450000a800010000408462cc0a0101010a0202020b5b0b5b887766554a038fcf0003"
            "008800001b58000000000000000301000101000000780210006e00000258000001f403000000090003070b0443f4010a"
            "044358020a4e624c4804abcdef126b262824060700118605010101a019601780020780a109060704000001003201be06"
            "2804060251016c1ca11a02011102010030128007915555555555f58307916666666666f60000"
        )),
    ]


def legacy_05_sctp_10_3_3_3_2904_10_4_4_4_2904():
    """SCTP 10.3.3.3:2904 <-> 10.4.4.4:2904, 10 packets"""
    return [
        rec(1781048076, 734363, bytes.fromhex(
            "0066778899aa0011223344550800450000a00001000040845ecc0a0303030a0404040b580b588765432120016ba90003"
            "0080000003e800000000000000020100060100000070030000678314006400090003070b044364000a044314000a4e62"
            "4c4804123456786b262824060700118605010101a019601780020780a109060704000001003201be062804060251016c"
            "1ca11a02011002010030128007912143658709f18307919876543210f000"
        )),
        rec(1781048076, 734543, bytes.fromhex(
            "0066778899aa0011223344550800450000a00001000040845ecc0a0303030a0404040b580b588765432120016ba90003"
            "0080000003e800000000000000020100060100000070030000678314006400090003070b044364000a044314000a4e62"
            "4c4804123456786b262824060700118605010101a019601780020780a109060704000001003201be062804060251016c"
            "1ca11a02011002010030128007912143658709f18307919876543210f000"
        )),
        rec(1781048076, 734632, bytes.fromhex(
            "0066778899aa0011223344550800450000240001000040845f480a0404040a0303030b580b581234567893db20ac0b00"
            "0004"
        )),
        rec(1781048076, 734708, bytes.fromhex(
            "0066778899aa0011223344550800450000240001000040845f480a0404040a0303030b580b581234567893db20ac0b00"
            "0004"
        )),
        rec(1781048076, 734781, bytes.fromhex(
            "0066778899aa0011223344550800450000340001000040845f380a0303030a0404040b580b588765432199973cac0a00"
            "001400000000000000000000000000000000"
        )),
        rec(1781048076, 734860, bytes.fromhex(
            "0066778899aa0011223344550800450000340001000040845f380a0303030a0404040b580b588765432199973cac0a00"
            "001400000000000000000000000000000000"
        )),
        rec(1781048076, 734941, bytes.fromhex(
            "0066778899aa0011223344550800450000340001000040845f380a0404040a0303030b580b5812345678a5834d960200"
            "0014876543210000ffff000a000a000007d0"
        )),
        rec(1781048076, 735022, bytes.fromhex(
            "0066778899aa0011223344550800450000340001000040845f380a0404040a0303030b580b5812345678a5834d960200"
            "0014876543210000ffff000a000a000007d0"
        )),
        rec(1781048076, 735103, bytes.fromhex(
            "0066778899aa0011223344550800450000340001000040845f380a0303030a0404040b580b5800000000e703be6f0100"
            "0014123456780000ffff000a000a000003e8"
        )),
        rec(1781048076, 735183, bytes.fromhex(
            "0066778899aa0011223344550800450000340001000040845f380a0303030a0404040b580b5800000000e703be6f0100"
            "0014123456780000ffff000a000a000003e8"
        )),
    ]


def legacy_06_sctp_10_3_3_3_2905_10_4_4_4_2905():
    """SCTP 10.3.3.3:2905 <-> 10.4.4.4:2905, 10 packets"""
    return [
        rec(1781048076, 735316, bytes.fromhex(
            "0066778899aa0011223344550800450000540001000040845f180a0303030a0404040b590b59ddccbbaae35398390003"
            "003400000bb80000000000000003010001010000002402100019000000c80000019005000000010006110000020a0000"
            "0000"
        )),
        rec(1781048076, 735452, bytes.fromhex(
            "0066778899aa0011223344550800450000540001000040845f180a0303030a0404040b590b59ddccbbaae35398390003"
            "003400000bb80000000000000003010001010000002402100019000000c80000019005000000010006110000020a0000"
            "0000"
        )),
        rec(1781048076, 735547, bytes.fromhex(
            "0066778899aa0011223344550800450000240001000040845f480a0404040a0303030b590b59aabbccddbabf96720b00"
            "0004"
        )),
        rec(1781048076, 735623, bytes.fromhex(
            "0066778899aa0011223344550800450000240001000040845f480a0404040a0303030b590b59aabbccddbabf96720b00"
            "0004"
        )),
        rec(1781048076, 735697, bytes.fromhex(
            "0066778899aa0011223344550800450000340001000040845f380a0303030a0404040b590b59ddccbbaa6b5a4f390a00"
            "001401010101010101010101010101010101"
        )),
        rec(1781048076, 735776, bytes.fromhex(
            "0066778899aa0011223344550800450000340001000040845f380a0303030a0404040b590b59ddccbbaa6b5a4f390a00"
            "001401010101010101010101010101010101"
        )),
        rec(1781048076, 735855, bytes.fromhex(
            "0066778899aa0011223344550800450000340001000040845f380a0404040a0303030b590b59aabbccdd170ba69f0200"
            "0014ddccbbaa0000ffff000a000a00000fa0"
        )),
        rec(1781048076, 735936, bytes.fromhex(
            "0066778899aa0011223344550800450000340001000040845f380a0404040a0303030b590b59aabbccdd170ba69f0200"
            "0014ddccbbaa0000ffff000a000a00000fa0"
        )),
        rec(1781048076, 736016, bytes.fromhex(
            "0066778899aa0011223344550800450000340001000040845f380a0303030a0404040b590b59000000005ac41e230100"
            "0014aabbccdd0000ffff000a000a00000bb8"
        )),
        rec(1781048076, 736096, bytes.fromhex(
            "0066778899aa0011223344550800450000340001000040845f380a0303030a0404040b590b59000000005ac41e230100"
            "0014aabbccdd0000ffff000a000a00000bb8"
        )),
    ]


def legacy_07_sctp_10_3_3_3_2906_10_4_4_4_2906():
    """SCTP 10.3.3.3:2906 <-> 10.4.4.4:2906, 10 packets"""
    return [
        rec(1781048076, 736223, bytes.fromhex(
            "0066778899aa00112233445508004500004c0001000040845f200a0303030a0404040b5a0b5a443322113a4d26df0003"
            "002c000013880000000000000003010001010000001c021000140000012c000002580400000001020304"
        )),
        rec(1781048076, 736395, bytes.fromhex(
            "0066778899aa00112233445508004500004c0001000040845f200a0303030a0404040b5a0b5a443322113a4d26df0003"
            "002c000013880000000000000003010001010000001c021000140000012c000002580400000001020304"
        )),
        rec(1781048076, 736483, bytes.fromhex(
            "0066778899aa0011223344550800450000240001000040845f480a0404040a0303030b5a0b5a112233444bde98430b00"
            "0004"
        )),
        rec(1781048076, 736557, bytes.fromhex(
            "0066778899aa0011223344550800450000240001000040845f480a0404040a0303030b5a0b5a112233444bde98430b00"
            "0004"
        )),
        rec(1781048076, 736630, bytes.fromhex(
            "0066778899aa0011223344550800450000340001000040845f380a0303030a0404040b5a0b5a44332211d86e0f670a00"
            "001402020202020202020202020202020202"
        )),
        rec(1781048076, 736708, bytes.fromhex(
            "0066778899aa0011223344550800450000340001000040845f380a0303030a0404040b5a0b5a44332211d86e0f670a00"
            "001402020202020202020202020202020202"
        )),
        rec(1781048076, 736784, bytes.fromhex(
            "0066778899aa0011223344550800450000340001000040845f380a0404040a0303030b5a0b5a112233446e6eb7a00200"
            "0014443322110000ffff000a000a00001770"
        )),
        rec(1781048076, 736865, bytes.fromhex(
            "0066778899aa0011223344550800450000340001000040845f380a0404040a0303030b5a0b5a112233446e6eb7a00200"
            "0014443322110000ffff000a000a00001770"
        )),
        rec(1781048076, 736944, bytes.fromhex(
            "0066778899aa0011223344550800450000340001000040845f380a0303030a0404040b5a0b5a00000000bfdaf8a40100"
            "0014112233440000ffff000a000a00001388"
        )),
        rec(1781048076, 737028, bytes.fromhex(
            "0066778899aa0011223344550800450000340001000040845f380a0303030a0404040b5a0b5a00000000bfdaf8a40100"
            "0014112233440000ffff000a000a00001388"
        )),
    ]


def legacy_08_sctp_10_3_3_3_2907_10_4_4_4_2907():
    """SCTP 10.3.3.3:2907 <-> 10.4.4.4:2907, 10 packets"""
    return [
        rec(1781048076, 737192, bytes.fromhex(
            "0066778899aa0011223344550800450000a80001000040845ec40a0303030a0404040b5b0b5b887766554a038fcf0003"
            "008800001b58000000000000000301000101000000780210006e00000258000001f403000000090003070b0443f4010a"
            "044358020a4e624c4804abcdef126b262824060700118605010101a019601780020780a109060704000001003201be06"
            "2804060251016c1ca11a02011102010030128007915555555555f58307916666666666f60000"
        )),
        rec(1781048076, 737360, bytes.fromhex(
            "0066778899aa0011223344550800450000a80001000040845ec40a0303030a0404040b5b0b5b887766554a038fcf0003"
            "008800001b58000000000000000301000101000000780210006e00000258000001f403000000090003070b0443f4010a"
            "044358020a4e624c4804abcdef126b262824060700118605010101a019601780020780a109060704000001003201be06"
            "2804060251016c1ca11a02011102010030128007915555555555f58307916666666666f60000"
        )),
        rec(1781048076, 737444, bytes.fromhex(
            "0066778899aa0011223344550800450000240001000040845f480a0404040a0303030b5b0b5b55667788c756619f0b00"
            "0004"
        )),
        rec(1781048076, 737510, bytes.fromhex(
            "0066778899aa0011223344550800450000240001000040845f480a0404040a0303030b5b0b5b55667788c756619f0b00"
            "0004"
        )),
        rec(1781048076, 737573, bytes.fromhex(
            "0066778899aa0011223344550800450000340001000040845f380a0303030a0404040b5b0b5b8877665579197a0b0a00"
            "001403030303030303030303030303030303"
        )),
        rec(1781048076, 737648, bytes.fromhex(
            "0066778899aa0011223344550800450000340001000040845f380a0303030a0404040b5b0b5b8877665579197a0b0a00"
            "001403030303030303030303030303030303"
        )),
        rec(1781048076, 737722, bytes.fromhex(
            "0066778899aa0011223344550800450000340001000040845f380a0404040a0303030b5b0b5b55667788b5ac981f0200"
            "0014887766550000ffff000a000a00001f40"
        )),
        rec(1781048076, 737799, bytes.fromhex(
            "0066778899aa0011223344550800450000340001000040845f380a0404040a0303030b5b0b5b55667788b5ac981f0200"
            "0014887766550000ffff000a000a00001f40"
        )),
        rec(1781048076, 737875, bytes.fromhex(
            "0066778899aa0011223344550800450000340001000040845f380a0303030a0404040b5b0b5b00000000da4a90bb0100"
            "0014556677880000ffff000a000a00001b58"
        )),
        rec(1781048076, 737950, bytes.fromhex(
            "0066778899aa0011223344550800450000340001000040845f380a0303030a0404040b5b0b5b00000000da4a90bb0100"
            "0014556677880000ffff000a000a00001b58"
        )),
    ]


LEGACY_SECTIONS = [
    legacy_01_sctp_10_1_1_1_2904_10_2_2_2_2904,
    legacy_02_sctp_10_1_1_1_2905_10_2_2_2_2905,
    legacy_03_sctp_10_1_1_1_2906_10_2_2_2_2906,
    legacy_04_sctp_10_1_1_1_2907_10_2_2_2_2907,
    legacy_05_sctp_10_3_3_3_2904_10_4_4_4_2904,
    legacy_06_sctp_10_3_3_3_2905_10_4_4_4_2905,
    legacy_07_sctp_10_3_3_3_2906_10_4_4_4_2906,
    legacy_08_sctp_10_3_3_3_2907_10_4_4_4_2907,
]


def legacy():
    """The old LEGACY blob, byte for byte"""
    out = struct.pack("<IHHiIII", 0xa1b2c3d4, 2, 4, 0, 0, LEGACY_SNAPLEN, LEGACY_LINKTYPE)
    for section in LEGACY_SECTIONS:
        for record in section():
            out += record
    return out


def sec_m3ua_sctp_ooo():
    # Append SCTP out-of-order regression sessions to m3ua_synthetic.pcap
    # 
    # Both sessions are M3UA (SCTP ppid 3) carrying CAMEL initialDP messages whose
    # calling-party digits differ per message, so each delivered message is
    # visible in the session's camel.calling field.
    # 


    ETH = bytes.fromhex('00667788 99aa 0011 22334455'.replace(' ', '')) + b'\x08\x00'
    ETH_R = bytes.fromhex('00112233 4455 0066 778899aa'.replace(' ', '')) + b'\x08\x00'
    TS_START = 1781048077.0

    # M3UA TRANSFER/DATA + Protocol Data (SI=3 SCCP) + TCAP + CAMEL initialDP,
    # from existing frame 20; calling/called digit bytes are patched per message.
    M3UA_TEMPLATE = bytearray.fromhex(
        '01000101000000780210006e00000258000001f403000000'
        '090003070b0443f4010a044358020a4e624c4804abcdef12'
        '6b262824060700118605010101a019601780020780a10906'
        '0704000001003201be062804060251016c1ca11a02011102'
        '01003012'
        '8007915555555555f5'   # calling party digits (offset 100, digits at 103..108)
        '8307916666666666f6'   # called party digits  (offset 109, digits at 112..117)
        '0000')

    CRC_TABLE = []
    for i in range(256):
        c = i
        for _ in range(8):
            c = (c >> 1) ^ 0x82F63B78 if c & 1 else c >> 1
        CRC_TABLE.append(c)


    def crc32c(data):
        c = 0xffffffff
        for b in data:
            c = CRC_TABLE[(c ^ b) & 0xff] ^ (c >> 8)
        return c ^ 0xffffffff


    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff


    def m3ua_msg(digit):
        """M3UA message with calling/called digits set to the given digit."""
        m = bytearray(M3UA_TEMPLATE)
        d = (digit << 4) | digit
        for i in range(103, 108):
            m[i] = d
        m[108] = 0xf0 | digit
        for i in range(112, 117):
            m[i] = d
        m[117] = 0xf0 | digit
        return bytes(m)


    def sctp_packet(src, dst, chunks):
        # INIT carries 0, otherwise the tag the destination announced
        vtag = 0 if chunks[0][0] == 1 else (0x44332211 if src.startswith(('10.5', '10.7')) else 0x11223344)
        sctp = struct.pack('>HHII', 2905, 2905, vtag, 0)
        body = b''
        for c in chunks:
            body += c + b'\0' * ((4 - len(c) % 4) % 4)
        sctp = sctp[:8] + struct.pack('<I', 0) + body
        crc = crc32c(sctp[:8] + b'\0\0\0\0' + body)
        sctp = sctp[:8] + struct.pack('<I', crc) + body
        iplen = 20 + len(sctp)
        eth = ETH if src.startswith(('10.5', '10.7')) else ETH_R
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 1, 0, 64, 132, 0,
                         bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        return eth + ip + sctp


    def chunk_data(tsn, flags, payload, ppid=3):
        h = struct.pack('>BBHIHHI', 0, flags, 16 + len(payload), tsn, 0, 0, ppid)
        return h + payload


    def chunk_init(ctype, itag, itsn):
        return struct.pack('>BBHIIHHI', ctype, 0, 20, itag, 65536, 10, 10, itsn)


    def session(cli, srv, t, msgs):
        """msgs: list of (tsn, flags, payload)"""
        pkts = [
            sctp_packet(cli, srv, [chunk_init(1, 0x11223344, t)]),         # INIT
            sctp_packet(srv, cli, [chunk_init(2, 0x44332211, 9000)]),      # INIT_ACK
            sctp_packet(cli, srv, [struct.pack('>BBH', 10, 0, 8) + b'\xca\xfe\xca\xfe']),  # COOKIE_ECHO
            sctp_packet(srv, cli, [struct.pack('>BBH', 11, 0, 4)]),        # COOKIE_ACK
        ]
        for tsn, flags, payload in msgs:
            pkts.append(sctp_packet(cli, srv, [chunk_data(tsn, flags, payload)]))
        return pkts


    def build():
        B, E, BE = 0x02, 0x01, 0x03
        t = 5000

        msg_a = m3ua_msg(1)  # fragmented across t+1 (B) and t+2 (E)
        pkts = session('10.5.5.5', '10.6.6.6', t, [
            (t + 1, B, msg_a[:60]),
            (t + 2, E, msg_a[60:]),
            (t, BE, m3ua_msg(2)),
            (t + 3, BE, m3ua_msg(3)),
        ])
        pkts += session('10.7.7.7', '10.8.8.8', t, [
            (t + 1, BE, m3ua_msg(7)),
            (t, BE, m3ua_msg(8)),
            (t + 2, BE, m3ua_msg(9)),
        ])

        out = b''
        ts = TS_START
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05

        return out
    return build()


# M2UA MAUP-DATA with Protocol Data 2 carrying SCCP/TCAP/CAMEL, calling 444444444
_M2UA_PD2 = bytes.fromhex(
    '0100060100000070030100683f8314006400090003070b044364000a044314000a4e'
    '624c4804123456786b262824060700118605010101a019601780020780a109060704'
    '000001003201be062804060251016c1ca11a02011002010030128007912143658709'
    'f18307914444444444f4')


def sec_m2ua_pd2():
    # M2UA MAUP-DATA carrying Protocol Data 2 (tag 0x0301), which per
    # RFC 3331 starts with a 1-byte Length Indicator before the MTP2-user
    # message. Calling digits patched to 4s so the session is identifiable
    # (camel.calling == 444444444).
    # Regression for m3ua.c parsing PD2 like PD1 (LI octet read as the SIO).
    # Session 10.20.1.1:2906 -> 10.20.1.2:2906, SCTP ppid 2.
    import struct

    M2UA_PD2 = _M2UA_PD2

    CRC_TABLE = []
    for i in range(256):
        c = i
        for _ in range(8):
            c = (c >> 1) ^ 0x82F63B78 if c & 1 else c >> 1
        CRC_TABLE.append(c)

    def crc32c(data):
        c = 0xffffffff
        for b in data:
            c = CRC_TABLE[(c ^ b) & 0xff] ^ (c >> 8)
        return c ^ 0xffffffff

    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff

    ETH = bytes.fromhex('02aa000011020 2aa00001101'.replace(' ','')) + b'\x08\x00'
    ETH_R = bytes.fromhex('02aa000011010 2aa00001102'.replace(' ','')) + b'\x08\x00'

    def sctp_packet(src, dst, eth, vtag, chunks):
        sctp = struct.pack('>HHII', 2906, 2906, vtag, 0)
        body = b''
        for c in chunks:
            body += c + b'\0' * ((4 - len(c) % 4) % 4)
        crc = crc32c(sctp[:8] + b'\0\0\0\0' + body)
        sctp = sctp[:8] + struct.pack('<I', crc) + body
        iplen = 20 + len(sctp)
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 1, 0, 64, 132, 0,
                         bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        return eth + ip + sctp

    def chunk(ctype, flags, body):
        return struct.pack('>BBH', ctype, flags, 4+len(body)) + body

    def data_chunk(tsn, ppid, payload):
        return chunk(0, 0x03, struct.pack('>IHHI', tsn, 0, 0, ppid) + payload)

    CLI, SRV = '10.20.1.1', '10.20.1.2'
    pkts = [
        sctp_packet(CLI, SRV, ETH, 0, [chunk(1, 0, struct.pack('>IIHHI', 0x31313131, 65535, 4, 4, 100))]),
        sctp_packet(SRV, CLI, ETH_R, 0x31313131, [chunk(2, 0, struct.pack('>IIHHI', 0x32323232, 65535, 4, 4, 200))]),
        sctp_packet(CLI, SRV, ETH, 0x32323232, [data_chunk(100, 2, M2UA_PD2)]),
    ]

    out = b''
    ts = 1781049000.0
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05
    return out


def sec_m3ua_v6_pd1():
    # M3UA draft-v6 DATA carrying Protocol Data 1 (tag 0x0002), whose payload
    # is a raw MTP3 message (SIO + routing label), NOT the RFC 4666 structured
    # OPC/DPC/SI/NI/MP/SLS layout. Calling/called digits patched to 7s so the
    # session is identifiable (camel.calling == 777777777).
    # Regression for m3ua.c parsing tag 0x0002 with the RFC 4666 layout.
    # Session 10.20.2.1:2905 -> 10.20.2.2:2905, SCTP ppid 3.
    import struct

    # Raw MTP3: SIO 0x83 (NI=international spare, SI=3 SCCP) + ITU label,
    # then SCCP UDT + TCAP + CAMEL initialDP with 7s digits.
    MTP3 = bytes.fromhex(
        '8314006400090003070b044364000a044314000a4e'
        '624c4804123456786b262824060700118605010101a019601780020780a109060704'
        '000001003201be062804060251016c1ca11a020110020100301280079177777777'
        '77f78307917777777777f7')

    m3uaLen = 8 + 4 + len(MTP3)
    pad = (4 - len(MTP3) % 4) % 4
    M3UA_V6_PD1 = (struct.pack('>BBBBI', 1, 0, 1, 1, m3uaLen + pad) +
                   struct.pack('>HH', 0x0002, 4 + len(MTP3)) + MTP3 + b'\0' * pad)

    CRC_TABLE = []
    for i in range(256):
        c = i
        for _ in range(8):
            c = (c >> 1) ^ 0x82F63B78 if c & 1 else c >> 1
        CRC_TABLE.append(c)

    def crc32c(data):
        c = 0xffffffff
        for b in data:
            c = CRC_TABLE[(c ^ b) & 0xff] ^ (c >> 8)
        return c ^ 0xffffffff

    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff

    ETH = bytes.fromhex('02aa000012020 2aa00001201'.replace(' ','')) + b'\x08\x00'
    ETH_R = bytes.fromhex('02aa000012010 2aa00001202'.replace(' ','')) + b'\x08\x00'

    def sctp_packet(src, dst, eth, vtag, chunks):
        sctp = struct.pack('>HHII', 2905, 2905, vtag, 0)
        body = b''
        for c in chunks:
            body += c + b'\0' * ((4 - len(c) % 4) % 4)
        crc = crc32c(sctp[:8] + b'\0\0\0\0' + body)
        sctp = sctp[:8] + struct.pack('<I', crc) + body
        iplen = 20 + len(sctp)
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 1, 0, 64, 132, 0,
                         bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        return eth + ip + sctp

    def chunk(ctype, flags, body):
        return struct.pack('>BBH', ctype, flags, 4+len(body)) + body

    def data_chunk(tsn, ppid, payload):
        return chunk(0, 0x03, struct.pack('>IHHI', tsn, 0, 0, ppid) + payload)

    CLI, SRV = '10.20.2.1', '10.20.2.2'
    pkts = [
        sctp_packet(CLI, SRV, ETH, 0, [chunk(1, 0, struct.pack('>IIHHI', 0x41414141, 65535, 4, 4, 100))]),
        sctp_packet(SRV, CLI, ETH_R, 0x41414141, [chunk(2, 0, struct.pack('>IIHHI', 0x42424242, 65535, 4, 4, 200))]),
        sctp_packet(CLI, SRV, ETH, 0x42424242, [data_chunk(100, 3, M3UA_V6_PD1)]),
    ]

    out = b''
    ts = 1781049100.0
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05
    return out


def sec_m3ua_asp_handshake():
    # M3UA association captured from the start: ASPUP / ASPUP-ACK (class 3
    # ASPSM) are the first DATA chunks in each direction, followed by a
    # TRANSFER/DATA message (digits 8s, camel.calling == 888888888).
    # Regression for the classifier rejecting the one-shot SCTP classify
    # because the first chunk isn't TRANSFER/DATA, leaving the session
    # untagged and unparsed despite PPID 3.
    # Session 10.20.3.1:2905 -> 10.20.3.2:2905, SCTP ppid 3.
    import struct

    # ASPUP (class 3 type 1) and ASPUP-ACK (class 3 type 4), header only
    ASPUP = struct.pack('>BBBBI', 1, 0, 3, 1, 8)
    ASPUP_ACK = struct.pack('>BBBBI', 1, 0, 3, 4, 8)

    # RFC 4666 TRANSFER/DATA + Protocol Data 0x0210 with SI=3 SCCP, 8s digits
    SCCP = bytes.fromhex(
        '090003070b044364000a044314000a4e'
        '624c4804123456786b262824060700118605010101a019601780020780a109060704'
        '000001003201be062804060251016c1ca11a020110020100301280079188888888'
        '88f88307918888888888f8')
    pd = struct.pack('>IIBBBB', 0x258, 0x1f4, 3, 0, 0, 0) + SCCP
    pdPad = (4 - len(pd) % 4) % 4
    m3uaLen = 8 + 4 + len(pd) + pdPad
    M3UA_DATA = (struct.pack('>BBBBI', 1, 0, 1, 1, m3uaLen) +
                 struct.pack('>HH', 0x0210, 4 + len(pd)) + pd + b'\0' * pdPad)

    CRC_TABLE = []
    for i in range(256):
        c = i
        for _ in range(8):
            c = (c >> 1) ^ 0x82F63B78 if c & 1 else c >> 1
        CRC_TABLE.append(c)

    def crc32c(data):
        c = 0xffffffff
        for b in data:
            c = CRC_TABLE[(c ^ b) & 0xff] ^ (c >> 8)
        return c ^ 0xffffffff

    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff

    ETH = bytes.fromhex('02aa000013020 2aa00001301'.replace(' ','')) + b'\x08\x00'
    ETH_R = bytes.fromhex('02aa000013010 2aa00001302'.replace(' ','')) + b'\x08\x00'

    def sctp_packet(src, dst, eth, vtag, chunks):
        sctp = struct.pack('>HHII', 2905, 2905, vtag, 0)
        body = b''
        for c in chunks:
            body += c + b'\0' * ((4 - len(c) % 4) % 4)
        crc = crc32c(sctp[:8] + b'\0\0\0\0' + body)
        sctp = sctp[:8] + struct.pack('<I', crc) + body
        iplen = 20 + len(sctp)
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 1, 0, 64, 132, 0,
                         bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        return eth + ip + sctp

    def chunk(ctype, flags, body):
        return struct.pack('>BBH', ctype, flags, 4+len(body)) + body

    def data_chunk(tsn, ssn, ppid, payload):
        return chunk(0, 0x03, struct.pack('>IHHI', tsn, 0, ssn, ppid) + payload)

    CLI, SRV = '10.20.3.1', '10.20.3.2'
    pkts = [
        sctp_packet(CLI, SRV, ETH, 0, [chunk(1, 0, struct.pack('>IIHHI', 0x51515151, 65535, 4, 4, 100))]),
        sctp_packet(SRV, CLI, ETH_R, 0x51515151, [chunk(2, 0, struct.pack('>IIHHI', 0x52525252, 65535, 4, 4, 200))]),
        sctp_packet(CLI, SRV, ETH, 0x52525252, [data_chunk(100, 0, 3, ASPUP)]),
        sctp_packet(SRV, CLI, ETH_R, 0x51515151, [data_chunk(200, 0, 3, ASPUP_ACK)]),
        sctp_packet(CLI, SRV, ETH, 0x52525252, [data_chunk(101, 1, 3, M3UA_DATA)]),
    ]

    out = b''
    ts = 1781049200.0
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05
    return out


def _m3ua_session(cli, srv, ts, messages, tags=(0x61616161, 0x62626262), tsn=100, ppid=3, port=2905):
    # One SCTP association between cli:port and srv:port, INIT/INIT-ACK then
    # each (si, payload) as an M3UA DATA message from cli, or bytes as they are
    import struct

    def m3ua_data(si, payload):
        pd = struct.pack('>IIBBBB', 0x258, 0x1f4, si, 0, 0, 0) + payload
        pad = (4 - len(pd) % 4) % 4
        mlen = 8 + 4 + len(pd) + pad
        return (struct.pack('>BBBBI', 1, 0, 1, 1, mlen) +
                struct.pack('>HH', 0x0210, 4 + len(pd)) + pd + b'\0' * pad)

    CRC_TABLE = []
    for i in range(256):
        c = i
        for _ in range(8):
            c = (c >> 1) ^ 0x82F63B78 if c & 1 else c >> 1
        CRC_TABLE.append(c)

    def crc32c(data):
        c = 0xffffffff
        for b in data:
            c = CRC_TABLE[(c ^ b) & 0xff] ^ (c >> 8)
        return c ^ 0xffffffff

    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff

    ETH = bytes.fromhex('02aa000014020 2aa00001401'.replace(' ','')) + b'\x08\x00'
    ETH_R = bytes.fromhex('02aa000014010 2aa00001402'.replace(' ','')) + b'\x08\x00'

    def sctp_packet(src, dst, eth, vtag, chunks):
        sctp = struct.pack('>HHII', port, port, vtag, 0)
        body = b''
        for c in chunks:
            body += c + b'\0' * ((4 - len(c) % 4) % 4)
        crc = crc32c(sctp[:8] + b'\0\0\0\0' + body)
        sctp = sctp[:8] + struct.pack('<I', crc) + body
        iplen = 20 + len(sctp)
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 1, 0, 64, 132, 0,
                         bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        return eth + ip + sctp

    def chunk(ctype, flags, body):
        return struct.pack('>BBH', ctype, flags, 4+len(body)) + body

    def data_chunk(tsn, ssn, ppid, payload):
        return chunk(0, 0x03, struct.pack('>IHHI', tsn, 0, ssn, ppid) + payload)

    pkts = [
        sctp_packet(cli, srv, ETH, 0, [chunk(1, 0, struct.pack('>IIHHI', tags[0], 65535, 4, 4, tsn))]),
        sctp_packet(srv, cli, ETH_R, tags[0], [chunk(2, 0, struct.pack('>IIHHI', tags[1], 65535, 4, 4, tsn + 100))]),
    ]
    for i, msg in enumerate(messages):
        if isinstance(msg, tuple):
            msg = m3ua_data(*msg)
        pkts.append(sctp_packet(cli, srv, ETH, tags[1], [data_chunk(tsn + i, i, ppid, msg)]))

    out = b''
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05
    return out


# SCCP UDT carrying a TCAP Begin with a CAMEL InitialDP, calling 999999999
SCCP_CAMEL = bytes.fromhex(
    '090003070b044364000a044314000a4e'
    '624c4804123456786b262824060700118605010101a019601780020780a109060704'
    '000001003201be062804060251016c1ca11a020110020100301280079199999999'
    '99f98307919999999999f9')


def sec_m3ua_mixed_si():
    # M3UA association carrying both ISUP (SI=5) and SCCP (SI=3) DATA
    # messages. Regression for the TUP/ISUP sub-parser unregistering the
    # whole m3ua parser after the first message, so the following SCCP/CAMEL
    # message was never parsed (camel.calling == 999999999).
    # Session 10.20.4.1:2905 -> 10.20.4.2:2905, SCTP ppid 3.
    ISUP = bytes.fromhex('0001000a020100')  # minimal ISUP-ish bytes
    return _m3ua_session('10.20.4.1', '10.20.4.2', 1781049300.0, [(5, ISUP), (3, SCCP_CAMEL)])


def sec_m3ua_unknown_si():
    # M3UA association whose first DATA message has an SI no sub-parser
    # handles (9, B-ISUP) and whose second is SCCP too short to decode. Neither
    # may end the m3ua parser, the SCCP/CAMEL message after them must still be
    # parsed. Expect m3ua.si 9 and 3 and camel.calling 999999999.
    # Session 10.20.5.1:2905 -> 10.20.5.2:2905, SCTP ppid 3.
    return _m3ua_session('10.20.5.1', '10.20.5.2', 1781049400.0,
                         [(9, bytes.fromhex('0100000000')), (3, bytes.fromhex('0900')), (3, SCCP_CAMEL)],
                         tags=(0x63636363, 0x64646464), tsn=300)


def sec_m3ua_bad_data():
    # A DATA message without a Protocol Data parameter, on M3UA between two
    # that have one and on M2UA before one. Expect m3ua:bad-data and
    # camel.calling 999999999 on 10.20.6.1:2905 -> 10.20.6.2:2905 (ppid 3),
    # m2ua:bad-data and camel.calling 444444444 on 10.20.7.1:2906 ->
    # 10.20.7.2:2906 (ppid 2). The only parameter is a Routing Context
    # (0x0006), an Interface Identifier (0x0001) for M2UA.
    import struct
    m3uaNoData = struct.pack('>BBBBI', 1, 0, 1, 1, 16) + struct.pack('>HHI', 0x0006, 8, 1)
    m2uaNoData = struct.pack('>BBBBI', 1, 0, 6, 1, 16) + struct.pack('>HHI', 0x0001, 8, 1)
    out = _m3ua_session('10.20.6.1', '10.20.6.2', 1781049500.0,
                        [(5, bytes.fromhex('0001000a020100')), m3uaNoData, (3, SCCP_CAMEL)],
                        tags=(0x65656565, 0x66666666), tsn=400)
    out += _m3ua_session('10.20.7.1', '10.20.7.2', 1781049600.0,
                         [m2uaNoData, _M2UA_PD2],
                         tags=(0x67676767, 0x68686868), tsn=500, ppid=2, port=2906)
    return out


def sec_camel_long_forms():
    # M3UA DATA carrying SCCP, then a TCAP Begin and CAMEL initialDP long enough for
    # long form lengths, with a calledPartyNumber holding * and # and an iMSI under the
    # long form tag [50]. Session 10.20.8.1:2905 -> 10.20.8.2:2905, SCTP ppid 3.
    # Expect camel.called 12*#345*#6, camel.calling 777777777 and camel.imsi 001010123456789
    def der(tag, body):
        n = len(body)
        if n < 0x80:
            return tag + bytes([n]) + body
        return tag + bytes([0x81, n]) + body

    called = bytes([0x03, 0x10]) + bytes([0x21, 0xba, 0x43, 0xa5, 0x6b])           # even count, 10 digits
    calling = bytes([0x83, 0x13]) + bytes([0x77, 0x77, 0x77, 0x77, 0xf7])           # odd count, 9 digits
    imsi = bytes([0x00, 0x01, 0x01, 0x21, 0x43, 0x65, 0x87, 0xf9])
    extension = der(b'\x30', der(b'\x02', b'\x01') + der(b'\x0a', b'\x00') +
                    der(b'\xa1', der(b'\x04', bytes(range(94)))))
    params = (der(b'\x80', b'\x05') + der(b'\x82', called) + der(b'\x83', calling) +
              der(b'\xaf', extension) + der(b'\x9f\x32', imsi))
    invoke = der(b'\xa1', der(b'\x02', b'\x01') + der(b'\x02', b'\x00') + der(b'\x30', params))
    dialogue = bytes.fromhex('6b262824060700118605010101a019601780020780a109060704000001003201be06280406025101')
    tcap = der(b'\x62', der(b'\x48', bytes.fromhex('a1b2c3d4')) + dialogue + der(b'\x6c', invoke))
    assert len(tcap) < 256
    sccp = bytes.fromhex('090003070b044364000a044314000a') + bytes([len(tcap)]) + tcap
    return _m3ua_session('10.20.8.1', '10.20.8.2', 1781049700.0, [(3, sccp)],
                         tags=(0x69696969, 0x6a6a6a6a), tsn=600)


def main():
    outpath = sys.argv[1] if len(sys.argv) > 1 else 'pcap/m3ua_synthetic.pcap'
    out = legacy()
    out += sec_m3ua_sctp_ooo()
    out += sec_m2ua_pd2()
    out += sec_m3ua_v6_pd1()
    out += sec_m3ua_asp_handshake()
    out += sec_m3ua_mixed_si()
    out += sec_m3ua_unknown_si()
    out += sec_m3ua_bad_data()
    out += sec_camel_long_forms()
    with open(outpath, 'wb') as f:
        f.write(out)
    print('Created ' + outpath)


if __name__ == '__main__':
    main()
