# WISE tests
use Test::More tests => 309;
use ArkimeTest;
use Cwd;
use URI::Escape;
use Data::Dumper;
use Test::Differences;
use JSON -support_by_pp;
use strict;

my $wise;
my @wise;

addUser("-n testuser wiseUser wiseUser wiseUser --roles 'wiseUser' ");
addUser("-n testuser wiseAdmin wiseAdmin wiseAdmin --roles 'wiseAdmin,arkimeUser' ");

# IP Query
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/ip/10.0.0.3")->content;
@wise = sort { $a->{value} cmp $b->{value}} @{from_json($wise)};

eq_or_diff(\@wise, from_json('[
{"field":"email.x-priority","len":3,"value":"999"},
{"field":"tags","len":6,"value":"ipwise"},
{"field":"tags","len":7,"value":"ipwise2"},
{"field":"tags","len":9,"value":"ipwisecsv"},
{"field":"tags","len":9,"value":"wisebyip1"},
{"field":"irc.channel","len":16,"value":"wisebyip1channel"},
{"field":"asset","len":6,"value":"wtest1"}
]'),"All 10.0.0.3");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/file:ip/ip/10.0.0.3")->content;
@wise = sort { $a->{value} cmp $b->{value}} @{from_json($wise)};

eq_or_diff(\@wise, from_json('[
{"field":"email.x-priority","len":3,"value":"999"},
{"field":"tags","len":6,"value":"ipwise"},
{"field":"tags","len":7,"value":"ipwise2"},
{"field":"tags","len":9,"value":"wisebyip1"},
{"field":"irc.channel","len":16,"value":"wisebyip1channel"},
{"field":"asset","len":6,"value":"wtest1"}
]'),"file:ip 10.0.0.3");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/file:ipblah/ip/10.0.0.3")->content;
eq_or_diff($wise, 'Unknown source file:ipblah',"file:ipblah 10.0.0.3");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/ip/10.0.0.2")->content;
eq_or_diff($wise, '[{"field":"tags","len":9,"value":"ipwisecsv"}]', "All 10.0.0.2");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/ip/10.0.0.1")->content;
eq_or_diff($wise, '[]',"All 10.0.0.1");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/ip/2001:16d8:ffce:0010:aca8:353c:291d:a9b3")->content;
$wise = [sort { $a->{value} cmp $b->{value}} @{from_json($wise)}];
eq_or_diff($wise, from_json('[{"field":"tags","len":12,"value":"ipwise-array"},
{"field":"tags","len":18,"value":"ipwise-jsonl-array"},
{"field":"tags","len":10,"value":"ipwisejson"},
{"field":"tags","len":11,"value":"ipwisejsonl"}]'));

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/ip/2001:16d8:ffce:0010:aca8:353c:291d:0001")->content;
$wise = [sort { $a->{value} cmp $b->{value}} @{from_json($wise)}];
eq_or_diff($wise, from_json('[{"field":"tags","len":19,"value":"ipwise-jsonl-normal"},
{"field":"tags","len":13,"value":"ipwise-normal"},
{"field":"tags","len":10,"value":"ipwisejson"},
{"field":"tags","len":11,"value":"ipwisejsonl"}]'));

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/ip/2001:16d8:ffce:0010:aca8:353c:291d:0002")->content;
$wise = [sort { $a->{value} cmp $b->{value}} @{from_json($wise)}];
eq_or_diff($wise, from_json('[{"field":"tags","len":12,"value":"ipwise-comma"},
{"field":"tags","len":18,"value":"ipwise-jsonl-comma"},
{"field":"tags","len":10,"value":"ipwisejson"},
{"field":"tags","len":11,"value":"ipwisejsonl"}]'));

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/ip/10.20.30.50")->content;
$wise = [sort { $a->{value} cmp $b->{value}} @{from_json($wise)}];
eq_or_diff($wise, from_json('[{"field":"tags","len":12,"value":"ipwise-array"},
{"field":"tags","len":18,"value":"ipwise-jsonl-array"},
{"field":"tags","len":10,"value":"ipwisejson"},
{"field":"tags","len":11,"value":"ipwisejsonl"}]'));

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/ip/10.20.30.51")->content;
$wise = [sort { $a->{value} cmp $b->{value}} @{from_json($wise)}];
eq_or_diff($wise, from_json('[{"field":"tags","len":12,"value":"ipwise-comma"},
{"field":"tags","len":18,"value":"ipwise-jsonl-comma"},
{"field":"tags","len":10,"value":"ipwisejson"},
{"field":"tags","len":11,"value":"ipwisejsonl"}]'));

# Nested-object array shortcut walking: shortcut "info.tag" over
# { "info": [ {"tag": "nested-v1"}, {"tag": "nested-v2"} ] }
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/ip/10.99.0.1")->content;
$wise = [sort { $a->{value} cmp $b->{value}} @{from_json($wise)}];
eq_or_diff($wise, from_json('[{"field":"tags","len":12,"value":"ipwisenested"},
{"field":"tags","len":9,"value":"nested-v1"},
{"field":"tags","len":9,"value":"nested-v2"}]'), "ipjsonnested intermediate array of objects");

# Final-value array shortcut walking: shortcut "info.tag" over
# { "info": { "tag": ["final-v3", "final-v4"] } }
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/ip/10.99.0.2")->content;
$wise = [sort { $a->{value} cmp $b->{value}} @{from_json($wise)}];
eq_or_diff($wise, from_json('[{"field":"tags","len":8,"value":"final-v3"},
{"field":"tags","len":8,"value":"final-v4"},
{"field":"tags","len":12,"value":"ipwisenested"}]'), "ipjsonnested final value array");

# IP File jsonl Dump
$wise = "[" . $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/dump/file:ipjsonl")->content . "]";
@wise = sort { $a->{key} cmp $b->{key}} @{from_json($wise, {relaxed=>1})};

eq_or_diff(\@wise,
from_json('[
{"key":"10.20.30.50","ops":[{"len":11,"value":"ipwisejsonl","field":"tags"},
{"value":"ipwise-jsonl-array","len":18,"field":"tags"}]},
{"ops":[{"len":11,"value":"ipwisejsonl","field":"tags"},
{"len":18,"value":"ipwise-jsonl-comma","field":"tags"}],"key":"10.20.30.51"},
{"key":"2001:16d8:ffce:0010:aca8:353c:291d:0001","ops":[{"field":"tags","value":"ipwisejsonl","len":11},
{"field":"tags","value":"ipwise-jsonl-normal","len":19}]},
{"key":"2001:16d8:ffce:0010:aca8:353c:291d:0002","ops":[{"len":11,"value":"ipwisejsonl","field":"tags"},
{"field":"tags","value":"ipwise-jsonl-comma","len":18}]},
{"ops":[{"len":11,"value":"ipwisejsonl","field":"tags"},
{"field":"tags","value":"ipwise-jsonl-array","len":18}],"key":"2001:16d8:ffce:0010:aca8:353c:291d:a9b3"}
]', {relaxed=>1}));

# IP File Dump
$wise = "[" . $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/dump/file:ip")->content . "]";
@wise = sort { $a->{key} cmp $b->{key}} @{from_json($wise, {relaxed=>1})};
eq_or_diff(\@wise,
from_json('[
{"key":"10.0.0.3","ops":
[{"field":"tags","len":6,"value":"ipwise"},
{"field":"tags","len":7,"value":"ipwise2"},
{"field":"tags","len":9,"value":"wisebyip1"},
{"field":"irc.channel","len":16,"value":"wisebyip1channel"},
{"field":"email.x-priority","len":3,"value":"999"},
{"field":"asset","len":6,"value":"wtest1"}]
},
{"key":"128.128.128.0/24","ops":
[{"field":"tags","len":6,"value":"ipwise"},
{"field":"tags","len":7,"value":"ipwise2"},
{"field":"tags","len":9,"value":"wisebyip2"},
{"field":"mysql.ver","len":21,"value":"wisebyip2mysqlversion"},
{"field":"test.ip","len":11,"value":"21.21.21.21"},
{"field":"asset","len":6,"value":"wtest3"}]
},
{"key":"192.168.177.160","ops":
[{"field":"tags","len":6,"value":"ipwise"},
{"field":"tags","len":7,"value":"ipwise2"},
{"field":"tags","len":9,"value":"wisebyip2"},
{"field":"mysql.ver","len":21,"value":"wisebyip2mysqlversion"},
{"field":"test.ip","len":11,"value":"21.21.21.21"},
{"field":"asset","len":6,"value":"wtest2"}]
},
{"key":"203.0.113.88","ops":
[{"field":"tags","len":6,"value":"ipwise"},
{"field":"tags","len":7,"value":"ipwise2"},
{"field":"tags","len":11,"value":"claimedwise"},
{"field":"_dontSaveSPI","len":1,"value":"1"}]
},
{"key":"203.0.113.99","ops":
[{"field":"tags","len":6,"value":"ipwise"},
{"field":"tags","len":7,"value":"ipwise2"},
{"field":"tags","len":11,"value":"claimedwise"},
{"field":"_dontSaveSPI","len":1,"value":"1"}]
},
{"key":"fe80::211:25ff:fe82:95b5","ops":
[{"field":"tags","len":6,"value":"ipwise"},
{"field":"tags","len":7,"value":"ipwise2"},
{"field":"tags","len":9,"value":"wisebyip3"},
{"field":"mysql.ver","len":21,"value":"wisebyip3mysqlversion"},
{"field":"test.ip","len":11,"value":"22.22.22.22"},
{"field":"asset","len":6,"value":"wtest4"}]
}
]', {relaxed=>1}), "file:ip dump");

$wise = "[" . $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/dump/file:ipcsv")->content . "]";
@wise = sort { $a->{key} cmp $b->{key}} @{from_json($wise, {relaxed=>1})};
eq_or_diff(\@wise,
from_json('[
{"key":"10.0.0.2","ops":
[{"field":"tags","len":9,"value":"ipwisecsv"}]
},
{"key":"10.0.0.3","ops":
[{"field":"tags","len":9,"value":"ipwisecsv"}]
}
]', {relaxed=>1}), "file:ipcsv dump");

# Email Query
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/email/fudge\@aol.com")->content;
eq_or_diff($wise, '[]',"ALL fudge\@aol.com");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/email/fudge\@fudge.com")->content;
eq_or_diff($wise, '[{"field":"tags","len":9,"value":"emailwise"}]',"ALL fudge\@fudge.com");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/email/12345678\@aol.com")->content;
eq_or_diff(from_json($wise), from_json('[{"field":"email.dst","len":10,"value":"wiseadded1"},
{"field":"tags","len":12,"value":"wisesrcmatch"},
{"field":"wise.str","len":5,"value":"house"},
{"field":"wise.str","len":4,"value":"boat"},
{"field":"wise.float","len":6,"value":"1.2345"},
{"field":"tags","len":9,"value":"emailwise"}]
'),"ALL 12345678\@aol.com");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/rightClicks")->content;
eq_or_diff(from_json($wise), from_json('{"ALLTESTWISE":{"url":"http://www.example.com","all":true,"name":"AllWiseTest"},"misp-test":{"name":"MISP test Event","url":"https://localhost:9998/events/view/%TEXT%","fields":"misp.event-id"},"misp-api":{"name":"MISP api Event","url":"https://localhost:9998/events/view/%TEXT%","fields":"misp.event-id"},"sourceip":{"name":"SourceIP.io","url":"https://sourceip.io/lookup?ip=%TEXT%","category":"ip"},"USERTEST":{"url": "https://example.com", "name": "usertest", "category": "url","users":{"sac-test1":1},"notUsers":{"test101":1}},"VTIP":{"url":"https://www.virustotal.com/en/ip-address/%TEXT%/information/","name":"Virus Total IP","category":"ip"},"VTHOST":{"url":"https://www.virustotal.com/en/domain/%HOST%/information/","name":"Virus Total Host","category":"host"},"VTURL":{"url":"https://www.virustotal.com/latest-scan/%URL%","name":"Virus Total URL","category":"url"}}'),"right clicks");

my $pwd = "*/pcap";

# wise tests 2


#UDP Issues
countTest(4, "date=-1&expression=" . uri_escape("(file=$pwd/socks-https-example.pcap||file=$pwd/dns-mx.pcap)&&tags=domainwise"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/socks-https-example.pcap||file=$pwd/dns-mx.pcap)&&host=cluster5.us.messagelabs.com"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/socks-https-example.pcap||file=$pwd/dns-mx.pcap)&&tags=wisebyhost1&&irc.channel=wisebyhost1channel&&email.x-priority=777"));
countTest(3, "date=-1&expression=" . uri_escape("(file=$pwd/socks-https-example.pcap||file=$pwd/dns-mx.pcap)&&host=www.example.com"));
countTest(3, "date=-1&expression=" . uri_escape("(file=$pwd/socks-https-example.pcap||file=$pwd/dns-mx.pcap)&&tags=wisebyhost2&&mysql.ver=wisebyhost2mysqlversion&&test.ip=101.101.101.101"));

countTest(3, "date=-1&expression=" . uri_escape("(file=$pwd/socks5-rdp.pcap||file=$pwd/bt-udp.pcap||file=$pwd/bigendian.pcap)&&tags=ipwise"));
countTest(3, "date=-1&expression=" . uri_escape("(file=$pwd/socks5-rdp.pcap||file=$pwd/bt-udp.pcap||file=$pwd/bigendian.pcap)&&tags=ipwise2"));
countTest(2, "date=-1&expression=" . uri_escape("(file=$pwd/socks5-rdp.pcap||file=$pwd/bt-udp.pcap||file=$pwd/bigendian.pcap)&&ip=10.0.0.3"));
countTest(2, "date=-1&expression=" . uri_escape("(file=$pwd/socks5-rdp.pcap||file=$pwd/bt-udp.pcap||file=$pwd/bigendian.pcap)&&tags=wisebyip1&&irc.channel=wisebyip1channel&&email.x-priority=999"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/socks5-rdp.pcap||file=$pwd/bt-udp.pcap||file=$pwd/bigendian.pcap)&&ip=192.168.177.160"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/socks5-rdp.pcap||file=$pwd/bt-udp.pcap||file=$pwd/bigendian.pcap)&&tags=wisebyip2&&mysql.ver=wisebyip2mysqlversion&&test.ip=21.21.21.21"));

countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/socks5-rdp.pcap||file=$pwd/http-content-gzip.pcap)&&tags=md5wise"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/socks5-rdp.pcap||file=$pwd/http-content-gzip.pcap)&&tags=wisebymd51&&mysql.ver=wisebymd51mysqlversion&&test.ip=144.144.144.144"));

countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/https-generalizedtime.pcap||file=$pwd/http-content-gzip.pcap)&&tags=ja3wise"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/https-generalizedtime.pcap||file=$pwd/http-content-gzip.pcap)&&tags=wisebyja31&&mysql.ver=wisebyja31mysqlversion&&test.ip=155.155.155.155"));

countTest(2, "date=-1&expression=" . uri_escape("(file=$pwd/http-content-zip.pcap||file=$pwd/smtp-zip.pcap)&&tags=sha256wise"));
countTest(2, "date=-1&expression=" . uri_escape("(file=$pwd/http-content-zip.pcap||file=$pwd/smtp-zip.pcap)&&tags=wisebysha2561&&mysql.ver=wisebysha2561mysqlversion&&test.ip=1::2"));

countTest(2, "date=-1&expression=" . uri_escape("(file=$pwd/smtp-data-250.pcap||file=$pwd/smtp-data-521.pcap)&&tags=emailwise"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/smtp-data-250.pcap||file=$pwd/smtp-data-521.pcap)&&tags=wisesrcmatch"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/smtp-data-250.pcap||file=$pwd/smtp-data-521.pcap)&&tags=wisedstmatch"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/smtp-data-250.pcap||file=$pwd/smtp-data-521.pcap)&&email.dst=wiseadded1"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/smtp-data-250.pcap||file=$pwd/smtp-data-521.pcap)&&email.src=wiseadded2"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/smtp-data-250.pcap||file=$pwd/smtp-data-521.pcap)&&wise.str=house"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/smtp-data-250.pcap||file=$pwd/smtp-data-521.pcap)&&wise.str=boat"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/smtp-data-250.pcap||file=$pwd/smtp-data-521.pcap)&&wise.int=3"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/smtp-data-250.pcap||file=$pwd/smtp-data-521.pcap)&&wise.int=EXISTS!"));
countTest(2, "date=-1&expression=" . uri_escape("(file=$pwd/smtp-data-250.pcap||file=$pwd/smtp-data-521.pcap)&&wise.float=EXISTS!"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/smtp-data-250.pcap||file=$pwd/smtp-data-521.pcap)&&wise.float>=1.2345"));
countTest(2, "date=-1&expression=" . uri_escape("(file=$pwd/smtp-data-250.pcap||file=$pwd/smtp-data-521.pcap)&&wise.float<=1.2345"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/smtp-data-250.pcap||file=$pwd/smtp-data-521.pcap)&&wise.float=1.2345"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/smtp-data-250.pcap||file=$pwd/smtp-data-521.pcap)&&wise.float=-5.4321"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/smtp-data-250.pcap||file=$pwd/smtp-data-521.pcap)&&wise.float!=1.2345"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/smtp-data-250.pcap||file=$pwd/smtp-data-521.pcap)&&wise.int=1"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/http-500-head.pcap||file=$pwd/http-wrapped-header.pcap)&&http.referer=added1wise&&tags=firstmatchwise"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/http-500-head.pcap||file=$pwd/http-wrapped-header.pcap)&&http.user-agent=added2wise&&tags=secondmatchwise"));

