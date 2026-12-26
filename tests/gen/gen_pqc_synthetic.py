#!/usr/bin/env python3
"""Regenerate tests/pcap/pqc_synthetic.pcap in full.

Key exchanges that are post-quantum, hybrid or classical, one session each, for
the crypto.kex and crypto.kex.offer fields and the group names behind them:

  TLS 1.3 over TCP
    1  client offers hybrid, pqc and classical, server selects MLKEM1024 (pqc)
    2  server selects SecP384r1MLKEM1024 (hybrid), its ServerHello is two segments
    3  client offers X25519MLKEM768, server selects x25519 (the server said no)
    4  TLS 1.2 with RSA key exchange and no groups at all (classical)
  QUIC v1, the Initial packets are really encrypted
    5  server selects X25519MLKEM768, its ServerHello is split across two Initial
       packets that arrive out of order, then both sides send 1-RTT packets
    6  Retry, then a HelloRetryRequest, then a ServerHello selecting MLKEM768
  SSH
    7  client offers pqc, hybrid and classical, server only has mlkem768-sha256
  IKEv2 IKE_SA_INIT
    8  curve25519 with ml-kem-768 as an additional key exchange (hybrid), the
       initiator also offers it without one
    9  ml-kem-512 as the only key exchange (pqc)
  The cases around those
   10  TLS client offers only post-quantum groups, a GREASE value and a private
       group, server selects SecP256r1MLKEM768
   11  TLS server selects a private group Arkime has no name for (unknown)
   12  TLS with the Kyber draft groups under both ids they had (hybrid)
   13  TLS HelloRetryRequest, then a ServerHello selecting X25519MLKEM768
   14  TLS 1.3 resumption from a pre-shared key alone, no key exchange at all
   15  QUIC v2, the server greases the fixed bit, sends something shaped like a
       Retry with version 0, an ACK with ECN counts and a coalesced Handshake
       packet, and its ServerHello selecting MLKEM1024 takes two Initial packets
   16  QUIC ServerHello with a 2400 byte share from a private group, it takes
       three Initial packets (unknown)
   17  SSH client offers a hybrid, the server only has classical methods
   18  SSH client offers only classical, one a gss method whose mechanism text
       happens to hold post-quantum names, and the server never sends a KEXINIT
   19  IKEv2 with a required classical and an optional post-quantum additional
       key exchange, the responder leaves the post-quantum one out (classical)
   20  IKEv2 ml-kem-1024 with curve448 as an additional key exchange (hybrid)
   21  IKEv2 with a private key exchange method (unknown)
   22  IKEv2 ecp384 with a post-quantum preshared key (RFC 8784), both sides
       send USE_PPK (hybrid)
   23  IKEv2 where only the initiator sends USE_PPK (classical)
   24  QUIC ServerHello with more CRYPTO data than Arkime keeps for a side,
       nothing is decoded from it. tshark has no such limit and does
   25  SSH where both sides prefer a private method Arkime has no name for
       (unknown)
   26  SSH between Dropbears with only classical methods, their kexguess2
       pseudo-method isn't a method (classical)

The key shares, ciphertexts and nonces are filler bytes of the right length.

Needs the cryptography package for the QUIC packet protection.
Run from the tests directory:  python3 gen/gen_pqc_synthetic.py
"""

import hashlib
import hmac
import struct
import sys

from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
from cryptography.hazmat.primitives.ciphers.aead import AESGCM

TS_START = 1764547200.0

CMAC = bytes.fromhex('02ee00000001')
SMAC = bytes.fromhex('02ee00000002')


def fill(n, seed):
    """n filler bytes that differ by seed"""
    out = b''
    i = 0
    while len(out) < n:
        out += hashlib.sha256(b'%d-%d' % (seed, i)).digest()
        i += 1
    return out[:n]


# ---- ethernet, ip, tcp, udp -----------------------------------------------
def csum(data):
    if len(data) & 1:
        data += b'\0'
    s = sum(struct.unpack('>' + str(len(data) // 2) + 'H', data))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return (~s) & 0xffff


def ip4(addr):
    return bytes(map(int, addr.split('.')))


def ip_hdr(src, dst, proto, payloadLen):
    ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + payloadLen, 1, 0x4000, 64, proto, 0,
                     ip4(src), ip4(dst))
    return ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]


def tcp(src, dst, smac, dmac, sport, dport, seq, ack, flags, payload=b''):
    ip = ip_hdr(src, dst, 6, 20 + len(payload))
    t = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, 0x50, flags, 8192, 0, 0)
    pseudo = ip[12:20] + struct.pack('>BBH', 0, 6, 20 + len(payload))
    t = t[:16] + struct.pack('>H', csum(pseudo + t + payload)) + t[18:]
    return dmac + smac + b'\x08\x00' + ip + t + payload


