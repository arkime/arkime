use Test::More tests => 246;
use Cwd;
use URI::Escape;
use ArkimeTest;
use strict;

my $files = "file=*/pcap/tds_synthetic.pcap";
my $real  = "file=*/pcap/tds7.pcap";

sub tds {
    my ($count, $expression) = @_;
    local $Test::Builder::Level = $Test::Builder::Level + 1;
    countTest($count, "date=-1&expression=" . uri_escape("$files&&$expression"));
}

sub tds7 {
    my ($count, $expression) = @_;
    local $Test::Builder::Level = $Test::Builder::Level + 1;
    countTest($count, "date=-1&expression=" . uri_escape("$real&&$expression"));
}

################################################################################
# A real SQL Server 2000 capture: client and server PRELOGIN both read, and the
# server answering not-supported means the login really is in the clear
    tds7(1, "protocols == tds");
    tds7(1, "tds.version == 8.0.341");
    tds7(1, "tds.version == 8.0.2039");
    tds7(1, "tds.version.cnt == 2");
    tds7(1, "tds.encryption == off");
    tds7(1, "tds.encryption == not-supported");
    tds7(1, "tds.instance == mssqlserver");
    tds7(1, "tags == tds:unencrypted");
    tds7(1, "user == testuser");

################################################################################
# 30 of the 33 synthetic sessions are TDS. Of the three that are not, two are
# malformed PRELOGINs on a non standard port, so only content classification
# sees them, and the third is the short header session near the end of this file.
    tds(30, "protocols == tds");
    tds(3, "protocols != tds");
    tds(0, "protocols == tds && port.src == 51005");   # option list runs off the end
    tds(0, "protocols == tds && port.src == 51006");   # terminator with no options
    tds(1, "port.src == 51005");
    tds(1, "port.src == 51006");

# the smallest legal PRELOGIN classifies but has nothing to report
    tds(1, "protocols == tds && port.src == 51007");
    tds(0, "tds.version == EXISTS! && port.src == 51007");
    tds(0, "tds.encryption == EXISTS! && port.src == 51007");

################################################################################
# tds.version is the product build out of the PRELOGIN VERSION option, and both
# sides send one
    tds(21, "tds.version == EXISTS!");
    tds(4, "tds.version == 16.0.1000");      # a client and a server, plus the one sided and MARS sessions
    tds(1, "tds.version == 16.0.4165");      # server answer in 51001
    tds(1, "tds.version == 15.0.4153");      # same value both ways, one entry
    tds(1, "tds.version.cnt == 2 && port.src == 51001");
    tds(4, "tds.version == 16.0.1");         # the four instance edge sessions
    tds(1, "tds.version == 255.255.65535");  # the largest the option can hold
    tds(1, "tds.version == 1.2.3");          # read through an overlapping offset
    tds(1, "tds.version == 11.0.7");         # option before a mid list terminator
    tds(0, "tds.version == 9.0.1");          # option too short to read, dropped
    tds(0, "tds.version == 12.0.9999");      # late PRELOGIN shaped response, ignored

################################################################################
# tds.encryption
    tds(22, "tds.encryption == EXISTS!");
    tds(5, "tds.encryption == off");
    tds(16, "tds.encryption == not-supported");
    tds(3, "tds.encryption == on");
    tds(1, "tds.encryption == required");
    tds(1, "tds.encryption == client-cert-off");
    tds(1, "tds.encryption == client-cert-on");
    tds(0, "tds.encryption == client-cert-required");

# an encryption value MS-TDS does not define is dropped, not guessed, but the
# rest of that PRELOGIN is still read
    tds(1, "tds.version == 14.0.3456");
    tds(1, "tds.encryption.cnt == 1 && port.src == 51003");

