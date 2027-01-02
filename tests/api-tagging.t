use Test::More tests => 93;
use Cwd;
use URI::Escape;
use ArkimeTest;
use JSON;
use Data::Dumper;
use strict;

my $pwd = "*/pcap";

my $json;

# Make sure 3 items with no tags
    countTest(3, "date=-1&expression=" . uri_escape("file=$pwd/socks-http-example.pcap"));
    countTest(0, "date=-1&expression=" . uri_escape("tags==TAGTEST1"));
    countTest(0, "date=-1&expression=" . uri_escape("tags==TAGTEST2"));
    countTest(0, "date=-1&expression=" . uri_escape("tags==TAGTEST3"));

    countTest(0, "date=-1&expression=" . uri_escape("tags==MTAGTEST1"));
    countTest(0, "date=-1&expression=" . uri_escape("tags==MTAGTEST2"));
    countTest(0, "date=-1&expression=" . uri_escape("tags==MTAGTEST3"));

    countTest(3, "date=-1&expression=" . uri_escape("file=$pwd/socks-http-example.pcap && tags==domainwise"));

# adding/removing tags test expression
    viewerPost("/api/sessions/addtags?date=-1&expression=file=$pwd/socks-http-example.pcap", "tags=TAGTEST1");
    esGet("/_flush");
    esGet("/_refresh");
    $json = countTest(3, "date=-1&fields=tags,tagsCnt&expression=" . uri_escape("tags==TAGTEST1"));
    foreach my $item (@{$json->{data}}) {
        is ($item->{tagsCnt}, scalar @{$item->{"tags"}}, "add: tagsCnt and array size match");
    }

    viewerPost("/api/sessions/removetags?date=-1&expression=file=$pwd/socks-http-example.pcap", "tags=TAGTEST1");
    esGet("/_flush");
    esGet("/_refresh");
    countTest(0, "date=-1&expression=" . uri_escape("tags==TAGTEST1"));
    $json = countTest(3, "date=-1&fields=tags,tagsCnt&expression=" . uri_escape("file=$pwd/socks-http-example.pcap && tags==domainwise"));
    foreach my $item (@{$json->{data}}) {
        is ($item->{tagsCnt}, scalar @{$item->{"tags"}}, "remove: tagsCnt and array size match");
    }

# adding/removing tags test expression for MultiViewer
    multiPost("/api/sessions/addtags?date=-1&expression=file=$pwd/socks-http-example.pcap", "tags=MTAGTEST1");
    esGet("/_refresh");
    $json = countTest(3, "date=-1&fields=tags,tagsCnt&expression=" . uri_escape("tags==MTAGTEST1"));
    foreach my $item (@{$json->{data}}) {
        is ($item->{tagsCnt}, scalar @{$item->{"tags"}}, "add: tagsCnt and array size match");
    }

    multiPost("/api/sessions/removetags?date=-1&expression=file=$pwd/socks-http-example.pcap", "tags=MTAGTEST1");
    esGet("/_refresh");
    countTest(0, "date=-1&expression=" . uri_escape("tags==MTAGTEST1"));
    $json = countTest(3, "date=-1&fields=tags,tagsCnt&expression=" . uri_escape("file=$pwd/socks-http-example.pcap && tags==domainwise"));
    foreach my $item (@{$json->{data}}) {
        is ($item->{tagsCnt}, scalar @{$item->{"tags"}}, "remove: tagsCnt and array size match");
    }

# adding/removing tags test ids
    my $idQuery = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("file=$pwd/socks-http-example.pcap"));
    viewerPost("/api/sessions/addtags?date=-1", "tags=TAGTEST2&ids=" . $idQuery->{data}->[0]->{id});
    esGet("/_refresh");
    countTest(1, "date=-1&expression=" . uri_escape("tags==TAGTEST2"));
    viewerPost("/api/sessions/removetags?date=-1", "tags=TAGTEST2&ids=" . $idQuery->{data}->[0]->{id});
    esGet("/_refresh");
    countTest(0, "date=-1&expression=" . uri_escape("tags==TAGTEST2"));
    countTest(3, "date=-1&expression=" . uri_escape("file=$pwd/socks-http-example.pcap && tags==domainwise"));

# adding/removing tags test ids for MultiViewer
    my $idQuery = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("file=$pwd/socks-http-example.pcap"));
    multiPost("/api/sessions/addtags?date=-1", "tags=MTAGTEST2&ids=" . $idQuery->{data}->[0]->{id});
    esGet("/_refresh");
    countTest(1, "date=-1&expression=" . uri_escape("tags==MTAGTEST2"));
    multiPost("/api/sessions/removetags?date=-1", "tags=MTAGTEST2&ids=" . $idQuery->{data}->[0]->{id});
    esGet("/_refresh");
    countTest(0, "date=-1&expression=" . uri_escape("tags==MTAGTEST2"));
    countTest(3, "date=-1&expression=" . uri_escape("file=$pwd/socks-http-example.pcap && tags==domainwise"));

