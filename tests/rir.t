# Test loading the RIR file and how RIR names are saved. Runs capture in --tests mode, no Elasticsearch.
# Copyright Andy Wick
use lib ".";
use ArkimeTest;
use Test::More tests => 34;
use File::Temp qw(tempdir);
use JSON;
use strict;

my $dir = tempdir("arkime-rir-XXXXXX", TMPDIR => 1, CLEANUP => 1);

sub writeFile {
    my ($name, $data) = @_;
    open(my $fh, '>', "$dir/$name") or die $!;
    print $fh $data;
    close($fh);
    return "$dir/$name";
}

# Returns the sessions of the pcap and what capture logged
sub run {
    my ($pcap, $args) = @_;
    my $out = `../capture/capture --tests -c config.test.ini -n test $args -r pcap/$pcap.pcap 2>&1 1>$dir/log`;
    my $log = `cat $dir/log`;
    my $json = eval { from_json($out, {relaxed => 1}) };
    ok(defined $json, "$pcap: valid json") or diag($@);
    return ($json->{sessions3} // [], "$out$log");
}

# Every value of the named key, anywhere in the sessions
sub values_of {
    my ($data, $name) = @_;
    return map { values_of($_, $name) } @{$data} if (ref($data) eq "ARRAY");
    return () if (ref($data) ne "HASH");
    return map { ($_ eq $name ? (ref($data->{$_}) eq "ARRAY" ? @{$data->{$_}} : $data->{$_}) : ()), values_of($data->{$_}, $name) } sort keys %{$data};
}

my @pcaps = (["dns-flags0110", "srcRIR"], ["dns-flags0110", "RIR"], ["dns-mx", "nameserverRIR"], ["turn", "xorMappedRIR"], ["socks-http-pass", "RIR"]);

#### Names from the file, every ip has the same one
sub csv {
    my ($name) = @_;
    return "Prefix,Designation,Date,WHOIS,RDAP,Status [1],Note\n" . join("", map { sprintf("%03d/8,TEST,2010-01,whois.%s.net,,ALLOCATED,\n", $_, $name) } (0..255));
}

my $good = writeFile("good.csv", csv("my-rir_1"));
foreach my $p (@pcaps) {
    my ($sessions) = run($p->[0], "-o rirFile=$good");
    my @rirs = grep { $_ ne "" } values_of($sessions, $p->[1]);
    ok(scalar(@rirs) > 0 && !(grep { $_ ne "MY-RIR_1" } @rirs), "$p->[1]: from the file") or diag(join(",", @rirs));
}

my $bad = writeFile("bad.csv", csv('x","INJECTED":"yes'));
foreach my $p (@pcaps) {
    my ($sessions, $log) = run($p->[0], "-o rirFile=$bad");
    my @rirs = grep { $_ ne "" && $_ ne "TEST" } values_of($sessions, $p->[1]);
    is(scalar(@rirs) + scalar(values_of($sessions, "INJECTED")), 0, "$p->[1]: invalid name ignored");
}

#### Names from override-ips have the same rule as the file, they are saved as is
my $override = writeFile("override.ini", "[override-ips]\n0.0.0.0/0=rir:My-Override_1\n");
foreach my $p (@pcaps) {
    my ($sessions) = run($p->[0], "-o 'overrideIpsFiles=$override'");
    my @rirs = grep { $_ ne "" && $_ ne "TEST" } values_of($sessions, $p->[1]);
    ok(scalar(@rirs) > 0 && !(grep { $_ ne "My-Override_1" } @rirs), "$p->[1]: override name") or diag(join(",", @rirs));
}

# An invalid override name is a config error
my $badOverride = writeFile("badoverride.ini", "[override-ips]\n0.0.0.0/0=rir:A\",\"INJECTED\":\"yes\n");
my $badOut = `../capture/capture --tests -c config.test.ini -n test -o 'overrideIpsFiles=$badOverride' -r pcap/dns-mx.pcap 2>&1`;
like($badOut, qr/override-ips rir can only have up to 32 letters, numbers, spaces, - and _/, "invalid override name refused");

# A space is fine, an existing override like RIPE NCC keeps working
my $spaceOverride = writeFile("spaceoverride.ini", "[override-ips]\n0.0.0.0/0=rir:RIPE NCC\n");
my ($spaceSessions) = run("dns-mx", "-o 'overrideIpsFiles=$spaceOverride'");
my @spaceRirs = grep { $_ ne "" && $_ ne "TEST" } values_of($spaceSessions, "nameserverRIR");
ok(scalar(@spaceRirs) > 0 && !(grep { $_ ne "RIPE NCC" } @spaceRirs), "override name with a space") or diag(join(",", @spaceRirs));

# Over 32 characters is refused too
my $longOverride = writeFile("longoverride.ini", "[override-ips]\n0.0.0.0/0=rir:" . ("A" x 33) . "\n");
my $longOut = `../capture/capture --tests -c config.test.ini -n test -o 'overrideIpsFiles=$longOverride' -r pcap/dns-mx.pcap 2>&1`;
like($longOut, qr/override-ips rir can only have up to 32/, "override name over 32 characters refused");
