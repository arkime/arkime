#!/usr/bin/env python3
"""Turn a pcap into a generator script, replacing an opaque LEGACY blob.

  python3 gen/pcap2py.py pcap/foo.pcap > gen/gen_foo.py

Packets keep their original order, so the regenerated pcap is byte for byte
what went in, and runs of packets belonging to the same flow are grouped into
one section function with the flow named in its docstring. The magic number and
byte order are carried over too, so a big endian or nanosecond pcap round trips
as itself rather than being rewritten as little endian microseconds. Each packet is its
own hex literal on its own line, so a single packet can be edited by hand
without touching anything else.

Verify a conversion with:
  python3 gen/gen_foo.py /tmp/out.pcap && cmp pcap/foo.pcap /tmp/out.pcap
"""

import os
import re
import socket
import struct
import sys

IPPROTO = {1: 'icmp', 2: 'igmp', 6: 'tcp', 17: 'udp', 47: 'gre', 50: 'esp',
           51: 'ah', 58: 'icmp6', 89: 'ospf', 132: 'sctp', 103: 'pim'}

ETHERTYPE = {0x0806: 'arp', 0x8035: 'rarp', 0x88cc: 'lldp', 0x8892: 'profinet',
             0x88a4: 'ethercat', 0x8100: 'vlan', 0x88a8: 'qinq', 0x8847: 'mpls',
             0x8863: 'pppoe-disc', 0x8864: 'pppoe', 0x88f7: 'ptp', 0x8902: 'cfm'}


def read_pcap(path):
    """Return (global header fields, [(sec, usec, bytes)])"""
    with open(path, 'rb') as f:
        blob = f.read()

    magic = blob[:4]
    if magic == b'\xd4\xc3\xb2\xa1':
        endian, nanos = '<', False
    elif magic == b'\xa1\xb2\xc3\xd4':
        endian, nanos = '>', False
    elif magic == b'\x4d\x3c\xb2\xa1':
        endian, nanos = '<', True
    elif magic == b'\xa1\xb2\x3c\x4d':
        endian, nanos = '>', True
    else:
        raise SystemExit('not a pcap (pcapng is not supported): %s' % path)

    hdr = struct.unpack(endian + 'IHHiIII', blob[:24])
    recs = []
    pos = 24
    while pos + 16 <= len(blob):
        sec, usec, caplen, origlen = struct.unpack(endian + 'IIII', blob[pos:pos + 16])
        pos += 16
        recs.append((sec, usec, origlen, blob[pos:pos + caplen]))
        pos += caplen
    return hdr, endian, nanos, recs


def ip_str(data, v6=False):
    return socket.inet_ntop(socket.AF_INET6 if v6 else socket.AF_INET, data)


def flow_of(pkt, linktype):
    """A short name for the flow a packet belongs to, used to group and label"""
    try:
        if linktype == 1:  # ethernet
            if len(pkt) < 14:
                return 'short', 'runt frame'
            etype = (pkt[12] << 8) | pkt[13]
            off = 14
            while etype in (0x8100, 0x88a8) and len(pkt) >= off + 4:
                etype = (pkt[off + 2] << 8) | pkt[off + 3]
                off += 4
        elif linktype == 101:  # raw ip
            etype = 0x0800 if (pkt[0] >> 4) == 4 else 0x86dd
            off = 0
        elif linktype == 113:  # linux cooked
            etype = (pkt[14] << 8) | pkt[15]
            off = 16
        else:
            return 'link%d' % linktype, 'linktype %d' % linktype

        if etype == 0x0800 and len(pkt) >= off + 20:
            ihl = (pkt[off] & 0x0f) * 4
            proto = pkt[off + 9]
            src, dst = ip_str(pkt[off + 12:off + 16]), ip_str(pkt[off + 16:off + 20])
            name = IPPROTO.get(proto, 'ip%d' % proto)
            frag = ((pkt[off + 6] << 8) | pkt[off + 7]) & 0x3fff
            if proto in (6, 17, 132) and frag == 0 and len(pkt) >= off + ihl + 4:
                p = off + ihl
                sport = (pkt[p] << 8) | pkt[p + 1]
                dport = (pkt[p + 2] << 8) | pkt[p + 3]
                lo, hi = sorted([(src, sport), (dst, dport)])
                return ('%s_%s_%d_%s_%d' % (name, lo[0], lo[1], hi[0], hi[1]),
                        '%s %s:%d <-> %s:%d' % (name.upper(), src, sport, dst, dport))
            lo, hi = sorted([src, dst])
            return '%s_%s_%s' % (name, lo, hi), '%s %s <-> %s' % (name.upper(), src, dst)

        if etype == 0x86dd and len(pkt) >= off + 40:
            proto = pkt[off + 6]
            src = ip_str(pkt[off + 8:off + 24], True)
            dst = ip_str(pkt[off + 24:off + 40], True)
            name = IPPROTO.get(proto, 'ip%d' % proto)
            if proto in (6, 17, 132) and len(pkt) >= off + 44:
                p = off + 40
                sport = (pkt[p] << 8) | pkt[p + 1]
                dport = (pkt[p + 2] << 8) | pkt[p + 3]
                lo, hi = sorted([(src, sport), (dst, dport)])
                return ('%s6_%s_%d_%s_%d' % (name, lo[0], lo[1], hi[0], hi[1]),
                        '%s %s:%d <-> %s:%d' % (name.upper(), src, sport, dst, dport))
            lo, hi = sorted([src, dst])
            return '%s6_%s_%s' % (name, lo, hi), '%s %s <-> %s' % (name.upper(), src, dst)

        ename = ETHERTYPE.get(etype, 'ether_%04x' % etype)
        lo, hi = sorted([pkt[6:12].hex(), pkt[0:6].hex()])
        return '%s_%s_%s' % (ename, lo, hi), '%s %s <-> %s' % (ename, lo, hi)
    except Exception:
        return 'other', 'unparsed'


