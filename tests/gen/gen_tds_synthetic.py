#!/usr/bin/env python3
"""Regenerate tests/pcap/tds_synthetic.pcap in full.

TDS PRELOGIN coverage, mostly edge cases. PRELOGIN is the part of a MSSQL
conversation that stays in the clear even when the session goes to TLS, so
the parser has to survive whatever is in those option lists.

Sessions, all to 10.1.0.2:1433:
  51001 encryption required/on, then real TLS bytes      (must not be walked as TDS)
  51002 client certificate encryption variants
  51003 unknown encryption value plus not-supported
  51004 a valid PRELOGIN followed by a hostile one       (bad offsets)
  51005 option list that runs off the end, on a non standard port so only
        content classification is in play                (must not classify)
  51006 terminator with no options, same                 (must not classify)
  51007 smallest legal PRELOGIN                          (classifies, no fields)
  51008 server tabular response that is not a PRELOGIN, then a late
        PRELOGIN shaped one that must be ignored, then a split LOGIN7
  51009 instance name edge cases
  51010 version and offset edge cases
  51011 a split LOGIN7 with no PRELOGIN at all
  51012 no handshake and the server packet first, so Arkime has the
        direction the other way round
  51013 no handshake, capture starts after the login like most real
        MSSQL captures do
  51014 a LOGIN7 larger than the old 8192 byte reassembly buffer
  51015 the TLS handshake that follows PRELOGIN, carried in 0x12 packets
        like TDS does it, with bytes that would parse as an option list
  51024 options that fit but say nothing: zero lengths and an unknown token,
        skipped one by one while the good option in the same list is read
  51025 a second well formed option list while the parser is still running,
        which only the first-0x12-only guard stops
  51016 a TDS 4.2/5.0 login with no handshake, server packet first, so the
        client is direction 1

Run from the tests directory:  python3 gen/gen_tds_synthetic.py
"""

import struct
import sys

TS_START = 1700200000.0

SRV = '10.1.0.2'
CLI = '10.1.0.1'
CMAC = bytes.fromhex('02dc00000001')
SMAC = bytes.fromhex('02dc00000002')


def csum(data):
    if len(data) & 1:
        data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return (~s) & 0xffff


def ip4(addr):
    return bytes(map(int, addr.split('.')))


def tcp(src, dst, smac, dmac, sport, dport, seq, ack, flags, payload=b''):
    iplen = 40 + len(payload)
    ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 1, 0, 64, 6, 0, ip4(src), ip4(dst))
    ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
    t = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, 0x50, flags, 8192, 0, 0)
    pseudo = ip[12:20] + struct.pack('>BBH', 0, 6, 20 + len(payload))
    t = t[:16] + struct.pack('>H', csum(pseudo + t + payload)) + t[18:]
    return dmac + smac + b'\x08\x00' + ip + t + payload


def records(pkts, start, step=0.05):
    out = b''
    ts = start
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += step
    return out


###############################################################################
# TDS packet and PRELOGIN builders
###############################################################################
def tds_pkt(ptype, payload, status=0x01):
    """TDS packet header: type, status, length (includes the 8 byte header),
    SPID, packet id, window"""
    return (bytes([ptype, status]) + struct.pack('>H', 8 + len(payload)) +
            struct.pack('>HBB', 0, 1, 0) + payload)


def prelogin(options):
    """options is a list of (token, value). Offsets are computed and are
    relative to the start of the PRELOGIN payload."""
    off = len(options) * 5 + 1
    tokens = b''
    data = b''
    for token, value in options:
        tokens += bytes([token]) + struct.pack('>HH', off, len(value))
        data += value
        off += len(value)
    return tokens + b'\xff' + data


def version(major, minor, build, subbuild=0):
    return struct.pack('>BBHH', major, minor, build, subbuild)


VERSION, ENCRYPTION, INSTOPT, THREADID, MARS = 0x00, 0x01, 0x02, 0x03, 0x04

