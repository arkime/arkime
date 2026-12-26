#!/usr/bin/perl
# Fills an Arkime sessions database with made up sessions, for trying the
# viewer against more data than the test pcap has.
#
#   db/db.pl --prefix fake http://localhost:9200 init      (once, creates the templates; --prefix has to come first)
#   tests/fakedatas.pl --elasticsearch http://localhost:9200 --prefix fake --sessions 1000000 --days 30 --workers 8
#
# The sessions have no pcap. They are spread over --days with a day/night and
# weekday/weekend rhythm, a mix of protocols, a few busy hosts and a long tail
# of quiet ones, so aggregations and searches behave like they do on real data.
# Only core perl plus JSON is needed, so it also runs on the database host.

use strict;
use warnings;
use JSON;
use HTTP::Tiny;
use MIME::Base64 qw(encode_base64);
use POSIX qw(floor strftime);
use Time::HiRes qw(time);

my $ELASTICSEARCH = $ENV{ELASTICSEARCH} || "http://127.0.0.1:9200";
my $PREFIX = "tests";
my $SESSIONS = 100;
my $DAYS = 1;
my $END = int(time());
my $ROTATE = "daily";
my $PROTOCOLS = "dns=24,udp=18,tcp=10,icmp=10,tls=13,quic=8,mdns=7,http=5,arp=2,ssh=1,ntp=1,smtp=1";
my $NODES = 1;
my $CLIENTS = 2000;
my $SERVERS = 200000;
my $HOSTS = 50000;
my $IPV6 = 15;
my $FILES = 0;
my $WORKERS = 1;
my $BULK = 2000;
my $SEED = 0;
my $REFRESH = 1;
my $FORCE = 0;
my $DEBUG = 0;
my $STICKYSRC;
my $STICKYDST;
my $STICKYUSER;
my $STICKYPATH;
my $STICKYLAST;
my $TAG = "fakeit";

my @USERS = qw( andy elyse katie corey matt mark kyle gretchen aileen brandon abdullah paul sadiah sean art);

my @USERAGENTS = ("Chrome/72.0.3626.109 Intel Mac OS X 10_14_3",
"Mozilla/4.0 (compatible; MSIE 6.0; Windows NT 5.1; SV1; .NET CLR 1.1.4322)",
"Mozilla/4.0 (compatible;+MSIE+8.0;+Windows+NT+5.1)",
"Mozilla/5.0 (Linux; Android 6.0.1; Nexus 5 Build/M4B30Z) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/44.0.2403.133 Mobile Safari/537.36",
"Mozilla/5.0 (Macintosh; Intel Mac OS X 10_8_5) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/31.0.1650.63 Safari/537.36",
"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/42.0.2311.135 Safari/537.36 Edge/12.10240",
"Mozilla/5.0 (Windows NT 5.1; rv:25.0) Gecko/20100101 Firefox/25.0",
"Mozilla/5.0 (Windows NT 5.1; rv:32.0) Gecko/20100101 Firefox/32.0",
"Mozilla/5.0 (Windows NT 5.2) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/33.0.1750.154 Safari/537.36",
"Mozilla/5.0 (Windows NT 6.1) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/36.0.1985.125 Safari/537.36",
"Mozilla/5.0 (Windows NT 6.1; WOW64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/35.0.1916.153 Safari/537.36",
"Mozilla/5.0 (Windows NT 6.1; WOW64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/44.0.2403.125 Safari/537.36",
"Mozilla/5.0 (Windows NT 6.1; WOW64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/51.0.2704.103 Safari/537.36",
"Mozilla/5.0 (Windows NT 6.1; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/55.0.2883.87 Safari/537.36",
"Mozilla/5.0 (Windows NT 6.3; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/63.0.3239.108 Safari/537.36",
"Mozilla/5.0 (Windows; U; Windows NT 6.1; en-US; rv:1.9.2.3) Gecko/20100401 Firefox/3.6.3",
"Mozilla/5.0 (compatible; MSIE 10.0; Windows NT 6.2)",
"Mutt/1.5.20 (2009-12-10)",
"Nokia-eheprb/1",
"Wget/1.15 (linux-gnu)",
"canary Chrome/44.0.2375.0",
"canary Chrome/53.0.2782.0 Windows NT 6.1; Win64; x64",
"curl/7.19.7 (x86_64-redhat-linux-gnu) libcurl/7.19.7 NSS/3.21 Basic ECC zlib/1.2.3 libidn/1.18 libssh2/1.4.2",
"curl/7.24.0 (x86_64-apple-darwin12.0) libcurl/7.24.0 OpenSSL/0.9.8y zlib/1.2.5",
"curl/7.64.1");

