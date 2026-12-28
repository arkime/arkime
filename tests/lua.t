# Test lua
use lib ".";
use ArkimeTest;
use Test::More;
use Test::Differences;
use Data::Dumper;
use JSON;
use File::Temp qw(tempfile);
use strict;

if (! -f "../capture/plugins/lua.so") {
    plan skip_all => "lua plugin isn't built";
}
plan tests => 51;

sub runCapture {
    my ($plugins, $pcap, $extra) = @_;
    $extra //= "";

    my $cmd = "../capture/capture -c config.test.ini -n test --regressionTests --tests -o 'plugins=$plugins' $extra -r $pcap 2>&1 1>/dev/null | ./tests.pl --fix";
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

### The whole API - apitest.lua records what every callback sees in each session.
### python.t runs the same script written in python and expects the same results.
my ($port, $pid) = ArkimeTest::startEchoServer();
$ENV{ARKIME_TEST_HTTP_PORT} = $port;

# The script writes to this file each time the state it kept with a session is freed
my (undef, $freedFile) = tempfile("apitestXXXXXX", TMPDIR => 1, UNLINK => 1);
$ENV{ARKIME_TEST_FREED_FILE} = $freedFile;
my $out = runCapture("lua.so;apitest.lua", "pcap/script-api_synthetic.pcap -r pcap/smtp-starttls.pcap -r pcap/python-packet-cb_synthetic.pcap -r pcap/sctp-www.pcap -r pcap/socks-http-example.pcap -r pcap/wireshark-sip-rtp-magicjack.pcap -r pcap/SNMPv2c_get_requests.pcap -r pcap/dns-udp.pcap -r pcap/v6-http.pcap -r pcap/http-xff.pcap");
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

# Lua only, register_body_feed is the older way to get the http body, 1 is the direction
push(@{$expected->{sctp}->{api}}, "http.feed=1");
# Lua only, printing the objects and the older property names
push(@{$expected->{http}->{api}}, "lua.objects=true");

foreach my $name (sort keys %{$expected}) {
    my $body = $bodies{$expected->{$name}->{port}};

    # The sessions of the extra pcaps are only there for the kinds of fields get can read
    if ($expected->{$name}->{has}) {
        my %got = map { $_ => 1 } @{$body->{test}->{api}};
        eq_or_diff([grep { !$got{$_} } @{$expected->{$name}->{has}}], [], "api: $name session fields");
        next;
    }

    eq_or_diff([sort @{$body->{test}->{api}}], [sort @{$expected->{$name}->{api}}], "api: $name session callbacks");
    eq_or_diff([sort { $a <=> $b } @{$body->{test}->{apiint}}], $expected->{$name}->{apiint}, "api: $name session ints");
}

my $http = $bodies{$expected->{http}->{port}};
ok((grep { $_ eq "apitest" } @{$http->{tags}}), "api: add_tag");
ok((grep { $_ eq "apitest" } @{$http->{protocol}}), "api: add_protocol");
eq_or_diff([grep { $_ eq "apiconfirm" } @{$http->{protocol}}, @{$http->{protocolConfirmed}}], ["apiconfirm", "apiconfirm"], "api: confirm_protocol");
eq_or_diff($http->{network}->{vlan}->{id}, [77], "api: packet set reaches the session");

### The luaFiles setting loads the same script
$out = runCapture("lua.so", "pcap/python-packet-cb_synthetic.pcap", "-o luaFiles=plugins/apitest.lua");
eq_or_diff([sort @{portSession($out, 12345)->{test}->{api}}], $expected->{udp}->{api}, "luaFiles: udp session callbacks");

### A script that fails to load is logged and capture carries on, the same as python
$out = runCapture("lua.so;luabad.lua", "pcap/python-packet-cb_synthetic.pcap");
is(scalar @{$out->{sessions3}}, 1, "failed load: capture still makes the session");

### Packet callbacks - a fragment the IPv4 handler took belongs to capture, the script can't
### read it or have it freed, and offsets set after the decode must stay inside the packet
$out = runCapture("lua.so;luapacketown.lua", "pcap/python-packet-cb_synthetic.pcap");
is(portSession($out, 12345)->{network}->{packets}, 4, "taken packet: get raised, later packets processed");
is(portSession($out, 3333)->{client}->{bytes}, 40, "taken packet: the fragments still reassemble");
ok(!%{portSession($out, 1111)} && @{$out->{sessions3} // []}, "v6 set on a short packet: marked corrupt, not read past its end");

### Events - handlers get the event's arguments in order, a filter is checked before lua is
### called, and a request and its response have the same num
$out = runCapture("lua.so;luaevents.lua", "pcap/http-301-get.pcap");

is(scalar @{$out->{sessions3}}, 1, "events: one session");
eq_or_diff([sort @{$out->{sessions3}->[0]->{body}->{test}->{luaevent}}],
    ["done 1 301 headers=1 internal=true,true", "header Location https://www.github.com/", "request 1 GET / www.github.com 1.1", "response 1 301 Moved Permanently", "syn 0 65535 24 2", "syn 1 14240 20 2"],
    "events: request, response, filtered header, done and syn options");

### The done events have the hash, type and first file name of the body, after decompressing it
$out = runCapture("lua.so;luaevents.lua", "pcap/http-body_synthetic.pcap");
eq_or_diff([sort map { grep { /^body/ } @{$_->{body}->{test}->{luaevent}} } @{$out->{sessions3}}],
    ["body request 257 eab78178805c29a5a4d6e9745ba392fa  first.txt", "body response 25 92f5183a2550773290af3a61deae4c98  reply.txt",
     "body response 76 64ad2d0e6caec5fa0bd62dfdf833d5c2 text/html report.html"],
    "events: done events with the body");

### h2c, the upgraded request's response comes on stream 1 after the client's preface starts a
### new packet, later streams count on, and a request with no :authority has its host header
$out = runCapture("lua.so;luaevents.lua", "pcap/http-edge_synthetic.pcap");
eq_or_diff([sort grep { !/^syn/ } @{portSession($out, 42000)->{test}->{luaevent}}],
    ["done 1 101 headers=0 internal=true,true", "done 1 206 headers=0 internal=true,true", "done 2 404 headers=0 internal=true,true",
     "done 3 200 headers=0 internal=true,true", "request 1 GET /h2c h2c.example 1.1", "request 2 GET /second h2c.example 2",
     "request 3 GET /noauth noauth.example 2", "response 1 101 Switching Protocols", "response 1 206 ", "response 2 404 ", "response 3 200 "],
    "events: h2c upgrade and an http2 request with no :authority");

### Detections - a rule raised with evidence and an identifier, a shared counter, and the
### tls, dns and session.close events
$out = runCapture("lua.so;luadetect.lua", "pcap/https2-301-get.pcap");
my $body = $out->{sessions3}->[0]->{body};
eq_or_diff([sort @{$body->{test}->{luadetect}}],
    ["certificate digicert high assurance ev ca-1 digicert high assurance ev root ca ca=1 subjects=2",
     "certificate github.com digicert high assurance ev ca-1 ca=0 subjects=1",
     "close reset 1 late=false", "server_hello TLSv1 TLS_RSA_WITH_RC4_128_SHA"],
    "detections: tls events, counters and close");
eq_or_diff([sort map { "$_->{rule} $_->{severity}" } @{$body->{detection}}], ["test.lua-cert 1", "test.lua-cert 1", "test.lua-close 3"], "detections: session rules, one per record, each with its severity");
is($body->{detectionCnt}, 3, "detections: one entry per record");
my %det = map { ($_->{body}->{arkime}->{identifier} // "close") => $_->{body} } @{$out->{detections}};
eq_or_diff([sort keys %det], ["close", "digicert high assurance ev ca-1", "github.com"], "detections: one record per identifier");
is($det{"github.com"}->{arkime}->{evidence}->{issuer}, "digicert high assurance ev ca-1", "detections: string evidence");
ok(!$det{"github.com"}->{arkime}->{evidence}->{ca} && $det{"digicert high assurance ev ca-1"}->{arkime}->{evidence}->{ca}, "detections: bool evidence");
eq_or_diff($det{"github.com"}->{vulnerability}->{id}, ["CVE-2026-0001", "CVE-2026-0002"], "detections: cve list");
is($det{close}->{arkime}->{scope}, "pair", "detections: scope");
is($det{close}->{arkime}->{evidence}->{closes}, 1, "detections: evidence after a list whose __len is negative");

### Every interpreter builds a rule's spec from its table in the same order, so none redefines it
my $defineLog = `../capture/capture -c config.test.ini -n test --regressionTests --tests -o 'plugins=lua.so;luadetect.lua' -o packetThreads=4 -r pcap/https2-301-get.pcap 2>&1 1>/dev/null`;
unlike($defineLog, qr/is defined again with different options/, "detections: a table spec is the same in every interpreter");
ok((grep { $_->{rule} eq "test.lua-close" && $_->{id} eq $det{close}->{event}->{id} } @{$body->{detection}}), "detections: session links the record");

$out = runCapture("lua.so;luadetect.lua", "pcap/dns-mx.pcap");
eq_or_diff([sort @{$out->{sessions3}->[0]->{body}->{test}->{luadetect}}],
    ["answer mx.com MX cluster5.us.messagelabs.com 3600", "answer mx.com MX cluster5a.us.messagelabs.com 3600",
     "close none 1 late=false", "query mx.com MX QUERY", "response mx.com NOERROR 2"],
    "detections: dns events");

### nemesiis.lua, the NemesIIS sample, on requests with the exploit's markers and near misses
$out = runCapture("lua.so;../detections/samples/nemesiis.lua", "pcap/nemesiis_synthetic.pcap");
my %nem = map { $_->{body}->{source}->{port} => [sort map { $_->{rule} } @{$_->{body}->{detection} || []}] } @{$out->{sessions3}};
eq_or_diff(\%nem, {
    50200 => ["nemesiis.answered", "nemesiis.breakout"],
    50201 => ["nemesiis.answered", "nemesiis.breakout"],
    50202 => ["nemesiis.answered", "nemesiis.chain", "nemesiis.tool", "nemesiis.winsxs-scan"],
    50203 => [],
    50204 => []}, "nemesiis: the chain, the breakout alone, a scan, nothing for near misses or a server outside \$internal");
my %nd;
push @{$nd{($_->{body}->{source}->{port} // 0) . " " . $_->{body}->{rule}->{id}}}, $_->{body} foreach (@{$out->{detections}});
eq_or_diff($nd{"50200 nemesiis.breakout"}->[0]->{arkime}->{evidence}->{markers}, ["cookieless", "multidot", "winsxs", "backslash-dots"], "nemesiis: chain markers");
is($nd{"50201 nemesiis.breakout"}->[0]->{arkime}->{evidence}->{decode_passes}, 2, "nemesiis: double encoded");
is($nd{"50201 nemesiis.breakout"}->[0]->{arkime}->{evidence}->{quote}, "U+FF02", "nemesiis: full-width quote");
is($nd{"50200 nemesiis.answered"}->[0]->{arkime}->{evidence}->{header}, "X-Marker: arkime-test", "nemesiis: answer with a marker header, its name as sent");
is($nd{"0 nemesiis.winsxs-scan"}->[0]->{arkime}->{scope}, "pair", "nemesiis: scan is per client and server");
$out = runCapture("lua.so;../detections/samples/nemesiis.lua", "pcap/nemesiis_synthetic.pcap", "-o nemesiisAllDirections=true");
my ($ext) = grep { $_->{body}->{source}->{port} == 50204 } @{$out->{sessions3}};
eq_or_diff([sort map { $_->{rule} } @{$ext->{body}->{detection}}], ["nemesiis.answered", "nemesiis.breakout"], "nemesiis: nemesiisAllDirections looks at every server");

### A handler asking for an argument the event doesn't have stops capture at start up,
### not on the first matching packet, here a pcap with no dns at all
my $badarg = `../capture/capture -c config.test.ini -n test --regressionTests --tests -o 'plugins=lua.so;luabadarg.lua' -r pcap/http-301-get.pcap 2>&1`;
like($badarg, qr/Event 'dns.query' has no argument 'qurey' to filter on, its arguments are: query_host,query_type,query_class,opcode/, "bad filter: names the event, the argument and what it has");
unlike($badarg, qr/Processing pcap/, "bad filter: stops before reading packets");
