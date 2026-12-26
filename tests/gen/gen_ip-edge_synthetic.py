#!/usr/bin/env python3
# Copyright Andy Wick
# SPDX-License-Identifier: Apache-2.0
"""Regenerate tests/pcap/ip-edge_synthetic.pcap in full.

IP header and fragment edge cases that pcap/ip-frags_synthetic.pcap doesn't
have. One case per source ip, 10.79.0.<n> or fd79::<n>, each sends a UDP/53
DNS query for <case>.ipedge.test (or a GET for /<case>) to 10.79.1.1 or
fd79::1:1, so a case is found in the .test by its name.

When two fragments compete the qname has a 24 byte zone label after the
case, the first fragment seen is all 'a', the second all 'b' ('a' again
for the -s- cases, same bytes), anything filling a gap all 'g'.

The expected result is what current Linux delivers: inet_frag_queue_insert
ignores a fragment that lies wholly inside what it already has, without
looking at its bytes, and discards the whole datagram on any other overlap,
for ip4 and ip6 alike.

The udp cases, all but v4-id-vlan and the nesting ones, were checked by
replaying them at a Linux 7.0 host.

  --list    print every case with what a host delivers
  --expect  print the expected qnames and uris as json
  --check   compare pcap/ip-edge_synthetic.test with what the host delivers,
            fails when a case and the DIVERGES table below disagree

Cases, in file order:
  tcp in fragments  v4-tcp-frag-syn v6-tcp-frag-syn v4-tcp-frag-req
                    v6-tcp-frag-req, and a request sent as overlapping
                    fragments then resent whole: v4-tcp-ovl-same
                    v4-tcp-ovl-rst v6-tcp-ovl-same v6-tcp-ovl-rst
  overlap matrix    v<4|6>-ov-<s|d>-<relation> for the 13 Allen relations
                    between the first fragment A and the second B, s: same
                    bytes, d: different bytes
  odd lengths       v4-teardrop v4-oversize v4-nonmult8 v4-nonmult8-same
                    v6-nonmult8 v6-nonmult8-resent v4-zero-len v6-zero-len
                    v4-trailing v4-short-caplen
  flags, options    v4-df-mf v4-evil-bit v4-opts-later
  identity          v4-id-proto v4-id-dst v4-id-vlan v4-id-whole
                    v6-atomic-pending
  nesting           v6in4-frag v4in6-frag gre-frag
  ip6               v6-ext-hbh-dst-rt v6-ext-rt-dst v6-upper-in-second
                    v6-nested-fraghdr v6-nonext v6-plen0
  ip4 header        v4-ihl4 v4-opt-badlen v4-ver-mismatch v4-len-short
                    v4-badsum v4-ttl0
  whole fragments   v4-first-tie v6-first-tie v4-two-lasts
  last, 40 seconds  v4-id-reuse
  later

DIVERGES, capture does not show what the host delivers (see --list for the
host side of each). Capture is permissive on purpose, like tshark: where a
host would drop a datagram that was on the wire capture still puts it
together, so nearly all of these are capture showing more than Linux delivers:
  v4-tcp-ovl-same v4-tcp-ovl-rst v6-tcp-ovl-same v6-tcp-ovl-rst v4-nonmult8
  v6-nonmult8-resent v4-zero-len v6-zero-len v6-upper-in-second
  v6-nested-fraghdr v6-plen0 v4-opt-badlen v4-badsum v4-two-lasts
  v4-id-reuse
  v4-ov-d-during v4-ov-d-finishes v4-ov-d-overlappedby v4-ov-d-overlaps
  v4-ov-d-starts v4-ov-s-during v4-ov-s-finishes v4-ov-s-overlappedby
  v4-ov-s-overlaps v4-ov-s-starts v6-ov-d-during v6-ov-d-finishes
  v6-ov-d-overlappedby v6-ov-d-overlaps v6-ov-d-starts v6-ov-s-during
  v6-ov-s-finishes v6-ov-s-overlappedby v6-ov-s-overlaps v6-ov-s-starts

Run from the tests directory:  python3 gen/gen_ip-edge_synthetic.py
"""

import json
import re
import struct
import sys

CMAC = bytes.fromhex('020000007901')
SMAC = bytes.fromhex('020000007902')
DST4 = bytes([10, 79, 1, 1])
DST6 = bytes.fromhex('fd79' + '00' * 11) + b'\x01\x00\x01'
SUFFIX = '.ipedge.test'


def csum(data):
    if len(data) & 1:
        data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return (~s) & 0xffff


def src4(n):
    return bytes([10, 79, 0, n])


def src6(n):
    return bytes.fromhex('fd79' + '00' * 12) + struct.pack('>H', n)


def pseudo(src, dst, proto, n):
    if len(src) == 16:
        return src + dst + struct.pack('>IxxxB', n, proto)
    return src + dst + struct.pack('>BBH', 0, proto, n)


