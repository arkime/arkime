use Test::More tests => 154;
use Cwd;
use IO::Socket::INET;
use IO::Select;
use URI::Escape;
use ArkimeTest;
use JSON;
use Test::Differences;
use Data::Dumper;
use strict;

my $token = getTokenCookie();
my $notAdminToken = getTokenCookie('sac-notadmin');

viewerGet("/regressionTests/deleteAllNotifiers");

# add users for sharing tests
  viewerPostToken("/api/user", '{"userId": "sac-notadmin", "userName": "notadmin", "enabled":true, "password":"password", "packetSearch":true, "roles":["arkimeUser"]}', $token);
  viewerPostToken("/api/user", '{"userId": "sac-user2", "userName": "user2", "enabled":true, "password":"password", "roles":["arkimeUser"]}', $token);

# notifier types
  my $notifierTypes = viewerGetToken("/api/notifiertypes", $token);
  ok(exists $notifierTypes->{email}, "email notifier exists");
  ok(exists $notifierTypes->{pushover}, "pushover notifier exists");
  ok(exists $notifierTypes->{slack}, "slack notifier exists");
  ok(exists $notifierTypes->{snmp}, "snmp notifier exists");
  is($notifierTypes->{pushover}->{i18n}->{de}->{messages}->{priorityRange}, "priority muss -2, -1, 0, 1 oder 2 sein", "notifier types carry their translated check messages");
  ok(exists $notifierTypes->{syslog}, "syslog notifier exists");
  ok(exists $notifierTypes->{teams}, "teams notifier exists");
  ok(exists $notifierTypes->{twilio}, "twilio notifier exists");

# empty notifiers
  my $notifiers = viewerGetToken("/api/notifiers", $token);
  is (@{$notifiers}, 0, "Empty notifiers");

# create notifier required items
  my $json = viewerPostToken("/api/notifier", '{}', $token);
  is($json->{text}, "Missing a notifier name", "notifier name required");
  is($json->{i18n}, "api.notifiers.nameMissing", "notifier name required key");
  $json = viewerPostToken("/api/notifier", '{"name":"test1"}', $token);
  is($json->{text}, "Missing notifier type", "notifier type required");
  $json = viewerPostToken("/api/notifier", '{"name":"test1","type":"slack"}', $token);
  is($json->{text}, "Missing notifier fields", "notifier fields required");
  $json = viewerPostToken("/api/notifier", '{"name":"test1","type":"slack","fields":"badfields"}', $token);
  is($json->{text}, "Notifier fields must be an array", "notifier fields must be an array");
  $json = viewerPostToken("/api/notifier", '{"name":"<>","type":"slack","fields":[]}', $token);
  is($json->{text}, "Notifier name is empty");
  $json = viewerPostToken("/api/notifier", '{"name":"test1","type":"foo", "fields": ["foo"]}', $token);
  is($json->{text}, "Unknown notifier type");

# create notifier requires token and admin access
  $json = viewerPost("/api/notifier", '{}');
  is($json->{text}, "Missing token", "create notifier requires token");
  $json = viewerPostToken("/api/notifier?arkimeRegressionUser=sac-notadmin", '{}', $notAdminToken);
  is($json->{text}, "You do not have permission to access this resource", "create notifier requires admin");

# create notifier needs valid notifier type
  $json = viewerPostToken("/api/notifier", '{"name":"test1","type":"unknown","fields":[]}', $token);
  is($json->{text}, "Unknown notifier type", "invalid notifier type");

# create notifier requires required fields
  $json = viewerPostToken("/api/notifier", '{"name":"test1","type":"slack","fields":[]}', $token);
  is($json->{text}, "Missing a value for slackWebhookUrl", "missing required field caught");
  eq_or_diff($json, from_json('{"success": false, "text": "Missing a value for slackWebhookUrl", "i18n": "api.notifiers.fieldValueMissing", "i18nParams": {"field": "slackWebhookUrl"}}'), "missing required field key and params");
  $json = viewerPostToken("/api/notifier", '{"name":"test1","type":"slack","fields":[{"name":"slackWebhookUrl","value":""}]}', $token);
  is($json->{text}, "Missing a value for slackWebhookUrl", "empty required field caught");

# create notifier needs valid alerts
  $json = viewerPostToken("/api/notifier", '{"name":"test1","type":"slack","alerts":"badstring","fields":[{"name":"slackWebhookUrl","value":"test1url"}]}', $token);
  is($json->{text}, "Alerts must be an object", "Bad alerts type");
  $json = viewerPostToken("/api/notifier", '{"name":"test1","type":"slack","alerts":{"esDown":"badstring"},"fields":[{"name":"slackWebhookUrl","value":"test1url"}]}', $token);
  is($json->{text}, "Alert must be true or false", "Bad alerts type");

