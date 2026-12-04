#!/usr/bin/env python3
"""Regenerate tests/pcap/arkime_synthetic.pcap in full.

Layout:
  - LEGACY blob: packets 1-708 accumulated before per-session generator code
    (multi-protocol coverage incl. the routed-CIP ENIP session)
  - icmpv6_haad (3 packets)
  - ikev2_sa_init (3 packets)
  - dns_https_empty_alpn (3 packets)
  - dns_https_trailing_empty_param (3 packets)
  - http2_pseudo_order (18 packets, appended last)
  - certs_keyusage (30 packets)
  - imap_crsplit (16 packets)
  - krb5_biglen (10 packets)
  - quic_zerotag (2 packets)
  - s7comm_frameclamp (8 packets)
  - sctp_interleave (5 packets)
  - smb1_dialect0 (8 packets)
  - ssdp (5 packets)
  - ... (see main() for the full section list)
  - tls_256ext (8 packets)
  - dhcpv6_relay (6 packets)
  - ip4_frag_last_first (2 packets)
  - http2_stream_slots (2 sessions, 72 packets)
  - tls_hello_reassembly (3 sessions, 38 packets)
  - quic_duplicate_crypto (3 packets)
  - udp_tunnel_port_fallback (2 sessions, 4 packets)
  - http_upgrade_not_switched (2 sessions, 20 packets)
  - http_connect_407 (12 packets)
  - smtp_bdat_dot_header (17 packets)
  - stun_tcp_channeldata (10 packets)
  - sip_tcp_crlf_hcolon (8 packets)
  - quic_bad_tag (3 packets)
  - http_auth_challenge (12 packets)
  - ftp_helo_late (17 packets)
  - http_connect_variants (4 sessions, 38 packets)
  - http_101_leftover (2 sessions, 19 packets)
  - http2_path_upgrade_hook (12 packets)
  - gre_undecodable (2 sessions, 4 packets)
  - dtls_fragmented_hello (3 packets)
  - quic_v2 (2 packets)
  - sctp_bad_vtag (6 packets)
  - http_subparser_paths (4 sessions, 32 packets)
  - http_connect_plain (2 sessions, 20 packets)
  - smb_compound_andx (2 sessions, 14 packets)
  - smb_nbss_139 (10 packets)
  - sip_tcp_long (two-way, 216 packets)
  - smb_andx_skip (7 packets)
  - sip_tcp_body_skip (212 packets)
  - http_connect_split_line (11 packets)
  - http_connect_smtp_guess (13 packets)
  - dns_limits (3 sessions, 3 packets)
  - socks_ips (8 sessions, 94 packets)
  - dhcp_ips (2 sessions, 9 packets)
  - zeek_fields (6 sessions, TLS SAN cert, krb5 AS/TGS, ldap bind failure, smtp headers, ntp extension)
  - ssh_kex_reply (6 sessions, 93 packets)
  - tls_encrypted (2 sessions, 29 packets)
  - quic_1rtt (7 packets)
  - quic_ja4l (2 sessions, 12 packets)
  - sip_sdp_rtp (15 sessions, SIP SDP bodies over UDP and TCP, RTP with loss, reorder, jitter, duplicates and a restart, RTCP, STUN then RTP, appended last)

Run from the tests directory:  python3 gen/gen_arkime_synthetic.py
main() shifts every section after the LEGACY blob so file timestamps never run backwards
(each section keeps its own relative timing); otherwise Zeek and Arkime expire the sessions packet by packet.
Each section function below documents the session(s) it generates.
"""

import base64
import socket
import struct
import sys
import zlib

# Packets accumulated before per-session generator code existed
# (zlib-compressed pcap prefix, including the 24-byte global header)
LEGACY = zlib.decompress(base64.b64decode(
    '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'
    'Hovq8UPmsi/bpD/Yd/fE5+pmjF93JeP3V+7v/VnurFHzdpve7Ns2a8bBiXXtpgSmfL/u8obgXsmp'
    'k9cV9p6/M33XlYWT+8za8+n4H1/f9fTyKTuyQ4cJEoIrnz53McOwXzivckjGycaq0ICgxD0fJf9y'
    'dPocacDPW6LKJ10Nrw4P+fBSXeH3z59PnzCkV1DJnvcvzuua9sHW5obhz9xcvuq56ypx4YivOh2/'
    '+p1wUEnCjb2q9m1vjpV8fiDv8Z+mbJl/9g1hXqctnXV1324bs1H0fq8PZScj3+4WIV028Osfg27J'
    'd50ZdPt8j4cXP90mOHmVYuLKX/5Sx8yfN2HK8wcV0vCsL5853TD7rGjTzUHKoD6z/9g2bsm1f1/9'
    '5IFP39i9qmFIbofLjbd3inKefHL6hYPpp0rOnFD9XHTnvfBvpHeuvN8/u12iKHjr4YvagV8/seu1'
    'NFFBsPidqJ5FD2cLrlzZLJgZVXzQd9LQD5I3jN4x9r7HNnQWzjkk1JQM2d1PMm9Ow0CDcFf7D/6e'
    'NmrU1c2KfcNP5a69EXRkzBbToBfX9Gr73PwHTj/5cXq9eOLuiU8dHNDu9/0Hd/keyozt1rh3dkJQ'
    'cvLWpM8e+m74nlc7lw9sG6xIWbU4+uz8R2Ne1R0o+urnpHMPLr4iqi/J6T/y4V599kSfXDx664P6'
    'q+u2LXuj05KrPisb50/oPiRp3/2/j8rofPjCc2ulbW9unDphqjJSq8nrsPpE2kMLBw7vUxjaM2rl'
    '6YO3m94ccvXKyoHDt303dMHIZfvqVr+9aVBRzao/PpzmFx/QaeIC89yDCY/tHT0y8s93t/c759N9'
    'yGDh5lk1H47tlzNk+kz1xOkPPan7aHrwum9+XvXpgPbbxLuu7bpj+EP14M/Ld8lezPxTot+pfiNC'
    '+2xnNFu++f66Jc98N+rrbxe+X1SyVRL4wzOF32wM7nJ0X5vnun34al75DL+FinXzTh1X/1Ty9KoP'
    'fujj9/atkowX9zwb1DNjWY8HMnwGtV429mHKxvPOZeOxE0c5ZeOl+48OfUab+sSKnblPLikUffJR'
    '+zc/e70x+y2tX2efh6LLfz3TG68ZOv+Fp57rt++bz1ZvOPtXxN7BjxmTTssGf/rb9aKnxlT7T9Fu'
    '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'))


def sec_icmpv6_haad():
    # Append ICMPv6 Home Agent Address Discovery (HAAD, RFC 6275) sessions to
    # arkime_synthetic.pcap, exercising the type 144/145 community-id port mapping
    # in capture/db.c arkime_db_community_id_icmp().
    # 
    # Sessions:
    #   1  2001:db8:90::1 -> 2001:db8:90::2  HAAD Request (144) then Reply (145 back)

    TS_START = 1700009000.0

    CMAC = bytes.fromhex('001122334455')
    SMAC = bytes.fromhex('66778899aabb')


    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff


    def haad_request(ident):
        # Type(144) Code(0) Checksum(2) Identifier(2) Reserved(2)
        return struct.pack('!BBHHH', 144, 0, 0, ident, 0)


    def haad_reply(ident, home_agent):
        # Type(145) Code(0) Checksum(2) Identifier(2) Reserved(2) + HA address(16)
        return struct.pack('!BBHHH', 145, 0, 0, ident, 0) + home_agent


    def build_icmpv6(src_str, dst_str, payload):
        src = socket.inet_pton(socket.AF_INET6, src_str)
        dst = socket.inet_pton(socket.AF_INET6, dst_str)
        # IPv6 pseudo-header: src(16) + dst(16) + len(4) + zeros(3) + nxt(1)=58
        pseudo = src + dst + struct.pack('!I', len(payload)) + b'\x00\x00\x00\x3a'
        payload = payload[:2] + struct.pack('!H', csum(pseudo + payload)) + payload[4:]

        ip = struct.pack('!IHBB',
                         (6 << 28),      # version=6, tc=0, flow=0
                         len(payload),
                         58,             # next header = ICMPv6
                         64)             # hop limit
        ip += src + dst

        eth = SMAC + CMAC + b'\x86\xdd'  # linktype 1 = Ethernet
        return eth + ip + payload


    def build():
        pkts = []

        # Session 1: request/reply pair
        ha1 = socket.inet_pton(socket.AF_INET6, '2001:db8:90::2')
        pkts.append(build_icmpv6('2001:db8:90::1', '2001:db8:90::2', haad_request(0x1234)))
        pkts.append(build_icmpv6('2001:db8:90::2', '2001:db8:90::1', haad_reply(0x1234, ha1)))

        # Session 2: lone reply, session starts with type 145
        ha2 = socket.inet_pton(socket.AF_INET6, '2001:db8:90::4')
        pkts.append(build_icmpv6('2001:db8:90::3', '2001:db8:90::4', haad_reply(0x5678, ha2)))

        out = b''
        ts = TS_START
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.1

        return out
    return build()


def sec_ikev2_sa_init():
    # Append an IKEv2 IKE_SA_INIT session to arkime_synthetic.pcap exercising
    # two isakmp.c fixes:
    #   1. Initiator-side payloads are parsed (IKEv2 flag 0x08 is Initiator, not
    #      "encrypted"; only non-SA_INIT exchanges are encrypted).
    #   2. IKEv2 ENCR transform IDs use the v2 IANA table (12=aes-cbc, 20=aes-gcm-16,
    #      28=chacha20-poly1305, ...), not the IKEv1 attribute table.

    TS_START = 1700009100.0

    CMAC = bytes.fromhex('001122334455')
    SMAC = bytes.fromhex('66778899aabb')

    INIT_SPI = bytes.fromhex('1122334455667788')
    RESP_SPI = bytes.fromhex('99aabbccddeeff00')


    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff


    def transform(last, ttype, tid):
        # Last(0)/More(3) | Reserved | Length | Type | Reserved | ID
        return struct.pack('!BBHBBH', last, 0, 8, ttype, 0, tid)


    def sa_payload(next_payload, transforms):
        # One proposal: Last(0) | Reserved | Length | Proposal#1 | ProtoID=1(IKE) |
        # SPISize=0 | NumTransforms
        tdata = b''.join(transforms)
        proposal = struct.pack('!BBHBBBB', 0, 0, 8 + len(tdata), 1, 1, 0,
                               len(transforms)) + tdata
        # Generic payload header: NextPayload | Critical/Reserved | Length
        return struct.pack('!BBH', next_payload, 0, 4 + len(proposal)) + proposal


    def ike_sa_init(resp_spi, flags, sa):
        # ISAKMP header: ISPI(8) RSPI(8) NextPayload=33(SA) Ver=0x20 Exch=34 Flags
        # MsgID(4) Length(4)
        length = 28 + len(sa)
        hdr = INIT_SPI + resp_spi + struct.pack('!BBBBII', 33, 0x20, 34, flags,
                                                0, length)
        return hdr + sa


    def build_udp(src_str, dst_str, sport, dport, payload):
        src = bytes(map(int, src_str.split('.')))
        dst = bytes(map(int, dst_str.split('.')))
        udp_len = 8 + len(payload)
        udp = struct.pack('!HHHH', sport, dport, udp_len, 0)
        pseudo = src + dst + struct.pack('!BBH', 0, 17, udp_len)
        udp = udp[:6] + struct.pack('!H', csum(pseudo + udp + payload))

        total_len = 20 + udp_len
        ip = struct.pack('!BBHHHBBH4s4s', 0x45, 0, total_len, 0x9000, 0, 64, 17,
                         0, src, dst)
        ip = ip[:10] + struct.pack('!H', csum(ip)) + ip[12:]

        eth = SMAC + CMAC + b'\x08\x00'
        return eth + ip + udp + payload


    def build():
        # Initiator proposal: ENCR aes-gcm-16(20), PRF hmac-sha2-256(5), DH curve25519(31)
        req_sa = sa_payload(0, [
            transform(3, 1, 20),
            transform(3, 2, 5),
            transform(0, 4, 31),
        ])
        req = ike_sa_init(b'\x00' * 8, 0x08, req_sa)  # Initiator flag

        # Responder choice: ENCR chacha20-poly1305(28), PRF hmac-sha2-512(7), DH curve448(32)
        resp_sa = sa_payload(0, [
            transform(3, 1, 28),
            transform(3, 2, 7),
            transform(0, 4, 32),
        ])
        resp = ike_sa_init(RESP_SPI, 0x20, resp_sa)  # Response flag

        pkts = [
            build_udp('10.0.90.1', '10.0.90.2', 500, 500, req),
            build_udp('10.0.90.1', '10.0.90.2', 500, 500, req),  # retransmit, gets parsed
            build_udp('10.0.90.2', '10.0.90.1', 500, 500, resp),
        ]

        out = b''
        ts = TS_START
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.1

        return out
    return build()


def sec_dns_https_empty_alpn():
    # Append a DNS HTTPS-RR session with an EMPTY alpn SvcParam to
    # arkime_synthetic.pcap, exercising the dns.c save-path fix where an empty
    # SVCB value list made the unconditional comma-rewind eat the '=' from
    # "alpn="/"ipv4hint="/"ipv6hint=" in dns.answers.https.
    # 
    # Session 10.0.91.1:41000 -> 10.0.91.2:53 (UDP):

    TS_START = 1700009200.0

    CMAC = bytes.fromhex('001122334455')
    SMAC = bytes.fromhex('66778899aabb')

    QNAME = b'svc-empty-alpn' + b'\x07example\x03com\x00'


    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff


    def dns_query():
        hdr = struct.pack('!HHHHHH', 0x9120, 0x0100, 1, 0, 0, 0)
        qname = bytes([14]) + QNAME
        return hdr + qname + struct.pack('!HH', 65, 1)  # type HTTPS, class IN


    def dns_response():
        hdr = struct.pack('!HHHHHH', 0x9120, 0x8180, 1, 1, 0, 0)
        qname = bytes([14]) + QNAME
        question = qname + struct.pack('!HH', 65, 1)
        # RDATA: priority 1, target "." (root), then SvcParams
        rdata = struct.pack('!H', 1) + b'\x00'
        rdata += struct.pack('!HH', 1, 0)                          # alpn, EMPTY
        rdata += struct.pack('!HHH', 3, 2, 443)                    # port=443
        rdata += struct.pack('!HH', 4, 4) + bytes([192, 0, 2, 1])  # ipv4hint
        answer = b'\xc0\x0c' + struct.pack('!HHIH', 65, 1, 300, len(rdata)) + rdata
        return hdr + question + answer


    def build_udp(src_str, dst_str, sport, dport, payload):
        src = bytes(map(int, src_str.split('.')))
        dst = bytes(map(int, dst_str.split('.')))
        udp_len = 8 + len(payload)
        udp = struct.pack('!HHHH', sport, dport, udp_len, 0)
        pseudo = src + dst + struct.pack('!BBH', 0, 17, udp_len)
        udp = udp[:6] + struct.pack('!H', csum(pseudo + udp + payload))

        total_len = 20 + udp_len
        ip = struct.pack('!BBHHHBBH4s4s', 0x45, 0, total_len, 0x9100, 0, 64, 17,
                         0, src, dst)
        ip = ip[:10] + struct.pack('!H', csum(ip)) + ip[12:]

        eth = SMAC + CMAC + b'\x08\x00'
        return eth + ip + udp + payload


    def build():
        q = dns_query()
        r = dns_response()
        pkts = [
            build_udp('10.0.91.1', '10.0.91.2', 41000, 53, q),
            build_udp('10.0.91.1', '10.0.91.2', 41000, 53, q),  # retransmit, parsed
            build_udp('10.0.91.2', '10.0.91.1', 53, 41000, r),
        ]

        out = b''
        ts = TS_START
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.1

        return out
    return build()


def sec_dns_https_trailing_empty_param():
    # Append a DNS HTTPS-RR session whose SVCB RDATA ENDS in a zero-length
    # SvcParam, exercising the dns.c parse-loop fix where the guard was
    # `while (BSB_REMAINING(bsb) > 4 ...)` (needs >=5 bytes) and silently
    # dropped a valid trailing param that is exactly 4 bytes (key + len=0).
    # The record is `alpn=h2` followed by a trailing zero-length `ipv4hint`
    # (keeps SvcParamKeys in ascending order: alpn=1 < ipv4hint=4). With the
    # bug the trailing param is dropped ("HTTPS 1 . alpn=h2"); with the fix it
    # is parsed and rendered ("HTTPS 1 . alpn=h2 ipv4hint=").
    #
    # Session 10.0.92.1:41001 -> 10.0.92.2:53 (UDP):

    TS_START = 1700009300.0

    CMAC = bytes.fromhex('001122334466')
    SMAC = bytes.fromhex('66778899aabc')

    QNAME = b'svc-trailing-empty' + b'\x07example\x03com\x00'


    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff


    def dns_query():
        hdr = struct.pack('!HHHHHH', 0x9121, 0x0100, 1, 0, 0, 0)
        qname = bytes([18]) + QNAME
        return hdr + qname + struct.pack('!HH', 65, 1)  # type HTTPS, class IN


    def dns_response():
        hdr = struct.pack('!HHHHHH', 0x9121, 0x8180, 1, 1, 0, 0)
        qname = bytes([18]) + QNAME
        question = qname + struct.pack('!HH', 65, 1)
        # RDATA: priority 1, target "." (root), then SvcParams
        rdata = struct.pack('!H', 1) + b'\x00'
        rdata += struct.pack('!HH', 1, 3) + b'\x02h2'  # alpn=h2
        rdata += struct.pack('!HH', 4, 0)              # ipv4hint, EMPTY, trailing
        answer = b'\xc0\x0c' + struct.pack('!HHIH', 65, 1, 300, len(rdata)) + rdata
        return hdr + question + answer


    def build_udp(src_str, dst_str, sport, dport, payload):
        src = bytes(map(int, src_str.split('.')))
        dst = bytes(map(int, dst_str.split('.')))
        udp_len = 8 + len(payload)
        udp = struct.pack('!HHHH', sport, dport, udp_len, 0)
        pseudo = src + dst + struct.pack('!BBH', 0, 17, udp_len)
        udp = udp[:6] + struct.pack('!H', csum(pseudo + udp + payload))

        total_len = 20 + udp_len
        ip = struct.pack('!BBHHHBBH4s4s', 0x45, 0, total_len, 0x9101, 0, 64, 17,
                         0, src, dst)
        ip = ip[:10] + struct.pack('!H', csum(ip)) + ip[12:]

        eth = SMAC + CMAC + b'\x08\x00'
        return eth + ip + udp + payload


    def build():
        q = dns_query()
        r = dns_response()
        pkts = [
            build_udp('10.0.92.1', '10.0.92.2', 41001, 53, q),
            build_udp('10.0.92.1', '10.0.92.2', 41001, 53, q),  # retransmit, parsed
            build_udp('10.0.92.2', '10.0.92.1', 53, 41001, r),
        ]

        out = b''
        ts = TS_START
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.1

        return out
    return build()


def sec_certs_keyusage():
    # Append two TLS sessions with special keyUsage certificates to
    # tests/pcap/arkime_synthetic.pcap (Ethernet linktype).
    # 
    # Regression for certs.c certinfo_key_usage(): isCA must test the
    # keyCertSign bit (0x04), not cRLSign (0x02).
    # 


    CLI_IP = '10.9.1.1'
    SRV_IP = '10.9.1.2'
    SRV_PORT = 443
    TS_START = 1700001000.0

    CLI_MAC = bytes.fromhex('02aa00000901')
    SRV_MAC = bytes.fromhex('02aa00000902')

    # subjectAltName (alt.example.test) BEFORE keyUsage = keyCertSign only
    CERT_SAN_THEN_CERTSIGN = bytes.fromhex(
        '308201e43082014da003020102020411223344300d06092a864886f70d01010b'
        '0500301e311c301a06035504030c1373616e2d6265666f72652d6b6579757361'
        '6765301e170d3234303130313030303030305a170d3334303130313030303030'
        '305a301e311c301a06035504030c1373616e2d6265666f72652d6b6579757361'
        '676530819f300d06092a864886f70d010101050003818d0030818902818100d0'
        'ea4a40a365455a9cc89453abd70723f9c02b4572c9e51f4614a862c942724696'
        '671ca4e9360d52790187a37034cd1eb06caa0074e4458fcccc4b489bd633932b'
        'f9faa2f6f52e0616727070b3d6bfca4e04637e0c5ce862d61de82fac3d4ab37d'
        '901ce4a7245a1a6324161e0a58814469b78e9113236883e376e706bbdc92b302'
        '03010001a32f302d301b0603551d11041430128210616c742e6578616d706c65'
        '2e74657374300e0603551d0f0101ff040403020204300d06092a864886f70d01'
        '010b05000381810054f821cddd71009f4fa0bb250229acfad7fb8ee0e7dac4e0'
        '8671da3734228b20c400a7101fd0b104f7d414d1cbf70ee170e6cb50a3f9b55e'
        '64a0390033689fd607797125ade043e10e31ae75fa8fdacf5eef9700b466ef27'
        '70257242b871f7a002b3a9e25f1263d5c540a30937cc55bca032b89426789d7c'
        '32a2362061e7a7d6')

    # keyUsage extension = keyCertSign only (bits 03 02 02 04)
    CERT_CERTSIGN = bytes.fromhex(
        '308201cd30820136a003020102020411223344300d06092a864886f70d01010b'
        '05003021311f301d06035504030c166b657975736167652d636572747369676e'
        '2d6f6e6c79301e170d3234303130313030303030305a170d3334303130313030'
        '303030305a3021311f301d06035504030c166b657975736167652d6365727473'
        '69676e2d6f6e6c7930819f300d06092a864886f70d010101050003818d003081'
        '8902818100eb98abe939bd743e4c7d67b643dec2f594fba8a69a17e6478c2647'
        '8a280775bf5d118da5908e70998a2cfe038f269523507d8b1d1ae18a10376485'
        '4d24ba453ca014ebfcba241be6da6ece7003c1e231b56c61e4aad412061e52de'
        'fd28eaf4cda8359616abdb167569da42622895ba6d7561cd83ad44f6123bb5a5'
        '4703af9d130203010001a3123010300e0603551d0f0101ff040403020204300d'
        '06092a864886f70d01010b05000381810055336dfc8ea0c2fddb17658ae5ecc9'
        '3469dbd62cb0479b13ca9476fca0c9d208df015506542cd53293976339514e45'
        '429f2c489a3d9c1ee65ec9d3e3b7699546f4d473e4190aea97842c3c719ca455'
        '75356f74af5553a1298aab878a8f9da0ecfa1f946e8d9708302122068dfd32cf'
        'a6bf41ef8a1182bbe5473b813c73728f6d')

    # keyUsage extension = cRLSign only (bits 03 02 01 02)
    CERT_CRLSIGN = bytes.fromhex(
        '308201cb30820134a003020102020411223344300d06092a864886f70d01010b'
        '05003020311e301c06035504030c156b657975736167652d63726c7369676e2d'
        '6f6e6c79301e170d3234303130313030303030305a170d333430313031303030'
        '3030305a3020311e301c06035504030c156b657975736167652d63726c736967'
        '6e2d6f6e6c7930819f300d06092a864886f70d010101050003818d0030818902'
        '818100eb98abe939bd743e4c7d67b643dec2f594fba8a69a17e6478c26478a28'
        '0775bf5d118da5908e70998a2cfe038f269523507d8b1d1ae18a103764854d24'
        'ba453ca014ebfcba241be6da6ece7003c1e231b56c61e4aad412061e52defd28'
        'eaf4cda8359616abdb167569da42622895ba6d7561cd83ad44f6123bb5a54703'
        'af9d130203010001a3123010300e0603551d0f0101ff040403020102300d0609'
        '2a864886f70d01010b0500038181001c5e5aca69e68cd5c4976f49d609ef9399'
        '33a2db1a490854d7df8881f9111211077d88a19a64e590679d20a4c41e93437c'
        '5a6d2ea3bfd1dc2472d24f5e23c14737eac4ca16d33f437f9bffb8cf035b68f3'
        'af7f0e12b6fcfe2b5694889528dc5f70dee01ea9bdb4ac54e7bd9dbc62919b2b'
        '2a79736a14b9813e8a72d0253f9d90')


    def tls_rec(ctype, body):
        return struct.pack('>BHH', ctype, 0x0303, len(body)) + body


    def hs_msg(htype, body):
        return struct.pack('>B', htype) + struct.pack('>I', len(body))[1:] + body


    def client_hello():
        body = struct.pack('>H', 0x0303) + bytes(32)          # version + random
        body += b'\x00'                                       # session id len
        body += struct.pack('>H', 2) + struct.pack('>H', 0x002f)  # 1 cipher
        body += b'\x01\x00'                                   # compression null
        return tls_rec(0x16, hs_msg(1, body))


    def server_hello():
        body = struct.pack('>H', 0x0303) + bytes(32)
        body += b'\x00'
        body += struct.pack('>H', 0x002f) + b'\x00'
        return tls_rec(0x16, hs_msg(2, body))


    def certificate(cert):
        entry = struct.pack('>I', len(cert))[1:] + cert
        chain = struct.pack('>I', len(entry))[1:] + entry
        return tls_rec(0x16, hs_msg(11, chain))


    def server_hello_done():
        return tls_rec(0x16, hs_msg(14, b''))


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


    def tls_session(pkts, cport, cert):
        cseq, sseq = 0x1000, 0x2000

        def c(flags, payload=b''):
            nonlocal cseq
            pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, cport, SRV_PORT,
                                   cseq, sseq, flags, payload))
            cseq += len(payload)

        def s(flags, payload=b''):
            nonlocal sseq
            pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, cport,
                                   sseq, cseq, flags, payload))
            sseq += len(payload)

        pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, cport, SRV_PORT,
                               cseq, 0, 0x02))                    # SYN
        cseq += 1
        pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, cport,
                               sseq, cseq, 0x12))                 # SYN-ACK
        sseq += 1
        c(0x10)                                                   # ACK
        c(0x18, client_hello())
        s(0x10)                                                   # ACK
        s(0x18, server_hello() + certificate(cert) + server_hello_done())
        c(0x10)                                                   # ACK
        c(0x11)                                                   # FIN
        sseq += 0
        s(0x11)                                                   # FIN
        cseq += 1
        sseq += 1
        c(0x10)                                                   # final ACK


    def build():
        pkts = []
        tls_session(pkts, 49301, CERT_CERTSIGN)
        tls_session(pkts, 49302, CERT_CRLSIGN)
        tls_session(pkts, 49303, CERT_SAN_THEN_CERTSIGN)

        out = b''
        ts = TS_START
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05

        return out
    return build()


def sec_imap_crsplit():
    # Append an IMAP CR/LF-split regression session to arkime_synthetic.pcap.
    # 
    # Session 10.9.2.1:49401 -> 10.9.2.2:143 (Ethernet linktype):
    #   Server FETCH response where lines are split between the \r and the \n
    #   across TCP segments:
    #     - "Subject: CrSplitCheck\r"  ends segment 1, "\n" starts segment 2


    CLI_IP = '10.9.2.1'
    SRV_IP = '10.9.2.2'
    CLI_PORT = 49401
    SRV_PORT = 143
    TS_START = 1700002000.0

    CLI_MAC = bytes.fromhex('02aa00000a01')
    SRV_MAC = bytes.fromhex('02aa00000a02')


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

        def c(flags, payload=b''):
            nonlocal cseq
            pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT,
                                   cseq, sseq, flags, payload))
            cseq += len(payload)

        def s(flags, payload=b''):
            nonlocal sseq
            pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, CLI_PORT,
                                   sseq, cseq, flags, payload))
            sseq += len(payload)

        pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT,
                               cseq, 0, 0x02))                     # SYN
        cseq += 1
        pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, CLI_PORT,
                               sseq, cseq, 0x12))                  # SYN-ACK
        sseq += 1
        c(0x10)                                                    # ACK

        s(0x18, b'* OK IMAP4rev1 Service Ready\r\n')
        c(0x18, b'a1 SELECT "INBOX"\r\n')
        s(0x18, b'a1 OK SELECT completed\r\n')
        c(0x18, b'a2 FETCH 1 (BODY[HEADER])\r\n')

        # FETCH response split between \r and \n across segments
        s(0x18, b'* 1 FETCH (BODY[HEADER] {90}\r\n'
                b'From: alice@crsplit.test\r\n'
                b'Subject: CrSplitCheck\r')                        # ends mid-CRLF
        c(0x10)
        s(0x18, b'\n\r')                                           # finishes subject, starts blank line
        c(0x10)
        s(0x18, b'\nTo: should-not-parse@after-blank.test\r\n'
                b')\r\n'
                b'a2 OK FETCH completed\r\n')
        c(0x10)

        c(0x11)                                                    # FIN
        cseq += 1
        s(0x11)                                                    # FIN
        sseq += 1
        c(0x10)

        out = b''
        ts = TS_START
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05

        return out
    return build()


