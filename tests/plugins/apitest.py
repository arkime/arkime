import fnmatch
import functools
import os
import re
import sys

import arkime
import arkime_http
import arkime_packet
import arkime_session

# Test script for the python API, see tests/python.t
#
# tests/plugins/apitest.lua is the same script for the lua API and tests/lua.t
# expects the same results, so keep the two in step.
#
# Everything a callback sees is recorded as name=value strings in the test.api
# field of the session. The test reads these pcaps in one run:
#   script-api_synthetic.pcap        http inside a made up tunnel: packet callbacks, tcp
#                                    classifier, parser, http callbacks, gets, http client
#   smtp-starttls.pcap               buffered parser
#   python-packet-cb_synthetic.pcap  udp and port classifiers, also behind 0x88B5
#   sctp-www.pcap                    sctp classifiers
# and a few more only for the kinds of fields get can read, see TYPE_FIELDS

# Callbacks that raise are part of the test. Python prints their traceback to
# stderr, which is where the test reads the sessions from.
if "ARKIME_TEST_STDERR" not in os.environ:
    sys.stderr = open(os.devnull, "w")

apiPos = arkime.field_define("test.api", "kind:termfield;db:test.api")
intPos = arkime.field_define("test.apiint", "kind:integer;db:test.apiint")

url = "http://127.0.0.1:" + os.environ.get("ARKIME_TEST_HTTP_PORT", "1")
server = arkime_http.create_server(url, 2, 10)

# A server that is never used can be freed
arkime_http.free_server(arkime_http.create_server(url, 1, 1))

urlRegex = re.compile(rb"^/(.*)\.(gif)$")
protocolNames = {1: "icmp", 6: "tcp", 17: "udp", 58: "icmpv6", 132: "sctp"}


def fmt(value):
    if value is None:
        return "none"
    if value is True:
        return "true"
    if value is False:
        return "false"
    if isinstance(value, list):
        return ",".join(sorted(fmt(v) for v in value))
    if isinstance(value, float):
        return "%d" % value if value == int(value) else "%.2f" % value
    return str(value)


def record(session, name, value):
    arkime_session.add_string(session, apiPos, name + "=" + fmt(value))


def text(data):
    return bytes(data).decode("utf-8", "replace")


# The state of a session has to go away with the session, the test looks for this file
class Tracker:
    def __del__(self):
        name = os.environ.get("ARKIME_TEST_FREED_FILE")
        if name:
            with open(name, "a") as f:
                f.write("freed\n")


# Per session state shared by all the callbacks
def state(session):
    st = arkime_session.get_attr(session, "apitest")
    if st is None:
        st = {"tracker": Tracker()}
        arkime_session.set_attr(session, "apitest", st)
    return st


keptView = None

### Calls that have to be refused
class ApiTestError(Exception):
    pass


def nothing(*args):
    pass


def raises(fn, *args):
    try:
        fn(*args)
    except (TypeError, ValueError, RuntimeError):
        return True
    return False


