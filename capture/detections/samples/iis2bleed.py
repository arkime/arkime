# Copyright Andy Wick
# SPDX-License-Identifier: Apache-2.0
#
# iis2bleed: CVE-2026-145705, the http.sys range over-read on HTTP/2 and HTTP/3,
# written from the write-up at https://iis2bleed.com/. The same detection as
# capture/detections/samples/iis2bleed.c, load only one.
#
# Only HTTP/2 and HTTP/3 are vulnerable, so the attack itself is only seen in cleartext
# h2c or traffic decrypted before capture. HTTP/1 isn't vulnerable but shows the probing.
#
#   iis2bleed.shortname         low     an 8.3 short name request (WEB~1.CON), which puts the
#                                       file in the cache, once per session and name
#   iis2bleed.config-shortname  medium  the short name of a .CON file, once per client and server an hour
#   iis2bleed.open-ranges       medium  a request Range of two or more ranges, all open ended,
#                                       bytes=<size>-, <N>- in the write-up
#   iis2bleed.multipart-206     high    that request answered by a multipart 206 over HTTP/2
#   iis2bleed.probe-then-206    high    a 206 over HTTP/2 to a client that got a short name 404
#                                       from the same server in the last 10 minutes
#   iis2bleed.inverted-range    high    a reply Content-Range, or one of a multipart reply's parts,
#                                       whose end is below its start, the leak is bytes N-(N-2)/size
#
# Short name requests are only watched to servers in the $internal shortcut, set
# iis2bleedAllDirections=true for every server.
import re

import arkime
import arkime_session

DST = 1
HTTP2 = ("2", "3")

PROBE = dict(ruleset="iis2bleed", category="attempted-recon", cve="CVE-2026-145705", mitre="T1190",
             reference="https://iis2bleed.com/")
LEAK = dict(PROBE, category="successful-recon-limited")

SHORTNAME = arkime.detection("iis2bleed.shortname", name="IIS 8.3 short name request", severity="low", scope="session", **PROBE)
CONFIG = arkime.detection("iis2bleed.config-shortname", name="IIS 8.3 short name request for a .CON file",
                          severity="medium", scope="pair", suppress=3600, **PROBE)
OPEN_RANGES = arkime.detection("iis2bleed.open-ranges", name="HTTP Range with several open ended ranges",
                               severity="medium", scope="session", **PROBE)
MULTIPART = arkime.detection("iis2bleed.multipart-206", name="IIS2Bleed multipart 206 to open ended ranges",
                             severity="high", scope="session", **LEAK)
PROBE_THEN_206 = arkime.detection("iis2bleed.probe-then-206", name="IIS2Bleed 206 after a short name probe",
                                  severity="high", scope="pair", suppress=600, **LEAK)
INVERTED = arkime.detection("iis2bleed.inverted-range", name="IIS2Bleed Content-Range with its end below its start",
                            severity="high", scope="session", **LEAK)

# The clients and servers with a short name 404 in the last 10 minutes
PROBED = arkime.counter("iis2bleed.probed", 600)
ALL_DIRECTIONS = arkime.config("iis2bleedAllDirections", "false").lower() == "true"
INTERNAL = arkime.nets("$internal")

# A path segment that is an 8.3 short name: 1-6 characters, ~, 1-6 digits, an optional 1-3 character extension
SHORTNAME_RE = re.compile(r"(?:^|[/\\])([^/\\~.]{1,6}~[0-9]{1,6}(?:\.([^/\\.]{1,3}))?)(?=[/\\]|$)")
CONTENT_RANGE_RE = re.compile(r"\s*bytes\s+([0-9]+)\s*-\s*([0-9]+)", re.IGNORECASE)


def state(session, create=True):
    s = arkime_session.get_attr(session, "iis2bleed")
    if s is None and create:
        s = {"range": None, "multipart": False, "requests": {}}
        arkime_session.set_attr(session, "iis2bleed", s)
    return s


def digits(s):
    return s == "" or (s.isascii() and s.isdigit())


