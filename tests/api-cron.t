use Test::More tests => 99;
use Cwd;
use ArkimeTest;
use JSON;
use Test::Differences;
use Data::Dumper;
use URI::Escape;
use strict;

my $json;
my $token = getTokenCookie();
my $suffix = int(rand()*1000000);

clearIndex("tests_queries");

$json = viewerPostToken("/api/user", '{"userId": "sac-test1", "userName": "UserName", "enabled":true, "password":"password", "roles":["arkimeUser"]}', $token);
$json = viewerPostToken("/api/user", '{"userId": "sac-test2", "userName": "UserName", "enabled":true, "password":"password", "roles":["arkimeUser", "cont3xtUser"]}', $token);

my $test1Token = getTokenCookie("sac-test1");
my $test2Token = getTokenCookie("sac-test2");

# periodic query field validation
$json = viewerPostToken("/api/cron", '{}', $token);
ok(!$json->{success}, "query must have name");
$json = viewerPostToken("/api/cron", '{"name":"sac-test1"}', $token);
ok(!$json->{success}, "query must have query expression");
$json = viewerPostToken("/api/cron", '{"name":"sac-test1","query":"protocols == tls"}', $token);
ok(!$json->{success}, "query must have query action");
$json = viewerPostToken("/api/cron", '{"name":"sac-test1","query":"protocols == tls","action":"tag"}', $token);
ok(!$json->{success}, "query must have query tag(s)");

# can create periodic query
$json = viewerPostToken("/api/cron", '{"name":"sac-test1","query":"protocols == tls","action":"tag","tags":"tls"}', $token);
ok($json->{success}, "query can be created");
my $key = $json->{query}->{key};

# can update periodic query
$json = viewerPostToken("/api/cron/$key", '{"name":"sac-test1update","query":"protocols == tls","action":"tag","tags":"tls","users":"sac-test2,test3"}', $token);
ok($json->{success}, "query can be updated");
eq_or_diff($json->{query}->{name}, "sac-test1update", "query was updated");
eq_or_diff($json->{query}->{users}, "sac-test2", "query users was updated");
eq_or_diff($json->{invalidUsers}->[0], "test3", "returns invalid users");

# can get periodic queries
$json = viewerGetToken("/api/crons", $token);
eq_or_diff($json->[0]->{name}, "sac-test1update", "can fetch queries");

# sac-test2 can see query because it is shared with their user
$json = viewerGetToken("/api/crons?arkimeRegressionUser=sac-test2", $test2Token);
eq_or_diff($json->[0]->{name}, "sac-test1update", "sac-test2 user can see query");
ok(!exists $json->[0]->{users}, "sac-test2 user cannot see users");
ok(!exists $json->[0]->{roles}, "sac-test2 user cannot see roles");

# but sac-test1 cannot
$json = viewerGetToken("/api/crons?arkimeRegressionUser=sac-test1", $test1Token);
is (@{$json}, 0, "sac-test1 cannot see queries not shared with them");

# update roles
$json = viewerPostToken("/api/cron/$key", '{"name":"sac-test1update","query":"protocols == tls","action":"tag","tags":"tls","users":"sac-test2,test3", "roles":["arkimeUser"],"editRoles":["cont3xtUser"]}', $token);
ok($json->{success}, "query roles can be updated");
eq_or_diff($json->{query}->{roles}->[0], "arkimeUser", "query roles was updated");
eq_or_diff($json->{query}->{editRoles}->[0], "cont3xtUser", "query editRoles was updated");

# leaving out roles and editRoles keeps the stored ones
$json = viewerPostToken("/api/cron/$key", '{"name":"sac-test1update","query":"protocols == tls","action":"tag","tags":"tls","users":"sac-test2,test3"}', $token);
ok($json->{success}, "query can be updated without roles");
$json = viewerGetToken("/api/crons", $token);
eq_or_diff([$json->[0]->{roles}, $json->[0]->{editRoles}], [["arkimeUser"], ["cont3xtUser"]], "left out roles and editRoles are kept");

# can share with sac-test1 via roles
$json = viewerGetToken("/api/crons?arkimeRegressionUser=sac-test1", $test1Token);
eq_or_diff($json->[0]->{name}, "sac-test1update", "sac-test1 user can see query");
ok(!exists $json->[0]->{users}, "sac-test1 user cannot see users");
ok(!exists $json->[0]->{roles}, "sac-test1 user cannot see roles");

