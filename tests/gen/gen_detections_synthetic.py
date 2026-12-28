#!/usr/bin/env python3
# Copyright Andy Wick
# SPDX-License-Identifier: Apache-2.0
"""Write tests/pcap/arkime_detections_synthetic.pcap, traffic that sets off every default detection
in capture/detections/default and some near misses, for tests/detections-default.t.

  198.51.100.7 -> 10.20.0.5:445    SMB2 from the internet, exposed-remote-access
  198.51.100.8 -> 10.20.0.6:3389   RDP from the internet, exposed-remote-access
  198.51.100.9 -> 10.20.0.6:443    SMB2 negotiate the server resets, a scanner's probe, nothing
  198.51.100.9 -> 10.20.0.6:443    RDP connection request the server resets, nothing
  10.20.0.9    -> 10.20.0.5:445    internal SMB, nothing
  10.20.0.9    -> 203.0.113.9:445  SMB to the internet, smb-to-internet
  10.20.0.9    -> 203.0.113.5:80   executable from Host: 203.0.113.5, exe-from-ip sample
  10.20.0.9    -> 203.0.113.6:80   executable from Host: download.example.com, nothing
  10.20.0.9    -> 203.0.113.5:80   html from Host: 203.0.113.5, nothing
  10.20.0.10   -> 203.0.113.10:80  PIE ELF from Host: 203.0.113.10, exe-from-ip sample
  10.20.0.10   -> 203.0.113.11:80  Delivery Optimization from a Microsoft Connected Cache node, nothing
  10.20.0.10   -> 203.0.113.11:80  the Delivery Optimization user agent alone, exe-from-ip sample
  10.20.0.10   -> 10.20.0.40:80    executable from internal Host: 10.20.0.40, nothing
  10.20.0.11   -> 10.20.0.1:53     DNS relay-7.net.anydesk.com, remote-access-service
  10.20.0.11   -> 10.20.0.1:53     DNS notanydesk.com, nothing
  10.20.0.12   -> 203.0.113.7:80   Host: quiet-lake-1234.trycloudflare.com, remote-access-service
  10.20.0.12   -> 203.0.113.8:80   Host: trycloudflare.com.example.net, nothing
  10.20.0.21   -> 10.20.0.5:445    SMB2 svcctl CreateServiceW over a pipe ioctl and its reply, remote-execution
  10.20.0.22   -> 10.20.0.5:445    SMB2 efsrpc over pipe writes, auth-coercion
  10.20.0.23   -> 10.20.0.5:445    SMB1 atsvc NetrJobAdd over WRITE_ANDX and TransactNmPipe and its reply, remote-execution
  10.20.0.24   -> 10.20.0.5:445    SMB2 file writes, one holding svcctl calls, another ioctl and a srvsvc bind, nothing
  10.20.0.25   -> 10.20.0.5:445    SMB2 svcctl and lsarpc pipes, lsarpc's opnum 44 isn't svcctl's, nothing
  10.20.0.26   -> 10.20.0.5:445    SMB2 svcctl on a tree whose connect capture didn't see, remote-execution
  10.20.0.27   -> 10.20.0.5:445    SMB1 IPC$ and data connects with the same MID, svcctl calls in a data share file, nothing
  10.20.0.28   -> 10.20.0.5:445    SMB2 IPC$ tree 1 of one login, svcctl calls in a file on another login's tree 1, nothing
  10.20.0.29   -> 10.20.0.5:445    SMB2 svcctl on the ninth context of a bind, remote-execution
  10.20.0.30   -> 10.20.0.5:445    SMB1 srvsvc bind and its bind_ack over READ_ANDX, nothing
  10.20.0.31   -> 10.20.0.32:80    HTTP basic auth, cleartext-credentials
  10.20.0.33   -> 10.20.0.5:445    SMB1 negotiating NT LM 0.12, smb1
  10.20.0.35   -> 203.0.113.21:50050 the default Cobalt Strike teamserver certificate subject, cobaltstrike-cert
  10.20.0.36   -> 203.0.113.22:443 a leaf certificate issued in the name of a compromised eMudhra intermediate, compromised-ca
  10.20.0.37   -> 203.0.113.23:443 that leaf and the real EM DV TLS CA - G3B intermediate, compromised-ca

The Cobalt Strike certificate was made with keytool, as the teamserver script does:
  keytool -genkey -keyalg EC -groupname secp256r1 -validity 36500 -dname "CN=Major Cobalt Strike,
      OU=AdvancedPenTesting, O=cobaltstrike, L=Somewhere, S=Cyberspace, C=Earth"
The leaf was made with keytool -gencert from a new key named "CN=EM DV TLS CA - G3B, O=eMudhra BV, C=NL".
EM_REAL is eMudhra's real EM DV TLS CA - G3B, sha256 42c4accd12c4f595..., from
https://emudhra.we-have-a-problem.com/impacted-intermediates.json, see https://bugzilla.mozilla.org/show_bug.cgi?id=2083449
"""
import os
import socket
import struct
import sys
import uuid

