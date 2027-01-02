#!/usr/bin/env perl
#
# SPDX-License-Identifier: Apache-2.0

use lib ".";
use strict;
use HTTP::Request::Common;
use LWP::UserAgent;
use JSON;
use Data::Dumper;
use Test::More;
use Test::Differences;
use Cwd;
use URI::Escape;
use TAP::Harness;
use TAP::Formatter::Session;
use File::Temp qw(tempdir);
use File::Path ();
use POSIX ();
use Time::HiRes ();
use ArkimeTest;
use Socket6 qw(AF_INET6 inet_pton);

$main::userAgent = LWP::UserAgent->new(timeout => 20, keep_alive => 10);
# Allow the self-signed cert used by mini-wise-source.js (https shutdown, etc)
$main::userAgent->ssl_opts(SSL_verify_mode => 0, verify_hostname => 0);

my $ELASTICSEARCH = $ENV{ELASTICSEARCH} = "http://127.0.0.1:9200";
my $USERSELASTICSEARCH = $ENV{USERSELASTICSEARCH} || $ELASTICSEARCH;
# No OpenSearch/Elasticsearch at all, see tests_noes.sh
my $NOES = $ENV{ARKIME_TEST_NOES};
# What the macOS leaks tool writes to stderr, where the pcap tests read the sessions from
my $LEAKSNOISE = '^[a-zA-Z-]+\\([0-9]+\\) MallocStackLogging|^Process [0-9]+ is not debuggable';

$ENV{'PERL5LIB'} = getcwd();
$ENV{'TZ'} = 'US/Eastern';
$ENV{'NODE_ENV'} = 'development';
my $INSECURE = "";
my $SCHEME = "";
my $EXTRA = "";