# admin can view all periodic queries when all param is supplied
my $files = '(file == */https-connect.pcap || file == */https-generalizedtime.pcap || file == */https2-301-get.pcap || file == */https3-301-get.pcap)';
$json = viewerPostToken("/api/cron?arkimeRegressionUser=sac-test1", qq({"name":"asdf","since":-1,"query":"protocols == tls && $files","action":"tag","tags":"test$suffix"}), $test1Token);
my $key2 = $json->{query}->{key};
$json = viewerGet("/api/crons?arkimeRegressionUser=anonymous");
is (@{$json}, 1, "returns 1 query without all flag");
$json = viewerGet("/api/crons?arkimeRegressionUser=anonymous&all=true");
is (@{$json}, 2, "returns 2 queries with all flag");


# sac-test2 can update using editRoles
$json = viewerPostToken("/api/cron/$key?arkimeRegressionUser=sac-test2", '{"name":"good name","query":"protocols == tls","action":"tag","tags":"tls","users":"sac-test2,test3", "roles":["arkimeUser"], "editRoles":["cont3xtUser"]}', $test2Token);
ok($json->{success}, "editRoles user can update query");

# shared user cannot update query
$json = viewerPostToken("/api/cron/$key?arkimeRegressionUser=sac-test1", '{"name":"bad name","query":"protocols == tls","action":"tag","tags":"tls","users":"sac-test2,test3", "roles":["arkimeUser"]}', $test1Token);
ok(!$json->{success}, "shared user cannot update query");

# shared user cannot delete query
$json = viewerDeleteToken("/api/cron/$key?arkimeRegressionUser=sac-test1", $test1Token);
ok(!$json->{success}, "shared user cannot delete query");

# sac-test1 cannot transfer ownership (not admin or creator)
$json = viewerPostToken("/api/cron/$key?arkimeRegressionUser=sac-test1", '{"creator":"sac-test1","name":"sac-test1update","query":"protocols == tls","action":"tag","tags":"tls","users":"sac-test2,test3", "roles":["arkimeUser"],"editRoles":["cont3xtUser"]}', $test1Token);
ok(!$json->{success}, "cannot transfer ownership without being admin or creator");
eq_or_diff($json->{text}, "Permission denied");

# can't transfer ownership to invalid user
$json = viewerPostToken("/api/cron/$key", '{"creator":"asdf","name":"sac-test1update","query":"protocols == tls","action":"tag","tags":"tls","users":"sac-test2,test3", "roles":["arkimeUser"],"editRoles":["cont3xtUser"]}', $token);
ok(!$json->{success}, "cannot transfer ownership to an invalid user");
eq_or_diff($json->{text}, "User not found");

# can transfer ownership, which disables the query
$json = viewerPostToken("/api/cron/$key", '{"enabled":true,"creator":"sac-test1","name":"sac-test1update","query":"protocols == tls","action":"tag","tags":"tls","users":"sac-test2,test3", "roles":["arkimeUser"],"editRoles":["cont3xtUser"]}', $token);
ok($json->{success}, "can transfer ownership to valid user");
eq_or_diff($json->{query}->{creator}, "sac-test1");
ok(!$json->{query}->{enabled}, "transfer disables query");
is(@{$json->{query}->{editRoles}}, 0, "transfer clears editRoles");

# non-admin creator saving without changing owner keeps enabled and editRoles
$json = viewerPostToken("/api/cron?arkimeRegressionUser=sac-test1", '{"name":"sac-test1xfer","query":"tags == nomatch","action":"tag","tags":"tls"}', $test1Token);
ok($json->{success}, "non-admin can create query");
my $key3 = $json->{query}->{key};
$json = viewerPostToken("/api/cron/$key3?arkimeRegressionUser=sac-test1", '{"enabled":true,"creator":"sac-test1","name":"sac-test1xfer","query":"tags == nomatch","action":"tag","tags":"tls","editRoles":["cont3xtUser"]}', $test1Token);
ok($json->{success}, "creator can save query");
ok($json->{query}->{enabled}, "save without owner change keeps query enabled");
is(@{$json->{query}->{editRoles}}, 1, "save without owner change keeps editRoles");

