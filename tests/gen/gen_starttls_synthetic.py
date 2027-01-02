#!/usr/bin/env python3
"""Regenerate tests/pcap/starttls_synthetic.pcap in full.

STARTTLS coverage: a cleartext protocol that switches to TLS part way through
the session. Once the switch is accepted the protocol parser has to hand the
next bytes to the classifiers so the TLS parser picks up the Client Hello and
the server's certificate. When the switch is refused the session stays in the
clear and the protocol parser must keep going.

Every session is client 10.43.0.1 to server 10.43.0.2, one client port each:
  43001 IMAP STARTTLS accepted (a2 OK), then a TLS handshake
  43002 IMAP STARTTLS refused (a2 NO), then a SELECT that must still be parsed
  43003 POP3 STLS accepted (+OK), then a TLS handshake
  43004 POP3 STLS refused (-ERR), then a USER that must still be parsed
  43005 PostgreSQL SSLRequest answered 'S', then a TLS handshake
  43006 PostgreSQL SSLRequest answered 'N', then a startup message in the clear
  43007 MySQL greeting offering CLIENT_SSL, short SSLRequest, then a TLS handshake
  43008 MySQL greeting without CLIENT_SSL and a cleartext login
  43009 LDAP StartTLS extended request accepted, then a TLS handshake
  43010 LDAP WhoAmI extended request, then a bind that must still be parsed
  43011 SMTP STARTTLS accepted (220), then a TLS handshake
  43012 SMTP STARTTLS refused (454), then MAIL FROM and RCPT TO that must
        still be parsed
  43013 ADB CNXN answered with STLS by the device and the host, then a TLS
        handshake (ADB tags it adb:tls, not adb:starttls)
  43014 FTP AUTH TLS accepted (234), then a TLS handshake
  43015 FTP AUTH TLS refused (534), then a USER that must still be parsed
  43016 RDP Connection Confirm selecting NLA, then a TLS handshake
  43017 RDP Connection Confirm selecting standard RDP security, no TLS
  43018 IRC STARTTLS accepted (670), then a TLS handshake
  43019 IRC STARTTLS refused (691), then a NICK and JOIN that must still
        be parsed
  43020 NNTP STARTTLS accepted (382), then a TLS handshake
  43021 NNTP STARTTLS refused (580), stays in the clear
  43022 XMPP <starttls/> answered <proceed/>, then a TLS handshake
  43023 XMPP <starttls/> answered <failure/>, stays in the clear
  43024 TDS PRELOGIN with encryption on, the TLS handshake carried in 0x12
        PRELOGIN packets, then bare TLS records like MSSQL does it
  43025 TDS PRELOGIN answered encryption not supported, then a LOGIN7 that
        must still be parsed
  43026 Diameter CER and CEA both with Inband-Security-Id TLS, then a TLS
        handshake
  43027 Diameter CER offering TLS, CEA answering no inband security, then a
        watchdog that must still be parsed

The rest are the awkward ways to get there, a reply that isn't the answer to
the STARTTLS must not decide it:
  43028 IMAP CAPABILITY and STARTTLS pipelined in one segment, the a1 OK for
        the CAPABILITY comes before the a2 OK, then a TLS handshake
  43029 IMAP APPEND of a message with the line "Use STARTTLS on port 587",
        not a command so no imap:starttls, and the SELECT after the APPEND's
        OK must still be parsed
  43030 POP3 CAPA and STLS pipelined, the +OK for CAPA comes first and the
        +OK for STLS is in a segment of its own, then a TLS handshake
  43031 SMTP EHLO and STARTTLS pipelined, the 250 lines for the EHLO come
        before the 220, then a TLS handshake
  43032 FTP FEAT and AUTH TLS pipelined, the 211 for FEAT comes before the
        234, then a TLS handshake
  43033 NNTP CAPABILITIES and STARTTLS pipelined, the 101 list comes before
        the 382, then a TLS handshake
  43034 Diameter CER listing Inband-Security-Id TLS and then no inband
        security, CEA choosing TLS, then a TLS handshake
  43035 XMPP with no TCP handshake and the client's stream header missing, so
        the server's header is the first packet and the server is the
        session's source. The client's <starttls/> and the server's
        <proceed/> are the other way round from 43022, then a TLS handshake
  43036 IRC that opens with STARTTLS, the server's first line is the 670,
        then a TLS handshake
  43037 IRC that opens with STARTTLS, the server's first line is the 691,
        then a NICK and JOIN that must still be parsed
  43038 TDS encrypted login as MSSQL sends a real certificate: the server's
        flight is three TLS records with the Certificate message split
        across all of them (2 bytes of its header in the first), sent as one
        PRELOGIN message in two 0x12 TDS packets that cut the second record
        in half
  43039 TDS encrypted login where the server's flight is in 0x04 tabular
        result packets, two of them that cut the one record in half
  43040 IRC with no TCP handshake and the server's NOTICE first, so the
        server is the session's source, then STARTTLS, 670 and a TLS
        handshake
  43041 IMAP STARTTLS accepted, then a Client Hello whose first segment is
        only the 5 byte record header
  43042 IRC that opens with STARTTLS, the server's first segment is a NOTICE
        and its 670 comes in the next one, then a TLS handshake
  43043 IRC STARTTLS where the server sends a NOTICE with " 691 " in its text
        before the 670, then a TLS handshake
  43044 IRC STARTTLS sent in lower case, then 670 and a TLS handshake
  43045 POP3 CAPA and STLS pipelined to a server without CAPA, the -ERR for
        the CAPA comes before the +OK for the STLS, then a TLS handshake
  43046 SMTP VRFY and STARTTLS pipelined, the 502 for the VRFY comes before
        the 220 for the STARTTLS, then a TLS handshake
  43047 LDAP StartTLS refused (unavailable), then a bind and search that must
        still be parsed
  43048 LDAP search answered with a 70 KB entry, too big to keep so skipped,
        then a bind answered invalidCredentials, then StartTLS accepted and a
        server flight with a 7 KB certificate chain, all sent as 1448 byte
        segments
  43049 LDAP bind, then an abandon, a delete and its answer, a second bind
        that must still be parsed, and an unbind
  43050 LDAP search answered with a 70 KB entry whose first segment is only
        the 5 byte header of the message, then a bind that must still be
        parsed
  43051 LDAP bind, then the client sends something that starts like a 2 GB
        message but isn't LDAP, so its direction stops and the bind after it
        isn't read, while the server's notice of disconnection still is

The TLS handshakes are TLS 1.2: a Client Hello with a per-session SNI, then a
Server Hello, the certificate below and Server Hello Done in one record, then
ChangeCipherSpec and an opaque Finished in each direction.

The certificate is a self-signed P-256 certificate for mail.starttls.test,
made once with python-cryptography (fixed key, serial and dates) and embedded
so the pcap is byte-for-byte reproducible.

Run from the tests directory:  python3 gen/gen_starttls_synthetic.py
"""

