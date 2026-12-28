# Test the nsmlog plugin writes Zeek-formatted logs, runs capture in --tests mode
# so no Elasticsearch is needed
use Test::More tests => 83;
use Cwd qw(getcwd);
use File::Path qw(make_path remove_tree);
use strict;

my $dir = "/tmp/arkime-nsmlog-" . int(rand() * 1000000);
make_path($dir);

sub runCapture {
    my ($pcap, @extra) = @_;
    system("../capture/capture --tests -c config.test.ini -n test -r pcap/$pcap -o plugins=nsmlog.so -o nsmLogDir=$dir @extra > /dev/null 2>&1");
}

sub readLog {
    my ($name) = @_;
    open(my $fh, "<", "$dir/$name") or return;
    my %log = (rows => []);
    while (my $line = <$fh>) {
        chomp $line;
        if ($line =~ /^#(\w+)[\t ]?(.*)$/) {
            $log{$1} = $2;
        } elsif ($line ne "") {
            push @{$log{rows}}, [split(/\t/, $line, -1)];
        }
    }
    close($fh);
    return \%log;
}

sub col {
    my ($log, $row, $name) = @_;
    my @fields = split(/\t/, $log->{fields});
    for (my $i = 0; $i < @fields; $i++) {
        return $row->[$i] if ($fields[$i] eq $name);
    }
    return undef;
}

# ---- ascii conn.log and dns.log ----
runCapture("dns-mx.pcap");
my $conn = readLog("conn.log");
ok($conn, "conn.log written");
is($conn->{separator}, '\x09', "conn.log separator header");
is($conn->{path}, "conn", "conn.log path header");
like($conn->{fields}, qr/^ts\tuid\tid\.orig_h\tid\.orig_p\tid\.resp_h\tid\.resp_p\tproto\tservice\tduration/, "conn.log zeek column order");
like($conn->{types}, qr/^time\tstring\taddr\tport\taddr\tport\tenum\tstring\tinterval/, "conn.log zeek column types");
ok(defined $conn->{close}, "conn.log #close written at exit");
is(scalar @{$conn->{rows}}, 1, "conn.log one row");
my $row = $conn->{rows}[0];
is(col($conn, $row, "id.orig_h"), "10.180.156.185", "conn orig_h");
is(col($conn, $row, "id.resp_p"), "53", "conn resp_p");
is(col($conn, $row, "proto"), "udp", "conn proto");
is(col($conn, $row, "service"), "dns", "conn service drops transports");
is(col($conn, $row, "conn_state"), "SF", "conn udp conn_state");
is(col($conn, $row, "orig_ip_bytes"), "52", "conn ip bytes strip ethernet header");
is(col($conn, $row, "local_orig"), "-", "conn unset column is -");
like(col($conn, $row, "uid"), qr/^C[0-9A-Za-z]{17}$/, "conn zeek style uid");

my $dns = readLog("dns.log");
ok($dns, "dns.log written");
is(scalar @{$dns->{rows}}, 1, "dns.log one row per query");
$row = $dns->{rows}[0];
is(col($dns, $row, "uid"), col($conn, $conn->{rows}[0], "uid"), "dns uid matches conn uid");
is(col($dns, $row, "query"), "mx.com", "dns query");
is(col($dns, $row, "qtype_name"), "MX", "dns qtype_name");
is(col($dns, $row, "rcode_name"), "NOERROR", "dns rcode_name");
is(col($dns, $row, "rtt"), "0.082653", "dns rtt from query/response times");
is(col($dns, $row, "answers"), "cluster5.us.messagelabs.com,cluster5a.us.messagelabs.com", "dns answers only answer section");
is(col($dns, $row, "TTLs"), "3600.000000,3600.000000", "dns TTLs as intervals");

# ---- TCP conn_state/history and http.log ----
remove_tree($dir); make_path($dir);
runCapture("http-simple-get.pcap");
$conn = readLog("conn.log");
is(col($conn, $conn->{rows}[0], "conn_state"), "SF", "tcp conn_state from flag counters");
is(col($conn, $conn->{rows}[0], "history"), "ShADadFf", "tcp history from flag counters");
my $http = readLog("http.log");
is(col($http, $http->{rows}[0], "uri"), "/", "http uri is the path");
is(col($http, $http->{rows}[0], "status_code"), "403", "http status_code");

