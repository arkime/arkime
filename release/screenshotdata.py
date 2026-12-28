#!/usr/bin/env python3
# Copyright Andy Wick
# SPDX-License-Identifier: Apache-2.0
"""Seed an Arkime cluster with the data the arkime.com screenshots need.

The screenshots on arkime.com (/release-v7, /detections, /featherprint) are
taken against a real viewer. Most of what they show comes from the regression
test dataset, but a few pages need records that no test pcap produces, and the
ones that do exist get overwritten by the next test run. This script puts that
data back so a screenshot can be retaken at any time.

It is meant to run against its OWN prefix so it never touches the test data:

    db/db.pl --prefix shots http://127.0.0.1:9200 init
    release/screenshotdata.py --prefix shots load
    cd viewer && node viewer.js --regressionTests -c ../tests/config.test.ini \\
        -n test -o viewPort=7031 -o prefix=shots -o usersPrefix=tests \\
        -o cronQueries=false -o packetPortalListen=false

Then open http://localhost:7031/detections?arkimeRegressionUser=anonymous

usersPrefix=tests reuses the test users so `anonymous` already exists and has
arkimeAdmin. Everything this script writes is removable:

    release/screenshotdata.py --prefix shots clean

Every document it creates has an id ending in the MARKER below, so clean only
ever removes its own records.

Datasets
  detections  Detection records: a mix of severities, rulesets and sources
              (capture rules, a plugin, a Sigma rule, a hunt, Featherprint) so
              the Detections page shows what it is for rather than 50 rows of
              one rule. Needs only an OpenSearch/Elasticsearch url.
  layouts     The custom session column layouts the "shareable layouts" shot on
              /release-v7 shows. These go through the viewer api, so --viewer
              has to point at a running viewer.
"""

import argparse
import base64
import hashlib
import json
import sys
import urllib.error
import urllib.parse
import urllib.request
from datetime import datetime, timedelta, timezone

# Every id this script writes ends with this, so clean can find its own records
# and leave anything else in the prefix alone.
MARKER = 'screenshotdata'

# arkime.severity -> event.severity, the same mapping the detection writer uses
SEVERITY_NUM = {'high': 1, 'medium': 2, 'low': 3, 'info': 4}

