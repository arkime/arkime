# Copyright Andy Wick
# SPDX-License-Identifier: Apache-2.0
#
# The detections APIs, on the records tests/detections raised while tests.pl loaded the test pcaps
use Test::More tests => 92;
use ArkimeTest;
use JSON;
use URI::Escape;
use Test::Differences;
use strict;

my $lua = -f "../capture/plugins/lua.so";
my $sigma = "sigma.5f1c0a52-7d0b-4b2e-9c39-1d6a0f0b1a0";
my %records = ("test.snmp-public" => 10, "test.telnet" => 1, "test.py-old-tls" => 13,
               "${sigma}1" => 8, "${sigma}2" => 1, "${sigma}3" => 2, "${sigma}4" => 7);
$records{"test.lua-nxdomain"} = 8 if ($lua);
my $total = 0;
$total += $_ for values %records;
my $loaded = "date=-1&ruleset=test,sigma";

sub search {
    my ($query, $expression) = @_;
    $query .= "&expression=" . uri_escape($expression) if (defined $expression);
    return viewerGet("/api/detections?$query");
}

### Search
my $json = search("$loaded&length=1000");
is($json->{recordsFiltered}, $total, "search: every record");
is(scalar @{$json->{data}}, $total, "search: all returned");
my %byRule;
$byRule{$_->{rule}->{id}}++ foreach (@{$json->{data}});
eq_or_diff(\%byRule, \%records, "search: records for each rule");
eq_or_diff($json->{severities}, {1 => 15, 2 => 14, 3 => 11, 4 => ($lua ? 10 : 2)}, "search: severities");

is(search("$loaded&severity=high")->{recordsFiltered}, 15, "search: high and above");
is(search("$loaded&severity=medium")->{recordsFiltered}, 29, "search: medium and above");
is(search("$loaded&rule=test.telnet,${sigma}2")->{recordsFiltered}, 2, "search: rule list");
is(search("date=-1&ruleset=sigma")->{recordsFiltered}, 18, "search: ruleset");
is(search($loaded, "severity >= medium && ruleset == test")->{recordsFiltered}, 14, "search: expression");
is(search($loaded, "mitre == T1105")->{recordsFiltered}, 8, "search: mitre");
is(search($loaded, "vulnerability == CVE-2015-2808")->{recordsFiltered}, 7, "search: vulnerability");
is(search($loaded, "scope == src")->{recordsFiltered}, 10 + ($lua ? 8 : 0), "search: scope");
is(search($loaded, "ip.dst == 10.180.156.249 && rule == test.py-old-tls")->{data}->[0]->{seen}->{count}, 3, "search: repeats are counted, not new records");
is(search("$loaded&status=new")->{recordsFiltered}, $total, "search: all start new");
like(search($loaded, "constructor == 1")->{text}, qr/Unknown field constructor/, "search: an Object property name isn't a field");

# Each kind of expression on whatever db the records are in, a field == and != split the records
sub count { return search($loaded, $_[0])->{recordsFiltered}; }
my $testRules = $records{"test.snmp-public"} + $records{"test.telnet"} + $records{"test.py-old-tls"} + ($lua ? 8 : 0);
is(count("rule == /test\\..*/"), $testRules, "search: regex");
is(count("rule == test.*"), $testRules, "search: wildcard");
is(count("rule.name == *TELNET*"), 1, "search: text contains, case ignored");
is(count("rule == [test.telnet,test.snmp-public]"), 11, "search: list");
is(count("rule == test.telnet || rule == test.snmp-public"), 11, "search: or");
is(count("ruleset == test && !(rule == test.py-old-tls)"), $testRules - 13, "search: not");
is(count("rule != [test.telnet,test.snmp-public]"), $total - 11, "search: not a list");
is(count("ip == 10.0.0.0/8") + count("ip != 10.0.0.0/8"), $total, "search: cidr == and != split the records");
cmp_ok(count("ip == 10.0.0.0/8"), '>', 0, "search: cidr matches");
is(count("port == 53") + count("port != 53"), $total, "search: two field port == and != split the records");
is(count("vulnerability == EXISTS!") + count("vulnerability != EXISTS!"), $total, "search: exists and not exists split the records");
cmp_ok(count("vulnerability == EXISTS!"), '>=', 7, "search: exists");
is(count("count > 1") + count("count <= 1"), $total, "search: > and <= split the records");