def sec_krb5_biglen():
    # Append a Kerberos-TCP big-record regression session to arkime_synthetic.pcap.
    # 
    # Session 10.9.3.1:49501 -> 10.9.3.2:88 (Ethernet linktype):
    #   Record 1: real 269-byte AS-REQ (classifies + parses normally)
    #   Record 2: 4-byte RFC 4120 length prefix 0x00010100 (65792) followed by a
    #             truncated AS-REQ whose realm was patched to


    CLI_IP = '10.9.3.1'
    SRV_IP = '10.9.3.2'
    CLI_PORT = 49501
    SRV_PORT = 88
    TS_START = 1700003000.0

    CLI_MAC = bytes.fromhex('02aa00000b01')
    SRV_MAC = bytes.fromhex('02aa00000b02')

    ASREQ_RECORD = bytes.fromhex('0000010d6a82010930820105a103020105a20302010aa31530133011a10402020080a20904073005a0030101ffa481e13081dea00703050040810010a1193017a003020101a110300e1b0c787878787878787878787824a21f1b1d78787878787878787878787878782e7878787878782e7878782e434f4da3323030a003020102a12930271b066b72627467741b1d78787878787878787878787878782e7878787878782e7878782e434f4da511180f32303337303931333032343830355aa611180f32303337303931333032343830355aa706020434eb6deba81630140201120201170202ff7b0201800201180202ff79a91d301b3019a003020114a112041078787878787878787878782020202020')
    FAKE_RECORD = bytes.fromhex('000101006a82010930820105a103020105a20302010aa31530133011a10402020080a20904073005a0030101ffa481e13081dea00703050040810010a1193017a003020101a110300e1b0c787878787878787878787824a21f1b1d444553594e43444553594e4344452e53594e4345442e4241442e434f4da3323030a003020102a12930271b066b72627467741b1d444553594e43444553594e4344452e53594e4345442e4241442e434f4da511180f32303337303931333032343830355aa611180f32303337303931333032343830355aa706020434eb6deba81630140201120201170202ff7b0201800201180202ff79a91d301b3019a003020114a112041078787878787878')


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

        def c(flags, payload=b''):
            nonlocal cseq
            pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT,
                                   cseq, sseq, flags, payload))
            cseq += len(payload)

        def s(flags, payload=b''):
            nonlocal sseq
            pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, CLI_PORT,
                                   sseq, cseq, flags, payload))
            sseq += len(payload)

        pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT,
                               cseq, 0, 0x02))                     # SYN
        cseq += 1
        pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, CLI_PORT,
                               sseq, cseq, 0x12))                  # SYN-ACK
        sseq += 1
        c(0x10)                                                    # ACK

        c(0x18, ASREQ_RECORD)     # real AS-REQ, classifies the session
        s(0x10)
        c(0x18, FAKE_RECORD)      # 65792-byte record (truncated), DESYNC realm inside
        s(0x10)

        c(0x11)                                                    # FIN
        cseq += 1
        s(0x11)                                                    # FIN
        sseq += 1
        c(0x10)

        out = b''
        ts = TS_START
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05

        return out
    return build()


def sec_quic_zerotag():
    # Append a gQUIC Q043 zero-length-tag regression session to arkime_synthetic.pcap.
    # 
    # Session 10.9.4.1:52001 -> 10.9.4.2:443 UDP (Ethernet linktype):
    #   A Q043 CHLO whose tag table starts with a ZERO-LENGTH PAD value
    #   (endOffset == start == 0) followed by SNI (zerolen.example) and VER.
    # 


    CLI_IP = '10.9.4.1'
    SRV_IP = '10.9.4.2'
    CLI_PORT = 52001
    SRV_PORT = 443
    TS_START = 1700004000.0

    CLI_MAC = bytes.fromhex('02aa00000c01')
    SRV_MAC = bytes.fromhex('02aa00000c02')

    QUIC_CHLO = bytes.fromhex('0d11223344556677885130343301000000000000000000000000800143484c4f030000005041440000000000534e49000f00000056455200130000007a65726f6c656e2e6578616d706c655130343300000000000000000000000000000000000000000000000000000000000000')


    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff


    def eth_ip_udp(src, dst, smac, dmac, sport, dport, payload=b''):
        udplen = 8 + len(payload)
        iplen = 20 + udplen
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 1, 0, 64, 17, 0,
                         bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        udp = struct.pack('>HHHH', sport, dport, udplen, 0)
        pseudo = ip[12:20] + struct.pack('>BBH', 0, 17, udplen)
        ck = csum(pseudo + udp + payload)
        udp = udp[:6] + struct.pack('>H', ck if ck else 0xffff)
        return dmac + smac + b'\x08\x00' + ip + udp + payload


    def build():
        pkts = []
        # First datagram classifies, second is parsed (UDP classify-then-parse rule)
        pkts.append(eth_ip_udp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT, QUIC_CHLO))
        pkts.append(eth_ip_udp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT, QUIC_CHLO))

        out = b''
        ts = TS_START
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.5

        return out
    return build()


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


def sec_sctp_interleave():
    # Append an SCTP multi-stream interleaved-fragment regression session to
    # arkime_synthetic.pcap (Ethernet linktype).
    # 
    # Session 10.9.6.1:38001 -> 10.9.6.2:38002, IP proto 132 (SCTP):
    #   INIT/INIT-ACK pin the initial TSNs, then the client sends DATA chunks
    #   out of order so they all queue:


    CLI_IP = '10.9.6.1'
    SRV_IP = '10.9.6.2'
    CLI_PORT = 38001
    SRV_PORT = 38002
    TS_START = 1700006000.0

    CLI_MAC = bytes.fromhex('02aa00000e01')
    SRV_MAC = bytes.fromhex('02aa00000e02')

    CLI_TAG = 0x11110001
    SRV_TAG = 0x22220002


    def _crc32c_table():
        poly = 0x82F63B78
        table = []
        for i in range(256):
            c = i
            for _ in range(8):
                c = (c >> 1) ^ poly if c & 1 else c >> 1
            table.append(c)
        return table


    _TABLE = _crc32c_table()


    def crc32c(data):
        c = 0xFFFFFFFF
        for b in data:
            c = _TABLE[(c ^ b) & 0xFF] ^ (c >> 8)
        return c ^ 0xFFFFFFFF


    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff


    def sctp_packet(src, dst, smac, dmac, sport, dport, vtag, chunks):
        sctp = struct.pack('>HHII', sport, dport, vtag, 0) + chunks
        ck = crc32c(sctp)
        sctp = sctp[:8] + struct.pack('<I', ck) + sctp[12:]
        iplen = 20 + len(sctp)
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 1, 0, 64, 132, 0,
                         bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        return dmac + smac + b'\x08\x00' + ip + sctp


    def chunk(ctype, flags, body):
        clen = 4 + len(body)
        pad = (4 - (clen & 3)) & 3
        return struct.pack('>BBH', ctype, flags, clen) + body + b'\x00' * pad


    def data_chunk(flags, tsn, stream, sseq, ppid, payload):
        return chunk(0, flags, struct.pack('>IHHI', tsn, stream, sseq, ppid) + payload)


    def init_chunk(tag, tsn):
        return chunk(1, 0, struct.pack('>IIHHI', tag, 65535, 4, 4, tsn))


    def init_ack_chunk(tag, tsn):
        return chunk(2, 0, struct.pack('>IIHHI', tag, 65535, 4, 4, tsn))


    def build():
        B, E = 0x02, 0x01
        pkts = [
            sctp_packet(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT, 0,
                        init_chunk(CLI_TAG, 10)),
            sctp_packet(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, CLI_PORT, CLI_TAG,
                        init_ack_chunk(SRV_TAG, 20)),
            # out-of-order: complete stream-2 message first (queues; TSN gap at 10)
            sctp_packet(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT, SRV_TAG,
                        data_chunk(B | E, 11, 2, 0, 0, b'CCCC')),
            # first fragment of stream-1 message
            sctp_packet(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT, SRV_TAG,
                        data_chunk(B, 10, 1, 0, 0, b'AAAA')),
            # last fragment of stream-1 message
            sctp_packet(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT, SRV_TAG,
                        data_chunk(E, 12, 1, 0, 0, b'BBBB')),
        ]

        out = b''
        ts = TS_START
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05

        return out
    return build()


def sec_smb1_dialect0():
    # Append an SMB1 NEGOTIATE dialect-index-0 regression session to
    # arkime_synthetic.pcap (Ethernet linktype).
    # 
    # Session 10.9.7.1:49701 -> 10.9.7.2:445:
    #   Client NEGOTIATE offers a single dialect "NT LM 0.12";
    #   server response (wordcount 17) selects DialectIndex 0.


    CLI_IP = '10.9.7.1'
    SRV_IP = '10.9.7.2'
    CLI_PORT = 49701
    SRV_PORT = 445
    TS_START = 1700007000.0

    CLI_MAC = bytes.fromhex('02aa00000f01')
    SRV_MAC = bytes.fromhex('02aa00000f02')

    SMB_REQ = bytes.fromhex('0000002fff534d4272000000000000000000000000000000000000000000000000000000000c00024e54204c4d20302e313200')
    SMB_RSP = bytes.fromhex('00000045ff534d427200000000800000000000000000000000000000000000000000000011000000000000000000000000000000000000000000000000000000000000000000000000')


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
                               cseq, 0, 0x02))
        cseq += 1
        pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, CLI_PORT,
                               sseq, cseq, 0x12))
        sseq += 1
        pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT,
                               cseq, sseq, 0x10))
        pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT,
                               cseq, sseq, 0x18, SMB_REQ))
        cseq += len(SMB_REQ)
        pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, CLI_PORT,
                               sseq, cseq, 0x18, SMB_RSP))
        sseq += len(SMB_RSP)
        pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT,
                               cseq, sseq, 0x11))
        cseq += 1
        pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, CLI_PORT,
                               sseq, cseq, 0x11))
        sseq += 1
        pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT,
                               cseq, sseq, 0x10))

        out = b''
        ts = TS_START
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05

        return out
    return build()


def sec_smb1_malformed_delete():
    # SMB1 DELETE with a bogus wordcount (22) whose implied parameter skip
    # (22*2+3 = 47 bytes) runs past the message end and lands 4 bytes into
    # the NEXT message's filename, followed by a legit DELETE of
    # "realfile.txt".
    #
    # Session 10.9.7.3:49702 -> 10.9.7.4:445, both messages in one segment.
    #
    # Regression for smb.c parsing commands from the whole buffered stream:
    # the old code captured the cross-message string "file.txt" from the
    # malformed message and desynced; the message-clamped parser extracts
    # nothing from it and parses the second message normally.

    CLI_IP = '10.9.7.3'
    SRV_IP = '10.9.7.4'
    CLI_PORT = 49702
    SRV_PORT = 445
    TS_START = 1700007100.0

    CLI_MAC = bytes.fromhex('02aa00000f03')
    SRV_MAC = bytes.fromhex('02aa00000f04')

    # malformed DELETE (wordcount 22) + legit DELETE (realfile.txt)
    SMB_MSGS = bytes.fromhex(
        '00000022ff534d420600000000000000000000000000000000000000000000000000'
        '0000160000000033ff534d4206000000000000000000000000000000000000000000'
        '0000000000000100000e00047265616c66696c652e74787400')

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
                               cseq, 0, 0x02))
        cseq += 1
        pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, CLI_PORT,
                               sseq, cseq, 0x12))
        sseq += 1
        pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT,
                               cseq, sseq, 0x10))
        pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT,
                               cseq, sseq, 0x18, SMB_MSGS))
        cseq += len(SMB_MSGS)
        pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, CLI_PORT,
                               sseq, cseq, 0x10))
        pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT,
                               cseq, sseq, 0x11))
        cseq += 1
        pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, CLI_PORT,
                               sseq, cseq, 0x11))
        sseq += 1
        pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT,
                               cseq, sseq, 0x10))

        out = b''
        ts = TS_START
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05
        return out
    return build()


def sec_nbns_response():
    # NBNS query + positive name response in ONE session
    # (10.20.8.10:49200 <-> 10.20.8.1:137). Regression for nbns_udp_classify
    # never parsing the response direction: nbns.host/nbns.ip stayed empty
    # for normal query->response sessions (host TESTHOST, ip 10.20.8.77).
    import struct

    QUERY = bytes.fromhex('beef011000010000000000002046454546464446454549455046444645434143414341434143414341434141410000200001')
    RESP = bytes.fromhex('beef8580000000010000000020464545464644464545494550464446454341434143414341434143414341414100002000010000012c000600000a14084d')

    CLI_IP = '10.20.8.10'
    SRV_IP = '10.20.8.1'
    CLI_PORT = 49200
    SRV_PORT = 137
    TS_START = 1700009300.0
    CLI_MAC = bytes.fromhex('02aa00001201')
    SRV_MAC = bytes.fromhex('02aa00001202')

    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff

    def eth_ip_udp(src, dst, smac, dmac, sport, dport, payload):
        udplen = 8 + len(payload)
        iplen = 20 + udplen
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 1, 0, 64, 17, 0,
                         bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        udp = struct.pack('>HHHH', sport, dport, udplen, 0)
        pseudo = ip[12:20] + struct.pack('>BBH', 0, 17, udplen)
        ck = csum(pseudo + udp + payload)
        udp = udp[:6] + struct.pack('>H', ck if ck else 0xffff)
        return dmac + smac + b'\x08\x00' + ip + udp + payload

    pkts = [
        eth_ip_udp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT, QUERY),
        eth_ip_udp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, CLI_PORT, RESP),
    ]

    out = b''
    ts = TS_START
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05
    return out


def sec_ssdp():
    # SSDP coverage for parsers/ssdp.c (classify + header extraction):
    #   1 (50100 -> 239.255.255.250:1900): M-SEARCH with ST + USER-AGENT
    #   2 (10.20.9.20:1900 -> 50101):      HTTP/1.1 200 response (guarded path)
    #                                       with ST/USN/SERVER/LOCATION
    #   3 (50200 -> 239.255.255.250:1900): two NOTIFYs in one session -- the
    #                                       second is handled by the registered
    #                                       per-session parser
    #   4 (50300 -> 239.255.255.250:5000): NOTIFY on a non-standard port --
    #                                       content classifier, not port-based
    import struct

    MSEARCH = (b"M-SEARCH * HTTP/1.1\r\n"
               b"HOST: 239.255.255.250:1900\r\n"
               b"MAN: \"ssdp:discover\"\r\n"
               b"MX: 2\r\n"
               b"ST: urn:schemas-upnp-org:device:MediaRenderer:1\r\n"
               b"USER-AGENT: SynthOS/1.0 UPnP/1.1 SynthClient/2.3\r\n\r\n")
    RESPONSE = (b"HTTP/1.1 200 OK\r\n"
                b"CACHE-CONTROL: max-age=1800\r\n"
                b"EXT:\r\n"
                b"LOCATION: http://10.20.9.20:8008/desc.xml\r\n"
                b"SERVER: SynthOS/1.0 UPnP/1.0 SynthRenderer/3.1\r\n"
                b"ST: urn:schemas-upnp-org:device:MediaRenderer:1\r\n"
                b"USN: uuid:0a171e60-aaaa-bbbb-cccc-121314151617::urn:schemas-upnp-org:device:MediaRenderer:1\r\n\r\n")
    NOTIFY1 = (b"NOTIFY * HTTP/1.1\r\n"
               b"HOST: 239.255.255.250:1900\r\n"
               b"CACHE-CONTROL: max-age=1800\r\n"
               b"LOCATION: http://10.20.9.30:80/desc.xml\r\n"
               b"NT: urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\n"
               b"NTS: ssdp:alive\r\n"
               b"SERVER: SynthRouter/1.0 UPnP/1.0 IGD/1.0\r\n"
               b"USN: uuid:11111111-2222-3333-4444-555566667777::urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\n\r\n")
    NOTIFY2 = (b"NOTIFY * HTTP/1.1\r\n"
               b"HOST: 239.255.255.250:1900\r\n"
               b"CACHE-CONTROL: max-age=1800\r\n"
               b"LOCATION: http://10.20.9.30:80/desc.xml\r\n"
               b"NT: urn:schemas-upnp-org:service:WANIPConnection:1\r\n"
               b"NTS: ssdp:alive\r\n"
               b"SERVER: SynthRouter/1.0 UPnP/1.0 IGD/1.0\r\n"
               b"USN: uuid:11111111-2222-3333-4444-555566667777::urn:schemas-upnp-org:service:WANIPConnection:1\r\n\r\n")
    NOTIFY3 = (b"NOTIFY * HTTP/1.1\r\n"
               b"HOST: 239.255.255.250:5000\r\n"
               b"CACHE-CONTROL: max-age=1800\r\n"
               b"LOCATION: http://10.20.9.31:5000/desc.xml\r\n"
               b"NT: upnp:rootdevice\r\n"
               b"NTS: ssdp:alive\r\n"
               b"SERVER: SynthCam/2.0 UPnP/1.0 Cam/2.0\r\n"
               b"USN: uuid:99999999-8888-7777-6666-555544443333::upnp:rootdevice\r\n\r\n")

    TS_START = 1700009900.0
    MCAST_IP = '239.255.255.250'
    MCAST_MAC = bytes.fromhex('01005e7ffffa')
    CLI_MAC = bytes.fromhex('02aa00001301')
    SRV_MAC = bytes.fromhex('02aa00001302')
    IGD_MAC = bytes.fromhex('02aa00001303')
    CAM_MAC = bytes.fromhex('02aa00001304')

    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff

    def eth_ip_udp(src, dst, smac, dmac, sport, dport, payload):
        udplen = 8 + len(payload)
        iplen = 20 + udplen
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 1, 0, 64, 17, 0,
                         bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        udp = struct.pack('>HHHH', sport, dport, udplen, 0)
        pseudo = ip[12:20] + struct.pack('>BBH', 0, 17, udplen)
        ck = csum(pseudo + udp + payload)
        udp = udp[:6] + struct.pack('>H', ck if ck else 0xffff)
        return dmac + smac + b'\x08\x00' + ip + udp + payload

    pkts = [
        eth_ip_udp('10.20.9.10', MCAST_IP, CLI_MAC, MCAST_MAC, 50100, 1900, MSEARCH),
        eth_ip_udp('10.20.9.20', '10.20.9.10', SRV_MAC, CLI_MAC, 1900, 50101, RESPONSE),
        eth_ip_udp('10.20.9.30', MCAST_IP, IGD_MAC, MCAST_MAC, 50200, 1900, NOTIFY1),
        eth_ip_udp('10.20.9.30', MCAST_IP, IGD_MAC, MCAST_MAC, 50200, 1900, NOTIFY2),
        eth_ip_udp('10.20.9.31', MCAST_IP, CAM_MAC, MCAST_MAC, 50300, 5000, NOTIFY3),
    ]

    out = b''
    ts = TS_START
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05
    return out


