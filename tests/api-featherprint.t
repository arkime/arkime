use Test::More tests => 104;
use ArkimeTest;
use JSON;
use URI::Escape;
use Data::Dumper;
use Test::Differences;
use strict;

# Featherprint is viewer-resident. The monitor runs only on the cron-leader;
# lookup and read APIs work on any viewer node. All feather_synthetic.pcap
# devices live in 10.177.0.0/16, which no other test pcap uses.
#
# Change events (changeMac/changeName/changeDevice/newService) fire across
# processing windows, and the whole pcap ingests inside one window -- so this
# test injects fresh session docs after the first drain and drains again to
# exercise the cross-window paths.

my $token = getTokenCookie();

# ---------------------------------------------------------------------------
# Drain the monitor over everything ingested so far.
my $proc = viewerGet("/regressionTests/processFeatherprints");
ok(defined $proc->{lpValue}, "processFeatherprints ran and returned a cursor");
my $log = viewerGet("/api/db/sessions/queries?show=recent&filter=" . uri_escape('^\(featherprint\)$'));
cmp_ok($log->{recordsFiltered}, ">", 0, "the recent queries say which are featherprint's");

# ---------------------------------------------------------------------------
# Classifications: every rule family gets exercised.
my %expect = (
  "10.177.1.50" => "apple_tv",         # nameContains via mDNS SRV target + A
  "10.177.1.51" => "chromecast",       # hasService _googlecast._tcp
  "10.177.1.52" => "printer",          # hasService _ipp._tcp
  "10.177.1.53" => "homepod",          # nameContains beats airplay_device
  "10.177.1.54" => "sonos",            # mDNS service + SSDP RINCON
  "10.177.1.55" => "nas",              # nameMatches synology
  "10.177.1.56" => "spotify_endpoint", # _services._dns-sd enumeration rdata
  "10.177.1.71" => "roku",             # ssdpUsnMatches roku:ecp
  "10.177.1.72" => "smart_tv",         # ssdpServerMatches LGTV
  "10.177.1.73" => "tradfri_gateway",  # ssdpServerMatches IKEA
  "10.177.0.12" => "raspberry_pi",     # macPrefixIn OUI beats linux vendor class
  "10.177.0.13" => "android",          # dhcpVendorClassMatches android-dhcp
  "10.177.0.14" => "windows_pc",       # dhcpVendorClassMatches MSFT
  "10.177.0.62" => "test_override",    # featherprint-rules/local.featherprint.yml wins over default.* windows_pc
);
for my $ip (sort keys %expect) {
    my $r = viewerGet("/api/featherprint/ip/$ip");
    is($r->{device}->{classification}, $expect{$ip}, "$ip classified as $expect{$ip}");
}

# ---------------------------------------------------------------------------
# Device record details.
my $atv = viewerGet("/api/featherprint/ip/10.177.1.50")->{device};
ok((grep { $_->{type} eq '_airplay._tcp' } @{$atv->{services}}),
   "appletv has _airplay._tcp service");
ok((grep { $_->{type} eq '_airplay._tcp' && $_->{port} == 7000 } @{$atv->{services}}),
   "airplay service carries the SRV port");
ok((grep { $_->{name} eq 'appletv.local' } @{$atv->{names}}),
   "appletv hostname bound from mDNS");

my $win = viewerGet("/api/featherprint/ip/10.177.0.14")->{device};
is($win->{dhcp}->{vendorClass}, "MSFT 5.0",          "dhcp vendor class recorded");
ok(defined $win->{dhcp}->{paramReqList},             "dhcp param request list recorded");
is($win->{mac}->{value}, "aa:bb:cc:00:00:04",        "mac bound via arp");

my $roku = viewerGet("/api/featherprint/ip/10.177.1.71")->{device};
ok((grep { /Roku/ } @{$roku->{ssdp}->{server}}),     "ssdp server header recorded");

my $pi = viewerGet("/api/featherprint/ip/10.177.0.12")->{device};
is($pi->{mac}->{value}, "b8:27:eb:00:00:12",         "raspberry pi mac recorded");

