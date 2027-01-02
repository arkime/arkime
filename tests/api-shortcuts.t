use Test::More tests => 202;
use Cwd;
use URI::Escape;
use ArkimeTest;
use JSON;
use Test::Differences;
use Data::Dumper;
use strict;

my $token = getTokenCookie();
my $otherToken = getTokenCookie('sac-user2');

viewerPostToken("/api/user", '{"userId": "sac-user2", "userName": "user2", "enabled":true, "password":"password", "roles":["arkimeUser"]}', $token);

viewerGet("/regressionTests/deleteAllShortcuts");
viewerGet2("/regressionTests/deleteAllShortcuts");

multiPost("/regressionTests/flushCache");

# empty shortcuts
my $shortcuts = viewerGet("/api/shortcuts");
is(@{$shortcuts->{data}}, 0, "Empty shortcuts");
is($shortcuts->{recordsTotal}, 0, "Empty shortcuts with records total");
is($shortcuts->{recordsFiltered}, 0, "Empty shortcuts with records filtered");

# create shortcut required fields
my $json = viewerPostToken("/api/shortcut", '{}', $token);
is($json->{text}, "Missing shortcut name", "shortcut name required");
$json = viewerPostToken("/api/shortcut", '{"name":"test_shortcut"}', $token);
is($json->{text}, "Missing shortcut type", "shortcut type required");
$json = viewerPostToken("/api/shortcut", '{"name":"test_shortcut","type":"string"}', $token);
is($json->{text}, "Missing shortcut value", "shortcut value required");

# create shortcut requires token
$json = viewerPost("/api/shortcut", '{"name":"test_shortcut","type":"string","value":"udp"}');
is($json->{text}, "Missing token", "create shortcut requires token");

# create shortcut
$json = viewerPostToken("/api/shortcut", '{"name":"test_shortcut~!@#$%^&*()+={}[]:;<>?,./","type":"string","value":"udp"}', $token);
ok($json->{success}, "create shortcut success");
ok(exists $json->{shortcut}->{id}, "returns shortcut with id");
my $shortcut1Id = $json->{shortcut}->{id}; # save id for cleanup later

# remove special chars from shortcut name
is($json->{shortcut}->{name}, "test_shortcut", "returns shortcut");

# shortcut names must be unique
$json = viewerPostToken("/api/shortcut", '{"name":"test_shortcut","type":"string","value":"udp"}', $token);
ok(!$json->{success}, "unique shortcut names");

# update shortcut requires token
$json = viewerPut("/api/shortcut/$shortcut1Id", "{}");
is($json->{text}, "Missing token", "update shortcut requires token");

# update shortcut required fields
$json = viewerPutToken("/api/shortcut/$shortcut1Id", '{}', $token);
is($json->{text}, "Missing shortcut name", "shortcut name required");
$json = viewerPutToken("/api/shortcut/$shortcut1Id", '{"name":"test_shortcut"}', $token);
is($json->{text}, "Missing shortcut type", "shortcut type required");
$json = viewerPutToken("/api/shortcut/$shortcut1Id", '{"name":"test_shortcut","type":"string"}', $token);
is($json->{text}, "Missing shortcut value", "shortcut value required");

# create shortcut with invalid type should fail
$json = viewerPostToken("/api/shortcut", '{"name":"bad_type_shortcut","type":"userId","value":"test"}', $token);
ok(!$json->{success}, "invalid shortcut type rejected on create");

# Object.prototype names must be rejected as types too. The valid type check
# used a plain [] lookup, so toString/valueOf/etc resolved truthy off the
# prototype and were used as the field name to store the values under - which
# only the lookups index's strict mapping stopped, as a 500 rather than a
# clean rejection. isPP does not cover these names, so nothing else catches it.
foreach my $badType ("toString", "valueOf", "hasOwnProperty", "isPrototypeOf") {
    $json = viewerPostToken("/api/shortcut", "{\"name\":\"pp_$badType\",\"type\":\"$badType\",\"value\":\"test\"}", $token);
    ok(!$json->{success}, "prototype name $badType rejected on create");
    is($json->{text}, "Invalid shortcut type", "prototype name $badType rejected as a bad type, not a 500");
}

# update shortcut with invalid type should fail
$json = viewerPutToken("/api/shortcut/$shortcut1Id", '{"name":"test_shortcut_updated","type":"userId","value":"test"}', $token);
ok(!$json->{success}, "invalid shortcut type rejected on update");

$json = viewerPutToken("/api/shortcut/$shortcut1Id", '{"name":"test_shortcut_updated","type":"toString","value":"test"}', $token);
ok(!$json->{success}, "prototype name rejected on update");
is($json->{text}, "Invalid shortcut type", "prototype name rejected as a bad type on update");

# update shortcut should sanitize name (strip special chars)
$json = viewerPutToken("/api/shortcut/$shortcut1Id", '{"name":"test_shortcut~!@#$%^&*()","type":"ip","value":"10.0.0.1"}', $token);
ok($json->{success}, "update shortcut with special chars in name");
is($json->{shortcut}->{name}, "test_shortcut", "update strips special chars from name");