def udp(src, dst, smac, dmac, sport, dport, payload):
    ip = ip_hdr(src, dst, 17, 8 + len(payload))
    u = struct.pack('>HHHH', sport, dport, 8 + len(payload), 0)
    pseudo = ip[12:20] + struct.pack('>BBH', 0, 17, 8 + len(payload))
    u = u[:6] + struct.pack('>H', csum(pseudo + u + payload) or 0xffff)
    return dmac + smac + b'\x08\x00' + ip + u + payload


def records(pkts, start, step=0.02):
    out = b''
    for i, pkt in enumerate(pkts):
        ts = start + i * step
        out += struct.pack('<IIII', int(ts), int((ts % 1) * 1000000), len(pkt), len(pkt)) + pkt
    return out


def tcp_stream(cli, srv, cport, sport, frames, start):
    """A whole TCP session, frames is a list of (fromClient, payload)"""
    cseq, sseq = 1000, 5000
    pkts = [tcp(cli, srv, CMAC, SMAC, cport, sport, cseq, 0, 0x02),
            tcp(srv, cli, SMAC, CMAC, sport, cport, sseq, cseq + 1, 0x12),
            tcp(cli, srv, CMAC, SMAC, cport, sport, cseq + 1, sseq + 1, 0x10)]
    cseq += 1
    sseq += 1
    for fromClient, payload in frames:
        if fromClient:
            pkts.append(tcp(cli, srv, CMAC, SMAC, cport, sport, cseq, sseq, 0x18, payload))
            cseq += len(payload)
            pkts.append(tcp(srv, cli, SMAC, CMAC, sport, cport, sseq, cseq, 0x10))
        else:
            pkts.append(tcp(srv, cli, SMAC, CMAC, sport, cport, sseq, cseq, 0x18, payload))
            sseq += len(payload)
            pkts.append(tcp(cli, srv, CMAC, SMAC, cport, sport, cseq, sseq, 0x10))
    pkts.append(tcp(cli, srv, CMAC, SMAC, cport, sport, cseq, sseq, 0x11))
    pkts.append(tcp(srv, cli, SMAC, CMAC, sport, cport, sseq, cseq + 1, 0x11))
    pkts.append(tcp(cli, srv, CMAC, SMAC, cport, sport, cseq + 1, sseq + 1, 0x10))
    return records(pkts, start)


def udp_stream(cli, srv, cport, sport, frames, start):
    pkts = []
    for fromClient, payload in frames:
        if fromClient:
            pkts.append(udp(cli, srv, CMAC, SMAC, cport, sport, payload))
        else:
            pkts.append(udp(srv, cli, SMAC, CMAC, sport, cport, payload))
    return records(pkts, start)


# ---- TLS --------------------------------------------------------------------
# Supported Groups and their key share sizes (client, server)
X25519 = 0x001d
SECP256R1 = 0x0017
SECP384R1 = 0x0018
MLKEM768 = 0x0201
MLKEM1024 = 0x0202
X25519MLKEM768 = 0x11ec
SECP384R1MLKEM1024 = 0x11ed
SECP256R1MLKEM768 = 0x11eb
X25519KYBER768 = 0x6399       # X25519Kyber768Draft00
X25519KYBER768_OLD = 0xfe31   # the id it had first
PRIVATE_GROUP = 0xfe99
GREASE = 0x0a0a
SHARE = {X25519: (32, 32), SECP256R1: (65, 65), MLKEM768: (1184, 1088), MLKEM1024: (1568, 1568),
         X25519MLKEM768: (1216, 1120), SECP384R1MLKEM1024: (1665, 1665), SECP256R1MLKEM768: (1249, 1153),
         X25519KYBER768: (1216, 1120), PRIVATE_GROUP: (48, 48)}

HRR_RANDOM = hashlib.sha256(b'HelloRetryRequest').digest()


def ext(etype, body):
    return struct.pack('>HH', etype, len(body)) + body


def handshake(htype, body):
    return struct.pack('>B', htype) + struct.pack('>I', len(body))[1:] + body


def client_hello(seed, groups, share, sni, alpn=None, quic=False, tls13=True):
    """groups goes in supported_groups, share is the one group a key is sent for"""
    exts = ext(0, struct.pack('>HBH', len(sni) + 3, 0, len(sni)) + sni)
    if groups:
        exts += ext(10, struct.pack('>H', len(groups) * 2) + b''.join(struct.pack('>H', g) for g in groups))
    exts += ext(13, struct.pack('>HHHH', 6, 0x0403, 0x0804, 0x0401))
    if alpn:
        exts += ext(16, struct.pack('>HB', len(alpn) + 1, len(alpn)) + alpn)
    if tls13:
        exts += ext(43, b'\x02\x03\x04')
        key = fill(SHARE[share][0], seed)
        exts += ext(51, struct.pack('>HHH', len(key) + 4, share, len(key)) + key)
        ciphers = struct.pack('>HHHH', 6, 0x1301, 0x1302, 0x1303)
    else:
        ciphers = struct.pack('>HHH', 4, 0x009c, 0x002f)
    if quic:
        # quic_transport_parameters: initial_source_connection_id
        exts += ext(57, b'\x0f\x08' + fill(8, seed + 1))
    sid = b'' if quic or not tls13 else fill(32, seed + 2)
    body = b'\x03\x03' + fill(32, seed + 3) + bytes([len(sid)]) + sid + ciphers + b'\x01\x00'
    return handshake(1, body + struct.pack('>H', len(exts)) + exts)


