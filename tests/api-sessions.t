use Test::More tests => 332;
use Cwd;
use IO::Socket::INET;
use URI::Escape;
use ArkimeTest;
use JSON;
use Test::Differences;
use Data::Dumper;
use strict;

my $pwd = "*/pcap";
my $token = getTokenCookie();

sub testMulti {
    my ($json, $mjson, $url) = @_;

    # recordsTotal might be different
    delete $json->{recordsTotal};
    delete $mjson->{recordsTotal};

    for (my $i=0; $i < scalar(@{$mjson->{data}}); $i++) { delete $mjson->{data}->[$i]->{cluster}; }

    eq_or_diff($mjson, $json, "single doesn't match multi for $url", { context => 3 });

    return $json
}

sub get {
    my ($url) = @_;

    my $json = viewerGet($url);
    my $mjson = multiGet($url);

    $json = testMulti($json, $mjson, $url);

    return $json;
}

sub post {
    my ($url, $content) = @_;

    my $json = viewerPost($url, $content);
    my $mjson = multiPost($url, $content);

    $json = testMulti($json, $mjson, $url);

    return $json;
}

sub getBinary {
my ($url) = @_;

#    diag "http://$ArkimeTest::host:8123$url";
    my $response = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123$url");
    my $mresponse = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8125$url");

    eq_or_diff($mresponse->content, $response->content, "single doesn't match multi for $url", { context => 3 });

    return $response
}


# bigendian pcap file tests
    my $json = get("/sessions.json?length=1000&date=-1&expression=" . uri_escape("file=$pwd/bigendian.pcap"));
    is ($json->{recordsFiltered}, 1, "bigendian recordsFiltered");
    is (scalar @{$json->{data}}, 1);

    my $id = $json->{data}->[0]->{id};
    my $response = getBinary("/test/raw/" . $id . "?type=src");
    is (unpack("H*", $response->content), "08000afb43a800004fa11b290002538d08090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f202122232425262728292a2b2c2d2e2f303132333435363708004bcb43ca00004fa11b2d0008129108090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f202122232425262728292a2b2c2d2e2f3031323334353637", "Correct bigendian tcpdump data");

    # Start at second element
    my $json = get("/sessions.json?length=1000&start=2&date=-1&expression=" . uri_escape("file=$pwd/bigendian.pcap"));
    is ($json->{recordsFiltered}, 1, "bigendian recordsFiltered");
    is (scalar @{$json->{data}}, 0);

    # Force a scroll
    $json = get("/sessions.json?length=20000&date=-1&expression=" . uri_escape("file=$pwd/bigendian.pcap"));
    is ($json->{recordsFiltered}, 1);
    is (scalar @{$json->{data}}, 1);

    # Force a scroll and start at second element
    $json = get("/sessions.json?length=20000&start=2&date=-1&expression=" . uri_escape("file=$pwd/bigendian.pcap"));
    is ($json->{recordsFiltered}, 1);
    is (scalar @{$json->{data}}, 0);

# Check facets short
    $json = get("/sessions.json?map=true&startTime=1386004308&stopTime=1386004400&facets=1&expression=" . uri_escape("file=$pwd/bigendian.pcap|file=$pwd/socks-http-example.pcap|file=$pwd/bt-tcp.pcap"));

    eq_or_diff($json->{map}, from_json('{"dst":{"US": 3}, "src":{"US": 3}, "xffGeo":{}}'), "map short");
    eq_or_diff($json->{graph}->{sessionsHisto}, from_json('[["1386004309000", 1], ["1386004312000", 1], [1386004317000, 1]]'), "sessionsHisto short");
    eq_or_diff($json->{graph}->{"source.packetsHisto"}, from_json('[["1386004309000", 8], ["1386004312000", 8], [1386004317000, 10]]'), "source.packetsHisto short");
    eq_or_diff($json->{graph}->{"destination.packetsHisto"}, from_json('[["1386004309000", 6], ["1386004312000", 7], [1386004317000, 7]]'), "destination.packetsHisto short");
    eq_or_diff($json->{graph}->{"client.bytesHisto"}, from_json('[["1386004309000", 155], ["1386004312000", 171], [1386004317000, 160]]'), "client.bytesHisto short");
    eq_or_diff($json->{graph}->{"server.bytesHisto"}, from_json('[["1386004309000", 1599], ["1386004312000", 1599], [1386004317000, 1603]]'), "server.bytesHisto short");
    is ($json->{recordsFiltered}, 3, "records short");
    is ($json->{graph}->{interval}, 1, "correct interval short");
    is ($json->{graph}->{xmax}, 1386004400000, "correct xmax short");
    is ($json->{graph}->{xmin}, 1386004308000, "correct xmin short");

# Check facets medium
    $json = get("/sessions.json?map=true&startTime=1386004308&stopTime=1386349908&facets=1&expression=" . uri_escape("file=$pwd/bigendian.pcap|file=$pwd/socks-http-example.pcap|file=$pwd/bt-tcp.pcap"));

    eq_or_diff($json->{map}, from_json('{"dst":{"US": 3}, "src":{"US": 3}, "xffGeo":{}}'), "map medium");
    eq_or_diff($json->{graph}->{sessionsHisto}, from_json('[["1386004260000", 3]]'), "sessionsHisto medium");
    eq_or_diff($json->{graph}->{"source.packetsHisto"}, from_json('[["1386004260000", 26]]'), "source.packetsHisto medium");
    eq_or_diff($json->{graph}->{"destination.packetsHisto"}, from_json('[["1386004260000", 20]]'), "destination.packetsHisto medium");
    eq_or_diff($json->{graph}->{"client.bytesHisto"}, from_json('[["1386004260000", 486]]'), "client.bytesHisto medium");
    eq_or_diff($json->{graph}->{"server.bytesHisto"}, from_json('[["1386004260000", 4801]]'), "server.bytesHisto medium");
    is ($json->{recordsFiltered}, 3, "records medium");
    is ($json->{graph}->{interval}, 60, "correct interval medium");
    is ($json->{graph}->{xmax}, 1386349908000, "correct xmax medium");
    is ($json->{graph}->{xmin}, 1386004308000, "correct xmin medium");

# Check facets ALL
    $json = get("/sessions.json?map=true&date=-1&facets=1&expression=" . uri_escape("file=$pwd/bigendian.pcap|file=$pwd/socks-http-example.pcap|file=$pwd/bt-tcp.pcap"));

    eq_or_diff($json->{map}, from_json('{"dst":{"US": 3, "CA": 1}, "src":{"US": 3, "RU":1}, "xffGeo":{}}'), "map ALL");
    eq_or_diff($json->{graph}->{sessionsHisto}, from_json('[["1335956400000", 1], ["1386003600000", 3], [1387742400000, 1], [1482552000000,1]]'), "sessionsHisto ALL");
    eq_or_diff($json->{graph}->{"source.packetsHisto"}, from_json('[["1335956400000", 2], ["1386003600000", 26], [1387742400000, 3], [1482552000000,3]]'), "source.packetsHisto ALL");
    eq_or_diff($json->{graph}->{"destination.packetsHisto"}, from_json('[["1335956400000", 0], ["1386003600000", 20], [1387742400000, 1], [1482552000000,1]]'), "destination.packetsHisto ALL");
    eq_or_diff($json->{graph}->{"client.bytesHisto"}, from_json('[["1335956400000", 128], ["1386003600000", 486], [1387742400000, 68], [1482552000000,68]]'), "client.bytesHisto ALL");
    eq_or_diff($json->{graph}->{"server.bytesHisto"}, from_json('[["1335956400000", 0], ["1386003600000", 4801], [1387742400000, 0], [1482552000000,0]]'), "server.bytesHisto ALL");
    is ($json->{recordsFiltered}, 6, "records ALL");
    is ($json->{graph}->{interval}, 3600, "correct interval ALL");

# Check ip.protocol=blah (GET and POST)
    $json = get("/sessions.json?date=-1&&spi=ipsrc&expression=" . uri_escape("file=$pwd/bigendian.pcap&&ip.protocol==blah"));
    is($json->{error}, "Unknown protocol string blah", "ip.protocol==blah");
    $json = post("/api/sessions", '{"date":-1, "spi":"ipsrc", "expression":"file=' . $pwd . '/bigendian.pcap&&ip.protocol==blah"}');
    is($json->{error}, "Unknown protocol string blah", "ip.protocol==blah");

# expression string
    $json = post("/api/sessions", '{"date":-1, "spi":"ipsrc", "expression": 1}');
    is($json->{error}, "Expression needs to be a string", "expression not a string");

