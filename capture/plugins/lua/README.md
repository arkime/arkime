Simple lua integration, currently experimental.  It supports (with more coming all the time)
* writing simple protocol classifiers 
* writing simple protocol parsers
* performing async http requests
* parsing http bodies
* handling ethertypes and ip protocols capture doesn't know, such as a custom tunnel

To use:
* install the lua package for your OS, requires at least 5.3
* build the plugin, a normal ```make``` builds it when ```configure``` finds lua, or use ```make``` in the ```capture/plugins/lua``` directory
* load the lua plugin by changing the configuration file so it has lua.so as a plugin ```plugins=lua.so```
* set ```luaFiles``` to a list of lua files to load


How it works:
* Each packet thread gets its own lua interpreter.
* Packets/Sessions are consistently load balanced, so a 5 tuple will hit the same thread/lua interpreter
* All interpreters load the same lua files configured by ```luaFiles```
* A lua file that fails to load is logged and skipped, capture keeps running
* If any script registers a packet callback, each reader thread also gets its own lua interpreter that loads the same lua files, since packets haven't been assigned to a packet thread yet. In those interpreters only the packet callbacks are used, the other register functions do nothing and ArkimeHttpService.new gives a service whose requests return false.
* The register functions, ArkimeSession.http_on, ArkimePacket.set_ethernet_cb/set_ip_cb and Arkime.field_define can only be called while a script is loading. Since 7.0 calling them from a callback is an error.

## Upgrading scripts from 6.x:
* Callback directions, the ArkimeSession.HTTP constants and session.srcPort / session.dstPort are integers instead of floats, so they print as ```80``` and not ```80.0```. Check anything that builds strings or table keys from them.
* The register functions are an error when they are called from a callback. They used to be ignored on every thread but the first.
* The match of a classifier has to be a string. A number is an error, it used to become an empty match that is every session.
* A second function registered for the same classifier, with the same name, offset and match, is called too. It used to be dropped.
* A parserFunction that fails with an error stops being called for the session. It used to be called again for the next data.
* session:decr_outstanding() without a session:incr_outstanding() before it is an error.
* The plugin uses the lua package of the OS, which can be a newer lua than the 5.3.6 that was built into the 6.x packages.

## Example:
Every TCP and UDP session, not just the ones of a protocol capture knows: save each flag seen and tag which side sent it.

```lua
local flagField = Arkime.field_define("flag.value", "kind:termfield;db:flag.value")
local flagRegex = ArkimeData.pcre_create("FLAG{[0-9a-f]+}")

-- Called with each chunk of data of the session
local function flag_parser(session, str, direction)
    local flags = ArkimeData.new(str):pcre_match_all(flagRegex)
    for i, flag in ipairs(flags) do
        session:add_string(flagField, flag)
        session:add_tag(direction == 0 and "flag-from-client" or "flag-from-server")
    end
    return 0
end

-- Called with the first packet of each direction, so only register the parser once
function flag_classify(session, str, direction)
    local state = session:table()
    if not state.flagParser then
        state.flagParser = true
        session:register_parser(flag_parser)
    end
end

-- An empty match is every session
ArkimeSession.register_tcp_classifier("flag", 0, "", "flag_classify")
ArkimeSession.register_udp_classifier("flag", 0, "", "flag_classify")
```

## Callbacks:

### classifyFunction(session, str, direction)
Callback when the initial part of the data stream matches the details set by one of the ArkimeSession.register_*_classifier functions.  It may be called multiple times for the same session if the first packets in each direction matches.  It is only called with the first packet of data, if you want to see more call session:register_parser or session:register_parser_buf
* session = A ArkimeSession object
* str = A lua string with the binary data from start of session
* direction = traffic direction. An SCTP classifier is called for each stream, and a parser it registers only sees that stream

### parserFunction(session, str, direction)
Callback that receives the stream of data for session.  Will be called multiple times, basically for each packet received although for TCP sometimes packets are combined before calling.
* session = A ArkimeSession object
* str = A lua string with the next chunk of binary data
* direction = traffic direction
* returns = -1 to stop parsing, a number greater than 0 if that many bytes were consumed and other parsers shouldn't see them, anything else to keep parsing

A parserFunction or parserBufFunction that fails with an error is logged and stops being called for the session.

