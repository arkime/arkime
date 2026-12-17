#!/usr/bin/env python3
"""Regenerate tests/pcap/ot_synthetic.pcap in full.

Covers the OT protocols added alongside s7comm:
  - IEC 60870-5-104 (TCP 2404)
  - COTP / ISO-on-TCP without S7comm payload (TCP 102)
  - S7comm-plus header validation (well formed and not)
  - PROFINET DCP (layer 2, ethertype 0x8892)
  - PROFINET IO CM (DCE/RPC connectionless, UDP 34964)
  - BSAP over IP (UDP 1234)
  - MMS and ICCP/TASE.2 (TCP 102)
  - HART-IP (TCP and UDP 5094)

Sessions for the OT protocols Arkime already parsed (Modbus, DNP3, BACnet,
EtherNet/IP, CIP, C12.22, PTP, Synchrophasor, S7comm) were moved here out of
arkime_synthetic so every OT protocol lives in one pcap. The ones carried
over as hex came from that pcap's old base64 blob, the two written out in
full were already generator code.

Run from the tests directory:  python3 gen/gen_ot_synthetic.py
Each section function below documents the session(s) it generates.
"""

import struct
import sys

TS_START = 1700100000.0


def csum(data):
    if len(data) & 1:
        data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return (~s) & 0xffff


def ip4(addr):
    return bytes(map(int, addr.split('.')))


def eth(dmac, smac, ethertype, payload):
    return dmac + smac + struct.pack('>H', ethertype) + payload


def ip_hdr(src, dst, proto, payloadLen):
    ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + payloadLen, 1, 0, 64, proto, 0,
                     ip4(src), ip4(dst))
    return ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]


def tcp(src, dst, smac, dmac, sport, dport, seq, ack, flags, payload=b''):
    ip = ip_hdr(src, dst, 6, 20 + len(payload))
    t = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, 0x50, flags, 8192, 0, 0)
    pseudo = ip[12:20] + struct.pack('>BBH', 0, 6, 20 + len(payload))
    t = t[:16] + struct.pack('>H', csum(pseudo + t + payload)) + t[18:]
    return eth(dmac, smac, 0x0800, ip + t + payload)


def udp(src, dst, smac, dmac, sport, dport, payload, checksum=True):
    ip = ip_hdr(src, dst, 17, 8 + len(payload))
    u = struct.pack('>HHHH', sport, dport, 8 + len(payload), 0)
    if checksum:
        pseudo = ip[12:20] + struct.pack('>BBH', 0, 17, 8 + len(payload))
        u = u[:6] + struct.pack('>H', csum(pseudo + u + payload)) + u[8:]
    return eth(dmac, smac, 0x0800, ip + u + payload)


def rec(sec, usec, data, origlen=None):
    """One pcap record, for the sessions carried over from arkime_synthetic"""
    return (struct.pack("<IIII", sec, usec, len(data),
                        len(data) if origlen is None else origlen) + data)


def records(pkts, start=TS_START, step=0.05):
    """Turn a list of raw frames into pcap records"""
    out = b''
    ts = start
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += step
    return out


###############################################################################
# IEC 60870-5-104
###############################################################################
def apdu_u(cf1):
    return bytes([0x68, 0x04, cf1, 0x00, 0x00, 0x00])


def apdu_s(rsn):
    return bytes([0x68, 0x04, 0x01, 0x00]) + struct.pack('<H', rsn << 1)


def apdu_i(ssn, rsn, asdu):
    return bytes([0x68, 4 + len(asdu)]) + struct.pack('<HH', ssn << 1, rsn << 1) + asdu


def asdu(typeId, vsq, cot, ca, objects):
    return bytes([typeId, vsq, cot, 0x00]) + struct.pack('<H', ca) + objects


def ioa(addr):
    return struct.pack('<I', addr)[:3]


def sec_iec104_master():
    # Session 10.0.0.1:50001 -> 10.0.0.2:2404, a full master/slave exchange:
    #   STARTDT act/con, general interrogation (C_IC_NA_1) act + con,
    #   spontaneous floats (M_ME_NC_1, 2 objects), S-frame ack, TESTFR act/con,
    #   single command (C_SC_NA_1) act + negative confirm, STOPDT act/con
    CLI, SRV = '10.0.0.1', '10.0.0.2'
    CMAC = bytes.fromhex('02ce00000101')
    SMAC = bytes.fromhex('02ce00000102')
    CP, SP = 50001, 2404

    pkts = []
    cseq, sseq = 0x1000, 0x2000

    def c(payload=b'', flags=0x18):
        nonlocal cseq
        p = tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, flags, payload)
        cseq += len(payload) or (1 if flags & 0x03 else 0)
        return p

    def s(payload=b'', flags=0x18):
        nonlocal sseq
        p = tcp(SRV, CLI, SMAC, CMAC, SP, CP, sseq, cseq, flags, payload)
        sseq += len(payload) or (1 if flags & 0x03 else 0)
        return p

    pkts.append(c(flags=0x02))
    pkts.append(s(flags=0x12))
    pkts.append(c(flags=0x10))

    # STARTDT act / con
    pkts.append(c(apdu_u(0x07)))
    pkts.append(s(apdu_u(0x0b)))

    # General interrogation, activation then activation confirmation
    ic = asdu(100, 0x01, 6, 1, ioa(0) + bytes([20]))
    pkts.append(c(apdu_i(0, 0, ic)))
    pkts.append(s(apdu_i(0, 1, asdu(100, 0x01, 7, 1, ioa(0) + bytes([20])))))

    # Two spontaneous short floats
    objs = (ioa(1001) + struct.pack('<fB', 12.5, 0x00) +
            ioa(1002) + struct.pack('<fB', -3.25, 0x00))
    pkts.append(s(apdu_i(1, 1, asdu(13, 0x02, 3, 1, objs))))

    # Supervisory ack from the master
    pkts.append(c(apdu_s(2)))

    # TESTFR act / con
    pkts.append(c(apdu_u(0x43)))
    pkts.append(s(apdu_u(0x83)))

    # Single command to station 2, then a negative activation confirmation
    sc = asdu(45, 0x01, 6, 2, ioa(100) + bytes([0x01]))
    pkts.append(c(apdu_i(1, 2, sc)))
    pkts.append(s(apdu_i(2, 2, asdu(45, 0x01, 7 | 0x40, 2, ioa(100) + bytes([0x01])))))

    # STOPDT act / con then teardown
    pkts.append(c(apdu_u(0x13)))
    pkts.append(s(apdu_u(0x23)))
    pkts.append(c(flags=0x11))
    pkts.append(s(flags=0x11))
    pkts.append(c(flags=0x10))

    return records(pkts, TS_START)


def sec_iec104_sequence():
    # Session 10.0.0.1:50002 -> 10.0.0.2:2404
    # M_SP_NA_1 with SQ set and 5 objects: only the first IOA is on the wire,
    # so iec104.ioa must have exactly one value (4000) for this session.
    # Also a test-bit I-frame (M_ME_NB_1) so iec104:test gets tagged.
    CLI, SRV = '10.0.0.1', '10.0.0.2'
    CMAC = bytes.fromhex('02ce00000101')
    SMAC = bytes.fromhex('02ce00000102')
    CP, SP = 50002, 2404

    pkts = []
    cseq, sseq = 0x3000, 0x4000

    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, 0, 0x02))
    cseq += 1
    pkts.append(tcp(SRV, CLI, SMAC, CMAC, SP, CP, sseq, cseq, 0x12))
    sseq += 1
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x10))

    start = apdu_u(0x07)
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x18, start))
    cseq += len(start)

    sq = asdu(1, 0x80 | 5, 20, 7, ioa(4000) + bytes([0x00, 0x01, 0x00, 0x01, 0x00]))
    frame = apdu_i(0, 0, sq)
    pkts.append(tcp(SRV, CLI, SMAC, CMAC, SP, CP, sseq, cseq, 0x18, frame))
    sseq += len(frame)

    # Test bit set in the cause of transmission
    tb = asdu(11, 0x01, 3 | 0x80, 7, ioa(4100) + struct.pack('<hB', 1234, 0x00))
    frame = apdu_i(1, 0, tb)
    pkts.append(tcp(SRV, CLI, SMAC, CMAC, SP, CP, sseq, cseq, 0x18, frame))
    sseq += len(frame)

    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x10))

    return records(pkts, TS_START + 10)


def sec_iec104_split():
    # Session 10.0.0.1:50003 -> 10.0.0.2:2404
    # One APDU split across two TCP segments and two APDUs inside one segment,
    # so the reassembly loop in the parser is exercised.
    CLI, SRV = '10.0.0.1', '10.0.0.2'
    CMAC = bytes.fromhex('02ce00000101')
    SMAC = bytes.fromhex('02ce00000102')
    CP, SP = 50003, 2404

    pkts = []
    cseq, sseq = 0x5000, 0x6000

    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, 0, 0x02))
    cseq += 1
    pkts.append(tcp(SRV, CLI, SMAC, CMAC, SP, CP, sseq, cseq, 0x12))
    sseq += 1
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x10))

    first = apdu_u(0x07)
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x18, first))
    cseq += len(first)

    # Clock sync command split: 4 bytes then the rest
    cs = asdu(103, 0x01, 6, 3, ioa(0) + bytes([0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07]))
    frame = apdu_i(1, 0, cs)
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x18, frame[:4]))
    cseq += 4
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x18, frame[4:]))
    cseq += len(frame) - 4

    # Two APDUs in one segment: read command then counter interrogation
    rd = apdu_i(2, 0, asdu(102, 0x01, 5, 3, ioa(2001) + bytes([0x00])))
    ci = apdu_i(3, 0, asdu(101, 0x01, 6, 3, ioa(0) + bytes([0x05])))
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x18, rd + ci))
    cseq += len(rd + ci)

    pkts.append(tcp(SRV, CLI, SMAC, CMAC, SP, CP, sseq, cseq, 0x10))

    return records(pkts, TS_START + 20)


###############################################################################
# COTP / ISO-on-TCP with no S7comm payload
###############################################################################
def tpkt(cotp):
    return bytes([0x03, 0x00]) + struct.pack('>H', 4 + len(cotp)) + cotp


def sec_iec104_apdu_too_long():
    # Session 10.0.0.1:50009 -> 10.0.0.2:2404
    # A legal STARTDT first, so the session is classified iec104, then an APDU
    # whose length octet is 0xfe. The protocol caps that octet at 253 and only
    # the classifier used to check it, so an over long APDU on a session that
    # had already been classified went through unnoticed. It has to be tagged
    # iec104:apdu-too-long, and the parser has to stop there.
    CLI, SRV = '10.0.0.1', '10.0.0.2'
    CMAC = bytes.fromhex('02ce00000101')
    SMAC = bytes.fromhex('02ce00000102')
    CP, SP = 50009, 2404

    pkts = []
    cseq, sseq = 0x9000, 0xa000

    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, 0, 0x02))
    cseq += 1
    pkts.append(tcp(SRV, CLI, SMAC, CMAC, SP, CP, sseq, cseq, 0x12))
    sseq += 1
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x10))

    start = apdu_u(0x07)
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x18, start))
    cseq += len(start)

    # 254, one more than the largest the length octet is allowed to hold. Only
    # that octet is needed to reject it, so the rest never goes on the wire.
    tooLong = bytes([0x68, 0xfe]) + bytes(4)
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x18, tooLong))
    cseq += len(tooLong)

    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x10))
    return records(pkts, TS_START + 25)


def sec_cotp_tsap():
    # Session 10.0.0.3:50010 -> 10.0.0.4:102
    # CR/CC carrying TSAPs, a DT frame whose payload is NOT S7comm (0x44), then
    # DR/DC. Must come out as protocols==cotp with no s7comm, and with
    # cotp.srcTsap 0100 / cotp.dstTsap 0102.
    CLI, SRV = '10.0.0.3', '10.0.0.4'
    CMAC = bytes.fromhex('02ce00000201')
    SMAC = bytes.fromhex('02ce00000202')
    CP, SP = 50010, 102

    cr = tpkt(bytes([0x11, 0xe0, 0x00, 0x00, 0x00, 0x01, 0x00,
                     0xc0, 0x01, 0x0a,
                     0xc1, 0x02, 0x01, 0x00,
                     0xc2, 0x02, 0x01, 0x02]))
    cc = tpkt(bytes([0x11, 0xd0, 0x00, 0x01, 0x00, 0x02, 0x00,
                     0xc0, 0x01, 0x0a,
                     0xc1, 0x02, 0x01, 0x00,
                     0xc2, 0x02, 0x01, 0x02]))
    dt = tpkt(bytes([0x02, 0xf0, 0x80, 0x44, 0x55]))
    dr = tpkt(bytes([0x06, 0x80, 0x00, 0x01, 0x00, 0x02, 0x00]))
    dc = tpkt(bytes([0x05, 0xc0, 0x00, 0x01, 0x00, 0x02]))

    pkts = []
    cseq, sseq = 0x7000, 0x8000

    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, 0, 0x02))
    cseq += 1
    pkts.append(tcp(SRV, CLI, SMAC, CMAC, SP, CP, sseq, cseq, 0x12))
    sseq += 1
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x10))

    for payload, fromClient in ((cr, True), (cc, False), (dt, True), (dr, True), (dc, False)):
        if fromClient:
            pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x18, payload))
            cseq += len(payload)
        else:
            pkts.append(tcp(SRV, CLI, SMAC, CMAC, SP, CP, sseq, cseq, 0x18, payload))
            sseq += len(payload)

    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x10))

    return records(pkts, TS_START + 30)


def sec_cotp_notsap():
    # Session 10.0.0.3:50011 -> 10.0.0.4:102
    # CR with no TSAP parameters at all, which the old s7comm classifier
    # ignored outright. Class 1 so cotp.class==1 shows up exactly once.
    CLI, SRV = '10.0.0.3', '10.0.0.4'
    CMAC = bytes.fromhex('02ce00000201')
    SMAC = bytes.fromhex('02ce00000202')
    CP, SP = 50011, 102

    cr = tpkt(bytes([0x06, 0xe0, 0x00, 0x00, 0x00, 0x03, 0x10]))
    cc = tpkt(bytes([0x06, 0xd0, 0x00, 0x03, 0x00, 0x04, 0x10]))
    dt = tpkt(bytes([0x02, 0xf0, 0x80, 0x01, 0x02, 0x03]))

    pkts = []
    cseq, sseq = 0x9000, 0xa000

    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, 0, 0x02))
    cseq += 1
    pkts.append(tcp(SRV, CLI, SMAC, CMAC, SP, CP, sseq, cseq, 0x12))
    sseq += 1
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x10))

    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x18, cr))
    cseq += len(cr)
    pkts.append(tcp(SRV, CLI, SMAC, CMAC, SP, CP, sseq, cseq, 0x18, cc))
    sseq += len(cc)
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x18, dt))
    cseq += len(dt)
    pkts.append(tcp(SRV, CLI, SMAC, CMAC, SP, CP, sseq, cseq, 0x10))

    return records(pkts, TS_START + 40)


###############################################################################
# PROFINET DCP, layer 2
###############################################################################
DCP_MCAST = bytes.fromhex('010ecf000000')


def dcp(frameId, serviceId, serviceType, xid, blocks, delay=0):
    body = (struct.pack('>HBBIHH', frameId, serviceId, serviceType, xid, delay, len(blocks))
            + blocks)
    return body


def dcp_frame(dmac, smac, frameId, serviceId, serviceType, xid, blocks, delay=0):
    frame = eth(dmac, smac, 0x8892,
                dcp(frameId, serviceId, serviceType, xid, blocks, delay))
    if len(frame) < 60:
        frame += b'\0' * (60 - len(frame))
    return frame


def block(option, suboption, value, lead=b''):
    payload = lead + value
    out = bytes([option, suboption]) + struct.pack('>H', len(payload)) + payload
    if len(payload) & 1:
        out += b'\0'
    return out


