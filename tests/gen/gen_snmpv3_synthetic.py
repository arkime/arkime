#!/usr/bin/env python3
"""Regenerate tests/pcap/snmpv3_synthetic.pcap in full.

Layout:
  - LEGACY blob: all 8 packets (predate generator code; add new
    sessions as section functions below)

Run from the tests directory:  python3 gen/gen_snmpv3_synthetic.py
Each section function below documents the session(s) it generates.
"""

import struct
import sys

# Packets accumulated before per-session generator code existed
# (zlib-compressed pcap prefix, including the 24-byte global header)
# Packets that predate the per-session generator code. They were a base64
# zlib blob, converted to hex by gen/pcap2py.py so each one can be edited.
LEGACY_LINKTYPE = 228
LEGACY_SNAPLEN = 65535


def rec(sec, usec, data, origlen=None):
    """One pcap record. origlen differs from len(data) only when the
    packet was captured truncated."""
    return (struct.pack("<IIII", sec, usec, len(data),
                        len(data) if origlen is None else origlen) + data)


def legacy_01_link228():
    """linktype 228, 8 packets"""
    return [
        rec(1700000000, 0, bytes.fromhex(
            "4500007900010000401165810a0000520a0000a12b8f00a1006560d5305b020103301002040000000102021000040104"
            "02010304253029040b80001f8880123456789abc020100020100040a61646d696e5f7573657204000400301d04000400"
            "a017020101020100020100300d06092b060102010101000500"
        )),
        rec(1700000001, 0, bytes.fromhex(
            "4500004200010000401165400a0000ca0a0000a1b61700a1002e3044302402010104067075626c6963a0170201010201"
            "00020100300d06092b060102010101000500"
        )),
        rec(1700000002, 0, bytes.fromhex(
            "4500007600010000401165ac0a00002a0a0000a10bef00a100623f0f3058020103301002040000000202021000040104"
            "02010304223026040b80001f8880123456789abc02010002010004076d6f6e69746f7204000400301d04000400a01702"
            "0102020100020100300d06092b060102010101000500"
        )),
        rec(1700000003, 0, bytes.fromhex(
            "4500004300010000401165800a0000890a0000a1179500a1002f72df3025020101040770726976617465a21702010102"
            "0102020100300d06092b060102010101000500"
        )),
        rec(1700000004, 0, bytes.fromhex(
            "45000077000100004011659d0a0000380a0000a19e8000a1006356673059020103301002040000000302021000040104"
            "02010304233027040b80001f8880123456789abc0201000201000408726561646f6e6c7904000400301d04000400a017"
            "020103020100020100300d06092b060102010101000500"
        )),
        rec(1700000005, 0, bytes.fromhex(
            "4500004500010000401165d70a0000300a0000a14efd00a1003117cc30270201010409736563726574313233a3170201"
            "01020100020100300d06092b060102010101000500"
        )),
        rec(1700000006, 0, bytes.fromhex(
            "4500004700010000401165a20a0000630a0000a1823500a10033e397302902010104067075626c6963a51c0204123456"
            "7802010002010a300e300c06082b060102010101000500"
        )),
        rec(1700000007, 0, bytes.fromhex(
            "4500004700010000401165a10a0000640a0000a1823600a10033ed9c302902010104067075626c6963a01c0204123456"
            "78020100020100300e300c04082b060102010101000500"
        )),
    ]


LEGACY_SECTIONS = [
    legacy_01_link228,
]


def legacy():
    """The old LEGACY blob, byte for byte"""
    out = struct.pack("<IHHiIII", 0xa1b2c3d4, 2, 4, 0, 0, LEGACY_SNAPLEN, LEGACY_LINKTYPE)
    for section in LEGACY_SECTIONS:
        for record in section():
            out += record
    return out




def _snmp_pkt(src, dst, sport, payload, ts):
    # Raw-IPv4 linktype (228) packet record
    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff

    udp = struct.pack('>HHHH', sport, 161, 8 + len(payload), 0) + payload
    iplen = 20 + len(udp)
    ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 1, 0, 64, 17, 0,
                     bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
    ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
    pkt = ip + udp
    sec = int(ts)
    usec = int(round((ts - sec) * 1e6))
    return struct.pack('<IIII', sec, usec, len(pkt), len(pkt)) + pkt


def sec_snmp_version2():
    # SNMP message with wire version byte 2 (historic SNMPv2u), which the
    # parser rejects. Regression for the classifier accepting version 2 and
    # tagging the session snmp with zero parsed fields.
    # Session 10.0.1.10:40001 -> 10.0.0.161:161.
    getreq = (b'\x02\x01\x01' + b'\x02\x01\x00' + b'\x02\x01\x00' +  # id, err, idx
              b'\x30\x00')                        # empty varbind list
    msg = (b'\x02\x01\x02' +                      # version = 2
           b'\x04\x06public' +                    # community
           b'\xa0' + bytes([len(getreq)]) + getreq)
    body = b'\x30' + bytes([len(msg)]) + msg
    return _snmp_pkt('10.0.1.10', '10.0.0.161', 40001, body, 1781050000.0) * 2


def sec_snmp_primitive_type():
    # SNMPv1 message whose third TLV is a primitive INTEGER instead of a
    # constructed PDU. Regression for the parser recording snmp.type ==
    # "GetResponse" (types[2]) from the primitive tag before the apc check.
    # Session 10.0.1.11:40002 -> 10.0.0.161:161.
    msg = (b'\x02\x01\x00' +                      # version = 0 (v1)
           b'\x04\x06public' +                    # community
           b'\x02\x04\x00\x00\x00\x2a')           # primitive INTEGER 42
    body = b'\x30' + bytes([len(msg)]) + msg
    return _snmp_pkt('10.0.1.11', '10.0.0.161', 40002, body, 1781050001.0) * 2


def main():
    outpath = sys.argv[1] if len(sys.argv) > 1 else 'pcap/snmpv3_synthetic.pcap'
    out = legacy()
    out += sec_snmp_version2()
    out += sec_snmp_primitive_type()
    with open(outpath, 'wb') as f:
        f.write(out)
    print('Created ' + outpath)


if __name__ == '__main__':
    main()