# update shortcut
$json = viewerPutToken("/api/shortcut/$shortcut1Id", '{"name":"test_shortcut_updated","type":"ip","value":"10.0.0.1"}', $token);
is($json->{shortcut}->{name}, "test_shortcut_updated", "shortcut name updated");
is($json->{shortcut}->{value}, "10.0.0.1", "shortcut value updated");

# can update all fields of a shortcut
$json = viewerPutToken("/api/shortcut/$shortcut1Id", '{"name":"test_shortcut_updated","type":"string","value":"test","description":"test description"}', $token);
is($json->{shortcut}->{string}->[0], "test", "shortcut type updated");
is($json->{shortcut}->{value}, "test", "shortcut value updated");
is($json->{shortcut}->{description}, "test description", "shortcut description updated");
# turn it back to ip type for following tests to search for ip shortcuts
$json = viewerPutToken("/api/shortcut/$shortcut1Id", '{"name":"test_shortcut_updated","type":"ip","value":"10.0.0.1","description":"test description"}', $token);

# verify shortcut works
esGet("/_refresh");
countTest(1, "date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip.dst=\$test_shortcut_updated"));
countTest(2, "date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip.dst!=\$test_shortcut_updated"));
countTest(0, "arkimeRegressionUser=sac-user2&date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip.dst=\$test_shortcut_updated"));
countTest(0, "arkimeRegressionUser=sac-user2&date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip.dst!=\$test_shortcut_updated"));
countTest(2, "date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip!=\$test_shortcut_updated"));

# create another ip shortcut
$json = viewerPostToken("/api/shortcut", '{"name":"ip_shortcut","type":"ip","value":"10.0.0.3"}', $token);
my $ipShortcutId = $json->{shortcut}->{id};
# search by list of shortcuts
countTest(1, "date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip.dst!=[\$test_shortcut_updated,\$ip_shortcut]"));
countTest(2, "date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip.dst==[\$test_shortcut_updated,\$ip_shortcut]"));
countTest(2, "date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip==[\$test_shortcut_updated,\$ip_shortcut]"));
countTest(1, "date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip!=[\$test_shortcut_updated,\$ip_shortcut]"));

# a CIDR in an ip shortcut matches its range like the CIDR typed in the expression,
# bt-udp.pcap's ip.dst are 10.0.0.1, 10.0.0.3 and 10.0.0.5
$json = viewerPostToken("/api/shortcut", '{"name":"cidr_shortcut","type":"ip","value":"10.0.0.0/30"}', $token);
my $cidrShortcutId = $json->{shortcut}->{id};
esGet("/_refresh");
countTest(2, "date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip.dst==10.0.0.0/30"));
countTest(2, "date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip.dst==\$cidr_shortcut"));
countTest(1, "date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip.dst!=\$cidr_shortcut"));
countTest(2, "date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip==\$cidr_shortcut"));
countTest(1, "date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip!=\$cidr_shortcut"));
viewerDeleteToken("/api/shortcut/$cidrShortcutId", $token);

# a $shortcut* matching none is refused, it used to drop the clause so on ClickHouse it matched everything
$json = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip.dst==\$no_such_shortcut*"));
like($json->{error}, qr/no shortcuts match/, "shortcut wildcard matching none is an error");
$json = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip.dst!=\$no_such_shortcut*"));
like($json->{error}, qr/no shortcuts match/, "negated shortcut wildcard matching none is an error");

# same tests with multi
countTestMulti(1, "date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip.dst=\$test_shortcut_updated"));
countTestMulti(2, "date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip.dst!=\$test_shortcut_updated"));
countTestMulti(0, "arkimeRegressionUser=sac-user2&date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip.dst=\$test_shortcut_updated"));
countTestMulti(0, "arkimeRegressionUser=sac-user2&date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip.dst!=\$test_shortcut_updated"));
countTestMulti(2, "date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip!=\$test_shortcut_updated"));
countTestMulti(1, "date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip.dst!=[\$test_shortcut_updated,\$ip_shortcut]"));
countTestMulti(2, "date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip.dst==[\$test_shortcut_updated,\$ip_shortcut]"));
countTestMulti(2, "date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip==[\$test_shortcut_updated,\$ip_shortcut]"));
countTestMulti(1, "date=-1&expression=" . uri_escape("file=*/pcap/bt-udp.pcap&&ip!=[\$test_shortcut_updated,\$ip_shortcut]"));

$json = viewerDeleteToken("/api/shortcut/$ipShortcutId", $token); # cleanup

# create shortcut by another user
$json = viewerPostToken("/api/shortcut?arkimeRegressionUser=sac-user2", '{"name":"other_test_shortcut","type":"string","value":"udp"}', $otherToken);
ok($json->{success}, "create shortcut success");
my $shortcut2Id = $json->{shortcut}->{id}; # save id for cleanup later

# get shortcuts should have 1
$shortcuts = viewerGet("/api/shortcuts?arkimeRegressionUser=sac-user2");
is(@{$shortcuts->{data}}, 1, "1 shortcut for this user");

# multi get shortcuts all should have 1
$shortcuts = multiGet("/api/shortcuts?arkimeRegressionUser=sac-user2");
is(@{$shortcuts->{data}}, 1, "1 shortcut for this user");