# A repeated query param arrives as an array, which the query builder assumed
# was a string. BuildQuery.build is async, so the throw rejected a promise
# nobody listened to - buildPromise only ever settles from its callback - and
# the request never answered, holding its socket until the 20 minute server
# timeout. Short client timeout so a regression fails here instead of stalling.
    my $qua = LWP::UserAgent->new;
    $qua->timeout(20);

    my $qr = $qua->get("http://$ArkimeTest::host:8123/sessions.json?date=-1&length=1&order=a&order=b");
    is($qr->code, 200, "array order answers instead of hanging");
    like($qr->content, qr/order must be a string/, "array order reports a useful error");

    $qr = $qua->get("http://$ArkimeTest::host:8123/sessions.json?length=1&startTime=1&stopTime=a&stopTime=b");
    is($qr->code, 200, "array stopTime answers instead of hanging");
    like($qr->content, qr/stopTime must be a string or number/, "array stopTime reports a useful error");

    $qr = $qua->get("http://$ArkimeTest::host:8123/sessions.json?length=1&startTime=a&startTime=b&stopTime=99");
    like($qr->content, qr/startTime must be a string or number/, "array startTime reports a useful error");

    $qr = $qua->get("http://$ArkimeTest::host:8123/api/unique?date=-1&field=node&order=a&order=b");
    is($qr->code, 403, "array order on unique answers instead of hanging");

# Legacy iSortingCols sort still works, but a huge count can't spin the event loop
    $qr = $qua->get("http://$ArkimeTest::host:8123/sessions.json?date=-1&length=2&iSortingCols=999999999999999");
    is($qr->code, 200, "huge iSortingCols answers instead of hanging");

    my $desc = viewerGet("/sessions.json?date=-1&length=3&iSortingCols=1&iSortCol_0=0&sSortDir_0=desc&mDataProp_0=lastPacket");
    my $asc = viewerGet("/sessions.json?date=-1&length=3&iSortingCols=1&iSortCol_0=0&sSortDir_0=asc&mDataProp_0=lastPacket");
    my @d = map { $_->{lastPacket} } @{$desc->{data}};
    ok(@d == 3 && $d[0] >= $d[1] && $d[1] >= $d[2] && $asc->{data}->[0]->{lastPacket} < $d[0], "legacy iSortingCols sort applied");

