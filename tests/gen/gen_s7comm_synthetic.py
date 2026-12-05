#!/usr/bin/env python3
"""Regenerate tests/pcap/s7comm_synthetic.pcap in full.

Four S7 sessions on TCP 102, each one a TCP handshake, a COTP connection
request and confirm, then S7comm or S7comm-plus on top:

  10.0.0.1:49152  setup communication, then Read Var
  10.0.0.3:49153  setup communication, Write Var, and a bare Ack
  10.0.0.5:49154  S7comm-plus, request, response and notification
  10.0.0.7:49155  setup communication, Read SZL, PI-Service, PLC Stop

Run from the tests directory:  python3 gen/gen_s7comm_synthetic.py

The parameter and data areas are byte literals with a note on what they are;
everything that frames them is built here. Some of the setup communication
parameters are deliberately a couple of bytes short, which is why tshark marks
those frames malformed, and the parser has to cope with it.
"""

import struct
import sys

LINKTYPE = 1
SNAPLEN = 65535

ISO_TCP_PORT = 102

# COTP TPDU codes
COTP_CR = 0xe0
COTP_CC = 0xd0
COTP_DT = 0xf0

# COTP parameter codes
COTP_TPDU_SIZE = 0xc0
COTP_SRC_TSAP = 0xc1
COTP_DST_TSAP = 0xc2

# S7comm protocol ids
S7COMM = 0x32
S7COMM_PLUS = 0x72

# S7comm ROSCTR
JOB = 0x01
ACK = 0x02
ACK_DATA = 0x03
USERDATA = 0x07


def csum(data):
    if len(data) & 1:
        data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return (~s) & 0xffff


def ip4(addr):
    return bytes(map(int, addr.split('.')))


# ---------------------------------------------------------------------------
# ISO-on-TCP framing
# ---------------------------------------------------------------------------
def tpkt(payload):
    """TPKT: version 3, reserved, then the length of the whole thing"""
    return b'\x03\x00' + struct.pack('>H', 4 + len(payload)) + payload


def cotp_connect(code, dstRef, srcRef, srcTsap, dstTsap, tpduSize=0x0a):
    """COTP connection request or confirm, with the TSAPs that say which rack
    and slot is wanted. The length indicator counts everything after itself."""
    params = (bytes([COTP_TPDU_SIZE, 1, tpduSize]) +
              bytes([COTP_SRC_TSAP, 2]) + srcTsap +
              bytes([COTP_DST_TSAP, 2]) + dstTsap)
    body = bytes([code]) + struct.pack('>HH', dstRef, srcRef) + b'\x00' + params
    return tpkt(bytes([len(body)]) + body)


def cotp_data(payload):
    """COTP DT with the end of transmission bit set, which is what carries S7"""
    return tpkt(bytes([0x02, COTP_DT, 0x80]) + payload)


def s7comm(rosctr, pduRef, param, data=b'', error=None):
    """S7comm header, and the error class and code that only an Ack or
    Ack_Data carries"""
    head = struct.pack('>BBHHHH', S7COMM, rosctr, 0, pduRef, len(param), len(data))
    if error is not None:
        head += bytes(error)
    return cotp_data(head + param + data)


def s7comm_plus(version, data):
    """S7comm-plus header: protocol id, version, then the data length"""
    return cotp_data(struct.pack('>BBH', S7COMM_PLUS, version, len(data)) + data)


