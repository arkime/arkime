use Test::More tests => 48;
use Cwd;
use URI::Escape;
use ArkimeTest;
use Test::Differences;
use Data::Dumper;
use strict;


sub get {
my ($param) = @_;

    my $txt = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/multiunique.txt?$param")->content;
    my $mtxt = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8125/multiunique.txt?$param")->content;
    my @lines = split(/\n/, $txt);
    my @mlines = split(/\n/, $mtxt);

    # Sort since the server returns any order with the same counts
    @lines = sort @lines;
    @mlines = sort @mlines;

    eq_or_diff(\@mlines, \@lines, "single doesn't match multi", { context => 3 });

    return join("\n", @lines) . "\n";
}

sub post {
    my ($content) = @_;

    my $txt = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8123/multiunique.txt", Content => $content, "Content-Type" => "application/json;charset=UTF-8")->content;
    my $mtxt = $ArkimeTest::userAgent->post("http://$ArkimeTest::host:8125/multiunique.txt", Content => $content, "Content-Type" => "application/json;charset=UTF-8")->content;
    my @lines = split(/\n/, $txt);
    my @mlines = split(/\n/, $mtxt);

    # Sort since the server returns any order with the same counts
    @lines = sort @lines;
    @mlines = sort @mlines;

    eq_or_diff(\@mlines, \@lines, "single doesn't match multi", { context => 3 });

    return join("\n", @lines) . "\n";
}

my $pwd = "*/pcap";
my $filestr = "(file=$pwd/socks-http-example.pcap||file=$pwd/socks-http-pass.pcap||file=$pwd/socks-https-example.pcap||file=$pwd/socks5-http-302.pcap||file=$pwd/socks5-rdp.pcap||file=$pwd/socks5-reverse.pcap||file=$pwd/socks5-smtp-503.pcap||file=$pwd/v6-http.pcap)";
my $files = uri_escape($filestr);

# empty
my $txt = get("");
my $ptxt = post('{}');
is ($txt, "Missing exp parameter\n", "multiunique.txt node exp parameter");
eq_or_diff($txt, $ptxt, "GET and POST versions of multiunique endpoint are not the same");


# empty exp
$txt = get("exp=");
$ptxt = post('{"exp": ""}');
is ($txt, "Missing exp parameter\n", "multiunique.txt node exp empty");
eq_or_diff($txt, $ptxt, "GET and POST versions of multiunique endpoint are not the same");

# bad post - exp
my $ptxt = post('{"exp": {}}');
is ($ptxt, "Missing exp parameter\n");

# node
$txt = get("date=-1&exp=node");
$ptxt = post('{"date": -1, "exp": "node"}');
eq_or_diff($txt, "test\n", "Nodes", { context => 3 });
eq_or_diff($txt, $ptxt, "GET and POST versions of multiunique endpoint are not the same");

#
$txt = get("date=-1&exp=node&expression=$files&counts=1");
$ptxt = post(qq/{"date": -1, "exp": "node", "expression": "$filestr", "counts": 1}/);
eq_or_diff($txt, "test, 19\n", "Nodes count", { context => 3 });
eq_or_diff($txt, $ptxt, "GET and POST versions of multiunique endpoint are not the same");