# create notifier needs valid on state
  $json = viewerPostToken("/api/notifier", '{"name":"test1","type":"slack","on":"badstring","fields":[{"name":"slackWebhookUrl","value":"test1url"}]}', $token);
  is($json->{text}, "Notifier on state must be true or false", "Bad on type");

# create notifier
  $json = viewerPostToken("/api/notifier", '{"name":"test1","type":"slack","fields":[{"name":"slackWebhookUrl","value":"test1url"}]}', $token);
  ok($json->{success}, "notifier create success");
  my $id1 = $json->{notifier}->{id};

# create notifier sanitizes notifier name
  $json = viewerPostToken("/api/notifier", '{"name":"test2`~!@#$%^&*+[]{}(),.<>?","type":"slack","fields":[{"name":"slackWebhookUrl","value":"test1url"}]}', $token);
  is($json->{notifier}->{name}, "test2", "notifier name sanitization");
  my $id2 = $json->{notifier}->{id};

# created/user fields should be set when creating a notifier
  is($json->{notifier}->{user}, "anonymous", "user field set");
  ok(exists $json->{notifier}->{created}, "created field was set");

# mass assignment - extra fields should not be stored
  $json = viewerPostToken("/api/notifier", '{"name":"testevil","type":"slack","fields":[{"name":"slackWebhookUrl","value":"evilurl"}],"evil":"injected"}', $token);
  ok($json->{success}, "notifier with extra field creates ok");
  my $evilId = $json->{notifier}->{id};
  ok(!exists $json->{notifier}->{evil}, "extra field not in create response");
  $notifiers = viewerGetToken("/api/notifiers", $token);
  my ($evilNotifier) = grep { $_->{id} eq $evilId } @{$notifiers};
  ok(!exists $evilNotifier->{evil}, "extra field not stored in notifier");
  viewerDeleteToken("/api/notifier/$evilId", $token);

# fields must each be an object with a name and a string/boolean value, anything else crashes senders
  $json = viewerPostToken("/api/notifier", '{"name":"testbad","type":"slack","fields":[null]}', $token);
  is($json->{text}, "Notifier fields must each have a name", "null field rejected");
  $json = viewerPostToken("/api/notifier", '{"name":"testbad","type":"slack","fields":[{"name":"slackWebhookUrl","value":1}]}', $token);
  is($json->{text}, "Notifier field slackWebhookUrl must be a string or true/false", "non-string field value rejected");
  is($json->{i18n}, "api.notifiers.fieldValueType", "non-string field value key");

# type is stored lowercase so parliament can look it up
  $json = viewerPostToken("/api/notifier", '{"name":"testcase","type":"SLACK","fields":[{"name":"slackWebhookUrl","value":"testcaseurl"}]}', $token);
  is($json->{notifier}->{type}, "slack", "mixed case type stored lowercase");
  viewerDeleteToken("/api/notifier/$json->{notifier}->{id}", $token);

# teams notifier
  $json = viewerPostToken("/api/notifier", '{"name":"teams1","type":"teams","fields":[]}', $token);
  is($json->{text}, "Missing a value for teamsWebhookUrl", "teams required field caught");
  $json = viewerPostToken("/api/notifier", '{"name":"teams1","type":"teams","fields":[{"name":"teamsWebhookUrl","value":"https://example.com/webhook"}]}', $token);
  ok($json->{success}, "teams notifier create success");
  my $teamsId = $json->{notifier}->{id};
  $json = viewerDeleteToken("/api/notifier/$teamsId", $token);
  ok($json->{success}, "teams notifier delete success");