my @WORDS = qw(
a abandon ability able about above abroad absence absolute absolutely absorb abuse academic accept access
accident accompany accomplish according account accurate accuse achieve achievement acid acknowledge acquire across act
action active activist activity actor actress actual actually ad adapt add addition additional address adequate adjust
adjustment administration administrator admire admission admit adolescent adopt adult advance advanced advantage
adventure advertising advice advise adviser advocate affair affect afford afraid african african-american after
afternoon again against age agency agenda agent aggressive ago agree agreement agricultural ah ahead aid aide aim air
aircraft airline airport album alcohol alive all alliance allow ally almost alone along already also alter alternative
although always am amazing american among amount analysis analyst analyze ancient and anger angle angry animal
anniversary announce annual another answer anticipate anxiety any anybody anymore anyone anything anyway anywhere apart
apartment apparent apparently appeal appear appearance apple application apply appoint appointment appreciate approach
appropriate approval approve approximately arab architect area argue argument arise arm armed army around arrange
arrangement arrest arrival arrive art article artist artistic as asian aside ask asleep aspect assault assert assess
assessment asset assign assignment assist assistance assistant associate association assume assumption assure at
athlete athletic atmosphere attach attack attempt attend attention attitude attorney attract attractive attribute
audience author authority auto available average avoid award aware awareness away awful baby back background bad badly
bag bake balance ball ban band bank bar barely barrel barrier base baseball basic basically basis basket basketball
bathroom battery battle be beach bean bear beat beautiful beauty because become bed bedroom beer before begin beginning
behavior behind being belief believe bell belong below belt bench bend beneath benefit beside besides best bet better
between beyond big bike bill billion bind biological bird birth birthday bit bite black blade blame blanket blind
block blood blow blue board boat body bomb bombing bond bone book boom boot border born borrow boss both bother bottle
bottom boundary bowl box boy boyfriend brain branch brand bread break breakfast breast breath breathe brick bridge
brief briefly bright brilliant bring british broad broken brother brown brush buck budget build building bullet bunch
burden burn bury bus business busy but butter button buy buyer by cabin cabinet cable cake calculate call camera camp
campaign campus can canadian cancer candidate cap capability capable capacity capital captain capture car carbon card
care career careful carefully carrier carry case cash cast cat catch category catholic cause ceiling celebrate
celebration celebrity cell center central century ceo ceremony certain certainly chain chair chairman challenge chamber
champion championship chance change changing channel chapter character characteristic characterize charge charity chart
chase cheap check cheek cheese chef chemical chest chicken chief child childhood chinese chip chocolate choice
cholesterol choose christmas church cigarette circle circumstance cite citizen city civil civilian claim
class classic classroom clean clear clearly client climate climb clinic clinical clock close closely closer clothes
clothing cloud club clue cluster coach coal coalition coast coat code coffee cognitive cold collapse colleague collect
collection collective college colonial color column combination combine come comedy comfort comfortable command
commander comment commercial commission commit commitment committee common communicate communication community company
compare comparison compete competition competitive competitor complain complaint complete completely complex
complicated component compose composition comprehensive computer concentrate concentration concept concern concerned
concert conclude conclusion concrete condition conduct conference confidence confident confirm conflict confront
confusion congress congressional connect connection consciousness consensus consequence conservative consider
considerable consideration consist consistent constant constantly constitute constitutional construct construction
consultant consume consumer consumption contact contain container contemporary content contest context continue
continued contract contrast contribute contribution control controversial controversy convention conventional
conversation convert conviction convince cook cookie cooking cool cooperation cop cope copy core corn corner corporate
corporation correct correspondent cost cotton couch could council counselor count counter country county couple courage
course court cousin cover coverage cow crack craft crash crazy cream create creation creative creature credit crew
crime criminal crisis criteria critic critical criticism criticize crop cross crowd crucial cry cultural culture cup
curious current currently curriculum custom customer cut cycle dad daily damage dance danger dangerous dare dark
darkness data date daughter day dead deal dealer dear death debate debt decade decide decision deck declare decline
decrease deep deeply deer defeat defend defendant defense defensive deficit define definitely definition degree delay
deliver delivery demand democracy democrat democratic demonstrate demonstration deny department depend dependent
depending depict depression depth deputy derive describe description desert deserve design designer desire desk
desperate despite destroy destruction detail detailed detect determine develop developing development device devote
dialogue die diet differ difference different differently difficult difficulty dig digital dimension dining dinner
direct direction directly director dirt dirty disability disagree disappear disaster discipline discourse discover
discovery discrimination discuss discussion disease dish dismiss disorder display dispute distance distant distinct
distinction distinguish distribute distribution district diverse diversity divide division divorce dna do doctor
document dog domestic dominant dominate door double doubt down downtown dozen draft drag drama dramatic dramatically
draw drawing dream dress drink drive driver drop drug dry due during dust duty each eager ear early earn earnings earth
ease easily east eastern easy eat economic economics economist economy edge edition editor educate education
educational educator effect effective effectively efficiency efficient effort egg eight either elderly elect election
electric electricity electronic element elementary eliminate elite else elsewhere e-mail embrace emerge emergency
emission emotion emotional emphasis emphasize employ employee employer employment empty enable encounter encourage end
enemy energy enforcement engage engine engineer engineering english enhance enjoy enormous enough ensure enter
enterprise entertainment entire entirely entrance entry environment environmental episode equal equally equipment era
error escape especially essay essential essentially establish establishment estate estimate etc ethics ethnic european
evaluate evaluation even evening event eventually ever every everybody everyday everyone everything everywhere evidence
evolution evolve exact exactly examination examine example exceed excellent except exception exchange exciting
executive exercise exhibit exhibition exist existence existing expand expansion expect expectation expense expensive
experience experiment expert explain explanation explode explore explosion expose exposure express expression extend
extension extensive extent external extra extraordinary extreme extremely eye fabric face facility fact factor factory
faculty fade fail failure fair fairly faith fall false familiar family famous fan fantasy far farm farmer fashion fast
fat fate father fault favor favorite fear feature federal fee feed feel feeling fellow female fence few fewer fiber
fiction field fifteen fifth fifty fight fighter fighting figure file fill film final finally finance financial find
finding fine finger finish fire firm first fish fishing fit fitness five fix flag flame flat flavor flee flesh flight
float floor flow flower fly focus folk follow following food foot football for force foreign forest forever forget form
formal formation former formula forth fortune forward found foundation founder four fourth frame framework free freedom
freeze french frequency frequent frequently fresh friend friendly friendship from front fruit frustration fuel full
fully fun function fund fundamental funding funeral funny furniture furthermore future gain galaxy gallery game gang
gap garage garden garlic gas gate gather gay gaze gear gender gene general generally generate generation genetic
gentleman gently german gesture get ghost giant gift gifted girl girlfriend give given glad glance glass global glove
go goal god gold golden golf good government governor grab grade gradually graduate grain grand grandfather grandmother
grant grass grave gray great greatest green grocery ground group grow growing growth guarantee guard guess guest guide
guideline guilty gun guy habit habitat hair half hall hand handful handle hang happen happy hard hardly hat hate have
he head headline headquarters health healthy hear hearing heart heat heaven heavily heavy heel height helicopter hell
hello help helpful her here heritage hero herself hey hi hide high highlight highly highway hill him himself hip hire
his historian historic historical history hit hold hole holiday holy home homeless honest honey honor hope horizon
horror horse hospital host hot hotel hour house household housing how however huge human humor hundred hungry hunter
hunting hurt husband hypothesis i ice idea ideal identification identify identity ie if ignore ill illegal illness
illustrate image imagination imagine immediate immediately immigrant immigration impact implement implication imply
importance important impose impossible impress impression impressive improve improvement in incentive incident include
including income incorporate increase increased increasing increasingly incredible indeed independence independent
index indian indicate indication individual industrial industry infant infection inflation influence inform information
ingredient initial initially initiative injury inner innocent inquiry inside insight insist inspire install instance
instead institution institutional instruction instructor instrument insurance intellectual intelligence intend intense
intensity intention interaction interest interested interesting internal international internet interpret
interpretation intervention interview into introduce introduction invasion invest investigate investigation
investigator investment investor invite involve involved involvement iraqi irish iron islamic island israeli issue it
italian item its itself jacket jail japanese jet jewish job join joint joke journal journalist journey joy judge
judgment juice jump junior jury just justice justify keep key kick kid kill killer killing kind king kiss kitchen knee
knife knock know knowledge lab label labor laboratory lack lady lake land landscape language lap large largely last
late later latin latter laugh launch law lawn lawsuit lawyer lay layer lead leader leadership leading leaf league lean
learn learning least leather leave left leg legacy legal legend legislation legitimate lemon length less lesson let
letter level liberal library license lie life lifestyle lifetime lift light like likely limit limitation limited line
link lip list listen literally literary literature little live living load loan local locate location lock long
long-term look loose lose loss lost lot lots loud love lovely lover low lower luck lucky lunch lung machine mad
magazine mail main mainly maintain maintenance major majority make maker makeup male mall man manage management manager
manner manufacturer manufacturing many map margin mark market marketing marriage married marry mask mass massive master
match material math matter may maybe mayor me meal mean meaning meanwhile measure measurement meat mechanism media
medical medication medicine medium meet meeting member membership memory mental mention menu mere merely mess message
metal meter method mexican middle might military milk million mind mine minister minor minority minute miracle mirror
miss missile mission mistake mix mixture mm-hmm mode model moderate modern modest mom moment money monitor month mood
moon moral more moreover morning mortgage most mostly mother motion motivation motor mount mountain mouse mouth move
movement movie mr mrs ms much multiple murder muscle museum music musical musician muslim must mutual my myself mystery
myth naked name narrative narrow nation national native natural naturally nature near nearby nearly necessarily
necessary neck need negative negotiate negotiation neighbor neighborhood neither nerve nervous net network never
nevertheless new newly news newspaper next nice night nine no nobody nod noise nomination none nonetheless nor normal
normally north northern nose not note nothing notice notion novel now nowhere n't nuclear number numerous nurse nut
object objective obligation observation observe observer obtain obvious obviously occasion occasionally occupation
occupy occur ocean odd odds of off offense offensive offer office officer official often oh oil ok okay old olympic on
once one ongoing onion online only onto open opening operate operating operation operator opinion opponent opportunity
oppose opposite opposition option or orange order ordinary organic organization organize orientation origin original
originally other others otherwise ought our ourselves out outcome outside oven over overall overcome overlook owe own
owner pace pack package page pain painful paint painter painting pair pale palestinian palm pan panel pant paper parent
park parking part participant participate participation particular particularly partly partner partnership party pass
passage passenger passion past patch path patient pattern pause pay payment pc peace peak peer penalty people pepper
per perceive percentage perception perfect perfectly perform performance perhaps period permanent permission permit
person personal personality personally personnel perspective persuade pet phase phenomenon philosophy phone photo
photograph photographer phrase physical physically physician piano pick picture pie piece pile pilot pine pink pipe
pitch place plan plane planet planning plant plastic plate platform play player please pleasure plenty plot plus pm
pocket poem poet poetry point pole police policy political politically politician politics poll pollution pool poor pop
popular population porch port portion portrait portray pose position positive possess possibility possible possibly
post pot potato potential potentially pound pour poverty powder power powerful practical practice pray prayer precisely
predict prefer preference pregnancy pregnant preparation prepare prescription presence present presentation preserve
president presidential press pressure pretend pretty prevent previous previously price pride priest primarily primary
prime principal principle print prior priority prison prisoner privacy private probably problem procedure proceed
process produce producer product production profession professional professor profile profit program progress project
prominent promise promote prompt proof proper properly property proportion proposal propose proposed prosecutor
prospect protect protection protein protest proud prove provide provider province provision psychological psychologist
psychology public publication publicly publish publisher pull punishment purchase pure purpose pursue push put qualify
quality quarter quarterback question quick quickly quiet quietly quit quite quote race racial radical radio rail rain
raise range rank rapid rapidly rare rarely rate rather rating ratio raw reach react reaction read reader reading ready
real reality realize really reason reasonable recall receive recent recently recipe recognition recognize recommend
recommendation record recording recover recovery recruit red reduce reduction refer reference reflect reflection reform
refugee refuse regard regarding regardless regime region regional register regular regularly regulate regulation
reinforce reject relate relation relationship relative relatively relax release relevant relief religion religious rely
remain remaining remarkable remember remind remote remove repeat repeatedly replace reply report reporter represent
representation representative republican reputation request require requirement research researcher resemble
reservation resident resist resistance resolution resolve resort resource respect respond respondent response
responsibility responsible rest restaurant restore restriction result retain retire retirement return reveal revenue
review revolution rhythm rice rich rid ride rifle right ring rise risk river road rock role roll romantic roof room
root rope rose rough roughly round route routine row rub rule run running rural rush russian sacred sad safe safety
sake salad salary sale sales salt same sample sanction sand satellite satisfaction satisfy sauce save saving say scale
scandal scared scenario scene schedule scheme scholar scholarship school science scientific scientist scope score
scream screen script sea search season seat second secret secretary section sector secure security see seed seek seem
segment seize select selection self sell senate senator send senior sense sensitive sentence separate sequence series
serious seriously serve service session set setting settle settlement seven several severe sex sexual shade shadow
shake shall shape share sharp she sheet shelf shell shelter shift shine ship shirt shock shoe shoot shooting shop
shopping shore short shortly shot should shoulder shout show shower shrug shut sick side sigh sight sign signal
significance significant significantly silence silent silver similar similarly simple simply sin since sing singer
single sink sir sister sit site situation six size ski skill skin sky slave sleep slice slide slight slightly slip slow
slowly small smart smell smile smoke smooth snap snow so so-called soccer social society soft software soil solar
soldier solid solution solve some somebody somehow someone something sometimes somewhat somewhere son song soon
sophisticated sorry sort soul sound soup source south southern soviet space spanish speak speaker special specialist
species specific specifically speech speed spend spending spin spirit spiritual split spokesman sport spot spread
spring square squeeze stability stable staff stage stair stake stand standard standing star stare start state statement
station statistics status stay steady steal steel step stick still stir stock stomach stone stop storage store storm
story straight strange stranger strategic strategy stream street strength strengthen stress stretch strike string strip
stroke strong strongly structure struggle student studio study stuff stupid style subject submit subsequent substance
substantial succeed success successful successfully such sudden suddenly sue suffer sufficient sugar suggest suggestion
suicide suit summer summit sun super supply support supporter suppose supposed supreme sure surely surface surgery
surprise surprised surprising surprisingly surround survey survival survive survivor suspect sustain swear sweep sweet
swim swing switch symbol symptom system table tablespoon tactic tail take tale talent talk tall tank tap tape target
task taste tax taxpayer tea teach teacher teaching team tear teaspoon technical technique technology teen teenager
telephone telescope television tell temperature temporary ten tend tendency tennis tension tent term terms terrible
territory terror terrorism terrorist test testify testimony testing text than thank thanks that the theater their them
theme themselves then theory therapy there therefore these they thick thin thing think thinking third thirty this those
though thought thousand threat threaten three throat through throughout throw thus ticket tie tight time tiny tip tire
tired tissue title to tobacco today toe together tomato tomorrow tone tongue tonight too tool tooth top topic toss
total totally touch tough tour tourist tournament toward towards tower town toy trace track trade tradition traditional
traffic tragedy trail train training transfer transform transformation transition translate transportation travel treat
treatment treaty tree tremendous trend trial tribe trick trip troop trouble truck true truly trust truth try tube
tunnel turn tv twelve twenty twice twin two type typical typically ugly ultimate ultimately unable uncle under undergo
understand understanding unfortunately uniform union unique unit united universal universe university unknown unless
unlike unlikely until unusual up upon upper urban urge us use used useful user usual usually utility vacation valley
valuable value variable variation variety various vary vast vegetable vehicle venture version versus very vessel
veteran via victim victory video view viewer village violate violation violence violent virtually virtue virus visible
vision visit visitor visual vital voice volume volunteer vote voter vs vulnerable wage wait wake walk wall wander want
war warm warn warning wash waste watch water wave way we weak wealth wealthy weapon wear weather wedding week weekend
weekly weigh weight welcome welfare well west western wet what whatever wheel when whenever where whereas whether which
while whisper white who whole whom whose why wide widely widespread wife wild will willing win wind window wine wing
winner winter wipe wire wisdom wise wish with withdraw within without witness woman wonder wonderful wood wooden word
work worker working works workshop world worried worry worth would wound wrap write writer writing wrong yard yeah year
yell yellow yes yesterday yet yield you young your yours yourself youth zone);