def sec_ssh_kex_reply():
    # SSH sessions for the server host key and the encrypted field.
    # 1) curve25519-sha256: the server's version line and KEXINIT share one
    #    segment, the host key is in KEX_ECDH_REPLY (31) with NEWKEYS in the
    #    same segment. Expect ssh.key, ssh.hasshServer, the negotiated
    #    algorithms and encrypted=ssh.
    # 2) diffie-hellman-group-exchange-sha256: 31 is KEX_DH_GEX_GROUP (p, g)
    #    and the host key is in KEX_DH_GEX_REPLY (33). Expect only the 33 host
    #    key, never the group, and encrypted=ssh.
    # 3) mlkem768x25519-sha256 and 4) sntrup761x25519-sha512: post-quantum
    #    hybrids, the host key is in KEX_HYBRID_REPLY (31) and the key shares
    #    are the real sizes. Expect ssh.key and encrypted=ssh.
    # 5) gss-curve25519-sha256-*: 31 is KEXGSS_CONTINUE, a GSS token sent by
    #    both sides, and there is no host key. Expect ssh.kex, encrypted=ssh
    #    and no ssh.key.
    # 6) curve25519-sha256 to the server of 1), so the "encrypted test" rule
    #    stops saving pcap 2 packets after NEWKEYS, then encrypted segments 100
    #    seconds apart so tcpSaveTimeout saves the session part way. Expect two
    #    linked sessions, both with encrypted=ssh, and no pcap saved for the
    #    second.
    # Sessions 10.9.51.1:49501 -> 10.9.51.2:22, 10.9.51.3:49502 -> 10.9.51.4:22,
    # 10.9.51.5:49503 -> 10.9.51.6:22, 10.9.51.7:49504 -> 10.9.51.8:22,
    # 10.9.51.9:49505 -> 10.9.51.10:22 and 10.9.51.11:49506 -> 10.9.51.2:22
    # (Ethernet linktype).

    TS_START = 1700007100.0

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

    def nl(b):
        return struct.pack('>I', len(b)) + b

    def ssh_record(code, payload):
        # packet_length(4) + padding_length(1) + code(1) + payload + padding,
        # padded so the length after packet_length is a multiple of 8
        padlen = 4 + (8 - (6 + len(payload) + 4) % 8) % 8
        body = bytes([padlen, code]) + payload + b'\0' * padlen
        return struct.pack('>I', len(body)) + body

    def kexinit(kex, cookie):
        return ssh_record(20, bytes([cookie]) * 16 +
                          nl(kex) +
                          nl(b'ssh-ed25519') +
                          nl(b'aes128-ctr') + nl(b'aes128-ctr') +
                          nl(b'hmac-sha2-256') + nl(b'hmac-sha2-256') +
                          nl(b'none') + nl(b'none') +
                          nl(b'') + nl(b'') +
                          b'\x00' + b'\x00\x00\x00\x00')

    def hostkey(seed):
        return nl(b'ssh-ed25519') + nl(bytes((seed + i) & 0xff for i in range(32)))

    def sig(seed):
        return nl(nl(b'ssh-ed25519') + nl(bytes((seed + i) & 0xff for i in range(64))))

    def mpint(b):
        return nl(b'\x00' + b if b[0] & 0x80 else b)

    newkeys = ssh_record(21, b'')
    encrypted_c = bytes((0x5a + i * 13) & 0xff for i in range(96))
    encrypted_s = bytes((0xa5 + i * 17) & 0xff for i in range(160))

    def session(cli_ip, srv_ip, cli_port, cli_mac, srv_mac, steps):
        pkts = []
        cseq, sseq = 0x3000, 0x4000

        def c(flags, payload=b''):
            nonlocal cseq
            pkts.append(eth_ip_tcp(cli_ip, srv_ip, cli_mac, srv_mac, cli_port, 22,
                                   cseq, sseq, flags, payload))
            cseq += len(payload)

        def s(flags, payload=b''):
            nonlocal sseq
            pkts.append(eth_ip_tcp(srv_ip, cli_ip, srv_mac, cli_mac, 22, cli_port,
                                   sseq, cseq, flags, payload))
            sseq += len(payload)

        pkts.append(eth_ip_tcp(cli_ip, srv_ip, cli_mac, srv_mac, cli_port, 22,
                               cseq, 0, 0x02))                     # SYN
        cseq += 1
        pkts.append(eth_ip_tcp(srv_ip, cli_ip, srv_mac, cli_mac, 22, cli_port,
                               sseq, cseq, 0x12))                  # SYN-ACK
        sseq += 1
        c(0x10)                                                    # ACK

        for side, payload in steps:
            (c if side == 'c' else s)(0x18, payload)

        c(0x11)                                                    # FIN
        cseq += 1
        s(0x11)                                                    # FIN
        sseq += 1
        c(0x10)
        return pkts

    # 1) curve25519, banner and KEXINIT in one server segment, key in 31
    s1 = session('10.9.51.1', '10.9.51.2', 49501,
                 bytes.fromhex('02aa00001001'), bytes.fromhex('02aa00001002'), [
                     ('c', b'SSH-2.0-OpenSSH_10.0\r\n'),
                     ('s', b'SSH-2.0-OpenSSH_10.0\r\n' + kexinit(b'curve25519-sha256', 0x22)),
                     ('c', kexinit(b'curve25519-sha256,ext-info-c', 0x11)),
                     ('c', ssh_record(30, nl(bytes(range(0x40, 0x60))))),                   # KEX_ECDH_INIT
                     ('s', ssh_record(31, nl(hostkey(0x10)) + nl(bytes(range(0x60, 0x80))) +
                                      sig(0x30)) + newkeys + encrypted_s),                   # KEX_ECDH_REPLY, NEWKEYS
                     ('c', newkeys + encrypted_c),
                     ('s', encrypted_s),
                 ])

    # 2) group exchange, 31 is the group, key in 33
    s2 = session('10.9.51.3', '10.9.51.4', 49502,
                 bytes.fromhex('02aa00001003'), bytes.fromhex('02aa00001004'), [
                     ('c', b'SSH-2.0-OpenSSH_10.0\r\n'),
                     ('s', b'SSH-2.0-OpenSSH_10.0\r\n'),
                     ('c', kexinit(b'diffie-hellman-group-exchange-sha256', 0x33)),
                     ('s', kexinit(b'diffie-hellman-group-exchange-sha256', 0x44)),
                     ('c', ssh_record(34, struct.pack('>III', 2048, 3072, 8192))),          # KEX_DH_GEX_REQUEST
                     ('s', ssh_record(31, mpint(b'\xff' * 256) + mpint(b'\x02'))),         # KEX_DH_GEX_GROUP
                     ('c', ssh_record(32, mpint(bytes(range(1, 129)) * 2))),                # KEX_DH_GEX_INIT
                     ('s', ssh_record(33, nl(hostkey(0x70)) + mpint(bytes(range(2, 130)) * 2) +
                                      sig(0x90)) + newkeys + encrypted_s),                   # KEX_DH_GEX_REPLY, NEWKEYS
                     ('c', newkeys + encrypted_c),
                     ('s', encrypted_s),
                 ])

    # 3, 4) post-quantum hybrids, client share is the KEM public key plus an
    # x25519 key, server share is the KEM ciphertext plus an x25519 key
    def hybrid(n, kex, cli_share, srv_share, seed):
        return session('10.9.51.%d' % (2 * n - 1), '10.9.51.%d' % (2 * n), 49500 + n,
                       bytes.fromhex('02aa000010%02x' % (2 * n - 1)),
                       bytes.fromhex('02aa000010%02x' % (2 * n)), [
                           ('c', b'SSH-2.0-OpenSSH_10.0\r\n'),
                           ('s', b'SSH-2.0-OpenSSH_10.0\r\n'),
                           ('c', kexinit(kex + b',curve25519-sha256,ext-info-c', 0x50 + n)),
                           ('s', kexinit(kex + b',curve25519-sha256', 0x60 + n)),
                           ('c', ssh_record(30, nl(bytes((seed + i) & 0xff for i in range(cli_share))))),
                           ('s', ssh_record(31, nl(hostkey(seed)) +
                                            nl(bytes((seed + 7 * i) & 0xff for i in range(srv_share))) +
                                            sig(seed + 0x20)) + newkeys + encrypted_s),
                           ('c', newkeys + encrypted_c),
                           ('s', encrypted_s),
                       ])

    s3 = hybrid(3, b'mlkem768x25519-sha256', 1184 + 32, 1088 + 32, 0xb0)
    s4 = hybrid(4, b'sntrup761x25519-sha512', 1158 + 32, 1039 + 32, 0xd0)

    # 5) gss kex, 31 is KEXGSS_CONTINUE and carries a GSS token from either side
    gss = b'gss-curve25519-sha256-toWM5Slw5Ew8Mqkay+al2g=='
    s5 = session('10.9.51.9', '10.9.51.10', 49505,
                 bytes.fromhex('02aa00001009'), bytes.fromhex('02aa0000100a'), [
                     ('c', b'SSH-2.0-OpenSSH_10.0\r\n'),
                     ('s', b'SSH-2.0-OpenSSH_10.0\r\n'),
                     ('c', kexinit(gss + b',curve25519-sha256,ext-info-c', 0x71)),
                     ('s', kexinit(gss + b',curve25519-sha256', 0x72)),
                     ('c', ssh_record(30, nl(bytes((0x21 + 3 * i) & 0xff for i in range(96))) +
                                      nl(bytes(range(0x80, 0xa0))))),                       # KEXGSS_INIT
                     ('s', ssh_record(31, nl(bytes((0x43 + 5 * i) & 0xff for i in range(80))))),  # KEXGSS_CONTINUE
                     ('c', ssh_record(31, nl(bytes((0x65 + 7 * i) & 0xff for i in range(48))))),  # KEXGSS_CONTINUE
                     ('s', ssh_record(32, nl(bytes(range(0xa0, 0xc0))) +
                                      nl(bytes((0x87 + 9 * i) & 0xff for i in range(28))) +
                                      b'\x00') + newkeys + encrypted_s),                     # KEXGSS_COMPLETE, NEWKEYS
                     ('c', newkeys + encrypted_c),
                     ('s', encrypted_s),
                 ])

    # 6) long session to the server of 1), 8 encrypted segments 100 seconds apart
    LONG_FIRST = 3 + 6
    LONG_COUNT = 8
    s6 = session('10.9.51.11', '10.9.51.2', 49506,
                 bytes.fromhex('02aa0000100b'), bytes.fromhex('02aa00001002'), [
                     ('c', b'SSH-2.0-OpenSSH_10.0\r\n'),
                     ('s', b'SSH-2.0-OpenSSH_10.0\r\n' + kexinit(b'curve25519-sha256', 0x82)),
                     ('c', kexinit(b'curve25519-sha256,ext-info-c', 0x81)),
                     ('c', ssh_record(30, nl(bytes(range(0x20, 0x40))))),
                     ('s', ssh_record(31, nl(hostkey(0x10)) + nl(bytes(range(0x30, 0x50))) +
                                      sig(0x50)) + newkeys + encrypted_s),
                     ('c', newkeys + encrypted_c),
                 ] + [('s', encrypted_s), ('c', encrypted_c)] * (LONG_COUNT // 2))

    out = b''
    ts = TS_START
    for pkts, slow in ((s1 + s2 + s3 + s4 + s5, range(0)), (s6, range(LONG_FIRST, LONG_FIRST + LONG_COUNT))):
        for i, p in enumerate(pkts):
            if i in slow:
                ts += 100
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05
    return out


def sec_tls_encrypted():
    # Two TLS sessions for when the encrypted field is set, each side has to send
    # its own ChangeCipherSpec or application data record first. The
    # "encrypted tls test" rule stops saving pcap at the packet that sets it.
    # 1) MySQL then TLS 1.2: greeting, SSL request and a full handshake. The
    #    server's NewSessionTicket and ChangeCipherSpec come after the client's
    #    ChangeCipherSpec. Expect protocols mysql and tls, encrypted=tls, and
    #    pcap saved through the server's ChangeCipherSpec segment.
    # 2) TLS 1.3 with a HelloRetryRequest: both sides send their compatibility
    #    ChangeCipherSpec before the second Client Hello and the real Server
    #    Hello. Expect encrypted=tls and pcap saved through the client's first
    #    application data segment.
    # Sessions 10.9.49.1:49601 -> 10.9.49.2:3306 and 10.9.49.3:49602 ->
    # 10.9.49.4:443 (Ethernet linktype).

    TS_START = 1700024000.0

    client_hello, _ = _tls_hellos()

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

    def session(cli_ip, srv_ip, cli_port, srv_port, cli_mac, srv_mac, steps):
        pkts = []
        cseq, sseq = 0x7000, 0x8000
        pkts.append(eth_ip_tcp(cli_ip, srv_ip, cli_mac, srv_mac, cli_port, srv_port, cseq, 0, 0x02)); cseq += 1
        pkts.append(eth_ip_tcp(srv_ip, cli_ip, srv_mac, cli_mac, srv_port, cli_port, sseq, cseq, 0x12)); sseq += 1
        pkts.append(eth_ip_tcp(cli_ip, srv_ip, cli_mac, srv_mac, cli_port, srv_port, cseq, sseq, 0x10))
        for side, payload in steps:
            if side == 'c':
                pkts.append(eth_ip_tcp(cli_ip, srv_ip, cli_mac, srv_mac, cli_port, srv_port, cseq, sseq, 0x18, payload)); cseq += len(payload)
            else:
                pkts.append(eth_ip_tcp(srv_ip, cli_ip, srv_mac, cli_mac, srv_port, cli_port, sseq, cseq, 0x18, payload)); sseq += len(payload)
        pkts.append(eth_ip_tcp(cli_ip, srv_ip, cli_mac, srv_mac, cli_port, srv_port, cseq, sseq, 0x11)); cseq += 1
        pkts.append(eth_ip_tcp(srv_ip, cli_ip, srv_mac, cli_mac, srv_port, cli_port, sseq, cseq, 0x11)); sseq += 1
        pkts.append(eth_ip_tcp(cli_ip, srv_ip, cli_mac, srv_mac, cli_port, srv_port, cseq, sseq, 0x10))
        return pkts

    def fill(n, seed):
        return bytes((seed * 29 + i * 11) & 0xff for i in range(n))

    def record(rtype, body, ver=b'\x03\x03'):
        return bytes([rtype]) + ver + struct.pack('>H', len(body)) + body

    def handshake(hstype, body):
        return bytes([hstype]) + struct.pack('>I', len(body))[1:] + body

    def ext(etype, data):
        return struct.pack('>HH', etype, len(data)) + data

    def server_hello(random, cipher, exts):
        body = b'\x03\x03' + random + b'\x00' + cipher + b'\x00' + struct.pack('>H', len(exts)) + exts
        return handshake(2, body)

    ccs = record(0x14, b'\x01')

    # 1) MySQL 5.7 greeting and SSL request, then TLS 1.2
    greeting = bytes.fromhex('4a0000000a352e372e3136004d6820000937522b2f25462900ffff080200ffc115'
                             '0000000000000000000069647844637e236654082b1b006d7973716c5f6e617469'
                             '76655f70617373776f726400')
    ssl_request = bytes.fromhex('200000018faa3a00ffffff00210000000000000000000000000000000000000000000000')
    s1 = session('10.9.49.1', '10.9.49.2', 49601, 3306,
                 bytes.fromhex('02aa00001b01'), bytes.fromhex('02aa00001b02'), [
                     ('s', greeting),
                     ('c', ssl_request),
                     ('c', record(0x16, client_hello('mysql-tls.example'), b'\x03\x01')),
                     ('s', record(0x16, server_hello(fill(32, 1), b'\xc0\x2f', ext(0xff01, b'\x00'))) +
                           record(0x16, handshake(14, b''))),                                  # ServerHello, ServerHelloDone
                     ('c', record(0x16, handshake(16, b'\x20' + fill(32, 2))) + ccs +
                           record(0x16, fill(40, 3))),                                         # ClientKeyExchange, CCS, Finished
                     ('s', record(0x16, handshake(4, struct.pack('>IH', 7200, 160) + fill(160, 4)))),  # NewSessionTicket
                     ('s', ccs + record(0x16, fill(40, 5))),                                   # CCS, Finished
                     ('c', record(0x17, fill(60, 6))),
                     ('s', record(0x17, fill(90, 7))),
                 ])

    # 2) TLS 1.3 HelloRetryRequest asking for secp256r1
    hrr_random = bytes.fromhex('cf21ad74e59a6111be1d8c021e65b891c2a211167abb8c5e079e09e2c8a8339c')
    hrr = server_hello(hrr_random, b'\x13\x01', ext(0x002b, b'\x03\x04') + ext(0x0033, b'\x00\x17'))
    real = server_hello(fill(32, 8), b'\x13\x01',
                        ext(0x002b, b'\x03\x04') + ext(0x0033, struct.pack('>HH', 0x0017, 65) + b'\x04' + fill(64, 9)))
    s2 = session('10.9.49.3', '10.9.49.4', 49602, 443,
                 bytes.fromhex('02aa00001b03'), bytes.fromhex('02aa00001b04'), [
                     ('c', record(0x16, client_hello('tls-hrr.example'), b'\x03\x01')),
                     ('s', record(0x16, hrr) + ccs),                                           # HelloRetryRequest, CCS
                     ('c', ccs + record(0x16, client_hello('tls-hrr.example', pad=65))),       # CCS, second ClientHello
                     ('s', record(0x16, real) + record(0x17, fill(600, 10))),                  # ServerHello, encrypted
                     ('s', record(0x17, fill(300, 11))),
                     ('c', record(0x17, fill(53, 12))),                                        # Finished
                     ('s', record(0x17, fill(120, 13))),
                     ('c', record(0x17, fill(80, 14))),
                 ])

    out = b''
    ts = TS_START
    for p in s1 + s2:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05
    return out


def sec_ssh_kexinit_overrun():
    # SSH session whose client KEXINIT has a corrupt final name-list length
    # that runs past the record end, with a NEWKEYS record buffered in the
    # same TCP segment. Regression for ssh.c passing all buffered bytes
    # instead of the record length to the KEXINIT parse: hassh was computed
    # over bytes of the following record.
    # Session 10.9.7.1:49407 -> 10.9.7.2:22 (Ethernet linktype).

    CLI_IP = '10.9.7.1'
    SRV_IP = '10.9.7.2'
    CLI_PORT = 49407
    SRV_PORT = 22
    TS_START = 1700007000.0

    CLI_MAC = bytes.fromhex('02aa00000f01')
    SRV_MAC = bytes.fromhex('02aa00000f02')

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

    def nl(s):
        return struct.pack('>I', len(s)) + s

    def ssh_record(code, payload):
        # packet_length(4) + padding_length(1) + code(1) + payload + padding
        padlen = 4
        body = bytes([padlen, code]) + payload + b'\0' * padlen
        return struct.pack('>I', len(body)) + body

    # KEXINIT payload: cookie + name-lists. The comp_c2s list (which is part
    # of the client hassh) claims 12 bytes but only 8 remain in the record
    # (4 content + 4 padding), so a parse using buffered bytes pulls 4 bytes
    # of the following NEWKEYS record into the hash.
    kexpay = (b'\x00' * 16 +
              nl(b'curve25519-sha256') +          # kex (hashed)
              nl(b'ssh-ed25519') +                # host key
              nl(b'aes128-ctr') +                 # enc c2s (hashed)
              nl(b'aes128-ctr') +                 # enc s2c
              nl(b'hmac-sha2-256') +              # mac c2s (hashed)
              nl(b'hmac-sha2-256') +              # mac s2c
              struct.pack('>I', 12) + b'none')    # comp c2s: length overruns record
    kexinit = ssh_record(20, kexpay)
    # Follow-on bytes: under buffered-length parsing, comp_c2s (len 12) pulls
    # the first 4 bytes and comp_s2c reads len 0 from the next 4, so a hassh
    # polluted with cross-record bytes is stored
    follow = bytes.fromhex('0000000C00000000')

    def build():
        pkts = []
        cseq, sseq = 0x1000, 0x2000

        def c(flags, payload=b''):
            nonlocal cseq
            pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT,
                                   cseq, sseq, flags, payload))
            cseq += len(payload)

        def s(flags, payload=b''):
            nonlocal sseq
            pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, CLI_PORT,
                                   sseq, cseq, flags, payload))
            sseq += len(payload)

        pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT,
                               cseq, 0, 0x02))                     # SYN
        cseq += 1
        pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, CLI_PORT,
                               sseq, cseq, 0x12))                  # SYN-ACK
        sseq += 1
        c(0x10)                                                    # ACK

        c(0x18, b'SSH-2.0-hasshtest\r\n')
        s(0x18, b'SSH-2.0-testserver\r\n')
        # Corrupt KEXINIT and follow-on record bytes in one segment
        c(0x18, kexinit + follow)
        s(0x10)

        c(0x11)                                                    # FIN
        cseq += 1
        s(0x11)                                                    # FIN
        sseq += 1
        c(0x10)

        out = b''
        ts = TS_START
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05

        return out
    return build()


def sec_udp_zero_ulen():
    # UDP session whose second packet claims uh_ulen == 0 (malformed, less
    # than the 8-byte UDP header). Regression for udp.c udp_pre_process
    # adding MIN(ulen, payload) - 8 == -8 to the uint64 databytes counter,
    # wrapping it to ~1.8e19.
    # Session 10.9.8.1:40100 -> 10.9.8.2:9999 (Ethernet linktype).

    CLI_IP = '10.9.8.1'
    SRV_IP = '10.9.8.2'
    TS_START = 1700008000.0

    CLI_MAC = bytes.fromhex('02aa00001001')
    SRV_MAC = bytes.fromhex('02aa00001002')

    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff

    def udp_pkt(payload, ulen=None):
        if ulen is None:
            ulen = 8 + len(payload)
        udp = struct.pack('>HHHH', 40100, 9999, ulen, 0) + payload
        iplen = 20 + len(udp)
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 1, 0, 64, 17, 0,
                         bytes(map(int, CLI_IP.split('.'))), bytes(map(int, SRV_IP.split('.'))))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        return SRV_MAC + CLI_MAC + b'\x08\x00' + ip + udp

    pkts = [
        udp_pkt(b'udplenokpayload!'),           # valid: 16 databytes
        udp_pkt(b'udplenokpayload!', ulen=0),   # malformed ulen
    ]

    out = b''
    ts = TS_START
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05
    return out


def sec_websocket_split():
    # WebSocket session exercising frames that span TCP segments:
    #   - masked Text frame split across two segments (was: sample lost)
    #   - fragmented Text message with an interleaved Ping (was: the
    #     continuation frame inherited the Ping opcode and lost its sample)
    #   - server Close frame split across two segments (was: code/reason lost)
    # Session 10.9.9.1:49500 -> 10.9.9.2:80 (Ethernet linktype).

    CLI_IP = '10.9.9.1'
    SRV_IP = '10.9.9.2'
    CLI_PORT = 49500
    SRV_PORT = 80
    TS_START = 1700009000.0

    CLI_MAC = bytes.fromhex('02aa00001101')
    SRV_MAC = bytes.fromhex('02aa00001102')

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

    def ws_frame(fin, opcode, payload, mask=None):
        b0 = (0x80 if fin else 0) | opcode
        b1 = len(payload) | (0x80 if mask else 0)
        out = bytes([b0, b1])
        if mask:
            out += mask + bytes(payload[i] ^ mask[i & 3] for i in range(len(payload)))
        else:
            out += payload
        return out

    MASK = bytes.fromhex('11223344')
    split_text = ws_frame(1, 1, b'SplitFrameSample', MASK)
    frag1 = ws_frame(0, 1, b'FragHeadPart', MASK)
    ping = ws_frame(1, 9, b'', MASK)
    cont = ws_frame(1, 0, b'FragTailPart', MASK)
    close = ws_frame(1, 8, struct.pack('>H', 1000) + b'bye-split')

    def build():
        pkts = []
        cseq, sseq = 0x1000, 0x2000

        def c(flags, payload=b''):
            nonlocal cseq
            pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT,
                                   cseq, sseq, flags, payload))
            cseq += len(payload)

        def s(flags, payload=b''):
            nonlocal sseq
            pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, CLI_PORT,
                                   sseq, cseq, flags, payload))
            sseq += len(payload)

        pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT,
                               cseq, 0, 0x02))                     # SYN
        cseq += 1
        pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, CLI_PORT,
                               sseq, cseq, 0x12))                  # SYN-ACK
        sseq += 1
        c(0x10)                                                    # ACK

        c(0x18, b'GET /chat HTTP/1.1\r\n'
                b'Host: ws.split.test\r\n'
                b'Upgrade: websocket\r\n'
                b'Connection: Upgrade\r\n'
                b'Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n'
                b'Sec-WebSocket-Version: 13\r\n\r\n')
        s(0x18, b'HTTP/1.1 101 Switching Protocols\r\n'
                b'Upgrade: websocket\r\n'
                b'Connection: Upgrade\r\n'
                b'Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n\r\n')
        c(0x10)

        # Text frame split mid-payload across two segments
        c(0x18, split_text[:14])
        s(0x10)
        c(0x18, split_text[14:])
        s(0x10)

        # Fragmented text message with interleaved ping
        c(0x18, frag1 + ping + cont)
        s(0x10)

        # Server close frame split mid-reason across two segments
        s(0x18, close[:6])
        c(0x10)
        s(0x18, close[6:])
        c(0x10)

        c(0x11)                                                    # FIN
        cseq += 1
        s(0x11)                                                    # FIN
        sseq += 1
        c(0x10)

        out = b''
        ts = TS_START
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05

        return out
    return build()


def sec_tls_ja3_edge():
    # TLS sessions with degenerate hellos:
    #   S1 10.9.10.1: server hello extensions block of 1 garbage byte - the
    #      truncated header import appended a bogus "0" (fake SNI) to the
    #      JA3S extension list
    #   S2 10.9.11.1: client hello whose extensions are all GREASE - the
    #      trailing-dash rewind on the empty list error-flagged the BSB and
    #      suppressed JA3 entirely
    #   S3 10.9.12.1: client hello with an all-GREASE supported-groups list
    #      and an empty ec-point-formats list - same empty-rewind suppression
    # (Ethernet linktype, port 443.)

    TS_START = 1700010000.0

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

    def ext(etype, body):
        return struct.pack('>HH', etype, len(body)) + body

    def client_hello(ciphers, exts):
        body = (b'\x03\x03' + bytes(range(32)) + b'\x00' +
                struct.pack('>H', 2 * len(ciphers)) + b''.join(struct.pack('>H', c) for c in ciphers) +
                b'\x01\x00' +
                struct.pack('>H', len(exts)) + exts)
        hs = b'\x01' + len(body).to_bytes(3, 'big') + body
        return b'\x16\x03\x01' + struct.pack('>H', len(hs)) + hs

    def server_hello(cipher, extbytes):
        body = (b'\x03\x03' + bytes(range(32, 64)) + b'\x00' +
                struct.pack('>H', cipher) + b'\x00' + extbytes)
        hs = b'\x02' + len(body).to_bytes(3, 'big') + body
        return b'\x16\x03\x03' + struct.pack('>H', len(hs)) + hs

    CIPHERS = [0x1301, 0x1302]
    sni = ext(0, b'\x00\x0f\x00\x00\x0cja3edge.test')

    sessions = [
        # S1: normal client, server ext block = length 1 + garbage byte
        ('10.9.10.1', '10.9.10.2', 49601, bytes.fromhex('02aa00001201'), bytes.fromhex('02aa00001202'),
         client_hello(CIPHERS, sni), server_hello(0x1301, b'\x00\x01\x00')),
        # S2: client extensions all GREASE
        ('10.9.11.1', '10.9.11.2', 49602, bytes.fromhex('02aa00001301'), bytes.fromhex('02aa00001302'),
         client_hello(CIPHERS, ext(0x0a0a, b'') + ext(0x1a1a, b'')), server_hello(0x1301, b'')),
        # S3: client supported-groups all GREASE + empty ec-point-formats
        ('10.9.12.1', '10.9.12.2', 49603, bytes.fromhex('02aa00001401'), bytes.fromhex('02aa00001402'),
         client_hello(CIPHERS, ext(0x000a, b'\x00\x02\x0a\x0a') + ext(0x000b, b'\x00')),
         server_hello(0x1301, b'')),
    ]

    out = b''
    ts = TS_START
    for cli, srv, cport, cmac, smac, chello, shello in sessions:
        pkts = []
        cseq, sseq = 0x1000, 0x2000
        pkts.append(eth_ip_tcp(cli, srv, cmac, smac, cport, 443, cseq, 0, 0x02))
        cseq += 1
        pkts.append(eth_ip_tcp(srv, cli, smac, cmac, 443, cport, sseq, cseq, 0x12))
        sseq += 1
        pkts.append(eth_ip_tcp(cli, srv, cmac, smac, cport, 443, cseq, sseq, 0x10))
        pkts.append(eth_ip_tcp(cli, srv, cmac, smac, cport, 443, cseq, sseq, 0x18, chello))
        cseq += len(chello)
        pkts.append(eth_ip_tcp(srv, cli, smac, cmac, 443, cport, sseq, cseq, 0x18, shello))
        sseq += len(shello)
        pkts.append(eth_ip_tcp(cli, srv, cmac, smac, cport, 443, cseq, sseq, 0x11))
        cseq += 1
        pkts.append(eth_ip_tcp(srv, cli, smac, cmac, 443, cport, sseq, cseq, 0x11))
        sseq += 1
        pkts.append(eth_ip_tcp(cli, srv, cmac, smac, cport, 443, cseq, sseq, 0x10))

        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05
    return out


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


def sec_oracle_big_connect():
    # Oracle TNS CONNECT whose connect-data is > 255 bytes, so the 16-bit
    # connect-data length/offset high bytes are nonzero. Regression for
    # oracle.c reading only the low bytes (data[25]/data[27]): such sessions
    # were never classified.
    # Session 10.9.15.1:49800 -> 10.9.15.2:1521 (Ethernet linktype).

    CLI_IP = '10.9.15.1'
    SRV_IP = '10.9.15.2'
    TS_START = 1700012000.0

    CLI_MAC = bytes.fromhex('02aa00001701')
    SRV_MAC = bytes.fromhex('02aa00001702')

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

    pad = '(PAD=' + 'x' * 200 + ')'
    cdata = ('(DESCRIPTION=(CONNECT_DATA=(SERVICE_NAME=bigsvc.example.test)'
             '(CID=(PROGRAM=sqlplus)(USER=bigoracleuser))' + pad +
             ')(ADDRESS=(PROTOCOL=TCP)(HOST=bighost.example.test)(PORT=1521)))').encode()
    assert len(cdata) > 255
    cdoff = 34
    tnslen = cdoff + len(cdata)
    hdr = struct.pack('>HHBBH', tnslen, 0, 1, 0, 0)          # len, csum, type=CONNECT, rsvd, hdrcsum
    body = struct.pack('>HHHHHHHHHH', 0x0138, 0x012c, 0, 2048, 32767, 0x4f98, 0, 1, len(cdata), cdoff)
    body += struct.pack('>IH', 0, 0)                         # max recv, flags
    connect = hdr + body + cdata
    assert len(connect) == tnslen

    pkts = []
    cseq, sseq = 0x1000, 0x2000
    pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, 49800, 1521, cseq, 0, 0x02)); cseq += 1
    pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, 1521, 49800, sseq, cseq, 0x12)); sseq += 1
    pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, 49800, 1521, cseq, sseq, 0x10))
    pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, 49800, 1521, cseq, sseq, 0x18, connect)); cseq += len(connect)
    pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, 1521, 49800, sseq, cseq, 0x10))
    pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, 49800, 1521, cseq, sseq, 0x11)); cseq += 1
    pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, 1521, 49800, sseq, cseq, 0x11)); sseq += 1
    pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, 49800, 1521, cseq, sseq, 0x10))

    out = b''
    ts = TS_START
    for p in pkts:
        sec = int(ts); usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05
    return out


def sec_sip_radius_edge():
    # S1 10.9.16.x TCP 5060: session opening with "OPTIONS sip:" (was: TCP
    #    classifier missing OPTIONS prefix, only classified via the server's
    #    SIP/2.0 response so the request methods were lost) and a later
    #    PUBLISH request (was: not in sip_is_method, never recorded)
    # S2 10.9.17.x UDP 1812: RADIUS datagram with 2 trailing padding bytes
    #    (was: classifier required exact length, never classified)
    # S3 10.9.18.x UDP 1812: RADIUS with a malformed Framed-IP attribute
    #    before valid attributes (was: attribute walk aborted, dropping them)

    TS_START = 1700013000.0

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

    def eth_ip_udp(src, dst, smac, dmac, sport, dport, payload):
        udp = struct.pack('>HHHH', sport, dport, 8 + len(payload), 0) + payload
        iplen = 20 + len(udp)
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 1, 0, 64, 17, 0,
                         bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        return dmac + smac + b'\x08\x00' + ip + udp

    out = b''
    ts = TS_START

    # --- S1: SIP over TCP ---
    CLI, SRV = '10.9.16.1', '10.9.16.2'
    CMAC, SMAC = bytes.fromhex('02aa00001801'), bytes.fromhex('02aa00001802')
    options = (b'OPTIONS sip:probe@edge.test SIP/2.0\r\n'
               b'Via: SIP/2.0/TCP 10.9.16.1:5060\r\n'
               b'From: <sip:watcher@edge.test>\r\n'
               b'To: <sip:probe@edge.test>\r\n'
               b'Call-ID: opt1@edge.test\r\n'
               b'CSeq: 1 OPTIONS\r\n'
               b'Content-Length: 0\r\n\r\n')
    ok200 = (b'SIP/2.0 200 OK\r\n'
             b'Via: SIP/2.0/TCP 10.9.16.1:5060\r\n'
             b'From: <sip:watcher@edge.test>\r\n'
             b'To: <sip:probe@edge.test>\r\n'
             b'Call-ID: opt1@edge.test\r\n'
             b'CSeq: 1 OPTIONS\r\n'
             b'Content-Length: 0\r\n\r\n')
    publish = (b'PUBLISH sip:watcher@edge.test SIP/2.0\r\n'
               b'Via: SIP/2.0/TCP 10.9.16.1:5060\r\n'
               b'From: <sip:watcher@edge.test>\r\n'
               b'To: <sip:watcher@edge.test>\r\n'
               b'Call-ID: pub1@edge.test\r\n'
               b'CSeq: 2 PUBLISH\r\n'
               b'Event: presence\r\n'
               b'Content-Length: 0\r\n\r\n')
    pkts = []
    cseq, sseq = 0x1000, 0x2000
    pkts.append(eth_ip_tcp(CLI, SRV, CMAC, SMAC, 5060, 5060, cseq, 0, 0x02)); cseq += 1
    pkts.append(eth_ip_tcp(SRV, CLI, SMAC, CMAC, 5060, 5060, sseq, cseq, 0x12)); sseq += 1
    pkts.append(eth_ip_tcp(CLI, SRV, CMAC, SMAC, 5060, 5060, cseq, sseq, 0x10))
    pkts.append(eth_ip_tcp(CLI, SRV, CMAC, SMAC, 5060, 5060, cseq, sseq, 0x18, options)); cseq += len(options)
    pkts.append(eth_ip_tcp(SRV, CLI, SMAC, CMAC, 5060, 5060, sseq, cseq, 0x18, ok200)); sseq += len(ok200)
    pkts.append(eth_ip_tcp(CLI, SRV, CMAC, SMAC, 5060, 5060, cseq, sseq, 0x18, publish)); cseq += len(publish)
    pkts.append(eth_ip_tcp(SRV, CLI, SMAC, CMAC, 5060, 5060, sseq, cseq, 0x10))
    pkts.append(eth_ip_tcp(CLI, SRV, CMAC, SMAC, 5060, 5060, cseq, sseq, 0x11)); cseq += 1
    pkts.append(eth_ip_tcp(SRV, CLI, SMAC, CMAC, 5060, 5060, sseq, cseq, 0x11)); sseq += 1
    pkts.append(eth_ip_tcp(CLI, SRV, CMAC, SMAC, 5060, 5060, cseq, sseq, 0x10))
    for p in pkts:
        sec = int(ts); usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05

    def attr(t, val):
        return bytes([t, len(val) + 2]) + val

    def radius(attrs, pad=0):
        body = b''.join(attrs)
        rlen = 20 + len(body)
        return struct.pack('>BBH', 1, 1, rlen) + bytes(16) + body + b'\0' * pad

    # --- S2: padded RADIUS ---
    r2 = radius([attr(1, b'paduser'),
                 attr(4, bytes(map(int, '10.9.17.2'.split('.')))),
                 attr(8, bytes(map(int, '192.168.50.5'.split('.'))))], pad=2)
    for _ in range(2):
        p = eth_ip_udp('10.9.17.1', '10.9.17.2', bytes.fromhex('02aa00001901'),
                       bytes.fromhex('02aa00001902'), 50100, 1812, r2)
        sec = int(ts); usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05

    # --- S3: malformed Framed-IP attr (6-byte value) before valid attrs ---
    r3 = radius([attr(8, bytes(map(int, '192.168.60.6'.split('.'))) + b'\0\0'),
                 attr(4, bytes(map(int, '10.9.18.2'.split('.')))),
                 attr(1, b'badattruser')])
    for _ in range(2):
        p = eth_ip_udp('10.9.18.1', '10.9.18.2', bytes.fromhex('02aa00001a01'),
                       bytes.fromhex('02aa00001a02'), 50101, 1812, r3)
        sec = int(ts); usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05

    return out