# ----------------------------------------------------------------------------
# The detections to create.
#
# These mirror rules Arkime actually ships, so the screenshot shows real rule
# ids, messages and metadata rather than invented ones:
#   capture/detections/samples/iis2bleed.py
#   capture/detections/samples/tcp-ip-options.c
#   capture/detections/samples/krb5-weak-ticket.rules.yml
# `ago` is minutes before --now, so the set always looks freshly raised.
# ----------------------------------------------------------------------------
DETECTIONS = [
    {
        'ago': 12, 'severity': 'high', 'scope': 'session',
        'id': 'sigma.03622237-b6f2-46f6-b428-c7ec94d8e403',
        'name': 'Log4Shell JNDI lookup in an HTTP request',
        'ruleset': 'sigma', 'category': 'attempted-admin',
        'message': 'An HTTP request with a Log4j JNDI lookup in its url, user agent or referer, which exploits CVE-2021-44228 on a vulnerable server',
        'definition': 'protocols == http && (http.uri == "*${jndi:*" || http.user-agent == "*${jndi:*" || http.referer == "*${jndi:*")',
        'reference': 'https://nvd.nist.gov/vuln/detail/CVE-2021-44228',
        'cve': ['CVE-2021-44228'], 'mitre': ['T1190'],
        'src': ('198.51.100.7', 41002), 'dst': ('203.0.113.80', 80),
    },
    {
        'ago': 24, 'severity': 'medium', 'scope': 'src',
        'id': 'arkime.krb5-weak-ticket', 'name': 'Weak Kerberos ticket encryption',
        'ruleset': 'arkime', 'category': 'policy-violation',
        'message': 'A Kerberos ticket was issued with RC4, DES or 3DES encryption',
        'definition': 'krb5.ticketEtype == [rc4-hmac, rc4-hmac-exp, des-cbc-crc, des-cbc-md4, des-cbc-md5, des3-cbc-md5, des3-cbc-sha1, des3-cbc-sha1-kd]',
        'reference': 'https://www.rfc-editor.org/rfc/rfc8429',
        'mitre': ['T1558.003', 'T1558.004'],
        'src': ('10.9.180.1', None), 'dst': None,
    },
    {
        'ago': 38, 'severity': 'low', 'scope': 'session',
        'id': 'iis2bleed.shortname', 'name': 'IIS 8.3 short name request',
        'ruleset': 'iis2bleed', 'category': 'attempted-recon',
        'message': 'Request for the 8.3 short name abcd~1, answered 404',
        'definition': 'protocols == http && http.uri == "*~1*"',
        'reference': 'https://iis2bleed.com/',
        'cve': ['CVE-2026-145705'], 'mitre': ['T1190'],
        'src': ('198.51.100.9', 50109), 'dst': ('10.9.90.8', 80),
    },
    {
        'ago': 51, 'severity': 'high', 'scope': 'pair',
        'id': 'iis2bleed.probe-then-206', 'name': 'IIS2Bleed 206 after a short name probe',
        'ruleset': 'iis2bleed', 'category': 'successful-recon-limited',
        'message': 'A 206 with leaked memory followed a short name probe from the same client',
        'definition': 'protocols == http && http.statuscode == 206',
        'reference': 'https://iis2bleed.com/',
        'cve': ['CVE-2026-145705'], 'mitre': ['T1190'],
        'src': ('198.51.100.9', 50142), 'dst': ('10.9.90.8', 80),
    },
    {
        'ago': 66, 'severity': 'medium', 'scope': 'session',
        'id': 'iis2bleed.open-ranges', 'name': 'HTTP Range with several open ended ranges',
        'ruleset': 'iis2bleed', 'category': 'attempted-recon',
        'message': 'Range with 2 open ended ranges over HTTP/2',
        'definition': 'protocols == http && http.request-range == "*-,*-*"',
        'reference': 'https://iis2bleed.com/',
        'cve': ['CVE-2026-145705'], 'mitre': ['T1190'],
        'src': ('10.9.90.4', 50106), 'dst': ('10.9.90.6', 80),
    },
    {
        'ago': 79, 'severity': 'medium', 'scope': 'pair', 'count': 2,
        'id': 'arkime.tcp-ip-options-syn', 'name': 'TCP SYN with IPv4 options',
        'ruleset': 'tcp-ip-options', 'category': 'attempted-admin',
        'message': 'A SYN with 40 bytes of IPv4 options',
        'definition': 'tcp.flags == SYN && ip.optionsLength > 0',
        'cve': ['CVE-2026-98432'], 'mitre': ['T1190'],
        'src': ('10.45.0.1', None), 'dst': ('10.45.0.5', None),
    },
    {
        'ago': 86, 'severity': 'medium', 'scope': 'pair',
        'id': 'arkime.tcp-ip-options-echo', 'name': 'TCP SYN-ACK with IPv4 options',
        'ruleset': 'tcp-ip-options', 'category': 'attempted-admin',
        'message': 'A server echoed the 40 bytes of IPv4 options of the SYN in its SYN-ACK',
        'definition': 'tcp.flags == SYN-ACK && ip.optionsLength > 0',
        'cve': ['CVE-2026-98432'], 'mitre': ['T1190'],
        'src': ('10.45.0.1', None), 'dst': ('10.45.0.4', None),
    },
    {
        'ago': 94, 'severity': 'high', 'scope': 'session',
        'id': 'arkime.tcp-ip-options-leak', 'name': 'TCP SYN-ACK leaking memory in IPv4 options',
        'ruleset': 'tcp-ip-options', 'category': 'attempted-admin',
        'message': 'A server sent 40 bytes of IPv4 options in a SYN-ACK to a SYN without any',
        'definition': 'tcp.flags == SYN-ACK && ip.optionsLength > 0',
        'cve': ['CVE-2026-98432'], 'mitre': ['T1190'],
        'src': ('10.45.0.1', None), 'dst': ('10.45.0.3', None),
    },
    {
        # a hunt that was told to raise detections, so the From: Hunts filter
        # has something to find
        'ago': 108, 'severity': 'medium', 'scope': 'session',
        'id': 'hunt.W8sOhYsBp12lf_dBaQrT', 'name': 'Base64 PowerShell in a web upload',
        'ruleset': 'hunt', 'category': 'attempted-admin',
        'message': 'A hunt matched "powershell -enc" in the session payload',
        'definition': 'hunt: powershell -enc',
        'src': ('10.9.90.4', 50231), 'dst': ('203.0.113.42', 443),
    },
    {
        'ago': 121, 'severity': 'medium', 'scope': 'session',
        'id': 'featherprint.changeMac', 'name': 'Featherprint: IP moved to another MAC',
        'ruleset': 'featherprint', 'category': 'featherprint',
        'message': '10.177.0.18 moved from MAC aa:bb:cc:00:00:08 to 77:77:77:00:00:18 (via arp)',
        'definition': 'alertOnChangeMac in [featherprint-subnet]',
        'src': ('10.177.0.18', None), 'dst': ('10.177.0.1', None),
    },
    {
        'ago': 133, 'severity': 'low', 'scope': 'session',
        'id': 'featherprint.changeName', 'name': 'Featherprint: name changed',
        'ruleset': 'featherprint', 'category': 'featherprint',
        'message': '10.177.0.11 changed its dhcp name from bobs-new-laptop to bobs-third-laptop',
        'definition': 'alertOnChangeName in [featherprint-subnet]',
        'src': ('0.0.0.0', None), 'dst': ('255.255.255.255', None),
    },
    {
        'ago': 147, 'severity': 'info', 'scope': 'session',
        'id': 'featherprint.newIp', 'name': 'Featherprint: new IP',
        'ruleset': 'featherprint', 'category': 'featherprint',
        'message': '10.177.1.55 seen for the first time, nas',
        'definition': 'alertOnNewIp in [featherprint-subnet]',
        'src': ('10.177.1.55', 5118), 'dst': ('224.0.0.251', 5353),
    },
    # The same rules firing again on other sessions, so the page looks like a
    # real one rather than one of everything.
    {
        'ago': 160, 'severity': 'low', 'scope': 'session',
        'id': 'iis2bleed.shortname', 'name': 'IIS 8.3 short name request',
        'ruleset': 'iis2bleed', 'category': 'attempted-recon',
        'message': 'Request for the 8.3 short name ABCDEF~1, answered 404',
        'definition': 'protocols == http && http.uri == "*~1*"',
        'reference': 'https://iis2bleed.com/',
        'cve': ['CVE-2026-145705'], 'mitre': ['T1190'],
        'src': ('10.9.90.4', 50106), 'dst': ('10.9.90.6', 80),
    },
    {
        'ago': 174, 'severity': 'medium', 'scope': 'pair',
        'id': 'arkime.tcp-ip-options-echo', 'name': 'TCP SYN-ACK with IPv4 options',
        'ruleset': 'tcp-ip-options', 'category': 'attempted-admin',
        'message': 'A server echoed the 40 bytes of IPv4 options of the SYN in its SYN-ACK',
        'definition': 'tcp.flags == SYN-ACK && ip.optionsLength > 0',
        'cve': ['CVE-2026-98432'], 'mitre': ['T1190'],
        'src': ('10.45.0.1', None), 'dst': ('10.45.0.6', None),
    },
    {
        'ago': 188, 'severity': 'medium', 'scope': 'session',
        'id': 'query.yF8OhYsBp12lf_dBWQmR', 'name': 'Periodic query: outbound DNS to a new resolver',
        'ruleset': 'query', 'category': 'policy-violation',
        'message': 'A periodic query matched 3 sessions',
        'definition': 'query: protocols == dns && ip.dst != [10.0.0.0/8]',
        'src': ('10.9.90.12', 53124), 'dst': ('203.0.113.53', 53),
    },
    {
        'ago': 203, 'severity': 'high', 'scope': 'session', 'count': 3,
        'id': 'sigma.03622237-b6f2-46f6-b428-c7ec94d8e403',
        'name': 'Log4Shell JNDI lookup in an HTTP request',
        'ruleset': 'sigma', 'category': 'attempted-admin',
        'message': 'An HTTP request with a Log4j JNDI lookup in its url, user agent or referer, which exploits CVE-2021-44228 on a vulnerable server',
        'definition': 'protocols == http && (http.uri == "*${jndi:*" || http.user-agent == "*${jndi:*" || http.referer == "*${jndi:*")',
        'reference': 'https://nvd.nist.gov/vuln/detail/CVE-2021-44228',
        'cve': ['CVE-2021-44228'], 'mitre': ['T1190'],
        'src': ('198.51.100.7', 41001), 'dst': ('203.0.113.80', 80),
    },
    {
        'ago': 221, 'severity': 'info', 'scope': 'session',
        'id': 'featherprint.newService', 'name': 'Featherprint: new service',
        'ruleset': 'featherprint', 'category': 'featherprint',
        'message': '10.177.1.50 offers _touch-able._tcp',
        'definition': 'alertOnNewService in [featherprint-subnet]',
        'src': ('10.177.1.50', 5499), 'dst': ('224.0.0.251', 5353),
    },
    {
        'ago': 240, 'severity': 'medium', 'scope': 'pair', 'count': 2,
        'id': 'arkime.tcp-ip-options-syn', 'name': 'TCP SYN with IPv4 options',
        'ruleset': 'tcp-ip-options', 'category': 'attempted-admin',
        'message': 'A SYN with 40 bytes of IPv4 options',
        'definition': 'tcp.flags == SYN && ip.optionsLength > 0',
        'cve': ['CVE-2026-98432'], 'mitre': ['T1190'],
        'src': ('10.45.0.1', None), 'dst': ('10.45.0.4', None),
    },
    {
        'ago': 262, 'severity': 'medium', 'scope': 'src',
        'id': 'arkime.krb5-weak-ticket', 'name': 'Weak Kerberos ticket encryption',
        'ruleset': 'arkime', 'category': 'policy-violation',
        'message': 'A Kerberos ticket was issued with RC4, DES or 3DES encryption',
        'definition': 'krb5.ticketEtype == [rc4-hmac, rc4-hmac-exp, des-cbc-crc, des-cbc-md4, des-cbc-md5, des3-cbc-md5, des3-cbc-sha1, des3-cbc-sha1-kd]',
        'reference': 'https://www.rfc-editor.org/rfc/rfc8429',
        'mitre': ['T1558.003', 'T1558.004'],
        'src': ('10.9.180.4', None), 'dst': None,
    },
    {
        'ago': 288, 'severity': 'low', 'scope': 'session',
        'id': 'featherprint.changeIp', 'name': 'Featherprint: MAC moved to another IP',
        'ruleset': 'featherprint', 'category': 'featherprint',
        'message': 'MAC aa:bb:cc:00:00:01 moved from 10.177.0.99 to 10.177.0.11',
        'definition': 'alertOnChangeIp in [featherprint-subnet]',
        'src': ('0.0.0.0', None), 'dst': ('255.255.255.255', None),
    },
]

