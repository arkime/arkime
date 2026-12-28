-- Test script for the lua API, see tests/lua.t
--
-- tests/plugins/apitest.py is the same script for the python API and
-- tests/python.t expects the same results, so keep the two in step.
--
-- Everything a callback sees is recorded as name=value strings in the test.api
-- field of the session. The test reads these pcaps in one run:
--   script-api_synthetic.pcap        http inside a made up tunnel: packet callbacks, tcp
--                                    classifier, parser, http callbacks, gets, http client
--   smtp-starttls.pcap               buffered parser
--   python-packet-cb_synthetic.pcap  udp and port classifiers, also behind 0x88B5
--   sctp-www.pcap                    sctp classifiers
-- and a few more only for the kinds of fields get can read, see TYPE_FIELDS
--
-- Callbacks that fail are part of the test, capture logs them and carries on.

local apiPos = Arkime.field_define("test.api", "kind:termfield;db:test.api")
local intPos = Arkime.field_define("test.apiint", "kind:integer;db:test.apiint")

local url = "http://127.0.0.1:" .. (os.getenv("ARKIME_TEST_HTTP_PORT") or "1")
local server = ArkimeHttpService.new(url, 2, 10)

-- A server that is never used can be freed, lua does it when the object is collected
ArkimeHttpService.new(url, 1, 1)
collectgarbage()

local urlRegex = ArkimeData.pcre_create("^/(.*)\\.(gif)$")
local urlGlob = ArkimeData.pattern_create("/images/*")

local function fmt(value)
    if value == nil then
        return "none"
    end
    if type(value) == "boolean" then
        return tostring(value)
    end
    if type(value) == "table" then
        local strs = {}
        for i, v in ipairs(value) do
            strs[i] = fmt(v)
        end
        table.sort(strs)
        return table.concat(strs, ",")
    end
    if type(value) == "number" then
        if value == math.floor(value) then
            return string.format("%d", value)
        end
        return string.format("%.2f", value)
    end
    return tostring(value)
end

local function record(session, name, value)
    session:add_string(apiPos, name .. "=" .. fmt(value))
end

-- Per session state shared by all the callbacks is session:table(). It has to go
-- away with the session, the test looks for this file.
local function state(session)
    local st = session:table()
    if st.tracker == nil then
        st.tracker = setmetatable({}, {__gc = function ()
            local name = os.getenv("ARKIME_TEST_FREED_FILE")
            if name then
                local f = io.open(name, "a")
                f:write("freed\n")
                f:close()
            end
        end})
    end
    return st
end

--- Calls that have to be refused
local function nothing()
end

local function raises(fn, ...)
    return not pcall(fn, ...)
end

local someData = ArkimeData.new("some data")

