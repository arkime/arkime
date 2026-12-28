# Special ops from a WISE ip list, like _dontSaveSPI, only apply to the session's own ips.
# An ip the traffic claims, in X-Forwarded-For or as the Host, gets the tags and fields but
# not the special ops. The sessions are the claimed_ip section of pcap/arkime_synthetic.pcap,
# from gen/gen_arkime_synthetic.py, tests/ip.wise lists 203.0.113.99 and 203.0.113.88 with _dontSaveSPI=1.
use lib ".";
use ArkimeTest;
use Test::More tests => 6;
use URI::Escape;
use strict;

my $sessions = "file=*/pcap/arkime_synthetic.pcap&&ip.dst==10.79.0.2";

countTest(1, "date=-1&expression=" . uri_escape("$sessions&&port.src==40001&&tags==claimedwise&&ip.xff==203.0.113.99"));
countTest(1, "date=-1&expression=" . uri_escape("$sessions&&port.src==40002&&tags==claimedwise&&host.http==203.0.113.99"));
# The session's own ip is listed, so it isn't saved
countTest(2, "date=-1&expression=" . uri_escape($sessions));
