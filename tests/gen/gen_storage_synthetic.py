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


def bhs(opcode, dsl=0, lun=0, status=None):
    """A 48 byte Basic Header Segment: the opcode, the lengths, little else.

    A Login Command carries the immediate bit, and both halves of a login
    transit from the security stage to the operational one: T set with a next
    stage above the current one. Anything else is a malformed login."""
    login = opcode in (0x03, 0x23)
    b = bytearray(48)
    b[0] = opcode | (0x40 if opcode == 0x03 else 0)
    b[1] = 0x81 if login else 0x80
    b[5] = (dsl >> 16) & 0xff
    b[6] = (dsl >> 8) & 0xff
    b[7] = dsl & 0xff
    b[9] = lun
    if status is not None:
        b[36] = (status >> 8) & 0xff
        b[37] = status & 0xff
    return bytes(b)


def pdu(opcode, pairs=None, lun=0, status=None):
    """A PDU whose data segment is NUL separated key=value text, padded to 4."""
    seg = b''.join(p.encode() + b'\x00' for p in (pairs or []))
    pad = -len(seg) % 4
    return bhs(opcode, len(seg), lun, status) + seg + b'\x00' * pad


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
    # finding, then reads and writes a LUN. Only the PDUs whose header really
    # carries a LUN should set iscsi.lun: a login puts a session id in those
    # same bytes 8 to 15, and that must not turn into one.
    loginReq = pdu(0x03, ['InitiatorName=iqn.2000-01.com.example:host7',
                          'TargetName=iqn.2000-01.com.example:vol1',
                          'AuthMethod=None'])
    loginRsp = pdu(0x23, ['AuthMethod=None', 'TargetAlias=vol1-primary'], status=0x0000)

    frames = [(loginReq, True), (loginRsp, False),
              (pdu(0x01, lun=3), True), (pdu(0x25, lun=3), False),
              (pdu(0x21, lun=3), False), (pdu(0x06), True), (pdu(0x26), False)]

    return stream('10.3.0.3', '10.3.0.4', 50051, 3260, frames, TS_START + 20)


def sec_iscsi_authfail():
    # Session 10.3.0.5:50052 -> 10.3.0.6:3260
    # A login refused for bad credentials, with a reject behind it. The status
    # name is what makes a failed login findable.
    loginReq = pdu(0x03, ['InitiatorName=iqn.2000-01.com.example:rogue',
                          'TargetName=iqn.2000-01.com.example:vol1',
                          'CHAP_N=wronguser'])

    frames = [(loginReq, True), (pdu(0x23, status=0x0201), False), (pdu(0x3f), False)]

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
    return xdr_opaque(fh) + xdr_opaque(name.encode())


# sattr3 with nothing set: a mode, uid, gid, size, atime and mtime, each a
# word saying it is not being set
SATTR3 = bytes(24)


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
    sec_nfs3_names,
    sec_nfs3_authunix,
    sec_nfs_versions,
    sec_nfs_udp,
    sec_mount_rpc,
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