# The custom session column layouts /release-v7's shareable layouts shot shows.
LAYOUTS = [
    {'name': 'Big talkers',
     'columns': ['firstPacket', 'lastPacket', 'network.bytes', 'network.packets', 'node'],
     'order': [['network.bytes', 'desc']]},
    {'name': 'SOC triage',
     'columns': ['firstPacket', 'destination.port', 'protocol', 'tags'],
     'order': [['firstPacket', 'desc']]},
    {'name': 'Web traffic',
     'columns': ['firstPacket', 'source.port', 'destination.port', 'network.packets'],
     'order': [['firstPacket', 'desc']]},
]


# ----------------------------------------------------------------------------
def request(method, url, body=None, headers=None):
    """One http call, returning the decoded json body."""
    data = json.dumps(body).encode() if body is not None else None
    hdrs = {'Content-Type': 'application/json'}
    hdrs.update(headers or {})
    req = urllib.request.Request(url, data=data, headers=hdrs, method=method)
    try:
        with urllib.request.urlopen(req, timeout=30) as res:
            raw = res.read().decode()
    except urllib.error.HTTPError as err:
        raw = err.read().decode()
        raise SystemExit(f'{method} {url} failed {err.code}: {raw[:400]}')
    except urllib.error.URLError as err:
        raise SystemExit(f'{method} {url} failed: {err.reason}')
    return json.loads(raw) if raw else {}


