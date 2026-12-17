# Test the drop rules, _dropBySession and _dropByDst, when sessions are told apart by vlan.
# Runs capture in --tests mode, no Elasticsearch. The pcaps are from gen/gen_drop-vlan_synthetic.py,
# the first has the vlan 100 session the rule drops, read with --flush so the drop is in
# place before the second is read.
use lib ".";
use ArkimeTest;
use Test::More tests => 11;
use File::Path qw(make_path remove_tree);
use JSON;
use strict;

my $dir = "/tmp/arkime-drops-$$";
END { remove_tree($dir) if $dir && !$ENV{KEEP}; }
make_path($dir);

sub writeRule {
    my ($op) = @_;
    open(my $fh, '>', "$dir/drop.rules.yml") or die "can't write $dir/drop.rules.yml";
    print $fh "version: 1\nrules:\n  - name: \"drop vlan 100\"\n    when: \"afterClassify\"\n    expression: \"vlan == 100 && port.dst == 80\"\n    ops:\n      $op: 10\n";
    close($fh);
}

# Packets of each session in the second pcap, keyed by vlan and client port
sub run {
    my ($op, $extra) = @_;
    $extra //= "";
    remove_tree($dir);
    make_path($dir);
    writeRule($op);
    my $input = `../capture/capture -c config.test.ini -n test --regressionTests --tests -o stateDir=$dir -o rulesFiles=$dir/drop.rules.yml $extra --flush -r pcap/drop-vlan-1_synthetic.pcap -r pcap/drop-vlan-2_synthetic.pcap 2>&1 1>/dev/null | ./tests.pl --fix`;
    my $out = from_json($input, {relaxed => 1});
    my %packets;
    foreach my $session (@{$out->{sessions3}}) {
        my $body = $session->{body};
        next if $body->{firstPacket} < 1766000010000;
        $packets{"$body->{network}->{vlan}->{id}->[0]:$body->{source}->{port}"} = $body->{network}->{packets};
    }
    return \%packets;
}

# A session drop made on vlan 100 doesn't drop the same connection on vlan 200
my $packets = run("_dropBySession");
ok(!exists $packets->{"100:40001"}, "session drop: same session on vlan 100 dropped");
is($packets->{"200:40001"}, 8, "session drop: same connection on vlan 200 kept");
is($packets->{"100:40002"}, 8, "session drop: other session on vlan 100 kept");

# A server drop made on vlan 100 drops every connection to it on vlan 100 only
$packets = run("_dropByDst");
ok(!exists $packets->{"100:40001"}, "dst drop: server on vlan 100 dropped");
ok(!exists $packets->{"100:40002"}, "dst drop: new connection to server on vlan 100 dropped");
is($packets->{"200:40001"}, 8, "dst drop: server on vlan 200 kept");

# Without sessionIdTracking the vlans are one session, and one network for the drops, like before
$packets = run("_dropBySession", "-o sessionIdTracking=none");
is(scalar keys %{$packets}, 1, "no tracking: only one session left");
is($packets->{"100:40002"}, 8, "no tracking: it is the other session");

# The saved drops have the vlan bytes in their key when sessions do, so a file saved with the
# other setting has a different key length and isn't loaded
remove_tree($dir);
make_path($dir);
open(my $fh, '>:raw', "$dir/test.tcp.drops.4S") or die "can't write $dir/test.tcp.drops.4S";
print $fh pack("lCl", 2, 12, 0);
close($fh);
my $log = `../capture/capture -c config.test.ini -n test --tests -o stateDir=$dir -r pcap/drop-vlan-1_synthetic.pcap 2>&1`;
like($log, qr/keyLen mismatch 12 != 16/, "vlan tracking: saved session drops without the vlan aren't loaded");
# The file that wasn't loaded is replaced at the next save, so write it again
open($fh, '>:raw', "$dir/test.tcp.drops.4S") or die "can't write $dir/test.tcp.drops.4S";
print $fh pack("lCl", 2, 12, 0);
close($fh);
$log = `../capture/capture -c config.test.ini -n test --tests -o stateDir=$dir -o sessionIdTracking=none -r pcap/drop-vlan-1_synthetic.pcap 2>&1`;
unlike($log, qr/keyLen mismatch/, "no tracking: saved session drops load as before");
like($log, qr/"sessions3"/, "no tracking: capture ran");
