use Test::More tests => 372;
use Cwd;
use URI::Escape;
use ArkimeTest;
use JSON;
use Test::Differences;
use Data::Dumper;
use strict;

my $token = getTokenCookie();
my $otherToken = getTokenCookie('user2');
my $nonadminToken = getTokenCookie('user3');
my $json;

# The shared hunt from a list of hunts. They sort by the second they were made, so it isn't always in the same place,
# and its id is hidden from some users
sub sharedHunt {
    my ($hunts) = @_;
    my ($hunt) = grep { $_->{name} eq "shared hunt" } @{$hunts->{data}};
    return $hunt // {};
}

# The hunt api tests below only search socks-https-example.pcap and dns-mx.pcap
# (v6.pcap for coconut), hunting all sessions would also read the 72 encoded
# sessions api-encodings.t makes and takes about 15 seconds each time

# Delete old hunts and users
clearIndex("tests_hunts");
viewerGet("/regressionTests/deleteAllUsers");

# Make sure no hunts
  my $hunts = viewerGet("/api/hunts?all");
  delete $hunts->{nodeInfo};
  eq_or_diff($hunts, from_json('{"recordsTotal": 0, "data": [], "recordsFiltered": 0}'));

# isPP sortField should be rejected
  $json = viewerGet("/api/hunts?sortField=constructor");
  is ($json->{success}, 0, "isPP sortField rejected");
  is ($json->{text}, "Invalid value for sortField", "isPP sortField error text");

# Create sac-huntuser
  $json = viewerPostToken("/api/user", '{"userId": "sac-huntuser", "userName": "UserName", "enabled":true, "password":"password", "packetSearch":true, "roles": ["arkimeUser"]}', $token);

my $hToken = getTokenCookie('sac-huntuser');

##### ERRORS
# Must have token to add a hunt
  $json = viewerPost("/api/hunt", '{"totalSessions":1,"name":"test hunt 1","size":"50","search":"test search text","searchType":"ascii","type":"raw","src":true,"dst":true}');
  is($json->{success}, 0, "missing token");
  is($json->{i18n}, "api.viewer.missingToken", "missing token i18n");

# Must apply to sessions to add a hunt
  $json = viewerPostToken("/api/hunt", '{"totalSessions":0,"name":"test hunt 2","size":"50","search":"test search text","searchType":"ascii","type":"raw","src":true,"dst":true}', $token);
  is($json->{success}, 0, "hunt does not apply to sessions");
  is($json->{i18n}, "api.hunts.noSessions", "hunt no sessions i18n");

# Must have a name to add a hunt
  $json = viewerPostToken("/api/hunt", '{"totalSessions":1,"size":"50","search":"test search text","searchType":"ascii","type":"raw","src":true,"dst":true}', $token);
  is($json->{success}, 0, "missing hunt name");
  is($json->{i18n}, "api.hunts.missingName", "missing hunt name i18n");

# Must have a size to add a hunt
  $json = viewerPostToken("/api/hunt", '{"totalSessions":1,"name":"test hunt 3","search":"test search text","searchType":"ascii","type":"raw","src":true,"dst":true}', $token);
  is($json->{success}, 0, "missing hunt size");
  is($json->{i18n}, "api.hunts.missingSize", "missing hunt size i18n");

# An array size used to wedge the hunt worker, so only a positive integer is allowed
  foreach my $size ('[5,6]', '"abc"', '1.5', '0', '-1') {
    $json = viewerPostToken("/api/hunt", '{"totalSessions":1,"name":"test hunt bad size","size":' . $size . ',"search":"test search text","searchType":"ascii","type":"raw","src":true,"dst":true,"query":{"startTime":18000,"stopTime":1536872891,"expression":"file == *socks-https-example.pcap || file == *dns-mx.pcap"}}', $token);
    is($json->{i18n}, "api.hunts.invalidSize", "bad hunt size $size");
  }

# Must have search text to add a hunt
  $json = viewerPostToken("/api/hunt", '{"totalSessions":1,"name":"test hunt 4","size":"50","searchType":"ascii","type":"raw","src":true,"dst":true}', $token);
  is($json->{success}, 0, "missing search text");
  is($json->{i18n}, "api.hunts.missingSearch", "missing search text i18n");

# Time limit applies to the hunt window
  $json = viewerPostToken("/api/user", '{"userId": "sac-hunttl", "userName": "UserName", "enabled":true, "password":"password", "packetSearch":true, "timeLimit":1, "roles": ["arkimeUser"]}', $token);
  my $tlToken = getTokenCookie('sac-hunttl');
  $json = viewerPostToken("/api/hunt?arkimeRegressionUser=sac-hunttl", '{"totalSessions":1,"name":"test hunt tl","size":"50","search":"test search text","searchType":"ascii","type":"raw","src":true,"dst":true, "query": {"startTime":18000, "stopTime":1536872891}}', $tlToken);
  is($json->{success}, 0, "hunt outside time limit");
  is($json->{text}, "User time limit (1 hours) exceeded", "hunt outside time limit text");
  $json = viewerDeleteToken("/api/user/sac-hunttl", $token);

