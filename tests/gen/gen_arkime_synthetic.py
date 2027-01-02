#!/usr/bin/env python3
"""Regenerate tests/pcap/arkime_synthetic.pcap in full.

The OT protocol sessions (Modbus, DNP3, BACnet, EtherNet/IP, CIP, C12.22,
PTP, Synchrophasor, S7comm) were moved to gen_ot_synthetic.py so every OT
protocol lives in one pcap.

The tunnel and encapsulation sessions (GRE, VXLAN, GENEVE, GTP, ERSPAN, NSH,
MPLS, PPPoE, AH, Cisco metadata) were moved to gen_tunnel_synthetic.py the same way.

Layout:
  - LEGACY blob: packets 1-708 accumulated before per-session generator code
    (converted from base64 to per-flow hex sections by gen/pcap2py.py; the
    S7comm-plus PDU in the S7 session had a data length that didn't match the
    PDU, which is fixed here)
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
  - sip_sdp_rtp (15 sessions, SIP SDP bodies over UDP and TCP, RTP with loss, reorder, jitter, duplicates and a restart, RTCP, STUN then RTP)
  - tls_hello_small_records (2 sessions, 18 packets)
  - zeek_trace_fixes (15 sessions, IRC, Transfer-Encoding lists, NTP control and private,
    DNS with two or no questions and server only TCP, SSLv2, DTLS fragments, SMTP banner,
    SOCKS5 IPv6)
  - dhcpv6_leases (3 sessions, 5 packets, IA_NA, IA_TA and IA_PD leases, one relayed)
  - malcolm_parser_fixes (19 sessions, SMTP and FTP without banners, DCE/RPC alter context,
    HSRP hello, short form Kerberos, RADIUS CoA, MySQL greeting only, bare RDP, older QUIC
    versions, MPLS pseudowire)
  - classifier_rejects (7 sessions, high bit bytes that aren't SSLv2 on TLS sessions, MPLS
    pseudowires with and without a control word, FTP and LMTP banners that name smtp or lmtp)
  - sslv2_resumed (1 session, a capture with only the server's SSLv2 ServerHello resuming a session)
  - rdp_mcs_client_core (2 sessions, MCS Connect Initial with GCC client core data)
  - esis (3 sessions, ES-IS hellos and a redirect over 802.3 LLC)
  - gquic_q046 (1 session, a Q046 long header Initial with a CHLO)
  - misc_classifiers (14 sessions, misc.c classifiers and an RDP-UDP SYN)
  - dtls_alpn (2 sessions, DTLS client hellos with ALPN)
  - stun_turn_ipv6 (1 session, TURN over IPv6 with IPv6 addresses)
  - websocket_lengths (2 sessions, 16 and 64 bit frame lengths)
  - ikev1_auth_methods (1 session, IKEv1 transforms for each auth method, quick and new group mode)
  - krb5_error_names (1 session, a KRB-ERROR with the client realm and name)
  - http_proxy_split (1 session, an absolute URL and split proxy auth headers)
  - http2_padded (1 session, padded HEADERS, PUSH_PROMISE and DATA)
  - smtp_charsets (1 session, encoded word subjects in four charsets)
  - dtls_server_hellos (2 sessions, DTLS 1.3 and 1.2 server hellos for JA4S)
  - ja4ts_rst (1 session, a retransmitted SYN-ACK then a server reset)
  - ja4h_edges (1 session, a cookie without = and an Accept-Language of *)
  - dhcp_ja4d_edges (5 sessions, DHCP and DHCPv6 options and message types for JA4D)
  - ntp_ja4n_edges (1 session, a negative poll and one second root delay for JA4N)
  - krb5_rc4_ticket (1 session, a Kerberoasting style TGS exchange whose ticket is rc4-hmac)
  - tls_client_server_hello (1 session, a client whose first record is a ServerHello)
  - claimed_ip (3 sessions, X-Forwarded-For and Host ips listed in tests/ip.wise, for claimed-ip.t)
  - sctp_restart (3 sessions, a spoofed INIT, a real restart and a spoofed INIT the server answers)
  - ssh_kexinit_repeat (1 session, each side sends a second KEXINIT)
  - tls_hrr (2 sessions, 46 packets)
  - ntp_odd (1 session, a short payload then odd NTP headers, each 48+ byte one gets a JA4N)
  - ntp_ms_sntp (1 session, a Windows MS-SNTP request and response with ExtendedAuthenticators)
  - ntp_v5 (1 session, a draft NTPv5 request and response with Server Information)
  - ids_gaps (30 sessions, parser fixes and fields for gaps in what Arkime decoded)
  - pki_bodies (9 sessions, certificates, CRLs and OCSP over plain HTTP for http.bodymagic)
  - number_limits (2 sessions, an SMTP BDAT size over 32 bits and NTP precisions too small to shift by)

Run from the tests directory:  python3 gen/gen_arkime_synthetic.py
main() shifts every section after the legacy() blob so file timestamps never run backwards
(each section keeps its own relative timing); otherwise Zeek and Arkime expire the sessions packet by packet.
Each section function below documents the session(s) it generates.
"""

import base64
import socket
import struct
import sys
import uuid
import zlib

# Packets accumulated before per-session generator code existed
# (zlib-compressed pcap prefix, including the 24-byte global header)
# Packets that predate the per-session generator code. They were a base64
# zlib blob, converted to hex by gen/pcap2py.py so each one can be edited.
LEGACY_LINKTYPE = 1
LEGACY_SNAPLEN = 65535


def rec(sec, usec, data, origlen=None):
    """One pcap record. origlen differs from len(data) only when the
    packet was captured truncated."""
    return (struct.pack("<IIII", sec, usec, len(data),
                        len(data) if origlen is None else origlen) + data)


def sec_http_01():
    """HTTP over TCP: GET /certsrv/ HTTP/1.1 then HTTP/1.1 401 Unauthorized"""
    session = TCPSession('10.0.1.1', '10.0.1.2', 50001, 80, 1700000100,
                         usec=10000, step=0.01, macs=MACS_SECOND,
                         window=65535, ipid=0x1234, swapMacs=False)
    return (session.handshake()
            + session.client(b'GET /certsrv/ HTTP/1.1\r\n'
                             b'Host: ca.example.com\r\n'
                             b'User-Agent: Mozilla/5.0\r\n'
                             b'\r\n')
            + session.ack(SERVER)
            + session.server(b'HTTP/1.1 401 Unauthorized\r\n'
                             b'Content-Type: text/html\r\n'
                             b'Content-Length: 15\r\n'
                             b'Server: Microsoft-IIS/10.0\r\n'
                             b'\r\n'
                             b'<html>ok</html>')
            + session.ack()
            + session.shutdown())


def sec_http_02():
    """HTTP over TCP: GET /certsrv/certfnsh.asp HTTP/1.1 then HTTP/1.1 200 OK"""
    session = TCPSession('2001:db8::1', '2001:db8::2', 50002, 80, 1700000100,
                         usec=100000, step=0.01, macs=MACS_SECOND,
                         window=65535, ipv6=True, swapMacs=False)
    return (session.handshake()
            + session.client(b'GET /certsrv/certfnsh.asp HTTP/1.1\r\n'
                             b'Host: ca.example.com\r\n'
                             b'User-Agent: Mozilla/5.0\r\n'
                             b'\r\n')
            + session.ack(SERVER)
            + session.server(b'HTTP/1.1 200 OK\r\n'
                             b'Content-Type: text/html\r\n'
                             b'Content-Length: 15\r\n'
                             b'Server: Microsoft-IIS/10.0\r\n'
                             b'\r\n'
                             b'<html>ok</html>')
            + session.ack()
            + session.shutdown())


def sec_http_03():
    """HTTP over TCP: POST /certsrv/certfnsh.asp HTTP/1.1 then HTTP/1.1 200 OK"""
    session = TCPSession('10.0.1.3', '10.0.1.4', 50003, 80, 1700000100,
                         usec=190000, step=0.01, macs=MACS_SECOND,
                         window=65535, ipid=0x1234, swapMacs=False)
    return (session.handshake()
            + session.client(b'POST /certsrv/certfnsh.asp HTTP/1.1\r\n'
                             b'Host: ca.example.com\r\n'
                             b'Content-Type: application/x-www-form-urlencoded\r\n'
                             b'Content-Length: 46\r\n'
                             b'User-Agent: Mozilla/5.0\r\n'
                             b'\r\n'
                             b'Mode=newreq&CertRequest=...&TargetStoreFlags=0')
            + session.ack(SERVER)
            + session.server(b'HTTP/1.1 200 OK\r\n'
                             b'Content-Type: text/html\r\n'
                             b'Content-Length: 15\r\n'
                             b'Server: Microsoft-IIS/10.0\r\n'
                             b'\r\n'
                             b'<html>ok</html>')
            + session.ack()
            + session.shutdown())


def sec_http_04():
    """HTTP over TCP: GET /certsrv/certrqxt.asp HTTP/1.1 then HTTP/1.1 200 OK"""
    session = TCPSession('10.0.1.5', '10.0.1.6', 50004, 80, 1700000100,
                         usec=280000, step=0.01, macs=MACS_SECOND,
                         window=65535, ipid=0x1234, swapMacs=False)
    return (session.handshake()
            + session.client(b'GET /certsrv/certrqxt.asp HTTP/1.1\r\n'
                             b'Host: ca.example.com\r\n'
                             b'User-Agent: Mozilla/5.0\r\n'
                             b'\r\n')
            + session.ack(SERVER)
            + session.server(b'HTTP/1.1 200 OK\r\n'
                             b'Content-Type: text/html\r\n'
                             b'Content-Length: 15\r\n'
                             b'Server: Microsoft-IIS/10.0\r\n'
                             b'\r\n'
                             b'<html>ok</html>')
            + session.ack()
            + session.shutdown())


def sec_http_05():
    """HTTP over TCP: GET /CERTSRV/certrqma.asp HTTP/1.1 then HTTP/1.1 200 OK"""
    session = TCPSession('10.0.1.7', '10.0.1.8', 50005, 80, 1700000100,
                         usec=370000, step=0.01, macs=MACS_SECOND,
                         window=65535, ipid=0x1234, swapMacs=False)
    return (session.handshake()
            + session.client(b'GET /CERTSRV/certrqma.asp HTTP/1.1\r\n'
                             b'Host: ca.example.com\r\n'
                             b'User-Agent: Mozilla/5.0\r\n'
                             b'\r\n')
            + session.ack(SERVER)
            + session.server(b'HTTP/1.1 200 OK\r\n'
                             b'Content-Type: text/html\r\n'
                             b'Content-Length: 15\r\n'
                             b'Server: Microsoft-IIS/10.0\r\n'
                             b'\r\n'
                             b'<html>ok</html>')
            + session.ack()
            + session.shutdown())


def sec_http_06():
    """HTTP over TCP: GET /certsrv/certrqus.asp HTTP/1.1 then HTTP/1.1 200 OK"""
    session = TCPSession('10.0.1.9', '10.0.1.10', 50006, 80, 1700000100,
                         usec=460000, step=0.01, macs=MACS_SECOND,
                         window=65535, ipid=0x1234, swapMacs=False)
    return (session.handshake()
            + session.client(b'GET /certsrv/certrqus.asp HTTP/1.1\r\n'
                             b'Host: ca.example.com\r\n'
                             b'User-Agent: Mozilla/5.0\r\n'
                             b'\r\n')
            + session.ack(SERVER)
            + session.server(b'HTTP/1.1 200 OK\r\n'
                             b'Content-Type: text/html\r\n'
                             b'Content-Length: 15\r\n'
                             b'Server: Microsoft-IIS/10.0\r\n'
                             b'\r\n'
                             b'<html>ok</html>')
            + session.ack()
            + session.shutdown())


def sec_http_07():
    """HTTP over TCP: GET /certsrv/certcarc.asp HTTP/1.1 then HTTP/1.1 200 OK"""
    session = TCPSession('10.0.1.11', '10.0.1.12', 50007, 80, 1700000100,
                         usec=550000, step=0.01, macs=MACS_SECOND,
                         window=65535, ipid=0x1234, swapMacs=False)
    return (session.handshake()
            + session.client(b'GET /certsrv/certcarc.asp HTTP/1.1\r\n'
                             b'Host: ca.example.com\r\n'
                             b'User-Agent: Mozilla/5.0\r\n'
                             b'\r\n')
            + session.ack(SERVER)
            + session.server(b'HTTP/1.1 200 OK\r\n'
                             b'Content-Type: text/html\r\n'
                             b'Content-Length: 15\r\n'
                             b'Server: Microsoft-IIS/10.0\r\n'
                             b'\r\n'
                             b'<html>ok</html>')
            + session.ack()
            + session.shutdown())


def sec_http_08():
    """HTTP over TCP: GET
    /certsrv/mscep/mscep.dll?operation=GetCACert&message=foo HTTP/1.1 then
    HTTP/1.1 200 OK"""
    session = TCPSession('10.0.1.13', '10.0.1.14', 50008, 80, 1700000100,
                         usec=640000, step=0.01, macs=MACS_SECOND,
                         window=65535, ipid=0x1234, swapMacs=False)
    return (session.handshake()
            + session.client(b'GET /certsrv/mscep/mscep.dll?operation=GetCACert&message=foo HTTP/1'
                             b'.1\r\n'
                             b'Host: ca.example.com\r\n'
                             b'User-Agent: Mozilla/5.0\r\n'
                             b'\r\n')
            + session.ack(SERVER)
            + session.server(b'HTTP/1.1 200 OK\r\n'
                             b'Content-Type: text/html\r\n'
                             b'Content-Length: 15\r\n'
                             b'Server: Microsoft-IIS/10.0\r\n'
                             b'\r\n'
                             b'<html>ok</html>')
            + session.ack()
            + session.shutdown())


def sec_http_09():
    """HTTP over TCP: GET /certsrv/mscep_admin/ HTTP/1.1 then HTTP/1.1 200 OK"""
    session = TCPSession('2001:db8::3', '2001:db8::4', 50009, 80, 1700000100,
                         usec=730000, step=0.01, macs=MACS_SECOND,
                         window=65535, ipv6=True, swapMacs=False)
    return (session.handshake()
            + session.client(b'GET /certsrv/mscep_admin/ HTTP/1.1\r\n'
                             b'Host: ca.example.com\r\n'
                             b'User-Agent: Mozilla/5.0\r\n'
                             b'\r\n')
            + session.ack(SERVER)
            + session.server(b'HTTP/1.1 200 OK\r\n'
                             b'Content-Type: text/html\r\n'
                             b'Content-Length: 15\r\n'
                             b'Server: Microsoft-IIS/10.0\r\n'
                             b'\r\n'
                             b'<html>ok</html>')
            + session.ack()
            + session.shutdown())


def sec_http_10():
    """HTTP over TCP: POST /ADPolicyProvider_CEP_Kerberos/service.svc/CEP
    HTTP/1.1 then HTTP/1.1 200 OK"""
    session = TCPSession('10.0.1.15', '10.0.1.16', 50010, 80, 1700000100,
                         usec=820000, step=0.01, macs=MACS_SECOND,
                         window=65535, ipid=0x1234, swapMacs=False)
    return (session.handshake()
            + session.client(b'POST /ADPolicyProvider_CEP_Kerberos/service.svc/CEP HTTP/1.1\r\n'
                             b'Host: ca.example.com\r\n'
                             b'Content-Type: application/x-www-form-urlencoded\r\n'
                             b'Content-Length: 7\r\n'
                             b'User-Agent: Mozilla/5.0\r\n'
                             b'\r\n'
                             b'<soap/>')
            + session.ack(SERVER)
            + session.server(b'HTTP/1.1 200 OK\r\n'
                             b'Content-Type: text/html\r\n'
                             b'Content-Length: 15\r\n'
                             b'Server: Microsoft-IIS/10.0\r\n'
                             b'\r\n'
                             b'<html>ok</html>')
            + session.ack()
            + session.shutdown())


def sec_http_11():
    """HTTP over TCP: POST /EnrollmentServer/service.svc HTTP/1.1 then HTTP/1.1
    200 OK"""
    session = TCPSession('10.0.1.17', '10.0.1.18', 50011, 80, 1700000100,
                         usec=910000, step=0.01, macs=MACS_SECOND,
                         window=65535, ipid=0x1234, swapMacs=False)
    return (session.handshake()
            + session.client(b'POST /EnrollmentServer/service.svc HTTP/1.1\r\n'
                             b'Host: ca.example.com\r\n'
                             b'Content-Type: application/x-www-form-urlencoded\r\n'
                             b'Content-Length: 7\r\n'
                             b'User-Agent: Mozilla/5.0\r\n'
                             b'\r\n'
                             b'<soap/>')
            + session.ack(SERVER)
            + session.server(b'HTTP/1.1 200 OK\r\n'
                             b'Content-Type: text/html\r\n'
                             b'Content-Length: 15\r\n'
                             b'Server: Microsoft-IIS/10.0\r\n'
                             b'\r\n'
                             b'<html>ok</html>')
            + session.ack()
            + session.shutdown())


def sec_http_12():
    """HTTP over TCP: GET /unrelated/path HTTP/1.1 then HTTP/1.1 200 OK"""
    session = TCPSession('10.0.1.19', '10.0.1.20', 50012, 80, 1700000101,
                         step=0.01, macs=MACS_SECOND, window=65535,
                         ipid=0x1234, swapMacs=False)
    return (session.handshake()
            + session.client(b'GET /unrelated/path HTTP/1.1\r\n'
                             b'Host: other.example.com\r\n'
                             b'User-Agent: Mozilla/5.0\r\n'
                             b'\r\n')
            + session.ack(SERVER)
            + session.server(b'HTTP/1.1 200 OK\r\n'
                             b'Content-Type: text/html\r\n'
                             b'Content-Length: 15\r\n'
                             b'Server: Microsoft-IIS/10.0\r\n'
                             b'\r\n'
                             b'<html>ok</html>')
            + session.ack()
            + session.shutdown())


def sec_http_13():
    """HTTP over TCP: RPC_IN_DATA /rpc/rpcproxy.dll?MAIL.example.com:6001
    HTTP/1.1 then HTTP/1.1 200 Success"""
    session = TCPSession('10.0.2.1', '10.0.2.2', 51001, 80, 1700000200,
                         usec=10000, step=0.01, macs=MACS_SECOND,
                         window=65535, ipid=0x1234, swapMacs=False)
    return (session.handshake()
            + session.client(b'RPC_IN_DATA /rpc/rpcproxy.dll?MAIL.example.com:6001 HTTP/1.1\r\n'
                             b'Host: mail.example.com\r\n'
                             b'User-Agent: MSRPC\r\n'
                             b'Cache-Control: no-cache\r\n'
                             b'Connection: Keep-Alive\r\n'
                             b'Content-Length: 1073741824\r\n'
                             b'\r\n')
            + session.ack(SERVER)
            + session.server(b'HTTP/1.1 200 Success\r\nServer: Microsoft-IIS/10.0\r\n\r\n')
            + session.ack()
            + session.shutdown())


def sec_http_14():
    """HTTP over TCP: RPC_OUT_DATA /rpc/rpcproxy.dll?MAIL.example.com:6001
    HTTP/1.1 then HTTP/1.1 200 Success"""
    session = TCPSession('10.0.2.3', '10.0.2.4', 51002, 80, 1700000200,
                         usec=100000, step=0.01, macs=MACS_SECOND,
                         window=65535, ipid=0x1234, swapMacs=False)
    return (session.handshake()
            + session.client(b'RPC_OUT_DATA /rpc/rpcproxy.dll?MAIL.example.com:6001 HTTP/1.1\r\n'
                             b'Host: mail.example.com\r\n'
                             b'User-Agent: MSRPC\r\n'
                             b'Cache-Control: no-cache\r\n'
                             b'Connection: Keep-Alive\r\n'
                             b'Content-Length: 1073741824\r\n'
                             b'\r\n')
            + session.ack(SERVER)
            + session.server(b'HTTP/1.1 200 Success\r\nServer: Microsoft-IIS/10.0\r\n\r\n')
            + session.ack()
            + session.shutdown())


def sec_http_15():
    """HTTP over TCP: RPC_IN_DATA
    /rpcwithcert/rpcproxy.dll?MAIL.example.com:6004 HTTP/1.1 then HTTP/1.1
    200 Success"""
    session = TCPSession('2001:db8::5', '2001:db8::6', 51003, 80, 1700000200,
                         usec=190000, step=0.01, macs=MACS_SECOND,
                         window=65535, ipv6=True, swapMacs=False)
    return (session.handshake()
            + session.client(b'RPC_IN_DATA /rpcwithcert/rpcproxy.dll?MAIL.example.com:6004 HTTP/1.'
                             b'1\r\n'
                             b'Host: mail.example.com\r\n'
                             b'User-Agent: MSRPC\r\n'
                             b'Cache-Control: no-cache\r\n'
                             b'Connection: Keep-Alive\r\n'
                             b'Content-Length: 1073741824\r\n'
                             b'\r\n')
            + session.ack(SERVER)
            + session.server(b'HTTP/1.1 200 Success\r\nServer: Microsoft-IIS/10.0\r\n\r\n')
            + session.ack()
            + session.shutdown())


def sec_http_16():
    """HTTP over TCP: GET /not/rpch HTTP/1.1 then HTTP/1.1 200 OK"""
    session = TCPSession('10.0.2.5', '10.0.2.6', 51004, 80, 1700000200,
                         usec=280000, step=0.01, macs=MACS_SECOND,
                         window=65535, ipid=0x1234, swapMacs=False)
    return (session.handshake()
            + session.client(b'GET /not/rpch HTTP/1.1\r\n'
                             b'Host: other.example.com\r\n'
                             b'User-Agent: curl/8.0\r\n'
                             b'\r\n')
            + session.ack(SERVER)
            + session.server(b'HTTP/1.1 200 OK\r\n'
                             b'Content-Type: text/html\r\n'
                             b'Content-Length: 15\r\n'
                             b'\r\n'
                             b'<html>ok</html>')
            + session.ack()
            + session.shutdown())


def sec_winrm_01():
    """WINRM over TCP: POST /wsman HTTP/1.1 then HTTP/1.1 200 OK"""
    session = TCPSession('10.0.3.1', '10.0.3.2', 52001, 5985, 1700000300,
                         usec=10000, step=0.01, macs=MACS_SECOND,
                         window=65535, ipid=0x1234, swapMacs=False)
    return (session.handshake()
            + session.client(b'POST /wsman HTTP/1.1\r\n'
                             b'Host: dc.example.com\r\n'
                             b'Content-Type: application/soap+xml;charset=UTF-8\r\n'
                             b'Content-Length: 311\r\n'
                             b'User-Agent: Microsoft WinRM Client\r\n'
                             b'\r\n'
                             b'<s:Envelope xmlns:s="http://www.w3.org/2003/05/soap-envelope" xmlns'
                             b':wsa="http://schemas.xmlsoap.org/ws/2004/08/addressing" xmlns:wsman'
                             b'="http://schemas.dmtf.org/wbem/wsman/1/wsman.xsd"><s:Header><wsa:Ac'
                             b'tion>http://schemas.xmlsoap.org/ws/2004/09/enumeration/Enumerate</w'
                             b'sa:Action></s:Header><s:Body/></s:Envelope>')
            + session.ack(SERVER)
            + session.server(b'HTTP/1.1 200 OK\r\n'
                             b'Content-Type: application/soap+xml;charset=UTF-8\r\n'
                             b'Content-Length: 13\r\n'
                             b'Server: Microsoft-HTTPAPI/2.0\r\n'
                             b'\r\n'
                             b'<s:Envelope/>')
            + session.ack()
            + session.shutdown())


def sec_winrm_02():
    """WINRM over TCP: POST /wsman HTTP/1.1 then HTTP/1.1 200 OK"""
    session = TCPSession('10.0.3.3', '10.0.3.4', 52002, 5985, 1700000300,
                         usec=100000, step=0.01, macs=MACS_SECOND,
                         window=65535, ipid=0x1234, swapMacs=False)
    return (session.handshake()
            + session.client(b'POST /wsman HTTP/1.1\r\n'
                             b'Host: dc.example.com\r\n'
                             b'Content-Type: application/soap+xml;charset=UTF-8\r\n'
                             b'Content-Length: 376\r\n'
                             b'User-Agent: Microsoft WinRM Client\r\n'
                             b'\r\n'
                             b'<s:Envelope xmlns:s="http://www.w3.org/2003/05/soap-envelope" xmlns'
                             b':rsp="http://schemas.microsoft.com/wbem/wsman/1/windows/shell"><s:H'
                             b'eader><wsa:Action>http://schemas.xmlsoap.org/ws/2004/09/transfer/Cr'
                             b'eate</wsa:Action></s:Header><s:Body><rsp:Shell><rsp:InputStreams>st'
                             b'din</rsp:InputStreams><rsp:OutputStreams>stdout stderr</rsp:OutputS'
                             b'treams></rsp:Shell></s:Body></s:Envelope>')
            + session.ack(SERVER)
            + session.server(b'HTTP/1.1 200 OK\r\n'
                             b'Content-Type: application/soap+xml;charset=UTF-8\r\n'
                             b'Content-Length: 13\r\n'
                             b'Server: Microsoft-HTTPAPI/2.0\r\n'
                             b'\r\n'
                             b'<s:Envelope/>')
            + session.ack()
            + session.shutdown())


def sec_winrm_03():
    """WINRM over TCP: POST /wsman HTTP/1.1 then HTTP/1.1 200 OK"""
    session = TCPSession('2001:db8::7', '2001:db8::8', 52003, 5985,
                         1700000300, usec=190000, step=0.01, macs=MACS_SECOND,
                         window=65535, ipv6=True, swapMacs=False)
    return (session.handshake()
            + session.client(b'POST /wsman HTTP/1.1\r\n'
                             b'Host: dc.example.com\r\n'
                             b'Content-Type: application/soap+xml;charset=UTF-8\r\n'
                             b'Content-Length: 198\r\n'
                             b'User-Agent: Microsoft WinRM Client\r\n'
                             b'\r\n'
                             b'<s:Envelope xmlns:s="http://www.w3.org/2003/05/soap-envelope" xmlns'
                             b':wsmid="http://schemas.dmtf.org/wbem/wsman/identity/1/wsmanidentity'
                             b'.xsd"><s:Header/><s:Body><wsmid:Identify/></s:Body></s:Envelope>')
            + session.ack(SERVER)
            + session.server(b'HTTP/1.1 200 OK\r\n'
                             b'Content-Type: application/soap+xml;charset=UTF-8\r\n'
                             b'Content-Length: 13\r\n'
                             b'Server: Microsoft-HTTPAPI/2.0\r\n'
                             b'\r\n'
                             b'<s:Envelope/>')
            + session.ack()
            + session.shutdown())


def sec_winrm_04():
    """WINRM over TCP: POST /wsmania HTTP/1.1 then HTTP/1.1 200 OK"""
    session = TCPSession('10.0.3.5', '10.0.3.6', 52004, 5985, 1700000300,
                         usec=280000, step=0.01, macs=MACS_SECOND,
                         window=65535, ipid=0x1234, swapMacs=False)
    return (session.handshake()
            + session.client(b'POST /wsmania HTTP/1.1\r\n'
                             b'Host: other.example.com\r\n'
                             b'Content-Type: application/soap+xml;charset=UTF-8\r\n'
                             b'Content-Length: 5\r\n'
                             b'User-Agent: Microsoft WinRM Client\r\n'
                             b'\r\n'
                             b'hello')
            + session.ack(SERVER)
            + session.server(b'HTTP/1.1 200 OK\r\n'
                             b'Content-Type: application/soap+xml;charset=UTF-8\r\n'
                             b'Content-Length: 13\r\n'
                             b'Server: Microsoft-HTTPAPI/2.0\r\n'
                             b'\r\n'
                             b'<s:Envelope/>')
            + session.ack()
            + session.shutdown())


def sec_dns_dnssec_answers():
    """A query for example.com answered with the address, its RRSIG and a DS
    record, so the DNSSEC fields get exercised"""
    rrsig = (struct.pack('>HBBIIIH', _DNS_TYPE['A'], 13, 2, 3600,
                         0x67957b00, 0x676dee00, 12345) +   # ECDSAP256SHA256
             _dns_name('example.com') + bytes.fromhex('deadbeef') * 8)
    ds = (struct.pack('>HBB', 54321, 13, 2) +               # key tag, algorithm, SHA-256
          bytes.fromhex('aabbccdd11223344556677889900aabbccddeeff'
                        '00112233445566778899aabb'))
    return [
        rec(1737752400, 0, _udp4('10.0.1.100', '10.0.1.1', MAC_CLIENT, MAC_SERVER,
                                 12345, 53, _dns_query(0x1234, 'example.com'))),
        rec(1737752401, 0, _udp4('10.0.1.1', '10.0.1.100', MAC_CLIENT, MAC_SERVER,
                                 53, 12345,
                                 _dns(0x1234, 0x8180,
                                      [_dns_question('example.com')],
                                      [_dns_rr('example.com', 'A', _dns_a('10.0.1.1')),
                                       _dns_rr('example.com', 'RRSIG', rrsig),
                                       _dns_rr('example.com', 'DS', ds, ttl=86400)]))),
    ]


def sec_dhcp_discover():
    """A DHCP discover broadcast carrying a host name option"""
    options = (_dhcp_option(53, bytes([1])) +          # message type: discover
               _dhcp_option(12, b'testhost') +         # host name
               bytes([0xff]))                          # end
    return [rec(1737752402, 0,
                _udp4('0.0.0.0', '255.255.255.255',
                      bytes.fromhex('aabbccddeeff'), bytes.fromhex('ffffffffffff'),
                      # This capture leaves the first four bytes of the client
                      # hardware address zero and puts aa:bb after them
                      68, 67, _bootp(1, 0x12345678, '00000000aabb', options)))]


def sec_http_17():
    """HTTP over TCP: GET /path?q=v HTTP/1.1 then HTTP/1.1 200 OK"""
    session = TCPSession('10.0.3.100', '10.0.3.1', 54321, 80, 1737752403,
                         macs=MACS_THIRD)
    return (session.handshake()
            + session.client(b'GET /path?q=v HTTP/1.1\r\n'
                             b'Host: www.example.com\r\n'
                             b'User-Agent: Test/1.0\r\n'
                             b'\r\n')
            + session.server(b'HTTP/1.1 200 OK\r\nContent-Length: 4\r\n\r\ntest'))


def sec_ssh_01():
    """SSH over TCP: SSH-2.0-OpenSSH_8.9"""
    session = TCPSession('10.0.4.100', '10.0.4.1', 54322, 22, 1737752408,
                         macs=MACS_THIRD)
    return (session.handshake()
            + session.server(b'SSH-2.0-OpenSSH_8.9\r\n'))


def sec_smtp_01():
    """SMTP over TCP: 220 mail.example.com ESMTP then EHLO test"""
    session = TCPSession('10.0.5.100', '10.0.5.1', 54323, 25, 1737752412,
                         macs=MACS_THIRD)
    return (session.handshake()
            + session.server(b'220 mail.example.com ESMTP\r\n')
            + session.client(b'EHLO test\r\nMAIL FROM:<a@b.com>\r\n'))


def sec_irc_01():
    """IRC over TCP: :irc NOTICE AUTH :*** then NICK testnick"""
    session = TCPSession('10.0.6.100', '10.0.6.1', 54324, 6667, 1737752417,
                         macs=MACS_THIRD)
    return (session.handshake()
            + session.server(b':irc NOTICE AUTH :***\r\n')
            + session.client(b'NICK testnick\r\nJOIN #test\r\n'))


def sec_icmp_ping_pair():
    """An echo request and the reply to it, both carrying 'ping\'"""
    return [
        rec(1737752422, 0, _eth_ip('10.0.7.100', '10.0.7.1', MAC_CLIENT, MAC_SERVER,
                                   1, _icmp_echo(b'ping'))),
        rec(1737752423, 0, _eth_ip('10.0.7.1', '10.0.7.100', MAC_CLIENT, MAC_SERVER,
                                   1, _icmp(0, 0, struct.pack('>HH', 0, 0) + b'ping'))),
    ]


def sec_arp_request():
    """An ARP request. The sender address inside the ARP differs from the one
    on the frame, which is what arp.mac has to report."""
    return [rec(1737752424, 0,
                bytes.fromhex('ffffffffffff') + bytes.fromhex('001122334408') +
                b'\x08\x06' +
                _arp(1, '6a70c5aff1f9', '10.0.8.100', '000000000000', '10.0.8.1'))]


def sec_arp_reply():
    """The matching ARP reply, again with a sender address of its own"""
    return [rec(1737752425, 0,
                bytes.fromhex('001122334408') + bytes.fromhex('001122334409') +
                b'\x08\x06' +
                _arp(2, '6a70c5aff1f9', '10.0.8.1', '000000000000', '10.0.8.100'))]


def legacy_30_udp_10_0_9_1_161_10_0_9_100_54325():
    """UDP 10.0.9.100:54325 <-> 10.0.9.1:161, 1 packet"""
    return [
        rec(1737752426, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500003600010000401154520a0009640a000901d43500a10022456d"
            "301a02010004"
            "067075626c6963a00d0201010201000201003000"
        )),
    ]


def sec_mysql_01():
    """A MYSQL session with 1 data packet"""
    session = TCPSession('10.0.10.100', '10.0.10.1', 54326, 3306, 1737752427,
                         macs=MACS_THIRD)
    return (session.handshake()
            + session.server(bytes.fromhex('3200000a352e372e33300000000000000000000000000000000000'
                                           '0000000000'
                                            '0000000000000000000000000000000000000000000000')))


def sec_radius_minimal():
    """A RADIUS access request with nothing but a user name"""
    return [rec(1737752431, 0,
                _udp4('10.0.11.100', '10.0.11.1', MAC_CLIENT, MAC_SERVER,
                      54327, 1812,
                      _radius(1, 0x12, bytes(16),
                              [_radius_attr(1, b'testuser')])))]


def sec_smb_01():
    """A SMB session with 1 data packet"""
    session = TCPSession('10.0.12.100', '10.0.12.1', 54328, 445, 1737752432,
                         macs=MACS_THIRD)
    return (session.handshake()
            + session.client(bytes.fromhex('00000068fe534d4240000000000000000000010000000000000000'
                                           '0001000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000240002000000000000000000000000000000000000000'
                                            '00000000000'
                                            '000000000000000002021002')))


def sec_ldap_01():
    """A LDAP session with 1 data packet"""
    session = TCPSession('10.0.13.100', '10.0.13.1', 54329, 389, 1737752436,
                         macs=MACS_THIRD)
    return (session.handshake()
            + session.client(bytes.fromhex('301d0201016018020103040b636e3d61646d696e2c64633d800470'
                                           '617373')))


def sec_socks_01():
    """A SOCKS session with 3 data packets"""
    session = TCPSession('10.0.14.100', '10.0.14.1', 54330, 1080, 1737752440,
                         macs=MACS_THIRD)
    return (session.handshake()
            + session.client(bytes.fromhex('050100'))
            + session.server(bytes.fromhex('0500'))
            + session.client(bytes.fromhex('050100010a0000010050')))


def sec_postgres_01():
    """A POSTGRES session with 1 data packet"""
    session = TCPSession('10.0.16.100', '10.0.16.1', 54332, 5432, 1737752450,
                         macs=MACS_THIRD)
    return (session.handshake()
            + session.client(bytes.fromhex('0000003200030000757365720070670000')))


def sec_oracle_01():
    """A ORACLE session with 1 data packet"""
    session = TCPSession('10.0.17.100', '10.0.17.1', 54333, 1521, 1737752454,
                         macs=MACS_THIRD)
    return (session.handshake()
            + session.client(bytes.fromhex('0032000000000100000028484f53543d682928555345523d7529')))


def sec_tls_01():
    """A TLS session with 1 data packet"""
    session = TCPSession('10.0.18.100', '10.0.18.1', 54334, 443, 1737752458,
                         macs=MACS_THIRD)
    return (session.handshake()
            + session.client(bytes.fromhex('160301004501000041030300000000000000000000000000000000'
                                           '0000000000'
                                            '0000000000000000000000000002c02f010000160000000e000c0'
                                            '00009746573'
                                            '742e636f6d')))


def sec_bgp_01():
    """A BGP session with 1 data packet"""
    session = TCPSession('10.0.20.100', '10.0.20.1', 54335, 179, 1737752463,
                         macs=MACS_THIRD)
    return (session.handshake()
            + session.client(bytes.fromhex('ffffffffffffffffffffffffffffffff001304')))


def sec_ospf_hello():
    """An OSPFv2 hello to the all routers group"""
    hello = (socket.inet_aton('255.255.255.0') +       # network mask
             # hello interval, options, priority, dead interval
             struct.pack('>HBBI', 10, 0x02, 1, 40) +
             socket.inet_aton('10.0.21.1') +           # designated router
             socket.inet_aton('0.0.0.0'))              # backup designated router
    ospf = (struct.pack('>BBH', 2, 1, 24 + len(hello)) +
            socket.inet_aton('10.0.21.100') +          # router id
            socket.inet_aton('0.0.0.0') +              # area id
            struct.pack('>HH', 0xbe39, 0) + bytes(8) + # checksum, autype, authentication
            hello)
    return [rec(1737752467, 0,
                _eth(bytes.fromhex('01005e000005'), MAC_CLIENT, 0x0800,
                     _ip4_raw('10.0.21.100', '224.0.0.5', 89, ospf, ttl=1)))]


def sec_igmp_query():
    """An IGMP membership query for all hosts. The checksum in this capture is
    zero rather than computed, so it is given here to keep the bytes."""
    return [rec(1737752468, 0,
                _eth_ip('10.0.22.100', '224.0.0.1',
                        bytes.fromhex('6a70c5aff1f9'), bytes.fromhex('01005e000001'),
                        2, _igmp(0x11, 100, '224.0.0.1', checksum=0)))]


def sec_lldp():
    """An LLDP announcement: chassis id, port id and time to live"""
    lldp = (_lldp_tlv(1, bytes([4]) + bytes.fromhex('001122334455')) +   # chassis id, MAC
            _lldp_tlv(2, bytes([5]) + b'1/1') +                         # port id, interface name
            _lldp_tlv(3, struct.pack('>H', 120)) +                      # time to live
            _lldp_tlv(0, b''))                                          # end of LLDPDU
    return [rec(1737752470, 0,
                _eth(bytes.fromhex('0180c200000e'), bytes.fromhex('001122334424'),
                     0x88cc, lldp))]


def sec_rpc_portmap():
    """The front of an ONC RPC call to portmap, naming NFS version 3"""
    # This capture leaves out the message type word that would follow the
    # transaction id
    call = struct.pack('>IIII', 0, 2, 100003, 3)       # xid, rpc v2, program, version
    return [rec(1737752471, 0,
                _udp4('10.0.25.100', '10.0.25.1', MAC_CLIENT, MAC_SERVER,
                      54337, 111, call))]


def sec_rpc_nfs():
    """The same call sent straight to the NFS port"""
    call = struct.pack('>IIII', 0, 2, 100003, 3)
    return [rec(1737752472, 0,
                _udp4('10.0.26.100', '10.0.26.1', MAC_CLIENT, MAC_SERVER,
                      54338, 2049, call))]


def sec_tds_01():
    """A TDS session with 1 data packet"""
    session = TCPSession('10.0.27.100', '10.0.27.1', 54339, 1433, 1737752473,
                         macs=MACS_THIRD)
    return (session.handshake()
            + session.client(bytes.fromhex('020002000000010000000000000000000000000000000000000000'
                                           '0000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000')))


def sec_kerberos_as_req():
    """The start of a Kerberos AS request, padded out with zeros"""
    body = (_ber(0xa1, _ber(0x02, bytes([5]))) +       # pvno 5
            _ber(0xa2, _ber(0x02, bytes([10]))))       # message type 10, AS-REQ
    # Both lengths here count two bytes more than the content that follows,
    # because the capture sizes them against the padded buffer
    asreq = _ber(0x6a, _ber(0x30, body, length=0x1e), length=0x20)
    return [rec(1737752477, 0,
                _udp4('10.0.28.100', '10.0.28.1', MAC_CLIENT, MAC_SERVER,
                      54340, 88, asreq.ljust(32, b'\0')))]


def sec_dtls_client_hello():
    """A DTLS 1.2 client hello offering one cipher suite"""
    hello = (struct.pack('>H', 0xfefd) + bytes(32) +   # version, random
             bytes([0]) + bytes([0]) +                 # no session id, no cookie
             struct.pack('>HH', 2, 0x002f) +           # TLS_RSA_WITH_AES_128_CBC_SHA
             bytes([1, 0]))                            # one compression method, none
    handshake = (bytes([1]) + struct.pack('>I', len(hello))[1:] +
                 struct.pack('>H', 0) +                # message sequence
                 struct.pack('>I', 0)[1:] +            # fragment offset
                 struct.pack('>I', len(hello))[1:])    # fragment length
    record = (bytes([0x16]) + struct.pack('>H', 0xfefd) +
              struct.pack('>H', 0) + bytes(6) +        # epoch, sequence number
              struct.pack('>H', len(handshake) + len(hello)))
    return [rec(1737752478, 0,
                _udp4('10.0.29.100', '10.0.29.1', MAC_CLIENT, MAC_SERVER,
                      54341, 5684, record + handshake + hello))]


def sec_sctp_init():
    """An SCTP INIT on the NG-AP port"""
    return [rec(1737752479, 0,
                _eth_ip('10.0.30.100', '10.0.30.1', MAC_CLIENT, MAC_SERVER, 132,
                        _sctp_init(54342, 38412, 0x12345678,
                                   initiateTag=0x11111111,
                                   initialTsn=0x22222222)))]


def legacy_52_ether_00fe_001122334431_09002b000005():
    """ether_00fe 001122334431 <-> 09002b000005, 1 packet"""
    return [
        rec(1737752480, 0, bytes.fromhex(
            "09002b00000500112233443100fe831b01001100000000000000000000000000000000000f0000000000"
            "0000000000"
        )),
    ]


def sec_esp():
    """An ESP packet, whose payload is opaque"""
    return [rec(1737752482, 0,
                _eth_ip('10.0.33.100', '10.0.33.1', MAC_CLIENT, MAC_SERVER,
                        50, _esp(0x12345678, 1, bytes(32))))]


def sec_tls_02():
    """A TLS session with 1 data packet"""
    session = TCPSession('10.0.38.100', '10.0.38.1', 54344, 443, 1737752487,
                         macs=MACS_THIRD)
    return (session.handshake()
            + session.client(bytes.fromhex('505249202a20485454502f322e300d0a0d0a534d0d0a0d0a000000'
                                           '0400000000'
                                            '00')))


def sec_pim_hello():
    """A PIMv2 hello. Its checksum is zero in this capture rather than
    computed, so it is given as it stands."""
    pim = struct.pack('>BBH', 0x20, 0, 0) + bytes(20)   # version 2, hello
    return [rec(1737752491, 0,
                _eth(bytes.fromhex('01005e00000d'), MAC_CLIENT, 0x0800,
                     _ip4_raw('10.0.39.100', '224.0.0.13', 103, pim)))]



def legacy_64_udp_10_0_43_1_443_10_0_43_100_54345():
    """UDP 10.0.43.100:54345 <-> 10.0.43.1:443, 1 packet"""
    return [
        rec(1737752495, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f90800450004ce0001000040110bba0a002b640a002b01d44901bb04baa963"
            "c30000000108"
            "0101010101010101000044a0000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "0000"
        )),
    ]


def sec_bitcoin_version():
    """The header of a bitcoin version message on the main network, with a
    body of zeros"""
    message = (bytes.fromhex('f9beb4d9') +             # main network magic
               b'version'.ljust(12, b'\0') +
               struct.pack('<I', 100) +                # payload length, with no
               bytes(100))                              # checksum word after it
    return [rec(1737752496, 0,
                _eth_ip('10.0.44.100', '10.0.44.1', MAC_CLIENT, MAC_SERVER, 6,
                        _tcp(54346, 8333, 1, 1, 0x18, message, checksum=0x5b34)))]


def sec_ntp_client():
    """An NTPv3 client request"""
    return [rec(1737752497, 0,
                _udp4('10.0.45.100', '10.0.45.1', MAC_CLIENT, MAC_SERVER,
                      54347, 123, _ntp(0, 3, 3)))]


def sec_sip_invite():
    """A SIP INVITE"""
    invite = ('INVITE sip:bob@example.com SIP/2.0\r\n'
              'Via: SIP/2.0/UDP 10.0.46.100\r\n'
              'From: <sip:alice@example.com>\r\n'
              'To: <sip:bob@example.com>\r\n'
              'Call-ID: 12345\r\n'
              'CSeq: 1 INVITE\r\n'
              '\r\n')
    return [rec(1737752498, 0,
                _udp4('10.0.46.100', '10.0.46.1', MAC_CLIENT, MAC_SERVER,
                      5060, 5060, invite.encode()))]


def sec_mqtt_01():
    """A MQTT session with 1 data packet"""
    session = TCPSession('10.0.47.100', '10.0.47.1', 54348, 1883, 1737752499,
                         macs=MACS_THIRD)
    return (session.handshake()
            + session.client(bytes.fromhex('101200044d5154540402003c0006636c69656e74')))


def sec_dns_ns_with_glue():
    """An NS lookup answered with two name servers and their glue addresses.
    The header counts only one answer and one additional record, so the two
    glue records sit past what the counts claim; that is how the capture is.
    """
    records = [
        _dns_rr('example.org', 'NS', _dns_name('ns1.example.org'), ttl=3600),
        _dns_rr('example.org', 'NS', _dns_name('ns2.example.org'), ttl=3600),
        _dns_rr('ns1.example.org', 'A', _dns_a('198.51.100.1'), ttl=3600),
        _dns_rr('ns2.example.org', 'A', _dns_a('198.51.100.2'), ttl=3600),
    ]
    answer = _dns(0x2001, 0x8580, [_dns_question('example.org', 'NS')],
                  records, counts=(1, 1, 0, 1))
    return [
        rec(1737752503, 0, _udp4('10.1.1.100', '10.1.1.1', MAC_CLIENT, MAC_SERVER,
                                 22345, 53, _dns_query(0x2001, 'example.org', 'NS'))),
        rec(1737752504, 0, _udp4('10.1.1.1', '10.1.1.100', MAC_CLIENT, MAC_SERVER,
                                 53, 22345,
                                 answer)),
    ]


def sec_dns_mx_with_glue():
    """An MX lookup with two mail hosts and their addresses. As above, the
    counts stop short of the glue."""
    records = [
        _dns_rr('example.org', 'MX', _dns_mx(10, 'mail.example.org'), ttl=3600),
        _dns_rr('example.org', 'MX', _dns_mx(20, 'backup.example.org'),
                ttl=3600),
        _dns_rr('mail.example.org', 'A', _dns_a('203.0.113.10'), ttl=3600),
        _dns_rr('backup.example.org', 'A', _dns_a('203.0.113.11'), ttl=3600),
    ]
    answer = _dns(0x2002, 0x8580, [_dns_question('example.org', 'MX')],
                  records, counts=(1, 1, 0, 1))
    return [
        rec(1737752505, 0, _udp4('10.1.2.100', '10.1.2.1', MAC_CLIENT, MAC_SERVER,
                                 22346, 53, _dns_query(0x2002, 'example.org', 'MX'))),
        rec(1737752506, 0, _udp4('10.1.2.1', '10.1.2.100', MAC_CLIENT, MAC_SERVER,
                                 53, 22346,
                                 answer)),
    ]


def sec_dns_cname_chain():
    """www.example.org is a CNAME, and the address it leads to follows without
    being counted in the header"""
    return [
        rec(1737752507, 0, _udp4('10.1.3.100', '10.1.3.1', MAC_CLIENT, MAC_SERVER,
                                 22347, 53, _dns_query(0x2003, 'www.example.org'))),
        rec(1737752508, 0, _udp4('10.1.3.1', '10.1.3.100', MAC_CLIENT, MAC_SERVER,
                                 53, 22347,
                                 _dns(0x2003, 0x8580,
                                      [_dns_question('www.example.org')],
                                      [_dns_rr('www.example.org', 'CNAME', _dns_name('example.org')),
                                       _dns_rr('example.org', 'A', _dns_a('93.184.216.34'))],
                                      counts=(1, 1, 0, 0)))),
    ]


def sec_dns_aaaa():
    """A plain AAAA lookup"""
    return [
        rec(1737752509, 0, _udp4('10.1.4.100', '10.1.4.1', MAC_CLIENT, MAC_SERVER,
                                 22348, 53, _dns_query(0x2004, 'ipv6.example.org', 'AAAA'))),
        rec(1737752510, 0, _udp4('10.1.4.1', '10.1.4.100', MAC_CLIENT, MAC_SERVER,
                                 53, 22348,
                                 _dns(0x2004, 0x8580,
                                      [_dns_question('ipv6.example.org', 'AAAA')],
                                      [_dns_rr('ipv6.example.org', 'AAAA', _dns_aaaa('2001:db8::1'))]))),
    ]


def sec_dns_txt_spf():
    """A TXT lookup answered with an SPF record"""
    return [
        rec(1737752511, 0, _udp4('10.1.5.100', '10.1.5.1', MAC_CLIENT, MAC_SERVER,
                                 22349, 53, _dns_query(0x2005, 'example.org', 'TXT'))),
        rec(1737752512, 0, _udp4('10.1.5.1', '10.1.5.100', MAC_CLIENT, MAC_SERVER,
                                 53, 22349,
                                 _dns(0x2005, 0x8580,
                                      [_dns_question('example.org', 'TXT')],
                                      [_dns_rr('example.org', 'TXT',
                                               _dns_txt('v=spf1 include:_spf.example.org ~all'),
                                               ttl=3600)]))),
    ]


def sec_dns_caa():
    """A CAA lookup. The answer names itself with a compression pointer back to
    the question rather than repeating the name."""
    return [
        rec(1737752513, 0, _udp4('10.1.6.100', '10.1.6.1', MAC_CLIENT, MAC_SERVER,
                                 22350, 53, _dns_query(0x2006, 'example.org', 'CAA'))),
        rec(1737752514, 0, _udp4('10.1.6.1', '10.1.6.100', MAC_CLIENT, MAC_SERVER,
                                 53, 22350,
                                 _dns(0x2006, 0x8400,
                                      [_dns_question('example.org', 'CAA')],
                                      [_dns_rr(DNS_QUESTION_NAME, 'CAA',
                                               _dns_caa(0, 'issue', 'letsencrypt.org'),
                                               ttl=3600)]))),
    ]


def sec_dns_https_svcb():
    """An HTTPS record whose service parameters advertise h2 and h3"""
    alpn = _dns_txt('h2', 'h3')
    https = (struct.pack('>H', 1) + _dns_name('') +          # priority, target "."
             struct.pack('>HH', 1, len(alpn)) + alpn)        # SvcParam 1 is alpn
    return [
        rec(1737752515, 0, _udp4('10.1.7.100', '10.1.7.1', MAC_CLIENT, MAC_SERVER,
                                 22351, 53, _dns_query(0x2007, 'example.org', 'HTTPS'))),
        rec(1737752516, 0, _udp4('10.1.7.1', '10.1.7.100', MAC_CLIENT, MAC_SERVER,
                                 53, 22351,
                                 _dns(0x2007, 0x8400,
                                      [_dns_question('example.org', 'HTTPS')],
                                      [_dns_rr(DNS_QUESTION_NAME, 'HTTPS', https)]))),
    ]


def sec_dns_nsec():
    """An NSEC record: the next name in the zone and a bitmap of the types
    that name has"""
    nsec = _dns_name('next.example.org') + bytes.fromhex('00 06 60 01 80 08 00 03'.replace(' ', ''))
    return [
        rec(1737752517, 0, _udp4('10.1.8.100', '10.1.8.1', MAC_CLIENT, MAC_SERVER,
                                 22352, 53, _dns_query(0x2008, 'example.org', 'NSEC'))),
        rec(1737752518, 0, _udp4('10.1.8.1', '10.1.8.100', MAC_CLIENT, MAC_SERVER,
                                 53, 22352,
                                 _dns(0x2008, 0x8400,
                                      [_dns_question('example.org', 'NSEC')],
                                      [_dns_rr(DNS_QUESTION_NAME, 'NSEC', nsec, ttl=3600)]))),
    ]


def sec_dns_punycode():
    """An internationalized name in its punycode form"""
    return [
        rec(1737752519, 0, _udp4('10.1.9.100', '10.1.9.1', MAC_CLIENT, MAC_SERVER,
                                 22353, 53, _dns_query(0x2009, 'xn--nxasmq5b.com'))),
        rec(1737752520, 0, _udp4('10.1.9.1', '10.1.9.100', MAC_CLIENT, MAC_SERVER,
                                 53, 22353,
                                 _dns(0x2009, 0x8580,
                                      [_dns_question('xn--nxasmq5b.com')],
                                      [_dns_rr('xn--nxasmq5b.com', 'A', _dns_a('1.2.3.4'))]))),
    ]


def sec_dns_nxdomain():
    """A name that does not exist, so the answer carries rcode 3 and no records"""
    return [
        rec(1737752521, 0, _udp4('10.1.10.100', '10.1.10.1', MAC_CLIENT, MAC_SERVER,
                                 22354, 53, _dns_query(0x200a, 'nonexistent.example.org'))),
        rec(1737752522, 0, _udp4('10.1.10.1', '10.1.10.100', MAC_CLIENT, MAC_SERVER,
                                 53, 22354,
                                 _dns(0x200a, 0x8583,
                                      [_dns_question('nonexistent.example.org')]))),
    ]


def sec_dns_servfail():
    """A lookup the server fails, rcode 2"""
    return [
        rec(1737752523, 0, _udp4('10.1.11.100', '10.1.11.1', MAC_CLIENT, MAC_SERVER,
                                 22355, 53, _dns_query(0x200b, 'fail.example.org'))),
        rec(1737752524, 0, _udp4('10.1.11.1', '10.1.11.100', MAC_CLIENT, MAC_SERVER,
                                 53, 22355,
                                 _dns(0x200b, 0x8182,
                                      [_dns_question('fail.example.org')]))),
    ]


def sec_llmnr_query():
    """An LLMNR lookup for a host name, sent to the group address"""
    return [rec(1737752525, 0,
                _udp4('10.1.12.100', '224.0.0.252',
                      MAC_CLIENT, bytes.fromhex('01005e0000fc'),
                      5355, 5355, _dns_query(0x200c, 'mypc', flags=0x0000)))]


def sec_llmnr_response():
    """The unicast answer to it"""
    return [rec(1737752526, 0,
                _udp4('10.1.12.200', '10.1.12.100', MAC_CLIENT, MAC_SERVER,
                      5355, 5355,
                      _dns(0x200c, 0x8400, [_dns_question('mypc')],
                           [_dns_rr('mypc', 'A', _dns_a('10.1.12.200'), ttl=30)])))]


def sec_mdns_query():
    """An mDNS lookup, which uses transaction id zero"""
    return [rec(1737752527, 0,
                _udp4('10.1.13.100', '224.0.0.251',
                      MAC_CLIENT, bytes.fromhex('01005e0000fb'),
                      5353, 5353, _dns_query(0, 'mydevice.local', flags=0x0000)))]


def sec_mdns_response():
    """The answer, also multicast"""
    return [rec(1737752528, 0,
                _udp4('10.1.13.200', '224.0.0.251',
                      MAC_CLIENT, bytes.fromhex('01005e0000fb'),
                      5353, 5353,
                      _dns(0, 0x8400, [_dns_question('mydevice.local')],
                           [_dns_rr('mydevice.local', 'A', _dns_a('10.1.13.200'),
                                    ttl=120)])))]


def legacy_84_tcp_10_1_14_1_53_10_1_14_100_54321():
    """TCP 10.1.14.100:54321 <-> 10.1.14.1:53, 5 packets"""
    return [
        rec(1737752529, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f90800450000280001000040064a690a010e640a010e01d4310035000003e8"
            "000000005002"
            "2000872d0000"
        )),
        rec(1737752530, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f90800450000280001000040064a690a010e010a010e640035d431000007d0"
            "000003e95012"
            "20007f4c0000"
        )),
        rec(1737752531, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f90800450000280001000040064a690a010e640a010e01d4310035000003e9"
            "000007d15010"
            "20007f4d0000"
        )),
        rec(1737752532, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500004f0001000040064a420a010e640a010e01d4310035000003e9"
            "000007d15018"
            "200039ba00000025200d010000010000000000000774637074657374076578616d706c65036f72670000"
            "010001"
        )),
        rec(1737752533, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f90800450000720001000040064a1f0a010e010a010e640035d431000007d1"
            "000004335018"
            "20006e4000000048200d858000010001000000000774637074657374076578616d706c65036f72670000"
            "010001077463"
            "7074657374076578616d706c65036f726700000100010000012c00040a0a0a0a"
        )),
    ]


def sec_dns_authentic_data():
    """An answer on its own with the authentic data bit set"""
    return [
        rec(1737752534, 0, _udp4('10.1.15.1', '10.1.15.100', MAC_CLIENT, MAC_SERVER,
                                 53, 22356,
                                 _dns(0x200e, 0x81a0,
                                      [_dns_question('ad.example.org')],
                                      [_dns_rr(DNS_QUESTION_NAME, 'A', _dns_a('7.7.7.7'))]))),
    ]


def sec_dns_checking_disabled():
    """The same with the checking disabled bit instead"""
    return [
        rec(1737752535, 0, _udp4('10.1.16.1', '10.1.16.100', MAC_CLIENT, MAC_SERVER,
                                 53, 22357,
                                 _dns(0x200f, 0x8190,
                                      [_dns_question('cd.example.org')],
                                      [_dns_rr(DNS_QUESTION_NAME, 'A', _dns_a('8.8.8.8'))]))),
    ]


def sec_dns_answer_only():
    """An answer with no query ahead of it, naming itself in full"""
    return [
        rec(1737752536, 0, _udp4('10.1.17.1', '10.1.17.100', MAC_CLIENT, MAC_SERVER,
                                 53, 22358,
                                 _dns(0x2010, 0x8580,
                                      [_dns_question('truncated.example.org')],
                                      [_dns_rr('truncated.example.org', 'A',
                                               _dns_a('10.1.17.200'), ttl=3600)]))),
    ]


def sec_http_18():
    """HTTP over TCP: GET /api/search?key1=value1&key2=value2&foo=bar HTTP/1.1
    then HTTP/1.1 200 OK"""
    session = TCPSession('10.2.1.100', '10.2.1.1', 55001, 80, 1737752537,
                         swapMacs=False)
    return (session.handshake()
            + session.client(b'GET /api/search?key1=value1&key2=value2&foo=bar HTTP/1.1\r\n'
                             b'Host: api.example.com\r\n'
                             b'User-Agent: Mozilla/5.0 (Test; Enhanced) TestBrowser/2.0\r\n'
                             b'Cookie: session=abc123; user=john; tracking=xyz789\r\n'
                             b'Authorization: Basic dXNlcm5hbWU6cGFzc3dvcmQ=\r\n'
                             b'X-Forwarded-For: 192.168.1.100, 10.0.0.50\r\n'
                             b'Accept: application/json\r\n'
                             b'Accept-Language: en-US,en;q=0.9\r\n'
                             b'Cache-Control: no-cache\r\n'
                             b'Connection: keep-alive\r\n'
                             b'\r\n')
            + session.server(b'HTTP/1.1 200 OK\r\n'
                             b'Content-Type: application/json\r\n'
                             b'Content-Length: 27\r\n'
                             b'Set-Cookie: newsession=def456\r\n'
                             b'X-Custom-Header: custom-value\r\n'
                             b'Server: TestServer/1.0\r\n'
                             b'\r\n'
                             b'{"result":"success","id":1}'))


def sec_http_19():
    """HTTP over TCP: POST /login HTTP/1.1 then HTTP/1.1 302 Found"""
    session = TCPSession('10.2.2.100', '10.2.2.1', 55002, 80, 1737752542,
                         swapMacs=False)
    return (session.handshake()
            + session.client(b'POST /login HTTP/1.1\r\n'
                             b'Host: auth.example.com\r\n'
                             b'User-Agent: TestClient/1.0\r\n'
                             b'Content-Type: application/json\r\n'
                             b'Content-Length: 45\r\n'
                             b'\r\n'
                             b'{"username":"testuser","password":"testpass"}')
            + session.server(b'HTTP/1.1 302 Found\r\n'
                             b'Location: /dashboard\r\n'
                             b'Content-Length: 0\r\n'
                             b'\r\n'))


def sec_http_20():
    """HTTP over TCP: GET /nonexistent HTTP/1.1 then HTTP/1.1 404 Not Found"""
    session = TCPSession('10.2.3.100', '10.2.3.1', 55003, 80, 1737752547,
                         swapMacs=False)
    return (session.handshake()
            + session.client(b'GET /nonexistent HTTP/1.1\r\nHost: www.example.com\r\n\r\n')
            + session.server(b'HTTP/1.1 404 Not Found\r\n'
                             b'Content-Type: text/html\r\n'
                             b'Content-Length: 14\r\n'
                             b'\r\n'
                             b'Page not found'))


def sec_http_21():
    """HTTP over TCP: GET /error HTTP/1.1 then HTTP/1.1 500 Internal Server
    Error"""
    session = TCPSession('10.2.4.100', '10.2.4.1', 55004, 80, 1737752552,
                         swapMacs=False)
    return (session.handshake()
            + session.client(b'GET /error HTTP/1.1\r\nHost: www.example.com\r\n\r\n')
            + session.server(b'HTTP/1.1 500 Internal Server Error\r\n'
                             b'Content-Type: text/plain\r\n'
                             b'Content-Length: 21\r\n'
                             b'\r\n'
                             b'Internal Server Error'))


def sec_smtp_02():
    """SMTP over TCP: 220 mail.example.com ESMTP Postfix then EHLO
    client.example.com"""
    session = TCPSession('10.2.5.100', '10.2.5.1', 55005, 25, 1737752557,
                         swapMacs=False)
    return (session.handshake()
            + session.server(b'220 mail.example.com ESMTP Postfix\r\n')
            + session.client(b'EHLO client.example.com\r\n')
            + session.server(b'250-mail.example.com Hello\r\n'
                             b'250-SIZE 52428800\r\n'
                             b'250-8BITMIME\r\n'
                             b'250 STARTTLS\r\n')
            + session.client(b'MAIL FROM:<sender@example.com>\r\n')
            + session.server(b'250 OK\r\n')
            + session.client(b'RCPT TO:<recipient@example.org>\r\n')
            + session.server(b'250 OK\r\n')
            + session.client(b'DATA\r\n')
            + session.server(b'354 End data with <CR><LF>.<CR><LF>\r\n')
            + session.client(b'From: sender@example.com\r\n'
                             b'To: recipient@example.org\r\n'
                             b'Subject: Test Email Message\r\n'
                             b'Message-ID: <abc123@example.com>\r\n'
                             b'Date: Sat, 25 Jan 2025 12:00:00 +0000\r\n'
                             b'MIME-Version: 1.0\r\n'
                             b'Content-Type: text/plain; charset=utf-8\r\n'
                             b'User-Agent: TestMailer/1.0\r\n'
                             b'X-Received: from 192.168.1.100\r\n'
                             b'\r\n'
                             b'This is a test email message.\r\n'
                             b'.\r\n'))


def sec_tls_03():
    """A TLS session with 2 data packets"""
    session = TCPSession('10.2.6.100', '10.2.6.1', 55006, 443, 1737752570,
                         swapMacs=False)
    return (session.handshake()
            + session.client(bytes.fromhex('160301005501000051030300000000000000000000000000000000'
                                           '0000000000'
                                            '00000000000000000000000000061301130213030100002200000'
                                            '01700150000'
                                            '127365637572652e6578616d706c652e636f6d002b0003020304'))
            + session.server(bytes.fromhex('160303004a02000046030300000000000000000000000000000000'
                                           '0000000000'
                                            '00000000000000000000002000000000000000000000000000000'
                                            '00000000000'
                                            '000000000000000000000000130100')))


def sec_ssh_02():
    """SSH over TCP: SSH-2.0-OpenSSH_8.9p1 Ubuntu-3ubuntu0.1 then
    SSH-2.0-PuTTY_Release_0.78"""
    session = TCPSession('10.2.7.100', '10.2.7.1', 55007, 22, 1737752575,
                         swapMacs=False)
    return (session.handshake()
            + session.server(b'SSH-2.0-OpenSSH_8.9p1 Ubuntu-3ubuntu0.1\r\n')
            + session.client(b'SSH-2.0-PuTTY_Release_0.78\r\n'))


def sec_dhcp_discover_full():
    """A DHCP discover with the options a real client sends: its identifier,
    host name, vendor class and the list of options it wants back"""
    options = (_dhcp_option(53, bytes([1])) +                       # discover
               _dhcp_option(61, bytes([1]) + bytes.fromhex('001122334455')) +
               _dhcp_option(12, b'testclient') +                    # host name
               _dhcp_option(60, b'MSFT 5.0') +                      # vendor class
               _dhcp_option(55, bytes([1, 3, 6, 0x0f, 0x1f, 0x21, 0x2b, 0x2c,
                                       0x2e, 0x2f, 0x77, 0x79, 0xf9, 0xfc])) +
               bytes([0xff]))
    return [rec(1737752580, 0,
                _udp4('0.0.0.0', '255.255.255.255',
                      bytes.fromhex('001122334455'), bytes.fromhex('ffffffffffff'),
                      68, 67, _bootp(1, 0x12345678, '001122334455', options,
                                     flags=0x8000)))]   # ask for a broadcast reply


def sec_dhcp_offer():
    """The server's offer, with the address it is handing out and the usual
    lease, mask, router and name server options"""
    options = (_dhcp_option(53, bytes([2])) +                       # offer
               _dhcp_option(54, socket.inet_aton('192.168.1.1')) +  # server identifier
               _dhcp_option(51, struct.pack('>I', 86400)) +         # lease time
               _dhcp_option(1, socket.inet_aton('255.255.255.0')) +
               _dhcp_option(3, socket.inet_aton('192.168.1.1')) +
               _dhcp_option(6, socket.inet_aton('8.8.8.8')) +
               bytes([0xff]))
    return [rec(1737752581, 0,
                _udp4('192.168.1.1', '192.168.1.100',
                      bytes.fromhex('00aabbccddee'), bytes.fromhex('001122334455'),
                      67, 68, _bootp(2, 0x12345678, '001122334455', options,
                                     yiaddr='192.168.1.100', siaddr='192.168.1.1')))]


def legacy_97_udp_10_2_8_1_161_10_2_8_100_55008():
    """UDP 10.2.8.100:55008 <-> 10.2.8.1:161, 1 packet"""
    return [
        rec(1737752582, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f9080045000055000100004011562f0a0208640a020801d6e000a1004134f0"
            "303e02010004"
            "067075626c6963a0310204123456780201000201003023300f060b2b0601020101010005003010060c2b"
            "060102010103"
            "000500"
        )),
    ]


def sec_irc_02():
    """IRC over TCP: :irc.example.com 001 testuser :Welcome to the Example IRC
    Network then NICK testuser"""
    session = TCPSession('10.2.9.100', '10.2.9.1', 55009, 6667, 1737752583,
                         swapMacs=False)
    return (session.handshake()
            + session.server(b':irc.example.com 001 testuser :Welcome to the Example IRC Network\r'
                             b'\n')
            + session.client(b'NICK testuser\r\n')
            + session.client(b'USER testuser 0 * :Test User\r\n')
            + session.client(b'JOIN #testchannel\r\n'))


def sec_mysql_02():
    """A MYSQL session with 1 data packet"""
    session = TCPSession('10.2.10.100', '10.2.10.1', 55010, 3306, 1737752590,
                         swapMacs=False)
    return (session.handshake()
            + session.server(bytes.fromhex('500000000a382e302e33322d4d7953514c00010000006162636465'
                                           '66676800ff'
                                            'ff210200ffff1500000000000000000000696a6b6c6d6e6f70717'
                                            '27374006d79'
                                            '73716c5f6e61746976655f70617373776f726400')))


def sec_kerberos_01():
    """A KERBEROS session with 1 data packet"""
    session = TCPSession('10.2.11.100', '10.2.11.1', 55011, 88, 1737752594,
                         swapMacs=False)
    return (session.handshake()
            + session.client(bytes.fromhex('6a818030817da103020105a20302010aa471306fa0070305000000'
                                           '0000a11330'
                                            '11a003020101a10a30081b067465737475736572a2101b0e45584'
                                            '14d504c452e'
                                            '434f4da3233021a003020102a11a30181b066b72627467741b0e4'
                                            '558414d504c'
                                            '452e434f4da511180f32303235303132353132303030305aa7060'
                                            '20412345678'
                                            'a8083006020112020117')))


def sec_radius_access_request():
    """An access request with a password, NAS address and port. The user name
    attribute understates its own length by two in this capture, and the
    message length is short by four, so both are given as they stand."""
    auth = bytes(range(16))
    return [rec(1737752598, 0,
                _udp4('10.2.12.100', '10.2.12.1', MAC_CLIENT, MAC_SERVER,
                      55012, 1812,
                      _radius(1, 1, auth,
                              [_radius_attr(1, b'testuser', length=8),
                               _radius_attr(2, auth),
                               _radius_attr(4, socket.inet_aton('192.168.1.100')),
                               _radius_attr(5, struct.pack('>I', 0))],
                              length=56)))]


def sec_ldap_02():
    """A LDAP session with 1 data packet"""
    session = TCPSession('10.2.13.100', '10.2.13.1', 55013, 389, 1737752599,
                         swapMacs=False)
    return (session.handshake()
            + session.client(bytes.fromhex('302e0201016029020103041a636e3d61646d696e2c64633d657861'
                                           '6d706c652c'
                                            '64633d636f6d80087465737470617373')))


def legacy_103_tcp_10_2_14_1_5432_10_2_14_100_55014():
    """TCP 10.2.14.100:55014 <-> 10.2.14.1:5432, 4 packets"""
    return [
        rec(1737752603, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f90800450000280001000040064a670a020e640a020e01d6e61538000003e8"
            "000000005002"
            "20006f730000"
        )),
        rec(1737752604, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f90800450000280001000040064a670a020e010a020e641538d6e6000007d0"
            "000003e95012"
            "200067920000"
        )),
        rec(1737752605, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f90800450000280001000040064a670a020e640a020e01d6e61538000003e9"
            "000007d15010"
            "200067930000"
        )),
        rec(1737752606, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f90800450000650001000040064a2a0a020e640a020e01d6e61538000003e9"
            "000007d15018"
            "2000b16e00000000003d0003000075736572007465737475736572006461746162617365007465737464"
            "62006170706c"
            "69636174696f6e5f6e616d65007073716c0000"
        )),
    ]


def sec_smb_02():
    """A SMB session with 2 data packets"""
    session = TCPSession('10.3.1.100', '10.3.1.1', 56001, 445, 1737752607,
                         swapMacs=False)
    return (session.handshake()
            + session.client(bytes.fromhex('00000068fe534d4240000000000000000000010000000000000000'
                                           '0001000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000240002000000000000000000000000000000000000000'
                                            '00000000000'
                                            '000000000000000002021002'))
            + session.server(bytes.fromhex('000000c0fe534d4240000000000000000000010001000000000000'
                                           '0000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000410001001002000000000000000000000000000000000'
                                            '00007000000'
                                            '00001000000010000000100000000000000000000000000000000'
                                            '00080003000'
                                            '000000004e544c4d53535000020000000e000e003800000000000'
                                            '00000000000'
                                            '0000000000000000000000004500580041004d0050004c004500')))


def sec_socks_02():
    """SOCKS over TCP: proxyuser proxypass"""
    session = TCPSession('10.3.2.100', '10.3.2.1', 56002, 1080, 1737752612,
                         swapMacs=False)
    return (session.handshake()
            + session.client(bytes.fromhex('05020002'))
            + session.server(bytes.fromhex('0502'))
            + session.client(b'\x01\tproxyuser\tproxypass')
            + session.server(bytes.fromhex('0100'))
            + session.client(bytes.fromhex('05010003127461726765742e6578616d706c652e636f6d0050'))
            + session.server(bytes.fromhex('050000015db8d8220050')))


def sec_oracle_02():
    """A ORACLE session with 1 data packet"""
    session = TCPSession('10.3.4.100', '10.3.4.1', 56004, 1521, 1737752627,
                         swapMacs=False)
    return (session.handshake()
            + session.client(bytes.fromhex('009300000001000000000139012c000008007fff00000000000100'
                                           '7100222844'
                                            '45534352495054494f4e3d28434f4e4e4543545f444154413d285'
                                            '34552564943'
                                            '455f4e414d453d4f52434c29284349443d2850524f4752414d3d7'
                                            '3716c706c75'
                                            '732928484f53543d636c69656e742e6578616d706c652e636f6d2'
                                            '92855534552'
                                            '3d6f7261636c657573657229292929')))


def legacy_108_udp_10_3_5_1_443_10_3_5_100_56005():
    """UDP 10.3.5.100:56005 <-> 10.3.5.1:443, 1 packet"""
    return [
        rec(1737752631, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f90800450000b90001000040115bc90a0305640a030501dac501bb00a5fb20"
            "c30000000108"
            "01010101010101010000408b000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "000000000000000000000000000000000000000000000000000000000000000000000000000000000000"
            "000000000000"
            "00000000000000"
        )),
    ]


def sec_tls_04():
    """A TLS session with 2 data packets"""
    session = TCPSession('10.3.6.100', '10.3.6.1', 56006, 443, 1737752632,
                         swapMacs=False)
    return (session.handshake()
            + session.client(bytes.fromhex('160301004b01000047030300000000000000000000000000000000'
                                           '0000000000'
                                            '0000000000000000000000000004130113020100001a000000160'
                                            '01400001163'
                                            '657274732e6578616d706c652e636f6d'))
            + session.server(bytes.fromhex('160303025a02000046030300000000000000000000000000000000'
                                           '0000000000'
                                            '00000000000000000000002000000000000000000000000000000'
                                            '00000000000'
                                            '0000000000000000000000001301000b00020c000209000206308'
                                            '20202308201'
                                            '6aa00302010202023039300d06092a864886f70d01010b0500302'
                                            'e3110300e06'
                                            '035504030c0754657374204341311a3018060355040a0c1154657'
                                            '374204f7267'
                                            '616e697a6174696f6e301e170d3235303130313030303030305a1'
                                            '70d32363031'
                                            '30313030303030305a304a311a301806035504030c11636572747'
                                            '32e6578616d'
                                            '706c652e636f6d31143012060355040a0c0b4578616d706c65204'
                                            '96e63311630'
                                            '14060355040b0c0d4954204465706172746d656e7430820094300'
                                            'd06092a8648'
                                            '86f70d01010105000382008100000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000a31c301a30180603551d1104113'
                                            '00f820d2a2e'
                                            '6578616d706c652e636f6d300d06092a864886f70d01010b05000'
                                            '38200810000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '000000000')))


def sec_ftp_01():
    """FTP over TCP: 220 Welcome to Example FTP Server then USER ftpuser"""
    session = TCPSession('10.3.7.100', '10.3.7.1', 56007, 21, 1737752637,
                         swapMacs=False)
    return (session.handshake()
            + session.server(b'220 Welcome to Example FTP Server\r\n')
            + session.client(b'USER ftpuser\r\n')
            + session.server(b'331 Password required\r\n')
            + session.client(b'PASS secretpassword\r\n')
            + session.server(b'230 Login successful\r\n'))


def sec_icmp_unreachable():
    """ICMP destination unreachable, host unreachable, quoting the IP and UDP
    header of the packet that caused it"""
    quoted = _ip4_raw('10.3.8.100', '192.168.1.1', 17,
                      struct.pack('>HHHH', 12345, 80, 8, 0xfb44))
    return [rec(1737752645, 0,
                _eth_ip('10.3.8.1', '10.3.8.100',
                        bytes.fromhex('6a70c5aff1f9'), bytes.fromhex('942a6fee8c83'),
                        1, _icmp(3, 1, bytes(4) + quoted)))]


def sec_icmp_time_exceeded():
    """ICMP time exceeded, quoting the header that ran out of hops"""
    quoted = _ip4_raw('10.3.9.100', '192.168.1.1', 17,
                      struct.pack('>HHHH', 12346, 80, 8, 0xfa43))
    return [rec(1737752646, 0,
                _eth_ip('10.3.9.1', '10.3.9.100',
                        bytes.fromhex('6a70c5aff1f9'), bytes.fromhex('942a6fee8c83'),
                        1, _icmp(11, 0, bytes(4) + quoted)))]


def sec_ssh_03():
    """SSH over TCP: SSH-2.0-OpenSSH_8.9 FreeBSD-20230101 then
    SSH-2.0-libssh2_1.10.0"""
    session = TCPSession('10.4.1.100', '10.4.1.1', 57001, 22, 1737752647,
                         swapMacs=False)
    return (session.handshake()
            + session.server(b'SSH-2.0-OpenSSH_8.9 FreeBSD-20230101\r\n')
            + session.client(b'SSH-2.0-libssh2_1.10.0\r\n')
            + session.client(bytes.fromhex('0000017c0614000000000000000000000000000000000000004263'
                                           '7572766532'
                                            '353531392d7368613235362c656364682d736861322d6e6973747'
                                            '03235362c64'
                                            '69666669652d68656c6c6d616e2d67726f757031342d736861323'
                                            '53600000025'
                                            '7373682d656432353531392c7273612d736861322d3531322c727'
                                            '3612d736861'
                                            '322d323536000000386165733235362d67636d406f70656e73736'
                                            '82e636f6d2c'
                                            '6165733132382d67636d406f70656e7373682e636f6d2c6165733'
                                            '235362d6374'
                                            '72000000386165733235362d67636d406f70656e7373682e636f6'
                                            'd2c61657331'
                                            '32382d67636d406f70656e7373682e636f6d2c6165733235362d6'
                                            '37472000000'
                                            '1b686d61632d736861322d3235362c686d61632d736861322d353'
                                            '1320000001b'
                                            '686d61632d736861322d3235362c686d61632d736861322d35313'
                                            '2000000156e'
                                            '6f6e652c7a6c6962406f70656e7373682e636f6d000000156e6f6'
                                            'e652c7a6c69'
                                            '62406f70656e7373682e636f6d000000000000000000000000000'
                                            '00000000000')))


def legacy_114_udp_10_4_2_1_161_10_4_2_100_57002():
    """UDP 10.4.2.100:57002 <-> 10.4.2.1:161, 2 packets"""
    return [
        rec(1737752653, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500004700010000401162390a0402640a040201deaa00a10033211d"
            "302f02010104"
            "067075626c6963a02202040000000102010002010030143012060e2b060102010105000500"
        )),
        rec(1737752654, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f9080045000054000100004011622c0a0402010a04026400a1deaa00409858"
            "303c02010104"
            "067075626c6963a22f0204000000010201000201003021301f060e2b06010201010500040d746573742d"
            "726f75746572"
            "2d31"
        )),
    ]


def legacy_115_udp_10_4_2_1_161_10_4_2_100_57003():
    """UDP 10.4.2.1:161 <-> 10.4.2.100:57003, 1 packet"""
    return [
        rec(1737752655, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f9080045000043000100004011623d0a0402010a04026400a1deab002fd698"
            "302502010104"
            "067075626c6963a218020102020102020101300d300b06072b0601020101010500"
        )),
    ]


def sec_postgres_02():
    """A POSTGRES session with 2 data packets"""
    session = TCPSession('10.4.3.100', '10.4.3.1', 57004, 5432, 1737752656,
                         swapMacs=False)
    return (session.handshake()
            + session.client(bytes.fromhex('000000450003000075736572006170707573657200646174616261'
                                           '7365006d79'
                                            '6170706462006170706c69636174696f6e5f6e616d65004d79417'
                                            '0706c696361'
                                            '74696f6e00636c69656e745f656e636f64696e670055544638000'
                                            '0'))
            + session.server(bytes.fromhex('520000000800000000')))


def sec_kerberos_02():
    """A KERBEROS session with 1 data packet"""
    session = TCPSession('10.4.4.100', '10.4.4.1', 57005, 88, 1737752661,
                         swapMacs=False)
    return (session.handshake()
            + session.client(bytes.fromhex('6a819130818ea103020105a20302010aa48181307fa00703050000'
                                           '000000a115'
                                            '3013a003020101a10c300a1b086a6f686e2e646f65a2121b10434'
                                            'f52502e4558'
                                            '414d504c452e434f4da3253023a003020102a11c301a1b066b726'
                                            '27467741b10'
                                            '434f52502e4558414d504c452e434f4da511180f3230323630313'
                                            '03131323030'
                                            '30305aa705020300614ea8083006020112020111')))


def sec_radius_with_calling_station():
    """An access request naming the calling station and the framed address,
    and the accept that follows. A stray zero byte sits after the user name
    in this capture."""
    return [
        rec(1737752665, 0, _udp4('10.4.5.100', '10.4.5.1', MAC_CLIENT, MAC_SERVER,
                                 57006, 1812,
                                 _radius(1, 5, bytes(16),
                                         [_radius_attr(1, b'testuser'),
                                          b'\0',
                                          _radius_attr(2, bytes(16)),
                                          _radius_attr(4, socket.inet_aton('192.168.100.1')),
                                          _radius_attr(5, struct.pack('>I', 1)),
                                          _radius_attr(31, b'AA-BB-CC-DD-EE-FF'),
                                          _radius_attr(8, socket.inet_aton('10.20.30.40'))]))),
        rec(1737752666, 0, _udp4('10.4.5.1', '10.4.5.100', MAC_CLIENT, MAC_SERVER,
                                 1812, 57006,
                                 _radius(2, 5, bytes(16),
                                         [_radius_attr(8, socket.inet_aton('10.20.30.40')),
                                          _radius_attr(6, struct.pack('>I', 2))]))),
    ]


def sec_mysql_03():
    """A MYSQL session with 2 data packets"""
    session = TCPSession('10.4.6.100', '10.4.6.1', 57007, 3306, 1737752667,
                         swapMacs=False)
    return (session.handshake()
            + session.server(bytes.fromhex('5b0000000a382e302e33322d307562756e7475302e32322e30342e'
                                           '3100010000'
                                            '00616263646566676800ffff210200ffff1500000000000000000'
                                            '000696a6b6c'
                                            '6d6e6f7071727374006d7973716c5f6e61746976655f706173737'
                                            '76f726400'))
            + session.client(bytes.fromhex('3200000185a60f0000000001210000000000000000000000000000'
                                           '0000000000'
                                            '00000000646261646d696e0014000000000000000000000000000'
                                            '00000000000'
                                            '0074657374646200')))


def sec_ldap_03():
    """A LDAP session with 2 data packets"""
    session = TCPSession('10.4.7.100', '10.4.7.1', 57008, 389, 1737752672,
                         swapMacs=False)
    return (session.handshake()
            + session.client(bytes.fromhex('3031020101602c0201030423636e3d61646d696e2c6f753d757365'
                                           '72732c6463'
                                            '3d6578616d706c652c64633d636f6d8000'))
            + session.server(bytes.fromhex('300c02010161070a010004000400')))


def sec_irc_03():
    """IRC over TCP: :irc.example.net 001 johndoe :Welcome to the Example IRC
    Network johnd then NICK johndoe"""
    session = TCPSession('10.4.8.100', '10.4.8.1', 57009, 6667, 1737752677,
                         swapMacs=False)
    return (session.handshake()
            + session.server(b':irc.example.net 001 johndoe :Welcome to the Example IRC Network jo'
                             b'hndoe!johndoe@10.4.8.100\r\n')
            + session.client(b'NICK johndoe\r\n')
            + session.client(b'USER johndoe 0 * :John Doe\r\n')
            + session.client(b'JOIN #programming,#security\r\n')
            + session.server(b':johndoe!johndoe@10.4.8.100 JOIN #programming\r\n'
                             b':johndoe!johndoe@10.4.8.100 JOIN #security\r\n'))


def sec_sctp_init_s1ap():
    """The same on the S1-AP port, with the tags the other way round"""
    return [rec(1737752685, 0,
                _eth_ip('10.4.9.100', '10.4.9.1', MAC_CLIENT, MAC_SERVER, 132,
                        _sctp_init(57010, 36412, 0x12345678,
                                   initiateTag=0xaabbccdd,
                                   initialTsn=0x11111111)))]


def sec_bgp_02():
    """A BGP session with 2 data packets"""
    session = TCPSession('10.4.10.100', '10.4.10.1', 57011, 179, 1737752686,
                         swapMacs=False)
    return (session.handshake()
            + session.client(bytes.fromhex('ffffffffffffffffffffffffffffffff001d0104fde900b40a040a'
                                           '6400'))
            + session.server(bytes.fromhex('ffffffffffffffffffffffffffffffff001d0104fdea00b40a040a'
                                           '0100')))


def sec_icmp_vlan():
    """An ICMP echo behind one 802.1Q tag, VLAN 100"""
    inner = _ip4_raw('10.5.1.100', '10.5.1.1', 1, _icmp_echo(b'vlan test'))
    return [rec(1737752691, 0,
                bytes.fromhex('66778899aabb') + bytes.fromhex('001122334455') +
                b'\x81\x00' + _vlan(100, 0x0800, inner))]


def sec_icmp_qinq():
    """The same inside two tags: an 0x88a8 service tag for VLAN 200 and an
    0x8100 customer tag for VLAN 300"""
    inner = _ip4_raw('10.5.2.100', '10.5.2.1', 1, _icmp_echo(b'qinq test'))
    return [rec(1737752692, 0,
                bytes.fromhex('66778899aabc') + bytes.fromhex('001122334456') +
                b'\x88\xa8' + _vlan(200, 0x8100, _vlan(300, 0x0800, inner)))]


def sec_icmp_ttl_extremes():
    """Two echo requests, one at the lowest time to live and one at the highest"""
    low = _ip4_raw('10.5.5.100', '10.5.5.1', 1, _icmp_echo(b'low ttl'), ttl=1)
    high = _ip4_raw('10.5.5.100', '10.5.5.1', 1, _icmp_echo(b'high ttl'), ttl=255)
    return [
        rec(1737752695, 0, _eth(MAC_SERVER, MAC_CLIENT, 0x0800, low)),
        rec(1737752696, 0, _eth(MAC_SERVER, MAC_CLIENT, 0x0800, high)),
    ]


def sec_udp_voip_port():
    """A packet on the usual RTP port, labelled with the marking it is meant
    to carry"""
    return [rec(1737752697, 0,
                _udp4('10.5.6.100', '10.5.6.1', MAC_CLIENT, MAC_SERVER,
                      5004, 5004, b'dscp ef voip', tos=0xb8))]   # expedited forwarding


def sec_udp_rtcp_port():
    """And one on the port beside it"""
    return [rec(1737752698, 0,
                _udp4('10.5.6.100', '10.5.6.1', MAC_CLIENT, MAC_SERVER,
                      5005, 5005, b'dscp af41', tos=0x88))]      # assured forwarding 41


def sec_icmp6_echo():
    """An ICMPv6 echo request, whose checksum covers an IPv6 pseudo header"""
    src, dst = '2001:db8::100', '2001:db8::1'
    return [rec(1737752699, 0,
                bytes.fromhex('66778899aabf') + bytes.fromhex('001122334459') +
                b'\x86\xdd' +
                _ipv6(src, dst, 58, _icmp6(128, 0, struct.pack('>HH', 0, 0), src, dst)))]


def sec_tcp_urg_only():
    """A lone TCP segment with just the urgent flag set"""
    return [rec(1737752700, 0,
                _eth_ip('10.5.7.100', '10.5.7.1', MAC_CLIENT, MAC_SERVER, 6,
                        _tcp(58001, 80, 1000, 0, 0x20, checksum=0x868c)))]


def sec_tcp_rst_only():
    """A lone reset"""
    return [rec(1737752701, 0,
                _eth_ip('10.5.7.100', '10.5.7.1', MAC_CLIENT, MAC_SERVER, 6,
                        _tcp(58002, 80, 1000, 0, 0x04, checksum=0x86a7)))]


def sec_tcp_fin_only():
    """A lone fin"""
    return [rec(1737752702, 0,
                _eth_ip('10.5.7.100', '10.5.7.1', MAC_CLIENT, MAC_SERVER, 6,
                        _tcp(58003, 80, 1000, 0, 0x01, checksum=0x86a9)))]


def sec_tcp_psh_only():
    """A lone push with nothing to push"""
    return [rec(1737752703, 0,
                _eth_ip('10.5.7.100', '10.5.7.1', MAC_CLIENT, MAC_SERVER, 6,
                        _tcp(58004, 80, 1000, 0, 0x08, checksum=0x86a1)))]


def sec_dns_query_to_google():
    """A DNS query for test.example.com to 8.8.8.8"""
    return [rec(1737752704, 0,
                _udp4('10.5.8.100', '8.8.8.8',
                      bytes.fromhex('6a70c5aff1f9'), bytes.fromhex('942a6fee8c83'),
                      12345, 53, _dns_query(0x1234, 'test.example.com')))]


def sec_dns_query_from_resolver():
    """The same question arriving from 1.1.1.1's port 53, so the parser sees a
    query whose source port is the DNS one"""
    return [rec(1737752705, 0,
                _udp4('10.5.8.100', '1.1.1.1',
                      bytes.fromhex('6a70c5aff1f9'), bytes.fromhex('942a6fee8c83'),
                      12346, 53, _dns_query(0x1234, 'test.example.com')))]


def sec_icmp_oui_cisco():
    """A plain ICMP echo whose addresses carry a Cisco OUI, for the OUI lookup"""
    return [rec(1737752708, 0,
                _eth_ip('10.5.11.100', '10.5.11.1',
                        bytes.fromhex('00000c123456'), bytes.fromhex('00000c789abc'),
                        1, _icmp_echo()))]


def sec_icmp_oui_vmware():
    """The same echo with a VMware OUI"""
    return [rec(1737752709, 0,
                _eth_ip('10.5.11.100', '10.5.11.2',
                        bytes.fromhex('005056123456'), bytes.fromhex('005056789abc'),
                        1, _icmp_echo()))]


def sec_icmp_oui_third():
    """And once more with a third OUI"""
    return [rec(1737752710, 0,
                _eth_ip('10.5.11.100', '10.5.11.3',
                        bytes.fromhex('001422123456'), bytes.fromhex('001422789abc'),
                        1, _icmp_echo()))]


def sec_tftp_read():
    """A TFTP read request and the first block of data"""
    return [
        rec(1737752800, 0, _udp4('10.20.4.100', '10.20.4.1', MAC_CLIENT, MAC_SERVER,
                                 49152, 69, _tftp(1, b'firmware.bin\0octet\0'))),
        rec(1737752801, 0, _udp4('10.20.4.1', '10.20.4.100', MAC_CLIENT, MAC_SERVER,
                                 69, 49152,
                                 _tftp(3, struct.pack('>H', 1) + b'A' * 64))),
    ]


def sec_tftp_write():
    """A TFTP write request and the acknowledgement of block zero that lets
    the client start sending"""
    return [
        rec(1737752802, 0, _udp4('10.20.4.101', '10.20.4.1', MAC_CLIENT, MAC_SERVER,
                                 49153, 69, _tftp(2, b'upload.txt\0octet\0'))),
        rec(1737752803, 0, _udp4('10.20.4.1', '10.20.4.101', MAC_CLIENT, MAC_SERVER,
                                 69, 49153, _tftp(4, struct.pack('>H', 0)))),
    ]


def sec_nbns_query():
    """A NetBIOS name query for a workstation"""
    return [rec(1737752810, 0,
                _udp4('10.20.7.100', '10.20.7.1', MAC_CLIENT, MAC_SERVER,
                      49152, 137,
                      _dns(0x1234, 0x0110,
                           [_dns_question(_nbns_name('WORKSTATION'), 'NB')])))]


def sec_nbns_response():
    """A NetBIOS name registration answer: the flags say the name is unique,
    and the address follows"""
    name = _nbns_name('FILESERVER')
    return [rec(1737752812, 0,
                _udp4('10.20.7.50', '10.20.7.1', MAC_CLIENT, MAC_SERVER,
                      49153, 137,
                      _dns(0x5678, 0x8500, [],
                           [_dns_rr(name, 'NB',
                                    struct.pack('>H', 0x4000) +   # unique name, M node
                                    socket.inet_aton('10.20.7.200'), ttl=300)],
                           counts=(0, 1, 0, 0))))]


def sec_stun():
    """A STUN binding request naming itself, and the 401 that comes back with
    the mapped addresses"""
    txid = bytes(range(1, 13))
    request = _stun(0x0001, txid,
                    [_stun_attr(0x0006, b'alice:bob'),      # username
                     _stun_attr(0x8022, b'Arkime-STUN/1.0'),  # software
                     _stun_attr(0x0014, b'example.com')])   # realm
    response = _stun(0x0101, txid,
                     [_stun_attr(0x0001, _stun_address('192.168.1.100', 12345)),
                      _stun_attr(0x0020, _stun_address('192.168.1.100', 12345, xor=True)),
                      _stun_attr(0x0016, _stun_address('10.20.8.50', 54321, xor=True)),
                      _stun_attr(0x0009, struct.pack('>HH', 0, 0x0401) +
                                 b'Unauthorized')])         # error code 401
    return [
        rec(1737752830, 0, _udp4('10.20.8.100', '10.20.8.1', MAC_CLIENT, MAC_SERVER,
                                 49200, 3478, request)),
        rec(1737752831, 0, _udp4('10.20.8.1', '10.20.8.100', MAC_CLIENT, MAC_SERVER,
                                 3478, 49200, response)),
    ]


def legacy_150_udp_10_20_9_1_500_10_20_9_100_500():
    """UDP 10.20.9.100:500 <-> 10.20.9.1:500, 2 packets"""
    return [
        rec(1737752840, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500008800010000401153d80a1409640a14090101f401f400744339"
            "aabbccdd1122"
            "3344000000000000000001100200000000000000006c0d00002c00000001000000010000002001010001"
            "000000180101"
            "000080010007800200028003000180040002000000244d532d4e65676f74696174696f6e20446973636f"
            "766572792043"
            "617061626c65"
        )),
        rec(1737752841, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500004c00010000401154140a1409010a14096401f401f400381760"
            "112233445566"
            "7788aabbccddeeff0011212022200000000000000030000000140000001001010001000000080100000c"
        )),
    ]


def legacy_152_udp_10_20_11_1_716_10_20_11_100_49400():
    """UDP 10.20.11.100:49400 <-> 10.20.11.1:716, 2 packets"""
    return [
        rec(1737752860, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f9080045000044000100004011501c0a140b640a140b01c0f802cc00306586"
            "000000280000"
            "0001123456780000000100028000000d00000201000d017465737475736572000000"
        )),
        rec(1737752861, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500002c00010000401150340a140b010a140b6402ccc0f8001828ac"
            "000000108000"
            "00021234567800000002"
        )),
    ]


def sec_imap_01():
    """IMAP: * OK IMAP4rev1 Service Ready then A001 SELECT 'INBOX'"""
    session = TCPSession('10.20.14.100', '10.20.14.1', 49600, 143, 1737752890,
                         step=0.0, swapMacs=False)
    return (session.handshake()
            + session.pace(1.0)
            + session.server(b'* OK IMAP4rev1 Service Ready\r\n')
            + session.client(b'A001 SELECT "INBOX"\r\n')
            + session.server(b'* 1 FETCH (BODY[HEADER.FIELDS (FROM TO CC SUBJECT)] {150}\r\n'
                             b'From: alice@example.com\r\n'
                             b'To: bob@example.com\r\n'
                             b'Cc: carol@example.com\r\n'
                             b'Subject: Test Email Subject\r\n'
                             b'\r\n'
                             b')\r\n'
                             b'A002 OK FETCH completed\r\n'))


def legacy_156_udp_10_20_15_1_88_10_20_15_100_49700():
    """UDP 10.20.15.100:49700 <-> 10.20.15.1:88, 2 packets"""
    return [
        rec(1737752900, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f90800450000b600010000401147aa0a140f640a140f01c224005800a252ba"
            "6a8197308194"
            "a103020105a20302010aa48187308184a00703050040810010a1153013a003020101a10c300a1b087465"
            "737475736572"
            "a20d1b0b4558414d504c452e434f4da320301ea003020102a11730151b066b72627467741b0b4558414d"
            "504c452e434f"
            "4da511180f32303330313233313233353935395aa611180f32303330313233313233353935395aa80b30"
            "090201120201"
            "11020117"
        )),
        rec(1737752901, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500006000010000401148000a140f010a140f640058c224004cf262"
            "7e423040a003"
            "020105a10302011ea603020106a90d1b0b4558414d504c452e434f4daa20301ea003020102a11730151b"
            "066b72627467"
            "741b0b4558414d504c452e434f4d"
        )),
    ]


def sec_oracle_03():
    """An Oracle TNS exchange of 1 packet"""
    session = TCPSession('10.20.16.100', '10.20.16.1', 49800, 1521,
                         1737752910, step=0.0, clientSeq=3000, serverSeq=4000,
                         swapMacs=False)
    return (session.handshake()
            + session.pace(1.0)
            + session.client(bytes.fromhex('007b0000010000000139012c000000000000000000000000005f00'
                                           '1c28444553'
                                            '4352495054494f4e3d28434f4e4e4543545f444154413d2853455'
                                            '2564943455f'
                                            '4e414d453d4f52434c29284349443d28484f53543d6462636c696'
                                            '56e742e6578'
                                            '616d706c652e636f6d2928555345523d6f7261757365722929292'
                                            '9')))


def legacy_158_udp_10_20_17_1_443_10_20_17_100_49900():
    """UDP 10.20.17.100:49900 <-> 10.20.17.1:443, 1 packet"""
    return [
        rec(1737752920, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500009700010000401143c90a1411640a141101c2ec01bb00831e43"
            "16fefd000000"
            "0000000000006e010000620000000000000062fefdfe74baaa41969e1eea0f154bebcd7c44b8e42e4c95"
            "d9a52d43178f"
            "d518040143000000041301c02f01000034000000150013000010746573742e6578616d706c652e636f6d"
            "002b000302fe"
            "fd000d0006000404010501000a0006000400170018"
        )),
    ]


def sec_dcerpc_01():
    """A DCE/RPC exchange of 2 packets"""
    session = TCPSession('10.20.19.100', '10.20.19.1', 50100, 135, 1737752940,
                         step=0.0, clientSeq=7000, serverSeq=8000,
                         swapMacs=False)
    return (session.handshake()
            + session.pace(1.0)
            + session.client(bytes.fromhex('05000b03100000004800000001000000d016d01600000000010000'
                                           '0000000100'
                                            '78563412341234121234123456789abc01000000045d888aeb1cc'
                                            '9119fe80800'
                                            '2b10486002000000'))
            + session.client(bytes.fromhex('050000031000000028000000020000001000000000000300010000'
                                           '0001000000'
                                            '0100000001000000')))


def sec_diameter_01():
    """A Diameter exchange of 1 packet"""
    session = TCPSession('10.20.21.100', '10.20.21.1', 50300, 3868,
                         1737752960, step=0.0, clientSeq=11000,
                         serverSeq=12000, swapMacs=False)
    return (session.handshake()
            + session.pace(1.0)
            + session.client(bytes.fromhex('010000a88000010100000000000000010000000100000108400000'
                                           '1a636c6965'
                                            '6e742e6578616d706c652e636f6d0000000001284000001365786'
                                            '16d706c652e'
                                            '636f6d00000001074000001573657373696f6e2d3132333435000'
                                            '00000000001'
                                            '40000014746573746469616d75736572000001254000001a73657'
                                            '27665722e65'
                                            '78616d706c652e636f6d00000000011b4000001a7365727665722'
                                            'e6578616d70'
                                            '6c652e636f6d0000')))


def sec_rdp_01():
    """A RDP exchange of 2 packets"""
    session = TCPSession('10.20.22.100', '10.20.22.1', 50400, 3389,
                         1737752970, step=0.0, clientSeq=13000,
                         serverSeq=14000, swapMacs=False)
    return (session.handshake()
            + session.pace(1.0)
            + session.client(bytes.fromhex('0300002d28e00000000100436f6f6b69653a206d73747368617368'
                                           '3d72647075'
                                            '7365720d0a0100080003000000'))
            + session.server(bytes.fromhex('030000130ed000000001000200080001000000')))


def sec_dns_mx_simple():
    """A straightforward MX lookup and its single answer"""
    return [
        rec(1737752980, 0, _udp4('10.20.23.100', '10.20.23.1', MAC_CLIENT, MAC_SERVER,
                                 54000, 53, _dns_query(0x3001, 'example.org', 'MX'))),
        rec(1737752981, 0, _udp4('10.20.23.1', '10.20.23.100', MAC_CLIENT, MAC_SERVER,
                                 53, 54000,
                                 _dns(0x3001, 0x8580,
                                      [_dns_question('example.org', 'MX')],
                                      [_dns_rr('example.org', 'MX',
                                               _dns_mx(10, 'mail.example.org'), ttl=3600)]))),
    ]


def sec_udp_ping_pong():
    """A pair of fixed size packets on a port with no parser, padded out with
    zeros"""
    return [
        rec(1737752982, 0, _udp4('10.20.24.100', '10.20.24.1', MAC_CLIENT, MAC_SERVER,
                                 55000, 9999, b'PING'.ljust(54, b'\0'))),
        rec(1737752983, 0, _udp4('10.20.24.1', '10.20.24.100', MAC_CLIENT, MAC_SERVER,
                                 9999, 55000, b'PONG'.ljust(54, b'\0'),
                                 tos=0xb8)),           # the answer comes back marked
    ]


def sec_ntp_exchange():
    """An NTPv4 request and the answer from a stratum 1 server on GPS"""
    return [
        rec(1737752984, 0, _udp4('10.20.25.100', '10.20.25.1', MAC_CLIENT, MAC_SERVER,
                                 55001, 123, _ntp(0, 4, 3, poll=6, precision=-20))),
        rec(1737752985, 0, _udp4('10.20.25.1', '10.20.25.100', MAC_CLIENT, MAC_SERVER,
                                 123, 55001, _ntp(0, 4, 4, stratum=1, poll=6,
                                                  precision=-20, refid=b'GPS'))),
    ]


def legacy_167_udp_10_20_26_1_162_10_20_26_100_55002():
    """UDP 10.20.26.100:55002 <-> 10.20.26.1:162, 1 packet"""
    return [
        rec(1737752986, 0, bytes.fromhex(
            "942a6fee8c836a70c5aff1f908004500004f00010000401132110a141a640a141a01d6da00a2003b67e8"
            "303102010104"
            "067075626c6963a72402010102010002010030193017060a2b06010603010104010006092b0601060301"
            "010503"
        )),
    ]


def sec_ssh_04():
    """SSH over TCP: SSH-2.0-OpenSSH_8.9 then SSH-2.0-ArkimeTest_1.0"""
    session = TCPSession('10.20.27.100', '10.20.27.1', 56000, 22, 1737752990,
                         serverSeq=5000, swapMacs=False)
    return (session.handshake()
            + session.server(b'SSH-2.0-OpenSSH_8.9\r\n')
            + session.client(b'SSH-2.0-ArkimeTest_1.0\r\n')
            + session.client(bytes.fromhex('000000f00614000000000000000000000000000000000000002f63'
                                           '7572766532'
                                            '353531392d7368613235362c6469666669652d68656c6c6d616e2'
                                            'd67726f7570'
                                            '31342d736861323536000000187373682d656432353531392c727'
                                            '3612d736861'
                                            '322d353132000000216165733235362d67636d406f70656e73736'
                                            '82e636f6d2c'
                                            '6165733132382d637472000000216165733235362d67636d406f7'
                                            '0656e737368'
                                            '2e636f6d2c6165733132382d6374720000000d686d61632d73686'
                                            '1322d323536'
                                            '0000000d686d61632d736861322d323536000000046e6f6e65000'
                                            '000046e6f6e'
                                            '6500000000000000000000000000000000000000'))
            + session.server(bytes.fromhex('000001680514000000000000000000000000000000000000002f63'
                                           '7572766532'
                                            '353531392d7368613235362c6469666669652d68656c6c6d616e2'
                                            'd67726f7570'
                                            '31342d736861323536000000257373682d656432353531392c727'
                                            '3612d736861'
                                            '322d3531322c7273612d736861322d32353600000038616573323'
                                            '5362d67636d'
                                            '406f70656e7373682e636f6d2c6165733132382d67636d406f706'
                                            '56e7373682e'
                                            '636f6d2c6165733235362d637472000000386165733235362d676'
                                            '36d406f7065'
                                            '6e7373682e636f6d2c6165733132382d67636d406f70656e73736'
                                            '82e636f6d2c'
                                            '6165733235362d6374720000001b686d61632d736861322d32353'
                                            '62c686d6163'
                                            '2d736861322d3531320000001b686d61632d736861322d3235362'
                                            'c686d61632d'
                                            '736861322d353132000000156e6f6e652c7a6c6962406f70656e7'
                                            '373682e636f'
                                            '6d000000156e6f6e652c7a6c6962406f70656e7373682e636f6d0'
                                            '00000000000'
                                            '000000000000000000000000'))
            + session.server(bytes.fromhex('000000400721000000330000000b7373682d656432353531390000'
                                           '0020000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000')))


def sec_mqtt_02():
    """MQTT over TCP: 22 sensors/temperature {'temp': 22.5, 'unit': 'C'}"""
    session = TCPSession('10.20.28.100', '10.20.28.1', 57000, 1883,
                         1737753000, serverSeq=5000, swapMacs=False)
    return (session.handshake()
            + session.client(bytes.fromhex('104800044d51545404ce003c000f61726b696d652d746573742d30'
                                           '3031000e64'
                                            '6576696365732f73746174757300076f66666c696e65000874657'
                                            '37475736572'
                                            '00087465737470617373'))
            + session.server(bytes.fromhex('20020000'))
            + session.client(b'22\x00\x13sensors/temperature\x00\x01{"temp": 22.5, "unit": "C"}')
            + session.server(bytes.fromhex('40020001')))


def sec_radius_tunnel_endpoint():
    """An access request and an accept carrying a tunnel client endpoint"""
    auth = bytes(range(1, 17))
    return [
        rec(1737753010, 0, _udp4('10.20.29.100', '10.20.29.1', MAC_CLIENT, MAC_SERVER,
                                 58000, 1812,
                                 _radius(1, 1, auth,
                                         [_radius_attr(1, b'testuser'),
                                          _radius_attr(4, socket.inet_aton('10.20.29.1'))]))),
        rec(1737753011, 0, _udp4('10.20.29.1', '10.20.29.100', MAC_CLIENT, MAC_SERVER,
                                 1812, 58000,
                                 _radius(2, 1, auth,
                                         [_radius_attr(66, b'192.168.100.50'),
                                          _radius_attr(8, socket.inet_aton('172.16.1.100'))]))),
    ]


def sec_tls_05():
    """A TLS session with 2 data packets"""
    session = TCPSession('10.20.30.100', '10.20.30.1', 59000, 443, 1737753020,
                         serverSeq=5000, swapMacs=False)
    return (session.handshake()
            + session.client(bytes.fromhex('160301002d01000029030301010101010101010101010101010101'
                                           '0101010101'
                                            '0101010101010101010101000002002f0100'))
            + session.server(bytes.fromhex('160303032702000026030302020202020202020202020202020202'
                                           '0202020202'
                                            '020202020202020202020200002f000b0002f90002f60002f3308'
                                            '202ef308201'
                                            'd7a00302010202041234abcd300d06092a864886f70d01010b050'
                                            '0302f310b30'
                                            '09060355040613025553310f300d060355040a0c0654657374434'
                                            '1310f300d06'
                                            '035504030c0654657374434130281711323530313135313230303'
                                            '0302b303533'
                                            '30181332303236303131353132303030302d30383030303b310b3'
                                            '00906035504'
                                            '0613025553310f300d060355040a0c06545a54657374311b30190'
                                            '6035504030c'
                                            '12747a746573742e6578616d706c652e636f6d30820121300d060'
                                            '92a864886f7'
                                            '0d01010105000382010e003082010902820100010101010101010'
                                            '10101010101'
                                            '01010101010101010101010101010101010101010101010101010'
                                            '10101010101'
                                            '01010101010101010101010101010101010101010101010101010'
                                            '10101010101'
                                            '01010101010101010101010101010101010101010101010101010'
                                            '10101010101'
                                            '01010101010101010101010101010101010101010101010101010'
                                            '10101010101'
                                            '01010101010101010101010101010101010101010101010101010'
                                            '10101010101'
                                            '01010101010101010101010101010101010101010101010101010'
                                            '10101010101'
                                            '01010101010101010101010101010101010101010101010101010'
                                            '10101010101'
                                            '010101010101010101010101010101010101010203010001300d0'
                                            '6092a864886'
                                            'f70d01010b0500038201010000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '00000000000000000000000000000000000000000000000000000'
                                            '00000000000'
                                            '000000000000000000000000')))


def sec_dhcpv6_relay():
    """A DHCPv6 solicit relayed on, and the reply coming back. Both carry a
    client identifier built from a link layer address."""
    def relay(msgType, innerType, mac):
        inner = (bytes([innerType]) + bytes.fromhex('abcdef') +      # transaction id
                 struct.pack('>HH', 1, 10) +                         # option 1, client id
                 struct.pack('>HH', 3, 1) + bytes.fromhex(mac))      # DUID from a link layer address
        return (bytes([msgType, 0]) +                                # message type, hop count
                socket.inet_pton(socket.AF_INET6, '2001:db8:dc::1') +
                socket.inet_pton(socket.AF_INET6, '2001:db8:dc::2') +
                struct.pack('>HH', 9, len(inner)) + inner)           # option 9, the relayed message

    client, server = '2001:db8:dc::100', '2001:db8:dc::200'
    cmac, smac = bytes.fromhex('02deadbeef01'), bytes.fromhex('02deadbeef02')
    return [
        rec(1748736301, 0,
            _eth(smac, cmac, 0x86dd,
                 _ipv6(client, server, 17,
                       _udp6(client, server, 546, 547,
                             relay(0x0c, 1, '02deadbeef01'),         # relay forward, solicit
                             checksum=0xffff)))),                    # not computed in this capture
        rec(1748736302, 0,
            _eth(cmac, smac, 0x86dd,
                 _ipv6(server, client, 17,
                       _udp6(server, client, 547, 546,
                             relay(0x0d, 2, '02deadbeef02'),         # relay reply, advertise
                             checksum=0xffff)))),
    ]


def legacy_175_udp_10_99_99_10_10000_10_99_99_20_443():
    """UDP 10.99.99.10:10000 <-> 10.99.99.20:443, 2 packets"""
    return [
        rec(1748736310, 0, bytes.fromhex(
            "00005e000101001c7f8105320800450004fe742700007d11e9e30a63630a0a636314271001bb04ea7d57"
            "cf0000000108"
            "5354c48bc75080b2000044d022b5e3e5568d474a63f9993393f0cbda03277d89308b46569d5330ec1ae2"
            "f90095139146"
            "7ab88a1748960f26b39621da3edbc9fe8eea20267c8ad386b19132388da212a031ebbf0d3456a5b38746"
            "2ed5f5df8be0"
            "851edea6093b8775f4e6561995211151959470d05d5ace50bb6daabee9fcaa0b2bd3bd77d9b0a7db5a01"
            "92e845ab9f08"
            "504305fddf600e15643aa5047a2a898584e5e63743b3d7b9602f244864093dde61123576bd99e451e6a0"
            "506f9914e938"
            "626bad4b7657a73ad9bc9dbc15b9769421be9a7aa088c5c424eb9dbcaba1484e00d93619a9578aeac5e0"
            "5266931f1cda"
            "04055955613a44d16fa6f611a793b493fc5c65bce4980c6abf948b9ea2ef0253a63a0f296a7d0b94c934"
            "8ad348dd213c"
            "42a19bbf885444b4920414e1c204d887eca23bb65d7caeaa801b054183f9f4b2019cacbb9561fc156afa"
            "886180888ec1"
            "5d124b3cd91d606c26c1f748a1a6c352db3c03a6c9869fe7e7300ea432071862b76a3c7493f430171ac8"
            "ec747eacb48a"
            "90a96d1df081d3fd1f16b5717006047d516d96300cdb472d481ea9d177161e11eb0c6ca55e1f15ef27c3"
            "c9e2c60baa24"
            "a7bc4c0863f90e93f8a1457bf88995176fb09e7c462511f6c661bfb7a98dbfe4ba8d7e30671ee8a68ce7"
            "47d7d853abd8"
            "b29914cb4d164e65db0dd7366dac9bff1f24bcfb955d7324d3300b36d5087d0fb53feb3d78df65cfb62c"
            "0fd4d55f578f"
            "caf5d8897f0aed09e08ea019ada136fffaf23a81a610f0c83323e7488ad913458429b15ea477785c96ec"
            "46f3b22527d2"
            "4f7a517fb172bc29154978be5e77166a0f42e596eb9c122641436096542782aa45aeec8560287ab3d05c"
            "e8b8ae9e8b6a"
            "a94d2247023d12699ee0e9466eba037f693b46d5c06c220e103eb3cd41efc4767d080eeea533675ff12e"
            "6d2e14ccea77"
            "54e5abe2455d3b261058b3cae97f1d44cba6ff814a9ffa8b90a4f73005544bdb1ac9f1e30337583df9b4"
            "301715fa5a06"
            "d3bb5098ed6aa582deb903501aa51b6477e1a759a004ca26cc0ad532c21e2f088a36dce810fb0daeda37"
            "fce2238f879e"
            "13124190115e8eeff83135827f5d6aabbe11082e49d99fd7817bde04a1fa372010287bf4a75b88f6e4f1"
            "cf7cd0b9b190"
            "813b4f18ebc0fcaa044e9b9b76e6be45d658dad130ee55fec72edd08feecca2b4d163e0412a6c1e96336"
            "dc9aaeb74404"
            "531205c53324558f4d02ececa202793356be095f3fcb419c57a95a1f979c1b037dbf0361583bb12a067f"
            "7d81366e03ae"
            "17cbfd715151f1a211b64ad64f95f910c359a57237ad942615a4827cd79bce4580055eb15e9dbe2c16f3"
            "babeae09bf48"
            "381ec0b47b3d104141a640d28de34ab3b51b673615121142908734de829235b564bb55dbee40e08487ec"
            "0480584e2b4c"
            "8f2628b334d58757a68465f196a78ab91a88f1078ec0825d213b40b625f351461bc1e6a4950815faa06b"
            "5d6b20326361"
            "501893d1448d85364a28542224338ed7befcd4bc3bf1ec8e364aa7e33f834c8ab67793c2a137557090f4"
            "cc710b3c0e1a"
            "5e83737ebe3d97b4574c32f5c6a82ae007213b3903a27a70cc5a2a4e3b7679315e768d9b64cd761296dd"
            "ee90d02c17a7"
            "05aef6aefe6ef43084ee8bae0aad48f50665aa31b92f63a31b007b0da22577889fe351dce185ca5558a6"
            "060fe79f54dd"
            "a0121cc4b613a41eccb55067780b8511967fd6c931ed589e90cbe7280bc2fb5846adb3a31024468a237c"
            "4607"
        )),
        rec(1748736311, 0, bytes.fromhex(
            "00005e000101001c7f8105320800450004fe742800007d11e9e20a63630a0a636314271001bb04eac8d1"
            "c40000000108"
            "5354c48bc75080b2000044d0ea25c43f9f63439a8caa4f9b885404cfcd17bcd2b8c04dbd630b1b078d34"
            "67f0da270194"
            "3f82ac9da42ab6ddd2939cdef82fb439976f40d70a39d0f2f7559d596d0c6a63a713ffb99cd10441fcd4"
            "d7e6b146a1e7"
            "620061cd78de1f5f09b11a85f3e73be3233d664062d58e596296ce9923d16e8c0570e7bbf696f845cd19"
            "716109b6dcbe"
            "6fb10d3bbef6c84fe0082240a91ec18645a2cdef86f3023843ccf9f432376bff4812e2ff74facd3fff6d"
            "8a0976b5b47a"
            "d7f23965f63b4981babde00430559964c1dee2a5ced5f4c952af311e00eee7b042394139451e0a128afc"
            "9737cf44d427"
            "38b88264625d4f87dcf11e477fa6fe77b582156a88d4ea99562019591712c1366058b147e7f12bc2879a"
            "61eb03043d70"
            "c30b3cd456879ee6c1199f2af9c879c4dac2e9c61bb4ad3eba73a742c0d696f328f79a167a58a06a3871"
            "c33d14cf42f6"
            "1fd7347d5a23bd095c6fc8dca1fb1afc1aad833ffd823102c1a0a23ba912d7711ea009d9ce6c138853ed"
            "070e0a12ae3e"
            "10dcfe79ded7c47aa3a03a4ba1a8535599c1ad49f17b27eff2943f980db9307283899ec4daa0c5b8d148"
            "1da65dbb9556"
            "0296347148b1b461e2363ea737e0c65ab3f2013a026f8e9133a278200eb282e0c8c59a2e9f003a4b2a95"
            "c0a80f48674e"
            "39c79964ec171041b5423e75f77ede6322f7d0599c3206f6d97998081022fb2a74d8d04c370f5ea2a1d5"
            "e13401874197"
            "c2f71a5d695d9b66393b1536ce26d6e1a3cafa3fca428b7f85c4bbec39778bbf14e2aef005361ba002aa"
            "affa19a79046"
            "ddf4d56138a81c98654b49a8627356112bc3a6214c38400265bd9920e3b7e63ff1e40bbb45c7d2c9e06d"
            "d9f6a759d7b0"
            "3e3e5613af32ba23ed3e264390fde74300dfe5773f1df1fd32c3c71b27847c5666eb051111e3b9af9ce8"
            "40b47e3dc583"
            "caa9824f929dcc0e46d9c4c6154ec8f00ec8808c496f48310ebfe5ef432662cd9103129afcab3cd2c25a"
            "10f470362ab4"
            "5800cd1e6af69ed7894fb151a8518dd68ff8c1b1284e2a34ae8acb6abe6b057e1d6201142596c1513896"
            "44a9cdd396d6"
            "53998ce85dbff20a752c2bd78eeefbc0906d197f0fbff50478f141d9ef436047258cd3aafbd046a88224"
            "93190f4ea7b6"
            "e5907f7df544dd097a4972aee9c971e9a686a807dbce8eb2e22d2b159562b79c38ef06421f8927b64225"
            "c4da9f71b67c"
            "eecb8c3528ff67deba2c203e76eabaf28df0f528525d06787ea5ee07c0eb684e87e6c307046a8083d46c"
            "26db791c7d04"
            "07ea3eb1145b21248ed91233ec0b7ea97d3758c914f1e4ae736be849717ca06d225b817fb621588970cf"
            "805355d988cf"
            "2d35eba338523e4bebb0c555329ac0c409d5bb5d49cfc1deb32f0bd106ff445d4ddd9a6dff33434af321"
            "7a9b17fb74f5"
            "22773589397a089c7df22341e805a5581610514b54c5fd289b87e65bbf90f135394b9204e9897b58b83c"
            "aab4fa96ec87"
            "662ffcd6cf12ea8f4d90b8d2aeca4743eb2c354f6e263702cd1b14caf30415fc346aa440e78d770f4e57"
            "71aad60c0c71"
            "d6bb5f3f8b900dd4ae1b2abe9b9fd2aaf930f30013c44dea244dc5b679dbe6776c968b90d6d6909967c9"
            "d33485c89ca1"
            "d60d4bc4be75783d4c7317215322f3920959b93e0aa022513088e2e8b4b8a7e94698e7a5e8f33cd79983"
            "cb33dd656b94"
            "d615053e75d8107d23ec0131bb57a5ea3731d7df0537254185975f8320b95b558e4f70363a86a16cfcbd"
            "12ee"
        )),
    ]


def sec_netflow5_v4():
    """NetFlow v5 over IPv4"""
    return _flow_export_v4(1700000001, '10.0.0.1', '10.0.0.2', 40000, 2055, _netflow5())


def sec_netflow5_v6():
    """The same NetFlow v5 datagram over IPv6"""
    return _flow_export_v6(1700000002, '2001:db8::1', '2001:db8::2', 40000, 2055, _netflow5())


def sec_netflow7_v4():
    """NetFlow v7 over IPv4"""
    return _flow_export_v4(1700000003, '10.0.0.3', '10.0.0.4', 40001, 2055, _netflow7())


def sec_netflow7_v6():
    """The same NetFlow v7 datagram over IPv6"""
    return _flow_export_v6(1700000004, '2001:db8::3', '2001:db8::4', 40001, 2055, _netflow7())


def sec_netflow9_v4():
    """NetFlow v9 over IPv4"""
    return _flow_export_v4(1700000005, '10.0.0.5', '10.0.0.6', 40002, 2055, _netflow9())


def sec_netflow9_v6():
    """The same NetFlow v9 datagram over IPv6"""
    return _flow_export_v6(1700000006, '2001:db8::5', '2001:db8::6', 40002, 2055, _netflow9())


def sec_ipfix_v4():
    """IPFIX over IPv4, on its own port"""
    return _flow_export_v4(1700000007, '10.0.0.7', '10.0.0.8', 40003, 4739, _ipfix())


def sec_ipfix_v6():
    """The same IPFIX message over IPv6"""
    return _flow_export_v6(1700000008, '2001:db8::7', '2001:db8::8', 40003, 4739, _ipfix())


def sec_sflow_v4():
    """sFlow over IPv4"""
    return _flow_export_v4(1700000009, '10.0.0.9', '10.0.0.10', 40004, 6343, _sflow())


def sec_sflow_v6():
    """The same sFlow datagram over IPv6"""
    return _flow_export_v6(1700000010, '2001:db8::9', '2001:db8::a', 40004, 6343, _sflow())


def sec_dns_edns_badvers():
    """An EDNS(0) answer whose extended rcode is 1, which with the header rcode
    of 0 makes rcode 16, BADVERS"""
    return [
        rec(1700000020, 0, _udp4('10.2.1.100', '10.2.1.1', MAC_CLIENT, MAC_SERVER,
                                 33001, 53,
                                 _dns_query(0x1234, 'edns-badvers.example.com'))),
        rec(1700000020, 10000, _udp4('10.2.1.1', '10.2.1.100', MAC_SERVER, MAC_CLIENT,
                                 53, 33001,
                                 _dns(0x1234, 0x8580,
                                      [_dns_question('edns-badvers.example.com')],
                                      additional=[_dns_opt(extendedRcode=1)]))),
    ]


def sec_dns_tcp_01():
    """A DNS TCP session with 1 data packet"""
    session = TCPSession('10.2.2.100', '10.2.2.1', 33002, 53, 1700000020,
                         usec=20000, step=0.01, serverSeq=9000)
    return (session.handshake()
            + session.client(bytes.fromhex('00112222010000010000000000000000020001'))
            + session.ack(SERVER)
            + session.fin()
            + session.fin(SERVER)
            + session.ack())

###############################################################################
# Builders for the plainer packets that used to be hex in the LEGACY block
###############################################################################
# The pair of addresses most of these synthetic packets use
MAC_CLIENT = bytes.fromhex('6a70c5aff1f9')
MAC_SERVER = bytes.fromhex('942a6fee8c83')

# The TCP sessions below draw their addresses from one of three pairs
MACS_DEFAULT = (MAC_CLIENT, MAC_SERVER)
MACS_SECOND = (bytes.fromhex('001122334455'), bytes.fromhex('66778899aabb'))
MACS_THIRD = (bytes.fromhex('001122334401'), bytes.fromhex('001122334402'))


def _csum(data):
    """The ones complement checksum IP, ICMP, UDP and IGMP all use"""
    if len(data) & 1:
        data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return (~s) & 0xffff


def _eth(dmac, smac, ethertype, body):
    return dmac + smac + struct.pack('>H', ethertype) + body


def _icmp(icmpType, code, body, checksum=None):
    """ICMP header with its checksum over type, code and body"""
    head = bytes([icmpType, code]) + b'\0\0'
    if checksum is None:
        checksum = _csum(head + body)
    return bytes([icmpType, code]) + struct.pack('>H', checksum) + body


def _icmp_echo(data=b'', ident=0, sequence=0):
    """An echo request, which is type 8 with an identifier and sequence"""
    return _icmp(8, 0, struct.pack('>HH', ident, sequence) + data)


def _ip4_raw(src, dst, proto, payload, ipid=1, ttl=64, tos=0):
    """Just the IPv4 header and payload, for the ones that go inside something
    else or behind a VLAN tag"""
    ip = struct.pack('>BBHHHBBH4s4s', 0x45, tos, 20 + len(payload), ipid, 0, ttl,
                     proto, 0, socket.inet_aton(src), socket.inet_aton(dst))
    return ip[:10] + struct.pack('>H', _csum(ip)) + ip[12:] + payload


def _vlan(vid, ethertype, body):
    """One 802.1Q tag: priority and CFI zero, then the id and what follows"""
    return struct.pack('>HH', vid, ethertype) + body


def _ipv6(src, dst, nextHeader, payload, hopLimit=64):
    return (struct.pack('>IHBB', 6 << 28, len(payload), nextHeader, hopLimit) +
            socket.inet_pton(socket.AF_INET6, src) +
            socket.inet_pton(socket.AF_INET6, dst) + payload)


def _icmp6(icmpType, code, body, src, dst):
    """ICMPv6, whose checksum covers an IPv6 pseudo header as well"""
    head = bytes([icmpType, code]) + b'\0\0' + body
    pseudo = (socket.inet_pton(socket.AF_INET6, src) +
              socket.inet_pton(socket.AF_INET6, dst) +
              struct.pack('>IBBBB', len(head), 0, 0, 0, 58))
    return bytes([icmpType, code]) + struct.pack('>H', _csum(pseudo + head)) + body


def _udp4(src, dst, smac, dmac, sport, dport, payload, checksum=None, tos=0,
          ipid=1):
    """Ethernet, IPv4 and UDP with the checksum filled in"""
    return _eth_ip(src, dst, smac, dmac, 17,
                   _udp(src, dst, sport, dport, payload, checksum), tos=tos,
                   ipid=ipid)


def _udp(src, dst, sport, dport, payload, checksum=None):
    """Just the UDP header and payload, for the ones inside a tunnel"""
    u = struct.pack('>HHHH', sport, dport, 8 + len(payload), 0)
    if checksum is None:
        pseudo = (socket.inet_aton(src) + socket.inet_aton(dst) +
                  struct.pack('>BBH', 0, 17, 8 + len(payload)))
        checksum = _csum(pseudo + u + payload)
    return u[:6] + struct.pack('>H', checksum) + payload


def _udp6(src, dst, sport, dport, payload, checksum=None):
    """UDP over IPv6, whose checksum covers an IPv6 pseudo header"""
    u = struct.pack('>HHHH', sport, dport, 8 + len(payload), 0)
    if checksum is None:
        pseudo = (socket.inet_pton(socket.AF_INET6, src) +
                  socket.inet_pton(socket.AF_INET6, dst) +
                  struct.pack('>IBBBB', 8 + len(payload), 0, 0, 0, 17))
        checksum = _csum(pseudo + u + payload)
    return u[:6] + struct.pack('>H', checksum) + payload


def _tcp(sport, dport, seq, ack, flags, payload=b'', window=8192,
         checksum=0, urgent=0):
    """A TCP header with no options. The checksums in these captures are not
    all computed, so they are passed in."""
    return (struct.pack('>HHIIBBHHH', sport, dport, seq, ack, 5 << 4, flags,
                        window, checksum, urgent) + payload)


def _sctp_init(sport, dport, verificationTag, initiateTag, initialTsn,
               rwnd=0xffff, outStreams=10, inStreams=10, checksum=0):
    """An SCTP packet holding one INIT chunk. The checksum is not computed in
    these captures."""
    chunk = (bytes([1, 0]) + struct.pack('>H', 20) +      # type 1 is INIT
             struct.pack('>IIHHI', initiateTag, rwnd, outStreams, inStreams,
                         initialTsn))
    return struct.pack('>HHII', sport, dport, verificationTag, checksum) + chunk


def _stun_attr(attrType, value):
    """One STUN attribute, padded out to a multiple of four bytes"""
    return (struct.pack('>HH', attrType, len(value)) + value +
            bytes(-len(value) % 4))


def _stun_address(ip, port, xor=False):
    """A STUN address attribute. The xor flavour hides the port and address
    behind the magic cookie."""
    address = struct.unpack('>I', socket.inet_aton(ip))[0]
    if xor:
        port ^= STUN_COOKIE >> 16
        address ^= STUN_COOKIE
    return bytes([0, 1]) + struct.pack('>HI', port, address)   # family 1 is IPv4


def _stun(msgType, transactionId, attributes):
    body = b''.join(attributes)
    return (struct.pack('>HHI', msgType, len(body), STUN_COOKIE) +
            transactionId + body)


def _radius(code, identifier, authenticator, attributes, length=None):
    """A RADIUS message. The length normally follows from the attributes."""
    body = b''.join(attributes)
    if length is None:
        length = 20 + len(body)
    return (bytes([code, identifier]) + struct.pack('>H', length) +
            authenticator + body)


def _radius_attr(attrType, value, length=None):
    """One attribute. Its length counts the type and length bytes too."""
    return bytes([attrType, 2 + len(value) if length is None else length]) + value


def _tftp(opcode, rest=b''):
    """A TFTP packet: the opcode and whatever that opcode carries"""
    return struct.pack('>H', opcode) + rest


def _nbns_name(name, suffix=0x00):
    """A NetBIOS name on the wire: padded to 15 characters plus a service
    suffix, then every byte split into two nibbles offset by 'A'"""
    raw = name.ljust(15)[:15].encode() + bytes([suffix])
    out = b''
    for b in raw:
        out += bytes([ord('A') + (b >> 4), ord('A') + (b & 0x0f)])
    return bytes([len(out)]) + out + b'\0'


def _ber(tag, value, length=None):
    """One BER element, with the short form length these packets all use"""
    return bytes([tag, len(value) if length is None else length]) + value


def _ntp(leap, version, mode, stratum=0, poll=0, precision=0, refid=b'',
         rest=b''):
    """A 48 byte NTP message, zero from the root delay on unless given"""
    head = (bytes([(leap << 6) | (version << 3) | mode, stratum, poll,
                   precision & 0xff]) +
            struct.pack('>II', 0, 0) +            # root delay, root dispersion
            refid.ljust(4, b'\0') + rest)
    return head.ljust(48, b'\0')


def _lldp_tlv(tlvType, value):
    return struct.pack('>H', (tlvType << 9) | len(value)) + value


def _esp(spi, sequence, ciphertext):
    return struct.pack('>II', spi, sequence) + ciphertext


def _arp(op, senderMac, senderIp, targetMac, targetIp):
    """Ethernet and IPv4 ARP: op 1 is a request, 2 a reply"""
    return (struct.pack('>HHBBH', 1, 0x0800, 6, 4, op) +
            bytes.fromhex(senderMac) + socket.inet_aton(senderIp) +
            bytes.fromhex(targetMac) + socket.inet_aton(targetIp))


_DNS_TYPE = {'A': 1, 'NS': 2, 'CNAME': 5, 'SOA': 6, 'PTR': 12, 'MX': 15,
             'TXT': 16, 'NB': 32, 'AAAA': 28, 'SRV': 33, 'OPT': 41, 'DS': 43,
             'RRSIG': 46, 'NSEC': 47, 'HTTPS': 65, 'CAA': 257}

STUN_COOKIE = 0x2112a442

# A compression pointer to offset 12, which is where the question name starts
DNS_QUESTION_NAME = b'\xc0\x0c'


def _dns_name(name):
    """A DNS name as length prefixed labels ending in a zero byte. Bytes are
    passed through so a compression pointer can be given instead."""
    if isinstance(name, bytes):
        return name
    if name == '':
        return b'\0'                    # the root, one empty label
    out = b''
    for label in name.split('.'):
        out += bytes([len(label)]) + label.encode()
    return out + b'\0'


def _dns_question(name, qtype='A', qclass=1):
    return _dns_name(name) + struct.pack('>HH', _DNS_TYPE[qtype], qclass)


def _dns_rr(name, rtype, rdata, ttl=300, rclass=1):
    """One resource record: name, type, class, ttl and the length prefixed
    record data"""
    return (_dns_name(name) +
            struct.pack('>HHIH', _DNS_TYPE[rtype], rclass, ttl, len(rdata)) +
            rdata)


def _dns(txid, flags, questions=(), answers=(), authority=(), additional=(),
         counts=None):
    """A DNS message. The counts normally come from the sections given, but
    can be overridden where a capture deliberately disagrees with them."""
    if counts is None:
        counts = (len(questions), len(answers), len(authority), len(additional))
    return (struct.pack('>HHHHHH', txid, flags, *counts) +
            b''.join(questions) + b''.join(answers) +
            b''.join(authority) + b''.join(additional))


def _dns_query(txid, name, qtype='A', qclass=1, flags=0x0100):
    """The common case: one question and nothing else"""
    return _dns(txid, flags, [_dns_question(name, qtype, qclass)])


def _dns_a(ip):
    return socket.inet_aton(ip)


def _dns_aaaa(ip):
    return socket.inet_pton(socket.AF_INET6, ip)


def _dns_mx(preference, name):
    return struct.pack('>H', preference) + _dns_name(name)


def _dns_txt(*strings):
    """Character strings, each with a length byte of its own"""
    return b''.join(bytes([len(x)]) + x.encode() for x in strings)


def _dns_caa(flags, tag, value):
    return bytes([flags, len(tag)]) + tag.encode() + value.encode()


def _dns_opt(udpSize=4096, extendedRcode=0, version=0, flags=0, rdata=b''):
    """The EDNS(0) pseudo record, which keeps the sender's UDP size in the
    class field and the extended rcode and version in the ttl"""
    return _dns_rr('', 'OPT', rdata, rclass=udpSize,
                   ttl=(extendedRcode << 24) | (version << 16) | flags)


def _igmp(igmpType, maxResponse, group, checksum=None):
    """IGMP, whose checksum covers the whole message"""
    body = bytes([igmpType, maxResponse]) + b'\0\0' + socket.inet_aton(group)
    if checksum is None:
        checksum = _csum(body)
    return bytes([igmpType, maxResponse]) + struct.pack('>H', checksum) + socket.inet_aton(group)


def _bootp(op, xid, chaddr, options, htype=1, hlen=6, flags=0,
           ciaddr='0.0.0.0', yiaddr='0.0.0.0', siaddr='0.0.0.0',
           giaddr='0.0.0.0'):
    """A BOOTP/DHCP message. The server name and file fields are always zero
    here, so the fixed part is padded out to the 236 bytes that come before
    the magic cookie."""
    fixed = (bytes([op, htype, hlen, 0]) +                # op htype hlen hops
             struct.pack('>IHH', xid, 0, flags) +         # xid secs flags
             socket.inet_aton(ciaddr) + socket.inet_aton(yiaddr) +
             socket.inet_aton(siaddr) + socket.inet_aton(giaddr) +
             bytes.fromhex(chaddr))                       # client hardware address
    return fixed.ljust(236, b'\0') + bytes.fromhex('63825363') + options


def _dhcp_option(code, value=b''):
    return bytes([code, len(value)]) + value



def _netflow5():
    """One NetFlow v5 datagram holding a single flow record"""
    header = (struct.pack('>HHIIII', 5, 1, 60000, 0x6553f100, 0, 1) +
              bytes([0, 0]) + struct.pack('>H', 0))   # engine type and id, sampling
    flow = (socket.inet_aton('10.1.1.1') + socket.inet_aton('10.2.2.2') +
            socket.inet_aton('0.0.0.0') +             # next hop
            struct.pack('>HH', 1, 2) +                # input and output interface
            struct.pack('>II', 10, 1000) +            # packets, bytes
            struct.pack('>II', 0, 60000) +            # first and last seen
            struct.pack('>HH', 12345, 80) +
            bytes([0, 0x10, 6, 0]) +                  # pad, tcp flags, protocol, tos
            struct.pack('>HH', 0, 0) +                # source and destination AS
            bytes([24, 24]) + bytes(2))               # prefix lengths, pad
    return header + flow


def _netflow7():
    """A NetFlow v7 datagram. Its record sits four bytes further in than the
    size of the v7 header alone would put it."""
    header = struct.pack('>HHIIIII', 7, 1, 60000, 0x6553f100, 0, 1, 0)
    flow = (socket.inet_aton('10.3.3.3') + socket.inet_aton('10.4.4.4') +
            socket.inet_aton('0.0.0.0') +
            struct.pack('>HH', 1, 2) +
            struct.pack('>II', 5, 500) +
            struct.pack('>II', 0, 60000) +
            struct.pack('>HH', 54321, 443) +
            bytes([0, 0x18, 6, 0]) +
            struct.pack('>HH', 0, 0) +
            bytes([24, 24]) + bytes(2) +
            struct.pack('>I', 0))                     # router that shortcut the flow
    return header + bytes(4) + flow


def _netflow9():
    """A NetFlow v9 datagram carrying just a template"""
    template = (struct.pack('>HH', 256, 3) +          # template id, field count
                struct.pack('>HH', 8, 4) +            # IPv4 source address
                struct.pack('>HH', 12, 4) +           # IPv4 destination address
                struct.pack('>HH', 2, 4))             # packet count
    header = struct.pack('>HHIIII', 9, 1, 60000, 0x6553f100, 1, 42)
    return header + struct.pack('>HH', 0, len(template) + 4) + template


def _ipfix():
    """An IPFIX message carrying the same template"""
    template = (struct.pack('>HH', 256, 3) +
                struct.pack('>HH', 8, 4) +
                struct.pack('>HH', 12, 4) +
                struct.pack('>HH', 2, 4))
    body = struct.pack('>HH', 2, len(template) + 4) + template   # set id 2 is a template
    return struct.pack('>HHIII', 10, 16 + len(body), 0x6553f100, 1, 99) + body


def _sflow():
    """An sFlow v5 datagram with no samples in it"""
    return (struct.pack('>II', 5, 1) +                # version, IPv4 agent address
            socket.inet_aton('10.99.99.99') +
            struct.pack('>IIII', 1, 1, 60000, 0))     # sub agent, sequence, uptime, samples


def _flow_export_v4(ts, src, dst, sport, dport, payload):
    return [rec(ts, 0, _udp4(src, dst, MACS_SECOND[0], MACS_SECOND[1],
                             sport, dport, payload, ipid=0x1234))]


def _flow_export_v6(ts, src, dst, sport, dport, payload):
    return [rec(ts, 0, _eth(MACS_SECOND[1], MACS_SECOND[0], 0x86dd,
                            _ipv6(src, dst, 17,
                                  _udp6(src, dst, sport, dport, payload))))]


# Which side of a conversation a packet comes from
CLIENT, SERVER = True, False


class TCPSession:
    """Builds one TCP conversation a packet at a time, keeping the sequence
    and acknowledgement numbers straight and timing each packet on a fixed
    grid. An "ack right after" packet is placed one microsecond behind the
    one before it instead, which is what these captures do after a fin."""

    def __init__(self, src, dst, sport, dport, start, usec=0, step=1.0,
                 macs=MACS_DEFAULT, window=8192, ipid=1,
                 clientSeq=1000, serverSeq=2000, ipv6=False, swapMacs=True):
        self.src, self.dst = src, dst
        self.sport, self.dport = sport, dport
        self.smac, self.dmac = macs
        self.window, self.ipid, self.ipv6 = window, ipid, ipv6
        # Some of these captures keep the same addresses on the frame in both
        # directions rather than swapping them
        self.swapMacs = swapMacs
        self.seq = {CLIENT: clientSeq, SERVER: serverSeq}
        self.stepUsec = int(round(step * 1000000))
        # The grid is stepped before each packet, so start one step behind
        self.sec, self.usec = start, usec - self.stepUsec
        self.lastSec, self.lastUsec = start, usec

    def _time(self, bump):
        if bump:
            self.lastSec, self.lastUsec = self.lastSec, self.lastUsec + 1
        else:
            self.usec += self.stepUsec
            while self.usec >= 1000000:
                self.usec -= 1000000
                self.sec += 1
            self.lastSec, self.lastUsec = self.sec, self.usec
        return self.lastSec, self.lastUsec

    def _packet(self, fromClient, flags, data, bump):
        if fromClient:
            src, dst, sport, dport = self.src, self.dst, self.sport, self.dport
            smac, dmac = self.smac, self.dmac
        else:
            src, dst, sport, dport = self.dst, self.src, self.dport, self.sport
            smac, dmac = (self.dmac, self.smac) if self.swapMacs else (self.smac, self.dmac)
        other = not fromClient
        # A syn has nothing to acknowledge yet
        ack = 0 if flags == 0x02 else self.seq[other]
        tcp = struct.pack('>HHIIBBHHH', sport, dport, self.seq[fromClient], ack,
                          5 << 4, flags, self.window, 0, 0) + data
        if self.ipv6:
            pseudo = (socket.inet_pton(socket.AF_INET6, src) +
                      socket.inet_pton(socket.AF_INET6, dst) +
                      struct.pack('>IBBBB', len(tcp), 0, 0, 0, 6))
        else:
            pseudo = (socket.inet_aton(src) + socket.inet_aton(dst) +
                      struct.pack('>BBH', 0, 6, len(tcp)))
        tcp = tcp[:16] + struct.pack('>H', _csum(pseudo + tcp)) + tcp[18:]

        # A syn or a fin takes a sequence number of its own, data takes one per byte
        self.seq[fromClient] += len(data) + (1 if flags & 0x03 else 0)

        if self.ipv6:
            frame = _eth(dmac, smac, 0x86dd, _ipv6(src, dst, 6, tcp))
        else:
            frame = _eth_ip(src, dst, smac, dmac, 6, tcp, ipid=self.ipid)
        sec, usec = self._time(bump)
        return [rec(sec, usec, frame)]

    def pace(self, step):
        """Change the spacing between the packets that follow. Several of
        these captures put the whole handshake on one timestamp and only then
        start stepping."""
        self.stepUsec = int(round(step * 1000000))
        return []

    def syn(self):
        return self._packet(CLIENT, 0x02, b'', False)

    def synack(self):
        return self._packet(SERVER, 0x12, b'', False)

    def ack(self, side=CLIENT, bump=False):
        return self._packet(side, 0x10, b'', bump)

    def data(self, side, payload):
        """One push with data on it"""
        return self._packet(side, 0x18, payload, False)

    def client(self, payload):
        return self.data(CLIENT, payload)

    def server(self, payload):
        return self.data(SERVER, payload)

    def fin(self, side=CLIENT):
        return self._packet(side, 0x11, b'', False)

    def rst(self, side=CLIENT):
        return self._packet(side, 0x04, b'', False)

    def handshake(self):
        return self.syn() + self.synack() + self.ack()

    def shutdown(self, first=CLIENT):
        """Each side sends a fin and the other answers it a microsecond later"""
        return (self.fin(first) + self.ack(not first, bump=True) +
                self.fin(not first) + self.ack(first, bump=True))


LEGACY_SECTIONS = [
    sec_http_01,
    sec_http_02,
    sec_http_03,
    sec_http_04,
    sec_http_05,
    sec_http_06,
    sec_http_07,
    sec_http_08,
    sec_http_09,
    sec_http_10,
    sec_http_11,
    sec_http_12,
    sec_http_13,
    sec_http_14,
    sec_http_15,
    sec_http_16,
    sec_winrm_01,
    sec_winrm_02,
    sec_winrm_03,
    sec_winrm_04,
    sec_dns_dnssec_answers,
    sec_dhcp_discover,
    sec_http_17,
    sec_ssh_01,
    sec_smtp_01,
    sec_irc_01,
    sec_icmp_ping_pair,
    sec_arp_request,
    sec_arp_reply,
    legacy_30_udp_10_0_9_1_161_10_0_9_100_54325,
    sec_mysql_01,
    sec_radius_minimal,
    sec_smb_01,
    sec_ldap_01,
    sec_socks_01,
    sec_postgres_01,
    sec_oracle_01,
    sec_tls_01,
    sec_bgp_01,
    sec_ospf_hello,
    sec_igmp_query,
    sec_lldp,
    sec_rpc_portmap,
    sec_rpc_nfs,
    sec_tds_01,
    sec_kerberos_as_req,
    sec_dtls_client_hello,
    sec_sctp_init,
    legacy_52_ether_00fe_001122334431_09002b000005,
    sec_esp,
    sec_tls_02,
    sec_pim_hello,
    legacy_64_udp_10_0_43_1_443_10_0_43_100_54345,
    sec_bitcoin_version,
    sec_ntp_client,
    sec_sip_invite,
    sec_mqtt_01,
    sec_dns_ns_with_glue,
    sec_dns_mx_with_glue,
    sec_dns_cname_chain,
    sec_dns_aaaa,
    sec_dns_txt_spf,
    sec_dns_caa,
    sec_dns_https_svcb,
    sec_dns_nsec,
    sec_dns_punycode,
    sec_dns_nxdomain,
    sec_dns_servfail,
    sec_llmnr_query,
    sec_llmnr_response,
    sec_mdns_query,
    sec_mdns_response,
    legacy_84_tcp_10_1_14_1_53_10_1_14_100_54321,
    sec_dns_authentic_data,
    sec_dns_checking_disabled,
    sec_dns_answer_only,
    sec_http_18,
    sec_http_19,
    sec_http_20,
    sec_http_21,
    sec_smtp_02,
    sec_tls_03,
    sec_ssh_02,
    sec_dhcp_discover_full,
    sec_dhcp_offer,
    legacy_97_udp_10_2_8_1_161_10_2_8_100_55008,
    sec_irc_02,
    sec_mysql_02,
    sec_kerberos_01,
    sec_radius_access_request,
    sec_ldap_02,
    legacy_103_tcp_10_2_14_1_5432_10_2_14_100_55014,
    sec_smb_02,
    sec_socks_02,
    sec_oracle_02,
    legacy_108_udp_10_3_5_1_443_10_3_5_100_56005,
    sec_tls_04,
    sec_ftp_01,
    sec_icmp_unreachable,
    sec_icmp_time_exceeded,
    sec_ssh_03,
    legacy_114_udp_10_4_2_1_161_10_4_2_100_57002,
    legacy_115_udp_10_4_2_1_161_10_4_2_100_57003,
    sec_postgres_02,
    sec_kerberos_02,
    sec_radius_with_calling_station,
    sec_mysql_03,
    sec_ldap_03,
    sec_irc_03,
    sec_sctp_init_s1ap,
    sec_bgp_02,
    sec_icmp_vlan,
    sec_icmp_qinq,
    sec_icmp_ttl_extremes,
    sec_udp_voip_port,
    sec_udp_rtcp_port,
    sec_icmp6_echo,
    sec_tcp_urg_only,
    sec_tcp_rst_only,
    sec_tcp_fin_only,
    sec_tcp_psh_only,
    sec_dns_query_to_google,
    sec_dns_query_from_resolver,
    sec_icmp_oui_cisco,
    sec_icmp_oui_vmware,
    sec_icmp_oui_third,
    sec_tftp_read,
    sec_tftp_write,
    sec_nbns_query,
    sec_nbns_response,
    sec_stun,
    legacy_150_udp_10_20_9_1_500_10_20_9_100_500,
    legacy_152_udp_10_20_11_1_716_10_20_11_100_49400,
    sec_imap_01,
    legacy_156_udp_10_20_15_1_88_10_20_15_100_49700,
    sec_oracle_03,
    legacy_158_udp_10_20_17_1_443_10_20_17_100_49900,
    sec_dcerpc_01,
    sec_diameter_01,
    sec_rdp_01,
    sec_dns_mx_simple,
    sec_udp_ping_pong,
    sec_ntp_exchange,
    legacy_167_udp_10_20_26_1_162_10_20_26_100_55002,
    sec_ssh_04,
    sec_mqtt_02,
    sec_radius_tunnel_endpoint,
    sec_tls_05,
    sec_dhcpv6_relay,
    legacy_175_udp_10_99_99_10_10000_10_99_99_20_443,
    sec_netflow5_v4,
    sec_netflow5_v6,
    sec_netflow7_v4,
    sec_netflow7_v6,
    sec_netflow9_v4,
    sec_netflow9_v6,
    sec_ipfix_v4,
    sec_ipfix_v6,
    sec_sflow_v4,
    sec_sflow_v6,
    sec_dns_edns_badvers,
    sec_dns_tcp_01,
]


def legacy():
    """The old LEGACY blob, byte for byte"""
    out = struct.pack("<IHHiIII", 0xa1b2c3d4, 2, 4, 0, 0, LEGACY_SNAPLEN, LEGACY_LINKTYPE)
    for section in LEGACY_SECTIONS:
        for record in section():
            out += record
    return out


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


# subjectAltName (alt.example.test) BEFORE keyUsage = keyCertSign only
_CERT_SAN_THEN_CERTSIGN = bytes.fromhex(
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

    CERT_SAN_THEN_CERTSIGN = _CERT_SAN_THEN_CERTSIGN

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

    ASREQ_RECORD = bytes.fromhex('0000010d6a82010930820105a103020105a20302010aa31530133011a1040202'
                                 '0080a20904073005a0030101ffa481e13081dea00703050040810010a1193017'
                                 'a003020101a110300e1b0c787878787878787878787824a21f1b1d7878787878'
                                 '7878787878787878782e7878787878782e7878782e434f4da3323030a0030201'
                                 '02a12930271b066b72627467741b1d78787878787878787878787878782e7878'
                                 '787878782e7878782e434f4da511180f32303337303931333032343830355aa6'
                                 '11180f32303337303931333032343830355aa706020434eb6deba81630140201'
                                 '120201170202ff7b0201800201180202ff79a91d301b3019a003020114a11204'
                                 '1078787878787878787878782020202020')
    FAKE_RECORD = bytes.fromhex('000101006a82010930820105a103020105a20302010aa31530133011a10402020'
                                '080a20904073005a0030101ffa481e13081dea00703050040810010a1193017a0'
                                '03020101a110300e1b0c787878787878787878787824a21f1b1d444553594e434'
                                '44553594e4344452e53594e4345442e4241442e434f4da3323030a003020102a1'
                                '2930271b066b72627467741b1d444553594e43444553594e4344452e53594e434'
                                '5442e4241442e434f4da511180f32303337303931333032343830355aa611180f'
                                '32303337303931333032343830355aa706020434eb6deba816301402011202011'
                                '70202ff7b0201800201180202ff79a91d301b3019a003020114a1120410787878'
                                '78787878')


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

    QUIC_CHLO = bytes.fromhex('0d11223344556677885130343301000000000000000000000000800143484c4f030'
                              '000005041440000000000534e49000f00000056455200130000007a65726f6c656e'
                              '2e6578616d706c65513034330000000000000000000000000000000000000000000'
                              '0000000000000000000')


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

    SMB_REQ = bytes.fromhex('0000002fff534d4272000000000000000000000000000000000000000000000000000'
                            '000000c00024e54204c4d20302e313200')
    SMB_RSP = bytes.fromhex('00000045ff534d4272000000008000000000000000000000000000000000000000000'
                            '000110000000000000000000000000000000000000000000000000000000000000000'
                            '00000000')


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

    QUERY = bytes.fromhex('beef0110000100000000000020464545464644464545494550464446454341434143414'
                          '34143414341434141410000200001')
    RESP = bytes.fromhex('beef85800000000100000000204645454646444645454945504644464543414341434143'
                         '41434143414341414100002000010000012c000600000a14084d')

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
    ssl_request = bytes.fromhex('200000018faa3a00ffffff0021000000000000000000000000000000000000000'
                                '0000000')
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

    def client_hello(sni, alpn=b'http/1.1', pad=0, pad_first=False, sid=b''):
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
        body = b'\x03\x03' + bytes(range(0x20, 0x40)) + bytes([len(sid)]) + sid
        body += struct.pack('>H', len(ciphers) * 2) + b''.join(struct.pack('>H', c) for c in ciphers)
        body += b'\x01\x00' + struct.pack('>H', len(exts)) + exts
        return b'\x01' + struct.pack('>I', len(body))[1:] + body

    def server_hello():
        exts = ext(0x002b, b'\x03\x04') + ext(0x0033, struct.pack('>HH', 0x001d, 32) + bytes(range(32, 64)))
        body = b'\x03\x03' + bytes(range(0x40, 0x60)) + b'\x00' + b'\x13\x01' + b'\x00'
        body += struct.pack('>H', len(exts)) + exts
        return b'\x02' + struct.pack('>I', len(body))[1:] + body

    return client_hello, server_hello


def sec_tls_hello_reassembly(small_records=False):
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
    #
    # small_records sessions, appended as their own section:
    #
    # Session 10.9.76.1:49811 -> 10.9.76.2:443 (Ethernet linktype):
    #   Client Hello in 7 byte records with a zero length record after every
    #   third one, in two TCP segments cut mid record. SNI tiny-records.example.
    #
    # Session 10.9.77.1:49812 -> 10.9.77.2:443 (Ethernet linktype):
    #   Client Hello in 1 byte records, more than TLS_MAX_MERGE of them before
    #   the SNI (too-many-records.example), so only a truncated hello is seen
    #   and the session is tagged tls:too-many-records.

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


    if small_records:
        hs = client_hello('tiny-records.example')
        tiny = b''
        for n, i in enumerate(range(0, len(hs), 7)):
            tiny += record(hs[i:i + 7])
            if n % 3 == 2:
                tiny += record(b'')
        out = session('10.9.76.1', '10.9.76.2', 49811, TS_START + 300, [tiny[:100], tiny[100:]])
        hs = client_hello('too-many-records.example', pad=2200, pad_first=True)
        many = record(hs[:4]) + b''.join(record(hs[i:i + 1]) for i in range(4, len(hs)))
        out += session('10.9.77.1', '10.9.77.2', 49812, TS_START + 400, [many])
        return out

    hs = client_hello('split-records.example')
    out = session('10.9.24.1', '10.9.24.2', 49801, TS_START, [record(hs[:60]), record(hs[60:])])
    rec = record(client_hello('short-segment.example'))
    out += session('10.9.25.1', '10.9.25.2', 49802, TS_START + 100, [rec[:3], rec[3:]])
    hs = client_hello('big-hello.example', pad=18500, pad_first=True)
    big = record(hs[:16384]) + record(hs[16384:])
    out += session('10.9.46.1', '10.9.46.2', 49803, TS_START + 200, [big[i:i + 1460] for i in range(0, len(big), 1460)])
    return out


def sec_tls_hrr():
    # Append TLS 1.3 HelloRetryRequest sessions to arkime_synthetic.pcap, shaped like an
    # OpenSSL handshake. The Client Hello offers an X25519MLKEM768 key share, so it takes
    # two TCP segments with the SNI in the second. The server retries for secp384r1, then
    # each side sends its compatibility ChangeCipherSpec before the second Client Hello
    # and the real Server Hello.
    #
    # Session 10.9.78.1:49821 -> 10.9.78.2:443 (Ethernet linktype):
    #   Both Client Hellos have SNI hrr-same.example, expect that one host and no
    #   tls:hrr-sni-mismatch tag.
    #
    # Session 10.9.79.1:49822 -> 10.9.79.2:443 (Ethernet linktype):
    #   First Client Hello has SNI hrr-first.example, the second hrr-other.example,
    #   expect both hosts and the tls:hrr-sni-mismatch tag.

    TS_START = 1700024800.0

    CLI_MAC = bytes.fromhex('02aa00002801')
    SRV_MAC = bytes.fromhex('02aa00002802')

    X25519MLKEM768 = 0x11ec
    SECP384R1 = 0x0018
    HRR_RANDOM = bytes.fromhex('cf21ad74e59a6111be1d8c021e65b891c2a211167abb8c5e079e09e2c8a8339c')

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

    def fill(n, seed):
        return bytes((seed * 29 + i * 11) & 0xff for i in range(n))

    def ext(etype, data):
        return struct.pack('>HH', etype, len(data)) + data

    def u16s(vals):
        return b''.join(struct.pack('>H', v) for v in vals)

    def handshake(hstype, body):
        return bytes([hstype]) + struct.pack('>I', len(body))[1:] + body

    def record(rtype, body, ver=b'\x03\x03'):
        return bytes([rtype]) + ver + struct.pack('>H', len(body)) + body

    def client_hello(sni, seed, group, share):
        ciphers = u16s([0x1302, 0x1303, 0x1301, 0xc02c, 0xc030, 0xc02b, 0xc02f, 0xcca9, 0xcca8,
                        0xc024, 0xc028, 0xc023, 0xc027, 0x009f, 0x009e, 0x006b, 0x0067])
        groups = u16s([X25519MLKEM768, 0x11eb, 0x11ee, 0x001d, 0x0017, 0x001e, SECP384R1, 0x0019, 0x0100, 0x0101])
        algos = u16s([0x0905, 0x0906, 0x0904, 0x0403, 0x0503, 0x0603, 0x0807, 0x0808, 0x0809, 0x080a,
                      0x080b, 0x0804, 0x0805, 0x0806, 0x0401, 0x0501, 0x0601])
        name = sni.encode()
        exts = ext(0xff01, b'\x00')
        exts += ext(0x000b, b'\x01\x00')
        exts += ext(0x000a, struct.pack('>H', len(groups)) + groups)
        exts += ext(0x0023, b'') + ext(0x0016, b'') + ext(0x0017, b'')
        exts += ext(0x000d, struct.pack('>H', len(algos)) + algos)
        exts += ext(0x002b, b'\x04\x03\x04\x03\x03')
        exts += ext(0x002d, b'\x01\x01')
        exts += ext(0x0033, struct.pack('>HHH', len(share) + 4, group, len(share)) + share)
        exts += ext(0x0000, struct.pack('>HBH', len(name) + 3, 0, len(name)) + name)
        exts += ext(0x0010, b'\x00\x09\x08http/1.1')
        body = b'\x03\x03' + fill(32, seed) + b'\x20' + fill(32, seed + 1)
        body += struct.pack('>H', len(ciphers)) + ciphers + b'\x01\x00'
        body += struct.pack('>H', len(exts)) + exts
        return handshake(1, body)

    def server_hello(random, sid, exts):
        return handshake(2, b'\x03\x03' + random + b'\x20' + sid + b'\x13\x02' + b'\x00' + struct.pack('>H', len(exts)) + exts)

    def session(cli_ip, srv_ip, cli_port, ts, sni1, sni2, seed):
        ccs = record(0x14, b'\x01')
        sid = fill(32, seed + 1)
        # The second Client Hello only changes its key share, and here maybe its SNI
        ch1 = client_hello(sni1, seed, X25519MLKEM768, fill(1216, seed + 2))
        ch2 = client_hello(sni2, seed, SECP384R1, b'\x04' + fill(96, seed + 3))
        hrr = server_hello(HRR_RANDOM, sid, ext(0x002b, b'\x03\x04') + ext(0x0033, struct.pack('>H', SECP384R1)))
        sh = server_hello(fill(32, seed + 4), sid, ext(0x002b, b'\x03\x04') +
                          ext(0x0033, struct.pack('>HH', SECP384R1, 97) + b'\x04' + fill(96, seed + 5)))
        flights = [
            ('c', record(0x16, ch1, b'\x03\x01')),
            ('s', record(0x16, hrr) + ccs),                                      # HelloRetryRequest, CCS
            ('c', ccs + record(0x16, ch2)),                                      # CCS, second Client Hello
            ('s', record(0x16, sh) + record(0x17, fill(23, seed + 6)) + record(0x17, fill(457, seed + 7)) +
                  record(0x17, fill(121, seed + 8)) + record(0x17, fill(69, seed + 9))),  # Server Hello, encrypted
            ('c', record(0x17, fill(69, seed + 10))),                            # Finished
            ('s', record(0x17, fill(250, seed + 11)) + record(0x17, fill(250, seed + 12))),
            ('c', record(0x17, fill(60, seed + 13))),
            ('s', record(0x17, fill(55, seed + 14))),
        ]

        pkts = []
        seq = {'c': 0x5000, 's': 0x6000}

        def send(side, flags, payload=b''):
            other = 's' if side == 'c' else 'c'
            if side == 'c':
                where = (cli_ip, srv_ip, CLI_MAC, SRV_MAC, cli_port, 443)
            else:
                where = (srv_ip, cli_ip, SRV_MAC, CLI_MAC, 443, cli_port)
            pkts.append(eth_ip_tcp(*where, seq[side], 0 if flags == 0x02 else seq[other], flags, payload))
            seq[side] += len(payload) + (1 if flags & 0x03 else 0)

        send('c', 0x02)
        send('s', 0x12)
        send('c', 0x10)
        for side, data in flights:
            for i in range(0, len(data), 1400):
                send(side, 0x18, data[i:i + 1400])
            send('s' if side == 'c' else 'c', 0x10)
        send('c', 0x11)
        send('s', 0x11)
        send('c', 0x10)

        out = b''
        for p in pkts:
            sec = int(ts)
            usec = int(round((ts - sec) * 1e6))
            out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
            ts += 0.05
        return out

    out = session('10.9.78.1', '10.9.78.2', 49821, TS_START, 'hrr-same.example', 'hrr-same.example', 1)
    out += session('10.9.79.1', '10.9.79.2', 49822, TS_START + 100, 'hrr-first.example', 'hrr-other.example', 40)
    return out


def _quic_initial(dcid, pn, frames, bad_tag=False, v2=False, version=None, salt=None):
    # QUIC v1 (or v2) client Initial with a 1 byte packet number, padded to a 1200 byte datagram.
    # version and salt make one for another version that uses the v1 labels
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
    elif version is not None:
        first, prefix = 0xc0, b'quic '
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
    resp1 = (b'HTTP/1.1 200 OK\r\nUpgrade: h2,h2c\r\nConnection: Upgrade\r\nContent-Length: %d\r\n'
             b'\r\n' % len(fake)) + fake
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
        ('c', b'CONNECT connect-tunnel.example:443 HTTP/1.1\r\nHost: connect-tunnel.example:443\r'
              b'\n\r\n'),
        ('s', b'HTTP/1.1 407 Proxy Authentication Required\r\nContent-Length: 0\r\n\r\n'),
        ('c', b'CONNECT connect-tunnel.example:443 HTTP/1.1\r\nHost: connect-tunnel.example:443\r'
              b'\n'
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
        ('s', b'HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Basic realm="arkime-test"\r\nConten'
              b't-Length: 0\r\n\r\n'),
        ('c', b'GET /private HTTP/1.1\r\nHost: auth.example\r\nAuthorization: Basic YXV0aHVzZXI6cG'
              b'Fzcw==\r\n\r\n'),
        ('s', b'HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n'),
        ('c', b'GET /again HTTP/1.1\r\nHost: auth.example\r\n\r\n'),
        ('s', b'HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Basic cGxhbnRlZDp4\r\nContent-Lengt'
              b'h: 0\r\n\r\n'),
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

    wsreq = (b'GET /chat HTTP/1.1\r\nHost: ws-after.example\r\nUpgrade: websocket\r\nConnection: U'
             b'pgrade\r\n'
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


def _eth_ip(src, dst, smac, dmac, proto, payload, ipid=1, ttl=64, tos=0):
    """Ethernet and IPv4 around a payload"""
    return _eth(dmac, smac, 0x0800,
                _ip4_raw(src, dst, proto, payload, ipid=ipid, ttl=ttl, tos=tos))


def _records(pkts, ts):
    out = b''
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05
    return out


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
        ('c', b'GET http://enroll.example/certsrv/mscep/mscep.dll HTTP/1.1\r\nHost: enroll.example'
              b'\r\n\r\n'),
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
        ('c', b'PROPFIND /files HTTP/1.1\r\nHost: dav.example\r\nDepth: 1\r\nContent-Length: 0\r\n'
              b'\r\n'),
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
    # Sessions that exercise fields added for the nsmlog plugin which no other pcap covers,
    # appended to arkime_synthetic.pcap (Ethernet linktype, 10.9.60.x):
    #   1. TLS with a certificate carrying URI/IP/email SANs and basicConstraints pathlen 2
    #   2. Kerberos AS-REQ/AS-REP over UDP with a ticket (ticketEtype, kdc-options)
    #   3. Kerberos TGS-REQ/TGS-REP over UDP (TGS msgType)
    #   4. LDAP simple bind that fails with invalidCredentials
    #   5. SMTP message with Date, Reply-To and In-Reply-To headers
    #   6. NTP client with an extension field and MAC, server reply with all timestamps set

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
                                         der(0x04, b'80090308: LdapErr: DSID-0C0903A9, comment: Ac'
                                                   b'ceptSecurityContext error')))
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


def sec_zeek_trace_fixes():
    # Append sessions for the parser fixes found comparing Arkime with tshark and
    # Zeek on the Zeek btest traces (Ethernet linktype, 10.9.120.x - 10.9.127.x):
    #   1. 10.9.120.1:50120 -> :6667 IRC whose first line is PRIVMSG, expect irc not http
    #   2. 10.9.120.3:50121 -> :6667 IRC that starts with CAP LS, expect irc and nick zeekfix
    #   3. 10.9.121.1:50130 -> :80 POST with Transfer-Encoding: gzip, chunked, the chunked
    #      body is gzip data, expect the request body decoded from the chunks (gzip magic)
    #   4. 10.9.121.3:50131 -> :80 POST with Transfer-Encoding: chunked, gzip, chunked isn't
    #      the last coding so the request isn't chunked, 400 Bad Request
    #   5. 10.9.122.1:40001 -> :123 NTP mode 6 readvar request (48 bytes, byte 1 is the
    #      opcode 2, not a stratum), 12 byte readstat, a response, then a mode 3 client
    #      packet, expect ntp with control and client modes, stratum only from mode 3
    #   6. 10.9.122.3:40002 -> :123 NTP mode 7 monlist request (8 bytes) and its response,
    #      expect ntp mode private version 2
    #   7. 10.9.123.1:40010 -> :53 DNS query and response with two questions, the answer is
    #      for the second, expect both hosts, its ip and tag dns:qdcount-not-1
    #   8. 10.9.123.3:53 -> 10.9.123.4:40011 DNS response with no question, expect a root
    #      query with the answer kept and tag dns:qdcount-not-1
    #   9. 10.9.124.1:53 -> 10.9.124.2:40020 DNS over TCP with only the server side, no
    #      handshake, expect dns with query tcp-only.example
    #  10. 10.9.125.1:50140 -> :443 SSLv2 ClientHello, ServerHello with a certificate and
    #      ClientMasterKey, expect tls version SSLv2, cipher SSL2_RC4_128_WITH_MD5, the
    #      sslv2.example certificate and encrypted
    #  11. 10.9.125.3:50141 -> :443 SSLv2 format ClientHello offering TLSv1, the server
    #      answers with TLS records, expect tls version TLSv1 and its cipher
    #  12. 10.9.126.1:50150 -> :4433 DTLS 1.2 ClientHello in three small fragments, then a
    #      ServerHello, expect dtls with a ja4
    #  13. 10.9.126.3:4433 -> 10.9.126.4:50151 DTLS ServerHello only, expect dtls
    #  14. 10.9.127.1:50160 -> :25 SMTP whose banner is just "220 ready", expect smtp with
    #      no ftp fields
    #  15. 10.9.128.1:50170 -> :1080 SOCKS5 to IPv6 1111:2222:...:8888 port 80 with HTTP
    #      inside, the reply looks like a DCE/RPC header, expect socks and http, not dcerpc
    import gzip
    TS_START = 1700070000.0
    CLI_MAC = bytes.fromhex('02aa00012001')
    SRV_MAC = bytes.fromhex('02aa00012002')
    out = b''

    def udp(src, dst, sport, dport, payload):
        return _udp4(src, dst, SRV_MAC, CLI_MAC, sport, dport, payload)

    def tcp_frame(src, dst, sport, dport, seq, ack, flags, payload):
        seg = _tcp(sport, dport, seq, ack, flags, payload)
        pseudo = socket.inet_aton(src) + socket.inet_aton(dst) + struct.pack('>BBH', 0, 6, len(seg))
        seg = seg[:16] + struct.pack('>H', _csum(pseudo + seg)) + seg[18:]
        return _eth_ip(src, dst, SRV_MAC, CLI_MAC, 6, seg)

    # 1, 2: IRC
    out += _tcp_session('10.9.120.1', '10.9.120.2', 50120, 6667, TS_START, [
        ('c', b'PRIVMSG #arkime :hello\r\n'),
        ('s', b':irc.example 451 * :You have not registered\r\n'),
    ])
    out += _tcp_session('10.9.120.3', '10.9.120.4', 50121, 6667, TS_START + 10, [
        ('c', b'CAP LS 302\r\n'),
        ('s', b':irc.example CAP * LS :multi-prefix\r\n'),
        ('c', b'NICK zeekfix\r\nUSER zeekfix 0 * :Zeek Fix\r\nCAP END\r\n'),
        ('s', b':irc.example 001 zeekfix :Welcome\r\n'),
        ('c', b'JOIN #zeek\r\n'),
    ])

    # 3, 4: Transfer-Encoding lists
    body = gzip.compress(b'chunked was the last transfer coding\n', mtime=0)
    out += _tcp_session('10.9.121.1', '10.9.121.2', 50130, 80, TS_START + 20, [
        ('c', b'POST /te-gzip-chunked HTTP/1.1\r\nHost: te.example\r\n'
              b'Transfer-Encoding: gzip, chunked\r\n\r\n' +
              b'%x\r\n' % len(body) + body + b'\r\n0\r\n\r\n'),
        ('s', b'HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok'),
    ])
    out += _tcp_session('10.9.121.3', '10.9.121.4', 50131, 80, TS_START + 30, [
        ('c', b'POST /te-chunked-gzip HTTP/1.1\r\nHost: te.example\r\n'
              b'Transfer-Encoding: chunked, gzip\r\n\r\n'),
        ('s', b'HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\nConnection: close\r\n\r\n'),
    ])

    # 5, 6: NTP control and private
    names = b'version,stratum,refid,offset,sys_jitter,clk_jitter'
    readvarReq = struct.pack('>BBHHHHH', 0x26, 0x02, 1, 0, 0, 0, len(names)) + names
    readvarReq += b'\x00' * (-len(readvarReq) % 4)
    rsp = b'version="ntpd 4.2.8p15", stratum=2, refid=10.9.122.9'
    readvarRsp = struct.pack('>BBHHHHH', 0x26, 0x82, 1, 0x0615, 0, 0, len(rsp)) + rsp
    readvarRsp += b'\x00' * (-len(readvarRsp) % 4)
    readstat = struct.pack('>BBHHHHH', 0x26, 0x01, 2, 0, 0, 0, 0)
    client = struct.pack('>BBbb', 0x23, 0, 6, -20) + b'\x00' * 36 + struct.pack('>II', 0xe8fe6f80, 0)
    monlistReq = struct.pack('>BBBBHH', 0x17, 0x00, 0x03, 42, 0, 0)
    monlistRsp = struct.pack('>BBBBHH', 0x97, 0x00, 0x03, 42, 1, 72) + b'\x00' * 72
    out += _records([
        udp('10.9.122.1', '10.9.122.2', 40001, 123, readvarReq),
        udp('10.9.122.2', '10.9.122.1', 123, 40001, readvarRsp),
        udp('10.9.122.1', '10.9.122.2', 40001, 123, readstat),
        udp('10.9.122.1', '10.9.122.2', 40001, 123, client),
        udp('10.9.122.3', '10.9.122.4', 40002, 123, monlistReq),
        udp('10.9.122.4', '10.9.122.3', 123, 40002, monlistRsp),
    ], TS_START + 40)

    # 7, 8: DNS with two questions and with none
    def qname(name):
        return b''.join(bytes([len(label)]) + label for label in name.split(b'.')) + b'\x00'

    questions = qname(b'first.example') + struct.pack('>HH', 1, 1)
    secondOff = 12 + len(questions)
    questions += qname(b'second.example') + struct.pack('>HH', 1, 1)
    twoQuery = struct.pack('>HHHHHH', 0x1201, 0x0100, 2, 0, 0, 0) + questions
    twoRsp = struct.pack('>HHHHHH', 0x1201, 0x8180, 2, 1, 0, 0) + questions
    twoRsp += struct.pack('>HHHIH', 0xc000 | secondOff, 1, 1, 60, 4) + bytes([10, 9, 123, 10])
    noQ = struct.pack('>HHHHHH', 0x1202, 0x8180, 0, 1, 0, 0)
    noQ += qname(b'noq.example') + struct.pack('>HHIH', 1, 1, 60, 4) + bytes([10, 9, 123, 11])
    out += _records([
        udp('10.9.123.1', '10.9.123.2', 40010, 53, twoQuery),
        udp('10.9.123.2', '10.9.123.1', 53, 40010, twoRsp),
        udp('10.9.123.3', '10.9.123.4', 53, 40011, noQ),
    ], TS_START + 50)

    # 9: DNS over TCP, server side only
    tcpRsp = struct.pack('>HHHHHH', 0x1203, 0x8180, 1, 1, 0, 0)
    tcpRsp += qname(b'tcp-only.example') + struct.pack('>HH', 1, 1)
    tcpRsp += struct.pack('>HHHIH', 0xc00c, 1, 1, 60, 4) + bytes([10, 9, 124, 10])
    tcpRsp = struct.pack('>H', len(tcpRsp)) + tcpRsp
    out += _records([
        tcp_frame('10.9.124.1', '10.9.124.2', 53, 40020, 0x5000, 0x6000, 0x18, tcpRsp),
        tcp_frame('10.9.124.2', '10.9.124.1', 40020, 53, 0x6000, 0x5000 + len(tcpRsp), 0x10, b''),
    ], TS_START + 60)

    # 10: SSLv2
    cert = bytes.fromhex(
        '3082011e3081c6020900e1b47ecb65de6ee8300a06082a8648ce3d0403023018'
        '3116301406035504030c0d73736c76322e6578616d706c65301e170d32353031'
        '30313030303030305a170d3335303130313030303030305a3018311630140603'
        '5504030c0d73736c76322e6578616d706c653059301306072a8648ce3d020106'
        '082a8648ce3d03010703420004828b89536e88d757c43d49211632d6f5486e09'
        '4f32a0402d6748102e4f483322e5df2fd6c9f1eabcfbf43f79a1839eea1757ee'
        '24e058a298a4f44fcd19baaf0e300a06082a8648ce3d04030203470030440220'
        '38a89731acb5d9dfdae5a0ff077010000aecc8f17b891d0f2b6ca29ab61af15e'
        '022003756725b55d0eb0c04a9eed0c4602be98c3858020cb5d56f6e75c5530e0'
        '1f93')

    def v2(msg):
        return struct.pack('>H', 0x8000 | len(msg)) + msg

    def v2hello(version, specs, challenge):
        specs = b''.join(struct.pack('>I', c)[1:] for c in specs)
        return v2(struct.pack('>BHHHH', 1, version, len(specs), 0, len(challenge)) + specs + challenge)

    connId = bytes(range(0x40, 0x50))
    serverSpecs = b''.join(struct.pack('>I', c)[1:] for c in (0x0700c0, 0x010080))
    serverHello = v2(struct.pack('>BBBHHHH', 4, 0, 1, 0x0002, len(cert), len(serverSpecs), len(connId)) +
                     cert + serverSpecs + connId)
    masterKey = v2(struct.pack('>BBBBHHH', 2, 0x01, 0x00, 0x80, 0, 16, 0) + bytes(range(0x60, 0x70)))
    out += _tcp_session('10.9.125.1', '10.9.125.2', 50140, 443, TS_START + 70, [
        ('c', v2hello(0x0002, (0x0700c0, 0x010080, 0x060040), bytes(range(0x20, 0x30)))),
        ('s', serverHello),
        ('c', masterKey),
        ('s', v2(bytes(range(0x80, 0xa1)))),
        ('c', v2(bytes(range(0xa0, 0xc1)))),
    ])

    # 11: SSLv2 format ClientHello offering TLSv1, answered with TLS records
    tlsHello = struct.pack('>BBBBH', 2, 0, 0, 38, 0x0301) + bytes(range(0x30, 0x50)) + b'\x00' + struct.pack('>HB', 0x002f, 0)
    tlsServer = b'\x16\x03\x01' + struct.pack('>H', len(tlsHello) + 4) + tlsHello + b'\x0e\x00\x00\x00'
    cke = b'\x10' + struct.pack('>I', 34)[1:] + struct.pack('>H', 32) + bytes(range(32))
    out += _tcp_session('10.9.125.3', '10.9.125.4', 50141, 443, TS_START + 80, [
        ('c', v2hello(0x0301, (0x00002f, 0x000035, 0x010080), bytes(range(0x20, 0x40)))),
        ('s', tlsServer),
        ('c', b'\x16\x03\x01' + struct.pack('>H', len(cke)) + cke + b'\x14\x03\x01\x00\x01\x01'),
        ('s', b'\x14\x03\x01\x00\x01\x01'),
        ('c', b'\x17\x03\x01\x00\x20' + bytes(32)),
    ])

    # 12, 13: DTLS hellos in small fragments and a ServerHello alone
    def ext(etype, data):
        return struct.pack('>HH', etype, len(data)) + data

    exts = ext(0x000a, struct.pack('>HHH', 4, 0x001d, 0x0017))
    exts += ext(0x000d, struct.pack('>HHH', 4, 0x0403, 0x0804))
    exts += ext(0x0017, b'')
    ciphers = (0xc02b, 0xc02f, 0x009c)
    chello = b'\xfe\xfd' + bytes(range(0x20, 0x40)) + b'\x00' + b'\x00'
    chello += struct.pack('>H', len(ciphers) * 2) + b''.join(struct.pack('>H', c) for c in ciphers)
    chello += b'\x01\x00' + struct.pack('>H', len(exts)) + exts

    def dtls_record(seq, msgType, msgSeq, msg, offset, length):
        frag = msg[offset:offset + length]
        hs = struct.pack('>B', msgType) + struct.pack('>I', len(msg))[1:] + struct.pack('>H', msgSeq)
        hs += struct.pack('>I', offset)[1:] + struct.pack('>I', len(frag))[1:] + frag
        return struct.pack('>BHH', 22, 0xfefd, 0) + struct.pack('>Q', seq)[2:] + struct.pack('>H', len(hs)) + hs

    third = (len(chello) + 2) // 3
    shello = b'\xfe\xfd' + bytes(range(0x50, 0x70)) + b'\x00' + struct.pack('>HB', 0xc02f, 0)
    shello += struct.pack('>H', 4) + ext(0x0017, b'')
    out += _records([
        udp('10.9.126.1', '10.9.126.2', 50150, 4433, dtls_record(0, 1, 0, chello, 0, third)),
        udp('10.9.126.1', '10.9.126.2', 50150, 4433, dtls_record(1, 1, 0, chello, third, third)),
        udp('10.9.126.1', '10.9.126.2', 50150, 4433, dtls_record(2, 1, 0, chello, 2 * third, third)),
        udp('10.9.126.2', '10.9.126.1', 4433, 50150, dtls_record(0, 2, 0, shello, 0, len(shello))),
        udp('10.9.126.3', '10.9.126.4', 4433, 50151, dtls_record(0, 2, 0, shello, 0, len(shello))),
    ], TS_START + 90)

    # 14: SMTP with a banner FTP also accepts
    out += _tcp_session('10.9.127.1', '10.9.127.2', 50160, 25, TS_START + 100, [
        ('s', b'220 ready\r\n'),
        ('c', b'HELO client.example\r\n'),
        ('s', b'250 hello\r\n'),
        ('c', b'MAIL FROM:<alice@example.com>\r\n'),
        ('s', b'250 ok\r\n'),
        ('c', b'RCPT TO:<bob@example.com>\r\n'),
        ('s', b'250 ok\r\n'),
        ('c', b'DATA\r\n'),
        ('s', b'354 go ahead\r\n'),
        ('c', b'Subject: zeek fix\r\n\r\nhello\r\n.\r\n'),
        ('s', b'250 queued\r\n'),
        ('c', b'QUIT\r\n'),
        ('s', b'221 bye\r\n'),
    ])

    # 15: SOCKS5 with an IPv6 address
    target = socket.inet_pton(socket.AF_INET6, '1111:2222:3333:4444:5555:6666:7777:8888') + struct.pack('>H', 80)
    out += _tcp_session('10.9.128.1', '10.9.128.2', 50170, 1080, TS_START + 110, [
        ('c', b'\x05\x01\x00'),
        ('s', b'\x05\x00'),
        ('c', b'\x05\x01\x00\x04' + target),
        ('s', b'\x05\x00\x00\x04' + target),
        ('c', b'GET /socks6 HTTP/1.1\r\nHost: socks6.example\r\n\r\n'),
        ('s', b'HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok'),
    ])
    return out


def sec_dhcpv6_leases():
    # Append DHCPv6 sessions that hand out leases (Ethernet linktype, 2001:db8:130::/44):
    #   1. xid 130001 fe80::13:1 Solicit with an empty IA_NA, an IA_PD hint of ::/56 and a
    #      vendor class of two strings, then the Advertise with 2001:db8:130::10 and
    #      2001:db8:1300::/56, expect yiaddr, prefix, leaseTime 7200 and both class ids,
    #      not the client's prefix hint
    #   2. xid 130002 Request naming 2001:db8:130::10, then the Reply with it, an IA_TA
    #      address 2001:db8:131::20 and 2001:db8:130::99 with a zero valid lifetime, expect
    #      requestIp 2001:db8:130::10 and yiaddr without the withdrawn address
    #   3. Relay-reply from 2001:db8:130::1 carrying a Reply (xid 130003) that leases
    #      2001:db8:132::30, expect types RELAY_REPL and REPLY and the leased address
    TS_START = 1700071000.0
    CMAC = bytes.fromhex('02aa00013001')
    SMAC = bytes.fromhex('02aa00013002')

    def opt(code, value):
        return struct.pack('>HH', code, len(value)) + value

    def ip6(a):
        return socket.inet_pton(socket.AF_INET6, a)

    def iaaddr(addr, preferred, valid):
        return opt(5, ip6(addr) + struct.pack('>II', preferred, valid))

    def iaprefix(prefix, length, preferred, valid):
        return opt(26, struct.pack('>IIB', preferred, valid, length) + ip6(prefix))

    def ia_na(iaid, *options):
        return opt(3, struct.pack('>III', iaid, 0, 0) + b''.join(options))

    def ia_ta(iaid, *options):
        return opt(4, struct.pack('>I', iaid) + b''.join(options))

    def ia_pd(iaid, *options):
        return opt(25, struct.pack('>III', iaid, 0, 0) + b''.join(options))

    def msg(msgType, xid, *options):
        return bytes([msgType]) + struct.pack('>I', xid)[1:] + b''.join(options)

    def frame(src, dst, sport, dport, payload):
        smac, dmac = (CMAC, SMAC) if sport == 546 else (SMAC, CMAC)
        return _eth(dmac, smac, 0x86dd, _ipv6(src, dst, 17, _udp6(src, dst, sport, dport, payload)))

    clientId = opt(1, bytes.fromhex('00030001') + CMAC)
    serverId = opt(2, bytes.fromhex('00030001') + SMAC)
    vendorClass = opt(16, struct.pack('>I', 9) + b''.join(struct.pack('>H', len(v)) + v for v in (b'synthetic-dhcp6', b'arch:x86_64')))

    solicit = msg(1, 0x130001, clientId, vendorClass, ia_na(1), ia_pd(2, iaprefix('::', 56, 0, 0)))
    advertise = msg(2, 0x130001, clientId, serverId,
                    ia_na(1, iaaddr('2001:db8:130::10', 3600, 7200)),
                    ia_pd(2, iaprefix('2001:db8:1300::', 56, 3600, 7200)))
    request = msg(3, 0x130002, clientId, serverId, ia_na(1, iaaddr('2001:db8:130::10', 0, 0)))
    reply = msg(7, 0x130002, clientId, serverId,
                ia_na(1, iaaddr('2001:db8:130::10', 3600, 7200), iaaddr('2001:db8:130::99', 0, 0)),
                ia_ta(3, iaaddr('2001:db8:131::20', 300, 600)))
    relayed = msg(7, 0x130003, clientId, serverId, ia_na(1, iaaddr('2001:db8:132::30', 900, 1800)))
    relayReply = (bytes([13, 0]) + ip6('2001:db8:132::1') + ip6('fe80::13:3') +
                  opt(18, b'eth1') + opt(9, relayed))

    return _records([
        frame('fe80::13:1', 'ff02::1:2', 546, 547, solicit),
        frame('fe80::13:2', 'fe80::13:1', 547, 546, advertise),
        frame('fe80::13:1', 'ff02::1:2', 546, 547, request),
        frame('fe80::13:2', 'fe80::13:1', 547, 546, reply),
        frame('2001:db8:130::1', '2001:db8:132::1', 547, 547, relayReply),
    ], TS_START)


def sec_malcolm_parser_fixes():
    # Append sessions for the classifier fixes found comparing Arkime with tshark on the
    # Malcolm test artifact pcaps (Ethernet linktype, 10.9.140.x - 10.9.149.x):
    #   1. 10.9.140.1:50200 -> :25 SMTP that is refused with a 554 greeting, expect smtp
    #   2. 10.9.140.3:50201 -> :2525 SMTP that starts with a lowercase ehlo, expect smtp
    #      and helo client.example
    #   3. 10.9.140.5:50202 -> :2525 SMTP whose banner only says esmtp in lowercase,
    #      expect smtp and no ftp fields
    #   4. 10.9.140.7:50203 -> :25 SMTP picked up mid transaction with no handshake,
    #      starting at RCPT TO, expect smtp
    #   5. 10.9.141.1:50210 -> :21 FTP with only the client side, a SYN and its commands,
    #      expect ftp with user anonymous and filename readme.txt
    #   6. 10.9.142.1:50220 -> :49667 DCE/RPC that starts with an alter context, not a
    #      bind, expect dcerpc
    #   7. 10.9.143.1:1985 -> 224.0.0.2:1985 HSRP v1 hello (opcode 0), expect hsrp
    #   8. 10.9.144.1:50230 -> :88 Kerberos AS-REQ over TCP, and 10.9.144.3:50231 -> :88
    #      over UDP, both short enough for one byte DER lengths, expect krb5 with realm
    #      EX.ORG, cname short and sname krbtgt/EX.ORG
    #   9. 10.9.145.1:50240 -> :3799 RADIUS CoA-Request and CoA-ACK, expect radius with
    #      msgTypes coa-request and coa-ack and user coa-user; 10.9.145.4:1812 ->
    #      10.9.145.3:50241 only an Access-Challenge, expect radius access-challenge
    #  10. 10.9.146.1:50250 -> :3306 MySQL server greeting the client never answers, expect
    #      mysql and version 8.0.36; 10.9.146.3:50251 -> :3306 error 1130 instead of a
    #      greeting, expect mysql
    #  11. 10.9.147.1:50260 -> :3389 RDP bare X.224 connection request and confirm with no
    #      cookie or negotiation, expect rdp
    #  12. QUIC client Initials, 10.9.148.1:50270 draft-24 with SNI draft24.example,
    #      10.9.148.3:50271 T051 (Google frames) with SNI t051.example, 10.9.148.5:50272
    #      Q050 with a CHLO for q050.example, all expect quic and the host; 10.9.148.7:50273
    #      a reserved version 0x1a2a3a4a probe and its Version Negotiation, expect quic
    #  13. 10.9.149.1:50280 -> :53 DNS inside an MPLS Ethernet pseudowire with a control
    #      word, expect dns pw.example and the mpls protocol
    TS_START = 1700072000.0
    CLI_MAC = bytes.fromhex('02aa00014001')
    SRV_MAC = bytes.fromhex('02aa00014002')
    out = b''

    def tcp_frame(src, dst, sport, dport, seq, ack, flags, payload=b''):
        seg = _tcp(sport, dport, seq, ack, flags, payload)
        pseudo = socket.inet_aton(src) + socket.inet_aton(dst) + struct.pack('>BBH', 0, 6, len(seg))
        seg = seg[:16] + struct.pack('>H', _csum(pseudo + seg)) + seg[18:]
        smac, dmac = (CLI_MAC, SRV_MAC) if dport < sport else (SRV_MAC, CLI_MAC)
        return _eth_ip(src, dst, smac, dmac, 6, seg)

    def udp(src, dst, sport, dport, payload):
        smac, dmac = (CLI_MAC, SRV_MAC) if dport < sport else (SRV_MAC, CLI_MAC)
        return _udp4(src, dst, smac, dmac, sport, dport, payload)

    # 1 - 4: SMTP
    out += _tcp_session('10.9.140.1', '10.9.140.2', 50200, 25, TS_START, [
        ('s', b'554 5.7.1 mx.example: client host 10.9.140.1 blocked\r\n'),
        ('c', b'QUIT\r\n'),
        ('s', b'221 2.0.0 Bye\r\n'),
    ])
    out += _tcp_session('10.9.140.3', '10.9.140.4', 50201, 2525, TS_START + 10, [
        ('c', b'ehlo client.example\r\n'),
        ('s', b'250-mx.example\r\n250 SIZE 10240000\r\n'),
        ('c', b'quit\r\n'),
        ('s', b'221 Bye\r\n'),
    ])
    out += _tcp_session('10.9.140.5', '10.9.140.6', 50202, 2525, TS_START + 20, [
        ('s', b'220 mx.example esmtp ready\r\n'),
        ('c', b'EHLO client.example\r\n'),
        ('s', b'250-mx.example\r\n250 8BITMIME\r\n'),
        ('c', b'QUIT\r\n'),
        ('s', b'221 Bye\r\n'),
    ])
    cseq, sseq = 0x12000, 0x34000
    pkts = []
    for side, payload in [
        ('c', b'RCPT TO:<bob@example.com>\r\n'),
        ('s', b'250 2.1.5 Ok\r\n'),
        ('c', b'DATA\r\n'),
        ('s', b'354 End data with <CR><LF>.<CR><LF>\r\n'),
        ('c', b'Subject: midstream\r\n\r\nhello\r\n.\r\n'),
        ('s', b'250 2.0.0 Ok: queued\r\n'),
    ]:
        if side == 'c':
            pkts.append(tcp_frame('10.9.140.7', '10.9.140.8', 50203, 25, cseq, sseq, 0x18, payload))
            cseq += len(payload)
        else:
            pkts.append(tcp_frame('10.9.140.8', '10.9.140.7', 25, 50203, sseq, cseq, 0x18, payload))
            sseq += len(payload)
    out += _records(pkts, TS_START + 30)

    # 5: FTP, only the client side was captured
    cseq = 0x56000
    pkts = [tcp_frame('10.9.141.1', '10.9.141.2', 50210, 21, cseq, 0, 0x02)]
    cseq += 1
    pkts.append(tcp_frame('10.9.141.1', '10.9.141.2', 50210, 21, cseq, 0x78001, 0x10))
    for cmd in [b'USER anonymous\r\n', b'PASS guest@\r\n', b'CWD /pub\r\n', b'TYPE I\r\n',
                b'RETR readme.txt\r\n', b'QUIT\r\n']:
        pkts.append(tcp_frame('10.9.141.1', '10.9.141.2', 50210, 21, cseq, 0x78001, 0x18, cmd))
        cseq += len(cmd)
    out += _records(pkts, TS_START + 40)

    # 6: DCE/RPC alter context first
    def uuid_le(u):
        return uuid.UUID(u).bytes_le

    epm = uuid_le('e1af8308-5d1f-11c9-91a4-08002b14a0fa') + struct.pack('<HH', 3, 0)
    ndr = uuid_le('8a885d04-1ceb-11c9-9fe8-08002b104860') + struct.pack('<I', 2)

    def rpc(ptype, callId, body):
        return struct.pack('<BBBB4sHHI', 5, 0, ptype, 0x03, b'\x10\x00\x00\x00', 16 + len(body), 0, callId) + body

    alter = rpc(14, 2, struct.pack('<HHIB3x', 4280, 4280, 0x1234, 1) + struct.pack('<HBx', 1, 1) + epm + ndr)
    alterResp = rpc(15, 2, struct.pack('<HHIH2x', 4280, 4280, 0x1234, 0) + struct.pack('<B3xHH', 1, 0, 0) + ndr)
    out += _tcp_session('10.9.142.1', '10.9.142.2', 50220, 49667, TS_START + 50, [
        ('c', alter),
        ('s', alterResp),
    ])

    # 7: HSRP v1 hello
    hello = struct.pack('>BBBBBBBB8s4s', 0, 0, 16, 3, 10, 100, 1, 0, b'cisco\0\0\0', socket.inet_aton('10.9.143.254'))
    out += _records([
        _eth_ip('10.9.143.1', '224.0.0.2', bytes.fromhex('00000c07ac01'), bytes.fromhex('01005e000002'), 17,
                _udp('10.9.143.1', '224.0.0.2', 1985, 1985, hello), ttl=1),
    ], TS_START + 60)

    # 8: Kerberos AS-REQ with only one byte DER lengths
    def der(tag, *parts):
        body = b''.join(parts)
        assert len(body) < 128
        return bytes([tag, len(body)]) + body

    def principal(nameType, *names):
        return der(0x30, der(0xa0, der(0x02, bytes([nameType]))),
                   der(0xa1, der(0x30, *[der(0x1b, n) for n in names])))

    reqBody = der(0x30,
                  der(0xa0, der(0x03, b'\x00\x40\x81\x00\x10')),
                  der(0xa1, principal(1, b'short')),
                  der(0xa2, der(0x1b, b'EX.ORG')),
                  der(0xa3, principal(2, b'krbtgt', b'EX.ORG')),
                  der(0xa5, der(0x18, b'20370913024805Z')),
                  der(0xa7, der(0x02, b'\x12\x34\x56\x78')),
                  der(0xa8, der(0x30, der(0x02, b'\x12'), der(0x02, b'\x11'))))
    asReq = der(0x6a, der(0x30, der(0xa1, der(0x02, b'\x05')), der(0xa2, der(0x02, b'\x0a')), der(0xa4, reqBody)))
    out += _tcp_session('10.9.144.1', '10.9.144.2', 50230, 88, TS_START + 70, [
        ('c', struct.pack('>I', len(asReq)) + asReq),
    ])
    out += _records([udp('10.9.144.3', '10.9.144.4', 50231, 88, asReq)], TS_START + 80)

    # 9: RADIUS CoA and Access-Challenge
    def radius(code, ident, *attrs):
        body = b''.join(bytes([t, len(v) + 2]) + v for t, v in attrs)
        return struct.pack('>BBH', code, ident, 20 + len(body)) + bytes(range(16)) + body

    out += _records([
        udp('10.9.145.1', '10.9.145.2', 50240, 3799, radius(43, 7, (1, b'coa-user'), (4, socket.inet_aton('10.9.145.1')),
                                                             (44, b'acct-0042'))),
        udp('10.9.145.2', '10.9.145.1', 3799, 50240, radius(44, 7)),
        udp('10.9.145.4', '10.9.145.3', 1812, 50241, radius(11, 9, (18, b'Enter the code'), (24, b'state-1234'))),
    ], TS_START + 90)

    # 10: MySQL greeting with no client login, and a refusal
    greeting = (b'\x0a8.0.36\x00' + struct.pack('<I', 42) + b'abcdefgh\x00' + struct.pack('<HBHH', 0xffff, 0xff, 2, 0xdfff) +
                b'\x15' + bytes(10) + b'ijklmnopqrst\x00' + b'caching_sha2_password\x00')
    out += _tcp_session('10.9.146.1', '10.9.146.2', 50250, 3306, TS_START + 100, [
        ('s', struct.pack('<I', len(greeting))[:3] + b'\x00' + greeting),
    ])
    refuse = b'\xff\x6a\x04' + b"Host '10.9.146.3' is not allowed to connect to this MySQL server"
    out += _tcp_session('10.9.146.3', '10.9.146.4', 50251, 3306, TS_START + 110, [
        ('s', struct.pack('<I', len(refuse))[:3] + b'\x00' + refuse),
    ])

    # 11: RDP bare connection request and confirm
    out += _tcp_session('10.9.147.1', '10.9.147.2', 50260, 3389, TS_START + 120, [
        ('c', b'\x03\x00\x00\x0b\x06\xe0\x00\x00\x00\x00\x00'),
        ('s', b'\x03\x00\x00\x0b\x06\xd0\x00\x00\x12\x34\x00'),
    ])

    # 12: QUIC versions
    client_hello, _ = _tls_hellos()
    salt23 = bytes.fromhex('c3eef712c72ebb5a11a7d2432bb46365bef9f502')
    saltT51 = bytes.fromhex('7a4edef4e7ccee5fa4506c19124fc8ccda6e033d')
    saltQ50 = bytes.fromhex('504574efd066fe2f9d945cfcdbd3a7f0d3b56b45')

    def gquic_crypto(data):
        return b'\x08\x00' + struct.pack('>H', 0x4000 | len(data)) + data

    tags = [(b'SNI\x00', b'q050.example'), (b'VER\x00', b'Q050'), (b'UAID', b'Chrome/120.0')]
    values = b''
    index = b''
    for tag, value in tags:
        values += value
        index += tag + struct.pack('<I', len(values))
    chlo = b'CHLO' + struct.pack('<HH', len(tags), 0) + index + values

    def initial(cli, srv, port, version, salt, frames, dcid):
        return udp(cli, srv, port, 443, _quic_initial(dcid, 0, frames, version=version, salt=salt))

    grease = b'\xc3' + struct.pack('>I', 0x1a2a3a4a) + b'\x08' + bytes.fromhex('a1a2a3a4a5a6a7a8') + b'\x00'
    grease += bytes(1200 - len(grease))
    vn = b'\x80' + struct.pack('>I', 0) + b'\x00\x08' + bytes.fromhex('a1a2a3a4a5a6a7a8') + struct.pack('>II', 1, 0xff00001d)
    out += _records([
        initial('10.9.148.1', '10.9.148.2', 50270, 0xff000018, salt23,
                _quic_crypto(0, client_hello('draft24.example', alpn=b'h3-24')), bytes.fromhex('2401020304050607')),
        initial('10.9.148.3', '10.9.148.4', 50271, 0x54303531, saltT51,
                gquic_crypto(client_hello('t051.example', alpn=b'h3-T051')), bytes.fromhex('5101020304050607')),
        initial('10.9.148.5', '10.9.148.6', 50272, 0x51303530, saltQ50,
                gquic_crypto(chlo), bytes.fromhex('5001020304050607')),
        udp('10.9.148.7', '10.9.148.8', 50273, 443, grease),
        udp('10.9.148.8', '10.9.148.7', 443, 50273, vn),
    ], TS_START + 130)

    # 13: DNS inside an MPLS Ethernet pseudowire with a control word
    query = struct.pack('>HHHHHH', 0x4242, 0x0100, 1, 0, 0, 0) + b'\x02pw\x07example\x00' + struct.pack('>HH', 1, 1)
    answer = (struct.pack('>HHHHHH', 0x4242, 0x8180, 1, 1, 0, 0) + b'\x02pw\x07example\x00' + struct.pack('>HH', 1, 1) +
              b'\xc0\x0c' + struct.pack('>HHIH', 1, 1, 300, 4) + socket.inet_aton('10.9.149.53'))
    PE1 = bytes.fromhex('02aa00014901')
    PE2 = bytes.fromhex('02aa00014902')

    def pw(pe, smac, dmac, src, dst, sport, dport, payload, seqNum):
        # A transport label, then the pseudowire label at the bottom of the stack
        inner = _udp4(src, dst, smac, dmac, sport, dport, payload)
        labels = struct.pack('>II', (16001 << 12) | 64, (24001 << 12) | 0x100 | 64)
        return _eth(pe[1], pe[0], 0x8847, labels + struct.pack('>I', seqNum) + inner)

    out += _records([
        pw((PE1, PE2), CLI_MAC, SRV_MAC, '10.9.149.1', '10.9.149.2', 50280, 53, query, 1),
        pw((PE2, PE1), SRV_MAC, CLI_MAC, '10.9.149.2', '10.9.149.1', 53, 50280, answer, 1),
    ], TS_START + 140)
    return out


def sec_classifier_rejects():
    # Append sessions that look like something a classifier or parser accepts but aren't
    # (Ethernet linktype, 10.9.160.x - 10.9.162.x):
    #   1. 10.9.160.1:50400 -> :443 TLS hellos, then the server sends bytes that have the
    #      high bit set and would be an SSLv2 ClientMasterKey, expect only the cipher of the
    #      ServerHello, TLS_AES_128_GCM_SHA256, and no SSL2 cipher
    #   2. 10.9.160.3:50401 -> :443 SSLv2 ClientHello, then the client itself sends an SSLv2
    #      ServerHello, expect tls with no version and not encrypted
    #   3. 10.9.160.5:50402 -> :443 TLS ClientHello answered with a high bit record of type 4
    #      whose lengths don't add up to an SSLv2 ServerHello, expect tls with no version
    #   4. 10.9.161.1:50410 -> :53 DNS in a VLAN 100 frame inside an MPLS Ethernet pseudowire
    #      with a control word, expect dns pwvlan.example, vlan 100 and the mpls protocol
    #   5. 10.9.161.3:50411 -> :53 the same in a pseudowire with no control word, to a MAC that
    #      starts 00:00, and 10.9.161.5:50412 -> :53 to a MAC that starts 00:1b. Skipping 4
    #      bytes as a control word would still find the IP header behind the VLAN tag, expect
    #      no session for either
    #   6. 10.9.162.1:50420 -> :2121 FTP whose banner names the host smtp.example.com, expect
    #      ftp with user anonymous and no smtp
    #   7. 10.9.162.3:50421 -> :2121 FTP whose banner has (esmtp-backup) in it, expect ftp with
    #      user backup and no smtp
    #   8. 10.9.162.5:50422 -> :2424 LMTP whose banner says lmtp in lowercase, expect neither
    #      ftp nor smtp
    TS_START = 1700074000.0
    out = b''

    # 1 - 3: TLS
    client_hello, server_hello = _tls_hellos()

    def record(version, handshake):
        return b'\x16' + struct.pack('>HH', version, len(handshake)) + handshake

    def v2(msg):
        return struct.pack('>H', 0x8000 | len(msg)) + msg

    v2MasterKey = v2(struct.pack('>BBBBHHH', 2, 0x01, 0x00, 0x80, 0, 16, 0) + bytes(range(0x60, 0x70)))
    out += _tcp_session('10.9.160.1', '10.9.160.2', 50400, 443, TS_START, [
        ('c', record(0x0301, client_hello('highbit.example'))),
        ('s', record(0x0303, server_hello())),
        ('s', v2MasterKey),
    ])

    specs = b''.join(struct.pack('>I', c)[1:] for c in (0x0700c0, 0x010080))
    v2ClientHello = v2(struct.pack('>BHHHH', 1, 0x0002, len(specs), 0, 16) + specs + bytes(range(0x20, 0x30)))
    v2ServerHello = v2(struct.pack('>BBBHHHH', 4, 0, 1, 0x0002, 0, 3, 16) + specs[:3] + bytes(range(0x40, 0x50)))
    out += _tcp_session('10.9.160.3', '10.9.160.4', 50401, 443, TS_START + 10, [
        ('c', v2ClientHello),
        ('c', v2ServerHello),
    ])

    # The record is 32 bytes, an SSLv2 ServerHello with these lengths would be 27
    v2Short = v2(struct.pack('>BBBHHHH', 4, 0, 1, 0x0002, 0, 0, 16) + bytes(range(0x40, 0x55)))
    out += _tcp_session('10.9.160.5', '10.9.160.6', 50402, 443, TS_START + 20, [
        ('c', record(0x0301, client_hello('highbit4.example'))),
        ('s', v2Short),
    ])

    # 4, 5: MPLS Ethernet pseudowires carrying a VLAN tagged frame
    PE1 = bytes.fromhex('02aa00016101')
    PE2 = bytes.fromhex('02aa00016102')
    CLI_MAC = bytes.fromhex('02aa00016103')
    labels = struct.pack('>II', (16002 << 12) | 64, (24002 << 12) | 0x100 | 64)

    def dns(name, ip=None):
        qname = b''.join(bytes([len(label)]) + label for label in name.split(b'.')) + b'\x00'
        msg = struct.pack('>HHHHHH', 0x4343, 0x8180 if ip else 0x0100, 1, 1 if ip else 0, 0, 0) + qname + struct.pack('>HH', 1, 1)
        if ip:
            msg += b'\xc0\x0c' + struct.pack('>HHIH', 1, 1, 300, 4) + socket.inet_aton(ip)
        return msg

    def pw(pe, smac, dmac, src, dst, sport, dport, payload, controlWord):
        inner = _eth(dmac, smac, 0x8100, _vlan(100, 0x0800, _ip4_raw(src, dst, 17, _udp(src, dst, sport, dport, payload))))
        return _eth(pe[1], pe[0], 0x8847, labels + (struct.pack('>I', 1) if controlWord else b'') + inner)

    for cli, srv, port, name, srvMac, controlWord in [
        ('10.9.161.1', '10.9.161.2', 50410, b'pwvlan.example', bytes.fromhex('02aa00016104'), True),
        ('10.9.161.3', '10.9.161.4', 50411, b'pwnocw.example', bytes.fromhex('00005e000161'), False),
        ('10.9.161.5', '10.9.161.6', 50412, b'pwnocw2.example', bytes.fromhex('001b21016106'), False),
    ]:
        # Without a control word frames to the client start 02:aa, a 0 nibble but reserved bits that
        # aren't 0, so only the frame to the server is needed to check the ethertype test
        pkts =[pw((PE1, PE2), CLI_MAC, srvMac, cli, srv, port, 53, dns(name), controlWord)]
        if controlWord:
            pkts.append(pw((PE2, PE1), srvMac, CLI_MAC, srv, cli, 53, port, dns(name, '10.9.161.53'), controlWord))
        out += _records(pkts, TS_START + 30 + (port - 50410))

    # 6 - 8: 220 banners
    out += _tcp_session('10.9.162.1', '10.9.162.2', 50420, 2121, TS_START + 40, [
        ('s', b'220 smtp.example.com FTP server (vsFTPd 3.0.5) ready\r\n'),
        ('c', b'USER anonymous\r\n'),
        ('s', b'331 Please specify the password.\r\n'),
        ('c', b'PASS guest@\r\n'),
        ('s', b'230 Login successful.\r\n'),
        ('c', b'QUIT\r\n'),
        ('s', b'221 Goodbye.\r\n'),
    ])
    out += _tcp_session('10.9.162.3', '10.9.162.4', 50421, 2121, TS_START + 50, [
        ('s', b'220 ProFTPD Server (esmtp-backup) [10.9.162.4]\r\n'),
        ('c', b'USER backup\r\n'),
        ('s', b'331 Password required for backup\r\n'),
        ('c', b'QUIT\r\n'),
        ('s', b'221 Goodbye.\r\n'),
    ])
    out += _tcp_session('10.9.162.5', '10.9.162.6', 50422, 2424, TS_START + 60, [
        ('s', b'220 mx.example lmtp ready\r\n'),
        ('c', b'LHLO client.example\r\n'),
        ('s', b'250-mx.example\r\n250 PIPELINING\r\n'),
        ('c', b'QUIT\r\n'),
        ('s', b'221 Bye\r\n'),
    ])
    return out


def sec_sslv2_resumed():
    # Append a session that only has the server side of an SSLv2 handshake
    # (Ethernet linktype, 10.9.163.x):
    #   1. 10.9.163.1:50430 -> :443 an SSLv2 ServerHello resuming a session, session id hit
    #      set, so the certificate type and the certificate and cipher spec lengths are 0,
    #      expect tls version SSLv2 from the server side alone
    TS_START = 1700075000.0

    hello = struct.pack('>BBBHHHH', 4, 1, 0, 0x0002, 0, 0, 16) + bytes(range(0x40, 0x50))
    return _tcp_session('10.9.163.1', '10.9.163.2', 50430, 443, TS_START, [
        ('s', struct.pack('>H', 0x8000 | len(hello)) + hello),
    ])


def sec_parser_resync():
    # Append sessions where one bad message mustn't end the parser for the rest of the
    # session (Ethernet linktype, 10.9.164.x - 10.9.170.x):
    #   1. 10.9.164.1:50440 -> :53 DNS over TCP, a query, a 12 byte header only message,
    #      then a query for after-short.example. Expect both names and the tag
    #      dns:tcp-message-too-short
    #   2. 10.9.165.1:50441 -> :445 SMB2 CREATE before-big-write.txt, a 10000 byte WRITE
    #      whose NetBIOS header ends a segment and whose SMB2 header is split over two,
    #      then CREATE after-big-write.txt. Expect both filenames
    #   3. 10.9.166.1:50442 -> :3478 UDP TURN Allocate and its answer, a ChannelData
    #      datagram, then CreatePermission for peer 192.0.2.77, then a datagram starting
    #      0x2c, a DTLS 1.3 record, whose length fits classic STUN and that has a SOFTWARE
    #      attribute. Expect the peer address and only the software resync-client
    #   4. 10.9.167.1:50443 -> :4433 UDP DTLS ClientHello, an application data record from
    #      the server side before its flight, then the ServerHello and Certificate. Expect
    #      the certificate, alt name alt.example.test
    #   5. 10.9.168.1:50444 -> :2121 FTP, a 5000 byte SITE line over four segments, then
    #      STOR after-long-line.txt. Expect the filename and the tag ftp:line-too-long
    #   6. 10.9.169.1:50445 -> :2121 FTP whose client opens with HELO, answered 500, then
    #      logs in as helouser and RETRs after-helo.bin. Expect ftp with that user and file
    #   7. 10.9.170.1:50446 -> :161 SNMPv2c GetRequest community public, a datagram that
    #      isn't SNMP, then one with community afterjunk. Expect both communities
    #   8. 10.9.171.1:50447 -> :445 SMB2 CREATE whose name makes it over 8 KB, then CREATE
    #      after-big-create.txt. Expect only after-big-create.txt and the tag
    #      smb:message-too-long
    #   9. 10.9.172.1:50448 -> :2525 a banner that doesn't say SMTP, so it's classified
    #      ftp, then EHLO answered 250 and MAIL FROM. Expect smtp and no ftp
    #  10. 10.9.173.1:50449 -> :2525 the same banner, EHLO answered 550 5.7.1. Expect smtp
    #      and no ftp
    #  11. 10.9.174.1:50450 -> :4433 UDP DTLS ClientHello, ServerHello, a STUN binding
    #      request from the client, then the server's Certificate. Expect the certificate,
    #      alt name alt.example.test
    #  12. 10.9.175.1:50451 -> :3478 STUN over TCP, a Binding request, a 9000 byte one,
    #      over the 8192 Arkime buffers, then one with SOFTWARE after-big-tcp. Expect that
    #      software and the tag stun:message-too-long
    #  13. 10.9.176.1:50453 -> :4433 UDP DTLS ClientHello, a HelloVerifyRequest, an
    #      application data record from the client, the ClientHello again with the cookie,
    #      the ServerHello and Certificate, then a handshake record in epoch 1 whose bytes
    #      look like a ClientHello with other ciphers. Expect the certificate and one JA4
    #  14. 10.9.177.1:50454 -> :80 HTTP GET /before, a GET /bad with the header name @X,
    #      then GET /after on the same connection. Expect /before and the tag
    #      http:parse-error
    #  15. 10.9.178.1:50455 -> :2121 FTP that opens with HELO, answered 500, logs in, then
    #      sends MAIL FROM and RCPT TO, both answered 500. Expect ftp only, no email fields
    #  16. 10.9.179.1:50456 -> :80 HTTP GET /lf whose header line ends in CR with no LF,
    #      then GET /after-lf. Expect /lf and the tag http:parse-error
    TS_START = 1700076000.0
    out = b''
    cmac = bytes.fromhex('02aa00016401')
    smac = bytes.fromhex('02aa00016402')

    # 1: DNS over TCP
    def tcpdns(msg):
        return struct.pack('>H', len(msg)) + msg

    out += _tcp_session('10.9.164.1', '10.9.164.2', 50440, 53, TS_START, [
        ('c', tcpdns(_dns_query(0x6401, 'before-short.example'))),
        ('s', tcpdns(_dns(0x6401, 0x8180, [_dns_question('before-short.example')],
                          [_dns_rr('before-short.example', 'A', _dns_a('10.9.164.10'))]))),
        ('c', tcpdns(struct.pack('>HHHHHH', 0x6402, 0x0100, 0, 0, 0, 0))),
        ('c', tcpdns(_dns_query(0x6403, 'after-short.example'))),
        ('s', tcpdns(_dns(0x6403, 0x8180, [_dns_question('after-short.example')],
                          [_dns_rr('after-short.example', 'A', _dns_a('10.9.164.11'))]))),
    ])

    # 2: SMB2 WRITE over 8 KB with its header split
    _, before = _smb2_create('before-big-write.txt', True)
    _, after = _smb2_create('after-big-write.txt', True)
    data = bytes(range(256)) * 39 + bytes(16)
    write = _smb2_header(9) + struct.pack('<HHIQ16sIIHHI', 49, 0x70, len(data), 0, bytes(16), 0, 0, 0, 0, 0) + data
    write = _nbss(write)
    segments = [('c', _nbss(_smb2_header(5) + before)), ('c', write[:4]), ('c', write[4:34])]
    for i in range(34, len(write), 1460):
        segments.append(('c', write[i:i + 1460]))
    segments.append(('c', _nbss(_smb2_header(5) + after)))
    out += _tcp_session('10.9.165.1', '10.9.165.2', 50441, 445, TS_START + 10, segments)

    # 3: STUN/TURN over UDP with ChannelData
    def stun_udp(fromClient, payload):
        if fromClient:
            return _udp4('10.9.166.1', '10.9.166.2', cmac, smac, 50442, 3478, payload)
        return _udp4('10.9.166.2', '10.9.166.1', smac, cmac, 3478, 50442, payload)

    software = _stun_attr(0x8022, b'resync-client')
    channelData = struct.pack('>HH', 0x4000, 20) + bytes(20)
    notStun = _stun_attr(0x8022, b'not-stun-software')
    out += _records([
        stun_udp(True, _stun(0x0003, b'\x31' * 12, [software])),
        stun_udp(False, _stun(0x0103, b'\x31' * 12, [_stun_attr(0x0016, _stun_address('10.9.166.2', 49152, xor=True))])),
        stun_udp(True, channelData),
        stun_udp(True, _stun(0x0008, b'\x32' * 12, [_stun_attr(0x0012, _stun_address('192.0.2.77', 5000, xor=True))])),
        stun_udp(False, _stun(0x0108, b'\x32' * 12, [])),
        stun_udp(False, b'\x2c\x00' + struct.pack('>H', len(notStun)) + bytes(16) + notStun),
    ], TS_START + 20)

    # 4: DTLS with a stray record before the server's flight
    def dtls_record(ctype, epoch, seq, body):
        return struct.pack('>BHHH', ctype, 0xfefd, epoch, seq >> 32) + struct.pack('>IH', seq & 0xffffffff, len(body)) + body

    def dtls_handshake(hstype, msgSeq, body):
        return (struct.pack('>B', hstype) + struct.pack('>I', len(body))[1:] + struct.pack('>H', msgSeq) +
                b'\x00\x00\x00' + struct.pack('>I', len(body))[1:] + body)

    chello = (b'\xfe\xfd' + bytes(range(0x20, 0x40)) + b'\x00' + b'\x00' +
              struct.pack('>HHH', 4, 0xc02b, 0xc02f) + b'\x01\x00' + struct.pack('>H', 0))
    shello = b'\xfe\xfd' + bytes(range(0x40, 0x60)) + b'\x00' + b'\xc0\x2b' + b'\x00' + b'\x00\x00'
    cert = struct.pack('>I', len(_CERT_SAN_THEN_CERTSIGN))[1:] + _CERT_SAN_THEN_CERTSIGN
    certs = struct.pack('>I', len(cert))[1:] + cert

    def dtls_udp(fromClient, payload):
        if fromClient:
            return _udp4('10.9.167.1', '10.9.167.2', cmac, smac, 50443, 4433, payload)
        return _udp4('10.9.167.2', '10.9.167.1', smac, cmac, 4433, 50443, payload)

    out += _records([
        dtls_udp(True, dtls_record(22, 0, 0, dtls_handshake(1, 0, chello))),
        dtls_udp(False, dtls_record(23, 1, 0, bytes(range(32)))),
        dtls_udp(False, dtls_record(22, 0, 0, dtls_handshake(2, 0, shello)) +
                 dtls_record(22, 0, 1, dtls_handshake(11, 1, certs))),
    ], TS_START + 30)

    # 5: FTP line too long
    longLine = b'SITE ' + b'A' * 4995 + b'\r\n'
    out += _tcp_session('10.9.168.1', '10.9.168.2', 50444, 2121, TS_START + 40, [
        ('s', b'220 files.example FTP server ready\r\n'),
        ('c', b'USER longuser\r\n'),
        ('s', b'331 Password required\r\n'),
        ('c', longLine[0:1400]),
        ('c', longLine[1400:2800]),
        ('c', longLine[2800:4200]),
        ('c', longLine[4200:]),
        ('s', b'500 Line too long\r\n'),
        ('c', b'STOR after-long-line.txt\r\n'),
        ('s', b'226 Transfer complete\r\n'),
    ])

    # 6: FTP that opens with HELO
    out += _tcp_session('10.9.169.1', '10.9.169.2', 50445, 2121, TS_START + 50, [
        ('s', b'220 files.example FTP server ready\r\n'),
        ('c', b'HELO cover.example\r\n'),
        ('s', b'500 HELO not understood\r\n'),
        ('c', b'USER helouser\r\n'),
        ('s', b'331 Password required\r\n'),
        ('c', b'PASS secret\r\n'),
        ('s', b'230 Logged in\r\n'),
        ('c', b'RETR after-helo.bin\r\n'),
        ('s', b'226 Transfer complete\r\n'),
    ])

    # 7: SNMP with a datagram that isn't SNMP
    def snmp_get(community, requestId):
        varbind = _ber(0x30, _ber(0x30, _ber(0x06, bytes([0x2b, 6, 1, 2, 1, 1, 1, 0])) + _ber(0x05, b'')))
        pdu = _ber(0xa0, _ber(0x02, bytes([requestId])) + _ber(0x02, b'\x00') + _ber(0x02, b'\x00') + varbind)
        return _ber(0x30, _ber(0x02, b'\x01') + _ber(0x04, community) + pdu)

    out += _records([
        _udp4('10.9.170.1', '10.9.170.2', cmac, smac, 50446, 161, snmp_get(b'public', 1)),
        _udp4('10.9.170.1', '10.9.170.2', cmac, smac, 50446, 161, b'\x30\x03\x02\x01\x01not snmp at all'),
        _udp4('10.9.170.1', '10.9.170.2', cmac, smac, 50446, 161, snmp_get(b'afterjunk', 2)),
    ], TS_START + 60)

    # 8: SMB2 CREATE over 8 KB
    _, big = _smb2_create('big-create-' + 'x' * 4100 + '.txt', True)
    _, after = _smb2_create('after-big-create.txt', True)
    out += _tcp_session('10.9.171.1', '10.9.171.2', 50447, 445, TS_START + 70, [
        ('c', _nbss(_smb2_header(5) + big)),
        ('c', _nbss(_smb2_header(5) + after)),
    ])

    # 9, 10: SMTP that was classified ftp
    out += _tcp_session('10.9.172.1', '10.9.172.2', 50448, 2525, TS_START + 80, [
        ('s', b'220 mx.example.com ready\r\n'),
        ('c', b'EHLO client.example\r\n'),
        ('s', b'250-mx.example.com\r\n250 8BITMIME\r\n'),
        ('c', b'MAIL FROM:<a@client.example>\r\n'),
        ('s', b'250 2.1.0 Ok\r\n'),
        ('c', b'QUIT\r\n'),
        ('s', b'221 2.0.0 Bye\r\n'),
    ])
    out += _tcp_session('10.9.173.1', '10.9.173.2', 50449, 2525, TS_START + 90, [
        ('s', b'220 mx.example.com ready\r\n'),
        ('c', b'EHLO client.example\r\n'),
        ('s', b'550 5.7.1 Client host rejected\r\n'),
        ('c', b'QUIT\r\n'),
        ('s', b'221 2.0.0 Bye\r\n'),
    ])

    # 11: DTLS with STUN between the server's hello and its certificate
    def dtls_udp2(fromClient, payload):
        if fromClient:
            return _udp4('10.9.174.1', '10.9.174.2', cmac, smac, 50450, 4433, payload)
        return _udp4('10.9.174.2', '10.9.174.1', smac, cmac, 4433, 50450, payload)

    out += _records([
        dtls_udp2(True, dtls_record(22, 0, 0, dtls_handshake(1, 0, chello))),
        dtls_udp2(False, dtls_record(22, 0, 0, dtls_handshake(2, 0, shello))),
        dtls_udp2(True, _stun(0x0001, b'\x33' * 12, [_stun_attr(0x0006, b'ice:user')])),
        dtls_udp2(False, dtls_record(22, 0, 1, dtls_handshake(11, 1, certs))),
    ], TS_START + 100)

    # 12: STUN over TCP with a message too big to buffer
    stream = (_stun(0x0001, b'\x41' * 12, []) +
              _stun(0x0001, b'\x42' * 12, [_stun_attr(0x0013, bytes(9000 - 24))]) +
              _stun(0x0001, b'\x43' * 12, [_stun_attr(0x8022, b'after-big-tcp')]))
    out += _tcp_session('10.9.175.1', '10.9.175.2', 50451, 3478, TS_START + 110,
                        [('c', stream[i:i + 1460]) for i in range(0, len(stream), 1460)])

    # 13: DTLS with a cookie exchange, then a stray record before the real handshake
    def dtls_udp3(fromClient, payload):
        if fromClient:
            return _udp4('10.9.176.1', '10.9.176.2', cmac, smac, 50453, 4433, payload)
        return _udp4('10.9.176.2', '10.9.176.1', smac, cmac, 4433, 50453, payload)

    cookie = bytes(range(0x70, 0x80))
    chelloCookie = (b'\xfe\xfd' + bytes(range(0x20, 0x40)) + b'\x00' + bytes([len(cookie)]) + cookie +
                    struct.pack('>HHH', 4, 0xc02b, 0xc02f) + b'\x01\x00' + struct.pack('>H', 0))
    hvr = b'\xfe\xff' + bytes([len(cookie)]) + cookie
    otherHello = (b'\xfe\xfd' + bytes(range(0x20, 0x40)) + b'\x00' + b'\x00' +
                  struct.pack('>HHH', 4, 0x009c, 0x009d) + b'\x01\x00' + struct.pack('>H', 0))
    out += _records([
        dtls_udp3(True, dtls_record(22, 0, 0, dtls_handshake(1, 0, chello))),
        dtls_udp3(False, dtls_record(22, 0, 0, dtls_handshake(3, 0, hvr))),
        dtls_udp3(True, dtls_record(23, 1, 0, bytes(range(20)))),
        dtls_udp3(True, dtls_record(22, 0, 1, dtls_handshake(1, 1, chelloCookie))),
        dtls_udp3(False, dtls_record(22, 0, 1, dtls_handshake(2, 1, shello)) +
                  dtls_record(22, 0, 2, dtls_handshake(11, 2, certs))),
        dtls_udp3(True, dtls_record(22, 1, 0, dtls_handshake(1, 2, otherHello))),
    ], TS_START + 120)

    # 14: HTTP with a bad header name
    out += _tcp_session('10.9.177.1', '10.9.177.2', 50454, 80, TS_START + 130, [
        ('c', b'GET /before HTTP/1.1\r\nHost: before.example\r\n\r\n'),
        ('s', b'HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n'),
        ('c', b'GET /bad HTTP/1.1\r\nHost: before.example\r\n@X: 1\r\n\r\n'),
        ('s', b'HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\n\r\n'),
        ('c', b'GET /after HTTP/1.1\r\nHost: after.example\r\n\r\n'),
        ('s', b'HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n'),
    ])

    # 15: FTP that opens with HELO, then SMTP commands after the login
    out += _tcp_session('10.9.178.1', '10.9.178.2', 50455, 2121, TS_START + 140, [
        ('s', b'220 files.example FTP server ready\r\n'),
        ('c', b'HELO cover2.example\r\n'),
        ('s', b'500 HELO not understood\r\n'),
        ('c', b'USER helouser2\r\n'),
        ('s', b'331 Password required\r\n'),
        ('c', b'PASS secret\r\n'),
        ('s', b'230 Logged in\r\n'),
        ('c', b'MAIL FROM:<spoof@example.com>\r\n'),
        ('s', b'500 MAIL not understood\r\n'),
        ('c', b'RCPT TO:<victim@example.com>\r\n'),
        ('s', b'500 RCPT not understood\r\n'),
    ])

    # 16: HTTP with a header line that ends in CR and no LF
    out += _tcp_session('10.9.179.1', '10.9.179.2', 50456, 80, TS_START + 150, [
        ('c', b'GET /lf HTTP/1.1\r\nHost: lf.example\r\nX: 1\rZ: 2\r\n\r\n'),
        ('s', b'HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\n\r\n'),
        ('c', b'GET /after-lf HTTP/1.1\r\nHost: lf.example\r\n\r\n'),
        ('s', b'HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n'),
    ])
    return out


def sec_rdp_mcs_client_core():
    # Append RDP sessions whose MCS Connect Initial carries GCC user data the way clients
    # send it, "Duca" then a PER length, then the blocks (Ethernet linktype, 10.9.181.x):
    #   1. 10.9.181.1:50450 -> :3389 Connection Request, Confirm picking standard RDP, then a
    #      CS_CORE block. Expect rdp.clientName RDP-SYNTH-01, keyboardLayout en-US and
    #      clientBuild 3790
    #   2. 10.9.181.1:50451 -> :3389 the same with keyboard layout 0x12345, which isn't in the
    #      table, and client build 0. Expect keyboardLayout 0x12345 and no clientBuild
    TS_START = 1700076000.0

    def tpkt(x224):
        return struct.pack('>BBH', 3, 0, 4 + len(x224)) + x224

    def request(user):
        x224 = b'\xe0\x00\x00\x00\x00\x00' + b'Cookie: mstshash=' + user + b'\r\n' + struct.pack('<BBHI', 1, 0, 8, 3)
        return tpkt(bytes([len(x224)]) + x224)

    def confirm():
        x224 = b'\xd0\x00\x00\x12\x34\x00' + struct.pack('<BBHI', 2, 0, 8, 0)
        return tpkt(bytes([len(x224)]) + x224)

    def mcs_connect(layout, build, name):
        core = struct.pack('<IHHHHII', 0x00080004, 1280, 1024, 0xca01, 0xaa03, layout, build)
        core += name.encode('utf-16-le').ljust(32, b'\0')
        core += struct.pack('<III', 4, 0, 12) + b'\0' * 64
        core += struct.pack('<HHIHHH', 0xca01, 1, 0, 24, 0x0f, 0x07a1) + b'\0' * 64
        core += struct.pack('<BBI', 0, 0, 0)
        blocks = struct.pack('<HH', 0xc001, 4 + len(core)) + core
        blocks += struct.pack('<HHII', 0xc002, 12, 3, 0)
        pdu = bytes.fromhex('0008001000') + b'\x01\xc0\x00Duca' + struct.pack('>H', 0x8000 | len(blocks)) + blocks
        gcc = bytes.fromhex('000500147c0001') + struct.pack('>H', 0x8000 | len(pdu)) + pdu
        domain = (bytes.fromhex('30190201220201020201000201010201000201010202ffff020102')    # target
                  + bytes.fromhex('301902010102010102010102010102010002010102020420020102')  # minimum
                  + bytes.fromhex('301c0202ffff0202fc170202ffff0201010201000201010202ffff020102'))  # maximum
        ber = bytes.fromhex('0401010401010101ff') + domain + b'\x04\x82' + struct.pack('>H', len(gcc)) + gcc
        return tpkt(b'\x02\xf0\x80' + b'\x7f\x65\x82' + struct.pack('>H', len(ber)) + ber)

    out = b''
    for i, (layout, build, name, user) in enumerate([
            (0x409, 3790, 'RDP-SYNTH-01', b'rdpcore'),
            (0x12345, 0, 'RDP-SYNTH-02', b'rdpcore2')]):
        out += _tcp_session('10.9.181.1', '10.9.181.2', 50450 + i, 3389, TS_START + i, [
            ('c', request(user)),
            ('s', confirm()),
            ('c', mcs_connect(layout, build, name)),
        ])
    return out


def sec_esis():
    # Append ES-IS (ISO 9542) hellos and a redirect, 802.3 frames with an LLC header and the
    # 0x82 NLPID (Ethernet linktype):
    #   1. 02:aa:00:01:83:01 -> 09:00:2b:00:00:05 End System Hello, expect esis.type esh
    #   2. 02:aa:00:01:83:02 -> 09:00:2b:00:00:04 Intermediate System Hello, expect esis.type ish
    #   3. 02:aa:00:01:83:02 -> 02:aa:00:01:83:01 Redirect, expect esis.type rd
    TS_START = 1700077000.0
    ES_MAC = bytes.fromhex('02aa00018301')
    IS_MAC = bytes.fromhex('02aa00018302')
    ALL_IS = bytes.fromhex('09002b000005')
    ALL_ES = bytes.fromhex('09002b000004')
    es_nsap = bytes.fromhex('490001aabbccddeeff00')
    is_net = bytes.fromhex('49000111223344556600')

    def esis(pdu_type, body):
        hdr = struct.pack('>BBBBBHH', 0x82, 9 + len(body), 1, 0, pdu_type, 30, 0)
        return hdr + body

    def llc(dmac, smac, pdu):
        frame = b'\xfe\xfe\x03' + pdu
        return dmac + smac + struct.pack('>H', len(frame)) + frame

    esh = esis(2, bytes([1, len(es_nsap)]) + es_nsap)
    ish = esis(4, bytes([len(is_net)]) + is_net)
    rd = esis(6, bytes([len(es_nsap)]) + es_nsap + bytes([6]) + IS_MAC + bytes([0]))
    return _records([
        llc(ALL_IS, ES_MAC, esh),
        llc(ALL_ES, IS_MAC, ish),
        llc(ES_MAC, IS_MAC, rd),
    ], TS_START)


def sec_gquic_q046():
    # Append a gQUIC Q046 long header Initial, whose CHLO is found by searching the
    # packet (Ethernet linktype, 10.9.184.x):
    #   1. 10.9.184.1:50460 -> 10.9.184.2:443 UDP the same Initial twice, the first
    #      classifies and the second is parsed. Expect quic.host q046.example, quic.version
    #      Q046 and quic.useragent Chrome/90.0
    TS_START = 1700078000.0
    CLI_MAC = bytes.fromhex('02aa00018401')
    SRV_MAC = bytes.fromhex('02aa00018402')

    tags = [(b'PAD\x00', b'-' * 900), (b'SNI\x00', b'q046.example'), (b'VER\x00', b'Q046'),
            (b'UAID', b'Chrome/90.0')]
    values = b''
    index = b''
    for tag, value in tags:
        values += value
        index += tag + struct.pack('<I', len(values))
    chlo = b'CHLO' + struct.pack('<HH', len(tags), 0) + index + values
    stream = struct.pack('>BBH', 0xa0, 1, len(chlo)) + chlo
    initial = (b'\xc3Q046\x50' + bytes.fromhex('4601020304050607') + struct.pack('>I', 1)
               + bytes(12) + stream)
    pkt = _udp4('10.9.184.1', '10.9.184.2', CLI_MAC, SRV_MAC, 50460, 443, initial)
    return _records([pkt, pkt], TS_START)


def sec_misc_classifiers():
    # Append one session for each misc.c classifier no other capture reaches, plus an
    # RDP-UDP SYN (Ethernet linktype, 10.9.186.x), expect the protocol named:
    #   vnc, flap, tacacs, sccp, wudo, hdfs, omron-fins (TCP and UDP), ident,
    #   dropbox-lan-sync, aruba-papi, safet, samsung-smartview and rdpudp
    TS_START = 1700079000.0
    CLI_MAC = bytes.fromhex('02aa00018601')
    SRV_MAC = bytes.fromhex('02aa00018602')
    out = b''

    def tcp(n, sport, dport, segments):
        return _tcp_session('10.9.186.%d' % (2 * n + 1), '10.9.186.%d' % (2 * n + 2), sport, dport,
                            TS_START + n, segments)

    def udp(n, sport, dport, payloads, dst=None, dmac=SRV_MAC, ttl=64):
        src = '10.9.186.%d' % (2 * n + 1)
        dst = dst or '10.9.186.%d' % (2 * n + 2)
        return _records([_eth_ip(src, dst, CLI_MAC, dmac, 17, _udp(src, dst, sport, dport, p), ttl=ttl)
                         for p in payloads], TS_START + n)

    def pb_varint(n):
        out = b''
        while n >= 0x80:
            out += bytes([(n & 0x7f) | 0x80])
            n >>= 7
        return out + bytes([n])

    def pb_bytes(num, value):
        return pb_varint(num << 3 | 2) + pb_varint(len(value)) + value

    def pb_int(num, value):
        return pb_varint(num << 3) + pb_varint(value)

    # VNC, the server speaks first
    out += tcp(0, 50600, 5900, [('s', b'RFB 003.008\n'), ('c', b'RFB 003.008\n')])

    # FLAP signon frame, channel 1, version 1
    out += tcp(1, 50601, 5190, [('c', b'*\x01' + struct.pack('>HH', 0x1234, 4) + struct.pack('>I', 1))])

    # TACACS+ unencrypted authentication START and a GETPASS reply
    start = struct.pack('>BBBBBBBB', 1, 1, 1, 1, 5, 4, 10, 0) + b'admin' + b'tty0' + b'10.9.186.5'
    reply = struct.pack('>BBHH', 5, 0, 10, 0) + b'Password: '
    out += tcp(2, 50602, 49, [
        ('c', struct.pack('>BBBBII', 0xc0, 1, 1, 1, 0x12345678, len(start)) + start),
        ('s', struct.pack('>BBBBII', 0xc0, 1, 2, 1, 0x12345678, len(reply)) + reply),
    ])

    # SCCP (Skinny) RegisterMessage
    register = (struct.pack('<I', 0x0001) + b'SEP001122334455\x00' +
                struct.pack('<II', 0, 1) + bytes([10, 9, 186, 7]) + struct.pack('<II', 7, 5))
    out += tcp(3, 50603, 2000, [('c', struct.pack('<II', len(register), 0) + register)])

    # Windows Update Delivery Optimization handshake
    out += tcp(4, 50604, 7680, [('c', b'\x0eSwarm protocol' + bytes(8) + bytes(range(32)) + bytes(range(20)))])

    # HDFS data transfer READ_BLOCK, a protobuf long enough for a two byte length
    block = (pb_bytes(1, b'BP-1234567890-10.9.186.10-1700000000000') +
             pb_int(2, 1073741825) + pb_int(3, 1001) + pb_int(4, 134217728))
    header = pb_bytes(1, pb_bytes(1, block)) + pb_bytes(2, b'DFSClient_NONMAPREDUCE_-1234567890_1_arkime_synthetic_test')
    op = pb_bytes(1, header) + pb_int(2, 0) + pb_int(3, 4096) + pb_int(4, 1)
    out += tcp(5, 50605, 9866, [('c', b'\x00\x1c\x51' + pb_varint(len(op)) + op)])

    # Omron FINS/TCP node address exchange
    out += tcp(6, 50606, 9600, [
        ('c', b'FINS' + struct.pack('>IIII', 12, 0, 0, 0)),
        ('s', b'FINS' + struct.pack('>IIIII', 16, 1, 0, 0x0e, 0x01)),
    ])

    # Ident query and USERID reply
    out += tcp(7, 50607, 113, [('c', b'6193, 23\r\n'), ('s', b'6193, 23 : USERID : UNIX : stjohns\r\n')])

    # Omron FINS/UDP memory area read
    out += udp(8, 9600, 9600, [bytes.fromhex('800002000100000a00010101820064000001')])

    # Dropbox LAN sync discovery broadcast
    out += udp(9, 17500, 17500,
               [b'{"host_int": 123456789, "version": [2, 0], "displayname": "", "port": 17500, "namespaces": [1, 2]}'],
               dst='10.9.186.255', dmac=b'\xff' * 6)

    # Aruba PAPI, version 2 has IPv4 addresses
    papi = (b'\x49\x72\x00\x02' + bytes([10, 9, 186, 22]) + bytes([10, 9, 186, 21]) +
            struct.pack('>HHHHHHHH', 0, 0, 8211, 8211, 0x0003, 0, 1, 0) + bytes(16))   # empty, 16 byte checksum
    out += udp(10, 8211, 8211, [papi])

    # SafetyNET p, the third byte is the length
    out += udp(11, 23294, 23294, [bytes([0x00, 0x01, 24]) + bytes(range(1, 22))])

    # Samsung SmartView discovery to 224.0.0.7
    out += udp(12, 8001, 8001,
               [b'{"data":{"v2":{"uri":"http://10.9.186.25:8001/api/v2/"}},"sid":"uuid:0f4d2a5e-1b2c-4d3e-8f90-a1b2c3d4e5f6",'
                b'"ttl":8000,"type":"alive"}'],
               dst='224.0.0.7', dmac=bytes.fromhex('01005e000007'), ttl=1)

    # RDP-UDP SYN, padded to the 1232 byte MTU like real clients
    syn = struct.pack('>IHHIHH', 0xffffffff, 64, 0x0001, 0x12345678, 1232, 1232)
    out += udp(13, 50613, 3389, [syn + bytes(1232 - len(syn))])
    return out


def sec_dtls_alpn():
    # Append DTLS client hellos with ALPN (Ethernet linktype, 10.9.187.x):
    #   1. 10.9.187.1:50700 -> 10.9.187.2:5684 supported_versions DTLS 1.3, ALPN webrtc,
    #      expect a ja4 starting dd3i with the ALPN wc
    #   2. 10.9.187.3:50701 -> 10.9.187.4:5684 DTLS 1.2, ALPN webrtc- ends in a hyphen,
    #      expect a ja4 starting dd2i whose ALPN is the hex 7d
    TS_START = 1700080000.0
    CLI_MAC = bytes.fromhex('02aa00018701')
    SRV_MAC = bytes.fromhex('02aa00018702')

    def ext(etype, data):
        return struct.pack('>HH', etype, len(data)) + data

    def hello(alpn, versions):
        exts = (ext(0x0017, b'') +
                ext(0x000e, struct.pack('>HH', 2, 0x0001) + b'\x00') +
                ext(0x000a, struct.pack('>HH', 2, 0x001d)) +
                ext(0x000d, struct.pack('>HHH', 4, 0x0403, 0x0804)) +
                ext(0x0010, struct.pack('>HB', len(alpn) + 1, len(alpn)) + alpn))
        if versions:
            exts += ext(0x002b, bytes([2 * len(versions)]) + b''.join(struct.pack('>H', v) for v in versions))
            exts += ext(0x0033, struct.pack('>HHH', 36, 0x001d, 32) + bytes(range(32)))
        body = (struct.pack('>H', 0xfefd) + bytes(range(32)) + b'\x00' + b'\x00' +
                struct.pack('>HHH', 4, 0xc02b, 0x1301) + b'\x01\x00' +
                struct.pack('>H', len(exts)) + exts)
        hs = (b'\x01' + struct.pack('>I', len(body))[1:] + struct.pack('>H', 0) +
              b'\x00\x00\x00' + struct.pack('>I', len(body))[1:] + body)
        return b'\x16' + struct.pack('>HH', 0xfefd, 0) + bytes(6) + struct.pack('>H', len(hs)) + hs

    return _records([
        _udp4('10.9.187.1', '10.9.187.2', CLI_MAC, SRV_MAC, 50700, 5684, hello(b'webrtc', [0xfefc, 0xfefd])),
        _udp4('10.9.187.3', '10.9.187.4', CLI_MAC, SRV_MAC, 50701, 5684, hello(b'webrtc-', None)),
    ], TS_START)


def sec_stun_turn_ipv6():
    # Append a TURN exchange over IPv6 (Ethernet linktype, 2001:db8:188::1 -> ::2 port 3478):
    #   Allocate with XOR-RELAYED-ADDRESS and XOR-MAPPED-ADDRESS IPv6, Refresh, ChannelBind,
    #   a Send and a Data indication. Expect stun.ip to have the relayed and peer IPv6
    #   addresses and stun.type the Refresh, ChannelBind, Send and Data types
    TS_START = 1700081000.0
    CLI_MAC = bytes.fromhex('02aa00018801')
    SRV_MAC = bytes.fromhex('02aa00018802')
    CLI = '2001:db8:188::1'
    SRV = '2001:db8:188::2'
    PEER = '2001:db8:188::99'

    def xaddr6(ip, port, txid):
        key = struct.pack('>I', STUN_COOKIE) + txid
        raw = socket.inet_pton(socket.AF_INET6, ip)
        return (bytes([0, 2]) + struct.pack('>H', port ^ (STUN_COOKIE >> 16)) +
                bytes(a ^ b for a, b in zip(raw, key)))

    def pkt(src, dst, sport, dport, msg, smac, dmac):
        return _eth(dmac, smac, 0x86dd, _ipv6(src, dst, 17, _udp6(src, dst, sport, dport, msg)))

    def c(msg):
        return pkt(CLI, SRV, 50800, 3478, msg, CLI_MAC, SRV_MAC)

    def s(msg):
        return pkt(SRV, CLI, 3478, 50800, msg, SRV_MAC, CLI_MAC)

    t = [bytes([0x88, i]) + bytes(range(10)) for i in range(7)]
    lifetime = _stun_attr(0x000d, struct.pack('>I', 600))
    return _records([
        c(_stun(0x0003, t[0], [_stun_attr(0x0019, struct.pack('>I', 17 << 24))])),
        s(_stun(0x0103, t[0], [_stun_attr(0x0016, xaddr6('2001:db8:188::100', 50000, t[0])),
                               _stun_attr(0x0020, xaddr6(CLI, 50800, t[0])), lifetime])),
        c(_stun(0x0004, t[1], [lifetime])),
        s(_stun(0x0104, t[1], [lifetime])),
        c(_stun(0x0009, t[2], [_stun_attr(0x000c, struct.pack('>I', 0x4000 << 16)),
                               _stun_attr(0x0012, xaddr6(PEER, 40000, t[2]))])),
        s(_stun(0x0109, t[2], [])),
        c(_stun(0x0016, t[3], [_stun_attr(0x0012, xaddr6(PEER, 40000, t[3])), _stun_attr(0x0013, b'hello peer')])),
        s(_stun(0x0017, t[4], [_stun_attr(0x0012, xaddr6(PEER, 40000, t[4])), _stun_attr(0x0013, b'hello back')])),
    ], TS_START)


def sec_websocket_lengths():
    # Append WebSocket sessions with 16 and 64 bit payload lengths (Ethernet linktype):
    #   1. 10.9.189.1:50900 -> 10.9.189.2:80 a masked 300 byte text frame with a control
    #      character and a 2 byte character cut by the 256 byte sample, a text frame with a
    #      64 bit length, and a masked close whose reason has a control character and ends
    #      in a partial character. Expect websocket.textSample, closeCode 1001 and closeReason
    #   2. 10.9.189.3:50901 -> 10.9.189.4:80 a frame whose 64 bit length is past 2GB,
    #      expect the tag websocket:bad-length
    TS_START = 1700082000.0
    import hashlib
    key = b'dGhlIHNhbXBsZSBub25jZQ=='
    accept = base64.b64encode(hashlib.sha1(key + b'258EAFA5-E914-47DA-95CA-C5AB0DC85B11').digest())
    upgrade = [
        ('c', b'GET /chat HTTP/1.1\r\nHost: ws.example\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n'
              b'Sec-WebSocket-Key: ' + key + b'\r\nSec-WebSocket-Version: 13\r\n\r\n'),
        ('s', b'HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n'
              b'Sec-WebSocket-Accept: ' + accept + b'\r\n\r\n'),
    ]
    MASK = bytes.fromhex('a1b2c3d4')

    def masked(b0, payload):
        if len(payload) < 126:
            hdr = bytes([b0, 0x80 | len(payload)])
        else:
            hdr = bytes([b0, 0x80 | 126]) + struct.pack('>H', len(payload))
        return hdr + MASK + bytes(payload[i] ^ MASK[i & 3] for i in range(len(payload)))

    text = b'long\x01' + b'a' * 250 + 'é'.encode() + b'b' * 43
    close = struct.pack('>H', 1001) + b'going\x01away \xe2\x82'
    out = _tcp_session('10.9.189.1', '10.9.189.2', 50900, 80, TS_START, upgrade + [
        ('c', masked(0x81, text)),
        ('s', b'\x81\x7f' + struct.pack('>Q', 17) + b'eight byte length'),
        ('c', masked(0x88, close)),
    ])
    out += _tcp_session('10.9.189.3', '10.9.189.4', 50901, 80, TS_START + 10, upgrade + [
        ('s', b'\x82\x7f' + struct.pack('>Q', 0x100000000) + b'too long'),
    ])
    return out


def sec_ikev1_auth_methods():
    # Append IKEv1 messages (Ethernet linktype, 10.9.191.1:500 <-> 10.9.191.2:500):
    #   1. Main Mode SA whose proposal has an 8 byte SPI and a transform for each
    #      authentication method, with a 4 byte life duration in TLV form. Expect
    #      isakmp.authMethod psk, dss-sig, rsa-sig, rsa-enc, hybrid-rsa, xauth-psk and xauth-rsa
    #   2. An encrypted Quick Mode message, expect isakmp.exchange quick-mode
    #   3. An encrypted New Group Mode message, expect isakmp.exchange new-group-mode
    TS_START = 1700083000.0
    CLI_MAC = bytes.fromhex('02aa00019101')
    SRV_MAC = bytes.fromhex('02aa00019102')
    ISPI = bytes.fromhex('a1a2a3a4a5a6a7a8')
    RSPI = bytes.fromhex('b1b2b3b4b5b6b7b8')

    def isakmp(rspi, firstPayload, exchange, flags, mid, body):
        return ISPI + rspi + struct.pack('>BBBBII', firstPayload, 0x10, exchange, flags, mid, 28 + len(body)) + body

    methods = [1, 2, 3, 4, 5, 64221, 65001, 65005]
    transforms = b''
    for i, method in enumerate(methods):
        attrs = (struct.pack('>HH', 0x8001, 7) + struct.pack('>HH', 0x800e, 256) +
                 struct.pack('>HH', 0x8002, 2) + struct.pack('>HH', 0x8003, method) +
                 struct.pack('>HH', 0x8004, 14) + struct.pack('>HH', 0x800b, 1) +
                 struct.pack('>HHI', 0x000c, 4, 86400))
        body = struct.pack('>BBH', i + 1, 1, 0) + attrs
        transforms += struct.pack('>BBH', 3 if i < len(methods) - 1 else 0, 0, 4 + len(body)) + body
    proposal = struct.pack('>BBBB', 1, 1, 8, len(methods)) + ISPI + transforms
    proposal = struct.pack('>BBH', 0, 0, 4 + len(proposal)) + proposal
    sa = struct.pack('>II', 1, 1) + proposal
    sa = struct.pack('>BBH', 0, 0, 4 + len(sa)) + sa

    def udp(src, dst, smac, dmac, payload):
        return _udp4(src, dst, smac, dmac, 500, 500, payload)

    return _records([
        udp('10.9.191.1', '10.9.191.2', CLI_MAC, SRV_MAC, isakmp(bytes(8), 1, 2, 0, 0, sa)),
        udp('10.9.191.2', '10.9.191.1', SRV_MAC, CLI_MAC, isakmp(RSPI, 8, 32, 1, 0x11223344, bytes(range(48)))),
        udp('10.9.191.1', '10.9.191.2', CLI_MAC, SRV_MAC, isakmp(RSPI, 8, 33, 1, 0x55667788, bytes(range(48, 96)))),
    ], TS_START)


def sec_krb5_error_names():
    # Append a KRB-ERROR with the client realm and name (Ethernet linktype,
    # 10.9.192.2:88 -> 10.9.192.1:50920 UDP). Expect krb5.errorCode KDC_ERR_PREAUTH_REQUIRED,
    # krb5.realm EXAMPLE.COM, krb5.cname alice and krb5.sname krbtgt/EXAMPLE.COM
    TS_START = 1700084000.0
    CLI_MAC = bytes.fromhex('02aa00019201')
    SRV_MAC = bytes.fromhex('02aa00019202')

    def der(tag, body):
        n = len(body)
        if n < 0x80:
            return bytes([tag, n]) + body
        size = n.to_bytes((n.bit_length() + 7) // 8, 'big')
        return bytes([tag, 0x80 | len(size)]) + size + body

    def ctx(n, body):
        return der(0xa0 | n, body)

    def integer(v):
        return der(0x02, bytes([v]))

    def gstr(s):
        return der(0x1b, s.encode())

    def principal(nameType, *parts):
        return der(0x30, ctx(0, integer(nameType)) + ctx(1, der(0x30, b''.join(gstr(p) for p in parts))))

    error = der(0x7e, der(0x30,
                          ctx(0, integer(5)) + ctx(1, integer(30)) +
                          ctx(4, der(0x18, b'20261213120000Z')) + ctx(5, integer(0)) +
                          ctx(6, integer(25)) + ctx(7, gstr('EXAMPLE.COM')) +
                          ctx(8, principal(1, 'alice')) + ctx(9, gstr('EXAMPLE.COM')) +
                          ctx(10, principal(2, 'krbtgt', 'EXAMPLE.COM'))))
    return _records([_udp4('10.9.192.2', '10.9.192.1', SRV_MAC, CLI_MAC, 88, 50920, error)], TS_START)


def sec_http_proxy_split():
    # Append an HTTP proxy session (Ethernet linktype, 10.9.193.1:50930 -> 10.9.193.2:3128):
    #   an absolute URL for a host the Host header doesn't name, a Proxy-Authorization split
    #   across two segments, and a 407 whose Proxy-Authenticate is split the same way.
    #   Expect http.uri proxy.example:3128;http://other.example/path and http.host proxy.example
    #   along with the Host header as sent
    return _tcp_session('10.9.193.1', '10.9.193.2', 50930, 3128, 1700085000.0, [
        ('c', b'GET http://other.example/path HTTP/1.1\r\nHost: proxy.example:3128\r\n'
              b'Proxy-Authorization: Basic dXNlcjpw'),
        ('c', b'YXNz\r\n\r\n'),
        ('s', b'HTTP/1.1 407 Proxy Authentication Required\r\nProxy-Authenticate: Basic realm='),
        ('s', b'"proxy"\r\nContent-Length: 0\r\n\r\n'),
    ])


def sec_http2_padded():
    # Append HTTP/2 with padded frames (Ethernet linktype, 10.9.194.1:50940 -> 10.9.194.2:80):
    #   a request HEADERS with padding and priority and a cookie, a padded response HEADERS,
    #   a padded PUSH_PROMISE, a padded DATA, then the pushed stream. Expect http.uri
    #   h2pad.example/padded and h2pad.example/pushed, http.cookieKey a and b
    def hdr(name, value):
        n = name.encode()
        v = value.encode()
        return b'\x00' + bytes([len(n)]) + n + bytes([len(v)]) + v

    def frame(ftype, flags, streamid, body=b''):
        return struct.pack('>BHBBI', len(body) >> 16, len(body) & 0xffff, ftype, flags, streamid) + body

    def padded(pad, body):
        return bytes([pad]) + body + bytes(pad)

    request = (hdr(':method', 'GET') + hdr(':scheme', 'http') + hdr(':authority', 'h2pad.example') +
               hdr(':path', '/padded') + hdr('cookie', 'a=1; b=2'))
    response = hdr(':status', '200') + hdr('content-type', 'text/plain')
    promise = (struct.pack('>I', 2) + hdr(':method', 'GET') + hdr(':scheme', 'http') +
               hdr(':authority', 'h2pad.example') + hdr(':path', '/pushed'))
    return _tcp_session('10.9.194.1', '10.9.194.2', 50940, 80, 1700086000.0, [
        ('c', b'PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n' + frame(0x04, 0, 0)),
        ('s', frame(0x04, 0, 0)),
        ('c', frame(0x04, 0x01, 0) + frame(0x01, 0x2d, 1, padded(4, struct.pack('>IB', 0, 15) + request))),
        ('s', frame(0x04, 0x01, 0) + frame(0x01, 0x0c, 1, padded(3, response)) +
              frame(0x05, 0x0c, 1, padded(2, promise)) +
              frame(0x00, 0x09, 1, padded(5, b'hello padded')) +
              frame(0x01, 0x04, 2, response) + frame(0x00, 0x01, 2, b'pushed')),
    ])


def sec_smtp_charsets():
    # Append SMTP with encoded word subjects (Ethernet linktype, 10.9.195.1:50950 -> 10.9.195.2:25):
    #   ks_c_5601-1987 base64, windows-1251 and windows-1252 quoted-printable, and a charset
    #   iconv doesn't know, which is kept as it was sent. Expect email.subject with the
    #   decoded Korean, Cyrillic and Latin text and the unknown one as sent
    subjects = [
        b'=?ks_c_5601-1987?B?' + base64.b64encode('안녕'.encode('cp949')) + b'?=',
        b'=?windows-1251?Q?' + b''.join(b'=%02X' % c for c in 'Привет'.encode('cp1251')) + b'?=',
        b'=?windows-1252?Q?caf=E9_cr=E8me?=',
        b'=?x-not-a-charset?B?aGVsbG8=?=',
    ]
    segments = [('s', b'220 mail.example ESMTP\r\n'), ('c', b'EHLO client.example\r\n'), ('s', b'250 mail.example\r\n')]
    for i, subject in enumerate(subjects):
        segments += [
            ('c', b'MAIL FROM:<charset%d@example.com>\r\n' % i), ('s', b'250 Ok\r\n'),
            ('c', b'RCPT TO:<rcpt@example.com>\r\n'), ('s', b'250 Ok\r\n'),
            ('c', b'DATA\r\n'), ('s', b'354 Go\r\n'),
            ('c', b'Subject: ' + subject + b'\r\n\r\nbody\r\n.\r\n'), ('s', b'250 Ok\r\n'),
        ]
    segments += [('c', b'QUIT\r\n'), ('s', b'221 Bye\r\n')]
    return _tcp_session('10.9.195.1', '10.9.195.2', 50950, 25, 1700087000.0, segments)


def sec_dtls_server_hellos():
    # Append DTLS handshakes with server hellos (Ethernet linktype, 10.9.196.x, port 5684):
    #   1. 10.9.196.1:50960 client hello offering DTLS 1.3, the server hello picks it with
    #      supported_versions and a key share. Expect ja4s starting dd302
    #   2. 10.9.196.3:50961 DTLS 1.2, the server hello has a GREASE extension and the ALPN
    #      webrtc- whose last character isn't alphanumeric. Expect ja4s starting dd2037d,
    #      the GREASE extension isn't counted and the ALPN is hex
    TS_START = 1700088000.0
    CLI_MAC = bytes.fromhex('02aa00019601')
    SRV_MAC = bytes.fromhex('02aa00019602')

    def ext(etype, data):
        return struct.pack('>HH', etype, len(data)) + data

    def record(htype, body, seq):
        hs = (bytes([htype]) + struct.pack('>I', len(body))[1:] + struct.pack('>H', seq) +
              b'\x00\x00\x00' + struct.pack('>I', len(body))[1:] + body)
        return b'\x16' + struct.pack('>HH', 0xfefd, 0) + struct.pack('>IH', 0, seq) + struct.pack('>H', len(hs)) + hs

    def client_hello(alpn, versions):
        exts = (ext(0x0017, b'') + ext(0x000a, struct.pack('>HH', 2, 0x001d)) +
                ext(0x000d, struct.pack('>HHH', 4, 0x0403, 0x0804)) +
                ext(0x0010, struct.pack('>HB', len(alpn) + 1, len(alpn)) + alpn))
        if versions:
            exts += ext(0x002b, bytes([2 * len(versions)]) + b''.join(struct.pack('>H', v) for v in versions))
            exts += ext(0x0033, struct.pack('>HHH', 36, 0x001d, 32) + bytes(range(32)))
        return (struct.pack('>H', 0xfefd) + bytes(range(32)) + b'\x00\x00' +
                struct.pack('>HHH', 4, 0xc02b, 0x1301) + b'\x01\x00' + struct.pack('>H', len(exts)) + exts)

    def server_hello(cipher, exts):
        return (struct.pack('>H', 0xfefd) + bytes(range(32, 64)) + b'\x00' + struct.pack('>H', cipher) +
                b'\x00' + struct.pack('>H', len(exts)) + exts)

    sh13 = server_hello(0x1301, ext(0x002b, struct.pack('>H', 0xfefc)) +
                        ext(0x0033, struct.pack('>HH', 0x001d, 32) + bytes(range(64, 96))))
    sh12 = server_hello(0xc02b, ext(0x1a1a, b'') + ext(0xff01, b'\x00') + ext(0x0017, b'') +
                        ext(0x0010, struct.pack('>HB', 8, 7) + b'webrtc-'))

    def pair(n, port, ch, sh):
        c, s = '10.9.196.%d' % (2 * n + 1), '10.9.196.%d' % (2 * n + 2)
        return [_udp4(c, s, CLI_MAC, SRV_MAC, port, 5684, record(1, ch, 0)),
                _udp4(s, c, SRV_MAC, CLI_MAC, 5684, port, record(2, sh, 0))]

    return _records(pair(0, 50960, client_hello(b'webrtc', [0xfefc, 0xfefd]), sh13) +
                    pair(1, 50961, client_hello(b'webrtc-', None), sh12), TS_START)


def sec_ja4ts_rst():
    # Append a TCP handshake the server ends with a reset after retransmitting its SYN-ACK
    # (Ethernet linktype, 10.9.197.1:50970 -> 10.9.197.2:443). Expect a ja4ts ending in
    # the retransmit delay and -R2
    TS_START = 1700089000.0
    CLI_MAC = bytes.fromhex('02aa00019701')
    SRV_MAC = bytes.fromhex('02aa00019702')
    CLI, SRV = '10.9.197.1', '10.9.197.2'

    def seg(src, dst, smac, dmac, sport, dport, seq, ack, flags, options=b'', window=64240, ttl=64):
        options += bytes(-len(options) % 4)
        tcp = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, (5 + len(options) // 4) << 4, flags,
                          window, 0, 0) + options
        pseudo = socket.inet_aton(src) + socket.inet_aton(dst) + struct.pack('>BBH', 0, 6, len(tcp))
        tcp = tcp[:16] + struct.pack('>H', _csum(pseudo + tcp)) + tcp[18:]
        return _eth_ip(src, dst, smac, dmac, 6, tcp, ttl=ttl)

    synOpts = bytes.fromhex('020405b4') + b'\x04\x02' + bytes.fromhex('080a0000000100000000') + b'\x01\x03\x03\x07'
    synAckOpts = bytes.fromhex('020405b4') + b'\x04\x02' + bytes.fromhex('080a0000100000000001') + b'\x01\x03\x03\x08'
    syn = seg(CLI, SRV, CLI_MAC, SRV_MAC, 50970, 443, 0x1000, 0, 0x02, synOpts)
    synAck = seg(SRV, CLI, SRV_MAC, CLI_MAC, 443, 50970, 0x2000, 0x1001, 0x12, synAckOpts, 65160, 58)
    rst = seg(SRV, CLI, SRV_MAC, CLI_MAC, 443, 50970, 0x2001, 0, 0x04, b'', 0, 58)
    out = b''
    for ts, p in ((0.0, syn), (0.02, synAck), (1.02, synAck), (3.02, rst)):
        sec = int(TS_START + ts)
        usec = int(round((TS_START + ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
    return out


def sec_ja4h_edges():
    # Append an HTTP request (Ethernet linktype, 10.9.198.1:50980 -> 10.9.198.2:80) with a
    # cookie that has no =, which JA4H skips, and an Accept-Language of *, which is hex.
    # Expect a ja4h with the language 2a00 and the cookie a alone
    return _tcp_session('10.9.198.1', '10.9.198.2', 50980, 80, 1700090000.0, [
        ('c', b'GET /ja4h HTTP/1.1\r\nHost: ja4h.example\r\nAccept-Language: *;q=0.5\r\n'
              b'Cookie: flag; a=1\r\n\r\n'),
        ('s', b'HTTP/1.1 204 No Content\r\n\r\n'),
    ])


def sec_dhcp_ja4d_edges():
    # Append DHCP and DHCPv6 messages for JA4D (Ethernet linktype):
    #   1. 0.0.0.0:68 -> 255.255.255.255:67 DHCPDISCOVER with a maximum message size of 1500,
    #      expect a ja4d starting disco1500
    #   2. 10.9.199.5:68 -> 10.9.199.1:67 a DHCPDECLINE with only the message type and the
    #      requested address, expect a ja4d ending in _00_00
    #   3. 10.9.199.5:68 -> 10.9.199.1:67 message type 25, past the named ones, expect a ja4d
    #      starting 00025
    #   4. fe80::199:5:546 -> ff02::1:2:547 a DHCPv6 SOLICIT with a client FQDN, expect a
    #      ja4d6 starting solct0010nd
    #   5. fe80::199:5:546 -> ff02::1:2:547 message type 200, which isn't treated as DHCPv6
    TS_START = 1700091000.0
    CLI_MAC = bytes.fromhex('02aa00019905')
    SRV_MAC = bytes.fromhex('02aa00019901')
    BCAST = b'\xff' * 6

    def bootp(ciaddr, options):
        msg = (struct.pack('>BBBBIHH', 1, 1, 6, 0, 0x19900000, 0, 0x8000) +
               socket.inet_aton(ciaddr) + bytes(12) + CLI_MAC + bytes(10) + bytes(64) + bytes(128) +
               b'\x63\x82\x53\x63' + options + b'\xff')
        return msg + bytes(max(0, 300 - len(msg)))

    discover = bootp('0.0.0.0', b'\x35\x01\x01' + b'\x39\x02\x05\xdc' + b'\x37\x03\x01\x03\x06')
    decline = bootp('0.0.0.0', b'\x35\x01\x04' + b'\x32\x04' + socket.inet_aton('10.9.199.5'))
    unknown = bootp('10.9.199.5', b'\x35\x01\x19' + b'\x37\x02\x01\x03')

    def v6(msgType, options):
        return bytes([msgType]) + b'\x19\x90\x01' + options

    duid = struct.pack('>HH', 3, 1) + CLI_MAC
    fqdn = b'\x00' + b'\x04host\x07example\x00'
    solicit = v6(1, struct.pack('>HH', 1, len(duid)) + duid + struct.pack('>HHH', 8, 2, 0) +
                 struct.pack('>HH', 39, len(fqdn)) + fqdn)
    odd = v6(200, struct.pack('>HH', 1, len(duid)) + duid)

    def udp6(payload):
        src, dst = 'fe80::199:5', 'ff02::1:2'
        return _eth(bytes.fromhex('333300010002'), CLI_MAC, 0x86dd,
                    _ipv6(src, dst, 17, _udp6(src, dst, 546, 547, payload)))

    return _records([
        _udp4('0.0.0.0', '255.255.255.255', CLI_MAC, BCAST, 68, 67, discover),
        _udp4('10.9.199.5', '10.9.199.1', CLI_MAC, SRV_MAC, 68, 67, decline),
        _udp4('10.9.199.5', '10.9.199.1', CLI_MAC, SRV_MAC, 68, 67, unknown),
        udp6(solicit),
        udp6(odd),
    ], TS_START)


def sec_ntp_ja4n_edges():
    # Append an NTP client request and server reply (Ethernet linktype,
    # 10.9.200.1:123 <-> 10.9.200.2:123) with a poll of -6, a root delay and dispersion of
    # exactly one second in the reply. Expect ja4n with the root codes 11 and the poll
    # seconds 0015625
    TS_START = 1700092000.0
    CLI_MAC = bytes.fromhex('02aa00020001')
    SRV_MAC = bytes.fromhex('02aa00020002')
    ntpNow = (int(TS_START) + 2208988800) << 32

    def ntp(flags, stratum, poll, precision, delay, disp, refId, ref, org, rec, xmt):
        return (struct.pack('>BBbb', flags, stratum, poll, precision) + struct.pack('>II', delay, disp) +
                refId + struct.pack('>QQQQ', ref, org, rec, xmt))

    request = ntp(0x23, 0, -6, -20, 0, 0, bytes(4), 0, 0, 0, ntpNow)
    reply = ntp(0x24, 2, -6, -23, 0x00010000, 0x00010000, socket.inet_aton('10.9.200.9'),
                ntpNow - (64 << 32), ntpNow, ntpNow + 1000, ntpNow + 2000)
    return _records([
        _udp4('10.9.200.1', '10.9.200.2', CLI_MAC, SRV_MAC, 123, 123, request),
        _udp4('10.9.200.2', '10.9.200.1', SRV_MAC, CLI_MAC, 123, 123, reply),
    ], TS_START)


def _ntp_header(flags, stratum, poll, precision, delay, disp, refId, ref, org, rec, xmt):
    """A 48 byte NTP header, the timestamps are 64 bit NTP times"""
    return (struct.pack('>BBbb', flags, stratum, poll, precision) + struct.pack('>II', delay, disp) +
            refId + struct.pack('>QQQQ', ref, org, rec, xmt))


def sec_ntp_odd():
    # Append odd NTP on port 123 (Ethernet linktype, 10.9.203.1:40123 -> 10.9.203.2:123). JA4N
    # fingerprints every 48+ byte payload whatever the version, mode or stratum, and the first
    # client payload is a 12 byte control message, so it must not decide whether the session
    # gets one. TS_START is after the end of the earlier sections so _after doesn't move it,
    # which keeps the NTP timestamps within 30 days of the capture time. Expect ntp.ja4n:
    #   1. client mode 6 read status request, 12 bytes, too short, no fingerprint
    #   2. client leap 3, version 0, mode 0, stratum 200, poll 17, precision 0, a root delay of
    #      2s and dispersion of 1s, an old reference time, expect 00-3-1-17-256-21_2001_addr_131072
    #   3. server version 7, stratum 1, poll -1, a reference id that isn't text,
    #      expect s7-0-1--1-10-00_1111_data_05
    #   4. server kiss-o'-death RATE, stratum 0, expect s4-3-0-4-23-00_0111_RATE_16
    TS_START = 1766400000.0
    CLI_MAC = bytes.fromhex('02aa00020301')
    SRV_MAC = bytes.fromhex('02aa00020302')
    now = (int(TS_START) + 2208988800) << 32

    short = bytes([0x16, 0x01]) + struct.pack('>HHHHH', 1, 0, 0, 0, 0)
    odd = _ntp_header(0xc0, 200, 17, 0, 0x00020000, 0x00010000, socket.inet_aton('10.9.203.9'),
                      now - (400 * 86400 << 32), 0, 0, now)
    v7 = _ntp_header(0x3c, 1, -1, -10, 0, 0, b'G\xe9S\x00',
                     now - (10 << 32), now, now + 1000, now + 2000)
    kod = _ntp_header(0xe4, 0, 4, -23, 0, 0, b'RATE', 0, now, now + 3000, now + 4000)
    return _records([
        _udp4('10.9.203.1', '10.9.203.2', CLI_MAC, SRV_MAC, 40123, 123, short),
        _udp4('10.9.203.1', '10.9.203.2', CLI_MAC, SRV_MAC, 40123, 123, odd),
        _udp4('10.9.203.2', '10.9.203.1', SRV_MAC, CLI_MAC, 123, 40123, v7),
        _udp4('10.9.203.2', '10.9.203.1', SRV_MAC, CLI_MAC, 123, 40123, kod),
    ], TS_START)


def sec_ntp_ms_sntp():
    # Append a Windows time sync with MS-SNTP authentication (Ethernet linktype,
    # 10.9.204.1:123 -> 10.9.204.2:123). Each message is a 48 byte NTP header and a 72 byte
    # ExtendedAuthenticator ([MS-SNTP] Client ExtendedAuthenticator NTP Request and Server
    # ExtendedAuthenticator NTP Response): the little endian key identifier (the computer
    # account RID), a reserved byte, flags, ClientHashIDHints, SignatureHashID and a 64 byte
    # crypto-checksum, so 120 bytes. TS_START is after the end of the earlier sections like
    # sec_ntp_odd. Expect no ntp.extensions and ntp.ja4n:
    #   1. request leap 3, NTPv3, poll 17, only the transmit time,
    #      expect c3-3-0-17-23-02_0001_0000_131072
    #   2. response from a stratum 3 domain controller, signed with NTLM_PWD_HASH,
    #      expect s3-0-1-17-23-22_1111_addr_131072
    TS_START = 1766400100.0
    CLI_MAC = bytes.fromhex('02aa00020401')
    SRV_MAC = bytes.fromhex('02aa00020402')
    now = (int(TS_START) + 2208988800) << 32
    rid = struct.pack('<I', 1109)

    request = (_ntp_header(0xdb, 0, 17, -23, 0, 0x0001e0a6, bytes(4), 0, 0, 0, now) +
               rid + bytes([0, 0, 0x01, 0]) + bytes(64))
    checksum = bytes((i * 37 + 11) & 0xff for i in range(64))
    response = (_ntp_header(0x1c, 3, 17, -23, 0x00000a3d, 0x00000b1c, socket.inet_aton('10.9.204.9'),
                            now - (300 << 32), now, now + 1000, now + 2000) +
                rid + bytes([0, 0, 0, 0x01]) + checksum)
    return _records([
        _udp4('10.9.204.1', '10.9.204.2', CLI_MAC, SRV_MAC, 123, 123, request),
        _udp4('10.9.204.2', '10.9.204.1', SRV_MAC, CLI_MAC, 123, 123, response),
    ], TS_START)


def sec_ntp_v5():
    # Append an NTPv5 exchange (draft-ietf-ntp-ntpv5-10, Ethernet linktype,
    # 10.9.205.1:40125 -> 10.9.205.2:123). The v5 header is 48 bytes like v4 but has no leap
    # indicator, and Timescale, Era and Flags sit where v4 has the reference id, the Server and
    # Client Cookies where v4 has the reference and origin timestamps. Root delay and
    # dispersion are 4.28 fixed point. Each message carries a Server Information extension
    # field (draft type 0xF505). The ntp parser only knows versions 1 to 4, JA4N reads the
    # header with the v4 offsets. TS_START is after the end of the earlier sections like
    # sec_ntp_odd. Expect ntp.ja4n:
    #   1. request, only the version, mode and client cookie set,
    #      expect c5-0-0-0-256-00_0200_0000_1
    #   2. response, stratum 2, poll 6, UTC era 0, the cookies, receive and transmit times,
    #      expect s5-0-1-6-24-22_2211_0000_64
    TS_START = 1766400200.0
    CLI_MAC = bytes.fromhex('02aa00020501')
    SRV_MAC = bytes.fromhex('02aa00020502')
    now = (int(TS_START) + 2208988800) << 32
    clientCookie = 0x5a17c3e1d2b4f609
    serverCookie = 0x93e0b1c47a2d5f68

    def v5(mode, stratum, poll, precision, delay, disp, timescale, era, flags, sCookie, cCookie,
           rec, xmt, versions, supported):
        return (struct.pack('>BBbbIIBBHQQQQ', (5 << 3) | mode, stratum, poll, precision, delay, disp,
                            timescale, era, flags, sCookie, cCookie, rec, xmt) +
                struct.pack('>HHHH', 0xf505, 8, versions, supported))

    request = v5(3, 0, 0, 0, 0, 0, 0, 0, 0, 0, clientCookie, 0, 0, 0, 0)
    response = v5(4, 2, 6, -24, 0x00a00000, 0x00100000, 0, 0, 0, serverCookie, clientCookie,
                  now + 1000, now + 2000, 0x0018, 0x0007)
    return _records([
        _udp4('10.9.205.1', '10.9.205.2', CLI_MAC, SRV_MAC, 40125, 123, request),
        _udp4('10.9.205.2', '10.9.205.1', SRV_MAC, CLI_MAC, 123, 40125, response),
    ], TS_START)


def sec_tls_client_server_hello():
    # Append a client whose first record is a ServerHello picking TLS_RSA_WITH_RC4_128_SHA
    # (Ethernet linktype, 10.9.201.1:51010 -> 10.9.201.2:443), the server answers with an
    # unexpected_message alert. The client isn't the server, expect tls without a tls.cipher
    # or version, so arkime.tls-weak-cipher doesn't fire
    hello = b'\x02\x00\x00\x26\x03\x03' + bytes(range(0x60, 0x80)) + b'\x00\x00\x05\x00'
    return _tcp_session('10.9.201.1', '10.9.201.2', 51010, 443, 1700095000.0, [
        ('c', b'\x16\x03\x03' + struct.pack('>H', len(hello)) + hello),
        ('s', b'\x15\x03\x03\x00\x02\x02\x0a'),
    ])


def sec_krb5_rc4_ticket():
    # Append a Kerberoasting style ticket request (Ethernet linktype, 10.9.180.x):
    #   1. 10.9.180.1:60180 -> 10.9.180.2:88 UDP TGS-REQ for MSSQLSvc/sql.synth.example:1433
    #      offering only rc4-hmac, and the TGS-REP whose ticket is rc4-hmac. Expect
    #      krb5.ticketEtype rc4-hmac, which the arkime.krb5-weak-ticket detection matches
    TS_START = 1700070000.0
    CLI_MAC = bytes.fromhex('02aa00018001')
    SRV_MAC = bytes.fromhex('02aa00018002')
    CLI_IP = '10.9.180.1'
    SRV_IP = '10.9.180.2'

    def csum(data):
        if len(data) & 1:
            data += b'\0'
        s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
        while s >> 16:
            s = (s & 0xffff) + (s >> 16)
        return (~s) & 0xffff

    def ip4(a):
        return bytes(map(int, a.split('.')))

    def eth_ip_udp(src, dst, smac, dmac, sport, dport, payload):
        udplen = 8 + len(payload)
        ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + udplen, 1, 0, 64, 17, 0, ip4(src), ip4(dst))
        ip = ip[:10] + struct.pack('>H', csum(ip)) + ip[12:]
        udp = struct.pack('>HHHH', sport, dport, udplen, 0)
        pseudo = ip[12:20] + struct.pack('>BBH', 0, 17, udplen)
        ck = csum(pseudo + udp + payload)
        udp = udp[:6] + struct.pack('>H', ck if ck else 0xffff)
        return dmac + smac + b'\x08\x00' + ip + udp + payload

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
    SNAME = ['MSSQLSvc', 'sql.synth.example:1433']
    # pre-auth data pads the message past 128 bytes so the pvno lands at the classifier offset
    padata = seq(seq(ctx(1, integer(1)), ctx(2, der(0x04, b'\x22' * 96))))
    req_body = seq(ctx(0, der(0x03, b'\x00\x40\x81\x00\x10')),
                   ctx(2, gstr(REALM)),
                   ctx(3, principal(2, SNAME)),
                   ctx(5, der(0x18, b'20370913024805Z')),
                   ctx(7, der(0x02, b'\x23\x45\x67\x89')),
                   ctx(8, seq(integer(23))))
    tgs_req = app(12, seq(ctx(1, integer(5)), ctx(2, integer(12)), ctx(3, padata), ctx(4, req_body)))
    ticket = app(1, seq(ctx(0, integer(5)), ctx(1, gstr(REALM)), ctx(2, principal(2, SNAME)),
                        ctx(3, seq(ctx(0, integer(23)), ctx(1, integer(3)), ctx(2, der(0x04, b'\xcc' * 64))))))
    tgs_rep = app(13, seq(ctx(0, integer(5)), ctx(1, integer(13)), ctx(3, gstr(REALM)),
                          ctx(4, principal(1, ['roaster'])), ctx(5, ticket),
                          ctx(6, seq(ctx(0, integer(23)), ctx(2, der(0x04, b'\xdd' * 48))))))

    pkts = [eth_ip_udp(CLI_IP, SRV_IP, CLI_MAC, SRV_MAC, 60180, 88, tgs_req),
            eth_ip_udp(SRV_IP, CLI_IP, SRV_MAC, CLI_MAC, 88, 60180, tgs_rep)]
    out = b''
    ts = TS_START
    for p in pkts:
        sec = int(ts)
        usec = int(round((ts - sec) * 1e6))
        out += struct.pack('<IIII', sec, usec, len(p), len(p)) + p
        ts += 0.05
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


def _csum16(data):
    if len(data) % 2:
        data += b'\0'
    s = sum(struct.unpack('>%dH' % (len(data) // 2), data))
    while s >> 16:
        s = (s & 0xffff) + (s >> 16)
    return ~s & 0xffff


def _tcp_frame(src, dst, smac, dmac, sport, dport, seq, ack, flags, payload=b'', window=8192):
    """Ethernet, IPv4 and TCP with checksums, and an MSS option on a SYN like a real stack"""
    opts = struct.pack('>BBH', 2, 4, 1460) if flags & 0x02 else b''
    tcp = struct.pack('>HHIIBBHHH', sport, dport, seq, ack, (5 + len(opts) // 4) << 4, flags, window, 0, 0) + opts + payload
    pseudo = socket.inet_aton(src) + socket.inet_aton(dst) + struct.pack('>BBH', 0, 6, len(tcp))
    tcp = tcp[:16] + struct.pack('>H', _csum16(pseudo + tcp)) + tcp[18:]
    ip = struct.pack('>BBHHHBBH4s4s', 0x45, 0, 20 + len(tcp), 1, 0, 64, 6, 0,
                     socket.inet_aton(src), socket.inet_aton(dst))
    ip = ip[:10] + struct.pack('>H', _csum16(ip)) + ip[12:]
    return dmac + smac + struct.pack('>H', 0x0800) + ip + tcp


def _records_step(pkts, ts, step):
    out = b''
    for p in pkts:
        sec = int(ts)
        out += struct.pack('<IIII', sec, int(round((ts - sec) * 1e6)), len(p), len(p)) + p
        ts += step
    return out


def sec_claimed_ip():
    # Special ops from a WISE ip list only apply to the session's own ips, for tests/claimed-ip.t.
    # tests/ip.wise lists 203.0.113.99 and 203.0.113.88 with _dontSaveSPI=1 and tags=claimedwise.
    #   1. 10.79.0.1:40001 -> 10.79.0.2:80, X-Forwarded-For: 203.0.113.99. The claimed ip gets
    #      the tag, but not the _dontSaveSPI, so the session is saved
    #   2. 10.79.0.1:40002 -> 10.79.0.2:80, Host: 203.0.113.99. An ip used as a Host is looked
    #      up as an ip, the same as above
    #   3. 203.0.113.88:40003 -> 10.79.0.2:80, the session's own ip is listed, so _dontSaveSPI
    #      still applies and it isn't saved
    server = '10.79.0.2'
    cmac, smac = bytes.fromhex('020000000001'), bytes.fromhex('020000000002')

    def frame(src, dst, sport, dport, seq, ack, flags, payload=b''):
        if src == server:
            return _tcp_frame(src, dst, smac, cmac, sport, dport, seq, ack, flags, payload)
        return _tcp_frame(src, dst, cmac, smac, sport, dport, seq, ack, flags, payload)

    def connection(client, sport, headers, c=1000, s=5000):
        req = b'GET / HTTP/1.1\r\n' + headers + b'\r\n'
        rsp = b'HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok'
        return [frame(client, server, sport, 80, c, 0, 0x02),
                frame(server, client, 80, sport, s, c + 1, 0x12),
                frame(client, server, sport, 80, c + 1, s + 1, 0x10),
                frame(client, server, sport, 80, c + 1, s + 1, 0x18, req),
                frame(server, client, 80, sport, s + 1, c + 1 + len(req), 0x18, rsp),
                frame(client, server, sport, 80, c + 1 + len(req), s + 1 + len(rsp), 0x11),
                frame(server, client, 80, sport, s + 1 + len(rsp), c + 2 + len(req), 0x11),
                frame(client, server, sport, 80, c + 2 + len(req), s + 2 + len(rsp), 0x10)]

    return _records_step(connection('10.79.0.1', 40001, b'Host: claimed.example\r\nX-Forwarded-For: 203.0.113.99\r\n') +
                         connection('10.79.0.1', 40002, b'Host: 203.0.113.99\r\n') +
                         connection('203.0.113.88', 40003, b'Host: real.example\r\n'),
                         1766100000.0, 0.01)


def sec_sctp_restart():
    # SCTP INIT on an association that is already up, 10.80.0.1 <-> 10.80.0.2:80
    #   1. :5000, tags 0x11111111/0x22222222, GET /legit. Then a spoofed packet with vtag 0, an
    #      INIT with a new tag and tsn and a DATA with GET /injected bundled after it. Nobody
    #      answers it, so it's ignored and GET /legit2 that follows is kept
    #   2. :5001, GET /before, then a restart: an INIT with tag 0x33333333, an INIT ACK carrying
    #      that tag, then a COOKIE ECHO with the INIT ACK's tag and GET /after bundled, and a
    #      COOKIE ACK. GET /after and the reply with the new tags are kept
    #   3. :5002, GET /legit, then a spoofed INIT the server answers with an INIT ACK, as it does
    #      for any INIT. No COOKIE ECHO follows, so GET /legit2 and its reply with the original
    #      tags are still kept
    A, B = '10.80.0.1', '10.80.0.2'
    amac, bmac = bytes.fromhex('020000000001'), bytes.fromhex('020000000002')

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
        pad = (4 - (len(body) & 3)) & 3
        return struct.pack('>BBH', ctype, flags, 4 + len(body)) + body + b'\0' * pad

    def init(ctype, itag, tsn):
        return chunk(ctype, 0, struct.pack('>IIHHI', itag, 65535, 10, 10, tsn))

    def data(tsn, payload):
        return chunk(0, 0x03, struct.pack('>IHHI', tsn, 0, 0, 0) + payload)

    def cookie_echo(cookie):
        return chunk(10, 0, cookie)

    def cookie_ack():
        return chunk(11, 0, b'')

    def sctp(src, dst, sport, dport, vtag, chunks):
        pkt = struct.pack('>HHII', sport, dport, vtag, 0) + b''.join(chunks)
        pkt = pkt[:8] + struct.pack('<I', crc32c(pkt)) + pkt[12:]
        smac, dmac = (amac, bmac) if src == A else (bmac, amac)
        return _eth_ip(src, dst, smac, dmac, 132, pkt)

    def get(host, path):
        return b'GET ' + path + b' HTTP/1.1\r\nHost: ' + host + b'\r\n\r\n'

    def ok(code):
        return b'HTTP/1.1 ' + code + b'\r\nContent-Length: 0\r\n\r\n'

    pa, ta, tb = 5000, 0x11111111, 0x22222222
    spoofed = [sctp(A, B, pa, 80, 0, [init(1, ta, 100)]),
               sctp(B, A, 80, pa, ta, [init(2, tb, 500)]),
               sctp(A, B, pa, 80, tb, [data(100, get(b'legit.example', b'/legit'))]),
               sctp(B, A, 80, pa, ta, [data(500, ok(b'200 OK'))]),
               sctp(A, B, pa, 80, 0, [init(1, 0xdeadbeef, 9000), data(9000, get(b'injected.example', b'/injected'))]),
               sctp(A, B, pa, 80, tb, [data(101, get(b'legit2.example', b'/legit2'))]),
               sctp(B, A, 80, pa, ta, [data(501, ok(b'404 Nope'))])]

    pa, ta, tb, ta2, tb2 = 5001, 0x11111112, 0x22222223, 0x33333333, 0x44444444
    restart = [sctp(A, B, pa, 80, 0, [init(1, ta, 100)]),
               sctp(B, A, 80, pa, ta, [init(2, tb, 500)]),
               sctp(A, B, pa, 80, tb, [data(100, get(b'before.example', b'/before'))]),
               sctp(B, A, 80, pa, ta, [data(500, ok(b'200 OK'))]),
               sctp(A, B, pa, 80, 0, [init(1, ta2, 700)]),
               sctp(B, A, 80, pa, ta2, [init(2, tb2, 900)]),
               sctp(A, B, pa, 80, tb2, [cookie_echo(b'cookie-restart!!'), data(700, get(b'after.example', b'/after'))]),
               sctp(B, A, 80, pa, ta2, [cookie_ack()]),
               sctp(B, A, 80, pa, ta2, [data(900, ok(b'201 Created'))])]

    pa, ta, tb = 5002, 0x11111113, 0x22222224
    answered = [sctp(A, B, pa, 80, 0, [init(1, ta, 100)]),
                sctp(B, A, 80, pa, ta, [init(2, tb, 500)]),
                sctp(A, B, pa, 80, tb, [data(100, get(b'legit.example', b'/legit'))]),
                sctp(B, A, 80, pa, ta, [data(500, ok(b'200 OK'))]),
                sctp(A, B, pa, 80, 0, [init(1, 0xdeadbeef, 9000)]),
                sctp(B, A, 80, pa, 0xdeadbeef, [init(2, 0x55555555, 7000)]),
                sctp(A, B, pa, 80, tb, [data(101, get(b'legit2.example', b'/legit2'))]),
                sctp(B, A, 80, pa, ta, [data(501, ok(b'404 Nope'))])]

    return _records_step(spoofed + restart + answered, 1766200000.0, 0.01)


def sec_ssh_kexinit_repeat():
    # SSH sides that send more than one KEXINIT, 10.81.0.1:40001 -> 10.81.0.2:22. Each side sends
    # its version line and a KEXINIT, then a second KEXINIT with other names. Only the first
    # KEXINIT of each side is used, so the negotiated names are curve25519-sha256, ssh-ed25519,
    # chacha20-poly1305@openssh.com, hmac-sha2-256 and none
    client, server = '10.81.0.1', '10.81.0.2'
    cmac, smac = bytes.fromhex('020000000001'), bytes.fromhex('020000000002')

    def frame(src, dst, sport, dport, seq, ack, flags, payload=b''):
        if src == client:
            return _tcp_frame(src, dst, cmac, smac, sport, dport, seq, ack, flags, payload, window=65535)
        return _tcp_frame(src, dst, smac, cmac, sport, dport, seq, ack, flags, payload, window=65535)

    def namelist(names):
        return struct.pack('>I', len(names)) + names

    def kexinit(kex, hostkey, cipher, mac):
        body = (bytes([20]) + b'\x11' * 16 + namelist(kex) + namelist(hostkey) + namelist(cipher) + namelist(cipher) +
                namelist(mac) + namelist(mac) + namelist(b'none') + namelist(b'none') + namelist(b'') + namelist(b'') +
                b'\0' + struct.pack('>I', 0))
        pad = 8 - ((5 + len(body)) % 8)
        if pad < 4:
            pad += 8
        return struct.pack('>IB', 1 + len(body) + pad, pad) + body + b'\0' * pad

    first = kexinit(b'curve25519-sha256,diffie-hellman-group14-sha256', b'ssh-ed25519,rsa-sha2-512',
                    b'chacha20-poly1305@openssh.com,aes256-gcm@openssh.com', b'hmac-sha2-256,hmac-sha2-512')
    again = kexinit(b'diffie-hellman-group14-sha256', b'rsa-sha2-512', b'aes256-gcm@openssh.com', b'hmac-sha2-512')
    data = [b'SSH-2.0-OpenSSH_9.6\r\n', first, again]

    sp, c, s = 40001, 1000, 5000
    pkts = [frame(client, server, sp, 22, c, 0, 0x02),
            frame(server, client, 22, sp, s, c + 1, 0x12),
            frame(client, server, sp, 22, c + 1, s + 1, 0x10)]
    c += 1
    s += 1
    for d in data:
        pkts.append(frame(server, client, 22, sp, s, c, 0x18, d))
        s += len(d)
        pkts.append(frame(client, server, sp, 22, c, s, 0x18, d))
        c += len(d)
    pkts += [frame(client, server, sp, 22, c, s, 0x11),
             frame(server, client, 22, sp, s, c + 1, 0x11),
             frame(client, server, sp, 22, c + 1, s + 1, 0x10)]
    return _records_step(pkts, 1766300000.0, 0.01)


def sec_confirm_wrong_side():
    # Sessions where the client sends what only a server sends and the server says nothing, the
    # handshake shows which side is which, so none confirms its protocol (Ethernet linktype,
    # 10.9.206.x - 10.9.211.x):
    #   1. 10.9.206.1:50600 -> :25 an SMTP banner and a 250 reply. Expect smtp, not confirmed
    #   2. 10.9.207.1:50601 -> :445 an SMB2 NEGOTIATE response. Expect smb, not confirmed
    #   3. 10.9.208.1:50602 -> :1433 a TDS tabular response. Expect tds, not confirmed
    #   4. 10.9.209.1:50603 -> :443 an SSLv2 ServerHello. Expect tls, not confirmed
    #   5. 10.9.210.1:50604 -> :80 the HTTP/2 preface, then HEADERS with :status 200. Expect http2,
    #      not confirmed
    # And a server's reply chain, which is read as replies:
    #   6. 10.9.211.1:50605 -> :445 an SMB1 NEGOTIATE request, answered by a SESSION_SETUP_ANDX
    #      reply chained to a TREE_CONNECT_ANDX reply. Expect smb confirmed and no share, the tree
    #      connect reply names no share
    TS_START = 1700090000.0

    smb2_rsp = _smb2_header(0, 1) + struct.pack('<HHHH', 65, 1, 0x0311, 0) + bytes(56)
    done = bytes([0xfd]) + struct.pack('<HHQ', 0, 0, 0)
    tds_rsp = bytes([0x04, 0x01]) + struct.pack('>H', 8 + len(done)) + bytes([0, 0, 1, 0]) + done
    hello = struct.pack('>BBBHHHH', 4, 1, 0, 0x0002, 0, 0, 16) + bytes(range(0x40, 0x50))
    h2 = (b'PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n' + struct.pack('>I', 0)[1:] + b'\x04\x00' + struct.pack('>I', 0) +
          struct.pack('>I', 1)[1:] + b'\x01\x05' + struct.pack('>I', 1) + b'\x88')

    # SESSION_SETUP_ANDX reply, 3 words, chained at 32 + 9 + 2 + bytes to the TREE_CONNECT_ANDX reply
    native = '\0'.encode('utf-16-le') + 'Unix\0'.encode('utf-16-le') + 'Samba\0'.encode('utf-16-le')
    setup_len = 1 + 6 + 2 + len(native)
    tree_offset = 32 + setup_len + (setup_len % 2)
    setup = struct.pack('<BBBHH', 3, 0x75, 0, tree_offset, 0) + struct.pack('<H', len(native)) + native
    setup += bytes(tree_offset - 32 - len(setup))
    # A low ByteCount byte of 2 is a password length when read as a request
    tree_bytes = b'IPC\x00' + 'REPLY-NOT-A-SHARE\0'.encode('utf-16-le')
    tree_bytes += bytes(0x102 - len(tree_bytes))
    tree = struct.pack('<BBBHH', 3, 0xff, 0, 0, 1) + struct.pack('<H', len(tree_bytes)) + tree_bytes
    reply_hdr = b'\xffSMB' + struct.pack('<BIBHH8sHHHHH', 0x73, 0, 0x98, 0xc803, 0, bytes(8), 0, 0xffff, 1, 100, 1)
    neg_req = _smb1_header(0x72) + struct.pack('<BH', 0, 12) + b'\x02NT LM 0.12\x00'

    out = b''
    for n, (port, segments) in enumerate([
            (25, [('c', b'220 mail.example ESMTP ready\r\n250 ok\r\n')]),
            (445, [('c', _nbss(smb2_rsp))]),
            (1433, [('c', tds_rsp)]),
            (443, [('c', struct.pack('>H', 0x8000 | len(hello)) + hello)]),
            (80, [('c', h2)]),
            (445, [('c', _nbss(neg_req)), ('s', _nbss(reply_hdr + setup + tree))])]):
        out += _tcp_session('10.9.%d.1' % (206 + n), '10.9.%d.2' % (206 + n), 50600 + n, port, TS_START + n * 10, segments)
    return out


def sec_ids_gaps():
    # Sessions for the parser fixes and fields for gaps in what Arkime decoded
    # (Ethernet linktype, 10.9.212.x - 10.9.232.x):
    #   1. 10.9.212.1:50700 -> :443 TLS 1.2 where an unrecognized_name warning comes before the
    #      ServerHello. Expect tls.cipher and tls.handshake full
    #   2. 10.9.212.3:50701 -> :443 TLS 1.2, the server goes from its ServerHello straight to
    #      ChangeCipherSpec. Expect tls.handshake resumed
    #   3. 10.9.212.5:50702 -> :443 TLS 1.3 whose ServerHello has pre_shared_key. Expect
    #      tls.handshake resumed
    #   4. 10.9.213.1:50710 -> :1812 RADIUS Access-Requests with Calling-Station-Id written with
    #      dashes, colons, Cisco dots, a single dash and one that isn't a MAC. Expect 4 radius.mac
    #   5. 10.9.214.1:50720 -> :88 Kerberos over TCP, an AS-REP and a TGS-REP for the three part
    #      ldap/dc1.gaps.example/gaps.example in one segment. Expect krb5.replyEtype rc4-hmac and
    #      aes256-cts-hmac-sha1-96, the cname, both snames and the realm
    #   6. 10.9.215.1:50730 -> :3306 a MySQL login over 255 bytes long because of its connection
    #      attributes. Expect mysql.user longlogin
    #   7. 10.9.216.1:50740 -> :50741 DTLS on the ports a STUN exchange just used. Expect stun, dtls
    #      and host.http dtls-gaps.example
    #   8. 10.9.217.1:50750 -> :22 SSH whose server sends two lines before its version, then a
    #      password that fails and one that works. Expect ssh.auth failure and success
    #   9. 10.9.218.1:50760 -> :25 SMTP with a MIME message sent as three BDAT chunks that split a
    #      header and a base64 line. Expect one email.subject, email.fn gaps.txt, its md5, and
    #      email.url with the URLs of the quoted-printable and the base64 part
    #  10. 10.9.219.1:50770 -> :49670 DCE/RPC to the AD CS interfaces. Expect icertpassage,
    #      icertrequestd, icertadmind and dcerpc.operation CertServerRequest
    #  11. 10.9.220.1:50780 -> :445 SMB1 DELETE that works, DELETE that is refused, RENAME, NT_RENAME
    #      and a create with delete on close. Expect smb.fn.deleted gone1.txt and onclose1.txt, not
    #      kept1.txt, smb.fn.renamed new1.txt and hard1.txt, smb.status STATUS_ACCESS_DENIED
    #  12. 10.9.221.1:50781 -> :445 SMB2 create, rename and delete by file id, a compound create and
    #      delete, and a refused delete. Expect smb.fn.deleted old2.txt and compound2.txt, not
    #      kept2.txt, smb.fn.renamed new2.txt, smb.status STATUS_CANNOT_DELETE. Every file id has
    #      the same persistent ^ volatile
    #  13. 10.9.222.1:50790 -> :110 POP3 with a mail for RETR. Expect the email fields and email.url
    #  14. 10.9.223.1:50800 -> :80 HTTP responses with gzip, zlib deflate and raw deflate bodies, a
    #      gzip body that is cut short, filename= and filename*=, then a multipart upload. Expect
    #      http.md5 to have 2 decompressed hashes (both deflates are the same text), and http.filename report.csv,
    #      naïve.txt and upload.bin. Not zstd, builds don't always have it
    #  15. 10.9.224.1:50810 -> :80 HTTP/2 with a gzip DATA and a content-disposition. Expect
    #      http.md5 as sent and decompressed, and http.filename h2.html
    #      Then a gzip body that is all zeros, over the ratio limit so only its http.md5 as sent
    #  16. 10.9.225.1:50820 -> 10.9.225.2:53 DNS captured before segmentation offload filled in the
    #      IPv4 total length. Expect dns.host tso.gaps.example
    #  17. 10.9.226.1:50830 -> :25 SMTP whose server side sends a STARTTLS after the client started a
    #      BDAT LAST chunk, then the client carries on. Nothing more than smtp, it must not crash
    #  18. 10.9.226.3:50831 -> :110 POP3 with a mail that has a dot between bare CRs and one before a
    #      NUL, both followed by SMTP commands. Expect email.subject Bare CR and email.url, but no
    #      injected@gaps.example
    #  19. 10.9.226.5:50832 -> :22 SSH like 8 where every password fails. Expect ssh.auth failure only
    #  20. 10.9.226.7:50833 -> :25 SMTP with a refused BDAT and then a whole message. Expect
    #      email.subject After refused
    #  21. 10.9.228.1:50840 -> :443 TLS 1.2 whose server messages are split over records inside the
    #      Certificate header, inside each of the 2 certificates and inside the ServerKeyExchange.
    #      Expect both certificates, tls.group and tls.handshake full
    #  22. 10.9.228.3:50841 -> :443 the same but the capture ends inside the second certificate.
    #      Expect the second one without its hashes
    #  23. 10.9.229.1 DHCP requests with option 81 as dns labels, as dns labels without a domain, as
    #      ascii with a flag set, and with bad labels. Expect the 3 names in dhcp.host
    #  24. 10.9.230.1:50842 -> :53 DNS answered with only a header, FORMERR
    #  25. 10.9.230.1:50843 -> :53 a chaosnet version.bind TXT, its NS and an A, which chaosnet has
    #      in another form. Expect the TXT and NS answers, and no ip
    #  26. 10.9.230.1:50844 -> :53 like 24 over TCP
    #  27. 10.9.231.1:50845 -> :110 POP3 with a greeting that doesn't say pop. Expect user gapuser
    #  28. 10.9.231.1:50846 -> :110 POP3 with a greeting that is only +OK. Expect user gapuser2
    #  29. 10.9.231.1:50847 -> :50848 text that starts with +OK on another port. Not pop3
    #  30. 10.9.232.1:50849 -> :80 WebSocket with a compressed text message, one in two frames, then
    #      one that isn't compressed. Expect websocket.textSample of only the last one
    TS_START = 1700100000.0
    CLI_MAC = bytes.fromhex('02aa00021201')
    SRV_MAC = bytes.fromhex('02aa00021202')

    def udp(src, dst, sport, dport, payload, fromClient=True):
        smac, dmac = (CLI_MAC, SRV_MAC) if fromClient else (SRV_MAC, CLI_MAC)
        return _udp4(src, dst, smac, dmac, sport, dport, payload)

    def fill(n, seed):
        return bytes((seed * 29 + i * 11) & 0xff for i in range(n))

    out = b''

    # 1 - 3: TLS
    client_hello, _ = _tls_hellos()

    def record(rtype, body, ver=b'\x03\x03'):
        return bytes([rtype]) + ver + struct.pack('>H', len(body)) + body

    def handshake(hstype, body):
        return bytes([hstype]) + struct.pack('>I', len(body))[1:] + body

    def ext(etype, data):
        return struct.pack('>HH', etype, len(data)) + data

    def server_hello(cipher, sid, exts):
        return handshake(2, b'\x03\x03' + fill(32, 1) + bytes([len(sid)]) + sid + cipher + b'\x00' +
                         struct.pack('>H', len(exts)) + exts)

    ccs = record(0x14, b'\x01')
    out += _tcp_session('10.9.212.1', '10.9.212.2', 50700, 443, TS_START, [
        ('c', record(0x16, client_hello('alert.gaps.example'), b'\x03\x01')),
        ('s', record(0x15, b'\x01\x70') + record(0x16, server_hello(b'\xc0\x2f', b'', ext(0xff01, b'\x00'))) +
              record(0x16, handshake(14, b''))),
        ('c', record(0x16, handshake(16, b'\x20' + fill(32, 2))) + ccs + record(0x16, fill(40, 3))),
        ('s', ccs + record(0x16, fill(40, 5))),
        ('c', record(0x17, fill(60, 6))),
        ('s', record(0x17, fill(90, 7))),
    ])
    out += _tcp_session('10.9.212.3', '10.9.212.4', 50701, 443, TS_START + 10, [
        ('c', record(0x16, client_hello('resumed12.gaps.example', sid=fill(32, 4)), b'\x03\x01')),
        ('s', record(0x16, server_hello(b'\xc0\x2f', fill(32, 4), ext(0xff01, b'\x00'))) + ccs + record(0x16, fill(40, 5))),
        ('c', ccs + record(0x16, fill(40, 3))),
        ('c', record(0x17, fill(60, 6))),
        ('s', record(0x17, fill(90, 7))),
    ])
    keyShare = ext(0x0033, struct.pack('>HH', 0x001d, 32) + fill(32, 9))
    out += _tcp_session('10.9.212.5', '10.9.212.6', 50702, 443, TS_START + 20, [
        ('c', record(0x16, client_hello('resumed13.gaps.example'), b'\x03\x01')),
        ('s', record(0x16, server_hello(b'\x13\x01', b'', keyShare + ext(0x002b, b'\x03\x04') + ext(0x0029, b'\x00\x00'))) +
              ccs + record(0x17, fill(80, 5))),
        ('c', ccs + record(0x17, fill(53, 3))),
        ('c', record(0x17, fill(60, 6))),
        ('s', record(0x17, fill(90, 7))),
    ])

    # 4: RADIUS
    out += _records([
        udp('10.9.213.1', '10.9.213.2', 50710, 1812,
            _radius(1, i, fill(16, i), [_radius_attr(1, b'gapuser'), _radius_attr(31, station)]))
        for i, station in enumerate([b'00-10-A4-23-19-C0', b'00:10:a4:23:19:c1', b'0010.A423.19C2', b'0010a4-2319c3', b'+15555550100x'])
    ], TS_START + 30)

    # 5: Kerberos
    def der(tag, body):
        size = bytes([len(body)]) if len(body) < 128 else b'\x82' + struct.pack('>H', len(body))
        return bytes([tag]) + size + body

    def seq(*items):
        return der(0x30, b''.join(items))

    def ctx(n, body):
        return der(0xa0 | n, body)

    def integer(v):
        return der(0x02, bytes([v]))

    def principal(ntype, *names):
        return seq(ctx(0, integer(ntype)), ctx(1, seq(*[der(0x1b, n) for n in names])))

    def encrypted(etype, seed):
        return seq(ctx(0, integer(etype)), ctx(1, integer(3)), ctx(2, der(0x04, fill(64, seed))))

    def kdc_rep(msgType, etype, *sname):
        ticket = der(0x61, seq(ctx(0, integer(5)), ctx(1, der(0x1b, b'GAPS.EXAMPLE')), ctx(2, principal(2, *sname)),
                                ctx(3, encrypted(18, 1))))
        return der(0x60 | msgType, seq(ctx(0, integer(5)), ctx(1, integer(msgType)), ctx(3, der(0x1b, b'GAPS.EXAMPLE')),
                                        ctx(4, principal(1, b'gapuser')), ctx(5, ticket), ctx(6, encrypted(etype, 2))))

    asReq = der(0x6a, seq(ctx(1, integer(5)), ctx(2, integer(10)), ctx(4, seq(
        ctx(0, der(0x03, b'\x00\x40\x81\x00\x10')), ctx(1, principal(1, b'gapuser')), ctx(2, der(0x1b, b'GAPS.EXAMPLE')),
        ctx(3, principal(2, b'krbtgt', b'GAPS.EXAMPLE')), ctx(5, der(0x18, b'20370913024805Z')),
        ctx(7, der(0x02, b'\x23\x45\x67\x89')), ctx(8, seq(integer(23)))))))
    replies = b''.join(struct.pack('>I', len(m)) + m for m in [
        kdc_rep(11, 23, b'krbtgt', b'GAPS.EXAMPLE'), kdc_rep(13, 18, b'ldap', b'dc1.gaps.example', b'gaps.example')])
    out += _tcp_session('10.9.214.1', '10.9.214.2', 50720, 88, TS_START + 40, [
        ('c', struct.pack('>I', len(asReq)) + asReq),
        ('s', replies),
    ])

    # 6: MySQL
    greeting = (b'\x0a8.0.36\x00' + struct.pack('<I', 42) + b'abcdefgh\x00' + struct.pack('<HBHH', 0xffff, 0xff, 2, 0xdfff) +
                b'\x15' + bytes(10) + b'ijklmnopqrst\x00' + b'caching_sha2_password\x00')

    def lenenc(s):
        return bytes([len(s)]) + s
    attrs = b''.join(lenenc(k) + lenenc(v) for k, v in [
        (b'_client_name', b'libmysql'), (b'_client_version', b'8.0.36'), (b'_os', b'Linux'), (b'_platform', b'x86_64'),
        (b'_pid', b'12345'), (b'program_name', b'mysql'), (b'os_user', b'gapuser'), (b'padding', b'x' * 60)])
    login = (struct.pack('<IIB', 0x01bfa605, 0x40000000, 0xff) + bytes(23) + b'LongLogin\x00' + b'\x20' + fill(32, 3) +
             b'caching_sha2_password\x00' + lenenc(attrs))
    assert 256 <= len(login) < 512
    out += _tcp_session('10.9.215.1', '10.9.215.2', 50730, 3306, TS_START + 50, [
        ('s', struct.pack('<I', len(greeting))[:3] + b'\x00' + greeting),
        ('c', struct.pack('<I', len(login))[:3] + b'\x01' + login),
        ('s', b'\x07\x00\x00\x02\x00\x00\x00\x02\x00\x00\x00'),
    ])

    # 7: DTLS after STUN
    name = b'dtls-gaps.example'
    exts = (ext(0x0000, struct.pack('>HBH', len(name) + 3, 0, len(name)) + name) + ext(0x000a, struct.pack('>HH', 2, 0x001d)) +
            ext(0x000d, struct.pack('>HHH', 4, 0x0403, 0x0804)) + ext(0x000e, struct.pack('>HH', 2, 1) + b'\x00'))
    body = (b'\xfe\xfd' + fill(32, 8) + b'\x00\x00' + struct.pack('>HHH', 4, 0xc02b, 0xc02f) + b'\x01\x00' +
            struct.pack('>H', len(exts)) + exts)
    size = struct.pack('>I', len(body))[1:]
    hello = b'\x01' + size + b'\x00\x00' + b'\x00\x00\x00' + size + body
    dtls = b'\x16\xfe\xff' + bytes(8) + struct.pack('>H', len(hello)) + hello
    tid = fill(12, 6)
    out += _records([
        udp('10.9.216.1', '10.9.216.2', 50740, 50741, _stun(0x0001, tid, [_stun_attr(0x0006, b'gaps:user')])),
        udp('10.9.216.2', '10.9.216.1', 50741, 50740,
            _stun(0x0101, tid, [_stun_attr(0x0020, _stun_address('10.9.216.1', 50740, xor=True))]), False),
        udp('10.9.216.1', '10.9.216.2', 50740, 50741, dtls),
    ], TS_START + 60)

    # 8: SSH
    def nl(b):
        return struct.pack('>I', len(b)) + b

    def ssh_record(code, payload):
        padlen = 4 + (8 - (6 + len(payload) + 4) % 8) % 8
        body = bytes([padlen, code]) + payload + b'\0' * padlen
        return struct.pack('>I', len(body)) + body

    kexinit = ssh_record(20, fill(16, 1) + nl(b'curve25519-sha256') + nl(b'ssh-ed25519') + nl(b'aes128-ctr') * 2 +
                         nl(b'hmac-sha2-256') * 2 + nl(b'none') * 2 + nl(b'') * 2 + bytes(5))
    hostkey = nl(b'ssh-ed25519') + nl(fill(32, 7))
    newkeys = ssh_record(21, b'')
    out += _tcp_session('10.9.217.1', '10.9.217.2', 50750, 22, TS_START + 70, [
        ('c', b'SSH-2.0-OpenSSH_10.0\r\n'),
        ('s', b'Authorized use only\r\nAll logins are recorded\r\nSSH-2.0-OpenSSH_9.9\r\n'),
        ('c', kexinit),
        ('s', kexinit),
        ('c', ssh_record(30, nl(fill(32, 2)))),
        ('s', ssh_record(31, nl(hostkey) + nl(fill(32, 3)) + nl(nl(b'ssh-ed25519') + nl(fill(64, 4)))) + newkeys),
        ('c', newkeys),
        ('c', fill(64, 10)),     # service request
        ('s', fill(64, 11)),     # service accept
        ('c', fill(96, 12)),     # "none"
        ('s', fill(80, 13)),     # failure
        ('c', fill(144, 14)),    # a password
        ('s', fill(80, 15)),     # failure
        ('c', fill(144, 16)),    # another
        ('s', fill(48, 17)),     # success
    ])

    # 9: SMTP BDAT
    message = (b'From: <bdat@gaps.example>\r\nTo: <rcpt@gaps.example>\r\nSubject: Three chunks\r\nMIME-Version: 1.0\r\n'
               b'Content-Type: multipart/mixed; boundary="gapsboundary"\r\n\r\n'
               b'--gapsboundary\r\nContent-Type: text/html\r\nContent-Transfer-Encoding: quoted-printable\r\n\r\n'
               b'<a href=3D"http://qp.gaps.example/a?b=3D1&amp;c=\r\n=3D2">see</a>\r\n'
               b'--gapsboundary\r\nContent-Type: text/plain; charset=us-ascii\r\n'
               b'Content-Disposition: attachment; filename="gaps.txt"\r\nContent-Transfer-Encoding: base64\r\n\r\n' +
               base64.encodebytes(b'Please read https://base64.gaps.example/path/to/a/page.\nThanks\n').replace(b'\n', b'\r\n') +
               b'--gapsboundary--\r\n')
    cut1 = message.index(b'chunks')
    cut2 = message.index(b'base64\r\n\r\n') + 30
    chunks = [message[:cut1], message[cut1:cut2], message[cut2:]]
    segments = [('s', b'220 mail.gaps.example ESMTP\r\n'), ('c', b'EHLO client.gaps.example\r\n'),
                ('s', b'250-mail.gaps.example\r\n250 CHUNKING\r\n'),
                ('c', b'MAIL FROM:<bdat@gaps.example>\r\n'), ('s', b'250 Ok\r\n'),
                ('c', b'RCPT TO:<rcpt@gaps.example>\r\n'), ('s', b'250 Ok\r\n')]
    for i, chunk in enumerate(chunks):
        segments += [('c', b'BDAT %d%s\r\n' % (len(chunk), b' LAST' if i == 2 else b'') + chunk), ('s', b'250 Ok\r\n')]
    segments += [('c', b'QUIT\r\n'), ('s', b'221 Bye\r\n')]
    out += _tcp_session('10.9.218.1', '10.9.218.2', 50760, 25, TS_START + 80, segments)

    # 10: AD CS
    ndr = uuid.UUID('8a885d04-1ceb-11c9-9fe8-08002b104860').bytes_le + struct.pack('<I', 2)
    interfaces = ['91ae6020-9e3c-11cf-8d7c-00aa00c091be', 'd99e6e70-fc88-11d0-b498-00a0c90312f3',
                  'd99e6e71-fc88-11d0-b498-00a0c90312f3']

    def rpc(ptype, callId, body):
        return struct.pack('<BBBB4sHHI', 5, 0, ptype, 0x03, b'\x10\x00\x00\x00', 16 + len(body), 0, callId) + body

    bind = rpc(11, 1, struct.pack('<HHIB3x', 4280, 4280, 0, len(interfaces)) + b''.join(
        struct.pack('<HBx', i, 1) + uuid.UUID(u).bytes_le + bytes(4) + ndr for i, u in enumerate(interfaces)))
    bindAck = rpc(12, 1, struct.pack('<HHI', 4280, 4280, 0x4321) + struct.pack('<H', 6) + b'49670\x00' +
                  struct.pack('<B3x', len(interfaces)) + (struct.pack('<HH', 0, 0) + ndr) * len(interfaces))
    segments = [('c', bind), ('s', bindAck)]
    for i, opnum in enumerate([0, 3, 3]):
        segments += [('c', rpc(0, i + 2, struct.pack('<IHH', 16, i, opnum) + bytes(16))),
                     ('s', rpc(2, i + 2, struct.pack('<IHBx', 4, i, 0) + bytes(4)))]
    out += _tcp_session('10.9.219.1', '10.9.219.2', 50770, 49670, TS_START + 90, segments)

    # 11: SMB1
    def smb1(cmd, mid, body, reply=False, status=0, flags2=0xc803):
        return _nbss(b'\xffSMB' + struct.pack('<BIBHH8sHHHHH', cmd, status, 0x98 if reply else 0x18, flags2, 0, bytes(8), 0,
                                              1, 1, 100, mid) + body)

    def words(w, data):
        return bytes([len(w) // 2]) + w + struct.pack('<H', len(data)) + data

    def u16(name):
        return (name + '\0').encode('utf-16-le')

    ok = words(b'', b'')
    createWords = struct.pack('<BBHBHIIIQIIIIIB', 0xff, 0, 0, 0, len(u16('onclose1.txt')), 0, 0, 0x00010000, 0, 0x80, 7, 1, 0x1000, 2, 0)
    createReply = (struct.pack('<BBHBHI', 0xff, 0, 0, 0, 0x4001, 1) + bytes(32) + struct.pack('<IQQHHB', 0x80, 0, 0, 0, 7, 0))
    segments = []
    for mid, (cmd, body, replyBody, status) in enumerate([
            (0x72, words(b'', b'\x02NT LM 0.12\x00'), words(struct.pack('<H', 0), b''), 0),
            (0x06, words(b'\x00\x00', b'\x04' + u16('gone1.txt')), ok, 0),
            (0x06, words(b'\x00\x00', b'\x04' + u16('kept1.txt')), ok, 0xc0000022),
            (0x07, words(b'\x00\x00', b'\x04' + u16('old1.txt') + b'\x04\x00' + u16('new1.txt')), ok, 0),
            (0xa5, words(struct.pack('<HHI', 0, 0x103, 0), b'\x04' + u16('source1.txt') + b'\x04\x00' + u16('hard1.txt')), ok, 0),
            (0xa2, words(createWords, b'\x00' + u16('onclose1.txt')), words(createReply, b''), 0)], 1):
        segments += [('c', smb1(cmd, mid, body)), ('s', smb1(cmd, mid, replyBody, True, status))]
    # Without the Unicode flag a name isn't padded
    asciiWords = createWords[:5] + struct.pack('<H', 10) + createWords[7:]
    segments += [('c', smb1(0xa2, 7, words(asciiWords, b'ascii1.txt\x00'), flags2=0x4803)),
                 ('s', smb1(0xa2, 7, words(createReply, b''), True, flags2=0x4803))]
    out += _tcp_session('10.9.220.1', '10.9.220.2', 50780, 445, TS_START + 100, segments)

    # 12: SMB2
    def smb2(cmd, mid, body, reply=False, status=0, nextCommand=0, related=False):
        flags = (1 if reply else 0) | (4 if related else 0)
        return (b'\xfeSMB' + struct.pack('<HHIHHII', 64, 1, status, cmd, 1, flags, nextCommand) +
                struct.pack('<QIIQ', mid, 0, 1, 0x1000) + bytes(16) + body)

    def set_info(infoClass, info, fileId):
        return struct.pack('<HBBIHHI', 33, 1, infoClass, len(info), 96, 0, 0) + fileId + info

    def create_reply(fileId):
        return struct.pack('<HBBI', 89, 0, 0, 1) + bytes(48) + struct.pack('<II', 0x80, 0) + fileId + bytes(8)

    errorBody = struct.pack('<HBBIB', 9, 0, 0, 0, 0)
    setReply = struct.pack('<H', 2)
    fid = [struct.pack('<QQ', 0x10 + i, 0x9000 + i) for i in range(3)]
    newName = 'new2.txt'.encode('utf-16-le')
    renameInfo = struct.pack('<IIQI', 0, 0, 0, len(newName)) + newName + bytes(4)
    _, body = _smb2_create('compound2.txt', False)
    compound = (smb2(5, 5, body, nextCommand=64 + len(body)) + smb2(17, 6, set_info(13, b'\x01', b'\xff' * 16), related=True))
    compoundReply = (smb2(5, 5, create_reply(fid[1]), True, nextCommand=64 + 88) +
                     smb2(17, 6, setReply, True, related=True))
    out += _tcp_session('10.9.221.1', '10.9.221.2', 50781, 445, TS_START + 110, [
        ('c', _nbss(smb2(0, 1, struct.pack('<HHHHI', 36, 1, 1, 0, 0) + bytes(24) + struct.pack('<HH', 0x0302, 0)))),
        ('s', _nbss(smb2(0, 1, struct.pack('<HHHH', 65, 1, 0x0302, 0) + bytes(56), True))),
        ('c', _nbss(smb2(5, 2, _smb2_create('old2.txt', True)[1]))),
        ('s', _nbss(smb2(5, 2, create_reply(fid[0]), True))),
        ('c', _nbss(smb2(17, 3, set_info(10, renameInfo, fid[0])))),
        ('s', _nbss(smb2(17, 3, setReply, True))),
        ('c', _nbss(smb2(17, 4, set_info(13, b'\x01', fid[0])))),
        ('s', _nbss(smb2(17, 4, setReply, True))),
        ('c', _nbss(compound)),
        ('s', _nbss(compoundReply)),
        ('c', _nbss(smb2(5, 7, _smb2_create('kept2.txt', True)[1]))),
        ('s', _nbss(smb2(5, 7, create_reply(fid[2]), True))),
        ('c', _nbss(smb2(17, 8, set_info(13, b'\x01', fid[2])))),
        ('s', _nbss(smb2(17, 8, errorBody, True, 0xc0000121))),
    ])

    # 13: POP3
    out += _tcp_session('10.9.222.1', '10.9.222.2', 50790, 110, TS_START + 120, [
        ('s', b'+OK POP3 ready\r\n'),
        ('c', b'USER gapuser\r\n'), ('s', b'+OK\r\n'),
        ('c', b'PASS secret\r\n'), ('s', b'+OK Logged in\r\n'),
        ('c', b'RETR 1\r\n'),
        ('s', b'+OK 210 octets\r\nFrom: <sender@gaps.example>\r\nTo: <gapuser@gaps.example>\r\n'
              b'Subject: Mail over POP3\r\nMessage-ID: <pop3-1@gaps.example>\r\n\r\n'
              b'Look at (http://pop3.gaps.example/page).\r\n..a dot\r\n.\r\n'),
        ('c', b'QUIT\r\n'), ('s', b'+OK Bye\r\n'),
    ])

    # 14: HTTP. Compressed once and kept, zlib versions compress differently
    html = b'<html><body>Hello decoded gzip body body body body</body></html>\n'
    csv = b'col1,col2\n' + b'aaaa,bbbb\n' * 20
    gz = bytes.fromhex('1f8b0800000000000213b3c928c9cdb1b349ca4fa9b4f348cdc9c95748494dce4f494d5148afca2c500089a31136fa60c536'
                       'fa609d5c0074208f1a41000000')
    deflate = bytes.fromhex('78da4bcecf31d449cecf31e24a04029d242018e22c002dd7443e')
    assert zlib.decompress(gz, 31) == html and zlib.decompress(deflate) == csv

    zeros = bytes.fromhex('1f8b08000000000002ffedc13101000000c2a0f54f6d067fa000000000000000000000000000000000000000000000000000'
                          '0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000'
                          '0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000'
                          '0000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000'
                          '00000000000000000000000000000000000080d7007b58e05c400d0300')
    assert zlib.decompress(zeros, 31) == bytes(200000)

    def request(path):
        return b'GET ' + path + b' HTTP/1.1\r\nHost: http.gaps.example\r\n\r\n'

    def response(encoding, body, extra=b'', chunked=False):
        head = b'HTTP/1.1 200 OK\r\nContent-Encoding: ' + encoding + b'\r\n' + extra
        if chunked:
            half = len(body) // 2
            return (head + b'Transfer-Encoding: chunked\r\n\r\n' + b'%x\r\n' % half + body[:half] + b'\r\n' +
                    b'%x\r\n' % (len(body) - half) + body[half:] + b'\r\n0\r\n\r\n')
        return head + b'Content-Length: %d\r\n\r\n' % len(body) + body

    upload = (b'--httpgaps\r\nContent-Disposition: form-data; name="f"; filename="upload.bin"\r\n'
              b'Content-Type: application/octet-stream\r\n\r\nuploaded\r\n--httpgaps--\r\n')
    out += _tcp_session('10.9.223.1', '10.9.223.2', 50800, 80, TS_START + 130, [
        ('c', request(b'/gzip')), ('s', response(b'gzip', gz, chunked=True)),
        ('c', request(b'/zlib')),
        ('s', response(b'deflate', deflate, b'Content-Disposition: attachment; filename="report.csv"\r\n')),
        ('c', request(b'/raw')),
        ('s', response(b'deflate', deflate[2:-4],
                       b"Content-Disposition: attachment; filename=\"naive.txt\"; filename*=UTF-8''na%C3%AFve.txt\r\n")),
        ('c', request(b'/cut')), ('s', response(b'gzip', gz[:-12])),
        ('c', b'POST /upload HTTP/1.1\r\nHost: http.gaps.example\r\nContent-Type: multipart/form-data; boundary=httpgaps\r\n'
              b'Content-Length: %d\r\n\r\n' % len(upload) + upload),
        ('s', b'HTTP/1.1 204 No Content\r\n\r\n'),
        ('c', request(b'/zeros')), ('s', response(b'gzip', zeros)),
    ])

    # 15: HTTP/2
    def hdr(name, value):
        return b'\x00' + bytes([len(name)]) + name + bytes([len(value)]) + value

    def frame(ftype, flags, streamid, body=b''):
        return struct.pack('>BHBBI', len(body) >> 16, len(body) & 0xffff, ftype, flags, streamid) + body

    out += _tcp_session('10.9.224.1', '10.9.224.2', 50810, 80, TS_START + 140, [
        ('c', b'PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n' + frame(4, 0, 0)),
        ('s', frame(4, 0, 0)),
        ('c', frame(4, 1, 0) + frame(1, 5, 1, hdr(b':method', b'GET') + hdr(b':scheme', b'http') +
                                     hdr(b':authority', b'h2.gaps.example') + hdr(b':path', b'/page'))),
        ('s', frame(4, 1, 0) + frame(1, 4, 1, hdr(b':status', b'200') + hdr(b'content-encoding', b'gzip') +
                                     hdr(b'content-disposition', b'inline; filename=h2.html')) +
              frame(0, 0, 1, gz[:20]) + frame(0, 1, 1, gz[20:])),
    ])

    # 16: IPv4 total length 0
    query = udp('10.9.225.1', '10.9.225.2', 50820, 53, _dns_query(0x7a01, 'tso.gaps.example'))
    ip = query[14:16] + b'\x00\x00' + query[18:24] + b'\x00\x00' + query[26:34]
    ip = ip[:10] + struct.pack('>H', _csum(ip)) + ip[12:]
    out += _records([query[:14] + ip + query[34:]], TS_START + 150)

    # 17: SMTP BDAT and STARTTLS
    out += _tcp_session('10.9.226.1', '10.9.226.2', 50830, 25, TS_START + 160, [
        ('c', b'EHLO x\r\n'), ('c', b'BDAT 3 LAST\r\n'), ('s', b'STARTTLS\r\n'), ('c', b'220'), ('c', b'QUIT\r\n'),
    ])

    # 18: POP3 with a bare CR
    out += _tcp_session('10.9.226.3', '10.9.226.4', 50831, 110, TS_START + 170, [
        ('s', b'+OK POP3 ready\r\n'),
        ('c', b'USER gapuser\r\n'), ('s', b'+OK\r\n'),
        ('c', b'RETR 1\r\n'),
        ('s', b'+OK\r\nFrom: <sender@gaps.example>\r\nSubject: Bare CR\r\n\r\n'
              b'one\r.\rMAIL FROM:<injected@gaps.example>\r\r\n'
              b'.\x00two\r\nMAIL FROM:<injected@gaps.example>\r\nTo: <injected@gaps.example>\r\n'
              b'http://barecr.gaps.example/\r\n.\r\n'),
        ('c', b'QUIT\r\n'), ('s', b'+OK Bye\r\n'),
    ])

    # 19: SSH that never gets in
    out += _tcp_session('10.9.226.5', '10.9.226.6', 50832, 22, TS_START + 180, [
        ('c', b'SSH-2.0-OpenSSH_10.0\r\n'),
        ('s', b'SSH-2.0-OpenSSH_9.9\r\n'),
        ('c', kexinit),
        ('s', kexinit),
        ('c', ssh_record(30, nl(fill(32, 2)))),
        ('s', ssh_record(31, nl(hostkey) + nl(fill(32, 3)) + nl(nl(b'ssh-ed25519') + nl(fill(64, 4)))) + newkeys),
        ('c', newkeys),
        ('c', fill(64, 20)), ('s', fill(64, 21)),
        ('c', fill(96, 22)), ('s', fill(80, 23)),
        ('c', fill(144, 24)), ('s', fill(80, 25)),
        ('c', fill(144, 26)), ('s', fill(80, 27)),
    ])

    # 20: SMTP refused BDAT
    message = b'From: <refused@gaps.example>\r\nSubject: After refused\r\n\r\nHello\r\n'
    out += _tcp_session('10.9.226.7', '10.9.226.8', 50833, 25, TS_START + 190, [
        ('s', b'220 mail.gaps.example ESMTP\r\n'),
        ('c', b'EHLO client.gaps.example\r\n'), ('s', b'250-mail.gaps.example\r\n250 CHUNKING\r\n'),
        ('c', b'BDAT 2\r\n\r\n'), ('s', b'503 No MAIL\r\n'),
        ('c', b'MAIL FROM:<refused@gaps.example>\r\n'), ('s', b'250 Ok\r\n'),
        ('c', b'RCPT TO:<rcpt@gaps.example>\r\n'), ('s', b'250 Ok\r\n'),
        ('c', b'BDAT %d LAST\r\n' % len(message) + message), ('s', b'250 Ok\r\n'),
        ('c', b'QUIT\r\n'), ('s', b'221 Bye\r\n'),
    ])

    # 21 - 22: TLS server messages split over records
    certs = [_CERT_SAN_THEN_CERTSIGN, _CERT_SAN_THEN_CERTSIGN.replace(b'\x11\x22\x33\x44', b'\x55\x66\x77\x88', 1)]

    def u24(n):
        return struct.pack('>I', n)[1:]

    chain = b''.join(u24(len(cert)) + cert for cert in certs)
    hello = server_hello(b'\xc0\x2f', b'', ext(0xff01, b'\x00'))
    flight = (hello + handshake(11, u24(len(chain)) + chain) +
              handshake(12, b'\x03\x00\x1d\x20' + fill(32, 7) + b'\x04\x01\x01\x00' + fill(256, 8)) + handshake(14, b''))
    cuts = [0, len(hello) + 2, len(hello) + 3, len(hello) + 200, len(hello) + 700, len(hello) + 4 + 3 + len(chain) + 6, len(flight)]
    records = [record(0x16, flight[a:b]) for a, b in zip(cuts, cuts[1:])]
    out += _tcp_session('10.9.228.1', '10.9.228.2', 50840, 443, TS_START + 210, [
        ('c', record(0x16, client_hello('split.gaps.example'), b'\x03\x01')),
        ('s', records[0]),
        ('s', records[1] + records[2][:50]),
        ('s', records[2][50:] + records[3] + records[4]),
        ('s', records[5]),
        ('c', record(0x16, handshake(16, b'\x20' + fill(32, 2))) + ccs + record(0x16, fill(40, 3))),
        ('s', ccs + record(0x16, fill(40, 5))),
    ])
    out += _tcp_session('10.9.228.3', '10.9.228.4', 50841, 443, TS_START + 220, [
        ('c', record(0x16, client_hello('cut.gaps.example'), b'\x03\x01')),
        ('s', b''.join(records[0:4])),
    ])

    # 23: DHCP
    def labels(name):
        return b''.join(bytes([len(label)]) + label for label in name.split(b'.'))

    def fqdn(flags, name):
        return _bootp(1, 0x81000000, '02aa00021201',
                      _dhcp_option(53, b'\x03') + _dhcp_option(81, bytes([flags, 0, 0]) + name) + b'\xff', ciaddr='10.9.229.1')

    out += _records([udp('10.9.229.1', '10.9.229.2', 68, 67, fqdn(flags, name)) for flags, name in [
        (0x05, labels(b'Wire81.gaps.example') + b'\0'), (0x04, labels(b'partial81')), (0x01, b'ascii81.gaps.example'),
        (0x04, b'\x05bad81\x3fxx'), (0x04, b'\x05bad82\xc0\x0c')]], TS_START + 230)

    # 24 - 26: DNS
    def dns(txid, flags, qname, qtype, qclass, *answers):
        return (struct.pack('>HHHHHH', txid, flags, 1, len(answers), 0, 0) + labels(qname) + b'\0' +
                struct.pack('>HH', qtype, qclass) + b''.join(answers))

    def chaos(rtype, rdata):
        return b'\xc0\x0c' + struct.pack('>HHIH', rtype, 3, 0, len(rdata)) + rdata

    query = dns(0x2401, 0x0100, b'formerr.gaps.example', 1, 1)
    formerr = struct.pack('>HHHHHH', 0x2401, 0x8181, 0, 0, 0, 0)
    out += _records([
        udp('10.9.230.1', '10.9.230.2', 50842, 53, query),
        udp('10.9.230.2', '10.9.230.1', 53, 50842, formerr, False),
        udp('10.9.230.1', '10.9.230.2', 50843, 53, dns(0x2402, 0x0100, b'version.bind', 16, 3)),
        udp('10.9.230.2', '10.9.230.1', 53, 50843,
            dns(0x2402, 0x8580, b'version.bind', 16, 3, chaos(16, b'\x079.18.24'), chaos(2, b'\xc0\x0c'), chaos(1, b'\xc0\x0c\x01\x02')), False),
    ], TS_START + 240)
    out += _tcp_session('10.9.230.1', '10.9.230.2', 50844, 53, TS_START + 250, [
        ('c', struct.pack('>H', len(query)) + query),
        ('s', struct.pack('>H', len(formerr)) + formerr),
    ])

    # 27 - 29: POP3
    out += _tcp_session('10.9.231.1', '10.9.231.2', 50845, 110, TS_START + 260, [
        ('s', b'+OK Mail server ready\r\n'), ('c', b'USER gapuser\r\n'), ('s', b'+OK\r\n'), ('c', b'QUIT\r\n'), ('s', b'+OK\r\n')])
    out += _tcp_session('10.9.231.1', '10.9.231.2', 50846, 110, TS_START + 270, [
        ('s', b'+OK\r\n'), ('c', b'USER gapuser2\r\n'), ('s', b'+OK\r\n'), ('c', b'QUIT\r\n'), ('s', b'+OK\r\n')])
    out += _tcp_session('10.9.231.1', '10.9.231.2', 50847, 50848, TS_START + 280, [
        ('s', b'+OK Mail server ready\r\n'), ('c', b'USER gapuser\r\n'), ('s', b'+OK\r\n')])

    # 30: WebSocket
    def deflated(text):
        c = zlib.compressobj(9, zlib.DEFLATED, -15)
        return (c.compress(text) + c.flush(zlib.Z_SYNC_FLUSH))[:-4]

    def frame(b0, payload):
        return bytes([b0, len(payload)]) + payload

    one, two = deflated(b'compressed text one'), deflated(b'compressed text two')
    out += _tcp_session('10.9.232.1', '10.9.232.2', 50849, 80, TS_START + 290, [
        ('c', b'GET /gaps HTTP/1.1\r\nHost: ws.gaps.example\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n'
              b'Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n'
              b'Sec-WebSocket-Extensions: permessage-deflate\r\n\r\n'),
        ('s', b'HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n'
              b'Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=\r\nSec-WebSocket-Extensions: permessage-deflate\r\n\r\n'),
        ('s', frame(0xc1, one) + frame(0x41, two[:9]) + frame(0x89, b'ping') + frame(0x80, two[9:]) + frame(0x81, b'plain text')),
    ])
    return out


def sec_pki_bodies():
    # The DER bodies PKI sends over plain HTTP, for http.bodymagic. A session for each, 10.9.233.1 -> 10.9.233.2:80
    #   50860 a v3 certificate and 50861 a v1 one. Expect application/pkix-cert
    #   50862 a v2 CRL, 50863 a v1 one and 50864 the v2 one cut 150 bytes into its body by a segment.
    #         Expect application/pkix-crl
    #   50865 an OCSP request and its response, 50866 one answered with tryLater. Expect
    #         application/ocsp-request and application/ocsp-response
    #   50867 a certificate request and 50868 text that starts with 0, the same byte as a DER
    #         SEQUENCE. Expect no http.bodymagic
    # The certificates, v2 CRL and OCSP messages were made with openssl and an EC P-256 key
    TS_START = 1700110000.0
    CLI_MAC = bytes.fromhex('02aa00023301')
    SRV_MAC = bytes.fromhex('02aa00023302')
    CLI, SRV = '10.9.233.1', '10.9.233.2'

    certV3 = bytes.fromhex(
        '308201563081fca003020102020900c32d2891b02bdf98300a06082a8648ce3d04030230183116301406035504030c0d504b'
        '4920426f64696573204341301e170d3236313233303137323733395a170d3336313232373137323733395a30183116301406'
        '035504030c0d504b4920426f646965732043413059301306072a8648ce3d020106082a8648ce3d030107034200049cf00dc0'
        'a7f040db552a2cf64ba78da57ba267e1ba7827330a41a411edb58c9be8820c4dd73b4961796c359cf93f72b8ccc725d4eeb4'
        '55b4bfb27ecc1ce13eaba32f302d300c0603551d13040530030101ff301d0603551d0e041604149e22479ee9750850591404'
        '4c9af7c2f4b60befe9300a06082a8648ce3d0403020349003046022100d90ae30e7bfb7f07848dd6a7b4594767526a6bdfbd'
        'c15c9acd413136cef5d332022100d17ee8919826bd127bfa4753f557a532daaab4b12c9f7a8f85a9f1b0f30348be')
    certV1 = bytes.fromhex(
        '308201193081c102021234300906072a8648ce3d040130183116301406035504030c0d504b4920426f64696573204341301e'
        '170d3236313233303137323733395a170d3336313232373137323733395a301b3119301706035504030c106c6561662e706b'
        '692e6578616d706c653059301306072a8648ce3d020106082a8648ce3d03010703420004552336fb9863d4daa683d480eeba'
        'c129deadeb1b5173c79d59bdcea8772c3192e1a712d0d9dfecb96be11dc11ce3db2c7911333070e4f58f2773199ee73c0d66'
        '300906072a8648ce3d0401034800304502205b79885b211d7989c55133bb610bbf1b6a0ac36830d8fbe8f3046db243b98865'
        '022100ef41f80c578c24f11825716b28153b14b08527ba3db33a933492554cdf18442a')
    crlV2 = bytes.fromhex(
        '3081d13078020101300a06082a8648ce3d04030230183116301406035504030c0d504b4920426f64696573204341170d3236'
        '313233303137323733395a170d3237303132393137323733395aa02f302d301f0603551d230418301680149e22479ee97508'
        '505914044c9af7c2f4b60befe9300a0603551d140403020101300a06082a8648ce3d0403020349003046022100a74fca9f7b'
        '90fbb9ccf44387f2473d91613dee6a5224d04c20e44cddac0908dc022100fb833429557ad2a8a585f02c07ae358204c08330'
        '8e97614f972811c64a4dff67')
    ocspReq = bytes.fromhex(
        '30433041303f303d303b300906052b0e03021a0500041480e252535ace7517639ea70891a757f9a7de1f7404149e22479ee9'
        '7508505914044c9af7c2f4b60befe902021234')
    ocspRes = bytes.fromhex(
        '308201050a0100a081ff3081fc06092b06010505073001010481ee3081eb308194a11a30183116301406035504030c0d504b'
        '4920426f64696573204341180f32303236313233303137323733395a30653063303b300906052b0e03021a0500041480e252'
        '535ace7517639ea70891a757f9a7de1f7404149e22479ee97508505914044c9af7c2f4b60befe9020212348000180f323032'
        '36313233303137323733395aa011180f32303237303130363137323733395a300906072a8648ce3d04010347003044022021'
        'e0d1363e48d7e4f6e2fab4b64871bc8dd302c9012235953acc6cc73687db9002202b6f579e711fcc89afb243c3bd5d6a7d52'
        'abe003f3b8af0b4fb71a05fc6db68e')
    csr = bytes.fromhex(
        '3081d6307d020100301b3119301706035504030c106c6561662e706b692e6578616d706c653059301306072a8648ce3d0201'
        '06082a8648ce3d03010703420004552336fb9863d4daa683d480eebac129deadeb1b5173c79d59bdcea8772c3192e1a712d0'
        'd9dfecb96be11dc11ce3db2c7911333070e4f58f2773199ee73c0d66a000300a06082a8648ce3d0403020349003046022100'
        '8882f8388c6781c504353f4e77ded19d269630108bce00225aeeb712771be981022100f9f9539e1337b35790bb01dce387fd'
        '49add3284e9c1baae3dc59376c584caa4e')

    # A v1 CRL has no version, take the 3 byte INTEGER out of the CertList and fix the lengths
    # around it. The signature no longer matches, nothing checks it
    assert crlV2[:2] == b'\x30\x81' and crlV2[3] == 0x30 and crlV2[4] < 0x80 and crlV2[5:8] == b'\x02\x01\x01'
    crlV1 = b'\x30\x81' + bytes([crlV2[2] - 3, 0x30, crlV2[4] - 3]) + crlV2[8:]

    def session(sport, path, ctype, body, post=None, cut=None):
        if post is None:
            req = b'GET %s HTTP/1.1\r\nHost: pki.example\r\n\r\n' % path
        else:
            req = b'POST %s HTTP/1.1\r\nHost: pki.example\r\nContent-Type: application/ocsp-request\r\nContent-Length: %d\r\n\r\n' % (path, len(post)) + post
        hdr = b'HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Length: %d\r\n\r\n' % (ctype, len(body))
        res = [hdr + body] if cut is None else [hdr + body[:cut], body[cut:]]
        c, s = 1000, 5000

        def cli(seq, ack, flags, payload=b''):
            return _tcp_frame(CLI, SRV, CLI_MAC, SRV_MAC, sport, 80, seq, ack, flags, payload)

        def srv(seq, ack, flags, payload=b''):
            return _tcp_frame(SRV, CLI, SRV_MAC, CLI_MAC, 80, sport, seq, ack, flags, payload)

        pkts = [cli(c, 0, 0x02), srv(s, c + 1, 0x12), cli(c + 1, s + 1, 0x10), cli(c + 1, s + 1, 0x18, req)]
        c += 1 + len(req)
        s += 1
        for r in res:
            pkts.append(srv(s, c, 0x18, r))
            s += len(r)
        return pkts + [cli(c, s, 0x11), srv(s, c + 1, 0x11), cli(c + 1, s + 1, 0x10)]

    pkts = []
    pkts += session(50860, b'/v3.cer', b'application/pkix-cert', certV3)
    pkts += session(50861, b'/v1.cer', b'application/pkix-cert', certV1)
    pkts += session(50862, b'/v2.crl', b'application/pkix-crl', crlV2)
    pkts += session(50863, b'/v1.crl', b'application/pkix-crl', crlV1)
    pkts += session(50864, b'/cut.crl', b'application/pkix-crl', crlV2, cut=150)
    pkts += session(50865, b'/ocsp', b'application/ocsp-response', ocspRes, post=ocspReq)
    pkts += session(50866, b'/trylater', b'application/ocsp-response', bytes.fromhex('30030a0103'), post=ocspReq)
    pkts += session(50867, b'/leaf.csr', b'application/pkcs10', csr)
    pkts += session(50868, b'/zero.txt', b'text/plain', b'0, 1, 2 and 3 are not DER\n')
    return _records_step(pkts, TS_START, 0.01)


def sec_number_limits():
    # Append numbers too big for where they are kept (Ethernet linktype, 10.9.234.x):
    #   1. 10.9.234.1:50870 -> 10.9.234.2:25 SMTP BDAT with a size of 2^32 + 10, which is 10 in
    #      32 bits. Expect the smtp:bad-bdat tag and no email.subject
    #   2. 10.9.234.3:40126 -> 10.9.234.4:123 NTP with a precision of 2^-128 seconds, the reply
    #      has 2^-64. Expect ntp.precision 0
    CLI_MAC = bytes.fromhex('02aa00023401')
    SRV_MAC = bytes.fromhex('02aa00023402')
    smtp = _tcp_session('10.9.234.1', '10.9.234.2', 50870, 25, 1766500000.0, [
        ('s', b'220 mail.example ESMTP\r\n'), ('c', b'EHLO client.example\r\n'), ('s', b'250 CHUNKING\r\n'),
        ('c', b'MAIL FROM:<big@example.com>\r\n'), ('s', b'250 Ok\r\n'),
        ('c', b'RCPT TO:<rcpt@example.com>\r\n'), ('s', b'250 Ok\r\n'),
        ('c', b'BDAT %d LAST\r\nSubject: wrapped\r\n\r\nbody\r\n' % (2**32 + 10)), ('s', b'552 Too big\r\n'),
        ('c', b'QUIT\r\n'), ('s', b'221 Bye\r\n'),
    ])
    ntp = _records([
        _udp4('10.9.234.3', '10.9.234.4', CLI_MAC, SRV_MAC, 40126, 123, _ntp(0, 4, 3, precision=-128)),
        _udp4('10.9.234.4', '10.9.234.3', SRV_MAC, CLI_MAC, 123, 40126, _ntp(0, 4, 4, stratum=2, precision=-64)),
    ], 1766500010.0)
    return smtp + ntp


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
    out = legacy()
    tmax = _max_ts(legacy())
    for blob in [
        sec_icmpv6_haad(),
        sec_ikev2_sa_init(),
        sec_dns_https_empty_alpn(),
        sec_certs_keyusage(),
        sec_imap_crsplit(),
        sec_krb5_biglen(),
        sec_quic_zerotag(),
        sec_sctp_interleave(),
        sec_smb1_dialect0(),
        sec_smb1_malformed_delete(),
        sec_nbns_response(),
        sec_ssdp(),
        sec_ssh_kexinit_overrun(),
        sec_udp_zero_ulen(),
        sec_websocket_split(),
        sec_tls_ja3_edge(),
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
        1748736644.15,  # udp_tunnel_port_fallback, moved to gen_tunnel_synthetic.py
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
        1748737156.15,  # gre_undecodable, moved to gen_tunnel_synthetic.py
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
        sec_tls_hello_reassembly(small_records=True),
        sec_zeek_trace_fixes(),
        sec_dhcpv6_leases(),
        sec_malcolm_parser_fixes(),
        1748738462.2,  # tunnel_outer_sides, moved to gen_tunnel_synthetic.py
        sec_classifier_rejects(),
        sec_sslv2_resumed(),
        sec_parser_resync(),
        sec_rdp_mcs_client_core(),
        sec_esis(),
        sec_gquic_q046(),
        sec_misc_classifiers(),
        sec_dtls_alpn(),
        sec_stun_turn_ipv6(),
        sec_websocket_lengths(),
        sec_ikev1_auth_methods(),
        sec_krb5_error_names(),
        sec_http_proxy_split(),
        sec_http2_padded(),
        sec_smtp_charsets(),
        sec_dtls_server_hellos(),
        sec_ja4ts_rst(),
        sec_ja4h_edges(),
        sec_dhcp_ja4d_edges(),
        sec_ntp_ja4n_edges(),
        sec_krb5_rc4_ticket(),
        sec_tls_client_server_hello(),
        sec_claimed_ip(),
        sec_sctp_restart(),
        sec_ssh_kexinit_repeat(),
        sec_tls_hrr(),
        sec_ntp_odd(),
        sec_ntp_ms_sntp(),
        sec_ntp_v5(),
        sec_confirm_wrong_side(),
        sec_ids_gaps(),
        sec_pki_bodies(),
        sec_number_limits(),
    ]:
        if isinstance(blob, float):
            # A section moved to another pcap, keep the time it took so the sections after it don't move
            tmax = blob
            continue
        blob, tmax = _after(blob, tmax)
        out += blob
    with open(outpath, 'wb') as f:
        f.write(out)
    print('Created ' + outpath)


if __name__ == '__main__':
    main()
