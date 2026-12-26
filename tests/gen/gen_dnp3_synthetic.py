#!/usr/bin/env python3
"""Regenerate tests/pcap/dnp3_synthetic.pcap in full.

Three DNP3 conversations:

  10.0.0.1:12345 -> 10.0.0.2:20000   TCP: read class 1, response, then a
                                     write whose frame is split across two
                                     TCP segments, and its response
  10.0.0.3:54321 -> 10.0.0.4:20000   UDP: read class 0, response, cold
                                     restart, response
  10.0.0.5:33100 -> 10.0.0.6:20000   TCP: two DNP3 frames in one segment, the
                                     first link layer only
  10.0.0.7:33200 -> 10.0.0.8:20000   TCP: a response in two transport segments,
                                     an empty segment, and a segment with a
                                     corrupt data CRC, none of which add a
                                     function code
  10.0.0.9:33300 -> 10.0.0.10:20000  TCP: junk ahead of a frame, a frame whose
                                     length is too short, every other function
                                     code, an unsolicited and an authentication
                                     response, then bytes with no start bytes

Run from the tests directory:  python3 gen/gen_dnp3_synthetic.py

The link layer CRCs are computed, so the frames stay correct if the contents
are edited.
"""

import socket
import struct
import sys

LINKTYPE = 1
SNAPLEN = 65535

DNP3_PORT = 20000

# Link layer control byte: direction, primary, and the frame count bit, then
# the function code. 0xc4 is a master sending unconfirmed user data, 0x44 the
# outstation answering, 0x00 a link layer reset from a secondary station.
CTRL_MASTER_DATA = 0xc4
CTRL_OUTSTATION_DATA = 0x44
CTRL_LINK_ONLY = 0x00

# Application function codes
FUNC_READ = 0x01
FUNC_WRITE = 0x02
FUNC_COLD_RESTART = 0x0d
FUNC_RESPONSE = 0x81

# Object group 60 is the class data, variation 1 is class 0 and 2 is class 1
CLASS_0 = bytes([60, 1, 0x06])    # group, variation, qualifier "all"
CLASS_1 = bytes([60, 2, 0x06])

# Transport header: first and final segment of a fragment, sequence 0
TRANSPORT_SINGLE = 0xc0

# Internal indications, the two bytes a response carries
IIN_NONE = bytes([0x00, 0x00])


def dnp3_crc(data):
    """DNP3 CRC-16, poly 0x3d65 reflected, no initial value, complemented at
    the end, and sent low byte first"""
    crc = 0
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xa6bc if crc & 1 else crc >> 1
    return struct.pack('<H', (~crc) & 0xffff)


def dnp3_frame(ctrl, dest, src, payload=b''):
    """Start bytes, length, control, destination, source and a CRC, then the
    payload in 16 byte blocks each with its own CRC. The length counts the
    control, the addresses and the payload."""
    head = bytes([0x05, 0x64, 5 + len(payload), ctrl]) + struct.pack('<HH', dest, src)
    out = head + dnp3_crc(head)
    for i in range(0, len(payload), 16):
        block = payload[i:i + 16]
        out += block + dnp3_crc(block)
    return out


def app(appCtrl, func, body=b''):
    """Transport header, application control, function code, then the objects"""
    return bytes([TRANSPORT_SINGLE, appCtrl, func]) + body


def csum(data):
    if len(data) & 1:
        data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return (~s) & 0xffff


def ip_and_l4(src, dst, proto, l4):
    ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + len(l4), 1, 0, 64, proto, 0,
                     socket.inet_aton(src), socket.inet_aton(dst))
    ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
    return ip + l4


def tcp(smac, dmac, src, dst, sport, dport, seq, ack, flags, payload=b''):
    t = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, 0x50, flags, 8192, 0, 0)
    pseudo = (socket.inet_aton(src) + socket.inet_aton(dst) +
              struct.pack('>BBH', 0, 6, 20 + len(payload)))
    t = t[:16] + struct.pack('>H', csum(pseudo + t + payload)) + t[18:]
    return dmac + smac + b'\x08\x00' + ip_and_l4(src, dst, 6, t + payload)