MAC_A = bytes.fromhex('020000000001')
MAC_B = bytes.fromhex('020000000002')


def csum(data):
    if len(data) % 2:
        data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    s = (s >> 16) + (s & 0xffff)
    s += s >> 16
    return ~s & 0xffff


def ip4(src, dst, proto, payload):
    hdr = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + len(payload), 0, 0, 64, proto, 0,
                      socket.inet_aton(src), socket.inet_aton(dst))
    hdr = hdr[:10] + struct.pack('>H', csum(hdr)) + hdr[12:]
    return hdr + payload


def l4sum(src, dst, proto, seg):
    pseudo = socket.inet_aton(src) + socket.inet_aton(dst) + struct.pack('>BBH', 0, proto, len(seg))
    return csum(pseudo + seg)


def tcp(src, dst, sport, dport, seq, ack, flags, data=b''):
    seg = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, 5 << 4, flags, 65535, 0, 0) + data
    seg = seg[:16] + struct.pack('>H', l4sum(src, dst, 6, seg)) + seg[18:]
    return ip4(src, dst, 6, seg)


def udp(src, dst, sport, dport, data):
    seg = struct.pack('>HHHH', sport, dport, 8 + len(data), 0) + data
    seg = seg[:6] + struct.pack('>H', l4sum(src, dst, 17, seg)) + seg[8:]
    return ip4(src, dst, 17, seg)


packets = []
clock = [1765000000.0]
ports = [40000]


def add(src_mac, dst_mac, pkt):
    clock[0] += 0.01
    packets.append((clock[0], dst_mac + src_mac + b'\x08\x00' + pkt))


def conversation(cli, srv, dport, *msgs):
    """msgs alternate client then server"""
    ports[0] += 1
    sp = ports[0]
    c, s = 1001, 5001
    SYN, ACK, PSH, FIN = 0x02, 0x10, 0x08, 0x01
    add(MAC_A, MAC_B, tcp(cli, srv, sp, dport, c - 1, 0, SYN))
    add(MAC_B, MAC_A, tcp(srv, cli, dport, sp, s - 1, c, SYN | ACK))
    add(MAC_A, MAC_B, tcp(cli, srv, sp, dport, c, s, ACK))
    for i, msg in enumerate(msgs):
        if i % 2 == 0:
            add(MAC_A, MAC_B, tcp(cli, srv, sp, dport, c, s, PSH | ACK, msg))
            c += len(msg)
        else:
            add(MAC_B, MAC_A, tcp(srv, cli, dport, sp, s, c, PSH | ACK, msg))
            s += len(msg)
    add(MAC_A, MAC_B, tcp(cli, srv, sp, dport, c, s, FIN | ACK))
    add(MAC_B, MAC_A, tcp(srv, cli, dport, sp, s, c + 1, FIN | ACK))
    add(MAC_A, MAC_B, tcp(cli, srv, sp, dport, c + 1, s + 1, ACK))