# create a shortcut by another user
$json = viewerPostToken("/api/shortcut?arkimeRegressionUser=sac-user2", '{"name":"other_test_shortcut_2","type":"string","value":"udp"}', $otherToken);
ok($json->{success}, "create shortcut success");
my $shortcut3Id = $json->{shortcut}->{id}; # save id for cleanup later

# can't update shortcut and duplicate name
$json = viewerPutToken("/api/shortcut/$shortcut3Id", '{"name":"test_shortcut_updated","type":"ip","value":"10.0.0.1"}', $token);
ok(!$json->{success}, "unique shortcut names");

# unshared shortcut can't be seen by nonadmin users
$shortcuts = viewerGet('/api/shortcuts?arkimeRegressionUser=user3');
is(@{$shortcuts->{data}}, 0, "user3 has no shortcuts shared with them");

# can share shortcut with users
$json = viewerPostToken("/api/shortcut", '{"name":"user_shared_shortcut","type":"string","value":"udp","users":"sac-user2"}', $token);
ok($json->{success}, "create shortcut with users success");
is($json->{shortcut}->{users}->[0], "sac-user2", "create user shared shortcut");
my $shortcut4Id = $json->{shortcut}->{id}; # save id for cleanup later

# user2 can see shortcut shared with just them
$shortcuts = viewerGet("/api/shortcuts?arkimeRegressionUser=sac-user2");
is(@{$shortcuts->{data}}, 3, "3 shortcut for this user");

# but a user3 cannot see that shortcut
$shortcuts = viewerGet("/api/shortcuts?arkimeRegressionUser=user3");
is(@{$shortcuts->{data}}, 0, "0 shortcuts for this user");

# share shortcut with roles
$json = viewerPutToken("/api/shortcut/$shortcut4Id", '{"name":"role_shared_shortcut","type":"string","value":"udp","users":"","roles":["cont3xtUser"],"editRoles":[]}', $token);
ok($json->{success}, "create shortcut with roles success");
is($json->{shortcut}->{roles}->[0], "cont3xtUser", "create role shared shortcut");

# sac-user2 can't see shortcut because they don't have that role
$shortcuts = viewerGet("/api/shortcuts?arkimeRegressionUser=sac-user2");
is(@{$shortcuts->{data}}, 2, "2 shortcut for this user");

# user2 can see the shortcut because they have the role
$json = viewerPutToken("/api/shortcut/$shortcut4Id", '{"name":"role_shared_shortcut","type":"string","value":"udp","users":"","roles":["arkimeUser"],"editRoles":[]}', $token);
$shortcuts = viewerGet("/api/shortcuts?arkimeRegressionUser=sac-user2");
is(@{$shortcuts->{data}}, 3, "3 shortcut for this user");

# but they can't see users, roles, and editRoles fields if the shortcut is shared with them (they didn't create it, aren't admin, and don't have editRoles)
is($shortcuts->{data}->[2]->{roles}, undef, "can't see roles field if it's a shared shortcut");
is($shortcuts->{data}->[2]->{users}, undef, "can't see users field if it's a shared shortcut");
is($shortcuts->{data}->[2]->{editRoles}, undef, "can't see editRoles field if it's a shared shortcut");

# arkimeAdmin can view users and roles fields
$shortcuts = viewerGet("/api/shortcuts");
ok(exists $shortcuts->{data}->[0]->{roles}, 'arkimeAdmin can see roles');
ok(exists $shortcuts->{data}->[0]->{users}, 'arkimeAdmin can see users');
ok(exists $shortcuts->{data}->[0]->{editRoles}, 'arkimeAdmin can see editRoles');

# admin can view all shortcuts when all param is supplied
$shortcuts = viewerGet("/api/shortcuts?arkimeRegressionUser=anonymous");
eq_or_diff($shortcuts->{recordsTotal}, 2, "returns 2 recordsTotal without all flag");
$shortcuts = viewerGet("/api/shortcuts?arkimeRegressionUser=anonymous&all=true");
eq_or_diff($shortcuts->{recordsTotal}, 4, "returns 4 recordsTotal with all flag");

# user2 cannot delete a shortcut they didn't create and don't have editRoles for
$json = viewerDeleteToken("/api/shortcut/$shortcut4Id?arkimeRegressionUser=sac-user2", $otherToken);
ok(!$json->{success}, "delete shortcut failure");

# user2 can edit shortcut using editRoles
$json = viewerPutToken("/api/shortcut/$shortcut4Id", '{"name":"role_shared_shortcut","type":"string","value":"udp","users":"","roles":["arkimeUser"],"editRoles":["arkimeUser"]}', $token);
$json = viewerPutToken("/api/shortcut/$shortcut4Id?arkimeRegressionUser=sac-user2", '{"name":"role_shared_shortcut","type":"string","value":"udp","users":"","roles":["arkimeUser"],"editRoles":["arkimeUser"]}', $otherToken);
ok($json->{success}, "edit shortcut with editRoles success");

# test2 cannot transfer ownership (not admin or creator)
$json = viewerPutToken("/api/shortcut/$shortcut4Id?arkimeRegressionUser=sac-user2", '{"userId":"sac-user2","name":"role_shared_shortcut","type":"string","value":"udp","users":"","roles":["arkimeUser"],"editRoles":["arkimeUser"]}', $otherToken);
ok(!$json->{success}, "cannot transfer ownership without being admin or creator");
eq_or_diff($json->{text}, "Permission denied");

