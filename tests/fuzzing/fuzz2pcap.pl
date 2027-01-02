#!/usr/bin/perl
# Copyright Andy Wick
# SPDX-License-Identifier: Apache-2.0
#
# The reverse of pcap2fuzz.pl: spread the fuzzloch inputs in some directories over a number of pcap files.
# Fuzzloch puts all the packets of an input in one session, a pcap uses the real addresses, so inputs
# with the same addresses share sessions. With -v each input gets its own vlan tag to keep them apart.
# Each NNN.pcap has a NNN.txt with the first packet number of every input.
# Usage: ./fuzz2pcap.pl [-v] <outdir> <number of pcaps> <corpus dir> [<corpus dir> ...]
use strict;
use warnings;
use File::Find;
use File::Path qw(make_path);

my $vlan = 0;
if (@ARGV && $ARGV[0] eq '-v') {
    $vlan = 1;
    shift @ARGV;
}
die "Usage: $0 [-v] <outdir> <number of pcaps> <corpus dir> ...\n" if (@ARGV < 3 || $ARGV[1] !~ /^[1-9]\d*$/);
my $outdir = shift @ARGV;
my $num = shift @ARGV;
make_path($outdir);

my @files;
find({ no_chdir => 1, wanted => sub { push @files, $_ if -f $_ } }, @ARGV);
@files = sort @files;

my $total = 0;
for (my $p = 0; $p < $num; $p++) {
    my $name = sprintf("%s/%03d", $outdir, $p);
    open my $out, '>:raw', "$name.pcap" or die "error opening $name.pcap: $!";
    open my $idx, '>', "$name.txt" or die "error opening $name.txt: $!";
    print $out pack('VvvVVVV', 0xa1b2c3d4, 2, 4, 0, 0, 65535, 1);

    my $packets = 0;
    my $inputs = 0;
    for (my $i = $p; $i < @files; $i += $num) {
        open my $in, '<:raw', $files[$i] or die "error opening $files[$i]: $!";
        my $buf = do { local $/; <$in> } // '';
        close $in;
        print $idx $packets + 1, " $files[$i]\n";
        my $tag = pack('nn', 0x8100, 1 + $inputs++ % 4094);

        # Stop at the same places, and use the same 16 packets a second, as LLVMFuzzerTestOneInput
        my $pos = 0;
        while (length($buf) - $pos > 3) {
            my $len = unpack('n', substr($buf, $pos, 2));
            $pos += 2;
            last if $len == 0 || $len > length($buf) - $pos;
            my $pkt = substr($buf, $pos, $len);
            $pos += $len;
            substr($pkt, 12, 0) = $tag if $vlan && $len >= 14;
            print $out pack('VVVV', 1700000000 + ($packets >> 4), $packets & 0xf, length($pkt), length($pkt)), $pkt;
            $packets++;
        }
    }
    close $out or die "error writing $name.pcap: $!";
    close $idx;
    $total += $packets;
}
print scalar(@files), " inputs, $total packets, $num pcaps in $outdir\n";