# Every function with no arguments, with the wrong kind of argument and, for the
# ones that take a handle, with a handle that isn't one
usageChecks = [
    (arkime.register_tcp_classifier,),
    (arkime.register_tcp_classifier, "bad", 0, "not bytes", nothing),
    (arkime.register_tcp_classifier, "bad", 0, b"bad", 1),
    (arkime.register_udp_classifier,),
    (arkime.register_udp_classifier, "bad", 0, "not bytes", nothing),
    (arkime.register_udp_classifier, "bad", 0, b"bad", 1),
    (arkime.register_sctp_classifier,),
    (arkime.register_sctp_classifier, "bad", 0, "not bytes", nothing),
    (arkime.register_sctp_classifier, "bad", 0, b"bad", 1),
    (arkime.register_sctp_protocol_classifier,),
    (arkime.register_sctp_protocol_classifier, "bad", 0, 1),
    (arkime.register_port_classifier,),
    (arkime.register_port_classifier, "bad", 1, arkime.PORT_TCP_DST, 1),
    (arkime.register_save,),
    (arkime.register_save, 1),
    (arkime.register_pre_save,),
    (arkime.register_pre_save, 1),
    (arkime.register_http_cb,),
    (arkime.register_http_cb, 99, nothing),
    (arkime.register_http_cb, arkime.HTTP_URL, 1),
    (arkime.field_define,),
    (arkime.field_get,),
    (arkime.config,),
    (arkime_packet.get,),
    (arkime_packet.get, 0, "vlan"),
    (arkime_packet.set,),
    (arkime_packet.set, 0, "vlan", 1),
    (arkime_packet.run_ethernet_cb,),
    (arkime_packet.run_ethernet_cb, 0, 0, b"", 1, "bad"),
    (arkime_packet.run_ip_cb,),
    (arkime_packet.run_ip_cb, 0, 0, b"", 1, "bad"),
    (arkime_http.create_server,),
    (arkime_http.free_server,),
    (arkime_http.free_server, 0),
    (arkime_http.request,),
    (arkime_http.request, 0, "GET", "/", None, nothing),
    (arkime_http.request, server, "GET", "/", None, 1),
    (arkime_session.register_parser,),
    (arkime_session.register_parser, 0, nothing),
    (arkime_session.register_parser_buf,),
    (arkime_session.register_parser_buf, 0, nothing),
    (arkime_session.parser_buf_del,),
    (arkime_session.parser_buf_del, 0, 0, 0),
    (arkime_session.parser_buf_skip,),
    (arkime_session.parser_buf_skip, 0, 0, 0),
    (arkime_session.add_tag,),
    (arkime_session.add_tag, 0, "bad"),
    (arkime_session.add_protocol,),
    (arkime_session.add_protocol, 0, "bad"),
    (arkime_session.confirm_protocol,),
    (arkime_session.confirm_protocol, 0, "bad"),
    (arkime_session.has_protocol,),
    (arkime_session.has_protocol, 0, "bad"),
    (arkime_session.add_int,),
    (arkime_session.add_int, 0, "test.apiint", 1),
    (arkime_session.add_string,),
    (arkime_session.add_string, 0, "test.api", "bad"),
    (arkime_session.incref,),
    (arkime.register_sctp_protocol_classifier,),
    (arkime.register_sctp_protocol_classifier, "bad", 256, nothing),
    (arkime.register_port_classifier,),
    (arkime.register_port_classifier, "bad", 70000, arkime.PORT_TCP_DST, nothing),
    (arkime.register_port_classifier, "bad", 80, 0, nothing),
    (arkime.register_port_classifier, "bad", 80, 0x40, nothing),
    # A classifier offset has to be inside a packet
    (arkime.register_tcp_classifier, "bad", -1, b"x", nothing),
    (arkime.register_udp_classifier, "bad", 70000, b"x", nothing),
    (arkime.register_sctp_classifier, "bad", 2**31 - 1, b"x", nothing),
    # These used to exit capture
    (arkime_http.create_server, "", 1, 1),
    (arkime_http.create_server, " , ", 1, 1),
    (arkime_packet.set_ethernet_cb,),
    (arkime_packet.set_ethernet_cb, 1, 1),
    (arkime_packet.set_ethernet_cb, 0x10000, nothing),
    (arkime_packet.set_ip_cb,),
    (arkime_packet.set_ip_cb, 1, 1),
    (arkime_packet.set_ip_cb, 256, nothing),
    (arkime_session.incref, 0),
    (arkime_session.decref,),
    (arkime_session.decref, 0),
    (arkime_session.get,),
    (arkime_session.get, 0, "test.api"),
    (arkime_session.set_attr,),
    (arkime_session.set_attr, 0, "bad", 1),
    (arkime_session.get_attr,),
    (arkime_session.get_attr, 0, "bad"),
]
usageFailed = [check[0].__name__ + "/" + str(len(check) - 1) for check in usageChecks if not raises(*check)]