# editor cannot transfer ownership to a different valid user
viewerPostToken("/api/user", '{"userId": "sac-user3", "userName": "user3", "enabled":true, "password":"password", "roles":["arkimeUser"]}', $token);
$json = viewerPutToken("/api/shortcut/$shortcut4Id?arkimeRegressionUser=sac-user2", '{"userId":"sac-user3","name":"role_shared_shortcut","type":"string","value":"udp","users":"","roles":["arkimeUser"],"editRoles":["arkimeUser"]}', $otherToken);
ok(!$json->{success}, "editor cannot transfer ownership to a different user");
eq_or_diff($json->{text}, "Permission denied", "editor gets permission denied for ownership transfer");
viewerDeleteToken("/api/user/sac-user3", $token);

# can't transfer ownership to invalid user
$json = viewerPutToken("/api/shortcut/$shortcut4Id", '{"userId":"asdf","name":"role_shared_shortcut","type":"string","value":"udp","users":"","roles":["arkimeUser"],"editRoles":["arkimeUser"]}', $token);
ok(!$json->{success}, "cannot transfer ownership to an invalid user");
eq_or_diff($json->{text}, "User not found");

# can transfer ownership
$json = viewerPutToken("/api/shortcut/$shortcut4Id", '{"userId":"sac-user2","name":"role_shared_shortcut","type":"string","value":"udp","users":"","roles":["arkimeUser"],"editRoles":["arkimeUser"]}', $token);
ok($json->{success}, "can transfer ownership to valid user");
eq_or_diff($json->{shortcut}->{userId}, "sac-user2");

# get only shortcuts of a specific type
$shortcuts = viewerGet("/api/shortcuts?fieldType=string");
is(@{$shortcuts->{data}}, 2, "should be 2 shortcuts of type string");
is($shortcuts->{data}->[0]->{type}, 'string', 'shortcut should be of type string');
$shortcuts = viewerGet("/api/shortcuts?fieldType=ip");
is(@{$shortcuts->{data}}, 1, "should be 1 shortcuts of type ip");
is($shortcuts->{data}->[0]->{type}, 'ip', 'shortcut should be of type ip');

# get shortcuts map
$shortcuts = viewerGet("/api/shortcuts?map=true");
ok(exists $shortcuts->{$shortcut1Id} && exists $shortcuts->{$shortcut4Id}, "Request lookup map");

# get shortcuts formatted for typeahead
$shortcuts = viewerGet("/api/shortcuts?fieldFormat=true&map=true");
ok(exists $shortcuts->{$shortcut1Id}->{exp}, "Shortcut has exp");
ok(exists $shortcuts->{$shortcut1Id}->{help}, "Shortcut has help");
ok(exists $shortcuts->{$shortcut1Id}->{dbField}, "Shortcut has dbField");

# the local (test2) cluster should sync with the remote (test) cluster
SKIP: {
    skip "shortcuts are only copied to an ES lookups index when the sessions are in ES", 1 if $ArkimeTest::noEs;
    sleep(1);
    esGet("/_refresh");
    viewerGet2("/api/syncshortcuts");
    sleep(1);
    esGet("/_refresh");
    sleep(2);

    my $testsCluster = esGet("/tests_lookups/_search?sort=name")->{hits}->{hits};
    my $tests2Cluster = esGet("/tests2_lookups/_search?sort=name")->{hits}->{hits};

    for (my $i=0; $i < scalar(@{$testsCluster}); $i++) { # indexes are different
      delete $testsCluster->[$i]->{_index};
      delete $tests2Cluster->[$i]->{_index};
    }

    eq_or_diff($testsCluster, $tests2Cluster, "cluster sync failed", { context => 2 });
}

# delete shortcut requires token
$json = viewerDelete("/api/shortcut/$shortcut1Id");
is($json->{text}, "Missing token", "delete shortcut requires token");

# can't delete another user's shortcuts
$json = viewerDeleteToken("/api/shortcut/$shortcut1Id?arkimeRegressionUser=sac-user2", $otherToken);
ok(!$json->{success}, "can't delete another user's shortcut");
is($json->{text}, "Permission denied");

# can't delete shortcut that doesn't exist
$json = viewerDeleteToken("/api/shortcut/fakeshortcutid", $token);
ok(!$json->{success}, "can't delete a nonexisting shortcut");
is($json->{text}, "Error deleting shortcut");

# delete shortcut (plus bonus cleanup)
$json = viewerDeleteToken("/api/shortcut/$shortcut1Id", $token);
ok($json->{success}, "delete shortcut success");

# sac-user2 can delete shortcut using editRoles (plus bonus cleanup)
$json = viewerDeleteToken("/api/shortcut/$shortcut4Id?arkimeRegressionUser=sac-user2", $otherToken);
ok($json->{success}, "delete shortcut success");

# cleanup
$json = viewerDeleteToken("/api/shortcut/$shortcut2Id", $token);
$json = viewerDeleteToken("/api/shortcut/$shortcut3Id", $token);

