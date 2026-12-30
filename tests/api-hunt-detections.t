# Copyright Andy Wick
# SPDX-License-Identifier: Apache-2.0
#
# Hunts and periodic queries that raise detections, and live hunts
use Test::More;
use ArkimeTest;
use JSON;
use URI::Escape;
use Test::Differences;
use strict;

my $token = getTokenCookie();
my $json;
my $file = "file == *http-wrapped-header.pcap";
my $query = qq("query":{"startTime":18000,"stopTime":1536872891,"expression":"$file"});
my $hunt = qq("name":"raise hunt","size":"50","search":"Get","searchType":"ascii","type":"raw","src":true,"dst":true);

viewerGet("/regressionTests/deleteAllUsers");
viewerPostToken("/api/user", '{"userId": "sac-raiseuser", "userName": "UserName", "enabled":true, "webEnabled":true, "password":"password", "packetSearch":true, "roles": ["arkimeUser"]}', $token);
my $uToken = getTokenCookie('sac-raiseuser');

sub detections {
    my ($rule) = @_;
    return viewerGet("/api/detections?date=-1&length=100&rule=" . uri_escape($rule));
}

sub hunt {
    my ($id) = @_;
    my $hunts = viewerGet("/api/hunts?all");
    foreach my $item (@{$hunts->{data}}) {
        return $item if ($item->{id} eq $id);
    }
    return undef;
}

### Who can raise them
$json = viewerGet("/api/detections/raise");
is($json->{supported}, 1, "raise: the db is new enough");
is($json->{live}, 1, "raise: live hunts are supported");
is($json->{allowed}, 1, "raise: an admin can turn them on");
eq_or_diff($json->{scopes}, ["session", "src", "dst", "pair"], "raise: the scopes");
$json = viewerGetToken("/api/detections/raise?arkimeRegressionUser=sac-raiseuser", $uToken);
is($json->{allowed}, 0, "raise: a user outside detectionsCreateRoles can't");

$json = viewerPostToken("/api/hunt?arkimeRegressionUser=sac-raiseuser", qq({"totalSessions":1,$hunt,$query,"detection":{"enabled":true}}), $uToken);
is($json->{i18n}, "api.detections.raiseNotAllowed", "hunt: a user outside detectionsCreateRoles can't raise detections");
$json = viewerPostToken("/api/hunt?arkimeRegressionUser=sac-raiseuser", qq({"totalSessions":1,$hunt,$query,"detection":{"enabled":false}}), $uToken);
is($json->{success}, 1, "hunt: they can make one with detections off");
my $offId = $json->{hunt}->{id};
viewerGet("/regressionTests/processHuntJobs"); # a running hunt can't be deleted
viewerDeleteToken("/api/hunt/$offId?arkimeRegressionUser=sac-raiseuser", $uToken);
$json = viewerGet("/api/db/sessions/queries?show=recent&filter=" . uri_escape('^\(hunt:sac-raiseuser\)$'));
cmp_ok($json->{recordsFiltered}, ">", 0, "hunt: the recent queries say whose hunt it is");

$json = viewerPostToken("/api/hunt", qq({"totalSessions":1,$hunt,$query,"detection":{"enabled":true,"severity":"urgent"}}), $token);
like($json->{text}, qr/detection severity must be one of/, "hunt: a bad severity is refused");
$json = viewerPostToken("/api/hunt", qq({"totalSessions":1,$hunt,$query,"detection":{"enabled":true,"window":0}}), $token);
like($json->{text}, qr/detection window must be/, "hunt: a bad window is refused");

### A hunt that raises detections
$json = viewerPostToken("/api/hunt?arkimeRegressionUser=anonymous", qq({"totalSessions":1,$hunt,$query,"detection":{"enabled":true,"severity":"high","category":"hunted","cve":"CVE-2026-1","mitre":"T1190","message":"Found Get"}}), $token);
is($json->{success}, 1, "hunt: an admin can make one that raises detections");
my $huntId = $json->{hunt}->{id};
eq_or_diff($json->{hunt}->{detection}, {enabled => JSON::true, severity => "high", category => "hunted", cve => ["CVE-2026-1"], mitre => ["T1190"], message => "Found Get", scope => "session", window => 60}, "hunt: the settings are kept");