ENC_OFF, ENC_ON, ENC_NOT_SUP, ENC_REQ = 0x00, 0x01, 0x02, 0x03
ENC_CERT_OFF, ENC_CERT_ON = 0x80, 0x81


def login7_big(user, pad):
    """A LOGIN7 with a large SSPI blob, used to get past the old buffer limit.
    The username sits after the fixed part, the padding after that."""
    name = user.encode('utf-16-le')
    fixed = bytearray(94)
    fixed[40:42] = struct.pack('<H', 94)
    fixed[42:44] = struct.pack('<H', len(user))
    fixed[78:80] = struct.pack('<H', 0)
    fixed[80:82] = struct.pack('<H', 0)
    data = bytes(fixed) + name + b'\x00' * pad
    return struct.pack('<I', len(data) + 4) + data[4:]


def login7(user):
    """Smallest LOGIN7 the parser will read a username out of: the fixed part
    is 94 bytes so cbSSPILong is covered, then the UCS-2LE username"""
    name = user.encode('utf-16-le')
    fixed = bytearray(94)
    fixed[40:42] = struct.pack('<H', 94)          # ibUserName
    fixed[42:44] = struct.pack('<H', len(user))   # cchUserName, in characters
    fixed[78:80] = struct.pack('<H', 0)           # ibSSPI
    fixed[80:82] = struct.pack('<H', 0)           # cbSSPI
    data = bytes(fixed) + name
    return struct.pack('<I', len(data) + 4) + data[4:]


###############################################################################
class Flow:
    """TCP flow helper with sequence tracking, and optionally a handshake.
    Without one Arkime takes the direction from whichever packet it sees
    first, which is what most real MSSQL captures look like."""

    def __init__(self, port, start, handshake=True, sport=1433):
        self.port = port
        self.sport = sport
        self.pkts = []
        self.cseq = 0x1000
        self.sseq = 0x2000
        self.start = start
        if not handshake:
            return
        self.pkts.append(tcp(CLI, SRV, CMAC, SMAC, port, self.sport, self.cseq, 0, 0x02))
        self.cseq += 1
        self.pkts.append(tcp(SRV, CLI, SMAC, CMAC, self.sport, port, self.sseq, self.cseq, 0x12))
        self.sseq += 1
        self.pkts.append(tcp(CLI, SRV, CMAC, SMAC, port, self.sport, self.cseq, self.sseq, 0x10))

    def c(self, payload):
        self.pkts.append(tcp(CLI, SRV, CMAC, SMAC, self.port, self.sport, self.cseq, self.sseq, 0x18, payload))
        self.cseq += len(payload)
        return self

    def s(self, payload):
        self.pkts.append(tcp(SRV, CLI, SMAC, CMAC, self.sport, self.port, self.sseq, self.cseq, 0x18, payload))
        self.sseq += len(payload)
        return self

    def done(self):
        self.pkts.append(tcp(CLI, SRV, CMAC, SMAC, self.port, self.sport, self.cseq, self.sseq, 0x10))
        return records(self.pkts, self.start)


###############################################################################
def sec_encrypt_on():
    # The server requires encryption, so everything after PRELOGIN is TLS.
    # The parser must stop instead of walking handshake bytes as TDS packets,
    # so no tds:packet-too-long tag may show up.
    f = Flow(51001, TS_START)
    f.c(tds_pkt(0x12, prelogin([
        (VERSION, version(16, 0, 1000, 6)),
        (ENCRYPTION, bytes([ENC_REQ])),
        (INSTOPT, b'SQLEXPRESS\x00'),
        (THREADID, struct.pack('<I', 4242)),
    ])))
    f.s(tds_pkt(0x04, prelogin([
        (VERSION, version(16, 0, 4165)),
        (ENCRYPTION, bytes([ENC_ON])),
        (INSTOPT, b'\x00'),
    ])))
    # TDS carries the TLS handshake inside PRELOGIN packets, so wrap it the
    # way a real client does rather than putting raw records on the wire
    f.c(tds_pkt(0x12, bytes.fromhex('160301002001000016030133445566') + bytes(200)))
    f.s(tds_pkt(0x12, bytes.fromhex('160301004a02000046030377889900') + bytes(300)))
    return f.done()