def sec_cotp_ascii_tsap():
    # Real S7 connections often use ASCII TSAPs rather than rack/slot, which
    # we store as hex. The second one is 10 bytes, longer than we record, so
    # it has to be truncated instead of overrunning the buffer.
    CLI, SRV = '10.0.0.3', '10.0.0.4'
    CMAC = bytes.fromhex('02ce00000201')
    SMAC = bytes.fromhex('02ce00000202')
    CP, SP = 50012, 102

    def cr(srcTsap, dstTsap):
        params = (bytes([0xc0, 0x01, 0x0a]) +
                  bytes([0xc1, len(srcTsap)]) + srcTsap +
                  bytes([0xc2, len(dstTsap)]) + dstTsap)
        return tpkt(bytes([6 + len(params), 0xe0, 0x00, 0x00, 0x00, 0x01, 0x00]) + params)

    pkts = []
    cseq, sseq = 0xb000, 0xc000
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, 0, 0x02))
    cseq += 1
    pkts.append(tcp(SRV, CLI, SMAC, CMAC, SP, CP, sseq, cseq, 0x12))
    sseq += 1
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x10))

    first = cr(b'SNOPCC00', b'SIMATIC-')
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x18, first))
    cseq += len(first)

    second = cr(b'0123456789', b'ABCDEFGHIJ')
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x18, second))
    cseq += len(second)

    pkts.append(tcp(SRV, CLI, SMAC, CMAC, SP, CP, sseq, cseq, 0x10))
    return records(pkts, TS_START + 45)


def s7plus(version, data, trailer=True, dataLen=None):
    """S7comm-plus PDU: protocol id, version, data length, the data, and
    usually a 4 byte trailer. dataLen can be forced to make a bad one."""
    if dataLen is None:
        dataLen = len(data)
    pdu = bytes([0x72, version]) + struct.pack('>H', dataLen) + data
    if trailer:
        pdu += bytes([0x72, version, 0x00, 0x00])
    return tpkt(bytes([0x02, 0xf0, 0x80]) + pdu)


def sec_s7comm_plus():
    # Session 10.0.0.3:50013 -> 10.0.0.4:102
    # Well formed S7comm-plus. Version 2 with the 4 byte trailer real traffic
    # nearly always carries and version 1 without it, so both length relations
    # are covered, then a version 3 frame.
    #
    # Only version 3 carries an integrity part, a digest length byte and that
    # many digest bytes, in front of the opcode. Versions 1 and 2 start with
    # the opcode itself, so nothing may be invented in front of it here. One
    # opcode per frame, all three of them, which is what proves each version's
    # path lands on the right byte: 0x31 Request, 0x32 Response, 0x33
    # Notification.
    CLI, SRV = '10.0.0.3', '10.0.0.4'
    CMAC = bytes.fromhex('02ce00000201')
    SMAC = bytes.fromhex('02ce00000202')
    CP, SP = 50013, 102

    pkts = []
    cseq, sseq = 0xd000, 0xe000
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, 0, 0x02))
    cseq += 1
    pkts.append(tcp(SRV, CLI, SMAC, CMAC, SP, CP, sseq, cseq, 0x12))
    sseq += 1
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x10))

    withTrailer = s7plus(2, bytes([0x31]) + bytes(10))
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x18, withTrailer))
    cseq += len(withTrailer)

    without = s7plus(1, bytes([0x32]) + bytes(10), trailer=False)
    pkts.append(tcp(SRV, CLI, SMAC, CMAC, SP, CP, sseq, cseq, 0x18, without))
    sseq += len(without)

    # Version 3: digest length 4, the digest, then the opcode
    v3 = s7plus(3, bytes([0x04, 0xaa, 0xbb, 0xcc, 0xdd, 0x33]) + bytes(6))
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x18, v3))
    cseq += len(v3)

    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x10))
    return records(pkts, TS_START + 46)


def sec_s7_bad_headers():
    # Session 10.0.0.3:50014 -> 10.0.0.4:102
    # ISO-on-TCP payloads that start with the S7 protocol ids but whose header
    # lengths don't add up, which is what MMS and ICCP/TASE.2 traffic looks
    # like to a parser that only checks the first byte. These must come out as
    # COTP only, never as s7comm or s7comm-plus.
    CLI, SRV = '10.0.0.3', '10.0.0.4'
    CMAC = bytes.fromhex('02ce00000201')
    SMAC = bytes.fromhex('02ce00000202')
    CP, SP = 50014, 102

    # 0x72 claiming 99 bytes of data that aren't there
    badPlus = s7plus(1, bytes([0x31]) + bytes(10), trailer=False, dataLen=99)

    # 0x32 with a valid ROSCTR but parameter and data lengths that don't match
    badS7 = tpkt(bytes([0x02, 0xf0, 0x80]) +
                 bytes([0x32, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x40, 0x00, 0x00]) +
                 bytes(4))

    # 0x32 with a ROSCTR that doesn't exist
    badRosctr = tpkt(bytes([0x02, 0xf0, 0x80]) +
                     bytes([0x32, 0x55, 0x00, 0x00, 0x00, 0x01, 0x00, 0x02, 0x00, 0x00]) +
                     bytes([0x04, 0x00]))

    pkts = []
    cseq, sseq = 0xf000, 0x10000
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, 0, 0x02))
    cseq += 1
    pkts.append(tcp(SRV, CLI, SMAC, CMAC, SP, CP, sseq, cseq, 0x12))
    sseq += 1
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x10))
    for payload in (badPlus, badS7, badRosctr):
        pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x18, payload))
        cseq += len(payload)
    pkts.append(tcp(SRV, CLI, SMAC, CMAC, SP, CP, sseq, cseq, 0x10))
    return records(pkts, TS_START + 47)


def sec_cotp_offport():
    """COTP on a port other than 102. The TSAPs and the class are in the CR,
    which arrives before any S7comm payload could confirm the protocol, so a
    CR carrying TSAP parameters has to be enough on its own. A PLC reached
    through a NAT on 10102 looks like this."""
    CLI, SRV = '10.0.0.3', '10.0.0.4'
    CMAC = bytes.fromhex('02ce00000201')
    SMAC = bytes.fromhex('02ce00000202')
    CP, SP = 50015, 10102

    cr = tpkt(bytes([0x11, 0xe0, 0x00, 0x00, 0x00, 0x05, 0x00,
                     0xc0, 0x01, 0x0a,
                     0xc1, 0x02, 0x02, 0x00,
                     0xc2, 0x02, 0x02, 0x01]))
    cc = tpkt(bytes([0x11, 0xd0, 0x00, 0x05, 0x00, 0x06, 0x00,
                     0xc0, 0x01, 0x0a,
                     0xc1, 0x02, 0x02, 0x00,
                     0xc2, 0x02, 0x02, 0x01]))
    # a DT whose payload is not S7comm, so the session stays COTP only
    dt = tpkt(bytes([0x02, 0xf0, 0x80, 0x44, 0x55]))

    pkts = []
    cseq, sseq = 0x11000, 0x12000
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, 0, 0x02))
    cseq += 1
    pkts.append(tcp(SRV, CLI, SMAC, CMAC, SP, CP, sseq, cseq, 0x12))
    sseq += 1
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x10))
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x18, cr))
    cseq += len(cr)
    pkts.append(tcp(SRV, CLI, SMAC, CMAC, SP, CP, sseq, cseq, 0x18, cc))
    sseq += len(cc)
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x18, dt))
    cseq += len(dt)
    pkts.append(tcp(SRV, CLI, SMAC, CMAC, SP, CP, sseq, cseq, 0x10))
    return records(pkts, TS_START + 48)


def sec_profinet_mixed_case_name():
    """A station name with capitals in it. profinet.stationName is a
    lotermfield, so the query term gets lowercased and the stored value has to
    be lowercased to match. The vendor value is a termfield and stays as sent."""
    ENG = bytes.fromhex('02ce00000a01')
    PLC = bytes.fromhex('02ce00000a02')

    blocks = (block(0x02, 0x01, b'Siemens AG S7-1500', lead=b'\x00\x00') +
              block(0x02, 0x02, b'PLC-Line1', lead=b'\x00\x00'))
    res = dcp_frame(ENG, PLC, 0xfeff, 0x05, 0x01, 0x05000005, blocks)

    return records([res], TS_START + 49)


def sec_profinet_dcp_identify():
    # Two layer 2 sessions keyed on the MAC pair:
    #   02:ce:00:00:03:01 -> DCP multicast : Identify request filtered on
    #                                        NameOfStation "plc-1"
    #   02:ce:00:00:03:02 -> 02:ce:00:00:03:01 : Identify response with the
    #                        vendor string, station name, device id and IP block
    ENG = bytes.fromhex('02ce00000301')
    PLC = bytes.fromhex('02ce00000302')

    req = dcp_frame(DCP_MCAST, ENG, 0xfefe, 0x05, 0x00, 0x01000001,
                    block(0x02, 0x02, b'plc-1'), delay=0x0080)

    blocks = (block(0x02, 0x01, b'S7-300', lead=b'\x00\x00') +
              block(0x02, 0x02, b'plc-cell-1', lead=b'\x00\x00') +
              block(0x02, 0x03, struct.pack('>HH', 0x002a, 0x0301), lead=b'\x00\x00') +
              block(0x01, 0x02, ip4('192.168.0.50') + ip4('255.255.255.0') + ip4('192.168.0.1'),
                    lead=b'\x00\x00'))
    res = dcp_frame(ENG, PLC, 0xfeff, 0x05, 0x01, 0x01000001, blocks)

    return records([req, res], TS_START + 50)


def sec_profinet_dcp_set():
    # Session 02:ce:00:00:04:01 <-> 02:ce:00:00:04:02
    # Set request renaming the station, which must raise profinet:dcp-set,
    # then the Set response.
    ENG = bytes.fromhex('02ce00000401')
    PLC = bytes.fromhex('02ce00000402')

    setreq = dcp_frame(PLC, ENG, 0xfefd, 0x04, 0x00, 0x02000002,
                       block(0x02, 0x02, b'evil-plc', lead=b'\x00\x01'))
    setres = dcp_frame(ENG, PLC, 0xfefd, 0x04, 0x01, 0x02000002,
                       block(0x02, 0x02, b'', lead=b'\x00\x00'))

    return records([setreq, setres], TS_START + 60)


def sec_profinet_dcp_get_hello():
    # Session 02:ce:00:00:05:01 <-> 02:ce:00:00:05:02
    # Get request (bare option/suboption pairs, no block lengths), Get response,
    # and a Hello announcement. Exercises the pair-list path in the parser.
    ENG = bytes.fromhex('02ce00000501')
    PLC = bytes.fromhex('02ce00000502')

    getreq = dcp_frame(PLC, ENG, 0xfefd, 0x03, 0x00, 0x03000003,
                       bytes([0x02, 0x02, 0x01, 0x02]))
    getres = dcp_frame(ENG, PLC, 0xfefd, 0x03, 0x01, 0x03000003,
                       block(0x02, 0x02, b'plc-get', lead=b'\x00\x00'))
    hello = dcp_frame(DCP_MCAST, PLC, 0xfefc, 0x06, 0x00, 0x03000004,
                      block(0x02, 0x02, b'plc-2', lead=b'\x00\x00'))

    return records([getreq, getres, hello], TS_START + 70)


def sec_profinet_rt_unknown_ether():
    # Cyclic RT data (frame id 0x8000) and an alarm frame (0xfc01) on the same
    # ethertype. Neither is DCP, so neither gets a profinet session; both fall
    # through to arkime_packet_unknown_ether and land in the one unknown ether
    # session for this ethertype.
    IO1 = bytes.fromhex('02ce00000601')
    IO2 = bytes.fromhex('02ce00000602')

    rt = eth(IO2, IO1, 0x8892, struct.pack('>H', 0x8000) + bytes(40) + b'\x35\x00\x00')
    alarm = eth(IO2, IO1, 0x8892, struct.pack('>H', 0xfc01) + bytes(40))

    return records([rt, alarm], TS_START + 80)


###############################################################################
# PROFINET IO CM, DCE/RPC connectionless over UDP 34964
###############################################################################
PNIO_DEVICE = bytes.fromhex('0100a0de976cd111827100a02442df7d')
PNIO_CONTROLLER = bytes.fromhex('0200a0de976cd111827100a02442df7d')
PNIO_SUPERVISOR = bytes.fromhex('0300a0de976cd111827100a02442df7d')

OBJ_UUID = bytes.fromhex('dea000006c97d111827100a02442df7d')
ACT_UUID = bytes.fromhex('112233445566778899aabbccddeeff00')


def uuid_drep(uuid, bigEndian):
    """DCE/RPC sends the first three UUID fields (4, 2 and 2 bytes) in the
    byte order the drep asks for. The constants above are little endian."""
    if not bigEndian:
        return uuid
    return uuid[0:4][::-1] + uuid[4:6][::-1] + uuid[6:8][::-1] + uuid[8:16]


def pnio_rpc(ptype, ifUuid, opnum, seqnum, stub=b'', bigEndian=False):
    e = '>' if bigEndian else '<'
    hdr = bytearray(80)
    hdr[0] = 0x04                 # DCE/RPC version 4, connectionless
    hdr[1] = ptype                # 0 request, 2 response
    hdr[2] = 0x20                 # flags1, idempotent
    hdr[3] = 0x00                 # flags2
    hdr[4] = 0x00 if bigEndian else 0x10       # drep, NDR byte order
    hdr[5] = 0x00
    hdr[6] = 0x00
    hdr[7] = 0x00                 # serial high
    hdr[8:24] = uuid_drep(OBJ_UUID, bigEndian)
    hdr[24:40] = uuid_drep(ifUuid, bigEndian)
    hdr[40:56] = uuid_drep(ACT_UUID, bigEndian)
    hdr[56:60] = struct.pack(e + 'I', 0)       # server boot time
    hdr[60:64] = struct.pack(e + 'I', 1)       # interface version
    hdr[64:68] = struct.pack(e + 'I', seqnum)
    hdr[68:70] = struct.pack(e + 'H', opnum)
    hdr[70:72] = struct.pack(e + 'H', 0xffff)  # interface hint
    hdr[72:74] = struct.pack(e + 'H', 0xffff)  # activity hint
    hdr[74:76] = struct.pack(e + 'H', len(stub))
    hdr[76:78] = struct.pack(e + 'H', 0)       # fragment number
    hdr[78] = 0x00                             # auth protocol
    hdr[79] = 0x00                             # serial low
    return bytes(hdr) + stub


def sec_profinet_cm_device():
    # Session 10.0.0.5:49152 <-> 10.0.0.6:34964 on the PNIO device interface:
    # Connect request/response, Write, Control and Release. Every opnum name
    # must land in profinet.cmService.
    CLI, SRV = '10.0.0.5', '10.0.0.6'
    CMAC = bytes.fromhex('02ce00000701')
    SMAC = bytes.fromhex('02ce00000702')
    CP, SP = 49152, 34964

    pkts = []
    seq = 1
    for ptype, opnum in ((0, 0), (2, 0), (0, 3), (2, 3), (0, 4), (2, 4), (0, 1), (2, 1)):
        stub = bytes(range(16))
        payload = pnio_rpc(ptype, PNIO_DEVICE, opnum, seq, stub)
        if ptype == 0:
            pkts.append(udp(CLI, SRV, CMAC, SMAC, CP, SP, payload))
            seq += 1
        else:
            pkts.append(udp(SRV, CLI, SMAC, CMAC, SP, CP, payload))

    return records(pkts, TS_START + 90)


def sec_profinet_cm_controller():
    # Session 10.0.0.7:49153 -> 10.0.0.6:34964 on the controller interface,
    # a Read (opnum 2). Keeps profinet.cmInterface==Controller to one session.
    CLI, SRV = '10.0.0.7', '10.0.0.6'
    CMAC = bytes.fromhex('02ce00000801')
    SMAC = bytes.fromhex('02ce00000702')

    req = pnio_rpc(0, PNIO_CONTROLLER, 2, 1, bytes(8))
    res = pnio_rpc(2, PNIO_CONTROLLER, 2, 1, bytes(8))

    return records([udp(CLI, SRV, CMAC, SMAC, 49153, 34964, req),
                    udp(SRV, CLI, SMAC, CMAC, 34964, 49153, res)], TS_START + 100)