viewerGet("/regressionTests/processHuntJobs");
my $item = hunt($huntId);
is($item->{status}, "finished", "hunt: finished");
is($item->{matchedSessions}, 1, "hunt: matched the session");

$json = detections("hunt.$huntId");
is($json->{recordsFiltered}, 1, "hunt: one detection for the matched session");
my $d = $json->{data}->[0];
is($d->{rule}->{name}, "raise hunt", "hunt: the rule is the hunt's name");
is($d->{rule}->{ruleset}, "hunt", "hunt: the ruleset is hunt");
is($d->{rule}->{category}, "hunted", "hunt: the category");
is($d->{message}, "Found Get", "hunt: the message");
is($d->{event}->{severity}, 1, "hunt: the severity");
is($d->{event}->{dataset}, "arkime.hunt", "hunt: the dataset");
eq_or_diff($d->{vulnerability}->{id}, ["CVE-2026-1"], "hunt: the cve");
eq_or_diff($d->{threat}->{technique}->{id}, ["T1190"], "hunt: the mitre id");
is($d->{arkime}->{evidence}->{search}, "Get", "hunt: the evidence is the search");
is($d->{triage}->{status}, "new", "hunt: it starts new");
cmp_ok($d->{seen}->{first}, '<=', $d->{seen}->{last}, "hunt: seen is the session's time");
cmp_ok($d->{seen}->{last}, '<', 1536872891000, "hunt: dated when the session happened, not now");
like($d->{id}, qr/^\d\dw\d\d-/, "hunt: the id starts with its week");
ok($d->{arkime}->{session}->{id}, "hunt: it names the session");
countTest(1, "date=-1&expression=" . uri_escape("detection.rule == hunt.$huntId"));
countTest(1, "date=-1&expression=" . uri_escape("huntId == $huntId"));

$json = viewerGet("/api/detections/rules?date=-1&rule=hunt.$huntId");
is($json->{data}->[0]->{name}, "raise hunt", "hunt: the rules view has its name");

# Turning detections off needs no permission, changing them does
$json = viewerPutToken("/api/hunt/$huntId?arkimeRegressionUser=anonymous", '{"description":"d","detection":{"enabled":true,"severity":"low"}}', $token);
is($json->{success}, 1, "hunt: an admin can change the detection settings");
is(hunt($huntId)->{detection}->{severity}, "low", "hunt: the change is kept");

### Live hunts
$json = viewerPostToken("/api/hunt?arkimeRegressionUser=anonymous", qq({"live":true,$hunt,"query":{"startTime":18000,"stopTime":1536872891}}), $token);
is($json->{i18n}, "api.hunts.liveNeedsExpression", "live: needs an expression");
$json = viewerPostToken("/api/hunt?arkimeRegressionUser=anonymous", qq({"live":true,"interval":0,$hunt,$query}), $token);
is($json->{i18n}, "api.hunts.liveBadInterval", "live: the interval has a minimum");
$json = viewerPostToken("/api/hunt?arkimeRegressionUser=anonymous", qq({"live":true,"interval":2000,$hunt,$query}), $token);
is($json->{i18n}, "api.hunts.liveBadInterval", "live: the interval has a maximum");

$json = viewerPostToken("/api/hunt?arkimeRegressionUser=anonymous", qq({"live":true,"interval":5,"totalSessions":0,$hunt,$query,"detection":{"enabled":true,"scope":"pair"}}), $token);
is($json->{success}, 1, "live: can make one");
my $liveId = $json->{hunt}->{id};
is($json->{hunt}->{live}, 1, "live: is live");
is($json->{hunt}->{interval}, 5, "live: has its interval");