def community_id(src, dst, proto=6):
    """The Community ID v1 flow hash, the same one the session detail shows.

    Only for a record with both ports, which is what a session scoped rule has.
    """
    if not src or not dst or src[1] is None or dst[1] is None:
        return None
    one, two = (src, dst) if (src[0], src[1]) <= (dst[0], dst[1]) else (dst, src)
    packed = b'\x00\x00'
    for ip, _ in (one, two):
        packed += bytes(int(part) for part in ip.split('.'))
    packed += bytes([proto, 0])
    for _, port in (one, two):
        packed += port.to_bytes(2, 'big')
    return '1:' + base64.b64encode(hashlib.sha1(packed).digest()).decode()


def week_index(prefix, when):
    """The weekly detections index a record of this date belongs in.

    The same naming db.pl and db.cluster.js use: the 2 digit year, w, and the
    day of the year divided by 7. A detection's id starts with that, which is
    how capture and the viewer find the index without searching.
    """
    return f'{prefix}detections_v1-{when.year % 100:02d}w{(when.timetuple().tm_yday - 1) // 7:02d}'


def doc_id(when, n):
    """A stable id: the week (which picks the index), then our marker."""
    return f'{when.year % 100:02d}w{(when.timetuple().tm_yday - 1) // 7:02d}-{MARKER}{n:03d}'


