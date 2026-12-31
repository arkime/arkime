# Test rules v2 expressions, runs capture in --tests mode so no Elasticsearch is
# needed. Parse tests read the parsed form capture logs with debug=2, match tests
# check which rules tagged a known session.
#
# Capture starts slowly under the sanitizers, so most checks are queued and run by
# runQueued() at the end: expressions that load share one capture run, each load
# error needs a run of its own, and those runs go in parallel, one per cpu.
use Test::More tests => 261;
use JSON;
use POSIX ();
use strict;

my $dir = "/tmp/arkime-rulesv2-$$";
mkdir($dir) or die "can't create $dir";
my $parent = $$;
END { system("rm", "-rf", $dir) if $$ == $parent && !$ENV{KEEP}; }

my @runs;     # [rules yaml, pcap, debug, check sub given the output]
my @shared;   # [when, expression, check sub given that rule's output]

sub ruleYaml {
    my ($name, $when, $expression, %opt) = @_;
    my $yaml = "  - name: \"$name\"\n    when: \"$when\"\n" . ($opt{log} ? "    log: true\n" : "");
    if (defined $opt{fields}) {
        $yaml .= "    fields:\n$opt{fields}";
    } else {
        $expression =~ s/'/''/g;
        $yaml .= "    expression: '$expression'\n";
    }
    return $yaml . "    ops:\n      tags: \"" . ($opt{tag} // "x") . "\"\n";
}

# The capture command line, stdout and stderr both go to $outFile when given
sub captureCmd {
    my ($rulesFile, $pcap, $debug, $outFile) = @_;
    return "../capture/capture --tests -c config.test.ini -n test -o rulesFiles=$rulesFile" . ($debug ? " -o debug=2" : "") . " -r pcap/" . ($pcap // "empty.pcap") . ($outFile ? " > $outFile" : "") . " 2>&1";
}

# Queue a capture run of these rules, $check gets its output
sub queueRun {
    my ($rules, $pcap, $debug, $check) = @_;
    push(@runs, ["version: 1\nrules:\n$rules", $pcap, $debug, $check]);
}

# Queue an expression that loads into the shared run, $check gets only its rule's lines
sub queueShared {
    my ($when, $expression, $check) = @_;
    push(@shared, [$when, $expression, $check]);
}

# Run capture now with one rule
# The lines of a log message after its first start with a tab
sub stripTabs {
    my ($out) = @_;
    $out =~ s/^\t//mg;
    return $out;
}

sub captureRule {
    my ($when, $expression) = @_;
    open(my $fh, '>', "$dir/now.yaml") or die "can't write $dir/now.yaml";
    print $fh "version: 1\nrules:\n" . ruleYaml("t", $when, $expression);
    close($fh);
    return stripTabs(scalar(`@{[captureCmd("$dir/now.yaml", undef, 1)]}`));
}

sub ruleResult {
    my ($out, $want) = @_;
    return $1 if ($want && $out =~ /^$want: (.*)/m);
    return $1 if (!$want && $out =~ /rule '\w+' expression (\(.*)/);
    return "ERROR: $1\n$2" if ($out =~ /expression error: (.*)\n(.*\n.*)/);
    return "ERROR: $1" if ($out =~ /FATAL CONFIG ERROR - \S+: rule '\w+' (.*)/);
    return "UNKNOWN: $out";
}

sub runRule {
    my ($when, $expression, $want) = @_;
    my $out = captureRule($when, $expression);
    return ruleResult($out, $want);
}

sub runQueued {
    # The shared run goes first, it is the longest
    if (@shared) {
        my @checks = @shared;
        unshift(@runs, ["version: 1\nrules:\n" . join("", map { ruleYaml("s$_", $checks[$_][0], $checks[$_][1]) } (0 .. $#checks)), undef, 1, sub {
            my ($out) = @_;
            my %lines;
            my $name = "";
            for (split(/\n/, $out)) {
                $name = $1 if (/rule '(s\d+)' expression /);
                $lines{$name} .= "$_\n";
            }
            # A load error stops capture before the rules after it compile
            my ($fatal) = $out =~ /(FATAL CONFIG ERROR.*)/;
            $checks[$_][2]->($lines{"s$_"} // "not in the shared run: " . ($fatal // $out)) for (0 .. $#checks);
        }]);
        @shared = ();
    }

    my $max = `getconf _NPROCESSORS_ONLN 2>/dev/null` + 0 || 4;
    my $running = 0;
    for (my $i = 0; $i <= $#runs; $i++) {
        my ($yaml, $pcap, $debug) = @{$runs[$i]};
        if ($running >= $max) {
            wait();
            $running--;
        }
        open(my $fh, '>', "$dir/$i.yaml") or die "can't write $dir/$i.yaml";
        print $fh $yaml;
        close($fh);
        my $pid = fork() // die "can't fork: $!";
        if ($pid == 0) {
            exec("sh", "-c", captureCmd("$dir/$i.yaml", $pcap, $debug, "$dir/$i.out"));
            POSIX::_exit(127);
        }
        $running++;
    }
    1 while (wait() != -1);

    for (my $i = 0; $i <= $#runs; $i++) {
        open(my $fh, '<', "$dir/$i.out") or die "can't read $dir/$i.out";
        my $out = do { local $/; <$fh> };
        close($fh);
        $runs[$i][3]->(stripTabs($out));
    }
    @runs = ();
}

sub parsed {
    my ($expression, $expected, $when) = @_;
    queueShared($when // "afterClassify", $expression, sub { is(ruleResult($_[0]), $expected, $expression); });
}

sub optimized {
    my ($expression, $expected) = @_;
    queueShared("afterClassify", $expression, sub { is(ruleResult($_[0], "optimized"), $expected, "optimized: $expression"); });
}

sub triggers {
    my ($expression, $expected) = @_;
    queueShared("fieldSet", $expression, sub { is(ruleResult($_[0], "triggers"), $expected, "triggers: $expression"); });
}

sub guards {
    my ($expression, $expected) = @_;
    queueShared("afterClassify", $expression, sub { is(ruleResult($_[0], "guards"), $expected, "guards: $expression"); });
}

sub error {
    my ($expression, $expected, $when) = @_;
    queueRun(ruleYaml("t", $when // "afterClassify", $expression), undef, 1, sub {
        my $out = ruleResult($_[0]);
        like($out, qr/^ERROR: \Q$expected\E/, "error: $expression") or diag($out);
    });
}

sub fieldsError {
    my ($when, $fields, $expected) = @_;
    queueRun(ruleYaml("t", $when, undef, fields => $fields), undef, 0, sub { like($_[0], qr/\Q$expected\E/, "fields error: $expected"); });
}

# Queue a run of these [when, expression, log] rules tagging rv2-r<index>, $check gets the tags seen and the output
sub pcapTags {
    my ($pcap, $rules, $check) = @_;
    my $yaml = "";
    for (my $i = 0; $i <= $#$rules; $i++) {
        my ($when, $expression, $log) = @{$rules->[$i]};
        $yaml .= ruleYaml("r$i", $when, $expression, log => $log, tag => "rv2-r$i");
    }
    queueRun($yaml, $pcap, 0, sub {
        my ($out) = @_;
        my %tags;
        $tags{$_} = 1 for map { @{from_json("[$_]")} } ($out =~ /"tags":\[([^\]]*)\]/g);
        $check->(\%tags, $out);
    });
}

# Precedence and grouping
parsed('host.http == a || host.http == b && port.dst == 80', '(or (== host.http "a") (and (== host.http "b") (== port.dst 80)))');
parsed('(host.http == a || host.http == b) && port.dst == 80', '(and (or (== host.http "a") (== host.http "b")) (== port.dst 80))');
parsed('!host.http == a && port.dst == 1', '(and (not (== host.http "a")) (== port.dst 1))');
parsed('host.http == a & host.http == b | host.http = c', '(or (and (== host.http "a") (== host.http "b")) (== host.http "c"))');

# Value forms
parsed('host.http == [foo*, *bar, *baz*, a*b?c, "x,y"]', '(== host.http head:"foo" tail:"bar" contains:"baz" glob:"a*b?c" "x,y")');
parsed('http.uri == /\/admin\/.*\.php/', '(== http.uri regex:/\/admin\/.*\.php/)');
parsed('http.method != ]GET,HEAD[', '(!=all http.method "GET" "HEAD")');
parsed('port.dst == [80, 1000-2000, -5]', '(== port.dst 80 range:1000-2000 -5)');
parsed('ip.dst == [10.0.0.0/8, 1.2.3.4, ipv4, ipv6, 2001:db8::/32]', '(== ip.dst 10.0.0.0/8 1.2.3.4/32 ipv4 ipv6 2001:db8::/32)');
parsed('host.http == "quoted \"x\""', '(== host.http "quoted \"x\"")');
parsed('host.http == EXISTS! && http.uri != EXISTS!', '(and (exists host.http) (!exists http.uri))');

# Math, comparisons and functions
parsed('databytes.src > 10 * databytes.dst + 1', '(> databytes.src (+ (* 10 databytes.dst) 1))');
parsed('-databytes.src < -5', '(< (neg databytes.src) -5)');
parsed('port.src == port.dst', '(== port.src port.dst)');
parsed('count(host.http) > 3 && has(http.uri)', '(and (> (count host.http) 3) (has http.uri))');
parsed('all(http.method, _ == [GET, HEAD]) && any(host.http, endsWith(_, .ru))', '(and (all http.method (== _ "GET" "HEAD")) (any host.http (endsWith _ ".ru")))');
parsed('lower(host.http) == *.foo.com', '(== (lower host.http) tail:".foo.com")');
parsed('bpf("tcp port 80") && isPrivate(ip.src)', '(and (bpf "tcp port 80") (isPrivate ip.src))', 'sessionSetup');

# Errors
error('host.htp == foo', "unknown field 'host.htp' at line 1 col 1");
error('host.http == foo &&', "unexpected end of expression");
error('port.dst == abc', "'abc' is not an integer or integer range at line 1 col 13");
error('port.dst == 10-5', "range '10-5' has min > max");
error('ip.dst == 10.0.0.0/33', "'10.0.0.0/33' is not an ip or cidr");
error('ip.dst == /10/', "regex can only be used with string values");
error('host.http', "'host.http' is a field, not a condition");
error('host.http == /a[/', "bad regex");
error('port.dst < foo.com', "unknown field 'foo.com'");
error('port.dst == 1 == 2', "comparisons can't be chained");
error('(host.http == foo', "unexpected end of expression, expected ')'");
error('host.http == *', "use 'EXISTS!' instead of '*'");
error('bpf("tcp")', "bpf() can only be used in sessionSetup rules");
error('bpf("tcpx port")', "bad bpf", 'sessionSetup');
error('nope(host.http)', "unknown function 'nope'");
error('count(5) > 1', "count() argument 1 must be a field");
error('_ == 5', "'_' can only be used inside any() or all()");
error('host.http + 1 > 2', "'+' needs numbers, found a string");
error('host.http == $shortcut', "shortcuts like '\$shortcut' can only be used with ip fields");
error('ip.dst == $', "'\$' isn't a shortcut name");
error('$shortcut == ip.dst', "a shortcut like '\$shortcut' can only be compared to an ip field");
error('port.dst == [80,,90]', "empty list item");
error('port.dst == 80 extra', "expected an operator");
error(("(" x 300) . "port.dst == 80" . (")" x 300), "expression is nested more than 256 deep");
error(("!" x 300) . "(port.dst == 80)", "expression is nested more than 256 deep");
parsed(("(" x 200) . "port.dst == 80" . (")" x 200), '(== port.dst 80)');
error('host.http == a < 3', "comparisons can't be chained");
error('!(host.http == foo)', "fieldSet expression has nothing to trigger on", 'fieldSet');
error('packets.src > 1', "fieldSet expression has nothing to trigger on", 'fieldSet');

# Optimizer, folding, merging same field matches, cheapest first
optimized('port.dst == 80 || host.http == a || port.dst == 443', '(or (== port.dst 80 443) (== host.http "a"))');
optimized('!(host.http == a) && !(host.http == b*)', '(not (== host.http "a" head:"b"))');
optimized('any(host.http, _ == a) || any(host.http, _ == b)', '(any host.http (== _ "a" "b"))');
optimized('http.uri == /x/ && port.dst == 80', '(and (== port.dst 80) (== http.uri regex:/x/))');
optimized('databytes.src > 2 * 512 + 1', '(> databytes.src 1025)');
optimized('1 + 1 == 2 && host.http == a', '(== host.http "a")');
optimized('1 == 2 || host.http == a', '(== host.http "a")');
optimized('startsWith("abc", a) && max(1, 2.5) > 2 && port.dst == 1', '(== port.dst 1)');
optimized('host.http == a && host.http == a', '(== host.http "a")');
optimized('!(!(host.http == a))', '(== host.http "a")');
optimized('lower("ABC") == abc', 'true');
optimized('"abc" == *b* && -3 < abs(-2)', 'true');
optimized('host.http == a && 1 > 2', 'false');
optimized('port.dst / 0 == 1', '(== (/ port.dst 0) 1)');

# Large lists load and index quickly, fieldSet trigger dedupe used to be quadratic
{
    my $list = join(", ", map { "h$_.example.net" } (1 .. 20000));
    my $start = time();
    my $out = runRule("fieldSet", "host.http == [$list, h5.example.net]", "optimized");
    like($out, qr/^\(== host\.http "h1\.example\.net"/, "large list: compiles");
    cmp_ok(time() - $start, '<', 10, "large list: loads quickly");
}

# fields: rules run on the same engine, their load errors are unchanged
fieldsError("fieldSet", "      \"!port.dst\": 80\n", "NOT rules are not supported for fieldSet rules");
fieldsError("beforeFinalSave", "      port.dst: 80\n      \"!port.dst\": 81\n", "Can't have both ! and normal fields");
fieldsError("beforeFinalSave", "      \"!port.dst\": 81\n      port.dst: 80\n", "Can't have both ! and normal fields");
fieldsError("beforeFinalSave", "      \"port.dst,endsWith\": 80\n", "doesn't support modifier endsWith");
fieldsError("beforeFinalSave", "      port.dst: 90-80\n", "Min 90 > Max 80 not allowed");
fieldsError("beforeFinalSave", "      \"!ip.src\": 1.2.3.4\n", "Currently only string and integer fields support NOT rules");
queueRun(ruleYaml("t", "beforeFinalSave", undef, log => 1, fields => "      host.http: xxxxxxxxxxxxx.xxx.com\n      port.dst: [80, 443]\n      \"!http.method\": POST\n"), "http-content-zip.pcap", 0, sub {
    like($_[0], qr/arkime_rules_match\(\): t - \S+ => \S+ - port\.dst \(80\), host\.http \(xxxxxxxxxxxxx\.xxx\.com\)\n/, "fields log: field (value) for each matched field");
});

# fieldSet on internal fields their parser sets, cert.alt is fieldSet before it can be read back
pcapTags("badcurveball.pcap", [
    ["fieldSet", "cert.alt == *.curveballtest.com"],
    ["fieldSet", "cert.alt == *.curveballtest.com && port.dst == 443"],
    ["fieldSet", "cert.alt == *.nomatch.com"],
    ["fieldSet", "count(cert.alt) >= 1 && ip.dst == 54.226.182.138"]], sub {
    my ($tags) = @_;
    ok($tags->{"rv2-r0"}, "fieldSet cert.alt expression matches");
    ok($tags->{"rv2-r1"}, "fieldSet cert.alt and port.dst expression matches");
    ok(!$tags->{"rv2-r2"}, "fieldSet cert.alt expression doesn't match other names");
    ok($tags->{"rv2-r3"}, "fieldSet count(cert.alt) sees the value being set");
});

# A cert's names are all readable once the cert is added, so count() sees every one
pcapTags("https-generalizedtime.pcap", [
    ["fieldSet", "count(cert.alt) >= 12"],
    ["fieldSet", "count(cert.alt) >= 13"],
    ["fieldSet", "count(cert.alt) == 12 && cert.alt == mail.yandex.az"]], sub {
    my ($tags) = @_;
    ok($tags->{"rv2-r0"}, "fieldSet count(cert.alt) sees all 12 names of a cert");
    ok(!$tags->{"rv2-r1"}, "fieldSet count(cert.alt) doesn't over count");
    ok($tags->{"rv2-r2"}, "fieldSet count(cert.alt) exact with a name");
});

pcapTags("arkime_synthetic.pcap", [
    ["fieldSet", 'cert.alt.email == admin@san-synth.example && cert.alt.uri == "https://san-synth.example/x"'],
    ["fieldSet", 'cert.alt.email == nobody@san-synth.example']], sub {
    my ($tags) = @_;
    ok($tags->{"rv2-r0"}, "cert.alt.email and cert.alt.uri");
    ok(!$tags->{"rv2-r1"}, "cert.alt.email doesn't match another address");
});

# The other cert fields, read back the same as the session saves them, first cert only
pcapTags("https-generalizedtime.pcap", [
    ["fieldSet", 'cert.hash == "59:4d:51:83:75:d0:9c:29:82:26:58:5f:ec:83:7b:60:ce:33:ba:d8"'],
    ["fieldSet", "cert.sha256 == 0270c49323ab28ff8690792b713737e1e639a7ec2c03f28db20aaa6ba956fe38"],
    ["fieldSet", 'cert.subject.cn == mail.yandex.ru && cert.issuer.cn == "certum level iv ca"'],
    ["fieldSet", 'cert.subject.on == "Yandex LLC" && cert.issuer.on == "Unizeto Technologies S.A."'],
    ["fieldSet", "cert.keyLength == 2048 && cert.version == 3 && cert.exponent == 65537"],
    ["fieldSet", "cert.validfor == 415 && cert.remainingDays == 344 && cert.validforSeconds == 35856000"],
    ["beforeFinalSave", "cert.publicAlgorithm == rsaEncryption && cert.signatureAlgorithm == sha1WithRSAEncryption"],
    ["fieldSet", "cert.serial == 2e8f3b9cbc17eacb6459a3b8c0b598fb"],
    ["fieldSet", 'cert.hash == "00:11:22"'],
    ["beforeFinalSave", "cert.remainingDays < 30"],
    ["fieldSet", "!has(cert.curve) && cert.keyLength >= 2048"]], sub {
    my ($tags) = @_;
    ok($tags->{"rv2-r0"}, "cert.hash");
    ok($tags->{"rv2-r1"}, "cert.sha256");
    ok($tags->{"rv2-r2"}, "cert.subject.cn and cert.issuer.cn");
    ok($tags->{"rv2-r3"}, "cert.subject.on and cert.issuer.on");
    ok($tags->{"rv2-r4"}, "cert.keyLength, cert.version and cert.exponent");
    ok($tags->{"rv2-r5"}, "cert.validfor, cert.remainingDays and cert.validforSeconds");
    ok($tags->{"rv2-r6"}, "cert.publicAlgorithm and cert.signatureAlgorithm at beforeFinalSave");
    ok($tags->{"rv2-r7"}, "cert.serial is a fieldSet trigger too");
    ok(!$tags->{"rv2-r8"}, "cert.hash doesn't match another hash");
    ok(!$tags->{"rv2-r9"}, "cert.remainingDays doesn't match a cert with more days left");
    ok($tags->{"rv2-r10"}, "a cert without a curve");
});

# Each side's certs have their own fields, both are read in one rule
pcapTags("ssl-selfsign.pcap", [
    ["fieldSet", "clientcert.subject.cn == mo"],
    ["fieldSet", "cert.subject.cn == mo"],
    ["fieldSet", "clientcert.subject.cn == molochftw"],
    ["fieldSet", "cert.subject.cn == molochftw && clientcert.subject.cn == mo && count(cert.subject.cn) == 1"],
    ["fieldSet", "clientcert.serial == 00d075a8a00d0454a8 && clientcert.keyLength == 1024"],
    ["fieldSet", "clientcert.hash == \"ae:cd:2f:b0:30:0e:e6:08:8e:d6:47:b0:27:b4:68:41:95:01:4d:3f\""],
    ["beforeFinalSave", "clientcert.remainingDays < 30"],
    ["beforeFinalSave", "tags == clientcert:self-signed"]], sub {
    my ($tags) = @_;
    ok($tags->{"rv2-r0"}, "clientcert.subject.cn");
    ok(!$tags->{"rv2-r1"}, "cert.subject.cn doesn't have the client's");
    ok(!$tags->{"rv2-r2"}, "clientcert.subject.cn doesn't have the server's");
    ok($tags->{"rv2-r3"}, "cert and clientcert in one rule");
    ok($tags->{"rv2-r4"}, "clientcert.serial and clientcert.keyLength");
    ok($tags->{"rv2-r5"}, "clientcert.hash");
    ok($tags->{"rv2-r6"}, "clientcert.remainingDays");
    ok($tags->{"rv2-r7"}, "clientcert:self-signed tag");
});

pcapTags("dns-udp.pcap", [
    ["fieldSet", "dns.query.host == www.github.com"],
    ["fieldSet", "dns.query.host == *.github.com && port.dst == 53"],
    ["fieldSet", "dns.query.host == www.gitlab.com"],
    ["fieldSet", "count(dns.query.host) == 1"]], sub {
    my ($tags) = @_;
    ok($tags->{"rv2-r0"}, "fieldSet dns.query.host expression matches");
    ok($tags->{"rv2-r1"}, "fieldSet dns.query.host and port.dst expression matches");
    ok(!$tags->{"rv2-r2"}, "fieldSet dns.query.host expression doesn't match other names");
    ok($tags->{"rv2-r3"}, "fieldSet count() counts the value being set once");
});
triggers('dns.query.host == www.github.com', 'dns.query.host:str:www.github.com');

# --tests has no shortcuts, so $internal is private address space and other shortcuts match nothing
parsed('ip.dst == [$internal, 1.2.3.4]', '(== ip.dst $internal 1.2.3.4/32)');
triggers('ip.dst == [$internal, 1.2.3.4]', 'ip.dst:cidr:10.0.0.0/8 ip.dst:cidr:172.16.0.0/12 ip.dst:cidr:192.168.0.0/16 ip.dst:cidr:100.64.0.0/10 ip.dst:cidr:169.254.0.0/16 ip.dst:cidr:fc00::/7 ip.dst:cidr:fe80::/10 ip.dst:cidr:1.2.3.4/32');
triggers('ip.dst == $rulesv2missing', 'ip.dst:any');

# Other rules only run for sessions whose ips or ports match their guards
guards('ip.dst == 10.0.0.0/8 && port.dst == 80', 'ip.dst:cidr:10.0.0.0/8');
guards('port.dst == 53 && host.http == x', 'port.dst:int:53');
guards('ip.src == 1.2.3.4 || port.dst == [80, 443]', 'port.dst:int:80 port.dst:int:443 ip.src:cidr:1.2.3.4/32');
guards('ip.dst == 1.1.1.1 && ip.dst == 2.2.2.2', 'ip.dst:cidr:1.1.1.1/32');
guards('port.dst == 1000-2000', 'port.dst:range:1000-2000');
guards('ip.src == fe80::/10', 'ip.src:cidr:fe80::/10');
guards('ip.src == 1.2.3.4 || host.http == x', 'always');
guards('ip.dst != 10.0.0.0/8', 'always');
guards('!(port.dst == 53)', 'always');
guards('ip.dst == $rulesv2missing', 'always');
pcapTags("dns-udp.pcap", [
    ["afterClassify", 'ip.dst == 10.2.95.39 && port.dst == 53'],
    ["afterClassify", 'ip.dst == 10.2.95.0/24 || port.dst == 9999'],
    ["afterClassify", 'ip.dst == 192.0.2.1 || port.dst == 9999'],
    ["afterClassify", 'port.src == 62000-63000 && tags == rv2-r0'],
    ["beforeFinalSave", 'ip.src == 10.180.156.141 && port.dst == 53'],
    ["sessionSetup", 'ip.dst == 10.0.0.0/8'],
    ["afterClassify", 'ip.dst != 10.2.95.39 && port.dst == 53'],
    ["afterClassify", 'protocols == dns'],
    ["afterClassify", 'tags == rv2-r7 && port.dst == 53']], sub {
    my ($tags) = @_;
    ok($tags->{"rv2-r0"}, "guarded ip and port rule matches");
    ok($tags->{"rv2-r1"}, "guarded ip or port rule matches on the ip");
    ok(!$tags->{"rv2-r2"}, "guarded rule doesn't match other ips and ports");
    ok($tags->{"rv2-r3"}, "guarded port range rule sees an earlier guarded rule's tag");
    ok($tags->{"rv2-r4"}, "guarded beforeFinalSave rule matches");
    ok($tags->{"rv2-r5"}, "guarded sessionSetup rule matches");
    ok($tags->{"rv2-r6"}, "rule under != always runs");
    ok($tags->{"rv2-r7"}, "unguarded rule runs");
    ok($tags->{"rv2-r8"}, "guarded rule sees an earlier unguarded rule's tag");
});

# More detection rules than the old limit of 10000, only the last matches
my $many = "";
for my $i (0 .. 10049) {
    my $net = $i == 10049 ? "192.30.252.130" : "198.51." . int($i / 256 % 256) . "." . ($i % 256);
    $many .= "  - name: \"d$i\"\n    when: \"afterClassify\"\n    expression: 'ip.dst == $net'\n    detect:\n      id: many.d$i\n      severity: low\n";
}
queueRun($many, "http-301-get.pcap", 0, sub { like($_[0], qr/"detection":\[\{"rule":"many\.d10049"/, "a detection rule past 10000 raises its detection") or diag(substr($_[0], 0, 2000)); });
pcapTags("http-content-zip.pcap", [
    ["afterClassify", 'ip.dst == $internal'],
    ["afterClassify", 'ip.dst == $rv2missing'],
    ["afterClassify", 'ip.dst != $internal'],
    ["afterClassify", 'ip.dst == [$rv2missing, 10.0.0.2]'],
    ["afterClassify", 'ip.dst == [$rv2missing, $internal]']], sub {
    my ($tags) = @_;
    ok($tags->{"rv2-r0"}, "\$internal matches a private ip");
    ok(!$tags->{"rv2-r1"}, "a missing shortcut matches nothing");
    ok(!$tags->{"rv2-r2"}, "!= \$internal doesn't match a private ip");
    ok($tags->{"rv2-r3"}, "a shortcut in a list with an ip");
    ok($tags->{"rv2-r4"}, "two shortcuts in a list");
});
triggers('cert.alt == *.example.com', 'cert.alt:tail:.example.com');

# Rules with the same shortcut or the same list, in any order, share one ip set
{
    my $yaml = "";
    for my $i (0 .. 49) {
        $yaml .= ruleYaml("sc$i", "afterClassify", 'ip.dst == $internal', tag => "sc$i");
        $yaml .= ruleYaml("ls$i", "afterClassify", $i % 2 ? 'ip.dst == [10.0.0.2, 192.0.2.0/24, 10.0.0.0/8, 10.0.0.2]' : 'ip.dst == [10.0.0.0/8, 10.0.0.2, 192.0.2.0/24]', tag => "ls$i");
    }
    $yaml .= ruleYaml("other", "afterClassify", 'ip.dst == [192.0.2.0/24, 198.51.100.0/24]', tag => "other");
    queueRun($yaml, "http-content-zip.pcap", 1, sub {
        my ($out) = @_;
        my %tags;
        $tags{$_} = 1 for map { @{from_json("[$_]")} } ($out =~ /"tags":\[([^\]]*)\]/g);
        is(scalar(grep { $tags{"sc$_"} } (0 .. 49)), 50, "50 rules sharing a shortcut all match");
        is(scalar(grep { $tags{"ls$_"} } (0 .. 49)), 50, "50 rules sharing a list all match");
        ok(!$tags{other}, "a different list isn't shared");
        like($out, qr/Built 3 ip sets for the rules, shared 98 times/, "one ip set for each different list");
    });
}

# More than the 32 rules the seen list holds before using a hash, each indexed under 3 overlapping cidrs
# that all match 10.0.0.2, ops and logs must run once per rule
pcapTags("http-content-zip.pcap", [map { ["fieldSet", "ip.dst == [10.0.0.0/8, 10.0.0.0/16, 10.0.0.2]", 1] } (0 .. 39)], sub {
    my ($tags, $out) = @_;
    my %logs;
    $logs{$1}++ while ($out =~ /arkime_rules_match\(\): (r\d+) - /g);
    is(scalar(keys %logs), 40, "40 fieldSet rules matched");
    is(scalar(grep { $logs{$_} != 1 } keys %logs), 0, "each rule ran once though 3 index keys matched");
});

# 40 rules share both their http.method and host.http values, each value is found through the
# other field's values, so neither may move the rule out of the values the other finds it by
pcapTags("http-content-zip.pcap", [map { ["fieldSet", "http.method == GET && host.http == xxxxxxxxxxxxx.xxx.com && port.dst == " . ($_ ? 81 : 80)] } (0 .. 39)], sub {
    my ($tags, $out) = @_;
    ok($tags->{"rv2-r0"}, "deferred by two shared values: the rule still matches");
    is(scalar(grep { $tags->{"rv2-r$_"} } (1 .. 39)), 0, "deferred by two shared values: no others match");
});

# bpf() accepts filters that compile for any supported link type, like bpf: rules
queueShared("sessionSetup", 'bpf("wlan type mgt")', sub { is(ruleResult($_[0], "optimized"), '(bpf "wlan type mgt")', "bpf() 802.11 only filter loads"); });

# Explain past 64KB of source shows the right condition, long conditions are cut short
{
    my $list = join(", ", map { "h$_.example.net" } (1 .. 20000));
    pcapTags("http-content-zip.pcap", [["beforeFinalSave", "host.http == [$list, xxxxxxxxxxxxx.xxx.com] && port.dst == 80 && http.method == GET", 1]], sub {
        my ($tags, $out) = @_;
        my ($line) = $out =~ /arkime_rules_match\(\): r0 - \S+ => \S+ - (.*)/;
        like($line, qr/http\.method == GET \(GET\)/, "explain: condition past 64KB of source");
        like($line, qr/^port\.dst == 80 \(80\), host\.http == \[h1\.example\.net, .{150,}\.\.\. \(xxxxxxxxxxxxx\.xxx\.com\)/, "explain: long condition cut short");
    });
}

# Registered functions, tests/plugins/test.c registers the test* ones
optimized('testDouble(21) == 42 && port.dst == 1', '(== port.dst 1)');
optimized('testRev("abc") == cba && testHalf(3) == 1.5 && testHasDot("a.b")', 'true');
optimized('testPortSum() > 1', '(> (testPortSum) 1)');
optimized('testNothing(1) == 1', '(== (testNothing 1) 1)');
error('testDouble("x") == 1', "testDouble() argument 1 must be an integer, found a string");
error('testDouble(1, 2) == 1', "testDouble() takes 1 argument, found 2");
error('testHasDot(port.dst)', "testHasDot() argument 1 must be a string, found a integer");
error('testSameIp(ip.src, port.dst)', "testSameIp() argument 2 must be an ip, found a integer");
error('testDouble(port.dst)', "expected a condition but found a integer value");
queueShared("afterClassify", 'testSameIp(ip.src, ip.dst)', sub { like($_[0], qr/CALL_B +testSameIp\(r\d+, r\d+\)/, "call: disassembly"); });

# Common subexpressions are computed once per condition
queueShared("afterClassify", 'databytes.src * databytes.src > databytes.src + 1', sub {
    is(scalar(() = $_[0] =~ /LOAD_INT +r\d+ = databytes\.src/g), 1, "cse: databytes.src loaded once");
});

# fieldSet triggers, only fields used without ! and that capture sets
triggers('host.http == [a, *.b, c*, *d*] && port.dst == [80, 1000-2000] && ip.dst == [10.0.0.0/8, ipv6]',
         'host.http:str:a host.http:tail:.b host.http:head:c host.http:contains:d');
triggers('ip.src == 10.0.0.1 && ip.dst == [10.0.0.0/8, ipv6] && port.dst == 80', 'ip.src:cidr:10.0.0.1/32');
triggers('(ip.src == 10.0.0.1 && host.http == a) || ip.dst == 10.0.0.2', 'ip.dst:cidr:10.0.0.2/32 host.http:str:a');
triggers('host.http == /(?s:.*)(?i:evil\\.com)(?s:.*)/', 'host.http:contains:evil.com/i');
triggers('host.http == /(?=(?:(?s:.*)abc(?s:.*))\\z)(?s:.{9})/', 'host.http:contains:abc/i');
triggers('host.http == /(?:evil|bad)\\.com/', 'host.http:contains:.com/i');
triggers('host.http == /(?i)as(?s:.*)/', 'host.http:any');
triggers('host.http == /x?abcd*/', 'host.http:contains:abc/i');
triggers('host.http == /(?P<n>ab)(?P=n)xyz/', 'host.http:contains:xyz/i');
triggers('host.http == /abc{,3}def/', 'host.http:contains:def/i');
triggers('host.http == /(?s:.*)(?i:hakai\.psrc)(?s:.*)/', 'host.http:contains:hakai.psrc/i');
triggers('host.http == [a, /b/]', 'host.http:any');
triggers('host.http == a || host.http == EXISTS!', 'host.http:any');
triggers('port.src == 1-3', 'port.src:int:1 port.src:int:2 port.src:int:3');
triggers('!(host.http == a) && http.method == GET', 'http.method:str:GET');
triggers('!(http.method != GET)', 'http.method:str:GET');
triggers('count(host.http) > 1 || !(count(http.uri) > 2)', 'host.http:any http.uri:any');
triggers('packets.src > 1 && host.http == a', 'host.http:str:a');
triggers('lower(host.http) == a && any(http.method, _ == GET)', 'http.method:any host.http:any');
# An octal escape or backreference is all its digits, not a literal
triggers('host.http == /\101dmin/', 'host.http:contains:dmin/i');
triggers('host.http == /(ab)\10xyz/', 'host.http:contains:xyz/i');
triggers('host.http == /(ab)\g1xyz/', 'host.http:any');
# An int value before one that can't be indexed, its imax isn't a string to free
triggers('http.statuscode == [1000, 5000000000-9000000000]', 'http.statuscode:any');

# Match tests, http-content-zip.pcap is one session 10.0.0.1:52925 -> 10.0.0.2:80
# GET xxxxxxxxxxxxx.xxx.com/a.zip, 7 src and 5 dst packets
my @matches = (
    ['host.http == *.xxx.com', 1],
    ['host.http == *.yyy.com', 0],
    ['host.http != *.yyy.com', 1],
    ['host.http != EXISTS!', 0],
    ['host.http == xxxxxxxxxxxxx.xxx.com && http.statuscode != 404', 1],
    ['host.http == x*.x?x.com', 1],
    ['len(host.http) == 21', 1],
    ['http.method == [POST, GET] && port.dst == 80', 1],
    ['http.method == ]GET,POST[', 0],
    ['http.hasheader.src == ]accept,host[', 1],
    ['port.dst == 80 && ip.src == 10.0.0.0/24 && !(ip.dst == 10.0.0.1)', 1],
    ['port.dst == 1000-2000 || port.src == 52000-53000', 1],
    ['port.src == port.dst', 0],
    ['port.src != port.dst', 1],
    ['packets.src > packets.dst', 1],
    ['packets.src + packets.dst == 12', 1],
    ['packets.src * 2 < packets.dst', 0],
    ['abs(packets.dst - packets.src) == 2', 1],
    ['max(packets.src, packets.dst) == 7.0', 1],
    ['packets.src / 0 == 1', 0],
    ['!(packets.src / 0 == 1)', 1],
    ['http.statuscode >= 200 && http.statuscode < 300', 1],
    ['http.user == EXISTS! || http.statuscode == 404', 0],
    ['http.md5 == EXISTS! && has(http.sha256)', 1],
    ['all(http.method, _ == GET)', 1],
    ['all(http.hasheader.src, _ == accept)', 0],
    ['all(http.user, _ == bob)', 0],
    ['any(http.hasheader.src, startsWith(_, user))', 1],
    ['any(http.hasheader.src, _ == host && all(http.method, _ == GET))', 1],
    ['any(http.hasheader.src, _ == host && lower(http.user-agent) == *safari*)', 1],
    ['count(http.hasheader.src) == 6', 1],
    ['lower(http.user-agent) == *chrome*', 1],
    ['icontains(http.user-agent, CHROME) && !contains(http.user-agent, CHROME)', 1],
    ['http.uri == /.*\.zip/', 1],
    ['http.uri == /\.zip/', 0],
    ['isPrivate(ip.src) && !isMulticast(ip.dst) && isV4(ip.dst) && !isV6(ip.src)', 1],
    ['ip.dst:port == "10.0.0.2:80"', 1],
    ['communityId == "XNKhxjIW0JZ2H0bhi58j9olVOcI="', 1],
    ['port.dst == 80 && bpf("tcp")', 1, 'sessionSetup'],
    ['bpf("udp")', 0, 'sessionSetup'],
    # fieldSet, rules are checked as each field gets values, so order shouldn't matter
    ['host.http == *.xxx.com', 1, 'fieldSet'],
    ['host.http == *.yyy.com', 0, 'fieldSet'],
    ['http.method == GET && host.http == xxxxxxxxxxxxx.xxx.com', 1, 'fieldSet'],
    ['host.http == xxxxxxxxxxxxx.xxx.com && http.method == GET', 1, 'fieldSet'],
    ['host.http == xxxxxxxxxxxxx.xxx.com && http.statuscode == 200', 1, 'fieldSet'],
    ['http.statuscode == 200-299 && http.method == GET', 1, 'fieldSet'],
    ['ip.src == 10.0.0.0/24 && port.dst == 80', 1, 'fieldSet'],
    ['ip.dst == ipv6', 0, 'fieldSet'],
    ['count(http.hasheader.src) >= 6', 1, 'fieldSet'],
    ['count(http.hasheader.src) > 6', 0, 'fieldSet'],
    ['http.uri == /.*\.zip/', 1, 'fieldSet'],
    ['host.http == *.xxx.com && !(http.method == POST)', 1, 'fieldSet'],
    ['host.http == *.xxx.com && http.method == POST', 0, 'fieldSet'],
    ['lower(http.user-agent) == *chrome*', 1, 'fieldSet'],
    ['http.hasheader.src == ]accept,host[', 1, 'fieldSet'],
    ['all(http.method, _ == GET) && port.dst == 80', 1, 'fieldSet'],
    # Optimizer must not change results
    ['port.dst == 81 || port.dst == 80', 1],
    ['!(host.http == a) && !(host.http == *.xxx.com)', 0],
    ['!(host.http == a) && !(host.http == *.yyy.com)', 1],
    ['any(http.method, _ == POST) || any(http.method, _ == GET)', 1],
    ['2 > 1 && host.http == *.xxx.com', 1],
    ['1 > 2 || host.http == *.yyy.com', 0],
    ['packets.src * packets.src == 49', 1],
    # Registered functions
    ['testDouble(port.dst) == 160', 1],
    ['testHalf(packets.src) == 3.5', 1],
    ['testRev(host.http) == moc.xxx.xxxxxxxxxxxxx', 1],
    ['testPortSum() == 53005', 1],
    ['testHasDot(host.http)', 1],
    ['testHasDot(http.method)', 0],
    ['testNothing(port.dst) == 1', 0],
    ['testNothing(port.dst) != 1', 1],
    ['testSameIp(ip.src, ip.src) && !testSameIp(ip.src, ip.dst)', 1],
    ['testHasDot(host.http)', 1, 'fieldSet'],
);

# v1 fieldSet rule indexed alongside the expression rules
queueRun(join("", map { ruleYaml("m$_", $matches[$_][2] // "beforeFinalSave", $matches[$_][0], tag => "rv2-m$_") } (0 .. $#matches)) .
         ruleYaml("v1", "fieldSet", undef, fields => "      host.http:\n        - xxxxxxxxxxxxx.xxx.com\n", tag => "rv2-v1"), "http-content-zip.pcap", 0, sub {
    my ($out) = @_;
    my %tags = map { $_ => 1 } ($out =~ /"tags":\[([^\]]*)\]/ ? @{from_json("[$1]")} : ());
    for (my $i = 0; $i <= $#matches; $i++) {
        my ($expression, $expected) = @{$matches[$i]};
        is($tags{"rv2-m$i"} ? 1 : 0, $expected, ($expected ? "match: " : "no match: ") . $expression);
    }
    ok($tags{"rv2-v1"}, "v1 fieldSet rule still matches");
});

# Explain, log: true logs each condition that matched and the value
my @explains = (
    ['host.http == *.xxx.com && !(http.method == POST) && packets.src > packets.dst',
     'packets.src > packets.dst (7, 5), host.http == *.xxx.com (xxxxxxxxxxxxx.xxx.com), !(http.method == POST)'],
    ['lower(http.user-agent) == *chrome* && ip.src == 10.0.0.0/24',
     'ip.src == 10.0.0.0/24 (10.0.0.1), lower(http.user-agent) == *chrome* (Mozilla/5.0 (Macintosh; Intel Mac OS X 10_8_5) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/31.0.16...)'],
    ['any(http.hasheader.src, _ == host) && port.dst == [80, 443]', 'port.dst == [80, 443] (80), any(http.hasheader.src, _ == host) (host)'],
    ['testHasDot(host.http) && testDouble(port.dst) > 100', 'testDouble(port.dst) > 100 (160, 100), testHasDot(host.http) (xxxxxxxxxxxxx.xxx.com)'],
    ['port.dst != [443, 8443] && http.method != POST && !(host.http == a) && !(http.statuscode != 200)',
     'port.dst != [443, 8443], !(http.statuscode != 200) (200), http.method != POST, !(host.http == a)'],
);
queueRun(join("", map { ruleYaml("e$_", "beforeFinalSave", $explains[$_][0], log => 1, tag => "rv2-e$_") } (0 .. $#explains)), "http-content-zip.pcap", 0, sub {
    my ($out) = @_;
    for (my $i = 0; $i <= $#explains; $i++) {
        my ($line) = $out =~ /e$i - [^\n]* - (.*)/;
        is($line, $explains[$i]->[1], "explain: $explains[$i]->[0]");
    }
});

# The shipped default rules load, and stop saving pcap 2 packets after the session is encrypted,
# which is the server's ChangeCipherSpec in packet 15 of 20
{
    open(my $fh, '<', "../release/default.rules.yml") or die "can't read ../release/default.rules.yml";
    my $yaml = do { local $/; <$fh> };
    close($fh);
    push(@runs, [$yaml, "openssl-tls1_2.pcap", 0, sub {
        my ($out) = @_;
        unlike($out, qr/FATAL CONFIG ERROR/, "default.rules.yml loads");
        like($out, qr/"encrypted":\["tls"\]/, "default.rules.yml: session is encrypted");
        my ($pos) = $out =~ /"packetPos":\[([^\]]*)\]/;
        is(scalar(split(/,/, $pos // "")), 17, "default.rules.yml: saves 17 of 20 packets");
    }]);
}

# _maxPacketsToSave is for the whole session. A save every 5 packets lands right on a limit of 5,
# the 15 packets after it aren't saved and the linked sessions get truncated-pcap
push(@runs, ["version: 1\nrules:\n  - name: \"limit\"\n    when: \"sessionSetup\"\n    bpf: \"tcp\"\n    ops:\n      _maxPackets: 5\n      _maxPacketsToSave: 5\n", "openssl-tls1_2.pcap", 0, sub {
    my ($out) = @_;
    my @pos = map { split(/,/, $_) } ($out =~ /"packetPos":\[([^\]]*)\]/g);
    is(scalar(@pos), 5, "_maxPacketsToSave: saves 5 packets across linked sessions");
    my @truncated = ($out =~ /"truncated-pcap"/g);
    is(scalar(@truncated), 4, "_maxPacketsToSave: linked sessions after the limit have truncated-pcap");
}]);

runQueued();