# Bad expression is the caller's error
  $json = viewerPostToken("/api/hunt", '{"totalSessions":1,"name":"test hunt bad","size":"50","search":"test search text","searchType":"ascii","type":"raw","src":true,"dst":true, "query": {"startTime":18000, "stopTime":1536872891, "expression":"ip.src =="}}', $token);
  is($json->{success}, 0, "hunt bad expression");
  like($json->{text}, qr/Parse error/, "hunt bad expression text");

# Times must be numbers in order
  foreach my $q ('{"startTime":"abc", "stopTime":1}', '{"startTime":5, "stopTime":1}', '{"startTime":{}, "stopTime":2}', '{"startTime":"", "stopTime":1}', '{"startTime":null, "stopTime":1}', '{"startTime":false, "stopTime":1}', '{"startTime":[], "stopTime":1}') {
    $json = viewerPostToken("/api/hunt", '{"totalSessions":1,"name":"test hunt times","size":"50","search":"test search text","searchType":"ascii","type":"raw","src":true,"dst":true, "query": ' . $q . '}', $token);
    is($json->{i18n}, "api.hunts.missingFullQuery", "hunt bad times $q");
  }

# Must have search text type to add a hunt
  $json = viewerPostToken("/api/hunt", '{"totalSessions":1,"name":"test hunt 5","size":"50","search":"test search text","type":"raw","src":true,"dst":true, "query": {"startTime":0, "stopTime":1}}', $token);
  is($json->{success}, 0, "missing search text type");
  is($json->{i18n}, "api.hunts.missingSearchType", "missing search text type i18n");

# Must have a valid search text type to add a hunt
  $json = viewerPostToken("/api/hunt", '{"totalSessions":1,"name":"test hunt 6","size":"50","search":"test search text","searchType":"asdf","type":"raw","src":true,"dst":true, "query": {"startTime":0, "stopTime":1}}', $token);
  is($json->{success}, 0, "improper search text type");
  is($json->{i18n}, "api.hunts.improperSearchType", "improper search text type i18n");

# Must have a type to add a hunt
  $json = viewerPostToken("/api/hunt",'{"totalSessions":1,"name":"test hunt 7","size":"50","search":"test search text","searchType":"ascii","src":true,"dst":true, "query": {"startTime":0, "stopTime":1}}', $token);
  is($json->{success}, 0, "missing packet type");
  is($json->{i18n}, "api.hunts.missingPacketType", "missing packet type i18n");

# Must have a valid type to add a hunt
  $json = viewerPostToken("/api/hunt",'{"totalSessions":1,"name":"test hunt 8","size":"50","search":"test search text","searchType":"ascii","type":"asdf","src":true,"dst":true, "query": {"startTime":0, "stopTime":1}}', $token);
  is($json->{success}, 0, "improper packet type");
  is($json->{i18n}, "api.hunts.improperPacketType", "improper packet type i18n");

# Must have src or dst to add a hunt
  $json = viewerPostToken("/api/hunt", '{"totalSessions":1,"name":"test hunt 9","size":"50","search":"test search text","searchType":"ascii","type":"raw"}', $token);
  is($json->{success}, 0, "missing src or dst");
  is($json->{i18n}, "api.hunts.missingSrcOrDst", "missing src or dst i18n");

# Must have query to add a hunt
  $json = viewerPostToken("/api/hunt", '{"totalSessions":1,"name":"test hunt 10","size":"50","search":"test search text","searchType":"ascii","type":"raw","src":true,"dst":true}', $token);
  is($json->{success}, 0, "missing query");
  is($json->{i18n}, "api.hunts.missingQuery", "missing query i18n");

# Must have fully formed query to add a hunt
  $json = viewerPostToken("/api/hunt", '{"totalSessions":1,"name":"test hunt 11","size":"50","search":"test search text","searchType":"ascii","type":"raw","src":true,"dst":true,"query":{"startTime":18000}}', $token);
  is($json->{success}, 0, "missing stop time");
  is($json->{i18n}, "api.hunts.missingFullQuery", "missing stop time i18n");

  $json = viewerPostToken("/api/hunt", '{"totalSessions":1,"name":"test hunt 12","size":"50","search":"test search text","searchType":"ascii","type":"raw","src":true,"dst":true,"query":{"stopTime":1536872891}}', $token);
  is($json->{success}, 0, "missing start time");
  is($json->{i18n}, "api.hunts.missingFullQuery", "missing start time i18n");

