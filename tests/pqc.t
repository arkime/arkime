use Test::More tests => 121;
use Cwd;
use URI::Escape;
use JSON;
use ArkimeTest;
use strict;

my $files = "file=*/pcap/pqc_synthetic.pcap";

sub pqc {
    my ($count, $expression) = @_;
    local $Test::Builder::Level = $Test::Builder::Level + 1;
    countTest($count, "date=-1&expression=" . uri_escape("$files&&($expression)"));
}

################################################################################
# 26 sessions, 23 where both sides finished negotiating a key exchange. Not the
# TLS resumption that had none, the QUIC ServerHello that is too large to keep
# and the SSH server that never sent its KEXINIT
    pqc(23, "crypto.kex == EXISTS!");
    pqc(26, "crypto.kex.offer == EXISTS!");
    pqc(5, "crypto.kex == pqc");
    pqc(8, "crypto.kex == hybrid");
    pqc(6, "crypto.kex == classical");
    pqc(4, "crypto.kex == unknown");
    pqc(13, "crypto.kex == [pqc, hybrid]");

# What the client or initiator offered, usually more than one kind
    pqc(22, "crypto.kex.offer == classical");
    pqc(19, "crypto.kex.offer == hybrid");
    pqc(6, "crypto.kex.offer == pqc");
    pqc(5, "crypto.kex.offer == unknown");

# The server is what holds the session back, or the client is
    pqc(4, "crypto.kex.offer == [pqc, hybrid] && crypto.kex == classical");
    pqc(3, "crypto.kex.offer == classical && crypto.kex.offer != [pqc, hybrid, unknown]");

################################################################################
# TLS 1.3, the group the server selected and the ones the client listed
    pqc(1, "protocols == tls && tls.group == MLKEM1024 && crypto.kex == pqc");
    pqc(1, "protocols == tls && tls.group == SecP384r1MLKEM1024 && crypto.kex == hybrid");
    pqc(1, "protocols == tls && tls.group == x25519 && crypto.kex == classical && crypto.kex.offer == hybrid");
    pqc(6, "protocols == tls && tls.group.src == X25519MLKEM768");
    pqc(1, "tls.group.src == MLKEM1024 && tls.group.src.cnt == 5");

# TLS 1.2 has no post-quantum key exchange, with or without a group
    pqc(1, "tls.version == TLSv1.2 && tls.group != EXISTS! && tls.group.src != EXISTS! && crypto.kex == classical && crypto.kex.offer == classical");

# Nothing classical offered, the GREASE value in the list isn't a group
    pqc(1, "tls.group == SecP256r1MLKEM768 && crypto.kex == hybrid && crypto.kex.offer == hybrid && crypto.kex.offer == pqc && crypto.kex.offer != classical && tls.group.src.cnt == 4");

# A group there is no name for is unknown, never classical
    pqc(1, "protocols == tls && tls.group == 0xfe99 && crypto.kex == unknown && crypto.kex != [classical, hybrid, pqc] && crypto.kex.offer == unknown && crypto.kex.offer == classical");
    pqc(3, "tls.group.src == 0xfe99 && crypto.kex.offer == unknown");

# The Kyber drafts had two ids, both are the one name
    pqc(1, "tls.group == X25519Kyber768Draft00 && crypto.kex == hybrid && tls.group.src == X25519Kyber768Draft00 && tls.group.src.cnt == 2");

# The ServerHello after a HelloRetryRequest and its ChangeCipherSpec has the group
    pqc(1, "host.http == hrr.example.com && tls.group == X25519MLKEM768 && crypto.kex == hybrid && crypto.kex.offer == classical");

# Resumed from a pre-shared key alone, there was no key exchange to classify
    pqc(1, "host.http == resume.example.com && tls.version == TLSv1.3 && tls.group != EXISTS! && crypto.kex != EXISTS! && crypto.kex.offer == hybrid");