def build_detection(spec, when, node):
    """One detection record, shaped the way the detection writer writes them."""
    seen_ms = int(when.timestamp() * 1000)
    rule = {
        'id': spec['id'], 'name': spec['name'], 'ruleset': spec['ruleset'],
        'definition': spec['definition'],
        'uuid': str(abs(hash(spec['id'])) % 4294967296), 'version': '1'
    }
    if spec.get('category'):
        rule['category'] = spec['category']
    if spec.get('reference'):
        rule['reference'] = spec['reference']

    doc = {
        '@timestamp': when.strftime('%Y-%m-%dT%H:%M:%S.000Z'),
        'event': {
            'kind': 'alert', 'category': ['intrusion_detection'], 'type': ['info'],
            'module': 'arkime', 'dataset': 'arkime.detection',
            'severity': SEVERITY_NUM[spec['severity']],
            'created': when.strftime('%Y-%m-%dT%H:%M:%S.000Z')
        },
        'rule': rule,
        'message': spec['message'],
        'observer': {'name': node, 'product': 'Arkime', 'type': 'sensor'},
        'arkime': {
            'scope': spec['scope'], 'severity': spec['severity'], 'node': node
        },
        'seen': {
            'first': seen_ms, 'last': seen_ms,
            'count': spec.get('count', 1), 'updated': seen_ms
        },
        'triage': {'status': 'new'}
    }

    cid = community_id(spec.get('src'), spec.get('dst'))
    if cid:
        doc['network'] = {'transport': 'tcp', 'community_id': cid}

    if spec.get('cve'):
        doc['vulnerability'] = {'id': spec['cve']}
    if spec.get('mitre'):
        doc['threat'] = {'framework': 'MITRE ATT&CK', 'technique': {'id': spec['mitre']}}

    for key, value in (('source', spec.get('src')), ('destination', spec.get('dst'))):
        if not value:
            continue
        doc[key] = {'ip': value[0]}
        if value[1] is not None:
            doc[key]['port'] = value[1]

    return doc


