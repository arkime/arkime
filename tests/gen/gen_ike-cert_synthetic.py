#!/usr/bin/env python3
"""Regenerate tests/pcap/ike-cert_synthetic.pcap in full.

Eight packets of IKE, for the certificate handling in the isakmp parser:

  1  IKEv1 Main Mode over IPv4, an SA payload then an X.509 certificate
  2  IKEv2 IKE_SA_INIT over IPv4, same shape with the IKEv2 payload numbers
  3  IKEv1 Main Mode over IPv6
  4  IKEv2 IKE_SA_INIT over IPv6
  5  ESP on UDP 4500, the NAT traversal port
  6  ISAKMP on 4500 behind the four zero non-ESP marker, client to server
  7  the same the other way
  8  ESP on 4500 again, with a different SPI

Run from the tests directory:  python3 gen/gen_ike-cert_synthetic.py

The certificates are DER, so they stay as bytes; everything that frames them
is built here.
"""

import socket
import struct
import sys

LINKTYPE = 1
SNAPLEN = 262144

IKE_PORT = 500
NAT_T_PORT = 4500

# ISAKMP versions, as major/minor nibbles
IKE_V1 = 0x10
IKE_V2 = 0x20

# Exchange types
MAIN_MODE = 2        # IKEv1 Identity Protection
IKE_SA_INIT = 34     # IKEv2

# Payload types. IKEv1 and IKEv2 number them differently.
PAYLOAD_NONE = 0x00
PAYLOAD_SA_V1 = 0x01
PAYLOAD_CERT_V1 = 0x06
PAYLOAD_SA_V2 = 0x21
PAYLOAD_CERT_V2 = 0x25

CERT_X509_SIGNATURE = 4

# The MACs the capture uses: one pair for the IPv4 frames, another for IPv6
V4_DMAC = bytes.fromhex('942a6fee8c82')
V4_SMAC = bytes.fromhex('6a70c5aff1f9')
V6_DMAC = bytes.fromhex('ffffffffffff')
V6_SMAC = bytes.fromhex('000000000000')
NAT_CMAC = bytes.fromhex('020000000001')
NAT_SMAC = bytes.fromhex('020000000002')


def csum(data):
    if len(data) & 1:
        data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return (~s) & 0xffff


def udp4(smac, dmac, src, dst, sport, dport, payload):
    sip = socket.inet_aton(src)
    dip = socket.inet_aton(dst)
    ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + 8 + len(payload), 1, 0,
                     64, 17, 0, sip, dip)
    ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
    udp = struct.pack('>HHHH', sport, dport, 8 + len(payload), 0)
    pseudo = sip + dip + struct.pack('>BBH', 0, 17, 8 + len(payload))
    udp = udp[:6] + struct.pack('>H', csum(pseudo + udp + payload)) + udp[8:]
    return dmac + smac + b'\x08\x00' + ip + udp + payload


def udp6(smac, dmac, src, dst, sport, dport, payload):
    sip = socket.inet_pton(socket.AF_INET6, src)
    dip = socket.inet_pton(socket.AF_INET6, dst)
    ip = struct.pack('>IHBB', 6 << 28, 8 + len(payload), 17, 64) + sip + dip
    udp = struct.pack('>HHHH', sport, dport, 8 + len(payload), 0)
    pseudo = sip + dip + struct.pack('>IBBBB', 8 + len(payload), 0, 0, 0, 17)
    udp = udp[:6] + struct.pack('>H', csum(pseudo + udp + payload)) + udp[8:]
    return dmac + smac + b'\x86\xdd' + ip + udp + payload


def payload(nextPayload, body):
    """ISAKMP generic payload header: next type, reserved, length"""
    return struct.pack('>BBH', nextPayload, 0, 4 + len(body)) + body


def isakmp(ispi, rspi, firstPayload, version, exchange, mid, payloads):
    """ISAKMP header, with the length of the whole message filled in"""
    return (bytes.fromhex(ispi) + bytes.fromhex(rspi) +
            struct.pack('>BBBB', firstPayload, version, exchange, 0) +
            struct.pack('>II', mid, 28 + len(payloads)) + payloads)


def sa_v1(nextPayload):
    """IKEv1 SA payload: domain of interpretation IPSEC, situation identity"""
    return payload(nextPayload, struct.pack('>II', 1, 1))


