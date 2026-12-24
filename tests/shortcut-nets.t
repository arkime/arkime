# Copyright Andy Wick
# SPDX-License-Identifier: Apache-2.0
#
# Capture rules use system ip shortcuts made in the viewer, read from whatever db holds the
# cluster tables: Elasticsearch, or Postgres with tests_noes.sh or ARKIME_default__dbUrl
use lib ".";
use ArkimeTest;
use Test::More tests => 31;
use JSON;
use IO::Socket::INET;
use File::Temp qw(tempdir);
use strict;

my $dir = tempdir(CLEANUP => 1);
my $token = getTokenCookie();
my $system = "capnets_$$";
my $user = "capnetsuser_$$";
my $string = "capnetsstring_$$";
my $except = "capnetsexcept_$$";

open(my $fh, '>', "$dir/rules.yaml") or die "can't write $dir/rules.yaml";
print $fh <<"EOF";
version: 1
rules:
  - name: "system"
    when: "afterClassify"
    expression: 'ip.dst == \$$system'
    ops:
      tags: "capnets-system"
  - name: "not system"
    when: "afterClassify"
    expression: 'ip.dst != \$$system'
    ops:
      tags: "capnets-notsystem"
  - name: "user"
    when: "afterClassify"
    expression: 'ip.dst == \$$user'
    ops:
      tags: "capnets-user"
  - name: "missing"
    when: "afterClassify"
    expression: 'ip.dst == \$capnetsmissing_$$'
    ops:
      tags: "capnets-missing"
  - name: "string"
    when: "afterClassify"
    expression: 'ip.dst == \$$string'
    ops:
      tags: "capnets-string"
  - name: "fields"
    when: "afterClassify"
    fields:
      ip.dst:
        - \$$system
        - 192.0.2.99
    ops:
      tags: "capnets-fields"
  - name: "fieldSet"
    when: "fieldSet"
    expression: 'ip.dst == [\$$system, 192.0.2.99]'
    ops:
      tags: "capnets-fieldset"
  - name: "fieldSet missing"
    when: "fieldSet"
    expression: 'ip.dst == \$capnetsmissing_$$'
    ops:
      tags: "capnets-fieldset-missing"
  - name: "detection"
    when: "beforeFinalSave"
    expression: 'port.dst == EXISTS!'
    detect:
      id: test.capnets
EOF
close($fh);

# No rule uses this shortcut, only the detection tuning
open($fh, '>', "$dir/tuning.yml") or die "can't write $dir/tuning.yml";
print $fh "except:\n  - id: test.capnets\n    expression: 'ip.dst == \$$except'\n";
close($fh);

# Capture talks to the same database as the tests, which may not be config.test.ini's
my $dbArgs = join(" ", map { "'$_'" } @ArkimeTest::dbArgs);

# The tags capture adds to the one session, 10.0.0.1 to 10.0.0.2, reading the shortcuts from the real db
sub captureTags {
    viewerGet("/api/syncshortcuts");
    esGet("/_refresh");
    my $out = `../capture/capture --tests $dbArgs -c config.test.ini -n test -o rulesFiles=$dir/rules.yaml -o dryrunShortcuts=true -r pcap/http-content-zip.pcap 2>&1`;
    my %tags;
    $tags{$_} = 1 for map { @{from_json("[$_]")} } ($out =~ /"tags":\[([^\]]*)\]/g);
    return wantarray ? (\%tags, $out) : \%tags;
}

my $json = viewerPostToken("/api/shortcut", qq({"name":"$system","type":"ip","value":"10.0.0.0/24","system":true}), $token);
ok($json->{success}, "create a system shortcut");
my $systemId = $json->{shortcut}->{id};
$json = viewerPostToken("/api/shortcut", qq({"name":"$user","type":"ip","value":"10.0.0.2"}), $token);
ok($json->{success}, "create a shortcut that isn't a system one");
my $userId = $json->{shortcut}->{id};
$json = viewerPostToken("/api/shortcut", qq({"name":"$string","type":"string","value":"10.0.0.2","system":true}), $token);
ok($json->{success}, "create a system string shortcut");
my $stringId = $json->{shortcut}->{id};
$json = viewerPostToken("/api/shortcut", qq({"name":"$except","type":"ip","value":"10.0.0.0/24","system":true}), $token);
ok($json->{success}, "create a system shortcut for the detection tuning");
my $exceptId = $json->{shortcut}->{id};

