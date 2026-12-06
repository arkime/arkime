#!/usr/bin/env python3
"""Regenerate tests/pcap/storage_synthetic.pcap in full.

Covers the two storage protocols:
  - iSCSI (TCP 3260)
  - NFS over ONC RPC (TCP and UDP 2049)

The iSCSI login responses are real PDUs, taken byte for byte out of the MPLS
pseudowires in Malcolm's MPLS.pcap, because Arkime can't reach the traffic
where it sits: those sessions are MPLS pseudowire with an Ethernet control
word, which it doesn't decode, so the bytes are replayed here over plain
Ethernet instead. That capture carries only the target's side, so the Login
Request with the initiator and target names is written out here.

Run from the tests directory:  python3 gen/gen_storage_synthetic.py
Each section function below documents the session(s) it generates.
"""

import struct
import sys

TS_START = 1700300000.0

CMAC = bytes.fromhex('02dd00000001')
SMAC = bytes.fromhex('02dd00000002')


def csum(data):
    if len(data) & 1:
        data += b'\0'
    s = sum(struct.unpack('>' + str(len(data) // 2) + 'H', data))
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


def udp(src, dst, smac, dmac, sport, dport, payload):
    ip = ip_hdr(src, dst, 17, 8 + len(payload))
    u = struct.pack('>HHHH', sport, dport, 8 + len(payload), 0)
    pseudo = ip[12:20] + struct.pack('>BBH', 0, 17, 8 + len(payload))
    u = u[:6] + struct.pack('>H', csum(pseudo + u + payload)) + u[8:]
    return eth(dmac, smac, 0x0800, ip + u + payload)


def records(pkts, start, step=0.05):
    out = b''
    ts = start
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += step
    return out


def stream(cli, srv, cport, sport, frames, start):
    """Handshake, one frame per segment, then a clean close. frames is a list
    of (payload, fromClient) pairs."""
    pkts = []
    cseq, sseq = 0x3000, 0x4000
    pkts.append(tcp(cli, srv, CMAC, SMAC, cport, sport, cseq, 0, 0x02))
    cseq += 1
    pkts.append(tcp(srv, cli, SMAC, CMAC, sport, cport, sseq, cseq, 0x12))
    sseq += 1
    pkts.append(tcp(cli, srv, CMAC, SMAC, cport, sport, cseq, sseq, 0x10))
    for payload, fromClient in frames:
        if fromClient:
            pkts.append(tcp(cli, srv, CMAC, SMAC, cport, sport, cseq, sseq, 0x18, payload))
            cseq += len(payload)
        else:
            pkts.append(tcp(srv, cli, SMAC, CMAC, sport, cport, sseq, cseq, 0x18, payload))
            sseq += len(payload)
    pkts.append(tcp(cli, srv, CMAC, SMAC, cport, sport, cseq, sseq, 0x11))
    return records(pkts, start)


###############################################################################
# iSCSI
###############################################################################

# The target side of a real login, lifted from the MPLS pseudowires in
# Malcolm's MPLS.pcap. Between them these carry TargetAddress, AuthMethod,
# the CHAP challenge and response, CHAP_N=calsn01,
# TargetAlias=site-torsn01-ctl, and both the success and the
# target-moved-temporarily statuses.
REAL_ISCSI = [
    bytes.fromhex('230000000000002100e13c00000000000000000000000000000000010000000000000000010100000000000000000000546172676574416464726573733d3139322e3136382e382e3235313a3332363000000000'),
    bytes.fromhex('230000000000002700e13c000000000000000000000000000000000100000000000003ff000000000000000000000000417574684d6574686f643d4348415000546172676574506f7274616c47726f75705461673d310000'),
    bytes.fromhex('230000000000003c00e13c000000000000000000000000000000000200000000000003ff000000000000000000000000434841505f413d3500434841505f493d3000434841505f433d3078376637326666663363306432336563376366623939663133666661323837643400'),
    bytes.fromhex('230000000000003900e13c000000000000000000000000000000000300000000000003ff000000000000000000000000434841505f4e3d63616c736e303100434841505f523d3078633035383863663362353234373132353137383139363464356134653235363600000000'),
    bytes.fromhex('238100000000000000e13c000000000000000000000000000000000400000000000003ff000000000000000000000000'),
    bytes.fromhex('230400000000004a00e13c000000000000000000000000000000000500000000000003ff000000000000000000000000496e697469616c5232543d4e6f004d617852656376446174615365676d656e744c656e6774683d363535333600546172676574416c6961733d736974652d746f72736e30312d63746c000000'),
    bytes.fromhex('238700000000000000e13c00000077ea00000000000000000000000600000000000003ff000000000000000000000000'),
]


def bhs(opcode, dsl=0, lun=0, status=None, flags=None, ttt=None, ddtl=None, reason=None):
    """A 48 byte Basic Header Segment: the opcode, the lengths, little else.

    A Login Command carries the immediate bit, and both halves of a login
    transit from the security stage to the operational one: T set with a next
    stage above the current one. Anything else is a malformed login."""
    login = opcode in (0x03, 0x23)
    b = bytearray(48)
    b[0] = opcode | (0x40 if opcode == 0x03 else 0)
    b[1] = flags if flags is not None else (0x81 if login else 0x80)
    b[5] = (dsl >> 16) & 0xff
    b[6] = (dsl >> 8) & 0xff
    b[7] = dsl & 0xff
    b[9] = lun
    if ttt is not None:
        b[20:24] = struct.pack('>I', ttt)
    if ddtl is not None:
        b[44:48] = struct.pack('>I', ddtl)
    if reason is not None:
        b[2] = reason
    if status is not None:
        b[36] = (status >> 8) & 0xff
        b[37] = status & 0xff
    return bytes(b)


def pdu(opcode, pairs=None, lun=0, status=None, flags=None, ttt=None, ddtl=None, reason=None):
    """A PDU whose data segment is NUL separated key=value text, padded to 4."""
    seg = b''.join(p.encode() + b'\x00' for p in (pairs or []))
    pad = -len(seg) % 4
    return bhs(opcode, len(seg), lun, status, flags, ttt, ddtl, reason) + seg + b'\x00' * pad


def reject(reason, bad):
    """A Reject, which carries the header of the PDU it is rejecting as its
    data. Reason 0 is unassigned, so a real one is needed: 0x09 is an invalid
    field. The Initiator Task Tag of a Reject is always 0xffffffff."""
    b = bytearray(bhs(0x3f, len(bad), reason=reason))
    b[16:20] = b'\xff\xff\xff\xff'
    return bytes(b) + bad + b'\x00' * (-len(bad) % 4)


def segment(opcode, seg, flags=None, digest=b''):
    """A PDU around a data segment given as bytes, padded to 4, with the
    digest, when there is one, behind the header and behind the data."""
    pad = b'\x00' * (-len(seg) % 4)
    return bhs(opcode, len(seg), flags=flags) + digest + seg + pad + digest


def filler(total):
    """total bytes of key=value pairs this parser has no use for."""
    out = b''
    while total > 0:
        n = min(total, 200)
        out += b'X-pad=' + b'a' * (n - 7) + b'\x00'
        total -= n
    return out


def sec_iscsi_login():
    # Session 10.3.0.1:50050 -> 10.3.0.2:3260
    # A login whose initiator side is written here and whose target side is
    # real. The initiator names itself and the target it wants; the real
    # responses answer with the CHAP negotiation and the alias. Must come out
    # as protocols==iscsi with both IQNs, the auth method, the CHAP user name
    # and both login statuses.
    loginReq = pdu(0x03, [
        'InitiatorName=iqn.1993-08.org.debian:01:a1b2c3d4e5f6',
        'TargetName=iqn.2001-05.com.equallogic:0-8a0906-site-torsn01',
        'SessionType=Normal',
    ])

    frames = [(loginReq, True)] + [(p, False) for p in REAL_ISCSI]

    return stream('10.3.0.1', '10.3.0.2', 50050, 3260, frames, TS_START)


def sec_iscsi_noauth():
    # Session 10.3.0.3:50051 -> 10.3.0.4:3260
    # A login that settles on AuthMethod=None, the misconfiguration worth
    # finding, then reads a LUN. Only the PDUs whose header really carries a
    # LUN should set iscsi.lun: a login puts a session id in those same bytes
    # 8 to 15, and a Data In without the Acknowledge bit and a SCSI Response
    # leave them reserved, zero as they are on a wire.
    loginReq = pdu(0x03, ['InitiatorName=iqn.2000-01.com.example:host7',
                          'TargetName=iqn.2000-01.com.example:vol1',
                          'AuthMethod=None'])
    loginRsp = pdu(0x23, ['AuthMethod=None', 'TargetAlias=vol1-primary'], status=0x0000)

    frames = [(loginReq, True), (loginRsp, False),
              (pdu(0x01, lun=3), True), (pdu(0x25), False),
              (pdu(0x21), False), (pdu(0x06), True), (pdu(0x26), False)]

    return stream('10.3.0.3', '10.3.0.4', 50051, 3260, frames, TS_START + 20)


def sec_iscsi_authfail():
    # Session 10.3.0.5:50052 -> 10.3.0.6:3260
    # A login refused for bad credentials, with a reject behind it. The status
    # name is what makes a failed login findable. The reject carries the header
    # of the command it is rejecting as its data, which is what a target sends,
    # and the parser must not read that inner header as a PDU of its own.
    loginReq = pdu(0x03, ['InitiatorName=iqn.2000-01.com.example:rogue',
                          'TargetName=iqn.2000-01.com.example:vol1',
                          'CHAP_N=wronguser'])

    frames = [(loginReq, True), (pdu(0x23, status=0x0201), False),
              (reject(0x09, bhs(0x01, lun=1)), False)]

    return stream('10.3.0.5', '10.3.0.6', 50052, 3260, frames, TS_START + 40)


###############################################################################
# NFS over ONC RPC
###############################################################################

def xdr_opaque(data):
    """A four byte length and that many bytes, padded out to four."""
    return struct.pack('>I', len(data)) + data + b'\x00' * (-len(data) % 4)


def rpc_call(xid, prog, vers, proc, args, cred=None):
    """An RPC version 2 call, with AUTH_NULL unless a credential is given."""
    body = struct.pack('>IIIIII', xid, 0, 2, prog, vers, proc)
    if cred is None:
        body += struct.pack('>II', 0, 0)
    else:
        body += struct.pack('>I', 1) + xdr_opaque(cred)
    body += struct.pack('>II', 0, 0)
    return body + args


def rm(body):
    """TCP record marking: the top bit says this is the last fragment."""
    return struct.pack('>I', 0x80000000 | len(body)) + body


FH = bytes(range(32))


def diropargs3(name, fh=FH):
    return xdr_opaque(fh) + xdr_opaque(name if isinstance(name, bytes) else name.encode())


# sattr3 with nothing set: a mode, uid, gid, size, atime and mtime, each a
# word saying it is not being set
SATTR3 = bytes(24)

# A version 2 file handle is a fixed 32 bytes with no length in front of it,
# which is the only way a version 2 diropargs differs from a version 3 one
FH2 = bytes(range(32, 64))

# sattr (version 2): mode, uid, gid, size, atime and mtime, the times a pair
# of words each, all ones for "do not set"
SATTR2 = b'\xff' * 32


def diropargs2(name, fh=FH2):
    return fh + xdr_opaque(name if isinstance(name, bytes) else name.encode())


def sec_nfs2_names():
    # Session 10.3.1.21:50067 -> 10.3.1.22:2049
    # Version 2 calls that name a file. The procedure numbering is its own:
    # LOOKUP is 4 where version 3 calls that ACCESS, and RENAME is 11 where
    # version 3 has 14. The file handle in front of each name is a fixed 32
    # bytes with no length, so finding these names is what says the walk used
    # the version 2 layout and not the version 3 one. LINK puts a file handle
    # in front of its diropargs, so its name is deliberately not read.
    frames = [
        (rm(rpc_call(0xb01, 100003, 2, 4, diropargs2('hosts'))), True),
        (rm(rpc_call(0xb02, 100003, 2, 9, diropargs2('v2create.txt') + SATTR2)), True),
        (rm(rpc_call(0xb03, 100003, 2, 10, diropargs2('v2gone.tmp'))), True),
        (rm(rpc_call(0xb04, 100003, 2, 11, diropargs2('v2from.dat') + diropargs2('v2to.dat'))), True),
        (rm(rpc_call(0xb05, 100003, 2, 13, diropargs2('v2link') + xdr_opaque(b'/target') + SATTR2)), True),
        (rm(rpc_call(0xb06, 100003, 2, 14, diropargs2('v2dir') + SATTR2)), True),
        (rm(rpc_call(0xb07, 100003, 2, 15, diropargs2('v2olddir'))), True),
        (rm(rpc_call(0xb08, 100003, 2, 12, FH2 + diropargs2('v2hardlink'))), True),
    ]

    return stream('10.3.1.21', '10.3.1.22', 50067, 2049, frames, TS_START + 340)


def sec_nfs3_names():
    # Session 10.3.1.1:50053 -> 10.3.1.2:2049
    # Version 3 calls that name a file: LOOKUP, CREATE, MKDIR, REMOVE and a
    # RENAME, which carries two names. All of them belong in nfs.filename,
    # and the RENAME's second name is the one a parser that stops at the
    # first diropargs3 would miss.
    frames = [
        (rm(rpc_call(0x101, 100003, 3, 3, diropargs3('passwd'))), True),
        (rm(rpc_call(0x102, 100003, 3, 8, diropargs3('newfile.txt') + struct.pack('>I', 0) + SATTR3)), True),
        (rm(rpc_call(0x103, 100003, 3, 9, diropargs3('subdir') + SATTR3)), True),
        (rm(rpc_call(0x104, 100003, 3, 12, diropargs3('scratch.tmp'))), True),
        (rm(rpc_call(0x105, 100003, 3, 14, diropargs3('before.dat') + diropargs3('after.dat'))), True),
        (rm(rpc_call(0x106, 100003, 3, 1, xdr_opaque(FH))), True),
    ]

    return stream('10.3.1.1', '10.3.1.2', 50053, 2049, frames, TS_START + 60)


def sec_nfs3_authunix():
    # Session 10.3.1.3:50054 -> 10.3.1.4:2049
    # The same LOOKUP behind an AUTH_UNIX credential, which is what real
    # traffic uses. That credential is variable length, so a parser that
    # assumed AUTH_NULL would read the file handle's length out of the middle
    # of it and find no name at all.
    cred = (struct.pack('>I', 0x5f000000) + xdr_opaque(b'workstation') +
            struct.pack('>III', 1000, 1000, 2) + struct.pack('>II', 1000, 4))

    frames = [
        (rm(rpc_call(0x201, 100003, 3, 3, diropargs3('shadow'), cred=cred)), True),
        (rm(rpc_call(0x202, 100003, 3, 6, xdr_opaque(FH) + struct.pack('>QI', 0, 4096))), True),
    ]

    return stream('10.3.1.3', '10.3.1.4', 50054, 2049, frames, TS_START + 80)


def sec_nfs_versions():
    # Session 10.3.1.5:50055 -> 10.3.1.6:2049
    # One call of each version, because the procedure numbering differs: 4 is
    # LOOKUP in version 2 and ACCESS in version 3, and version 4 wraps every
    # operation in a COMPOUND. The version 5 call records its numbers with no
    # name, the same way a procedure outside the tables does.
    frames = [
        (rm(rpc_call(0x301, 100003, 2, 4, bytes(32) + xdr_opaque(b'v2name'))), True),
        (rm(rpc_call(0x302, 100003, 3, 4, xdr_opaque(FH) + struct.pack('>I', 0x3f))), True),
        (rm(rpc_call(0x303, 100003, 4, 1,
                     xdr_opaque(b'arkime') + struct.pack('>III', 1, 1, 24))), True),
        (rm(rpc_call(0x304, 100003, 5, 7, bytes(8))), True),
    ]

    return stream('10.3.1.5', '10.3.1.6', 50055, 2049, frames, TS_START + 100)


def sec_nfs_udp():
    # Session 10.3.1.7:50056 -> 10.3.1.8:2049
    # NFS over UDP, where one datagram is one message with no record marking
    # in front of it.
    pkts = [
        udp('10.3.1.7', '10.3.1.8', CMAC, SMAC, 50056, 2049,
            rpc_call(0x401, 100003, 3, 3, diropargs3('udpfile'))),
        udp('10.3.1.7', '10.3.1.8', CMAC, SMAC, 50056, 2049,
            rpc_call(0x402, 100003, 3, 1, xdr_opaque(FH))),
    ]

    return records(pkts, TS_START + 120)


def chunks(payload, size, fromClient):
    """One payload spread over several segments, so a parser has to carry its
    framing across calls instead of seeing a whole record at once."""
    return [(payload[i:i + size], fromClient) for i in range(0, len(payload), size)]


def sec_nfs3_bigwrite():
    # Session 10.3.1.11:50058 -> 10.3.1.12:2049
    # A WRITE whose record is far longer than anything worth buffering, split
    # over segments, then a rejected reply too short to hold a call header,
    # then a LOOKUP. Both of the first two end a parser that insists on
    # holding a whole record or on every record being long enough to hold a
    # call, and either way the LOOKUP's name is the one that goes missing.
    write = rpc_call(0x601, 100003, 3, 7,
                     xdr_opaque(FH) + struct.pack('>QII', 0, 32768, 0) + xdr_opaque(b'A' * 32768))

    frames = chunks(rm(write), 1460, True)
    # A rejected reply: msg_type 1, reply_stat 1 (MSG_DENIED), reject_stat 1
    # (AUTH_ERROR) and an auth_stat. Twenty bytes, the shortest reply RFC 5531
    # allows, and shorter than the 24 a record needs to hold a call header.
    frames.append((rm(struct.pack('>IIIII', 0x601, 1, 1, 1, 1)), False))
    frames.append((rm(rpc_call(0x602, 100003, 3, 3, diropargs3('after-big.dat'))), True))

    return stream('10.3.1.11', '10.3.1.12', 50058, 2049, frames, TS_START + 160)


def sec_iscsi_bigdata():
    # Session 10.3.0.7:50059 -> 10.3.0.8:3260
    # A login that names both ends, then a 64KB SCSI Data In spread over
    # segments, then a SCSI Command. The data PDU is longer than any buffer
    # worth keeping, and the command's LUN after it is what a parser that
    # gives up on a long PDU never sees.
    data_in = bhs(0x25, 65536) + b'\xa5' * 65536

    frames = [
        (pdu(0x03, ['InitiatorName=iqn.2026-01.org.arkime:big',
                    'TargetName=iqn.2026-01.org.arkime:vol9']), True),
        (pdu(0x23, ['TargetAlias=big-volume'], status=0x0000), False),
        (pdu(0x01, lun=7), True),
    ]
    frames += chunks(data_in, 1460, False)
    frames.append((pdu(0x01, lun=9), True))

    return stream('10.3.0.7', '10.3.0.8', 50059, 3260, frames, TS_START + 180)


def sec_nfs3_fragments():
    # Session 10.3.1.13:50060 -> 10.3.1.14:2049
    # A GETATTR to get the session classified, then a message split over two
    # record marking fragments, then a real LOOKUP. The tail fragment starts
    # in the middle of its message, nowhere near an xid, but its bytes read as
    # a perfectly good LOOKUP for ghost.dat. That name is what a parser that
    # reads a header off the front of every record finds, and it is not in
    # this traffic at all.
    head = struct.pack('>I', 0x100) + bytes(0x100)
    tail = rm(rpc_call(0x999, 100003, 3, 3, diropargs3('ghost.dat')))

    frames = [
        (rm(rpc_call(0x701, 100003, 3, 1, xdr_opaque(FH))), True),
        (head + tail, True),
        (rm(rpc_call(0x702, 100003, 3, 3, diropargs3('real.dat'))), True),
    ]

    return stream('10.3.1.13', '10.3.1.14', 50060, 2049, frames, TS_START + 200)


def sec_iscsi_lun():
    # Session 10.3.0.9:50061 -> 10.3.0.10:3260
    # Bytes 8 to 15 of a header are only sometimes a LUN. A SCSI Response
    # leaves them reserved, a Data In fills them in only with the Acknowledge
    # bit set, and a Data Out only when it answers an R2T and so carries a
    # Target Transfer Tag. The reserved ones here are all zero, as they are on
    # a wire, and must not come out as LUN 0. The login offers both digests
    # and is turned down, so nothing after it carries one: a parser that took
    # the offer for the answer loses the framing at the first command.
    frames = [
        (pdu(0x03, ['InitiatorName=iqn.2026-01.org.arkime:lun',
                    'TargetName=iqn.2026-01.org.arkime:vol4',
                    'HeaderDigest=CRC32C,None',
                    'DataDigest=CRC32C,None']), True),
        (pdu(0x23, ['HeaderDigest=None', 'DataDigest=None'], status=0x0000), False),
        (pdu(0x01, lun=4), True),
        (pdu(0x25), False),                                   # no A bit: reserved
        (pdu(0x21), False),                                   # always reserved
        (pdu(0x05, ttt=0xffffffff), True),                    # unsolicited: reserved
        (pdu(0x31, lun=4, ttt=0x1234, ddtl=8192), False),      # R2T
        (pdu(0x05, lun=6, ttt=0x1234), True),                 # answers the R2T
        (pdu(0x25, lun=8, flags=0xc0), False),                # A bit
        # A vendor specific opcode has no name and nothing worth reading, but
        # it is framed like any other PDU. Stepped over, the command behind
        # it is still read; taken for something that isn't iSCSI, it is not.
        # There are two ranges of them, one in each half of the opcode space.
        (pdu(0x1c, ['X-vendor=blob']), True),
        (pdu(0x3e, ['X-vendor=other']), False),
        (pdu(0x01, lun=10), True),
    ]

    return stream('10.3.0.9', '10.3.0.10', 50061, 3260, frames, TS_START + 220)


def sec_iscsi_discovery():
    # Session 10.3.0.11:50062 -> 10.3.0.12:3260
    # A discovery session: SendTargets=All answered with 200 targets, a text
    # data segment far past the 8192 bytes kept of one, spread over segments.
    # The names at the front of it are still read, the ones at the back are
    # not, and the logout behind it shows the framing held.
    targets = []
    for i in range(200):
        targets.append('TargetName=iqn.2026-01.org.arkime:disc%03d' % i)
        targets.append('TargetAddress=10.9.%d.%d:3260,1' % (i // 250, i % 250 + 1))

    frames = [
        (pdu(0x03, ['InitiatorName=iqn.2026-01.org.arkime:finder',
                    'SessionType=Discovery',
                    'AuthMethod=CHAP,None']), True),
        (pdu(0x23, ['AuthMethod=CHAP'], status=0x0000), False),
        (pdu(0x04, ['SendTargets=All']), True),
    ]
    frames += chunks(pdu(0x24, targets), 1460, False)

    # More of the answer in two Text Responses, the first with the Continue
    # bit, and a name split across them. Neither half of that name is one:
    # only the whole pair in front of it and the alias behind it are kept.
    head = b'TargetName=iqn.2026-01.org.arkime:whole\x00TargetName=iqn.2026-01.org.arkime:spl'
    tail = b'it\x00TargetAlias=after-split\x00'
    frames += [(segment(0x24, head, flags=0x40), False), (segment(0x24, tail, flags=0x80), False)]

    frames += [(pdu(0x06), True), (pdu(0x26), False)]

    return stream('10.3.0.11', '10.3.0.12', 50062, 3260, frames, TS_START + 240)


def sec_iscsi_digests():
    # Session 10.3.0.13:50063 -> 10.3.0.14:3260
    # A login that settles on both digests, which every PDU after it then
    # carries: four bytes behind the header, and four more behind the data
    # when there is any. Each digest here starts with a byte that reads as a
    # SCSI Command, so a parser that doesn't step over them finds an opcode,
    # reads a LUN out of the real header's lengths, and is lost from there.
    # The LUN of the last command is what it never reaches.
    digest = b'\x01\x80\x00\x00'

    frames = [
        (pdu(0x03, ['InitiatorName=iqn.2026-01.org.arkime:crc',
                    'TargetName=iqn.2026-01.org.arkime:vol11',
                    'HeaderDigest=CRC32C,None',
                    'DataDigest=CRC32C,None']), True),
        (pdu(0x23, ['HeaderDigest=CRC32C', 'DataDigest=CRC32C'], status=0x0000), False),
        (bhs(0x01, lun=11) + digest, True),
        (bhs(0x25, 6) + digest + b'\xa5' * 6 + b'\x00\x00' + digest, False),
        (bhs(0x04, 16) + digest + b'SendTargets=All\x00' + digest, True),
        (bhs(0x24, 43) + digest + b'TargetName=iqn.2026-01.org.arkime:afterdig\x00' + b'\x00' + digest, False),
    ]

    # A text data segment of 8192 bytes, the most there is by default, whose
    # last pair ends on its last byte. The header digest pushes the segment
    # four bytes later, and a parser that keeps a fixed length from the start
    # of the PDU loses the end of that pair.
    last = b'TargetName=iqn.2026-01.org.arkime:lastpair\x00'
    frames += chunks(segment(0x24, filler(8192 - len(last)) + last, digest=digest), 1460, False)
    frames.append((bhs(0x01, lun=12) + digest, True))

    return stream('10.3.0.13', '10.3.0.14', 50063, 3260, frames, TS_START + 260)


def sec_iscsi_vendor_only():
    # Session 10.3.0.15:50068 -> 10.3.0.16:3260
    # Something else on port 3260. A BHS has no version and no magic, just an
    # opcode and some lengths, so the opcode is all there is to classify on:
    # a session has to open with a named one to be taken for iSCSI. Both ends
    # here open with a vendor specific opcode, which is framed like a PDU but
    # named nothing, so neither direction classifies and the login behind
    # them is never reached. Nothing in this session is iSCSI.
    frames = [
        (pdu(0x3c, ['X-vendor=one']), True),
        (pdu(0x3e, ['X-vendor=two']), False),
        (pdu(0x03, ['InitiatorName=iqn.2026-01.org.arkime:notiscsi',
                    'TargetName=iqn.2026-01.org.arkime:vol13']), True),
        (pdu(0x23, ['TargetAlias=not-iscsi'], status=0x0000), False),
        (pdu(0x01, lun=14), True),
    ]

    return stream('10.3.0.15', '10.3.0.16', 50068, 3260, frames, TS_START + 360)


def sec_nfs3_utf8():
    # Session 10.3.1.15:50064 -> 10.3.1.16:2049
    # File names are UTF-8 more often than not. The first two are kept whole.
    # The third is not UTF-8 and the fourth has a control character in it,
    # which is what a walk that has lost its place turns up, so neither is.
    frames = [
        (rm(rpc_call(0x801, 100003, 3, 3, diropargs3('r\u00e9sum\u00e9.pdf'))), True),
        (rm(rpc_call(0x802, 100003, 3, 3, diropargs3('\u62a5\u544a.docx'))), True),
        (rm(rpc_call(0x803, 100003, 3, 3, diropargs3(b'bad\xff\xfename'))), True),
        (rm(rpc_call(0x804, 100003, 3, 3, diropargs3(b'ctl\x01name'))), True),
    ]

    return stream('10.3.1.15', '10.3.1.16', 50064, 2049, frames, TS_START + 280)


def sec_nfs3_hugewrite():
    # Session 10.3.1.17:50065 -> 10.3.1.18:2049
    # A WRITE of four megabytes, the most any server allows, so its record is
    # that and its headers. Only the first few segments of it are here, the
    # capture having stopped short, which is all that is needed: the call is
    # read from the front of the record, and what matters is that a record
    # this long is still taken for RPC instead of for lost framing.
    count = 4 * 1024 * 1024
    write = rpc_call(0x901, 100003, 3, 7, xdr_opaque(FH) + struct.pack('>QII', 0, count, 0))
    marker = struct.pack('>I', 0x80000000 | (len(write) + 4 + count))

    frames = chunks(marker + write + struct.pack('>I', count) + b'B' * 4096, 1460, True)

    return stream('10.3.1.17', '10.3.1.18', 50065, 2049, frames, TS_START + 300)


def sec_rpc_lostframing():
    # Session 10.3.1.19:50066 -> 10.3.1.20:2049
    # A GETATTR, then a record marker claiming a gigabyte, which no record
    # is. That is the framing lost, and it gets the session tagged and the
    # parser stopped: the LOOKUP behind it must not be read from wherever in
    # the stream it happens to sit.
    frames = [
        (rm(rpc_call(0xa01, 100003, 3, 1, xdr_opaque(FH))), True),
        (struct.pack('>I', 0x80000000 | 0x40000000) + bytes(64), True),
        (rm(rpc_call(0xa02, 100003, 3, 3, diropargs3('lost.dat'))), True),
    ]

    return stream('10.3.1.19', '10.3.1.20', 50066, 2049, frames, TS_START + 320)


def sec_mount_rpc():
    # Session 10.3.1.9:50057 -> 10.3.1.10:2049
    # The mount program, 100005, which has no sub parser. RPC still names the
    # program and tags the session, and nothing tries to read NFS out of it.
    frames = [(rm(rpc_call(0x501, 100005, 3, 1, xdr_opaque(b'/export/home'))), True)]

    return stream('10.3.1.9', '10.3.1.10', 50057, 2049, frames, TS_START + 140)


SECTIONS = [
    sec_iscsi_login,
    sec_iscsi_noauth,
    sec_iscsi_authfail,
    sec_nfs2_names,
    sec_nfs3_names,
    sec_nfs3_authunix,
    sec_nfs_versions,
    sec_nfs_udp,
    sec_mount_rpc,
    sec_nfs3_bigwrite,
    sec_iscsi_bigdata,
    sec_nfs3_fragments,
    sec_iscsi_lun,
    sec_iscsi_discovery,
    sec_iscsi_digests,
    sec_iscsi_vendor_only,
    sec_nfs3_utf8,
    sec_nfs3_hugewrite,
    sec_rpc_lostframing,
]


def main():
    outpath = sys.argv[1] if len(sys.argv) > 1 else 'pcap/storage_synthetic.pcap'
    out = struct.pack('<IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 65535, 1)
    for section in SECTIONS:
        out += section()
    with open(outpath, 'wb') as f:
        f.write(out)
    print('Created ' + outpath)


if __name__ == '__main__':
    main()
