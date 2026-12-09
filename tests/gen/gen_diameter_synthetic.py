#!/usr/bin/env python3
"""Regenerate tests/pcap/diameter_synthetic.pcap in full.

Four Diameter conversations, two over TCP and two over SCTP, so the parser is
exercised on both transports:

  192.168.1.100 TCP   Capabilities-Exchange request and answer
  10.0.0.1      TCP   Credit-Control over the Gx application
  172.16.0.1    SCTP  3GPP Update-Location over S6a, after an SCTP handshake
  192.168.50.1  SCTP  Accounting request and answer
  10.0.1.1      TCP   CER, a version 2 message, then a Device-Watchdog with
                      Origin-Host after-bad-tcp.example.com that must be parsed
  10.0.2.1      SCTP  ACR, a version 2 message, then a Device-Watchdog with
                      Origin-Host after-bad-sctp.example.com that must be parsed
  10.0.3.1      TCP   CER, a 9000 byte message, over the 8192 Arkime buffers, then a
                      Device-Watchdog with Origin-Host after-big-tcp.example.com
  10.0.4.1      SCTP  ACR, a message whose length is more than the chunk holds,
                      then a Device-Watchdog with Origin-Host after-short-sctp.example.com
  10.0.5.1      TCP   CER, a header whose length is 12, under the 20 a header takes,
                      then a Device-Watchdog. There's no next message to find, expect
                      the tag diameter:bad-length and not the Device-Watchdog

Run from the tests directory:  python3 gen/gen_diameter_synthetic.py

The SCTP CRC32c and both IP and TCP checksums are computed, so the frames stay
valid if the messages are edited.
"""

import socket
import struct
import sys

LINKTYPE = 1
SNAPLEN = 65535

DIAMETER_PORT = 3868

# Command codes
CMD_CAPABILITIES_EXCHANGE = 257
CMD_ACCOUNTING = 271
CMD_DEVICE_WATCHDOG = 280
CMD_CREDIT_CONTROL = 272
CMD_UPDATE_LOCATION = 316

# Application ids
APP_BASE = 0
APP_ACCOUNTING = 3
APP_GX = 16777238
APP_S6A = 16777251

# Command flags: request, and proxiable which both sides set here
FLAG_REQUEST = 0x80
FLAG_PROXIABLE = 0x40

# AVP codes
AVP_USER_NAME = 1
AVP_HOST_IP_ADDRESS = 257
AVP_VENDOR_ID = 266
AVP_SESSION_ID = 263
AVP_ORIGIN_HOST = 264
AVP_RESULT_CODE = 268
AVP_PRODUCT_NAME = 269
AVP_DESTINATION_REALM = 283
AVP_DESTINATION_HOST = 293
AVP_ORIGIN_REALM = 296
AVP_CC_REQUEST_NUMBER = 415
AVP_CC_REQUEST_TYPE = 416
AVP_ACCOUNTING_RECORD_TYPE = 480
AVP_ACCOUNTING_RECORD_NUMBER = 485

# AVP flag: mandatory
AVP_MANDATORY = 0x40

DIAMETER_SUCCESS = 2001

# SCTP chunk types
SCTP_DATA = 0
SCTP_INIT = 1
SCTP_INIT_ACK = 2
SCTP_COOKIE_ECHO = 10
SCTP_COOKIE_ACK = 11

# SCTP payload protocol id for Diameter
PPID_DIAMETER = 46

MAC_A = bytes.fromhex('6a70c5aff1f9')
MAC_B = bytes.fromhex('942a6fee8c82')


def csum(data):
    if len(data) & 1:
        data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return (~s) & 0xffff


def crc32c(data):
    """CRC-32C, which is what SCTP puts in its checksum field"""
    crc = 0xffffffff
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0x82f63b78 if crc & 1 else crc >> 1
    return crc ^ 0xffffffff


# ---------------------------------------------------------------------------
# Diameter
# ---------------------------------------------------------------------------
def avp(code, value, flags=AVP_MANDATORY):
    """AVP header then the value, padded out to a multiple of four"""
    return (struct.pack('>IB', code, flags) +
            (8 + len(value)).to_bytes(3, 'big') + value +
            b'\0' * (-(8 + len(value)) % 4))