def probe(cli, srv, dport, msg):
    """The client sends msg and the server only resets"""
    ports[0] += 1
    sp = ports[0]
    c, s = 1001, 5001
    SYN, ACK, PSH, RST = 0x02, 0x10, 0x08, 0x04
    add(MAC_A, MAC_B, tcp(cli, srv, sp, dport, c - 1, 0, SYN))
    add(MAC_B, MAC_A, tcp(srv, cli, dport, sp, s - 1, c, SYN | ACK))
    add(MAC_A, MAC_B, tcp(cli, srv, sp, dport, c, s, ACK))
    add(MAC_A, MAC_B, tcp(cli, srv, sp, dport, c, s, PSH | ACK, msg))
    add(MAC_B, MAC_A, tcp(srv, cli, dport, sp, s, c + len(msg), RST | ACK))


def dns_name(name):
    return b''.join(bytes([len(p)]) + p.encode() for p in name.split('.')) + b'\0'


def dns(cli, name):
    ports[0] += 1
    qid = ports[0] & 0xffff
    q = dns_name(name) + struct.pack('>HH', 1, 1)
    add(MAC_A, MAC_B, udp(cli, '10.20.0.1', ports[0], 53, struct.pack('>HHHHHH', qid, 0x0100, 1, 0, 0, 0) + q))
    a = b'\xc0\x0c' + struct.pack('>HHIH', 1, 1, 60, 4) + socket.inet_aton('203.0.113.50')
    add(MAC_B, MAC_A, udp('10.20.0.1', cli, 53, ports[0], struct.pack('>HHHHHH', qid, 0x8180, 1, 1, 0, 0) + q + a))


def netbios(data):
    return b'\x00' + len(data).to_bytes(3, 'big') + data


def http(host, path, ctype, body, ua='test'):
    req = ('GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: %s\r\n\r\n' % (path, host, ua)).encode()
    resp = ('HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Length: %d\r\n\r\n' % (ctype, len(body))).encode() + body
    return req, resp


NDR = '8a885d04-1ceb-11c9-9fe8-08002b104860'


def dce_bind(iface, major, ctx_id=0, more=()):
    """more is (ctx_id, iface, major) of the contexts before this one"""
    ctxs = list(more) + [(ctx_id, iface, major)]
    ctx = b''.join(struct.pack('<HBB', c, 1, 0) + uuid.UUID(i).bytes_le + struct.pack('<HH', m, 0) + uuid.UUID(NDR).bytes_le + struct.pack('<I', 2) for c, i, m in ctxs)
    body = struct.pack('<HHIB3x', 4280, 4280, 0, len(ctxs)) + ctx
    return struct.pack('<BBBB4sHHI', 5, 0, 11, 3, b'\x10\0\0\0', 16 + len(body), 0, 1) + body


def dce_request(opnum, stub, ctx_id=0):
    body = struct.pack('<IHH', len(stub), ctx_id, opnum) + stub
    return struct.pack('<BBBB4sHHI', 5, 0, 0, 3, b'\x10\0\0\0', 16 + len(body), 0, 2) + body


def dce_bind_ack():
    body = struct.pack('<HHIH', 4280, 4280, 0x1234, 0) + b'\0\0' + struct.pack('<B3x', 1) + b'\0' * 24
    return struct.pack('<BBBB4sHHI', 5, 0, 12, 3, b'\x10\0\0\0', 16 + len(body), 0, 1) + body


def dce_response(stub, ctx_id=0):
    body = struct.pack('<IHBB', len(stub), ctx_id, 0, 0) + stub
    return struct.pack('<BBBB4sHHI', 5, 0, 2, 3, b'\x10\0\0\0', 16 + len(body), 0, 2) + body


PIPE = b'\x11' * 16


def smb2(cmd, body, tid=1, mid=1, flags=0, sid=1):
    return netbios(b'\xfeSMB' + struct.pack('<HHIHHIIQIIQ16s', 64, 1, 0, cmd, 1, flags, 0, mid, 0, tid, sid, b'') + body)


