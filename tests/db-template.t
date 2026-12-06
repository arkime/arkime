use Test::More tests => 8;
use Cwd;
use ArkimeTest;
use strict;

# The sessions3 mapping has grown past Elasticsearch's default limit of 1000
# fields. A template is validated against its own settings, so the template
# has to raise the limit itself or db.pl can't create it at all and nothing
# downstream works. Adding a new parser's field group is the thing most
# likely to break this, so check both the limit and the headroom.

my $templates = esGet("/_template/tests_sessions3_template");
my $template = $templates->{"tests_sessions3_template"};

ok($template, "sessions3 template exists");

my $limit = $template->{settings}->{index}->{mapping}->{total_fields}->{limit};

ok(defined $limit, "sessions3 template sets a total field limit");
cmp_ok($limit, '>=', 10000, "sessions3 total field limit is at least 10000");

# Elasticsearch counts object nodes as well as leaf fields
sub countFields {
    my ($props) = @_;
    my $n = 0;
    foreach my $key (keys %{$props}) {
        if (exists $props->{$key}->{properties}) {
            $n += 1 + countFields($props->{$key}->{properties});
        } else {
            $n += 1;
        }
    }
    return $n;
}

my $count = countFields($template->{mappings}->{properties});

cmp_ok($count, '>', 1000, "sessions3 mapping is past the Elasticsearch default, so the limit above matters");
cmp_ok($count, '<', $limit, "sessions3 mapping fits inside the configured limit");

# Groups added for the OT and MSSQL parsers must actually be in the template
my $props = $template->{mappings}->{properties};
my @missing = grep { !exists $props->{$_} } qw(bsap cotp hartip iec104 iscsi mms nfs profinet rpc tds s7comm modbus dnp3);
is_deeply(\@missing, [], "parser field groups are in the sessions3 template");

# Groups are not enough: a field added to a parser after its group was mapped
# would only work through dynamic mapping. Check the leaves too.
my %wanted = (
    bsap     => [qw(msgFunc appFunc func sequence nodeStatus respStatus variable)],
    cotp     => [qw(pdutype srcTsap dstTsap class)],
    hartip   => [qw(version messageType messageTypeName messageId messageIdName status statusName hostType errorCode)],
    iec104   => [qw(apdu func typeid typeName cot cotName asduAddr ioa)],
    iscsi    => [qw(opcode opcodeName lun initiatorName targetName targetAlias targetAddress authMethod chapUser loginStatus)],
    nfs      => [qw(version procedure procedureName filename)],
    rpc      => [qw(program)],
    mms      => [qw(pduType service invokeId domain item)],
    profinet => [qw(frame service option stationName vendorValue vendorId deviceId ip cmInterface cmService)],
    tds      => [qw(version encryption instance)],
);
my @missingFields;
foreach my $group (sort keys %wanted) {
    my $gprops = $props->{$group}->{properties};
    foreach my $field (@{$wanted{$group}}) {
        push @missingFields, "$group.$field" if (!exists $gprops->{$field});
        push @missingFields, "$group.${field}Cnt" if (!exists $gprops->{"${field}Cnt"});
    }
}
is_deeply(\@missingFields, [], "parser fields and their counts are in the sessions3 template");

# And an index created from the template must inherit the limit
my $settings = esGet("/tests_sessions3*/_settings");
my @bad;
foreach my $index (keys %{$settings}) {
    my $ilimit = $settings->{$index}->{settings}->{index}->{mapping}->{total_fields}->{limit};
    push @bad, $index if (!defined $ilimit || $ilimit < 10000);
}
is_deeply(\@bad, [], "sessions3 indices inherit the total field limit");