#MAC
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/6-4-gre-ppp-udp-4-dns.pcap||file=$pwd/http-wrapped-header.pcap)&&tags=macwise"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/6-4-gre-ppp-udp-4-dns.pcap||file=$pwd/http-wrapped-header.pcap)&&tags=wisebymac1"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/6-4-gre-ppp-udp-4-dns.pcap||file=$pwd/http-wrapped-header.pcap)&&tags=wisebymac2"));

# fieldMap tests
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/socks5-rdp.pcap||file=$pwd/bt-udp.pcap||file=$pwd/bigendian.pcap||file=$pwd/v6-http.pcap)&&asset.src=wtest1"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/socks5-rdp.pcap||file=$pwd/bt-udp.pcap||file=$pwd/bigendian.pcap||file=$pwd/v6-http.pcap)&&asset.dst=wtest1"));
countTest(1, "date=-1&expression=" . uri_escape("(file=$pwd/socks5-rdp.pcap||file=$pwd/bt-udp.pcap||file=$pwd/bigendian.pcap||file=$pwd/v6-http.pcap)&&asset.src=wtest2"));
countTest(2, "date=-1&expression=" . uri_escape("(file=$pwd/socks5-rdp.pcap||file=$pwd/bt-udp.pcap||file=$pwd/bigendian.pcap||file=$pwd/v6-http.pcap)&&asset.src=wtest4"));