# ---------------------------------------------------------------------------
# One TCP session, with the timings the capture uses
# ---------------------------------------------------------------------------
class Session:
    """Handshake at +0, +1ms and +2ms, then a packet every 10ms"""

    def __init__(self, index, start):
        self.cip = '10.0.0.%d' % (index * 2 - 1)
        self.sip = '10.0.0.%d' % (index * 2)
        self.cmac = bytes.fromhex('0011223344%02x' % (index * 2 - 1))
        self.smac = bytes.fromhex('0011223344%02x' % (index * 2))
        self.cport = 49151 + index
        self.cseq = index * 2000 - 1000      # 1000, 3000, 5000, 7000
        self.sseq = index * 2000             # 2000, 4000, 6000, 8000
        self.start = start
        self.packets = []

        self._add(True, 0x02, 0.000, ack=0)  # SYN acknowledges nothing yet
        self.cseq += 1
        self._add(False, 0x12, 0.001)        # SYN-ACK
        self.sseq += 1
        self._add(True, 0x10, 0.002)         # ACK
        self.when = 0.010

    def _add(self, fromClient, flags, when, payload=b'', ack=None):
        if fromClient:
            smac, dmac, sip, dip = self.cmac, self.smac, self.cip, self.sip
            sport, dport, seq = self.cport, ISO_TCP_PORT, self.cseq
            ack = self.sseq if ack is None else ack
        else:
            smac, dmac, sip, dip = self.smac, self.cmac, self.sip, self.cip
            sport, dport, seq = ISO_TCP_PORT, self.cport, self.sseq
            ack = self.cseq if ack is None else ack

        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 40 + len(payload), 1, 0,
                         64, 6, 0, ip4(sip), ip4(dip))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        tcp = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, 0x50, flags, 8192, 0, 0)
        pseudo = ip[12:20] + struct.pack('>BBH', 0, 6, 20 + len(payload))
        tcp = tcp[:16] + struct.pack('>H', csum(pseudo + tcp + payload)) + tcp[18:]

        self.packets.append((self.start + when, dmac + smac + b'\x08\x00' + ip + tcp + payload))

    def c(self, payload):
        """Client to server, nothing acknowledges it until the other side speaks"""
        self._add(True, 0x18, self.when, payload)
        self.cseq += len(payload)
        self.when += 0.010

    def s(self, payload):
        self._add(False, 0x18, self.when, payload)
        self.sseq += len(payload)
        self.when += 0.010

    def last(self):
        return self.packets[-1][0]


# Parameter and data areas, kept as bytes with a note on what they hold
SETUP_JOB = bytes([0xf0, 0x00]) + struct.pack('>HH', 0x01e0, 0x01e0)
SETUP_ACK = bytes([0xf0, 0x00]) + struct.pack('>HH', 0x0008, 0x01e0)

# Read Var of one item: variable spec 0x12, S7ANY addressing, DB area, byte 0
READ_ITEM = bytes.fromhex('0401120a10020001000084000000')
# Its answer: return code 0xff, transport BYTE, two bytes of data
READ_ANSWER_PARAM = bytes.fromhex('04')
READ_ANSWER_DATA = bytes.fromhex('ff040008abcd')

# Write Var of one item, DB area at byte 8, with the value in the data area
WRITE_ITEM = bytes.fromhex('0501120a10020001000084000008')
WRITE_VALUE = bytes.fromhex('00040008dead')
WRITE_ANSWER_PARAM = bytes.fromhex('05')
WRITE_ANSWER_DATA = bytes.fromhex('0a')

# Userdata: CPU functions, Read SZL. The parameter head is the same both ways,
# the request and the answer differ in the data area.
SZL_PARAM = bytes.fromhex('0001120411440100')
SZL_REQUEST_DATA = bytes.fromhex('0a000000')
SZL_ANSWER_DATA = bytes.fromhex('0a00000136455337')

# PI-Service, the program invocation that starts and stops the PLC
PI_SERVICE_PARAM = bytes.fromhex('2800000000000000000000')
PI_ANSWER_PARAM = bytes.fromhex('28')
PLC_STOP_PARAM = bytes.fromhex('29000000000000')
PLC_STOP_ANSWER_PARAM = bytes.fromhex('29')


