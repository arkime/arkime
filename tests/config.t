# Test config
use lib ".";
use ArkimeTest;
use Test::More tests => 66;
use Test::Differences;
use Data::Dumper;
use JSON;
use File::Temp qw(tempdir);
use strict;

# This test curates its own ARKIME_ environment variables; scrub any inherited
# ones (e.g. from tests_ch.sh) so they don't leak into the dumped config
delete $ENV{$_} for grep { /^ARKIME_/ } keys %ENV;

open(FH, '>', "testconfig.ini") or die $!;
print FH <<EOF;
[default]
var=1
[node]
var=2
EOF
close(FH);

open(FH, '>', "testconfig.json") or die $!;
print FH <<EOF;
{
    "default": { "var":"1" },
    "node": { "var":"2" }
}
EOF
close(FH);

system("curl -s -k ${ArkimeTest::elasticsearch}/testconfig/_doc/testconfig -d '\@testconfig.json' -H 'Content-Type: application/json' > /dev/null");
esGet("/_refresh");

my ($out, $es, $url);

#### uploadCommand - true is the default command, false/empty/not set disables, anything else is the command
sub uploadCommand {
    my ($args) = @_;
    my $js = q{const C = require("./config"); const A = require("../common/arkimeConfig"); A.initialize({ defaultConfigFile: "x", defaultSections: ["test", "default"] }).then(() => console.log("CMD", C.uploadCommand()))};
    my $result = `cd ../viewer && node -e '$js' -- -c ../tests/testconfig.ini -n test $args 2>&1`;
    return $result =~ /^CMD (.*)$/m ? $1 : $result;
}
like(uploadCommand("-o uploadCommand=true"), qr{^/\S+/bin/capture --copy -n \{NODE\} -r \{TMPFILE\} -c '\{CONFIG\}' \{TAGS\}$}, "uploadCommand=true uses the default command");
is(uploadCommand("-o uploadCommand=false"), "undefined", "uploadCommand=false disables");
is(uploadCommand("-o uploadCommand="), "undefined", "empty uploadCommand disables");
is(uploadCommand(""), "undefined", "uploadCommand not set disables");
is(uploadCommand("-o 'uploadCommand=echo {TMPFILE}'"), "echo {TMPFILE}", "any other uploadCommand is the command");

