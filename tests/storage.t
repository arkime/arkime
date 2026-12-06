use Test::More tests => 90;
use Cwd;
use URI::Escape;
use ArkimeTest;
use strict;

my $files = "file=*/pcap/storage_synthetic.pcap";

sub st {
    my ($count, $expression) = @_;
    countTest($count, "date=-1&expression=" . uri_escape("$files&&$expression"));
}

################################################################################
# iSCSI. The target's side of the first session is real traffic, lifted out of
# the MPLS pseudowires in Malcolm's MPLS.pcap, so the CHAP user name, the alias
# and the redirect address below all came off a wire rather than a generator.
    st(3, "protocols == iscsi");
    st(3, "iscsi.opcodeName == login-command");
    st(3, "iscsi.opcodeName == login-response");
    st(1, "iscsi.opcodeName == reject");
    st(1, "iscsi.opcode == 63");

# The names worth hunting on, which is nearly the whole point of the parser
    st(1, 'iscsi.initiatorName == "iqn.1993-08.org.debian:01:a1b2c3d4e5f6"');
    st(1, 'iscsi.targetName == "iqn.2001-05.com.equallogic:0-8a0906-site-torsn01"');
    st(1, "iscsi.targetAlias == site-torsn01-ctl");
    st(1, 'iscsi.targetAddress == "192.168.8.251:3260"');

# Authentication, and the CHAP user name a login offers
    st(1, "iscsi.authMethod == CHAP");
    st(1, "iscsi.authMethod == None");
    st(1, "iscsi.chapUser == calsn01");
    st(1, "iscsi.chapUser == wronguser");

# Login statuses, which are what make a refused login findable
    st(2, "iscsi.loginStatus == success");
    st(1, "iscsi.loginStatus == target-moved-temporarily");
    st(1, "iscsi.loginStatus == authentication-failed");

# A LUN is only read from the PDUs whose header carries one. A login puts its
# session id in those same bytes 8 to 15, so the session that is nothing but
# logins must have no LUN at all.
    st(1, "iscsi.lun == 3");
    st(0, "iscsi.lun == EXISTS! && port.src == 50050");
    st(0, "iscsi.lun == EXISTS! && port.src == 50052");

################################################################################
# NFS, through the rpc sub parser. RPC names the program for every session,
# including the mount one that has no sub parser of its own.
    st(5, "protocols == rpc");
    st(4, "protocols == nfs");
    st(1, "protocols == mount");
    st(4, "rpc.program == 100003");
    st(1, "rpc.program == 100005");
    st(0, "nfs.version == EXISTS! && port.src == 50057");

# File and directory names out of the version 3 calls that carry one. RENAME
# names two, the from and the to, and a parser that stopped at the first
# diropargs3 would find only the first.
    st(1, "nfs.filename == passwd");
    st(1, "nfs.filename == newfile.txt");
    st(1, "nfs.filename == subdir");
    st(1, "nfs.filename == scratch.tmp");
    st(1, "nfs.filename == before.dat");
    st(1, "nfs.filename == after.dat");

# The same LOOKUP behind an AUTH_UNIX credential. That credential is variable
# length, so finding this name is what says the walk stepped over it instead
# of reading a file handle length out of the middle of it.
    st(1, "nfs.filename == shadow");

# NFS over UDP, where a datagram is a whole message with no record marking
    st(1, "nfs.filename == udpfile");
    st(1, "protocols == nfs && ip.protocol == udp");
    st(3, "protocols == nfs && ip.protocol == tcp");

# Procedure names, and the numbering that differs between versions: 4 is
# LOOKUP in version 2 and ACCESS in version 3, and both are in one session
    st(4, "nfs.procedureName == LOOKUP");
    st(1, "nfs.procedureName == ACCESS");
    st(1, "nfs.procedureName == RENAME");
    st(1, "nfs.procedureName == REMOVE");
    st(1, "nfs.procedure == 4");

# Version 4 wraps every operation in a COMPOUND, so that is all this parser
# names for it. A version it doesn't know records its numbers and no name.
    st(1, "nfs.procedureName == COMPOUND");
    st(4, "nfs.version == 3");
    st(1, "nfs.version == 2");
    st(1, "nfs.version == 4");
    st(1, "nfs.version == 5");
