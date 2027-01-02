-- Copyright Andy Wick
-- SPDX-License-Identifier: Apache-2.0
--
-- Loaded by the viewer tests with the test pcaps, fires on DNS answers for names that don't exist
local nxdomain = Arkime.detection_define("test.lua-nxdomain", {name = "DNS name doesn't exist", severity = "info",
    ruleset = "test", category = "dns", scope = "src"})

Arkime.on("dns.response", function(session, query_host, query_type, status, answers)
    if status == "NXDOMAIN" then
        session:detect(nxdomain, "No such name " .. query_host, {answers = answers}, query_host)
    end
end)
