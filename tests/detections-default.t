# Copyright Andy Wick
# SPDX-License-Identifier: Apache-2.0
#
# Test the default detections in capture/detections/default, installed in share/detections.
# pcap/arkime_detections_synthetic.pcap, written by gen/gen_detections_synthetic.py, has the traffic the other test pcaps don't.
use lib ".";
use ArkimeTest;
use Test::More tests => 27;
use Test::Differences;
use JSON;
use File::Temp qw(tempdir);
use strict;

my $dir = tempdir(CLEANUP => 1);
my $defaultDir = "../capture/detections/default";

sub runCapture {
    my ($opts, $pcap) = @_;
    my $input = `../capture/capture -c config.test.ini -n test --regressionTests --tests -o plugins= $opts -r $pcap 2>&1 1>/dev/null | grep -vE '^[A-Z][a-z]{2} [ 0-9]{2} [0-9:]{8} ' | ./tests.pl --fix`;
    my $out;
    eval {
        $out = from_json($input, {relaxed => 1});
        1;
    } or do {
        diag("JSON Parse Error: $@");
        diag(substr($input, 0, 5000));
        exit 1;
    };
    return $out;
}

# Each session and the default detections raised on it
sub sessionRules {
    my ($out) = @_;
    return [map {
        my $b = $_->{body};
        "$b->{source}->{ip} -> $b->{destination}->{ip}:$b->{destination}->{port} " . join(",", map { $_->{rule} } @{$b->{detection} // []})
    } @{$out->{sessions3}}];
}

# The rule of each detection record
sub recordRules {
    my ($out) = @_;
    return [sort map { $_->{body}->{rule}->{id} } @{$out->{detections}}];
}

my $default = "-o detectionsDir=$defaultDir";

### Traffic the other test pcaps don't have
my $pcap = "pcap/arkime_detections_synthetic.pcap";
my $out = runCapture($default, $pcap);
my $synthetic = recordRules($out);
my %definition = map { ($_->{body}->{rule}->{id} => $_->{body}->{rule}->{definition}) } @{$out->{detections}};
eq_or_diff([@definition{qw(arkime.smb1 arkime.smb-to-internet)}],
           ['smb.dialect == "NT LM 0.12"', 'protocols == smb && ip.src == $internal && ip.dst != $internal'], "records carry the rule definition");
eq_or_diff(sessionRules($out), [
    "198.51.100.7 -> 10.20.0.5:445 arkime.exposed-remote-access",
    "198.51.100.8 -> 10.20.0.6:3389 arkime.exposed-remote-access",
    "198.51.100.9 -> 10.20.0.6:443 ",
    "198.51.100.9 -> 10.20.0.6:443 ",
    "10.20.0.9 -> 10.20.0.5:445 ",
    "10.20.0.9 -> 203.0.113.9:445 arkime.smb-to-internet",
    "10.20.0.9 -> 203.0.113.5:80 ",
    "10.20.0.9 -> 203.0.113.6:80 ",
    "10.20.0.9 -> 203.0.113.5:80 ",
    "10.20.0.10 -> 203.0.113.10:80 ",
    "10.20.0.10 -> 203.0.113.11:80 ",
    "10.20.0.10 -> 203.0.113.11:80 ",
    "10.20.0.10 -> 10.20.0.40:80 ",
    "10.20.0.11 -> 10.20.0.1:53 arkime.remote-access-service",
    "10.20.0.11 -> 10.20.0.1:53 ",
    "10.20.0.12 -> 203.0.113.7:80 arkime.remote-access-service",
    "10.20.0.12 -> 203.0.113.8:80 ",
    "10.20.0.21 -> 10.20.0.5:445 arkime.remote-execution",
    "10.20.0.22 -> 10.20.0.5:445 arkime.auth-coercion",
    "10.20.0.23 -> 10.20.0.5:445 arkime.remote-execution",
    "10.20.0.24 -> 10.20.0.5:445 ",
    "10.20.0.25 -> 10.20.0.5:445 ",
    "10.20.0.26 -> 10.20.0.5:445 arkime.remote-execution",
    "10.20.0.27 -> 10.20.0.5:445 ",
    "10.20.0.28 -> 10.20.0.5:445 ",
    "10.20.0.29 -> 10.20.0.5:445 arkime.remote-execution",
    "10.20.0.30 -> 10.20.0.5:445 ",
    "10.20.0.31 -> 10.20.0.32:80 arkime.cleartext-credentials",
    "10.20.0.33 -> 10.20.0.5:445 arkime.smb1",
    "10.20.0.35 -> 203.0.113.21:50050 arkime.cobaltstrike-cert",
    "10.20.0.36 -> 203.0.113.22:443 arkime.compromised-ca",
    "10.20.0.37 -> 203.0.113.23:443 arkime.compromised-ca",
], "generated: each default detection and its near misses, not probes the server doesn't answer");
eq_or_diff(recordRules($out), [qw(arkime.auth-coercion arkime.cleartext-credentials arkime.cobaltstrike-cert arkime.compromised-ca arkime.compromised-ca arkime.exposed-remote-access arkime.exposed-remote-access arkime.remote-access-service arkime.remote-access-service arkime.remote-execution arkime.remote-execution arkime.remote-execution arkime.remote-execution arkime.smb-to-internet arkime.smb1)], "generated: one record for each server or client");
open(my $rin, '<', "$defaultDir/arkime.rules.yml") or die;
my %ids = map { /^\s+id: (\S+)/ ? ($1 => 1) : () } <$rin>;
close($rin);
my %fired = map { ($_ => 1) } @{recordRules($out)};
eq_or_diff([sort keys %fired], [sort keys %ids], "generated: sets off every default detection");
my %pipes = map { ($_->{body}->{source}->{ip} => join(" ", @{$_->{body}->{dcerpc}->{interface} // []}, @{$_->{body}->{dcerpc}->{call} // []}, @{$_->{body}->{tags} // []})) } grep { $_->{body}->{destination}->{port} == 445 } @{$out->{sessions3}};
eq_or_diff([@pipes{qw(10.20.0.21 10.20.0.22 10.20.0.23 10.20.0.24 10.20.0.25 10.20.0.26 10.20.0.27 10.20.0.28 10.20.0.29)}],
    ["svcctl svcctl:12", "efsrpc efsrpc:0", "atsvc atsvc:0", "srvsvc", "lsarpc svcctl lsarpc:44 svcctl:15", "svcctl svcctl:12", "", "", "srvsvc svcctl svcctl:12"],
    "smb pipes: smb2 write and transceive, smb1 raw write and transaction, not writes to files on other shares or other ioctls, each pipe's calls apart, " .
    "writes on a tree whose connect wasn't seen, not a data tree connected with a reused MID or another login's tree id, a ninth context");
my %confirmed = map { ($_->{body}->{source}->{ip} => join(" ", sort @{$_->{body}->{protocolConfirmed} // []})) } grep { $_->{body}->{destination}->{port} == 445 } @{$out->{sessions3}};
eq_or_diff([@confirmed{qw(10.20.0.21 10.20.0.22 10.20.0.23 10.20.0.30)}], ["dcerpc smb", "smb", "dcerpc smb", "dcerpc smb"],
    "smb pipes: dcerpc is confirmed by a reply over an smb2 ioctl, smb1 transaction or smb1 read, not by writes alone");
my ($exposed) = grep { $_->{body}->{rule}->{id} eq "arkime.exposed-remote-access" } @{$out->{detections}};
eq_or_diff([$exposed->{body}->{arkime}->{severity}, $exposed->{body}->{arkime}->{scope}], ["high", "dst"], "generated: exposed remote access is high and about the server");

### The test pcaps
eq_or_diff(recordRules(runCapture($default, "pcap/smb-smb1-ascii.pcap")), ["arkime.smb1"], "smb1");
eq_or_diff(recordRules(runCapture($default, "pcap/wireshark-smb-on-windows10.pcap")), ["arkime.smb1"], "smb1 between smb2 and smb3 sessions");
eq_or_diff(recordRules(runCapture($default, "pcap/http-basicauth.pcap")), ["arkime.cleartext-credentials"], "cleartext: http basic");
eq_or_diff(recordRules(runCapture($default, "pcap/ldap-simpleauth.pcap")), ["arkime.cleartext-credentials"], "cleartext: ldap simple bind");
eq_or_diff(recordRules(runCapture($default, "pcap/ftp.pcap")), [], "cleartext: not anonymous ftp");
eq_or_diff(recordRules(runCapture($default, "pcap/ntlm_synthetic.pcap")), [], "cleartext: not ntlm logins over pop3 and imap");
eq_or_diff(recordRules(runCapture($default, "pcap/dcerpc_synthetic.pcap")), [qw(arkime.auth-coercion arkime.auth-coercion arkime.remote-execution)], "dcerpc: atsvc NetrJobAdd, efsrpc and efsr");

$out = runCapture($default, "pcap/arkime_synthetic.pcap");
my %users = map { ($_->{body}->{source}->{ip} => $_->{body}->{user}) } grep { grep { $_->{rule} eq "arkime.cleartext-credentials" } @{$_->{body}->{detection} // []} } @{$out->{sessions3}};
ok(!grep({ grep { $_ eq "anonymous" } @{$_ // []} } values %users), "cleartext: not anonymous ftp in arkime_synthetic");
is(scalar(grep { $_ eq "arkime.cleartext-credentials" } @{recordRules($out)}), 15, "cleartext: http basic, ldap, ftp and pop3 logins in arkime_synthetic");

### The Cobalt Strike certificate hash, with the certificate of a test pcap since none has Cobalt Strike
open(my $in, '<', "$defaultDir/arkime.rules.yml") or die;
my $rules = do { local $/; <$in> };
close($in);
like($rules, qr/cert\.sha256 == 87f2085c32b6a2cc709b365f55873e207a9caa10bffecf2fd16d3cf9d94d390c/, "cobalt strike: the sha256 Elastic publishes");
mkdir("$dir/cobaltstrike");
$rules =~ s/87f2085c32b6a2cc709b365f55873e207a9caa10bffecf2fd16d3cf9d94d390c/0270c49323ab28ff8690792b713737e1e639a7ec2c03f28db20aaa6ba956fe38/;
open(my $outf, '>', "$dir/cobaltstrike/arkime.rules.yml") or die;
print $outf $rules;
close($outf);
$out = runCapture("-o detectionsDir=$dir/cobaltstrike", "pcap/https-generalizedtime.pcap");
eq_or_diff(recordRules($out), ["arkime.cobaltstrike-cert"], "cobalt strike: matches its certificate");
my ($tlsSession) = grep { @{$_->{body}->{detection} // []} } @{$out->{sessions3}};
is($tlsSession->{body}->{destination}->{port}, 443, "cobalt strike: on the tls session");
eq_or_diff(recordRules(runCapture($default, "pcap/https-generalizedtime.pcap")), [], "cobalt strike: not other certificates");

### Compromised CA, the hashes match eMudhra's real intermediate and the names a leaf it issued
open($in, '<', "$defaultDir/arkime.rules.yml") or die;
my $caRules = do { local $/; <$in> };
close($in);
my $hashOnly = $caRules;
is(($hashOnly =~ s/\] \|\|\n\s+cert\.subject\.cn == \[[^\]]*\] \|\|\n\s+cert\.issuer\.cn == \[[^\]]*\]/]/), 1, "compromised ca: hash only copy");
my $namesOnly = $caRules;
is(($namesOnly =~ s/cert\.sha256 == \[[0-9a-f,\s]*\] \|\|\n\s+//), 1, "compromised ca: names only copy");
for my $copy (["hash", $hashOnly], ["names", $namesOnly]) {
    mkdir("$dir/ca-$copy->[0]");
    open($outf, '>', "$dir/ca-$copy->[0]/arkime.rules.yml") or die;
    print $outf $copy->[1];
    close($outf);
}
my @caSessions = grep { /^10\.20\.0\.3[67] / } @{sessionRules(runCapture("-o detectionsDir=$dir/ca-hash", $pcap))};
eq_or_diff(\@caSessions, ["10.20.0.36 -> 203.0.113.22:443 ", "10.20.0.37 -> 203.0.113.23:443 arkime.compromised-ca"], "compromised ca: the hash matches the real intermediate, not the leaf");
@caSessions = grep { /^10\.20\.0\.3[67] / } @{sessionRules(runCapture("-o detectionsDir=$dir/ca-names", $pcap))};
eq_or_diff(\@caSessions, ["10.20.0.36 -> 203.0.113.22:443 arkime.compromised-ca", "10.20.0.37 -> 203.0.113.23:443 arkime.compromised-ca"], "compromised ca: the issuer name matches a leaf sent without its intermediate");

### Uncommenting the default rules in detections.tuning.yml.sample turns them all off
open($in, '<', "../release/detections.tuning.yml.sample") or die;
my $tuning = do { local $/; <$in> };
close($in);
my $uncommented = ($tuning =~ s/^  # (- id: arkime\.\S+ +#)/  $1/mg);
is($uncommented, scalar(keys %ids), "tuning sample: an entry for each default rule");
open($outf, '>', "$dir/tuning.yml") or die;
print $outf $tuning;
close($outf);
is(scalar @{runCapture("$default -o detectionsTuning=$dir/tuning.yml", $pcap)->{detections}}, 0, "tuning sample: off");

### Nothing else fires on the test pcaps
system("../capture/capture -c config.test.ini -n test --regressionTests --tests -o plugins= $default -o detectionsFile=$dir/all.eve -R pcap > /dev/null 2>&1");
my %counts;
open($in, '<', "$dir/all.eve") or die;
while (my $line = <$in>) {
    $counts{from_json($line)->{arkime}->{rule}}++;
}
close($in);
my %expected = (
    "arkime.auth-coercion" => 2,
    "arkime.cleartext-credentials" => 18,
    "arkime.remote-execution" => 1,
    "arkime.smb1" => 4,
);
$expected{$_}++ for @{$synthetic};
eq_or_diff(\%counts, \%expected, "all test pcaps: only the expected detections, and arkime_detections_synthetic's");