import struct
import sys

TS_START = 1700400000.0

SRV = '10.43.0.2'
CLI = '10.43.0.1'
CMAC = bytes.fromhex('02f100000001')
SMAC = bytes.fromhex('02f100000002')

CERT = bytes.fromhex(
    '308201b130820158a00302010202055354415254300a06082a8648ce3d040302303c311d301b060355040a0c1441726b'
    '696d65205374617274544c532054657374311b301906035504030c126d61696c2e7374617274746c732e74657374301e'
    '170d3233303130313030303030305a170d3333303130313030303030305a303c311d301b060355040a0c1441726b696d'
    '65205374617274544c532054657374311b301906035504030c126d61696c2e7374617274746c732e7465737430593013'
    '06072a8648ce3d020106082a8648ce3d0301070342000434cd1fbf8640199de7dd1e9fe0adf9f5a6413b4bef5aaf15c7'
    'a8d7ef340e8e96431b65c52c9fd84a68a304e274492d4753c0a83f55f351282c34283f0bf9a954a34730453043060355'
    '1d11043c303a82126d61696c2e7374617274746c732e74657374821064622e7374617274746c732e7465737482126c64'
    '61702e7374617274746c732e74657374300a06082a8648ce3d040302034700304402200271cae5160938c803b9345868'
    '1b52f8c3f1eec8fe5c2f32dabfa35dc2d8e12f022051e0d50d476c0b869d3efa77bf150f11a26fc42f6308ce57de144b'
    '3335aa6340')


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
class Flow:
    """TCP flow with a handshake, sequence tracking and a FIN close"""

    def __init__(self, cport, sport, start, handshake=True):
        self.cport = cport
        self.sport = sport
        self.start = start
        self.cseq = 0x1000
        self.sseq = 0x2000
        self.pkts = []
        if not handshake:
            # The capture starts after the SYNs
            self.cseq += 1
            self.sseq += 1
            return
        self.pkts = [tcp(CLI, SRV, CMAC, SMAC, cport, sport, self.cseq, 0, 0x02)]
        self.cseq += 1
        self.pkts.append(tcp(SRV, CLI, SMAC, CMAC, sport, cport, self.sseq, self.cseq, 0x12))
        self.sseq += 1
        self.pkts.append(tcp(CLI, SRV, CMAC, SMAC, cport, sport, self.cseq, self.sseq, 0x10))

    def c(self, payload):
        self.pkts.append(tcp(CLI, SRV, CMAC, SMAC, self.cport, self.sport, self.cseq, self.sseq, 0x18, payload))
        self.cseq += len(payload)
        return self

    def s(self, payload):
        self.pkts.append(tcp(SRV, CLI, SMAC, CMAC, self.sport, self.cport, self.sseq, self.cseq, 0x18, payload))
        self.sseq += len(payload)
        return self

    def tls(self, sni, wrap=lambda b: b):
        """The TLS 1.2 handshake that follows an accepted STARTTLS. wrap is
        applied to the handshake flights for protocols that carry them in
        their own packets, the application data after it is always bare"""
        self.c(wrap(client_hello(sni, self.cport)))
        self.s(wrap(server_flight(self.cport)))
        return self.tls_finish(wrap)

    def tls_finish(self, wrap=lambda b: b):
        """The rest of the handshake after the server's flight"""
        self.c(wrap(change_cipher_spec() + record(0x16, fill(40, self.cport))))
        self.s(wrap(change_cipher_spec() + record(0x16, fill(40, self.cport + 1))))
        self.c(record(0x17, fill(64, self.cport + 2)))
        return self

    def done(self):
        self.pkts.append(tcp(CLI, SRV, CMAC, SMAC, self.cport, self.sport, self.cseq, self.sseq, 0x11))
        self.cseq += 1
        self.pkts.append(tcp(SRV, CLI, SMAC, CMAC, self.sport, self.cport, self.sseq, self.cseq, 0x11))
        self.sseq += 1
        self.pkts.append(tcp(CLI, SRV, CMAC, SMAC, self.cport, self.sport, self.cseq, self.sseq, 0x10))
        return records(self.pkts, self.start)


###############################################################################
# TLS builders
###############################################################################
def fill(n, seed):
    """Deterministic filler for randoms and encrypted bytes"""
    out = bytearray()
    x = seed & 0xffffffff
    while len(out) < n:
        x = (x * 1103515245 + 12345) & 0xffffffff
        out.append((x >> 16) & 0xff)
    return bytes(out)


def ext(etype, body):
    return struct.pack('>HH', etype, len(body)) + body


def handshake(htype, body):
    return bytes([htype]) + struct.pack('>I', len(body))[1:] + body


def record(ctype, body, version=0x0303):
    return struct.pack('>BHH', ctype, version, len(body)) + body


def change_cipher_spec():
    return record(0x14, b'\x01')


def client_hello(sni, seed):
    host = sni.encode()
    sniList = b'\x00' + struct.pack('>H', len(host)) + host
    exts = (ext(0x0000, struct.pack('>H', len(sniList)) + sniList) +             # server_name
            ext(0x000a, struct.pack('>H', 4) + struct.pack('>HH', 0x001d, 0x0017)) +  # supported_groups
            ext(0x000b, b'\x01\x00') +                                           # ec_point_formats
            ext(0x000d, struct.pack('>H', 6) + struct.pack('>HHH', 0x0403, 0x0804, 0x0401)) +  # signature_algorithms
            ext(0x0017, b'') +                                                   # extended_master_secret
            ext(0xff01, b'\x00'))                                                # renegotiation_info
    suites = [0xc02b, 0xc02f, 0xc02c, 0xc030, 0x009e, 0x009c]
    body = (struct.pack('>H', 0x0303) + fill(32, seed) + b'\x00' +
            struct.pack('>H', 2 * len(suites)) + b''.join(struct.pack('>H', s) for s in suites) +
            b'\x01\x00' + struct.pack('>H', len(exts)) + exts)
    return record(0x16, handshake(0x01, body), 0x0301)


def server_handshakes(seed):
    """The Server Hello, Certificate and Server Hello Done handshake messages"""
    exts = ext(0xff01, b'\x00') + ext(0x000b, b'\x01\x00') + ext(0x0017, b'')
    hello = (struct.pack('>H', 0x0303) + fill(32, seed + 100) + b'\x00' +
             struct.pack('>H', 0xc02b) + b'\x00' + struct.pack('>H', len(exts)) + exts)
    certs = struct.pack('>I', len(CERT))[1:] + CERT
    certificate = struct.pack('>I', len(certs))[1:] + certs
    return handshake(0x02, hello), handshake(0x0b, certificate), handshake(0x0e, b'')