def sa_v2(nextPayload):
    """IKEv2 SA payload holding one proposal, kept as bytes"""
    return payload(nextPayload, bytes.fromhex('0000000801010000'))


def cert(der):
    """Certificate payload: the encoding, then the DER itself"""
    return payload(PAYLOAD_NONE, bytes([CERT_X509_SIGNATURE]) + der)


def esp(spi, sequence, data):
    """Bare ESP, which on 4500 is told from ISAKMP by its non zero first word"""
    return struct.pack('>II', spi, sequence) + data


def non_esp(message):
    """ISAKMP on 4500 is prefixed with four zero bytes so it can't be an SPI"""
    return b'\x00\x00\x00\x00' + message


# The four certificates, each a self signed DER blob with its own serial
CERT_V1_V4 = bytes.fromhex(
    '308201293081d4020900e7fe6cc44427d5fe300d06092a864886f70d01010b0500301c311a301806035504030c11'
    '696b6576312e6578616d706c652e636f6d301e170d3236303230323137343034385a170d32363032303331373430'
    '34385a301c311a301806035504030c11696b6576312e6578616d706c652e636f6d305c300d06092a864886f70d01'
    '01010500034b003048024100aab2bd800893c5adbec9c8e1f513b6e5e3fa38e222b559e8cff26b36c535bfba5e48'
    '5b6e9168b9fdc07d23610bc6a16628708eef5b688d00bc040407a1d091d10203010001300d06092a864886f70d01'
    '010b0500034100798665899a956bb1a25c3783f7f48bd6f0ac171b101f6b8276403918dfbf732e19825f2a9643b0'
    '7a19e498b23fe482375cc8ffa6846996a8bdc4f78c0bd4e23a')
# IKEv2 over IPv4
CERT_V2_V4 = bytes.fromhex(
    '308201293081d4020900cba85d9a334981b1300d06092a864886f70d01010b0500301c311a301806035504030c11'
    '696b6576322e6578616d706c652e636f6d301e170d3236303230323137343034385a170d32363032303331373430'
    '34385a301c311a301806035504030c11696b6576322e6578616d706c652e636f6d305c300d06092a864886f70d01'
    '01010500034b003048024100c35a840561edcf6bbec0a090847508ca57def76463adf53f7578f1798bd4d34e4fdb'
    '120dd5f976bb4ed392ce96a8721ece47e69ee0fe21d5ab9315ffb9c9e38f0203010001300d06092a864886f70d01'
    '010b050003410069a95c7ef00d2907db773dc48cd3a4a19c5e36649e8101e2b6f3b3bad52c389fea8eae0714171b'
    '463c28b511816abf75a09878fd3a052ad22769b31c58b1b5dc')
# IKEv1 over IPv6, a slightly longer certificate
CERT_V1_V6 = bytes.fromhex(
    '308201333081de020900ab57469c81477296300d06092a864886f70d01010b05003021311f301d06035504030c16'
    '696b6576312d697076362e6578616d706c652e636f6d301e170d3236303230323137343034385a170d3236303230'
    '333137343034385a3021311f301d06035504030c16696b6576312d697076362e6578616d706c652e636f6d305c30'
    '0d06092a864886f70d0101010500034b003048024100b88efb1ebed2424499e651d86f2f9a317de395d2514eb960'
    '644b85d6363c714b6d842e84d9f65be6cf05463b8cc110066b6efe27592003940b1d7f986e6410a9020301000130'
    '0d06092a864886f70d01010b0500034100a36d89f08dde595b15dc7028748f830f8b62f1158e70a32f0b77b45858'
    '0c8140464cceb980244c8ccc270fc9eb7dfa03844aa344764458733e3dfdbe59fb4a2a')
# IKEv2 over IPv6
CERT_V2_V6 = bytes.fromhex(
    '308201333081de020900c5f2c6d10670ff49300d06092a864886f70d01010b05003021311f301d06035504030c16'
    '696b6576322d697076362e6578616d706c652e636f6d301e170d3236303230323137343034385a170d3236303230'
    '333137343034385a3021311f301d06035504030c16696b6576322d697076362e6578616d706c652e636f6d305c30'
    '0d06092a864886f70d0101010500034b003048024100c81ba57835370ca986c6c85a569e4f30b4ca71a62d99570a'
    'f05a2709ba54b38474fb1966c65a183544bf132f98cab95c07b991a91f5600e8104eab273d7c6b07020301000130'
    '0d06092a864886f70d01010b0500034100b7d16f8ba11372ac7987d9d303eb568e7932e3c5d1943d24817b8a1f3f'
    '95b92d6feff5ac1111b6c12d6accb3bbb47caaaa67e0c3a5c7eeee21032a64ea2e0591')


