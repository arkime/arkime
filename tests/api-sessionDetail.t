use Test::More tests => 127;

use Cwd;
use URI::Escape;
use Digest::MD5 qw(md5_hex);
use ArkimeTest;
use JSON;
use Data::Dumper;
use strict;

my $pwd = "*/pcap";

# new /detail api
    my $sdId = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("file=$pwd/http-content-gzip.pcap"));
    my $id = $sdId->{data}->[0]->{id};
    my $encodedId = uri_escape($id);

    # /detail returns { html, info }; assert against the decoded parts
    my $sd = decode_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/detail")->content);
    ok($sd->{html} =~ m{sessionid.*\Q$id\E}s, "/detail");
    ok($sd->{html} =~ m{Tags.*md5taggertest1}s, "/detail Tags");
    is($sd->{info}->{id}, $id, "/detail info id");
    ok($sd->{info}->{packets} > 0, "/detail info packets");

    $sd = decode_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8125/api/session/test/$id/detail")->content);
    ok($sd->{html} =~ m{sessionid.*\Q$id\E}s, "multi /detail");
    ok($sd->{html} =~ m{Tags.*md5taggertest1}s, "multi /detail Tags");

# tshark
    my $tsharkProbe = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/tshark");
    SKIP: {
        skip "tshark not available on viewer", 8 if $tsharkProbe->code != 200;
        ok($tsharkProbe->content =~ m{"layers":\[.*"name":"frame"}s, "/tshark");
        ok($tsharkProbe->content =~ m{"bytes":"[0-9a-f]+"}s, "/tshark bytes");
        ok($tsharkProbe->content =~ m{"info":"[^"]+"}s, "/tshark info");
        ok($tsharkProbe->content =~ m{"protocol":"[^"]+"}s, "/tshark protocol");
        ok($tsharkProbe->content !~ m{"name":"_ws\.col}s, "/tshark no column layer");

        my $tsharkNoBytes = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/tshark?bytes=false");
        ok($tsharkNoBytes->content !~ m{"bytes":}s, "/tshark bytes=false");

        # a decoded / or # in the id or node would reach another route on the owning node
        my $tsharkBadId = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/${id}%2Fpcap/tshark");
        is($tsharkBadId->code, 400, "/tshark rejects a session id with a slash");
        my $tsharkBadNode = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test%23x/$id/tshark");
        is($tsharkBadNode->code, 400, "/tshark rejects a node name with a hash");
    }

    my $tsharkMulti = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8125/api/session/test/$id/tshark");
    SKIP: {
        skip "tshark not available on multi viewer", 2 if $tsharkMulti->code != 200;
        ok($tsharkMulti->content =~ m{"layers":\[.*"name":"frame"}s, "multi /tshark");
        ok($tsharkMulti->content =~ m{"bytes":"[0-9a-f]+"}s, "multi /tshark bytes");
    }

# multi /packets
    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8125/api/session/test/$id/packets?line=false&ts=false&base=natural")->content;
    ok(bin2hex($sd) =~ /636f6c3a2038303a71756963.*08000000000002/, "multi encoding:natural");

# http
    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?line=false&ts=false&base=natural&showFrames=true")->content;
    my $count = 0;
    while ($sd =~ /ts-value/g) {
        $count++;
    }
    is ($count, 12);

    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?line=false&ts=false&base=natural")->content;
    ok(bin2hex($sd) =~ /636f6c3a2038303a71756963.*08000000000002/, "encoding:natural");

    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?line=false&ts=false&base=ascii")->content;
    ok(bin2hex($sd) =~ /636f6c3a2038303a71756963.*08000000000002/, "encoding:ascii");

    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?line=false&ts=false&base=hex")->content;
    ok($sd =~ /636f 6c3a 2038 303a 7175 6963 0d0a 0d0a.*col:.80:quic.*0800 0000 0000 02ff/s, "encoding:hex");

    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?line=true&ts=false&base=hex")->content;
    ok($sd =~ /00000272:.*636f 6c3a 2038 303a 7175 6963 0d0a 0d0a.*col:.80:quic.*00000000:.*0800 0000 0000 02ff/s, "encoding:hex line:true");

# a fractional packet count is used as a whole number; it used to throw in
# reassembly and leave the request unanswered
    my $fracPackets = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?line=false&ts=false&base=natural&packets=1.5");
    my $onePacket = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?line=false&ts=false&base=natural&packets=1");
    is($fracPackets->code, 200, "fractional packets answers");
    is($fracPackets->content, $onePacket->content, "fractional packets matches packets=1");

# find-in-packets (byte-level content search)
    # ascii search is case-insensitive and wraps the matched bytes in a find-hit span
    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?line=false&ts=false&base=natural&search=QUIC&searchType=ascii")->content;
    ok($sd =~ m{class="find-hit find-hit-start">quic</span>}s, "find natural ascii (case-insensitive)");

    # the same match highlights the anchor byte (q = 0x71) in hex mode
    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?line=false&ts=false&base=hex&search=quic&searchType=ascii")->content;
    ok($sd =~ m{class="find-hit find-hit-start">71</span>}s, "find hex via ascii search");

    # hex search type matches against the hex byte string
    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?line=false&ts=false&base=hex&search=717569&searchType=hex")->content;
    ok($sd =~ m{class="find-hit find-hit-start">71</span>}s, "find hex via hex search");

    # a term that isn't present produces no highlights
    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?line=false&ts=false&base=natural&search=zzznotpresentzzz&searchType=ascii")->content;
    ok($sd !~ m{find-hit}s, "find no match -> no highlights");

    # no search param -> highlighting is off by default
    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?line=false&ts=false&base=natural")->content;
    ok($sd !~ m{find-hit}s, "find off by default");

# http gzip:true
    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?line=false&ts=false&base=natural&gzip=true")->content;
    ok($sd =~ /col:.80:quic.*&lt;\?xml version=&quot;1.0&quot;\?&gt;/s, "encoding:natural gzip:true");

    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?line=false&ts=false&base=ascii&gzip=true")->content;
    ok($sd =~ /col:.80:quic.*&lt;\?xml version=&quot;1.0&quot;\?&gt;/s, "encoding:ascii gzip:true");

    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?line=false&ts=false&base=hex&gzip=true")->content;
    ok($sd =~ /636f 6c3a 2038 303a 7175 6963 0d0a 0d0a.*col:.80:quic.*3c3f 786d 6c20 7665 7273 696f 6e3d 2231.*&lt;\?xml.version=&quot;1/s, "encoding:hex gzip:true");

    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?line=true&ts=false&base=hex&gzip=true")->content;
    ok($sd =~ /00000272:.*636f 6c3a 2038 303a 7175 6963 0d0a 0d0a.*col:.80:quic.*00000000:.*3c3f 786d 6c20 7665 7273 696f 6e3d 2231.*&lt;\?xml.version=&quot;1/s, "encoding:hex gzip:true");


# http image:true
    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?line=false&ts=false&base=natural&image=true")->content;
    ok($sd =~ m{col:.80:quic.*test/\Q$encodedId\E/body/file/1/crossdomain.xml.pellet}s, "encoding:natural image:true");

    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?line=false&ts=false&base=ascii&image=true")->content;
    ok($sd =~ m{col:.80:quic.*test/\Q$encodedId\E/body/file/1/crossdomain.xml.pellet}s, "encoding:ascii image:true");

    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?line=false&ts=false&base=hex&image=true")->content;
    ok($sd =~ m{636f 6c3a 2038 303a 7175 6963 0d0a 0d0a.*col:.80:quic.*test/\Q$encodedId\E/body/file/1/crossdomain.xml.pellet}s, "encoding:hex image:true");

    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?line=true&ts=false&base=hex&image=true")->content;
    ok($sd =~ m{00000272:.*636f 6c3a 2038 303a 7175 6963 0d0a 0d0a.*col:.80:quic.*test/\Q$encodedId\E/body/file/1/crossdomain.xml.pellet}s, "encoding:hex line:true image:true");

# smtp
    $sdId = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("file=$pwd/smtp-zip.pcap"));
    $id = $sdId->{data}->[0]->{id};
    $encodedId = uri_escape($id);

    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?line=false&ts=false&base=natural&image=false")->content;
    ok($sd =~ /UEsDBAoAAAAAACdOkUME9yniBgAAAAYAAAAFABwAZmlsZTFVVAkAA2lksFJpZLBSdXgLAAEE/, "smtp encoding:natural image:false");

    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?line=false&ts=false&base=natural&image=true")->content;
    ok($sd =~ m{href="api/session/test/\Q$encodedId\E/body/file/1/a.zip.pellet">a.zip<\/a>}s, "smtp encoding:natural image:true");

    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/test\/$id\/body\/file\/1\/a.zip.pellet")->content;
    ok(bin2hex($sd) eq "504b03040a0000000000274e914304f729e2060000000600000005001c0066696c653155540900036964b0526964b05275780b0001044c060000040204000066696c65310a504b03040a0000000000294e9143c7a404c9060000000600000005001c0066696c653255540900036e64b0526e64b05275780b0001044c060000040204000066696c65320a504b01021e030a0000000000274e914304f729e20600000006000000050018000000000001000000a4810000000066696c653155540500036964b05275780b0001044c0600000402040000504b01021e030a0000000000294e9143c7a404c90600000006000000050018000000000001000000a4814500000066696c653255540500036e64b05275780b0001044c0600000402040000504b05060000000002000200960000008a0000000000", "smtp zip file");

# smtp-html
    $sdId = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("file=$pwd/smtp-html.pcap"));
    $id = $sdId->{data}->[0]->{id};
    $encodedId = uri_escape($id);
    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?line=false&ts=false&base=natural&image=true")->content;
    ok($sd =~ m{&lt;a href=http:&#47;&#47;link.com&gt;link&lt;&#47;a&gt;}s, "smtp-html encoding:natural image:true");

# an IP row's menu names the real fields capture made: ip.X has country.X,
# asn.X and rir.X (the email and dns views pass just X)
    foreach my $ip ("email", "dns", "xff") {
        $sdId = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("ip.$ip == EXISTS!"));
        $id = $sdId->{data}->[0]->{id};
        $sd = decode_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/detail")->content)->{html};
        ok($sd =~ m{exportUnique\(&quot;ip\.$ip&quot;, 0\)}s && $sd =~ m{openSpiGraph\(&quot;country\.$ip&quot;\)}s && $sd =~ m{exportUnique\(&quot;rir\.$ip&quot;, 1\)}s, "ip.$ip menu fields");
        ok($sd !~ m{&quot;(?:$ip|ip\.$ip)\.(?:country|asn|rir)&quot;}s && $sd !~ m{exportUnique\(&quot;$ip&quot;}s, "ip.$ip no made up fields");
    }
# an IP field that isn't ip.X keeps <exp>.country
    $sdId = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("dhcp.requestIp == EXISTS!"));
    $id = $sdId->{data}->[0]->{id};
    $sd = decode_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/detail")->content)->{html};
    ok($sd =~ m{openSpiGraph\(&quot;dhcp\.requestIp\.country&quot;\)}s, "dhcp.requestIp menu fields");
    ok($sd =~ m{expr="dhcp\.requestIp"}s, "dhcp.requestIp value field");

# the session JSON gives cert dates as ms on every sessions db, getSession's
# added cert.* paths come from _source as ms not date strings
    $sdId = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("cert.notbefore == EXISTS!"));
    $id = $sdId->{data}->[0]->{id};
    my $flat = viewerGet("/api/session/" . uri_escape($id) . "?flatten=1");
    ok(($flat->{"cert.notBefore"}->[0] // 0) > 0 && ($flat->{"cert.notAfter"}->[0] // 0) > 0, "flatten cert dates are ms");
    my $unflat = viewerGet("/api/session/" . uri_escape($id));
    ok(($unflat->{cert}->[0]->{notBefore} // 0) > 0, "cert notBefore is ms");

# bodyHash in session
    $sdId = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("file=$pwd/80211http.pcap"));
    $id = $sdId->{data}->[0]->{id};

    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/bodyhash/87b94c6c763d2ae6e47cfb9c35e6d54d8a84bf125cbc9430082a9f1b3e592bec")->content;
    is($sd, "Username=Qggh&Passwd=Bhhhh&Section=Auuu", "Right sha256");

    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/bodyhash/a4a7b8b5eaf4c2cf356b1052133c6cdb")->content;
    is($sd, "Username=Q&Passwd=B&Section=A", "Right md5");

    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/bodyhash/87b94c6c763d2ae6e47cfb9c35e6d54d8a84bf125cbc9430082a")->content;
    is($sd, "No match", "No Match");

    # Both hashes of a gzip body find it, as it was sent and what it decompresses to
    $sdId = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("file=$pwd/http-content-gzip.pcap && http.md5=859326e557f4d7d1501b9022c9225536"));
    my $gzipId = $sdId->{data}->[0]->{id};
    foreach my $hash ("5ff7b2c69c3b22826a717cd5ea4c9f32", "859326e557f4d7d1501b9022c9225536") {
        $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$gzipId/bodyhash/$hash")->content;
        is(md5_hex($sd), $hash, "bodyhash of gzip body $hash");
    }

    # Errors aren't forwarded, they can name db exceptions or server paths.
    # Which error this hits depends on the db backend, so check the property.
    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/260101-AAAAAAAAAAAAAAAAAAAAAAAA/bodyhash/a4a7b8b5eaf4c2cf356b1052133c6cdb")->content;
    ok($sd !~ m{exception|/}, "bodyhash error has no db or path details ($sd)");

# Global bodyHash
    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/sessions/bodyhash/87b94c6c763d2ae6e47cfb9c35e6d54d8a84bf125cbc9430082a9f1b3e592bec?date=-1&expression=http.sha256=87b94c6c763d2ae6e47cfb9c35e6d54d8a84bf125cbc9430082a9f1b3e592bec")->content;
    is($sd, "Username=Qggh&Passwd=Bhhhh&Section=Auuu", "Global Right sha256");

    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/sessions/bodyhash/a4a7b8b5eaf4c2cf356b1052133c6cdb?date=-1&expression=http.md5=a4a7b8b5eaf4c2cf356b1052133c6cdb")->content;
    is($sd, "Username=Q&Passwd=B&Section=A", "Global Right md5");

    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/sessions/bodyhash/a4a7b8b5eaf4c2cf356b1052133c6cdb?date=-1&expression=http.md5=1")->content;
    is($sd, "No Match Found", "No Match Found");

    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/sessions/bodyhash/a4a7b8b5eaf4c2cf356b105c6cdb?date=-1&expression=http.md5=a4a7b8b5eaf4c2cf356b1052133c6cdb")->content;
    is($sd, "No match", "No Match");

# Global bodyHash on a remote node. The multiviewer treats every node as remote
# (multiES forces Db.isLocalView false), so this takes getBodyHash's proxy
# branch rather than reading the pellet off local disk.
    my $rsp = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8125/api/sessions/bodyhash/87b94c6c763d2ae6e47cfb9c35e6d54d8a84bf125cbc9430082a9f1b3e592bec?date=-1&expression=http.sha256=87b94c6c763d2ae6e47cfb9c35e6d54d8a84bf125cbc9430082a9f1b3e592bec");
    is($rsp->content, "Username=Qggh&Passwd=Bhhhh&Section=Auuu", "Remote Right sha256");
    is($rsp->header('content-disposition'), 'attachment; filename="post.php.pellet"', "Remote keeps content-disposition");

    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8125/api/sessions/bodyhash/a4a7b8b5eaf4c2cf356b1052133c6cdb?date=-1&expression=http.md5=a4a7b8b5eaf4c2cf356b1052133c6cdb")->content;
    is($sd, "Username=Q&Passwd=B&Section=A", "Remote Right md5");

# NOTE: ViewerUtils.proxyRequest forwards content-type and content-disposition
# but not the upstream status, so this is 200 remotely where 8123 answers 400.
    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8125/api/sessions/bodyhash/a4a7b8b5eaf4c2cf356b105c6cdb?date=-1&expression=http.md5=a4a7b8b5eaf4c2cf356b1052133c6cdb")->content;
    is($sd, "No match", "Remote No Match");

# ipv6/4 port separators
    $sdId = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("file=$pwd/v6.pcap"));
    $id = $sdId->{data}->[0]->{id};
    $sd = decode_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/detail")->content);
    ok($sd->{html} =~ m|'sessions.exportUnique', {name: "Src IP.Port"}|s, "ipv6 separator");

    $sdId = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("file=$pwd/mpls-basic.pcap"));
    $id = $sdId->{data}->[0]->{id};
    $sd = decode_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/detail")->content);
    ok($sd->{html} =~ m|'sessions.exportUnique', {name: "Src IP:Port"}|s, "ipv4 separator");

# cyberchef
    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/cyberchef.html")->content;
    ok($sd =~ m{<base href="./cyberchef/" /><meta name="referrer" content="no-referrer">}s, "cyber chef header");
    ok($sd =~ m{else if \(param.startsWith\('session'\)\)}s, "cyber chef script");

    $sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/cyberchef/test/session/$id?type=src")->content;
    is ($sd, '{"data":"000100100a0100010000010c0f0300040a010001000100100a0100010000010d0f0300040a010001000100100a0100010000010e0f0300040a010001000100100a0100010000010f0f0300040a010001000100100a010001000001100f0300040a010001000100100a010001000001110f0300040a010001"}');

# http scheme
system ("cp pcap/wireshark-smb-on-windows10.pcap ../assets/scheme1.pcap");

my $suffix = int(rand()*100000);

my $cmd = "../capture/capture $ArkimeTest::es -c config.test.ini -n test -r http://localhost:8123/assets/scheme1.pcap --tag scheme-$suffix";
system($cmd);

$sdId = viewerGet("/sessions.json?date=-1&expression=" . uri_escape(qq(tags=scheme-$suffix&&communityId=="1:aMwepcNBDLDP6EYqeqpGpJEWZUo=")));

$id = $sdId->{data}->[0]->{id};
$encodedId = uri_escape($id);

$sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?line=false&ts=false&base=ascii")->content;
ok($sd =~ m{NETWORK PROGRAM 1.0}s);

unlink "../assets/scheme1.pcap";
clusterDeleteWhere(8123, "files", {name => "http://localhost:8123/assets/scheme1.pcap"});

# Session with no packetPos / no fileId (e.g. session forwarded from a metadata-only
# source). /detail must tell the client to hidepackets, and /packets must not crash
# the viewer with TypeError: Cannot set properties of undefined (setting 'id').
my $noPcapTag = "no-pcap-detail-regression-tag";
my $noPcapDocId = "abcdef0123456789nopcap00";
my $noPcapIndex = "tests_sessions3-26m04";
my $noPcapDoc = '{
  "@timestamp": 1745000000000,
  "firstPacket": 1745000000000,
  "lastPacket": 1745000001000,
  "node": "test",
  "ipProtocol": 17,
  "source": {"ip": "10.99.99.10", "port": 1000, "bytes": 100, "packets": 1},
  "destination": {"ip": "10.99.99.20", "port": 53, "bytes": 100, "packets": 1},
  "network": {"packets": 2, "bytes": 200},
  "totDataBytes": 100,
  "length": 1,
  "protocol": ["udp"],
  "protocolCnt": 1,
  "tags": ["' . $noPcapTag . '"],
  "tagsCnt": 1
}';
sessionsPost($noPcapIndex, $noPcapDocId, $noPcapDoc);

my $noPcapList = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("tags=$noPcapTag"));
is (scalar @{$noPcapList->{data}}, 1, "no-pcap session indexed");
my $noPcapId = $noPcapList->{data}->[0]->{id};

$sd = decode_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$noPcapId/detail")->content);
ok($sd->{html} =~ m{sessionid="\Q$noPcapId\E"}s, "no-pcap /detail rendered");
ok($sd->{html} =~ m{hidepackets="true"}, "no-pcap /detail sets hidepackets=\"true\"");
ok(!$sd->{info}->{hasPackets}, "no-pcap /detail info hasPackets false");

my $noPcapPackets = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$noPcapId/packets?line=false&ts=false&base=ascii");
is ($noPcapPackets->code, 200, "no-pcap /packets returns 200 (no crash)");
ok($noPcapPackets->content !~ m{Cannot set properties of undefined}, "no-pcap /packets does not throw TypeError");

sessionsDeleteByTag($noPcapIndex, $noPcapTag);

# Test we escape {
my $xssTag = "dns-vue-xss-regression-tag";
my $xssDocId = "abcdef0123456789dnsxss00";
my $xssDoc = '{
  "@timestamp": 1745000000000,
  "firstPacket": 1745000000000,
  "lastPacket": 1745000001000,
  "node": "test",
  "ipProtocol": 17,
  "source": {"ip": "10.99.99.11", "port": 1001, "bytes": 100, "packets": 1},
  "destination": {"ip": "10.99.99.21", "port": 53, "bytes": 100, "packets": 1},
  "network": {"packets": 2, "bytes": 200},
  "totDataBytes": 100,
  "length": 1,
  "protocol": ["dns"],
  "protocolCnt": 1,
  "dns": [{"opcode": "QUERY", "qt": "A", "qc": "IN", "queryHost": "{constructor", "hostCnt": 1, "host": ["{constructor"]}],
  "dnsCnt": 1,
  "tags": ["' . $xssTag . '"],
  "tagsCnt": 1
}';
sessionsPost($noPcapIndex, $xssDocId, $xssDoc);

my $xssList = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("tags=$xssTag"));
is (scalar @{$xssList->{data}}, 1, "dns xss session indexed");
my $xssId = $xssList->{data}->[0]->{id};

