use Test::More tests => 182;
use Cwd;
use URI::Escape;
use ArkimeTest;
use strict;

my $files = "file=*/pcap/storage_synthetic.pcap";

sub st {
    my ($count, $expression) = @_;
    local $Test::Builder::Level = $Test::Builder::Level + 1;
    countTest($count, "date=-1&expression=" . uri_escape("$files&&$expression"));
}

################################################################################
# iSCSI. The target's side of the first session is real traffic, lifted out of
# the MPLS pseudowires in Malcolm's MPLS.pcap, so the CHAP user name, the alias
# and the redirect address below all came off a wire rather than a generator.
    st(7, "protocols == iscsi");
    st(7, "iscsi.opcodeName == login-command");
    st(7, "iscsi.opcodeName == login-response");
    st(1, "iscsi.opcodeName == reject");
    st(1, "iscsi.opcode == 63");

# The names worth hunting on, which is nearly the whole point of the parser
    st(1, 'iscsi.initiatorName == "iqn.1993-08.org.debian:01:a1b2c3d4e5f6"');
    st(1, 'iscsi.targetName == "iqn.2001-05.com.equallogic:0-8a0906-site-torsn01"');
    st(1, "iscsi.targetAlias == site-torsn01-ctl");
    st(1, 'iscsi.targetAddress == "192.168.8.251:3260"');

# Authentication, and the CHAP user name a login offers. An initiator offers a
# list, AuthMethod=CHAP,None, and the target answers with the one it picked.
# Only that answer is kept, so None is a session with no authentication and
# not one that was merely offered the choice: the discovery session offers
# both, settles on CHAP, and must not be found under None.
    st(2, "iscsi.authMethod == CHAP");
    st(1, "iscsi.authMethod == None");
    st(0, "iscsi.authMethod == None && port.src == 50062");
    st(0, 'iscsi.authMethod == "CHAP,None"');
    st(1, "iscsi.chapUser == calsn01");
    st(1, "iscsi.chapUser == wronguser");

# Login statuses, which are what make a refused login findable
    st(6, "iscsi.loginStatus == success");
    st(1, "iscsi.loginStatus == target-moved-temporarily");
    st(1, "iscsi.loginStatus == authentication-failed");

# A LUN is only read from the PDUs whose header carries one. A login puts its
# session id in those same bytes 8 to 15, so the session that is nothing but
# logins must have no LUN at all.
    st(1, "iscsi.lun == 3");
    st(0, "iscsi.lun == EXISTS! && port.src == 50050");
    st(0, "iscsi.lun == EXISTS! && port.src == 50052");

# Nor do the headers that leave those bytes reserved: a SCSI Response always, a
# Data In without the Acknowledge bit, a Data Out without a Target Transfer
# Tag. Every one of those in this capture is zero there, and none is LUN 0.
    st(0, "iscsi.lun == 0");
    st(1, "iscsi.lun == 4 && iscsi.lun == 6 && iscsi.lun == 8");
    st(1, "iscsi.lun == EXISTS! && port.src == 50061");

# A vendor specific opcode has no name, so it records as a number, and it is
# stepped over like any other PDU. There are two ranges of them, one in each
# half of the opcode space, and the command behind both is still read.
    st(1, "iscsi.opcode == 28");
    st(1, "iscsi.opcode == 62");
    st(1, "iscsi.lun == 10");

# The opcode is also all a BHS gives to classify on, so a session has to open
# with a named one to be taken for iSCSI at all. This one opens with a vendor
# specific opcode in both directions, which is framed like a PDU but named
# nothing, so it is something else on port 3260 and the login behind it is
# never reached.
    st(0, "protocols == iscsi && port.src == 50068");
    st(0, 'iscsi.targetName == "iqn.2026-01.org.arkime:vol13"');
    st(0, "iscsi.lun == 14");

# A discovery answers with every target it has, in a text data segment far
# longer than the part of one that is kept. The names at the front are read,
# the ones past the first few are not, and the logout behind it is still seen.
    st(1, 'iscsi.targetName == "iqn.2026-01.org.arkime:disc000"');
    st(1, 'iscsi.targetName == "iqn.2026-01.org.arkime:disc007"');
    st(1, 'iscsi.targetAddress == "10.9.0.1:3260,1"');
    st(0, 'iscsi.targetName == "iqn.2026-01.org.arkime:disc008"');
    st(0, 'iscsi.targetName == "iqn.2026-01.org.arkime:disc199"');
    st(1, "iscsi.opcodeName == logout-response && port.src == 50062");

