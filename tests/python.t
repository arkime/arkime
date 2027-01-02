# Test python
use lib ".";
use ArkimeTest;
use Test::More tests => 65;
use Test::Differences;
use Data::Dumper;
use JSON;
use File::Temp qw(tempfile);
use strict;

sub runCapture {
    my ($plugin, $pcap) = @_;

    my $cmd = "../capture/capture -c config.test.ini -n test --regressionTests --tests -o disablePython=false -o plugins=$plugin -r $pcap 2>&1 1>/dev/null | ./tests.pl --fix";
    # diag $cmd;

    my $input = `$cmd`;
    # diag $input;

    my $out;

    eval {
        $out = from_json($input, {relaxed => 1});
        1;
    } or do {
        my $e = $@;
        # diag so it shows in the harness output, the start is where a sanitizer report would be
        diag("JSON Parse Error: $e");
        diag(substr($input, 0, 5000));
        exit 1;
    };
    return $out;
}

# The session from this source port
sub portSession {
    my ($out, $port) = @_;
    # An empty session when it's missing or capture died, so one failure doesn't end the file
    my @sessions = grep { ($_->{body}->{source}->{port} // 0) == $port } @{($out // {})->{sessions3} // []};
    return $sessions[0] ? $sessions[0]->{body} : {};
}

### Session callbacks
my $out = runCapture("pythontest.py", "pcap/aerospike.pcap");

#diag Dumper($out->{sessions3}->[0]->{body});

is($out->{sessions3}->[0]->{body}->{test}->{python}->[0], "my value");
is($out->{sessions3}->[0]->{body}->{http}->{statuscode}->[0], 12345);

### Packet callbacks - a callback returning a non-int (None) must not turn
### into ArkimePacketRC -1, which dropped the packet and did an out of
### bounds packetStats write.
$out = runCapture("pythonpacketcb.py", "pcap/python-packet-cb_synthetic.pcap");

is(scalar @{$out->{sessions3}}, 3, "three sessions");
is(portSession($out, 12345)->{network}->{packets}, 4, "all 4 packets processed");
is(portSession($out, 12345)->{source}->{packets}, 4, "all 4 src packets");

### Packet callbacks - a fragment the IPv4 handler took belongs to capture, the script can't
### read it or have it freed, and offsets set after the decode must stay inside the packet
$out = runCapture("pythonpacketown.py", "pcap/python-packet-cb_synthetic.pcap");

is(portSession($out, 12345)->{network}->{packets}, 4, "taken packet: get raised, later packets processed");
is(portSession($out, 3333)->{client}->{bytes}, 40, "taken packet: the fragments still reassemble");
ok(!%{portSession($out, 1111)} && @{$out->{sessions3} // []}, "v6 set on a short packet: marked corrupt, not read past its end");

### Session parser free - registering a per-session closure parser must not
### crash in Py_DECREF/func_dealloc when the session is freed without a
### current Python thread state.
$out = runCapture("pythongilrepro.py", "pcap/http-301-get.pcap");

is(scalar @{$out->{sessions3}}, 1, "closure parser: one session, no crash");
ok((grep { $_ eq "pygilrepro" } @{$out->{sessions3}->[0]->{body}->{protocol}}), "closure parser: classifier ran");

### Packet callbacks - a callback that runs inside itself, like it does for a
### nested encapsulation, must not try to take the thread state it already has.
$out = runCapture("pythonnestedcb.py", "pcap/python-packet-cb_synthetic.pcap");

is(scalar @{$out->{sessions3}}, 3, "nested callback: three sessions, no abort");
is(portSession($out, 12345)->{network}->{packets}, 4, "nested callback: all 4 packets processed");

### The 33rd http callback of a kind stops the script in every interpreter, not just the first,
### so no packet thread calls a callback its interpreter never registered
my $httpMax = `../capture/capture -c config.test.ini -n test --regressionTests --tests -o disablePython=false -o plugins=pythonhttpmax.py -o packetThreads=4 -r pcap/arkime_synthetic.pcap 2>&1 1>/dev/null`;
is($?, 0, "http callback limit: capture exits cleanly");
unlike($httpMax, qr/"pyhttpmax"/, "http callback limit: no interpreter registered what comes after");

### A server freed while a request waits fails the request instead of being freed under it,
### and freeing it again is logged instead of freeing it twice. One server in each interpreter.
{
    my ($port, $pid) = ArkimeTest::startEchoServer();
    local $ENV{ARKIME_TEST_HTTP_PORT} = $port;
    my $freed = `../capture/capture -c config.test.ini -n test --regressionTests --tests -o disablePython=false -o plugins=pythonhttpfree.py -r pcap/http-301-get.pcap 2>&1`;
    my $rc = $?;
    kill('TERM', $pid);
    waitpid($pid, 0);
    is($rc, 0, "free_server: capture exits cleanly");
    is(scalar(() = $freed =~ /pyhttpfree answered 0/g), 2, "free_server: a waiting request fails");
    is(scalar(() = $freed =~ /Not freeing an http server that was already freed/g), 2, "free_server: a second free is logged");
}

### A script that fails to load is logged and capture carries on, debug output doesn't get in the way
$out = runCapture("pythonbad.py --debug", "pcap/python-packet-cb_synthetic.pcap");

is(scalar @{$out->{sessions3}}, 1, "failed load: capture still makes the session");

### The whole API - apitest.py records what every callback sees in each session.
### lua.t runs the same script written in lua and expects the same results.
my ($port, $pid) = ArkimeTest::startEchoServer();
$ENV{ARKIME_TEST_HTTP_PORT} = $port;

# The script writes to this file each time the state it kept with a session is freed
my (undef, $freedFile) = tempfile("apitestXXXXXX", TMPDIR => 1, UNLINK => 1);
$ENV{ARKIME_TEST_FREED_FILE} = $freedFile;
$out = runCapture("apitest.py", "pcap/script-api_synthetic.pcap -r pcap/smtp-starttls.pcap -r pcap/python-packet-cb_synthetic.pcap -r pcap/sctp-www.pcap -r pcap/socks-http-example.pcap -r pcap/wireshark-sip-rtp-magicjack.pcap -r pcap/SNMPv2c_get_requests.pcap -r pcap/dns-udp.pcap -r pcap/v6-http.pcap -r pcap/http-xff.pcap");
kill('TERM', $pid);
waitpid($pid, 0);
delete $ENV{ARKIME_TEST_FREED_FILE};

ok(-s $freedFile, "api: session state is freed with the session");

my $expected = do {
    local $/;
    open(my $fh, '<', "plugins/apitest.expected.json") or die "Can't open plugins/apitest.expected.json: $!";
    from_json(<$fh>);
};
my %bodies = map { ($_->{body}->{source}->{port} // 0) => $_->{body} } @{$out->{sessions3}};

# Python only, a callback that is a callable without a name
foreach my $name (qw(http smtp udp sctp)) {
    $expected->{$name}->{api} = [sort @{$expected->{$name}->{api}}, "python.partial=bound"];
}

foreach my $name (sort keys %{$expected}) {
    my $body = $bodies{$expected->{$name}->{port}};

    # The sessions of the extra pcaps are only there for the kinds of fields get can read
    if ($expected->{$name}->{has}) {
        my %got = map { $_ => 1 } @{$body->{test}->{api}};
        eq_or_diff([grep { !$got{$_} } @{$expected->{$name}->{has}}], [], "api: $name session fields");
        next;
    }

    eq_or_diff([sort @{$body->{test}->{api}}], $expected->{$name}->{api}, "api: $name session callbacks");
    eq_or_diff([sort { $a <=> $b } @{$body->{test}->{apiint}}], $expected->{$name}->{apiint}, "api: $name session ints");
}

my $http = $bodies{$expected->{http}->{port}};
ok((grep { $_ eq "apitest" } @{$http->{tags}}), "api: add_tag");
ok((grep { $_ eq "apitest" } @{$http->{protocol}}), "api: add_protocol");
eq_or_diff([grep { $_ eq "apiconfirm" } @{$http->{protocol}}, @{$http->{protocolConfirmed}}], ["apiconfirm", "apiconfirm"], "api: confirm_protocol");
eq_or_diff($http->{network}->{vlan}->{id}, [77], "api: packet set reaches the session");

### Events - handlers get the event's arguments in order, a filter is checked before python is
### called, state is kept with the session, and a request and its response
### have the same num.  The second script reuses a function name of the first.
$out = runCapture("'pythonevents.py;pythonevents2.py'", "pcap/http-301-get.pcap");

is(scalar @{$out->{sessions3}}, 1, "events: one session");
eq_or_diff([sort @{$out->{sessions3}->[0]->{body}->{test}->{pyevent}}],
    ["bound GET", "done 1 301 headers=1 internal=True,True", "everything 301 Moved Permanently 1.1 1", "header Location https://www.github.com/", "partial 6", "request 1 GET / www.github.com 1.1", "response 1 301 Moved Permanently", "second /", "syn 0 65535 bytes 24 2", "syn 1 14240 bytes 20 2"],
    "events: request, response, filtered header, done, syn options as bytes, a second script, a bound method and a partial");

### HTTP/2 fires the same http events as HTTP/1, a request and its response have the stream's num
$out = runCapture("pythonevents.py", "pcap/iis2bleed-h2c_synthetic.pcap");
my ($h2) = grep { $_->{body}->{source}->{port} == 50100 } @{$out->{sessions3}};
eq_or_diff([sort grep { !/^syn/ } @{$h2->{body}->{test}->{pyevent}}],
    ["done 1 200 headers=0 internal=True,True", "done 2 200 headers=0 internal=True,True", "done 3 404 headers=0 internal=True,True",
     "done 4 404 headers=0 internal=True,True", "done 5 206 headers=0 internal=True,True", "done 6 206 headers=0 internal=True,True",
     "everything 200  2 1", "everything 200  2 2", "everything 206  2 5", "everything 206  2 6", "everything 404  2 3", "everything 404  2 4",
     "request 1 GET /assets/logo.png iis.example 2", "request 2 GET /assets/logo.png iis.example 2", "request 3 GET /WEB~1.CON iis.example 2",
     "request 4 GET /WEB~1.CON iis.example 2", "request 5 GET /assets/logo.png iis.example 2", "request 6 GET /assets/logo.png iis.example 2",
     "response 1 200 ", "response 2 200 ", "response 3 404 ", "response 4 404 ", "response 5 206 ", "response 6 206 "],
    "events: http2 requests, responses and done");

### iis2bleed.py, the same rules as the shipped capture/detections/samples/iis2bleed.c
$out = runCapture("../detections/samples/iis2bleed.py", "pcap/iis2bleed-h2c_synthetic.pcap");
my %ports = map { $_->{body}->{source}->{port} => $_->{body} } @{$out->{sessions3}};
eq_or_diff([sort map { $_->{rule} } @{$ports{50100}->{detection}}],
    ["iis2bleed.config-shortname", "iis2bleed.inverted-range", "iis2bleed.inverted-range", "iis2bleed.multipart-206", "iis2bleed.open-ranges", "iis2bleed.probe-then-206", "iis2bleed.shortname"],
    "iis2bleed.py: every rule on the http2 session, inverted-range once for each of its two records");
eq_or_diff([sort map { $_->{rule} } @{$ports{50101}->{detection}}], ["iis2bleed.inverted-range", "iis2bleed.open-ranges"],
    "iis2bleed.py: http1 isn't vulnerable, so only the ranges and the inverted part");
my %ir;
push @{$ir{($_->{body}->{source}->{port} // 0) . " " . $_->{body}->{rule}->{id}}}, $_->{body} foreach (@{$out->{detections}});
eq_or_diff([sort map { $_->{arkime}->{evidence}->{part} // 0 } @{$ir{"50100 iis2bleed.inverted-range"}}], [0, 2], "iis2bleed.py: http2 single range and multipart part");
is($ir{"50101 iis2bleed.inverted-range"}->[0]->{arkime}->{evidence}->{writeup_shape}, 1, "iis2bleed.py: http1 inverted part has the write-up shape");
is($ir{"50100 iis2bleed.shortname"}->[0]->{arkime}->{identifier}, "WEB~1.CON", "iis2bleed.py: short name");
eq_or_diff([map { $ports{$_}->{detection} ? [map { $_->{rule} } @{$ports{$_}->{detection}}] : undef } (50102, 50103, 50104)], [["iis2bleed.probe-then-206"], undef, undef],
    "iis2bleed.py: probes are remembered for 10 minutes, only for the client that probed");
eq_or_diff([$ports{50110}->{detection}, [sort map { $_->{rule} } @{$ports{50111}->{detection}}]], [undef, ["iis2bleed.config-shortname", "iis2bleed.shortname"]],
    "iis2bleed.py: a Range closed past the first 96 characters, and the longest short name, like iis2bleed.c");

### Detections - a rule raised with evidence and an identifier, a shared counter, and the
### tls, dns and session.close events
$out = runCapture("pythondetect.py", "pcap/https2-301-get.pcap");
my $body = $out->{sessions3}->[0]->{body};
eq_or_diff([sort @{$body->{test}->{pydetect}}],
    ["certificate digicert high assurance ev ca-1 digicert high assurance ev root ca ca=1 subjects=2",
     "certificate github.com digicert high assurance ev ca-1 ca=0 subjects=1",
     "close reset 1 late=false", "server_hello TLSv1 TLS_RSA_WITH_RC4_128_SHA"],
    "detections: tls events, counters and close");
eq_or_diff([sort map { "$_->{rule} $_->{severity}" } @{$body->{detection}}], ["test.py-cert 1", "test.py-cert 1", "test.py-close 3"], "detections: session rules, one per record, each with its severity");
is($body->{detectionCnt}, 3, "detections: one entry per record");
my %det = map { ($_->{body}->{arkime}->{identifier} // "close") => $_->{body} } @{$out->{detections}};
eq_or_diff([sort keys %det], ["close", "digicert high assurance ev ca-1", "github.com"], "detections: one record per identifier");
is($det{"github.com"}->{arkime}->{evidence}->{issuer}, "digicert high assurance ev ca-1", "detections: string evidence");
ok(!$det{"github.com"}->{arkime}->{evidence}->{ca} && $det{"digicert high assurance ev ca-1"}->{arkime}->{evidence}->{ca}, "detections: bool evidence");
eq_or_diff($det{"github.com"}->{vulnerability}->{id}, ["CVE-2026-0001", "CVE-2026-0002"], "detections: cve list");
is($det{close}->{arkime}->{scope}, "pair", "detections: scope");
ok((grep { $_->{rule} eq "test.py-close" && $_->{id} eq $det{close}->{event}->{id} } @{$body->{detection}}), "detections: session links the record");

$out = runCapture("pythondetect.py", "pcap/dns-mx.pcap");
eq_or_diff([sort @{$out->{sessions3}->[0]->{body}->{test}->{pydetect}}],
    ["answer mx.com MX cluster5.us.messagelabs.com 3600", "answer mx.com MX cluster5a.us.messagelabs.com 3600",
     "close none 1 late=false", "query mx.com MX QUERY", "response mx.com NOERROR 2"],
    "detections: dns events");

### A filter on an argument the event doesn't have stops capture at start up,
### not on the first matching packet, here a pcap with no dns at all
my $badarg = `../capture/capture -c config.test.ini -n test --regressionTests --tests -o disablePython=false -o plugins=pythonbadarg.py -r pcap/http-301-get.pcap 2>&1`;
like($badarg, qr/Event 'dns.query' has no argument 'qurey' to filter on, its arguments are: query_host,query_type,query_class,opcode/, "bad filter: names the event, the argument and what it has");
unlike($badarg, qr/Processing pcap/, "bad filter: stops before reading packets");

### A script that doesn't load logs python's error, not just that it didn't load
my $syntax = `../capture/capture -c config.test.ini -n test --regressionTests --tests -o disablePython=false -o plugins=pythonsyntax.py -r pcap/http-301-get.pcap 2>&1`;
like($syntax, qr/Error loading .*pythonsyntax.py.*SyntaxError/s, "syntax error: python's error is logged");

### The str a script gets for bytes that aren't utf-8 can be counted and used in a detection
$out = runCapture("pythonsurrogate.py", "pcap/http-301-get.pcap");
eq_or_diff([sort @{$out->{sessions3}->[0]->{body}->{test}->{pysurrogate} // []}], ["bad TypeError TypeError ValueError", "counts 1 2 1 1"], "surrogate: counted like the bytes");
is(scalar @{$out->{detections}}, 1, "surrogate: detection raised");
like($out->{detections}->[0]->{body}->{message}, qr/^Message caf./, "surrogate: message");