# make sure cleanup worked
$shortcuts = viewerGet("/api/shortcuts");
is(@{$shortcuts->{data}}, 0, "Empty shortcuts after cleanup");
$shortcuts = viewerGet("/api/shortcuts?arkimeRegressionUser=sac-user2");
is(@{$shortcuts->{data}}, 0, "Empty shortcuts for sac-user2 after cleanup");

# the local (test2) cluster should sync with the remote (test) cluster
SKIP: {
    skip "shortcuts are only copied to an ES lookups index when the sessions are in ES", 1 if $ArkimeTest::noEs;
    viewerGet2("/api/syncshortcuts");
    esGet("/_refresh");
    sleep(2);

    my $testsCluster = esGet("/tests_lookups/_search?sort=name")->{hits}->{hits};
    my $tests2Cluster = esGet("/tests2_lookups/_search?sort=name")->{hits}->{hits};

    for (my $i=0; $i < scalar(@{$testsCluster}); $i++) { # indexes are different
      delete $testsCluster->[$i]->{_index};
      delete $tests2Cluster->[$i]->{_index};
    }

    eq_or_diff($testsCluster, $tests2Cluster, "cluster sync failed", { context => 2 });
}

# --- Description type validation tests ---

# create shortcut with object description should fail
$json = viewerPostToken("/api/shortcut", '{"name":"bad_desc_create","type":"ip","value":"1.2.3.4","description":{"evil":"object"}}', $token);
ok(!$json->{success}, "create shortcut with object description fails");
is($json->{text}, "Description must be a string", "create object description error message");

# update shortcut with object description should fail
my $goodShortcut = viewerPostToken("/api/shortcut", '{"name":"good_desc_test","type":"ip","value":"1.2.3.4","description":"valid"}', $token);
my $goodId = $goodShortcut->{shortcut}->{id};
$json = viewerPutToken("/api/shortcut/$goodId", '{"name":"good_desc_test","type":"ip","value":"1.2.3.4","description":["array","desc"]}', $token);
ok(!$json->{success}, "update shortcut with array description fails");
is($json->{text}, "Description must be a string", "update array description error message");
viewerDeleteToken("/api/shortcut/$goodId", $token);

# --- Extra field sanitization tests ---

# create shortcut with extra top-level fields
$json = viewerPostToken("/api/shortcut", '{"name":"sanitize_test","type":"ip","value":"1.2.3.4","evil":"data","badField":123}', $token);
ok($json->{success}, "create shortcut with extra fields succeeds");
my $idSan = $json->{shortcut}->{id};
ok(!exists $json->{shortcut}->{evil}, "extra field 'evil' not in create response");
ok(!exists $json->{shortcut}->{badField}, "extra field 'badField' not in create response");

# update shortcut with extra top-level fields
$json = viewerPutToken("/api/shortcut/$idSan", '{"name":"sanitize_test","type":"ip","value":"1.2.3.4","injected":true,"foo":"bar"}', $token);
ok($json->{success}, "update shortcut with extra fields succeeds");
ok(!exists $json->{shortcut}->{injected}, "extra field 'injected' not in update response");
ok(!exists $json->{shortcut}->{foo}, "extra field 'foo' not in update response");

# create shortcut trying to override userId
$json = viewerPostToken("/api/shortcut", '{"name":"creator_test","type":"ip","value":"5.6.7.8","userId":"sac-user2"}', $token);
ok($json->{success}, "create shortcut with userId override succeeds");
my $idCreator = $json->{shortcut}->{id};
is($json->{shortcut}->{userId}, "anonymous", "userId set to actual user not request body");

# update shortcut trying to override userId (not owner/admin)
$json = viewerPutToken("/api/shortcut/$idCreator", '{"name":"creator_test","type":"ip","value":"5.6.7.8","users":"","roles":["arkimeUser"],"editRoles":["arkimeUser"]}', $token);
$json = viewerPutToken("/api/shortcut/$idCreator?arkimeRegressionUser=sac-user2", '{"name":"creator_test","type":"ip","value":"5.6.7.8","userId":"sac-user2"}', $otherToken);
ok(!$json->{success}, "editor cannot steal ownership via userId field");
eq_or_diff($json->{text}, "Permission denied", "editor gets permission denied");

# cleanup extra field test shortcuts
viewerDeleteToken("/api/shortcut/$idSan", $token);
viewerDeleteToken("/api/shortcut/$idCreator", $token);

