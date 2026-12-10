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
plan tests => 22;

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

### The whole API - apitest.lua records what every callback sees in each session.
### python.t runs the same script written in python and expects the same results.
my ($port, $pid) = ArkimeTest::startEchoServer();
$ENV{ARKIME_TEST_HTTP_PORT} = $port;

# The script writes to this file each time the state it kept with a session is freed
my (undef, $freedFile) = tempfile("apitestXXXXXX", TMPDIR => 1, UNLINK => 1);
$ENV{ARKIME_TEST_FREED_FILE} = $freedFile;
my $out = runCapture("lua.so;apitest.lua", "pcap/script-api.pcap -r pcap/smtp-starttls.pcap -r pcap/python-packet-cb.pcap -r pcap/sctp-www.pcap -r pcap/socks-http-example.pcap -r pcap/wireshark-sip-rtp-magicjack.pcap -r pcap/SNMPv2c_get_requests.pcap -r pcap/dns-udp.pcap -r pcap/v6-http.pcap -r pcap/http-xff.pcap");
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
eq_or_diff($http->{network}->{vlan}->{id}, [77], "api: packet set reaches the session");

### The luaFiles setting loads the same script
$out = runCapture("lua.so", "pcap/python-packet-cb.pcap", "-o luaFiles=plugins/apitest.lua");
eq_or_diff([sort @{$out->{sessions3}->[0]->{body}->{test}->{api}}], $expected->{udp}->{api}, "luaFiles: udp session callbacks");

### A script that fails to load is logged and capture carries on, the same as python
$out = runCapture("lua.so;luabad.lua", "pcap/python-packet-cb.pcap");
is(scalar @{$out->{sessions3}}, 1, "failed load: capture still makes the session");
