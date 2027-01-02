use Test::More tests => 273;
use ArkimeTest;
use JSON;
use Test::Differences;
use Data::Dumper;
use strict;

# clean old users
viewerGet("/regressionTests/deleteAllUsers");
viewerGet("/regressionTests/deleteAllShareables");

my $adminToken = getTokenCookie();
my $token = getTokenCookie('sac-test1');
my $token2 = getTokenCookie('sac-test2');

# create test users
viewerPostToken("/api/user", '{"userId": "sac-test1", "userName": "sac-test1", "enabled":true, "password":"password", "roles":["arkimeUser"]}', $adminToken);
viewerPostToken("/api/user", '{"userId": "sac-test2", "userName": "sac-test2", "enabled":true, "password":"password", "roles":["arkimeUser", "cont3xtUser"]}', $adminToken);

# No shareables
my $info = viewerGet("/api/shareables?type=test&arkimeRegressionUser=sac-test1");
eq_or_diff($info->{data}, from_json("[]"), "empty shareables");

# create shareable and it gets returned
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name": "shareable1", "description": "important item", "type": "test", "data": {"key": "value"}}', $token);
my $id1 = $info->{id};
ok($info->{success}, "create shareable success");
ok($info->{shareable}->{id}, "shareable has id");
is($info->{shareable}->{name}, "shareable1", "shareable name is correct");
is($info->{shareable}->{description}, "important item", "shareable description is correct");
is($info->{shareable}->{type}, "test", "shareable type is correct");
is($info->{shareable}->{creator}, "sac-test1", "shareable creator is set");
ok($info->{shareable}->{created}, "shareable has created date");
ok($info->{shareable}->{updated}, "shareable has updated date");

# fetch shareables returns newly created shareable
$info = viewerGet("/api/shareables?type=test&arkimeRegressionUser=sac-test1");
is($info->{recordsTotal}, 1, "returns 1 recordsTotal");
is($info->{data}->[0]->{name}, "shareable1", "shareable name in list");
is($info->{data}->[0]->{description}, "important item", "shareable description in list");
is($info->{data}->[0]->{canEdit}, 1, "creator can edit");
is($info->{data}->[0]->{canDelete}, 1, "creator can delete");

# get specific shareable
$info = viewerGet("/api/shareable/${id1}?arkimeRegressionUser=sac-test1");
ok($info->{success}, "get shareable success");
is($info->{shareable}->{name}, "shareable1", "got shareable with correct name");
is($info->{shareable}->{description}, "important item", "got shareable with correct description");
is($info->{shareable}->{canEdit}, 1, "creator has canEdit");
is($info->{shareable}->{canDelete}, 1, "creator has canDelete");

# fail delete with invalid id
$info = viewerDeleteToken("/api/shareable/badid?arkimeRegressionUser=sac-test1", $token);
ok(!$info->{success}, "can't delete with bad id");

# still see 1 shareable
$info = viewerGet("/api/shareables?type=test&arkimeRegressionUser=sac-test1");
eq_or_diff($info->{recordsTotal}, 1, "still returns 1 recordsTotal");

# can update shareable
$info = viewerPutToken("/api/shareable/${id1}?arkimeRegressionUser=sac-test1", '{"name": "shareable1updated", "description": "important item updated", "data": {"key": "newvalue"}}', $token);
ok($info->{success}, "update shareable success");
is($info->{shareable}->{name}, "shareable1updated", "shareable name updated");
is($info->{shareable}->{description}, "important item updated", "shareable description updated");
is($info->{shareable}->{data}->{key}, "newvalue", "shareable data updated");
is($info->{shareable}->{creator}, "sac-test1", "creator unchanged");
ok($info->{shareable}->{created}, "created date still exists");

# creator is preserved on update
my $originalCreated = $info->{shareable}->{created};
my $originalUpdated = $info->{shareable}->{updated};
sleep(1);
$info = viewerPutToken("/api/shareable/${id1}?arkimeRegressionUser=sac-test1", '{"name": "shareable1v2", "data": {"key": "value3"}}', $token);
is($info->{shareable}->{created}, $originalCreated, "created date preserved");
ok($info->{shareable}->{updated} ne $originalUpdated, "updated date changed");

# cannot change type on update
$info = viewerPutToken("/api/shareable/${id1}?arkimeRegressionUser=sac-test1", '{"name": "shareable1v2", "type": "different", "data": {"key": "value3"}}', $token);
ok(!$info->{success}, "cannot change shareable type");
ok($info->{text}, "error message returned when trying to change type");

# sac-test2 cannot see view created by sac-test1 without sharing
$info = viewerGet("/api/shareables?type=test&arkimeRegressionUser=sac-test2");
is($info->{recordsTotal}, 0, "sac-test2 cannot see sac-test1's shareable");

# sac-test2 cannot get shareable created by sac-test1
$info = viewerGet("/api/shareable/${id1}?arkimeRegressionUser=sac-test2");
ok(!$info->{success}, "sac-test2 cannot get sac-test1's shareable");

# sac-test2 cannot delete shareable created by sac-test1
$info = viewerDeleteToken("/api/shareable/${id1}?arkimeRegressionUser=sac-test2", $token2);
ok(!$info->{success}, "sac-test2 cannot delete sac-test1's shareable");

# can update shareable to add view permissions
$info = viewerPutToken("/api/shareable/${id1}?arkimeRegressionUser=sac-test1", '{"name": "shareable1v2", "data": {"key": "value3"}, "viewUsers": ["sac-test2"]}', $token);
ok($info->{success}, "update shareable with viewUsers success");

# sac-test2 can now see shareable via viewUsers
$info = viewerGet("/api/shareables?type=test&arkimeRegressionUser=sac-test2");
is($info->{recordsTotal}, 1, "sac-test2 can see sac-test1's shareable via viewUsers");
is($info->{data}->[0]->{canEdit}, 0, "sac-test2 cannot edit (viewUsers only)");
is($info->{data}->[0]->{canDelete}, 0, "sac-test2 cannot delete (viewUsers only)");

# sac-test2 can now get shareable
$info = viewerGet("/api/shareable/${id1}?arkimeRegressionUser=sac-test2");
ok($info->{success}, "sac-test2 can get sac-test1's shareable via viewUsers");
is($info->{shareable}->{canEdit}, 0, "sac-test2 cannot edit");
is($info->{shareable}->{canDelete}, 0, "sac-test2 cannot delete");

# can update shareable to add edit permissions via editUsers
$info = viewerPutToken("/api/shareable/${id1}?arkimeRegressionUser=sac-test1", '{"name": "shareable1v2", "data": {"key": "value3"}, "viewUsers": [], "editUsers": ["sac-test2"]}', $token);
ok($info->{success}, "update shareable with editUsers success");

# sac-test2 can now edit and see it in list
$info = viewerGet("/api/shareables?type=test&arkimeRegressionUser=sac-test2&viewOnly=false");
is($info->{recordsTotal}, 1, "sac-test2 sees shareable via editUsers");
is($info->{data}->[0]->{canEdit}, 1, "sac-test2 can edit (editUsers)");
is($info->{data}->[0]->{canDelete}, 0, "sac-test2 still cannot delete (editUsers only)");

