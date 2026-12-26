use Test::More tests => 560;
use Cwd;
use URI::Escape;
use ArkimeTest;
use strict;

my $files = "file=*/pcap/ot_synthetic.pcap";

sub ot {
    my ($count, $expression) = @_;
    local $Test::Builder::Level = $Test::Builder::Level + 1;
    countTest($count, "date=-1&expression=" . uri_escape("$files&&$expression"));
}

################################################################################
# IEC 60870-5-104
    ot(6, "protocols == iec104");

# iec104.apdu
    ot(5, "iec104.apdu == I");
    ot(2, "iec104.apdu == S");
    ot(5, "iec104.apdu == U");
    ot(1, "iec104.apdu.cnt == 3");

# iec104.func, the U format functions
    ot(5, 'iec104.func == "STARTDT act"');
    ot(2, 'iec104.func == "STARTDT con"');
    ot(1, 'iec104.func == "TESTFR act"');
    ot(1, 'iec104.func == "TESTFR con"');
    ot(1, 'iec104.func == "STOPDT act"');
    ot(1, 'iec104.func == "STOPDT con"');
    ot(1, "iec104.func.cnt == 6");

# iec104.typeid
    ot(2, "iec104.typeid == 1");    # M_SP_NA_1
    ot(2, "iec104.typeid == 11");   # M_ME_NB_1
    ot(2, "iec104.typeid == 13");   # M_ME_NC_1
    ot(2, "iec104.typeid == 45");   # C_SC_NA_1
    ot(2, "iec104.typeid == 100");  # C_IC_NA_1
    ot(2, "iec104.typeid == 101");  # C_CI_NA_1
    ot(2, "iec104.typeid == 102");  # C_RD_NA_1
    ot(2, "iec104.typeid == 103");  # C_CS_NA_1
    ot(0, "iec104.typeid == 200");

# iec104.typeName
    ot(2, "iec104.typeName == M_SP_NA_1");
    ot(2, "iec104.typeName == M_ME_NC_1");
    ot(2, "iec104.typeName == C_IC_NA_1");
    ot(2, "iec104.typeName == C_SC_NA_1");
    ot(2, "iec104.typeName == C_RD_NA_1");
    ot(3, "iec104.typeName == [M_SP_NA_1, C_IC_NA_1]");

# iec104.cot
    ot(4, "iec104.cot == 3");       # spontaneous
    ot(2, "iec104.cot == 5");       # request
    ot(3, "iec104.cot == 6");       # activation
    ot(1, "iec104.cot == 7");       # activation confirmation
    ot(1, "iec104.cot == 20");      # interrogated by station
    ot(3, 'iec104.cotName == "activation"');
    ot(1, 'iec104.cotName == "interrogated by station"');
    ot(4, 'iec104.cotName == "spontaneous"');

# iec104.asduAddr, the common address of the ASDU
    ot(2, "iec104.asduAddr == 1");
    ot(1, "iec104.asduAddr == 2");
    ot(1, "iec104.asduAddr == 3");
    ot(1, "iec104.asduAddr == 7");
    ot(1, "iec104.asduAddr.cnt == 2");

# iec104.ioa, with SQ set only the first address is on the wire
    ot(3, "iec104.ioa == 0");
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
    ot(2, "iec104.typeid == 36");
    ot(1, "iec104.ioa == 7000");

################################################################################
# COTP / ISO-on-TCP without any S7comm payload
    ot(18, "protocols == cotp");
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

# cotp.pdutype. Every ISO-on-TCP session added to this pcap lands in these
# counts as well as its own protocol's, so the ten MMS, ICCP and COTP
# sessions below each add a CR, a CC, DT frames and a class.
    ot(14, "cotp.pdutype == CR");
    ot(13, "cotp.pdutype == CC");
    ot(17, "cotp.pdutype == DT");
    ot(1, "cotp.pdutype == DR");
    ot(1, "cotp.pdutype == DC");
    ot(1, "cotp.pdutype.cnt == 5");
    ot(12, "cotp.pdutype.cnt == 3");   # the no-TSAP session, the off-port one, and the ten MMS and COTP ones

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
    ot(12, "cotp.class == 0");
    ot(1, "cotp.class == 1");
    ot(1, "cotp.class == 2");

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
    ot(5, "protocols == modbus");
    ot(1, "protocols == dnp3");
    ot(1, "protocols == bacnet");
    ot(9, "protocols == enip");
    ot(5, "protocols == cip");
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
    ot(4, "enip.class == Identity");
    ot(2, 's7comm.funcName == "Read Var"');
    ot(2, "s7comm.rosctr == 1");
    ot(1, "s7comm.rosctr == 3");
    ot(2, "modbus.exccode == EXISTS!");
    ot(5, "modbus.funccode == EXISTS!");