# Bad roles
  $json = viewerPostToken("/api/hunt?arkimeRegressionUser=anonymous", '{"totalSessions":1,"name":"test hunt 17","size":"50","search":"test search text","searchType":"ascii","type":"raw","src":true,"dst":true,"query":{"startTime":18000,"stopTime":1536872891,"expression":"file == *socks-https-example.pcap || file == *dns-mx.pcap"}, "roles": false}', $token);
  is($json->{success}, 0, "roles not array");
  is($json->{i18n}, "api.hunts.rolesMustBeArray", "roles not array i18n");

  $json = viewerPostToken("/api/hunt?arkimeRegressionUser=anonymous", '{"totalSessions":1,"name":"test hunt 18","size":"50","search":"test search text","searchType":"ascii","type":"raw","src":true,"dst":true,"query":{"startTime":18000,"stopTime":1536872891,"expression":"file == *socks-https-example.pcap || file == *dns-mx.pcap"}, "roles": [false]}', $token);
  is($json->{success}, 0, "roles array of non-strings");
  is($json->{i18n}, "api.hunts.rolesMustBeArray", "roles array of non-strings i18n");

# Bad users
  $json = viewerPostToken("/api/hunt?arkimeRegressionUser=anonymous", '{"totalSessions":1,"name":"test hunt 18","size":"50","search":"test search text","searchType":"ascii","type":"raw","src":true,"dst":true,"query":{"startTime":18000,"stopTime":1536872891,"expression":"file == *socks-https-example.pcap || file == *dns-mx.pcap"}, "users": false}', $token);
  is($json->{success}, 0, "users not string");
  is($json->{i18n}, "api.hunts.usersMustBeString", "users not string i18n");

  $json = viewerPostToken("/api/hunt?arkimeRegressionUser=anonymous", '{"totalSessions":1,"name":"test hunt 18","size":"50","search":"test search text","searchType":"ascii","type":"raw","src":true,"dst":true,"query":{"startTime":18000,"stopTime":1536872891,"expression":"file == *socks-https-example.pcap || file == *dns-mx.pcap"}, "users": [false]}', $token);
  is($json->{success}, 0, "users array not string");
  is($json->{i18n}, "api.hunts.usersMustBeString", "users array not string i18n");

# Bad description (object)
  $json = viewerPostToken("/api/hunt?arkimeRegressionUser=anonymous", '{"totalSessions":1,"name":"test hunt desc1","size":"50","search":"test search text","searchType":"ascii","type":"raw","src":true,"dst":true,"query":{"startTime":18000,"stopTime":1536872891,"expression":"file == *socks-https-example.pcap || file == *dns-mx.pcap"},"description":{"evil":"object"}}', $token);
  is($json->{success}, 0, "create hunt with object description fails");
  is($json->{text}, "Description must be a string", "create hunt object description error message");

# Bad description (array)
  $json = viewerPostToken("/api/hunt?arkimeRegressionUser=anonymous", '{"totalSessions":1,"name":"test hunt desc2","size":"50","search":"test search text","searchType":"ascii","type":"raw","src":true,"dst":true,"query":{"startTime":18000,"stopTime":1536872891,"expression":"file == *socks-https-example.pcap || file == *dns-mx.pcap"},"description":["arr"]}', $token);
  is($json->{success}, 0, "create hunt with array description fails");
  is($json->{text}, "Description must be a string", "create hunt array description error message");

# Make sure no hunts
  my $hunts = viewerGet("/api/hunts?all");
  delete $hunts->{nodeInfo};
  eq_or_diff($hunts, from_json('{"recordsTotal": 0, "data": [], "recordsFiltered": 0}'));

##### GOOD

# Add a valid hunt, and it should immediately run
  $json = viewerPostToken("/api/hunt?arkimeRegressionUser=anonymous", '{"totalSessions":1,"name":"test hunt 13~`!@#$%^&*()[]{};<>?/`","size":"50","search":"test search text","searchType":"ascii","type":"raw","src":true,"dst":true,"query":{"startTime":18000,"stopTime":1536872891,"expression":"file == *socks-https-example.pcap || file == *dns-mx.pcap"}}', $token);
  is ($json->{success}, 1);
  my $id1 = $json->{hunt}->{id};

# Make sure the hunt's name doesn't contain special chars
  is ($json->{hunt}->{name}, "test hunt 13", "Strip special chars");

# cancel hunt
  my $canceljson = viewerPutToken("/api/hunt/$id1/cancel?arkimeRegressionUser=anonymous", "{}", $token);
  is ($canceljson->{success}, 1, "can cancel a hunt");

# Hunt should finish
  viewerGet("/regressionTests/processHuntJobs");

  $hunts = viewerGet("/api/hunts?arkimeRegressionUser=user2&history=true");
  is (@{$hunts->{data}}, 1, "Add hunt 1");

# user2 shouldn't see id, query, search, searchType, userId
  my $item = $hunts->{data}->[0];
  is($item->{id}, '');
  is($item->{search}, '');
  is($item->{searchType}, '');
  is($item->{userId}, '');
  ok(! exists $item->{query});