# sac-test2 can update shareable
$info = viewerPutToken("/api/shareable/${id1}?arkimeRegressionUser=sac-test2", '{"name": "shareable1edited", "data": {"key": "newkey"}}', $token2);
ok($info->{success}, "sac-test2 can edit shareable via editUsers");
is($info->{shareable}->{name}, "shareable1edited", "sac-test2 updated shareable");

# can update shareable to add view permissions via viewRoles
$info = viewerPutToken("/api/shareable/${id1}?arkimeRegressionUser=sac-test1", '{"name": "shareable1final", "data": {"key": "value"}, "editUsers": [], "viewRoles": ["cont3xtUser"]}', $token);
ok($info->{success}, "update shareable with viewRoles success");

# sac-test2 can now see it because sac-test2 has cont3xtUser role
$info = viewerGet("/api/shareables?type=test&arkimeRegressionUser=sac-test2");
is($info->{recordsTotal}, 1, "sac-test2 sees shareable via viewRoles");
is($info->{data}->[0]->{canEdit}, 0, "sac-test2 cannot edit (viewRoles only)");

# can delete shareable when creator
$info = viewerDeleteToken("/api/shareable/${id1}?arkimeRegressionUser=sac-test1", $token);
ok($info->{success}, "creator can delete shareable");

# shareable is gone
$info = viewerGet("/api/shareables?type=test&arkimeRegressionUser=sac-test1");
is($info->{recordsTotal}, 0, "shareable deleted");

# create another shareable with editRoles
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name": "shareable2", "type": "test2", "data": {"test": "data"}, "editRoles": ["cont3xtUser"]}', $token);
my $id2 = $info->{id};
ok($info->{success}, "create shareable with editRoles");

# sac-test2 can edit because they have cont3xtUser role
$info = viewerGet("/api/shareables?type=test2&arkimeRegressionUser=sac-test2&viewOnly=false");
is($info->{recordsTotal}, 1, "sac-test2 sees shareable via editRoles");
is($info->{data}->[0]->{canEdit}, 1, "sac-test2 can edit via editRoles");

# list with viewOnly parameter - default is true so excludes editRoles access
$info = viewerGet("/api/shareables?type=test2&arkimeRegressionUser=sac-test2");
is($info->{recordsTotal}, 0, "viewOnly=true (default) excludes editRoles access");

# list with viewOnly=false shows editRoles access
$info = viewerGet("/api/shareables?type=test2&viewOnly=false&arkimeRegressionUser=sac-test2");
is($info->{recordsTotal}, 1, "viewOnly=false includes editRoles access");

# admin can always delete
$info = viewerDeleteToken("/api/shareable/${id2}?arkimeRegressionUser=anonymous", $adminToken);
ok($info->{success}, "arkimeAdmin can delete shareable");

# type parameter validation, empty is still rejected but missing now lists all
$info = viewerGet("/api/shareables?type=&arkimeRegressionUser=sac-test1");
ok(!$info->{success}, "empty type parameter fails");

# create shareable with non-existent user in viewUsers
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name": "shareable3", "type": "test", "data": {}, "viewUsers": ["nonexistent-user"]}', $token);
my $id3 = $info->{id};
ok($info->{success}, "create shareable with non-existent user");

# verify non-existent user is not in viewUsers
$info = viewerGet("/api/shareable/${id3}?arkimeRegressionUser=sac-test1");
is_deeply($info->{shareable}->{viewUsers}, [], "non-existent user not stored in viewUsers");

# update with non-existent user mixed with valid user
$info = viewerPutToken("/api/shareable/${id3}?arkimeRegressionUser=sac-test1", '{"name": "shareable3", "data": {}, "viewUsers": ["sac-test2", "nonexistent-user", "another-fake-user"]}', $token);
ok($info->{success}, "update shareable with mixed valid and non-existent users");

# verify only valid user is stored
$info = viewerGet("/api/shareable/${id3}?arkimeRegressionUser=sac-test1");
is_deeply($info->{shareable}->{viewUsers}, ["sac-test2"], "only valid users stored");

# delete shareable
viewerDeleteToken("/api/shareable/${id3}?arkimeRegressionUser=sac-test1", $token);

# --- Input validation tests ---

# create shareable missing name
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"type": "test", "data": {}}', $token);
ok(!$info->{success}, "create fails without name");
is($info->{text}, "Missing shareable name", "correct error for missing name");

# create shareable missing type
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name": "notype", "data": {}}', $token);
ok(!$info->{success}, "create fails without type");
is($info->{text}, "Missing shareable type", "correct error for missing type");

# create shareable with non-string description
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name": "test", "type": "test", "description": 123}', $token);
ok(!$info->{success}, "create fails with non-string description");
is($info->{text}, "Description must be a string", "correct error for bad description");

# update non-existent shareable
$info = viewerPutToken("/api/shareable/nonexistent123?arkimeRegressionUser=sac-test1", '{"name": "x", "data": {}}', $token);
ok(!$info->{success}, "update non-existent shareable fails");

# get non-existent shareable
$info = viewerGet("/api/shareable/nonexistent123?arkimeRegressionUser=sac-test1");
ok(!$info->{success}, "get non-existent shareable fails");

# update with non-string description
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name": "desctest", "type": "test", "data": {}}', $token);
my $idDesc = $info->{id};
$info = viewerPutToken("/api/shareable/${idDesc}?arkimeRegressionUser=sac-test1", '{"name": "desctest", "description": ["array"]}', $token);
ok(!$info->{success}, "update fails with non-string description");
is($info->{text}, "Description must be a string", "correct error for bad description on update");

# --- Pagination tests ---
# create multiple shareables for pagination
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name": "alpha", "type": "pagtest", "data": {}}', $token);
my $idPA = $info->{id};
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name": "beta", "type": "pagtest", "data": {}}', $token);
my $idPB = $info->{id};
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name": "gamma", "type": "pagtest", "data": {}}', $token);
my $idPG = $info->{id};

# length limits results
$info = viewerGet("/api/shareables?type=pagtest&arkimeRegressionUser=sac-test1&length=2");
is(scalar @{$info->{data}}, 2, "length=2 returns 2 shareables");
is($info->{recordsTotal}, 3, "recordsTotal still 3 with length=2");

# start offsets results
$info = viewerGet("/api/shareables?type=pagtest&arkimeRegressionUser=sac-test1&length=2&start=2");
is(scalar @{$info->{data}}, 1, "start=2 length=2 returns 1 remaining");

# start beyond data returns empty
$info = viewerGet("/api/shareables?type=pagtest&arkimeRegressionUser=sac-test1&start=100");
is(scalar @{$info->{data}}, 0, "start beyond data returns empty");
is($info->{recordsTotal}, 3, "recordsTotal still correct with large start");

# --- Type isolation tests ---
# shareables of different type should not appear
$info = viewerGet("/api/shareables?type=other&arkimeRegressionUser=sac-test1");
is($info->{recordsTotal}, 0, "different type returns 0");
eq_or_diff($info->{data}, from_json("[]"), "different type returns empty data");

# --- Permission edge cases ---