# pushover notifier
  my $pushoverFields = '{"name":"appToken","value":"azGDORePK8gMaC0QOYAMyEEuzJnyUi"},{"name":"userKey","value":"uQiRzpo4DXghDmr9QzzfQu27cmVRsG"}';
  $json = viewerPostToken("/api/notifier", '{"name":"pushover1","type":"pushover","fields":[{"name":"userKey","value":"uQiRzpo4DXghDmr9QzzfQu27cmVRsG"}]}', $token);
  is($json->{text}, "Missing a value for appToken", "pushover required field caught");
  $json = viewerPostToken("/api/notifier", "{\"name\":\"pushover1\",\"type\":\"pushover\",\"fields\":[$pushoverFields,{\"name\":\"priority\",\"value\":\"3\"}]}", $token);
  is($json->{text}, "Priority must be -2, -1, 0, 1, or 2", "pushover bad priority caught");
  $json = viewerPostToken("/api/notifier", "{\"name\":\"pushover1\",\"type\":\"pushover\",\"fields\":[$pushoverFields,{\"name\":\"priority\",\"value\":\"2\"},{\"name\":\"retry\",\"value\":\"10\"}]}", $token);
  is($json->{text}, "Retry must be a number of seconds, at least 30", "pushover short emergency retry caught");
  $json = viewerPostToken("/api/notifier", "{\"name\":\"pushover1\",\"type\":\"pushover\",\"fields\":[$pushoverFields,{\"name\":\"priority\",\"value\":\"2\"},{\"name\":\"expire\",\"value\":\"3600\"}]}", $token);
  is($json->{text}, "Pushover stops an emergency alert after 50 repeats, so expire can be at most 50 times retry (3000)", "pushover emergency expire past 50 repeats caught");
  eq_or_diff($json, from_json('{"success": false, "text": "Pushover stops an emergency alert after 50 repeats, so expire can be at most 50 times retry (3000)", "notifierI18n": "expireRepeats", "i18nParams": {"repeats": 50, "limit": 3000}}'), "pushover check names its own message and params");
  $json = viewerPostToken("/api/notifier", "{\"name\":\"pushover1\",\"type\":\"pushover\",\"fields\":[$pushoverFields,{\"name\":\"encryptionKey\",\"value\":\"notahexkey\"}]}", $token);
  is($json->{text}, "Encryption key must be 64 hex characters", "pushover bad encryption key caught");
  $json = viewerPostToken("/api/notifier", "{\"name\":\"pushover1\",\"type\":\"pushover\",\"fields\":[$pushoverFields,{\"name\":\"priority\",\"value\":\"2\"},{\"name\":\"encryptionKey\",\"value\":\"4f3c2a1b0e9d8c7b6a5f4e3d2c1b0a9f8e7d6c5b4a39281706f5e4d3c2b1a090\"}]}", $token);
  ok($json->{success}, "pushover notifier create success");
  my $pushoverId = $json->{notifier}->{id};
  $json = viewerDeleteToken("/api/notifier/$pushoverId", $token);
  ok($json->{success}, "pushover notifier delete success");

# roles validation - create with non-array roles should fail
  $json = viewerPostToken("/api/notifier", '{"name":"badroles","type":"slack","fields":[{"name":"slackWebhookUrl","value":"test"}],"roles":"notanarray"}', $token);
  ok(!$json->{success}, "create notifier with string roles fails");
  is($json->{text}, "Roles field must be an array of strings", "create string roles error message");

# roles validation - create with array of non-strings should fail
  $json = viewerPostToken("/api/notifier", '{"name":"badroles2","type":"slack","fields":[{"name":"slackWebhookUrl","value":"test"}],"roles":[123,456]}', $token);
  ok(!$json->{success}, "create notifier with non-string array roles fails");
  is($json->{text}, "Roles field must be an array of strings", "create non-string array roles error message");

# roles validation - update with non-array roles should fail
  $json = viewerPutToken("/api/notifier/$id1", '{"name":"slack1","type":"slack","fields":[{"name":"slackWebhookUrl","value":"test"}],"roles":{"bad":"object"}}', $token);
  ok(!$json->{success}, "update notifier with object roles fails");
  is($json->{text}, "Roles field must be an array of strings", "update object roles error message");

  $json = viewerPutToken("/api/notifier/$id1?arkimeRegressionUser=sac-notadmin", '{}', $notAdminToken);
  is($json->{text}, "You do not have permission to access this resource", "update notifier requires admin");

# users validation - create with array users should fail
  $json = viewerPostToken("/api/notifier", '{"name":"badusers","type":"slack","fields":[{"name":"slackWebhookUrl","value":"test"}],"users":["arr"]}', $token);
  ok(!$json->{success}, "create notifier with array users fails");
  is($json->{text}, "Users field must be a string", "create array users error message");

# users validation - create with object users should fail
  $json = viewerPostToken("/api/notifier", '{"name":"badusers2","type":"slack","fields":[{"name":"slackWebhookUrl","value":"test"}],"users":{"bad":"obj"}}', $token);
  ok(!$json->{success}, "create notifier with object users fails");
  is($json->{text}, "Users field must be a string", "create object users error message");

# users validation - update with array users should fail
  $json = viewerPutToken("/api/notifier/$id1", '{"name":"slack1","type":"slack","fields":[{"name":"slackWebhookUrl","value":"test"}],"users":["arr"]}', $token);
  ok(!$json->{success}, "update notifier with array users fails");
  is($json->{text}, "Users field must be a string", "update array users error message");

# users validation - update with object users should fail
  $json = viewerPutToken("/api/notifier/$id1", '{"name":"slack1","type":"slack","fields":[{"name":"slackWebhookUrl","value":"test"}],"users":{"bad":"obj"}}', $token);
  ok(!$json->{success}, "update notifier with object users fails");
  is($json->{text}, "Users field must be a string", "update object users error message");

