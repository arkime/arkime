# The /api/multies endpoint multies asks for a type:viewer cluster, when the viewer's sessions are in OpenSearch/Elasticsearch.
# multiesViewer.unit.mjs has the rest of it, with arkstore.
use Test::More;
use ArkimeTest;
use JSON;
use strict;

plan skip_all => "the sessions aren't in OpenSearch/Elasticsearch" if ($ArkimeTest::sessionsDbNonES || $ArkimeTest::noEs);
plan tests => 12;

# test3 has multiESEndpoint and s2sRegressionTests, its s2s tokens are plain json
sub ask {
    my ($op, $body, $user) = @_;
    my $path = "/api/multies/$op";
    my $response = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8126$path",
        ':x-arkime-auth' => to_json({path => $path, user => $user // "multies:", date => time() * 1000}),
        "Content-Type" => "application/json;charset=UTF-8", Content => to_json($body));
    return ($response->code, eval { from_json($response->content) });
}

my $index = "MULTIPREFIX_sessions3-13m12";
my $all = "MULTIPREFIX_sessions3-*";
# test3's own sessions, two protocols have a value for the field and most don't
my $node = "multiesep" . int(rand()*1000000);
my %docs = (a => ["aaa", "one"], b => ["bbb", "one"], c => ["ccc", "two"], d => ["ddd"], e => ["eee"]);
my %cnt = (one => 5, two => 2);
foreach my $id (keys %docs) {
    my $doc = {node => $node, firstPacket => 1386004309468, lastPacket => 1386004309468, protocol => $docs{$id}};
    $doc->{http} = {hostCnt => $cnt{$docs{$id}->[1]}} if (defined $docs{$id}->[1]);
    esPost("/tests2_sessions3-13m12/_doc/$node-$id?refresh=true", to_json($doc));
}
my $mine = {term => {node => $node}};

my ($code, $json) = ask("ping", {});
is($code, 200, "ping");
($code, $json) = ask("ping", {}, "anonymous");
is($code, 401, "a user's token isn't multies'");

# more than OpenSearch/Elasticsearch gives without a scroll
($code, $json) = ask("sessions/search", {index => $all, query => {size => 12000, query => $mine, sort => [{firstPacket => {order => "asc"}}]}});
is($code, 200, "size over 10000");
is($json->{hits}->{total}, 5, "size over 10000 total");
is(scalar @{$json->{hits}->{hits} // []}, 5, "size over 10000 has every session");
is($json->{hits}->{hits}->[0]->{_index}, $index, "index without the viewer's prefix");

# an index only another cluster has
($code, $json) = ask("sessions/search", {index => "$index,MULTIPREFIX_sessions3-990101", query => {size => 0, query => $mine}});
is($code, 200, "an index it doesn't have");
is($json->{hits}->{total}, 5, "an index it doesn't have is skipped");

# protocols with no value for the field are last whichever way they are ordered
foreach my $test (["min", "desc", "aaa,bbb,one"], ["max", "asc", "ccc,two,aaa"]) {
    my ($op, $order, $keys) = @{$test};
    ($code, $json) = ask("sessions/search", {index => $all, query => {size => 0, query => $mine,
        aggregations => {p => {terms => {field => "protocol", size => 3, order => [{m => $order}, {_key => "asc"}]}, aggregations => {m => {$op => {field => "http.hostCnt"}}}}}}});
    is(join(",", map { $_->{key} } @{$json->{aggregations}->{p}->{buckets} // []}), $keys, "$op $order has the ones with a value first");
}

# what a deeply nested expression builds
my $query = $mine;
$query = {bool => {filter => [$query]}} for (1..12);
($code, $json) = ask("sessions/search", {index => $all, query => {size => 0, query => $query}});
is($code, 200, "nested query");
is($json->{hits}->{total}, 5, "nested query finds the same");

esDelete("/tests2_sessions3-13m12/_doc/$node-$_?refresh=true") foreach (keys %docs);
