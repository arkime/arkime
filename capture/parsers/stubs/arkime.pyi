"""
Python Arkime Module

The Python Arkime module has high level methods to register callbacks for packet processing.

Each script runs as a module of its own named arkime_script_<file name>, for example
arkime_script_myparser for myparser.py, so scripts don't share globals. A script can import one
that was loaded before it by that name. __name__ is that module name and not "__main__", so the
code of an if __name__ == "__main__": block isn't run.

Registering the same function twice for the same classifier, with the same name, offset and match
or the same name and port, is one classifier that calls the function once.
"""

from typing import Any, Callable
from .types import ArkimeNets, ClassifyCb, EventCb, HttpCb, HttpKind, SaveCb, PortKind

# === Constants ===
VERSION: str           # The Arkime version as a string
CONFIG_PREFIX: str     # The Arkime install prefix, usually /opt/arkime
API_VERSION: int       # The Arkime API version from arkime.h

# === PortKind constants for register_port_classifier ===
PORT_UDP_SRC: PortKind   # Match UDP source port
PORT_UDP_DST: PortKind   # Match UDP destination port
PORT_TCP_SRC: PortKind   # Match TCP source port
PORT_TCP_DST: PortKind   # Match TCP destination port
PORT_SCTP_SRC: PortKind  # Match SCTP source port
PORT_SCTP_DST: PortKind  # Match SCTP destination port

# === HttpKind constants for register_http_cb, added in 7.0 ===
HTTP_MESSAGE_BEGIN: HttpKind     # Start of a request or response, the data is the method for a request and None for a response
HTTP_URL: HttpKind               # The request url
HTTP_HEADER_FIELD: HttpKind      # A header name, lower cased
HTTP_HEADER_FIELD_RAW: HttpKind  # A header name, as sent
HTTP_HEADER_VALUE: HttpKind      # A header value
HTTP_HEADERS_COMPLETE: HttpKind  # All the headers have been seen, the data is None
HTTP_BODY: HttpKind              # The next chunk of the body
HTTP_MESSAGE_COMPLETE: HttpKind  # End of a request or response, the data is None

# === Methods ===
def field_define(fieldExpression: str, fieldDefinition: str) -> int:
    """
    Create a new field that can be used in sessions. Must be called at startup, not from callbacks.

    Args:
        fieldExpression: The expression used in viewer to access the field (e.g., "myproto.field").
        fieldDefinition: The field definition in custom-fields format.
            Format: "db:<esfield>;kind:<type>;friendly:<name>;count:<bool>;help:<text>"
            Example: "db:myproto.field;kind:termfield;friendly:My Field;count:true;help:Description"
            Types: termfield, integer, ip, lotermfield, uptermfield, seconds, textfield

    Returns:
        int: The field position for use with add_string/add_int (faster than using expression string).
    """
    ...
def field_get(fieldExpression: str) -> int:
    """
    Retrieve the field position for a previously defined field expression.

    Args:
        fieldExpression: The expression used in viewer to access the field (e.g., "myproto.field").

    Returns:
        int: The field position, or -1 if the field does not exist.
    """
    ...
def config(key: str, default: Any = None, /) -> Any:
    """
    Read a setting from the Arkime config, the same way capture does: the node's section first, then [default]. Added in 7.0.

    Args:
        key: The name of the setting (e.g., "rotateIndex").
        default: What to return when the setting isn't set.

    Returns:
        str: The value of the setting as a string, or default when it isn't set.
    """
    ...

def register_pre_save(saveCb: SaveCb) -> None:
    """
    Register a callback to be called before a session is saved to the database.
    Called before housekeeping such as running save rules, so fields added here can trigger rules.

    Args:
        saveCb: The callback function with signature (session, final) -> None.
    """
    ...
def register_save(saveCb: SaveCb) -> None:
    """
    Register a callback to be called when a session is being saved to the database.
    This is the final opportunity to add fields or tags before the session is written.

    Args:
        saveCb: The callback function with signature (session, final) -> None.
    """
    ...

def register_http_cb(httpKind: HttpKind, httpCb: HttpCb) -> None:
    """
    Register a callback to be called by the HTTP parser as it parses the requests and responses
    of every HTTP session. Must be called at startup, not from callbacks. Up to 32 callbacks can
    be registered for each kind. Added in 7.0.

    Args:
        httpKind: One of the HTTP_ constants, which part of the HTTP message to be called for.
        httpCb: The callback function with signature (session, data, which) -> int | None.
    """
    ...