### By rule
$json = viewerGet("/api/detections/rules?$loaded");
eq_or_diff({map { $_->{rule} => $_->{records} } @{$json->{data}}}, \%records, "rules: records for each rule");
my %rules = map { $_->{rule} => $_ } @{$json->{data}};
is($rules{"test.py-old-tls"}->{count}, 15, "rules: count has the repeats");
eq_or_diff([map { $rules{$_}->{severity} } ("${sigma}1", "test.telnet", "test.snmp-public", "${sigma}3")], [1, 2, 3, 4], "rules: severity");
is($rules{"test.telnet"}->{first}, 952109348977, "rules: first seen is the packet time");
eq_or_diff([map { $rules{$_}->{name} } ("test.telnet", "${sigma}1")], ["Telnet session", "Curl web request"], "rules: each rule has its name");

### Values
$json = viewerGet("/api/detections/values?field=rule&date=-1&autocomplete=test.");
eq_or_diff([sort @{$json->{data}}], [sort grep { /^test\./ } keys %records], "values: rule ids");
$json = viewerGet("/api/detections/values?field=ruleset&date=-1");
ok((grep { $_ eq "test" } @{$json->{data}}) && (grep { $_ eq "sigma" } @{$json->{data}}), "values: rulesets");

### A session links its records
my $session = viewerGet("/api/sessions?date=-1&fields=detection.id,detection.rule,detection.severity,destination.ip&expression=" . uri_escape("protocols == telnet"))->{data}->[0];
eq_or_diff([$session->{detection}->{rule}, $session->{detection}->{severity}], [["test.telnet"], [2]], "session: rule and severity");
my $id = $session->{detection}->{id}->[0];
$json = viewerGet("/api/detection/$id");
is($json->{detection}->{rule}->{id}, "test.telnet", "record: rule");
is($json->{detection}->{message}, "A cleartext telnet session", "record: message");
is($json->{detection}->{destination}->{ip}, $session->{destination}->{ip}, "record: the session's server");
ok(!exists $json->{detection}->{source}, "record: dst scope has no source");
is(search("date=-1&id=$id")->{recordsFiltered}, 1, "search: a session's detection id");
is(viewerGet("/api/detection/nope")->{text}, "Detection not found", "record: not found");

### Each kind of file
my $rec = search($loaded, "rule == ${sigma}1")->{data}->[0];
eq_or_diff([$rec->{rule}->{name}, $rec->{rule}->{ruleset}, $rec->{rule}->{reference}, $rec->{threat}->{technique}->{id}],
           ["Curl web request", "sigma", "https://example.com/curl", ["T1105"]], "sigma: title, ruleset, reference and tags");

$rec = search($loaded, "rule == test.py-old-tls && ip.dst == 10.180.156.249")->{data}->[0];
eq_or_diff([$rec->{message}, $rec->{arkime}->{identifier}, $rec->{arkime}->{evidence}, $rec->{threat}->{technique}->{id}],
           ["The server picked TLSv1", "TLSv1", {cipher => "TLS_RSA_WITH_RC4_128_SHA"}, ["T1573"]], "python: message, identifier, evidence and mitre");
is(search($loaded, "rule == test.py-old-tls && message == \"*SSLv3*\"")->{recordsFiltered}, 3, "python: one record for each server");

SKIP: {
    skip "lua plugin isn't built", 2 if (!$lua);
    $rec = search($loaded, "rule == test.lua-nxdomain && message == \"*no.such.host*\"")->{data}->[0];
    eq_or_diff([$rec->{message}, $rec->{arkime}->{identifier}, $rec->{arkime}->{evidence}, $rec->{source}->{ip}],
               ["No such name no.such.host", "no.such.host", {answers => 0}, "10.0.0.1"], "lua: message, identifier, evidence and source");
    is($rec->{rule}->{name}, "DNS name doesn't exist", "lua: name");
}

$rec = search($loaded, "rule == test.snmp-public")->{data}->[0];
eq_or_diff([$rec->{rule}->{category}, $rec->{arkime}->{scope}, exists $rec->{destination} ? 1 : 0], ["policy-violation", "src", 0], "rules: category and src scope");