def server_flight(seed):
    """Server Hello, Certificate and Server Hello Done in one record"""
    return record(0x16, b''.join(server_handshakes(seed)))


###############################################################################
# IMAP
###############################################################################
def sec_imap_accepted():
    f = Flow(43001, 143, TS_START)
    f.s(b'* OK [CAPABILITY IMAP4rev1 STARTTLS LOGINDISABLED] imap.starttls.test IMAP ready\r\n')
    f.c(b'a1 CAPABILITY\r\n')
    f.s(b'* CAPABILITY IMAP4rev1 STARTTLS LOGINDISABLED\r\na1 OK CAPABILITY completed\r\n')
    f.c(b'a2 STARTTLS\r\n')
    f.s(b'a2 OK Begin TLS negotiation now\r\n')
    return f.tls('imap.starttls.test').done()


def sec_imap_short_hello():
    """Some stacks write the record header on its own, so the first segment
    after the OK has only 5 bytes"""
    f = Flow(43041, 143, TS_START + 400)
    f.s(b'* OK [CAPABILITY IMAP4rev1 STARTTLS] imap.starttls.test IMAP ready\r\n')
    f.c(b'a1 STARTTLS\r\n')
    f.s(b'a1 OK Begin TLS negotiation now\r\n')
    hello = client_hello('imap-short.starttls.test', 43041)
    f.c(hello[:5])
    f.c(hello[5:])
    f.s(server_flight(43041))
    return f.tls_finish().done()


def sec_imap_refused():
    """The server says NO, so the SELECT after it is still IMAP"""
    f = Flow(43002, 143, TS_START + 10)
    f.s(b'* OK imap.starttls.test IMAP4rev1 ready\r\n')
    f.c(b'a1 STARTTLS\r\n')
    f.s(b'a1 NO TLS is not available\r\n')
    f.c(b'a2 LOGIN alice secret\r\n')
    f.s(b'a2 OK LOGIN completed\r\n')
    f.c(b'a3 SELECT INBOX-refused\r\n')
    f.s(b'* 0 EXISTS\r\na3 OK [READ-WRITE] SELECT completed\r\n')
    return f.done()


def sec_imap_pipelined():
    """The a1 OK answers the CAPABILITY, only the a2 OK starts TLS"""
    f = Flow(43028, 143, TS_START + 270)
    f.s(b'* OK [CAPABILITY IMAP4rev1 STARTTLS] imap.starttls.test IMAP ready\r\n')
    f.c(b'a1 CAPABILITY\r\na2 STARTTLS\r\n')
    f.s(b'* CAPABILITY IMAP4rev1 STARTTLS LOGINDISABLED\r\na1 OK CAPABILITY completed\r\n')
    f.s(b'a2 OK Begin TLS negotiation now\r\n')
    return f.tls('imap-pipelined.starttls.test').done()


def sec_imap_append():
    """A line of an appended message that reads like the command isn't one,
    and the OK for the APPEND isn't the go ahead for it"""
    msg = (b'From: alice@starttls.test\r\nSubject: mail setup\r\n\r\n'
           b'Use STARTTLS on port 587\r\nnot implicit TLS on 465\r\n')
    f = Flow(43029, 143, TS_START + 280)
    f.s(b'* OK imap.starttls.test IMAP4rev1 ready\r\n')
    f.c(b'a1 LOGIN alice secret\r\n')
    f.s(b'a1 OK LOGIN completed\r\n')
    f.c(b'a2 APPEND Sent {%d}\r\n' % len(msg))
    f.s(b'+ Ready for literal data\r\n')
    f.c(msg + b'\r\n')
    f.s(b'a2 OK APPEND completed\r\n')
    f.c(b'a3 SELECT INBOX-append\r\n')
    f.s(b'* 0 EXISTS\r\na3 OK [READ-WRITE] SELECT completed\r\n')
    return f.done()


###############################################################################
# POP3
###############################################################################
def sec_pop3_accepted():
    f = Flow(43003, 110, TS_START + 20)
    f.s(b'+OK pop3.starttls.test POP3 ready\r\n')
    f.c(b'CAPA\r\n')
    f.s(b'+OK Capability list follows\r\nSTLS\r\nUSER\r\n.\r\n')
    f.c(b'STLS\r\n')
    f.s(b'+OK Begin TLS negotiation\r\n')
    return f.tls('pop3.starttls.test').done()


def sec_pop3_refused():
    """The server says -ERR, so the USER after it is still POP3"""
    f = Flow(43004, 110, TS_START + 30)
    f.s(b'+OK pop3.starttls.test POP3 ready\r\n')
    f.c(b'STLS\r\n')
    f.s(b'-ERR Command not permitted\r\n')
    f.c(b'USER pop3-refused\r\n')
    f.s(b'+OK\r\n')
    return f.done()


def sec_pop3_pipelined():
    """The first +OK answers the CAPA. The +OK for the STLS comes on its own
    after it and isn't TLS yet, the handshake is what follows that"""
    f = Flow(43030, 110, TS_START + 290)
    f.s(b'+OK pop3.starttls.test POP3 ready\r\n')
    f.c(b'CAPA\r\nSTLS\r\n')
    f.s(b'+OK Capability list follows\r\nSTLS\r\nPIPELINING\r\n.\r\n')
    f.s(b'+OK Begin TLS negotiation\r\n')
    return f.tls('pop3-pipelined.starttls.test').done()


def sec_pop3_pipelined_err():
    """The server has no CAPA, so the first reply is a -ERR. It answers the
    CAPA, not the STLS, which gets the +OK after it"""
    f = Flow(43045, 110, TS_START + 440)
    f.s(b'+OK pop3.starttls.test POP3 ready\r\n')
    f.c(b'CAPA\r\nSTLS\r\n')
    f.s(b'-ERR Unknown command\r\n')
    f.s(b'+OK Begin TLS negotiation\r\n')
    return f.tls('pop3-pipelined-err.starttls.test').done()


###############################################################################
# PostgreSQL
###############################################################################
SSL_REQUEST = struct.pack('>II', 8, 80877103)


def pg_startup(params):
    body = struct.pack('>I', 196608)
    for k, v in params:
        body += k.encode() + b'\x00' + v.encode() + b'\x00'
    body += b'\x00'
    return struct.pack('>I', len(body) + 4) + body


def sec_postgresql_accepted():
    f = Flow(43005, 5432, TS_START + 40)
    f.c(SSL_REQUEST)
    f.s(b'S')
    return f.tls('db.starttls.test').done()