# The fields a packet callback can read and change
PACKET_GET = ["copied", "direction", "etherOffset", "ipOffset", "ipProtocol", "mProtocol", "outerEtherOffset",
              "outerIpOffset", "outerv6", "payloadLen", "payloadOffset", "pktlen", "readerFilePos", "readerPos",
              "tunnel", "v6", "vlan", "vni", "wasfrag", "writerFileNum", "writerFilePos"]
PACKET_SET = ["etherOffset", "outerEtherOffset", "outerIpOffset", "outerv6", "payloadLen",
              "payloadOffset", "tunnel", "v6", "vlan", "vni"]

# Fields of every kind get can read. They are recorded for the sessions that have
# them, which come from the extra pcaps: socks, rtp, snmp, dns, http over ipv6, ...
TYPE_FIELDS = ["communityId", "ip.socks", "host.socks", "port.socks", "rtp.ssrc", "rtp.payload-type",
               "rtp.packets", "rtp.loss", "rtp.mos", "snmp.version", "snmp.community", "dns.host",
               "dns.status", "cert.alt", "ip.xff", "http.hasheader.src.value", "http.uri", "mac.src", "sip.method"]


### Packet callbacks, these run before there is a session so a problem is
### reported by returning CORRUPT, which leaves the test without its session
def ether_cb(batch, packet, data, length):
    if arkime_packet.get(packet, "pktlen") != length + 14:
        return arkime_packet.CORRUPT

    # Every field can be read, and set to what it already is
    for field in PACKET_GET:
        if not isinstance(arkime_packet.get(packet, field), int):
            return arkime_packet.CORRUPT
    for field in PACKET_SET:
        arkime_packet.set(packet, field, arkime_packet.get(packet, field))

    # A field that doesn't exist is logged and ignored, whatever it starts with
    for letter in "cdeimnoprtvw":
        arkime_packet.set(packet, letter + "_nosuchfield", 1)
        if arkime_packet.get(packet, letter + "_nosuchfield") is not None:
            return arkime_packet.CORRUPT

    # There is no packet thread to bring the response back to
    if arkime_http.request(server, "GET", "/reader", None, nothing) is not False:
        return arkime_packet.CORRUPT

    if not (raises(arkime_packet.get, packet) and raises(arkime_packet.set, packet, "vlan")
            and raises(arkime_packet.run_ethernet_cb, batch, packet) and raises(arkime_packet.run_ip_cb, batch, packet)):
        return arkime_packet.CORRUPT

    # Values that would have capture read outside of the packet,
    # and data that isn't the packet. Not having a buffer at all used to exit capture.
    if not (raises(arkime_packet.set, packet, "payloadLen", 65535)
            and raises(arkime_packet.set, packet, "payloadOffset", 65535) and raises(arkime_packet.set, packet, "etherOffset", 2000)
            and raises(arkime_packet.set, packet, "etherOffset", -1) and raises(arkime_packet.set, packet, "outerIpOffset", -1)
            and raises(arkime_packet.set, packet, "payloadLen", -1)
            and raises(arkime_packet.run_ethernet_cb, batch, packet, bytes(data), 0x0800, "apitest")
            and raises(arkime_packet.run_ip_cb, batch, packet, None, 253, "apitest")):
        return arkime_packet.CORRUPT

    # mProtocol can only be read, setting it is logged and ignored
    mProtocol = arkime_packet.get(packet, "mProtocol")
    arkime_packet.set(packet, "mProtocol", mProtocol + 1)
    if arkime_packet.get(packet, "mProtocol") != mProtocol:
        return arkime_packet.CORRUPT

    # The bytes are only there during the callback, a view that was kept can't be read
    global keptView
    if keptView is not None and not (raises(bytes, keptView[0]) and raises(bytes, keptView[1])):
        return arkime_packet.CORRUPT
    keptView = (data, data[2:])

    # A callback that fails doesn't stop the packet
    if arkime_packet.run_ethernet_cb(batch, packet, data, 0x88B6, "apitest") != arkime_packet.DO_PROCESS:
        return arkime_packet.CORRUPT

    arkime_packet.set(packet, "vlan", 77)
    if arkime_packet.get(packet, "vlan") != 77:
        return arkime_packet.CORRUPT

    return arkime_packet.run_ethernet_cb(batch, packet, data, 0x0800, "apitest")