viewerGet("/regressionTests/processHuntJobs");
$item = hunt($liveId);
is($item->{status}, "waiting", "live: waits once caught up");
is($item->{matchedSessions}, 1, "live: matched the session");
ok($item->{caughtUp} > 0, "live: knows when it caught up");
cmp_ok($item->{lastPacketTime}, '>', 1536872891000, "live: searched up to now, not the stop time");
my $lastPacketTime = $item->{lastPacketTime};
is(detections("hunt.$liveId")->{recordsFiltered}, 1, "live: raised a detection");
is(detections("hunt.$liveId")->{data}->[0]->{arkime}->{scope}, "pair", "live: with its scope");

# It isn't looked at again before its interval
viewerGet("/regressionTests/processHuntJobs");
$item = hunt($liveId);
is($item->{status}, "waiting", "live: still waiting before its interval");
is($item->{lastPacketTime}, $lastPacketTime, "live: didn't search again");

# Pause and play
$json = viewerPutToken("/api/hunt/$liveId/pause?arkimeRegressionUser=anonymous", "{}", $token);
is($json->{success}, 1, "live: a waiting hunt can be paused");
is(hunt($liveId)->{status}, "paused", "live: paused");
$json = viewerPutToken("/api/hunt/$liveId/play?arkimeRegressionUser=anonymous", "{}", $token);
is($json->{success}, 1, "live: can be played");
viewerGet("/regressionTests/processHuntJobs");
$item = hunt($liveId);
is($item->{status}, "waiting", "live: waits again after playing");
is($item->{matchedSessions}, 1, "live: no new sessions, no new matches");
is(detections("hunt.$liveId")->{recordsFiltered}, 1, "live: no new detections");

# A live hunt shows in the current list, not the history
$json = viewerGet("/api/hunts");
ok((grep { $_->{id} eq $liveId } @{$json->{data}}), "live: in the current hunts");
$json = viewerGet("/api/hunts?history=true");
ok(!(grep { $_->{id} eq $liveId } @{$json->{data}}), "live: not in the history");

### Periodic queries
$json = viewerPostToken("/api/cron", qq({"name":"raise query","since":-1,"query":"$file","action":"tag","tags":""}), $token);
is($json->{i18n}, "api.crons.missingTags", "query: tags are needed without detections");
$json = viewerPostToken("/api/cron?arkimeRegressionUser=sac-raiseuser", qq({"name":"raise query","since":-1,"query":"$file","action":"tag","tags":"","detection":{"enabled":true}}), $uToken);
is($json->{i18n}, "api.detections.raiseNotAllowed", "query: a user outside detectionsCreateRoles can't raise detections");

$json = viewerPostToken("/api/cron", qq({"name":"raise query","since":-1,"query":"$file","action":"tag","tags":"","detection":{"enabled":true,"name":"Wrapped header"}}), $token);
is($json->{success}, 1, "query: can raise detections without tags");
my $key = $json->{query}->{key};
viewerGet("/regressionTests/processCronQueries");
$json = viewerGet("/api/db/sessions/queries?show=recent&filter=" . uri_escape('^\(cron:.+\)$'));
cmp_ok($json->{recordsFiltered}, ">", 0, "query: the recent queries say whose periodic query it is");

$json = detections("query.$key");
is($json->{recordsFiltered}, 1, "query: one detection for the matched session");
is($json->{data}->[0]->{rule}->{name}, "Wrapped header", "query: the settings name is the rule name");
is($json->{data}->[0]->{event}->{dataset}, "arkime.query", "query: the dataset");
countTest(1, "date=-1&expression=" . uri_escape("detection.rule == query.$key"));

### A live hunt's later passes
sub storedHunt {
    my ($id) = @_;
    foreach my $item (@{clusterSearch(8123, "hunts", {size => 1000})->{hits}->{hits}}) {
        return $item->{_source} if ($item->{_id} eq $id);
    }
    return undef;
}
sub putHunt {
    my ($id, $doc) = @_;
    clusterPut(8123, "hunts", $id, $doc);
}