def sec_postgresql_refused():
    """'N' means carry on in the clear, the startup message is still read"""
    f = Flow(43006, 5432, TS_START + 50)
    f.c(SSL_REQUEST)
    f.s(b'N')
    f.c(pg_startup([('user', 'pg-refused'), ('database', 'refuseddb'), ('application_name', 'psql')]))
    f.s(b'R' + struct.pack('>II', 8, 0))
    return f.done()


###############################################################################
# MySQL
###############################################################################
CLIENT_SSL = 0x0800
CLIENT_PROTOCOL_41 = 0x0200
CLIENT_SECURE_CONNECTION = 0x8000


def mysql_pkt(seq, payload):
    return struct.pack('<I', len(payload))[:3] + bytes([seq]) + payload


def mysql_greeting(caps):
    payload = (b'\x0a' + b'8.0.36-starttls\x00' + struct.pack('<I', 42) + fill(8, 7) + b'\x00' +
               struct.pack('<H', caps & 0xffff) + b'\x21' + struct.pack('<H', 2) +
               struct.pack('<H', caps >> 16) + b'\x15' + bytes(10) + fill(12, 8) + b'\x00' +
               b'caching_sha2_password\x00')
    return mysql_pkt(0, payload)


def mysql_login(caps, user):
    payload = (struct.pack('<IIB', caps, 16777216, 0x21) + bytes(23) + user.encode() + b'\x00' +
               b'\x14' + fill(20, 9) + b'caching_sha2_password\x00')
    return mysql_pkt(1, payload)


def sec_mysql_accepted():
    """The client answers the greeting with the 32 byte SSLRequest, the Client
    Hello comes right after it with no reply from the server in between"""
    caps = CLIENT_PROTOCOL_41 | CLIENT_SECURE_CONNECTION | CLIENT_SSL | 0x000f0000
    f = Flow(43007, 3306, TS_START + 60)
    f.s(mysql_greeting(caps))
    f.c(mysql_pkt(1, struct.pack('<IIB', caps, 16777216, 0x21) + bytes(23)))
    return f.tls('db.starttls.test').done()


def sec_mysql_cleartext():
    caps = CLIENT_PROTOCOL_41 | CLIENT_SECURE_CONNECTION | 0x000f0000
    f = Flow(43008, 3306, TS_START + 70)
    f.s(mysql_greeting(caps))
    f.c(mysql_login(caps, 'mysql-cleartext'))
    f.s(mysql_pkt(2, b'\x00\x00\x00\x02\x00\x00\x00'))
    return f.done()


###############################################################################
# LDAP
###############################################################################
def ber(tag, value):
    n = len(value)
    if n < 0x80:
        return bytes([tag, n]) + value
    if n < 0x100:
        return bytes([tag, 0x81, n]) + value
    if n < 0x10000:
        return bytes([tag, 0x82]) + struct.pack('>H', n) + value
    return bytes([tag, 0x83]) + struct.pack('>I', n)[1:] + value


def ldap_msg(msgid, op):
    return ber(0x30, ber(0x02, bytes([msgid])) + op)


def ldap_extended(msgid, oid):
    return ldap_msg(msgid, ber(0x77, ber(0x80, oid.encode())))


def ldap_extended_response(msgid, oid=None, result=0):
    body = ber(0x0a, bytes([result])) + ber(0x04, b'') + ber(0x04, b'')
    if oid:
        body += ber(0x8a, oid.encode())
    return ldap_msg(msgid, ber(0x78, body))


def ldap_bind(msgid, name, password):
    return ldap_msg(msgid, ber(0x60, ber(0x02, b'\x03') + ber(0x04, name.encode()) + ber(0x80, password.encode())))


def ldap_bind_response(msgid, result=0):
    return ldap_msg(msgid, ber(0x61, ber(0x0a, bytes([result])) + ber(0x04, b'') + ber(0x04, b'')))


def ldap_search(msgid, base):
    return ldap_msg(msgid, ber(0x63, ber(0x04, base.encode()) + ber(0x0a, b'\x02') + ber(0x0a, b'\x00') +
                              ber(0x02, b'\x00') + ber(0x02, b'\x00') + ber(0x01, b'\x00') +
                              ber(0x87, b'objectClass') + ber(0x30, b'')))


def ldap_search_done(msgid):
    return ldap_msg(msgid, ber(0x65, ber(0x0a, b'\x00') + ber(0x04, b'') + ber(0x04, b'')))


def segments(send, payload, mss=1448):
    """Send a payload bigger than a packet as MSS sized segments"""
    for i in range(0, len(payload), mss):
        send(payload[i:i + mss])


STARTTLS_OID = '1.3.6.1.4.1.1466.20037'
WHOAMI_OID = '1.3.6.1.4.1.4203.1.11.3'


def sec_ldap_accepted():
    f = Flow(43009, 389, TS_START + 80)
    f.c(ldap_extended(1, STARTTLS_OID))
    f.s(ldap_extended_response(1, STARTTLS_OID))
    return f.tls('ldap.starttls.test').done()


def sec_ldap_whoami():
    """Any other extended operation leaves the session in the clear, the bind
    after it must still be read"""
    f = Flow(43010, 389, TS_START + 90)
    f.c(ldap_extended(1, WHOAMI_OID))
    f.s(ldap_extended_response(1))
    f.c(ldap_bind(2, 'cn=whoami-then-bind,dc=starttls,dc=test', 'secret'))
    f.s(ldap_bind_response(2))
    return f.done()


def sec_ldap_refused():
    """The server answers unavailable (52), so the client binds and searches
    in the clear"""
    f = Flow(43047, 389, TS_START + 460)
    f.c(ldap_extended(1, STARTTLS_OID))
    f.s(ldap_extended_response(1, STARTTLS_OID, 52))
    f.c(ldap_bind(2, 'cn=refused-then-bind,dc=starttls,dc=test', 'secret'))
    f.s(ldap_bind_response(2))
    f.c(ldap_msg(3, ber(0x63, ber(0x04, b'dc=starttls,dc=test') + ber(0x0a, b'\x02') + ber(0x0a, b'\x00') +
                        ber(0x02, b'\x00') + ber(0x02, b'\x00') + ber(0x01, b'\x00') +
                        ber(0x87, b'objectClass') + ber(0x30, b''))))
    f.s(ldap_msg(3, ber(0x65, ber(0x0a, b'\x00') + ber(0x04, b'') + ber(0x04, b''))))
    return f.done()


