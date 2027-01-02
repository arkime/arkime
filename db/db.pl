#!/usr/bin/env perl
# This script can initialize, upgrade or provide simple maintenance for the
# Arkime OpenSearch/Elasticsearch db
#
# SPDX-License-Identifier: Apache-2.0
#
# Schema Versions
#  0 - Before this script existed
#  1 - First version of script; turned on strict schema; added lpms, fpms; added
#      many missing items that were dynamically created by mistake
#  2 - Added email items
#  3 - Added email md5
#  4 - Added email host and ip; added help, usersimport, usersexport, wipe commands
#  5 - No schema change, new rotate command, encoding of file pos is different.
#      Negative is file num, positive is file pos
#  6 - Multi fields for spi view, added xffcnt, 0.90 fixes, need to type INIT/UPGRADE
#      instead of YES
#  7 - files_v3
#  8 - fileSize, memory to stats/dstats and -v flag
#  9 - http body hash, rawus
# 10 - dynamic fields for http and email headers
# 11 - Require 0.90.1, switch from soft to node, new fpd field, removed fpms field
# 12 - Added hsver, hdver fields, diskQueue, user settings, scrub* fields, user removeEnabled
# 13 - Rename rotate to expire, added smb, socks, rir fields
# 14 - New http fields, user.views
# 15 - New first byte fields, socks user
# 16 - New dynamic plugin section
# 17 - email hasheader, db,pa,by src and dst
# 18 - fields db
# 19 - users_v3
# 20 - queries
# 21 - doc_values, new tls fields, starttime/stoptime/view
# 22 - cpu to stats/dstats
# 23 - packet lengths
# 24 - field category
# 25 - cert hash
# 26 - dynamic stats, ES 2.0
# 27 - table states
# 28 - timestamp, firstPacket, lastPacket, ipSrc, ipDst, portSrc, portDst
# 29 - stats/dstats uses dynamic_templates
# 30 - change file to dynamic
# 31 - Require ES >= 2.4, dstats_v2, stats_v1
# 32 - Require ES >= 2.4 or ES >= 5.1.2, tags_v3, queries_v1, fields_v1, users_v4, files_v4, sequence_v1
# 33 - user columnConfigs
# 34 - stats_v2
# 35 - user spiviewFieldConfigs
# 36 - user action history
# 37 - add request body to history
# 50 - Moloch 1.0
# 51 - Upgrade for ES 6.x: sequence_v2, fields_v2, queries_v2, files_v5, users_v5, dstats_v3, stats_v3
# 52 - Hunt (packet search)
# 53 - add forcedExpression to history
# 54 - users_v6
# 55 - user hideStats, hideFiles, hidePcap, and disablePcapDownload
# 56 - notifiers
# 57 - hunt notifiers
# 58 - users message count and last used date
# 59 - tokens
# 60 - users time query limit
# 61 - shortcuts
# 62 - hunt error timestamp and node
# 63 - Upgrade for ES 7.x: sequence_v3, fields_v3, queries_v3, files_v6, users_v7, dstats_v4, stats_v4, hunts_v2
# 64 - lock shortcuts
# 65 - hunt unrunnable and failedSessionIds
# 66 - share hunts
# 67 - remove hunt info from matched sessions
# 68 - cron query enhancements
# 70 - reindex everything, ecs, sessions3
# 71 - user.roles, user.cont3xt
# 72 - save es query in history, hunt description
# 73 - hunt roles
# 74 - shortcut sharing with users/roles
# 75 - notifiers index
# 76 - views index
# 77 - cron sharing with roles and users
# 78 - added roleAssigners to users
# 79 - added parliament notifier flags to notifiers index and new parliament index
#      added editRoles to views, shortcuts, and queries
# 80 - added info field configs
# 81 - added files firstTimestamp, lastTimestamp, startTimestamp, finishTimestamp
# 82 - added configs
# 83 - added files sessionsStarted, sessionsPresent
# 84 - added shareables index
# 85 - added packetRange field to sessions
# 86 - added totpSecret field to users
# 87 - added dismissedHelpNotes field to users
# 88 - added interfaceOffsets to files
# 89 - added featherprint, featherprint_history, featherprint_alerts indices
# 90 - added disableCron field to users
# 91 - added detections_v1 weekly indices, system shortcuts, hideDetections and hideFeatherprint fields to users
# 92 - hunts and periodic queries can raise detections, live hunts
# 93 - removed featherprint_alerts, featherprint raises detections
# 94 - added clientCert to sessions

use HTTP::Request::Common;
use LWP::UserAgent;
use JSON;
use MIME::Base64;
use Data::Dumper;
use POSIX;
use IO::Compress::Gzip qw(gzip $GzipError);
use IO::Uncompress::Gunzip qw(gunzip $GunzipError);
use URI;
use strict;
use warnings;

my $VERSION = 94;
my $verbose = 0;
my $PREFIX = $ENV{ARKIME_default__prefix} || $ENV{ARKIME__prefix};
my $OLDPREFIX = "";
# Normalize an env-provided prefix the same way --prefix is normalized below
if (defined $PREFIX && $PREFIX ne "") {
    $PREFIX .= "_" if ($PREFIX !~ /_$/);
    $OLDPREFIX = $PREFIX;
}
my $SECURE = 1;
my $CLIENTCERT = "";
my $CLIENTKEY = "";
my $NOCHANGES = 0;
my $SHARDS = -1;
my $COMPRESSION;
my $REPLICAS = -1;
my $HISTORY = 13;
my $DETECTIONS = 13;
my $SEGMENTS = 1;
my $SEGMENTSMIN = -1;
my $NOOPTIMIZE = 0;
my $FULL = 0;
my $REVERSE = 0;
my $SHARDSPERNODE = 1;
my $ESTIMEOUT=60;
my $UPGRADEALLSESSIONS = 1;
my $DOHOTWARM = 0;
my $DOILM = 0;
my $DOISM = 0;
my $WARMAFTER = -1;
my $WARMKIND = "daily";
my $OPTIMIZEWARM = 0;
my $TYPE = "string";
my $SHAREROLES = "";
my $SHAREUSERS = "";
my $DESCRIPTION = "";
my $LOCKED = 0;
my $SYSTEM = 0;
my $GZ = 0;
my $REFRESH = 60;
my $ESAPIKEY = $ENV{ARKIME_default__elasticsearchAPIKey} || $ENV{ARKIME__elasticsearchAPIKey} || "";
my $USERPASS = $ENV{ARKIME_default__elasticsearchBasicAuth} || $ENV{ARKIME__elasticsearchBasicAuth} || "";
my $IFNEEDED = 0;
my @ADDROLE = ();
my @REMOVEROLE = ();
my @SETPERM = ();
my @UNSETPERM = ();
my $USEREGEX = 0;
my $DRYRUN = 0;

# Per-user layouts that shareables-import copies into the shareables index.
# Adding a new one is an entry here; nothing else needs to change.
my %SHAREABLE_IMPORTS = (
    "spiview" => {
        field => "spiviewFieldConfigs",
        type  => "spiviewLayout",
        data  => sub { return { fields => $_[0]->{fields} }; }
    },
    "sessionstable" => {
        field => "columnConfigs",
        type  => "sessionsTableLayout",
        data  => sub { return { columns => $_[0]->{columns}, order => $_[0]->{order} }; }
    },
    "sessionsinfofields" => {
        field => "infoFieldConfigs",
        type  => "sessionsInfoLayout",
        data  => sub { return { fields => $_[0]->{fields} }; }
    }
);

#use LWP::ConsoleLogger::Everywhere ();

################################################################################
sub MIN ($$) { return ($_[0] < $_[1]) ? $_[0] : $_[1]; }
sub MAX ($$) { return ($_[0] > $_[1]) ? $_[0] : $_[1]; }

sub commify {
    scalar reverse join ',',
    unpack '(A3)*',
    scalar reverse shift
}

################################################################################
sub logmsg
{
  local $| = 1;
  print (scalar localtime() . " ") if ($verbose > 0);
  print ("@_");
}
################################################################################
sub showHelp($)
{
    my ($str) = @_;
    print "\n", $str,"\n\n";
    print "$0 [Global Options] <ESHOST:ESPORT> <command> [<command arguments>]\n";
    print "\n";
    print "Global Options:\n";
    print "  -v                           - Verbose, multiple increases level\n";
    print "  --prefix <prefix>            - Prefix for OpenSearch/Elasticsearch index names\n";
    print "  --clientkey <keypath>        - Path to key for client authentication.  Must not have a passphrase.\n";
    print "  --clientcert <certpath>      - Path to cert for client authentication\n";
    print "  --insecure                   - Disable certificate verification, not needed for loopback\n";
    print "  -n                           - Make no db changes\n";
    print "  --timeout <timeout>          - Timeout in seconds for ES, default 60\n";
    print "  --esuser <user>[:<password>] - ES User and Password\n";
    print "  --esapikey <key>             - Same key as elasticsearchAPIKey in your Arkime config file\n";
    print "\n";
    print "General Commands:\n";
    print "  info                         - Information about the Arkime cluster\n";
    print "  repair                       - Try and repair a corrupted Arkime cluster\n";
    print "  init [<init opts>]           - Delete ALL previous OpenSearch/Elasticsearch Arkime data and create the mappings\n";
    print "    --shards <shards>          - Number of shards for sessions, default is the number of data nodes\n";
    print "    --replicas <num>           - Number of replicas for sessions, default 0\n";
    print "    --refresh <num>            - Number of seconds the sessions indices use for refresh interval, default 60\n";
    print "    --shardsPerNode <shards>   - Number of shards per node or use \"null\" to let OpenSearch/Elasticsearch decide, default shards*replicas/nodes\n";
    print "    --hotwarm                  - Set 'hot' for 'node.attr.molochtype' on new indices, warm on non sessions indices\n";
    print "    --ilm                      - Use ilm (Elasticsearch) to manage\n";
    print "    --ism                      - Use ism (OpenSearch) to manage\n";
    print "    --ifneeded                 - Only init or upgrade if needed, otherwise just exit\n";
    print "    --compression <mode>       - The compression codec\n";
    print "  wipe [<init opts>]           - Same as init, but leaves configs,users,queries,parliament indices untouched\n";
    print "  clean                        - Remove all Arkime indices\n";
    print "  upgrade [<init opts>]        - Upgrade Arkime's mappings from a previous version or use to change settings\n";
    print "  initorupgrade [<init opts>]  - Init a fresh cluster or upgrade an existing one, whichever applies (pair with --ifneeded)\n";
    print "  expire <type> <num> [<opts>] - Perform daily OpenSearch/Elasticsearch maintenance and optimize all indices, not needed with ILM\n";
    print "       type                    - Same as rotateIndex in ini file = hourly,hourlyN,daily,weekly,monthly\n";
    print "       num                     - Number of indices to keep\n";
    print "    --replicas <num>           - Number of replicas for older sessions indices, default 0\n";
    print "    --nooptimize               - Do not optimize session indices during this operation\n";
    print "    --history <num>            - Number of weeks of history to keep, default 13\n";
    print "    --detections <num>         - Number of weeks of detections to keep, default 13\n";
    print "    --segments <num>           - Number of segments to optimize sessions to, default 1\n";
    print "    --segmentsmin <num>        - Only optimize indices with at least <num> segments, default is <segments> \n";
    print "    --reverse                  - Optimize from most recent to oldest\n";
    print "    --shardsPerNode <shards>   - Number of shards per node or use \"null\" to let OpenSearch/Elasticsearch decide, default shards*replicas/nodes\n";
    print "    --warmafter <wafter>       - Set molochwarm on indices after <wafter> <type>\n";
    print "    --optimizewarm             - Only optimize warm green indices\n";
    print "  optimize                     - Optimize all Arkime indices in OpenSearch/Elasticsearch\n";
    print "    --segments <num>           - Number of segments to optimize sessions to, default 1\n";
    print "  optimize-admin               - Optimize only admin indices in OpenSearch/Elasticsearch, use with ILM\n";
    print "  set-shortcut <name> <userid> <file> [<opts>]\n";
    print "       name                    - Name of the shortcut (no special characters except '-' and '_')\n";
    print "       userid                  - UserId of the user to add the shortcut for\n";
    print "       file                    - File that includes a comma or newline separated list of values\n";
    print "    --type <type>              - Type of shortcut = string, ip, number, default is string\n";
    print "    --shareRoles <roles>       - Share to roles (comma separated list of roles)\n";
    print "    --shareUsers <users>       - Share to specific users (comma separated list of userIds)\n";
    print "    --description <description>- Description of the shortcut\n";
    print "    --locked                   - Whether the shortcut is locked and cannot be modified by the web interface\n";
    print "    --system                   - Make it a system shortcut, capture only uses system shortcuts\n";
    print "  shrink <index> <node> <num>  - Shrink a session index\n";
    print "      index                    - The session index to shrink\n";
    print "      node                     - The node to temporarily use for shrinking\n";
    print "      num                      - Number of shards to shrink to\n";
    print "    --shardsPerNode <shards>   - Number of shards per node or use \"null\" to let OpenSearch/Elasticsearch decide, default 1\n";
    print "  ilm <force> <delete>         - Create ILM profile for Elasticsearch\n";
    print "      force                    - Time in hours/days before (moving to warm) and force merge (number followed by h or d)\n";
    print "      delete                   - Time in hours/days before deleting index (number followed by h or d)\n";
    print "    --hotwarm                  - Set 'hot' for 'node.attr.molochtype' on new indices, warm on non sessions indices\n";
    print "    --segments <num>           - Number of segments to optimize sessions to, default 1\n";
    print "    --replicas <num>           - Number of replicas for older sessions indices, default 0\n";
    print "    --history <num>            - Number of weeks of history to keep, default 13\n";
    print "    --detections <num>         - Number of weeks of detections to keep, default 13\n";
    print "  ism <force> <delete>         - Create ISM profile for OpenSearch\n";
    print "     Same options as ilm command above\n";
    print "  reindex <src> [<dst>]        - Reindex OpenSearch/Elasticsearch indices\n";
    print "    --nopcap                   - Remove fields having to do with pcap files\n";
    print "  reindex-sessions2 <src> [<dst>] - Reindex sessions2 index(es) into ${PREFIX}sessions3, renaming fields to ECS\n";
    print "                                    <src> may be a single index or a wildcard like 'sessions2-*'\n";
    print "\n";
    print "User Commands:\n";
    print "  disable-users <days>         - Disable user accounts that have not been active\n";
    print "      days                     - Number of days of inactivity (integer)\n";
    print "  shareables-import <type>     - Copy per-user layouts into shareables, safe to run repeatedly.\n";
    print "                                 <type> is 'all' or one of: " . join(", ", sort keys %SHAREABLE_IMPORTS) . "\n";
    print "                                 Originals are left alone so Arkime 6 keeps working\n";
    print "                                 Only works when users are in Elasticsearch, not sqlite/lmdb/redis\n";
    print "                                 'upgrade' runs this for you, this is for re-running it later\n";
    print "    --dryrun                   - Print what would be copied without copying\n";
    print "      eg: db.pl <host:port> shareables-import spiview --dryrun\n";
    print "  users-update <pattern> <opts>- Bulk add/remove roles and set/unset fields on all users whose userId matches <pattern>\n";
    print "      pattern                  - Glob matched against userId, '*' and '?' supported, use '*' for all users\n";
    print "                                 Roles themselves are skipped unless <pattern> starts with 'role:'\n";
    print "    --addRole <role>           - Role to add, may be repeated\n";
    print "    --removeRole <role>        - Role to remove, may be repeated\n";
    print "    --set <field>=<value>      - Set a user field, may be repeated (eg --set packetSearch=true)\n";
    print "    --unset <field>            - Remove a user field so it falls back to any role value, may be repeated\n";
    print "                                 (--unset totpSecret resets a lost TOTP)\n";
    print "    --regex                    - Treat <pattern> as a regex instead of a glob\n";
    print "    --dryrun                   - Print what would change without changing anything\n";
    print "      eg: db.pl <host:port> users-update '*' --addRole mcpUser --dryrun\n";
    print "\n";
    print "Backup and Restore Commands:\n";
    print "  backup <basename> <opts>     - Backup everything but sessions/history; filenames created start with <basename>\n";
    print "    --gz                       - GZip the files\n";
    print "  restore <basename> [<opts>]  - Restore everything but sessions/history; filenames restored from start with <basename>\n";
    print "    --skipupgradeall           - Do not upgrade Sessions\n";
    print "  export <index> <basename>    - Save a single index into a file, filename starts with <basename>\n";
    print "  import <filename>            - Import single index from <filename>\n";
    print "  users-export <filename>      - Save the users info to <filename>\n";
    print "  users-import <filename>      - Load the users info from <filename>\n";
    print "\n";
    print "File Commands:\n";
    print "  mv <old fn> <new fn>         - Move a pcap file in the database (doesn't change disk)\n";
    print "  mv <node> <old prefix> <new> - For a node move files matching prefix to new prefix (doesn't change disk)\n";
    print "  rm <fn>                      - Remove a pcap file in the database (doesn't change disk)\n";
    print "  rm-missing <node>            - Remove from db any MISSING files on THIS machine for the named node\n";
    print "  add-missing <node> <dir>     - Add to db any MISSING files on THIS machine for named node and directory\n";
    print "  sync-files <nodes> <dirs>    - Add/Remove in db any MISSING files on THIS machine for named node(s) and directory(s), both comma separated\n";
    print "\n";
    print "Field Commands:\n";
    print "  field-list                   - List fields\n";
    print "  field-disable <exp>          - Disable a field from being indexed by capture\n";
    print "  field-enable <exp>           - Enable a field from being indexed by capture\n";
    print "  field-rm <exp>               - Remove the field definition, capture may re-add\n";
    print "\n";
    print "Node Commands:\n";
    print "  rm-node <node>               - Remove from db all data for node (doesn't change disk)\n";
    print "  add-alias <node> <hostname>  - Adds a hidden node that points to hostname\n";
    print "  hide-node <node>             - Hide node in stats display\n";
    print "  unhide-node <node>           - Unhide node in stats display\n";
    print "  show-nodes                   - Show the known nodes\n";
    print "\n";
    print "OpenSearch/Elasticsearch maintenance\n";
    print "  set-replicas <pat> <num>              - Set the number of replicas for index pattern\n";
    print "  set-shards-per-node <pat> <num>       - Set the number of shards per node for index pattern\n";
    print "  set-allocation-enable <mode>          - Set the allocation mode (all, primaries, new_primaries, none, null)\n";
    print "  allocate-empty <node> <index> <shard> - Allocate an empty shard on a node, DATA LOSS!\n";
    print "  unflood-stage <pat>                   - Mark index pattern as no longer flooded\n";
    exit 1;
}
################################################################################
sub waitFor
{
    my ($str, $help) = @_;

    print "Type \"$str\" to continue - $help?\n";
    while (1) {
        my $answer = <STDIN>;
        if (!defined $answer) {
            die "ERROR: No input available for '$help', stdin is closed or not a terminal.\n";
        }
        chomp $answer;
        last if ($answer eq $str);
        print "You didn't type \"$str\", for some reason you typed \"$answer\"\n";
    }
}
################################################################################
sub waitForRE
{
    my ($re, $help) = @_;

    print "$help\n";
    while (1) {
        my $answer = <STDIN>;
        if (!defined $answer) {
            die "ERROR: No input available for '$help', stdin is closed or not a terminal.\n";
        }
        chomp $answer;
        return $answer if ($answer =~ $re);
        print "$help\n";
    }
}
################################################################################
# Read a password without echoing it, making sure echo is turned back on even
# when we die while reading.
sub waitForPassword
{
    my ($help) = @_;

    system ("stty -echo 2> /dev/null");
    my $password = eval { waitForRE(qr/^.{6,}$/, $help) };
    my $error = $@;
    system ("stty echo 2> /dev/null");
    print "\n";
    die $error if ($error);
    return $password;
}

################################################################################
sub esIndexExists
{
    my ($index) = @_;
    logmsg "HEAD ${main::elasticsearch}/$index\n" if ($verbose > 2);
    my $response = $main::userAgent->head("${main::elasticsearch}/$index");
    logmsg "HEAD RESULT:", $response->code, "\n" if ($verbose > 3);
    return $response->code == 200;
}
################################################################################
sub uriEscape
{
    my ($str) = @_;
    $str =~ s/([^A-Za-z0-9\-_.~])/sprintf("%%%02X", ord($1))/ge;
    return $str;
}
################################################################################
sub esDocCount
{
    my ($index) = @_;
    my $cat = esGet("/_cat/indices/$index?format=json", 1);
    return (ref $cat eq "ARRAY" && @{$cat}) ? $cat->[0]->{'docs.count'} : "?";
}
################################################################################
# Replace the $name alias with a real index, using the mapping and settings of $real, the index it points to.
# $real is only deleted after esCopy verifies the copy.
sub esRecreateFromAlias
{
    my ($name, $real) = @_;

    my $mappings = esGet("/$real/_mapping")->{$real}->{mappings};
    my $settings = esGet("/$real/_settings?flat_settings=true")->{$real}->{settings};
    my %newSettings;
    foreach my $key ("index.number_of_shards", "index.number_of_replicas", "index.auto_expand_replicas", "index.priority") {
        $newSettings{$key} = $settings->{$key} if (defined $settings->{$key});
    }
    my @otherAliases = grep { $_ ne $name } keys %{esGet("/$real/_alias", 1)->{$real}->{aliases} // {}};

    esAlias("remove", $real, $name, 1);
    my $result = esPut("/$name?master_timeout=${ESTIMEOUT}s", to_json({settings => \%newSettings, mappings => $mappings}), 1);
    if (!$NOCHANGES && !$result->{acknowledged}) {
        esAlias("add", $real, $name, 1);
        die "ERROR - Couldn't create $name, put the alias back to $real: " . to_json($result) . "\n";
    }
    esCopy($real, $name);
    esAlias("add", $name, $_, 1) foreach (@otherAliases);
    esDelete("/$real", 1);
}
################################################################################
sub esCheckAlias
{
    my ($alias, $index) = @_;
    my $result = esGet("/_alias/$alias", 1);

    return (exists $result->{$index} && exists $result->{$index}->{aliases}->{$alias});
}
################################################################################
sub esGet
{
    my ($url, $dontcheck) = @_;
    logmsg "GET ${main::elasticsearch}$url\n" if ($verbose > 2);
    my $response = $main::userAgent->get("${main::elasticsearch}$url");
    if (($response->code == 500 && $ARGV[1] ne "init" && $ARGV[1] ne "shrink") || ($response->code != 200 && !$dontcheck)) {
      die "Couldn't GET '${main::elasticsearch}$url' the http status code is " . $response->code . " are you sure OpenSearch/Elasticsearch is running/reachable? Maybe have http/https switched? Error is => $response->{_msg}\n";
    }
    my $json = from_json($response->content);
    logmsg "GET RESULT:", Dumper($json), "\n" if ($verbose > 3 || $response->code == 401);
    return $json
}

################################################################################
sub esPost
{
    my ($url, $content, $dontcheck) = @_;

    if ($NOCHANGES && $url !~ /_search/) {
      logmsg "NOCHANGE: POST ${main::elasticsearch}$url\n";
      return;
    }

    logmsg "POST ${main::elasticsearch}$url\n" if ($verbose > 2);
    logmsg "POST DATA:", Dumper($content), "\n" if ($verbose > 3);
    my $response = $main::userAgent->post("${main::elasticsearch}$url", Content => $content, Content_Type => "application/json");
    if ($response->code == 500 || ($response->code != 200 && $response->code != 201 && !$dontcheck)) {
      return from_json("{}") if ($dontcheck == 2);

      logmsg "POST RESULT:", $response->content, "\n" if ($response->code == 401 || $verbose > 3 || ($verbose > 0 && int($response->code / 100) == 4));
      die "Couldn't POST ${main::elasticsearch}$url  the http status code is " . $response->code . " are you sure OpenSearch/Elasticsearch is running/reachable?";
    }

    my $json = from_json($response->content);
    logmsg "POST RESULT:", Dumper($json), "\n" if ($verbose > 3);
    return $json
}

################################################################################
# Update the mapping of an existing index. ES/OpenSearch reject the whole update
# if any field would change type, so drop those fields and retry so the index
# still gets every other new field.
sub esPutIndexMapping
{
    my ($index, $mapping) = @_;

    my $json = from_json($mapping);
    for (my $try = 0; $try < 10; $try++) {
        my $result = esPut("/$index/_mapping?master_timeout=${ESTIMEOUT}s", to_json($json), 1);
        return if (!defined $result || !defined $result->{error});

        my $reason = $result->{error}->{reason} // '';
        if ($reason !~ /mapper \[([^\]]+)\] cannot be changed from type \[([^\]]+)\] to \[([^\]]+)\]/) {
            logmsg "\nWARNING - $index mapping not updated: $reason\n";
            return;
        }
        my ($field, $oldType, $newType) = ($1, $2, $3);

        my @parts = split(/\./, $field);
        my $last = pop @parts;
        my $node = $json->{properties};
        foreach my $part (@parts) {
            $node = (defined $node && exists $node->{$part}) ? $node->{$part}->{properties} : undef;
        }
        if (!defined $node || !exists $node->{$last}) {
            logmsg "\nWARNING - $index mapping not updated: $reason\n";
            return;
        }
        delete $node->{$last};
        logmsg "\n$index keeps $field as $oldType, only new indices use $newType\n";
    }
    logmsg "\nWARNING - $index mapping not updated, too many type conflicts\n";
}
################################################################################
sub esPut
{
    my ($url, $content, $dontcheck) = @_;

    if ($NOCHANGES) {
      logmsg "NOCHANGE: PUT ${main::elasticsearch}$url\n";
      return;
    }

    logmsg "PUT ${main::elasticsearch}$url\n" if ($verbose > 2);
    logmsg "PUT DATA:", Dumper($content), "\n" if ($verbose > 3);
    my $response = $main::userAgent->request(HTTP::Request::Common::PUT("${main::elasticsearch}$url", Content => $content, Content_Type => "application/json"));
    if ($response->code != 200 && $response->code != 201 && !$dontcheck) {
      logmsg Dumper($response);
      die "Couldn't PUT ${main::elasticsearch}$url  the http status code is " . $response->code . " are you sure OpenSearch/Elasticsearch is running/reachable?\n" . $response->content;
    } elsif ($response->code == 500 && $dontcheck) {
      print "Ignoring following error\n";
      logmsg Dumper($response);
    }

    my $json = from_json($response->content);
    logmsg "PUT RESULT:", Dumper($json), "\n" if ($verbose > 3);
    return $json
}

################################################################################
sub esDelete
{
    my ($url, $dontcheck) = @_;

    if ($NOCHANGES) {
      logmsg "NOCHANGE: DELETE ${main::elasticsearch}$url\n";
      return;
    }

    logmsg "DELETE ${main::elasticsearch}$url\n" if ($verbose > 2);
    my $response = $main::userAgent->request(HTTP::Request::Common::_simple_req("DELETE", "${main::elasticsearch}$url"));
    if ($response->code == 500 || ($response->code != 200 && !$dontcheck)) {
      die "Couldn't DELETE ${main::elasticsearch}$url  the http status code is " . $response->code . " are you sure OpenSearch/Elasticsearch is running/reachable?";
    }
    my $json = from_json($response->content);
    return $json
}
################################################################################
sub esDeleteIndices
{
    my ($indices, $dontcheck) = @_;

    my @items = split /,/, $indices;

    # Delete 100 items at a time because OS/ES has a url length limit
    for (my $i = 0; $i < @items; $i += 100) {
        my $max = $i+99 < $#items ? $i+99 : $#items;
        my @chunk = @items[$i .. $max];
        my $str = join ',', @chunk;
        esDelete("/$str", $dontcheck);
    }
}

################################################################################
sub esCopy
{
    my ($srci, $dsti) = @_;

    my $status = esGet("/${srci}/_refresh", 1);
    $main::userAgent->timeout(7200);

    $status = esGet("/_stats/docs", 1);
    if ($status->{indices}->{$srci}->{primaries}->{docs}->{count} == 0) {
        logmsg "No documents to copy from $srci to $dsti\n";
        return;
    }

    logmsg "Copying " . $status->{indices}->{$srci}->{primaries}->{docs}->{count} . " elements from $srci to $dsti\n";

    esPost("/_reindex?timeout=7200s", to_json({"source" => {"index" => $srci}, "dest" => {"index" => $dsti, "version_type" => "external"}, "conflicts" => "proceed"}));

    esGet("/${dsti}/_refresh", 1);
    $status = esGet("/_stats/docs", 1);
    if ($status->{indices}->{$srci}->{primaries}->{docs}->{count} > $status->{indices}->{$dsti}->{primaries}->{docs}->{count}) {
        logmsg $status->{indices}->{$srci}->{primaries}->{docs}->{count}, " > ",  $status->{indices}->{$dsti}->{primaries}->{docs}->{count}, "\n";
        die "\nERROR - Copy failed from $srci to $dsti, you will probably need to delete $dsti and run upgrade again.  Make sure to not change the index while upgrading.\n\n";
    }

    logmsg "\n";
    $main::userAgent->timeout($ESTIMEOUT + 5);
}
################################################################################
sub esScroll
{
    my ($index, $query) = @_;

    my @hits = ();

    my $id = "";
    while (1) {
        if ($verbose > 0) {
            local $| = 1;
            print ".";
        }
        my $url;
        if ($id eq "") {
            $url = "/$index/_search?scroll=10m&size=500";
        } else {
            $url = "/_search/scroll?scroll=10m&scroll_id=$id";
            $query = "";
        }


        my $incoming = esPost($url, $query, 1);
        die Dumper($incoming) if (! exists $incoming->{hits});
        last if (@{$incoming->{hits}->{hits}} == 0);

        push(@hits, @{$incoming->{hits}->{hits}});

        $id = $incoming->{_scroll_id};
    }
    return \@hits;
}
################################################################################
# Send a _bulk NDJSON body and return the number of failed items.  Used by the
# reindex-sessions2 command.
sub esBulkSessions2
{
    my ($body) = @_;

    return 0 if ($body eq "");

    if ($NOCHANGES) {
        logmsg "NOCHANGE: POST ${main::elasticsearch}/_bulk\n";
        return 0;
    }

    logmsg "POST ${main::elasticsearch}/_bulk\n" if ($verbose > 2);
    my $response = $main::userAgent->post("${main::elasticsearch}/_bulk", Content => $body, Content_Type => "application/x-ndjson");
    if ($response->code != 200) {
        logmsg "ERROR - _bulk failed with http status code " . $response->code . "\n";
        logmsg $response->content, "\n" if ($verbose > 0);
        return 1;
    }

    my $json = from_json($response->content);
    my $errors = 0;
    if ($json->{errors}) {
        foreach my $item (@{$json->{items}}) {
            my $status = $item->{index}->{status} // 200;
            if ($status >= 300) {
                $errors++;
                logmsg "ERROR - _bulk item: " . to_json($item->{index}->{error}) . "\n" if ($verbose > 0);
            }
        }
    }
    return $errors;
}
################################################################################
# Send a _bulk NDJSON body and return the number of failed items.  _bulk returns
# a 200 even when every item was rejected, so the http status isn't enough.
sub esBulk
{
    my ($body, $what) = @_;

    my $json = esPost("/_bulk", $body);
    return 0 if (!defined $json || !$json->{errors});

    my $errors = 0;
    foreach my $item (@{$json->{items}}) {
        my $action = (values %{$item})[0];
        next if (($action->{status} // 200) < 300);
        $errors++;
        logmsg "ERROR - $what: " . to_json($action->{error} // {}) . "\n" if ($errors <= 10);
    }

    logmsg "ERROR - $what: $errors of " . scalar(@{$json->{items}}) . " items failed\n" if ($errors > 0);
    return $errors;
}
################################################################################
# Look up files by exact name.  files.name is a keyword so a term query is an
# exact match, unlike q=name: which treats the name as a lucene query.
sub esFilesByName
{
    my ($name) = @_;

    my $results = esPost("/${PREFIX}files/_search", to_json({"size" => 10000, "query" => {"term" => {"name" => $name}}}), 0);
    return $results->{hits}->{hits};
}
################################################################################
sub esAlias
{
    my ($cmd, $index, $alias, $dontaddprefix) = @_;
    logmsg "Alias cmd $cmd from $index to alias $alias\n" if ($verbose > 0);
    if (!$dontaddprefix){ # append PREFIX
        esPost("/_aliases?master_timeout=${ESTIMEOUT}s", qq({ "actions": [ { "${cmd}": { "index": "${PREFIX}${index}", "alias" : "${PREFIX}${alias}" } } ] }), 1);
    } else { # do not append PREFIX
        esPost("/_aliases?master_timeout=${ESTIMEOUT}s", qq({ "actions": [ { "${cmd}": { "index": "${index}", "alias" : "${alias}" } } ] }), 1);
    }
}

################################################################################
sub esWaitForNoTask
{
    my ($str) = @_;
    while (1) {
        logmsg "GET ${main::elasticsearch}/_cat/tasks\n" if ($verbose > 1);
        my $response = $main::userAgent->get("${main::elasticsearch}/_cat/tasks");
        if ($response->code != 200) {
            sleep(30);
        }

        return 1 if (index ($response->content, $str) == -1);
        sleep 20;
    }
}
################################################################################
sub esForceMerge
{
    my ($index, $segments, $dowait) = @_;
    esWaitForNoTask("forcemerge") if ($dowait);
    esPost("/$index/_forcemerge?max_num_segments=$segments", "", 2);
    esWaitForNoTask("forcemerge") if ($dowait);
}
################################################################################
sub esMatchingIndices
{
    my $indices = esGet("/_cat/indices/$_[0]?format=json", 1);
    return "" if (ref ($indices) ne "ARRAY");
    my %indices = map { $_->{index} => $_ } @{$indices};
    return join(",", keys (%indices));
}

################################################################################
sub sequenceCreate
{
    my $settings = '
{
  "settings": {
    "index.priority": 100,
    "number_of_shards": 1,
    "number_of_replicas": 0,
    "auto_expand_replicas": "0-3"
  }
}';

    logmsg "Creating sequence_v30 index\n" if ($verbose > 0);
    esPut("/${PREFIX}sequence_v30?master_timeout=${ESTIMEOUT}s", $settings, 1);
    esAlias("add", "sequence_v30", "sequence");
    sequenceUpdate();
}

################################################################################
sub sequenceUpdate
{
    my $mapping = '
{
  "_source" : { "enabled": "false" },
  "enabled" : "false"
}';

    logmsg "Setting sequence_v30 mapping\n" if ($verbose > 0);
    esPut("/${PREFIX}sequence_v30/_mapping?master_timeout=${ESTIMEOUT}s", $mapping);
}
################################################################################
sub sequenceUpgrade
{

    if (esCheckAlias("${PREFIX}sequence", "${PREFIX}sequence_v30") && esIndexExists("${PREFIX}sequence_v30")) {
        logmsg ("SKIPPING - ${PREFIX}sequence already points to ${PREFIX}sequence_v30\n");
        return;
    }

    $main::userAgent->timeout(7200);
    sequenceCreate();
    esAlias("remove", "sequence_v3", "sequence");
    my $results = esGet("/${OLDPREFIX}sequence_v3/_search?version=true&size=10000&rest_total_hits_as_int=true", 0);

    logmsg "Copying " . $results->{hits}->{total} . " elements from ${OLDPREFIX}sequence_v3 to ${PREFIX}sequence_v30\n";

    return if ($results->{hits}->{total} == 0);

    foreach my $hit (@{$results->{hits}->{hits}}) {
        if ($hit->{_id} =~ /^fn-/) {
            esPost("/${PREFIX}sequence_v30/_doc/$hit->{_id}?timeout=${ESTIMEOUT}s&version_type=external&version=$hit->{_version}", "{}", 1);
        }
    }
    esDelete("/${OLDPREFIX}sequence_v3");
    $main::userAgent->timeout($ESTIMEOUT + 5);
}
################################################################################
sub filesCreate
{
    my $settings = '
{
  "settings": {
    "index.priority": 80,
    "number_of_shards": 2,
    "number_of_replicas": 0,
    "auto_expand_replicas": "0-3"
  }
}';

    logmsg "Creating files_v30 index\n" if ($verbose > 0);
    esPut("/${PREFIX}files_v30?master_timeout=${ESTIMEOUT}s", $settings);
    esAlias("add", "files_v30", "files");
    filesUpdate();
}
################################################################################
sub filesUpdate
{
    my $mapping = '
{
  "_source": {"enabled": "true"},
  "dynamic": "true",
  "dynamic_templates": [
    {
      "any": {
        "match": "*",
        "mapping": {
          "index": false
        }
      }
    }
  ],
  "properties": {
    "startTimestamp": {
      "type": "date"
    },
    "finishTimestamp": {
      "type": "date"
    },
    "firstTimestamp": {
      "type": "date"
    },
    "lastTimestamp": {
      "type": "date"
    },
    "num": {
      "type": "long"
    },
    "node": {
      "type": "keyword"
    },
    "first": {
      "type": "long"
    },
    "name": {
      "type": "keyword"
    },
    "filesize": {
      "type": "long"
    },
    "locked": {
      "type": "short"
    },
    "last": {
      "type": "long"
    },
    "sessionsStarted": {
      "type": "long"
    },
    "sessionsPresent": {
      "type": "long"
    },
    "interfaceOffsets": {
      "type": "long",
      "index": false
    }
  }
}';

    logmsg "Setting files_v30 mapping\n" if ($verbose > 0);
    esPut("/${PREFIX}files_v30/_mapping?master_timeout=${ESTIMEOUT}s", $mapping);
}
################################################################################
sub statsCreate
{
    my $settings = '
{
  "settings": {
    "index.priority": 70,
    "number_of_shards": 1,
    "number_of_replicas": 0,
    "auto_expand_replicas": "0-3"
  }
}';

    logmsg "Creating stats index\n" if ($verbose > 0);
    esPut("/${PREFIX}stats_v30?master_timeout=${ESTIMEOUT}s", $settings);
    esAlias("add", "stats_v30", "stats");
    statsUpdate();
}

################################################################################
sub statsUpdate
{
my $mapping = '
{
  "_source": {"enabled": "true"},
  "dynamic": "true",
  "dynamic_templates": [
    {
      "numeric": {
        "match_mapping_type": "long",
        "mapping": {
          "type": "long"
        }
      }
    }
  ],
  "properties": {
    "hostname": {
      "type": "keyword"
    },
    "nodeName": {
      "type": "keyword"
    },
    "currentTime": {
      "type": "date",
      "format": "epoch_second"
    }
  }
}';

    logmsg "Setting stats mapping\n" if ($verbose > 0);
    esPut("/${PREFIX}stats_v30/_mapping?master_timeout=${ESTIMEOUT}s&pretty", $mapping, 1);
}
################################################################################
sub dstatsCreate
{
    my $settings = '
{
  "settings": {
    "index.priority": 50,
    "number_of_shards": 2,
    "number_of_replicas": 0,
    "auto_expand_replicas": "0-3"
  }
}';

    logmsg "Creating dstats_v30 index\n" if ($verbose > 0);
    esPut("/${PREFIX}dstats_v30?master_timeout=${ESTIMEOUT}s", $settings);
    esAlias("add", "dstats_v30", "dstats");
    dstatsUpdate();
}

################################################################################
sub dstatsUpdate
{
my $mapping = '
{
  "_source": {"enabled": "true"},
  "dynamic": "true",
  "dynamic_templates": [
    {
      "numeric": {
        "match_mapping_type": "long",
        "mapping": {
          "type": "long",
          "index": false
        }
      }
    },
    {
      "noindex": {
        "match": "*",
        "mapping": {
          "index": false
        }
      }
    }
  ],
  "properties": {
    "nodeName": {
      "type": "keyword"
    },
    "interval": {
      "type": "short"
    },
    "currentTime": {
      "type": "date",
      "format": "epoch_second"
    }
  }
}';

    logmsg "Setting dstats_v30 mapping\n" if ($verbose > 0);
    esPut("/${PREFIX}dstats_v30/_mapping?master_timeout=${ESTIMEOUT}s&pretty", $mapping, 1);
}
################################################################################
sub fieldsCreate
{
    my $settings = '
{
  "settings": {
    "index.priority": 90,
    "number_of_shards": 1,
    "number_of_replicas": 0,
    "auto_expand_replicas": "0-3"
  }
}';

    logmsg "Creating fields index\n" if ($verbose > 0);
    esPut("/${PREFIX}fields_v30?master_timeout=${ESTIMEOUT}s", $settings);
    esAlias("add", "fields_v30", "fields");
    fieldsUpdate();
}
################################################################################
my $BASEFIELDS;
sub loadBaseFields
{
    # Next to db.pl, FindBin isn't installed everywhere
    my ($dir) = __FILE__ =~ m{^(.*)/} ? $1 : '.';
    open(my $fh, "<", "$dir/fields.json") or die "cannot open < $dir/fields.json: $!";
    $BASEFIELDS = from_json(do { local $/; <$fh> });
    close($fh);
}
################################################################################
sub fieldsUpdate
{
    my $mapping = '
{
  "_source": {"enabled": "true"},
  "dynamic_templates": [
    {
      "string_template": {
        "match_mapping_type": "string",
        "mapping": {
          "type": "keyword"
        }
      }
    }
  ]
}';

    logmsg "Setting fields_v30 mapping\n" if ($verbose > 0);
    esPut("/${PREFIX}fields_v30/_mapping?master_timeout=${ESTIMEOUT}s", $mapping);

    # recreate-fields and repair-old get here without the startup load
    loadBaseFields() unless (defined $BASEFIELDS);
    # Sorted keys so every run writes the same doc, capture compares them
    my $json = JSON->new->canonical;
    foreach my $field (sort keys %{$BASEFIELDS}) {
        esPost("/${PREFIX}fields_v30/_doc/$field?timeout=${ESTIMEOUT}s", $json->encode($BASEFIELDS->{$field}));
    }
    ecsFieldsUpdate();
}
################################################################################
sub fields82Fix
{
    esPost("/${PREFIX}fields/_update/host.dns.all", '{"doc":{"regex": "^host\\\\.dns(?:(?!\\\\.(cnt|all|tokens)$).)*$"}}', 1);
    esDelete("/${PREFIX}fields/_doc/snmp.error", 1);
}

################################################################################
sub queriesCreate
{
    my $settings = '
{
  "settings": {
    "index.priority": 40,
    "number_of_shards": 1,
    "number_of_replicas": 0,
    "auto_expand_replicas": "0-3"
  }
}';

    logmsg "Creating queries index\n" if ($verbose > 0);
    esPut("/${PREFIX}queries_v30?master_timeout=${ESTIMEOUT}s", $settings);
    queriesUpdate();
}
################################################################################
sub queriesUpdate
{
    my $mapping = '
{
  "_source": {"enabled": "true"},
  "dynamic": "strict",
  "properties": {
    "name": {
      "type": "keyword"
    },
    "enabled": {
      "type": "boolean"
    },
    "lpValue": {
      "type": "long"
    },
    "lastRun": {
      "type": "date"
    },
    "count": {
      "type": "long"
    },
    "lastCount": {
      "type": "long"
    },
    "query": {
      "type": "keyword"
    },
    "action": {
      "type": "keyword"
    },
    "creator": {
      "type": "keyword"
    },
    "tags": {
      "type": "keyword"
    },
    "notifier": {
      "type": "keyword"
    },
    "lastNotified": {
      "type": "date"
    },
    "lastNotifiedCount": {
      "type": "long"
    },
    "description": {
      "type": "keyword"
    },
    "created": {
      "type": "date"
    },
    "lastToggled": {
      "type": "date"
    },
    "lastToggledBy": {
      "type": "keyword"
    },
    "roles": {
      "type": "keyword"
    },
    "editRoles": {
      "type": "keyword"
    },
    "users": {
      "type": "keyword"
    },
    "detection": {
      "properties": {
        "enabled": {"type": "boolean"},
        "name": {"type": "keyword"},
        "severity": {"type": "keyword"},
        "category": {"type": "keyword"},
        "ruleset": {"type": "keyword"},
        "message": {"type": "keyword"},
        "reference": {"type": "keyword"},
        "cve": {"type": "keyword"},
        "mitre": {"type": "keyword"},
        "scope": {"type": "keyword"},
        "window": {"type": "integer"}
      }
    }
  }
}';

    logmsg "Setting queries mapping\n" if ($verbose > 0);
    esPut("/${PREFIX}queries_v30/_mapping?master_timeout=${ESTIMEOUT}s&pretty", $mapping);
    esAlias("add", "queries_v30", "queries");
}

################################################################################
my %ECSMAP;
my %ECSPROP;

sub addECSMap
{
  my ($exp, $db, $fieldECS) = @_;

  $ECSMAP{$exp}->{fieldECS} = $fieldECS if ($exp ne 'null');
  $ECSPROP{$fieldECS}->{path} = $db;
  $ECSPROP{$fieldECS}->{type} = "alias";
}

addECSMap("country.dst", "dstGEO", "destination.geo.country_iso_code");
addECSMap("asn.dst", "dstASN", "destination.as.full");
addECSMap("bytes.dst", "dstBytes", "destination.bytes");
addECSMap("databytes.dst", "dstDataBytes", "server.bytes");
addECSMap("packets.dst", "dstPackets", "destination.packets");
addECSMap("ip.dst", "dstIp", "destination.ip");
addECSMap("port.dst", "dstPort", "destination.port");
addECSMap("mac.dst", "dstMac", "destination.mac");
addECSMap("null", "dstMacCnt", "destination.mac-cnt");

addECSMap("country.src", "srcGEO", "source.geo.country_iso_code");
addECSMap("asn.src", "srcASN", "source.as.full");
addECSMap("bytes.src", "srcBytes", "source.bytes");
addECSMap("databytes.src", "srcDataBytes", "client.bytes");
addECSMap("packets.src", "srcPackets", "source.packets");
addECSMap("ip.src", "srcIp", "source.ip");
addECSMap("port.src", "srcPort", "source.port");
addECSMap("mac.src", "srcMac", "source.mac");
addECSMap("null", "srcMacCnt", "source.mac-cnt");


addECSMap("communityId", "communityId", "network.community_id");
addECSMap("bytes", "totBytes", "network.bytes");
addECSMap("packets", "totPackets", "network.packets");
addECSMap("vlan", "vlan", "network.vlan.id");
addECSMap('null', "vlanCnt", "network.vlan.id-cnt");

addECSMap('null', "timestamp", "\@timestamp");
################################################################################

sub ecsFieldsUpdate
{
    foreach my $key (keys (%ECSMAP)) {
        # fields_v30 like fieldsUpdate, the fields alias can point to two indices during repair
        esPost("/${PREFIX}fields_v30/_update/$key", qq({"doc":{"fieldECS": "$ECSMAP{$key}->{fieldECS}"}}), 1);
    }

    #print '{"properties":' . to_json(\%ECSPROP) . "}\n";
    foreach my $key (keys (%ECSPROP)) {
        esPut("/${OLDPREFIX}sessions2-*/_mapping", qq({"properties": {"$key":) .  to_json($ECSPROP{$key}) . qq(}}), 1);
    }
}

################################################################################
# Set a possibly nested (dot separated) field in $doc to $value, creating any
# intermediate hashes.  e.g. "source.geo.country_iso_code" => {source => {geo => {...}}}
sub sessions2to3SetNested
{
    my ($doc, $path, $value) = @_;
    my @parts = split(/\./, $path);
    my $leaf = pop @parts;
    my $ref = $doc;
    foreach my $part (@parts) {
        $ref->{$part} = {} if (ref ($ref->{$part}) ne "HASH");
        $ref = $ref->{$part};
    }
    $ref->{$leaf} = $value;
}

################################################################################
# Transform a single sessions2 _source doc (flat Arkime fields) into a
# sessions3 _source doc (ECS nested fields).  Only the fields in the rename map
# move, everything else (http.*, dns.*, node, packetPos, ...) is left as is.
sub sessions2to3Doc
{
    my ($src, $map) = @_;

    foreach my $v2 (keys (%{$map})) {
        next if (!exists $src->{$v2});
        my $value = delete $src->{$v2};
        my $v3 = $map->{$v2};

        # sessions2 stored ASN as a single "AS<num> <org>" string, sessions3
        # splits it into as.number (long), as.full (string), and
        # as.organization.name.
        if (($v2 eq "srcASN" || $v2 eq "dstASN") && !ref ($value) && $value =~ /^AS(\d+)\s*(.*)$/) {
            my ($num, $org) = ($1, $2);
            my $base = $v3;
            $base =~ s/\.full$//;
            sessions2to3SetNested($src, "$base.number", $num + 0);
            sessions2to3SetNested($src, "$base.full", $value);
            sessions2to3SetNested($src, "$base.organization.name", $org) if ($org ne "");
            next;
        }

        sessions2to3SetNested($src, $v3, $value);
    }

    return $src;
}

################################################################################

sub sessions3ECSTemplate
{
# Modified version of https://raw.githubusercontent.com/elastic/ecs/1.10/generated/elasticsearch/7/template.json
# 1) change index_patterns
# 2) Delete cloud,dns,http,tls,user,data_stream
# 3) Add source.as.full, destination.as.full, source.mac-cnt, destination.mac-cnt, network.vlan.id-cnt
my $template = qq(
{
  "index_patterns": "${PREFIX}sessions3-*",
  "mappings": {
    "_meta": {
      "version": "1.10.0"
    },
    "date_detection": false,
    "dynamic_templates": [
      {
        "strings_as_keyword": {
          "mapping": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "match_mapping_type": "string"
        }
      }
    ],
    "properties": {
      "\@timestamp": {
        "type": "date"
      },
      "agent": {
        "properties": {
          "build": {
            "properties": {
              "original": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "ephemeral_id": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "id": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "name": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "type": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "version": {
            "ignore_above": 1024,
            "type": "keyword"
          }
        }
      },
      "client": {
        "properties": {
          "address": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "as": {
            "properties": {
              "number": {
                "type": "long"
              },
              "organization": {
                "properties": {
                  "name": {
                    "fields": {
                      "text": {
                        "norms": false,
                        "type": "text"
                      }
                    },
                    "ignore_above": 1024,
                    "type": "keyword"
                  }
                }
              }
            }
          },
          "bytes": {
            "type": "long"
          },
          "domain": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "geo": {
            "properties": {
              "city_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "continent_code": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "continent_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "country_iso_code": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "country_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "location": {
                "type": "geo_point"
              },
              "name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "postal_code": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "region_iso_code": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "region_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "timezone": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "ip": {
            "type": "ip"
          },
          "mac": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "nat": {
            "properties": {
              "ip": {
                "type": "ip"
              },
              "port": {
                "type": "long"
              }
            }
          },
          "packets": {
            "type": "long"
          },
          "port": {
            "type": "long"
          },
          "registered_domain": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "subdomain": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "top_level_domain": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "user": {
            "properties": {
              "domain": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "email": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "full_name": {
                "fields": {
                  "text": {
                    "norms": false,
                    "type": "text"
                  }
                },
                "ignore_above": 1024,
                "type": "keyword"
              },
              "group": {
                "properties": {
                  "domain": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "id": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "name": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  }
                }
              },
              "hash": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "id": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "name": {
                "fields": {
                  "text": {
                    "norms": false,
                    "type": "text"
                  }
                },
                "ignore_above": 1024,
                "type": "keyword"
              },
              "roles": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          }
        }
      },
      "container": {
        "properties": {
          "id": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "image": {
            "properties": {
              "name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "tag": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "labels": {
            "type": "object"
          },
          "name": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "runtime": {
            "ignore_above": 1024,
            "type": "keyword"
          }
        }
      },
      "destination": {
        "properties": {
          "address": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "as": {
            "properties": {
              "full" : {
                "type" : "keyword"
              },
              "number": {
                "type": "long"
              },
              "organization": {
                "properties": {
                  "name": {
                    "fields": {
                      "text": {
                        "norms": false,
                        "type": "text"
                      }
                    },
                    "ignore_above": 1024,
                    "type": "keyword"
                  }
                }
              }
            }
          },
          "bytes": {
            "type": "long"
          },
          "domain": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "geo": {
            "properties": {
              "city_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "continent_code": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "continent_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "country_iso_code": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "country_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "location": {
                "type": "geo_point"
              },
              "name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "postal_code": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "region_iso_code": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "region_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "timezone": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "ip": {
            "type": "ip"
          },
          "mac": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "mac-cnt" : {
            "type" : "long"
          },
          "nat": {
            "properties": {
              "ip": {
                "type": "ip"
              },
              "port": {
                "type": "long"
              }
            }
          },
          "packets": {
            "type": "long"
          },
          "port": {
            "type": "long"
          },
          "registered_domain": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "subdomain": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "top_level_domain": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "user": {
            "properties": {
              "domain": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "email": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "full_name": {
                "fields": {
                  "text": {
                    "norms": false,
                    "type": "text"
                  }
                },
                "ignore_above": 1024,
                "type": "keyword"
              },
              "group": {
                "properties": {
                  "domain": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "id": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "name": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  }
                }
              },
              "hash": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "id": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "name": {
                "fields": {
                  "text": {
                    "norms": false,
                    "type": "text"
                  }
                },
                "ignore_above": 1024,
                "type": "keyword"
              },
              "roles": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          }
        }
      },
      "dll": {
        "properties": {
          "code_signature": {
            "properties": {
              "exists": {
                "type": "boolean"
              },
              "signing_id": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "status": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "subject_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "team_id": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "trusted": {
                "type": "boolean"
              },
              "valid": {
                "type": "boolean"
              }
            }
          },
          "hash": {
            "properties": {
              "md5": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "sha1": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "sha256": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "sha512": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "ssdeep": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "name": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "path": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "pe": {
            "properties": {
              "architecture": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "company": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "description": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "file_version": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "imphash": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "original_file_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "product": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          }
        }
      },
      "ecs": {
        "properties": {
          "version": {
            "ignore_above": 1024,
            "type": "keyword"
          }
        }
      },
      "error": {
        "properties": {
          "code": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "id": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "message": {
            "norms": false,
            "type": "text"
          },
          "stack_trace": {
            "doc_values": false,
            "fields": {
              "text": {
                "norms": false,
                "type": "text"
              }
            },
            "ignore_above": 1024,
            "index": false,
            "type": "keyword"
          },
          "type": {
            "ignore_above": 1024,
            "type": "keyword"
          }
        }
      },
      "event": {
        "properties": {
          "action": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "category": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "code": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "created": {
            "type": "date"
          },
          "dataset": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "duration": {
            "type": "long"
          },
          "end": {
            "type": "date"
          },
          "hash": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "id": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "ingested": {
            "type": "date"
          },
          "kind": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "module": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "original": {
            "doc_values": false,
            "ignore_above": 1024,
            "index": false,
            "type": "keyword"
          },
          "outcome": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "provider": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "reason": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "reference": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "risk_score": {
            "type": "float"
          },
          "risk_score_norm": {
            "type": "float"
          },
          "sequence": {
            "type": "long"
          },
          "severity": {
            "type": "long"
          },
          "start": {
            "type": "date"
          },
          "timezone": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "type": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "url": {
            "ignore_above": 1024,
            "type": "keyword"
          }
        }
      },
      "file": {
        "properties": {
          "accessed": {
            "type": "date"
          },
          "attributes": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "code_signature": {
            "properties": {
              "exists": {
                "type": "boolean"
              },
              "signing_id": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "status": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "subject_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "team_id": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "trusted": {
                "type": "boolean"
              },
              "valid": {
                "type": "boolean"
              }
            }
          },
          "created": {
            "type": "date"
          },
          "ctime": {
            "type": "date"
          },
          "device": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "directory": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "drive_letter": {
            "ignore_above": 1,
            "type": "keyword"
          },
          "extension": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "gid": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "group": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "hash": {
            "properties": {
              "md5": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "sha1": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "sha256": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "sha512": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "ssdeep": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "inode": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "mime_type": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "mode": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "mtime": {
            "type": "date"
          },
          "name": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "owner": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "path": {
            "fields": {
              "text": {
                "norms": false,
                "type": "text"
              }
            },
            "ignore_above": 1024,
            "type": "keyword"
          },
          "pe": {
            "properties": {
              "architecture": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "company": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "description": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "file_version": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "imphash": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "original_file_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "product": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "size": {
            "type": "long"
          },
          "target_path": {
            "fields": {
              "text": {
                "norms": false,
                "type": "text"
              }
            },
            "ignore_above": 1024,
            "type": "keyword"
          },
          "type": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "uid": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "x509": {
            "properties": {
              "alternative_names": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "issuer": {
                "properties": {
                  "common_name": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "country": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "distinguished_name": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "locality": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "organization": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "organizational_unit": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "state_or_province": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  }
                }
              },
              "not_after": {
                "type": "date"
              },
              "not_before": {
                "type": "date"
              },
              "public_key_algorithm": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "public_key_curve": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "public_key_exponent": {
                "doc_values": false,
                "index": false,
                "type": "long"
              },
              "public_key_size": {
                "type": "long"
              },
              "serial_number": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "signature_algorithm": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "subject": {
                "properties": {
                  "common_name": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "country": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "distinguished_name": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "locality": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "organization": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "organizational_unit": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "state_or_province": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  }
                }
              },
              "version_number": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          }
        }
      },
      "group": {
        "properties": {
          "domain": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "id": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "name": {
            "ignore_above": 1024,
            "type": "keyword"
          }
        }
      },
      "host": {
        "properties": {
          "architecture": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "cpu": {
            "properties": {
              "usage": {
                "scaling_factor": 1000,
                "type": "scaled_float"
              }
            }
          },
          "disk": {
            "properties": {
              "read": {
                "properties": {
                  "bytes": {
                    "type": "long"
                  }
                }
              },
              "write": {
                "properties": {
                  "bytes": {
                    "type": "long"
                  }
                }
              }
            }
          },
          "domain": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "geo": {
            "properties": {
              "city_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "continent_code": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "continent_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "country_iso_code": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "country_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "location": {
                "type": "geo_point"
              },
              "name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "postal_code": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "region_iso_code": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "region_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "timezone": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "hostname": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "id": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "ip": {
            "type": "ip"
          },
          "mac": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "name": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "network": {
            "properties": {
              "egress": {
                "properties": {
                  "bytes": {
                    "type": "long"
                  },
                  "packets": {
                    "type": "long"
                  }
                }
              },
              "ingress": {
                "properties": {
                  "bytes": {
                    "type": "long"
                  },
                  "packets": {
                    "type": "long"
                  }
                }
              }
            }
          },
          "os": {
            "properties": {
              "family": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "full": {
                "fields": {
                  "text": {
                    "norms": false,
                    "type": "text"
                  }
                },
                "ignore_above": 1024,
                "type": "keyword"
              },
              "kernel": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "name": {
                "fields": {
                  "text": {
                    "norms": false,
                    "type": "text"
                  }
                },
                "ignore_above": 1024,
                "type": "keyword"
              },
              "platform": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "type": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "version": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "type": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "uptime": {
            "type": "long"
          },
          "user": {
            "properties": {
              "domain": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "email": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "full_name": {
                "fields": {
                  "text": {
                    "norms": false,
                    "type": "text"
                  }
                },
                "ignore_above": 1024,
                "type": "keyword"
              },
              "group": {
                "properties": {
                  "domain": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "id": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "name": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  }
                }
              },
              "hash": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "id": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "name": {
                "fields": {
                  "text": {
                    "norms": false,
                    "type": "text"
                  }
                },
                "ignore_above": 1024,
                "type": "keyword"
              },
              "roles": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          }
        }
      },
      "labels": {
        "type": "object"
      },
      "log": {
        "properties": {
          "file": {
            "properties": {
              "path": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "level": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "logger": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "origin": {
            "properties": {
              "file": {
                "properties": {
                  "line": {
                    "type": "integer"
                  },
                  "name": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  }
                }
              },
              "function": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "original": {
            "doc_values": false,
            "ignore_above": 1024,
            "index": false,
            "type": "keyword"
          },
          "syslog": {
            "properties": {
              "facility": {
                "properties": {
                  "code": {
                    "type": "long"
                  },
                  "name": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  }
                }
              },
              "priority": {
                "type": "long"
              },
              "severity": {
                "properties": {
                  "code": {
                    "type": "long"
                  },
                  "name": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  }
                }
              }
            },
            "type": "object"
          }
        }
      },
      "message": {
        "norms": false,
        "type": "text"
      },
      "network": {
        "properties": {
          "application": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "bytes": {
            "type": "long"
          },
          "community_id": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "direction": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "forwarded_ip": {
            "type": "ip"
          },
          "iana_number": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "inner": {
            "properties": {
              "vlan": {
                "properties": {
                  "id": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "name": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  }
                }
              }
            },
            "type": "object"
          },
          "name": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "packets": {
            "type": "long"
          },
          "protocol": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "transport": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "type": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "vlan": {
            "properties": {
              "id": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "id-cnt" : {
                "type" : "long"
              },
              "name": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          }
        }
      },
      "observer": {
        "properties": {
          "egress": {
            "properties": {
              "interface": {
                "properties": {
                  "alias": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "id": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "name": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  }
                }
              },
              "vlan": {
                "properties": {
                  "id": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "name": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  }
                }
              },
              "zone": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            },
            "type": "object"
          },
          "geo": {
            "properties": {
              "city_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "continent_code": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "continent_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "country_iso_code": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "country_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "location": {
                "type": "geo_point"
              },
              "name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "postal_code": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "region_iso_code": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "region_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "timezone": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "hostname": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "ingress": {
            "properties": {
              "interface": {
                "properties": {
                  "alias": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "id": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "name": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  }
                }
              },
              "vlan": {
                "properties": {
                  "id": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "name": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  }
                }
              },
              "zone": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            },
            "type": "object"
          },
          "ip": {
            "type": "ip"
          },
          "mac": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "name": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "os": {
            "properties": {
              "family": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "full": {
                "fields": {
                  "text": {
                    "norms": false,
                    "type": "text"
                  }
                },
                "ignore_above": 1024,
                "type": "keyword"
              },
              "kernel": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "name": {
                "fields": {
                  "text": {
                    "norms": false,
                    "type": "text"
                  }
                },
                "ignore_above": 1024,
                "type": "keyword"
              },
              "platform": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "type": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "version": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "product": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "serial_number": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "type": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "vendor": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "version": {
            "ignore_above": 1024,
            "type": "keyword"
          }
        }
      },
      "orchestrator": {
        "properties": {
          "api_version": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "cluster": {
            "properties": {
              "name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "url": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "version": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "namespace": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "organization": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "resource": {
            "properties": {
              "name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "type": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "type": {
            "ignore_above": 1024,
            "type": "keyword"
          }
        }
      },
      "organization": {
        "properties": {
          "id": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "name": {
            "fields": {
              "text": {
                "norms": false,
                "type": "text"
              }
            },
            "ignore_above": 1024,
            "type": "keyword"
          }
        }
      },
      "package": {
        "properties": {
          "architecture": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "build_version": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "checksum": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "description": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "install_scope": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "installed": {
            "type": "date"
          },
          "license": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "name": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "path": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "reference": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "size": {
            "type": "long"
          },
          "type": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "version": {
            "ignore_above": 1024,
            "type": "keyword"
          }
        }
      },
      "process": {
        "properties": {
          "args": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "args_count": {
            "type": "long"
          },
          "code_signature": {
            "properties": {
              "exists": {
                "type": "boolean"
              },
              "signing_id": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "status": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "subject_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "team_id": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "trusted": {
                "type": "boolean"
              },
              "valid": {
                "type": "boolean"
              }
            }
          },
          "command_line": {
            "fields": {
              "text": {
                "norms": false,
                "type": "text"
              }
            },
            "ignore_above": 1024,
            "type": "keyword"
          },
          "entity_id": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "executable": {
            "fields": {
              "text": {
                "norms": false,
                "type": "text"
              }
            },
            "ignore_above": 1024,
            "type": "keyword"
          },
          "exit_code": {
            "type": "long"
          },
          "hash": {
            "properties": {
              "md5": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "sha1": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "sha256": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "sha512": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "ssdeep": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "name": {
            "fields": {
              "text": {
                "norms": false,
                "type": "text"
              }
            },
            "ignore_above": 1024,
            "type": "keyword"
          },
          "parent": {
            "properties": {
              "args": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "args_count": {
                "type": "long"
              },
              "code_signature": {
                "properties": {
                  "exists": {
                    "type": "boolean"
                  },
                  "signing_id": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "status": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "subject_name": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "team_id": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "trusted": {
                    "type": "boolean"
                  },
                  "valid": {
                    "type": "boolean"
                  }
                }
              },
              "command_line": {
                "fields": {
                  "text": {
                    "norms": false,
                    "type": "text"
                  }
                },
                "ignore_above": 1024,
                "type": "keyword"
              },
              "entity_id": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "executable": {
                "fields": {
                  "text": {
                    "norms": false,
                    "type": "text"
                  }
                },
                "ignore_above": 1024,
                "type": "keyword"
              },
              "exit_code": {
                "type": "long"
              },
              "hash": {
                "properties": {
                  "md5": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "sha1": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "sha256": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "sha512": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "ssdeep": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  }
                }
              },
              "name": {
                "fields": {
                  "text": {
                    "norms": false,
                    "type": "text"
                  }
                },
                "ignore_above": 1024,
                "type": "keyword"
              },
              "pe": {
                "properties": {
                  "architecture": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "company": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "description": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "file_version": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "imphash": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "original_file_name": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "product": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  }
                }
              },
              "pgid": {
                "type": "long"
              },
              "pid": {
                "type": "long"
              },
              "ppid": {
                "type": "long"
              },
              "start": {
                "type": "date"
              },
              "thread": {
                "properties": {
                  "id": {
                    "type": "long"
                  },
                  "name": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  }
                }
              },
              "title": {
                "fields": {
                  "text": {
                    "norms": false,
                    "type": "text"
                  }
                },
                "ignore_above": 1024,
                "type": "keyword"
              },
              "uptime": {
                "type": "long"
              },
              "working_directory": {
                "fields": {
                  "text": {
                    "norms": false,
                    "type": "text"
                  }
                },
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "pe": {
            "properties": {
              "architecture": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "company": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "description": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "file_version": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "imphash": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "original_file_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "product": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "pgid": {
            "type": "long"
          },
          "pid": {
            "type": "long"
          },
          "ppid": {
            "type": "long"
          },
          "start": {
            "type": "date"
          },
          "thread": {
            "properties": {
              "id": {
                "type": "long"
              },
              "name": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "title": {
            "fields": {
              "text": {
                "norms": false,
                "type": "text"
              }
            },
            "ignore_above": 1024,
            "type": "keyword"
          },
          "uptime": {
            "type": "long"
          },
          "working_directory": {
            "fields": {
              "text": {
                "norms": false,
                "type": "text"
              }
            },
            "ignore_above": 1024,
            "type": "keyword"
          }
        }
      },
      "registry": {
        "properties": {
          "data": {
            "properties": {
              "bytes": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "strings": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "type": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "hive": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "key": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "path": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "value": {
            "ignore_above": 1024,
            "type": "keyword"
          }
        }
      },
      "related": {
        "properties": {
          "hash": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "hosts": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "ip": {
            "type": "ip"
          },
          "user": {
            "ignore_above": 1024,
            "type": "keyword"
          }
        }
      },
      "rule": {
        "properties": {
          "author": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "category": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "description": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "id": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "license": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "name": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "reference": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "ruleset": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "uuid": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "version": {
            "ignore_above": 1024,
            "type": "keyword"
          }
        }
      },
      "server": {
        "properties": {
          "address": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "as": {
            "properties": {
              "number": {
                "type": "long"
              },
              "organization": {
                "properties": {
                  "name": {
                    "fields": {
                      "text": {
                        "norms": false,
                        "type": "text"
                      }
                    },
                    "ignore_above": 1024,
                    "type": "keyword"
                  }
                }
              }
            }
          },
          "bytes": {
            "type": "long"
          },
          "domain": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "geo": {
            "properties": {
              "city_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "continent_code": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "continent_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "country_iso_code": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "country_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "location": {
                "type": "geo_point"
              },
              "name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "postal_code": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "region_iso_code": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "region_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "timezone": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "ip": {
            "type": "ip"
          },
          "mac": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "nat": {
            "properties": {
              "ip": {
                "type": "ip"
              },
              "port": {
                "type": "long"
              }
            }
          },
          "packets": {
            "type": "long"
          },
          "port": {
            "type": "long"
          },
          "registered_domain": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "subdomain": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "top_level_domain": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "user": {
            "properties": {
              "domain": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "email": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "full_name": {
                "fields": {
                  "text": {
                    "norms": false,
                    "type": "text"
                  }
                },
                "ignore_above": 1024,
                "type": "keyword"
              },
              "group": {
                "properties": {
                  "domain": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "id": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "name": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  }
                }
              },
              "hash": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "id": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "name": {
                "fields": {
                  "text": {
                    "norms": false,
                    "type": "text"
                  }
                },
                "ignore_above": 1024,
                "type": "keyword"
              },
              "roles": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          }
        }
      },
      "service": {
        "properties": {
          "ephemeral_id": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "id": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "name": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "node": {
            "properties": {
              "name": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "state": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "type": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "version": {
            "ignore_above": 1024,
            "type": "keyword"
          }
        }
      },
      "source": {
        "properties": {
          "address": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "as": {
            "properties": {
              "full" : {
                "type" : "keyword"
              },
              "number": {
                "type": "long"
              },
              "organization": {
                "properties": {
                  "name": {
                    "fields": {
                      "text": {
                        "norms": false,
                        "type": "text"
                      }
                    },
                    "ignore_above": 1024,
                    "type": "keyword"
                  }
                }
              }
            }
          },
          "bytes": {
            "type": "long"
          },
          "domain": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "geo": {
            "properties": {
              "city_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "continent_code": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "continent_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "country_iso_code": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "country_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "location": {
                "type": "geo_point"
              },
              "name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "postal_code": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "region_iso_code": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "region_name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "timezone": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "ip": {
            "type": "ip"
          },
          "mac": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "mac-cnt" : {
            "type" : "long"
          },
          "nat": {
            "properties": {
              "ip": {
                "type": "ip"
              },
              "port": {
                "type": "long"
              }
            }
          },
          "packets": {
            "type": "long"
          },
          "port": {
            "type": "long"
          },
          "registered_domain": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "subdomain": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "top_level_domain": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "user": {
            "properties": {
              "domain": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "email": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "full_name": {
                "fields": {
                  "text": {
                    "norms": false,
                    "type": "text"
                  }
                },
                "ignore_above": 1024,
                "type": "keyword"
              },
              "group": {
                "properties": {
                  "domain": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "id": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "name": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  }
                }
              },
              "hash": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "id": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "name": {
                "fields": {
                  "text": {
                    "norms": false,
                    "type": "text"
                  }
                },
                "ignore_above": 1024,
                "type": "keyword"
              },
              "roles": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          }
        }
      },
      "span": {
        "properties": {
          "id": {
            "ignore_above": 1024,
            "type": "keyword"
          }
        }
      },
      "tags": {
        "ignore_above": 1024,
        "type": "keyword"
      },
      "threat": {
        "properties": {
          "framework": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "tactic": {
            "properties": {
              "id": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "name": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "reference": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "technique": {
            "properties": {
              "id": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "name": {
                "fields": {
                  "text": {
                    "norms": false,
                    "type": "text"
                  }
                },
                "ignore_above": 1024,
                "type": "keyword"
              },
              "reference": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "subtechnique": {
                "properties": {
                  "id": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "name": {
                    "fields": {
                      "text": {
                        "norms": false,
                        "type": "text"
                      }
                    },
                    "ignore_above": 1024,
                    "type": "keyword"
                  },
                  "reference": {
                    "ignore_above": 1024,
                    "type": "keyword"
                  }
                }
              }
            }
          }
        }
      },
      "trace": {
        "properties": {
          "id": {
            "ignore_above": 1024,
            "type": "keyword"
          }
        }
      },
      "transaction": {
        "properties": {
          "id": {
            "ignore_above": 1024,
            "type": "keyword"
          }
        }
      },
      "url": {
        "properties": {
          "domain": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "extension": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "fragment": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "full": {
            "fields": {
              "text": {
                "norms": false,
                "type": "text"
              }
            },
            "ignore_above": 1024,
            "type": "keyword"
          },
          "original": {
            "fields": {
              "text": {
                "norms": false,
                "type": "text"
              }
            },
            "ignore_above": 1024,
            "type": "keyword"
          },
          "password": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "path": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "port": {
            "type": "long"
          },
          "query": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "registered_domain": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "scheme": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "subdomain": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "top_level_domain": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "username": {
            "ignore_above": 1024,
            "type": "keyword"
          }
        }
      },
      "user_agent": {
        "properties": {
          "device": {
            "properties": {
              "name": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "name": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "original": {
            "fields": {
              "text": {
                "norms": false,
                "type": "text"
              }
            },
            "ignore_above": 1024,
            "type": "keyword"
          },
          "os": {
            "properties": {
              "family": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "full": {
                "fields": {
                  "text": {
                    "norms": false,
                    "type": "text"
                  }
                },
                "ignore_above": 1024,
                "type": "keyword"
              },
              "kernel": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "name": {
                "fields": {
                  "text": {
                    "norms": false,
                    "type": "text"
                  }
                },
                "ignore_above": 1024,
                "type": "keyword"
              },
              "platform": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "type": {
                "ignore_above": 1024,
                "type": "keyword"
              },
              "version": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "version": {
            "ignore_above": 1024,
            "type": "keyword"
          }
        }
      },
      "vulnerability": {
        "properties": {
          "category": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "classification": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "description": {
            "fields": {
              "text": {
                "norms": false,
                "type": "text"
              }
            },
            "ignore_above": 1024,
            "type": "keyword"
          },
          "enumeration": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "id": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "reference": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "report_id": {
            "ignore_above": 1024,
            "type": "keyword"
          },
          "scanner": {
            "properties": {
              "vendor": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "score": {
            "properties": {
              "base": {
                "type": "float"
              },
              "environmental": {
                "type": "float"
              },
              "temporal": {
                "type": "float"
              },
              "version": {
                "ignore_above": 1024,
                "type": "keyword"
              }
            }
          },
          "severity": {
            "ignore_above": 1024,
            "type": "keyword"
          }
        }
      }
    }
  },
  "order": 1,
  "settings": {
    "index": {
      "mapping": {
        "total_fields": {
          "limit": 10000
        }
      },
      "refresh_interval": "${REFRESH}s"
    }
  }
}
);
    logmsg "Creating sessions ecs template\n" if ($verbose > 0);
    esPut("/_template/${PREFIX}sessions3_ecs_template?master_timeout=${ESTIMEOUT}s&pretty", $template);
}
################################################################################
# Create the template sessions use and update mapping of current sessions.
# Not all fields need to be here, but the index will be created quicker if more are.
sub sessions3Update
{
    my $mapping = qq(
{
  "_meta": {
    "molochDbVersion": $VERSION,
    "arkimeDbVersion": $VERSION
  },
  "dynamic": "true",
  "dynamic_templates": [
    {
      "template_ip_end": {
        "match": "*Ip",
        "mapping": {
          "type": "ip"
        }
      }
    },
    {
      "template_ip_alone": {
        "match": "ip",
        "mapping": {
          "type": "ip"
        }
      }
    },
    {
      "template_word_split": {
        "match": "*Tokens",
        "mapping": {
          "analyzer": "wordSplit",
          "type": "text",
          "norms": false
        }
      }
    },
    {
      "template_string": {
        "match_mapping_type": "string",
        "mapping": {
          "type": "keyword"
        }
      }
    }
  ],
  "properties" : {
    "adb" : {
      "properties" : {
        "authtype" : {
          "type" : "keyword"
        },
        "authtypeCnt" : {
          "type" : "long"
        },
        "command" : {
          "type" : "keyword"
        },
        "commandCnt" : {
          "type" : "long"
        },
        "forward" : {
          "properties" : {
            "direction" : {
              "type" : "keyword"
            },
            "directionCnt" : {
              "type" : "long"
            },
            "local" : {
              "type" : "keyword"
            },
            "localCnt" : {
              "type" : "long"
            },
            "remote" : {
              "type" : "keyword"
            },
            "remoteCnt" : {
              "type" : "long"
            }
          }
        },
        "maxpayload" : {
          "type" : "keyword"
        },
        "maxpayloadCnt" : {
          "type" : "long"
        },
        "serial" : {
          "type" : "keyword"
        },
        "serialCnt" : {
          "type" : "long"
        },
        "service" : {
          "type" : "keyword"
        },
        "serviceCnt" : {
          "type" : "long"
        },
        "shell" : {
          "properties" : {
            "exitcode" : {
              "type" : "keyword"
            },
            "exitcodeCnt" : {
              "type" : "long"
            }
          }
        },
        "streamid" : {
          "type" : "keyword"
        },
        "streamidCnt" : {
          "type" : "long"
        },
        "sync" : {
          "properties" : {
            "operation" : {
              "type" : "keyword"
            },
            "operationCnt" : {
              "type" : "long"
            },
            "path" : {
              "type" : "keyword"
            },
            "pathCnt" : {
              "type" : "long"
            }
          }
        },
        "systemtype" : {
          "type" : "keyword"
        },
        "systemtypeCnt" : {
          "type" : "long"
        },
        "version" : {
          "type" : "keyword"
        },
        "versionCnt" : {
          "type" : "long"
        }
      }
    },
    "asset" : {
      "type" : "keyword"
    },
    "assetCnt" : {
      "type" : "long"
    },
    "bgp" : {
      "properties" : {
        "type" : {
          "type" : "keyword"
        }
      }
    },
    "bacnet" : {
      "properties" : {
        "apduType" : {
          "type" : "keyword"
        },
        "apduTypeCnt" : {
          "type" : "long"
        },
        "function" : {
          "type" : "keyword"
        },
        "functionCnt" : {
          "type" : "long"
        },
        "objectName" : {
          "type" : "keyword"
        },
        "objectNameCnt" : {
          "type" : "long"
        },
        "service" : {
          "type" : "keyword"
        },
        "serviceCnt" : {
          "type" : "long"
        }
      }
    },
    "bsap" : {
      "properties" : {
        "appFunc" : {
          "type" : "keyword"
        },
        "variable" : {
          "type" : "keyword"
        },
        "variableCnt" : {
          "type" : "long"
        },
        "appFuncCnt" : {
          "type" : "long"
        },
        "func" : {
          "type" : "keyword"
        },
        "funcCnt" : {
          "type" : "long"
        },
        "msgFunc" : {
          "type" : "keyword"
        },
        "msgFuncCnt" : {
          "type" : "long"
        },
        "nodeStatus" : {
          "type" : "long"
        },
        "nodeStatusCnt" : {
          "type" : "long"
        },
        "respStatus" : {
          "type" : "long"
        },
        "respStatusCnt" : {
          "type" : "long"
        },
        "sequence" : {
          "type" : "long"
        },
        "sequenceCnt" : {
          "type" : "long"
        }
      }
    },
    "cert" : {
      "properties" : {
        "alt" : {
          "type" : "keyword"
        },
        "altCnt" : {
          "type" : "long"
        },
        "altEmail" : {
          "type" : "keyword"
        },
        "altIp" : {
          "type" : "ip"
        },
        "altUri" : {
          "type" : "keyword"
        },
        "curve" : {
          "type" : "keyword"
        },
        "exponent" : {
          "type" : "long"
        },
        "hash" : {
          "type" : "keyword"
        },
        "issuerCN" : {
          "type" : "keyword"
        },
        "issuerDN" : {
          "type" : "keyword"
        },
        "issuerON" : {
          "type" : "keyword"
        },
        "issuerOU" : {
          "type" : "keyword"
        },
        "ja4x" : {
          "type" : "keyword"
        },
        "ja4x_r" : {
          "type" : "keyword"
        },
        "keyLength" : {
          "type" : "long"
        },
        "notAfter" : {
          "type" : "date"
        },
        "notBefore" : {
          "type" : "date"
        },
        "pathLen" : {
          "type" : "long"
        },
        "publicAlgorithm" : {
          "type" : "keyword"
        },
        "remainingDays" : {
          "type" : "long"
        },
        "remainingSeconds" : {
          "type" : "long"
        },
        "serial" : {
          "type" : "keyword"
        },
        "sha256" : {
          "type" : "keyword"
        },
        "signatureAlgorithm" : {
          "type" : "keyword"
        },
        "subjectCN" : {
          "type" : "keyword"
        },
        "subjectDN" : {
          "type" : "keyword"
        },
        "subjectON" : {
          "type" : "keyword"
        },
        "subjectOU" : {
          "type" : "keyword"
        },
        "validDays" : {
          "type" : "long"
        },
        "validSeconds" : {
          "type" : "long"
        },
        "version" : {
          "type" : "long"
        }
      }
    },
    "clientCert" : {
      "properties" : {
        "alt" : {
          "type" : "keyword"
        },
        "altCnt" : {
          "type" : "long"
        },
        "altEmail" : {
          "type" : "keyword"
        },
        "altIp" : {
          "type" : "ip"
        },
        "altUri" : {
          "type" : "keyword"
        },
        "curve" : {
          "type" : "keyword"
        },
        "exponent" : {
          "type" : "long"
        },
        "hash" : {
          "type" : "keyword"
        },
        "issuerCN" : {
          "type" : "keyword"
        },
        "issuerDN" : {
          "type" : "keyword"
        },
        "issuerON" : {
          "type" : "keyword"
        },
        "issuerOU" : {
          "type" : "keyword"
        },
        "ja4x" : {
          "type" : "keyword"
        },
        "ja4x_r" : {
          "type" : "keyword"
        },
        "keyLength" : {
          "type" : "long"
        },
        "notAfter" : {
          "type" : "date"
        },
        "notBefore" : {
          "type" : "date"
        },
        "pathLen" : {
          "type" : "long"
        },
        "publicAlgorithm" : {
          "type" : "keyword"
        },
        "remainingDays" : {
          "type" : "long"
        },
        "remainingSeconds" : {
          "type" : "long"
        },
        "serial" : {
          "type" : "keyword"
        },
        "sha256" : {
          "type" : "keyword"
        },
        "signatureAlgorithm" : {
          "type" : "keyword"
        },
        "subjectCN" : {
          "type" : "keyword"
        },
        "subjectDN" : {
          "type" : "keyword"
        },
        "subjectON" : {
          "type" : "keyword"
        },
        "subjectOU" : {
          "type" : "keyword"
        },
        "validDays" : {
          "type" : "long"
        },
        "validSeconds" : {
          "type" : "long"
        },
        "version" : {
          "type" : "long"
        }
      }
    },
    "c1222" : {
      "properties" : {
        "calledApInvocationId" : {
          "type" : "long"
        },
        "calledApInvocationIdCnt" : {
          "type" : "long"
        },
        "calledApTitle" : {
          "type" : "keyword"
        },
        "calledApTitleCnt" : {
          "type" : "long"
        },
        "callingApTitle" : {
          "type" : "keyword"
        },
        "callingApTitleCnt" : {
          "type" : "long"
        },
        "callingApInvocationId" : {
          "type" : "long"
        },
        "callingApInvocationIdCnt" : {
          "type" : "long"
        },
        "securityMode" : {
          "type" : "keyword"
        },
        "securityModeCnt" : {
          "type" : "long"
        },
        "responseControl" : {
          "type" : "keyword"
        },
        "responseControlCnt" : {
          "type" : "long"
        }
      }
    },
    "certCnt" : {
      "type" : "long"
    },
    "clientCertCnt" : {
      "type" : "long"
    },
    "camel" : {
      "properties" : {
        "called" : {
          "type" : "keyword"
        },
        "calledCnt" : {
          "type" : "long"
        },
        "calling" : {
          "type" : "keyword"
        },
        "callingCnt" : {
          "type" : "long"
        },
        "imsi" : {
          "type" : "keyword"
        },
        "imsiCnt" : {
          "type" : "long"
        },
        "op" : {
          "type" : "keyword"
        },
        "opCnt" : {
          "type" : "long"
        }
      }
    },
    "cotp" : {
      "properties" : {
        "class" : {
          "type" : "long"
        },
        "classCnt" : {
          "type" : "long"
        },
        "dstTsap" : {
          "type" : "keyword"
        },
        "dstTsapCnt" : {
          "type" : "long"
        },
        "pdutype" : {
          "type" : "keyword"
        },
        "pdutypeCnt" : {
          "type" : "long"
        },
        "srcTsap" : {
          "type" : "keyword"
        },
        "srcTsapCnt" : {
          "type" : "long"
        }
      }
    },
    "dcerpc" : {
      "properties" : {
        "call" : {
          "type" : "keyword"
        },
        "callCnt" : {
          "type" : "long"
        },
        "interface" : {
          "type" : "keyword"
        },
        "interfaceCnt" : {
          "type" : "long"
        },
        "msgType" : {
          "type" : "keyword"
        },
        "msgTypeCnt" : {
          "type" : "long"
        },
        "operation" : {
          "type" : "keyword"
        },
        "operationCnt" : {
          "type" : "long"
        },
        "opnum" : {
          "type" : "long"
        },
        "opnumCnt" : {
          "type" : "long"
        },
        "uuid" : {
          "type" : "keyword"
        },
        "uuidCnt" : {
          "type" : "long"
        },
        "version" : {
          "type" : "keyword"
        },
        "versionCnt" : {
          "type" : "long"
        }
      }
    },
    "diameter" : {
      "properties" : {
        "app" : {
          "type" : "keyword"
        },
        "appCnt" : {
          "type" : "long"
        },
        "cmd" : {
          "type" : "keyword"
        },
        "cmdCnt" : {
          "type" : "long"
        },
        "destHost" : {
          "type" : "keyword"
        },
        "destHostCnt" : {
          "type" : "long"
        },
        "destRealm" : {
          "type" : "keyword"
        },
        "destRealmCnt" : {
          "type" : "long"
        },
        "originHost" : {
          "type" : "keyword"
        },
        "originHostCnt" : {
          "type" : "long"
        },
        "originRealm" : {
          "type" : "keyword"
        },
        "originRealmCnt" : {
          "type" : "long"
        },
        "resultCode" : {
          "type" : "long"
        },
        "resultCodeCnt" : {
          "type" : "long"
        },
        "sessionId" : {
          "type" : "keyword"
        },
        "sessionIdCnt" : {
          "type" : "long"
        },
        "user" : {
          "type" : "keyword"
        },
        "userCnt" : {
          "type" : "long"
        }
      }
    },
    "arp" : {
      "properties" : {
        "ASN" : {
          "type" : "keyword"
        },
        "GEO" : {
          "type" : "keyword"
        },
        "RIR" : {
          "type" : "keyword"
        },
        "ip" : {
          "type" : "ip"
        },
        "ipCnt" : {
          "type" : "long"
        },
        "mac" : {
          "type" : "keyword"
        },
        "macCnt" : {
          "type" : "long"
        },
        "opcode" : {
          "type" : "integer"
        },
        "opcodeCnt" : {
          "type" : "long"
        },
        "oui" : {
          "type" : "keyword"
        },
        "ouiCnt" : {
          "type" : "long"
        }
      }
    },
    "detection" : {
      "properties" : {
        "id" : {
          "type" : "keyword"
        },
        "rule" : {
          "type" : "keyword"
        },
        "severity" : {
          "type" : "short"
        }
      }
    },
    "detectionCnt" : {
      "type" : "long"
    },
    "dhcp" : {
      "properties" : {
        "classId" : {
          "type" : "keyword"
        },
        "classIdCnt" : {
          "type" : "long"
        },
        "domain" : {
          "type" : "keyword"
        },
        "domainCnt" : {
          "type" : "long"
        },
        "host" : {
          "type" : "keyword",
          "copy_to" : [
            "dhcp.hostTokens"
          ]
        },
        "hostCnt" : {
          "type" : "long"
        },
        "hostTokens" : {
          "type" : "text",
          "norms" : false,
          "analyzer" : "wordSplit"
        },
        "id" : {
          "type" : "keyword"
        },
        "idCnt" : {
          "type" : "long"
        },
        "ja4d" : {
          "type" : "keyword"
        },
        "ja4dCnt" : {
          "type" : "long"
        },
        "ja4d6" : {
          "type" : "keyword"
        },
        "ja4d6Cnt" : {
          "type" : "long"
        },
        "leaseTime" : {
          "type" : "long"
        },
        "leaseTimeCnt" : {
          "type" : "long"
        },
        "mac" : {
          "type" : "keyword"
        },
        "macCnt" : {
          "type" : "long"
        },
        "oui" : {
          "type" : "keyword"
        },
        "ouiCnt" : {
          "type" : "long"
        },
        "paramReqList" : {
          "type" : "keyword"
        },
        "paramReqListCnt" : {
          "type" : "long"
        },
        "requestASN" : {
          "type" : "keyword"
        },
        "requestGEO" : {
          "type" : "keyword"
        },
        "requestIp" : {
          "type" : "ip"
        },
        "requestIpCnt" : {
          "type" : "long"
        },
        "requestRIR" : {
          "type" : "keyword"
        },
        "serverASN" : {
          "type" : "keyword"
        },
        "serverGEO" : {
          "type" : "keyword"
        },
        "serverIp" : {
          "type" : "ip"
        },
        "serverIpCnt" : {
          "type" : "long"
        },
        "serverRIR" : {
          "type" : "keyword"
        },
        "type" : {
          "type" : "keyword"
        },
        "typeCnt" : {
          "type" : "long"
        },
        "yiaddrASN" : {
          "type" : "keyword"
        },
        "yiaddrGEO" : {
          "type" : "keyword"
        },
        "yiaddrIp" : {
          "type" : "ip"
        },
        "yiaddrIpCnt" : {
          "type" : "long"
        },
        "yiaddrRIR" : {
          "type" : "keyword"
        }
      }
    },
    "dns" : {
      "properties" : {
        "ASN" : {
          "type" : "keyword"
        },
        "GEO" : {
          "type" : "keyword"
        },
        "RIR" : {
          "type" : "keyword"
        },
        "answers" : {
          "properties" : {
            "caa" : {
              "type" : "keyword"
            },
            "class" : {
              "type" : "keyword"
            },
            "cname" : {
              "type" : "keyword"
            },
            "ds" : {
              "type" : "keyword"
            },
            "https" : {
              "type" : "keyword"
            },
            "ip" : {
              "type" : "ip"
            },
            "mx" : {
              "type" : "keyword"
            },
            "name" : {
              "type" : "keyword"
            },
            "nameserver" : {
              "type" : "keyword"
            },
            "nsec" : {
              "type" : "keyword"
            },
            "port" : {
              "type" : "long"
            },
            "priority" : {
              "type" : "long"
            },
            "ptr" : {
              "type" : "keyword"
            },
            "rrsig" : {
              "type" : "keyword"
            },
            "srv" : {
              "type" : "keyword"
            },
            "ttl" : {
              "type" : "long"
            },
            "txt" : {
              "type" : "keyword"
            },
            "type" : {
              "type" : "keyword"
            },
            "weight" : {
              "type" : "long"
            }
          }
        },
        "answersCnt" : {
          "type" : "long"
        },
        "headerFlags" : {
          "type" : "keyword"
        },
        "host" : {
          "type" : "keyword",
          "copy_to" : [
            "dns.hostTokens"
          ]
        },
        "hostCnt" : {
          "type" : "long"
        },
        "hostTokens" : {
          "type" : "text",
          "norms" : false,
          "analyzer" : "wordSplit"
        },
        "ip" : {
          "type" : "ip"
        },
        "ipCnt" : {
          "type" : "long"
        },
        "mailserverASN" : {
          "type" : "keyword"
        },
        "mailserverGEO" : {
          "type" : "keyword"
        },
        "mailserverHost" : {
          "type" : "keyword"
        },
        "mailserverHostCnt" : {
          "type" : "long"
        },
        "mailserverIp" : {
          "type" : "ip"
        },
        "mailserverIpCnt" : {
          "type" : "long"
        },
        "mailserverRIR" : {
          "type" : "keyword"
        },
        "nameserverASN" : {
          "type" : "keyword"
        },
        "nameserverGEO" : {
          "type" : "keyword"
        },
        "nameserverHost" : {
          "type" : "keyword"
        },
        "nameserverHostCnt" : {
          "type" : "long"
        },
        "nameserverIp" : {
          "type" : "ip"
        },
        "nameserverIpCnt" : {
          "type" : "long"
        },
        "nameserverRIR" : {
          "type" : "keyword"
        },
        "opcode" : {
          "type" : "keyword"
        },
        "opcodeCnt" : {
          "type" : "long"
        },
        "puny" : {
          "type" : "keyword"
        },
        "punyCnt" : {
          "type" : "long"
        },
        "qc" : {
          "type" : "keyword"
        },
        "qcCnt" : {
          "type" : "long"
        },
        "qt" : {
          "type" : "keyword"
        },
        "qtCnt" : {
          "type" : "long"
        },
        "queryHost" : {
          "type" : "keyword"
        },
        "status" : {
          "type" : "keyword"
        },
        "statusCnt" : {
          "type" : "long"
        }
      }
    },
    "dot1ad" : {
      "properties" : {
        "id" : {
          "type" : "long"
        },
        "idCnt" : {
          "type" : "long"
        }
      }
    },
    "dot1q" : {
      "properties" : {
        "id" : {
          "type" : "long"
        },
        "idCnt" : {
          "type" : "long"
        }
      }
    },
    "dstOui" : {
      "type" : "keyword"
    },
    "dstOuiCnt" : {
      "type" : "long"
    },
    "dstPayload8" : {
      "type" : "keyword"
    },
    "dstRIR" : {
      "type" : "keyword"
    },
    "email" : {
      "properties" : {
        "ASN" : {
          "type" : "keyword"
        },
        "GEO" : {
          "type" : "keyword"
        },
        "RIR" : {
          "type" : "keyword"
        },
        "bodyMagic" : {
          "type" : "keyword"
        },
        "bodyMagicCnt" : {
          "type" : "long"
        },
        "contentType" : {
          "type" : "keyword"
        },
        "contentTypeCnt" : {
          "type" : "long"
        },
        "date" : {
          "type" : "keyword"
        },
        "dateCnt" : {
          "type" : "long"
        },
        "dst" : {
          "type" : "keyword"
        },
        "dstCnt" : {
          "type" : "long"
        },
        "fileContentType" : {
          "type" : "keyword"
        },
        "fileContentTypeCnt" : {
          "type" : "long"
        },
        "filename" : {
          "type" : "keyword"
        },
        "filenameCnt" : {
          "type" : "long"
        },
        "folder" : {
          "type" : "keyword"
        },
        "folderCnt" : {
          "type" : "long"
        },
        "header" : {
          "type" : "keyword"
        },
        "header-chad" : {
          "type" : "keyword"
        },
        "header-chadCnt" : {
          "type" : "long"
        },
        "headerCnt" : {
          "type" : "long"
        },
        "headerValue" : {
          "type" : "keyword"
        },
        "headerValueCnt" : {
          "type" : "long"
        },
        "host" : {
          "type" : "keyword",
          "copy_to" : [
            "email.hostTokens"
          ]
        },
        "hostCnt" : {
          "type" : "long"
        },
        "hostTokens" : {
          "type" : "text",
          "norms" : false,
          "analyzer" : "wordSplit"
        },
        "id" : {
          "type" : "keyword"
        },
        "idCnt" : {
          "type" : "long"
        },
        "inReplyTo" : {
          "type" : "keyword"
        },
        "inReplyToCnt" : {
          "type" : "long"
        },
        "ip" : {
          "type" : "ip"
        },
        "ipCnt" : {
          "type" : "long"
        },
        "md5" : {
          "type" : "keyword"
        },
        "md5Cnt" : {
          "type" : "long"
        },
        "mimeVersion" : {
          "type" : "keyword"
        },
        "mimeVersionCnt" : {
          "type" : "long"
        },
        "reply" : {
          "type" : "keyword"
        },
        "replyCnt" : {
          "type" : "long"
        },
        "replyTo" : {
          "type" : "keyword"
        },
        "replyToCnt" : {
          "type" : "long"
        },
        "sha256" : {
          "type" : "keyword"
        },
        "sha256Cnt" : {
          "type" : "long"
        },
        "smtpHello" : {
          "type" : "keyword"
        },
        "smtpHelloCnt" : {
          "type" : "long"
        },
        "src" : {
          "type" : "keyword"
        },
        "srcCnt" : {
          "type" : "long"
        },
        "subject" : {
          "type" : "keyword"
        },
        "subjectCnt" : {
          "type" : "long"
        },
        "url" : {
          "type" : "keyword"
        },
        "urlCnt" : {
          "type" : "long"
        },
        "useragent" : {
          "type" : "keyword"
        },
        "useragentCnt" : {
          "type" : "long"
        }
      }
    },
    "entropy" : {
      "properties" : {
        "dst" : {
          "type" : "long"
        },
        "src" : {
          "type" : "long"
        }
      }
    },
    "esis" : {
      "properties" : {
        "type" : {
          "type" : "keyword"
        }
      }
    },
    "fileId" : {
      "type" : "long"
    },
    "firstPacket" : {
      "type" : "date"
    },
    "srcOuterIp" : {
      "type" : "ip"
    },
    "srcOuterIpCnt" : {
      "type" : "long"
    },
    "dstOuterIp" : {
      "type" : "ip"
    },
    "dstOuterIpCnt" : {
      "type" : "long"
    },
    "srcOuterOui" : {
      "type" : "keyword"
    },
    "srcOuterOuiCnt" : {
      "type" : "long"
    },
    "dstOuterOui" : {
      "type" : "keyword"
    },
    "dstOuterOuiCnt" : {
      "type" : "long"
    },
    "srcOuterMac" : {
      "type" : "keyword"
    },
    "srcOuterMacCnt" : {
      "type" : "long"
    },
    "dstOuterMac" : {
      "type" : "keyword"
    },
    "dstOuterMacCnt" : {
      "type" : "long"
    },
    "srcOuterRIR" : {
      "type" : "keyword"
    },
    "dstOuterRIR" : {
      "type" : "keyword"
    },
    "srcOuterGEO" : {
      "type" : "keyword"
    },
    "dstOuterGEO" : {
      "type" : "keyword"
    },
    "srcOuterASN" : {
      "type" : "keyword"
    },
    "dstOuterASN" : {
      "type" : "keyword"
    },
    "ftp" : {
      "properties" : {
        "banner" : {
          "type" : "keyword"
        },
        "bannerCnt" : {
          "type" : "long"
        },
        "command" : {
          "type" : "keyword"
        },
        "commandCnt" : {
          "type" : "long"
        },
        "filename" : {
          "type" : "keyword"
        },
        "filenameCnt" : {
          "type" : "long"
        },
        "responseCode" : {
          "type" : "integer"
        },
        "responseCodeCnt" : {
          "type" : "long"
        },
        "responseMsg" : {
          "type" : "keyword"
        },
        "responseMsgCnt" : {
          "type" : "long"
        }
      }
    },
    "hartip" : {
      "properties" : {
        "errorCode" : {
          "type" : "keyword"
        },
        "errorCodeCnt" : {
          "type" : "long"
        },
        "hostType" : {
          "type" : "keyword"
        },
        "hostTypeCnt" : {
          "type" : "long"
        },
        "messageId" : {
          "type" : "long"
        },
        "messageIdCnt" : {
          "type" : "long"
        },
        "messageIdName" : {
          "type" : "keyword"
        },
        "messageIdNameCnt" : {
          "type" : "long"
        },
        "messageType" : {
          "type" : "long"
        },
        "messageTypeCnt" : {
          "type" : "long"
        },
        "messageTypeName" : {
          "type" : "keyword"
        },
        "messageTypeNameCnt" : {
          "type" : "long"
        },
        "status" : {
          "type" : "long"
        },
        "statusCnt" : {
          "type" : "long"
        },
        "statusName" : {
          "type" : "keyword"
        },
        "statusNameCnt" : {
          "type" : "long"
        },
        "version" : {
          "type" : "long"
        },
        "versionCnt" : {
          "type" : "long"
        }
      }
    },
    "http" : {
      "properties" : {
        "authType" : {
          "type" : "keyword"
        },
        "authTypeCnt" : {
          "type" : "long"
        },
        "bodyMagic" : {
          "type" : "keyword"
        },
        "bodyMagicCnt" : {
          "type" : "long"
        },
        "clientVersion" : {
          "type" : "keyword"
        },
        "clientVersionCnt" : {
          "type" : "long"
        },
        "cookieKey" : {
          "type" : "keyword"
        },
        "cookieKeyCnt" : {
          "type" : "long"
        },
        "cookieValue" : {
          "type" : "keyword"
        },
        "cookieValueCnt" : {
          "type" : "long"
        },
        "filename" : {
          "type" : "keyword"
        },
        "filenameCnt" : {
          "type" : "long"
        },
        "host" : {
          "type" : "keyword",
          "copy_to" : [
            "http.hostTokens"
          ]
        },
        "hostCnt" : {
          "type" : "long"
        },
        "hostTokens" : {
          "type" : "text",
          "norms" : false,
          "analyzer" : "wordSplit"
        },
        "ja4h" : {
          "type" : "keyword"
        },
        "ja4hCnt" : {
          "type" : "long"
        },
        "ja4h_r" : {
          "type" : "keyword"
        },
        "ja4h_rCnt" : {
          "type" : "long"
        },
        "key" : {
          "type" : "keyword"
        },
        "keyCnt" : {
          "type" : "long"
        },
        "md5" : {
          "type" : "keyword"
        },
        "md5Cnt" : {
          "type" : "long"
        },
        "method" : {
          "type" : "keyword"
        },
        "methodCnt" : {
          "type" : "long"
        },
        "method-CONNECT" : {
          "type" : "long"
        },
        "method-DELETE" : {
          "type" : "long"
        },
        "method-GET" : {
          "type" : "long"
        },
        "method-HEAD" : {
          "type" : "long"
        },
        "method-OPTIONS" : {
          "type" : "long"
        },
        "method-POST" : {
          "type" : "long"
        },
        "method-PUT" : {
          "type" : "long"
        },
        "path" : {
          "type" : "keyword"
        },
        "pathCnt" : {
          "type" : "long"
        },
        "request-authorization" : {
          "type" : "keyword"
        },
        "request-authorizationCnt" : {
          "type" : "long"
        },
        "request-chad" : {
          "type" : "keyword"
        },
        "request-chadCnt" : {
          "type" : "long"
        },
        "request-content-type" : {
          "type" : "keyword"
        },
        "request-content-typeCnt" : {
          "type" : "long"
        },
        "request-origin" : {
          "type" : "keyword"
        },
        "request-referer" : {
          "type" : "keyword"
        },
        "request-refererCnt" : {
          "type" : "long"
        },
        "requestBody" : {
          "type" : "keyword"
        },
        "requestBodyLen" : {
          "type" : "long"
        },
        "requestBodyLenCnt" : {
          "type" : "long"
        },
        "requestHeader" : {
          "type" : "keyword"
        },
        "requestHeaderCnt" : {
          "type" : "long"
        },
        "requestHeaderValue" : {
          "type" : "keyword"
        },
        "requestHeaderValueCnt" : {
          "type" : "long"
        },
        "response-content-type" : {
          "type" : "keyword"
        },
        "response-content-typeCnt" : {
          "type" : "long"
        },
        "response-location" : {
          "type" : "keyword"
        },
        "response-server" : {
          "type" : "keyword"
        },
        "responseBodyLen" : {
          "type" : "long"
        },
        "responseBodyLenCnt" : {
          "type" : "long"
        },
        "responseHeader" : {
          "type" : "keyword"
        },
        "responseHeaderCnt" : {
          "type" : "long"
        },
        "responseHeaderValue" : {
          "type" : "keyword"
        },
        "responseHeaderValueCnt" : {
          "type" : "long"
        },
        "serverVersion" : {
          "type" : "keyword"
        },
        "serverVersionCnt" : {
          "type" : "long"
        },
        "sha256" : {
          "type" : "keyword"
        },
        "sha256Cnt" : {
          "type" : "long"
        },
        "statuscode" : {
          "type" : "long"
        },
        "statuscodeCnt" : {
          "type" : "long"
        },
        "uri" : {
          "type" : "keyword",
          "copy_to" : [
            "http.uriTokens"
          ]
        },
        "uriCnt" : {
          "type" : "long"
        },
        "uriTokens" : {
          "type" : "text",
          "norms" : false,
          "analyzer" : "wordSplit"
        },
        "user" : {
          "type" : "keyword"
        },
        "userCnt" : {
          "type" : "long"
        },
        "useragent" : {
          "type" : "keyword",
          "copy_to" : [
            "http.useragentTokens"
          ]
        },
        "useragentCnt" : {
          "type" : "long"
        },
        "useragentTokens" : {
          "type" : "text",
          "norms" : false,
          "analyzer" : "wordSplit"
        },
        "value" : {
          "type" : "keyword"
        },
        "valueCnt" : {
          "type" : "long"
        },
        "xffASN" : {
          "type" : "keyword"
        },
        "xffGEO" : {
          "type" : "keyword"
        },
        "xffIp" : {
          "type" : "ip"
        },
        "xffIpCnt" : {
          "type" : "long"
        },
        "xffRIR" : {
          "type" : "keyword"
        }
      }
    },
    "icmp" : {
      "properties" : {
        "code" : {
          "type" : "long"
        },
        "type" : {
          "type" : "long"
        }
      }
    },
    "iec104" : {
      "properties" : {
        "apdu" : {
          "type" : "keyword"
        },
        "apduCnt" : {
          "type" : "long"
        },
        "asduAddr" : {
          "type" : "long"
        },
        "asduAddrCnt" : {
          "type" : "long"
        },
        "cot" : {
          "type" : "long"
        },
        "cotCnt" : {
          "type" : "long"
        },
        "cotName" : {
          "type" : "keyword"
        },
        "cotNameCnt" : {
          "type" : "long"
        },
        "func" : {
          "type" : "keyword"
        },
        "funcCnt" : {
          "type" : "long"
        },
        "ioa" : {
          "type" : "long"
        },
        "ioaCnt" : {
          "type" : "long"
        },
        "typeName" : {
          "type" : "keyword"
        },
        "typeNameCnt" : {
          "type" : "long"
        },
        "typeid" : {
          "type" : "long"
        },
        "typeidCnt" : {
          "type" : "long"
        }
      }
    },
    "initRTT" : {
      "type" : "long"
    },
    "ipProtocol" : {
      "type" : "long"
    },
    "irc" : {
      "properties" : {
        "channel" : {
          "type" : "keyword"
        },
        "channelCnt" : {
          "type" : "long"
        },
        "nick" : {
          "type" : "keyword"
        },
        "nickCnt" : {
          "type" : "long"
        }
      }
    },
    "iscsi" : {
      "properties" : {
        "authMethod" : {
          "type" : "keyword"
        },
        "authMethodCnt" : {
          "type" : "long"
        },
        "chapUser" : {
          "type" : "keyword"
        },
        "chapUserCnt" : {
          "type" : "long"
        },
        "initiatorName" : {
          "type" : "keyword"
        },
        "initiatorNameCnt" : {
          "type" : "long"
        },
        "loginStatus" : {
          "type" : "keyword"
        },
        "loginStatusCnt" : {
          "type" : "long"
        },
        "lun" : {
          "type" : "long"
        },
        "lunCnt" : {
          "type" : "long"
        },
        "opcode" : {
          "type" : "long"
        },
        "opcodeCnt" : {
          "type" : "long"
        },
        "opcodeName" : {
          "type" : "keyword"
        },
        "opcodeNameCnt" : {
          "type" : "long"
        },
        "targetAddress" : {
          "type" : "keyword"
        },
        "targetAddressCnt" : {
          "type" : "long"
        },
        "targetAlias" : {
          "type" : "keyword"
        },
        "targetAliasCnt" : {
          "type" : "long"
        },
        "targetName" : {
          "type" : "keyword"
        },
        "targetNameCnt" : {
          "type" : "long"
        }
      }
    },
    "isakmp" : {
      "properties" : {
        "authMethod" : {
          "type" : "keyword"
        },
        "authMethodCnt" : {
          "type" : "long"
        },
        "dhGroup" : {
          "type" : "keyword"
        },
        "dhGroupCnt" : {
          "type" : "long"
        },
        "encryption" : {
          "type" : "keyword"
        },
        "encryptionCnt" : {
          "type" : "long"
        },
        "exchangeType" : {
          "type" : "keyword"
        },
        "exchangeTypeCnt" : {
          "type" : "long"
        },
        "hash" : {
          "type" : "keyword"
        },
        "hashCnt" : {
          "type" : "long"
        },
        "initiatorSpi" : {
          "type" : "keyword"
        },
        "initiatorSpiCnt" : {
          "type" : "long"
        },
        "responderSpi" : {
          "type" : "keyword"
        },
        "responderSpiCnt" : {
          "type" : "long"
        },
        "vendorId" : {
          "type" : "keyword"
        },
        "vendorIdCnt" : {
          "type" : "long"
        },
        "version" : {
          "type" : "keyword"
        },
        "versionCnt" : {
          "type" : "long"
        }
      }
    },
    "isis" : {
      "properties" : {
        "msgType" : {
          "type" : "keyword"
        }
      }
    },
    "krb5" : {
      "properties" : {
        "cname" : {
          "type" : "keyword"
        },
        "cnameCnt" : {
          "type" : "long"
        },
        "error" : {
          "type" : "keyword"
        },
        "errorCnt" : {
          "type" : "long"
        },
        "etype" : {
          "type" : "keyword"
        },
        "etypeCnt" : {
          "type" : "long"
        },
        "msgType" : {
          "type" : "keyword"
        },
        "msgTypeCnt" : {
          "type" : "long"
        },
        "options" : {
          "type" : "keyword"
        },
        "optionsCnt" : {
          "type" : "long"
        },
        "realm" : {
          "type" : "keyword"
        },
        "realmCnt" : {
          "type" : "long"
        },
        "replyEtype" : {
          "type" : "keyword"
        },
        "replyEtypeCnt" : {
          "type" : "long"
        },
        "sname" : {
          "type" : "keyword"
        },
        "snameCnt" : {
          "type" : "long"
        },
        "ticketEtype" : {
          "type" : "keyword"
        },
        "ticketEtypeCnt" : {
          "type" : "long"
        }
      }
    },
    "lastPacket" : {
      "type" : "date"
    },
    "packetRange" : {
      "type" : "date_range"
    },
    "ldap" : {
      "properties" : {
        "authtype" : {
          "type" : "keyword"
        },
        "authtypeCnt" : {
          "type" : "long"
        },
        "bindname" : {
          "type" : "keyword"
        },
        "bindnameCnt" : {
          "type" : "long"
        },
        "filter" : {
          "type" : "keyword"
        },
        "filterCnt" : {
          "type" : "long"
        },
        "object" : {
          "type" : "keyword"
        },
        "objectCnt" : {
          "type" : "long"
        },
        "op" : {
          "type" : "keyword"
        },
        "opCnt" : {
          "type" : "long"
        },
        "result" : {
          "type" : "keyword"
        },
        "resultCnt" : {
          "type" : "long"
        }
      }
    },
    "length" : {
      "type" : "long"
    },
    "mysql" : {
      "properties" : {
        "user" : {
          "type" : "keyword"
        },
        "version" : {
          "type" : "keyword"
        }
      }
    },
    "dnp3" : {
      "properties" : {
        "dst" : {
          "type" : "long"
        },
        "dstCnt" : {
          "type" : "long"
        },
        "func" : {
          "type" : "long"
        },
        "funcCnt" : {
          "type" : "long"
        },
        "funcName" : {
          "type" : "keyword"
        },
        "funcNameCnt" : {
          "type" : "long"
        },
        "object" : {
          "type" : "keyword"
        },
        "objectCnt" : {
          "type" : "long"
        },
        "src" : {
          "type" : "long"
        },
        "srcCnt" : {
          "type" : "long"
        }
      }
    },
    "enip" : {
      "properties" : {
        "cipStatus" : {
          "type" : "keyword"
        },
        "cipStatusCnt" : {
          "type" : "long"
        },
        "class" : {
          "type" : "keyword"
        },
        "classCnt" : {
          "type" : "long"
        },
        "command" : {
          "type" : "keyword"
        },
        "commandCnt" : {
          "type" : "long"
        },
        "deviceType" : {
          "type" : "keyword"
        },
        "deviceTypeCnt" : {
          "type" : "long"
        },
        "product" : {
          "type" : "keyword"
        },
        "productCnt" : {
          "type" : "long"
        },
        "service" : {
          "type" : "keyword"
        },
        "serviceCnt" : {
          "type" : "long"
        },
        "status" : {
          "type" : "long"
        },
        "statusCnt" : {
          "type" : "long"
        },
        "vendor" : {
          "type" : "keyword"
        },
        "vendorCnt" : {
          "type" : "long"
        }
      }
    },
    "m3ua" : {
      "properties" : {
        "si" : {
          "type" : "long"
        },
        "siCnt" : {
          "type" : "long"
        }
      }
    },
    "mms" : {
      "properties" : {
        "domain" : {
          "type" : "keyword"
        },
        "domainCnt" : {
          "type" : "long"
        },
        "invokeId" : {
          "type" : "long"
        },
        "invokeIdCnt" : {
          "type" : "long"
        },
        "item" : {
          "type" : "keyword"
        },
        "itemCnt" : {
          "type" : "long"
        },
        "pduType" : {
          "type" : "keyword"
        },
        "pduTypeCnt" : {
          "type" : "long"
        },
        "service" : {
          "type" : "keyword"
        },
        "serviceCnt" : {
          "type" : "long"
        }
      }
    },
    "modbus" : {
      "properties" : {
        "address" : {
          "type" : "long"
        },
        "addressCnt" : {
          "type" : "long"
        },
        "exccode" : {
          "type" : "long"
        },
        "exccodeCnt" : {
          "type" : "long"
        },
        "funccode" : {
          "type" : "long"
        },
        "funccodeCnt" : {
          "type" : "long"
        },
        "protocolid" : {
          "type" : "long"
        },
        "transactionid" : {
          "type" : "long"
        },
        "transactionidCnt" : {
          "type" : "long"
        },
        "unitid" : {
          "type" : "long"
        },
        "value" : {
          "type" : "long"
        },
        "valueCnt" : {
          "type" : "long"
        }
      }
    },
    "mqtt" : {
      "properties" : {
        "clientId" : {
          "type" : "keyword"
        },
        "clientIdCnt" : {
          "type" : "long"
        },
        "connackCode" : {
          "type" : "long"
        },
        "connackCodeCnt" : {
          "type" : "long"
        },
        "flags" : {
          "type" : "keyword"
        },
        "flagsCnt" : {
          "type" : "long"
        },
        "payloadLen" : {
          "type" : "long"
        },
        "payloadLenCnt" : {
          "type" : "long"
        },
        "qos" : {
          "type" : "long"
        },
        "qosCnt" : {
          "type" : "long"
        },
        "topic" : {
          "type" : "keyword"
        },
        "topicCnt" : {
          "type" : "long"
        },
        "type" : {
          "type" : "keyword"
        },
        "typeCnt" : {
          "type" : "long"
        },
        "version" : {
          "type" : "keyword"
        },
        "versionCnt" : {
          "type" : "long"
        },
        "willTopic" : {
          "type" : "keyword"
        },
        "willTopicCnt" : {
          "type" : "long"
        }
      }
    },
    "nbns" : {
      "properties" : {
        "ASN" : {
          "type" : "keyword"
        },
        "GEO" : {
          "type" : "keyword"
        },
        "RIR" : {
          "type" : "keyword"
        },
        "host" : {
          "type" : "keyword"
        },
        "hostCnt" : {
          "type" : "long"
        },
        "ip" : {
          "type" : "ip"
        },
        "ipCnt" : {
          "type" : "long"
        },
        "name" : {
          "type" : "keyword"
        },
        "nameCnt" : {
          "type" : "long"
        },
        "queryHost" : {
          "type" : "keyword"
        },
        "queryHostCnt" : {
          "type" : "long"
        },
        "queryType" : {
          "type" : "keyword"
        },
        "queryTypeCnt" : {
          "type" : "long"
        }
      }
    },
    "nfs" : {
      "properties" : {
        "filename" : {
          "type" : "keyword"
        },
        "filenameCnt" : {
          "type" : "long"
        },
        "procedure" : {
          "type" : "long"
        },
        "procedureCnt" : {
          "type" : "long"
        },
        "procedureName" : {
          "type" : "keyword"
        },
        "procedureNameCnt" : {
          "type" : "long"
        },
        "version" : {
          "type" : "long"
        },
        "versionCnt" : {
          "type" : "long"
        }
      }
    },
    "ntlm" : {
      "properties" : {
        "dnsComputerName" : {
          "type" : "keyword"
        },
        "dnsComputerNameCnt" : {
          "type" : "long"
        },
        "dnsDomainName" : {
          "type" : "keyword"
        },
        "dnsDomainNameCnt" : {
          "type" : "long"
        },
        "dnsTreeName" : {
          "type" : "keyword"
        },
        "dnsTreeNameCnt" : {
          "type" : "long"
        },
        "domain" : {
          "type" : "keyword"
        },
        "domainCnt" : {
          "type" : "long"
        },
        "host" : {
          "type" : "keyword"
        },
        "hostCnt" : {
          "type" : "long"
        },
        "nbComputerName" : {
          "type" : "keyword"
        },
        "nbComputerNameCnt" : {
          "type" : "long"
        },
        "nbDomainName" : {
          "type" : "keyword"
        },
        "nbDomainNameCnt" : {
          "type" : "long"
        },
        "result" : {
          "type" : "keyword"
        },
        "resultCnt" : {
          "type" : "long"
        },
        "targetName" : {
          "type" : "keyword"
        },
        "targetNameCnt" : {
          "type" : "long"
        },
        "type" : {
          "type" : "long"
        },
        "typeCnt" : {
          "type" : "long"
        },
        "version" : {
          "type" : "keyword"
        },
        "versionCnt" : {
          "type" : "long"
        }
      }
    },
    "ntp" : {
      "properties" : {
        "extensions" : {
          "type" : "long"
        },
        "extensionsCnt" : {
          "type" : "long"
        },
        "ja4n" : {
          "type" : "keyword"
        },
        "ja4nCnt" : {
          "type" : "long"
        },
        "mode" : {
          "type" : "keyword"
        },
        "modeCnt" : {
          "type" : "long"
        },
        "orgTime" : {
          "type" : "keyword"
        },
        "orgTimeCnt" : {
          "type" : "long"
        },
        "poll" : {
          "type" : "long"
        },
        "pollCnt" : {
          "type" : "long"
        },
        "precision" : {
          "type" : "long"
        },
        "precisionCnt" : {
          "type" : "long"
        },
        "recTime" : {
          "type" : "keyword"
        },
        "recTimeCnt" : {
          "type" : "long"
        },
        "refId" : {
          "type" : "keyword"
        },
        "refIdCnt" : {
          "type" : "long"
        },
        "refTime" : {
          "type" : "keyword"
        },
        "refTimeCnt" : {
          "type" : "long"
        },
        "rootDelay" : {
          "type" : "long"
        },
        "rootDelayCnt" : {
          "type" : "long"
        },
        "rootDispersion" : {
          "type" : "long"
        },
        "rootDispersionCnt" : {
          "type" : "long"
        },
        "stratum" : {
          "type" : "keyword"
        },
        "stratumCnt" : {
          "type" : "long"
        },
        "stratumNum" : {
          "type" : "long"
        },
        "stratumNumCnt" : {
          "type" : "long"
        },
        "version" : {
          "type" : "long"
        },
        "versionCnt" : {
          "type" : "long"
        },
        "xmtTime" : {
          "type" : "keyword"
        },
        "xmtTimeCnt" : {
          "type" : "long"
        }
      }
    },
    "node" : {
      "type" : "keyword"
    },
    "opcua" : {
      "properties" : {
        "endpointUrl" : {
          "type" : "keyword"
        },
        "endpointUrlCnt" : {
          "type" : "long"
        },
        "securityPolicyUri" : {
          "type" : "keyword"
        },
        "securityPolicyUriCnt" : {
          "type" : "long"
        }
      }
    },
    "ospf" : {
      "properties" : {
        "msgType" : {
          "type" : "keyword"
        },
        "routerId" : {
          "type" : "keyword"
        },
        "areaId" : {
          "type" : "keyword"
        }
      }
    },
    "oracle" : {
      "properties" : {
        "host" : {
          "type" : "keyword",
          "copy_to" : [
            "oracle.hostTokens"
          ]
        },
        "hostCnt" : {
          "type" : "long"
        },
        "hostTokens" : {
          "type" : "text",
          "norms" : false,
          "analyzer" : "wordSplit"
        },
        "service" : {
          "type" : "keyword"
        },
        "user" : {
          "type" : "keyword"
        }
      }
    },
    "packetLen" : {
      "type" : "integer",
      "index" : false
    },
    "packetPos" : {
      "type" : "long",
      "index" : false
    },
    "postgresql" : {
      "properties" : {
        "app" : {
          "type" : "keyword"
        },
        "db" : {
          "type" : "keyword"
        },
        "user" : {
          "type" : "keyword"
        }
      }
    },
    "pana" : {
      "properties" : {
        "msgType" : {
          "type" : "keyword"
        },
        "msgTypeCnt" : {
          "type" : "long"
        },
        "sessionId" : {
          "type" : "keyword"
        },
        "sessionIdCnt" : {
          "type" : "long"
        },
        "user" : {
          "type" : "keyword"
        },
        "userCnt" : {
          "type" : "long"
        }
      }
    },
    "ptp" : {
      "properties" : {
        "clockId" : {
          "type" : "keyword"
        },
        "clockIdCnt" : {
          "type" : "long"
        },
        "msgType" : {
          "type" : "keyword"
        },
        "msgTypeCnt" : {
          "type" : "long"
        }
      }
    },
    "profinet" : {
      "properties" : {
        "ASN" : {
          "type" : "keyword"
        },
        "GEO" : {
          "type" : "keyword"
        },
        "RIR" : {
          "type" : "keyword"
        },
        "cmInterface" : {
          "type" : "keyword"
        },
        "cmInterfaceCnt" : {
          "type" : "long"
        },
        "cmService" : {
          "type" : "keyword"
        },
        "cmServiceCnt" : {
          "type" : "long"
        },
        "deviceId" : {
          "type" : "long"
        },
        "deviceIdCnt" : {
          "type" : "long"
        },
        "frame" : {
          "type" : "keyword"
        },
        "frameCnt" : {
          "type" : "long"
        },
        "ip" : {
          "type" : "ip"
        },
        "ipCnt" : {
          "type" : "long"
        },
        "option" : {
          "type" : "keyword"
        },
        "optionCnt" : {
          "type" : "long"
        },
        "service" : {
          "type" : "keyword"
        },
        "serviceCnt" : {
          "type" : "long"
        },
        "stationName" : {
          "type" : "keyword"
        },
        "stationNameCnt" : {
          "type" : "long"
        },
        "vendorId" : {
          "type" : "long"
        },
        "vendorIdCnt" : {
          "type" : "long"
        },
        "vendorValue" : {
          "type" : "keyword"
        },
        "vendorValueCnt" : {
          "type" : "long"
        }
      }
    },
    "protocol" : {
      "type" : "keyword"
    },
    "protocolCnt" : {
      "type" : "long"
    },
    "protocolConfirmed" : {
      "type" : "keyword"
    },
    "quic" : {
      "properties" : {
        "host" : {
          "type" : "keyword",
          "copy_to" : [
            "quic.hostTokens"
          ]
        },
        "hostCnt" : {
          "type" : "long"
        },
        "hostTokens" : {
          "type" : "text",
          "norms" : false,
          "analyzer" : "wordSplit"
        },
        "useragent" : {
          "type" : "keyword",
          "copy_to" : [
            "quic.useragentTokens"
          ]
        },
        "useragentCnt" : {
          "type" : "long"
        },
        "useragentTokens" : {
          "type" : "text",
          "norms" : false,
          "analyzer" : "wordSplit"
        },
        "version" : {
          "type" : "keyword"
        },
        "versionCnt" : {
          "type" : "long"
        }
      }
    },
    "radius" : {
      "properties" : {
        "endpointASN" : {
          "type" : "keyword"
        },
        "endpointGEO" : {
          "type" : "keyword"
        },
        "endpointIp" : {
          "type" : "ip"
        },
        "endpointIpCnt" : {
          "type" : "long"
        },
        "endpointRIR" : {
          "type" : "keyword"
        },
        "framedASN" : {
          "type" : "keyword"
        },
        "framedGEO" : {
          "type" : "keyword"
        },
        "framedIp" : {
          "type" : "ip"
        },
        "framedIpCnt" : {
          "type" : "long"
        },
        "framedRIR" : {
          "type" : "keyword"
        },
        "mac" : {
          "type" : "keyword"
        },
        "macCnt" : {
          "type" : "long"
        },
        "msgType" : {
          "type" : "keyword"
        },
        "msgTypeCnt" : {
          "type" : "long"
        },
        "nasASN" : {
          "type" : "keyword"
        },
        "nasGEO" : {
          "type" : "keyword"
        },
        "nasIp" : {
          "type" : "ip"
        },
        "nasIpCnt" : {
          "type" : "long"
        },
        "nasRIR" : {
          "type" : "keyword"
        },
        "nasPort" : {
          "type" : "long"
        },
        "nasPortCnt" : {
          "type" : "long"
        },
        "user" : {
          "type" : "keyword"
        }
      }
    },
    "rdp" : {
      "properties" : {
        "clientBuild" : {
          "type" : "long"
        },
        "clientBuildCnt" : {
          "type" : "long"
        },
        "clientName" : {
          "type" : "keyword"
        },
        "clientNameCnt" : {
          "type" : "long"
        },
        "keyboardLayout" : {
          "type" : "keyword"
        },
        "keyboardLayoutCnt" : {
          "type" : "long"
        },
        "requestedProtocols" : {
          "type" : "keyword"
        },
        "requestedProtocolsCnt" : {
          "type" : "long"
        },
        "selectedProtocol" : {
          "type" : "keyword"
        },
        "selectedProtocolCnt" : {
          "type" : "long"
        }
      }
    },
    "rtp" : {
      "properties" : {
        "jitter" : {
          "type" : "float"
        },
        "jitterMax" : {
          "type" : "float"
        },
        "loss" : {
          "type" : "float"
        },
        "lost" : {
          "type" : "long"
        },
        "mos" : {
          "type" : "float"
        },
        "packets" : {
          "type" : "long"
        },
        "payloadType" : {
          "type" : "keyword"
        },
        "payloadTypeCnt" : {
          "type" : "long"
        },
        "ssrc" : {
          "type" : "keyword"
        },
        "ssrcCnt" : {
          "type" : "long"
        }
      }
    },
    "rootId" : {
      "type" : "keyword"
    },
    "segmentCnt" : {
      "type" : "long"
    },
    "ssdp" : {
      "properties" : {
        "location" : {
          "type" : "keyword"
        },
        "locationCnt" : {
          "type" : "long"
        },
        "nt" : {
          "type" : "keyword"
        },
        "ntCnt" : {
          "type" : "long"
        },
        "server" : {
          "type" : "keyword"
        },
        "serverCnt" : {
          "type" : "long"
        },
        "st" : {
          "type" : "keyword"
        },
        "stCnt" : {
          "type" : "long"
        },
        "userAgent" : {
          "type" : "keyword"
        },
        "userAgentCnt" : {
          "type" : "long"
        },
        "usn" : {
          "type" : "keyword"
        },
        "usnCnt" : {
          "type" : "long"
        }
      }
    },
    "rpc" : {
      "properties" : {
        "program" : {
          "type" : "long"
        },
        "programCnt" : {
          "type" : "long"
        }
      }
    },
    "sctp" : {
      "properties" : {
        "protoId" : {
          "type" : "keyword"
        }
      }
    },
    "sccp" : {
      "properties" : {
        "dst" : {
          "type" : "long"
        },
        "dstCnt" : {
          "type" : "long"
        },
        "src" : {
          "type" : "long"
        },
        "srcCnt" : {
          "type" : "long"
        }
      }
    },
    "sip" : {
      "properties" : {
        "callid" : {
          "type" : "keyword"
        },
        "callidCnt" : {
          "type" : "long"
        },
        "codec" : {
          "type" : "keyword"
        },
        "codecCnt" : {
          "type" : "long"
        },
        "contact" : {
          "type" : "keyword"
        },
        "contactCnt" : {
          "type" : "long"
        },
        "from" : {
          "type" : "keyword"
        },
        "fromCnt" : {
          "type" : "long"
        },
        "mediaASN" : {
          "type" : "keyword"
        },
        "mediaGEO" : {
          "type" : "keyword"
        },
        "mediaIp" : {
          "type" : "ip"
        },
        "mediaIpCnt" : {
          "type" : "long"
        },
        "mediaPort" : {
          "type" : "long"
        },
        "mediaPortCnt" : {
          "type" : "long"
        },
        "mediaRIR" : {
          "type" : "keyword"
        },
        "method" : {
          "type" : "keyword"
        },
        "methodCnt" : {
          "type" : "long"
        },
        "statuscode" : {
          "type" : "long"
        },
        "statuscodeCnt" : {
          "type" : "long"
        },
        "to" : {
          "type" : "keyword"
        },
        "toCnt" : {
          "type" : "long"
        },
        "user" : {
          "type" : "keyword"
        },
        "userCnt" : {
          "type" : "long"
        },
        "useragent" : {
          "type" : "keyword"
        },
        "useragentCnt" : {
          "type" : "long"
        },
        "via" : {
          "type" : "keyword"
        },
        "viaCnt" : {
          "type" : "long"
        }
      }
    },
    "s7comm" : {
      "properties" : {
        "errorClass" : {
          "type" : "long"
        },
        "errorClassCnt" : {
          "type" : "long"
        },
        "errorCode" : {
          "type" : "long"
        },
        "errorCodeCnt" : {
          "type" : "long"
        },
        "func" : {
          "type" : "long"
        },
        "funcCnt" : {
          "type" : "long"
        },
        "funcName" : {
          "type" : "keyword"
        },
        "funcNameCnt" : {
          "type" : "long"
        },
        "opcode" : {
          "type" : "long"
        },
        "opcodeCnt" : {
          "type" : "long"
        },
        "pduref" : {
          "type" : "long"
        },
        "pdurefCnt" : {
          "type" : "long"
        },
        "rosctr" : {
          "type" : "long"
        },
        "rosctrCnt" : {
          "type" : "long"
        }
      }
    },
    "smb" : {
      "properties" : {
        "dialect" : {
          "type" : "keyword"
        },
        "domain" : {
          "type" : "keyword"
        },
        "domainCnt" : {
          "type" : "long"
        },
        "filename" : {
          "type" : "keyword"
        },
        "filenameCnt" : {
          "type" : "long"
        },
        "filenameDeleted" : {
          "type" : "keyword"
        },
        "filenameDeletedCnt" : {
          "type" : "long"
        },
        "filenameRenamed" : {
          "type" : "keyword"
        },
        "filenameRenamedCnt" : {
          "type" : "long"
        },
        "host" : {
          "type" : "keyword",
          "copy_to" : [
            "smb.hostTokens"
          ]
        },
        "hostCnt" : {
          "type" : "long"
        },
        "hostTokens" : {
          "type" : "text",
          "norms" : false,
          "analyzer" : "wordSplit"
        },
        "os" : {
          "type" : "keyword"
        },
        "osCnt" : {
          "type" : "long"
        },
        "share" : {
          "type" : "keyword"
        },
        "shareCnt" : {
          "type" : "long"
        },
        "status" : {
          "type" : "keyword"
        },
        "statusCnt" : {
          "type" : "long"
        },
        "user" : {
          "type" : "keyword"
        },
        "userCnt" : {
          "type" : "long"
        },
        "version" : {
          "type" : "keyword"
        },
        "versionCnt" : {
          "type" : "long"
        }
      }
    },
    "tds" : {
      "properties" : {
        "encryption" : {
          "type" : "keyword"
        },
        "encryptionCnt" : {
          "type" : "long"
        },
        "instance" : {
          "type" : "keyword"
        },
        "instanceCnt" : {
          "type" : "long"
        },
        "version" : {
          "type" : "keyword"
        },
        "versionCnt" : {
          "type" : "long"
        }
      }
    },
    "snmp" : {
      "properties" : {
        "community" : {
          "type" : "keyword"
        },
        "communityCnt" : {
          "type" : "long"
        },
        "engineId" : {
          "type" : "keyword"
        },
        "engineIdCnt" : {
          "type" : "long"
        },
        "error" : {
          "type" : "keyword"
        },
        "errorCnt" : {
          "type" : "long"
        },
        "secLevel" : {
          "type" : "keyword"
        },
        "secLevelCnt" : {
          "type" : "long"
        },
        "trapOid" : {
          "type" : "keyword"
        },
        "trapOidCnt" : {
          "type" : "long"
        },
        "type" : {
          "type" : "keyword"
        },
        "typeCnt" : {
          "type" : "long"
        },
        "variable" : {
          "type" : "keyword"
        },
        "variableCnt" : {
          "type" : "long"
        },
        "version" : {
          "type" : "long"
        },
        "versionCnt" : {
          "type" : "long"
        }
      }
    },
    "socks" : {
      "properties" : {
        "ASN" : {
          "type" : "keyword"
        },
        "GEO" : {
          "type" : "keyword"
        },
        "RIR" : {
          "type" : "keyword"
        },
        "boundASN" : {
          "type" : "keyword"
        },
        "boundGEO" : {
          "type" : "keyword"
        },
        "boundIp" : {
          "type" : "ip"
        },
        "boundIpCnt" : {
          "type" : "long"
        },
        "boundPort" : {
          "type" : "long"
        },
        "boundPortCnt" : {
          "type" : "long"
        },
        "boundRIR" : {
          "type" : "keyword"
        },
        "host" : {
          "type" : "keyword",
          "copy_to" : [
            "socks.hostTokens"
          ]
        },
        "hostCnt" : {
          "type" : "long"
        },
        "hostTokens" : {
          "type" : "text",
          "norms" : false,
          "analyzer" : "wordSplit"
        },
        "ip" : {
          "type" : "ip"
        },
        "port" : {
          "type" : "long"
        },
        "status" : {
          "type" : "keyword"
        },
        "statusCnt" : {
          "type" : "long"
        },
        "user" : {
          "type" : "keyword"
        },
        "version" : {
          "type" : "long"
        },
        "versionCnt" : {
          "type" : "long"
        }
      }
    },
    "srcOui" : {
      "type" : "keyword"
    },
    "srcOuiCnt" : {
      "type" : "long"
    },
    "srcPayload8" : {
      "type" : "keyword"
    },
    "srcRIR" : {
      "type" : "keyword"
    },
    "stun" : {
      "properties" : {
        "attributes" : {
          "type" : "keyword"
        },
        "attributesCnt" : {
          "type" : "long"
        },
        "error" : {
          "type" : "long"
        },
        "errorCnt" : {
          "type" : "long"
        },
        "mappedASN" : {
          "type" : "keyword"
        },
        "mappedGEO" : {
          "type" : "keyword"
        },
        "mappedIp" : {
          "type" : "ip"
        },
        "mappedIpCnt" : {
          "type" : "long"
        },
        "mappedRIR" : {
          "type" : "keyword"
        },
        "mappedPort" : {
          "type" : "long"
        },
        "mappedPortCnt" : {
          "type" : "long"
        },
        "realm" : {
          "type" : "keyword"
        },
        "realmCnt" : {
          "type" : "long"
        },
        "software" : {
          "type" : "keyword"
        },
        "softwareCnt" : {
          "type" : "long"
        },
        "type" : {
          "type" : "keyword"
        },
        "typeCnt" : {
          "type" : "long"
        },
        "username" : {
          "type" : "keyword"
        },
        "usernameCnt" : {
          "type" : "long"
        },
        "xorMappedASN" : {
          "type" : "keyword"
        },
        "xorMappedGEO" : {
          "type" : "keyword"
        },
        "xorMappedIp" : {
          "type" : "ip"
        },
        "xorMappedIpCnt" : {
          "type" : "long"
        },
        "xorMappedRIR" : {
          "type" : "keyword"
        },
        "xorMappedPort" : {
          "type" : "long"
        },
        "xorMappedPortCnt" : {
          "type" : "long"
        },
        "xorPeerASN" : {
          "type" : "keyword"
        },
        "xorPeerGEO" : {
          "type" : "keyword"
        },
        "xorPeerIp" : {
          "type" : "ip"
        },
        "xorPeerIpCnt" : {
          "type" : "long"
        },
        "xorPeerRIR" : {
          "type" : "keyword"
        },
        "xorPeerPort" : {
          "type" : "long"
        },
        "xorPeerPortCnt" : {
          "type" : "long"
        },
        "xorRelayedASN" : {
          "type" : "keyword"
        },
        "xorRelayedGEO" : {
          "type" : "keyword"
        },
        "xorRelayedIp" : {
          "type" : "ip"
        },
        "xorRelayedIpCnt" : {
          "type" : "long"
        },
        "xorRelayedRIR" : {
          "type" : "keyword"
        },
        "xorRelayedPort" : {
          "type" : "long"
        },
        "xorRelayedPortCnt" : {
          "type" : "long"
        }
      }
    },
    "ssh" : {
      "properties" : {
        "auth" : {
          "type" : "keyword"
        },
        "cipher" : {
          "type" : "keyword"
        },
        "cipherCnt" : {
          "type" : "long"
        },
        "clientVersion" : {
          "type" : "keyword"
        },
        "clientVersionCnt" : {
          "type" : "long"
        },
        "compression" : {
          "type" : "keyword"
        },
        "compressionCnt" : {
          "type" : "long"
        },
        "hassh" : {
          "type" : "keyword"
        },
        "hasshCnt" : {
          "type" : "long"
        },
        "hasshServer" : {
          "type" : "keyword"
        },
        "hasshServerCnt" : {
          "type" : "long"
        },
        "hostKeyAlg" : {
          "type" : "keyword"
        },
        "hostKeyAlgCnt" : {
          "type" : "long"
        },
        "ja4ssh" : {
          "type" : "keyword"
        },
        "ja4sshCnt" : {
          "type" : "long"
        },
        "kex" : {
          "type" : "keyword"
        },
        "kexCnt" : {
          "type" : "long"
        },
        "key" : {
          "type" : "keyword"
        },
        "keyCnt" : {
          "type" : "long"
        },
        "mac" : {
          "type" : "keyword"
        },
        "macCnt" : {
          "type" : "long"
        },
        "serverVersion" : {
          "type" : "keyword"
        },
        "serverVersionCnt" : {
          "type" : "long"
        },
        "version" : {
          "type" : "keyword"
        },
        "versionCnt" : {
          "type" : "long"
        }
      }
    },
    "suricata" : {
      "properties" : {
        "action" : {
          "type" : "keyword"
        },
        "actionCnt" : {
          "type" : "long"
        },
        "category" : {
          "type" : "keyword"
        },
        "categoryCnt" : {
          "type" : "long"
        },
        "flowId" : {
          "type" : "keyword"
        },
        "flowIdCnt" : {
          "type" : "long"
        },
        "gid" : {
          "type" : "long"
        },
        "gidCnt" : {
          "type" : "long"
        },
        "severity" : {
          "type" : "long"
        },
        "severityCnt" : {
          "type" : "long"
        },
        "signature" : {
          "type" : "keyword"
        },
        "signatureCnt" : {
          "type" : "long"
        },
        "signatureId" : {
          "type" : "long"
        },
        "signatureIdCnt" : {
          "type" : "long"
        }
      }
    },
    "synchrophasor" : {
      "properties" : {
        "cmd" : {
          "type" : "long"
        },
        "cmdCnt" : {
          "type" : "long"
        },
        "dataRate" : {
          "type" : "long"
        },
        "dataRateCnt" : {
          "type" : "long"
        },
        "frameType" : {
          "type" : "keyword"
        },
        "frameTypeCnt" : {
          "type" : "long"
        },
        "idcode" : {
          "type" : "long"
        },
        "idcodeCnt" : {
          "type" : "long"
        },
        "numPMU" : {
          "type" : "long"
        },
        "numPMUCnt" : {
          "type" : "long"
        },
        "station" : {
          "type" : "keyword"
        },
        "stationCnt" : {
          "type" : "long"
        }
      }
    },
    "tags" : {
      "type" : "keyword"
    },
    "tagsCnt" : {
      "type" : "long"
    },
    "tcap" : {
      "properties" : {
        "opcode" : {
          "type" : "long"
        },
        "opcodeCnt" : {
          "type" : "long"
        }
      }
    },
    "tftp" : {
      "properties" : {
        "filename" : {
          "type" : "keyword"
        },
        "filenameCnt" : {
          "type" : "long"
        },
        "opcode" : {
          "type" : "keyword"
        },
        "opcodeCnt" : {
          "type" : "long"
        }
      }
    },
    "tcp" : {
      "properties" : {
        "ja4l" : {
          "type" : "keyword"
        },
        "ja4l-delta" : {
          "type" : "keyword"
        },
        "ja4ls" : {
          "type" : "keyword"
        },
        "ja4ls-delta" : {
          "type" : "keyword"
        },
        "ja4t" : {
          "type" : "keyword"
        },
        "ja4tCnt" : {
          "type" : "long"
        },
        "ja4ts" : {
          "type" : "keyword"
        },
        "ja4tsCnt" : {
          "type" : "long"
        }
      }
    },
    "tcpflags" : {
      "properties" : {
        "ack" : {
          "type" : "long"
        },
        "cwr" : {
          "type" : "long"
        },
        "dstZero" : {
          "type" : "long"
        },
        "ece" : {
          "type" : "long"
        },
        "fin" : {
          "type" : "long"
        },
        "ae" : {
          "type" : "long"
        },
        "psh" : {
          "type" : "long"
        },
        "rst" : {
          "type" : "long"
        },
        "srcZero" : {
          "type" : "long"
        },
        "syn" : {
          "type" : "long"
        },
        "syn-ack" : {
          "type" : "long"
        },
        "urg" : {
          "type" : "long"
        }
      }
    },
    "tcpSynValidated" : {
      "type" : "boolean"
    },
    "tcpSynAckValidated" : {
      "type" : "boolean"
    },
    "srcISNCnt" : {
      "type" : "long"
    },
    "tls" : {
      "properties" : {
        "alert" : {
          "type" : "keyword"
        },
        "alertCnt" : {
          "type" : "long"
        },
        "alpn" : {
          "type" : "keyword"
        },
        "alpnCnt" : {
          "type" : "long"
        },
        "cipher" : {
          "type" : "keyword"
        },
        "cipherCnt" : {
          "type" : "long"
        },
        "clientAlpn" : {
          "type" : "keyword"
        },
        "clientAlpnCnt" : {
          "type" : "long"
        },
        "dstSessionId" : {
          "type" : "keyword"
        },
        "group" : {
          "type" : "keyword"
        },
        "groupCnt" : {
          "type" : "long"
        },
        "handshake" : {
          "type" : "keyword"
        },
        "ja3" : {
          "type" : "keyword"
        },
        "ja3Cnt" : {
          "type" : "long"
        },
        "ja3s" : {
          "type" : "keyword"
        },
        "ja3sCnt" : {
          "type" : "long"
        },
        "ja3sstring" : {
          "type" : "keyword"
        },
        "ja3sstringCnt" : {
          "type" : "long"
        },
        "ja3string" : {
          "type" : "keyword"
        },
        "ja3stringCnt" : {
          "type" : "long"
        },
        "ja4" : {
          "type" : "keyword"
        },
        "ja4Cnt" : {
          "type" : "long"
        },
        "ja4_r" : {
          "type" : "keyword"
        },
        "ja4_rCnt" : {
          "type" : "long"
        },
        "ja4s" : {
          "type" : "keyword"
        },
        "ja4sCnt" : {
          "type" : "long"
        },
        "ja4s_r" : {
          "type" : "keyword"
        },
        "ja4s_rCnt" : {
          "type" : "long"
        },
        "srcSessionId" : {
          "type" : "keyword"
        },
        "version" : {
          "type" : "keyword"
        },
        "versionCnt" : {
          "type" : "long"
        }
      }
    },
    "totDataBytes" : {
      "type" : "long"
    },
    "user" : {
      "type" : "keyword"
    },
    "userCnt" : {
      "type" : "long"
    },
    "websocket" : {
      "properties" : {
        "opcode" : {
          "type" : "keyword"
        },
        "opcodeCnt" : {
          "type" : "long"
        },
        "closeCode" : {
          "type" : "long"
        },
        "closeCodeCnt" : {
          "type" : "long"
        },
        "closeReason" : {
          "type" : "keyword"
        },
        "closeReasonCnt" : {
          "type" : "long"
        },
        "textSample" : {
          "type" : "keyword"
        },
        "textSampleCnt" : {
          "type" : "long"
        },
        "frameCnt" : {
          "type" : "long"
        },
        "payloadBytes" : {
          "type" : "long"
        },
        "maskedFromClient" : {
          "type" : "long"
        }
      }
    },
    "zeekintel" : {
      "properties" : {
        "indicator" : {
          "type" : "keyword"
        },
        "indicator_type" : {
          "type" : "keyword"
        },
        "where" : {
          "type" : "keyword"
        },
        "source" : {
          "type" : "keyword"
        },
        "desc" : {
          "type" : "keyword"
        },
        "url" : {
          "type" : "keyword"
        }
      }
    },
    "zeekintelCnt" : {
      "type" : "long"
    }
  }
}
);

$REPLICAS = 0 if ($REPLICAS < 0);
my $shardsPerNode = ceil($SHARDS * ($REPLICAS+1) / $main::numberOfNodes);
$shardsPerNode = $SHARDSPERNODE if ($SHARDSPERNODE eq "null" || $SHARDSPERNODE > $shardsPerNode);

my $settings = '';
if ($DOHOTWARM) {
  $settings .= ',
      "routing.allocation.require.molochtype": "hot"';
}

if ($DOILM) {
  $settings .= qq/,
      "lifecycle.name": "${PREFIX}molochsessions"/;
}

if ($COMPRESSION) {
  $settings .= qq/,
      "codec": "${COMPRESSION}"/;
}

    my $template = qq(
{
  "index_patterns": "${PREFIX}sessions3-*",
  "settings": {
    "index": {
      "routing.allocation.total_shards_per_node": ${shardsPerNode}${settings},
      "refresh_interval": "${REFRESH}s",
      "number_of_shards": ${SHARDS},
      "number_of_replicas": ${REPLICAS},
      "mapping": {
        "total_fields": {
          "limit": 10000
        }
      },
      "analysis": {
        "analyzer": {
          "wordSplit": {
            "type": "custom",
            "tokenizer": "pattern",
            "filter": ["lowercase"]
          }
        }
      }
    }
  },
  "mappings": ${mapping},
  "order": 99
});

    logmsg "Creating sessions template\n" if ($verbose > 0);
    esPut("/_template/${PREFIX}sessions3_template?master_timeout=${ESTIMEOUT}s&pretty", $template);

    my $indices = esGet("/${PREFIX}sessions3-*/_alias", 1);

    if ($UPGRADEALLSESSIONS) {
        logmsg "Updating sessions3 mapping for ", scalar(keys %{$indices}), " indices\n" if (scalar(keys %{$indices}) != 0);
        # An index created before the template carried this keeps the default of
        # 1000, which the mapping is now bigger than. One call covers them all.
        esPut("/${PREFIX}sessions3-*/_settings?master_timeout=${ESTIMEOUT}s", '{"index.mapping.total_fields.limit": 10000}', 1);

        foreach my $i (keys %{$indices}) {
            progress("$i ");
            esPutIndexMapping($i, $mapping);
        }
        logmsg "\n" if (scalar(keys %{$indices}) != 0);
    }

    sessions3ECSTemplate();
}

################################################################################
sub historyUpdate
{
    my $mapping = '
{
  "_source": {"enabled": "true"},
  "dynamic": "strict",
  "properties": {
    "uiPage": {
      "type": "keyword"
    },
    "userId": {
      "type": "keyword"
    },
    "method": {
      "type": "keyword"
    },
    "api": {
      "type": "keyword"
    },
    "expression": {
      "type": "keyword"
    },
    "view": {
      "type": "object",
      "dynamic": "true"
    },
    "timestamp": {
      "type": "date",
      "format": "epoch_second"
    },
    "range": {
      "type": "integer"
    },
    "query": {
      "type": "keyword"
    },
    "queryTime": {
      "type": "integer"
    },
    "recordsReturned": {
      "type": "integer"
    },
    "recordsFiltered": {
      "type": "long"
    },
    "recordsTotal": {
      "type": "long"
    },
    "body": {
      "type": "object",
      "dynamic": "true",
      "enabled": "false"
    },
    "forcedExpression": {
      "type": "keyword"
    },
    "esQuery": {
      "type": "text",
      "index": "false"
    },
    "esQueryIndices": {
      "type": "text",
      "index": "false"
    }
  }
}';

my $settings = '';
if ($DOILM) {
  $settings .= qq/"lifecycle.name": "${PREFIX}molochhistory",
/;
}

 my $template = qq/
{
  "index_patterns": "${PREFIX}history_v1-*",
  "settings": {
      ${settings}
      "number_of_shards": 1,
      "number_of_replicas": 0,
      "auto_expand_replicas": "0-1"
    },
  "mappings": ${mapping}
}/;

logmsg "Creating history template\n" if ($verbose > 0);
esPut("/_template/${PREFIX}history_v1_template?master_timeout=${ESTIMEOUT}s&pretty", $template);

my $indices = esGet("/${PREFIX}history_v1-*/_alias", 1);

if ($UPGRADEALLSESSIONS) {
    logmsg "Updating history mapping for ", scalar(keys %{$indices}), " indices\n" if (scalar(keys %{$indices}) != 0);
    foreach my $i (keys %{$indices}) {
        progress("$i ");
        esPutIndexMapping($i, $mapping);
    }
    logmsg "\n" if (scalar(keys %{$indices}) != 0);
}

}
################################################################################

################################################################################
# Detection records capture writes, weekly like history
sub detectionsUpdate
{
    my $mapping = '
{
  "_source": {"enabled": "true"},
  "dynamic": "false",
  "properties": {
    "@timestamp": {"type": "date"},
    "message": {"type": "keyword", "ignore_above": 1024},
    "event": {
      "properties": {
        "kind": {"type": "keyword"},
        "category": {"type": "keyword"},
        "type": {"type": "keyword"},
        "module": {"type": "keyword"},
        "dataset": {"type": "keyword"},
        "id": {"type": "keyword"},
        "severity": {"type": "short"},
        "created": {"type": "date"}
      }
    },
    "rule": {
      "properties": {
        "id": {"type": "keyword"},
        "name": {"type": "keyword"},
        "ruleset": {"type": "keyword"},
        "category": {"type": "keyword"},
        "reference": {"type": "keyword"},
        "uuid": {"type": "keyword"},
        "version": {"type": "keyword"},
        "definition": {"type": "keyword", "index": false, "doc_values": false}
      }
    },
    "source": {"properties": {"ip": {"type": "ip"}, "port": {"type": "integer"}}},
    "destination": {"properties": {"ip": {"type": "ip"}, "port": {"type": "integer"}}},
    "network": {"properties": {"transport": {"type": "keyword"}, "community_id": {"type": "keyword"}}},
    "observer": {"properties": {"name": {"type": "keyword"}, "hostname": {"type": "keyword"}, "product": {"type": "keyword"}, "type": {"type": "keyword"}}},
    "vulnerability": {"properties": {"id": {"type": "keyword"}}},
    "threat": {"properties": {"framework": {"type": "keyword"}, "technique": {"properties": {"id": {"type": "keyword"}}}}},
    "arkime": {
      "properties": {
        "key": {"type": "keyword"},
        "scope": {"type": "keyword"},
        "sid": {"type": "long"},
        "severity": {"type": "keyword"},
        "node": {"type": "keyword"},
        "identifier": {"type": "keyword", "ignore_above": 1024},
        "session": {"properties": {"id": {"type": "keyword"}, "firstPacket": {"type": "date"}, "ipProtocol": {"type": "short"}, "flowId": {"type": "long"}}},
        "evidence": {"type": "object", "enabled": false}
      }
    },
    "seen": {"properties": {"first": {"type": "long"}, "last": {"type": "long"}, "count": {"type": "long"}, "updated": {"type": "long"}}},
    "triage": {
      "properties": {
        "status": {"type": "keyword"},
        "updated": {"type": "long"},
        "user": {"type": "keyword"},
        "history": {"type": "object", "enabled": false}
      }
    }
  }
}';

my $settings = '';
if ($DOILM) {
  $settings .= qq/"lifecycle.name": "${PREFIX}arkimedetections",
/;
}

 my $template = qq/
{
  "index_patterns": "${PREFIX}detections_v1-*",
  "settings": {
      ${settings}
      "codec": "best_compression",
      "number_of_shards": 1,
      "number_of_replicas": 0,
      "auto_expand_replicas": "0-1"
    },
  "mappings": ${mapping}
}/;

logmsg "Creating detections template\n" if ($verbose > 0);
esPut("/_template/${PREFIX}detections_v1_template?master_timeout=${ESTIMEOUT}s&pretty", $template);

my $indices = esGet("/${PREFIX}detections_v1-*/_alias", 1);

if ($UPGRADEALLSESSIONS) {
    foreach my $i (keys %{$indices}) {
        progress("$i ");
        esPutIndexMapping($i, $mapping);
    }
    logmsg "\n" if (scalar(keys %{$indices}) != 0);
}

}
################################################################################
sub huntsCreate
{
  my $settings = '
{
  "settings": {
    "index.priority": 30,
    "number_of_shards": 1,
    "number_of_replicas": 0,
    "auto_expand_replicas": "0-3"
  }
}';

  logmsg "Creating hunts_v30 index\n" if ($verbose > 0);
  esPut("/${PREFIX}hunts_v30?master_timeout=${ESTIMEOUT}s", $settings);
  esAlias("add", "hunts_v30", "hunts");
  huntsUpdate();
}

sub huntsUpdate
{
    my $mapping = '
{
  "_source": {"enabled": "true"},
  "dynamic": "strict",
  "properties": {
    "userId": {
      "type": "keyword"
    },
    "status": {
      "type": "keyword"
    },
    "name": {
      "type": "keyword"
    },
    "size": {
      "type": "integer"
    },
    "search": {
      "type": "keyword"
    },
    "searchType": {
      "type": "keyword"
    },
    "src": {
      "type": "boolean"
    },
    "dst": {
      "type": "boolean"
    },
    "type": {
      "type": "keyword"
    },
    "matchedSessions": {
      "type": "integer"
    },
    "searchedSessions": {
      "type": "integer"
    },
    "totalSessions": {
      "type": "integer"
    },
    "lastPacketTime": {
      "type": "date"
    },
    "created": {
      "type": "date"
    },
    "lastUpdated": {
      "type": "date"
    },
    "started": {
      "type": "date"
    },
    "query": {
      "type": "object",
      "dynamic": "true"
    },
    "errors": {
      "properties": {
        "value": {
          "type": "keyword"
        },
        "time": {
          "type": "date"
        },
        "node": {
          "type": "keyword"
        }
      }
    },
    "notifier": {
      "type": "keyword"
    },
    "unrunnable": {
      "type": "boolean"
    },
    "failedSessionIds": {
      "type": "keyword"
    },
    "users": {
      "type": "keyword"
    },
    "removed": {
      "type": "boolean"
    },
    "description": {
      "type": "text",
      "index": "false"
    },
    "roles": {
      "type": "keyword"
    },
    "live": {
      "type": "boolean"
    },
    "interval": {
      "type": "integer"
    },
    "caughtUp": {
      "type": "date"
    },
    "detection": {
      "properties": {
        "enabled": {"type": "boolean"},
        "name": {"type": "keyword"},
        "severity": {"type": "keyword"},
        "category": {"type": "keyword"},
        "ruleset": {"type": "keyword"},
        "message": {"type": "keyword"},
        "reference": {"type": "keyword"},
        "cve": {"type": "keyword"},
        "mitre": {"type": "keyword"},
        "scope": {"type": "keyword"},
        "window": {"type": "integer"}
      }
    }
  }
}';

logmsg "Setting hunts_v30 mapping\n" if ($verbose > 0);
esPut("/${PREFIX}hunts_v30/_mapping?master_timeout=${ESTIMEOUT}s&pretty", $mapping);
}
################################################################################

################################################################################
sub lookupsCreate
{
  my $settings = '
{
  "settings": {
    "index.priority": 30,
    "number_of_shards": 1,
    "number_of_replicas": 0,
    "auto_expand_replicas": "0-3"
  }
}';

  logmsg "Creating lookups_v30 index\n" if ($verbose > 0);
  esPut("/${PREFIX}lookups_v30?master_timeout=${ESTIMEOUT}s", $settings);
  esAlias("add", "lookups_v30", "lookups");
  lookupsUpdate();
}

sub lookupsUpdate
{
    my $mapping = '
{
  "_source": {"enabled": "true"},
  "dynamic": "strict",
  "properties": {
    "userId": {
      "type": "keyword"
    },
    "name": {
      "type": "keyword"
    },
    "description": {
      "type": "keyword"
    },
    "number": {
      "type": "integer"
    },
    "ip": {
      "type": "keyword"
    },
    "string": {
      "type": "keyword"
    },
    "locked": {
      "type": "boolean"
    },
    "system": {
      "type": "boolean"
    },
    "updateTime": {
      "type": "date"
    },
    "users": {
      "type": "keyword"
    },
    "roles": {
      "type": "keyword"
    },
    "editRoles": {
      "type": "keyword"
    }
  }
}';

logmsg "Setting lookups_v30 mapping\n" if ($verbose > 0);
esPut("/${PREFIX}lookups_v30/_mapping?master_timeout=${ESTIMEOUT}s&pretty", $mapping);

# update shared=true to roles=['arkimeUser']
my $json = esGet("/${PREFIX}lookups/_search?q=shared:true&size=1000");
foreach my $j (@{$json->{hits}->{hits}}) {
   delete $j->{_source}->{shared};
   $j->{_source}->{roles} = ["arkimeUser"];
   esPut("/${PREFIX}lookups/_doc/$j->{_id}", to_json($j->{_source}));
}

# Capture used the unowned and locked shortcuts, it now only uses system ones
if ($main::versionNumber >= 0 && $main::versionNumber < 91) {
    my $made = 0;
    $json = esGet("/${PREFIX}lookups/_search?size=10000");
    foreach my $j (@{$json->{hits}->{hits}}) {
        my $s = $j->{_source};
        next if (defined $s->{userId} && $s->{userId} ne "" && !$s->{locked});
        $s->{system} = \1;
        esPut("/${PREFIX}lookups/_doc/$j->{_id}", to_json($s));
        $made++;
    }
    if ($made) {
        my $mapping = esGet("/${PREFIX}lookups/_mapping");
        my $meta = $mapping->{(keys %{$mapping})[0]}->{mappings}->{_meta} // {};
        $meta->{version}++;
        esPut("/${PREFIX}lookups/_mapping", to_json({"_meta" => $meta}));
        logmsg "Made $made unowned or locked shortcuts system shortcuts\n";
    }
}
}
################################################################################

################################################################################
sub notifiersCreate
{
  my $settings = '
{
  "settings": {
    "index.priority": 30,
    "number_of_shards": 1,
    "number_of_replicas": 0,
    "auto_expand_replicas": "0-3"
  }
}';

  logmsg "Creating notifiers_v40 index\n" if ($verbose > 0);
  esPut("/${PREFIX}notifiers_v40?master_timeout=${ESTIMEOUT}s", $settings);
  esAlias("add", "notifiers_v40", "notifiers");
  notifiersUpdate();
}

sub notifiersUpdate
{
    my $mapping = '
{
  "_source": {"enabled": "true"},
  "dynamic": "true",
  "dynamic_templates": [
    {
      "string_template": {
        "match_mapping_type": "string",
        "mapping": {
          "type": "keyword"
        }
      }
    }
  ],
  "properties": {
    "name": {
      "type": "keyword"
    },
    "users": {
      "type": "keyword"
    },
    "roles": {
      "type": "keyword"
    },
    "user": {
      "type": "keyword"
    },
    "type": {
      "type": "keyword"
    },
    "created": {
      "type": "date"
    },
    "updated": {
      "type": "date"
    },
    "on": {
      "type": "boolean"
    },
    "alerts": {
      "type": "object",
      "properties": {
        "esRed": {
          "type": "boolean"
        },
        "esDown": {
          "type": "boolean"
        },
        "esDropped": {
          "type": "boolean"
        },
        "outOfDate": {
          "type": "boolean"
        },
        "noPackets": {
          "type": "boolean"
        }
      }
    }
  }
}';

logmsg "Setting notifiers_v40 mapping\n" if ($verbose > 0);
esPut("/${PREFIX}notifiers_v40/_mapping?master_timeout=${ESTIMEOUT}s&pretty", $mapping);
}

sub notifiersAddMissingProps
{
  # add missing alerts and on properties to the notifiers
  my $notifiers = esGet("/${PREFIX}notifiers/_search?size=10000");

  return if (!$notifiers->{hits}->{total}->{value});

  foreach my $notifier (@{$notifiers->{hits}->{hits}}) {
      # if alerts and on are not props add them
      my $id = $notifier->{_id};
      $notifier = $notifier->{_source};

      my $update = 0;
      if (!exists $notifier->{on}) {
        # viewer notifiers are off by default (on flag is used in parliament only)
        $notifier->{on} = \0;
        $update = 1;
      }
      if (!exists $notifier->{alerts}) {
        # viewer alerts are all off by default (alerts are used in parliament only)
        $notifier->{alerts} = {};
        $notifier->{alerts}->{esRed} = \0;
        $notifier->{alerts}->{esDown} = \0;
        $notifier->{alerts}->{esDropped} = \0;
        $notifier->{alerts}->{outOfDate} = \0;
        $notifier->{alerts}->{noPackets} = \0;
        $update = 1;
      }

      esPost("/${PREFIX}notifiers/_doc/${id}", to_json($notifier)) if ($update);
  }
}
################################################################################

################################################################################
sub parliamentCreate
{
  my $settings = '
{
  "settings": {
    "index.priority": 30,
    "number_of_shards": 1,
    "number_of_replicas": 0,
    "auto_expand_replicas": "0-3"
  }
}';

  logmsg "Creating parliament_v50 index\n" if ($verbose > 0);
  esPut("/${PREFIX}parliament_v50?master_timeout=${ESTIMEOUT}s", $settings);
  esAlias("add", "parliament_v50", "parliament");
  parliamentUpdate();
}

sub parliamentUpdate
{
    my $mapping = '
{
  "_source": {"enabled": "true"},
  "dynamic": "strict",
  "dynamic_templates": [
    {
      "string_template": {
        "match_mapping_type": "string",
        "mapping": {
          "type": "keyword"
        }
      }
    }
  ],
  "properties": {
    "name": {
      "type": "keyword"
    },
    "settings": {
      "type": "object",
      "dynamic": "true",
      "enabled": "false"
    },
    "groups": {
      "type": "object",
      "properties": {
        "title": {
          "type": "keyword"
        },
        "description": {
          "type": "keyword"
        },
        "id": {
          "type": "keyword"
        },
        "clusters": {
          "type": "object",
          "properties": {
            "title": {
              "type": "keyword"
            },
            "description": {
              "type": "keyword"
            },
            "url": {
              "type": "keyword"
            },
            "localUrl": {
              "type": "keyword"
            },
            "type": {
              "type": "keyword"
            },
            "id": {
              "type": "keyword"
            },
            "hideDeltaBPS": {
              "type": "boolean"
            },
            "hideDeltaTDPS": {
              "type": "boolean"
            },
            "hideMonitoring": {
              "type": "boolean"
            },
            "hideArkimeNodes": {
              "type": "boolean"
            },
            "hideDataNodes": {
              "type": "boolean"
            },
            "hideTotalNodes": {
              "type": "boolean"
            }
          }
        }
      }
    }
  }
}';

logmsg "Setting parliament_v50 mapping\n" if ($verbose > 0);
esPut("/${PREFIX}parliament_v50/_mapping?master_timeout=${ESTIMEOUT}s&pretty", $mapping);
}
################################################################################
sub viewsCreate
{
  my $settings = '
{
  "settings": {
    "index.priority": 30,
    "number_of_shards": 1,
    "number_of_replicas": 0,
    "auto_expand_replicas": "0-3"
  }
}';

  logmsg "Creating views_v40 index\n" if ($verbose > 0);
  esPut("/${PREFIX}views_v40?master_timeout=${ESTIMEOUT}s", $settings);
  esAlias("add", "views_v40", "views");
  viewsUpdate();
}

sub viewsUpdate
{
    my $mapping = '
{
  "_source": {"enabled": "true"},
  "dynamic": "strict",
  "properties": {
    "name": {
      "type": "keyword"
    },
    "users": {
      "type": "keyword"
    },
    "roles": {
      "type": "keyword"
    },
    "editRoles": {
      "type": "keyword"
    },
    "user": {
      "type": "keyword"
    },
    "expression": {
      "type": "keyword"
    },
    "sessionsColConfig": {
      "type": "object",
      "dynamic": "true",
      "enabled": "false"
    }
  }
}';

logmsg "Setting views_v40 mapping\n" if ($verbose > 0);
esPut("/${PREFIX}views_v40/_mapping?master_timeout=${ESTIMEOUT}s&pretty", $mapping);
}

################################################################################
sub configsCreate
{
  my $settings = '
{
  "settings": {
    "index.priority": 30,
    "number_of_shards": 1,
    "number_of_replicas": 0,
    "auto_expand_replicas": "0-3"
  },
  "mappings": {
    "enabled" : "false"
  }
}';

  logmsg "Creating configs_v50 index\n" if ($verbose > 0);
  esPut("/${PREFIX}configs_v50?master_timeout=${ESTIMEOUT}s", $settings);
  esAlias("add", "configs_v50", "configs");
}
################################################################################
sub shareablesCreate
{
  my $settings = '
{
  "settings": {
    "index.priority": 30,
    "number_of_shards": 1,
    "number_of_replicas": 0,
    "auto_expand_replicas": "0-3"
  }
}';

  logmsg "Creating shareables_v60 index\n" if ($verbose > 0);
  esPut("/${PREFIX}shareables_v60?master_timeout=${ESTIMEOUT}s", $settings);
  esAlias("add", "shareables_v60", "shareables");
  shareablesUpdate();
}

sub shareablesUpdate
{
    my $mapping = '
{
  "_source": {"enabled": "true"},
  "dynamic": "false",
  "dynamic_templates": [
    {
      "string_template": {
        "match_mapping_type": "string",
        "mapping": {
          "type": "keyword"
        }
      }
    }
  ],
  "properties": {
    "name": {
      "type": "keyword"
    },
    "description": {
      "type": "keyword"
    },
    "type": {
      "type": "keyword"
    },
    "creator": {
      "type": "keyword"
    },
    "created": {
      "type": "date"
    },
    "updated": {
      "type": "date"
    },
    "viewRoles": {
      "type": "keyword"
    },
    "viewUsers": {
      "type": "keyword"
    },
    "editRoles": {
      "type": "keyword"
    },
    "editUsers": {
      "type": "keyword"
    },
    "data": {
      "type": "object"
    }
  }
}';

logmsg "Setting shareables_v60 mapping\n" if ($verbose > 0);
esPut("/${PREFIX}shareables_v60/_mapping?master_timeout=${ESTIMEOUT}s&pretty", $mapping);
}
################################################################################
my $FEATHERPRINT_SETTINGS = '
{
  "settings": {
    "index.priority": 30,
    "number_of_shards": 1,
    "number_of_replicas": 0,
    "auto_expand_replicas": "0-3"
  }
}';

sub featherprintCreate
{
    logmsg "Creating featherprint_v70 index\n" if ($verbose > 0);
    esPut("/${PREFIX}featherprint_v70?master_timeout=${ESTIMEOUT}s", $FEATHERPRINT_SETTINGS);
    esAlias("add", "featherprint_v70", "featherprint");
    featherprintUpdate();
}

sub featherprintUpdate
{
    my $mapping = '
{
  "_source": {"enabled": "true"},
  "dynamic": "false",
  "properties": {
    "kind": { "type": "keyword" },
    "ip": { "type": "ip" },
    "firstSeen": { "type": "date" },
    "lastSeen": { "type": "date" },
    "classification": { "type": "keyword" },
    "currentIp": { "type": "ip" },
    "ipHistory": {
      "properties": {
        "ip": { "type": "ip" },
        "ts": { "type": "date" },
        "source": { "type": "keyword" }
      }
    },
    "mac": {
      "properties": {
        "value": { "type": "keyword" },
        "source": { "type": "keyword" },
        "firstSeen": { "type": "date" },
        "lastSeen": { "type": "date" },
        "history": {
          "properties": {
            "mac": { "type": "keyword" },
            "ts": { "type": "date" },
            "source": { "type": "keyword" }
          }
        }
      }
    },
    "names": {
      "properties": {
        "name": { "type": "keyword" },
        "source": { "type": "keyword" },
        "firstSeen": { "type": "date" },
        "lastSeen": { "type": "date" },
        "ttl": { "type": "integer" }
      }
    },
    "services": {
      "properties": {
        "type": { "type": "keyword" },
        "port": { "type": "integer" },
        "proto": { "type": "keyword" },
        "firstSeen": { "type": "date" },
        "lastSeen": { "type": "date" }
      }
    },
    "dhcp": {
      "properties": {
        "vendorClass": { "type": "keyword" },
        "paramReqList": { "type": "keyword" }
      }
    },
    "ssdp": {
      "properties": {
        "server": { "type": "keyword" },
        "usn": { "type": "keyword" },
        "nt": { "type": "keyword" },
        "st": { "type": "keyword" },
        "location": { "type": "keyword" }
      }
    }
  }
}';

    logmsg "Setting featherprint_v70 mapping\n" if ($verbose > 0);
    esPut("/${PREFIX}featherprint_v70/_mapping?master_timeout=${ESTIMEOUT}s&pretty", $mapping);
}
################################################################################
sub featherprintHistoryCreate
{
    logmsg "Creating featherprint_history_v70 index\n" if ($verbose > 0);
    esPut("/${PREFIX}featherprint_history_v70?master_timeout=${ESTIMEOUT}s", $FEATHERPRINT_SETTINGS);
    esAlias("add", "featherprint_history_v70", "featherprint_history");
    featherprintHistoryUpdate();
}

sub featherprintHistoryUpdate
{
    my $mapping = '
{
  "_source": {"enabled": "true"},
  "dynamic": "false",
  "properties": {
    "ts": { "type": "date" },
    "ip": { "type": "ip" },
    "kind": { "type": "keyword" },
    "before": { "type": "object", "enabled": false },
    "after": { "type": "object", "enabled": false }
  }
}';

    logmsg "Setting featherprint_history_v70 mapping\n" if ($verbose > 0);
    esPut("/${PREFIX}featherprint_history_v70/_mapping?master_timeout=${ESTIMEOUT}s&pretty", $mapping);
}
################################################################################
sub featherprintCreateAll
{
    featherprintCreate();
    featherprintHistoryCreate();
}
################################################################################
# Copy the per-user layouts named in %SHAREABLE_IMPORTS into the shareables
# index. Safe to run repeatedly: anything already imported is left alone, and
# the originals stay on the user record so Arkime 6 keeps working.
# Returns (copied, skipped).
sub shareablesImport
{
    my ($what, $dryrun, $quiet) = @_;

    my @todo = ($what eq "all") ? (sort keys %SHAREABLE_IMPORTS) : ($what);

    my $copied = 0;
    my $skipped = 0;

    # Everything already in shareables, so re-runs are safe. Keyed on
    # type + creator + name, which is what made a layout unique on the user;
    # names aren't unique anymore, so more than one existing shareable can
    # share a key, and the value is the *set* of their data (not a single
    # value - overwriting on a repeat key would just pick whichever hit the
    # scroll happened to return last). That set is what tells an
    # already-imported layout apart from an unrelated same-name collision
    # created since. Scrolled, not a flat size=10000 search, so this stays
    # accurate past 10000 shareables.
    my %have;
    my $existing = esScroll("${PREFIX}shareables", to_json({"_source" => ["type", "creator", "name", "data"]}));
    foreach my $hit (@{$existing}) {
        my $src = $hit->{_source};
        next if (!defined $src->{type} || !defined $src->{creator} || !defined $src->{name});
        my $existingKey = $src->{type} . "\0" . $src->{creator} . "\0" . $src->{name};
        $have{$existingKey}->{JSON->new->canonical->encode($src->{data} // {})} = 1;
    }

    # db.pl only ever talks to Elasticsearch, so a users store kept in
    # sqlite/lmdb/redis has nothing to read here and would silently look like
    # there was simply nothing to import
    my $userCount = esGet("/${PREFIX}users/_count", 1);
    if (($userCount->{count} // 0) == 0) {
        logmsg "WARNING - no users found in ${PREFIX}users, so there is nothing to import.\n";
        logmsg "WARNING - shareables-import needs users stored in Elasticsearch; it cannot read a\n";
        logmsg "WARNING - usersElasticsearch pointed at sqlite/lmdb/redis.\n";
    }

    # One scroll across all requested fields instead of one full user scan
    # per kind
    my @sourceFields = ("userId");
    push(@sourceFields, $SHAREABLE_IMPORTS{$_}->{field}) foreach (@todo);
    my $users = esScroll("${PREFIX}users", to_json({"_source" => \@sourceFields}));

    my $body = "";
    foreach my $kind (@todo) {
        my $info = $SHAREABLE_IMPORTS{$kind};
        my $field = $info->{field};
        my $type = $info->{type};

        foreach my $hit (@{$users}) {
            my $userId = $hit->{_source}->{userId};
            next if (!defined $userId);
            my $configs = $hit->{_source}->{$field};
            next if (!$configs || ref($configs) ne "ARRAY");

            foreach my $config (@{$configs}) {
                my $name = $config->{name};
                next if (!defined $name);

                my $data = $info->{data}->($config);
                # canonical (sorted keys) so this compares equal to the same
                # data round-tripped through ES, regardless of hash key order
                my $dataJson = JSON->new->canonical->encode($data);
                my $baseName = $name;
                my $key = $type . "\0" . $userId . "\0" . $name;

                # walk past any name already taken by something else (names
                # aren't unique anymore) until we find either this exact
                # layout (already imported - skip) or a free name to import
                # the legacy data under. Bounded by how many existing
                # shareables actually collide on this name, not an arbitrary
                # cap - this is a migration tool, it must not drop data.
                my $attempt = 0;
                while ($have{$key} && !$have{$key}->{$dataJson}) {
                    $attempt++;
                    $name = $attempt == 1 ? "$baseName (legacy)" : "$baseName (legacy $attempt)";
                    $key = $type . "\0" . $userId . "\0" . $name;
                }

                if ($have{$key} && $have{$key}->{$dataJson}) {
                    $skipped++;
                    next;
                }

                if ($attempt > 0) {
                    logmsg "WARNING - '$baseName' for $userId collided with an existing shareable of the same name, imported as '$name'\n";
                }

                my $now = strftime("%Y-%m-%dT%H:%M:%SZ", gmtime());
                my $doc = {
                    name => $name,
                    type => $type,
                    creator => $userId,
                    created => $now,
                    updated => $now,
                    viewRoles => [],
                    viewUsers => [],
                    editRoles => [],
                    editUsers => [],
                    data => $data
                };

                if ($dryrun) {
                    print "Would copy $kind '$name' for $userId\n";
                } else {
                    print "Copying $kind '$name' for $userId\n" if (!$quiet);
                    my $meta = to_json({"index" => {"_index" => "${PREFIX}shareables"}});
                    $body .= $meta . "\n" . to_json($doc) . "\n";
                    if (length($body) > 10 * 1000 * 1000) {
                        esBulk($body, "shareables-import");
                        $body = "";
                    }
                }
                # guard against the same user having it twice in one run
                $have{$key}->{$dataJson} = 1;
                $copied++;
            }
        }
    }
    esBulk($body, "shareables-import") if (length($body) > 0);

    esPost("/${PREFIX}shareables/_refresh", "") if ($copied && !$dryrun);

    return ($copied, $skipped);
}

################################################################################
sub usersCreate
{
    my $settings = '
{
  "settings": {
    "index.priority": 60,
    "number_of_shards": 1,
    "number_of_replicas": 0,
    "auto_expand_replicas": "0-3"
  }
}';

    logmsg "Creating users_v30 index\n" if ($verbose > 0);
    esPut("/${PREFIX}users_v30?master_timeout=${ESTIMEOUT}s", $settings);
    esAlias("add", "users_v30", "users");
    usersUpdate();
}
################################################################################
sub usersUpdate
{
    my $mapping = '
{
  "_source": {"enabled": "true"},
  "dynamic": "strict",
  "properties": {
    "userId": {
      "type": "keyword"
    },
    "userName": {
      "type": "keyword"
    },
    "enabled": {
      "type": "boolean"
    },
    "createEnabled": {
      "type": "boolean"
    },
    "webEnabled": {
      "type": "boolean"
    },
    "headerAuthEnabled": {
      "type": "boolean"
    },
    "emailSearch": {
      "type": "boolean"
    },
    "removeEnabled": {
      "type": "boolean"
    },
    "packetSearch": {
      "type": "boolean"
    },
    "hideStats": {
      "type": "boolean"
    },
    "hideFiles": {
      "type": "boolean"
    },
    "hidePcap": {
      "type": "boolean"
    },
    "disablePcapDownload": {
      "type": "boolean"
    },
    "disableCron": {
      "type": "boolean"
    },
    "hideDetections": {
      "type": "boolean"
    },
    "hideFeatherprint": {
      "type": "boolean"
    },
    "passStore": {
      "type": "keyword"
    },
    "totpSecret": {
      "type": "keyword"
    },
    "expression": {
      "type": "keyword"
    },
    "settings": {
      "type": "object",
      "dynamic": "false"
    },
    "columnConfigs": {
      "type": "object",
      "dynamic": "true",
      "enabled": "false"
    },
    "infoFieldConfigs": {
      "type": "object",
      "dynamic": "true",
      "enabled": "false"
    },
    "spiviewFieldConfigs": {
      "type": "object",
      "dynamic": "true",
      "enabled": "false"
    },
    "tableStates": {
      "type": "object",
      "dynamic": "true",
      "enabled": "false"
    },
    "welcomeMsgNum": {
      "type": "integer"
    },
    "dismissedHelpNotes": {
      "type": "keyword"
    },
    "lastUsed": {
      "type": "date"
    },
    "timeLimit": {
      "type": "integer"
    },
    "cont3xt": {
      "type": "object",
      "dynamic": "true",
      "enabled": "false"
    },
    "roles": {
      "type": "keyword"
    },
    "roleAssigners": {
      "type": "keyword"
    }
  }
}';

    logmsg "Setting users_v30 mapping\n" if ($verbose > 0);
    esPut("/${PREFIX}users_v30/_mapping?master_timeout=${ESTIMEOUT}s&pretty", $mapping);
}
################################################################################
sub setPriority
{
    esPut("/${PREFIX}sequence/_settings?master_timeout=${ESTIMEOUT}s", '{"settings": {"index.priority": 100}}', 1);
    esPut("/${PREFIX}fields/_settings?master_timeout=${ESTIMEOUT}s", '{"settings": {"index.priority": 90}}', 1);
    esPut("/${PREFIX}files/_settings?master_timeout=${ESTIMEOUT}s", '{"settings": {"index.priority": 80}}', 1);
    esPut("/${PREFIX}stats/_settings?master_timeout=${ESTIMEOUT}s", '{"settings": {"index.priority": 70}}', 1);
    esPut("/${PREFIX}users/_settings?master_timeout=${ESTIMEOUT}s", '{"settings": {"index.priority": 60}}', 1);
    esPut("/${PREFIX}dstats/_settings?master_timeout=${ESTIMEOUT}s", '{"settings": {"index.priority": 50}}', 1);
    esPut("/${PREFIX}queries/_settings?master_timeout=${ESTIMEOUT}s", '{"settings": {"index.priority": 40}}', 1);
    esPut("/${PREFIX}hunts/_settings?master_timeout=${ESTIMEOUT}s", '{"settings": {"index.priority": 30}}', 1);
}
################################################################################
# _source is disabled on sequence so reindex fails, copy the fn- versions (the file numbers) by hand
sub sequenceCopyVersions
{
    my ($src, $dst) = @_;

    esGet("/$src/_refresh", 1);
    my $results = esGet("/$src/_search?version=true&size=10000&rest_total_hits_as_int=true");
    die "ERROR - $src has more than 10000 documents, can not copy\n" if ($results->{hits}->{total} > 10000);

    my @hits = grep { $_->{_id} =~ /^fn-/ } @{$results->{hits}->{hits}};
    foreach my $hit (@hits) {
        esPost("/$dst/_doc/" . uriEscape($hit->{_id}) . "?timeout=${ESTIMEOUT}s&version_type=external&version=$hit->{_version}", "{}", 1);
    }

    foreach my $hit (@hits) {
        my $doc = esGet("/$dst/_doc/" . uriEscape($hit->{_id}), 1);
        if (!$doc->{found} || $doc->{_version} < $hit->{_version}) {
            die "ERROR - Copying $hit->{_id} version $hit->{_version} from $src to $dst failed, $src has NOT been deleted\n";
        }
    }
    logmsg "Copied " . scalar(@hits) . " sequence versions from $src to $dst\n";
}
################################################################################
# Recreate sequence_v30 from $src, which may be sequence_v30 itself or the index an alias points to.
# $src is only deleted after its versions are verified in the new index.
sub sequenceRecreate
{
    my ($src) = @_;
    my $seqi = "${PREFIX}sequence_v30";

    if ($src eq $seqi) {
        my $tmp = "${PREFIX}sequence-tmp";
        esDelete("/$tmp", 1);
        esPut("/$tmp?master_timeout=${ESTIMEOUT}s", '{"settings": {"number_of_shards": 1, "number_of_replicas": 0}, "mappings": {"_source": {"enabled": false}, "enabled": false}}');
        sequenceCopyVersions($seqi, $tmp);
        esDelete("/$seqi", 1);
        sequenceCreate();
        sequenceCopyVersions($tmp, $seqi);
        esDelete("/$tmp", 1);
    } else {
        esAlias("remove", $src, $seqi, 1);
        sequenceCreate();
        sequenceCopyVersions($src, $seqi);
        esDelete("/$src", 1);
    }
}
################################################################################
sub createNewAliasesFromOld
{
    my ($alias, $newName, $oldName, $createFunction) = @_;

    if (esCheckAlias($alias, $newName) && esIndexExists($newName)) {
        logmsg ("SKIPPING - $alias already points to $newName\n");
        return;
    }

    if (!esIndexExists($oldName)) {
        die "ERROR - $oldName doesn't exist!";
    }

    $createFunction->();
    esAlias("remove", $oldName, $alias, 1);
    esCopy($oldName, $newName);
    esDelete("/${oldName}", 1);
}
################################################################################
sub kind2time
{
    my ($kind, $num) = @_;

    my @theTime = gmtime;

    if ($kind eq "hourly") {
        $theTime[2] -= $num;
    } elsif ($kind =~ /^hourly([23468])$/) {
        $theTime[2] -= $num * int($1);
    } elsif ($kind eq "hourly12") {
        $theTime[2] -= $num * 12;
    } elsif ($kind eq "daily") {
        $theTime[3] -= $num;
    } elsif ($kind eq "weekly") {
        $theTime[3] -= 7*$num;
    } elsif ($kind eq "monthly") {
        $theTime[4] -= $num;
    }

    return @theTime;
}
################################################################################
sub mktimegm
{
  local $ENV{TZ} = 'UTC';
  return mktime(@_);
}
################################################################################
sub index2time
{
my($index) = @_;

  return 0 if ($index !~ /sessions[23]-(.*)$/);
  $index = $1;

  my @t;

  $t[0] = 59;
  $t[1] = 59;
  $t[5] = int (substr($index, 0, 2));
  $t[5] += 100 if ($t[5] < 50);

  # Only look at the leading date, otherwise a suffix like -shrink makes a
  # daily index (250101-shrink) look hourly because of the 'h' in shrink
  if ($index =~ /^\d\dm\d\d/) {
      $t[2] = 23;
      $t[3] = 28;
      $t[4] = int(substr($index, 3, 2)) - 1;
  } elsif ($index =~ /^\d\dw\d\d/) {
      $t[2] = 23;
      $t[3] = int(substr($index, 3, 2)) * 7 + 3; # day of january, mktime normalizes
      $t[4] = 0;
  } elsif ($index =~ /^\d\d\d\d\d\dh\d\d/) {
      $t[4] = int(substr($index, 2, 2)) - 1;
      $t[3] = int(substr($index, 4, 2));
      $t[2] = int(substr($index, 7, 2));
  } else {
      $t[2] = 23;
      $t[3] = int(substr($index, 4, 2));
      $t[4] = int(substr($index, 2, 2)) - 1;
  }

  return mktimegm(@t);
}

################################################################################
sub time2index
{
my($type, $prefix, $t) = @_;

    my @t = gmtime($t);
    if ($type eq "hourly") {
        return sprintf("${prefix}%02d%02d%02dh%02d", $t[5] % 100, $t[4]+1, $t[3], $t[2]);
    }

    if ($type =~ /^hourly([23468])$/) {
        my $n = int($1);
        return sprintf("${prefix}%02d%02d%02dh%02d", $t[5] % 100, $t[4]+1, $t[3], int($t[2]/$n)*$n);
    }

    if ($type eq "hourly12") {
        return sprintf("${prefix}%02d%02d%02dh%02d", $t[5] % 100, $t[4]+1, $t[3], int($t[2]/12)*12);
    }

    if ($type eq "daily") {
        return sprintf("${prefix}%02d%02d%02d", $t[5] % 100, $t[4]+1, $t[3]);
    }

    if ($type eq "weekly") {
        return sprintf("${prefix}%02dw%02d", $t[5] % 100, int($t[7]/7));
    }

    if ($type eq "monthly") {
        return sprintf("${prefix}%02dm%02d", $t[5] % 100, $t[4]+1);
    }
}

################################################################################
sub dbESVersion {
    my $esversion = esGet("/");
    my @parts = split(/[-.]/, $esversion->{version}->{number});
    $main::esVersion = int($parts[0]*100*100) + int($parts[1]*100) + int($parts[2]);
    return $esversion;
}
################################################################################
sub dbVersion {
my ($loud) = @_;
    my $url = "/_template/${OLDPREFIX}sessions2_template,${PREFIX}sessions3_template?filter_path=**._meta";
    logmsg "GET ${main::elasticsearch}$url\n" if ($verbose > 2);
    my $response = $main::userAgent->get("${main::elasticsearch}$url");

    # 404 is a fresh install
    if ($response->code != 200 && $response->code != 404) {
        die "Couldn't GET '${main::elasticsearch}$url' to check the Arkime version, the http status code is " . $response->code . "\n" . $response->content . "\n";
    }
    my $version = $response->code == 200 ? from_json($response->content) : undef;

    if (defined $version &&
        exists $version->{"${PREFIX}sessions3_template"} &&
        exists $version->{"${PREFIX}sessions3_template"}->{mappings}->{_meta} &&
        exists $version->{"${PREFIX}sessions3_template"}->{mappings}->{_meta}->{molochDbVersion}
    ) {
        $main::versionNumber = $version->{"${PREFIX}sessions3_template"}->{mappings}->{_meta}->{molochDbVersion};
        return;
    }

    if (defined $version &&
        exists $version->{"${OLDPREFIX}sessions2_template"} &&
        exists $version->{"${OLDPREFIX}sessions2_template"}->{mappings}->{_meta} &&
        exists $version->{"${OLDPREFIX}sessions2_template"}->{mappings}->{_meta}->{molochDbVersion}
    ) {
        $main::versionNumber = $version->{"${OLDPREFIX}sessions2_template"}->{mappings}->{_meta}->{molochDbVersion};
        return;
    }

    logmsg "This is a fresh Arkime install\n" if ($loud);
    $main::versionNumber = -1;
    if ($loud && $ARGV[1] !~ "init" && $ARGV[1] !~ "restore") {
        die "Looks like Arkime wasn't installed, must do init"
    }
}
################################################################################
sub dbCheckForActivity {
my ($prefix) = @_;

    logmsg "This upgrade requires all capture nodes to be stopped.  Checking\n";
    my $json1 = esGet("/${prefix}stats/_search?size=10000&rest_total_hits_as_int=true");
    sleep(6);
    my $json2 = esGet("/${prefix}stats/_search?size=10000&rest_total_hits_as_int=true");
    die "Some capture nodes still active" if ($json1->{hits}->{total} != $json2->{hits}->{total});
    return if ($json1->{hits}->{total} == 0);
    logmsg "WARNING - more than 10000 nodes, only the first 10000 were checked\n" if ($json1->{hits}->{total} > 10000);

    my @hits1 = sort {$a->{_source}->{nodeName} cmp $b->{_source}->{nodeName}} @{$json1->{hits}->{hits}};
    my @hits2 = sort {$a->{_source}->{nodeName} cmp $b->{_source}->{nodeName}} @{$json2->{hits}->{hits}};

    # Bound by what was actually returned, hits.total can be larger than size
    for (my $i = 0; $i < @hits1 && $i < @hits2; $i++) {
        if ($hits1[$i]->{_source}->{nodeName} ne $hits2[$i]->{_source}->{nodeName}) {
            die "Capture node '" . $hits1[$i]->{_source}->{nodeName} . "' or '" . $hits2[$i]->{_source}->{nodeName} . "' still active";
        }

        if ($hits1[$i]->{_source}->{currentTime} != $hits2[$i]->{_source}->{currentTime}) {
            die "Capture node '" . $hits1[$i]->{_source}->{nodeName} . "' still active";
        }
    }
}
################################################################################
sub dbCheckHealth {
    my $health = esGet("/_cluster/health");
    if ($health->{status} ne "green") {
        logmsg("WARNING OpenSearch/Elasticsearch health is '$health->{status}' instead of 'green', things may be broken\n\n");
    }
    return $health;
}
################################################################################
sub dbCheck {
    my $esversion = dbESVersion();

    if (($esversion->{version}->{distribution} // "") eq "opensearch") {
        if ($main::esVersion < 1000) {
            logmsg("Currently using OpenSearch version ", $esversion->{version}->{number}, " which isn't supported\n",
                  "* < 1.0.0 is not supported\n"
                  );
            exit (1)
        }
    } else {
        if ($main::esVersion < 71000) {
            logmsg("Currently using Elasticsearch version ", $esversion->{version}->{number}, " which isn't supported\n",
                  "* < 7.10.0 is not supported\n",
                  "\n",
                  "Instructions: https://molo.ch/faq#how-do-i-upgrade-elasticsearch\n",
                  "Make sure to restart any viewer or capture after upgrading!\n"
                 );
            exit (1)
        }

        if ($main::esVersion < 71002) {
            logmsg("Currently using Elasticsearch version ", $esversion->{version}->{number}, " 7.10.2 or newer is recommended\n");
        }
    }

    my $error = 0;
    my $nodes = esGet("/_nodes?flat_settings");
    my $nodeStats = esGet("/_nodes/stats");

    foreach my $key (sort {$nodes->{nodes}->{$a}->{name} cmp $nodes->{nodes}->{$b}->{name}} keys %{$nodes->{nodes}}) {
        next if (!(grep { /^(data|data_hot)$/ } @{$nodes->{nodes}->{$key}->{roles}}));
        my $node = $nodes->{nodes}->{$key};
        my $nodeStat = $nodeStats->{nodes}->{$key};
        my $errstr;
        my $warnstr;

        if (exists $node->{settings}->{"index.cache.field.type"}) {
            $errstr .= sprintf ("    REMOVE 'index.cache.field.type'\n");
        }

        if (!(exists $nodeStat->{process}->{max_file_descriptors}) || int($nodeStat->{process}->{max_file_descriptors}) < 4000) {
            $errstr .= sprintf ("  INCREASE max file descriptors in /etc/security/limits.conf and restart all OS/ES nodes\n");
            $errstr .= sprintf ("                (change root to the user that runs OS/ES)\n");
            $errstr .= sprintf ("          root hard nofile 128000\n");
            $errstr .= sprintf ("          root soft nofile 128000\n");
        }

        if ($errstr) {
            $error = 1;
            logmsg ("\nERROR: On node ", $node->{name}, " machine ", ($node->{hostname} || $node->{host}), " in file ", $node->{settings}->{config}, "\n");
            logmsg($errstr);
        }

        if ($warnstr) {
            logmsg ("\nWARNING: On node ", $node->{name}, " machine ", ($node->{hostname} || $node->{host}), " in file ", $node->{settings}->{config}, "\n");
            logmsg($warnstr);
        }
    }

    if ($error) {
        logmsg "\nFix above errors before proceeding\n";
        exit (1);
    }
}
################################################################################
sub checkForOld7Indices {
    my $result = esGet("/_all/_settings/index.version.created?pretty");
    my $found = 0;

    while ( my ($key, $value) = each (%{$result})) {
        if ($value->{settings}->{index}->{version}->{created} < 7000000) {
            logmsg "WARNING: You must delete index '$key' before upgrading to ES 8\n";
            $found = 1;
        }
    }

    if ($found) {
        logmsg "\nYou MUST delete (and optionally re-add) the indices above while still on ES 7.x otherwise ES 8.x will NOT start.\n\n";
    }
}
################################################################################
sub progress {
    my ($msg) = @_;
    if ($verbose == 1) {
        local $| = 1;
        logmsg ".";
    } elsif ($verbose >= 2) {
        local $| = 1;
        logmsg "$msg";
    }
}
################################################################################
sub optimizeOther {
    logmsg "Optimizing Admin Indices\n";
    esForceMerge("${PREFIX}stats_v30,${PREFIX}dstats_v30,${PREFIX}fields_v30,${PREFIX}files_v30,${PREFIX}sequence_v30,${PREFIX}users_v30,${PREFIX}queries_v30,${PREFIX}hunts_v30,${PREFIX}lookups_v30,${PREFIX}notifiers_v40,${PREFIX}parliament_v50,${PREFIX}parliament_issues_v70,${PREFIX}views_v40,${PREFIX}configs_v50,${PREFIX}shareables_v60,${PREFIX}featherprint_v70,${PREFIX}featherprint_history_v70", 1, 0);
    logmsg "\n" if ($verbose > 0);
}
################################################################################
sub parseArgs {
    my ($pos) = @_;

    for (;$pos <= $#ARGV; $pos++) {
        if ($ARGV[$pos] eq "--shards") {
            $pos++;
            die "--shards must be a positive number\n" if (!defined $ARGV[$pos] || $ARGV[$pos] !~ /^\d+$/ || int($ARGV[$pos]) < 1);
            $SHARDS = int($ARGV[$pos]);
        } elsif ($ARGV[$pos] eq "--replicas") {
            $pos++;
            $REPLICAS = int($ARGV[$pos]);
        } elsif ($ARGV[$pos] eq "--refresh") {
            $pos++;
            $REFRESH = int($ARGV[$pos]);
        } elsif ($ARGV[$pos] eq "--history") {
            $pos++;
            die "--history must be a positive number\n" if (!defined $ARGV[$pos] || $ARGV[$pos] !~ /^\d+$/ || int($ARGV[$pos]) < 1);
            $HISTORY = int($ARGV[$pos]);
        } elsif ($ARGV[$pos] eq "--detections") {
            $pos++;
            die "--detections must be a positive number\n" if (!defined $ARGV[$pos] || $ARGV[$pos] !~ /^\d+$/ || int($ARGV[$pos]) < 1);
            $DETECTIONS = int($ARGV[$pos]);
        } elsif ($ARGV[$pos] eq "--segments") {
            $pos++;
            $SEGMENTS = int($ARGV[$pos]);
        } elsif ($ARGV[$pos] eq "--segmentsmin") {
            $pos++;
            $SEGMENTSMIN = int($ARGV[$pos]);
        } elsif ($ARGV[$pos] eq "--nooptimize") {
            $NOOPTIMIZE = 1;
        } elsif ($ARGV[$pos] eq "--full") {
            $FULL = 1;
        } elsif ($ARGV[$pos] eq "--reverse") {
            $REVERSE = 1;
        } elsif ($ARGV[$pos] eq "--skipupgradeall") {
            $UPGRADEALLSESSIONS = 0;
        } elsif ($ARGV[$pos] eq "--shardsPerNode") {
            $pos++;
            if ($ARGV[$pos] eq "null") {
                $SHARDSPERNODE = "null";
            } else {
                $SHARDSPERNODE = int($ARGV[$pos]);
            }
        } elsif ($ARGV[$pos] eq "--hotwarm") {
            $DOHOTWARM = 1;
        } elsif ($ARGV[$pos] eq "--ifneeded") {
            $IFNEEDED = 1;
        } elsif ($ARGV[$pos] eq "--ilm") {
            $DOILM = 1;
            die "Can't use both --ilm and --ism" if ($DOISM);
        } elsif ($ARGV[$pos] eq "--ism") {
            $DOISM = 1;
            die "Can't use both --ilm and --ism" if ($DOILM);
        } elsif ($ARGV[$pos] eq "--warmafter") {
            $pos++;
            $WARMAFTER = int($ARGV[$pos]);
            $WARMKIND = $ARGV[2];
            if (substr($ARGV[$pos], -6) eq "hourly") {
                $WARMKIND = "hourly";
            } elsif (substr($ARGV[$pos], -5) eq "daily") {
                $WARMKIND = "daily";
            }
        } elsif ($ARGV[$pos] eq "--optimizewarm") {
            $OPTIMIZEWARM = 1;
        } elsif ($ARGV[$pos] eq "--shareUsers") {
            $pos++;
            $SHAREUSERS = $ARGV[$pos];
        } elsif ($ARGV[$pos] eq "--shareRoles") {
            $pos++;
            $SHAREROLES = $ARGV[$pos];
        } elsif ($ARGV[$pos] eq "--locked") {
            $LOCKED = 1;
        } elsif ($ARGV[$pos] eq "--system") {
            $SYSTEM = 1;
        } elsif ($ARGV[$pos] eq "--gz") {
            $GZ = 1;
        } elsif ($ARGV[$pos] eq "--type") {
            $pos++;
            $TYPE = $ARGV[$pos];
        } elsif ($ARGV[$pos] eq "--description") {
            $pos++;
            $DESCRIPTION = $ARGV[$pos];
        } elsif ($ARGV[$pos] eq "--compression") {
            $pos++;
            die "--compression must be a codec name" if (!defined $ARGV[$pos] || $ARGV[$pos] !~ /^[a-zA-Z0-9_]+$/);
            $COMPRESSION = $ARGV[$pos];
        } elsif ($ARGV[$pos] eq "--addRole") {
            $pos++;
            push(@ADDROLE, $ARGV[$pos]);
        } elsif ($ARGV[$pos] eq "--removeRole") {
            $pos++;
            push(@REMOVEROLE, $ARGV[$pos]);
        } elsif ($ARGV[$pos] eq "--set") {
            $pos++;
            push(@SETPERM, $ARGV[$pos]);
        } elsif ($ARGV[$pos] eq "--unset") {
            $pos++;
            push(@UNSETPERM, $ARGV[$pos]);
        } elsif ($ARGV[$pos] eq "--regex") {
            $USEREGEX = 1;
        } elsif ($ARGV[$pos] eq "--dryrun") {
            $DRYRUN = 1;
        } else {
            logmsg "Unknown option '$ARGV[$pos]'\n";
        }
    }
}
################################################################################
sub checkPreviousSettings {
    my $stemplate = esGet("/_template/${PREFIX}sessions3_template?flat_settings", 1)->{"${PREFIX}sessions3_template"};
    if (!defined $stemplate) {
        return;
    }

    $REPLICAS = 0 if ($REPLICAS < 0);
    my $shardsPerNode = ceil($SHARDS * ($REPLICAS+1) / $main::numberOfNodes);
    $shardsPerNode = $SHARDSPERNODE if ($SHARDSPERNODE eq "null" || $SHARDSPERNODE > $shardsPerNode);

    my $needNewline = 0;

    if ($REPLICAS != int($stemplate->{settings}->{"index.number_of_replicas"})) {
        printf "WARNING: Previous number of replicas was %d, you are changing to %d. For old behaviour add:  --replicas %d\n",
                int($stemplate->{settings}->{"index.number_of_replicas"}), $REPLICAS,
                int($stemplate->{settings}->{"index.number_of_replicas"});
        $needNewline = 1;
    }

    if ($SHARDS != int($stemplate->{settings}->{"index.number_of_shards"})) {
        printf "WARNING: Previous number of shards was %d, you are changing to %d. For old behaviour add:  --shards %d\n",
                int($stemplate->{settings}->{"index.number_of_shards"}), $SHARDS,
                int($stemplate->{settings}->{"index.number_of_shards"});
        $needNewline = 1;
    }

    if ($shardsPerNode != int($stemplate->{settings}->{"index.routing.allocation.total_shards_per_node"})) {
        printf "WARNING: Previous shardsPerNode was %d, you are changing to %d. For old behaviour add:  --shardsPerNode %d\n",
                int($stemplate->{settings}->{"index.routing.allocation.total_shards_per_node"}),
                $shardsPerNode,
                int($stemplate->{settings}->{"index.routing.allocation.total_shards_per_node"});
        $needNewline = 1;
    }

    if (!defined $stemplate->{settings}->{"index.codec"}) {
    } elsif (!defined $COMPRESSION || $COMPRESSION ne $stemplate->{settings}->{"index.codec"}) {
        printf "WARNING: Previous compression was %s, you are changing to %s. For old behaviour add:  --compression %s\n",
                $stemplate->{settings}->{"index.codec"},
                !defined $COMPRESSION ? "default" : $COMPRESSION,
                $stemplate->{settings}->{"index.codec"};
        $needNewline = 1;
    }

    if ("${REFRESH}s" ne $stemplate->{settings}->{"index.refresh_interval"}) {
        printf "WARNING: Previous refresh interval was %d, you are changing to %d. For old behaviour add:  --refresh %d\n",
                substr($stemplate->{settings}->{"index.refresh_interval"}, 0, -1),
                $REFRESH,
                substr($stemplate->{settings}->{"index.refresh_interval"}, 0, -1);
        $needNewline = 1;
    }

    if (!$DOILM && (exists $stemplate->{settings}->{"index.lifecycle.name"})) {
        printf "WARNING: Previously ILM was enabled, now it isn't. For old behaviour add:  --ilm\n";
        $needNewline = 1;
    }

    if ($DOILM && !(exists $stemplate->{settings}->{"index.lifecycle.name"})) {
        printf "WARNING: Previously ILM was disabled, now it is. For old behaviour remove:  --ilm\n";
        $needNewline = 1;
    }

    if ($needNewline) {
        print "\n";
    }
}
################################################################################
while (@ARGV > 0 && substr($ARGV[0], 0, 1) eq "-") {
    if ($ARGV[0] =~ /(-v+|--verbose)$/) {
         $verbose += ($ARGV[0] =~ tr/v//);
    } elsif ($ARGV[0] =~ /--prefix$/) {
        $PREFIX = $ARGV[1];
        die "--prefix can be at most 50 characters long" if (length($PREFIX) > 50);
        shift @ARGV;
        $PREFIX .= "_" if ($PREFIX ne "" && $PREFIX !~ /_$/);
        $OLDPREFIX = $PREFIX;
    } elsif ($ARGV[0] =~ /-n$/) {
        $NOCHANGES = 1;
    } elsif ($ARGV[0] =~ /--insecure$/) {
        $SECURE = 0;
    } elsif ($ARGV[0] =~ /--clientcert$/) {
        $CLIENTCERT = $ARGV[1];
        shift @ARGV;
    } elsif ($ARGV[0] =~ /--clientkey$/) {
        $CLIENTKEY = $ARGV[1];
        shift @ARGV;
    } elsif ($ARGV[0] =~ /--timeout$/) {
        $ESTIMEOUT = int($ARGV[1]);
        shift @ARGV;
    } elsif ($ARGV[0] =~ /(--esapikey|--elasticsearchAPIKey)$/) {
        $ESAPIKEY = $ARGV[1];
        shift @ARGV;
    } elsif ($ARGV[0] =~ /--esuser$/) {
        $USERPASS = $ARGV[1];
        shift @ARGV;
        if ($USERPASS !~ ':') {
            $USERPASS .= ':' . waitForPassword("Enter 6+ character OpenSearch/Elasticsearch password for $USERPASS:");
        }
    } else {
        showHelp("Unknown global option $ARGV[0]")
    }
    shift @ARGV;
}

$PREFIX = "arkime_" if (! defined $PREFIX);

showHelp("Missing arguments") if (@ARGV < 2);
showHelp("Help:") if ($ARGV[1] =~ /^help$/);
showHelp("Unknown command '$ARGV[1]'") if ($ARGV[1] !~ /^(init|initnoprompt|initorupgrade|initorupgradenoprompt|clean|info|wipe|wipenoprompt|upgrade|upgradenoprompt|disable-?users|shareables-?import|users-?update|set-?shortcut|users-?import|import|restore|restorenoprompt|users-?export|export|repair|repair-old|backup|expire|rotate|optimize|optimize-admin|mv|rm|rm-?missing|rm-?node|add-?missing|field|field-list|field-rm|field-enable|field-disable|force-?put-?version|sync-?files|hide-?node|unhide-?node|add-?alias|show-?nodes|set-?replicas|set-?shards-?per-?node|set-?allocation-?enable|allocate-?empty|unflood-?stage|shrink|ilm|ism|recreate-users|recreate-stats|recreate-dstats|recreate-fields|recreate-files|update-fields|update-history|update-detections|reindex|reindex-sessions2|force-sessions3-update|es-adduser|es-passwd|es-addapikey)$/);
showHelp("Missing arguments") if (@ARGV < 3 && $ARGV[1] =~ /^(users-?update|users-?import|import|users-?export|backup|restore|restorenoprompt|rm|rm-?missing|rm-?node|hide-?node|unhide-?node|set-?allocation-?enable|unflood-?stage|reindex|reindex-sessions2|es-adduser|es-addapikey|field-rm|field-enable|field-disable)$/);
showHelp("Missing arguments") if (@ARGV < 4 && $ARGV[1] =~ /^(field|export|add-?missing|sync-?files|add-?alias|set-?replicas|set-?shards-?per-?node|set-?shortcut|ilm|ism)$/);
showHelp("Missing arguments") if (@ARGV < 5 && $ARGV[1] =~ /^(allocate-?empty|set-?shortcut|shrink)$/);
showHelp("Must have both <old fn> and <new fn>") if (@ARGV < 4 && $ARGV[1] =~ /^(mv)$/);
showHelp("Must have both <type> and <num> arguments") if (@ARGV < 4 && $ARGV[1] =~ /^(rotate|expire)$/);

parseArgs(2) if ($ARGV[1] =~ /^(init|initnoprompt|initorupgrade|initorupgradenoprompt|upgrade|upgradenoprompt|clean|wipe|wipenoprompt|optimize)$/);
parseArgs(3) if ($ARGV[1] =~ /^(restore|restorenoprompt|backup)$/);

$ESTIMEOUT = 240 if ($ESTIMEOUT < 240 && $ARGV[1] =~ /^(init|initnoprompt|initorupgrade|initorupgradenoprompt|upgrade|upgradenoprompt|clean|shrink|ilm|ism)$/);
loadBaseFields() if ($ARGV[1] =~ /^(init|initnoprompt|initorupgrade|initorupgradenoprompt|upgrade|upgradenoprompt|clean|wipe|wipenoprompt|update-fields)$/);

$main::userAgent = LWP::UserAgent->new(timeout => $ESTIMEOUT + 5, keep_alive => 5);

if ($ESAPIKEY ne "") {
    $main::userAgent->default_header('Authorization' => "ApiKey $ESAPIKEY");
} elsif ($USERPASS ne "") {
    if ($USERPASS =~ ':') {
        $USERPASS = encode_base64($USERPASS, "");
    }
    $main::userAgent->default_header('Authorization' => "Basic $USERPASS");
}

################################################################################
# Like ArkimeConfig.isLoopbackHost and arkime_is_loopback_host in capture:
# localhost, 127.x.x.x or ::1, with or without the [] an IPv6 url carries.
sub isLoopbackHost
{
    my ($host) = @_;

    return 0 if (!defined $host || $host eq "");

    $host =~ s/^\[(.*)\]$/$1/;

    return 1 if (lc($host) eq "localhost");
    return 1 if ($host =~ /^127\.\d+\.\d+\.\d+$/);
    return 1 if ($host eq "::1");

    return 0;
}

sub verify {
  my ($ok) = @_;

  return 1 if (!$SECURE || $ok);

  print "\nThere is a problem verifying the certificate for OpenSearch/Elasticsearch. Most likely it has either expired or you are using a self signed cert. You will need to either replace the certificates, use the --insecure option, or https://arkime.com/faq#self-signed-ssl-tls-certificates might help.\n";
  exit;
}

if ($ARGV[0] =~ /^urlinfile:\/\//) {
    open( my $file, '<', substr($ARGV[0], 12)) or die "Couldn't open file ", substr($ARGV[0], 12);
    $main::elasticsearch = <$file>;
    chomp $main::elasticsearch;
    close ($file);
} elsif ($ARGV[0] =~ /^https?/) {
    $main::elasticsearch = $ARGV[0];
} else {
    print "\nYou must specify the OpenSearch/Elasticsearch URL as the first argument: http://localhost:9200 https://localhost:9200 or urlinfile:///tmp/file\n";
    exit 1;
}

if ($SECURE && $main::elasticsearch =~ /^https:\/\//) {
    my $uri = URI->new($main::elasticsearch);
    if (isLoopbackHost($uri->host)) {
        $SECURE=0;
    }
}

if ($CLIENTCERT ne "") {
    $main::userAgent->ssl_opts(
        SSL_verify_mode => $SECURE,
        verify_hostname=> $SECURE,
        SSL_cert_file => $CLIENTCERT,
        SSL_key_file => $CLIENTKEY,
        SSL_verify_callback => \&verify
    )
} else {
    $main::userAgent->ssl_opts(
        SSL_verify_mode => $SECURE,
        verify_hostname=> $SECURE,
        SSL_verify_callback => \&verify
    )
}

# Exported files are only readable by the owner
umask(077) if ($ARGV[1] =~ /^(export|backup|users-?export)$/);

if ($ARGV[1] =~ /^(users-?import|import)$/) {
    my $fh;
    if ($ARGV[2] =~ /\.gz$/) {
        $fh = new IO::Uncompress::Gunzip $ARGV[2] or die "gunzip failed: $GunzipError\n";
    } else {
        open($fh, "<", $ARGV[2]) or die "cannot open < $ARGV[2]: $!";
    }
    my $data = do { local $/; <$fh> };
    # remove version stuff - /, "version": 2, "version_type": "external"/
    $data =~ s/, "version": \d+, "version_type": "\w+"//g;
    # Remove type from older backups
    $data =~ s/, "_type": .*, "_id":/, "_id":/g;
    my $errors = esBulk($data, "import of $ARGV[2]");
    close($fh);
    exit ($errors ? 1 : 0);
} elsif ($ARGV[1] =~ /^export$/) {
    my $index = $ARGV[2];
    my $data = esScroll("$PREFIX$index", '{"version": true}');
    if (scalar(@{$data}) == 0){
        logmsg "The index is empty\n";
        exit 0;
    }
    open(my $fh, ">", "$ARGV[3].${PREFIX}${index}.json") or die "cannot open > $ARGV[3].${PREFIX}${index}.json: $!";
    foreach my $hit (@{$data}) {
        print $fh "{\"index\": {\"_index\": \"${PREFIX}${index}\", \"_id\": \"$hit->{_id}\", \"version\": $hit->{_version}, \"version_type\": \"external\"}}\n";
        if (exists $hit->{_source}) {
            print $fh to_json($hit->{_source}) . "\n";
        } else {
            print $fh "{}\n";
        }
    }
    close($fh);
    exit 0;
} elsif ($ARGV[1] =~ /^backup$/) {
    sub bopen {
        my ($index) = @_;
        if ($GZ) {
            my $g = new IO::Compress::Gzip "$ARGV[2].${index}.json.gz" or die "cannot open $ARGV[2].${index}.json.gz: $GzipError\n";
            return $g
        } else {
            open(my $fh, ">", "$ARGV[2].${index}.json") or die "cannot open > $ARGV[2].${index}.json: $!";
            return $fh;
        }
    }

    my %allAliases = map { $_->{alias} => $_ } @{ esGet("/_cat/aliases/${PREFIX}*?format=json", 1) };
    my %cont3xtIndices = map { $_->{index} => $_ } @{ esGet("/_cat/indices/cont3xt*?format=json", 1) };

    # Indices we want to backup, if there is an alias
    my @indices = ("configs", "dstats", "fields", "files", "hunts", "lookups", "notifiers", "parliament", "parliament_issues", "queries", "shareables", "sequence", "stats", "users", "views", "featherprint", "featherprint_history", "cont3xt_links", "cont3xt_views", "cont3xt_overviews", "cont3xt_history");

    # find which we have aliases for or are in cont3xt
    @indices = grep { exists $allAliases{"${PREFIX}${_}"} || $cont3xtIndices{$_} } @indices;

    # now add the prefix
    @indices = map { $cont3xtIndices{$_} ? $_ : "${PREFIX}${_}" } @indices;

    logmsg "Exporting documents...\n";
    foreach my $index (@indices) {
        my $data = esScroll("$index", '{"version": true}');

        next if (scalar(@{$data}) == 0);
        my $fh = bopen($index);
        foreach my $hit (@{$data}) {
            print $fh "{\"index\": {\"_index\": \"${index}\", \"_id\": \"$hit->{_id}\", \"version\": $hit->{_version}, \"version_type\": \"external\"}}\n";
            if (exists $hit->{_source}) {
                print $fh to_json($hit->{_source}) . "\n";
            } else {
                print $fh "{}\n";
            }
        }
        close($fh);
    }
    logmsg "Exporting templates...\n";
    my @templates = ("sessions3_ecs",  "sessions3", "history_v1", "detections_v1");
    foreach my $template (@templates) {
        my $data = esGet("/_template/${PREFIX}${template}_template");
        my $fh = bopen("${PREFIX}${template}.template");
        print $fh to_json($data);
        close($fh);
    }
    logmsg "Exporting settings...\n";
    foreach my $index (@indices) {
        my $data = esGet("/${index}/_settings");

        my $fh = bopen("${index}.settings");
        print $fh to_json($data);
        close($fh);
    }
    logmsg "Exporting mappings...\n";
    foreach my $index (@indices) {
        my $data = esGet("/${index}/_mappings");
        my $fh = bopen("${index}.mappings");
        print $fh to_json($data);
        close($fh);
    }
    logmsg "Exporting aliases...\n";

    my $aliases = join(',', @indices);
    $aliases = "/_cat/aliases/${aliases}?format=json";
    my $data = esGet($aliases);
    my $fh = bopen("${PREFIX}aliases");
    print $fh to_json($data);
    close($fh);
    logmsg "Finished\n";
    exit 0;
} elsif ($ARGV[1] =~ /^users-?export$/) {
    open(my $fh, ">", $ARGV[2]) or die "cannot open > $ARGV[2]: $!";
    my $users = esGet("/${PREFIX}users/_search?size=1000");
    foreach my $hit (@{$users->{hits}->{hits}}) {
        print $fh "{\"index\": {\"_index\": \"${PREFIX}users\", \"_id\": \"" . $hit->{_id} . "\"}}\n";
        print $fh to_json($hit->{_source}) . "\n";
    }
    close($fh);
    exit 0;
} elsif ($ARGV[1] =~ /^(rotate|expire)$/) {
    showHelp("Invalid expire <type>") if ($ARGV[2] !~ /^(hourly|hourly[23468]|hourly12|daily|weekly|monthly)$/);
    showHelp("Invalid expire <num>, must be a positive number") if ($ARGV[3] !~ /^\d+$/ || int($ARGV[3]) < 1);

    # First handle sessions expire
    my $indicesa = esGet("/_cat/indices/${OLDPREFIX}sessions2-*,${PREFIX}sessions3-*?format=json", 1);
    my %indices = map { $_->{index} => $_ } @{$indicesa};

    my $endTime = time();
    my $endTimeIndex2 = time2index($ARGV[2], "${OLDPREFIX}sessions2-", $endTime);
    delete $indices{$endTimeIndex2}; # Don't optimize current index

    my $endTimeIndex3 = time2index($ARGV[2], "${PREFIX}sessions3-", $endTime);
    delete $indices{$endTimeIndex3}; # Don't optimize current index

    my @startTime = kind2time($ARGV[2], int($ARGV[3]));

    parseArgs(4);

    # Must be after parseArgs so --segments has been seen
    $SEGMENTSMIN = $SEGMENTS if ($SEGMENTSMIN == -1);

    my $startTime = mktimegm(@startTime);
    my @warmTime = kind2time($WARMKIND, $WARMAFTER);
    my $warmTime = mktimegm(@warmTime);
    my $optimizecnt = 0;
    my $warmcnt = 0;
    my @indiceskeys = sort (keys %indices);

    foreach my $i (@indiceskeys) {
        my $t = index2time($i);
        if ($t >= $startTime) {
            $indices{$i}->{OPTIMIZEIT} = 1;
            $optimizecnt++;
        }
        if ($WARMAFTER != -1 && $t < $warmTime) {
            $indices{$i}->{WARMIT} = 1;
            $warmcnt++;
        }
    }

    my $nodes = esGet("/_nodes");
    $main::numberOfNodes = dataNodes($nodes->{nodes});
    my $shardsPerNode = ceil($SHARDS * ($REPLICAS+1) / $main::numberOfNodes);
    $shardsPerNode = $SHARDSPERNODE if ($SHARDSPERNODE eq "null" || $SHARDSPERNODE > $shardsPerNode);

    dbESVersion();
    optimizeOther() unless $NOOPTIMIZE ;
    logmsg sprintf ("Expiring %s sessions indices, %s optimizing %s, warming %s\n", commify(scalar(keys %indices) - $optimizecnt), $NOOPTIMIZE?"Not":"", commify($optimizecnt), commify($warmcnt));
    esPost("/_flush/synced", "", 1);

    @indiceskeys = reverse(@indiceskeys) if ($REVERSE);

    # Get all the settings at once, we use below to see if we need to change them
    my $settings = esGet("/_settings?flat_settings&master_timeout=${ESTIMEOUT}s", 1);

    # Find all the shards that have too many segments and increment the OPTIMIZEIT count or not warm
    my $shards = esGet("/_cat/shards/${OLDPREFIX}sessions2*,${PREFIX}sessions3*?h=i,sc&format=json");
    for my $i (@{$shards}) {
        # Don't autovivify indices we already removed above, like the current one
        next if (!exists $indices{$i->{i}});

        # Missing means the index was never marked, don't warn about it
        my $molochtype = $settings->{$i->{i}}->{settings}->{"index.routing.allocation.require.molochtype"} // "";

        # Not expiring and too many segments
        if (exists $indices{$i->{i}}->{OPTIMIZEIT} && defined $i->{sc} && int($i->{sc}) > $SEGMENTSMIN) {
            # Either not only optimizing warm or make sure we are green warm
            if (!$OPTIMIZEWARM ||
                ($molochtype eq "warm" && ($indices{$i->{i}}->{health} // "") eq "green")) {

                $indices{$i->{i}}->{OPTIMIZEIT}++;
            }
        }

        if (exists $indices{$i->{i}}->{WARMIT} && $molochtype ne "warm") {
            $indices{$i->{i}}->{WARMIT}++;
        }
    }

    foreach my $i (@indiceskeys) {
        progress("$i ");
        if (exists $indices{$i}->{OPTIMIZEIT}) {

            # 1 is set if it shouldn't be expired, > 1 means it needs to be optimized
            if ($indices{$i}->{OPTIMIZEIT} > 1) {
                esForceMerge($i, $SEGMENTS, 1) unless $NOOPTIMIZE;
            }

            if ($REPLICAS != -1) {
                if (!exists $settings->{$i} ||
                    $settings->{$i}->{settings}->{"index.number_of_replicas"} ne "$REPLICAS" ||
                    ("$shardsPerNode" eq "null" && exists $settings->{$i}->{settings}->{"index.routing.allocation.total_shards_per_node"}) ||
                    ("$shardsPerNode" ne "null" && $settings->{$i}->{settings}->{"index.routing.allocation.total_shards_per_node"} ne "$shardsPerNode")) {

                    esPut("/$i/_settings?master_timeout=${ESTIMEOUT}s", qq({"index": {"number_of_replicas":${REPLICAS}, "routing.allocation.total_shards_per_node": ${shardsPerNode}}}), 1);
                }
            }
        } else {
            esDelete("/$i", 1);
        }

        if (exists $indices{$i}->{WARMIT} && $indices{$i}->{WARMIT} > 1) {
            esPut("/$i/_settings?master_timeout=${ESTIMEOUT}s", '{"index": {"routing.allocation.require.molochtype": "warm"}}', 1);
        }
    }
    esPost("/_flush/synced", "", 1);

    # Now figure out history expire
    my $hindices = esGet("/${PREFIX}history_v1-*,${OLDPREFIX}history_v1-*/_alias", 1);

    my $endTimeIndex = time2index("weekly", "${OLDPREFIX}history_v1-", $endTime);
    delete $hindices->{$endTimeIndex};

    $endTimeIndex = time2index("weekly", "${PREFIX}history_v1-", $endTime);
    delete $hindices->{$endTimeIndex};

    @startTime = gmtime($endTime);
    $startTime[3] -= 7 * $HISTORY;

    $optimizecnt = 0;
    $startTime = mktimegm(@startTime);
    while ($startTime <= $endTime + 2*24*60*60) {
        my $iname = time2index("weekly", "${PREFIX}history_v1-", $startTime);
        my $inameold = time2index("weekly", "${OLDPREFIX}history_v1-", $startTime);
        if (exists $hindices->{$iname} && !exists $hindices->{$iname}->{OPTIMIZEIT}) {
            $hindices->{$iname}->{OPTIMIZEIT} = 1;
            $optimizecnt++;
        } elsif (exists $hindices->{"$iname-shrink"} && !exists $hindices->{"$iname-shrink"}->{OPTIMIZEIT}) {
            $hindices->{"$iname-shrink"}->{OPTIMIZEIT} = 1;
            $optimizecnt++;
        } elsif (exists $hindices->{$inameold} && !exists $hindices->{$inameold}->{OPTIMIZEIT}) {
            $hindices->{$inameold}->{OPTIMIZEIT} = 1;
            $optimizecnt++;
        } elsif (exists $hindices->{"$inameold-shrink"} && !exists $hindices->{"$inameold-shrink"}->{OPTIMIZEIT}) {
            $hindices->{"$inameold-shrink"}->{OPTIMIZEIT} = 1;
            $optimizecnt++;
        }
        $startTime += 24*60*60;
    }

    logmsg sprintf ("Expiring %s history indices, %s optimizing %s\n", commify(scalar(keys %{$hindices}) - $optimizecnt), $NOOPTIMIZE?"Not":"", commify($optimizecnt));
    foreach my $i (sort (keys %{$hindices})) {
        progress("$i ");
        if (! exists $hindices->{$i}->{OPTIMIZEIT}) {
            esDelete("/$i", 1);
        }
    }
    esForceMerge("${OLDPREFIX}history_*,${PREFIX}history_*", 1, 1) unless $NOOPTIMIZE;
    esPost("/_flush/synced", "", 1);

    # Detections expire like history, by week
    my $dindices = esGet("/${PREFIX}detections_v1-*/_alias", 1);
    my @dstart = gmtime($endTime);
    $dstart[3] -= 7 * $DETECTIONS;
    my $dkeep = 0;
    for (my $t = mktimegm(@dstart); $t <= $endTime + 2*24*60*60; $t += 24*60*60) {
        my $iname = time2index("weekly", "${PREFIX}detections_v1-", $t);
        $dkeep++ if (exists $dindices->{$iname} && !exists $dindices->{$iname}->{KEEPIT});
        $dindices->{$iname}->{KEEPIT} = 1 if (exists $dindices->{$iname});
    }
    logmsg sprintf ("Expiring %s detections indices\n", commify(scalar(keys %{$dindices}) - $dkeep));
    foreach my $i (sort (keys %{$dindices})) {
        progress("$i ");
        esDelete("/$i", 1) if (! exists $dindices->{$i}->{KEEPIT});
    }

    # Give the cluster a kick to rebalance
    esPost("/_cluster/reroute?master_timeout=${ESTIMEOUT}s&retry_failed");
    exit 0;
} elsif ($ARGV[1] eq "optimize") {
    my $indices = esGet("/${OLDPREFIX}sessions2-*,${PREFIX}sessions3*/_alias", 1);

    dbESVersion();
    $main::userAgent->timeout(7200);
    esPost("/_flush/synced", "", 1);
    optimizeOther();
    logmsg sprintf "Optimizing %s Session Indices\n", commify(scalar(keys %{$indices}));
    foreach my $i (sort (keys %{$indices})) {
        progress("$i ");
        esForceMerge($i, $SEGMENTS, 1);
    }
    esPost("/_flush/synced", "", 1);
    logmsg "Optimizing History\n";
    esForceMerge("${PREFIX}history_v1-*", 1, 1);
    logmsg "\n";
    exit 0;
} elsif ($ARGV[1] eq "optimize-admin") {
    $main::userAgent->timeout(7200);
    esPost("/_flush/synced", "", 1);
    optimizeOther();
    esForceMerge("${PREFIX}history_*", 1, 0);
    exit 0;
} elsif ($ARGV[1] =~ /^(disable-?users)$/) {
    showHelp("Invalid number of <days>") if (!defined $ARGV[2] || $ARGV[2] !~ /^[+-]?\d+$/);

    my $users = esGet("/${PREFIX}users/_search?size=10000&q=enabled:true+AND+createEnabled:false+AND+_exists_:lastUsed+AND+-userId:role\\:*");
    my $total = $users->{hits}->{total}->{value} // $users->{hits}->{total};
    logmsg "WARNING - more than 10000 users matched, only the first 10000 were considered\n" if (defined $total && $total > 10000);
    my $rmcount = 0;
    my $epoch = time();

    foreach my $hit (@{$users->{hits}->{hits}}) {
        my $lastUsed = $hit->{_source}->{lastUsed};
        $lastUsed = $lastUsed / 1000;  # convert to seconds
        $lastUsed = $epoch - $lastUsed; # in seconds
        $lastUsed = $lastUsed / 86400; # days since last used
        next if ($lastUsed <= $ARGV[2]);
        my $userId = $hit->{_source}->{userId};
        print "Disabling user: $userId\n";
        esPost("/${PREFIX}users/_update/$userId", '{"doc": {"enabled": false}}');
        $rmcount++;
    }

    if ($rmcount == 0) {
      print "No users disabled\n";
    } else {
      print "$rmcount user(s) disabled\n";
    }

    exit 0;
} elsif ($ARGV[1] =~ /^(users-?update)$/) {
    parseArgs(3);

    my $pattern = $ARGV[2];
    showHelp("Must give at least one of --addRole, --removeRole, --set or --unset")
        if (!@ADDROLE && !@REMOVEROLE && !@SETPERM && !@UNSETPERM);

    # The users mapping is dynamic:strict, so a typo'd field name would be
    # rejected by OpenSearch/Elasticsearch. Fail here with a useful message instead.
    my %settable = map { $_ => 1 } qw(enabled webEnabled headerAuthEnabled emailSearch removeEnabled
                                      packetSearch hideStats hideFiles hidePcap disablePcapDownload disableCron hideDetections hideFeatherprint
                                      expression timeLimit userName welcomeMsgNum);
    my %systemRoles = map { $_ => 1 } qw(superAdmin usersAdmin arkimeAdmin arkimeUser parliamentAdmin
                                         parliamentUser wiseAdmin wiseUser cont3xtAdmin cont3xtUser
                                         dbAdmin mcpUser);

    foreach my $role (@ADDROLE, @REMOVEROLE) {
        showHelp("Role '$role' must be a system role or start with 'role:'")
            if (!$systemRoles{$role} && $role !~ /^role:/);
    }

    my %sets;
    foreach my $kv (@SETPERM) {
        showHelp("--set must look like <field>=<value>, got '$kv'") if ($kv !~ /^([^=]+)=(.*)$/);
        my ($field, $value) = ($1, $2);
        showHelp("Unknown user field '$field', must be one of: " . join(", ", sort keys %settable)) if (!$settable{$field});
        # Keep booleans/numbers typed, everything else stays a string
        if ($value =~ /^(true|false)$/) {
            $sets{$field} = $value eq "true" ? JSON::true : JSON::false;
        } elsif ($value =~ /^-?\d+$/) {
            $sets{$field} = int($value);
        } else {
            $sets{$field} = $value;
        }
    }

    # totpSecret can only be cleared, the way to reset a lost TOTP when no other admin can
    my %unsettable = (%settable, totpSecret => 1);
    foreach my $field (@UNSETPERM) {
        showHelp("Unknown user field '$field', must be one of: " . join(", ", sort keys %unsettable)) if (!$unsettable{$field});
    }

    # Glob by default since these are bulk edits and a stray regex '.' would
    # match everyone. --regex is there when you really want it.
    my $re;
    if ($USEREGEX) {
        $re = qr/^$pattern$/;
    } else {
        my $g = quotemeta($pattern);
        $g =~ s/\\\*/.*/g;
        $g =~ s/\\\?/./g;
        $re = qr/^$g$/;
    }

    # Fetch the roles plus anything we might unset, so we only report users that
    # actually have the field, without pulling every full user document
    my $srcParam = join(",", "userId", "roles", "createEnabled", @UNSETPERM);
    my $users = esGet("/${PREFIX}users/_search?size=10000&_source=${srcParam}");
    my $total = $users->{hits}->{total}->{value} // $users->{hits}->{total};
    logmsg "WARNING - more than 10000 users, only the first 10000 were considered\n" if (defined $total && $total > 10000);

    my $changed = 0;
    my $matched = 0;

    foreach my $hit (@{$users->{hits}->{hits}}) {
        my $userId = $hit->{_source}->{userId};
        next if (!defined $userId);
        # Roles are stored as users too. Only touch them if asked for explicitly.
        next if ($userId =~ /^role:/ && $pattern !~ /^role:/);
        next if ($userId !~ $re);
        $matched++;

        my %doc;
        my @what;

        if (@ADDROLE || @REMOVEROLE) {
            my @roles = @{$hit->{_source}->{roles} // []};
            # Legacy createEnabled means usersAdmin
            push(@roles, "usersAdmin") if ($hit->{_source}->{createEnabled} && !grep { $_ eq "usersAdmin" } @roles);
            my %have = map { $_ => 1 } @roles;
            my %remove = map { $_ => 1 } @REMOVEROLE;

            foreach my $role (@ADDROLE) {
                next if ($have{$role});
                push(@roles, $role);
                $have{$role} = 1;
                push(@what, "+$role");
            }

            my @kept = grep { !$remove{$_} } @roles;
            if (scalar @kept != scalar @roles) {
                push(@what, map { "-$_" } grep { $have{$_} } @REMOVEROLE);
                @roles = @kept;
            }

            if (@what) {
                $doc{roles} = \@roles;
                $doc{createEnabled} = (grep { $_ eq "usersAdmin" } @roles) ? JSON::true : JSON::false;
            }
        }

        foreach my $field (keys %sets) {
            $doc{$field} = $sets{$field};
            push(@what, "$field=" . (ref($sets{$field}) ? ($sets{$field} ? "true" : "false") : $sets{$field}));
        }

        # Only report fields that actually have a value. json null decodes to
        # undef, so an already cleared field is correctly left alone and
        # re-running the same command is a no-op.
        my @unset = grep { defined $hit->{_source}->{$_} } @UNSETPERM;
        push(@what, map { "unset $_" } @unset);

        next if (!@what);

        # null clears a field, which User treats the same as not being set at
        # all, so the value falls back to whatever the user's roles give
        $doc{$_} = undef foreach (@unset);

        if ($DRYRUN) {
            print "Would update $userId: " . join(", ", @what) . "\n";
        } else {
            print "Updating $userId: " . join(", ", @what) . "\n";
            esPost("/${PREFIX}users/_update/$userId", to_json({doc => \%doc}));
        }
        $changed++;
    }

    esPost("/${PREFIX}users/_refresh", "") if ($changed && !$DRYRUN);

    print "$matched user(s) matched '$pattern', $changed " . ($DRYRUN ? "would be changed" : "changed") . "\n";
    exit 0;
} elsif ($ARGV[1] =~ /^(shareables-?import)$/) {
    parseArgs(3);

    my $what = $ARGV[2] // "all";
    showHelp("Unknown shareables-import type '$what', must be one of: all, " . join(", ", sort keys %SHAREABLE_IMPORTS))
        if ($what ne "all" && !$SHAREABLE_IMPORTS{$what});

    my ($copied, $skipped) = shareablesImport($what, $DRYRUN, 0);

    print "$copied " . ($DRYRUN ? "would be copied" : "copied") . ", $skipped already existed\n";
    print "The originals were left on the user, so Arkime 6 keeps working. Re-run any time to pick up new ones.\n";
    exit 0;
} elsif ($ARGV[1] =~ /^(set-?shortcut)$/) {
    showHelp("Invalid name $ARGV[2], names cannot have special characters except '-' and '_'") if ($ARGV[2] =~ /[^-a-zA-Z0-9_]/);
    showHelp("file '$ARGV[4]' not found") if (! -e $ARGV[4]);
    showHelp("file '$ARGV[4]' empty") if (-z $ARGV[4]);

    parseArgs(5);

    showHelp("Type must be ip, string, or number instead of $TYPE") if ($TYPE !~ /^(string|ip|number)$/);

    # read shortcuts file
    my $shortcutValues;
    open(my $fh, '<', $ARGV[4]);
    {
      local $/;
      $shortcutValues = <$fh>;
    }
    close($fh);

    my $shortcutsArray = [split /[\n,]/, $shortcutValues];

    my $shortcutName = $ARGV[2];
    my $shortcutUserId = $ARGV[3];

    my $shortcuts = esGet("/${PREFIX}lookups/_search?q=name:${shortcutName}");

    my $existingShortcut;
    foreach my $shortcut (@{$shortcuts->{hits}->{hits}}) {
      next unless ($shortcut->{_source}->{name} eq $shortcutName);
      $existingShortcut = $shortcut;
      last;
    }

    # create shortcut object
    my $newShortcut;
    $newShortcut->{name} = $shortcutName;
    $newShortcut->{userId} = $shortcutUserId;
    $newShortcut->{$TYPE} = $shortcutsArray;
    if ($existingShortcut) { # use existing optional fields
      if ($existingShortcut->{_source}->{description}) {
        $newShortcut->{description} = $existingShortcut->{_source}->{description};
      }
      if ($existingShortcut->{_source}->{users}) {
        $newShortcut->{users} = $existingShortcut->{_source}->{users};
      }
      if ($existingShortcut->{_source}->{roles}) {
        $newShortcut->{roles} = $existingShortcut->{_source}->{roles};
      }
    }
    if ($DESCRIPTION) {
      $newShortcut->{description} = $DESCRIPTION;
    }
    if ($SHAREUSERS) {
      $newShortcut->{users} = [split /[,]/, $SHAREUSERS];
    }
    if ($SHAREROLES) {
      $newShortcut->{roles} = [split /[,]/, $SHAREROLES];
    }
    if ($LOCKED) {
      $newShortcut->{locked} = \1;
    }
    if ($SYSTEM || ($existingShortcut && $existingShortcut->{_source}->{system})) {
      $newShortcut->{system} = \1;
    }
    $newShortcut->{updateTime} = time() * 1000;

    my $verb = "Created";
    if ($existingShortcut) { # update the shortcut
      $verb = "Updated";
      my $id = $existingShortcut->{_id};
      esPost("/${PREFIX}lookups/_doc/${id}", to_json($newShortcut));
    } else { # create the shortcut
      esPost("/${PREFIX}lookups/_doc", to_json($newShortcut));
    }

    # increment the _meta version by 1
    my $mapping = esGet("/${PREFIX}lookups/_mapping");
    my @indices = keys %{$mapping};
    my $index = $indices[0];
    my $meta = $mapping->{$index}->{mappings}->{_meta};


    $meta->{version}++;
    esPut("/${PREFIX}lookups/_mapping", to_json({"_meta" => $meta}));

    print "${verb} shortcut ${shortcutName}\n";

    exit 0;
} elsif ($ARGV[1] =~ /^(shrink)$/) {
    parseArgs(5);
    die "Only shrink history, sessions2, and sessions3 indices" if ($ARGV[2] !~ /(sessions2|sessions3|history)/);
    die "<num> must be a positive number" if ($ARGV[4] !~ /^\d+$/ || int($ARGV[4]) < 1);

    logmsg("Moving all shards for ${PREFIX}$ARGV[2] to $ARGV[3]\n");
    my $json = esPut("/${PREFIX}$ARGV[2]/_settings?master_timeout=${ESTIMEOUT}s", "{\"settings\": {\"index.routing.allocation.total_shards_per_node\": null, \"index.routing.allocation.require._name\" : \"$ARGV[3]\", \"index.blocks.write\": true}}");

    while (1) {
      $json = esGet("/_cluster/health?wait_for_no_relocating_shards=true&timeout=30s", 1);
      last if ($json->{relocating_shards} == 0);
      progress("Waiting for relocation to finish\n");
    }
    logmsg("Shrinking ${PREFIX}$ARGV[2] to ${PREFIX}$ARGV[2]-shrink\n");
    $json = esPut("/${PREFIX}$ARGV[2]/_shrink/${PREFIX}$ARGV[2]-shrink?master_timeout=${ESTIMEOUT}s&copy_settings=true", '{"settings": {"index.routing.allocation.require._name": null, "index.blocks.write": null, "index.codec": "best_compression", "index.number_of_shards": ' . $ARGV[4] . '}}');

    logmsg("Checking for completion\n");
    my $status = esGet("/${PREFIX}$ARGV[2]-shrink/_refresh", 0);
    $status = esGet("/${PREFIX}$ARGV[2]-shrink/_flush", 0);
    $status = esGet("/_stats/docs", 0);
    if ($status->{indices}->{"${PREFIX}$ARGV[2]-shrink"}->{primaries}->{docs}->{count} == $status->{indices}->{"${PREFIX}$ARGV[2]"}->{primaries}->{docs}->{count}) {
        logmsg("Deleting old index\n");
        esDelete("/${PREFIX}$ARGV[2]", 1);
        esPut("/${PREFIX}$ARGV[2]-shrink/_settings?master_timeout=${ESTIMEOUT}s", "{\"index.routing.allocation.total_shards_per_node\" : $SHARDSPERNODE}") if ($SHARDSPERNODE ne "null");
    } else {
        logmsg("Doc counts don't match, not deleting old index\n");
    }
    exit 0;
} elsif ($ARGV[1] eq "recreate-users") {
    waitFor("USERS", "This will delete and recreate the users index");
    esDelete("/${PREFIX}users_v*", 1);
    esDelete("/${PREFIX}users", 1);
    usersCreate();
    exit 0;
} elsif ($ARGV[1] eq "recreate-stats") {
    waitFor("STATS", "This will delete and recreate the stats index, make sure no captures are running");
    esDelete("/${PREFIX}stats_v*", 1);
    esDelete("/${PREFIX}stats", 1);
    statsCreate();
    exit 0;
} elsif ($ARGV[1] eq "recreate-dstats") {
    waitFor("DSTATS", "This will delete and recreate the dstats index, make sure no captures are running");
    esDelete("/${PREFIX}dstats_v*", 1);
    esDelete("/${PREFIX}dstats", 1);
    dstatsCreate();
    exit 0;
} elsif ($ARGV[1] eq "recreate-fields") {
    waitFor("FIELDS", "This will delete and recreate the fields index, make sure no captures are running");
    esDelete("/${PREFIX}fields_v*", 1);
    esDelete("/${PREFIX}fields", 1);
    fieldsCreate();
    exit 0;
} elsif ($ARGV[1] eq "recreate-files") {
    waitFor("FILES", "This will copy ${PREFIX}files to ${PREFIX}files-tmp, recreate the files index, copy ${PREFIX}files-tmp back, make sure no captures are running");
    dbCheckForActivity($PREFIX);
    esDelete("/${PREFIX}files-tmp", 1);
    if (esCheckAlias("${PREFIX}files", "${PREFIX}files_v30") && esIndexExists("${PREFIX}files_v30")) {
        esCopy("${PREFIX}files_v30", "${PREFIX}files-tmp");
    } else {
        esCopy("${PREFIX}files", "${PREFIX}files-tmp");
    }
    esDelete("/${PREFIX}files_v*", 1);
    esDelete("/${PREFIX}files", 1);
    filesCreate();
    esCopy("${PREFIX}files-tmp", "${PREFIX}files_v30");
    exit 0;
} elsif ($ARGV[1] eq "update-fields") {
    fieldsUpdate();
    exit 0;
} elsif ($ARGV[1] eq "update-history") {
    historyUpdate();
    exit 0;
} elsif ($ARGV[1] eq "update-detections") {
    detectionsUpdate();
    exit 0;
} elsif ($ARGV[1] =~ /^es-adduser$/) {
    my $password = waitForPassword("Enter 6+ character OpenSearch/Elasticsearch password for $ARGV[2]:");
    my $json = to_json({
      roles => ["superuser"],
      password => $password});
    esPost("/_security/user/$ARGV[2]", $json);
    exit 0;
} elsif ($ARGV[1] =~ /^es-passwd$/) {
    my $user = (@ARGV >= 3) ? $ARGV[2] : "yourself";
    my $password = waitForPassword("Enter 6+ character OpenSearch/Elasticsearch password for $user:");
    my $json = to_json({password => $password});
    if (@ARGV < 3) {
        esPost("/_security/user/_password", $json);
    } else {
        esPost("/_security/user/$ARGV[2]/_password", $json);
    }
    exit 0;
} elsif ($ARGV[1] =~ /^es-addapikey$/) {
    my $json = to_json({ name => $ARGV[2] });
    $json = esPost("/_security/api_key", $json);
    print Dumper($json);
    print "\n";
    my $key = encode_base64($json->{id} . ':' . $json->{api_key});
    print "Add to config file:\nelasticsearchAPIKey=$key\n";
    exit 0;
} elsif ($ARGV[1] eq "force-sessions3-update") {
    my $nodes = esGet("/_nodes");
    $main::numberOfNodes = dataNodes($nodes->{nodes});
    if (int($SHARDS) > $main::numberOfNodes) {
        die "Can't set shards ($SHARDS) greater than the number of nodes ($main::numberOfNodes)";
    } elsif ($SHARDS == -1) {
        $SHARDS = $main::numberOfNodes;
        if ($SHARDS > 24) {
            logmsg "Setting # of shards to 24, use --shards for a different number\n";
            $SHARDS = 24;
        }
    }
    waitFor("SESSIONS3UPDATE", "This will update the sessions3 template and all sessions3 indices");
    sessions3Update();
    exit 0;
} elsif ($ARGV[1] eq "info") {
    dbVersion(0);
    my $stemplate = esGet("/_template/${PREFIX}sessions3_template?flat_settings", 1)->{"${PREFIX}sessions3_template"};
    my $esversion = dbESVersion();
    my $catNodes = esGet("/_cat/nodes?format=json&bytes=b&h=name,diskTotal,role");
    my $status = esGet("/_stats/docs,store", 1);
    my $minMax = esPost("/${OLDPREFIX}sessions2-*,${PREFIX}sessions3-*/_search?size=0", '{"aggs":{ "min" : { "min" : { "field" : "lastPacket" } }, "max" : { "max" : { "field" : "lastPacket" } } } }', 1);
    my $ilm = esGet("/_ilm/policy/${PREFIX}molochsessions", 1);
    my $ism = esGet("/_plugins/_ism/policies/${PREFIX}molochsessions", 1);

    my $sessions = 0;
    my $sessionsBytes = 0;
    my $sessionsTotalBytes = 0;

    my @sessions = grep /^(${PREFIX}sessions[23]-|${OLDPREFIX}sessions2-)/, keys %{$status->{indices}};
    foreach my $index (@sessions) {
        $sessions += $status->{indices}->{$index}->{primaries}->{docs}->{count};
        $sessionsBytes += int($status->{indices}->{$index}->{primaries}->{store}->{size_in_bytes});
        $sessionsTotalBytes += int($status->{indices}->{$index}->{total}->{store}->{size_in_bytes});
    }

    my $diskTotal = 0;
    my $dataNodes = 0;
    my $totalNodes = 0;
    foreach my $node (@{$catNodes}) {
        $totalNodes++;
        next unless ($node->{role} =~ /d/);
        $diskTotal += $node->{diskTotal};
        $dataNodes++;
    }

    my $historys = 0;
    my $historysBytes = 0;
    my @historys = grep /^(${PREFIX}history_v1-|${OLDPREFIX}history_v1-)/, keys %{$status->{indices}};
    foreach my $index (@historys) {
        $historys += $status->{indices}->{$index}->{primaries}->{docs}->{count};
        $historysBytes += $status->{indices}->{$index}->{primaries}->{store}->{size_in_bytes};
    }

    sub printIndex {
        my ($status, $name) = @_;
        my $index = $status->{indices}->{$PREFIX.$name} // $status->{indices}->{$OLDPREFIX.$name} // $status->{indices}->{$name};
        return if (!$index);
        printf "%-20s %17s (%s bytes)\n", $name . ":", commify($index->{primaries}->{docs}->{count}), commify($index->{primaries}->{store}->{size_in_bytes});
    }

    printf "Cluster Name:        %17s\n", $esversion->{cluster_name};
    printf "ES Version:          %17s\n", $esversion->{version}->{number};
    printf "DB Version:          %17s\n", $main::versionNumber;
    if ($stemplate) {
        printf "Tmpl Shards:         %17s\n", $stemplate->{settings}->{"index.number_of_shards"};
        printf "Tmpl ShardsPerNode:  %17s\n", $stemplate->{settings}->{"index.routing.allocation.total_shards_per_node"};
        printf "Tmpl Replicas:       %17s\n", $stemplate->{settings}->{"index.number_of_replicas"};
    }
    printf "OS/ES Data Nodes:    %17s/%s\n", commify($dataNodes), commify($totalNodes);
    printf "Sessions Indices:    %17s\n", commify(scalar(@sessions));
    printf "Sessions:            %17s (%s bytes)\n", commify($sessions), commify($sessionsBytes);
    if (scalar(@sessions) > 0 && $dataNodes > 0) {
        printf "Sessions Density:    %17s (%s bytes)\n", commify(int($sessions/($dataNodes*scalar(@sessions)))),
                                                       commify(int($sessionsBytes/($dataNodes*scalar(@sessions))));
        my $days =  (int($minMax->{aggregations}->{max}->{value}) - int($minMax->{aggregations}->{min}->{value}))/(24*60*60*1000);

        printf "MB per Day:          %17s\n", commify(int($sessionsTotalBytes/($days*1000*1000))) if ($days > 0);
        printf "Sessions Days:       %17.2f (%s - %s)\n", $days, $minMax->{aggregations}->{min}->{value_as_string}, $minMax->{aggregations}->{max}->{value_as_string};
        printf "Possible Sessions Days:  %13.2f\n", (0.95*$diskTotal)/($sessionsTotalBytes/$days) if ($days > 0);

        if (exists $ilm->{"${PREFIX}molochsessions"} && exists $ilm->{"${PREFIX}molochsessions"}->{policy}->{phases}->{delete}) {
            printf "ILM Delete Age:      %17s\n", $ilm->{"${PREFIX}molochsessions"}->{policy}->{phases}->{delete}->{min_age};
        }

        if (exists $ism->{policy} && exists $ism->{policy}->{states}->[0]) {
            printf "ISM Delete Age:      %17s\n", $ism->{policy}->{states}->[0]->{transitions}->[0]->{conditions}->{min_index_age};
        }
    }
    printf "History Indices:     %17s\n", commify(scalar(@historys));
    printf "Histories:           %17s (%s bytes)\n", commify($historys), commify($historysBytes);
    if (scalar(@historys) > 0 && $dataNodes > 0) {
        printf "History Density:     %17s (%s bytes)\n", commify(int($historys/($dataNodes*scalar(@historys)))),
                                                       commify(int($historysBytes/($dataNodes*scalar(@historys))));
    }

    printIndex($status, "configs_v50");

    printIndex($status, "dstats_v30");
    printIndex($status, "dstats_v4");
    printIndex($status, "dstats_v3");

    printIndex($status, "fields_v30");
    printIndex($status, "fields_v3");
    printIndex($status, "fields_v2");

    printIndex($status, "files_v30");
    printIndex($status, "files_v6");
    printIndex($status, "files_v5");

    printIndex($status, "hunts_v30");
    printIndex($status, "hunts_v2");
    printIndex($status, "hunts_v1");

    printIndex($status, "lookups_v30");

    printIndex($status, "notifiers_v40");

    printIndex($status, "parliament_v50");
    printIndex($status, "parliament_issues_v70");

    printIndex($status, "queries_v30");

    printIndex($status, "shareables_v60");

    printIndex($status, "featherprint_v70");
    printIndex($status, "featherprint_history_v70");

    printIndex($status, "sequence_v30");
    printIndex($status, "sequence_v3");
    printIndex($status, "sequence_v2");

    printIndex($status, "stats_v30");
    printIndex($status, "stats_v4");
    printIndex($status, "stats_v3");

    printIndex($status, "users_v30");
    printIndex($status, "users_v7");
    printIndex($status, "users_v6");
    printIndex($status, "users_v5");
    printIndex($status, "users_v4");

    printIndex($status, "views_v40");

    printIndex($status, "cont3xt_history");
    printIndex($status, "cont3xt_links");
    printIndex($status, "cont3xt_overviews");
    printIndex($status, "cont3xt_views");
    exit 0;
} elsif ($ARGV[1] eq "mv") {
    if ($#ARGV == 3) {
        my $hits = esFilesByName($ARGV[2]);
        die "Couldn't find '$ARGV[2]' in db\n" if (@{$hits} == 0);

        foreach my $hit (@{$hits}) {
            my $script = to_json({script => {source => 'ctx._source.name = params.n; ctx._source.locked = 1', params => {n => $ARGV[3]}}});
            esPost("/${PREFIX}files/_update/" . $hit->{_id}, $script);
        }
        logmsg "Moved " . scalar (@{$hits}) . " file(s) in database\n";
    } else {
        if (($ARGV[3] =~ m{/$} ? 1 : 0) != ($ARGV[4] =~ m{/$} ? 1 : 0)) {
            waitFor("YES", "Use trailing / on one argument and not the other?");
        }
        my $query = to_json({'query' => {'bool' => {'must' => [{'term' => {'node' => $ARGV[2]}}, {'prefix' => {'name' => $ARGV[3]}}]}}});
        my $results = esScroll("${PREFIX}files", $query);
        my $len = length($ARGV[3]);
        foreach my $hit (@{$results}) {
            substr($hit->{_source}->{name}, 0, $len, $ARGV[4]);
            esPost("/${PREFIX}files/_update/" . $hit->{_id}, to_json({doc => {name => $hit->{_source}->{name}, locked => 1}}), 0);
        }
        logmsg "Moved " . scalar (@{$results}) . " file(s) in database\n";
    }
    exit 0;
} elsif ($ARGV[1] eq "rm") {
    my $hits = esFilesByName($ARGV[2]);
    die "Couldn't find '$ARGV[2]' in db\n" if (@{$hits} == 0);

    foreach my $hit (@{$hits}) {
        esDelete("/${PREFIX}files/_doc/" . $hit->{_id}, 0);
    }
    logmsg "Removed " . scalar (@{$hits}) . " file(s) in database\n";
    exit 0;
} elsif ($ARGV[1] =~ /^rm-?missing$/) {
    my $results = esGet("/${PREFIX}files/_search?size=10000&q=node:$ARGV[2]");
    die "Couldn't find '$ARGV[2]' in db\n" if (@{$results->{hits}->{hits}} == 0);
    logmsg "Need to remove references to these files from database:\n";
    my $cnt = 0;
    foreach my $hit (@{$results->{hits}->{hits}}) {
        next if (-f $hit->{_source}->{name});
        logmsg $hit->{_source}->{name}, "\n";
        $cnt++;
    }
    die "Nothing found to remove." if ($cnt == 0);
    logmsg "\n";
    waitFor("YES", "Do you want to remove file references from database?");
    foreach my $hit (@{$results->{hits}->{hits}}) {
        next if (-f $hit->{_source}->{name});
        esDelete("/${PREFIX}files/_doc/" . $hit->{_id}, 0);
    }
    exit 0;
} elsif ($ARGV[1] =~ /^rm-?node$/) {
    esGet("/${PREFIX}files,${PREFIX}dstats,${PREFIX}stats/_refresh", 1);
    my $results;

    $results = esGet("/${PREFIX}files/_search?size=1000&q=node:$ARGV[2]&rest_total_hits_as_int=true");
    logmsg "Deleting ", $results->{hits}->{total}, " files\n";
    while ($results->{hits}->{total} > 0) {
        foreach my $hit (@{$results->{hits}->{hits}}) {
            esDelete("/${PREFIX}files/_doc/" . $hit->{_id}, 0);
        }
        esPost("/_flush/synced", "", 1);
        esGet("/${PREFIX}files/_refresh", 1);
        $results = esGet("/${PREFIX}files/_search?size=1000&q=node:$ARGV[2]&rest_total_hits_as_int=true");
    }

    esDelete("/${PREFIX}stats/_doc/" . $ARGV[2], 1);

    $results = esGet("/${PREFIX}dstats/_search?size=1000&q=nodeName:$ARGV[2]&rest_total_hits_as_int=true");
    logmsg "Deleting ", $results->{hits}->{total}, " stats\n";
    while ($results->{hits}->{total} > 0) {
        foreach my $hit (@{$results->{hits}->{hits}}) {
            esDelete("/${PREFIX}dstats/_doc/" . $hit->{_id}, 0);
        }
        esPost("/_flush/synced", "", 1);
        esGet("/${PREFIX}dstats/_refresh", 1);
        $results = esGet("/${PREFIX}dstats/_search?size=1000&q=nodeName:$ARGV[2]&rest_total_hits_as_int=true");
    }
    exit 0;
} elsif ($ARGV[1] =~ /^hide-?node$/) {
    my $results = esGet("/${PREFIX}stats/_doc/$ARGV[2]", 1);
    die "Node $ARGV[2] not found" if (!$results->{found});
    esPost("/${PREFIX}stats/_update/$ARGV[2]", '{"doc": {"hide": true}}');
    exit 0;
} elsif ($ARGV[1] =~ /^unhide-?node$/) {
    my $results = esGet("/${PREFIX}stats/_doc/$ARGV[2]", 1);
    die "Node $ARGV[2] not found" if (!$results->{found});
    esPost("/${PREFIX}stats/_update/$ARGV[2]", '{"script" : "ctx._source.remove(\"hide\")"}');
    exit 0;
} elsif ($ARGV[1] =~ /^show-?nodes$/) {
    my $results = esGet("/${PREFIX}stats/_search?size=1000");
    print sprintf("%-20s %-36s %-19s  %-10s\n", "Node", "Host", "Last Update", "Version");
    foreach my $hit (@{$results->{hits}->{hits}}) {
        my $source = $hit->{_source};
        print sprintf("%-20s %-36s %-19s  %-10s", 
            $source->{nodeName}, 
            $source->{hostname}, 
            exists $source->{currentTime} ? strftime("%Y/%m/%d %H:%M:%S", localtime($source->{currentTime})) : "",
            exists $source->{ver} ? $source->{ver} : "");
        if ($source->{hide}) {
            print "  (hidden)";
        }
        print "\n";
    }
    exit 0;
} elsif ($ARGV[1] =~ /^add-?alias$/) {
    my $results = esGet("/${PREFIX}stats/_doc/$ARGV[2]", 1);
    die "Node $ARGV[2] already exists, must remove first" if ($results->{found});
    esPost("/${PREFIX}stats/_doc/$ARGV[2]", to_json({ nodeName => $ARGV[2], hostname => $ARGV[3], hide => JSON::true }));
    exit 0;
} elsif ($ARGV[1] =~ /^add-?missing$/) {
    my $dir = $ARGV[3];
    chop $dir if (substr($dir, -1) eq "/");
    die "Please use full path, like the pcapDir setting, instead of '.'" if ($dir eq ".");
    opendir(my $dh, $dir) || die "Can't opendir $dir: $!";
    my @files = grep { m/^\Q$ARGV[2]\E-/ && -f "$dir/$_" } readdir($dh);
    closedir $dh;
    logmsg "Checking ", scalar @files, " files, this may take a while.\n";
    foreach my $file (@files) {
        next if ($file !~ /(\d+)-(\d+)\.(pcap|arkime)/);
        my $filenum = int($2);
        my $ctime = (stat("$dir/$file"))[10];
        my $info = esGet("/${PREFIX}files/_doc/$ARGV[2]-$filenum", 1);
        if (!$info->{found}) {
            logmsg "Adding $dir/$file $filenum $ctime\n";
            esPost("/${PREFIX}files/_doc/$ARGV[2]-$filenum", to_json({
                         'locked' => 0,
                         'first' => $ctime,
                         'num' => $filenum,
                         'name' => "$dir/$file",
                         'node' => $ARGV[2]}), 1);
        } elsif ($verbose > 0) {
            logmsg "Ok $dir/$file\n";
        }
    }
    exit 0;
} elsif ($ARGV[1] =~ /^sync-?files$/) {
    my @nodes = split(/[,;]/, $ARGV[2]);
    my @dirs = split(/[,;]/, $ARGV[3]);

    # find all local files, do this first also to make sure we can access dirs
    my @localfiles = ();
    foreach my $dir (@dirs) {
        chop $dir if (substr($dir, -1) eq "/");
        die "Please use full path, like the pcapDir setting, instead of '.'" if ($dir eq ".");
        opendir(my $dh, $dir) || die "Can't opendir $dir: $!";
        foreach my $node (@nodes) {
            my @files = grep { m/^\Q$node\E-(\d+)-(\d+)\.(pcap|arkime)/ && -f "$dir/$_" } readdir($dh);
            @files = map "$dir/$_", @files;
            push (@localfiles, @files);
            rewinddir($dh);
        }
        closedir $dh;
    }

    # See what files are in db
    my $remotefiles = esScroll("${PREFIX}files", to_json({'query' => {'terms' => {'node' => \@nodes}}}));
    logmsg("\n") if ($verbose > 0);
    my %remotefileshash;
    foreach my $hit (@{$remotefiles}) {
        if (! -f $hit->{_source}->{name}) {
            progress("Removing " . $hit->{_source}->{name} . " id: " . $hit->{_id} . "\n");
            esDelete("/${PREFIX}files/_doc/" . $hit->{_id}, 1);
        } else {
            $remotefileshash{$hit->{_source}->{name}} = $hit->{_source};
        }
    }

    # Now see which local are missing
    foreach my $file (@localfiles) {
        next if ($file !~ /\/([^\/]*)-(\d+)-(\d+)\.(pcap|arkime)/);
        my @stat = stat("$file");
        if (!exists $remotefileshash{$file}) {
            my $node = $1;
            my $filenum = int($3);
            progress("Adding $file $node $filenum $stat[7]\n");
            esPost("/${PREFIX}files/_doc/$node-$filenum", to_json({
                         'locked' => 0,
                         'first' => $stat[10],
                         'num' => $filenum,
                         'name' => "$file",
                         'node' => $node,
                         'filesize' => $stat[7]}), 1);
        } elsif (!exists $remotefileshash{$file}->{filesize} || $stat[7] != $remotefileshash{$file}->{filesize}) {
            progress("Updating filesize $file $stat[7]\n");
            my $node = $1;
            my $filenum = int($3);
            $remotefileshash{$file}->{filesize} = $stat[7];
            esPost("/${PREFIX}files/_doc/$node-$filenum", to_json($remotefileshash{$file}), 1);
        }
    }
    logmsg("\n") if ($verbose > 0);
    exit 0;
} elsif ($ARGV[1] =~ /^(field-list)$/) {
    my $results = esGet("/${PREFIX}fields/_search?size=10000", 1);

    printf("%-40s %-12s %8s\n", "Expression", "Type", "Disabled");
    foreach my $hit (sort {$a->{_id} cmp $b->{_id}} (@{$results->{hits}->{hits}})) {
        #print Dumper($hit);
        printf("%-40s %-12s %8s\n", $hit->{_id}, $hit->{_source}->{type}, $hit->{_source}->{disabled} ? "true" : "false");
    }
    exit 0;
} elsif ($ARGV[1] =~ /^(field-rm)$/) {
    my $result = esGet("/${PREFIX}fields/_doc/$ARGV[2]", 1);
    my $found = $result->{found};
    die "Field $ARGV[2] isn't found" if (!$found);

    my $json = esDelete("/${PREFIX}fields/_doc/$ARGV[2]?refresh", 1);
    exit 0;
} elsif ($ARGV[1] =~ /^(field-enable)$/) {
    my $result = esGet("/${PREFIX}fields/_doc/$ARGV[2]", 1);
    my $found = $result->{found};
    die "Field $ARGV[2] isn't found" if (!$found);

    esPost("/${PREFIX}fields/_update/$ARGV[2]", "{\"doc\":{\"disabled\": false}}");
    exit 0;
} elsif ($ARGV[1] =~ /^(field-disable)$/) {
    my $result = esGet("/${PREFIX}fields/_doc/$ARGV[2]", 1);
    my $found = $result->{found};
    die "Field $ARGV[2] isn't found" if (!$found);

    esPost("/${PREFIX}fields/_update/$ARGV[2]", "{\"doc\":{\"disabled\": true}}");
    exit 0;
} elsif ($ARGV[1] =~ /^(field)$/) {
    my $result = esGet("/${PREFIX}fields/_doc/$ARGV[3]", 1);
    my $found = $result->{found};
    die "Field $ARGV[3] isn't found" if (!$found);

    esPost("/${PREFIX}fields/_update/$ARGV[3]", "{\"doc\":{\"disabled\":" . ($ARGV[2] eq "disable"?"true":"false").  "}}");
    exit 0;
} elsif ($ARGV[1] =~ /^force-?put-?version$/) {
    die "This command doesn't work anymore, use force-sessions3-update";
} elsif ($ARGV[1] =~ /^set-?replicas$/) {
    die "<num> must be a number" if ($ARGV[3] !~ /^\d+$/);
    esPost("/_flush/synced", "", 1);
    esPut("/${PREFIX}$ARGV[2]/_settings?master_timeout=${ESTIMEOUT}s", "{\"index.number_of_replicas\" : $ARGV[3]}");
    exit 0;
} elsif ($ARGV[1] =~ /^set-?shards-?per-?node$/) {
    die "<num> must be a number or null" if ($ARGV[3] !~ /^(\d+|null)$/);
    esPost("/_flush/synced", "", 1);
    esPut("/${PREFIX}$ARGV[2]/_settings?master_timeout=${ESTIMEOUT}s", "{\"index.routing.allocation.total_shards_per_node\" : $ARGV[3]}");
    exit 0;
} elsif ($ARGV[1] =~ /^set-?allocation-?enable$/) {
    esPost("/_flush/synced", "", 1);
    if ($ARGV[2] eq "null") {
        esPut("/_cluster/settings?master_timeout=${ESTIMEOUT}s", "{ \"persistent\": { \"cluster.routing.allocation.enable\": null}}");
    } else {
        esPut("/_cluster/settings?master_timeout=${ESTIMEOUT}s", "{ \"persistent\": { \"cluster.routing.allocation.enable\": \"$ARGV[2]\"}}");
    }
    exit 0;
} elsif ($ARGV[1] =~ /^allocate-?empty$/) {
    die "<shard> must be a number" if ($ARGV[4] !~ /^\d+$/);
    my $result = esPost("/_cluster/reroute?master_timeout=${ESTIMEOUT}s", to_json({commands => [{allocate_empty_primary => {index => $ARGV[3], shard => int($ARGV[4]), node => $ARGV[2], accept_data_loss => JSON::true}}]}));
    exit 0;
} elsif ($ARGV[1] =~ /^unflood-?stage$/) {
    esPut("/${PREFIX}$ARGV[2]/_settings?master_timeout=${ESTIMEOUT}s", "{\"index.blocks.read_only_allow_delete\" : null}");
    exit 0;
} elsif ($ARGV[1] =~ /^ilm$/) {
    parseArgs(4);
    my $forceTime = $ARGV[2];
    die "force time must be num followed by h or d" if ($forceTime !~ /^\d+[hd]$/);
    my $deleteTime = $ARGV[3];
    die "delete time must be num followed by h or d" if ($deleteTime !~ /^\d+[hd]$/);
    $REPLICAS = 0 if ($REPLICAS == -1);
    $HISTORY = $HISTORY * 7;

    print "Creating history ilm policy '${PREFIX}molochhistory' with: deleteTime ${HISTORY}d\n";
    print "Creating sessions ilm policy '${PREFIX}molochsessions' with: forceTime: $forceTime deleteTime: $deleteTime segments: $SEGMENTS replicas: $REPLICAS\n";
    print "You will need to run db.pl upgrade with --ilm to update the templates the first time you turn ilm on.\n";
    my $hpolicy =
qq/ {
  "policy": {
    "phases": {
      "delete": {
        "min_age": "${HISTORY}d",
        "actions": {
          "delete": {}
        }
      }
    }
  }
}/;
    esPut("/_ilm/policy/${PREFIX}molochhistory?master_timeout=${ESTIMEOUT}s", $hpolicy);
    esPut("/${PREFIX}history_v*/_settings?master_timeout=${ESTIMEOUT}s", qq/{"settings": {"index.lifecycle.name": "${PREFIX}molochhistory"}}/, 1);
    print "History Policy:\n$hpolicy\n" if ($verbose > 1);

    my $detectionsDays = $DETECTIONS * 7;
    print "Creating detections ilm policy '${PREFIX}arkimedetections' with: deleteTime ${detectionsDays}d\n";
    my $dpolicy = $hpolicy;
    $dpolicy =~ s/"min_age": "${HISTORY}d"/"min_age": "${detectionsDays}d"/;
    esPut("/_ilm/policy/${PREFIX}arkimedetections?master_timeout=${ESTIMEOUT}s", $dpolicy);
    esPut("/${PREFIX}detections_v*/_settings?master_timeout=${ESTIMEOUT}s", qq/{"settings": {"index.lifecycle.name": "${PREFIX}arkimedetections"}}/, 1);

    my $policy;
    if ($DOHOTWARM) {
        $policy =
qq/ {
  "policy": {
    "phases": {
      "hot": {
        "min_age": "0ms",
        "actions": {
          "set_priority": {
            "priority": 95
          }
        }
      },
      "warm": {
        "min_age": "$forceTime",
        "actions": {
          "allocate": {
            "number_of_replicas": $REPLICAS,
            "require": {
              "molochtype": "warm"
            }
          },
          "forcemerge": {
            "max_num_segments": $SEGMENTS
          },
          "set_priority": {
            "priority": 10
          }
        }
      },
      "delete": {
        "min_age": "$deleteTime",
        "actions": {
          "delete": {}
        }
      }
    }
  }
}/;
    } else {
        $policy =
qq/ {
  "policy": {
    "phases": {
      "warm": {
        "min_age": "$forceTime",
        "actions": {
          "allocate": {
            "number_of_replicas": $REPLICAS
          },
          "forcemerge": {
            "max_num_segments": $SEGMENTS
          },
          "set_priority": {
            "priority": 10
          }
        }
      },
      "delete": {
        "min_age": "$deleteTime",
        "actions": {
          "delete": {}
        }
      }
    }
  }
}/;
    }
    esPut("/_ilm/policy/${PREFIX}molochsessions?master_timeout=${ESTIMEOUT}s", $policy);
    esPut("/${OLDPREFIX}sessions2-*,${PREFIX}sessions3-*/_settings?allow_no_indices=true&master_timeout=${ESTIMEOUT}s", qq/{"settings": {"index.lifecycle.name": "${PREFIX}molochsessions"}}/, 1);
    print "Policy:\n$policy\n" if ($verbose > 1);
    exit 0;
} elsif ($ARGV[1] =~ /^ism$/) {
    parseArgs(4);
    my $forceTime = $ARGV[2];
    die "force time must be num followed by h or d" if ($forceTime !~ /^\d+[hd]$/);
    my $deleteTime = $ARGV[3];
    die "delete time must be num followed by h or d" if ($deleteTime !~ /^\d+[hd]$/);
    $REPLICAS = 0 if ($REPLICAS == -1);
    $HISTORY = $HISTORY * 7;

    print "Creating history ism policy '${PREFIX}history' with: deleteTime ${HISTORY}d\n";
    print "Creating sessions ism policy '${PREFIX}sessions' with: forceTime: $forceTime deleteTime: $deleteTime segments: $SEGMENTS replicas: $REPLICAS\n";

    #### HISTORY ####
    my $hpolicy =
qq/{"policy": {
  "description" : "Delete Arkime history indices",
  "default_state" : "warm",
  "states" : [
    {
      "name" : "warm",
      "transitions" : [
        {
          "state_name" : "delete",
          "conditions" : {
            "min_index_age" : "${HISTORY}d"
          }
        }
      ]
    },
    {
      "name" : "delete",
      "actions" : [
        {
          "delete" : { }
        }
      ]
    }
  ],
  "ism_template" : [
    {
      "index_patterns" : [
        "${PREFIX}history_v*"
      ],
      "priority" : 95
    }
  ]
}}/;

    my $hprevious = esGet("/_plugins/_ism/policies/${PREFIX}history", 1);
    if (exists $hprevious->{policy}) {
      esPut("/_plugins/_ism/policies/${PREFIX}history?if_seq_no=$hprevious->{_seq_no}&if_primary_term=$hprevious->{_primary_term}", $hpolicy);
      esPost("/_plugins/_ism/change_policy/${PREFIX}history_v*", qq/{"policy_id": "${PREFIX}history"}/, 1);
      esPost("/_plugins/_ism/add/${PREFIX}history_v*", qq/{"policy_id": "${PREFIX}history"}/, 1);
    } else {
      esPut("/_plugins/_ism/policies/${PREFIX}history", $hpolicy);
      esPost("/_plugins/_ism/add/${PREFIX}history_v*", qq/{"policy_id": "${PREFIX}history"}/, 1);
    }
    print "History Policy:\n$hpolicy\n" if ($verbose > 1);

    #### DETECTIONS ####
    my $detectionsDays = $DETECTIONS * 7;
    my $dpolicy = $hpolicy;
    $dpolicy =~ s/Delete Arkime history indices/Delete Arkime detections indices/;
    $dpolicy =~ s/"min_index_age" : "${HISTORY}d"/"min_index_age" : "${detectionsDays}d"/;
    $dpolicy =~ s/"${PREFIX}history_v\*"/"${PREFIX}detections_v*"/;
    my $dprevious = esGet("/_plugins/_ism/policies/${PREFIX}detections", 1);
    if (exists $dprevious->{policy}) {
      esPut("/_plugins/_ism/policies/${PREFIX}detections?if_seq_no=$dprevious->{_seq_no}&if_primary_term=$dprevious->{_primary_term}", $dpolicy);
      esPost("/_plugins/_ism/change_policy/${PREFIX}detections_v*", qq/{"policy_id": "${PREFIX}detections"}/, 1);
    } else {
      esPut("/_plugins/_ism/policies/${PREFIX}detections", $dpolicy);
    }
    esPost("/_plugins/_ism/add/${PREFIX}detections_v*", qq/{"policy_id": "${PREFIX}detections"}/, 1);

    #### SESSIONS ####
    my $policy;
    my $allocation = "";
    if ($DOHOTWARM) {
      $allocation = qq/{"allocation" : {"require" : { "molochtype" : "warm" }, "wait_for" : true }},/;
    }

$policy = qq/{
  "policy" : {
    "description" : "Arkime sessions3 Policy",
    "default_state" : "hot",
    "states" : [
      {
        "name" : "hot",
        "transitions" : [
          {
            "state_name" : "warm",
            "conditions" : {
              "min_index_age" : "$forceTime"
            }
          }
        ]
      },
      {
        "name" : "warm",
        "actions" : [
          {
            "retry" : {
              "count" : 3,
              "backoff" : "exponential",
              "delay" : "1m"
            },
            "force_merge" : {
              "max_num_segments" : $SEGMENTS
            }
          },
          $allocation
          {
            "retry" : {
              "count" : 3,
              "backoff" : "exponential",
              "delay" : "1m"
            },
            "replica_count" : {
              "number_of_replicas" : $REPLICAS
            }
          }
        ],
        "transitions" : [
          {
            "state_name" : "delete",
            "conditions" : {
              "min_index_age" : "$deleteTime"
            }
          }
        ]
      },
      {
        "name" : "delete",
        "actions" : [
          {
            "retry" : {
              "count" : 3,
              "backoff" : "exponential",
              "delay" : "1m"
            },
            "delete" : { }
          }
        ],
        "transitions" : [ ]
      }
    ],
    "ism_template" : [
      {
        "index_patterns" : [
          "${PREFIX}sessions3-*"
        ],
        "priority" : 95
      }
    ]
  }
}/;

    my $previous = esGet("/_plugins/_ism/policies/${PREFIX}sessions", 1);
    if (exists $previous->{policy}) {
      esPut("/_plugins/_ism/policies/${PREFIX}sessions?if_seq_no=$previous->{_seq_no}&if_primary_term=$previous->{_primary_term}", $policy);
      esPost("/_plugins/_ism/change_policy/${PREFIX}sessions3-*", qq/{"policy_id": "${PREFIX}sessions"}/, 1);
      esPost("/_plugins/_ism/add/${PREFIX}sessions3-*", qq/{"policy_id": "${PREFIX}sessions"}/, 1);
    } else {
      esPut("/_plugins/_ism/policies/${PREFIX}sessions", $policy);
      esPost("/_plugins/_ism/add/${PREFIX}sessions3-*", qq/{"policy_id": "${PREFIX}sessions"}/, 1);
    }

    print "Policy:\n$policy\n" if ($verbose > 1);
    exit 0;
} elsif ($ARGV[1] =~ /^reindex$/) {
    my ($src, $dst);

    my $MODE = 0;
    if ($ARGV[-1] eq "--nopcap") {
        $MODE = 1;
        pop @ARGV;
    } elsif ($ARGV[-1] eq "--nopacketlen") {
        $MODE = 2;
        pop @ARGV;
    }

    if (scalar @ARGV == 3) {
        $src = $ARGV[2];
        if ($src =~ /\*/) {
            showHelp("Can not have an * in src index name without supplying a dst index name");
        }

        if ($src =~ /-shrink/) {
            $dst = $src =~ s/-shrink//rg;
        } elsif ($src =~ /-reindex/) {
            $dst = $src =~ s/-reindex//rg;
        } else {
            $dst = "$src-reindex";
        }
        print "src: $src dst: $dst\n";
    } elsif (scalar @ARGV == 4) {
        $src = $ARGV[2];
        $dst = $ARGV[3];
    } else {
        showHelp("Invalid arguments");
    }

    my $query = {"source" => {"index" => $src}, "dest" => {"index" => $dst}, "conflicts" => "proceed"};
    if ($MODE == 1) {
        $query->{script} = {"source" => 'ctx._source.remove("packetPos");ctx._source.remove("packetLen");ctx._source.remove("fileId");'};
    } elsif ($MODE == 2) {
        $query->{script} = {"source" => 'ctx._source.remove("packetLen");'};
    }

    my $result = esPost("/_reindex?wait_for_completion=false&slices=auto", to_json($query));
    die Dumper($result) if (! exists $result->{task});
    my $task = $result->{task};
    print "task: $task\n";
    sleep 10;

    my $srcCount = esGet("/$src/_count")->{count};
    my $dstCount = esGet("/$dst/_count")->{count};

    my $lastp = -1;
    while (1) {
        $result = esGet("/_tasks/$task");
        $dstCount = esGet("/$dst/_count")->{count};
        die Dumper($result->{error}) if (exists $result->{error});
        my $p = $srcCount > 0 ? int($dstCount * 100 / $srcCount) : 100;
        if ($lastp != $p) {
            print (scalar localtime() . " $p% ($dstCount/$srcCount)\n");
            $lastp = $p;
        }
        last if ($result->{completed});
        sleep 30;
    }
    esGet("/${dst}/_flush", 1);
    esGet("/${dst}/_refresh", 1);
    $srcCount = esGet("/$src/_count")->{count};
    $dstCount = esGet("/$dst/_count")->{count};
    die "Mismatched counts $srcCount != $dstCount" if ($srcCount != $dstCount);

    # A wildcard src can also match dst, deleting what we just created
    foreach my $pattern (split(/,/, $src)) {
        my $re = quotemeta($pattern);
        $re =~ s/\\\*/.*/g;
        $re =~ s/\\\?/./g;
        die "Not deleting src '$src' since '$pattern' also matches dst '$dst'" if ($dst =~ /^$re$/);
    }
    esDelete("/$src", 1);
    print "Deleted $src\n";
    exit 0;
} elsif ($ARGV[1] =~ /^reindex-sessions2$/) {
    # sessions2 (flat dbField) -> sessions3 (ECS nested path) rename map,
    # derived from the same %ECSPROP table used to add ECS aliases during upgrade.
    my %s2to3;
    foreach my $ecs (keys (%ECSPROP)) {
        $s2to3{$ECSPROP{$ecs}->{path}} = $ecs;
    }

    # Expand the source argument into a list of sessions2 indices
    my $srcArg = $ARGV[2];
    my @srcIndices;
    if ($srcArg =~ /\*/) {
        my $matches = esMatchingIndices($srcArg);
        @srcIndices = sort grep {$_ ne ""} split(/,/, $matches);
        die "No indices match '$srcArg'\n" if (@srcIndices == 0);
    } else {
        @srcIndices = ($srcArg);
    }

    if (scalar @ARGV == 4 && scalar @srcIndices != 1) {
        showHelp("Can only supply a <dst> when <src> is a single index");
    }

    foreach my $src (@srcIndices) {
        # sessions2-YYMMDD (optionally prefixed) => ${PREFIX}sessions3-YYMMDD
        my $dst;
        if (scalar @ARGV == 4) {
            $dst = $ARGV[3];
        } elsif ($src =~ /sessions2-(.+)$/) {
            $dst = "${PREFIX}sessions3-$1";
        } else {
            logmsg "Skipping '$src', doesn't look like a sessions2 index\n";
            next;
        }

        if (!esIndexExists($src)) {
            logmsg "Skipping '$src', index does not exist\n";
            next;
        }

        my $srcCount = esGet("/$src/_count", 1)->{count} // 0;
        print scalar localtime(), " $src => $dst ($srcCount docs)\n";

        # Scroll through the source index and bulk index into the destination,
        # keeping the same _id and renaming fields to the sessions3 ECS layout.
        my $done = 0;
        my $errors = 0;
        my $lastp = -1;
        my $scrollId = "";
        my $startTime = time();
        while (1) {
            my $url;
            my $query;
            if ($scrollId eq "") {
                $url = "/$src/_search?scroll=10m&size=500";
                $query = to_json({"sort" => ["_doc"]});
            } else {
                $url = "/_search/scroll";
                $query = to_json({"scroll" => "10m", "scroll_id" => $scrollId});
            }

            my $incoming = esPost($url, $query, 1);
            die "Scroll failed for $src: " . Dumper($incoming) if (! exists $incoming->{hits});
            $scrollId = $incoming->{_scroll_id};
            my @hits = @{$incoming->{hits}->{hits}};
            last if (@hits == 0);

            # Build the bulk body, splitting so each request stays well under
            # the ES 100MB bulk limit.
            my $body = "";
            foreach my $hit (@hits) {
                my $newdoc = sessions2to3Doc($hit->{_source}, \%s2to3);
                my $meta = to_json({"index" => {"_index" => $dst, "_id" => $hit->{_id}}});
                my $line = $meta . "\n" . to_json($newdoc) . "\n";

                if (length($body) + length($line) > 90 * 1000 * 1000) {
                    $errors += esBulkSessions2($body);
                    $body = "";
                }
                $body .= $line;
            }
            $errors += esBulkSessions2($body) if (length($body) > 0);

            $done += scalar @hits;

            my $p = $srcCount > 0 ? int($done * 100 / $srcCount) : 100;
            if ($p != $lastp) {
                print scalar localtime(), " $src $p% ($done/$srcCount)\n";
                $lastp = $p;
            }
        }

        # Clear the scroll context, POST would just fetch the next page
        esDelete("/_search/scroll/$scrollId", 1) if ($scrollId ne "");

        esGet("/${dst}/_flush", 1);
        esGet("/${dst}/_refresh", 1);
        my $dstCount = esGet("/$dst/_count", 1)->{count} // 0;
        my $elapsed = time() - $startTime;
        print scalar localtime(), " $src done: indexed $done, $errors errors, dst now has $dstCount docs (${elapsed}s)\n";
        logmsg "WARNING - $src had $srcCount docs but $dst has $dstCount, check for errors above\n" if ($dstCount < $srcCount);
    }
    exit 0;
} elsif ($ARGV[1] =~ /^repair$/) {
    my @arkimeIndices = ({
            name => "configs_v50",
            alias => "configs",
            create => \&configsCreate,
            update => undef,
        },
        {
            name => "dstats_v30",
            alias => "dstats",
            create => \&dstatsCreate,
            update => \&dstatsUpdate,
        },
        {
            name => "fields_v30",
            alias => "fields",
            create => \&fieldsCreate,
            update => \&fieldsUpdate,
        },
        {
            name => "files_v30",
            alias => "files",
            create => \&filesCreate,
            update => \&filesUpdate,
        },
        {
            name => "hunts_v30",
            alias => "hunts",
            create => \&huntsCreate,
            update => \&huntsUpdate,
        },
        {
            name => "lookups_v30",
            alias => "lookups",
            create => \&lookupsCreate,
            update => \&lookupsUpdate,
        },
        {
            name => "notifiers_v40",
            alias => "notifiers",
            create => \&notifiersCreate,
            update => \&notifiersUpdate,
        },
        {
            name => "parliament_v50",
            alias => "parliament",
            create => \&parliamentCreate,
            update => \&parliamentUpdate,
        },
        {
            name => "queries_v30",
            alias => "queries",
            create => \&queriesCreate,
            update => \&queriesUpdate,
        },
        {
            name => "shareables_v60",
            alias => "shareables",
            create => \&shareablesCreate,
            update => \&shareablesUpdate,
        },
        {
            name => "featherprint_v70",
            alias => "featherprint",
            create => \&featherprintCreate,
            update => \&featherprintUpdate,
        },
        {
            name => "featherprint_history_v70",
            alias => "featherprint_history",
            create => \&featherprintHistoryCreate,
            update => \&featherprintHistoryUpdate,
        },
        {
            name => "stats_v30",
            alias => "stats",
            create => \&statsCreate,
            update => \&statsUpdate,
        },
        {
            name => "users_v30",
            alias => "users",
            create => \&usersCreate,
            update => \&usersUpdate,
        },
        {
            name => "views_v40",
            alias => "views",
            create => \&viewsCreate,
            update => \&viewsUpdate,
       });

    my $nodes = esGet("/_nodes");
    $main::numberOfNodes = dataNodes($nodes->{nodes});
    dbVersion(1);

    print "This will try and repair your Elasticsearch/OpenSearch database for Arkime.\n";
    print "You will be asked to confirm each step, with a default choice in [] if you hit Enter\n";
    print "PLEASE STOP ALL CAPTURE PROCESSES BEFORE CONTINUING\n";
    print "\n";

    if ($main::versionNumber != $VERSION) {
        print "??? The db.pl version ($VERSION) doesn't match the db version ($main::versionNumber), we do NOT recommend trying to do a repair. Continue ";
        my $choice = waitForRE(qr/^(yes|no)$/, "(yes or no)?");
        exit 1 if ($choice ne "yes");
    }

    my $indicesa = esGet("/_cat/indices/${PREFIX}*?format=json", 1);
    my %indices = map { $_->{index} => $_ } @{$indicesa};

    my $aliasesa = esGet("/_cat/aliases/${PREFIX}*?format=json", 1);
    my %aliases = map { $_->{alias} => $_ } @{$aliasesa};

    # An Elasticsearch upgrade reindex replaces NAME with reindexed-v8-NAME and makes NAME an alias.
    # sequence has _source disabled so it can't be reindexed, sequenceRecreate copies the versions instead.
    my $seqi = "${PREFIX}sequence_v30";
    if (!defined $indices{$seqi} && defined $aliases{$seqi}) {
        my $real = $aliases{$seqi}->{index};
        print "??? '$seqi' is an alias to index '$real', probably from an Elasticsearch upgrade, do you want to rename '$real' back to '$seqi'? ";
        my $choice = waitForRE(qr/^[yn]?$/, "([y]/n)?");
        die "Can not repair without index $seqi\n" if ($choice eq "n");

        print "    Renaming $real -> $seqi\n";
        sequenceRecreate($real);
        $indices{$seqi} = {index => $seqi};
    } elsif (defined $indices{$seqi} && (dbESVersion()->{version}->{distribution} // "") ne "opensearch") {
        my $settings = esGet("/$seqi/_settings/index.version.created", 1);
        my $created = $settings->{$seqi}->{settings}->{index}->{version}->{created} // 8000000;
        if ($created < 8000000) {
            print "??? '$seqi' was created by Elasticsearch 7, Elasticsearch 9 won't open it and it can't be reindexed, do you want to recreate it? ";
            my $choice = waitForRE(qr/^[yn]?$/, "([y]/n)?");
            if ($choice ne "n") {
                print "    Recreating $seqi\n";
                sequenceRecreate($seqi);
            } else {
                print "    NOT recreating $seqi\n";
            }
        }
    }

    if (!defined $indices{$seqi}) {
        print "??? Missing index '$seqi', do you want to create it? The file sequences will be set from the files index ";
        my $choice = waitForRE(qr/^[yn]?$/, "([y]/n)?");
        die "Can not repair without index $seqi\n" if ($choice eq "n");
        print "    Creating index $seqi\n";
        sequenceCreate();
        # Capture may have auto created a real index with the alias name, keep its versions
        if (defined $indices{"${PREFIX}sequence"}) {
            sequenceCopyVersions("${PREFIX}sequence", $seqi);
            esDelete("/${PREFIX}sequence", 1);
            esAlias("add", "sequence_v30", "sequence");
        }
    }

    foreach my $aindex (@arkimeIndices) {
        my $i = "${PREFIX}$aindex->{name}";
        my $a = "${PREFIX}$aindex->{alias}";

        print "Looking at index '$i' with alias '$a'\n";

        if (!defined $indices{$i} && defined $aliases{$i}) {
            my $real = $aliases{$i}->{index};
            print "??? '$i' is an alias to index '$real' with " . esDocCount($real) . " items, probably from an Elasticsearch upgrade, do you want to rename '$real' back to '$i'? ";
            my $choice = waitForRE(qr/^[yn]?$/, "([y]/n)?");

            if ($choice ne "n") {
                print "    Renaming $real -> $i\n";
                esAlias("remove", $real, $i, 1);
                $aindex->{create}->();
                esCopy($real, $i);
                esDelete("/$real", 1);
            } else {
                print "    NOT renaming $real -> $i\n";
                next;
            }
        } elsif (defined $indices{$i} && defined $indices{$a}) {
            print "??? There are indices with the real and alias name, which would you like to keep?\n";
            print "??? 1) Keep index '$i' with $indices{$i}->{'docs.count'} items and delete index '$a'\n";
            print "??? 2) Rename '$a' with $indices{$a}->{'docs.count'} items to '$i'\n";
            print "??? 3) Do nothing for these indices\n";
            my $choice = waitForRE(qr/^[123]?$/, "??? ([1], 2, 3)?");

            next if ($choice eq "3");
            if ($choice ne "2") {
                print "    Deleting $a\n";
                esDelete("/$a", 1);
                $aindex->{update}->() if (defined $aindex->{update});
            } else {
                print "    Renaming $a -> $i\n";
                esDelete("/$i", 1);
                $aindex->{create}->();
                esCopy($a, $i);
                esDelete("/$a", 1);
            }
        } elsif (!defined $indices{$i} && defined $indices{$a}) {
            print "??? Index '$i' is missing but index with the alias name '$a' exists with $indices{$a}->{'docs.count'} items, do you want to rename? ";
            my $choice = waitForRE(qr/^[yn]?$/, "([y]/n)?");

            if ($choice ne "n") {
                print "    Renaming $a -> $i\n";
                $aindex->{create}->();
                esCopy($a, $i);
                esDelete("/$a", 1);
            } else {
                print "    NOT renaming $a -> $i\n";
                next;
            }
        } elsif (!defined $indices{$i} && !defined $indices{$a}) {
            print "??? Missing index '$i', do you want to create? ";
            my $choice = waitForRE(qr/^[yn]?$/, "([y]/n)?");

            if ($choice ne "n") {
                print "    Creating index $i\n";
                $aindex->{create}->();
            } else {
                print "    NOT creating index $i\n";
                next;
            }
        } else {
            print "    Trying to update mapping for $i\n";
            $aindex->{update}->() if (defined $aindex->{update});
        }

        esAlias("add", $aindex->{name}, $aindex->{alias});
    }

    # If sequence numbers were lost capture would reuse file numbers, make sure they are past the files index
    esGet("/${PREFIX}files/_refresh", 1);
    my $fileNums = esPost("/${PREFIX}files/_search", to_json({size => 0, aggs => {nodes => {terms => {field => "node", size => 10000}, aggs => {maxNum => {max => {field => "num"}}}}}}), 1);
    foreach my $bucket (@{$fileNums->{aggregations}->{nodes}->{buckets} // []}) {
        my $node = $bucket->{key};
        my $maxNum = int($bucket->{maxNum}->{value} // 0);
        my $id = uriEscape("fn-$node");
        my $seq = esGet("/${PREFIX}sequence/_doc/$id", 1);
        my $seqNum = ($seq->{found}) ? $seq->{_version} : 0;
        next if ($seqNum >= $maxNum);

        print "??? Node '$node' file sequence is $seqNum but the files index goes up to $maxNum, capture would reuse file numbers, do you want to fix? ";
        my $choice = waitForRE(qr/^[yn]?$/, "([y]/n)?");
        if ($choice ne "n") {
            print "    Setting $node file sequence to $maxNum\n";
            esPost("/${PREFIX}sequence/_doc/$id?timeout=${ESTIMEOUT}s&version_type=external&version=$maxNum", "{}", 1);
        } else {
            print "    NOT fixing $node file sequence\n";
        }
    }

    my $templatesa = esGet("/_cat/templates/${PREFIX}*?format=json", 1);
    my %templates = map { $_->{name} => $_ } @{$templatesa};

    if (!defined $templates{"${PREFIX}sessions3_ecs_template"}) {
        sessions3ECSTemplate();
    }

    if (!defined $templates{"${PREFIX}history_v1_template"}) {
        $UPGRADEALLSESSIONS = 0;
        historyUpdate();
    }

    if (!defined $templates{"${PREFIX}detections_v1_template"}) {
        $UPGRADEALLSESSIONS = 0;
        detectionsUpdate();
    }

    # cont3xt exits at startup when its indices are aliases, there are no create functions so use the mapping of the index the alias points to
    my $cont3xtAliases = esGet("/_cat/aliases/cont3xt_*?format=json", 1);
    my %seenAliases;
    foreach my $alias (ref $cont3xtAliases eq "ARRAY" ? @{$cont3xtAliases} : ()) {
        my ($name, $real) = ($alias->{alias}, $alias->{index});
        next if ($name !~ /^cont3xt_(links|views|overviews|history)$/);
        next if ($seenAliases{$name}++);

        print "??? '$name' is an alias to index '$real' with " . esDocCount($real) . " items, probably from an Elasticsearch upgrade, make sure cont3xt is stopped, do you want to rename '$real' back to '$name'? ";
        my $choice = waitForRE(qr/^[yn]?$/, "([y]/n)?");
        if ($choice ne "n") {
            print "    Renaming $real -> $name\n";
            esRecreateFromAlias($name, $real);
        } else {
            print "    NOT renaming $real -> $name\n";
        }
    }

    my $mapping = esGet("/${PREFIX}files_v30/_mapping", 1);
    if (defined $mapping->{$PREFIX . "files_v30"}->{mappings}->{properties}) {
        if (! defined $mapping->{$PREFIX . "files_v30"}->{mappings}->{properties}->{name}->{type} || $mapping->{$PREFIX . "files_v30"}->{mappings}->{properties}->{name}->{type} ne "keyword") {
            print "??? The ${PREFIX}files_v30 index has the wrong mapping for 'name', this will cause PCAP expire issues, should we try and fix it?\n";
            my $choice = waitForRE(qr/^[yn]?$/, "([y]/n)?");
            if ($choice ne "n") {
                print "   Copying ${PREFIX}files_v30 to ${PREFIX}files-tmp and back again with the correct mapping\n";
                esDelete("/${PREFIX}files-tmp", 1);
                esCopy("${PREFIX}files_v30", "${PREFIX}files-tmp");
                esDelete("/${PREFIX}files_v30", 1);
                esDelete("/${PREFIX}files", 1);
                filesCreate();
                esCopy("${PREFIX}files-tmp", "${PREFIX}files_v30");
                esAlias("add", "files_v30", "files");
            } else {
                print "    NOT fixing files_v30 mapping\n";
            }
        }
    }

    $mapping = esGet("/${PREFIX}stats_v30/_mapping", 1);
    if (defined $mapping->{$PREFIX . "stats_v30"}->{mappings}->{properties}) {
        if (! defined $mapping->{$PREFIX . "stats_v30"}->{mappings}->{properties}->{hostname}->{type} || $mapping->{$PREFIX . "stats_v30"}->{mappings}->{properties}->{hostname}->{type} ne "keyword") {
            print "??? The ${PREFIX}stats_v30 index has the wrong mapping for 'hostname', this will cause PCAP expire issues, should we try and fix it?\n";
            my $choice = waitForRE(qr/^[yn]?$/, "([y]/n)?");
            if ($choice ne "n") {
                print "   Copying ${PREFIX}stats_v30 to ${PREFIX}stats-tmp and back again with the correct mapping\n";
                esDelete("/${PREFIX}stats-tmp", 1);
                esCopy("${PREFIX}stats_v30", "${PREFIX}stats-tmp");
                esDelete("/${PREFIX}stats_v30", 1);
                esDelete("/${PREFIX}stats", 1);
                statsCreate();
                esCopy("${PREFIX}stats-tmp", "${PREFIX}stats_v30");
                esAlias("add", "stats_v30", "stats");
            } else {
                print "    NOT fixing stats_v30 mapping\n";
            }
        }
    }

    print "Repair complete\n";
    exit 0;
} elsif ($ARGV[1] =~ /^repair-old$/) {
    my $nodes = esGet("/_nodes");
    $main::numberOfNodes = dataNodes($nodes->{nodes});
    dbVersion(1);
    if ($main::versionNumber != $VERSION) {
        die "Must upgrade before trying to do a repair";
    }

    my $indicesa = esGet("/_cat/indices/${PREFIX}*?format=json", 1);
    my %indices = map { $_->{index} => $_ } @{$indicesa};

    foreach my $i ("sequence_v30", "files_v30") {
        if (!defined $indices{"${PREFIX}$i"}) {
            die "--> Couldn't find index ${PREFIX}$i, can not repair\n"
        }
    }

    foreach my $i ("configs_v50", "dstats_v30", "fields_v30", "hunts_v30", "lookups_v30", "notifiers_v40", "parliament_v50", "queries_v30", "shareables_v60", "stats_v30", "users_v30", "views_v40", "featherprint_v70", "featherprint_history_v70") {
        if (!defined $indices{"${PREFIX}$i"}) {
            print "--> Couldn't find index ${PREFIX}$i, repair might fail\n"
        }
    }

    foreach my $i ("dstats", "fields", "stats") {
        if (defined $indices{"${PREFIX}$i"}) {
            print "--> Will delete the index ${PREFIX}$i and recreate as alias\n"
        }
    }

    foreach my $i ("configs", "hunts", "lookups", "notifiers", "parliament", "queries", "shareables", "users", "views", "featherprint", "featherprint_history") {
        if (defined $indices{"${PREFIX}$i"}) {
            print "--> Will delete the index ${PREFIX}$i and recreate as alias, this WILL cause data loss in those indices, maybe cancel and run backup first\n"
        }
    }

    my $templatesa = esGet("/_cat/templates/${PREFIX}*?format=json", 1);
    my %templates = map { $_->{name} => $_ } @{$templatesa};

    foreach my $t ("sessions3_ecs", "history_v1", "detections_v1") {
        if (!defined $templates{"${PREFIX}${t}_template"}) {
            print "--> The ${PREFIX}$t template is missing, will recreate\n"
        }
    }

    waitFor("REPAIR", "Do you want to try and repair your install?");
    $verbose = 3 if ($verbose < 3);

    print "Deleting any indices that should be aliases\n";
    foreach my $i ("configs", "dstats", "fields", "hunts", "lookups", "notifiers", "parliament", "queries", "shareables", "stats", "users", "views", "featherprint", "featherprint_history") {
        esDelete("/${PREFIX}$i", 0) if (defined $indices{"${PREFIX}$i"});
    }

    print "Re-adding aliases\n";
    esAlias("add", "configs_v50", "configs");
    esAlias("add", "dstats_v30", "dstats");
    esAlias("add", "fields_v30", "fields");
    esAlias("add", "files_v30", "files");
    esAlias("add", "hunts_v30", "hunts");
    esAlias("add", "lookups_v30", "lookups");
    esAlias("add", "notifiers_v40", "notifiers");
    esAlias("add", "parliament_v50", "parliament");
    esAlias("add", "queries_v30", "queries");
    esAlias("add", "shareables_v60", "shareables");
    esAlias("add", "sequence_v30", "sequence");
    esAlias("add", "stats_v30", "stats");
    esAlias("add", "users_v30", "users");
    esAlias("add", "views_v40", "views");
    esAlias("add", "featherprint_v70", "featherprint");
    esAlias("add", "featherprint_history_v70", "featherprint_history");

    if (defined $indices{"${PREFIX}users_v30"}) {
        usersUpdate();
    } else {
        usersCreate();
    }

    if (defined $indices{"${PREFIX}fields_v30"}) {
        fieldsUpdate();
    } else {
        fieldsCreate();
    }

    if (defined $indices{"${PREFIX}hunts_v30"}) {
        huntsUpdate();
    } else {
        huntsCreate();
    }

    if (defined $indices{"${PREFIX}stats_v30"}) {
        statsUpdate();
    } else {
        statsCreate();
    }

    if (defined $indices{"${PREFIX}dstats_v30"}) {
        dstatsUpdate();
    } else {
        dstatsCreate();
    }

    if (defined $indices{"${PREFIX}lookups_v30"}) {
        lookupsUpdate();
    } else {
        lookupsCreate();
    }

    if (defined $indices{"${PREFIX}queries_v30"}) {
        queriesUpdate();
    } else {
        queriesCreate();
    }

    if (defined $indices{"${PREFIX}notifiers_v40"}) {
        notifiersUpdate();
    } else {
        notifiersCreate();
    }

    if (defined $indices{"${PREFIX}views_v40"}) {
        viewsUpdate();
    } else {
        viewsCreate();
    }

    if (!defined $indices{"${PREFIX}configs_v50"}) {
        configsCreate();
    }

    if (!defined $indices{"${PREFIX}shareables_v60"}) {
        shareablesCreate();
    } else {
        shareablesUpdate();
    }

    if (!defined $indices{"${PREFIX}featherprint_v70"}) {
        featherprintCreate();
    } else {
        featherprintUpdate();
    }

    if (!defined $indices{"${PREFIX}featherprint_history_v70"}) {
        featherprintHistoryCreate();
    } else {
        featherprintHistoryUpdate();
    }

    if (defined $indices{"${PREFIX}parliament_v50"}) {
        parliamentUpdate();
    } else {
        parliamentCreate();
    }

    if (!defined $templates{"${PREFIX}sessions3_ecs_template"}) {
        sessions3ECSTemplate();
    }

    if (!defined $templates{"${PREFIX}history_v1_template"}) {
        $UPGRADEALLSESSIONS = 0;
        historyUpdate();
    }

    if (!defined $templates{"${PREFIX}detections_v1_template"}) {
        $UPGRADEALLSESSIONS = 0;
        detectionsUpdate();
    }


    print "\n";
    print "* You should also run ./db.pl upgrade again\n";
    print "* If having fields issues make sure you restart 1 capture after running repair to see if it fixes\n";

    exit 0;
}

sub dataNodes
{
my ($nodes) = @_;
    my $total = 0;

    foreach my $key (keys %{$nodes}) {
        $total++ if (grep { /^(data|data_hot)$/ } @{$nodes->{$key}->{roles}});
    }
    return $total;
}


my $health = dbCheckHealth();

my $nodes = esGet("/_nodes");
$main::numberOfNodes = dataNodes($nodes->{nodes});
if ($ARGV[1] !~ /noprompt$/) {
    logmsg "It is STRONGLY recommended that you stop ALL Arkime captures and viewers before proceeding.  Use 'db.pl ${main::elasticsearch} backup' to backup db first.\n\n";
    if ($main::numberOfNodes == 1) {
        logmsg "There is $main::numberOfNodes OpenSearch/Elasticsearch data node, if you expect more please fix first before proceeding.\n\n";
    } else {
        logmsg "There are $main::numberOfNodes OpenSearch/Elasticsearch data nodes, if you expect more please fix first before proceeding.\n\n";
    }
}

if (int($SHARDS) > $main::numberOfNodes) {
    die "Can't set shards ($SHARDS) greater than the number of nodes ($main::numberOfNodes)";
} elsif ($SHARDS == -1) {
    $SHARDS = $main::numberOfNodes;
    if ($SHARDS > 24) {
        logmsg "Setting # of shards to 24, use --shards for a different number\n";
        $SHARDS = 24;
    }
}

dbCheck();

dbVersion(1);

# initorupgrade[noprompt]: pick init for a fresh cluster, upgrade for an existing
# one. The noprompt variant never prompts. Combine with --ifneeded to no-op when
# already current.
if ($ARGV[1] eq "initorupgrade") {
    $ARGV[1] = ($main::versionNumber < 0) ? "init" : "upgrade";
} elsif ($ARGV[1] eq "initorupgradenoprompt") {
    $ARGV[1] = ($main::versionNumber < 0) ? "initnoprompt" : "upgradenoprompt";
}

if ($ARGV[1] =~ /^wipe(noprompt)?$/ && $main::versionNumber != $VERSION) {
    die "Can only use wipe if mappings are up to date.  Use upgrade first.";
}

if ($ARGV[1] =~ /^(init|wipe|clean)/) {

    if ($ARGV[1] eq "init" && $IFNEEDED && $main::versionNumber == $VERSION) {
        exit 0;
    }

    checkPreviousSettings();

    if ($ARGV[1] eq "init" && $main::versionNumber >= 0) {
        logmsg "It appears this OpenSearch/Elasticsearch cluster already has Arkime installed (version $main::versionNumber), this will delete ALL data in OpenSearch/Elasticsearch! (It does not delete the pcap files on disk.)\n\n";
        waitFor("INIT", "do you want to erase everything?");
    } elsif ($ARGV[1] eq "wipe") {
        logmsg "This will delete ALL session data in OpenSearch/Elasticsearch! (It does not delete the pcap files on disk or user info.)\n\n";
        waitFor("WIPE", "do you want to wipe everything?");
    } elsif ($ARGV[1] eq "clean") {
        waitFor("CLEAN", "do you want to clean everything?");
    }
    logmsg "Erasing\n";
    esDelete("/${PREFIX}sequence_v30,${OLDPREFIX}sequence_v3,${OLDPREFIX}sequence_v2,${OLDPREFIX}sequence_v1,${OLDPREFIX}sequence,${PREFIX}sequence?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}files_v30,${OLDPREFIX}files_v6,${OLDPREFIX}files_v5,${OLDPREFIX}files_v4,${OLDPREFIX}files_v3,${OLDPREFIX}files,${PREFIX}files?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}stats_v30,${OLDPREFIX}stats_v4,${OLDPREFIX}stats_v3,${OLDPREFIX}stats_v2,${OLDPREFIX}stats_v1,${OLDPREFIX}stats,${PREFIX}stats?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}dstats_v30,${OLDPREFIX}dstats_v4,${OLDPREFIX}dstats_v3,${OLDPREFIX}dstats_v2,${OLDPREFIX}dstats_v1,${OLDPREFIX}dstats,${PREFIX}dstats?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}fields_v30,${OLDPREFIX}fields_v3,${OLDPREFIX}fields_v2,${OLDPREFIX}fields_v1,${OLDPREFIX}fields,${PREFIX}fields?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}hunts_v30,${OLDPREFIX}hunts_v2,${OLDPREFIX}hunts_v1,${OLDPREFIX}hunts,${PREFIX}hunts?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}lookups_v30,${OLDPREFIX}lookups_v1,${OLDPREFIX}lookups,${PREFIX}lookups?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}notifiers_v40,${PREFIX}notifiers?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}shareables_v60,${PREFIX}shareables?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}featherprint_v70,${PREFIX}featherprint?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}featherprint_history_v70,${PREFIX}featherprint_history?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}featherprint_alerts_v70,${PREFIX}featherprint_alerts?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}views_v40,${PREFIX}views?ignore_unavailable=true", 1);
    my $indices;
    esDeleteIndices($indices, 1) if (($indices = esMatchingIndices("${OLDPREFIX}sessions2-*")) ne "");
    esDeleteIndices($indices, 1) if (($indices = esMatchingIndices("${PREFIX}sessions3-*")) ne "");
    esDeleteIndices($indices, 1) if (($indices = esMatchingIndices("${OLDPREFIX}history_v1-*")) ne "");
    esDeleteIndices($indices, 1) if (($indices = esMatchingIndices("${PREFIX}history_v1-*")) ne "");
    esDeleteIndices($indices, 1) if (($indices = esMatchingIndices("${PREFIX}detections_v1-*")) ne "");
    esDelete("/_template/${OLDPREFIX}template_1", 1);
    esDelete("/_template/${OLDPREFIX}sessions_template", 1);
    esDelete("/_template/${OLDPREFIX}sessions2_template", 1);
    esDelete("/_template/${PREFIX}sessions3_template", 1);
    esDelete("/_template/${PREFIX}sessions3_ecs_template", 1);
    esDelete("/_template/${OLDPREFIX}history_v1_template", 1);
    esDelete("/_template/${PREFIX}history_v1_template", 1);
    esDelete("/_template/${PREFIX}detections_v1_template", 1);
    if ($ARGV[1] =~ /^(init|clean)/) {
        esDelete("/${PREFIX}users_v30,${OLDPREFIX}users_v7,${OLDPREFIX}users_v6,${OLDPREFIX}users_v5,${OLDPREFIX}users,${PREFIX}users?ignore_unavailable=true", 1);
        esDelete("/${PREFIX}queries_v30,${OLDPREFIX}queries_v3,${OLDPREFIX}queries_v2,${OLDPREFIX}queries_v1,${OLDPREFIX}queries,${PREFIX}queries?ignore_unavailable=true", 1);
        esDelete("/${PREFIX}parliament_v50?ignore_unavailable=true", 1);
        esDelete("/${PREFIX}parliament_issues_v70,${PREFIX}parliament_issues?ignore_unavailable=true", 1);
        esDelete("/${PREFIX}configs_v50,${PREFIX}configs?ignore_unavailable=true", 1);
    }
    esDelete("/tagger", 1);

    esGet("/_refresh", 1);
    esGet("/_flush", 1);
    esGet("/_refresh", 1);
    esGet("/_flush", 1);

    exit 0 if ($ARGV[1] =~ "clean");

    logmsg "Creating\n";
    sequenceCreate();
    filesCreate();
    statsCreate();
    dstatsCreate();
    sessions3Update();
    fieldsCreate();
    historyUpdate();
    detectionsUpdate();
    huntsCreate();
    lookupsCreate();
    notifiersCreate();
    viewsCreate();
    shareablesCreate();
    featherprintCreateAll();
    if ($ARGV[1] =~ "init") {
        usersCreate();
        queriesCreate();
        parliamentCreate();
        configsCreate();
    }
} elsif ($ARGV[1] =~ /^(restore|restorenoprompt)$/) {

    logmsg "It is STRONGLY recommended that you stop ALL Arkime captures and viewers before proceeding.\n";

    dbCheckForActivity($PREFIX);

    # backup writes the prefix into the file names, and the cont3xt indices
    # aren't prefixed, so work with full index names here
    my @indices = map { "${PREFIX}$_" } ("users", "sequence", "stats", "queries", "hunts", "files", "fields", "dstats", "lookups", "notifiers", "views", "configs", "parliament", "parliament_issues", "shareables", "featherprint", "featherprint_history");
    push(@indices, "cont3xt_links", "cont3xt_views", "cont3xt_overviews", "cont3xt_history");

    my @filelist = ();
    foreach my $index (@indices) { # list of data, settings, and mappings files
        push(@filelist, "$ARGV[2].${index}.json\n") if (-e "$ARGV[2].${index}.json");
        push(@filelist, "$ARGV[2].${index}.settings.json\n") if (-e "$ARGV[2].${index}.settings.json");
        push(@filelist, "$ARGV[2].${index}.mappings.json\n") if (-e "$ARGV[2].${index}.mappings.json");
    }
    foreach my $index ("sessions3_ecs", "sessions3", "history_v1", "detections_v1") { # list of templates
        @filelist = (@filelist, "$ARGV[2].${PREFIX}${index}.template.json\n") if (-e "$ARGV[2].${PREFIX}${index}.template.json");
    }

    push(@filelist, "$ARGV[2].${PREFIX}aliases.json\n") if (-e "$ARGV[2].${PREFIX}aliases.json");

    my @directory = split(/\//,$ARGV[2]);
    my $basename = $directory[scalar(@directory)-1];
    splice(@directory, scalar(@directory)-1, 1);
    my $path = join("/", @directory);

    die "Cannot find files starting with ${basename}.${PREFIX} in $path" if (scalar(@filelist) == 0);


    logmsg "\nFollowing files will be used for restore\n\n@filelist\n\n";

    waitFor("RESTORE", "do you want to restore? This will delete ALL data [@indices] but sessions and history and restore from backups: files start with $basename in $path") if ($ARGV[1] ne "restorenoprompt");

    logmsg "\nStarting Restore...\n\n";

    logmsg "Erasing data ...\n\n";

    esDelete("/${PREFIX}sequence_v30,${OLDPREFIX}sequence_v3,${OLDPREFIX}sequence_v2,${OLDPREFIX}sequence_v1,${OLDPREFIX}sequence,${PREFIX}sequence?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}files_v30,${OLDPREFIX}files_v6,${OLDPREFIX}files_v5,${OLDPREFIX}files_v4,${OLDPREFIX}files_v3,${OLDPREFIX}files,${PREFIX}files?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}stats_v30,${OLDPREFIX}stats_v4,${OLDPREFIX}stats_v3,${OLDPREFIX}stats_v2,${OLDPREFIX}stats_v1,${OLDPREFIX}stats,${PREFIX}stats?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}dstats_v30,${OLDPREFIX}dstats_v4,${OLDPREFIX}dstats_v3,${OLDPREFIX}dstats_v2,${OLDPREFIX}dstats_v1,${OLDPREFIX}dstats,${PREFIX}dstats?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}fields_v30,${OLDPREFIX}fields_v3,${OLDPREFIX}fields_v2,${OLDPREFIX}fields_v1,${OLDPREFIX}fields,${PREFIX}fields?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}hunts_v30,${OLDPREFIX}hunts_v2,${OLDPREFIX}hunts_v1,${OLDPREFIX}hunts,${PREFIX}hunts?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}lookups_v30,${OLDPREFIX}lookups_v1,${OLDPREFIX}lookups,${PREFIX}lookups?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}notifiers_v40,${PREFIX}notifiers?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}shareables_v60,${PREFIX}shareables?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}parliament_v50,${PREFIX}parliament?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}views_v40,${PREFIX}views?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}configs_v50,${PREFIX}configs?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}users_v30,${OLDPREFIX}users_v7,${OLDPREFIX}users_v6,${OLDPREFIX}users_v5,${OLDPREFIX}users,${PREFIX}users?ignore_unavailable=true", 1);
    esDelete("/${PREFIX}queries_v30,${OLDPREFIX}queries_v3,${OLDPREFIX}queries_v2,${OLDPREFIX}queries_v1,${OLDPREFIX}queries,${PREFIX}queries?ignore_unavailable=true", 1);

    # Only replace the newer indices the backup has, an empty index has settings but no docs file
    foreach my $index ("featherprint", "featherprint_history", "parliament_issues") {
        esDelete("/${PREFIX}${index}_v70,${PREFIX}${index}?ignore_unavailable=true", 1) if (-e "$ARGV[2].${PREFIX}${index}.settings.json");
    }
    foreach my $index ("cont3xt_links", "cont3xt_views", "cont3xt_overviews", "cont3xt_history") {
        esDelete("/${index}?ignore_unavailable=true", 1) if (-e "$ARGV[2].${index}.settings.json");
    }

    esDelete("/_template/${PREFIX}sessions3_ecs_template", 1);
    esDelete("/_template/${PREFIX}sessions3_template", 1);
    esDelete("/_template/${PREFIX}history_v1_template", 1);

    logmsg "Importing settings...\n\n";
    foreach my $index (@indices) { # import settings
        next unless (-e "$ARGV[2].${index}.settings.json");
        open(my $fh, "<", "$ARGV[2].${index}.settings.json");
        my $data = do { local $/; <$fh> };
        $data = from_json($data);
        my @index = keys %{$data};
        delete $data->{$index[0]}->{settings}->{index}->{creation_date};
        delete $data->{$index[0]}->{settings}->{index}->{provided_name};
        delete $data->{$index[0]}->{settings}->{index}->{uuid};
        delete $data->{$index[0]}->{settings}->{index}->{version};
        my $settings = to_json($data->{$index[0]});
        esPut("/$index[0]?master_timeout=${ESTIMEOUT}s", $settings);
        close($fh);
    }

    logmsg "Importing aliases...\n\n";
    if (-e "$ARGV[2].${PREFIX}aliases.json") { # import alias
            open(my $fh, "<", "$ARGV[2].${PREFIX}aliases.json");
            my $data = do { local $/; <$fh> };
            $data = from_json($data);
            foreach my $alias (@{$data}) {
                esAlias("add", $alias->{index}, $alias->{alias}, 1);
            }
    }

    logmsg "Importing mappings...\n\n";
    foreach my $index (@indices) { # import mappings
        next unless (-e "$ARGV[2].${index}.mappings.json");
        open(my $fh, "<", "$ARGV[2].${index}.mappings.json");
        my $data = do { local $/; <$fh> };
        $data = from_json($data);
        my @index = keys %{$data};
        my $mappings = $data->{$index[0]}->{mappings};
        my @type = keys %{$mappings};
        esPut("/$index[0]/_mapping?master_timeout=${ESTIMEOUT}s&pretty", to_json($mappings));
        close($fh);
    }

    logmsg "Importing documents...\n\n";
    my $restoreErrors = 0;
    foreach my $index (@indices) { # import documents
        next unless (-e "$ARGV[2].${index}.json");
        open(my $fh, "<", "$ARGV[2].${index}.json");
        my $data = do { local $/; <$fh> };
        $restoreErrors += esBulk($data, "restore of $index");
        close($fh);
    }

    logmsg "Importing templates for Sessions and History...\n\n";
    my @templates = ("sessions2", "sessions3_ecs", "sessions3", "history_v1", "detections_v1");
    foreach my $template (@templates) { # import templates
        next unless (-e "$ARGV[2].${PREFIX}${template}.template.json");
        open(my $fh, "<", "$ARGV[2].${PREFIX}${template}.template.json");
        my $data = do { local $/; <$fh> };
        $data = from_json($data);
        my @template_name = keys %{$data};
        esPut("/_template/$template_name[0]?master_timeout=${ESTIMEOUT}s", to_json($data->{$template_name[0]}));
        close($fh);
    }

    foreach my $template (@templates) { # update mappings
        next unless (-e "$ARGV[2].${PREFIX}${template}.template.json");
        open(my $fh, "<", "$ARGV[2].${PREFIX}${template}.template.json");
        my $data = do { local $/; <$fh> };
        $data = from_json($data);
        my @template_name = keys %{$data};
        my $mapping = $data->{$template_name[0]}->{mappings};
        if ($template eq "sessions2" && $UPGRADEALLSESSIONS) {
            my $indices = esGet("/${OLDPREFIX}sessions2-*/_alias", 1);
            logmsg "Updating sessions2 mapping for ", scalar(keys %{$indices}), " indices\n" if (scalar(keys %{$indices}) != 0);
            foreach my $i (keys %{$indices}) {
                progress("$i ");
                esPutIndexMapping($i, to_json($mapping));
            }
            logmsg "\n";
        } elsif ($template eq "sessions3" && $UPGRADEALLSESSIONS) {
            my $indices = esGet("/${PREFIX}sessions3-*/_alias", 1);
            logmsg "Updating sessions3 mapping for ", scalar(keys %{$indices}), " indices\n" if (scalar(keys %{$indices}) != 0);
            foreach my $i (keys %{$indices}) {
                progress("$i ");
                esPutIndexMapping($i, to_json($mapping));
            }
            logmsg "\n";
        } elsif ($template eq "history_v1") {
            my $indices = esGet("/${PREFIX}history_v1-*/_alias", 1);
            logmsg "Updating history mapping for ", scalar(keys %{$indices}), " indices\n" if (scalar(keys %{$indices}) != 0);
            foreach my $i (keys %{$indices}) {
                progress("$i ");
                esPutIndexMapping($i, to_json($mapping));
            }
            logmsg "\n";
        }
        close($fh);
    }

    if ($restoreErrors) {
        logmsg "Restore FAILED, $restoreErrors document(s) were not restored, see the errors above.\n";
        exit 1;
    }
    logmsg "Finished Restore.\n";
} else {

# Remaining is upgrade or upgradenoprompt

# For really old versions don't support upgradenoprompt
    if ($main::versionNumber < 77) {
        logmsg "Can not upgrade directly, please upgrade to Moloch 4.3.2+ first. (Db version $main::versionNumber)\n\n";
        exit 1;
    }

    if ($IFNEEDED && $main::versionNumber == $VERSION) {
        exit 0;
    }

    checkPreviousSettings();

    if ($health->{status} eq "red") {
        logmsg "Not auto upgrading when OpenSearch/Elasticsearch status is red.\n\n";
        waitFor("RED", "do you really want to upgrade?");
    } elsif ($ARGV[1] ne "upgradenoprompt") {
        logmsg "Trying to upgrade from version $main::versionNumber to version $VERSION.\n\n";
        waitFor("UPGRADE", "do you want to upgrade?");
    }

    logmsg "Starting Upgrade\n";

    # Common things forever
    if ($main::versionNumber <= $VERSION) {
        checkForOld7Indices();
        sessions3Update();
        historyUpdate();
        detectionsUpdate();
    }

    if ($main::versionNumber < 79) {
        esDelete("/${PREFIX}users/_doc/_moloch_shared", 1);
        queriesUpdate();
        notifiersUpdate();
        notifiersAddMissingProps();
        parliamentCreate();
        viewsUpdate();
        configsCreate();
        fields82Fix();
        shareablesCreate();
        featherprintCreateAll();
        usersUpdate();
        filesUpdate();
    } elsif ($main::versionNumber <= 81) {
        configsCreate();
        fields82Fix();
        shareablesCreate();
        featherprintCreateAll();
        usersUpdate();
        filesUpdate();
    } elsif ($main::versionNumber <= 83) {
        fields82Fix();
        shareablesCreate();
        featherprintCreateAll();
        usersUpdate();
        filesUpdate();
    } elsif ($main::versionNumber <= 85) {
        shareablesUpdate();
        featherprintCreateAll();
        usersUpdate();
        filesUpdate();
    } elsif ($main::versionNumber <= 88) {
        featherprintCreateAll();
        usersUpdate();
        filesUpdate();
    } elsif ($main::versionNumber <= 89) {
        usersUpdate();
    } elsif ($main::versionNumber > $VERSION) {
        logmsg "db.pl is hosed\n";
    }

    # <= so a db already at 91 from a dev build gets updateTime
    if ($main::versionNumber <= 91) {
        lookupsUpdate();
        usersUpdate();
    }

    if ($main::versionNumber < 92) {
        huntsUpdate();
        queriesUpdate();
    }

    # Featherprint raises detections, its alerts index goes
    if ($main::versionNumber < 93) {
        esDelete("/${PREFIX}featherprint_alerts_v70?ignore_unavailable=true", 1);
    }

    # Sharables import once, on later upgrades users may have changed or deleted the copies
    if ($main::versionNumber < 89) {
        # never a dryrun: upgrade takes --dryrun but honors it nowhere else
        my ($copied, $skipped) = eval { shareablesImport("all", 0, 1) };
        if ($@) {
            logmsg "WARNING - could not import layouts into shareables: $@";
            logmsg "WARNING - run 'db.pl <host:port> shareables-import all' once the cause is fixed.\n";
        } elsif ($copied) {
            logmsg "Imported $copied layout(s) into shareables, $skipped already existed\n";
        }
    }
}

if ($DOHOTWARM) {
    esPut("/${PREFIX}stats_v30,${PREFIX}dstats_v30,${PREFIX}fields_v30,${PREFIX}files_v30,${PREFIX}sequence_v30,${PREFIX}users_v30,${PREFIX}queries_v30,${PREFIX}hunts_v30,${PREFIX}history*,${PREFIX}lookups_v30,${PREFIX}notifiers_v40,${PREFIX}parliament_v50,${PREFIX}parliament_issues_v70,${PREFIX}shareables_v60,${PREFIX}views_v40,${PREFIX}configs_v50,${PREFIX}featherprint_v70,${PREFIX}featherprint_history_v70/_settings?master_timeout=${ESTIMEOUT}s&allow_no_indices=true&ignore_unavailable=true", "{\"index.routing.allocation.require.molochtype\": \"warm\"}");
} else {
    esPut("/${PREFIX}stats_v30,${PREFIX}dstats_v30,${PREFIX}fields_v30,${PREFIX}files_v30,${PREFIX}sequence_v30,${PREFIX}users_v30,${PREFIX}queries_v30,${PREFIX}hunts_v30,${PREFIX}history*,${PREFIX}lookups_v30,${PREFIX}notifiers_v40,${PREFIX}parliament_v50,${PREFIX}parliament_issues_v70,${PREFIX}shareables_v60,${PREFIX}views_v40,${PREFIX}configs_v50,${PREFIX}featherprint_v70,${PREFIX}featherprint_history_v70/_settings?master_timeout=${ESTIMEOUT}s&allow_no_indices=true&ignore_unavailable=true", "{\"index.routing.allocation.require.molochtype\": null}");
}

logmsg "Finished\n";

esGet("/_refresh", 1);
esGet("/_flush", 1);
esGet("/_refresh", 1);
esGet("/_flush", 1);
