#!/usr/bin/env python3
"""Regenerate tests/pcap/pana_synthetic.pcap in full.

PANA (RFC 5191) over UDP 716, five packets covering the four message types the
parser names and both session identifiers it records, with the EAP identity
exchange that gives it a username.

Run from the tests directory:  python3 gen/gen_pana_synthetic.py
"""

import struct
import sys

LINKTYPE = 1
SNAPLEN = 65535

CLI, SRV = '10.0.0.1', '10.0.0.2'
CLI_PORT, PANA_PORT = 12345, 716

# The original capture has the same pair of addresses on every frame, in both
# directions, so they are not swapped per packet
DMAC = bytes.fromhex('942a6fee8c82')
SMAC = bytes.fromhex('6a70c5aff1f9')

# PANA message types
PANA_CLIENT_INITIATION = 1
PANA_AUTH = 2
PANA_TERMINATION = 3
PANA_NOTIFICATION = 4

# PANA AVP codes
AVP_EAP_PAYLOAD = 2

# EAP codes and types
EAP_REQUEST = 1
EAP_RESPONSE = 2
EAP_TYPE_IDENTITY = 1


def csum(data):
    if len(data) & 1:
        data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return (~s) & 0xffff


def ip4(addr):
    return bytes(map(int, addr.split('.')))


def udp_packet(src, dst, sport, dport, payload):
    """Ethernet + IPv4 + UDP, with both checksums filled in"""
    ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + 8 + len(payload), 1, 0,
                     64, 17, 0, ip4(src), ip4(dst))
    ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]

    udp = struct.pack('>HHHH', sport, dport, 8 + len(payload), 0)
    pseudo = ip[12:20] + struct.pack('>BBH', 0, 17, 8 + len(payload))
    udp = udp[:6] + struct.pack('>H', csum(pseudo + udp + payload)) + udp[8:]

    return DMAC + SMAC + b'\x08\x00' + ip + udp + payload


def avp(code, value, flags=0):
    """PANA AVP: code, flags, length, reserved, then the value padded to 4"""
    return (struct.pack('>HHHH', code, flags, len(value), 0) + value +
            b'\0' * (-len(value) % 4))


def pana(msgType, sessionId, sequence, avps=b'', flags=0):
    """PANA header: reserved, message length, flags, type, session id, sequence"""
    return struct.pack('>HHHHII', 0, 16 + len(avps), flags, msgType,
                       sessionId, sequence) + avps


def eap(code, ident, eapType, data=b''):
    """EAP packet: code, identifier, length, type, data"""
    return struct.pack('>BBHB', code, ident, 5 + len(data), eapType) + data


# The capture's own timings, kept so the file comes out as it was
TIMES = [(1770378339, 598186), (1770378339, 598405), (1770378339, 598540),
         (1770378339, 598683), (1770378339, 598869)]


def sec_pana():
    """One flow, 10.0.0.1:12345 <-> 10.0.0.2:716:

      1. client initiation, no session id yet
      2. auth carrying an EAP Request/Identity
      3. auth carrying the EAP Response/Identity with the username
      4. termination
      5. notification, on a second session id

    The request bit in the flags is clear throughout, so tshark calls each one
    an Answer.
    """
    session1, session2 = 0x12345678, 0xaabbccdd

    return [
        # client initiation has no session id and starts the sequence
        (CLI, SRV, CLI_PORT, PANA_PORT,
         pana(PANA_CLIENT_INITIATION, 0, 1)),

        # the server asks who this is
        (SRV, CLI, PANA_PORT, CLI_PORT,
         pana(PANA_AUTH, session1, 2,
              avp(AVP_EAP_PAYLOAD, eap(EAP_REQUEST, 1, EAP_TYPE_IDENTITY)))),

        # and the client answers, which is where pana.user comes from
        (CLI, SRV, CLI_PORT, PANA_PORT,
         pana(PANA_AUTH, session1, 3,
              avp(AVP_EAP_PAYLOAD, eap(EAP_RESPONSE, 1, EAP_TYPE_IDENTITY,
                                       b'testuser@example.com')))),

        # tear the session down
        (SRV, CLI, PANA_PORT, CLI_PORT,
         pana(PANA_TERMINATION, session1, 4)),

        # and a notification on a different session id, so two are recorded
        (CLI, SRV, CLI_PORT, PANA_PORT,
         pana(PANA_NOTIFICATION, session2, 1)),
    ]


def sec_pana_bad_datagram():
    """A second flow, 10.0.0.1:12346 <-> 10.0.0.2:716, where a datagram that
    doesn't decode must not end parsing:

      1. client initiation
      2. a datagram whose length field says 64 bytes, more than it has
      3. auth carrying the EAP Response/Identity afterbad@example.com, expect it
         as pana.user
    """
    session = 0x0badf00d
    bad = pana(PANA_AUTH, session, 2)
    bad = bad[:2] + struct.pack('>H', 64) + bad[4:]

    return [
        (CLI, SRV, CLI_PORT + 1, PANA_PORT, pana(PANA_CLIENT_INITIATION, 0, 1)),
        (CLI, SRV, CLI_PORT + 1, PANA_PORT, bad),
        (CLI, SRV, CLI_PORT + 1, PANA_PORT,
         pana(PANA_AUTH, session, 3,
              avp(AVP_EAP_PAYLOAD, eap(EAP_RESPONSE, 1, EAP_TYPE_IDENTITY,
                                       b'afterbad@example.com')))),
    ]


def main():
    outpath = sys.argv[1] if len(sys.argv) > 1 else 'pcap/pana_synthetic.pcap'
    out = struct.pack('<IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, SNAPLEN, LINKTYPE)

    for (sec, usec), (src, dst, sport, dport, payload) in zip(TIMES, sec_pana()):
        pkt = udp_packet(src, dst, sport, dport, payload)
        out += struct.pack('<IIII', sec, usec, len(pkt), len(pkt)) + pkt

    for i, (src, dst, sport, dport, payload) in enumerate(sec_pana_bad_datagram()):
        pkt = udp_packet(src, dst, sport, dport, payload)
        out += struct.pack('<IIII', 1770378340, 100000 * i, len(pkt), len(pkt)) + pkt

    with open(outpath, 'wb') as f:
        f.write(out)
    print('Created ' + outpath)


if __name__ == '__main__':
    main()