def server_hello(seed, group, quic=False, retry=False, sid=b'', keyLen=0):
    """A TLS 1.3 ServerHello selecting group, or the HelloRetryRequest asking for it.
    With no group it resumes from a pre-shared key without a key exchange"""
    exts = ext(43, b'\x03\x04')
    if retry:
        exts += ext(51, struct.pack('>H', group))
    elif group is None:
        exts += ext(41, b'\x00\x00')
    else:
        key = fill(keyLen or SHARE[group][1], seed)
        exts += ext(51, struct.pack('>HH', group, len(key)) + key)
    random = HRR_RANDOM if retry else fill(32, seed + 1)
    body = b'\x03\x03' + random + bytes([len(sid)]) + sid + b'\x13\x01\x00'
    return handshake(2, body + struct.pack('>H', len(exts)) + exts)


def record(hs, version=0x0303):
    return struct.pack('>BHH', 22, version, len(hs)) + hs


def sec_tls_pqc():
    """Session 1: every kind offered, the server selects ML-KEM alone"""
    ch = client_hello(100, [MLKEM1024, SECP384R1MLKEM1024, X25519MLKEM768, X25519, SECP256R1], X25519, b'pqc.example.com')
    sid = ch[4 + 2 + 32 + 1:4 + 2 + 32 + 1 + 32]
    sh = record(server_hello(110, MLKEM1024, sid=sid))
    return tcp_stream('10.40.0.1', '10.40.1.1', 40001, 443,
                      [(True, record(ch, 0x0301)), (False, sh[:1400]), (False, sh[1400:])], TS_START)


def sec_tls_hybrid():
    """Session 2: the server selects a hybrid, in two segments"""
    ch = client_hello(200, [SECP384R1MLKEM1024, X25519MLKEM768, SECP384R1, X25519], X25519, b'hybrid.example.com')
    sid = ch[4 + 2 + 32 + 1:4 + 2 + 32 + 1 + 32]
    sh = record(server_hello(210, SECP384R1MLKEM1024, sid=sid))
    return tcp_stream('10.40.0.2', '10.40.1.2', 40002, 443,
                      [(True, record(ch, 0x0301)), (False, sh[:1400]), (False, sh[1400:])], TS_START + 1)


def sec_tls_refused():
    """Session 3: a hybrid offered, the server selects x25519"""
    ch = client_hello(300, [X25519MLKEM768, X25519, SECP256R1], X25519, b'classical.example.com')
    sid = ch[4 + 2 + 32 + 1:4 + 2 + 32 + 1 + 32]
    sh = record(server_hello(310, X25519, sid=sid))
    return tcp_stream('10.40.0.3', '10.40.1.3', 40003, 443,
                      [(True, record(ch, 0x0301)), (False, sh)], TS_START + 2)


def sec_tls12_rsa():
    """Session 4: TLS 1.2, RSA key exchange, no supported_groups"""
    ch = client_hello(400, [], None, b'legacy.example.com', tls13=False)
    body = b'\x03\x03' + fill(32, 410) + b'\x00' + b'\x00\x9c\x00' + struct.pack('>H', 5) + ext(0xff01, b'\x00')
    sh = record(handshake(2, body))
    return tcp_stream('10.40.0.4', '10.40.1.4', 40004, 443,
                      [(True, record(ch, 0x0301)), (False, sh)], TS_START + 3)


# ---- QUIC -------------------------------------------------------------------
QUIC_V1_SALT = bytes.fromhex('38762cf7f55934b34d179ae6a4c80cadccbb7f0a')
QUIC_V2_SALT = bytes.fromhex('0dede3def700a6db819381be6e269dcbf9bd2ed9')
QUIC_V2 = b'\x6b\x33\x43\xcf'
RETRY_KEY = bytes.fromhex('be0c690b9f66575a1d766b54e368c84e')
RETRY_NONCE = bytes.fromhex('461599d35d632bf2239825bb')


def varint(v):
    if v < 0x40:
        return bytes([v])
    if v < 0x4000:
        return struct.pack('>H', v | 0x4000)
    return struct.pack('>I', v | 0x80000000)


def hkdf_expand_label(secret, label, length):
    label = b'tls13 ' + label
    info = struct.pack('>HB', length, len(label)) + label + b'\x00'
    out = b''
    t = b''
    i = 1
    while len(out) < length:
        t = hmac.new(secret, t + info + bytes([i]), hashlib.sha256).digest()
        out += t
        i += 1
    return out[:length]


