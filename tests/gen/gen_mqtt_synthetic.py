#!/usr/bin/env python3
"""Regenerate tests/pcap/mqtt_synthetic.pcap in full.

Layout:
  - LEGACY blob: packets 1-47 (original mqtt sessions, raw-IPv4 linktype 228)
  - mqtt_unsub (7 packets)
  - mqtt_oversized_pub (9 packets)
  - mqtt_too_long (2 sessions, 22 packets)
  - mqtt_v5_will (3 sessions, an MQTT 5.0 will, an unknown level and bad lengths)

Run from the tests directory:  python3 gen/gen_mqtt_synthetic.py
Each section function below documents the session(s) it generates.
"""

import struct
import sys

# Packets accumulated before per-session generator code existed
# (zlib-compressed pcap prefix, including the 24-byte global header)
# Packets that predate the per-session generator code. They were a base64
# zlib blob, converted to hex by gen/pcap2py.py so each one can be edited.
LEGACY_LINKTYPE = 228
LEGACY_SNAPLEN = 65535


def rec(sec, usec, data, origlen=None):
    """One pcap record. origlen differs from len(data) only when the
    packet was captured truncated."""
    return (struct.pack("<IIII", sec, usec, len(data),
                        len(data) if origlen is None else origlen) + data)


def legacy_01_link228():
    """linktype 228, 47 packets"""
    return [
        rec(1700000000, 0, bytes.fromhex(
            "45000028000100004006aeb9c0a8010a0a000064d431075b000003e8000007d050022000dc870000"
        )),
        rec(1700000000, 50000, bytes.fromhex(
            "45000028000100004006aeb90a000064c0a8010a075bd431000007d0000003e950122000dc760000"
        )),
        rec(1700000000, 100000, bytes.fromhex(
            "45000028000100004006aeb9c0a8010a0a000064d431075b000003e9000007d150102000dc770000"
        )),
        rec(1700000001, 100000, bytes.fromhex(
            "45000052000100004006ae8fc0a8010a0a000064d431075b000003e9000007d150182000b24b0000102800044d515454"
            "04c2003c000a73656e736f722d303031000561646d696e0009736563726574313233"
        )),
        rec(1700000001, 150000, bytes.fromhex(
            "45000028000100004006aeb90a000064c0a8010a075bd431000007d10000041350102000dc4d0000"
        )),
        rec(1700000002, 150000, bytes.fromhex(
            "45000045000100004006ae9cc0a8010a0a000064d431075b00000413000007d150182000ab940000821b000100097365"
            "6e736f72732f2300000a636f6d6d616e64732f2b01"
        )),
        rec(1700000002, 200000, bytes.fromhex(
            "45000028000100004006aeb90a000064c0a8010a075bd431000007d10000043050102000dc300000"
        )),
        rec(1700000003, 200000, bytes.fromhex(
            "45000043000100004006ae9ec0a8010a0a000064d431075b00000430000007d150182000f9d600003019001373656e73"
            "6f72732f74656d706572617475726532352e35"
        )),
        rec(1700000003, 250000, bytes.fromhex(
            "45000028000100004006aeb90a000064c0a8010a075bd431000007d10000044b50102000dc150000"
        )),
        rec(1700000004, 250000, bytes.fromhex(
            "45000041000100004006aea0c0a8010a0a000064d431075b0000044b000007d150182000db5e00003217001073656e73"
            "6f72732f68756d69646974790002363025"
        )),
        rec(1700000004, 300000, bytes.fromhex(
            "45000028000100004006aeb90a000064c0a8010a075bd431000007d10000046450102000dbfc0000"
        )),
        rec(1700000010, 0, bytes.fromhex(
            "45000028000100004006aeafc0a801140a000064ad9c075b000003e8000007d05002200003130000"
        )),
        rec(1700000010, 50000, bytes.fromhex(
            "45000028000100004006aeaf0a000064c0a80114075bad9c000007d0000003e95012200003020000"
        )),
        rec(1700000010, 100000, bytes.fromhex(
            "45000028000100004006aeafc0a801140a000064ad9c075b000003e9000007d15010200003030000"
        )),
        rec(1700000011, 100000, bytes.fromhex(
            "45000069000100004006ae6ec0a801140a000064ad9c075b000003e9000007d150182000cceb0000103f00064d514973"
            "64700316003c000d6c65676163792d64657669636500147374617475732f6c65676163792d646576696365000c646973"
            "636f6e6e6563746564"
        )),
        rec(1700000011, 150000, bytes.fromhex(
            "45000028000100004006aeaf0a000064c0a80114075bad9c000007d10000042a5010200002c20000"
        )),
        rec(1700000012, 150000, bytes.fromhex(
            "45000046000100004006ae91c0a801140a000064ad9c075b0000042a000007d150182000b6dc0000321c000d64617461"
            "2f72656164696e677300017b2274656d70223a32327d"
        )),
        rec(1700000012, 200000, bytes.fromhex(
            "45000028000100004006aeaf0a000064c0a80114075bad9c000007d1000004485010200002a40000"
        )),
        rec(1700000020, 0, bytes.fromhex(
            "45000028000100004006aea5c0a8011e0a0000648235075b000003e8000007d0500220002e700000"
        )),
        rec(1700000020, 50000, bytes.fromhex(
            "45000028000100004006aea50a000064c0a8011e075b8235000007d0000003e9501220002e5f0000"
        )),
        rec(1700000020, 100000, bytes.fromhex(
            "45000028000100004006aea5c0a8011e0a0000648235075b000003e9000007d1501020002e600000"
        )),
        rec(1700000021, 100000, bytes.fromhex(
            "45000054000100004006ae79c0a8011e0a0000648235075b000003e9000007d1501820003b440000102a00044d515454"
            "0482003c0010696f742d676174657761792d77657374000c676174657761795f75736572"
        )),
        rec(1700000021, 150000, bytes.fromhex(
            "45000028000100004006aea50a000064c0a8011e075b8235000007d100000415501020002e340000"
        )),
        rec(1700000022, 150000, bytes.fromhex(
            "4500005b000100004006ae72c0a8011e0a0000648235075b00000415000007d1501820007d37000082310001000f6661"
            "63746f72792f6c696e65312f2300000f666163746f72792f6c696e65322f23000008616c657274732f2b00"
        )),
        rec(1700000022, 200000, bytes.fromhex(
            "45000028000100004006aea50a000064c0a8011e075b8235000007d100000448501020002e010000"
        )),
        rec(1700000023, 200000, bytes.fromhex(
            "45000036000100004006ae97c0a8011e0a0000648235075b00000448000007d15018200021570000a20c00020008616c"
            "657274732f2b"
        )),
        rec(1700000023, 250000, bytes.fromhex(
            "45000028000100004006aea50a000064c0a8011e075b8235000007d100000456501020002df30000"
        )),
        rec(1700000030, 0, bytes.fromhex(
            "45000028000100004006ae9bc0a801280a00006456ce075b000003e8000007d05002200059cd0000"
        )),
        rec(1700000030, 50000, bytes.fromhex(
            "45000028000100004006ae9b0a000064c0a80128075b56ce000007d0000003e95012200059bc0000"
        )),
        rec(1700000030, 100000, bytes.fromhex(
            "45000028000100004006ae9bc0a801280a00006456ce075b000003e9000007d15010200059bd0000"
        )),
        rec(1700000031, 100000, bytes.fromhex(
            "45000044000100004006ae7fc0a801280a00006456ce075b000003e9000007d150182000ea950000101a00044d515454"
            "0402003c000e616e6f6e2d7075626c6973686572"
        )),
        rec(1700000031, 150000, bytes.fromhex(
            "45000028000100004006ae9b0a000064c0a80128075b56ce000007d1000004055010200059a10000"
        )),
        rec(1700000032, 150000, bytes.fromhex(
            "45000044000100004006ae7fc0a801280a00006456ce075b00000405000007d1501820005a920000301a000b7075626c"
            "69632f6e657773627265616b696e67206e657773"
        )),
        rec(1700000032, 200000, bytes.fromhex(
            "45000028000100004006ae9b0a000064c0a80128075b56ce000007d1000004215010200059850000"
        )),
        rec(1700000033, 200000, bytes.fromhex(
            "4500003f000100004006ae84c0a801280a00006456ce075b00000421000007d150182000236600003015000e7075626c"
            "69632f7765617468657273756e6e79"
        )),
        rec(1700000033, 250000, bytes.fromhex(
            "45000028000100004006ae9b0a000064c0a80128075b56ce000007d10000043850102000596e0000"
        )),
        rec(1700000034, 250000, bytes.fromhex(
            "45000040000100004006ae83c0a801280a00006456ce075b00000438000007d150182000ccdc00003216000d7075626c"
            "69632f73746f636b7300017570203225"
        )),
        rec(1700000034, 300000, bytes.fromhex(
            "45000028000100004006ae9b0a000064c0a80128075b56ce000007d1000004505010200059560000"
        )),
        rec(1700000040, 0, bytes.fromhex(
            "45000028000100004006ae91c0a801320a0000642b67075b000003e8000007d050022000852a0000"
        )),
        rec(1700000040, 50000, bytes.fromhex(
            "45000028000100004006ae910a000064c0a80132075b2b67000007d0000003e95012200085190000"
        )),
        rec(1700000040, 100000, bytes.fromhex(
            "45000028000100004006ae91c0a801320a0000642b67075b000003e9000007d150102000851a0000"
        )),
        rec(1700000041, 100000, bytes.fromhex(
            "4500005b000100004006ae5ec0a801320a0000642b67075b000003e9000007d15018200052580000103100044d515454"
            "05c2003c00000c6d717474352d636c69656e74000b6d6f6465726e5f7573657200096d7174743570617373"
        )),
        rec(1700000041, 150000, bytes.fromhex(
            "45000028000100004006ae910a000064c0a80132075b2b67000007d10000041c5010200084e70000"
        )),
        rec(1700000042, 150000, bytes.fromhex(
            "45000049000100004006ae70c0a801320a0000642b67075b0000041c000007d1501820007c190000821f000100000b76"
            "352f636f6d6d616e647300000b76352f6576656e74732f2300"
        )),
        rec(1700000042, 200000, bytes.fromhex(
            "45000028000100004006ae910a000064c0a80132075b2b67000007d10000043d5010200084c60000"
        )),
        rec(1700000043, 200000, bytes.fromhex(
            "45000050000100004006ae69c0a801320a0000642b67075b0000043d000007d15018200076a000003226000c76352f74"
            "656c656d657472790002007b22637075223a34352c226d656d223a323034387d"
        )),
        rec(1700000043, 250000, bytes.fromhex(
            "45000028000100004006ae910a000064c0a80132075b2b67000007d10000046550102000849e0000"
        )),
    ]