def ip_cb(batch, packet, data, length):
    if arkime_packet.get(packet, "ipProtocol") != 253 or bytes(data[:4]) != b"API\x01":
        return arkime_packet.CORRUPT

    # Skip the shim and continue as if the ip protocol had been 252
    return arkime_packet.run_ip_cb(batch, packet, data[4:], 252, "apitest")


# Nothing is sent with ip protocol 252, this only runs because of run_ip_cb
def inner_ip_cb(batch, packet, data, length):
    return arkime_packet.run_ethernet_cb(batch, packet, data, 0x0800, "apitest")


# Nothing is sent with ethertype 0x88B6 either
def raise_ether_cb(batch, packet, data, length):
    raise ApiTestError("packet")


### Classifiers and parsers
def parser(session, data, length, which):
    record(session, "parser", str(which) + ":" + str(length))
    # Unregister, so the response is never seen
    return -1


# A parser that fails is unregistered, so each one is only called the once
def raise_parser(session, data, length, which):
    st = state(session)
    st["parserCalls"] = st.get("parserCalls", 0) + 1
    record(session, "raise.parser", st["parserCalls"])
    raise ApiTestError("parser")


def raise_classify(session, data, length, which):
    record(session, "raise.classify", True)
    raise ApiTestError("classify")


def tcp_classify(session, data, length, which):
    state(session)["http"] = True
    record(session, "classify", str(which) + ":" + str(length) + ":" + text(data[:4]))

    arkime_session.add_tag(session, "apitest")
    record(session, "has_protocol.before", arkime_session.has_protocol(session, "apitest"))
    arkime_session.add_protocol(session, "apitest")
    record(session, "has_protocol.after", arkime_session.has_protocol(session, "apitest"))
    arkime_session.confirm_protocol(session, "apiconfirm")

    record(session, "add_string.new", arkime_session.add_string(session, "test.api", "dup"))
    record(session, "add_string.dup", arkime_session.add_string(session, apiPos, "dup"))
    record(session, "add_int.new", arkime_session.add_int(session, "test.apiint", 42))
    record(session, "add_int.dup", arkime_session.add_int(session, intPos, 42))

    arkime_session.register_parser(session, parser)
    arkime_session.register_parser(session, raise_parser)

    # Things that can only be done while the script is loading
    record(session, "usage.startup", raises(arkime.field_define, "test.late", "kind:termfield;db:test.late")
           and raises(arkime.register_http_cb, arkime.HTTP_URL, nothing)
           and raises(arkime.register_tcp_classifier, "late", 0, b"", nothing)
           and raises(arkime.register_save, nothing) and raises(arkime.register_pre_save, nothing)
           and raises(arkime_packet.set_ethernet_cb, 0x88B7, nothing)
           # Each script is a module of its own
           and __name__ == "arkime_script_apitest" and sys.modules[__name__].tcp_classify is tcp_classify)

    # Wrong arguments with a real session, and fields that don't exist
    record(session, "usage.loading", usageFailed if usageFailed else True)
    record(session, "usage.session",
           raises(arkime_session.register_parser, session, 1) and raises(arkime_session.register_parser_buf, session, 1)
           and raises(arkime_session.add_int, session, [], 1) and raises(arkime_session.add_string, session, [], "bad")
           and raises(arkime_session.get, session, []) and raises(arkime_session.add_tag, session)
           and raises(arkime_session.get, session, "\udcff")
           # The wrong kind of field used to exit capture, as did a decref too many
           and raises(arkime_session.add_string, session, intPos, "bad") and raises(arkime_session.add_int, session, apiPos, 1)
           and raises(arkime_session.decref, session)
           and arkime_session.add_string(session, "test.nosuchfield", "bad") is False
           and arkime_session.add_int(session, "test.nosuchfield", 1) is False
           and arkime_session.get(session, "test.nosuchfield") is None
           and arkime_session.get(session, str(intPos)) == arkime_session.get(session, intPos)
           and arkime_session.get_attr(session, "nosuchattr") is None)