def initial_keys(dcid, server, v2=False):
    """The key, iv and header protection key one side protects its Initial packets with"""
    initial = hmac.new(QUIC_V2_SALT if v2 else QUIC_V1_SALT, dcid, hashlib.sha256).digest()
    secret = hkdf_expand_label(initial, b'server in' if server else b'client in', 32)
    quic = b'quicv2 ' if v2 else b'quic '
    return (hkdf_expand_label(secret, quic + b'key', 16), hkdf_expand_label(secret, quic + b'iv', 12),
            hkdf_expand_label(secret, quic + b'hp', 16))


def crypto_frame(offset, data):
    return b'\x06' + varint(offset) + varint(len(data)) + data


ACK = b'\x02\x00\x00\x00\x00'  # acks packet 0, no delay, no extra ranges
ACK_ECN = b'\x03\x00\x00\x00\x00\x01\x00\x00'  # the same with its three ECN counts


def initial(keyCid, server, dcid, scid, pn, frames, token=b'', padTo=0, v2=False, grease=False):
    """An Initial packet protected with the keys that come from keyCid, padTo is the datagram size.
    Version 2 numbers the Initial type 1, grease clears the fixed bit (RFC 9287)"""
    key, iv, hp = initial_keys(keyCid, server, v2)
    pnBytes = struct.pack('>H', pn)
    first = (0xd1 if v2 else 0xc1) & (0xbf if grease else 0xff)
    version = QUIC_V2 if v2 else b'\x00\x00\x00\x01'
    hdr = bytes([first]) + version + bytes([len(dcid)]) + dcid + bytes([len(scid)]) + scid + varint(len(token)) + token
    if padTo:
        frames += b'\x00' * (padTo - len(hdr) - 2 - len(pnBytes) - len(frames) - 16)
    hdr += struct.pack('>H', (len(pnBytes) + len(frames) + 16) | 0x4000) + pnBytes
    nonce = iv[:-2] + bytes(a ^ b for a, b in zip(iv[-2:], pnBytes))
    sealed = AESGCM(key).encrypt(nonce, frames, hdr)
    enc = Cipher(algorithms.AES(hp), modes.ECB()).encryptor()
    mask = enc.update(sealed[2:18])
    hdr = bytes([hdr[0] ^ (mask[0] & 0x0f)]) + hdr[1:-2] + bytes(a ^ b for a, b in zip(pnBytes, mask[1:3]))
    return hdr + sealed


def retry(odcid, dcid, scid, token):
    pkt = b'\xf0' + b'\x00\x00\x00\x01' + bytes([len(dcid)]) + dcid + bytes([len(scid)]) + scid + token
    tag = AESGCM(RETRY_KEY).encrypt(RETRY_NONCE, b'', bytes([len(odcid)]) + odcid + pkt)
    return pkt + tag


def short(dcid, seed):
    """A 1-RTT packet, all Arkime looks at is the header form and fixed bit"""
    return b'\x40' + dcid + fill(60, seed)


def sec_quic_hybrid():
    """Session 5: the ServerHello is split across two Initial packets, the second arrives first"""
    odcid = fill(8, 500)
    ccid = fill(8, 501)
    scid = fill(8, 502)
    ch = client_hello(510, [X25519MLKEM768, X25519, SECP256R1], X25519, b'quic.example.com', alpn=b'h3', quic=True)
    sh = server_hello(520, X25519MLKEM768, quic=True)
    return udp_stream('10.40.0.5', '10.40.1.5', 40005, 443, [
        (True, initial(odcid, False, odcid, ccid, 0, crypto_frame(0, ch), padTo=1200)),
        (False, initial(odcid, True, ccid, scid, 1, crypto_frame(700, sh[700:]), padTo=1200)),
        (False, initial(odcid, True, ccid, scid, 0, ACK + crypto_frame(0, sh[:700]), padTo=1200)),
        (True, short(scid, 530)),
        (False, short(ccid, 531)),
    ], TS_START + 4)


def sec_quic_retry():
    """Session 6: Retry, HelloRetryRequest, then the ServerHello"""
    odcid = fill(8, 600)
    ccid = fill(8, 601)
    rcid = fill(8, 602)   # the Retry's Source Connection ID, the keys come from it afterwards
    scid = fill(8, 603)
    token = fill(24, 604)
    groups = [MLKEM768, X25519MLKEM768, X25519]
    ch1 = client_hello(610, groups, X25519, b'retry.example.com', alpn=b'h3', quic=True)
    hrr = server_hello(620, MLKEM768, quic=True, retry=True)
    ch2 = client_hello(610, groups, MLKEM768, b'retry.example.com', alpn=b'h3', quic=True)
    sh = server_hello(630, MLKEM768, quic=True)
    return udp_stream('10.40.0.6', '10.40.1.6', 40006, 443, [
        (True, initial(odcid, False, odcid, ccid, 0, crypto_frame(0, ch1), padTo=1200)),
        (False, retry(odcid, ccid, rcid, token)),
        (True, initial(rcid, False, rcid, ccid, 1, crypto_frame(0, ch1), token=token, padTo=1200)),
        (False, initial(rcid, True, ccid, scid, 0, ACK + crypto_frame(0, hrr))),
        (True, initial(rcid, False, scid, ccid, 2, ACK + crypto_frame(len(ch1), ch2[:1000]), padTo=1200)),
        (True, initial(rcid, False, scid, ccid, 3, crypto_frame(len(ch1) + 1000, ch2[1000:]), padTo=1200)),
        (False, initial(rcid, True, ccid, scid, 1, ACK + crypto_frame(len(hrr), sh), padTo=1200)),
        (True, short(scid, 640)),
        (False, short(ccid, 641)),
    ], TS_START + 5)