def sec_ldap_long():
    """Big messages both ways. The search entry is bigger than anything worth
    keeping, so it is skipped and the bind answer after it must still be read.
    The certificate chain is over 6000 bytes, the server's ServerHello must
    still reach the TLS parser"""
    f = Flow(43048, 389, TS_START + 470)
    f.c(ldap_search(1, 'dc=starttls,dc=test'))
    entry = ldap_msg(1, ber(0x64, ber(0x04, b'cn=big-photo,dc=starttls,dc=test') +
                            ber(0x30, ber(0x30, ber(0x04, b'jpegPhoto') + ber(0x31, ber(0x04, fill(70000, 43048)))))))
    segments(f.s, entry + ldap_search_done(1))
    f.c(ldap_bind(2, 'cn=after-big-entry,dc=starttls,dc=test', 'wrong'))
    f.s(ldap_bind_response(2, 49))
    f.c(ldap_extended(3, STARTTLS_OID))
    f.s(ldap_extended_response(3, STARTTLS_OID))
    f.c(client_hello('ldap-long.starttls.test', 43048))

    hello, _, done = server_handshakes(43048)
    certs = (struct.pack('>I', len(CERT))[1:] + CERT) * 14
    certificate = handshake(0x0b, struct.pack('>I', len(certs))[1:] + certs)
    segments(f.s, record(0x16, hello + certificate + done))
    return f.tls_finish().done()


def sec_ldap_primitive():
    """AbandonRequest, DelRequest and UnbindRequest aren't a SEQUENCE like the
    other operations, the bind after them must still be read"""
    f = Flow(43049, 389, TS_START + 480)
    f.c(ldap_bind(1, 'cn=before-abandon,dc=starttls,dc=test', 'secret'))
    f.s(ldap_bind_response(1))
    f.c(ldap_msg(2, ber(0x50, b'\x01')))
    f.c(ldap_msg(3, ber(0x4a, b'cn=gone,dc=starttls,dc=test')))
    f.s(ldap_msg(3, ber(0x6b, ber(0x0a, b'\x00') + ber(0x04, b'') + ber(0x04, b''))))
    f.c(ldap_bind(4, 'cn=after-delete,dc=starttls,dc=test', 'secret'))
    f.s(ldap_bind_response(4))
    f.c(ldap_msg(5, ber(0x42, b'')))
    return f.done()


def sec_ldap_big_header():
    """The entry is too big to keep, and the segment that starts it has only
    the header of the message, so which operation it is comes in the next"""
    f = Flow(43050, 389, TS_START + 490)
    f.c(ldap_search(1, 'dc=starttls,dc=test'))
    entry = ldap_msg(1, ber(0x64, ber(0x04, b'cn=big-header,dc=starttls,dc=test') +
                            ber(0x30, ber(0x30, ber(0x04, b'jpegPhoto') + ber(0x31, ber(0x04, fill(70000, 43050)))))))
    f.s(entry[:5])
    segments(f.s, entry[5:] + ldap_search_done(1))
    f.c(ldap_bind(2, 'cn=after-big-header,dc=starttls,dc=test', 'secret'))
    f.s(ldap_bind_response(2))
    return f.done()


def sec_ldap_not_ldap():
    """A 0x30 and a long form length of nearly 2 GB, but no messageID after
    it, is not skipped as a big message, the client's direction stops"""
    f = Flow(43051, 389, TS_START + 500)
    f.c(ldap_bind(1, 'cn=before-junk,dc=starttls,dc=test', 'secret'))
    f.s(ldap_bind_response(1))
    f.c(b'\x30\x84\x7f\xff\xff\x00' + b'not ldap at all, just bytes that start with a sequence\r\n')
    f.c(ldap_bind(2, 'cn=after-junk,dc=starttls,dc=test', 'secret'))
    f.s(ldap_extended_response(0, '1.3.6.1.4.1.1466.20036', 52))
    return f.done()


###############################################################################
# SMTP
###############################################################################
def sec_smtp_accepted():
    f = Flow(43011, 25, TS_START + 100)
    f.s(b'220 mail.starttls.test ESMTP ready\r\n')
    f.c(b'EHLO client.starttls.test\r\n')
    f.s(b'250-mail.starttls.test\r\n250-PIPELINING\r\n250 STARTTLS\r\n')
    f.c(b'STARTTLS\r\n')
    f.s(b'220 2.0.0 Ready to start TLS\r\n')
    return f.tls('mail.starttls.test').done()


def sec_smtp_refused():
    """Anything but 220 refuses, so the envelope after it is still SMTP"""
    f = Flow(43012, 25, TS_START + 110)
    f.s(b'220 mail.starttls.test ESMTP ready\r\n')
    f.c(b'EHLO client.starttls.test\r\n')
    f.s(b'250 mail.starttls.test\r\n')
    f.c(b'STARTTLS\r\n')
    f.s(b'454 4.7.0 TLS not available\r\n')
    f.c(b'MAIL FROM:<smtp-refused@starttls.test>\r\n')
    f.s(b'250 2.1.0 Ok\r\n')
    f.c(b'RCPT TO:<rcpt-refused@starttls.test>\r\n')
    f.s(b'250 2.1.5 Ok\r\n')
    f.c(b'QUIT\r\n')
    f.s(b'221 2.0.0 Bye\r\n')
    return f.done()


def sec_smtp_pipelined():
    """What a scanner sends: EHLO and STARTTLS together. The 250 lines answer
    the EHLO, the 220 after them is the go ahead"""
    f = Flow(43031, 25, TS_START + 300)
    f.s(b'220 mail.starttls.test ESMTP ready\r\n')
    f.c(b'EHLO scanner.starttls.test\r\nSTARTTLS\r\n')
    f.s(b'250-mail.starttls.test\r\n250-PIPELINING\r\n250 STARTTLS\r\n220 2.0.0 Ready to start TLS\r\n')
    return f.tls('mail-pipelined.starttls.test').done()


def sec_smtp_pipelined_err():
    """A VRFY the server won't do, pipelined before the STARTTLS. The 502
    answers the VRFY, the 220 after it is the go ahead"""
    f = Flow(43046, 25, TS_START + 450)
    f.s(b'220 mail.starttls.test ESMTP ready\r\n')
    f.c(b'EHLO client.starttls.test\r\n')
    f.s(b'250-mail.starttls.test\r\n250-PIPELINING\r\n250 STARTTLS\r\n')
    f.c(b'VRFY postmaster\r\nSTARTTLS\r\n')
    f.s(b'502 5.5.1 VRFY command is disabled\r\n220 2.0.0 Ready to start TLS\r\n')
    return f.tls('mail-pipelined-err.starttls.test').done()


###############################################################################
# ADB
###############################################################################
A_CNXN = 0x4e584e43
A_STLS = 0x534c5453


def adb_msg(cmd, arg0, arg1, payload=b''):
    return struct.pack('<6I', cmd, arg0, arg1, len(payload), sum(payload) & 0xffffffff, cmd ^ 0xffffffff) + payload