# A pass from the start finds the session again
my $doc = storedHunt($liveId);
$doc->{status} = "queued";
$doc->{caughtUp} = 0;
$doc->{lastPacketTime} = 18000000;
putHunt($liveId, $doc);
viewerGet("/regressionTests/processHuntJobs");
$item = hunt($liveId);
is($item->{status}, "waiting", "live: waits again after a later pass");
is($item->{matchedSessions}, 2, "live: a later pass counts its matches");
is(detections("hunt.$liveId")->{recordsFiltered}, 2, "live: a later pass raises its own detection");

# Once its interval has passed a waiting hunt runs again, one too far behind pauses
$doc = storedHunt($liveId);
$doc->{caughtUp} = time() - 600;
$doc->{lastPacketTime} = 18000000;
putHunt($liveId, $doc);
viewerGet("/regressionTests/processHuntJobs");
$doc = storedHunt($liveId);
is($doc->{status}, "paused", "live: a waiting hunt runs again after its interval, and pauses when too far behind");
like($doc->{errors}->[-1]->{value}, qr/hours behind/, "live: says it fell behind");

### Live hunt limits
my @mine;
foreach my $i (1..5) {
    $json = viewerPostToken("/api/hunt?arkimeRegressionUser=sac-raiseuser", qq({"live":true,"name":"limit $i","size":"50","search":"Get","searchType":"ascii","type":"raw","src":true,"dst":true,$query}), $uToken);
    push(@mine, $json->{hunt}->{id}) if ($json->{success});
}
is(scalar @mine, 5, "limits: a user can have 5 live hunts");
$json = viewerPostToken("/api/hunt?arkimeRegressionUser=sac-raiseuser", qq({"live":true,"name":"limit 6","size":"50","search":"Get","searchType":"ascii","type":"raw","src":true,"dst":true,$query}), $uToken);
is($json->{i18n}, "api.hunts.liveTooManyForUser", "limits: but not 6");
viewerGet("/regressionTests/processHuntJobs"); # a running hunt can't be deleted
viewerDeleteToken("/api/hunt/$_?arkimeRegressionUser=sac-raiseuser", $uToken) foreach (@mine);

### Editors without the role
$json = viewerPostToken("/api/cron", qq({"name":"shared raise","since":-1,"query":"$file","action":"tag","tags":"","editRoles":["arkimeUser"],"detection":{"enabled":true}}), $token);
my $sharedKey = $json->{query}->{key};
$json = viewerPostToken("/api/cron/$sharedKey?arkimeRegressionUser=sac-raiseuser", qq({"name":"shared raise","query":"$file","action":"tag","tags":"","description":"changed","detection":{"enabled":true}}), $uToken);
is($json->{success}, 1, "editor: can save other changes when the detection settings are the same");
$json = viewerPostToken("/api/cron/$sharedKey?arkimeRegressionUser=sac-raiseuser", qq({"name":"shared raise","query":"$file","action":"tag","tags":""}), $uToken);
is($json->{success}, 1, "editor: a raising query keeps empty tags when detection isn't sent");
$json = viewerPostToken("/api/cron/$sharedKey?arkimeRegressionUser=sac-raiseuser", qq({"name":"shared raise","query":"$file || protocols == tls","action":"tag","tags":"","detection":{"enabled":true}}), $uToken);
is($json->{i18n}, "api.detections.raiseNotAllowed", "editor: can't change what a raising query matches");
$json = viewerPostToken("/api/cron/$sharedKey?arkimeRegressionUser=sac-raiseuser", qq({"name":"shared raise","query":"$file || protocols == tls","action":"tag","tags":""}), $uToken);
is($json->{i18n}, "api.detections.raiseNotAllowed", "editor: nor when detection isn't sent");
$json = viewerPostToken("/api/cron/$sharedKey?arkimeRegressionUser=sac-raiseuser", qq({"name":"shared raise 2","query":"$file","action":"tag","tags":""}), $uToken);
is($json->{i18n}, "api.detections.raiseNotAllowed", "editor: can't rename a raising query");
my ($shared) = grep { $_->{key} eq $sharedKey } @{viewerGetToken("/api/crons", $token)};
eq_or_diff([$shared->{name}, $shared->{query}], ["shared raise", $file], "editor: the stored name and query are unchanged");
$json = viewerPostToken("/api/cron/$sharedKey?arkimeRegressionUser=sac-raiseuser", qq({"name":"shared raise","query":"$file","action":"tag","tags":"","detection":{"enabled":true,"severity":"high"}}), $uToken);
is($json->{i18n}, "api.detections.raiseNotAllowed", "editor: can't change the detection settings");
$json = viewerPostToken("/api/cron/$sharedKey?arkimeRegressionUser=sac-raiseuser", qq({"name":"shared raise","query":"$file","action":"tag","tags":"sharedoff","detection":{"enabled":false}}), $uToken);
is($json->{success}, 1, "editor: can turn them off");
is($json->{query}->{detection}->{enabled}, 0, "editor: they are off");
viewerDeleteToken("/api/cron/$sharedKey", $token);

