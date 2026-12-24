use Test::More tests => 48;
use Cwd;
use URI::Escape;
use ArkimeTest;
use JSON;
use Test::Differences;
use Data::Dumper;
use strict;

my $nodeFilter = '{ "query": { "terms": { "node": ["s3-test", "sqs-test"] } } }';
esPost("/tests2_sessions*/_delete_by_query?conflicts=proceed&refresh", $nodeFilter);

sub run {
my ($tag, $compression, $extension, $gap, $input) = @_;

    my $cmd = "../capture/capture -o disablePython=true -o s3GapPacketPos=$gap -c config.test.ini -n s3-test --copy $input --tag $tag -o s3Compression=$compression --flush > /tmp/arkime.capture.$tag.log 2>&1";
    system($cmd);

    # Test 1
    my $json = countTest2(1, "date=-1&expression=" . uri_escape("tags=$tag && port.src == 54072"));
    my $id = $json->{data}->[0]->{id};
    my $content = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8124/api/session/s3/$id/packets?line=false&ts=false&base=ascii")->content;

    # Test string crosses 2 packets
    ok ($content =~ /domain in examples without prior coordination or asking for permission/);

    # Test 2
    $json = countTest2(1, "date=-1&expression=" . uri_escape("tags=$tag && ip.src == 172.17.96.143:59221"));
    $id = $json->{data}->[0]->{id};
    $content = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8124/api/session/s3/$id/packets?line=false&ts=false&base=ascii")->content;

    # Test string crosses 2 packets
    ok ($content =~ /NWIXML:notificationSequence xmlns:/);

    $json = viewerGet2('/api/files?length=10&start=0&filter=&sortField=num&desc=true');

    my @parts = split("/", $json->{data}->[0]->{name}, 4);
    splice @parts, 2, 1;
    my $s3url = join('/', @parts);
    unlink("/tmp/arkime.file.$compression.$gap");
    unlink("/tmp/arkime.file.$compression.$gap$extension");
    system("AWS_ACCESS_KEY_ID='foo'  AWS_SECRET_ACCESS_KEY='foo' aws --endpoint-url http://localhost:4566 s3 cp $s3url /tmp/arkime.file.$compression.$gap$extension");
    return $s3url;
}

my $value = int(rand()*1000000);

my $files = "-r pcap/socks-http-pass.pcap -r pcap/wireshark-retrans.pcap";

run("none-$value", "none", "",     "true",  $files);
run("gzip-$value", "gzip", ".gz",  "true",  $files);
my $s3url = run("zstd-$value", "zstd", ".zst", "false", $files);

system("gzip -d /tmp/arkime.file.gzip.true.gz > /dev/null 2>&1");
system("zstd -d /tmp/arkime.file.zstd.false.zst > /dev/null 2>&1");

# Make sure all 3 downloads are the same
is (system("diff /tmp/arkime.file.none.true /tmp/arkime.file.zstd.false"), 0);
is (system("diff /tmp/arkime.file.none.true /tmp/arkime.file.gzip.true"), 0);

# --- SQS end-to-end: bucket-notification -> SQS queue -> capture reads from SQS ---
my $sqsvalue = int(rand() * 1000000);
my $reftag   = "sqsref-$sqsvalue";
my $sqstag   = "sqs-$sqsvalue";

# Reference: ingest the pcap directly to learn expected session count.
system("../capture/capture -o disablePython=true -c config.test.ini -n s3-test -R pcap/bt-tcp.pcap --tag $reftag > /tmp/arkime.capture.sqsref.log 2>&1");
my $refjson = viewerGet2("/sessions.json?date=-1&expression=" . uri_escape("tags=$reftag"));
my $expected = $refjson->{recordsFiltered};
ok ($expected > 0, "SQS reference pcap yielded $expected sessions");

# Configure S3 -> SQS bucket notification using the real AWS API shape.
system(qq(curl -s -X PUT "http://localhost:4566/sqsbucket?notification" --data-binary '<NotificationConfiguration><QueueConfiguration><Queue>arn:aws:sqs:us-east-1:000000000000:sqsqueue</Queue><Event>s3:ObjectCreated:*</Event></QueueConfiguration></NotificationConfiguration>' > /dev/null));

# Upload the pcap using the real AWS CLI; mini-aws will publish an S3 event to SQS.
my $s3key = "bt-tcp-$sqsvalue.pcap";
system("AWS_ACCESS_KEY_ID=foo AWS_SECRET_ACCESS_KEY=foo aws --endpoint-url http://localhost:4566 s3 cp pcap/bt-tcp.pcap s3://sqsbucket/$s3key > /dev/null 2>&1");

# Run capture pointing at the SQS queue; it should receive the event, fetch the
# pcap back from S3 (mini-aws), index it, and delete the SQS message.
system("../capture/capture -o disablePython=true -c config.test.ini -n sqs-test --tag $sqstag -r sqshttp://127.0.0.1:4566/000000000000/sqsqueue > /tmp/arkime.capture.sqs.log 2>&1");