# ---------------------------------------------------------------------------
# History + alerts from the first drain.
my $h10 = viewerGet("/api/featherprint/history/10.177.0.10?limit=50");
ok((grep { $_->{kind} eq 'newIp' } @{$h10->{history}}),  "newIp history recorded");
ok((grep { $_->{kind} eq 'newMac' } @{$h10->{history}}), "newMac history recorded");

# Alerts are detections, raised on the newest session that shows the change.
sub fpDetections {
    my ($rule) = @_;
    return viewerGet("/api/detections?date=-1&length=1000&rule=" . uri_escape($rule));
}
ok(fpDetections("featherprint.newIp")->{recordsFiltered} > 0, "newIp detections raised");
my ($moved) = grep { $_->{arkime}->{evidence}->{after}->{mac} eq 'aa:bb:cc:00:00:01' }
   @{fpDetections("featherprint.changeIp")->{data}};
ok($moved,                                               "changeIp detection raised for the moved mac");
is($moved->{rule}->{ruleset}, "featherprint",            "the ruleset is featherprint");
is($moved->{rule}->{name}, "Featherprint: MAC moved to another IP", "the rule is named for the change");
is($moved->{event}->{dataset}, "arkime.featherprint",    "the dataset is arkime.featherprint");
is($moved->{event}->{severity}, 3,                       "changeIp is low");
like($moved->{message}, qr/^MAC aa:bb:cc:00:00:01 moved from 10\.177\.\S+ to 10\.177\.\S+$/,
                                                         "the message says where the mac moved");
is($moved->{triage}->{status}, "new",                    "it starts new");
ok(!exists $moved->{arkime}->{evidence}->{after}->{history}, "the evidence leaves out the mac history");
countTest(1, "date=-1&expression=" . uri_escape("detection.id == $moved->{id}"));

# A plain arkimeUser, for the hideFeatherprint checks below.
addUser("-n testuser featherprintuser featherprintuser featherprintuser --roles arkimeUser");

SKIP: {
    skip "a non-ES cluster db keeps the mac doc out of ES", 1 if $ArkimeTest::clusterDbNonES;
    my $fpIndex = $ENV{ARKIME_TEST_SPLIT} ? "testscl_featherprint" : "tests_featherprint";
    my $macDoc = esGet("/$fpIndex/_doc/mac:aa:bb:cc:00:00:01");
    is(scalar(@{$macDoc->{_source}->{ipHistory}}), 2,    "moved mac doc saved with both ips");
}

# ---------------------------------------------------------------------------
# Search + validation.
my $list = viewerGet("/api/featherprint/search?limit=500");
ok($list->{success} && ref($list->{devices}) eq 'ARRAY', "search returns devices array");
is($list->{total}, scalar(@{$list->{devices}}),          "search total matches the full list");
my $list1 = viewerGet("/api/featherprint/search?limit=1");
is($list1->{total}, $list->{total},                      "search total counts past the limit");
my $bymac = viewerGet("/api/featherprint/search?mac=b8:27:eb&limit=10");
ok((grep { $_->{ip} eq '10.177.0.12' } @{$bymac->{devices}}), "search by mac substring finds pi");

my $bad = viewerGet("/api/featherprint/ip/notanip");
ok(!$bad->{success},                                     "invalid ip rejected");
my $missing = viewerGet("/api/featherprint/ip/203.0.113.99");
ok(!$missing->{success},                                 "unknown ip returns not found");

# ---------------------------------------------------------------------------
# On-demand transient lookup (start=1 covers the pcap's packet times).
my $lookup = viewerGet("/api/featherprint/lookup?ip=10.177.1.51&start=1");
is($lookup->{device}->{classification}, "chromecast",    "on-demand lookup classifies chromecast");

my $st = viewerGet("/api/featherprint/state");
ok($st->{success} && $st->{state}->{lpValue} > 0,        "monitor state has a cursor");