# The Continue bit says the text carries on in the next PDU, and a name split
# across the two is neither half of itself
    st(1, 'iscsi.targetName == "iqn.2026-01.org.arkime:whole"');
    st(0, 'iscsi.targetName == "iqn.2026-01.org.arkime:spl"');
    st(0, 'iscsi.targetName == "iqn.2026-01.org.arkime:split"');
    st(1, "iscsi.targetAlias == after-split");

# Header and data digests, once a login settles on them, are four more bytes
# behind every header and every data segment. Stepped over, the commands and
# the text behind them are read. An offer of them that is turned down, which
# is the session with LUNs 4, 6 and 8 above, changes nothing.
    st(1, "iscsi.lun == 11 && iscsi.lun == 12");
    st(1, 'iscsi.targetName == "iqn.2026-01.org.arkime:afterdig"');
    st(1, "iscsi.opcode.cnt == 6 && port.src == 50063");
    st(1, 'iscsi.targetName == "iqn.2026-01.org.arkime:lastpair"');

################################################################################
# NFS, through the rpc sub parser. RPC names the program for every session,
# including the mount one that has no sub parser of its own.
    st(11, "protocols == rpc");
    st(10, "protocols == nfs");
    st(1, "protocols == mount");
    st(10, "rpc.program == 100003");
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
    st(9, "protocols == nfs && ip.protocol == tcp");

# Procedure names, and the numbering that differs between versions: 4 is
# LOOKUP in version 2 and ACCESS in version 3, and both are in one session
    st(8, "nfs.procedureName == LOOKUP");
    st(1, "nfs.procedureName == ACCESS");
    st(2, "nfs.procedureName == RENAME");
    st(2, "nfs.procedureName == REMOVE");
    st(2, "nfs.procedure == 4");

# Version 4 wraps every operation in a COMPOUND, so that is all this parser
# names for it. A version it doesn't know records its numbers and no name.
    st(1, "nfs.procedureName == COMPOUND");
    st(9, "nfs.version == 3");
    st(2, "nfs.version == 2");
    st(1, "nfs.version == 4");
    st(1, "nfs.version == 5");

################################################################################
# A read or a write is longer than anything worth buffering, so its payload is
# stepped over rather than held. Both of these sessions put a big transfer in
# front of the thing being checked for, which is only found if the parser kept
# its framing across it instead of giving up.
    st(1, "nfs.filename == after-big.dat");
    st(2, "nfs.procedureName == WRITE");
    st(4, "iscsi.opcodeName == scsi-data-in");
    st(1, "iscsi.lun == 9");
    st(0, "tags == iscsi:pdu-too-long");

# A four megabyte WRITE is the longest record a server allows and is still
# RPC. A record marker claiming a gigabyte is not: that is the framing lost,
# which tags the session and stops the parser before it reads anything else.
    st(1, "nfs.procedureName == WRITE && port.src == 50065");
    st(0, "tags == rpc:record-too-long && port.src == 50065");
    st(1, "tags == rpc:record-too-long");
    st(1, "tags == rpc:record-too-long && port.src == 50066");
    st(0, "nfs.filename == lost.dat");

# A message split over record marking fragments is not put back together, and
# the fragment that finishes it is not a message of its own, however much its
# bytes look like one
    st(0, "nfs.filename == ghost.dat");
    st(1, "nfs.filename == real.dat");

# File names are UTF-8 as often as not. One that isn't UTF-8 at all, or has a
# control character in it, is the walk having lost its place and is not kept.
    st(1, 'nfs.filename == "résumé.pdf"');
    st(1, 'nfs.filename == "报告.docx"');
    st(1, "nfs.filename.cnt == 2 && port.src == 50064");

# Version 2 names, whose file handle is a fixed 32 bytes with no length in
# front of it. Finding these says the walk used the version 2 layout: read as
# version 3, the first four bytes of the handle become a length and the name
# is never reached. RENAME carries two here as well, and LINK's name is behind
# a file handle of its own, so it is not read.
    st(1, "nfs.filename == hosts");
    st(1, "nfs.filename == v2from.dat");
    st(1, "nfs.filename == v2to.dat");
    st(0, "nfs.filename == v2hardlink");
    st(1, "nfs.filename.cnt == 8 && port.src == 50067");
    st(1, "nfs.filename == v2name");