def sec_client_cert():
    # Client certificate flavours of the encryption option
    f = Flow(51002, TS_START + 10)
    f.c(tds_pkt(0x12, prelogin([
        (VERSION, version(15, 0, 4153)),
        (ENCRYPTION, bytes([ENC_CERT_OFF])),
        (INSTOPT, b'CERTINST\x00'),
    ])))
    f.s(tds_pkt(0x04, prelogin([
        (VERSION, version(15, 0, 4153)),
        (ENCRYPTION, bytes([ENC_CERT_ON])),
    ])))
    return f.done()


def sec_unknown_encryption():
    # An encryption value MS-TDS doesn't define must be dropped, not guessed,
    # and the server saying not-supported must still raise tds:unencrypted
    f = Flow(51003, TS_START + 20)
    f.c(tds_pkt(0x12, prelogin([
        (VERSION, version(14, 0, 3456)),
        (ENCRYPTION, bytes([0x42])),
        (INSTOPT, b'\x00'),
    ])))
    f.s(tds_pkt(0x04, prelogin([
        (VERSION, version(14, 0, 3456)),
        (ENCRYPTION, bytes([ENC_NOT_SUP])),
    ])))
    return f.done()


def sec_hostile_options():
    """A PRELOGIN whose option list has offsets and lengths outside the
    payload. An option list is only believed when every option fits, so the
    whole packet is rejected and nothing is read from the client side: the
    values on this session come from the server's answer alone."""
    f = Flow(51004, TS_START + 30)

    # six options and a terminator, so the data starts at offset 31
    good = version(13, 0, 5026) + bytes([ENC_OFF]) + b'edge\x00'
    opts = (bytes([VERSION])    + struct.pack('>HH', 31, 6) +         # good
            bytes([VERSION])    + struct.pack('>HH', 0xff00, 6) +     # offset past the end
            bytes([ENCRYPTION]) + struct.pack('>HH', 37, 1) +         # good
            bytes([ENCRYPTION]) + struct.pack('>HH', 2, 0) +          # zero length
            bytes([INSTOPT])    + struct.pack('>HH', 38, 5) +         # good
            bytes([INSTOPT])    + struct.pack('>HH', 4, 0xfff0) +     # length overflows
            b'\xff' + good)
    f.c(tds_pkt(0x12, opts))
    f.s(tds_pkt(0x04, prelogin([
        (VERSION, version(13, 0, 5026)),
        (ENCRYPTION, bytes([ENC_NOT_SUP])),
    ])))
    return f.done()


def sec_truncated_optlist():
    # The option list runs off the end of the payload with no terminator, so
    # this must not be classified as TDS at all
    f = Flow(51005, TS_START + 40, sport=14333)
    payload = (bytes([VERSION]) + struct.pack('>HH', 8, 0) +
               bytes([THREADID]) + b'\x00\x04')   # dangling, 3 bytes short
    f.c(tds_pkt(0x12, payload))
    f.s(tds_pkt(0x04, b'\xfd' + bytes(16)))
    return f.done()


def sec_terminator_only():
    # A terminator with no options in front of it is not a PRELOGIN
    f = Flow(51006, TS_START + 50, sport=14333)
    f.c(tds_pkt(0x12, b'\xff' + bytes(8)))
    return f.done()


def sec_minimal():
    # The smallest legal PRELOGIN: one zero length option and a terminator.
    # 22 bytes on the wire, which the old 50 byte floor would have missed.
    f = Flow(51007, TS_START + 60)
    f.c(tds_pkt(0x12, bytes([VERSION]) + struct.pack('>HH', 6, 0) + b'\xff'))
    return f.done()


