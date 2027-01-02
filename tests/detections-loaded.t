# Test the detections tests/detections raised on the loaded pcaps
use lib ".";
use ArkimeTest;
use Test::More tests => 24;
use URI::Escape;
use strict;

### tests.pl loads the test pcaps with tests/detections, each rule's sessions are the traffic it matches.
### Other tests capture more copies without tests/detections, so the traffic is only the loaded files.
my $sigmaRule = "sigma.5f1c0a52-7d0b-4b2e-9c39-1d6a0f0b1a0";
my @loaded = (
    ["test.snmp-public", 10, "snmp.community == public"],
    ["test.telnet", 1, "protocols == telnet"],
    ["test.py-old-tls", 15, "tls.version == [TLSv1, TLSv1.1, SSLv3]"],
    ["test.lua-nxdomain", 9, "dns.status == NXDOMAIN"],
    ["${sigmaRule}1", 8, 'http.user-agent == "curl/*" && http.method == GET'],
    ["${sigmaRule}2", 1, "protocols == http && host.http == www.github.com && http.statuscode != 200"],
    ["${sigmaRule}3", 2, "host.dns == *.github.com && dns.query.type == A"],
    ["${sigmaRule}4", 7, "tls.cipher == *_RC4_* && port.dst == 443"],
);

sub sessionCount {
    my ($expression) = @_;
    return viewerGet("/api/sessions?date=-1&length=0&expression=" . uri_escape($expression))->{recordsFiltered};
}

foreach my $l (@loaded) {
    my ($rule, $count, $traffic) = @{$l};
  SKIP: {
        skip "lua plugin isn't built", 3 if ($rule =~ /lua/ && ! -f "../capture/plugins/lua.so");
        is(sessionCount("detection.rule == $rule"), $count, "loaded: $rule sessions");
        is(sessionCount("($traffic) && file == */tests/pcap/*"), $count, "loaded: $rule traffic");
        is(sessionCount("detection.rule == $rule && ($traffic)"), $count, "loaded: $rule is on that traffic");
    }
}
