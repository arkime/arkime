-- Copyright Andy Wick
-- SPDX-License-Identifier: Apache-2.0
--
-- NemesIIS: CVE-2026-142748, ASP.NET on .NET Framework compiles a request path into Visual Basic
-- without escaping it, written from https://slcyber.io/research/nemesiis-writeup
--
-- A typographic quote (U+201C, U+201D, U+FF02) ends the VB string and a line separator
-- (U+2028, U+2029) starts a new line of code, ASCII quotes and newlines can't be in a file name.
-- The public chain reaches a stock VB page through a cookieless token, ... directories and a
-- WinSxS default.aspx, other requests aim the breakout at an existing VB page.
--
--   nemesiis.breakout       high    a quote followed by a separator in the decoded request target
--   nemesiis.chain          medium  the public chain without the breakout: a cookieless token or
--                                   WinSxS, and a ... directory or backslash dots
--   nemesiis.answered       high    either answered 2xx, or 500, which is also what a failed compile gives
--   nemesiis.winsxs-scan    medium  a client asked a server for 3 or more WinSxS folders in a minute
--   nemesiis.tool           medium  the user agent of a public NemesIIS tool, or a reply header it sets
--
-- Only requests to servers in the $internal shortcut are looked at, set
-- nemesiisAllDirections=true for every server. HTTP only, HTTPS has to be decrypted first.
--
-- To use: plugins=lua.so and luaFiles=<path to this file>, or put it in detectionsDir

local function rule(id, attrs)
    attrs.ruleset = "nemesiis"
    attrs.category = "web-application-attack"
    attrs.cve = "CVE-2026-142748"
    attrs.mitre = "T1190"
    attrs.reference = "https://slcyber.io/research/nemesiis-writeup"
    return Arkime.detection_define(id, attrs)
end
local BREAKOUT = rule("nemesiis.breakout", {name = "NemesIIS VB breakout in a request", severity = "high", scope = "session"})
local CHAIN = rule("nemesiis.chain", {name = "NemesIIS exploit path", severity = "medium", scope = "session"})
local ANSWERED = rule("nemesiis.answered", {name = "NemesIIS request answered", severity = "high", scope = "session"})
local SCAN = rule("nemesiis.winsxs-scan", {name = "NemesIIS WinSxS folder scan", severity = "medium",
    scope = "pair", suppress = 600})
local TOOL = rule("nemesiis.tool", {name = "NemesIIS tool", severity = "medium", scope = "pair", suppress = 3600})

local FOLDERS = Arkime.counter("nemesiis.winsxs", 60)
local ALL_DIRECTIONS = Arkime.config("nemesiisAllDirections", "false"):lower() == "true"
local INTERNAL = Arkime.nets("$internal")
local MAX_TARGET = 16384

local QUOTES = {["\xe2\x80\x9c"] = "U+201C", ["\xe2\x80\x9d"] = "U+201D", ["\xef\xbc\x82"] = "U+FF02"}
local SEPARATORS = {["\xe2\x80\xa8"] = "U+2028", ["\xe2\x80\xa9"] = "U+2029"}

-- %XX and IIS's %uXXXX, a decoded %XX is a byte and Lua strings are bytes
local function decode_once(s)
    s = s:gsub("%%[uU](%x%x%x%x)", function(hex)
        local code = tonumber(hex, 16)
        if code >= 0xd800 and code <= 0xdfff then
            return nil
        end
        return utf8.char(code)
    end)
    return (s:gsub("%%(%x%x)", function(hex) return string.char(tonumber(hex, 16)) end))
end

-- Decode until nothing changes, attackers encode more than once
local function decode(s)
    for passes = 0, 3 do
        local d = decode_once(s)
        if d == s then
            return s, passes
        end
        s = d
    end
    return s, 4
end

-- The first quote, then the first separator after it
local function breakout(s)
    local quoteAt, quote
    for bytes, name in pairs(QUOTES) do
        local at = s:find(bytes, 1, true)
        if at and (not quoteAt or at < quoteAt) then
            quoteAt, quote = at, name
        end
    end
    if not quoteAt then
        return nil
    end
    local sepAt, sep
    for bytes, name in pairs(SEPARATORS) do
        local at = s:find(bytes, quoteAt + 3, true)
        if at and (not sepAt or at < sepAt) then
            sepAt, sep = at, name
        end
    end
    if sep then
        return quote, sep
    end
end