def sec_profinet_cm_notpnio():
    # Session 10.0.0.7:49154 -> 10.0.0.6:34964 carrying DCE/RPC with an
    # interface UUID that is not PROFINET. Must NOT be tagged profinet-cm.
    CLI, SRV = '10.0.0.7', '10.0.0.6'
    CMAC = bytes.fromhex('02ce00000801')
    SMAC = bytes.fromhex('02ce00000702')

    other = bytes.fromhex('0f0e0d0c0b0a09080706050403020100')
    req = pnio_rpc(0, other, 0, 1, bytes(8))

    return records([udp(CLI, SRV, CMAC, SMAC, 49154, 34964, req)], TS_START + 110)


def sec_profinet_cm_bigendian():
    # Session 10.0.0.7:49155 <-> 10.0.0.6:34964 with a big endian NDR drep,
    # which DCE/RPC allows even though PROFINET stacks send little endian. The
    # interface UUID and the opnum are both byte swapped, so matching only the
    # little endian UUID would leave this unclassified. Supervisor interface,
    # Connect (opnum 0).
    CLI, SRV = '10.0.0.7', '10.0.0.6'
    CMAC = bytes.fromhex('02ce00000801')
    SMAC = bytes.fromhex('02ce00000702')

    req = pnio_rpc(0, PNIO_SUPERVISOR, 0, 1, bytes(8), bigEndian=True)
    res = pnio_rpc(2, PNIO_SUPERVISOR, 0, 1, bytes(8), bigEndian=True)

    return records([udp(CLI, SRV, CMAC, SMAC, 49155, 34964, req),
                    udp(SRV, CLI, SMAC, CMAC, 34964, 49155, res)], TS_START + 115)


###############################################################################
# BSAP over IP
###############################################################################
def bsap_ip(msgFunc, body=b'', numMsg=1, mesSeq=0, resSeq=0):
    # headerSize is always 14: the sizes, the count, the function and the two
    # sequence numbers
    return struct.pack('<HHHII', 14, numMsg, msgFunc, mesSeq, resSeq) + body


def bsap_req(appFunc, nodeStatus, funcCode, sequence, data=b''):
    body = (struct.pack('<I', len(data)) + bytes([0x0c]) +
            struct.pack('<I', sequence) + bytes([appFunc, nodeStatus, funcCode]) + data)
    return body


def bsap_res(respStatus, nme, sequence, data=b''):
    body = (struct.pack('<I', len(data)) + bytes([0x0c]) +
            struct.pack('<I', sequence) + bytes([respStatus, nme]) + data)
    return body


# The bytes between the function code and the first signal name, whose meaning
# isn't documented. Real traffic has five of them ending in the name count.
def bsap_names(names):
    return bytes([0x03, 0xd0, 0x01, 0x0f, len(names)]) + b''.join(n + b'\x00' for n in names)


def sec_bsap():
    # Session 10.0.0.8:50020 <-> 10.0.0.9:1234
    #   RDB read-signal-by-address, a response, a bare poll (14 byte header
    #   with no messages), read-signal-by-name with two signal names, an RDB
    #   write-signal-by-name which must raise bsap:write, and a diagnostics
    #   request whose application function is not RDB.
    CLI, SRV = '10.0.0.8', '10.0.0.9'
    CMAC = bytes.fromhex('02ce00000901')
    SMAC = bytes.fromhex('02ce00000902')
    CP, SP = 50020, 1234

    read = bsap_ip(0x0006, bsap_req(0xa0, 0x00, 0x00, 257, bytes([0x01, 0x02, 0x03, 0x04])),
                   mesSeq=257, resSeq=256)
    resp = bsap_ip(0x0005, bsap_res(0x00, 0x07, 257, bytes([0xaa, 0xbb])),
                   mesSeq=256, resSeq=257)
    poll = bsap_ip(0x0000, numMsg=0, resSeq=258)
    byname = bsap_ip(0x0006, bsap_req(0xa0, 0x00, 0x04, 258,
                                      bsap_names([b'@GV.TANK1LEVEL', b'@GV.PUMP2RUN'])),
                     mesSeq=258, resSeq=257)
    write = bsap_ip(0x0084, bsap_req(0xa0, 0x02, 0x84, 259,
                                     bsap_names([b'@GV.SETPOINT'])),
                    mesSeq=259, resSeq=258)
    diag = bsap_ip(0x0086, bsap_req(0x48, 0x00, 0x00, 260, bytes([0x09])),
                   mesSeq=260, resSeq=259)

    return records([udp(CLI, SRV, CMAC, SMAC, CP, SP, read),
                    udp(SRV, CLI, SMAC, CMAC, SP, CP, resp),
                    udp(CLI, SRV, CMAC, SMAC, CP, SP, poll),
                    udp(CLI, SRV, CMAC, SMAC, CP, SP, byname),
                    udp(CLI, SRV, CMAC, SMAC, CP, SP, write),
                    udp(SRV, CLI, SMAC, CMAC, SP, CP, resp),
                    udp(CLI, SRV, CMAC, SMAC, CP, SP, diag)], TS_START + 120)


def sec_bsap_serial():
    # BSAP serial framing (DLE STX ... DLE ETX) sent over UDP, which is what
    # the real world BSAP captures carry on udp/1235. It is a different
    # framing with its own parser upstream, so Arkime must not claim it as
    # BSAP over IP and must not invent fields for it.
    CLI, SRV = '10.0.0.8', '10.0.0.9'
    CMAC = bytes.fromhex('02ce00000901')
    SMAC = bytes.fromhex('02ce00000902')

    req = bytes.fromhex('100201eba0e30803000401400f014047562e4153332e001003a94d')
    res = bytes.fromhex('100200eb03e308a000000182df82be10039102')

    return records([udp(CLI, SRV, CMAC, SMAC, 50021, 1235, req),
                    udp(SRV, CLI, SMAC, CMAC, 1235, 50021, res),
                    # the same serial framing on the BSAP over IP port
                    udp(CLI, SRV, CMAC, SMAC, 50022, 1234, req)], TS_START + 130)


def sec_iec104_nohandshake():
    # Real IEC 104 captures are nearly all mid stream with no handshake, so
    # classification has to work off the port and the frame itself.
    CLI, SRV = '10.0.0.1', '10.0.0.2'
    CMAC = bytes.fromhex('02ce00000101')
    SMAC = bytes.fromhex('02ce00000102')

    frame = apdu_i(7, 9, asdu(36, 0x01, 3, 99, ioa(7000) + struct.pack('<fB', 1.5, 0) + bytes(7)))
    ack = apdu_s(8)

    return records([tcp(SRV, CLI, SMAC, CMAC, 2404, 50004, 0x7000, 0x8000, 0x18, frame),
                    tcp(CLI, SRV, CMAC, SMAC, 50004, 2404, 0x8000, 0x7000 + len(frame), 0x18, ack)],
                   TS_START + 140)



###############################################################################
# Builders for the sessions carried over from arkime_synthetic
###############################################################################
# One MAC pair, used in both directions, which is what those captures had
OLD_SMAC = bytes.fromhex('6a70c5aff1f9')
OLD_DMAC = bytes.fromhex('942a6fee8c83')


def mbap(txid, unit, pdu):
    """Modbus TCP: transaction id, protocol 0, the length, unit id, then the
    protocol data unit"""
    return struct.pack('>HHHB', txid, 0, 1 + len(pdu), unit) + pdu


def dnp3_crc(data):
    """DNP3 CRC-16, poly 0x3d65 reflected, complemented, low byte first"""
    crc = 0
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xa6bc if crc & 1 else crc >> 1
    return struct.pack('<H', (~crc) & 0xffff)


def dnp3_frame(ctrl, dest, src, payload=b''):
    """DNP3 link frame, with the header CRC and one per 16 byte data block"""
    head = bytes([0x05, 0x64, 5 + len(payload), ctrl]) + struct.pack('<HH', dest, src)
    out = head + dnp3_crc(head)
    for i in range(0, len(payload), 16):
        out += payload[i:i + 16] + dnp3_crc(payload[i:i + 16])
    return out


def ptp(messageType, control, sequence, body, logInterval=0, flags=0,
        clockId='001b19fffe010203', portId=1):
    """PTP v2 header then the message body. The length covers both."""
    return (struct.pack('>BBHBBH', messageType, 2, 34 + len(body), 0, 0, flags) +
            bytes(8) +                      # correction field
            bytes(4) +                      # reserved
            bytes.fromhex(clockId) + struct.pack('>HH', portId, sequence) +
            bytes([control, logInterval]) + body)


def bvlc(apdu, function=0x0a):
    """BACnet/IP: BVLC type, function, length, then an NPDU holding the APDU.
    Function 0x0a is an original unicast NPDU."""
    npdu = bytes([0x01, 0x00]) + apdu          # version 1, no special control
    return bytes([0x81, function]) + struct.pack('>H', 4 + len(npdu)) + npdu


def crc_ccitt(data):
    """CRC-CCITT as IEEE C37.118 uses it on every synchrophasor frame"""
    crc = 0xffff
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xffff if crc & 0x8000 else (crc << 1) & 0xffff
    return struct.pack('>H', crc)


def c37118(sync, idcode, soc, fracsec, body):
    """Synchrophasor frame: sync word, frame size, id code, the time, the body
    and a CRC over all of it"""
    frame = (struct.pack('>HHHII', sync, 14 + len(body) + 2, idcode, soc, fracsec)
             + body)
    return frame + crc_ccitt(frame)


def tlv(tag, value):
    """One BER element, for the C12.22 association request"""
    return bytes([tag]) + bytes([len(value)]) + value


def oid(dotted):
    """A BER object identifier, which C12.22 uses for the AP titles"""
    parts = [int(x) for x in dotted.split('.')]
    body = bytes([parts[0] * 40 + parts[1]])
    for n in parts[2:]:
        if n < 128:
            body += bytes([n])
        else:
            chunk = [n & 0x7f]
            n >>= 7
            while n:
                chunk.insert(0, 0x80 | (n & 0x7f))
                n >>= 7
            body += bytes(chunk)
    return tlv(0x06, body)


def old_tcp(cip, sip, cport, sport, cseq, sseq, exchanges, start,
            cmac=None, smac=None, swap=False, handshakeStep=1, dataStart=None):
    """A handshake then the data below it, one second apart, the way those
    captures were written. exchanges is a list of (fromClient, payload).

    Most of those captures put the same MAC pair on every frame whichever way
    it was going, so the addresses are only swapped per direction when the
    capture did that.
    """
    cmac = cmac or OLD_SMAC      # the source address on the client's frames
    smac = smac or OLD_DMAC      # what the client's frames are addressed to
    serverMacs = (smac, cmac) if swap else (cmac, smac)

    def client(flags, seq, ack, payload=b''):
        return tcp(cip, sip, cmac, smac, cport, sport, seq, ack, flags, payload)

    def server(flags, seq, ack, payload=b''):
        return tcp(sip, cip, serverMacs[0], serverMacs[1], sport, cport, seq, ack,
                   flags, payload)

    # some of those captures stepped a second per handshake packet, others
    # put the whole handshake on one timestamp
    out = [rec(start, 0, client(0x02, cseq, 0))]
    cseq += 1
    out.append(rec(start + handshakeStep, 0, server(0x12, sseq, cseq)))
    sseq += 1
    out.append(rec(start + 2 * handshakeStep, 0, client(0x10, cseq, sseq)))

    when = start + 3 if dataStart is None else dataStart
    for fromClient, payload in exchanges:
        if fromClient:
            out.append(rec(when, 0, client(0x18, cseq, sseq, payload)))
            cseq += len(payload)
        else:
            out.append(rec(when, 0, server(0x18, sseq, cseq, payload)))
            sseq += len(payload)
        when += 1
    return out


###############################################################################
# Moved here from arkime_synthetic so the OT protocols are in one pcap
###############################################################################
def sec_modbus_read_and_exception():
    """Modbus TCP: the same read, its answer of twenty zero bytes, then an
    exception response, function 0x83 with code 2, illegal data address.
    10.3.3.100:56003 -> 10.3.3.1:502"""
    read = mbap(1, 1, bytes([0x03]) + struct.pack('>HH', 0, 10))
    answer = mbap(1, 1, bytes([0x03, 20]) + bytes(20))
    exception = mbap(2, 1, bytes([0x83, 0x02]))
    return old_tcp('10.3.3.100', '10.3.3.1', 56003, 502, 1000, 2000,
                   [(True, read), (False, answer), (False, exception)], 1737752621)

def sec_ptp_sync():
    """A PTP Sync on the event port, 319. Control field 0 is Sync, and the
    body is the ten byte origin timestamp."""
    return [rec(1737752820, 0,
                udp('10.20.6.100', '10.20.6.1', OLD_SMAC, OLD_DMAC, 319, 319,
                    ptp(0x00, control=0x00, sequence=0, flags=0x0200, body=bytes(10))))]

def sec_ptp_announce():
    """A PTP Announce on the general port, 320. Control field 5 is "other" and
    the body carries the grandmaster data, left as zeros here."""
    return [rec(1737752821, 0,
                udp('10.20.6.100', '10.20.6.1', OLD_SMAC, OLD_DMAC, 320, 320,
                    ptp(0x0b, control=0x05, sequence=1, logInterval=1, body=bytes(30)),
                    checksum=False))]

def sec_dnp3_read():
    """DNP3 over UDP: a class 0 read (group 60 variation 1, all objects), and
    the response. 10.20.10.100:49300 -> 10.20.10.1:20000

    Both are unconfirmed user data link frames with correct CRCs, the parser
    skips a frame whose first data block fails its CRC.
    """
    read = dnp3_frame(0xc4, 1, 10, bytes([0xc0, 0xc0, 0x01, 0x3c, 0x01, 0x06]))
    answer = dnp3_frame(0x44, 10, 1, bytes([0xc0, 0xc0, 0x81, 0x00, 0x00]))
    return [
        rec(1737752850, 0, udp('10.20.10.100', '10.20.10.1', OLD_SMAC, OLD_DMAC,
                               49300, 20000, read)),
        rec(1737752851, 0, udp('10.20.10.1', '10.20.10.100', OLD_SMAC, OLD_DMAC,
                               20000, 49300, answer)),
    ]

def sec_bacnet_read_property():
    """BACnet/IP readProperty of the object name of analog input 1, and the
    complex ack carrying "AHU-1". 10.20.12.100 <-> 10.20.12.1 on 47808."""
    objectId = bytes([0x0c]) + struct.pack('>I', 1)     # context tag 0
    propertyId = bytes([0x19, 0x4d])                    # context tag 1, object-name

    # confirmed request, max response 0x05, invoke id 1, service readProperty
    request = bytes([0x00, 0x05, 0x01, 0x0c]) + objectId + propertyId

    # complex ack with the name in an opening/closing tag 3
    name = bytes([0x75, 0x06, 0x00]) + b'AHU-1'
    answer = (bytes([0x30, 0x01, 0x0c]) + objectId + propertyId +
              bytes([0x3e]) + name + bytes([0x3f]))

    return [
        rec(1737752870, 0, udp('10.20.12.100', '10.20.12.1', OLD_SMAC, OLD_DMAC,
                               47808, 47808, bvlc(request))),
        rec(1737752871, 0, udp('10.20.12.1', '10.20.12.100', OLD_SMAC, OLD_DMAC,
                               47808, 47808, bvlc(answer))),
    ]

