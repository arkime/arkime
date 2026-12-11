# Test python
use lib ".";
use ArkimeTest;
use Test::More tests => 30;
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

### Session callbacks
my $out = runCapture("pythontest.py", "pcap/aerospike.pcap");

#diag Dumper($out->{sessions3}->[0]->{body});

is($out->{sessions3}->[0]->{body}->{test}->{python}->[0], "my value");
is($out->{sessions3}->[0]->{body}->{http}->{statuscode}->[0], 12345);

### Packet callbacks - a callback returning a non-int (None) must not turn
### into ArkimePacketRC -1, which dropped the packet and did an out of
### bounds packetStats write.
$out = runCapture("pythonpacketcb.py", "pcap/python-packet-cb.pcap");

is(scalar @{$out->{sessions3}}, 1, "one session");
is($out->{sessions3}->[0]->{body}->{network}->{packets}, 4, "all 4 packets processed");
is($out->{sessions3}->[0]->{body}->{source}->{packets}, 4, "all 4 src packets");

### Session parser free - registering a per-session closure parser must not
### crash in Py_DECREF/func_dealloc when the session is freed without a
### current Python thread state.
$out = runCapture("pythongilrepro.py", "pcap/http-301-get.pcap");

is(scalar @{$out->{sessions3}}, 1, "closure parser: one session, no crash");
ok((grep { $_ eq "pygilrepro" } @{$out->{sessions3}->[0]->{body}->{protocol}}), "closure parser: classifier ran");

### Packet callbacks - a callback that runs inside itself, like it does for a
### nested encapsulation, must not try to take the thread state it already has.
$out = runCapture("pythonnestedcb.py", "pcap/python-packet-cb.pcap");

is(scalar @{$out->{sessions3}}, 1, "nested callback: one session, no abort");
is($out->{sessions3}->[0]->{body}->{network}->{packets}, 4, "nested callback: all 4 packets processed");

### A script that fails to load is logged and capture carries on, debug output doesn't get in the way
$out = runCapture("pythonbad.py --debug", "pcap/python-packet-cb.pcap");

is(scalar @{$out->{sessions3}}, 1, "failed load: capture still makes the session");

### The whole API - apitest.py records what every callback sees in each session.
### lua.t runs the same script written in lua and expects the same results.
my ($port, $pid) = ArkimeTest::startEchoServer();
$ENV{ARKIME_TEST_HTTP_PORT} = $port;

# The script writes to this file each time the state it kept with a session is freed
my (undef, $freedFile) = tempfile("apitestXXXXXX", TMPDIR => 1, UNLINK => 1);
$ENV{ARKIME_TEST_FREED_FILE} = $freedFile;
$out = runCapture("apitest.py", "pcap/script-api.pcap -r pcap/smtp-starttls.pcap -r pcap/python-packet-cb.pcap -r pcap/sctp-www.pcap -r pcap/socks-http-example.pcap -r pcap/wireshark-sip-rtp-magicjack.pcap -r pcap/SNMPv2c_get_requests.pcap -r pcap/dns-udp.pcap -r pcap/v6-http.pcap -r pcap/http-xff.pcap");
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
eq_or_diff($http->{network}->{vlan}->{id}, [77], "api: packet set reaches the session");