### parserBufFunction(session, parserBuf, str, direction)
Callback that receives the stream of data for session, like parserFunction, except capture keeps the data of each direction in a buffer (up to 8KB) until the function removes it. Use this when a message can be split across packets: leave the data in the buffer until the whole message is there. Added in 7.0.
* session = A ArkimeSession object
* parserBuf = A ArkimeParserBuf object, used to remove data from the buffer
* str = A lua string with everything in the buffer for this direction, including the data just received
* direction = traffic direction
* returns = same as parserFunction

### packetFunction(packet, str)
Callback for every packet with the ethertype or ip protocol it was registered for. It runs on a reader thread, before the packet belongs to a session. Usually it removes a header and hands the rest back to capture with packet:run_ethernet_cb or packet:run_ip_cb. Added in 7.0.
* packet = A ArkimePacket object, only valid until the function returns
* str = A lua string with the binary data after the ethernet or ip header
* returns = usually what packet:run_ethernet_cb or packet:run_ip_cb returned, or one of the ArkimePacket constants. Anything that isn't one of those is treated as ArkimePacket.DO_PROCESS

### httpResponseFunction(code, str)
Callback to arkime_http_request.  It receives the full data response.
* code = response code
* str = A lua string with full response

### bodyFeedFunction(session, data, direction)
Generic body feed function
* session = A ArkimeSession object
* data = A ArkimeData object with the next chunk of binary data
* direction = 0 for a request body, 1 for a response body. Added in 7.0.

### httpCallbackFunction(session, data, direction)
Generic http callback function
* session = A ArkimeSession object
* data = A ArkimeData object with the next chunk of data (or nil if not applicable)
* direction = 0 if this is a Request, 1 if this is a Response

### saveCallbackFunction(session, final)
Generic save callback function
* session = A ArkimeSession object
* final = boolean if this is the final save or not

### eventFunction(session, ...)
Event callback function, registered with Arkime.on
* session = A ArkimeSession object
* ... = the event's arguments in the order the Events table lists them, the function can leave off the ones after the last it uses. A string or bytes argument is a lua string, a number argument an integer.

## Arkime
### Arkime.expression_to_fieldId(fieldExpression)
Look up a field expression and return the fieldId. Arkime.field_get is the same function.
* fieldExpression = the expression used in search box
* returns = the fieldId, or -1 if there is no such field

### Arkime.field_define(fieldExpression, fieldDefinition)
Create a new field that can be used in sessions. Can only be called while the script is being loaded, not from callbacks. Added in 7.0.
* fieldExpression = the expression used in search box
* fieldDefinition = the definition in custom-fields format, for example "kind:lotermfield;db:myproto.field;friendly:My Field"
* returns = the fieldId

### Arkime.config(key, default)
Read a setting from the Arkime config, the same way capture does: the node's section first, then [default]. Added in 7.0.
* key = the name of the setting
* default = optional, what to return when the setting isn't set
* returns = the value as a string, or default (nil if not given) when the setting isn't set

### Arkime.on(event, filters, eventFunction)
Call a function each time a parser fires an event. Can only be called while the script is being loaded. Added in 7.0.
* event = the name of the event, see Events below
* filters = optional table of event argument name to the value it must have, checked before lua is called, strings ignoring case. Example {name = "content-range"}
* eventFunction = the lua function to call, it should implement the eventFunction signature above. It gets every argument of the event, in order.

#### Events
| Event | Arguments |
|---|---|
| http.request | method, target, uri_path, host_http, version, num |
| http.request.header | name, value |
| http.request.part_header | name, value, part |
| http.request.body | data, offset, num |
| http.request.done | bodylen_src, num, md5, sha256, bodymagic, filename |
| http.response | statuscode, version, num, statusmsg |
| http.response.header | name, value |
| http.response.part_header | name, value, part |
| http.response.body | data, offset, num |
| http.response.done | statuscode, bodylen_dst, num, md5, sha256, bodymagic, filename |
| dns.query | query_host, query_type, query_class, opcode |
| dns.answer | answer_name, answer_type, value, answer_ttl |
| dns.response | query_host, query_type, status, answers |
| tls.client_hello | host_http, ja4 |
| tls.server_hello | version, cipher |
| tls.certificate | subject_cn, issuer_cn, notbefore, notafter, self_signed, ca, hash, der |
| tls.client_certificate | subject_cn, issuer_cn, notbefore, notafter, self_signed, ca, hash, der |
| session.new | |
| session.established | |
| session.close | state, databytes_src, databytes_dst, length |
| tcp.syn | synack, window, options, ip_options |

