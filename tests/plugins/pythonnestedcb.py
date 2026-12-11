import arkime_packet

# Test plugin for tests/python.t
#
# An ethernet callback for 0x88B5 that hands the frame to 0x88B5 again the
# first time, so the callback runs inside itself like it does for a nested
# encapsulation, then hands it to the real IPv4 handler. The Python thread
# state is already current for the inner call, which used to abort capture.

depth = 0


def ether_cb(batch, packet, data, length):
    global depth
    depth += 1
    try:
        if depth == 1:
            return arkime_packet.run_ethernet_cb(batch, packet, data, 0x88B5, "pynested")
        return arkime_packet.run_ethernet_cb(batch, packet, data, 0x0800, "pynested")
    finally:
        depth -= 1


arkime_packet.set_ethernet_cb(0x88B5, ether_cb)