def sec_tls_256ext():
    # TLS session whose ServerHello carries exactly 256 non-GREASE extensions
    # (types 0x0000-0x00ff, all empty).  Exercises the ja4plus JA4S extension
    # hashing buffer: with tmpBuf[5*256] the 256th "%04x," snprintf lacked NUL
    # space, error-flagging the BSB and hashing 255 extensions plus a trailing
    # comma.  (Ethernet linktype, port 443, client 10.9.19.1.)

    TS_START = 1700014000.0

    CMAC = bytes.fromhex('02aa00001b01')
    SMAC = bytes.fromhex('02aa00001b02')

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

    def tls_rec(hs_type, body):
        hs = bytes([hs_type]) + len(body).to_bytes(3, 'big') + body
        return b'\x16\x03\x03' + struct.pack('>H', len(hs)) + hs

    chello = tls_rec(1, (b'\x03\x03' + bytes(range(32)) + b'\x00' +
                         b'\x00\x02\x13\x01' +      # 1 cipher
                         b'\x01\x00' +              # compression
                         b'\x00\x00'))              # no extensions

    exts = b''.join(struct.pack('>HH', t, 0) for t in range(256))
    shello = tls_rec(2, (b'\x03\x03' + bytes(range(32, 64)) + b'\x00' +
                         b'\x13\x02' + b'\x00' +
                         struct.pack('>H', len(exts)) + exts))

    CLI, SRV, CPORT = '10.9.19.1', '10.9.19.2', 49621
    pkts = []
    cseq, sseq = 0x1000, 0x2000
    pkts.append(eth_ip_tcp(CLI, SRV, CMAC, SMAC, CPORT, 443, cseq, 0, 0x02)); cseq += 1
    pkts.append(eth_ip_tcp(SRV, CLI, SMAC, CMAC, 443, CPORT, sseq, cseq, 0x12)); sseq += 1
    pkts.append(eth_ip_tcp(CLI, SRV, CMAC, SMAC, CPORT, 443, cseq, sseq, 0x10))
    pkts.append(eth_ip_tcp(CLI, SRV, CMAC, SMAC, CPORT, 443, cseq, sseq, 0x18, chello)); cseq += len(chello)
    pkts.append(eth_ip_tcp(SRV, CLI, SMAC, CMAC, 443, CPORT, sseq, cseq, 0x18, shello)); sseq += len(shello)
    pkts.append(eth_ip_tcp(CLI, SRV, CMAC, SMAC, CPORT, 443, cseq, sseq, 0x11)); cseq += 1
    pkts.append(eth_ip_tcp(SRV, CLI, SMAC, CMAC, 443, CPORT, sseq, cseq, 0x11)); sseq += 1
    pkts.append(eth_ip_tcp(CLI, SRV, CMAC, SMAC, CPORT, 443, cseq, sseq, 0x10))

    out = b''
    ts = TS_START
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05
    return out


def sec_dhcpv6_relay():
    # DHCPv6 sessions exercising message types beyond the basic client set:
    #   S1 fe80::9:1: Solicit (1) - baseline
    #   S2 fe80::9:2: Leasequery (14) - dropped by parsers that reject type > 11
    #   S3 fe80::9:3: Relay-Forward (12) - 34-byte relay header (msg-type,
    #      hop-count, link-address, peer-address) before the options; parsers
    #      that skip only 4 bytes read the link address as garbage TLVs
    # Covers capture/parsers/dhcp.c dhcpv6_process relay handling and the
    # ja4plus JA4D6 type/header fixes.  Each datagram is sent twice since the
    # first packet of a UDP session only runs the port classifier.

    TS_START = 1700015000.0

    CMAC = bytes.fromhex('02aa00001c01')
    SMAC = bytes.fromhex('02aa00001c02')

    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff

    def eth_ip6_udp(src_str, dst_str, sport, dport, payload):
        src = socket.inet_pton(socket.AF_INET6, src_str)
        dst = socket.inet_pton(socket.AF_INET6, dst_str)
        udp = struct.pack('!HHHH', sport, dport, 8 + len(payload), 0) + payload
        pseudo = src + dst + struct.pack('!I', len(udp)) + b'\x00\x00\x00\x11'
        udp = udp[:6] + struct.pack('!H', csum(pseudo + udp) or 0xffff) + udp[8:]
        ip = struct.pack('!IHBB', (6 << 28), len(udp), 17, 64) + src + dst
        return SMAC + CMAC + b'\x86\xdd' + ip + udp

    def opt(t, v):
        return struct.pack('>HH', t, len(v)) + v

    duid = opt(1, bytes.fromhex('000100012aabbccdd00112233445'))   # clientid
    oro = opt(6, struct.pack('>HH', 23, 24))                       # req opts 23,24
    elap = opt(8, b'\x00\x00')

    solicit = b'\x01\xaa\xbb\xcc' + duid + elap + oro + opt(3, bytes(12))
    leasequery = b'\x0e\x11\x22\x33' + duid + oro
    relayfwd = (b'\x0c\x00' +
                socket.inet_pton(socket.AF_INET6, '2001:db8::1') +
                socket.inet_pton(socket.AF_INET6, 'fe80::211:22ff:fe33:4455') +
                opt(9, solicit) + opt(18, b'eth0'))

    datagrams = [
        ('fe80::9:1', 'ff02::1:2', 546, 547, solicit),
        ('fe80::9:2', 'ff02::1:2', 546, 547, leasequery),
        ('fe80::9:3', '2001:db8::99', 547, 547, relayfwd),
    ]

    out = b''
    ts = TS_START
    for src, dst, sport, dport, payload in datagrams:
        for _ in range(2):
            p = eth_ip6_udp(src, dst, sport, dport, payload)
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05
    return out


def _deep_offset_common():
    # Shared helpers for the deep-offset ipOffset guard sections.
    # ArkimePacket_t.ipOffset is an 11-bit bitfield, so packet.c rejects any
    # IP header that starts >= 2048 bytes from the start of the packet
    # (arkime_packet_ip4 / arkime_packet_ip6 return ARKIME_PACKET_CORRUPT).
    # We build an outer IPv6 packet whose destination-options extension
    # header is the maximum 2048 bytes ((255 + 1) * 8), pushing the inner
    # tunneled IP header to offset 14 (eth) + 40 (ip6) + 2048 = 2102.

    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff

    def dstopts(nxt, total):
        # Build a destination-options header of exactly `total` bytes
        # ([nxt][hdrExtLen] + PadN options) so tshark dissects it cleanly.
        hdr = struct.pack('BB', nxt, (total >> 3) - 1)
        pad = total - 2
        opts = b''
        while pad > 0:
            if pad == 1:
                opts += b'\x00'                      # Pad1
                pad -= 1
            else:
                n = min(pad - 2, 255)
                opts += struct.pack('BB', 1, n) + bytes(n)  # PadN
                pad -= 2 + n
        return hdr + opts

    def outer(nxt, inner, src, dst):
        ext = dstopts(nxt, 2048)
        plen = len(ext) + len(inner)
        ip6 = struct.pack('>IHBB', 0x60000000, plen, 60, 64) + \
            socket.inet_pton(socket.AF_INET6, src) + \
            socket.inet_pton(socket.AF_INET6, dst)
        return ip6 + ext + inner

    return csum, outer


def sec_ip4_deep_offset():
    # IPv4-in-IPv6 where the inner (structurally valid) IPv4 header starts at
    # offset 2102 from the start of the packet, exercising the
    # `(uint8_t *)data - packet->pkt >= 2048` CORRUPT guard in
    # arkime_packet_ip4 (packet.c).  Classifies as a corrupt session.
    # Outer 2001:db8:900::1 -> 2001:db8:900::2, inner 10.9.10.1:40200 -> 10.9.10.2:40201.

    TS_START = 1700016000.0
    CMAC = bytes.fromhex('02aa00001601')
    SMAC = bytes.fromhex('02aa00001602')

    csum, outer = _deep_offset_common()

    payload = b'deep4!!!'
    udp = struct.pack('>HHHH', 40200, 40201, 8 + len(payload), 0) + payload
    iplen = 20 + len(udp)
    ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 0x1601, 0, 64, 17, 0,
                     socket.inet_aton('10.9.10.1'), socket.inet_aton('10.9.10.2'))
    ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
    inner = ip + udp

    p = SMAC + CMAC + b'\x86\xdd' + outer(4, inner, '2001:db8:900::1', '2001:db8:900::2')

    sec = int(TS_START)
    return struct.pack('<IIII', sec, 0, len(p), len(p)) + p


def sec_ip6_deep_offset():
    # IPv6-in-IPv6 where the inner (structurally valid) IPv6 header starts at
    # offset 2102 from the start of the packet, exercising the
    # `(uint8_t *)data - packet->pkt >= 2048` CORRUPT guard in
    # arkime_packet_ip6 (packet.c).  Classifies as a corrupt session.
    # Outer 2001:db8:901::1 -> 2001:db8:901::2, inner 2001:db8:902::1:40300 -> 2001:db8:902::2:40301.

    TS_START = 1700016100.0
    CMAC = bytes.fromhex('02aa00001603')
    SMAC = bytes.fromhex('02aa00001604')

    csum, outer = _deep_offset_common()

    src = socket.inet_pton(socket.AF_INET6, '2001:db8:902::1')
    dst = socket.inet_pton(socket.AF_INET6, '2001:db8:902::2')
    payload = b'deep6!!!'
    udp = struct.pack('>HHHH', 40300, 40301, 8 + len(payload), 0) + payload
    pseudo = src + dst + struct.pack('>I', len(udp)) + b'\x00\x00\x00\x11'
    udp = udp[:6] + struct.pack('>H', csum(pseudo + udp) or 0xffff) + udp[8:]
    inner = struct.pack('>IHBB', 0x60000000, len(udp), 17, 64) + src + dst + udp

    p = SMAC + CMAC + b'\x86\xdd' + outer(41, inner, '2001:db8:901::1', '2001:db8:901::2')

    sec = int(TS_START)
    return struct.pack('<IIII', sec, 0, len(p), len(p)) + p


def sec_http2_pseudo_order():
    # Append an HTTP/2 http.uri regression session to arkime_synthetic.pcap.
    #
    # Session 10.9.20.1:49601 -> 10.9.20.2:80 (Ethernet linktype):
    #   http.uri is built from :authority + :path, so cover the cases the
    #   nghttp2 capture does not (it always sends :path before :authority):
    #     - stream 1: :authority emitted BEFORE :path
    #     - stream 3: :authority carries a port, which http.uri keeps and
    #                 http.host strips
    #     - stream 5: no :authority at all, so http.uri is just the path
    #   All headers use HPACK literals without indexing so no dynamic table
    #   state is needed.

    CLI_IP = '10.9.20.1'
    SRV_IP = '10.9.20.2'
    CLI_PORT = 49601
    SRV_PORT = 80
    TS_START = 1700020000.0

    CLI_MAC = bytes.fromhex('02aa00001401')
    SRV_MAC = bytes.fromhex('02aa00001402')

    PREFACE = b'PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n'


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


    def hdr(name, value):
        # HPACK literal header field without indexing, new name, no huffman
        n = name.encode()
        v = value.encode()
        return b'\x00' + bytes([len(n)]) + n + bytes([len(v)]) + v


    def frame(ftype, flags, streamid, body=b''):
        return struct.pack('>BHBBI', len(body) >> 16, len(body) & 0xffff,
                           ftype, flags, streamid) + body


    def headers(streamid, *hdrs):
        return frame(0x01, 0x05, streamid, b''.join(hdrs))   # END_STREAM|END_HEADERS


    def build():
        pkts = []
        cseq, sseq = 0x3000, 0x4000

        def c(flags, payload=b''):
            nonlocal cseq
            pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT,
                                   cseq, sseq, flags, payload))
            cseq += len(payload)

        def s(flags, payload=b''):
            nonlocal sseq
            pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, CLI_PORT,
                                   sseq, cseq, flags, payload))
            sseq += len(payload)

        pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, CLI_PORT, SRV_PORT,
                               cseq, 0, 0x02))                     # SYN
        cseq += 1
        pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, SRV_PORT, CLI_PORT,
                               sseq, cseq, 0x12))                  # SYN-ACK
        sseq += 1
        c(0x10)                                                    # ACK

        c(0x18, PREFACE + frame(0x04, 0, 0))                       # preface + empty SETTINGS
        s(0x18, frame(0x04, 0, 0))
        c(0x10)

        # :authority before :path
        c(0x18, headers(1,
                        hdr(':method', 'GET'),
                        hdr(':scheme', 'http'),
                        hdr(':authority', 'h2order.synthetic.test'),
                        hdr(':path', '/authority-first?a=1'),
                        hdr('user-agent', 'arkime-synthetic-h2')))
        s(0x18, headers(1, hdr(':status', '200')))
        c(0x10)

        # :authority with a port
        c(0x18, headers(3,
                        hdr(':method', 'POST'),
                        hdr(':scheme', 'http'),
                        hdr(':authority', 'h2port.synthetic.test:8443'),
                        hdr(':path', '/with-port')))
        s(0x18, headers(3, hdr(':status', '204')))
        c(0x10)

        # no :authority at all
        c(0x18, headers(5,
                        hdr(':method', 'GET'),
                        hdr(':scheme', 'http'),
                        hdr(':path', '/no-authority')))
        s(0x18, headers(5, hdr(':status', '404')))
        c(0x10)

        c(0x11)                                                    # FIN
        cseq += 1
        s(0x11)                                                    # FIN
        sseq += 1
        c(0x10)

        out = b''
        ts = TS_START
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05

        return out
    return build()


def sec_ip4_frag_last_first():
    # IPv4 UDP datagram split into two fragments sent final fragment
    # (MF clear) first. Regression for arkime_packet_frags_process only
    # noting the final fragment when it wasn't the first seen, so the
    # datagram was never reassembled and the session was never created.
    # Session 10.9.21.1:40300 -> 10.9.21.2:40301 (Ethernet linktype).

    TS_START = 1700017000.0
    CLI_MAC = bytes.fromhex('02aa00002101')
    SRV_MAC = bytes.fromhex('02aa00002102')

    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff

    payload = b'lastfragmentfirst!reassembledOK!' * 2   # 64 bytes
    udp = struct.pack('>HHHH', 40300, 40301, 8 + len(payload), 0) + payload

    def frag(data, off, mf):
        flags_off = (0x2000 if mf else 0) | (off // 8)
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + len(data), 0x2101, flags_off, 64, 17, 0,
                         socket.inet_aton('10.9.21.1'), socket.inet_aton('10.9.21.2'))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        return SRV_MAC + CLI_MAC + b'\x08\x00' + ip + data

    pkts = [
        frag(udp[32:], 32, False),   # final fragment first
        frag(udp[:32], 0, True),
    ]

    out = b''
    ts = TS_START
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05
    return out


def sec_http2_stream_slots():
    # Append HTTP/2 stream slot regression sessions to arkime_synthetic.pcap.
    #
    # Session 10.9.22.1:49701 -> 10.9.22.2:80 (Ethernet linktype):
    #   16 GET streams are left open so every stream slot is used, stream 33
    #   then adds :authority and :path to the HPACK dynamic table, the open
    #   streams are reset, and stream 35 uses dynamic table indexes 63/62.
    #   Expect http.uri hidden.example/hidden and tag http2:too-many-streams.
    #
    # Session 10.9.23.1:49702 -> 10.9.23.2:80 (Ethernet linktype):
    #   17 request/response pairs where each response's END_STREAM DATA frame
    #   is split across two TCP segments. Expect host s16.example.

    TS_START = 1700021000.0

    CLI_MAC = bytes.fromhex('02aa00001601')
    SRV_MAC = bytes.fromhex('02aa00001602')

    PREFACE = b'PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n'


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


    def frame(ftype, flags, streamid, body=b''):
        return struct.pack('>BHBBI', len(body) >> 16, len(body) & 0xffff,
                           ftype, flags, streamid) + body


    def hstr(value):
        return bytes([len(value)]) + value.encode()


    def session(cli_ip, srv_ip, cli_port, ts, client_server):
        pkts = []
        cseq, sseq = 0x3000, 0x4000

        def c(flags, payload=b''):
            nonlocal cseq
            pkts.append(eth_ip_tcp(cli_ip, srv_ip, CLI_MAC, SRV_MAC, cli_port, 80,
                                   cseq, sseq, flags, payload))
            cseq += len(payload)

        def s(flags, payload=b''):
            nonlocal sseq
            pkts.append(eth_ip_tcp(srv_ip, cli_ip, SRV_MAC, CLI_MAC, 80, cli_port,
                                   sseq, cseq, flags, payload))
            sseq += len(payload)

        pkts.append(eth_ip_tcp(cli_ip, srv_ip, CLI_MAC, SRV_MAC, cli_port, 80,
                               cseq, 0, 0x02))                     # SYN
        cseq += 1
        pkts.append(eth_ip_tcp(srv_ip, cli_ip, SRV_MAC, CLI_MAC, 80, cli_port,
                               sseq, cseq, 0x12))                  # SYN-ACK
        sseq += 1
        c(0x10)                                                    # ACK

        c(0x18, PREFACE + frame(0x04, 0, 0))                       # preface + empty SETTINGS
        s(0x18, frame(0x04, 0, 0))

        client_server(c, s)

        c(0x11)                                                    # FIN
        cseq += 1
        s(0x11)                                                    # FIN
        sseq += 1
        c(0x10)

        out = b''
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05
        return out


    def no_slot(c, s):
        # GET, http, / and :authority as a literal without indexing
        busy = b''
        for sid in range(1, 33, 2):
            busy += frame(0x01, 0x04, sid, b'\x82\x86\x84\x01' + hstr('busy.example'))
        c(0x18, busy)

        # :authority and :path as literals with incremental indexing
        c(0x18, frame(0x01, 0x05, 33, b'\x82\x86\x41' + hstr('hidden.example') + b'\x44' + hstr('/hidden')))

        c(0x18, b''.join(frame(0x03, 0, sid, struct.pack('>I', 8)) for sid in range(1, 33, 2)))

        c(0x18, frame(0x01, 0x05, 35, b'\x82\x86\xbf\xbe'))
        s(0x18, frame(0x01, 0x05, 35, b'\x88'))


    def split_end_stream(c, s):
        body = b'<html>' + b'x' * 188 + b'</html>'
        for i in range(17):
            sid = 2 * i + 1
            c(0x18, frame(0x01, 0x05, sid, b'\x82\x86\x84\x01' + hstr('s%d.example' % i)))
            resp = frame(0x01, 0x04, sid, b'\x88') + frame(0x00, 0x01, sid, body)
            s(0x18, resp[:-100])
            s(0x18, resp[-100:])


    out = session('10.9.22.1', '10.9.22.2', 49701, TS_START, no_slot)
    out += session('10.9.23.1', '10.9.23.2', 49702, TS_START + 100, split_end_stream)
    return out


def _tls_hellos():
    def ext(etype, data):
        return struct.pack('>HH', etype, len(data)) + data

    def client_hello(sni, alpn=b'http/1.1', pad=0, pad_first=False):
        ciphers = [0x1301, 0x1302, 0x1303, 0xc02b, 0xc02f, 0xc02c, 0xc030, 0x009c]
        name = sni.encode()
        exts = ext(0x0015, b'\0' * pad) if pad and pad_first else b''
        exts += ext(0x0000, struct.pack('>HBH', len(name) + 3, 0, len(name)) + name)
        exts += ext(0x000a, struct.pack('>HHH', 4, 0x001d, 0x0017))
        exts += ext(0x000b, b'\x01\x00')
        exts += ext(0x000d, struct.pack('>HHH', 4, 0x0403, 0x0804))
        exts += ext(0x0010, struct.pack('>HB', len(alpn) + 1, len(alpn)) + alpn)
        exts += ext(0x002b, b'\x04\x03\x04\x03\x03')
        exts += ext(0x0033, struct.pack('>HHH', 36, 0x001d, 32) + bytes(range(32)))
        if pad and not pad_first:
            exts += ext(0x0015, b'\0' * pad)
        body = b'\x03\x03' + bytes(range(0x20, 0x40)) + b'\x00'
        body += struct.pack('>H', len(ciphers) * 2) + b''.join(struct.pack('>H', c) for c in ciphers)
        body += b'\x01\x00' + struct.pack('>H', len(exts)) + exts
        return b'\x01' + struct.pack('>I', len(body))[1:] + body

    def server_hello():
        exts = ext(0x002b, b'\x03\x04') + ext(0x0033, struct.pack('>HH', 0x001d, 32) + bytes(range(32, 64)))
        body = b'\x03\x03' + bytes(range(0x40, 0x60)) + b'\x00' + b'\x13\x01' + b'\x00'
        body += struct.pack('>H', len(exts)) + exts
        return b'\x02' + struct.pack('>I', len(body))[1:] + body

    return client_hello, server_hello


def sec_tls_hello_reassembly():
    # Append TLS Client Hello reassembly regression sessions to arkime_synthetic.pcap.
    #
    # Session 10.9.24.1:49801 -> 10.9.24.2:443 (Ethernet linktype):
    #   Client Hello handshake split across two TLS records in two TCP segments,
    #   the SNI (split-records.example) is only in the second record.
    #
    # Session 10.9.25.1:49802 -> 10.9.25.2:443 (Ethernet linktype):
    #   First client TCP segment is only 3 bytes of the TLS record header,
    #   SNI short-segment.example.
    #
    # Session 10.9.46.1:49803 -> 10.9.46.2:443 (Ethernet linktype):
    #   Client Hello longer than a 16384 byte record, so a full record plus a
    #   2000+ byte second record, sent in 1460 byte TCP segments. Padding comes
    #   first so the SNI (big-hello.example) is only in the second record.

    TS_START = 1700021300.0

    CLI_MAC = bytes.fromhex('02aa00001801')
    SRV_MAC = bytes.fromhex('02aa00001802')

    client_hello, server_hello = _tls_hellos()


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


    def record(hs):
        return b'\x16\x03\x01' + struct.pack('>H', len(hs)) + hs


    def session(cli_ip, srv_ip, cli_port, ts, client_segments):
        pkts = []
        cseq, sseq = 0x5000, 0x6000
        pkts.append(eth_ip_tcp(cli_ip, srv_ip, CLI_MAC, SRV_MAC, cli_port, 443, cseq, 0, 0x02)); cseq += 1
        pkts.append(eth_ip_tcp(srv_ip, cli_ip, SRV_MAC, CLI_MAC, 443, cli_port, sseq, cseq, 0x12)); sseq += 1
        pkts.append(eth_ip_tcp(cli_ip, srv_ip, CLI_MAC, SRV_MAC, cli_port, 443, cseq, sseq, 0x10))
        for seg in client_segments:
            pkts.append(eth_ip_tcp(cli_ip, srv_ip, CLI_MAC, SRV_MAC, cli_port, 443, cseq, sseq, 0x18, seg)); cseq += len(seg)
        shello = record(server_hello())
        pkts.append(eth_ip_tcp(srv_ip, cli_ip, SRV_MAC, CLI_MAC, 443, cli_port, sseq, cseq, 0x18, shello)); sseq += len(shello)
        pkts.append(eth_ip_tcp(cli_ip, srv_ip, CLI_MAC, SRV_MAC, cli_port, 443, cseq, sseq, 0x11)); cseq += 1
        pkts.append(eth_ip_tcp(srv_ip, cli_ip, SRV_MAC, CLI_MAC, 443, cli_port, sseq, cseq, 0x11)); sseq += 1
        pkts.append(eth_ip_tcp(cli_ip, srv_ip, CLI_MAC, SRV_MAC, cli_port, 443, cseq, sseq, 0x10))

        out = b''
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05
        return out


    hs = client_hello('split-records.example')
    out = session('10.9.24.1', '10.9.24.2', 49801, TS_START, [record(hs[:60]), record(hs[60:])])
    rec = record(client_hello('short-segment.example'))
    out += session('10.9.25.1', '10.9.25.2', 49802, TS_START + 100, [rec[:3], rec[3:]])
    hs = client_hello('big-hello.example', pad=18500, pad_first=True)
    big = record(hs[:16384]) + record(hs[16384:])
    out += session('10.9.46.1', '10.9.46.2', 49803, TS_START + 200, [big[i:i + 1460] for i in range(0, len(big), 1460)])
    return out


def _quic_initial(dcid, pn, frames, bad_tag=False, v2=False):
    # QUIC v1 (or v2) client Initial with a 1 byte packet number, padded to a 1200 byte datagram
    import hashlib
    import hmac
    from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
    from cryptography.hazmat.primitives.ciphers.aead import AESGCM

    def hkdf_expand_label(secret, label, length):
        full = b'tls13 ' + label
        info = struct.pack('>HB', length, len(full)) + full + b'\x00'
        return hmac.new(secret, info + b'\x01', hashlib.sha256).digest()[:length]

    if v2:
        salt = bytes.fromhex('0dede3def700a6db819381be6e269dcbf9bd2ed9')
        version, first, prefix = 0x6b3343cf, 0xd0, b'quicv2 '
    else:
        salt = bytes.fromhex('38762cf7f55934b34d179ae6a4c80cadccbb7f0a')
        version, first, prefix = 1, 0xc0, b'quic '
    secret = hkdf_expand_label(hmac.new(salt, dcid, hashlib.sha256).digest(), b'client in', 32)
    key = hkdf_expand_label(secret, prefix + b'key', 16)
    iv = hkdf_expand_label(secret, prefix + b'iv', 12)
    hp = hkdf_expand_label(secret, prefix + b'hp', 16)

    hdr_len = 1 + 4 + 1 + len(dcid) + 1 + 1 + 2 + 1
    plain = frames + b'\0' * (1200 - hdr_len - 16 - len(frames))
    hdr = bytes([first]) + struct.pack('>I', version) + bytes([len(dcid)]) + dcid + b'\x00\x00'
    hdr += struct.pack('>H', 0x4000 | (1 + len(plain) + 16)) + bytes([pn])

    ct = AESGCM(key).encrypt(iv[:-1] + bytes([iv[-1] ^ pn]), plain, hdr)
    if bad_tag:
        ct = ct[:-1] + bytes([ct[-1] ^ 0xff])

    enc = Cipher(algorithms.AES(hp), modes.ECB()).encryptor()
    mask = enc.update(ct[3:19]) + enc.finalize()
    hdr = bytes([hdr[0] ^ (mask[0] & 0x0f)]) + hdr[1:-1] + bytes([hdr[-1] ^ mask[1]])
    return hdr + ct