# ---------------------------------------------------------------------------
# Second window: inject fresh sessions and drain again so cross-window change
# events fire.
my $now = time() * 1000;
my $idx = "tests_sessions3-26m04";

sessionsPost($idx, "26m04-feathertestchangemac000000", qq({
  "\@timestamp": $now, "firstPacket": $now, "lastPacket": $now, "node": "test",
  "source": {"ip": "10.177.0.10"}, "destination": {"ip": "10.177.0.1"},
  "arp": {"ip": ["10.177.0.10"], "mac": ["ff:ee:dd:00:00:0a"]},
  "protocol": ["arp"], "protocolCnt": 1
}));
sessionsPost($idx, "26m04-feathertestchangename00000", qq({
  "\@timestamp": $now, "firstPacket": $now, "lastPacket": $now, "node": "test",
  "source": {"ip": "0.0.0.0"}, "destination": {"ip": "255.255.255.255"},
  "dhcp": {"host": ["bobs-third-laptop"], "mac": ["aa:bb:cc:00:00:01"], "requestIp": ["10.177.0.11"]},
  "protocol": ["udp", "dhcp"], "protocolCnt": 2
}));
sessionsPost($idx, "26m04-feathertestnewservice00000", qq({
  "\@timestamp": $now, "firstPacket": $now, "lastPacket": $now, "node": "test",
  "source": {"ip": "10.177.1.50"}, "destination": {"ip": "224.0.0.251"},
  "dns": [{"answersCnt": 1, "answers": [{"type": "PTR", "name": "_touch-able._tcp.local", "ptr": "appletv._touch-able._tcp.local", "class": "IN", "ttl": 4500}]}],
  "protocol": ["udp", "mdns"], "protocolCnt": 2
}));
sessionsPost($idx, "26m04-feathertestchangedevice000", qq({
  "\@timestamp": $now, "firstPacket": $now, "lastPacket": $now, "node": "test",
  "source": {"ip": "10.177.1.52"}, "destination": {"ip": "224.0.0.251"},
  "dns": [{"answersCnt": 1, "answers": [{"type": "PTR", "name": "_googlecast._tcp.local", "ptr": "hpprinter._googlecast._tcp.local", "class": "IN", "ttl": 4500}]}],
  "protocol": ["udp", "mdns"], "protocolCnt": 2
}));
sessionsPost($idx, "26m04-featherteststickyname00000", qq({
  "\@timestamp": $now, "firstPacket": $now, "lastPacket": $now, "node": "test",
  "source": {"ip": "0.0.0.0"}, "destination": {"ip": "255.255.255.255"},
  "dhcp": {"host": ["android-13"], "classId": ["MSFT 5.0"], "mac": ["aa:bb:cc:00:00:03"], "requestIp": ["10.177.0.13"]},
  "protocol": ["udp", "dhcp"], "protocolCnt": 2
}));

sleep(2); # ensure the drain's end-of-window passes the injected timestamps
my $proc2 = viewerGet("/regressionTests/processFeatherprints");
ok($proc2->{lpValue} >= $proc->{lpValue},                "second drain advanced the cursor");

$h10 = viewerGet("/api/featherprint/history/10.177.0.10?limit=50");
ok((grep { $_->{kind} eq 'changeMac' } @{$h10->{history}}), "changeMac recorded across windows");
is(viewerGet("/api/featherprint/ip/10.177.0.10")->{device}->{mac}->{value},
   "ff:ee:dd:00:00:0a",                                  "device record follows the new mac");
my ($cm) = grep { $_->{arkime}->{evidence}->{ip} eq '10.177.0.10' } @{fpDetections("featherprint.changeMac")->{data}};
ok($cm,                                                  "changeMac detection raised");
is($cm->{event}->{severity}, 2,                          "changeMac is medium");
is($cm->{arkime}->{session}->{id}, "26m04-feathertestchangemac000000", "it is on the session that shows the new mac");
is($cm->{arkime}->{evidence}->{before}->{value}, "ee:ee:ee:00:00:0a", "the evidence has the old mac");
is($cm->{message}, "10.177.0.10 moved from MAC ee:ee:ee:00:00:0a to ff:ee:dd:00:00:0a (via arp)", "the message names both macs");
countTest(1, "date=-1&expression=" . uri_escape("detection.rule == featherprint.changeMac && ip == 10.177.0.10"));