$wise = "[" . $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/dump/file:mac")->content . "]";
my @wise = sort { $a->{key} cmp $b->{key}} @{from_json($wise, {relaxed=>1})};
eq_or_diff(\@wise,
from_json('[
{"key":"00:12:1e:f2:61:3d","ops":
[{"field":"tags","len":7,"value":"macwise"},
{"field":"tags","len":10,"value":"wisebymac1"}]
},
{"key":"00:19:06:e6:82:c4","ops":
[{"field":"tags","len":7,"value":"macwise"},
{"field":"tags","len":10,"value":"wisebymac2"}]
}
]', {relaxed=>1}), "file:mac dump");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/mac/00:12:1e:f2:61:3d")->content;
eq_or_diff($wise, '[{"field":"tags","len":10,"value":"wisebymac1"},
{"field":"tags","len":7,"value":"macwise"}]',"mac query");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/file:mac/mac/00:12:1e:f2:61:3d")->content;
eq_or_diff($wise, '[{"field":"tags","len":10,"value":"wisebymac1"},
{"field":"tags","len":7,"value":"macwise"}]',"file:mac query");

# Splunk source (non-periodic, per-key oneshot search against mini-wise-source.js)
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/splunktest/66.66.66.66")->content;
$wise = [sort { $a->{value} cmp $b->{value}} @{from_json($wise)}];
eq_or_diff($wise, from_json('[{"field":"tags","len":14,"value":"splunk-malware"},
{"field":"tags","len":10,"value":"splunkwise"}]'), "splunk 66.66.66.66");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/splunktest/66.66.66.67")->content;
$wise = [sort { $a->{value} cmp $b->{value}} @{from_json($wise)}];
eq_or_diff($wise, from_json('[{"field":"tags","len":13,"value":"splunk-botnet"},
{"field":"tags","len":10,"value":"splunkwise"}]'), "splunk 66.66.66.67");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/splunktest/1.2.3.4")->content;
eq_or_diff($wise, '[]', "splunk miss");

# A key with whitespace could add search terms when the query doesn't quote
# %%SEARCHTERM%%, so it must never be searched for. Without this the mini splunk
# sees both ips in the search and returns both rows.
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/splunktest/66.66.66.66%2066.66.66.67")->content;
eq_or_diff($wise, '[]', "splunk key with space not searched");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/splunktest/66.66.66.66%22%20OR%20ip%3D%2266.66.66.67")->content;
eq_or_diff($wise, '[]', "splunk key with quote and spaces not searched");

# SPL has no escape for the * wildcard, so a key with one is never searched for.
# Without this 66.66.66.6* returns the 66.66.66.66 and 66.66.66.67 rows.
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/splunktest/66.66.66.6*")->content;
eq_or_diff($wise, '[]', "splunk key with * not searched");

# Databricks source (periodic full-table query, cached at startup, against mini-wise-source.js)
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/databrickstest/77.77.77.77")->content;
$wise = [sort { $a->{value} cmp $b->{value}} @{from_json($wise)}];
eq_or_diff($wise, from_json('[{"field":"tags","len":13,"value":"databricks-c2"},
{"field":"tags","len":14,"value":"databrickswise"}]'), "databricks 77.77.77.77");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/databrickstest/77.77.77.78")->content;
$wise = [sort { $a->{value} cmp $b->{value}} @{from_json($wise)}];
eq_or_diff($wise, from_json('[{"field":"tags","len":16,"value":"databricks-phish"},
{"field":"tags","len":14,"value":"databrickswise"}]'), "databricks 77.77.77.78");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/databrickstest/9.9.9.9")->content;
eq_or_diff($wise, '[]', "databricks miss");

# urlapi - the mini server echoes back what each url placeholder was replaced with.
# The value has $& so a replacement pattern would show, and base64 encodes to / + and == padding
my $key = 'http://example.com/a?b=$&c~~';
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/urlapitest/" . uri_escape($key))->content;
$wise = from_json($wise);
eq_or_diff($wise, from_json('[{"field":"urlapi.value","len":28,"value":"http://example.com/a?b=$&c~~"},
{"field":"urlapi.b64","len":40,"value":"aHR0cDovL2V4YW1wbGUuY29tL2E/Yj0kJmN+fg=="},
{"field":"urlapi.b64url","len":38,"value":"aHR0cDovL2V4YW1wbGUuY29tL2E_Yj0kJmN-fg"},
{"field":"tags","len":10,"value":"urlapiwise"}]'), "urlapi placeholders");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/urlapitest/miss")->content;
eq_or_diff($wise, '[]', "urlapi miss");

# A value of . or .. is a dot segment, the url parser would drop path segments
# and send the request to another path. Without this . returns the echo of
# /urlapi/Lg==/Lg, its base64 segments moved into the value
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/urlapitest/%2E")->content;
eq_or_diff($wise, '[]', "urlapi . not looked up");
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/urlapitest/%2E%2E")->content;
eq_or_diff($wise, '[]', "urlapi .. not looked up");

# mTLS: the mock is verified with caTrustFile (no insecure) and sent the client cert, whose key has a passphrase
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/urlapimtls/mtls")->content;
eq_or_diff(from_json($wise), from_json('[{"field":"urlapi.value","len":4,"value":"mtls"},
{"field":"urlapi.clientcn","len":18,"value":"arkime-test-client"},
{"field":"tags","len":10,"value":"urlapimtls"}]'), "urlapi mtls caTrustFile and clientKey/clientCert");

# urlapi:badtls has clientKey without clientCert so it isn't loaded, the /sources and /types checks below show it is absent
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/urlapibad/x")->content;
eq_or_diff($wise, '[]', "urlapi clientKey without clientCert not loaded");

# the section agent only serves its origin: a same-origin redirect keeps the client cert, a redirect to
# 127.0.0.1 (another origin than localhost) gets the system CAs, so the self-signed mock fails the lookup
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/urlapimtls/redirect-same")->content;
eq_or_diff(from_json($wise), from_json('[{"field":"urlapi.value","len":15,"value":"redirected-same"},
{"field":"urlapi.clientcn","len":18,"value":"arkime-test-client"},
{"field":"tags","len":10,"value":"urlapimtls"}]'), "urlapi same-origin redirect keeps the client cert");
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/urlapimtls/redirect-cross")->content;
eq_or_diff($wise, 'Not found', "urlapi cross-origin redirect does not get the section TLS settings");

$wise = "[" . $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/dump/databricks:test")->content . "]";
@wise = sort { $a->{key} cmp $b->{key}} @{from_json($wise, {relaxed=>1})};
eq_or_diff(\@wise, from_json('[
{"key":"77.77.77.77","ops":[{"field":"tags","len":14,"value":"databrickswise"},{"field":"tags","len":13,"value":"databricks-c2"}]},
{"key":"77.77.77.78","ops":[{"field":"tags","len":14,"value":"databrickswise"},{"field":"tags","len":16,"value":"databricks-phish"}]}
]', {relaxed=>1}), "databricks:test dump");

# MISP source (periodic paged bulk load against mini-wise-source.js)
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/misp:test/ip/10.66.0.1")->content;
eq_or_diff(from_json($wise), from_json('[{"field":"misp.server","len":4,"value":"test"},
{"field":"misp.event-id","len":2,"value":"42"},
{"field":"misp.event-id","len":2,"value":"43"},
{"field":"misp.event","len":15,"value":"Mini MISP Event"},
{"field":"misp.event","len":17,"value":"Second Mini Event"},
{"field":"misp.threat-level","len":4,"value":"high"},
{"field":"misp.threat-level","len":3,"value":"low"},
{"field":"misp.category","len":16,"value":"Network activity"},
{"field":"misp.org","len":7,"value":"MiniOrg"},
{"field":"misp.tag","len":9,"value":"tlp:green"},
{"field":"misp.tag","len":31,"value":"misp-galaxy:threat-actor=\"Mini\""},
{"field":"tags","len":8,"value":"mispwise"}]'), "misp ip merged across events");

$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/misp:test/ip/10.66.0.5")->content);
is($wise->[1]->{value}, "42", "misp domain|ip loads the ip");

$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/misp:test/domain/mini-misp.example.com")->content);
is($wise->[1]->{value}, "42", "misp domain|ip loads the lowercased domain");

$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/misp:test/md5/d41d8cd98f00b204e9800998ecf8427e")->content);
is($wise->[4]->{value}, "Payload delivery", "misp filename|md5 loads the lowercased md5");

$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/misp:test/url/" . uri_escape("mini-misp.example.com/evil/path"))->content);
is($wise->[1]->{value}, "42", "misp url loads without the scheme");

$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/misp:test/url/" . uri_escape("mini-misp.example.com/evil%20path"))->content);
is($wise->[1]->{value}, "44", "misp url lowercases the host");

$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/misp:test/url/" . uri_escape("noslash.example.com/"))->content);
is($wise->[1]->{value}, "44", "misp url without a path matches /");

$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/misp:test/ip/2001:db8::1")->content);
is($wise->[1]->{value}, "44", "misp ipv6 is canonicalized");

$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/misp:test/ip/10.67.0.9")->content);
is($wise->[1]->{value}, "44", "misp ip CIDR attribute matches");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/misp:test/ip/10.66.0.99")->content;
eq_or_diff($wise, '[]', "misp miss");

# MISP source in api mode, per item lookups cached by wise
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/misp:api/ip/10.66.0.1")->content;
eq_or_diff(from_json($wise), from_json('[{"field":"misp.server","len":3,"value":"api"},
{"field":"misp.event-id","len":2,"value":"42"},
{"field":"misp.event-id","len":2,"value":"43"},
{"field":"misp.event","len":15,"value":"Mini MISP Event"},
{"field":"misp.event","len":17,"value":"Second Mini Event"},
{"field":"misp.threat-level","len":4,"value":"high"},
{"field":"misp.threat-level","len":3,"value":"low"},
{"field":"misp.category","len":16,"value":"Network activity"},
{"field":"misp.org","len":7,"value":"MiniOrg"},
{"field":"misp.tag","len":9,"value":"tlp:green"},
{"field":"misp.tag","len":31,"value":"misp-galaxy:threat-actor=\"Mini\""},
{"field":"tags","len":7,"value":"mispapi"}]'), "misp api ip merged across events");

$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/misp:api/domain/MINI-misp.example.com")->content);
is($wise->[1]->{value}, "42", "misp api domain matches half of domain|ip");

$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/misp:api/md5/d41d8cd98f00b204e9800998ecf8427e")->content);
is($wise->[4]->{value}, "Payload delivery", "misp api md5 matches half of filename|md5");

$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/misp:api/url/" . uri_escape("mini-misp.example.com/evil/path"))->content);
is($wise->[1]->{value}, "42", "misp api url matches with a scheme added");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/misp:api/ip/10.0.0.1")->content;
eq_or_diff($wise, '[]', "misp api onlyIPs skips lookup");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/misp:api/url/%25")->content;
eq_or_diff($wise, '[]', "misp api never sends a wildcard");

$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/misp:api/url/" . uri_escape("mini-misp.example.com/evil%20path"))->content);
is($wise->[1]->{value}, "44", "misp api url allows escapes in the path");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/misp:api/url/" . uri_escape("mini-misp.example.com/evil%2"))->content;
eq_or_diff($wise, '[]', "misp api url rejects a bare %");

$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/misp:api/url/" . uri_escape("noslash.example.com/"))->content);
is($wise->[1]->{value}, "44", "misp api url matches without the trailing /");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/misp:api/email/" . uri_escape("&&x\@example.com"))->content;
eq_or_diff($wise, '[]', "misp api never sends &&");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/misp:api/email/" . uri_escape("a||x\@example.com"))->content;
eq_or_diff($wise, '[]', "misp api never sends ||");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/misp:api/ip/10.66.0.99")->content;
eq_or_diff($wise, '[]', "misp api miss");

# MISP matches either half of a composite, only the half of the asked type counts
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/misp:api/domain/10.66.0.5")->content;
eq_or_diff($wise, '[]', "misp api domain does not match the ip half of domain|ip");

$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/misp:api/ip/10.66.0.5")->content);
is($wise->[1]->{value}, "42", "misp api ip matches the ip half of domain|ip");

# SourceIP.io source, keyed batch lookups against mini-wise-source.js
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/sourceip/ip/3.5.140.1")->content;
eq_or_diff(from_json($wise), from_json('[{"field":"sourceip.provider","len":10,"value":"Amazon EC2"}]'), "sourceip provider");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/sourceip/ip/3.5.140.2")->content;
eq_or_diff(from_json($wise), from_json('[{"field":"sourceip.provider","len":8,"value":"Mini CDN"},{"field":"sourceip.provider","len":10,"value":"Amazon EC2"}]'), "sourceip providers once each");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/sourceip/ip/2600:1f18:7a00::1")->content;
eq_or_diff(from_json($wise), from_json('[{"field":"sourceip.provider","len":10,"value":"Amazon EC2"}]'), "sourceip ipv6 provider");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/sourceip/ip/3.5.140.3")->content;
eq_or_diff($wise, '[]', "sourceip no provider");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/sourceip/ip/192.168.77.1")->content;
eq_or_diff($wise, '[]', "sourceip doesn't send private IPs");

# Sources
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/sources")->content;
eq_or_diff($wise, '["databricks:test","elasticsearch:sessions","fieldactions:test","file:code","file:domain","file:email","file:ip","file:ipcsv","file:ipjson","file:ipjsonl","file:ipjsonnested","file:ja3","file:mac","file:md5","file:sha256","file:url","misp:api","misp:test","reversedns","sourceip","splunk:test","url:aws-ips","url:gcloud-ips4","url:gcloud-ips6","urlapi:mtls","urlapi:test","valueactions:test"]',"/sources");

# Types
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/types")->content;
eq_or_diff($wise, '["databrickstest","domain","email","ip","ja3","mac","md5","sessionstest","sha256","splunktest","url","urlapimtls","urlapitest"]',"types");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/types/file:ip")->content;
eq_or_diff($wise, '["ip"]',"types file:ip");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/types/unknown")->content;
eq_or_diff($wise, '[]',"types unknown");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/types/reversedns")->content;
eq_or_diff($wise, '["ip"]',"types reversedns");

# Stats
$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/stats")->content);
ok (exists $wise->{"sources"});
ok (exists $wise->{"types"});

$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/stats?search=domain")->content);
is (scalar @{$wise->{"sources"}}, 1);
is (scalar @{$wise->{"types"}}, 1);

my $wise2 = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/stats?search=do.*n")->content);

eq_or_diff($wise, $wise2);

# Stats with invalid regex should not crash
$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/stats?search=(?:")->content);
ok (exists $wise->{"sources"}, "invalid regex returns sources");
ok (exists $wise->{"types"}, "invalid regex returns types");

# Get
$wise = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8081/get", Content => "XXX")->content;
is ($wise, 'Received malformed packet');

# hashes[a]=b parses as an object, it used to throw and stop wise
my $getQuery = pack("Cn/a*", 0, "10.0.0.1");
$wise = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8081/get?ver=2&hashes[a]=b", Content => $getQuery);
is ($wise->code, 200, "get hashes object");
$wise = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8081/get?ver=2&hashes=abc,def", Content => $getQuery);
is ($wise->code, 200, "get still up after hashes object");

# Capture sends at most 512 items, more than 2048 or a body over 1M is refused
$wise = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8081/get?ver=2", Content => $getQuery x 2048);
is ($wise->code, 200, "get 2048 queries");
$wise = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8081/get?ver=2", Content => $getQuery x 2049);
is ($wise->code, 413, "get 2049 queries refused");
$wise = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8081/get?ver=2", Content => "\0" x (1024 * 1024 + 1));
is ($wise->code, 413, "get body over 1M refused");

# The op count is one byte, a lookup with 300 values is cut to 255 ops so the
# next item in the same /get still decodes as its own
$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/ip/10.20.30.77")->content);
is (scalar @{$wise}, 255, "300 values cut to 255 ops");

my $fieldsMd5 = substr($ArkimeTest::userAgent->post("http://$ArkimeTest::host:8081/get?ver=2", Content => $getQuery)->content, 8, 32);
$wise = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8081/get?ver=2&hashes=$fieldsMd5", Content => pack("Cn/a*", 0, "10.20.30.77") . pack("Cn/a*", 0, "10.0.0.3"))->content;
my $offset = 42;
my @items;
for (1..2) {
    my $cnt = ord(substr($wise, $offset++, 1));
    my @vals;
    for (1..$cnt) {
        my $len = ord(substr($wise, $offset + 1, 1));
        push(@vals, substr($wise, $offset + 2, $len - 1));
        $offset += 2 + $len;
    }
    push(@items, \@vals);
}
is (scalar @{$items[0]}, 255, "get 300 values cut to 255 ops");
is ($offset, length($wise), "get decodes every byte");
eq_or_diff([sort @{$items[1]}], [sort qw(999 ipwise ipwise2 ipwisecsv wisebyip1 wisebyip1channel wtest1)], "get item after 255 ops decodes as its own");

# Only the strings in a hashes array are used, the fields md5 beside an object still skips the fields
$wise = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8081/get?ver=2&hashes[0]=$fieldsMd5&hashes[1][a]=b", Content => $getQuery)->content;
is (length($wise), 43, "get hashes array with an object still matches the fields md5");

# A full capture request to a source that takes 1.5 seconds per lookup still
# finishes within the 5 second request timeout, so all 512 run at once
my $slowRun = time() . "-$$";
my $slowQuery = join("", map { pack("Ca*n/a*", 0x80 | length("urlapitest"), "urlapitest", "slow-$slowRun-$_") } (1..512));
$wise = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8081/get?ver=2", Content => $slowQuery);
is ($wise->code, 200, "get 512 slow lookups within the timeout");

# Views
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/views")->content;
eq_or_diff(from_json($wise), from_json('{"misp":"if (session.misp)\\n  div.sessionDetailMeta.bold MISP\\n  dl.sessionDetailMeta\\n    +arrayList(session.misp, \'server\', \'Server\', \'misp.server\')\\n    +arrayList(session.misp, \'eventId\', \'Event Id\', \'misp.event-id\')\\n    +arrayList(session.misp, \'event\', \'Event\', \'misp.event\')\\n    +arrayList(session.misp, \'threatLevel\', \'Threat Level\', \'misp.threat-level\')\\n    +arrayList(session.misp, \'category\', \'Category\', \'misp.category\')\\n    +arrayList(session.misp, \'org\', \'Org\', \'misp.org\')\\n    +arrayList(session.misp, \'tag\', \'Tag\', \'misp.tag\')\\n","sourceip":"if (session.sourceip)\\n  div.sessionDetailMeta.bold SourceIP.io\\n  dl.sessionDetailMeta\\n    +arrayList(session.sourceip, \'provider\', \'SourceIP.io Provider\', \'sourceip.provider\')\\n","cloud":"if (session.cloud)\\n  div.sessionDetailMeta.bold Public Cloud\\n  dl.sessionDetailMeta\\n    +arrayList(session.cloud, \'service\', \'Service\', \'cloud.service\')\\n    +arrayList(session.cloud, \'region\', \'Region\', \'cloud.region\')\\n","file:email":"if (session.wise)\\n  div.sessionDetailMeta.bold Wise\\n  dl.sessionDetailMeta\\n    +arrayList(session.wise, \'str\', \'Str\', \'wise.str\')\\n    +arrayList(session.wise, \'int\', \'Int\', \'wise.int\')\\n    +arrayList(session.wise, \'float\', \'Float\', \'wise.float\')\\n","file:mac":"if (session.nosuch.field)\\n  div.sessionDetailMeta.bold Throws\\n"}'), "views");

# Field names in each language, source.misp.i18n.json beside source.misp.js and file:email's i18n setting
$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/i18n")->content);
is($wise->{en}->{fields}->{'misp.server'}->{name}, "Server", "i18n from source.misp.i18n.json");
is($wise->{en}->{groups}->{misp}, "MISP", "i18n group from source.misp.i18n.json");
is($wise->{en}->{fields}->{'wise.str'}->{name}, "String", "i18n from a section's i18n file");
eq_or_diff($wise->{de}->{fields}->{'wise.str'}, {name => "Zeichenkette"}, "i18n de from a section's i18n file");
is($wise->{de}->{strings}->{'file:email.title'}, "WISE-Test", "i18n de string");
is($wise->{de}->{fields}->{'misp.event'}->{name}, "Ereignis", "i18n de from source.misp.i18n.json");

# Fields
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/fields")->content;
is(length($wise), 1975);

my $info = viewerGet("/api/fields");
eq_or_diff($info->{"wise.int.cnt"}, from_json('{"friendlyName":"Int Cnt","type":"integer","exp":"wise.int.cnt","help":"Unique number of Help Int","dbField":"wise.intCnt","group":"wise","dbField2":"wise.intCnt"}'));

# Field Actions
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/fieldActions")->content;
eq_or_diff($wise, '{"ASDFWISE":{"url":"https://www.asdf.com?expression=%EXPRESSION%&date=%DATE%&field=%FIELD%&dbField=%DBFIELD%","name":"Field Action %FIELDNAME%!","category":"ip","users":{"admin":1,"sac-test1":1},"notUsers":{"test101":1}},"ALLTESTWISE":{"url":"http://www.example.com","name":"AllWiseTest","all":true}}');

# Value Actions
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/valueActions")->content;
eq_or_diff($wise, '{"misp-test":{"name":"MISP test Event","url":"https://localhost:9998/events/view/%TEXT%","fields":"misp.event-id"},"misp-api":{"name":"MISP api Event","url":"https://localhost:9998/events/view/%TEXT%","fields":"misp.event-id"},"sourceip":{"name":"SourceIP.io","url":"https://sourceip.io/lookup?ip=%TEXT%","category":"ip"},"VTIP":{"url":"https://www.virustotal.com/en/ip-address/%TEXT%/information/","name":"Virus Total IP","category":"ip"},"VTHOST":{"url":"https://www.virustotal.com/en/domain/%HOST%/information/","name":"Virus Total Host","category":"host"},"VTURL":{"url":"https://www.virustotal.com/latest-scan/%URL%","name":"Virus Total URL","category":"url"},"USERTEST":{"url":"https://example.com","name":"usertest","category":"url","users":{"sac-test1":1},"notUsers":{"test101":1}},"ALLTESTWISE":{"url":"http://www.example.com","name":"AllWiseTest","all":true}}');

# __proto__
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/file:mac/__proto__/00:12:1e:f2:61:3d")->content;
is($wise, 'Not found');

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/__proto__/00:12:1e:f2:61:3d")->content;
is($wise, 'Not found');

# test code
$wise = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8081/regressionTests/checkCode")->content;
eq_or_diff($wise, '{"success":false,"text":"Not authorized, check log file"}');

$wise = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8081/regressionTests/checkCode", Content => '{"configCode": ""}', "Content-Type" => "application/json;charset=UTF-8")->content;
eq_or_diff($wise, '{"success":false,"text":"Not authorized, check log file"}');

$wise = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8081/regressionTests/checkCode", Content => '{"configCode": "theCode"}', "Content-Type" => "application/json;charset=UTF-8")->content;
eq_or_diff($wise, '{"success":false,"text":"Not authorized, check log file"}');

$wise = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8081/regressionTests/checkCode", Content => '{"configCode": "thecode"}', "Content-Type" => "application/json;charset=UTF-8")->content;
eq_or_diff($wise, '{"success":true,"text":"Authorized"}');

# Set up TOTP for wiseAdmin user via viewer API
my $wiseAdminToken = getTokenCookie('wiseAdmin');
my $json = viewerPostToken("/api/user/totp/setup?arkimeRegressionUser=wiseAdmin", '{}', $wiseAdminToken);
ok($json->{success}, "TOTP setup for wiseAdmin");
my $totpSecret = $json->{secret};
my $totpCode = generate_totp($totpSecret);
$json = viewerPostToken("/api/user/totp/confirm?arkimeRegressionUser=wiseAdmin", '{"code": "' . $totpCode . '"}', $wiseAdminToken);
ok($json->{success}, "TOTP confirm for wiseAdmin");

# test checkCode with TOTP - need to authenticate as wiseAdmin first (uses checkCodeAuth which has auth)
$ArkimeTest::userAgent->credentials( "$ArkimeTest::host:8081", 'Moloch', 'wiseAdmin', 'wiseAdmin' );
$totpCode = generate_totp($totpSecret);
$wise = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8081/regressionTests/checkCodeAuth", Content => '{"configCode": "' . $totpCode . '"}', "Content-Type" => "application/json;charset=UTF-8")->content;
eq_or_diff($wise, '{"success":true,"text":"Authorized"}');

# clear credentials for subsequent tests
$ArkimeTest::userAgent->credentials( "$ArkimeTest::host:8081", 'Moloch', '', '' );

#### Web

# config defs
$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/config/defs")->content);
ok (exists $wise->{wiseService});

# get config before adding credentials
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/config/get");
is ($wise->code, 401);
is ($wise->content, 'Unauthorized');

$wise = $ArkimeTest::userAgent->put("http://$ArkimeTest::host:8081/config/save", Content => to_json({configCode => "thecode"}), "Content-Type" => "application/json;charset=UTF-8");
is ($wise->code, 401);
is ($wise->content, 'Unauthorized');

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/source/file:ip/get");
is ($wise->code, 401);
is ($wise->content, 'Unauthorized');

$wise = $ArkimeTest::userAgent->put("http://$ArkimeTest::host:8081/source/file:ip/put", Content => to_json({configCode => "thecode"}), "Content-Type" => "application/json;charset=UTF-8");
is ($wise->code, 401);
is ($wise->content, 'Unauthorized');

# /api/user requires auth
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/api/user");
is ($wise->code, 401, "/api/user unauthenticated returns 401");
is ($wise->content, 'Unauthorized');

##### wiseUser
$ArkimeTest::userAgent->credentials( "$ArkimeTest::host:8081", 'Moloch', 'wiseUser', 'wiseUser' );

# get config
$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/config/get")->content);
ok ($wise->{success});
ok (exists $wise->{config});
my $config = $wise->{config};

# headers often hold API keys, so they are hidden like a password
is ($config->{"urlapi:test"}->{headers}, "********", "urlapi headers hidden");

# /api/user as wiseUser - should succeed and not include wiseAdmin role
$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/api/user")->content);
is ($wise->{userId}, 'wiseUser', "/api/user wiseUser userId");
ok (grep { $_ eq 'wiseUser' } @{$wise->{roles}}, "/api/user wiseUser has wiseUser role");
ok (!(grep { $_ eq 'wiseAdmin' } @{$wise->{roles}}), "/api/user wiseUser does not have wiseAdmin role");

# save config - wiseUser
$wise = $ArkimeTest::userAgent->put("http://$ArkimeTest::host:8081/config/save", Content => to_json({configCode => "thecode"}), "Content-Type" => "application/json;charset=UTF-8")->content;
eq_or_diff($wise, '{"success":false,"text":"Not authorized, check log file"}');

$wise = $ArkimeTest::userAgent->put("http://$ArkimeTest::host:8081/config/save", Content => to_json({config => $config, configCode => "thecode"}), "Content-Type" => "application/json;charset=UTF-8")->content;
eq_or_diff($wise, '{"success":false,"text":"Not authorized, check log file"}');

# Check appversion
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/api/appversion");
$wise = from_json($wise->content);
is($wise->{app}, "wiseService", "wise appversion app field");

##### wiseAdmin
$ArkimeTest::userAgent->credentials( "$ArkimeTest::host:8081", 'Moloch', 'wiseAdmin', 'wiseAdmin' );

# /api/user as wiseAdmin - should include wiseAdmin role
$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/api/user")->content);
is ($wise->{userId}, 'wiseAdmin', "/api/user wiseAdmin userId");
ok (grep { $_ eq 'wiseAdmin' } @{$wise->{roles}}, "/api/user wiseAdmin has wiseAdmin role");

# save config - wiseAdmin
$wise = $ArkimeTest::userAgent->put("http://$ArkimeTest::host:8081/config/save", Content => to_json({configCode => "thecode"}), "Content-Type" => "application/json;charset=UTF-8")->content;
eq_or_diff($wise, '{"success":false,"text":"Missing config"}');

$wise = $ArkimeTest::userAgent->put("http://$ArkimeTest::host:8081/config/save", Content => to_json({config => $config, configCode => "thecode"}), "Content-Type" => "application/json;charset=UTF-8")->content;
eq_or_diff($wise, '{"success":true,"text":"Would save, but regressionTests"}');

# save config - section type that is an Object property must be unknown, not a 500
$wise = $ArkimeTest::userAgent->put("http://$ArkimeTest::host:8081/config/save", Content => to_json({config => {"__proto__:test" => {"type" => "ip"}}, configCode => "thecode"}), "Content-Type" => "application/json;charset=UTF-8")->content;
eq_or_diff($wise, '{"success":false,"text":"Unknown section type __proto__"}');

$wise = $ArkimeTest::userAgent->put("http://$ArkimeTest::host:8081/config/save", Content => to_json({config => {"constructor:test" => {"type" => "ip"}}, configCode => "thecode"}), "Content-Type" => "application/json;charset=UTF-8")->content;
eq_or_diff($wise, '{"success":false,"text":"Unknown section type constructor"}');

# Changing the banner needs the cookie token, like the other apis the web page calls
$wise = $ArkimeTest::userAgent->put("http://$ArkimeTest::host:8081/api/banner", Content => '{"type":"bogus"}', "Content-Type" => "application/json;charset=UTF-8");
is ($wise->code, 500, "banner without a token");
eq_or_diff(from_json($wise->content), {success => JSON::false, text => "Missing token"}, "banner without a token text");
my ($wiseToken) = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/api/user")->header("Set-Cookie") =~ /WISE-COOKIE=([^;]*)/;
$wise = from_json($ArkimeTest::userAgent->put("http://$ArkimeTest::host:8081/api/banner", Content => '{"type":"bogus"}', "Content-Type" => "application/json;charset=UTF-8", "x-wise-cookie" => uri_unescape($wiseToken))->content);
is ($wise->{success}, 0, "bad banner with a token is refused");
isnt ($wise->{text}, "Missing token", "banner token accepted");

#### The elasticsearch source on Arkime sessions, on whatever sessions db this run uses
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/elasticsearch:sessions/sessionstest/10.0.0.32")->content;
eq_or_diff([sort { $a->{value} cmp $b->{value} } @{from_json($wise)}], from_json('[
{"field":"asset","len":9,"value":"10.0.0.33"},
{"field":"host.http","len":15,"value":"js.navigator.io"},
{"field":"tags","len":12,"value":"sessionswise"}
]'), "fields of the newest session with the ip");
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/elasticsearch:sessions/sessionstest/192.0.2.250")->content;
is($wise, '[]', "no session with the ip");

#### Web config trust, tests/wise.webconfig.yml trusts /tmp/arkime-wise-trust
my $trustDir = "/tmp/arkime-wise-trust";
system("rm -rf $trustDir; mkdir -p $trustDir");
symlink(getcwd() . "/../common", "$trustDir/linkcommon");
symlink(getcwd(), "$trustDir/linkdata");

# Save $config with a change made by $change
sub wiseSave {
    my ($change) = @_;
    my $c = from_json(to_json($config));
    $change->($c);
    return from_json($ArkimeTest::userAgent->put("http://$ArkimeTest::host:8081/config/save", Content => to_json({config => $c, configCode => "thecode"}), "Content-Type" => "application/json;charset=UTF-8")->content);
}
my $wouldSave = {success => JSON::true, text => "Would save, but regressionTests"};

# An ini file loads a section name without its spaces, so it would change a section it wasn't checked against
eq_or_diff(wiseSave(sub { $_[0]->{"file:new "} = {file => "$trustDir/new.csv", type => "ip"}; }), {success => JSON::false, text => 'Section "file:new " can\'t start or end with a space'}, "section name ends with a space");
eq_or_diff(wiseSave(sub { $_[0]->{" cache"} = {type => "memory"}; }), {success => JSON::false, text => 'Section " cache" can\'t start or end with a space'}, "section name starts with a space");

# Only the config file can change the auth, users db and sourcePath settings
eq_or_diff(wiseSave(sub { $_[0]->{wiseService}->{authMode} = "anonymous"; }), {success => JSON::false, text => "Section wiseService authMode can only be changed in the config file, not from the web page", i18n => "wise.config.trust.lockedSection", i18nParams => {section => "wiseService", keys => "authMode"}}, "authMode is locked");
is(wiseSave(sub { $_[0]->{wiseService}->{sourcePath} = "$trustDir/"; })->{i18n}, "wise.config.trust.lockedSection", "sourcePath is locked");
is(wiseSave(sub { delete $_[0]->{wiseService}->{usersElasticsearch}; })->{i18n}, "wise.config.trust.lockedSection", "users db can't be removed");
is(wiseSave(sub { $_[0]->{wiseService}->{esClientKey} = "$trustDir/x.key"; })->{i18n}, "wise.config.trust.lockedSection", "users db client key is locked");
eq_or_diff(wiseSave(sub { delete $_[0]->{wiseService}; }), $wouldSave, "wiseService can't be removed, it is kept");

# The other wiseService settings can change, with their paths checked
eq_or_diff(wiseSave(sub { $_[0]->{wiseService}->{port} = "8082"; }), $wouldSave, "wiseService port can change");
is(wiseSave(sub { $_[0]->{wiseService}->{keyFile} = "/etc/ssl/x.key"; })->{i18n}, "wise.config.trust.untrustedDir", "wiseService keyFile");
eq_or_diff(wiseSave(sub { $_[0]->{wiseService}->{certFile} = "$trustDir/x.crt"; }), $wouldSave, "wiseService certFile in trusted dir");

# cache can change, with its hosts and paths checked
eq_or_diff(wiseSave(sub { $_[0]->{cache}->{type} = "redis"; }), $wouldSave, "cache type can change");
is(wiseSave(sub { $_[0]->{cache}->{redisURL} = "redis://evil.example:6379/0"; })->{i18n}, "wise.config.trust.untrustedHost", "cache redis host");
eq_or_diff(wiseSave(sub { $_[0]->{cache}->{redisURL} = "redis://cache.trusted.example:6379/0"; }), $wouldSave, "cache trusted redis host");
is(wiseSave(sub { $_[0]->{cache}->{memcachedURL} = "memcached://u:p\@evil.example:11211,u:p\@localhost"; })->{i18nParams}->{value}, "evil.example", "cache memcached each server checked");
eq_or_diff(wiseSave(sub { $_[0]->{cache}->{memcachedURL} = "memcached://localhost:11211"; }), $wouldSave, "new host, the hidden redisURL keeps its own host");
is(wiseSave(sub { $_[0]->{cache}->{type} = "lmdb"; $_[0]->{cache}->{lmdbDir} = "/var/tmp/lmdb"; })->{i18n}, "wise.config.trust.untrustedDir", "cache lmdbDir");
is(wiseSave(sub { $_[0]->{cache}->{type} = "sqlite"; $_[0]->{cache}->{sqliteFile} = "$trustDir/../cache.db"; })->{i18n}, "wise.config.trust.dotDot", "cache sqliteFile");

# Paths must be absolute, without .., in a trusted directory and not lead into Arkime code
eq_or_diff(wiseSave(sub { $_[0]->{"file:new"} = {file => "$trustDir/new.csv", type => "ip"}; }), $wouldSave, "new file in trusted dir");
ok(-f "$trustDir/new.csv", "new file created");
unlink("$trustDir/new.csv");
eq_or_diff(wiseSave(sub { $_[0]->{"file:new"} = {file => "$trustDir/new.csv", type => "ip"}; $_[0]->{"file:new2"} = {file => "$trustDir/new.csv", type => "ip"}; }), $wouldSave, "two new sources with one new file");
ok(-f "$trustDir/new.csv", "shared new file created");
unlink("$trustDir/new.csv");
eq_or_diff(wiseSave(sub { $_[0]->{"file:new"} = {file => "/etc/passwd", type => "ip"}; }), {success => JSON::false, text => "Section file:new file: /etc/passwd is not in a directory listed in the WISE trust file", i18n => "wise.config.trust.untrustedDir", i18nParams => {section => "file:new", key => "file", value => "/etc/passwd"}}, "file outside trusted dirs");
is(wiseSave(sub { $_[0]->{"file:new"} = {file => "$trustDir/../arkime-wise-trust/x.csv", type => "ip"}; })->{i18n}, "wise.config.trust.dotDot", "file with ..");
is(wiseSave(sub { $_[0]->{"file:new"} = {file => "../tests/ip.wise", type => "ip"}; })->{i18n}, "wise.config.trust.notAbsolute", "relative file");
is(wiseSave(sub { $_[0]->{"file:new"} = {file => " $trustDir/x.csv", type => "ip"}; })->{i18n}, "wise.config.trust.badValue", "file with a leading space");
is(wiseSave(sub { $_[0]->{"file:new"} = {file => "$trustDir/linkcommon/auth.js", type => "ip"}; })->{i18n}, "wise.config.trust.deniedPath", "file linked into common");
is(wiseSave(sub { $_[0]->{"file:new"} = {file => "$trustDir/wise-include.ini", type => "ip"}; })->{i18n}, "wise.config.trust.deniedPath", "an includes file, even one that doesn't exist yet");
ok(! -e "$trustDir/wise-include.ini", "the includes file wasn't created");
eq_or_diff(wiseSave(sub { $_[0]->{"file:new"} = {file => "$trustDir/linkdata/ip.wise", type => "ip"}; }), $wouldSave, "file linked into trusted dir");
is(wiseSave(sub { $_[0]->{"file:ip"}->{file} = "/etc/hosts"; })->{i18n}, "wise.config.trust.untrustedDir", "changed file of existing source");

# Hosts must be listed, the unchanged url:aws-ips host isn't and still saves above
eq_or_diff(wiseSave(sub { $_[0]->{"url:new"} = {url => "https://localhost.evil.com/x", type => "ip"}; }), {success => JSON::false, text => "Section url:new url: localhost.evil.com is not a host listed in the WISE trust file", i18n => "wise.config.trust.untrustedHost", i18nParams => {section => "url:new", key => "url", value => "localhost.evil.com"}}, "localhost prefix isn't localhost");
is(wiseSave(sub { $_[0]->{"url:new"} = {url => "http://evil.example\\\@localhost/", type => "ip"}; })->{i18n}, "wise.config.trust.badValue", "backslash in the host");
eq_or_diff(wiseSave(sub { $_[0]->{"url:new"} = {url => "https://feed.trusted.example/x.json", type => "ip"}; }), $wouldSave, "trusted domain");
eq_or_diff(wiseSave(sub { $_[0]->{"url:new"} = {url => "http://10.10.3.4/x.json", type => "ip"}; }), $wouldSave, "trusted CIDR");
is(wiseSave(sub { $_[0]->{"misp:test"}->{url} = "https://evil.example"; })->{i18n}, "wise.config.trust.untrustedHost", "changed url of existing source");
is(wiseSave(sub { $_[0]->{"splunk:test"}->{host} = "evil.example"; })->{i18n}, "wise.config.trust.untrustedHost", "changed host of existing source");

# A sessions db is a directory for arkstore and a host for the others
is(wiseSave(sub { $_[0]->{"elasticsearch:sessions"}->{sessionsDbUrl} = "arkstore:///opt/arkime/arkstore"; })->{i18n}, "wise.config.trust.untrustedDir", "arkstore outside trusted dirs");
is(wiseSave(sub { $_[0]->{"elasticsearch:sessions"}->{sessionsDbUrl} = "arkstore://$trustDir/../x"; })->{i18n}, "wise.config.trust.dotDot", "arkstore with ..");
eq_or_diff(wiseSave(sub { $_[0]->{"elasticsearch:sessions"}->{sessionsDbUrl} = "arkstore://$trustDir/store"; }), $wouldSave, "arkstore in trusted dir");
is(wiseSave(sub { $_[0]->{"elasticsearch:sessions"}->{sessionsDbUrl} = "clickhouse://evil.example:8123"; })->{i18n}, "wise.config.trust.untrustedHost", "ClickHouse host");
eq_or_diff(wiseSave(sub { $_[0]->{"elasticsearch:sessions"}->{sessionsDbUrl} = "clickhouse://localhost:8123"; }), $wouldSave, "ClickHouse trusted host");

# Only plain urls, hosts and ports, the clients parse anything else their own way
is(wiseSave(sub { $_[0]->{"splunk:test"}->{port} = "8089\@evil.example:443"; })->{i18n}, "wise.config.trust.badValue", "port is only digits");
is(wiseSave(sub { $_[0]->{"splunk:test"}->{host} = "localhost:x\@evil.example"; })->{i18n}, "wise.config.trust.badValue", "host is only host:port");
is(wiseSave(sub { $_[0]->{cache}->{redisURL} = "redis-cluster://evil.example:6379:\@localhost/0"; })->{i18n}, "wise.config.trust.badValue", "redis-cluster password must start with :");
is(wiseSave(sub { $_[0]->{cache}->{memcachedURL} = "memcached://localhost/x\@evil.example:11211"; })->{i18n}, "wise.config.trust.badValue", "no @ after the servers");
is(wiseSave(sub { $_[0]->{"misp:test"}->{url} = "https://localhost/x://usersElasticsearch/arkime_users/_doc/admin"; })->{i18n}, "wise.config.trust.badValue", "no second ://");
is(wiseSave(sub { $_[0]->{"file:ip"}->{format} = "bad"; })->{i18n}, "wise.config.trust.badValue", "the field regex is checked");
is(wiseSave(sub { $_[0]->{cache}->{memcachedURL} = "memcached://localhost/,evil.example:11211"; })->{i18n}, "wise.config.trust.badValue", "nothing after the memcached servers");
is(wiseSave(sub { $_[0]->{cache}->{redisURL} = "redis-sentinel://a:b\@localhost,evil.example:26379:\@localhost/name/0"; })->{i18n}, "wise.config.trust.badValue", "only the first sentinel has a password");
is(wiseSave(sub { $_[0]->{cache}->{redisURL} = "redis-sentinel://localhost/a:b\@evil.example/name/0"; })->{i18n}, "wise.config.trust.badValue", "sentinel password after the servers");
is(wiseSave(sub { $_[0]->{cache}->{redisURL} = "redis-sentinel://localhost//redis-sentinel://evil.example/name/0"; })->{i18n}, "wise.config.trust.badValue", "second redis-sentinel url in the path");
is(wiseSave(sub { $_[0]->{cache}->{redisURL} = "redis-sentinel://localhost,http://localhost/redis-sentinel://evil.example/name/0"; })->{i18n}, "wise.config.trust.badValue", "redis-sentinel url in a url list");
is(wiseSave(sub { $_[0]->{cache}->{redisURL} = "redis-cluster://localhost/x/redis-cluster://evil.example/0"; })->{i18n}, "wise.config.trust.badValue", "second redis-cluster url in the path");
is(wiseSave(sub { $_[0]->{cache}->{memcachedURL} = "memcached://localhost,http://localhost/,evil.example:11211"; })->{i18n}, "wise.config.trust.badValue", "memcached server after a url list");
eq_or_diff(wiseSave(sub { $_[0]->{"url:new"} = {url => "http://localhost/feed?user=me\@example.com&next=https://localhost/x", type => "ip"}; }), $wouldSave, "http query can have @ and ://");

# A scraped url is checked as prefix + match + suffix
is(wiseSave(sub { $_[0]->{"url:aws-ips"}->{urlScrapeRedirect} = ".*"; $_[0]->{"url:aws-ips"}->{urlScrapePrefix} = "http://"; $_[0]->{"url:aws-ips"}->{urlScrapeSuffix} = "evil.example/x"; })->{i18n}, "wise.config.trust.untrustedHost", "url scrape suffix can't pick the host");
is(wiseSave(sub { $_[0]->{"url:aws-ips"}->{urlScrapeRedirect} = "http://"; $_[0]->{"url:aws-ips"}->{urlScrapeSuffix} = "evil.example/x"; })->{i18n}, "wise.config.trust.badValue", "url scrape suffix without a prefix can't pick the host");
eq_or_diff(wiseSave(sub { $_[0]->{"url:aws-ips"}->{urlScrapeRedirect} = "https://[^\"]*"; $_[0]->{"url:aws-ips"}->{urlScrapeSuffix} = "?raw=1"; }), $wouldSave, "url scrape suffix without a prefix can add a query");

# A hidden secret is never sent to a new host
eq_or_diff(wiseSave(sub { $_[0]->{"misp:test"}->{url} = "https://other.trusted.example"; }), {success => JSON::false, text => "Section misp:test has a new host, so type key again", i18n => "wise.config.trust.retypeSecret", i18nParams => {section => "misp:test", keys => "key"}}, "new host needs the key again");
eq_or_diff(wiseSave(sub { $_[0]->{"misp:test"}->{url} = "https://other.trusted.example"; $_[0]->{"misp:test"}->{key} = "newkey"; }), $wouldSave, "new host with the key typed");
is(wiseSave(sub { $_[0]->{"misp:test"}->{url} = "https://other.trusted.example#\@localhost:9998"; })->{i18n}, "wise.config.trust.retypeSecret", "a # ends the host, the old host after it doesn't keep the key");
is(wiseSave(sub { $_[0]->{"misp:test"}->{url} = "https://other.trusted.example?\@localhost:9998"; })->{i18n}, "wise.config.trust.retypeSecret", "a ? ends the host, the old host after it doesn't keep the key");
eq_or_diff(wiseSave(sub { $_[0]->{"misp:test"}->{insecure} = "false"; }), $wouldSave, "insecure change on a trusted host");
eq_or_diff(wiseSave(sub { $_[0]->{"misp:test"}->{url} = "https://localhost:9998/other"; }), $wouldSave, "new path on the same host keeps the key");
is(wiseSave(sub { $_[0]->{"urlapi:test"}->{url} = "https://other.trusted.example/{value}"; })->{i18nParams}->{keys}, "headers", "new host needs the headers again");
eq_or_diff(wiseSave(sub { $_[0]->{"urlapi:test"}->{url} = "https://localhost:9998/other/{value}"; }), $wouldSave, "new path on the same host keeps the headers");

# A new CA or client cert needs every host of the source trusted
is(wiseSave(sub { $_[0]->{"url:aws-ips"}->{clientCert} = "$trustDir/x.crt"; $_[0]->{"url:aws-ips"}->{clientKey} = "$trustDir/x.key"; })->{i18n}, "wise.config.trust.untrustedHost", "client cert for an untrusted host");

# The page can't view or save a source file in an Arkime code directory
is(from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/source/file:code/get")->content)->{i18n}, "wise.config.trust.deniedPath", "view source file in code dir");
is(from_json($ArkimeTest::userAgent->put("http://$ArkimeTest::host:8081/source/file:code/put", Content => to_json({raw => "x", configCode => "thecode"}), "Content-Type" => "application/json;charset=UTF-8")->content)->{i18n}, "wise.config.trust.deniedPath", "save source file in code dir");

# Saving a source file needs the config code
my $ipRaw = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/source/file:ip/get")->content)->{raw};
eq_or_diff($ArkimeTest::userAgent->put("http://$ArkimeTest::host:8081/source/file:ip/put", Content => to_json({raw => $ipRaw}), "Content-Type" => "application/json;charset=UTF-8")->content, '{"success":false,"text":"Not authorized, check log file"}', "source file save without code");
eq_or_diff($ArkimeTest::userAgent->put("http://$ArkimeTest::host:8081/source/file:ip/put", Content => to_json({raw => $ipRaw, configCode => "thecode"}), "Content-Type" => "application/json;charset=UTF-8")->content, '{"success":true,"text":"Saved"}', "source file save with code");

# Every url, host or file setting a source has must say which it is, so it is checked
my $defs = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/config/defs")->content);
my @noKind;
foreach my $def (sort keys %{$defs}) {
    foreach my $field (@{$defs->{$def}->{fields}}) {
        next if $field->{webLocked} || $field->{name} =~ /^(keyPath|arrayPath|path|webBasePath)$/;
        push(@noKind, "$def.$field->{name}") if ($field->{name} =~ /(url|host|file|dir|servers|endpoint|path)$/i && !$field->{kind});
    }
}
eq_or_diff(\@noKind, [], "url, host and file settings have a kind");
system("rm -rf $trustDir");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/source/file:ip/get")->content;
is($wise, '{"success":true,"raw":"10.0.0.3;tags=wisebyip1;irc.channel=wisebyip1channel;email.x-priority=999;asset=wtest1\\n192.168.177.160;tags=wisebyip2;mysql.ver=wisebyip2mysqlversion;test.ip=21.21.21.21;asset=wtest2\\n128.128.128.0/24;tags=wisebyip2;mysql.ver=wisebyip2mysqlversion;test.ip=21.21.21.21;asset=wtest3\\nfe80::211:25ff:fe82:95b5;tags=wisebyip3;mysql.ver=wisebyip3mysqlversion;test.ip=22.22.22.22;asset=wtest4\\n203.0.113.99;tags=claimedwise;_dontSaveSPI=1\\n203.0.113.88;tags=claimedwise;_dontSaveSPI=1\\n"}');

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/source/notfound/get")->content;
is($wise, '{"success":false,"text":"Source notfound not found"}');

$wise = $ArkimeTest::userAgent->put("http://$ArkimeTest::host:8081/source/notfound/put", Content => to_json({configCode => "thecode"}), "Content-Type" => "application/json;charset=UTF-8");
is($wise->content, '{"success":false,"text":"Source notfound not found"}');

# typeName must be a type a source declared, not any get* method, getSourceRaw(cb) used to crash wise
$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/sourceRaw/x")->content;
is($wise, '[]', "undeclared type sourceRaw");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/file:ip/sourceRaw/x")->content;
is($wise, '[]', "undeclared type sourceRaw on one source");

$wise = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/file:ip/ip/10.0.0.3")->content;
like($wise, qr/wisebyip1/, "wise still up after undeclared types");

# url
$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/url:aws-ips/ip/3.5.140.0")->content);
eq_or_diff($wise, from_json('[{"field":"cloud.service","len":3,"value":"ec2"}, {"field":"cloud.region","len":14,"value":"ap-northeast-2"}]'));

#$wise = from_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8081/url:azure-ips/ip/4.232.106.88")->content);
#eq_or_diff($wise, from_json('[{"value":"actiongroup.italynorth","field":"cloud.service","len":22},{"field":"cloud.region","value":"italynorth","len":10}]'));

# The config code has an attempt limit, after 10 wrong codes even the right one is refused for a while
for (my $i = 0; $i < 10; $i++) {
    $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8081/regressionTests/checkCode", Content => '{"configCode": "wrong"}', "Content-Type" => "application/json;charset=UTF-8");
}
$wise = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8081/regressionTests/checkCode", Content => '{"configCode": "thecode"}', "Content-Type" => "application/json;charset=UTF-8")->content;
eq_or_diff($wise, '{"success":false,"text":"Too many attempts, try again later"}', "config code attempt limit");
