#!/usr/bin/env python3
# Copyright Andy Wick
# SPDX-License-Identifier: Apache-2.0
"""Regenerate tests/pcap/tcp-edge_synthetic.pcap in full.

TCP reassembly edge cases, one connection per case. Every case is an HTTP
GET for /<case> from its own client ip, 10.78.0.<n>:40000+<n> to
10.78.255.1:80, so a case is found in the .test by its uri.

When two copies of the same sequence space compete the request has a zone,
/<case>/<zone>, and the copies differ: the first one seen is all 'a', the
second all 'b', anything filling a gap all 'g'. The Host header starts with
the zone a current Linux host delivers to the application, so in the .test
uri  <host sees>.<case>.tcp.test/<case>/<arkime saw>  the two ends agree
when capture reassembled what the host did.

The host side was checked by replaying the client packets at a Linux 7.0
listener, all but decoy-ttl1, rst-exact-ttl1, decoy-window and the one sided
and split handshake cases, which can't be replayed that way. Data on a SYN
counts when the server in the pcap acks it: the cases where it does were
replayed at a fast open listener and syn-data-unacked and syn-data-decoy at
one without fast open. Linux acks all of the SYN data or none of it and
never takes SYN data without fast open, so tfo-syn-partial,
syn-data-late-ack and synack-data-syn-unacked are what the acks in the pcap
say, not something replayed.

  --list    print every case with what a host delivers
  --expect  print the expected client and server streams as json
  --check   compare pcap/tcp-edge_synthetic.test with what the host delivers,
            fails when a case and the DIVERGES table below disagree

Cases, in file order:
  handshake data  tfo-syn-data tfo-syn-half syn-data-unacked tfo-synack-data
                  synack-data-plain synack-data-syn-unacked syn-dup-diff
                  syn-data-decoy tfo-syn-partial
                  tfo-onesided-client syn-data-onesided-resent syn-data-alone
                  syn-data-rst synack-data-rst syn-data-late-ack
                  syn-data-ignored syn-second-isn syn-isn-flood
  overlap matrix  ov-<q|d>-<relation> for the 13 Allen relations between the
                  first segment A and the second segment B. q: A and B are
                  queued behind a gap that is filled last, d: the bytes before
                  A arrive first. ov-chain has three segments.
  sequence space  isn-max isn-zero wrap-ooo wrap-retrans wrap-overlap far-ahead
                  far-behind
  decoys          a segment the host drops, seen before the real one:
                  decoy-badsum decoy-ttl1 decoy-noack decoy-doff-small
                  decoy-doff-big decoy-paws decoy-window
  rst and fin     rst-inwindow rst-exact-ttl1 rst-data fin-data data-on-fin-seq
                  data-past-fin fin-before-data half-close simul-close fin-flood
                  rst-flood
  handshakes      split-4whs split-5whs simul-open onesided-client
                  onesided-server
  urgent          urg-oob urg-past urg-zero
  segmentation    seg-1byte seg-1byte-rev ooo-over-limit resegment keepalive
                  zwp pipeline
  options         opt-len0 opt-overrun opt-40 sack-empty wscale-15 ts-reorder

DIVERGES, capture does not show what the host delivers (see --list for the
host side of each). Capture is permissive on purpose, like tshark: where a
host would drop or ignore something that was on the wire capture still shows
it, so most of these are capture showing more than Linux delivers:
  decoy-badsum decoy-ttl1 decoy-noack decoy-paws decoy-window data-on-fin-seq
  urg-oob urg-zero ooo-over-limit syn-data-decoy tfo-syn-partial
  syn-data-onesided-resent syn-data-alone syn-data-rst synack-data-rst
  syn-data-ignored

Run from the tests directory:  python3 gen/gen_tcp-edge_synthetic.py
"""

import json
import re
import struct
import sys

CMAC = bytes.fromhex('020000007801')
SMAC = bytes.fromhex('020000007802')
M32 = 0xffffffff

FIN, SYN, RST, PSH, ACK, URG = 1, 2, 4, 8, 16, 32
SA, PA, FA, FPA, RA = SYN | ACK, PSH | ACK, FIN | ACK, FIN | PSH | ACK, RST | ACK

RESP = b'HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n'
MSS = b'\x02\x04\x05\xb4'
TFO = MSS + b'\x22\x0a' + bytes.fromhex('a1b2c3d4e5f60718') + b'\x01\x01'


def csum(data):
    if len(data) & 1:
        data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return (~s) & 0xffff


def tsopt(val, ecr=0):
    return b'\x01\x01\x08\x0a' + struct.pack('>II', val, ecr)