# The server side of smtp-starttls.pcap sends a 51 byte greeting, a 154 byte
# EHLO response, a 30 byte STARTTLS response and then TLS. Nothing is removed
# from the buffer at first so the data accumulates, then the greeting is
# deleted, then the EHLO response is skipped, then the parser unregisters.
def buf_parser(session, pb, buf, which):
    st = state(session)
    st["calls"] += 1

    if which == 0:
        arkime_session.parser_buf_del(pb, which, len(buf))
        return 0

    st["step"] += 1
    if st["step"] == 2:
        record(session, "buf.accumulate", text(buf[:4]) + ":" + str(len(buf)))
        arkime_session.parser_buf_del(pb, which, 51)
    elif st["step"] == 3:
        record(session, "buf.del", text(buf[:4]) + ":" + str(len(buf)))
        arkime_session.parser_buf_skip(pb, which, 154)
    elif st["step"] == 4:
        record(session, "buf.skip", text(buf[:4]))
        record(session, "buf.calls", st["calls"])
        return -1
    return 0


def raise_buf_parser(session, pb, buf, which):
    st = state(session)
    st["bufCalls"] = st.get("bufCalls", 0) + 1
    record(session, "raise.buf", st["bufCalls"])
    record(session, "raise.buf.usage", raises(arkime_session.parser_buf_del, pb) and raises(arkime_session.parser_buf_skip, pb))
    raise ApiTestError("parser buf")


def smtp_classify(session, data, length, which):
    st = state(session)
    if "calls" not in st:
        st["calls"] = 0
        st["step"] = 0
        arkime_session.register_parser_buf(session, buf_parser)
        arkime_session.register_parser_buf(session, raise_buf_parser)


def udp_classify(session, data, length, which):
    record(session, "udp", str(which) + ":" + str(length))


def port_classify(session, data, length, which):
    record(session, "port", str(which) + ":" + str(length))


# For sctp which is the direction and the stream id
def sctp_classify(session, data, length, which):
    record(session, "sctp", str(which & 1) + ":" + text(data[:4]))


def sctp_protocol_classify(session, data, length, which):
    record(session, "sctp_protocol", str(which & 1) + ":" + text(data[:4]))


### HTTP parser callbacks
def on_message_begin(session, data, which):
    if which == 0:
        record(session, "http.method", text(data))
    record(session, "http.event", "begin" + str(which) + ("" if data is None else "+data"))


# The callback data is a memoryview, searching and matching it is plain python.
# Lua uses its ArkimeData object for the same things.
def on_url(session, data, which):
    record(session, "http.url", text(data))
    record(session, "data.find", bytes(data).find(b".gif"))
    record(session, "data.glob", fnmatch.fnmatchcase(text(data), "/images/*"))
    match = urlRegex.search(data)
    record(session, "data.regex", match is not None)
    if match:
        record(session, "data.groups", text(match.group(1)) + " " + text(match.group(2)))
    copy = bytes(data)
    state(session)["url"] = copy


# A callback that fails is turned off for the session, the others carry on
def raise_on_url(session, data, which):
    record(session, "raise.http", True)
    raise ApiTestError("http")


def on_header_field(session, data, which):
    record(session, "http.header", str(which) + ":" + text(data))


def on_header_field_raw(session, data, which):
    record(session, "http.rawheader", str(which) + ":" + text(data))


# Returning -1 turns the callback off for the rest of the session
def on_header_value(session, data, which):
    record(session, "http.value", text(data))
    return -1


# Only -1 means something, anything else returned is ignored
def on_headers_complete(session, data, which):
    record(session, "http.event", "headers" + str(which) + ("" if data is None else "+data"))
    return "ignored"


# Too big for capture to use as a number, so ignored too
def on_body(session, data, which):
    record(session, "http.event", "body" + str(which))
    return 2 ** 70