def _quic_crypto(offset, data):
    return b'\x06' + struct.pack('>HH', 0x4000 | offset, 0x4000 | len(data)) + data


def _quic_session(cli_ip, srv_ip, cli_port, ts, dcid, client_datagrams, rest=None, srv=None):
    # Client Initials, with a server long header packet (srv if set) after the
    # first, then any rest ('c' or 's', datagram) in order
    cli_mac = bytes.fromhex('02aa00001a01')
    srv_mac = bytes.fromhex('02aa00001a02')

    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff

    def eth_ip_udp(src, dst, smac, dmac, sport, dport, payload=b''):
        udplen = 8 + len(payload)
        iplen = 20 + udplen
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 1, 0, 64, 17, 0,
                         bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        udp = struct.pack('>HHHH', sport, dport, udplen, 0)
        pseudo = ip[12:20] + struct.pack('>BBH', 0, 17, udplen)
        ck = csum(pseudo + udp + payload)
        udp = udp[:6] + struct.pack('>H', ck if ck else 0xffff)
        return dmac + smac + b'\x08\x00' + ip + udp + payload

    if srv is None:
        srv = b'\xc0' + struct.pack('>I', 1) + b'\x00\x08' + dcid + bytes(1200 - 14)
    pkts = [eth_ip_udp(cli_ip, srv_ip, cli_mac, srv_mac, cli_port, 443, client_datagrams[0]),
            eth_ip_udp(srv_ip, cli_ip, srv_mac, cli_mac, 443, cli_port, srv)]
    for d in client_datagrams[1:]:
        pkts.append(eth_ip_udp(cli_ip, srv_ip, cli_mac, srv_mac, cli_port, 443, d))
    for side, d in rest or []:
        if side == 'c':
            pkts.append(eth_ip_udp(cli_ip, srv_ip, cli_mac, srv_mac, cli_port, 443, d))
        else:
            pkts.append(eth_ip_udp(srv_ip, cli_ip, srv_mac, cli_mac, 443, cli_port, d))

    out = b''
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05
    return out


def sec_quic_duplicate_crypto():
    # Append a QUIC v1 CRYPTO overlap regression session to arkime_synthetic.pcap.
    #
    # Session 10.9.26.1:52101 -> 10.9.26.2:443 UDP (Ethernet linktype):
    #   Client Hello (SNI quic-dup.example) sent in two Initial packets, the
    #   second resends the first 400 bytes of CRYPTO data before the rest.
    #   Needs the python cryptography package to build the Initial packets.

    client_hello, _ = _tls_hellos()
    dcid = bytes.fromhex('8394c8f03e515708')
    hs = client_hello('quic-dup.example', alpn=b'h3', pad=500)
    return _quic_session('10.9.26.1', '10.9.26.2', 52101, 1700021500.0, dcid, [
        _quic_initial(dcid, 0, _quic_crypto(0, hs[:400])),
        _quic_initial(dcid, 1, _quic_crypto(0, hs[:400]) + _quic_crypto(400, hs[400:])),
    ])


def sec_quic_1rtt():
    # Append a QUIC v1 session that finishes its handshake to arkime_synthetic.pcap.
    #
    # Session 10.9.58.1:52104 -> 10.9.58.2:443 UDP (Ethernet linktype):
    #   Client Initial with the Client Hello (SNI quic-1rtt.example), the
    #   server's long header reply, a server short header (1-RTT) packet, the
    #   client's Handshake packet, then short header packets both ways. Expect
    #   encrypted=quic once both sides have sent a short header packet.
    #   Needs the python cryptography package to build the Initial packet.

    client_hello, _ = _tls_hellos()
    dcid = bytes.fromhex('5b2f0e6a91c4d738')
    scid = bytes.fromhex('a1b2c3d4e5f60718')
    hs = client_hello('quic-1rtt.example', alpn=b'h3', pad=500)

    def fill(n, seed):
        return bytes((seed * 31 + i * 7) & 0xff for i in range(n))

    def short(to_dcid, seed, n):
        # Short header: fixed bit set, protected packet number and payload
        return bytes([0x40 | (seed & 3)]) + to_dcid + fill(n, seed)

    # Server Initial, protected with keys the pcap doesn't have
    payload = fill(1160, 5)
    srv = (b'\xc1' + struct.pack('>I', 1) + b'\x08' + scid + b'\x08' + dcid + b'\x00' +
           struct.pack('>H', 0x4000 | len(payload)) + payload)

    # Client Handshake packet (type 2) carrying its Finished
    handshake = (b'\xe0' + struct.pack('>I', 1) + b'\x08' + scid + b'\x08' + dcid +
                 struct.pack('>H', 0x4000 | 80) + fill(80, 9))

    return _quic_session('10.9.58.1', '10.9.58.2', 52104, 1700023700.0, dcid,
                         [_quic_initial(dcid, 0, _quic_crypto(0, hs))], [
                             ('s', short(dcid, 1, 200)),     # server 0.5-RTT data
                             ('c', handshake),
                             ('c', short(scid, 2, 40)),      # client 1-RTT, now encrypted
                             ('s', short(dcid, 3, 60)),
                             ('c', short(scid, 4, 70)),
                         ], srv)


def sec_quic_ja4l():
    # Append QUIC JA4L/JA4LS sessions to arkime_synthetic.pcap, the ja4plus plugin
    # times A the first client Initial, B the first server Initial, C the first
    # server Handshake and emits both at D, the first client Handshake.
    #
    # Session 10.9.81.1:52105 -> 10.9.81.2:443 UDP, QUIC v1, client ttl 128, server ttl 57:
    #   0us client Initial (SNI quic-ja4l.example), 10000us one server datagram
    #   with an Initial and a Handshake coalesced, 10500us a second server
    #   Handshake, 12000us a second client Initial (an ack), 14000us one client
    #   datagram with its Handshake and a short header packet coalesced, then
    #   short header packets both ways. Coalesced packets share a destination
    #   connection id, wireshark ignores the rest of the datagram otherwise.
    #   Expect ja4ls 5000_57_quic and ja4l 2000_128_quic.
    #
    # Session [2001:db8:9:82::1]:52106 -> [2001:db8:9:82::2]:443 UDP, QUIC v2,
    # client hop limit 64, server hop limit 50:
    #   0us client Initial (SNI quic-ja4l-v2.example), 30000us server Initial,
    #   31000us server Handshake, 31600us client Handshake.
    #   Expect ja4ls 15000_50_quic and ja4l 300_64_quic.
    #   Needs the python cryptography package to build the client Initials.

    client_hello, _ = _tls_hellos()

    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff

    def udp(src, dst, sport, dport, payload, ttl):
        udplen = 8 + len(payload)
        hdr = struct.pack('>HHHH', sport, dport, udplen, 0)
        if ':' in src:
            s6, d6 = socket.inet_pton(socket.AF_INET6, src), socket.inet_pton(socket.AF_INET6, dst)
            ck = csum(s6 + d6 + struct.pack('>IxxxB', udplen, 17) + hdr + payload)
            hdr = hdr[:6] + struct.pack('>H', ck if ck else 0xffff)
            ip = struct.pack('>IHBB', 0x60000000, udplen, 17, ttl) + s6 + d6
            return bytes.fromhex('02aa00005202') + bytes.fromhex('02aa00005201') + b'\x86\xdd' + ip + hdr + payload
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + udplen, 1, 0, ttl, 17, 0,
                         socket.inet_aton(src), socket.inet_aton(dst))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        ck = csum(ip[12:20] + struct.pack('>BBH', 0, 17, udplen) + hdr + payload)
        hdr = hdr[:6] + struct.pack('>H', ck if ck else 0xffff)
        return bytes.fromhex('02aa00005102') + bytes.fromhex('02aa00005101') + b'\x08\x00' + ip + hdr + payload

    def fill(n, seed):
        return bytes((seed * 31 + i * 7) & 0xff for i in range(n))

    def long_pkt(first, version, dcid, scid, n, seed):
        # Long header with protected packet number and payload, only Initial
        # (0xc0 v1, 0xd0 v2) carries a token length
        token = b'\x00' if first in (0xc0, 0xd0) else b''
        return (bytes([first | (seed & 3)]) + struct.pack('>I', version) + bytes([len(dcid)]) + dcid +
                bytes([len(scid)]) + scid + token + struct.pack('>H', 0x4000 | n) + fill(n, seed))

    def short(dcid, seed, n):
        return bytes([0x40 | (seed & 3)]) + dcid + fill(n, seed)

    def records(base, pkts):
        out = b''
        for usec, p in pkts:
            sec, usec = base + usec // 1000000, usec % 1000000
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        return out

    # QUIC v1
    cli, srv, cport = '10.9.81.1', '10.9.81.2', 52105
    dcid = bytes.fromhex('7c1f4e2a9b3d5068')
    scid = bytes.fromhex('b1c2d3e4f5061728')
    c = lambda p: udp(cli, srv, cport, 443, p, 128)
    s = lambda p: udp(srv, cli, 443, cport, p, 57)
    hs = client_hello('quic-ja4l.example', alpn=b'h3', pad=500)
    ack = b'\x02\x00\x00\x00\x00'
    out = records(1700024000, [
        (0, c(_quic_initial(dcid, 0, _quic_crypto(0, hs)))),
        (10000, s(long_pkt(0xc0, 1, b'', scid, 120, 1) + long_pkt(0xe0, 1, b'', scid, 900, 2))),
        (10500, s(long_pkt(0xe0, 1, b'', scid, 600, 3))),
        (12000, c(_quic_initial(dcid, 1, ack))),
        (14000, c(long_pkt(0xe0, 1, scid, b'', 80, 4) + short(scid, 11, 30))),
        (15000, c(short(scid, 5, 40))),
        (16000, s(short(b'', 6, 60))),
    ])

    # QUIC v2 over IPv6
    cli, srv, cport = '2001:db8:9:82::1', '2001:db8:9:82::2', 52106
    dcid = bytes.fromhex('2d4b6f8a1c3e5079')
    scid = bytes.fromhex('c8d9eafb0c1d2e3f')
    c = lambda p: udp(cli, srv, cport, 443, p, 64)
    s = lambda p: udp(srv, cli, 443, cport, p, 50)
    hs = client_hello('quic-ja4l-v2.example', alpn=b'h3', pad=500)
    v2 = 0x6b3343cf
    out += records(1700024010, [
        (0, c(_quic_initial(dcid, 0, _quic_crypto(0, hs), v2=True))),
        (30000, s(long_pkt(0xd0, v2, b'', scid, 120, 7))),
        (31000, s(long_pkt(0xf0, v2, b'', scid, 900, 8))),
        (31600, c(long_pkt(0xf0, v2, scid, b'', 80, 9))),
        (32500, c(short(scid, 10, 40))),
    ])
    return out


def sec_udp_tunnel_port_fallback():
    # Append UDP tunnel port fallback regression sessions to arkime_synthetic.pcap.
    #
    # Session 10.9.30.1:40001 -> 10.9.30.2:4789 UDP (Ethernet linktype):
    #   VXLAN header whose inner frame has a bad IPv4 header, so decap fails
    #   and the packets must still be a UDP session.
    #
    # Session 10.9.31.1:40002 -> 10.9.31.2:6081 UDP (Ethernet linktype):
    #   Geneve header (ethernet protocol) with a truncated inner frame.

    TS_START = 1700021800.0

    CLI_MAC = bytes.fromhex('02aa00001e01')
    SRV_MAC = bytes.fromhex('02aa00001e02')


    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff


    def eth_ip_udp(src, dst, smac, dmac, sport, dport, payload=b''):
        udplen = 8 + len(payload)
        iplen = 20 + udplen
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 1, 0, 64, 17, 0,
                         bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        udp = struct.pack('>HHHH', sport, dport, udplen, 0)
        pseudo = ip[12:20] + struct.pack('>BBH', 0, 17, udplen)
        ck = csum(pseudo + udp + payload)
        udp = udp[:6] + struct.pack('>H', ck if ck else 0xffff)
        return dmac + smac + b'\x08\x00' + ip + udp + payload


    def build():
        inner_eth = bytes.fromhex('02bb000000010200bb000002') + b'\x08\x00'
        vxlan = b'\x08\x00\x00\x00\x00\x00\x2a\x00' + inner_eth + b'\x15' + bytes(39)
        geneve = b'\x00\x00\x65\x58\x00\x00\x2b\x00' + b'\x02\xbb\x00\x00'
        reply = b'tunnel-port-reply'
        pkts = [
            eth_ip_udp('10.9.30.1', '10.9.30.2', CLI_MAC, SRV_MAC, 40001, 4789, vxlan),
            eth_ip_udp('10.9.30.2', '10.9.30.1', SRV_MAC, CLI_MAC, 4789, 40001, reply),
            eth_ip_udp('10.9.31.1', '10.9.31.2', CLI_MAC, SRV_MAC, 40002, 6081, geneve),
            eth_ip_udp('10.9.31.2', '10.9.31.1', SRV_MAC, CLI_MAC, 6081, 40002, reply),
        ]

        out = b''
        ts = TS_START
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05
        return out
    return build()


def sec_http_upgrade_not_switched():
    # Append HTTP Upgrade regression sessions to arkime_synthetic.pcap.
    #
    # Session 10.9.32.1:49951 -> 10.9.32.2:80 (Ethernet linktype):
    #   POST with "Upgrade: websocket" and a body, answered with a 200 that
    #   carries "Upgrade: h2,h2c" and a body that looks like a request. Neither
    #   body may be parsed as a message, and a second GET /after-upgrade must
    #   still be recorded.
    #
    # Session 10.9.33.1:49952 -> 10.9.33.2:80 (Ethernet linktype):
    #   200 response with "Upgrade: h2c" but no 101, so the following
    #   GET /after-h2c must still be parsed as http.

    TS_START = 1700021900.0

    CLI_MAC = bytes.fromhex('02aa00001f01')
    SRV_MAC = bytes.fromhex('02aa00001f02')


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


    def session(cli_ip, srv_ip, cli_port, ts, exchanges):
        pkts = []
        cseq, sseq = 0x7000, 0x8000
        pkts.append(eth_ip_tcp(cli_ip, srv_ip, CLI_MAC, SRV_MAC, cli_port, 80, cseq, 0, 0x02)); cseq += 1
        pkts.append(eth_ip_tcp(srv_ip, cli_ip, SRV_MAC, CLI_MAC, 80, cli_port, sseq, cseq, 0x12)); sseq += 1
        pkts.append(eth_ip_tcp(cli_ip, srv_ip, CLI_MAC, SRV_MAC, cli_port, 80, cseq, sseq, 0x10))
        for req, resp in exchanges:
            pkts.append(eth_ip_tcp(cli_ip, srv_ip, CLI_MAC, SRV_MAC, cli_port, 80, cseq, sseq, 0x18, req)); cseq += len(req)
            pkts.append(eth_ip_tcp(srv_ip, cli_ip, SRV_MAC, CLI_MAC, 80, cli_port, sseq, cseq, 0x18, resp)); sseq += len(resp)
        pkts.append(eth_ip_tcp(cli_ip, srv_ip, CLI_MAC, SRV_MAC, cli_port, 80, cseq, sseq, 0x11)); cseq += 1
        pkts.append(eth_ip_tcp(srv_ip, cli_ip, SRV_MAC, CLI_MAC, 80, cli_port, sseq, cseq, 0x11)); sseq += 1
        pkts.append(eth_ip_tcp(cli_ip, srv_ip, CLI_MAC, SRV_MAC, cli_port, 80, cseq, sseq, 0x10))

        out = b''
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05
        return out


    fake = b'GET /fake-from-body HTTP/1.1\r\nHost: injected.example\r\n\r\n'
    req1 = (b'POST /upgrade-post HTTP/1.1\r\nHost: upgrade.example\r\nUpgrade: websocket\r\n'
            b'Connection: Upgrade\r\nContent-Length: %d\r\n\r\n' % len(fake)) + fake
    resp1 = (b'HTTP/1.1 200 OK\r\nUpgrade: h2,h2c\r\nConnection: Upgrade\r\nContent-Length: %d\r\n\r\n' % len(fake)) + fake
    req2 = b'GET /after-upgrade HTTP/1.1\r\nHost: upgrade.example\r\n\r\n'
    resp2 = b'HTTP/1.1 204 No Content\r\n\r\n'
    out = session('10.9.32.1', '10.9.32.2', 49951, TS_START, [(req1, resp1), (req2, resp2)])

    req3 = b'GET / HTTP/1.1\r\nHost: h2c-offer.example\r\n\r\n'
    resp3 = b'HTTP/1.1 200 OK\r\nUpgrade: h2c\r\nConnection: Upgrade\r\nContent-Length: 2\r\n\r\nok'
    req4 = b'GET /after-h2c HTTP/1.1\r\nHost: h2c-offer.example\r\n\r\n'
    resp4 = b'HTTP/1.1 204 No Content\r\n\r\n'
    out += session('10.9.33.1', '10.9.33.2', 49952, TS_START + 100, [(req3, resp3), (req4, resp4)])
    return out


def _tcp_session(cli_ip, srv_ip, cli_port, srv_port, ts, segments):
    # 3-way handshake, then ('c'|'s', payload) segments, then FIN close
    cli_mac = bytes.fromhex('02aa00002301')
    srv_mac = bytes.fromhex('02aa00002302')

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

    pkts = []
    cseq, sseq = 0x9000, 0xa000

    def c(flags, payload=b''):
        pkts.append(eth_ip_tcp(cli_ip, srv_ip, cli_mac, srv_mac, cli_port, srv_port, cseq, sseq, flags, payload))

    def s(flags, payload=b''):
        pkts.append(eth_ip_tcp(srv_ip, cli_ip, srv_mac, cli_mac, srv_port, cli_port, sseq, cseq, flags, payload))

    pkts.append(eth_ip_tcp(cli_ip, srv_ip, cli_mac, srv_mac, cli_port, srv_port, cseq, 0, 0x02))
    cseq += 1
    s(0x12)
    sseq += 1
    c(0x10)
    for side, payload in segments:
        if side == 'c':
            c(0x18, payload)
            cseq += len(payload)
        else:
            s(0x18, payload)
            sseq += len(payload)
    c(0x11)
    cseq += 1
    s(0x11)
    sseq += 1
    c(0x10)

    out = b''
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05
    return out


def sec_http_connect_407():
    # Append an HTTP CONNECT proxy auth regression session to arkime_synthetic.pcap.
    #
    # Session 10.9.35.1:49970 -> 10.9.35.2:3128 (Ethernet linktype):
    #   CONNECT answered with 407, the client retries with Proxy-Authorization
    #   (user proxyuser), gets a 200 and then sends a TLS Client Hello
    #   (SNI connect-tunnel.example). Expect both CONNECTs, the proxy user,
    #   and tls in the same session.
    client_hello, server_hello = _tls_hellos()

    def record(hs):
        return b'\x16\x03\x01' + struct.pack('>H', len(hs)) + hs

    return _tcp_session('10.9.35.1', '10.9.35.2', 49970, 3128, 1700022000.0, [
        ('c', b'CONNECT connect-tunnel.example:443 HTTP/1.1\r\nHost: connect-tunnel.example:443\r\n\r\n'),
        ('s', b'HTTP/1.1 407 Proxy Authentication Required\r\nContent-Length: 0\r\n\r\n'),
        ('c', b'CONNECT connect-tunnel.example:443 HTTP/1.1\r\nHost: connect-tunnel.example:443\r\n'
              b'Proxy-Authorization: Basic cHJveHl1c2VyOnNlY3JldA==\r\n\r\n'),
        ('s', b'HTTP/1.1 200 Connection established\r\n\r\n'),
        ('c', record(client_hello('connect-tunnel.example'))),
        ('s', record(server_hello())),
    ])


def sec_smtp_bdat_dot_header():
    # Append an SMTP BDAT regression session to arkime_synthetic.pcap.
    #
    # Session 10.9.36.1:49971 -> 10.9.36.2:25 (Ethernet linktype):
    #   BDAT LAST chunk whose header section contains a lone "." line followed
    #   by MAIL FROM/RCPT TO lines. Only bdat-sender@example.com and
    #   bdat-rcpt@example.com may be recorded, not the injected addresses.
    chunk = (b'Subject: bdat dot test\r\n.\r\n'
             b'MAIL FROM:<injected-from@evil.example>\r\n'
             b'RCPT TO:<injected-to@evil.example>\r\n'
             b'\r\nbody line\r\n')
    return _tcp_session('10.9.36.1', '10.9.36.2', 49971, 25, 1700022100.0, [
        ('s', b'220 mail.example ESMTP\r\n'),
        ('c', b'EHLO client.example\r\n'),
        ('s', b'250-mail.example\r\n250 CHUNKING\r\n'),
        ('c', b'MAIL FROM:<bdat-sender@example.com>\r\n'),
        ('s', b'250 2.1.0 Ok\r\n'),
        ('c', b'RCPT TO:<bdat-rcpt@example.com>\r\n'),
        ('s', b'250 2.1.5 Ok\r\n'),
        ('c', b'BDAT %d LAST\r\n' % len(chunk) + chunk),
        ('s', b'250 2.0.0 Ok\r\n'),
        ('c', b'QUIT\r\n'),
        ('s', b'221 2.0.0 Bye\r\n'),
    ])


def sec_stun_tcp_channeldata():
    # Append a TURN over TCP ChannelData regression session to arkime_synthetic.pcap.
    #
    # Session 10.9.37.1:49972 -> 10.9.37.2:3478 (Ethernet linktype):
    #   Allocate request/response, then a padded ChannelData message followed by
    #   a Binding request with SOFTWARE after-channeldata, which must be recorded.
    def stun(mtype, txid, software):
        sw = software.encode()
        attr = struct.pack('>HH', 0x8022, len(sw)) + sw + b'\0' * (-len(sw) % 4)
        return struct.pack('>HHI', mtype, len(attr), 0x2112a442) + txid + attr

    data = b'relayed-application-data-bytes'
    channel = struct.pack('>HH', 0x4000, len(data)) + data + b'\0' * (-len(data) % 4)
    return _tcp_session('10.9.37.1', '10.9.37.2', 49972, 3478, 1700022200.0, [
        ('c', stun(0x0003, b'\x01' * 12, 'turn-client')),
        ('s', stun(0x0103, b'\x01' * 12, 'turn-server')),
        ('c', channel + stun(0x0001, b'\x02' * 12, 'after-channeldata')),
        ('s', stun(0x0101, b'\x02' * 12, 'turn-server')),
    ])


def sec_sip_tcp_crlf_hcolon():
    # Append a SIP over TCP keepalive / header whitespace regression session to arkime_synthetic.pcap.
    #
    # Session 10.9.38.1:49973 -> 10.9.38.2:5060 (Ethernet linktype):
    #   REGISTER preceded by a CRLF keepalive, using "Name : value" headers
    #   including "Content-Length :" with a body that looks like a SIP request.
    #   Expect user crlfuser and call-id crlf-call@10.9.38.1, not body-injected.
    body = b'INVITE sip:body-injected@example.com SIP/2.0\r\n\r\n'
    req = (b'\r\nREGISTER sip:example.com SIP/2.0\r\n'
           b'Via : SIP/2.0/TCP 10.9.38.1:49973;branch=z9hG4bKcrlf\r\n'
           b'From : <sip:crlfuser@example.com>;tag=1\r\n'
           b'To : <sip:crlfuser@example.com>\r\n'
           b'Call-ID : crlf-call@10.9.38.1\r\n'
           b'CSeq: 1 REGISTER\r\n'
           b'Content-Length : %d\r\n\r\n' % len(body)) + body
    resp = (b'\r\nSIP/2.0 200 OK\r\n'
            b'Via: SIP/2.0/TCP 10.9.38.1:49973;branch=z9hG4bKcrlf\r\n'
            b'Call-ID: crlf-call@10.9.38.1\r\n'
            b'CSeq: 1 REGISTER\r\n'
            b'Content-Length: 0\r\n\r\n')
    return _tcp_session('10.9.38.1', '10.9.38.2', 49973, 5060, 1700022300.0, [
        ('c', req),
        ('s', resp),
    ])


def sec_quic_bad_tag():
    # Append a QUIC v1 Initial AEAD tag regression session to arkime_synthetic.pcap.
    #
    # Session 10.9.39.1:52102 -> 10.9.39.2:443 UDP (Ethernet linktype):
    #   First Initial has a Client Hello for quic-decoy.example but a bad AEAD
    #   tag, the second is valid with quic-real.example. Expect only the real SNI.
    client_hello, _ = _tls_hellos()
    dcid = bytes.fromhex('5a5b5c5d5e5f6061')
    decoy = client_hello('quic-decoy.example', alpn=b'h3')
    real = client_hello('quic-real.example', alpn=b'h3')
    return _quic_session('10.9.39.1', '10.9.39.2', 52102, 1700022400.0, dcid, [
        _quic_initial(dcid, 0, _quic_crypto(0, decoy), bad_tag=True),
        _quic_initial(dcid, 1, _quic_crypto(0, real)),
    ])


def sec_http_auth_challenge():
    # Append an HTTP auth challenge regression session to arkime_synthetic.pcap.
    #
    # Session 10.9.40.1:49974 -> 10.9.40.2:80 (Ethernet linktype):
    #   401 with WWW-Authenticate: Basic realm="arkime-test", a retry with
    #   Authorization for authuser, then a response whose WWW-Authenticate
    #   carries base64 for planted:x. Expect http.user authuser only.
    return _tcp_session('10.9.40.1', '10.9.40.2', 49974, 80, 1700022500.0, [
        ('c', b'GET /private HTTP/1.1\r\nHost: auth.example\r\n\r\n'),
        ('s', b'HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Basic realm="arkime-test"\r\nContent-Length: 0\r\n\r\n'),
        ('c', b'GET /private HTTP/1.1\r\nHost: auth.example\r\nAuthorization: Basic YXV0aHVzZXI6cGFzcw==\r\n\r\n'),
        ('s', b'HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n'),
        ('c', b'GET /again HTTP/1.1\r\nHost: auth.example\r\n\r\n'),
        ('s', b'HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Basic cGxhbnRlZDp4\r\nContent-Length: 0\r\n\r\n'),
    ])


def sec_ftp_helo_late():
    # Append an FTP late HELO regression session to arkime_synthetic.pcap.
    #
    # Session 10.9.41.1:49975 -> 10.9.41.2:21 (Ethernet linktype):
    #   USER/PASS/RETR, then a HELO after FTP commands, then STOR. Expect ftp
    #   to stay with filenames secret.zip and after-helo.txt.
    return _tcp_session('10.9.41.1', '10.9.41.2', 49975, 21, 1700022600.0, [
        ('s', b'220 ftp.example FTP server ready\r\n'),
        ('c', b'USER ftpuser\r\n'),
        ('s', b'331 Password required\r\n'),
        ('c', b'PASS secret\r\n'),
        ('s', b'230 Logged in\r\n'),
        ('c', b'RETR secret.zip\r\n'),
        ('s', b'226 Transfer complete\r\n'),
        ('c', b'HELO cover.example\r\n'),
        ('s', b'500 Unknown command\r\n'),
        ('c', b'STOR after-helo.txt\r\n'),
        ('s', b'226 Transfer complete\r\n'),
    ])