class Flow:
    """One connection. seq and ack are relative to the sender's and the peer's ISN,
    so a SYN is seq 0 and the first data byte is seq 1."""

    def __init__(self, n, case, cisn=0x10000000, sisn=0x20000000):
        self.case = case
        self.ips = (bytes([10, 78, n >> 8, n & 0xff]), bytes([10, 78, 255, 1]))
        self.ports = (40000 + n, 80)
        self.isn = (cisn & M32, sisn & M32)
        self.pkts = []
        self.ipid = 0
        self.only = None    # 0 or 1 keeps just that direction's packets
        self.opts = (b'', b'')   # options put on every packet of a direction that gives none
        self.cexp = b''     # what the server application reads
        self.sexp = b''     # what the client application reads
        self.host = ''      # one line, what a host does

    def seg(self, d, flags, seq, ack, data=b'', opts=None, win=0xffff, ttl=64, badsum=False, urg=0, doff=None):
        if opts is None:
            opts = self.opts[d]
        opts += b'\x01' * (-len(opts) % 4)
        src, dst = self.ips[d], self.ips[d ^ 1]
        rseq = (self.isn[d] + seq) & M32
        rack = (self.isn[d ^ 1] + ack) & M32 if flags & ACK else 0
        if doff is None:
            doff = (20 + len(opts)) // 4
        tcp = struct.pack('>HHIIBBHHH', self.ports[d], self.ports[d ^ 1], rseq, rack, doff << 4, flags, win, 0, urg) + opts + data
        c = csum(src + dst + struct.pack('>BBH', 0, 6, len(tcp)) + tcp)
        if badsum:
            c ^= 0x5555
        tcp = tcp[:16] + struct.pack('>H', c) + tcp[18:]
        self.ipid += 1
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + len(tcp), self.ipid, 0x4000, ttl, 6, 0, src, dst)
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        if self.only is None or self.only == d:
            self.pkts.append((SMAC + CMAC if d == 0 else CMAC + SMAC) + b'\x08\x00' + ip + tcp)

    def c(self, flags, seq, ack, data=b'', **kw):
        self.seg(0, flags, seq, ack, data, **kw)

    def s(self, flags, seq, ack, data=b'', **kw):
        self.seg(1, flags, seq, ack, data, **kw)

    def hs(self, copts=None, sopts=None):
        self.c(SYN, 0, 0, opts=copts)
        self.s(SA, 0, 1, opts=sopts)
        self.c(ACK, 1, 1)

    def close(self, cseq, sseq):
        self.c(FA, cseq, sseq)
        self.s(FA, sseq, cseq + 1)
        self.c(ACK, cseq + 1, sseq + 1)

    def finish(self, n, resp=RESP):
        # the server answers a request of n bytes, then both sides close
        self.s(PA, 1, 1 + n, resp)
        self.c(ACK, 1 + n, 1 + len(resp))
        self.close(1 + n, 1 + len(resp))
        self.sexp = resp


def request(case, zone=b'', sees=None, pre=b''):
    """(before the zone, after the zone). sees is the zone the host delivers."""
    host = (sees.decode() + '.' if zone else '') + case + '.tcp.test'
    return (b'GET /' + case.encode() + pre + (b'/' if zone else b''), b' HTTP/1.1\r\nHost: ' + host.encode() + b'\r\n\r\n')


def plain(case):
    pre, post = request(case)
    return pre + post


CASES = []


def case(name, host):
    def deco(fn):
        CASES.append((name, host, fn))
        return fn
    return deco


# ---------------------------------------------------------------------------
# Data on the handshake

@case('tfo-syn-data', 'fast open, the request in the SYN is delivered')
def _(f):
    r = plain(f.case)
    f.c(SYN, 0, 0, r, opts=TFO)
    f.s(SA, 0, 1 + len(r), opts=MSS)
    f.c(ACK, 1 + len(r), 1)
    f.finish(len(r))
    f.cexp = r


@case('tfo-syn-half', 'fast open, the first half in the SYN and the rest after it are delivered')
def _(f):
    r = plain(f.case)
    h = len(r) // 2
    f.c(SYN, 0, 0, r[:h], opts=TFO)
    f.s(SA, 0, 1 + h, opts=MSS)
    f.c(PA, 1 + h, 1, r[h:])
    f.finish(len(r))
    f.cexp = r


@case('syn-data-unacked', 'the server acks only the SYN, the resent request is delivered once')
def _(f):
    r = plain(f.case)
    f.c(SYN, 0, 0, r, opts=TFO)
    f.s(SA, 0, 1, opts=MSS)
    f.c(ACK, 1, 1)
    f.c(PA, 1, 1, r)
    f.finish(len(r))
    f.cexp = r


@case('tfo-synack-data', 'fast open, the response in the SYN-ACK is delivered')
def _(f):
    r = plain(f.case)
    f.c(SYN, 0, 0, r, opts=TFO)
    f.s(SA, 0, 1 + len(r), RESP, opts=MSS)
    f.c(ACK, 1 + len(r), 1 + len(RESP))
    f.close(1 + len(r), 1 + len(RESP))
    f.cexp, f.sexp = r, RESP


@case('synack-data-plain', 'no fast open, data in the SYN-ACK is dropped and its retransmit delivered once')
def _(f):
    r = plain(f.case)
    f.c(SYN, 0, 0, opts=MSS)
    f.s(SA, 0, 1, RESP, opts=MSS)
    f.c(ACK, 1, 1)
    f.c(PA, 1, 1, r)
    f.finish(len(r))
    f.cexp = r


@case('synack-data-syn-unacked', 'both sides put data on the handshake and the SYN-ACK acks only the SYN, the SYN data it declined is still delivered and comes first')
def _(f):
    r = plain(f.case)
    f.c(SYN, 0, 0, r, opts=TFO)
    f.s(SA, 0, 1, RESP, opts=MSS)   # data of its own, but only the SYN is acked
    f.c(ACK, 1 + len(r), 1 + len(RESP))
    f.close(1 + len(r), 1 + len(RESP))
    f.cexp, f.sexp = r, RESP