# A lookup reads newest first and stops where the IP was on another MAC.
my $lk10 = viewerGet("/api/featherprint/lookup?ip=10.177.0.10&start=1")->{device};
is($lk10->{mac}->{value}, "ff:ee:dd:00:00:0a",           "lookup reports the newest owner's mac");
is($lk10->{previousOwner}->{mac}, "ee:ee:ee:00:00:0a",   "lookup names the device the ip had before");
ok($lk10->{firstSeen} >= $now,                           "lookup leaves out the earlier device's sessions");
ok(!exists viewerGet("/api/featherprint/lookup?ip=10.177.0.12&start=1")->{device}->{previousOwner},
   "lookup of an ip that kept its mac has no previous owner");

# Newer weak dhcp ties from other MACs (a returning client asking for its old
# lease, an offer turned down for another) neither take the ip over nor add
# names. A merged arp session holding the old and new MACs, the old one first,
# names the newcomer as the owner.
my $now2 = time() * 1000;
sessionsPost($idx, "26m04-feathertestreturning000000", qq({
  "\@timestamp": $now2, "firstPacket": $now2, "lastPacket": $now2, "node": "test",
  "source": {"ip": "0.0.0.0"}, "destination": {"ip": "255.255.255.255"},
  "dhcp": {"host": ["returning-laptop"], "mac": ["12:00:00:00:00:01"], "requestIp": ["10.177.0.10"]},
  "protocol": ["udp", "dhcp"], "protocolCnt": 2
}));
sessionsPost($idx, "26m04-feathertestuntakenoffer000", qq({
  "\@timestamp": $now2, "firstPacket": $now2, "lastPacket": $now2, "node": "test",
  "source": {"ip": "10.177.0.2"}, "destination": {"ip": "255.255.255.255"},
  "dhcp": {"host": ["untaken-offer"], "mac": ["12:00:00:00:00:02"], "yiaddrIp": ["10.177.0.10", "10.177.9.9"]},
  "protocol": ["udp", "dhcp"], "protocolCnt": 2
}));
sessionsPost($idx, "26m04-feathertestmergedarp000000", qq({
  "\@timestamp": $now2, "firstPacket": $now2, "lastPacket": $now2, "node": "test",
  "source": {"ip": "10.177.0.15"}, "destination": {"ip": "10.177.0.1"},
  "arp": {"ip": ["10.177.0.15"], "mac": ["aa:bb:cc:00:00:05", "12:00:00:00:00:15"]},
  "protocol": ["arp"], "protocolCnt": 1
}));
$lk10 = viewerGet("/api/featherprint/lookup?ip=10.177.0.10&start=1")->{device};
is($lk10->{mac}->{value}, "ff:ee:dd:00:00:0a",           "weak dhcp ties don't take over the ip");
ok(!(grep { $_->{name} eq 'returning-laptop' || $_->{name} eq 'untaken-offer' } @{$lk10->{names}}),
   "weak dhcp ties from other macs add no names");
is($lk10->{previousOwner}->{mac}, "ee:ee:ee:00:00:0a",   "weak dhcp ties don't become the earlier device");
my $lk15 = viewerGet("/api/featherprint/lookup?ip=10.177.0.15&start=1")->{device};
is($lk15->{mac}->{value}, "12:00:00:00:00:15",           "merged arp session: the newcomer owns the ip");
is($lk15->{previousOwner}->{mac}, "aa:bb:cc:00:00:05",   "merged arp session: the older mac is the earlier device");
is($lk15->{previousOwner}->{lastSeen}, $now2,           "merged arp session: the earlier device answered at least into it");
ok(!exists $lk15->{conflictOwner},                       "a clash that became a handover isn't also a conflict");