def sec_synchrophasor_command_and_config():
    """IEEE C37.118: a command frame turning data off, then a CFG-2 describing
    one PMU. 10.20.13.100:49500 -> 10.20.13.1:4712"""
    SOC = 0x67940130

    # sync 0xaa41 is a command frame, command 1 is "turn off data"
    command = c37118(0xaa41, 42, SOC, 0, struct.pack('>H', 1))

    # sync 0xaa32 is CFG-2: the time base, then one PMU's station name, id,
    # formats and channel names, and the data rate at the end
    config = c37118(0xaa32, 43, SOC, 0,
                    struct.pack('>IH', 1000000, 1) +
                    b'TESTPMU         ' +
                    struct.pack('>HHHHH', 43, 0x000f, 1, 0, 0) +
                    b'VA              ' +
                    bytes.fromhex('0000000000000001') +
                    struct.pack('>H', 30))

    return [
        rec(1737752880, 0, udp('10.20.13.100', '10.20.13.1', OLD_SMAC, OLD_DMAC,
                               49500, 4712, command)),
        rec(1737752881, 0, udp('10.20.13.1', '10.20.13.100', OLD_SMAC, OLD_DMAC,
                               4712, 49500, config)),
    ]

def sec_s7comm_read_var():
    """S7comm Read Var of one byte in DB1, its answer, and an S7comm-plus
    request on the same connection. 10.20.18.100:50000 -> 10.20.18.1:102.
    The handshake here shares one timestamp, as that capture had it."""
    read = tpkt(bytes([0x02, 0xf0, 0x80]) +
                bytes.fromhex('32010000000100 0e0000'.replace(' ', '')) +
                bytes.fromhex('0401120a10040001000184000000'))
    answer = tpkt(bytes([0x02, 0xf0, 0x80]) +
                  bytes.fromhex('320300000001000200088104') +
                  bytes.fromhex('0401ff0400080000002a'))
    # Version 1, so the opcode (0x31 Request) is the first data byte and no
    # integrity part comes in front of it
    plus = tpkt(bytes([0x02, 0xf0, 0x80]) +
                bytes.fromhex('72010006') + bytes.fromhex('310000000000'))

    cip, sip, cport = '10.20.18.100', '10.20.18.1', 50000
    cseq, sseq = 5000, 6000
    out = [rec(1737752930, 0, tcp(cip, sip, OLD_SMAC, OLD_DMAC, cport, 102, cseq, 0, 0x02))]
    cseq += 1
    out.append(rec(1737752930, 0, tcp(sip, cip, OLD_SMAC, OLD_DMAC, 102, cport, sseq, cseq, 0x12)))
    sseq += 1
    out.append(rec(1737752930, 0, tcp(cip, sip, OLD_SMAC, OLD_DMAC, cport, 102, cseq, sseq, 0x10)))
    out.append(rec(1737752931, 0, tcp(cip, sip, OLD_SMAC, OLD_DMAC, cport, 102, cseq, sseq, 0x18, read)))
    cseq += len(read)
    out.append(rec(1737752932, 0, tcp(sip, cip, OLD_SMAC, OLD_DMAC, 102, cport, sseq, cseq, 0x18, answer)))
    sseq += len(answer)
    out.append(rec(1737752933, 0, tcp(cip, sip, OLD_SMAC, OLD_DMAC, cport, 102, cseq, sseq, 0x18, plus)))
    return out

def sec_c1222_association():
    """An ANSI C12.22 association request, which is BER: the called and
    calling AP titles as object identifiers, their invocation ids, and a short
    user information element. 10.20.20.100:50200 -> 10.20.20.1:1153"""
    body = (tlv(0xa2, oid('2.16.0.2.0.1')) +      # called AP title
            tlv(0xa6, oid('2.16.0.2.0.2')) +      # calling AP title
            tlv(0xa4, tlv(0x02, bytes([1]))) +    # called AP invocation id
            tlv(0xa8, tlv(0x02, bytes([2]))) +    # calling AP invocation id
            tlv(0xbe, tlv(0x28, tlv(0x81, bytes.fromhex('00300001')))))
    return old_tcp('10.20.20.100', '10.20.20.1', 50200, 1153, 9000, 10000,
                   [(True, tlv(0x60, body))], 1737752950,
                   handshakeStep=0, dataStart=1737752951)

def legacy_176_tcp_10_40_1_10_44818_10_40_1_100_50001():
    """TCP 10.40.1.100:50001 <-> 10.40.1.10:44818, 42 packets"""
    return [
        rec(1778361725, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002800010000400664120a2801640a28010ac351af12000003e8000013885002"
            "ffff0f510000"
        )),
        rec(1778361725, 1000, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002800010000400664120a28010a0a280164af12c35100001388000003e95012"
            "ffff0f400000"
        )),
        rec(1778361725, 2000, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002800010000400664120a2801640a28010ac351af12000003e9000013895010"
            "ffff0f410000"
        )),
        rec(1778361725, 3000, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500005c00010000400663de0a2801640a28010ac351af12000003e9000013895018"
            "ffffa5040000000000000000000000000000000000000000000000000000650004000000000000000000000000000000"
            "00000000000001000000"
        )),
        rec(1778361725, 4000, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002800010000400664120a28010a0a280164af12c351000013890000041d5010"
            "ffff0f0d0000"
        )),
        rec(1778361725, 5000, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500004400010000400663f60a28010a0a280164af12c351000013890000041d5018"
            "fffff87f000065000400785634120000000000000000000000000000000001000000"
        )),
        rec(1778361725, 6000, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002800010000400664120a2801640a28010ac351af120000041d000013a55010"
            "ffff0ef10000"
        )),
        rec(1778361725, 6999, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500004000010000400663fa0a2801640a28010ac351af120000041d000013a55018"
            "ffff5e680000040000007856341200000000000000000000000000000000"
        )),
        rec(1778361725, 7999, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002800010000400664120a28010a0a280164af12c351000013a5000004355010"
            "ffff0ed90000"
        )),
        rec(1778361725, 8999, bytes.fromhex(
            "942a6fee8c836a70c5aff1f90800450000a500010000400663950a28010a0a280164af12c351000013a5000004355018"
            "ffffc633000004001a00785634120000000000000000000000000000000001000001140001002000436f6d6d756e6963"
            "6174696f6e73000063003300785634120000000000000000000000000000000001000c002d0001000002af120a28010a"
            "000000000000000001000c00590001020000bebafeca0b313735362d454e32542f4203"
        )),
        rec(1778361725, 9999, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002800010000400664120a2801640a28010ac351af1200000435000014225010"
            "ffff0e5c0000"
        )),
        rec(1778361725, 10999, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500004000010000400663fa0a2801640a28010ac351af1200000435000014225018"
            "fffffdd20000640000007856341200000000000000000000000000000000"
        )),
        rec(1778361725, 11999, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002800010000400664120a28010a0a280164af12c351000014220000044d5010"
            "ffff0e440000"
        )),
        rec(1778361725, 12999, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500004200010000400663f80a28010a0a280164af12c351000014220000044d5018"
            "fffffbb800006400020078563412000000000000000000000000000000000000"
        )),
        rec(1778361725, 13999, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002800010000400664120a2801640a28010ac351af120000044d0000143c5010"
            "ffff0e2a0000"
        )),
        rec(1778361725, 14999, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500007a00010000400663c00a2801640a28010ac351af120000044d0000143c5018"
            "ffff385c00006f003a007856341200000000000000000000000000000000000000000a00020000000000b2002a005402"
            "20062401000000000000000000000000000000000000000000000000000000000000000000000000"
        )),
        rec(1778361725, 15999, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002800010000400664120a28010a0a280164af12c3510000143c0000049f5010"
            "ffff0dd80000"
        )),
        rec(1778361725, 16999, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500005400010000400663e60a28010a0a280164af12c3510000143c0000049f5018"
            "ffff483900006f0014007856341200000000000000000000000000000000000000000a00020000000000b2000400d400"
            "0000"
        )),
        rec(1778361725, 17999, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002800010000400664120a2801640a28010ac351af120000049f000014685010"
            "ffff0dac0000"
        )),
        rec(1778361725, 18999, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500009200010000400663a80a2801640a28010ac351af120000049f000014685018"
            "ffff0b50000070001e0078563412000000000000000000000000000000000000000000000200a100040001000080b100"
            "0a0001000e0320012401300770001c0078563412000000000000000000000000000000000000000000000200a1000400"
            "01000080b10008000200010220052401"
        )),
        rec(1778361725, 19999, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002800010000400664120a28010a0a280164af12c35100001468000005095010"
            "ffff0d420000"
        )),
        rec(1778361725, 20998, bytes.fromhex(
            "942a6fee8c836a70c5aff1f90800450000d400010000400663660a2801640a28010ac351af1200000509000014685018"
            "ffff9381000070001e0078563412000000000000000000000000000000000000000000000200a100040001000080b100"
            "0a0003004c02206b240101007000240078563412000000000000000000000000000000000000000000000200a1000400"
            "01000080b100100004004d02206b2401c400010000000000700022007856341200000000000000000000000000000000"
            "0000000000000200a100040001000080b1000e0005005202206b2401010000000000"
        )),
        rec(1778361725, 21998, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002800010000400664120a28010a0a280164af12c35100001468000005b55010"
            "ffff0c960000"
        )),
        rec(1778361725, 22998, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500005e00010000400663dc0a2801640a28010ac351af12000005b5000014685018"
            "ffff1a68000070001e0078563412000000000000000000000000000000000000000000000200a100040001000080b100"
            "0a0006000a02200224010000"
        )),
        rec(1778361725, 23998, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002800010000400664120a28010a0a280164af12c35100001468000005eb5010"
            "ffff0c600000"
        )),
        rec(1778361725, 24998, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500006000010000400663da0a2801640a28010ac351af12000005eb000014685018"
            "ffffa22e00007000200078563412000000000000000000000000000000000000000000000200a100040001000080b100"
            "0c000700100320f52401300d3c00"
        )),
        rec(1778361725, 25998, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002800010000400664120a28010a0a280164af12c35100001468000006235010"
            "ffff0c280000"
        )),
        rec(1778361725, 26998, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500013600010000400663040a2801640a28010ac351af1200000623000014685018"
            "ffff3816000070001e0078563412000000000000000000000000000000000000000000000200a100040001000080b100"
            "0a0008000e0320f62401300170001e0078563412000000000000000000000000000000000000000000000200a1000400"
            "01000080b1000a0009000e0320072401300170001e007856341200000000000000000000000000000000000000000000"
            "0200a100040001000080b1000a000a000e03200f2401300170001e007856341200000000000000000000000000000000"
            "0000000000000200a100040001000080b1000a000b000e0320372401300170001e007856341200000000000000000000"
            "0000000000000000000000000200a100040001000080b1000a000c000e03200824013001"
        )),
        rec(1778361725, 27998, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002800010000400664120a28010a0a280164af12c35100001468000007315010"
            "ffff0b1a0000"
        )),
        rec(1778361725, 28998, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500005c00010000400663de0a2801640a28010ac351af1200000731000014685018"
            "ffff1162000070001c0078563412000000000000000000000000000000000000000000000200a100040001000080b100"
            "08000d000e02208e2401"
        )),
        rec(1778361725, 29998, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002800010000400664120a28010a0a280164af12c35100001468000007655010"
            "ffff0ae60000"
        )),
        rec(1778361725, 30998, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500005a00010000400663e00a28010a0a280164af12c35100001468000007655018"
            "ffff95c0000070001a0078563412010000000000000000000000000000000000000000000200a100040001000080b100"
            "06000e00cc000400"
        )),
        rec(1778361725, 31998, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002800010000400664120a2801640a28010ac351af12000007650000149a5010"
            "ffff0ab40000"
        )),
        rec(1778361725, 32998, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500006200010000400663d80a2801640a28010ac351af12000007650000149a5018"
            "ffff6afe00006f0022007856341200000000000000000000000000000000000000000a00020000000000b20012004e02"
            "20062401000000000000000000000000"
        )),
        rec(1778361725, 33998, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002800010000400664120a28010a0a280164af12c3510000149a0000079f5010"
            "ffff0a7a0000"
        )),
        rec(1778361725, 34997, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500005400010000400663e60a28010a0a280164af12c3510000149a0000079f5018"
            "ffff4adb00006f0014007856341200000000000000000000000000000000000000000a00020000000000b2000400ce00"
            "0000"
        )),
        rec(1778361725, 35997, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002800010000400664120a2801640a28010ac351af120000079f000014c65010"
            "ffff0a4e0000"
        )),
        rec(1778361725, 36997, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500004000010000400663fa0a2801640a28010ac351af120000079f000014c65018"
            "fffff7c40000660000007856341200000000000000000000000000000000"
        )),
        rec(1778361725, 37997, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002800010000400664120a28010a0a280164af12c351000014c6000007b75010"
            "ffff0a360000"
        )),
        rec(1778361725, 38997, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002800010000400664120a2801640a28010ac351af12000007b7000014c65011"
            "ffff0a350000"
        )),
        rec(1778361725, 39997, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002800010000400664120a28010a0a280164af12c351000014c6000007b85011"
            "ffff0a340000"
        )),
        rec(1778361725, 40997, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002800010000400664120a2801640a28010ac351af12000007b8000014c75010"
            "ffff0a340000"
        )),
    ]


def legacy_177_udp_10_40_2_100_50002_10_40_2_255_44818():
    """UDP 10.40.2.100:50002 <-> 10.40.2.255:44818, 1 packet"""
    return [
        rec(1778361730, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500003400010000401161060a2802640a2802ffc352af1200201096630000000000"
            "000000000000000000000000000000000000"
        )),
    ]


def legacy_178_udp_10_40_2_10_44818_10_40_2_100_50002():
    """UDP 10.40.2.10:44818 <-> 10.40.2.100:50002, 1 packet"""
    return [
        rec(1778361730, 1000, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500006e00010000401161c10a28020a0a280264af12c352005ae27e63003a007856"
            "34120000000000000000000000000000000001000c00340001000002af120a28020a000000000000000005000e002a00"
            "01020000bebafeca1253796e7468657469632d504c432d5465737403"
        )),
    ]