# the internal shortcut ($internal) the viewer creates: shared with everyone,
# owned by no one, only an admin edits it
my $internalId = viewerGet('/regressionTests/createInternalShortcut')->{id};
ok($internalId, 'the viewer creates the internal shortcut');
my ($internal) = grep { $_->{name} eq 'internal' } @{viewerGet('/api/shortcuts?arkimeRegressionUser=sac-user2')->{data}};
is($internal->{id}, $internalId, 'a user sees the internal shortcut');
is($internal->{type}, 'ip', 'it is an ip shortcut');
like($internal->{value}, qr/^10\.0\.0\.0\/8\n172\.16\.0\.0\/12\n192\.168\.0\.0\/16\n/, 'it starts as private address space');
ok(!exists $internal->{userId}, 'it has no owner');
ok($internal->{system}, 'it is a system shortcut, users can see that');
is(viewerGet('/regressionTests/createInternalShortcut')->{id}, undef, 'it is only created once');
$json = viewerPutToken("/api/shortcut/$internalId?arkimeRegressionUser=sac-user2", '{"name":"internal","type":"ip","value":"1.2.3.4","roles":["arkimeUser"]}', $otherToken);
eq_or_diff($json->{text}, 'Permission denied', 'a user can not edit it');
$json = viewerDeleteToken("/api/shortcut/$internalId?arkimeRegressionUser=sac-user2", $otherToken);
eq_or_diff($json->{text}, 'Permission denied', 'a user can not delete it');
$json = viewerPutToken("/api/shortcut/$internalId", '{"name":"internal","type":"ip","value":"10.0.0.0/8\n203.0.113.0/24","roles":["arkimeUser"]}', $token);
ok($json->{success}, 'an admin sets it to the networks');
($internal) = grep { $_->{name} eq 'internal' } @{viewerGet('/api/shortcuts?arkimeRegressionUser=sac-user2')->{data}};
is($internal->{value}, "10.0.0.0/8\n203.0.113.0/24", 'users see the networks the admin set');
ok(!exists $internal->{userId}, 'it still has no owner');
ok($internal->{system}, 'it is still a system shortcut after an admin edits it in the UI');
$json = viewerPostToken('/api/shortcut', '{"name":"internal","type":"ip","value":"1.2.3.4"}', $token);
is($json->{text}, 'A shortcut with the name, internal, already exists', 'there is one internal shortcut');
viewerDeleteToken("/api/shortcut/$internalId", $token);

# the name is reserved: with no internal shortcut, a user can't make one
# (shared, it would be every user's $internal), an admin can
$json = viewerPostToken('/api/shortcut?arkimeRegressionUser=sac-user2', '{"name":"internal","type":"ip","value":"0.0.0.0/0","roles":["arkimeUser"]}', $otherToken);
is($json->{text}, 'Only an admin can name a shortcut internal', 'a user can not create a shortcut named internal');
$json = viewerPostToken('/api/shortcut?arkimeRegressionUser=sac-user2', '{"name":"not_internal","type":"ip","value":"0.0.0.0/0"}', $otherToken);
my $notInternalId = $json->{shortcut}->{id};
ok($notInternalId, 'a user creates another ip shortcut');
$json = viewerPutToken("/api/shortcut/$notInternalId?arkimeRegressionUser=sac-user2", '{"name":"internal","type":"ip","value":"0.0.0.0/0"}', $otherToken);
is($json->{text}, 'Only an admin can name a shortcut internal', 'a user can not rename a shortcut to internal');
$json = viewerPutToken("/api/shortcut/$notInternalId?arkimeRegressionUser=sac-user2", '{"name":"not_internal","type":"ip","value":"10.0.0.0/8"}', $otherToken);
ok($json->{success}, 'a user still edits that shortcut');
viewerDeleteToken("/api/shortcut/$notInternalId", $token);
$json = viewerPostToken('/api/shortcut', '{"name":"internal","type":"ip","value":"10.0.0.0/8","roles":["arkimeUser"]}', $token);
ok($json->{success}, 'an admin can create a shortcut named internal');
viewerDeleteToken("/api/shortcut/$json->{shortcut}->{id}", $token);

# only an admin sets or unsets system, capture only uses system shortcuts
$json = viewerPostToken('/api/shortcut?arkimeRegressionUser=sac-user2', '{"name":"user2_system","type":"ip","value":"1.2.3.4","system":true}', $otherToken);
is($json->{text}, 'Only an admin can set a system shortcut', 'a user can not create a system shortcut');
$json = viewerPostToken('/api/shortcut?arkimeRegressionUser=sac-user2', '{"name":"user2_system","type":"ip","value":"1.2.3.4"}', $otherToken);
ok($json->{success} && !$json->{shortcut}->{system}, 'a user creates a shortcut that is not a system one');
my $user2SystemId = $json->{shortcut}->{id};
$json = viewerPutToken("/api/shortcut/$user2SystemId?arkimeRegressionUser=sac-user2", '{"name":"user2_system","type":"ip","value":"1.2.3.4","system":true}', $otherToken);
is($json->{text}, 'Only an admin can set a system shortcut', 'a user can not make theirs a system one');
$json = viewerPutToken("/api/shortcut/$user2SystemId", '{"name":"user2_system","type":"ip","value":"1.2.3.4","system":"yes"}', $token);
is($json->{text}, 'System must be true or false', 'system is a boolean');
$json = viewerPutToken("/api/shortcut/$user2SystemId", '{"name":"user2_system","type":"ip","value":"1.2.3.4","system":true}', $token);
ok($json->{success} && $json->{shortcut}->{system}, 'an admin makes it a system one');
$json = viewerPutToken("/api/shortcut/$user2SystemId?arkimeRegressionUser=sac-user2", '{"name":"user2_system","type":"ip","value":"1.2.3.5"}', $otherToken);
ok($json->{success} && $json->{shortcut}->{system}, 'its owner can still edit it, and it stays a system one');
$json = viewerPutToken("/api/shortcut/$user2SystemId?arkimeRegressionUser=sac-user2", '{"name":"user2_system","type":"ip","value":"1.2.3.6","system":true}', $otherToken);
ok($json->{success}, 'its owner can send system unchanged');
$json = viewerPutToken("/api/shortcut/$user2SystemId?arkimeRegressionUser=sac-user2", '{"name":"user2_system","type":"ip","value":"1.2.3.6","system":false}', $otherToken);
is($json->{text}, 'Only an admin can set a system shortcut', 'its owner can not unset system');
$json = viewerDeleteToken("/api/shortcut/$user2SystemId?arkimeRegressionUser=sac-user2", $otherToken);
is($json->{text}, 'Only an admin can delete a system shortcut', 'its owner can not delete it');
my ($user2System) = grep { $_->{id} eq $user2SystemId } @{viewerGet('/api/shortcuts?arkimeRegressionUser=sac-user2')->{data}};
ok($user2System->{system}, 'it is still a system one');
is($user2System->{value}, '1.2.3.6', 'with the values its owner set');