# 10.177.0.16: behind a MAC-NAT bridge ARP and DHCP show different MACs for one
# device, which is no change of device.
# 10.177.0.17: a short ARP clash days ago is reported but doesn't cut off the
# owner's older traffic.
# 10.177.0.18: the new device's ARP is newest, then the old device's DHCP, then
# its ARP: the old DHCP session is the earlier device's and is left out.
my $earlier = $now2 - 5000;
sessionsPost($idx, "26m04-feathertestnatdhcp00000000", qq({
  "\@timestamp": $now2, "firstPacket": $now2, "lastPacket": $now2, "node": "test",
  "source": {"ip": "10.177.0.2"}, "destination": {"ip": "255.255.255.255"},
  "dhcp": {"host": ["behind-extender"], "mac": ["12:00:00:00:00:16"], "yiaddrIp": ["10.177.0.16"]},
  "protocol": ["udp", "dhcp"], "protocolCnt": 2
}));
sessionsPost($idx, "26m04-feathertestclashnew0000000", qq({
  "\@timestamp": $now2, "firstPacket": $now2, "lastPacket": $now2, "node": "test",
  "source": {"ip": "10.177.0.17"}, "destination": {"ip": "10.177.0.1"},
  "arp": {"ip": ["10.177.0.17"], "mac": ["aa:bb:cc:00:00:07"]},
  "protocol": ["arp"], "protocolCnt": 1
}));
sessionsPost($idx, "26m04-feathertestclashold0000000", qq({
  "\@timestamp": $earlier, "firstPacket": $earlier, "lastPacket": $earlier, "node": "test",
  "source": {"ip": "10.177.0.17"}, "destination": {"ip": "10.177.0.1"},
  "arp": {"ip": ["10.177.0.17"], "mac": ["66:66:66:00:00:17", "aa:bb:cc:00:00:07"]},
  "protocol": ["arp"], "protocolCnt": 1
}));
sessionsPost($idx, "26m04-feathertestcrossnew0000000", qq({
  "\@timestamp": $now2, "firstPacket": $now2, "lastPacket": $now2, "node": "test",
  "source": {"ip": "10.177.0.18"}, "destination": {"ip": "10.177.0.1"},
  "arp": {"ip": ["10.177.0.18"], "mac": ["77:77:77:00:00:18"]},
  "protocol": ["arp"], "protocolCnt": 1
}));
sessionsPost($idx, "26m04-feathertestcrossold0000000", qq({
  "\@timestamp": $earlier, "firstPacket": $earlier, "lastPacket": $earlier, "node": "test",
  "source": {"ip": "10.177.0.2"}, "destination": {"ip": "255.255.255.255"},
  "dhcp": {"host": ["old-device-18"], "mac": ["aa:bb:cc:00:00:08"], "yiaddrIp": ["10.177.0.18"]},
  "protocol": ["udp", "dhcp"], "protocolCnt": 2
}));
my $lk16 = viewerGet("/api/featherprint/lookup?ip=10.177.0.16&start=1")->{device};
ok(!exists $lk16->{previousOwner},                       "arp and dhcp macs that differ aren't a change of device");
ok((grep { $_->{name} eq 'behind-extender' } @{$lk16->{names}}), "the dhcp name behind a mac-nat bridge is kept");
is($lk16->{mac}->{value}, "aa:bb:cc:00:00:06",           "the higher ranked arp mac is the device's mac");
my $lk17 = viewerGet("/api/featherprint/lookup?ip=10.177.0.17&start=1")->{device};
is($lk17->{mac}->{value}, "aa:bb:cc:00:00:07",           "a clash leaves the owner's mac");
ok(!exists $lk17->{previousOwner},                       "a clash isn't an earlier device");
is($lk17->{conflictOwner}->{mac}, "66:66:66:00:00:17",   "a clash names the conflicting mac");
is($lk17->{conflictOwner}->{firstSeen}, $earlier,        "a clash gives when it was seen");
ok($lk17->{firstSeen} < $earlier,                        "a clash keeps the owner's older sessions");
my $lk18 = viewerGet("/api/featherprint/lookup?ip=10.177.0.18&start=1")->{device};
is($lk18->{mac}->{value}, "77:77:77:00:00:18",           "the newest arp mac owns the ip");
is($lk18->{previousOwner}->{mac}, "aa:bb:cc:00:00:08",   "the old arp mac is the earlier device");
ok(!(grep { $_->{name} eq 'old-device-18' } @{$lk18->{names}}), "the earlier device's dhcp session is left out");

