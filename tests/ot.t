use Test::More tests => 358;
use Cwd;
use URI::Escape;
use ArkimeTest;
use strict;

my $files = "file=*/pcap/ot_synthetic.pcap";

sub ot {
    my ($count, $expression) = @_;
    countTest($count, "date=-1&expression=" . uri_escape("$files&&$expression"));
}

################################################################################
# IEC 60870-5-104
    ot(5, "protocols == iec104");

# iec104.apdu
    ot(4, "iec104.apdu == I");
    ot(2, "iec104.apdu == S");
    ot(4, "iec104.apdu == U");
    ot(1, "iec104.apdu.cnt == 3");

# iec104.func, the U format functions
    ot(4, 'iec104.func == "STARTDT act"');
    ot(1, 'iec104.func == "STARTDT con"');
    ot(1, 'iec104.func == "TESTFR act"');
    ot(1, 'iec104.func == "TESTFR con"');
    ot(1, 'iec104.func == "STOPDT act"');
    ot(1, 'iec104.func == "STOPDT con"');
    ot(1, "iec104.func.cnt == 6");

# iec104.typeid
    ot(1, "iec104.typeid == 1");    # M_SP_NA_1
    ot(1, "iec104.typeid == 11");   # M_ME_NB_1
    ot(1, "iec104.typeid == 13");   # M_ME_NC_1
    ot(1, "iec104.typeid == 45");   # C_SC_NA_1
    ot(1, "iec104.typeid == 100");  # C_IC_NA_1
    ot(1, "iec104.typeid == 101");  # C_CI_NA_1
    ot(1, "iec104.typeid == 102");  # C_RD_NA_1
    ot(1, "iec104.typeid == 103");  # C_CS_NA_1
    ot(0, "iec104.typeid == 200");

# iec104.typeName
    ot(1, "iec104.typeName == M_SP_NA_1");
    ot(1, "iec104.typeName == M_ME_NC_1");
    ot(1, "iec104.typeName == C_IC_NA_1");
    ot(1, "iec104.typeName == C_SC_NA_1");
    ot(1, "iec104.typeName == C_RD_NA_1");
    ot(2, "iec104.typeName == [M_SP_NA_1, C_IC_NA_1]");

# iec104.cot
    ot(3, "iec104.cot == 3");       # spontaneous
    ot(1, "iec104.cot == 5");       # request
    ot(2, "iec104.cot == 6");       # activation
    ot(1, "iec104.cot == 7");       # activation confirmation
    ot(1, "iec104.cot == 20");      # interrogated by station
    ot(2, 'iec104.cotName == "activation"');
    ot(1, 'iec104.cotName == "interrogated by station"');
    ot(3, 'iec104.cotName == "spontaneous"');

# iec104.asduAddr, the common address of the ASDU
    ot(1, "iec104.asduAddr == 1");
    ot(1, "iec104.asduAddr == 2");
    ot(1, "iec104.asduAddr == 3");
    ot(1, "iec104.asduAddr == 7");
    ot(1, "iec104.asduAddr.cnt == 2");

# iec104.ioa, with SQ set only the first address is on the wire
    ot(2, "iec104.ioa == 0");
    ot(1, "iec104.ioa == 100");
    ot(1, "iec104.ioa == 1001");
    ot(1, "iec104.ioa == 1002");
    ot(1, "iec104.ioa == 2001");
    ot(1, "iec104.ioa == 4000");
    ot(0, "iec104.ioa == 4001");
    ot(1, "iec104.ioa.cnt == 4");

# iec104 tags. An APDU whose length octet is over the 253 the protocol allows
# is only caught by the classifier on the first frame, so the parser checks it
# too and stops there.
    ot(1, "tags == iec104:negative-confirm");
    ot(1, "tags == iec104:test");
    ot(1, "tags == iec104:apdu-too-long");

# A mid stream session with no TCP handshake, which is what nearly all real
# IEC 104 captures look like
    ot(1, "iec104.asduAddr == 99");
    ot(1, "iec104.typeid == 36");
    ot(1, "iec104.ioa == 7000");

################################################################################
# COTP / ISO-on-TCP without any S7comm payload
    ot(8, "protocols == cotp");
# the two COTP sessions whose payload is not S7comm must not be claimed as it
    ot(0, "protocols == s7comm && port.src == 50010");
    ot(0, "protocols == s7comm && port.src == 50011");

# A well formed S7comm-plus PDU, once with the 4 byte trailer real traffic
# carries and once without, so both length relations are accepted. One opcode
# per protocol version proves each version's path lands on the right byte:
# only version 3 has an integrity part in front of the opcode, so a version 1
# or 2 frame read as if it did would take the opcode itself as a digest length
# and skip past the data. 0x31 Request, 0x32 Response, 0x33 Notification.
    ot(2, "protocols == s7comm-plus");
    ot(2, "s7comm.opcode == 49");
    ot(1, "s7comm.opcode == 50");
    ot(1, "s7comm.opcode == 51");