# non-admin creator transfer disables query and clears editRoles
$json = viewerPostToken("/api/cron/$key3?arkimeRegressionUser=sac-test1", '{"enabled":true,"creator":"sac-test2","name":"sac-test1xfer","query":"tags == nomatch","action":"tag","tags":"tls","editRoles":["cont3xtUser"]}', $test1Token);
ok($json->{success}, "non-admin creator can transfer ownership");
eq_or_diff($json->{query}->{creator}, "sac-test2");
ok(!$json->{query}->{enabled}, "non-admin transfer disables query");
is(@{$json->{query}->{editRoles}}, 0, "non-admin transfer clears editRoles");
# new owner can re-share editRoles, then sac-test1 can delete using editRoles
$json = viewerPostToken("/api/cron/$key3?arkimeRegressionUser=sac-test2", '{"creator":"sac-test2","name":"sac-test1xfer","query":"tags == nomatch","action":"tag","tags":"tls","editRoles":["arkimeUser"]}', $test2Token);
ok($json->{success}, "new owner can re-share editRoles");
$json = viewerDeleteToken("/api/cron/$key3?arkimeRegressionUser=sac-test1", $test1Token);
ok($json->{success}, "editRoles user can delete query");

# sac-test2 lost editRoles access on transfer
$json = viewerDeleteToken("/api/cron/$key?arkimeRegressionUser=sac-test2", $test2Token);
ok(!$json->{success}, "editRoles user cannot delete after transfer");

# new owner can delete
$json = viewerDeleteToken("/api/cron/$key?arkimeRegressionUser=sac-test1", $test1Token);
ok($json->{success}, "query can be deleted");

# can not update primary-viewer periodic query
$json = viewerPostToken("/api/cron/primary-viewer", '{"name":"sac-test1update","query":"protocols == tls","action":"tag","tags":"tls","users":"sac-test2,test3"}', $token);
is($json->{success}, 0, "can not update primary-viewer periodic query");
is($json->{i18n}, "api.crons.badKey", "can not update primary-viewer i18n");

# can not delete primary-viewer periodic queries
$json = viewerDeleteToken("/api/cron/primary-viewer", $token);
is($json->{success}, 0, "can not delete primary-viewer periodic query");
is($json->{i18n}, "api.crons.badKey", "can not delete primary-viewer i18n");
# Run crons
viewerGet("/regressionTests/processCronQueries");
viewerGet("/regressionTests/processCronQueries");

# Check result
$json = viewerGet("/api/crons?arkimeRegressionUser=anonymous&all=true");
is ($json->[0]->{creator}, "sac-test1");
is ($json->[0]->{name}, "asdf");
is ($json->[0]->{key}, $key2);
is ($json->[0]->{count}, "4");

countTest(4, "date=-1&expression=" . uri_escape("${files} && protocols==tls"));
countTest(4, "date=-1&expression=" . uri_escape("${files} && tags=test${suffix}"));

# a periodic query whose owner only gets emailSearch from a role can use email fields
my $emailFiles = '(file=*/pcap/smtp-originating.pcap||file=*/pcap/smtp-zip.pcap)';
countTest(1, "date=-1&expression=" . uri_escape("$emailFiles && email.src == \"xxxxx\@xxx.net\""));
$json = viewerPostToken("/api/user", '{"userId": "role:sac-cronemail", "userName": "Cron Email Role", "enabled":true, "webEnabled":true, "emailSearch": true}', $token);
ok($json->{success}, "role:sac-cronemail created");

$json = viewerPostToken("/api/user", '{"userId": "sac-cronemailuser", "userName": "Cron Email User", "enabled":true, "webEnabled":true, "password":"password", "roles":["role:sac-cronemail", "arkimeUser"]}', $token);
ok($json->{success}, "sac-cronemailuser created");
my $emailUserToken = getTokenCookie("sac-cronemailuser");

$json = viewerPostToken("/api/cron?arkimeRegressionUser=sac-cronemailuser", to_json({
    name => "emailcron",
    since => -1,
    query => "$emailFiles && email.src == \"xxxxx\@xxx.net\"",
    action => "tag",
    tags => "emailtest$suffix"
}), $emailUserToken);
ok($json->{success}, "email periodic query created");
my $key3 = $json->{query}->{key};

viewerGet("/regressionTests/processCronQueries");
viewerGet("/regressionTests/processCronQueries");

countTest(1, "date=-1&expression=" . uri_escape("tags==emailtest$suffix"));

$json = viewerDeleteToken("/api/cron/$key3?arkimeRegressionUser=sac-cronemailuser", $emailUserToken);
$json = viewerDeleteToken("/api/user/sac-cronemailuser", $token);
$json = viewerDeleteToken("/api/user/role:sac-cronemail", $token);

# disableCron blocks the periodic query apis and the owner's queries don't run
$json = viewerPostToken("/api/user", '{"userId": "sac-nocron", "userName": "No Cron", "enabled":true, "webEnabled":true, "password":"password", "roles":["arkimeUser"]}', $token);
ok($json->{success}, "sac-nocron created");
my $noCronToken = getTokenCookie("sac-nocron");

