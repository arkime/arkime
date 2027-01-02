use Test::More tests => 115;
use Cwd;
use URI::Escape;
use ArkimeTest;
use JSON;
use Test::Differences;
use Data::Dumper;
use Time::HiRes;
use IO::Socket::INET;
use HTTP::Request;
use strict;

my $pwd = "*/pcap";


sub get {
my ($url) = @_;

    my $json = viewerGet($url);
    my $mjson = multiGet($url);

    eq_or_diff($mjson, $json, "single doesn't match multi for $url", { context => 3 });

    return $json
}

# History is written after the response is sent, so poll for it instead of sleeping
# Waits well past the usual 10s, so a row that is only late still passes. When
# it never shows, says what history has instead and what the viewer logged, to
# tell a late row from one that was never written
sub waitForHistory {
my ($url, $check) = @_;

    my $start = Time::HiRes::time();
    return if (waitUntil(sub { $check->(viewerGet($url)) }, 30));

    diag sprintf("history row not found after %.1fs, now %d, %s", Time::HiRes::time() - $start, time(), $url);
    my $json = viewerGet($url);
    my @rows = @{$json->{data} // []};
    diag "  history has " . scalar(@rows) . " rows, the newest:";
    foreach my $row (@rows[0 .. ($#rows < 2 ? $#rows : 2)]) {
        diag sprintf("  ts %s api %s range %s uiPage %s expression %s query %s", map { substr($row->{$_} // '-', 0, 120) } qw(timestamp api range uiPage expression query));
    }
    diag "  viewer log:\n" . `grep -n 'log history' /tmp/arkime.test 2>/dev/null | tail -5; tail -15 /tmp/arkime.test 2>/dev/null | cut -c1-300`;
}

# History timestamps are in seconds and the tests check the newest item, so the
# next request has to start in a later second than the last one
sub nextSecond {
    my $now = Time::HiRes::time();
    Time::HiRes::sleep(int($now) + 1.01 - $now);
}

# Wait for the newest anonymous sessions history item to pass $check
sub waitForNewestSessions {
my ($check) = @_;

    waitForHistory("/api/histories?userId=anonymous&api=sessions&sortField=timestamp&desc=true", sub { $_[0]->{data}->[0] && $check->($_[0]->{data}->[0]) });
}

    my $token = getTokenCookie();
    my $otherToken = getTokenCookie('historytest1');

# Clear all history
    viewerGet("/regressionTests/deleteAllHistory");
    viewerGet2("/regressionTests/deleteAllHistory");
    sleep(1);
    esGet("/_flush");
    esGet("/_refresh");

# Make a request
    countTest(4, "arkimeRegressionUser=historytest1&date=-1&expression=" . uri_escape("(file=$pwd/socks-https-example.pcap||file=$pwd/dns-mx.pcap)&&tags=domainwise"));
    waitForHistory("/api/histories?arkimeRegressionUser=historytest1", sub { $_[0]->{recordsFiltered} >= 1 });
    esGet("/_flush");
    esGet("/_refresh");

# See if recorded, should be the only item that is ours
    my $json = viewerGet("/api/histories?arkimeRegressionUser=historytest1");
    is ($json->{recordsFiltered}, 1, "Test1: recordsFiltered");
    my $item = $json->{data}->[0];
    is ($item->{expression}, "(file=$pwd/socks-https-example.pcap||file=$pwd/dns-mx.pcap)&&tags=domainwise", "Test1: expression");
    is ($item->{uiPage}, "sessions", "Test1: uiPage");
    is ($item->{api}, "/sessions.json", "Test1: api");
    is ($item->{query}, "arkimeRegressionUser=historytest1&date=-1&expression=(file=*/pcap/socks-https-example.pcap||file=*/pcap/dns-mx.pcap)&&tags=domainwise", "Test1: query");
    is ($item->{userId}, "historytest1", "Test1: userId");
    is ($item->{recordsReturned}, 4, "Test1: recordsReturned");
    is ($item->{recordsFiltered}, 4, "Test1: recordsFiltered");
    cmp_ok ($item->{recordsTotal}, '>=', 80, "recordsTotal");

# Check Multi
    my $mjson = multiGet("/api/histories?arkimeRegressionUser=historytest1");
    my $index = $json->{data}->[0]->{index};
    delete $json->{data}->[0]->{index};
    delete $mjson->{data}->[0]->{index};
    delete $mjson->{data}->[0]->{cluster};
    eq_or_diff($mjson, $json, "multi Test1", { context => 3 });
    $json->{data}->[0]->{index} = $index;

# Make sure another user doesn't see our history
    $json = get("/api/histories?arkimeRegressionUser=historytest2");
    is ($json->{recordsFiltered}, 0, "Test2: recordsFiltered");

# Make sure another user doesn't see our history when time given
    $json = get("/api/histories?arkimeRegressionUser=historytest2&startTime=0&stopTime=2147483647");
    is ($json->{recordsFiltered}, 0, "Test2: recordsFiltered");

# Make sure can't request someone elses
    $json = get("/api/histories?arkimeRegressionUser=historytest2&userId=historytest1");
    is($json->{success}, 0, "can't request someone else's history");
    is($json->{i18n}, "api.history.needAdminPrivileges", "need admin privileges i18n");

# Make sure can't request ours with wildcard
    $json = get("/api/histories?arkimeRegressionUser=historytest2&userId=historytest2*");
    is($json->{success}, 0, "can't request with wildcard");
    is($json->{i18n}, "api.history.needAdminPrivileges", "need admin privileges wildcard i18n");

# An admin user should see everything, find it
    $json = viewerGet("/api/histories");
    cmp_ok ($json->{recordsFiltered}, ">=", 1, "Test3: recordsFiltered");

    my $found = 0;
    foreach my $item2 (@{$json->{data}}) {
        if ($item2->{id} eq $item->{id}) {
            $found = 1;
            last;
        }
    }
    is ($found, 1, "Test3: Found id in all");

# Should be able to pass in userId and api params
    $json = viewerGet("/api/histories?userId=historytest1&api=sessions");
    is ($json->{recordsFiltered}, 1, "Test4: recordsFiltered");
    my $item = $json->{data}->[0];
    is ($item->{api}, "/sessions.json", "Test4: api");
    $json = viewerGet("/api/histories?userId=historytest1&api=somethingsilly");
    is ($json->{recordsFiltered}, 0, "Test4: recordsFiltered");
    $json = viewerGet("/api/histories?userId=somethingsilly&api=sessions");
    is ($json->{recordsFiltered}, 0, "Test4: recordsFiltered");

    $json = viewerGet("/api/histories?userId=historytest1*&api=sessions");
    is ($json->{recordsFiltered}, 1, "Test4b: recordsFiltered");

    $json = viewerGet("/api/histories?userId=h*&api=sessions");
    is ($json->{recordsFiltered}, 1, "Test4c: recordsFiltered");

    $json = viewerGet("/api/histories?userId=*i*&api=sessions");
    is ($json->{recordsFiltered}, 1, "Test4d: recordsFiltered");

    $json = viewerGet("/api/histories?userId=*j*&api=sessions");
    is ($json->{recordsFiltered}, 0, "Test4e: recordsFiltered");

# Should be able to filter by time range
    my $current = time;
    my $pastHour = $current - 3600;
    $json = viewerGet("/api/histories?userId=historytest1&startTime=$pastHour&stopTime=$current");
    is ($json->{recordsFiltered}, 1, "Test5: recordsFiltered");
    $json = viewerGet("/api/histories?userId=historytest1&startTime=18000&stopTime=$pastHour");
    is ($json->{recordsFiltered}, 0, "Test5: recordsFiltered");

# Should be able to filter by searchTerm
    $json = viewerGet("/api/histories?searchTerm=domainwise");
    is ($json->{recordsFiltered}, 1, "Test6: searchTerm match");
    $json = viewerGet("/api/histories?searchTerm=zzznomatch");
    is ($json->{recordsFiltered}, 0, "Test6: searchTerm no match");

# Should be able to filter by a history expression
    sub hexp {
    my ($expression, $extra) = @_;
        return viewerGet("/api/histories?" . ($extra // "userId=historytest1") . "&expression=" . uri_escape($expression));
    }
    is (hexp("api == /sessions.json")->{recordsFiltered}, 1, "Expression: api path");
    is (hexp("api == /sessions.json && records.filtered == 4")->{recordsFiltered}, 1, "Expression: and");
    is (multiGet("/api/histories?userId=historytest1&expression=" . uri_escape("api == /sessions.json && records.filtered == 4"))->{recordsFiltered}, 1, "Expression: and, multi");
    is (hexp("records.filtered > 4")->{recordsFiltered}, 0, "Expression: greater than");
    is (hexp("records.returned >= 4 && page == sessions && method == GET")->{recordsFiltered}, 1, "Expression: page and method");
    is (hexp("expression == *DOMAINWISE*")->{recordsFiltered}, 1, "Expression: text contains, case ignored");
    is (hexp("expression == *zzznomatch*")->{recordsFiltered}, 0, "Expression: text contains no match");
    is (hexp("api == /.*sess.*/")->{recordsFiltered}, 1, "Expression: regex");
    is (hexp("api == /sess.*/")->{recordsFiltered}, 0, "Expression: regex matches the whole value");
    is (hexp("api == [/api/nothing,/sessions.json]")->{recordsFiltered}, 1, "Expression: list");
    is (hexp("!(api == /sessions.json) || query.time < 0")->{recordsFiltered}, 0, "Expression: not and or");
    is (hexp("view == EXISTS!")->{recordsFiltered}, 0, "Expression: exists");
    is (hexp("api != /api/nothing && user == historytest1")->{recordsFiltered}, 1, "Expression: not equal and user");
    is (hexp("domainwise")->{recordsFiltered}, 1, "Expression: plain text");
    is (hexp("zzznomatch")->{recordsFiltered}, 0, "Expression: plain text no match");
    like (hexp("nosuchfield == 1")->{text}, qr/Unknown field nosuchfield/, "Expression: unknown field");
    like (hexp("query.time > abc")->{text}, qr/abc is not a number/, "Expression: bad number");
    like (hexp("query.time > 3000000000")->{text}, qr/out of range/, "Expression: number past an integer");

# A user that isn't an admin can't search or see the admin only fields
    is (hexp("api == /sessions.json", "arkimeRegressionUser=historytest1")->{recordsFiltered}, 1, "Expression: own history");
    like (hexp("forced.expression == EXISTS!", "arkimeRegressionUser=historytest1")->{text}, qr/Unknown field forced.expression/, "Expression: forced.expression is admin only");
    is (viewerGet("/api/histories?arkimeRegressionUser=historytest1&exists=forcedExpression")->{recordsFiltered}, 1, "exists ignores admin only fields");
    is (viewerGet("/api/histories?arkimeRegressionUser=historytest1&exists=nosuchfield")->{recordsFiltered}, 1, "exists ignores unknown fields");

# Values for the expression autocomplete
    $json = viewerGet("/api/histories/values?field=api&userId=historytest1");
    eq_or_diff ($json->{data}, ["/sessions.json"], "Values: api");
    $json = viewerGet("/api/histories/values?field=api&userId=historytest1&autocomplete=SESS");
    eq_or_diff ($json->{data}, ["/sessions.json"], "Values: api autocomplete");
    $json = viewerGet("/api/histories/values?field=api&userId=historytest1&autocomplete=zzz");
    eq_or_diff ($json->{data}, [], "Values: api autocomplete no match");
    $json = viewerGet("/api/histories/values?field=user&arkimeRegressionUser=historytest1");
    eq_or_diff ($json->{data}, ["historytest1"], "Values: a user only sees their own");
    $json = viewerGet("/api/histories/values?field=expression");
    is ($json->{success}, 0, "Values: not for text fields");
    $json = viewerGet("/api/histories/values?field=constructor");
    is ($json->{success}, 0, "Values: not for Object properties");

# isPP sortField should be rejected
    $json = viewerGet("/api/histories?sortField=__proto__");
    is ($json->{success}, 0, "isPP sortField rejected");
    is ($json->{text}, "Invalid value for sortField", "isPP sortField error text");

# Can't delete items when not admin
    $json = viewerDeleteToken("/api/history/$item->{id}?arkimeRegressionUser=historytest1", $otherToken);
    eq_or_diff($json, from_json('{"success": false, "text": "You do not have permission to access this resource", "i18n": "api.users.noPermission"}', {relaxed => 1}), "Test Delete Not Admin", { context => 3 });

# Delete item, the index older clients send along is ignored
    $json = viewerDeleteToken("/api/history/$item->{id}?index=evil_nothistory", $token);
    is($json->{success}, 1, "Test Delete success");
    is($json->{i18n}, "api.history.deletedSuccessfully", "Test Delete i18n");
    waitForHistory("/api/histories?userId=anonymous&api=/api/history/", sub { $_[0]->{recordsFiltered} >= 1 });
    esGet("/_refresh");

# Make sure gone
    $json = get("/api/histories?arkimeRegressionUser=historytest1");
    is ($json->{recordsFiltered}, 0, "Should be no items");

# An admin user should see forced expressions for users
    # create a user with a forced expression
    $json = viewerPostToken("/api/user", '{"userId": "sac-historytest3", "userName": "UserName", "enabled":true, "password":"password","expression":"protocols == udp", "roles": ["arkimeUser"]}', $token);
    sleep(1);
    esGet("/_refresh");
    esGet("/_flush");

    # issue a request as the user with the forced expression
    countTest(1, "arkimeRegressionUser=sac-historytest3&date=-1&expression=" . uri_escape("(file=$pwd/socks-https-example.pcap||file=$pwd/dns-mx.pcap)&&tags=domainwise"));
    # both the create user and the search items are needed below
    waitForHistory("/api/histories?userId=anonymous", sub { $_[0]->{recordsFiltered} >= 1 });
    waitForHistory("/api/histories?userId=sac-historytest3", sub { $_[0]->{recordsFiltered} >= 1 });
    esGet("/_refresh");
    esGet("/_flush");

    # find and delete the user/create history item
    $json = viewerGet("/api/histories?arkimeRegressionUser=anonymous");
    $item = $json->{data}->[0];
    $json = viewerDeleteToken("/api/history/$item->{id}?index=$item->{index}", $token);

    # confirm that the forced expression is visible to admin
    $json = viewerGet("/api/histories");
    my $found2 = 0;
    foreach my $item3 (@{$json->{data}}) {
        if ($item3->{forcedExpression} eq "(protocols == udp)") {
            $found2 = 1;
            last;
        }
    }
    is ($found2, 1, "Admin should see forcedExpression in history");

# A nonadmin user should not see forcedExpression
  $json = viewerGet("/api/histories?arkimeRegressionUser=sac-historytest3");

  my $found3 = 0;
  foreach my $item4 (@{$json->{data}}) {
      if ($item4->{forcedExpression} eq "(protocols == udp)") {
          $found3 = 1;
          last;
      }
  }
  is ($found3, 0, "Non admin should not see forcedExpression in history");

  # delete the history item with the forced expression through multi
  $item = $json->{data}->[0];
  $json = multiDeleteToken("/api/history/$item->{id}?cluster=test", $token);
  is($json->{i18n}, "api.history.deletedSuccessfully", "multi delete i18n");
  esGet("/_refresh");
  $json = viewerDeleteToken("/api/history/$item->{id}", $token);
  is($json->{i18n}, "api.history.notFound", "deleted item is not found");

# Delete Users
    $json = viewerDeleteToken("/api/user/historytest1", $token);
    esGet("/_refresh");
    esGet("/_flush");

    nextSecond();
    $json = viewerDeleteToken("/api/user/sac-historytest3", $token);
    waitForHistory("/api/histories?arkimeRegressionUser=anonymous&api=/api/user/", sub { $_[0]->{recordsFiltered} >= 2 });
    esGet("/_refresh");
    esGet("/_flush");

# Deleting a history item is itself history
    $json = viewerGet("/api/histories?arkimeRegressionUser=anonymous&api=/api/history/");
    cmp_ok ($json->{recordsFiltered}, '>=', 1, "History delete: logged");
    is ($json->{data}->[0]->{method}, "DELETE", "History delete: method");

# Check history for delete, the history deletes above are anonymous too
    $json = viewerGet("/api/histories?arkimeRegressionUser=anonymous&api=/api/user/&sortField=timestamp&desc=true");
    is ($json->{recordsFiltered}, 2, "Delete: recordsFiltered");
    $item = $json->{data}->[0];
    is ($item->{api}, "/api/user/sac-historytest3", "Delete: api");
    is ($item->{userId}, "anonymous", "Delete: userId");
    ok (!exists $item->{body}->{password}, "Delete: should have no password item");
    ok (!exists $item->{body}->{newPassword}, "Delete: should have no newPassword item");
    ok (!exists $item->{body}->{currentPassword}, "Delete: should have no currentPassword item");

# History records the view name + expression when a search uses a view
    $json = viewerPostToken("/api/view", '{"name": "historyview", "expression": "tags == domainwise"}', $token);
    is ($json->{success}, 1, "View: created");
    my $viewId = $json->{view}->{id};

    viewerGet("/sessions.json?date=-1&view=historyview&expression=" . uri_escape("file=$pwd/socks-https-example.pcap||file=$pwd/dns-mx.pcap"));
    waitForNewestSessions(sub { $_[0]->{view}->{name} eq "historyview" });
    esGet("/_flush");
    esGet("/_refresh");

    $json = viewerGet("/api/histories?userId=anonymous&api=sessions&sortField=timestamp&desc=true");
    $item = $json->{data}->[0];
    is ($item->{view}->{name}, "historyview", "View: history has view name");
    is ($item->{view}->{expression}, "tags == domainwise", "View: history has view expression");
    is (hexp("view == historyview && view.expression == \"tags == domainwise\"", "userId=anonymous&api=sessions")->{recordsFiltered}, 1, "View: expression finds the view");
    is (hexp("view == *VIEW*", "userId=anonymous&api=sessions")->{recordsFiltered}, 1, "View: expression contains the view name");

    $json = viewerDeleteToken("/api/view/$viewId", $token);
    is ($json->{success}, 1, "View: deleted");

# A cluster in a POST body is still recorded in history
    nextSecond();
    viewerPost("/api/sessions", '{"date":-1,"cluster":"nosuchcluster","expression":"file=' . $pwd . '/dns-mx.pcap"}');
    waitForNewestSessions(sub { $_[0]->{expression} eq "file=$pwd/dns-mx.pcap" });
    esGet("/_flush");
    esGet("/_refresh");

    $json = viewerGet("/api/histories?userId=anonymous&api=sessions&sortField=timestamp&desc=true");
    is ($json->{data}->[0]->{expression}, "file=$pwd/dns-mx.pcap", "Cluster: body cluster is still recorded");

# A time range wider than an integer is still recorded in history
    nextSecond();
    viewerGet("/api/sessions?startTime=-2129218200&stopTime=2482597800&expression=" . uri_escape("file=$pwd/socks-https-example.pcap"));
    waitForNewestSessions(sub { $_[0]->{expression} eq "file=$pwd/socks-https-example.pcap" && $_[0]->{range} == 2147483647 });
    esGet("/_flush");
    esGet("/_refresh");

    $json = viewerGet("/api/histories?userId=anonymous&api=sessions&sortField=timestamp&desc=true");
    is ($json->{data}->[0]->{expression}, "file=$pwd/socks-https-example.pcap", "Range: wide range is still recorded");
    is ($json->{data}->[0]->{range}, 2147483647, "Range: range is capped");

# A reversed range below the integer minimum is still recorded in history
    nextSecond();
    viewerGet("/api/sessions?startTime=2482597800&stopTime=-2129218200&expression=" . uri_escape("file=$pwd/dns-mx.pcap"));
    waitForNewestSessions(sub { $_[0]->{expression} eq "file=$pwd/dns-mx.pcap" && $_[0]->{range} == -2147483648 });
    esGet("/_flush");
    esGet("/_refresh");

    $json = viewerGet("/api/histories?userId=anonymous&api=sessions&sortField=timestamp&desc=true");
    is ($json->{data}->[0]->{expression}, "file=$pwd/dns-mx.pcap", "Range: reversed range is still recorded");
    is ($json->{data}->[0]->{range}, -2147483648, "Range: reversed range is capped");

# Date string times are resolved the same way the query resolves them
    nextSecond();
    viewerGet("/api/sessions?startTime=2020-01-01&stopTime=2026-01-01&expression=" . uri_escape("file=$pwd/socks-https-example.pcap"));
    waitForNewestSessions(sub { $_[0]->{expression} eq "file=$pwd/socks-https-example.pcap" && $_[0]->{range} == 189388800 });
    esGet("/_flush");
    esGet("/_refresh");

    $json = viewerGet("/api/histories?userId=anonymous&api=sessions&sortField=timestamp&desc=true");
    is ($json->{data}->[0]->{expression}, "file=$pwd/socks-https-example.pcap", "Range: date string range is recorded");
    is ($json->{data}->[0]->{range}, 189388800, "Range: date string range is computed");

# A numeric 0 startTime in a POST body is still a range
    nextSecond();
    viewerPost("/api/sessions", '{"startTime":0,"stopTime":2482597800,"expression":"file=' . $pwd . '/dns-mx.pcap"}');
    waitForNewestSessions(sub { $_[0]->{expression} eq "file=$pwd/dns-mx.pcap" && $_[0]->{range} == 2147483647 });
    esGet("/_flush");
    esGet("/_refresh");

    $json = viewerGet("/api/histories?userId=anonymous&api=sessions&sortField=timestamp&desc=true");
    is ($json->{data}->[0]->{expression}, "file=$pwd/dns-mx.pcap", "Range: body startTime 0 is still recorded");
    is ($json->{data}->[0]->{range}, 2147483647, "Range: body startTime 0 range is capped");

# A dashboard's data call is the dashboard's row: uiPage arkime and the page's own
# query, while the expression stays the one the call ran
    nextSecond();
    viewerPost("/api/spigraph", '{"date":-1,"exp":"node","size":1,"expression":"file=' . $pwd . '/dns-mx.pcap","dashboardPage":"dashboard=sys%3Aoverview&expression=port+%3D%3D+53&date=-1"}');
    waitForHistory("/api/histories?userId=anonymous&api=spigraph&sortField=timestamp&desc=true", sub { $_[0]->{data}->[0] && $_[0]->{data}->[0]->{uiPage} eq "arkime" });
    esGet("/_flush");
    esGet("/_refresh");

    $json = viewerGet("/api/histories?userId=anonymous&api=spigraph&sortField=timestamp&desc=true");
    $item = $json->{data}->[0];
    is ($item->{uiPage}, "arkime", "Dashboard: uiPage is the dashboard page");
    is ($item->{query}, "dashboard=sys%3Aoverview&expression=port+%3D%3D+53&date=-1", "Dashboard: query is the page's");
    is ($item->{expression}, "file=$pwd/dns-mx.pcap", "Dashboard: expression is the call's");
    is ($item->{body}->{exp}, "node", "Dashboard: body has the call's params");
    ok (!exists $item->{body}->{dashboardPage}, "Dashboard: body has no dashboardPage");

# History rows can't be skipped by sending a value es would reject, a non-string
# expression on a by-id route returns data without parsing it
    my $historyId = viewerGet("/api/sessions?date=-1&length=1")->{data}->[0]->{id};
    viewerGet("/api/session/$historyId?expression[a]=b");
    (my $historyIdPart = $historyId) =~ s/.*://;
    waitForHistory("/api/histories?userId=anonymous&api=$historyIdPart", sub { $_[0]->{recordsFiltered} >= 1 });
    esGet("/_flush");
    esGet("/_refresh");
    $json = viewerGet("/api/histories?userId=anonymous&api=$historyIdPart");
    is ($json->{data}->[0]->{api}, "/api/session/$historyId", "Reject: non-string expression is recorded");
    is ($json->{data}->[0]->{expression}, '{"a":"b"}', "Reject: non-string expression is stored as a string");

# A value over the es keyword term limit, only possible in a POST body
    nextSecond();
    viewerPost("/api/sessions", '{"date":-1,"length":1,"historylong":"' . ("x" x 40000) . '"}');
    waitForNewestSessions(sub { length($_[0]->{query}) == 8192 });
    esGet("/_flush");
    esGet("/_refresh");
    $json = viewerGet("/api/histories?userId=anonymous&api=sessions&sortField=timestamp&desc=true");
    is (length($json->{data}->[0]->{query}), 8192, "Reject: long query is recorded truncated");

# A view's expression has no limit of its own
    my $view = viewerPostToken("/api/view", to_json({name => "historylong", expression => "port == [" . ("53," x 5000) . "53]"}), $token);
    nextSecond();
    viewerGet("/api/sessions?date=-1&length=1&view=$view->{view}->{id}");
    waitForNewestSessions(sub { defined $_[0]->{view} });
    esGet("/_flush");
    esGet("/_refresh");
    $json = viewerGet("/api/histories?userId=anonymous&api=sessions&sortField=timestamp&desc=true");
    is (length($json->{data}->[0]->{view}->{expression}), 8192, "Long view expression is recorded truncated");
    viewerDeleteToken("/api/view/$view->{view}->{id}", $token);

# A large request body is cut short, every row keeps one
    nextSecond();
    viewerPost("/api/sessions", '{"date":-1,"length":1,"ids":"' . ("x" x 40000) . '","historyafter":"y"}');
    waitForNewestSessions(sub { defined $_[0]->{body}->{ids} });
    esGet("/_flush");
    esGet("/_refresh");
    $json = viewerGet("/api/histories?userId=anonymous&api=sessions&sortField=timestamp&desc=true");
    cmp_ok (length($json->{data}->[0]->{body}->{ids}), "<", 17000, "Large body value is cut short");
    cmp_ok (length($json->{data}->[0]->{body}->{ids}), ">", 10000, "Large body value keeps its start");
    is ($json->{data}->[0]->{body}->{length}, 1, "Small body values before it are kept");

# A client that leaves before the response still gets a row
    my $left = "ip.src == 10.99.99." . int(rand(250));
    my $sock = IO::Socket::INET->new(PeerAddr => $ArkimeTest::host, PeerPort => 8123, Proto => "tcp");
    print $sock "GET /api/sessions?date=-1&length=1&expression=" . uri_escape($left) . " HTTP/1.1\r\nHost: $ArkimeTest::host\r\n\r\n";
    close($sock);
    waitForHistory("/api/histories?userId=anonymous&api=sessions&sortField=timestamp&desc=true", sub { grep { ($_->{expression} // "") eq $left } @{$_[0]->{data}} });
    $json = viewerGet("/api/histories?userId=anonymous&api=sessions&sortField=timestamp&desc=true");
    is (scalar(grep { ($_->{expression} // "") eq $left } @{$json->{data}}), 1, "Left early: one row");

# A cluster the multi viewer doesn't know, or one only in a GET's body, doesn't lose the row
    foreach my $test (["body", '{"cluster":"nope"}', ""], ["url", "", "&cluster=nope"]) {
        my $exp = "ip.src == 10.99.98." . int(rand(250));
        my $req = HTTP::Request->new("GET", "http://$ArkimeTest::host:8125/api/sessions?date=-1&length=1$test->[2]&expression=" . uri_escape($exp), ["Content-Type" => "application/json"], $test->[1]);
        $ArkimeTest::userAgent->request($req);
        ok (waitUntil(sub { grep { ($_->{expression} // "") eq $exp } @{viewerGet("/api/histories?userId=anonymous&api=sessions&sortField=timestamp&desc=true")->{data}} }, 30), "Unknown cluster in the $test->[0] still has a row");
    }