$sd = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$xssId/detail")->content;
ok($sd =~ m{dns.queryTitle.{1,80}</span>&nbsp;A - &#123;constructor}s, "dns queryHost { escaped to &#123; in /detail");
ok($sd !~ m{[^"]\{constructor}s, "dns queryHost has no raw { in /detail");

sessionsDeleteByTag($noPcapIndex, $xssTag);

# Custom view labels come from the fields index, which capture nodes can write,
# so a hostile friendlyName must stay a plain string inside the Vue expressions
my $cvTag = "custom-view-label-regression-tag";
my $cvDocId = "abcdef0123456789custom00";
my $cvDoc = '{
  "@timestamp": 1745000000000,
  "firstPacket": 1745000000000,
  "lastPacket": 1745000001000,
  "node": "test",
  "ipProtocol": 6,
  "source": {"ip": "10.99.99.12", "port": 1002, "bytes": 100, "packets": 1},
  "destination": {"ip": "10.99.99.22", "port": 80, "bytes": 100, "packets": 1},
  "network": {"packets": 2, "bytes": 200},
  "totDataBytes": 100,
  "length": 1,
  "protocol": ["http"],
  "protocolCnt": 1,
  "http": {"host": ["customview.test"], "hostCnt": 1},
  "iscool": ["yes"],
  "evillabel": ["val"],
  "wise": {"str": ["boat"]},
  "cloud": {"service": ["aws"]},
  "tags": ["' . $cvTag . '"],
  "tagsCnt": 1
}';
sessionsPost($noPcapIndex, $cvDocId, $cvDoc);

my $cvList = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("tags=$cvTag"));
is (scalar @{$cvList->{data}}, 1, "custom view session indexed");
my $cvId = $cvList->{data}->[0]->{id};

$sd = decode_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$cvId/detail")->content)->{html};
ok($sd =~ m{<h4 class="session-card-title">Nice</h4>}s, "custom view title in /detail");
ok($sd =~ m{exportUnique\(&quot;iscool&quot;, 0\)}s, "custom view field menu in /detail");
# menus use the field's full name in the page's language, else the view's label (views/mixins.pug fieldName)
ok($sd =~ m{\{name: fieldName\("iscool", "Is cool"\)\}}s, "custom view label in /detail");
ok($sd =~ m{value="yes"}s, "custom view value in /detail");

my $cvEscaped = 'Evil\' + (7*191) + \'\\"\\u003cb\\u003e\\u007b\\u007bx\\u007d\\u007d';
ok($sd =~ m{\{name: fieldName\("evillabel", "\Q$cvEscaped\E"\)\}}s, "hostile label escaped in \$t text");
ok($sd =~ m{exportUnique\(&quot;evillabel&quot;, 0\)}s, "hostile label field menu in /detail");
ok($sd !~ m{'"<b>}s, "hostile label never raw in /detail");
ok($sd !~ m{\{name: "\QEvil' + (7*191) + '"\E}s, "hostile label never breaks out of the name string");
ok($sd =~ m{v-text="fieldLabel\(&quot;evillabel&quot;, &quot;\QEvil' + (7*191) + '\E}s, "hostile label kept literal in dropdown text");
ok($sd !~ m{Evil1337}s, "hostile label never evaluated as pug");

# WISE views are pug from another server, the test WISE ones are all safe pug so they show
ok($sd =~ m{<h4 class="session-card-title">Wise</h4>}s, "WISE pug view title in /detail");
ok($sd =~ m{value="boat"}s, "WISE pug view value in /detail");
ok($sd =~ m{<h4 class="session-card-title">Public Cloud</h4>}s, "WISE require view title in /detail");
ok($sd !~ m{Throws}s, "WISE view that throws only loses its own card");

sessionsDeleteByTag($noPcapIndex, $cvTag);

# decode parameter validation
    $sdId = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("file=$pwd/smtp-zip.pcap"));
    $id = $sdId->{data}->[0]->{id};

    my $response = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?decode=" . uri_escape('{"BODY-UNBASE64":{}}'));
    is ($response->code, 200, "packets with valid decode key works");

    $response = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?decode=" . uri_escape('{"FOO":{}}'));
    is ($response->code, 400, "packets with unknown decode key returns 400 instead of hanging");

    foreach my $decode ('{"hasOwnProperty":{}}', '{"toString":{}}', '{"ITEM-CB":{}}', '{"ITEM-HTTP":{}}', '{"BODY-UNBASE64":"x"}', '[]', '5') {
        $response = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?decode=" . uri_escape($decode));
        is ($response->code, 400, "packets with decode $decode returns 400");
    }

    foreach my $decode ('{"BODY-UNXOR":{"key":{}}}', '{"BODY-UNXOR":{"key":["01"],"skip":{}}}', '{"BODY-UNXOR":{"key":"01"}}') {
        $response = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets?decode=" . uri_escape($decode));
        is ($response->code, 200, "packets with decode $decode returns 200");
    }

    $response = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/packets");
    is ($response->code, 200, "packets still work after bad decode options");

# session ids that select other indices
    foreach my $sid ('3@26m04,users:anonymous', '3@*:anonymous', 'zzzz:anonymous', '3@26m04:anonymous,x') {
        $response = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/" . uri_escape($sid));
        is ($response->code, 500, "session id $sid not found");
        unlike ($response->content, qr/passStore|userId/, "session id $sid doesn't return a user");
    }

# a packet that can't be decoded, like a GRE keepalive, doesn't leave the request waiting
    $sdId = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("file=$pwd/tunnel_synthetic.pcap && ip == 10.9.53.1 && ip.protocol == gre"));
    is (scalar @{$sdId->{data}}, 2, "gre keepalive sessions");
    $ArkimeTest::userAgent->timeout(30);
    foreach my $item (@{$sdId->{data}}) {
        $response = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/raw/test/$item->{id}?type=src");
        is ($response->code, 200, "raw packets of a gre keepalive session return");
    }
    $ArkimeTest::userAgent->timeout(120);

# a field name that leads to a javascript builtin can't change it for later requests
    sessionsPost("tests_sessions3-23m01", "detailproto", '{"firstPacket":1704100000000,"lastPacket":1704100000000,"@timestamp":1704100000000,"node":"test","ipProtocol":6,"source":{"ip":"10.0.0.1","port":1},"destination":{"ip":"10.0.0.2","port":80},"tags":["detailproto"],"toString":{"call":"x"},"cert":[{"serial":"01","push":{"call":"x"}}]}');
    SKIP: {
        skip "only OpenSearch/Elasticsearch flattens fields", 1 if $ArkimeTest::sessionsDbNonES;
        my $protoFields = esPost("/tests_sessions3-23m01/_search", '{"query":{"ids":{"values":["detailproto"]}},"fields":["*"]}')->{hits}->{hits}->[0]->{fields};
        ok (exists $protoFields->{"toString.call"} && exists $protoFields->{"cert.push.call"}, "db returns the builtin named fields");
    }
    # arkstore can take a second to list an index it just made
    waitUntil(sub { viewerGet("/api/sessions?date=-1&expression=" . uri_escape("tags==detailproto"))->{recordsFiltered} == 1 }, 10);
    my $protoId = viewerGet("/api/sessions?date=-1&expression=" . uri_escape("tags==detailproto"))->{data}->[0]->{id} // "missing";
    is ($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$protoId/detail")->code, 200, "detail with builtin named fields");
    my $after = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$protoId/detail");
    is ($after->code, 200, "detail still works afterwards");
    is (viewerGet("/api/sessions?date=-1&expression=" . uri_escape("tags==detailproto"))->{recordsFiltered}, 1, "sessions still work afterwards");
    sessionsDeleteByTag("tests_sessions3-23m01", "detailproto");
    esDelete("/tests_sessions3-23m01");

# the session's own node has to be local, not only the one in the url
    sessionsPost("tests_sessions3-23m01", "detailremote", '{"firstPacket":1704100000000,"lastPacket":1704100000000,"@timestamp":1704100000000,"node":"notlocalnode","ipProtocol":6,"source":{"ip":"10.0.0.1","port":1},"destination":{"ip":"10.0.0.2","port":80},"network":{"packets":1},"tags":["detailremote"],"packetPos":[-1,24],"fileId":[1]}');
    clusterPut(8123, "files", "notlocalnode-1", {num => 1, node => "notlocalnode", name => getcwd() . "/pcap/http-content-gzip.pcap", first => 1});
    # arkstore can take a second to list an index it just made
    waitUntil(sub { viewerGet("/api/sessions?date=-1&expression=" . uri_escape("tags==detailremote"))->{recordsFiltered} == 1 }, 10);
    my $remoteId = viewerGet("/api/sessions?date=-1&expression=" . uri_escape("tags==detailremote"))->{data}->[0]->{id};
    ok ($remoteId, "session on another node is there") or $remoteId = "missing";
    foreach my $url ("packets", "pcap", "raw") {
        my $path = $url eq "packets" ? "session/test/$remoteId/packets" : $url eq "raw" ? "session/raw/test/$remoteId" : "session/test/$remoteId.pcap";
        $response = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/$path");
        unlike ($response->content, qr/HTTP\/1|crossdomain|GET \//, "$url of a session on another node not read here");
    }
    sessionsDeleteByTag("tests_sessions3-23m01", "detailremote");
    clusterDelete(8123, "files", "notlocalnode-1");