LEGACY_SECTIONS = [
    legacy_01_link228,
]


def legacy():
    """The old LEGACY blob, byte for byte"""
    out = struct.pack("<IHHiIII", 0xa1b2c3d4, 2, 4, 0, 0, LEGACY_SNAPLEN, LEGACY_LINKTYPE)
    for section in LEGACY_SECTIONS:
        for record in section():
            out += record
    return out


def sec_mqtt_unsub():
    # Append an MQTT UNSUBSCRIBE regression session to mqtt_synthetic.pcap
    # 
    # Session (192.168.1.60:55556 -> 10.0.0.100:1883):
    #   SYN, SYN-ACK, ACK, CONNECT (v3.1.1), ACK, UNSUBSCRIBE with TWO topic
    #   filters ("unsub/first", "unsub/second"), ACK.
    # 


    CLI_IP = '192.168.1.60'
    SRV_IP = '10.0.0.100'
    CLI_PORT = 55556
    SRV_PORT = 1883
    TS_START = 1700000050.0

    # Same CONNECT payload as existing sessions (MQTT 3.1.1, clientid iot-gateway-west)
    CONNECT = bytes.fromhex('102a00044d5154540482003c0010696f742d676174657761792d77657374000c676174657761795f75736572')


    def mqtt_unsubscribe(pktid, topics):
        payload = struct.pack('>H', pktid)
        for t in topics:
            payload += struct.pack('>H', len(t)) + t.encode()
        # No per-topic QoS byte in UNSUBSCRIBE (unlike SUBSCRIBE)
        assert len(payload) < 128
        return bytes([0xa2, len(payload)]) + payload


    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff


    def ip_tcp(src, dst, sport, dport, seq, ack, flags, payload=b''):
        iplen = 20 + 20 + len(payload)
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 1, 0, 64, 6, 0,
                         bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        tcp = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, 0x50, flags, 8192, 0, 0)
        pseudo = ip[12:20] + struct.pack('>BBH', 0, 6, 20 + len(payload))
        tcp = tcp[:16] + struct.pack('>H', csum(pseudo + tcp + payload)) + tcp[18:]
        return ip + tcp + payload  # linktype 228 = raw IPv4


    def build():
        cseq, sseq = 0x1000, 0x2000
        pkts = []

        def add(p):
            pkts.append(p)

        add(ip_tcp(CLI_IP, SRV_IP, CLI_PORT, SRV_PORT, cseq, 0, 0x02))            # SYN
        add(ip_tcp(SRV_IP, CLI_IP, SRV_PORT, CLI_PORT, sseq, cseq + 1, 0x12))     # SYN-ACK
        cseq += 1
        sseq += 1
        add(ip_tcp(CLI_IP, SRV_IP, CLI_PORT, SRV_PORT, cseq, sseq, 0x10))         # ACK
        add(ip_tcp(CLI_IP, SRV_IP, CLI_PORT, SRV_PORT, cseq, sseq, 0x18, CONNECT))
        cseq += len(CONNECT)
        add(ip_tcp(SRV_IP, CLI_IP, SRV_PORT, CLI_PORT, sseq, cseq, 0x10))         # ACK
        unsub = mqtt_unsubscribe(5, ['unsub/first', 'unsub/second'])
        add(ip_tcp(CLI_IP, SRV_IP, CLI_PORT, SRV_PORT, cseq, sseq, 0x18, unsub))
        cseq += len(unsub)
        add(ip_tcp(SRV_IP, CLI_IP, SRV_PORT, CLI_PORT, sseq, cseq, 0x10))         # ACK

        out = b''
        ts = TS_START
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05

        return out
    return build()