# ----------------------------------------------------------------------------
def load_detections(args, now):
    created = []
    for n, spec in enumerate(DETECTIONS):
        when = now - timedelta(minutes=spec['ago'])
        index = week_index(args.prefix, when)
        did = doc_id(when, n)
        doc = build_detection(spec, when, args.node)
        doc['event']['id'] = did
        doc['arkime']['key'] = did
        request('PUT', f'{args.es}/{index}/_doc/{did}?refresh=true', doc)
        created.append(f'{index}/{did}  {spec["severity"]:<6} {spec["id"]}')
    return created


def clean_detections(args):
    """Remove only the records this script wrote, by the marker in their id."""
    # match on arkime.key (a keyword copy of the id); _id itself takes no wildcard
    body = {'query': {'wildcard': {'arkime.key': {'value': f'*{MARKER}*'}}}}
    res = request('POST', f'{args.es}/{args.prefix}detections_v1-*/_delete_by_query?refresh=true&conflicts=proceed', body)
    return res.get('deleted', 0)


# ----------------------------------------------------------------------------
def viewer_headers(args):
    """The cookie token the viewer wants on a write."""
    # GET /api/user/settings is one of the routes that hands back the cookie
    url = f'{args.viewer}/api/user/settings?arkimeRegressionUser={args.user}'
    req = urllib.request.Request(url)
    try:
        with urllib.request.urlopen(req, timeout=30) as res:
            cookie = res.headers.get('set-cookie') or ''
    except urllib.error.URLError as err:
        raise SystemExit(f'cannot reach the viewer at {args.viewer}: {err}')
    token = ''
    for part in cookie.split(';'):
        if part.strip().startswith('ARKIME-COOKIE='):
            token = urllib.parse.unquote(part.strip()[len('ARKIME-COOKIE='):])
    if not token:
        raise SystemExit('the viewer did not set an ARKIME-COOKIE, is it the right url?')
    return {'x-arkime-cookie': token}


def list_layouts(args):
    url = f'{args.viewer}/api/shareables?arkimeRegressionUser={args.user}&type=sessionsTableLayout&viewOnly=false&length=1000'
    return request('GET', url).get('data', [])


def load_layouts(args):
    headers = viewer_headers(args)
    have = {layout['name'] for layout in list_layouts(args)}
    created = []
    for layout in LAYOUTS:
        if layout['name'] in have:
            created.append(f'{layout["name"]}  (already there, left alone)')
            continue
        body = {'name': layout['name'], 'type': 'sessionsTableLayout',
                'data': {'columns': layout['columns'], 'order': layout['order']}}
        request('POST', f'{args.viewer}/api/shareable?arkimeRegressionUser={args.user}', body, headers)
        created.append(layout['name'])
    return created