my @ASNS = ("AS10052 Kyungpook National University", "AS10755 Dartmouth College", "AS10913 Internap Corporation", "AS11590 Cumberland Technologies International", "AS13335 Cloudflare, Inc.", "AS13489 EPM Telecomunicaciones S.A. E.S.P.", "AS14618 Amazon.com, Inc.", "AS15133 MCI Communications Services, Inc. d/b/a Verizon Business", "AS15169 Google LLC", "AS15733 Zumtobel Group AG", "AS16150 Availo Networks AB", "AS16509 Amazon.com, Inc.", "AS16625 Akamai Technologies, Inc.", "AS203476 GANDI SAS", "AS20940 Akamai International B.V.", "AS23028 Team Cymru Inc.", "AS26496 GoDaddy.com, LLC", "AS2830 Verizon Nederland B.V.", "AS3 Massachusetts Institute of Technology", "AS32934 Facebook, Inc.", "AS36459 GitHub, Inc.", "AS43515 Google Ireland Limited", "AS4385 Rochester Institute of Technology", "AS4589 EASYNET Easynet Global Services", "AS4657 StarHub Ltd", "AS46636 NatCoWeb Corp.", "AS4766 Korea Telecom", "AS4816 China Telecom (Group)", "AS7018 AT&T Services, Inc.", "AS7233 Yahoo", "AS9270 National Information Society Agency");