def u32(n):
    return struct.pack('>I', n)


def diameter(command, appId, flags, avps, hopByHop=0x12345678, endToEnd=0xabcdef01):
    """Diameter header, with the message length filled in"""
    return (bytes([1]) + (20 + len(avps)).to_bytes(3, 'big') +
            bytes([flags]) + command.to_bytes(3, 'big') +
            struct.pack('>III', appId, hopByHop, endToEnd) + avps)


# ---------------------------------------------------------------------------
# Transports
# ---------------------------------------------------------------------------
def ip4(src, dst, proto, body):
    ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + len(body), 1, 0, 64, proto, 0,
                     socket.inet_aton(src), socket.inet_aton(dst))
    ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
    return ip + body


def eth(smac, dmac, body):
    return dmac + smac + b'\x08\x00' + body


def tcp(src, dst, sport, dport, seq, ack, flags, payload=b'', smac=MAC_A, dmac=MAC_B):
    t = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, 0x50, flags, 8192, 0, 0)
    pseudo = (socket.inet_aton(src) + socket.inet_aton(dst) +
              struct.pack('>BBH', 0, 6, 20 + len(payload)))
    t = t[:16] + struct.pack('>H', csum(pseudo + t + payload)) + t[18:]
    return eth(smac, dmac, ip4(src, dst, 6, t + payload))


def chunk(ctype, body, flags=0):
    """SCTP chunk: type, flags, length, body, padded to four"""
    return (bytes([ctype, flags]) + struct.pack('>H', 4 + len(body)) + body +
            b'\0' * (-(4 + len(body)) % 4))


def sctp(src, dst, sport, dport, vtag, chunks, smac=MAC_A, dmac=MAC_B):
    """SCTP common header with the CRC32c over the whole packet"""
    head = struct.pack('>HHII', sport, dport, vtag, 0) + chunks
    crc = crc32c(head)
    # the result goes into the field byte swapped
    head = head[:8] + struct.pack('>I', struct.unpack('>I', struct.pack('<I', crc))[0]) + head[12:]
    return eth(smac, dmac, ip4(src, dst, 132, head))


def init_chunk(ctype, initiateTag, initialTSN, rwnd=0x0000ffff, streams=10):
    """INIT and INIT_ACK share a body: tag, receive window, stream counts, TSN"""
    return chunk(ctype, struct.pack('>IIHHI', initiateTag, rwnd, streams, streams,
                                    initialTSN))


def data_chunk(tsn, payload, streamId=0, streamSeq=0):
    """A DATA chunk holding a whole Diameter message, so beginning and end are
    both set"""
    return chunk(SCTP_DATA,
                 struct.pack('>IHHI', tsn, streamId, streamSeq, PPID_DIAMETER) + payload,
                 flags=0x03)


BASE = (1770203753, 489807)