def on_message_complete(session, data, which):
    record(session, "http.event", "complete" + str(which) + ("" if data is None else "+data"))


### Save callbacks
def pre_save(session, final):
    st = state(session)
    if "saved" in st:
        return
    st["saved"] = True

    record(session, "pre_save", bool(final))

    for field in ["ip.src", "port.src", "ip.dst", "port.dst", "ip.protocol",
                  "packets.src", "databytes.src", "tcpflags.syn", "tcpflags.urg",
                  "protocols", "http.method", "http.statuscode", "http.user", "vlan", "cert"]:
        record(session, "get." + field, arkime_session.get(session, field))
    # cert is a field get can't read, it holds objects
    record(session, "get.position", arkime_session.get(session, intPos))

    for field in TYPE_FIELDS:
        value = arkime_session.get(session, field)
        if value is not None:
            record(session, "type." + field, value)

    # Lua also has these as properties of the session
    record(session, "addresses",
           arkime_session.get(session, "ip.src") + ":" + str(arkime_session.get(session, "port.src")) + ">" +
           arkime_session.get(session, "ip.dst") + ":" + str(arkime_session.get(session, "port.dst")) + "/" +
           protocolNames.get(arkime_session.get(session, "ip.protocol"), str(arkime_session.get(session, "ip.protocol"))))

    # Data kept from an earlier callback
    if "url" in st:
        record(session, "data.copy", text(st["url"]))
    record(session, "data.new", b"/some/url".find(b"url"))

    record(session, "field_get", arkime.field_get("test.api") == apiPos)
    record(session, "config", "%s,%s,%s" % (arkime.config("rotateIndex"), arkime.config("apitestNotSet", "fallback"),
                                          fmt(arkime.config("apitestNotSet") is None)))
    record(session, "constants",
           len(arkime.VERSION) > 0 and len(arkime.CONFIG_PREFIX) > 0 and arkime.API_VERSION > 0
           and arkime.PORT_TCP_SRC != arkime.PORT_TCP_DST and arkime.PORT_UDP_SRC != arkime.PORT_UDP_DST
           and arkime.PORT_SCTP_SRC != arkime.PORT_SCTP_DST
           and arkime_packet.DO_PROCESS == 0 and arkime_packet.DONT_PROCESS != arkime_packet.DONT_PROCESS_OR_FREE
           and arkime_packet.UNKNOWN_ETHER != arkime_packet.UNKNOWN_IP)

    # Hold the session the tcp classifier saw until the test http server answers
    if "http" in st:
        def response(code, data):
            record(session, "response", str(code) + " " + text(data))
            arkime_session.decref(session)

        def raise_response(code, data):
            record(session, "raise.response", code)
            arkime_session.decref(session)
            raise ApiTestError("response")

        arkime_session.incref(session)
        if not arkime_http.request(server, "POST", "/echo?from=script", "hello", response):
            record(session, "response", "not sent")
            arkime_session.decref(session)

        arkime_session.incref(session)
        if not arkime_http.request(server, "GET", "/raise", None, raise_response):
            record(session, "raise.response", "not sent")
            arkime_session.decref(session)


# Python only, a callback can be any callable, this one has no name
def partial_pre_save(value, session, final):
    st = state(session)
    if "partial" not in st:
        st["partial"] = True
        record(session, "python.partial", value)


# A classifier with an empty match sees every session, its parser then gets every
# chunk of data with the direction. Record every long word in the first chunk of each
# direction. Lua has data:pcre_match_all for this, python has re.
# No \b, the two regex engines disagree about which bytes over 0x7f are part of a word
wordRegex = re.compile(rb"[A-Za-z]{6,}")


def all_parser(session, data, length, which):
    st = state(session)
    key = "all" + str(which & 1)
    if key not in st:
        st[key] = True
        record(session, "all." + str(which & 1), [word.decode() for word in wordRegex.findall(data)])
    return 0


def all_classify(session, data, length, which):
    st = state(session)
    if "all" not in st:
        st["all"] = True
        arkime_session.register_parser(session, all_parser)


