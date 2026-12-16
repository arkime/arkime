#!/usr/bin/env python3
"""Generate pcap/ssh-kexinit-repeat_synthetic.pcap, SSH sides that send more than one KEXINIT.

10.81.0.1:40001 -> 10.81.0.2:22. Each side sends its version line and a KEXINIT, then a second
KEXINIT with other names. Only the first KEXINIT of each side is used, so the negotiated names
are curve25519-sha256, ssh-ed25519, chacha20-poly1305@openssh.com, hmac-sha2-256 and none.
"""
import os
import socket
import struct

CLIENT, SERVER = '10.81.0.1', '10.81.0.2'


def _csum(data):
    if len(data) % 2:
        data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return ~s & 0xffff


def _frame(src, dst, sport, dport, seq, ack, flags, payload=b''):
    """Ethernet, IPv4 and TCP, checksums filled in"""
    opts = struct.pack('>BBH', 2, 4, 1460) if flags & 0x02 else b''
    tcp = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, (5 + len(opts) // 4) << 4, flags, 65535, 0, 0) + opts + payload
    pseudo = socket.inet_aton(src) + socket.inet_aton(dst) + struct.pack('>BBH', 0, 6, len(tcp))
    tcp = tcp[:16] + struct.pack('>H', _csum(pseudo + tcp)) + tcp[18:]
    ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + len(tcp), 1, 0, 64, 6, 0,
                     socket.inet_aton(src), socket.inet_aton(dst))
    ip = ip[:10] + struct.pack('>H', _csum(ip)) + ip[12:]
    smac, dmac = (b'\x02\0\0\0\0\x01', b'\x02\0\0\0\0\x02') if src == CLIENT else (b'\x02\0\0\0\0\x02', b'\x02\0\0\0\0\x01')
    return dmac + smac + struct.pack('>H', 0x0800) + ip + tcp


def _namelist(names):
    return struct.pack('>I', len(names)) + names


def _kexinit(kex, hostkey, cipher, mac):
    """An SSH binary packet holding a KEXINIT, padded to a multiple of 8"""
    body = (bytes([20]) + b'\x11' * 16 + _namelist(kex) + _namelist(hostkey) + _namelist(cipher) + _namelist(cipher) +
            _namelist(mac) + _namelist(mac) + _namelist(b'none') + _namelist(b'none') + _namelist(b'') + _namelist(b'') +
            b'\0' + struct.pack('>I', 0))
    pad = 8 - ((5 + len(body)) % 8)
    if pad < 4:
        pad += 8
    return struct.pack('>IB', 1 + len(body) + pad, pad) + body + b'\0' * pad


def main():
    first = _kexinit(b'curve25519-sha256,diffie-hellman-group14-sha256', b'ssh-ed25519,rsa-sha2-512',
                     b'chacha20-poly1305@openssh.com,aes256-gcm@openssh.com', b'hmac-sha2-256,hmac-sha2-512')
    again_c = _kexinit(b'diffie-hellman-group14-sha256', b'rsa-sha2-512', b'aes256-gcm@openssh.com', b'hmac-sha2-512')
    again_s = _kexinit(b'diffie-hellman-group14-sha256', b'rsa-sha2-512', b'aes256-gcm@openssh.com', b'hmac-sha2-512')
    cdata = [b'SSH-2.0-OpenSSH_9.6\r\n', first, again_c]
    sdata = [b'SSH-2.0-OpenSSH_9.6\r\n', first, again_s]

    sp, c, s = 40001, 1000, 5000
    pkts = [_frame(CLIENT, SERVER, sp, 22, c, 0, 0x02),
            _frame(SERVER, CLIENT, 22, sp, s, c + 1, 0x12),
            _frame(CLIENT, SERVER, sp, 22, c + 1, s + 1, 0x10)]
    c += 1
    s += 1
    for cd, sd in zip(cdata, sdata):
        pkts.append(_frame(SERVER, CLIENT, 22, sp, s, c, 0x18, sd))
        s += len(sd)
        pkts.append(_frame(CLIENT, SERVER, sp, 22, c, s, 0x18, cd))
        c += len(cd)
    pkts += [_frame(CLIENT, SERVER, sp, 22, c, s, 0x11),
             _frame(SERVER, CLIENT, 22, sp, s, c + 1, 0x11),
             _frame(CLIENT, SERVER, sp, 22, c + 1, s + 1, 0x10)]

    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'pcap', 'ssh-kexinit-repeat_synthetic.pcap')
    out = struct.pack('<IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, 65535, 1)
    ts = 1766300000
    for p in pkts:
        out += struct.pack('<IIII', int(ts), int(round((ts - int(ts)) * 1e6)), len(p), len(p)) + p
        ts += 0.01
    with open(path, 'wb') as f:
        f.write(out)
    print('Created ' + path)


if __name__ == '__main__':
    main()