$json = viewerPostToken("/api/user/sac-nocron", '{"userName":"No Cron", "enabled":true, "webEnabled":true, "roles":["arkimeUser"], "disableCron":true}', $token);
ok($json->{success}, "disableCron set on sac-nocron");

# creating a query runs it right away, so the admin makes it for them once disableCron is set
$json = viewerPostToken("/api/cron?userId=sac-nocron", qq({"name":"nocron","since":-1,"query":"protocols == tls && $files","action":"tag","tags":"nocron$suffix"}), $token);
is($json->{query}->{creator}, "sac-nocron", "query created for the disableCron user");
my $key4 = $json->{query}->{key};

$json = viewerGetToken("/api/user?arkimeRegressionUser=sac-nocron", $noCronToken);
is($json->{disableCron}, 1, "api/user returns disableCron");

$json = viewerGetToken("/api/crons?arkimeRegressionUser=sac-nocron", $noCronToken);
ok(ref $json eq "HASH" && !$json->{success}, "disableCron user cannot list queries");
$json = viewerPostToken("/api/cron?arkimeRegressionUser=sac-nocron", '{"name":"nocron2","query":"protocols == tls","action":"tag","tags":"tls"}', $noCronToken);
ok(!$json->{success}, "disableCron user cannot create a query");
$json = viewerPostToken("/api/cron/$key4?arkimeRegressionUser=sac-nocron", '{"name":"nocron","query":"protocols == tls","action":"tag","tags":"tls"}', $noCronToken);
ok(!$json->{success}, "disableCron user cannot update their query");
# addUser.js --disableCron and --no-disableCron
addUser("-n testuser sac-nocronadd sac-nocronadd sac-nocronadd --disableCron --roles arkimeUser");
$json = viewerGet("/api/crons?arkimeRegressionUser=sac-nocronadd");
ok(ref $json eq "HASH" && !$json->{success}, "addUser --disableCron blocks listing queries");
esGet("/_refresh");
$json = viewerPost("/api/users", '{"filter":"sac-nocronadd"}');
ok($json->{data}->[0]->{disableCron}, "addUser --disableCron sets disableCron");
addUser("-n testuser sac-nocronadd sac-nocronadd sac-nocronadd --no-disableCron --roles arkimeUser");
esGet("/_refresh");
$json = viewerPost("/api/users", '{"filter":"sac-nocronadd"}');
ok(defined $json->{data}->[0]->{disableCron} && !$json->{data}->[0]->{disableCron}, "addUser --no-disableCron clears disableCron");
$json = viewerDeleteToken("/api/user/sac-nocronadd", $token);

$json = viewerDeleteToken("/api/cron/$key4?arkimeRegressionUser=sac-nocron", $noCronToken);
ok(!$json->{success}, "disableCron user cannot delete their query");

viewerGet("/regressionTests/processCronQueries");
viewerGet("/regressionTests/processCronQueries");
countTest(0, "date=-1&expression=" . uri_escape("tags==nocron$suffix"));

# disableCron inherited from a role also stops the owner's queries
$json = viewerPostToken("/api/user", '{"userId": "role:sac-nocron", "userName": "No Cron Role", "enabled":true, "disableCron":true}', $token);
ok($json->{success}, "role:sac-nocron created");
$json = viewerPostToken("/api/user/sac-nocron", '{"userName":"No Cron", "enabled":true, "webEnabled":true, "roles":["role:sac-nocron", "arkimeUser"]}', $token);
ok($json->{success}, "disableCron on sac-nocron now only from its role");

viewerGet("/regressionTests/processCronQueries");
viewerGet("/regressionTests/processCronQueries");
countTest(0, "date=-1&expression=" . uri_escape("tags==nocron$suffix"));

# clearing disableCron lets the query run, catching up from where it stopped
$json = viewerPostToken("/api/user/sac-nocron", '{"userName":"No Cron", "enabled":true, "webEnabled":true, "roles":["arkimeUser"]}', $token);
ok($json->{success}, "disableCron cleared on sac-nocron");

viewerGet("/regressionTests/processCronQueries");
viewerGet("/regressionTests/processCronQueries");
countTest(4, "date=-1&expression=" . uri_escape("tags==nocron$suffix"));

# disableCron inherited from a role blocks the apis
$json = viewerPostToken("/api/user", '{"userId": "sac-nocronrole", "userName": "No Cron Role User", "enabled":true, "webEnabled":true, "password":"password", "roles":["role:sac-nocron", "arkimeUser"]}', $token);
ok($json->{success}, "sac-nocronrole created");
my $noCronRoleToken = getTokenCookie("sac-nocronrole");
$json = viewerGetToken("/api/crons?arkimeRegressionUser=sac-nocronrole", $noCronRoleToken);
ok(ref $json eq "HASH" && !$json->{success}, "disableCron from a role blocks listing queries");