def udp(smac, dmac, src, dst, sport, dport, payload):
    u = struct.pack('>HHHH', sport, dport, 8 + len(payload), 0)
    pseudo = (socket.inet_aton(src) + socket.inet_aton(dst) +
              struct.pack('>BBH', 0, 17, 8 + len(payload)))
    u = u[:6] + struct.pack('>H', csum(pseudo + u + payload)) + u[8:]
    return dmac + smac + b'\x08\x00' + ip_and_l4(src, dst, 17, u + payload)


BASE = 1770163200

# One pair of MACs for every flow: the master side and the outstation side
MASTER_MAC = bytes.fromhex('001122334455')
OUTSTATION_MAC = bytes.fromhex('00aabbccddee')


def packets():
    out = []

    def at(when, pkt):
        out.append((BASE + when, 0, pkt))

    # ---- TCP, master 10.0.0.1 to outstation 10.0.0.2 --------------------
    c, s = '10.0.0.1', '10.0.0.2'
    cm, sm = MASTER_MAC, OUTSTATION_MAC
    cport = 12345
    cseq, sseq = 1000, 2000

    at(0, tcp(cm, sm, c, s, cport, DNP3_PORT, cseq, 0, 0x02))
    cseq += 1
    at(1, tcp(sm, cm, s, c, DNP3_PORT, cport, sseq, cseq, 0x12))
    sseq += 1
    at(2, tcp(cm, sm, c, s, cport, DNP3_PORT, cseq, sseq, 0x10))

    # read class 1
    read = dnp3_frame(CTRL_MASTER_DATA, 1, 2, app(0xc1, FUNC_READ, CLASS_1))
    at(3, tcp(cm, sm, c, s, cport, DNP3_PORT, cseq, sseq, 0x18, read))
    cseq += len(read)
    at(4, tcp(sm, cm, s, c, DNP3_PORT, cport, sseq, cseq, 0x10))

    answer = dnp3_frame(CTRL_OUTSTATION_DATA, 2, 1, app(0xc1, FUNC_RESPONSE, IIN_NONE))
    at(5, tcp(sm, cm, s, c, DNP3_PORT, cport, sseq, cseq, 0x18, answer))
    sseq += len(answer)
    at(6, tcp(cm, sm, c, s, cport, DNP3_PORT, cseq, sseq, 0x10))

    # a write big enough to need three CRC blocks, split across two segments
    write = dnp3_frame(CTRL_MASTER_DATA, 1, 2,
                       app(0xc2, FUNC_WRITE, bytes(range(0x00, 0x1e))))
    at(7, tcp(cm, sm, c, s, cport, DNP3_PORT, cseq, sseq, 0x18, write[:24]))
    cseq += 24
    at(8, tcp(cm, sm, c, s, cport, DNP3_PORT, cseq, sseq, 0x18, write[24:]))
    cseq += len(write) - 24
    at(9, tcp(sm, cm, s, c, DNP3_PORT, cport, sseq, cseq, 0x10))

    answer2 = dnp3_frame(CTRL_OUTSTATION_DATA, 2, 1, app(0xc2, FUNC_RESPONSE, IIN_NONE))
    at(10, tcp(sm, cm, s, c, DNP3_PORT, cport, sseq, cseq, 0x18, answer2))
    sseq += len(answer2)

    # ---- UDP, master 10.0.0.3 to outstation 10.0.0.4 --------------------
    c, s = '10.0.0.3', '10.0.0.4'
    cm, sm = MASTER_MAC, OUTSTATION_MAC

    at(11, udp(cm, sm, c, s, 54321, DNP3_PORT,
               dnp3_frame(CTRL_MASTER_DATA, 10, 20, app(0xc3, FUNC_READ, CLASS_0))))
    at(12, udp(sm, cm, s, c, DNP3_PORT, 54321,
               dnp3_frame(CTRL_OUTSTATION_DATA, 20, 10,
                          app(0xc3, FUNC_RESPONSE, IIN_NONE + bytes([1, 2, 3])))))
    at(13, udp(cm, sm, c, s, 54321, DNP3_PORT,
               dnp3_frame(CTRL_MASTER_DATA, 10, 20, app(0xc4, FUNC_COLD_RESTART))))
    at(14, udp(sm, cm, s, c, DNP3_PORT, 54321,
               dnp3_frame(CTRL_OUTSTATION_DATA, 20, 10,
                          app(0xc4, FUNC_RESPONSE, IIN_NONE))))

    # ---- TCP, two frames in one segment, from sequence number zero ------
    c, s = '10.0.0.5', '10.0.0.6'
    cm, sm = MASTER_MAC, OUTSTATION_MAC
    cport = 33100
    cseq = sseq = 0

    at(20, tcp(cm, sm, c, s, cport, DNP3_PORT, cseq, 0, 0x02))
    cseq += 1
    at(21, tcp(sm, cm, s, c, DNP3_PORT, cport, sseq, cseq, 0x12))
    sseq += 1
    at(22, tcp(cm, sm, c, s, cport, DNP3_PORT, cseq, sseq, 0x10))

    # a link layer only frame, then a read class 1, in the same segment
    both = (dnp3_frame(CTRL_LINK_ONLY, 20000, 10) +
            dnp3_frame(CTRL_OUTSTATION_DATA, 20000, 10,
                       app(0xc1, FUNC_READ, CLASS_1)))
    at(23, tcp(cm, sm, c, s, cport, DNP3_PORT, cseq, sseq, 0x18, both))
    cseq += len(both)
    at(24, tcp(sm, cm, s, c, DNP3_PORT, cport, sseq, cseq, 0x10))

    # ---- TCP, transport segments that carry no application header -------
    c, s = '10.0.0.7', '10.0.0.8'
    cm, sm = MASTER_MAC, OUTSTATION_MAC
    cport = 33200
    cseq, sseq = 3000, 4000

    at(30, tcp(cm, sm, c, s, cport, DNP3_PORT, cseq, 0, 0x02))
    cseq += 1
    at(31, tcp(sm, cm, s, c, DNP3_PORT, cport, sseq, cseq, 0x12))
    sseq += 1
    at(32, tcp(cm, sm, c, s, cport, DNP3_PORT, cseq, sseq, 0x10))

    def master(when, frame):
        nonlocal cseq
        at(when, tcp(cm, sm, c, s, cport, DNP3_PORT, cseq, sseq, 0x18, frame))
        cseq += len(frame)

    def outstation(when, frame):
        nonlocal sseq
        at(when, tcp(sm, cm, s, c, DNP3_PORT, cport, sseq, cseq, 0x18, frame))
        sseq += len(frame)

    master(33, dnp3_frame(CTRL_MASTER_DATA, 10, 1, app(0xc5, FUNC_READ, CLASS_0)))

    # A response in two transport segments: the first (FIR, sequence 1) holds
    # the application header, the second (FIN, sequence 2) only continues its
    # objects, whose third octet reads as a cold restart if taken for a header
    outstation(34, dnp3_frame(CTRL_OUTSTATION_DATA, 1, 10,
                              bytes([0x41, 0xc5, FUNC_RESPONSE]) + IIN_NONE +
                              bytes([1, 2, 0x00, 0x00, 0x03])))
    outstation(35, dnp3_frame(CTRL_OUTSTATION_DATA, 1, 10,
                              bytes([0x82, 0x00, FUNC_COLD_RESTART, 0x00, 0x01, 0x02])))

    # A segment with FIR and FIN and no application octets, whose CRC would
    # otherwise be read as the application control and function code
    master(36, dnp3_frame(CTRL_MASTER_DATA, 10, 1, bytes([0xc3])))

    # A FIR segment holding a warm restart whose data CRC is corrupt
    bad = bytearray(dnp3_frame(CTRL_MASTER_DATA, 10, 1, app(0xc6, 0x0e)))
    bad[-1] ^= 0xff
    master(37, bytes(bad))

    # And a read the outstation answers in one segment
    master(38, dnp3_frame(CTRL_MASTER_DATA, 10, 1, app(0xc7, FUNC_READ, CLASS_1)))
    outstation(39, dnp3_frame(CTRL_OUTSTATION_DATA, 1, 10, app(0xc7, FUNC_RESPONSE, IIN_NONE)))

    # ---- TCP, bytes between frames and every other function code --------
    c, s = '10.0.0.9', '10.0.0.10'
    cport = 33300
    cseq, sseq = 5000, 6000

    at(40, tcp(cm, sm, c, s, cport, DNP3_PORT, cseq, 0, 0x02))
    cseq += 1
    at(41, tcp(sm, cm, s, c, DNP3_PORT, cport, sseq, cseq, 0x12))
    sseq += 1
    at(42, tcp(cm, sm, c, s, cport, DNP3_PORT, cseq, sseq, 0x10))

    master(43, dnp3_frame(CTRL_MASTER_DATA, 10, 1, app(0xc8, FUNC_READ, CLASS_0)))
    # Junk ahead of a frame, then a frame whose length is under the 5 it must be
    master(44, b'junk' + dnp3_frame(CTRL_MASTER_DATA, 10, 1, app(0xc9, 0x03)))
    short = bytes([0x05, 0x64, 0x03, CTRL_MASTER_DATA]) + struct.pack('<HH', 10, 1)
    master(45, short + dnp3_crc(short) + dnp3_frame(CTRL_MASTER_DATA, 10, 1, app(0xca, 0x04)))
    seq = 0xcb
    for func in [0x00] + list(range(0x05, 0x0d)) + list(range(0x0e, 0x22)):
        master(46, dnp3_frame(CTRL_MASTER_DATA, 10, 1, app(0xc0 | (seq & 0x0f), func)))
        seq += 1
    outstation(47, dnp3_frame(CTRL_OUTSTATION_DATA, 1, 10, app(0xf0, 0x82, IIN_NONE)))
    outstation(48, dnp3_frame(CTRL_OUTSTATION_DATA, 1, 10, app(0xc1, 0x83, IIN_NONE)))
    # Trailing bytes with no start bytes in them
    master(49, b'no start bytes here')

    # ---- TCP, objects that carry data -----------------------------------
    c, s = '10.0.0.11', '10.0.0.12'
    cport = 33400
    cseq, sseq = 7000, 8000

    at(50, tcp(cm, sm, c, s, cport, DNP3_PORT, cseq, 0, 0x02))
    cseq += 1
    at(51, tcp(sm, cm, s, c, DNP3_PORT, cport, sseq, cseq, 0x12))
    sseq += 1
    at(52, tcp(cm, sm, c, s, cport, DNP3_PORT, cseq, sseq, 0x10))

    # Select a control relay output block, one g12v1 with a 16 bit count and index prefix
    crob = bytes([12, 1, 0x28]) + struct.pack('<HH', 1, 7) + struct.pack('<BBIIB', 0x41, 1, 100, 100, 0)
    master(53, dnp3_frame(CTRL_MASTER_DATA, 10, 1, app(0xc0, 0x03, crob)))
    outstation(54, dnp3_frame(CTRL_OUTSTATION_DATA, 1, 10, app(0xc0, FUNC_RESPONSE, IIN_NONE + crob)))
    # A response whose g30v1 analog inputs carry on in a second segment, then a g1v2 in it
    analogs = bytes([30, 1, 0x00, 0, 59]) + b''.join(struct.pack('<Bi', 1, i * 100) for i in range(60))
    whole = bytes([0xc1, FUNC_RESPONSE]) + IIN_NONE + analogs + bytes([1, 2, 0x00, 0, 3, 1, 1, 0x81, 1])
    outstation(55, dnp3_frame(CTRL_OUTSTATION_DATA, 1, 10, b'\x41' + whole[:249]))
    outstation(56, dnp3_frame(CTRL_OUTSTATION_DATA, 1, 10, b'\x82' + whole[249:]))
    # A read only names the time object, the header after it follows right away
    master(57, dnp3_frame(CTRL_MASTER_DATA, 10, 1, app(0xc2, FUNC_READ, bytes([50, 1, 0x07, 1]) + CLASS_0)))

    return out


def main():
    outpath = sys.argv[1] if len(sys.argv) > 1 else 'pcap/dnp3_synthetic.pcap'
    out = struct.pack('<IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, SNAPLEN, LINKTYPE)
    for sec, usec, pkt in packets():
        out += struct.pack('<IIII', sec, usec, len(pkt), len(pkt)) + pkt
    with open(outpath, 'wb') as f:
        f.write(out)
    print('Created ' + outpath)


if __name__ == '__main__':
    main()