def legacy_179_tcp6_fd00_abcd_10_44818_fd00_abcd_100_50004():
    """TCP fd00:abcd::100:50004 <-> fd00:abcd::10:44818, 14 packets"""
    return [
        rec(1778361735, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f986dd6000000000140640fd00abcd000000000000000000000100fd00abcd000000000000"
            "000000000010c354af12000003e8000013885002ffffd35e0000"
        )),
        rec(1778361735, 1000, bytes.fromhex(
            "942a6fee8c836a70c5aff1f986dd6000000000140640fd00abcd000000000000000000000010fd00abcd000000000000"
            "000000000100af12c35400001388000003e95012ffffd34d0000"
        )),
        rec(1778361735, 2000, bytes.fromhex(
            "942a6fee8c836a70c5aff1f986dd6000000000140640fd00abcd000000000000000000000100fd00abcd000000000000"
            "000000000010c354af12000003e9000013895010ffffd34e0000"
        )),
        rec(1778361735, 3000, bytes.fromhex(
            "942a6fee8c836a70c5aff1f986dd6000000000300640fd00abcd000000000000000000000100fd00abcd000000000000"
            "000000000010c354af12000003e9000013895018ffff692a000065000400000000000000000000000000000000000000"
            "000001000000"
        )),
        rec(1778361735, 4000, bytes.fromhex(
            "942a6fee8c836a70c5aff1f986dd6000000000140640fd00abcd000000000000000000000010fd00abcd000000000000"
            "000000000100af12c35400001389000004055010ffffd3320000"
        )),
        rec(1778361735, 5000, bytes.fromhex(
            "942a6fee8c836a70c5aff1f986dd6000000000800640fd00abcd000000000000000000000010fd00abcd000000000000"
            "000000000100af12c35400001389000004055018ffff721a000065000400785634120000000000000000000000000000"
            "00000100000063003800785634120000000000000000000000000000000001000c00320001000002af120a28040a0000"
            "00000000000031002b00070001020000bebafeca105369656d656e732d53372d53796e746803"
        )),
        rec(1778361735, 6000, bytes.fromhex(
            "942a6fee8c836a70c5aff1f986dd6000000000140640fd00abcd000000000000000000000100fd00abcd000000000000"
            "000000000010c354af1200000405000013f55010ffffd2c60000"
        )),
        rec(1778361735, 6999, bytes.fromhex(
            "942a6fee8c836a70c5aff1f986dd60000000004a0640fd00abcd000000000000000000000100fd00abcd000000000000"
            "000000000010c354af1200000405000013f55018ffffae97000070001e00785634120000000000000000000000000000"
            "00000000000000000200a100040004000080b1000a0001000e03200124013001"
        )),
        rec(1778361735, 7999, bytes.fromhex(
            "942a6fee8c836a70c5aff1f986dd6000000000140640fd00abcd000000000000000000000010fd00abcd000000000000"
            "000000000100af12c354000013f50000043b5010ffffd2900000"
        )),
        rec(1778361735, 8999, bytes.fromhex(
            "942a6fee8c836a70c5aff1f986dd60000000002c0640fd00abcd000000000000000000000100fd00abcd000000000000"
            "000000000010c354af120000043b000013f55018ffffc007000066000000785634120000000000000000000000000000"
            "0000"
        )),
        rec(1778361735, 9999, bytes.fromhex(
            "942a6fee8c836a70c5aff1f986dd6000000000140640fd00abcd000000000000000000000010fd00abcd000000000000"
            "000000000100af12c354000013f5000004535010ffffd2780000"
        )),
        rec(1778361735, 10999, bytes.fromhex(
            "942a6fee8c836a70c5aff1f986dd6000000000140640fd00abcd000000000000000000000100fd00abcd000000000000"
            "000000000010c354af1200000453000013f55011ffffd2770000"
        )),
        rec(1778361735, 11999, bytes.fromhex(
            "942a6fee8c836a70c5aff1f986dd6000000000140640fd00abcd000000000000000000000010fd00abcd000000000000"
            "000000000100af12c354000013f5000004545011ffffd2760000"
        )),
        rec(1778361735, 12999, bytes.fromhex(
            "942a6fee8c836a70c5aff1f986dd6000000000140640fd00abcd000000000000000000000100fd00abcd000000000000"
            "000000000010c354af1200000454000013f65010ffffd2760000"
        )),
    ]


def legacy_180_udp6_fd00_abcd_5_10_44818_fd00_abcd_5_100_50005():
    """UDP fd00:abcd:5::100:50005 <-> fd00:abcd:5::10:44818, 3 packets"""
    return [
        rec(1778361740, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f986dd60000000005a1140fd00abcd000500000000000000000100fd00abcd000500000000"
            "000000000010c355af12005a54d563003a00000000000000000000000000000000000000000001000c00340001000002"
            "af120a28050a00000000000000000f270c000b0001020000bebafeca12556e6b6e6f776e2d56656e646f722d504c4303"
        )),
        rec(1778361740, 1000, bytes.fromhex(
            "942a6fee8c836a70c5aff1f986dd6000000000581140fd00abcd000500000000000000000100fd00abcd000500000000"
            "000000000010c355af12005808c263003800000000000000000000000000000000000000000001000c00320001000002"
            "af120a28050a000000000000000017000a000c0001020000bebafeca104f4d524f4e2d4e5831502d53796e746803"
        )),
        rec(1778361740, 2000, bytes.fromhex(
            "942a6fee8c836a70c5aff1f986dd6000000000341140fd00abcd000500000000000000000100fd00abcd000500000000"
            "000000000010c355af120034b9c76f001400efbeadde08000000000000000000000000000000000000000a0002000000"
            "0000b20004008e000800"
        )),
    ]


def legacy_193_udp_10_40_3_10_44818_10_40_3_100_50006():
    """UDP 10.40.3.100:50006 <-> 10.40.3.10:44818, 2 packets"""
    return [
        rec(1778361745, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f90800450000564203000040111dd70a2803640a28030ac356af120042bc9e6f0022000100"
            "000000000000000000000000000000000000000000000000020000000000b20012000e081107312e322e332e34002001"
            "24013007"
        )),
        rec(1778361745, 1000, bytes.fromhex(
            "942a6fee8c836a70c5aff1f90800450000564203000040111dd70a2803640a28030ac356af120042bc9e6f0022000100"
            "000000000000000000000000000000000000000000000000020000000000b20012000e081107312e322e332e34002001"
            "24013007"
        )),
    ]


def sec_modbus_read_holding():
    """Modbus TCP read of ten holding registers, with no answer captured.
    10.0.15.100:54331 -> 10.0.15.1:502"""
    return old_tcp('10.0.15.100', '10.0.15.1', 54331, 502, 1000, 2000,
                   [(True, mbap(1, 1, bytes([0x03]) + struct.pack('>HH', 0, 10)))],
                   1737752446, cmac=bytes.fromhex('001122334401'),
                   smac=bytes.fromhex('001122334402'), swap=True)

def sec_modbus_edge():
    # Modbus edge cases:
    #   S1 10.9.13.1: server exception response with malformed modbusLen == 2
    #      immediately followed by a valid frame in the same segment - the
    #      exception code was read from the next frame's transactionId byte
    #   S2 10.9.14.x: mid-stream capture whose first packet is the server
    #      (port1 == 502) - requests/responses were labeled by raw direction,
    #      recording the exception function code with the 0x80 bit set
    # (Ethernet linktype.)

    TS_START = 1700011000.0

    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff

    def eth_ip_tcp(src, dst, smac, dmac, sport, dport, seq, ack, flags, payload=b''):
        iplen = 20 + 20 + len(payload)
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 1, 0, 64, 6, 0,
                         bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        tcp = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, 0x50, flags, 8192, 0, 0)
        pseudo = ip[12:20] + struct.pack('>BBH', 0, 6, 20 + len(payload))
        tcp = tcp[:16] + struct.pack('>H', csum(pseudo + tcp + payload)) + tcp[18:]
        return dmac + smac + b'\x08\x00' + ip + tcp + payload

    def mbap(tid, unit, pdu, mlen=None):
        if mlen is None:
            mlen = 1 + len(pdu)
        return struct.pack('>HHHB', tid, 0, mlen, unit) + pdu

    out = b''
    ts = TS_START

    # --- S1: normal direction, malformed short exception frame ---
    CLI, SRV = '10.9.13.1', '10.9.13.2'
    CMAC, SMAC = bytes.fromhex('02aa00001501'), bytes.fromhex('02aa00001502')
    pkts = []
    cseq, sseq = 0x1000, 0x2000
    pkts.append(eth_ip_tcp(CLI, SRV, CMAC, SMAC, 49700, 502, cseq, 0, 0x02)); cseq += 1
    pkts.append(eth_ip_tcp(SRV, CLI, SMAC, CMAC, 502, 49700, sseq, cseq, 0x12)); sseq += 1
    pkts.append(eth_ip_tcp(CLI, SRV, CMAC, SMAC, 49700, 502, cseq, sseq, 0x10))
    req = mbap(0x0101, 1, b'\x03\x00\x00\x00\x01')
    pkts.append(eth_ip_tcp(CLI, SRV, CMAC, SMAC, 49700, 502, cseq, sseq, 0x18, req)); cseq += len(req)
    # malformed: mlen 2 (unit+func only) with exception bit, then valid response
    bad = mbap(0x0101, 1, b'\x81', mlen=2)
    good = mbap(0x0102, 1, b'\x03\x02\x12\x34')
    pkts.append(eth_ip_tcp(SRV, CLI, SMAC, CMAC, 502, 49700, sseq, cseq, 0x18, bad + good)); sseq += len(bad + good)
    pkts.append(eth_ip_tcp(CLI, SRV, CMAC, SMAC, 49700, 502, cseq, sseq, 0x11)); cseq += 1
    pkts.append(eth_ip_tcp(SRV, CLI, SMAC, CMAC, 502, 49700, sseq, cseq, 0x11)); sseq += 1
    pkts.append(eth_ip_tcp(CLI, SRV, CMAC, SMAC, 49700, 502, cseq, sseq, 0x10))
    for p in pkts:
        sec = int(ts); usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05

    # --- S2: connection initiated from the server side (addr1 = port 502),
    #     e.g. active-open or the first captured direction being the server ---
    SRV2, CLI2 = '10.9.14.2', '10.9.14.1'
    S2MAC, C2MAC = bytes.fromhex('02aa00001602'), bytes.fromhex('02aa00001601')
    pkts = []
    sseq, cseq = 0x3000, 0x4000
    pkts.append(eth_ip_tcp(SRV2, CLI2, S2MAC, C2MAC, 502, 49701, sseq, 0, 0x02)); sseq += 1
    pkts.append(eth_ip_tcp(CLI2, SRV2, C2MAC, S2MAC, 49701, 502, cseq, sseq, 0x12)); cseq += 1
    pkts.append(eth_ip_tcp(SRV2, CLI2, S2MAC, C2MAC, 502, 49701, sseq, cseq, 0x10))
    # server exception response seen first: tid 0x0201, func 0x83, code 2
    exc = mbap(0x0201, 1, b'\x83\x02')
    pkts.append(eth_ip_tcp(SRV2, CLI2, S2MAC, C2MAC, 502, 49701, sseq, cseq, 0x18, exc)); sseq += len(exc)
    # client request: tid 0x0202, func 4
    req2 = mbap(0x0202, 1, b'\x04\x00\x10\x00\x02')
    pkts.append(eth_ip_tcp(CLI2, SRV2, C2MAC, S2MAC, 49701, 502, cseq, sseq, 0x18, req2)); cseq += len(req2)
    pkts.append(eth_ip_tcp(SRV2, CLI2, S2MAC, C2MAC, 502, 49701, sseq, cseq, 0x11)); sseq += 1
    pkts.append(eth_ip_tcp(CLI2, SRV2, C2MAC, S2MAC, 49701, 502, cseq, sseq, 0x11)); cseq += 1
    pkts.append(eth_ip_tcp(SRV2, CLI2, S2MAC, C2MAC, 502, 49701, sseq, cseq, 0x10))
    for p in pkts:
        sec = int(ts); usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05

    return out


def sec_s7comm_frameclamp():
    # Append an S7comm frame-clamp regression session to arkime_synthetic.pcap.
    # 
    # Session 10.9.5.1:49601 -> 10.9.5.2:102 (Ethernet linktype), one client
    # segment containing TWO TPKT frames:
    #   Frame 1: 8-byte DT frame whose S7 payload is ONLY the protocol-id byte 0x32
    #   Frame 2: complete S7comm Job Read-Var (rosctr=1, pduRef=1, func=0x04)


    CLI_IP = '10.9.5.1'
    SRV_IP = '10.9.5.2'
    CLI_PORT = 49601
    SRV_PORT = 102
    TS_START = 1700005000.0

    CLI_MAC = bytes.fromhex('02aa00000d01')
    SRV_MAC = bytes.fromhex('02aa00000d02')

    S7_FRAMES = bytes.fromhex('0300000802f080320300001f02f080320100000001000e00000401120a10020001000184000000')


    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff


    def eth_ip_tcp(src, dst, smac, dmac, sport, dport, seq, ack, flags, payload=b''):
        iplen = 20 + 20 + len(payload)
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 1, 0, 64, 6, 0,
                         bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        tcp = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, 0x50, flags, 8192, 0, 0)
        pseudo = ip[12:20] + struct.pack('>BBH', 0, 6, 20 + len(payload))
        tcp = tcp[:16] + struct.pack('>H', csum(pseudo + tcp + payload)) + tcp[18:]
        return dmac + smac + b'\x08\x00' + ip + tcp + payload


    def build():
        pkts = []
        cseq, sseq = 0x1000, 0x2000

        pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT,
                               cseq, 0, 0x02))                     # SYN
        cseq += 1
        pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, CLI_PORT,
                               sseq, cseq, 0x12))                  # SYN-ACK
        sseq += 1
        pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT,
                               cseq, sseq, 0x10))                  # ACK
        pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT,
                               cseq, sseq, 0x18, S7_FRAMES))       # both TPKT frames
        cseq += len(S7_FRAMES)
        pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, CLI_PORT,
                               sseq, cseq, 0x10))                  # ACK
        pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT,
                               cseq, sseq, 0x11))                  # FIN
        cseq += 1
        pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, CLI_PORT,
                               sseq, cseq, 0x11))                  # FIN
        sseq += 1
        pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT,
                               cseq, sseq, 0x10))                  # ACK

        out = b''
        ts = TS_START
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05

        return out
    return build()


# ---------------------------------------------------------------------------
# MMS (ISO 9506) and ICCP/TASE.2 over ISO-on-TCP, TCP 102
#
# The layers above COTP are all BER, so these sessions are built out of BER
# primitives rather than hex blobs. The object identifiers and the tag
# numbers are the ones icsnpp-iccp's Spicy grammar names.

def ber_len(n):
    if n < 0x80:
        return bytes([n])
    out = b''
    while n:
        out = bytes([n & 0xff]) + out
        n >>= 8
    return bytes([0x80 | len(out)]) + out


def tlv(identifier, content):
    return bytes([identifier]) + ber_len(len(content)) + content


def univ(tagNum, content, constructed=False):
    return tlv((0x20 if constructed else 0x00) | tagNum, content)


def app(tagNum, content, constructed=True):
    return tlv(0x40 | (0x20 if constructed else 0x00) | tagNum, content)


def ctx(tagNum, content, constructed=True):
    return tlv(0x80 | (0x20 if constructed else 0x00) | tagNum, content)


def oid(dotted):
    parts = [int(x) for x in dotted.split('.')]
    body = bytes([parts[0] * 40 + parts[1]])
    for part in parts[2:]:
        chunk = bytes([part & 0x7f])
        part >>= 7
        while part:
            chunk = bytes([0x80 | (part & 0x7f)]) + chunk
            part >>= 7
        body += chunk
    return univ(6, body)


def oid_body(dotted):
    """The OID contents without the tag, for the IMPLICIT transfer syntax."""
    return oid(dotted)[2:]


OID_ACSE = oid('2.2.1.0.1')
OID_BER = oid('2.1.1')
OID_MMS_ABSTRACT = oid('1.0.9506.2.1')
OID_MMS_CONTEXT = oid('1.0.9506.2.3')

# Presentation context identifiers the connect negotiates, 1 for ACSE and 3
# for MMS, which is what real IEC 61850 clients ask for
PCTX_ACSE = 1
PCTX_MMS = 3

# An IEC 61850 logical device and two of its objects
MMS_DOMAIN = 'AA1D1Q01A1LD0'
MMS_ITEM = 'MMXU1$MX$TotW$mag$f'
MMS_RCB = 'LLN0$BR$brcbRCB01'

# IEC 60870-6-503 names this object, and it is the only thing that tells
# ICCP/TASE.2 apart from plain IEC 61850 MMS. There is no dot in it: an MMS
# Identifier only holds A-Z a-z 0-9 $ and _, so the dotted spelling of the
# standard's title could never travel as one. Malcolm's ICCP.pcap sends this.
TASE2_VERSION = 'TASE2_Version'

# Names that only ever travel inside the PDU split across TSDU fragments, so
# finding them is what says the fragments were joined back up
FRAG_DOMAIN = 'FRAGLD0'
FRAG_ITEM = 'FRAG$MX$Val'

# Other standardised TASE.2 objects seen in that same capture
TASE2_BILATERAL = 'Bilateral_Table_ID'
TASE2_TRANSFER_SET = 'Transfer_Set_Name'


def ident(name):
    """An MMS Identifier, carried as a VisibleString."""
    return univ(26, name.encode())


def object_name_domain(domainId, itemId):
    """ObjectName domain-specific, [1] IMPLICIT SEQUENCE of two Identifiers."""
    return ctx(1, ident(domainId) + ident(itemId))


def object_name_vmd(itemId):
    """ObjectName vmd-specific, [0] IMPLICIT Identifier."""
    return ctx(0, itemId.encode(), constructed=False)