################################################################################
sub doGeo {
    if (! -f "ipv4-address-space.csv") {
        system("curl -sSfLO --retry 3 --max-time 300 https://raw.githubusercontent.com/arkime/arkime-test-data/main/ipv4-address-space.csv");
    }

    if (! -f "oui.txt") {
        system("curl -sSfLO --retry 3 --max-time 300 https://raw.githubusercontent.com/arkime/arkime-test-data/main/oui.txt");
    }

    if (! -f "GeoLite2-City.mmdb") {
        system("curl -sSfLO --retry 3 --max-time 300 https://media.githubusercontent.com/media/arkime/arkime-test-data/main/GeoLite2-City.mmdb");
    }

    if (! -f "GeoLite2-ASN.mmdb") {
        system("curl -sSfLO --retry 3 --max-time 300 https://raw.githubusercontent.com/arkime/arkime-test-data/main/GeoLite2-ASN.mmdb");
    }

    if (! -f "plugins/test.so" || (stat('../capture/arkime.h'))[9] > (stat('plugins/test.so'))[9]) {
        system("cd plugins ; make");
    }
}
################################################################################
sub doFuzz2Pcap {
    my @files = @ARGV;
    foreach my $file (@files) {
        print "$file\n";
        open my $in, '<', "$file" or die "error opening $file: $!";
        open my $out, '>', "$file.pcap" or die "error opening $file.pcap: $!";
        binmode($in);
        binmode($out);

        my $buf;
        read($in, $buf, 1000000);

        my $len = length($buf);

        # Pcap file header
        syswrite($out, pack('H*', "d4c3b2a1020004000000000000000000ffff000001000000"));

        my $pos = 0;
        my $num = 0;
        while ($pos < $len) {
            my $ilen = unpack("x${pos}n", $buf);
            $pos += 2;
            syswrite($out, pack('VH*VV', $num, "00000000", $ilen, $ilen));
            syswrite($out, $buf, $ilen, $pos);
            $pos += $ilen;
            $num++;
        }

        close($in);
        close($out);
    }
}
################################################################################
sub doFuzz2PcapAll {
    die "<pcapfile> <glob1> [,,<globn>]" if ($#ARGV < 1);

    open my $out, '>', $ARGV[0] or die "error opening $ARGV[0]: $!";
    binmode($out);

    shift @ARGV;

    # Pcap file header
    syswrite($out, pack('H*', "d4c3b2a1020004000000000000000000ffff000001000000"));

    my $num = 0;

    foreach my $glob (@ARGV) {
        print "$glob\n";
	foreach my $file (glob $glob) {
	    print " $file\n";
	    open my $in, '<', "$file" or die "error opening $file: $!";
	    binmode($in);

	    my $buf;
	    read($in, $buf, 1000000);

	    my $len = length($buf);

	    my $pos = 0;
	    while ($pos < $len) {
		my $ilen = unpack("x${pos}n", $buf);
		last if ($pos + $ilen + 2 >= $len);
		$pos += 2;
		syswrite($out, pack('VH*VV', $num, "00000000", $ilen, $ilen));
		syswrite($out, $buf, $ilen, $pos);
		$pos += $ilen;
		$num++;
	    }

	    close($in);
	}
    }
    print "$num files\n";
    close($out);
}
################################################################################
sub sortObj {
    my ($parentkey,$obj) = @_;
    for my $key (keys %{$obj}) {
        my $r = ref $obj->{$key};
        if ($r eq "HASH") {
            sortObj($key, $obj->{$key});
        } elsif ($r eq "ARRAY") {
            if ($key eq "dns") {
                for my $dnsObj ( @{$obj->{$key}} ) {
                    sortObj($key, $dnsObj);
                }
            }
            next if (scalar (@{$obj->{$key}}) < 2);
            next if ($key =~ /^(packetPos|packetLen|cert|dns)$/);
            next if ("$parentkey.$key" =~ /dns.answers|vlan.id/);
            if ("$parentkey.$key" =~ /http.statuscode|icmp.type|icmp.code/) {
                my @tmp = sort { $a <=> $b } (@{$obj->{$key}});
                $obj->{$key} = \@tmp;
            } elsif ($key eq "zeekintel") {
                my @tmp = sort {
                    ($a->{indicator_type} // '') cmp ($b->{indicator_type} // '')
                        || ($a->{indicator} // '') cmp ($b->{indicator} // '')
                        || ($a->{where} // '') cmp ($b->{where} // '')
                        || ($a->{source} // '') cmp ($b->{source} // '')
                } (@{$obj->{$key}});
                $obj->{$key} = \@tmp;
            } else {
                my @tmp = sort (@{$obj->{$key}});
                $obj->{$key} = \@tmp;
            }
        }
    }
}
################################################################################
sub sortJson {
    my ($json) = @_;

    foreach my $session (@{$json->{sessions3}}) {
        sortObj("", $session->{body});
    }

    @{$json->{sessions3}} = sort {
        return $a->{body}->{firstPacket} <=> $b->{body}->{firstPacket} if ($a->{body}->{firstPacket} != $b->{body}->{firstPacket});
        return $a->{body}->{lastPacket} <=> $b->{body}->{lastPacket} if ($a->{body}->{lastPacket} != $b->{body}->{lastPacket});
        return $a->{body}->{source}->{port} <=> $b->{body}->{source}->{port} if ($a->{body}->{source}->{port} != $b->{body}->{source}->{port});
        return $a->{body}->{source}->{ip} cmp $b->{body}->{source}->{ip} if (($a->{body}->{source}->{ip} // '') ne ($b->{body}->{source}->{ip} // ''));
        return ($a->{body}->{destination}->{port} // 0) <=> ($b->{body}->{destination}->{port} // 0) if (($a->{body}->{destination}->{port} // 0) != ($b->{body}->{destination}->{port} // 0));
        return ($a->{body}->{destination}->{ip} // '') cmp ($b->{body}->{destination}->{ip} // '');
    } @{$json->{sessions3}};
    return $json;
}
################################################################################
sub doTests {
    my @files = @ARGV;
    @files = (glob ("pcap/*.pcap"), glob ("pcap/*.pcapng")) if ($#files == -1);

    plan tests => scalar @files;

    my @runs;
    my @leaked;
    foreach my $origfilename (@files) {
        my $filename = $origfilename;
        if ($filename =~ /\.pcapng$/) {
            $filename = substr($filename, 0, -7);
        } elsif ($filename =~ /\.pcap$/) {
            $filename = substr($filename, 0, -5);
        } else {
            $origfilename = "$filename.pcap";
        }
        die "Missing $filename.test" if (! -f "$filename.test");

        my $cmd = "../capture/capture $SCHEME $EXTRA --tests -c config.test.ini -n test -r $origfilename 2>&1 1>/dev/null | ./tests.pl --fix";

        if ($main::valgrind) {
            $cmd = "G_SLICE=always-malloc valgrind --leak-check=full --log-file=$filename.val " . $cmd;
        }

        # leaks puts its report on stdout after capture's log, and a few lines of its own on stderr
        if ($main::macleaks) {
            $cmd = "MallocStackLogging=1 leaks --atExit -- ../capture/capture $SCHEME $EXTRA --tests -c config.test.ini -n test -r $origfilename 2>&1 1>$filename.leaks | grep -v -E '$LEAKSNOISE' | ./tests.pl --fix";
        }

        push @runs, {filename => $filename, cmd => $cmd};
    }

    # Run up to --jobs captures at once, each child saves its output to a file,
    # results are still compared in order so the output matches a serial run
    my $outDir = tempdir(CLEANUP => 1);
    # exit normally on ^C or kill so the output dir still gets cleaned up
    local $SIG{INT} = sub { exit 130 };
    local $SIG{TERM} = sub { exit 143 };
    my %running;
    my @finished;
    my $started = 0;
    for (my $i = 0; $i <= $#runs; $i++) {
        while ($started <= $#runs && scalar(keys %running) < $main::jobs) {
            print "$runs[$started]->{cmd}\n" if ($main::debug);
            my $pid = fork();
            die "fork failed: $!" if (!defined $pid);
            if ($pid == 0) {
                $SIG{INT} = $SIG{TERM} = 'DEFAULT';
                my $out = `$runs[$started]->{cmd}`;
                open my $ofh, '>', "$outDir/$started" or POSIX::_exit(1);
                print $ofh $out;
                close $ofh;
                # skip Test::More's END block in the child
                POSIX::_exit(0);
            }
            $runs[$started]->{start} = Time::HiRes::time();
            $running{$pid} = $started++;
        }

        while (!$finished[$i]) {
            my $pid = waitpid(-1, 0);
            die "waitpid failed: $!" if ($pid == -1);
            if (exists $running{$pid}) {
                my $done = delete $running{$pid};
                $finished[$done] = 1;
                $runs[$done]->{ms} = int((Time::HiRes::time() - $runs[$done]->{start}) * 1000);
            }
        }

        my $filename = $runs[$i]->{filename};
        open my $fh, '<', "$filename.test" or die "error opening $filename.test: $!";
        my $savedData = do { local $/; <$fh> };
        my $savedJson = sortJson(from_json($savedData, {relaxed => 1}));

        open my $tfh, '<', "$outDir/$i" or die "error opening capture output for $filename: $!";
        my $testData = do { local $/; <$tfh> };
        my $testJson;

        eval {
            $testJson = sortJson(from_json($testData, {relaxed => 1}));
            1;
        } or do {
            my $e = $@;
            print "$e\n";
            print $testData, "\n";
            exit 1;
        };

        eq_or_diff($testJson, $savedJson, "$filename [$runs[$i]->{ms}ms]", { context => 3 });

        # Only keep the reports that have something in them
        if ($main::macleaks) {
            my $report = "";
            if (open my $lfh, '<', "$filename.leaks") {
                $report = do { local $/; <$lfh> };
                close $lfh;
            }
            if ($report =~ /: (\d+) leaks? for (\d+) total leaked bytes/) {
                if ($1 == 0) {
                    unlink("$filename.leaks");
                } else {
                    push @leaked, "$filename.leaks: $1 " . ($1 == 1 ? "leak" : "leaks") . ", $2 bytes";
                }
            } else {
                push @leaked, "$filename.leaks: no leaks report, capture may have crashed";
            }
        }
    }

    if ($main::macleaks) {
        diag(scalar(@leaked) . " of " . scalar(@files) . " leaked");
        diag($_) foreach (@leaked);
    }
}
################################################################################
# Timestamped progress, "[time] msg" is printed when a step starts and " [Nms]" when it ends.
# With --debug other output comes in between, so each gets its own line.
my ($stepName, $stepStart);
sub stepEnd {
    return if (!defined $stepName);
    my $ms = int((Time::HiRes::time() - $stepStart) * 1000);
    local $| = 1;
    print $main::debug ? POSIX::strftime("[%H:%M:%S] ", localtime()) . "$stepName [${ms}ms]\n" : " [${ms}ms]\n";
    undef $stepName;
}
sub step {
my ($msg) = @_;
    stepEnd();
    ($stepName, $stepStart) = ($msg, Time::HiRes::time());
    lockProgress($msg);
    local $| = 1;
    print POSIX::strftime("[%H:%M:%S] ", localtime($stepStart)) . $msg . ($main::debug ? "\n" : "");
}
################################################################################
sub doFix {
    my $data = do { local $/; <> };
    my $json;
    eval {
        $json = from_json($data, {relaxed => 1});
        1;
    } or do {
        my $e = $@;
        print "$e\n";
        print $data, "\n";
        exit 1;
    };

    fix($json);
    $json = to_json($json, {pretty => 1, canonical => 1});
    $json =~ s/^((?:   )+)/(' ' x (length($1) \/ 3))/gme;
    print $json, "\n";
}

################################################################################
sub fix {
my ($json) = @_;
    my $json = sortJson($json);
    foreach my $session (@{$json->{sessions3}}) {
        my $body = $session->{body};

        delete $session->{header}->{index}->{_id};
        if (exists $body->{rootId}) {
            $body->{rootId} = "SET";
        }
        if (exists $body->{timestamp}) {
            $body->{timestamp} = "SET";
        }
        if (exists $body->{"\@timestamp"}) {
            $body->{"\@timestamp"} = "SET";
        }

        if ($body->{srcIp} =~ /:/) {
            $body->{srcIp} = join ":", (unpack("H*", inet_pton(AF_INET6, $body->{srcIp})) =~ m/(....)/g );
        }
        if ($body->{dstIp} =~ /:/) {
            $body->{dstIp} = join ":", (unpack("H*", inet_pton(AF_INET6, $body->{dstIp})) =~ m/(....)/g );
        }

        if (exists $body->{dns}) {
            for (my $i = 0; $i < @{$body->{dns}}; $i++) {
                if (exists $body->{dns}[$i]->{ip}) {
                    for (my $j = 0; $j < @{$body->{dns}[$i]->{ip}}; $j++) {
                        if ($body->{dns}[$i]->{ip}[$j] =~ /:/) {
                            $body->{dns}[$i]->{ip}[$j] = join ":", (unpack("H*", inet_pton(AF_INET6, $body->{dns}[$i]->{ip}[$j])) =~ m/(....)/g );
                        }
                    }
                }

                if (exists $body->{dns}[$i]->{nameserverIp}) {
                    for (my $j = 0; $j < @{$body->{dns}[$i]->{nameserverIp}}; $j++) {
                        if ($body->{dns}[$i]->{nameserverIp}[$j] =~ /:/) {
                            $body->{dns}[$i]->{nameserverIp}[$j] = join ":", (unpack("H*", inet_pton(AF_INET6, $body->{dns}[$i]->{nameserverIp}[$j])) =~ m/(....)/g );
                        }
                    }
                }

                if (exists $body->{dns}[$i]->{mailserverIp}) {
                    for (my $j = 0; $j < @{$body->{dns}[$i]->{mailserverIp}}; $j++) {
                        if ($body->{dns}[$i]->{mailserverIp}[$j] =~ /:/) {
                            $body->{dns}[$i]->{mailserverIp}[$j] = join ":", (unpack("H*", inet_pton(AF_INET6, $body->{dns}[$i]->{mailserverIp}[$j])) =~ m/(....)/g );
                        }
                    }
                }
            }
        }
    }
}

################################################################################
sub doMake {
    foreach my $origfilename (@ARGV) {
        my $filename = $origfilename;
        if ($filename =~ /\.pcapng$/) {
            $filename = substr($filename, 0, -7);
        } elsif ($filename =~ /\.pcap$/) {
            $filename = substr($filename, 0, -5);
        } else {
            $origfilename = "$filename.pcap";
        }
        # Reject filenames with shell metacharacters / NUL since we still need
        # a shell to set up the pipe + redirection below.
        if ($origfilename =~ /[\0\n\r`\$;&|<>(){}*?!"'\\]/) {
            die "Invalid filename (contains shell metacharacter): $origfilename\n";
        }
        if ($main::debug) {
          print("../capture/capture $EXTRA --tests -c config.test.ini -n test -r $origfilename 2>&1 1>/dev/null | ./tests.pl --fix > $filename.test\n");
        }
        system("../capture/capture $EXTRA --tests -c config.test.ini -n test -r $origfilename 2>&1 1>/dev/null | ./tests.pl --fix > $filename.test");
    }
}
################################################################################
sub ip2bin {
    my @parts = split(/\./, $_[0]);
    return pack('H*', sprintf("%02x%02x%02x%02x", $parts[0], $parts[1], $parts[2], $parts[3]));
}
################################################################################
sub doReip {
    open my $in, '<', "$ARGV[0]" or die "error opening $ARGV[0]: $!";
    open my $out, '>', "$ARGV[0].tmp" or die "error opening $ARGV[0].tmp: $!";
    binmode($in);
    binmode($out);

    my $buf;
    read($in, $buf, 1000000);

    for (my $i = 1; $i < $#ARGV; $i+=2) {
        my $src = ip2bin($ARGV[$i]);
        my $dst = ip2bin($ARGV[$i+1]);
        $buf =~ s/\Q$src\E/$dst/g;
    }

    syswrite($out, $buf);

    close($in);
    close($out);
}
################################################################################
sub doShutdown {
    $main::userAgent->post("http://localhost:8123/regressionTests/shutdown");
    $main::userAgent->post("http://localhost:8124/regressionTests/shutdown");
    $main::userAgent->post("http://localhost:8125/regressionTests/shutdown");
    $main::userAgent->post("http://localhost:8126/regressionTests/shutdown");
    $main::userAgent->post("http://localhost:8127/regressionTests/shutdown");
    $main::userAgent->post("http://localhost:8128/regressionTests/shutdown");
    $main::userAgent->post("http://localhost:8200/regressionTests/shutdown");
    $main::userAgent->post("http://localhost:8081/regressionTests/shutdown");
    $main::userAgent->post("http://localhost:8008/regressionTests/shutdown");
    $main::userAgent->post("http://localhost:3218/regressionTests/shutdown");
    $main::userAgent->post("http://localhost:7200/regressionTests/shutdown");
    if (my $rs2 = IO::Socket::INET->new(PeerAddr => "127.0.0.1", PeerPort => 7379, Proto => "tcp")) { $rs2->autoflush(1); print $rs2 "*1\r\n\$8\r\nSHUTDOWN\r\n"; my $resp = <$rs2>; $rs2->close(); }
    eval { $main::userAgent->get("http://localhost:4566/_shutdown"); };
    eval { $main::userAgent->get("https://localhost:9998/_shutdown"); };
}

# The [test] node's plugins from config.test.ini
sub testPlugins {
    open my $fh, '<', "config.test.ini" or die "Can't open config.test.ini: $!";
    my $section = "";
    while (<$fh>) {
        $section = $1 if (/^\[(.*)\]/);
        return $1 if ($section eq "test" && /^plugins\s*=\s*(.*?)\s*$/);
    }
    return "";
}
################################################################################
# One viewer test run per host, every checkout shares the test db and ports.
# The lock is a directory since mkdir is atomic. owner says who has it and
# current is rewritten on every step and test, so a waiter can tell a stuck run.
my $LOCK = "/tmp/arkime-viewer-tests.lock";
my $LOCKSTUCK = 600;
my ($lockPid, $lockServices) = (0, 0);

sub lockSay {
    print POSIX::strftime("[%H:%M:%S] ", localtime()), @_, "\n";
}

sub lockAge {
my ($secs) = @_;
    return $secs < 60 ? "${secs}s" : int($secs / 60) . "m" . ($secs % 60) . "s";
}

sub lockRead {
my ($file) = @_;
    open(my $fh, '<', "$LOCK/$file") or return "";
    local $/;
    return <$fh> // "";
}

sub lockProgress {
my ($what) = @_;
    return if ($lockPid != $$);
    open(my $fh, '>', "$LOCK/current") or return;
    print $fh "$what\n";
    close($fh);
}

sub lockAlive {
my ($pid) = @_;
    return kill(0, $pid) || $!{EPERM};
}

# undef when the lock went away
sub lockOwner {
    my %owner = (text => lockRead("owner"));
    $owner{$1} = $2 while ($owner{text} =~ /^(\w+):[ \t]*(.*?)[ \t]*$/mg);
    # A lock taken by hand only has a pid somewhere in its text
    ($owner{pid}) = $owner{text} =~ /\bpid\D{0,3}(\d+)/i if (($owner{pid} // "") !~ /^\d+$/);
    my @lock = stat($LOCK) or return;
    my @since = stat("$LOCK/owner");
    my @progress = stat("$LOCK/current");
    $owner{since} = @since ? $since[9] : $lock[9];
    $owner{progress} = @progress ? $progress[9] : $owner{since};
    $owner{current} = lockRead("current");
    $owner{current} =~ s/\s+$//;
    if ($owner{checkout}) {
        $owner{desc} = "pid $owner{pid}, tests.pl $owner{cmd} in $owner{checkout}";
    } else {
        ($owner{desc} = $owner{text}) =~ s/\s*\n\s*/, /g;
        $owner{desc} =~ s/, $//;
        $owner{desc} ||= "an unknown owner";
    }
    return \%owner;
}

# Only removes the lock when it still belongs to $owner
sub lockRemove {
my ($owner) = @_;
    return 1 if (! -d $LOCK);
    return 0 if (lockRead("owner") ne $owner->{text});
    File::Path::remove_tree($LOCK, {error => \my $err});
    return 1 if (! -d $LOCK);
    lockSay("Can't remove $LOCK, remove it by hand");
    return 0;
}

sub lockBreak {
my ($owner) = @_;
    my $pid = $owner->{pid};
    if ($pid && lockAlive($pid)) {
        lockSay("Stopping pid $pid");
        kill('TERM', $pid);
        for (1 .. 100) {
            last if (!lockAlive($pid));
            Time::HiRes::sleep(0.1);
        }
        kill('KILL', $pid) if (lockAlive($pid));
    }
    doShutdown();
    lockRemove($owner);
}

# The first test port something is listening on
sub lockListening {
    foreach my $port (8123, 7379) {
        my $sock = IO::Socket::INET->new(PeerAddr => $ArkimeTest::host, PeerPort => $port, Proto => 'tcp') or next;
        close($sock);
        return $port;
    }
    return;
}

sub lockListener {
my ($port) = @_;
    my ($pid) = `lsof -nP -iTCP:$port -sTCP:LISTEN -t 2>/dev/null` =~ /(\d+)/;
    ($pid) = `ss -ltnpH 'sport = :$port' 2>/dev/null` =~ /pid=(\d+)/ if (!$pid);
    return "port $port" if (!$pid);
    my $command = `ps -o command= -p $pid 2>/dev/null`;
    $command =~ s/\s+$//;
    return "port $port, pid $pid, " . substr($command, 0, 160);
}

# Asks on a terminal, otherwise $auto decides
sub lockShouldFix {
my ($question, $auto) = @_;
    return $auto if (! -t STDIN || ! -t STDOUT);
    local $| = 1;
    print "$question [y/N] ";
    return (<STDIN> // "") =~ /^\s*y/i;
}

sub lockAcquire {
my ($cmd) = @_;
    my %signo = (HUP => 1, INT => 2, TERM => 15);
    # exit normally on ^C or kill so END releases the lock
    $SIG{$_} = sub { exit(128 + $signo{$_[0]}) } foreach (keys %signo);

    my ($start, $lastSay, $asked, $holder, $cleanup, $waited) = (time(), 0, 0, "", 0, 0);
    until (mkdir($LOCK)) {
        die "Can't create $LOCK: $!\n" if (!$!{EEXIST});
        my $owner = lockOwner() or next;
        my $now = time();
        my $pid = $owner->{pid};

        if ($pid && !lockAlive($pid)) {
            lockSay("Removing the stale viewer test lock, pid $pid is gone ($owner->{desc})");
            $cleanup = 1;
            sleep(1) if (!lockRemove($owner));
            next;
        }

        # Tests against a --viewerhang's viewers run beside it
        return if ($cmd eq "--viewernostart" && ($owner->{cmd} // "") eq "--viewerhang");

        ($holder, $lastSay, $asked) = ($owner->{text}, 0, 0) if ($owner->{text} ne $holder);
        my $idle = $now - $owner->{progress};
        if ($now - $lastSay >= 30) {
            $lastSay = $waited = $now;
            lockSay("Waiting " . lockAge($now - $start) . " for the viewer test lock $LOCK");
            print "    held " . lockAge($now - $owner->{since}) . " by $owner->{desc}\n";
            print "    at: $owner->{current}, " . lockAge($idle) . " ago\n" if ($owner->{current} ne "");
        }

        if ($idle > $LOCKSTUCK && $now - $asked > $LOCKSTUCK) {
            $asked = $now;
            # A --viewerhang is somebody's dev setup, only a person gets to stop it
            my $hang = ($owner->{cmd} // "") eq "--viewerhang";
            if (lockShouldFix("The lock holder has shown no progress in " . lockAge($idle) . ", stop it and take the lock?", !$hang)) {
                lockSay("Taking the lock from $owner->{desc}, no progress in " . lockAge($idle));
                lockBreak($owner);
                $cleanup = 1;
                next;
            }
            lockSay("Not stopping it, " . ($hang ? "it is a --viewerhang" : "asking again in " . lockAge($LOCKSTUCK)) . ($pid ? ". To stop it: kill $pid" : ""));
        }
        sleep(1);
    }

    $lockPid = $$;
    open(my $fh, '>', "$LOCK/owner") or die "Can't write $LOCK/owner: $!\n";
    print $fh "pid: $$\ncmd: $cmd\ncheckout: " . getcwd() . "\nuser: " . (getpwuid($<) // $<) . "\nstarted: " . POSIX::strftime("%Y-%m-%d %H:%M:%S", localtime()) . "\n";
    close($fh);

    # Something on the test ports now was started without the lock
    my ($seen, $port) = (0);
    while ($cmd ne "--viewernostart" && defined($port = lockListening())) {
        my $now = time();
        $seen ||= $now;
        if ($cleanup) {
            # What the run we took the lock from left behind
            $cleanup = 0;
            doShutdown();
        } elsif ($now - $seen >= 3 && $now - $lastSay >= 30) {
            $lastSay = $waited = $now;
            lockSay("Waiting " . lockAge($now - $start) . " for test services running without the lock");
            print "    " . lockListener($port) . "\n";
            lockProgress("waiting for port $port to be free");
        }

        if ($now - $seen > $LOCKSTUCK && $now - $asked > $LOCKSTUCK) {
            $asked = $now;
            if (lockShouldFix("Port $port has been in use for " . lockAge($now - $seen) . ", shut the test services down?", 1)) {
                lockSay("Shutting down the test services, port $port in use for " . lockAge($now - $seen));
                doShutdown();
            }
        }
        sleep(1);
    }

    $lockServices = 1 if ($cmd ne "--viewernostart");
    lockSay("Have the viewer test lock after " . lockAge(time() - $start)) if ($waited);
}

END {
    if ($lockPid && $lockPid == $$) {
        local $?;
        doShutdown() if ($lockServices);
        File::Path::remove_tree($LOCK);
    }
}
################################################################################
sub doViewer {
my ($cmd) = @_;

    die "Must run in tests directory" if (! -f "../db/db.pl");

    my $node = "node";
    $node = "c8 node" if ($main::c8);

    # With ClickHouse or dbPlugins sessions esProxy also tees the bulked sessions to their teech_ prefix
    if ($ArkimeTest::sessionsDbNonES) {
        # ARKIME_TEST_TEE2 is a second sessions db the tee also writes, [tee] sessionsDbUrl as a list
        $ENV{ARKIME_tee__sessionsDbUrl} = $ArkimeTest::sessionsDbUrl . ($ENV{ARKIME_TEST_TEE2} ? ";$ENV{ARKIME_TEST_TEE2}" : "");
        $ENV{ARKIME_tee__prefix} = "teech";
    }

    if ($cmd ne "--viewernostart" && $cmd ne "--viewerstart" && $cmd ne "--viewerhang") {
        step("Initializing ES") if (!$NOES);
        if ($NOES) {
        } elsif ($main::debug) {
            system("../db/db.pl $INSECURE --prefix tests $ELASTICSEARCH initnoprompt");
            system("../db/db.pl $INSECURE --prefix tests2 $ELASTICSEARCH initnoprompt --compression best_compression");
        } else {
            system("../db/db.pl $INSECURE --prefix tests $ELASTICSEARCH initnoprompt 2>&1 1>/dev/null");
            system("../db/db.pl $INSECURE --prefix tests2 $ELASTICSEARCH initnoprompt --compression best_compression 2>&1 1>/dev/null");
        }
        if ($ENV{ARKIME_TEST_SPLIT} && !$NOES) {
            system("../db/db.pl $INSECURE --prefix testscl $ELASTICSEARCH initnoprompt 2>&1 1>/dev/null");
            system("../db/db.pl $INSECURE --prefix tests2cl $ELASTICSEARCH initnoprompt 2>&1 1>/dev/null");
        }

        # Initialize ClickHouse if a sessionsDbUrl is configured for the test viewer
        my $sessionsDbUrl = $ArkimeTest::sessionsDbUrl;
        if ($sessionsDbUrl =~ m{^(clickhouses?|chttps?)://(.+)$}) {
            my $chUrl = ($1 eq "clickhouses" || $1 eq "chttps" ? "https" : "http") . "://$2";
            step("Initializing ClickHouse at $chUrl");
            # Test pcaps span two decades; partition none keeps the table at a
            # handful of parts so per-part query overhead stays negligible.
            my $chRc;
            if ($main::debug) {
                $chRc = system("../db/ch.pl --no-prompt --prefix tests_ --partition none $chUrl init");
            } else {
                $chRc = system("../db/ch.pl --no-prompt --prefix tests_ --partition none $chUrl init 2>&1 1>/dev/null");
            }
            die "ClickHouse init failed (is ClickHouse running at $chUrl?), aborting so tests don't run against stale sessions\n" if ($chRc != 0);
            # esProxy's [tee] sessionsDbUrl writes its copy of the bulked sessions here
            system("../db/ch.pl --no-prompt --prefix teech_ --partition none $chUrl init 2>&1 1>/dev/null") == 0 or die "ClickHouse tee init failed\n";
            # With no ES the tests2 viewers' sessions are in ClickHouse too
            system("../db/ch.pl --no-prompt --prefix tests2_ --partition none $chUrl init 2>&1 1>/dev/null") == 0 or die "ClickHouse tests2 init failed\n" if ($NOES);
        } elsif ($ArkimeTest::sessionsDbNonES) {
            step("Wiping the $sessionsDbUrl sessions");
            ArkimeTest::sessionsHelper("wipe", "tests_") or die "Couldn't wipe the sessions at $sessionsDbUrl\n";
            ArkimeTest::sessionsHelper("wipe", "teech_") or die "Couldn't wipe the tee sessions at $sessionsDbUrl\n";
        }
        if ($ArkimeTest::sessionsDbNonES && $ENV{ARKIME_TEST_TEE2}) {
            ArkimeTest::tee2Helper("wipe", "teech_") or die "Couldn't wipe the tee sessions at $ENV{ARKIME_TEST_TEE2}\n";
        }

        step("Loading tagger");
        my $tagQuiet = $main::debug ? "" : " > /dev/null";
        for my $t (["ip", "ip.tagger1.json", "iptaggertest1"], ["host", "host.tagger1.json", "hosttaggertest1"],
                   ["md5", "md5.tagger1.json", "md5taggertest1"], ["ip", "ip.tagger2.json", "iptaggertest2"],
                   ["host", "host.tagger2.json", "hosttaggertest2"], ["md5", "md5.tagger2.json", "md5taggertest2"],
                   ["email", "email.tagger2.json", "emailtaggertest2"], ["uri", "uri.tagger2.json", "uritaggertest2"]) {
            if ($NOES) {
                system("$node ../capture/plugins/taggerUpload.js -c config.test.ini -n test $INSECURE @$t$tagQuiet");
            } else {
                system("../capture/plugins/taggerUpload.pl $INSECURE $ELASTICSEARCH @$t$tagQuiet");
            }
        }
    }

    # Cont3xt's [arkime:test] and WISE's [elasticsearch:sessions] search the sessions wherever this run has them
    my $sessionsUrl = $ArkimeTest::sessionsDbUrl || $ELASTICSEARCH;

    if ($cmd ne "--viewernostart") {
        step("Starting mock servers");
        if ($main::debug) {
            system("perl mini-redis.pl --debug 7379 > /tmp/arkime.redis 2>&1 &");
            system("perl mini-aws.pl --debug 4566 > /tmp/arkime.aws 2>&1 &");
            system("node mini-wise-source.js --debug 9998 > /tmp/arkime.wisesource 2>&1 &");
        } else {
            system("perl mini-redis.pl 7379 > /dev/null &");
            # Always logged, a hung api-s3.t command's report shows its last requests
            system("perl mini-aws.pl --debug 4566 > /tmp/arkime.aws 2>&1 &");
            system("node mini-wise-source.js 9998 > /dev/null &");
        }

        # WISE connects to the mock Splunk/Databricks server at startup, so wait for it first
        waitFor($ArkimeTest::host, 9998, 1);
        waitFor($ArkimeTest::host, 9997, 1);

        my $wes = "-o 'wiseService.usersElasticsearch=$USERSELASTICSEARCH' -o 'elasticsearch:sessions.sessionsDbUrl=$sessionsUrl'";
        step("Starting WISE");
        if ($main::debug) {
            system("cd ../wiseService ; $node wiseService.js $wes $INSECURE --webcode thecode --webconfig --webconfig-trust ../tests/wise.webconfig.yml --regressionTests -c ../tests/config.wise.yaml > /tmp/arkime.wise &");
        } else {
            system("cd ../wiseService ; $node wiseService.js $wes $INSECURE --webcode thecode --webconfig --webconfig-trust ../tests/wise.webconfig.yml --regressionTests -c ../tests/config.wise.yaml > /dev/null &");
        }

        # WISE only listens once its sources have loaded, so it is ready as soon as it answers
        waitFor($ArkimeTest::host, 8081);
    }

    my $es = $NOES ? "-o 'elasticsearch='" : "-o 'elasticsearch=$ELASTICSEARCH'";
    my $ces = $NOES ? "-o 'cont3xt.elasticsearch='" : "-o 'cont3xt.elasticsearch=$ELASTICSEARCH'";
    $ces .= " -o 'arkime:test.sessionsDbUrl=$sessionsUrl'";
    my $ues = "-o 'usersElasticsearch=$USERSELASTICSEARCH'";
    my $cues = "-o 'cont3xt.usersElasticsearch=$USERSELASTICSEARCH'";
    my $pues = "-o 'parliament.usersElasticsearch=$USERSELASTICSEARCH'";
    my $mesCh = $ArkimeTest::sessionsDbUrl ? ",sessionsDbUrl:$ArkimeTest::sessionsDbUrl" : "";
    my $mesCluster = $ArkimeTest::dbUrl ? ",dbUrl:$ArkimeTest::dbUrl" : "";
    # Only the sessions follow sessionsDbUrl, a dbUrl that is not ES needs one for them
    my $mesNonESSessions = $ArkimeTest::clusterDbNonES ? ",sessionsDbUrl:" . ($NOES ? $ArkimeTest::sessionsDbUrl : $ELASTICSEARCH) : "";
    $mesCh ||= $mesNonESSessions;
    my ($mesSplit, $mesSplit2) = $ENV{ARKIME_TEST_SPLIT} ? (",dbPrefix:testscl,sessionsDbPrefix:tests", ",dbPrefix:tests2cl,sessionsDbPrefix:tests2") : ("", "");
    my $mes = "-o 'multiESNodes=$ELASTICSEARCH,prefix:tests,name:test$mesCh$mesCluster$mesSplit;$ELASTICSEARCH,prefix:tests2_,name:test2$mesNonESSessions$mesCluster$mesSplit2'";
    my $s3 = "-o 's3AccessKeyId=$ENV{s3AccessKeyId}' -o 's3SecretAccessKey=$ENV{s3SecretAccessKey}'";

    if ($cmd ne "--viewernostart" && $cmd ne "--viewerstart" && $cmd ne "--viewerhang") {
        $main::userAgent->get("$ELASTICSEARCH/_flush");
        $main::userAgent->get("$ELASTICSEARCH/_refresh");

        step("Loading PCAP");

        # tests/detections raise detections on the test pcaps, see detections.t and api-detections.t
        my $detections = "-o detectionsDir=detections -o disableDetections=allevents.so -o disablePython=false";
        $detections .= " -o 'plugins=" . testPlugins() . ";lua.so'" if (-f "../capture/plugins/lua.so");

        my $mcmd = "../capture/capture $es $INSECURE $SCHEME $main::copy $detections -c config.test.ini -n test -R pcap --flush";
        if (!$main::debug) {
            $mcmd .= " 2>&1 1>/dev/null";
        } else {
            $mcmd .= " --debug 1>/tmp/arkime.capture 2>&1";
        }


        if ($main::valgrind) {
            $mcmd = "G_SLICE=always-malloc valgrind --leak-check=full --log-file=arkime.val " . $mcmd;
        }

        if ($main::macleaks) {
            $mcmd = "MallocStackLogging=1 leaks --atExit -- ../capture/capture $es $INSECURE $SCHEME $main::copy $detections -c config.test.ini -n test -R pcap --flush > arkime.leaks 2>&1";
        }

        print "$mcmd\n" if ($main::debug);
        # Every test needs the pcaps. leaks exits with 1 when it finds any, not when capture fails
        if (system($mcmd) != 0 && !$main::macleaks) {
            my $status = $? & 127 ? "signal " . ($? & 127) : "status " . ($? >> 8);
            system("tail -50 /tmp/arkime.capture") if ($main::debug);
            die "capture failed to load the pcaps, $status\n";
        }

        die "Loaded" if ($cmd eq "--viewerload");
    }

    if ($cmd ne "--viewernostart") {
        step("Starting viewers");
        # The test viewer's detections forward file, see config.test.ini
        unlink("/tmp/arkime.detections-forward");
        if ($main::debug) {
            system("cd ../viewer ; $node --trace-warnings multies.js --regressionTests $mes -c ../tests/config.test.ini -n all --debug $INSECURE > /tmp/arkime.multies &");
            waitFor($ArkimeTest::host, 8200, 1);
            system("cd ../viewer ; $node --trace-warnings viewer.js --regressionTests $es $ues -c ../tests/config.test.ini -n test --debug $INSECURE > /tmp/arkime.test &");
            system("cd ../viewer ; $node --trace-warnings viewer.js --regressionTests $es $ues -c ../tests/config.test.ini -n test2 --debug $INSECURE $s3 > /tmp/arkime.test2 &");
            system("cd ../viewer ; $node --trace-warnings viewer.js --regressionTests $es $ues -c ../tests/config.test.ini -n test3 --debug -o s2sRegressionTests=true $INSECURE > /tmp/arkime.test3 &");
            system("cd ../viewer ; $node --trace-warnings viewer.js --regressionTests $es $ues -c ../tests/config.test.ini -n test4 --debug $INSECURE > /tmp/arkime.test4 &");
            system("cd ../viewer ; $node --trace-warnings viewer.js --regressionTests $es $ues -c ../tests/config.test.ini -n test5 --debug -o s2sRegressionTests=true $INSECURE > /tmp/arkime.test5 &");
            system("cd ../viewer ; $node --trace-warnings viewer.js --regressionTests $ues -c ../tests/config.test.ini -n all --debug $INSECURE > /tmp/arkime.all &");
            system("cd ../parliament ; $node --trace-warnings parliament.js --regressionTests $pues -c ../tests/parliament.tests.ini -n parliamenttest --debug $INSECURE > /tmp/arkime.parliament 2>&1 &");
            system("cd ../cont3xt ; $node --trace-warnings cont3xt.js $ces $cues --regressionTests -c ../tests/cont3xt.tests.ini --debug $INSECURE > /tmp/arkime.cont3xt 2>&1 &");
            system("cd ../viewer ; $node --trace-warnings esProxy.js --regressionTests $es -c ../tests/config.test.ini -n esproxy --debug $INSECURE > /tmp/arkime.esproxy &");
        } else {
            system("cd ../viewer ; $node multies.js --regressionTests $mes -c ../tests/config.test.ini -n all $INSECURE > /dev/null &");
            waitFor($ArkimeTest::host, 8200, 1);
            system("cd ../viewer ; $node viewer.js --regressionTests $es $ues -c ../tests/config.test.ini -n test $INSECURE > /dev/null &");
            system("cd ../viewer ; $node viewer.js --regressionTests $es $ues -c ../tests/config.test.ini -n test2 $INSECURE $s3 > /dev/null &");
            system("cd ../viewer ; $node viewer.js --regressionTests $es $ues -c ../tests/config.test.ini -n test3 -o s2sRegressionTests=true $INSECURE > /dev/null &");
            system("cd ../viewer ; $node viewer.js --regressionTests $es $ues -c ../tests/config.test.ini -n test4 $INSECURE > /dev/null &");
            system("cd ../viewer ; $node viewer.js --regressionTests $es $ues -c ../tests/config.test.ini -n test5 -o s2sRegressionTests=true $INSECURE > /dev/null &");
            system("cd ../viewer ; $node viewer.js --regressionTests $ues -c ../tests/config.test.ini -n all $INSECURE > /dev/null &");
            system("cd ../parliament ; $node parliament.js --regressionTests $pues -c ../tests/parliament.tests.ini -n parliamenttest $INSECURE > /dev/null 2>&1 &");
            system("cd ../cont3xt ; $node cont3xt.js $ces $cues --regressionTests -c ../tests/cont3xt.tests.ini $INSECURE > /dev/null 2>&1 &");
            system("cd ../viewer ; $node --trace-warnings esProxy.js --regressionTests $es -c ../tests/config.test.ini -n esproxy --debug $INSECURE >> /dev/null 2>&1 &");
        }
        if ($cmd eq "--viewerhang") {
           system("cd ../viewer/vueapp ; npx vite &");
           system("cd ../parliament/vueapp ; npx vite &");
           system("cd ../cont3xt/vueapp ; npx vite &");
           system("cd ../wiseService/vueapp ; npx vite &");
           printf("Everything started, hanging\n");
           lockProgress("everything started, hanging");
           sleep (10000);
        }
    }

    step("Waiting for viewers") if ($cmd eq "--viewernostart");
    waitFor($ArkimeTest::host, 8123);
    waitFor($ArkimeTest::host, 8124);
    waitFor($ArkimeTest::host, 8125);
    waitFor($ArkimeTest::host, 8126);
    waitFor($ArkimeTest::host, 8008);
    waitFor($ArkimeTest::host, 3218);
    # esProxy only proxies to OpenSearch/Elasticsearch
    waitFor($ArkimeTest::host, 7200) if (!$NOES);
    waitFor($ArkimeTest::host, 7379);
    waitFor($ArkimeTest::host, 4566);
    step("Preparing tests");
    sleep 1;

    # tests2 viewers need the fields capture added to tests
    if ($cmd ne "--viewernostart" && $cmd ne "--viewerstart" && $cmd ne "--viewerhang") {
        clusterCopy(8123, 8124, "fields");
        $main::userAgent->post("http://$ArkimeTest::host:$_/regressionTests/flushCache") for (8126, 8127, 8128);
    }

    $main::userAgent->get("$ELASTICSEARCH/_flush");
    $main::userAgent->get("$ELASTICSEARCH/_refresh");
    sleep 1;

    stepEnd();
    # timer prints each test's start time and how long it took, HARNESS_TIMER=0 turns it off
    {
        no warnings 'redefine';
        *TAP::Formatter::Session::time_report = sub {
            my ($self, $formatter, $parser) = @_;
            return "" if (!$formatter->timer || !defined $parser->start_time || !defined $parser->end_time);
            return sprintf(" [%dms]", ($parser->end_time - $parser->start_time) * 1000);
        };
    }
    my @tests = @ARGV;
    @tests = glob ("*.t") if ($#tests == -1);
    # esProxy only knows one prefix
    @tests = grep { !/^esProxy/ } @tests if ($ENV{ARKIME_TEST_SPLIT});
    # These only test OpenSearch/Elasticsearch, esProxy and db.pl
    @tests = grep { !/^(esProxy|dbpl|db-template|api-esadmin)/ } @tests if ($NOES);
    # These don't use the services or db the other tests change, so they run one after another beside the rest
    my %alone = map { ("$_.t" => 1) } qw(auth-config command-socket config config-validate decode detections detections-default drops
                                         lua nsmlog pcapng-time python rir rulesdir rulesv2 shutdown user-empty-roles zeekintel);
    my @alone = grep { $alone{$_} } @tests;
    my $beside = $main::jobs > 1 && @alone && @alone < @tests;
    my $harness = TAP::Harness->new({
        verbosity => ($ENV{HARNESS_VERBOSE} ? 1 : 0),
        timer => (($ENV{HARNESS_TIMER} // 1) ? 1 : 0),
        $beside ? (jobs => 2, rules => { par => [{ seq => \@alone }, { seq => '*' }] }) : ()
    });
    $harness->callback(parser_args => sub { lockProgress($_[1]->[0]) });
    my $parser = $harness->runtests(@tests);

# Cleanup
    if ($cmd ne "--viewernostart") {
        step("Shutting down");
        doShutdown();
        $lockServices = 0;
    }
    stepEnd();

# Coverage
    if ($main::c8) {
        system("cd ../viewer ; c8 report");
        system("cd ../wiseService ; c8 report");
        system("cd ../parliament ; c8 report");
        system("cd ../cont3xt ; c8 report");
    }

    exit(1) if ( $parser->has_errors );
}
################################################################################
$main::debug = 0;
$main::c8 = 0;
$main::valgrind = 0;
$main::macleaks = 0;
$main::copy = "";
$main::jobs = 4;
$main::cmd = "--capture";

while (scalar (@ARGV) > 0) {
    if ($ARGV[0] eq "--debug") {
        $main::debug = 1;
        shift @ARGV;
    } elsif ($ARGV[0] eq "--verbose") {
        $ENV{HARNESS_VERBOSE} = 1;
        shift @ARGV;
    } elsif ($ARGV[0] eq "--elasticsearch") {
        shift @ARGV;
        $ArkimeTest::elasticsearch = $ELASTICSEARCH = $ENV{ELASTICSEARCH} = $ARGV[0];
        # A dbUrl that isn't ES keeps the sessions in this one
        $ENV{ARKIME_default__sessionsDbUrl} = $ARGV[0] if ($ArkimeTest::sessionsDbDefaulted);
        shift @ARGV;
    } elsif ($ARGV[0] eq "--c8") {
        $main::c8 = 1;
        $main::debug = 1;
        system("rm -rf ../viewer/coverage");
        system("rm -rf ../wiseService/coverage");
        system("rm -rf ../parliament/coverage");
        system("rm -rf ../cont3xt/coverage");
        shift @ARGV;
    } elsif ($ARGV[0] eq "--extra") {
        shift @ARGV;
        $EXTRA = $ARGV[0];
        shift @ARGV;
    } elsif ($ARGV[0] eq "--insecure") {
        $ArkimeTest::userAgent->ssl_opts(
            SSL_verify_mode => 0,
            verify_hostname=> 0
        );
        $ENV{INSECURE} = $INSECURE = "--insecure";
        shift @ARGV;
    } elsif ($ARGV[0] eq "--valgrind") {
        $main::valgrind = 1;
        shift @ARGV;
    } elsif ($ARGV[0] eq "--macleaks") {
        die "--macleaks needs the macOS leaks tool" if ($^O ne "darwin");
        $main::macleaks = 1;
        shift @ARGV;
    } elsif ($ARGV[0] eq "--scheme") {
        $ENV{SCHEME} = $SCHEME = "--scheme";
        shift @ARGV;
    } elsif ($ARGV[0] eq "--libpcap") {
        $ENV{SCHEME} = $SCHEME = "--libpcap";
        shift @ARGV;
    } elsif ($ARGV[0] eq "--copy") {
        $main::copy = "--copy";
        shift @ARGV;
    } elsif ($ARGV[0] eq "--splitprefix") {
        $ENV{ARKIME_TEST_SPLIT} = 1;
        shift @ARGV;
    } elsif ($ARGV[0] eq "--jobs") {
        shift @ARGV;
        $main::jobs = $ARGV[0];
        die "--jobs requires a number >= 1" if (!defined $main::jobs || $main::jobs !~ /^[1-9]\d*$/);
        shift @ARGV;
    } elsif ($ARGV[0] =~ /^--(viewer|api-full|fix|make|capture|viewernostart|viewerstart|api-fast|viewerhang|viewerload|shutdown|help|reip|fuzz|fuzz2pcap|fuzz2pcapAll)$/) {
        $main::cmd = $ARGV[0];
        # Map new aliases to existing commands
        $main::cmd = "--viewer" if ($main::cmd eq "--api-full");
        $main::cmd = "--viewerstart" if ($main::cmd eq "--api-fast");
        shift @ARGV;
    } elsif ($ARGV[0] =~ /^--/) {
        print "Unknown option $ARGV[0]\n";
        $main::cmd = "--help";
        last;
    } else {
        last;
    }
}

# Every node with a prefix gets <prefix>cl_ for its cluster db, the viewers and capture read it from the environment.
# Debian's sh drops names with a - in them, so those are spelled DASH like the config expects.
if ($ENV{ARKIME_TEST_SPLIT}) {
    my $section;
    open(my $cfgFh, '<', "config.test.ini") or die "Can't open config.test.ini";
    while (<$cfgFh>) {
        $section = $1 if (/^\[(.*)\]/);
        next if (!$section || !/^prefix\s*=\s*(\S+?)_?\s*$/);
        my $prefix = $1;
        (my $name = $section) =~ s/-/DASH/g;
        $name =~ s/:/COLON/g;
        $name =~ s/\./DOT/g;
        $ENV{"ARKIME_${name}__dbPrefix"} = "${prefix}cl";
        $ENV{"ARKIME_${name}__sessionsDbPrefix"} = $prefix;
    }
    close($cfgFh);
}

if ($main::cmd eq "--fix") {
    doFix();
} elsif ($main::cmd eq "--make") {
    doMake();
} elsif ($main::cmd eq "--reip") {
    doReip();
} elsif ($main::cmd eq "--fuzz") {
    doGeo();
    local $ENV{G_SLICE} = "always-malloc";
    my @cmd = ("../capture/fuzzloch-capture", "-max_len=10000", "-timeout=5", @ARGV);
    print join(' ', @cmd), "\n";
    system(@cmd);
    # Pass on the fuzzer's status so scripts can tell when a run or merge failed or was killed
    exit(($? & 127) ? 128 + ($? & 127) : $? >> 8);
} elsif ($main::cmd eq "--fuzz2pcap") {
    doFuzz2Pcap();
} elsif ($main::cmd eq "--fuzz2pcapAll") {
    doFuzz2PcapAll();
} elsif ($main::cmd eq "--shutdown") {
    doShutdown();
} elsif ($main::cmd eq "--help") {
    print "$ARGV[0] [OPTIONS] [COMMAND] <pcap> files\n";
    print "Options:\n";
    print "  --elasticsearch <url>  Set elasticsearch URL\n";
    print "  --debug                Turn on debugging\n";
    print "  --valgrind             Use valgrind on capture\n";
    print "  --macleaks             Use the macOS leaks tool on capture, reports are saved as <pcap>.leaks\n";
    print "  --jobs <n>             Run up to n captures at once for the pcap tests (default 4),\n";
    print "                         1 also runs the viewer tests one at a time\n";
    print "  --splitprefix          Give the cluster db indices their own <prefix>cl_ prefix\n";
    print "\n";
    print "Commands:\n";
    print "  --help                 This help\n";
    print "  --make                 Create a .test file for each .pcap file on command line\n";
    print "  --reip file ip newip   Create file.tmp, replace ip with newip\n";
    print "  --api-full             API tests with full data reload (alias for --viewer)\n";
    print "                         This will init local ES, import data, start a viewer, run tests\n";
    print "  --api-fast             API tests without reloading data (alias for --viewerstart)\n";
    print "  --viewer               (legacy) Same as --api-full\n";
    print "  --viewerload           Init local ES and import data (like --api-full), then exit before running tests\n";
    print "  --viewerstart          (legacy) Same as --api-fast\n";
    print "  --fuzz [fuzzoptions]   Run fuzzloch\n";
    print "  --fuzz2pcap            Convert list of fuzzloch crash file into matching pcap file\n";
    print "  --fuzz2pcapAll <f> <g> Convert list of fuzzloch crash file into all.pcap file\n";
    print "  --shutdown             Send shutdown to all running test services (viewers, wise, parliament, cont3xt, multies, redis, s3)\n";
    print " [default] [pcap files]  Run each .pcap (default pcap/*.pcap) file thru ../capture/capture and compare to .test file\n";
    print "\n";
    print "The viewer commands share the test db and ports, so only one runs per host. The others wait for\n";
    print "/tmp/arkime-viewer-tests.lock, and take it from a run that shows no progress for 10 minutes.\n";
} elsif ($main::cmd =~ "^--viewer") {
    doGeo();
    setpgrp $$, 0;
    lockAcquire($main::cmd);
    doViewer($main::cmd);
} else {
    doGeo();
    doTests();
}