# If the user is not an admin they can only delete their own hunts
  $json = viewerDeleteToken("/api/hunt/$id1?arkimeRegressionUser=user2", $otherToken);
  is ($json->{text}, "You cannot change another user's hunt unless you have admin privileges");

  $hunts = viewerGet("/api/hunts?history=true");
  is (@{$hunts->{data}}, 1, "Non admin user cannot delete another user's hunt");

# Should be able to filter hunts by searchTerm
  $hunts = viewerGet("/api/hunts?history=true&searchTerm=test+hunt+13");
  is (@{$hunts->{data}}, 1, "searchTerm match");
  $hunts = viewerGet("/api/hunts?history=true&searchTerm=zzznomatch");
  is (@{$hunts->{data}}, 0, "searchTerm no match");

  $json = viewerPostToken("/api/hunt?arkimeRegressionUser=user2", '{"totalSessions":1,"name":"test hunt 14","size":"50","search":"test search text","searchType":"ascii","type":"raw","src":true,"dst":true,"query":{"startTime":18000,"stopTime":1536872891,"expression":"file == *socks-https-example.pcap || file == *dns-mx.pcap"}}', $otherToken);

  viewerGet("/regressionTests/processHuntJobs");

  #$hunts = viewerGet("/api/hunts?history=true&all=true");
  $hunts = viewerGet("/api/hunts?all=true");
  is (@{$hunts->{data}}, 2, "Add hunt 2");

  my $id2 = $json->{hunt}->{id};

  $json = viewerDeleteToken("/api/hunt/$id2?arkimeRegressionUser=user2", $otherToken);
  is ($json->{text}, "Deleted hunt successfully");

  $hunts = viewerGet("/api/hunts?history=true");
  is (@{$hunts->{data}}, 1, "User can remove their own hunt");

# If the user is not an admin they can only pause their own hunts
  $json = viewerPostToken("/api/hunt?arkimeRegressionUser=anonymous", '{"totalSessions":1,"name":"test hunt 15~`!@#$%^&*()[]{};<>?/`","size":"50","search":"test search text","searchType":"ascii","type":"raw","src":true,"dst":true,"query":{"startTime":18000,"stopTime":1536872891,"expression":"file == *socks-https-example.pcap || file == *dns-mx.pcap"}}', $token);
  my $id3 = $json->{hunt}->{id};

  $json = viewerPutToken("/api/hunt/$id3/pause?arkimeRegressionUser=user2", "{}", $otherToken);
  is ($json->{text}, "You cannot change another user\'s hunt unless you have admin privileges", "Non admin user cannot pause another user's hunt");

# If the user is not an admin they can only play their own hunts
  $json = viewerPutToken("/api/hunt/$id3/play?arkimeRegressionUser=user2", "{}", $otherToken);
  is ($json->{text}, "You cannot change another user\'s hunt unless you have admin privileges", "Non admin user cannot pause another user's hunt");

  viewerGet("/regressionTests/processHuntJobs");

  $json = viewerDeleteToken("/api/hunt/$id3?arkimeRegressionUser=anonymous", $token);
  is ($json->{text}, "Deleted hunt successfully");

# Admin can delete any hunt
  $json = viewerPostToken("/api/hunt?arkimeRegressionUser=user2", '{"totalSessions":1,"name":"test hunt 16","size":"50","search":"test search text","searchType":"ascii","type":"raw","src":true,"dst":true,"query":{"startTime":18000,"stopTime":1536872891,"expression":"file == *socks-https-example.pcap || file == *dns-mx.pcap"}}', $otherToken);
  my $id4 = $json->{hunt}->{id};

  viewerGet("/regressionTests/processHuntJobs");

  $json = viewerDeleteToken("/api/hunt/$id4?arkimeRegressionUser=anonymous", $token);
  is ($json->{text}, "Deleted hunt successfully");

  $hunts = viewerGet("/api/hunts?history=true");
  my $found = 0;
  foreach my $item (@{$hunts->{data}}) {
    if ($item->{id} eq $id4) {
      $found = 1;
      last;
    }
  }
  is ($found, 0, "Admin can remove any hunt");

# should be able to run a hunt with a view
  $json = viewerPostToken("/api/view?arkimeRegressionUser=user2", '{"name": "tls", "expression": "protocols == tls", "users": "user2,user3", "roles":["arkimeUser"]}', $otherToken);
  my $viewId = $json->{view}->{id};
  $json = viewerPostToken("/api/hunt?arkimeRegressionUser=user2", '{"totalSessions":1,"name":"test hunt 13~`!@#$%^&*()[]{};<>?/`","size":"50","search":"test search text","searchType":"ascii","type":"raw","src":true,"dst":true,"query":{"startTime":18000,"stopTime":1536872891,"view":"' . $viewId . '"}}', $otherToken);
  is ($json->{success}, 1, "can run a hunt with a view");
  my $id5 = $json->{hunt}->{id};