def sec_mqtt_oversized_pub():
    # Append an MQTT oversized-PUBLISH regression session to mqtt_synthetic.pcap
    # 
    # Session (192.168.1.61:55557 -> 10.0.0.100:1883):
    #   SYN, SYN-ACK, ACK, CONNECT (v3.1.1), ACK, then a PUBLISH whose variable
    #   header (2-byte topic len + 8190-byte topic = 8192 = bufMax) is exactly
    #   bufMax, so with its 3 byte fixed header the message is bufMax + 3.
    #   Expect the topic to be recorded, split across two segments.


    CLI_IP = '192.168.1.61'
    SRV_IP = '10.0.0.100'
    CLI_PORT = 55557
    SRV_PORT = 1883
    TS_START = 1700000100.0

    # Same CONNECT payload as existing sessions (MQTT 3.1.1, clientid iot-gateway-west)
    CONNECT = bytes.fromhex('102a00044d5154540482003c0010696f742d676174657761792d77657374000c676174657761795f75736572')


    def mqtt_oversized_publish():
        # topic length 8190 -> headerNeeded = 2 + 8190 = 8192 (== bufMax, passes)
        # remainingLen = 8192, fixed header = 1 + 2 varint = 3 bytes, total 8195
        topic = b'oversize/' + b't' * 8181  # 8190 bytes
        remaining_len = 2 + len(topic)
        assert remaining_len == 8192
        varint = bytes([remaining_len % 128 | 0x80, remaining_len // 128])
        return bytes([0x30]) + varint + struct.pack('>H', len(topic)) + topic


    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff


    def ip_tcp(src, dst, sport, dport, seq, ack, flags, payload=b''):
        iplen = 20 + 20 + len(payload)
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 1, 0, 64, 6, 0,
                         bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        tcp = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, 0x50, flags, 8192, 0, 0)
        pseudo = ip[12:20] + struct.pack('>BBH', 0, 6, 20 + len(payload))
        tcp = tcp[:16] + struct.pack('>H', csum(pseudo + tcp + payload)) + tcp[18:]
        return ip + tcp + payload  # linktype 228 = raw IPv4


    def build():
        cseq, sseq = 0x3000, 0x4000
        pkts = []

        def add(p):
            pkts.append(p)

        add(ip_tcp(CLI_IP, SRV_IP, CLI_PORT, SRV_PORT, cseq, 0, 0x02))            # SYN
        add(ip_tcp(SRV_IP, CLI_IP, SRV_PORT, CLI_PORT, sseq, cseq + 1, 0x12))     # SYN-ACK
        cseq += 1
        sseq += 1
        add(ip_tcp(CLI_IP, SRV_IP, CLI_PORT, SRV_PORT, cseq, sseq, 0x10))         # ACK
        add(ip_tcp(CLI_IP, SRV_IP, CLI_PORT, SRV_PORT, cseq, sseq, 0x18, CONNECT))
        cseq += len(CONNECT)
        add(ip_tcp(SRV_IP, CLI_IP, SRV_PORT, CLI_PORT, sseq, cseq, 0x10))         # ACK
        publish = mqtt_oversized_publish()
        assert len(publish) == 8195
        add(ip_tcp(CLI_IP, SRV_IP, CLI_PORT, SRV_PORT, cseq, sseq, 0x18, publish[:4096]))
        cseq += 4096
        add(ip_tcp(SRV_IP, CLI_IP, SRV_PORT, CLI_PORT, sseq, cseq, 0x10))         # ACK
        add(ip_tcp(CLI_IP, SRV_IP, CLI_PORT, SRV_PORT, cseq, sseq, 0x18, publish[4096:]))
        cseq += len(publish) - 4096
        add(ip_tcp(SRV_IP, CLI_IP, SRV_PORT, CLI_PORT, sseq, cseq, 0x10))         # ACK

        out = b''
        ts = TS_START
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05

        return out
    return build()


def sec_mqtt_too_long():
    # Append MQTT message-too-long regression sessions to mqtt_synthetic.pcap
    #
    # Session (192.168.1.62:55558 -> 10.0.0.100:1883):
    #   CONNECT then a PUBLISH whose topic (8200 bytes) is larger than bufMax.
    # Session (192.168.1.63:55559 -> 10.0.0.100:1883):
    #   CONNECT then a SUBSCRIBE whose remaining length (9000) is larger than bufMax.
    # Both expect the mqtt:message-too-long tag.

    SRV_IP = '10.0.0.100'
    SRV_PORT = 1883
    TS_START = 1700000200.0

    CONNECT = bytes.fromhex('102a00044d5154540482003c0010696f742d676174657761792d77657374000c676174657761795f75736572')


    def varint(n):
        out = b''
        while True:
            b = n % 128
            n //= 128
            out += bytes([b | 0x80 if n else b])
            if not n:
                return out


    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff


    def ip_tcp(src, dst, sport, dport, seq, ack, flags, payload=b''):
        iplen = 20 + 20 + len(payload)
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, iplen, 1, 0, 64, 6, 0,
                         bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        tcp = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, 0x50, flags, 8192, 0, 0)
        pseudo = ip[12:20] + struct.pack('>BBH', 0, 6, 20 + len(payload))
        tcp = tcp[:16] + struct.pack('>H', csum(pseudo + tcp + payload)) + tcp[18:]
        return ip + tcp + payload  # linktype 228 = raw IPv4


    def session(cli_ip, cli_port, ts, message):
        cseq, sseq = 0x5000, 0x6000
        pkts = []
        pkts.append(ip_tcp(cli_ip, SRV_IP, cli_port, SRV_PORT, cseq, 0, 0x02))          # SYN
        pkts.append(ip_tcp(SRV_IP, cli_ip, SRV_PORT, cli_port, sseq, cseq + 1, 0x12))   # SYN-ACK
        cseq += 1
        sseq += 1
        pkts.append(ip_tcp(cli_ip, SRV_IP, cli_port, SRV_PORT, cseq, sseq, 0x10))       # ACK
        pkts.append(ip_tcp(cli_ip, SRV_IP, cli_port, SRV_PORT, cseq, sseq, 0x18, CONNECT))
        cseq += len(CONNECT)
        pkts.append(ip_tcp(SRV_IP, cli_ip, SRV_PORT, cli_port, sseq, cseq, 0x10))       # ACK
        for i in range(0, len(message), 4096):
            chunk = message[i:i + 4096]
            pkts.append(ip_tcp(cli_ip, SRV_IP, cli_port, SRV_PORT, cseq, sseq, 0x18, chunk))
            cseq += len(chunk)
            pkts.append(ip_tcp(SRV_IP, cli_ip, SRV_PORT, cli_port, sseq, cseq, 0x10))   # ACK

        out = b''
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05
        return out


    topic = b'toolong/' + b't' * 8192
    publish = b'\x30' + varint(2 + len(topic)) + struct.pack('>H', len(topic)) + topic

    filt = b'toolong/' + b'f' * 8987
    body = struct.pack('>H', 1) + struct.pack('>H', len(filt)) + filt + b'\x00'
    assert len(body) == 9000
    subscribe = b'\x82' + varint(len(body)) + body

    out = session('192.168.1.62', 55558, TS_START, publish)
    out += session('192.168.1.63', 55559, TS_START + 10, subscribe)
    return out