@case('syn-dup-diff', 'a second SYN with other data is ignored, the first SYN data is delivered')
def _(f):
    za, zb = b'a' * 8, b'b' * 8
    pre, post = request(f.case, za, za)
    f.c(SYN, 0, 0, pre + za + post, opts=TFO)
    f.c(SYN, 0, 0, pre + zb + post, opts=TFO)
    n = len(pre + za + post)
    f.s(SA, 0, 1 + n, opts=MSS)
    f.c(ACK, 1 + n, 1)
    f.finish(n)
    f.cexp = pre + za + post


# ---------------------------------------------------------------------------
# Overlap matrix

def linux_stream(segs):
    """What Linux delivers for segments (start, data) seen in this order, offsets are
    stream offsets. Delivered bytes never change. Out of order segments follow
    tcp_data_queue_ofo: one wholly inside a queued one is dropped, one that starts where
    a queued one does and is longer replaces it, queued ones it wholly covers are
    removed, and what is left drains lowest sequence first."""
    out = bytearray()
    ooo = []

    def drain():
        ooo.sort(key=lambda x: x[0])
        while ooo and ooo[0][0] <= len(out):
            s, d = ooo.pop(0)
            if s + len(d) > len(out):
                out.extend(d[len(out) - s:])

    for s, d in segs:
        e = s + len(d)
        if e <= len(out):
            continue
        if s <= len(out):
            out.extend(d[len(out) - s:])
            drain()
            continue
        ooo.sort(key=lambda x: x[0])
        hit = [q for q in ooo if q[0] <= s < q[0] + len(q[1])]
        if hit:
            q = hit[-1]
            if e <= q[0] + len(q[1]):
                continue
            if s == q[0]:
                ooo.remove(q)
        ooo[:] = [q for q in ooo if not (q[0] >= s and q[0] + len(q[1]) <= e)]
        ooo.append((s, d))
    return bytes(out)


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


def overlap(f, parts, queued, zlen=24):
    # parts: (start, end, fill byte) inside the zone, in arrival order
    covered = set()
    zsegs = []
    for a, b, ch in parts:
        zsegs.append((a, ch * (b - a)))
        covered.update(range(a, b))
    # fill what no part covers
    i = 0
    while i < zlen:
        if i in covered:
            i += 1
            continue
        j = i
        while j < zlen and j not in covered:
            j += 1
        zsegs.append((i, b'g' * (j - i)))
        i = j

    pre, post = request(f.case, b'x' * zlen, b'x' * zlen)
    z0 = len(pre)

    def arrival(post):
        segs = [(z0 + a, d) for a, d in zsegs] + [(z0 + zlen, post)]
        return segs + [(0, pre)] if queued else [(0, pre)] + segs

    # the Host header carries the zone the host sees, which doesn't change the offsets
    sees = linux_stream(arrival(post))[z0:z0 + zlen]
    segs = arrival(request(f.case, sees, sees)[1])
    f.hs()
    for s, d in segs:
        f.c(PA, 1 + s, 1, d)
    f.cexp = linux_stream(segs)
    f.finish(len(f.cexp))


def add_overlaps():
    for sit, queued in (('q', True), ('d', False)):
        for rel, a, b in RELATIONS:
            CASES.append(('ov-%s-%s' % (sit, rel),
                          'A %s B, %s' % (rel, 'both queued behind a gap' if queued else 'bytes before A already delivered'),
                          lambda f, a=a, b=b, queued=queued: overlap(f, [a + (b'a',), b + (b'b',)], queued)))
    CASES.append(('ov-chain', 'C overlaps the end of A and the start of B, all queued behind a gap',
                  lambda f: overlap(f, [(0, 8, b'a'), (16, 24, b'b'), (4, 20, b'c')], True)))


add_overlaps()


# ---------------------------------------------------------------------------
# Sequence space

def simple(f, chunks=None, **kw):
    r = plain(f.case)
    f.hs(**kw)
    for off, d in chunks(r) if chunks else [(0, r)]:
        f.c(PA, 1 + off, 1, d)
    f.finish(len(r))
    f.cexp = r


def split(r, size):
    return [(off, r[off:off + size]) for off in range(0, len(r), size)]


@case('isn-max', 'both ISNs are 0xffffffff, delivered')
def _(f):
    f.isn = (M32, M32)
    simple(f)


@case('isn-zero', 'both ISNs are 0, delivered')
def _(f):
    f.isn = (0, 0)
    simple(f)


@case('wrap-ooo', 'four segments crossing the wrap arrive as 2, 4, 1, 3, delivered')
def _(f):
    f.isn = (M32 - 20, f.isn[1])
    simple(f, lambda r: [split(r, 13)[i] for i in (1, 3, 0, 2)] + split(r, 13)[4:])


@case('wrap-retrans', 'a retransmit that starts before the wrap and carries new bytes after it, delivered once')
def _(f):
    # stream offset 15 is sequence number 0
    f.isn = (M32 - 15, f.isn[1])
    simple(f, lambda r: [(0, r[:10]), (10, r[10:30]), (5, r[5:40]), (40, r[40:])])


@case('wrap-overlap', 'A overlaps B across the wrap, both queued behind a gap, the lower sequence wins')
def _(f):
    pre, _post = request(f.case, b'x' * 24, b'x' * 24)
    # zone offset 12 is sequence number 0
    f.isn = ((-(len(pre) + 13)) & M32, f.isn[1])
    overlap(f, [(0, 16, b'a'), (8, 24, b'b')], True)