def open_ranges(value):
    """How many ranges a Range header has when all are open ended, 0 when not, -1 when it isn't bytes"""
    unit, _, specs = value.partition("=")
    if unit.strip().lower() != "bytes" or not specs:
        return -1
    n = ranges = 0
    # partition and strip, a regex backtracks on long runs of spaces
    for spec in specs.split(","):
        first, sep, last = spec.partition("-")
        first, last = first.strip(), last.strip()
        if not sep:
            if first:
                return -1
            continue
        if not digits(first) or not digits(last):
            return -1
        ranges += 1
        if first and not last:
            n += 1
    return n if n == ranges else 0


def pair_key(session):
    return "%s|%s" % (arkime_session.get(session, "ip.src"), arkime_session.get(session, "ip.dst"))


def shortname(session, req, status, version):
    """A short name request is raised once its answer is in, or when the session ends without one"""
    evidence = {"shortname": req["shortname"]}
    if status:
        evidence["status"] = status
    if version:
        evidence["version"] = version
    msg = "Request for the 8.3 short name %s" % req["shortname"]
    if status:
        msg += ", answered %d" % status
    arkime_session.detect(session, SHORTNAME, msg, evidence, req["shortname"])
    if req["config"]:
        arkime_session.detect(session, CONFIG, "Request for the 8.3 short name %s of a .CON file" % req["shortname"], evidence)


# Header events come before the request or response event they belong to
@arkime.on("http.request.header", name="range")
def range_header(session, name, value):
    state(session)["range"] = value


@arkime.on("http.response.header", name="content-type")
def content_type(session, name, value):
    s = state(session, False)
    if s is not None:
        s["multipart"] = value.lower().startswith("multipart/byteranges")


@arkime.on("http.request")
def request(session, method, target, uri_path, host_http, version, num):
    s = state(session, False)
    rng = s["range"] if s else None
    if s:
        s["range"] = None

    n = open_ranges(rng) if rng else 0
    if n >= 2:
        arkime_session.detect(session, OPEN_RANGES, "Range with %d open ended ranges over HTTP/%s" % (n, version),
                              {"range": rng, "path": uri_path[:512], "version": version}, rng)

    m = SHORTNAME_RE.search(uri_path) if "~" in uri_path else None
    if m and not ALL_DIRECTIONS and not arkime_session.in_nets(session, INTERNAL, DST):
        m = None
    if not m and n < 2:
        return

    s = state(session)
    if len(s["requests"]) < 16:
        s["requests"][num] = {"shortname": m[1] if m else None, "config": bool(m and (m[2] or "").lower() == "con"),
                              "range": rng if n >= 2 else None}


@arkime.on("http.response")
def response(session, statuscode, version, num):
    # A 206 checks the counter in any session, the probes may have come over another connection
    s = state(session, False)
    if s is None and (statuscode != 206 or version not in HTTP2):
        return
    multipart = bool(s and s["multipart"])
    if s:
        s["multipart"] = False
    if statuscode < 200:
        return

    req = s["requests"].pop(num, None) if s else None

    if req and req["shortname"]:
        shortname(session, req, statuscode, version)
        if statuscode == 404:
            arkime_session.count(session, PROBED, pair_key(session))

    if statuscode != 206 or version not in HTTP2:
        return

    evidence = {"version": version}
    if req and req["range"]:
        evidence["range"] = req["range"]

    if req and req["range"] and multipart:
        arkime_session.detect(session, MULTIPART, "Multipart 206 to the open ended ranges %s" % req["range"], evidence)

    if arkime_session.count(session, PROBED, pair_key(session), 0) > 0:
        arkime_session.detect(session, PROBE_THEN_206, "206 over HTTP/2 after a short name 404 from this server", evidence)


@arkime.on("http.response.header", name="content-range")
@arkime.on("http.response.part_header", name="content-range")
def content_range(session, name, value, part=None):
    m = CONTENT_RANGE_RE.match(value)
    if not m:
        return
    first, last = int(m[1]), int(m[2])
    if last >= first:
        return
    value = value.strip()[:200]
    evidence = {"content_range": value, "writeup_shape": last + 2 == first}
    if part is not None:
        evidence["part"] = part
    arkime_session.detect(session, INVERTED, "Reply Content-Range %s ends below its start" % value, evidence, value)


@arkime.on("session.close")
def close(session):
    s = state(session, False)
    if s:
        for req in s["requests"].values():
            if req["shortname"]:
                shortname(session, req, None, None)
        s["requests"].clear()