# update notifier needs valid id
  $json = viewerPutToken("/api/notifier/badid", '{"name":"hi","fields":[{"name":"slackWebhookUrl","value":"test"}],"type":"slack"}', $token);
  is($json->{text}, "Notifier not found", "update notifier needs valid id");

# update notifier required fields
  $json = viewerPutToken("/api/notifier/$id1", '{}', $token);
  is($json->{text}, "Missing a notifier name", "notifier name required");
  $json = viewerPutToken("/api/notifier/$id1", '{"name":"test1a"}', $token);
  is($json->{text}, "Missing notifier type", "notifier type required");
  $json = viewerPutToken("/api/notifier/$id1", '{"name":"test1a","type":"slack"}', $token);
  is($json->{text}, "Missing notifier fields", "notifier fields required");
  $json = viewerPutToken("/api/notifier/$id1", '{"name":"test1a","type":"slack","fields":"badfields"}', $token);
  is($json->{text}, "Notifier fields must be an array", "notifier fields must be an array");
  $json = viewerPutToken("/api/notifier/$id1", '{"name":"<>","type":"slack","fields":[]}', $token);
  is($json->{text}, "Notifier name is empty");
  $json = viewerPutToken("/api/notifier/$id1", '{"name":"test1","type":"foo", "fields": ["foo"]}', $token);
  is($json->{text}, "Unknown notifier type");

# update notifier needs valid notifier type
  $json = viewerPutToken("/api/notifier/$id1", '{"name":"test1a","type":"unknown","fields":[]}', $token);
  is($json->{text}, "Unknown notifier type", "invalid notifier type");

# update notifier
  $json = viewerPutToken("/api/notifier/$id1", '{"name":"test1a","type":"slack","fields":[{"name":"slackWebhookUrl","value":"test1aurl"}]}', $token);
  ok($json->{success}, "notifier update success");
  is($json->{notifier}->{name}, "test1a", "notifier name update");
  is($json->{notifier}->{fields}[0]->{value}, "test1aurl", "notifier field value update");

# updated field should be set when updating a notifier
  ok(exists $json->{notifier}->{updated}, "updated field was set");

# can share with a users and returns invalid users
  $json = viewerPostToken("/api/notifier", '{"name":"test3","users":"sac-notadmin,asdf","type":"slack","fields":[{"name":"slackWebhookUrl","value":"testurl"}]}', $token);
  ok($json->{success}, "notifier create success");
  is($json->{notifier}->{users}, "sac-notadmin", "users set");
  is($json->{invalidUsers}->[0], "asdf", "correct invalid users");
  my $id3 = $json->{notifier}->{id};

# user can see shared notifier only but non admin no fields
  $notifiers = viewerGetToken("/api/notifiers?arkimeRegressionUser=sac-notadmin", $notAdminToken);
  is (@{$notifiers}, 1, "Single notifier shared with sac-notadmin user");
  ok(exists $notifiers->[0], "notifier update");
  ok(!exists $notifiers->[0]->{fields}, "fields shouldn't exist for non admin");

# can share with a role
  $json = viewerPostToken("/api/notifier", '{"name":"test4","roles":["parliamentUser"],"type":"slack","fields":[{"name":"slackWebhookUrl","value":"testurl"}]}', $token);
  ok($json->{success}, "notifier create success");
  is($json->{notifier}->{roles}->[0], "parliamentUser", "roles set");
  my $id4 = $json->{notifier}->{id};

# sac-notadmin user cannot see id4 notifier
  $notifiers = viewerGetToken("/api/notifiers?arkimeRegressionUser=sac-notadmin", $notAdminToken);
  is (@{$notifiers}, 1, "Still single notifier shared with sac-notadmin user");

# can update shared users and returns invalid users
  $json = viewerPutToken("/api/notifier/$id3", '{"name":"test3","users":"sac-notadmin,sac-user2,fdsa","type":"slack","fields":[{"name":"slackWebhookUrl","value":"testurl"}]}', $token);
  ok($json->{success}, "notifier update success");
  is($json->{notifier}->{users}, "sac-notadmin,sac-user2", "notifier users update");
  is($json->{invalidUsers}->[0], "fdsa", "correct invalid users on update");

# can update roles
  $json = viewerPutToken("/api/notifier/$id4", '{"name":"test4","roles":["arkimeUser","parliamentUser"],"type":"slack","fields":[{"name":"slackWebhookUrl","value":"testurl"}]}', $token);
  ok($json->{success}, "notifier update success");
  is($json->{notifier}->{roles}->[0], "arkimeUser", "roles updated");
  is($json->{notifier}->{roles}->[1], "parliamentUser", "roles updated");