def sec_not_prelogin_response():
    # The server's first tabular response is a real result set, not a
    # PRELOGIN, so nothing may be read out of it. A later PRELOGIN shaped
    # 0x04 must be ignored too, and the split LOGIN7 after it must still
    # give up its username.
    f = Flow(51008, TS_START + 70)
    f.c(tds_pkt(0x12, prelogin([
        (VERSION, version(12, 0, 2000)),
        (ENCRYPTION, bytes([ENC_OFF])),
        (INSTOPT, b'notpre\x00'),
    ])))
    # 0xAA is an ERROR token, nothing like an option list
    f.s(tds_pkt(0x04, b'\xaa' + struct.pack('<H', 20) + bytes(20) + b'\xfd' + bytes(12)))
    # Too late to be the PRELOGIN answer, must not add on/encrypted
    f.s(tds_pkt(0x04, prelogin([
        (VERSION, version(12, 0, 9999)),
        (ENCRYPTION, bytes([ENC_ON])),
    ])))
    pkt = tds_pkt(0x10, login7('edgeuser'))
    f.c(pkt[:60])
    f.c(pkt[60:])
    return f.done()


def sec_instance_edges():
    """Instance name edges, one per session since a client sends one PRELOGIN:
    no NUL terminator, an embedded NUL, the 255 byte maximum, and an empty one
    that must not be stored."""
    out = b''
    cases = ((51009, b'NONUL', 80),               # no terminator
             (51017, b'ab\x00cd\x00', 81),        # stops at the embedded NUL
             (51018, b'x' * 255 + b'\x00', 82),    # the maximum
             (51019, b'\x00', 83))                # empty, not stored
    for port, instance, offset in cases:
        f = Flow(port, TS_START + offset)
        f.c(tds_pkt(0x12, prelogin([
            (VERSION, version(16, 0, 1)),
            (ENCRYPTION, bytes([ENC_NOT_SUP])),
            (INSTOPT, instance),
        ])))
        f.s(tds_pkt(0x04, prelogin([(ENCRYPTION, bytes([ENC_NOT_SUP]))])))
        out += f.done()
    return out


def sec_version_edges():
    """Version and offset edges, one per session: an option too short to read,
    the largest value that fits, two options pointing at the same bytes, and a
    terminator in the middle of the list."""
    tooShort = prelogin([
        (VERSION, b'\x09\x00\x01'),            # 3 bytes, not enough
        (ENCRYPTION, bytes([ENC_NOT_SUP])),
        (INSTOPT, b'vedge\x00'),
    ])
    biggest = prelogin([(VERSION, b'\xff\xff\xff\xff')])   # 255.255.65535
    # VERSION and ENCRYPTION share one offset: the encryption byte is the
    # version major, 0x01, so it reads back as "on"
    shared = (bytes([VERSION]) + struct.pack('>HH', 11, 6) +
              bytes([ENCRYPTION]) + struct.pack('>HH', 11, 1) +
              b'\xff' + version(1, 2, 3))
    # Terminator before the second option, which is never reached
    midterm = (bytes([VERSION]) + struct.pack('>HH', 11, 6) +
               b'\xff' +
               bytes([ENCRYPTION]) + struct.pack('>HH', 17, 1) +
               version(11, 0, 7) + bytes([ENC_REQ]))

    out = b''
    for port, payload, offset in ((51010, tooShort, 90), (51020, biggest, 91),
                                  (51021, shared, 92), (51022, midterm, 93)):
        f = Flow(port, TS_START + offset)
        f.c(tds_pkt(0x12, payload))
        f.s(tds_pkt(0x04, prelogin([(ENCRYPTION, bytes([ENC_NOT_SUP]))])))
        out += f.done()
    return out


def sec_login7_only():
    # No PRELOGIN at all and the LOGIN7 is split across segments, so only the
    # front of it is there when the session is classified. Regression test:
    # requiring the whole packet up front would miss this session.
    f = Flow(51011, TS_START + 100)
    pkt = tds_pkt(0x10, login7('splituser'))
    f.c(pkt[:52])
    f.c(pkt[52:])
    return f.done()