# ISO-on-TCP payloads that start with an S7 protocol id but whose header
# lengths don't add up, which is what MMS and ICCP/TASE.2 look like to a
# parser that only checks the first byte. COTP only, never S7comm.
    ot(1, "protocols == cotp && port.src == 50014");
    ot(0, "protocols == s7comm && port.src == 50014");
    ot(0, "protocols == s7comm-plus && port.src == 50014");
    ot(0, "s7comm.opcode == EXISTS! && port.src == 50014");
    ot(0, "s7comm.rosctr == EXISTS! && port.src == 50014");

# cotp.pdutype
    ot(4, "cotp.pdutype == CR");
    ot(3, "cotp.pdutype == CC");
    ot(7, "cotp.pdutype == DT");
    ot(1, "cotp.pdutype == DR");
    ot(1, "cotp.pdutype == DC");
    ot(1, "cotp.pdutype.cnt == 5");
    ot(2, "cotp.pdutype.cnt == 3");   # the no-TSAP session and the off-port one

# cotp TSAPs and class
    ot(1, "cotp.srcTsap == 0100");
    ot(1, "cotp.dstTsap == 0102");
    ot(0, "cotp.srcTsap == 0300");

# Real S7 connections often use ASCII TSAPs instead of rack/slot, stored as
# hex. 534e4f5043433030 is "SNOPCC00" and 53494d415449432d is "SIMATIC-".
    ot(1, "cotp.srcTsap == 534e4f5043433030");
    ot(1, "cotp.dstTsap == 53494d415449432d");
# A TSAP longer than the 8 bytes we record is truncated, "0123456789" becomes
# "01234567" and "ABCDEFGHIJ" becomes "ABCDEFGH"
    ot(1, "cotp.srcTsap == 3031323334353637");
    ot(1, "cotp.dstTsap == 4142434445464748");
    ot(1, "cotp.srcTsap.cnt == 2 && cotp.dstTsap.cnt == 2");
    ot(3, "cotp.class == 0");
    ot(1, "cotp.class == 1");

################################################################################
# PROFINET DCP, one session per frame direction
    ot(8, "protocols == profinet");

# profinet.frame
    ot(4, 'profinet.frame == "DCP Get/Set"');
    ot(1, 'profinet.frame == "DCP Identify Request"');
    ot(2, 'profinet.frame == "DCP Identify Response"');
    ot(1, 'profinet.frame == "DCP Hello"');

# profinet.service
    ot(1, 'profinet.service == "Identify Request"');
    ot(2, 'profinet.service == "Identify Response"');
    ot(1, 'profinet.service == "Set Request"');
    ot(1, 'profinet.service == "Set Response"');
    ot(1, 'profinet.service == "Get Request"');
    ot(1, 'profinet.service == "Get Response"');
    ot(1, 'profinet.service == "Hello Request"');

# profinet.option
    ot(8, "profinet.option == DeviceProperties");
    ot(2, "profinet.option == IP");
    ot(2, "profinet.option.cnt == 2");

# profinet device identity
    ot(1, "profinet.stationName == plc-1");
    ot(1, "profinet.stationName == plc-cell-1");
    ot(1, "profinet.stationName == plc-2");
    ot(1, "profinet.stationName == plc-get");
    ot(1, "profinet.stationName == evil-plc");
    ot(6, "profinet.stationName == EXISTS!");
    ot(1, 'profinet.vendorValue == "S7-300"');
    ot(1, "profinet.vendorId == 42");
    ot(1, "profinet.deviceId == 769");
    ot(1, "profinet.ip == 192.168.0.50");
    ot(1, "profinet.ip == 192.168.0.0/24");

# a Set request writes device configuration
    ot(1, "tags == profinet:dcp-set");

################################################################################
# PROFINET IO CM over DCE/RPC, the non PROFINET interface UUID must be skipped.
# One session uses a big endian NDR drep, which byte swaps both the interface
# UUID and the opnum, so matching only the little endian UUID would leave it
# unclassified.
    ot(3, "protocols == profinet-cm");
    ot(1, "profinet.cmInterface == Device");
    ot(1, "profinet.cmInterface == Controller");
    ot(1, "profinet.cmInterface == Supervisor");
    ot(2, "profinet.cmService == Connect");
    ot(1, "profinet.cmService == Write");
    ot(1, "profinet.cmService == Control");
    ot(1, "profinet.cmService == Release");
    ot(1, "profinet.cmService == Read");
    ot(1, "profinet.cmService.cnt == 4");