# viewUser cannot edit
$info = viewerPutToken("/api/shareable/${idPA}?arkimeRegressionUser=sac-test1", '{"name": "alpha", "data": {}, "viewUsers": ["sac-test2"]}', $token);
ok($info->{success}, "add sac-test2 as viewUser");
$info = viewerPutToken("/api/shareable/${idPA}?arkimeRegressionUser=sac-test2", '{"name": "hacked", "data": {}}', $token2);
ok(!$info->{success}, "viewUser cannot edit shareable");

# viewUser cannot delete
$info = viewerDeleteToken("/api/shareable/${idPA}?arkimeRegressionUser=sac-test2", $token2);
ok(!$info->{success}, "viewUser cannot delete shareable");

# editUser cannot delete (only creator/admin)
$info = viewerPutToken("/api/shareable/${idPA}?arkimeRegressionUser=sac-test1", '{"name": "alpha", "data": {}, "viewUsers": [], "editUsers": ["sac-test2"]}', $token);
ok($info->{success}, "add sac-test2 as editUser");
$info = viewerDeleteToken("/api/shareable/${idPA}?arkimeRegressionUser=sac-test2", $token2);
ok(!$info->{success}, "editUser cannot delete shareable");

# shared field is correct
$info = viewerGet("/api/shareables?type=pagtest&arkimeRegressionUser=sac-test1&viewOnly=false");
is($info->{data}->[0]->{shared}, 0, "creator sees shared=false");
$info = viewerGet("/api/shareables?type=pagtest&arkimeRegressionUser=sac-test2&viewOnly=false");
is($info->{data}->[0]->{shared}, 1, "non-creator sees shared=true");

# --- Extra field sanitization tests ---

# create shareable with extra top-level fields
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name": "sanitize-test", "type": "santest", "data": {"key":"val"}, "evil": "data", "badField": 123}', $token);
ok($info->{success}, "create with extra fields succeeds");
my $idSan = $info->{id};
ok(!exists $info->{shareable}->{evil}, "extra field 'evil' not in create response");
ok(!exists $info->{shareable}->{badField}, "extra field 'badField' not in create response");

# verify extra fields not persisted
$info = viewerGet("/api/shareable/${idSan}?arkimeRegressionUser=sac-test1");
ok(!exists $info->{shareable}->{evil}, "extra field 'evil' not persisted");
ok(!exists $info->{shareable}->{badField}, "extra field 'badField' not persisted");

# update shareable with extra top-level fields
$info = viewerPutToken("/api/shareable/${idSan}?arkimeRegressionUser=sac-test1", '{"name": "sanitize-test", "data": {"key":"val"}, "injected": true, "foo": "bar"}', $token);
ok($info->{success}, "update with extra fields succeeds");
ok(!exists $info->{shareable}->{injected}, "extra field 'injected' not in update response");
ok(!exists $info->{shareable}->{foo}, "extra field 'foo' not in update response");

# try to override creator via body on create
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name": "creator-test", "type": "santest", "data": {}, "creator": "sac-test2"}', $token);
my $idCreator = $info->{id};
is($info->{shareable}->{creator}, "sac-test1", "creator cannot be overridden on create");

# try to override creator via body on update
$info = viewerPutToken("/api/shareable/${idCreator}?arkimeRegressionUser=sac-test1", '{"name": "creator-test", "data": {}, "creator": "sac-test2"}', $token);
is($info->{shareable}->{creator}, "sac-test1", "creator cannot be overridden on update");

viewerDeleteToken("/api/shareable/${idSan}?arkimeRegressionUser=sac-test1", $token);
viewerDeleteToken("/api/shareable/${idCreator}?arkimeRegressionUser=sac-test1", $token);

# --- Ownership / permission tests ---

# create shareable owned by sac-test1 with edit access for sac-test2
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name": "own-test", "type": "owntest", "data": {}, "editUsers": ["sac-test2"]}', $token);
my $idOwn = $info->{id};

# editor can update name/data but creator stays the same
$info = viewerPutToken("/api/shareable/${idOwn}?arkimeRegressionUser=sac-test2", '{"name": "editor-changed", "data": {"edited": true}}', $token2);
ok($info->{success}, "editor can update shareable");
is($info->{shareable}->{name}, "editor-changed", "editor updated name");
is($info->{shareable}->{creator}, "sac-test1", "creator unchanged after editor update");

# editor tries to override creator field
$info = viewerPutToken("/api/shareable/${idOwn}?arkimeRegressionUser=sac-test2", '{"name": "editor-changed", "data": {}, "creator": "sac-test2"}', $token2);
is($info->{shareable}->{creator}, "sac-test1", "editor cannot steal ownership via creator field");

# editor cannot delete
$info = viewerDeleteToken("/api/shareable/${idOwn}?arkimeRegressionUser=sac-test2", $token2);
ok(!$info->{success}, "editor cannot delete shareable");

# editor cannot change permissions (editUsers/viewUsers)
$info = viewerPutToken("/api/shareable/${idOwn}?arkimeRegressionUser=sac-test2", '{"name": "editor-changed", "data": {}, "editUsers": [], "viewUsers": ["sac-test2"]}', $token2);
ok($info->{success}, "editor update with permission changes accepted");
# verify editor removed themselves from editUsers
$info = viewerGet("/api/shareable/${idOwn}?arkimeRegressionUser=sac-test1");
is_deeply($info->{shareable}->{editUsers}, [], "editor can change editUsers (removed self)");

# sac-test2 can no longer edit after removing self from editUsers
$info = viewerPutToken("/api/shareable/${idOwn}?arkimeRegressionUser=sac-test2", '{"name": "nope", "data": {}}', $token2);
ok(!$info->{success}, "editor who removed self can no longer edit");

# creator can still edit and delete
$info = viewerPutToken("/api/shareable/${idOwn}?arkimeRegressionUser=sac-test1", '{"name": "creator-edit", "data": {}}', $token);
ok($info->{success}, "creator can still edit");
$info = viewerDeleteToken("/api/shareable/${idOwn}?arkimeRegressionUser=sac-test1", $token);
ok($info->{success}, "creator can delete");

# --- data field type validation tests ---

# create shareable with string data should fail
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"bad_data1","type":"test","data":"not-an-object"}', $token);
ok(!$info->{success}, "create shareable with string data fails");
is($info->{text}, "Data must be an object", "create string data error message");
is($info->{i18n}, "api.shareables.dataMustBeObject", "create string data error key");

# create shareable with array data should fail
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"bad_data2","type":"test","data":["bad"]}', $token);
ok(!$info->{success}, "create shareable with array data fails");
is($info->{text}, "Data must be an object", "create array data error message");

# create shareable with valid object data should succeed
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"good_data","type":"test","data":{"key":"value"}}', $token);
ok($info->{success}, "create shareable with object data succeeds");
my $idData = $info->{id};

# --- layout shareable shape validation tests ---
# the three layout types (sessionsTableLayout, sessionsInfoLayout,
# spiviewLayout) require their data to look like a real layout, unlike
# generic shareable types which accept any object

$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"bad_layout1","type":"sessionsTableLayout","data":{}}', $token);
ok(!$info->{success}, "create sessionsTableLayout with empty data fails");
is($info->{text}, "Missing columns", "sessionsTableLayout missing columns error message");
is($info->{i18n}, "api.shareables.missingColumns", "sessionsTableLayout missing columns i18n");

