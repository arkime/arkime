# Copyright Andy Wick
# SPDX-License-Identifier: Apache-2.0
#
# The central detections forwarder, the test viewer sends to mini-wise-source.js's webhook
# recorder, both its webhook and a Slack notifier, see [test] in config.test.ini
use ArkimeTest;
use Test::More;
use JSON;
use LWP::UserAgent;
use Time::HiRes qw(time sleep);
use strict;

# The test writes its records straight to Elasticsearch, the viewer can't write detections
plan skip_all => "the detections aren't in Elasticsearch" if ($ArkimeTest::clusterDbNonES || $ArkimeTest::noEs);
plan tests => 29;

# tests.pl --splitprefix gives the cluster db indices <prefix>cl_
my $prefix = $ENV{ARKIME_TEST_SPLIT} ? "testscl_" : "tests_";
my $index = "${prefix}detections_v1-fwdtest";
my $hooks = "http://127.0.0.1:9997/webhook";
my $ua = LWP::UserAgent->new(timeout => 10);

# What a webhook got since the last call
sub hook {
    my ($name) = @_;
    return from_json($ua->get("$hooks/$name")->content);
}

# Our records in the forward file, since it was emptied
my $file = "/tmp/arkime.detections-forward";
sub filed {
    open my $fh, '<', $file or return [];
    my @ids = grep { /^fwdtest-/ } map { from_json($_)->{event}->{id} // "" } <$fh>;
    close $fh;
    return \@ids;
}

# The forwarded records with our ids, from every POST
sub forwarded {
    my @recs;
    foreach my $post (@{hook("forward")}) {
        push @recs, grep { ($_->{event}->{id} // "") =~ /^fwdtest-/ } @{from_json($post->{body})};
    }
    return \@recs;
}

# Notifier messages are sent without waiting for them, give them a moment
sub notified {
    my ($want) = @_;
    my @msgs;
    for (my $i = 0; $i < 50; $i++) {
        push @msgs, map { from_json($_->{body})->{text} } @{hook("notify")};
        last if (@msgs >= $want && $i >= 5);
        sleep(0.1);
    }
    return [grep { /fwdtest/ } @msgs];
}

# The viewer's own timed run can land while a record is written, and its cursor would pass a
# record written with a time before it. Records get a time just ahead, a run only sees one after it
my $pending = 0;
sub soon {
    my $t = now() + 300;
    $pending = $t if ($t > $pending);
    return $t;
}

sub forward {
    my $wait = $pending + 20 - now();
    sleep($wait / 1000) if ($wait > 0);
    viewerPost("/regressionTests/detectionsForward", "");
}

sub iso {
    my ($ms) = @_;
    my @t = gmtime(int($ms / 1000));
    return sprintf("%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", $t[5] + 1900, $t[4] + 1, $t[3], $t[2], $t[1], $t[0], $ms % 1000);
}

# A record like the ones capture writes, from one the test pcaps raised
my $template = esGet("/${prefix}detections_v1-*/_search?size=1&q=rule.id:test.telnet")->{hits}->{hits}->[0]->{_source};
sub record {
    my ($id, $severity, $created, $updated, $count) = @_;
    my %doc = %{$template};
    $doc{event} = {%{$template->{event}}, id => $id, severity => $severity, created => iso($created)};
    $doc{seen} = {%{$template->{seen}}, updated => $updated, count => $count // 1};
    $doc{message} = "forward test $id";
    # Their own rule, so records left by a failed run don't count as test.telnet in other tests
    $doc{rule} = {%{$template->{rule}}, id => "fwdtest", name => "Forward test", ruleset => "fwdtest"};
    return \%doc;
}
sub put {
    my ($id, @args) = @_;
    esPut("/$index/_doc/$id?refresh=true", to_json(record($id, @args)));
}
sub now { return int(time() * 1000); }

esDelete("/$index", 1);
unlink($file);
esPut("/tests_notifiers/_doc/fwdtest-notifier?refresh=true", to_json({name => "fwdtest", type => "slack", users => "", roles => [],
    fields => [{name => "slackWebhookUrl", value => "$hooks/notify"}]}));

# Start the cursors at now and forget what the viewer forwarded while the tests loaded
forward();
hook("forward");
hook("notify");
sleep(0.1);

### A new high record is forwarded and notified, its repeat is only forwarded
my $new = soon();
put("fwdtest-new", 1, $new, $new);
forward();
my $recs = forwarded();
is_deeply([map { $_->{event}->{id} } @{$recs}], ["fwdtest-new"], "new: forwarded");
is(scalar @{notified(1)}, 1, "new: notified once");

put("fwdtest-new", 1, $new, soon(), 2);
sleep(0.05);
forward();
$recs = forwarded();
is(scalar @{$recs}, 1, "repeat: forwarded again");
is($recs->[0]->{seen}->{count}, 2, "repeat: with its count");
is(scalar @{notified(0)}, 0, "repeat: not notified again");

my $posts = do { my $auth = soon(); put("fwdtest-auth", 3, $auth, $auth); sleep(0.05); forward(); hook("forward") };
is($posts->[0]->{headers}->{authorization}, "Bearer fwdtest", "webhook: sends the authorization");
is($posts->[0]->{headers}->{"content-type"}, "application/json", "webhook: json");

### A record updated again before the forwarder first sees it is still notified, once
# Created after the last run's notifier cursor
sleep(0.1);
put("fwdtest-repeat", 1, soon(), now() + 2000, 3);
forward();
is(scalar @{forwarded()}, 0, "lag: not forwarded until its update is in the window");
my $msgs = notified(1);
is(scalar @{$msgs}, 1, "lag: notified when created");
like($msgs->[0], qr/forward test fwdtest-repeat/, "lag: the message has the record's message");
sleep(2.1);
forward();
is_deeply([map { $_->{event}->{id} } @{forwarded()}], ["fwdtest-repeat"], "lag: forwarded once its update is in the window");
is(scalar @{notified(0)}, 0, "lag: not notified again");

### A failing webhook doesn't hold up the file or the notifier, and only it gets the record again
$ua->put("$hooks/forward?status=500");
truncate($file, 0);
my $down = soon();
put("fwdtest-down", 1, $down, $down);
forward();
is_deeply(filed(), ["fwdtest-down"], "webhook down: the file still gets it");
is(scalar @{notified(1)}, 1, "webhook down: still notified");
is(scalar @{forwarded()}, 0, "webhook down: nothing posted");
forward();
is_deeply(filed(), ["fwdtest-down"], "webhook down: the file doesn't get it again while the webhook retries");
$ua->put("$hooks/forward?status=200");
forward();
is_deeply([map { $_->{event}->{id} } @{forwarded()}], ["fwdtest-down"], "webhook back: it gets the record it missed");
is_deeply(filed(), ["fwdtest-down"], "webhook back: the file still has it once");
truncate($file, 0);

### A record the webhook refuses doesn't hold up the others, but when it refuses everything they are kept
$ua->put("$hooks/forward?status=413&match=fwdtest-refused");
my $refused = soon();
put("fwdtest-okay1", 4, $refused, $refused);
put("fwdtest-refused", 4, $refused + 1, $refused + 1);
put("fwdtest-okay2", 4, $refused + 2, $refused + 2);
$pending = $refused + 2;
forward();
is_deeply([sort map { $_->{event}->{id} } @{forwarded()}], ["fwdtest-okay1", "fwdtest-okay2"], "refused: the others are forwarded");
forward();
is(scalar @{forwarded()}, 0, "refused: and only once");
$ua->put("$hooks/forward?status=400");
my $kept = soon();
put("fwdtest-kept", 4, $kept, $kept);
forward();
is(scalar @{forwarded()}, 0, "refused all: nothing posted");
$ua->put("$hooks/forward?status=200");
forward();
is_deeply([map { $_->{event}->{id} } @{forwarded()}], ["fwdtest-kept"], "refused all: forwarded once the webhook is fixed");
truncate($file, 0);

### More records than a page with the same time are all forwarded once
my $same = soon();
my $bulk = "";
for (my $i = 0; $i < 1005; $i++) {
    my $id = sprintf("fwdtest-same%04d", $i);
    $bulk .= to_json({index => {_index => $index, _id => $id}}) . "\n" . to_json(record($id, 4, $same, $same)) . "\n";
}
esPost("/_bulk?refresh=true", $bulk);
sleep(0.2);
forward();
$recs = forwarded();
is(scalar @{$recs}, 1005, "same time: every record forwarded");
my %ids = map { $_->{event}->{id} => 1 } @{$recs};
is(scalar keys %ids, 1005, "same time: each once");
is(scalar @{notified(0)}, 0, "same time: info isn't notified");

### Past detectionsNotifierMaxPerRun, 3 in config.test.ini, the rest of a run's alerts are one summary by rule
my $burst = soon();
$bulk = "";
for (my $i = 0; $i < 5; $i++) {
    $bulk .= to_json({index => {_index => $index, _id => "fwdtest-burst$i"}}) . "\n" . to_json(record("fwdtest-burst$i", 1, $burst, $burst)) . "\n";
}
esPost("/_bulk?refresh=true", $bulk);
forward();
$msgs = notified(4);
hook("forward");
is(scalar(grep { /forward test fwdtest-burst/ } @{$msgs}), 3, "burst: up to detectionsNotifierMaxPerRun notified");
my @more = grep { /more detections/ } @{$msgs};
is(scalar @more, 1, "burst: then one summary");
like($more[0], qr/^Arkime 2 more detections.*: fwdtest \(2\)$/, "burst: with how many more by rule");

### A record whose event.created Date.parse can't read, last in a page, doesn't lose the notifier's place
my $t = soon();
$bulk = "";
for (my $i = 0; $i < 999; $i++) {
    my $id = sprintf("fwdtest-page%04d", $i);
    $bulk .= to_json({index => {_index => $index, _id => $id}}) . "\n" . to_json(record($id, 1, $t, $t)) . "\n";
}
my $bad = record("fwdtest-pagebad", 1, $t, $t);
$bad->{event}->{created} = $t + 20;
$bulk .= to_json({index => {_index => $index, _id => "fwdtest-pagebad"}}) . "\n" . to_json($bad) . "\n";
esPost("/_bulk?refresh=true", $bulk);
sleep(0.1);
forward();
notified(4);
hook("forward");
my $after = soon();
put("fwdtest-after", 1, $after, $after);
forward();
ok((grep { /forward test fwdtest-after/ } @{notified(1)}), "bad created: a later record is still notified");

esDelete("/$index", 1);
esDelete("/tests_notifiers/_doc/fwdtest-notifier?refresh=true", 1);
unlink($file);