def sec_http_connect_variants():
    # Append HTTP CONNECT regression sessions to arkime_synthetic.pcap.
    #
    # Session 10.9.42.1:49976 -> 10.9.42.2:3128 (Ethernet linktype):
    #   Client sends its TLS Client Hello before the proxy's 200 arrives.
    #   Expect tls with SNI connect-early.example.
    #
    # Session 10.9.43.1:49977 -> 10.9.43.2:3128 (Ethernet linktype):
    #   CONNECT and a TLS Client Hello, the proxy reply is never seen.
    #   Expect tls with SNI connect-noreply.example.
    #
    # Session 10.9.44.1:49978 -> 10.9.44.2:3128 (Ethernet linktype):
    #   CONNECT refused with 403, then a plain proxied GET on the same
    #   connection. Expect http.uri plain.example/after-403 and no tls.
    #
    # Session 10.9.45.1:49979 -> 10.9.45.2:3128 (Ethernet linktype):
    #   CONNECT 200 followed by an SSH exchange in the tunnel. Expect ssh.
    client_hello, server_hello = _tls_hellos()

    def record(hs):
        return b'\x16\x03\x01' + struct.pack('>H', len(hs)) + hs

    def connect(host):
        return b'CONNECT %s:443 HTTP/1.1\r\nHost: %s:443\r\n\r\n' % (host, host)

    ok = b'HTTP/1.1 200 Connection established\r\n\r\n'

    out = _tcp_session('10.9.42.1', '10.9.42.2', 49976, 3128, 1700022700.0, [
        ('c', connect(b'connect-early.example')),
        ('c', record(client_hello('connect-early.example'))),
        ('s', ok),
        ('s', record(server_hello())),
    ])
    out += _tcp_session('10.9.43.1', '10.9.43.2', 49977, 3128, 1700022800.0, [
        ('c', connect(b'connect-noreply.example')),
        ('c', record(client_hello('connect-noreply.example'))),
    ])
    out += _tcp_session('10.9.44.1', '10.9.44.2', 49978, 3128, 1700022900.0, [
        ('c', connect(b'connect-refused.example')),
        ('s', b'HTTP/1.1 403 Forbidden\r\nContent-Length: 0\r\n\r\n'),
        ('c', b'GET http://plain.example/after-403 HTTP/1.1\r\nHost: plain.example\r\n\r\n'),
        ('s', b'HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok'),
    ])
    out += _tcp_session('10.9.45.1', '10.9.45.2', 49979, 3128, 1700023000.0, [
        ('c', b'CONNECT ssh.example:22 HTTP/1.1\r\nHost: ssh.example:22\r\n\r\n'),
        ('s', ok),
        ('c', b'SSH-2.0-OpenSSH_9.6\r\n'),
        ('s', b'SSH-2.0-OpenSSH_9.3\r\n'),
    ])
    return out


def sec_http_101_leftover():
    # Append HTTP 101 upgrade regression sessions to arkime_synthetic.pcap.
    #
    # Session 10.9.47.1:49980 -> 10.9.47.2:80 (Ethernet linktype):
    #   h2c upgrade. The 101 segment also carries the server's SETTINGS and a
    #   HEADERS :status 204 for stream 1, then the client sends its preface and
    #   a request for h2c-after.example/after-h2c-upgrade on stream 3 answered 200.
    #   Expect http2, status codes 101, 200 and 204, and the http.uri.
    #
    # Session 10.9.48.1:49981 -> 10.9.48.2:80 (Ethernet linktype):
    #   websocket upgrade. The 101 segment also carries a server text frame,
    #   then the client sends a masked text frame. Expect websocket frameCnt 2
    #   and both text samples.
    def frame(ftype, flags, streamid, body=b''):
        return struct.pack('>BHBBI', len(body) >> 16, len(body) & 0xffff, ftype, flags, streamid) + body

    def hstr(value):
        return bytes([len(value)]) + value.encode()

    preface = b'PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n'
    req = (b'GET / HTTP/1.1\r\nHost: h2c-after.example\r\nConnection: Upgrade, HTTP2-Settings\r\n'
           b'Upgrade: h2c\r\nHTTP2-Settings: AAMAAABkAAQCAAAAAAIAAAAA\r\n\r\n')
    resp = (b'HTTP/1.1 101 Switching Protocols\r\nConnection: Upgrade\r\nUpgrade: h2c\r\n\r\n'
            + frame(0x04, 0, 0) + frame(0x01, 0x05, 1, b'\x89'))
    out = _tcp_session('10.9.47.1', '10.9.47.2', 49980, 80, 1700023100.0, [
        ('c', req),
        ('s', resp),
        ('c', preface + frame(0x04, 0, 0) + frame(0x01, 0x05, 3, b'\x82\x86\x41' + hstr('h2c-after.example') + b'\x44' + hstr('/after-h2c-upgrade'))),
        ('s', frame(0x01, 0x05, 3, b'\x88')),
    ])

    def ws_frame(text, mask=None):
        payload = text.encode()
        hdr = b'\x81' + bytes([len(payload) | (0x80 if mask else 0)])
        if mask:
            payload = bytes(b ^ mask[i % 4] for i, b in enumerate(payload))
            return hdr + mask + payload
        return hdr + payload

    wsreq = (b'GET /chat HTTP/1.1\r\nHost: ws-after.example\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n'
             b'Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n')
    wsresp = (b'HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n'
              b'Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\n\r\n') + ws_frame('server first frame')
    out += _tcp_session('10.9.48.1', '10.9.48.2', 49981, 80, 1700023200.0, [
        ('c', wsreq),
        ('s', wsresp),
        ('c', ws_frame('client reply frame', mask=b'\x12\x34\x56\x78')),
    ])
    return out


def sec_http2_path_upgrade_hook():
    # Append an HTTP/2 :path upgrade hook regression session to arkime_synthetic.pcap.
    #
    # Session 10.9.52.1:49981 -> 10.9.52.2:179 (Ethernet linktype):
    #   h2c client whose server side speaks BGP, so the bgp parser is registered
    #   without parser state. The client requests :path websocket and :path http2,
    #   which match the http upgrade hook names, then the server sends KEEPALIVE
    #   and UPDATE. Expect bgp.type OPEN, KEEPALIVE and UPDATE.
    def frame(ftype, flags, streamid, body=b''):
        return struct.pack('>BHBBI', len(body) >> 16, len(body) & 0xffff, ftype, flags, streamid) + body

    def hstr(value):
        return bytes([len(value)]) + value.encode()

    def bgp(mtype, body=b''):
        return b'\xff' * 16 + struct.pack('>HB', 19 + len(body), mtype) + body

    def get(streamid, path):
        return frame(0x01, 0x05, streamid, b'\x82\x86\x04' + hstr(path) + b'\x01' + hstr('h2hook.example'))

    bgp_open = bgp(1, bytes.fromhex('04fde800b40a09340200'))
    return _tcp_session('10.9.52.1', '10.9.52.2', 49981, 179, 1700023200.0, [
        ('c', b'PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n' + frame(0x04, 0, 0)),
        ('s', bgp_open),
        ('c', get(1, 'websocket')),
        ('c', get(3, 'http2')),
        ('s', bgp(4)),
        ('s', bgp(2, b'\x00\x00\x00\x00')),
    ])


def _eth_ip(src, dst, smac, dmac, proto, payload):
    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff

    ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + len(payload), 1, 0, 64, proto, 0,
                     bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
    ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
    return dmac + smac + b'\x08\x00' + ip + payload


def _records(pkts, ts):
    out = b''
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05
    return out


def sec_gre_undecodable():
    # Append GRE regression sessions to arkime_synthetic.pcap.
    #
    # 10.9.53.1 <-> 10.9.53.2: GRE keepalives (protocol type 0) both ways.
    # 10.9.54.1 <-> 10.9.54.2: GRE version 2 headers, which aren't defined.
    # Neither can be decapsulated, expect an ip protocol 47 session for each.
    amac = bytes.fromhex('02aa00002501')
    bmac = bytes.fromhex('02aa00002502')
    keepalive = b'\x00\x00\x00\x00'
    v2 = b'\x00\x02\x08\x00' + bytes(20)
    pkts = [
        _eth_ip('10.9.53.1', '10.9.53.2', amac, bmac, 47, keepalive),
        _eth_ip('10.9.53.2', '10.9.53.1', bmac, amac, 47, keepalive),
        _eth_ip('10.9.54.1', '10.9.54.2', amac, bmac, 47, v2),
        _eth_ip('10.9.54.2', '10.9.54.1', bmac, amac, 47, v2),
    ]
    return _records(pkts, 1700023400.0)


def sec_dtls_fragmented_hello():
    # Append a DTLS fragmented Client Hello regression session to arkime_synthetic.pcap.
    #
    # Session 10.9.55.1:50001 -> 10.9.55.2:4433 UDP (Ethernet linktype):
    #   DTLS 1.2 Client Hello split into two handshake fragments in two datagrams,
    #   the SNI (dtls-frag.example) is only in the second fragment, then a Server Hello.
    #   dtls.c doesn't store the SNI, expect a JA4 with the SNI flag (dd2d...) and the
    #   ciphers and extensions from both fragments in ja4_r.
    def ext(etype, data):
        return struct.pack('>HH', etype, len(data)) + data

    name = b'dtls-frag.example'
    ciphers = [0xc02b, 0xc02f, 0xc00a, 0x009c]
    exts = ext(0x0015, bytes(120))
    exts += ext(0x0000, struct.pack('>HBH', len(name) + 3, 0, len(name)) + name)
    exts += ext(0x000a, struct.pack('>HHH', 4, 0x001d, 0x0017))
    exts += ext(0x000d, struct.pack('>HHH', 4, 0x0403, 0x0804))
    chello = b'\xfe\xfd' + bytes(range(0x20, 0x40)) + b'\x00' + b'\x00'
    chello += struct.pack('>H', len(ciphers) * 2) + b''.join(struct.pack('>H', c) for c in ciphers)
    chello += b'\x01\x00' + struct.pack('>H', len(exts)) + exts

    shello = b'\xfe\xfd' + bytes(range(0x40, 0x60)) + b'\x00' + b'\xc0\x2b' + b'\x00' + b'\x00\x00'

    def record(seq, hstype, body, offset, frag):
        hs = struct.pack('>B', hstype) + struct.pack('>I', len(body))[1:] + struct.pack('>H', 0)
        hs += struct.pack('>I', offset)[1:] + struct.pack('>I', len(frag))[1:] + frag
        return b'\x16\xfe\xfd' + struct.pack('>HHI', 0, 0, seq) + struct.pack('>H', len(hs)) + hs

    def udp(src, dst, smac, dmac, sport, dport, payload):
        return _eth_ip(src, dst, smac, dmac, 17, struct.pack('>HHHH', sport, dport, 8 + len(payload), 0) + payload)

    cmac = bytes.fromhex('02aa00002601')
    smac = bytes.fromhex('02aa00002602')
    split = 120
    pkts = [
        udp('10.9.55.1', '10.9.55.2', cmac, smac, 50001, 4433, record(0, 1, chello, 0, chello[:split])),
        udp('10.9.55.1', '10.9.55.2', cmac, smac, 50001, 4433, record(1, 1, chello, split, chello[split:])),
        udp('10.9.55.2', '10.9.55.1', smac, cmac, 4433, 50001, record(0, 2, shello, 0, shello)),
    ]
    return _records(pkts, 1700023500.0)


def sec_quic_v2():
    # Append a QUIC v2 Initial regression session to arkime_synthetic.pcap.
    #
    # Session 10.9.56.1:52103 -> 10.9.56.2:443 UDP (Ethernet linktype):
    #   QUIC v2 (RFC 9369) client Initial with SNI quic-v2.example.
    client_hello, _ = _tls_hellos()
    dcid = bytes.fromhex('0102030405060708')
    hs = client_hello('quic-v2.example', alpn=b'h3')
    return _quic_session('10.9.56.1', '10.9.56.2', 52103, 1700023600.0, dcid, [
        _quic_initial(dcid, 0, _quic_crypto(0, hs), v2=True),
    ])


def sec_sctp_bad_vtag():
    # Append an SCTP verification tag regression session to arkime_synthetic.pcap.
    #
    # Session 10.9.57.1:38101 -> 10.9.57.2:40000, IP proto 132 (SCTP):
    #   INIT/INIT-ACK set the tags, then a DATA chunk with PPID 201 and a SHUTDOWN
    #   COMPLETE both carry a wrong verification tag, then real DATA with PPID 200
    #   in both directions. Expect sctp.protoId 200 only and the sctp:bad-vtag tag.
    cli, srv = '10.9.57.1', '10.9.57.2'
    cmac = bytes.fromhex('02aa00002701')
    smac = bytes.fromhex('02aa00002702')
    CLI_TAG, SRV_TAG, BAD_TAG = 0x51510001, 0x52520002, 0xdeadbeef

    table = []
    for i in range(256):
        c = i
        for _ in range(8):
            c = (c >> 1) ^ 0x82F63B78 if c & 1 else c >> 1
        table.append(c)

    def crc32c(data):
        c = 0xFFFFFFFF
        for b in data:
            c = table[(c ^ b) & 0xFF] ^ (c >> 8)
        return c ^ 0xFFFFFFFF

    def chunk(ctype, flags, body):
        clen = 4 + len(body)
        return struct.pack('>BBH', ctype, flags, clen) + body + b'\x00' * ((4 - (clen & 3)) & 3)

    def pkt(src, dst, smacx, dmacx, sport, dport, vtag, chunks):
        sctp = struct.pack('>HHII', sport, dport, vtag, 0) + chunks
        sctp = sctp[:8] + struct.pack('<I', crc32c(sctp)) + sctp[12:]
        return _eth_ip(src, dst, smacx, dmacx, 132, sctp)

    c2s = lambda vtag, chunks: pkt(cli, srv, cmac, smac, 38101, 40000, vtag, chunks)
    s2c = lambda vtag, chunks: pkt(srv, cli, smac, cmac, 40000, 38101, vtag, chunks)
    init = lambda ctype, tag, tsn: chunk(ctype, 0, struct.pack('>IIHHI', tag, 65535, 4, 4, tsn))
    data = lambda tsn, ppid, payload: chunk(0, 0x03, struct.pack('>IHHI', tsn, 0, 0, ppid) + payload)

    pkts = [
        c2s(0, init(1, CLI_TAG, 100)),
        s2c(CLI_TAG, init(2, SRV_TAG, 200)),
        c2s(BAD_TAG, data(100, 201, b'spoofed-data')),
        s2c(BAD_TAG, chunk(14, 0, b'')),
        c2s(SRV_TAG, data(100, 200, b'real-client-data')),
        s2c(CLI_TAG, data(200, 200, b'real-server-data')),
    ]
    return _records(pkts, 1700023700.0)


def sec_http_subparser_paths():
    # Append HTTP sub-parser path regression sessions to arkime_synthetic.pcap.
    #
    # 10.9.59.1: no Host header, path /certsrv/./x/../%63ertfnsh.asp, expect http.path and adcs-web
    # 10.9.60.1: path //wsman, expect winrm
    # 10.9.61.1: absolute url http://enroll.example/certsrv/mscep/mscep.dll, expect adcs-ndes
    # 10.9.62.1: double encoded path /certsrv/%2563ertrqxt.asp, expect adcs-web
    ok = b'HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n'
    out = _tcp_session('10.9.59.1', '10.9.59.2', 50101, 80, 1700023800.0, [
        ('c', b'GET /certsrv/./x/../%63ertfnsh.asp HTTP/1.1\r\n\r\n'),
        ('s', ok),
    ])
    out += _tcp_session('10.9.60.1', '10.9.60.2', 50102, 5985, 1700023810.0, [
        ('c', b'POST //wsman HTTP/1.1\r\nHost: winrm.example\r\nContent-Length: 0\r\n\r\n'),
        ('s', ok),
    ])
    out += _tcp_session('10.9.61.1', '10.9.61.2', 50103, 80, 1700023820.0, [
        ('c', b'GET http://enroll.example/certsrv/mscep/mscep.dll HTTP/1.1\r\nHost: enroll.example\r\n\r\n'),
        ('s', ok),
    ])
    out += _tcp_session('10.9.62.1', '10.9.62.2', 50104, 80, 1700023830.0, [
        ('c', b'GET /certsrv/%2563ertrqxt.asp HTTP/1.1\r\nHost: pki.example\r\n\r\n'),
        ('s', ok),
    ])
    return out


def sec_http_connect_plain():
    # Append HTTP CONNECT with plain http in the tunnel regression sessions to arkime_synthetic.pcap.
    #
    # 10.9.63.1:50105 -> 10.9.63.2:3128: CONNECT plain.example:80 gets a 200, then GET /inside-tunnel
    #   goes through the tunnel. Expect methods CONNECT and GET and http.uri plain.example/inside-tunnel.
    # 10.9.68.1:50110 -> 10.9.68.2:3128: same with a WebDAV PROPFIND /files in the tunnel.
    #   Expect methods CONNECT and PROPFIND and http.uri dav.example/files.
    out = _tcp_session('10.9.63.1', '10.9.63.2', 50105, 3128, 1700023900.0, [
        ('c', b'CONNECT plain.example:80 HTTP/1.1\r\nHost: plain.example:80\r\n\r\n'),
        ('s', b'HTTP/1.1 200 Connection established\r\n\r\n'),
        ('c', b'GET /inside-tunnel HTTP/1.1\r\nHost: plain.example\r\n\r\n'),
        ('s', b'HTTP/1.1 200 OK\r\nContent-Length: 6\r\n\r\ninside'),
    ])
    out += _tcp_session('10.9.68.1', '10.9.68.2', 50110, 3128, 1700023910.0, [
        ('c', b'CONNECT dav.example:80 HTTP/1.1\r\nHost: dav.example:80\r\n\r\n'),
        ('s', b'HTTP/1.1 200 Connection established\r\n\r\n'),
        ('c', b'PROPFIND /files HTTP/1.1\r\nHost: dav.example\r\nDepth: 1\r\nContent-Length: 0\r\n\r\n'),
        ('s', b'HTTP/1.1 207 Multi-Status\r\nContent-Length: 0\r\n\r\n'),
    ])
    return out


def _smb2_header(cmd, flags=0, next_command=0):
    return (b'\xfeSMB' + struct.pack('<HHIHHII', 64, 0, 0, cmd, 1, flags, next_command) +
            struct.pack('<QIIQ', 1, 0, 1, 0x1000) + bytes(16))


def _smb2_create(name, last):
    # CREATE request for name, padded to 8 bytes unless it's the last in a compound
    fname = name.encode('utf-16-le')
    body = struct.pack('<HBBIQQIIIIIHHII', 57, 0, 0, 2, 0, 0, 0x80, 0, 7, 1, 0, 120, len(fname), 0, 0) + fname
    msg_len = 64 + len(body)
    pad = 0 if last else (-msg_len) % 8
    return msg_len + pad, body + bytes(pad)


def _nbss(msg, mtype=0):
    return struct.pack('>BBH', mtype, 0, len(msg)) + msg


def sec_smb_compound_andx():
    # Append SMB compound and AndX chain regression sessions to arkime_synthetic.pcap.
    #
    # 10.9.64.1 -> :445: SMB2 compound of two CREATE requests, expect filenames
    #                    compound-first.txt and compound-second.txt
    # 10.9.65.1 -> :445: SMB1 SESSION_SETUP_ANDX chained to TREE_CONNECT_ANDX, expect
    #                    user andxuser and share \\ANDXSRV\DATA
    len1, body1 = _smb2_create('compound-first.txt', False)
    len2, body2 = _smb2_create('compound-second.txt', True)
    compound = _smb2_header(5, 0, len1) + body1 + _smb2_header(5) + body2
    out = _tcp_session('10.9.64.1', '10.9.64.2', 50106, 445, 1700024000.0, [
        ('c', _nbss(compound)),
    ])

    hdr = _smb1_header(0x73)
    out += _tcp_session('10.9.65.1', '10.9.65.2', 50107, 445, 1700024010.0, [
        ('c', _nbss(hdr + _smb1_setup_tree('andxuser', '\\\\ANDXSRV\\DATA', 32))),
    ])
    return out


def _smb1_header(cmd):
    return b'\xffSMB' + struct.pack('<BIBHH8sHHHHH', cmd, 0, 0x18, 0xc803, 0, bytes(8), 0, 0xffff, 1, 0, 1)


def _smb1_setup_tree(username, share, base):
    # SESSION_SETUP_ANDX chained to TREE_CONNECT_ANDX, base is the setup's offset from the SMB header
    user = (username + '\0').encode('utf-16-le') + 'ANDXDOM\0'.encode('utf-16-le')
    user += 'Unix\0'.encode('utf-16-le') + 'Samba\0'.encode('utf-16-le')
    setup_bytes = b'\x00' + user           # one byte pad so the unicode strings are aligned
    setup_len = 1 + 26 + 2 + len(setup_bytes)
    tree_offset = base + setup_len + ((base + setup_len) % 2)
    setup = struct.pack('<BBBHHHHIHHII', 13, 0x75, 0, tree_offset, 65535, 2, 0, 0, 0, 0, 0, 0x8000)
    setup += struct.pack('<H', len(setup_bytes)) + setup_bytes
    setup += bytes(tree_offset - base - len(setup))
    path = (share + '\0').encode('utf-16-le')
    tree_bytes = b'\x00' + path + b'?????\x00'
    tree = struct.pack('<BBBHHH', 4, 0xff, 0, 0, 0, 1) + struct.pack('<H', len(tree_bytes)) + tree_bytes
    return setup + tree


def sec_smb_nbss_139():
    # Append an SMB over NetBIOS session service regression session to arkime_synthetic.pcap.
    #
    # Session 10.9.66.1:50108 -> 10.9.66.2:139 (Ethernet linktype):
    #   NetBIOS SESSION REQUEST and positive response, then an SMB2 NEGOTIATE
    #   request/response. Expect protocol smb and dialect SMB 3.1.1.
    name = b'\x20' + b'CA' * 16 + b'\x00'
    neg_req = _smb2_header(0) + struct.pack('<HHHHI', 36, 1, 1, 0, 0) + bytes(16) + bytes(8) + struct.pack('<H', 0x0311) + bytes(2)
    neg_rsp = _smb2_header(0, 1) + struct.pack('<HHHH', 65, 1, 0x0311, 0) + bytes(56)
    return _tcp_session('10.9.66.1', '10.9.66.2', 50108, 139, 1700024100.0, [
        ('c', _nbss(name + name, 0x81)),
        ('s', _nbss(b'', 0x82)),
        ('c', _nbss(neg_req)),
        ('s', _nbss(neg_rsp)),
    ])


def sec_sip_tcp_long():
    # Append a long SIP over TCP regression session to arkime_synthetic.pcap.
    #
    # Session 10.9.67.1:50109 -> 10.9.67.2:5060 (Ethernet linktype):
    #   210 OPTIONS keepalives in their own segments, the last one with a different
    #   Call-ID. Expect call ids options-keepalive@10.9.67.1 and after-200@10.9.67.1.
    def options(callid, cseq):
        return (b'OPTIONS sip:trunk.example SIP/2.0\r\n'
                b'Via: SIP/2.0/TCP 10.9.67.1:50109;branch=z9hG4bK%d\r\n'
                b'From: <sip:pbx@example.com>;tag=1\r\n'
                b'To: <sip:trunk.example>\r\n'
                b'Call-ID: %s\r\n'
                b'CSeq: %d OPTIONS\r\n'
                b'Content-Length: 0\r\n\r\n' % (cseq, callid, cseq))

    def ok(callid, cseq):
        return (b'SIP/2.0 200 OK\r\n'
                b'Via: SIP/2.0/TCP 10.9.67.1:50109;branch=z9hG4bK%d\r\n'
                b'From: <sip:pbx@example.com>;tag=1\r\n'
                b'To: <sip:trunk.example>;tag=7\r\n'
                b'Call-ID: %s\r\n'
                b'CSeq: %d OPTIONS\r\n'
                b'Content-Length: 0\r\n\r\n' % (cseq, callid, cseq))

    # every keepalive is answered so this is a real two-way dialog
    segments = []
    for i in range(1, 210):
        segments += [('c', options(b'options-keepalive@10.9.67.1', i)), ('s', ok(b'options-keepalive@10.9.67.1', i))]
    segments += [('c', options(b'after-200@10.9.67.1', 210)), ('s', ok(b'after-200@10.9.67.1', 210))]
    return _tcp_session('10.9.67.1', '10.9.67.2', 50109, 5060, 1700024200.0, segments)


def sec_smb_andx_skip():
    # Append an SMB1 AndX chain behind an unhandled command regression session to arkime_synthetic.pcap.
    #
    # Session 10.9.69.1:50111 -> 10.9.69.2:445 (Ethernet linktype):
    #   LOGOFF_ANDX chained to SESSION_SETUP_ANDX chained to TREE_CONNECT_ANDX.
    #   Expect user andxuser2 and share \\ANDXSRV\LOGS.
    logoff = struct.pack('<BBBH', 2, 0x73, 0, 40) + struct.pack('<H', 1) + b'\x00'  # 8 bytes, next at 40
    msg = _smb1_header(0x74) + logoff + _smb1_setup_tree('andxuser2', '\\\\ANDXSRV\\LOGS', 40)
    return _tcp_session('10.9.69.1', '10.9.69.2', 50111, 445, 1700024300.0, [
        ('c', _nbss(msg)),
    ])


def sec_sip_tcp_body_skip():
    # Append a SIP over TCP with a long body regression session to arkime_synthetic.pcap.
    #
    # Session 10.9.70.1:50112 -> 10.9.70.2:5060 (Ethernet linktype):
    #   An INVITE whose 20500 byte body arrives in 205 segments of 100 bytes, then an OPTIONS.
    #   Expect call ids long-body@10.9.70.1 and after-body@10.9.70.1.
    body = b'x' * 20500
    message = (b'INVITE sip:bob@example.com SIP/2.0\r\n'
               b'Via: SIP/2.0/TCP 10.9.70.1:50112;branch=z9hG4bK1\r\n'
               b'From: <sip:alice@example.com>;tag=1\r\n'
               b'To: <sip:bob@example.com>\r\n'
               b'Call-ID: long-body@10.9.70.1\r\n'
               b'CSeq: 1 INVITE\r\n'
               b'Content-Type: text/plain\r\n'
               b'Content-Length: %d\r\n\r\n' % len(body))
    options = (b'OPTIONS sip:example.com SIP/2.0\r\n'
               b'Via: SIP/2.0/TCP 10.9.70.1:50112;branch=z9hG4bK2\r\n'
               b'From: <sip:alice@example.com>;tag=1\r\n'
               b'To: <sip:example.com>\r\n'
               b'Call-ID: after-body@10.9.70.1\r\n'
               b'CSeq: 2 OPTIONS\r\n'
               b'Content-Length: 0\r\n\r\n')
    trying = (b'SIP/2.0 100 Trying\r\n'
              b'Via: SIP/2.0/TCP 10.9.70.1:50112;branch=z9hG4bK1\r\n'
              b'From: <sip:alice@example.com>;tag=1\r\n'
              b'To: <sip:bob@example.com>\r\n'
              b'Call-ID: long-body@10.9.70.1\r\n'
              b'CSeq: 1 INVITE\r\n'
              b'Content-Length: 0\r\n\r\n')
    ok_invite = trying.replace(b'100 Trying', b'200 OK').replace(b'To: <sip:bob@example.com>', b'To: <sip:bob@example.com>;tag=9')
    ok_options = (b'SIP/2.0 200 OK\r\n'
                  b'Via: SIP/2.0/TCP 10.9.70.1:50112;branch=z9hG4bK2\r\n'
                  b'From: <sip:alice@example.com>;tag=1\r\n'
                  b'To: <sip:example.com>;tag=9\r\n'
                  b'Call-ID: after-body@10.9.70.1\r\n'
                  b'CSeq: 2 OPTIONS\r\n'
                  b'Content-Length: 0\r\n\r\n')
    segments = ([('c', message), ('s', trying)] + [('c', body[i:i + 100]) for i in range(0, len(body), 100)] +
                [('s', ok_invite), ('c', options), ('s', ok_options)])
    return _tcp_session('10.9.70.1', '10.9.70.2', 50112, 5060, 1700024400.0, segments)