my $h11 = viewerGet("/api/featherprint/history/10.177.0.11?limit=50");
ok((grep { $_->{kind} eq 'changeName' } @{$h11->{history}}), "changeName recorded for dhcp rename");

my $h50 = viewerGet("/api/featherprint/history/10.177.1.50?limit=50");
ok((grep { $_->{kind} eq 'newService' && $_->{after}->{type} eq '_touch-able._tcp' } @{$h50->{history}}),
   "newService recorded for later announcement");

# The printer starts casting: chromecast's rule ordering beats printer.
my $h52 = viewerGet("/api/featherprint/history/10.177.1.52?limit=50");
ok((grep { $_->{kind} eq 'changeDevice' } @{$h52->{history}}), "changeDevice recorded on reclassification");
is(viewerGet("/api/featherprint/ip/10.177.1.52")->{device}->{classification},
   "chromecast",                                         "reclassified device record updated");

# A later MSFT vendor class does NOT reclassify android-13: the android rule
# matches its sticky discovered name first (rule ordering is deliberate).
is(viewerGet("/api/featherprint/ip/10.177.0.13")->{device}->{classification},
   "android",                                            "sticky name outranks later vendor class");

# ---------------------------------------------------------------------------
# hideFeatherprint blocks every non-admin route, set directly or from a role.
my $base = "http://$ArkimeTest::host:8123";
sub fpCodes {
    my ($userId, $tok) = @_;
    my @codes = map { $ArkimeTest::userAgent->get("$base$_" . ($_ =~ /\?/ ? "&" : "?") . "arkimeRegressionUser=$userId", "x-arkime-cookie" => $tok)->code }
        ("/api/featherprint/ip/10.177.1.50", "/api/featherprint/search?limit=1", "/api/featherprint/history/10.177.1.50?limit=1",
         "/api/featherprint/lookup?ip=10.177.1.51&start=1", "/api/featherprint/state");
    return \@codes;
}
my @all403 = (403) x 5;

my $json = viewerPostToken("/api/user", '{"userId": "sac-nofp", "userName": "No Featherprint", "enabled":true, "webEnabled":true, "password":"password", "roles":["arkimeUser"], "hideFeatherprint":true}', $token);
ok($json->{success}, "hideFeatherprint: user created");
my $noFpToken = getTokenCookie("sac-nofp");
is(viewerGetToken("/api/user?arkimeRegressionUser=sac-nofp", $noFpToken)->{hideFeatherprint}, 1, "hideFeatherprint: api/user returns it");
eq_or_diff(fpCodes("sac-nofp", $noFpToken), \@all403, "hideFeatherprint: every route is 403");
ok(!exists viewerGet("/api/valueactions?arkimeRegressionUser=sac-nofp")->{featherprintLookup}, "hideFeatherprint: no Featherprint Lookup value action");
ok(exists viewerGet("/api/valueactions?arkimeRegressionUser=featherprintuser")->{featherprintLookup}, "Featherprint Lookup value action without hideFeatherprint");
is($ArkimeTest::userAgent->get("$base/api/featherprint/state?arkimeRegressionUser=featherprintuser")->code, 200, "without hideFeatherprint state is 200");