# ---- http.log has a row for each request ----
sub httpRows {
    my ($log, @cols) = @_;
    return join("\n", sort map { my $r = $_; join(" ", map { col($log, $r, $_) } @cols) } @{$log->{rows}});
}
remove_tree($dir); make_path($dir);
runCapture("80211http.pcap");
$http = readLog("http.log");
is(httpRows($http, "trans_depth", "method", "uri", "status_code", "status_msg", "request_body_len", "response_body_len"),
"1 GET / 200 OK 0 708
2 GET /static/css/base.css 304 Not Modified 0 0
3 GET /static/css/index.css 304 Not Modified 0 0
4 GET /static/images/banner.jpg 304 Not Modified 0 0
5 GET /favicon.ico 200 OK 0 708
6 POST /post.php 405 Not Allowed 29 575
7 POST /post.php 405 Not Allowed 39 575", "http one row per request with its own response");
my %http = map { col($http, $_, "trans_depth") => $_ } @{$http->{rows}};
is(col($http, $http{1}, "ts"), "1523241953.976290", "http ts is the request's");
is(col($http, $http{7}, "ts"), "1523241984.044822", "http ts of a later request");
is(col($http, $http{5}, "origin"), "-", "http no origin");
is(col($http, $http{6}, "origin"), "http://qq.com", "http origin");
is(col($http, $http{4}, "referrer"), "http://qq.com/static/css/index.css", "http referrer");
is(col($http, $http{1}, "resp_mime_types"), "text/html", "http mime type of one response");

# The rows are the same however often the session is saved
my @httpCols = ("ts", "trans_depth", "method", "host", "uri", "referrer", "version", "user_agent", "origin", "request_body_len", "response_body_len", "status_code", "status_msg");
my $unsplit = httpRows($http, @httpCols);
remove_tree($dir); make_path($dir);
open(my $rules, ">", "$dir/rules.yml");
print $rules "version: 1\nrules:\n  - name: \"Split\"\n    when: \"sessionSetup\"\n    fields:\n      port.dst: 80\n    ops:\n      _maxPackets: 1\n";
close($rules);
runCapture("80211http.pcap", "-o rulesFiles=$dir/rules.yml");
cmp_ok(scalar @{readLog("conn.log")->{rows}}, ">", 10, "http session was saved many times");
is(httpRows(readLog("http.log"), @httpCols), $unsplit, "http same rows when saved many times");

remove_tree($dir); make_path($dir);
runCapture("http-100-continue.pcap");
is(httpRows(readLog("http.log"), "method", "info_code", "info_msg", "status_code", "status_msg"), "POST 100 Continue 404 Not Found", "http interim and final response in one row");

remove_tree($dir); make_path($dir);
runCapture("http-edge_synthetic.pcap");
$http = readLog("http.log");
is(join("\n", grep { /h2c|second|noauth/ } split(/\n/, httpRows($http, "trans_depth", "host", "uri", "version", "status_code"))),
"1 h2c.example /h2c 2 206
2 h2c.example /second 2 404
3 NoAuth.example /noauth 2 200", "http/2 requests, host as it was sent");
ok((grep { $_ eq "/q?a+b" } map { col($http, $_, "uri") } @{$http->{rows}}), "http uri has the query");

# The bodies of each request, the md5s are of the decompressed body and of one that trailers end
remove_tree($dir); make_path($dir);
runCapture("http-body_synthetic.pcap");
$http = readLog("http.log");
is(httpRows($http, "uri", "orig_filenames", "resp_filenames", "resp_mime_types"),
"/none - - -
/report - report.html text/html
/rpc - reply.txt -
/upload first.txt - -", "http file names and mime types");
my $files = readLog("files.log");
is(httpRows($files, "id.orig_p", "is_orig", "filename", "mime_type", "md5"),
"50200 F - - 1ce028fdb7d1f44a19dcd042afe937bd
50200 F report.html text/html 64ad2d0e6caec5fa0bd62dfdf833d5c2
50200 T first.txt - eab78178805c29a5a4d6e9745ba392fa
50201 F reply.txt - 92f5183a2550773290af3a61deae4c98
50201 T - - 4a6d3eb493d5f30318ce834f121a9ad2", "files row for each http body");
is(join(",", sort grep { $_ ne "-" } map { my $r = $_; map { col($http, $r, $_) } ("orig_fuids", "resp_fuids") } @{$http->{rows}}),
   join(",", sort(colValues($files, "fuid"))), "http fuids are the ones in files.log");
my @bodyCols = ("uri", "orig_fuids", "orig_filenames", "resp_fuids", "resp_filenames", "resp_mime_types");
$unsplit = httpRows($http, @bodyCols);
remove_tree($dir); make_path($dir);
open($rules, ">", "$dir/rules.yml");
print $rules "version: 1\nrules:\n  - name: \"Split\"\n    when: \"sessionSetup\"\n    fields:\n      port.dst: 80\n    ops:\n      _maxPackets: 1\n";
close($rules);
runCapture("http-body_synthetic.pcap", "-o rulesFiles=$dir/rules.yml");
cmp_ok(scalar @{readLog("conn.log")->{rows}}, ">", 10, "http bodies saved many times");
is(httpRows(readLog("http.log"), @bodyCols), $unsplit, "http file names and types known in an earlier save");
runCapture("http-body_synthetic.pcap", "-o nsmLogs=files");
is(scalar @{readLog("files.log")->{rows}}, 5, "files.log without http.log");

# ---- json output and a custom log section ----
remove_tree($dir); make_path($dir);
open(my $cfg, ">", "$dir/config.ini");
open(my $base, "<", "config.test.ini");
print $cfg $_ while (<$base>);
close($base);
print $cfg "\n[nsmlog-conn]\nexclude=local_orig,local_resp,tunnel_parents\nnode=\@node\n\n[nsmlog-mylog]\nprotocols=dns\niterate=dns\nts=\@ts\nquery=\@dns.query\nproto=\@proto\n";
close($cfg);
system("../capture/capture --tests -c $dir/config.ini -n test -r pcap/dns-mx.pcap -o plugins=nsmlog.so -o nsmLogDir=$dir -o nsmLogFormat=json -o 'nsmLogs=*;mylog' > /dev/null 2>&1");
open(my $jfh, "<", "$dir/conn.log");
my $jline = <$jfh>;
close($jfh);
like($jline, qr/^\{"ts":1386104996\.973318,"uid":"C[0-9A-Za-z]{17}","id\.orig_h":"10\.180\.156\.185",.*"node":"test"\}$/, "json conn row with added node column and excluded columns");
open($jfh, "<", "$dir/mylog.log");
$jline = <$jfh>;
close($jfh);
is($jline, qq({"ts":1386104996.973318,"query":"mx.com","proto":"udp"}\n), "custom log section with dns iteration");

# ---- values spelled the way Zeek does ----
sub colValues {
    my ($log, $name) = @_;
    return map { col($log, $_, $name) } @{$log->{rows}};
}

remove_tree($dir); make_path($dir);
runCapture("arkime_detections_synthetic.pcap");
$conn = readLog("conn.log");
my %services = map { (col($conn, $_, "id.orig_h") . ":" . col($conn, $_, "id.resp_p") => col($conn, $_, "service")) } @{$conn->{rows}};
is_deeply([@services{qw(198.51.100.7:445 198.51.100.8:3389 198.51.100.9:443)}], ["smb", "rdp", "-"], "conn service only has protocols the server answered in, not a probe it reset");

remove_tree($dir); make_path($dir);
open($cfg, ">", "$dir/config.ini");
open($base, "<", "config.test.ini");
print $cfg $_ while (<$base>);
close($base);
print $cfg "\n[nsmlog-conn]\nservice=\@service.all\n";
close($cfg);
system("../capture/capture --tests -c $dir/config.ini -n test -r pcap/arkime_detections_synthetic.pcap -o plugins=nsmlog.so -o nsmLogDir=$dir > /dev/null 2>&1");
$conn = readLog("conn.log");
%services = map { (col($conn, $_, "id.orig_h") . ":" . col($conn, $_, "id.orig_p") => col($conn, $_, "service")) } @{$conn->{rows}};
is_deeply([map { join(",", sort split(/,/, $_)) } @services{qw(198.51.100.7:40001 198.51.100.9:40003 198.51.100.9:40004 10.20.0.21:40018)}], ["smb", "smb", "rdp", "dce_rpc,smb,svcctl"], "\@service.all has every protocol with Zeek names, answered or not");

remove_tree($dir); make_path($dir);
runCapture("SNMPv2c_get_requests.pcap");
is((colValues(readLog("snmp.log"), "version"))[0], "2c", "snmp version 2c");

remove_tree($dir); make_path($dir);
runCapture("modbus.pcap");
my $modbus = readLog("modbus.log");
ok((grep { /(^|,)READ_HOLDING_REGISTERS(,|$)/ } colValues($modbus, "func")), "modbus func names");
ok((grep { /(^|,)ILLEGAL_DATA_ADDRESS(,|$)/ } colValues($modbus, "exception")), "modbus exception names");
ok((grep { /(^|,)unknown-0,.*,unknown-100(,|$)/ } colValues($modbus, "func")), "modbus func codes without a Zeek name are unknown-N");
ok((grep { /(^|,)GATEWAY_TARGET_DEVICE_FAILED_TO_RESPOND(,|$)/ } colValues($modbus, "exception")), "modbus last named exception code");

remove_tree($dir); make_path($dir);
runCapture("ldap-simpleauth.pcap");
my @opcodes = split(/,/, (colValues(readLog("ldap.log"), "opcode"))[0]);
is(join(",", sort @opcodes), "bind simple,search", "ldap opcodes folded and bind named by auth type");

remove_tree($dir); make_path($dir);
runCapture("ldap-and-search.pcap");
@opcodes = split(/,/, (colValues(readLog("ldap.log"), "opcode"))[0]);
is(join(",", sort @opcodes), "bind simple,search,unbind", "ldap anonymous bind (authtype none) is bind simple, unbind kept like zeek");

remove_tree($dir); make_path($dir);
runCapture("ldap-ssl.pcap");
is((colValues(readLog("ldap.log"), "opcode"))[0], "extended", "ldap session without a bind gets no bind opcode");

remove_tree($dir); make_path($dir);
runCapture("snmpv3_synthetic.pcap");
my %versions = map { $_ => 1 } colValues(readLog("snmp.log"), "version");
is(join(",", sort keys %versions), "1,2c,3", "snmp versions 1, 2c and 3");

remove_tree($dir); make_path($dir);
runCapture("ssh2.pcap");
is((colValues(readLog("ssh.log"), "host_key_fingerprint"))[0], "SHA256:kIcbzNsMLKUL/mqujE0lkCrMGlH8i4+ClwuEnRyq91g", "ssh fingerprint in ssh-keygen format");

remove_tree($dir); make_path($dir);
runCapture("openssl-tls1_2.pcap");
my $x509 = readLog("x509.log");
ok((grep { $_ eq "CN=*.google.com,O=Google Inc,L=Mountain View,ST=California,C=US" } colValues($x509, "certificate.subject")), "x509 subject is the full RFC 2253 name");
ok((grep { $_ eq "OU=Equifax Secure Certificate Authority,O=Equifax,C=US" } colValues($x509, "certificate.issuer")), "x509 issuer is the full RFC 2253 name");
is(join(",", colValues($x509, "client_cert")), "F,F,F", "x509 server certs aren't client certs");
is((colValues(readLog("ssl.log"), "client_cert_chain_fps"))[0], "(empty)", "ssl client chain is empty when the client sent none");

remove_tree($dir); make_path($dir);
runCapture("ssl-selfsign.pcap");
my $ssl = readLog("ssl.log");
my ($serverFp, $clientFp) = ("a8364f9035b2931c1b14697b7ede7f897e6dcd06553716bebd8b9953e937cb4a", "28ab6f96a4eb1bba1c72fb980c07fc83d5816a6629ee1ebd9613b9e62d4a6805");
is((colValues($ssl, "cert_chain_fps"))[0], $serverFp, "ssl server chain only has the server's");
is((colValues($ssl, "client_cert_chain_fps"))[0], $clientFp, "ssl client chain has the client's");
$x509 = readLog("x509.log");
is(join(",", colValues($x509, "fingerprint")), "$serverFp,$clientFp", "x509 has a row for each side's cert");
is(join(",", colValues($x509, "client_cert")), "F,T", "x509 client_cert is the client's");
is((colValues($x509, "certificate.subject"))[1], "C=CH,O=LO,CN=MO", "x509 client subject is the full RFC 2253 name");

remove_tree($dir); make_path($dir);
runCapture("client-cert_synthetic.pcap");
is(scalar(grep { $_ eq "T" } colValues(readLog("x509.log"), "client_cert")), 12, "x509 has the client certs of tls, dtls and tds sessions");

# columns from what the parsers learn about logins, tickets and files
remove_tree($dir); make_path($dir);
runCapture("arkime_synthetic.pcap", "-o httpDecompressBodies=false");
sub byOrig {
    my ($log, $col) = @_;
    my %h = map { col($log, $_, "id.orig_h") => col($log, $_, $col) } @{$log->{rows}};
    return \%h;
}
my $krb = byOrig(readLog("kerberos.log"), "success");
is($krb->{"10.9.214.1"}, "T", "kerberos success with a ticket");
is($krb->{"10.20.15.100"}, "F", "kerberos success with an error");
is($krb->{"10.9.192.2"}, "-", "kerberos success unset when only told to preauth");
is(byOrig(readLog("smb_files.log"), "action")->{"10.9.221.1"}, "SMB::FILE_DELETE,SMB::FILE_RENAME", "smb_files action");
is(byOrig(readLog("files.log"), "filename")->{"10.9.224.1"}, "h2.html", "files http filename");
is(byOrig(readLog("files.log"), "filename")->{"10.9.223.1"}, "-", "files filename unset with several files");
is(join(",", sort grep { $_ ne "-" } colValues(readLog("ssh.log"), "auth_success")), "F,T", "ssh auth_success");
ok((grep { $_ ne "-" } colValues(readLog("dce_rpc.log"), "operation")), "dce_rpc operation");

remove_tree($dir); make_path($dir);
runCapture("ldap-and-search.pcap");
like((colValues(readLog("ldap.log"), "argument"))[0], qr/^\(.*\)$/, "ldap argument has the filter");

# scrubspi shortening a value nsmlog writes, nsmlog writes the string's length
remove_tree($dir); make_path($dir);
open($cfg, ">", "$dir/config.ini");
open($base, "<", "config.test.ini");
while (my $line = <$base>) {
    $line = "host.http=/x+[.]xxx/h/\n" if ($line =~ /^http\.uri=\/sheepskin/);
    print $cfg $line;
}
close($base);
close($cfg);
system("../capture/capture --tests -c $dir/config.ini -n test -r pcap/http-simple-get.pcap -o 'plugins=scrubspi.so;nsmlog.so' -o nsmLogDir=$dir > /dev/null 2>&1");
is((colValues(readLog("http.log"), "host"))[0], "h.com", "scrubspi shortened host written at its new length");

# What scrubspi changed can't come back from the http events, the other requests keep theirs
remove_tree($dir); make_path($dir);
open($cfg, ">", "$dir/config.ini");
open($base, "<", "config.test.ini");
while (my $line = <$base>) {
    $line = "host.http=/qq/h/\nhttp.uri,http.uri.path=/banner/X/\nhttp.request.referer=/index/X/\n" if ($line =~ /^http\.uri=\/sheepskin/);
    print $cfg $line;
}
print $cfg "\n[nsmlog-uris]\nprotocols=http\niterate=http\nuri=\@http.uri\n";
close($base);
close($cfg);
system("../capture/capture --tests -c $dir/config.ini -n test -r pcap/80211http.pcap -o 'plugins=scrubspi.so;nsmlog.so' -o nsmLogDir=$dir -o 'nsmLogs=http;uris' > /dev/null 2>&1");
$http = readLog("http.log");
is(join(",", map { col($http, $_, "host") } @{$http->{rows}}), join(",", ("h.com") x 7), "scrubspi host of every request");
is(join(",", map { col($http, $_, "uri") } @{$http->{rows}}), "/,/static/css/base.css,/static/css/index.css,-,/favicon.ico,/post.php,/post.php", "scrubspi uri of only one request");
is(join(",", colValues(readLog("uris.log"), "uri")), "/,/static/css/base.css,/static/css/index.css,-,/favicon.ico,/post.php,/post.php", "custom log with http iteration");

remove_tree($dir);