################################################################################
# QUIC, the ServerHello is in the server's Initial packets: split across two that
# arrive out of order, after a Retry and a HelloRetryRequest, and in version 2
# behind a greased fixed bit, an ACK with ECN counts and a coalesced packet
    pqc(4, "protocols == quic && tls.version == TLSv1.3 && tls.cipher == TLS_AES_128_GCM_SHA256 && encrypted == quic");
    pqc(1, "protocols == quic && tls.group == X25519MLKEM768 && crypto.kex == hybrid && host.http == quic.example.com");
    pqc(1, "protocols == quic && tls.group == MLKEM768 && crypto.kex == pqc && host.http == retry.example.com");
    pqc(1, "protocols == quic && tls.group == MLKEM1024 && crypto.kex == pqc && host.http == quicv2.example.com");
    pqc(4, "protocols == quic && tls.group.src == X25519MLKEM768 && tls.ja3s == EXISTS!");

# A ServerHello that takes three Initial packets, selecting a group there is no name for
    pqc(1, "protocols == quic && host.http == large.example.com && tls.group == 0xfe99 && tls.version == TLSv1.3 && crypto.kex == unknown && crypto.kex.offer == unknown");

# One with more CRYPTO data than is kept for a side is given up on, the ClientHello still counts
    pqc(1, "protocols == quic && host.http == toolarge.example.com && encrypted == quic && tls.group != EXISTS! && tls.version != EXISTS! && crypto.kex != EXISTS! && crypto.kex.offer == hybrid");

################################################################################
# SSH, the first method on the client's list that the server also has
    pqc(1, "protocols == ssh && ssh.kex == mlkem768-sha256 && crypto.kex == pqc");
    pqc(1, "protocols == ssh && crypto.kex.offer == pqc && crypto.kex.offer == hybrid && crypto.kex.offer == classical");
    pqc(1, "protocols == ssh && ssh.kex == curve25519-sha256 && crypto.kex == classical && crypto.kex.offer == hybrid");

# The offer is saved without the server's KEXINIT, a gss mechanism's text isn't a method
    pqc(1, "protocols == ssh && ssh.kex != EXISTS! && crypto.kex != EXISTS! && crypto.kex.offer == classical && crypto.kex.offer != [hybrid, pqc, unknown]");

# A method there is no name for is unknown, never classical, and Dropbear's kexguess2 isn't a method
    pqc(1, "protocols == ssh && ssh.kex == \"private-kex\@example.com\" && crypto.kex == unknown && crypto.kex.offer == unknown && crypto.kex.offer == classical");
    pqc(1, "protocols == ssh && ssh.kex == curve25519-sha256 && crypto.kex == classical && crypto.kex.offer == classical && crypto.kex.offer != [hybrid, pqc, unknown]");

################################################################################
# IKEv2, ML-KEM as an additional key exchange (RFC 9370) is a hybrid, alone it is not
    pqc(1, "protocols == isakmp && isakmp.dh-group == ml-kem-768 && isakmp.dh-group == curve25519 && crypto.kex == hybrid");
    pqc(2, "protocols == isakmp && crypto.kex == hybrid && crypto.kex.offer == hybrid && crypto.kex.offer == classical && crypto.kex.offer != pqc");
    pqc(1, "protocols == isakmp && isakmp.dh-group == ml-kem-512 && crypto.kex == pqc && crypto.kex.offer == pqc && crypto.kex.offer != [classical, hybrid]");

# An additional key exchange that can be left out, and the responder does
    pqc(1, "protocols == isakmp && isakmp.dh-group == gost3410-2012-256 && isakmp.dh-group == ecp384 && isakmp.dh-group == ml-kem-768 && crypto.kex == classical && crypto.kex.offer == hybrid && crypto.kex.offer == classical");

# Post-quantum first with a classical additional key exchange is still a hybrid
    pqc(1, "protocols == isakmp && isakmp.dh-group == ml-kem-1024 && isakmp.dh-group == curve448 && crypto.kex == hybrid && crypto.kex.offer == hybrid && crypto.kex.offer != [classical, pqc]");

# A post-quantum preshared key (RFC 8784) makes a classical exchange a hybrid, and the session
# is tagged, when the responder answers with USE_PPK too. The initiator's alone is only an offer
    pqc(1, "protocols == isakmp && tags == isakmp:use-ppk && isakmp.dh-group == ecp384 && isakmp.dh-group.cnt == 1 && crypto.kex == hybrid && crypto.kex != classical");
    pqc(1, "protocols == isakmp && tags != isakmp:use-ppk && isakmp.dh-group == ecp384 && isakmp.dh-group.cnt == 1 && crypto.kex == classical && crypto.kex != hybrid && crypto.kex.offer == hybrid && crypto.kex.offer == classical");