The handler gets the arguments in this order, whatever it names its parameters, and new arguments are only ever added at the end. Filters use the names: an argument that holds the same value as a session field is named after it, the field expression without the protocol and with _ for . (uri_path is http.uri.path, host_http is host.http, query_type is dns.query.type), the rest have names of their own. A filter on an argument the event doesn't have stops capture at start up.

HTTP/1 and HTTP/2 fire the same http events, the part_header events are only HTTP/1, and statusmsg is empty for HTTP/2, which has no status message. Request events only come from the session's client, the source, and response events only from its server once the client sent a request, so neither side can make the other's events. For HTTP/2 version is "2" and :authority is a host request header. A header name is as it was sent, HTTP/2 sends them lowercase, and a filter on it ignores case. target is the request target as sent, path and query. num counts the requests of the session, or of the stream on SCTP, a response has the num of its request. The body events fire for each piece of a body as it arrives, data is its bytes, which can't be filtered on, and offset is where in the body they are. A compressed body is decompressed first, whatever httpDecompressBodies is, one that can't be is as sent. The pieces stop early when a body decompresses to too much, the done event is after the last piece. In the done events md5, sha256 and bodymagic are of the decompressed body if it could be decompressed, bodylen is always as sent, sha256 is empty without supportSha256, and filename is the first one in a content-disposition of the message or its parts. dns.answer fires once for each record of the answer section, value is the address, name or first text, and answers counts them. notbefore and notafter are ms like the fields, tls.certificate fires for each certificate of the server's chain in order, hash is its sha1 and der the certificate's bytes, tls.client_certificate is the same for the client's chain. session.close fires before the session is saved, the last chance to raise a detection for it: state is attempt, rejected, established, closed, reset, partial or none (not tcp), and length is in ms. tcp.syn fires for each SYN from the client and SYN-ACK from the server, synack is 1 for a SYN-ACK and options is the raw TCP options and ip_options the raw IPv4 options, empty for IPv6, they can't be filtered on.

### Arkime.detection_define(id, attrs)
Define a detection rule for session:detect. Can only be called while the script is being loaded, calling it from a callback is an error. The same id returns the same rule. Added in 7.0.
* id = the rule id, letters, digits and ._-: only
* attrs = a table of name, severity ("high", "medium", "low", "info"), category, ruleset, reference, cve and mitre (a string or a list), scope ("session", "src", "dst", "pair", "global"), suppress (seconds a repeat with the same key only counts), sid, rev, session (false to not add the detection.* fields to the session) and tag. Can also be a "key:value;key:value" string.
* returns = the rule

### Arkime.counter(name, window, maxKeys)
Define a counter that every packet thread and script shares, a key counts what was added in the last window seconds of packet time, the window slides a tenth of it at a time. Can only be called while the script is being loaded, calling it from a callback is an error. The same name returns the same counter. Added in 7.0.
* name = the counter name
* window = seconds counted back from the session's last packet
* maxKeys = optional, most keys kept, default 100000
* returns = the counter for session:count and session:count_unique

### Arkime.nets(spec)
Make a set of networks for session:in_nets. Can only be called while the script is being loaded. Added in 7.0.
* spec = ips, cidrs and $shortcut names separated by ; or , for example "$internal;192.0.2.0/24". Only system ip shortcuts are used, and a set follows its shortcuts as they change. $internal is private address space until an admin sets it.
* returns = the set

### Arkime.VERSION
The Arkime version as a string. Added in 7.0.

### Arkime.CONFIG_PREFIX
The Arkime install prefix, usually /opt/arkime. Added in 7.0.

### Arkime.API_VERSION
The Arkime API version number from arkime.h. Added in 7.0.

## ArkimeData
A ArkimeData object is a wrapper for a C string that has access to pcre and other commands.  The main purpose is so we don't have to copy strings back and forth from lua and C.  The object can NOT be saved in a table or used in a closure directly, however a :copy version can be. It will throw an error if this rule is violated.
### ArkimeData.pcre_create(str)
Create a PCRE pattern to use for matching
* str = the expression
* returns = a user data object of compiled pcre expression

### ArkimeData.pattern_create(str)
Create a glob pattern to use for matching
* str = the expression
* returns = a user data object of compiled pattern

### ArkimeData.new(str)
* str = the lua string to convert into a new ArkimeData
* returns = the new ArkimeData object

### data:memmem(str)
Find str inside of data
* str = the lua string to check for
* returns = offset of str within data, or -1 if not present

### data:pattern_ismatch(compiledPattern)
Perform a glob match
* compiledPattern = results of a previous ArkimeData.pattern_create call
* returns = true if match, always false if data isn't valid UTF-8