def sec_inverted_direction():
    # No handshake and the server's PRELOGIN answer arrives first, so Arkime
    # calls the server side the initiator. The roles have to come from the
    # packet types (0x12 is always the client, 0x04 always the server) or
    # nothing is read out of this session.
    f = Flow(51012, TS_START + 110, handshake=False)
    f.s(tds_pkt(0x04, prelogin([
        (VERSION, version(17, 0, 99)),
        (ENCRYPTION, bytes([ENC_NOT_SUP])),
        (INSTOPT, b'\x00'),
    ])))
    f.c(tds_pkt(0x12, prelogin([
        (VERSION, version(17, 0, 1)),
        (ENCRYPTION, bytes([ENC_OFF])),
        (INSTOPT, b'INVERT\x00'),
    ])))
    f.c(tds_pkt(0x10, login7('inverteduser')))
    return f.done()


def sec_midsession():
    # What a real MSSQL capture usually looks like: no handshake and the
    # capture starts long after the login, so there is no PRELOGIN or LOGIN7
    # left. The registered port plus a header check still names it TDS.
    f = Flow(51013, TS_START + 120, handshake=False)
    # RPC request, then a tabular response, then a SQL batch
    f.c(tds_pkt(0x03, bytes.fromhex('ffff0a00') + bytes(64)))
    f.s(tds_pkt(0x04, b'\xaa' + struct.pack('<H', 16) + bytes(16) + b'\xfd' + bytes(12)))
    f.c(tds_pkt(0x01, b'SELECT 1'.ljust(32, b' ')))
    return f.done()


def sec_big_login7():
    # 20KB of LOGIN7, which is legal (a TDS packet may be up to 32767 bytes)
    # but larger than the 8192 byte default reassembly buffer. The username
    # must still come out and tds:packet-too-long must not be raised.
    f = Flow(51014, TS_START + 130)
    f.c(tds_pkt(0x12, prelogin([
        (VERSION, version(16, 0, 1000)),
        (ENCRYPTION, bytes([ENC_OFF])),
        (INSTOPT, b'BIG\x00'),
    ])))
    f.s(tds_pkt(0x04, prelogin([
        (VERSION, version(16, 0, 1000)),
        (ENCRYPTION, bytes([ENC_NOT_SUP])),
    ])))
    pkt = tds_pkt(0x10, login7_big('biguser', 20000))
    for i in range(0, len(pkt), 1400):
        f.c(pkt[i:i + 1400])
    return f.done()


def sec_tls_in_prelogin():
    """The TLS handshake after PRELOGIN travels in 0x12 packets too. The server
    answering ENCRYPT_OFF means the login goes inside TLS, so the parser stops
    at that answer and never reaches the handshake. The two 0x12 packets after
    it are here to prove that: the first would read as a VERSION option at
    offset 10 and record 99.99.4660 if anything walked it.

    The first-0x12-only guard is tested by sec_second_prelogin instead, since
    nothing here gets as far as needing it."""
    f = Flow(51015, TS_START + 140)
    f.c(tds_pkt(0x12, prelogin([
        (VERSION, version(16, 0, 4000)),
        (ENCRYPTION, bytes([ENC_OFF])),
        (INSTOPT, b'TLSWRAP\x00'),
    ])))
    # ENCRYPT_OFF: the login goes inside TLS, so the parser stops here
    f.s(tds_pkt(0x04, prelogin([
        (VERSION, version(16, 0, 4000)),
        (ENCRYPTION, bytes([ENC_OFF])),
    ])))
    # a VERSION option shaped payload: token 0, offset 10, length 6, then a
    # terminator and six bytes that would decode as 99.99.4660
    bait = bytes([VERSION]) + struct.pack('>HH', 10, 6) + b'\xff' + bytes(4) + \
           struct.pack('>BBHH', 99, 99, 4660, 0)
    f.c(tds_pkt(0x12, bait))
    # and a real client hello in a 0x12, as the handshake actually arrives
    f.c(tds_pkt(0x12, bytes.fromhex('16030100a0010000') + bytes(140)))
    return f.done()


