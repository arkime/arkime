# Test detections raised by rules, yara and the suricata plugin, and the detections file.
# Runs capture in --tests mode, detections-loaded.t checks the ones in the db.
use lib ".";
use ArkimeTest;
use Test::More tests => 208;
use Test::Differences;
use JSON;
use File::Temp qw(tempdir);
use Digest::MD5 qw(md5_hex);
use IO::Compress::Gzip qw(gzip);
use Cwd qw(abs_path);
use strict;

my $dir = tempdir(CLEANUP => 1);

sub runCapture {
    my ($node, $opts, $pcap, $config) = @_;
    $config //= "config.test.ini";

    my $input = `../capture/capture -c $config -n $node --regressionTests --tests $opts -r $pcap 2>&1 1>/dev/null | ./tests.pl --fix`;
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
eq_or_diff($body->{detection}, [{rule => $det->{rule}->{id}, id => $out->{detections}->[0]->{id}, severity => 2}], "rule: session links the record");
is($body->{detectionCnt}, 1, "rule: session detection count");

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
eq_or_diff([sort map { "$_->{rule} $_->{severity}" } @{$out->{sessions3}->[0]->{body}->{detection}}], ["suricata.1.2000001 1", "suricata.1.2000002 3"], "suricata: session has both, each with its severity");

### the same alert twice in a second, nDPI only knows the protocol by the second one
open $fh, '>', "$dir/ndpi.json" or die;
my $ndpiAlert = {%{$alert}, alert => {action => "allowed", gid => 1, signature_id => 2000003, rev => 1, signature => "ET TEST ndpi", category => "Test", severity => 2}};
my $risks = {"35" => {risk => "Susp Entropy", severity => "Low"}, "24" => {risk => "ALPN/SNI Mismatch", severity => "Medium"}};
my $ndpiLine = to_json({%{$ndpiAlert}, ndpi => {proto => "HTTP.Google", proto_id => "7.126", category => "Web", breed => "Safe", flow_risk => $risks}});
$ndpiLine =~ s,ALPN/SNI,ALPN\\/SNI,;
print $fh to_json({%{$ndpiAlert}, ndpi => {proto => "Unknown"}}), "\n", $ndpiLine, "\n", to_json($ndpiAlert), "\n";
close $fh;

$out = runCapture("suricata", "-o suricataAlertFile=$dir/ndpi.json -o suricataExpireMinutes=10000000", "pcap/http-301-get.pcap");
my $sur = $out->{sessions3}->[0]->{body}->{suricata};
eq_or_diff($sur->{signatureId}, [2000003], "suricata ndpi: one alert");
eq_or_diff($sur->{ndpiProtocol}, ["HTTP.Google"], "suricata ndpi: protocol from the last alert that has one");
eq_or_diff($sur->{ndpiCategory}, ["Web"], "suricata ndpi: category");
eq_or_diff($sur->{ndpiBreed}, ["Safe"], "suricata ndpi: breed");
eq_or_diff([sort @{$sur->{ndpiRisk}}], ["ALPN/SNI Mismatch", "Susp Entropy"], "suricata ndpi: every flow risk, slash unescaped");
is(scalar @{$out->{detections}}, 1, "suricata ndpi: one detection");

# With suricataMaxAlerts of other sessions' alerts already held, new ones are dropped
open $fh, '>', "$dir/many.json" or die;
for my $port (1 .. 1000) {
    print $fh to_json({%{$alert}, src_port => $port, alert => {action => "allowed", gid => 1, signature_id => 2000004, rev => 1, signature => "ET TEST many", category => "Test", severity => 3}}), "\n";
}
print $fh to_json({%{$alert}, alert => {action => "allowed", gid => 1, signature_id => 2000001, rev => 3, signature => "ET TEST one", category => "Test", severity => 1}}), "\n";
close $fh;
foreach my $max (1000, 1001) {
    $out = runCapture("suricata", "-o suricataAlertFile=$dir/many.json -o suricataExpireMinutes=10000000 -o suricataMaxAlerts=$max", "pcap/http-301-get.pcap");
    is(scalar @{$out->{detections}}, $max - 1000, "suricata: alerts past suricataMaxAlerts=$max");
}

### yara matches become detections, the rule's meta gives the options and the matched strings the evidence
$out = runCapture("test", "-o plugins= -o yara=detections.yara -o yaraDetections=true", "pcap/pop3-tag.pcap");
my %yara = map { $_->{body}->{rule}->{id} => $_->{body} } @{$out->{detections}};
eq_or_diff([sort keys %yara], ["yara.YaraCritical", "yara.YaraMeta", "yara.YaraNumberSeverity", "yara.YaraScore", "yara.YaraUsesPrivate"], "yara: a rule for each public rule");
my $ym = $yara{"yara.YaraMeta"};
eq_or_diff([$ym->{rule}->{name}, $ym->{rule}->{ruleset}, $ym->{rule}->{category}, $ym->{rule}->{reference}, $ym->{rule}->{uuid}, $ym->{rule}->{version}],
           ["POP3 greeting, from the server", "yara", "net", "https://example.com/pop3", "9000001", "2"], "yara: meta description, first tag, reference, sid and rev");
eq_or_diff($ym->{threat}->{technique}->{id}, ["T1071"], "yara: meta mitre");
is($ym->{message}, "YARA rule YaraMeta matched", "yara: message");
eq_or_diff($ym->{arkime}->{evidence}, {direction => "to_client", strings => ['$ok', '$pop'], offsets => [0, 4], data => ["+OK", "POP3"]}, "yara: evidence is the matched strings");
eq_or_diff([map { $yara{$_}->{arkime}->{severity} } qw(yara.YaraMeta yara.YaraScore yara.YaraUsesPrivate)], ["high", "medium", "low"], "yara: meta severity, score, and low without either");
eq_or_diff([map { $yara{$_}->{arkime}->{severity} } qw(yara.YaraCritical yara.YaraNumberSeverity)], ["high", "high"], "yara: severity in any case, critical, and a number as a score");
eq_or_diff($yara{"yara.YaraUsesPrivate"}->{arkime}->{evidence}, {direction => "to_client"}, "yara: no strings, no string evidence");
ok(grep({ $_ eq "yara:YaraMeta" } @{$out->{sessions3}->[0]->{body}->{tags}}), "yara: still tags the session");

$out = runCapture("test", "-o plugins= -o yara=detections.yara -o yaraDetections=false", "pcap/pop3-tag.pcap");
ok(!@{$out->{detections} || []} && grep({ $_ eq "yara:YaraMeta" } @{$out->{sessions3}->[0]->{body}->{tags}}), "yara: yaraDetections=false only tags");

### Rules on detection.rule that raise each other run once per rule, so they can't recurse
open(my $loop, '>', "$dir/loop.yml") or die;
print $loop <<'EOF';
version: 1
rules:
  - name: "Loop seed"
    when: "beforeFinalSave"
    fields:
      http.statuscode: 301
    detect: {id: test.loop-seed, suppress: 0, scope: dst}
  - name: "Loop a"
    when: "fieldSet"
    fields:
      detection.rule: [test.loop-seed, test.loop-b]
    detect: {id: test.loop-a, suppress: 0, scope: dst}
  - name: "Loop b"
    when: "fieldSet"
    fields:
      detection.rule: test.loop-a
    detect: {id: test.loop-b, suppress: 0, scope: dst}
EOF
close($loop);
$out = runCapture("test", "-o plugins= -o rulesFiles=$dir/loop.yml -o detectionsFile=$dir/loop.eve", "pcap/http-301-get.pcap");
eq_or_diff([sort map { $_->{rule} } @{$out->{sessions3}->[0]->{body}->{detection}}], ["test.loop-a", "test.loop-a", "test.loop-b", "test.loop-seed"],
    "loop: rules raising each other on detection.rule stop");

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

### A rule name that names the detection can't add options to it with a ;
open $fh, '>', "$dir/semi.rules.yml" or die;
print $fh "version: 1\nrules:\n  - name: \"Semi;severity:info\"\n    when: \"beforeFinalSave\"\n    fields:\n      protocols: tcp\n    detect:\n      id: test.semi\n";
close $fh;
$listed = `../capture/capture -c config.test.ini -n test --regressionTests --tests -o plugins= -o rulesFiles=$dir/semi.rules.yml -r pcap/http-301-get.pcap 2>&1`;
like($listed, qr/rule 'Semi;severity:info' names its detection, so it can't have a ;/, "rule: a ; in the name of a detection is an error");

### fields: or ops: written as a list, or ops: without a value, stops capture with the rule's name
foreach my $test (["a fields list naming nosuchfield", "fields:\n      - nosuchfield\n    detect:\n      id: test.flist", "fields", "values, nosuchfield"],
                  ["a fields list naming protocols", "fields:\n      - protocols\n    ops:\n      tags: flist", "fields", "values, protocols"],
                  ["an ops list", "fields:\n      protocols: smb\n    ops:\n      - tags", "ops", "value, tags"],
                  ["an ops entry without a value", "fields:\n      protocols: smb\n    ops:\n      tags:\n        a: b", "ops", "value, tags"]) {
    open $fh, '>', "$dir/flist.rules.yml" or die;
    print $fh "version: 1\nrules:\n  - name: \"FList\"\n    when: \"fieldSet\"\n    $test->[1]\n";
    close $fh;
    $listed = `../capture/capture -c config.test.ini -n test --regressionTests --tests -o plugins= -o rulesFiles=$dir/flist.rules.yml -r pcap/http-301-get.pcap 2>&1`;
    like($listed, qr/$test->[2] for rule 'FList' must be field: $test->[3] isn't/, "rule: $test->[0] is an error, not a crash");
}

### The sample detections capture installs in share/detections/samples, none load by default
open my $din, '<', "config.test.ini" or die;
open my $dout, '>', "$dir/default.ini" or die;
print $dout grep { !/^detectionsDir\s*=/ } <$din>;
close $din;
close $dout;
my $samplePcaps = "pcap/openssl-tls1.pcap -r pcap/arkime_synthetic.pcap -r pcap/tcp-ip-options_synthetic.pcap -r pcap/iis2bleed-h2c_synthetic.pcap";
# An installed capture also loads the default detections from share/detections
my %defaultIds = map { /^\s*id:\s*(\S+)/ ? ($1 => 1) : () } `cat ../capture/detections/default/*.rules.yml`;
sub sampleGroups {
    my ($out) = @_;
    my %groups = map { (my $id = $_->{body}->{rule}->{id}) =~ s/^(arkime\.tcp-ip-options|iis2bleed)[.-].*/$1/; $id => 1 } grep { !$defaultIds{$_->{body}->{rule}->{id}} } @{$out->{detections} || []};
    return [sort keys %groups];
}

my $defaultLog = `../capture/capture -c $dir/default.ini -n test --regressionTests --tests --debug -o plugins= -o rulesFiles= -r pcap/http-301-get.pcap 2>/dev/null`;
like($defaultLog, qr/detectionsDir=[^;\n]*\/etc\/detections;[^;\n]*\/share\/detections\n/, "samples: detectionsDir defaults to etc/detections and share/detections, not the samples");
$out = runCapture("test", "-o plugins= -o rulesFiles=", $samplePcaps, "$dir/default.ini");
eq_or_diff(sampleGroups($out), [], "samples: none load by default");

mkdir "$dir/etc" or die;
symlink(abs_path("../capture/detections/samples/$_"), "$dir/etc/$_") or die foreach ("tls-weak-cipher.rules.yml", "tcp-ip-options.so");
$out = runCapture("test", "-o plugins= -o rulesFiles= -o detectionsDir=$dir/etc", $samplePcaps, "$dir/default.ini");
eq_or_diff(sampleGroups($out), ["arkime.tcp-ip-options", "arkime.tls-weak-cipher"], "samples: a symlink in etc/detections turns one on");
$out = runCapture("test", "-o plugins= -o rulesFiles= -o 'detectionsDir=$dir/etc;../capture/detections/samples'", $samplePcaps, "$dir/default.ini");
eq_or_diff(sampleGroups($out), ["arkime.krb5-weak-ticket", "arkime.tcp-ip-options", "arkime.tls-weak-cipher", "iis2bleed"], "samples: the samples directory in detectionsDir turns them all on");
my $sampleLog = `../capture/capture -c $dir/default.ini -n test --regressionTests --tests --debug -o plugins= -o rulesFiles= -o 'detectionsDir=../capture/detections/samples' -r pcap/http-301-get.pcap 2>/dev/null`;
like($sampleLog, qr/Sigma rule 'Log4Shell JNDI lookup in an HTTP request' is protocols.confirmed == \[http,http2\] && .*http.user-agent == .*http.request.referer == /, "samples: the log4shell sigma rule loads");
unlike($sampleLog, qr/Skipping Sigma rule/, "samples: no sigma rule is skipped");

### Each sample detection
mkdir "$dir/shipped" or die;
system("/bin/cp", glob("../capture/detections/samples/*.rules.yml"), "$dir/shipped/") == 0 or die;
my $shipped = "-o plugins= -o rulesFiles= -o detectionsDir=$dir/shipped";

$out = runCapture("test", $shipped, "pcap/openssl-tls1.pcap");
eq_or_diff([map { $_->{body}->{rule}->{id} } @{$out->{detections}}], ["arkime.tls-weak-cipher"], "weak cipher: an RC4 cipher");
is($out->{detections}->[0]->{body}->{destination}->{ip}, "74.125.228.39", "weak cipher: about the server");
$out = runCapture("test", $shipped, "pcap/openssl-tls1_2.pcap");
is(scalar @{$out->{detections} || []}, 0, "weak cipher: not AES-GCM");

# The synthetic pcap has AES tickets for clients that offered RC4, and one RC4 ticket for 10.9.180.1
$out = runCapture("test", $shipped, "pcap/arkime_synthetic.pcap");
my @krb5 = grep { $_->{body}->{rule}->{id} eq "arkime.krb5-weak-ticket" } @{$out->{detections}};
is(scalar @krb5, 1, "weak ticket: only the RC4 ticket");
is($krb5[0]->{body}->{source}->{ip}, "10.9.180.1", "weak ticket: about the client");
is($krb5[0]->{body}->{arkime}->{scope}, "src", "weak ticket: src scope");
ok(!grep({ $_->{body}->{destination}->{ip} eq "10.9.201.2" } @{$out->{detections}}), "weak cipher: not from a client that sends a ServerHello");

# Executables from 203.0.113.5 and .10 by IP, .11 with just the Delivery Optimization user agent
$out = runCapture("test", $shipped, "pcap/arkime_detections_synthetic.pcap");
my @exe = grep { $_->{body}->{rule}->{id} eq "arkime.exe-from-ip" } @{$out->{detections}};
eq_or_diff([sort map { $_->{body}->{destination}->{ip} } @exe], ["203.0.113.10", "203.0.113.11", "203.0.113.5"], "exe from ip: bare internet IPs, not a host name, an internal server or a Connected Cache download");
eq_or_diff([map { $_->{body}->{arkime}->{severity} } @exe], ["info", "info", "info"], "exe from ip: info");

### CVE-2026-98432, SYNs with IPv4 options and the SYN-ACKs that answer them
mkdir "$dir/ipopts" or die;
system("/bin/cp", "../capture/detections/samples/tcp-ip-options.so", "$dir/ipopts/") == 0 or die;
$out = runCapture("test", "-o plugins= -o rulesFiles= -o detectionsDir=$dir/ipopts", "pcap/tcp-ip-options_synthetic.pcap");
my %ipopts;
push @{$ipopts{$_->{body}->{rule}->{id}}}, $_->{body} foreach (@{$out->{detections}});
my %syn = map { $_->{destination}->{ip} => $_ } @{$ipopts{"arkime.tcp-ip-options-syn"}};
is_deeply([sort keys %syn], ["10.45.0.2", "10.45.0.4", "10.45.0.5"], "ip options: the SYNs of a pair are one record");
is($syn{"10.45.0.2"}->{event}->{severity}, 2, "ip options: a SYN is medium");
eq_or_diff($syn{"10.45.0.2"}->{arkime}->{evidence}, {length => 40, kinds => [130]}, "ip options: SYN length and kinds");
my %echo = map { $_->{destination}->{ip} => $_ } @{$ipopts{"arkime.tcp-ip-options-echo"}};
is_deeply([sort keys %echo], ["10.45.0.2", "10.45.0.3", "10.45.0.4"], "ip options: the echoes and the SYN-ACK without its SYN are one record for each server");
like($echo{"10.45.0.4"}->{message}, qr/^A server echoed/, "ip options: a kernel pointer the SYN sent and the server echoed isn't a leak");
is($echo{"10.45.0.3"}->{message}, "A server sent 40 bytes of IPv4 options in a SYN-ACK to a SYN without any", "ip options: a SYN-ACK with options to a plain SYN says so");
my %leak = map { $_->{source}->{port} => $_ } @{$ipopts{"arkime.tcp-ip-options-leak"}};
is_deeply([sort keys %leak], [40002, 40003, 40006], "ip options: the reused markers and the kernel pointer leak, not echoes with timestamps filled in");
is($leak{40002}->{event}->{severity}, 1, "ip options: a leak is high");
is(substr($leak{40002}->{arkime}->{evidence}->{synack_options}, 0, 12), "8226deadbeef", "ip options: leak has another flow's marker");
is(substr($leak{40002}->{arkime}->{evidence}->{syn_options}, 0, 12), "822601020304", "ip options: leak has the SYN's marker");
is($leak{40003}->{arkime}->{evidence}->{kernel_pointers}, 1, "ip options: leak kernel pointer");
is($leak{40006}->{arkime}->{evidence}->{synack_options}, "44280d000519abd80519abd900000000000000003161562465656565656565656565656565656565", "ip options: the lab's leaking SYN-ACK");
my ($synAckFirst) = grep { $_->{body}->{source}->{port} == 40012 } @{$out->{sessions3}};
is($synAckFirst->{body}->{source}->{ip}, "10.45.0.1", "ip options: a client's SYN-ACK before its SYN doesn't make it the server");

### CVE-2026-145705, IIS2Bleed, the write-up's sequence over h2c and the same requests over HTTP/1.1
mkdir "$dir/iis2bleed" or die;
system("/bin/cp", "../capture/detections/samples/iis2bleed.so", "$dir/iis2bleed/") == 0 or die;
$out = runCapture("test", "-o plugins= -o rulesFiles= -o detectionsDir=$dir/iis2bleed", "pcap/iis2bleed-h2c_synthetic.pcap");
my %bleed;
push @{$bleed{($_->{body}->{source}->{port} // 0) . " " . $_->{body}->{rule}->{id}}}, $_->{body} foreach (grep { $_->{body}->{destination}->{ip} eq "10.9.90.2" } @{$out->{detections}});
eq_or_diff([sort keys %bleed],
    ["0 iis2bleed.config-shortname", "0 iis2bleed.probe-then-206", "50100 iis2bleed.inverted-range", "50100 iis2bleed.multipart-206", "50100 iis2bleed.open-ranges",
     "50100 iis2bleed.shortname", "50101 iis2bleed.inverted-range", "50101 iis2bleed.open-ranges", "50111 iis2bleed.shortname"],
    "iis2bleed: every rule on h2c, only the ranges and the inverted part on HTTP/1.1, a Range closed past what's kept isn't open ended");
is($bleed{"50111 iis2bleed.shortname"}->[0]->{arkime}->{evidence}->{shortname}, "ABCDEF~123456.CON", "iis2bleed: the longest short name");
ok((grep { $_->{source}->{ip} eq "10.9.90.9" } @{$bleed{"0 iis2bleed.config-shortname"}}), "iis2bleed: the longest short name of a .CON file");
my %seen = map { $_->{id} => $_->{doc}->{seen}->{count} } @{$out->{detectionUpdates} || []};
my ($short) = grep { $_->{body}->{rule}->{id} eq "iis2bleed.shortname" && $_->{body}->{source}->{port} == 50100 } @{$out->{detections}};
is($seen{$short->{id}}, 2, "iis2bleed: both short name requests are one record");
is($bleed{"50100 iis2bleed.shortname"}->[0]->{arkime}->{evidence}->{status}, 404, "iis2bleed: short name answer");
is($bleed{"0 iis2bleed.probe-then-206"}->[0]->{event}->{severity}, 1, "iis2bleed: a 206 after the probe is high");
eq_or_diff([sort map { $_->{arkime}->{evidence}->{content_range} } @{$bleed{"50100 iis2bleed.inverted-range"}}],
    ["bytes 256-254/5000", "bytes 300-298/5000"], "iis2bleed: h2c inverted multipart part and single range");
is($bleed{"50101 iis2bleed.inverted-range"}->[0]->{arkime}->{evidence}->{part}, 2, "iis2bleed: HTTP/1.1 inverted range is the second part");
is($bleed{"50100 iis2bleed.open-ranges"}->[0]->{arkime}->{evidence}->{range}, "bytes=5000-, 256-", "iis2bleed: the open ended ranges");
my %later = map { $_->{body}->{source}->{port} => ($_->{body}->{detection} ? [map { $_->{rule} } @{$_->{body}->{detection}}] : undef) } @{$out->{sessions3}};
eq_or_diff([$later{50102}, $later{50103}, $later{50104}], [["iis2bleed.probe-then-206"], undef, undef],
    "iis2bleed: probes are remembered for 10 minutes across a counter bucket edge, only for the client that probed");
eq_or_diff([sort map { "$_->{body}->{source}->{ip} $_->{body}->{rule}->{id}" } grep { $_->{body}->{destination}->{ip} ne "10.9.90.2" } @{$out->{detections}}],
    ["10.9.90.4 iis2bleed.open-ranges", "10.9.90.4 iis2bleed.shortname", "198.51.100.9 iis2bleed.shortname"],
    "iis2bleed: only the client's requests and the server's replies count, and a SYN-ACK first doesn't swap them");

### Sigma rules for network log sources become detections
# The rules in tests/detections and the ones in tests/sigma that are skipped or never fire
my $sigma = "-o plugins= -o rulesFiles= -o 'detectionsDir=detections;sigma' -o 'disableDetections=test.rules.yml;test.py;test.lua;allevents.so'";
my $sigmaId = "sigma.5f1c0a52-7d0b-4b2e-9c39-1d6a0f0b1a0";

$out = runCapture("test", $sigma, "pcap/http-301-get.pcap");
my %dets = map { $_->{body}->{rule}->{id} => $_->{body} } @{$out->{detections}};
eq_or_diff([sort keys %dets], ["${sigmaId}1", "${sigmaId}2"], "sigma: zeek http and proxy rules");
$det = $dets{"${sigmaId}1"};
eq_or_diff([$det->{rule}->{name}, $det->{event}->{severity}, $det->{rule}->{ruleset}, $det->{message}, $det->{threat}->{technique}->{id}, $det->{rule}->{reference}],
           ["Curl web request", 1, "sigma", "A web request made with curl, a common download tool (author: Test Author (Example), Second, Author)", ["T1105"], "https://example.com/curl"],
           "sigma: title, level, description, author, tags and references");
is($dets{"${sigmaId}2"}->{event}->{severity}, 3, "sigma: 1 of and not");

$out = runCapture("test", $sigma, "pcap/dns-udp.pcap");
eq_or_diff([map { $_->{body}->{destination}->{ip} } @{$out->{detections}}], ["10.2.95.39", "10.178.8.71"], "sigma: dns rule on the A lookups only");
is($out->{detections}->[0]->{body}->{event}->{severity}, 4, "sigma: informational is info");

$out = runCapture("test", $sigma, "pcap/openssl-tls1.pcap");
eq_or_diff([map { $_->{body}->{rule}->{id} } @{$out->{detections}}], ["${sigmaId}4"], "sigma: all of on zeek ssl");
eq_or_diff($out->{detections}->[0]->{body}->{vulnerability}->{id}, ["CVE-2015-2808"], "sigma: cve tag");

# A session saved in parts: each part is checked, only the part with the request can match a web rule
mkdir("$dir/split") or die;
open(my $splitFh, '>', "$dir/split/split.sigma.yml") or die;
print $splitFh "title: No agent\nid: noagent\nlogsource:\n    product: zeek\n    service: http\ndetection:\n    sel:\n        user_agent: ''\n    condition: sel\n";
print $splitFh "---\ntitle: Curl\nid: curl\nlogsource:\n    category: proxy\ndetection:\n    sel:\n        c-useragent|startswith: 'curl/'\n    condition: sel\n";
print $splitFh "---\ntitle: Port\nid: port\nlogsource:\n    category: firewall\ndetection:\n    sel:\n        dst_port: 80\n    condition: sel\n";
close($splitFh);
open($splitFh, '>', "$dir/split.rules.yml") or die;
print $splitFh "version: 1\nrules:\n  - name: \"Split\"\n    when: \"sessionSetup\"\n    fields:\n      port.dst: 80\n    ops:\n      _maxPackets: 5\n";
close($splitFh);
$out = runCapture("test", "-o plugins= -o rulesFiles=$dir/split.rules.yml -o detectionsDir=$dir/split", "pcap/http-301-get.pcap");
eq_or_diff([map { my $b = $_->{body}; [$b->{network}->{packets}, [sort map { $_->{rule} } @{$b->{detection} || []}]] } @{$out->{sessions3}}],
           [[5, ["sigma.curl", "sigma.port"]], [3, ["sigma.port"]]], "sigma split: the request's part matches, the last part has no request");
eq_or_diff([sort map { $_->{body}->{rule}->{id} } @{$out->{detections}}], ["sigma.curl", "sigma.port"], "sigma split: one detection for all the parts");
$out = runCapture("test", "-o plugins= -o rulesFiles= -o detectionsDir=$dir/split", "pcap/http-100-continue.pcap");
ok((grep { $_->{body}->{rule}->{id} eq "sigma.noagent" } @{$out->{detections}}), "sigma split: a request without a user agent still matches");

### detections/allevents.so subscribes to every event the capture source defines, each event raises its own detection
my %defined = map { /arkime_event_define\("([^"]+)"/ ? ($1 => 1) : () } `cat ../capture/*.c ../capture/parsers/*.c ../capture/plugins/*.c 2>/dev/null`;
$out = runCapture("test", "-o plugins= -o rulesFiles= -o detectionsDir=detections -o 'disableDetections=test.rules.yml;test.py;test.lua;net.sigma.yml'", "pcap/arkime_synthetic.pcap -r pcap/iis2bleed-h2c_synthetic.pcap -r pcap/http-post-upload.pcap -r pcap/ssl-selfsign.pcap");
my %fired = map { $_->{body}->{rule}->{id} =~ /^test\.event\.(.+)/ ? ($1 => 1) : () } @{$out->{detections}};
eq_or_diff([sort keys %fired], [sort keys %defined], "allevents: every event fires");
my ($syn) = grep { $_->{body}->{rule}->{id} eq "test.event.tcp.syn" } @{$out->{detections}};
eq_or_diff([sort keys %{$syn->{body}->{arkime}->{evidence}}], ["ip_options", "options", "synack", "window"], "allevents: arguments are evidence by name");

### detectionsDir loaders, the first one registered for a suffix whose claim takes a file gets it
mkdir "$dir/loaders" or die;
foreach my $f ("a.claim.testrules", "b.testrules", "c.claim.testdir", "d.testdir") {
    open(my $fh, '>', "$dir/loaders/$f") or die;
    print $fh "test\n";
    close($fh);
}
my $loaders = `../capture/capture -c config.test.ini -n test --regressionTests --tests -o rulesFiles= -o detectionsDir=$dir/loaders -o plugins=test.so -r pcap/dns-udp.pcap 2>&1`;
like($loaders, qr/test.so claim loaded a.claim.testrules\n/, "detectionsDir loaders: a claim takes its own files");
like($loaders, qr/test.so other loaded b.testrules\n/, "detectionsDir loaders: a file a claim turns down goes to the next loader");
like($loaders, qr/test.so claim loaded c.claim.testdir\n/, "detectionsDir loaders: a loader gets each of its suffixes");
like($loaders, qr{WARNING - Not loading \S+/loaders/d.testdir, no detectionsDir loader took it}, "detectionsDir loaders: a file no claim takes warns");
unlike($loaders, qr/test.so claim loaded (b.testrules|d.testdir)|test.so other loaded (a.claim.testrules|c.claim.testdir|d.testdir)/, "detectionsDir loaders: each file goes to one loader");
$loaders = `../capture/capture -c config.test.ini -n test --regressionTests --tests -o rulesFiles= -o detectionsDir=$dir/loaders -o plugins=test.so -o testDirOtherFirst=true -r pcap/dns-udp.pcap 2>&1`;
like($loaders, qr/test.so other loaded a.claim.testrules\n/, "detectionsDir loaders: registered first, a NULL claim takes every file of the suffix");
unlike($loaders, qr/test.so claim loaded a.claim.testrules/, "detectionsDir loaders: a later loader gets what is left");
$loaders = `../capture/capture -c config.test.ini -n test --regressionTests --tests -o rulesFiles= -o detectionsDir=$dir/loaders -o plugins=test.so -o disableDetections=b.testrules -r pcap/dns-udp.pcap 2>&1`;
unlike($loaders, qr/b.testrules/, "detectionsDir loaders: disableDetections skips a loader's file");
$loaders = `../capture/capture -c config.test.ini -n test --regressionTests --tests -o rulesFiles= -o detectionsDir=$dir/loaders -o plugins=test.so -o detectionsTuning=$dir/loaders/a.claim.testrules -r pcap/dns-udp.pcap 2>&1`;
unlike($loaders, qr/test.so claim loaded a.claim.testrules/, "detectionsDir loaders: a detection tuning file isn't a loader's");
like(`../capture/capture -c config.test.ini -n test --regressionTests --tests -o plugins= -o rulesFiles= -o detectionsDir=$dir/loaders -r pcap/dns-udp.pcap 2>&1`,
     qr{WARNING - Not loading \S+/loaders/b.testrules, nothing loads .testrules files, is the plugin that does in plugins\?}, "detectionsDir loaders: a file with no plugin to load it warns");
like(`../capture/capture -c config.test.ini -n test --regressionTests --tests -o rulesFiles= -o detectionsDir=$dir/loaders -o plugins=test.so -o testDirExtra=.yml -r pcap/dns-udp.pcap 2>&1`,
     qr/ERROR - The detectionsDir loader suffix '.yml' overlaps '.rules.yml', which capture already loads another way/, "detectionsDir loaders: a suffix that overlaps the rules files exits");
like(`../capture/capture -c config.test.ini -n test --regressionTests --tests -o rulesFiles= -o detectionsDir=$dir/loaders -o plugins=test.so -o testDirExtra=.py -r pcap/dns-udp.pcap 2>&1`,
     qr/ERROR - The detectionsDir loader suffix '.py' overlaps '.py', which capture already loads another way/, "detectionsDir loaders: a script suffix registered later exits too");

### Detection tuning changes rules without editing the files they came from
sub writeTuning {
    my ($name, $yaml) = @_;
    open(my $fh, '>', "$dir/$name") or die;
    print $fh $yaml;
    close($fh);
    return "-o detectionsTuning=$dir/$name";
}
sub tuneLog {
    my ($opts) = @_;
    return `../capture/capture -c config.test.ini -n test --regressionTests --tests $opts -r pcap/http-301-get.pcap 2>&1`;
}
my $rulesOpts = "-o plugins= -o rulesFiles=detections.rules.yml";

my $tune = writeTuning("modify.yml", "modify:\n  - ruleset: test\n    set:\n      severity: low\n  - id: test.redirect\n    set:\n      category: tuned\n");
$out = runCapture("test", "$rulesOpts $tune", "pcap/http-301-get.pcap");
$det = $out->{detections}->[0]->{body};
eq_or_diff([$det->{event}->{severity}, $det->{arkime}->{severity}, $det->{arkime}->{severity_original}, $det->{rule}->{category}], [3, "low", "medium", "tuned"], "tuning: modify changes severity and category, keeps the original severity");
like(tuneLog("$rulesOpts $tune"), qr/Detection tuning: 0 rules disabled, 0 enabled again, 1 modified/, "tuning: modify count");

$tune = writeTuning("disable.yml", "disable:\n  - ruleset: TEST\n");
$out = runCapture("test", "$rulesOpts $tune", "pcap/http-301-get.pcap");
is(scalar @{$out->{detections}}, 0, "tuning: disable by ruleset, any case");
like(tuneLog("$rulesOpts $tune"), qr/Detection tuning: 1 rules disabled, 0 enabled again, 0 modified/, "tuning: disable count");

$tune = writeTuning("enable.yml", "disable:\n  - id: test.*\nenable:\n  - name: 're:^redirect'\n");
$out = runCapture("test", "$rulesOpts $tune", "pcap/http-301-get.pcap");
is(scalar @{$out->{detections}}, 1, "tuning: enable wins over disable");
ok(!exists $out->{detections}->[0]->{body}->{arkime}->{severity_original}, "tuning: no original severity when it didn't change");

$tune = writeTuning("yara.yml", "disable:\n  - id: yara.YaraScore\n");
$out = runCapture("test", "-o plugins= -o yara=detections.yara -o yaraDetections=true $tune", "pcap/pop3-tag.pcap");
%dets = map { $_->{body}->{rule}->{id} => 1 } @{$out->{detections}};
ok(!$dets{"yara.YaraScore"} && $dets{"yara.YaraMeta"}, "tuning: disable a yara rule");

$tune = writeTuning("unmatched.yml", "disable:\n  - id: [nothing.here, also.nothing]\n    severity: high\n");
like(tuneLog("$rulesOpts $tune"), qr/WARNING - \S+unmatched.yml disable entry 1 doesn't match any rule yet/, "tuning: warns about entries that match nothing");

$out = runCapture("test", "$rulesOpts -o detectionsTuning=$dir/missing.yml", "pcap/http-301-get.pcap");
is(scalar @{$out->{detections}}, 1, "tuning: a missing file isn't an error");
like(tuneLog("$rulesOpts -o detectionsTuning=$dir/missing.yml"), qr/missing.yml doesn't exist yet/, "tuning: a missing file is noted");

$tune = writeTuning("bad.yml", "disable:\n  - idd: foo\n");
like(tuneLog("$rulesOpts $tune"), qr/unknown key idd.*\n.*FATAL CONFIG ERROR - Fix the detection tuning file/s, "tuning: bad key is fatal at startup");
$tune = writeTuning("badset.yml", "modify:\n  - id: test.redirect\n    set:\n      sid: 5\n");
like(tuneLog("$rulesOpts $tune"), qr/set: can't change sid/, "tuning: set only changes some options");

$tune = writeTuning("sigma.yml", "disable:\n  - sigma-level: critical\nmodify:\n  - sigma-tags: attack.t1105\n    sigma-status: test\n    set:\n      severity: info\n");
$out = runCapture("test", "$sigma $tune", "pcap/http-301-get.pcap");
%dets = map { $_->{body}->{rule}->{id} => $_->{body} } @{$out->{detections}};
eq_or_diff([$dets{"${sigmaId}1"}->{event}->{severity}, $dets{"${sigmaId}1"}->{arkime}->{severity_original}], [4, "high"], "tuning: sigma tags and status");
$out = runCapture("test", "$sigma $tune", "pcap/openssl-tls1.pcap");
is(scalar @{$out->{detections}}, 0, "tuning: sigma level");

$tune = writeTuning("empty.yml", "disable:\n#  - id: test.redirect\nenable:\nmodify:\n  - id: test.redirect\n    set:\n      severity: high\n");
$out = runCapture("test", "$rulesOpts $tune", "pcap/http-301-get.pcap");
is($out->{detections}->[0]->{body}->{event}->{severity}, 1, "tuning: empty sections are empty lists");

$tune = writeTuning("files.yml", "disable:\n  - file: '*/PYTHONDETECT.py'\nmodify:\n  - file: '*/test.rules.yml'\n    set:\n      severity: info\n");
$out = runCapture("test", "-o plugins= -o rulesFiles= -o disablePython=false -o detectionsDir=$dir/dets $tune", "pcap/http-301-get.pcap");
eq_or_diff([map { [$_->{body}->{rule}->{id}, $_->{body}->{event}->{severity}] } @{$out->{detections}}], [["test.redirect", 4]], "tuning: file matches python scripts and rules files");

SKIP: {
    skip "lua plugin isn't built", 1 if (! -f "../capture/plugins/lua.so");
    $tune = writeTuning("lua.yml", "modify:\n  - file: '*/test.lua'\n    set:\n      severity: high\n      category: tuned-lua\n");
    $out = runCapture("test", "-o plugins=lua.so -o rulesFiles= -o detectionsDir=detections -o 'disableDetections=test.rules.yml;test.py;net.sigma.yml;allevents.so' $tune", "pcap/dns-error.pcap");
    eq_or_diff([map { [$_->{body}->{rule}->{id}, $_->{body}->{event}->{severity}, $_->{body}->{rule}->{category}] } @{$out->{detections}}], [["test.lua-nxdomain", 1, "tuned-lua"]], "tuning: file matches lua scripts");
}

# A pcap with a tcp session for each flow, a list of [1 for the client or 0 for the server, data], from port 50301 up
sub writeTcpPcap {
    my ($file, @flows) = @_;
    my ($port, $sec, $out) = (50300, 1766600000, pack("VvvVVVV", 0xa1b2c3d4, 2, 4, 0, 0, 65535, 1));
    foreach my $flow (@flows) {
        my @seq = (2000, 1000);
        $port++;
        foreach my $p ([1, 0x02, ""], [0, 0x12, ""], [1, 0x10, ""], (map { [$_->[0], 0x18, $_->[1]] } @$flow), [1, 0x11, ""], [0, 0x11, ""], [1, 0x10, ""]) {
            my ($c, $flags, $data) = @$p;
            my $tcp = pack("nnNNCCnnn", $c ? ($port, 80) : (80, $port), $seq[$c], $seq[1 - $c], 0x50, $flags, 65535, 0, 0) . $data;
            my @ips = map { pack("C4", 10, 9, 92, $_) } ($c ? (1, 2) : (2, 1));
            my $ip = pack("CCnnnCCna4a4", 0x45, 0, 20 + length($tcp), 0, 0x4000, 64, 6, 0, @ips);
            my $sum = unpack("%32n*", $ip);
            $sum = ($sum & 0xffff) + ($sum >> 16) while ($sum >> 16);
            substr($ip, 10, 2) = pack("n", ~$sum & 0xffff);
            my $packet = "\x02\0\0\0\0\x02\x02\0\0\0\0\x01\x08\0" . $ip . $tcp;
            $out .= pack("VVVV", $sec++, 0, length($packet), length($packet)) . $packet;
            $seq[$c] += length($data) + ($flags & 0x03 ? 1 : 0);
        }
    }
    open(my $fh, '>:raw', $file) or die $!;
    print $fh $out;
    close($fh);
}
# An http/2 frame of type and flags for stream 1 unless it is another, and its headers without compression
sub h2Frame {
    my ($type, $flags, $data, $stream) = @_;
    return substr(pack("N", length($data)), 1) . pack("CCN", $type, $flags, $type == 4 ? 0 : $stream // 1) . $data;
}
sub h2Headers {
    my $out = "";
    while (@_) { $out .= "\0" . pack("C/aC/a", splice(@_, 0, 2)); }
    return $out;
}

# An http/2 packet larger than the parser's buffer, as network cards merge them, is the same as in many packets
my $h2Get = sub { return h2Frame(1, 5, h2Headers(":method", "GET", ":scheme", "http", ":path", "/$_[0]", ":authority", "h2.example"), $_[0]); };
my $h2Res = join("", h2Frame(1, 4, h2Headers(":status", "200", "server", "first")), (map { h2Frame(0, 0, $_ x 16384) } ("a", "b")), h2Frame(0, 9, "\x0a" . ("c" x 5000) . ("\0" x 10)),
                 h2Frame(1, 4, h2Headers(":status", "404", "server", "last"), 3), (map { h2Frame(0, 0, $_ x 700, 3) } ("d" .. "k")), h2Frame(0, 1, "end", 3));
my @h2Start = ([1, "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n" . h2Frame(4, 0, "")], [0, h2Frame(4, 0, "")], [1, $h2Get->(1) . $h2Get->(3)]);
writeTcpPcap("$dir/h2big.pcap", [@h2Start, [0, $h2Res]], [@h2Start, map { [0, $_] } unpack("(a1000)*", $h2Res)]);
$out = runCapture("test", "-o rulesFiles= -o detectionsDir=", "$dir/h2big.pcap");
my ($h2Big, $h2Small) = map { $_->{body}->{http} } sort { $a->{body}->{source}->{port} <=> $b->{body}->{source}->{port} } @{$out->{sessions3}};
eq_or_diff([[sort @{$h2Big->{statuscode} // []}], [sort @{$h2Big->{md5} // []}]],
           [[200, 404], [sort(md5_hex(("a" x 16384) . ("b" x 16384) . ("c" x 5000)), md5_hex(join("", map { $_ x 700 } ("d" .. "k")) . "end"))]],
           "http2: all of a packet larger than the buffer");
eq_or_diff($h2Big, $h2Small, "http2: the same in one packet as in many");

# Padding split between packets isn't part of the body: after the frame header, in the padding, and a packet of only padding
my $h2Pad = h2Frame(1, 4, h2Headers(":status", "200")) . h2Frame(0, 9, "\x0a" . "body" . ("\0" x 10));
writeTcpPcap("$dir/h2pad.pcap", map { my $end = $_; [@h2Start, map { [0, $_] } (substr($h2Pad, 0, -$end), unpack("(a4)*", substr($h2Pad, -$end)))] } (15, 7, 10));
$out = runCapture("test", "-o rulesFiles= -o detectionsDir=", "$dir/h2pad.pcap");
eq_or_diff([map { $_->{body}->{http}->{md5} } @{$out->{sessions3}}], [([md5_hex("body")]) x 3], "http2: padding split between packets");

# The bytes of http bodies: whole, split, chunked, compressed, not really compressed, empty, cut off and http/2
SKIP: {
    skip "lua plugin isn't built", 4 if (! -f "../capture/plugins/lua.so");

    # A POST and its response, both with the same body, in packets of up to 100 bytes
    my $post = sub {
        my ($sent, $headers) = @_;
        $headers //= "Content-Length: " . length($sent) . "\r\n";
        my @pieces = unpack("(a100)*", $sent);
        return [[1, "POST /up HTTP/1.1\r\nHost: body.example\r\n$headers\r\n"], (map { [1, $_] } @pieces), [0, "HTTP/1.1 200 OK\r\n$headers\r\n"], (map { [0, $_] } @pieces)];
    };

    my $body = "user=bob&text=" . ("abcdefghij" x 20);
    gzip(\$body => \my $gz) or die;
    my $chunked = join("", map { sprintf("%x\r\n%s\r\n", length($_), $_) } unpack("(a70)*", $body)) . "0\r\n\r\n";
    my $gzHeaders = "Content-Encoding: gzip\r\nContent-Length: ";
    writeTcpPcap("$dir/body.pcap",
                 $post->($body),                                                              # 50301
                 $post->($chunked, "Transfer-Encoding: chunked\r\n"),
                 $post->($gz, $gzHeaders . length($gz) . "\r\n"),
                 $post->($body, $gzHeaders . length($body) . "\r\n"),
                 $post->(""),                                                                 # 50305
                 [@{$post->("first")}, @{$post->($body)}],
                 [[1, "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n" . h2Frame(4, 0, "")], [0, h2Frame(4, 0, "")],
                  [1, h2Frame(1, 4, h2Headers(":method", "POST", ":scheme", "http", ":path", "/up", ":authority", "body.example", "content-encoding", "gzip"))],
                  [1, h2Frame(0, 0, substr($gz, 0, 20))], [1, h2Frame(0, 1, substr($gz, 20))],
                  [0, h2Frame(1, 4, h2Headers(":status", "200"))], [0, h2Frame(0, 0, substr($body, 0, 100))], [0, h2Frame(0, 1, substr($body, 100))]],
                 $post->($body, "Content-Length: 5000\r\n"));                                 # 50308, the request never ends
    open(my $lua, '>', "$dir/body.lua") or die;
    print $lua <<'LUA';
local det = Arkime.detection_define("body", {name = "body", ruleset = "test"})
local pieces = {}
for _, side in ipairs({"request", "response"}) do
    Arkime.on("http." .. side .. ".body", function(session, data, offset, num)
        local p = pieces[side .. num] or ""
        pieces[side .. num] = offset == #p and p .. data or "bad offset"
    end)
end
Arkime.on("http.response.done", function(session, statuscode, bodylen, num)
    session:detect(det, "body", {request = pieces["request" .. num] or "none", response = pieces["response" .. num] or "none"}, tostring(num))
    pieces = {}
end)
LUA
    close($lua);
    my $run = sub {
        my $out = runCapture("test", "-o packetThreads=1 -o plugins=lua.so -o rulesFiles= -o detectionsDir= -o luaFiles=$dir/body.lua $_[0]", $_[1] // "$dir/body.pcap");
        my %bodies;
        push @{$bodies{$_->{body}->{source}->{port}}}, $_->{body}->{arkime}->{evidence} foreach (@{$out->{detections}});
        return \%bodies;
    };
    my $both = {request => $body, response => $body};
    my %expected = (50301 => [$both], 50302 => [$both], 50303 => [$both], 50304 => [$both], 50305 => [{request => "none", response => "none"}],
                    50306 => [{request => "first", response => "first"}, $both], 50307 => [$both]);
    my $bodies = $run->("");
    eq_or_diff([sort keys %$bodies], [sort keys %expected], "body events: a done event for each whole body");
    eq_or_diff($bodies, \%expected, "body events: the pieces are in order and decompressed");
    eq_or_diff($run->("-o httpDecompressBodies=true"), \%expected, "body events: the same with httpDecompressBodies");

    # Only HEADERS and DATA have END_STREAM, the same bit in a WINDOW_UPDATE, an unknown frame or a CONTINUATION means nothing
    my $h2Post = sub {
        my ($extra, $split) = @_;
        my $post = h2Headers(":method", "POST", ":scheme", "http", ":path", "/up", ":authority", "body.example");
        my @headers = $split ? (h2Frame(1, 0, substr($post, 0, 20)) . h2Frame(9, 5, substr($post, 20))) : (h2Frame(1, 4, $post));
        return [[1, "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n" . h2Frame(4, 0, "")], [0, h2Frame(4, 0, "")],
                (map { [1, $_] } (@headers, $extra, h2Frame(0, 1, $body))), (map { [0, $_] } (h2Frame(1, 4, h2Headers(":status", "200")), $extra, h2Frame(0, 1, $body)))];
    };
    writeTcpPcap("$dir/h2flag.pcap", $h2Post->(h2Frame(8, 1, "\0\0\1\0")), $h2Post->(h2Frame(0x42, 1, "grease")), $h2Post->(h2Frame(2, 1, "\0\0\0\0\1")), $h2Post->("", 1));
    eq_or_diff($run->("", "$dir/h2flag.pcap"), {map { ($_ => [$both]) } (50301 .. 50304)}, "http2: the END_STREAM bit in other frames doesn't end a body");
}

# Responses that never have a body, whatever length they say, don't take the ones after them
sub httpFlow {
    return [map { [$_ =~ /^HTTP/ ? 0 : 1, $_] } @_];
}
my $httpGet = sub { return "$_[0] $_[1] HTTP/1.1\r\nHost: h.example\r\n\r\n"; };
my $notFound = "HTTP/1.1 404 Not Found\r\nContent-Length: 6\r\n\r\nabcdef";
writeTcpPcap("$dir/nobody.pcap",
             httpFlow($httpGet->("HEAD", "/a"), "HTTP/1.1 200 OK\r\nContent-Length: 6000\r\n\r\n", $httpGet->("GET", "/b"), $notFound),
             httpFlow($httpGet->("HEAD", "/a"), "HTTP/1.1 200 OK\r\n\r\n", $httpGet->("GET", "/b"), $notFound),
             httpFlow($httpGet->("HEAD", "/a"), "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n", $httpGet->("GET", "/b"), $notFound),
             httpFlow($httpGet->("GET", "/a"), "HTTP/1.1 304 Not Modified\r\nContent-Length: 6000\r\n\r\n", $httpGet->("GET", "/b"), $notFound),
             httpFlow($httpGet->("GET", "/a"), "HTTP/1.1 204 No Content\r\nContent-Length: 6000\r\n\r\n", $httpGet->("GET", "/b"), $notFound),
             httpFlow($httpGet->("GET", "/a") . $httpGet->("HEAD", "/b") . $httpGet->("GET", "/c"), "HTTP/1.1 200 OK\r\nContent-Length: 3\r\n\r\nxyz",
                      "HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 206 OK\r\nContent-Length: 6000\r\n\r\n$notFound"));
$out = runCapture("test", "-o rulesFiles= -o detectionsDir=", "$dir/nobody.pcap");
my @http = map { $_->{body} } sort { $a->{body}->{source}->{port} <=> $b->{body}->{source}->{port} } @{$out->{sessions3}};
eq_or_diff([map { join(" ", sort @{$_->{http}->{statuscode}}) } @http], ["200 404", "200 404", "200 404", "304 404", "204 404", "100 200 206 404"], "http: responses after one to a HEAD, a 304 or a 204");
eq_or_diff([map { [sort @{$_->{http}->{md5}}] } @http], [([md5_hex("abcdef")]) x 5, [sort(md5_hex("abcdef"), md5_hex("xyz"))]], "http: only the real bodies are hashed");
eq_or_diff([grep { exists $_->{tags} } @http], [], "http: none of them are a parse error");

# A response is done while the next request is partly read: in a header name, a url and a cookie
my $okay = "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n";
my $first = $httpGet->("GET", "/first");
my $third = "GET /third HTTP/1.1\r\nHost: h.example\r\nUser-Agent: realua\r\nCookie: one=1; two=2\r\nAuthorization: Basic Ym9iOnB3\r\n\r\n";
writeTcpPcap("$dir/interleave.pcap", map { my $at = index($third, $_); httpFlow($first . substr($third, 0, $at), $okay, substr($third, $at), $okay) } ("GET", "hird", "example", "-Agent", "ua\r", "two", "nB3"));
$out = runCapture("test", "-o rulesFiles= -o detectionsDir=", "$dir/interleave.pcap");
@http = map { $_->{body} } sort { $a->{body}->{source}->{port} <=> $b->{body}->{source}->{port} } @{$out->{sessions3}};
eq_or_diff([map { $_->{http} } @http], [($http[0]->{http}) x 7], "http: a response in the middle of the next request changes nothing");
eq_or_diff([[sort @{$http[0]->{http}->{uri}}], $http[0]->{http}->{useragent}, [sort @{$http[0]->{http}->{cookieKey}}], $http[0]->{http}->{user}],
           [["h.example/first", "h.example/third"], ["realua"], ["one", "two"], ["bob"]], "http: the values of the next request are whole");

# More than one Host, only the first counts, and one in the trailers isn't the next request's
my $hosts = sub { return "GET /dup HTTP/1.1\r\n" . join("", map { "Host: $_\r\n" } @_) . "X-This-Is-A-Very-Long-Header-Name-For-Testing-Purposes: v\r\n\r\n"; };
writeTcpPcap("$dir/hosts.pcap", httpFlow($hosts->("evil.example", "good.example"), $okay), httpFlow($hosts->("", "evil.example"), $okay), httpFlow($hosts->("one.example"), $okay, $hosts->("two.example"), $okay),
             httpFlow("POST /dup HTTP/1.1\r\nHost: one.example\r\nTransfer-Encoding: chunked\r\n\r\n1\r\na\r\n0\r\nHost: trailer.example\r\n\r\n", $okay, $hosts->("two.example"), $okay));
$out = runCapture("test", "-o rulesFiles= -o detectionsDir=", "$dir/hosts.pcap");
@http = map { $_->{body} } sort { $a->{body}->{source}->{port} <=> $b->{body}->{source}->{port} } @{$out->{sessions3}};
eq_or_diff([map { [sort @{$_->{http}->{uri}}] } @http], [["evil.example/dup"], ["evil.example/dup"], ["one.example/dup", "two.example/dup"], ["one.example/dup", "two.example/dup"]], "http: the url has the first Host");
eq_or_diff([map { $_->{tags} // [] } @http], [["http:multiple-hosts"], [], [], []], "http: more than one Host is tagged");
is($http[3]->{http}->{hostCnt}, 3, "http: the last trailer and the next request's first header are apart");
ok((grep { $_ eq "x-this-is-a-very-long-header-name-for-testing-purposes" } @{$http[0]->{http}->{requestHeader}}), "http: a header name longer than 39 characters");

# except leaves out the sessions its expression matches
sub exceptIds {
    my ($opts, $pcap, $entries) = @_;
    my $o = runCapture("test", "$opts " . writeTuning("except.yml", "except:\n$entries"), $pcap);
    return join(",", sort map { $_->{body}->{rule}->{id} } @{$o->{detections} || []});
}
my $http = "pcap/http-301-get.pcap";
is(exceptIds($rulesOpts, $http, "  - id: test.redirect\n    expression: ip.dst == 192.30.252.0/24 && http.statuscode == 301\n"), "", "except: matching session");
is(exceptIds($rulesOpts, $http, "  - id: test.redirect\n    expression: ip.dst == 192.0.2.1\n"), "test.redirect", "except: session that doesn't match");
is(exceptIds($rulesOpts, $http, "  - id: other.*\n    expression: ip.dst == 192.30.252.130\n"), "test.redirect", "except: another rule's entry");
is(exceptIds($rulesOpts, $http, "  - id: test.redirect\n    expression: port.dst == 81\n  - ruleset: test\n    expression: port.dst == 80\n"), "", "except: any entry can match");
is(exceptIds($rulesOpts, $http, "  - id: test.redirect\n    expression: ip.dst == \$capnetsnever\n"), "test.redirect", "except: an ip shortcut that doesn't exist matches nothing");
my $sigmaAll = exceptIds($sigma, $http, "  - ruleset: sigma\n    expression: port.dst == 81\n");
my $sigmaSome = exceptIds($sigma, $http, "  - id: ${sigmaId}1\n    expression: host.http == EXISTS! && port.dst == 80\n");
is($sigmaSome, join(",", grep { $_ ne "${sigmaId}1" } split(/,/, $sigmaAll)), "except: only the sigma rule named");
isnt($sigmaSome, $sigmaAll, "except: the sigma rule was raised without it");
my $yaraIds = exceptIds("-o plugins= -o yara=detections.yara -o yaraDetections=true", "pcap/pop3-tag.pcap", "  - id: yara.YaraScore\n    expression: port.dst == 110\n");
ok($yaraIds !~ /YaraScore/ && $yaraIds =~ /YaraMeta/, "except: a yara rule");
$tune = writeTuning("except-suricata.yml", "except:\n  - id: suricata.1.2000001\n    expression: ip.src == 10.180.156.141\n");
$out = runCapture("suricata", "-o suricataAlertFile=$dir/eve.json -o suricataExpireMinutes=10000000 $tune", $http);
eq_or_diff([map { $_->{body}->{rule}->{id} } @{$out->{detections}}], ["suricata.1.2000002"], "except: a suricata signature");
eq_or_diff([map { $_->{rule} } @{$out->{sessions3}->[0]->{body}->{detection}}], ["suricata.1.2000002"], "except: not on the session either");

my $exceptLog = tuneLog("$rulesOpts --debug " . writeTuning("except.yml", "except:\n  - id: test.redirect\n    expression: port.dst == 80\n  - id: nothing.here\n    expression: port.dst == 80\n"));
like($exceptLog, qr/Detection tuning: 0 rules disabled, 0 enabled again, 0 modified, 1 with exceptions/, "except: count");
like($exceptLog, qr/Detection test.redirect not raised, \S+except.yml except entry 1 matches/, "except: debug says which entry");
like($exceptLog, qr/except entry 2 doesn't match any rule yet/, "except: warns about an entry that matches no rule");
like(tuneLog("$rulesOpts " . writeTuning("bad.yml", "except:\n  - id: test.redirect\n    expression: nofield == 1\n")), qr/except entry 1 expression error: .*FATAL CONFIG ERROR - Fix the detection tuning file/s, "except: a bad expression is fatal at startup");
like(tuneLog("$rulesOpts " . writeTuning("bad.yml", "except:\n  - id: test.redirect\n")), qr/except entry 1 needs an expression:/, "except: needs an expression");
like(tuneLog("$rulesOpts " . writeTuning("bad.yml", "disable:\n  - id: test.redirect\n    expression: port.dst == 80\n")), qr/disable entry 1 has expression:, which only except entries can have/, "except: only except has expressions");

# A detection raised by rules in two files, disabling one file's rules keeps the other's
mkdir "$dir/shared" or die;
foreach my $f ("a", "b") {
    open(my $in, '<', "detections.rules.yml") or die;
    open(my $fh, '>', "$dir/shared/$f.rules.yml") or die;
    print $fh map { s/Redirect from a web server/Redirect \U$f/r } <$in>;
    close($fh);
    close($in);
}
foreach my $f ("a", "b") {
    $tune = writeTuning("shared-$f.yml", "disable:\n  - file: '*/$f.rules.yml'\n");
    $out = runCapture("test", "-o plugins= -o rulesFiles= -o detectionsDir=$dir/shared $tune", "pcap/http-301-get.pcap");
    is(scalar @{$out->{detections}}, 1, "tuning: disabling $f.rules.yml keeps the other file's rule raising the shared detection");
}
like(tuneLog("-o plugins= -o rulesFiles= -o detectionsDir=$dir/shared"), qr/WARNING - Detection test.redirect is raised by rules in \S+a.rules.yml and \S+b.rules.yml/, "tuning: warns about a detection raised from two files");

# Its record has each distinct definition of the rules raising it, not of one tuned off
mkdir "$dir/defs" or die;
my %defExpr = (a => "protocols == http", b => "port.dst == 80", c => "protocols == http");
foreach my $f (sort keys %defExpr) {
    open(my $fh, '>', "$dir/defs/$f.rules.yml") or die;
    print $fh "version: 1\nrules:\n  - name: \"Def \U$f\E\"\n    when: \"fieldSet\"\n    expression: $defExpr{$f}\n    detect:\n      id: test.defs\n      name: Shared definitions\n";
    close($fh);
}
sub definitions {
    my ($opts, $rulesDir) = @_;
    my $o = runCapture("test", "-o plugins= -o rulesFiles= -o detectionsDir=$rulesDir $opts", "pcap/http-301-get.pcap");
    my %seen;
    return [grep { !$seen{$_}++ } map { $_->{body}->{rule}->{definition} } @{$o->{detections}}];
}
eq_or_diff(definitions("", "$dir/defs"), ["protocols == http\n---\nport.dst == 80"], "definition: each distinct one of the rules sharing a detection");
$tune = writeTuning("defs-a.yml", "disable:\n  - file: '*/a.rules.yml'\n");
eq_or_diff(definitions($tune, "$dir/defs"), ["port.dst == 80\n---\nprotocols == http"], "definition: a rule tuned off before the others is left out");
$tune = writeTuning("defs-b.yml", "disable:\n  - file: '*/b.rules.yml'\n");
eq_or_diff(definitions($tune, "$dir/defs"), ["protocols == http"], "definition: a rule tuned off after another is left out");

# A long definition is cut at 4 KB on a character boundary
mkdir "$dir/longdef" or die;
open($fh, '>:utf8', "$dir/longdef/long.rules.yml") or die;
print $fh "version: 1\nrules:\n  - name: \"Long\"\n    when: \"fieldSet\"\n    fields:\n      protocols: [http, " . join(", ", map { "pr\x{f8}to$_" } 1..2000) . "]\n    detect:\n      id: test.longdef\n";
close($fh);
my ($longDef) = @{definitions("", "$dir/longdef")}; # from_json leaves it UTF-8 bytes
my $longChars = $longDef;
ok($longDef =~ /^protocols: http, pr\xc3\xb8to1, .*\.\.\.$/s && length($longDef) <= 4099 && length($longDef) > 4090 && utf8::decode($longChars), "definition: cut at 4 KB on a character boundary, ending in ...");

### A running capture picks up tuning changes, held open on a fifo with --command-wait so files are checked every second
my $live = "$dir/live";
mkdir $live or die;
mkdir "$live/etc" or die;
system("/bin/cp", "detections.rules.yml", "$live/etc/a.rules.yml") == 0 or die;
open(my $in, '<', "detections.rules.yml") or die;
open(my $fh, '>', "$live/etc/b.rules.yml") or die;
print $fh map { s/test.redirect/test.redirect-b/r } <$in>;
close($fh);
close($in);
my $liveTuning = "$live/etc/detections.tuning.yml";
open($fh, '>', $liveTuning) or die;
print $fh "disable:\n  - id: test.redirect-b\n";
close($fh);
system("mkfifo", "$live/fifo") == 0 or die;

my $writer = fork();
if ($writer == 0) {
    open(my $fifo, '>', "$live/fifo") or exit 1;
    open(my $pcap, '<', "pcap/http-301-get.pcap") or exit 1;
    read($pcap, my $header, 24);
    print $fifo $header;
    $fifo->flush();
    sleep 60;
    exit 0;
}
my $capture = fork();
if ($capture == 0) {
    open(STDOUT, '>>', "$live/log") or exit 1;
    open(STDERR, '>&', \*STDOUT) or exit 1;
    exec("../capture/capture", "-c", "config.test.ini", "-n", "test", "--regressionTests", "--tests", "--command-wait",
         "-o", "plugins=", "-o", "rulesFiles=$live/etc", "-o", "detectionsTuning=$liveTuning", "-r", "$live/fifo");
    exit 1;
}

# The log once it matches, or after secs
sub waitLog {
    my ($re, $secs) = @_;
    my $log = "";
    for (my $i = 0; $i < $secs * 5; $i++) {
        if (open(my $lh, '<', "$live/log")) {
            local $/;
            $log = <$lh>;
            close($lh);
        }
        return $log if ($log =~ $re);
        select(undef, undef, undef, 0.2);
    }
    return $log;
}
sub liveSince {
    my ($marker) = @_;
    my $log = waitLog(qr/\Q$marker\E/, 1);
    return substr($log, index($log, $marker));
}
sub liveMark {
    my ($marker) = @_;
    open(my $lh, '>>', "$live/log") or die;
    print $lh "$marker\n";
    close($lh);
}

like(waitLog(qr/Detection tuning:/, 15), qr/Detection tuning: 1 rules disabled, 0 enabled again, 0 modified/, "tuning live: loads at startup");

liveMark("== unrelated");
open($fh, '>', "$live/etc/unrelated.txt") or die;
close($fh);
waitLog(qr/NEVER/, 4);
unlike(liveSince("== unrelated"), qr/Reloading the detection tuning/, "tuning live: an unrelated file in the directory doesn't reload");

liveMark("== edited");
open($fh, '>', $liveTuning) or die;
print $fh "modify:\n  - id: test.redirect\n    set:\n      severity: low\nexcept:\n  - id: test.redirect\n    expression: port.dst == 81\n";
close($fh);
unlink("$live/etc/b.rules.yml") or die;
waitLog(qr/== edited.*Detection tuning:/s, 15);
my $since = liveSince("== edited");
like($since, qr/Reloading the detection tuning/, "tuning live: an edited file reloads");
like($since, qr/Detection tuning: 0 rules disabled, 0 enabled again, 1 modified, 1 with exceptions/, "tuning live: the new tuning is used");
ok(kill(0, $capture) && $since !~ /FATAL/, "tuning live: a rules file deleted at the same time doesn't stop capture");

liveMark("== bad");
open($fh, '>', $liveTuning) or die;
print $fh "disable: [\n";
close($fh);
waitLog(qr/== bad.*Keeping the detection tuning/s, 15);
$since = liveSince("== bad");
like($since, qr/Parse error/, "tuning live: a parse error is logged");
like($since, qr/Keeping the detection tuning from before/, "tuning live: a bad file keeps the tuning from before");
ok(kill(0, $capture), "tuning live: capture is still running");

liveMark("== badexpr");
open($fh, '>', $liveTuning) or die;
print $fh "except:\n  - id: test.redirect\n    expression: nofield == 1\n";
close($fh);
like(waitLog(qr/== badexpr.*Keeping the detection tuning/s, 15), qr/== badexpr.*except entry 1 expression error/s, "tuning live: a bad expression keeps the tuning from before");

kill('TERM', $capture, $writer);
waitpid($capture, 0);
waitpid($writer, 0);

my $log = `../capture/capture -c config.test.ini -n test --regressionTests --tests $sigma --debug -r pcap/http-301-get.pcap 2>/dev/null`;
like($log, qr/Skipping Sigma rule 'Endpoint process', log source windows\/process_creation\/ isn't network traffic/, "sigma: skips endpoint rules");
like($log, qr/Skipping Sigma rule 'Unmapped field', field cs-cookie has no Arkime field/, "sigma: skips unmapped fields");
like($log, qr/Skipping Sigma rule 'Aggregation', aggregations aren't supported/, "sigma: skips aggregations");
like($log, qr/Skipping Sigma rule 'Keywords', selection keywords is a keyword search/, "sigma: skips keywords");
like($log, qr/Loaded 7 Sigma rules, skipped 5\n/, "sigma: counts");
like($log, qr/\QSigma rule 'Dollar brace' is ip.src == \E\$\Qinternal && protocols == [http,http2] && http.method == EXISTS! && ((http.user-agent == \/(?is)\$\{env\:path\}\/))\E/, "sigma: a \${name} value is literal, not a config value");
like($log, qr/Sigma rule 'Expand' is \(ip.dst == \$capnetsnever\)/, "sigma: expand placeholder is an ip shortcut");
like($log, qr/Skipping Sigma rule 'Expand string', host.http isn't an ip field, expand only works with ip shortcuts/, "sigma: expand only on ip fields");
my ($conversions) = $log =~ /Sigma rule 'Conversions' is (.*)/;
is($conversions, 'protocols.confirmed == [http,http2] && http.method == EXISTS! && ((((http.uri == "*d2hvYW1p*" || http.uri == "*dob2Fta*" || http.uri == "*3aG9hbW*")) || (http.uri == /(?s:.*)(?i:\/etc\/passwd$)(?s:.*)/) || (http.user-agent == /(?is)Mozilla.5\.0.*/) || (http.method == "POST") || (http.request.referer != EXISTS!) || (ip.src == 10.0.0.0/8) || (http.statuscode >= 500) || (host.http == /(?s:.*)(?i:^www\.)(?s:.*)/) || ((http.uri.path == /(?is).*\*.*/ && http.uri.path == /(?is).*\"q\".*/))) && !(ip.src == EXISTS!))', "sigma: modifiers, wildcards and case");

# [sigma-fields] maps more fields
system("/bin/cp", "config.test.ini", "$dir/sigma.ini") == 0 or die;
open my $ini, '>>', "$dir/sigma.ini" or die;
print $ini "\n[sigma-fields]\ncs-cookie=http.cookie.value\n";
close $ini;
$log = `../capture/capture -c $dir/sigma.ini -n test --regressionTests --tests $sigma --debug -r pcap/http-301-get.pcap 2>/dev/null`;
like($log, qr/Sigma rule 'Unmapped field' is ip.src == \$internal && protocols == \[http,http2\] && http.method == EXISTS! && \(\(http.cookie.value == \/\(\?is\)\.\*session\.\*\/\)\)/, "sigma: sigma-fields adds a field");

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
---
title: Zeek ssl service
id: scoped-7
logsource: {product: zeek, service: conn}
detection: {selection: {service: [ssl, rfb, ldap_tcp]}, condition: selection}
---
title: Webserver get
id: scoped-8
logsource: {category: webserver}
detection: {selection: {cs-method: GET}, condition: selection}
YML
close $scoped;
my $scopedOpts = "-o plugins= -o rulesFiles= -o detectionsDir=$dir/scoped";
$log = `../capture/capture -c config.test.ini -n test --regressionTests --tests $scopedOpts --debug -r pcap/http-301-get.pcap 2>/dev/null`;
like($log, qr/Sigma rule 'Outside rdp' is protocols.confirmed == rdp && \(!\(ip.src == 192.0.2.0\/24\)\)\n/, "sigma: zeek rdp checks the protocol");
unlike($log, qr/Skipping Sigma rule/, "sigma: cs-uri, certificate.serial and certificate.key_length load");
like($log, qr/Sigma rule 'Zeek ssl service' is \(\(protocols.confirmed == \/\(\?is\)tls\/ \|\| protocols.confirmed == \/\(\?is\)vnc\/ \|\| protocols.confirmed == \/\(\?is\)ldap\/\)\)/,
     "sigma: zeek conn services ssl, rfb and ldap_tcp are the tls, vnc and ldap protocols the server answered in");
$out = runCapture("test", $scopedOpts, "pcap/dns-udp.pcap");
eq_or_diff($out->{detections} // [], [], "sigma: no rule fires on another protocol's sessions");
# 198.51.100.8 gets an answer, 198.51.100.9 only sends the RDP request
$out = runCapture("test", $scopedOpts, "pcap/arkime_detections_synthetic.pcap");
eq_or_diff([map { $_->{body}->{source}->{ip} } grep { $_->{body}->{rule}->{id} eq "sigma.scoped-1" } @{$out->{detections}}], ["198.51.100.8"], "sigma: zeek rdp needs the server to answer");
$out = runCapture("test", $scopedOpts, "pcap/http-301-get.pcap");
eq_or_diff([sort map { $_->{body}->{rule}->{id} } @{$out->{detections}}], ["sigma.scoped-2", "sigma.scoped-4", "sigma.scoped-8"], "sigma: http, proxy and webserver rules fire on http");
like($log, qr/Sigma rule 'Webserver get' is protocols.confirmed == \[http,http2\] && http.method == EXISTS! && \(/, "sigma: webserver needs the server to answer");
# Only the first 4 packets, the handshake and the request, so the server never answers it
open(my $fullFh, '<:raw', "pcap/http-301-get.pcap") or die;
my $fullPcap = do { local $/; <$fullFh> };
close($fullFh);
my $pcapEnd = 24;
$pcapEnd += 16 + unpack("V", substr($fullPcap, $pcapEnd + 8, 4)) for (1..4);
open(my $noAnswerFh, '>:raw', "$dir/http-no-answer.pcap") or die;
print $noAnswerFh substr($fullPcap, 0, $pcapEnd);
close($noAnswerFh);
$out = runCapture("test", $scopedOpts, "$dir/http-no-answer.pcap");
eq_or_diff([sort map { $_->{body}->{rule}->{id} } @{$out->{detections}}], ["sigma.scoped-2", "sigma.scoped-4"], "sigma: a request nothing answers matches http and proxy rules but not webserver");
# The same session from an outside client to an inside server
(my $inbound = $fullPcap) =~ s/\x0a\xb4\x9c\x8d/\xcb\x00\x71\x05/g;
$inbound =~ s/\xc0\x1e\xfc\x82/\x0a\x01\x01\x01/g;
open(my $inboundFh, '>:raw', "$dir/http-inbound.pcap") or die;
print $inboundFh $inbound;
close($inboundFh);
$out = runCapture("test", $scopedOpts, "$dir/http-inbound.pcap");
eq_or_diff([map { "$_->{body}->{source}->{ip} $_->{body}->{destination}->{ip}" } @{$out->{sessions3}}], ["203.0.113.5 10.1.1.1"], "sigma: the inbound session");
eq_or_diff([sort map { $_->{body}->{rule}->{id} } @{$out->{detections}}], ["sigma.scoped-2", "sigma.scoped-8"], "sigma: an outside client matches http and webserver rules but not proxy");
$out = runCapture("test", $scopedOpts, "pcap/openssl-tls1.pcap");
eq_or_diff([sort map { $_->{body}->{rule}->{id} } @{$out->{detections}}], ["sigma.scoped-5", "sigma.scoped-6", "sigma.scoped-7"], "sigma: certificate serial and key length, and the zeek ssl service");

# A zeek x509 rule matches the server's certs or the client's, not some of each
mkdir("$dir/x509") or die;
open my $x509, '>', "$dir/x509/x509.sigma.yml" or die;
my $n = 0;
print $x509 join("---\n", map { "title: x509 " . ++$n . "\nid: x509-$n\nlogsource: {product: zeek, service: x509}\ndetection: {$_}\n" } (
    'selection: {certificate.serial: D075A8A00D0454A8}, condition: selection',
    'selection: {certificate.serial: D075A8A00D0454A8, client_cert: true}, condition: selection',
    'selection: {certificate.serial: D075A8A00D0454A8, client_cert: false}, condition: selection',
    'selection: {certificate.serial: B27E45D092B4DDDF, client_cert: true}, condition: selection',
    'selection: {certificate.key_length: 1024}, filter: {certificate.serial: B27E45D092B4DDDF}, condition: selection and not filter',
    'selection: {certificate.serial: [B27E45D092B4DDDF, D075A8A00D0454A8]}, condition: not selection',
    'selection: {client_cert: true}, condition: selection',
    'selection: {client_cert: false}, condition: selection',
    'selection: {client_cert: maybe}, condition: selection'));
close $x509;
my $x509Opts = "-o plugins= -o rulesFiles= -o detectionsDir=$dir/x509";
sub x509Ids {
    my ($pcap) = @_;
    my %ids = map { $_->{body}->{rule}->{id} => 1 } @{runCapture("test", $x509Opts, "pcap/$pcap")->{detections} // []};
    return join(",", map { s/^sigma.x509-//r } sort keys %ids);
}
$log = `../capture/capture -c config.test.ini -n test --regressionTests --tests $x509Opts --debug -r pcap/ssl-selfsign.pcap 2>/dev/null`;
like($log, qr/Sigma rule 'x509 1' is protocols.confirmed == tls && \(\(cert.hash == EXISTS! && \(.*cert.serial.*\)\) \|\| \(clientcert.hash == EXISTS! && \(.*clientcert.serial.*\)\)\)\n/, "sigma: x509 checks each side's certs");
like($log, qr/Skipping Sigma rule 'x509 9', client_cert needs true or false/, "sigma: x509 bad client_cert");
is(x509Ids("ssl-selfsign.pcap"), "1,2,5,7,8", "sigma: x509 rules with a client cert");
is(x509Ids("openssl-tls1.pcap"), "6,8", "sigma: x509 rules without a client cert");
is(x509Ids("curl-enabled-tls13.pcap"), "", "sigma: x509 not rules need a cert");

# The dce_rpc operation, certificate names and http file names of Zeek's logs
mkdir("$dir/zeekfields") or die;
open my $zeekFields, '>', "$dir/zeekfields/zeekfields.sigma.yml" or die;
print $zeekFields <<'YML';
title: Job add
id: zf-operation
logsource: {product: zeek, service: dce_rpc}
detection: {selection: {endpoint: atsvc, operation: NetrJobAdd}, condition: selection}
---
title: Other operation
id: zf-otheroperation
logsource: {product: zeek, service: dce_rpc}
detection: {selection: {endpoint: atsvc, operation: NetrJobDel}, condition: selection}
---
title: Zeek's name for the interface
id: zf-endpoint
logsource: {product: zeek, service: dce_rpc}
detection: {selection: {endpoint: ITaskSchedulerService, operation: [SchRpcRun, SchRpcDelete]}, condition: selection}
---
title: Certificate names
id: zf-x509
logsource: {product: zeek, service: x509}
detection: {selection: {certificate.subject: 'C=CH,O=LO,CN=MO', certificate.issuer|endswith: ',CN=MO', client_cert: true}, condition: selection}
---
title: Certificate names of the wrong side
id: zf-x509wrong
logsource: {product: zeek, service: x509}
detection: {selection: {certificate.subject: 'C=CH,O=LO,CN=MO', client_cert: false}, condition: selection}
---
title: Server names
id: zf-ssl
logsource: {product: zeek, service: ssl}
detection: {selection: {subject: 'CN=molochftw', issuer: 'CN=molochftw'}, condition: selection}
---
title: Client names
id: zf-sslclient
logsource: {product: zeek, service: ssl}
detection: {selection: {client_subject|endswith: ',CN=MO', client_issuer|contains: 'O=LO'}, condition: selection}
---
title: Client name as the server's
id: zf-sslwrong
logsource: {product: zeek, service: ssl}
detection: {selection: {subject|endswith: ',CN=MO'}, condition: selection}
---
title: Uploaded file
id: zf-orig
logsource: {product: zeek, service: http}
detection: {selection: {orig_filenames|endswith: '.exe'}, condition: selection}
---
title: Downloaded file
id: zf-resp
logsource: {product: zeek, service: http}
detection: {selection: {resp_filenames|contains: '123.doc'}, condition: selection}
YML
close $zeekFields;
$out = runCapture("test", "-o plugins= -o rulesFiles= -o detectionsDir=$dir/zeekfields", "pcap/dcerpc_synthetic.pcap -r pcap/client-cert_synthetic.pcap -r pcap/http-post-upload.pcap");
my %zeekFields;
$zeekFields{$_->{body}->{rule}->{id} =~ s/^sigma\.zf-//r}->{$_->{body}->{source}->{ip} . ":" . $_->{body}->{source}->{port}} = 1 foreach (@{$out->{detections}});
eq_or_diff([sort keys %zeekFields], ["endpoint", "operation", "orig", "resp", "ssl", "sslclient", "x509"], "sigma: zeek dce_rpc operation, certificate names by side and http file names");
eq_or_diff([sort keys %{$zeekFields{operation}}], ["10.0.5.100:49157"], "sigma: zeek dce_rpc operation only on the session with it");
eq_or_diff([sort keys %{$zeekFields{endpoint}}], ["10.0.13.100:49165"], "sigma: zeek dce_rpc endpoint names are converted");

### Values that can't be in JSON are left out of a float field
open $fh, '>', "$dir/float.yml" or die;
print $fh "version: 1\nrules:\n  - name: \"float\"\n    when: \"beforeFinalSave\"\n    expression: 'port.dst == 80'\n    ops:\n";
print $fh "      \"rtp.mos\": \"nan\"\n      \"rtp.loss\": \"inf\"\n      \"rtp.jitter\": \"1.5\"\n";
close $fh;
$out = runCapture("test", "-o plugins= -o rulesFiles=$dir/float.yml", "pcap/http-301-get.pcap");
eq_or_diff($out->{sessions3}->[0]->{body}->{rtp}, {jitter => [1.5]}, "float: only the finite value is saved");

### scrubspi can't change a field whose value is made when it is read
open my $cin, '<', "config.test.ini" or die;
my $scrubConfig = do { local $/; <$cin> };
close $cin;
$scrubConfig =~ s/^\[scrubspi\]\n/[scrubspi]\ndns.host=\/a\/b\/\n/m or die;
open $fh, '>', "scrubspi-$$.ini" or die;
print $fh $scrubConfig;
close $fh;
my $scrubOut = `../capture/capture -c scrubspi-$$.ini -n test --regressionTests --tests -o plugins=scrubspi.so -r pcap/dns-udp.pcap 2>&1`;
unlink("scrubspi-$$.ini");
like($scrubOut, qr/Field dns\.host in \[scrubspi\] can't be changed/, "scrubspi: refuses a field it can't change");