-- The register functions only do something in the first interpreter, every
-- interpreter looks at their arguments
local usageErrors =
    raises(ArkimeSession.register_pre_save) and
    raises(ArkimeSession.register_tcp_classifier) and
    raises(ArkimeSession.register_udp_classifier) and
    raises(ArkimeSession.register_sctp_classifier) and
    raises(ArkimeSession.register_sctp_protocol_classifier) and
    raises(ArkimeSession.register_sctp_protocol_classifier, "bad", 256, "nothing") and
    raises(ArkimeSession.register_port_classifier) and
    raises(ArkimeSession.register_port_classifier, "bad", 70000, ArkimeSession.PORT_TCP_DST, "nothing") and
    raises(ArkimeSession.register_port_classifier, "bad", 80, 0, "nothing") and
    raises(ArkimeSession.register_port_classifier, "bad", 80, 0x40, "nothing") and
    -- A classifier offset has to be inside a packet, and a number isn't a match
    raises(ArkimeSession.register_tcp_classifier, "bad", -1, "x", "nothing") and
    raises(ArkimeSession.register_udp_classifier, "bad", 70000, "x", "nothing") and
    raises(ArkimeSession.register_sctp_classifier, "bad", (1 << 31) - 1, "x", "nothing") and
    raises(ArkimeSession.register_tcp_classifier, "bad", 0, 220, "nothing") and
    -- These used to exit capture
    raises(ArkimeHttpService.new, "", 1, 1) and
    raises(ArkimeHttpService.new, " , ", 1, 1) and
    -- Data with nothing in it
    ArkimeData.new(""):memmem("") == 0 and someData:memmem("") == 0 and
    ArkimeData.new(""):pcre_match(ArkimeData.pcre_create("x*")) == true and
    ArkimeData.new(""):pcre_ismatch(ArkimeData.pcre_create("x")) == false and
    #ArkimeData.new(""):pcre_match_all(ArkimeData.pcre_create("x")) == 0 and
    ArkimeData.new(""):pattern_ismatch(ArkimeData.pattern_create("*")) == true and
    ArkimeData.new(""):copy():get() == "" and
    raises(ArkimeSession.register_save) and
    raises(ArkimeSession.register_body_feed) and
    raises(ArkimeSession.register_body_feed, "smtp", "nothing") and
    raises(ArkimeSession.http_on) and
    raises(ArkimeSession.http_on, 99, "nothing") and
    raises(ArkimePacket.set_ethernet_cb) and
    raises(ArkimePacket.set_ethernet_cb, 0x10000, "nothing") and
    raises(ArkimePacket.set_ip_cb) and
    raises(ArkimePacket.set_ip_cb, 256, "nothing") and
    raises(Arkime.field_define) and
    raises(Arkime.field_get) and
    raises(Arkime.expression_to_fieldId) and
    raises(Arkime.config) and
    raises(ArkimeData.new) and
    raises(ArkimeData.pcre_create) and
    raises(ArkimeData.pcre_create, "(") and
    raises(ArkimeData.pattern_create) and
    raises(ArkimeHttpService.new) and
    raises(server.request, server) and
    raises(server.request, server, "GET", "/", "", 1) and
    raises(someData.memmem, someData) and
    raises(someData.pcre_ismatch, someData) and
    raises(someData.pcre_match, someData) and
    raises(someData.pcre_match_all, someData) and
    #someData:pcre_match_all(ArkimeData.pcre_create("nothing matches")) == 0 and
    math.type(ArkimeSession.HTTP.BODY) == "integer" and
    raises(someData.pattern_ismatch, someData) and
    raises(someData.get, server)

-- The fields a packet callback can read and change
local PACKET_GET = {"copied", "direction", "etherOffset", "ipOffset", "ipProtocol", "mProtocol", "outerEtherOffset",
                    "outerIpOffset", "outerv6", "payloadLen", "payloadOffset", "pktlen", "readerFilePos", "readerPos",
                    "tunnel", "v6", "vlan", "vni", "wasfrag", "writerFileNum", "writerFilePos"}
local PACKET_SET = {"etherOffset", "outerEtherOffset", "outerIpOffset", "outerv6", "payloadLen",
                    "payloadOffset", "tunnel", "v6", "vlan", "vni"}

-- Fields of every kind get can read. They are recorded for the sessions that have
-- them, which come from the extra pcaps: socks, rtp, snmp, dns, http over ipv6, ...
local TYPE_FIELDS = {"communityId", "ip.socks", "host.socks", "port.socks", "rtp.ssrc", "rtp.payload-type",
                     "rtp.packets", "rtp.loss", "rtp.mos", "snmp.version", "snmp.community", "dns.host",
                     "dns.status", "cert.alt", "ip.xff", "http.hasheader.src.value", "http.uri", "mac.src", "sip.method"}

