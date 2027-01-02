#!/usr/bin/perl
# Copyright Andy Wick
# SPDX-License-Identifier: Apache-2.0
#
# Convert pcap files into fuzzloch inputs: each packet becomes a 2 byte
# big-endian length followed by the raw frame.
# Default is one output file per pcap; with -f, one output file per flow
# (IP pair + ports), so a pcap with many sessions makes many seeds.
# Each output is capped at 10000 bytes, fuzzloch's -max_len.
# NULL/loopback, raw IP and Linux cooked captures get a fake ethernet header.
# Usage: ./pcap2fuzz.pl [-f] <outdir> <pcap> [<pcap> ...]
use strict;
use warnings;
use File::Path qw(make_path);

my $perFlow = 0;
if (@ARGV && $ARGV[0] eq '-f') {
    $perFlow = 1;
    shift @ARGV;
}
my $outdir = shift @ARGV or die "Usage: $0 [-f] <outdir> <pcap> ...\n";
make_path($outdir);
my $maxLen = 10000;

# Fuzzloch only takes ethernet, so rewrite other IP link types with a fake ethernet header.
# Returns undef for a frame that can't be converted.
sub toEther {
    my ($dlt, $fmt, $pkt) = @_;
    return $pkt if $dlt == 1;
    my ($skip, $etype);
    if ($dlt == 0 || $dlt == 108) {     # NULL/LOOP: 4 byte address family
        return undef if length($pkt) < 4;
        my $af = unpack($dlt == 108 ? 'N' : $fmt, $pkt);
        ($skip, $etype) = (4, $af == 2 ? 0x0800 : 0x86dd);
    } elsif ($dlt == 101 || $dlt == 12 || $dlt == 14 || $dlt == 228 || $dlt == 229) {    # raw IP
        return undef if length($pkt) < 1;
        ($skip, $etype) = (0, (unpack('C', $pkt) >> 4) == 6 ? 0x86dd : 0x0800);
    } elsif ($dlt == 113) {             # Linux cooked
        return undef if length($pkt) < 16;
        ($skip, $etype) = (16, unpack('n', substr($pkt, 14, 2)));
    } elsif ($dlt == 276) {             # Linux cooked v2
        return undef if length($pkt) < 20;
        ($skip, $etype) = (20, unpack('n', substr($pkt, 0, 2)));
    } else {
        return undef;
    }
    return "\x00\x00\x00\x00\x00\x01\x00\x00\x00\x00\x00\x02" . pack('n', $etype) . substr($pkt, $skip);
}

# Flow key for an ethernet frame, the same for both directions
sub flowKey {
    my ($pkt) = @_;
    my $off = 12;
    return 'other' if length($pkt) < $off + 2;
    my $etype = unpack('n', substr($pkt, $off, 2));
    while ($etype == 0x8100 || $etype == 0x88a8) {
        $off += 4;
        return 'other' if length($pkt) < $off + 2;
        $etype = unpack('n', substr($pkt, $off, 2));
    }
    $off += 2;

    my ($proto, $src, $dst, $l4);
    if ($etype == 0x0800 && length($pkt) >= $off + 20) {
        my $ihl = (unpack('C', substr($pkt, $off, 1)) & 0xf) * 4;
        $proto = unpack('C', substr($pkt, $off + 9, 1));
        $src = join('.', unpack('C4', substr($pkt, $off + 12, 4)));
        $dst = join('.', unpack('C4', substr($pkt, $off + 16, 4)));
        $l4 = $off + $ihl;
    } elsif ($etype == 0x86dd && length($pkt) >= $off + 40) {
        $proto = unpack('C', substr($pkt, $off + 6, 1));
        $src = unpack('H32', substr($pkt, $off + 8, 16));
        $dst = unpack('H32', substr($pkt, $off + 24, 16));
        $l4 = $off + 40;
    } else {
        return 'other';
    }

    if (($proto == 6 || $proto == 17) && length($pkt) >= $l4 + 4) {
        my ($sp, $dp) = unpack('nn', substr($pkt, $l4, 4));
        $src .= ":$sp";
        $dst .= ":$dp";
    }
    return join(' ', $proto, sort($src, $dst));
}

foreach my $file (@ARGV) {
    open my $in, '<:raw', $file or die "error opening $file: $!";
    my $hdr;
    read($in, $hdr, 24) == 24 or next;
    my $magic = unpack('V', $hdr);
    my $fmt;
    if ($magic == 0xa1b2c3d4 || $magic == 0xa1b23c4d) {
        $fmt = 'V';
    } elsif ($magic == 0xd4c3b2a1 || $magic == 0x4d3cb2a1) {
        $fmt = 'N';
    } else {
        warn "skipping $file, not a classic pcap\n";
        next;
    }
    my $dlt = unpack("x20$fmt", $hdr);
    if (!defined toEther($dlt, $fmt, "\x60" . "\x00" x 39)) {
        warn "skipping $file, linktype $dlt can't be converted to ethernet\n";
        next;
    }

    my %out;      # flow key -> fuzz input
    my @order;    # flow keys in first seen order
    my %full;     # flow keys that hit $maxLen
    my $rec;
    while (read($in, $rec, 16) == 16) {
        my (undef, undef, $caplen) = unpack("$fmt$fmt$fmt", $rec);
        my $pkt;
        last if read($in, $pkt, $caplen) != $caplen;
        next if $caplen == 0 || $caplen > 65535;
        $pkt = toEther($dlt, $fmt, $pkt);
        next if !defined $pkt;
        $caplen = length($pkt);
        my $key = $perFlow ? flowKey($pkt) : 'all';
        if (!exists $out{$key}) {
            $out{$key} = '';
            push @order, $key;
        }
        next if $full{$key};
        if (length($out{$key}) + 2 + $caplen > $maxLen) {
            $full{$key} = 1; # stop at the first packet that doesn't fit, so the flow has no gaps
            next;
        }
        $out{$key} .= pack('n', $caplen) . $pkt;
    }
    close $in;

    my $name = $file;
    $name =~ s{.*/}{};
    $name =~ s{\.pcap$}{};
    my $n = 0;
    foreach my $key (@order) {
        next if $out{$key} eq '';
        my $path = $perFlow ? "$outdir/$name-" . $n++ : "$outdir/$name";
        open my $o, '>:raw', $path or die "error opening $path: $!";
        print $o $out{$key};
        close $o;
    }
}