def sec_mqtt_v5_will():
    # Append MQTT sessions to mqtt_synthetic.pcap (raw IPv4 linktype, server 10.0.0.100:1883):
    #   192.168.1.64:55560 an MQTT 5.0 CONNECT with a retained QoS 1 will that has will
    #     properties, then a PUBLISH and DISCONNECT. Expect mqtt.flags hasWill and willRetain
    #     and mqtt.topic devices/v5/status
    #   192.168.1.65:55561 a CONNECT with protocol level 6, then a remaining length with five
    #     bytes. Expect mqtt.version unknown and the tag mqtt:bad-varint
    #   192.168.1.66:55562 a PUBLISH whose topic is longer than the message, expect the tag
    #     mqtt:bad-publish
    SRV_IP = '10.0.0.100'
    SRV_PORT = 1883
    TS_START = 1700000300.0

    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff

    def ip_tcp(src, dst, sport, dport, seq, ack, flags, payload=b''):
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 40 + len(payload), 1, 0, 64, 6, 0,
                         bytes(map(int, src.split('.'))), bytes(map(int, dst.split('.'))))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        tcp = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, 0x50, flags, 8192, 0, 0)
        pseudo = ip[12:20] + struct.pack('>BBH', 0, 6, 20 + len(payload))
        tcp = tcp[:16] + struct.pack('>H', csum(pseudo + tcp + payload)) + tcp[18:]
        return ip + tcp + payload

    def string(s):
        return struct.pack('>H', len(s)) + s

    def session(cli_ip, cli_port, ts, messages):
        cseq, sseq = 0x7000, 0x8000
        pkts = [ip_tcp(cli_ip, SRV_IP, cli_port, SRV_PORT, cseq, 0, 0x02),
                ip_tcp(SRV_IP, cli_ip, SRV_PORT, cli_port, sseq, cseq + 1, 0x12)]
        cseq += 1
        sseq += 1
        pkts.append(ip_tcp(cli_ip, SRV_IP, cli_port, SRV_PORT, cseq, sseq, 0x10))
        for m in messages:
            pkts.append(ip_tcp(cli_ip, SRV_IP, cli_port, SRV_PORT, cseq, sseq, 0x18, m))
            cseq += len(m)
            pkts.append(ip_tcp(SRV_IP, cli_ip, SRV_PORT, cli_port, sseq, cseq, 0x10))
        out = b''
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05
        return out

    def connect(level, flags, props, payload):
        body = string(b'MQTT') + bytes([level, flags]) + struct.pack('>H', 60) + props + payload
        return bytes([0x10, len(body)]) + body

    v5 = connect(5, 0xee, bytes([5, 0x11]) + struct.pack('>I', 3600),
                 string(b'v5-will-client') + bytes([5, 0x18]) + struct.pack('>I', 30) +
                 string(b'devices/v5/status') + string(b'offline') + string(b'v5user') + string(b'v5pass'))
    publish = string(b'devices/v5/temp') + b'\x00' + b'21.5'
    out = session('192.168.1.64', 55560, TS_START, [v5, bytes([0x30, len(publish)]) + publish, b'\xe0\x00'])
    v6 = connect(6, 0x02, b'', string(b'v6-client'))
    out += session('192.168.1.65', 55561, TS_START + 10, [v6, b'\x30\xff\xff\xff\xff\x01'])
    v4 = connect(4, 0x02, b'', string(b'bad-publish-client'))
    out += session('192.168.1.66', 55562, TS_START + 20, [v4, b'\x30\x05\x00\x10abc'])
    return out


def main():
    outpath = sys.argv[1] if len(sys.argv) > 1 else 'pcap/mqtt_synthetic.pcap'
    out = legacy()
    out += sec_mqtt_unsub()
    out += sec_mqtt_oversized_pub()
    out += sec_mqtt_too_long()
    out += sec_mqtt_v5_will()
    with open(outpath, 'wb') as f:
        f.write(out)
    print('Created ' + outpath)


if __name__ == '__main__':
    main()
