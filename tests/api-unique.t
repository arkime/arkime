use Test::More tests => 92;
use Cwd;
use URI::Escape;
use ArkimeTest;
use Test::Differences;
use JSON;
use strict;

viewerGet("/regressionTests/deleteAllUsers");

# create user with time limit
my $token = getTokenCookie();
viewerPostToken("/api/user", '{"userId": "sac-test1", "userName": "sac-test1", "enabled":true, "password":"password", "timeLimit":"72", "roles":["arkimeUser"]}', $token);

sub get {
my ($param) = @_;

    my $txt = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/unique.txt?$param")->content;
    my $mtxt = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8125/unique.txt?$param")->content;

    $txt =~ s,/[-0-9A-Za-z./_]+tests/pcap/,/DIR/tests/pcap/,g;
    $mtxt =~ s,/[-0-9A-Za-z./_]+tests/pcap/,/DIR/tests/pcap/,g;

    my @lines = split(/\n/, $txt);
    my @mlines = split(/\n/, $mtxt);

    # Sort since the server returns any order with the same counts
    @lines = sort @lines;
    @mlines = sort @mlines;

    if ($param =~ /autocomplete=1/) {
        eq_or_diff(\@mlines, ["[]"], "multi should be empty $param", { context => 3 });
    } else {
        eq_or_diff(\@mlines, \@lines, "single doesn't match multi $param", { context => 3 });
    }

    return join("\n", @lines) . "\n";
}

my $pwd = "*/pcap";
my $filestr = "(file=$pwd/socks-http-example.pcap||file=$pwd/socks-http-pass.pcap||file=$pwd/socks-https-example.pcap||file=$pwd/socks5-http-302.pcap||file=$pwd/socks5-rdp.pcap||file=$pwd/socks5-reverse.pcap||file=$pwd/socks5-smtp-503.pcap||file=$pwd/v6-http.pcap)";
my $files = uri_escape($filestr);



#
my $txt = get("");
is ($txt, "Missing field or exp parameter\n", "unique.txt node field parameter");

#
$txt = get("date=-1&field=");
is ($txt, "Missing field or exp parameter\n", "unique.txt node field parameter");

#
$txt = get("date=-1&exp=");
is ($txt, "Missing field or exp parameter\n", "unique.txt node field parameter");

#
$txt = get("date=-1&field=node");
eq_or_diff($txt, "test\n", "Nodes", { context => 3 });

#
$txt = get("date=-1&field=node&autocomplete=1&expression=" . uri_escape("node=te*"));
eq_or_diff($txt, "[\"test\"]\n", "Autocomplete Nodes", { context => 3 });

#
$txt = get("date=-1&field=node&expression=$files&counts=1");
eq_or_diff($txt, "test, 19\n", "Nodes count", { context => 3 });

#
$txt = get("date=-1&exp=node&expression=$files&counts=1");
eq_or_diff($txt, "test, 19\n", "Nodes count", { context => 3 });

#
$txt = get("date=-1&exp=NONE&field=node&expression=$files&counts=1");
eq_or_diff($txt, "test, 19\n", "Nodes count", { context => 3 });