### data:pcre_ismatch(compiledPCRE)
Perform a pcre match
* compiledPCRE = results of a previous ArkimeData.pcre_create call
* returns = true if match

### data:pcre_match(compiledPCRE)
Perform a pcre match with results
* compiledPCRE = results of a previous ArkimeData.pcre_create call
* returns = true if match, the match, any groupings

### data:pcre_match_all(compiledPCRE)
Find every match in the data, not just the first one. Added in 7.0.
* compiledPCRE = results of a previous ArkimeData.pcre_create call
* returns = a table of the text of each match, empty if there are none

### data:get()
Return the lua string version
* returns = the lua string version

### data:copy()
Make a copy of a ArkimeData for later use, such as in a table or in a closure
* returns = a copy of the ArkimeData


## ArkimeSession
Since 7.0 a session is the same ArkimeSession object in every callback, so it can be compared and used as a table key.
The object can be kept, but the session is freed after its final save. Since 7.0 using the object after that is an error, "null ArkimeSession", before 7.0 it could crash capture.
Use session:incr_outstanding() to keep a session around while waiting for something.

Registering the same function twice for the same classifier, with the same name, offset and match or the same name and port, is one classifier that calls the function once.

### ArkimeSession.register_tcp_classifier(name, offset, match, classifyFunctionName)
Add a TCP classifier to match initial session packets against.
* name = The human name of the classifier
* offset = Where in the initial packet the match will be made, 0 to 65535
* match = Binary data to match, an empty string matches every session
* classifyFunctionName = the string name of the lua function to call.  Function should implement the classifyFunction signature above

### ArkimeSession.register_udp_classifier(name, offset, match, classifyFunctionName)
Add a UDP classifier to match initial session packets against.
* name = The human name of the classifier
* offset = Where in the initial packet the match will be made, 0 to 65535
* match = Binary data to match, an empty string matches every session except the ones on port 53, use register_port_classifier for those
* classifyFunctionName = the string name of the lua function to call.  Function should implement the classifyFunction signature above.

### ArkimeSession.register_sctp_classifier(name, offset, match, classifyFunctionName)
Add a SCTP classifier to match the first message of each direction of each stream against. Capture sends whole SCTP messages to the callbacks. Added in 7.0.
* name = The human name of the classifier
* offset = Where in the initial message the match will be made
* match = Binary data to match
* classifyFunctionName = the string name of the lua function to call.  Function should implement the classifyFunction signature above.

### ArkimeSession.register_sctp_protocol_classifier(name, protocol, classifyFunctionName)
Add a SCTP classifier that matches on the payload protocol id in the SCTP header. Added in 7.0.
* name = The human name of the classifier
* protocol = The payload protocol id to match, 0-255
* classifyFunctionName = the string name of the lua function to call.  Function should implement the classifyFunction signature above.

### ArkimeSession.register_port_classifier(name, port, kind, classifyFunctionName)
Add a classifier that matches on a port. This usually isn't recommended since most protocols can run on any port. Added in 7.0.
* name = The human name of the classifier
* port = The port to match
* kind = Which ports to match, one or more of these added together:
  - ArkimeSession.PORT_UDP_SRC
  - ArkimeSession.PORT_UDP_DST
  - ArkimeSession.PORT_TCP_SRC
  - ArkimeSession.PORT_TCP_DST
  - ArkimeSession.PORT_SCTP_SRC
  - ArkimeSession.PORT_SCTP_DST
* classifyFunctionName = the string name of the lua function to call.  Function should implement the classifyFunction signature above.

### ArkimeSession.register_body_feed(type, bodyFeedFunctionName)
Register to receive a feed of chunks of data from payload bodies
* type = The type of body feed to receive, only "http" is supported
* bodyFeedFunctionName = the string name of the lua function to call.  Function should implement the bodyFeedFunction signature above.

### ArkimeSession.http_on(type, httpCallbackFunctionName)
Register to receive a feed of data from the http parser. There are eight different types of callback.
* type = the type of callback to register. This should be one of the constants:
  - ArkimeSession.HTTP.MESSAGE_BEGIN
  - ArkimeSession.HTTP.URL
  - ArkimeSession.HTTP.HEADER_FIELD
  - ArkimeSession.HTTP.HEADER_FIELD_RAW -- this is just like HEADER_FIELD except that the string is not lower-cased.
  - ArkimeSession.HTTP.HEADER_VALUE
  - ArkimeSession.HTTP.HEADERS_COMPLETE
  - ArkimeSession.HTTP.BODY
  - ArkimeSession.HTTP.MESSAGE_COMPLETE