countTest2($expected, "date=-1&expression=" . uri_escape("tags=$sqstag"));

# --- S3 keys with URL/XML special characters must be encoded in the request path ---
my $specialDir = "special-$sqsvalue";
my $specialKey = "$specialDir/a?b&c d+e#f%g'h.pcap";
my $encodedKey = "$specialDir/a%3Fb%26c%20d%2Be%23f%25g%27h.pcap";

# From a bucket listing (XML escaped keys)
system(qq(AWS_ACCESS_KEY_ID=foo AWS_SECRET_ACCESS_KEY=foo aws --endpoint-url http://localhost:4566 s3 cp pcap/bt-tcp.pcap "s3://testbucket/$specialKey" > /dev/null 2>&1));
my $listtag = "s3list-$sqsvalue";
system("../capture/capture -o disablePython=true -c config.test.ini -n sqs-test --tag $listtag -r s3http://127.0.0.1:4566/testbucket/$specialDir/ > /tmp/arkime.capture.s3list.log 2>&1");
countTest2($expected, "date=-1&expression=" . uri_escape("tags=$listtag"));

esGet("/tests2_files/_refresh");
my $fjson = esPost("/tests2_files/_search?rest_total_hits_as_int=true", to_json({query => {term => {name => "s3http://127.0.0.1:4566/testbucket/$encodedKey"}}}));
is ($fjson->{hits}->{total}, 1, "files record name has the encoded key");
is ($fjson->{hits}->{hits}->[0]->{_source}->{extra}->{path}, "/$specialKey", "files record extra.path has the raw key");

# A listing prefix with special characters
system(qq(AWS_ACCESS_KEY_ID=foo AWS_SECRET_ACCESS_KEY=foo aws --endpoint-url http://localhost:4566 s3 cp pcap/bt-tcp.pcap "s3://testbucket/pre fix&$sqsvalue/x.pcap" > /dev/null 2>&1));
my $prefixtag = "s3prefix-$sqsvalue";
system("../capture/capture -o disablePython=true -c config.test.ini -n sqs-test --tag $prefixtag -r 's3http://127.0.0.1:4566/testbucket/pre%20fix%26$sqsvalue/' > /tmp/arkime.capture.s3prefix.log 2>&1");
countTest2($expected, "date=-1&expression=" . uri_escape("tags=$prefixtag"));

# From an SQS bucket notification (URL encoded keys)
my $sqsspecialtag = "sqsspecial-$sqsvalue";
system(qq(AWS_ACCESS_KEY_ID=foo AWS_SECRET_ACCESS_KEY=foo aws --endpoint-url http://localhost:4566 s3 cp pcap/bt-tcp.pcap "s3://sqsbucket/$specialKey" > /dev/null 2>&1));
system("../capture/capture -o disablePython=true -c config.test.ini -n sqs-test --tag $sqsspecialtag -r sqshttp://127.0.0.1:4566/000000000000/sqsqueue > /tmp/arkime.capture.sqsspecial.log 2>&1");
countTest2($expected, "date=-1&expression=" . uri_escape("tags=$sqsspecialtag"));

# A key with .. segments must not reach another bucket
my $travtag = "sqstrav-$sqsvalue";
system(qq(AWS_ACCESS_KEY_ID=foo AWS_SECRET_ACCESS_KEY=foo aws --endpoint-url http://localhost:4566 s3 cp pcap/bt-tcp.pcap "s3://testbucket/$specialDir/plain.pcap" > /dev/null 2>&1));
system("curl -s -X POST 'http://localhost:4566/_sqs_enqueue/000000000000/sqsqueue?bucket=sqsbucket&key=" . uri_escape("x/../../testbucket/$specialDir/plain.pcap") . "' > /dev/null");
system("../capture/capture -o disablePython=true -c config.test.ini -n sqs-test --tag $travtag -r sqshttp://127.0.0.1:4566/000000000000/sqsqueue > /tmp/arkime.capture.sqstrav.log 2>&1");
countTest2(0, "date=-1&expression=" . uri_escape("tags=$travtag"));
is (system("grep -q 'Invalid S3 key' /tmp/arkime.capture.sqstrav.log"), 0, "traversal key rejected");

# --- SQS bucket names must not change the S3 host or path ---
my $badtag = "sqsbadbucket-$sqsvalue";
foreach my $bucket ("evil.example#", "localhost?", "a/../testbucket") {
    system("curl -s -X POST 'http://localhost:4566/_sqs_enqueue/000000000000/sqsqueue?bucket=" . uri_escape($bucket) . "&key=" . uri_escape("$specialDir/plain.pcap") . "' > /dev/null");
}
system("../capture/capture -o disablePython=true -c config.test.ini -n sqs-test --tag $badtag -r sqshttp://127.0.0.1:4566/000000000000/sqsqueue > /tmp/arkime.capture.sqsbadbucket.log 2>&1");
countTest2(0, "date=-1&expression=" . uri_escape("tags=$badtag"));
is (`grep -c 'Invalid S3 bucket' /tmp/arkime.capture.sqsbadbucket.log` + 0, 3, "bad SQS buckets rejected");

system(qq(../capture/capture -o disablePython=true -c config.test.ini -n s3-test -r "s3://evil.example#/$specialDir/plain.pcap" > /tmp/arkime.capture.s3badbucket.log 2>&1));
is (system("grep -q 'Invalid S3 bucket' /tmp/arkime.capture.s3badbucket.log"), 0, "bad s3:// bucket rejected");

# --- s3Expire (issue #4099): force expire via regressionTests endpoint ---
# Only what writer-s3 stored under the node's own folder may be deleted from S3
my $keep = "keep-$sqsvalue";
system("AWS_ACCESS_KEY_ID=foo AWS_SECRET_ACCESS_KEY=foo aws --endpoint-url http://localhost:4566 s3 cp pcap/bt-tcp.pcap s3://testbucket/$keep/$_.pcap > /dev/null 2>&1") foreach ("other", "dots", "scheme");
esPut("/tests2_files/_doc/s3-test-900001", qq({"num":900001,"name":"s3://us-east-1/testbucket/$keep/other.pcap","first":1,"node":"s3-test","filesize":1,"locked":0}));
esPut("/tests2_files/_doc/s3-test-900002", qq({"num":900002,"name":"s3://us-east-1/testbucket/s3-test/../$keep/dots.pcap","first":1,"node":"s3-test","filesize":1,"locked":0}));
# What capture -r s3://bucket/key --nolockpcap saves, more than one search returns and older than the rest
my $schemeBulk = "";
for (my $i = 0; $i < 1001; $i++) {
    my $num = 910000 + $i;
    $schemeBulk .= qq({"index":{"_index":"tests2_files","_id":"s3-test-$num"}}\n{"num":$num,"name":"s3://testbucket/$keep/scheme.pcap?$i","first":0,"node":"s3-test","filesize":1,"locked":0,"scheme":"s3"}\n);
}
esPost("/_bulk", $schemeBulk);

my $filesQuery = '{"query":{"bool":{"must":[{"prefix":{"name":"s3://"}}],"must_not":{"term":{"locked":1}}}}}';

esGet("/tests2_files/_refresh");
my $esjson = esPost("/tests2_files/_search?rest_total_hits_as_int=true", $filesQuery);
my $before = $esjson->{hits}->{total};
cmp_ok($before, '>', 0, "s3 files exist before expire");

# A huge expireDays shouldn't expire anything
viewerPost2("/plugin/regressionTests/s3Expire?days=36500", "");
esGet("/tests2_files/_refresh");
$esjson = esPost("/tests2_files/_search?rest_total_hits_as_int=true", $filesQuery);
is($esjson->{hits}->{total}, $before, "no s3 files expired with large expire days");

# Test pcaps have old packet times for first, so everything should expire
viewerPost2("/plugin/regressionTests/s3Expire?days=1", "");
esGet("/tests2_files/_refresh");
$esjson = esPost("/tests2_files/_search?rest_total_hits_as_int=true", $filesQuery);
is($esjson->{hits}->{total}, 1001, "all s3 files expired except the ones read in place");
is(scalar(grep { ($_->{_source}->{scheme} // '') ne 's3' } @{$esjson->{hits}->{hits}}), 0, "only files read in place are left");
ok(!esGet("/tests2_files/_doc/s3-test-$_")->{found}, "files record $_ outside of the node's folder removed") foreach (900001, 900002);
is(system("AWS_ACCESS_KEY_ID='foo' AWS_SECRET_ACCESS_KEY='foo' aws --endpoint-url http://localhost:4566 s3 cp s3://testbucket/$keep/$_.pcap /tmp/arkime.file.keep > /dev/null 2>&1"), 0, "s3 object $_ outside of the node's folder not deleted") foreach ("other", "dots", "scheme");
unlink("/tmp/arkime.file.keep");
esPost("/tests2_files/_delete_by_query?conflicts=proceed&refresh", '{"query":{"term":{"node":"s3-test"}}}');

# The S3 object itself should be gone
isnt(system("AWS_ACCESS_KEY_ID='foo' AWS_SECRET_ACCESS_KEY='foo' aws --endpoint-url http://localhost:4566 s3 cp $s3url /tmp/arkime.file.expired > /dev/null 2>&1"), 0, "s3 object deleted");
unlink("/tmp/arkime.file.expired");

esPost("/tests2_sessions*/_delete_by_query?conflicts=proceed&refresh", $nodeFilter);