my @GEOS = qw(AT AU BR CA CH CN CO DE ES FR GB IE IN IT JP KR MX NL NO PL RU SE SG US US US US);
my @RIRS = qw(ARIN RIPE APNIC LACNIC AFRINIC);
my @OUIS = ("Apple, Inc.", "Samsung Electronics Co.,Ltd", "Intel Corporate", "Dell Inc.", "Ubiquiti Inc", "Amazon Technologies Inc.", "Cisco Systems, Inc", "Hewlett Packard", "LITE-ON Technology Corp.", "Raspberry Pi Trading Ltd");
my @TLDS = qw(com com com com net org io co dev edu gov uk de fr jp);
my @HTMLEXTENSIONS = ("", "", ".html", ".jpg", ".gif", ".php", ".cgi", ".js", ".css", ".png", ".json");
my @METHODS = qw(GET GET GET GET GET GET POST POST HEAD PUT OPTIONS);
my @STATUSCODES = (200, 200, 200, 200, 200, 200, 204, 301, 302, 304, 400, 403, 404, 404, 500, 503);
my @BODYMAGIC = ("text/html", "text/javascript", "application/json", "image/jpeg", "image/png", "image/gif", "application/zip", "application/pdf", "text/plain");
my @CIPHERS = qw(TLS_AES_256_GCM_SHA384 TLS_AES_128_GCM_SHA256 TLS_CHACHA20_POLY1305_SHA256 TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256 TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384 TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256);
my @TLSVERSIONS = qw(TLSv1.3 TLSv1.3 TLSv1.3 TLSv1.2 TLSv1.2 TLSv1.1);
my @DNSTYPES = qw(A A A A A AAAA AAAA HTTPS CNAME MX TXT PTR NS SRV);
my @DNSSTATUS = qw(NOERROR NOERROR NOERROR NOERROR NOERROR NOERROR NOERROR NXDOMAIN SERVFAIL REFUSED);
my @SSHVERSIONS = ("ssh-2.0-openssh_9.6p1 ubuntu-3ubuntu13.20", "ssh-2.0-openssh_8.9p1 ubuntu-3ubuntu0.10", "ssh-2.0-openssh_9.2p1 debian-2+deb12u3", "ssh-2.0-libssh2_1.11.0", "ssh-2.0-go", "ssh-2.0-paramiko_3.4.0", "ssh-2.0-putty_release_0.81", "ssh-2.0-dropbear_2022.83");
my @TAGS = qw(srcip dstip truncated-pcap acked-unseen-segment-src acked-unseen-segment-dst out-of-order-src out-of-order-dst no-syn-ack tls:has_ech http:password);

sub pick { return $_[0]->[rand @{$_[0]}]; }

# min <= number < max
sub num
{
    my ($min, $max) = @_;
    return $min + int(rand($max - $min));
}

# 0 <= number < max where a low number is much more likely than a high one (1/x),
# which is how hosts, ips and user agents are spread on a real network
sub skewed
{
    my ($max) = @_;
    return 0 if ($max <= 1);
    return int(exp(rand() * log($max + 1))) - 1;
}

# Mostly small with a long tail, like packet and byte counts
sub tail
{
    my ($max) = @_;
    return 1 + int(exp(rand() * rand() * log($max)));
}

sub user { return $STICKYUSER || $USERS[skewed(scalar @USERS)]; }
sub useragent { return $USERAGENTS[skewed(scalar @USERAGENTS)]; }
sub word { return $WORDS[rand @WORDS]; }

# A stable pseudo random 32 bit number for an item of a pool, so pool item 7
# is the same host, ip, country and AS in every worker and every run
sub mix
{
    my ($n, $salt) = @_;
    my $x = (($n + 1) * 2654435761 + $salt * 40503) & 0xffffffff;
    $x ^= $x >> 15;
    $x = ($x * 2246822519) & 0xffffffff;
    $x ^= $x >> 13;
    return $x;
}

sub hostName
{
    my ($n) = @_;
    my $name = $WORDS[mix($n, 1) % @WORDS];
    $name .= "-" . $WORDS[mix($n, 2) % @WORDS] if ($n >= 200);
    $name = $WORDS[mix($n, 3) % 40] . "." . $name if (mix($n, 4) % 3 == 0);
    return $name . "." . $TLDS[mix($n, 5) % @TLDS];
}

sub host { return hostName(skewed($HOSTS)); }

sub clientIp
{
    my ($n) = @_;
    return sprintf("fd00:10:%x::%x", $n >> 8, ($n & 0xff) + 1) if (mix($n, 6) % 100 < $IPV6);
    return sprintf("10.%d.%d.%d", ($n >> 16) & 0xff, ($n >> 8) & 0xff, ($n & 0xff) || 1) if ($n >= 250);
    return sprintf("192.168.1.%d", $n + 1);
}

sub serverIp
{
    my ($n) = @_;
    my $x = mix($n, 7);
    return sprintf("2600:%x:%x::%x", ($x >> 16) & 0xffff, $x & 0xffff, mix($n, 8) & 0xffff) if (mix($n, 9) % 100 < $IPV6);
    my $a = 11 + ($x >> 24) % 200;
    $a = 8 if ($a == 127 || $a == 172 || $a == 192 || $a == 169 || $a == 100);
    return sprintf("%d.%d.%d.%d", $a, ($x >> 16) & 0xff, ($x >> 8) & 0xff, ($x & 0xff) || 1);
}

sub mac
{
    my ($n) = @_;
    my $x = mix($n, 10);
    return sprintf("00:%02x:%02x:%02x:%02x:%02x", ($n >> 8) & 0xff, $n & 0xff, ($x >> 16) & 0xff, ($x >> 8) & 0xff, $x & 0xff);
}

sub hexstr { my ($len) = @_; return join('', map { sprintf("%x", int(rand(16))) } 1 .. $len); }

my @B64 = ('A' .. 'Z', 'a' .. 'z', '0' .. '9', '-', '_');
sub b64 { my ($len) = @_; return join('', map { $B64[rand 64] } 1 .. $len); }

################################################################################
# Session times: more by day than by night and more on weekdays, never uniform
my $startTime;

sub sessionTime
{
    return $STICKYLAST if ($STICKYLAST);
    while (1) {
        my $t = $startTime + rand($END - $startTime);
        my @tm = gmtime($t);
        my $hour = $tm[2] + $tm[1] / 60;
        my $weight = 0.25 + 0.75 * (0.5 - 0.5 * cos(($hour - 3) / 24 * 2 * 3.14159265));
        $weight *= 0.6 if ($tm[6] == 0 || $tm[6] == 6);
        return int($t * 1000) if (rand() < $weight);
    }
}

# The index capture would write a session to, it goes by the last packet
sub indexSuffix
{
    my ($sec) = @_;
    my @tm = gmtime($sec);
    my $yy = $tm[5] % 100;
    return sprintf("%02dm%02d", $yy, $tm[4] + 1) if ($ROTATE eq "monthly");
    return sprintf("%02dw%02d", $yy, int($tm[7] / 7)) if ($ROTATE eq "weekly");
    if ($ROTATE =~ /^hourly(\d*)$/) {
        my $hours = $1 || 1;
        return sprintf("%02d%02d%02dh%02d", $yy, $tm[4] + 1, $tm[3], int($tm[2] / $hours) * $hours);
    }
    return sprintf("%02d%02d%02d", $yy, $tm[4] + 1, $tm[3]);
}