@case('far-ahead', 'a segment 2^31 ahead is outside the window and dropped, the request is delivered')
def _(f):
    r = plain(f.case)
    f.hs()
    f.c(PA, 1, 1, r[:20])
    f.c(PA, 21 + 0x7ff00000, 1, b'J' * 20)
    f.c(PA, 21, 1, r[20:])
    f.finish(len(r))
    f.cexp = r


@case('far-behind', 'a stale segment from before the ISN is dropped, the request is delivered')
def _(f):
    r = plain(f.case)
    f.hs()
    f.c(PA, 1, 1, r[:20])
    f.c(PA, 1 - 0x10000, 1, b'J' * 20)
    f.c(PA, 21, 1, r[20:])
    f.finish(len(r))
    f.cexp = r


# ---------------------------------------------------------------------------
# Decoys, a segment the host drops is seen before the real one at the same sequence

def decoy(f, **kw):
    za, zb = b'a' * 8, b'b' * 8
    pre, post = request(f.case, za, za)
    n = len(pre)
    f.hs()
    f.c(PA, 1, 1, pre)
    f.s(ACK, 1, 1 + n)
    f.c(PA, 1 + n, 1, zb, **kw)
    f.c(PA, 1 + n, 1, za)
    f.c(PA, 1 + n + 8, 1, post)
    f.cexp = pre + za + post
    f.finish(len(f.cexp))


@case('decoy-badsum', 'a segment with a bad tcp checksum is dropped')
def _(f):
    decoy(f, badsum=True)


@case('decoy-ttl1', 'a segment with ttl 1 never reaches the host')
def _(f):
    decoy(f, ttl=1)


@case('decoy-noack', 'a data segment without the ACK flag is dropped')
def _(f):
    za, zb = b'a' * 8, b'b' * 8
    pre, post = request(f.case, za, za)
    n = len(pre)
    f.hs()
    f.c(PA, 1, 1, pre)
    f.c(PSH, 1 + n, 0, zb)
    f.c(PA, 1 + n, 1, za)
    f.c(PA, 1 + n + 8, 1, post)
    f.cexp = pre + za + post
    f.finish(len(f.cexp))


@case('decoy-doff-small', 'a data offset of 4 is a bad header, dropped')
def _(f):
    decoy(f, doff=4)


@case('decoy-doff-big', 'a data offset past the end of the segment is a bad header, dropped')
def _(f):
    decoy(f, doff=15)


@case('decoy-paws', 'a segment with a timestamp older than the last one accepted is dropped (PAWS)')
def _(f):
    za, zb = b'a' * 8, b'b' * 8
    pre, post = request(f.case, za, za)
    n = len(pre)
    f.c(SYN, 0, 0, opts=MSS + tsopt(500000))
    f.s(SA, 0, 1, opts=MSS + tsopt(900000, 500000))
    f.c(ACK, 1, 1, opts=tsopt(500001, 900000))
    f.c(PA, 1, 1, pre, opts=tsopt(500002, 900000))
    f.s(ACK, 1, 1 + n, opts=tsopt(900001, 500002))
    f.c(PA, 1 + n, 1, zb, opts=tsopt(100, 900001))
    f.c(PA, 1 + n, 1, za, opts=tsopt(500003, 900001))
    f.c(PA, 1 + n + 8, 1, post, opts=tsopt(500004, 900001))
    f.opts = (tsopt(500005, 900002), tsopt(900002, 500004))
    f.cexp = pre + za + post
    f.finish(len(f.cexp))


@case('decoy-window', 'a segment past the 16 byte window the server advertised is dropped')
def _(f):
    za, zb = b'a' * 8, b'b' * 8
    pre, post = request(f.case, za, za, pre=b'/' + b'm' * 16)
    n = len(pre) - 16
    f.c(SYN, 0, 0)
    f.s(SA, 0, 1, win=n)
    f.c(ACK, 1, 1)
    f.c(PA, 1, 1, pre[:n])
    f.s(ACK, 1, 1 + n, win=16)
    f.c(PA, 1 + n + 16, 1, zb)
    f.c(PA, 1 + n, 1, pre[n:])
    f.s(ACK, 1, 1 + n + 16, win=0xffff)
    f.c(PA, 1 + n + 16, 1, za)
    f.c(PA, 1 + n + 24, 1, post)
    f.cexp = pre + za + post
    f.finish(len(f.cexp))


# ---------------------------------------------------------------------------
# RST and FIN

@case('rst-inwindow', 'a RST inside the window but not at the next sequence only gets a challenge ack, the request is delivered')
def _(f):
    r = plain(f.case)
    f.hs()
    f.c(PA, 1, 1, r[:20])
    f.c(RST, 21 + 100, 0)
    f.c(PA, 21, 1, r[20:])
    f.finish(len(r))
    f.cexp = r


@case('rst-exact-ttl1', 'a RST at the next sequence with ttl 1 never reaches the host, the request is delivered')
def _(f):
    r = plain(f.case)
    f.hs()
    f.c(PA, 1, 1, r[:20])
    f.c(RA, 21, 1, ttl=1)
    f.c(PA, 21, 1, r[20:])
    f.finish(len(r))
    f.cexp = r


