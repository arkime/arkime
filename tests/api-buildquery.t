use Test::More tests => 362;
use Cwd;
use URI::Escape;
use ArkimeTest;
use Data::Dumper;
use JSON;
use Test::Differences;
use strict;

my $json;

sub doTest {
my ($expression, $expected, $debug) = @_;
    local $Test::Builder::Level = $Test::Builder::Level + 1;
    $json = viewerGet('/api/buildquery?date=-1&expression=' . uri_escape($expression));
    # An expected error (not JSON) is compared as one even when a query came back
    my $expectedQuery = eval { from_json($expected) };
    if (exists $json->{error} || !defined $expectedQuery) {
        is($json->{error}, $expected);
        diag to_json($json) if ($debug);
    } else {
        eq_or_diff($json->{esquery}->{query}->{bool}->{filter}[0], $expectedQuery, {context => 3});
        diag to_json($json->{esquery}->{query}->{bool}->{filter}[0]) if ($debug);
    }
}

# Delete shortcuts
viewerGet("/regressionTests/deleteAllShortcuts");

# Create shortcuts for testing
my $token = getTokenCookie();
my $ipshortcut1 = viewerPostToken("/api/shortcut", '{"name":"ipshortcut1","type":"ip","value":"10.10.10.10"}', $token)->{shortcut}->{id};
my $ipshortcut2 = viewerPostToken("/api/shortcut", '{"name":"ipshortcut2","type":"ip","value":"10.10.10.10"}', $token)->{shortcut}->{id};
my $ipshort3 = viewerPostToken("/api/shortcut", '{"name":"ipshort3","type":"ip","value":"10.10.10.10"}', $token)->{shortcut}->{id};

my $stringshort1 = viewerPostToken("/api/shortcut", '{"name":"stringshort1","type":"string","value":"astring1"}', $token)->{shortcut}->{id};
my $stringshort2 = viewerPostToken("/api/shortcut", '{"name":"stringshort2","type":"string","value":"astring2"}', $token)->{shortcut}->{id};

#### IP.SRC
doTest('ip.src == 1.2.3.4', '{"term":{"source.ip":"1.2.3.4"}}');
doTest('ip.src != 1.2.3.4', '{"bool":{"must_not":{"term":{"source.ip":"1.2.3.4"}}}}');

doTest('ip.src == [1.2.3.4]', '{"term":{"source.ip":"1.2.3.4"}}');
doTest('ip.src != [1.2.3.4]', '{"bool":{"must_not":{"term":{"source.ip":"1.2.3.4"}}}}');

doTest('ip.src == ]1.2.3.4[', '{"term":{"source.ip":"1.2.3.4"}}');
doTest('ip.src != ]1.2.3.4[', '{"bool":{"must_not":{"term":{"source.ip":"1.2.3.4"}}}}');

doTest('ip.src == [1.2.3.4,2.3.4.5]', '{"bool":{"should":[{"terms":{"source.ip":["1.2.3.4","2.3.4.5"]}}]}}');
doTest('ip.src != [1.2.3.4,2.3.4.5]', '{"bool":{"must_not":[{"terms":{"source.ip":["1.2.3.4","2.3.4.5"]}}]}}');

doTest('ip.src == ]1.2.3.4,2.3.4.5[', '{"bool":{"filter":[{"term":{"source.ip":"1.2.3.4"}},{"term":{"source.ip":"2.3.4.5"}}]}}');
doTest('ip.src != ]1.2.3.4,2.3.4.5[', '{"bool":{"must_not":{"bool":{"filter":[{"term":{"source.ip":"1.2.3.4"}},{"term":{"source.ip":"2.3.4.5"}}]}}}}');

doTest('ip.src == ]1.2.3.4,2.3.4.5[ && ip.src != [1.2.3.4,2.3.4.5]', '{"bool":{"filter":[{"term":{"source.ip":"1.2.3.4"}},{"term":{"source.ip":"2.3.4.5"}},{"bool":{"must_not":[{"terms":{"source.ip":["1.2.3.4","2.3.4.5"]}}]}}]}}');
doTest('ip.src != ]1.2.3.4,2.3.4.5[ && ip.src == [1.2.3.4,2.3.4.5]', '{"bool":{"filter":[{"bool":{"must_not":{"bool":{"filter":[{"term":{"source.ip":"1.2.3.4"}},{"term":{"source.ip":"2.3.4.5"}}]}}}},{"bool":{"should":[{"terms":{"source.ip":["1.2.3.4","2.3.4.5"]}}]}}]}}');

doTest('ip.src != [1.2.3.4,2.3.4.5] && ip.src == ]1.2.3.4,2.3.4.5[', '{"bool":{"filter":[{"bool":{"must_not":[{"terms":{"source.ip":["1.2.3.4","2.3.4.5"]}}]}},{"term":{"source.ip":"1.2.3.4"}},{"term":{"source.ip":"2.3.4.5"}}]}}');
doTest('ip.src == [1.2.3.4,2.3.4.5] && ip.src != ]1.2.3.4,2.3.4.5[', '{"bool":{"filter":[{"bool":{"should":[{"terms":{"source.ip":["1.2.3.4","2.3.4.5"]}}]}},{"bool":{"must_not":{"bool":{"filter":[{"term":{"source.ip":"1.2.3.4"}},{"term":{"source.ip":"2.3.4.5"}}]}}}}]}}');

doTest('ip.src == 1.2.3.4/31', '{"term":{"source.ip":"1.2.3.4/31"}}');
doTest('ip.src != 1.2.3.4/31', '{"bool":{"must_not":{"term":{"source.ip":"1.2.3.4/31"}}}}');

doTest('ip.src == 1.2.3', '{"term":{"source.ip":"1.2.3.0/24"}}');
doTest('ip.src != 1.2.3', '{"bool":{"must_not":{"term":{"source.ip":"1.2.3.0/24"}}}}');

doTest('ip.src == 1.2.3/25', '{"term":{"source.ip":"1.2.3.0/25"}}');
doTest('ip.src != 1.2.3/25', '{"bool":{"must_not":{"term":{"source.ip":"1.2.3.0/25"}}}}');

doTest('ip.src == 1.2.3.', '{"term":{"source.ip":"1.2.3.0/24"}}');
doTest('ip.src != 1.2.3.', '{"bool":{"must_not":{"term":{"source.ip":"1.2.3.0/24"}}}}');

doTest('ip.src == 1.2.3./23', '{"term":{"source.ip":"1.2.3.0/23"}}');
doTest('ip.src != 1.2.3./23', '{"bool":{"must_not":{"term":{"source.ip":"1.2.3.0/23"}}}}');

doTest('ip.src == 1./23', '{"term":{"source.ip":"1.0.0.0/23"}}');
doTest('ip.src != 1./23', '{"bool":{"must_not":{"term":{"source.ip":"1.0.0.0/23"}}}}');

doTest('ip.src == 1./23:80', '{"bool":{"filter":[{"term":{"source.ip":"1.0.0.0/23"}},{"term":{"source.port":"80"}}]}}');
doTest('ip.src != 1./23:80', '{"bool":{"must_not":{"bool":{"filter":[{"term":{"source.ip":"1.0.0.0/23"}},{"term":{"source.port":"80"}}]}}}}');

doTest('ip.src == 1.2.3.4:80', '{"bool":{"filter":[{"term":{"source.ip":"1.2.3.4"}},{"term":{"source.port":"80"}}]}}');
doTest('ip.src != 1.2.3.4:80', '{"bool":{"must_not":{"bool":{"filter":[{"term":{"source.ip":"1.2.3.4"}},{"term":{"source.port":"80"}}]}}}}');

doTest('ip.src == :80', '{"term":{"source.port":"80"}}');
doTest('ip.src != :80', '{"bool":{"must_not":{"term":{"source.port":"80"}}}}');

doTest('ip.src == [1.2.3.4,2.3.4.5:80,:81,1.2.3:82]', '{"bool":{"should":[{"terms":{"source.ip":["1.2.3.4"]}},{"bool":{"filter":[{"term":{"source.ip":"2.3.4.5"}},{"term":{"source.port":"80"}}]}},{"terms":{"source.port":["81"]}},{"bool":{"filter":[{"term":{"source.ip":"1.2.3.0/24"}},{"term":{"source.port":"82"}}]}}]}}');
doTest('ip.src != [1.2.3.4,2.3.4.5:80,:81,1.2.3:82]', '{"bool":{"must_not":[{"terms":{"source.ip":["1.2.3.4"]}},{"bool":{"filter":[{"term":{"source.ip":"2.3.4.5"}},{"term":{"source.port":"80"}}]}},{"terms":{"source.port":["81"]}},{"bool":{"filter":[{"term":{"source.ip":"1.2.3.0/24"}},{"term":{"source.port":"82"}}]}}]}}');

doTest('ip.src == 1.2.3.4 || ip.src == 2.3.4.5:80 || ip.src == :81 || ip.src == 1.2.3:82', '{"bool":{"should":[{"term":{"source.ip":"1.2.3.4"}},{"bool":{"filter":[{"term":{"source.ip":"2.3.4.5"}},{"term":{"source.port":"80"}}]}},{"term":{"source.port":"81"}},{"bool":{"filter":[{"term":{"source.ip":"1.2.3.0/24"}},{"term":{"source.port":"82"}}]}}]}}');
doTest('ip.src == 1.2.3.4 && ip.src == 2.3.4.5:80 && ip.src == :81 && ip.src == 1.2.3:82', '{"bool":{"filter":[{"term":{"source.ip":"1.2.3.4"}},{"term":{"source.ip":"2.3.4.5"}},{"term":{"source.port":"80"}},{"term":{"source.port":"81"}},{"term":{"source.ip":"1.2.3.0/24"}},{"term":{"source.port":"82"}}]}}');
doTest('!(ip.src == 1.2.3.4 || ip.src == 2.3.4.5:80 || ip.src == :81 || ip.src == 1.2.3:82)', '{"bool":{"must_not":[{"term":{"source.ip":"1.2.3.4"}},{"bool":{"filter":[{"term":{"source.ip":"2.3.4.5"}},{"term":{"source.port":"80"}}]}},{"term":{"source.port":"81"}},{"bool":{"filter":[{"term":{"source.ip":"1.2.3.0/24"}},{"term":{"source.port":"82"}}]}}]}}');
doTest('!(ip.src == 1.2.3.4 && ip.src == 2.3.4.5:80 && ip.src == :81 && ip.src == 1.2.3:82)', '{"bool":{"must_not":{"bool":{"filter":[{"term":{"source.ip":"1.2.3.4"}},{"term":{"source.ip":"2.3.4.5"}},{"term":{"source.port":"80"}},{"term":{"source.port":"81"}},{"term":{"source.ip":"1.2.3.0/24"}},{"term":{"source.port":"82"}}]}}}}');