################################################################################
# The two server answers mean different things. ENCRYPT_NOT_SUP is cleartext
# throughout. ENCRYPT_OFF still puts the LOGIN7 inside TLS and only reverts
# afterwards, so it gets its own tag. From that answer on only the TLS handshake
# is read, nothing more is read as TDS.
    tds(16, "tags == tds:unencrypted");
    tds(2, "tags == tds:login-only-encryption");
    tds(1, "tags == tds:unencrypted && port.src == 51003");
    tds(1, "tags == tds:login-only-encryption && port.src == 51015");
    tds(1, "tags == tds:login-only-encryption && port.src == 51023");
    tds(0, "tags == tds:unencrypted && port.src == 51015");
    tds(0, "tags == tds:login-only-encryption && port.src == 51003");
    tds(0, "tags == tds:unencrypted && port == 51001");   # required/on
    tds(0, "tags == tds:unencrypted && port == 51002");   # client certificate
    tds(0, "tags == tds:unencrypted && port == 51008");   # server never answered

################################################################################
# tds.instance
    tds(13, "tds.instance == EXISTS!");
    tds(1, "tds.instance == sqlexpress");
    tds(1, "tds.instance == certinst");
    tds(1, "tds.instance == notpre");
    tds(1, "tds.instance == vedge");
    tds(1, "tds.instance == invert");
    tds(1, "tds.instance == big");
    tds(1, "tds.instance == tlswrap");
    tds(1, "tds.instance == rawtls");
    tds(1, "tds.instance == nonul");         # no NUL terminator
    tds(1, "tds.instance == ab");            # stops at the embedded NUL
    tds(1, "tds.instance == ok1");           # the one good option in a degenerate list
    tds(0, 'tds.instance == ""');            # the empty default instance is skipped
    tds(0, "tds.instance == EXISTS! && port.src == 51019");  # empty one, nothing stored

################################################################################
# An option list is only believed when every option fits inside the payload, so
# 51004's offsets past the end and overflowing lengths reject the whole packet
# and its values come from the server's answer alone
    tds(1, "tds.version == 13.0.5026");
    tds(0, "tds.instance == EXISTS! && port.src == 51004");
    tds(1, "tds.version.cnt == 1 && port.src == 51004");

# Options that do fit but say nothing are skipped one at a time, and the good
# option in the same list is still read
    tds(1, "tds.instance == ok1 && port.src == 51024");
    tds(0, "tds.version == EXISTS! && port.src == 51024");

################################################################################
# The server's first tabular response is a real result set, so nothing is read
# from it, and a PRELOGIN shaped one arriving later is ignored. The split
# LOGIN7 after all that still gives up its username.
    tds(1, "user == edgeuser");
    tds(1, "port.src == 51008 && tds.version.cnt == 1");
    tds(0, "port.src == 51008 && tds.encryption == on");

################################################################################
# A LOGIN7 split across segments with no PRELOGIN in front of it
    tds(1, "protocols == tds && port.src == 51011");
    tds(1, "user == splituser");
    tds(0, "tds.version == EXISTS! && port.src == 51011");
    tds(10, "user == EXISTS!");

################################################################################
# No handshake and the server's PRELOGIN answer first, so Arkime has the
# direction the other way round. Roles come from the packet type, so both sides
# are still read and the LOGIN7 username still comes out.
    tds(1, "protocols == tds && port == 51012");
    tds(1, "tds.version == 17.0.1");
    tds(1, "tds.version == 17.0.99");
    tds(1, "tds.instance == invert");
    tds(1, "user == inverteduser");
    tds(1, "tags == tds:unencrypted && port == 51012");

################################################################################
# What a real MSSQL capture usually looks like: no handshake and no login in
# the capture at all, so the registered port and a header check name it
    tds(1, "protocols == tds && port.src == 51013");
    tds(0, "tds.version == EXISTS! && port.src == 51013");
    tds(0, "tds.encryption == EXISTS! && port.src == 51013");

################################################################################
# A 20KB LOGIN7, legal but larger than the old 8192 byte reassembly buffer
    tds(1, "user == biguser");
    tds(1, "tds.instance == big");

################################################################################
# TDS carries the TLS handshake that follows PRELOGIN inside 0x12 packets. The
# server answering ENCRYPT_OFF means the login is inside TLS, so from that
# answer on the 0x12 packets are unwrapped as TLS records and never read as
# option lists. The first of them here would decode as 99.99.4660, and it isn't
# a TLS handshake either, so the session isn't tls.
    tds(1, "protocols == tds && port.src == 51015");
    tds(1, "tds.version == 16.0.4000");
    tds(0, "tds.version == 99.99.4660");
    tds(1, "tds.version.cnt == 1 && port.src == 51015");

