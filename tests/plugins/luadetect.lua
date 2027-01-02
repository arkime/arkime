local field = Arkime.field_define("test.luadetect", "kind:termfield;db:test.luadetect")
local cert = Arkime.detection_define("test.lua-cert", {name = "Lua test certificate", severity = "high", scope = "session",
    ruleset = "test", cve = "CVE-2026-0001,CVE-2026-0002", mitre = "T1001"})
local close = Arkime.detection_define("test.lua-close", {name = "Lua test close", severity = "low", scope = "pair", suppress = 60})
local counts = Arkime.counter("test.lua", 3600)

Arkime.on("dns.query", function(session, query_host, query_type, query_class, opcode)
    session:add_string(field, string.format("query %s %s %s", query_host, query_type, opcode))
end)

Arkime.on("dns.answer", function(session, answer_name, answer_type, value, answer_ttl)
    session:add_string(field, string.format("answer %s %s %s %d", answer_name, answer_type, value, answer_ttl))
end)

Arkime.on("dns.response", function(session, query_host, query_type, status, answers)
    session:add_string(field, string.format("response %s %s %d", query_host, status, answers))
end)

Arkime.on("tls.client_hello", function(session, host_http, ja4)
    session:add_string(field, string.format("client_hello %s %s", host_http, ja4))
end)

Arkime.on("tls.server_hello", function(session, version, cipher)
    session:add_string(field, string.format("server_hello %s %s", version, cipher))
end)

-- Each certificate once by its subject, the counter has how many different subjects there were
Arkime.on("tls.certificate", function(session, subject_cn, issuer_cn, notbefore, notafter, self_signed, ca)
    local n = session:count_unique(counts, "subjects", subject_cn)
    session:add_string(field, string.format("certificate %s %s ca=%d subjects=%d", subject_cn, issuer_cn, ca, n))
    session:detect(cert, "Certificate " .. subject_cn, {issuer = issuer_cn, ca = ca == 1, subjects = n}, subject_cn)
end)

-- A table's __len can return anything, a negative one used to pop the stack out from under detect
local negative = setmetatable({}, {__len = function() return -1 end})

Arkime.on("session.close", function(session, state)
    local n = session:count(counts, "closes")
    -- Counters and rules can only be made while the script loads
    local late = pcall(Arkime.counter, "test.lua-late", 60) or pcall(Arkime.detection_define, "test.lua-late", "name:Late")
    session:add_string(field, string.format("close %s %d late=%s", state, n, tostring(late)))
    session:detect(close, nil, {closes = n, negative = negative})
end)