def sessions():
    out = []
    start = 0.0

    # 1: setup communication then Read Var
    s1 = Session(1, start)
    s1.c(cotp_connect(COTP_CR, 0x0000, 0x0001, b'\x01\x00', b'\x01\x02'))
    s1.s(cotp_connect(COTP_CC, 0x0001, 0x0001, b'\x01\x00', b'\x01\x02'))
    s1.c(s7comm(JOB, 1, SETUP_JOB))
    s1.s(s7comm(ACK_DATA, 1, SETUP_ACK, error=(0, 0)))
    s1.c(s7comm(JOB, 2, READ_ITEM))
    s1.s(s7comm(ACK_DATA, 2, READ_ANSWER_PARAM, READ_ANSWER_DATA, error=(0, 0)))
    out.append(s1)

    # 2: setup communication, Write Var, and a bare Ack with no data
    s2 = Session(2, s1.last() + 0.510)
    s2.c(cotp_connect(COTP_CR, 0x0000, 0x0002, b'\x02\x00', b'\x02\x01'))
    s2.s(cotp_connect(COTP_CC, 0x0002, 0x0002, b'\x02\x00', b'\x02\x01'))
    s2.c(s7comm(JOB, 0x0100, SETUP_JOB))
    s2.s(s7comm(ACK_DATA, 0x0100, SETUP_ACK, error=(0, 0)))
    s2.c(s7comm(JOB, 0x0101, WRITE_ITEM, WRITE_VALUE))
    s2.s(s7comm(ACK_DATA, 0x0101, WRITE_ANSWER_PARAM, WRITE_ANSWER_DATA, error=(0x81, 0x04)))
    s2.s(s7comm(ACK, 0x0102, WRITE_ANSWER_PARAM, error=(0, 0)))
    out.append(s2)

    # 3: S7comm-plus, a request, a response and a notification
    s3 = Session(3, s2.last() + 0.510)
    s3.c(cotp_connect(COTP_CR, 0x0000, 0x0003, b'\x01\x00', b'\x01\x00'))
    s3.s(cotp_connect(COTP_CC, 0x0003, 0x0003, b'\x01\x00', b'\x01\x00'))
    # digest length, opcode, then the rest of the PDU
    s3.c(s7comm_plus(3, bytes.fromhex('04aabbccdd3100000000')))
    s3.s(s7comm_plus(3, bytes.fromhex('04112233443200000000')))
    s3.s(s7comm_plus(3, bytes.fromhex('0255663300000000')))
    out.append(s3)

    # 4: setup communication, Read SZL, PI-Service, PLC Stop
    s4 = Session(4, s3.last() + 0.510)
    s4.c(cotp_connect(COTP_CR, 0x0000, 0x0004, b'\x01\x00', b'\x01\x02'))
    s4.s(cotp_connect(COTP_CC, 0x0004, 0x0004, b'\x01\x00', b'\x01\x02'))
    s4.c(s7comm(JOB, 1, SETUP_JOB))
    s4.s(s7comm(ACK_DATA, 1, SETUP_ACK, error=(0, 0)))
    s4.c(s7comm(USERDATA, 2, SZL_PARAM, SZL_REQUEST_DATA))
    s4.s(s7comm(USERDATA, 2, SZL_PARAM, SZL_ANSWER_DATA))
    s4.c(s7comm(JOB, 3, PI_SERVICE_PARAM))
    s4.s(s7comm(ACK_DATA, 3, PI_ANSWER_PARAM, error=(0, 0)))
    s4.c(s7comm(JOB, 4, PLC_STOP_PARAM))
    s4.s(s7comm(ACK_DATA, 4, PLC_STOP_ANSWER_PARAM, error=(0, 0)))
    out.append(s4)

    return out


BASE = 1700000000


def main():
    outpath = sys.argv[1] if len(sys.argv) > 1 else 'pcap/s7comm_synthetic.pcap'
    out = struct.pack('<IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, SNAPLEN, LINKTYPE)

    for session in sessions():
        for when, pkt in session.packets:
            sec = BASE + int(when)
            usec = int(round((when - int(when)) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(pkt), len(pkt)) + pkt

    with open(outpath, 'wb') as f:
        f.write(out)
    print('Created ' + outpath)


if __name__ == '__main__':
    main()