# With --files a node has a pcap file for every 6 hours, numbered by the time
# so a later run for other days adds to the files instead of renumbering them
sub fileNum { my ($sec) = @_; return int($sec / 21600); }

################################################################################
# What every session has
sub session
{
    my ($ipProtocol, $dstPort, $protocols, %opts) = @_;

    my $lastPacket = sessionTime();
    my $length = $opts{length} // (rand() < 0.6 ? num(0, 2000) : tail(3600000));
    my $firstPacket = $lastPacket - $length;
    my $node = $NODES == 1 ? "test" : "fake" . (1 + skewed($NODES));

    my $srcPackets = $opts{srcPackets} // tail(5000);
    my $dstPackets = $opts{dstPackets} // int($srcPackets * (0.5 + rand()));
    my $srcData = $srcPackets * tail(1200);
    my $dstData = $dstPackets * tail(1400);
    my $overhead = $ipProtocol == 6 ? 66 : 42;

    my $client = skewed($CLIENTS);
    my $server = skewed($SERVERS);
    # some traffic stays inside, client to client
    my $inside = $opts{inside} // (rand() < 0.15);

    my $s = {
        firstPacket => $firstPacket,
        lastPacket => $lastPacket,
        packetRange => { gte => $firstPacket, lte => $lastPacket },
        length => $length,
        '@timestamp' => $lastPacket + num(1000, 60000),
        ipProtocol => $ipProtocol,
        ethertype => 2048,
        node => $node,
        segmentCnt => 1,
        source => { bytes => $srcData + $srcPackets * $overhead, packets => $srcPackets, mac => [mac($client)], 'mac-cnt' => 1 },
        destination => { bytes => $dstData + $dstPackets * $overhead, packets => $dstPackets, mac => [mac(100000)], 'mac-cnt' => 1 },
        client => { bytes => $srcData },
        server => { bytes => $dstData },
        totDataBytes => $srcData + $dstData,
        srcOui => [$OUIS[$client % @OUIS]], srcOuiCnt => 1,
        dstOui => ["Ubiquiti Inc"], dstOuiCnt => 1,
        protocol => $protocols, protocolCnt => scalar @{$protocols},
        fileId => [], packetPos => []
    };
    $s->{network} = { bytes => $s->{source}->{bytes} + $s->{destination}->{bytes}, packets => $srcPackets + $dstPackets };

    if ($FILES) {
        my $num = fileNum($lastPacket / 1000);
        $s->{fileId} = [$num];
        $s->{packetPos} = [-$num, num(24, 2000000000), map { num(60, 1500) } 1 .. ($srcPackets + $dstPackets > 6 ? 6 : $srcPackets + $dstPackets)];
    }

    if (!$opts{noip}) {
        my $srcIp = $STICKYSRC || clientIp($client);
        my $dstIp = $STICKYDST || ($inside ? clientIp(skewed(50)) : serverIp($server));
        # one address family in a session
        $dstIp = $inside ? sprintf("fd00:10:0::%x", 1 + skewed(50)) : sprintf("2600:%x:%x::%x", mix($server, 7) >> 16, mix($server, 7) & 0xffff, mix($server, 8) & 0xffff) if (!$STICKYDST && $srcIp =~ /:/ && $dstIp !~ /:/);
        $srcIp = sprintf("192.168.1.%d", 1 + $client % 250) if (!$STICKYSRC && $dstIp !~ /:/ && $srcIp =~ /:/);
        $s->{ethertype} = 34525 if ($srcIp =~ /:/);
        $s->{ipProtocol} = 58 if ($ipProtocol == 1 && $srcIp =~ /:/);

        $s->{source}->{ip} = $srcIp;
        $s->{source}->{port} = $opts{srcPort} // num(1024, 65535);
        $s->{destination}->{ip} = $dstIp;
        $s->{destination}->{port} = $dstPort;
        $s->{network}->{community_id} = "1:" . b64(27) . "=";
        $s->{srcRIR} = "ARIN";
        $s->{srcTTL} = [64]; $s->{srcTTLCnt} = 1;
        $s->{dstTTL} = [pick([64, 128, 53, 247, 59, 115])]; $s->{dstTTLCnt} = 1;

        if (!$inside) {
            my $asn = $ASNS[mix($server, 11) % @ASNS];
            my ($number, $name) = $asn =~ /^AS(\d+) (.*)$/;
            $s->{destination}->{geo} = { country_iso_code => $GEOS[mix($server, 12) % @GEOS] };
            $s->{destination}->{as} = { number => $number + 0, full => $asn, organization => { name => $name } };
            $s->{dstRIR} = $RIRS[mix($server, 13) % @RIRS];
        } else {
            $s->{dstRIR} = "ARIN";
        }
    }

    if ($ipProtocol == 6) {
        $s->{tcpflags} = { syn => 1, 'syn-ack' => 1, ack => num(1, 20), psh => num(0, 20), fin => num(0, 3), rst => (rand() < 0.1 ? 1 : 0), urg => 0, ece => 0, cwr => 0, ae => 0, srcZero => 0, dstZero => 0 };
        $s->{initRTT} = tail(2000);
        $s->{tcpseq} = { src => num(1, 4294967295), dst => 0 };
    }

    my @tags;
    push(@tags, $TAG) if ($TAG ne "");
    push(@tags, pick(\@TAGS)) if (rand() < 0.08);
    push(@tags, pick(\@TAGS)) if (rand() < 0.02);
    if (@tags) {
        my %seen;
        @tags = grep { !$seen{$_}++ } @tags;
        $s->{tags} = \@tags;
        $s->{tagsCnt} = scalar @tags;
    }

    return $s;
}

################################################################################
sub generateHTTP
{
    my $s = session(6, pick([80, 80, 80, 80, 8080, 8000, 3128]), ["http", "tcp"]);
    my $host = host();
    my $uriCnt = tail(12);

    my (@paths, @uris);
    for (my $i = 0; $i < $uriCnt; $i++) {
        my $path = "/" . word() . (rand() < 0.5 ? "/" . word() : "") . pick(\@HTMLEXTENSIONS);
        $path = $STICKYPATH if ($i == 0 && $STICKYPATH);
        push(@paths, $path);
        push(@uris, $host . $path . (rand() < 0.2 ? "?" . word() . "=" . num(1, 100000) : ""));
    }
    my $useragent = useragent();
    my @methods = (pick(\@METHODS));
    my @codes = (pick(\@STATUSCODES));
    push(@codes, pick(\@STATUSCODES)) if ($uriCnt > 2 && rand() < 0.3);
    my %seen;
    @codes = grep { !$seen{$_}++ } @codes;

    $s->{srcPayload8} = unpack("H*", substr("$methods[0] $paths[0]        ", 0, 8));
    $s->{dstPayload8} = "485454502f312e31";
    $s->{http} = {
        host => [$host], hostCnt => 1,
        hostTokens => [$host],
        uri => \@uris, uriCnt => scalar @uris,
        uriTokens => \@uris,
        path => \@paths, pathCnt => scalar @paths,
        method => \@methods, methodCnt => 1,
        statuscode => \@codes, statuscodeCnt => scalar @codes,
        useragent => [$useragent], useragentCnt => 1,
        useragentTokens => [$useragent],
        clientVersion => ["1.1"], clientVersionCnt => 1,
        serverVersion => ["1.1"], serverVersionCnt => 1,
        requestHeader => ["accept", "accept-encoding", "accept-language", "connection", "host", "user-agent"], requestHeaderCnt => 6,
        responseHeader => ["cache-control", "connection", "content-type", "date", "server"], responseHeaderCnt => 5,
        bodyMagic => [pick(\@BODYMAGIC)], bodyMagicCnt => 1,
        md5 => [mix(skewed(100000), 20) % 2 ? sprintf("%08x%08x%08x%08x", mix($uriCnt, 21), mix(skewed(100000), 22), 0x9fb54a27, 0x0e66d08a) : hexstr(32)], md5Cnt => 1
    };
    if (rand() < 0.05) {
        $s->{http}->{user} = [user()];
        $s->{http}->{userCnt} = 1;
    }
    if (rand() < 0.03) {
        $s->{http}->{xffIp} = [serverIp(skewed($SERVERS))];
        $s->{http}->{xffIpCnt} = 1;
        $s->{http}->{xffGEO} = [pick(\@GEOS)];
    }
    return $s;
}