$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"bad_layout2","type":"sessionsTableLayout","data":{"columns":["ip.src"]}}', $token);
ok(!$info->{success}, "create sessionsTableLayout missing order fails");
is($info->{text}, "Missing sort order", "sessionsTableLayout missing order error message");
is($info->{i18n}, "api.shareables.missingSortOrder", "sessionsTableLayout missing order i18n");

$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"good_layout1","type":"sessionsTableLayout","data":{"columns":["ip.src"],"order":[["firstPacket","desc"]]}}', $token);
ok($info->{success}, "create sessionsTableLayout with valid data succeeds");
my $idGoodLayout1 = $info->{id};

$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"bad_layout3","type":"sessionsInfoLayout","data":{}}', $token);
ok(!$info->{success}, "create sessionsInfoLayout with empty data fails");
is($info->{text}, "Missing fields", "sessionsInfoLayout missing fields error message");
is($info->{i18n}, "api.shareables.missingFields", "sessionsInfoLayout missing fields i18n");

$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"good_layout2","type":"sessionsInfoLayout","data":{"fields":["ip.src"]}}', $token);
ok($info->{success}, "create sessionsInfoLayout with valid data succeeds");
my $idGoodLayout2 = $info->{id};

$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"bad_layout4","type":"spiviewLayout","data":{}}', $token);
ok(!$info->{success}, "create spiviewLayout with empty data fails");
is($info->{text}, "Missing fields", "spiviewLayout missing fields error message");

$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"good_layout3","type":"spiviewLayout","data":{"fields":"ip.src:100"}}', $token);
ok($info->{success}, "create spiviewLayout with valid data succeeds");
my $idGoodLayout3 = $info->{id};

# updating a layout to strip its required data is rejected the same way
$info = viewerPutToken("/api/shareable/${idGoodLayout1}?arkimeRegressionUser=sac-test1", '{"data":{"order":[["firstPacket","desc"]]}}', $token);
ok(!$info->{success}, "update sessionsTableLayout removing columns fails");
is($info->{text}, "Missing columns", "sessionsTableLayout update missing columns error message");

# A shareable whose stored data does not match the layout shape rules (an older
# doc, or one written by other tooling) must still be renameable and shareable:
# an update validates what it was given, not what is already stored. Planting a
# raw doc needs direct ES access, so this is Elasticsearch-users only.
SKIP: {
    skip "planting a raw shareable needs users in Elasticsearch", 4 unless $ArkimeTest::usersElasticsearch =~ m{^https?://};

    esPost("/tests_shareables/_doc/legacyshape1?refresh=true", to_json({
        name => "legacy shape", type => "sessionsTableLayout", creator => "sac-test1",
        created => "2020-01-01T00:00:00Z", updated => "2020-01-01T00:00:00Z",
        viewRoles => [], viewUsers => [], editRoles => [], editUsers => [],
        data => { columns => ["source.ip"] } # no order, unlike what the rules want
    }));

    $info = viewerPutToken("/api/shareable/legacyshape1?arkimeRegressionUser=sac-test1", '{"name":"legacy renamed"}', $token);
    ok($info->{success}, "renaming a layout with a legacy data shape is allowed");
    is($info->{shareable}->{name}, "legacy renamed", "the rename took");

    $info = viewerPutToken("/api/shareable/legacyshape1?arkimeRegressionUser=sac-test1", '{"viewRoles":["arkimeUser"]}', $token);
    ok($info->{success}, "resharing a layout with a legacy data shape is allowed");

    # but sending a bad shape explicitly is still rejected
    $info = viewerPutToken("/api/shareable/legacyshape1?arkimeRegressionUser=sac-test1", '{"data":{"columns":["source.ip"]}}', $token);
    ok(!$info->{success}, "explicitly sending data without order is still rejected");

    viewerDeleteToken("/api/shareable/legacyshape1?arkimeRegressionUser=sac-test1", $token);
}

# --- spigraphConfig (saved graph) shape validation ---
$token = getTokenCookie('sac-test1');
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph ok","type":"spigraphConfig","data":{"field":"source.ip","fields":["source.ip","protocols"],"viewMode":"bar","splitField":"protocols","barMode":"stacked","length":20}}', $token);
ok($info->{success}, "create spigraphConfig with viewMode and fields succeeds");
my $idGraph1 = $info->{id};
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph field only","type":"spigraphConfig","data":{"field":"protocols","viewMode":"pie"}}', $token);
ok($info->{success}, "create spigraphConfig with viewMode and a field string succeeds");
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph tag cloud","type":"spigraphConfig","data":{"field":"protocols","viewMode":"tagcloud"}}', $token);
ok($info->{success}, "create spigraphConfig with the tag cloud view succeeds");
my $idGraph2 = $info->{id};
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph movers","type":"spigraphConfig","data":{"field":"source.ip","viewMode":"movers","compare":"week","length":20}}', $token);
ok($info->{success}, "create spigraphConfig with the movers view and its compare succeeds");
viewerDeleteToken("/api/shareable/$info->{id}?arkimeRegressionUser=sac-test1", $token);
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph tree","type":"spigraphConfig","data":{"field":"source.ip","fields":["source.ip","destination.ip"],"viewMode":"tree","treeRoot":"10.0.0.1","treeDepth":3,"orderBy":"key"}}', $token);
ok($info->{success}, "create spigraphConfig with the tree view, its root, depth and order by succeeds");
viewerDeleteToken("/api/shareable/$info->{id}?arkimeRegressionUser=sac-test1", $token);
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph circle","type":"spigraphConfig","data":{"field":"source.ip","fields":["source.ip","destination.ip"],"viewMode":"circle","colorField":"protocols","maxNodes":50,"length":500}}', $token);
ok($info->{success}, "create spigraphConfig with the circle view, its color field and max shown succeeds");
viewerDeleteToken("/api/shareable/$info->{id}?arkimeRegressionUser=sac-test1", $token);
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph time of day","type":"spigraphConfig","data":{"viewMode":"timeofday","splitField":"protocols","splitLength":5}}', $token);
ok($info->{success}, "create spigraphConfig with the time of day view split by a field succeeds");
viewerDeleteToken("/api/shareable/$info->{id}?arkimeRegressionUser=sac-test1", $token);
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph time of day no split","type":"spigraphConfig","data":{"viewMode":"timeofday"}}', $token);
is($info->{i18n}, "api.shareables.missingGraph", "create spigraphConfig with an unsplit time of day view fails");
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph matrix","type":"spigraphConfig","data":{"field":"source.ip","fields":["source.ip","destination.port"],"viewMode":"matrix","length":10}}', $token);
ok($info->{success}, "create spigraphConfig with the matrix view succeeds");
viewerDeleteToken("/api/shareable/$info->{id}?arkimeRegressionUser=sac-test1", $token);
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph mosaic","type":"spigraphConfig","data":{"field":"destination.geo.country_iso_code","fields":["destination.geo.country_iso_code","protocols"],"viewMode":"mosaic","length":10}}', $token);
ok($info->{success}, "create spigraphConfig with the mosaic view succeeds");
viewerDeleteToken("/api/shareable/$info->{id}?arkimeRegressionUser=sac-test1", $token);
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph icicle","type":"spigraphConfig","data":{"field":"protocols","fields":["protocols","destination.port","destination.ip"],"viewMode":"icicle","other":true,"length":10}}', $token);
ok($info->{success}, "create spigraphConfig with the icicle view succeeds");
viewerDeleteToken("/api/shareable/$info->{id}?arkimeRegressionUser=sac-test1", $token);
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph waffle","type":"spigraphConfig","data":{"field":"protocols","viewMode":"waffle","other":true,"length":10}}', $token);
ok($info->{success}, "create spigraphConfig with the waffle view succeeds");
viewerDeleteToken("/api/shareable/$info->{id}?arkimeRegressionUser=sac-test1", $token);
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph percent","type":"spigraphConfig","data":{"viewMode":"timeline","splitField":"protocols","yScale":"percent","seriesType":"lines"}}', $token);
ok($info->{success}, "create spigraphConfig with a percent timeline succeeds");
viewerDeleteToken("/api/shareable/$info->{id}?arkimeRegressionUser=sac-test1", $token);
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph area","type":"spigraphConfig","data":{"viewMode":"area","splitField":"protocols","splitLength":5,"barMode":"grouped"}}', $token);
ok($info->{success}, "create spigraphConfig with an area split by a field succeeds");
viewerDeleteToken("/api/shareable/$info->{id}?arkimeRegressionUser=sac-test1", $token);
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph area no split","type":"spigraphConfig","data":{"viewMode":"area"}}', $token);
is($info->{i18n}, "api.shareables.missingGraph", "create spigraphConfig with an unsplit area fails");
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph combo","type":"spigraphConfig","data":{"field":"source.ip","viewMode":"combo","metrics":["sessions","bytes"]}}', $token);
ok($info->{success}, "create spigraphConfig with a combo succeeds");
viewerDeleteToken("/api/shareable/$info->{id}?arkimeRegressionUser=sac-test1", $token);
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph scatter","type":"spigraphConfig","data":{"field":"source.ip","viewMode":"scatter","metrics":["sessions","bytes",""],"yScale":"log"}}', $token);
ok($info->{success}, "create spigraphConfig with a scatter succeeds");
viewerDeleteToken("/api/shareable/$info->{id}?arkimeRegressionUser=sac-test1", $token);
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph scatter bad metrics","type":"spigraphConfig","data":{"field":"source.ip","viewMode":"scatter","metrics":["sessions",5]}}', $token);
is($info->{i18n}, "api.shareables.invalidGraph", "create spigraphConfig with a non-string scatter metric fails");
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph boxplot","type":"spigraphConfig","data":{"field":"protocols","viewMode":"boxplot","metricType":"session.length","metrics":["session.length"],"sortMetric":"session.length","metricAgg":"p50","yScale":"log","orientation":"horizontal"}}', $token);
ok($info->{success}, "create spigraphConfig with a box plot succeeds");
viewerDeleteToken("/api/shareable/$info->{id}?arkimeRegressionUser=sac-test1", $token);
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph bad depth","type":"spigraphConfig","data":{"field":"source.ip","viewMode":"tree","treeDepth":"3"}}', $token);
is($info->{i18n}, "api.shareables.invalidGraph", "create spigraphConfig with a non-integer treeDepth fails");
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph bad root","type":"spigraphConfig","data":{"field":"source.ip","viewMode":"tree","treeRoot":5}}', $token);
is($info->{i18n}, "api.shareables.invalidGraph", "create spigraphConfig with a non-string treeRoot fails");
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph bad max shown","type":"spigraphConfig","data":{"field":"source.ip","viewMode":"circle","maxNodes":"50"}}', $token);
is($info->{i18n}, "api.shareables.invalidGraph", "create spigraphConfig with a non-integer maxNodes fails");
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph bad color field","type":"spigraphConfig","data":{"field":"source.ip","viewMode":"circle","colorField":5}}', $token);
is($info->{i18n}, "api.shareables.invalidGraph", "create spigraphConfig with a non-string colorField fails");
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph bad order by","type":"spigraphConfig","data":{"field":"source.ip","viewMode":"bar","orderBy":["key"]}}', $token);
is($info->{i18n}, "api.shareables.invalidGraph", "create spigraphConfig with a non-string orderBy fails");
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph no mode","type":"spigraphConfig","data":{"fields":["source.ip"]}}', $token);
ok(!$info->{success}, "create spigraphConfig without viewMode fails");
is($info->{i18n}, "api.shareables.missingGraph", "spigraphConfig missing viewMode i18n");
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph no field","type":"spigraphConfig","data":{"viewMode":"bar"}}', $token);
ok(!$info->{success}, "create spigraphConfig without a field fails");
is($info->{i18n}, "api.shareables.missingGraph", "spigraphConfig missing field i18n");
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"graph empty fields","type":"spigraphConfig","data":{"viewMode":"bar","fields":[],"field":""}}', $token);
ok(!$info->{success}, "create spigraphConfig with empty fields and field fails");
is($info->{i18n}, "api.shareables.missingGraph", "spigraphConfig empty fields i18n");

