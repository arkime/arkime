use Test::More tests => 168;
use Cwd;
use URI::Escape;
use ArkimeTest;
use Data::Dumper;
use JSON;
use Test::Differences;
use strict;

my $result;

my $version = 7;

# create user without parliament role
addUser("-n testuser arkimeUserP arkimeUserP arkimeUserP --roles 'arkimeUser' ");
# create user with parliament role
addUser("-n testuser parliamentUserP parliamentUserP parliamentUserP --roles 'parliamentUser' ");
# create user with parliament admin role
addUser("-n testuser parliamentAdminP parliamentAdminP parliamentAdminP --roles 'parliamentAdmin' ");

# authenticate non parliament user
$ArkimeTest::userAgent->credentials( "$ArkimeTest::host:8008", 'Moloch', 'arkimeUserP', 'arkimeUserP' );
my $arkimeUserToken = getParliamentTokenCookie('arkimeUserP');

# Check appversion
$result = parliamentGet("/api/appversion");
is($result->{app}, "parliament", "parliament appversion app field");

# Parliament can't be framed
is($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8008/parliament/api/parliament")->header('X-Frame-Options'), 'DENY', "parliament sends X-Frame-Options");

# non parliament user can view parliament - empty
$result = parliamentGetToken("/parliament/api/parliament", $arkimeUserToken);
eq_or_diff($result, from_json('{"groups": [], "name": "parliamenttest", "settings": { "general": { "esQueryTimeout": 5, "lowDiskSpace": 4, "lowDiskSpaceES": 15, "lowDiskSpaceESType": "percentage", "lowDiskSpaceType": "percentage", "noPackets": 0, "noPacketsLength": 10, "outOfDate": 30, "removeAcknowledgedAfter": 15, "removeIssuesAfter": 60 } } }'));

# non parliament user can view issues
$result = parliamentGetToken("/parliament/api/issues", $arkimeUserToken);
ok(exists $result->{issues});

# non parliament user cannot update issues
$result = parliamentPutToken("/parliament/api/acknowledgeIssues?arkimeRegressionUser=arkimeUserP", '{}', $arkimeUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament user", "i18n": "api.parliament.notUser"}'));
$result = parliamentPutToken("/parliament/api/ignoreIssues?arkimeRegressionUser=arkimeUserP", '{}', $arkimeUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament user", "i18n": "api.parliament.notUser"}'));
$result = parliamentPutToken("/parliament/api/removeIgnoreIssues?arkimeRegressionUser=arkimeUserP", '{}', $arkimeUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament user", "i18n": "api.parliament.notUser"}'));
$result = parliamentPutToken("/parliament/api/groups/0/clusters/0/removeIssue?arkimeRegressionUser=arkimeUserP", '{}', $arkimeUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament user", "i18n": "api.parliament.notUser"}'));
$result = parliamentPutToken("/parliament/api/issues/removeAllAcknowledgedIssues?arkimeRegressionUser=arkimeUserP", '{}', $arkimeUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament user", "i18n": "api.parliament.notUser"}'));
$result = parliamentPutToken("/parliament/api/removeSelectedAcknowledgedIssues?arkimeRegressionUser=arkimeUserP", '{}', $arkimeUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament user", "i18n": "api.parliament.notUser"}'));

# non parliament user cannot access/update settings/parliament
$result = parliamentGetToken("/parliament/api/notifierTypes?arkimeRegressionUser=arkimeUserP", $arkimeUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentPutToken("/parliament/api/notifier/test?arkimeRegressionUser=arkimeUserP", '{}', $arkimeUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentPostToken("/parliament/api/notifier?arkimeRegressionUser=arkimeUserP", '{}', $arkimeUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentDeleteToken("/parliament/api/notifier/test?arkimeRegressionUser=arkimeUserP", $arkimeUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentPostToken("/parliament/api/notifier/id/test?arkimeRegressionUser=arkimeUserP", '{}', $arkimeUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentPutToken("/parliament/api/parliament/order?arkimeRegressionUser=arkimeUserP", '{}', $arkimeUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentPostToken("/parliament/api/groups?arkimeRegressionUser=arkimeUserP", '{}', $arkimeUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentDeleteToken("/parliament/api/groups/0?arkimeRegressionUser=arkimeUserP", $arkimeUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentPutToken("/parliament/api/groups/0?arkimeRegressionUser=arkimeUserP", '{}', $arkimeUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentPostToken("/parliament/api/groups/0/clusters?arkimeRegressionUser=arkimeUserP", '{}', $arkimeUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentPostToken("/parliament/api/clusters/test?arkimeRegressionUser=arkimeUserP", '{"url": "http://localhost:8123"}', $arkimeUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentDeleteToken("/parliament/api/groups/0/clusters/0?arkimeRegressionUser=arkimeUserP", $arkimeUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentPutToken("/parliament/api/groups/0/clusters/0?arkimeRegressionUser=arkimeUserP", '{}', $arkimeUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));

# authenticate parliament user
$ArkimeTest::userAgent->credentials( "$ArkimeTest::host:8008", 'Moloch', 'parliamentUserP', 'parliamentUserP' );
my $parliamentUserToken = getParliamentTokenCookie('parliamentUserP');

# parliament user can view parliament
$result = parliamentGetToken("/parliament/api/parliament?arkimeRegressionUser=parliamentUserP", $parliamentUserToken);
eq_or_diff($result, from_json('{"groups": [], "name": "parliamenttest", "settings": { "general": { "esQueryTimeout": 5, "lowDiskSpace": 4, "lowDiskSpaceES": 15, "lowDiskSpaceESType": "percentage", "lowDiskSpaceType": "percentage", "noPackets": 0, "noPacketsLength": 10, "outOfDate": 30, "removeAcknowledgedAfter": 15, "removeIssuesAfter": 60 } } }'));

# parliament user can view issues
$result = parliamentGetToken("/parliament/api/issues?arkimeRegressionUser=parliamentUserP", $parliamentUserToken);
ok(exists $result->{issues});

# parliament user can access update issues endpoints
$result = parliamentPutToken("/parliament/api/acknowledgeIssues?arkimeRegressionUser=parliamentUserP", '{}', $parliamentUserToken);
eq_or_diff($result, from_json('{"text": "Must specify the issue(s) to acknowledge.", "i18n": "api.parliament.ackMissing", "success": false}'));
$result = parliamentPutToken("/parliament/api/acknowledgeIssues?arkimeRegressionUser=parliamentUserP", to_json({issues => [map { {clusterId => "x", type => "esRed"} } 1..10001]}), $parliamentUserToken);
eq_or_diff($result, from_json(q({"text": "Can't change more than 10000 issues at once.", "i18n": "api.parliament.tooManyIssues", "i18nParams": {"max": 10000}, "success": false})));
$result = parliamentPutToken("/parliament/api/ignoreIssues?arkimeRegressionUser=parliamentUserP", '{}', $parliamentUserToken);
eq_or_diff($result, from_json('{"text": "Must specify the issue(s) to ignore.", "i18n": "api.parliament.ignoreMissing", "success": false}'));
$result = parliamentPutToken("/parliament/api/removeIgnoreIssues?arkimeRegressionUser=parliamentUserP", '{}', $parliamentUserToken);
eq_or_diff($result, from_json('{"text": "Must specify the issue(s) to unignore.", "i18n": "api.parliament.unignoreMissing", "success": false}'));
$result = parliamentPutToken("/parliament/api/groups/0/clusters/0/removeIssue?arkimeRegressionUser=parliamentUserP", '{}', $parliamentUserToken);
eq_or_diff($result, from_json('{"text": "Must specify the issue type to remove.", "i18n": "api.parliament.removeTypeMissing", "success": false}'));
$result = parliamentPutToken("/parliament/api/issues/removeAllAcknowledgedIssues?arkimeRegressionUser=parliamentUserP", '{}', $parliamentUserToken);
eq_or_diff($result, from_json('{"text": "There are no acknowledged issues to remove.", "i18n": "api.parliament.noAckIssues", "success": false}'));
$result = parliamentPutToken("/parliament/api/removeSelectedAcknowledgedIssues?arkimeRegressionUser=parliamentUserP", '{}', $parliamentUserToken);
eq_or_diff($result, from_json('{"text": "Must specify the acknowledged issue(s) to remove.", "i18n": "api.parliament.removeAckMissing", "success": false}'));

# parliament user cannot update settings/parliament
$result = parliamentPutToken("/parliament/api/settings?arkimeRegressionUser=parliamentUserP", '{}', $parliamentUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentPutToken("/parliament/api/settings/restoreDefaults?arkimeRegressionUser=parliamentUserP", '{}', $parliamentUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentGetToken("/parliament/api/notifierTypes?arkimeRegressionUser=parliamentUserP", $parliamentUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentPutToken("/parliament/api/notifier/test?arkimeRegressionUser=parliamentUserP", '{}', $parliamentUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentPostToken("/parliament/api/notifier?arkimeRegressionUser=parliamentUserP", '{}', $parliamentUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentDeleteToken("/parliament/api/notifier/test?arkimeRegressionUser=parliamentUserP", $parliamentUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentPostToken("/parliament/api/notifier/id/test?arkimeRegressionUser=parliamentUserP", '{}', $parliamentUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentPutToken("/parliament/api/parliament/order?arkimeRegressionUser=parliamentUserP", '{}', $parliamentUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentPostToken("/parliament/api/groups?arkimeRegressionUser=parliamentUserP", '{}', $parliamentUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentDeleteToken("/parliament/api/groups/0?arkimeRegressionUser=parliamentUserP", $parliamentUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentPutToken("/parliament/api/groups/0?arkimeRegressionUser=parliamentUserP", '{}', $parliamentUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentPostToken("/parliament/api/groups/0/clusters?arkimeRegressionUser=parliamentUserP", '{}', $parliamentUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentDeleteToken("/parliament/api/groups/0/clusters/0?arkimeRegressionUser=parliamentUserP", $parliamentUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));
$result = parliamentPutToken("/parliament/api/groups/0/clusters/0?arkimeRegressionUser=parliamentUserP", '{}', $parliamentUserToken);
eq_or_diff($result, from_json('{"success": false, "text": "Permission Denied: Not a Parliament admin", "i18n": "api.parliament.notAdmin"}'));

# authenticate parliament admin
$ArkimeTest::userAgent->credentials( "$ArkimeTest::host:8008", 'Moloch', 'parliamentAdminP', 'parliamentAdminP' );
my $parliamentAdminToken = getParliamentTokenCookie('parliamentAdminP');

# parliament admin can view parliament
$result = parliamentGetToken("/parliament/api/parliament?arkimeRegressionUser=parliamentAdminP", $parliamentAdminToken);
delete $result->{settings};
eq_or_diff($result, from_json('{"groups": [], "name": "parliamenttest" }'));

# parliament admin can view issues
$result = parliamentGetToken("/parliament/api/issues?arkimeRegressionUser=parliamentAdminP", $parliamentAdminToken);
ok(exists $result->{issues});

# parliament admin can access update issues endpoints
$result = parliamentPutToken("/parliament/api/acknowledgeIssues?arkimeRegressionUser=parliamentAdminP", '{}', $parliamentAdminToken);
eq_or_diff($result, from_json('{"text": "Must specify the issue(s) to acknowledge.", "i18n": "api.parliament.ackMissing", "success": false}'));
$result = parliamentPutToken("/parliament/api/ignoreIssues?arkimeRegressionUser=parliamentAdminP", '{}', $parliamentAdminToken);
eq_or_diff($result, from_json('{"text": "Must specify the issue(s) to ignore.", "i18n": "api.parliament.ignoreMissing", "success": false}'));
$result = parliamentPutToken("/parliament/api/removeIgnoreIssues?arkimeRegressionUser=parliamentAdminP", '{}', $parliamentAdminToken);
eq_or_diff($result, from_json('{"text": "Must specify the issue(s) to unignore.", "i18n": "api.parliament.unignoreMissing", "success": false}'));
$result = parliamentPutToken("/parliament/api/groups/0/clusters/0/removeIssue?arkimeRegressionUser=parliamentAdminP", '{}', $parliamentAdminToken);
eq_or_diff($result, from_json('{"text": "Must specify the issue type to remove.", "i18n": "api.parliament.removeTypeMissing", "success": false}'));
$result = parliamentPutToken("/parliament/api/issues/removeAllAcknowledgedIssues?arkimeRegressionUser=parliamentAdminP", '{}', $parliamentAdminToken);
eq_or_diff($result, from_json('{"text": "There are no acknowledged issues to remove.", "i18n": "api.parliament.noAckIssues", "success": false}'));
$result = parliamentPutToken("/parliament/api/removeSelectedAcknowledgedIssues?arkimeRegressionUser=parliamentAdminP", '{}', $parliamentAdminToken);
eq_or_diff($result, from_json('{"text": "Must specify the acknowledged issue(s) to remove.", "i18n": "api.parliament.removeAckMissing", "success": false}'));

# ignoreIssues requires -1 or a sane positive ms, anything else would be saved as an ignoreUntil the db rejects
my $badMs = from_json('{"text": "ms must be -1 or a positive number of milliseconds up to 10 years.", "i18n": "api.parliament.ignoreMs", "success": false}');
$result = parliamentPutToken("/parliament/api/ignoreIssues?arkimeRegressionUser=parliamentAdminP", '{"issues": [{"clusterId": "abc", "type": "esRed"}], "ms": "not-a-number"}', $parliamentAdminToken);
eq_or_diff($result, $badMs);
$result = parliamentPutToken("/parliament/api/ignoreIssues?arkimeRegressionUser=parliamentAdminP", '{"issues": [{"clusterId": "abc", "type": "esRed"}], "ms": 9e18}', $parliamentAdminToken);
eq_or_diff($result, $badMs, "ignore ms past 10 years is rejected");
$result = parliamentPutToken("/parliament/api/ignoreIssues?arkimeRegressionUser=parliamentAdminP", '{"issues": [{"clusterId": "abc", "type": "esRed"}], "ms": -5}', $parliamentAdminToken);
eq_or_diff($result, $badMs, "negative ignore ms other than -1 is rejected");

# parliament admin can access/update settings/parliament
$result = parliamentGetToken("/parliament/api/parliament?arkimeRegressionUser=parliamentAdminP", $parliamentAdminToken);
ok(exists $result->{settings}->{general});
ok(exists $result->{settings}->{general}->{outOfDate});
ok(exists $result->{settings}->{general}->{noPackets});
ok(exists $result->{settings}->{general}->{esQueryTimeout});
ok(exists $result->{settings}->{general}->{removeIssuesAfter});
ok(exists $result->{settings}->{general}->{removeAcknowledgedAfter});
ok(exists $result->{settings}->{general}->{lowDiskSpace});
ok(exists $result->{settings}->{general}->{lowDiskSpaceType});
ok(exists $result->{settings}->{general}->{lowDiskSpaceES});
ok(exists $result->{settings}->{general}->{lowDiskSpaceESType});

# need settings object
$result = parliamentPutToken("/parliament/api/settings?arkimeRegressionUser=parliamentAdminP", '{}', $parliamentAdminToken);
ok(!$result->{success});

# need settings object with general
$result = parliamentPutToken("/parliament/api/settings?arkimeRegressionUser=parliamentAdminP", '{"settings": {} }', $parliamentAdminToken);
ok(!$result->{success});

# can update settings
$result = parliamentPutToken("/parliament/api/settings?arkimeRegressionUser=parliamentAdminP", '{"settings": { "general": { "noPacketsLength": 100 } } }', $parliamentAdminToken);
ok($result->{success});
$result = parliamentGetToken("/parliament/api/parliament?arkimeRegressionUser=parliamentAdminP", $parliamentAdminToken);
eq_or_diff($result->{settings}->{general}->{noPacketsLength}, 100);

# unknown settings keys are ignored, not written into settings.general (mass-assignment guard)
$result = parliamentPutToken("/parliament/api/settings?arkimeRegressionUser=parliamentAdminP", '{"settings": { "general": { "noPacketsLength": 100, "evilKey": 99 } } }', $parliamentAdminToken);
ok($result->{success});
$result = parliamentGetToken("/parliament/api/parliament?arkimeRegressionUser=parliamentAdminP", $parliamentAdminToken);
eq_or_diff($result->{settings}->{general}->{noPacketsLength}, 100);
ok(!exists $result->{settings}->{general}->{evilKey});

# number settings are range checked, a negative timeout used to stop parliament
$result = parliamentPutToken("/parliament/api/settings?arkimeRegressionUser=parliamentAdminP", '{"settings": { "general": { "esQueryTimeout": -1 } } }', $parliamentAdminToken);
eq_or_diff($result, from_json('{"success": false, "text": "esQueryTimeout must be a number from 1 to 60.", "i18n": "api.parliament.fieldNumberRange", "i18nParams": {"field": "esQueryTimeout", "min": 1, "max": 60}}'));
$result = parliamentPutToken("/parliament/api/settings?arkimeRegressionUser=parliamentAdminP", '{"settings": { "general": { "noPacketsLength": {"toString": 1, "valueOf": 1} } } }', $parliamentAdminToken);
ok(!$result->{success});
$result = parliamentGetToken("/parliament/api/parliament?arkimeRegressionUser=parliamentAdminP", $parliamentAdminToken);
eq_or_diff($result->{settings}->{general}->{esQueryTimeout}, 5);

# notifier types have been initiated
$result = parliamentGetToken("/parliament/api/notifierTypes?arkimeRegressionUser=parliamentAdminP", $parliamentAdminToken);
ok(exists $result->{slack});
ok(exists $result->{email});
ok(exists $result->{twilio});

# can create notifier
$result = parliamentPostToken("/parliament/api/notifier?arkimeRegressionUser=parliamentAdminP", '{"name":"Slack","type":"slack","fields":[{"name":"slackWebhookUrl","required":true,"type":"secret","description":"Incoming Webhooks are a simple way to post messages from external sources into Slack.","value":"https://hooks.slack.com/services/asdf"}],"alerts":{"esRed":true,"esDown":true,"esDropped":true,"outOfDate":true,"noPackets":true}}', $parliamentAdminToken);
ok($result->{success});
eq_or_diff($result->{notifier}->{name}, "Slack");
my $id = $result->{notifier}->{id};

# can update notifier
$result = parliamentPutToken("/parliament/api/notifier/$id?arkimeRegressionUser=parliamentAdminP", '{"name":"Slack","type":"slack","fields":[{"name":"slackWebhookUrl","required":true,"type":"secret","description":"Incoming Webhooks are a simple way to post messages from external sources into Slack.","value":"https://hooks.slack.com/services/asdfasdf"}],"alerts":{"esRed":true,"esDown":true,"esDropped":true,"outOfDate":true,"noPackets":true}}', $parliamentAdminToken);
ok($result->{success});
eq_or_diff($result->{notifier}->{fields}->[0]->{value}, "https://hooks.slack.com/services/asdfasdf");

# can issue notification
$result = parliamentPostToken("/parliament/api/notifier/$id/test?arkimeRegressionUser=parliamentAdminP", '{}', $parliamentAdminToken);
eq_or_diff($result, from_json('{"text": "Successfully issued alert using the Slack notifier.", "i18n": "settings.notifiers.successTest", "success": true}'));

# can delete notifier
$result = parliamentDeleteToken("/parliament/api/notifier/$id?arkimeRegressionUser=parliamentAdminP", $parliamentAdminToken);
eq_or_diff($result, from_json('{"text": "Deleted notifier successfully", "i18n": "settings.notifiers.successDelete", "success": true}'));

# Create group no title
$result = parliamentPostToken("/parliament/api/groups?arkimeRegressionUser=parliamentAdminP", '{}', $parliamentAdminToken);
eq_or_diff($result, from_json('{"success":false,"text":"A group must have a title", "i18n": "api.parliament.groupNeedsTitle"}'));

# Bad title
$result = parliamentPostToken("/parliament/api/groups?arkimeRegressionUser=parliamentAdminP", '{"title": 1}', $parliamentAdminToken);
eq_or_diff($result, from_json('{"success":false,"text":"A group must have a title", "i18n": "api.parliament.groupNeedsTitle"}'));

# A title with invalid unicode would break alert links
$result = parliamentPostToken("/parliament/api/groups?arkimeRegressionUser=parliamentAdminP", '{"title": "bad\\ud800"}', $parliamentAdminToken);
eq_or_diff($result, from_json('{"success":false,"text":"A group title can\'t have invalid unicode.", "i18n": "api.parliament.groupTitleUnicode"}'));

# Bad description
$result = parliamentPostToken("/parliament/api/groups?arkimeRegressionUser=parliamentAdminP", '{"title": "title", "description": 1}', $parliamentAdminToken);
eq_or_diff($result, from_json('{"success":false,"text":"A group must have a string description.", "i18n": "api.parliament.groupDescriptionString"}'));

# Create group
$result = parliamentPostToken("/parliament/api/groups?arkimeRegressionUser=parliamentAdminP", '{"title": "the title"}', $parliamentAdminToken);
my $firstGroupId = $result->{group}->{id};
eq_or_diff($result, from_json(qq({"success":true,"text":"Successfully added new group.", "i18n": "api.parliament.groupAdded", "group": {"clusters": [], "id": "$firstGroupId", "title": "the title"}})));

# Create second group
$result = parliamentPostToken("/parliament/api/groups?arkimeRegressionUser=parliamentAdminP", '{"title": "the second title", "description": "description for 2"}', $parliamentAdminToken);
my $secondGroupId = $result->{group}->{id};
eq_or_diff($result, from_json(qq({"success":true,"text":"Successfully added new group.", "i18n": "api.parliament.groupAdded", "group": {"clusters": [], "title": "the second title", "id" : "$secondGroupId", "description": "description for 2"}})));

# Get parliament
$result = parliamentGetToken("/parliament/api/parliament?arkimeRegressionUser=parliamentAdminP", $parliamentAdminToken);
delete $result->{settings};
eq_or_diff($result, from_json(qq({"groups": [{"clusters": [], "id": "$firstGroupId", "title": "the title"}, {"clusters": [], "description": "description for 2", "id": "$secondGroupId", "title": "the second title"}], "name": "parliamenttest"})));

# Update second group bad title
$result = parliamentPutToken("/parliament/api/groups/$secondGroupId?arkimeRegressionUser=parliamentAdminP", '{"title": 1, "description": "UP description for 2"}', $parliamentAdminToken);
eq_or_diff($result, from_json('{"success":false,"text":"A group must have a title.", "i18n": "api.parliament.groupNeedsTitle"}'));

# Update second group bad description
$result = parliamentPutToken("/parliament/api/groups/$secondGroupId?arkimeRegressionUser=parliamentAdminP", '{"title": "UP the second title", "description": 1}', $parliamentAdminToken);
eq_or_diff($result, from_json('{"success":false,"text":"A group must have a string description.", "i18n": "api.parliament.groupDescriptionString"}'));

# Update second group
$result = parliamentPutToken("/parliament/api/groups/$secondGroupId?arkimeRegressionUser=parliamentAdminP", '{"title": "UP the second title", "description": "UP description for 2"}', $parliamentAdminToken);
eq_or_diff($result, from_json('{"success":true,"text":"Successfully updated the group.", "i18n": "api.parliament.groupUpdated"}'));

# Restore defaults
$result = parliamentPutToken("/parliament/api/settings/restoreDefaults?arkimeRegressionUser=parliamentAdminP", '{}', $parliamentAdminToken);
delete $result->{settings};
eq_or_diff($result, from_json('{"success":true, "text":"Successfully restored default settings.", "i18n": "api.parliament.settingsRestored"}'));

# Get parliament
$result = parliamentGetToken("/parliament/api/parliament?arkimeRegressionUser=parliamentAdminP", $parliamentAdminToken);
delete $result->{settings};
eq_or_diff($result, from_json('{"groups": [{"clusters": [], "id": "' . $firstGroupId . '", "title": "the title"}, {"clusters": [], "description": "UP description for 2", "id":  "' . $secondGroupId . '", "title": "UP the second title"}], "name": "parliamenttest"}'));

# Delete second group
$result = parliamentDeleteToken("/parliament/api/groups/$secondGroupId?arkimeRegressionUser=parliamentAdminP", $parliamentAdminToken);
eq_or_diff($result, from_json('{"success":true,"text":"Successfully removed group.", "i18n": "api.parliament.groupRemoved"}'));

# Get parliament after delete
$result = parliamentGetToken("/parliament/api/parliament?arkimeRegressionUser=parliamentAdminP", $parliamentAdminToken);
delete $result->{settings};
eq_or_diff($result, from_json('{"groups": [{"clusters": [], "id": "' . $firstGroupId . '", "title": "the title"}], "name": "parliamenttest"}'));

# Add cluster requires url
$result = parliamentPostToken("/parliament/api/groups/$firstGroupId/clusters?arkimeRegressionUser=parliamentAdminP", '{"title": "cluster 1"}', $parliamentAdminToken);
eq_or_diff($result, from_json('{"success":false,"text":"A cluster must have a url that starts with http or / (and not //).", "i18n": "api.parliament.clusterUrl"}'));

# Add cluster url must start with http or /
$result = parliamentPostToken("/parliament/api/groups/$firstGroupId/clusters?arkimeRegressionUser=parliamentAdminP", '{"title": "cluster 1", "url": "super/fancy/url"}', $parliamentAdminToken);
eq_or_diff($result, from_json('{"success":false,"text":"A cluster must have a url that starts with http or / (and not //).", "i18n": "api.parliament.clusterUrl"}'));

# Add cluster url must start with http or / - ftp
$result = parliamentPostToken("/parliament/api/groups/$firstGroupId/clusters?arkimeRegressionUser=parliamentAdminP", '{"title": "cluster 1", "url": "ftp://example.com"}', $parliamentAdminToken);
eq_or_diff($result, from_json('{"success":false,"text":"A cluster must have a url that starts with http or / (and not //).", "i18n": "api.parliament.clusterUrl"}'));

# Add cluster url must not be protocol-relative (// would render as an off-site link)
$result = parliamentPostToken("/parliament/api/groups/$firstGroupId/clusters?arkimeRegressionUser=parliamentAdminP", '{"title": "cluster 1", "url": "//evil.com"}', $parliamentAdminToken);
eq_or_diff($result, from_json('{"success":false,"text":"A cluster must have a url that starts with http or / (and not //).", "i18n": "api.parliament.clusterUrl"}'));

# Add cluster with valid http url
$result = parliamentPostToken("/parliament/api/groups/$firstGroupId/clusters?arkimeRegressionUser=parliamentAdminP", '{"title": "cluster 1", "url": "http://super/fancy/url"}', $parliamentAdminToken);
my $firstClusterId = $result->{cluster}->{id};
ok ($result->{success});

# Update cluster url must start with http or /
$result = parliamentPutToken("/parliament/api/groups/$firstGroupId/clusters/$firstClusterId?arkimeRegressionUser=parliamentAdminP", '{"title": "cluster 1a", "url": "gopher://evil"}', $parliamentAdminToken);
eq_or_diff($result, from_json('{"success":false,"text":"A cluster must have a url that starts with http or / (and not //).", "i18n": "api.parliament.clusterUrl"}'));

# Update cluster localUrl must start with http or /
$result = parliamentPutToken("/parliament/api/groups/$firstGroupId/clusters/$firstClusterId?arkimeRegressionUser=parliamentAdminP", '{"title": "cluster 1a", "url": "http://localhost:8123", "localUrl": "file:///etc/passwd"}', $parliamentAdminToken);
eq_or_diff($result, from_json('{"success":false,"text":"A cluster localUrl must start with http or / (and not //).", "i18n": "api.parliament.clusterLocalUrl"}'));

# Update cluster localUrl must not be protocol-relative
$result = parliamentPutToken("/parliament/api/groups/$firstGroupId/clusters/$firstClusterId?arkimeRegressionUser=parliamentAdminP", '{"title": "cluster 1a", "url": "http://localhost:8123", "localUrl": "//evil.com"}', $parliamentAdminToken);
eq_or_diff($result, from_json('{"success":false,"text":"A cluster localUrl must start with http or / (and not //).", "i18n": "api.parliament.clusterLocalUrl"}'));

# Update cluster with valid url
$result = parliamentPutToken("/parliament/api/groups/$firstGroupId/clusters/$firstClusterId?arkimeRegressionUser=parliamentAdminP", '{"title": "cluster 1a", "url": "http://localhost:8123", "localUrl": "http://localhost:8123"}', $parliamentAdminToken);
ok ($result->{success});

# localUrl is only returned to parliamentAdmins
sub firstCluster {
    my ($parliament) = @_;
    my ($group) = grep { $_->{id} eq $firstGroupId } @{$parliament->{groups}};
    return $group->{clusters}->[0];
}
$result = parliamentGetToken("/parliament/api/parliament?arkimeRegressionUser=parliamentAdminP", $parliamentAdminToken);
is (firstCluster($result)->{localUrl}, "http://localhost:8123", "admin sees localUrl");
$result = parliamentGetToken("/parliament/api/parliament?arkimeRegressionUser=arkimeUserP", $arkimeUserToken);
ok (!exists firstCluster($result)->{localUrl}, "non admin doesn't see localUrl");
is (firstCluster($result)->{url}, "http://localhost:8123", "non admin sees url");

# Test a cluster's urls
sub testCluster {
    my ($cluster) = @_;
    return parliamentPostToken("/parliament/api/clusters/test?arkimeRegressionUser=parliamentAdminP", to_json($cluster), $parliamentAdminToken);
}
$result = parliamentPost("/parliament/api/clusters/test?arkimeRegressionUser=parliamentAdminP", '{"url": "http://localhost:8123"}');
ok (!$result->{success}, "testing a cluster needs a token");
is (testCluster({})->{i18n}, "api.parliament.clusterUrl", "test needs a url");
is (testCluster({url => "//evil.com"})->{i18n}, "api.parliament.clusterUrl", "test url can't be protocol-relative");
is (testCluster({url => "http://localhost:8123", localUrl => "file:///etc/passwd"})->{i18n}, "api.parliament.clusterLocalUrl", "test localUrl must be http");
is (testCluster({url => "http://localhost:8123", localUrl => ["http://localhost:8123"]})->{i18n}, "api.parliament.clusterLocalUrlString", "test localUrl must be a string");
is (testCluster({url => "/arkime"})->{i18n}, "api.parliament.clusterTestRelative", "a relative url can't be polled");
$result = testCluster({url => "http://localhost:8123"});
ok ($result->{success}, "test polls the url without a localUrl");
is ($result->{i18n}, "api.parliament.clusterTestOk");
ok ($result->{i18nParams}->{status}, "test has the db status");
ok (testCluster({url => "http://localhost:8123", localUrl => ""})->{success}, "test polls the url with an empty localUrl");
ok (testCluster({url => "/arkime", localUrl => "http://localhost:8123"})->{success}, "test polls the localUrl");
$result = testCluster({url => "http://localhost:8123", localUrl => "http://127.0.0.1:1"});
ok (!$result->{success}, "test fails when the localUrl does, even if the url works");
is ($result->{i18n}, "api.parliament.clusterTestFailed");
like ($result->{i18nParams}->{error}, qr/ECONNREFUSED/, "test says why it failed");

# An empty localUrl polls the url
$result = parliamentPutToken("/parliament/api/groups/$firstGroupId/clusters/$firstClusterId?arkimeRegressionUser=parliamentAdminP", '{"title": "cluster 1a", "url": "http://localhost:8123", "localUrl": ""}', $parliamentAdminToken);
ok ($result->{success}, "localUrl can be empty");

# Stats
parliamentGet("/regressionTests/updateParliament");
$result = parliamentGetToken("/parliament/api/parliament/stats", $parliamentAdminToken);
my @k = keys %{$result->{results}};
is (scalar @k, 1);
my $result = $result->{results}->{$k[0]};
is ($result->{title}, "cluster 1a");
is ($result->{id}, $k[0]);
ok (exists $result->{deltaBPS}, "polled the url with an empty localUrl");
ok (!exists $result->{url} && !exists $result->{localUrl} && !exists $result->{type}, "stats has no cluster urls or type");
SKIP: {
    skip "no OpenSearch/Elasticsearch data nodes", 1 if $ArkimeTest::noEs;
ok (exists $result->{dataNodes});
}

# Delete cluster
$result = parliamentDeleteToken("/parliament/api/groups/$firstGroupId/clusters/$firstClusterId?arkimeRegressionUser=parliamentAdminP", $parliamentAdminToken);
ok ($result->{success});

# Delete first group
$result = parliamentDeleteToken("/parliament/api/groups/$firstGroupId?arkimeRegressionUser=parliamentAdminP", $parliamentAdminToken);
eq_or_diff($result, from_json('{"text": "Successfully removed group.", "i18n": "api.parliament.groupRemoved", "success": true}'));

# ---- /api/issues query param type confusion guards ----
# seed persistent issues with two unreachable clusters so the filter/sort
# code paths actually run over real issues
$result = parliamentPostToken("/parliament/api/groups?arkimeRegressionUser=parliamentAdminP", '{"title": "issuetest"}', $parliamentAdminToken);
my $issueGroupId = $result->{group}->{id};
ok($result->{success});

$result = parliamentPostToken("/parliament/api/groups/$issueGroupId/clusters?arkimeRegressionUser=parliamentAdminP", '{"title": "down1", "url": "http://127.0.0.1:1"}', $parliamentAdminToken);
ok($result->{success});
my $down1Id = $result->{cluster}->{id};
$result = parliamentPostToken("/parliament/api/groups/$issueGroupId/clusters?arkimeRegressionUser=parliamentAdminP", '{"title": "down2", "url": "http://127.0.0.1:1"}', $parliamentAdminToken);
ok($result->{success});

# two update cycles so the issues are no longer provisional and show up in /api/issues
parliamentGet("/regressionTests/updateParliament");
parliamentGet("/regressionTests/updateParliament");

# sanity: there are issues to filter/sort over
$result = parliamentGetToken("/parliament/api/issues?arkimeRegressionUser=parliamentAdminP", $parliamentAdminToken);
ok(scalar @{$result->{issues}} >= 2);

# the poll saves its issues to the db once per cycle (saved async, so allow a moment)
my $issuesSaved = [];
for (my $i = 0; $i < 10; $i++) {
    my $data = parliamentGet("/regressionTests/savedIssues");
    $issuesSaved = $data if ref $data eq 'ARRAY';
    last if grep { ($_->{clusterId} // '') eq $down1Id } @$issuesSaved;
    sleep(1);
}
ok((grep { ($_->{clusterId} // '') eq $down1Id && $_->{type} eq 'esDown' } @$issuesSaved), "poll issues are saved to the db");
my ($savedDown) = grep { ($_->{clusterId} // '') eq $down1Id && $_->{type} eq 'esDown' } @$issuesSaved;
ok(!(grep { exists $savedDown->{$_} } qw(text title severity message)), "saved issues leave out the display strings");
ok(defined $savedDown->{value}, "saved issues keep the value");

# reloading from the db rebuilds the display strings
parliamentGet("/regressionTests/loadIssues");
$result = parliamentGetToken("/parliament/api/issues?arkimeRegressionUser=parliamentAdminP", $parliamentAdminToken);
my ($reloadedDown) = grep { ($_->{clusterId} // '') eq $down1Id && $_->{type} eq 'esDown' } @{$result->{issues}};
is($reloadedDown->{title}, "ES Down", "reloaded issue has its title");
is($reloadedDown->{severity}, "red", "reloaded issue has its severity");
is($reloadedDown->{message}, "ES is down: $savedDown->{value}", "reloaded issue message is rebuilt");

# a doc saved with the display strings is rewritten without them after a reload
esPost("/tests_parliament_issues/_update_by_query?refresh=true", '{"script": {"source": "ctx._source.title = \'old\'; ctx._source.message = \'old\'"}}');
parliamentGet("/regressionTests/loadIssues");
parliamentGet("/regressionTests/updateParliament");
for (my $i = 0; $i < 10; $i++) {
    $issuesSaved = parliamentGet("/regressionTests/savedIssues");
    last if ref $issuesSaved eq 'ARRAY' && scalar @$issuesSaved && !grep { exists $_->{title} || exists $_->{message} } @$issuesSaved;
    sleep(1);
}
ok(scalar @$issuesSaved && !(grep { exists $_->{title} || exists $_->{message} } @$issuesSaved), "old display strings are removed from saved issues");
$result = parliamentGetToken("/parliament/api/issues?arkimeRegressionUser=parliamentAdminP", $parliamentAdminToken);
($reloadedDown) = grep { ($_->{clusterId} // '') eq $down1Id && $_->{type} eq 'esDown' } @{$result->{issues}};
is($reloadedDown->{title}, "ES Down", "an old saved title isn't used");

# a cluster sending huge names and number strings still has its issues saved, with bounded values
$result = parliamentPostToken("/parliament/api/groups/$issueGroupId/clusters?arkimeRegressionUser=parliamentAdminP", '{"title": "hostile", "url": "http://127.0.0.1:8123/regressionTests/hostileCluster"}', $parliamentAdminToken);
ok($result->{success}, "hostile cluster created");
my $hostileId = $result->{cluster}->{id};
parliamentGet("/regressionTests/updateParliament");
parliamentGet("/regressionTests/updateParliament");
my @hostileIssues;
for (my $i = 0; $i < 10; $i++) {
    my $data = parliamentGet("/regressionTests/savedIssues");
    @hostileIssues = grep { ($_->{clusterId} // '') eq $hostileId } @$data if ref $data eq 'ARRAY';
    last if grep { $_->{type} eq 'lowDiskSpaceES' } @hostileIssues;
    sleep(1);
}
my ($lowDisk) = grep { $_->{type} eq 'lowDiskSpace' } @hostileIssues;
my ($lowDiskES) = grep { $_->{type} eq 'lowDiskSpaceES' } @hostileIssues;
ok($lowDisk && $lowDiskES, "hostile cluster issues are saved");
is(length($lowDisk->{node} // ''), 256, "remote node name is capped");
is($lowDisk->{value}, 0, "remote number string is stored as a number");
is(length($lowDiskES->{node} // ''), 256, "remote es node name is capped");

# filter passed as an array is ignored instead of throwing (500) on .toLowerCase()
$result = parliamentGetToken("/parliament/api/issues?filter=a&filter=b&arkimeRegressionUser=parliamentAdminP", $parliamentAdminToken);
ok(exists $result->{issues});

# sort with an inherited prototype key is ignored instead of throwing (500) in the comparator
# (toString instead of constructor, which auth's ppChecker middleware already rejects with a 403)
$result = parliamentGetToken("/parliament/api/issues?sort=toString&order=asc&arkimeRegressionUser=parliamentAdminP", $parliamentAdminToken);
ok(exists $result->{issues});

# clean up the issue test group
$result = parliamentDeleteToken("/parliament/api/groups/$issueGroupId?arkimeRegressionUser=parliamentAdminP", $parliamentAdminToken);
ok($result->{success});

# delete the added users
viewerGet("/regressionTests/deleteAllUsers");

# delete the parliament?
esDelete("/tests_parliament/_doc/parliamenttest");

# commaString used to be a lookahead regex that was quadratic on long digit
# strings, so a polled cluster could hang parliament with a huge stat value.
# Check every copy formats like the old regex and stays fast.

my $runner = "/tmp/arkime-comma-string-$$.mjs";
END { unlink $runner if $runner; }

open(my $rf, '>', $runner) or die "can't write $runner";
print $rf <<'JS';
import path from 'path';
import { createRequire } from 'module';
import { pathToFileURL } from 'url';

const root = path.resolve(process.argv[2]);
const require = createRequire(import.meta.url);
const impls = {
  arkimeUtil: require(path.join(root, 'common/arkimeUtil')).commaString,
  vueFilters: (await import(pathToFileURL(path.join(root, 'common/vueapp/vueFilters.js')))).commaString
};

function oldCommaString (input) {
  if (isNaN(input)) { return 0; }
  const parts = input.toString().split('.');
  parts[0] = parts[0].replace(/\B(?=(\d{3})+(?!\d))/g, ',');
  return parts.join('.');
}

const cases = [0, 1, 12, 123, 1234, 12345, 123456, 1234567, -1234567, 1234.5, '1234567.891', '0.00', 'abc', 1e21];
for (let i = 0; i < 1000; i++) {
  cases.push(Math.floor(Math.random() * 10 ** (1 + i % 15)) * (i % 2 ? -1 : 1));
}
const expected = cases.map(oldCommaString);

const big = '9'.repeat(1000000);
const out = {};
for (const [name, fn] of Object.entries(impls)) {
  const got = cases.map(fn);
  const mismatch = got.findIndex((v, i) => v !== expected[i]);
  const start = Date.now();
  const res = fn(big);
  out[name] = {
    mismatch: mismatch === -1 ? null : { input: cases[mismatch], got: got[mismatch], expected: expected[mismatch] },
    bigMs: Date.now() - start,
    bigOk: res.length === 1333333 && /^9(,999)+$/.test(res),
    nullOk: fn(null) === 0
  };
}
console.log('RESULT ' + JSON.stringify(out));
JS
close($rf);

my $output = `node $runner .. 2>&1`;
is($? >> 8, 0, "runner exits cleanly") or diag($output);
my ($json) = $output =~ /^RESULT (.*)$/m;
my $commaResult = from_json($json // '{}');

foreach my $name (qw(arkimeUtil vueFilters)) {
    my $r = $commaResult->{$name};
    ok(defined $r, "$name loaded");
    is($r->{mismatch}, undef, "$name matches old regex output") or diag(to_json($r->{mismatch}));
    ok($r->{bigOk}, "$name formats a 1M digit string");
    cmp_ok($r->{bigMs}, '<', 1000, "$name handles a 1M digit string in linear time");
    ok($r->{nullOk}, "$name returns 0 for null instead of throwing");
}

ok($output !~ /Error/, "no errors") or diag($output);
is(scalar(keys %$commaResult), 2, "all implementations tested");