### Triage
my $token = getTokenCookie();
$json = viewerPostToken("/api/detections/triage", to_json({ids => [$id], status => "escalated", comment => "api-detections"}), $token);
is($json->{updated}, 1, "triage: escalated");
$rec = viewerGet("/api/detection/$id")->{detection};
eq_or_diff([$rec->{triage}->{status}, $rec->{triage}->{history}->[-1]->{comment}], ["escalated", "api-detections"], "triage: status and comment");
is(search("$loaded&status=escalated")->{recordsFiltered}, 1, "triage: search by status");
is(search($loaded, "status == escalated && rule == test.telnet")->{recordsFiltered}, 1, "triage: status expression");
$json = viewerPostToken("/api/detections/triage", to_json({ids => [$id], status => "tuning"}), $token);
is($json->{updated}, 1, "triage: tuning");
is(search($loaded, "status == tuning")->{recordsFiltered}, 1, "triage: tuning expression");
$json = viewerPostToken("/api/detections/triage", to_json({ids => [$id], status => "bogus"}), $token);
ok(!$json->{success}, "triage: bad status");
$json = viewerPostToken("/api/detections/triage", to_json({ids => [$id], status => "new"}), $token);
is($json->{updated}, 1, "triage: back to new");
is(search("$loaded&status=new")->{recordsFiltered}, $total, "triage: all new again");
$json = viewerPostToken("/api/detections/triage", to_json({ids => [$id], comment => "just a note"}), $token);
is($json->{updated}, 1, "triage: comment only");
$rec = viewerGet("/api/detection/$id")->{detection};
eq_or_diff([$rec->{triage}->{status}, $rec->{triage}->{history}->[-1]->{comment}, exists $rec->{triage}->{history}->[-1]->{status} ? 1 : 0], ["new", "just a note", 0], "triage: comment only keeps the status");
$json = viewerPostToken("/api/detections/triage", to_json({ids => [$id], comment => " "}), $token);
ok(!$json->{success}, "triage: no status needs a comment");

### hideDetections
my $base = "http://$ArkimeTest::host:8123";
sub detectionCodes {
    my ($userId, $tok) = @_;
    my @codes = map { $ArkimeTest::userAgent->get("$base$_&arkimeRegressionUser=$userId", "x-arkime-cookie" => $tok)->code }
        ("/api/detections?$loaded", "/api/detections/rules?$loaded", "/api/detections/values?field=rule&date=-1", "/api/detection/$id?x=1");
    push @codes, $ArkimeTest::userAgent->post("$base/api/detections/triage?arkimeRegressionUser=$userId", Content => to_json({ids => [$id], status => "escalated"}),
        "Content-Type" => "application/json", "x-arkime-cookie" => $tok)->code;
    return \@codes;
}
sub detailHtml {
    my ($userId) = @_;
    my $q = $userId ? "?arkimeRegressionUser=$userId" : "";
    return from_json($ArkimeTest::userAgent->get("$base/api/session/test/$session->{id}/detail$q")->content)->{html};
}

like(detailHtml(), qr/detections\?date=-1&amp;detExpression=id/, "hideDetections: session detail links detections");
like(detailHtml(), qr/A cleartext telnet session/, "detail: the Detections card shows the record's message");

$json = viewerPostToken("/api/user", '{"userId": "sac-nodet", "userName": "No Detections", "enabled":true, "webEnabled":true, "password":"password", "roles":["arkimeUser"], "hideDetections":true}', $token);
ok($json->{success}, "hideDetections: user created");
my $noDetToken = getTokenCookie("sac-nodet");
is(viewerGetToken("/api/user?arkimeRegressionUser=sac-nodet", $noDetToken)->{hideDetections}, 1, "hideDetections: api/user returns it");
eq_or_diff(detectionCodes("sac-nodet", $noDetToken), [403, 403, 403, 403, 403], "hideDetections: every route is 403");
unlike(detailHtml("sac-nodet"), qr/detections\?/, "hideDetections: no detections link in session detail");
my $noDetHtml = detailHtml("sac-nodet");
ok($noDetHtml =~ /test\.telnet/ && $noDetHtml !~ /A cleartext telnet session/, "hideDetections: the card shows the rule but not the record");

### the newest detection at each severity, for the navbar dot
my $latestInfo = viewerGet("/api/detections/latest");
my $latest = $latestInfo->{latest};
like($latestInfo->{seenState}, qr/^detectionsSeen-[0-9a-f]{16}$/, "latest: a seen state for the cluster");
is(viewerGet("/api/detections/latest")->{seenState}, $latestInfo->{seenState}, "latest: the same seen state each time");
ok(viewerPostToken("/api/user/state/$latestInfo->{seenState}", '{"seen": 1234}', $token)->{success}, "latest: seen saved");
is(viewerGetToken("/api/user/state/$latestInfo->{seenState}", $token)->{seen}, 1234, "latest: seen read back");
eq_or_diff([sort keys %$latest], [1, 2, 3, 4], "latest: a time for each severity");
ok((grep { $latest->{$_} > 0 } 1..4), "latest: the loaded detections");
ok(!exists viewerGet("/api/eshealth")->{detections}, "latest: eshealth doesn't have them");
is($ArkimeTest::userAgent->get("$base/api/detections/latest?arkimeRegressionUser=sac-nodet")->code, 403, "latest: 403 when hidden");
viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-nodet", '{"detectionsDot":"high"}', $noDetToken);
viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-nodet", '{"detectionsDot":"bogus"}', $noDetToken);
is(viewerGetToken("/api/user/settings?arkimeRegressionUser=sac-nodet", $noDetToken)->{detectionsDot}, "high", "detectionsDot: saved, a bad value ignored");