def sec_http_connect_split_line():
    # Append an HTTP CONNECT tunnel regression session to arkime_synthetic.pcap.
    #
    # Session 10.9.71.1:50113 -> 10.9.71.2:3128 (Ethernet linktype):
    #   CONNECT plain.example:80 gets a 200, then the first tunnelled request line is
    #   split across two segments. Expect methods CONNECT and GET and
    #   http.uri plain.example/split-request-line.
    return _tcp_session('10.9.71.1', '10.9.71.2', 50113, 3128, 1700024500.0, [
        ('c', b'CONNECT plain.example:80 HTTP/1.1\r\nHost: plain.example:80\r\n\r\n'),
        ('s', b'HTTP/1.1 200 Connection established\r\n\r\n'),
        ('c', b'GET /split-req'),
        ('c', b'uest-line HTTP/1.1\r\nHost: plain.example\r\n\r\n'),
        ('s', b'HTTP/1.1 204 No Content\r\n\r\n'),
    ])


def sec_http_connect_smtp_guess():
    # Append an HTTP CONNECT tunnel misdetected as http regression session to arkime_synthetic.pcap.
    #
    # Session 10.9.72.1:50114 -> 10.9.72.2:3128 (Ethernet linktype):
    #   CONNECT mail.example:25 gets a 200, then the client sends a partial 'EHLO mail.exa'
    #   with no newline, which looks like an http request line, before the server banner.
    #   Expect protocols http and smtp, the smtp classifier still sees the tunnel bytes.
    return _tcp_session('10.9.72.1', '10.9.72.2', 50114, 3128, 1700024600.0, [
        ('c', b'CONNECT mail.example:25 HTTP/1.1\r\nHost: mail.example:25\r\n\r\n'),
        ('s', b'HTTP/1.1 200 Connection established\r\n\r\n'),
        ('c', b'EHLO mail.exa'),
        ('c', b'mple\r\n'),
        ('s', b'220 mail.example ESMTP\r\n250 mail.example\r\n'),
        ('c', b'QUIT\r\n'),
        ('s', b'221 bye\r\n'),
    ])


def sec_dns_limits():
    # Append DNS responses that hit the dns.c name and per message record limits.
    #
    # 10.9.73.2:53 -> 10.9.73.1:40001: the first answer's owner is 245 wire bytes and
    #   is kept, the second answer's owner reaches 309 wire bytes through a pointer to
    #   the first, expect tag dns:name-too-long and only the first answer.
    # 10.9.74.2:53 -> 10.9.74.1:40002: 320 answers pointing at a 247 character
    #   question name, a large valid response, expect all 320 answers kept.
    # 10.9.75.2:53 -> 10.9.75.1:40003: NSEC answer with two full type bitmap windows,
    #   expect tag dns:nsec-too-many-types and only 256 types listed.
    smac = bytes.fromhex('02aa00007301')
    cmac = bytes.fromhex('02aa00007302')

    def hdr(txid, an):
        return struct.pack('>HHHHHH', txid, 0x8180, 1, an, 0, 0)

    def rr_a(owner, ip):
        return owner + struct.pack('>HHIH', 1, 1, 60, 4) + bytes(ip)

    def udp(src, dst, sport, dport, payload):
        return _eth_ip(src, dst, smac, cmac, 17, struct.pack('>HHHH', sport, dport, 8 + len(payload), 0) + payload)

    p1 = hdr(0x7301, 2) + b'\x01q\x07example\x00' + struct.pack('>HH', 1, 1)
    owner1Off = len(p1)
    p1 += rr_a(b''.join(b'\x3c' + b'a' * 60 for _ in range(4)) + b'\x00', [10, 9, 73, 3])
    p1 += rr_a(b'\x3f' + b'c' * 63 + struct.pack('>H', 0xc000 | owner1Off), [10, 9, 73, 4])

    qname = b''.join(b'\x3d' + b'b' * 61 for _ in range(4)) + b'\x00'
    p2 = hdr(0x7402, 320) + qname + struct.pack('>HH', 1, 1)
    p2 += b''.join(rr_a(b'\xc0\x0c', [10, 9, 74, 3]) for _ in range(320))

    p3 = hdr(0x7503, 1) + b'\x01n\x07example\x00' + struct.pack('>HH', 47, 1)
    rdata = b'\x01a\x00' + b''.join(bytes([w, 32]) + b'\xff' * 32 for w in range(2))
    p3 += b'\xc0\x0c' + struct.pack('>HHIH', 47, 1, 60, len(rdata)) + rdata

    return _records([
        udp('10.9.73.2', '10.9.73.1', 53, 40001, p1),
        udp('10.9.74.2', '10.9.74.1', 53, 40002, p2),
        udp('10.9.75.2', '10.9.75.1', 53, 40003, p3),
    ], 1700024700.0)


def sec_socks_ips():
    # SOCKS sessions covering every socks IP/port field, appended to arkime_synthetic.pcap.
    #
    # 8 TCP sessions (Ethernet linktype), 10.9.50.x and 2001:db8:50::x:
    #   1. SOCKS5 no-auth, IPv4 target 93.184.216.34:80, bound 10.0.0.2:40000, HTTP inside
    #   2. SOCKS5 IPv6 target 2001:db8::1:443, IPv6 bound 2001:db8::2:40001
    #   3. SOCKS5 domain target example.com:80, domain bound proxy.example:40002
    #   4. SOCKS5 user/pass auth (alice), IPv4 target 10.1.1.1:443, bound 10.0.0.3:40003
    #   5. SOCKS5 connection refused reply (status 5)
    #   6. SOCKS4 CONNECT 10.1.2.3:22 user alice, granted with DSTIP/DSTPORT bound
    #   7. SOCKS4a CONNECT www.example.org:80 user bob, rejected
    #   8. SOCKS5 over an IPv6 transport, IPv4 target, IPv6 bound 2001:db8::5:40005

    import socket
    TS_START = 1700050000.0
    CLI_MAC = bytes.fromhex('02aa00005001')
    SRV_MAC = bytes.fromhex('02aa00005002')

    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff

    def ip4(a):
        return socket.inet_pton(socket.AF_INET, a)

    def ip6(a):
        return socket.inet_pton(socket.AF_INET6, a)

    def tcp_seg(sport, dport, seq, ack, flags, payload):
        return struct.pack('>HHIIBBHHH', sport, dport, seq, ack, 0x50, flags, 8192, 0, 0) + payload

    def eth_ip_tcp(src, dst, smac, dmac, sport, dport, seq, ack, flags, payload=b''):
        tcp = tcp_seg(sport, dport, seq, ack, flags, payload)
        if ':' in src:
            ip = struct.pack('>IHBB', 0x60000000, len(tcp), 6, 64) + ip6(src) + ip6(dst)
            pseudo = ip6(src) + ip6(dst) + struct.pack('>IBBBB', len(tcp), 0, 0, 0, 6)
            tcp = tcp[:16] + struct.pack('>H', csum(pseudo + tcp)) + tcp[18:]
            return dmac + smac + b'\x86\xdd' + ip + tcp
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + len(tcp), 1, 0, 64, 6, 0, ip4(src), ip4(dst))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        pseudo = ip[12:20] + struct.pack('>BBH', 0, 6, len(tcp))
        tcp = tcp[:16] + struct.pack('>H', csum(pseudo + tcp)) + tcp[18:]
        return dmac + smac + b'\x08\x00' + ip + tcp

    def session(cli, srv, cport, sport, exchange):
        # exchange: list of ('c'|'s', payload); returns the packets of a full session
        pkts = []
        cseq, sseq = 0x1000, 0x2000
        pkts.append(eth_ip_tcp(cli, srv, CLI_MAC, SRV_MAC, cport, sport, cseq, 0, 0x02))
        cseq += 1
        pkts.append(eth_ip_tcp(srv, cli, SRV_MAC, CLI_MAC, sport, cport, sseq, cseq, 0x12))
        sseq += 1
        pkts.append(eth_ip_tcp(cli, srv, CLI_MAC, SRV_MAC, cport, sport, cseq, sseq, 0x10))
        for who, payload in exchange:
            if who == 'c':
                pkts.append(eth_ip_tcp(cli, srv, CLI_MAC, SRV_MAC, cport, sport, cseq, sseq, 0x18, payload))
                cseq += len(payload)
                pkts.append(eth_ip_tcp(srv, cli, SRV_MAC, CLI_MAC, sport, cport, sseq, cseq, 0x10))
            else:
                pkts.append(eth_ip_tcp(srv, cli, SRV_MAC, CLI_MAC, sport, cport, sseq, cseq, 0x18, payload))
                sseq += len(payload)
                pkts.append(eth_ip_tcp(cli, srv, CLI_MAC, SRV_MAC, cport, sport, cseq, sseq, 0x10))
        pkts.append(eth_ip_tcp(cli, srv, CLI_MAC, SRV_MAC, cport, sport, cseq, sseq, 0x11))
        cseq += 1
        pkts.append(eth_ip_tcp(srv, cli, SRV_MAC, CLI_MAC, sport, cport, sseq, cseq, 0x11))
        sseq += 1
        pkts.append(eth_ip_tcp(cli, srv, CLI_MAC, SRV_MAC, cport, sport, cseq, sseq, 0x10))
        return pkts

    HTTP_REQ = b'GET / HTTP/1.1\r\nHost: example.com\r\nUser-Agent: socks-synth\r\n\r\n'
    HTTP_RSP = b'HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: 2\r\n\r\nok'

    def v4req(ip, port):
        return b'\x05\x01\x00\x01' + ip4(ip) + struct.pack('>H', port)

    def v4rep(status, ip, port):
        return bytes([5, status, 0, 1]) + ip4(ip) + struct.pack('>H', port)

    sessions = [
        ('10.9.50.1', '10.9.50.2', 50001, 1080, [
            ('c', b'\x05\x01\x00'), ('s', b'\x05\x00'),
            ('c', v4req('93.184.216.34', 80)), ('s', v4rep(0, '10.0.0.2', 40000)),
            ('c', HTTP_REQ), ('s', HTTP_RSP)]),
        ('10.9.50.1', '10.9.50.2', 50002, 1080, [
            ('c', b'\x05\x01\x00'), ('s', b'\x05\x00'),
            ('c', b'\x05\x01\x00\x04' + ip6('2001:db8::1') + struct.pack('>H', 443)),
            ('s', b'\x05\x00\x00\x04' + ip6('2001:db8::2') + struct.pack('>H', 40001)),
            ('c', b'hello v6 target\r\n'), ('s', b'hi\r\n')]),
        ('10.9.50.1', '10.9.50.2', 50003, 1080, [
            ('c', b'\x05\x01\x00'), ('s', b'\x05\x00'),
            ('c', b'\x05\x01\x00\x03' + bytes([11]) + b'example.com' + struct.pack('>H', 80)),
            ('s', b'\x05\x00\x00\x03' + bytes([13]) + b'proxy.example' + struct.pack('>H', 40002)),
            ('c', HTTP_REQ), ('s', HTTP_RSP)]),
        ('10.9.50.1', '10.9.50.2', 50004, 1080, [
            ('c', b'\x05\x01\x02'), ('s', b'\x05\x02'),
            ('c', b'\x01\x05alice\x06secret'), ('s', b'\x01\x00'),
            ('c', v4req('10.1.1.1', 443)), ('s', v4rep(0, '10.0.0.3', 40003)),
            ('c', b'hello auth\r\n'), ('s', b'hi\r\n')]),
        ('10.9.50.1', '10.9.50.2', 50005, 1080, [
            ('c', b'\x05\x01\x00'), ('s', b'\x05\x00'),
            ('c', v4req('10.1.1.2', 25)), ('s', v4rep(5, '0.0.0.0', 0))]),
        ('10.9.50.1', '10.9.50.2', 50006, 1080, [
            ('c', b'\x04\x01' + struct.pack('>H', 22) + ip4('10.1.2.3') + b'alice\x00'),
            ('s', b'\x00\x5a' + struct.pack('>H', 22) + ip4('10.1.2.3')),
            ('c', b'hello socks4\r\n'), ('s', b'hi\r\n')]),
        ('10.9.50.1', '10.9.50.2', 50007, 1080, [
            ('c', b'\x04\x01' + struct.pack('>H', 80) + ip4('0.0.0.1') + b'bob\x00www.example.org\x00'),
            ('s', b'\x00\x5b' + struct.pack('>H', 0) + ip4('0.0.0.0'))]),
        ('2001:db8:50::10', '2001:db8:50::1', 50008, 1080, [
            ('c', b'\x05\x01\x00'), ('s', b'\x05\x00'),
            ('c', v4req('93.184.216.34', 80)),
            ('s', b'\x05\x00\x00\x04' + ip6('2001:db8::5') + struct.pack('>H', 40005)),
            ('c', HTTP_REQ), ('s', HTTP_RSP)]),
    ]

    out = b''
    ts = TS_START
    for cli, srv, cport, sport, exchange in sessions:
        for p in session(cli, srv, cport, sport, exchange):
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05
        ts += 1.0
    return out


def sec_dhcp_ips():
    # DHCP sessions covering requestIp, yiaddrIp, serverIp, leaseTime and domain, appended to arkime_synthetic.pcap.
    #
    # Client 02:aa:00:00:dd:01 (one dhcp session, keyed by chaddr):
    #   DISCOVER/OFFER/REQUEST/ACK broadcast with server 192.168.5.1, lease 7200, domain lab.example
    #   NAK from a second server 192.168.5.2
    #   unicast renewal REQUEST/ACK with lease 3600
    # Client 02:aa:00:00:dd:02 through relay 192.168.6.1 to server 10.9.9.9, lease 86400

    import socket
    TS_START = 1700051000.0
    BCAST_MAC = b'\xff' * 6
    CLI1_MAC = bytes.fromhex('02aa0000dd01')
    CLI2_MAC = bytes.fromhex('02aa0000dd02')
    SRV_MAC = bytes.fromhex('02aa0000dd10')
    RELAY_MAC = bytes.fromhex('02aa0000dd20')

    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff

    def ip4(a):
        return socket.inet_pton(socket.AF_INET, a)

    def eth_ip_udp(src, dst, smac, dmac, sport, dport, payload):
        udplen = 8 + len(payload)
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + udplen, 1, 0, 64, 17, 0, ip4(src), ip4(dst))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        udp = struct.pack('>HHHH', sport, dport, udplen, 0)
        pseudo = ip[12:20] + struct.pack('>BBH', 0, 17, udplen)
        ck = csum(pseudo + udp + payload)
        udp = udp[:6] + struct.pack('>H', ck if ck else 0xffff)
        return dmac + smac + b'\x08\x00' + ip + udp + payload

    def opt(code, value):
        return bytes([code, len(value)]) + value

    def dhcp(op, xid, mac, options, ciaddr='0.0.0.0', yiaddr='0.0.0.0', siaddr='0.0.0.0', giaddr='0.0.0.0', flags=0x8000):
        msg = struct.pack('>BBBBIHH', op, 1, 6, 0, xid, 0, flags)
        msg += ip4(ciaddr) + ip4(yiaddr) + ip4(siaddr) + ip4(giaddr)
        msg += mac + b'\0' * 10 + b'\0' * 64 + b'\0' * 128
        msg += b'\x63\x82\x53\x63' + b''.join(options) + b'\xff'
        return msg + b'\0' * max(0, 300 - len(msg))

    XID1 = 0x11223344
    HOST1 = opt(12, b'synth-client')
    CLASS1 = opt(60, b'MSFT 5.0')
    PRL = opt(55, bytes([1, 3, 6, 15, 51, 54]))
    CID1 = opt(61, b'\x01' + CLI1_MAC)
    SRV1 = opt(54, ip4('192.168.5.1'))
    DOMAIN = opt(15, b'lab.example')

    pkts = [
        eth_ip_udp('0.0.0.0', '255.255.255.255', CLI1_MAC, BCAST_MAC, 68, 67,
                   dhcp(1, XID1, CLI1_MAC, [opt(53, b'\x01'), CID1, HOST1, CLASS1, PRL])),
        eth_ip_udp('192.168.5.1', '255.255.255.255', SRV_MAC, BCAST_MAC, 67, 68,
                   dhcp(2, XID1, CLI1_MAC, [opt(53, b'\x02'), SRV1, opt(51, struct.pack('>I', 7200)),
                                            opt(1, ip4('255.255.255.0')), opt(3, ip4('192.168.5.1')), DOMAIN],
                        yiaddr='192.168.5.50', siaddr='192.168.5.1')),
        eth_ip_udp('0.0.0.0', '255.255.255.255', CLI1_MAC, BCAST_MAC, 68, 67,
                   dhcp(1, XID1, CLI1_MAC, [opt(53, b'\x03'), CID1, opt(50, ip4('192.168.5.50')), SRV1, HOST1,
                                            opt(81, b'\x00\x00\x00synth-client.lab.example'), PRL])),
        eth_ip_udp('192.168.5.1', '255.255.255.255', SRV_MAC, BCAST_MAC, 67, 68,
                   dhcp(2, XID1, CLI1_MAC, [opt(53, b'\x05'), SRV1, opt(51, struct.pack('>I', 7200)), DOMAIN],
                        yiaddr='192.168.5.50', siaddr='192.168.5.1')),
        eth_ip_udp('192.168.5.2', '255.255.255.255', SRV_MAC, BCAST_MAC, 67, 68,
                   dhcp(2, XID1, CLI1_MAC, [opt(53, b'\x06'), opt(54, ip4('192.168.5.2'))])),
        eth_ip_udp('192.168.5.50', '192.168.5.1', CLI1_MAC, SRV_MAC, 68, 67,
                   dhcp(1, XID1 + 1, CLI1_MAC, [opt(53, b'\x03'), CID1, HOST1, PRL], ciaddr='192.168.5.50', flags=0)),
        eth_ip_udp('192.168.5.1', '192.168.5.50', SRV_MAC, CLI1_MAC, 67, 68,
                   dhcp(2, XID1 + 1, CLI1_MAC, [opt(53, b'\x05'), SRV1, opt(51, struct.pack('>I', 3600)), DOMAIN],
                        ciaddr='192.168.5.50', yiaddr='192.168.5.50', siaddr='192.168.5.1', flags=0)),
        # relayed client: the relay forwards with giaddr set
        eth_ip_udp('192.168.6.1', '10.9.9.9', RELAY_MAC, SRV_MAC, 67, 67,
                   dhcp(1, 0x55667788, CLI2_MAC, [opt(53, b'\x01'), opt(61, b'\x01' + CLI2_MAC), opt(12, b'relayed-client'),
                                                  opt(50, ip4('192.168.6.77')), PRL], giaddr='192.168.6.1', flags=0)),
        eth_ip_udp('10.9.9.9', '192.168.6.1', SRV_MAC, RELAY_MAC, 67, 67,
                   dhcp(2, 0x55667788, CLI2_MAC, [opt(53, b'\x02'), opt(54, ip4('10.9.9.9')), opt(51, struct.pack('>I', 86400)),
                                                  opt(15, b'branch.example')],
                        yiaddr='192.168.6.77', siaddr='10.9.9.9', giaddr='192.168.6.1', flags=0)),
    ]

    out = b''
    ts = TS_START
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.2
    return out


def sec_zeek_fields():
    # Sessions that exercise fields added for the zeeklog plugin which no other pcap covers,
    # appended to arkime_synthetic.pcap (Ethernet linktype, 10.9.60.x):
    #   1. TLS with a certificate carrying URI/IP/email SANs and basicConstraints pathlen 2
    #   2. Kerberos AS-REQ/AS-REP over UDP with a ticket (ticketEtype, kdc-options)
    #   3. Kerberos TGS-REQ/TGS-REP over UDP (TGS msgType)
    #   4. LDAP simple bind that fails with invalidCredentials
    #   5. SMTP message with Date, Reply-To and In-Reply-To headers
    #   6. NTP client with an extension field and MAC, server reply with all timestamps set

    import base64
    import socket
    TS_START = 1700060000.0
    CLI_MAC = bytes.fromhex('02aa00006001')
    SRV_MAC = bytes.fromhex('02aa00006002')
    CLI_IP = '10.9.60.1'
    SRV_IP = '10.9.60.2'

    CERT_SAN_MIX = base64.b64decode(
        'MIIDkTCCAnmgAwIBAgIJAMH4/I3/vI02MA0GCSqGSIb3DQEBCwUAMD0xGjAYBgNVBAMMEXNhbi1z'
        'eW50aC5leGFtcGxlMRIwEAYDVQQKDAlTeW50aCBPcmcxCzAJBgNVBAsMAlFBMB4XDTI2MTAxOTE0'
        'MzA0NloXDTM2MTAxNjE0MzA0NlowPTEaMBgGA1UEAwwRc2FuLXN5bnRoLmV4YW1wbGUxEjAQBgNV'
        'BAoMCVN5bnRoIE9yZzELMAkGA1UECwwCUUEwggEiMA0GCSqGSIb3DQEBAQUAA4IBDwAwggEKAoIB'
        'AQCbK6lb/3AtJisdZ9GhqEwElLd5SPw46PaJwaw77kaH+9MMw7Qp2CASG3C5WTbQdlWufZxvFNyn'
        'udyqHniFwgmH0gTCfU+JWRpRAUpIbo0TqK4CMUcMiMEiX0RGwppey9O1tbRVO14qzpqiC4kk5WIE'
        'CSXiRJGJmfJ8pgXM1t4oWcJY7PlFJ7nWDpLwqMPSgFY9R3aC6alxcZkptzmJAgx1GI64A48KSayn'
        'r6xyeFOLpwJJKaWFh/wf6bw7Bi11ZOobti/2zx0TSrZpshwcFEiWjpLGpuBStsuoKRNsiDdOa1Od'
        '/jdzYbWnKr7w6WlKGEMPuZWcKWSjAkFBROh3Z1N5AgMBAAGjgZMwgZAwagYDVR0RBGMwYYIRc2Fu'
        'LXN5bnRoLmV4YW1wbGWGG2h0dHBzOi8vc2FuLXN5bnRoLmV4YW1wbGUveIcECgk8BYcQIAENuABg'
        'AAAAAAAAAAAABYEXYWRtaW5Ac2FuLXN5bnRoLmV4YW1wbGUwEgYDVR0TAQH/BAgwBgEB/wIBAjAO'
        'BgNVHQ8BAf8EBAMCAoQwDQYJKoZIhvcNAQELBQADggEBABY+dHvI13Lf6IeksHn7lF4rhe5NavJ+'
        'XOltmzxUqTSHk0lynaQC3QoExvIcW9YQxG0DCRg98wwLJh30blwNaKDNsKPQsGchoTtspou97iy3'
        'S9yNDMHsU4Vo4lyg9q/woFaLMBeRisIt9lfdDkgWqM4oqSG3b/ivBPVlJbVhwQFs1anFzZd0EwAR'
        'afMot6puB95InJ70Xc1Og3RySw1DWifjkDy+FFBnqZbkn+vhMIQvbICJTbMcFwlheugP1hY0e63l'
        'QSrCZ9QVsD4ladtQCaFkx5sYm7Xoz96CpMeIWJeocNyvlH0JZmCcTJiMfBKhjiACnE7UzRymq1Ck'
        'PIovP/o=')

    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff

    def ip4(a):
        return socket.inet_pton(socket.AF_INET, a)

    def eth_ip_tcp(src, dst, smac, dmac, sport, dport, seq, ack, flags, payload=b''):
        tcp = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, 0x50, flags, 8192, 0, 0) + payload
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + len(tcp), 1, 0, 64, 6, 0, ip4(src), ip4(dst))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        pseudo = ip[12:20] + struct.pack('>BBH', 0, 6, len(tcp))
        tcp = tcp[:16] + struct.pack('>H', csum(pseudo + tcp)) + tcp[18:]
        return dmac + smac + b'\x08\x00' + ip + tcp

    def eth_ip_udp(src, dst, smac, dmac, sport, dport, payload):
        udplen = 8 + len(payload)
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + udplen, 1, 0, 64, 17, 0, ip4(src), ip4(dst))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        udp = struct.pack('>HHHH', sport, dport, udplen, 0)
        pseudo = ip[12:20] + struct.pack('>BBH', 0, 17, udplen)
        ck = csum(pseudo + udp + payload)
        udp = udp[:6] + struct.pack('>H', ck if ck else 0xffff)
        return dmac + smac + b'\x08\x00' + ip + udp + payload

    def tcp_session(cport, sport, exchange):
        pkts = []
        cseq, sseq = 0x1000, 0x2000
        pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, cport, sport, cseq, 0, 0x02))
        cseq += 1
        pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, sport, cport, sseq, cseq, 0x12))
        sseq += 1
        pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, cport, sport, cseq, sseq, 0x10))
        for who, payload in exchange:
            if who == 'c':
                pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, cport, sport, cseq, sseq, 0x18, payload))
                cseq += len(payload)
                pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, sport, cport, sseq, cseq, 0x10))
            else:
                pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, sport, cport, sseq, cseq, 0x18, payload))
                sseq += len(payload)
                pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, cport, sport, cseq, sseq, 0x10))
        pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, cport, sport, cseq, sseq, 0x11))
        cseq += 1
        pkts.append(eth_ip_tcp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, sport, cport, sseq, cseq, 0x11))
        sseq += 1
        pkts.append(eth_ip_tcp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, cport, sport, cseq, sseq, 0x10))
        return pkts

    # --- TLS 1.2 handshake carrying the SAN certificate ---
    def tls_rec(ctype, body):
        return struct.pack('>BHH', ctype, 0x0303, len(body)) + body

    def hs_msg(htype, body):
        return struct.pack('>B', htype) + struct.pack('>I', len(body))[1:] + body

    client_hello = tls_rec(0x16, hs_msg(1, struct.pack('>H', 0x0303) + bytes(32) + b'\x00' +
                                        struct.pack('>HH', 2, 0x002f) + b'\x01\x00'))
    server_hello = tls_rec(0x16, hs_msg(2, struct.pack('>H', 0x0303) + bytes(32) + b'\x00' +
                                        struct.pack('>H', 0x002f) + b'\x00'))
    entry = struct.pack('>I', len(CERT_SAN_MIX))[1:] + CERT_SAN_MIX
    certificate = tls_rec(0x16, hs_msg(11, struct.pack('>I', len(entry))[1:] + entry))
    server_done = tls_rec(0x16, hs_msg(14, b''))

    # --- minimal DER builders for Kerberos and LDAP ---
    def der(tag, body):
        if len(body) < 128:
            return bytes([tag, len(body)]) + body
        if len(body) < 256:
            return bytes([tag, 0x81, len(body)]) + body
        return bytes([tag, 0x82]) + struct.pack('>H', len(body)) + body

    def ctx(n, body):
        return der(0xa0 | n, body)

    def app(n, body):
        return der(0x60 | n, body)

    def integer(v):
        return der(0x02, bytes([v]))

    def gstr(v):
        return der(0x1b, v.encode())

    def seq(*items):
        return der(0x30, b''.join(items))

    def principal(ntype, names):
        return seq(ctx(0, integer(ntype)), ctx(1, seq(*[gstr(n) for n in names])))

    REALM = 'SYNTH.EXAMPLE'
    # pre-auth data pads the message past 128 bytes so the pvno lands at the classifier offset
    padata = seq(seq(ctx(1, integer(2)), ctx(2, der(0x04, b'\x11' * 96))))

    def kdc_req(msg_type, sname):
        body = seq(ctx(0, der(0x03, b'\x00\x40\x81\x00\x10')),       # forwardable, renewable, renewable-ok
                   ctx(1, principal(1, ['synthuser'])),
                   ctx(2, gstr(REALM)),
                   ctx(3, principal(2, sname)),
                   ctx(5, der(0x18, b'20370913024805Z')),
                   ctx(7, der(0x02, b'\x12\x34\x56\x78')),
                   ctx(8, seq(integer(18), integer(17), integer(23))))
        return app(msg_type, seq(ctx(1, integer(5)), ctx(2, integer(msg_type)), ctx(3, padata), ctx(4, body)))

    def kdc_rep(msg_type, sname, ticket_etype):
        ticket = app(1, seq(ctx(0, integer(5)), ctx(1, gstr(REALM)), ctx(2, principal(2, sname)),
                            ctx(3, seq(ctx(0, integer(ticket_etype)), ctx(1, integer(2)), ctx(2, der(0x04, b'\xaa' * 64))))))
        return app(msg_type, seq(ctx(0, integer(5)), ctx(1, integer(msg_type)), ctx(3, gstr(REALM)),
                                 ctx(4, principal(1, ['synthuser'])), ctx(5, ticket),
                                 ctx(6, seq(ctx(0, integer(18)), ctx(2, der(0x04, b'\xbb' * 48))))))

    ldap_bind = seq(integer(1), app(0, integer(3) + der(0x04, b'cn=bad,dc=synth,dc=example') + der(0x80, b'wrongpw')))
    ldap_bind_rsp = seq(integer(1), app(1, der(0x0a, b'\x31') + der(0x04, b'') +
                                         der(0x04, b'80090308: LdapErr: DSID-0C0903A9, comment: AcceptSecurityContext error')))
    ldap_unbind = seq(integer(2), der(0x42, b''))

    # --- NTP ---
    NTP_EPOCH = 2208988800

    def ntp_ts(unix, frac=0):
        return struct.pack('>II', unix + NTP_EPOCH, frac)

    ntp_client = (bytes([0x23, 0, 6, 0xec]) + struct.pack('>II', 0, 0x100) + ip4('0.0.0.0') +
                  ntp_ts(0) + ntp_ts(0) + ntp_ts(0) + ntp_ts(1700060005, 0x40000000) +
                  struct.pack('>HH', 0x0104, 20) + b'\x5a' * 16 +                     # one extension field
                  struct.pack('>I', 1) + b'\x6b' * 16)                                 # key id + MD5 MAC
    ntp_server = (bytes([0x24, 2, 6, 0xe9]) + struct.pack('>II', 0x1234, 0xabcd) + ip4('10.9.80.9') +
                  ntp_ts(1700059000, 0x80000000) + ntp_ts(1700060005, 0x40000000) +
                  ntp_ts(1700060005, 0x60000000) + ntp_ts(1700060005, 0x70000000))

    pkts = []
    pkts += tcp_session(60001, 443, [('c', client_hello), ('s', server_hello + certificate + server_done)])
    pkts += tcp_session(60002, 389, [('c', ldap_bind), ('s', ldap_bind_rsp), ('c', ldap_unbind)])
    pkts += tcp_session(60003, 25, [
        ('s', b'220 mail.synth.example ESMTP\r\n'), ('c', b'EHLO client.synth.example\r\n'),
        ('s', b'250 mail.synth.example\r\n'), ('c', b'MAIL FROM:<alice@synth.example>\r\n'),
        ('s', b'250 2.1.0 Ok\r\n'), ('c', b'RCPT TO:<bob@synth.example>\r\n'), ('s', b'250 2.1.5 Ok\r\n'),
        ('c', b'DATA\r\n'), ('s', b'354 End data with <CR><LF>.<CR><LF>\r\n'),
        ('c', b'From: alice@synth.example\r\nTo: bob@synth.example\r\n'
              b'Date: Mon, 20 Oct 2025 10:00:00 +0000\r\nReply-To: replies@synth.example\r\n'
              b'In-Reply-To: <orig-123@synth.example>\r\nMessage-ID: <reply-456@synth.example>\r\n'
              b'Subject: Re: synth\r\n\r\nbody\r\n.\r\n'),
        ('s', b'250 2.0.0 Ok: queued as SYNTH1\r\n'), ('c', b'QUIT\r\n'), ('s', b'221 Bye\r\n')])
    pkts.append(eth_ip_udp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, 60088, 88, kdc_req(10, ['krbtgt', REALM])))
    pkts.append(eth_ip_udp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, 88, 60088, kdc_rep(11, ['krbtgt', REALM], 18)))
    pkts.append(eth_ip_udp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, 60089, 88, kdc_req(12, ['cifs', 'files.synth.example'])))
    pkts.append(eth_ip_udp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, 88, 60089, kdc_rep(13, ['cifs', 'files.synth.example'], 17)))
    pkts.append(eth_ip_udp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, 60123, 123, ntp_client))
    pkts.append(eth_ip_udp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, 123, 60123, ntp_server))

    out = b''
    ts = TS_START
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05
    return out