# The OT dashboard's protocol list has to cover everything in this pcap except
# four sessions: DCE/RPC with a non PROFINET interface UUID, the two BSAP
# serial framed ones, and the PROFINET cyclic RT frames kept as unknown-ether.
    ot(59, "protocols == [modbus, dnp3, bacnet, enip, cip, s7comm, s7comm-plus, cotp, opcua, synchrophasor, c1222, omron-fins, ptp, iec104, profinet, profinet-cm, bsap, mms, iccp, hartip]");
    ot(4, "protocols != [modbus, dnp3, bacnet, enip, cip, s7comm, s7comm-plus, cotp, opcua, synchrophasor, c1222, omron-fins, ptp, iec104, profinet, profinet-cm, bsap, mms, iccp, hartip]");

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

################################################################################
# MMS and ICCP/TASE.2 over ISO-on-TCP. Each of these sessions also comes out as
# cotp, which s7comm.c claims for the layer below and this parser leaves to it.
    ot(9, "protocols == mms");
    ot(1, "protocols == iccp");
    ot(9, "protocols == cotp && protocols == mms");

# mms.pduType, from the association and from the data transfers
    ot(3, "mms.pduType == initiate-request");
    ot(3, "mms.pduType == initiate-response");
    ot(9, "mms.pduType == confirmed-request");
    ot(4, "mms.pduType == confirmed-response");
    ot(1, "mms.pduType == confirmed-error");
    ot(1, "mms.pduType == unconfirmed");

# mms.service. Only the services icsnpp-iccp's grammar names are named here,
# which between them cover every service in Malcolm's ICCP.pcap.
    ot(9, "mms.service == read");
    ot(1, "mms.service == getNameList");
    ot(1, "mms.service == informationReport");

# Object names. A domain specific ObjectName splits into the domain, which is
# the IEC 61850 logical device, and the item; a vmd specific one is item only.
    ot(1, "mms.domain == AA1D1Q01A1LD0");
    ot(1, 'mms.item == "MMXU1$MX$TotW$mag$f"');
    ot(1, 'mms.item == "LLN0$BR$brcbRCB01"');
    ot(2, "mms.invokeId == 1");

################################################################################
# ICCP/TASE.2. Naming a standardised TASE.2 object is the only thing that makes
# a session ICCP, since it shares port 102 and every layer below with IEC 61850
# MMS. The object is TASE2_Version with no dot: an MMS Identifier only holds
# A-Z a-z 0-9 $ and _, so the dotted spelling of the standard's own title can
# never travel as one, and matching it was why no session in Malcolm's
# ICCP.pcap came out as iccp.
    ot(1, "mms.item == TASE2_Version");
    ot(0, 'mms.item == "TASE.2_Version"');
    ot(1, "mms.item == Bilateral_Table_ID");
    ot(1, "mms.item == Transfer_Set_Name");
    ot(1, "mms.domain == ICCP_TS");
    ot(0, "protocols == iccp && mms.domain == AA1D1Q01A1LD0");

################################################################################
# A PDU too large for one COTP frame arrives over the DT fragments of its
# TSDU and is put back together. The domain and item below only exist inside
# the PDU that was split, so finding them is what says it was. Real ICCP needs
# this: 2309 of the 7745 COTP frames in Malcolm's ICCP.pcap carry no whole PDU.
    ot(1, "protocols == mms && port.src == 50035");
    ot(1, "mms.invokeId == 21");
    ot(1, "mms.domain == FRAGLD0");
    ot(1, 'mms.item == "FRAG$MX$Val"');

# The BER walk's edges. Five of the six data frames here are bad enough to be
# refused outright, but the sixth is a well formed confirmed-request nested
# deeper than the walk descends, so the session is MMS and keeps its PDU type,
# service and invoke id while collecting no object names at all.
    ot(1, "protocols == cotp && port.src == 50034");
    ot(1, "protocols == mms && port.src == 50034");
    ot(0, "mms.item == EXISTS! && port.src == 50034");
    ot(0, "mms.domain == EXISTS! && port.src == 50034");

################################################################################
# A TSDU past the 65535 bytes the join buffer holds is dropped whole. The two
# frames that end it are a well formed read of TAILLD0, but they are the tail
# of the TSDU that was given up on, not the start of a new one, so that name
# must not appear. The read of AFTERLD0 behind it is a new TSDU and must.
    ot(1, "tags == cotp:tsdu-too-long");
    ot(1, "tags == cotp:tsdu-too-long && port.src == 50036");
    ot(0, "mms.domain == TAILLD0");
    ot(0, 'mms.item == "TAIL$MX$Val"');
    ot(0, "mms.invokeId == 31");
    ot(1, "mms.domain == AFTERLD0");
    ot(1, "mms.invokeId == 32");

# A last DT frame with no payload still ends the TSDU and hands over the
# fragments in front of it, which is the only way invoke id 33 gets read
    ot(1, "mms.invokeId == 33");
    ot(1, "mms.pduType == confirmed-response && port.src == 50036");

# COTP classes 2 to 4 put the DST-REF in front of the octet with the end of
# TSDU bit, where classes 0 and 1 have that octet alone. Both a whole TSDU and
# a split one have to come through on a class 2 connection.
    ot(1, "protocols == mms && cotp.class == 2");
    ot(1, "mms.domain == CLASS2LD0");
    ot(1, "mms.domain == C2FRAGLD0");
    ot(1, "mms.invokeId == 34 && mms.invokeId == 35");