# csv
    my $csv = getBinary("/sessions.csv?date=-1&expression=" . uri_escape("file=$pwd/socks-http-example.pcap"))->content;
    $csv =~ s/\r//g;
    eq_or_diff ($csv, 'IP Protocol, Start Time, Stop Time, Src IP, Src Port, Src Country, Dst IP, Dst Port, Dst Country, Bytes, Data bytes, Packets, Arkime Node
tcp,1386004309468,1386004309478,10.180.156.185,53533,US,10.180.156.249,1080,US,2698,1754,14,test
tcp,1386004312331,1386004312384,10.180.156.185,53534,US,10.180.156.249,1080,US,2780,1770,15,test
tcp,1386004317979,1386004317989,10.180.156.185,53535,US,10.180.156.249,1080,US,2905,1763,17,test
', "CSV Expression");

    my $idQuery = get("/sessions.json?date=-1&expression=" . uri_escape("file=$pwd/socks-http-example.pcap"));
    #    diag "http://$ArkimeTest::host:8123/sessions.csv?date=-1&ids=" . $idQuery->{data}->[0]->{id};
    $csv = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/sessions.csv?date=-1&ids=" . $idQuery->{data}->[0]->{id})->content;
    $csv =~ s/\r//g;
    eq_or_diff ($csv,
'IP Protocol, Start Time, Stop Time, Src IP, Src Port, Src Country, Dst IP, Dst Port, Dst Country, Bytes, Data bytes, Packets, Arkime Node
tcp,1386004309468,1386004309478,10.180.156.185,53533,US,10.180.156.249,1080,US,2698,1754,14,test
', "CSV Ids");

# csv ids error path must not crash viewer (write-after-end on error)
    my $csvErr = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/sessions.csv?date=-1&segments=all&ids=" . $idQuery->{data}->[0]->{id} . "&expression=" . uri_escape("ip.protocol==blah"))->content;
    like ($csvErr, qr/Can't get sessions from IDs/, "CSV Ids error message");
    unlike ($csvErr, qr/IP Protocol/, "CSV Ids error has no csv header");
    my $alive = get("/sessions.json?date=-1&expression=" . uri_escape("file=$pwd/socks-http-example.pcap"));
    is (scalar @{$alive->{data}}, 3, "viewer alive after CSV Ids error");

    my $csv = getBinary("/sessions.csv?fields=firstPacket,lastPacket,source.ip,source.geo.country_iso_code,destination.ip,destination.geo.country_iso_code,network.packets,node,tcpflags.rst,tcpflags.psh,socks.ASN&date=-1&expression=" . uri_escape("file=$pwd/socks-http-example.pcap"))->content;
    $csv =~ s/\r//g;
    eq_or_diff ($csv, 'Start Time, Stop Time, Src IP, Src Country, Dst IP, Dst Country, Packets, Arkime Node, TCP Flag RST, TCP Flag PSH,  ASN
1386004309468,1386004309478,10.180.156.185,US,10.180.156.249,US,14,test,0,4,"AS15133 MCI Communications Services, Inc. d/b/a Verizon Business"
1386004312331,1386004312384,10.180.156.185,US,10.180.156.249,US,15,test,0,4,
1386004317979,1386004317989,10.180.156.185,US,10.180.156.249,US,17,test,0,6,"AS15133 MCI Communications Services, Inc. d/b/a Verizon Business"
', "CSV Expression");

# csv unknown view
    my $csv = getBinary("/sessions.csv?view=unknown&date=-1&expression=" . uri_escape("file=$pwd/socks-http-example.pcap"))->content;
    $csv =~ s/\r//g;
    eq_or_diff ($csv, 'Could not build query. Err: Can\'t find view');

    my $csv = getBinary("/sessions.csv?view=unknown&fields=firstPacket,lastPacket,source.ip,source.geo.country_iso_code,destination.ip,destination.geo.country_iso_code,network.packets,node,tcpflags.rst,tcpflags.psh,socks.ASN&date=-1&expression=" . uri_escape("file=$pwd/socks-http-example.pcap"))->content;
    $csv =~ s/\r//g;
    eq_or_diff ($csv, 'Could not build query. Err: Can\'t find view');

# csv should respect length parameter (visible sessions export)
    my $csvOne = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/sessions.csv?length=1&date=-1&expression=" . uri_escape("file=$pwd/socks-http-example.pcap"))->content;
    $csvOne =~ s/\r//g;
    my @lines = split(/\n/, $csvOne);
    is (scalar @lines, 2, "CSV length=1 returns header + 1 row");

    my $csvTwo = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/sessions.csv?length=2&date=-1&expression=" . uri_escape("file=$pwd/socks-http-example.pcap"))->content;
    $csvTwo =~ s/\r//g;
    @lines = split(/\n/, $csvTwo);
    is (scalar @lines, 3, "CSV length=2 returns header + 2 rows");

# pcap should respect length parameter (visible sessions export)
    my $pcapAll = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/sessions/pcap/sessions.pcap?date=-1&expression=" . uri_escape("file=$pwd/socks-http-example.pcap"))->content;
    my $pcapOne = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/sessions/pcap/sessions.pcap?length=1&date=-1&expression=" . uri_escape("file=$pwd/socks-http-example.pcap"))->content;
    ok (length($pcapOne) < length($pcapAll), "PCAP length=1 returns smaller file than no length limit");
    ok (length($pcapOne) > 24, "PCAP length=1 returns more than just pcap header");

# bigendian pcap fs tests
    my $json = get("/sessions.json?date=-1&fields=fileId&expression=" . uri_escape("file=$pwd/bigendian.pcap"));
    ok (exists $json->{data}->[0]->{nodehost}, "requires nodehost");
    ok ($json->{data}->[0]->{fileId}->[0] =~ /bigendian.pcap/, "correct fs");

# bigendian pcap fs tests 2 fields
    my $json = get("/sessions.json?date=-1&fields=tls&fields=fileId&expression=" . uri_escape("file=$pwd/bigendian.pcap"));
    ok ($json->{data}->[0]->{fileId}->[0] =~ /bigendian.pcap/, "correct fs");

# no map data
    $json = get("/sessions.json?startTime=1386004308&stopTime=1386004400&facets=1&expression=" . uri_escape("file=$pwd/bigendian.pcap|file=$pwd/socks-http-example.pcap|file=$pwd/bt-tcp.pcap"));
    eq_or_diff($json->{map}, from_json('{}'), "no map data");

# Check file != blah.pcap
    my $json = get("/sessions.json?date=-1&expression=" . uri_escape("file=$pwd/bigendian.pcap|file=$pwd/socks-http-example.pcap|file=$pwd/bt-tcp.pcap"));
    is ($json->{recordsFiltered}, 6, "file ==");
    my $json = post("/api/sessions", '{"date": -1, "expression": "file!=' . $pwd . '/bigendian.pcap&&file=' . $pwd . '/socks-http-example.pcap|file=' . $pwd . '/bt-tcp.pcap"}');
    is ($json->{recordsFiltered}, 5, "file !=");

# Check file == EXISTS!
    my $json = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("file==EXISTS!&&file=$pwd/bigendian.pcap|file=$pwd/socks-http-example.pcap|file=$pwd/bt-tcp.pcap"));
    is ($json->{recordsFiltered}, 6, "file == EXISTS!");

# buildquery should return a query and indices for GET and POST
    $json = viewerGet("/api/buildquery");
    ok (exists $json->{esquery}, "buildquery returns esquery");
    ok (exists $json->{indices}, "buildquery returns indices");
    $json = viewerPost("/api/buildquery");
    ok (exists $json->{esquery}, "buildquery returns esquery");
    ok (exists $json->{indices}, "buildquery returns indices");

# should be able to download single pcap
    $response = getBinary("/api/session/test/" . $id . "/pcap");
    is (unpack("H*", $response->content), "a1b2c3d40002000400000000000000000000ffff000000014fa11b2900025436000000620000006200005e0001b10021280529ba08004500005430a70000ff010348c0a8b1a00a400b3108000afb43a800004fa11b290002538d08090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f202122232425262728292a2b2c2d2e2f30313233343536374fa11b2d00081331000000620000006200005e0001b10021280529ba08004500005430a80000ff010347c0a8b1a00a400b3108004bcb43ca00004fa11b2d0008129108090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f202122232425262728292a2b2c2d2e2f3031323334353637", "can download pcap");

# should get error if not able to download pcap
    $response = getBinary("/api/session/test/nonexistingid/pcap");
    is (unpack("H*", $response->content), "", "shouldn't find pcap");
    is ($response->{_rc}, "500", "can't find pcap returns 500");

# posted session bodies, s2s only, must have a valid packetPos and node
    foreach my $body ('{}', '[]', '{"fields":{"packetPos":"x","node":"test"}}', '{"fields":{"packetPos":[1,"2"],"node":"test"}}', '{"fields":{"packetPos":[1],"node":["test"]}}') {
        $response = s2sPost("/api/session/test3/$id/pcap", $body);
        is ($response->code, 500, "post pcap with body $body returns 500");
    }
    $response = getBinary("/api/session/test/" . $id . "/pcap");
    is ($response->code, 200, "can still download pcap after bad post bodies");

# should be able to download multiple sessions pcap using list of ids
    $response = getBinary("/api/sessions/pcap/sessions.pcap?date=-1&segments=no&ids=". $id);
    is (unpack("H*", $response->content), "a1b2c3d40002000400000000000000000000ffff000000014fa11b2900025436000000620000006200005e0001b10021280529ba08004500005430a70000ff010348c0a8b1a00a400b3108000afb43a800004fa11b290002538d08090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f202122232425262728292a2b2c2d2e2f30313233343536374fa11b2d00081331000000620000006200005e0001b10021280529ba08004500005430a80000ff010347c0a8b1a00a400b3108004bcb43ca00004fa11b2d0008129108090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f202122232425262728292a2b2c2d2e2f3031323334353637", "can download pcap using list of ids");

# should be able to download entire session pcap (related sessions by rootId)
    my $longSession = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("file=$pwd/long-session.pcap"));
    my $rootId = $longSession->{data}->[0]->{rootId};
    $response = getBinary("/api/session/entire/test/" . $rootId . ".pcap");
    ok(length($response->content) >= 24, "entire pcap has content");

# entire session pcap must apply the user's forced expression to the linked sessions
    my $entireAll = $response->content;

    viewerPostToken("/api/user", '{"userId": "sac-entire", "userName": "UserName", "enabled":true, "password":"password", "expression":"packets == 1", "roles": ["arkimeUser"]}', $token);

    # long-session.pcap is a 1 packet and a 4 packet segment sharing a rootId,
    # the forced expression above only allows the 1 packet one
    my $oneSession = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("file=$pwd/long-session.pcap && packets == 1"));
    my $oneId = $oneSession->{data}->[0]->{id};
    my $onePcap = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$oneId/pcap")->content;

    $response = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/entire/test/$rootId.pcap?arkimeRegressionUser=sac-entire");
    is (unpack("H*", $response->content), unpack("H*", $onePcap), "entire pcap only has the segment the forced expression allows");
    ok (length($response->content) < length($entireAll), "entire pcap drops the linked segments the forced expression excludes");

    viewerDeleteToken("/api/user/sac-entire", $token);

# should get error if get pcap can't find sessions from list of ids
    $json = viewerGet("/api/sessions/pcap/sessions.pcap?date=-1&segments=no&ids=nonexistingid");
    is ($json->{text}, "no sessions found", "can't download pcap because sessions can't be found with list of ids");

# should be able to download multiple sessions pcap using query
    $response = getBinary("/api/sessions/pcap/sessions.pcap?length=10000&date=-1&expression=" . uri_escape("file=$pwd/bigendian.pcap"));
    is (unpack("H*", $response->content), "a1b2c3d40002000400000000000000000000ffff000000014fa11b2900025436000000620000006200005e0001b10021280529ba08004500005430a70000ff010348c0a8b1a00a400b3108000afb43a800004fa11b290002538d08090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f202122232425262728292a2b2c2d2e2f30313233343536374fa11b2d00081331000000620000006200005e0001b10021280529ba08004500005430a80000ff010347c0a8b1a00a400b3108004bcb43ca00004fa11b2d0008129108090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f202122232425262728292a2b2c2d2e2f3031323334353637", "can download pcap using query");

# send to node endpoints are s2s only
    my $response = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/send?saveId=id&remoteCluster=test2");
    is($response->code, 401, "send session requires s2s");
    $response = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8123/api/sessions/test/send?saveId=id&remoteCluster=test2", Content => '{"ids":"abc"}', 'Content-Type' => 'application/json');
    is($response->code, 401, "send sessions requires s2s");

# POST pcap takes the session, so its pcap file and offsets, from the body, peers only
    $response = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8123/api/session/test/x.pcap", Content => '{"fields":{"node":"test","packetPos":[-1,24]}}', 'Content-Type' => 'application/json');
    is($response->code, 401, "POST session pcap requires s2s");

# node test is remote from viewer test2 (8124). The proxy signs the path it sends, so a path
# that new URL() collapses must be refused, or it reaches s2s only routes on the peer
    my $dots = join('/', ('%2e%2e') x 5);
    $response = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8124/api/session/test/x/pcap/$dots/api/session/test/abc/send?saveId=id&remoteCluster=nope");
    is($response->code, 400, "proxy refuses dot segments");
    unlike($response->content, qr/Unknown cluster/, "proxy dot segments don't reach s2s only send");

# only origin-form targets are proxied (raw socket, LWP would normalize these). Absolute-form can
# replace the node's host, or even on its origin (test is localhost:8123) send a different path
    {
        my $raw = sub {
            my ($target) = @_;
            my $sock = IO::Socket::INET->new(PeerAddr => $ArkimeTest::host, PeerPort => 8124, Proto => 'tcp', Timeout => 10) or return '';
            print $sock "GET $target HTTP/1.1\r\nHost: $ArkimeTest::host:8124\r\nConnection: close\r\n\r\n";
            my $resp = '';
            eval {
                local $SIG{ALRM} = sub { die "timeout\n" };
                alarm 10;
                local $/;
                $resp = <$sock> // '';
                alarm 0;
            };
            close $sock;
            return $resp;
        };

        my $resp = $raw->("http://$ArkimeTest::host:8125/api/session/test/x/pcap");
        like($resp, qr{^HTTP/\S+ 400}, "proxy refuses absolute-form target");
        like($resp, qr/Bad path/, "proxy absolute-form target not proxied");
        like($raw->("http://localhost:8123/api/session/test/$id/pcap"), qr{^HTTP/\S+ 400}, "proxy refuses absolute-form target on the node's origin");
        like($raw->("http://user:pass\@localhost:8123/api/session/test/$id/pcap"), qr{^HTTP/\S+ 400}, "proxy refuses absolute-form target with userinfo");
        like($raw->("http:///api/session/test/x/pcap"), qr{^HTTP/\S+ 400}, "proxy refuses absolute-form target with an empty host");
    }

    SKIP: {
        skip "sessions are not in Elasticsearch to read and duplicate", 4 if $ArkimeTest::sessionsDbNonES;

        # bodyhash builds the proxied path from the hash, a / in it must not become a path separator
        (my $bodyHashId = $id) =~ s/^\w\@(?:[^:]*:)?//; # session id to es _id
        my $bodyHashHit = esPost("/tests_sessions3-*/_search", to_json({ query => { ids => { values => [$bodyHashId] } } }))->{hits}->{hits}->[0];
        (my $bodyHashIndex = $bodyHashHit->{_index}) =~ s/^tests_/tests2_/;
        esPost("/$bodyHashIndex/_doc/$bodyHashId?refresh=true", to_json($bodyHashHit->{_source}));
        my $hash = "x" . ("%2F.." x 6) . "%2Fapi%2Fsession%2Ftest%2Fabc%2Fsend%3FsaveId%3Did%26remoteCluster%3Dnope";
        $response = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8124/api/sessions/bodyhash/$hash?date=-1&expression=" . uri_escape("id==$bodyHashId"));
        unlike($response->content, qr/Unknown cluster/, "bodyhash hash doesn't reach s2s only send");
        like($response->content, qr/No match/i, "bodyhash hash looked up as a hash on the peer");

        # test2 has postPcapFetch, so its pcap export POSTs the session to node test
        my $remotePcap = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8124/api/sessions.pcap?date=-1&expression=" . uri_escape("id==$bodyHashId"))->content;
        my $directPcap = getBinary("/api/session/test/$id.pcap")->content;
        ok(length($directPcap) > 24 && $remotePcap eq $directPcap, "postPcapFetch pcap export from a remote node")
          or diag("remote pcap " . length($remotePcap) . " bytes, direct pcap " . length($directPcap) . " bytes\nremote: " . unpack("H*", $remotePcap) . "\ndirect: " . unpack("H*", $directPcap));
        esDelete("/$bodyHashIndex/_doc/$bodyHashId?refresh=true");
    }

sub s2sGet {
    my ($path) = @_;
    return $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8126$path", ':x-arkime-auth' => '{"path": "' . $path . '", "user": "anonymous", "date": ' . time() * 1000 . '}');
}

sub s2sPost {
    my ($path, $content) = @_;
    return $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8126$path", Content => $content, 'Content-Type' => 'application/json', ':x-arkime-auth' => '{"path": "' . $path . '", "user": "anonymous", "date": ' . time() * 1000 . '}');
}

# Test errors for /api/session/:node/:id/send
    $response = s2sGet("/api/session/unknownnode/abc/send");
    is(substr($response->content, 0, 50), "Can't find view url for 'unknownnode' check viewer");

    $json = from_json(s2sGet("/api/session/test3/abc/send")->content);
    is($json->{success}, 0, "send session missing saveId");
    is($json->{i18n}, "api.sessions.missingSaveId", "send session missing saveId i18n");

    $json = from_json(s2sGet("/api/session/test3/abc/send?saveId=id")->content);
    is($json->{success}, 0, "send session missing cluster");
    is($json->{i18n}, "api.sessions.missingCluster", "send session missing cluster i18n");

    $json = from_json(s2sGet("/api/session/test3/abc/send?saveId=id&cluster=unknown")->content);
    is($json->{success}, 0, "send session cluster param missing cluster");
    is($json->{i18n}, "api.sessions.missingCluster", "send session cluster param missing cluster i18n");

    $json = from_json(s2sGet("/api/session/test3/abc/send?saveId=id&remoteCluster=unknown")->content);
    is($json->{success}, 0, "send session unknown cluster");
    is($json->{i18n}, "api.sessions.unknownCluster", "send session unknown cluster i18n");

    $json = from_json(s2sGet("/api/session/test3/abc/send?saveId=id&remoteCluster=test2&tags=a&tags=b")->content);
    is($json->{success}, 0, "send session tags array");
    is($json->{i18n}, "api.sessions.tagsMustBeString", "send session tags array i18n");

# Test errors for /api/sessions/:nodeName/send
    $response = s2sPost("/api/sessions/unknownnode/send", '{}');
    is(substr($response->content, 0, 50), "Can't find view url for 'unknownnode' check viewer");

    $json = from_json(s2sPost("/api/sessions/test3/send", '{}')->content);
    is($json->{success}, 0, "send sessions missing saveId");
    is($json->{i18n}, "api.sessions.missingSaveId", "send sessions missing saveId i18n");

    $json = from_json(s2sPost("/api/sessions/test3/send?saveId=id", '{}')->content);
    is($json->{success}, 0, "send sessions missing cluster");
    is($json->{i18n}, "api.sessions.missingCluster", "send sessions missing cluster i18n");

    $json = from_json(s2sPost("/api/sessions/test3/send?saveId=id&cluster=unknown", '{}')->content);
    is($json->{success}, 0, "send sessions cluster param missing cluster");
    is($json->{i18n}, "api.sessions.missingCluster", "send sessions cluster param missing cluster i18n");

    $json = from_json(s2sPost("/api/sessions/test3/send?saveId=id&remoteCluster=unknown", '{}')->content);
    is($json->{success}, 0, "send sessions unknown cluster");
    is($json->{i18n}, "api.sessions.unknownCluster", "send sessions unknown cluster i18n");

    $json = from_json(s2sPost("/api/sessions/test3/send?saveId=id&remoteCluster=test2", '{}')->content);
    is($json->{success}, 0, "send sessions missing ids");
    is($json->{i18n}, "api.sessions.missingIds", "send sessions missing ids i18n");

# A node-to-node request with a query string must pass s2s auth on the far end.
# ViewerUtils.makeRequest used to sign only url.pathname, but the token is bound
# to the path the remote sees in req.url, query string included, so every call
# with parameters was rejected there - which silently broke sending sessions to
# a remote cluster from a node the viewer does not own.
    $json = viewerGet("/regressionTests/makeRequestQuery/test");
    unlike($json->{response}, qr/Unauthorized based on bad url/, "makeRequest signs the query string");
    like($json->{response}, qr/"matched":false/, "makeRequest with a query string reaches the s2s handler");

# Test errors for /api/sessions/send
    $json = viewerPostToken("/api/sessions/send", '', $token);
    is($json->{success}, 0, "send all missing cluster");
    is($json->{i18n}, "api.sessions.missingCluster", "send all missing cluster i18n");

    $json = viewerPostToken("/api/sessions/send", "wrongparam=unknown", $token);
    is($json->{success}, 0, "send all cluster param missing cluster");
    is($json->{i18n}, "api.sessions.missingCluster", "send all cluster param missing cluster i18n");

    $json = viewerPostToken("/api/sessions/send", "remoteCluster=unknown", $token);
    is($json->{success}, 0, "send all unknown cluster");
    is($json->{i18n}, "api.sessions.unknownCluster", "send all unknown cluster i18n");

# Check twice in a row to make sure sort working
    my $json1 = post("/api/sessions", '{"flatten":1,"length":50,"facets":1,"bounding":"last","interval":"auto","cancelId":"47ad2fc7-2f95-43b1-95eb-1704f248e821","date":"-1","order":"lastPacket:desc","fields":"ipProtocol,firstPacket,lastPacket,source.ip,source.geo.country_iso_code,source.port,destination.ip,destination.geo.country_iso_code,destination.port,network.packets,totDataBytes,network.bytes,node,protocol,tags,http.uri,email.src,email.dst,email.subject,email.filename,dns.host,cert.alt,irc.channel"}');
    my $json2 = post("/api/sessions", '{"flatten":1,"length":50,"facets":1,"bounding":"last","interval":"auto","cancelId":"47ad2fc7-2f95-43b1-95eb-1704f248e821","date":"-1","order":"lastPacket:desc","fields":"ipProtocol,firstPacket,lastPacket,source.ip,source.geo.country_iso_code,source.port,destination.ip,destination.geo.country_iso_code,destination.port,network.packets,totDataBytes,network.bytes,node,protocol,tags,http.uri,email.src,email.dst,email.subject,email.filename,dns.host,cert.alt,irc.channel"}');
    eq_or_diff($json1, $json2);

# Check spanning
    $json = get("/sessions.json?length=1000&start=2&date=-1&facets=1&spanning=true&expression=" . uri_escape("file=*/long-session.pcap"));
    is($json->{graph}->{interval}, 86400);
    is(scalar @{$json->{graph}->{'destination.bytesHisto'}}, 1);
    is($json->{graph}->{'destination.bytesHisto'}->[0]->[0], 1401321600000);
    is($json->{graph}->{'destination.bytesHisto'}->[0]->[1], 126);

    $json = get("/sessions.json?length=1000&start=2&date=-1&facets=1&spanning=true&interval=minute&expression=" . uri_escape("file=*/long-session.pcap"));
    is($json->{graph}->{interval}, 60);
    is(scalar @{$json->{graph}->{'destination.bytesHisto'}}, 16);
    is($json->{graph}->{'destination.bytesHisto'}->[0]->[0], 1401385380000);
    is($json->{graph}->{'destination.bytesHisto'}->[0]->[1], 126);
    is($json->{graph}->{'destination.bytesHisto'}->[15]->[0], 1401386280000);
    is($json->{graph}->{'destination.bytesHisto'}->[15]->[1], 126);

# Test /api/sessions/decodings
    $json = viewerGet("/api/sessions/decodings");
    ok(ref $json eq 'HASH', "decodings returns an object");

# unique with bad view should return error as text/plain
    my $resp = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/unique?field=source.ip&view=unknown&date=-1&expression=" . uri_escape("file=$pwd/socks-http-example.pcap"));
    like ($resp->content, qr/Can't find view/, "unique bad view error text");
    is ($resp->header('Content-Type'), 'text/plain; charset=utf-8', "unique bad view content-type");

# multiunique with unknown expression field should return error as text/plain
    $resp = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/multiunique?exp=FAKEFIELD&date=-1&expression=" . uri_escape("file=$pwd/socks-http-example.pcap"));
    like ($resp->content, qr/Unknown expression FAKEFIELD/, "multiunique bad field error text");
    is ($resp->header('Content-Type'), 'text/plain; charset=utf-8', "multiunique bad field content-type");

# multiunique with bad view should return error as text/plain (BuildQuery error path)
    $resp = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/multiunique?exp=source.ip&date=-1&view=BADVIEW&expression=" . uri_escape("file=$pwd/socks-http-example.pcap"));
    like ($resp->content, qr/Can't find view/, "multiunique bad view error text");
    is ($resp->header('Content-Type'), 'text/plain; charset=utf-8', "multiunique bad view content-type");

# spigraphhierarchy with bad view should return error as json (noCacheJson protected)
    $resp = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/spigraphhierarchy?exp=source.ip&date=-1&view=BADVIEW&expression=" . uri_escape("file=$pwd/socks-http-example.pcap"));
    like ($resp->content, qr/Can't find view/, "spigraphhierarchy bad view error text");
    like ($resp->header('Content-Type'), qr|application/json|, "spigraphhierarchy bad view content-type is json");

# TCP reassembly synthetic pcap tests
    my $json = get("/sessions.json?length=1000&date=-1&expression=" . uri_escape("file=$pwd/tcp-reassembly-synthetic.pcap"));
    is ($json->{recordsFiltered}, 11, "tcp-reassembly 11 sessions");

    # Build a hash of source port -> session id
    my %portToId;
    for my $session (@{$json->{data}}) {
        $portToId{$session->{source}->{port}} = $session->{id};
    }

    my $expectedHex = "3031323334353637383961626364656630313233343536373839616263646566";
    my $expectedGapHex = "3031323334353637000000000000000030313233343536373839616263646566";

    # Port 40001: Normal ordered segments
    my $response = getBinary("/test/raw/" . $portToId{40001} . "?type=dst");
    is (unpack("H*", $response->content), $expectedHex, "tcp-reassembly normal (40001)");

    # Port 40002: Full retransmit
    $response = getBinary("/test/raw/" . $portToId{40002} . "?type=dst");
    is (unpack("H*", $response->content), $expectedHex, "tcp-reassembly full retransmit (40002)");

    # Port 40003: Partial retransmit
    $response = getBinary("/test/raw/" . $portToId{40003} . "?type=dst");
    is (unpack("H*", $response->content), $expectedHex, "tcp-reassembly partial retransmit (40003)");

    # Port 40004: Out of order
    $response = getBinary("/test/raw/" . $portToId{40004} . "?type=dst");
    is (unpack("H*", $response->content), $expectedHex, "tcp-reassembly out of order (40004)");

    # Port 40005: Gap (8 missing bytes zero-filled)
    $response = getBinary("/test/raw/" . $portToId{40005} . "?type=dst");
    is (unpack("H*", $response->content), $expectedGapHex, "tcp-reassembly gap (40005)");

    # Port 40006: Partial retransmit + cascade
    $response = getBinary("/test/raw/" . $portToId{40006} . "?type=dst");
    is (unpack("H*", $response->content), $expectedHex, "tcp-reassembly partial + cascade (40006)");

    # Port 40007: Multiple partial retransmits
    $response = getBinary("/test/raw/" . $portToId{40007} . "?type=dst");
    is (unpack("H*", $response->content), $expectedHex, "tcp-reassembly multi-partial (40007)");

# The viewer rebuilds tcp streams and ip datagrams the way capture parsed them
{
    my %ipToId;
    my $edge = get("/sessions.json?length=1000&date=-1&expression=" . uri_escape("file=$pwd/tcp-edge_synthetic.pcap"));
    for my $session (@{$edge->{data}}) {
        $ipToId{$session->{source}->{ip}} = $session->{id};
    }

    # Data on a SYN or SYN-ACK is the start of the stream
    my $raw = getBinary("/test/raw/" . $ipToId{"10.78.0.1"} . "?type=src");
    is ($raw->content, "GET /tfo-syn-data HTTP/1.1\r\nHost: tfo-syn-data.tcp.test\r\n\r\n", "tcp-edge all of the request in the SYN");
    $raw = getBinary("/test/raw/" . $ipToId{"10.78.0.2"} . "?type=src");
    is ($raw->content, "GET /tfo-syn-half HTTP/1.1\r\nHost: tfo-syn-half.tcp.test\r\n\r\n", "tcp-edge half of the request in the SYN");
    $raw = getBinary("/test/raw/" . $ipToId{"10.78.0.4"} . "?type=src");
    is ($raw->content, "GET /tfo-synack-data HTTP/1.1\r\nHost: tfo-synack-data.tcp.test\r\n\r\n", "tcp-edge request in the SYN, response in the SYN-ACK");
    $raw = getBinary("/test/raw/" . $ipToId{"10.78.0.4"} . "?type=dst");
    is ($raw->content, "HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n", "tcp-edge response in the SYN-ACK");

    # The first copy wins when the SYN data is sent again with other bytes, and a SYN with another ISN isn't part of it.
    # The last octet is the case's position in gen_tcp-edge_synthetic.py's CASES, so adding a case renumbers the ones
    # after it; gen/gen_tcp-edge_synthetic.py --list prints the order.
    $raw = getBinary("/test/raw/" . $ipToId{"10.78.0.81"} . "?type=src");
    is ($raw->content, "GET /syn-data-decoy/aaaaaaaa HTTP/1.1\r\nHost: bbbbbbbb.syn-data-decoy.tcp.test\r\n\r\n", "tcp-edge SYN data wins over the resend");
    $raw = getBinary("/test/raw/" . $ipToId{"10.78.0.90"} . "?type=src");
    is ($raw->content, "GET /syn-second-isn HTTP/1.1\r\nHost: syn-second-isn.tcp.test\r\n\r\n", "tcp-edge SYN with another ISN is left out");
    $raw = getBinary("/test/raw/" . $ipToId{"10.78.0.91"} . "?type=src");
    is ($raw->content, "GET /syn-isn-flood HTTP/1.1\r\nHost: syn-isn-flood.tcp.test\r\n\r\n", "tcp-edge SYNs with other ISNs after a plain handshake are left out");

    # Fragments that compete for the start or the end of a datagram
    $edge = get("/sessions.json?length=1000&date=-1&expression=" . uri_escape("file=$pwd/ip-edge_synthetic.pcap"));
    for my $session (@{$edge->{data}}) {
        $ipToId{$session->{source}->{ip}} = $session->{id};
    }
    $raw = getBinary("/test/raw/" . $ipToId{"10.79.0.86"} . "?type=src");
    like ($raw->content, qr/\x0ev4-first-tie--\x06ipedge/, "ip-edge the first of two first fragments wins");
    unlike ($raw->content, qr/v4-first-tie-b/, "ip-edge the second first fragment isn't used");
    $raw = getBinary("/test/raw/" . $ipToId{"fd79::57"} . "?type=src");
    like ($raw->content, qr/\x0ev6-first-tie--\x06ipedge/, "ip-edge ip6 the first of two first fragments wins");
    $raw = getBinary("/test/raw/" . $ipToId{"10.79.0.88"} . "?type=src");
    like ($raw->content, qr/\x18a{24}\x06ipedge/, "ip-edge the first of two last fragments says where it ends");

    # Tunnels: HTTP inside L2TP, the same fragmented question in two VXLAN networks, and packets
    # capture put back in the tunnel's own session because the fragment in them was never completed
    my $tunnel = get("/sessions.json?length=1000&date=-1&expression=" . uri_escape("file=$pwd/tunnel_synthetic.pcap"));
    my %tunnelId;
    for my $session (@{$tunnel->{data}}) {
        $tunnelId{"$session->{source}->{ip}:$session->{source}->{port}"} = $session->{id};
    }
    $raw = getBinary("/test/raw/" . $tunnelId{"10.10.0.2:40000"} . "?type=src");
    like ($raw->content, qr/^GET \/l2tp.txt HTTP\/1.1\r\n/, "tunnel http inside l2tp");
    $raw = getBinary("/test/raw/" . $tunnelId{"172.16.10.1:53053"} . "?type=src");
    like ($raw->content, qr/\x07ten-vni\x07example\x00.*\x07two-vni\x07example\x00/s, "tunnel each vxlan network's fragments put back together on their own");
    $raw = getBinary("/test/raw/" . $tunnelId{"10.9.31.1:1701"} . "?type=src");
    like ($raw->content, qr/^flow from 1701\x00\x02/, "tunnel fragment never completed, the packet is the flow's own udp");
    $raw = getBinary("/test/raw/" . $tunnelId{"10.9.36.1:40036"} . "?type=src");
    like ($raw->content, qr/^\x09\x00\x00\x00.*\x08\x00\x00\x00\x00\x00\x24\x00/s, "tunnel fragment never completed, the packet is the vxlan's own udp");
}

# hidePcap / disablePcapDownload authorization on body & bodyhash endpoints
    my $bId = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("file=$pwd/smtp-zip.pcap"))->{data}->[0]->{id};

    addUser("-n testuser hpBodyUser hpBodyUser hpBodyUser --hidePcap --roles arkimeUser");
    addUser("-n testuser dpdBodyUser dpdBodyUser dpdBodyUser --disablePcapDownload --roles arkimeUser");

    my $base = "http://$ArkimeTest::host:8123";

    # body & bodypng: only hidePcap blocks; disablePcapDownload users may still view
    for my $url ("/api/session/test/$bId/body/file/1/x.pellet",
                 "/api/session/test/$bId/bodypng/file/1/x") {
        is   ($ArkimeTest::userAgent->get("$base$url?arkimeRegressionUser=hpBodyUser")->code,  403, "hidePcap blocks $url");
        isnt ($ArkimeTest::userAgent->get("$base$url?arkimeRegressionUser=dpdBodyUser")->code, 403, "disablePcapDownload allowed on $url");
    }

    # bodyhash: both hidePcap and disablePcapDownload block
    for my $url ("/api/sessions/bodyhash/abc123",
                 "/api/session/test/$bId/bodyhash/abc123") {
        is ($ArkimeTest::userAgent->get("$base$url?arkimeRegressionUser=hpBodyUser")->code,  403, "hidePcap blocks $url");
        is ($ArkimeTest::userAgent->get("$base$url?arkimeRegressionUser=dpdBodyUser")->code, 403, "disablePcapDownload blocks $url");
    }

################################################################################
# /api/sessions/summary - modular dashboard widgets (#3971)
#   Responses stream as a JSON array: [ {stats}, {widget}, ..., {} ]
#   The endpoint is token protected (checkHeaderToken) so POST with a token.
#   The startTime/stopTime window below matches the "short" facets test (3 sessions).
################################################################################
    my $sumExpr = "file=$pwd/bigendian.pcap|file=$pwd/socks-http-example.pcap|file=$pwd/bt-tcp.pcap";

    # --- legacy fields-string path (back compat) ---
    my $sumLegacy = viewerPostToken("/api/sessions/summary", to_json({
        startTime => 1386004308, stopTime => 1386004400, facets => 1,
        expression => $sumExpr, fields => "protocols,ip.src"
    }), $token);

    is (ref($sumLegacy), "ARRAY", "summary streams a JSON array");
    is ($sumLegacy->[0]->{sessions}, 3, "summary legacy stats sessions");
    ok (defined $sumLegacy->[0]->{bytes}, "summary legacy stats has bytes");
    ok (defined $sumLegacy->[0]->{graph}, "summary legacy stats has graph");

    my ($protoW) = grep { ref($_) eq "HASH" && ($_->{field} // "") eq "protocols" } @$sumLegacy;
    ok (defined $protoW, "summary legacy has protocols widget");
    is ($protoW->{viewMode}, "pie", "summary legacy protocols default viewMode");
    is ($protoW->{metricType}, "sessions", "summary legacy protocols default metricType");
    is (ref($protoW->{data}), "ARRAY", "summary legacy protocols data is an array");

    my ($srcW) = grep { ref($_) eq "HASH" && ($_->{field} // "") eq "ip.src" } @$sumLegacy;
    ok (defined $srcW, "summary legacy has ip.src widget");
    is ($srcW->{viewMode}, "bar", "summary legacy ip.src default viewMode");

    # --- per-widget widgets[] path: per-widget length + two widgets on one field ---
    my $sumWidgets = viewerPostToken("/api/sessions/summary", to_json({
        startTime => 1386004308, stopTime => 1386004400, facets => 1,
        expression => $sumExpr,
        widgets => [
            { id => "wAll", field => "protocols", length => 100, order => "desc" },
            { id => "wOne", field => "protocols", length => 1,   order => "desc" }
        ]
    }), $token);

    is ($sumWidgets->[0]->{sessions}, 3, "summary widgets stats sessions");
    my ($wAll) = grep { ref($_) eq "HASH" && ($_->{id} // "") eq "wAll" } @$sumWidgets;
    my ($wOne) = grep { ref($_) eq "HASH" && ($_->{id} // "") eq "wOne" } @$sumWidgets;
    ok (defined $wAll, "summary widgets wAll chunk present");
    ok (defined $wOne, "summary widgets wOne chunk present (same field, distinct id)");
    is ($wAll->{field}, "protocols", "wAll echoes field");
    is ($wOne->{length}, 1, "wOne echoes per-widget length");
    cmp_ok (scalar(@{$wOne->{data}}), "<=", 1, "wOne honors per-widget length 1");
    cmp_ok (scalar(@{$wAll->{data}}), ">=", scalar(@{$wOne->{data}}), "wAll returns at least as many items as wOne");

    # --- per-widget local expression is ANDed with the global search ---
    # global = socks only; the andFilter widget adds file=bigendian, so the
    # combined query matches nothing (a session is never in two files)
    my $sumExpr2 = viewerPostToken("/api/sessions/summary", to_json({
        startTime => 1386004308, stopTime => 1386004400, facets => 1,
        expression => "file=$pwd/socks-http-example.pcap",
        widgets => [
            { id => "noFilter",  field => "protocols", length => 100 },
            { id => "andFilter", field => "protocols", length => 100, expression => "file=$pwd/bigendian.pcap" }
        ]
    }), $token);

    my ($noF)  = grep { ref($_) eq "HASH" && ($_->{id} // "") eq "noFilter" } @$sumExpr2;
    my ($andF) = grep { ref($_) eq "HASH" && ($_->{id} // "") eq "andFilter" } @$sumExpr2;
    cmp_ok (scalar(@{$noF->{data}}), ">=", 1, "unfiltered widget returns data");
    is (scalar(@{$andF->{data}}), 0, "per-widget expression is ANDed with global (no session is in both files)");

    # --- missing widgets/fields -> 400 ---
    my $sumErr = viewerPostToken("/api/sessions/summary", to_json({
        startTime => 1386004308, stopTime => 1386004400, expression => $sumExpr
    }), $token);
    ok (defined $sumErr->{error}, "summary requires fields or widgets");

    # --- empty widgets[] -> stats chunk only (no widget chunks) ---
    my $sumStatsOnly = viewerPostToken("/api/sessions/summary", to_json({
        startTime => 1386004308, stopTime => 1386004400, facets => 1,
        expression => $sumExpr, widgets => []
    }), $token);
    is (ref($sumStatsOnly), "ARRAY", "summary empty widgets returns an array");
    is ($sumStatsOnly->[0]->{sessions}, 3, "summary empty widgets still returns stats");
    my @sumWidgetChunks = grep { ref($_) eq "HASH" && defined $_->{id} } @$sumStatsOnly;
    is (scalar @sumWidgetChunks, 0, "summary empty widgets has no widget chunks");

    # --- noStats skips the stats chunk (incremental single-widget fetch) ---
    my $sumNoStats = viewerPostToken("/api/sessions/summary", to_json({
        startTime => 1386004308, stopTime => 1386004400, noStats => \1,
        expression => $sumExpr, widgets => [{ id => "n1", field => "protocols", length => 10 }]
    }), $token);
    is (ref($sumNoStats), "ARRAY", "summary noStats returns an array");
    my @noStatsBands = grep { ref($_) eq "HASH" && defined $_->{sessions} } @$sumNoStats;
    is (scalar @noStatsBands, 0, "summary noStats omits the stats chunk");
    my ($n1) = grep { ref($_) eq "HASH" && ($_->{id} // "") eq "n1" } @$sumNoStats;
    ok (defined $n1, "summary noStats still returns the widget chunk");

    # --- per-widget metric basis: 'sessions' (count) vs a numeric field (summed) ---
    my $sumMetric = viewerPostToken("/api/sessions/summary", to_json({
        startTime => 1386004308, stopTime => 1386004400,
        expression => $sumExpr,
        widgets => [
            { id => "mSess",  field => "protocols", length => 100, metricType => "sessions" },
            { id => "mBytes", field => "protocols", length => 100, metricType => "bytes", order => "desc" }
        ]
    }), $token);

    my ($mSess)  = grep { ref($_) eq "HASH" && ($_->{id} // "") eq "mSess" }  @$sumMetric;
    my ($mBytes) = grep { ref($_) eq "HASH" && ($_->{id} // "") eq "mBytes" } @$sumMetric;
    ok (defined $mSess,  "summary metric sessions widget present");
    ok (defined $mBytes, "summary metric bytes widget present");
    is ($mBytes->{metricType}, "bytes", "summary metric widget echoes selected metricType");
    cmp_ok (scalar(@{$mSess->{data}}), ">", 0, "summary metric sessions widget has data");

    # sessions metric: the visualized value mirrors the session (doc) count
    is ($mSess->{data}->[0]->{value}, $mSess->{data}->[0]->{sessions}, "summary sessions metric value equals session count");

    # numeric-field metric: each item carries a summed value, Top N ordered by it
    ok (exists $mBytes->{data}->[0]->{value}, "summary numeric metric data item has value");
    cmp_ok ($mBytes->{data}->[0]->{value}, ">=", 0, "summary numeric metric value is non-negative");
    my $metricOrdered = 1;
    for (my $k = 1; $k < scalar(@{$mBytes->{data}}); $k++) {
        $metricOrdered = 0 if $mBytes->{data}->[$k]->{value} > $mBytes->{data}->[$k - 1]->{value};
    }
    ok ($metricOrdered, "summary numeric metric Top N ordered by metric value desc");

    # --- a non-numeric metricType falls back to session count instead of erroring ---
    my $sumBadMetric = viewerPostToken("/api/sessions/summary", to_json({
        startTime => 1386004308, stopTime => 1386004400,
        expression => $sumExpr,
        widgets => [{ id => "mBad", field => "protocols", length => 100, metricType => "protocols" }]
    }), $token);
    my ($mBad) = grep { ref($_) eq "HASH" && ($_->{id} // "") eq "mBad" } @$sumBadMetric;
    ok (defined $mBad, "summary non-numeric metric widget present");
    ok (!defined $mBad->{error}, "summary non-numeric metric does not error the widget");
    cmp_ok (scalar(@{$mBad->{data}}), ">", 0, "summary non-numeric metric widget still returns data");
    is ($mBad->{data}->[0]->{value}, $mBad->{data}->[0]->{sessions}, "summary non-numeric metric falls back to session count");

    # --- an all-whitespace/comma fields string is rejected (dropped-guard regression) ---
    my $sumBlankFields = viewerPostToken("/api/sessions/summary", to_json({
        startTime => 1386004308, stopTime => 1386004400, expression => $sumExpr, fields => " , "
    }), $token);
    ok (defined $sumBlankFields->{error}, "summary rejects an all-whitespace fields string");

    # --- orderBy: 'key' ranks the buckets by the field's own value instead of the metric ---
    my $sumKey = viewerPostToken("/api/sessions/summary", to_json({
        startTime => 1386004308, stopTime => 1386004400,
        expression => $sumExpr,
        widgets => [
            { id => "kPlain",   field => "port.dst",    length => 5 },
            { id => "kAsc",     field => "port.dst",    length => 5,   order => "asc",  orderBy => "key" },
            { id => "kDesc",    field => "port.dst",    length => 5,   order => "desc", orderBy => "key" },
            { id => "kText",    field => "protocols",   length => 100, order => "asc",  orderBy => "key" },
            { id => "kBucket",  field => "port.dst",    length => 100, order => "asc",  orderBy => "key", bucketInterval => 1024 },
            { id => "kSpecial", field => "ip.dst:port", length => 5,   order => "asc",  orderBy => "key" },
            { id => "kBad",     field => "port.dst",    length => 5,   orderBy => "nope" }
        ]
    }), $token);
    my %keyW = map { $_->{id} => $_ } grep { ref($_) eq "HASH" && defined $_->{id} } @$sumKey;
    is ($keyW{kPlain}->{orderBy}, "value", "summary orderBy defaults to value");
    is ($keyW{kAsc}->{orderBy}, "key", "summary orderBy key is echoed");
    is ($keyW{kBad}->{orderBy}, "value", "summary unknown orderBy falls back to value");
    is ($keyW{kBad}->{data}->[0]->{item}, $keyW{kPlain}->{data}->[0]->{item}, "summary unknown orderBy ranks like the plain widget");

    my @kAsc = map { $_->{item} } @{$keyW{kAsc}->{data}};
    my @kDesc = map { $_->{item} } @{$keyW{kDesc}->{data}};
    ok (scalar(@kAsc) > 0 && scalar(@kAsc) <= 5, "summary key asc honors the limit");
    is_deeply (\@kAsc, [sort { $a <=> $b } @kAsc], "summary key asc ports are numerically ascending");
    is_deeply (\@kDesc, [sort { $b <=> $a } @kDesc], "summary key desc ports are numerically descending");
    cmp_ok ($kAsc[0], "<=", $kDesc[-1], "summary key asc starts at or below the smallest port desc reaches");
    my @plainPorts = sort { $a <=> $b } map { $_->{item} } @{$keyW{kPlain}->{data}};
    cmp_ok ($kAsc[0], "<=", $plainPorts[0], "summary key asc starts at or below the top-by-count widget's smallest port");

    my @kText = map { $_->{item} } @{$keyW{kText}->{data}};
    cmp_ok (scalar(@kText), ">", 1, "summary key asc on a text field has data");
    is_deeply (\@kText, [sort @kText], "summary key asc protocols are alphabetical");

    my @kRanges = map { $_->{range}->[0] } @{$keyW{kBucket}->{data}};
    cmp_ok (scalar(@kRanges), ">", 0, "summary key asc with bucketInterval has data");
    is_deeply (\@kRanges, [sort { $a <=> $b } @kRanges], "summary key asc bucket ranges are ascending");
    is ($keyW{kBucket}->{data}->[0]->{item}, "$kRanges[0]-" . ($kRanges[0] + 1023), "summary key asc first bucket item is its range");

    is ($keyW{kSpecial}->{orderBy}, "key", "summary special field accepts orderBy key");
    cmp_ok (scalar(@{$keyW{kSpecial}->{data}}), ">", 0, "summary special field key order has data");

    # --- bucketInterval: an integer field's values grouped into ranges of a fixed width ---
    my $sumBucket = viewerPostToken("/api/sessions/summary", to_json({
        startTime => 1386004308, stopTime => 1386004400,
        expression => $sumExpr,
        widgets => [
            { id => "bPlain",   field => "port.dst",    length => 100 },
            { id => "bPort",    field => "port.dst",    length => 100, bucketInterval => 1024 },
            { id => "bOne",     field => "port.dst",    length => 100, bucketInterval => 1 },
            { id => "bText",    field => "protocols",   length => 100, bucketInterval => 1024 },
            { id => "bSpecial", field => "ip.dst:port", length => 100, bucketInterval => 1024 },
            { id => "bLimit",   field => "port.dst",    length => 1,   bucketInterval => 1 },
            { id => "bBad",     field => "port.dst",    length => 100, bucketInterval => -5 }
        ]
    }), $token);
    my %bucketW = map { $_->{id} => $_ } grep { ref($_) eq "HASH" && defined $_->{id} } @$sumBucket;
    ok (defined $bucketW{bPlain}, "summary bucket plain port.dst widget present");
    ok (defined $bucketW{bPort}, "summary bucket port.dst widget present");
    is ($bucketW{bPort}->{bucketInterval}, 1024, "summary bucket widget echoes bucketInterval");
    cmp_ok (scalar(@{$bucketW{bPort}->{data}}), ">", 0, "summary bucket widget has data");

    # each item is a '<start>-<end>' range of the requested width, aligned to it
    my $bucketItems = 1;
    my $bucketRanges = 1;
    my $bucketOrdered = 1;
    my $bucketSessions = 0;
    my $prevSessions;
    foreach my $d (@{$bucketW{bPort}->{data}}) {
        $bucketItems = 0 unless $d->{item} =~ /^\d+-\d+$/;
        my $r = $d->{range};
        $bucketRanges = 0 unless ref($r) eq "ARRAY" && @$r == 2 && $r->[1] - $r->[0] == 1023 && $r->[0] % 1024 == 0 && $d->{item} eq "$r->[0]-$r->[1]";
        $bucketOrdered = 0 if defined $prevSessions && $d->{sessions} > $prevSessions;
        $prevSessions = $d->{sessions};
        $bucketSessions += $d->{sessions};
    }
    ok ($bucketItems, "summary bucket items are start-end ranges");
    ok ($bucketRanges, "summary bucket ranges are aligned and bucketInterval wide");
    ok ($bucketOrdered, "summary bucket ranges ordered by session count desc");
    my $plainSessions = 0;
    $plainSessions += $_->{sessions} foreach @{$bucketW{bPlain}->{data}};
    is ($bucketSessions, $plainSessions, "summary bucket ranges cover the same sessions as the plain values");

    # a width of 1 is one bucket per value, named by the value alone
    is ($bucketW{bOne}->{bucketInterval}, 1, "summary bucket width 1 echoed");
    my $oneItems = 1;
    my $oneRanges = 1;
    foreach my $d (@{$bucketW{bOne}->{data}}) {
        $oneItems = 0 unless $d->{item} =~ /^\d+$/;
        $oneRanges = 0 unless ref($d->{range}) eq "ARRAY" && $d->{range}->[0] == $d->{range}->[1] && $d->{item} eq $d->{range}->[0];
    }
    ok ($oneItems, "summary bucket width 1 items are plain values");
    ok ($oneRanges, "summary bucket width 1 ranges are single values");
    is (join(",", sort map { $_->{item} } @{$bucketW{bOne}->{data}}), join(",", sort map { $_->{item} } @{$bucketW{bPlain}->{data}}), "summary bucket width 1 lists the same values as the plain widget");

    # only an integer field can be bucketed; others ignore bucketInterval
    ok (!defined $bucketW{bText}->{bucketInterval}, "summary bucket ignored on a text field");
    ok (!exists $bucketW{bText}->{data}->[0]->{range}, "summary bucket text field items have no range");
    ok (!defined $bucketW{bSpecial}->{bucketInterval}, "summary bucket ignored on a special field");

    # the Top N limit applies to the buckets
    is (scalar(@{$bucketW{bLimit}->{data}}), 1, "summary bucket limit applied to the buckets");

    # a non-positive width falls back to one bucket per value
    ok (!defined $bucketW{bBad}->{bucketInterval}, "summary bucket non-positive width ignored");
    ok ($bucketW{bBad}->{data}->[0]->{item} =~ /^\d+$/ && !exists $bucketW{bBad}->{data}->[0]->{range}, "summary bucket non-positive width lists plain values");

# hostile fields param: a backtick in a field name must not break out of the
# generated query, and __proto__ path segments must not be materialized
    my $hostile = get("/api/sessions?date=-1&fields=" . uri_escape('source.ip,evil`--,__proto__.polluted') . "&expression=" . uri_escape("file=$pwd/socks-http-example.pcap"));
    cmp_ok ($hostile->{recordsFiltered}, '>=', 1, "hostile fields param still returns sessions");
    is ($hostile->{data}->[0]->{source}->{ip}, "10.180.156.185", "hostile fields param returns requested fields");

# multi viewer must combine metric sub-aggregations across clusters instead of
# keeping whichever cluster reached a histogram bucket first — the Sessions
# timeline's bytes/packets series are built from those sub-aggregations, while
# its sessions series comes from the bucket count and was always correct
SKIP: {
    skip "sessions are not in Elasticsearch to read and duplicate", 3 if $ArkimeTest::sessionsDbNonES;

    my $mmWindow = "startTime=1386004308&stopTime=1386004400";
    my $mmFound = esPost("/tests_sessions3-13m12/_search?size=1", to_json({
        query => { range => { firstPacket => { gte => 1386004308000, lte => 1386004400000 } } }
    }));
    my $mmSrc = $mmFound->{hits}->{hits}->[0]->{_source};
    ok (defined $mmSrc, "found a session to duplicate into the second cluster");

    # the same session in the second cluster lands in the same histogram bucket
    esPost("/tests2_sessions3-13m12/_doc/multimerge1?refresh=true", to_json($mmSrc));
    my $mmSingle = viewerGet("/api/sessions?facets=1&$mmWindow")->{graph};
    my $mmMulti = multiGet("/api/sessions?facets=1&$mmWindow")->{graph};
    esDelete("/tests2_sessions3-13m12/_doc/multimerge1?refresh=true");

    my $mmPackets = ($mmSrc->{source}->{packets} // 0) + ($mmSrc->{destination}->{packets} // 0);
    is ($mmMulti->{sessionsTotal}, $mmSingle->{sessionsTotal} + 1, "multi viewer counts the second cluster's session");
    is ($mmMulti->{"network.packetsTotal"}, $mmSingle->{"network.packetsTotal"} + $mmPackets, "multi viewer sums packets across clusters");
}

# The graph only carries what the timeline draws: with metricOnly just sessions, and with a
# metric that field's series too, each the same as in the full graph
{
    my $gtUrl = "/api/sessions?date=-1&facets=1&length=2&expression=" . uri_escape("file=$pwd/bigendian.pcap|file=$pwd/socks-http-example.pcap|file=$pwd/bt-tcp.pcap");
    my $gtFull = viewerGet($gtUrl);
    my $histos = sub { [sort grep { /Histo$/ } keys %{$_[0]->{graph}}] };
    eq_or_diff ($histos->($gtFull), [sort qw(sessionsHisto source.packetsHisto destination.packetsHisto source.bytesHisto destination.bytesHisto client.bytesHisto server.bytesHisto)], "graph type: every timeline series without metricOnly");

    my $gtSessions = viewerGet("$gtUrl&metricOnly=true");
    eq_or_diff ($histos->($gtSessions), ['sessionsHisto'], "graph type: metricOnly is only the sessions series");
    eq_or_diff ($gtSessions->{graph}->{sessionsHisto}, $gtFull->{graph}->{sessionsHisto}, "graph type: the same sessions series", { context => 3 });
    eq_or_diff ($gtSessions->{data}, $gtFull->{data}, "graph type: the same sessions", { context => 3 });
    is ($gtSessions->{recordsFiltered}, $gtFull->{recordsFiltered}, "graph type: the same count");

    my $gtBytes = viewerGet("$gtUrl&metricOnly=true&metric=bytes");
    eq_or_diff ($histos->($gtBytes), ['destination.bytesHisto', 'sessionsHisto', 'source.bytesHisto'], "graph type: a metric adds only its series");
    eq_or_diff ([map { $gtBytes->{graph}->{$_} } qw(sessionsHisto source.bytesHisto destination.bytesHisto network.bytesTotal)], [map { $gtFull->{graph}->{$_} } qw(sessionsHisto source.bytesHisto destination.bytesHisto network.bytesTotal)], "graph type: the same metric series and total", { context => 3 });

    my $gtData = viewerGet("$gtUrl&metricOnly=true&metric=databytes");
    eq_or_diff ($histos->($gtData), ['client.bytesHisto', 'server.bytesHisto', 'sessionsHisto'], "graph type: data bytes is the client and server series");

    # a metric that isn't a numeric field, or a raw db field name in metricField, sums nothing
    eq_or_diff ($histos->(viewerGet("$gtUrl&metricOnly=true&metric=ip.src")), ['sessionsHisto'], "graph type: a non numeric metric is ignored");
    eq_or_diff ($histos->(viewerGet("$gtUrl&metricOnly=true&metricField=source.ip")), ['sessionsHisto'], "graph type: metricField can't be set by the request");

    # graphOnly is the same graph with no sessions or map, facets or not
    my $gtGraphUrl = "/api/sessions?date=-1&length=2&map=true&graphOnly=true&metricOnly=true&metric=bytes&expression=" . uri_escape("file=$pwd/bigendian.pcap|file=$pwd/socks-http-example.pcap|file=$pwd/bt-tcp.pcap");
    my $gtGraph = viewerGet($gtGraphUrl);
    eq_or_diff ($gtGraph->{graph}, $gtBytes->{graph}, "graph only: the same graph", { context => 3 });
    eq_or_diff ($gtGraph->{data}, [], "graph only: no sessions");
    eq_or_diff ($gtGraph->{map}, {}, "graph only: no map");
    is ($gtGraph->{recordsFiltered}, $gtFull->{recordsFiltered}, "graph only: the same count");
    my $gtGraphMulti = multiGet($gtGraphUrl);
    eq_or_diff ([@{$gtGraphMulti}{qw(graph data map recordsFiltered)}], [@{$gtGraph}{qw(graph data map recordsFiltered)}], "graph only: the same from the multi viewer", { context => 3 });
}