# sac-notadmin user can now see id4 notifier
  $notifiers = viewerGetToken("/api/notifiers?arkimeRegressionUser=sac-notadmin", $notAdminToken);
  is (@{$notifiers}, 2, "2 notifiers shared with sac-notadmin user (one by user sharing and one by role sharing)");
  is (${notifiers}->[0]->{name}, "test3", 'can see notifier shared by users');
  is (${notifiers}->[1]->{name}, "test4", 'can see notifier shared by roles');

# syslog notifier - missing required fields
  $json = viewerPostToken("/api/notifier", '{"name":"syslog1","type":"syslog","fields":[]}', $token);
  is($json->{text}, "Missing a value for host", "syslog missing host");
  $json = viewerPostToken("/api/notifier", '{"name":"syslog1","type":"syslog","fields":[{"name":"host","value":"localhost"}]}', $token);
  is($json->{text}, "Missing a value for port", "syslog missing port");
  $json = viewerPostToken("/api/notifier", '{"name":"syslog1","type":"syslog","fields":[{"name":"host","value":"localhost"},{"name":"port","value":"514"}]}', $token);
  is($json->{text}, "Missing a value for protocol", "syslog missing protocol");

# syslog notifier - create success
  $json = viewerPostToken("/api/notifier", '{"name":"syslog1","type":"syslog","fields":[{"name":"host","value":"localhost"},{"name":"port","value":"514"},{"name":"protocol","value":"udp"}]}', $token);
  ok($json->{success}, "syslog notifier create success");
  my $syslogId = $json->{notifier}->{id};
  is($json->{notifier}->{type}, "syslog", "syslog notifier type");

# syslog notifier - update
  $json = viewerPutToken("/api/notifier/$syslogId", '{"name":"syslog1a","type":"syslog","fields":[{"name":"host","value":"syslog.example.com"},{"name":"port","value":"6514"},{"name":"protocol","value":"tls"},{"name":"facility","value":"local1"},{"name":"severity","value":"err"},{"name":"tag","value":"parliament"}]}', $token);
  ok($json->{success}, "syslog notifier update success");
  is($json->{notifier}->{name}, "syslog1a", "syslog notifier name updated");

# syslog notifier - a CRLF in the tag would inject lines into the tcp stream
  $json = viewerPutToken("/api/notifier/$syslogId", '{"name":"syslog1a","type":"syslog","fields":[{"name":"host","value":"localhost"},{"name":"port","value":"514"},{"name":"protocol","value":"tcp"},{"name":"tag","value":"arkime\\r\\nSET x 1\\r\\n"}]}', $token);
  is($json->{text}, "Notifier field tag can not contain control characters", "syslog tag with a CRLF refused");
  my $syslogMsg = `cd ../common && node -e "process.stdout.write(require('./notifier.syslog.js').buildSyslogMessage({tag:'x\\r\\nSET a 1'}, 'm'))" 2>&1`;
  like($syslogMsg, qr/^<\d+>1 \S+ \S+ arkime \d+ - - m$/, "a stored tag with a CRLF is replaced at send time");

# cleanup
  $json = viewerDeleteToken("/api/notifier/$syslogId", $token);
  ok($json->{success}, "syslog notifier delete success");

# snmp notifier - missing required fields
  $json = viewerPostToken("/api/notifier", '{"name":"snmp1","type":"snmp","fields":[]}', $token);
  is($json->{text}, "Missing a value for host", "snmp missing host");

# snmp notifier - create success (v2c)
  $json = viewerPostToken("/api/notifier", '{"name":"snmp1","type":"snmp","fields":[{"name":"host","value":"localhost"},{"name":"community","value":"public"}]}', $token);
  ok($json->{success}, "snmp notifier create success");
  my $snmpId = $json->{notifier}->{id};
  is($json->{notifier}->{type}, "snmp", "snmp notifier type");

# snmp notifier - update with v1 fields
  $json = viewerPutToken("/api/notifier/$snmpId", '{"name":"snmp1a","type":"snmp","fields":[{"name":"host","value":"trap.example.com"},{"name":"port","value":"1162"},{"name":"community","value":"private"},{"name":"version","value":"1"},{"name":"trapOid","value":"1.3.6.1.4.1.12345.1"}]}', $token);
  ok($json->{success}, "snmp notifier update success");
  is($json->{notifier}->{name}, "snmp1a", "snmp notifier name updated");

# snmp notifier - update with v3 fields
  $json = viewerPutToken("/api/notifier/$snmpId", '{"name":"snmp1v3","type":"snmp","fields":[{"name":"host","value":"trap.example.com"},{"name":"version","value":"3"},{"name":"v3User","value":"myuser"},{"name":"v3AuthProtocol","value":"sha"},{"name":"v3AuthKey","value":"authpass1"},{"name":"v3PrivProtocol","value":"aes"},{"name":"v3PrivKey","value":"privpass1"}]}', $token);
  ok($json->{success}, "snmp v3 notifier update success");
  is($json->{notifier}->{name}, "snmp1v3", "snmp v3 notifier name updated");