$json = viewerDeleteToken("/api/cron/$key4?arkimeRegressionUser=sac-nocron", $noCronToken);
$json = viewerDeleteToken("/api/user/sac-nocron", $token);
$json = viewerDeleteToken("/api/user/sac-nocronrole", $token);
$json = viewerDeleteToken("/api/user/role:sac-nocron", $token);

# where a new query starts: an exact startTime, or since in hours back
my $now = time();
$json = viewerPostToken("/api/cron", qq({"name":"startall","since":-1,"query":"protocols == tls && $files","action":"tag","tags":"start$suffix"}), $token);
ok($json->{success}, "start: since -1 query created");
my $oldest = $json->{query}->{lpValue};
my @startKeys = ($json->{query}->{key});
ok($oldest > 0 && $oldest <= $now, "start: since -1 starts at the oldest session");
# sessions are indexed only minutes before the tests, so exact starts are picked between the oldest and now
my $mid = int(($oldest + $now) / 2);

$json = viewerPostToken("/api/cron", qq({"name":"startexact","startTime":$mid,"query":"protocols == tls && $files","action":"tag","tags":"start$suffix"}), $token);
push @startKeys, $json->{query}->{key};
is($json->{query}->{lpValue}, $mid, "start: startTime is used as is");

$json = viewerPostToken("/api/cron", qq({"name":"startold","startTime":1,"since":0,"query":"protocols == tls && $files","action":"tag","tags":"start$suffix"}), $token);
push @startKeys, $json->{query}->{key};
is($json->{query}->{lpValue}, $oldest, "start: startTime before the oldest session starts there, and wins over since");

$json = viewerPostToken("/api/cron", qq({"name":"startfuture","startTime":@{[$now + 86400]},"query":"protocols == tls && $files","action":"tag","tags":"start$suffix"}), $token);
push @startKeys, $json->{query}->{key};
ok($json->{query}->{lpValue} >= $now && $json->{query}->{lpValue} <= time() + 1, "start: startTime in the future starts now");

$json = viewerPostToken("/api/cron", qq({"name":"startbad","startTime":"soon","since":0,"query":"protocols == tls && $files","action":"tag","tags":"start$suffix"}), $token);
push @startKeys, $json->{query}->{key};
ok($json->{query}->{lpValue} >= $now && $json->{query}->{lpValue} <= time() + 1, "start: a startTime that isn't seconds falls back to since");

$json = viewerPostToken("/api/cron", qq({"name":"startblank","startTime":"","since":0,"query":"protocols == tls && $files","action":"tag","tags":"start$suffix"}), $token);
push @startKeys, $json->{query}->{key};
ok($json->{query}->{lpValue} >= $now && $json->{query}->{lpValue} <= time() + 1, "start: a blank startTime falls back to since, not the oldest session");

foreach my $startKey (@startKeys) {
  viewerDeleteToken("/api/cron/$startKey", $token);
}

# a query that can't run doesn't stop the ones after it, they run oldest first
my $deep = ("!" x 5000) . "(ip.src == 1.2.3.4)";
$json = viewerPostToken("/api/cron", to_json({name => "toodeep", since => -1, query => $deep, action => "tag", tags => "deep$suffix"}), $token);
ok($json->{success}, "too deep: query created");
my $deepKey = $json->{query}->{key};
sleep(1);
$json = viewerPostToken("/api/cron", qq({"name":"afterdeep","since":-1,"query":"protocols == tls && $files","action":"tag","tags":"deep$suffix"}), $token);
ok($json->{success}, "too deep: query after it created");
my $afterKey = $json->{query}->{key};
viewerGet("/regressionTests/processCronQueries");
my %ran = map { $_->{key} => $_ } @{viewerGetToken("/api/crons", $token)};
ok(!defined $ran{$deepKey}->{lastCount}, "too deep: it didn't run");
ok(defined $ran{$afterKey}->{lastCount}, "too deep: the one after it did");
viewerDeleteToken("/api/cron/$_", $token) foreach ($deepKey, $afterKey);

# cleanup
$json = viewerDeleteToken("/api/cron/$key2?arkimeRegressionUser=sac-test1", $test1Token);
$json = viewerDeleteToken("/api/user/sac-test1", $token);
$json = viewerDeleteToken("/api/user/sac-test2", $token);