# ---- SSH --------------------------------------------------------------------
def name_list(names):
    s = ','.join(names).encode()
    return struct.pack('>I', len(s)) + s


def kexinit(seed, kex):
    lists = [kex, ['ssh-ed25519', 'rsa-sha2-512'],
             ['chacha20-poly1305@openssh.com', 'aes256-gcm@openssh.com'], ['chacha20-poly1305@openssh.com', 'aes256-gcm@openssh.com'],
             ['hmac-sha2-256-etm@openssh.com'], ['hmac-sha2-256-etm@openssh.com'],
             ['none'], ['none'], [], []]
    body = b'\x14' + fill(16, seed) + b''.join(name_list(names) for names in lists) + b'\x00' + b'\x00\x00\x00\x00'
    pad = 8 - (len(body) + 5) % 8
    if pad < 4:
        pad += 8
    return struct.pack('>IB', len(body) + pad + 1, pad) + body + b'\x00' * pad


def sec_ssh_pqc():
    """Session 7: the only method both sides have is ML-KEM alone"""
    client = ['mlkem768x25519-sha256', 'mlkem768-sha256', 'sntrup761x25519-sha512', 'curve25519-sha256', 'ext-info-c', 'kex-strict-c-v00@openssh.com']
    server = ['mlkem768-sha256', 'kex-strict-s-v00@openssh.com']
    return tcp_stream('10.40.0.7', '10.40.1.7', 40007, 22, [
        (True, b'SSH-2.0-OpenSSH_10.2\r\n'),
        (False, b'SSH-2.0-OpenSSH_10.2\r\n'),
        (True, kexinit(700, client)),
        (False, kexinit(710, server)),
    ], TS_START + 6)


# ---- IKEv2 ------------------------------------------------------------------
ENCR, PRF, INTEG, KE, ADDKE1, ADDKE2 = 1, 2, 3, 4, 6, 7
IKE_ECP384 = 20
IKE_CURVE25519 = 31
IKE_CURVE448 = 32
IKE_GOST256 = 33
IKE_MLKEM512 = 35
IKE_MLKEM768 = 36
IKE_MLKEM1024 = 37
IKE_PRIVATE = 1025


def ike_payload(nextPayload, body):
    return struct.pack('>BBH', nextPayload, 0, len(body) + 4) + body


def ike_proposal(num, last, transforms):
    """transforms is a list of (type, id) or (type, id, keyLength)"""
    out = b''
    for i, t in enumerate(transforms):
        attr = struct.pack('>HH', 0x800e, t[2]) if len(t) > 2 else b''
        out += struct.pack('>BBHBBH', 0 if i == len(transforms) - 1 else 3, 0, 8 + len(attr), t[0], 0, t[1]) + attr
    return struct.pack('>BBHBBBB', 0 if last else 2, 0, 8 + len(out), num, 1, 0, len(transforms)) + out


INTERMEDIATE_EXCHANGE_SUPPORTED = 16438
USE_PPK = 16435


def ike_sa_init(seed, ispi, rspi, proposals, keGroup, keLen, notifies=(INTERMEDIATE_EXCHANGE_SUPPORTED,)):
    """SA, KE, Nonce and the notifies"""
    body = ike_payload(34, b''.join(proposals))
    body += ike_payload(40, struct.pack('>HH', keGroup, 0) + fill(keLen, seed))
    body += ike_payload(41 if notifies else 0, fill(32, seed + 1))
    for i, notify in enumerate(notifies):
        body += ike_payload(0 if i == len(notifies) - 1 else 41, struct.pack('>BBH', 0, 0, notify))
    flags = 0x20 if rspi else 0x08
    return ispi + (rspi or b'\x00' * 8) + struct.pack('>BBBBII', 33, 0x20, 34, flags, 0, 28 + len(body)) + body


def sec_ike_hybrid():
    """Session 8: ml-kem-768 as an additional key exchange, offered with and without"""
    ispi = fill(8, 800)
    rspi = fill(8, 801)
    common = [(ENCR, 20, 256), (PRF, 7), (KE, IKE_CURVE25519)]
    request = [ike_proposal(1, False, common + [(ADDKE1, IKE_MLKEM768)]), ike_proposal(2, True, common)]
    response = [ike_proposal(1, True, common + [(ADDKE1, IKE_MLKEM768)])]
    return udp_stream('10.40.0.8', '10.40.1.8', 500, 500, [
        (True, ike_sa_init(810, ispi, None, request, IKE_CURVE25519, 32)),
        (False, ike_sa_init(820, ispi, rspi, response, IKE_CURVE25519, 32)),
    ], TS_START + 7)