# hunt bad regex
  $json = viewerPostToken("/api/hunt?arkimeRegressionUser=user2", '{"totalSessions":1,"name":"badhunt","size":"50","search":"bad[","searchType":"regex","type":"raw","src":true,"dst":true,"query":{"startTime":18000,"stopTime":1536872891,"expression":"file == *socks-https-example.pcap || file == *dns-mx.pcap"}}', $otherToken);
  my $id6 = $json->{hunt}->{id};

  viewerGet("/regressionTests/processHuntJobs");

  $hunts = viewerGet("/api/hunts?all");
  my ($viewHunt, $badHunt);
  foreach my $item (@{$hunts->{data}}) {
    if ($item->{id} eq $id5) {
      $viewHunt = $item;
    }
    if ($item->{id} eq $id6) {
      $badHunt = $item;
    }
  }

# verify viewHunt and badHunt
  is($viewHunt->{query}->{view}, $viewId, "hunt has a view applied");
  is($viewHunt->{unrunnable}, undef, "hunt should be runnable");

  is($badHunt->{unrunnable}, 1, "hunt should be unrunnable");

# add a hunt that is shared with another user
  $json = viewerPostToken("/api/hunt?arkimeRegressionUser=anonymous", '{"users":"sac-huntuser","totalSessions":1,"name":"shared hunt","size":"50","search":"test search text","searchType":"ascii","type":"raw","src":true,"dst":true,"query":{"startTime":18000,"stopTime":1536872891,"expression":"file == *socks-https-example.pcap || file == *dns-mx.pcap"}}', $token);
  is ($json->{hunt}->{users}->[0], "sac-huntuser", "hunt should have a user on creation");
  my $id7 = $json->{hunt}->{id};
  viewerGet("/regressionTests/processHuntJobs");

# remove a user from a hunt
  esGet("/_flush");
  esGet("/_refresh");
  sleep(1); # Wait for user to be set or else test after next fails
  $json = viewerDeleteToken("/api/hunt/$id7/user/sac-huntuser?arkimeRegressionUser=anonymous", $token);
  is (scalar @{$json->{users}}, 0, "hunt should have no users");

  esGet("/_flush");
  esGet("/_refresh");
  sleep(1);

# can't delete a user from an hunt with no users
  $json = viewerDeleteToken("/api/hunt/$id7/user/sac-huntuser?arkimeRegressionUser=anonymous", $token);
  is($json->{success}, 0, "can't delete a user from a hunt with no users");
  is($json->{i18n}, "api.hunts.noUsersWithAccess", "no users with access i18n");

# add a user to a hunt
  $json = viewerPostToken("/api/hunt/$id7/users?arkimeRegressionUser=anonymous", '{"users":"sac-huntuser"}', $token);
  is ($json->{users}->[0], "sac-huntuser", "hunt should have a user added");

# can't add an unknown user to a hunt
  $json = viewerPostToken("/api/hunt/$id7/users?arkimeRegressionUser=anonymous", '{"users":"unknownuser"}', $token);
  is($json->{success}, 0, "hunt should show error if no users are added");
  is($json->{i18n}, "api.hunts.unableToValidateUsers", "unable to validate users i18n");

# hunt should not add and send back invalid users
  $json = viewerDeleteToken("/api/hunt/$id7/user/sac-huntuser?arkimeRegressionUser=anonymous", $token);
  $json = viewerPostToken("/api/hunt/$id7/users?arkimeRegressionUser=anonymous", '{"users":"sac-huntuser,unknownuser"}', $token);
  is (scalar @{$json->{users}}, 1, "hunt should not add an unknown user");
  is ($json->{invalidUsers}->[0], "unknownuser", "hunt should send back invalid users");

# can't add empty users
  $json = viewerPostToken("/api/hunt/$id7/users?arkimeRegressionUser=anonymous", '{}', $token);
  is($json->{success}, 0, "hunt can't add empty users");
  is($json->{i18n}, "api.hunts.usersMustBeCommaSeparated", "empty users i18n");

# can't add missing users
  $json = viewerPostToken("/api/hunt/$id7/users?arkimeRegressionUser=anonymous", '{"users":""}', $token);
  is($json->{success}, 0, "hunt can't add missing users");
  is($json->{i18n}, "api.hunts.usersMustBeCommaSeparated", "missing users i18n");

# can't delete an unknown user
  $json = viewerDeleteToken("/api/hunt/$id7/user/unknownuser?arkimeRegressionUser=anonymous", $token);
  is($json->{success}, 0, "can't delete unknown user from hunt");
  is($json->{i18n}, "api.hunts.userNoAccess", "user no access i18n");

