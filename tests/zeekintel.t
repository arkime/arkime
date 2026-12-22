# Test the zeekintel plugin matches both sides' certificates, runs capture in --tests mode
# so no Elasticsearch is needed
use Test::More tests => 3;
use File::Temp qw(tempdir);
use JSON;
use strict;

my $dir = tempdir(CLEANUP => 1);
open(my $fh, '>', "$dir/zeek.intel") or die;
print $fh "#fields\tindicator\tindicator_type\tmeta.source\n";
print $fh "google.com\tIntel::DOMAIN\ttest\n";
close($fh);

sub matches {
    my ($pcap) = @_;
    my $json = `../capture/capture --tests -c config.test.ini -n test -r pcap/$pcap -o plugins=zeekintel.so -o zeekIntelFiles=$dir/zeek.intel 2>&1 >/dev/null`;
    my $sessions = decode_json($json)->{sessions3};
    return map { $_->{body} } grep { grep { $_ eq "zeek:intel" } @{$_->{body}->{tags} // []} } @{$sessions};
}

my @server = matches("openssl-tls1.pcap");
is(scalar(@server), 1, "server certificate alternative name");
my @client = matches("client-cert_synthetic.pcap");
is(scalar(@client), 1, "client certificate alternative name");
is($client[0]->{source}->{port}, 52011, "the session with the name");