# snmp v3 settings that would send unprotected traps are refused
  my $v3 = '{"name":"snmpbad","type":"snmp","fields":[{"name":"host","value":"trap.example.com"},{"name":"version","value":"3"},{"name":"v3User","value":"myuser"}';
  $json = viewerPutToken("/api/notifier/$snmpId", "$v3,{\"name\":\"v3AuthProtocol\",\"value\":\"sha1\"},{\"name\":\"v3AuthKey\",\"value\":\"authpass1\"}]}", $token);
  is($json->{text}, "Unknown SNMPv3 auth protocol", "snmp v3 unknown auth protocol refused");
  $json = viewerPutToken("/api/notifier/$snmpId", "$v3,{\"name\":\"v3AuthProtocol\",\"value\":\"sha\"},{\"name\":\"v3AuthKey\",\"value\":\"authpass1\"},{\"name\":\"v3PrivProtocol\",\"value\":\"aes128\"},{\"name\":\"v3PrivKey\",\"value\":\"privpass1\"}]}", $token);
  is($json->{text}, "Unknown SNMPv3 privacy protocol", "snmp v3 unknown privacy protocol refused");
  $json = viewerPutToken("/api/notifier/$snmpId", "$v3,{\"name\":\"v3PrivProtocol\",\"value\":\"aes\"},{\"name\":\"v3PrivKey\",\"value\":\"privpass1\"}]}", $token);
  is($json->{text}, "SNMPv3 privacy needs an auth protocol", "snmp v3 privacy without auth refused");
  $json = viewerPutToken("/api/notifier/$snmpId", "$v3,{\"name\":\"v3AuthKey\",\"value\":\"authpass1\"}]}", $token);
  is($json->{text}, "SNMPv3 auth key is set but auth protocol is none", "snmp v3 auth key without protocol refused");
  $json = viewerPutToken("/api/notifier/$snmpId", "$v3,{\"name\":\"v3AuthProtocol\",\"value\":\"sha\"}]}", $token);
  is($json->{text}, "SNMPv3 auth protocol needs an auth key", "snmp v3 auth protocol without key refused");
  eq_or_diff($json, from_json('{"success": false, "text": "SNMPv3 auth protocol needs an auth key", "notifierI18n": "v3AuthNeedsKey"}'), "snmp check names its own message");
  $json = viewerPutToken("/api/notifier/$snmpId", "$v3,{\"name\":\"v3AuthProtocol\",\"value\":\"SHA256\"},{\"name\":\"v3AuthKey\",\"value\":\"authpass1\"}]}", $token);
  ok($json->{success}, "snmp v3 protocol names are case insensitive");
  $json = viewerPutToken("/api/notifier/$snmpId", "$v3]}", $token);
  ok($json->{success}, "snmp v3 with no auth or privacy is still allowed");
  $json = viewerPutToken("/api/notifier/$snmpId", '{"name":"snmpbad","type":"snmp","fields":[{"name":"host","value":"trap.example.com"},{"name":"version","value":"3"}]}', $token);
  is($json->{text}, "Security username is required for SNMPv3", "snmp v3 without a user refused");
  $json = viewerPutToken("/api/notifier/$snmpId", '{"name":"snmpbad","type":"snmp","fields":[{"name":"host","value":"trap.example.com"},{"name":"version","value":"2c"}]}', $token);
  is($json->{text}, "Community string is required for SNMPv1/v2c", "snmp v2c without a community refused");
  $json = viewerPutToken("/api/notifier/$snmpId", '{"name":"snmpbad","type":"snmp","fields":[{"name":"host","value":"trap.example.com"},{"name":"version","value":"4"},{"name":"community","value":"public"}]}', $token);
  is($json->{text}, "Version must be 1, 2c, or 3", "snmp unknown version refused");

# a notifier saved before these checks existed is refused when it tries to send
  my $legacy = `cd ../common && node -e "require('./notifier.snmp.js').sendSnmpAlert({host:'127.0.0.1',version:'3',v3User:'u',v3PrivProtocol:'aes',v3PrivKey:'k'}, 'm', null, r => console.log(JSON.stringify(r)))" 2>&1`;
  like($legacy, qr/SNMPv3 privacy needs an auth protocol/, "legacy snmp v3 notifier with a bad combination is refused at send time");

# cleanup
  $json = viewerDeleteToken("/api/notifier/$snmpId", $token);
  ok($json->{success}, "snmp notifier delete success");