def theme(args):
    """Read, or switch, the theme the screenshot user sees.

    /release-v7 ships a light and a dark version of some screenshots, so both
    have to be taken from the same page. Theme ids come from
    common/vueapp/themes/manifest.js with -theme on the end, eg
    v7-modern-light-theme, v7-modern-dark-theme, arkime-dark-theme.
    Put it back when you are done, it is a setting on a real user.
    """
    url = f'{args.viewer}/api/user/settings?arkimeRegressionUser={args.user}'
    settings = request('GET', url)
    if not args.theme:
        return f'{args.user} is on {settings.get("theme", "default-theme")}'
    was = settings.get('theme', 'default-theme')
    settings['theme'] = args.theme
    request('POST', url, settings, viewer_headers(args))
    return f'{args.user} moved from {was} to {args.theme}'


def clean_layouts(args):
    headers = viewer_headers(args)
    names = {layout['name'] for layout in LAYOUTS}
    removed = 0
    for layout in list_layouts(args):
        if layout['name'] in names:
            request('DELETE', f'{args.viewer}/api/shareable/{layout["id"]}?arkimeRegressionUser={args.user}',
                    {}, headers)
            removed += 1
    return removed


# ----------------------------------------------------------------------------
def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('command', choices=['load', 'clean', 'list', 'theme'],
                        help='load creates the data, clean removes what it created, list shows what is there, '
                             'theme reads or switches the screenshot user\'s theme')
    parser.add_argument('--es', default='http://127.0.0.1:9200',
                        help='OpenSearch/Elasticsearch url, default %(default)s')
    parser.add_argument('--prefix', default='shots',
                        help='index prefix to use, its own by default so the test data is never touched (default %(default)s)')
    parser.add_argument('--viewer', default='http://localhost:7031',
                        help='viewer url, only needed for the layouts dataset, default %(default)s')
    parser.add_argument('--user', default='anonymous',
                        help='the regressionTests user to act as, default %(default)s')
    parser.add_argument('--node', default='test', help='node name on the records, default %(default)s')
    parser.add_argument('--theme',
                        help='with the theme command, the theme setting to switch to, eg v7-modern-dark-theme; '
                             'omit to print the current one')
    parser.add_argument('--only', choices=['detections', 'layouts'],
                        help='just this dataset instead of all of them')
    args = parser.parse_args()

    args.es = args.es.rstrip('/')
    args.viewer = args.viewer.rstrip('/')
    # Arkime stores the prefix without its _, db.pl and the viewer add it
    if args.prefix and not args.prefix.endswith('_'):
        args.prefix += '_'

    want = {args.only} if args.only else {'detections', 'layouts'}
    now = datetime.now(timezone.utc)

    if args.command == 'theme':
        print(theme(args))
        return

    if args.command == 'load':
        if 'detections' in want:
            for line in load_detections(args, now):
                print(f'  detection  {line}')
            print(f'{len(DETECTIONS)} detections in {args.prefix}detections_v1-*')
        if 'layouts' in want:
            for name in load_layouts(args):
                print(f'  layout     {name}')
        return

    if args.command == 'clean':
        if 'detections' in want:
            print(f'removed {clean_detections(args)} detections from {args.prefix}detections_v1-*')
        if 'layouts' in want:
            print(f'removed {clean_layouts(args)} column layouts')
        return

    # list
    if 'detections' in want:
        body = {'size': 100, 'sort': [{'@timestamp': 'desc'}],
                'query': {'wildcard': {'arkime.key': {'value': f'*{MARKER}*'}}}}
        res = request('POST', f'{args.es}/{args.prefix}detections_v1-*/_search', body)
        hits = res.get('hits', {}).get('hits', [])
        print(f'{len(hits)} detections from this script in {args.prefix}detections_v1-*')
        for hit in hits:
            src = hit['_source']
            print(f'  {src["@timestamp"]}  {src["arkime"]["severity"]:<6} {src["rule"]["id"]}')
    if 'layouts' in want:
        names = {layout['name'] for layout in LAYOUTS}
        mine = [layout['name'] for layout in list_layouts(args) if layout['name'] in names]
        print(f'{len(mine)} column layouts from this script: {", ".join(mine) or "none"}')


if __name__ == '__main__':
    sys.exit(main())