def sec_sip_sdp_rtp():
    # Append SIP SDP body and RTP media sessions to arkime_synthetic.pcap.
    #
    # S1 10.9.82.1:5060 <-> 10.9.82.2:5060 UDP: INVITE and 200 OK, both with an
    #    application/sdp body. The offer has a session level c= (10.9.82.10),
    #    m=audio 49170 RTP/AVP 0 8 101 with rtpmap lines and an m=video. The
    #    answer has no session level c=, only a media level one after its
    #    m=audio 49180 line (10.9.82.20).
    # S2 10.9.86.1:5060 <-> 10.9.86.2:5060 UDP: header and SDP variants. The
    #    INVITE uses "Content-Type :" and the compact "l:" with an IPv6 c= and
    #    m=audio 40000 UDP/TLS/RTP/SAVPF 111 9. The 200 OK uses the compact
    #    "c:" content type, a hostname c=, a multicast c= with a /ttl, RTP/SAVP
    #    and a rejected (port 0) m=audio. A second INVITE has a multipart/mixed
    #    body with a SDP part (10.9.86.30, port 40006, AMR-WB) and a xml part.
    # S3 10.9.83.1:50200 -> 10.9.83.2:5060 TCP: INVITE and 200 OK with SDP
    #    bodies (c= 10.9.83.10 and 10.9.83.20, m=audio 30000/30002 G722), the
    #    INVITE body is split over two segments.
    # S4 10.9.82.10:49170 <-> 10.9.82.20:49180 UDP: the RTP for S1.
    #    Caller: PCMU, ssrc 0x1234abcd, seq 65520 wrapping past 0, 40 sent, 3
    #    never arrive, 2 arrive swapped, arrival times off by up to 6ms.
    #    Callee: PCMA, ssrc 0x0badcafe, 40 packets exactly 20ms apart, no loss.
    # S5 10.9.82.10:49171 <-> 10.9.82.20:49181 UDP: RTCP SR+SDES and RR, rtcp not rtp.
    # S6 10.9.84.1:40000 -> 10.9.84.2:40002 UDP: opus on dynamic payload type
    #    111 (48kHz clock) with a CSRC, a header extension and padding.
    # S7 10.9.85.1:5005 -> 10.9.85.2:5007 UDP: PCMU RTP on odd ports with a
    #    telephone-event (payload type 101) in the middle, whose packets all
    #    have the same timestamp and so aren't part of the jitter.
    # S8 10.9.87.1:50000 <-> 10.9.87.2:50002 UDP: WebRTC style, a STUN binding
    #    request and response, then video on payload type 96 (90kHz clock, 3
    #    packets a frame) with a RTCP SR on the same ports.
    # S9 10.9.88.1:40010 -> 10.9.88.2:40012 UDP: not RTP, the first byte looks
    #    like RTP version 2 but the sequence numbers never advance.
    # S10 10.9.89.1:40020 -> 10.9.89.2:40022 UDP: PCMU where every packet is in
    #    the capture three times, as when a call is captured at several points.
    #    Still rtp, with 12 packets and no loss.
    # S11 10.9.90.1:40030 -> 10.9.90.2:40032 UDP: PCMU captured at two points,
    #    the second copy of each packet arrives after the next packet. Still
    #    rtp, with 12 packets and no loss.
    # S12 10.9.91.1:50010 <-> 10.9.91.2:50012 UDP: 40 STUN binding requests and
    #    responses, more than the RTP probe limit, then 10 PCMU packets. Still rtp.
    # S13 10.9.92.1:40040 -> 10.9.92.2:40042 UDP: 20 PCMU packets, then the
    #    sender restarts its sequence numbers and timestamps with two
    #    telephone-event packets before the PCMU resumes. All 32 packets are
    #    counted and the new timestamps don't add jitter.
    # S14 10.9.93.1:40050 <-> 10.9.93.2:40052 UDP: PCMU with the first packets
    #    out of order. One way the second and third packets are swapped, the
    #    other way the first two are. Both streams have 12 packets and no loss.
    TS = 1700030000.0
    recs = []

    def mac(n):
        return bytes.fromhex('02aa000052%02x' % n)

    def udp(ts, src, dst, sport, dport, payload):
        pkt = _eth_ip(src, dst, mac(int(src.split('.')[3])), mac(int(dst.split('.')[3])), 17,
                      struct.pack('>HHHH', sport, dport, 8 + len(payload), 0) + payload)
        recs.append((ts, len(recs), pkt))

    def sip(start, headers, sdp, ctype=b'Content-Type: application/sdp', clen=b'Content-Length'):
        body = b''.join(line + b'\r\n' for line in sdp)
        head = [start] + headers + [ctype, clen + b': %d' % len(body)]
        return b''.join(line + b'\r\n' for line in head) + b'\r\n' + body

    def rtp(pt, seq, ts, ssrc, payload, marker=0, csrc=(), ext=None, pad=0):
        b0 = 0x80 | (0x20 if pad else 0) | (0x10 if ext is not None else 0) | len(csrc)
        out = struct.pack('>BBHII', b0, (marker << 7) | pt, seq & 0xffff, ts & 0xffffffff, ssrc)
        out += b''.join(struct.pack('>I', c) for c in csrc)
        if ext is not None:
            out += struct.pack('>HH', 0xbede, len(ext) // 4) + ext
        out += payload
        if pad:
            out += bytes(pad - 1) + bytes([pad])
        return out

    # --- S1: SIP over UDP, SDP offer/answer ---
    def hdrs(via, tag, callid, cseq):
        return [b'Via: SIP/2.0/' + via,
                b'From: <sip:alice@sdp.example.test>;tag=a1',
                b'To: <sip:bob@sdp.example.test>' + tag,
                b'Call-ID: ' + callid,
                b'CSeq: ' + cseq,
                b'User-Agent: ArkimeSynth/1.0']

    invite = sip(b'INVITE sip:bob@sdp.example.test SIP/2.0',
                 hdrs(b'UDP 10.9.82.1:5060;branch=z9hG4bKsdp1', b'', b'sdp-udp-call@10.9.82.1', b'1 INVITE'),
                 [b'v=0',
                  b'o=alice 2890844526 2890844526 IN IP4 10.9.82.1',
                  b's=-',
                  b'c=IN IP4 10.9.82.10',
                  b't=0 0',
                  b'm=audio 49170 RTP/AVP 0 8 101',
                  b'a=rtpmap:0 PCMU/8000',
                  b'a=rtpmap:8 PCMA/8000',
                  b'a=rtpmap:101 telephone-event/8000',
                  b'a=fmtp:101 0-16',
                  b'a=sendrecv',
                  b'm=video 49174 RTP/AVP 96',
                  b'a=rtpmap:96 H264/90000'])
    ok = sip(b'SIP/2.0 200 OK',
             hdrs(b'UDP 10.9.82.1:5060;branch=z9hG4bKsdp1', b';tag=b1', b'sdp-udp-call@10.9.82.1', b'1 INVITE'),
             [b'v=0',
              b'o=bob 1 1 IN IP4 10.9.82.2',
              b's=-',
              b't=0 0',
              b'm=audio 49180 RTP/AVP 8',
              b'c=IN IP4 10.9.82.20',
              b'a=rtpmap:8 PCMA/8000'])
    udp(TS, '10.9.82.1', '10.9.82.2', 5060, 5060, invite)
    udp(TS + 0.2, '10.9.82.2', '10.9.82.1', 5060, 5060, ok)

    # --- S2: SIP over UDP, header and SDP variants ---
    invite = sip(b'INVITE sip:bob@sdp.example.test SIP/2.0',
                 hdrs(b'UDP 10.9.86.1:5060;branch=z9hG4bKsdp2', b'', b'sdp-variant-call@10.9.86.1', b'1 INVITE'),
                 [b'v=0',
                  b'o=alice 1 1 IN IP6 2001:db8:86::1',
                  b's=-',
                  b'c=IN IP6 2001:db8:86::10',
                  b't=0 0',
                  b'm=audio 40000 UDP/TLS/RTP/SAVPF 111 9',
                  b'a=rtpmap:111 opus/48000/2',
                  b'a=rtpmap:9 G722/8000'],
                 ctype=b'Content-Type : application/sdp', clen=b'l')
    ok = sip(b'SIP/2.0 200 OK',
             hdrs(b'UDP 10.9.86.1:5060;branch=z9hG4bKsdp2', b';tag=b2', b'sdp-variant-call@10.9.86.1', b'1 INVITE'),
             [b'v=0',
              b'o=bob 1 1 IN IP4 10.9.86.2',
              b's=-',
              b'c=IN IP4 media.sdp.example.test',
              b't=0 0',
              b'm=audio 40002 RTP/SAVP 18',
              b'a=rtpmap:18 G729/8000',
              b'm=audio 0 RTP/AVP 0',
              b'm=audio 40004 RTP/AVP 4',
              b'c=IN IP4 224.2.17.12/127'],
             ctype=b'c: application/sdp')
    reinvite = sip(b'INVITE sip:bob@sdp.example.test SIP/2.0',
                   hdrs(b'UDP 10.9.86.1:5060;branch=z9hG4bKsdp2b', b';tag=b2', b'sdp-variant-call@10.9.86.1', b'2 INVITE'),
                   [b'--bnd',
                    b'Content-Type: application/sdp',
                    b'',
                    b'v=0',
                    b'o=alice 1 2 IN IP4 10.9.86.1',
                    b's=-',
                    b'c=IN IP4 10.9.86.30',
                    b't=0 0',
                    b'm=audio 40006 RTP/AVP 97 101',
                    b'a=rtpmap:97 AMR-WB/16000',
                    b'a=rtpmap:101 telephone-event/16000',
                    b'--bnd',
                    b'Content-Type: application/vnd.3gpp.ims+xml',
                    b'',
                    b'<ims-3gpp version="1"/>',
                    b'--bnd--'],
                   ctype=b'Content-Type: multipart/mixed;boundary=bnd')
    udp(TS + 1.0, '10.9.86.1', '10.9.86.2', 5060, 5060, invite)
    udp(TS + 1.2, '10.9.86.2', '10.9.86.1', 5060, 5060, ok)
    udp(TS + 1.4, '10.9.86.1', '10.9.86.2', 5060, 5060, reinvite)

    # --- S4: RTP for S1 ---
    lost = {10, 11, 25}
    late = {30: 0.025, 31: -0.015}   # 30 and 31 arrive swapped
    wobble = [0.0, 0.003, -0.002, 0.006, 0.001, -0.004]
    for i in range(40):
        if i in lost:
            continue
        when = TS + 2.0 + i * 0.02 + late.get(i, wobble[i % len(wobble)])
        udp(when, '10.9.82.10', '10.9.82.20', 49170, 49180,
            rtp(0, 65520 + i, 160000 + i * 160, 0x1234abcd, bytes([0xff - (i & 0x0f)]) * 160, marker=int(i == 0)))
    for i in range(40):
        udp(TS + 2.01 + i * 0.02, '10.9.82.20', '10.9.82.10', 49180, 49170,
            rtp(8, 100 + i, 320000 + i * 160, 0x0badcafe, bytes([0xd5 ^ (i & 0x0f)]) * 160, marker=int(i == 0)))

    # --- S5: RTCP for S1 ---
    sr = struct.pack('>BBHIIIIII', 0x80, 200, 6, 0x1234abcd, 0x83aa7e80, 0, 163200, 20, 3200)
    sdes = struct.pack('>BBHIBB', 0x81, 202, 3, 0x1234abcd, 1, 5) + b'alice' + b'\x00'
    rr = struct.pack('>BBHIIIIIII', 0x81, 201, 7, 0x0badcafe, 0x1234abcd, 3, 65559, 12, 0, 0)
    udp(TS + 2.5, '10.9.82.10', '10.9.82.20', 49171, 49181, sr + sdes)
    udp(TS + 2.6, '10.9.82.20', '10.9.82.10', 49181, 49171, rr)

    # --- S6: dynamic payload type with CSRC, extension and padding ---
    for i in range(10):
        udp(TS + 4.0 + i * 0.02, '10.9.84.1', '10.9.84.2', 40000, 40002,
            rtp(111, 7000 + i, 960 * i, 0x0000beef, bytes([0x40 + i]) * 60, marker=int(i == 0),
                csrc=(0x11111111,), ext=struct.pack('>I', 0x10aa0000), pad=4 if i == 9 else 0))

    # --- S7: RTP on odd ports, with a telephone-event ---
    for i in range(12):
        if 5 <= i < 8:
            # DTMF 5, the event packets keep the timestamp the event started at
            payload = rtp(101, 1 + i, 160 * 5, 0x0ddba110, struct.pack('>BBH', 5, 0x8a if i == 7 else 0x0a, 160 * (i - 4)),
                          marker=int(i == 5))
        else:
            payload = rtp(0, 1 + i, 160 * i, 0x0ddba110, bytes([0x7f]) * 160)
        udp(TS + 5.0 + i * 0.02, '10.9.85.1', '10.9.85.2', 5005, 5007, payload)

    # --- S8: STUN, then video with RTCP on the same ports ---
    txid = bytes(range(0x30, 0x3c))
    udp(TS + 5.5, '10.9.87.1', '10.9.87.2', 50000, 50002, struct.pack('>HHI', 0x0001, 0, 0x2112a442) + txid)
    xma = struct.pack('>HHBBHI', 0x0020, 8, 0, 1, 50000 ^ 0x2112, 0x0a095701 ^ 0x2112a442)
    udp(TS + 5.51, '10.9.87.2', '10.9.87.1', 50002, 50000, struct.pack('>HHI', 0x0101, len(xma), 0x2112a442) + txid + xma)
    for i in range(18):
        frame, part = divmod(i, 3)
        udp(TS + 5.6 + frame * 0.033 + part * 0.001, '10.9.87.1', '10.9.87.2', 50000, 50002,
            rtp(96, 300 + i, 90000 + frame * 2970, 0x00c0ffee, bytes([0x60 + frame]) * 100, marker=int(part == 2)))
    udp(TS + 5.75, '10.9.87.1', '10.9.87.2', 50000, 50002,
        struct.pack('>BBHIIIIII', 0x80, 200, 6, 0x00c0ffee, 0x83aa7e85, 0, 101880, 12, 1200))

    # --- S9: version 2 first byte, but not RTP ---
    for i in range(6):
        udp(TS + 5.9 + i * 0.02, '10.9.88.1', '10.9.88.2', 40010, 40012,
            struct.pack('>BBHII', 0x80, 0x05, 0x0010, 0x1000 * i, 0x5eed0000 + (i // 3)) + bytes([i]) * 20)

    # --- S10: every packet captured three times ---
    for i in range(12):
        for copy in range(3):
            udp(TS + 6.2 + i * 0.02 + copy * 0.0001, '10.9.89.1', '10.9.89.2', 40020, 40022,
                rtp(0, 500 + i, 160 * i, 0x0d0b1e00, bytes([0x55]) * 160))

    # --- S11: captured at two points, each copy arrives after the next packet ---
    for i in range(12):
        payload = rtp(0, 700 + i, 160 * i, 0x0d0b1e11, bytes([0x56]) * 160)
        udp(TS + 6.5 + i * 0.02, '10.9.90.1', '10.9.90.2', 40030, 40032, payload)
        udp(TS + 6.5 + (i + 1) * 0.02 + 0.0001, '10.9.90.1', '10.9.90.2', 40030, 40032, payload)

    # --- S12: more STUN than the RTP probe limit, then media ---
    for i in range(40):
        txid = bytes([0x40 + i]) * 12
        if i % 2 == 0:
            udp(TS + 6.8 + i * 0.002, '10.9.91.1', '10.9.91.2', 50010, 50012,
                struct.pack('>HHI', 0x0001, 0, 0x2112a442) + txid)
        else:
            xma = struct.pack('>HHBBHI', 0x0020, 8, 0, 1, 50010 ^ 0x2112, 0x0a095b01 ^ 0x2112a442)
            udp(TS + 6.8 + i * 0.002, '10.9.91.2', '10.9.91.1', 50012, 50010,
                struct.pack('>HHI', 0x0101, len(xma), 0x2112a442) + txid + xma)
    for i in range(10):
        udp(TS + 6.9 + i * 0.02, '10.9.91.1', '10.9.91.2', 50010, 50012,
            rtp(0, 900 + i, 160 * i, 0x0d0b1e12, bytes([0x57]) * 160))

    # --- S13: the sender restarts, telephone-event packets come first ---
    for i in range(20):
        udp(TS + 7.2 + i * 0.02, '10.9.92.1', '10.9.92.2', 40040, 40042,
            rtp(0, 1000 + i, 160 * i, 0x0d0b1e13, bytes([0x58]) * 160))
    for i in range(12):
        if i < 2:
            payload = rtp(101, 30000 + i, 5000000, 0x0d0b1e13, struct.pack('>BBH', 1, 0x0a, 160 * (i + 1)),
                          marker=int(i == 0))
        else:
            payload = rtp(0, 30000 + i, 5000000 + 160 * i, 0x0d0b1e13, bytes([0x59]) * 160)
        udp(TS + 7.6 + i * 0.02, '10.9.92.1', '10.9.92.2', 40040, 40042, payload)

    # --- S14: the first packets arrive out of order ---
    for n, i in enumerate([0, 2, 1] + list(range(3, 12))):
        udp(TS + 7.7 + n * 0.02, '10.9.93.1', '10.9.93.2', 40050, 40052,
            rtp(0, 1100 + i, 160 * i, 0x0d0b1e14, bytes([0x5a]) * 160))
    for n, i in enumerate([1, 0] + list(range(2, 12))):
        udp(TS + 7.71 + n * 0.02, '10.9.93.2', '10.9.93.1', 40052, 40050,
            rtp(0, 1200 + i, 160 * i, 0x0d0b1e24, bytes([0x5b]) * 160))

    out = b''
    for ts, _, pkt in sorted(recs):
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(pkt), len(pkt)) + pkt

    # --- S3: SIP over TCP with SDP bodies ---
    invite = sip(b'INVITE sip:bob@sdp.example.test SIP/2.0',
                 hdrs(b'TCP 10.9.83.1:50200;branch=z9hG4bKsdp3', b'', b'sdp-tcp-call@10.9.83.1', b'1 INVITE'),
                 [b'v=0',
                  b'o=alice 1 1 IN IP4 10.9.83.1',
                  b's=-',
                  b'c=IN IP4 10.9.83.10',
                  b't=0 0',
                  b'm=audio 30000 RTP/AVP 9',
                  b'a=rtpmap:9 G722/8000'])
    ok = sip(b'SIP/2.0 200 OK',
             hdrs(b'TCP 10.9.83.1:50200;branch=z9hG4bKsdp3', b';tag=b3', b'sdp-tcp-call@10.9.83.1', b'1 INVITE'),
             [b'v=0',
              b'o=bob 1 1 IN IP4 10.9.83.2',
              b's=-',
              b'c=IN IP4 10.9.83.20',
              b't=0 0',
              b'm=audio 30002 RTP/AVP 9',
              b'a=rtpmap:9 G722/8000'])
    split = len(invite) - 60
    out += _tcp_session('10.9.83.1', '10.9.83.2', 50200, 5060, TS + 8.0, [
        ('c', invite[:split]),
        ('c', invite[split:]),
        ('s', ok),
    ])
    return out


def _max_ts(blob):
    # Latest timestamp among the pcap records in blob (header already stripped for sections)
    pos = 24 if blob[:4] in (b'\xd4\xc3\xb2\xa1', b'\xa1\xb2\xc3\xd4') else 0
    best = 0.0
    while pos + 16 <= len(blob):
        sec, usec, caplen, _ = struct.unpack('<IIII', blob[pos:pos + 16])
        best = max(best, sec + usec / 1e6)
        pos += 16 + caplen
    return best


def _after(blob, tmax):
    # Shift a section's records so they start after tmax, keeping their relative spacing.
    # Sections were written with independent clocks; without this the file runs backwards in
    # time and tools that expire sessions on the capture clock (Zeek, Arkime) tear every
    # session apart packet by packet.
    recs = []
    pos = 0
    while pos + 16 <= len(blob):
        sec, usec, caplen, wirelen = struct.unpack('<IIII', blob[pos:pos + 16])
        recs.append([sec, usec, blob[pos + 16:pos + 16 + caplen], wirelen])
        pos += 16 + caplen
    if not recs:
        return blob, tmax
    lowest = min(r[0] + r[1] / 1e6 for r in recs)
    shift = int(tmax) + 1 - int(lowest) if lowest <= tmax else 0
    out = b''
    for sec, usec, pkt, wirelen in recs:
        out += struct.pack('<IIII', sec + shift, usec, len(pkt), wirelen) + pkt
        tmax = max(tmax, sec + shift + usec / 1e6)
    return out, tmax


def main():
    outpath = sys.argv[1] if len(sys.argv) > 1 else 'pcap/arkime_synthetic.pcap'
    out = LEGACY
    tmax = _max_ts(LEGACY)
    for blob in [
        sec_icmpv6_haad(),
        sec_ikev2_sa_init(),
        sec_dns_https_empty_alpn(),
        sec_certs_keyusage(),
        sec_imap_crsplit(),
        sec_krb5_biglen(),
        sec_quic_zerotag(),
        sec_s7comm_frameclamp(),
        sec_sctp_interleave(),
        sec_smb1_dialect0(),
        sec_smb1_malformed_delete(),
        sec_nbns_response(),
        sec_ssdp(),
        sec_ssh_kexinit_overrun(),
        sec_udp_zero_ulen(),
        sec_websocket_split(),
        sec_tls_ja3_edge(),
        sec_modbus_edge(),
        sec_oracle_big_connect(),
        sec_sip_radius_edge(),
        sec_tls_256ext(),
        sec_dhcpv6_relay(),
        sec_ip4_deep_offset(),
        sec_ip6_deep_offset(),
        sec_dns_https_trailing_empty_param(),
        sec_http2_pseudo_order(),
        sec_ip4_frag_last_first(),
        sec_http2_stream_slots(),
        sec_tls_hello_reassembly(),
        sec_quic_duplicate_crypto(),
        sec_udp_tunnel_port_fallback(),
        sec_http_upgrade_not_switched(),
        sec_http_connect_407(),
        sec_smtp_bdat_dot_header(),
        sec_stun_tcp_channeldata(),
        sec_sip_tcp_crlf_hcolon(),
        sec_quic_bad_tag(),
        sec_http_auth_challenge(),
        sec_ftp_helo_late(),
        sec_http_connect_variants(),
        sec_http_101_leftover(),
        sec_http2_path_upgrade_hook(),
        sec_gre_undecodable(),
        sec_dtls_fragmented_hello(),
        sec_quic_v2(),
        sec_sctp_bad_vtag(),
        sec_http_subparser_paths(),
        sec_http_connect_plain(),
        sec_smb_compound_andx(),
        sec_smb_nbss_139(),
        sec_sip_tcp_long(),
        sec_smb_andx_skip(),
        sec_sip_tcp_body_skip(),
        sec_http_connect_split_line(),
        sec_http_connect_smtp_guess(),
        sec_dns_limits(),
        sec_socks_ips(),
        sec_dhcp_ips(),
        sec_zeek_fields(),
        sec_ssh_kex_reply(),
        sec_tls_encrypted(),
        sec_quic_1rtt(),
        sec_quic_ja4l(),
        sec_sip_sdp_rtp(),
    ]:
        blob, tmax = _after(blob, tmax)
        out += blob
    with open(outpath, 'wb') as f:
        f.write(out)
    print('Created ' + outpath)


if __name__ == '__main__':
    main()