def sec_tds5_inverted():
    """A TDS 4.2/5.0 login with no handshake where the server speaks first, so
    Arkime has the client on direction 1. The login is read out of whichever
    buffer the client is on, not always buffer 0.

    On a non standard port so the content classifier is the only thing that
    matches. On 1433 the server's first packet classifies the session as TDS7
    through the port classifier before the legacy login arrives, which leaves
    the session named but without a user. That is more than the parser managed
    before the port classifier existed, so it isn't covered here."""
    f = Flow(51016, TS_START + 150, handshake=False, sport=14433)
    # server greeting first, which is what makes the direction the other way
    f.s(b'\x04\x01\x00\x20' + bytes(28))
    login = bytearray(640)
    login[0:8] = bytes.fromhex('0200020000000100')
    name = b'tds5user'
    login[39:39 + len(name)] = name
    login[69] = len(name)
    f.c(bytes(login))
    return f.done()


def sec_raw_tls_login():
    """Login only encryption: the handshake is wrapped in 0x12 packets but the
    encrypted LOGIN7 that follows is a bare TLS record. A TLS record header
    reads as a plausible TDS header (0x17 then a length of 769), so walking on
    would misalign the parser and raise a false tds:packet-too-long. The server
    answer means the login is inside TLS, so the parser stops there instead."""
    f = Flow(51023, TS_START + 160)
    f.c(tds_pkt(0x12, prelogin([
        (VERSION, version(15, 0, 2000)),
        (ENCRYPTION, bytes([ENC_OFF])),
        (INSTOPT, b'RAWTLS\x00'),
    ])))
    f.s(tds_pkt(0x04, prelogin([
        (VERSION, version(15, 0, 2000)),
        (ENCRYPTION, bytes([ENC_OFF])),
    ])))
    # the handshake, wrapped the way TDS carries it
    f.c(tds_pkt(0x12, bytes.fromhex('16030100a0010000') + bytes(140)))
    f.s(tds_pkt(0x12, bytes.fromhex('160301004a020000') + bytes(60)))
    # then bare TLS records: the encrypted login and its answer
    f.c(bytes.fromhex('170303012c') + bytes(300))
    f.s(bytes.fromhex('1703030040') + bytes(64))
    # and cleartext TDS resumes afterwards
    f.c(tds_pkt(0x01, b'SELECT 1'.ljust(24, b' ')))
    return f.done()


def sec_degenerate_options():
    """Options that are all inside the payload, so the list is believed, but
    individually say nothing: a zero length version, a zero length encryption,
    an unknown token and a zero length instance. Each is skipped on its own
    and the good instance in the same list is still read."""
    f = Flow(51024, TS_START + 170)

    # five options and a terminator, so the data starts at offset 26
    opts = (bytes([VERSION])    + struct.pack('>HH', 26, 0) +   # nothing to read
            bytes([ENCRYPTION]) + struct.pack('>HH', 26, 0) +   # nothing to read
            bytes([0x05])       + struct.pack('>HH', 26, 4) +   # token we ignore
            bytes([INSTOPT])    + struct.pack('>HH', 30, 0) +   # nothing to read
            bytes([INSTOPT])    + struct.pack('>HH', 26, 4) +   # the good one
            b'\xff' + b'ok1\x00')
    f.c(tds_pkt(0x12, opts))
    f.s(tds_pkt(0x04, prelogin([(ENCRYPTION, bytes([ENC_NOT_SUP]))])))
    return f.done()


def sec_second_prelogin():
    """Only the first 0x12 of a session is read as an option list. A lossy
    capture that never shows the server's answer leaves the parser running, so
    a second 0x12 does arrive while it is still there. This one is a perfectly
    well formed option list, so tds_is_prelogin accepts it and the
    first-0x12-only guard is the only thing that stops its version being
    recorded."""
    f = Flow(51025, TS_START + 180)
    f.c(tds_pkt(0x12, prelogin([(VERSION, version(20, 0, 100))])))
    # no server answer, so nothing unregisters the parser
    f.c(tds_pkt(0x12, prelogin([(VERSION, version(77, 77, 7777))])))
    return f.done()


