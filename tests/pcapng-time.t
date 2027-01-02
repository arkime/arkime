# Test pcapng files with packet times that don't fit in 32 bits of seconds.
# Runs capture in --tests mode, no Elasticsearch.
use lib ".";
use ArkimeTest;
use Test::More tests => 12;
use File::Temp qw(tempdir);
use JSON;
use strict;

my $dir = tempdir("arkime-pcapng-time-XXXXXX", TMPDIR => 1, CLEANUP => 1);

sub block {
    my ($type, $body) = @_;
    my $len = length($body) + 12;
    return pack("VV", $type, $len) . $body . pack("V", $len);
}

# One TCP SYN for each [source port, time], the time is in units of 10^-$resol seconds
sub writePcapng {
    my ($name, $resol, @packets) = @_;
    open(my $fh, '>:raw', "$dir/$name.pcapng") or die "can't write $dir/$name.pcapng";
    print $fh block(0x0a0d0d0a, pack("VvvVV", 0x1a2b3c4d, 1, 0, 0xffffffff, 0xffffffff));
    print $fh block(1, pack("vvV", 1, 0, 65535) . pack("vvCxxx", 9, 1, $resol) . pack("vv", 0, 0));
    foreach my $p (@packets) {
        my ($port, $time) = @$p;
        my $pkt = pack("H*", "0200000000020200000000010800") .
                  pack("CCnnnCCnNN", 0x45, 0, 40, 1, 0, 64, 6, 0, 0x0a000001, 0x0a000002) .
                  pack("nnNNCCnnn", $port, 80, 1000, 0, 0x50, 0x02, 8192, 0, 0);
        my $len = length($pkt);
        print $fh block(6, pack("VVVVV", 0, $time >> 32, $time & 0xffffffff, $len, $len) . $pkt . ("\0" x (-$len % 4)));
    }
    close($fh);
}

# head stops a capture that never stops writing sessions
sub run {
    my ($name) = @_;
    my $input = `../capture/capture -c config.test.ini -n test --regressionTests --tests -o plugins= -r $dir/$name.pcapng 2>&1 1>/dev/null | head -c 2000000 | ./tests.pl --fix`;
    my $out = eval { from_json($input, {relaxed => 1}) };
    ok($out, "$name: capture finished") or diag(substr($input, 0, 1000));
    return $out ? map { $_->{body} } @{$out->{sessions3}} : ();
}

# The packets of one session, 300 seconds apart so it is still active when it has been open long
# enough to save, which is where capture could save it forever
sub check {
    my ($name, $resol, $start, $parts, $first, $last) = @_;
    my $unit = 10 ** $resol;
    writePcapng($name, $resol, map { [1001, $start + $_ * 300 * $unit] } (0 .. 3));
    my @s = sort { $a->{firstPacket} <=> $b->{firstPacket} } run($name);
    is(scalar @s, $parts, "$name: session parts");
    is($s[0]->{firstPacket}, $first, "$name: first time");
    is($s[-1]->{lastPacket}, $last, "$name: last time");
}

my $max = 0xffffffff * 1000;

check("normal", 6, 1636459941000000, 2, 1636459941000, 1636460841000);

# Milliseconds written as if they were seconds
check("large", 6, 1636459941288000000, 1, $max, $max);

# Whole seconds, the top bit makes it negative as a time_t
check("negative", 0, 0xffffffffffff0000, 1, $max, $max);