def pdv(contextId, pduBytes):
    """Presentation fully-encoded-data carrying one PDV list entry."""
    inner = univ(2, bytes([contextId])) + ctx(0, pduBytes)
    return app(1, univ(16, inner, constructed=True))


def spdu_len(n):
    """ISO 8327 length indicator, one octet or 255 then a two octet length."""
    if n < 255:
        return bytes([n])
    return bytes([255]) + struct.pack('>H', n)


def session_data(presentation):
    """ISO 8327 DATA TRANSFER. Real traffic sends the pair 01 00 01 00, a
    GIVE TOKENS with no parameters and a DATA TRANSFER with none either."""
    return bytes([0x01, 0x00, 0x01, 0x00]) + presentation


def session_connect(spduType, presentation):
    """ISO 8327 CONNECT or ACCEPT. The Connect/Accept Item parameter group
    comes before the user data, so finding the user data means stepping over
    a group rather than reading the first parameter."""
    connectAccept = bytes([19, 1, 0x01])      # protocol options, normal
    params = bytes([1, len(connectAccept)]) + connectAccept
    params += bytes([193]) + spdu_len(len(presentation)) + presentation
    return bytes([spduType]) + spdu_len(len(params)) + params


def acse_user_info(mmsPdu):
    """ACSE user-information, [30] IMPLICIT SEQUENCE OF EXTERNAL."""
    external = univ(8, OID_BER + univ(2, bytes([PCTX_MMS])) + ctx(0, mmsPdu),
                    constructed=True)
    return ctx(30, external)


def acse_aarq(mmsPdu):
    return app(0, ctx(1, OID_MMS_CONTEXT) + acse_user_info(mmsPdu))


def acse_aare(mmsPdu):
    result = ctx(2, univ(2, bytes([0])))
    diagnostic = ctx(3, ctx(1, univ(2, bytes([0]))))
    return app(1, ctx(1, OID_MMS_CONTEXT) + result + diagnostic + acse_user_info(mmsPdu))


def mode_selector():
    """ISO 8823 Mode-selector, a SET holding mode-value [0], 1 for normal."""
    return ctx(0, ctx(0, bytes([0x01]), constructed=False))


def presentation_cp(acseApdu):
    """ISO 8823 CP, the connect presentation PDU, naming the ACSE and MMS
    abstract syntaxes and carrying the AARQ as user data."""
    defs = univ(16, univ(2, bytes([PCTX_ACSE])) + OID_ACSE +
                univ(16, OID_BER, constructed=True), constructed=True)
    defs += univ(16, univ(2, bytes([PCTX_MMS])) + OID_MMS_ABSTRACT +
                 univ(16, OID_BER, constructed=True), constructed=True)
    normal = ctx(4, defs) + pdv(PCTX_ACSE, acseApdu)
    return univ(17, mode_selector() + ctx(2, normal), constructed=True)


def presentation_cpa(acseApdu):
    """ISO 8823 CPA, the accept, which answers with a context result list."""
    results = univ(16, ctx(0, bytes([0x00]), constructed=False) +
                   ctx(1, oid_body('2.1.1'), constructed=False), constructed=True)
    results += univ(16, ctx(0, bytes([0x00]), constructed=False) +
                    ctx(1, oid_body('2.1.1'), constructed=False), constructed=True)
    normal = ctx(5, results) + pdv(PCTX_ACSE, acseApdu)
    return univ(17, mode_selector() + ctx(2, normal), constructed=True)


def mms_initiate(tagNum):
    """initiate-request [8] or initiate-response [9]."""
    detail = (ctx(0, bytes([0x01]), constructed=False) +
              ctx(1, bytes([0x03, 0x5f, 0x1a]), constructed=False) +
              ctx(2, bytes([0x0d, 0xf1, 0x80]), constructed=False))
    return ctx(tagNum,
               ctx(0, bytes([0x00, 0x7d, 0x00]), constructed=False) +
               ctx(1, bytes([0x05]), constructed=False) +
               ctx(2, bytes([0x05]), constructed=False) +
               ctx(3, bytes([0x0a]), constructed=False) +
               ctx(4, detail))


def mms_read_request(invokeId, objectName):
    """confirmed-request [0] carrying read [4] of one named variable.

    Read-Request tags the variableAccessSpecification [1], and since that is a
    CHOICE the tag is explicit, so [1] wraps the listOfVariable [0]."""
    oneVar = univ(16, ctx(0, objectName), constructed=True)
    accessSpec = ctx(1, ctx(0, oneVar))
    return ctx(0, univ(2, bytes([invokeId])) + ctx(4, accessSpec))


def mms_read_response(invokeId, value):
    """confirmed-response [1] carrying read [4] with one access result."""
    results = ctx(1, ctx(5, bytes([value]), constructed=False))
    return ctx(1, univ(2, bytes([invokeId])) + ctx(4, results))


def mms_information_report():
    """unconfirmed [3] carrying informationReport [0] for a report block.

    Here the variableAccessSpecification is untagged, so its own CHOICE tag
    shows, and listOfAccessResult is [0] IMPLICIT rather than a SEQUENCE."""
    body = ctx(1, object_name_domain(MMS_DOMAIN, MMS_RCB))
    body += ctx(0, ctx(5, bytes([0x01]), constructed=False))
    return ctx(3, ctx(0, body))


def cotp_dt(payload):
    """TPKT around a class 0 COTP DT Data frame that ends the TSDU."""
    return tpkt(bytes([0x02, 0xf0, 0x80]) + payload)


def cotp_dt_fragment(payload):
    """A class 0 COTP DT Data frame that does NOT end the TSDU. The parser
    joins these up with the frames after them until one does end it."""
    return tpkt(bytes([0x02, 0xf0, 0x00]) + payload)


def cotp_cr_cc(ref, classOption=0x00):
    """A COTP CR and the CC that answers it, with TSAPs so the session is
    kept as COTP whatever rides on it."""
    tail = bytes([classOption, 0xc0, 0x01, 0x0a, 0xc1, 0x02, 0x00, 0x01, 0xc2, 0x02, 0x00, 0x01])
    cr = tpkt(bytes([0x11, 0xe0, 0x00, 0x00, 0x00, ref]) + tail)
    cc = tpkt(bytes([0x11, 0xd0, 0x00, ref, 0x00, ref + 1]) + tail)
    return cr, cc


def iso_on_tcp_session(cli, srv, cmac, smac, cport, frames, start, step=0.05, ack=False, mss=None):
    """Handshake, each frame in its own segment, then a clean close. frames is
    a list of (payload, fromClient) pairs. With ack the far end acks every
    data segment, which a long run of segments one way needs to be delivered.
    With mss a frame longer than that goes out over several segments."""
    pkts = []
    cseq, sseq = 0x9000, 0xa000

    pkts.append(tcp(cli, srv, cmac, smac, cport, 102, cseq, 0, 0x02))
    cseq += 1
    pkts.append(tcp(srv, cli, smac, cmac, 102, cport, sseq, cseq, 0x12))
    sseq += 1
    pkts.append(tcp(cli, srv, cmac, smac, cport, 102, cseq, sseq, 0x10))

    for frame, fromClient in frames:
        size = mss if mss else max(len(frame), 1)
        for off in range(0, max(len(frame), 1), size):
            payload = frame[off:off + size]
            if fromClient:
                pkts.append(tcp(cli, srv, cmac, smac, cport, 102, cseq, sseq, 0x18, payload))
                cseq += len(payload)
                if ack:
                    pkts.append(tcp(srv, cli, smac, cmac, 102, cport, sseq, cseq, 0x10))
            else:
                pkts.append(tcp(srv, cli, smac, cmac, 102, cport, sseq, cseq, 0x18, payload))
                sseq += len(payload)
                if ack:
                    pkts.append(tcp(cli, srv, cmac, smac, cport, 102, cseq, sseq, 0x10))

    pkts.append(tcp(cli, srv, cmac, smac, cport, 102, cseq, sseq, 0x11))
    return records(pkts, start, step)


def sec_mms_61850():
    # Session 10.0.0.10:50030 -> 10.0.0.11:102
    # A full IEC 61850 MMS association: COTP CR/CC, then the ISO session
    # CONNECT/ACCEPT carrying ACSE AARQ/AARE with the MMS initiate inside,
    # a read of a domain specific variable and its response, and an
    # unconfirmed information report. Must come out as protocols==mms with
    # no iccp, mms.domain AA1D1Q01A1LD0 and both item names.
    CLI, SRV = '10.0.0.10', '10.0.0.11'
    CMAC = bytes.fromhex('02ce00000a01')
    SMAC = bytes.fromhex('02ce00000a02')

    cr, cc = cotp_cr_cc(0x01)

    connect = cotp_dt(session_connect(13, presentation_cp(acse_aarq(mms_initiate(8)))))
    accept = cotp_dt(session_connect(14, presentation_cpa(acse_aare(mms_initiate(9)))))
    read = cotp_dt(session_data(pdv(PCTX_MMS,
                                    mms_read_request(1, object_name_domain(MMS_DOMAIN, MMS_ITEM)))))
    readResp = cotp_dt(session_data(pdv(PCTX_MMS, mms_read_response(1, 0x2a))))
    report = cotp_dt(session_data(pdv(PCTX_MMS, mms_information_report())))

    frames = [(cr, True), (cc, False), (connect, True), (accept, False),
              (read, True), (readResp, False), (report, False)]

    return iso_on_tcp_session(CLI, SRV, CMAC, SMAC, 50030, frames, TS_START + 150)


def sec_iccp_tase2():
    # Session 10.0.0.12:50031 -> 10.0.0.13:102
    # ICCP/TASE.2, which looks exactly like MMS until a PDU names the
    # standardised TASE2_Version object. Must come out as protocols==iccp
    # as well as mms, with that name in mms.item.
    CLI, SRV = '10.0.0.12', '10.0.0.13'
    CMAC = bytes.fromhex('02ce00000c01')
    SMAC = bytes.fromhex('02ce00000c02')

    cr, cc = cotp_cr_cc(0x03)

    connect = cotp_dt(session_connect(13, presentation_cp(acse_aarq(mms_initiate(8)))))
    accept = cotp_dt(session_connect(14, presentation_cpa(acse_aare(mms_initiate(9)))))
    read = cotp_dt(session_data(pdv(PCTX_MMS,
                                    mms_read_request(7, object_name_vmd(TASE2_VERSION)))))
    readResp = cotp_dt(session_data(pdv(PCTX_MMS, mms_read_response(7, 0x02))))
    bilateral = cotp_dt(session_data(pdv(PCTX_MMS,
                                         mms_read_request(8, object_name_vmd(TASE2_BILATERAL)))))
    transferSet = cotp_dt(session_data(pdv(PCTX_MMS,
                                           mms_read_request(9, object_name_domain('ICCP_TS', TASE2_TRANSFER_SET)))))

    frames = [(cr, True), (cc, False), (connect, True), (accept, False),
              (read, True), (readResp, False), (bilateral, True), (transferSet, True)]

    return iso_on_tcp_session(CLI, SRV, CMAC, SMAC, 50031, frames, TS_START + 160)


def sec_mms_walk_edges():
    # Session 10.0.0.18:50034 -> 10.0.0.19:102
    # Data frames the BER walk has to survive: a session length that runs past
    # the frame, a presentation length that does the same, a BER indefinite
    # length, a high tag number that never ends, a PDU tag whose form is wrong
    # (context primitive 0 is not confirmed-request, which is constructed),
    # and one that is a perfectly well formed confirmed-request whose body is
    # nested deeper than the walk goes. That last one is real MMS and is meant
    # to be recognised, so this session comes out as mms with its PDU type,
    # service and invoke id but no object names at all, while the five bad
    # ones contribute nothing.
    CLI, SRV = '10.0.0.18', '10.0.0.19'
    CMAC = bytes.fromhex('02ce00001201')
    SMAC = bytes.fromhex('02ce00001202')

    cr, cc = cotp_cr_cc(0x05)

    # DATA TRANSFER whose parameter length indicator covers more than is there
    runoff = cotp_dt(bytes([0x01, 0x40, 0x01, 0x00, 0x61, 0x02, 0x30, 0x00]))

    # fully-encoded-data claiming 0x7f bytes of content in a frame with 4
    longPres = cotp_dt(bytes([0x01, 0x00, 0x01, 0x00]) + bytes([0x61, 0x7f, 0x30, 0x02]))

    # BER indefinite length, which this parser refuses rather than hunting for
    # the end of contents octets
    indefinite = cotp_dt(session_data(bytes([0x61, 0x80, 0x30, 0x00, 0x00, 0x00])))

    # High tag number form with the continuation bit set on every octet
    runawayTag = cotp_dt(session_data(bytes([0x7f, 0xff, 0xff, 0xff, 0xff, 0x04, 0x00])))

    # A chain of constructed context 0 values deeper than the walk will go
    deep = bytes([0x1a, 0x02, 0x41, 0x42])
    for _ in range(12):
        deep = bytes([0xa0, len(deep)]) + deep
    nested = cotp_dt(session_data(pdv(PCTX_MMS, ctx(0, univ(2, bytes([1])) + ctx(4, deep)))))

    # Context primitive 0 is not an MMS PDU: confirmed-request is constructed
    wrongForm = cotp_dt(session_data(pdv(PCTX_MMS, bytes([0x80, 0x03, 0x02, 0x01, 0x01]))))

    frames = [(cr, True), (cc, False), (runoff, True), (longPres, False),
              (indefinite, True), (runawayTag, False), (nested, True),
              (wrongForm, False)]

    return iso_on_tcp_session(CLI, SRV, CMAC, SMAC, 50034, frames, TS_START + 190)


def sec_mms_tsdu_fragments():
    # Session 10.0.0.20:50035 -> 10.0.0.21:102
    # One read request whose session PDU is split over three COTP DT frames,
    # only the last of which ends the TSDU, then a whole response, then a
    # fragment that never completes. Real ICCP sends these constantly: 2309 of
    # the 7745 COTP frames in Malcolm's ICCP.pcap carry no whole PDU of their
    # own. The three have to be joined back up, which the distinct domain and
    # item names below are what prove, since they only exist inside the PDU
    # that was split. The dangling fragment must not hold anything up.
    CLI, SRV = '10.0.0.20', '10.0.0.21'
    CMAC = bytes.fromhex('02ce00001401')
    SMAC = bytes.fromhex('02ce00001402')

    cr, cc = cotp_cr_cc(0x07)

    whole = session_data(pdv(PCTX_MMS,
                             mms_read_request(21, object_name_domain(FRAG_DOMAIN, FRAG_ITEM))))
    frags = [cotp_dt_fragment(whole[:10]),
             cotp_dt_fragment(whole[10:22]),
             cotp_dt(whole[22:])]

    good = cotp_dt(session_data(pdv(PCTX_MMS, mms_read_response(21, 0x55))))
    dangling = cotp_dt_fragment(whole[:10])

    frames = [(cr, True), (cc, False)]
    frames += [(f, True) for f in frags]
    frames.append((good, False))
    frames.append((dangling, True))

    return iso_on_tcp_session(CLI, SRV, CMAC, SMAC, 50035, frames, TS_START + 200)


# ---------------------------------------------------------------------------
# HART-IP, TCP and UDP 5094

def hartip(msgType, msgId, status, txid, body=b'', version=1):
    """version(1) type(1) id(1) status(1) transactionId(2) length(2), and the
    length counts the header."""
    return bytes([version, msgType, msgId, status]) + struct.pack('>HH', txid, 8 + len(body)) + body


# Session Initiate body: host type then the inactivity close timer
HARTIP_INIT_PRIMARY = bytes([1]) + struct.pack('>I', 90000)