# hunts and crons can only attach notifiers the user can see, test1 isn't shared with sac-notadmin, test3 is.
# users:1 fails the check after the notifier one, so an allowed notifier gets that error and nothing is created.
  my $hunt = '"totalSessions":1,"name":"notifier acl","size":50,"search":"x","searchType":"ascii","type":"raw","src":true,"dst":true,"query":{"startTime":18000,"stopTime":1536872891,"expression":"ip.src == 10.199.199.199"}';
  $json = viewerPostToken("/api/hunt?arkimeRegressionUser=sac-notadmin", "{$hunt,\"notifier\":[\"$id1\"],\"users\":1}", $notAdminToken);
  is($json->{i18n}, "api.hunts.notifierNotAllowed", "hunt with unshared notifier rejected");
  $json = viewerPostToken("/api/hunt?arkimeRegressionUser=sac-notadmin", "{$hunt,\"notifier\":[\"$id3\",\"$id1\"],\"users\":1}", $notAdminToken);
  is($json->{i18n}, "api.hunts.notifierNotAllowed", "hunt with shared and unshared notifier rejected");
  $json = viewerPostToken("/api/hunt?arkimeRegressionUser=sac-notadmin", "{$hunt,\"notifier\":[\"$id3\"],\"users\":1}", $notAdminToken);
  is($json->{i18n}, "api.hunts.usersMustBeString", "hunt with shared notifier passes notifier check");
  $json = viewerPostToken("/api/hunt", "{$hunt,\"notifier\":[\"$id1\"],\"users\":1}", $token);
  is($json->{i18n}, "api.hunts.usersMustBeString", "admin hunt with any notifier passes notifier check");

  my $cron = '"name":"notifier acl","query":"ip.src == 10.199.199.199","action":"tag","tags":"notifieracl"';
  $json = viewerPostToken("/api/cron?arkimeRegressionUser=sac-notadmin", "{$cron,\"notifier\":[\"$id1\"]}", $notAdminToken);
  is($json->{i18n}, "api.crons.notifierNotAllowed", "cron with unshared notifier rejected");
  $json = viewerPostToken("/api/cron?arkimeRegressionUser=sac-notadmin", "{$cron,\"notifier\":[\"$id3\",\"$id3\",\"$id3\"]}", $notAdminToken);
  ok($json->{success}, "cron with shared notifier created");
  is_deeply($json->{query}->{notifier}, [$id3], "cron stores a repeated notifier once");
  my $cronKey = $json->{query}->{key};
  $json = viewerPostToken("/api/cron/$cronKey?arkimeRegressionUser=sac-notadmin", "{$cron,\"notifier\":[\"$id3\",\"$id1\"]}", $notAdminToken);
  is($json->{i18n}, "api.crons.notifierNotAllowed", "cron update adding unshared notifier rejected");
  $json = viewerPostToken("/api/cron/$cronKey?arkimeRegressionUser=sac-notadmin", "{$cron,\"notifier\":[\"$id3\",\"$id3\"]}", $notAdminToken);
  ok($json->{success}, "cron update keeping shared notifier allowed");
  my ($aclCron) = grep { $_->{key} eq $cronKey } @{viewerGetToken("/api/crons?arkimeRegressionUser=sac-notadmin", $notAdminToken)};
  is_deeply($aclCron->{notifier}, [$id3], "cron update stores a repeated notifier once");
  viewerDeleteToken("/api/cron/$cronKey?arkimeRegressionUser=sac-notadmin", $notAdminToken);

# an id the database made can start with __, that isn't prototype pollution but __proto__ is
  my $underId = "__v7fQAAAAAAAAAAAAAA";
  $json = viewerPostToken("/api/hunt", "{$hunt,\"notifier\":[\"$underId\"],\"users\":1}", $token);
  is($json->{i18n}, "api.hunts.usersMustBeString", "hunt notifier id starting with __ passes notifier check");
  $json = viewerPostToken("/api/hunt?arkimeRegressionUser=sac-notadmin", "{$hunt,\"notifier\":[\"$underId\"],\"users\":1}", $notAdminToken);
  is($json->{i18n}, "api.hunts.notifierNotAllowed", "and still has to be one the user can see");
  $json = viewerPostToken("/api/cron", "{$cron,\"notifier\":[\"$underId\"]}", $token);
  ok($json->{success}, "cron with notifier id starting with __ created");
  is_deeply($json->{query}->{notifier}, [$underId], "cron stores it");
  viewerDeleteToken("/api/cron/$json->{query}->{key}", $token);
  $json = viewerPostToken("/api/hunt", "{$hunt,\"notifier\":[\"__proto__\"],\"users\":1}", $token);
  is($json->{text}, "Invalid value for notifier", "hunt notifier __proto__ rejected");
  $json = viewerPostToken("/api/cron", "{$cron,\"notifier\":[\"$id3\",\"__proto__\"]}", $token);
  is($json->{text}, "Invalid value for notifier", "cron notifier __proto__ rejected");