# a user who can edit someone else's shortcut can't set or unset system on it either
$json = viewerPostToken('/api/shortcut', '{"name":"shared_edit","type":"ip","value":"1.1.1.1","roles":["arkimeUser"],"editRoles":["arkimeUser"]}', $token);
my $sharedEditId = $json->{shortcut}->{id};
$json = viewerPutToken("/api/shortcut/$sharedEditId?arkimeRegressionUser=sac-user2", '{"name":"shared_edit","type":"ip","value":"1.1.1.2","system":true}', $otherToken);
is($json->{text}, 'Only an admin can set a system shortcut', 'an editor can not set system');
$json = viewerPutToken("/api/shortcut/$sharedEditId", '{"name":"shared_edit","type":"ip","value":"1.1.1.1","roles":["arkimeUser"],"editRoles":["arkimeUser"],"system":true}', $token);
ok($json->{shortcut}->{system}, 'an admin sets system on it');
$json = viewerPutToken("/api/shortcut/$sharedEditId?arkimeRegressionUser=sac-user2", '{"name":"shared_edit","type":"ip","value":"1.1.1.2","system":false}', $otherToken);
is($json->{text}, 'Only an admin can set a system shortcut', 'an editor can not unset system');
$json = viewerDeleteToken("/api/shortcut/$sharedEditId?arkimeRegressionUser=sac-user2", $otherToken);
isnt($json->{success}, 1, 'an editor can not delete it');

# names are unique, so no other shortcut can take a system shortcut's name
$json = viewerPostToken('/api/shortcut?arkimeRegressionUser=sac-user2', '{"name":"shared_edit","type":"ip","value":"9.9.9.9"}', $otherToken);
is($json->{text}, 'A shortcut with the name, shared_edit, already exists', 'a user can not make another with its name');
$json = viewerPostToken('/api/shortcut', '{"name":"shared_edit","type":"ip","value":"9.9.9.9","system":true}', $token);
is($json->{text}, 'A shortcut with the name, shared_edit, already exists', 'nor can an admin, system or not');
$json = viewerPutToken("/api/shortcut/$sharedEditId", '{"name":"user2_system","type":"ip","value":"1.1.1.1","roles":["arkimeUser"],"editRoles":["arkimeUser"]}', $token);
is($json->{text}, 'A shortcut with the name, user2_system, already exists', 'a system shortcut can not be renamed to the name of another');
$json = viewerPutToken("/api/shortcut/$user2SystemId", '{"name":"user2_system","type":"ip","value":"1.2.3.6","system":false}', $token);
ok($json->{success} && !$json->{shortcut}->{system}, 'an admin unsets system');
$json = viewerDeleteToken("/api/shortcut/$user2SystemId?arkimeRegressionUser=sac-user2", $otherToken);
ok($json->{success}, 'then its owner can delete it');
viewerDeleteToken("/api/shortcut/$sharedEditId", $token);