# A private key exchange method
    pqc(1, "protocols == isakmp && isakmp.dh-group != EXISTS! && crypto.kex == unknown && crypto.kex.offer == unknown && crypto.kex != [classical, hybrid, pqc]");

################################################################################
# The session detail has both fields and the client's groups
    my $json = viewerGet("/api/sessions?date=-1&expression=" . uri_escape("$files&&host.http == pqc.example.com"));
    my $id = $json->{data}->[0]->{id};
    my $sd = decode_json($ArkimeTest::userAgent->get("http://$ArkimeTest::host:8123/api/session/test/$id/detail")->content);
    ok($sd->{html} =~ m{"Key Exchange"} && $sd->{html} =~ m{expr="crypto\.kex" value="pqc"}, "detail Key Exchange");
    my @offered = sort ($sd->{html} =~ m{expr="crypto\.kex\.offer" value="(\w+)"}g);
    ok($sd->{html} =~ m{"Key Exchange Offered"}, "detail Key Exchange Offered");
    is_deeply(\@offered, ["classical", "hybrid", "pqc"], "detail Key Exchange Offered values");
    ok($sd->{html} =~ m{"Client Groups"} && $sd->{html} =~ m{expr="tls\.group\.src" value="SecP384r1MLKEM1024"}, "detail Client Groups");

################################################################################
# The Post-Quantum dashboard ships, only uses fields that exist and every
# expression in it is one the viewer can run
    $json = viewerGet("/api/dashboards/system");
    my ($dash) = grep { $_->{id} eq "system-pqc" } @{$json->{data}};
    is($dash->{name}, "Post-Quantum", "Post-Quantum dashboard is listed");
    is($dash->{data}->{folder}, "Analysis", "in the Analysis folder");
    my $fields = viewerGet("/api/fields");
    my @missing = grep { !$fields->{$_} } map { ($_->{field} // (), $_->{splitField} // (), @{$_->{fields} // []}) } @{$dash->{data}->{widgets}};
    is_deeply(\@missing, [], "every widget field is defined");

    my %expressions = map { $_ => 1 } grep { defined $_ && $_ ne "" } ($dash->{data}->{expression}, map { $_->{expression} } @{$dash->{data}->{widgets}});
    cmp_ok(scalar keys %expressions, '>=', 5, "dashboard has its expressions");
    my @bad;
    foreach my $expression (sort keys %expressions) {
        $json = viewerGet("/api/sessions?date=-1&length=1&expression=" . uri_escape($expression));
        push(@bad, $expression) if (!exists $json->{recordsFiltered} || exists $json->{error});
    }
    is_deeply(\@bad, [], "every dashboard expression runs");

# The dashboard's own numbers for this pcap
    my %byTitle = map { $_->{title} => $_->{expression} } grep { defined $_->{title} } @{$dash->{data}->{widgets}};
    pqc(13, $byTitle{"Hybrid and PQC sessions"});
    pqc(6, $byTitle{"Classical sessions"});
    pqc(4, $byTitle{"Server chose classical"});
    pqc(3, $byTitle{"Client offered only classical"});

# Where NIST and the NSA stand on each: ML-KEM alone or in a hybrid (the IKE ones
# beside curve25519 and curve448 too), P-384 and IKE's ecp384 are acceptable.
# x25519, the Kyber draft, an RSA key transport, SSH's curve25519 and the IKE
# session that stayed classical with curve25519 on offer are not
    pqc(13, $byTitle{"NIST acceptable"});
    pqc(6, $byTitle{"Deprecated or disallowed"});
    pqc(0, $byTitle{"Mitigate immediately"});
    pqc(4, $byTitle{"Deprecated signature keys"});
    is($byTitle{"Servers on a deprecated or disallowed key exchange"}, $byTitle{"Deprecated or disallowed"}, "the servers table lists what the metric counts");
    is($byTitle{"Servers to mitigate immediately"}, $byTitle{"Mitigate immediately"}, "the mitigate table lists what the metric counts");

# None of that in this pcap. The synthetic one has an IKE group under 2048 bits and a DSS signature
    countTest(2, "date=-1&expression=" . uri_escape("file=*/pcap/arkime_synthetic.pcap && (" . $byTitle{"Mitigate immediately"} . ")"));