# remove hunt id and name from sessions
  $json = viewerPutToken("/api/hunt/$id7/removefromsessions?arkimeRegressionUser=anonymous", "{}", $token);
  is ($json->{success}, 0, "can't remove hunt name and id from hunts with no matches");
  $json = viewerPostToken("/api/hunt?arkimeRegressionUser=anonymous", '{"totalSessions":1,"name":"test hunt","size":"50","search":"coconut","searchType":"ascii","type":"raw","src":true,"dst":true,"query":{"startTime":18000,"stopTime":1536872891,"expression":"file == *v6.pcap"}}', $token);
  my $id8 = $json->{hunt}->{id};
  cmp_ok($json->{hunt}->{totalSessions}, '>', 1, "hunt totalSessions is counted by the server");
  viewerGet("/regressionTests/processHuntJobs");
  $json = viewerPutToken("/api/hunt/$id8/removefromsessions?arkimeRegressionUser=anonymous", "{}", $token);
  is ($json->{success}, 1, "can remove hunt name and id from sessions");

# can update hunt description
  $json = viewerPutToken("/api/hunt/$id7", '{"description":"awesome new description"}', $token);
  is ($json->{success}, 1, "can update hunt description");

  $hunts = viewerGet("/api/hunts?all");
  is ($hunts->{recordsTotal}, 5, 'Wrong number of hunts');
  is (sharedHunt($hunts)->{description}, "awesome new description", "description updated");

# validate that user can't access hunt secret fields because of hunt roles
  $hunts = viewerGetToken("/api/hunts?all&arkimeRegressionUser=user3", $nonadminToken);
  my ($viewHunt, $badHunt);
  foreach my $item (@{$hunts->{data}}) {
    is ($item->{id}, "", "should be missing id field");
    is ($item->{userId}, "", "should be missing userId field");
    is ($item->{search}, "", "should be missing search field");
    is ($item->{searchType}, "", "should be missing searchType field");
    is ($item->{query}, undef, "should be missing query field");
  }

# empty roles array should still hide secrets
  $json = viewerPutToken("/api/hunt/$id7", '{"roles":[]}', $token);
  is ($json->{success}, 1, "can set empty roles");
  $hunts = viewerGetToken("/api/hunts?all&arkimeRegressionUser=user3", $nonadminToken);
  is (sharedHunt($hunts)->{id}, "", "empty roles: should hide id");
  is (sharedHunt($hunts)->{search}, "", "empty roles: should hide search");
  is (sharedHunt($hunts)->{description}, undef, "empty roles: should hide description");
  ok (defined sharedHunt($hunts)->{name}, "empty roles: still shows name");

# can update hunt roles
  $json = viewerPutToken("/api/hunt/$id7", '{"roles":["arkimeUser"]}', $token);
  is ($json->{success}, 1, "can update hunt roles");
  $hunts = viewerGet("/api/hunts?all");
  is ($hunts->{recordsTotal}, 5, 'Wrong number of hunts');
  is (sharedHunt($hunts)->{roles}->[0], "arkimeUser", "roles updated");

# validate that user can access hunt secrets now that the role is set
  $hunts = viewerGetToken("/api/hunts?all&arkimeRegressionUser=user3", $nonadminToken);
  ok(exists sharedHunt($hunts)->{id});
  isnt(sharedHunt($hunts)->{id}, "", "should have id field");
  ok(exists sharedHunt($hunts)->{userId});
  isnt(sharedHunt($hunts)->{userId}, "", "should have userId field");
  ok(exists sharedHunt($hunts)->{search});
  isnt(sharedHunt($hunts)->{search}, "", "should have search field");
  ok(exists sharedHunt($hunts)->{searchType});
  isnt(sharedHunt($hunts)->{searchType}, "", "should have searchType field");
  ok(exists sharedHunt($hunts)->{query});
  isnt(sharedHunt($hunts)->{query}, undef, "should have query field");

  $hunts = multiGet("/api/hunts?all");
  is ($hunts->{recordsTotal}, 5, 'Wrong number of hunts');

# cleanup
  viewerDeleteToken("/api/hunt/$id5?arkimeRegressionUser=anonymous", $token);
  viewerDeleteToken("/api/hunt/$id6?arkimeRegressionUser=anonymous", $token);
  viewerDeleteToken("/api/hunt/$id7?arkimeRegressionUser=anonymous", $token);
  viewerDeleteToken("/api/hunt/$id8?arkimeRegressionUser=anonymous", $token);
  viewerDeleteToken("/api/view/$viewId?arkimeRegressionUser=user2", $otherToken);