# Registered twice for the same classifier, which is one classifier that runs once. A session
# can be classified more than once, so it has to run as often as the one that is registered once.
# A method is a new object every time it is written, the two are still the same function.
def count(session, key):
    st = state(session)
    st[key] = st.get(key, 0) + 1


def once_classify(session, data, length, which):
    count(session, "once")


def control_classify(session, data, length, which):
    count(session, "control")


class Once:
    def classify(self, session, data, length, which):
        count(session, "oncemethod")


once = Once()


def raise_pre_save(session, final):
    record(session, "raise.pre_save", True)
    raise ApiTestError("pre_save")


def save(session, final):
    arkime_session.add_int(session, intPos, 7)
    st = state(session)
    record(session, "save", bool(final) and st.get("once") == st.get("control") == st.get("oncemethod"))


def raise_save(session, final):
    record(session, "raise.save", True)
    raise ApiTestError("save")


### Start ###
arkime_packet.set_ethernet_cb(0x88B5, ether_cb)
arkime_packet.set_ip_cb(253, ip_cb)
arkime_packet.set_ip_cb(252, inner_ip_cb)
arkime_packet.set_ethernet_cb(0x88B6, raise_ether_cb)

arkime.register_tcp_classifier("apitest", 0, b"GET ", tcp_classify)
arkime.register_tcp_classifier("apitestraise", 0, b"GET ", raise_classify)
arkime.register_tcp_classifier("apitestsmtp", 0, b"220 ", smtp_classify)
arkime.register_udp_classifier("apitestudp", 7, b"packet", udp_classify)
arkime.register_port_classifier("apitestport", 54321, arkime.PORT_UDP_DST, port_classify)
arkime.register_sctp_classifier("apitestsctp", 0, b"GET ", sctp_classify)
arkime.register_sctp_protocol_classifier("apitestsctpprotocol", 0, sctp_protocol_classify)
arkime.register_tcp_classifier("apitestall", 0, b"", all_classify)
arkime.register_udp_classifier("apitestall", 0, b"", all_classify)
arkime.register_sctp_classifier("apitestall", 0, b"", all_classify)
arkime.register_tcp_classifier("apitestonce", 0, b"", once_classify)
arkime.register_tcp_classifier("apitestonce", 0, b"", once_classify)
arkime.register_udp_classifier("apitestonce", 0, b"", once_classify)
arkime.register_udp_classifier("apitestonce", 0, b"", once_classify)
arkime.register_tcp_classifier("apitestoncemethod", 0, b"", once.classify)
arkime.register_tcp_classifier("apitestoncemethod", 0, b"", once.classify)
arkime.register_udp_classifier("apitestoncemethod", 0, b"", once.classify)
arkime.register_udp_classifier("apitestoncemethod", 0, b"", once.classify)
arkime.register_tcp_classifier("apitestcontrol", 0, b"", control_classify)
arkime.register_udp_classifier("apitestcontrol", 0, b"", control_classify)

arkime.register_http_cb(arkime.HTTP_MESSAGE_BEGIN, on_message_begin)
arkime.register_http_cb(arkime.HTTP_URL, on_url)
arkime.register_http_cb(arkime.HTTP_URL, raise_on_url)
arkime.register_http_cb(arkime.HTTP_HEADER_FIELD, on_header_field)
arkime.register_http_cb(arkime.HTTP_HEADER_FIELD_RAW, on_header_field_raw)
arkime.register_http_cb(arkime.HTTP_HEADER_VALUE, on_header_value)
arkime.register_http_cb(arkime.HTTP_HEADERS_COMPLETE, on_headers_complete)
arkime.register_http_cb(arkime.HTTP_BODY, on_body)
arkime.register_http_cb(arkime.HTTP_MESSAGE_COMPLETE, on_message_complete)

arkime.register_pre_save(pre_save)
arkime.register_pre_save(raise_pre_save)
arkime.register_pre_save(functools.partial(partial_pre_save, "bound"))
arkime.register_save(save)
arkime.register_save(raise_save)