def ident(name):
    name = re.sub(r'[^0-9a-zA-Z]+', '_', name).strip('_').lower()
    return re.sub(r'_+', '_', name)


def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)

    path = sys.argv[1]
    hdr, endian, nanos, recs = read_pcap(path)
    _, vmaj, vmin, thiszone, sigfigs, snaplen, linktype = hdr
    base = os.path.basename(path)
    stem = base[:-5] if base.endswith('.pcap') else base

    # group runs of consecutive packets belonging to the same flow
    runs = []
    for sec, usec, origlen, data in recs:
        key, label = flow_of(data, linktype)
        if runs and runs[-1][0] == key:
            runs[-1][2].append((sec, usec, origlen, data))
        else:
            runs.append((key, label, [(sec, usec, origlen, data)]))

    out = []
    w = out.append
    w('#!/usr/bin/env python3')
    w('"""Regenerate tests/pcap/%s in full.' % base)
    w('')
    w('Written by gen/pcap2py.py from the pcap it replaces, so the packets come')
    w('out byte for byte identical. Each run of packets belonging to one flow is')
    w('its own section function and each packet is its own hex literal, so a')
    w('single packet can be edited without disturbing the others.')
    w('')
    w('Run from the tests directory:  python3 gen/gen_%s.py' % stem)
    w('"""')
    w('')
    w('import struct')
    w('import sys')
    w('')
    w('LINKTYPE = %d' % linktype)
    w('SNAPLEN = %d' % snaplen)
    w('')
    w('# Carried over from the source pcap. MAGIC says whether the sub second')
    w('# timestamps are microseconds or nanoseconds, ENDIAN which way round the')
    w('# header and record fields are written. Both are taken from the file as')
    w('# read, so they are the values the magic decodes to in its own byte')
    w('# order, not the byte sequence on disk.')
    w('MAGIC = 0x%08x' % hdr[0])
    w('ENDIAN = %r' % endian)
    w('')
    w('')
    w('def rec(sec, usec, data, origlen=None):')
    w('    """One pcap record. usec is microseconds or nanoseconds depending on')
    w('    MAGIC, and origlen differs from len(data) only when the packet was')
    w('    captured truncated."""')
    w('    return (struct.pack(ENDIAN + "IIII", sec, usec, len(data),')
    w('                        len(data) if origlen is None else origlen) + data)')
    w('')
    w('')
    names = []
    seen = {}
    for i, (key, label, pkts) in enumerate(runs, 1):
        fname = 'sec_%02d_%s' % (i, ident(key))
        if len(fname) > 90:
            fname = fname[:90]
        while fname in seen:
            fname += '_b'
        seen[fname] = 1
        names.append(fname)
        w('def %s():' % fname)
        w('    """%s, %d packet%s"""' % (label, len(pkts), '' if len(pkts) == 1 else 's'))
        w('    return [')
        for sec, usec, origlen, data in pkts:
            extra = '' if origlen == len(data) else ', %d' % origlen
            w('        rec(%d, %d, bytes.fromhex(' % (sec, usec))
            hexs = data.hex()
            for j in range(0, len(hexs), 96):
                w('            "%s"' % hexs[j:j + 96])
            w('        )%s),' % extra)
        w('    ]')
        w('')
        w('')
    w('SECTIONS = [')
    for n in names:
        w('    %s,' % n)
    w(']')
    w('')
    w('')
    w('def main():')
    w("    outpath = sys.argv[1] if len(sys.argv) > 1 else 'pcap/%s'" % base)
    w('    out = struct.pack(ENDIAN + "IHHiIII", MAGIC, %d, %d, %d, %d, SNAPLEN, LINKTYPE)'
      % (vmaj, vmin, thiszone, sigfigs))
    w('    for section in SECTIONS:')
    w('        for record in section():')
    w('            out += record')
    w("    with open(outpath, 'wb') as f:")
    w('        f.write(out)')
    w("    print('Created ' + outpath)")
    w('')
    w('')
    w("if __name__ == '__main__':")
    w('    main()')

    sys.stdout.write('\n'.join(out) + '\n')


if __name__ == '__main__':
    main()
