use Test::More tests => 293;
use Cwd;
use URI::Escape;
use ArkimeTest;
use JSON;
use Test::Differences;
use Data::Dumper;
use strict;

# my $pwd = "*/";

# Default fields to request in summary (comma-separated string)
my $defaultFields = 'ip,ip.dst:port,protocols,tags,ip.src,ip.dst,port.dst,port.src,host.http,dns.query.host';

# Helper function to get a field by name from the fields array
sub getField {
    my ($summary, $fieldName) = @_;
    foreach my $field (@{$summary->{fields}}) {
        return $field if $field->{field} eq $fieldName;
    }
    return undef;
}

# took is a timing, it differs on every request; every widget chunk has one
my $tookOk = 1;
sub noTook {
    my ($json) = @_;
    foreach my $chunk (@{$json}) {
        $tookOk = 0 if $chunk->{id} && !(defined $chunk->{took} && $chunk->{took} =~ /^\d+$/);
        delete $chunk->{took};
    }
}

# Helper function to test both single and multi viewer responses
# The widget chunks stream as their searches finish, so two responses are
# compared by id (the stats chunk and terminator have none, and keep their places)
sub chunksById {
    my ($chunks) = @_;
    return [sort { ($a->{id} // '') cmp ($b->{id} // '') } @{$chunks}];
}

sub getSummary {
    my ($url, $fields) = @_;
    $fields //= $defaultFields;  # Use default fields if not provided

    # Build POST body with fields as comma-separated string
    my $postData = to_json({ fields => $fields });

    my $json = viewerPost($url, $postData);
    my $mjson = multiPost($url, $postData);

    noTook($json);
    noTook($mjson);
    eq_or_diff(chunksById($mjson), chunksById($json), "single doesn't match multi for $url", { context => 3 });

    # Normalize into single JSON
    my $njson = $json->[0];
    $njson->{fields} = [];
    foreach my $field (@{$json}) {
        push @{$njson->{fields}}, $field if exists $field->{field};
    }

    return $njson;
}

# Test validation - missing fields parameter
my $invalidJson = viewerPost("/api/sessions/summary?date=-1", to_json({}));
ok(exists $invalidJson->{error}, "missing fields parameter returns error");
like($invalidJson->{error}, qr/fields/i, "error message mentions fields");

# Test validation - invalid fields type (array instead of string)
$invalidJson = viewerPost("/api/sessions/summary?date=-1", to_json({ fields => ['ip', 'protocols'] }));
ok(exists $invalidJson->{error}, "invalid fields type returns error");

# Test validation - empty fields string
$invalidJson = viewerPost("/api/sessions/summary?date=-1", to_json({ fields => '' }));
ok(exists $invalidJson->{error}, "empty fields string returns error");

# Test validation - too many widgets or fields
$invalidJson = viewerPost("/api/sessions/summary?date=-1", to_json({ widgets => [map { { id => "w$_", field => 'protocols' } } 1..101] }));
like($invalidJson->{error}, qr/Too many widgets/, "more than 100 widgets returns error");
$invalidJson = viewerPost("/api/sessions/summary?date=-1", to_json({ fields => join(',', ('protocols') x 101) }));
like($invalidJson->{error}, qr/Too many widgets/, "more than 100 fields returns error");

# Basic summary test - all PCAP files
my $summary = getSummary("/api/sessions/summary?date=-1");

# Test basic response structure
ok(exists $summary->{firstPacket}, "firstPacket exists");
ok(exists $summary->{lastPacket}, "lastPacket exists");
ok(exists $summary->{sessions}, "sessions exists");
ok(exists $summary->{bytes}, "bytes exists");
ok(exists $summary->{dataBytes}, "dataBytes exists");
ok(exists $summary->{packets}, "packets exists");
ok(exists $summary->{downloadBytes}, "downloadBytes exists");

# Test fields array exists and has correct structure
ok(exists $summary->{fields}, "fields array exists");
ok(ref($summary->{fields}) eq 'ARRAY', "fields is an array");
cmp_ok(scalar(@{$summary->{fields}}), '>', 0, "fields array is not empty");

# Test numeric values are reasonable
cmp_ok($summary->{sessions}, '>', 0, "sessions count is positive");
cmp_ok($summary->{bytes}, '>', 0, "bytes count is positive");
cmp_ok($summary->{packets}, '>', 0, "packets count is positive");
cmp_ok($summary->{firstPacket}, '>', 0, "firstPacket timestamp is positive");
cmp_ok($summary->{lastPacket}, '>', 0, "lastPacket timestamp is positive");
cmp_ok($summary->{lastPacket}, '>=', $summary->{firstPacket}, "lastPacket >= firstPacket");

# Test downloadBytes calculation
my $expectedDownloadBytes = 24 + $summary->{bytes} + 16 * $summary->{packets};
is($summary->{downloadBytes}, $expectedDownloadBytes, "downloadBytes calculated correctly");

# Test field structure
if (@{$summary->{fields}} > 0) {
    my $field = $summary->{fields}->[0];
    ok(exists $field->{field}, "field has field property");
    ok(exists $field->{data}, "field has data property");
    ok(exists $field->{viewMode}, "field has viewMode property");
    ok(exists $field->{metricType}, "field has metricType property");
    ok(ref($field->{data}) eq 'ARRAY', "field data is an array");

    # Test data item structure
    if (@{$field->{data}} > 0) {
        my $item = $field->{data}->[0];
        ok(exists $item->{item}, "data item has item field");
        ok(exists $item->{sessions}, "data item has sessions field");
        ok(exists $item->{bytes}, "data item has bytes field");
        ok(exists $item->{packets}, "data item has packets field");
        ok(exists $item->{value}, "data item has value field (metric basis)");
        is($item->{value}, $item->{sessions}, "default metric value equals session count");
        cmp_ok($item->{sessions}, '>', 0, "data item sessions count is positive");
    }
}

# Test that expected fields exist in the fields array
my @expectedFields = ('ip', 'ip.dst:port', 'protocols', 'tags', 'ip.src', 'ip.dst', 'port.dst', 'port.src', 'host.http', 'dns.query.host');
foreach my $expectedField (@expectedFields) {
    my $field = getField($summary, $expectedField);
    ok(defined $field, "field '$expectedField' exists in fields array");
}

# Test with expression filter - bigendian.pcap only
$summary = getSummary("/api/sessions/summary?date=-1&expression=" . uri_escape("file=*/bigendian.pcap"));
is($summary->{sessions}, 1, "bigendian.pcap has 1 session");
cmp_ok($summary->{packets}, '>', 0, "bigendian.pcap has packets");

# Test with length parameter (topNum)
$summary = getSummary("/api/sessions/summary?date=-1&length=5");
my $protocolsField = getField($summary, 'protocols');
my $ipField = getField($summary, 'ip');
ok(defined $protocolsField && ref($protocolsField->{data}) eq 'ARRAY', "protocols field with length=5");
ok(defined $ipField && ref($ipField->{data}) eq 'ARRAY', "ip field with length=5");
cmp_ok(scalar(@{$protocolsField->{data}}), '<=', 5, "protocols data limited to 5 items") if defined $protocolsField;
cmp_ok(scalar(@{$ipField->{data}}), '<=', 5, "ip data limited to 5 items") if defined $ipField;

$summary = getSummary("/api/sessions/summary?date=-1&length=10");
$protocolsField = getField($summary, 'protocols');
$ipField = getField($summary, 'ip');
cmp_ok(scalar(@{$protocolsField->{data}}), '<=', 10, "protocols data limited to 10 items") if defined $protocolsField;
cmp_ok(scalar(@{$ipField->{data}}), '<=', 10, "ip data limited to 10 items") if defined $ipField;

# Test DNS queries
$summary = getSummary("/api/sessions/summary?date=-1&expression=" . uri_escape("file=*/dns-https.pcap"));
my $dnsField = getField($summary, 'dns.query.host');
ok(defined $dnsField && ref($dnsField->{data}) eq 'ARRAY', "dns.query.host field is an array");
if (defined $dnsField && @{$dnsField->{data}} > 0) {
    my $dns = $dnsField->{data}->[0];
    ok(exists $dns->{item}, "DNS query has item field");
    ok(exists $dns->{sessions}, "DNS query has sessions field");
    ok($dns->{item} ne "", "DNS query item is not empty");
}

# Test HTTP hosts
$summary = getSummary("/api/sessions/summary?date=-1&expression=" . uri_escape("file=*/socks-http-example.pcap"));
my $httpField = getField($summary, 'host.http');
ok(defined $httpField && ref($httpField->{data}) eq 'ARRAY', "host.http field is an array");

# Test TCP/UDP destination ports (port.dst covers both)
$summary = getSummary("/api/sessions/summary?date=-1&expression=" . uri_escape("file=*/*-tcp*.pcap"));
my $portDstField = getField($summary, 'port.dst');
ok(defined $portDstField && ref($portDstField->{data}) eq 'ARRAY', "port.dst field is an array");
if (defined $portDstField && @{$portDstField->{data}} > 0) {
    my $port = $portDstField->{data}->[0];
    ok(exists $port->{item}, "port has item field");
    ok(exists $port->{sessions}, "port has sessions field");
    ok(exists $port->{bytes}, "port has bytes field");
    ok(exists $port->{packets}, "port has packets field");
}

# Test destination IP:Port combinations
$summary = getSummary("/api/sessions/summary?date=-1");
my $ipPortField = getField($summary, 'ip.dst:port');
ok(defined $ipPortField && ref($ipPortField->{data}) eq 'ARRAY', "ip.dst:port field is an array");
if (defined $ipPortField && @{$ipPortField->{data}} > 0) {
    my $ipPort = $ipPortField->{data}->[0];
    ok(exists $ipPort->{item}, "IP:Port has item field");
    ok($ipPort->{item} =~ /[.:]\d+/, "IP:Port item ends with port number");
}

# Test with time range
$summary = getSummary("/api/sessions/summary?date=-1&startTime=1386004308&stopTime=1386004400");
ok(exists $summary->{sessions}, "summary with time range has sessions");
cmp_ok($summary->{sessions}, '>=', 0, "summary with time range sessions >= 0");

# Test tags (if any exist in test data)
$summary = getSummary("/api/sessions/summary?date=-1");
my $tagsField = getField($summary, 'tags');
ok(defined $tagsField && ref($tagsField->{data}) eq 'ARRAY', "tags field is an array");

# Test empty result
$summary = getSummary("/api/sessions/summary?date=-1&expression=" . uri_escape("ip.src==1.2.3.4"));
is($summary->{sessions}, 0, "no sessions for non-existent IP");
is($summary->{bytes}, 0, "no bytes for non-existent IP");
is($summary->{packets}, 0, "no packets for non-existent IP");

# Test length=1 (minimum topNum)
$summary = getSummary("/api/sessions/summary?date=-1&length=1");
$protocolsField = getField($summary, 'protocols');
$ipField = getField($summary, 'ip');
cmp_ok(scalar(@{$protocolsField->{data}}), '<=', 1, "protocols data limited to 1 item") if defined $protocolsField;
cmp_ok(scalar(@{$ipField->{data}}), '<=', 1, "ip data limited to 1 item") if defined $ipField;

# Test length=100 (large topNum)
$summary = getSummary("/api/sessions/summary?date=-1&length=100");
$protocolsField = getField($summary, 'protocols');
$ipField = getField($summary, 'ip');
ok(defined $protocolsField && ref($protocolsField->{data}) eq 'ARRAY', "protocols field with length=100");
ok(defined $ipField && ref($ipField->{data}) eq 'ARRAY', "ip field with length=100");

################################################################################
# widgets[] request shape (the modular dashboard's native path)

# Helper: POST a body to both single and multi viewers, compare, and return the
# raw chunk array (stats chunk first unless noStats, one chunk per widget in
# request order, then the {} terminator)
sub postSummary {
    my ($url, $body) = @_;
    my $postData = to_json($body);
    my $json = viewerPost($url, $postData);
    my $mjson = multiPost($url, $postData);
    noTook($json);
    noTook($mjson);
    eq_or_diff(chunksById($mjson), chunksById($json), "single doesn't match multi for $url widgets body", { context => 3 });
    return $json;
}

# Helper: find a widget chunk by its id
sub getChunk {
    my ($chunks, $id) = @_;
    foreach my $chunk (@{$chunks}) {
        return $chunk if exists $chunk->{id} && $chunk->{id} eq $id;
    }
    return undef;
}

# Basic widgets request - per-widget id/length are honored and echoed
my $chunks = postSummary("/api/sessions/summary?date=-1", {
    widgets => [
        { id => 'wProto', field => 'protocols', length => 5 },
        { id => 'wSrc', field => 'ip.src' }
    ]
});
is(scalar(@{$chunks}), 4, "widgets response has stats + 2 widget chunks + terminator");
ok(exists $chunks->[0]->{sessions} && !exists $chunks->[0]->{field}, "first chunk is the stats chunk");
is(scalar(keys %{$chunks->[-1]}), 0, "response ends with the empty terminator chunk");
my $protoChunk = getChunk($chunks, 'wProto');
ok(defined $protoChunk, "protocols widget chunk echoes its id");
is($protoChunk->{field}, 'protocols', "protocols widget chunk echoes its field");
is($protoChunk->{length}, 5, "protocols widget chunk echoes its length");
cmp_ok(scalar(@{$protoChunk->{data}}), '<=', 5, "protocols widget data limited to 5 items");
cmp_ok(scalar(@{$protoChunk->{data}}), '>', 0, "protocols widget data is not empty");
my $srcChunk = getChunk($chunks, 'wSrc');
ok(defined $srcChunk && ref($srcChunk->{data}) eq 'ARRAY', "ip.src widget chunk has data");

# Empty widgets array - stats-only response
$chunks = postSummary("/api/sessions/summary?date=-1", { widgets => [] });
is(scalar(@{$chunks}), 2, "empty widgets array yields stats + terminator only");
ok(exists $chunks->[0]->{sessions}, "empty widgets array still returns stats");

# noStats - skip the stats chunk (incremental single-widget fetches)
$chunks = postSummary("/api/sessions/summary?date=-1", {
    noStats => \1,
    widgets => [ { id => 'w0', field => 'protocols' } ]
});
is(scalar(@{$chunks}), 2, "noStats response has widget chunk + terminator only");
is($chunks->[0]->{id}, 'w0', "noStats response starts with the widget chunk");
ok(!exists $chunks->[0]->{firstPacket}, "noStats response has no stats chunk");

# Per-widget local expression - ANDed with the global search, other widgets and
# the stats chunk are unaffected
$chunks = postSummary("/api/sessions/summary?date=-1", {
    widgets => [
        { id => 'wAll', field => 'protocols' },
        { id => 'wLocal', field => 'protocols', expression => 'file=*/bigendian.pcap' }
    ]
});
my $allChunk = getChunk($chunks, 'wAll');
my $localChunk = getChunk($chunks, 'wLocal');
is($localChunk->{expression}, 'file=*/bigendian.pcap', "local expression is echoed on the widget chunk");
eq_or_diff([map { { item => $_->{item}, sessions => $_->{sessions} } } @{$localChunk->{data}}],
    [{ item => 'icmp', sessions => 1 }], "local expression filters the widget to bigendian's icmp session");
cmp_ok($chunks->[0]->{sessions}, '>', 1, "stats chunk is unaffected by a widget-local expression");
cmp_ok(scalar(@{$allChunk->{data}}), '>', scalar(@{$localChunk->{data}}), "unfiltered widget sees more protocols than the filtered one");

# Multi-metric widget - metrics[] sums per bucket, sortMetric orders the Top-N
$chunks = postSummary("/api/sessions/summary?date=-1", {
    widgets => [ { id => 'wMetrics', field => 'ip.src', length => 5, metrics => ['bytes', 'packets'], sortMetric => 'bytes' } ]
});
my $mChunk = getChunk($chunks, 'wMetrics');
ok(defined $mChunk && @{$mChunk->{data}} > 0, "multi-metric widget has data");
my ($valuesMatch, $sessionsMatch, $packetsMatch, $sorted, $prev) = (1, 1, 1, 1, undef);
foreach my $item (@{$mChunk->{data}}) {
    $valuesMatch = 0 if $item->{value} != $item->{metricValues}->{bytes} || $item->{value} != $item->{bytes};
    $sessionsMatch = 0 if $item->{metricValues}->{sessions} != $item->{sessions};
    $packetsMatch = 0 if $item->{metricValues}->{packets} != $item->{packets};
    $sorted = 0 if defined $prev && $item->{value} > $prev;
    $prev = $item->{value};
}
ok($valuesMatch, "value is the bytes sort metric and matches the bytes agg");
ok($sessionsMatch, "metricValues.sessions matches the session count");
ok($packetsMatch, "metricValues.packets matches the packets agg");
ok($sorted, "multi-metric data is ranked by the sort metric descending");

# noValueTotals - the same values and counts, without each value's bytes and packets
$chunks = postSummary("/api/sessions/summary?date=-1", {
    noValueTotals => JSON::true,
    widgets => [ { id => 'wNoTotals', field => 'ip.src', length => 5, metrics => ['bytes', 'packets'], sortMetric => 'bytes' },
                 { id => 'wNoTotalsCount', field => 'protocols', length => 5 } ]
});
my $ntChunk = getChunk($chunks, 'wNoTotals');
eq_or_diff([map { [$_->{item}, $_->{sessions}, $_->{value}, $_->{metricValues}->{packets}] } @{$ntChunk->{data}}],
    [map { [$_->{item}, $_->{sessions}, $_->{value}, $_->{metricValues}->{packets}] } @{$mChunk->{data}}],
    "noValueTotals keeps the values, counts and metrics");
ok(!grep({ exists $_->{bytes} || exists $_->{packets} } (@{$ntChunk->{data}}, @{getChunk($chunks, 'wNoTotalsCount')->{data}})),
    "noValueTotals leaves out each value's bytes and packets");

# pair - the top source and destination pairs, each with its traffic each way and its first and last session
$chunks = postSummary("/api/sessions/summary?date=-1", {
    widgets => [ { id => 'wPair', field => 'ip.src', pair => 'ip.dst', length => 5 },
                 { id => 'wPairBad', field => 'ip.src', pair => 'ip.dst', length => 5, order => 'asc' } ]
});
my $pChunk = getChunk($chunks, 'wPair');
ok(defined $pChunk && @{$pChunk->{data}} == 5, "pair widget has 5 pairs");
my ($pairOk, $pairSorted, $pPrev) = (1, 1, undef);
foreach my $item (@{$pChunk->{data}}) {
    my $c = $item->{conversation};
    $pairOk = 0 if !defined $item->{pair} || !defined $c || $c->{firstSeen} > $c->{lastSeen} || $c->{packetsSrc} + $c->{packetsDst} < $item->{sessions};
    $pairSorted = 0 if defined $pPrev && $item->{sessions} > $pPrev;
    $pPrev = $item->{sessions};
}
ok($pairOk, "each pair has its second value, traffic each way and first and last seen in order");
ok($pairSorted, "pairs are ranked by sessions");
my $top = $pChunk->{data}->[0];
# only the total: a pair can have more sessions than one page of them
my $pairSessions = viewerGet("/sessions.json?date=-1&length=1&expression=" . uri_escape("ip.src == $top->{item} && ip.dst == $top->{pair}"));
is($pairSessions->{recordsFiltered}, $top->{sessions}, "the top pair's session count matches a search for it");
like(getChunk($chunks, 'wPairBad')->{error}, qr/ranks its pairs/, "a pair widget can't rank bottom first");

# the pairs' sums are searched last, for just the ones shown (past 109 pairs with
# them all): the same pairs and traffic either way, by sessions and by bytes
foreach my $metric ('sessions', 'bytes') {
    my @pairSpec = (field => 'ip.src', pair => 'ip.dst', metricType => $metric, metrics => ['sessions', 'bytes', 'packets'], sortMetric => $metric);
    my $body = to_json({ widgets => [ { id => 'wPairFew', length => 10, @pairSpec }, { id => 'wPairMany', length => 120, @pairSpec } ] });
    my $few = viewerPost("/api/sessions/summary?date=-1", $body);
    my $many = getChunk($few, 'wPairMany')->{data};
    is(scalar @{$many}, 120, "pairs by $metric: 120 of them");
    eq_or_diff(getChunk($few, 'wPairFew')->{data}, [@{$many}[0 .. 9]], "pairs by $metric: the first 10 match");
    eq_or_diff(getChunk(multiPost("/api/sessions/summary?date=-1", $body), 'wPairFew')->{data}, [@{$many}[0 .. 9]], "pairs by $metric: the multi viewer has the same");
}

# a boolean field's values are searched for as true and false, its buckets' keys are 1 and 0
foreach my $pair (['ip.src', 'tcp.synValidated'], ['tcp.synValidated', 'ip.src']) {
    my $body = to_json({ widgets => [ map { { id => "wBool$_", field => $pair->[0], pair => $pair->[1], length => $_ } } (5, 120) ] });
    my $bool = viewerPost("/api/sessions/summary?date=-1", $body);
    my $few = getChunk($bool, 'wBool5');
    is(scalar @{$few->{data} || []}, 5, "pairs of $pair->[0] and $pair->[1]: 5 of them");
    eq_or_diff($few->{data}, [@{getChunk($bool, 'wBool120')->{data} || []}[0 .. 4]], "pairs of $pair->[0] and $pair->[1]: the first 5 match");
    eq_or_diff(getChunk(multiPost("/api/sessions/summary?date=-1", $body), 'wBool5')->{data}, $few->{data}, "pairs of $pair->[0] and $pair->[1]: the multi viewer has the same");
}

# Bottom-N by metric - order=asc ranks ascending by the sort metric
$chunks = postSummary("/api/sessions/summary?date=-1", {
    widgets => [ { id => 'wBottom', field => 'ip.src', length => 5, order => 'asc', metrics => ['bytes'], sortMetric => 'bytes' } ]
});
my $bChunk = getChunk($chunks, 'wBottom');
ok(defined $bChunk && @{$bChunk->{data}} > 0, "bottom-N metric widget has data");
($sorted, $prev) = (1, undef);
foreach my $item (@{$bChunk->{data}}) {
    $sorted = 0 if defined $prev && $item->{value} < $prev;
    $prev = $item->{value};
}
ok($sorted, "bottom-N metric data is ranked ascending");

# Bottom-N by distinct values (the dashboards' rarest): each value's whole
# count, as every value's widget (all of them, so exact) has it, and none
# lower left out. TCP only, all of the test data has about 1000 sources
$chunks = postSummary("/api/sessions/summary?date=-1&expression=" . uri_escape("ip.protocol == tcp"), {
    widgets => [ { id => 'wRarest', field => 'ip.src', length => 5, order => 'asc', metrics => ['sessions', 'ip.dst'], sortMetric => 'ip.dst', metricType => 'ip.dst', metricAgg => 'cardinality' },
                 { id => 'wRareAll', field => 'ip.src', length => 1000, order => 'desc', metrics => ['sessions', 'ip.dst'], sortMetric => 'ip.dst', metricType => 'ip.dst', metricAgg => 'cardinality' } ]
});
my %rareAll = map { $_->{item} => $_->{value} } @{getChunk($chunks, 'wRareAll')->{data}};
my @rarest = @{getChunk($chunks, 'wRarest')->{data}};
is(scalar @rarest, 5, "bottom-N by distinct values has 5 values");
is_deeply([map { $_->{value} } @rarest], [map { $rareAll{$_->{item}} } @rarest], "bottom-N by distinct values has each value's whole count");
my %inRarest = map { $_->{item} => 1 } @rarest;
ok(!grep({ !$inRarest{$_} && $rareAll{$_} < $rarest[-1]->{value} } keys %rareAll), "bottom-N by distinct values leaves no lower value out");

# the default order of widgets without one comes from the query, like the
# default length (a GET's, or a POST url's: the body is merged into the query)
my $qOrder = viewerPost("/api/sessions/summary?date=-1&order=asc&length=3", to_json({ fields => 'ip.src' }));
my $qChunk = getChunk($qOrder, 'w0');
ok(defined $qChunk && @{$qChunk->{data}} > 0 && @{$qChunk->{data}} <= 3, "query order: the legacy fields widget takes the query length");
is($qChunk->{order}, 'asc', "query order: order=asc in the url is the widget's order");
($sorted, $prev) = (1, undef);
foreach my $item (@{$qChunk->{data}}) {
    $sorted = 0 if defined $prev && $item->{sessions} < $prev;
    $prev = $item->{sessions};
}
ok($sorted, "query order: order=asc in the url ranks ascending");

# metricAgg - max/avg/cardinality replace the per-bucket sum
$chunks = postSummary("/api/sessions/summary?date=-1", {
    widgets => [
        { id => 'wSum', field => 'ip.src', length => 5, metricType => 'bytes', metricAgg => 'sum' },
        { id => 'wMax', field => 'ip.src', length => 5, metricType => 'bytes', metricAgg => 'max' },
        { id => 'wAvg', field => 'ip.src', length => 5, metricType => 'bytes', metricAgg => 'avg' },
        { id => 'wCard', field => 'ip.src', length => 5, metricType => 'ip.dst', metricAgg => 'cardinality' },
        { id => 'wBadAgg', field => 'ip.src', length => 5, metricType => 'bytes', metricAgg => 'nope' }
    ]
});
my $sumChunk = getChunk($chunks, 'wSum');
my $maxChunk = getChunk($chunks, 'wMax');
my $avgChunk = getChunk($chunks, 'wAvg');
my $cardChunk = getChunk($chunks, 'wCard');
my $badAggChunk = getChunk($chunks, 'wBadAgg');
is($sumChunk->{metricAgg}, 'sum', "sum metricAgg is echoed");
is($maxChunk->{metricAgg}, 'max', "max metricAgg is echoed");
is($cardChunk->{metricAgg}, 'cardinality', "cardinality metricAgg is echoed");
is($badAggChunk->{metricAgg}, 'sum', "an unknown metricAgg falls back to sum");
my %sumByIp = map { $_->{item} => $_ } @{$sumChunk->{data}};
my ($maxOk, $avgOk) = (1, 1);
foreach my $item (@{$maxChunk->{data}}) {
    my $sum = $sumByIp{$item->{item}};
    next unless defined $sum;
    $maxOk = 0 if $item->{value} > $sum->{value} || $item->{value} <= 0;
    $maxOk = 0 if $item->{sessions} == 1 && $item->{value} != $sum->{value};
}
ok($maxOk, "max of bytes per value is at most its sum and equals it for single-session values");
foreach my $item (@{$avgChunk->{data}}) {
    my $sum = $sumByIp{$item->{item}};
    next unless defined $sum;
    $avgOk = 0 if abs($item->{value} * $item->{sessions} - $sum->{value}) > 0.01 * $sum->{value} + 1;
}
ok($avgOk, "avg of bytes per value times its session count matches its sum");
ok(@{$cardChunk->{data}} > 0, "cardinality widget has data");
my $cardOk = 1;
foreach my $item (@{$cardChunk->{data}}) {
    $cardOk = 0 if $item->{value} < 1 || $item->{value} > $item->{sessions};
    $cardOk = 0 if $item->{metricValues}->{'ip.dst'} != $item->{value};
}
ok($cardOk, "unique destination count per source is between 1 and its session count");
is($sumByIp{$sumChunk->{data}->[0]->{item}}->{value}, $sumChunk->{data}->[0]->{metricValues}->{bytes}, "sum value matches metricValues");

# a range control's bounds: a numeric field's smallest and largest value over
# the whole result set, and narrowed by a range filter
$chunks = postSummary("/api/sessions/summary?date=-1", {
    widgets => [
        { id => 'wLo', total => JSON::true, metricType => 'port.dst', metricAgg => 'min' },
        { id => 'wHi', total => JSON::true, metricType => 'port.dst', metricAgg => 'max' },
        { id => 'wInLo', total => JSON::true, metricType => 'port.dst', metricAgg => 'min', expression => 'port.dst >= 80 && port.dst <= 443' },
        { id => 'wInHi', total => JSON::true, metricType => 'port.dst', metricAgg => 'max', expression => 'port.dst >= 80 && port.dst <= 443' }
    ]
});
my ($lo, $hi) = map { getChunk($chunks, $_)->{data}->[0]->{value} } qw(wLo wHi);
ok(defined $lo && defined $hi && $lo <= $hi && $hi > 443, "port.dst min and max bound the range slider");
my ($inLo, $inHi) = map { getChunk($chunks, $_)->{data}->[0]->{value} } qw(wInLo wInHi);
ok($inLo >= 80 && $inHi <= 443 && $inLo <= $inHi, "a range filter keeps the bounds inside it");

# percentiles - p50/p95 of each value's bytes ranks and fills the values;
# every backend agrees on a single session's (it is that session's bytes)
my $pctBody = to_json({
    widgets => [
        { id => 'wP50', field => 'ip.src', length => 5, metricType => 'bytes', metricAgg => 'p50' },
        { id => 'wP95', field => 'ip.src', length => 5, metricType => 'bytes', metricAgg => 'p95' },
        { id => 'wP95All', field => 'ip.src', length => 1000, metricType => 'bytes', metricAgg => 'p95' },
        { id => 'wPMax', field => 'ip.src', length => 1000, metricType => 'bytes', metricAgg => 'max' },
        { id => 'wPTotal', total => JSON::true, metricType => 'bytes', metricAgg => 'p50' }
    ]
});
# TCP only, all of the test data has about 1000 sources
$chunks = viewerPost("/api/sessions/summary?date=-1&expression=" . uri_escape("ip.protocol == tcp"), $pctBody);
my $p50Chunk = getChunk($chunks, 'wP50');
my $p95Chunk = getChunk($chunks, 'wP95');
my %maxByIp = map { $_->{item} => $_->{value} } @{getChunk($chunks, 'wPMax')->{data}};
is($p95Chunk->{metricAgg}, 'p95', "p95 metricAgg is echoed");
ok(!$p95Chunk->{error} && @{$p95Chunk->{data}} == 5, "p95 widget has 5 values");
($sorted, $prev) = (1, undef);
my ($pctOk, $singleOk, $singles) = (1, 1, 0);
foreach my $item (@{$p95Chunk->{data}}) {
    $sorted = 0 if defined $prev && $item->{value} > $prev;
    $prev = $item->{value};
    my $max = $maxByIp{$item->{item}};
    $pctOk = 0 if !defined $max || $item->{value} < 0 || $item->{value} > $max * 1.000001 + 0.5;
    $pctOk = 0 if $item->{metricValues}->{bytes} != $item->{value};
    if ($item->{sessions} == 1) { $singles++; $singleOk = 0 if abs($item->{value} - $max) > $max * 0.000001 + 0.5; }
}
ok($sorted, "p95 widget is ranked by its p95 descending");
# a percentile ranks the 1000 values with the most sessions: with fewer values
# than that every one is ranked, and nothing says the ranking was cut short
my @p95All = @{getChunk($chunks, 'wP95All')->{data}};
eq_or_diff([map { [$_->{item}, $_->{value}] } @{$p95Chunk->{data}}], [map { [$_->{item}, $_->{value}] } @p95All[0 .. 4]], "the top 5 by p95 are the first 5 of every value ranked");
ok(@p95All > 5 && @p95All < 1000 && !exists $p95Chunk->{rankedAmong} && !exists getChunk($chunks, 'wP95All')->{rankedAmong}, "no rankedAmong when every value was ranked");
ok($pctOk, "each value's p95 of bytes is between 0 and its max");
ok($singleOk, "a single session value's p95 is its bytes");
my %p95ByIp = map { $_->{item} => $_->{value} } @{$p95Chunk->{data}};
my $orderOk = 1;
foreach my $item (@{$p50Chunk->{data}}) {
    next unless defined $p95ByIp{$item->{item}};
    $orderOk = 0 if $item->{value} > $p95ByIp{$item->{item}} * 1.000001 + 0.5;
}
ok($orderOk, "each value's median is at most its p95");
cmp_ok(getChunk($chunks, 'wPTotal')->{data}->[0]->{value}, '>', 0, "the median bytes over every session is above 0");
# a multi viewer can't combine the clusters' percentiles
my $mchunks = multiPost("/api/sessions/summary?date=-1", $pctBody);
is(getChunk($mchunks, 'wP95')->{error}, 'Percentiles are not supported across clusters', "multi viewer refuses a percentile widget");
ok(!getChunk($mchunks, 'wPMax')->{error}, "multi viewer still answers the max widget beside it");

# box - the spread of the metric over each value's sessions: in order, out to
# the min and max widgets' extremes, a single session's all its bytes; ranked
# by sessions or by an aggregation of the metric, only for a numeric metric
my $boxBody = to_json({
    widgets => [
        { id => 'wBox', field => 'ip.src', length => 5, metricType => 'bytes', metrics => ['bytes'], sortMetric => 'sessions', box => JSON::true },
        { id => 'wBoxFew', field => 'ip.src', length => 5, order => 'asc', metricType => 'bytes', metrics => ['bytes'], sortMetric => 'sessions', box => JSON::true },
        { id => 'wBoxMed', field => 'ip.src', length => 5, metricType => 'bytes', metrics => ['bytes'], sortMetric => 'bytes', metricAgg => 'p50', box => JSON::true },
        { id => 'wBoxMin', field => 'ip.src', length => 5, metricType => 'bytes', metrics => ['bytes'], sortMetric => 'sessions', metricAgg => 'min' },
        { id => 'wBoxMax', field => 'ip.src', length => 5, metricType => 'bytes', metrics => ['bytes'], sortMetric => 'sessions', metricAgg => 'max' },
        { id => 'wBoxText', field => 'ip.src', length => 5, metricType => 'ip.dst', metrics => ['ip.dst'], metricAgg => 'cardinality', box => JSON::true },
        { id => 'wNoBox', field => 'ip.src', length => 5, metricType => 'bytes' }
    ]
});
$chunks = viewerPost("/api/sessions/summary?date=-1", $boxBody);
my $boxChunk = getChunk($chunks, 'wBox');
# the min and max widgets are ranked as the box is: over many indices the
# database's top values are each shard's own top ones, so a value's sessions
# are only the same ones in a search that ranks the same way
my %boxMinByIp = map { $_->{item} => $_->{metricValues}->{bytes} } @{getChunk($chunks, 'wBoxMin')->{data}};
my %boxMaxByIp = map { $_->{item} => $_->{metricValues}->{bytes} } @{getChunk($chunks, 'wBoxMax')->{data}};
ok(!$boxChunk->{error} && @{$boxChunk->{data}} == 5, "box widget has 5 values");
my ($boxInOrder, $boxExtremes, $boxCount, $boxSingle) = (1, 1, 1, 1);
($sorted, $prev) = (1, undef);
foreach my $item (@{$boxChunk->{data}}) {
    my $b = $item->{box};
    $sorted = 0 if defined $prev && $item->{sessions} > $prev;
    $prev = $item->{sessions};
    $boxInOrder = 0 if $b->{min} > $b->{q1} + 0.5 || $b->{q1} > $b->{median} + 0.5 || $b->{median} > $b->{q3} + 0.5 || $b->{q3} > $b->{max} + 0.5 ||
                       $b->{mean} < $b->{min} - 0.5 || $b->{mean} > $b->{max} + 0.5;
    $boxExtremes = 0 if !defined $boxMinByIp{$item->{item}} || $b->{min} != $boxMinByIp{$item->{item}} || $b->{max} != $boxMaxByIp{$item->{item}};
    $boxCount = 0 if $b->{count} != $item->{sessions};
}
# the values with the fewest sessions, so some have just the one
my $boxSingles = 0;
foreach my $item (@{getChunk($chunks, 'wBoxFew')->{data}}) {
    next if $item->{sessions} != 1;
    my $b = $item->{box};
    $boxSingles++;
    $boxSingle = 0 if $b->{count} != 1 || $b->{min} != $b->{max} || $b->{q1} != $b->{max} || $b->{median} != $b->{max} || $b->{q3} != $b->{max} || $b->{mean} != $b->{max};
}
ok($sorted, "box widget is ranked by sessions descending");
ok($boxInOrder, "each box runs min <= q1 <= median <= q3 <= max with the mean inside");
ok($boxExtremes, "each box's extremes are its value's min and max bytes");
ok($boxCount, "each box counts one bytes value per session");
ok($boxSingles > 0 && $boxSingle, "a single session's box is all its bytes");
my ($medSorted, $medIsBox) = (1, 1);
$prev = undef;
foreach my $item (@{getChunk($chunks, 'wBoxMed')->{data}}) {
    $medSorted = 0 if defined $prev && $item->{value} > $prev;
    $prev = $item->{value};
    $medIsBox = 0 if abs($item->{box}->{median} - $item->{value}) > $item->{value} * 0.000001 + 0.5;
}
ok($medSorted && $medIsBox, "a box widget ranked by its median sorts by the box's median");
ok(!exists getChunk($chunks, 'wBoxText')->{data}->[0]->{box}, "a box of a unique count has no spread");
ok(!exists getChunk($chunks, 'wNoBox')->{data}->[0]->{box}, "no box without box");
is(getChunk(multiPost("/api/sessions/summary?date=-1", $boxBody), 'wBox')->{error}, 'Percentiles are not supported across clusters', "multi viewer refuses a box widget");

# a box ranked by a percentile of its own metric shares the one digest with
# its quartiles: ranked by the p95, which sits between the box's q3 and max;
# one session's p95 and box are exactly its bytes on every backend (an HDR
# digest is clamped to the bucket's min and max)
my $singleExp = '(file=*/pcap/socks-http-example.pcap||file=*/pcap/socks-http-pass.pcap||file=*/pcap/socks-https-example.pcap||file=*/pcap/socks5-http-302.pcap||file=*/pcap/socks5-rdp.pcap||file=*/pcap/socks5-reverse.pcap||file=*/pcap/socks5-smtp-503.pcap||file=*/pcap/modbus.pcap) && ip.src == 10.1.1.234';
$chunks = viewerPost("/api/sessions/summary?date=-1", to_json({
    widgets => [
        { id => 'wBoxP95', field => 'ip.src', length => 5, metricType => 'bytes', metrics => ['bytes'], sortMetric => 'bytes', metricAgg => 'p95', box => JSON::true },
        { id => 'wBoxP95Asc', field => 'ip.src', length => 5, order => 'asc', metricType => 'bytes', metrics => ['bytes'], sortMetric => 'bytes', metricAgg => 'p95', box => JSON::true },
        { id => 'wBoxP95One', field => 'ip.src', length => 5, metricType => 'bytes', metrics => ['bytes'], sortMetric => 'bytes', metricAgg => 'p95', box => JSON::true, expression => $singleExp },
        { id => 'wP95One', total => JSON::true, metricType => 'bytes', metricAgg => 'p95', expression => $singleExp }
    ]
}));
my ($p95Sorted, $p95InBox) = (1, 1);
$prev = undef;
foreach my $item (@{getChunk($chunks, 'wBoxP95')->{data}}) {
    my $b = $item->{box};
    $p95Sorted = 0 if defined $prev && $item->{value} > $prev;
    $prev = $item->{value};
    $p95InBox = 0 if $item->{value} < $b->{q3} - 0.5 || $item->{value} > $b->{max} + 0.5 ||
                     $b->{min} > $b->{q1} + 0.5 || $b->{q1} > $b->{median} + 0.5 || $b->{median} > $b->{q3} + 0.5;
}
ok(@{getChunk($chunks, 'wBoxP95')->{data}} == 5 && $p95Sorted, "a box widget ranked by its p95 sorts by it");
ok($p95InBox, "its p95 is between the box's q3 and max, the box in order");
my $p95AscSorted = 1;
$prev = undef;
foreach my $item (@{getChunk($chunks, 'wBoxP95Asc')->{data}}) {
    $p95AscSorted = 0 if defined $prev && $item->{value} < $prev;
    $prev = $item->{value};
}
ok(@{getChunk($chunks, 'wBoxP95Asc')->{data}} == 5 && $p95AscSorted, "a box widget ranked by its p95 ascending sorts by it");
eq_or_diff([map { [$_->{item}, $_->{sessions}, $_->{value}, @{$_->{box}}{qw(min q1 median q3 max)}] } @{getChunk($chunks, 'wBoxP95One')->{data}}],
    [['10.1.1.234', 1, 104190, 104190, 104190, 104190, 104190, 104190]], "a single session's p95 and box are exactly its bytes");
is(getChunk($chunks, 'wP95One')->{data}->[0]->{value}, 104190, "a single session's p95 over the whole search is exactly its bytes");

# the widget searches run a few at a time and stream as they finish: every
# widget comes back once, after the stats chunk and before the terminator
my @manyIds = map { "wMany$_" } (1..12);
$chunks = viewerPost("/api/sessions/summary?date=-1", to_json({
    widgets => [map { { id => $_, field => ($_ =~ /[02468]$/ ? 'protocols' : 'ip.src'), length => 3 } } @manyIds]
}));
ok(exists $chunks->[0]->{sessions}, "a many widget response starts with the stats chunk");
is(scalar(keys %{$chunks->[-1]}), 0, "and ends with the terminator");
eq_or_diff([sort map { $_->{id} } grep { $_->{id} } @{$chunks}], [sort @manyIds], "every widget of a many widget request comes back once");
ok((grep { $_->{id} && @{$_->{data}} > 0 && !$_->{error} } @{$chunks}) == 12, "and each has data");

# splitField - each value carries its top sub-values with the same metric
$chunks = postSummary("/api/sessions/summary?date=-1", {
    widgets => [
        { id => 'wSplit', field => 'ip.src', length => 5, splitField => 'protocols', splitLength => 3 },
        { id => 'wSplitBytes', field => 'ip.src', length => 5, metricType => 'bytes', splitField => 'protocols', splitLength => 2 },
        { id => 'wNoSplit', field => 'ip.src', length => 5 },
        { id => 'wBadSplit', field => 'ip.src', length => 5, splitField => 'no.such.field' }
    ]
});
my $splitChunk = getChunk($chunks, 'wSplit');
my $splitBytesChunk = getChunk($chunks, 'wSplitBytes');
my $noSplitChunk = getChunk($chunks, 'wNoSplit');
my $badSplitChunk = getChunk($chunks, 'wBadSplit');
ok(@{$splitChunk->{data}} > 0, "split widget has data");
ok(!exists $noSplitChunk->{data}->[0]->{split}, "no split array without splitField");
ok(exists $badSplitChunk->{error}, "unknown splitField returns a per-widget error");
like($badSplitChunk->{error}, qr/no\.such\.field/, "unknown splitField error names the split field");
my ($splitShape, $splitLen, $splitSum, $splitSorted) = (1, 1, 1, 1);
foreach my $item (@{$splitChunk->{data}}) {
    $splitShape = 0 unless ref($item->{split}) eq 'ARRAY' && @{$item->{split}} > 0;
    $splitLen = 0 if @{$item->{split}} > 3;
    my $prev;
    foreach my $sub (@{$item->{split}}) {
        $splitShape = 0 unless exists $sub->{item} && exists $sub->{sessions} && exists $sub->{value} && exists $sub->{metricValues};
        $splitSum = 0 if $sub->{sessions} > $item->{sessions} || $sub->{value} != $sub->{sessions};
        $splitSorted = 0 if defined $prev && $sub->{value} > $prev;
        $prev = $sub->{value};
    }
}
ok($splitShape, "each split entry carries item/sessions/value/metricValues");
ok($splitLen, "split is capped at splitLength");
ok($splitSum, "a split entry never exceeds its parent and its value is the session count");
ok($splitSorted, "split entries are ranked by value descending");
my ($bytesSplitOk, $bytesSplitLen) = (1, 1);
foreach my $item (@{$splitBytesChunk->{data}}) {
    $bytesSplitLen = 0 if @{$item->{split}} > 2;
    foreach my $sub (@{$item->{split}}) {
        $bytesSplitOk = 0 if $sub->{value} != $sub->{metricValues}->{bytes} || $sub->{value} > $item->{value};
    }
}
ok($bytesSplitOk, "split entries carry the bytes metric when the widget has one");
ok($bytesSplitLen, "bytes split is capped at its splitLength");

# other - what falls outside the top N, only for a count or a summed metric
$chunks = postSummary("/api/sessions/summary?date=-1", {
    widgets => [
        { id => 'wOther', field => 'ip.src', length => 3, other => JSON::true },
        { id => 'wOtherBytes', field => 'ip.src', length => 3, metricType => 'bytes', other => JSON::true },
        { id => 'wOtherAvg', field => 'ip.src', length => 3, metricType => 'bytes', metricAgg => 'avg', other => JSON::true },
        { id => 'wNoOther', field => 'ip.src', length => 3 },
        { id => 'wAll', total => JSON::true, metricType => 'bytes', expression => 'ip.src == EXISTS!' }
    ]
});
my $otherChunk = getChunk($chunks, 'wOther');
my $otherBytesChunk = getChunk($chunks, 'wOtherBytes');
$allChunk = getChunk($chunks, 'wAll');
my ($topSessions, $topBytes) = (0, 0);
$topSessions += $_->{sessions} foreach @{$otherChunk->{data}};
$topBytes += $_->{value} foreach @{$otherBytesChunk->{data}};
cmp_ok($otherChunk->{other}->{sessions}, '>', 0, "other has sessions");
is($otherChunk->{other}->{sessions} + $topSessions, $allChunk->{data}->[0]->{sessions}, "other plus the top N sessions is every session with the field");
is($otherChunk->{other}->{value}, $otherChunk->{other}->{sessions}, "a count's other value is its sessions");
is($otherBytesChunk->{other}->{value} + $topBytes, $allChunk->{data}->[0]->{value}, "other plus the top N bytes is the bytes of every session with the field");
ok(!exists getChunk($chunks, 'wOtherAvg')->{other}, "an average has no other");
ok(!exists getChunk($chunks, 'wNoOther')->{other}, "no other unless asked for");

# other - nothing left over, a local filter, a bottom N, and the aggregations
# and widgets it doesn't apply to
$chunks = postSummary("/api/sessions/summary?date=-1", {
    widgets => [
        { id => 'wOtherNone', field => 'ip.protocol', length => 100, other => JSON::true },
        { id => 'wOtherExp', field => 'ip.src', length => 2, other => JSON::true, expression => 'port.dst == 80' },
        { id => 'wOtherExpAll', total => JSON::true, expression => 'port.dst == 80 && ip.src == EXISTS!' },
        { id => 'wOtherAsc', field => 'ip.dst', length => 3, order => 'asc', other => 'true' },
        { id => 'wOtherAscAll', total => JSON::true, expression => 'ip.dst == EXISTS!' },
        { id => 'wOtherMax', field => 'ip.src', length => 3, metricType => 'bytes', metricAgg => 'max', other => JSON::true },
        { id => 'wOtherCard', field => 'ip.src', length => 3, metricType => 'ip.dst', metricAgg => 'cardinality', other => JSON::true },
        { id => 'wOtherTotal', total => JSON::true, other => JSON::true },
        { id => 'wOtherIp', field => 'ip', length => 3, other => JSON::true },
        { id => 'wOtherCountAvg', field => 'ip.src', length => 3, metricAgg => 'avg', other => JSON::true }
    ]
});
my $chunkSessions = sub { my $total = 0; $total += $_->{sessions} foreach @{$_[0]->{data}}; return $total; };
my $otherExpChunk = getChunk($chunks, 'wOtherExp');
my $otherAscChunk = getChunk($chunks, 'wOtherAsc');
eq_or_diff(getChunk($chunks, 'wOtherNone')->{other}, { sessions => 0, value => 0 }, "other is empty when the top N is every value");
is($otherExpChunk->{other}->{sessions} + $chunkSessions->($otherExpChunk), getChunk($chunks, 'wOtherExpAll')->{data}->[0]->{sessions},
    "other honors the widget's local filter");
is($otherAscChunk->{other}->{sessions} + $chunkSessions->($otherAscChunk), getChunk($chunks, 'wOtherAscAll')->{data}->[0]->{sessions},
    "other of a bottom N is everything above it");
ok(!exists getChunk($chunks, 'wOtherMax')->{other}, "a max has no other");
ok(!exists getChunk($chunks, 'wOtherCard')->{other}, "a unique count has no other");
ok(!exists getChunk($chunks, 'wOtherTotal')->{other}, "a whole result set widget has no other");
ok(!exists getChunk($chunks, 'wOtherIp')->{other}, "a script field has no other");
cmp_ok(getChunk($chunks, 'wOtherCountAvg')->{other}->{sessions}, '>', 0, "a count has an other whatever aggregation the widget carries");

# other - a summed metric's other is its total less the top N when the widget
# also has a split field or groups the values into ranges
$chunks = postSummary("/api/sessions/summary?date=-1", {
    widgets => [
        { id => 'wOtherSplit', field => 'ip.src', length => 3, metricType => 'bytes', splitField => 'protocols', splitLength => 2, other => JSON::true },
        { id => 'wOtherRange', field => 'port.dst', length => 3, metricType => 'bytes', bucketInterval => 1024, other => JSON::true },
        { id => 'wOtherRangeCount', field => 'port.dst', length => 3, bucketInterval => 1024, other => JSON::true },
        { id => 'wAllSrc', total => JSON::true, metricType => 'bytes', expression => 'ip.src == EXISTS!' },
        { id => 'wAllPort', total => JSON::true, metricType => 'bytes', expression => 'port.dst == EXISTS!' }
    ]
});
my $chunkValue = sub { my $total = 0; $total += $_->{value} foreach @{$_[0]->{data}}; return $total; };
my $otherSplitChunk = getChunk($chunks, 'wOtherSplit');
my $otherRangeChunk = getChunk($chunks, 'wOtherRange');
my $otherRangeCountChunk = getChunk($chunks, 'wOtherRangeCount');
ok(exists $otherSplitChunk->{data}->[0]->{split}, "a split widget asking for other still carries its split");
is($otherSplitChunk->{other}->{value} + $chunkValue->($otherSplitChunk), getChunk($chunks, 'wAllSrc')->{data}->[0]->{value},
    "other plus the top N bytes of a split widget is the bytes of every session with the field");
is(scalar(@{$otherRangeChunk->{data}}), 3, "a range widget asking for other is cut to its top N");
like($otherRangeChunk->{data}->[0]->{item}, qr/^\d+-\d+$/, "a range widget asking for other still lists ranges");
cmp_ok($otherRangeChunk->{other}->{sessions}, '>', 0, "the ranges past the top N are the other");
is($otherRangeChunk->{other}->{value} + $chunkValue->($otherRangeChunk), getChunk($chunks, 'wAllPort')->{data}->[0]->{value},
    "other plus the top N bytes of a range widget is the bytes of every session with the field");
is($otherRangeCountChunk->{other}->{sessions} + $chunkSessions->($otherRangeCountChunk), getChunk($chunks, 'wAllPort')->{data}->[0]->{sessions},
    "other plus the top N sessions of a range widget is every session with the field");

# a bucket width that would make more ranges than the field's span allows
# (10000) fails the widget rather than building them all
$chunks = postSummary("/api/sessions/summary?date=-1", {
    widgets => [
        { id => 'wTooNarrow', field => 'port.dst', length => 3, bucketInterval => 1 }
    ]
});
like(getChunk($chunks, 'wTooNarrow')->{error}, qr/more than 10000 ranges/, "a bucket width making too many ranges is a widget error");

# Bottom-N bars are still split by their most common sub-values, and both
# unknown fields are named when the field and the split field are bad
$chunks = postSummary("/api/sessions/summary?date=-1", {
    widgets => [
        { id => 'wAscSplit', field => 'ip.src', length => 5, order => 'asc', splitField => 'protocols', splitLength => 2 },
        { id => 'wBothBad', field => 'no.such.field', splitField => 'no.such.split' }
    ]
});
my $ascSplitChunk = getChunk($chunks, 'wAscSplit');
my $bothBadChunk = getChunk($chunks, 'wBothBad');
ok(@{$ascSplitChunk->{data}} > 0, "bottom-N split widget has data");
my ($ascOk, $splitDescOk) = (1, 1);
$prev = undef;
foreach my $item (@{$ascSplitChunk->{data}}) {
    $ascOk = 0 if defined $prev && $item->{value} < $prev;
    $prev = $item->{value};
    my $sprev;
    foreach my $sub (@{$item->{split}}) {
        $splitDescOk = 0 if defined $sprev && $sub->{value} > $sprev;
        $sprev = $sub->{value};
    }
}
ok($ascOk, "bottom-N bars are ranked ascending");
ok($splitDescOk, "bottom-N bars are split by their top sub-values (descending)");
like($bothBadChunk->{error}, qr/no\.such\.field/, "error names the unknown field");
like($bothBadChunk->{error}, qr/no\.such\.split/, "error names the unknown split field too");

# total - the metrics over the whole result set as a single item
$chunks = postSummary("/api/sessions/summary?date=-1", {
    widgets => [
        { id => 'wTotal', total => JSON::true },
        { id => 'wTotalBytes', total => JSON::true, metricType => 'bytes' },
        { id => 'wTotalMax', total => JSON::true, metricType => 'bytes', metricAgg => 'max' },
        { id => 'wTotalUniq', total => JSON::true, metricType => 'ip.src', metricAgg => 'cardinality' },
        { id => 'wTotalLocal', total => JSON::true, expression => 'file=*/bigendian.pcap' }
    ]
});
my $stats = $chunks->[0];
my $totalChunk = getChunk($chunks, 'wTotal');
my $totalBytesChunk = getChunk($chunks, 'wTotalBytes');
my $totalMaxChunk = getChunk($chunks, 'wTotalMax');
my $totalUniqChunk = getChunk($chunks, 'wTotalUniq');
my $totalLocalChunk = getChunk($chunks, 'wTotalLocal');
is(scalar(@{$totalChunk->{data}}), 1, "total widget returns a single item");
is($totalChunk->{data}->[0]->{sessions}, $stats->{sessions}, "total sessions matches the stats chunk");
is($totalChunk->{data}->[0]->{value}, $stats->{sessions}, "total value defaults to the session count");
is($totalBytesChunk->{data}->[0]->{value}, $stats->{bytes}, "total bytes sum matches the stats chunk");
is($totalBytesChunk->{data}->[0]->{metricValues}->{bytes}, $stats->{bytes}, "total metricValues.bytes matches the stats chunk");
cmp_ok($totalMaxChunk->{data}->[0]->{value}, '<=', $stats->{bytes}, "total max bytes is at most the bytes sum");
cmp_ok($totalMaxChunk->{data}->[0]->{value}, '>', 0, "total max bytes is positive");
cmp_ok($totalUniqChunk->{data}->[0]->{value}, '>', 1, "total unique source ips is more than one");
cmp_ok($totalUniqChunk->{data}->[0]->{value}, '<=', $stats->{sessions}, "total unique source ips is at most the session count");
is($totalLocalChunk->{data}->[0]->{sessions}, 1, "total honors the widget's local expression");

# Unknown field - per-widget error chunk, later widgets still return data
$chunks = postSummary("/api/sessions/summary?date=-1", {
    widgets => [
        { id => 'wBad', field => 'no.such.field' },
        { id => 'wGood', field => 'protocols' }
    ]
});
my $badChunk = getChunk($chunks, 'wBad');
my $goodChunk = getChunk($chunks, 'wGood');
ok(defined $badChunk && exists $badChunk->{error}, "unknown widget field returns a per-widget error chunk");
like($badChunk->{error}, qr/Unknown field/, "unknown field error names the problem");
ok(defined $goodChunk && @{$goodChunk->{data}} > 0, "widgets after an unknown-field widget still return data");

# Twins: the same widget asked for twice (a ${var} widget with nothing picked
# is its unfiltered twin) is searched once, each id getting the chunk, the copy
# marked shared
$chunks = postSummary("/api/sessions/summary?date=-1", {
    noStats => JSON::true,
    widgets => [
        { id => 'wTwinA', field => 'ip.dst:port', length => 5, metrics => ['sessions', 'bytes'] },
        { id => 'wTwinB', field => 'ip.dst:port', length => 5, metrics => ['sessions', 'bytes'] },
        { id => 'wTwinOther', field => 'ip.dst:port', length => 4, metrics => ['sessions', 'bytes'] }
    ]
});
my %twinA = %{getChunk($chunks, 'wTwinA')};
my %twinB = %{getChunk($chunks, 'wTwinB')};
ok(!exists $twinA{shared} && $twinB{shared}, "a twin's copy is marked shared, the searched one isn't");
delete $twinA{id}; delete $twinB{id}; delete $twinB{shared};
eq_or_diff(\%twinB, \%twinA, "twins get the same chunk");
ok(!exists getChunk($chunks, 'wTwinOther')->{shared}, "a widget that differs is searched itself");

# Top IPs (the ip field: each session under both its addresses) are each
# value's exact total of the sessions with it on either side, and its metric
# over them, whatever the ranking
my %ipWidgets = (
    wIpCount => { length => 5 },
    wIpBytes => { length => 3, metricType => 'bytes' },
    wIpAvg => { length => 3, metricType => 'bytes', metricAgg => 'avg' }
);
$chunks = postSummary("/api/sessions/summary?date=-1", {
    noStats => JSON::true,
    widgets => [map { { id => $_, field => 'ip', %{$ipWidgets{$_}} } } sort keys %ipWidgets]
});
my %ipTop = map { $_ => getChunk($chunks, $_)->{data} } keys %ipWidgets;
my @ipSessions = map { $_->{sessions} } @{$ipTop{wIpCount}};
eq_or_diff(\@ipSessions, [sort { $b <=> $a } @ipSessions], "top IPs are ranked by their session count");
my @ipChecks;
foreach my $id (sort keys %ipWidgets) {
    foreach my $row (@{$ipTop{$id}}) {
        push @ipChecks, { id => $id, item => $row->{item}, sessions => $row->{sessions}, value => $row->{value},
            total => { id => "t" . scalar(@ipChecks), total => JSON::true, expression => "ip.src == $row->{item} || ip.dst == $row->{item}", %{$ipWidgets{$id}}{qw(metricType metricAgg)} } };
    }
}
delete $_->{total}->{length} foreach @ipChecks;
$_->{total}->{metricType} //= 'sessions' foreach @ipChecks;
delete $_->{total}->{metricAgg} foreach grep { !defined $_->{total}->{metricAgg} } @ipChecks;
$chunks = postSummary("/api/sessions/summary?date=-1", { noStats => JSON::true, widgets => [map { $_->{total} } @ipChecks] });
foreach my $check (@ipChecks) {
    my $exact = getChunk($chunks, $check->{total}->{id})->{data}->[0];
    is($check->{sessions}, $exact->{sessions}, "$check->{id} $check->{item}: sessions on either side");
    if ($check->{id} ne 'wIpCount') {
        cmp_ok(abs($check->{value} - $exact->{value}), '<', 1e-6, "$check->{id} $check->{item}: the metric over them");
    }
}

# ip.srcdst (Src or Dst IP) is what a widget's ip counts, and searching it
# finds just the sessions a value's bar counts (ip itself searches every IP field)
$chunks = postSummary("/api/sessions/summary?date=-1", {
    noStats => JSON::true,
    widgets => [
        { id => 'wIpOld', field => 'ip', length => 5 },
        { id => 'wIpSrcDst', field => 'ip.srcdst', length => 5 }
    ]
});
my $srcDstTop = getChunk($chunks, 'wIpSrcDst')->{data};
eq_or_diff($srcDstTop, getChunk($chunks, 'wIpOld')->{data}, "ip.srcdst counts what a widget's ip does");
$chunks = postSummary("/api/sessions/summary?date=-1", {
    noStats => JSON::true,
    widgets => [map { { id => "s$_", total => JSON::true, expression => "ip.srcdst == $srcDstTop->[$_]->{item}" } } 0..1]
});
is(getChunk($chunks, "s$_")->{data}->[0]->{sessions}, $srcDstTop->[$_]->{sessions}, "searching ip.srcdst == $srcDstTop->[$_]->{item} finds its bar's sessions") foreach 0..1;
my $srcDstField = viewerGet("/api/fields?array=true");
ok((grep { $_->{exp} eq 'ip.srcdst' && $_->{friendlyName} eq 'Src or Dst IP' } @{$srcDstField}), "ip.srcdst is a field");

# A total widget is the whole result set's totals, whatever field it carries
$chunks = postSummary("/api/sessions/summary?date=-1", {
    noStats => JSON::true,
    widgets => [
        { id => 'tAll', total => JSON::true, metricType => 'bytes' },
        { id => 'tIp', total => JSON::true, field => 'ip', metricType => 'bytes' }
    ]
});
eq_or_diff(getChunk($chunks, 'tIp')->{data}, getChunk($chunks, 'tAll')->{data}, "a total widget with the ip field has the same totals");

# the summary widget chunks checked above all had a took
ok($tookOk, "every widget chunk has a took");

# ip.dst:port ranked by its sessions or by a sum is searched by address then
# port, without the script. More than 63 values still runs the script (the
# pairs asked for would pass the bucket limit): its first values are the same
my $pairBody = to_json({
    widgets => [
        { id => 'wPairs', field => 'ip.dst:port', length => 5, metrics => ['sessions', 'bytes'] },
        { id => 'wPairsScript', field => 'ip.dst:port', length => 64, metrics => ['sessions', 'bytes'] },
        { id => 'wPairsBytes', field => 'ip.dst:port', length => 10, metricType => 'bytes', metrics => ['sessions', 'bytes', 'packets'], sortMetric => 'bytes' },
        { id => 'wPairsBytesScript', field => 'ip.dst:port', length => 64, metricType => 'bytes', metrics => ['sessions', 'bytes', 'packets'], sortMetric => 'bytes' }
    ]
});
$chunks = viewerPost("/api/sessions/summary?date=-1", $pairBody);
my @pairsScript = @{getChunk($chunks, 'wPairsScript')->{data}};
my @pairsBytesScript = @{getChunk($chunks, 'wPairsBytesScript')->{data}};
ok(!getChunk($chunks, 'wPairs')->{error} && @{getChunk($chunks, 'wPairs')->{data}} == 5 && @pairsScript == 64, "ip.dst:port by sessions has its 5 values, the script its 64");
eq_or_diff(getChunk($chunks, 'wPairs')->{data}, [@pairsScript[0 .. 4]], "ip.dst:port by sessions matches the script's first values");
eq_or_diff(getChunk($chunks, 'wPairsBytes')->{data}, [@pairsBytesScript[0 .. 9]], "ip.dst:port by bytes matches the script's first values");
my $mPairs = multiPost("/api/sessions/summary?date=-1", $pairBody);
eq_or_diff(getChunk($mPairs, 'wPairsBytes')->{data}, [@{getChunk($mPairs, 'wPairsBytesScript')->{data}}[0 .. 9]], "multi viewer: ip.dst:port by bytes matches the script's first values");

# float fields (rtp.mos, rtp.loss, rtp.jitter) are metrics like integer ones
my $near = sub { my ($v, $want) = @_; return defined $v && abs($v - $want) < 0.01; };
$chunks = postSummary("/api/sessions/summary?date=-1&expression=" . uri_escape("protocols == rtp"), {
    widgets => [
        { id => 'wMos', total => JSON::true, metrics => ['rtp.mos'], metricAgg => 'avg' },
        { id => 'wLoss', total => JSON::true, metrics => ['rtp.loss'], metricAgg => 'max' },
        { id => 'wWorst', field => 'ip.dst', length => 3, order => 'asc', metrics => ['sessions', 'rtp.mos'], sortMetric => 'rtp.mos', metricAgg => 'min' },
        { id => 'wText', total => JSON::true, metrics => ['rtp.payload-type'], metricAgg => 'avg' }
    ]
});
# the mean of every stream's mos, from the sessions themselves
my $rtpSessions = viewerGet("/api/sessions?date=-1&length=1000&fields=rtp.mos,rtp.jitter&expression=" . uri_escape("protocols == rtp"));
my @mos = map { @{$_->{rtp}->{mos} // []} } @{$rtpSessions->{data}};
my $mosMean = 0;
$mosMean += $_ / @mos for @mos;
my $mosAvg = getChunk($chunks, 'wMos')->{data}->[0]->{metricValues}->{'rtp.mos'};
ok(@mos > 1 && $near->($mosAvg, $mosMean), "average of a float field") or diag("avg $mosAvg, mean of " . scalar(@mos) . " values $mosMean");
ok($near->(getChunk($chunks, 'wLoss')->{data}->[0]->{metricValues}->{'rtp.loss'}, 97.32), "max of a float field");
my $worst = getChunk($chunks, 'wWorst')->{data}->[0];
ok($worst->{item} eq 'fd00:183:1:1:1886:9040:8605:32b8' && $near->($worst->{metricValues}->{'rtp.mos'}, 1.19), "values ranked by the min of a float field, lowest first");
ok(!exists getChunk($chunks, 'wText')->{data}->[0]->{metricValues}->{'rtp.payload-type'}, "a text field is still not a metric");
$chunks = viewerPost("/api/sessions/summary?date=-1&expression=" . uri_escape("protocols == rtp"), to_json({
    widgets => [
        { id => 'wMosBox', field => 'rtp.payload-type', length => 5, metricType => 'rtp.mos', metrics => ['rtp.mos'], sortMetric => 'sessions', box => JSON::true },
        { id => 'wJitter', total => JSON::true, metrics => ['rtp.jitter'], metricAgg => 'p95' }
    ]
}));
my ($pcmu) = grep { $_->{item} eq 'PCMU' } @{getChunk($chunks, 'wMosBox')->{data}};
ok($pcmu && $near->($pcmu->{box}->{min}, 3.65) && $near->($pcmu->{box}->{max}, 4.41), "box plot of a float field");
my $jitter = getChunk($chunks, 'wJitter')->{data}->[0]->{metricValues}->{'rtp.jitter'};
# a p95 is an estimate: at least the value 80% of the way up and at most the max
my @jitters = sort { $a <=> $b } map { @{$_->{rtp}->{jitter} // []} } @{$rtpSessions->{data}};
ok(@jitters > 1 && defined $jitter && $jitter >= $jitters[int(0.8 * $#jitters)] - 0.01 && $jitter <= $jitters[-1] + 0.01, "percentile of a float field")
    or diag("p95 " . ($jitter // 'undef') . " of " . join(',', @jitters));