@case('rst-data', 'the text in a RST is not stream data, the client reads nothing')
def _(f):
    r = plain(f.case)
    f.hs()
    f.c(PA, 1, 1, r)
    f.s(RA, 1, 1 + len(r), b'HTTP/1.1 500 reset\r\n\r\n')
    f.cexp = r


@case('fin-data', 'the request rides on the FIN, delivered')
def _(f):
    r = plain(f.case)
    n = len(r)
    f.hs()
    f.c(FPA, 1, 1, r)
    f.s(PA, 1, 2 + n, RESP)
    f.c(ACK, 2 + n, 1 + len(RESP))
    f.s(FA, 1 + len(RESP), 2 + n)
    f.c(ACK, 2 + n, 2 + len(RESP))
    f.cexp, f.sexp = r, RESP


def after_fin(f, gap):
    r = plain(f.case)
    n = len(r)
    f.hs()
    f.c(FPA, 1, 1, r)
    f.c(PA, 1 + n + gap, 1, plain(f.case + '-late'))
    f.s(PA, 1, 2 + n, RESP)
    f.c(ACK, 2 + n, 1 + len(RESP))
    f.s(FA, 1 + len(RESP), 2 + n)
    f.c(ACK, 2 + n, 2 + len(RESP))
    f.cexp, f.sexp = r, RESP


@case('data-on-fin-seq', 'a second request at the sequence number the FIN used is not delivered')
def _(f):
    after_fin(f, 0)


@case('data-past-fin', 'a second request after the FIN is not delivered')
def _(f):
    after_fin(f, 1)


@case('fin-before-data', 'a bare FIN arrives before the last data segment, the whole request is delivered')
def _(f):
    r = plain(f.case)
    n = len(r)
    f.hs()
    f.c(PA, 1, 1, r[:20])
    f.c(FA, 1 + n, 1)
    f.c(PA, 21, 1, r[20:])
    f.s(PA, 1, 2 + n, RESP)
    f.c(ACK, 2 + n, 1 + len(RESP))
    f.s(FA, 1 + len(RESP), 2 + n)
    f.c(ACK, 2 + n, 2 + len(RESP))
    f.cexp, f.sexp = r, RESP


@case('half-close', 'the client closes its side first, the 3000 byte response after that is delivered')
def _(f):
    r = plain(f.case)
    n = len(r)
    resp = b'HTTP/1.1 200 OK\r\nContent-Length: 3000\r\n\r\n'
    resp += b''.join(bytes([0x41 + i]) * 1000 for i in range(3))
    f.hs()
    f.c(PA, 1, 1, r)
    f.c(FA, 1 + n, 1)
    f.s(ACK, 1, 2 + n)
    for off in range(0, len(resp), 1000):
        d = resp[off:off + 1000]
        f.s(PA, 1 + off, 2 + n, d)
        f.c(ACK, 2 + n, 1 + off + len(d))
    f.s(FA, 1 + len(resp), 2 + n)
    f.c(ACK, 2 + n, 2 + len(resp))
    f.cexp, f.sexp = r, resp


@case('simul-close', 'both FINs cross, request and response are delivered')
def _(f):
    r = plain(f.case)
    n, m = len(r), len(RESP)
    f.hs()
    f.c(PA, 1, 1, r)
    f.s(PA, 1, 1 + n, RESP)
    f.c(ACK, 1 + n, 1 + m)
    f.c(FA, 1 + n, 1 + m)
    f.s(FA, 1 + m, 1 + n)
    f.c(ACK, 2 + n, 2 + m)
    f.s(ACK, 2 + m, 2 + n)
    f.cexp, f.sexp = r, RESP


def flood(f, flags):
    r = plain(f.case)
    n, m = len(r), len(RESP)
    f.hs()
    f.c(PA, 1, 1, r)
    f.s(PA, 1, 1 + n, RESP)
    f.c(ACK, 1 + n, 1 + m)
    for _i in range(300):
        f.c(flags, 1 + n, 1 + m)
    f.cexp, f.sexp = r, RESP


@case('fin-flood', '300 identical FINs after the exchange, one connection')
def _(f):
    flood(f, FA)


@case('rst-flood', '300 identical RSTs after the exchange, one connection')
def _(f):
    flood(f, RA)


# ---------------------------------------------------------------------------
# Handshake shapes

@case('split-4whs', 'the server answers SYN with its own bare SYN (simultaneous open), delivered, client is the source')
def _(f):
    r = plain(f.case)
    f.c(SYN, 0, 0)
    f.s(SYN, 0, 0)
    f.c(SA, 0, 1)
    f.s(ACK, 1, 1)
    f.c(PA, 1, 1, r)
    f.finish(len(r))
    f.cexp = r


@case('split-5whs', 'the server sends a bare ACK then its own SYN, delivered, client is the source')
def _(f):
    r = plain(f.case)
    f.c(SYN, 0, 0)
    f.s(ACK, 0, 1)
    f.s(SYN, 0, 0)
    f.c(SA, 0, 1)
    f.s(ACK, 1, 1)
    f.c(PA, 1, 1, r)
    f.finish(len(r))
    f.cexp = r


@case('simul-open', 'both sides SYN then both SYN-ACK, delivered')
def _(f):
    r = plain(f.case)
    f.c(SYN, 0, 0)
    f.s(SYN, 0, 0)
    f.c(SA, 0, 1)
    f.s(SA, 0, 1)
    f.c(PA, 1, 1, r)
    f.finish(len(r))
    f.cexp = r


