# Test the drop rules, _dropBySession and _dropByDst, when sessions are told apart by vlan.
# Runs capture in --tests mode, no Elasticsearch. The pcaps are from gen/gen_drop-vlan_synthetic.py,
# the first has the vlan 100 session the rule drops, read with --flush so the drop is in
# place before the second is read.
use lib ".";
use ArkimeTest;
use Test::More tests => 15;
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

# The number of drops in a saved drop file
sub savedCount {
    my ($file) = @_;
    open(my $fh, '<:raw', $file) or return -1;
    read($fh, my $header, 9);
    close($fh);
    my ($ver, $keyLen, $cnt) = unpack("lCl", $header);
    return $cnt;
}

# Drops are saved when capture exits, and the ones whose window ended by the last packet's time
# are swept first, xid.pcap is weeks after the drop pcaps
remove_tree($dir);
make_path($dir);
writeRule("_dropBySession");
system("../capture/capture -c config.test.ini -n test --regressionTests --tests -o stateDir=$dir -o rulesFiles=$dir/drop.rules.yml --flush -r pcap/drop-vlan-1_synthetic.pcap -r pcap/drop-vlan-2_synthetic.pcap > /dev/null 2>&1");
is(savedCount("$dir/test.tcp.drops.4S"), 2, "saved at exit: both session drops are inside their window");

remove_tree($dir);
make_path($dir);
writeRule("_dropBySession");
system("../capture/capture -c config.test.ini -n test --regressionTests --tests -o stateDir=$dir -o rulesFiles=$dir/drop.rules.yml --flush -r pcap/drop-vlan-1_synthetic.pcap -r pcap/xid.pcap > /dev/null 2>&1");
is(savedCount("$dir/test.tcp.drops.4S"), 0, "saved at exit: the expired session drop was swept");

# Enough drops on one port that its table grows twice, every one still drops after
sub frame {
    my ($src, $sport, $payload) = @_;
    my $tcp = pack("nnNNCCnnn", $sport, 80, 1000, 0, 0x50, 0x18, 8192, 0, 0) . $payload;
    my $ip = pack("CCnnnCCna4a4", 0x45, 0, 20 + length($tcp), 1, 0, 64, 6, 0, $src, pack("C4", 10, 79, 0, 1));
    my $sum = unpack("%32n*", $ip);
    $sum = ($sum >> 16) + ($sum & 0xffff) while ($sum >> 16);
    substr($ip, 10, 2) = pack("n", ~$sum & 0xffff);
    return pack("H12H12n", "020000000002", "020000000001", 0x0800) . $ip . $tcp;
}
sub writeManyPcap {
    my ($file, $ts, @sources) = @_;
    open(my $fh, '>:raw', $file) or die "can't write $file";
    print $fh pack("LSSlLLL", 0xa1b2c3d4, 2, 4, 0, 0, 65535, 1);
    my $usec = 0;
    foreach my $n (@sources) {
        my $p = frame(pack("C4", 10, 80, $n >> 8, $n & 0xff), 40000, "GET / HTTP/1.1\r\nHost: drop.example\r\n\r\n");
        print $fh pack("LLLL", $ts, $usec++, length($p), length($p)) . $p;
    }
    close($fh);
}

remove_tree($dir);
make_path($dir);
open(my $rfh, '>', "$dir/drop.rules.yml") or die "can't write $dir/drop.rules.yml";
print $rfh "version: 1\nrules:\n  - name: \"drop by src\"\n    when: \"afterClassify\"\n    expression: \"ip.dst == 10.79.0.1 && port.dst == 80\"\n    ops:\n      _dropBySrc: 10\n";
close($rfh);
writeManyPcap("$dir/many-1.pcap", 1766000100, 1 .. 600);
writeManyPcap("$dir/many-2.pcap", 1766000110, 1 .. 601);
my $input = `../capture/capture -c config.test.ini -n test --regressionTests --tests -o stateDir=$dir -o rulesFiles=$dir/drop.rules.yml --flush -r $dir/many-1.pcap -r $dir/many-2.pcap 2>&1 1>/dev/null | ./tests.pl --fix`;
my $out = from_json($input, {relaxed => 1});
my @again = grep { $_->{body}->{firstPacket} >= 1766000110000 } @{$out->{sessions3}};
is(scalar @again, 1, "many drops: only the new source has a session the second time");
is($again[0]->{body}->{source}->{ip}, "10.80.2.89", "many drops: it is the new source");