def on(event: str, **filters: Any) -> Callable[[EventCb], EventCb]:
    """
    Decorator, call the function each time a parser fires the event. The function's first
    parameter is the session, the rest are the event arguments in the order listed below, as
    many as the function takes (all of them with *args). New arguments are only added at the end.
    Must be used at startup, not from callbacks. Added in 7.0.

    Filters use the argument names: an argument that holds the same value as a session field
    is named after it, the field expression without the protocol and with _ for . (uri_path is
    http.uri.path, host_http is host.http, query_type is dns.query.type), the rest have names of
    their own. A filter on an argument the event doesn't have stops capture at start up.

    Events and their arguments:
        http.request: method, target, uri_path, host_http, version, num
        http.request.header, http.response.header: name, value
        http.request.part_header, http.response.part_header: name, value, part
        http.request.body, http.response.body: data, offset, num
        http.request.done: bodylen_src, num
        http.response: statuscode, version, num, statusmsg
        http.response.done: statuscode, bodylen_dst, num
        dns.query: query_host, query_type, query_class, opcode
        dns.answer: answer_name, answer_type, value, answer_ttl
        dns.response: query_host, query_type, status, answers
        tls.client_hello: host_http, ja4
        tls.server_hello: version, cipher
        tls.certificate: subject_cn, issuer_cn, notbefore, notafter, self_signed, ca, hash, der
        tls.client_certificate: subject_cn, issuer_cn, notbefore, notafter, self_signed, ca, hash, der
        session.new, session.established
        session.close: state, databytes_src, databytes_dst, length
        tcp.syn: synack, window, options, ip_options

    HTTP/1 and HTTP/2 fire the same http events, the part_header events are only HTTP/1,
    and statusmsg is empty for HTTP/2, which has no status message.
    Request events only come from the session's client, the source, and response events only
    from its server once the client sent a request, so neither side can make the other's events.
    For HTTP/2 version is "2" and :authority is a host request header. A header name is as it
    was sent, HTTP/2 sends them lowercase, and a filter on it ignores case. target is the
    request target as sent, path and query. num counts the requests of the session,
    or of the stream on SCTP, a response has the num of its request.
    The body events fire for each piece of a body as it arrives, data is its bytes, which can't
    be filtered on, and offset is where in the body they are. A compressed body is decompressed
    first, whatever httpDecompressBodies is, one that can't be is as sent. The pieces stop early
    when a body decompresses to too much, the done event is after the last piece.
    dns.answer fires for each record of the answer section, value is the address, name or
    first text, and answers counts them. notbefore and notafter are ms like the fields.
    tls.certificate fires for each certificate of the server's chain in order, hash is its
    sha1 and der the certificate's bytes. tls.client_certificate is the same for the client's
    chain.
    session.close fires before the session is saved, state is attempt, rejected, established,
    closed, reset, partial or none (not tcp), and length is in ms. tcp.syn fires for each SYN
    from the client and SYN-ACK from the server, synack is 1 for a SYN-ACK, options is the raw
    TCP options and ip_options the raw IPv4 options, empty for IPv6, both bytes that can't be
    filtered on.

    Args:
        event: The name of the event.
        filters: Event arguments that must have that value, checked before python is called,
            strings ignoring case. Example: @arkime.on("http.response.header", name="content-range")
    """
    ...
def event_subscribe(event: str, eventCb: EventCb, filters: dict[str, Any] | None = None, numArgs: int = -1, /) -> None:
    """
    What arkime.on() calls. Must be called at startup, not from callbacks. Added in 7.0.

    Args:
        event: The name of the event.
        eventCb: The callback function, called with the session and then the arguments in the
            event's order.
        filters: Event arguments that must have that value.
        numArgs: How many of the event's arguments to pass, every argument when -1.
    """
    ...
def field(expression: str, kind: str = 'termfield', **attrs: Any) -> int:
    """
    field_define with keyword arguments, db defaults to the expression. Added in 7.0.
    Example: arkime.field("myproto.field", friendly="My Field", help="Description")

    Returns:
        int: The field position.
    """
    ...
def detection(id: str, **attrs: Any) -> int:
    """
    Define a detection rule, the value arkime_session.detect takes. Must be called at startup.
    Calling it again with the same id returns the same rule. Added in 7.0.
    Example: arkime.detection("iis.shortname", name="IIS short name scan", severity="medium",
                              scope="dst", cve="CVE-2026-0001", mitre="T1595")

    Args:
        id: The rule id, letters, digits and ._-: only.
        attrs: name, severity (high, medium, low, info), category, ruleset, reference,
            cve and mitre (a string or a list), scope (session, src, dst, pair, global),
            suppress (seconds a repeat with the same key only counts), sid, rev,
            session (False to not add the detection.* fields to the session) and tag.
    """
    ...