local function inspect(target)
    local decoded, passes = decode(target:sub(1, MAX_TARGET))
    local lower = decoded:lower()
    local v = {passes = passes, markers = {}}
    v.quote, v.separator = breakout(decoded)
    v.folder = decoded:match("[Ww][Ii][Nn][Ss][Xx][Ss][/\\]([^/\\?]+)")

    -- The NemesIIS parts and the traversal parts, generic traversal scans only have the second
    local cookieless = decoded:find("[/\\]%(%a%(") ~= nil
    local winsxs = lower:find("winsxs", 1, true) ~= nil or lower:find("aspnet_webadmin", 1, true) ~= nil
    local multidot = decoded:find("[/\\]%.%.%.") ~= nil
    local backslash = decoded:find("\\..", 1, true) ~= nil
    if cookieless then v.markers[#v.markers + 1] = "cookieless" end
    if multidot then v.markers[#v.markers + 1] = "multidot" end
    if winsxs then v.markers[#v.markers + 1] = "winsxs" end
    if backslash then v.markers[#v.markers + 1] = "backslash-dots" end
    v.chain = (cookieless or winsxs) and (multidot or backslash)

    local longest = 0
    for segment in decoded:gmatch("[^/\\?]+") do
        longest = math.max(longest, #segment)
    end
    v.longest = longest
    return v
end

local function watched(session)
    return ALL_DIRECTIONS or session:in_nets(INTERNAL, "dst")
end

local function pair(session)
    return session:get("ip.src") .. "|" .. session:get("ip.dst")
end

-- Header events come before the request or response event they belong to
Arkime.on("http.request.header", {name = "user-agent"}, function(session, name, value)
    session:table().nemesiisUa = value
end)

Arkime.on("http.request", function(session, method, target, uri_path, host_http, version, num)
    local state = session:table()
    local ua = state.nemesiisUa
    state.nemesiisUa = nil
    if not watched(session) then
        return
    end

    if ua and ua:lower():find("nemesiis", 1, true) then
        session:detect(TOOL, "User-Agent of a NemesIIS tool: " .. ua, {user_agent = ua})
    end

    -- Plain ASCII without escapes, parentheses, backslashes or ... can't have any of it
    if not target:find("[%%\x80-\xff(\\]") and not target:find("...", 1, true) then
        return
    end

    local v = inspect(target)
    local evidence = {target = target:sub(1, 1024), decode_passes = v.passes, markers = v.markers, longest_segment = v.longest}
    if ua then
        evidence.user_agent = ua
    end
    if v.folder then
        evidence.winsxs_folder = v.folder
    end

    local kind
    if v.quote then
        kind = "breakout"
        evidence.quote = v.quote
        evidence.separator = v.separator
        session:detect(BREAKOUT, string.format("%s quote then %s line separator in the request target%s", v.quote, v.separator,
            #v.markers > 0 and ", with " .. table.concat(v.markers, ", ") or ""), evidence)
    elseif v.chain then
        kind = "chain"
        session:detect(CHAIN, "Request target with " .. table.concat(v.markers, ", "), evidence)
    else
        return
    end

    if v.folder and session:count_unique(FOLDERS, pair(session), v.folder:lower()) >= 3 then
        session:detect(SCAN, "Requests for 3 or more WinSxS folders of one server in a minute", {winsxs_folder = v.folder})
    end

    -- The requests waiting for their answer
    state.nemesiis = state.nemesiis or {n = 0}
    if state.nemesiis.n < 16 then
        state.nemesiis[num] = kind
        state.nemesiis.n = state.nemesiis.n + 1
    end
end)

local function marker(session, name, value)
    session:table().nemesiisMarker = name .. ": " .. value
end
Arkime.on("http.response.header", {name = "x-nemesiis"}, marker)
Arkime.on("http.response.header", {name = "x-marker"}, marker)

Arkime.on("http.response", function(session, statuscode, version, num)
    local state = session:table()
    local mark = state.nemesiisMarker
    state.nemesiisMarker = nil
    if statuscode < 200 then
        return
    end

    if mark and mark:lower():find("^x%-nemesiis") and watched(session) then
        session:detect(TOOL, "Reply header of a NemesIIS tool: " .. mark, {header = mark})
    end

    local waiting = state.nemesiis
    local kind = waiting and waiting[num]
    if not kind then
        return
    end
    waiting[num] = nil
    waiting.n = waiting.n - 1

    if (statuscode >= 200 and statuscode <= 299) or statuscode == 500 then
        local evidence = {status = statuscode, request = kind}
        if mark then
            evidence.header = mark
        end
        session:detect(ANSWERED, string.format("NemesIIS %s request answered %d", kind, statuscode), evidence, tostring(num))
    end
end)