# The first-0x12-only guard is what 51025 tests. A lossy capture never shows
# the server's answer, so the parser is still running when a second, perfectly
# well formed option list arrives. tds_is_prelogin accepts that list, so only
# the guard keeps its version out.
    tds(1, "protocols == tds && port.src == 51025");
    tds(1, "tds.version == 20.0.100");
    tds(0, "tds.version == 77.77.7777");
    tds(1, "tds.version.cnt == 1 && port.src == 51025");

# After the handshake the encrypted LOGIN7 is a bare TLS record, whose header
# reads as a plausible TDS header. The parser hands the handshake in the 0x12
# packets to the TLS parser and stops at the first bare record instead of
# walking it, so no session is wrongly tagged too long.
    tds(1, "protocols == tds && port.src == 51023");
    tds(1, "tds.version == 15.0.2000");
    tds(0, "tags == tds:packet-too-long");

# The handshake unwrapped from the 0x12 packets gives an encrypted login its
# tls fields. 51015 has no handshake in its 0x12 packets, and the one sided
# 51026 never shows the server's answer so its records aren't unwrapped.
    tds(2, "protocols == tls");
    tds(1, "protocols == tls && port.src == 51001");
    tds(1, "tls.ja4 == t10i000000_000000000000_000000000000 && port.src == 51001");
    tds(1, "protocols == tls && port.src == 51023");
    tds(0, "protocols == tls && port.src == 51015");
    tds(0, "protocols == tls && port.src == 51026");

################################################################################
# A one sided or lossy capture: the client's PRELOGIN is there but the server's
# answer never is, so nothing stops the parser before the bare TLS records
# start. A TLS record header reads as a TDS header of type 0x17 with a length
# of 0x300 plus the record length's high byte, so walking it consumed 768 bytes
# and then read the zeros after it as a header of length 0. Under 8, so this
# used to raise a false tds:packet-too-long. 0x17 is not a TDS packet type, so
# the walker leaves quietly on the first record and the PRELOGIN it already
# read is kept.
    tds(1, "protocols == tds && port.src == 51026");
    tds(1, "tds.instance == oneside");
    tds(0, "tags == tds:packet-too-long && port.src == 51026");

################################################################################
# MARS/SMP in the clear. An SMP frame starts with 0x53 and keeps its own 4 byte
# length at offset 4, so the bytes a TDS header has its length in hold the
# session id. Session id 0 is the usual first one, which read as a length is 0,
# so this raised a false tds:packet-too-long straight away.
    tds(1, "protocols == tds && port.src == 51027");
    tds(1, "tags == tds:unencrypted && port.src == 51027");
    tds(0, "tags == tds:packet-too-long && port.src == 51027");

################################################################################
# A TDS 4.2/5.0 login with no handshake where the server speaks first, so the
# client is on direction 1 and the login is not in buffer 0
    tds(1, "user == tds5user");
    tds(1, "protocols == tds && port == 51016");

################################################################################
# Payloads shorter than the 8 byte TDS header, which the two byte content
# classifiers still match. Reading the packet length before checking the
# header was there read past the end of a 3 byte payload, which fuzzing
# found. None of these is TDS.
    tds(0, "protocols == tds && port.src == 51028");
    tds(0, "tags == tds:packet-too-long && port.src == 51028");

################################################################################
# NTLM logins, with and without the PRELOGIN in front. The server's challenge is
# the first response when there is no PRELOGIN, the client's answer is still to come.
    tds(4, "protocols == ntlm");
    tds(4, "ntlm.domain == SQLDOM");
    tds(1, "user == nopregood && ntlm.host == NPGOOD && ntlm.result == success");
    tds(1, "user == noprebad && ntlm.host == NPBAD && ntlm.result == failure");
    tds(1, "user == pregood && ntlm.host == PGOOD && ntlm.result == success");
    tds(1, "user == prebad && ntlm.host == PBAD && ntlm.result == failure");
    tds(2, "ntlm.result == success");
    tds(2, "ntlm.result == failure");

# Nothing is read after a plain result as the first response, the login is over
    tds(1, "user == plainuser && port.src == 51033");
    tds(0, "user == ignoreduser");