# MMS straight on COTP, with no session or presentation layer
    ot(1, "protocols == mms && port.src == 50038");
    ot(1, "mms.pduType == initiate-request && port.src == 50038");

# getNameList scoped to a domain names it as a context primitive, which only
# that service is read for
    ot(1, "mms.domain == SCOPELD0");
    ot(1, "mms.domain == SCOPELD0 && mms.service == getNameList");

# A confirmed-error carries its invoke id as [0] IMPLICIT, and an invoke id
# with the top bit set takes five octets
    ot(1, "mms.invokeId == 40");
    ot(1, "mms.invokeId == 41");
    ot(1, "mms.invokeId == 41 && mms.pduType == confirmed-error");
    ot(1, "mms.invokeId == 2147483649");
    ot(1, "mms.item == BigInvoke");

# With nothing below to vouch for it, a TSDU the PDU does not fill is not MMS,
# however good its first tag and length look
    ot(1, "protocols == cotp && port.src == 50039");
    ot(0, "protocols == mms && port.src == 50039");
    ot(0, "mms.item == NotWhole");
    ot(0, "mms.invokeId == 50");

# Port 102 is the ISO transport port, and X.400 and X.500 run over the same
# session and presentation layers. A ROSE invoke and result in the directory's
# presentation context carry the tags MMS uses for confirmed-response and
# confirmed-error, and must not be read as either. The read in the context the
# connect gave to MMS, in that same session, must be.
    ot(1, "protocols == mms && port.src == 50041");
    ot(1, "mms.invokeId == 51");
    ot(1, "mms.domain == PCTX5LD0");
    ot(0, "mms.invokeId == 77");
    ot(0, "mms.pduType == confirmed-response && port.src == 50041");
    ot(0, "mms.pduType == confirmed-error && port.src == 50041");
    ot(1, "mms.pduType.cnt == 1 && port.src == 50041");

# A single TPKT frame past 8192 bytes used to end parsing for the session.
# The 300 variable read is one frame of more than 9000 bytes, and both it and
# the small read behind it have to come through. A PDU keeps 16 names.
    ot(1, "protocols == mms && port.src == 50042");
    ot(1, "mms.domain == BIGLD0");
    ot(1, 'mms.item == "Big000$MX$Val"');
    ot(1, 'mms.item == "Big015$MX$Val"');
    ot(0, 'mms.item == "Big016$MX$Val"');
    ot(1, "mms.invokeId == 52 && mms.invokeId == 53");
    ot(1, "mms.domain == AFTERBIGLD0");

################################################################################
# HART-IP, the same framing over both carriers. The publish pair shares one
# datagram and two keep alives share one TCP segment, so these counts also say
# that both loops walked past the first message in their buffer.
    ot(3, "protocols == hartip");
    ot(1, "protocols == hartip && ip.protocol == tcp");
    ot(2, "protocols == hartip && ip.protocol == udp");
    ot(2, "hartip.version == 1");
    ot(1, "hartip.version == 2");   # the revision with security, version 1 used to be all that was taken
    ot(3, "hartip.messageType == 0");
    ot(1, "hartip.messageType == 15");
    ot(3, "hartip.messageTypeName == request");
    ot(3, "hartip.messageTypeName == response");
    ot(1, "hartip.messageTypeName == publish");
    ot(1, "hartip.messageTypeName == nak");
    ot(3, "hartip.messageIdName == session-initiate");
    ot(2, "hartip.messageIdName == keep-alive");
    ot(1, "hartip.messageIdName == token-passing-pdu");
    ot(1, "hartip.messageIdName == direct-pdu");
    ot(1, "hartip.messageIdName == read-audit-log");
    ot(2, "hartip.hostType == primary");
    ot(1, "hartip.hostType == secondary");
    ot(1, "hartip.errorCode == service-unavailable");
    ot(1, "hartip.status == 2");
    ot(1, "hartip.status == 8");
    ot(1, "hartip.status == 30");
    ot(1, "hartip.statusName == invalid-selection");
    ot(1, "hartip.statusName == set-to-nearest-possible-value");
    ot(1, "hartip.statusName == insecure-session-already-exists");
    ot(0, "hartip.statusName == success");

# Message ids 4 and 5 are in Malcolm's HARTIP.pcap and in icsnpp-hart-ip's
# grammar, so they have names here even though Wireshark's table stops at 3.
    ot(1, "hartip.messageId == 4");
    ot(1, "hartip.messageId == 5");

# Id 7 is in no table at all, so it records as a number with no name. Refusing
# an id used to unregister the parser and lose every later message: one
# connection of 2588 messages in HARTIP.pcap kept its fields in 1 of its 176
# session records. Finding the keep alives that follow id 7 in the same
# session is what says that is fixed.
    ot(1, "hartip.messageId == 7");
    ot(1, "hartip.messageId == 7 && hartip.messageIdName == keep-alive");