* httpCallbackFunctionName = the string name of the lua function to call.  Function should implement the httpCallbackFunction signature above. If there is no data (HEADERS_COMPLETE, MESSAGE_COMPLETE) then the data argument will be nil and can be ignored. The method string is passed into the MESSAGE_BEGIN callback on the request side.

### ArkimeSession.register_pre_save(preSaveFunctionName)
Register to receive a callback before saving.  This function can call the incr_outstanding on the session to pause the save.
* preSaveFunctionName = the string name of the lua function to call.  Function should implement the saveCallbackFunction signature above.

### ArkimeSession.register_save(saveFunctionName)
Register to receive a callback when saving.  This function can NOT call the incr_outstanding on the session to pause the save.
* saveFunctionName = the string name of the lua function to call.  Function should implement the saveCallbackFunction signature above.


### session:add_string(fieldExpressionOrFieldId, value)
Add a string value to a session
* fieldExpressionOrFieldId = the field expression or a fieldId.
* value = the string to add
* returns = true if added, false if already there

### session:add_int(fieldexpressionOrFieldId, value)
Add an integer value to a session
* fieldExpressionOrFieldId = the field expression or a fieldId.
* value = the integer to add
* returns = true if added, false if already there

### session:add_tag(tag)
Add a tag to a session
* tag = the string to add to the tags field

### session:add_protocol(protocol)
Short cut to session:add_string("protocols", protocol)
* session = ArkimeSession object
* protocol = the protocol string

### session:confirm_protocol(protocol)
Add a protocol the server was seen speaking, to both protocols and protocols.confirmed. Call it from a message only the server sends, like a response.
* protocol = the protocol string

### session:has_protocol(protocol)
Check to see if protocol has already been added session
* protocol = the protocol string
* returns = true if already present

### session:incr_outstanding()
Tell arkime that there is an async operation happening to the session, such as waiting for a http response.
A save callback is too late to call this, use a pre save callback or earlier.

### session:decr_outstanding()
Tell arkime that an async operation for the session finished.
The session may be saved and freed by this call, so make it the last thing done with the session. Using the session afterwards is an error.

### session:get(fieldExpressionOrFieldId)
Get the value of a field of the session
* fieldExpressionOrFieldId = the field expression or a fieldId. Besides the fields sessions are saved with, these can be read by expression: ip.src, port.src, ip.dst, port.dst, ip.protocol (the number), packets.src, packets.dst, databytes.src, databytes.dst, communityId and the tcpflags.* counts.
* returns = the value, a table of values for fields that can have several, or nil if the field isn't set

### session:register_parser(function)
Used usually inside a classify callback this function registers that the entire stream should be parsed.
* function = the lua function to call with all the data.  Function should implement the parserFunction signature above.

### session:register_parser_buf(function)
Like session:register_parser, except capture buffers the data of each direction until the function removes it. Added in 7.0.
* function = the lua function to call with the buffered data.  Function should implement the parserBufFunction signature above.

### session:table()
Return a table that can be used to set/get lua variables to share state across all callbacks for a session
* returns = a lua table

### session:in_nets(nets, which)
Is an address of the session in a set of networks. Added in 7.0.
* nets = what Arkime.nets returned
* which = "src" or "dst"
* returns = boolean

### session:detect(rule, message, evidence, identifier)
Raise a detection. It is saved to the detections table and file, and its id and rule are added to the session. A session scope rule is only raised once for each session and identifier, other scopes are deduplicated by key in the rule's suppress window and only count repeats. Added in 7.0.
* rule = what Arkime.detection_define returned
* message = optional, the text for the analyst, the rule name when nil
* evidence = optional table of string, number, boolean or list values, saved with the detection
* identifier = optional, what makes this detection different from others of the same rule, part of the key
* returns = true when it was saved or counted as a repeat, false when it was dropped

### session:count(counter, key, inc)
Add to a key of a counter at the time of the session's last packet. Added in 7.0.
* counter = what Arkime.counter returned
* key = string
* inc = optional, default 1
* returns = the key's count in the window that ends then

### session:count_unique(counter, key, value)
Add a value to the distinct values of a key of a counter at the time of the session's last packet, at most 10000 values are kept for a key. Added in 7.0.
* returns = how many different values the key has in the window that ends then

### session.ipProtocol
Returns a string containing the protocol.

