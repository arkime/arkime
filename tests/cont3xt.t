# Test cont3xt.js
use Test::More tests => 374;
use Test::Differences;
use Data::Dumper;
use ArkimeTest;
use JSON;
use MIME::Base64;
use URI::Escape;
use LWP::UserAgent;
use POSIX ();
use strict;

viewerGet("/regressionTests/deleteAllUsers");
cont3xtPost("/regressionTests/clearAll");

my $token = getCont3xtTokenCookie();
my $viewerToken = getTokenCookie();

# create sac-test cont3xtUser and get their token
viewerPostToken("/api/user", '{"userId": "sac-test", "userName": "test", "enabled":true, "password":"password", "roles":["cont3xtUser"]}', $viewerToken);
my $token2 = getCont3xtTokenCookie('sac-test');

# create users for TOTP tests
viewerPostToken("/api/user", '{"userId": "sac-nonadmin", "userName": "Non-Admin User", "enabled":true, "webEnabled":true, "password":"nonadminpass", "roles": ["cont3xtUser"]}', $viewerToken);
my $nonAdminToken = getCont3xtTokenCookie('sac-nonadmin');
addUser("-n testuser sac-totpuser sac-totpuser sac-totpuser --roles cont3xtAdmin,cont3xtUser");
my $totpToken = getCont3xtTokenCookie('sac-totpuser');
addUser("-n testuser sac-cont3xtadmin sac-cont3xtadmin sac-cont3xtadmin --roles cont3xtAdmin,cont3xtUser,usersAdmin");
my $adminToken = getCont3xtTokenCookie('sac-cont3xtadmin');

my $json;

# Check appversion
$json = cont3xtGet("/api/appversion");
is($json->{app}, "cont3xt", "cont3xt appversion app field");

################################################################################
### LINK GROUPS
# Make sure delete worked
$json = cont3xtGet('/api/linkGroup');
eq_or_diff($json, from_json('{"success": true, "linkGroups": []}'));