# hunt list doesn't show notifier ids of hunts the user can't see the secrets of
  $json = viewerPostToken("/api/hunt", "{$hunt,\"notifier\":[\"$id1\",\"$id1\",\"$id1\"]}", $token);
  ok($json->{success}, "admin hunt with notifier created");
  my $huntId = $json->{hunt}->{id};
  viewerGet("/regressionTests/processHuntJobs");
  my ($adminHunt) = grep { $_->{name} eq "notifier acl" } @{viewerGet("/api/hunts?all=true")->{data}};
  is_deeply($adminHunt->{notifier}, [$id1], "creator sees hunt notifier, a repeated one stored once");
  my ($otherHunt) = grep { $_->{name} eq "notifier acl" } @{viewerGetToken("/api/hunts?all=true&arkimeRegressionUser=sac-notadmin", $notAdminToken)->{data}};
  ok($otherHunt && !exists $otherHunt->{notifier}, "hunt notifier hidden from other users");
  viewerDeleteToken("/api/hunt/$huntId", $token);

# a periodic query alert goes to each notifier once, even for a doc saved with a repeated id before the
# api deduped them, and links the tags as they were applied (sanitized), not as typed
  my $udp = IO::Socket::INET->new(Proto => 'udp', LocalAddr => '127.0.0.1', LocalPort => 0) or die "udp listen: $!";
  my $udpPort = $udp->sockport();
  $json = viewerPostToken("/api/notifier", "{\"name\":\"cronsyslog\",\"type\":\"syslog\",\"fields\":[{\"name\":\"host\",\"value\":\"127.0.0.1\"},{\"name\":\"port\",\"value\":\"$udpPort\"},{\"name\":\"protocol\",\"value\":\"udp\"}]}", $token);
  ok($json->{success}, "syslog notifier for cron alerts created");
  my $sysId = $json->{notifier}->{id};
  my $suffix = int(rand() * 1000000);
  # creating a query runs it right away, so start with one that matches nothing and no alert goes out
  $json = viewerPostToken("/api/cron", to_json({ name => "notifier alert", query => "ip.src == 10.199.199.199", action => "tag", tags => "alert$suffix,x y!z", since => -1, notifier => [$sysId] }), $token);
  ok($json->{success}, "periodic query with notifier created") or diag(to_json($json));
  my $alertKey = $json->{query}->{key};
  my $lpValue = $json->{query}->{lpValue};
  ok($lpValue, "periodic query starts at the oldest session");
  viewerGet("/regressionTests/processCronQueries"); # let the run the create kicked off finish, it advances lpValue
  # now a matching query, the start reset, and the notifier twice like a doc saved before the api deduped them
  $json = viewerPost("/regressionTests/updateQuery/$alertKey", "{\"notifier\":\"$sysId,$sysId\",\"query\":\"file=*/pcap/smtp-originating.pcap\",\"lpValue\":$lpValue}");
  is($json->{result}, "updated", "stored the notifier twice behind the api's back");
  my ($alertCron) = grep { $_->{key} eq $alertKey } @{viewerGetToken("/api/crons", $token)};
  is_deeply($alertCron->{notifier}, [$sysId, $sysId], "the periodic query now lists the notifier twice");
  viewerGet("/regressionTests/processCronQueries");
  my $sel = IO::Select->new($udp);
  my @alerts;
  while ($sel->can_read(@alerts ? 2 : 10)) {
    my $buf;
    $udp->recv($buf, 65535);
    push @alerts, $buf;
  }
  is(scalar @alerts, 1, "a repeated notifier id sends one alert");
  like($alerts[0], qr/sessions\?expression=tags%20%3D%3D%20alert$suffix%20%26%26%20tags%20%3D%3D%20xyz/, "alert links the sanitized tags");
  viewerDeleteToken("/api/cron/$alertKey", $token);
  viewerDeleteToken("/api/notifier/$sysId", $token);

# cleanup
  $json = viewerDeleteToken("/api/notifier/badid", $token);
  is($json->{text}, "Notifier not found", "notifier delete needs valid id");
  $json = viewerDeleteToken("/api/notifier/$id1", $token);
  ok($json->{success}, "notifier delete success");
  $json = viewerDeleteToken("/api/notifier/$id2", $token);
  ok($json->{success}, "notifier delete success");
  $json = viewerDeleteToken("/api/notifier/$id3", $token);
  ok($json->{success}, "notifier delete success");
  $json = viewerDeleteToken("/api/notifier/$id4", $token);
  ok($json->{success}, "notifier delete success");
  esGet("/_refresh");
  $notifiers = viewerGetToken("/api/notifiers", $token);
  is (@{$notifiers}, 0, "Removed notifiers");
  # remove added users
  viewerDeleteToken("/api/user/sac-notadmin", $token);
  viewerDeleteToken("/api/user/sac-user2", $token);