def sec_adb_accepted():
    """A device that requires TLS answers the host's CNXN with STLS, the host
    sends STLS back and starts the TLS handshake as the client"""
    f = Flow(43013, 5555, TS_START + 120)
    f.c(adb_msg(A_CNXN, 0x01000001, 262144, b'host::\x00'))
    f.s(adb_msg(A_STLS, 0x01000000, 0))
    f.c(adb_msg(A_STLS, 0x01000000, 0))
    return f.tls('adb.starttls.test').done()


###############################################################################
# FTP
###############################################################################
def sec_ftp_accepted():
    f = Flow(43014, 21, TS_START + 130)
    f.s(b'220 ftp.starttls.test FTP server ready\r\n')
    f.c(b'AUTH TLS\r\n')
    f.s(b'234 Proceed with negotiation.\r\n')
    return f.tls('ftp.starttls.test').done()


def sec_ftp_refused():
    """Anything but 234 refuses, so the USER after it is still FTP"""
    f = Flow(43015, 21, TS_START + 140)
    f.s(b'220 ftp.starttls.test FTP server ready\r\n')
    f.c(b'AUTH TLS\r\n')
    f.s(b'534 Policy requires SSL.\r\n')
    f.c(b'USER ftp-refused\r\n')
    f.s(b'331 Please specify the password.\r\n')
    return f.done()


def sec_ftp_pipelined():
    """The 211 answers the FEAT, only a 234 answers an AUTH"""
    f = Flow(43032, 21, TS_START + 310)
    f.s(b'220 ftp.starttls.test FTP server ready\r\n')
    f.c(b'FEAT\r\nAUTH TLS\r\n')
    f.s(b'211-Features:\r\n AUTH TLS\r\n PBSZ\r\n211 End\r\n')
    f.s(b'234 Proceed with negotiation.\r\n')
    return f.tls('ftp-pipelined.starttls.test').done()


###############################################################################
# RDP
###############################################################################
def rdp_request(user, protocols):
    neg = struct.pack('<BBHI', 0x01, 0, 8, protocols)
    cookie = b'Cookie: mstshash=' + user.encode() + b'\r\n'
    x224 = b'\xe0\x00\x00\x00\x00\x00' + cookie + neg
    return struct.pack('>BBH', 3, 0, 4 + 1 + len(x224)) + bytes([len(x224)]) + x224


def rdp_confirm(protocol):
    neg = struct.pack('<BBHI', 0x02, 0x1f, 8, protocol)
    x224 = b'\xd0\x00\x00\x12\x34\x00' + neg
    return struct.pack('>BBH', 3, 0, 4 + 1 + len(x224)) + bytes([len(x224)]) + x224


def sec_rdp_accepted():
    """The server picks NLA (CredSSP over TLS), the client's next bytes are
    the TLS handshake with no other message in between"""
    f = Flow(43016, 3389, TS_START + 150)
    f.c(rdp_request('rdp-accepted', 0x0b))      # ssl, nla, nla-ext
    f.s(rdp_confirm(0x02))                      # nla
    return f.tls('rdp.starttls.test').done()


def sec_rdp_standard():
    """Standard RDP security, the session stays in RDP's own encryption"""
    f = Flow(43017, 3389, TS_START + 160)
    f.c(rdp_request('rdp-standard', 0x00))
    f.s(rdp_confirm(0x00))
    return f.done()


###############################################################################
# IRC
###############################################################################
def sec_irc_accepted():
    f = Flow(43018, 6667, TS_START + 170)
    f.c(b'CAP LS 302\r\n')
    f.s(b':irc.starttls.test CAP * LS :tls multi-prefix\r\n')
    f.c(b'STARTTLS\r\n')
    f.s(b':irc.starttls.test 670 * :STARTTLS successful, go ahead with TLS handshake\r\n')
    return f.tls('irc.starttls.test').done()


def sec_irc_refused():
    """691 refuses, so the NICK and JOIN after it are still IRC"""
    f = Flow(43019, 6667, TS_START + 180)
    f.c(b'CAP LS 302\r\n')
    f.s(b':irc.starttls.test CAP * LS :tls\r\n')
    f.c(b'STARTTLS\r\n')
    f.s(b':irc.starttls.test 691 * :STARTTLS failed\r\n')
    f.c(b'NICK irc-refused\r\nUSER irc-refused 0 * :StartTLS\r\n')
    f.s(b':irc.starttls.test 001 irc-refused :Welcome\r\n')
    f.c(b'JOIN #refused\r\n')
    return f.done()


def sec_irc_first_accepted():
    """STARTTLS is the client's first line and the server says nothing before
    its 670, so that reply is the first thing that reads as IRC"""
    f = Flow(43036, 6667, TS_START + 350)
    f.c(b'STARTTLS\r\n')
    f.s(b':irc.starttls.test 670 * :STARTTLS successful, go ahead with TLS handshake\r\n')
    return f.tls('irc-first.starttls.test').done()


def sec_irc_first_refused():
    f = Flow(43037, 6667, TS_START + 360)
    f.c(b'STARTTLS\r\n')
    f.s(b':irc.starttls.test 691 * :STARTTLS failed\r\n')
    f.c(b'NICK irc-first-refused\r\nUSER irc-first-refused 0 * :StartTLS\r\n')
    f.s(b':irc.starttls.test 001 irc-first-refused :Welcome\r\n')
    f.c(b'JOIN #first-refused\r\n')
    return f.done()


def sec_irc_server_first():
    """No SYNs and the server speaks first, so the server is the session's
    source and the client's commands are the other direction"""
    f = Flow(43040, 6667, TS_START + 390, handshake=False)
    f.s(b':irc.starttls.test NOTICE * :*** Looking up your hostname...\r\n')
    f.c(b'CAP LS 302\r\n')
    f.s(b':irc.starttls.test CAP * LS :tls\r\n')
    f.c(b'STARTTLS\r\n')
    f.s(b':irc.starttls.test 670 * :STARTTLS successful, go ahead with TLS handshake\r\n')
    return f.tls('irc-server-first.starttls.test').done()


def sec_irc_first_notice():
    """STARTTLS is the client's first line. The server's first segment is the
    NOTICE it sends every connection, the 670 only comes in the next one"""
    f = Flow(43042, 6667, TS_START + 410)
    f.c(b'STARTTLS\r\n')
    f.s(b':irc.starttls.test NOTICE * :*** Looking up your hostname...\r\n')
    f.s(b':irc.starttls.test 670 * :STARTTLS successful, go ahead with TLS handshake\r\n')
    return f.tls('irc-first-notice.starttls.test').done()