def sec_hartip_udp():
    # Session 10.0.0.14:50032 -> 10.0.0.15:5094
    # Session initiate as a primary host, keep alives, and a publish. The
    # last datagram holds two messages back to back, which is what the
    # parser's loop over one datagram is for.
    CLI, SRV = '10.0.0.14', '10.0.0.15'
    CMAC = bytes.fromhex('02ce00000e01')
    SMAC = bytes.fromhex('02ce00000e02')
    CP, SP = 50032, 5094

    pkts = [
        udp(CLI, SRV, CMAC, SMAC, CP, SP, hartip(0, 0, 0, 1, HARTIP_INIT_PRIMARY)),
        udp(SRV, CLI, SMAC, CMAC, SP, CP, hartip(1, 0, 0, 1, HARTIP_INIT_PRIMARY)),
        udp(CLI, SRV, CMAC, SMAC, CP, SP, hartip(0, 2, 0, 2)),
        udp(SRV, CLI, SMAC, CMAC, SP, CP, hartip(1, 2, 0, 2)),
        udp(SRV, CLI, SMAC, CMAC, SP, CP,
            hartip(2, 3, 0, 3, bytes.fromhex('82801e0000')) +
            hartip(2, 3, 0, 4, bytes.fromhex('82801e0001'))),
    ]

    return records(pkts, TS_START + 170)


def sec_hartip_tcp():
    # Session 10.0.0.16:50033 -> 10.0.0.17:5094
    # The same framing over TCP, where the length in the header is what the
    # parser reassembles on. Two keep alives share one segment and the server
    # answers with a NAK whose one byte body is the reason.
    CLI, SRV = '10.0.0.16', '10.0.0.17'
    CMAC = bytes.fromhex('02ce00001001')
    SMAC = bytes.fromhex('02ce00001002')
    CP, SP = 50033, 5094

    # Message ids 4 (direct PDU) and 5 (read audit log) are in Malcolm's
    # HARTIP.pcap and in icsnpp-hart-ip's grammar, but not in Wireshark's
    # table. Refusing one used to unregister the parser, which cost every
    # later message: one connection of 2588 messages lost 175 of its 176
    # session records to a single id 5. Id 7 is in nobody's table at all, which
    # is what keeps that regression honest now 4 and 5 have names: it has to
    # record as a number with no name, and the keep alives after it are what
    # say the session kept being parsed. The status codes here are three of
    # the named ones, including the insecure session warning.
    frames = [
        (hartip(0, 0, 0, 10, HARTIP_INIT_PRIMARY), True),
        (hartip(1, 0, 30, 10, HARTIP_INIT_PRIMARY), False),
        (hartip(0, 4, 0, 11, bytes.fromhex('82801e0000')), True),
        (hartip(1, 4, 0, 11, bytes.fromhex('82801e0001')), False),
        (hartip(0, 5, 0, 12, bytes([0x00, 0x80])), True),
        (hartip(1, 5, 8, 12, bytes(8)), False),
        (hartip(0, 7, 0, 13, bytes([0x01])), True),
        (hartip(0, 2, 0, 14) + hartip(0, 2, 0, 15), True),
        (hartip(15, 0, 2, 16, bytes([2])), False),
    ]

    pkts = []
    cseq, sseq = 0xb000, 0xc000

    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, 0, 0x02))
    cseq += 1
    pkts.append(tcp(SRV, CLI, SMAC, CMAC, SP, CP, sseq, cseq, 0x12))
    sseq += 1
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x10))

    for payload, fromClient in frames:
        if fromClient:
            pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x18, payload))
            cseq += len(payload)
        else:
            pkts.append(tcp(SRV, CLI, SMAC, CMAC, SP, CP, sseq, cseq, 0x18, payload))
            sseq += len(payload)

    pkts.append(tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, 0x11))

    return records(pkts, TS_START + 180)


# ---------------------------------------------------------------------------
# COTP TSDU reassembly edges and the MMS fields that ride on them

def sec_cotp_tsdu_too_long():
    # Session 10.0.0.22:50036 -> 10.0.0.23:102
    # A TSDU longer than the 65535 bytes the join buffer holds: 48 fragments
    # of 1400 bytes, then two more that between them are a well formed MMS
    # read naming TAILLD0, the second of which ends the TSDU. The buffer gives
    # up part way and tags the session cotp:tsdu-too-long, and those last two
    # are the tail of the TSDU that was dropped, not the start of a new one,
    # so TAILLD0 must not show up. The whole read of AFTERLD0 that follows is
    # a new TSDU and must.
    #
    # The other way, a read response split over two fragments is ended by a DT
    # frame with the end of TSDU bit and no payload at all. That empty frame
    # still has to hand over the two before it, which invoke id 33 says it did.
    CLI, SRV = '10.0.0.22', '10.0.0.23'
    CMAC = bytes.fromhex('02ce00001601')
    SMAC = bytes.fromhex('02ce00001602')

    cr, cc = cotp_cr_cc(0x09)
    frames = [(cr, True), (cc, False)]

    frames += [(cotp_dt_fragment(bytes([0x5a]) * 1400), True) for _ in range(48)]

    tail = session_data(pdv(PCTX_MMS, mms_read_request(31, object_name_domain('TAILLD0', 'TAIL$MX$Val'))))
    frames.append((cotp_dt_fragment(tail[:20]), True))
    frames.append((cotp_dt(tail[20:]), True))

    after = session_data(pdv(PCTX_MMS, mms_read_request(32, object_name_domain('AFTERLD0', 'AFTER$MX$Val'))))
    frames.append((cotp_dt(after), True))

    resp = session_data(pdv(PCTX_MMS, mms_read_response(33, 0x11)))
    frames.append((cotp_dt_fragment(resp[:12]), False))
    frames.append((cotp_dt_fragment(resp[12:]), False))
    frames.append((cotp_dt(b''), False))

    return iso_on_tcp_session(CLI, SRV, CMAC, SMAC, 50036, frames, TS_START + 220, step=0.01, ack=True)


def cotp_dt_class2(payload, last=True, nr=0):
    """A class 2 COTP DT Data frame. Classes 2 to 4 carry the two octet
    DST-REF between the TPDU code and the TPDU-NR octet whose top bit ends
    the TSDU, so that bit is not in the first header octet as it is in
    classes 0 and 1. The DST-REF here is 0x0001, whose top bit is clear."""
    return tpkt(bytes([0x04, 0xf0, 0x00, 0x01, (0x80 if last else 0x00) | nr]) + payload)


def sec_cotp_class2():
    # Session 10.0.0.24:50037 -> 10.0.0.25:102
    # MMS over a class 2 COTP connection. One read arrives whole in a single
    # DT frame and one is split over two, and both have to be parsed: reading
    # the end of TSDU bit out of the DST-REF made every frame look like a
    # fragment, so nothing on a connection like this was ever handed on.
    CLI, SRV = '10.0.0.24', '10.0.0.25'
    CMAC = bytes.fromhex('02ce00001801')
    SMAC = bytes.fromhex('02ce00001802')

    cr, cc = cotp_cr_cc(0x0b, classOption=0x20)

    whole = session_data(pdv(PCTX_MMS, mms_read_request(34, object_name_domain('CLASS2LD0', 'C2$MX$Val'))))
    split = session_data(pdv(PCTX_MMS, mms_read_request(35, object_name_domain('C2FRAGLD0', 'C2F$MX$Val'))))

    frames = [(cr, True), (cc, False),
              (cotp_dt_class2(whole, nr=0), True),
              (cotp_dt_class2(split[:15], last=False, nr=1), True),
              (cotp_dt_class2(split[15:], nr=2), True)]

    return iso_on_tcp_session(CLI, SRV, CMAC, SMAC, 50037, frames, TS_START + 230)


def sec_mms_direct():
    # Session 10.0.0.26:50038 -> 10.0.0.27:102
    # MMS straight on COTP, with no ISO session or presentation layer, which
    # is how a whole association in Malcolm's ICCP.pcap runs. It also carries
    # the three things the walk of a service body can't find for itself:
    #   - a getNameList scoped to one domain, which names it as a context
    #     primitive 1 inside objectScope and has to come out as mms.domain
    #   - a confirmed-error, whose invoke id is [0] IMPLICIT rather than the
    #     plain INTEGER a request and a response start with
    #   - an invoke id with the top bit set, which BER gives five octets
    CLI, SRV = '10.0.0.26', '10.0.0.27'
    CMAC = bytes.fromhex('02ce00001a01')
    SMAC = bytes.fromhex('02ce00001a02')

    cr, cc = cotp_cr_cc(0x0d)

    objectClass = ctx(0, ctx(0, bytes([0x00]), constructed=False))
    objectScope = ctx(1, ctx(1, b'SCOPELD0', constructed=False))
    getNameList = ctx(0, univ(2, bytes([40])) + ctx(1, objectClass + objectScope))

    serviceError = ctx(2, ctx(0, ctx(7, bytes([0x02]), constructed=False)))
    confirmedError = ctx(2, ctx(0, bytes([41]), constructed=False) + serviceError)

    bigInvoke = ctx(0, univ(2, bytes([0x00, 0x80, 0x00, 0x00, 0x01])) +
                    ctx(4, ctx(1, ctx(0, univ(16, ctx(0, object_name_vmd('BigInvoke')), constructed=True)))))

    frames = [(cr, True), (cc, False),
              (cotp_dt(mms_initiate(8)), True),
              (cotp_dt(mms_initiate(9)), False),
              (cotp_dt(getNameList), True),
              (cotp_dt(confirmedError), False),
              (cotp_dt(bigInvoke), True)]

    return iso_on_tcp_session(CLI, SRV, CMAC, SMAC, 50038, frames, TS_START + 240)


def sec_mms_direct_not_whole():
    # Session 10.0.0.28:50039 -> 10.0.0.29:102
    # TSDUs that start with an MMS PDU tag and a length that fits, but which
    # the PDU does not fill. That is all a TSDU picked up part way through has
    # to look like to be taken for MMS, so with no session or presentation
    # layer to vouch for the bytes this must stay cotp and nothing more.
    CLI, SRV = '10.0.0.28', '10.0.0.29'
    CMAC = bytes.fromhex('02ce00001c01')
    SMAC = bytes.fromhex('02ce00001c02')

    cr, cc = cotp_cr_cc(0x0f)

    request = ctx(0, univ(2, bytes([50])) + ctx(4, ctx(1, ctx(0, univ(16, ctx(0, object_name_vmd('NotWhole')), constructed=True)))))
    response = ctx(1, univ(2, bytes([50])) + ctx(4, ctx(1, ctx(5, bytes([0x07]), constructed=False))))

    frames = [(cr, True), (cc, False),
              (cotp_dt(request + bytes([0xde, 0xad, 0xbe, 0xef])), True),
              (cotp_dt(response + bytes(9)), False)]

    return iso_on_tcp_session(CLI, SRV, CMAC, SMAC, 50039, frames, TS_START + 250)


def sec_hartip_v2():
    # Session 10.0.0.30:50040 -> 10.0.0.31:5094
    # A session initiate and its answer with version 2 in the header, from a
    # secondary host. Version 1 was the only one accepted, which left a
    # session like this unclaimed.
    CLI, SRV = '10.0.0.30', '10.0.0.31'
    CMAC = bytes.fromhex('02ce00001e01')
    SMAC = bytes.fromhex('02ce00001e02')
    CP, SP = 50040, 5094

    initSecondary = bytes([0]) + struct.pack('>I', 60000)

    pkts = [
        udp(CLI, SRV, CMAC, SMAC, CP, SP, hartip(0, 0, 0, 1, initSecondary, version=2)),
        udp(SRV, CLI, SMAC, CMAC, SP, CP, hartip(1, 0, 0, 1, initSecondary, version=2)),
    ]

    return records(pkts, TS_START + 260)


def sec_osi_not_mms():
    # Session 10.0.0.32:50041 -> 10.0.0.33:102
    # Port 102 is the ISO transport port, not the MMS port. This connect
    # negotiates three presentation contexts: 1 for ACSE, 3 for the X.500
    # directory access syntax and 5 for MMS. A ROSE invoke and its result then
    # travel in context 3, and their tags, context constructed 1 and 2, are
    # the same ones MMS uses for confirmed-response and confirmed-error. They
    # must not be read as MMS: no confirmed-response, no confirmed-error and
    # no invoke id 77. The read in context 5 is MMS and must be, which makes
    # the session mms with one confirmed-request and nothing else.
    CLI, SRV = '10.0.0.32', '10.0.0.33'
    CMAC = bytes.fromhex('02ce00002001')
    SMAC = bytes.fromhex('02ce00002002')
    PCTX_DAP, PCTX_MMS5 = 3, 5

    cr, cc = cotp_cr_cc(0x11)

    def context(ident, abstractSyntax):
        return univ(16, univ(2, bytes([ident])) + abstractSyntax +
                    univ(16, OID_BER, constructed=True), constructed=True)

    defs = (context(PCTX_ACSE, OID_ACSE) + context(PCTX_DAP, oid('2.5.9.1')) +
            context(PCTX_MMS5, OID_MMS_ABSTRACT))

    # The bind argument is a SET, as a directory bind is
    bind = univ(8, OID_BER + univ(2, bytes([PCTX_DAP])) + ctx(0, univ(17, b'', constructed=True)),
                constructed=True)
    aarq = app(0, ctx(1, oid('2.5.3.1')) + ctx(30, bind))
    cp = univ(17, mode_selector() + ctx(2, ctx(4, defs) + pdv(PCTX_ACSE, aarq)), constructed=True)

    roseInvoke = ctx(1, univ(2, bytes([77])) + univ(2, bytes([3])) + univ(17, b'', constructed=True))
    roseResult = ctx(2, univ(2, bytes([77])) +
                     univ(16, univ(2, bytes([3])) + univ(17, b'', constructed=True), constructed=True))
    read = mms_read_request(51, object_name_domain('PCTX5LD0', 'P5$MX$Val'))

    frames = [(cr, True), (cc, False),
              (cotp_dt(session_connect(13, cp)), True),
              (cotp_dt(session_data(pdv(PCTX_DAP, roseInvoke))), True),
              (cotp_dt(session_data(pdv(PCTX_DAP, roseResult))), False),
              (cotp_dt(session_data(pdv(PCTX_MMS5, read))), True)]

    return iso_on_tcp_session(CLI, SRV, CMAC, SMAC, 50041, frames, TS_START + 270)


def sec_cotp_big_tpkt():
    # Session 10.0.0.34:50042 -> 10.0.0.35:102
    # One read of 300 variables, which makes a single TPKT frame of more than
    # 9000 bytes spread over seven TCP segments. A frame past 8192 bytes used
    # to unregister the parser on the spot, taking every later frame with it
    # and leaving no tag to say so. Both this read and the small one behind
    # it have to be parsed. Only the first 16 names of a PDU are kept.
    CLI, SRV = '10.0.0.34', '10.0.0.35'
    CMAC = bytes.fromhex('02ce00002201')
    SMAC = bytes.fromhex('02ce00002202')

    cr, cc = cotp_cr_cc(0x13)

    variables = b''.join(
        univ(16, ctx(0, object_name_domain('BIGLD0', 'Big%03d$MX$Val' % i)), constructed=True)
        for i in range(300))
    big = cotp_dt(session_data(pdv(PCTX_MMS, ctx(0, univ(2, bytes([52])) + ctx(4, ctx(1, ctx(0, variables)))))))
    assert len(big) > 8192

    after = cotp_dt(session_data(pdv(PCTX_MMS,
                                     mms_read_request(53, object_name_domain('AFTERBIGLD0', 'AB$MX$Val')))))

    frames = [(cr, True), (cc, False), (big, True), (after, True)]

    return iso_on_tcp_session(CLI, SRV, CMAC, SMAC, 50042, frames, TS_START + 280, ack=True, mss=1400)