def packets():
    return [
        # 1: IKEv1 Main Mode, SA then the certificate
        ((1700000000, 0),
         udp4(V4_SMAC, V4_DMAC, '10.1.1.100', '10.1.1.200', IKE_PORT, IKE_PORT,
              isakmp('1122334455667788', 'aabbccddeeff0011', PAYLOAD_SA_V1,
                     IKE_V1, MAIN_MODE, 0,
                     sa_v1(PAYLOAD_CERT_V1) + cert(CERT_V1_V4)))),

        # 2: IKEv2 IKE_SA_INIT, the same shape with IKEv2 payload numbers
        ((1700001000, 0),
         udp4(V4_SMAC, V4_DMAC, '172.16.0.50', '172.16.0.100', IKE_PORT, IKE_PORT,
              isakmp('9988776655443322', '123456789abcdef0', PAYLOAD_SA_V2,
                     IKE_V2, IKE_SA_INIT, 1,
                     sa_v2(PAYLOAD_CERT_V2) + cert(CERT_V2_V4)))),

        # 3: IKEv1 over IPv6
        ((1700002000, 0),
         udp6(V6_SMAC, V6_DMAC, '2001:db8::100', '2001:db8::200', IKE_PORT, IKE_PORT,
              isakmp('aabbccdd11223344', '5566778899aabbcc', PAYLOAD_SA_V1,
                     IKE_V1, MAIN_MODE, 0,
                     sa_v1(PAYLOAD_CERT_V1) + cert(CERT_V1_V6)))),

        # 4: IKEv2 over IPv6
        ((1700003000, 0),
         udp6(V6_SMAC, V6_DMAC, '2001:db8::50', '2001:db8::100', IKE_PORT, IKE_PORT,
              isakmp('ddeeff0011223344', '5566778899aabbcc', PAYLOAD_SA_V2,
                     IKE_V2, IKE_SA_INIT, 1,
                     sa_v2(PAYLOAD_CERT_V2) + cert(CERT_V2_V6)))),

        # 5: ESP on the NAT traversal port
        ((1700004000, 0),
         udp4(NAT_CMAC, NAT_SMAC, '10.55.0.1', '10.55.0.2', 51000, NAT_T_PORT,
              esp(0xdeadbeef, 1, b'\xaa' * 24))),

        # 6: ISAKMP behind the non-ESP marker, client to server
        ((1700004000, 1000),
         udp4(NAT_CMAC, NAT_SMAC, '10.55.0.1', '10.55.0.2', 51000, NAT_T_PORT,
              non_esp(isakmp('1111111111111111', '2222222222222222',
                             PAYLOAD_NONE, IKE_V1, MAIN_MODE, 0, b'')))),

        # 7: and the answer
        ((1700004000, 2000),
         udp4(NAT_SMAC, NAT_CMAC, '10.55.0.2', '10.55.0.1', NAT_T_PORT, 51000,
              non_esp(isakmp('1111111111111111', '2222222222222222',
                             PAYLOAD_NONE, IKE_V1, MAIN_MODE, 0, b'')))),

        # 8: ESP again, different SPI and sequence
        ((1700004000, 3000),
         udp4(NAT_CMAC, NAT_SMAC, '10.55.0.1', '10.55.0.2', 51000, NAT_T_PORT,
              esp(0xcafebabe, 2, b'\xbb' * 24))),
    ]


def main():
    outpath = sys.argv[1] if len(sys.argv) > 1 else 'pcap/ike-cert_synthetic.pcap'
    out = struct.pack('<IHHiIII', 0xa1b2c3d4, 2, 4, 0, 0, SNAPLEN, LINKTYPE)
    for (sec, usec), pkt in packets():
        out += struct.pack('<IIII', sec, usec, len(pkt), len(pkt)) + pkt
    with open(outpath, 'wb') as f:
        f.write(out)
    print('Created ' + outpath)


if __name__ == '__main__':
    main()