##  Now test hunts
  my (%HUNTS, %RESULTS);


  # Create 6 hunts based on the search type and search string
  sub createHunts {
    my ($stype, $str) = @_;

    $HUNTS{"raw-$stype-both-$str"} = viewerPostToken("/api/hunt?arkimeRegressionUser=sac-huntuser", '{"totalSessions":1,"name":"' . "raw-$stype-both-$str-$$" . '", "size":"50","search":"' . $str . '","searchType":"' . $stype . '","type":"raw","src":true,"dst":true,"query":{"startTime":18000,"stopTime":1536872891, "expression": "file == *http-wrapped-header.pcap"}}', $hToken);
    $HUNTS{"raw-$stype-src-$str"} = viewerPostToken("/api/hunt?arkimeRegressionUser=sac-huntuser", '{"totalSessions":1,"name":"' . "raw-$stype-src-$str-$$" . '", "size":"50","search":"' . $str . '","searchType":"' . $stype . '","type":"raw","src":true,"dst":false,"query":{"startTime":18000,"stopTime":1536872891, "expression": "file == *http-wrapped-header.pcap"}}', $hToken);
    $HUNTS{"raw-$stype-dst-$str"} = viewerPostToken("/api/hunt?arkimeRegressionUser=sac-huntuser", '{"totalSessions":1,"name":"' . "raw-$stype-dst-$str-$$" . '", "size":"50","search":"' . $str . '","searchType":"' . $stype . '","type":"raw","src":false,"dst":true,"query":{"startTime":18000,"stopTime":1536872891, "expression": "file == *http-wrapped-header.pcap"}}', $hToken);
    $HUNTS{"reassembled-$stype-both-$str"} = viewerPostToken("/api/hunt?arkimeRegressionUser=sac-huntuser", '{"totalSessions":1,"name":"' . "reassembled-$stype-both-$str-$$" . '", "size":"50","search":"' . $str . '","searchType":"' . $stype . '","type":"reassembled","src":true,"dst":true,"query":{"startTime":18000,"stopTime":1536872891, "expression": "file == *http-wrapped-header.pcap"}}', $hToken);
    $HUNTS{"reassembled-$stype-src-$str"} = viewerPostToken("/api/hunt?arkimeRegressionUser=sac-huntuser", '{"totalSessions":1,"name":"' . "reassembled-$stype-src-$str-$$" . '", "size":"50","search":"' . $str . '","searchType":"' . $stype . '","type":"reassembled","src":true,"dst":false,"query":{"startTime":18000,"stopTime":1536872891, "expression": "file == *http-wrapped-header.pcap"}}', $hToken);
    $HUNTS{"reassembled-$stype-dst-$str"} = viewerPostToken("/api/hunt?arkimeRegressionUser=sac-huntuser", '{"totalSessions":1,"name":"' . "reassembled-$stype-dst-$str-$$" . '", "size":"50","search":"' . $str . '","searchType":"' . $stype . '","type":"reassembled","src":false,"dst":true,"query":{"startTime":18000,"stopTime":1536872891, "expression": "file == *http-wrapped-header.pcap"}}', $hToken);
  }

  # Check hunt vars given name and what the match count should be
  sub checkHunt {
      my ($name, $match, $checkResults) = @_;
      my $id = $HUNTS{$name}->{hunt}->{id};
      my $hname = $HUNTS{$name}->{hunt}->{name};
      my $result = $RESULTS{$id};
      is ($result->{status}, 'finished', "$name finished check");
      is ($result->{searchedSessions}, 1, "$name searchedSessions check");
      is ($result->{totalSessions}, 1, "$name totalSessions check");
      is ($result->{matchedSessions}, $match, "$name match check");

      if ($checkResults) {
          countTest($match, "date=-1&expression=" . uri_escape("huntId=$id"));
          countTest($match, "date=-1&expression=" . uri_escape("huntName=$hname"));
      }
  }


  createHunts("ascii", "Get");
  createHunts("ascii", "Gif");

  createHunts("asciicase", "Get");
  createHunts("asciicase", "Gif");

  createHunts("asciicase", "GET");

  createHunts("regex", "G..89");

  createHunts("hex", "766d663d");
  createHunts("hexregex", "766..63d");

  # create a hunt for regex dos
  $HUNTS{"raw-regex-both-(.*a){25}x"} = viewerPostToken("/api/hunt?arkimeRegressionUser=sac-huntuser", '{"totalSessions":67,"name":"' . "raw-regex-both-(.*a){25}x-$$" . '", "size":"50","search":"(.*a){25}x","searchType":"regex","type":"raw","src":true,"dst":true,"query":{"startTime":1430916462,"stopTime":1569170858,"expression":"tags != bdat* && tags != scheme*"}}', $hToken);

  # create a src only hunt on gre keepalives, packets that can't be decoded are still searched
  $HUNTS{"raw-hex-src-undecoded"} = viewerPostToken("/api/hunt?arkimeRegressionUser=sac-huntuser", '{"totalSessions":2,"name":"' . "raw-hex-src-undecoded-$$" . '", "size":"50","search":"0a093501","searchType":"hex","type":"raw","src":true,"dst":false,"query":{"startTime":1748737100,"stopTime":1748737200,"expression":"file == *tunnel_synthetic.pcap && ip == 10.9.53.1 && ip.protocol == gre"}}', $hToken);

  # Actually process the hunts
  viewerGet("/regressionTests/processHuntJobs");

  # create hash of results
  $hunts = viewerGet("/api/hunts?history=true");
  foreach my $item (@{$hunts->{data}}) {
      $RESULTS{$item->{id}} = $item;
  }

  # Check results
  checkHunt("raw-ascii-both-Get", 1, 1);
  checkHunt("raw-ascii-src-Get", 1, 1);
  checkHunt("raw-ascii-dst-Get", 0, 1);
  checkHunt("reassembled-ascii-both-Get", 1, 1);
  checkHunt("reassembled-ascii-src-Get", 1, 1);
  checkHunt("reassembled-ascii-dst-Get", 0, 1);

  checkHunt("raw-ascii-both-Gif", 1);
  checkHunt("raw-ascii-src-Gif", 0);
  checkHunt("raw-ascii-dst-Gif", 1);
  checkHunt("reassembled-ascii-both-Gif", 1);
  checkHunt("reassembled-ascii-src-Gif", 0);
  checkHunt("reassembled-ascii-dst-Gif", 1);

  checkHunt("raw-asciicase-both-Get", 0);
  checkHunt("raw-asciicase-src-Get", 0);
  checkHunt("raw-asciicase-dst-Get", 0);
  checkHunt("reassembled-asciicase-both-Get", 0);
  checkHunt("reassembled-asciicase-src-Get", 0);
  checkHunt("reassembled-asciicase-dst-Get", 0);

  checkHunt("raw-asciicase-both-Gif", 0);
  checkHunt("raw-asciicase-src-Gif", 0);
  checkHunt("raw-asciicase-dst-Gif", 0);
  checkHunt("reassembled-asciicase-both-Gif", 0);
  checkHunt("reassembled-asciicase-src-Gif", 0);
  checkHunt("reassembled-asciicase-dst-Gif", 0);

  checkHunt("raw-asciicase-both-GET", 1);
  checkHunt("raw-asciicase-src-GET", 1);
  checkHunt("raw-asciicase-dst-GET", 0);
  checkHunt("reassembled-asciicase-both-GET", 1);
  checkHunt("reassembled-asciicase-src-GET", 1);
  checkHunt("reassembled-asciicase-dst-GET", 0);

  checkHunt("raw-regex-both-G..89", 1);
  checkHunt("raw-regex-src-G..89", 0);
  checkHunt("raw-regex-dst-G..89", 1);
  checkHunt("reassembled-regex-both-G..89", 1);
  checkHunt("reassembled-regex-src-G..89", 0);
  checkHunt("reassembled-regex-dst-G..89", 1);

  checkHunt("raw-hex-both-766d663d", 1);
  checkHunt("raw-hex-src-766d663d", 1);
  checkHunt("raw-hex-dst-766d663d", 0);
  checkHunt("reassembled-hex-both-766d663d", 1);
  checkHunt("reassembled-hex-src-766d663d", 1);
  checkHunt("reassembled-hex-dst-766d663d", 0);

  checkHunt("raw-hexregex-both-766..63d", 1);
  checkHunt("raw-hexregex-src-766..63d", 1);
  checkHunt("raw-hexregex-dst-766..63d", 0);
  checkHunt("reassembled-hexregex-both-766..63d", 1);
  checkHunt("reassembled-hexregex-src-766..63d", 1);
  checkHunt("reassembled-hexregex-dst-766..63d", 0);

  # check results for regex dos
  my $id = $HUNTS{"raw-regex-both-(.*a){25}x"}->{hunt}->{id};
  my $result = $RESULTS{$id};
  is ($result->{status}, 'finished', "raw-regex-both-(.*a){25}x finished check");
  is ($result->{searchedSessions}, 81, "raw-regex-both-(.*a){25}x searchedSessions check");
  is ($result->{totalSessions}, 81, "raw-regex-both-(.*a){25}x totalSessions check");
  is ($result->{matchedSessions}, 0, "raw-regex-both-(.*a){25}x match check");

  $result = $RESULTS{$HUNTS{"raw-hex-src-undecoded"}->{hunt}->{id}};
  is ($result->{status}, 'finished', "raw-hex-src-undecoded finished check");
  is ($result->{searchedSessions}, 2, "raw-hex-src-undecoded searchedSessions check");
  is ($result->{totalSessions}, 2, "raw-hex-src-undecoded totalSessions check");
  is ($result->{matchedSessions}, 2, "raw-hex-src-undecoded match check");

# cleanup
  $json = viewerDeleteToken("/api/user/sac-huntuser", $token);
  viewerDeleteToken("/api/hunt/$id1?arkimeRegressionUser=anonymous", $token);
  viewerDeleteToken("/api/hunt/$id3?arkimeRegressionUser=anonymous", $token);
  clearIndex("tests_hunts");
  viewerDeleteToken("/api/view/${viewId}?arkimeRegressionUser=user2", $otherToken);