def dns_query(name, size=None):
    """A query for name, with size padded by an EDNS0 padding option so the udp datagram
    is exactly size bytes."""
    qname = b''.join(bytes([len(p)]) + p for p in name.encode().split(b'.')) + b'\0'
    dns = struct.pack('>HHHHHH', 0x1234, 0x0100, 1, 0, 0, 1 if size else 0) + qname + struct.pack('>HH', 1, 1)
    if size:
        pad = size - 8 - len(dns) - 15
        assert pad >= 0, name
        dns += b'\0' + struct.pack('>HHIH', 41, 4096, 0, 4 + pad) + struct.pack('>HH', 12, pad) + b'\0' * pad
    return dns


def udp(src, dst, payload, sport=40000):
    hdr = struct.pack('>HHHH', sport, 53, 8 + len(payload), 0)
    c = csum(pseudo(src, dst, 17, 8 + len(payload)) + hdr + payload) or 0xffff
    return hdr[:6] + struct.pack('>H', c) + payload


def query(src, dst, name, size=96):
    # 96 bytes unless told otherwise, so the cases can cut it at fixed offsets
    return udp(src, dst, dns_query(name + SUFFIX, size))


def eth(v6, vlan=None):
    tag = struct.pack('>HH', 0x8100, vlan) if vlan else b''
    return SMAC + CMAC + tag + (b'\x86\xdd' if v6 else b'\x08\x00')