def sec_ike_pqc():
    """Session 9: ml-kem-512 is the key exchange"""
    ispi = fill(8, 900)
    rspi = fill(8, 901)
    proposal = [ike_proposal(1, True, [(ENCR, 20, 256), (PRF, 7), (KE, IKE_MLKEM512)])]
    return udp_stream('10.40.0.9', '10.40.1.9', 500, 500, [
        (True, ike_sa_init(910, ispi, None, proposal, IKE_MLKEM512, 800)),
        (False, ike_sa_init(920, ispi, rspi, proposal, IKE_MLKEM512, 768)),
    ], TS_START + 8)


# ---- The cases around those -------------------------------------------------
def tls_session(num, ch, serverRecords):
    return tcp_stream('10.40.0.%d' % num, '10.40.1.%d' % num, 40000 + num, 443,
                      [(True, record(ch, 0x0301))] + [(False, r) for r in serverRecords], TS_START + num - 1)


def session_id(ch):
    return ch[4 + 2 + 32 + 1:4 + 2 + 32 + 1 + 32]


def sec_tls_pq_only():
    """Session 10: nothing classical offered"""
    ch = client_hello(1000, [GREASE, SECP256R1MLKEM768, X25519MLKEM768, MLKEM768, PRIVATE_GROUP], X25519MLKEM768, b'pqonly.example.com')
    return tls_session(10, ch, [record(server_hello(1010, SECP256R1MLKEM768, sid=session_id(ch)))])


def sec_tls_unknown():
    """Session 11: the server selects a group from the private use range"""
    ch = client_hello(1100, [PRIVATE_GROUP, X25519], PRIVATE_GROUP, b'private.example.com')
    return tls_session(11, ch, [record(server_hello(1110, PRIVATE_GROUP, sid=session_id(ch)))])


def sec_tls_kyber():
    """Session 12: the Kyber drafts that came before ML-KEM"""
    ch = client_hello(1200, [X25519KYBER768, X25519KYBER768_OLD, X25519], X25519KYBER768, b'kyber.example.com')
    return tls_session(12, ch, [record(server_hello(1210, X25519KYBER768, sid=session_id(ch)))])


def sec_tls_hrr():
    """Session 13: the client sent an x25519 share, the server asks for the hybrid instead"""
    groups = [X25519MLKEM768, X25519]
    ch1 = client_hello(1300, groups, X25519, b'hrr.example.com')
    sid = session_id(ch1)
    ch2 = client_hello(1300, groups, X25519MLKEM768, b'hrr.example.com')
    ccs = b'\x14\x03\x03\x00\x01\x01'
    return tcp_stream('10.40.0.13', '10.40.1.13', 40013, 443, [
        (True, record(ch1, 0x0301)),
        (False, record(server_hello(1310, X25519MLKEM768, retry=True, sid=sid)) + ccs),
        (True, ccs + record(ch2)),
        (False, record(server_hello(1320, X25519MLKEM768, sid=sid))),
    ], TS_START + 12)


def sec_tls_psk():
    """Session 14: resumed from a pre-shared key alone, the ServerHello has no key_share"""
    ch = client_hello(1400, [X25519MLKEM768, X25519], X25519, b'resume.example.com')
    return tls_session(14, ch, [record(server_hello(1410, None, sid=session_id(ch)))])


def sec_quic_v2():
    """Session 15: QUIC v2 and the things a server's first packets can hold besides its ServerHello"""
    odcid = fill(8, 1500)
    ccid = fill(8, 1501)
    scid = fill(8, 1502)
    ch = client_hello(1510, [MLKEM1024, X25519MLKEM768, X25519], X25519, b'quicv2.example.com', alpn=b'h3', quic=True)
    sh = server_hello(1520, MLKEM1024, quic=True)
    # Version 0 with the type bits a version 1 Retry has, its connection id must not be used for the keys
    notRetry = b'\xf5' + b'\x00\x00\x00\x00' + bytes([len(ccid)]) + ccid + b'\x08' + fill(8, 1503) + QUIC_V2 + b'\x00\x00\x00\x01' + fill(24, 1504)
    # A Handshake packet (type 3 in v2) after the Initial in the same datagram
    handshake = b'\xf0' + QUIC_V2 + bytes([len(ccid)]) + ccid + bytes([len(scid)]) + scid + varint(200) + fill(200, 1505)
    return udp_stream('10.40.0.15', '10.40.1.15', 40015, 443, [
        (True, initial(odcid, False, odcid, ccid, 0, crypto_frame(0, ch), padTo=1200, v2=True)),
        (False, notRetry),
        (False, initial(odcid, True, ccid, scid, 0, ACK_ECN + crypto_frame(0, sh[:900]), v2=True, grease=True)),
        (False, initial(odcid, True, ccid, scid, 1, crypto_frame(900, sh[900:]), v2=True, grease=True) + handshake),
        (True, short(scid, 1530)),
        (False, short(ccid, 1531)),
    ], TS_START + 14)


