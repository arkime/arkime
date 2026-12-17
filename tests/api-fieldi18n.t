# The fields' names in each language, from the *.i18n.json files next to the
# parsers' and plugins' views (viewer/fieldI18n.js)
use Test::More tests => 21;
use ArkimeTest;
use JSON;
use Test::Differences;
use strict;

my $i18n;

# English is always there, from capture/parsers, capture/plugins and db/fields.i18n.json
$i18n = viewerGet("/api/fields/i18n?lang=en");
eq_or_diff([sort keys %{$i18n}], ["en"], "en only");
is($i18n->{en}->{fields}->{'smb.fn'}->{name}, "Filename", "parser file");
is($i18n->{en}->{groups}->{smb}, "SMB", "parser group");
is($i18n->{en}->{fields}->{'zeekintel.indicator'}->{name}, "Indicator", "plugin file");
is($i18n->{en}->{fields}->{'ip.src'}->{name}, "Src IP", "base file");
is($i18n->{en}->{groups}->{general}, "", "general has no group name");
is($i18n->{en}->{fields}->{src}->{name}, "Src IP / Country", "sessions table column the page defines");
is($i18n->{en}->{fields}->{'ip.dst:port'}->{name}, "Dst IP:Dst Port", "special field the page defines");
is($i18n->{en}->{fields}->{'test.number'}->{help}, "A test number", "tests/plugins file");

# A language with its own strings, from tests/plugins/test.i18n.json
$i18n = viewerGet("/api/fields/i18n?lang=de");
eq_or_diff([sort keys %{$i18n}], ["de", "en"], "de and en");
is($i18n->{de}->{fields}->{'smb.fn'}->{name}, "Dateiname", "de field");
is($i18n->{de}->{fields}->{src}->{name}, "Quell-IP / Land", "de sessions table column");
is($i18n->{de}->{fields}->{'cert.cnt'}->{help}, "Anzahl der Zertifikate", "de count field that has no base field");
is($i18n->{de}->{strings}->{'test.title'}, "Testdaten", "de view string");
ok(!exists $i18n->{de}->{fields}->{'test.string'}, "de leaves out what it doesn't translate");

# the shipped translations, and the pseudo-locale
$i18n = viewerGet("/api/fields/i18n?lang=x-pl");
is($i18n->{'x-pl'}->{fields}->{'smb.fn'}->{name}, "Ilenamefay", "x-pl field");
is($i18n->{'x-pl'}->{strings}->{'session.packets'}, "Acketspay", "x-pl view string");

# A regional language gets its base language too
$i18n = viewerGet("/api/fields/i18n?lang=de-AT");
eq_or_diff([sort keys %{$i18n}], ["de", "en"], "de-AT gets de and en");

# No such language, or a bad one
$i18n = viewerGet("/api/fields/i18n?lang=it");
eq_or_diff([sort keys %{$i18n}], ["en"], "it has none");
$i18n = viewerGet("/api/fields/i18n?lang=" . "%3Cscript%3E");
eq_or_diff([sort keys %{$i18n}], ["en"], "bad language");
# the request checks refuse it before the api
$i18n = viewerGet("/api/fields/i18n?lang=__proto__");
ok(!$i18n->{success} && !exists $i18n->{en}, "proto language refused");