#
$txt = get("date=-1&exp=ip.src&expression=$files&counts=1");
eq_or_diff($txt,
"10.0.0.1, 2
10.0.0.2, 1
10.0.0.3, 1
10.180.156.185, 9
2001:6f8:102d:0:1033:c4c:7e57:b19e, 1
2001:6f8:102d:0:2d0:9ff:fee3:e8de, 1
::, 1
fe80::211:25ff:fe82:95b5, 2
fe80::2d0:9ff:fee3:e8de, 1
", "ip count", { context => 3 });

#
$txt = get("date=-1&exp=tags&expression=$files&counts=1");
eq_or_diff($txt,
"byhost2, 7
byip1, 1
byip2, 1
cert:certificate-authority, 3
domainwise, 7
dstip, 4
hosttaggertest1, 7
hosttaggertest2, 7
iptaggertest1, 2
iptaggertest2, 2
ipwise, 3
ipwise2, 3
ipwisecsv, 4
smtp:authlogin, 1
socks:auth-failed, 1
socks:password, 2
srcip, 4
wisebyhost2, 7
wisebyip1, 1
wisebyip3, 2
zeek:intel, 14
", "tags count", { context => 3 });

#
$txt = get("date=-1&exp=http.hasheader.src&expression=$files&counts=1");

eq_or_diff($txt,
"accept, 7
accept-encoding, 3
accept-language, 2
connection, 1
cookie, 2
host, 7
referer, 1
user-agent, 7
", "http header count", { context => 3 });

#
$txt = get("date=-1&exp=http.md5&expression=$files");
eq_or_diff($txt,
"0864566afa75da02c3b2e42789a13ef9
09b9c392dc1f6e914cea287cb6be34b0
2069181ae704855f29caf964ca52ec49
222315d36e1313774cb1c2f0eb06864f
27cb95a0c4fff954073bc23328021b96
b0cecae354b9eab1f04f70e46a612cb1
", "http md5", { context => 3 });

#
$txt = get("date=-1&exp=http.md5&expression=$files&counts=1");
eq_or_diff($txt,
"0864566afa75da02c3b2e42789a13ef9, 1
09b9c392dc1f6e914cea287cb6be34b0, 4
2069181ae704855f29caf964ca52ec49, 1
222315d36e1313774cb1c2f0eb06864f, 1
27cb95a0c4fff954073bc23328021b96, 1
b0cecae354b9eab1f04f70e46a612cb1, 1
", "http md5 count", { context => 3 });

#
$txt = get("date=-1&exp=http.uri&expression=$files&counts=0");
eq_or_diff($txt,
"cl-1985.ham-01.de.sixxs.net/
www.example.com/
www.google.com/
www.google.com/search?client=firefox&rls=en&q=Sheepskin%20Boots&start=0&num=10&hl=en&gl=us&uule=xxxxxxxxxxxxxxxxxxxxxxxxxxxx
www.google.com/search?client=firefox&rls=en&q=Sheepskin%20Boots&start=10&num=10&hl=en&gl=us&uule=xxxxxxxxxxxxxxxxxxxxxxxxxxxx
", "http uri", { context => 3 });

#
$txt = get("date=-1&exp=http.uri&expression=$files&counts=1");
eq_or_diff($txt,
"cl-1985.ham-01.de.sixxs.net/, 1
www.example.com/, 4
www.google.com/, 1
www.google.com/search?client=firefox&rls=en&q=Sheepskin%20Boots&start=0&num=10&hl=en&gl=us&uule=xxxxxxxxxxxxxxxxxxxxxxxxxxxx, 1
www.google.com/search?client=firefox&rls=en&q=Sheepskin%20Boots&start=10&num=10&hl=en&gl=us&uule=xxxxxxxxxxxxxxxxxxxxxxxxxxxx, 1
", "http uri", { context => 3 });

#
$txt = get("date=-1&exp=http.user-agent&expression=$files&counts=0");
eq_or_diff($txt,
"Lynx/2.8.6rel.2 libwww-FM/2.14 SSL-MM/1.4.1 OpenSSL/0.9.8b
Mozilla/4.0 (compatible; MSIE 6.0; Windows NT 5.1; SV1; .NET CLR 1.1.4322)
Mozilla/5.0 (Windows NT 5.1; rv:25.0) Gecko/20100101 Firefox/25.0
curl/7.24.0 (x86_64-apple-darwin12.0) libcurl/7.24.0 OpenSSL/0.9.8y zlib/1.2.5
", "http user agent", {context => 3 });

#
$txt = get("date=-1&exp=ip.src,port.src&expression=$files&counts=1");
eq_or_diff($txt,
"10.0.0.1, 1637, 1
10.0.0.1, 54263, 1
10.0.0.2, 53709, 1
10.0.0.3, 2276, 1
10.180.156.185, 53533, 1
10.180.156.185, 53534, 1
10.180.156.185, 53535, 1
10.180.156.185, 53554, 1
10.180.156.185, 53555, 1
10.180.156.185, 53556, 1
10.180.156.185, 54068, 1
10.180.156.185, 54069, 1
10.180.156.185, 54072, 1
2001:6f8:102d:0:1033:c4c:7e57:b19e, 5353, 1
2001:6f8:102d:0:2d0:9ff:fee3:e8de, 59201, 1
::, 0, 1
fe80::211:25ff:fe82:95b5, 0, 2
fe80::2d0:9ff:fee3:e8de, 0, 1
", "ip count", { context => 3 });

#
$txt = get('exp=<script>alert("xss")</script>');
eq_or_diff($txt,
'Unknown expression <script>alert("xss")</script>
');

# unknown view
$txt = get("date=-1&exp=http.user-agent&view=unknown");
eq_or_diff($txt,
'Can\'t find view
');

# A malformed expression makes arkimeparser.parse throw an Error object. That
# Error used to be passed straight to res.end, which crashed the compression
# middleware with an unhandled rejection (PR #4120). It should now come back as
# a 400 with the parse-error text.
my $res = $ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/multiunique.txt?date=-1&exp=node&expression=" . uri_escape("ip.src=="));
is($res->code, 400, "multiunique malformed expression returns 400");
ok($res->content =~ /Parse error/, "multiunique malformed expression returns parse-error text, not a crash");

# separator must be a short string
$txt = get("date=-1&exp=node&counts=1&expression=$files&separator=" . ('x' x 11));
eq_or_diff($txt, "Invalid separator parameter\n", "long separator rejected");

$txt = post('{"date":-1,"exp":"node","counts":1,"expression":"' . $filestr . '","separator":["a","b"]}');
eq_or_diff($txt, "Invalid separator parameter\n", "array separator rejected");

$txt = get("date=-1&exp=node&counts=1&expression=$files&separator=" . uri_escape("|"));
like($txt, qr/^test\|\d+$/m, "short separator works");
