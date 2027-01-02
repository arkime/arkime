local field = Arkime.field_define("test.luaevent", "kind:termfield;db:test.luaevent")
local nets = Arkime.nets("10.0.0.0/8;$internal")
local internal = Arkime.nets("$internal")

-- A handler gets the session and the event arguments in the event's order
Arkime.on("http.request", function(session, method, target, uri_path, host_http, version, num)
    session:add_string(field, string.format("request %d %s %s %s %s", num, method, uri_path, host_http, version))
end)

Arkime.on("http.response", function(session, statuscode, version, num, statusmsg)
    session:add_string(field, string.format("response %d %d %s", num, statuscode, statusmsg))
end)

-- The filter is checked before lua is called, so this only runs for the one header
Arkime.on("http.response.header", {name = "Location"}, function(session, name, value)
    local state = session:table()
    state.headers = (state.headers or 0) + 1
    session:add_string(field, "header " .. name .. " " .. value)
end)

-- options is the raw TCP options
Arkime.on("tcp.syn", function(session, synack, window, options)
    session:add_string(field, string.format("syn %d %d %d %d", synack, window, #options, options:byte(1)))
end)

Arkime.on("http.response.done", function(session, statuscode, bodylen_dst, num)
    session:add_string(field, string.format("done %d %d headers=%d internal=%s,%s", num, statuscode, session:table().headers or 0,
        tostring(session:in_nets(internal, "src")), tostring(session:in_nets(nets, "src"))))
end)

local function body(side, bodylen, md5, bodymagic, filename)
    if md5 ~= "" and filename ~= "" then
        return string.format("body %s %d %s %s %s", side, bodylen, md5, bodymagic, filename)
    end
end

Arkime.on("http.request.done", function(session, bodylen_src, num, md5, sha256, bodymagic, filename)
    local str = body("request", bodylen_src, md5, bodymagic, filename)
    if str then session:add_string(field, str) end
end)

Arkime.on("http.response.done", function(session, statuscode, bodylen_dst, num, md5, sha256, bodymagic, filename)
    local str = body("response", bodylen_dst, md5, bodymagic, filename)
    if str then session:add_string(field, str) end
end)