################################################################################
sub generateTLS
{
    my $s = session(6, pick([443, 443, 443, 443, 443, 443, 8443, 993, 853]), ["tls", "tcp"]);
    my $hostNum = skewed($HOSTS);
    my $host = hostName($hostNum);
    my $version = pick(\@TLSVERSIONS);

    $s->{srcPayload8} = "1603010200010001";
    $s->{dstPayload8} = "160303007a020000";
    $s->{http} = { host => [$host], hostCnt => 1, hostTokens => [$host] };
    $s->{tls} = {
        cipher => [pick(\@CIPHERS)], cipherCnt => 1,
        version => [$version], versionCnt => 1,
        ja3 => [sprintf("%08x%08x%08x%08x", mix(skewed(300), 30), 0xef639a2c, 0x3f49bc81, 0xd56173ca)], ja3Cnt => 1,
        ja3s => [sprintf("%08x%08x%08x%08x", mix(skewed(100), 31), 0x907bf3ec, 0xef1c987c, 0x889946b7)], ja3sCnt => 1,
        ja4 => [sprintf("t13d%04d00_%012x_%012x", num(1, 40), mix(skewed(300), 32), mix(skewed(300), 33))], ja4Cnt => 1,
        ja4s => [sprintf("t13%04d_1302_%012x", num(1, 9), mix(skewed(100), 34))], ja4sCnt => 1
    };
    # before 1.3 the certificate is seen
    if ($version ne "TLSv1.3") {
        my $issuer = "ca-" . (mix($hostNum, 35) % 30);
        $s->{cert} = [{
            hash => sprintf("%08x%08x%08x%08x%08x", mix($hostNum, 36), mix($hostNum, 37), mix($hostNum, 38), mix($hostNum, 39), mix($hostNum, 40)),
            subjectCN => [$host], issuerCN => [$issuer], issuerON => [ucfirst(word()) . " Trust Services"],
            alt => [$host, "www.$host"], altCnt => 2,
            serial => hexstr(24), validDays => pick([90, 365, 397, 730]), remainingDays => num(1, 397),
            notBefore => $s->{firstPacket} - num(1, 300) * 86400000, notAfter => $s->{firstPacket} + num(1, 397) * 86400000
        }];
        $s->{certCnt} = 1;
    }
    return $s;
}

################################################################################
sub generateQUIC
{
    my $s = session(17, 443, ["udp", "quic"]);
    my $host = host();
    $s->{srcPayload8} = "c2000000010861e0";
    $s->{dstPayload8} = "c6000000010008e1";
    $s->{encrypted} = ["quic"];
    $s->{http} = { host => [$host], hostCnt => 1, hostTokens => [$host] };
    $s->{tls} = {
        clientAlpn => ["h3"], clientAlpnCnt => 1,
        ja4 => [sprintf("q13d%04dh3_%012x_%012x", num(1, 40), mix(skewed(200), 41), mix(skewed(200), 42))], ja4Cnt => 1
    };
    return $s;
}

################################################################################
sub generateDNS
{
    my ($mdns) = @_;
    my $s = $mdns
        ? session(17, 5353, ["udp", "mdns"], inside => 1, srcPort => 5353, srcPackets => num(1, 4), dstPackets => 0, length => num(0, 3000))
        : session(17, 53, ["udp", "dns"], inside => rand() < 0.8, srcPackets => 1, dstPackets => 1, length => num(0, 200));
    my $host = $mdns ? word() . ".local" : host();
    my $type = pick(\@DNSTYPES);
    my $status = $mdns ? "NOERROR" : pick(\@DNSSTATUS);

    my $dns = { opcode => "QUERY", queryHost => $host, qc => "IN", qt => $type, status => $status, host => [$host], hostCnt => 1, headerFlags => ["RD", "RA"] };
    if ($status eq "NOERROR" && ($type eq "A" || $type eq "AAAA")) {
        my @ips = map { serverIp(skewed($SERVERS)) } 1 .. num(1, 4);
        @ips = grep { ($type eq "AAAA") == ($_ =~ /:/ ? 1 : 0) } @ips;
        if (@ips) {
            $dns->{ip} = \@ips;
            $dns->{ipCnt} = scalar @ips;
            $dns->{GEO} = [map { pick(\@GEOS) } @ips];
            $dns->{RIR} = [map { pick(\@RIRS) } @ips];
            $dns->{ASN} = [map { pick(\@ASNS) } @ips];
            $dns->{answers} = [map { { ip => $_, class => "IN", type => $type, ttl => num(5, 3600), name => $host } } @ips];
            $dns->{answersCnt} = scalar @ips;
        }
    }
    $s->{srcPayload8} = hexstr(4) . "010000010000";
    $s->{dstPayload8} = hexstr(4) . "818000010002" if (!$mdns);
    $s->{dns} = [$dns];
    $s->{dnsCnt} = 1;
    return $s;
}

################################################################################
sub generateSSH
{
    # scanners from outside, and a few long admin sessions
    my $s = session(6, pick([22, 22, 22, 2222]), ["ssh", "tcp"]);
    my $version = pick(\@SSHVERSIONS);
    $s->{dstPayload8} = "5353482d322e302d";
    $s->{srcPayload8} = "5353482d322e302d" if (rand() < 0.7);
    $s->{ssh} = { version => [$version], versionCnt => 1, serverVersion => [pick(\@SSHVERSIONS)], serverVersionCnt => 1, hassh => [sprintf("%08x%08x%08x%08x", mix(skewed(50), 50), 1, 2, 3)], hasshCnt => 1 };
    return $s;
}

################################################################################
sub generateSMTP
{
    my $s = session(6, pick([25, 25, 587, 465]), ["smtp", "tcp"]);
    my $domain = host();
    my $src = user() . "\@" . host();
    my @dst = map { user() . "\@$domain" } 1 .. tail(5);
    my $subject = join(" ", map { word() } 1 .. num(2, 8));
    $s->{srcPayload8} = "45484c4f20" . hexstr(6);
    $s->{dstPayload8} = "32323020" . hexstr(8);
    $s->{email} = {
        src => [$src], srcCnt => 1, dst => \@dst, dstCnt => scalar @dst,
        subject => [$subject], subjectCnt => 1, subjectTokens => [$subject],
        host => [$domain], hostCnt => 1, hostTokens => [$domain],
        useragent => [pick(["Microsoft Outlook 16.0", "Apple Mail (2.3776.700.51)", "Mozilla Thunderbird", "PHPMailer 6.9.1"])], useragentCnt => 1
    };
    return $s;
}

################################################################################
sub generateICMP
{
    my $s = session(1, 0, ["icmp"], srcPort => 0, srcPackets => tail(20), dstPackets => (rand() < 0.5 ? 0 : num(1, 20)));
    $s->{icmp} = { type => [pick([8, 8, 8, 0, 3, 11])], code => [pick([0, 0, 0, 1, 3])] };
    return $s;
}

