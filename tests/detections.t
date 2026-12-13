# Test detections raised by rules and the suricata plugin, and the detections file
use lib ".";
use ArkimeTest;
use Test::More tests => 69;
use Test::Differences;
use JSON;
use File::Temp qw(tempdir);
use URI::Escape;
use strict;

my $dir = tempdir(CLEANUP => 1);

sub runCapture {
    my ($node, $opts, $pcap) = @_;

    my $input = `../capture/capture -c config.test.ini -n $node --regressionTests --tests $opts -r $pcap 2>&1 1>/dev/null | ./tests.pl --fix`;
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

sub readLines {
    my ($file) = @_;
    open my $fh, '<', $file or return [];
    my @lines = map { from_json($_) } <$fh>;
    close $fh;
    return \@lines;
}

### A rule with detect: raises a detection, and the detections file gets the eve line
my $out = runCapture("test", "-o plugins= -o rulesFiles=detections.rules.yml -o detectionsFile=$dir/det.eve", "pcap/http-301-get.pcap");
my $body = $out->{sessions3}->[0]->{body};
is(scalar @{$out->{detections}}, 1, "rule: one detection");
my $det = $out->{detections}->[0]->{body};
is($det->{rule}->{id}, "test.redirect", "rule: id");
is($det->{rule}->{name}, "Redirect from a web server", "rule: name is the rule's");
is($det->{message}, "A web server answered with a redirect", "rule: message");
is($det->{arkime}->{scope}, "dst", "rule: scope");
ok(!exists $det->{source} && $det->{destination}->{ip} eq "192.30.252.130", "rule: dst scope only has the destination");
is($det->{event}->{severity}, 2, "rule: severity");
is($det->{triage}->{status}, "new", "rule: starts new");
eq_or_diff($body->{detection}->{id}, [$out->{detections}->[0]->{id}], "rule: session links the record");

my $eve = readLines("$dir/det.eve");
is(scalar @{$eve}, 1, "file: one line");
is($eve->[0]->{event_type}, "alert", "file: eve alert");
is($eve->[0]->{arkime}->{id}, $out->{detections}->[0]->{id}, "file: same id as the record");
is($eve->[0]->{alert}->{signature}, "Redirect from a web server", "file: signature");
is($eve->[0]->{alert}->{severity}, 2, "file: severity");

### suricata alerts become detections, one rule for each signature
open my $fh, '>', "$dir/eve.json" or die;
my $alert = {timestamp => "2013-11-25T15:55:28.482000+0000", flow_id => 1, event_type => "alert", src_ip => "10.180.156.141", src_port => 62341,
             dest_ip => "192.30.252.130", dest_port => 80, proto => "TCP"};
print $fh to_json({%{$alert}, alert => {action => "allowed", gid => 1, signature_id => 2000001, rev => 3, signature => "ET TEST one; two", category => "Test", severity => 1}}), "\n";
print $fh to_json({%{$alert}, alert => {action => "allowed", gid => 1, signature_id => 2000002, rev => 1, signature => "ET TEST other", category => "Test", severity => 3}}), "\n";
close $fh;

$out = runCapture("suricata", "-o suricataAlertFile=$dir/eve.json -o suricataExpireMinutes=10000000", "pcap/http-301-get.pcap");
my %rules = map { $_->{body}->{rule}->{id} => $_->{body} } @{$out->{detections}};
eq_or_diff([sort keys %rules], ["suricata.1.2000001", "suricata.1.2000002"], "suricata: a rule for each signature");
is($rules{"suricata.1.2000001"}->{rule}->{uuid}, "2000001", "suricata: the signature id is the eve signature id");
is($rules{"suricata.1.2000001"}->{message}, "ET TEST one; two", "suricata: message is the signature");
eq_or_diff([$rules{"suricata.1.2000001"}->{event}->{severity}, $rules{"suricata.1.2000002"}->{event}->{severity}], [1, 3], "suricata: severity");
eq_or_diff($out->{sessions3}->[0]->{body}->{detection}->{rule}, ["suricata.1.2000001", "suricata.1.2000002"], "suricata: session has both");

### Files in detectionsDir load without being listed, unless disableDetections names them
mkdir "$dir/dets" or die;
system("/bin/cp", "detections.rules.yml", "$dir/dets/test.rules.yml") == 0 or die;
system("/bin/cp", "plugins/pythondetect.py", "$dir/dets/pythondetect.py") == 0 or die;
$out = runCapture("test", "-o plugins= -o rulesFiles= -o disablePython=false -o detectionsDir=$dir/dets", "pcap/http-301-get.pcap");
%rules = map { $_->{body}->{rule}->{id} => 1 } @{$out->{detections}};
eq_or_diff([sort keys %rules], ["test.py-close", "test.redirect"], "dir: the rules file and the script both load");
$out = runCapture("test", "-o plugins= -o rulesFiles= -o disablePython=false -o detectionsDir=$dir/dets -o 'disableDetections=test.rules.yml;pythondetect.py'", "pcap/http-301-get.pcap");
is(scalar @{$out->{detections} || []}, 0, "dir: disabled files don't load");
$out = runCapture("test", "-o plugins= -o rulesFiles= -o disablePython=false -o detectionsDir=$dir/dets -o disableDetections=pythondetect.py", "pcap/http-301-get.pcap");
%rules = map { $_->{body}->{rule}->{id} => 1 } @{$out->{detections}};
eq_or_diff([sort keys %rules], ["test.redirect"], "dir: disabling one file keeps the others");
my $warn = `../capture/capture -c config.test.ini -n test --regressionTests --tests -o plugins= -o rulesFiles= -o detectionsDir=$dir/dets -r pcap/http-301-get.pcap 2>&1`;
like($warn, qr/WARNING - Not loading \S*pythondetect.py, Python is off/, "dir: a script that can't load says why");

### detect: written as a list stops capture with the rule's name
open $fh, '>', "$dir/list.rules.yml" or die;
print $fh "version: 1\nrules:\n  - name: \"Listed\"\n    when: \"beforeFinalSave\"\n    fields:\n      protocols: tcp\n    detect: [a, b]\n";
close $fh;
my $listed = `../capture/capture -c config.test.ini -n test --regressionTests --tests -o plugins= -o rulesFiles=$dir/list.rules.yml -r pcap/http-301-get.pcap 2>&1`;
like($listed, qr/detect a for rule 'Listed' must be a value/, "rule: a detect list is an error, not a crash");

### Sigma rules for network log sources become detections
# The rules in tests/detections and the ones in tests/sigma that are skipped or never fire
my $sigma = "-o plugins= -o rulesFiles= -o 'detectionsDir=detections;sigma' -o 'disableDetections=test.rules.yml;test.py;test.lua'";
my $sigmaId = "sigma.5f1c0a52-7d0b-4b2e-9c39-1d6a0f0b1a0";

$out = runCapture("test", $sigma, "pcap/http-301-get.pcap");
my %dets = map { $_->{body}->{rule}->{id} => $_->{body} } @{$out->{detections}};
eq_or_diff([sort keys %dets], ["${sigmaId}1", "${sigmaId}2"], "sigma: zeek http and proxy rules");
$det = $dets{"${sigmaId}1"};
eq_or_diff([$det->{rule}->{name}, $det->{event}->{severity}, $det->{rule}->{ruleset}, $det->{message}, $det->{threat}->{technique}->{id}, $det->{rule}->{reference}],
           ["Curl web request", 1, "sigma", "A web request made with curl, a common download tool", ["T1105"], "https://example.com/curl"],
           "sigma: title, level, description, tags and references");
is($dets{"${sigmaId}2"}->{event}->{severity}, 3, "sigma: 1 of and not");

$out = runCapture("test", $sigma, "pcap/dns-udp.pcap");
eq_or_diff([map { $_->{body}->{destination}->{ip} } @{$out->{detections}}], ["10.2.95.39", "10.178.8.71"], "sigma: dns rule on the A lookups only");
is($out->{detections}->[0]->{body}->{event}->{severity}, 4, "sigma: informational is info");

$out = runCapture("test", $sigma, "pcap/openssl-tls1.pcap");
eq_or_diff([map { $_->{body}->{rule}->{id} } @{$out->{detections}}], ["${sigmaId}4"], "sigma: all of on zeek ssl");
eq_or_diff($out->{detections}->[0]->{body}->{vulnerability}->{id}, ["CVE-2015-2808"], "sigma: cve tag");

my $log = `../capture/capture -c config.test.ini -n test --regressionTests --tests $sigma --debug -r pcap/http-301-get.pcap 2>/dev/null`;
like($log, qr/Skipping Sigma rule 'Endpoint process', log source windows\/process_creation\/ isn't network traffic/, "sigma: skips endpoint rules");
like($log, qr/Skipping Sigma rule 'Unmapped field', field cs-cookie has no Arkime field/, "sigma: skips unmapped fields");
like($log, qr/Skipping Sigma rule 'Aggregation', aggregations aren't supported/, "sigma: skips aggregations");
like($log, qr/Skipping Sigma rule 'Keywords', selection keywords is a keyword search/, "sigma: skips keywords");
like($log, qr/Loaded 6 Sigma rules, skipped 5\n/, "sigma: counts");
like($log, qr/Sigma rule 'Expand' is \(ip.dst == \$capnetsnever\)/, "sigma: expand placeholder is an ip shortcut");
like($log, qr/Skipping Sigma rule 'Expand string', host.http isn't an ip field, expand only works with ip shortcuts/, "sigma: expand only on ip fields");
my ($conversions) = $log =~ /Sigma rule 'Conversions' is (.*)/;
is($conversions, 'protocols == [http,http2] && ((((http.uri == "*d2hvYW1p*" || http.uri == "*dob2Fta*" || http.uri == "*3aG9hbW*")) || (http.uri == /(?s:.*)(?i:\/etc\/passwd$)(?s:.*)/) || (http.user-agent == /(?is)Mozilla.5\.0.*/) || (http.method == "POST") || (http.request.referer != EXISTS!) || (ip.src == 10.0.0.0/8) || (http.statuscode >= 500) || (host.http == /(?s:.*)(?i:^www\.)(?s:.*)/) || ((http.uri.path == /(?is).*\*.*/ && http.uri.path == /(?is).*\"q\".*/))) && !(ip.src == EXISTS!))', "sigma: modifiers, wildcards and case");

# [sigma-fields] maps more fields
system("/bin/cp", "config.test.ini", "$dir/sigma.ini") == 0 or die;
open my $ini, '>>', "$dir/sigma.ini" or die;
print $ini "\n[sigma-fields]\ncs-cookie=http.cookie.value\n";
close $ini;
$log = `../capture/capture -c $dir/sigma.ini -n test --regressionTests --tests $sigma --debug -r pcap/http-301-get.pcap 2>/dev/null`;
like($log, qr/Sigma rule 'Unmapped field' is protocols == \[http,http2\] && \(\(http.cookie.value == \/\(\?is\)\.\*session\.\*\/\)\)/, "sigma: sigma-fields adds a field");

# A rule only checks sessions of its log source's protocol
mkdir("$dir/scoped") or die;
open my $scoped, '>', "$dir/scoped/scoped.sigma.yml" or die;
print $scoped <<'YML';
title: Outside rdp
id: scoped-1
logsource: {product: zeek, service: rdp}
detection: {selection: {id.orig_h|cidr: 192.0.2.0/24}, condition: not selection}
---
title: Outside http
id: scoped-2
logsource: {product: zeek, service: http}
detection: {selection: {id.orig_h|cidr: 192.0.2.0/24}, condition: not selection}
---
title: Empty user agent
id: scoped-3
logsource: {category: proxy}
detection: {selection: {c-useragent: ''}, condition: selection}
---
title: Proxy cs-uri
id: scoped-4
logsource: {category: proxy}
detection: {selection: {cs-uri|contains: 'github.com/'}, condition: selection}
---
title: Zeek serial
id: scoped-5
logsource: {product: zeek, service: x509}
detection: {selection: {certificate.serial: 23A76}, condition: selection}
---
title: Key length
id: scoped-6
logsource: {product: zeek, service: x509}
detection: {selection: {certificate.serial: 7a5b0bd895632f87, certificate.key_length|gte: 2048}, condition: selection}
YML
close $scoped;
my $scopedOpts = "-o plugins= -o rulesFiles= -o detectionsDir=$dir/scoped";
$log = `../capture/capture -c config.test.ini -n test --regressionTests --tests $scopedOpts --debug -r pcap/http-301-get.pcap 2>/dev/null`;
like($log, qr/Sigma rule 'Outside rdp' is protocols == rdp && \(!\(ip.src == 192.0.2.0\/24\)\)\n/, "sigma: zeek rdp checks the protocol");
unlike($log, qr/Skipping Sigma rule/, "sigma: cs-uri, certificate.serial and certificate.key_length load");
$out = runCapture("test", $scopedOpts, "pcap/dns-udp.pcap");
eq_or_diff($out->{detections} // [], [], "sigma: no rule fires on another protocol's sessions");
$out = runCapture("test", $scopedOpts, "pcap/http-301-get.pcap");
eq_or_diff([sort map { $_->{body}->{rule}->{id} } @{$out->{detections}}], ["sigma.scoped-2", "sigma.scoped-4"], "sigma: http and proxy rules fire on http");
$out = runCapture("test", $scopedOpts, "pcap/openssl-tls1.pcap");
eq_or_diff([sort map { $_->{body}->{rule}->{id} } @{$out->{detections}}], ["sigma.scoped-5", "sigma.scoped-6"], "sigma: certificate serial and key length");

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