--- Packet callbacks, these run before there is a session so a problem is
--- reported by returning CORRUPT, which leaves the test without its session
function ether_cb(packet, data)
    if packet:get("pktlen") ~= #data + 14 then
        return ArkimePacket.CORRUPT
    end

    -- Every field can be read, and set to what it already is
    for _, field in ipairs(PACKET_GET) do
        if math.type(packet:get(field)) ~= "integer" then
            return ArkimePacket.CORRUPT
        end
    end
    for _, field in ipairs(PACKET_SET) do
        packet:set(field, packet:get(field))
    end

    -- A field that doesn't exist is logged and ignored, whatever it starts with
    for letter in ("cdeimnoprtvw"):gmatch(".") do
        packet:set(letter .. "_nosuchfield", 1)
        if packet:get(letter .. "_nosuchfield") ~= nil then
            return ArkimePacket.CORRUPT
        end
    end

    -- There is no packet thread to bring the response back to
    if server:request("GET", "/reader", "", nothing) ~= false then
        return ArkimePacket.CORRUPT
    end

    -- Values that would have capture read outside of the packet
    if not (raises(packet.set, packet, "payloadLen", 65535)
            and raises(packet.set, packet, "payloadOffset", 65535) and raises(packet.set, packet, "etherOffset", 2000)
            and raises(packet.set, packet, "etherOffset", -1) and raises(packet.set, packet, "outerIpOffset", -1)
            and raises(packet.set, packet, "payloadLen", -1)) then
        return ArkimePacket.CORRUPT
    end

    -- mProtocol can only be read, setting it is logged and ignored
    local mProtocol = packet:get("mProtocol")
    packet:set("mProtocol", mProtocol + 1)
    if packet:get("mProtocol") ~= mProtocol then
        return ArkimePacket.CORRUPT
    end

    if not (raises(packet.get, packet) and raises(packet.set, packet, "vlan")
            and raises(packet.run_ethernet_cb, packet) and raises(packet.run_ip_cb, packet)) then
        return ArkimePacket.CORRUPT
    end

    if #tostring(packet) == 0 then
        return ArkimePacket.CORRUPT
    end

    -- A callback that fails doesn't stop the packet
    if packet:run_ethernet_cb(0, 0x88B6, "apitest") ~= ArkimePacket.DO_PROCESS then
        return ArkimePacket.CORRUPT
    end

    packet:set("vlan", 77)
    if packet:get("vlan") ~= 77 then
        return ArkimePacket.CORRUPT
    end

    return packet:run_ethernet_cb(0, 0x0800, "apitest")
end

function ip_cb(packet, data)
    if packet:get("ipProtocol") ~= 253 or data:sub(1, 4) ~= "API\1" then
        return ArkimePacket.CORRUPT
    end

    -- Skip the shim and continue as if the ip protocol had been 252
    return packet:run_ip_cb(4, 252, "apitest")
end

-- Nothing is sent with ip protocol 252, this only runs because of run_ip_cb
function inner_ip_cb(packet, data)
    return packet:run_ethernet_cb(0, 0x0800, "apitest")
end

-- Nothing is sent with ethertype 0x88B6 either
function raise_ether_cb(packet, data)
    error("apitest packet")
end