### A live hunt further behind than its user's time limit catches up one time limit a pass
viewerPostToken("/api/user", '{"userId": "sac-livetl", "userName": "UserName", "enabled":true, "webEnabled":true, "password":"password", "packetSearch":true, "timeLimit":1, "roles": ["arkimeUser"]}', $token);
my $tlToken = getTokenCookie('sac-livetl');
my $tlNow = time();
$json = viewerPostToken("/api/hunt?arkimeRegressionUser=sac-livetl", qq({"live":true,"name":"time limit","size":"50","search":"Get","searchType":"ascii","type":"raw","src":true,"dst":true,"query":{"startTime":@{[$tlNow - 1800]},"stopTime":$tlNow,"expression":"$file"}}), $tlToken);
is($json->{success}, 1, "time limit: the live hunt is made");
my $tlHunt = $json->{hunt}->{id};
viewerGet("/regressionTests/processHuntJobs");
$doc = storedHunt($tlHunt);
$doc->{status} = "queued";
$doc->{caughtUp} = 0;
$doc->{lastPacketTime} = ($tlNow - 3 * 3600) * 1000;
putHunt($tlHunt, $doc);
viewerGet("/regressionTests/processHuntJobs");
$doc = storedHunt($tlHunt);
is($doc->{status}, "waiting", "time limit: caught up in passes, not paused");
ok(!$doc->{unrunnable}, "time limit: still runnable");
cmp_ok($doc->{lastPacketTime}, '>', ($tlNow - 600) * 1000, "time limit: searched up to now");
viewerDeleteToken("/api/hunt/$tlHunt?arkimeRegressionUser=sac-livetl", $tlToken);
viewerDeleteToken("/api/user/sac-livetl", $token);