def ip4(src, dst, data, proto=17, ipid=0, off=0, more=False, opts=b'', flags=0, ttl=64, ver=4, ihl=None, totlen=None, badsum=False, trail=b'', vlan=None):
    """One ip4 packet, off is the fragment offset in bytes."""
    hlen = 20 + len(opts)
    ip = struct.pack('>BBHHHBBH4s4s', ver << 4 | (hlen // 4 if ihl is None else ihl), 0,
                     hlen + len(data) if totlen is None else totlen, ipid,
                     flags | (0x2000 if more else 0) | (off // 8), ttl, proto, 0, src, dst) + opts
    c = csum(ip) ^ (0x5555 if badsum else 0)
    ip = ip[:10] + struct.pack('>H', c) + ip[12:]
    return eth(False, vlan) + ip + data + trail


def ext(nxt, body=b'\x01\x04\0\0\0\0'):
    # an 8 byte hop by hop, destination options or routing header, PadN by default
    return struct.pack('>BB', nxt, 0) + body


def ip6(src, dst, data, nxt=17, pre=(), frag=None, plen=None):
    """One ip6 packet. pre is the extension header types before the fragment header,
    frag is (id, offset in bytes, more) or None for no fragment header."""
    chain = list(pre) + ([44] if frag else []) + [nxt]
    hdrs = b''
    for i, t in enumerate(chain[:-1]):
        if t == 44:
            hdrs += struct.pack('>BBHI', chain[i + 1], 0, (frag[1] // 8) << 3 | (1 if frag[2] else 0), frag[0])
        elif t == 43:
            hdrs += ext(chain[i + 1], b'\xfd\x00\0\0\0\0')
        else:
            hdrs += ext(chain[i + 1])
    ip = struct.pack('>IHBB', 0x60000000, len(hdrs) + len(data) if plen is None else plen, chain[0], 64) + src + dst
    return eth(True) + ip + hdrs + data


def linux_defrag(frags, v6):
    """What Linux reassembles from fragments (offset, data, more) seen in this order,
    None when the datagram is discarded or never completes. From ip_frag_queue,
    ip6_frag_queue and inet_frag_queue_insert."""
    runs = []       # [start, end], a run only grows when a fragment lands right at the tail
    pieces = []
    qlen = 0
    last_in = False
    tail = None     # (end of the last fragment added at the tail, its run)
    for off, data, more in frags:
        end = off + len(data)
        if not more:
            if end < qlen or (last_in and end != qlen):
                return None
            last_in = True
            qlen = end
        else:
            if end & 7:
                if v6:
                    continue        # dropped with an icmp parameter problem, the queue stays
                end &= ~7
                data = data[:end - off]
            if end > qlen:
                if last_in:
                    return None
                qlen = end
        if end == off:
            return None
        if tail is None:
            runs.append([off, end])
            tail = (end, runs[-1])
        elif tail[0] < end:
            if off < tail[0]:
                return None
            if off == tail[0]:
                tail[1][1] = end
                tail = (end, tail[1])
            else:
                runs.append([off, end])
                tail = (end, runs[-1])
        else:
            hit = [r for r in runs if not (end <= r[0] or off >= r[1])]
            if hit:
                if off >= hit[0][0] and end <= hit[0][1]:
                    continue        # duplicate, ignored
                return None
            runs.append([off, end])
        pieces.append((off, data))
    if not last_in:
        return None
    out = bytearray(qlen)
    have = bytearray(qlen)
    for off, data in pieces:
        out[off:off + len(data)] = data
        have[off:off + len(data)] = b'\x01' * len(data)
    return bytes(out) if all(have) else None


class Case:
    def __init__(self, n, name, v6):
        self.n, self.name, self.v6 = n, name, v6
        self.src = src6(n) if v6 else src4(n)
        self.dst = DST6 if v6 else DST4
        self.id = (0x6000 if v6 else 0x5000) + n
        self.pkts = []
        self.dns = []       # qnames the host application receives
        self.uri = []       # uris the host application receives
        self.host = ''
        self.gap = 0        # seconds before the last packet

    def frag(self, off, data, more, **kw):
        if self.v6:
            return ip6(self.src, self.dst, data, frag=(self.id, off, more), **kw)
        return ip4(self.src, self.dst, data, ipid=self.id, off=off, more=more, **kw)

    def add(self, frags, **kw):
        # frags: (offset, data, more)
        for off, data, more in frags:
            self.pkts.append(self.frag(off, data, more, **kw))

    def whole(self, name=None):
        return query(self.src, self.dst, name or self.name)

    def sees(self, *names):
        self.dns = [(n or self.name) + SUFFIX for n in names] if names else [self.name + SUFFIX]


def pieces(data, sizes):
    """Cut data into (offset, data, more), the last piece takes what is left."""
    out = []
    off = 0
    for s in list(sizes) + [len(data)]:
        if off >= len(data):
            break
        out.append((off, data[off:off + s], off + s < len(data)))
        off += s
    return out


CASES = []


def case(name, host, v6=None):
    def deco(fn):
        CASES.append((name, host, name.startswith('v6') if v6 is None else v6, fn))
        return fn
    return deco


# ---------------------------------------------------------------------------
# TCP carried in fragments

def tcpseg(c, d, flags, seq, ack, data=b'', opts=b''):
    src, dst = (c.src, c.dst) if d == 0 else (c.dst, c.src)
    sp, dp = (40000 + c.n, 80) if d == 0 else (80, 40000 + c.n)
    isn = (0x10000000, 0x20000000)
    tcp = struct.pack('>HHIIBBHHH', sp, dp, isn[d] + seq, isn[d ^ 1] + ack if flags & 16 else 0,
                      (20 + len(opts)) // 4 << 4, flags, 0xffff, 0, 0) + opts + data
    c16 = csum(pseudo(src, dst, 6, len(tcp)) + tcp)
    return tcp[:16] + struct.pack('>H', c16) + tcp[18:]


def tcppkt(c, d, tcp, cuts=None, alter=None):
    """Packets for one segment, cuts is the fragment sizes or None for one packet."""
    c.tid = getattr(c, 'tid', 0) + 1
    src, dst = (c.src, c.dst) if d == 0 else (c.dst, c.src)
    frags = alter(tcp) if alter else (pieces(tcp, cuts) if cuts else None)
    out = []
    if frags is None:
        out.append(ip6(src, dst, tcp, nxt=6) if c.v6 else ip4(src, dst, tcp, proto=6, ipid=c.tid, flags=0x4000))
    for off, data, more in frags or []:
        if c.v6:
            out.append(ip6(src, dst, data, nxt=6, frag=(c.id + c.tid, off, more)))
        else:
            out.append(ip4(src, dst, data, proto=6, ipid=c.id + c.tid, off=off, more=more))
    if d == 1:
        out = [p[6:12] + p[0:6] + p[12:] for p in out]
    c.pkts += out


RESP = b'HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n'
SYNOPTS = b'\x02\x04\x05\xb4\x01\x03\x03\x07\x04\x02\x01\x01'


def tcpflow(c, syncuts=None, reqcuts=None, decoy=None):
    def req(zone):
        return ('GET /%s%s HTTP/1.1\r\nHost: %s%s\r\n\r\n' % (c.name, '/' + zone if zone else '', c.name, SUFFIX)).encode()

    r = req('aaaaaaaa' if decoy else '')
    n = len(r)
    tcppkt(c, 0, tcpseg(c, 0, 2, 0, 0, opts=SYNOPTS), syncuts)
    tcppkt(c, 1, tcpseg(c, 1, 18, 0, 1, opts=SYNOPTS))
    tcppkt(c, 0, tcpseg(c, 0, 16, 1, 1))
    if decoy:
        tcppkt(c, 0, tcpseg(c, 0, 24, 1, 1, req('bbbbbbbb')), alter=decoy)
    tcppkt(c, 0, tcpseg(c, 0, 24, 1, 1, r), reqcuts)
    tcppkt(c, 1, tcpseg(c, 1, 24, 1, 1 + n, RESP))
    tcppkt(c, 0, tcpseg(c, 0, 17, 1 + n, 1 + len(RESP)))
    tcppkt(c, 1, tcpseg(c, 1, 17, 1 + len(RESP), 2 + n))
    tcppkt(c, 0, tcpseg(c, 0, 16, 2 + n, 2 + len(RESP)))
    c.uri = ['%s%s/%s%s' % (c.name, SUFFIX, c.name, '/aaaaaaaa' if decoy else '')]


@case('v4-tcp-frag-syn', 'a SYN whose first fragment has only 8 bytes of the tcp header is reassembled, the request is delivered')
def _(c):
    tcpflow(c, syncuts=[8])


@case('v6-tcp-frag-syn', 'a SYN in two fragments, the whole base tcp header in the first, the request is delivered')
def _(c):
    tcpflow(c, syncuts=[24])


@case('v4-tcp-frag-req', 'the request segment in three fragments, the first only 8 bytes, delivered')
def _(c):
    tcpflow(c, reqcuts=[8, 32])


@case('v6-tcp-frag-req', 'the request segment in three fragments, delivered')
def _(c):
    tcpflow(c, reqcuts=[24, 32])


def ovl(rst):
    def alter(tcp):
        second = tcp[8:]
        if rst:
            # the overlapping bytes turn PSH|ACK into RST
            second = second[:5] + b'\x04' + second[6:]
        return [(0, tcp[:16], True), (8, second, False)]
    return alter


@case('v4-tcp-ovl-same', 'a /bbbbbbbb request in fragments that overlap with the same bytes is discarded, the resent /aaaaaaaa one is delivered')
def _(c):
    tcpflow(c, decoy=ovl(False))


@case('v4-tcp-ovl-rst', 'a /bbbbbbbb request whose second fragment rewrites the tcp flags to RST is discarded, /aaaaaaaa is delivered')
def _(c):
    tcpflow(c, decoy=ovl(True))


@case('v6-tcp-ovl-same', 'a /bbbbbbbb request in fragments that overlap with the same bytes is discarded, the resent /aaaaaaaa one is delivered')
def _(c):
    tcpflow(c, decoy=ovl(False))


@case('v6-tcp-ovl-rst', 'a /bbbbbbbb request whose second fragment rewrites the tcp flags to RST is discarded, /aaaaaaaa is delivered')
def _(c):
    tcpflow(c, decoy=ovl(True))


# ---------------------------------------------------------------------------
# Overlap matrix

RELATIONS = [
    ('before', (0, 8), (16, 24)),
    ('meets', (0, 8), (8, 24)),
    ('overlaps', (0, 16), (8, 24)),
    ('starts', (0, 8), (0, 24)),
    ('during', (8, 16), (0, 24)),
    ('finishes', (16, 24), (0, 24)),
    ('equals', (0, 24), (0, 24)),
    ('after', (16, 24), (0, 8)),
    ('metby', (8, 24), (0, 8)),
    ('overlappedby', (8, 24), (0, 16)),
    ('startedby', (0, 24), (0, 8)),
    ('contains', (0, 24), (8, 16)),
    ('finishedby', (0, 24), (16, 24)),
]
Z0, ZLEN = 48, 24


def zoned(c, zone):
    # udp header 8, dns header 12, a 26 byte case label and the zone label put the zone at byte 48
    return query(c.src, c.dst, c.name.ljust(26, '-') + '.' + zone, None)


def zone_case(c, parts):
    """parts: (start, end, fill) inside the zone in arrival order. The fragments before
    and after the zone are seen first and last. Returns the zone the host sees or None."""
    covered = set()
    zfrags = []
    for a, b, ch in parts:
        zfrags.append((Z0 + a, ch * (b - a), True))
        covered.update(range(a, b))
    for i in range(0, ZLEN, 8):
        if i not in covered:
            zfrags.append((Z0 + i, 'g' * 8, True))

    def arrival(dgram):
        return [(0, dgram[:Z0], True)] + [(o, d.encode(), m) for o, d, m in zfrags] + [(Z0 + ZLEN, dgram[Z0 + ZLEN:], False)]

    got = linux_defrag(arrival(zoned(c, 'x' * ZLEN)), c.v6)
    sees = got[Z0:Z0 + ZLEN].decode() if got else None
    # the udp checksum, in the first fragment, is the one for what the host reassembles
    c.add(arrival(zoned(c, sees or 'x' * ZLEN)))
    c.dns = [c.name.ljust(26, '-') + '.' + sees + SUFFIX] if sees else []
    return sees


def add_overlaps():
    for v in (4, 6):
        for mode in 'sd':
            for rel, a, b in RELATIONS:
                if mode == 'd' and rel in ('before', 'meets', 'after', 'metby'):
                    continue
                CASES.append(('v%d-ov-%s-%s' % (v, mode, rel),
                              'A %s B, %s bytes' % (rel, 'same' if mode == 's' else 'different'), v == 6,
                              lambda c, a=a, b=b, mode=mode: zone_case(c, [a + ('a',), b + ('a' if mode == 's' else 'b',)])))


add_overlaps()


# ---------------------------------------------------------------------------
# Odd lengths

def model(c, frags, **kw):
    """Add the fragments and expect what the Linux model reassembles."""
    c.add(frags, **kw)
    if linux_defrag(frags, c.v6) is not None:
        c.sees()


@case('v4-teardrop', 'a last fragment that ends inside an earlier one, discarded')
def _(c):
    d = c.whole()
    model(c, [(0, d[:56], True), (48, d[48:52], False)])


@case('v4-oversize', 'a last fragment that ends past 65535, never completes')
def _(c):
    d = c.whole()
    model(c, pieces(d, [32, 32])[:-1] + [(65528, d[64:] + b'\0' * 16, False)])


def nonmult8(c, junk, resend=False):
    d = c.whole()
    odd = d[32:40] + (junk or d[40:44])
    frags = [(0, d[:32], True), (32, odd, True)] + ([(32, d[32:40], True)] if resend else []) + [(40, d[40:], False)]
    model(c, frags)


@case('v4-nonmult8', 'a middle fragment of 12 bytes is cut back to 8, its 4 junk bytes are not used, delivered')
def _(c):
    nonmult8(c, b'JUNK')


@case('v4-nonmult8-same', 'a middle fragment of 12 bytes is cut back to 8, its last 4 bytes match the next fragment, delivered')
def _(c):
    nonmult8(c, None)


@case('v6-nonmult8', 'a middle fragment of 12 bytes is dropped with an icmp error, never completes')
def _(c):
    nonmult8(c, b'JUNK')


@case('v6-nonmult8-resent', 'a middle fragment of 12 bytes is dropped, the 8 byte one sent after it completes the datagram')
def _(c):
    nonmult8(c, b'JUNK', True)


def zero_len(c):
    d = c.whole()
    model(c, [(0, d[:32], True), (32, b'', True), (32, d[32:64], True), (64, d[64:], False)])


@case('v4-zero-len', 'a fragment with no data discards the datagram, the fragments after it never complete')
def _(c):
    zero_len(c)


@case('v6-zero-len', 'a fragment with no data discards the datagram, the fragments after it never complete')
def _(c):
    zero_len(c)


@case('v4-trailing', 'six bytes after the ip total length of every fragment are not part of it, delivered')
def _(c):
    c.add(pieces(c.whole(), [32, 32]), trail=b'\xee' * 6)
    c.sees()


@case('v4-short-caplen', 'a fragment whose ip total length is more than the bytes on the wire is dropped, never completes')
def _(c):
    d = c.whole()
    f = pieces(d, [32, 32])
    c.add(f[:1])
    c.pkts.append(c.frag(32, d[32:64], True, totlen=20 + 40))
    c.add(f[2:])


# ---------------------------------------------------------------------------
# Flags and options

@case('v4-df-mf', "don't fragment set on every fragment, delivered")
def _(c):
    c.add(pieces(c.whole(), [32, 32]), flags=0x4000)
    c.sees()


@case('v4-evil-bit', 'the reserved flag set on every fragment, delivered')
def _(c):
    c.add(pieces(c.whole(), [32, 32]), flags=0x8000)
    c.sees()


@case('v4-opts-later', 'ip options only in the second fragment, the header is the first one, delivered')
def _(c):
    f = pieces(c.whole(), [32, 32])
    c.add(f[:1])
    c.add(f[1:2], opts=b'\x01\x01\x01\x01')
    c.add(f[2:])
    c.sees()


# ---------------------------------------------------------------------------
# Identity, what makes two fragments part of the same datagram

@case('v4-id-proto', 'a udp and an icmp datagram with the same addresses and id, interleaved, are two datagrams, both delivered')
def _(c):
    d = c.whole()
    echo = struct.pack('>BBHHH', 8, 0, 0, 0x7979, 1) + b'E' * (len(d) - 8)
    echo = echo[:2] + struct.pack('>H', csum(echo)) + echo[4:]
    for u, i in zip(pieces(d, [32, 32]), pieces(echo, [32, 32])):
        c.add([u])
        c.add([i], proto=1)
    c.sees()


@case('v4-id-dst', 'two datagrams with the same source and id to different destinations, interleaved, both delivered')
def _(c):
    dst2 = bytes([10, 79, 1, 2])
    d1, d2 = c.whole(), query(c.src, dst2, c.name + '-b')
    for a, b in zip(pieces(d1, [32, 32]), pieces(d2, [32, 32])):
        c.add([a])
        c.pkts.append(ip4(c.src, dst2, b[1], ipid=c.id, off=b[0], more=b[2]))
    c.sees(None, c.name + '-b')


@case('v4-id-vlan', 'the same addresses and id on vlan 100 and vlan 200, two networks, interleaved, each host gets its own')
def _(c):
    d1, d2 = c.whole(), c.whole(c.name + '-b')
    for a, b in zip(pieces(d1, [32, 32]), pieces(d2, [32, 32])):
        c.add([a], vlan=100)
        c.add([b], vlan=200)
    c.sees(None, c.name + '-b')


@case('v4-id-whole', 'an unfragmented packet with the id of a datagram still being reassembled, both delivered')
def _(c):
    f = pieces(c.whole(), [32, 32])
    c.add(f[:1])
    c.pkts.append(ip4(c.src, c.dst, c.whole(c.name + '-b'), ipid=c.id))
    c.add(f[1:])
    c.sees(None, c.name + '-b')


@case('v6-atomic-pending', 'an atomic fragment with the id of a datagram still being reassembled is handled on its own, both delivered')
def _(c):
    f = pieces(c.whole(), [32, 32])
    c.add(f[:1])
    c.add([(0, c.whole(c.name + '-b'), False)])
    c.add(f[1:])
    c.sees(None, c.name + '-b')


# ---------------------------------------------------------------------------
# Nesting, fragments inside a tunnel whose packets are fragmented too

def nested(c, inner, outer, cut):
    c.sees()
    for n, p in enumerate(inner):
        for off, data, more in pieces(p[14:], [cut] * 8):
            c.pkts.append(outer(n, off, data, more))


@case('v6in4-frag', 'ip6 fragments in ip4 (protocol 41) packets that are fragmented, delivered', False)
def _(c):
    s6 = src6(c.n)
    inner = [ip6(s6, DST6, d, frag=(c.id, off, more)) for off, d, more in pieces(query(s6, DST6, c.name), [32, 32])]
    nested(c, inner, lambda n, off, d, more: ip4(c.src, c.dst, d, proto=41, ipid=c.id + n, off=off, more=more), 40)


@case('v4in6-frag', 'ip4 fragments in ip6 (next header 4) packets that are fragmented, delivered', True)
def _(c):
    s4 = src4(c.n)
    inner = [ip4(s4, DST4, d, ipid=c.id, off=off, more=more) for off, d, more in pieces(query(s4, DST4, c.name), [32, 32])]
    nested(c, inner, lambda n, off, d, more: ip6(c.src, c.dst, d, nxt=4, frag=(c.id + n, off, more)), 24)


@case('gre-frag', 'ip4 fragments in gre packets that are fragmented, delivered', False)
def _(c):
    inner = [b'\0' * 14 + b'\0\0\x08\x00' + ip4(c.src, c.dst, d, ipid=c.id, off=off, more=more)[14:]
             for off, d, more in pieces(c.whole(), [32, 32])]
    gsrc, gdst = bytes([10, 79, 2, c.n]), bytes([10, 79, 3, 1])
    nested(c, inner, lambda n, off, d, more: ip4(gsrc, gdst, d, proto=47, ipid=c.id + n, off=off, more=more), 24)


# ---------------------------------------------------------------------------
# ip6

@case('v6-ext-hbh-dst-rt', 'hop by hop, destination options and routing headers before the fragment header, delivered')
def _(c):
    c.add(pieces(c.whole(), [32, 32]), pre=(0, 60, 43))
    c.sees()


@case('v6-ext-rt-dst', 'routing then destination options headers before the fragment header, delivered')
def _(c):
    c.add(pieces(c.whole(), [32, 32]), pre=(43, 60))
    c.sees()


@case('v6-upper-in-second', 'the first fragment has only a destination options header, the udp header is in the second, dropped (RFC 7112)')
def _(c):
    d = ext(17) + c.whole()
    c.add([(0, d[:8], True), (8, d[8:], False)], nxt=60)


@case('v6-nested-fraghdr', 'the reassembled datagram starts with another fragment header, dropped')
def _(c):
    d = struct.pack('>BBHI', 17, 0, 0, 0x7777) + c.whole()
    c.add(pieces(d, [40, 32]), nxt=44)


@case('v6-nonext', 'next header 59, no next header, what follows is not a datagram')
def _(c):
    c.pkts.append(ip6(c.src, c.dst, c.whole(), nxt=59))


@case('v6-plen0', 'payload length 0 with a datagram after the header, the packet ends at the header')
def _(c):
    # Also what segmentation offload leaves in a packet captured on the host sending it
    c.pkts.append(ip6(c.src, c.dst, c.whole(), plen=0))


# ---------------------------------------------------------------------------
# ip4 header

@case('v4-ihl4', 'header length 4, dropped')
def _(c):
    c.pkts.append(ip4(c.src, c.dst, c.whole(), ipid=c.id, ihl=4))


@case('v4-opt-badlen', 'a record route option longer than the header, dropped')
def _(c):
    c.pkts.append(ip4(c.src, c.dst, c.whole(), ipid=c.id, opts=b'\x07\xff\x04\x00'))


@case('v4-ver-mismatch', 'version 6 in an ip4 frame, dropped')
def _(c):
    c.pkts.append(ip4(c.src, c.dst, c.whole(), ipid=c.id, ver=6))


@case('v4-len-short', 'total length 16, less than the header, dropped')
def _(c):
    c.pkts.append(ip4(c.src, c.dst, c.whole(), ipid=c.id, totlen=16))


@case('v4-badsum', 'bad ip header checksum, dropped')
def _(c):
    c.pkts.append(ip4(c.src, c.dst, c.whole(), ipid=c.id, badsum=True))


@case('v4-ttl0', 'ttl 0 on arrival is still delivered, ttl only stops forwarding')
def _(c):
    c.pkts.append(ip4(c.src, c.dst, c.whole(), ipid=c.id, ttl=0))
    c.sees()


# ---------------------------------------------------------------------------

# ---------------------------------------------------------------------------
# A choice between whole fragments, at the start and at the end of the datagram. The
# overlap matrix only has competing fragments in the middle. These are also what the
# viewer has to rebuild the same way as capture, see tests/api-sessions.t.

def first_tie(c):
    # the labels are the same length, they differ in the last byte, which is in the first 40
    d1, d2 = c.whole(c.name + '--'), c.whole(c.name + '-b')
    frags = [(0, d1[:40], True), (0, d2[:40], True), (40, d1[40:], False)]
    c.add(frags)
    if linux_defrag(frags, c.v6) == d1:
        c.sees(c.name + '--')


@case('v4-first-tie', 'two first fragments with different bytes, the second is inside what is held and ignored, the first is delivered')
def _(c):
    first_tie(c)


@case('v6-first-tie', 'two first fragments with different bytes, the second is inside what is held and ignored, the first is delivered')
def _(c):
    first_tie(c)


@case('v4-two-lasts', 'two last fragments that end in different places, then the first fragment, the ends disagree so it is discarded')
def _(c):
    da, db = zoned(c, 'a' * ZLEN), zoned(c, 'a' * 8 + 'b' * 16)
    frags = [(Z0 + 8, da[Z0 + 8:], False), (Z0 + 8, db[Z0 + 8:] + b'\0' * 8, False), (0, da[:Z0 + 8], True)]
    model(c, frags)


@case('v4-id-reuse', 'a lone first fragment, then 40 seconds later (ipfrag_time is 30) a datagram that uses the id again, delivered')
def _(c):
    c.add([(0, b'\x9c\x40\x00\x35' + b'S' * 28, True)])
    c.gap = 40
    c.add(pieces(c.whole(), [32, 32]))
    c.sees()


# Cases where capture does not show what the host delivers, kept in sync by hand with
# what the .test has: case -> what capture does
DIVERGES = {
    'v4-tcp-ovl-same': 'permissive, reassembled, the fragment with the lowest offset wins and the first seen when they start together, like tshark',
    'v4-tcp-ovl-rst': 'permissive, reassembled, the fragment with the lowest offset wins and the first seen when they start together, like tshark',
    'v6-tcp-ovl-same': 'permissive, reassembled, the fragment with the lowest offset wins and the first seen when they start together, like tshark',
    'v6-tcp-ovl-rst': 'permissive, reassembled, the fragment with the lowest offset wins and the first seen when they start together, like tshark',
    'v4-nonmult8': 'permissive, reassembled with the 4 junk bytes, the lower offset wins, like tshark',
    'v6-nonmult8-resent': 'permissive, reassembled with the 12 byte fragment, its junk bytes win, like tshark',
    'v4-zero-len': 'reassembled, the empty fragment is ignored',
    'v6-zero-len': 'reassembled, the empty fragment is ignored',
    'v6-upper-in-second': 'reassembled',
    'v6-plen0': 'parsed, a length of 0 is taken as segmentation offload and the packet as all there is',
    'v6-nested-fraghdr': 'reassembled',
    'v4-opt-badlen': 'parsed, ip options are not looked at',
    'v4-badsum': 'parsed, the ip checksum is not checked',
    'v4-two-lasts': 'permissive, reassembled, the first last fragment seen says where the datagram ends, like tshark',
    'v4-id-reuse': 'not parsed, fragsTimeout is 480 seconds so the stale first fragment is still held and wins',
    'v4-ov-d-during': 'permissive, reassembled, the fragment with the lowest offset wins and the first seen when they start together, like tshark',
    'v4-ov-d-finishes': 'permissive, reassembled, the fragment with the lowest offset wins and the first seen when they start together, like tshark',
    'v4-ov-d-overlappedby': 'permissive, reassembled, the fragment with the lowest offset wins and the first seen when they start together, like tshark',
    'v4-ov-d-overlaps': 'permissive, reassembled, the fragment with the lowest offset wins and the first seen when they start together, like tshark',
    'v4-ov-d-starts': 'permissive, reassembled, the fragment with the lowest offset wins and the first seen when they start together, like tshark',
    'v4-ov-s-during': 'permissive, reassembled, the fragment with the lowest offset wins and the first seen when they start together, like tshark',
    'v4-ov-s-finishes': 'permissive, reassembled, the fragment with the lowest offset wins and the first seen when they start together, like tshark',
    'v4-ov-s-overlappedby': 'permissive, reassembled, the fragment with the lowest offset wins and the first seen when they start together, like tshark',
    'v4-ov-s-overlaps': 'permissive, reassembled, the fragment with the lowest offset wins and the first seen when they start together, like tshark',
    'v4-ov-s-starts': 'permissive, reassembled, the fragment with the lowest offset wins and the first seen when they start together, like tshark',
    'v6-ov-d-during': 'permissive, reassembled, the fragment with the lowest offset wins and the first seen when they start together, like tshark',
    'v6-ov-d-finishes': 'permissive, reassembled, the fragment with the lowest offset wins and the first seen when they start together, like tshark',
    'v6-ov-d-overlappedby': 'permissive, reassembled, the fragment with the lowest offset wins and the first seen when they start together, like tshark',
    'v6-ov-d-overlaps': 'permissive, reassembled, the fragment with the lowest offset wins and the first seen when they start together, like tshark',
    'v6-ov-d-starts': 'permissive, reassembled, the fragment with the lowest offset wins and the first seen when they start together, like tshark',
    'v6-ov-s-during': 'permissive, reassembled, the fragment with the lowest offset wins and the first seen when they start together, like tshark',
    'v6-ov-s-finishes': 'permissive, reassembled, the fragment with the lowest offset wins and the first seen when they start together, like tshark',
    'v6-ov-s-overlappedby': 'permissive, reassembled, the fragment with the lowest offset wins and the first seen when they start together, like tshark',
    'v6-ov-s-overlaps': 'permissive, reassembled, the fragment with the lowest offset wins and the first seen when they start together, like tshark',
    'v6-ov-s-starts': 'permissive, reassembled, the fragment with the lowest offset wins and the first seen when they start together, like tshark',
}


def cases():
    out = []
    for n, (name, host, v6, fn) in enumerate(CASES, 1):
        c = Case(n, name, v6)
        c.host = host
        fn(c)
        out.append(c)
    return out


def addr(b):
    if len(b) == 4:
        return '.'.join(map(str, b))
    return 'fd79::%x' % struct.unpack('>H', b[14:])[0]


def check(path):
    """Compare a .test made from the pcap with what the host delivers."""
    with open(path) as fh:
        sessions = [s['body'] for s in json.load(fh)['sessions3']]
    names = set()
    uris = set()
    for b in sessions:
        names.update(re.findall(r'[a-z0-9-]+(?:\.[a-z0-9-]+)*' + re.escape(SUFFIX), json.dumps(b.get('dns', ''))))
        uris.update(b.get('http', {}).get('uri', []))
    wrong = 0
    for c in cases():
        got = sorted(n for n in names if n.split('.')[0].rstrip('-') in (c.name, c.name + '-b'))
        goturi = sorted(u for u in uris if u.startswith(c.name + SUFFIX + '/'))
        diffs = []
        if got != sorted(c.dns):
            diffs.append('dns %s not %s' % (got or 'nothing', sorted(c.dns) or 'nothing'))
        if goturi != sorted(c.uri):
            diffs.append('uri %s not %s' % (goturi, c.uri))
        if bool(diffs) != (c.name in DIVERGES):
            wrong += 1
            print('%-22s %s' % (c.name, '; '.join(diffs) if diffs else 'agrees with the host now, take it out of DIVERGES'))
    print('%d cases, %d diverge, %d not as DIVERGES says' % (len(CASES), len(DIVERGES), wrong))
    return wrong


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    cs = cases()
    if '--check' in sys.argv:
        sys.exit(1 if check(args[0] if args else 'pcap/ip-edge_synthetic.test') else 0)
    if '--list' in sys.argv:
        for c in cs:
            print('%-24s %s%s' % (c.name, c.host, '   DIVERGES: ' + DIVERGES[c.name] if c.name in DIVERGES else ''))
        return
    if '--expect' in sys.argv:
        print(json.dumps([{'case': c.name, 'ip': addr(c.src), 'dns': c.dns, 'uri': c.uri} for c in cs], indent=1))
        return
    outpath = args[0] if args else 'pcap/ip-edge_synthetic.pcap'
    out = struct.pack('<IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 65535, 1)
    ts = 1700000000.0
    for c in cs:
        for i, p in enumerate(c.pkts):
            if i == 1:
                ts += c.gap
            sec = int(ts)
            out += struct.pack('<IIII', sec, int(round((ts - sec) * 1e6)), len(p), len(p)) + p
            ts += 0.001
        ts += 0.01
    with open(outpath, 'wb') as fh:
        fh.write(out)
    print('Created %s, %d cases' % (outpath, len(cs)))


if __name__ == '__main__':
    main()