def sec_quic_large():
    """Session 16: a ServerHello with a 2400 byte share"""
    odcid = fill(8, 1600)
    ccid = fill(8, 1601)
    scid = fill(8, 1602)
    ch = client_hello(1610, [PRIVATE_GROUP, X25519MLKEM768, X25519], X25519, b'large.example.com', alpn=b'h3', quic=True)
    sh = server_hello(1620, PRIVATE_GROUP, quic=True, keyLen=2400)
    return udp_stream('10.40.0.16', '10.40.1.16', 40016, 443, [
        (True, initial(odcid, False, odcid, ccid, 0, crypto_frame(0, ch), padTo=1200)),
        (False, initial(odcid, True, ccid, scid, 0, ACK + crypto_frame(0, sh[:1000]), padTo=1200)),
        (False, initial(odcid, True, ccid, scid, 1, crypto_frame(1000, sh[1000:2000]), padTo=1200)),
        (False, initial(odcid, True, ccid, scid, 2, crypto_frame(2000, sh[2000:]), padTo=1200)),
        (True, short(scid, 1630)),
        (False, short(ccid, 1631)),
    ], TS_START + 15)


def sec_ssh_refused():
    """Session 17: a hybrid offered, the server only has classical methods"""
    client = ['mlkem768x25519-sha256', 'curve25519-sha256', 'diffie-hellman-group14-sha256', 'ext-info-c']
    server = ['curve25519-sha256', 'diffie-hellman-group14-sha256']
    return tcp_stream('10.40.0.17', '10.40.1.17', 40017, 22, [
        (True, b'SSH-2.0-OpenSSH_10.2\r\n'),
        (False, b'SSH-2.0-OpenSSH_8.9\r\n'),
        (True, kexinit(1700, client)),
        (False, kexinit(1710, server)),
    ], TS_START + 16)


def sec_ssh_no_answer():
    """Session 18: the server never sends its KEXINIT, and a gss mechanism isn't a method name"""
    client = ['gss-curve25519-sha256-hqcbikentruAAAAAAAAAAA==', 'curve25519-sha256@libssh.org', 'diffie-hellman-group14-sha256']
    return tcp_stream('10.40.0.18', '10.40.1.18', 40018, 22, [
        (True, b'SSH-2.0-OpenSSH_7.4\r\n'),
        (False, b'SSH-2.0-OpenSSH_10.2\r\n'),
        (True, kexinit(1800, client)),
    ], TS_START + 17)


def sec_ike_optional():
    """Session 19: the post-quantum additional key exchange can be left out, and is"""
    ispi = fill(8, 1900)
    rspi = fill(8, 1901)
    common = [(ENCR, 20, 256), (PRF, 7), (KE, IKE_CURVE25519), (ADDKE1, IKE_ECP384)]
    request = [ike_proposal(1, False, common + [(ADDKE2, IKE_MLKEM768), (ADDKE2, 0)]),
               ike_proposal(2, True, [(ENCR, 20, 256), (PRF, 7), (KE, IKE_GOST256)])]
    response = [ike_proposal(1, True, common + [(ADDKE2, 0)])]
    return udp_stream('10.40.0.19', '10.40.1.19', 500, 500, [
        (True, ike_sa_init(1910, ispi, None, request, IKE_CURVE25519, 32)),
        (False, ike_sa_init(1920, ispi, rspi, response, IKE_CURVE25519, 32)),
    ], TS_START + 18)


def sec_ike_pq_first():
    """Session 20: post-quantum first, a classical additional key exchange"""
    ispi = fill(8, 2000)
    rspi = fill(8, 2001)
    proposal = [ike_proposal(1, True, [(ENCR, 20, 256), (PRF, 7), (KE, IKE_MLKEM1024), (ADDKE1, IKE_CURVE448)])]
    return udp_stream('10.40.0.20', '10.40.1.20', 500, 500, [
        (True, ike_sa_init(2010, ispi, None, proposal, IKE_MLKEM1024, 1568)),
        (False, ike_sa_init(2020, ispi, rspi, proposal, IKE_MLKEM1024, 1568)),
    ], TS_START + 19)


def sec_ike_unknown():
    """Session 21: a key exchange method from the private use range"""
    ispi = fill(8, 2100)
    rspi = fill(8, 2101)
    proposal = [ike_proposal(1, True, [(ENCR, 20, 256), (PRF, 7), (KE, IKE_PRIVATE)])]
    return udp_stream('10.40.0.21', '10.40.1.21', 500, 500, [
        (True, ike_sa_init(2110, ispi, None, proposal, IKE_PRIVATE, 64)),
        (False, ike_sa_init(2120, ispi, rspi, proposal, IKE_PRIVATE, 64)),
    ], TS_START + 20)


