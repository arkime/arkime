-- Test script for tests/lua.t, the same as pythonpacketown.py
--
-- The frames behind 0x88B5 in python-packet-cb_synthetic.pcap are handed to the
-- real IPv4 handler. For a fragment it returns DONT_PROCESS_OR_FREE, capture has
-- the packet now, so the script can't read it and returning DONT_PROCESS anyway
-- must not have capture free it. A get that didn't raise makes every later packet
-- CORRUPT, but the 42 byte one, which leaves the test without the 10.0.0.1 session.
--
-- The 42 byte packet is set to v6 after it is decoded, capture would read its
-- addresses past the end, so it has to be marked corrupt instead.

local bad = false

function ether_cb(packet, data)
    -- The short packet is still sent on, the offsets check doesn't depend on the take
    if bad and packet:get("pktlen") ~= 42 then
        return ArkimePacket.CORRUPT
    end

    local rc = packet:run_ethernet_cb(0, 0x0800, "luaown")
    if rc == ArkimePacket.DONT_PROCESS_OR_FREE then
        if pcall(packet.get, packet, "pktlen") then
            bad = true
        end
        -- Wrong on purpose, capture keeps the packet it took
        return ArkimePacket.DONT_PROCESS
    end

    if rc == ArkimePacket.DO_PROCESS and packet:get("pktlen") == 42 then
        packet:set("v6", 1)
    end
    return rc
end

ArkimePacket.set_ethernet_cb(0x88B5, "ether_cb")