def smb2_tree(path, tid, mid, sid=1):
    """a tree connect and its response"""
    path = path.encode('utf-16-le')
    req = smb2(0x03, struct.pack('<HHHH', 9, 0, 64 + 8, len(path)) + path, tid=0, mid=mid, sid=sid)
    rsp = smb2(0x03, struct.pack('<HBBIII', 16, 2, 0, 0, 0, 0x1f01ff), tid=tid, mid=mid, flags=1, sid=sid)
    return req, rsp


def smb2_write(data, tid=5, fid=PIPE, sid=1):
    return smb2(0x09, struct.pack('<HHIQ16sIIHHI', 49, 64 + 48, len(data), 0, fid, 0, 0, 0, 0, 0) + data, tid=tid, sid=sid)


def smb2_ioctl(ctl, data, tid=5, fid=PIPE, sid=1):
    return smb2(0x0b, struct.pack('<HHI16sIIIIIIII', 57, 0, ctl, fid, 64 + 56, len(data), 0, 0, 0, 1024, 1, 0) + data, tid=tid, sid=sid)


def smb2_ioctl_rsp(ctl, data, tid=5, fid=PIPE, sid=1):
    return smb2(0x0b, struct.pack('<HHI16sIIIIII', 49, 0, ctl, fid, 64 + 48, 0, 64 + 48, len(data), 0, 0) + data, tid=tid, flags=1, sid=sid)