# the poll isn't the user using Arkime, a real request is
sub lastUsed {
    esGet("/_refresh");
    my ($u) = grep { $_->{userId} eq "sac-dotidle" } @{viewerPost("/api/users", '{"filter":"sac-dotidle"}')->{data}};
    return $u->{lastUsed} // 0;
}
ok(viewerPostToken("/api/user", '{"userId": "sac-dotidle", "userName": "Dot Idle", "enabled":true, "webEnabled":true, "password":"password", "roles":["arkimeUser"]}', $token)->{success}, "latest: idle user created");
is($ArkimeTest::userAgent->get("$base/api/detections/latest?arkimeRegressionUser=sac-dotidle")->code, 200, "latest: idle user polls");
is(lastUsed(), 0, "latest: the poll doesn't set last used");
$ArkimeTest::userAgent->get("$base/api/detections?$loaded&arkimeRegressionUser=sac-dotidle");
ok(lastUsed() > 0, "latest: a search does set last used");
viewerDeleteToken("/api/user/sac-dotidle", $token);
my $noRedirectUA = LWP::UserAgent->new(timeout => 10, max_redirect => 0);
sub startPage { return $noRedirectUA->get("$base/?arkimeRegressionUser=sac-nodet")->header('Location'); }
$json = viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-nodet", '{"startPage":"detections"}', $noDetToken);
is(viewerGetToken("/api/user/settings?arkimeRegressionUser=sac-nodet", $noDetToken)->{startPage}, "detections", "start page: detections is saved");
is(startPage(), "sessions?arkimeRegressionUser=sac-nodet", "start page: detections opens sessions when hidden");

$json = viewerPostToken("/api/user/sac-nodet", '{"userName":"No Detections", "enabled":true, "webEnabled":true, "roles":["arkimeUser"]}', $token);
ok($json->{success}, "hideDetections: cleared");
is(startPage(), "detections?arkimeRegressionUser=sac-nodet", "start page: detections opens detections");
is($ArkimeTest::userAgent->get("$base/api/detections?$loaded&arkimeRegressionUser=sac-nodet")->code, 200, "hideDetections: cleared can search");
eq_or_diff(detectionCodes("sac-nodet", $noDetToken), [200, 200, 200, 200, 403], "triage: an arkimeUser can't triage by default");
ok(!viewerGetToken("/api/user?arkimeRegressionUser=sac-nodet", $noDetToken)->{canTriageDetections}, "triage: api/user says an arkimeUser can't triage");

# inherited from a role
$json = viewerPostToken("/api/user", '{"userId": "role:sac-nodet", "userName": "No Detections Role", "enabled":true, "hideDetections":true}', $token);
ok($json->{success}, "hideDetections: role created");
$json = viewerPostToken("/api/user", '{"userId": "sac-nodetrole", "userName": "No Detections Role User", "enabled":true, "webEnabled":true, "password":"password", "roles":["role:sac-nodet", "arkimeUser"]}', $token);
ok($json->{success}, "hideDetections: role user created");
eq_or_diff(detectionCodes("sac-nodetrole", getTokenCookie("sac-nodetrole")), [403, 403, 403, 403, 403], "hideDetections: from a role every route is 403");

# addUser.js --hideDetections and --no-hideDetections
addUser("-n testuser sac-nodetadd sac-nodetadd sac-nodetadd --hideDetections --roles arkimeUser");
is($ArkimeTest::userAgent->get("$base/api/detections?$loaded&arkimeRegressionUser=sac-nodetadd")->code, 403, "addUser --hideDetections blocks search");
addUser("-n testuser sac-nodetadd sac-nodetadd sac-nodetadd --no-hideDetections --roles arkimeUser");
esGet("/_refresh");
$json = viewerPost("/api/users", '{"filter":"sac-nodetadd"}');
ok(defined $json->{data}->[0]->{hideDetections} && !$json->{data}->[0]->{hideDetections}, "addUser --no-hideDetections clears hideDetections");

viewerDeleteToken("/api/user/$_", $token) foreach ("sac-nodet", "sac-nodetrole", "sac-nodetadd", "role:sac-nodet");