# Bad data
$json = cont3xtPutToken("/api/linkGroup", to_json({
  name => "Links1",
  viewRoles => 1,
  editRoles => ["superAdmin"],
  links => [{
    name => "foo1",
    url => "http://www.foobar.com",
    itypes => ["ip", "hash"]
  }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "viewRoles must be an array of strings"}'));

$json = cont3xtPutToken("/api/linkGroup", to_json({
  name => "Links1",
  viewRoles => [1],
  editRoles => ["superAdmin"],
  links => [{
    name => "foo1",
    url => "http://www.foobar.com",
    itypes => ["ip", "hash"]
  }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "viewRoles must be an array of strings"}'));

$json = cont3xtPutToken("/api/linkGroup", to_json({
  name => "Links1",
  viewRoles => ["cont3xtUser"],
  editRoles => 1,
  links => [{
    name => "foo1",
    url => "http://www.foobar.com",
    itypes => ["ip", "hash"]
  }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "editRoles must be an array of strings"}'));

$json = cont3xtPutToken("/api/linkGroup", to_json({
  name => "Links1",
  viewRoles => ["cont3xtUser"],
  editRoles => [1],
  links => [{
    name => "foo1",
    url => "http://www.foobar.com",
    itypes => ["ip", "hash"]
  }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "editRoles must be an array of strings"}'));

$json = cont3xtPutToken("/api/linkGroup", to_json({
  name => "Links1",
  viewRoles => ["cont3xtUser"],
  editRoles => ["superAdmin"],
  links => [1]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Link must be object"}'));

# a null link must be rejected, not throw (typeof null === 'object')
$json = cont3xtPutToken("/api/linkGroup", to_json({
  name => "Links1",
  viewRoles => ["cont3xtUser"],
  editRoles => ["superAdmin"],
  links => [undef]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Link must be object"}'));

$json = cont3xtPutToken("/api/linkGroup", to_json({
  name => "Links1",
  viewRoles => ["cont3xtUser"],
  editRoles => ["superAdmin"],
  links => [{
    name => "foo1",
    url => "http://www.foobar.com",
    itypes => 1
  }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Link missing itypes"}'));

$json = cont3xtPutToken("/api/linkGroup", to_json({
  name => "Links1",
  viewRoles => ["cont3xtUser"],
  editRoles => ["superAdmin"],
  links => [{
    name => "foo1",
    url => "http://www.foobar.com",
    itypes => [1]
  }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Link itypes must be strings"}'));

$json = cont3xtPutToken("/api/linkGroup", to_json({
  name => "Links1",
  viewRoles => ["cont3xtUser"],
  editRoles => ["superAdmin"],
  links => [{
    name => "foo1",
    url => "http://www.foobar.com",
    itypes => ["ip", "hash"],
    infoField => 1
  }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Link infoField must be a string"}'));

$json = cont3xtPutToken("/api/linkGroup", to_json({
  name => "Links1",
  viewRoles => ["cont3xtUser"],
  editRoles => ["superAdmin"],
  links => [{
    name => "foo1",
    url => "http://www.foobar.com",
    itypes => ["ip", "hash"],
    externalDocName => 1
  }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Link externalDocName must be a string"}'));

$json = cont3xtPutToken("/api/linkGroup", to_json({
  name => "Links1",
  viewRoles => ["cont3xtUser"],
  editRoles => ["superAdmin"],
  links => [{
    name => "foo1",
    url => "http://www.foobar.com",
    itypes => ["ip", "hash"],
    externalDocUrl => 1
  }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Link externalDocUrl must be a string"}'));

# update link group requires token
$json = cont3xtPut('/api/linkGroup', to_json({
  viewRoles => ["superAdmin"],
  editRoles => ["superAdmin"],
  links => [{
    name => "foo1",
    url => "http://www.foo.com",
    itypes => ["ip", "domain"]
  }]
}));
eq_or_diff($json, from_json('{"success": false, "text": "Missing token"}'));

$json = cont3xtPutToken('/api/linkGroup', to_json({
  viewRoles => ["superAdmin"],
  editRoles => ["superAdmin"],
  links => [{
    name => "foo1",
    url => "http://www.foo.com",
    itypes => ["ip", "domain"]
  }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Missing name"}'));

$json = cont3xtPutToken('/api/linkGroup', to_json({
  name => "Links1",
  viewRoles => ["superAdmin"],
  editRoles => ["superAdmin"]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Missing list of links"}'));

$json = cont3xtPutToken('/api/linkGroup', to_json({
  name => "Links1",
  viewRoles => ["superAdmin"],
  editRoles => ["superAdmin"],
  links => [{
    url => "http://www.foo.com",
    itypes => ["ip", "domain"]
  }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Link missing name"}'));

$json = cont3xtPutToken('/api/linkGroup', to_json({
  name => "Links1",
  viewRoles => ["superAdmin"],
  editRoles => ["superAdmin"],
  links => [{
    name => "foo1",
    itypes => ["ip", "domain"]
  }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Link missing url"}'));

# javascript: url should be rejected
$json = cont3xtPutToken('/api/linkGroup', to_json({
  name => "Links1",
  viewRoles => ["superAdmin"],
  editRoles => ["superAdmin"],
  links => [{
    name => "foo1",
    url => "javascript:alert(1)",
    itypes => ["ip", "domain"]
  }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Link url must start with http:// or https://"}'));

# separator url should be allowed
$json = cont3xtPutToken('/api/linkGroup', to_json({
  name => "Links1",
  viewRoles => ["superAdmin"],
  editRoles => ["superAdmin"],
  links => [{
    name => "foo1",
    url => "----------",
    itypes => ["ip", "domain"]
  }]
}), $token);
eq_or_diff($json, from_json('{"success": true, "text": "Success"}'));

# clean up separator linkGroup
$json = cont3xtGet('/api/linkGroup');
my $sepId = $json->{linkGroups}->[0]->{_id};
$json = cont3xtDeleteToken("/api/linkGroup/$sepId", "{}", $token);

$json = cont3xtPutToken('/api/linkGroup', to_json({
  name => "Links1",
  viewRoles => ["superAdmin"],
  editRoles => ["superAdmin"],
  links => [{
    name => "foo1",
    url => "http://www.foo.com"
  }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Link missing itypes"}'));

$json = cont3xtPutToken('/api/linkGroup', to_json({
  name => "Links1",
  viewRoles => ["superAdmin"],
  editRoles => ["superAdmin"],
  links => [{
    name => "foo1",
    url => "http://www.foo.com",
    itypes => ["ip", "domain"]
  }]
}), $token);
eq_or_diff($json, from_json('{"success": true, "text": "Success"}'));

$json = cont3xtGet('/api/linkGroup');
my $id = $json->{linkGroups}->[0]->{_id};
delete $json->{linkGroups}->[0]->{_id};
eq_or_diff($json, from_json('{"linkGroups":[{"creator":"anonymous","_editable":true,"_viewable": true, "viewRoles":["superAdmin"],"links":[{"url":"http://www.foo.com","itypes":["ip", "domain"],"name":"foo1"}],"name":"Links1","editRoles":["superAdmin"]}],"success":true}'));

$json = cont3xtPutToken("/api/linkGroup/$id", to_json({
  name => "Links1",
  viewRoles => ["cont3xtUser"],
  editRoles => ["superAdmin"],
  links => [{
    name => "foo1",
    url => "http://www.foobar.com",
    itypes => ["ip", "hash"]
  }],
  creator => "anonymous"
}), $token);
eq_or_diff($json, from_json('{"success": true, "text": "Success"}'));

$json = cont3xtGet('/api/linkGroup');
my $id = $json->{linkGroups}->[0]->{_id};
delete $json->{linkGroups}->[0]->{_id};
eq_or_diff($json, from_json('{"linkGroups":[{"creator":"anonymous","_editable":true,"_viewable":true,"viewRoles":["cont3xtUser"],"links":[{"url":"http://www.foobar.com","itypes":["ip", "hash"],"name":"foo1"}],"name":"Links1","editRoles":["superAdmin"]}],"success":true}'));

# can't transfer ownership (not admin or creator)
$json = cont3xtPutToken("/api/linkGroup/$id?arkimeRegressionUser=sac-test", to_json({
  name => "Links1",
  viewRoles => ["cont3xtUser"],
  editRoles => ["superAdmin"],
  links => [{
    name => "foo1",
    url => "http://www.foobar.com",
    itypes => ["ip", "hash"]
  }],
  creator => "sac-test"
}), $token2);
eq_or_diff($json, from_json('{"success": false, "text": "Permission denied", "i18n": "api.users.permissionDenied"}'));

# can't transfer ownership to invalid user
$json = cont3xtPutToken("/api/linkGroup/$id", to_json({
  name => "Links1",
  viewRoles => ["cont3xtUser"],
  editRoles => ["superAdmin"],
  links => [{
    name => "foo1",
    url => "http://www.foobar.com",
    itypes => ["ip", "hash"]
  }],
  creator => "asdf"
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "User not found", "i18n": "api.users.userNotFound"}'));

# can transfer ownership to valid user
$json = cont3xtPutToken("/api/linkGroup/$id", to_json({
  name => "Links1",
  viewRoles => ["cont3xtUser"],
  editRoles => ["superAdmin"],
  links => [{
    name => "foo1",
    url => "http://www.foobar.com",
    itypes => ["ip", "hash"]
  }],
  creator => "sac-test"
}), $token);
eq_or_diff($json, from_json('{"success": true, "text": "Success"}'));

# delete link group requires token
$json = cont3xtDelete("/api/linkGroup/$id?arkimeRegressionUser=sac-test", "{}");
eq_or_diff($json, from_json('{"success": false, "text": "Missing token"}'));

$json = cont3xtDeleteToken("/api/linkGroup/$id?arkimeRegressionUser=sac-test", "{}", $token2);
eq_or_diff($json, from_json('{"success": true, "text": "Success"}'));

$json = cont3xtDeleteToken("/api/linkGroup/foo", "{}", $token);
eq_or_diff($json, from_json('{"success": false, "text": "Unknown resource", "i18n": "api.users.unknownResource"}'));

$json = cont3xtGet('/api/linkGroup');
eq_or_diff($json, from_json('{"success": true, "linkGroups": []}'));

################################################################################
### OVERVIEWS
$json = cont3xtGet('/api/overview');
eq_or_diff($json, from_json('{"success": true, "overviews": []}'));

# Bad data
$json = cont3xtPutToken("/api/overview", to_json({
    title => "Overview of %{query}",
    iType => "domain",
    viewRoles => ["cont3xtUser"],
    editRoles => ["superAdmin"],
    fields => [{
        type => "linked",
        from => "Foo",
        field => "foo_field"
    }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Missing name"}'));

$json = cont3xtPutToken("/api/overview", to_json({
    name => "Overview1",
    iType => "domain",
    viewRoles => ["cont3xtUser"],
    editRoles => ["superAdmin"],
    fields => [{
        type => "linked",
        from => "Foo",
        field => "foo_field"
    }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Missing title"}'));

$json = cont3xtPutToken("/api/overview", to_json({
    name => "Overview1",
    title => "Overview of %{query}",
    viewRoles => ["cont3xtUser"],
    editRoles => ["superAdmin"],
    fields => [{
        type => "linked",
        from => "Foo",
        field => "foo_field"
    }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Missing iType"}'));

$json = cont3xtPutToken("/api/overview", to_json({
    name => "Overview1",
    title => "Overview of %{query}",
    iType => "foobar",
    viewRoles => ["cont3xtUser"],
    editRoles => ["superAdmin"],
    fields => [{
        type => "linked",
        from => "Foo",
        field => "foo_field"
    }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Invalid iType"}'));

$json = cont3xtPutToken("/api/overview", to_json({
    name => "Overview1",
    title => "Overview of %{query}",
    iType => "domain",
    viewRoles => ["cont3xtUser"],
    editRoles => ["superAdmin"]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Missing fields array"}'));

$json = cont3xtPutToken("/api/overview", to_json({
    name => "Overview1",
    title => "Overview of %{query}",
    iType => "domain",
    viewRoles => ["cont3xtUser"],
    editRoles => ["superAdmin"],
    fields => 1
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "fields array must be an array"}'));

$json = cont3xtPutToken("/api/overview", to_json({
    name => "Overview1",
    title => "Overview of %{query}",
    iType => "domain",
    viewRoles => ["cont3xtUser"],
    editRoles => ["superAdmin"],
    fields => [1]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Field must be object"}'));

$json = cont3xtPutToken("/api/overview", to_json({
    name => "Overview1",
    title => "Overview of %{query}",
    iType => "domain",
    viewRoles => ["cont3xtUser"],
    editRoles => ["superAdmin"],
    fields => [{
        from => "Foo",
        field => "foo_field"
    }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Field type must be either \"linked\" or \"custom\""}'));

$json = cont3xtPutToken("/api/overview", to_json({
    name => "Overview1",
    title => "Overview of %{query}",
    iType => "domain",
    viewRoles => ["cont3xtUser"],
    editRoles => ["superAdmin"],
    fields => [{
        type => "linked",
        field => "foo_field"
    }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Field missing from"}'));

$json = cont3xtPutToken("/api/overview", to_json({
    name => "Overview1",
    title => "Overview of %{query}",
    iType => "domain",
    viewRoles => ["cont3xtUser"],
    editRoles => ["superAdmin"],
    fields => [{
        type => "linked",
        from => "Foo"
    }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Linked field missing field"}'));

$json = cont3xtPutToken("/api/overview", to_json({
    name => "Overview1",
    title => "Overview of %{query}",
    iType => "domain",
    viewRoles => ["cont3xtUser"],
    editRoles => ["superAdmin"],
    fields => [{
        type => "linked",
        from => "Foo",
        field => "foo_field",
        alias => 1
    }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Linked field alias must be a string or undefined"}'));

$json = cont3xtPutToken("/api/overview", to_json({
    name => "Overview1",
    title => "Overview of %{query}",
    iType => "domain",
    viewRoles => ["cont3xtUser"],
    editRoles => ["superAdmin"],
    fields => [{
        type => "custom",
        from => "Foo"
    }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Custom field must be a string or object"}'));

$json = cont3xtPutToken("/api/overview", to_json({
    name => "Overview1",
    title => "Overview of %{query}",
    iType => "domain",
    viewRoles => ["cont3xtUser"],
    editRoles => ["superAdmin"],
    fields => [{
        type   => "custom",
        from => "Foo",
        custom => 1
    }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Custom field must be a string or object"}'));

$json = cont3xtPutToken("/api/overview", to_json({
    name => "Overview1",
    title => "Overview of %{query}",
    iType => "domain",
    viewRoles => ["cont3xtUser"],
    editRoles => ["superAdmin"],
    fields => [{
        type   => "custom",
        from => "Foo",
        custom => {
            label => "foo name",
            field => "foo.bar"
        },
        field  => "baz"
    }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Custom field must not have field"}'));

$json = cont3xtPutToken("/api/overview", to_json({
    name => "Overview1",
    title => "Overview of %{query}",
    iType => "domain",
    viewRoles => ["cont3xtUser"],
    editRoles => ["superAdmin"],
    fields => [{
        type   => "custom",
        from => "Foo",
        custom => {
            label => "foo name",
            field => "foo.bar"
        },
        alias  => "foo-ier name"
    }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Custom field must not have alias"}'));

# custom.fields must be an array - a string used to crash the process (iterated char-by-char then assigned to a string index)
$json = cont3xtPutToken("/api/overview", to_json({
    name => "Overview1",
    title => "Overview of %{query}",
    iType => "domain",
    viewRoles => ["cont3xtUser"],
    editRoles => ["superAdmin"],
    fields => [{
        type   => "custom",
        from => "Foo",
        custom => {
            label  => "foo name",
            fields => "abc"
        }
    }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Custom fields must be an array when present"}'));

# custom.join is a string separator (like every integration card), not a boolean
$json = cont3xtPutToken("/api/overview", to_json({
    name => "Overview1",
    title => "Overview of %{query}",
    iType => "domain",
    viewRoles => ["cont3xtUser"],
    editRoles => ["superAdmin"],
    fields => [{
        type   => "custom",
        from => "Foo",
        custom => {
            label => "foo name",
            field => "foo.bar",
            type  => "array",
            join  => JSON::true
        }
    }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Custom join must be a string when present"}'));

# custom.join with a string separator must be accepted
$json = cont3xtPutToken("/api/overview", to_json({
    name => "OverviewJoin",
    title => "Overview of %{query}",
    iType => "domain",
    viewRoles => ["cont3xtUser"],
    editRoles => ["superAdmin"],
    fields => [{
        type   => "custom",
        from => "Foo",
        custom => {
            label => "foo name",
            field => "foo.bar",
            type  => "array",
            join  => ", "
        }
    }]
}), $token);
eq_or_diff($json, from_json('{"success": true, "text": "Success"}'));
$json = cont3xtGet('/api/overview');
my $joinOverviewId = $json->{overviews}->[0]->{_id};
$json = cont3xtDeleteToken("/api/overview/$joinOverviewId", "{}", $token);
eq_or_diff($json, from_json('{"success": true, "text": "Success"}'));

$json = cont3xtPutToken("/api/overview", to_json({
    name => "Overview1",
    title => "Overview of %{query}",
    iType => "domain",
    viewRoles => 1,
    editRoles => ["superAdmin"],
    fields => [{
        type => "linked",
        from => "Foo",
        field => "foo_field"
    }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "viewRoles must be an array of strings"}'));

$json = cont3xtPutToken("/api/overview", to_json({
    name => "Overview1",
    title => "Overview of %{query}",
    iType => "domain",
    viewRoles => [1],
    editRoles => ["superAdmin"],
    fields => [{
        type => "linked",
        from => "Foo",
        field => "foo_field"
    }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "viewRoles must be an array of strings"}'));

$json = cont3xtPutToken("/api/overview", to_json({
    name => "Overview1",
    title => "Overview of %{query}",
    iType => "domain",
    viewRoles => ["cont3xtUser"],
    editRoles => 1,
    fields => [{
        type => "linked",
        from => "Foo",
        field => "foo_field"
    }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "editRoles must be an array of strings"}'));

$json = cont3xtPutToken("/api/overview", to_json({
    name => "Overview1",
    title => "Overview of %{query}",
    iType => "domain",
    viewRoles => ["cont3xtUser"],
    editRoles => [1],
    fields => [{
        type => "linked",
        from => "Foo",
        field => "foo_field"
    }]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "editRoles must be an array of strings"}'));

# deeply nested custom field should be rejected to prevent stack overflow DoS
my $deep = { field => "leaf", type => "string" };
for (my $i = 0; $i < 100; $i++) {
  $deep = { type => "table", fields => [$deep] };
}
$json = cont3xtPutToken("/api/overview", to_json({
    name => "DeepOverview",
    title => "Deep",
    iType => "domain",
    viewRoles => ["cont3xtUser"],
    editRoles => ["superAdmin"],
    fields => [{
        type => "custom",
        from => "Foo",
        custom => $deep
    }]
}), $token);
is($json, "Error: JSON body nested deeper than 32");

# update overview requires token
$json = cont3xtPut('/api/overview', to_json({
    name => "Overview1",
    title => "Overview of %{query}",
    iType => "domain",
    viewRoles => ["cont3xtUser"],
    editRoles => ["superAdmin"],
    fields => [{
        type => "linked",
        from  => "Foo",
        field => "foo_field"
    }]
}));
eq_or_diff($json, from_json('{"success": false, "text": "Missing token"}'));

$json = cont3xtPutToken('/api/overview', to_json({
    name => "Overview1",
    title => "Overview of %{query}",
    iType => "domain",
    viewRoles => ["superAdmin"],
    editRoles => ["superAdmin"],
    fields => [{
        type => "linked",
        from  => "Foo",
        field => "foo_field"
    }, {
        type => "custom",
        from => "Foo",
        custom => {
            field  => "foo.bar",
            label  => "Foo Bar",
            type   => "array"
        }
    }]
}), $token);
eq_or_diff($json, from_json('{"success": true, "text": "Success"}'));

$json = cont3xtGet('/api/overview');
my $id = $json->{overviews}->[0]->{_id};
delete $json->{overviews}->[0]->{_id};
eq_or_diff($json, from_json('{"overviews":[{"creator":"anonymous","_editable":true,"_viewable": true, "viewRoles":["superAdmin"],"fields":[{"type":"linked","from":"Foo","field":"foo_field"},{"type":"custom","from":"Foo","custom":{"field":"foo.bar","label":"Foo Bar","type":"array"}}],"name":"Overview1","title":"Overview of %{query}","iType":"domain","editRoles":["superAdmin"]}],"success":true}'));

$json = cont3xtPutToken("/api/overview/$id", to_json({
    name => "Overview1 v2",
    title => "Overview v2 of %{query}",
    iType => "ip",
    viewRoles => ["cont3xtUser"],
    editRoles => ["superAdmin"],
    fields => [{
        type => "linked",
        from  => "Foo",
        field => "bar_field"
    }, {
        type   => "custom",
        from  => "Foo",
        custom => "foo.bar"
    }]
}), $token);
eq_or_diff($json, from_json('{"success": true, "text": "Success"}'));

$json = cont3xtGet('/api/overview');
my $id = $json->{overviews}->[0]->{_id};
delete $json->{overviews}->[0]->{_id};
eq_or_diff($json, from_json('{"overviews":[{"creator":"anonymous","_editable":true,"_viewable": true, "viewRoles":["cont3xtUser"],"fields":[{"type":"linked","from":"Foo","field":"bar_field"},{"type":"custom","from":"Foo","custom":"foo.bar"}],"name":"Overview1 v2","title":"Overview v2 of %{query}","iType":"ip","editRoles":["superAdmin"]}],"success":true}'));

# can't transfer ownership (not admin or creator)
$json = cont3xtPutToken("/api/overview/$id?arkimeRegressionUser=sac-test", to_json({
    creator => "sac-test"
}), $token2);
eq_or_diff($json, from_json('{"success": false, "text": "Permission denied", "i18n": "api.users.permissionDenied"}'));

# can't transfer ownership to invalid user
$json = cont3xtPutToken("/api/overview/$id", to_json({
    name => "Overview1 v2",
    title => "Overview v2 of %{query}",
    iType => "ip",
    viewRoles => ["cont3xtUser"],
    editRoles => ["superAdmin"],
    fields => [{
        type => "linked",
        from  => "Foo",
        field => "bar_field"
    }, {
        type   => "custom",
        from  => "Foo",
        custom => "foo.bar"
    }],
    creator => "asdf"
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "User not found", "i18n": "api.users.userNotFound"}'));

# can transfer ownership to valid user
$json = cont3xtPutToken("/api/overview/$id", to_json({
    name => "Overview1 v2",
    title => "Overview v2 of %{query}",
    iType => "ip",
    viewRoles => ["cont3xtUser"],
    editRoles => ["superAdmin"],
    fields => [{
        type => "linked",
        from  => "Foo",
        field => "bar_field"
    }, {
        type   => "custom",
        from  => "Foo",
        custom => "foo.bar"
    }],
    creator => "sac-test"
}), $token);
eq_or_diff($json, from_json('{"success": true, "text": "Success"}'));

# delete overview requires token
$json = cont3xtDelete("/api/overview/$id", "{}");
eq_or_diff($json, from_json('{"success": false, "text": "Missing token"}'));

$json = cont3xtDeleteToken("/api/overview/$id?arkimeRegressionUser=sac-test", "{}", $token2);
eq_or_diff($json, from_json('{"success": true, "text": "Success"}'));

$json = cont3xtDeleteToken("/api/overview/foo", "{}", $token);
eq_or_diff($json, from_json('{"success": false, "text": "Unknown resource", "i18n": "api.users.unknownResource"}'));

$json = cont3xtGet('/api/overview');
eq_or_diff($json, from_json('{"success": true, "overviews": []}'));

################################################################################
### ROLES
$json = cont3xtGet('/api/roles');
eq_or_diff($json, from_json('{"success": false, "text": "Missing token"}'));

$json = cont3xtGetToken('/api/roles', $token);
eq_or_diff($json, from_json('{"success": true, "roles": ["arkimeAdmin","arkimeUser","cont3xtAdmin","cont3xtUser","dbAdmin","mcpUser","parliamentAdmin","parliamentUser","superAdmin","usersAdmin","wiseAdmin","wiseUser"]}'));

################################################################################
### INTEGRATION

# Full test - disable for now since it goes against real services
#$json = cont3xtGet('/api/integration');
#is ($json->{success}, 1);
#cmp_ok (keys %{$json->{integrations}}, ">", 10);

#$json = cont3xtPost('/api/integration/search', to_json({
#  query => "example.com"
#}));

#is($json->[0]->{purpose}, "init");
#is($json->[0]->{sent}, 0);
#is($json->[0]->{text}, "more to follow");
#is(scalar @{$json->[0]->{indicators}}, 1);
#is($json->[0]->{indicators}->[0]->{itype}, "domain");
#is($json->[0]->{indicators}->[0]->{query}, "example.com");
#cmp_ok (scalar @{$json}, ">", 8);

$json = cont3xtPost('/api/integration/search', to_json({
  query => "example.com",
  doIntegrations => ["dns"]
}));

is($json->[0]->{purpose}, "init");
is($json->[0]->{sent}, 0);
is($json->[0]->{text}, "more to follow");
is(scalar @{$json->[0]->{indicators}}, 1);
is($json->[0]->{indicators}->[0]->{itype}, "domain");
is($json->[0]->{indicators}->[0]->{query}, "example.com");
is($json->[1]->{purpose}, "finish");
is($json->[1]->{resultCount}, 0);
is (scalar @{$json}, 2);

$json = cont3xtPost('/api/integration/search', to_json({
  query => "example.com, 1.1.1.1",
  tags => ["goodtag"],
  doIntegrations => ["DNS"]
}));

#diag Dumper($json);

is($json->[0]->{purpose}, "init"); # initial integration chunk
is($json->[0]->{sent}, 0);
is($json->[0]->{text}, "more to follow");
is(scalar @{$json->[0]->{indicators}}, 2);
is($json->[0]->{indicators}->[0]->{itype}, "domain");
is($json->[0]->{indicators}->[0]->{query}, "example.com");
is($json->[0]->{indicators}->[1]->{itype}, "ip");
is($json->[0]->{indicators}->[1]->{query}, "1.1.1.1");

is($json->[1]->{purpose}, "enhance");
is($json->[1]->{indicator}->{itype}, "ip");
is($json->[2]->{purpose}, "link");
is($json->[2]->{indicator}->{itype}, "ip");
is($json->[2]->{parentIndicator}->{query}, "example.com");
is($json->[2]->{parentIndicator}->{itype}, "domain");

my $size = scalar @{$json};

is($json->[$size - 2]->{purpose}, "data");
is($json->[$size - 2]->{indicator}->{query}, "example.com");
is($json->[$size - 2]->{indicator}->{itype}, "domain");
is($json->[$size - 2]->{data}->{_cont3xt}->{count}, 7);

is($json->[$size - 1]->{purpose}, "finish"); # last integration chunk
is($json->[$size - 1]->{resultCount}, 7);
is (scalar @{$json}, $size);

$json = cont3xtPost('/api/integration/search', to_json({
  query => "http://example.com/blah.html",
  doIntegrations => ["dns"]
}));
eq_or_diff($json->[1]->{indicator}, from_json('{"query": "example.com", "itype": "domain"}'));
eq_or_diff($json->[1]->{parentIndicator}, from_json('{"query": "http://example.com/blah.html", "itype": "url"}'));

$json = cont3xtPost('/api/integration/search', to_json({
  query => "http://8.8.8.8/blah.html",
  doIntegrations => ["dns"]
}));
eq_or_diff($json->[1]->{indicator}, from_json('{"query": "8.8.8.8", "itype": "ip"}'));
eq_or_diff($json->[1]->{parentIndicator}, from_json('{"query": "http://8.8.8.8/blah.html", "itype": "url"}'));


$json = cont3xtPost('/api/integration/search', to_json({
  query => "example.com",
  tags => "badtag",
  doIntegrations => ["DNS"]
}));
eq_or_diff($json, from_json('{"purpose": "error", "text": "tags must be an array when present"}'));

$json = cont3xtPost('/api/integration/search', to_json({
  query => "example.com",
  tags => [1],
  doIntegrations => ["DNS"]
}));
eq_or_diff($json, from_json('{"purpose": "error", "text": "every tag must be a string"}'));

$json = cont3xtPost('/api/integration/search', to_json({
  query => "example.com",
  doIntegrations => 1
}));
eq_or_diff($json, from_json('{"purpose": "error", "text": "doIntegrations must be an array when present"}'));

$json = cont3xtPost('/api/integration/search', to_json({
  query => "example.com",
  doIntegrations => [1]
}));
eq_or_diff($json, from_json('{"purpose": "error", "text": "every doIntegration must be a string"}'));

$json = cont3xtPost('/api/integration/search', to_json({
  query => "example.com",
  viewId => 1
}));
eq_or_diff($json, from_json('{"purpose": "error", "text": "viewId must be a string of at most 256 characters when present"}'));

$json = cont3xtPost('/api/integration/search', to_json({
    query => ","
}));
eq_or_diff($json, from_json('{"purpose": "error", "text": "query must contain at least one non-whitespace indicator"}'));

# a single search must not be able to fan out unbounded
$json = cont3xtPost('/api/integration/search', to_json({
    query => join(" ", map { sprintf("10.0.%d.%d", int($_ / 250), $_ % 250) } (0..500))
}));
eq_or_diff($json, from_json('{"purpose": "error", "text": "query must contain at most 500 indicators"}'), "too many indicators rejected");


esGet("/_flush");
esGet("/_refresh");
################################################################################
### SINGLE INTEGRATION
#/api/integration/:itype/:integration/search

# maxmind tests
$json = cont3xtPost('/api/integration/ip/foo/search', to_json({
  query => "8.8.8.8"
}));
eq_or_diff($json, from_json('{"purpose": "error", "text": "integration ip foo not found"}'));

$json = cont3xtPost('/api/integration/ip/bar/search', to_json({
  query => "8.8.8.8"
}));
eq_or_diff($json, from_json('{"purpose": "error", "text": "integration ip bar not found"}'));

# integration names must not resolve through Object.prototype, these used to
# throw inside the handler and take the whole process down.
# __proto__/constructor never get this far, auth's path checker stops them
foreach my $proto ("constructor", "__proto__") {
  $json = cont3xtPost("/api/integration/ip/$proto/search", to_json({
    query => "8.8.8.8"
  }));
  is($json->{success}, 0, "integration name $proto blocked by path checker");
  ok($json->{text} =~ /^Bad path/, "integration name $proto bad path");
}

# these do reach the handler
foreach my $proto ("toString", "hasOwnProperty", "valueOf", "isPrototypeOf") {
  $json = cont3xtPost("/api/integration/ip/$proto/search", to_json({
    query => "8.8.8.8"
  }));
  eq_or_diff($json, from_json("{\"purpose\": \"error\", \"text\": \"integration ip $proto not found\"}"), "integration name $proto not found");
}

# and the service is still alive afterwards
$json = cont3xtGet('/api/health');
is($json->{success}, 1, "still up after prototype named integration lookups");

# wrong itype for query value
$json = cont3xtPost('/api/integration/domain/Maxmind/search', to_json({
  query => "8.8.8.8"
}));
eq_or_diff($json, from_json('{"purpose": "error", "text": "query does not match itype domain"}'));

$json = cont3xtPost('/api/integration/ip/Maxmind/search', to_json({
  query => "8.8.8.8"
}));
is($json->{data}->{asn}->{autonomous_system_number}, 15169);
is($json->{data}->{country}->{country}->{names}->{en}, "United States");

# elasticsearch tests - create the fixture index the elasticsearch:test
# integration queries, so the test doesn't depend on where sessions live
esDelete("/tests_cont3xt");
for my $i (1..11) {
    esPost("/tests_cont3xt/_doc/fixture$i", '{"source": {"ip": "10.0.0.1"}}');
}
esGet("/_refresh");

# Searched with no ES too, the audit counts below include it
$json = cont3xtPost('/api/integration/ip/elasticsearch:test/search', to_json({
  query => "10.0.0.1"
}));
SKIP: {
skip "no OpenSearch/Elasticsearch for the elasticsearch integration", 3 if $ArkimeTest::noEs;
is($json->{data}->{_cont3xt}->{count}, 11);
is($json->{data}->{hits}->[0]->{source}->{ip}, "10.0.0.1");
is($json->{data}->{hits}->[1]->{source}->{ip}, "10.0.0.1");
}

$json = cont3xtPost('/api/integration/ip/elasticsearch:test/search', to_json({
  query => "badip"
}));
is($json->{purpose}, "error");

# json tests
$json = cont3xtPost('/api/integration/ip/json:ipwise/search', to_json({
  query => "10.20.30.50"
}));
is($json->{data}->{_cont3xt}->{count}, 1);

$json = cont3xtPost('/api/integration/ip/json:ipwise/search', to_json({
  query => "2001:16d8:ffce:0010:aca8:353c:291d:a9b3"
}));
is($json->{data}->{_cont3xt}->{count}, 1);

# csv tests
$json = cont3xtPost('/api/integration/domain/csv:whois/search', to_json({
  query => "whois.apnic.net"
}));
is($json->{data}->{_cont3xt}->{count}, 51);

# csv tests
$json = cont3xtPost('/api/integration/ip/csv:rir/search', to_json({
  query => "8.8.8.8"
}));
is($json->{data}->{_cont3xt}->{count}, 1);

# wise tests
$json = cont3xtPost('/api/integration/ip/wise:test/search', to_json({
  query => "10.0.0.2"
}));
is($json->{data}->{_cont3xt}->{count}, 1);
is($json->{data}->{results}->[0]->{value}, "ipwisecsv");
is($json->{data}->{results}->[0]->{key}, "tags");

# misp tests - served by the mock in mini-wise-source.js
$json = cont3xtPost('/api/integration/ip/misp:test/search', to_json({
  query => "10.66.0.1"
}));
is($json->{data}->{_cont3xt}->{count}, 2, "misp matches either half of a composite value");
is($json->{data}->{attributes}->[0]->{value}, "10.66.0.1");
is($json->{data}->{attributes}->[0]->{eventInfo}, "Mini MISP Event");
is($json->{data}->{attributes}->[0]->{threatLevel}, "High");
is($json->{data}->{attributes}->[0]->{org}, "MiniOrg");
is($json->{data}->{attributes}->[0]->{timestamp}, 1700000000);
eq_or_diff($json->{data}->{attributes}->[0]->{tags}, ["tlp:green", 'misp-galaxy:threat-actor="Mini"']);
is($json->{data}->{attributes}->[0]->{eventUrl}, "https://localhost:9998/events/view/42");

$json = cont3xtPost('/api/integration/ip/misp:test/search', to_json({
  query => "10.66.0.99"
}));
ok(!exists $json->{data}->{attributes});

# sourceip tests - served by the mock in mini-wise-source.js
$json = cont3xtPost('/api/integration/ip/SourceIP.io/search', to_json({
  query => "3.5.140.1"
}));
is($json->{data}->{_cont3xt}->{count}, 1, "sourceip provider count");
is($json->{data}->{providers}->[0]->{name}, "Amazon EC2");
is($json->{data}->{providers}->[0]->{cloudRegion}, "ap-northeast-2");
is($json->{data}->{providers}->[0]->{region}, "Seoul-teukbyeolsi");
eq_or_diff($json->{data}->{origins}, from_json('[{"asn": 16509, "name": "AMAZON-02 - Amazon.com, Inc.", "prefix": "3.5.0.0/16", "country": "US", "source": "rpki, irr", "rpki": "valid"}]'), "sourceip merges an origin listed per source");
is($json->{data}->{allocation}->[0]->{rir}, "arin");
is($json->{data}->{lastUpdated}, "2026-11-01T00:00:00Z");

$json = cont3xtPost('/api/integration/ip/SourceIP.io/search', to_json({
  query => "3.5.140.4"
}));
ok(!exists $json->{data}->{providers}, "sourceip with nothing published is no result");

################################################################################
### HISTORY
# History entries a search finds, the db is refreshed first so recent writes show up
sub auditCount {
  my ($query) = @_;
  esGet("/_refresh");
  return scalar @{cont3xtGet("/api/audits$query")->{audits} // []};
}

# the single integration searches above are audited after their response is
# sent, wait for all 15 to land
waitUntil(sub { auditCount('') >= 15 });

$json = cont3xtGet('/api/audits?searchTerm=goodtag');
is($json->{success}, 1);
is (scalar @{$json->{audits}}, 1);

$json = cont3xtGet('/api/audits?searchTerm=foo');
is($json->{success}, 1);
is (scalar @{$json->{audits}}, 0);

# a single integration search must leave history behind, exactly like a full
# search - whois.apnic.net was only ever queried via /:itype/:integration/search
$json = cont3xtGet('/api/audits?searchTerm=whois.apnic.net');
is($json->{success}, 1);
is (scalar @{$json->{audits}}, 1, "single integration search is audited");
is ($json->{audits}->[0]->{indicator}, "whois.apnic.net", "single search audit records the indicator");
is ($json->{audits}->[0]->{iType}, "domain", "single search audit records the itype");

$json = cont3xtGet('/api/audits');
is($json->{success}, 1);
is (scalar @{$json->{audits}}, 15, "4 bulk searches + 11 single integration searches audited");
$id = $json->{audits}->[0]->{_id};

$json = cont3xtDelete("/api/audit/$id", '{}');
eq_or_diff($json, from_json('{"success": false, "text": "Missing token"}'));

$json = cont3xtDeleteToken("/api/audit/$id", '{}', $token);
eq_or_diff($json, from_json('{"success": true, "text": "Success"}'));

$json = cont3xtDeleteToken('/api/audit/foo', '{}', $token);
eq_or_diff($json, from_json('{"success": false, "text": "History log not found"}'));

$json = cont3xtGet('/api/audits');
is($json->{success}, 1);
is (scalar @{$json->{audits}}, 14);

# use actual issuedAt from results to build reliable date ranges
my @timestamps = sort map { $_->{issuedAt} } @{$json->{audits}};
my $minTime = $timestamps[0];
my $maxTime = $timestamps[-1];

# date range covering all audits
$json = cont3xtGet("/api/audits?startMs=" . ($minTime - 1) . "&stopMs=" . ($maxTime + 1));
is($json->{success}, 1);
is (scalar @{$json->{audits}}, 14, "all audits in range");

# date range before all audits
$json = cont3xtGet("/api/audits?startMs=" . ($minTime - 2000) . "&stopMs=" . ($minTime - 1000));
is($json->{success}, 1);
is (scalar @{$json->{audits}}, 0, "no audits before range");

# date range after all audits
$json = cont3xtGet("/api/audits?startMs=" . ($maxTime + 1000) . "&stopMs=" . ($maxTime + 2000));
is($json->{success}, 1);
is (scalar @{$json->{audits}}, 0, "no audits after range");

# sorting by issuedAt ascending
$json = cont3xtGet('/api/audits?sortBy=issuedAt&sortOrder=asc');
is($json->{success}, 1);
ok($json->{audits}->[0]->{issuedAt} <= $json->{audits}->[-1]->{issuedAt}, "sorted ascending by issuedAt");

# sorting by issuedAt descending
$json = cont3xtGet('/api/audits?sortBy=issuedAt&sortOrder=desc');
is($json->{success}, 1);
ok($json->{audits}->[0]->{issuedAt} >= $json->{audits}->[-1]->{issuedAt}, "sorted descending by issuedAt");

# default sort (no sortBy/sortOrder) is issuedAt descending
$json = cont3xtGet('/api/audits');
is($json->{success}, 1);
ok($json->{audits}->[0]->{issuedAt} >= $json->{audits}->[-1]->{issuedAt}, "default sorted descending by issuedAt");

# pagination
$json = cont3xtGet('/api/audits?page=1&itemsPerPage=2');
is($json->{success}, 1);
is (scalar @{$json->{audits}}, 2, "page 1 has 2 items");
is ($json->{total}, 14, "total is still 14");

$json = cont3xtGet('/api/audits?page=2&itemsPerPage=2');
is($json->{success}, 1);
is (scalar @{$json->{audits}}, 2, "page 2 has 2 items");

# itemsPerPage=-1 returns all audits
$json = cont3xtGet('/api/audits?itemsPerPage=-1');
is($json->{success}, 1);
is (scalar @{$json->{audits}}, 14, "itemsPerPage=-1 returns all items");

# combined date range + search
$json = cont3xtGet("/api/audits?startMs=" . ($minTime - 1) . "&stopMs=" . ($maxTime + 1) . "&searchTerm=goodtag");
is($json->{success}, 1);
is (scalar @{$json->{audits}}, 1, "date range + searchTerm combined");

# query param validation - an unknown sortBy falls back to issuedAt rather
# than reaching the backend, and paging values are clamped
$json = cont3xtGet('/api/audits?sortBy=userId');
is($json->{success}, 1, "unknown sortBy ignored");
is (scalar @{$json->{audits}}, 14, "unknown sortBy still returns audits");

$json = cont3xtGet('/api/audits?sortBy[]=issuedAt&sortOrder[]=asc');
is($json->{success}, 1, "array sortBy/sortOrder ignored");

$json = cont3xtGet('/api/audits?itemsPerPage=99999999999');
is($json->{success}, 1, "huge itemsPerPage clamped");
is (scalar @{$json->{audits}}, 14, "huge itemsPerPage still returns audits");

$json = cont3xtGet('/api/audits?page=-5&itemsPerPage=-20');
is($json->{success}, 1, "negative paging clamped");

$json = cont3xtGet('/api/audits?page=notanumber&itemsPerPage=notanumber');
is($json->{success}, 1, "non numeric paging defaulted");
is (scalar @{$json->{audits}}, 14, "non numeric paging returns defaults");

$json = cont3xtGet('/api/audits?searchTerm[]=goodtag');
is($json->{success}, 1, "non string searchTerm ignored");

# removeEnabled granted by a role lets the user delete their own log
viewerPostToken("/api/user", '{"userId": "role:sac-remover", "userName": "Remover Role", "enabled":true, "webEnabled":true, "removeEnabled": true}', $viewerToken);
viewerPostToken("/api/user", '{"userId": "sac-noremove", "userName": "No Remove", "enabled":true, "webEnabled":true, "password":"password", "roles":["cont3xtUser"]}', $viewerToken);
viewerPostToken("/api/user", '{"userId": "sac-roleremove", "userName": "Role Remove", "enabled":true, "webEnabled":true, "password":"password", "roles":["role:sac-remover", "cont3xtUser"]}', $viewerToken);
my $noRemoveToken = getCont3xtTokenCookie('sac-noremove');
my $roleRemoveToken = getCont3xtTokenCookie('sac-roleremove');

# each user searches so they own a log
cont3xtPost('/api/integration/ip/csv:rir/search?arkimeRegressionUser=sac-noremove', to_json({ query => "8.8.4.4" }));
cont3xtPost('/api/integration/ip/csv:rir/search?arkimeRegressionUser=sac-roleremove', to_json({ query => "8.8.4.4" }));
waitUntil(sub { auditCount('?arkimeRegressionUser=sac-noremove') && auditCount('?arkimeRegressionUser=sac-roleremove') });

$json = cont3xtGet('/api/audits?arkimeRegressionUser=sac-noremove');
is (scalar @{$json->{audits}}, 1, "sac-noremove owns one log");
$json = cont3xtDeleteToken("/api/audit/" . $json->{audits}->[0]->{_id} . "?arkimeRegressionUser=sac-noremove", '{}', $noRemoveToken);
eq_or_diff($json, from_json('{"success": false, "text": "Can not delete a history log when user has data removal disabled."}'), "no role grants removeEnabled");

$json = cont3xtGet('/api/audits?arkimeRegressionUser=sac-roleremove');
is (scalar @{$json->{audits}}, 1, "sac-roleremove owns one log");
$json = cont3xtDeleteToken("/api/audit/" . $json->{audits}->[0]->{_id} . "?arkimeRegressionUser=sac-roleremove", '{}', $roleRemoveToken);
eq_or_diff($json, from_json('{"success": true, "text": "Success"}'), "removeEnabled inherited from a role");

# 500 indicators is still allowed (no integrations selected, so no lookups)
$json = cont3xtPost('/api/integration/search', to_json({
    query => join(" ", map { sprintf("10.0.%d.%d", int($_ / 250), $_ % 250) } (0..499)),
    doIntegrations => ["nosuchintegration"]
}));
is($json->[0]->{purpose}, "init", "500 indicators allowed");
is(scalar @{$json->[0]->{indicators}}, 500, "500 indicators classified");
# Bad
$json = cont3xtPostToken('/api/view', to_json({
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Missing name"}'));

$json = cont3xtPostToken('/api/view', to_json({
  name => "view1", viewRoles => 1
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "viewRoles must be array"}'));

$json = cont3xtPostToken('/api/view', to_json({
  name => "view1", viewRoles => [1]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "viewRoles must contain strings"}'));

$json = cont3xtPostToken('/api/view', to_json({
  name => "view1", editRoles => 1
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "editRoles must be array"}'));

$json = cont3xtPostToken('/api/view', to_json({
  name => "view1", editRoles => [1]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "editRoles must contain strings"}'));

$json = cont3xtPostToken('/api/view', to_json({
  name => "view1", integrations => 1
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "integrations must be array"}'));

$json = cont3xtPostToken('/api/view', to_json({
  name => "view1", integrations => [1]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "integrations must contain strings"}'));

# Good
$json = cont3xtPostToken('/api/view', to_json({
  name => "view1"
}), $token);
delete $json->{view}->{_id};
eq_or_diff($json, from_json('{"view":{"_viewable":true,"name":"view1","_editable":true,"creator":"anonymous"},"success":true,"text":"Success"}'));

$json = cont3xtPostToken('/api/view', to_json({
  name => "view2"
}), $token);
$id = $json->{view}->{_id};
delete $json->{view}->{_id};
eq_or_diff($json, from_json('{"success":true,"view":{"creator":"anonymous","_editable":true,"name":"view2","_viewable":true},"text":"Success"}'));

$json = cont3xtPutToken("/api/view/$id", to_json({
  name => "view2changed"
}), $token);
eq_or_diff($json, from_json('{"success": true, "text": "Success"}'));

$json = cont3xtPutToken("/api/view/foo", to_json({
  name => "view2changed"
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Unknown resource", "i18n": "api.users.unknownResource"}'));

$json = cont3xtGet('/api/views');
is($json->{success}, 1);
is($json->{views}->[1]->{name}, "view2changed");
is (scalar @{$json->{views}}, 2);

# can't transfer ownership (not admin or creator)
$json = cont3xtPutToken("/api/view/$id?arkimeRegressionUser=sac-test", to_json({
    creator => "sac-test"
}), $token2);
eq_or_diff($json, from_json('{"success": false, "text": "Permission denied", "i18n": "api.users.permissionDenied"}'));

# can't transfer ownership to invalid user
$json = cont3xtPutToken("/api/view/$id", to_json({
    name => "view2changed",
    creator => "asdf"
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "User not found", "i18n": "api.users.userNotFound"}'));

# can transfer ownership to valid user
$json = cont3xtPutToken("/api/view/$id", to_json({
    name => "view2changed",
    creator => "sac-test"
}), $token);
eq_or_diff($json, from_json('{"success": true, "text": "Success"}'));


$json = cont3xtDelete("/api/view/$id", '{}');
eq_or_diff($json, from_json('{"success": false, "text": "Missing token"}'));

$json = cont3xtDeleteToken("/api/view/$id?arkimeRegressionUser=sac-test", '{}', $token2);
eq_or_diff($json, from_json('{"success": true, "text": "Success"}'));

$json = cont3xtDeleteToken('/api/view/foo', '{}', $token);
eq_or_diff($json, from_json('{"success": false, "text": "Unknown resource", "i18n": "api.users.unknownResource"}'));

$json = cont3xtGet('/api/views');
is($json->{success}, 1);
is (scalar @{$json->{views}}, 1);

################################################################################
### Settings
$json = cont3xtGet('/api/integration/settings');
ok($json->{success});
ok($json->{settings}->{"elasticsearch:test"}->{locked});
ok(!$json->{settings}->{Twilio}->{locked});

$json = cont3xtPut('/api/integration/settings', '{}');
eq_or_diff($json, from_json('{"success": false, "text": "Missing token"}'));

$json = cont3xtPutToken('/api/integration/settings', 'hi', $token);
ok($json =~ /SyntaxError: Unexpected token/);

$json = cont3xtPutToken('/api/integration/settings', '{"__proto__": {"foo": 1}}', $token);
is ($json, "SyntaxError: Object contains forbidden prototype property");

# typeof null and typeof [] are both 'object', neither is a settings map
$json = cont3xtPutToken('/api/integration/settings', '{"settings": null}', $token);
eq_or_diff($json, from_json('{"success": false, "text": "Missing settings"}'), "null integration settings rejected");

$json = cont3xtPutToken('/api/integration/settings', '{"settings": []}', $token);
eq_or_diff($json, from_json('{"success": false, "text": "Missing settings"}'), "array integration settings rejected");

$json = cont3xtPutToken('/api/integration/settings', '{"settings": "hi"}', $token);
eq_or_diff($json, from_json('{"success": false, "text": "Missing settings"}'), "string integration settings rejected");

$json = cont3xtPutToken('/api/integration/settings', '{"settings": {"Twilio": "notanobject"}}', $token);
eq_or_diff($json, from_json('{"success": false, "text": "settings.Twilio must be an object"}'), "non object integration setting rejected");

$json = cont3xtPutToken('/api/integration/settings', '{"settings": {"Twilio": {"disabled": true}}}', $token);
eq_or_diff($json, from_json('{"success": true, "text": "Saved"}'), "valid integration settings saved");

# a user's own SourceIP.io endpoint or Threatstream host must be in allowedEndpoints/allowedHosts
$json = cont3xtPutToken('/api/integration/settings', '{"settings": {"SourceIP.io": {"endpoint": "https://evil.example"}}}', $token);
eq_or_diff($json, from_json('{"success": false, "text": "SourceIP.io endpoint must be one of: https://localhost:9998, https://127.0.0.1:1"}'), "sourceip endpoint not in allowedEndpoints refused");
$json = cont3xtPutToken('/api/integration/settings', '{"settings": {"Threatstream": {"host": "internal.example"}}}', $token);
eq_or_diff($json, from_json('{"success": false, "text": "Threatstream host must be one of: api.threatstream.com"}'), "threatstream host not in allowedHosts refused");

# a user's own SourceIP.io endpoint is only used with the user's own key, so
# the configured key isn't sent to a host the user picked
$json = cont3xtPutToken('/api/integration/settings', '{"settings": {"SourceIP.io": {"endpoint": "https://127.0.0.1:1"}}}', $token);
eq_or_diff($json, from_json('{"success": true, "text": "Saved"}'), "sourceip user endpoint saved");
$json = cont3xtPost('/api/integration/ip/SourceIP.io/search', to_json({
  query => "3.5.140.2"
}));
is($json->{data}->{_cont3xt}->{count}, 3, "sourceip user endpoint without a user key uses the configured endpoint");

$json = cont3xtPutToken('/api/integration/settings', '{"settings": {}}', $token);
eq_or_diff($json, from_json('{"success": true, "text": "Saved"}'), "integration settings cleared");

################################################################################
### General Settings (not integration settings)
$json = cont3xtGet('/api/settings');
is($json->{success}, 1, "get settings success");
ok(exists $json->{settings}, "settings field exists");
ok(exists $json->{linkGroup}, "linkGroup field exists");
ok(exists $json->{selectedOverviews}, "selectedOverviews field exists");

# PUT settings without token
$json = cont3xtPut('/api/settings', '{}');
eq_or_diff($json, from_json('{"success": false, "text": "Missing token"}'), "put settings missing token");

# PUT settings with nothing to change
$json = cont3xtPutToken('/api/settings', '{}', $token);
eq_or_diff($json, from_json('{"success": false, "text": "Nothing sent to change"}'), "put settings nothing to change");

# PUT settings with actual settings
$json = cont3xtPutToken('/api/settings', '{"settings": {"foo": "bar"}}', $token);
is($json->{success}, 1, "put settings success");

# settings must be an object, not a scalar or array
$json = cont3xtPutToken('/api/settings', '{"settings": "bar"}', $token);
eq_or_diff($json, from_json('{"success": false, "text": "settings must be an object"}'), "string settings rejected");

$json = cont3xtPutToken('/api/settings', '{"settings": [1,2]}', $token);
eq_or_diff($json, from_json('{"success": false, "text": "settings must be an object"}'), "array settings rejected");

# linkGroup.order is read back by GET /api/linkGroup - a bad shape used to be
# stored happily and then crash every later fetch for this user
$json = cont3xtPutToken('/api/settings', '{"linkGroup": {"order": 1}}', $token);
eq_or_diff($json, from_json('{"success": false, "text": "linkGroup.order must be an array of strings"}'), "numeric linkGroup order rejected");

$json = cont3xtPutToken('/api/settings', '{"linkGroup": {"order": "abc"}}', $token);
eq_or_diff($json, from_json('{"success": false, "text": "linkGroup.order must be an array of strings"}'), "string linkGroup order rejected");

$json = cont3xtPutToken('/api/settings', '{"linkGroup": {"order": [1, 2]}}', $token);
eq_or_diff($json, from_json('{"success": false, "text": "linkGroup.order must be an array of strings"}'), "non string linkGroup order entries rejected");

$json = cont3xtPutToken('/api/settings', '{"linkGroup": [1]}', $token);
eq_or_diff($json, from_json('{"success": false, "text": "linkGroup must be an object"}'), "array linkGroup rejected");

# fetching link groups still works after all of those
$json = cont3xtGet('/api/linkGroup');
is($json->{success}, 1, "link groups still fetchable");

# a valid order is accepted, and only order is kept
$json = cont3xtPutToken('/api/settings', '{"linkGroup": {"order": ["abc", "def"], "evil": 1}}', $token);
is($json->{success}, 1, "valid linkGroup order saved");

$json = cont3xtGet('/api/settings');
eq_or_diff($json->{linkGroup}, from_json('{"order": ["abc", "def"]}'), "only linkGroup order stored");

$json = cont3xtGet('/api/linkGroup');
is($json->{success}, 1, "link groups fetchable with an order set");

# put it back
$json = cont3xtPutToken('/api/settings', '{"linkGroup": {"order": []}}', $token);
is($json->{success}, 1, "linkGroup order reset");

################################################################################
### Cross-app shared user settings
viewerPostToken('/api/user', '{"userId": "sac-crossapp", "userName": "crossapp", "enabled":true, "webEnabled":true, "password":"password", "roles":["arkimeUser","cont3xtUser"]}', $viewerToken);
my $crossappToken = getTokenCookie('sac-crossapp');

viewerPostToken('/api/user/settings?arkimeRegressionUser=sac-crossapp', '{"logo": "crossapp.png"}', $crossappToken);
$json = viewerGetToken('/api/user/settings?arkimeRegressionUser=sac-crossapp', $crossappToken);
is($json->{logo}, "crossapp.png", "viewer set logo on the shared user");

$json = cont3xtPostToken('/api/settings/update?arkimeRegressionUser=sac-crossapp', '{"vuetifyTheme": "cotton-candy"}', getCont3xtTokenCookie('sac-crossapp'));
is($json->{success}, 1, "cont3xt updated the shared vuetifyTheme");

# flush viewer's user cache so cont3xt's cross-process write is visible
viewerPost('/regressionTests/flushCache');
$json = viewerGetToken('/api/user/settings?arkimeRegressionUser=sac-crossapp', $crossappToken);
is($json->{vuetifyTheme}, "cotton-candy", "cont3xt theme update is visible in viewer");
is($json->{logo}, "crossapp.png", "viewer-set logo preserved after cont3xt theme update");

################################################################################
### Integration Stats
$json = cont3xtGet('/api/integration/stats');
is($json->{success}, 1, "integration stats success");
ok(exists $json->{stats}, "stats field exists");

################################################################################
### Health Check
$json = cont3xtGet('/api/health');
is($json->{success}, 1, "health check success");

################################################################################
### Classify
$json = cont3xtPost('/regressionTests/classify', '["aol.com", "1.2.3.4", "a----b.com", "https://a----b.com", "703-867-5309", "text", "foo@example.com", "d07708229fb0d2d513c82f36e5cdc68f", "25425d55a6af7586bf68c3989f0d4d89ffbb1641"]');
eq_or_diff($json, from_json('[{"itype":"domain"}, {"itype":"ip"}, {"itype":"domain"}, {"itype":"url"}, {"itype":"phone"}, {"itype":"text"}, {"itype":"email"}, {"itype":"hash"}, {"itype":"hash"}]'));

$json = cont3xtPost('/regressionTests/classify', '["415-123-4567", "415.123.4567","4151234567","+01133143122222", "+011.33.143122222", "+011-33-143122222", "+33143122222"]');
eq_or_diff($json, from_json('[{"itype":"phone"}, {"itype":"phone"}, {"itype":"phone"}, {"itype":"phone"}, {"itype":"phone"}, {"itype":"phone"}, {"itype":"phone"}]'));

$json = cont3xtPost('/regressionTests/classify', '["xn--yho-ela6g.com"]');
eq_or_diff($json, from_json('[{"itype":"domain", "decoded":"yáhoó.com"}]'));

################################################################################
### TOTP Tests
# Non-admin users should be denied TOTP access
$json = cont3xtGetToken("/api/user/totp/status?arkimeRegressionUser=sac-nonadmin", $nonAdminToken);
is($json->{success}, 0, "Non-admin cannot access TOTP status");

$json = cont3xtPostToken("/api/user/totp/setup?arkimeRegressionUser=sac-nonadmin", '{}', $nonAdminToken);
is($json->{success}, 0, "Non-admin cannot setup TOTP");

# Get TOTP status - should be not enabled
$json = cont3xtGetToken("/api/user/totp/status?arkimeRegressionUser=sac-totpuser", $totpToken);
ok($json->{success}, "TOTP status returns success");
is($json->{enabled}, 0, "TOTP not enabled initially");

# Setup TOTP - get QR code
$json = cont3xtPostToken("/api/user/totp/setup?arkimeRegressionUser=sac-totpuser", '{}', $totpToken);
ok($json->{success}, "TOTP setup returns success");
ok(defined $json->{secret}, "TOTP setup returns secret");
ok(defined $json->{qrCodeDataUrl}, "TOTP setup returns qrCodeDataUrl");
like($json->{qrCodeDataUrl}, qr/^data:image\/png;base64,/, "TOTP qrCodeDataUrl is data URL");
my $totpSecret = $json->{secret};

# Confirm TOTP with invalid code
$json = cont3xtPostToken("/api/user/totp/confirm?arkimeRegressionUser=sac-totpuser", '{"code": "000000"}', $totpToken);
is($json->{success}, 0, "TOTP confirm fails with invalid code");

# Generate valid TOTP code
my $validCode = generate_totp($totpSecret);

# Confirm TOTP with valid code
$json = cont3xtPostToken("/api/user/totp/confirm?arkimeRegressionUser=sac-totpuser", '{"code": "' . $validCode . '"}', $totpToken);
ok($json->{success}, "TOTP confirm succeeds with valid code");

# Get TOTP status - should be enabled now
$json = cont3xtGetToken("/api/user/totp/status?arkimeRegressionUser=sac-totpuser", $totpToken);
ok($json->{success}, "TOTP status returns success after enrollment");
is($json->{enabled}, 1, "TOTP enabled after confirm");

# Disable TOTP with invalid code
$json = cont3xtPostToken("/api/user/totp/disable?arkimeRegressionUser=sac-totpuser", '{"code": "000000"}', $totpToken);
is($json->{success}, 0, "TOTP disable fails with invalid code");

# Disable TOTP with valid code
$validCode = generate_totp($totpSecret, 1);
$json = cont3xtPostToken("/api/user/totp/disable?arkimeRegressionUser=sac-totpuser", '{"code": "' . $validCode . '"}', $totpToken);
ok($json->{success}, "TOTP disable succeeds with valid code");

# Get TOTP status - should be not enabled again
$json = cont3xtGetToken("/api/user/totp/status?arkimeRegressionUser=sac-totpuser", $totpToken);
is($json->{enabled}, 0, "TOTP not enabled after disable");

# Try to disable TOTP when not enabled
$json = cont3xtPostToken("/api/user/totp/disable?arkimeRegressionUser=sac-totpuser", '{"code": "123456"}', $totpToken);
is($json->{success}, 0, "TOTP disable fails when not enabled");
like($json->{text}, qr/not enabled/i, "TOTP disable returns not enabled message");

# TOTP admin disable tests - Re-enroll the test user
$json = cont3xtPostToken("/api/user/totp/setup?arkimeRegressionUser=sac-totpuser", '{}', $totpToken);
ok($json->{success}, "TOTP re-setup for admin tests");
$totpSecret = $json->{secret};
$validCode = generate_totp($totpSecret);
$json = cont3xtPostToken("/api/user/totp/confirm?arkimeRegressionUser=sac-totpuser", '{"code": "' . $validCode . '"}', $totpToken);
ok($json->{success}, "TOTP re-confirm for admin tests");

# Admin enroll TOTP
$json = cont3xtPostToken("/api/user/totp/setup?arkimeRegressionUser=sac-cont3xtadmin", '{}', $adminToken);
ok($json->{success}, "Admin TOTP setup");
my $adminTotpSecret = $json->{secret};
my $adminValidCode = generate_totp($adminTotpSecret);
$json = cont3xtPostToken("/api/user/totp/confirm?arkimeRegressionUser=sac-cont3xtadmin", '{"code": "' . $adminValidCode . '"}', $adminToken);
ok($json->{success}, "Admin TOTP confirm");

# Admin trying to disable own TOTP without code - should fail
$json = cont3xtPostToken("/api/user/totp/disable?arkimeRegressionUser=sac-cont3xtadmin", '{}', $adminToken);
is($json->{success}, 0, "Admin cannot disable own TOTP without code");
like($json->{text}, qr/code required/i, "Admin disable own returns code required");

# Admin trying to disable own TOTP with wrong code - should fail
$json = cont3xtPostToken("/api/user/totp/disable?arkimeRegressionUser=sac-cont3xtadmin", '{"code": "000000"}', $adminToken);
is($json->{success}, 0, "Admin cannot disable own TOTP with wrong code");

# Admin can disable another user's TOTP without code
$json = cont3xtPostToken("/api/user/totp/disable?arkimeRegressionUser=sac-cont3xtadmin&userId=sac-totpuser", '{}', $adminToken);
ok($json->{success}, "Admin can disable other user TOTP without code");

# Verify other user's TOTP is disabled
$json = cont3xtGetToken("/api/user/totp/status?arkimeRegressionUser=sac-totpuser", $totpToken);
is($json->{enabled}, 0, "Other user TOTP disabled by admin");

# Clean up - disable admin TOTP with valid code
$adminValidCode = generate_totp($adminTotpSecret, 1);
$json = cont3xtPostToken("/api/user/totp/disable?arkimeRegressionUser=sac-cont3xtadmin", '{"code": "' . $adminValidCode . '"}', $adminToken);
ok($json->{success}, "Admin disable own TOTP with valid code");

# punycode with url characters isn't a domain, integrations put domains in urls
$json = cont3xtPost('/api/integration/search', to_json({
  query => "xn--p1ai.v2/iris-investigate/?domain=example.com&junk=",
  doIntegrations => ["none"]
}));
is($json->[0]->{indicators}->[0]->{itype}, "text", "punycode with url characters is text");

$json = cont3xtPost('/api/integration/search', to_json({
  query => "xn--p1ai",
  doIntegrations => ["none"]
}));
is($json->[0]->{indicators}->[0]->{itype}, "domain", "punycode tld is a domain");

# email child domain is after the last @, a quoted local part can have @ and url characters
$json = cont3xtPost('/api/integration/search', to_json({
  query => '"a@/../../v1/account?x="@example.com',
  doIntegrations => ["none"]
}));
is($json->[0]->{indicators}->[0]->{itype}, "email");
my ($emailLink) = grep { $_->{purpose} eq "link" } @{$json};
eq_or_diff($emailLink->{indicator}, from_json('{"query": "example.com", "itype": "domain"}'), "email child domain");

################################################################################
### Requests that used to exit the process

# null passes typeof 'object'
$json = cont3xtPutToken("/api/overview", to_json({
    name => "Overview1",
    title => "Overview of %{query}",
    iType => "domain",
    fields => [undef]
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Field must be object"}'), "null overview field rejected");

# keyword over 32766 bytes is rejected by ES on create, other dbs accept it
my $immense = "a" x 33000;
$json = cont3xtPutToken('/api/linkGroup', to_json({
  name => $immense,
  links => [{ name => "foo1", url => "http://www.foo.com", itypes => ["ip"] }]
}), $token);
ok($json->{success} || $json->{text} eq "Database error", "immense linkGroup name create answers without db details");

$json = cont3xtPostToken('/api/view', to_json({
  name => $immense
}), $token);
ok($json->{success} || $json->{text} eq "Database error", "immense view name create answers without db details");
cont3xtDeleteToken("/api/view/$json->{view}->{_id}", "{}", $token) if ($json->{success});

$json = cont3xtPutToken("/api/overview", to_json({
    name => $immense,
    title => "Overview of %{query}",
    iType => "domain",
    fields => []
}), $token);
ok($json->{success} || $json->{text} eq "Database error", "immense overview name create answers without db details");

$json = cont3xtGet('/api/linkGroup');
is($json->{success}, 1, "cont3xt still up after immense creates");
foreach my $lg (grep { $_->{name} eq $immense } @{$json->{linkGroups}}) {
  cont3xtDeleteToken("/api/linkGroup/$lg->{_id}", "{}", $token);
}
$json = cont3xtGet('/api/overview');
foreach my $ov (grep { $_->{name} eq $immense } @{$json->{overviews}}) {
  cont3xtDeleteToken("/api/overview/$ov->{_id}", "{}", $token);
}

# repeated and huge audit params, these crashed the sqlite backend
$json = cont3xtGet('/api/audits?startMs=1&startMs=2&stopMs=9999999999999');
is($json->{success}, 1, "array startMs ignored");

$json = cont3xtGet('/api/audits?startMs=1&stopMs=3&stopMs=4');
is($json->{success}, 1, "array stopMs ignored");

$json = cont3xtGet('/api/audits?startMs=1&startMs=2&stopMs=3&stopMs=4');
is($json->{success}, 1, "array startMs and stopMs ignored");

$json = cont3xtGet('/api/audits?page=' . ("9" x 400));
is($json->{success}, 1, "huge page clamped");

$json = cont3xtGet('/api/audits?page=' . ("9" x 400) . '&itemsPerPage=10000');
is($json->{success}, 1, "huge page with max itemsPerPage clamped");

# ids and cache keys too long for lmdb
$json = cont3xtDeleteToken('/api/audit/' . ("a" x 5000), "{}", $token);
is($json->{success}, 0, "long audit id delete fails");

my $longKey = "k" x 2100;
$json = cont3xtPost('/api/integration/text/csv:longkey/search', to_json({
  query => $longKey
}));
is($json->{data}->{_cont3xt}->{count}, 1, "long key single search found");

$json = cont3xtPost('/api/integration/text/csv:longkey/search', to_json({
  query => $longKey
}));
is($json->{data}->{_cont3xt}->{count}, 1, "long key single search found again");

$json = cont3xtPost('/api/integration/search', to_json({
  query => "k" x 5000,
  doIntegrations => ["csv:longkey"]
}));
is($json->[-1]->{purpose}, "finish", "long key bulk search finishes");

$json = cont3xtGet('/api/linkGroup');
is($json->{success}, 1, "cont3xt still up after long keys");

# integration settings larger than the 8192 hex cookie cap still decrypt
$json = cont3xtPutToken('/api/integration/settings', to_json({
  settings => { Twilio => { disabled => JSON::true, junk => "x" x 10000 } }
}), $token);
eq_or_diff($json, from_json('{"success": true, "text": "Saved"}'), "large integration settings saved");

$json = cont3xtGet('/api/integration/settings');
is($json->{success}, 1, "large integration settings readable");

$json = cont3xtGet('/api/integration');
is($json->{success}, 1, "integrations listed with large settings");

$json = cont3xtPutToken('/api/integration/settings', to_json({
  settings => { Twilio => { junk => "x" x 300000 } }
}), $token);
eq_or_diff($json, from_json('{"success": false, "text": "Settings too large"}'), "too large integration settings rejected");

$json = cont3xtPutToken('/api/integration/settings', '{"settings": {}}', $token);
eq_or_diff($json, from_json('{"success": true, "text": "Saved"}'), "integration settings reset");

################################################################################
### URLAPI - against mini-wise-source.js
viewerPostToken("/api/user", '{"userId": "sac-urlapi", "userName": "urlapi", "enabled":true, "password":"password", "roles":["cont3xtUser"]}', $viewerToken);

# placeholders are encoded, the mock decodes and echoes them back
my $uval = 'a/b?c#d&$&>>';
my $ub64 = encode_base64($uval, '');
(my $ub64url = $ub64) =~ tr{+/}{-_};
$ub64url =~ s/=+$//;
$json = cont3xtPost('/api/integration/text/urlapi:test/search', to_json({ query => $uval }));
is($json->{data}->{data}->{value}, $uval, "urlapi {value} encoded");
is($json->{data}->{data}->{b64}, $ub64, "urlapi {valueBase64} encoded");
is($json->{data}->{data}->{b64url}, $ub64url, "urlapi {valueBase64Url}");
is($json->{data}->{_cont3xt}->{count}, 1, "urlapi count");

# 404 is no result
$json = cont3xtPost('/api/integration/text/urlapi:test/search', to_json({ query => "miss" }));
is($json->{purpose}, "data", "urlapi miss is data");
ok(!exists $json->{data}->{data}, "urlapi miss has no result");

# redirects aren't followed by default
$json = cont3xtPost('/api/integration/text/urlapi:redirect/search', to_json({ query => "redir" }));
is($json->{purpose}, "fail", "urlapi redirect not followed");

# mTLS: the mock is verified with caTrustFile (no insecure) and sent the client cert
$json = cont3xtPost('/api/integration/text/urlapi:mtls/search', to_json({ query => "mtls" }));
is($json->{data}->{data}->{value}, "mtls", "urlapi caTrustFile verifies the server");
is($json->{data}->{data}->{clientCN}, "arkime-test-client", "urlapi clientKey/clientCert sent");
$json = cont3xtPost('/api/integration/text/urlapi:test/search', to_json({ query => "nomtls" }));
is($json->{data}->{data}->{clientCN}, undef, "urlapi without clientCert sends none");

# with maxRedirects a same-origin redirect is followed with the client cert, one to another
# origin (127.0.0.1 is not localhost) loses the cert and private CA, so the self-signed mock fails
$json = cont3xtPost('/api/integration/text/urlapi:redirects/search', to_json({ query => "redirect" }));
is($json->{data}->{data}->{value}, "redirected", "urlapi same-origin redirect followed");
is($json->{data}->{data}->{clientCN}, "arkime-test-client", "urlapi same-origin redirect keeps the client cert");
$json = cont3xtPost('/api/integration/text/urlapi:redirects/search', to_json({ query => "redirect-cross" }));
is($json->{purpose}, "fail", "urlapi cross-origin redirect does not get the section TLS settings");

# a result fetched with a user's own key is only cached for that user
sub urlapiResult {
  my ($user, $query) = @_;
  my $results = cont3xtPost("/api/integration/search?arkimeRegressionUser=$user", to_json({
    query => $query,
    doIntegrations => ["urlapi:test"]
  }));
  my ($result) = grep { $_->{purpose} eq "data" && $_->{name} eq "urlapi:test" } @{$results};
  return $result->{data}->{data};
}

$json = cont3xtPutToken('/api/integration/settings', to_json({
  settings => { "urlapi:test" => { key => "anonkey" } }
}), $token);
is($json->{success}, 1, "urlapi key saved");

my $ucache = "urlapicache" . time();
my $udata = urlapiResult("anonymous", $ucache);
is($udata->{key}, "anonkey", "urlapi sends the user key");
is($udata->{hits}, 1, "urlapi key user fetches");

$udata = urlapiResult("sac-urlapi", $ucache);
is($udata->{key}, undef, "urlapi other user doesn't get the key user's result");
is($udata->{hits}, 2, "urlapi other user fetches");

$udata = urlapiResult("sac-urlapi", $ucache);
is($udata->{hits}, 2, "urlapi other user uses the shared cache");

$udata = urlapiResult("anonymous", $ucache);
is($udata->{key}, "anonkey", "urlapi key user uses their own cache");
is($udata->{hits}, 1, "urlapi key user cache hit");

$json = cont3xtPutToken('/api/integration/settings', '{"settings": {}}', $token);
is($json->{success}, 1, "urlapi key reset");

################################################################################
### URL child domain is only the parsed hostname
$json = cont3xtPost('/api/integration/search', to_json({
  query => "http://example.com/../../v1/account?x=",
  doIntegrations => ["dns"]
}));
my ($urlLink) = grep { $_->{purpose} eq "link" } @{$json};
eq_or_diff($urlLink->{indicator}, from_json('{"query": "example.com", "itype": "domain"}'), "url child domain is the hostname");

$json = cont3xtPost('/api/integration/search', to_json({
  query => "http://x/../v1/account",
  doIntegrations => ["dns"]
}));
is(scalar(grep { $_->{purpose} eq "link" } @{$json}), 0, "url child skipped when the hostname isn't a domain");

################################################################################
### Integration settings save doesn't write back a stale (cached) user
viewerPostToken("/api/user", '{"userId": "sac-stale", "userName": "stale", "enabled":true, "password":"password", "roles":["cont3xtUser"]}', $viewerToken);
my $staleToken = getCont3xtTokenCookie('sac-stale');
cont3xtGet('/api/integration/settings?arkimeRegressionUser=sac-stale');
viewerPostToken("/api/user/sac-stale", '{"userId": "sac-stale", "userName": "stale", "enabled":false, "roles":["cont3xtUser"]}', $viewerToken);
# relies on the 5s user cache, if it expired auth refuses with non-JSON, which is still a refusal
$json = eval { cont3xtPutToken('/api/integration/settings?arkimeRegressionUser=sac-stale', to_json({
  settings => { Twilio => { disabled => JSON::true } }
}), $staleToken) };
ok(!$json || !$json->{success}, "disabled user can't save integration settings with a cached user");
$json = viewerPost("/api/users", '{"filter": "sac-stale"}');
my ($staleUser) = grep { $_->{userId} eq "sac-stale" } @{$json->{data}};
is($staleUser->{enabled}, JSON::false, "user is still disabled");

################################################################################
### Keys that don't decrypt (eg passwordSecret changed) don't break searches
SKIP: {
  # the bad keys are written straight into the ES users index
  skip "users not in ES", 2 if ($ENV{USERSELASTICSEARCH} // "http") !~ /^http/;

  viewerPostToken("/api/user", '{"userId": "sac-badkeys", "userName": "badkeys", "enabled":true, "password":"password", "roles":["cont3xtUser"]}', $viewerToken);
  esPost("/tests_users/_update/sac-badkeys?refresh=true", '{"doc": {"cont3xt": {"keys": "deadbeef"}}}');
  $json = cont3xtPost('/api/integration/search?arkimeRegressionUser=sac-badkeys', to_json({
    query => "badkeys" . time(),
    doIntegrations => ["urlapi:test"]
  }));
  is($json->[-1]->{purpose}, "finish", "search finishes with undecryptable keys");
  my ($badKeysData) = grep { $_->{purpose} eq "data" && $_->{name} eq "urlapi:test" } @{$json};
  is($badKeysData->{data}->{data}->{key}, undef, "undecryptable keys aren't used");
}

################################################################################
### Search history is written even when an integration doesn't answer in time
my $slowVal = "slowaudit" . time();
my $slowStart = time();
# The single integration search waits out searchTimeout too, so it runs alongside the full search
my $singleFile = "/tmp/cont3xt-single-$$.json";
my $singlePid = fork();
die "fork failed: $!" unless defined $singlePid;
if ($singlePid == 0) {
  my $response = LWP::UserAgent->new(timeout => 120)->post("http://$ArkimeTest::host:3218/api/integration/text/urlapi:slow/search",
    Content => to_json({ query => $slowVal }), "Content-Type" => "application/json;charset=UTF-8");
  open(my $fh, '>', $singleFile) or POSIX::_exit(1);
  print $fh $response->content;
  close($fh);
  POSIX::_exit(0);
}
$json = cont3xtPost('/api/integration/search', to_json({
  query => $slowVal,
  doIntegrations => ["urlapi:slow"]
}));
is($json->[-1]->{purpose}, "finish", "search finishes at searchTimeout");
cmp_ok(time() - $slowStart, "<", 8, "search doesn't wait for the slow integration");

waitpid($singlePid, 0);
my $singleContent = "{}";
if (open(my $fh, '<', $singleFile)) {
  local $/;
  $singleContent = <$fh>;
  close($fh);
}
unlink($singleFile);
$json = from_json($singleContent);
is($json->{purpose}, "fail", "single search fails at searchTimeout");
my ($slowStats) = grep { $_->{name} eq "urlapi:slow" } @{cont3xtGet('/api/integration/stats')->{stats}};
is($slowStats->{directError}, 1, "single search timeout counts as an integration error");

# A client that leaves mid search still gets it into the history, without waiting for searchTimeout
my $leaveVal = "leaveaudit" . time();
my $leaveStart = time();
LWP::UserAgent->new(timeout => 1)->post("http://$ArkimeTest::host:3218/api/integration/search",
  Content => to_json({ query => $leaveVal, doIntegrations => ["urlapi:slow"] }),
  "Content-Type" => "application/json;charset=UTF-8");

################################################################################
### Tags, viewId and long bulk searches can't break the history write
$json = cont3xtPost('/api/integration/search', to_json({
  query => "example.com",
  tags => [map { "t$_" } (1..51)],
  doIntegrations => ["none"]
}));
eq_or_diff($json, from_json('{"purpose": "error", "text": "tags must have at most 50 entries"}'), "too many tags");

$json = cont3xtPost('/api/integration/search', to_json({
  query => "example.com",
  tags => ["x" x 257],
  doIntegrations => ["none"]
}));
eq_or_diff($json, from_json('{"purpose": "error", "text": "every tag must be at most 256 characters"}'), "tag too long");

$json = cont3xtPost('/api/integration/search', to_json({
  query => "example.com",
  viewId => "x" x 257,
  doIntegrations => ["none"]
}));
eq_or_diff($json, from_json('{"purpose": "error", "text": "viewId must be a string of at most 256 characters when present"}'), "viewId too long");

# 500 indicators joined is over the ES keyword limit
my $longVal = "longaudit" . time();
$json = cont3xtPost('/api/integration/search', to_json({
  query => join(" ", map { $longVal . ("x" x 60) . $_ } (1..500)),
  doIntegrations => ["none"]
}));
is($json->[-1]->{purpose}, "finish", "long bulk search finishes");

waitUntil(sub { auditCount("?searchTerm=$slowVal") >= 2 && auditCount("?searchTerm=$leaveVal") && auditCount("?searchTerm=$longVal") });
$json = cont3xtGet("/api/audits?searchTerm=$slowVal");
is(scalar @{$json->{audits}}, 2, "timed out searches are in the history");
$json = cont3xtGet("/api/audits?searchTerm=$leaveVal");
is(scalar @{$json->{audits}}, 1, "search the client left is in the history");
cmp_ok(time() - $leaveStart, "<", 5, "search the client left was saved before searchTimeout");
$json = cont3xtGet("/api/audits?searchTerm=$longVal");
is(scalar @{$json->{audits}}, 1, "long bulk search is in the history");
cmp_ok(length($json->{audits}->[0]->{indicator}), "<=", 2000, "long bulk search indicator is truncated");

################################################################################
### The arkime integration, on whatever sessions db this run uses
$json = cont3xtPost('/api/integration/ip/arkime:test/search', to_json({query => "10.0.0.32"}));
is($json->{data}->{_cont3xt}->{count}, 2, "arkime: sessions for an ip");
is($json->{data}->{hits}->[0]->{source}->{ip}, "10.0.0.32", "arkime: session source");
is($json->{data}->{hits}->[0]->{destination}->{port}, 102, "arkime: newest session first");
eq_or_diff($json->{data}->{hits}->[1]->{http}->{host}, ["js.navigator.io"], "arkime: the whole session is returned");
my $arkimeSession = viewerGet("/api/sessions?date=-1&fields=destination.port&flatten=1&expression=" . uri_escape("id == $json->{data}->{hits}->[0]->{id}"));
is($arkimeSession->{data}->[0]->{"destination.port"}, 102, "arkime: the id finds the session in the viewer");
eq_or_diff([sort map { "$_->{key} $_->{doc_count}" } @{$json->{data}->{protocols}}], ["cotp 1", "http 1", "mms 1", "tcp 2"], "arkime: protocols");

$json = cont3xtPost('/api/integration/ip/arkime:test/search', to_json({query => "10.0.0.2"}));
is(scalar @{$json->{data}->{hits}}, 5, "arkime: maxResults");
cmp_ok($json->{data}->{_cont3xt}->{count}, ">", 5, "arkime: the count is of every session");

$json = cont3xtPost('/api/integration/domain/arkime:test/search', to_json({query => "js.navigator.io"}));
cmp_ok($json->{data}->{_cont3xt}->{count}, ">", 0, "arkime: sessions for a domain");
$json = cont3xtPost('/api/integration/domain/arkime:test/search', to_json({query => "navigator.io"}));
eq_or_diff([sort keys %{$json->{data} // {}}], ["_cont3xt"], "arkime: a domain doesn't match its subdomains");
$json = cont3xtPost('/api/integration/ip/arkime:test/search', to_json({query => "192.0.2.250"}));
eq_or_diff([sort keys %{$json->{data} // {}}], ["_cont3xt"], "arkime: no sessions");