def sec_irc_notice_text():
    """A NOTICE that happens to have " 691 " in its text while the STARTTLS is
    waiting isn't the answer, the numeric of the line after it is"""
    f = Flow(43043, 6667, TS_START + 420)
    f.c(b'CAP LS 302\r\n')
    f.s(b':irc.starttls.test CAP * LS :tls\r\n')
    f.c(b'STARTTLS\r\n')
    f.s(b':irc.starttls.test NOTICE * :*** There are 691 users online\r\n')
    f.s(b':irc.starttls.test 670 * :STARTTLS successful, go ahead with TLS handshake\r\n')
    return f.tls('irc-notice-text.starttls.test').done()


def sec_irc_lower_case():
    """Commands are case insensitive"""
    f = Flow(43044, 6667, TS_START + 430)
    f.c(b'CAP LS 302\r\n')
    f.s(b':irc.starttls.test CAP * LS :tls\r\n')
    f.c(b'starttls\r\n')
    f.s(b':irc.starttls.test 670 * :STARTTLS successful, go ahead with TLS handshake\r\n')
    return f.tls('irc-lower-case.starttls.test').done()


###############################################################################
# NNTP
###############################################################################
def sec_nntp_accepted():
    f = Flow(43020, 119, TS_START + 190)
    f.s(b'200 news.starttls.test InterNetNews NNRP server ready (posting ok)\r\n')
    f.c(b'CAPABILITIES\r\n')
    f.s(b'101 Capability list:\r\nVERSION 2\r\nREADER\r\nSTARTTLS\r\n.\r\n')
    f.c(b'STARTTLS\r\n')
    f.s(b'382 Continue with TLS negotiation\r\n')
    return f.tls('news.starttls.test').done()


def sec_nntp_refused():
    f = Flow(43021, 119, TS_START + 200)
    f.s(b'201 news.starttls.test NNTP service ready, posting prohibited\r\n')
    f.c(b'STARTTLS\r\n')
    f.s(b'580 Can not initiate TLS negotiation\r\n')
    f.c(b'GROUP comp.protocols.tls\r\n')
    f.s(b'211 0 0 0 comp.protocols.tls\r\n')
    return f.done()


def sec_nntp_pipelined():
    """The 101 list answers the CAPABILITIES, the 382 after it the STARTTLS"""
    f = Flow(43033, 119, TS_START + 320)
    f.s(b'200 news.starttls.test InterNetNews NNRP server ready (posting ok)\r\n')
    f.c(b'CAPABILITIES\r\nSTARTTLS\r\n')
    f.s(b'101 Capability list:\r\nVERSION 2\r\nREADER\r\nSTARTTLS\r\n.\r\n382 Continue with TLS negotiation\r\n')
    return f.tls('news-pipelined.starttls.test').done()


###############################################################################
# XMPP
###############################################################################
XMPP_C_STREAM = (b"<?xml version='1.0'?><stream:stream to='starttls.test' xmlns='jabber:client' "
                 b"xmlns:stream='http://etherx.jabber.org/streams' version='1.0'>")
XMPP_S_STREAM = (b"<?xml version='1.0'?><stream:stream from='starttls.test' id='s1' xmlns='jabber:client' "
                 b"xmlns:stream='http://etherx.jabber.org/streams' version='1.0'>"
                 b"<stream:features><starttls xmlns='urn:ietf:params:xml:ns:xmpp-tls'/></stream:features>")


def sec_xmpp_accepted():
    f = Flow(43022, 5222, TS_START + 210)
    f.c(XMPP_C_STREAM)
    f.s(XMPP_S_STREAM)
    f.c(b"<starttls xmlns='urn:ietf:params:xml:ns:xmpp-tls'/>")
    f.s(b"<proceed xmlns='urn:ietf:params:xml:ns:xmpp-tls'/>")
    return f.tls('xmpp.starttls.test').done()


def sec_xmpp_refused():
    """<failure/> means the receiver closes the connection, nothing after it
    may go to TLS"""
    f = Flow(43023, 5222, TS_START + 220)
    f.c(XMPP_C_STREAM)
    f.s(XMPP_S_STREAM)
    f.c(b"<starttls xmlns='urn:ietf:params:xml:ns:xmpp-tls'/>")
    f.s(b"<failure xmlns='urn:ietf:params:xml:ns:xmpp-tls'/>")
    return f.done()


def sec_xmpp_server_first():
    """No SYNs and no client stream header, so the first packet is the
    server's header with <starttls> in its features, which is the offer and
    not the request. The request and the <proceed/> then travel the other way
    round from a session that has its start"""
    f = Flow(43035, 5222, TS_START + 340, handshake=False)
    f.s(XMPP_S_STREAM)
    f.c(b"<starttls xmlns='urn:ietf:params:xml:ns:xmpp-tls'/>")
    f.s(b"<proceed xmlns='urn:ietf:params:xml:ns:xmpp-tls'/>")
    return f.tls('xmpp-server-first.starttls.test').done()


###############################################################################
# TDS (MSSQL)
###############################################################################
def tds_pkt(ptype, payload, status=0x01, packet=1):
    """TDS header: type, status (end of message), length, SPID, packet id, window.
    A message sent as several packets has the status 0 on all but the last
    and counts the packet id up, tshark only puts them back together then"""
    return bytes([ptype, status]) + struct.pack('>HHBB', 8 + len(payload), 0, packet, 0) + payload


def tds_prelogin(encryption):
    """VERSION and ENCRYPTION options, offsets relative to the payload"""
    options = [(0x00, struct.pack('>BBHH', 16, 0, 4000, 0)), (0x01, bytes([encryption]))]
    off = len(options) * 5 + 1
    tokens = b''
    data = b''
    for token, value in options:
        tokens += bytes([token]) + struct.pack('>HH', off, len(value))
        data += value
        off += len(value)
    return tokens + b'\xff' + data


def tds_login7(user):
    """Smallest LOGIN7 the parser reads a username out of"""
    name = user.encode('utf-16-le')
    fixed = bytearray(94)
    fixed[40:42] = struct.pack('<H', 94)
    fixed[42:44] = struct.pack('<H', len(user))
    data = bytes(fixed) + name
    return struct.pack('<I', len(data)) + data[4:]


def sec_tds_accepted():
    """ENCRYPT_ON both ways, the handshake travels in 0x12 PRELOGIN packets in
    both directions and the encrypted LOGIN7 after it is a bare TLS record"""
    f = Flow(43024, 1433, TS_START + 230)
    f.c(tds_pkt(0x12, tds_prelogin(0x01)))
    f.s(tds_pkt(0x04, tds_prelogin(0x01)))
    return f.tls('db.starttls.test', lambda b: tds_pkt(0x12, b)).done()


def sec_tds_refused():
    """ENCRYPT_NOT_SUP from the server, the LOGIN7 is in the clear"""
    f = Flow(43025, 1433, TS_START + 240)
    f.c(tds_pkt(0x12, tds_prelogin(0x02)))
    f.s(tds_pkt(0x04, tds_prelogin(0x02)))
    f.c(tds_pkt(0x10, tds_login7('tds-cleartext')))
    return f.done()


