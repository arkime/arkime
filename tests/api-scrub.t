use Test::More tests => 51;
use Cwd;
use URI::Escape;
use ArkimeTest;
use Data::Dumper;
use Test::Differences;
use JSON;
use strict;

my $copytest = getcwd() . "/copytest.pcap";
my $token = getTokenCookie();

countTest(0, "date=-1&expression=" . uri_escape("file=$copytest"));

clusterDeleteWhere(8123, "files", {name => $copytest});
viewerPost("/regressionTests/flushCache");
system("/bin/cp pcap/socks-http-example.pcap copytest.pcap");
system("../capture/capture $ArkimeTest::es -c config.test.ini -n test -r copytest.pcap $ENV{INSECURE} $ENV{SCHEME}");
esGet("/_flush");
esGet("/_refresh");

countTest(3, "date=-1&expression=" . uri_escape("file=$copytest"));

    my $idQuery = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("file=$copytest"));

# Get png
    my $hit = $idQuery->{data}->[0];
    my $png1 = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/raw/$hit->{node}/$hit->{id}.png");
    my $png2 = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8124/api/session/raw/$hit->{node}/$hit->{id}.png");
    my $pngm = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8125/api/session/raw/$hit->{node}/$hit->{id}.png");

    eq_or_diff($png1->content, $png2->content);
    eq_or_diff($png1->content, $pngm->content);

# scrub 1 id
    my $result = viewerPostToken("/delete?removePcap=true&removeSpi=false&date=-1", "ids=" . $idQuery->{data}->[0]->{id}, $token);
    eq_or_diff($result, from_json('{"success":true,"text":"Scrubbing PCAP of 1 sessions complete","i18n":"api.sessions.scrubComplete","i18nParams":{"count":1}}'));

    esGet("/_flush");
    esGet("/_refresh");

    countTest(1, "date=-1&expression=" . uri_escape("file=$copytest&&scrubbed.by==anonymous"));
    countTest(2, "date=-1&expression=" . uri_escape("file=$copytest&&scrubbed.by!=anonymous"));
    countTest(1, "date=-1&expression=" . uri_escape("file=$copytest&&scrubbed.by==Anonymous"));
    countTest(1, "date=-1&expression=" . uri_escape("file=$copytest&&scrubbed.by==[Anonymous]"));
    countTest(2, "date=-1&expression=" . uri_escape("file=$copytest&&scrubbed.by!=[Anonymous]"));
    countTest(1, "date=-1&expression=" . uri_escape("file=$copytest&&scrubbed.by==Anon*mous"));
    countTest(1, "date=-1&expression=" . uri_escape("file=$copytest&&scrubbed.by==/Anon.*mous/"));

# get png
    $png1 = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/raw/$hit->{node}/$hit->{id}.png");
    $png2 = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8124/api/session/raw/$hit->{node}/$hit->{id}.png");
    $pngm = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8125/api/session/raw/$hit->{node}/$hit->{id}.png");

    eq_or_diff($png1->content, $png2->content);
    eq_or_diff($png1->content, $pngm->content);

# scrub expression
    $result = viewerPostToken("/api/delete?removePcap=true&removeSpi=false&date=-1&expression=" . uri_escape("file=$copytest"), {}, $token);
    eq_or_diff($result, from_json('{"success":true,"text":"Scrubbing PCAP of 3 sessions complete","i18n":"api.sessions.scrubComplete","i18nParams":{"count":3}}'));

    esGet("/_flush");
    esGet("/_refresh");

    countTest(3, "date=-1&expression=" . uri_escape("file=$copytest&&scrubbed.by==anonymous"));
    countTest(0, "date=-1&expression=" . uri_escape("file=$copytest&&scrubbed.by!=anonymous"));
    countTest(3, "date=-1&expression=" . uri_escape("file=$copytest&&scrubbed.by==Anonymous"));
    countTest(3, "date=-1&expression=" . uri_escape("file=$copytest&&scrubbed.by==[Anonymous]"));
    countTest(0, "date=-1&expression=" . uri_escape("file=$copytest&&scrubbed.by!=[Anonymous]"));
    countTest(3, "date=-1&expression=" . uri_escape("file=$copytest&&scrubbed.by==Anon*mous"));
    countTest(3, "date=-1&expression=" . uri_escape("file=$copytest&&scrubbed.by==/Anon.*mous/"));

# delete
    $result = viewerPostToken("/delete?removePcap=true&removeSpi=true&date=-1&expression=" . uri_escape("file=$copytest"), {}, $token);
    eq_or_diff($result, from_json('{"success":true,"text":"Deletion PCAP and SPI of 3 sessions complete. Give OpenSearch/Elasticsearch 60 seconds to complete SPI deletion.","i18n":"api.sessions.deleteAllComplete","i18nParams":{"count":3}}'));

    esGet("/_flush");
    esGet("/_refresh");

    countTest(0, "date=-1&expression=" . uri_escape("file=$copytest"));

# scrub a session on a REMOTE node
# Everything above scrubs through the viewer that owns the node, so it only ever
# takes #scrubList's local branch. On a one host test rig every node looks local
# to every normal viewer (Db.isLocalView compares hostnames), so the multiviewer
# on 8125 is the only way in here: multiES sets Db.isLocalView to always false,
# which sends the scrub out over ViewerUtils.makeRequest to the owning node.
    clusterDeleteWhere(8123, "files", {name => $copytest});
    viewerPost("/regressionTests/flushCache");
    system("/bin/cp pcap/socks-http-example.pcap copytest.pcap");
    system("../capture/capture $ArkimeTest::es -c config.test.ini -n test -r copytest.pcap $ENV{INSECURE} $ENV{SCHEME}");
    esGet("/_flush");
    esGet("/_refresh");

    countTest(3, "date=-1&expression=" . uri_escape("file=$copytest"));
    countTest(0, "date=-1&expression=" . uri_escape("file=$copytest&&scrubbed.by==anonymous"));

# the multiviewer can't resolve file= (lookupQueryItems is a no-op for multiES),
# so pick the session up by id, which is the same id on both viewers
    $idQuery = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("file=$copytest"));

    $result = multiPostToken("/api/delete?removePcap=true&removeSpi=false&date=-1", "ids=" . $idQuery->{data}->[0]->{id}, $token);
    eq_or_diff($result, from_json('{"success":true,"text":"Scrubbing PCAP of 1 sessions complete","i18n":"api.sessions.scrubComplete","i18nParams":{"count":1}}'));

# A remote scrub must not take the multiviewer down. The reply above is sent
# before the owning node's response comes back, so give that response time to
# land before asking whether the multiviewer survived handling it.
    sleep 1;
    my $health = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8125/health");
    ok ($health->is_success, "multiviewer still up after remote scrub");

    esGet("/_flush");
    esGet("/_refresh");

# ...and it must actually have scrubbed, not just reported success
    countTest(1, "date=-1&expression=" . uri_escape("file=$copytest&&scrubbed.by==anonymous"));
    countTest(2, "date=-1&expression=" . uri_escape("file=$copytest&&scrubbed.by!=anonymous"));

# cleanup
    unlink("copytest.pcap");
    clusterDeleteWhere(8123, "files", {name => $copytest});
    viewerPost("/regressionTests/flushCache");
    esGet("/_flush");
    esGet("/_refresh");