### A creator who loses the role
my $superToken = getTokenCookie('superAdmin');
viewerPostToken("/api/user?arkimeRegressionUser=superAdmin", '{"userId": "sac-raiser", "userName": "Raiser", "enabled":true, "webEnabled":true, "password":"password", "packetSearch":true, "roles": ["arkimeAdmin"]}', $superToken);
my $rToken = getTokenCookie('sac-raiser');
$json = viewerPostToken("/api/hunt?arkimeRegressionUser=sac-raiser", qq({"live":true,"name":"lost role","size":"50","search":"Get","searchType":"ascii","type":"raw","src":true,"dst":true,$query,"detection":{"enabled":true}}), $rToken);
is($json->{success}, 1, "lost role: the hunt is made");
my $lostHunt = $json->{hunt}->{id};
$json = viewerPostToken("/api/cron?arkimeRegressionUser=sac-raiser", qq({"name":"lost role","since":-1,"query":"$file","action":"tag","tags":"","detection":{"enabled":true}}), $rToken);
is($json->{success}, 1, "lost role: the query is made");
my $lostKey = $json->{query}->{key};
my ($lostQuery) = map { $_->{_source} } grep { $_->{_id} eq $lostKey } @{clusterSearch(8123, "queries", {size => 1000})->{hits}->{hits}};
viewerPostToken("/api/user/sac-raiser?arkimeRegressionUser=superAdmin", '{"userName":"Raiser", "enabled":true, "webEnabled":true, "packetSearch":true, "roles":["arkimeUser"]}', $superToken);
viewerPost("/regressionTests/flushCache");
viewerGet("/regressionTests/processHuntJobs"); # it may have already run once, then waits
$doc = storedHunt($lostHunt);
$doc->{status} = "queued";
$doc->{caughtUp} = 0;
$doc->{lastPacketTime} = 18000000;
putHunt($lostHunt, $doc);
my $lostBefore = detections("hunt.$lostHunt")->{recordsFiltered};
viewerGet("/regressionTests/processHuntJobs");
$doc = storedHunt($lostHunt);
is($doc->{status}, "paused", "lost role: the hunt pauses");
like($doc->{errors}->[-1]->{value}, qr/can no longer raise detections/, "lost role: says why");
is(detections("hunt.$lostHunt")->{recordsFiltered}, $lostBefore, "lost role: the hunt raised nothing more");
# The viewer's timed run may have run the query while the role was still there, start it over
my $lostQBefore = detections("query.$lostKey")->{recordsFiltered};
clusterPut(8123, "queries", $lostKey, $lostQuery);
viewerGet("/regressionTests/processCronQueries");
is(detections("query.$lostKey")->{recordsFiltered}, $lostQBefore, "lost role: the query raises nothing");
viewerDeleteToken("/api/hunt/$lostHunt?arkimeRegressionUser=anonymous", $token);
viewerDeleteToken("/api/cron/$lostKey", $token);
viewerDeleteToken("/api/user/sac-raiser?arkimeRegressionUser=superAdmin", $superToken);

### A live hunt that gives up its turn every 100 sessions (huntLiveMaxSessions) finds what a normal hunt does, nothing twice.
# The search only matches some of the sessions, every match is several db updates
my $yNow = time();
my $yHunt = qq("size":"50","search":"HTTP/1.0","searchType":"ascii","type":"raw","src":true,"dst":true,"detection":{"enabled":true},"query":{"startTime":18000,"stopTime":$yNow,"expression":"protocols == http"});
$json = viewerPostToken("/api/hunt?arkimeRegressionUser=anonymous", qq({"totalSessions":1,"name":"yield normal",$yHunt}), $token);
my $yNormal = $json->{hunt}->{id};
$json = viewerPostToken("/api/hunt?arkimeRegressionUser=anonymous", qq({"live":true,"name":"yield live",$yHunt}), $token);
my $yLive = $json->{hunt}->{id};
viewerGet("/regressionTests/processHuntJobs");
my ($yn, $yl) = (storedHunt($yNormal), storedHunt($yLive));
cmp_ok($yn->{searchedSessions}, '>', 200, "yield: enough sessions for several turns");
cmp_ok($yn->{matchedSessions}, '>', 10, "yield: enough matches to find any raised twice");
is($yl->{status}, "waiting", "yield: the live hunt caught up");
is($yl->{searchedSessions}, $yn->{searchedSessions}, "yield: searched the same sessions");
is($yl->{matchedSessions}, $yn->{matchedSessions}, "yield: matched the same sessions");
is(detections("hunt.$yLive")->{recordsFiltered}, $yn->{matchedSessions}, "yield: one detection per match");
viewerDeleteToken("/api/hunt/$_?arkimeRegressionUser=anonymous", $token) foreach ($yNormal, $yLive);

### Cleanup
viewerDeleteToken("/api/cron/$key", $token);
viewerDeleteToken("/api/hunt/$huntId?arkimeRegressionUser=anonymous", $token);
viewerDeleteToken("/api/hunt/$liveId?arkimeRegressionUser=anonymous", $token);
clusterDeleteWhere(8123, "detections", {"rule.ruleset" => {'$in' => ["hunt", "query"]}});
viewerDeleteToken("/api/user/sac-raiseuser", $token);

done_testing();