def smb1(cmd, words, data, tid=1, mid=1, flags=0x18):
    return netbios(b'\xffSMB' + struct.pack('<BIBHH8sHHHHH', cmd, 0, flags, 0x0001, 0, b'', 0, tid, 1, 1, mid) + bytes([len(words) // 2]) + words + struct.pack('<H', len(data)) + data)


def smb1_tree(path, tid, mid):
    """a tree connect andx and its response"""
    req = smb1(0x75, struct.pack('<BBHHH', 0xff, 0, 0, 0, 1), b'\0' + path.encode() + b'\0?????\0', tid=0, mid=mid)
    rsp = smb1(0x75, struct.pack('<BBHH', 0xff, 0, 0, 1), b'IPC\0', tid=tid, mid=mid, flags=0x98)
    return req, rsp


def smb1_write_andx(data, tid=6):
    data = struct.pack('<H', len(data)) + data  # raw mode pipe writes start with the length
    words = struct.pack('<BBHHIIHHHHHI', 0xff, 0, 0, 0x4000, 0, 0, 0x000c, len(data), 0, len(data), 32 + 1 + 28 + 2 + 1, 0)
    return smb1(0x2f, words, b'\0' + data, tid=tid)


def smb1_transact_nmpipe(data, tid=6):
    name = b'\\PIPE\\\0'
    offset = 32 + 1 + 32 + 2 + len(name)
    pad = offset % 4 and 4 - offset % 4
    words = struct.pack('<HHHHBBHIHHHHHBBHH', 0, len(data), 0, 1024, 0, 0, 0, 0, 0, 0, offset + pad, len(data), offset + pad, 2, 0, 0x26, 0x4000)
    return smb1(0x25, words, name + b'\0' * pad + data, tid=tid)


def smb1_read_andx_rsp(data, tid=6):
    offset = 32 + 1 + 24 + 2 + 1  # one pad byte
    words = struct.pack('<BBHHHHHH10s', 0xff, 0, 0, 0xffff, 0, 0, len(data), offset, b'')
    return smb1(0x2e, words, b'\0' + data, tid=tid, flags=0x98)


def smb1_transact_rsp(data, tid=6):
    offset = 32 + 1 + 20 + 2
    pad = offset % 4 and 4 - offset % 4
    words = struct.pack('<HHHHHHHHHBB', 0, len(data), 0, 0, offset + pad, 0, len(data), offset + pad, 0, 0, 0)
    return smb1(0x25, words, b'\0' * pad + data, tid=tid, flags=0x98)


SVCCTL = '367abb81-9844-35f1-ad32-98f038001003'
EFSRPC = 'c681d488-d850-11d0-8c52-00c04fd90f7e'
ATSVC = '1ff70682-0a51-30e8-076d-740be8cee98b'
SRVSVC = '4b324fc8-1670-01d3-1278-5a47bf6ee188'
LSARPC = '12345778-1234-abcd-ef00-0123456789ab'
PIPE_TRANSCEIVE = 0x0011c017
FSCTL_GET_REPARSE = 0x000900a8

CS_CERT = bytes.fromhex(
    '30820232308201d8a0030201020209008481823fdc6c2d80300a06082a8648ce3d04030330818b310e300c0603550406'
    '13054561727468311330110603550408130a437962657273706163653112301006035504071309536f6d657768657265'
    '31153013060355040a130c636f62616c74737472696b65311b3019060355040b1312416476616e63656450656e546573'
    '74696e67311c301a060355040313134d616a6f7220436f62616c7420537472696b653020170d32353031303132333434'
    '31305a180f32313234313230383233343431305a30818b310e300c060355040613054561727468311330110603550408'
    '130a437962657273706163653112301006035504071309536f6d65776865726531153013060355040a130c636f62616c'
    '74737472696b65311b3019060355040b1312416476616e63656450656e54657374696e67311c301a060355040313134d'
    '616a6f7220436f62616c7420537472696b653059301306072a8648ce3d020106082a8648ce3d030107034200045850eb'
    '3c93557aed2611d5f677c3c38f708a103b3959c79b38d49e5a1d911ba4e18c6ff8798352f3e12f17f42ceeed96a6dab3'
    '175fa81b11632f4cfa96687ca7a321301f301d0603551d0e04160414418d2a15f1b3c65cddb8b069868b5284fec40cab'
    '300a06082a8648ce3d040303034800304502206759c4650345fa0097f7ec84779f7ba8d93448733928cec51b9bdf6fd4'
    '890314022100eab4a48210def2d5765df799f5fd213794d5ea80c6f1faea81940c9d86242c35'
)

EM_LEAF = bytes.fromhex(
    '308201ae30820155a0030201020208552e7e5df17c36a5300a06082a8648ce3d040303303f310b300906035504061302'
    '4e4c31133011060355040a130a654d7564687261204256311b301906035504031312454d20445620544c53204341202d'
    '20473342301e170d3235313130313233303033315a170d3236313130313233303033315a301b31193017060355040313'
    '106c6f67696e2e6578616d706c652e696e3059301306072a8648ce3d020106082a8648ce3d030107034200047a60f4e2'
    'f1030abbc4222ca73d43349939a37f2d0ac4ed84088b8d4247e9263a0321d6c0829ccdc591cf81ff9f6e6fedb602c1ae'
    'f2daf3b1b9c6d9ccec639e2fa35f305d301d0603551d0e04160414c08af5dba6ee99b814d0e04f9bd5bade8591457a30'
    '1b0603551d110414301282106c6f67696e2e6578616d706c652e696e301f0603551d230418301680147cb3b328c50942'
    '9c3b1df25dda3bd1dd81f143cd300a06082a8648ce3d040303034700304402203817d808f67ba5cfcec1f4f5d31a8bb1'
    '5bd31e7b1c03c5f79ae6f9505983a1b702202f88236f2caa97d5f2f67840cb326245ea36bd19bad95e311598c9f1dbed'
    'd0c6'
)

EM_REAL = bytes.fromhex(
    '30820368308202eea003020102021000a4aee678f23362b4c0e460b772f214300a06082a8648ce3d0403033056310b30'
    '0906035504061302494e31253023060355040a0c1c654d756468726120546563686e6f6c6f67696573204c696d697465'
    '643120301e06035504030c17656d5369676e20526f6f7420544c53204341202d204733301e170d323530343330313535'
    '3430385a170d3430303432383138333030305a303f310b3009060355040613024e4c31133011060355040a0c0a654d75'
    '64687261204256311b301906035504030c12454d20445620544c53204341202d204733423076301006072a8648ce3d02'
    '0106052b8104002203620004e79ed9c04a9773c4735e51111da85ac2bd5e64ab374b80e12cbc2038ec1e4f0e3b812fc9'
    '859e1e67afb04e2f8bc97f7485ba65aa911ee8a4e45b62d5cc03d56be678b3c38cb4dc937ca2460e238453c892935d29'
    'd44f91e15606b63ccedab468a382019630820192301f0603551d23041830168014e13aab217cf1e34d54aed472b7fd8b'
    '5942209054301d0603551d0e04160414e21e2fe71c19390e554b62c120245735248a2514301d0603551d250416301406'
    '082b0601050507030106082b06010505070302305d0603551d20045630543039060b2b06010401838e21010001302a30'
    '2806082b06010505070201161c687474703a2f2f7265706f7369746f72792e656d7369676e2e636f6d300d060b2b0601'
    '0401838e210102643008060667810c010201307506082b0601050507010104693067302406082b060105050730018618'
    '687474703a2f2f6f6373702d622e656d7369676e2e636f6d303f06082b060105050730028633687474703a2f2f726570'
    '6f7369746f72792e656d7369676e2e636f6d2f63657274732f454d4456544c5343414733422e70376330370603551d1f'
    '0430302e302ca02aa0288626687474703a2f2f63726c2e656d7369676e2e636f6d2f3f726f6f74746c73636167332e63'
    '726c300e0603551d0f0101ff04040302010630120603551d130101ff040830060101ff020100300a06082a8648ce3d04'
    '0303036800306502302e6b065e2ea814c27692591c10c5ccba0ea0bf141665691ec220d65734329762facfa0ee41f3ce'
    '21b87582bbdd50b0c2023100c59bcb97151abc6ebd27ac274a30bc5c16ea34842c27a084d9074d39ef383edc5be951bc'
    '82dd9395f25b1e28be28dbca'
)


def tls_record(handshakes):
    return b'\x16\x03\x03' + struct.pack('>H', len(handshakes)) + handshakes


def handshake(htype, body):
    return bytes([htype]) + len(body).to_bytes(3, 'big') + body


def ext(etype, data):
    return struct.pack('>HH', etype, len(data)) + data


def client_hello(sni, ciphers, exts):
    sni_ext = ext(0x0000, struct.pack('>HBH', len(sni) + 3, 0, len(sni)) + sni.encode())
    allexts = sni_ext + b''.join(exts)
    body = (b'\x03\x03' + b'\x11' * 32 + b'\x20' + b'\x22' * 32 + struct.pack('>H', 2 * len(ciphers)) +
            b''.join(struct.pack('>H', c) for c in ciphers) + b'\x01\x00' + struct.pack('>H', len(allexts)) + allexts)
    return b'\x16\x03\x01' + struct.pack('>H', len(body) + 4) + handshake(1, body)


def server_cert(*ders):
    hello = handshake(2, b'\x03\x03' + b'\x33' * 32 + b'\x00' + b'\xc0\x2b' + b'\x00' + b'\x00\x00')
    certs = b''.join(len(der).to_bytes(3, 'big') + der for der in ders)
    return tls_record(hello + handshake(11, len(certs).to_bytes(3, 'big') + certs) + handshake(14, b''))


OTHER_HELLO = client_hello('example.net', [0x1301, 0xc02f], [ext(0x002b, b'\x02\x03\x03')])


def smb1_negotiate():
    dialects = b''.join(b'\x02' + d + b'\0' for d in [b'PC NETWORK PROGRAM 1.0', b'LANMAN1.0', b'NT LM 0.12'])
    req = smb1(0x72, b'', dialects)
    rsp = netbios(b'\xffSMB' + struct.pack('<BIBHH8sHHHHH', 0x72, 0, 0x98, 0x0001, 0, b'', 0, 1, 1, 1, 1) + b'\x11' +
                  struct.pack('<HBHHIIIIQhB', 2, 3, 50, 1, 4356, 65536, 0, 0x8000e3fd, 0, 0, 8) + struct.pack('<H', 8) + b'\0' * 8)
    return req, rsp


SMB_REQ = netbios(b'\xfeSMB\x40\x00' + b'\x00' * 58 + b'\x24\x00\x01\x00\x01\x00\x00\x00' + b'\x00' * 28 + b'\x02\x02')
SMB_RESP = netbios(b'\xfeSMB\x40\x00' + b'\x00' * 6 + b'\x00\x00\x01\x00' + b'\x01\x00\x00\x00' + b'\x00' * 44 + b'\x41\x00\x01\x00\x02\x02' + b'\x00' * 58)
RDP_REQ = b'\x03\x00\x00\x13\x0e\xe0\x00\x00\x00\x00\x00\x01\x00\x08\x00\x03\x00\x00\x00'
RDP_RESP = b'\x03\x00\x00\x13\x0e\xd0\x00\x00\x12\x34\x00\x02\x00\x08\x00\x02\x00\x00\x00'
EXE = b'MZ\x90\x00\x03\x00\x00\x00\x04\x00\x00\x00\xff\xff\x00\x00' + b'\x00' * 48
PIE = b'\x7fELF\x02\x01\x01' + b'\x00' * 9 + struct.pack('<HH', 3, 0x3e) + b'\x00' * 44  # ET_DYN, how PIE executables are built
IPC2 = smb2_tree('\\\\10.20.0.5\\IPC$', 5, 2)
DATA2 = smb2_tree('\\\\10.20.0.5\\data', 7, 3)
IPC1 = smb1_tree('\\\\10.20.0.5\\IPC$', 6, 2)

conversation('198.51.100.7', '10.20.0.5', 445, SMB_REQ, SMB_RESP)
conversation('198.51.100.8', '10.20.0.6', 3389, RDP_REQ, RDP_RESP)
probe('198.51.100.9', '10.20.0.6', 443, SMB_REQ)
probe('198.51.100.9', '10.20.0.6', 443, RDP_REQ)
conversation('10.20.0.9', '10.20.0.5', 445, SMB_REQ, SMB_RESP)
conversation('10.20.0.9', '203.0.113.9', 445, SMB_REQ, SMB_RESP)
conversation('10.20.0.9', '203.0.113.5', 80, *http('203.0.113.5', '/update.exe', 'application/octet-stream', EXE))
conversation('10.20.0.9', '203.0.113.6', 80, *http('download.example.com', '/setup.exe', 'application/octet-stream', EXE))
conversation('10.20.0.9', '203.0.113.5', 80, *http('203.0.113.5', '/index.html', 'text/html', b'<html>hi</html>'))
conversation('10.20.0.10', '203.0.113.10', 80, *http('203.0.113.10', '/agent', 'application/octet-stream', PIE))
DO_UA = 'Microsoft-Delivery-Optimization/10.1'
conversation('10.20.0.10', '203.0.113.11', 80, *http('203.0.113.11', '/d/msdownload/update/software/defu/2026/12/am_delta.exe?cacheHostOrigin=3.au.download.windowsupdate.com', 'application/octet-stream', EXE, DO_UA))
conversation('10.20.0.10', '203.0.113.11', 80, *http('203.0.113.11', '/am_delta.exe', 'application/octet-stream', EXE, DO_UA))
conversation('10.20.0.10', '10.20.0.40', 80, *http('10.20.0.40', '/setup.exe', 'application/octet-stream', EXE))
dns('10.20.0.11', 'relay-7.net.anydesk.com')
dns('10.20.0.11', 'notanydesk.com')
conversation('10.20.0.12', '203.0.113.7', 80, *http('quiet-lake-1234.trycloudflare.com', '/', 'text/plain', b'ok'))
conversation('10.20.0.12', '203.0.113.8', 80, *http('trycloudflare.com.example.net', '/', 'text/plain', b'ok'))
conversation('10.20.0.21', '10.20.0.5', 445, SMB_REQ, SMB_RESP, *IPC2,
             smb2_write(dce_bind(SVCCTL, 2)) + smb2_ioctl(PIPE_TRANSCEIVE, dce_request(12, b'\0' * 64)),
             smb2_ioctl_rsp(PIPE_TRANSCEIVE, dce_response(b'\0' * 24)))
conversation('10.20.0.22', '10.20.0.5', 445, SMB_REQ, SMB_RESP, *IPC2,
             smb2_write(dce_bind(EFSRPC, 1)) + smb2_write(dce_request(0, b'\0' * 32)))
conversation('10.20.0.23', '10.20.0.5', 445, *IPC1,
             smb1_write_andx(dce_bind(ATSVC, 1)) + smb1_transact_nmpipe(dce_request(0, b'\0' * 32)),
             smb1_transact_rsp(dce_response(b'\0' * 8)))
conversation('10.20.0.24', '10.20.0.5', 445, SMB_REQ, SMB_RESP, *IPC2, *DATA2,
             smb2_write(b'hello world, not dce/rpc', tid=7) + smb2_write(b'\0' * 9000, tid=7) +
             smb2_write(dce_bind(SVCCTL, 2) + dce_request(12, b'\0' * 64), tid=7, fid=b'\x22' * 16) +
             smb2_ioctl(FSCTL_GET_REPARSE, dce_request(12, b'\0' * 64)) + smb2_write(dce_bind(SRVSVC, 3)))
conversation('10.20.0.25', '10.20.0.5', 445, SMB_REQ, SMB_RESP, *IPC2,
             smb2_write(dce_bind(SVCCTL, 2)) + smb2_write(dce_request(15, b'\0' * 32)) +
             smb2_write(dce_bind(LSARPC, 0), fid=b'\x33' * 16) + smb2_write(dce_request(44, b'\0' * 32), fid=b'\x33' * 16))
conversation('10.20.0.26', '10.20.0.5', 445,
             smb2_write(dce_bind(SVCCTL, 2), tid=9) + smb2_ioctl(PIPE_TRANSCEIVE, dce_request(12, b'\0' * 64), tid=9))
conversation('10.20.0.27', '10.20.0.5', 445, *IPC1, *smb1_tree('\\\\10.20.0.5\\data', 8, 2),
             smb1_write_andx(dce_bind(SVCCTL, 2) + dce_request(12, b'\0' * 32), tid=8))
conversation('10.20.0.28', '10.20.0.5', 445, SMB_REQ, SMB_RESP, *smb2_tree('\\\\10.20.0.5\\IPC$', 1, 2, sid=1),
             *smb2_tree('\\\\10.20.0.5\\home', 1, 3, sid=2),
             smb2_write(dce_bind(SVCCTL, 2) + dce_request(12, b'\0' * 64), tid=1, sid=2))
conversation('10.20.0.29', '10.20.0.5', 445, SMB_REQ, SMB_RESP, *IPC2,
             smb2_write(dce_bind(SVCCTL, 2, ctx_id=8, more=[(c, SRVSVC, 3) for c in range(8)])) +
             smb2_ioctl(PIPE_TRANSCEIVE, dce_request(12, b'\0' * 64, ctx_id=8)))
conversation('10.20.0.30', '10.20.0.5', 445, *IPC1,
             smb1_write_andx(dce_bind(SRVSVC, 3)), smb1_read_andx_rsp(dce_bind_ack()))
conversation('10.20.0.31', '10.20.0.32', 80,
             b'GET /admin HTTP/1.1\r\nHost: 10.20.0.32\r\nAuthorization: Basic YWRtaW46aHVudGVyMg==\r\n\r\n',
             b'HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok')
conversation('10.20.0.33', '10.20.0.5', 445, *smb1_negotiate())
conversation('10.20.0.35', '203.0.113.21', 50050, OTHER_HELLO, server_cert(CS_CERT))
conversation('10.20.0.36', '203.0.113.22', 443, OTHER_HELLO, server_cert(EM_LEAF))
conversation('10.20.0.37', '203.0.113.23', 443, OTHER_HELLO, server_cert(EM_LEAF, EM_REAL))

out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'pcap', 'arkime_detections_synthetic.pcap')
with open(out, 'wb') as f:
    f.write(struct.pack('<IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 65535, 1))
    for ts, frame in packets:
        f.write(struct.pack('<IIII', int(ts), int(round((ts % 1) * 1e6)), len(frame), len(frame)) + frame)