def sec_tds_split():
    """A real certificate doesn't fit the way the tidy session has it. The
    Certificate message starts 2 bytes from the end of the first TLS record,
    so not even its header is whole, carries on through a second record and
    ends in a third. The three records are one PRELOGIN message sent as two
    TDS packets that cut the second record in half"""
    f = Flow(43038, 1433, TS_START + 370)
    f.c(tds_pkt(0x12, tds_prelogin(0x01)))
    f.s(tds_pkt(0x04, tds_prelogin(0x01)))
    f.c(tds_pkt(0x12, client_hello('db-split.starttls.test', 43038)))

    hello, certificate, done = server_handshakes(43038)
    rec1 = record(0x16, hello + certificate[:2])
    rec2 = record(0x16, certificate[2:200])
    rec3 = record(0x16, certificate[200:] + done)
    flight = rec1 + rec2 + rec3
    cut = len(rec1) + len(rec2) // 2
    f.s(tds_pkt(0x12, flight[:cut], status=0x00, packet=1))
    f.s(tds_pkt(0x12, flight[cut:], packet=2))
    return f.tls_finish(lambda b: tds_pkt(0x12, b)).done()


def sec_tds_response():
    """A server that answers the handshake in 0x04 tabular result packets, the
    way it answers everything else, here as two that cut the record in half"""
    f = Flow(43039, 1433, TS_START + 380)
    f.c(tds_pkt(0x12, tds_prelogin(0x01)))
    f.s(tds_pkt(0x04, tds_prelogin(0x01)))
    f.c(tds_pkt(0x12, client_hello('db-response.starttls.test', 43039)))

    flight = server_flight(43039)
    cut = len(flight) // 2
    f.s(tds_pkt(0x04, flight[:cut], status=0x00, packet=1))
    f.s(tds_pkt(0x04, flight[cut:], packet=2))
    return f.tls_finish(lambda b: tds_pkt(0x12, b)).done()


###############################################################################
# Diameter
###############################################################################
def avp(code, data):
    body = struct.pack('>IB', code, 0x40) + struct.pack('>I', 8 + len(data))[1:] + data
    return body + bytes((4 - len(data) % 4) % 4)


def avp_u32(code, value):
    return avp(code, struct.pack('>I', value))


def diameter_msg(code, request, avps, hbh):
    body = b''.join(avps)
    return (bytes([1]) + struct.pack('>I', 20 + len(body))[1:] +
            bytes([0x80 if request else 0x00]) + struct.pack('>I', code)[1:] +
            struct.pack('>III', 0, hbh, hbh) + body)


def diameter_cap(host, request, inband, result=None):
    avps = []
    if result is not None:
        avps.append(avp_u32(268, result))                       # Result-Code
    avps += [avp(264, host.encode()),                           # Origin-Host
             avp(296, b'starttls.test'),                        # Origin-Realm
             avp(257, struct.pack('>H', 1) + bytes([10, 43, 0, 1 if request else 2])),  # Host-IP-Address
             avp_u32(266, 0),                                   # Vendor-Id
             avp(269, b'arkime-starttls-test')]                 # Product-Name
    if inband is not None:
        for value in inband if isinstance(inband, list) else [inband]:
            avps.append(avp_u32(299, value))                    # Inband-Security-Id
    return diameter_msg(257, request, avps, 0x1000)


def sec_diameter_accepted():
    f = Flow(43026, 3868, TS_START + 250)
    f.c(diameter_cap('client.starttls.test', True, 1))
    f.s(diameter_cap('server.starttls.test', False, 1, 2001))
    return f.tls('diameter.starttls.test').done()


def sec_diameter_refused():
    """The answer chooses no inband security, so the Device-Watchdog after it
    is still Diameter"""
    f = Flow(43027, 3868, TS_START + 260)
    f.c(diameter_cap('client.starttls.test', True, 1))
    f.s(diameter_cap('server.starttls.test', False, 0, 2001))
    f.c(diameter_msg(280, True, [avp(264, b'watchdog-cleartext.starttls.test'), avp(296, b'starttls.test')], 0x2000))
    f.s(diameter_msg(280, False, [avp_u32(268, 2001), avp(264, b'server.starttls.test'), avp(296, b'starttls.test')], 0x2000))
    return f.done()


def sec_diameter_listed():
    """A CER can list every mechanism it supports, TLS doesn't have to be the
    last of them"""
    f = Flow(43034, 3868, TS_START + 330)
    f.c(diameter_cap('client.starttls.test', True, [1, 0]))
    f.s(diameter_cap('server.starttls.test', False, 1, 2001))
    return f.tls('diameter-listed.starttls.test').done()


SECTIONS = [
    sec_imap_accepted,
    sec_imap_refused,
    sec_pop3_accepted,
    sec_pop3_refused,
    sec_postgresql_accepted,
    sec_postgresql_refused,
    sec_mysql_accepted,
    sec_mysql_cleartext,
    sec_ldap_accepted,
    sec_ldap_whoami,
    sec_smtp_accepted,
    sec_smtp_refused,
    sec_adb_accepted,
    sec_ftp_accepted,
    sec_ftp_refused,
    sec_rdp_accepted,
    sec_rdp_standard,
    sec_irc_accepted,
    sec_irc_refused,
    sec_nntp_accepted,
    sec_nntp_refused,
    sec_xmpp_accepted,
    sec_xmpp_refused,
    sec_tds_accepted,
    sec_tds_refused,
    sec_diameter_accepted,
    sec_diameter_refused,
    sec_imap_pipelined,
    sec_imap_append,
    sec_pop3_pipelined,
    sec_smtp_pipelined,
    sec_ftp_pipelined,
    sec_nntp_pipelined,
    sec_diameter_listed,
    sec_xmpp_server_first,
    sec_irc_first_accepted,
    sec_irc_first_refused,
    sec_tds_split,
    sec_tds_response,
    sec_irc_server_first,
    sec_imap_short_hello,
    sec_irc_first_notice,
    sec_irc_notice_text,
    sec_irc_lower_case,
    sec_pop3_pipelined_err,
    sec_smtp_pipelined_err,
    sec_ldap_refused,
    sec_ldap_long,
    sec_ldap_primitive,
    sec_ldap_big_header,
    sec_ldap_not_ldap,
]


def main():
    outpath = sys.argv[1] if len(sys.argv) > 1 else 'pcap/starttls_synthetic.pcap'
    out = struct.pack('<IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 65535, 1)
    for section in SECTIONS:
        out += section()
    with open(outpath, 'wb') as f:
        f.write(out)
    print('Created ' + outpath)


if __name__ == '__main__':
    main()