@case('onesided-client', 'only the client to server packets were captured, the request is still what the server read')
def _(f):
    f.only = 0
    simple(f)
    f.sexp = b''


@case('onesided-server', 'only the server to client packets were captured, the response is still what the client read')
def _(f):
    f.only = 1
    simple(f)
    f.cexp = b''


# ---------------------------------------------------------------------------
# Urgent data, without SO_OOBINLINE the urgent byte is taken out of the stream

@case('urg-oob', 'the urgent byte X in the middle of the zone is out of band, not in the stream')
def _(f):
    pre, post = request(f.case, b'aaaaXbbbb', b'aaaabbbb')
    f.hs()
    f.c(PA | URG, 1, 1, pre + b'aaaaXbbbb' + post, urg=len(pre) + 5)
    f.cexp = pre + b'aaaabbbb' + post
    f.finish(len(pre + b'aaaaXbbbb' + post))


@case('urg-past', 'the urgent pointer points far past the data that is ever sent, the request is delivered whole')
def _(f):
    r = plain(f.case)
    f.hs()
    f.c(PA | URG, 1, 1, r, urg=0xffff)
    f.finish(len(r))
    f.cexp = r


@case('urg-zero', 'URG with a zero pointer makes the first byte of the segment, X, urgent, not in the stream')
def _(f):
    pre, post = request(f.case, b'aaaaXbbbb', b'aaaabbbb')
    f.hs()
    f.c(PA, 1, 1, pre + b'aaaa')
    f.c(PA | URG, 1 + len(pre) + 4, 1, b'Xbbbb' + post, urg=0)
    f.cexp = pre + b'aaaabbbb' + post
    f.finish(len(pre + b'aaaaXbbbb' + post))


# ---------------------------------------------------------------------------
# Segmentation

@case('seg-1byte', 'one byte per segment in order, delivered')
def _(f):
    simple(f, lambda r: split(r, 1))


@case('seg-1byte-rev', 'one byte per segment, last byte first, delivered')
def _(f):
    simple(f, lambda r: split(r, 1)[::-1])


@case('ooo-over-limit', '330 one byte segments, last byte first, delivered (more than maxTcpOutOfOrderPackets)')
def _(f):
    pre, post = request(f.case)
    r = pre + post[:-2] + b'X-Pad: ' + b'p' * (330 - len(pre + post) - 9) + b'\r\n\r\n'
    assert len(r) == 330
    f.hs()
    for off, d in split(r, 1)[::-1]:
        f.c(PA, 1 + off, 1, d)
    f.finish(len(r))
    f.cexp = r


@case('resegment', 'retransmitted with different segment boundaries, delivered once')
def _(f):
    simple(f, lambda r: [(0, r[:30]), (30, r[30:45]), (0, r[:20]), (20, r[20:45]), (45, r[45:])])


@case('keepalive', 'a keep-alive with one garbage byte at the last acked sequence is not stream data')
def _(f):
    r = plain(f.case)
    f.hs()
    f.c(PA, 1, 1, r[:20])
    f.s(ACK, 1, 21)
    f.c(ACK, 20, 1, b'\0')
    f.s(ACK, 1, 21)
    f.c(PA, 21, 1, r[20:])
    f.finish(len(r))
    f.cexp = r


@case('zwp', 'a one byte probe into a zero window is dropped, the byte is delivered once when it is resent')
def _(f):
    r = plain(f.case)
    f.hs()
    f.c(PA, 1, 1, r[:20])
    f.s(ACK, 1, 21, win=0)
    f.c(PA, 21, 1, r[20:21])
    f.s(ACK, 1, 21, win=0)
    f.s(ACK, 1, 21, win=0xffff)
    f.c(PA, 21, 1, r[20:])
    f.finish(len(r))
    f.cexp = r


@case('pipeline', 'two pipelined requests, the second response is seen before the second request and the first response')
def _(f):
    r1, r2 = plain(f.case), plain(f.case + '-2')
    a1 = b'HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n'
    a2 = b'HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n'
    n1, n2, m1, m2 = len(r1), len(r2), len(a1), len(a2)
    f.hs()
    f.c(PA, 1, 1, r1)
    f.s(PA, 1 + m1, 1 + n1 + n2, a2)
    f.c(PA, 1 + n1, 1, r2)
    f.s(PA, 1, 1 + n1, a1)
    f.c(ACK, 1 + n1 + n2, 1 + m1 + m2)
    f.close(1 + n1 + n2, 1 + m1 + m2)
    f.cexp, f.sexp = r1 + r2, a1 + a2


# ---------------------------------------------------------------------------
# Options, a host ignores what it can't parse and still takes the data

def options(f, syn, rest):
    f.opts = (rest, b'')
    simple(f, copts=syn, sopts=MSS)


@case('opt-len0', 'an option with length 0 ends option parsing, delivered')
def _(f):
    options(f, MSS + b'\x08\x00\x01\x01', b'\x08\x00\x01\x01')


@case('opt-overrun', 'an option longer than the header ends option parsing, delivered')
def _(f):
    options(f, MSS + b'\x08\x20\x00\x00', b'\x08\x20\x00\x00')