# a dashboard's own expressions only use system shortcuts the user can see, the typed search uses any
$json = viewerPostToken('/api/shortcut', '{"name":"dash_nets","type":"ip","value":"10.9.9.9","roles":["arkimeUser"]}', $token);
my $dashNetsId = $json->{shortcut}->{id};
is(viewerGet('/api/buildquery?date=-1&expression=' . uri_escape('ip.src == $dash_nets'))->{error}, undef, 'the typed search uses a shortcut that is not a system one');
is(viewerGet('/api/buildquery?date=-1&dashboardExpression=' . uri_escape('ip.src == $dash_nets'))->{error}, '$dash_nets is not a system shortcut, dashboards only use system shortcuts', 'a dashboard does not');
like(viewerGet('/api/buildquery?date=-1&dashboardExpression=' . uri_escape('ip.src == $no_such_nets'))->{error}, qr/Shortcut not found/, 'a dashboard reports a missing shortcut');
is(viewerPost('/api/buildquery', '{"date":-1,"dashboardExpression":["ip.src == 1.2.3.4"]}')->{error}, 'Dashboard expression needs to be a string', 'a dashboard expression is a string');
my $sumDash = viewerPostToken('/api/sessions/summary', to_json({date => -1, facets => 1, noStats => JSON::true, widgets => [{id => "d", field => "ip.src", dashboardExpression => 'ip.src == $dash_nets'}]}), $token);
my ($dashChunk) = grep { ref($_) eq "HASH" && ($_->{id} // "") eq "d" } @{ref($sumDash) eq "ARRAY" ? $sumDash : []};
like($dashChunk->{error} // to_json($sumDash), qr/dash_nets is not a system shortcut/, 'a dashboard widget filter does not either');
viewerPutToken("/api/shortcut/$dashNetsId", '{"name":"dash_nets","type":"ip","value":"10.9.9.9","roles":["arkimeUser"],"system":true}', $token);
is(viewerGet('/api/buildquery?date=-1&dashboardExpression=' . uri_escape('ip.src == $dash_nets'))->{error}, undef, 'a dashboard uses a system shortcut');
is(viewerGet('/api/buildquery?date=-1&arkimeRegressionUser=sac-user2&dashboardExpression=' . uri_escape('ip.src == $dash_nets'))->{error}, undef, 'for every user it is shared with');
viewerPutToken("/api/shortcut/$dashNetsId", '{"name":"dash_nets","type":"ip","value":"10.9.9.9","roles":[],"system":true}', $token);
like(viewerGet('/api/buildquery?date=-1&arkimeRegressionUser=sac-user2&dashboardExpression=' . uri_escape('ip.src == $dash_nets'))->{error}, qr/Shortcut not found/, 'but not users it is not shared with');
viewerPutToken("/api/shortcut/$dashNetsId", '{"name":"dash_nets","type":"ip","value":"10.9.9.9","roles":[],"system":false}', $token);
viewerDeleteToken("/api/shortcut/$dashNetsId", $token);

# A change's own sync runs after it is written, even while other syncs race it, so the copy is never left stale
SKIP: {
    skip "shortcuts are only copied to an ES lookups index when the sessions are in ES", 2 if $ArkimeTest::noEs;
    my $token2 = getTokenCookie2();
    $json = viewerPostToken2('/api/shortcut', '{"name":"sync_race","type":"ip","value":"10.0.0.0"}', $token2);
    my $raceId = $json->{shortcut}->{id};
    my $pid = fork() // die "can't fork: $!";
    if ($pid == 0) {
        my $ua = LWP::UserAgent->new(timeout => 10);
        my $end = time() + 4;
        $ua->get("http://$ArkimeTest::host:8124/api/syncshortcuts") while (time() < $end);
        exit(0);
    }
    my $stale = 0;
    for (my $i = 1; $i <= 15; $i++) {
        my $r = HTTP::Request->new('PUT', "http://$ArkimeTest::host:8124/api/shortcut/$raceId");
        $r->header('Content-Type' => 'application/json', 'x-arkime-cookie' => $token2);
        $r->content(qq({"name":"sync_race","type":"ip","value":"10.0.0.$i"}));
        $ArkimeTest::userAgent->request($r);
        my $copy = esGet("/tests2_lookups/_doc/$raceId")->{_source};
        $stale++ if (join(",", @{$copy->{ip} // []}) ne "10.0.0.$i");
    }
    waitpid($pid, 0);
    is($stale, 0, 'every edit is in the local copy once it returns, while syncs race it');
    viewerDeleteToken2("/api/shortcut/$raceId", $token2);
    ok(!esGet("/tests2_lookups/_doc/$raceId")->{found}, 'the delete is in the local copy once it returns');
}

# a shortcut has a max number of values, and a user a max number of shortcuts
{
    viewerGet("/regressionTests/deleteAllShortcuts");
    my $post = sub { return viewerPostToken("/api/shortcut?arkimeRegressionUser=sac-user2", $_[0], $otherToken); };
    my $full = join(",", 1..65536);
    ok($post->(qq({"name":"limit_full","type":"number","value":"$full"}))->{success}, "a shortcut can have 65536 values");
    is($post->(qq({"name":"limit_over","type":"number","value":"$full,65537"}))->{i18n}, "api.shortcuts.tooManyValues", "but not more");
    my $created = 0;
    for (my $i = 0; $i < 99; $i++) { $created++ if ($post->(qq({"name":"limit_$i","type":"number","value":"$i"}))->{success}); }
    is($created, 99, "can have 100 shortcuts");
    is($post->('{"name":"limit_100","type":"number","value":"1"}')->{i18n}, "api.shortcuts.tooMany", "can't have more");
    ok(viewerPostToken("/api/shortcut", '{"name":"limit_admin","type":"number","value":"1"}', $token)->{success}, "another user still can");
    viewerPostToken("/api/user", '{"userId": "sac-giver", "userName": "giver", "enabled":true, "password":"password", "roles":["arkimeUser"]}', $token);
    my $giverToken = getTokenCookie("sac-giver");
    my $give = viewerPostToken("/api/shortcut?arkimeRegressionUser=sac-giver", '{"name":"limit_give","type":"number","value":"1"}', $giverToken);
    $give = viewerPutToken("/api/shortcut/$give->{shortcut}->{id}?arkimeRegressionUser=sac-giver", '{"name":"limit_give","type":"number","value":"1","userId":"sac-user2"}', $giverToken);
    is($give->{i18n}, "api.shortcuts.ownerTooMany", "can't give one to a user with 100");
    viewerDeleteToken("/api/user/sac-giver", $token);
    viewerGet("/regressionTests/deleteAllShortcuts");
}

# remove sac-user2
viewerDeleteToken("/api/user/sac-user2", $token);