################################################################################
sub generateARP
{
    my $s = session(0, 0, ["arp"], noip => 1, srcPackets => 1, dstPackets => 0, length => 0);
    $s->{ethertype} = 2054;
    $s->{destination}->{mac} = ["ff:ff:ff:ff:ff:ff"];
    $s->{arp} = { opcode => [1], opcodeCnt => 1 };
    delete $s->{dstOui};
    delete $s->{dstOuiCnt};
    return $s;
}

################################################################################
sub generateNTP
{
    my $s = session(17, 123, ["udp", "ntp"], srcPackets => 1, dstPackets => num(0, 2), length => num(0, 100));
    $s->{srcPayload8} = "1b00000000000000";
    $s->{ntp} = { mode => ["client"], modeCnt => 1, version => [pick([3, 4])], versionCnt => 1, stratum => ["unspecified"], stratumCnt => 1 };
    return $s;
}

################################################################################
# Traffic no parser knows
sub generateTCP
{
    my $s = session(6, pick([445, 3389, 5432, 3306, 6379, 9200, 1883, 5900, num(1024, 65535)]), ["tcp"]);
    $s->{srcPayload8} = hexstr(16) if (rand() < 0.7);
    $s->{dstPayload8} = hexstr(16) if (rand() < 0.6);
    return $s;
}

sub generateUDP
{
    my $s = session(17, pick([1900, 1900, 137, 138, 67, 500, 4500, 3478, 51820, num(1024, 65535)]), ["udp"], inside => rand() < 0.5, srcPackets => tail(50));
    $s->{srcPayload8} = hexstr(16) if (rand() < 0.7);
    return $s;
}

my %GENERATORS = (
    http => \&generateHTTP, tls => \&generateTLS, quic => \&generateQUIC, dns => sub { generateDNS(0) }, mdns => sub { generateDNS(1) },
    ssh => \&generateSSH, smtp => \&generateSMTP, icmp => \&generateICMP, arp => \&generateARP, ntp => \&generateNTP,
    tcp => \&generateTCP, udp => \&generateUDP
);

################################################################################
my $http;

sub es
{
    my ($method, $path, $body, $type) = @_;
    $http //= HTTP::Tiny->new(timeout => 300, keep_alive => 1);
    my $options = {};
    if (defined $body) {
        $options->{content} = $body;
        $options->{headers} = { 'content-type' => $type || 'application/json' };
    }
    my $response = $http->request($method, "$ELASTICSEARCH$path", $options);
    return $response;
}

sub usage
{
    print <<"EOU";
$0 [options]
  --elasticsearch <url>  - OpenSearch/Elasticsearch to write to, default \$ELASTICSEARCH or http://127.0.0.1:9200
  --prefix <prefix>      - index prefix, the same one db.pl init was run with, default tests
  --sessions <number>    - number of sessions to create, default 100
  --http <number>        - create this many sessions that are all http
  --protocols <list>     - protocols and their weights, default $PROTOCOLS
                           known: ${\join(' ', sort keys %GENERATORS)}
  --days <number>        - spread the sessions over this many days before --end, default 1
  --end <seconds>        - the newest session time, default now
  --rotate <type>        - daily (default), hourly, hourly[23468], hourly12, weekly or monthly indices
  --nodes <number>       - number of capture nodes, default 1 named test, otherwise fake1, fake2, ...
  --clients <number>     - number of inside hosts, default $CLIENTS
  --servers <number>     - number of outside ips, default $SERVERS
  --hosts <number>       - number of host names, default $HOSTS
  --ipv6 <percent>       - share of hosts that are ipv6, default $IPV6
  --files                - also create a pcap file entry per node for every 6 hours, so file expressions work
  --workers <number>     - processes creating sessions, default 1
  --bulk <number>        - sessions per bulk request, default $BULK
  --seed <number>        - make the same sessions every run
  --norefresh            - don't refresh the session indices when done
  --force                - write even when the sessions template is missing
  --tag <tag>            - all sessions will have this tag, default $TAG, "" for none
  --sticky-src [<ip>]    - all src ips will be the same, which can be optionally provided
  --sticky-dst [<ip>]    - all dst ips will be the same, which can be optionally provided
  --sticky-user [<user>] - all users will be the same, which can be optionally provided
  --sticky-path [<path>] - the first path of each http session will be the same, which can be optionally provided
  --sticky-last [<ms>]   - all sessions will have the same lastPacket time, which can be optionally provided
  --debug                - print the sessions instead of writing them
EOU
    exit(0);
}

