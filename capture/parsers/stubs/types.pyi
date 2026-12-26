from typing import Any, Callable

PacketRC = int  # Return code from packet callbacks
PortKind = int  # Bitwise flags for port classifier types
HttpKind = int  # Which part of a HTTP message a http callback is for

# === Opaque objects ===
# These are C pointers passed as Python integers. Use with arkime_* module functions.
ArkimeSession = Any   # Session handle, valid during callback unless incref'd
ArkimePacketBatch = Any  # Batch handle for packet processing
ArkimePacket = Any    # Packet handle, use with arkime_packet.get()/set()
ArkimeParserBuf = Any  # Parser buffer handle for buffered parsing
ArkimeHttpServer = Any  # Http server handle from arkime_http.create_server()
ArkimeNets = Any      # Set of networks from arkime.nets(), added in 7.0
memoryview = Any      # Read-only packet bytes, only valid during callback

# === Callback types ===
ClassifyCb = Callable[[ArkimeSession, memoryview, int, int], None]
"""
Classifier callback for identifying protocols. Called for the first packet in each direction
that matches a registered tcp/udp/sctp/port classifier. The callback should look at the bytes
and see if it understands the protocol. If it does it will usually call arkime_session.add_protocol()
and/or arkime_session.register_parser().

Args:
    session: Opaque session handle, use with arkime_session module methods.
    packetBytes: Read-only memoryview of packet bytes; only valid during callback.
    packetLen: Length of the packet in bytes.
    which: For TCP/UDP: 0 = client to server, 1 = server to client.
           For SCTP: direction in bit 0, stream ID in upper bits (use which & 1 for direction).
"""

ParserCb = Callable[[ArkimeSession, memoryview, int, int], int]
"""
Parser callback for protocol dissection. Called for every packet of a session in each direction
after being registered with arkime_session.register_parser().

Args:
    session: Opaque session handle, use with arkime_session module methods.
    packetBytes: Read-only memoryview of packet bytes; only valid during callback.
    packetLen: Length of the packet in bytes.
    which: For TCP/UDP: 0 = client to server, 1 = server to client.
           For SCTP: direction in bit 0, stream ID in upper bits (use which & 1 for direction).

Returns:
    -1: Unregister parser (no more callbacks for this session)
     0: Normal case, continue receiving packets
    >0: Number of bytes consumed (used when this protocol wraps others)
"""

ParserBufCb = Callable[[ArkimeSession, ArkimeParserBuf, memoryview, int], int]
"""
Buffered parser callback for protocol dissection. Called for every packet of a session after
being registered with arkime_session.register_parser_buf(). Data is automatically accumulated
in a per-direction buffer (up to 8KB) and passed as a memoryview.

Args:
    session: Opaque session handle, use with arkime_session module methods.
    pb: Parser buffer handle, use with parser_buf_del/parser_buf_skip.
    buf: Read-only memoryview of accumulated buffer data; only valid during callback.
    which: Direction: 0 = client to server, 1 = server to client.

Returns:
    -1: Unregister parser (no more callbacks for this session)
     0: Normal case, continue receiving packets
    >0: Number of bytes consumed (used when this protocol wraps others)
"""

SaveCb = Callable[[ArkimeSession, int], None]
"""
Session save callback. Used for both pre_save and save callbacks.

Args:
    session: Opaque session handle, use with arkime_session module methods.
    final: Non-zero if this is the final save for this session, 0 if more linked sessions follow.
"""

PacketCb = Callable[[ArkimePacketBatch, ArkimePacket, memoryview, int], PacketRC]
"""
Low-level packet callback for handling custom Ethernet types or IP protocols.
Called by reader threads for registered ethertypes/protocols. Usually strips headers
and calls arkime_packet.run_ethernet_cb() or arkime_packet.run_ip_cb().

Args:
    batch: Opaque batch handle, pass to run_ethernet_cb/run_ip_cb.
    packet: Opaque packet handle, use with arkime_packet.get()/set().
    packetBytes: Read-only memoryview of packet bytes; only valid during callback.
    packetLen: Length of the packet in bytes.

Returns:
    PacketRC: Return result from run_*_cb(), or DO_PROCESS/CORRUPT/DONT_PROCESS/etc.
"""

HttpCb = Callable[[ArkimeSession, memoryview | None, int], int | None]
"""
HTTP parser callback. Called on the packet thread as the HTTP parser reaches each part of a
request or response, after being registered with arkime.register_http_cb(). Added in 7.0.

Args:
    session: Opaque session handle, use with arkime_session module methods.
    data: Read-only memoryview of the part being reported; only valid during callback.
          None for the kinds that have no data.
    which: 0 = request, 1 = response.

Returns:
    -1: Stop calling this callback for this session
    anything else: Keep calling
"""

EventCb = Callable[..., None]
"""
Event callback. Called on the packet thread each time a parser fires the event, after being
registered with arkime.on() or arkime.event_subscribe(). Added in 7.0.

Args:
    session: Opaque session handle, use with arkime_session module methods.
    The rest are the arguments of the event: str or int, a str keeps bytes that aren't
    utf-8 with surrogateescape.
"""

HttpResponseCb = Callable[[int, bytes], None]
"""
Response callback for arkime_http.request(). Called once on the packet thread that made the
request, when the whole response has been received or the request has failed. Added in 7.0.

Args:
    code: The HTTP status code, 0 if there was no response.
    data: The response body.
"""