#### ENV
my $testenv='ARKIME_ignore=ignore ARKIME__foo1=foo1 ARKIME_default__foo2=foo2 ARKIME_foo_fooDOTDASHCOLON__foo3=foo3 ARKIME_node__fooDASH4=4 ARKIME_overrideDASHips__10DOT1DOT0DOT0SLASH16="tag:ny-office;country:USA;asn:AS0000 This is neat"';
$out = `cd ../viewer && $testenv node viewer.js -c ../tests/testconfig.ini -o foo=bar -o default.bar=foo -n test --regressionTests --dumpConfig 2>&1 1>/dev/null`;
eq_or_diff(from_json($out), from_json('{
   "OVERRIDE": {
     "default.bar": "foo",
     "default.foo": "bar",
     "test.foo": "bar"
   },
   "CONFIG": {
     "default": {
       "var": "1",
       "foo1": "foo1",
       "foo2": "foo2"
     },
     "node": {
       "var": "2",
       "foo-4": "4"
     },
     "foo_foo.-:": {
       "foo3": "foo3"
     },
     "override-ips": {
       "10.1.0.0/16": "tag:ny-office;country:USA;asn:AS0000 This is neat"
     }
   }
 }'));

$out = `cd ../cont3xt && $testenv node cont3xt.js -c ../tests/testconfig.ini -o cont3xt.foo=bar -o bar=foo --regressionTests --dumpConfig 2>&1 1>/dev/null`;
eq_or_diff(from_json($out), from_json('{
   "OVERRIDE": {
     "cont3xt.bar": "foo",
     "cont3xt.foo": "bar"
   },
   "CONFIG": {
     "cont3xt": {
       "foo1": "foo1"
     },
     "default": {
       "var": "1",
       "foo2": "foo2"
     },
     "node": {
       "var": "2",
       "foo-4": "4"
     },
     "foo_foo.-:": {
       "foo3": "foo3"
     },
     "override-ips": {
       "10.1.0.0/16": "tag:ny-office;country:USA;asn:AS0000 This is neat"
     }
   }
 }'));

$out = `cd ../wiseService && $testenv node wiseService.js -c ../tests/testconfig.ini -o wiseService.foo=bar -o bar=foo --regressionTests --dumpConfig 2>&1 1>/dev/null`;
$out =~ s/^\[.*\] //mg;
eq_or_diff(from_json($out), from_json('{
   "OVERRIDE": {
     "wiseService.bar": "foo",
     "wiseService.foo": "bar"
   },
   "CONFIG": {
     "default": {
       "var": "1",
       "foo2": "foo2"
     },
     "node": {
       "var": "2",
       "foo-4": "4"
     },
     "foo_foo.-:": {
       "foo3": "foo3"
     },
     "override-ips": {
       "10.1.0.0/16": "tag:ny-office;country:USA;asn:AS0000 This is neat"
     },
     "wiseService": {
       "foo1": "foo1"
     }
   }
 }'));

$out = `$testenv ../capture/capture -c testconfig.ini -o foo=bar -n test --regressionTests --dumpConfig 2>&1 1>/dev/null`;
eq_or_diff($out, "OVERRIDE:
foo=bar
CONFIG:
[default]
foo1=foo1
foo2=foo2
var=1

[foo_foo.-:]
foo3=foo3

[node]
foo-4=4
var=2

[override-ips]
10.1.0.0/16=tag:ny-office;country:USA;asn:AS0000 This is neat
");

#### capture -o section.key
# Lands in the named section, creating it if needed
$out = `../capture/capture -c testconfig.ini -o node.var=3 -o custom-fields.new=x -n test --regressionTests --dumpConfig 2>&1 1>/dev/null`;
$out =~ s/^OVERRIDE:.*^CONFIG:/CONFIG:/ms;
eq_or_diff($out, "CONFIG:
[custom-fields]
new=x

[default]
var=1

[node]
var=3
");

# node beats nodeClass beats default, whether set with -o or in the file
$out = `../capture/capture --tests --debug -c config.test.ini -n test -r pcap/empty.pcap -o test.nodeClass=cls -o cls.maxFileSizeG=9 -o default.maxFileSizeG=11 -o test.maxFileTimeM=7 -o default.maxFileTimeM=9 -o default.gapPacketPos=true -o 'test.dontSaveBPFs=port 54321' 2>/dev/null`;
my %got = $out =~ /arkime_config_\w+\(\): (maxFileSizeG|maxFileTimeM|gapPacketPos|dontSaveBPFs)=(.*)$/mg;
eq_or_diff(\%got, {
    maxFileSizeG => "9.000000",    # class -o over default -o
    maxFileTimeM => "7",           # node -o over default -o
    gapPacketPos => "false",       # node file entry over default -o
    dontSaveBPFs => "port 54321"   # node -o over node file entry
});

#### arkstore doesn't take hourly indices
SKIP: {
skip "arkstore isn't built", 3 if (! -f "../arkstore/arkstore.so");
my $dir = tempdir(CLEANUP => 1);
my $run = "../capture/capture -c config.test.ini -n test -r pcap/empty.pcap -o elasticsearch= -o dbUrl=sqlite://$dir/c.sqlite -o sessionsDbUrl=arkstore://$dir/s -o test.sessionsDbUrl=arkstore://$dir/s -o rootPlugins=arkstore.so -o 'pluginsDir=../arkstore;../capture/plugins;plugins' -o plugins=";
foreach my $rotate ("hourly", "hourly12") {
    $out = `$run -o rotateIndex=$rotate 2>&1`;
    like($out, qr/FATAL CONFIG ERROR - rotateIndex=$rotate can't be used with arkstore/, "arkstore refuses $rotate");
}
$out = `$run -o rotateIndex=daily 2>&1`;
like($out, qr/arkstore sessions enabled/, "arkstore takes daily");
}

#### No config, don't set anything in default
$testenv='ARKIME_foo__bar=foobar';

SKIP: {
skip "Running on system with arkime installed", 2 if (-f "/opt/arkime/etc/config.ini");
$out = `cd ../viewer && $testenv node viewer.js -n test --regressionTests --dumpConfig 2>&1 1>/dev/null`;
eq_or_diff(from_json($out), from_json('{
   "OVERRIDE": {
   },
   "CONFIG": {
     "foo": {
       "bar": "foobar"
     }
   }
 }'));

$out = `$testenv ../capture/capture -n test --regressionTests --dumpConfig 2>&1 1>/dev/null`;
eq_or_diff($out, "CONFIG:
[default]

[foo]
bar=foobar
");
}

SKIP: {
skip "Running on system with arkime installed", 1 if (-f "/opt/arkime/etc/cont3xt.ini");
$out = `cd ../cont3xt && $testenv node cont3xt.js --regressionTests --dumpConfig 2>&1 1>/dev/null`;
eq_or_diff(from_json($out), from_json('{
   "OVERRIDE": {
   },
   "CONFIG": {
     "foo": {
       "bar": "foobar"
     }
   }
 }'));
}

SKIP: {
skip "Running on system with arkime installed", 1 if (-f "/opt/arkime/etc/wiseService.ini");
$out = `cd ../wiseService && $testenv node wiseService.js --regressionTests --dumpConfig 2>&1 1>/dev/null`;
print Dumper($out);
$out =~ s/^\[.*\] //mg;
eq_or_diff(from_json($out), from_json('{
   "OVERRIDE": {
   },
   "CONFIG": {
     "foo": {
       "bar": "foobar"
     }
   }
 }'));
}

#### standard tests
sub doGoodTest {
    my ($config, $skipcapture) = @_;

    $out = `cd ../viewer && node viewer.js -c $config -o foo=bar -n test --regressionTests --dumpConfig 2>&1 1>/dev/null`;
    eq_or_diff(from_json($out), from_json('{
       "OVERRIDE": {
         "default.foo": "bar",
         "test.foo": "bar"
       },
       "CONFIG": {
         "default": {
           "var": "1"
         },
         "node": {
           "var": "2"
         }
       }
     }'));

    $out = `cd ../cont3xt && node cont3xt.js -c $config -o cont3xt.foo=bar --regressionTests --dumpConfig 2>&1 1>/dev/null`;
    eq_or_diff(from_json($out), from_json('{
       "OVERRIDE": {
         "cont3xt.foo": "bar"
       },
       "CONFIG": {
         "default": {
           "var": "1"
         },
         "node": {
           "var": "2"
         }
       }
     }'));

    $out = `cd ../wiseService && node wiseService.js -c $config -o wiseService.foo=bar --regressionTests --dumpConfig 2>&1 1>/dev/null`;
    $out =~ s/^\[.*\] //mg;
    eq_or_diff(from_json($out), from_json('{
       "OVERRIDE": {
         "wiseService.foo": "bar"
       },
       "CONFIG": {
         "default": {
           "var": "1"
         },
         "node": {
           "var": "2"
         }
       }
     }'));

    return if ($skipcapture);

    $out = `../capture/capture -c $config -o foo=bar -n test --regressionTests --dumpConfig 2>&1 1>/dev/null`;
    eq_or_diff($out, "OVERRIDE:
foo=bar
CONFIG:
[default]
var=1

[node]
var=2
");
}


sub doNotFoundTest {
    my ($config, $skipcapture) = @_;

    $out = `cd ../viewer && node viewer.js -c $config -o foo=bar -n test --regressionTests --dumpConfig 2>&1 1>/dev/null`;
    eq_or_diff(from_json($out), from_json('{
       "OVERRIDE": {
         "default.foo": "bar",
         "test.foo": "bar"
       },
       "CONFIG": {
       }
     }'));

    $out = `cd ../cont3xt && node cont3xt.js -c $config -o cont3xt.foo=bar --regressionTests --dumpConfig 2>&1 1>/dev/null`;
    eq_or_diff(from_json($out), from_json('{
       "OVERRIDE": {
         "cont3xt.foo": "bar"
       },
       "CONFIG": {
       }
     }'));

    $out = `cd ../wiseService && node wiseService.js -c $config -o wiseService.foo=bar --regressionTests --dumpConfig 2>&1 1>/dev/null`;
    $out =~ s/^\[.*\] //mg;
    eq_or_diff(from_json($out), from_json('{
       "OVERRIDE": {
         "wiseService.foo": "bar"
       },
       "CONFIG": {
       }
     }'));

    return if ($skipcapture);

    $out = `../capture/capture -c $config -o foo=bar -n test --regressionTests --dumpConfig 2>&1 1>/dev/null`;
    eq_or_diff($out, "");
}

#### FILE INI


doGoodTest("../tests/testconfig.ini");

#### NOTFOUND FILE

doNotFoundTest("notfound.ini");

#### FILE JSON

doGoodTest("../tests/testconfig.json");

#### NOTFOUND FILE JSON

doNotFoundTest("notfound.json");

SKIP: {
    skip "no OpenSearch/Elasticsearch to hold the config", 16 if $ArkimeTest::noEs;

#### ELASTICSEARCH JSON

$es = "${ArkimeTest::elasticsearch}/testconfig/_doc/testconfig";
$es =~ s/^http/elasticsearch/;

doGoodTest($es);

#### NOTFOUND ELASTICSEARCH JSON

$es = "${ArkimeTest::elasticsearch}/testconfig/_doc/notfound";
$es =~ s/^http/elasticsearch/;

doNotFoundTest($es);

#### HTTP JSON

$url = "${ArkimeTest::elasticsearch}/testconfig/_source/testconfig";

doGoodTest($url);

#### NOTFOUND HTTP JSON

$url = "${ArkimeTest::elasticsearch}/testconfig/_source/notfound";

doNotFoundTest($url);
}

#### REDIS JSON
use IO::Socket::INET;
my $json = do { local $/; open my $fh, '<', 'testconfig.json' or die $!; <$fh> };
my $rs = IO::Socket::INET->new(PeerAddr => "127.0.0.1", PeerPort => 7379, Proto => "tcp");
if ($rs) { my $vlen = length($json); print $rs "*3\r\n\$3\r\nSET\r\n\$10\r\ntestconfig\r\n\$$vlen\r\n$json\r\n"; $rs->close(); }

$url = "redis://127.0.0.1:7379/0/testconfig";

doGoodTest($url);

#### NOTFOUND REDIS JSON
$url = "redis://127.0.0.1:7379/0/notfound";

doNotFoundTest($url);

#### HIDDENCONFIG and URLINFILE, the first line of the file is the real config location
open(FH, '>', "testconfig.hiddenconfig") or die $!;
print FH "../tests/testconfig.ini\n";
close(FH);

doGoodTest("../tests/testconfig.hiddenconfig");
doGoodTest("urlinfile://../tests/testconfig.hiddenconfig");

#### Clean up
unlink("testconfig.ini");
unlink("testconfig.json");
unlink("testconfig.hiddenconfig");