# readers normalize a graph, but values of the wrong type are kept out
my @badGraphs = (
    ['a non-string field entry', '"viewMode":"bar","fields":["source.ip",1]'],
    ['an empty field entry', '"viewMode":"bar","fields":[""]'],
    ['an object field', '"viewMode":"bar","field":{"a":1}'],
    ['an object expression', '"viewMode":"bar","field":"source.ip","expression":{"a":1}'],
    ['a non-string metric', '"viewMode":"table","field":"source.ip","metrics":[{}]'],
    ['a string length', '"viewMode":"bar","field":"source.ip","length":"20"'],
    ['a view mode that is not a graph', '"viewMode":"stats","field":"source.ip"'],
    ['a string warning level', '"viewMode":"bar","field":"source.ip","gaugeWarn":"5"'],
    ['an object compare', '"viewMode":"timeline","splitField":"source.ip","compare":{"a":1}'],
);
foreach my $bad (@badGraphs) {
    $info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", qq({"name":"graph bad","type":"spigraphConfig","data":{$bad->[1]}}), $token);
    ok(!$info->{success}, "create spigraphConfig with $bad->[0] fails");
    is($info->{i18n}, "api.shareables.invalidGraph", "spigraphConfig with $bad->[0] i18n");
}

# an update is checked the same way
$info = viewerPutToken("/api/shareable/${idGraph1}?arkimeRegressionUser=sac-test1", '{"data":{"viewMode":"bar","fields":[]}}', $token);
ok(!$info->{success}, "update spigraphConfig removing its fields fails");
is($info->{i18n}, "api.shareables.missingGraph", "spigraphConfig update missing field i18n");
$info = viewerPutToken("/api/shareable/${idGraph1}?arkimeRegressionUser=sac-test1", '{"data":{"viewMode":"bar","field":"source.ip","expression":["a"]}}', $token);
ok(!$info->{success}, "update spigraphConfig with an array expression fails");
is($info->{i18n}, "api.shareables.invalidGraph", "spigraphConfig update invalid i18n");
$info = viewerPutToken("/api/shareable/${idGraph1}?arkimeRegressionUser=sac-test1", '{"data":{"viewMode":"pie","fields":["protocols"],"expression":"port.dst == 53","length":10}}', $token);
ok($info->{success}, "update spigraphConfig with a valid graph succeeds");
eq_or_diff($info->{shareable}->{data}, from_json('{"viewMode":"pie","fields":["protocols"],"expression":"port.dst == 53","length":10}'), "spigraphConfig update stores the new graph");
# a graph's warning and critical levels and its comparison are kept
$info = viewerPutToken("/api/shareable/${idGraph1}?arkimeRegressionUser=sac-test1", '{"data":{"viewMode":"timeline","splitField":"source.ip","compare":"week","gaugeWarn":5,"gaugeCrit":10}}', $token);
ok($info->{success} && $info->{shareable}->{data}->{compare} eq "week" && $info->{shareable}->{data}->{gaugeCrit} == 10, "spigraphConfig keeps compare and levels");