################################################################################
# BSAP over IP
    ot(1, "protocols == bsap");
    ot(1, "bsap.msgFunc == poll");
    ot(1, "bsap.msgFunc == request");
    ot(1, "bsap.msgFunc == request1");
    ot(1, "bsap.msgFunc == request2");
    ot(1, "bsap.msgFunc == response");
    ot(1, "bsap.msgFunc.cnt == 5");
    ot(1, "bsap.appFunc == rdb");
    ot(1, "bsap.appFunc == diagnostics");
    ot(1, "bsap.func == read-signal-by-address");
    ot(1, "bsap.func == read-signal-by-name");
    ot(1, "bsap.func == write-signal-by-name");
    ot(1, "bsap.func.cnt == 3");
    ot(1, "bsap.sequence == 257");
    ot(1, "bsap.sequence == 258");
    ot(1, "bsap.sequence == 259");
    ot(1, "bsap.sequence == 260");
    ot(1, "bsap.nodeStatus == 0");
    ot(1, "bsap.nodeStatus == 2");
    ot(1, "bsap.respStatus == 0");
    ot(1, "tags == bsap:write");

# signal names from the read/write by name requests
    ot(1, 'bsap.variable == @gv.tank1level');
    ot(1, 'bsap.variable == @gv.pump2run');
    ot(1, 'bsap.variable == @gv.setpoint');
    ot(1, "bsap.variable.cnt == 3");
    ot(0, 'bsap.variable == @gv.nosuchsignal');

# BSAP serial framing (DLE STX) is a different protocol, on udp/1235 and on
# the BSAP over IP port, and must never be claimed as BSAP over IP
    ot(0, "protocols == bsap && port.dst == 1235");
    ot(1, "port.dst == 1235");
    ot(1, "port.dst == 1234 && protocols != bsap");

################################################################################
# Sessions moved here out of arkime_synthetic, so every OT protocol Arkime
# parses lives in one pcap
    ot(4, "protocols == modbus");
    ot(1, "protocols == dnp3");
    ot(1, "protocols == bacnet");
    ot(6, "protocols == enip");
    ot(4, "protocols == cip");
    ot(1, "protocols == c1222");
    ot(2, "protocols == ptp");
    ot(1, "protocols == synchrophasor");
    ot(2, "protocols == s7comm");

# and they are really parsed, not just classified
    ot(1, "dnp3.funcName == Read");
    ot(1, "dnp3.funcName == Response");
    ot(1, "bacnet.object-name == AHU-1");
    ot(1, "bacnet.service == read-property");
    ot(1, 'c1222.calledApTitle == "2.16.0.2.0.1"');
    ot(1, 'c1222.securityMode == cleartext');
    ot(3, "enip.class == Identity");
    ot(2, 's7comm.funcName == "Read Var"');
    ot(2, "s7comm.rosctr == 1");
    ot(1, "s7comm.rosctr == 3");
    ot(2, "modbus.exccode == EXISTS!");
    ot(4, "modbus.funccode == EXISTS!");

# The OT dashboard's protocol list has to cover everything in this pcap except
# four sessions: DCE/RPC with a non PROFINET interface UUID, the two BSAP
# serial framed ones, and the PROFINET cyclic RT frames kept as unknown-ether.
    ot(41, "protocols == [modbus, dnp3, bacnet, enip, cip, s7comm, s7comm-plus, cotp, opcua, synchrophasor, c1222, omron-fins, ptp, iec104, profinet, profinet-cm, bsap]");
    ot(4, "protocols != [modbus, dnp3, bacnet, enip, cip, s7comm, s7comm-plus, cotp, opcua, synchrophasor, c1222, omron-fins, ptp, iec104, profinet, profinet-cm, bsap]");

################################################################################
# COTP away from port 102. The TSAPs and class live in the CR, which arrives
# before any S7comm payload could confirm the protocol, so the CR's TSAP
# parameters have to be enough on their own.
    ot(1, "protocols == cotp && port.dst == 10102");
    ot(1, "cotp.srcTsap == 0200");
    ot(1, "cotp.dstTsap == 0201");
    ot(0, "protocols == s7comm && port.dst == 10102");

################################################################################
# profinet.stationName is a lotermfield, so a name with capitals has to be
# stored lowercased for the lowercased query term to find it. The vendor value
# is a termfield and keeps its case.
    ot(1, "profinet.stationName == plc-line1");
    ot(1, 'profinet.vendorValue == "Siemens AG S7-1500"');

################################################################################
# Registering a callback for an ethertype takes the unknown ethertype handling
# out of the picture, so the cyclic RT and alarm frames this parser does not
# want are handed back to it and saveUnknownPackets still decides
    ot(1, "protocols == unknown-ether");