@case('opt-40', '40 bytes of options, the largest header, delivered')
def _(f):
    options(f, MSS + b'\x01' * 36, b'\x01' * 40)


@case('sack-empty', 'a SACK option with no blocks, delivered')
def _(f):
    options(f, MSS + b'\x04\x02\x01\x01', b'\x05\x02\x01\x01')


@case('wscale-15', 'window scale 15 is treated as 14, delivered')
def _(f):
    options(f, MSS + b'\x03\x03\x0f\x01', b'')


@case('ts-reorder', 'the second segment, with the newer timestamp, arrives first, delivered')
def _(f):
    r = plain(f.case)
    f.c(SYN, 0, 0, opts=MSS + tsopt(1000))
    f.s(SA, 0, 1, opts=MSS + tsopt(7000, 1000))
    f.c(ACK, 1, 1, opts=tsopt(1001, 7000))
    f.c(PA, 21, 1, r[20:], opts=tsopt(1200, 7000))
    f.c(PA, 1, 1, r[:20], opts=tsopt(1100, 7000))
    f.opts = (tsopt(1300, 7001), tsopt(7001, 1200))
    f.finish(len(r))
    f.cexp = r


# ---------------------------------------------------------------------------

# Cases where capture does not show what the host delivers, kept in sync by hand with
# what the .test has: case -> what capture does
# ---------------------------------------------------------------------------
# More data on the handshake. What the other side acks decides if SYN data counts.
# These are at the end so the earlier cases keep their addresses.

@case('syn-data-decoy', 'the server acks only the SYN, the request sent after it with other bytes is delivered')
def _(f):
    za, zb = b'a' * 8, b'b' * 8
    pre, post = request(f.case, za, zb)
    f.c(SYN, 0, 0, pre + za + post, opts=TFO)
    f.s(SA, 0, 1, opts=MSS)
    f.c(ACK, 1, 1)
    f.c(PA, 1, 1, pre + zb + post)
    f.cexp = pre + zb + post
    f.finish(len(f.cexp))


@case('tfo-syn-partial', 'the server acks the SYN data up to the middle of the zone, the rest is what the next segment carries')
def _(f):
    pre, post = request(f.case, b'x' * 8, b'aaaabbbb')
    k = len(pre) + 4
    f.c(SYN, 0, 0, pre + b'a' * 8 + post, opts=TFO)
    f.s(SA, 0, 1 + k, opts=MSS)
    f.c(PA, 1 + k, 1, b'b' * 4 + post)
    f.cexp = pre + b'aaaabbbb' + post
    f.finish(len(f.cexp))


@case('tfo-onesided-client', 'fast open with only the client to server packets captured, the client carries on past the SYN data')
def _(f):
    f.only = 0
    r = plain(f.case)
    f.c(SYN, 0, 0, r, opts=TFO)
    f.s(SA, 0, 1 + len(r), opts=MSS)
    f.c(ACK, 1 + len(r), 1)
    f.finish(len(r))
    f.cexp, f.sexp = r, b''


@case('syn-data-onesided-resent', 'only the client to server packets captured, the client sends the request again with other bytes so the SYN data was not taken')
def _(f):
    f.only = 0
    za, zb = b'a' * 8, b'b' * 8
    pre, post = request(f.case, za, zb)
    f.c(SYN, 0, 0, pre + za + post, opts=TFO)
    f.s(SA, 0, 1, opts=MSS)
    f.c(ACK, 1, 1)
    f.c(PA, 1, 1, pre + zb + post)
    f.finish(len(pre + zb + post))
    f.cexp, f.sexp = pre + zb + post, b''


@case('syn-data-alone', 'a SYN with data that is never answered, nothing is delivered')
def _(f):
    f.c(SYN, 0, 0, plain(f.case), opts=TFO)


@case('syn-data-rst', 'a SYN with data answered by a RST that acks it, nothing is delivered')
def _(f):
    r = plain(f.case)
    f.c(SYN, 0, 0, r, opts=TFO)
    f.s(RA, 0, 1 + len(r))


@case('synack-data-rst', 'data in the SYN-ACK answered by a RST from the client, nothing is delivered')
def _(f):
    f.c(SYN, 0, 0, opts=MSS)
    f.s(SA, 0, 1, RESP, opts=MSS)
    f.c(RA, 1, 1 + len(RESP))


@case('syn-data-late-ack', 'no fast open, the SYN-ACK acks only the SYN and the server acks the SYN data after the handshake, as the macOS policy in Snort has it, the data is delivered')
def _(f):
    r = plain(f.case)
    f.c(SYN, 0, 0, r, opts=MSS)
    f.s(SA, 0, 1, opts=MSS)
    f.c(ACK, 1 + len(r), 1)
    f.s(ACK, 1, 1 + len(r))
    f.finish(len(r))
    f.cexp = r


@case('syn-data-ignored', 'the server never acks the SYN data and the client never resends it, the server speaks first and its data is still delivered')
def _(f):
    f.c(SYN, 0, 0, plain(f.case), opts=TFO)
    f.s(SA, 0, 1, opts=MSS)
    f.c(ACK, 1, 1)
    f.s(PA, 1, 1, RESP)
    f.c(ACK, 1, 1 + len(RESP))
    f.close(1, 1 + len(RESP))
    f.sexp = RESP


