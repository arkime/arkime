# The clientcert.* fields, the server's certificate in these pcaps has the CN molochftw and the client's mo
use Test::More tests => 54;
use Cwd;
use JSON;
use URI::Escape;
use ArkimeTest;
use strict;

my $pwd = "*/pcap";
my $files = "(file=$pwd/ssl-selfsign.pcap||file=$pwd/client-cert_synthetic.pcap)";

sub count {
    my ($count, $expr) = @_;
    countTest($count, "date=-1&expression=" . uri_escape("$files&&$expr"));
}

# Every session but the client's SSLv2 ServerHello has the server's, that one and an empty Certificate have no client's
count(13, "cert.cnt==1");
# This one's Certificate is split over 2 records, the second certificate is in the second record
count(1, "cert.cnt==2");
count(13, "clientcert.cnt==1");
count(2, "clientcert.cnt!=EXISTS!");

# Neither side's certificate is in the other's fields
count(12, "clientcert.subject.cn==mo");
count(0, "cert.subject.cn==mo");
count(14, "cert.subject.cn==molochftw");
count(0, "clientcert.subject.cn==molochftw");

count(12, "clientcert.issuer.cn==mo");
count(12, "clientcert.issuer.on==LO");
count(12, "clientcert.subject.on==LO");
count(12, "clientcert.serial==00d075a8a00d0454a8");
count(0, "cert.serial==00d075a8a00d0454a8");
count(12, "clientcert.hash==ae:cd:2f:b0:30:0e:e6:08:8e:d6:47:b0:27:b4:68:41:95:01:4d:3f");
count(12, "clientcert.sha256==28ab6f96a4eb1bba1c72fb980c07fc83d5816a6629ee1ebd9613b9e62d4a6805");
count(13, "clientcert.publicAlgorithm==rsaEncryption&&clientcert.signatureAlgorithm==sha1WithRSAEncryption");
count(12, "clientcert.keyLength==1024&&clientcert.exponent==65537&&clientcert.version==3");
count(12, "clientcert.validfor==30&&clientcert.validforSeconds==2592000");
count(1, "clientcert.remainingDays==29&&clientcert.remainingSeconds==2591375");
count(12, "clientcert.notbefore==\"2018/02/23 10:25:00\"");
count(12, "clientcert.notafter==\"2018/03/25 11:25:00\"");
count(12, "tags==clientcert:self-signed");

# By protocol, TLS inside TDS has both protocols
count(5, "protocols==dtls&&clientcert.subject.cn==mo");
count(1, "protocols==tds&&clientcert.subject.cn==mo");

# The session has each side's certificate as its own object, the dates as ms
my $json = viewerGet("/sessions.json?date=-1&expression=" . uri_escape("file=$pwd/ssl-selfsign.pcap"));
my $id = $json->{data}->[0]->{id};
my $session = viewerGet("/api/session/" . uri_escape($id));
is($session->{clientCert}->[0]->{subjectCN}->[0], "mo", "session clientCert");
is($session->{cert}->[0]->{subjectCN}->[0], "molochftw", "session cert");
is($session->{clientCert}->[0]->{notBefore}, 1519399500000, "clientCert notBefore is ms");
my $flat = viewerGet("/api/session/" . uri_escape($id) . "?flatten=1");
is($flat->{"clientCert.notAfter"}->[0], 1521991500000, "flatten clientCert notAfter is ms");

my $html = decode_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/detail")->content)->{html};
ok($html =~ m{Client Certificate.*expr="clientcert\.subject\.cn"}s, "detail has the client certificate");
ok($html =~ m{expr="cert\.subject\.cn"[^>]*molochftw}s, "detail has the server certificate");
