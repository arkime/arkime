# Many of these test user/roles start with sac- (skip auto create) because
# otherwise viewer in regression mode would auto create the user.
# Some day should remove all autocreate code.
use Test::More tests => 365;
use Cwd;
use URI::Escape;
use ArkimeTest;
use JSON;
use Test::Differences;
use Data::Dumper;
use strict;

my $json;

# clean old users
    viewerGet("/regressionTests/deleteAllUsers");

# Get tokens
    my $token = getTokenCookie();
    my $token2 = getTokenCookie2();
    my $superAdminToken = getTokenCookie('superAdmin');

# clean old crons
    clearIndex("tests_queries");

# users
    my $users = viewerPost("/api/users", "");
    is (@{$users->{data}}, 1, "anonymous");
    $users = viewerPost("/api/users", '{"start":{"toString":1,"valueOf":1},"length":{"toString":1,"valueOf":1}}');
    is (@{$users->{data}}, 1, "object start and length use the defaults");

# csv
    my $csv = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8123/api/users.csv", Content => "")->content;
    $csv =~ s/\r//g;
    eq_or_diff ($csv, 'userId,userName,enabled,webEnabled,headerAuthEnabled,roles,emailSearch,removeEnabled,packetSearch,hideStats,hideFiles,hidePcap,disablePcapDownload,disableCron,hideDetections,hideFeatherprint,expression,timeLimit
anonymous,,true,true,false,"arkimeAdmin, cont3xtUser, dbAdmin, parliamentUser, usersAdmin, wiseUser",true,true,true,,,,,,,,,
', "CSV Users");

# csv formula injection - userName/expression starting with a trigger char must be neutralized with a leading '
    $json = viewerPostToken("/api/user", '{"userId": "sac-csvinj", "userName": "=cmd|calc", "enabled":true, "password":"password", "roles":["arkimeUser"], "expression":"+danger"}', $token);
    eq_or_diff($json, from_json('{"text": "User created successfully", "success": true, "i18n": "api.users.userCreated"}'));

    my $csvinj = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8123/api/users.csv", Content => "")->content;
    $csvinj =~ s/\r//g;
    like ($csvinj, qr/sac-csvinj,'=cmd\|calc,/, "CSV neutralizes formula in userName");
    like ($csvinj, qr/,'\+danger,/, "CSV neutralizes formula in expression");
    unlike ($csvinj, qr/,=cmd/, "CSV has no raw formula userName");

    $json = viewerDeleteToken("/api/user/sac-csvinj", $token);

# Can't create system role
    $json = viewerPostToken("/api/user", '{"userId": "usersAdmin", "userName": "UserName", "enabled":true, "password":"password"}', $token);
    eq_or_diff($json, from_json('{"text": "User ID can\'t be a system role id", "success": false, "i18n": "api.users.userIdIsSystemRole"}'));

    $json = viewerPostToken("/api/user/usersAdmin", '{"userName": "UserName", "enabled":true, "password":"password", "roles":["superAdmin"]}', $token);
    eq_or_diff($json, from_json('{"text": "User ID can\'t be a system role id", "success": false, "i18n": "api.users.userIdIsSystemRole"}'));

    $json = viewerPostToken("/api/user/sac-usersAdmin!", '{"userId": "usersAdmin\u001b", "userName": "UserName", "enabled":true, "password":"password", "roles":["arkimeUser"]}', $token);
    eq_or_diff($json, from_json('{"text": "User not found", "success": false, "i18n": "api.users.userNotFound"}'));

# Create Missing/Empty fields
    $json = viewerPostToken("/api/user", '{"userName": "UserName", "enabled":true, "password":"password"}', $token);
    eq_or_diff($json, from_json('{"text": "Missing/Empty required fields", "success": false, "i18n": "api.users.missingRequiredFields"}'));

    $json = viewerPostToken("/api/user", '{"userId": "", "userName": "UserName", "enabled":true, "password":"password"}', $token);
    eq_or_diff($json, from_json('{"text": "Missing/Empty required fields", "success": false, "i18n": "api.users.missingRequiredFields"}'));

    $json = viewerPostToken("/api/user", '{"userId": "<script>", "userName": "UserName", "enabled":true, "password":"password"}', $token);
    eq_or_diff($json, from_json('{"text": "User ID must be word characters", "success": false, "i18n": "api.users.userIdWordChars"}'));

    # a dot segment in the admin pages' api urls
    $json = viewerPostToken("/api/user", '{"userId": "..", "userName": "UserName", "enabled":true, "password":"password"}', $token);
    eq_or_diff($json, from_json('{"text": "User ID must be word characters", "success": false, "i18n": "api.users.userIdWordChars"}'));

    $json = viewerPostToken("/api/user", '{"userId": "sac-test1", "enabled":true, "password":"password"}', $token);
    eq_or_diff($json, from_json('{"text": "Missing/Empty required fields", "success": false, "i18n": "api.users.missingRequiredFields"}'));

    $json = viewerPostToken("/api/user", '{"userId": "sac-test1", "userName": "", "enabled":true, "password":"password"}', $token);
    eq_or_diff($json, from_json('{"text": "Missing/Empty required fields", "success": false, "i18n": "api.users.missingRequiredFields"}'));

    $json = viewerPostToken("/api/user", '{"userId": "sac-test1", "userName": " ", "enabled":true, "password":"password"}', $token);
    eq_or_diff($json, from_json('{"text": "Username can not be empty", "success": false, "i18n": "api.users.userNameEmpty"}'));

    $json = viewerPostToken("/api/user", '{"userId": "sac-test1", "userName": "UserName", "enabled":true}', $token);
    eq_or_diff($json, from_json('{"text": "Password needs to be at least 3 characters", "success": false, "i18n": "api.users.passwordTooShort"}'));

    $json = viewerPostToken("/api/user", '{"userId": "sac-test1", "userName": "UserName", "enabled":true, "password":""}', $token);
    eq_or_diff($json, from_json('{"text": "Password needs to be at least 3 characters", "success": false, "i18n": "api.users.passwordTooShort"}'));

    $json = viewerPostToken("/api/user", '{"userId": "sac-test1", "userName": "UserName", "enabled":true, "password":"ab"}', $token);
    eq_or_diff($json, from_json('{"text": "Password needs to be at least 3 characters", "success": false, "i18n": "api.users.passwordTooShort"}'));

    $json = viewerPostToken("/api/user", '{"userId": "sac-test1", "userName": "UserName", "enabled":true, "password":"abc", "expression": false}', $token);
    eq_or_diff($json, from_json('{"text": "Expression must be a string when present", "success": false, "i18n": "api.users.expressionMustBeString"}'));

# roleAssigners must be an array when set, a stored false broke getAssignableRoles for every user
    $json = viewerPostToken("/api/user", '{"userId": "sac-test1", "userName": "UserName", "enabled":true, "password":"abc", "roleAssigners": false}', $token);
    eq_or_diff($json, from_json('{"text": "roleAssigners field must be an array of strings", "success": false, "i18n": "api.users.roleAssignersMustBeArray"}'));

# Add User 1
    $json = viewerPostToken("/api/user", '{"userId": "sac-test1", "userName": "UserName", "enabled":true, "password":"password", "roles": ["arkimeUser"]}', $token);
    eq_or_diff($json, from_json('{"text": "User created successfully", "success": true, "i18n": "api.users.userCreated"}'));

    $users = viewerPost("/api/users?arkimeRegressionUser=notadmin", "");
    eq_or_diff($users, from_json('{"text": "You do not have permission to access this resource", "success": false, "i18n": "api.users.noPermission"}'));

    esGet("/_flush");
    esGet("/_refresh");

    $users = viewerPost("/api/users", "");
    is (@{$users->{data}}, 3, "Check add #1");

    eq_or_diff($users->{data}->[2], from_json('{"roles": ["arkimeUser"], "userId": "sac-test1", "expression": "", "headerAuthEnabled": false, "userName": "UserName", "id": "sac-test1", "enabled": true, "webEnabled": false, "welcomeMsgNum": 0, "lastUsed": 0, "roleAssigners": []}', {relaxed => 1}), "Test User Add", { context => 3 });


    # This will set a lastUsed time, make sure DB is updated with sleep
    sleep(1);
    esGet("/_flush");
    esGet("/_refresh");
    my $test1Token = getTokenCookie("sac-test1");

    $users = viewerPost2("/api/users", "");
    is (@{$users->{data}}, 3, "Check add #2");

    is (exists $users->{data}->[1]->{lastUsed}, 1, "last used exists #1");
    my $lastUsedTimestamp1 = $users->{data}->[1]->{lastUsed};
    delete $users->{data}->[2]->{lastUsed};

    eq_or_diff($users->{data}->[2], from_json('{"roles": ["arkimeUser"], "userId": "sac-test1", "expression": "", "headerAuthEnabled": false, "userName": "UserName", "id": "sac-test1", "enabled": true, "webEnabled": false, "welcomeMsgNum": 0, "roleAssigners": []}', {relaxed => 1}), "Test User Add", { context => 3 });

# Check appinfo works
    $json = viewerGetToken("/api/appInfo", $token);
    eq_or_diff(sort($json->{roles}), from_json('["arkimeAdmin", "arkimeUser", "cont3xtAdmin", "cont3xtUser", "dbAdmin", "mcpUser", "parliamentAdmin", "parliamentUser", "superAdmin", "usersAdmin", "wiseAdmin", "wiseUser"]'));
    my @roles = sort @{$json->{user}->{roles}};
    eq_or_diff(\@roles, from_json('["arkimeAdmin", "arkimeUser", "cont3xtUser", "dbAdmin", "parliamentUser", "usersAdmin", "wiseUser"]'));

# Check default user settings
    $json = viewerGetToken("/api/appInfo", $token);
    eq_or_diff(sort($json->{userSettingDefaults}), from_json('{"timezone":"gmt", "startPage":"sessions", "detectionsDot":"medium", "sessionDetailTab":"details", "detailFormat":"last", "showTimestamps":"last", "sortColumn":"firstPacket", "sortDirection":"desc", "spiGraph":"node", "connSrcField":"source.ip", "connDstField":"ip.dst:port", "numPackets":"last", "theme":"default-theme", "manualQuery":false, "timelineDataFilters":["network.packets","network.bytes","totDataBytes"], "hideTags": ""}'));

# Can we create superAdmin
    $json = viewerPostToken("/api/user", '{"userId": "testSuper", "userName": "SUserName", "enabled":true, "password":"password", "roles":["superAdmin"]}', $token);
    eq_or_diff($json, from_json('{"text": "Can not create superAdmin unless you are superAdmin", "success": false, "i18n": "api.users.createSuperAdminDenied"}'));

# Can we update superAdmin
    $json = viewerPostToken("/api/user/sac-test1", '{"userName":"UserNameUpdated", "removeEnabled":true, "headerAuthEnabled":true, "expression":"foo", "emailSearch":true, "webEnabled":true, "roles":["superAdmin"], "packetSearch": false}', $token);
    eq_or_diff($json, from_json('{"text": "Can not modify superAdmin unless you are superAdmin", "success": false, "i18n": "api.users.modifySuperAdminDenied"}'));

    $json = viewerPostToken("/api/user/sac-test1", '{"userName":"UserNameUpdated", "removeEnabled":true, "headerAuthEnabled":true, "expression":"foo", "emailSearch":true, "webEnabled":true, "roles":["usersAdmin"], "packetSearch": false}', $token);
    eq_or_diff($json, from_json('{"text": "Only superAdmin user can enable Admin roles on a user", "success": false, "i18n": "api.users.adminRolesNeedSuperAdmin"}'));

    $json = viewerPostToken("/api/user/sac-test1", '{"userName":"UserNameUpdated", "roles":["arkimeUser"], "roleAssigners": false}', $token);
    eq_or_diff($json, from_json('{"text": "roleAssigners field must be an array of strings", "success": false, "i18n": "api.users.roleAssignersMustBeArray"}'));
# Update User Server 1
    $json = viewerPostToken("/api/user/sac-test1?arkimeRegressionUser=superAdmin", '{"userName":"UserNameUpdated", "removeEnabled":true, "headerAuthEnabled":true, "expression":"foo", "emailSearch":true, "webEnabled":true, "roles":["usersAdmin", "arkimeUser"], "packetSearch": false}', $superAdminToken);
    eq_or_diff($json, from_json('{"text": "User sac-test1 updated successfully", "success": true, "i18n": "api.users.userUpdated", "i18nParams": {"userId": "sac-test1"}}'));

    esGet("/_flush");
    esGet("/_refresh");

    my $sacpos=2;
    $users = viewerPost("/api/users?arkimeRegressionUser=sac-test1", "");
    is (@{$users->{data}}, 4, "Check Update #1");

    # Force last used to be increased
    esGet("/_flush");
    esGet("/_refresh");
    sleep(2);

    $users = viewerPost("/api/users", "");
    is (exists $users->{data}->[$sacpos]->{lastUsed}, 1, "last used exists #2");
    my $lastUsedTimestamp2 = $users->{data}->[$sacpos]->{lastUsed};
    cmp_ok($lastUsedTimestamp1, '<', $lastUsedTimestamp2, "last used updated");
    delete $users->{data}->[$sacpos]->{lastUsed};

    eq_or_diff($users->{data}->[$sacpos], from_json('{"roles": ["usersAdmin", "arkimeUser"], "userId": "sac-test1", "removeEnabled": true, "expression": "foo", "headerAuthEnabled": true, "userName": "UserNameUpdated", "id": "sac-test1", "emailSearch": true, "enabled": false, "webEnabled": true, "packetSearch": false, "welcomeMsgNum": 0, "roleAssigners": []}', {relaxed => 1}), "Test User Update", { context => 3 });

    $users = viewerPost2("/api/users", "");
    is (@{$users->{data}}, 4, "Check Update #2");
    is (exists $users->{data}->[$sacpos]->{lastUsed}, 1, "last used exists #3");
    delete $users->{data}->[$sacpos]->{lastUsed};
    eq_or_diff($users->{data}->[$sacpos], from_json('{"roles": ["usersAdmin", "arkimeUser"], "userId": "sac-test1", "removeEnabled": true, "expression": "foo", "headerAuthEnabled": true, "userName": "UserNameUpdated", "id": "sac-test1", "emailSearch": true, "enabled": false, "webEnabled": true, "packetSearch": false, "welcomeMsgNum": 0, "roleAssigners": []}', {relaxed => 1}), "Test User Update", { context => 3 });

# update user settings
# Do a GET first to trigger setLastUsed, avoiding race condition with POST in Redis mode
    $json = viewerGetToken("/api/user/settings?arkimeRegressionUser=sac-test1", $test1Token);
    $json = viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-test1", '{"logo":"testlogo.png","__proto":{"bad":"stuff"}}', $test1Token);
    is($json->{success}, 1, "update user settings");
    is($json->{i18n}, "api.users.settingsUpdated", "update user settings i18n");

    $json = viewerGetToken("/api/user/settings?arkimeRegressionUser=sac-test1", $test1Token);
    ok(!exists $json->{__proto__}, "no prototype pollution");
    eq_or_diff($json->{logo}, "testlogo.png");

# update user settings - object values are refused
    $json = viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-test1", '{"logo":{"bad":"object"}}', $test1Token);
    is($json->{text}, "Bad value for user setting logo", "update user settings with object value is refused");
    $json = viewerGetToken("/api/user/settings?arkimeRegressionUser=sac-test1", $test1Token);
    ok(!defined $json->{logo} || ref($json->{logo}) eq '', "logo object was not stored");

# update user settings - lists are only strings, theme records only one level deep, and the whole thing is capped
    $json = viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-test1", '{"timelineDataFilters":[{"bad":"object"}]}', $test1Token);
    is($json->{text}, "Bad value for user setting timelineDataFilters", "update user settings with a list of objects is refused");
    $json = viewerGetToken("/api/user/settings?arkimeRegressionUser=sac-test1", $test1Token);
    ok(!ref($json->{timelineDataFilters}->[0]), "list of objects was not stored");
    $json = viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-test1", '{"vuetifyCustomTheme":{"dark":true,"colors":{"primary":{"too":"deep"}}}}', $test1Token);
    $json = viewerGetToken("/api/user/settings?arkimeRegressionUser=sac-test1", $test1Token);
    ok(!defined $json->{vuetifyCustomTheme}, "theme record nested too deep was not stored");
    $json = viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-test1", to_json({hideTags => "x" x 70000}), $test1Token);
    is($json->{text}, "User settings too large", "settings over the size cap are refused");
    $json = viewerGetToken("/api/user/settings?arkimeRegressionUser=sac-test1", $test1Token);
    ok(length($json->{hideTags} // '') < 70000, "and nothing was stored");

# update user settings - values stored before these checks don't block a save
SKIP: {
    skip "writing old settings needs users in Elasticsearch", 5 unless $ArkimeTest::usersElasticsearch =~ m{^https?://};
    esPost("/tests_users/_update/sac-test1?refresh=true", '{"doc": {"settings": {"timelineDataFilters": [{"bad":"object"}], "hideTags": "' . ("x" x 70000) . '"}}}');
    viewerPost("/regressionTests/flushCache");
    $json = viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-test1", to_json({timelineDataFilters => [{bad => "object"}], hideTags => "x" x 69000, logo => "legacy.png"}), $test1Token);
    is($json->{success}, 1, "an unchanged old value is let through and an over the cap record can shrink");
    $json = viewerGetToken("/api/user/settings?arkimeRegressionUser=sac-test1", $test1Token);
    ok($json->{logo} eq "legacy.png" && length($json->{hideTags}) == 69000, "and the rest was saved");
    $json = viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-test1", '{"timelineDataFilters":[{"other":"object"}]}', $test1Token);
    is($json->{text}, "Bad value for user setting timelineDataFilters", "a changed bad value is still refused");
    $json = viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-test1", to_json({hideTags => "x" x 69001}), $test1Token);
    is($json->{text}, "User settings too large", "an over the cap record can't grow");
    $json = viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-test1", '{"timelineDataFilters":null, "hideTags":null}', $test1Token);
    is($json->{success}, 1, "clear the old values");
}

# restore logo to string value
    $json = viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-test1", '{"logo":"testlogo.png"}', $test1Token);
    is($json->{success}, 1, "restore logo setting");

# update user settings - vuetifyTheme is the shared cross-app theme key (string)
    $json = viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-test1", '{"vuetifyTheme":"cotton-candy"}', $test1Token);
    is($json->{success}, 1, "update vuetifyTheme setting");
    $json = viewerGetToken("/api/user/settings?arkimeRegressionUser=sac-test1", $test1Token);
    is($json->{vuetifyTheme}, "cotton-candy", "vuetifyTheme string stored");

# update user settings - vuetifyCustomTheme is on the object allowlist, so its object value is kept
    $json = viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-test1", '{"vuetifyCustomTheme":{"dark":true,"colors":{"primary":"#ff00ff"}}}', $test1Token);
    is($json->{success}, 1, "update vuetifyCustomTheme object setting");
    $json = viewerGetToken("/api/user/settings?arkimeRegressionUser=sac-test1", $test1Token);
    eq_or_diff($json->{vuetifyCustomTheme}->{colors}->{primary}, "#ff00ff", "vuetifyCustomTheme object stored");
    ok($json->{vuetifyCustomTheme}->{dark}, "vuetifyCustomTheme dark flag stored");

# update user settings - explicit null unsets the key (deleted, not stored as a literal null)
    $json = viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-test1", '{"vuetifyCustomTheme":null}', $test1Token);
    is($json->{success}, 1, "unset vuetifyCustomTheme with null succeeds");
    $json = viewerGetToken("/api/user/settings?arkimeRegressionUser=sac-test1", $test1Token);
    ok(!exists $json->{vuetifyCustomTheme}, "vuetifyCustomTheme deleted by null, not stored as null");

# infoFieldsConfigId points at the loaded sessions info field layout, so it has
# to survive a settings save like any other setting
    $json = viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-test1", '{"infoFieldsConfigId":"abc123"}', $test1Token);
    is($json->{success}, 1, "set infoFieldsConfigId succeeds");
    $json = viewerGetToken("/api/user/settings?arkimeRegressionUser=sac-test1", $test1Token);
    is($json->{infoFieldsConfigId}, "abc123", "infoFieldsConfigId is persisted");

# and null clears it, so deleting the loaded layout can unset the pointer
    $json = viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-test1", '{"infoFieldsConfigId":null}', $test1Token);
    is($json->{success}, 1, "unset infoFieldsConfigId succeeds");
    $json = viewerGetToken("/api/user/settings?arkimeRegressionUser=sac-test1", $test1Token);
    ok(!exists $json->{infoFieldsConfigId}, "infoFieldsConfigId deleted by null");

# startPage picks where / redirects to, sessions by default, keeping the query
    my $noRedirectUA = LWP::UserAgent->new(timeout => 10, max_redirect => 0);
    my $response = $noRedirectUA->get("http://$ArkimeTest::host:8123/?arkimeRegressionUser=sac-test1");
    is($response->code, 302, "/ redirects");
    is($response->header('Location'), "sessions?arkimeRegressionUser=sac-test1", "/ redirects to sessions by default");
    $json = viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-test1", '{"startPage":"arkime","sessionDetailTab":"tshark"}', $test1Token);
    is($json->{success}, 1, "set startPage and sessionDetailTab succeeds");
    $json = viewerGetToken("/api/user/settings?arkimeRegressionUser=sac-test1", $test1Token);
    is($json->{startPage}, "arkime", "startPage is persisted");
    is($json->{sessionDetailTab}, "tshark", "sessionDetailTab is persisted");
    $response = $noRedirectUA->get("http://$ArkimeTest::host:8123/?arkimeRegressionUser=sac-test1");
    is($response->header('Location'), "arkime?arkimeRegressionUser=sac-test1", "/ redirects to arkime when startPage is arkime");
    $json = viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-test1", '{"startPage":"https://example.com","sessionDetailTab":"foo"}', $test1Token);
    is($json->{success}, 1, "set unknown startPage and sessionDetailTab succeeds");
    $json = viewerGetToken("/api/user/settings?arkimeRegressionUser=sac-test1", $test1Token);
    is($json->{startPage}, "arkime", "unknown startPage is ignored");
    is($json->{sessionDetailTab}, "tshark", "unknown sessionDetailTab is ignored");
    $json = viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-test1", '{"startPage":null,"sessionDetailTab":null}', $test1Token);
    is($json->{success}, 1, "unset startPage and sessionDetailTab succeeds");
    $response = $noRedirectUA->get("http://$ArkimeTest::host:8123/?arkimeRegressionUser=sac-test1");
    is($response->header('Location'), "sessions?arkimeRegressionUser=sac-test1", "/ redirects to sessions after startPage is unset");

# update user settings - a key omitted from the body is preserved (partial save must not wipe siblings)
    $json = viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-test1", '{"vuetifyCustomTheme":{"dark":false,"colors":{"primary":"#abcdef"}}}', $test1Token);
    is($json->{success}, 1, "re-set vuetifyCustomTheme object");
    $json = viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-test1", '{"vuetifyTheme":"arkime-dark"}', $test1Token);
    is($json->{success}, 1, "partial update of vuetifyTheme only");
    $json = viewerGetToken("/api/user/settings?arkimeRegressionUser=sac-test1", $test1Token);
    is($json->{vuetifyTheme}, "arkime-dark", "vuetifyTheme updated by partial save");
    eq_or_diff($json->{vuetifyCustomTheme}->{colors}->{primary}, "#abcdef", "omitted vuetifyCustomTheme preserved by partial save");

# update user settings - keys not on the allowlist are silently dropped
    $json = viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-test1", '{"notARealSetting":"nope"}', $test1Token);
    is($json->{success}, 1, "update with unknown key succeeds");
    $json = viewerGetToken("/api/user/settings?arkimeRegressionUser=sac-test1", $test1Token);
    ok(!exists $json->{notARealSetting}, "unknown setting key was dropped");

# non string theme is not stored
    my $prevTheme = viewerGetToken("/api/user/settings?arkimeRegressionUser=sac-test1", $test1Token)->{theme};
    foreach my $theme ('5', '["custom-theme:#000000"]', 'true') {
        $json = viewerPostToken("/api/user/settings?arkimeRegressionUser=sac-test1", "{\"theme\":$theme}", $test1Token);
        ok(!$json->{success}, "update user settings with theme $theme is refused");
        $json = viewerGetToken("/api/user/settings?arkimeRegressionUser=sac-test1", $test1Token);
        is($json->{theme}, $prevTheme, "theme $theme not stored");
    }

# Add User 2
    my $json = viewerPostToken2("/api/user", '{"userId": "sac-test2", "userName": "UserName2", "enabled":true, "password":"password"}', $token2);
    eq_or_diff($json, from_json('{"text": "User created successfully", "success": true, "i18n": "api.users.userCreated"}'));

    esGet("/_flush");
    esGet("/_refresh");
    # flush the cache on 1 since we created the user on 2
    viewerPost("/regressionTests/flushCache");
    my $test2pos = 3;
    my $test2Token = getTokenCookie('sac-test2');

    $users = viewerPost("/api/users", "");
    is (@{$users->{data}}, 5, "Check second add #1");
    eq_or_diff($users->{data}->[$test2pos], from_json('{"roles": [], "lastUsed": 0, "userId": "sac-test2", "expression": "", "headerAuthEnabled": false, "userName": "UserName2", "id": "sac-test2", "enabled": true, "webEnabled": false, "welcomeMsgNum": 0, "roleAssigners": []}', {relaxed => 1}), "Test User Add", { context => 3 });

    $users = viewerPost2("/api/users", "");
    is (@{$users->{data}}, 5, "Check second add #2");
    eq_or_diff($users->{data}->[$test2pos], from_json('{"roles": [], "lastUsed": 0, "userId": "sac-test2", "expression": "", "headerAuthEnabled": false, "userName": "UserName2", "id": "sac-test2", "enabled": true, "webEnabled": false, "welcomeMsgNum": 0, "roleAssigners": []}', {relaxed => 1}), "Test User Add", { context => 3 });

# Filter
    $users = viewerPost("/api/users", "filter=test");
    is (@{$users->{data}}, 2, "filter both");
    is ($users->{recordsTotal}, 5);
    is ($users->{recordsFiltered}, 2);

    $users = viewerPost("/api/users", "filter=sac-test1");
    is (@{$users->{data}}, 1, "filter one");
    is ($users->{recordsTotal}, 5);
    is ($users->{recordsFiltered}, 1);

# Filter by role (array field)
    $users = viewerPost("/api/users", "filter=arkimeUser");
    is (@{$users->{data}}, 2, "filter by role arkimeUser");
    is ($users->{recordsFiltered}, 2);

    $users = viewerPost("/api/users", "filter=usersAdmin");
    is (@{$users->{data}}, 2, "filter by role usersAdmin");
    is ($users->{recordsFiltered}, 2);

    $users = viewerPost("/api/users", "filter=nonExistentRole");
    is (@{$users->{data}}, 0, "filter by non-existent role");
    is ($users->{recordsFiltered}, 0);

# Filter by !role (users without that role)
    $users = viewerPost("/api/users", "filter=!arkimeUser");
    is (@{$users->{data}}, 3, "filter by !arkimeUser");
    is ($users->{recordsFiltered}, 3);

    $users = viewerPost("/api/users", "filter=!usersAdmin");
    is (@{$users->{data}}, 3, "filter by !usersAdmin");
    is ($users->{recordsFiltered}, 3);

    $users = viewerPost("/api/users", "filter=!nonExistentRole");
    is (@{$users->{data}}, 5, "filter by !non-existent role");
    is ($users->{recordsFiltered}, 5);

    $users = viewerPost("/api/users", "filter=!");
    is (@{$users->{data}}, 1, "filter by bare ! (users with no roles)");
    is ($users->{data}->[0]->{userId}, "sac-test2", "bare ! matches only sac-test2");

# users/min with noRoles and no filter (should not crash)
    $json = viewerPostToken("/api/users/min", "", $token);
    ok($json->{success}, "users/min with no filter succeeds");
    ok(@{$json->{data}} > 0, "users/min with no filter returns users");

# users/min with noRoles and a filter
    $json = viewerPostToken("/api/users/min", '{"filter":"sac-test1"}', $token);
    ok($json->{success}, "users/min with filter succeeds");
    is (@{$json->{data}}, 1, "users/min with filter returns one user");
    is ($json->{data}->[0]->{userId}, "sac-test1", "users/min filter matches sac-test1");

# start, length
    $users = viewerPost("/api/users", "start=0&length=2");
    is (@{$users->{data}}, 2, "start=0&length=2");
    is ($users->{recordsTotal}, 5);
    is ($users->{recordsFiltered}, 5);

    $users = viewerPost("/api/users", "start=1&length=2");
    is (@{$users->{data}}, 2, "start=1&length=2");
    is ($users->{recordsTotal}, 5);
    is ($users->{recordsFiltered}, 5);

    $users = viewerPost("/api/users", "start=0&length=1");
    is (@{$users->{data}}, 1, "start=0&length=1");
    is ($users->{recordsTotal}, 5);
    is ($users->{recordsFiltered}, 5);

    $users = viewerPost("/api/users", "start=666&length=100000");
    is (@{$users->{data}}, 0, "start=666&length=100000");
    is ($users->{recordsTotal}, 0);
    is ($users->{recordsFiltered}, 0);

# Update User Shared Server
    $json = viewerPostToken2("/api/user/sac-test2", '{"userName":"UserNameUpdated2", "enabled":true, "removeEnabled":false, "headerAuthEnabled":true, "expression":"foo", "emailSearch":true, "webEnabled":true, "roles": [], "packetSearch": false}', $token2);
    eq_or_diff($json, from_json('{"text": "User sac-test2 updated successfully", "success": true, "i18n": "api.users.userUpdated", "i18nParams": {"userId": "sac-test2"}}'));

    $users = viewerPost("/api/users", "");
    is (@{$users->{data}}, 5, "Check second Update #1");
    delete $users->{data}->[$test2pos]->{lastUsed};
    eq_or_diff($users->{data}->[$test2pos], from_json('{"roles": [], "userId": "sac-test2", "removeEnabled": false, "expression": "foo", "headerAuthEnabled": true, "userName": "UserNameUpdated2", "id": "sac-test2", "emailSearch": true, "enabled": true, "webEnabled": true, "packetSearch": false, "welcomeMsgNum": 0, "roleAssigners": []}', {relaxed => 1}), "Test User Update", { context => 3 });

    $users = viewerPost2("/api/users", "");
    is (@{$users->{data}}, 5, "Check second Update #2");
    delete $users->{data}->[$test2pos]->{lastUsed};
    eq_or_diff($users->{data}->[$test2pos], from_json('{"roles": [], "userId": "sac-test2", "removeEnabled": false, "expression": "foo", "headerAuthEnabled": true, "userName": "UserNameUpdated2", "id": "sac-test2", "emailSearch": true, "enabled": true, "webEnabled": true, "packetSearch": false, "welcomeMsgNum": 0, "roleAssigners": []}', {relaxed => 1}), "Test User Update", { context => 3 });

# Reverse settings
    $json = viewerPostToken2("/api/user/sac-test2", '{"userName":"UserNameUpdated3", "enabled":false, "removeEnabled":true, "headerAuthEnabled":false, "expression":"", "emailSearch":false, "webEnabled":false, "roles": [], "packetSearch": false}', $token2);
    eq_or_diff($json, from_json('{"text": "User sac-test2 updated successfully", "success": true, "i18n": "api.users.userUpdated", "i18nParams": {"userId": "sac-test2"}}'));

    $users = viewerPost("/api/users", "");
    is (@{$users->{data}}, 5, "Check second Update #1");
    delete $users->{data}->[$test2pos]->{lastUsed};
    eq_or_diff($users->{data}->[$test2pos], from_json('{"roles": [], "userId": "sac-test2", "removeEnabled": true, "expression": "", "headerAuthEnabled": false, "userName": "UserNameUpdated3", "id": "sac-test2", "emailSearch": false, "enabled": false, "webEnabled": false, "packetSearch": false, "welcomeMsgNum": 0, "roleAssigners": []}', {relaxed => 1}), "Test User Update", { context => 3 });

    $users = viewerPost2("/api/users", "");
    is (@{$users->{data}}, 5, "Check second Update #2");
    delete $users->{data}->[$test2pos]->{lastUsed};
    eq_or_diff($users->{data}->[$test2pos], from_json('{"roles": [], "userId": "sac-test2", "removeEnabled": true, "expression": "", "headerAuthEnabled": false, "userName": "UserNameUpdated3", "id": "sac-test2", "emailSearch": false, "enabled": false, "webEnabled": false, "packetSearch": false, "welcomeMsgNum": 0, "roleAssigners": []}', {relaxed => 1}), "Test User Update", { context => 3 });

# the user doc is parsed on every auth refresh, so table states are bounded
    my $big = "x" x (70 * 1024);
    my $stateInfo = viewerPostToken("/api/user/state/bigstate?arkimeRegressionUser=sac-test1", '{"a": "' . $big . '"}', $test1Token);
    is($stateInfo->{text}, "State too large", "state: too large rejected");
    is($stateInfo->{i18n}, "api.users.stateTooLarge", "state: too large key");

    # a throwaway user, filling its states up to the limit
    viewerPostToken("/api/user", '{"userId": "sac-statelimit", "userName": "statelimit", "enabled":true, "password":"password", "roles":["arkimeUser"]}', $token);
    my $limitToken = getTokenCookie('sac-statelimit');
    my $lastState;
    for (my $i = 0; $i <= 100; $i++) {
        $stateInfo = viewerPostToken("/api/user/state/limitstate$i?arkimeRegressionUser=sac-statelimit", '{"a": 1}', $limitToken);
        last if !$stateInfo->{success};
        $lastState = "limitstate$i";
    }
    is($stateInfo->{text}, "Too many states", "state: over the count limit rejected");
    $stateInfo = viewerPostToken("/api/user/state/$lastState?arkimeRegressionUser=sac-statelimit", '{"a": 2}', $limitToken);
    ok($stateInfo->{success}, "state: existing state still updates at the limit");

    # the whole user doc is capped too, not just each state
    viewerPostToken("/api/user", '{"userId": "sac-statesize", "userName": "statesize", "enabled":true, "password":"password", "roles":["arkimeUser"]}', $token);
    my $sizeToken = getTokenCookie('sac-statesize');
    my $chunk = "x" x (60 * 1024);
    for (my $i = 0; $i < 20; $i++) {
        $stateInfo = viewerPostToken("/api/user/state/sizestate$i?arkimeRegressionUser=sac-statesize", '{"a": "' . $chunk . '"}', $sizeToken);
        last if !$stateInfo->{success};
    }
    is($stateInfo->{text}, "Too much saved state", "state: whole user doc size capped");
    viewerDeleteToken("/api/user/sac-statesize", $token);
    viewerDeleteToken("/api/user/sac-statelimit", $token);

# Current
    my $info = viewerGet("/api/user?arkimeRegressionUser=sac-test1");
    ok(!exists $info->{passStore}, "current: no passtore");

# Page config tests, layouts are shareables now so config only carries state
    $info = viewerGetToken("/api/user/config/sessions?arkimeRegressionUser=sac-test1", $test1Token);
    ok(exists $info->{tableState}, "sessions config has tableState");
    ok(!exists $info->{colConfigs}, "sessions config no longer has colConfigs");
    ok(!exists $info->{infoConfigs}, "sessions config no longer has infoConfigs");

    $info = viewerGetToken("/api/user/config/spiview?arkimeRegressionUser=sac-test1", $test1Token);
    ok(exists $info->{spiviewFields}, "spiview config has spiviewFields");
    ok(!exists $info->{fieldConfigs}, "spiview config no longer has fieldConfigs");

    $info = viewerGetToken("/api/user/config/badpage?arkimeRegressionUser=sac-test1", $test1Token);
    ok(!$info->{success}, "unsupported page returns error");

# Messages
    $info = viewerPutToken("/api/user/sac-test1/acknowledge", '{"msgNum":2}', $token2);
    ok(!$info->{success}, "can't update welcome message number for another user");

    $info = viewerPutToken("/api/user/sac-test1/acknowledge?arkimeRegressionUser=sac-test1", '{}', $test1Token);
    is($info->{success}, 0, "message number required");
    is($info->{i18n}, "api.users.messageNumberRequired", "message number required i18n");

    $info = viewerPutToken("/api/user/sac-test1/acknowledge?arkimeRegressionUser=sac-test1", '{"msgNum":"foo"}', $test1Token);
    is($info->{success}, 0, "welcomeMsgNum not integer");
    is($info->{i18n}, "api.users.welcomeMsgNumNotInteger", "welcomeMsgNum not integer i18n");

    $info = viewerPutToken("/api/user/sac-test1/acknowledge?arkimeRegressionUser=sac-test1", '{"msgNum":2}', $test1Token);
    ok($info->{success}, "update welcome message number");

    $info = viewerGet("/api/user?arkimeRegressionUser=sac-test1");
    eq_or_diff($info->{welcomeMsgNum}, 2, "welcome message number is correct");

# Help notes
    $info = viewerPutToken("/api/user/sac-test1/acknowledge", '{"noteId":"sessions"}', $token2);
    ok(!$info->{success}, "can't dismiss help note for another user");

    $info = viewerPutToken("/api/user/sac-test1/acknowledge?arkimeRegressionUser=sac-test1", '{"noteId":"BAD ID!"}', $test1Token);
    is($info->{success}, 0, "invalid note id rejected");
    is($info->{i18n}, "api.users.invalidNoteId", "invalid note id i18n");

    $info = viewerPutToken("/api/user/sac-test1/acknowledge?arkimeRegressionUser=sac-test1", '{"noteId":123}', $test1Token);
    is($info->{success}, 0, "numeric note id rejected");
    is($info->{i18n}, "api.users.invalidNoteId", "numeric note id i18n");

    $info = viewerPutToken("/api/user/sac-test1/acknowledge?arkimeRegressionUser=sac-test1", '{"noteId":"sessions"}', $test1Token);
    ok($info->{success}, "dismiss help note");

    $info = viewerGet("/api/user?arkimeRegressionUser=sac-test1");
    eq_or_diff($info->{dismissedHelpNotes}, from_json('["sessions"]'), "dismissed help notes contains sessions");

    $info = viewerPutToken("/api/user/sac-test1/acknowledge?arkimeRegressionUser=sac-test1", '{"noteId":"sessions"}', $test1Token);
    ok($info->{success}, "dismiss help note repeat");

    $info = viewerGet("/api/user?arkimeRegressionUser=sac-test1");
    eq_or_diff($info->{dismissedHelpNotes}, from_json('["sessions"]'), "dismissed help notes deduped");

    $info = viewerPutToken("/api/user/sac-test1/acknowledge?arkimeRegressionUser=sac-test1", '{"noteId":"v7"}', $test1Token);
    ok($info->{success}, "dismiss help note with digit id");

    # users schema has the field (db version 87)
    SKIP: {
        skip "users aren't in OpenSearch/Elasticsearch", 1 if $ArkimeTest::noEs;
    $info = esGet("/tests_users_v30/_mapping");
    is($info->{tests_users_v30}->{mappings}->{properties}->{dismissedHelpNotes}->{type}, "keyword", "users mapping has dismissedHelpNotes keyword");
    }

    # note id length boundary
    my $noteId32 = 'a' x 32;
    $info = viewerPutToken("/api/user/sac-test1/acknowledge?arkimeRegressionUser=sac-test1", qq({"noteId":"$noteId32"}), $test1Token);
    ok($info->{success}, "32 char note id accepted");

    my $noteId33 = 'a' x 33;
    $info = viewerPutToken("/api/user/sac-test1/acknowledge?arkimeRegressionUser=sac-test1", qq({"noteId":"$noteId33"}), $test1Token);
    is($info->{success}, 0, "33 char note id rejected");
    is($info->{i18n}, "api.users.invalidNoteId", "33 char note id i18n");

    # noteId wins when both noteId and msgNum are sent
    $info = viewerPutToken("/api/user/sac-test1/acknowledge?arkimeRegressionUser=sac-test1", '{"msgNum":1,"noteId":"both"}', $test1Token);
    is($info->{i18n}, "api.users.dismissedNote", "noteId takes precedence over msgNum");

    $info = viewerGet("/api/user?arkimeRegressionUser=sac-test1");
    eq_or_diff($info->{welcomeMsgNum}, 2, "msgNum ignored when noteId present");

    # fill to the 50 entry cap (array already has sessions, v7, a x32, both)
    for my $i (1..46) {
        viewerPutToken("/api/user/sac-test1/acknowledge?arkimeRegressionUser=sac-test1", qq({"noteId":"fill$i"}), $test1Token);
    }
    $info = viewerGet("/api/user?arkimeRegressionUser=sac-test1");
    is(scalar @{$info->{dismissedHelpNotes}}, 50, "dismissed help notes at cap");

    $info = viewerPutToken("/api/user/sac-test1/acknowledge?arkimeRegressionUser=sac-test1", '{"noteId":"overflow"}', $test1Token);
    is($info->{success}, 0, "note dismissal rejected at cap");
    is($info->{i18n}, "api.users.tooManyDismissedNotes", "too many dismissed notes i18n");

    $info = viewerPutToken("/api/user/sac-test1/acknowledge?arkimeRegressionUser=sac-test1", '{"noteId":"all"}', $test1Token);
    ok($info->{success}, "dismiss all bypasses the cap");

    $info = viewerGet("/api/user?arkimeRegressionUser=sac-test1");
    is(scalar @{$info->{dismissedHelpNotes}}, 51, "all added past the cap");
    ok((grep { $_ eq "all" } @{$info->{dismissedHelpNotes}}), "dismissed help notes contains all");

# user time limit
    $json = viewerPostToken("/api/user/sac-test2", '{"timeLimit":"72", "roles": ["arkimeUser"]}', $token);
    eq_or_diff($json, from_json('{"text": "User sac-test2 updated successfully", "success": true, "i18n": "api.users.userUpdated", "i18nParams": {"userId": "sac-test2"}}'));

    $users = viewerPost("/api/users", "");
    eq_or_diff($users->{data}->[$test2pos]->{timeLimit}, 72, "time limit updated");
    $json = viewerGet("/sessions.json?arkimeRegressionUser=sac-test2&date=-1");
    eq_or_diff($json->{error}, "User time limit (72 hours) exceeded", "user can't exceed their time limit");

    $json = viewerPostToken("/api/user/sac-test2", '{"timeLimit":{"toString":1,"valueOf":1}, "roles": ["arkimeUser"]}', $token);
    eq_or_diff($json, from_json('{"text": "timeLimit must be a non-negative integer", "success": false, "i18n": "api.users.timeLimitInvalid"}'), "object time limit refused");
    $json = viewerGet("/api/sessions?arkimeRegressionUser=sac-test2&date=72");
    is (exists $json->{data}, 1, "user can make a query within their time range");

    # leaving out timeLimit and emailSearch removes them, so they come from the roles again
    $json = viewerPostToken("/api/user/sac-test2", '{"roles": ["arkimeUser"], "emailSearch": true}', $token);
    $users = viewerPost("/api/users", "");
    ok(!exists $users->{data}->[$test2pos]->{timeLimit}, "left out time limit removed");
    is($users->{data}->[$test2pos]->{emailSearch}, 1, "emailSearch set");
    $json = viewerPostToken("/api/user/sac-test2", '{"timeLimit":"72", "roles": ["arkimeUser"]}', $token);
    $users = viewerPost("/api/users", "");
    ok(!exists $users->{data}->[$test2pos]->{emailSearch}, "left out emailSearch removed");

# valueActions tests
    $json = viewerGet("/api/valueactions?arkimeRegressionUser=sac-test1");
    eq_or_diff($json->{reverseDNS}, from_json('{"url": "api/reversedns?ip=%TEXT%", "name": "Get Reverse DNS", "actionType": "fetch", "category": "ip"}'), 'sac-test1 valueActions');
    eq_or_diff($json->{USERTEST}, from_json('{"url": "https://example.com", "name": "usertest", "category": "url"}'), 'sac-test1 valueActions');

    # not web enabled
    $json = viewerGet("/api/valueactions?arkimeRegressionUser=sac-test2");
    eq_or_diff($json, from_json('{"text": "You do not have permission to access this resource", "success": false, "i18n": "api.users.noPermission"}'), 'sac-test2 valueActions');

    $json = viewerGet("/api/valueactions?arkimeRegressionUser=test100");
    ok(! exists $json->{USERTEST});

    $json = viewerGet("/api/valueactions?arkimeRegressionUser=test101");
    ok(! exists $json->{USERTEST});

# fieldActions tests
    $json = viewerGet("/api/fieldActions?arkimeRegressionUser=sac-test1");
    eq_or_diff($json->{ASDF}, from_json('{"url": "https://www.asdf.com?expression=%EXPRESSION%&date=%DATE%&field=%FIELD%&dbField=%DBFIELD%", "name": "Field Action %FIELDNAME%!", "category": "ip"}'), 'fetches field actions');

    # not web enabled
    $json = viewerGet("/api/fieldActions?arkimeRegressionUser=sac-test2");
    eq_or_diff($json, from_json('{"text": "You do not have permission to access this resource", "success": false, "i18n": "api.users.noPermission"}'), 'user cannot access field action');

    # not a user:
    $json = viewerGet("/api/fieldActions?arkimeRegressionUser=test100");
    eq_or_diff($json, from_json('{"ALLTESTWISE":{"url":"http://www.example.com","all":true,"name":"AllWiseTest"},"ALLTEST":{"name":"All Field Action %FIELDNAME%!","url":"https://www.asdf.com?expression=%EXPRESSION%&date=%DATE%&field=%FIELD%&dbField=%DBFIELD%","all":true}}'), 'not a fieldActions user:');

    # notUser:
    $json = viewerGet("/api/fieldActions?arkimeRegressionUser=test101");
    eq_or_diff($json, from_json('{"ALLTEST":{"url":"https://www.asdf.com?expression=%EXPRESSION%&date=%DATE%&field=%FIELD%&dbField=%DBFIELD%","all":true,"name":"All Field Action %FIELDNAME%!"},"ALLTESTWISE":{"url":"http://www.example.com","all":true,"name":"AllWiseTest"}}'), 'notUser fieldActions');

# reverseDNS tests
    my $txt = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/reversedns?ip=thisisnotanip")->content;
    is($txt, "reverse error", "reversedns returns error for invalid IP");
    $txt = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/reversedns")->content;
    is($txt, "reverse error", "reversedns returns error for missing IP");
    $txt = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/reversedns?ip=1.1.1.1")->content;
    is($txt, "one.one.one.one", "reversedns returns one.one.one.one for 1.1.1.1");

# state tests
    $json = viewerPostToken("/api/user/state/state1?arkimeRegressionUser=sac-test1", '{"order":"test","visibleHeaders":["firstPacket","lastPacket","src","srcPort","dst","dstPort","totPackets","dbby","node"]}', $test1Token);
    ok($json->{success}, "state create success");
    $json = viewerPostToken("/api/user/state/state1?arkimeRegressionUser=sac-test1", '{"order":[["firstPacket","asc"]],"visibleHeaders":["firstPacket","lastPacket"]}', $test1Token);
    ok($json->{success}, "state update success");
    $json = viewerGetToken("/api/user/state/state1?arkimeRegressionUser=sac-test1", $test1Token);
    eq_or_diff($json->{order}, from_json('[["firstPacket","asc"]]'), "share fetch success");
    eq_or_diff($json->{visibleHeaders}, from_json('["firstPacket","lastPacket"]'), "share fetch success");

# roles
    $json = viewerPostToken("/api/user", '{"userId": "role:sac-test1", "userName": "UserName", "enabled":true, "roles":"bad"}', $token);
    eq_or_diff($json, from_json('{"text": "Roles field must be an array of strings", "success": false, "i18n": "api.users.rolesMustBeArray"}'));

    $json = viewerPostToken("/api/user", '{"userId": "role:sac-test1", "userName": "UserName", "enabled":true, "roles":[false]}', $token);
    eq_or_diff($json, from_json('{"text": "Roles field must be an array of strings", "success": false, "i18n": "api.users.rolesMustBeArray"}'));

    $json = viewerPostToken("/api/user", '{"userId": "role:sac-test1", "userName": "UserName", "enabled":true, "roles": ["role:sac-test1"]}', $token);
    eq_or_diff($json, from_json('{"text": "Can\'t have circular role dependencies", "success": false, "i18n": "api.users.circularRoles"}'));

    $json = viewerPostToken("/api/user", '{"userId": "role:sac-test1", "userName": "UserName", "enabled":true}', $token);
    eq_or_diff($json, from_json('{"text": "Role created successfully", "success": true, "i18n": "api.users.roleCreated"}'));

    $json = viewerPostToken("/api/user", '{"userId": "role:sac-test2", "userName": "UserName", "enabled":true, "roles":["role:sac-test1", "superAdmin"]}', $token);
    eq_or_diff($json, from_json('{"text": "User defined roles can\'t have superAdmin", "success": false, "i18n": "api.users.roleNoSuperAdmin"}'));

    $json = viewerPostToken("/api/user", '{"userId": "role:sac-test2", "userName": "UserName", "enabled":true, "roles":["role:sac-test1", "usersAdmin"]}', $token);
    eq_or_diff($json, from_json('{"text": "User defined roles can\'t have a system Admin role", "success": false, "i18n": "api.users.roleNoSystemAdmin"}'));

    $json = viewerPostToken("/api/user", '{"userId": "role:sac-test2", "userName": "UserName", "enabled":true, "roles":["role:sac-test1"]}', $token);
    eq_or_diff($json, from_json('{"text": "Role created successfully", "success": true, "i18n": "api.users.roleCreated"}'));

    $json = viewerPost("/api/users?arkimeRegressionUser=role:sac-test1", "");
    eq_or_diff($json, from_json('{"text": "Cannot authenticate with role", "success": false}'));

# role tests
    $json = viewerPostToken("/api/user/role:sac-test1", '{"roles":["superAdmin"]}', $token);
    eq_or_diff($json, from_json('{"text": "User defined roles can\'t have superAdmin", "success": false, "i18n": "api.users.roleNoSuperAdmin"}'));

    $json = viewerPostToken("/api/user/role:sac-test1", '{"roles":["usersAdmin"]}', $token);
    eq_or_diff($json, from_json('{"text": "User defined roles can\'t have a system Admin role", "success": false, "i18n": "api.users.roleNoSystemAdmin"}'));

    $json = viewerPostToken("/api/user/role:sac-test1", '{"roles":"usersAdmin"}', $token);
    eq_or_diff($json, from_json('{"text": "Roles field must be an array of strings", "success": false, "i18n": "api.users.rolesMustBeArray"}'));

    $json = viewerPostToken("/api/user/role:sac-test1", '{"roles":[false]}', $token);
    eq_or_diff($json, from_json('{"text": "Roles field must be an array of strings", "success": false, "i18n": "api.users.rolesMustBeArray"}'));

    $json = viewerPostToken("/api/user/role:sac-test1", '{"roles":["role:sac-test1"]}', $token);
    eq_or_diff($json, from_json('{"text": "Can\'t have circular role dependencies", "success": false, "i18n": "api.users.circularRoles"}'));

    $json = viewerPostToken("/api/user/role:sac-test1", '{"userName": "sac-test1", "enabled":true, "password":"password", "roles": ["arkimeUser","user"]}', $token);
    eq_or_diff($json, from_json('{"text": "User roles must be system roles or start with \"role:\"", "success": false, "i18n": "api.users.rolesMustBeSystemOrRole"}'));

    $json = viewerPostToken("/api/user", '{"userId": "asdf", "userName": "asdf", "enabled":true, "password":"password", "roles":["role:sac-test1","user"]}', $token);
    eq_or_diff($json, from_json('{"text": "User roles must be system roles or start with \"role:\"", "success": false, "i18n": "api.users.rolesMustBeSystemOrRole"}'));

# role assigner
    $json = viewerPostToken("/api/user/role:sac-test1", '{"userName": "UserName", "enabled":true, "roleAssigners": "foo"}', $token);
    eq_or_diff($json, from_json('{"text": "roleAssigners field must be an array of strings", "success": false, "i18n": "api.users.roleAssignersMustBeArray"}'));

    $json = viewerPostToken("/api/user/role:sac-test1", '{"userName": "UserName", "enabled":true, "roleAssigners": [false]}', $token);
    eq_or_diff($json, from_json('{"text": "roleAssigners field must be an array of strings", "success": false, "i18n": "api.users.roleAssignersMustBeArray"}'));

    $json = viewerPostToken("/api/user/role:sac-test1", '{"userName": "UserName", "enabled":true, "roleAssigners": ["sac-test1"]}', $token);
    eq_or_diff($json, from_json('{"text": "User role:sac-test1 updated successfully", "success": true, "i18n": "api.users.userUpdated", "i18nParams": {"userId": "role:sac-test1"}}'));

    $json = viewerPost("/api/users", "filter=role:sac-test1");
    eq_or_diff($json->{data}->[0]->{roleAssigners}, from_json('["sac-test1"]'));

    # no roleId - sac-test1 is a usersAdmin so can list every user
    $json = viewerPostToken("/api/users/min?arkimeRegressionUser=sac-test1", "", $test1Token);
    eq_or_diff($json, from_json('{"data":[{"userName":"","userId":"anonymous"},{"userId":"notadmin","userName":""},{"userName":"UserNameUpdated","userId":"sac-test1"},{"userName":"UserNameUpdated3","userId":"sac-test2"},{"userName":"","userId":"superAdmin"},{"userId":"test100","userName":""},{"userName":"","userId":"test101"}],"success":true}'));

    # yes - hasRole
    $json = viewerPostToken("/api/users/min?arkimeRegressionUser=sac-test1", '{"roleId": "role:sac-test1"}', $test1Token);
    eq_or_diff($json, from_json('{"data":[{"userName":"","hasRole":false,"userId":"anonymous"},{"userName":"","userId":"notadmin","hasRole":false},{"userId":"sac-test1","hasRole":false,"userName":"UserNameUpdated"},{"hasRole":false,"userId":"sac-test2","userName":"UserNameUpdated3"},{"userName":"","hasRole":false,"userId":"superAdmin"},{"userName":"","hasRole":false,"userId":"test100"},{"userName":"","userId":"test101","hasRole":false}],"success":true}'));

    # no - hasRole
    # no roleId - sac-test2 isn't a usersAdmin so can't list every user
    $json = viewerPostToken("/api/users/min?arkimeRegressionUser=sac-test2", "", $test2Token);
    eq_or_diff($json, from_json('{"text": "You do not have permission to access this resource","success":false, "i18n": "api.users.noPermission"}'));

    $json = viewerPostToken("/api/users/min?arkimeRegressionUser=sac-test2", '{"roleId": "role:sac-test1"}', $test2Token);
    eq_or_diff($json, from_json('{"text": "You do not have permission to access this resource","success":false, "i18n": "api.users.noPermission"}'));

    $json = viewerPostToken("/api/users/min?arkimeRegressionUser=sac-test2", '{"roleId": {"toString":1,"valueOf":1}}', $test2Token);
    eq_or_diff($json, from_json('{"text": "You do not have permission to access this resource","success":false, "i18n": "api.users.noPermission"}'), "object roleId refused");

    # a roleAssigner that isn't a usersAdmin can still list users with their roleId
    $json = viewerPostToken("/api/user/role:sac-test1", '{"userName": "UserName", "enabled":true, "roleAssigners": ["sac-test1", "sac-test2"]}', $token);
    eq_or_diff($json, from_json('{"text": "User role:sac-test1 updated successfully", "success": true, "i18n": "api.users.userUpdated", "i18nParams": {"userId": "role:sac-test1"}}'));

    $json = viewerPostToken("/api/users/min?arkimeRegressionUser=sac-test2", '{"roleId": "role:sac-test1"}', $test2Token);
    is ($json->{success}, 1, "roleAssigner users/min with roleId succeeds");
    is (scalar(grep { $_->{userId} eq "sac-test1" && exists $_->{hasRole} } @{$json->{data}}), 1, "roleAssigner users/min returns hasRole");

    # a roleAssigner that isn't a usersAdmin can't nest roles, that reaches every holder of the target role
    $json = viewerPostToken("/api/user/role:sac-test1/assignment?arkimeRegressionUser=sac-test2", '{"roleId": "role:sac-test1", "newRoleState": true}', $test2Token);
    eq_or_diff($json, from_json('{"text": "Only a usersAdmin can change the roles of a role","success":false, "i18n": "api.users.roleRolesNeedUsersAdmin"}'), "roleAssigner can't change a role's roles");

    $json = viewerPostToken("/api/users/min?arkimeRegressionUser=sac-test2", "", $test2Token);
    eq_or_diff($json, from_json('{"text": "You do not have permission to access this resource","success":false, "i18n": "api.users.noPermission"}'));

    $json = viewerPostToken("/api/user/role:sac-test1", '{"userName": "UserName", "enabled":true, "roleAssigners": ["sac-test1"]}', $token);
    eq_or_diff($json, from_json('{"text": "User role:sac-test1 updated successfully", "success": true, "i18n": "api.users.userUpdated", "i18nParams": {"userId": "role:sac-test1"}}'));

    $json = viewerPostToken("/api/user/sac-test1/assignment?arkimeRegressionUser=sac-test1", '{"roleId": "role:sac-test1", "newRoleState": true}', $test1Token);
    eq_or_diff($json, from_json('{"text": "User sac-test1\'s role role:sac-test1 updated successfully","success":true, "i18n": "api.users.userRoleUpdated", "i18nParams": {"userId": "sac-test1", "roleId": "role:sac-test1"}}'));

    $json = viewerPostToken("/api/user/sac-test1/assignment?arkimeRegressionUser=sac-test1", '{"roleId": "role:sac-test1", "newRoleState": true}', $test1Token);

    $json = viewerPostToken("/api/user/sac-test1/assignment?arkimeRegressionUser=sac-test1", '{"roleId": "role:sac-test1", "newRoleState": false}', $test1Token);
    eq_or_diff($json, from_json('{"text": "User sac-test1\'s role role:sac-test1 updated successfully","success":true, "i18n": "api.users.userRoleUpdated", "i18nParams": {"userId": "sac-test1", "roleId": "role:sac-test1"}}'));

    $json = viewerPostToken("/api/user/sac-test1/assignment?arkimeRegressionUser=sac-test1", '{"roleId": "role:sac-test1", "newRoleState": false}', $test1Token);
    eq_or_diff($json, from_json('{"text": "Can not remove a role that the user does not have","success":false, "i18n": "api.users.roleNotAssigned"}'));

    $json = viewerPostToken("/api/user/sac-test1/assignment?arkimeRegressionUser=sac-test1", '{"roleId": "role:sac-test1", "newRoleState": "true"}', $test1Token);
    eq_or_diff($json, from_json('{"text": "Missing boolean newRoleState","success":false, "i18n": "api.users.missingNewRoleState"}'));

    $json = viewerPostToken("/api/user/sac-test1/assignment?arkimeRegressionUser=sac-test1", '{"roleId": "role:unknown", "newRoleState": true}', $test1Token);
    eq_or_diff($json, from_json('{"text": "You do not have permission to access this resource","success":false, "i18n": "api.users.noPermission"}'));

    $json = viewerPostToken("/api/user/sac-test1/assignment?arkimeRegressionUser=sac-test1", '{"roleId": false, "newRoleState": true}', $test1Token);
    eq_or_diff($json, from_json('{"text": "You do not have permission to access this resource","success":false, "i18n": "api.users.noPermission"}'));

    $json = viewerPostToken("/api/user/role:sac-test1/assignment?arkimeRegressionUser=sac-test1", '{"roleId": "role:sac-test1", "newRoleState": true}', $test1Token);
    eq_or_diff($json, from_json('{"text": "Can\'t have circular role dependencies","success":false, "i18n": "api.users.circularRoles"}'));

# circular through a role that did not exist when it was used
    $json = viewerPostToken("/api/user", '{"userId": "role:sac-circle1", "userName": "UserName", "enabled":true, "roles":["role:sac-circle2"]}', $token);
    is ($json->{success}, 1, "role with a role that does not exist yet");
    $json = viewerPostToken("/api/user", '{"userId": "role:sac-circle2", "userName": "UserName", "enabled":true, "roles":["role:sac-circle1"]}', $token);
    eq_or_diff($json, from_json('{"text": "Can\'t have circular role dependencies", "success": false, "i18n": "api.users.circularRoles"}'));
    $json = viewerDeleteToken("/api/user/role:sac-circle1", $token);
    is ($json->{success}, 1, "role deleted");

# circular through a disabled role
    $json = viewerPostToken("/api/user", '{"userId": "role:sac-test3", "userName": "UserName", "enabled":false, "roles":["role:sac-test1"], "roleAssigners": ["sac-test1"]}', $token);
    eq_or_diff($json, from_json('{"text": "Role created successfully", "success": true, "i18n": "api.users.roleCreated"}'));

    $json = viewerPostToken("/api/user/role:sac-test1", '{"roles":["role:sac-test3"]}', $token);
    eq_or_diff($json, from_json('{"text": "Can\'t have circular role dependencies", "success": false, "i18n": "api.users.circularRoles"}'));

    $json = viewerPostToken("/api/user/role:sac-test1/assignment?arkimeRegressionUser=sac-test1", '{"roleId": "role:sac-test3", "newRoleState": true}', $test1Token);
    eq_or_diff($json, from_json('{"text": "Can\'t have circular role dependencies","success":false, "i18n": "api.users.circularRoles"}'));

    $json = viewerDeleteToken("/api/user/role:sac-test3", $token);

# csv
    my $csv = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8123/api/users.csv", Content => "")->content;
    $csv =~ s/\r//g;
    eq_or_diff ($csv, 'userId,userName,enabled,webEnabled,headerAuthEnabled,roles,emailSearch,removeEnabled,packetSearch,hideStats,hideFiles,hidePcap,disablePcapDownload,disableCron,hideDetections,hideFeatherprint,expression,timeLimit
anonymous,,true,true,false,"arkimeAdmin, cont3xtUser, dbAdmin, parliamentUser, usersAdmin, wiseUser",true,true,true,,,,,,,,,
notadmin,,true,true,false,"arkimeUser, cont3xtUser, parliamentUser, wiseUser",true,true,true,,,,,,,,,
role:sac-test1,UserName,true,false,false,"",,,,,,,,,,,,
role:sac-test2,UserName,true,false,false,"role:sac-test1",,,,,,,,,,,,
sac-test1,UserNameUpdated,false,true,true,"usersAdmin, arkimeUser",true,true,false,,,,,,,,foo,
sac-test2,UserNameUpdated3,false,false,false,"arkimeUser",,,,,,,,,,,,72
superAdmin,,true,true,false,"superAdmin",true,true,true,,,,,,,,,
test100,,true,true,false,"arkimeUser, cont3xtUser, parliamentUser, wiseUser",true,true,true,,,,,,,,,
test101,,true,true,false,"arkimeUser, cont3xtUser, parliamentUser, wiseUser",true,true,true,,,,,,,,,
', "CSV Users 2");

# Filter by !role works for user-defined roles (stored with role: prefix), with or without the prefix
    $users = viewerPost("/api/users", "filter=!role:sac-test1");
    is (@{$users->{data}}, 8, "filter by !role:sac-test1 excludes role:sac-test2");
    is ($users->{recordsFiltered}, 8);

    $users = viewerPost("/api/users", "filter=!sac-test1");
    is (@{$users->{data}}, 8, "filter by !sac-test1 without role: prefix");
    is ($users->{recordsFiltered}, 8);

# Delete Users
    $json = viewerDeleteToken("/api/user/notadmin", $token);
    $json = viewerDeleteToken("/api/user/sac-test1", $token);
    $json = viewerDeleteToken("/api/user/sac-test2", $token);
    $json = viewerDeleteToken("/api/user/role:sac-test1", $token);
    $json = viewerDeleteToken("/api/user/role:sac-test2", $token);
    esGet("/_refresh");
    $users = viewerPost("/api/users", "");
    is ($users->{data}->[1]->{userId}, "superAdmin", "Removed user #1");
    $users = viewerPost2("/api/users", "");
    is ($users->{data}->[1]->{userId}, "superAdmin", "Removed user #2");

#####
# Roles Tests - Some of these are repeats
addUser("-n testuser testsuperadmin testsuperadmin testsuperadmin --roles superAdmin");
addUser("-n testuser testusersadmin testusersadmin testusersadmin --roles usersAdmin,cont3xtAdmin,arkimeUser");
addUser("-n testuser testarkimeadmin testarkimeadmin testarkimeadmin --roles arkimeAdmin");
addUser("-n testuser testcont3xtadmin testcont3xtadmin testcont3xtadmin --roles cont3xtAdmin,arkimeUser");
addUser("-n testuser testuser testuser testuser");

my $tuToken = getTokenCookie('testuser');
my $saToken = getTokenCookie('testsuperadmin');
my $uaToken = getTokenCookie('testusersadmin');

# acting on another user's settings needs both usersAdmin and arkimeAdmin
    $json = viewerGet("/api/views?userId=testuser&arkimeRegressionUser=testusersadmin");
    is($json->{i18n}, "api.viewer.needAdminPrivileges", "usersAdmin without arkimeAdmin can't act as another user");

# Password changing - by user
    $json = viewerPostToken('/api/user/password?arkimeRegressionUser=testuser', '{"newPassword": "wrong"}', $tuToken);
    eq_or_diff($json, from_json('{"text": "Password mismatch", "success": false, "i18n": "api.users.passwordMismatch"}'));

    $json = viewerPostToken('/api/user/password?arkimeRegressionUser=testuser', '{"currentPassword": "wrong", "newPassword": "wrong"}', $tuToken);
    eq_or_diff($json, from_json('{"text": "Password mismatch", "success": false, "i18n": "api.users.passwordMismatch"}'));

    $json = viewerPostToken('/api/user/password?arkimeRegressionUser=testuser', '{"currentPassword": {"toString":1,"valueOf":1}, "newPassword": "wrong"}', $tuToken);
    eq_or_diff($json, from_json('{"text": "Password mismatch", "success": false, "i18n": "api.users.passwordMismatch"}'), "object currentPassword refused");

    $json = viewerPostToken('/api/user/password?arkimeRegressionUser=testuser', '{"currentPassword": "testuser"}', $tuToken);
    eq_or_diff($json, from_json('{"text": "New password needs to be at least 3 characters", "success": false, "i18n": "api.users.newPasswordTooShort"}'));

    $json = viewerPostToken('/api/user/password?arkimeRegressionUser=testuser', '{"currentPassword": "testuser", "newPassword": "testuserpass"}', $tuToken);
    eq_or_diff($json, from_json('{"text": "Changed password successfully", "success": true, "i18n": "api.users.passwordChanged"}'));

# Password changing - by usersAdmin
    $json = viewerPostToken('/api/user/password?arkimeRegressionUser=testusersadmin&userId=testuser', '{"newPassword": "sac-test1"}', $uaToken);
    eq_or_diff($json, from_json('{"text": "Changed password successfully", "success": true, "i18n": "api.users.passwordChanged"}'));

    $json = viewerPostToken('/api/user/password?arkimeRegressionUser=testusersadmin&userId=testarkimeadmin', '{"newPassword": "sac-test2"}', $uaToken);
    eq_or_diff($json, from_json('{"text": "Not allowed to change arkimeAdmin password", "success": false, "i18n": "api.users.notAllowedChangePassword", "i18nParams": {"role": "arkimeAdmin"}}'));

    # nor delete them, the userId could then be recreated with a password of our choosing
    $json = viewerDeleteToken('/api/user/testarkimeadmin?arkimeRegressionUser=testusersadmin', $uaToken);
    eq_or_diff($json, from_json('{"text": "Not allowed to delete arkimeAdmin", "success": false, "i18n": "api.users.notAllowedDelete", "i18nParams": {"role": "arkimeAdmin"}}'));

    $json = viewerPostToken('/api/user/password?arkimeRegressionUser=testusersadmin&userId=testcont3xtadmin', '{"newPassword": "test3"}', $uaToken);
    eq_or_diff($json, from_json('{"text": "Changed password successfully", "success": true, "i18n": "api.users.passwordChanged"}'));

# Password changing - your own always needs the current one, even as an admin
    $json = viewerPostToken('/api/user/password?arkimeRegressionUser=testusersadmin', '{"newPassword": "testusersadmin"}', $uaToken);
    eq_or_diff($json, from_json('{"text": "Password mismatch", "success": false, "i18n": "api.users.passwordMismatch"}'));

    $json = viewerPostToken('/api/user/password?arkimeRegressionUser=testusersadmin&userId=testusersadmin', '{"newPassword": "testusersadmin"}', $uaToken);
    eq_or_diff($json, from_json('{"text": "Password mismatch", "success": false, "i18n": "api.users.passwordMismatch"}'));

    $json = viewerPostToken('/api/user/password?arkimeRegressionUser=testusersadmin', '{"currentPassword": "testusersadmin", "newPassword": "testusersadmin"}', $uaToken);
    eq_or_diff($json, from_json('{"text": "Changed password successfully", "success": true, "i18n": "api.users.passwordChanged"}'));

    $json = viewerPostToken('/api/user/password?arkimeRegressionUser=testsuperadmin', '{"newPassword": "testsuperadmin"}', $saToken);
    eq_or_diff($json, from_json('{"text": "Password mismatch", "success": false, "i18n": "api.users.passwordMismatch"}'));

# superAdmins are only granted or restricted by their own record, a role just makes them a member
    $json = viewerPostToken('/api/user?arkimeRegressionUser=testsuperadmin', '{"userId": "role:sac-restrict", "userName": "Restrict", "enabled":true, "emailSearch":true, "removeEnabled":true, "hidePcap":true, "timeLimit":24, "roleAssigners":["testusersadmin"]}', $saToken);
    eq_or_diff($json, from_json('{"text": "Role created successfully", "success": true, "i18n": "api.users.roleCreated"}'));
    $json = viewerPostToken('/api/user?arkimeRegressionUser=testsuperadmin', '{"userId": "sac-sa2", "userName": "sa2", "enabled":true, "webEnabled":true, "password":"sac-sa2", "roles":["superAdmin", "role:sac-restrict"]}', $saToken);
    eq_or_diff($json, from_json('{"text": "User created successfully", "success": true, "i18n": "api.users.userCreated"}'));
    $json = viewerPostToken('/api/user?arkimeRegressionUser=testsuperadmin', '{"userId": "sac-ru", "userName": "ru", "enabled":true, "webEnabled":true, "password":"sac-ru", "roles":["arkimeUser"]}', $saToken);
    eq_or_diff($json, from_json('{"text": "User created successfully", "success": true, "i18n": "api.users.userCreated"}'));

    $json = viewerPostToken('/api/user/sac-sa2/assignment?arkimeRegressionUser=testusersadmin', '{"roleId": "role:sac-restrict", "newRoleState": false}', $uaToken);
    eq_or_diff($json, from_json('{"text": "Not allowed to change roles for superAdmin", "success": false, "i18n": "api.users.notAllowedChangeRoles", "i18nParams": {"role": "superAdmin"}}'));
    $json = viewerPostToken('/api/user/sac-ru/assignment?arkimeRegressionUser=testusersadmin', '{"roleId": "role:sac-restrict", "newRoleState": true}', $uaToken);
    eq_or_diff($json, from_json('{"text": "User sac-ru\'s role role:sac-restrict updated successfully", "success": true, "i18n": "api.users.userRoleUpdated", "i18nParams": {"userId": "sac-ru", "roleId": "role:sac-restrict"}}'));

    my $sa2 = viewerGetToken('/api/user?arkimeRegressionUser=sac-sa2', getTokenCookie('sac-sa2'));
    ok((grep { $_ eq 'role:sac-restrict' } @{$sa2->{roles}}), "a superAdmin is still a member of its roles");
    ok(!$sa2->{emailSearch} && !$sa2->{removeEnabled} && $sa2->{packetSearch}, "a superAdmin's unset permissions are the defaults, not the role's");
    ok(!$sa2->{hidePcap} && !defined $sa2->{timeLimit}, "a superAdmin isn't restricted by its roles");
    my $ru = viewerGetToken('/api/user?arkimeRegressionUser=sac-ru', getTokenCookie('sac-ru'));
    ok($ru->{emailSearch} && $ru->{removeEnabled} && $ru->{hidePcap} && ($ru->{timeLimit} // 0) == 24, "a regular user still gets the role's permissions and restrictions");

    viewerDeleteToken('/api/user/sac-sa2?arkimeRegressionUser=testsuperadmin', $saToken);
    viewerDeleteToken('/api/user/sac-ru?arkimeRegressionUser=testsuperadmin', $saToken);
    viewerDeleteToken('/api/user/role:sac-restrict?arkimeRegressionUser=testsuperadmin', $saToken);

# Password changing - by superAdmin
    $json = viewerPostToken('/api/user/password?arkimeRegressionUser=testsuperadmin&userId=testuser', '{"newPassword": "test4"}', $saToken);
    eq_or_diff($json, from_json('{"text": "Changed password successfully", "success": true, "i18n": "api.users.passwordChanged"}'));

    $json = viewerPostToken('/api/user/password?arkimeRegressionUser=testsuperadmin&userId=testarkimeadmin', '{"newPassword": "test5"}', $saToken);
    eq_or_diff($json, from_json('{"text": "Changed password successfully", "success": true, "i18n": "api.users.passwordChanged"}'));

    $json = viewerPostToken('/api/user/password?arkimeRegressionUser=testsuperadmin&userId=testcont3xtadmin', '{"newPassword": "test6"}', $saToken);
    eq_or_diff($json, from_json('{"text": "Changed password successfully", "success": true, "i18n": "api.users.passwordChanged"}'));

# Make sure only superadmin can create superadmin
    $json = viewerPostToken("/api/user?arkimeRegressionUser=testsuperadmin", '{"userId": "sac-testsuperadmin1", "userName": "testsuperadmin1", "enabled":true, "password":"password", "roles": ["superAdmin"]}', $saToken);
    eq_or_diff($json, from_json('{"text": "User created successfully", "success": true, "i18n": "api.users.userCreated"}'));

    $json = viewerPostToken("/api/user?arkimeRegressionUser=testusersadmin", '{"userId": "sac-testsuperadmin2", "userName": "testsuperadmin2", "enabled":true, "password":"password", "roles": ["superAdmin"]}', $uaToken);
    eq_or_diff($json, from_json('{"text": "Can not create superAdmin unless you are superAdmin", "success": false, "i18n": "api.users.createSuperAdminDenied"}'));


# Add super admin - only superadmin can add
    $json = viewerPostToken("/api/user/testuser?arkimeRegressionUser=testusersadmin", '{"userName": "testuser", "enabled":true, "password":"password", "roles": ["superAdmin"]}', $uaToken);
    eq_or_diff($json, from_json('{"text": "Can not modify superAdmin unless you are superAdmin", "success": false, "i18n": "api.users.modifySuperAdminDenied"}'));

    $json = viewerPostToken("/api/user/testuser?arkimeRegressionUser=testsuperadmin", '{"userName": "testuser", "enabled":true, "password":"password", "roles": ["superAdmin"]}', $saToken);
    eq_or_diff($json, from_json('{"text": "User testuser updated successfully", "success": true, "i18n": "api.users.userUpdated", "i18nParams": {"userId": "testuser"}}'));


# Remove super admin - only superadmin can remove
    $json = viewerPostToken("/api/user/testsuperadmin?arkimeRegressionUser=testusersadmin", '{"userName": "testsuperadmin", "enabled":true, "password":"password", "roles": ["arkimeAdmin"]}', $uaToken);
    eq_or_diff($json, from_json('{"text": "Can not disable superAdmin unless you are superAdmin", "success": false, "i18n": "api.users.disableSuperAdminDenied"}'));

    $json = viewerPostToken("/api/user/testuser?arkimeRegressionUser=testusersadmin", '{"userName": "testuser", "enabled":true, "password":"password", "roles": ["arkimeAdmin"]}', $uaToken);
    eq_or_diff($json, from_json('{"text": "Can not disable superAdmin unless you are superAdmin", "success": false, "i18n": "api.users.disableSuperAdminDenied"}'));

    $json = viewerPostToken("/api/user/testuser?arkimeRegressionUser=testsuperadmin", '{"userName": "testuser", "enabled":true, "password":"password", "roles": ["arkimeAdmin"]}', $saToken);

# Inheritance Tests
    # Create roles
    $json = viewerPostToken("/api/user", '{"userId": "role:sac-inheritA", "userName": "Role A", "enabled":true, "webEnabled": true, "emailSearch": true}', $token);
    ok($json->{success}, "role:sac-inheritA created");

    $json = viewerPostToken("/api/user", '{"userId": "role:sac-inheritB", "userName": "Role B", "enabled":true, "webEnabled": true, "emailSearch": false}', $token);
    ok($json->{success}, "role:sac-inheritB created");

    $json = viewerPostToken("/api/user", '{"userId": "role:sac-inheritC", "userName": "Role C", "enabled":true, "webEnabled": true, "packetSearch": true}', $token);
    ok($json->{success}, "role:sac-inheritC created");

    # User A
    $json = viewerPostToken("/api/user", '{"userId": "sac-userInheritA", "userName": "User Inherit A", "enabled":true, "webEnabled": true, "password":"password", "emailSearch": true, "roles": ["role:sac-inheritA", "arkimeUser"]}', $token);
    ok($json->{success}, "sac-userInheritA created");
    $json = viewerGetToken("/api/user?arkimeRegressionUser=sac-userInheritA", $token);
    is($json->{emailSearch}, 1, "sac-userInheritA emailSearch true");


    # User B
    $json = viewerPostToken("/api/user", '{"userId": "sac-userInheritB", "userName": "User Inherit B", "enabled":true, "webEnabled": true, "password":"password", "emailSearch": false, "roles": ["role:sac-inheritB", "arkimeUser"]}', $token);
    ok($json->{success}, "sac-userInheritB created");
    $json = viewerGetToken("/api/user?arkimeRegressionUser=sac-userInheritB", $token);
    is($json->{emailSearch}, 0, "sac-userInheritB emailSearch false");

    # User C
    $json = viewerPostToken("/api/user", '{"userId": "sac-userInheritC", "userName": "User Inherit C", "enabled":true, "webEnabled": true, "password":"password", "packetSearch": true, "roles": ["role:sac-inheritC", "arkimeUser"]}', $token);
    ok($json->{success}, "sac-userInheritC created");
    $json = viewerGetToken("/api/user?arkimeRegressionUser=sac-userInheritC", $token);
    is($json->{emailSearch}, 0, "sac-userInheritC emailSearch false (default)");
    is($json->{packetSearch}, 1, "sac-userInheritC packetSearch true (inherited)");


    # User AB
    $json = viewerPostToken("/api/user", '{"userId": "sac-userInheritAB", "userName": "User Inherit AB", "enabled":true, "webEnabled": true, "password":"password", "roles": ["role:sac-inheritA", "role:sac-inheritB", "arkimeUser"]}', $token);
    ok($json->{success}, "sac-userInheritAB created");
    $json = viewerGetToken("/api/user?arkimeRegressionUser=sac-userInheritAB", $token);
    is($json->{emailSearch}, 1, "sac-userInheritAB emailSearch true (A wins over B)");

    # User A + Explicit False
    $json = viewerPostToken("/api/user", '{"userId": "sac-userExplicitFalse", "userName": "User Explicit False", "enabled":true, "webEnabled": true, "password":"password", "emailSearch": false, "roles": ["role:sac-inheritA", "arkimeUser"]}', $token);
    ok($json->{success}, "sac-userExplicitFalse created");
    $json = viewerGetToken("/api/user?arkimeRegressionUser=sac-userExplicitFalse", $token);
    is($json->{emailSearch}, 0, "sac-userExplicitFalse emailSearch false (explicit)");

    # User B + Explicit True
    $json = viewerPostToken("/api/user", '{"userId": "sac-userExplicitTrue", "userName": "User Explicit True", "enabled":true, "webEnabled": true, "password":"password", "emailSearch": true, "roles": ["role:sac-inheritB", "arkimeUser"]}', $token);
    ok($json->{success}, "sac-userExplicitTrue created");
    $json = viewerGetToken("/api/user?arkimeRegressionUser=sac-userExplicitTrue", $token);
    is($json->{emailSearch}, 1, "sac-userExplicitTrue emailSearch true (explicit)");

    # a role granted setting is enforced by query building
    my $emailExp = uri_escape('email.src == "foo@example.com"');
    my $emailDenied = 'email.src - permission denied, ask your Arkime admin to give you access using + on Users tab';

    $json = viewerGet("/api/buildquery?arkimeRegressionUser=sac-userInheritAB&date=-1&expression=$emailExp");
    ok(!exists $json->{error}, "sac-userInheritAB can query email fields (emailSearch from role)");

    $json = viewerGet("/api/buildquery?arkimeRegressionUser=sac-userInheritA&date=-1&expression=$emailExp");
    ok(!exists $json->{error}, "sac-userInheritA can query email fields (emailSearch explicit)");

    $json = viewerGet("/api/buildquery?arkimeRegressionUser=sac-userExplicitFalse&date=-1&expression=$emailExp");
    is($json->{error}, $emailDenied, "sac-userExplicitFalse can not query email fields (explicit false beats role)");

    $json = viewerGet("/api/buildquery?arkimeRegressionUser=sac-userInheritC&date=-1&expression=$emailExp");
    is($json->{error}, $emailDenied, "sac-userInheritC can not query email fields (no role grants it)");

    foreach my $field ("email.date", "email.folder", "email.in-reply-to", "email.reply", "email.reply-to", "email.smtp-hello") {
        my $fieldExp = uri_escape("$field == \"foo\"");
        $json = viewerGet("/api/buildquery?arkimeRegressionUser=sac-userInheritC&date=-1&expression=$fieldExp");
        is($json->{error}, "$field - permission denied, ask your Arkime admin to give you access using + on Users tab", "$field needs emailSearch");
        $json = viewerGet("/api/buildquery?arkimeRegressionUser=sac-userInheritAB&date=-1&expression=$fieldExp");
        ok(!exists $json->{error}, "$field works with emailSearch");
    }

# Check appversion
    $json = viewerGetToken("/api/appversion", $token);
    is($json->{app}, "viewer", "viewer appversion app field");

# Check locales endpoint
    $json = viewerGet("/api/locales");
    ok(exists $json->{locales}->{'en'}, "locales has English");

# Check user roles endpoint
    $json = viewerGetToken("/api/user/roles", $token);
    ok($json->{success}, "user roles returns success");
    ok(ref $json->{roles} eq 'ARRAY', "user roles returns array");

# TOTP tests
    # Create non-admin test user to verify TOTP requires admin role
    $json = viewerPostToken("/api/user", '{"userId": "sac-nonadmin", "userName": "Non-Admin User", "enabled":true, "webEnabled":true, "password":"nonadminpass", "roles": ["arkimeUser"]}', $token);
    ok($json->{success}, "Non-admin test user created");
    my $nonAdminToken = getTokenCookie('sac-nonadmin');

    # Non-admin users should be denied TOTP access
    $json = viewerGetToken("/api/user/totp/status?arkimeRegressionUser=sac-nonadmin", $nonAdminToken);
    is($json->{success}, 0, "Non-admin cannot access TOTP status");

    $json = viewerPostToken("/api/user/totp/setup?arkimeRegressionUser=sac-nonadmin", '{}', $nonAdminToken);
    is($json->{success}, 0, "Non-admin cannot setup TOTP");

    # Create admin test user for TOTP tests
    addUser("-n testuser sac-totpuser sac-totpuser sac-totpuser --roles arkimeAdmin");
    my $totpToken = getTokenCookie('sac-totpuser');

    # Get TOTP status - should be not enabled
    $json = viewerGetToken("/api/user/totp/status?arkimeRegressionUser=sac-totpuser", $totpToken);
    ok($json->{success}, "TOTP status returns success");
    is($json->{enabled}, 0, "TOTP not enabled initially");

    # Setup TOTP - get QR code
    $json = viewerPostToken("/api/user/totp/setup?arkimeRegressionUser=sac-totpuser", '{}', $totpToken);
    ok($json->{success}, "TOTP setup returns success");
    ok(defined $json->{secret}, "TOTP setup returns secret");
    ok(defined $json->{qrCodeDataUrl}, "TOTP setup returns qrCodeDataUrl");
    like($json->{qrCodeDataUrl}, qr/^data:image\/png;base64,/, "TOTP qrCodeDataUrl is data URL");
    my $totpSecret = $json->{secret};

    # Confirm TOTP with invalid code
    $json = viewerPostToken("/api/user/totp/confirm?arkimeRegressionUser=sac-totpuser", '{"code": "000000"}', $totpToken);
    is($json->{success}, 0, "TOTP confirm fails with invalid code");

    # Generate valid TOTP code using the secret
    my $validCode = generate_totp($totpSecret);

    # Need to re-setup since invalid attempt doesn't invalidate pending secret
    # but the secret is still pending from the setup above

    # Confirm TOTP with valid code
    $json = viewerPostToken("/api/user/totp/confirm?arkimeRegressionUser=sac-totpuser", '{"code": "' . $validCode . '"}', $totpToken);
    ok($json->{success}, "TOTP confirm succeeds with valid code");

    # Get TOTP status - should be enabled now
    $json = viewerGetToken("/api/user/totp/status?arkimeRegressionUser=sac-totpuser", $totpToken);
    ok($json->{success}, "TOTP status returns success after enrollment");
    is($json->{enabled}, 1, "TOTP enabled after confirm");

    # Can't replace an active factor without the current code, it must be disabled first
    $json = viewerPostToken("/api/user/totp/setup?arkimeRegressionUser=sac-totpuser", '{}', $totpToken);
    is($json->{success}, 0, "TOTP setup fails when already enabled");
    ok(!defined $json->{secret}, "TOTP setup when enabled returns no secret");
    like($json->{text}, qr/already enabled/i, "TOTP setup when enabled says why");
    $json = viewerPostToken("/api/user/totp/confirm?arkimeRegressionUser=sac-totpuser", '{"code": "' . generate_totp($totpSecret) . '"}', $totpToken);
    is($json->{success}, 0, "TOTP confirm fails when already enabled");

    # Disable TOTP with invalid code
    $json = viewerPostToken("/api/user/totp/disable?arkimeRegressionUser=sac-totpuser", '{"code": "000000"}', $totpToken);
    is($json->{success}, 0, "TOTP disable fails with invalid code");

    # The code that confirmed it was used
    $json = viewerPostToken("/api/user/totp/disable?arkimeRegressionUser=sac-totpuser", '{"code": "' . $validCode . '"}', $totpToken);
    is($json->{success}, 0, "TOTP code only works once");

    # Disable TOTP with valid code
    $validCode = generate_totp($totpSecret, 1);
    $json = viewerPostToken("/api/user/totp/disable?arkimeRegressionUser=sac-totpuser", '{"code": "' . $validCode . '"}', $totpToken);
    ok($json->{success}, "TOTP disable succeeds with valid code");

    # Get TOTP status - should be not enabled again
    $json = viewerGetToken("/api/user/totp/status?arkimeRegressionUser=sac-totpuser", $totpToken);
    is($json->{enabled}, 0, "TOTP not enabled after disable");

    # Try to disable TOTP when not enabled (no totpSecret)
    $json = viewerPostToken("/api/user/totp/disable?arkimeRegressionUser=sac-totpuser", '{"code": "123456"}', $totpToken);
    is($json->{success}, 0, "TOTP disable fails when not enabled");
    like($json->{text}, qr/not enabled/i, "TOTP disable returns not enabled message");

# TOTP admin disable tests
    # Re-enroll the test user for admin tests
    $json = viewerPostToken("/api/user/totp/setup?arkimeRegressionUser=sac-totpuser", '{}', $totpToken);
    ok($json->{success}, "TOTP re-setup for admin tests");
    $totpSecret = $json->{secret};
    $validCode = generate_totp($totpSecret);
    $json = viewerPostToken("/api/user/totp/confirm?arkimeRegressionUser=sac-totpuser", '{"code": "' . $validCode . '"}', $totpToken);
    ok($json->{success}, "TOTP re-confirm for admin tests");

    # Admin (anonymous user has usersAdmin) trying to disable their own TOTP without code should fail
    # First enroll admin user
    $json = viewerPostToken("/api/user/totp/setup", '{}', $token);
    ok($json->{success}, "Admin TOTP setup");
    my $adminTotpSecret = $json->{secret};
    my $adminValidCode = generate_totp($adminTotpSecret);
    $json = viewerPostToken("/api/user/totp/confirm", '{"code": "' . $adminValidCode . '"}', $token);
    ok($json->{success}, "Admin TOTP confirm");

    # Admin trying to disable own TOTP without code - should fail
    $json = viewerPostToken("/api/user/totp/disable", '{}', $token);
    is($json->{success}, 0, "Admin cannot disable own TOTP without code");
    like($json->{text}, qr/code required/i, "Admin disable own returns code required");

    # Admin trying to disable own TOTP with wrong code - should fail
    $json = viewerPostToken("/api/user/totp/disable", '{"code": "000000"}', $token);
    is($json->{success}, 0, "Admin cannot disable own TOTP with wrong code");

    # Admin can't enroll TOTP for another user, the secret would come back to the admin
    $json = viewerPostToken("/api/user/totp/setup?userId=sac-totpuser", '{}', $token);
    is($json->{success}, 0, "Admin cannot set up TOTP for another user");
    $json = viewerPostToken("/api/user/totp/confirm?userId=sac-totpuser", '{"code": "000000"}', $token);
    is($json->{success}, 0, "Admin cannot confirm TOTP for another user");

    # Admin can disable another user's TOTP without code
    $json = viewerPostToken("/api/user/totp/disable?userId=sac-totpuser", '{}', $token);
    ok($json->{success}, "Admin can disable other user TOTP without code");

    # Verify other user's TOTP is disabled
    $json = viewerGetToken("/api/user/totp/status?arkimeRegressionUser=sac-totpuser", $totpToken);
    is($json->{enabled}, 0, "Other user TOTP disabled by admin");

    # Clean up - disable admin TOTP with valid code
    $adminValidCode = generate_totp($adminTotpSecret, 1);
    $json = viewerPostToken("/api/user/totp/disable", '{"code": "' . $adminValidCode . '"}', $token);
    ok($json->{success}, "Admin disable own TOTP with valid code");

# clean old users
    viewerGet("/regressionTests/deleteAllUsers");