### session.srcIp
Returns a string containing the source IP address.

### session.dstIp
Returns a string containing the destination IP address.

### session.srcPort
Returns the source port as a number.

### session.dstPort
Returns the destination port as a number.


## ArkimeParserBuf
The buffer of a session:register_parser_buf parser, it is passed to the parserBufFunction. Added in 7.0.

### parserBuf:del(direction, length)
Remove data from the front of the buffer, usually a message that has been parsed
* direction = the direction passed to the parserBufFunction
* length = number of bytes to remove

### parserBuf:skip(direction, length)
Like parserBuf:del, except length can be more than what is in the buffer, the rest is skipped as it arrives
* direction = the direction passed to the parserBufFunction
* length = number of bytes to skip


## ArkimePacket
Packet callbacks see packets on the reader threads before capture knows which session they belong to, so there is no ArkimeSession yet. Added in 7.0.

### ArkimePacket.set_ethernet_cb(type, packetFunctionName)
Register to be called for every packet with an ethertype. Can only be called while the script is being loaded.
* type = the ethertype, for example 0x88B5
* packetFunctionName = the string name of the lua function to call.  Function should implement the packetFunction signature above.

### ArkimePacket.set_ip_cb(type, packetFunctionName)
Register to be called for every packet with an ip protocol. Can only be called while the script is being loaded.
* type = the ip protocol number, for example 253
* packetFunctionName = the string name of the lua function to call.  Function should implement the packetFunction signature above.

### packet:run_ethernet_cb(offset, type, description)
Continue processing the packet as if it had this ethertype
* offset = how many bytes of the packetFunction's str to skip, the ethernet payload starts there
* type = the ethertype of the data at offset, for example 0x0800 for IPv4
* description = a short name used in logs
* returns = the result to return from the packetFunction. For ArkimePacket.DONT_PROCESS_OR_FREE capture has the packet now, like an IP fragment it is holding, so the packet can't be used after and the packetFunction returns that whatever it returns

### packet:run_ip_cb(offset, type, description)
Continue processing the packet as if it had this ip protocol
* offset = how many bytes of the packetFunction's str to skip, the ip payload starts there
* type = the ip protocol number of the data at offset
* description = a short name used in logs
* returns = the result to return from the packetFunction, the same as packet:run_ethernet_cb

### packet:get(field)
Get a value from the packet
* field = one of copied, direction, etherOffset, ipOffset, ipProtocol, mProtocol, outerEtherOffset, outerIpOffset, outerv6, payloadLen, payloadOffset, pktlen, readerFilePos, readerPos, tunnel, v6, vlan, vni, wasfrag, writerFileNum, writerFilePos
* returns = the integer value, nil for a field that isn't in the list

### packet:set(field, value)
Change a value of the packet
* field = one of etherOffset, outerEtherOffset, outerIpOffset, outerv6, payloadLen, payloadOffset, tunnel, v6, vlan, vni
* value = the integer value
* When the packetFunction returns ArkimePacket.DO_PROCESS the packet's offsets have to leave its ip header, and for tcp, udp and sctp its own header, inside the packet, otherwise it is marked corrupt

### Return values
* ArkimePacket.DO_PROCESS = process the packet normally
* ArkimePacket.CORRUPT = the packet is corrupt
* ArkimePacket.UNKNOWN_ETHER = unknown ethertype
* ArkimePacket.UNKNOWN_IP = unknown ip protocol
* ArkimePacket.DONT_PROCESS = don't process the packet, it can be freed
* ArkimePacket.DONT_PROCESS_OR_FREE = don't process or free the packet, only for passing on what packet:run_ethernet_cb or packet:run_ip_cb returned. Returned for a packet they didn't take it is logged and treated as ArkimePacket.DONT_PROCESS


## ArkimeHttpService

### ArkimeHttpService.new(hostports, maxConnections, maxRequests)
It is assumed that the same server will be contacted repeatedly, so for each unique host you first create a ArkimeHttpService object.
* hostports = comma separated list of base urls
* maxConnections = Maximum number of connections allowed
* maxRequests = Maximum number of outstanding requests
* returns = the userdata server object for other calls

### service:request(method, path, data, function)
This actually makes a request to the server created with ArkimeHttpService.new()
* server = the userdata server object
* method = the method string
* path = the full path and query string, already encoded
* data = Use "" for GET, otherwise the data to send
* function = the lua function to call with the results.  Function should implement the httpResponseFunction signature above.
* returns = true if the request was queued, false if it was dropped and the function will never be called