doTest('ip.src == $ipshortcut1', qq({"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}}));
doTest('ip.src != $ipshortcut1', qq({"bool":{"must_not":[{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}}]}}));

doTest('ip.src == [$ipshortcut1]', qq({"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}}));
doTest('ip.src != [$ipshortcut1]', qq({"bool":{"must_not":[{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}}]}}));

doTest('ip.src == [$ipshortcut1, $ipshortcut2]', qq({"bool":{"should":[{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut2"}}}]}}));
doTest('ip.src != [$ipshortcut1, $ipshortcut2]', qq({"bool":{"must_not":[{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut2"}}}]}}));

doTest('ip.src == $ipshortcut*', qq({"bool":{"should":[{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut2"}}}]}}));
doTest('ip.src != $ipshortcut*', qq({"bool":{"must_not":[{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut2"}}}]}}));

doTest('ip.src == [$ipshortcut*]', qq({"bool":{"should":[{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut2"}}}]}}));
doTest('ip.src != [$ipshortcut*]', qq({"bool":{"must_not":[{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut2"}}}]}}));

doTest('ip.src != [$ipshortcut?]', qq({"bool":{"must_not":[{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut2"}}}]}}));
doTest('ip.src == $ip*cut*', qq({"bool":{"should":[{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut2"}}}]}}));
doTest('ip.src == $ip*cut?', qq({"bool":{"should":[{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut2"}}}]}}));
doTest('ip.src == $*cut*', qq({"bool":{"should":[{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut2"}}}]}}));

doTest('ip.src == [1.2.3.4,$ipshortcut1]', qq({"bool":{"should":[{"term":{"source.ip":"1.2.3.4"}},{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}}]}}));
doTest('ip.src == [$ipshortcut1,1.2.3.4]', qq({"bool":{"should":[{"term":{"source.ip":"1.2.3.4"}},{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}}]}}));
doTest('ip.src == [1.2.3.4,$ipshortcut1,2.3.4.5:80]', qq({"bool":{"should":[{"terms":{"source.ip":["1.2.3.4"]}},{"bool":{"filter":[{"term":{"source.ip":"2.3.4.5"}},{"term":{"source.port":"80"}}]}},{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}}]}}));
doTest('ip.src == [$ipshortcut1,1.2.3.4,$ipshortcut2]', qq({"bool":{"should":[{"term":{"source.ip":"1.2.3.4"}},{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut2"}}}]}}));

doTest('ip.src != [1.2.3.4,$ipshortcut1]', qq({"bool":{"must_not":[{"term":{"source.ip":"1.2.3.4"}},{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}}]}}));
doTest('ip.src != [$ipshortcut1,1.2.3.4]', qq({"bool":{"must_not":[{"term":{"source.ip":"1.2.3.4"}},{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}}]}}));
doTest('ip.src != [1.2.3.4,$ipshortcut1,2.3.4.5:80]', qq({"bool":{"must_not":[{"terms":{"source.ip":["1.2.3.4"]}},{"bool":{"filter":[{"term":{"source.ip":"2.3.4.5"}},{"term":{"source.port":"80"}}]}},{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}}]}}));
doTest('ip.src != [$ipshortcut1,1.2.3.4,$ipshortcut2]', qq({"bool":{"must_not":[{"term":{"source.ip":"1.2.3.4"}},{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut2"}}}]}}));

doTest('ip.src == ]$ipshortcut1[', q(]$ipshortcut1[ - AND array not supported with shortcuts));

doTest('ip.src == 1::2', qq({"term":{"source.ip":"1::2"}}));
doTest('ip.src == 1::2.80', qq({"bool":{"filter":[{"term":{"source.ip":"1::2"}},{"term":{"source.port":"80"}}]}}));
doTest('ip.src == 1::2/8.80', qq({"bool":{"filter":[{"term":{"source.ip":"1::2/8"}},{"term":{"source.port":"80"}}]}}));

#### $internal: private address space while no saved internal ip shortcut can be seen
my $internal = '["10.0.0.0/8","172.16.0.0/12","192.168.0.0/16","100.64.0.0/10","169.254.0.0/16","fc00::/7","fe80::/10"]';
my $internalWritten = '[10.0.0.0/8,172.16.0.0/12,192.168.0.0/16,100.64.0.0/10,169.254.0.0/16,fc00::/7,fe80::/10]';
doTest('ip.src == $internal', qq({"bool":{"should":[{"terms":{"source.ip":$internal}}]}}));
doTest('ip.src != $internal', qq({"bool":{"must_not":[{"terms":{"source.ip":$internal}}]}}));
doTest('ip.src == [$internal,1.2.3.4]', qq({"bool":{"should":[{"term":{"source.ip":"1.2.3.4"}},{"terms":{"source.ip":$internal}}]}}));
doTest('ip.src == $intern*', qq({"bool":{"should":[{"terms":{"source.ip":$internal}}]}}));
doTest('ip.src == $internal && ip.dst != $internal', qq({"bool":{"filter":[{"bool":{"should":[{"terms":{"source.ip":$internal}}]}},{"bool":{"must_not":[{"terms":{"destination.ip":$internal}}]}}]}}));
doTest('port == $internal', 'shortcut must be of type number');
doTest('host.http == $internal', 'shortcut must be of type string');
doTest('host.http == $*in*', qq({"bool":{"should":[{"terms":{"http.host":{"index":"tests_lookups","path":"string","id":"$stringshort1"}}},{"terms":{"http.host":{"index":"tests_lookups","path":"string","id":"$stringshort2"}}}]}}));
# a wildcard adds the default internal only on an ip field
my $intport = viewerPostToken('/api/shortcut', '{"name":"intport","type":"number","value":"80"}', $token)->{shortcut}->{id};
doTest('port.src == $int*', qq({"terms":{"source.port":{"index":"tests_lookups","path":"number","id":"$intport"}}}));
viewerDeleteToken("/api/shortcut/$intport", $token);

# the sessions its ranges written out find, on a viewer and a multi viewer
my $outbound = 'ip.src == $internal && ip.dst != $internal';
sub sessionCount { my ($get, $expression) = @_; return $get->('/sessions.json?date=-1&length=1&expression=' . uri_escape($expression))->{recordsFiltered}; }
my $writtenCount = sessionCount(\&viewerGet, "ip.src == $internalWritten && ip.dst != $internalWritten");
ok($writtenCount > 0, 'test sessions go from an internal network out');
is(sessionCount(\&viewerGet, $outbound), $writtenCount, '$internal finds the sessions its ranges do');
is(sessionCount(\&multiGet, $outbound), sessionCount(\&multiGet, "ip.src == $internalWritten && ip.dst != $internalWritten"), '$internal finds the sessions its ranges do on a multi viewer');

# the primary viewer creates a saved one, once, which searches then look up
my $internalId = viewerGet('/regressionTests/createInternalShortcut')->{id};
ok($internalId, 'the viewer creates the internal shortcut');
ok(!viewerGet('/regressionTests/createInternalShortcut')->{id}, 'only once');
doTest('ip.src == $internal', qq({"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$internalId"}}}));
doTest('ip.src == $intern*', qq({"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$internalId"}}}));
is(sessionCount(\&viewerGet, $outbound), $writtenCount, 'the saved one starts as private address space');

# an admin sets it to the site's networks
my $saved = viewerPutToken("/api/shortcut/$internalId", '{"name":"internal","type":"ip","value":"10.0.0.0/8","roles":["arkimeUser"]}', $token);
ok($saved->{success}, 'an admin sets the internal shortcut');
is(sessionCount(\&viewerGet, $outbound), sessionCount(\&viewerGet, 'ip.src == 10.0.0.0/8 && ip.dst != 10.0.0.0/8'), '$internal is what the admin set');

# a saved internal of another type doesn't stop an ip search falling back
viewerDeleteToken("/api/shortcut/$internalId", $token);
my $stringInternal = viewerPostToken('/api/shortcut', '{"name":"internal","type":"string","value":"astring"}', $token)->{shortcut}->{id};
doTest('ip.src == $internal', qq({"bool":{"should":[{"terms":{"source.ip":$internal}}]}}));
doTest('host.http == $internal', qq({"terms":{"http.host":{"index":"tests_lookups","path":"string","id":"$stringInternal"}}}));
ok(!viewerGet('/regressionTests/createInternalShortcut')->{id}, "it isn't created when a shortcut has the name");
viewerDeleteToken("/api/shortcut/$stringInternal", $token);

doTest('ip.src == 1:2:3', qq({"term":{"source.ip":"1:2:3::/48"}}));
doTest('ip.src == 1:2:3.80', qq({"bool":{"filter":[{"term":{"source.ip":"1:2:3::/48"}},{"term":{"source.port":"80"}}]}}));

doTest('ip.src == [1.2.3.4,:80,2.3.4.5,:81]', qq({"bool":{"should":[{"terms":{"source.ip":["1.2.3.4","2.3.4.5"]}},{"terms":{"source.port":["80","81"]}}]}}));

doTest('ip.src == ::2', qq({"term":{"source.ip":"::2"}}));
doTest('ip.src == ::2.80', qq({"bool":{"filter":[{"term":{"source.ip":"::2"}},{"term":{"source.port":"80"}}]}}));
doTest('ip.src == ::2/8.80', qq({"bool":{"filter":[{"term":{"source.ip":"::2/8"}},{"term":{"source.port":"80"}}]}}));
doTest('ip.src == .80', qq({"term":{"source.port":"80"}}));

doTest('ip.src == ::', qq({"term":{"source.ip":"::"}}));
doTest('ip.src == ::.80', qq({"bool":{"filter":[{"term":{"source.ip":"::"}},{"term":{"source.port":"80"}}]}}));
doTest('ip.src == ::/8.80', qq({"bool":{"filter":[{"term":{"source.ip":"::/8"}},{"term":{"source.port":"80"}}]}}));

#### country
doTest('country == US', '{"bool":{"should":[{"term":{"arp.GEO":"US"}},{"term":{"dns.GEO":"US"}},{"term":{"dns.mailserverGEO":"US"}},{"term":{"dns.nameserverGEO":"US"}},{"term":{"destination.geo.country_iso_code":"US"}},{"term":{"email.GEO":"US"}},{"term":{"socks.GEO":"US"}},{"term":{"source.geo.country_iso_code":"US"}},{"term":{"http.xffGEO":"US"}},{"term":{"dhcp.requestGEO":"US"}},{"term":{"dhcp.serverGEO":"US"}},{"term":{"dhcp.yiaddrGEO":"US"}},{"term":{"nbns.GEO":"US"}},{"term":{"dstOuterGEO":"US"}},{"term":{"srcOuterGEO":"US"}},{"term":{"radius.endpointGEO":"US"}},{"term":{"radius.framedGEO":"US"}},{"term":{"radius.nasGEO":"US"}},{"term":{"sip.mediaGEO":"US"}},{"term":{"socks.boundGEO":"US"}},{"term":{"stun.mappedGEO":"US"}},{"term":{"stun.xorMappedGEO":"US"}},{"term":{"stun.xorPeerGEO":"US"}},{"term":{"stun.xorRelayedGEO":"US"}},{"term":{"test.GEO":"US"}}]}}');

#### rir
doTest('rir == US', '{"bool":{"should":[{"term":{"arp.RIR":"US"}},{"term":{"dhcp.requestRIR":"US"}},{"term":{"dhcp.serverRIR":"US"}},{"term":{"dhcp.yiaddrRIR":"US"}},{"term":{"nbns.RIR":"US"}},{"term":{"dstOuterRIR":"US"}},{"term":{"srcOuterRIR":"US"}},{"term":{"radius.endpointRIR":"US"}},{"term":{"radius.framedRIR":"US"}},{"term":{"radius.nasRIR":"US"}},{"term":{"dns.RIR":"US"}},{"term":{"dns.mailserverRIR":"US"}},{"term":{"dns.nameserverRIR":"US"}},{"term":{"dstRIR":"US"}},{"term":{"email.RIR":"US"}},{"term":{"socks.RIR":"US"}},{"term":{"srcRIR":"US"}},{"term":{"http.xffRIR":"US"}},{"term":{"sip.mediaRIR":"US"}},{"term":{"socks.boundRIR":"US"}},{"term":{"stun.mappedRIR":"US"}},{"term":{"stun.xorMappedRIR":"US"}},{"term":{"stun.xorPeerRIR":"US"}},{"term":{"stun.xorRelayedRIR":"US"}},{"term":{"test.RIR":"US"}}]}}');

#### IP.SRCDST (a session's two endpoints: ip.src or ip.dst, each with its own port)

doTest('ip.srcdst == 1.2.3.4', '{"bool":{"should":[{"term":{"destination.ip":"1.2.3.4"}},{"term":{"source.ip":"1.2.3.4"}}]}}');
doTest('ip.srcdst != 1.2.3.4', '{"bool":{"must_not":[{"term":{"destination.ip":"1.2.3.4"}},{"term":{"source.ip":"1.2.3.4"}}]}}');
doTest('ip.srcdst == 1.2.3.4:80', '{"bool":{"should":[{"bool":{"filter":[{"term":{"destination.ip":"1.2.3.4"}},{"term":{"destination.port":"80"}}]}},{"bool":{"filter":[{"term":{"source.ip":"1.2.3.4"}},{"term":{"source.port":"80"}}]}}]}}');
doTest('ip.srcdst == [1.2.3.4,2.3.4.5]', '{"bool":{"should":[{"terms":{"destination.ip":["1.2.3.4","2.3.4.5"]}},{"terms":{"source.ip":["1.2.3.4","2.3.4.5"]}}]}}');
doTest('ip.srcdst == 1.2.3/24', '{"bool":{"should":[{"term":{"destination.ip":"1.2.3.0/24"}},{"term":{"source.ip":"1.2.3.0/24"}}]}}');
doTest('ip.srcdst == :80', '{"bool":{"should":[{"term":{"destination.port":80}},{"term":{"source.port":80}}]}}');
doTest('ip.srcdst == $ipshortcut1', qq({"bool":{"should":[{"terms":{"destination.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"source.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}}]}}));
doTest('ip.srcdst == fred', 'fred.0.0.0/8 not a valid ip');
# a shortcut on any ip shorthand looks up each of its fields, never the shorthand's own name
doTest('ip.dns.all == $ipshortcut1', qq({"bool":{"should":[{"terms":{"dns.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dns.mailserverIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dns.nameserverIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}}]}}));

#### IP

doTest('ip == 1.2.3.4', '{"bool":{"should":[{"term":{"arp.ip":"1.2.3.4"}},{"term":{"cert.altIp":"1.2.3.4"}},{"term":{"dhcp.requestIp":"1.2.3.4"}},{"term":{"dhcp.serverIp":"1.2.3.4"}},{"term":{"dhcp.yiaddrIp":"1.2.3.4"}},{"term":{"dns.answers.ip":"1.2.3.4"}},{"term":{"dns.ip":"1.2.3.4"}},{"term":{"dns.mailserverIp":"1.2.3.4"}},{"term":{"dns.nameserverIp":"1.2.3.4"}},{"term":{"destination.ip":"1.2.3.4"}},{"term":{"email.ip":"1.2.3.4"}},{"term":{"socks.ip":"1.2.3.4"}},{"term":{"source.ip":"1.2.3.4"}},{"term":{"http.xffIp":"1.2.3.4"}},{"term":{"nbns.ip":"1.2.3.4"}},{"term":{"dstOuterIp":"1.2.3.4"}},{"term":{"srcOuterIp":"1.2.3.4"}},{"term":{"radius.endpointIp":"1.2.3.4"}},{"term":{"radius.framedIp":"1.2.3.4"}},{"term":{"radius.nasIp":"1.2.3.4"}},{"term":{"sip.mediaIp":"1.2.3.4"}},{"term":{"socks.boundIp":"1.2.3.4"}},{"term":{"stun.mappedIp":"1.2.3.4"}},{"term":{"stun.xorMappedIp":"1.2.3.4"}},{"term":{"stun.xorPeerIp":"1.2.3.4"}},{"term":{"stun.xorRelayedIp":"1.2.3.4"}},{"term":{"test.ip":"1.2.3.4"}}]}}');
doTest('ip != 1.2.3.4', '{"bool":{"must_not":[{"term":{"arp.ip":"1.2.3.4"}},{"term":{"cert.altIp":"1.2.3.4"}},{"term":{"dhcp.requestIp":"1.2.3.4"}},{"term":{"dhcp.serverIp":"1.2.3.4"}},{"term":{"dhcp.yiaddrIp":"1.2.3.4"}},{"term":{"dns.answers.ip":"1.2.3.4"}},{"term":{"dns.ip":"1.2.3.4"}},{"term":{"dns.mailserverIp":"1.2.3.4"}},{"term":{"dns.nameserverIp":"1.2.3.4"}},{"term":{"destination.ip":"1.2.3.4"}},{"term":{"email.ip":"1.2.3.4"}},{"term":{"socks.ip":"1.2.3.4"}},{"term":{"source.ip":"1.2.3.4"}},{"term":{"http.xffIp":"1.2.3.4"}},{"term":{"nbns.ip":"1.2.3.4"}},{"term":{"dstOuterIp":"1.2.3.4"}},{"term":{"srcOuterIp":"1.2.3.4"}},{"term":{"radius.endpointIp":"1.2.3.4"}},{"term":{"radius.framedIp":"1.2.3.4"}},{"term":{"radius.nasIp":"1.2.3.4"}},{"term":{"sip.mediaIp":"1.2.3.4"}},{"term":{"socks.boundIp":"1.2.3.4"}},{"term":{"stun.mappedIp":"1.2.3.4"}},{"term":{"stun.xorMappedIp":"1.2.3.4"}},{"term":{"stun.xorPeerIp":"1.2.3.4"}},{"term":{"stun.xorRelayedIp":"1.2.3.4"}},{"term":{"test.ip":"1.2.3.4"}}]}}');

doTest('ip == 1.2.3.4:80', '{"bool":{"should":[{"bool":{"filter":[{"term":{"destination.ip":"1.2.3.4"}},{"term":{"destination.port":"80"}}]}},{"bool":{"filter":[{"term":{"socks.ip":"1.2.3.4"}},{"term":{"socks.port":"80"}}]}},{"bool":{"filter":[{"term":{"source.ip":"1.2.3.4"}},{"term":{"source.port":"80"}}]}}]}}');
doTest('ip != 1.2.3.4:80', '{"bool":{"must_not":[{"bool":{"filter":[{"term":{"destination.ip":"1.2.3.4"}},{"term":{"destination.port":"80"}}]}},{"bool":{"filter":[{"term":{"socks.ip":"1.2.3.4"}},{"term":{"socks.port":"80"}}]}},{"bool":{"filter":[{"term":{"source.ip":"1.2.3.4"}},{"term":{"source.port":"80"}}]}}]}}');

doTest('ip == [1.2.3.4]', '{"bool":{"should":[{"term":{"arp.ip":"1.2.3.4"}},{"term":{"cert.altIp":"1.2.3.4"}},{"term":{"dhcp.requestIp":"1.2.3.4"}},{"term":{"dhcp.serverIp":"1.2.3.4"}},{"term":{"dhcp.yiaddrIp":"1.2.3.4"}},{"term":{"dns.answers.ip":"1.2.3.4"}},{"term":{"dns.ip":"1.2.3.4"}},{"term":{"dns.mailserverIp":"1.2.3.4"}},{"term":{"dns.nameserverIp":"1.2.3.4"}},{"term":{"destination.ip":"1.2.3.4"}},{"term":{"email.ip":"1.2.3.4"}},{"term":{"socks.ip":"1.2.3.4"}},{"term":{"source.ip":"1.2.3.4"}},{"term":{"http.xffIp":"1.2.3.4"}},{"term":{"nbns.ip":"1.2.3.4"}},{"term":{"dstOuterIp":"1.2.3.4"}},{"term":{"srcOuterIp":"1.2.3.4"}},{"term":{"radius.endpointIp":"1.2.3.4"}},{"term":{"radius.framedIp":"1.2.3.4"}},{"term":{"radius.nasIp":"1.2.3.4"}},{"term":{"sip.mediaIp":"1.2.3.4"}},{"term":{"socks.boundIp":"1.2.3.4"}},{"term":{"stun.mappedIp":"1.2.3.4"}},{"term":{"stun.xorMappedIp":"1.2.3.4"}},{"term":{"stun.xorPeerIp":"1.2.3.4"}},{"term":{"stun.xorRelayedIp":"1.2.3.4"}},{"term":{"test.ip":"1.2.3.4"}}]}}');
doTest('ip != [1.2.3.4]', '{"bool":{"must_not":[{"term":{"arp.ip":"1.2.3.4"}},{"term":{"cert.altIp":"1.2.3.4"}},{"term":{"dhcp.requestIp":"1.2.3.4"}},{"term":{"dhcp.serverIp":"1.2.3.4"}},{"term":{"dhcp.yiaddrIp":"1.2.3.4"}},{"term":{"dns.answers.ip":"1.2.3.4"}},{"term":{"dns.ip":"1.2.3.4"}},{"term":{"dns.mailserverIp":"1.2.3.4"}},{"term":{"dns.nameserverIp":"1.2.3.4"}},{"term":{"destination.ip":"1.2.3.4"}},{"term":{"email.ip":"1.2.3.4"}},{"term":{"socks.ip":"1.2.3.4"}},{"term":{"source.ip":"1.2.3.4"}},{"term":{"http.xffIp":"1.2.3.4"}},{"term":{"nbns.ip":"1.2.3.4"}},{"term":{"dstOuterIp":"1.2.3.4"}},{"term":{"srcOuterIp":"1.2.3.4"}},{"term":{"radius.endpointIp":"1.2.3.4"}},{"term":{"radius.framedIp":"1.2.3.4"}},{"term":{"radius.nasIp":"1.2.3.4"}},{"term":{"sip.mediaIp":"1.2.3.4"}},{"term":{"socks.boundIp":"1.2.3.4"}},{"term":{"stun.mappedIp":"1.2.3.4"}},{"term":{"stun.xorMappedIp":"1.2.3.4"}},{"term":{"stun.xorPeerIp":"1.2.3.4"}},{"term":{"stun.xorRelayedIp":"1.2.3.4"}},{"term":{"test.ip":"1.2.3.4"}}]}}');

doTest('ip == [1.2.3.4,2.3.4.5:80,:81,1.2.3:82]', '{"bool":{"should":[{"terms":{"arp.ip":["1.2.3.4"]}},{"terms":{"cert.altIp":["1.2.3.4"]}},{"terms":{"dhcp.requestIp":["1.2.3.4"]}},{"terms":{"dhcp.serverIp":["1.2.3.4"]}},{"terms":{"dhcp.yiaddrIp":["1.2.3.4"]}},{"terms":{"dns.answers.ip":["1.2.3.4"]}},{"terms":{"dns.ip":["1.2.3.4"]}},{"terms":{"dns.mailserverIp":["1.2.3.4"]}},{"terms":{"dns.nameserverIp":["1.2.3.4"]}},{"terms":{"destination.ip":["1.2.3.4"]}},{"terms":{"email.ip":["1.2.3.4"]}},{"terms":{"socks.ip":["1.2.3.4"]}},{"terms":{"source.ip":["1.2.3.4"]}},{"terms":{"http.xffIp":["1.2.3.4"]}},{"terms":{"nbns.ip":["1.2.3.4"]}},{"terms":{"dstOuterIp":["1.2.3.4"]}},{"terms":{"srcOuterIp":["1.2.3.4"]}},{"terms":{"radius.endpointIp":["1.2.3.4"]}},{"terms":{"radius.framedIp":["1.2.3.4"]}},{"terms":{"radius.nasIp":["1.2.3.4"]}},{"terms":{"sip.mediaIp":["1.2.3.4"]}},{"terms":{"socks.boundIp":["1.2.3.4"]}},{"terms":{"stun.mappedIp":["1.2.3.4"]}},{"terms":{"stun.xorMappedIp":["1.2.3.4"]}},{"terms":{"stun.xorPeerIp":["1.2.3.4"]}},{"terms":{"stun.xorRelayedIp":["1.2.3.4"]}},{"terms":{"test.ip":["1.2.3.4"]}},{"bool":{"filter":[{"term":{"destination.ip":"2.3.4.5"}},{"term":{"destination.port":"80"}}]}},{"bool":{"filter":[{"term":{"socks.ip":"2.3.4.5"}},{"term":{"socks.port":"80"}}]}},{"bool":{"filter":[{"term":{"source.ip":"2.3.4.5"}},{"term":{"source.port":"80"}}]}},{"terms":{"destination.port":["81"]}},{"terms":{"socks.port":["81"]}},{"terms":{"source.port":["81"]}},{"bool":{"filter":[{"term":{"destination.ip":"1.2.3.0/24"}},{"term":{"destination.port":"82"}}]}},{"bool":{"filter":[{"term":{"socks.ip":"1.2.3.0/24"}},{"term":{"socks.port":"82"}}]}},{"bool":{"filter":[{"term":{"source.ip":"1.2.3.0/24"}},{"term":{"source.port":"82"}}]}}]}}');
doTest('ip != [1.2.3.4,2.3.4.5:80,:81,1.2.3:82]', '{"bool":{"must_not":[{"terms":{"arp.ip":["1.2.3.4"]}},{"terms":{"cert.altIp":["1.2.3.4"]}},{"terms":{"dhcp.requestIp":["1.2.3.4"]}},{"terms":{"dhcp.serverIp":["1.2.3.4"]}},{"terms":{"dhcp.yiaddrIp":["1.2.3.4"]}},{"terms":{"dns.answers.ip":["1.2.3.4"]}},{"terms":{"dns.ip":["1.2.3.4"]}},{"terms":{"dns.mailserverIp":["1.2.3.4"]}},{"terms":{"dns.nameserverIp":["1.2.3.4"]}},{"terms":{"destination.ip":["1.2.3.4"]}},{"terms":{"email.ip":["1.2.3.4"]}},{"terms":{"socks.ip":["1.2.3.4"]}},{"terms":{"source.ip":["1.2.3.4"]}},{"terms":{"http.xffIp":["1.2.3.4"]}},{"terms":{"nbns.ip":["1.2.3.4"]}},{"terms":{"dstOuterIp":["1.2.3.4"]}},{"terms":{"srcOuterIp":["1.2.3.4"]}},{"terms":{"radius.endpointIp":["1.2.3.4"]}},{"terms":{"radius.framedIp":["1.2.3.4"]}},{"terms":{"radius.nasIp":["1.2.3.4"]}},{"terms":{"sip.mediaIp":["1.2.3.4"]}},{"terms":{"socks.boundIp":["1.2.3.4"]}},{"terms":{"stun.mappedIp":["1.2.3.4"]}},{"terms":{"stun.xorMappedIp":["1.2.3.4"]}},{"terms":{"stun.xorPeerIp":["1.2.3.4"]}},{"terms":{"stun.xorRelayedIp":["1.2.3.4"]}},{"terms":{"test.ip":["1.2.3.4"]}},{"bool":{"filter":[{"term":{"destination.ip":"2.3.4.5"}},{"term":{"destination.port":"80"}}]}},{"bool":{"filter":[{"term":{"socks.ip":"2.3.4.5"}},{"term":{"socks.port":"80"}}]}},{"bool":{"filter":[{"term":{"source.ip":"2.3.4.5"}},{"term":{"source.port":"80"}}]}},{"terms":{"destination.port":["81"]}},{"terms":{"socks.port":["81"]}},{"terms":{"source.port":["81"]}},{"bool":{"filter":[{"term":{"destination.ip":"1.2.3.0/24"}},{"term":{"destination.port":"82"}}]}},{"bool":{"filter":[{"term":{"socks.ip":"1.2.3.0/24"}},{"term":{"socks.port":"82"}}]}},{"bool":{"filter":[{"term":{"source.ip":"1.2.3.0/24"}},{"term":{"source.port":"82"}}]}}]}}');

doTest('ip == $ipshortcut1', qq({"bool":{"should":[{"terms":{"arp.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"cert.altIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dhcp.requestIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dhcp.serverIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dhcp.yiaddrIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dns.answers.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dns.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dns.mailserverIp":{"id":"$ipshortcut1","path":"ip","index":"tests_lookups"}}},{"terms":{"dns.nameserverIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"destination.ip":{"path":"ip","id":"$ipshortcut1","index":"tests_lookups"}}},{"terms":{"email.ip":{"id":"$ipshortcut1","path":"ip","index":"tests_lookups"}}},{"terms":{"socks.ip":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"source.ip":{"id":"$ipshortcut1","path":"ip","index":"tests_lookups"}}},{"terms":{"http.xffIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"nbns.ip":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"dstOuterIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"srcOuterIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"radius.endpointIp":{"id":"$ipshortcut1","path":"ip","index":"tests_lookups"}}},{"terms":{"radius.framedIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"radius.nasIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"sip.mediaIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"socks.boundIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"stun.mappedIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"stun.xorMappedIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"stun.xorPeerIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"stun.xorRelayedIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"test.ip":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}}]}}));
doTest('ip != $ipshortcut1', qq({"bool":{"must_not":[{"terms":{"arp.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"cert.altIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dhcp.requestIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dhcp.serverIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dhcp.yiaddrIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dns.answers.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dns.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dns.mailserverIp":{"id":"$ipshortcut1","path":"ip","index":"tests_lookups"}}},{"terms":{"dns.nameserverIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"destination.ip":{"path":"ip","id":"$ipshortcut1","index":"tests_lookups"}}},{"terms":{"email.ip":{"id":"$ipshortcut1","path":"ip","index":"tests_lookups"}}},{"terms":{"socks.ip":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"source.ip":{"id":"$ipshortcut1","path":"ip","index":"tests_lookups"}}},{"terms":{"http.xffIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"nbns.ip":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"dstOuterIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"srcOuterIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"radius.endpointIp":{"id":"$ipshortcut1","path":"ip","index":"tests_lookups"}}},{"terms":{"radius.framedIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"radius.nasIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"sip.mediaIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"socks.boundIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"stun.mappedIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"stun.xorMappedIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"stun.xorPeerIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"stun.xorRelayedIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"test.ip":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}}]}}));

doTest('ip == [$ipshortcut1]', qq({"bool":{"should":[{"terms":{"arp.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"cert.altIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dhcp.requestIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dhcp.serverIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dhcp.yiaddrIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dns.answers.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dns.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dns.mailserverIp":{"id":"$ipshortcut1","path":"ip","index":"tests_lookups"}}},{"terms":{"dns.nameserverIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"destination.ip":{"path":"ip","id":"$ipshortcut1","index":"tests_lookups"}}},{"terms":{"email.ip":{"id":"$ipshortcut1","path":"ip","index":"tests_lookups"}}},{"terms":{"socks.ip":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"source.ip":{"id":"$ipshortcut1","path":"ip","index":"tests_lookups"}}},{"terms":{"http.xffIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"nbns.ip":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"dstOuterIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"srcOuterIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"radius.endpointIp":{"id":"$ipshortcut1","path":"ip","index":"tests_lookups"}}},{"terms":{"radius.framedIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"radius.nasIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"sip.mediaIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"socks.boundIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"stun.mappedIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"stun.xorMappedIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"stun.xorPeerIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"stun.xorRelayedIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"test.ip":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}}]}}));
doTest('ip != [$ipshortcut1]', qq({"bool":{"must_not":[{"terms":{"arp.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"cert.altIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dhcp.requestIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dhcp.serverIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dhcp.yiaddrIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dns.answers.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dns.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dns.mailserverIp":{"id":"$ipshortcut1","path":"ip","index":"tests_lookups"}}},{"terms":{"dns.nameserverIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"destination.ip":{"path":"ip","id":"$ipshortcut1","index":"tests_lookups"}}},{"terms":{"email.ip":{"id":"$ipshortcut1","path":"ip","index":"tests_lookups"}}},{"terms":{"socks.ip":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"source.ip":{"id":"$ipshortcut1","path":"ip","index":"tests_lookups"}}},{"terms":{"http.xffIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"nbns.ip":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"dstOuterIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"srcOuterIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"radius.endpointIp":{"id":"$ipshortcut1","path":"ip","index":"tests_lookups"}}},{"terms":{"radius.framedIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"radius.nasIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"sip.mediaIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"socks.boundIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"stun.mappedIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"stun.xorMappedIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"stun.xorPeerIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"stun.xorRelayedIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"test.ip":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}}]}}));

doTest('ip == [$ipshortcut1,$ipshortcut2]', qq({"bool":{"should":[{"terms":{"arp.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"cert.altIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dhcp.requestIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dhcp.serverIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dhcp.yiaddrIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dns.answers.ip":{"path":"ip","id":"$ipshortcut1","index":"tests_lookups"}}},{"terms":{"dns.ip":{"path":"ip","id":"$ipshortcut1","index":"tests_lookups"}}},{"terms":{"dns.mailserverIp":{"path":"ip","id":"$ipshortcut1","index":"tests_lookups"}}},{"terms":{"dns.nameserverIp":{"path":"ip","id":"$ipshortcut1","index":"tests_lookups"}}},{"terms":{"destination.ip":{"path":"ip","index":"tests_lookups","id":"$ipshortcut1"}}},{"terms":{"email.ip":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"socks.ip":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"source.ip":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"http.xffIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"nbns.ip":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"dstOuterIp":{"id":"$ipshortcut1","index":"tests_lookups","path":"ip"}}},{"terms":{"srcOuterIp":{"path":"ip","id":"$ipshortcut1","index":"tests_lookups"}}},{"terms":{"radius.endpointIp":{"path":"ip","index":"tests_lookups","id":"$ipshortcut1"}}},{"terms":{"radius.framedIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"radius.nasIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"sip.mediaIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"socks.boundIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"stun.mappedIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"stun.xorMappedIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"stun.xorPeerIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"stun.xorRelayedIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"test.ip":{"path":"ip","index":"tests_lookups","id":"$ipshortcut1"}}},{"terms":{"arp.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut2"}}},{"terms":{"cert.altIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut2"}}},{"terms":{"dhcp.requestIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut2"}}},{"terms":{"dhcp.serverIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut2"}}},{"terms":{"dhcp.yiaddrIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut2"}}},{"terms":{"dns.answers.ip":{"path":"ip","id":"$ipshortcut2","index":"tests_lookups"}}},{"terms":{"dns.ip":{"index":"tests_lookups","id":"$ipshortcut2","path":"ip"}}},{"terms":{"dns.mailserverIp":{"index":"tests_lookups","id":"$ipshortcut2","path":"ip"}}},{"terms":{"dns.nameserverIp":{"path":"ip","id":"$ipshortcut2","index":"tests_lookups"}}},{"terms":{"destination.ip":{"path":"ip","index":"tests_lookups","id":"$ipshortcut2"}}},{"terms":{"email.ip":{"path":"ip","id":"$ipshortcut2","index":"tests_lookups"}}},{"terms":{"socks.ip":{"id":"$ipshortcut2","index":"tests_lookups","path":"ip"}}},{"terms":{"source.ip":{"index":"tests_lookups","id":"$ipshortcut2","path":"ip"}}},{"terms":{"http.xffIp":{"path":"ip","id":"$ipshortcut2","index":"tests_lookups"}}},{"terms":{"nbns.ip":{"index":"tests_lookups","id":"$ipshortcut2","path":"ip"}}},{"terms":{"dstOuterIp":{"index":"tests_lookups","id":"$ipshortcut2","path":"ip"}}},{"terms":{"srcOuterIp":{"index":"tests_lookups","id":"$ipshortcut2","path":"ip"}}},{"terms":{"radius.endpointIp":{"path":"ip","id":"$ipshortcut2","index":"tests_lookups"}}},{"terms":{"radius.framedIp":{"id":"$ipshortcut2","index":"tests_lookups","path":"ip"}}},{"terms":{"radius.nasIp":{"id":"$ipshortcut2","index":"tests_lookups","path":"ip"}}},{"terms":{"sip.mediaIp":{"id":"$ipshortcut2","index":"tests_lookups","path":"ip"}}},{"terms":{"socks.boundIp":{"id":"$ipshortcut2","index":"tests_lookups","path":"ip"}}},{"terms":{"stun.mappedIp":{"index":"tests_lookups","id":"$ipshortcut2","path":"ip"}}},{"terms":{"stun.xorMappedIp":{"index":"tests_lookups","id":"$ipshortcut2","path":"ip"}}},{"terms":{"stun.xorPeerIp":{"index":"tests_lookups","id":"$ipshortcut2","path":"ip"}}},{"terms":{"stun.xorRelayedIp":{"index":"tests_lookups","id":"$ipshortcut2","path":"ip"}}},{"terms":{"test.ip":{"index":"tests_lookups","id":"$ipshortcut2","path":"ip"}}}]}}));
doTest('ip != [$ipshortcut1,$ipshortcut2]', qq({"bool":{"must_not":[{"terms":{"arp.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"cert.altIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dhcp.requestIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dhcp.serverIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dhcp.yiaddrIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut1"}}},{"terms":{"dns.answers.ip":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"dns.ip":{"path":"ip","index":"tests_lookups","id":"$ipshortcut1"}}},{"terms":{"dns.mailserverIp":{"path":"ip","index":"tests_lookups","id":"$ipshortcut1"}}},{"terms":{"dns.nameserverIp":{"id":"$ipshortcut1","index":"tests_lookups","path":"ip"}}},{"terms":{"destination.ip":{"id":"$ipshortcut1","index":"tests_lookups","path":"ip"}}},{"terms":{"email.ip":{"path":"ip","id":"$ipshortcut1","index":"tests_lookups"}}},{"terms":{"socks.ip":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"source.ip":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"http.xffIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"nbns.ip":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"dstOuterIp":{"path":"ip","index":"tests_lookups","id":"$ipshortcut1"}}},{"terms":{"srcOuterIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"radius.endpointIp":{"path":"ip","id":"$ipshortcut1","index":"tests_lookups"}}},{"terms":{"radius.framedIp":{"id":"$ipshortcut1","index":"tests_lookups","path":"ip"}}},{"terms":{"radius.nasIp":{"id":"$ipshortcut1","index":"tests_lookups","path":"ip"}}},{"terms":{"sip.mediaIp":{"id":"$ipshortcut1","index":"tests_lookups","path":"ip"}}},{"terms":{"socks.boundIp":{"id":"$ipshortcut1","index":"tests_lookups","path":"ip"}}},{"terms":{"stun.mappedIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"stun.xorMappedIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"stun.xorPeerIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"stun.xorRelayedIp":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"test.ip":{"index":"tests_lookups","id":"$ipshortcut1","path":"ip"}}},{"terms":{"arp.ip":{"index":"tests_lookups","path":"ip","id":"$ipshortcut2"}}},{"terms":{"cert.altIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut2"}}},{"terms":{"dhcp.requestIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut2"}}},{"terms":{"dhcp.serverIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut2"}}},{"terms":{"dhcp.yiaddrIp":{"index":"tests_lookups","path":"ip","id":"$ipshortcut2"}}},{"terms":{"dns.answers.ip":{"id":"$ipshortcut2","index":"tests_lookups","path":"ip"}}},{"terms":{"dns.ip":{"path":"ip","id":"$ipshortcut2","index":"tests_lookups"}}},{"terms":{"dns.mailserverIp":{"path":"ip","index":"tests_lookups","id":"$ipshortcut2"}}},{"terms":{"dns.nameserverIp":{"id":"$ipshortcut2","index":"tests_lookups","path":"ip"}}},{"terms":{"destination.ip":{"path":"ip","index":"tests_lookups","id":"$ipshortcut2"}}},{"terms":{"email.ip":{"index":"tests_lookups","id":"$ipshortcut2","path":"ip"}}},{"terms":{"socks.ip":{"id":"$ipshortcut2","index":"tests_lookups","path":"ip"}}},{"terms":{"source.ip":{"id":"$ipshortcut2","index":"tests_lookups","path":"ip"}}},{"terms":{"http.xffIp":{"index":"tests_lookups","id":"$ipshortcut2","path":"ip"}}},{"terms":{"nbns.ip":{"index":"tests_lookups","id":"$ipshortcut2","path":"ip"}}},{"terms":{"dstOuterIp":{"id":"$ipshortcut2","index":"tests_lookups","path":"ip"}}},{"terms":{"srcOuterIp":{"id":"$ipshortcut2","index":"tests_lookups","path":"ip"}}},{"terms":{"radius.endpointIp":{"index":"tests_lookups","id":"$ipshortcut2","path":"ip"}}},{"terms":{"radius.framedIp":{"index":"tests_lookups","id":"$ipshortcut2","path":"ip"}}},{"terms":{"radius.nasIp":{"index":"tests_lookups","id":"$ipshortcut2","path":"ip"}}},{"terms":{"sip.mediaIp":{"index":"tests_lookups","id":"$ipshortcut2","path":"ip"}}},{"terms":{"socks.boundIp":{"index":"tests_lookups","id":"$ipshortcut2","path":"ip"}}},{"terms":{"stun.mappedIp":{"index":"tests_lookups","id":"$ipshortcut2","path":"ip"}}},{"terms":{"stun.xorMappedIp":{"index":"tests_lookups","id":"$ipshortcut2","path":"ip"}}},{"terms":{"stun.xorPeerIp":{"index":"tests_lookups","id":"$ipshortcut2","path":"ip"}}},{"terms":{"stun.xorRelayedIp":{"index":"tests_lookups","id":"$ipshortcut2","path":"ip"}}},{"terms":{"test.ip":{"path":"ip","id":"$ipshortcut2","index":"tests_lookups"}}}]}}));

#### host.http

doTest('host.http == fred', '{"term":{"http.host":"fred"}}');
doTest('host.http != fred', '{"bool":{"must_not":{"term":{"http.host":"fred"}}}}');
doTest('host.http == fred*', '{"wildcard":{"http.host":"fred*"}}');
doTest('host.http != fred*', '{"bool":{"must_not":{"wildcard":{"http.host":"fred*"}}}}');
doTest('host.http == /fred/', '{"regexp":{"http.host":"fred"}}');
doTest('host.http != /fred/', '{"bool":{"must_not":{"regexp":{"http.host":"fred"}}}}');

doTest('host.http == [/barney/,fred,fred*]', '{"bool":{"should":[{"regexp":{"http.host":"barney"}},{"terms":{"http.host":["fred"]}},{"wildcard":{"http.host":"fred*"}}]}}');
doTest('host.http == [/barney/,http://fred,fred*]', '{"bool":{"should":[{"regexp":{"http.host":"barney"}},{"terms":{"http.host":["fred"]}},{"wildcard":{"http.host":"fred*"}}]}}');
doTest('host.http == [/barney/,fred/foobar,fred*]', '{"bool":{"should":[{"regexp":{"http.host":"barney"}},{"terms":{"http.host":["fred"]}},{"wildcard":{"http.host":"fred*"}}]}}');

doTest('host.http != [/barney/,fred,fred*]', '{"bool":{"must_not":[{"regexp":{"http.host":"barney"}},{"terms":{"http.host":["fred"]}},{"wildcard":{"http.host":"fred*"}}]}}');
doTest('host.http != [/barney/,http://fred,fred*]', '{"bool":{"must_not":[{"regexp":{"http.host":"barney"}},{"terms":{"http.host":["fred"]}},{"wildcard":{"http.host":"fred*"}}]}}');
doTest('host.http != [/barney/,fred/foobar,fred*]', '{"bool":{"must_not":[{"regexp":{"http.host":"barney"}},{"terms":{"http.host":["fred"]}},{"wildcard":{"http.host":"fred*"}}]}}');

doTest('host.http == ]/barney/,fred,fred*[', '{"bool":{"filter":[{"regexp":{"http.host":"barney"}},{"term":{"http.host":"fred"}},{"wildcard":{"http.host":"fred*"}}]}}');
doTest('host.http == ]/barney/,http://fred,fred*[', '{"bool":{"filter":[{"regexp":{"http.host":"barney"}},{"term":{"http.host":"fred"}},{"wildcard":{"http.host":"fred*"}}]}}');
doTest('host.http == ]/barney/,fred/foobar,fred*[', '{"bool":{"filter":[{"regexp":{"http.host":"barney"}},{"term":{"http.host":"fred"}},{"wildcard":{"http.host":"fred*"}}]}}');

doTest('host.http != ]/barney/,fred,fred*[', '{"bool":{"must_not":{"bool":{"filter":[{"regexp":{"http.host":"barney"}},{"term":{"http.host":"fred"}},{"wildcard":{"http.host":"fred*"}}]}}}}');
doTest('host.http != ]/barney/,http://fred,fred*[', '{"bool":{"must_not":{"bool":{"filter":[{"regexp":{"http.host":"barney"}},{"term":{"http.host":"fred"}},{"wildcard":{"http.host":"fred*"}}]}}}}');
doTest('host.http != ]/barney/,fred/foobar,fred*[', '{"bool":{"must_not":{"bool":{"filter":[{"regexp":{"http.host":"barney"}},{"term":{"http.host":"fred"}},{"wildcard":{"http.host":"fred*"}}]}}}}');

doTest('host.http == $stringshort1', qq({"terms":{"http.host":{"index":"tests_lookups","path":"string","id":"$stringshort1"}}}));
doTest('host.http == $stringshort*', qq({"bool":{"should":[{"terms":{"http.host":{"id":"$stringshort1","path":"string","index":"tests_lookups"}}},{"terms":{"http.host":{"id":"$stringshort2","path":"string","index":"tests_lookups"}}}]}}));
doTest('host.http == [$stringshort*, "barney"]', qq({"bool":{"should":[{"terms":{"http.host":["barney"]}},{"terms":{"http.host":{"index":"tests_lookups","id":"$stringshort1","path":"string"}}},{"terms":{"http.host":{"path":"string","id":"$stringshort2","index":"tests_lookups"}}}]}}));

# != with a mixed value+shortcut list collapses to a single must_not of positives
doTest('host.http != [foo.example,$stringshort1]', qq({"bool":{"must_not":[{"terms":{"http.host":["foo.example"]}},{"terms":{"http.host":{"index":"tests_lookups","id":"$stringshort1","path":"string"}}}]}}));

#### host.http.cnt
doTest('host.http.cnt == 1', '{"term":{"http.hostCnt":1}}');
doTest('host.http.cnt != 1', '{"bool":{"must_not":{"term":{"http.hostCnt":1}}}}');
doTest('host.http.cnt == [1]', '{"terms":{"http.hostCnt":[1]}}');
doTest('host.http.cnt != [1]', '{"bool":{"must_not":{"terms":{"http.hostCnt":[1]}}}}');
doTest('host.http.cnt == [1,2,3]', '{"terms":{"http.hostCnt":[1,2,3]}}');
doTest('host.http.cnt != [1,2,3]', '{"bool":{"must_not":{"terms":{"http.hostCnt":[1,2,3]}}}}');
doTest('host.http.cnt == ]1,2,3[', '{"bool":{"filter":[{"term":{"http.hostCnt":1}},{"term":{"http.hostCnt":2}},{"term":{"http.hostCnt":3}}]}}');
doTest('host.http.cnt != ]1,2,3[', '{"bool":{"must_not":{"bool":{"filter":[{"term":{"http.hostCnt":1}},{"term":{"http.hostCnt":2}},{"term":{"http.hostCnt":3}}]}}}}');
doTest('host.http.cnt == 1-5', '{"range":{"http.hostCnt":{"gte":1,"lte":5}}}');
doTest('host.http.cnt != -1-5', '{"bool":{"must_not":{"range":{"http.hostCnt":{"gte":-1,"lte":5}}}}}');
doTest('host.http.cnt != -10--5', '{"bool":{"must_not":{"range":{"http.hostCnt":{"gte":-10,"lte":-5}}}}}');

doTest('host.http.cnt > 1', '{"range":{"http.hostCnt":{"gt":1}}}');
doTest('host.http.cnt >= 1', '{"range":{"http.hostCnt":{"gte":1}}}');
doTest('host.http.cnt <= 1', '{"range":{"http.hostCnt":{"lte":1}}}');
doTest('host.http.cnt < 1', '{"range":{"http.hostCnt":{"lt":1}}}');
doTest('host.http.cnt > -1', '{"range":{"http.hostCnt":{"gt":-1}}}');
doTest('host.http.cnt >= -1', '{"range":{"http.hostCnt":{"gte":-1}}}');
doTest('host.http.cnt <= -1', '{"range":{"http.hostCnt":{"lte":-1}}}');
doTest('host.http.cnt < -1', '{"range":{"http.hostCnt":{"lt":-1}}}');

#### host
doTest('host == thestring', '{"bool":{"should":[{"term":{"dhcp.host":"thestring"}},{"term":{"dns.queryHost":"thestring"}},{"term":{"dns.host":"thestring"}},{"term":{"dns.mailserverHost":"thestring"}},{"term":{"dns.nameserverHost":"thestring"}},{"term":{"email.host":"thestring"}},{"term":{"http.host":"thestring"}},{"term":{"quic.host":"thestring"}},{"term":{"smb.host":"thestring"}},{"term":{"socks.host":"thestring"}},{"term":{"nbns.host":"thestring"}},{"term":{"ntlm.host":"thestring"}},{"term":{"oracle.host":"thestring"}}]}}');
doTest('host == $stringshort1', qq({"bool":{"should":[{"terms":{"dhcp.host":{"index":"tests_lookups","path":"string","id":"$stringshort1"}}},{"terms":{"dns.queryHost":{"id":"$stringshort1","index":"tests_lookups","path":"string"}}},{"terms":{"dns.host":{"id":"$stringshort1","index":"tests_lookups","path":"string"}}},{"terms":{"dnshostall":{"path":"string","index":"tests_lookups","id":"$stringshort1"}}},{"terms":{"dns.mailserverHost":{"index":"tests_lookups","path":"string","id":"$stringshort1"}}},{"terms":{"dns.nameserverHost":{"id":"$stringshort1","path":"string","index":"tests_lookups"}}},{"terms":{"email.host":{"path":"string","index":"tests_lookups","id":"$stringshort1"}}},{"terms":{"http.host":{"id":"$stringshort1","path":"string","index":"tests_lookups"}}},{"terms":{"quic.host":{"id":"$stringshort1","path":"string","index":"tests_lookups"}}},{"terms":{"smb.host":{"id":"$stringshort1","path":"string","index":"tests_lookups"}}},{"terms":{"socks.host":{"id":"$stringshort1","path":"string","index":"tests_lookups"}}},{"terms":{"nbns.host":{"index":"tests_lookups","path":"string","id":"$stringshort1"}}},{"terms":{"ntlm.host":{"index":"tests_lookups","path":"string","id":"$stringshort1"}}},{"terms":{"oracle.host":{"index":"tests_lookups","path":"string","id":"$stringshort1"}}}]}}));

#### wise.float
doTest('wise.float == 1', '{"term":{"wise.float":1}}');
doTest('wise.float == 0.1', '{"term":{"wise.float":0.1}}');
doTest('wise.float == 10.1', '{"term":{"wise.float":10.1}}');
doTest('wise.float == 10.1234', '{"term":{"wise.float":10.1234}}');

doTest('wise.float == -1', '{"term":{"wise.float":-1}}');
doTest('wise.float == -0.1', '{"term":{"wise.float":-0.1}}');
doTest('wise.float == -10.1', '{"term":{"wise.float":-10.1}}');
doTest('wise.float == -10.1234', '{"term":{"wise.float":-10.1234}}');

doTest('wise.float == 1.2', '{"term":{"wise.float":1.2}}');
doTest('wise.float != 1.2', '{"bool":{"must_not":{"term":{"wise.float":1.2}}}}');
doTest('wise.float == [1.2]', '{"terms":{"wise.float":[1.2]}}');
doTest('wise.float != [1.2]', '{"bool":{"must_not":{"terms":{"wise.float":[1.2]}}}}');
doTest('wise.float == [-1,-0.2,3.2]', '{"terms":{"wise.float":[-1,-0.2,3.2]}}');
doTest('wise.float != [-1,-0.2,3.2]', '{"bool":{"must_not":{"terms":{"wise.float":[-1,-0.2,3.2]}}}}');
doTest('wise.float == ]-1,-0.2,3.2[', '{"bool":{"filter":[{"term":{"wise.float":-1}},{"term":{"wise.float":-0.2}},{"term":{"wise.float":3.2}}]}}');
doTest('wise.float != ]-1,-0.2,3.2[', '{"bool":{"must_not":{"bool":{"filter":[{"term":{"wise.float":-1}},{"term":{"wise.float":-0.2}},{"term":{"wise.float":3.2}}]}}}}');

doTest('wise.float == 1.2-5.2', '{"range":{"wise.float":{"gte":1.2,"lte":5.2}}}');
doTest('wise.float != -1-5.2', '{"bool":{"must_not":{"range":{"wise.float":{"gte":-1,"lte":5.2}}}}}');
doTest('wise.float != -1-5', '{"bool":{"must_not":{"range":{"wise.float":{"gte":-1,"lte":5}}}}}');
doTest('wise.float != -1.2-5', '{"bool":{"must_not":{"range":{"wise.float":{"gte":-1.2,"lte":5}}}}}');
doTest('wise.float != -1.2-5.2', '{"bool":{"must_not":{"range":{"wise.float":{"gte":-1.2,"lte":5.2}}}}}');
doTest('wise.float != -10.2--5.2', '{"bool":{"must_not":{"range":{"wise.float":{"gte":-10.2,"lte":-5.2}}}}}');
doTest('wise.float == 1-5x', '1-5x is not a float');
doTest('host.http.cnt == 1-5x', '1-5x is not a number');

# Long digit runs used to be cubic/quadratic in the range regexes
my $digits = ('0' x 10000) . 'x';
my $start = time();
doTest("wise.float == \"$digits\"", "$digits is not a float");
doTest("host.http.cnt == \"$digits\"", "$digits is not a number");
cmp_ok(time() - $start, '<', 5, 'long digit range values parse quickly');

doTest('wise.float > 1', '{"range":{"wise.float":{"gt":1}}}');
doTest('wise.float >= 1', '{"range":{"wise.float":{"gte":1}}}');
doTest('wise.float <= 1', '{"range":{"wise.float":{"lte":1}}}');
doTest('wise.float < 1', '{"range":{"wise.float":{"lt":1}}}');
doTest('wise.float > -1', '{"range":{"wise.float":{"gt":-1}}}');
doTest('wise.float >= -1', '{"range":{"wise.float":{"gte":-1}}}');
doTest('wise.float <= -1', '{"range":{"wise.float":{"lte":-1}}}');
doTest('wise.float < -1', '{"range":{"wise.float":{"lt":-1}}}');

doTest('wise.float > 1.2', '{"range":{"wise.float":{"gt":1.2}}}');
doTest('wise.float >= 1.2', '{"range":{"wise.float":{"gte":1.2}}}');
doTest('wise.float <= 1.2', '{"range":{"wise.float":{"lte":1.2}}}');
doTest('wise.float < 1.2', '{"range":{"wise.float":{"lt":1.2}}}');
doTest('wise.float > -1.2', '{"range":{"wise.float":{"gt":-1.2}}}');
doTest('wise.float >= -1.2', '{"range":{"wise.float":{"gte":-1.2}}}');
doTest('wise.float <= -1.2', '{"range":{"wise.float":{"lte":-1.2}}}');
doTest('wise.float < -1.2', '{"range":{"wise.float":{"lt":-1.2}}}');

### stoptime
doTest('stoptime=="2014/02/26 10:27:57"', '{"range":{"lastPacket":{"lte":"2014-02-26T10:27:57-05:00","gte":"2014-02-26T10:27:57-05:00"}}}');
doTest('stoptime!="2014/02/26 10:27:57"', '{"bool":{"must_not":{"range":{"lastPacket":{"lte":"2014-02-26T10:27:57-05:00","gte":"2014-02-26T10:27:57-05:00"}}}}}');

doTest('stoptime>"2014/02/26 10:27:57"', '{"range":{"lastPacket":{"gt":"2014-02-26T10:27:57-05:00"}}}');
doTest('stoptime<"2014/02/26 10:27:57"', '{"range":{"lastPacket":{"lt":"2014-02-26T10:27:57-05:00"}}}');

doTest('stoptime==["2014/02/26 10:27:57", "2014-06-10T10:10:10-05:00"]', '{"bool":{"should":[{"range":{"lastPacket":{"lte":"2014-02-26T10:27:57-05:00","gte":"2014-02-26T10:27:57-05:00"}}},{"range":{"lastPacket":{"gte":"2014-06-10T11:10:10-04:00","lte":"2014-06-10T11:10:10-04:00"}}}]}}');
doTest('stoptime!=["2014/02/26 10:27:57", "2014-06-10T10:10:10-05:00"]', '{"bool":{"must_not":[{"range":{"lastPacket":{"lte":"2014-02-26T10:27:57-05:00","gte":"2014-02-26T10:27:57-05:00"}}},{"range":{"lastPacket":{"gte":"2014-06-10T11:10:10-04:00","lte":"2014-06-10T11:10:10-04:00"}}}]}}');

doTest('stoptime==]"2014/02/26 10:27:57", "2014-06-10T10:10:10-05:00"[', '{"bool":{"filter":[{"range":{"lastPacket":{"lte":"2014-02-26T10:27:57-05:00","gte":"2014-02-26T10:27:57-05:00"}}},{"range":{"lastPacket":{"gte":"2014-06-10T11:10:10-04:00","lte":"2014-06-10T11:10:10-04:00"}}}]}}');
doTest('stoptime!=]"2014/02/26 10:27:57", "2014-06-10T10:10:10-05:00"[', '{"bool":{"must_not":{"bool":{"filter":[{"range":{"lastPacket":{"lte":"2014-02-26T10:27:57-05:00","gte":"2014-02-26T10:27:57-05:00"}}},{"range":{"lastPacket":{"gte":"2014-06-10T11:10:10-04:00","lte":"2014-06-10T11:10:10-04:00"}}}]}}}}');

### dbTimestamp
doTest('dbTimestamp=="2014/02/26 10:27:57"', '{"range":{"@timestamp":{"lte":"2014-02-26T10:27:57-05:00","gte":"2014-02-26T10:27:57-05:00"}}}');
doTest('dbTimestamp!="2014/02/26 10:27:57"', '{"bool":{"must_not":{"range":{"@timestamp":{"lte":"2014-02-26T10:27:57-05:00","gte":"2014-02-26T10:27:57-05:00"}}}}}');

doTest('dbTimestamp>"2014/02/26 10:27:57"', '{"range":{"@timestamp":{"gt":"2014-02-26T10:27:57-05:00"}}}');
doTest('dbTimestamp<"2014/02/26 10:27:57"', '{"range":{"@timestamp":{"lt":"2014-02-26T10:27:57-05:00"}}}');

# UI display format with timezone abbreviation
doTest('dbTimestamp=="2026/07/27 09:33:05 UTC"', '{"range":{"@timestamp":{"gte":"2026-07-27T05:33:05-04:00","lte":"2026-07-27T05:33:05-04:00"}}}');

# Test in array quoted regex is a string but a quoted wildcard is a wildcard
doTest('http.reqbody == [/barney/,fred,fred*]', '{"bool":{"should":[{"regexp":{"http.requestBody":"barney"}},{"terms":{"http.requestBody":["fred"]}},{"wildcard":{"http.requestBody":"fred*"}}]}}');
doTest('http.reqbody == ["/barney/","fred","fred*"]', '{"bool":{"should":[{"terms":{"http.requestBody":["/barney/","fred"]}},{"wildcard":{"http.requestBody":"fred*"}}]}}');
doTest('http.reqbody == ]/barney/,fred,fred*[', '{"bool":{"filter":[{"regexp":{"http.requestBody":"barney"}},{"term":{"http.requestBody":"fred"}},{"wildcard":{"http.requestBody":"fred*"}}]}}');
doTest('http.reqbody == ]"/barney/","fred","fred*"[', '{"bool":{"filter":[{"term":{"http.requestBody":"/barney/"}},{"term":{"http.requestBody":"fred"}},{"wildcard":{"http.requestBody":"fred*"}}]}}');

# Multiple escaped commas within one list item must all be restored
doTest('host.http == [a\,b\,c,d]', '{"terms":{"http.host":["a,b,c","d"]}}');
doTest('host.http == [a\,b\,c\,d\,e]', '{"terms":{"http.host":["a,b,c,d,e"]}}');

#### The parser's checks

# EXISTS! and a range on ip are each ip field's (ip has no column of its own)
doTest('ip == EXISTS!', '{"bool":{"should":[{"exists":{"field":"arp.ip"}},{"exists":{"field":"cert.altIp"}},{"exists":{"field":"dhcp.requestIp"}},{"exists":{"field":"dhcp.serverIp"}},{"exists":{"field":"dhcp.yiaddrIp"}},{"exists":{"field":"dns.answers.ip"}},{"exists":{"field":"dns.ip"}},{"exists":{"field":"dns.mailserverIp"}},{"exists":{"field":"dns.nameserverIp"}},{"exists":{"field":"destination.ip"}},{"exists":{"field":"email.ip"}},{"exists":{"field":"socks.ip"}},{"exists":{"field":"source.ip"}},{"exists":{"field":"http.xffIp"}},{"exists":{"field":"nbns.ip"}},{"exists":{"field":"dstOuterIp"}},{"exists":{"field":"srcOuterIp"}},{"exists":{"field":"radius.endpointIp"}},{"exists":{"field":"radius.framedIp"}},{"exists":{"field":"radius.nasIp"}},{"exists":{"field":"sip.mediaIp"}},{"exists":{"field":"socks.boundIp"}},{"exists":{"field":"stun.mappedIp"}},{"exists":{"field":"stun.xorMappedIp"}},{"exists":{"field":"stun.xorPeerIp"}},{"exists":{"field":"stun.xorRelayedIp"}},{"exists":{"field":"test.ip"}}]}}');
doTest('ip != EXISTS!', '{"bool":{"must_not":[{"exists":{"field":"arp.ip"}},{"exists":{"field":"cert.altIp"}},{"exists":{"field":"dhcp.requestIp"}},{"exists":{"field":"dhcp.serverIp"}},{"exists":{"field":"dhcp.yiaddrIp"}},{"exists":{"field":"dns.answers.ip"}},{"exists":{"field":"dns.ip"}},{"exists":{"field":"dns.mailserverIp"}},{"exists":{"field":"dns.nameserverIp"}},{"exists":{"field":"destination.ip"}},{"exists":{"field":"email.ip"}},{"exists":{"field":"socks.ip"}},{"exists":{"field":"source.ip"}},{"exists":{"field":"http.xffIp"}},{"exists":{"field":"nbns.ip"}},{"exists":{"field":"dstOuterIp"}},{"exists":{"field":"srcOuterIp"}},{"exists":{"field":"radius.endpointIp"}},{"exists":{"field":"radius.framedIp"}},{"exists":{"field":"radius.nasIp"}},{"exists":{"field":"sip.mediaIp"}},{"exists":{"field":"socks.boundIp"}},{"exists":{"field":"stun.mappedIp"}},{"exists":{"field":"stun.xorMappedIp"}},{"exists":{"field":"stun.xorPeerIp"}},{"exists":{"field":"stun.xorRelayedIp"}},{"exists":{"field":"test.ip"}}]}}');
doTest('ip < 1.2.3.4', '{"bool":{"should":[{"range":{"arp.ip":{"lt":"1.2.3.4"}}},{"range":{"cert.altIp":{"lt":"1.2.3.4"}}},{"range":{"dhcp.requestIp":{"lt":"1.2.3.4"}}},{"range":{"dhcp.serverIp":{"lt":"1.2.3.4"}}},{"range":{"dhcp.yiaddrIp":{"lt":"1.2.3.4"}}},{"range":{"dns.answers.ip":{"lt":"1.2.3.4"}}},{"range":{"dns.ip":{"lt":"1.2.3.4"}}},{"range":{"dns.mailserverIp":{"lt":"1.2.3.4"}}},{"range":{"dns.nameserverIp":{"lt":"1.2.3.4"}}},{"range":{"destination.ip":{"lt":"1.2.3.4"}}},{"range":{"email.ip":{"lt":"1.2.3.4"}}},{"range":{"socks.ip":{"lt":"1.2.3.4"}}},{"range":{"source.ip":{"lt":"1.2.3.4"}}},{"range":{"http.xffIp":{"lt":"1.2.3.4"}}},{"range":{"nbns.ip":{"lt":"1.2.3.4"}}},{"range":{"dstOuterIp":{"lt":"1.2.3.4"}}},{"range":{"srcOuterIp":{"lt":"1.2.3.4"}}},{"range":{"radius.endpointIp":{"lt":"1.2.3.4"}}},{"range":{"radius.framedIp":{"lt":"1.2.3.4"}}},{"range":{"radius.nasIp":{"lt":"1.2.3.4"}}},{"range":{"sip.mediaIp":{"lt":"1.2.3.4"}}},{"range":{"socks.boundIp":{"lt":"1.2.3.4"}}},{"range":{"stun.mappedIp":{"lt":"1.2.3.4"}}},{"range":{"stun.xorMappedIp":{"lt":"1.2.3.4"}}},{"range":{"stun.xorPeerIp":{"lt":"1.2.3.4"}}},{"range":{"stun.xorRelayedIp":{"lt":"1.2.3.4"}}},{"range":{"test.ip":{"lt":"1.2.3.4"}}}]}}');
doTest('ip.src == EXISTS!', '{"exists":{"field":"source.ip"}}');
doTest('ip.src != EXISTS!', '{"bool":{"must_not":{"exists":{"field":"source.ip"}}}}');
doTest('ip.srcdst == EXISTS!', '{"bool":{"should":[{"exists":{"field":"destination.ip"}},{"exists":{"field":"source.ip"}}]}}');
doTest('ip.srcdst != EXISTS!', '{"bool":{"must_not":[{"exists":{"field":"destination.ip"}},{"exists":{"field":"source.ip"}}]}}');
doTest('ip.src > 1.2.3.4', '{"range":{"source.ip":{"gt":"1.2.3.4"}}}');
doTest('ip.srcdst < fe80::1', '{"bool":{"should":[{"range":{"destination.ip":{"lt":"fe80::1"}}},{"range":{"source.ip":{"lt":"fe80::1"}}}]}}');
# a range compares single addresses (OpenSearch/Elasticsearch takes nothing else)
doTest('ip.src <= 1.2.3/24', '1.2.3/24 not a valid ip, a range takes a single address');
doTest('ip.src > 10.0.0.0/8', '10.0.0.0/8 not a valid ip, a range takes a single address');

# A comma in a quoted list item is part of it, the space around an item isn't
doTest('http.uri == ["a,b",c]', '{"terms":{"http.uri":["a,b","c"]}}');
doTest('http.uri == [ "a , b" , c ]', '{"terms":{"http.uri":["a , b","c"]}}');
doTest('http.uri == [foo"bar,baz]', '{"terms":{"http.uri":["foo\"bar","baz"]}}');
# a quote that never closes isn't one, the items after it are still split
doTest('http.uri == ["abc, def, ghi]', '{"terms":{"http.uri":["\"abc","def","ghi"]}}');

# Backslashes in a list (in these Perl strings each backslash is written twice):
# \, is a comma in the item and \\ is one backslash, a backslash before
# anything else stays, and a list can't end in a lone one
doTest('http.uri == [a\\,b,c]', '{"terms":{"http.uri":["a,b","c"]}}');
doTest('http.uri == [a\\,b\\,c]', '{"terms":{"http.uri":["a,b,c"]}}');
doTest('http.uri == [\\,,a]', '{"terms":{"http.uri":[",","a"]}}');
doTest('http.uri == [a , b\\, c]', '{"terms":{"http.uri":["a","b, c"]}}');
doTest('http.uri == [a\\\\b,c]', '{"terms":{"http.uri":["a\\\\b","c"]}}');
doTest('http.uri == [a\\b,c]', '{"terms":{"http.uri":["a\\\\b","c"]}}');
doTest('http.uri == [a\\\\,b]', '{"terms":{"http.uri":["a\\\\","b"]}}');
doTest('http.uri == [a\\\\\\,b]', '{"terms":{"http.uri":["a\\\\,b"]}}');
doTest('http.uri == [a\\\\\\\\,b]', '{"terms":{"http.uri":["a\\\\\\\\","b"]}}');
doTest('http.uri == [a\\\\\\\\\\,b,c]', '{"terms":{"http.uri":["a\\\\\\\\,b","c"]}}');
doTest('http.uri == [\\\\,a]', '{"terms":{"http.uri":["\\\\","a"]}}');
doTest('http.uri == [a\\, b, c\\\\]', '{"terms":{"http.uri":["a, b","c\\\\"]}}');
doTest('http.uri == [a\\\\,b\\,c\\\\\\,d]', '{"terms":{"http.uri":["a\\\\","b,c\\\\,d"]}}');
doTest('http.uri != [a\\,b,c]', '{"bool":{"must_not":{"terms":{"http.uri":["a,b","c"]}}}}');
doTest('http.uri == ]a\\,b,c[', '{"bool":{"filter":[{"term":{"http.uri":"a,b"}},{"term":{"http.uri":"c"}}]}}');
doTest('http.uri == [a\\,b*,c]', '{"bool":{"should":[{"wildcard":{"http.uri":"a,b*"}},{"terms":{"http.uri":["c"]}}]}}');
doTest('http.uri == [/a\\,b/,c]', '{"bool":{"should":[{"regexp":{"http.uri":"a,b"}},{"terms":{"http.uri":["c"]}}]}}');
doTest('host.http == [a\\,b,$stringshort1]', qq({"bool":{"should":[{"terms":{"http.host":["a,b"]}},{"terms":{"http.host":{"index":"tests_lookups","path":"string","id":"$stringshort1"}}}]}}));
like(viewerGet('/api/buildquery?date=-1&expression=' . uri_escape('http.uri == [a,b\\]'))->{error}, qr/Parse error/, 'a list ending in a lone backslash is a parse error');
# and in a quoted item, which also keeps an escaped quote (\")
doTest('http.uri == ["a\\,b",c]', '{"terms":{"http.uri":["a,b","c"]}}');
doTest('http.uri == [" a\\, b ",c]', '{"terms":{"http.uri":[" a, b ","c"]}}');
doTest('http.uri == ["a,b\\\\",c]', '{"terms":{"http.uri":["a,b\\\\","c"]}}');
doTest('http.uri == ["a\\"b,c",d]', '{"terms":{"http.uri":["a\\"b,c","d"]}}');
doTest('http.uri == ["a\\,b*",c]', '{"bool":{"should":[{"wildcard":{"http.uri":"a,b*"}},{"terms":{"http.uri":["c"]}}]}}');

# A date that doesn't parse is an error, not sent on as "Invalid date"
doTest('starttime > "garbage"', 'garbage is not a valid date');
doTest('stoptime == ["2014/02/26 10:27:57", "nope"]', 'nope is not a valid date');

# Addresses, blocks and ports are checked before they reach the database
doTest('ip.src == 256.1.1.1', '256.1.1.1 not a valid ip');
doTest('ip.src == 1.2.3.4/33', '1.2.3.4/33 not a valid ip');
doTest('ip.src == 1::2/129', '1::2/129 not a valid ip');
doTest('ip.src == [fe80::1%eth0]', 'fe80::1%eth0 not a valid ip');
doTest('ip.src == 1.2.3.4:65536', '65536 not a valid port');
doTest('ip.src == :70000', '70000 not a valid port');
doTest('ip.src == :abc', 'abc not a valid port');
doTest('ip.src == 1.2.3.4:65535', '{"bool":{"filter":[{"term":{"source.ip":"1.2.3.4"}},{"term":{"source.port":"65535"}}]}}');
doTest('ip.src == 1.2.3.4/32', '{"term":{"source.ip":"1.2.3.4"}}');

# Aliases, precedence (&& before ||), a leading !, quoted numbers, IPv6 blocks and lists
doTest('ip.dst:port == 1.2.3.4:80', '{"bool":{"filter":[{"term":{"destination.ip":"1.2.3.4"}},{"term":{"destination.port":"80"}}]}}');
doTest('source.ip == 1.2.3.4', '{"term":{"source.ip":"1.2.3.4"}}');
doTest('ip.src == 1.2.3.4 && ip.dst == 1.2.3.5 || port.dst == 80', '{"bool":{"should":[{"bool":{"filter":[{"term":{"source.ip":"1.2.3.4"}},{"term":{"destination.ip":"1.2.3.5"}}]}},{"term":{"destination.port":80}}]}}');
doTest('ip.src == 1.2.3.4 || ip.dst == 1.2.3.5 && port.dst == 80', '{"bool":{"should":[{"term":{"source.ip":"1.2.3.4"}},{"bool":{"filter":[{"term":{"destination.ip":"1.2.3.5"}},{"term":{"destination.port":80}}]}}]}}');
doTest('!ip.src == 1.2.3.4', '{"bool":{"must_not":{"term":{"source.ip":"1.2.3.4"}}}}');
doTest('port.dst == "80"', '{"term":{"destination.port":80}}');
doTest('ip.srcdst == fe80::/10', '{"bool":{"should":[{"term":{"destination.ip":"fe80::/10"}},{"term":{"source.ip":"fe80::/10"}}]}}');
doTest('ip.srcdst == [::1,fe80::1.443]', '{"bool":{"should":[{"terms":{"destination.ip":["::1"]}},{"bool":{"filter":[{"term":{"destination.ip":"fe80::1"}},{"term":{"destination.port":"443"}}]}},{"terms":{"source.ip":["::1"]}},{"bool":{"filter":[{"term":{"source.ip":"fe80::1"}},{"term":{"source.port":"443"}}]}}]}}');

# Errors
doTest('nosuch == 1', 'Unknown field nosuch');
like(viewerGet('/api/buildquery?date=-1&expression=' . uri_escape('ip.src == 1.2.3.4 &&'))->{error}, qr/Parse error/, 'a dangling && is a parse error');
like(viewerGet('/api/buildquery?date=-1&expression=' . uri_escape('(ip.src == 1.2.3.4'))->{error}, qr/Parse error/, 'an unclosed ( is a parse error');

# Invalid port error message
doTest('ip == 1.2.3.4:80x', '80x not a valid port');

# Time range filters
sub doTimeTest {
my ($json, $expected, $name) = @_;
    local $Test::Builder::Level = $Test::Builder::Level + 1;
    eq_or_diff($json->{esquery}->{query}->{bool}->{filter}, from_json($expected), $name, {context => 3});
}

doTimeTest(viewerGet('/api/buildquery?date=-1'), '[]', 'date=-1 has no time filter');
doTimeTest(viewerGet('/api/buildquery?date=-1.0'), '[]', 'date=-1.0 has no time filter');
doTimeTest(viewerPost('/api/buildquery', '{"date":-1}'), '[]', 'POST date -1 has no time filter');
doTimeTest(viewerGet('/api/buildquery?startTime=1386000000&stopTime=1386003600'), '[{"range":{"lastPacket":{"gte":1386000000000,"lte":1386003600000}}}]', 'startTime and stopTime');
doTimeTest(viewerGet('/api/buildquery?startTime=0&stopTime=0'), '[{"range":{"lastPacket":{"gte":0,"lte":0}}}]', 'stopTime=0 is bounded');
doTimeTest(viewerGet('/api/buildquery?startTime=1386000000&stopTime=0'), '[{"range":{"lastPacket":{"gte":1386000000000,"lte":0}}}]', 'stopTime before startTime is bounded');
doTimeTest(viewerPost('/api/buildquery', '{"startTime":0,"stopTime":0}'), '[{"range":{"lastPacket":{"gte":0,"lte":0}}}]', 'POST stopTime 0 is bounded');

# Sorting by a field every session has doesn't set missing, a missing of _first is slow
$json = viewerGet('/api/buildquery?date=-1&order=lastPacket:desc');
eq_or_diff($json->{esquery}->{sort}, from_json('[{"lastPacket":{"order":"desc","unmapped_type":"date"}}]'), 'lastPacket desc sort has no missing');
$json = viewerGet('/api/buildquery?date=-1&order=firstPacket:asc');
eq_or_diff($json->{esquery}->{sort}, from_json('[{"firstPacket":{"order":"asc","unmapped_type":"date"}}]'), 'firstPacket asc sort has no missing');
$json = viewerGet('/api/buildquery?date=-1&order=source.port:desc,source.ip:asc');
eq_or_diff($json->{esquery}->{sort}, from_json('[{"source.port":{"order":"desc","unmapped_type":"long","missing":"_first"}},{"source.ip":{"order":"asc","unmapped_type":"ip","missing":"_last"}}]'), 'other sorts keep missing');
$json = viewerGet('/api/buildquery?date=-1&order=node:asc');
eq_or_diff($json->{esquery}->{sort}, from_json('[{"node":{"order":"asc","unmapped_type":"keyword","missing":"_last"}}]'), 'a string sort is unmapped keyword, string is not a type and fails the shard');

# A view id wins over a view named after that id
viewerGet("/regressionTests/deleteAllViews");
my $viewId = viewerPostToken("/api/view", '{"name":"bqview1","expression":"ip.src == 1.1.1.1"}', $token)->{view}->{id};
viewerPostToken("/api/view", '{"name":"' . $viewId . '","expression":"ip.src == 2.2.2.2"}', $token);
$json = viewerGet("/api/buildquery?date=-1&view=$viewId");
my $esquery = to_json($json->{esquery});
ok($esquery =~ /1\.1\.1\.1/ && $esquery !~ /2\.2\.2\.2/, "view id wins over a view named after it");
viewerGet("/regressionTests/deleteAllViews");

#### An integer list item can be a range, and what isn't a whole number is an error
doTest('packets.src == [5-10,20]', '{"bool":{"should":[{"terms":{"source.packets":[20]}},{"range":{"source.packets":{"gte":5,"lte":10}}}]}}');
doTest('packets.src == [1,5-10,20,30-40]', '{"bool":{"should":[{"terms":{"source.packets":[1,20]}},{"range":{"source.packets":{"gte":5,"lte":10}}},{"range":{"source.packets":{"gte":30,"lte":40}}}]}}');
doTest('packets.src == [5-10]', '{"range":{"source.packets":{"gte":5,"lte":10}}}');
doTest('packets.src != [5-10,20]', '{"bool":{"must_not":[{"terms":{"source.packets":[20]}},{"range":{"source.packets":{"gte":5,"lte":10}}}]}}');
doTest('packets.src == ]5-10,7[', '{"bool":{"filter":[{"range":{"source.packets":{"gte":5,"lte":10}}},{"term":{"source.packets":7}}]}}');
doTest('packets.src == [5,6]', '{"terms":{"source.packets":[5,6]}}');
doTest('packets.src == [5,abc]', 'abc is not a number');
doTest('packets.src == ]5,abc[', 'abc is not a number');
doTest('packets.src > abc', 'abc is not a number');
doTest('packets.src > 1e3', '1e3 is not a number');
doTest('packets.src >= 5.5', '5.5 is not a number');
doTest('packets.src > "5"', '{"range":{"source.packets":{"gt":5}}}');
doTest('packets.src < -5', '{"range":{"source.packets":{"lt":-5}}}');
doTest('ethertype > arp', '{"range":{"ethertype":{"gt":2054}}}');

#### An ip that can't be parsed is an error, it used to match everything
doTest('ip.src == 1.2.3.4.80', '1.2.3.4.80 not a valid ip');
doTest('ip.src == 1.2.3.4.5/16', '1.2.3.4.5/16 not a valid ip');
doTest('ip.src == 1.2.3.4.5:80', '1.2.3.4.5:80 not a valid ip');
doTest('ip == 1.2.3.4.5/16:80', '1.2.3.4.5/16:80 not a valid ip');
doTest('ip.src != 1.2.3.4.80', '1.2.3.4.80 not a valid ip');
doTest('ip == 1.2.3.4.80', '1.2.3.4.80 not a valid ip');
doTest('ip.src == 192.168.1.1-192.168.1.9', '192.168.1.1-192.168.1.9 not a valid ip');
doTest('ip.src == [1.2.3.4,1.2.3.4.5.6]', '1.2.3.4.5.6 not a valid ip');
doTest('ip.src == [1.2.3.4,]', '[1.2.3.4,] not a valid ip');
doTest('ip.src == 1.2.3.4:80:80', '1.2.3.4:80:80 not a valid ip');
doTest('ip.src == []', '[] not a valid ip');

#### ipv6 is every address outside the ip4 block, a session without the field isn't one
my $v6src = '{"range":{"source.ip":{"lt":"0.0.0.0"}}},{"range":{"source.ip":{"gt":"255.255.255.255"}}}';
my $v6dst = '{"range":{"destination.ip":{"lt":"0.0.0.0"}}},{"range":{"destination.ip":{"gt":"255.255.255.255"}}}';
doTest('ip.src == ipv6', qq({"bool":{"should":[$v6src]}}));
doTest('ip.src != ipv6', qq({"bool":{"must_not":[$v6src]}}));
doTest('ip.srcdst == ipv6', qq({"bool":{"should":[$v6dst,$v6src]}}));
doTest('ip.srcdst != ipv6', qq({"bool":{"must_not":[$v6dst,$v6src]}}));
doTest('ip.src == ipv4', '{"term":{"source.ip":"0.0.0.0/0"}}');
doTest('ip.src != ipv4', '{"bool":{"must_not":{"term":{"source.ip":"0.0.0.0/0"}}}}');

#### An ip6 can end in an ip4, whose dots aren't the port, and an ip4 written as ip6 is that ip4
doTest('ip.src == ::ffff:1.2.3.4', '{"term":{"source.ip":"1.2.3.4"}}');
doTest('ip.src == ::ffff:1.2.3.4.80', '{"bool":{"filter":[{"term":{"source.ip":"1.2.3.4"}},{"term":{"source.port":"80"}}]}}');
doTest('ip.src == ::ffff:1.2.3.0/120', '{"term":{"source.ip":"1.2.3.0/24"}}');
doTest('ip.src == ::ffff:1.2.3.0/120.80', '{"bool":{"filter":[{"term":{"source.ip":"1.2.3.0/24"}},{"term":{"source.port":"80"}}]}}');
doTest('ip.src == 64:ff9b::1.2.3.4', '{"term":{"source.ip":"64:ff9b::1.2.3.4"}}');
doTest('ip.src == 1:2:3:4:5:6:1.2.3.4', '{"term":{"source.ip":"1:2:3:4:5:6:1.2.3.4"}}');
doTest('ip.src == ::1.80', '{"bool":{"filter":[{"term":{"source.ip":"::1"}},{"term":{"source.port":"80"}}]}}');
doTest('ip.src == 1:2:3.80', '{"bool":{"filter":[{"term":{"source.ip":"1:2:3::/48"}},{"term":{"source.port":"80"}}]}}');

#### A list on ip is one terms per ip field, not a term per item per field
my @ipFields = qw(arp.ip cert.altIp dhcp.requestIp dhcp.serverIp dhcp.yiaddrIp dns.answers.ip dns.ip dns.mailserverIp dns.nameserverIp destination.ip email.ip socks.ip source.ip http.xffIp nbns.ip dstOuterIp srcOuterIp radius.endpointIp radius.framedIp radius.nasIp sip.mediaIp socks.boundIp stun.mappedIp stun.xorMappedIp stun.xorPeerIp stun.xorRelayedIp test.ip);
doTest('ip == [1.2.3.4,2.3.4.5,3.4.5.6]', '{"bool":{"should":[' . join(',', map { qq({"terms":{"$_":["1.2.3.4","2.3.4.5","3.4.5.6"]}}) } @ipFields) . ']}}');
doTest('ip != [1.2.3.4,2.3.4.5]', '{"bool":{"must_not":[' . join(',', map { qq({"terms":{"$_":["1.2.3.4","2.3.4.5"]}}) } @ipFields) . ']}}');
doTest('ip.srcdst == [1.2.3.4,2.3.4.5]', '{"bool":{"should":[{"terms":{"destination.ip":["1.2.3.4","2.3.4.5"]}},{"terms":{"source.ip":["1.2.3.4","2.3.4.5"]}}]}}');
my $ips = join(',', map { "10." . int($_ / 250) . "." . ($_ % 250) . ".1" } (0 .. 999));
$json = viewerGet('/api/sessions?date=-1&length=1&expression=' . uri_escape("ip == [$ips]"));
ok(!exists $json->{error} && exists $json->{recordsFiltered}, 'a 1000 item ip list can be searched') or diag(substr(to_json($json), 0, 300));

#### A regex keeps its backslashes, \. is a dot and not any character
doTest('host.dns == /a\.b/', '{"regexp":{"dns.host":"a\\\\.b"}}');
doTest('host.dns == /a\*b\(c/', '{"regexp":{"dns.host":"a\\\\*b\\\\(c"}}');
doTest('http.uri == /a\/b\.c/', '{"regexp":{"http.uri":"a/b\\\\.c"}}');
doTest('http.uri == /a\\\\\/b/', '{"regexp":{"http.uri":"a\\\\\\\\/b"}}');
doTest('host.dns == [/a\.b/,x]', '{"bool":{"should":[{"regexp":{"dns.host":"a\\\\.b"}},{"terms":{"dns.host":["x"]}}]}}');
doTest('host.http == /a2e.*/', '{"regexp":{"http.host":"a2e.*"}}');

#### A tokens field is analyzed, a number is matched as a phrase like any other value
doTest('http.user-agent.tokens == 5.0', '{"match_phrase":{"http.useragentTokens":"5.0"}}');
doTest('http.user-agent.tokens == 5', '{"match_phrase":{"http.useragentTokens":"5"}}');
doTest('http.user-agent == 5.0', '{"term":{"http.useragent":"5.0"}}');

#### A regex on a hex stored field: each character is its hex bytes, and . is one byte
doTest('payload8.src.utf8 == /GET.*/', '{"regexp":{"srcPayload8":"474554(..)*"}}');
doTest('payload8.src.utf8 == /(GET|POST) .*/', '{"regexp":{"srcPayload8":"(474554|504f5354)20(..)*"}}');
doTest('payload8.src.utf8 == /G.T/', '{"regexp":{"srcPayload8":"47..54"}}');
doTest('payload8.src.utf8 == /ab?c+/', '{"regexp":{"srcPayload8":"61(62)?(63)+"}}');
doTest('payload8.src.utf8 == /a{2,3}\.[0-2x]/', '{"regexp":{"srcPayload8":"(61){2,3}2e(30|31|32|78)"}}');
doTest('payload8.src.utf8 == /[^a]/', '[^a] - a negated character class is not supported on this field');

#### A number shortcut on port is looked up in every port field
my $portshort1 = viewerPostToken("/api/shortcut", '{"name":"portshort1","type":"number","value":"80"}', $token)->{shortcut}->{id};
my @portFields = qw(dns.answers.port destination.port socks.port source.port radius.nasPort socks.boundPort stun.xorPeerPort);
doTest('port == $portshort1', '{"bool":{"should":[' . join(',', map { qq({"terms":{"$_":{"index":"tests_lookups","id":"$portshort1","path":"number"}}}) } @portFields) . ']}}');
doTest('port != $portshort1', '{"bool":{"must_not":[' . join(',', map { qq({"terms":{"$_":{"index":"tests_lookups","id":"$portshort1","path":"number"}}}) } @portFields) . ']}}');

#### A file name that several nodes have is every one of them, the second time from the cache too
clusterPut(8123, "files", "samename1-9101", '{"num": 9101, "name": "/samename/same.pcap", "first": 1000000000, "node": "samename1", "filesize": 100, "locked": 0}');
clusterPut(8123, "files", "samename2-9102", '{"num": 9102, "name": "/samename/same.pcap", "first": 1000000000, "node": "samename2", "filesize": 100, "locked": 0}');
my $sameName = '{"bool":{"should":[{"bool":{"filter":[{"term":{"node":"samename2"}},{"term":{"fileId":9102}}]}},{"bool":{"filter":[{"term":{"node":"samename1"}},{"term":{"fileId":9101}}]}}]}}';
doTest('file == /samename/same.pcap', $sameName);
doTest('file == /samename/same.pcap', $sameName);
clusterDelete(8123, "files", "samename1-9101");
clusterDelete(8123, "files", "samename2-9102");

# Delete shortcuts
viewerGet("/regressionTests/deleteAllShortcuts");