def detection_define(id: str, spec: str = "", /) -> int:
    """
    What arkime.detection() calls, spec is the attrs as "key:value;key:value". Must be called at
    startup, calling it from a callback raises RuntimeError. Added in 7.0.
    """
    ...
def counter(name: str, window: int, max_keys: int = 0, /) -> int:
    """
    Define a counter that every packet thread and script shares, a key counts what was added
    in the last window seconds of packet time, the window slides a tenth of it at a time.
    Must be called at startup, calling it from a callback raises RuntimeError. The same name
    returns the same counter.
    Added in 7.0.

    Args:
        name: The counter name.
        window: Seconds counted back from the session's last packet.
        max_keys: Most keys kept, default 100000.

    Returns:
        int: The counter for arkime_session.count and count_unique.
    """
    ...
def nets(spec: str) -> ArkimeNets:
    """
    Make a set of networks for arkime_session.in_nets and nets_has. Must be called at startup. Added in 7.0.

    Args:
        spec: ips, cidrs and $shortcut names separated by ; or , (e.g., "$internal;192.0.2.0/24").
            Only system ip shortcuts are used, and a set follows its shortcuts as they change.
            $internal is private address space until an admin sets it.
    """
    ...
def nets_has(nets: ArkimeNets, ip: str | None) -> bool:
    """
    Is an ip, as text, in a set of networks. Added in 7.0.
    """
    ...

def register_port_classifier(name: str, port: int, portKind: PortKind, classifyCb: ClassifyCb) -> None:
    """
    Register a classifier that matches on a specific port and protocol type. This usually isn't recommended since most protocols can run on any port.

    Args:
        name: The short name of the classifier, used internally to identify the classifier.
        port: The IP port to match on.
        portKind: Bitwise OR the values from the PortKind constants to match on.
        classifyCb: The callback to call when the classifier matches.
    """
    ...
def register_tcp_classifier(name: str, matchOffset: int, matchBytes: bytes, classifyCb: ClassifyCb) -> None:
    """
    Register a TCP classifier that will call the classifyCb callback for the first packet
    of a session in each direction that matches the matchBytes starting at the matchOffset.

    Args:
        name: The short name of the classifier, used internally to identify the classifier.
        matchOffset: The byte offset in the packet where the matchBytes should be found, 0 to 65535.
        matchBytes: The bytes to match in the packet, b"" matches every session.
        classifyCb: The callback to call when the classifier matches.
    """
    ...
def register_udp_classifier(name: str, matchOffset: int, matchBytes: bytes, classifyCb: ClassifyCb) -> None:
    """
    Register a UDP classifier that will call the classifyCb callback for the first packet
    of a session in each direction that matches the matchBytes starting at the matchOffset.

    Args:
        name: The short name of the classifier, used internally to identify the classifier.
        matchOffset: The byte offset in the packet where the matchBytes should be found, 0 to 65535.
        matchBytes: The bytes to match in the packet, b"" matches every session except the ones
            on port 53, use register_port_classifier for those.
        classifyCb: The callback to call when the classifier matches.
    """
    ...
def register_sctp_classifier(name: str, matchOffset: int, matchBytes: bytes, classifyCb: ClassifyCb) -> None:
    """
    Register a SCTP classifier that will call the classifyCb callback for the first message
    in each direction of each stream that matches the matchBytes starting at the matchOffset.

    Args:
        name: The short name of the classifier, used internally to identify the classifier.
        matchOffset: The byte offset in the packet where the matchBytes should be found, 0 to 65535.
        matchBytes: The bytes to match in the packet, b"" matches every session.
        classifyCb: The callback to call when the classifier matches. Arkime will send full messages to the callback.
    """
    ...
def register_sctp_protocol_classifier(name: str, protocol: int, classifyCb: ClassifyCb) -> None:
    """
    Register a SCTP protocol classifier that will call the classifyCb callback for the first message
    in each direction of each stream that matches the protocolId in the SCTP header.

    Args:
        name: The short name of the classifier, used internally to identify the classifier.
        protocol: The protocol id in the SCTP header to match.
        classifyCb: The callback to call when the classifier matches. Arkime will send full messages to the callback.
    """
    ...