################################################################################
my $onlyHttp = 0;
for (my $pos = 0; $pos <= $#ARGV; $pos++) {
    my $arg = $ARGV[$pos];
    # A sticky option has an optional value, the others need theirs
    my $optional = sub { return ($pos < $#ARGV && $ARGV[$pos + 1] !~ /^--/) ? $ARGV[++$pos] : $_[0]; };
    my $value = sub { die "$arg needs a value\n" if ($pos >= $#ARGV); return $ARGV[++$pos]; };

    if ($arg eq "--debug") { $DEBUG = 1; }
    elsif ($arg eq "--elasticsearch") { $ELASTICSEARCH = $value->(); }
    elsif ($arg eq "--prefix") { $PREFIX = $value->(); }
    elsif ($arg eq "--sessions") { $SESSIONS = int($value->()); }
    elsif ($arg eq "--http") { $SESSIONS = int($value->()); $onlyHttp = 1; }
    elsif ($arg eq "--protocols") { $PROTOCOLS = $value->(); }
    elsif ($arg eq "--days") { $DAYS = $value->() + 0; }
    elsif ($arg eq "--end") { $END = int($value->()); }
    elsif ($arg eq "--rotate") { $ROTATE = $value->(); }
    elsif ($arg eq "--nodes") { $NODES = int($value->()); }
    elsif ($arg eq "--clients") { $CLIENTS = int($value->()); }
    elsif ($arg eq "--servers") { $SERVERS = int($value->()); }
    elsif ($arg eq "--hosts") { $HOSTS = int($value->()); }
    elsif ($arg eq "--ipv6") { $IPV6 = $value->() + 0; }
    elsif ($arg eq "--files") { $FILES = 1; }
    elsif ($arg eq "--workers") { $WORKERS = int($value->()); }
    elsif ($arg eq "--bulk") { $BULK = int($value->()); }
    elsif ($arg eq "--seed") { $SEED = int($value->()); }
    elsif ($arg eq "--norefresh") { $REFRESH = 0; }
    elsif ($arg eq "--force") { $FORCE = 1; }
    elsif ($arg eq "--tag") { $TAG = $value->(); }
    elsif ($arg eq "--sticky-src") { $STICKYSRC = $optional->(clientIp(int(rand($CLIENTS)))); }
    elsif ($arg eq "--sticky-dst") { $STICKYDST = $optional->(serverIp(int(rand($SERVERS)))); }
    elsif ($arg eq "--sticky-user") { $STICKYUSER = $optional->($USERS[rand @USERS]); }
    elsif ($arg eq "--sticky-path") { $STICKYPATH = $optional->("/" . word() . "/" . word() . ".html"); }
    elsif ($arg eq "--sticky-last") { $STICKYLAST = int($optional->(($END - num(100, 100000)) * 1000)); }
    else { print "Unknown option $arg\n\n" if ($arg ne "--help" && $arg ne "-h"); usage(); }
}

$PROTOCOLS = "http=1" if ($onlyHttp);
$ELASTICSEARCH =~ s/\/+$//;
$PREFIX .= "_" if ($PREFIX ne "" && $PREFIX !~ /_$/);
die "--rotate must be daily, hourly, hourly[23468], hourly12, weekly or monthly\n" if ($ROTATE !~ /^(daily|weekly|monthly|hourly|hourly[23468]|hourly12)$/);
die "--workers, --bulk, --nodes, --clients, --servers and --hosts must be at least 1\n" if (grep { $_ < 1 } ($WORKERS, $BULK, $NODES, $CLIENTS, $SERVERS, $HOSTS));
die "--days must be more than 0\n" if ($DAYS <= 0);
$startTime = $END - $DAYS * 86400;

# protocol => weight, as a list a random number picks from
my @mix;
my $mixTotal = 0;
foreach my $item (split(/,/, $PROTOCOLS)) {
    my ($protocol, $weight) = split(/=/, $item);
    $weight //= 1;
    die "Unknown protocol $protocol, known: ${\join(' ', sort keys %GENERATORS)}\n" if (!$GENERATORS{$protocol});
    $mixTotal += $weight;
    push(@mix, [$mixTotal, $GENERATORS{$protocol}]);
}

sub generate
{
    my $r = rand($mixTotal);
    foreach my $item (@mix) {
        return $item->[1]->() if ($r < $item->[0]);
    }
    return $mix[-1]->[1]->();
}

my $json = JSON->new->canonical(0)->utf8(1);

if ($DEBUG) {
    srand($SEED) if ($SEED);
    my $pretty = JSON->new->pretty->canonical(1);
    for (my $i = 0; $i < $SESSIONS; $i++) {
        my $s = generate();
        print $PREFIX . "sessions3-" . indexSuffix($s->{lastPacket} / 1000), "\n", $pretty->encode($s);
    }
    exit(0);
}

################################################################################
# Without the template the sessions would get a guessed mapping that nothing in Arkime can search
my $response = es("GET", "/_template/${PREFIX}sessions3_template");
if (!$response->{success}) {
    my $where = $response->{status} == 599 ? "Couldn't reach $ELASTICSEARCH - $response->{content}" : "No ${PREFIX}sessions3_template on $ELASTICSEARCH";
    die "$where\nRun: db/db.pl --prefix $PREFIX $ELASTICSEARCH init   (options go before the url, after it db.pl ignores them)\nor use --force to write anyway\n" if (!$FORCE || $response->{status} == 599);
    print "WARNING - $where, writing anyway\n";
}

if ($FILES) {
    my $bulk = "";
    my $count = 0;
    for (my $n = 1; $n <= $NODES; $n++) {
        my $node = $NODES == 1 ? "test" : "fake$n";
        for (my $t = int($startTime / 21600) * 21600; $t < $END; $t += 21600) {
            my $num = fileNum($t);
            my $name = "/data/pcap/$node-" . strftime("%y%m%d", gmtime($t)) . sprintf("-%08d.pcap", $num);
            $bulk .= $json->encode({ index => { _index => "${PREFIX}files", _id => "$node-$num" } }) . "\n";
            $bulk .= $json->encode({ num => $num, name => $name, first => $t, node => $node, filesize => num(1000000, 2000000000), locked => 0, packetPosEncoding => "gap0" }) . "\n";
            $count++;
        }
    }
    $response = es("POST", "/_bulk", $bulk, "application/x-ndjson");
    die "Couldn't create files - $response->{status} $response->{content}\n" if (!$response->{success});
    print "Created $count files\n";
}

################################################################################
my $runSeed;

sub worker
{
    my ($w, $count) = @_;
    # Each worker needs its own sessions and ids. The seed is from the run's seed and the
    # worker number, a worker's own time and pid can add up to the same number in two workers
    srand(mix($w, $runSeed & 0xffff) ^ ($runSeed >> 16));
    $http = undef;

    my $done = 0;
    my $errors = 0;
    while ($done < $count) {
        my $n = $count - $done > $BULK ? $BULK : $count - $done;
        my $bulk = "";
        for (my $i = 0; $i < $n; $i++) {
            my $s = generate();
            my $suffix = indexSuffix($s->{lastPacket} / 1000);
            # the id starts with the index suffix like the ones capture makes, the viewer finds the index from it
            $bulk .= qq({"index":{"_index":"${PREFIX}sessions3-$suffix","_id":"$suffix-${\b64(22)}"}}\n) . $json->encode($s) . "\n";
        }

        # the database pushes back when it is busy, wait and send the same sessions again
        for (my $try = 0; ; $try++) {
            $response = es("POST", "/_bulk?filter_path=errors,items.*.error", $bulk, "application/x-ndjson");
            last if ($response->{success});
            die "worker $w: bulk failed - $response->{status} " . substr($response->{content}, 0, 500) . "\n" if ($try >= 20 || ($response->{status} != 429 && $response->{status} < 500));
            sleep(1 + $try);
        }
        if ($response->{content} =~ /"errors":true/) {
            my $result = eval { decode_json($response->{content}) };
            my @failed = grep { $_->{index}->{error} } @{$result->{items} // []};
            $errors += scalar @failed;
            print "worker $w: " . scalar(@failed) . " sessions not written - " . encode_json($failed[0]->{index}->{error}) . "\n" if (@failed && $errors == scalar @failed);
        }
        $done += $n;
        print "$done\n" if ($WORKERS == 1 && $count >= 10 * $BULK && $done % (10 * $BULK) == 0);
    }
    return $errors;
}

my $began = time();
$runSeed = $SEED || (int($began * 1000) ^ ($$ << 20));
print "Creating $SESSIONS sessions over $DAYS days in ${PREFIX}sessions3-* on $ELASTICSEARCH with $WORKERS workers\n";

my $failed = 0;
if ($WORKERS == 1) {
    $failed = worker(0, $SESSIONS) ? 1 : 0;
} else {
    my %pids;
    for (my $w = 0; $w < $WORKERS; $w++) {
        my $count = int($SESSIONS / $WORKERS) + ($w < $SESSIONS % $WORKERS ? 1 : 0);
        my $pid = fork();
        die "Couldn't fork - $!\n" if (!defined $pid);
        if ($pid == 0) {
            exit(worker($w, $count) ? 1 : 0);
        }
        $pids{$pid} = $w;
    }

    # the workers don't report, what the database says it has indexed is the progress
    $| = 1;
    my $indexed = sub {
        my $stats = eval { decode_json(es("GET", "/${PREFIX}sessions3-*/_stats/indexing?filter_path=_all.primaries.indexing.index_total")->{content}) };
        return $stats->{_all}->{primaries}->{indexing}->{index_total} // 0;
    };
    my $first = $indexed->();
    my $last = $first;
    my $lastTime = time();
    while (%pids) {
        my $pid = waitpid(-1, POSIX::WNOHANG());
        if ($pid > 0) {
            $failed = 1 if ($? != 0);
            delete $pids{$pid};
            next;
        }
        sleep(1);
        next if (time() - $lastTime < 30);
        my $now = $indexed->();
        printf("%s %d of %d sessions, %.0f a second\n", strftime("%H:%M:%S", localtime()), $now - $first, $SESSIONS, ($now - $last) / (time() - $lastTime));
        $last = $now;
        $lastTime = time();
    }
}

if ($REFRESH) {
    es("POST", "/${PREFIX}sessions3-*/_refresh");
    es("POST", "/${PREFIX}files/_refresh") if ($FILES);
}

my $took = time() - $began;
printf("Created %d sessions in %.0f seconds, %.0f a second%s\n", $SESSIONS, $took, $SESSIONS / ($took || 1), $failed ? " - SOME FAILED, see above" : "");
exit($failed);