--- Classifiers and parsers
local function parser(session, data, which)
    record(session, "parser", fmt(which) .. ":" .. #data)
    -- Unregister, so the response is never seen
    return -1
end

-- A parser that fails is unregistered, so each one is only called the once
local function raise_parser(session, data, which)
    local st = state(session)
    st.parserCalls = (st.parserCalls or 0) + 1
    record(session, "raise.parser", st.parserCalls)
    error("apitest parser")
end

function raise_classify(session, data, which)
    record(session, "raise.classify", true)
    error("apitest classify")
end

function tcp_classify(session, data, which)
    state(session).http = true
    record(session, "classify", fmt(which) .. ":" .. #data .. ":" .. data:sub(1, 4))

    session:add_tag("apitest")
    record(session, "has_protocol.before", session:has_protocol("apitest"))
    session:add_protocol("apitest")
    record(session, "has_protocol.after", session:has_protocol("apitest"))
    session:confirm_protocol("apiconfirm")

    record(session, "add_string.new", session:add_string("test.api", "dup"))
    record(session, "add_string.dup", session:add_string(apiPos, "dup"))
    record(session, "add_int.new", session:add_int("test.apiint", 42))
    record(session, "add_int.dup", session:add_int(intPos, 42))

    session:register_parser(parser)
    session:register_parser(raise_parser)

    -- Things that can only be done while the script is loading
    record(session, "usage.startup", raises(Arkime.field_define, "test.late", "kind:termfield;db:test.late")
           and raises(ArkimeSession.register_tcp_classifier, "late", 0, "", "nothing")
           and raises(ArkimeSession.register_save, "nothing") and raises(ArkimeSession.register_pre_save, "nothing")
           and raises(ArkimeSession.http_on, ArkimeSession.HTTP.URL, "nothing"))

    -- Wrong arguments with a real session, and fields that don't exist
    record(session, "usage.loading", usageErrors)
    record(session, "usage.session",
           raises(session.register_parser, session) and raises(session.register_parser_buf, session)
           and raises(session.add_int, session) and raises(session.add_string, session)
           and raises(session.get, session) and raises(session.add_tag, session)
           and raises(session.add_protocol, session) and raises(session.has_protocol, session)
           and raises(session.confirm_protocol, session)
           -- The wrong kind of field used to exit capture, as did a decr too many. A key that isn't a string crashed.
           and raises(session.add_string, session, intPos, "bad") and raises(session.add_int, session, apiPos, 1)
           and raises(session.decr_outstanding, session)
           and session[nothing] == nil and session[1.5] == nil
           and session:add_string("test.nosuchfield", "bad") == false
           and session:add_int("test.nosuchfield", 1) == false
           and session:get("test.nosuchfield") == nil
           and session.nosuchproperty == nil)

    -- Lua only, the objects print as something and the older names of the properties
    record(session, "lua.objects",
           #tostring(session) > 0 and #tostring(server) > 0 and #tostring(ArkimeData.new("x")) > 0
           and session.addr1 == session.srcIp and session.addr2 == session.dstIp
           and session.port1 == session.srcPort and session.port2 == session.dstPort
           and session.protocol == session.ipProtocol)
end

-- The server side of smtp-starttls.pcap sends a 51 byte greeting, a 154 byte
-- EHLO response, a 30 byte STARTTLS response and then TLS. Nothing is removed
-- from the buffer at first so the data accumulates, then the greeting is
-- deleted, then the EHLO response is skipped, then the parser unregisters.
local function buf_parser(session, pb, buf, which)
    local st = state(session)
    st.calls = st.calls + 1

    if which == 0 then
        pb:del(which, #buf)
        return 0
    end

    st.step = st.step + 1
    if st.step == 2 then
        record(session, "buf.accumulate", buf:sub(1, 4) .. ":" .. #buf)
        pb:del(which, 51)
    elseif st.step == 3 then
        record(session, "buf.del", buf:sub(1, 4) .. ":" .. #buf)
        pb:skip(which, 154)
    elseif st.step == 4 then
        record(session, "buf.skip", buf:sub(1, 4))
        record(session, "buf.calls", st.calls)
        return -1
    end
    return 0
end

local function raise_buf_parser(session, pb, buf, which)
    local st = state(session)
    st.bufCalls = (st.bufCalls or 0) + 1
    record(session, "raise.buf", st.bufCalls)
    record(session, "raise.buf.usage", raises(pb.del, pb) and raises(pb.skip, pb) and #tostring(pb) > 0)
    error("apitest parser buf")
end

function smtp_classify(session, data, which)
    local st = state(session)
    if st.calls == nil then
        st.calls = 0
        st.step = 0
        session:register_parser_buf(buf_parser)
        session:register_parser_buf(raise_buf_parser)
    end
end

function udp_classify(session, data, which)
    record(session, "udp", fmt(which) .. ":" .. #data)
end

function port_classify(session, data, which)
    record(session, "port", fmt(which) .. ":" .. #data)
end

-- For sctp which is the direction and the stream id
function sctp_classify(session, data, which)
    record(session, "sctp", fmt(which & 1) .. ":" .. data:sub(1, 4))
end

function sctp_protocol_classify(session, data, which)
    record(session, "sctp_protocol", fmt(which & 1) .. ":" .. data:sub(1, 4))
end

--- HTTP parser callbacks
function on_message_begin(session, data, which)
    if which == 0 then
        record(session, "http.method", data:get())
    end
    record(session, "http.event", "begin" .. fmt(which) .. (data == nil and "" or "+data"))
end

-- The callback data is an ArkimeData object, which can search and match without
-- making a lua string. Python uses plain python on its memoryview for the same things.
function on_url(session, data, which)
    record(session, "http.url", data:get())
    record(session, "data.find", data:memmem(".gif"))
    record(session, "data.glob", data:pattern_ismatch(urlGlob))
    record(session, "data.regex", data:pcre_ismatch(urlRegex))
    local matched, _, name, extension = data:pcre_match(urlRegex)
    if matched then
        record(session, "data.groups", name .. " " .. extension)
    end
    -- Only a copy can be kept after the callback returns
    state(session).url = data:copy()
end

-- A callback that fails is turned off for the session, the others carry on
function raise_on_url(session, data, which)
    record(session, "raise.http", true)
    error("apitest http")
end

function on_header_field(session, data, which)
    record(session, "http.header", fmt(which) .. ":" .. data:get())
end

function on_header_field_raw(session, data, which)
    record(session, "http.rawheader", fmt(which) .. ":" .. data:get())
end

-- Returning -1 turns the callback off for the rest of the session
function on_header_value(session, data, which)
    record(session, "http.value", data:get())
    return -1
end

-- Only -1 means something, anything else returned is ignored
function on_headers_complete(session, data, which)
    record(session, "http.event", "headers" .. fmt(which) .. (data == nil and "" or "+data"))
    return "ignored"
end

-- Too big for capture to use as a number, so ignored too
function on_body(session, data, which)
    record(session, "http.event", "body" .. fmt(which))
    return 2 ^ 70
end

function on_message_complete(session, data, which)
    record(session, "http.event", "complete" .. fmt(which) .. (data == nil and "" or "+data"))
end

-- Lua only, the older way to get the http body
function on_body_feed(session, data, direction)
    record(session, "http.feed", #data:get() > 0 and direction)
end

-- A classifier with an empty match sees every session, its parser then gets every
-- chunk of data with the direction. Record every long word in the first chunk of each
-- direction. Python uses re for the same thing.
-- No \b, the two regex engines disagree about which bytes over 0x7f are part of a word
local wordRegex = ArkimeData.pcre_create("[A-Za-z]{6,}")

local function all_parser(session, str, which)
    local st = state(session)
    local key = "all" .. (which & 1)
    if not st[key] then
        st[key] = true
        record(session, "all." .. (which & 1), ArkimeData.new(str):pcre_match_all(wordRegex))
    end
    return 0
end

function all_classify(session, str, which)
    local st = state(session)
    if not st.all then
        st.all = true
        st.self = session
        session:register_parser(all_parser)
    end
end

-- Registered twice for the same classifier, which is one classifier that runs once. A session
-- can be classified more than once, so it has to run as often as the one that is registered once.
function once_classify(session, str, which)
    local st = state(session)
    st.once = (st.once or 0) + 1
end

function control_classify(session, str, which)
    local st = state(session)
    st.control = (st.control or 0) + 1
end

--- Save callbacks
function pre_save(session, final)
    local st = state(session)
    if st.saved then
        return
    end
    st.saved = true

    record(session, "pre_save", final)

    for _, field in ipairs({"ip.src", "port.src", "ip.dst", "port.dst", "ip.protocol",
                            "packets.src", "databytes.src", "tcpflags.syn", "tcpflags.urg",
                            "protocols", "http.method", "http.statuscode", "http.user", "vlan", "cert"}) do
        record(session, "get." .. field, session:get(field))
    end
    -- cert is a field get can't read, it holds objects
    record(session, "get.position", session:get(intPos))

    for _, field in ipairs(TYPE_FIELDS) do
        local value = session:get(field)
        if value ~= nil then
            record(session, "type." .. field, value)
        end
    end

    -- Python builds this from the gets
    record(session, "addresses", session.srcIp .. ":" .. fmt(session.srcPort) .. ">" ..
           session.dstIp .. ":" .. fmt(session.dstPort) .. "/" .. session.ipProtocol)

    -- Data kept from an earlier callback
    if st.url then
        record(session, "data.copy", st.url:get())
    end
    record(session, "data.new", ArkimeData.new("/some/url"):memmem("url"))

    record(session, "field_get", Arkime.field_get("test.api") == apiPos and Arkime.expression_to_fieldId("test.api") == apiPos)
    record(session, "config", Arkime.config("rotateIndex") .. "," .. Arkime.config("apitestNotSet", "fallback") .. "," ..
                              tostring(Arkime.config("apitestNotSet") == nil))
    record(session, "constants",
           #Arkime.VERSION > 0 and #Arkime.CONFIG_PREFIX > 0 and Arkime.API_VERSION > 0
           and ArkimeSession.PORT_TCP_SRC ~= ArkimeSession.PORT_TCP_DST and ArkimeSession.PORT_UDP_SRC ~= ArkimeSession.PORT_UDP_DST
           and ArkimeSession.PORT_SCTP_SRC ~= ArkimeSession.PORT_SCTP_DST
           and ArkimePacket.DO_PROCESS == 0 and ArkimePacket.DONT_PROCESS ~= ArkimePacket.DONT_PROCESS_OR_FREE
           and ArkimePacket.UNKNOWN_ETHER ~= ArkimePacket.UNKNOWN_IP)

    -- Hold the session the tcp classifier saw until the test http server answers
    if st.http then
        session:incr_outstanding()
        local sent = server:request("POST", "/echo?from=script", "hello", function (code, data)
            record(session, "response", fmt(code) .. " " .. data)
            session:decr_outstanding()
        end)
        if not sent then
            record(session, "response", "not sent")
            session:decr_outstanding()
        end

        session:incr_outstanding()
        sent = server:request("GET", "/raise", "", function (code, data)
            record(session, "raise.response", code)
            session:decr_outstanding()
            error("apitest response")
        end)
        if not sent then
            record(session, "raise.response", "not sent")
            session:decr_outstanding()
        end
    end
end

function raise_pre_save(session, final)
    record(session, "raise.pre_save", true)
    error("apitest pre_save")
end

-- The session of the last final save, which has been freed
local freedSession

function save(session, final)
    session:add_int(intPos, 7)

    -- A session is the same object in every callback, and one that was kept can't be used once the session is freed
    local st = state(session)
    local checks = st.once == st.control and (st.self == nil or rawequal(st.self, session))
    if freedSession then
        checks = checks and not rawequal(freedSession, session)
                 and raises(function() return freedSession:get("ip.src") end)
                 and raises(function() return freedSession:add_tag("freed") end)
                 and raises(function() return freedSession.addr1 end)
                 and raises(function() return freedSession:table() end)
    end
    if final then
        freedSession = session
    end
    record(session, "save", final and checks)
    -- So objects nothing uses any more are freed while the test runs
    collectgarbage()
end

function raise_save(session, final)
    record(session, "raise.save", true)
    error("apitest save")
end

--- Start ---
ArkimePacket.set_ethernet_cb(0x88B5, "ether_cb")
ArkimePacket.set_ip_cb(253, "ip_cb")
ArkimePacket.set_ip_cb(252, "inner_ip_cb")
ArkimePacket.set_ethernet_cb(0x88B6, "raise_ether_cb")

ArkimeSession.register_tcp_classifier("apitest", 0, "GET ", "tcp_classify")
ArkimeSession.register_tcp_classifier("apitestraise", 0, "GET ", "raise_classify")
ArkimeSession.register_tcp_classifier("apitestsmtp", 0, "220 ", "smtp_classify")
ArkimeSession.register_udp_classifier("apitestudp", 7, "packet", "udp_classify")
ArkimeSession.register_port_classifier("apitestport", 54321, ArkimeSession.PORT_UDP_DST, "port_classify")
ArkimeSession.register_sctp_classifier("apitestsctp", 0, "GET ", "sctp_classify")
ArkimeSession.register_sctp_protocol_classifier("apitestsctpprotocol", 0, "sctp_protocol_classify")
ArkimeSession.register_tcp_classifier("apitestall", 0, "", "all_classify")
ArkimeSession.register_udp_classifier("apitestall", 0, "", "all_classify")
ArkimeSession.register_sctp_classifier("apitestall", 0, "", "all_classify")
ArkimeSession.register_tcp_classifier("apitestonce", 0, "", "once_classify")
ArkimeSession.register_tcp_classifier("apitestonce", 0, "", "once_classify")
ArkimeSession.register_udp_classifier("apitestonce", 0, "", "once_classify")
ArkimeSession.register_udp_classifier("apitestonce", 0, "", "once_classify")
ArkimeSession.register_tcp_classifier("apitestcontrol", 0, "", "control_classify")
ArkimeSession.register_udp_classifier("apitestcontrol", 0, "", "control_classify")

ArkimeSession.http_on(ArkimeSession.HTTP.MESSAGE_BEGIN, "on_message_begin")
ArkimeSession.http_on(ArkimeSession.HTTP.URL, "on_url")
ArkimeSession.http_on(ArkimeSession.HTTP.URL, "raise_on_url")
ArkimeSession.http_on(ArkimeSession.HTTP.HEADER_FIELD, "on_header_field")
ArkimeSession.http_on(ArkimeSession.HTTP.HEADER_FIELD_RAW, "on_header_field_raw")
ArkimeSession.http_on(ArkimeSession.HTTP.HEADER_VALUE, "on_header_value")
ArkimeSession.http_on(ArkimeSession.HTTP.HEADERS_COMPLETE, "on_headers_complete")
ArkimeSession.http_on(ArkimeSession.HTTP.BODY, "on_body")
ArkimeSession.http_on(ArkimeSession.HTTP.MESSAGE_COMPLETE, "on_message_complete")
ArkimeSession.register_body_feed("http", "on_body_feed")

ArkimeSession.register_pre_save("pre_save")
ArkimeSession.register_pre_save("raise_pre_save")
ArkimeSession.register_save("save")
ArkimeSession.register_save("raise_save")