my ($tags, $out) = captureTags();
ok($tags->{"capnets-system"}, "a system shortcut matches");
ok($tags->{"capnets-fields"}, "a system shortcut matches in a fields rule");
ok($tags->{"capnets-fieldset"}, "a system shortcut matches in a fieldSet rule");
ok(!$tags->{"capnets-fieldset-missing"}, "a missing shortcut matches nothing in a fieldSet rule");
ok(!$tags->{"capnets-string"}, "a system string shortcut of the ip matches nothing");
like($out, qr/Shortcut \$$string, used by '\$$string', isn't an ip shortcut/, "capture warns about a string shortcut");
ok(!$tags->{"capnets-notsystem"}, "!= a system shortcut doesn't match");
ok(!$tags->{"capnets-user"}, "a shortcut that isn't a system one matches nothing");
ok(!$tags->{"capnets-missing"}, "a missing shortcut matches nothing");

$json = viewerPutToken("/api/shortcut/$systemId", qq({"name":"$system","type":"ip","value":"192.0.2.0/24\\n2001:db8::/32"}), $token);
ok($json->{success}, "change the system shortcut");
$tags = captureTags();
ok(!$tags->{"capnets-system"}, "the changed system shortcut doesn't match");
ok(!$tags->{"capnets-fields"}, "the changed system shortcut doesn't match in a fields rule");
ok(!$tags->{"capnets-fieldset"}, "the changed system shortcut doesn't match in a fieldSet rule");
ok($tags->{"capnets-notsystem"}, "!= the changed system shortcut matches");

$json = viewerPutToken("/api/shortcut/$systemId", qq({"name":"$system","type":"ip","value":"10.0.0.2"}), $token);
ok($json->{success}, "change the system shortcut back");
$tags = captureTags();
ok($tags->{"capnets-system"}, "the system shortcut matches again");

### A running capture picks up a changed shortcut, --tests checks every second
# A port the OS says is free, a fixed range can hit one an outbound connection holds
my $port = do { my $s = IO::Socket::INET->new(Listen => 1, LocalAddr => '127.0.0.1', LocalPort => 0, Proto => 'tcp') or die "no free port: $!"; my $p = $s->sockport; close($s); $p };
my $live = "$dir/live.out";
my $pid = `../capture/capture --tests $dbArgs -c config.test.ini -n test -o rulesFiles=$dir/rules.yaml -o detectionsTuning=$dir/tuning.yml -o dryrunShortcuts=true -o pcapReadMethod=pcap-over-ip-server -o pcapOverIpPort=$port -o interface=shortcut-nets -o tcpClosingTimeout=1 > $live 2>&1 & echo \$!`;
chomp $pid;

sub liveLog { local $/; open(my $lf, '<', $live) or return ''; return <$lf>; }

sub liveSend {
    my $sock;
    for (1 .. 50) {
        last if $sock = IO::Socket::INET->new(PeerAddr => '127.0.0.1', PeerPort => $port, Proto => 'tcp');
        select(undef, undef, undef, 0.2);
    }
    return 0 if !$sock;
    open(my $pf, '<:raw', 'pcap/http-content-zip.pcap') or return 0;
    my $data = do { local $/; <$pf> };
    print $sock $data;
    close($sock);
    sleep 3; # closed and saved before the next send
    return 1;
}

sub liveWait {
    my ($re) = @_;
    for (1 .. 50) {
        return 1 if liveLog() =~ $re;
        select(undef, undef, undef, 0.2);
    }
    return 0;
}

ok(liveSend(), "send to the running capture") or diag(liveLog());
viewerPutToken("/api/shortcut/$exceptId", qq({"name":"$except","type":"ip","value":"192.0.2.0/24"}), $token);
$json = viewerPutToken("/api/shortcut/$systemId", qq({"name":"$system","type":"ip","value":"192.0.2.0/24"}), $token);
viewerGet("/api/syncshortcuts");
ok(liveWait(qr/Shortcut \$$system changed to '192.0.2.0\/24'.*\n(?:.*\n)*?.*Reloading the rules files/), "the running capture sees the change");
liveSend();
viewerPutToken("/api/shortcut/$exceptId", qq({"name":"$except","type":"ip","value":"10.0.0.0/24"}), $token);
$json = viewerPutToken("/api/shortcut/$systemId", qq({"name":"$system","type":"ip","value":"10.0.0.0/24"}), $token);
viewerGet("/api/syncshortcuts");
ok(liveWait(qr/Shortcut \$$system changed to '10.0.0.0\/24'.*\n(?:.*\n)*?.*Reloading the rules files/), "the running capture sees the change back");
liveSend();
kill('INT', $pid);
for (1 .. 50) { last if !kill(0, $pid); select(undef, undef, undef, 0.2); }

my @live = map { my %t = map { $_ => 1 } @{from_json("[$_]")}; $t{"capnets-system"} ? 1 : 0 } (liveLog() =~ /"tags":\[([^\]]*)\]/g);
is(join(",", @live), "1,0,1", "matches before the change, not after it, then again after the change back");
my @raised = map { /"rule":"test.capnets"/ ? 1 : 0 } grep { /"tags":\[/ } split(/\n/, liveLog());
is(join(",", @raised), "0,1,0", "a detection tuning except entry uses the changed shortcut");

$json = viewerDeleteToken("/api/shortcut/$systemId", $token);
ok($json->{success}, "delete the system shortcut");
$json = viewerDeleteToken("/api/shortcut/$userId", $token);
ok($json->{success}, "delete the other shortcut");
$json = viewerDeleteToken("/api/shortcut/$stringId", $token);
ok($json->{success}, "delete the string shortcut");
$json = viewerDeleteToken("/api/shortcut/$exceptId", $token);
ok($json->{success}, "delete the detection tuning's shortcut");
$tags = captureTags();
ok(!$tags->{"capnets-system"}, "a deleted system shortcut matches nothing");
ok($tags->{"capnets-notsystem"}, "!= a deleted system shortcut matches");
