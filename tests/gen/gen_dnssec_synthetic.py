#!/usr/bin/env python3
"""Regenerate tests/pcap/dnssec_synthetic.pcap in full.

Layout:
  - LEGACY blob: all 10 packets (predate generator code; add new
    sessions as section functions below)
  - dns_query_midsave (481 packets)
  - dns_bad_idna (2 packets)
  - dns_utf8_names (12 packets)

Run from the tests directory:  python3 gen/gen_dnssec_synthetic.py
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


def legacy_01_udp_192_168_1_100_12345_8_8_8_8_53():
    """UDP 192.168.1.100:12345 <-> 8.8.8.8:53, 2 packets"""
    return [
        rec(1737752400, 0, bytes.fromhex(
            "00112233445566778899aabb080045000039000100004011a897c0a80164080808083039003500251b78123401000001"
            "000000000000076578616d706c6503636f6d0000010001"
        )),
        rec(1737752401, 0, bytes.fromhex(
            "66778899aabb0011223344550800450000fb000100004011a7d508080808c0a801640035303900e71530123481800001"
            "000300000000076578616d706c6503636f6d0000010001076578616d706c6503636f6d00002e00010000012c003f0001"
            "0d0200000e1067957b00676dee003039076578616d706c6503636f6d00deadbeefdeadbeefdeadbeefdeadbeefdeadbe"
            "efdeadbeefdeadbeefdeadbeef076578616d706c6503636f6d00002f00010000012c001a046e657874076578616d706c"
            "6503636f6d000006600000080003076578616d706c6503636f6d00002b0001000151800024d4310d02aabbccdd112233"
            "44556677889900aabbccddeeff00112233445566778899aabb"
        )),
    ]


def legacy_02_udp_192_168_1_101_12346_8_8_8_8_53():
    """UDP 192.168.1.101:12346 <-> 8.8.8.8:53, 2 packets"""
    return [
        rec(1737752402, 0, bytes.fromhex(
            "00112233445566778899aabb080045000039000100004011a896c0a8016508080808303a003500250a65234501000001"
            "000000000000076578616d706c6503636f6d0000010001"
        )),
        rec(1737752403, 0, bytes.fromhex(
            "66778899aabb00112233445508004500005a000100004011a87508080808c0a801650035303a004698d3234581800001"
            "000100000000076578616d706c6503636f6d0000010001076578616d706c6503636f6d00002e00010000012c000a0001"
            "0d0200000e106789"
        )),
    ]


def legacy_03_udp_192_168_1_102_12347_8_8_8_8_53():
    """UDP 192.168.1.102:12347 <-> 8.8.8.8:53, 2 packets"""
    return [
        rec(1737752404, 0, bytes.fromhex(
            "00112233445566778899aabb080045000039000100004011a895c0a8016608080808303b00350025f951345601000001"
            "000000000000076578616d706c6503636f6d0000010001"
        )),
        rec(1737752405, 0, bytes.fromhex(
            "66778899aabb001122334455080045000054000100004011a87a08080808c0a801660035303b0040d236345681800001"
            "000100000000076578616d706c6503636f6d0000010001076578616d706c6503636f6d00002b00010000012c00043039"
            "0802"
        )),
    ]


def legacy_04_udp_192_168_1_103_12348_8_8_8_8_53():
    """UDP 192.168.1.103:12348 <-> 8.8.8.8:53, 2 packets"""
    return [
        rec(1737752406, 0, bytes.fromhex(
            "00112233445566778899aabb080045000039000100004011a894c0a8016708080808303c00350025e83e456701000001"
            "000000000000076578616d706c6503636f6d0000010001"
        )),
        rec(1737752407, 0, bytes.fromhex(
            "66778899aabb001122334455080045000066000100004011a86708080808c0a801670035303c00524e51456781800001"
            "000100000000076578616d706c6503636f6d0000010001076578616d706c6503636f6d00002f00010000012c0016046e"
            "657874076578616d706c6503636f6d0000206000"
        )),
    ]


def legacy_05_udp_192_168_1_104_12349_8_8_8_8_53():
    """UDP 192.168.1.104:12349 <-> 8.8.8.8:53, 2 packets"""
    return [
        rec(1737752408, 0, bytes.fromhex(
            "00112233445566778899aabb080045000039000100004011a893c0a8016808080808303d00350025d72b567801000001"
            "000000000000076578616d706c6503636f6d0000010001"
        )),
        rec(1737752409, 0, bytes.fromhex(
            "66778899aabb001122334455080045000073000100004011a85908080808c0a801680035303d005fee24567881800001"
            "000100000000076578616d706c6503636f6d0000010001076578616d706c6503636f6d00002e00010000012c00230001"
            "0d0200000e1067957b00676dee00303900deadbeefdeadbeefdeadbeefdeadbeef"
        )),
    ]


LEGACY_SECTIONS = [
    legacy_01_udp_192_168_1_100_12345_8_8_8_8_53,
    legacy_02_udp_192_168_1_101_12346_8_8_8_8_53,
    legacy_03_udp_192_168_1_102_12347_8_8_8_8_53,
    legacy_04_udp_192_168_1_103_12348_8_8_8_8_53,
    legacy_05_udp_192_168_1_104_12349_8_8_8_8_53,
]


def legacy():
    """The old LEGACY blob, byte for byte"""
    out = struct.pack("<IHHiIII", 0xa1b2c3d4, 2, 4, 0, 0, LEGACY_SNAPLEN, LEGACY_LINKTYPE)
    for section in LEGACY_SECTIONS:
        for record in section():
            out += record
    return out


def _csum(data):
    if len(data) & 1:
        data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return (~s) & 0xffff


def _build_udp(src_str, dst_str, sport, dport, payload, smac, dmac, ip_id, ttl=64):
    src = bytes(map(int, src_str.split('.')))
    dst = bytes(map(int, dst_str.split('.')))
    udp_len = 8 + len(payload)
    udp = struct.pack('!HHHH', sport, dport, udp_len, 0)
    pseudo = src + dst + struct.pack('!BBH', 0, 17, udp_len)
    udp = udp[:6] + struct.pack('!H', _csum(pseudo + udp + payload))
    ip = struct.pack('!BBHHHBBH4s4s', 0x45, 0, 20 + udp_len, ip_id, 0, ttl, 17, 0, src, dst)
    ip = ip[:10] + struct.pack('!H', _csum(ip)) + ip[12:]
    return dmac + smac + b'\x08\x00' + ip + udp + payload


def _qname(labels):
    # A dotted str, or a list of labels that are str (UTF-8 encoded) or raw bytes
    if isinstance(labels, str):
        labels = labels.split('.')
    out = b''
    for label in labels:
        raw = label if isinstance(label, bytes) else label.encode('utf-8')
        out += bytes([len(raw)]) + raw
    return out + b'\0'


def _records(pkts, ts):
    # pcap records for pkts, 10ms apart starting at ts
    out = b''
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.01
    return out


def sec_dns_query_midsave():
    # Session 10.9.27.1:49901 -> 10.9.27.2:53 (UDP):
    #   480 unique queries with no answers (plus one answer to the first) so
    #   the DNS field passes DNS_MAX_JSON_SIZE and the session is mid saved.
    #   Expect two session records.
    TS_START = 1700021700.0
    CMAC = bytes.fromhex('02aa00001b01')
    SMAC = bytes.fromhex('02aa00001b02')

    pkts = []
    for i in range(480):
        q = struct.pack('!HHHHHH', i + 1, 0x0100, 1, 0, 0, 0) + _qname('q%04d.example.com' % i) + struct.pack('!HH', 1, 1)
        pkts.append(_build_udp('10.9.27.1', '10.9.27.2', 49901, 53, q, CMAC, SMAC, 0x9101))
        if i == 0:
            a = struct.pack('!HHHHHH', 1, 0x8180, 1, 1, 0, 0) + _qname('q0000.example.com') + struct.pack('!HH', 1, 1)
            a += b'\xc0\x0c' + struct.pack('!HHIH', 1, 1, 300, 4) + bytes([10, 9, 27, 100])
            pkts.append(_build_udp('10.9.27.2', '10.9.27.1', 53, 49901, a, SMAC, CMAC, 0x9101))
    return _records(pkts, TS_START)


def sec_dns_bad_idna():
    # Session 10.9.58.1:49902 -> 10.9.58.2:53 (UDP):
    #   Query for xn--zzzzzzzzz.bad-idna.example, which isn't valid punycode, answered
    #   with a CNAME to xn--99999999.bad-idna.example (also invalid) and an A record.
    #   Expect the raw names, the A record ip and the bad-punycode tag.
    TS_START = 1700021800.0
    CMAC = bytes.fromhex('02aa00002801')
    SMAC = bytes.fromhex('02aa00002802')

    qn = _qname('xn--zzzzzzzzz.bad-idna.example')
    cn = _qname('xn--99999999.bad-idna.example')
    q = struct.pack('!HHHHHH', 0x4242, 0x0100, 1, 0, 0, 0) + qn + struct.pack('!HH', 1, 1)
    a = struct.pack('!HHHHHH', 0x4242, 0x8180, 1, 2, 0, 0) + qn + struct.pack('!HH', 1, 1)
    a += b'\xc0\x0c' + struct.pack('!HHIH', 5, 1, 300, len(cn)) + cn
    a += cn + struct.pack('!HHIH', 1, 1, 300, 4) + bytes([10, 9, 58, 100])
    pkts = [
        _build_udp('10.9.58.1', '10.9.58.2', 49902, 53, q, CMAC, SMAC, 0x9102),
        _build_udp('10.9.58.2', '10.9.58.1', 53, 49902, a, SMAC, CMAC, 0x9102),
    ]
    return _records(pkts, TS_START)


def sec_dns_utf8_names():
    # Raw UTF-8 and non-UTF-8 bytes in DNS, mDNS and LLMNR names.
    # Session 10.9.59.1:5353 -> 224.0.0.251:5353 (mDNS query, 2 questions):
    #   PTR "Andy’s MacBook Pro._airplay._tcp.local" and PTR "_airplay._tcp.local".
    #   Expect the UTF-8 name kept (lowercased) and no dns:raw-utf8 or bad-hostname tag.
    # Session 10.9.59.2:5353 -> 224.0.0.251:5353 (mDNS response, no questions):
    #   _airplay._tcp.local PTR "Café Speaker._airplay._tcp.local".
    #   Expect the UTF-8 PTR name kept (lowercased) and no dns:raw-utf8 or bad-hostname tag.
    # Session 10.9.59.3:49903 -> 10.9.59.4:53 (DNS):
    #   A query for café.example.com sent as raw UTF-8, answered 10.9.59.100.
    #   Expect café.example.com and the dns:raw-utf8 tag.
    # Session 10.9.59.3:49904 -> 10.9.59.4:53 (DNS):
    #   A query for a name with an invalid UTF-8 byte (0xff) and a control character (0x01).
    #   Expect both still escaped cat -v style and no dns:raw-utf8 tag.
    # Session 10.9.59.5:51000 -> 224.0.0.252:5355 (LLMNR):
    #   A query for "BÜRO PC", which isn't a valid hostname because of the space.
    #   Expect "büro pc" (non-ASCII lowercased too) and no dns:raw-utf8 or bad-hostname tag.
    # Session 10.9.59.3:49905 -> 10.9.59.4:53 (DNS):
    #   A query for "Café Shop.example.com" answered with CNAME ÉCOLE.example.com,
    #   MX "Mail Größe.example.com" and NS "NS Zürich.example.com".
    #   Expect every name lowercased as sent, in host.dns, host.dns.mailserver and
    #   host.dns.nameserver, and the bad-hostname and dns:raw-utf8 tags.
    # Session 10.9.59.3:49906 -> 10.9.59.4:53 (DNS):
    #   A queries for ｇoogle.com (fullwidth g) and "evil。google".com (ideographic full stop
    #   inside the first label). Expect both kept as sent, not folded to google.com or split
    #   into evil.google.com, and the dns:raw-utf8 tag.
    # Session 10.9.59.6:5353 -> 224.0.0.251:5353 (mDNS response, no questions):
    #   _airplay._tcp.local PTR to three instances: one with a right-to-left override
    #   (U+202E), one with a zero width space (U+200B) and "Family 👨‍👩‍👧 TV" (emoji joined
    #   with U+200D). Expect the first two labels escaped cat -v style and the emoji kept.
    # Session 10.9.59.3:49907 -> 10.9.59.4:53 (DNS):
    #   A query for xn--Caf-dma.example.com, punycode that decodes to Café.
    #   Expect café.example.com, dns.puny xn--caf-dma.example.com and no tags.
    TS_START = 1700021900.0
    MAC1 = bytes.fromhex('02aa00003b01')
    MAC2 = bytes.fromhex('02aa00003b02')
    MAC3 = bytes.fromhex('02aa00003b03')
    MAC4 = bytes.fromhex('02aa00003b04')
    MAC5 = bytes.fromhex('02aa00003b05')
    MAC6 = bytes.fromhex('02aa00003b06')
    MCAST = bytes.fromhex('01005e0000fb')
    LLMNR = bytes.fromhex('01005e0000fc')

    def udp(src, dst, sport, dport, payload, smac, dmac):
        return _build_udp(src, dst, sport, dport, payload, smac, dmac, 0x9103, 255)

    PTR, A, IN, CNAME, MX, NS = 12, 1, 1, 5, 15, 2
    airplay = ['_airplay', '_tcp', 'local']

    mq = struct.pack('!HHHHHH', 0, 0, 2, 0, 0, 0)
    mq += _qname(['Andy’s MacBook Pro'] + airplay) + struct.pack('!HH', PTR, IN)
    mq += _qname(airplay) + struct.pack('!HH', PTR, IN)

    speaker = _qname(['Café Speaker'] + airplay)
    mr = struct.pack('!HHHHHH', 0, 0x8400, 0, 1, 0, 0)
    mr += _qname(airplay) + struct.pack('!HHIH', PTR, IN, 4500, len(speaker)) + speaker

    cafe = _qname(['café', 'example', 'com'])
    dq = struct.pack('!HHHHHH', 0x5901, 0x0100, 1, 0, 0, 0) + cafe + struct.pack('!HH', A, IN)
    da = struct.pack('!HHHHHH', 0x5901, 0x8180, 1, 1, 0, 0) + cafe + struct.pack('!HH', A, IN)
    da += b'\xc0\x0c' + struct.pack('!HHIH', A, IN, 300, 4) + bytes([10, 9, 59, 100])

    bad = _qname([b'bad\xffname', b'ctl\x01', 'example', 'com'])
    bq = struct.pack('!HHHHHH', 0x5902, 0x0100, 1, 0, 0, 0) + bad + struct.pack('!HH', A, IN)

    lq = struct.pack('!HHHHHH', 0x5903, 0, 1, 0, 0, 0) + _qname(['BÜRO PC']) + struct.pack('!HH', A, IN)

    shop = _qname(['Café Shop', 'example', 'com'])
    ecole = _qname(['ÉCOLE', 'example', 'com'])
    mail = struct.pack('!H', 10) + _qname(['Mail Größe', 'example', 'com'])
    zurich = _qname(['NS Zürich', 'example', 'com'])
    sq = struct.pack('!HHHHHH', 0x5904, 0x0100, 1, 0, 0, 0) + shop + struct.pack('!HH', A, IN)
    sa = struct.pack('!HHHHHH', 0x5904, 0x8180, 1, 3, 0, 0) + shop + struct.pack('!HH', A, IN)
    sa += b'\xc0\x0c' + struct.pack('!HHIH', CNAME, IN, 300, len(ecole)) + ecole
    sa += b'\xc0\x0c' + struct.pack('!HHIH', MX, IN, 300, len(mail)) + mail
    sa += b'\xc0\x0c' + struct.pack('!HHIH', NS, IN, 300, len(zurich)) + zurich

    fw = struct.pack('!HHHHHH', 0x5905, 0x0100, 1, 0, 0, 0) + _qname(['ｇoogle', 'com']) + struct.pack('!HH', A, IN)
    dot = struct.pack('!HHHHHH', 0x5906, 0x0100, 1, 0, 0, 0) + _qname(['evil。google', 'com']) + struct.pack('!HH', A, IN)

    hr = struct.pack('!HHHHHH', 0, 0x8400, 0, 3, 0, 0)
    for inst in ['abc‮cod.exe', 'zero​width', 'Family \U0001F468‍\U0001F469‍\U0001F467 TV']:
        rdata = _qname([inst] + airplay)
        hr += _qname(airplay) + struct.pack('!HHIH', PTR, IN, 4500, len(rdata)) + rdata

    pq = struct.pack('!HHHHHH', 0x5907, 0x0100, 1, 0, 0, 0) + _qname('xn--Caf-dma.example.com') + struct.pack('!HH', A, IN)

    pkts = [
        udp('10.9.59.1', '224.0.0.251', 5353, 5353, mq, MAC1, MCAST),
        udp('10.9.59.2', '224.0.0.251', 5353, 5353, mr, MAC2, MCAST),
        udp('10.9.59.3', '10.9.59.4', 49903, 53, dq, MAC3, MAC4),
        udp('10.9.59.4', '10.9.59.3', 53, 49903, da, MAC4, MAC3),
        udp('10.9.59.3', '10.9.59.4', 49904, 53, bq, MAC3, MAC4),
        udp('10.9.59.5', '224.0.0.252', 51000, 5355, lq, MAC5, LLMNR),
        udp('10.9.59.3', '10.9.59.4', 49905, 53, sq, MAC3, MAC4),
        udp('10.9.59.4', '10.9.59.3', 53, 49905, sa, MAC4, MAC3),
        udp('10.9.59.3', '10.9.59.4', 49906, 53, fw, MAC3, MAC4),
        udp('10.9.59.3', '10.9.59.4', 49906, 53, dot, MAC3, MAC4),
        udp('10.9.59.6', '224.0.0.251', 5353, 5353, hr, MAC6, MCAST),
        udp('10.9.59.3', '10.9.59.4', 49907, 53, pq, MAC3, MAC4),
    ]
    return _records(pkts, TS_START)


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
    outpath = sys.argv[1] if len(sys.argv) > 1 else 'pcap/dnssec_synthetic.pcap'
    out = legacy()
    tmax = _max_ts(legacy())
    for blob in [
        sec_dns_query_midsave(),
        sec_dns_bad_idna(),
        sec_dns_utf8_names(),
    ]:
        blob, tmax = _after(blob, tmax)
        out += blob
    with open(outpath, 'wb') as f:
        f.write(out)
    print('Created ' + outpath)


if __name__ == '__main__':
    main()