@case('syn-second-isn', 'fast open, then another SYN with a higher ISN and other data, it is not this connection and the first request is delivered')
def _(f):
    r = plain(f.case)
    f.c(SYN, 0, 0, r, opts=TFO)
    f.s(SA, 0, 1 + len(r), opts=MSS)
    f.c(ACK, 1 + len(r), 1)
    f.c(SYN, 0x01000000, 0, plain(f.case + '-other'), opts=TFO)
    f.finish(len(r))
    f.cexp = r


@case('syn-isn-flood', '300 SYNs with data, each with another ISN ahead of the connection, none of it is delivered and the request sent after them is')
def _(f):
    r = plain(f.case)
    f.hs()
    for i in range(300):
        f.c(SYN, 0x01000000 + i * 0x10000, 0, b'J' * 32, opts=TFO)
    f.c(PA, 1, 1, r)
    f.finish(len(r))
    f.cexp = r


DIVERGES = {
    'decoy-badsum': 'the decoy is reassembled, the tcp checksum is not checked',
    'decoy-ttl1': 'the decoy is reassembled, the ttl is not looked at',
    'decoy-noack': 'the decoy is reassembled',
    'decoy-paws': 'the decoy is reassembled, timestamps are not looked at',
    'decoy-window': 'the decoy is reassembled, the window is not tracked',
    'data-on-fin-seq': 'the second request is reassembled too, a FIN does not use a sequence number',
    'urg-oob': 'the urgent byte stays in the stream',
    'urg-zero': 'the urgent byte stays in the stream',
    'syn-data-decoy': 'permissive, SYN data always counts and the first copy wins, like tshark',
    'tfo-syn-partial': 'permissive, all of the SYN data counts and the first copy wins, like tshark',
    'syn-data-onesided-resent': 'permissive, SYN data always counts and the first copy wins, like tshark',
    'syn-data-alone': 'permissive, the SYN data is parsed, like tshark',
    'syn-data-rst': 'permissive, the SYN data is parsed, like tshark',
    'synack-data-rst': 'permissive, the SYN-ACK data is parsed, like tshark',
    'syn-data-ignored': 'permissive, the SYN data is parsed, like tshark',
    'ooo-over-limit': 'incomplete-tcp, more than maxTcpOutOfOrderPackets (256) segments were queued',
}


def flows():
    out = []
    for n, (name, host, fn) in enumerate(CASES, 1):
        f = Flow(n, name)
        f.host = host
        fn(f)
        out.append(f)
    return out


def check(path):
    """Compare a .test made from the pcap with what the host delivers."""
    with open(path) as fh:
        sessions = [s['body'] for s in json.load(fh)['sessions3']]
    wrong = 0
    for f in flows():
        ip = '.'.join(map(str, f.ips[0]))
        ss = [b for b in sessions if b.get('source', {}).get('ip') == ip and 'tcp' in b.get('protocol', [])]
        want = sorted(m.group(2) + m.group(1) for m in re.finditer(r'GET (\S+) HTTP/1.1\r\nHost: (\S+)\r\n', f.cexp.decode('latin1')))
        got = sorted(u for b in ss for u in b.get('http', {}).get('uri', []))
        cb = sum(b.get('client', {}).get('bytes', 0) for b in ss)
        sb = sum(b.get('server', {}).get('bytes', 0) for b in ss)
        diffs = []
        if len(ss) != 1:
            diffs.append('%d sessions' % len(ss))
        elif ss[0]['source']['port'] != f.ports[0]:
            diffs.append('the server is the source')
        if got != want:
            diffs.append('uri %s not %s' % (got, want))
        if cb != len(f.cexp):
            diffs.append('%d client bytes not %d' % (cb, len(f.cexp)))
        if sb != len(f.sexp):
            diffs.append('%d server bytes not %d' % (sb, len(f.sexp)))
        if bool(diffs) != (f.case in DIVERGES):
            wrong += 1
            print('%-18s %s' % (f.case, '; '.join(diffs) if diffs else 'agrees with the host now, take it out of DIVERGES'))
    print('%d cases, %d diverge, %d not as DIVERGES says' % (len(CASES), len(DIVERGES), wrong))
    return wrong


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    fl = flows()
    if '--check' in sys.argv:
        sys.exit(1 if check(args[0] if args else 'pcap/tcp-edge_synthetic.test') else 0)
    if '--list' in sys.argv:
        for f in fl:
            print('%-22s %s%s' % (f.case, f.host, '   DIVERGES: ' + DIVERGES[f.case] if f.case in DIVERGES else ''))
        return
    if '--expect' in sys.argv:
        print(json.dumps([{'case': f.case, 'ip': '.'.join(map(str, f.ips[0])), 'port': f.ports[0],
                           'client': f.cexp.decode('latin1'), 'server': f.sexp.decode('latin1')} for f in fl], indent=1))
        return
    outpath = args[0] if args else 'pcap/tcp-edge_synthetic.pcap'
    out = struct.pack('<IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 65535, 1)
    ts = 1700000000.0
    for f in fl:
        for p in f.pkts:
            sec = int(ts)
            out += struct.pack('<IIII', sec, int(round((ts - sec) * 1e6)), len(p), len(p)) + p
            ts += 0.001
        ts += 0.1
    with open(outpath, 'wb') as fh:
        fh.write(out)
    print('Created %s, %d cases' % (outpath, len(fl)))


if __name__ == '__main__':
    main()
