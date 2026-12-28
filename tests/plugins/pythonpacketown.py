import arkime_packet

# Test plugin for tests/python.t
#
# The frames behind 0x88B5 in python-packet-cb_synthetic.pcap are handed to the
# real IPv4 handler. For a fragment it returns DONT_PROCESS_OR_FREE, capture has
# the packet now, so the script can't read it and returning DONT_PROCESS anyway
# must not have capture free it. A get that didn't raise makes every later packet
# CORRUPT, but the 42 byte one, which leaves the test without the 10.0.0.1 session.
#
# The 42 byte packet is set to v6 after it is decoded, capture would read its
# addresses past the end, so it has to be marked corrupt instead.

bad = False


def ether_cb(batch, packet, data, length):
    global bad
    # The short packet is still sent on, the offsets check doesn't depend on the take
    if bad and arkime_packet.get(packet, "pktlen") != 42:
        return arkime_packet.CORRUPT

    rc = arkime_packet.run_ethernet_cb(batch, packet, data, 0x0800, "pyown")
    if rc == arkime_packet.DONT_PROCESS_OR_FREE:
        try:
            arkime_packet.get(packet, "pktlen")
            bad = True
        except RuntimeError:
            pass
        # Wrong on purpose, capture keeps the packet it took
        return arkime_packet.DONT_PROCESS

    if rc == arkime_packet.DO_PROCESS and arkime_packet.get(packet, "pktlen") == 42:
        arkime_packet.set(packet, "v6", 1)
    return rc


arkime_packet.set_ethernet_cb(0x88B5, ether_cb)