def sec_ike_ppk():
    """Session 22: a classical exchange with a post-quantum preshared key (RFC 8784) on both sides"""
    ispi = fill(8, 2200)
    rspi = fill(8, 2201)
    proposal = [ike_proposal(1, True, [(ENCR, 20, 256), (PRF, 7), (KE, IKE_ECP384)])]
    return udp_stream('10.40.0.22', '10.40.1.22', 500, 500, [
        (True, ike_sa_init(2210, ispi, None, proposal, IKE_ECP384, 96, notifies=(USE_PPK,))),
        (False, ike_sa_init(2220, ispi, rspi, proposal, IKE_ECP384, 96, notifies=(INTERMEDIATE_EXCHANGE_SUPPORTED, USE_PPK))),
    ], TS_START + 21)


def sec_ike_ppk_refused():
    """Session 23: the initiator has a preshared key, the responder doesn't answer with one"""
    ispi = fill(8, 2300)
    rspi = fill(8, 2301)
    proposal = [ike_proposal(1, True, [(ENCR, 20, 256), (PRF, 7), (KE, IKE_ECP384)])]
    return udp_stream('10.40.0.23', '10.40.1.23', 500, 500, [
        (True, ike_sa_init(2310, ispi, None, proposal, IKE_ECP384, 96, notifies=(USE_PPK,))),
        (False, ike_sa_init(2320, ispi, rspi, proposal, IKE_ECP384, 96, notifies=())),
    ], TS_START + 22)


def sec_quic_too_large():
    """Session 24: a 9000 byte share, the ServerHello is past what is kept of a side's CRYPTO stream"""
    odcid = fill(8, 2400)
    ccid = fill(8, 2401)
    scid = fill(8, 2402)
    ch = client_hello(2410, [X25519MLKEM768, X25519], X25519, b'toolarge.example.com', alpn=b'h3', quic=True)
    sh = server_hello(2420, X25519MLKEM768, quic=True, keyLen=9000)
    frames = [(True, initial(odcid, False, odcid, ccid, 0, crypto_frame(0, ch), padTo=1200))]
    for pn, offset in enumerate(range(0, len(sh), 1100)):
        frames.append((False, initial(odcid, True, ccid, scid, pn, crypto_frame(offset, sh[offset:offset + 1100]), padTo=1200)))
    frames += [(True, short(scid, 2430)), (False, short(ccid, 2431))]
    return udp_stream('10.40.0.24', '10.40.1.24', 40024, 443, frames, TS_START + 23)


def sec_ssh_unknown():
    """Session 25: a private method there is no name for is chosen"""
    client = ['private-kex@example.com', 'curve25519-sha256', 'ext-info-c']
    server = ['private-kex@example.com', 'curve25519-sha256']
    return tcp_stream('10.40.0.25', '10.40.1.25', 40025, 22, [
        (True, b'SSH-2.0-OpenSSH_10.2\r\n'),
        (False, b'SSH-2.0-OpenSSH_10.2\r\n'),
        (True, kexinit(2500, client)),
        (False, kexinit(2510, server)),
    ], TS_START + 24)


def sec_ssh_dropbear():
    """Session 26: Dropbear lists kexguess2, which only signals it guesses the server's method"""
    kex = ['curve25519-sha256', 'curve25519-sha256@libssh.org', 'ecdh-sha2-nistp521', 'ecdh-sha2-nistp384',
           'ecdh-sha2-nistp256', 'diffie-hellman-group14-sha256', 'diffie-hellman-group14-sha1', 'kexguess2@matt.ucc.asn.au']
    return tcp_stream('10.40.0.26', '10.40.1.26', 40026, 22, [
        (True, b'SSH-2.0-dropbear_2020.81\r\n'),
        (False, b'SSH-2.0-dropbear_2020.81\r\n'),
        (True, kexinit(2600, kex)),
        (False, kexinit(2610, kex)),
    ], TS_START + 25)


SECTIONS = [
    sec_tls_pqc,
    sec_tls_hybrid,
    sec_tls_refused,
    sec_tls12_rsa,
    sec_quic_hybrid,
    sec_quic_retry,
    sec_ssh_pqc,
    sec_ike_hybrid,
    sec_ike_pqc,
    sec_tls_pq_only,
    sec_tls_unknown,
    sec_tls_kyber,
    sec_tls_hrr,
    sec_tls_psk,
    sec_quic_v2,
    sec_quic_large,
    sec_ssh_refused,
    sec_ssh_no_answer,
    sec_ike_optional,
    sec_ike_pq_first,
    sec_ike_unknown,
    sec_ike_ppk,
    sec_ike_ppk_refused,
    sec_quic_too_large,
    sec_ssh_unknown,
    sec_ssh_dropbear,
]


def main():
    outpath = sys.argv[1] if len(sys.argv) > 1 else 'pcap/pqc_synthetic.pcap'
    out = struct.pack('<IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 65535, 1)
    for section in SECTIONS:
        out += section()
    with open(outpath, 'wb') as f:
        f.write(out)
    print('Created ' + outpath)


if __name__ == '__main__':
    main()