def sec_parser_resync():
    # A bad message after good ones is skipped by its length, the parser stays
    # (Ethernet linktype):
    #   1. 10.0.0.36:50043 -> 10.0.0.37:502 Modbus read, then a frame whose protocol id
    #      is 1, then a write single register (6). Expect function codes 3 and 6 and the
    #      tag modbus:bad-header
    #   2. 10.0.0.38:50044 -> 10.0.0.39:44818 ENIP RegisterSession, a message with
    #      unknown command 0x00ab, then UnRegisterSession. Expect commands
    #      RegisterSession and UnRegisterSession and the tag enip:unknown-command
    #   3. 10.0.0.40:50045 -> 10.0.0.41:44818 ENIP RegisterSession, a 9000 byte SendRRData,
    #      over the 8192 Arkime buffers, then UnRegisterSession. Expect RegisterSession and
    #      UnRegisterSession and the tag enip:message-too-long
    CMAC = bytes.fromhex('02ce00002301')
    SMAC = bytes.fromhex('02ce00002302')

    def session(cli, srv, cport, sport, exchanges, start):
        cseq, sseq = 0x1000, 0x2000
        pkts = [tcp(cli, srv, CMAC, SMAC, cport, sport, cseq, 0, 0x02)]
        cseq += 1
        pkts.append(tcp(srv, cli, SMAC, CMAC, sport, cport, sseq, cseq, 0x12))
        sseq += 1
        pkts.append(tcp(cli, srv, CMAC, SMAC, cport, sport, cseq, sseq, 0x10))
        for fromClient, payload in exchanges:
            if fromClient:
                pkts.append(tcp(cli, srv, CMAC, SMAC, cport, sport, cseq, sseq, 0x18, payload))
                cseq += len(payload)
            else:
                pkts.append(tcp(srv, cli, SMAC, CMAC, sport, cport, sseq, cseq, 0x18, payload))
                sseq += len(payload)
        pkts.append(tcp(cli, srv, CMAC, SMAC, cport, sport, cseq, sseq, 0x11))
        pkts.append(tcp(srv, cli, SMAC, CMAC, sport, cport, sseq, cseq + 1, 0x11))
        pkts.append(tcp(cli, srv, CMAC, SMAC, cport, sport, cseq + 1, sseq + 1, 0x10))
        return records(pkts, start)

    read = mbap(1, 1, bytes([0x03]) + struct.pack('>HH', 0, 2))
    badProto = struct.pack('>HHHB', 2, 1, 6, 1) + bytes([0x10]) + struct.pack('>HH', 0, 1)
    write = mbap(3, 1, bytes([0x06]) + struct.pack('>HH', 4, 0x1234))
    out = session('10.0.0.36', '10.0.0.37', 50043, 502, [
        (True, read),
        (False, mbap(1, 1, bytes([0x03, 4]) + bytes(4))),
        (True, badProto),
        (True, write),
        (False, write),
    ], TS_START + 290)

    def enip(command, body=b'', handle=0):
        return struct.pack('<HHII', command, len(body), handle, 0) + bytes(8) + struct.pack('<I', 0) + body

    out += session('10.0.0.38', '10.0.0.39', 50044, 44818, [
        (True, enip(0x0065, struct.pack('<HH', 1, 0))),
        (False, enip(0x0065, struct.pack('<HH', 1, 0), 0x11223344)),
        (True, enip(0x00ab, b'\x01\x02\x03\x04', 0x11223344)),
        (True, enip(0x0066, b'', 0x11223344)),
    ], TS_START + 300)

    # SendRRData: interface handle, timeout, then a CPF with a null address and an
    # unconnected data item padded out with zeros
    cpf = struct.pack('<IHH', 0, 0, 2) + struct.pack('<HH', 0, 0) + struct.pack('<HH', 0xb2, 9000 - 24 - 16)
    sendRR = enip(0x006f, cpf + bytes(9000 - 24 - 16), 0x11223344)
    stream = enip(0x0065, struct.pack('<HH', 1, 0)) + sendRR + enip(0x0066, b'', 0x11223344)
    out += session('10.0.0.40', '10.0.0.41', 50045, 44818,
                   [(True, stream[i:i + 1460]) for i in range(0, len(stream), 1460)], TS_START + 310)
    return out


def sec_iec104_types():
    # Session 10.0.0.44:50046 -> 10.0.0.45:2404, one I-frame for every type identification
    # Arkime names, each with one object sized for its type, then a general interrogation
    # for each cause of transmission. Expect iec104.typeName and iec104.cotName to have them all
    CLI, SRV = '10.0.0.44', '10.0.0.45'
    CMAC = bytes.fromhex('02ce00002401')
    SMAC = bytes.fromhex('02ce00002402')
    CP, SP = 50046, 2404
    cp16 = struct.pack('<H', 1000)
    cp24 = cp16 + bytes([30])
    cp56 = cp24 + bytes([12, 13, 12, 26])    # 12:30:01.000 13/12/26
    # Information element without its time tag, and the time tag
    elements = {
        1: (1, b''), 2: (1, cp24), 3: (1, b''), 4: (1, cp24), 5: (2, b''), 6: (2, cp24),
        7: (5, b''), 8: (5, cp24), 9: (3, b''), 10: (3, cp24), 11: (3, b''), 12: (3, cp24),
        13: (5, b''), 14: (5, cp24), 15: (5, b''), 16: (5, cp24), 17: (1, cp16 + cp24),
        18: (2, cp16 + cp24), 19: (2, cp16 + cp24), 20: (5, b''), 21: (2, b''),
        30: (1, cp56), 31: (1, cp56), 32: (2, cp56), 33: (5, cp56), 34: (3, cp56), 35: (3, cp56),
        36: (5, cp56), 37: (5, cp56), 38: (1, cp16 + cp56), 39: (2, cp16 + cp56), 40: (2, cp16 + cp56),
        45: (1, b''), 46: (1, b''), 47: (1, b''), 48: (3, b''), 49: (3, b''), 50: (5, b''), 51: (4, b''),
        58: (1, cp56), 59: (1, cp56), 60: (1, cp56), 61: (3, cp56), 62: (3, cp56), 63: (5, cp56),
        64: (4, cp56), 70: (1, b''), 100: (1, b''), 101: (1, b''), 102: (0, b''), 103: (0, cp56),
        104: (2, b''), 105: (1, b''), 106: (0, cp16), 107: (2, cp56), 110: (3, b''), 111: (3, b''),
        112: (5, b''), 113: (1, b''),
        120: (6, b''), 121: (7, b''), 122: (4, b''), 123: (5, b''), 124: (4, b''),
        125: (0, b'\x01\x00\x01\x01x'), 126: (6, cp56), 127: (2, cp56 + cp56),
    }
    pkts = []
    cseq, sseq = 0x5000, 0x6000

    def c(payload=b'', flags=0x18):
        nonlocal cseq
        p = tcp(CLI, SRV, CMAC, SMAC, CP, SP, cseq, sseq, flags, payload)
        cseq += len(payload) or (1 if flags & 0x03 else 0)
        return p

    def s(payload=b'', flags=0x18):
        nonlocal sseq
        p = tcp(SRV, CLI, SMAC, CMAC, SP, CP, sseq, cseq, flags, payload)
        sseq += len(payload) or (1 if flags & 0x03 else 0)
        return p

    pkts.append(c(flags=0x02))
    pkts.append(s(flags=0x12))
    pkts.append(c(flags=0x10))
    pkts.append(c(apdu_u(0x07)))
    pkts.append(s(apdu_u(0x0b)))
    ssn = 0
    for typeId, (size, tail) in elements.items():
        cot = 6 if 45 <= typeId < 120 and typeId != 70 else (4 if typeId == 70 else 3)
        frame = apdu_i(ssn, 0, asdu(typeId, 0x01, cot, 1, ioa(5000 + typeId) + bytes(size) + tail))
        pkts.append(s(frame) if cot != 6 else c(frame))
        ssn += 1
    for cot in [1, 2, 4, 5, 8, 9, 10, 11, 12, 13, 14, 15, 16, 21, 36, 37, 41, 44, 45, 46, 47]:
        pkts.append(c(apdu_i(ssn, 0, asdu(100, 0x01, cot, 1, ioa(0) + bytes([20])))))
        ssn += 1
    pkts.append(c(flags=0x11))
    pkts.append(s(flags=0x11))
    pkts.append(c(flags=0x10))
    return records(pkts, TS_START + 320)


def sec_enip_cip_paths():
    # Session 10.0.0.46:50047 -> 10.0.0.47:44818, SendRRData requests for the CIP services
    # Arkime names, with request paths that have 16 and 32 bit class ids, instance segments
    # ahead of the class, port segments with and without an extended link address, an ANSI
    # symbol, and segments Arkime stops at. Then a reply, a SendUnitData, IndicateStatus
    # and Cancel. Expect cip.service and cip.class with Identity, Class-0xf5 and the rest
    CLI, SRV = '10.0.0.46', '10.0.0.47'
    CMAC = bytes.fromhex('02ce00002501')
    SMAC = bytes.fromhex('02ce00002502')
    HANDLE = 0x55667788

    def enip(command, body=b''):
        return struct.pack('<HHII', command, len(body), HANDLE, 0) + bytes(8) + struct.pack('<I', 0) + body

    def send_rr(item):
        return enip(0x006f, struct.pack('<IHH', 0, 10, 2) + struct.pack('<HH', 0, 0) +
                    struct.pack('<HH', 0xb2, len(item)) + item)

    def request(svc, path, data=b''):
        return bytes([svc, len(path) // 2]) + path + data

    paths = [
        bytes([0x21, 0x00, 0x01, 0x00, 0x24, 0x01]),                    # 16 bit class 1
        bytes([0x22, 0x00, 0xf5, 0x00, 0x00, 0x00, 0x24, 0x01]),        # 32 bit class 0xf5
        bytes([0x24, 0x01, 0x20, 0x02]),                                # instance, class 2
        bytes([0x25, 0x00, 0x01, 0x00, 0x20, 0x04]),                    # 16 bit instance, class 4
        bytes([0x26, 0x00, 0x01, 0x00, 0x00, 0x00, 0x20, 0x05]),        # 32 bit instance, class 5
        bytes([0x01, 0x00, 0x20, 0x06, 0x24, 0x01]),                    # port 1, class 6
        bytes([0x12, 0x08]) + b'10.0.0.1' + bytes([0x20, 0x06, 0x24, 0x01]),  # port 2 extended link
        bytes([0x0f, 0x12, 0x00, 0x01, 0x20, 0x07, 0x24, 0x01]),        # extended port number
        bytes([0x91, 0x03]) + b'Tag\x00' + bytes([0x20, 0x67]),         # ANSI symbol, class 0x67
        bytes([0x23, 0x00, 0x20, 0x01]),                                # reserved class format
        bytes([0x2f, 0x00, 0x20, 0x01]),                                # reserved logical format
        bytes([0x43, 0x01, 0x20, 0x01]),                                # network segment
    ]
    services = [(0x02, b'\x00\x00'), (0x03, b'\x01\x00\x01\x00'), (0x04, b'\x01\x00\x01\x00\x00\x00'),
                (0x05, b''), (0x06, b''), (0x07, b''), (0x08, b''), (0x09, b''), (0x0d, b''),
                (0x11, b'\x01'), (0x15, b''), (0x16, b''), (0x17, b''), (0x18, b''), (0x19, b''),
                (0x1a, b''), (0x1b, b''), (0x1c, b''), (0x4b, b''), (0x5f, b'')]
    exchanges = [(True, enip(0x0065, struct.pack('<HH', 1, 0))),
                 (False, enip(0x0065, struct.pack('<HH', 1, 0)))]
    for i, (svc, data) in enumerate(services):
        exchanges.append((True, send_rr(request(svc, paths[i % len(paths)], data))))
    exchanges.append((False, send_rr(bytes([0x85, 0, 0, 0]))))
    connected = (struct.pack('<IHH', 0, 0, 2) + struct.pack('<HHI', 0xa1, 4, 0x01020304) +
                 struct.pack('<HH', 0xb1, 2 + 6) + struct.pack('<H', 1) + request(0x0e, bytes([0x20, 0x01, 0x24, 0x01])))
    exchanges.append((True, enip(0x0070, connected)))
    exchanges.append((True, enip(0x0072)))
    exchanges.append((True, enip(0x0073)))
    exchanges.append((True, enip(0x0066)))

    cseq, sseq = 0x7000, 0x8000
    pkts = [tcp(CLI, SRV, CMAC, SMAC, 50047, 44818, cseq, 0, 0x02)]
    cseq += 1
    pkts.append(tcp(SRV, CLI, SMAC, CMAC, 44818, 50047, sseq, cseq, 0x12))
    sseq += 1
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, 50047, 44818, cseq, sseq, 0x10))
    for fromClient, payload in exchanges:
        if fromClient:
            pkts.append(tcp(CLI, SRV, CMAC, SMAC, 50047, 44818, cseq, sseq, 0x18, payload))
            cseq += len(payload)
        else:
            pkts.append(tcp(SRV, CLI, SMAC, CMAC, 44818, 50047, sseq, cseq, 0x18, payload))
            sseq += len(payload)
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, 50047, 44818, cseq, sseq, 0x11))
    pkts.append(tcp(SRV, CLI, SMAC, CMAC, 44818, 50047, sseq, cseq + 1, 0x11))
    pkts.append(tcp(CLI, SRV, CMAC, SMAC, 50047, 44818, cseq + 1, sseq + 1, 0x10))
    return records(pkts, TS_START + 330)


SECTIONS = [
    sec_s7comm_frameclamp,
    sec_modbus_edge,
    sec_iec104_master,
    sec_iec104_sequence,
    sec_iec104_split,
    sec_iec104_apdu_too_long,
    sec_cotp_tsap,
    sec_cotp_notsap,
    sec_cotp_ascii_tsap,
    sec_s7comm_plus,
    sec_s7_bad_headers,
    sec_cotp_offport,
    sec_profinet_mixed_case_name,
    sec_profinet_dcp_identify,
    sec_profinet_dcp_set,
    sec_profinet_dcp_get_hello,
    sec_profinet_rt_unknown_ether,
    sec_profinet_cm_device,
    sec_profinet_cm_controller,
    sec_profinet_cm_notpnio,
    sec_profinet_cm_bigendian,
    sec_bsap,
    sec_bsap_serial,
    sec_iec104_nohandshake,
    sec_modbus_read_holding,
    sec_modbus_read_and_exception,
    sec_ptp_sync,
    sec_ptp_announce,
    sec_dnp3_read,
    sec_bacnet_read_property,
    sec_synchrophasor_command_and_config,
    sec_s7comm_read_var,
    sec_c1222_association,
    legacy_176_tcp_10_40_1_10_44818_10_40_1_100_50001,
    legacy_177_udp_10_40_2_100_50002_10_40_2_255_44818,
    legacy_178_udp_10_40_2_10_44818_10_40_2_100_50002,
    legacy_179_tcp6_fd00_abcd_10_44818_fd00_abcd_100_50004,
    legacy_180_udp6_fd00_abcd_5_10_44818_fd00_abcd_5_100_50005,
    legacy_193_udp_10_40_3_10_44818_10_40_3_100_50006,
    sec_mms_61850,
    sec_iccp_tase2,
    sec_hartip_udp,
    sec_hartip_tcp,
    sec_mms_walk_edges,
    sec_mms_tsdu_fragments,
    sec_cotp_tsdu_too_long,
    sec_cotp_class2,
    sec_mms_direct,
    sec_mms_direct_not_whole,
    sec_hartip_v2,
    sec_osi_not_mms,
    sec_cotp_big_tpkt,
    sec_parser_resync,
    sec_iec104_types,
    sec_enip_cip_paths,
]


def main():
    outpath = sys.argv[1] if len(sys.argv) > 1 else 'pcap/ot_synthetic.pcap'
    out = struct.pack('<IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 65535, 1)
    for section in SECTIONS:
        result = section()
        # sections carried over from arkime_synthetic return a list of records,
        # the ones written here return them already joined
        if isinstance(result, (list, tuple)):
            for record in result:
                out += record
        else:
            out += result
    with open(outpath, 'wb') as f:
        f.write(out)
    print('Created ' + outpath)


if __name__ == '__main__':
    main()