def sec_onesided_tls():
    """A one sided or lossy capture: the client's PRELOGIN is there but the
    server's answer never is, so nothing stops the parser before TLS starts.
    The records that follow are bare, and a TLS record header reads as a TDS
    header of type 0x17 with a length of 0x300 plus the record length's high
    byte, so the walker consumes 768 bytes and then reads the zeros after it
    as another header: type 0 with length 0, which is under 8 and raised a
    false tds:packet-too-long. 0x17 is not a TDS packet type, so the walker
    has to leave quietly on the first record instead."""
    f = Flow(51026, TS_START + 190)
    f.c(tds_pkt(0x12, prelogin([
        (VERSION, version(16, 0, 1000)),
        (ENCRYPTION, bytes([ENC_ON])),
        (INSTOPT, b'ONESIDE\x00'),
    ])))
    # No server answer at all, then the client's handshake and application
    # data as bare records, far enough past 768 bytes to walk off the end
    f.c(bytes.fromhex('1603010200') + bytes(512))
    f.c(bytes.fromhex('1703030400') + bytes(1024))
    return f.done()


def sec_mars_cleartext():
    """MARS/SMP in the clear on 1433. An SMP frame starts with 0x53, keeps the
    session id in bytes 2 and 3 and its own 4 byte length at offset 4, so the
    bytes a TDS header has a length in are a session id here. Session id 0 is
    the usual first one, which read as a TDS length is 0: under 8, so this
    raised a false tds:packet-too-long straight away. 0x53 is not a TDS packet
    type, so no length may be read there."""
    f = Flow(51027, TS_START + 200)
    f.c(tds_pkt(0x12, prelogin([(VERSION, version(16, 0, 1000)),
                                (MARS, bytes([0x01]))])))
    # NOT_SUP leaves the session in the clear, so the parser keeps running
    f.s(tds_pkt(0x04, prelogin([(ENCRYPTION, bytes([ENC_NOT_SUP]))])))
    # SMP SYN then DATA: SMID, flags, session id, length, sequence, window
    f.c(bytes([0x53, 0x01]) + struct.pack('<HIII', 0, 16, 1, 4))
    f.c(bytes([0x53, 0x08]) + struct.pack('<HIII', 0, 24, 2, 4) + bytes(8))
    return f.done()


def sec_short_header():
    # Payloads too short to hold the 8 byte TDS header. The content
    # classifiers for LOGIN7 and PRELOGIN match on only two bytes, so these
    # reach tds_classify, which read the packet length out of offsets 2 and 3
    # before checking there was a header to read it from. Fuzzing caught the
    # read running one byte past a 3 byte payload. None of these can be TDS,
    # so the session must not be, and the length checks that follow would
    # have turned every one of them down anyway.
    f = Flow(51028, TS_START + 210)
    f.c(bytes([0x12, 0x01]))
    f.c(bytes([0x12, 0x01, 0x00]))
    f.c(bytes([0x10, 0x01]))
    f.c(bytes([0x10, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00]))
    return f.done()


SECTIONS = [
    sec_encrypt_on,
    sec_client_cert,
    sec_unknown_encryption,
    sec_hostile_options,
    sec_truncated_optlist,
    sec_terminator_only,
    sec_minimal,
    sec_not_prelogin_response,
    sec_instance_edges,
    sec_version_edges,
    sec_login7_only,
    sec_inverted_direction,
    sec_midsession,
    sec_big_login7,
    sec_tls_in_prelogin,
    sec_tds5_inverted,
    sec_raw_tls_login,
    sec_degenerate_options,
    sec_second_prelogin,
    sec_onesided_tls,
    sec_mars_cleartext,
    sec_short_header,
]


def main():
    outpath = sys.argv[1] if len(sys.argv) > 1 else 'pcap/tds_synthetic.pcap'
    out = struct.pack('<IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 65535, 1)
    for section in SECTIONS:
        out += section()
    with open(outpath, 'wb') as f:
        f.write(out)
    print('Created ' + outpath)


if __name__ == '__main__':
    main()
