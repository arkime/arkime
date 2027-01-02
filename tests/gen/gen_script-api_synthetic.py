#!/usr/bin/env python3
"""Generate script-api_synthetic.pcap for tests/python.t and tests/lua.t

Every packet of http-301-get.pcap wrapped in a made up tunnel:

  ethernet, experimental ethertype 0x88B5
  IPv4, experimental protocol 253
  4 byte shim "API\\x01"
  the original IPv4 packet

Without a script the frames are unknown-ether (no sessions).
tests/plugins/apitest.py and apitest.lua register an ethernet callback for
0x88B5 and an ip callback for 253 that together remove the tunnel, so the
http session inside shows up.
"""

import struct
import sys


def ip_checksum(hdr):
    s = 0
    for i in range(0, len(hdr), 2):
        s += (hdr[i] << 8) | hdr[i + 1]
    while s > 0xffff:
        s = (s & 0xffff) + (s >> 16)
    return (~s) & 0xffff


def wrap(pkt, ident):
    inner = b'API\x01' + pkt[14:]
    iph = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + len(inner), ident, 0, 64, 253, 0,
                      bytes([10, 99, 0, 1]), bytes([10, 99, 0, 2]))
    iph = iph[:10] + struct.pack('>H', ip_checksum(iph)) + iph[12:]
    return pkt[:12] + struct.pack('>H', 0x88B5) + iph + inner


def main():
    inpath = sys.argv[1] if len(sys.argv) > 1 else '../pcap/http-301-get.pcap'
    outpath = sys.argv[2] if len(sys.argv) > 2 else '../pcap/script-api_synthetic.pcap'
    with open(inpath, 'rb') as f:
        data = f.read()

    magic, = struct.unpack('<I', data[:4])
    if magic != 0xa1b2c3d4:
        sys.exit(f'{inpath} is not a little endian microsecond pcap')

    with open(outpath, 'wb') as f:
        f.write(data[:16] + struct.pack('<II', 65535, 1))
        pos = 24
        ident = 100
        while pos < len(data):
            sec, usec, caplen, _ = struct.unpack('<IIII', data[pos:pos + 16])
            pkt = wrap(data[pos + 16:pos + 16 + caplen], ident)
            f.write(struct.pack('<IIII', sec, usec, len(pkt), len(pkt)))
            f.write(pkt)
            pos += 16 + caplen
            ident += 1
    print(f'Created {outpath}')


if __name__ == '__main__':
    main()