# adding tag to no tag item
    countTest(1, "date=-1&expression=" . uri_escape("file=$pwd/irc.pcap && tags!=EXISTS!"));
    viewerPost("/api/sessions/addtags?date=-1&expression=file=$pwd/irc.pcap", "tags=TAGTEST3");
    esGet("/_refresh");
    countTest(1, "date=-1&expression=" . uri_escape("file=$pwd/irc.pcap && tags==TAGTEST3"));
    countTest(0, "date=-1&expression=" . uri_escape("file=$pwd/irc.pcap && tags!=EXISTS!"));
    viewerPost("/api/sessions/removetags?date=-1&expression=file=$pwd/irc.pcap", "tags=TAGTEST3");
    esGet("/_refresh");
    countTest(0, "date=-1&expression=" . uri_escape("file=$pwd/irc.pcap && tags==TAGTEST3"));
    countTest(1, "date=-1&expression=" . uri_escape("file=$pwd/irc.pcap && tags!=EXISTS!"));

# adding tag to no tag item for MultiViewer
    countTest(1, "date=-1&expression=" . uri_escape("file=$pwd/irc.pcap && tags!=EXISTS!"));
    multiPost("/api/sessions/addtags?date=-1&expression=file=$pwd/irc.pcap", "tags=MTAGTEST3");
    esGet("/_refresh");
    countTest(1, "date=-1&expression=" . uri_escape("file=$pwd/irc.pcap && tags==MTAGTEST3"));
    countTest(0, "date=-1&expression=" . uri_escape("file=$pwd/irc.pcap && tags!=EXISTS!"));
    multiPost("/api/sessions/removetags?date=-1&expression=file=$pwd/irc.pcap", "tags=MTAGTEST3");
    esGet("/_refresh");
    countTest(0, "date=-1&expression=" . uri_escape("file=$pwd/irc.pcap && tags==MTAGTEST3"));
    countTest(1, "date=-1&expression=" . uri_escape("file=$pwd/irc.pcap && tags!=EXISTS!"));

# addtags with bad view should return error as json, never html
    my $resp = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8123/api/sessions/addtags?view=unknown&date=-1&expression=file=$pwd/socks-http-example.pcap", Content => "tags=BADVIEWTEST");
    is ($resp->code, 400, "addtags bad view status");
    like ($resp->header('Content-Type'), qr{^application/json}, "addtags bad view content-type");
    is ($resp->header('X-Content-Type-Options'), 'nosniff', "addtags bad view nosniff");
    my $json = from_json($resp->content);
    like ($json->{text}, qr/Could not build query/, "addtags bad view error text");
    is ($json->{i18n}, "api.query.cantFindView", "addtags bad view i18n");

# removetags with bad view should return error as json, never html
    $resp = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8123/api/sessions/removetags?view=unknown&date=-1&expression=file=$pwd/socks-http-example.pcap", Content => "tags=BADVIEWTEST");
    is ($resp->code, 400, "removetags bad view status");
    like ($resp->header('Content-Type'), qr{^application/json}, "removetags bad view content-type");
    is ($resp->header('X-Content-Type-Options'), 'nosniff', "removetags bad view nosniff");
    $json = from_json($resp->content);
    like ($json->{text}, qr/Could not build query/, "removetags bad view error text");
    is ($json->{i18n}, "api.query.cantFindView", "removetags bad view i18n");

# more than 1,000 tags at once is refused before any session is touched
    my $many = join(",", map { "MANY$_" } (1..1001));
    $json = viewerPost("/api/sessions/addtags?date=-1&expression=file=$pwd/socks-http-example.pcap", "tags=$many");
    is ($json->{i18n}, "api.sessions.tooManyTags", "addtags over 1,000 tags i18n");
    $json = viewerPost("/api/sessions/removetags?date=-1&expression=file=$pwd/socks-http-example.pcap", "tags=$many");
    is ($json->{i18n}, "api.sessions.tooManyTags", "removetags over 1,000 tags i18n");
    esGet("/_flush");
    esGet("/_refresh");
    countTest(0, "date=-1&expression=" . uri_escape("tags==MANY1"));

# a browser says when another site sent the request, those need the token. Scripts send neither header
    foreach my $test (
        [["Sec-Fetch-Site" => "cross-site"], 500, "cross-site"],
        [["Sec-Fetch-Site" => "same-site"], 500, "same-site"],
        [["Origin" => "http://example.com"], 500, "other origin"],
        [["Origin" => "null"], 500, "null origin"],
        [["Sec-Fetch-Site" => "same-origin", "Origin" => "http://$ArkimeTest::host:8123"], 200, "same-origin"],
        [[], 200, "script"],
    ) {
        my $response = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8123/api/sessions/addtags?date=-1&expression=" . uri_escape("tags==nosuchtag"), Content => "tags=CROSSSITE", @{$test->[0]});
        is ($response->code, $test->[1], "addtags without a token $test->[2]");
    }
    my $response = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8123/api/sessions/removetags?date=-1&expression=" . uri_escape("tags==nosuchtag"), Content => "tags=CROSSSITE");
    is ($response->code, 200, "removetags without a token script");