foreach my $id ($idGraph1, $idGraph2) {
    $info = viewerDeleteToken("/api/shareable/${id}?arkimeRegressionUser=sac-test1", $token);
    ok($info->{success}, "delete saved graph");
}

# --- summaryConfig (dashboard) shape validation ---
# a dashboard is v7 shaped (widgets[]) or v6 shaped (fields[]); the import
# handler in SummaryConfigDropdown.vue accepts either, so the API must too

$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"dash v7","type":"summaryConfig","data":{"widgets":[{"id":"w1","viewMode":"stats"}]}}', $token);
ok($info->{success}, "create summaryConfig with widgets succeeds");
my $idDashV7 = $info->{id};

$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"dash v6","type":"summaryConfig","data":{"fields":[{"field":"source.ip","viewMode":"bar","metricType":"sessions"}],"resultsLimit":20,"order":"desc"}}', $token);
ok($info->{success}, "create v6 shaped summaryConfig with fields and no widgets succeeds");
my $idDashV6 = $info->{id};

$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"dash empty","type":"summaryConfig","data":{"widgets":[]}}', $token);
ok($info->{success}, "create summaryConfig with an empty widgets array succeeds");
my $idDashEmpty = $info->{id};

$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"dash bad","type":"summaryConfig","data":{"colorScheme":"rainbow"}}', $token);
ok(!$info->{success}, "create summaryConfig with neither widgets nor fields fails");
is($info->{i18n}, "api.shareables.missingWidgets", "summaryConfig missing widgets or fields i18n");

# entries have to be objects, a null entry throws in the dashboard loader
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"dash null","type":"summaryConfig","data":{"fields":[null]}}', $token);
ok(!$info->{success}, "create summaryConfig with a null entry fails");

foreach my $id ($idDashV7, $idDashV6, $idDashEmpty) {
    viewerDeleteToken("/api/shareable/${id}?arkimeRegressionUser=sac-test1", $token) if ($id);
}

# --- shareable name rules ---
# names are shown to everyone an item is shared with. Real scripts are kept as
# typed; only characters that let a name hide or reorder itself are refused.
my $asciiJson = JSON->new->ascii;

my $jaName = join('', map { chr($_) } (0x30C0, 0x30C3, 0x30B7, 0x30E5, 0x30DC, 0x30FC, 0x30C9));
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", $asciiJson->encode({name => $jaName, type => "nametype", data => {}}), $token);
ok($info->{success}, "a japanese name is accepted");
my $idNameJa = $info->{id};

$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", $asciiJson->encode({name => chr(0xDC) . "bersicht", type => "nametype", data => {}}), $token);
ok($info->{success}, "a name with an umlaut is accepted");
isnt($info->{shareable}->{name}, "bersicht", "the umlaut is not silently stripped");
my $idNameDe = $info->{id};

$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", $asciiJson->encode({name => "Ops " . chr(0x2014) . " EMEA", type => "nametype", data => {}}), $token);
ok($info->{success}, "a name with an em dash is accepted");
isnt($info->{shareable}->{name}, "Ops  EMEA", "the em dash is not silently stripped");
my $idNameDash = $info->{id};

$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"  padded  ","type":"nametype","data":{}}', $token);
ok($info->{success}, "a padded name is accepted");
is($info->{shareable}->{name}, "padded", "the name is trimmed");
my $idNamePad = $info->{id};

$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", $asciiJson->encode({name => "bad" . chr(0x07) . "bell", type => "nametype", data => {}}), $token);
ok(!$info->{success}, "a name with a control character is refused");
is($info->{i18n}, "api.shareables.invalidNameChars", "control character i18n");

$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", $asciiJson->encode({name => "safe" . chr(0x202E) . "gnp.exe", type => "nametype", data => {}}), $token);
ok(!$info->{success}, "a name with a right to left override is refused");

$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", $asciiJson->encode({name => "zero" . chr(0x200B) . "width", type => "nametype", data => {}}), $token);
ok(!$info->{success}, "a name with a zero width space is refused");

$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name":"   ","type":"nametype","data":{}}', $token);
ok(!$info->{success}, "a whitespace only name is refused");
is($info->{i18n}, "api.shareables.invalidName", "whitespace only name i18n");

$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", to_json({name => "n" x 257, type => "nametype", data => {}}), $token);
ok(!$info->{success}, "an over long name is refused");
is($info->{i18n}, "api.shareables.nameTooLong", "over long name i18n");

$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", to_json({name => "n" x 256, type => "nametype", data => {}}), $token);
ok($info->{success}, "a name at the length limit is accepted");
my $idNameMax = $info->{id};

foreach my $id ($idNameJa, $idNameDe, $idNameDash, $idNamePad, $idNameMax) {
    viewerDeleteToken("/api/shareable/${id}?arkimeRegressionUser=sac-test1", $token) if ($id);
}