$json = viewerPostToken("/api/user", '{"userId": "role:sac-nofp", "userName": "No Featherprint Role", "enabled":true, "hideFeatherprint":true}', $token);
ok($json->{success}, "hideFeatherprint: role created");
$json = viewerPostToken("/api/user", '{"userId": "sac-nofprole", "userName": "No Featherprint Role User", "enabled":true, "webEnabled":true, "password":"password", "roles":["role:sac-nofp", "arkimeUser"]}', $token);
ok($json->{success}, "hideFeatherprint: role user created");
eq_or_diff(fpCodes("sac-nofprole", getTokenCookie("sac-nofprole")), \@all403, "hideFeatherprint: from a role every route is 403");

addUser("-n testuser sac-nofpadd sac-nofpadd sac-nofpadd --hideFeatherprint --roles arkimeUser");
is($ArkimeTest::userAgent->get("$base/api/featherprint/search?arkimeRegressionUser=sac-nofpadd")->code, 403, "addUser --hideFeatherprint blocks search");

# A time limit inherited from a role applies to lookups.
$json = viewerPostToken("/api/user", '{"userId": "role:sac-fptl", "userName": "Featherprint Time Limit Role", "enabled":true, "timeLimit":1}', $token);
ok($json->{success}, "timeLimit role created");
$json = viewerPostToken("/api/user", '{"userId": "sac-fptl", "userName": "Featherprint Time Limit User", "enabled":true, "webEnabled":true, "password":"password", "roles":["role:sac-fptl", "arkimeUser"]}', $token);
ok($json->{success}, "timeLimit role user created");
my $tlRes = $ArkimeTest::userAgent->get("$base/api/featherprint/lookup?ip=10.177.1.51&start=1&arkimeRegressionUser=sac-fptl");
is($tlRes->code, 403, "lookup wider than the role time limit is refused");
like($tlRes->content, qr/time limit \(1 hours\)/, "lookup refusal names the role time limit");
my $recent = time() - 1800;
is($ArkimeTest::userAgent->get("$base/api/featherprint/lookup?ip=10.177.1.51&start=$recent&arkimeRegressionUser=sac-fptl")->code, 200, "lookup inside the role time limit works");

viewerDeleteToken("/api/user/$_", $token) foreach ("sac-nofp", "sac-nofprole", "sac-nofpadd", "role:sac-nofp", "sac-fptl", "role:sac-fptl");

# ---------------------------------------------------------------------------
# A re-run of a window, like after a lost saveState, raises nothing twice.
# The roku is forgotten so the re-run sees it as new again, with the same
# events, history and detection ids as the first drain.
SKIP: {
    skip "a non-ES cluster db keeps the device doc out of ES", 6 if $ArkimeTest::clusterDbNonES;
    my $fpIndex = $ENV{ARKIME_TEST_SPLIT} ? "testscl_featherprint" : "tests_featherprint";
    my $rokuDetections = sub {
        return scalar(grep { $_->{arkime}->{evidence}->{ip} eq '10.177.1.71' } @{fpDetections("featherprint.newIp")->{data}});
    };
    is($rokuDetections->(), 1,                           "the roku has one newIp detection");
    my $rokuHistory = scalar(@{viewerGet("/api/featherprint/history/10.177.1.71?limit=50")->{history}});
    my $from = int(viewerGet("/api/featherprint/state")->{state}->{firstProcessedTs} / 1000);
    esDelete("/$fpIndex/_doc/10.177.1.71?refresh=true");
    ok(!viewerGet("/api/featherprint/ip/10.177.1.71")->{device}, "the roku is forgotten");
    my $replay = viewerGet("/regressionTests/processFeatherprints?replayFrom=$from");
    ok(defined $replay->{lpValue},                       "the window re-ran");
    is(viewerGet("/api/featherprint/ip/10.177.1.71")->{device}->{classification}, "roku", "the re-run found the roku again");
    is($rokuDetections->(), 1,                           "the re-run raised no second newIp detection");
    is(scalar(@{viewerGet("/api/featherprint/history/10.177.1.71?limit=50")->{history}}), $rokuHistory,
                                                         "the re-run wrote no new history");
}