def packets():
    out = []
    when = [0]

    def at(pkt):
        sec = BASE[0] + when[0]
        out.append((sec, BASE[1], pkt))
        when[0] += 1

    # ---- TCP, Capabilities-Exchange -------------------------------------
    c, s, cport = '192.168.1.100', '192.168.1.200', 45000
    cseq, sseq = 1000, 2000
    at(tcp(c, s, cport, DIAMETER_PORT, cseq, 0, 0x02))
    cseq += 1
    at(tcp(s, c, DIAMETER_PORT, cport, sseq, cseq, 0x12))
    sseq += 1
    at(tcp(c, s, cport, DIAMETER_PORT, cseq, sseq, 0x10))

    cer = diameter(CMD_CAPABILITIES_EXCHANGE, APP_BASE, FLAG_REQUEST | FLAG_PROXIABLE,
                   avp(AVP_ORIGIN_HOST, b'client.example.com') +
                   avp(AVP_ORIGIN_REALM, b'example.com') +
                   # address family 1 then the IPv4 address
                   avp(AVP_HOST_IP_ADDRESS, struct.pack('>H', 1) + socket.inet_aton('192.168.1.100')) +
                   avp(AVP_VENDOR_ID, u32(12345)) +
                   avp(AVP_PRODUCT_NAME, b'TestClient'))
    at(tcp(c, s, cport, DIAMETER_PORT, cseq, sseq, 0x18, cer))
    cseq += len(cer)

    cea = diameter(CMD_CAPABILITIES_EXCHANGE, APP_BASE, FLAG_PROXIABLE,
                   avp(AVP_RESULT_CODE, u32(DIAMETER_SUCCESS)) +
                   avp(AVP_ORIGIN_HOST, b'server.example.com') +
                   avp(AVP_ORIGIN_REALM, b'example.com'))
    at(tcp(s, c, DIAMETER_PORT, cport, sseq, cseq, 0x18, cea))

    # ---- TCP, Credit-Control over Gx ------------------------------------
    c, s, cport = '10.0.0.1', '10.0.0.2', 46000
    cseq, sseq = 3000, 4000
    at(tcp(c, s, cport, DIAMETER_PORT, cseq, 0, 0x02))
    cseq += 1
    at(tcp(s, c, DIAMETER_PORT, cport, sseq, cseq, 0x12))
    sseq += 1
    at(tcp(c, s, cport, DIAMETER_PORT, cseq, sseq, 0x10))

    gxSession = b'gx-session-001;pcrf.3gpp.com;99999'
    ccr = diameter(CMD_CREDIT_CONTROL, APP_GX, FLAG_REQUEST | FLAG_PROXIABLE,
                   avp(AVP_SESSION_ID, gxSession) +
                   avp(AVP_ORIGIN_HOST, b'pcrf.3gpp.com') +
                   avp(AVP_ORIGIN_REALM, b'epc.3gpp.com') +
                   avp(AVP_DESTINATION_HOST, b'pgw.3gpp.com') +
                   avp(AVP_DESTINATION_REALM, b'epc.3gpp.com') +
                   avp(AVP_USER_NAME, b'user001@3gpp.com') +
                   avp(AVP_CC_REQUEST_TYPE, u32(1)) +
                   avp(AVP_CC_REQUEST_NUMBER, u32(1)))
    at(tcp(c, s, cport, DIAMETER_PORT, cseq, sseq, 0x18, ccr))
    cseq += len(ccr)

    cca = diameter(CMD_CREDIT_CONTROL, APP_GX, FLAG_PROXIABLE,
                   avp(AVP_SESSION_ID, gxSession) +
                   avp(AVP_RESULT_CODE, u32(DIAMETER_SUCCESS)) +
                   avp(AVP_ORIGIN_HOST, b'pgw.3gpp.com') +
                   avp(AVP_ORIGIN_REALM, b'epc.3gpp.com'))
    at(tcp(s, c, DIAMETER_PORT, cport, sseq, cseq, 0x18, cca))

    # ---- SCTP, 3GPP Update-Location over S6a ----------------------------
    c, s, cport = '172.16.0.1', '172.16.0.2', 47000
    at(sctp(c, s, cport, DIAMETER_PORT, 0, init_chunk(SCTP_INIT, 0x11111111, 1000)))
    at(sctp(s, c, DIAMETER_PORT, cport, 0x11111111,
            init_chunk(SCTP_INIT_ACK, 0x22222222, 2000)))
    at(sctp(c, s, cport, DIAMETER_PORT, 0x22222222,
            chunk(SCTP_COOKIE_ECHO, b'cookie123')))
    at(sctp(s, c, DIAMETER_PORT, cport, 0x11111111, chunk(SCTP_COOKIE_ACK, b'')))

    s6aSession = b's6a-session-xyz;mme.lte.net;12345'
    ulr = diameter(CMD_UPDATE_LOCATION, APP_S6A, FLAG_REQUEST | FLAG_PROXIABLE,
                   avp(AVP_SESSION_ID, s6aSession) +
                   avp(AVP_ORIGIN_HOST, b'mme.lte.operator.net') +
                   avp(AVP_ORIGIN_REALM, b'lte.operator.net') +
                   avp(AVP_DESTINATION_HOST, b'hss.lte.operator.net') +
                   avp(AVP_DESTINATION_REALM, b'lte.operator.net') +
                   avp(AVP_USER_NAME, b'310260123456789@lte.operator.net'))
    at(sctp(c, s, cport, DIAMETER_PORT, 0x22222222, data_chunk(1000, ulr)))

    ula = diameter(CMD_UPDATE_LOCATION, APP_S6A, FLAG_PROXIABLE,
                   avp(AVP_SESSION_ID, s6aSession) +
                   avp(AVP_RESULT_CODE, u32(DIAMETER_SUCCESS)) +
                   avp(AVP_ORIGIN_HOST, b'hss.lte.operator.net') +
                   avp(AVP_ORIGIN_REALM, b'lte.operator.net'))
    at(sctp(s, c, DIAMETER_PORT, cport, 0x11111111, data_chunk(2000, ula)))

    # ---- SCTP, Accounting -----------------------------------------------
    c, s, cport = '192.168.50.1', '192.168.50.2', 48000
    at(sctp(c, s, cport, DIAMETER_PORT, 0, init_chunk(SCTP_INIT, 0x33333333, 5000)))
    at(sctp(s, c, DIAMETER_PORT, cport, 0x33333333,
            init_chunk(SCTP_INIT_ACK, 0x44444444, 6000)))
    at(sctp(c, s, cport, DIAMETER_PORT, 0x44444444,
            chunk(SCTP_COOKIE_ECHO, b'cookie456')))
    at(sctp(s, c, DIAMETER_PORT, cport, 0x33333333, chunk(SCTP_COOKIE_ACK, b'')))

    acctSession = b'acct-session-789;nas.isp.com;55555'
    acr = diameter(CMD_ACCOUNTING, APP_ACCOUNTING, FLAG_REQUEST | FLAG_PROXIABLE,
                   avp(AVP_SESSION_ID, acctSession) +
                   avp(AVP_ORIGIN_HOST, b'nas.isp.com') +
                   avp(AVP_ORIGIN_REALM, b'isp.com') +
                   avp(AVP_DESTINATION_REALM, b'aaa.isp.com') +
                   avp(AVP_USER_NAME, b'john.doe@isp.com') +
                   avp(AVP_ACCOUNTING_RECORD_TYPE, u32(1)) +
                   avp(AVP_ACCOUNTING_RECORD_NUMBER, u32(1)))
    at(sctp(c, s, cport, DIAMETER_PORT, 0x44444444, data_chunk(5000, acr)))

    aca = diameter(CMD_ACCOUNTING, APP_ACCOUNTING, FLAG_PROXIABLE,
                   avp(AVP_SESSION_ID, acctSession) +
                   avp(AVP_RESULT_CODE, u32(DIAMETER_SUCCESS)) +
                   avp(AVP_ORIGIN_HOST, b'aaa.isp.com') +
                   avp(AVP_ORIGIN_REALM, b'isp.com'))
    at(sctp(s, c, DIAMETER_PORT, cport, 0x33333333, data_chunk(6000, aca)))

    # ---- TCP and SCTP, a bad message after a good one is skipped -------
    def dwr(host):
        return diameter(CMD_DEVICE_WATCHDOG, APP_BASE, FLAG_REQUEST,
                        avp(AVP_ORIGIN_HOST, host) + avp(AVP_ORIGIN_REALM, b'example.com'))

    def version2(msg):
        return b'\x02' + msg[1:]

    c, s, cport = '10.0.1.1', '10.0.1.2', 46001
    cseq, sseq = 5000, 6000
    at(tcp(c, s, cport, DIAMETER_PORT, cseq, 0, 0x02))
    cseq += 1
    at(tcp(s, c, DIAMETER_PORT, cport, sseq, cseq, 0x12))
    sseq += 1
    at(tcp(c, s, cport, DIAMETER_PORT, cseq, sseq, 0x10))
    for msg in (cer, version2(dwr(b'bad-tcp.example.com')), dwr(b'after-bad-tcp.example.com')):
        at(tcp(c, s, cport, DIAMETER_PORT, cseq, sseq, 0x18, msg))
        cseq += len(msg)

    c, s, cport = '10.0.2.1', '10.0.2.2', 48001
    at(sctp(c, s, cport, DIAMETER_PORT, 0, init_chunk(SCTP_INIT, 0x55555555, 7000)))
    at(sctp(s, c, DIAMETER_PORT, cport, 0x55555555,
            init_chunk(SCTP_INIT_ACK, 0x66666666, 8000)))
    at(sctp(c, s, cport, DIAMETER_PORT, 0x66666666,
            chunk(SCTP_COOKIE_ECHO, b'cookie789')))
    at(sctp(s, c, DIAMETER_PORT, cport, 0x55555555, chunk(SCTP_COOKIE_ACK, b'')))
    for tsn, msg in enumerate((acr, version2(dwr(b'bad-sctp.example.com')), dwr(b'after-bad-sctp.example.com'))):
        at(sctp(c, s, cport, DIAMETER_PORT, 0x66666666, data_chunk(7000 + tsn, msg, streamSeq=tsn)))

    # ---- TCP, a message too big to buffer is skipped ------------------
    big = diameter(CMD_DEVICE_WATCHDOG, APP_BASE, FLAG_REQUEST,
                   avp(AVP_ORIGIN_HOST, b'big.example.com') + avp(AVP_PRODUCT_NAME, bytes(9000 - 80)))
    c, s, cport = '10.0.3.1', '10.0.3.2', 46002
    cseq, sseq = 9000, 10000
    at(tcp(c, s, cport, DIAMETER_PORT, cseq, 0, 0x02))
    cseq += 1
    at(tcp(s, c, DIAMETER_PORT, cport, sseq, cseq, 0x12))
    sseq += 1
    at(tcp(c, s, cport, DIAMETER_PORT, cseq, sseq, 0x10))
    stream = cer + big + dwr(b'after-big-tcp.example.com')
    for i in range(0, len(stream), 1460):
        at(tcp(c, s, cport, DIAMETER_PORT, cseq, sseq, 0x18, stream[i:i + 1460]))
        cseq += len(stream[i:i + 1460])

    # ---- SCTP, a message whose length is more than the chunk holds -----
    c, s, cport = '10.0.4.1', '10.0.4.2', 48002
    at(sctp(c, s, cport, DIAMETER_PORT, 0, init_chunk(SCTP_INIT, 0x77777777, 9000)))
    at(sctp(s, c, DIAMETER_PORT, cport, 0x77777777,
            init_chunk(SCTP_INIT_ACK, 0x88888888, 10000)))
    at(sctp(c, s, cport, DIAMETER_PORT, 0x88888888,
            chunk(SCTP_COOKIE_ECHO, b'cookieabc')))
    at(sctp(s, c, DIAMETER_PORT, cport, 0x77777777, chunk(SCTP_COOKIE_ACK, b'')))
    short = dwr(b'short-sctp.example.com')
    short = short[:1] + struct.pack('>I', len(short) + 40)[1:] + short[4:]
    for tsn, msg in enumerate((acr, short, dwr(b'after-short-sctp.example.com'))):
        at(sctp(c, s, cport, DIAMETER_PORT, 0x88888888, data_chunk(9000 + tsn, msg, streamSeq=tsn)))

    # ---- TCP, a header with a length under 20 -------------------------
    c, s, cport = '10.0.5.1', '10.0.5.2', 46003
    cseq, sseq = 11000, 12000
    at(tcp(c, s, cport, DIAMETER_PORT, cseq, 0, 0x02))
    cseq += 1
    at(tcp(s, c, DIAMETER_PORT, cport, sseq, cseq, 0x12))
    sseq += 1
    at(tcp(c, s, cport, DIAMETER_PORT, cseq, sseq, 0x10))
    shortHeader = dwr(b'short.example.com')[:20]
    shortHeader = shortHeader[:1] + struct.pack('>I', 12)[1:] + shortHeader[4:]
    for msg in (cer, shortHeader, dwr(b'not-parsed.example.com')):
        at(tcp(c, s, cport, DIAMETER_PORT, cseq, sseq, 0x18, msg))
        cseq += len(msg)

    return out


def main():
    outpath = sys.argv[1] if len(sys.argv) > 1 else 'pcap/diameter_synthetic.pcap'
    out = struct.pack('<IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, SNAPLEN, LINKTYPE)
    for sec, usec, pkt in packets():
        out += struct.pack('<IIII', sec, usec, len(pkt), len(pkt)) + pkt
    with open(outpath, 'wb') as f:
        f.write(out)
    print('Created ' + outpath)


if __name__ == '__main__':
    main()