# An item whose stored name predates these rules must still be editable. Every
# editor resubmits the stored name on save, so echoing it back unchanged has to
# be allowed even though creating it fresh would not be. Planting the doc needs
# direct ES access, so Elasticsearch users only.
SKIP: {
    skip "planting a raw shareable needs users in Elasticsearch", 3 unless $ArkimeTest::usersElasticsearch =~ m{^https?://};

    my $oddName = "old" . chr(0x202E) . "name";
    esPost("/tests_shareables/_doc/oddname1?refresh=true", $asciiJson->encode({
        name => $oddName, type => "nametype", creator => "sac-test1",
        created => "2020-01-01T00:00:00Z", updated => "2020-01-01T00:00:00Z",
        viewRoles => [], viewUsers => [], editRoles => [], editUsers => [], data => {}
    }));

    $info = viewerPutToken("/api/shareable/oddname1?arkimeRegressionUser=sac-test1", $asciiJson->encode({name => $oddName, viewRoles => ["arkimeUser"]}), $token);
    ok($info->{success}, "resubmitting an unchanged legacy name is allowed");

    $info = viewerPutToken("/api/shareable/oddname1?arkimeRegressionUser=sac-test1", '{"viewRoles":["arkimeUser"]}', $token);
    ok($info->{success}, "changing only the sharing of a legacy name is allowed");

    $info = viewerPutToken("/api/shareable/oddname1?arkimeRegressionUser=sac-test1", $asciiJson->encode({name => "new" . chr(0x202E) . "name"}), $token);
    ok(!$info->{success}, "changing to a different bad name is still refused");

    viewerDeleteToken("/api/shareable/oddname1?arkimeRegressionUser=sac-test1", $token);
}

# clean up so the shareables-import tests below see a clean slate for these types
viewerDeleteToken("/api/shareable/${idGoodLayout1}?arkimeRegressionUser=sac-test1", $token);
viewerDeleteToken("/api/shareable/${idGoodLayout2}?arkimeRegressionUser=sac-test1", $token);
viewerDeleteToken("/api/shareable/${idGoodLayout3}?arkimeRegressionUser=sac-test1", $token);

# update shareable with number data should fail
$info = viewerPutToken("/api/shareable/${idData}?arkimeRegressionUser=sac-test1", '{"name":"good_data","data":123}', $token);
ok(!$info->{success}, "update shareable with number data fails");
is($info->{text}, "Data must be an object", "update number data error message");

# update shareable with non-string name should fail
$info = viewerPutToken("/api/shareable/${idData}?arkimeRegressionUser=sac-test1", '{"name":123}', $token);
ok(!$info->{success}, "update shareable with number name fails");
is($info->{text}, "Name must be a string", "update number name error message");

# update shareable with object name should fail
$info = viewerPutToken("/api/shareable/${idData}?arkimeRegressionUser=sac-test1", '{"name":{"bad":"object"}}', $token);
ok(!$info->{success}, "update shareable with object name fails");
is($info->{text}, "Name must be a string", "update object name error message");

# cleanup data test shareable
viewerDeleteToken("/api/shareable/${idData}?arkimeRegressionUser=sac-test1", $token);

# cleanup pagination and validation shareables
viewerDeleteToken("/api/shareable/${idPA}?arkimeRegressionUser=sac-test1", $token);
viewerDeleteToken("/api/shareable/${idPB}?arkimeRegressionUser=sac-test1", $token);
viewerDeleteToken("/api/shareable/${idPG}?arkimeRegressionUser=sac-test1", $token);
viewerDeleteToken("/api/shareable/${idDesc}?arkimeRegressionUser=sac-test1", $token);

# verify all clean
$info = viewerGet("/api/shareables?type=pagtest&arkimeRegressionUser=sac-test1");
is($info->{recordsTotal}, 0, "all pagtest shareables cleaned up");
$info = viewerGet("/api/shareables?type=test&arkimeRegressionUser=sac-test1");
is($info->{recordsTotal}, 0, "all test shareables cleaned up");

# list every type when no type is given
$info = viewerGet("/api/shareables?arkimeRegressionUser=sac-test1");
my $baseAll = $info->{recordsTotal};

$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name": "all1", "type": "alltype1", "data": {}, "viewRoles": ["arkimeUser"], "editUsers": ["sac-test2"]}', $token);
my $idAll1 = $info->{id};
ok($info->{success}, "create alltype1 shareable");
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name": "all2", "type": "alltype2", "data": {}}', $token);
my $idAll2 = $info->{id};
ok($info->{success}, "create alltype2 shareable");

$info = viewerGet("/api/shareables?arkimeRegressionUser=sac-test1");
is($info->{recordsTotal}, $baseAll + 2, "no type lists both types");

$info = viewerGet("/api/shareables?type=alltype1&arkimeRegressionUser=sac-test1");
is($info->{recordsTotal}, 1, "type still filters to one type");
eq_or_diff($info->{data}->[0]->{viewRoles}, from_json('["arkimeUser"]'), "viewRoles returned in list");
eq_or_diff($info->{data}->[0]->{editUsers}, from_json('["sac-test2"]'), "editUsers returned in list");
eq_or_diff($info->{data}->[0]->{viewUsers}, from_json('[]'), "viewUsers defaults to empty array");
eq_or_diff($info->{data}->[0]->{editRoles}, from_json('[]'), "editRoles defaults to empty array");

viewerDeleteToken("/api/shareable/${idAll1}?arkimeRegressionUser=sac-test1", $token);
viewerDeleteToken("/api/shareable/${idAll2}?arkimeRegressionUser=sac-test1", $token);
$info = viewerGet("/api/shareables?arkimeRegressionUser=sac-test1");
is($info->{recordsTotal}, $baseAll, "alltype shareables cleaned up");

# sorting and searching
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name": "zebra sort", "type": "sorttype", "description": "aaa first", "data": {}}', $token);
my $idS1 = $info->{id};
$info = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name": "apple sort", "type": "sorttype", "description": "zzz last", "data": {}}', $token);
my $idS2 = $info->{id};

$info = viewerGet("/api/shareables?type=sorttype&arkimeRegressionUser=sac-test1");
is($info->{data}->[0]->{name}, "apple sort", "default sort is name asc");

$info = viewerGet("/api/shareables?type=sorttype&desc=true&arkimeRegressionUser=sac-test1");
is($info->{data}->[0]->{name}, "zebra sort", "desc=true reverses");

$info = viewerGet("/api/shareables?type=sorttype&sort=description&arkimeRegressionUser=sac-test1");
is($info->{data}->[0]->{name}, "zebra sort", "sort by description");

$info = viewerGet("/api/shareables?type=sorttype&sort=data&arkimeRegressionUser=sac-test1");
is($info->{data}->[0]->{name}, "apple sort", "disallowed sort field falls back to name");

$info = viewerGet("/api/shareables?searchTerm=zebra&arkimeRegressionUser=sac-test1");
is($info->{recordsFiltered}, 1, "searchTerm matches name");
is($info->{data}->[0]->{name}, "zebra sort", "searchTerm returns the right item");


$info = viewerGet("/api/shareables?searchTerm=sorttype&arkimeRegressionUser=sac-test1");
is($info->{recordsFiltered}, 2, "searchTerm matches type");

$info = viewerGet("/api/shareables?searchTerm=zzz+last&arkimeRegressionUser=sac-test1");
is($info->{recordsFiltered}, 1, "searchTerm matches description");

$info = viewerGet("/api/shareables?searchTerm=nomatchhere&arkimeRegressionUser=sac-test1");
is($info->{recordsFiltered}, 0, "searchTerm with no match");
ok($info->{recordsTotal} > 0, "recordsTotal ignores searchTerm");

viewerDeleteToken("/api/shareable/${idS1}?arkimeRegressionUser=sac-test1", $token);
viewerDeleteToken("/api/shareable/${idS2}?arkimeRegressionUser=sac-test1", $token);
$info = viewerGet("/api/shareables?type=sorttype&arkimeRegressionUser=sac-test1");
is($info->{recordsTotal}, 0, "sorttype shareables cleaned up");

# db.pl only ever talks to Elasticsearch, so shareables-import cannot see users
# kept in sqlite/lmdb/redis. Skip its tests when the users store is not ES.
SKIP: {
    skip "shareables-import needs users in Elasticsearch", 26 unless $ArkimeTest::usersElasticsearch =~ m{^https?://};
    # db.pl shareables-import copies per-user spiview layouts, and is re-runnable
    # write the layout the way Arkime 6 leaves it on the user record
    esPost("/tests_users/_update/sac-test1?refresh=true", '{"doc": {"spiviewFieldConfigs": [{"name": "imported layout", "fields": "ip.src,ip.dst"}]}}');

    my $dbcmd = "../db/db.pl $ENV{INSECURE} --prefix tests $ArkimeTest::elasticsearch shareables-import spiview";
    my $out = `$dbcmd --dryrun 2>&1`;
    ok($out =~ /Would copy spiview 'imported layout' for sac-test1/, "dryrun reports the layout");
    $info = viewerGet("/api/shareables?type=spiviewLayout&arkimeRegressionUser=sac-test1");
    is($info->{recordsTotal}, 0, "dryrun copied nothing");

    $out = `$dbcmd 2>&1`;
    ok($out =~ /Copying spiview 'imported layout' for sac-test1/, "import reports the copy");
    $info = viewerGet("/api/shareables?type=spiviewLayout&arkimeRegressionUser=sac-test1");
    is($info->{recordsTotal}, 1, "layout imported as a shareable");
    is($info->{data}->[0]->{name}, "imported layout", "imported name");
    is($info->{data}->[0]->{creator}, "sac-test1", "creator is the layout owner");
    eq_or_diff($info->{data}->[0]->{data}, from_json('{"fields": "ip.src,ip.dst"}'), "imported data");
    eq_or_diff($info->{data}->[0]->{viewRoles}, from_json('[]'), "imported private, no viewRoles");

    # the original is left alone so Arkime 6 keeps working
    my $udoc = esGet("/tests_users/_doc/sac-test1");
    is(scalar(@{$udoc->{_source}->{spiviewFieldConfigs}}), 1, "original layout still on the user");
    is($udoc->{_source}->{spiviewFieldConfigs}->[0]->{name}, "imported layout", "original layout unchanged");

    # re-running does not duplicate
    $out = `$dbcmd 2>&1`;
    ok($out =~ /0 copied/, "re-run copies nothing");
    $info = viewerGet("/api/shareables?type=spiviewLayout&arkimeRegressionUser=sac-test1");
    is($info->{recordsTotal}, 1, "re-run did not duplicate");

    # names aren't unique anymore, so a shareable can collide by name with a
    # not-yet-imported legacy layout - the import must not mistake it for
    # already-imported and silently drop the legacy data. Add a second,
    # not-yet-imported legacy layout, then create a shareable that takes its
    # name first.
    esPost("/tests_users/_update/sac-test1?refresh=true", '{"doc": {"spiviewFieldConfigs": [{"name": "imported layout", "fields": "ip.src,ip.dst"}, {"name": "collision layout", "fields": "ip.src,ip.dst,ip.dst.port"}]}}');

    my $collideInfo = viewerPostToken("/api/shareable?arkimeRegressionUser=sac-test1", '{"name": "collision layout", "type": "spiviewLayout", "data": {"fields": "ip.dst:100"}}', $token);
    ok($collideInfo->{success}, "create a shareable that collides by name with the not-yet-imported legacy layout");

    $out = `$dbcmd 2>&1`;
    ok($out =~ /collided with an existing shareable of the same name/, "import warns about the name collision");
    ok($out =~ /1 copied/, "the colliding legacy layout is still imported");

    $info = viewerGet("/api/shareables?type=spiviewLayout&arkimeRegressionUser=sac-test1");
    is($info->{recordsTotal}, 3, "the original import, the new shareable, and the renamed legacy import all exist");
    my ($legacy) = grep { $_->{name} eq "collision layout (legacy)" } @{$info->{data}};
    ok($legacy, "the legacy layout was imported under a disambiguated name");
    eq_or_diff($legacy->{data}, from_json('{"fields": "ip.src,ip.dst,ip.dst.port"}'), "the legacy layout kept its original data");

    # re-running again does not duplicate the disambiguated import either
    $out = `$dbcmd 2>&1`;
    ok($out =~ /0 copied/, "collision re-run copies nothing further");
    $info = viewerGet("/api/shareables?type=spiviewLayout&arkimeRegressionUser=sac-test1");
    is($info->{recordsTotal}, 3, "collision re-run did not duplicate");

    foreach my $item (@{$info->{data}}) {
        viewerDeleteToken("/api/shareable/$item->{id}?arkimeRegressionUser=sac-test1", $token);
    }

    # the other two layout types import the same way
    esPost("/tests_users/_update/sac-test1?refresh=true", '{"doc": {"columnConfigs": [{"name": "cols layout", "columns": ["firstPacket","source.ip"], "order": [["firstPacket","desc"]]}], "infoFieldConfigs": [{"name": "info layout", "fields": ["source.ip"]}]}}');

    `../db/db.pl $ENV{INSECURE} --prefix tests $ArkimeTest::elasticsearch shareables-import all 2>&1`;

    $info = viewerGet("/api/shareables?type=sessionsTableLayout&arkimeRegressionUser=sac-test1");
    is($info->{recordsTotal}, 1, "column layout imported");
    is($info->{data}->[0]->{name}, "cols layout", "column layout name");
    eq_or_diff($info->{data}->[0]->{data}, from_json('{"columns": ["firstPacket","source.ip"], "order": [["firstPacket","desc"]]}'), "column layout keeps columns and order");

    $info = viewerGet("/api/shareables?type=sessionsInfoLayout&arkimeRegressionUser=sac-test1");
    is($info->{recordsTotal}, 1, "info field layout imported");
    eq_or_diff($info->{data}->[0]->{data}, from_json('{"fields": ["source.ip"]}'), "info field layout keeps fields");

    # and all three are re-runnable together
    my $allout = `../db/db.pl $ENV{INSECURE} --prefix tests $ArkimeTest::elasticsearch shareables-import all 2>&1`;
    ok($allout =~ /0 copied/, "import all is re-runnable");

    foreach my $t ("sessionsTableLayout", "sessionsInfoLayout") {
        $info = viewerGet("/api/shareables?type=$t&arkimeRegressionUser=sac-test1");
        foreach my $item (@{$info->{data}}) {
            viewerDeleteToken("/api/shareable/$item->{id}?arkimeRegressionUser=sac-test1", $token);
        }
    }
}

# an item has a max size, and a user a max number of each type
{
    viewerGet("/regressionTests/deleteAllShareables");
    my $limitToken = getTokenCookie('sac-limit');
    viewerPostToken("/api/user", '{"userId": "sac-limit", "userName": "sac-limit", "enabled":true, "password":"password", "roles":["arkimeUser"]}', getTokenCookie());
    my $post = sub { return viewerPostToken("/api/shareable?arkimeRegressionUser=sac-limit", $_[0], $limitToken); };
    my $big = "x" x 300000;
    is($post->(qq({"name":"big","type":"limita","data":{"x":"$big"}}))->{i18n}, "api.shareables.tooLarge", "shareable too large");
    my $created = 0;
    for (my $i = 0; $i < 100; $i++) { $created++ if ($post->(qq({"name":"many$i","type":"limita","data":{"x":1}}))->{success}); }
    is($created, 100, "can have 100 of a type");
    is($post->('{"name":"over","type":"limita","data":{"x":1}}')->{i18n}, "api.shareables.tooMany", "can't have more");
    ok($post->('{"name":"other","type":"limitb","data":{"x":1}}')->{success}, "another type has its own limit");
    viewerGet("/regressionTests/deleteAllShareables");
    viewerDeleteToken("/api/user/sac-limit", getTokenCookie());
}