#
$txt = get("date=-1&field=source.ip&expression=$files&counts=1");
eq_or_diff($txt,
"10.0.0.1, 2
10.0.0.2, 1
10.0.0.3, 1
10.180.156.185, 9
2001:6f8:102d:0:1033:c4c:7e57:b19e, 1
2001:6f8:102d:0:2d0:9ff:fee3:e8de, 1
::, 1
fe80::211:25ff:fe82:95b5, 2
fe80::2d0:9ff:fee3:e8de, 1
", "ip count", { context => 3 });

#
$txt = get("date=-1&field=source.ip&autocomplete=1&expression=" . uri_escape("$filestr && ip.src=10.180"));
eq_or_diff($txt, "[\"10.180.156.185\"]\n", "Autocomplete IPs", { context => 3 });

#
$txt = get("date=-1&field=tags&expression=$files&counts=1");
eq_or_diff($txt,
"byhost2, 7
byip1, 1
byip2, 1
cert:certificate-authority, 3
domainwise, 7
dstip, 4
hosttaggertest1, 7
hosttaggertest2, 7
iptaggertest1, 2
iptaggertest2, 2
ipwise, 3
ipwise2, 3
ipwisecsv, 4
smtp:authlogin, 1
socks:auth-failed, 1
socks:password, 2
srcip, 4
wisebyhost2, 7
wisebyip1, 1
wisebyip3, 2
zeek:intel, 14
", "tags count", { context => 3 });

#
$txt = get("date=-1&field=http.requestHeader&expression=$files&counts=1");

eq_or_diff($txt,
"accept, 7
accept-encoding, 3
accept-language, 2
connection, 1
cookie, 2
host, 7
referer, 1
user-agent, 7
", "http header count", { context => 3 });

#
$txt = get("date=-1&exp=port.dst&expression=$files&counts=0");

eq_or_diff($txt,
"0
1080
21477
42356
5353
80
8855
", "port.dst", { context => 3 });

#
$txt = get("date=-1&field=http.md5&expression=$files");
eq_or_diff($txt,
"0864566afa75da02c3b2e42789a13ef9
09b9c392dc1f6e914cea287cb6be34b0
2069181ae704855f29caf964ca52ec49
222315d36e1313774cb1c2f0eb06864f
27cb95a0c4fff954073bc23328021b96
b0cecae354b9eab1f04f70e46a612cb1
", "http md5", { context => 3 });

#
$txt = get("date=-1&field=http.md5&autocomplete=1&expression=" . uri_escape("$filestr && http.md5=2*"));
eq_or_diff($txt, "[\"0864566afa75da02c3b2e42789a13ef9\",\"2069181ae704855f29caf964ca52ec49\",\"222315d36e1313774cb1c2f0eb06864f\",\"27cb95a0c4fff954073bc23328021b96\",\"b0cecae354b9eab1f04f70e46a612cb1\"]\n", "Autocomplete HTTP md5s", { context => 3 });

#
$txt = get("date=-1&field=http.md5&expression=$files&counts=1");
eq_or_diff($txt,
"0864566afa75da02c3b2e42789a13ef9, 1
09b9c392dc1f6e914cea287cb6be34b0, 4
2069181ae704855f29caf964ca52ec49, 1
222315d36e1313774cb1c2f0eb06864f, 1
27cb95a0c4fff954073bc23328021b96, 1
b0cecae354b9eab1f04f70e46a612cb1, 1
", "http md5 count", { context => 3 });

#
$txt = get("date=-1&field=http.uri&expression=$files&counts=0");
eq_or_diff($txt,
"cl-1985.ham-01.de.sixxs.net/
www.example.com/
www.google.com/
www.google.com/search?client=firefox&rls=en&q=Sheepskin%20Boots&start=0&num=10&hl=en&gl=us&uule=xxxxxxxxxxxxxxxxxxxxxxxxxxxx
www.google.com/search?client=firefox&rls=en&q=Sheepskin%20Boots&start=10&num=10&hl=en&gl=us&uule=xxxxxxxxxxxxxxxxxxxxxxxxxxxx
", "http uri", { context => 3 });

#
$txt = get("date=-1&field=http.uri&expression=$files&counts=1");
eq_or_diff($txt,
"cl-1985.ham-01.de.sixxs.net/, 1
www.example.com/, 4
www.google.com/, 1
www.google.com/search?client=firefox&rls=en&q=Sheepskin%20Boots&start=0&num=10&hl=en&gl=us&uule=xxxxxxxxxxxxxxxxxxxxxxxxxxxx, 1
www.google.com/search?client=firefox&rls=en&q=Sheepskin%20Boots&start=10&num=10&hl=en&gl=us&uule=xxxxxxxxxxxxxxxxxxxxxxxxxxxx, 1
", "http uri", { context => 3 });

#
$txt = get("date=-1&field=http.useragent&expression=$files&counts=0");
eq_or_diff($txt,
"Lynx/2.8.6rel.2 libwww-FM/2.14 SSL-MM/1.4.1 OpenSSL/0.9.8b
Mozilla/4.0 (compatible; MSIE 6.0; Windows NT 5.1; SV1; .NET CLR 1.1.4322)
Mozilla/5.0 (Windows NT 5.1; rv:25.0) Gecko/20100101 Firefox/25.0
curl/7.24.0 (x86_64-apple-darwin12.0) libcurl/7.24.0 OpenSSL/0.9.8y zlib/1.2.5
", "http user agent", {context => 3 });

#
$txt = get("date=-1&field=ip.src:srcPort&expression=$files&counts=1");
eq_or_diff($txt,
"10.0.0.1:1637, 1
10.0.0.1:54263, 1
10.0.0.2:53709, 1
10.0.0.3:2276, 1
10.180.156.185:53533, 1
10.180.156.185:53534, 1
10.180.156.185:53535, 1
10.180.156.185:53554, 1
10.180.156.185:53555, 1
10.180.156.185:53556, 1
10.180.156.185:54068, 1
10.180.156.185:54069, 1
10.180.156.185:54072, 1
2001:6f8:102d:0:1033:c4c:7e57:b19e.5353, 1
2001:6f8:102d:0:2d0:9ff:fee3:e8de.59201, 1
::.0, 1
fe80::211:25ff:fe82:95b5.0, 2
fe80::2d0:9ff:fee3:e8de.0, 1
", "ip count", { context => 3 });

#
$txt = get("date=-1&field=fileand&expression=$files&counts=1");
eq_or_diff($txt,
"/DIR/tests/pcap/socks-http-example.pcap, 3
/DIR/tests/pcap/socks-http-pass.pcap, 3
/DIR/tests/pcap/socks-https-example.pcap, 3
/DIR/tests/pcap/socks5-http-302.pcap, 1
/DIR/tests/pcap/socks5-rdp.pcap, 1
/DIR/tests/pcap/socks5-reverse.pcap, 1
/DIR/tests/pcap/socks5-smtp-503.pcap, 1
/DIR/tests/pcap/v6-http.pcap, 6
", "filename counts");

$txt = get("date=-1&field=node&expression=$files&counts=1&arkimeRegressionUser=sac-test1");
eq_or_diff($txt, "User time limit (72 hours) exceeded\n");

# other ways to ask for all time
# non-finite times used to give an Infinity start that passed the check
my $huge = "9" x 400;
foreach my $param ("date=-1.0", "date=-01", "date=-1e0", "date=bad", "segments=all", "startTime=notatime&stopTime=alsonot", "date=73", "startTime=1386000000&stopTime=1386360000",
                   "date=-Infinity", "date=-1e400", "startTime=$huge&stopTime=1386003600", "startTime=1386000000&stopTime=$huge") {
    $txt = get("$param&field=node&expression=$files&counts=1&arkimeRegressionUser=sac-test1");
    eq_or_diff($txt, "User time limit (72 hours) exceeded\n", "time limit $param");
}

foreach my $param ("date=72", "startTime=1386000000&stopTime=1386003600") {
    $txt = get("$param&field=node&expression=$files&counts=1&arkimeRegressionUser=sac-test1");
    isnt($txt, "User time limit (72 hours) exceeded\n", "time limit allows $param");
}

# zero or inverted time windows
foreach my $param ("startTime=0&stopTime=0", "startTime=1386000000&stopTime=0", "date=-2") {
    $txt = get("$param&field=node&expression=$files&counts=1&arkimeRegressionUser=sac-test1");
    eq_or_diff($txt, "\n", "time limit $param returns nothing");
}

# same restriction, but timeLimit comes only from a role, not the user's own record
viewerPostToken("/api/user", '{"userId": "role:sac-timelimit", "userName": "sac-timelimit", "enabled":true, "webEnabled":true, "timeLimit":"72"}', $token);
viewerPostToken("/api/user", '{"userId": "sac-test2", "userName": "sac-test2", "enabled":true, "password":"password", "roles":["arkimeUser", "role:sac-timelimit"]}', $token);

$txt = get("date=-1&field=node&expression=$files&counts=1&arkimeRegressionUser=sac-test2");
eq_or_diff($txt, "User time limit (72 hours) exceeded\n");

# A search-time failure (terms agg on a text field) must not look like an empty result
my $res = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/unique?date=-1&field=dns.hostTokens");
is($res->code, 400, "unique search failure returns 400");
ok($res->content =~ /fielddata/i, "unique search failure returns error reason");

$res = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/unique?date=-1&field=dns.hostTokens&autocomplete=1");
is($res->code, 400, "unique autocomplete search failure returns 400");
ok($res->content =~ /"success":false/, "unique autocomplete search failure returns json error");

# A bad expression is json with its key for the typeahead, plain text for an export tab
$res = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/unique?date=-1&field=source.ip&autocomplete=1&expression=" . uri_escape("ip.src == fred"));
is($res->code, 403, "unique autocomplete bad expression returns 403");
like($res->header('Content-Type'), qr{^application/json}, "unique autocomplete bad expression is json");
is(from_json($res->content)->{i18n}, "api.query.invalidIp", "unique autocomplete bad expression has its key");
$res = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/unique?date=-1&field=source.ip&expression=" . uri_escape("ip.src == fred"));
like($res->header('Content-Type'), qr{^text/plain}, "unique export bad expression is plain text");

# A partial index without the sessions template answers on its own shard while
# the others fail, or fails while the others answer
esPut("/partial-tests_sessions3-uniquetest", '{"mappings":{"properties":{"node":{"type":"text"}}}}');
$res = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/unique?date=-1&field=dns.hostTokens");
is($res->code, 400, "unique search failing on all shards but one returns 400");
ok($res->content =~ /fielddata/i, "unique partial failure returns the failure reason");

# OpenSearch/Elasticsearch answer with the shards that worked, arkimedb fails the whole search
my $wholeSearchFails = !$ArkimeTest::sessionsDbNonES &&
    !esPost("/partial-tests_sessions3-uniquetest,tests_sessions3-*/_search?size=0", '{"aggs":{"n":{"terms":{"field":"node"}}}}')->{_shards}->{failed};
SKIP: {
    skip "the sessions db fails the whole search instead of answering with the shards that worked", 2 if $wholeSearchFails;
    $res = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/unique?date=-1&field=node");
    is($res->code, 200, "unique values from the shards that answered are kept");
    is($res->content, "test\n", "unique partial result has the values");
}
esDelete("/partial-tests_sessions3-uniquetest");

viewerDeleteToken("/api/user/sac-test1", $token);
viewerDeleteToken("/api/user/sac-test2", $token);
viewerDeleteToken("/api/user/role:sac-timelimit", $token);
