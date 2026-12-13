# Detections design

Status: built in the dev7 working tree, uncommitted. Section 10 says what was built and where it
differs from the proposal below. It replaces the "detection result = a tag plus a few
per-package session fields" approach of the event-layer prototype (`capture/events.c`).

Contents

1. Zeek package inventory and the hooks it implies
2. What EveBox needs
3. The detection record
4. Where a detection goes (file, DB table, central file, session, SIEM/SOAR)
5. Deduplication
6. Viewer UI
7. What changes in the prototype
8. Open decisions
9. Suggested build order
10. What was built

---

## 1. Zeek package inventory

Source: the official registry (`github.com/zeek/packages`, `aggregate.meta`), 306 packages,
every one shallow-cloned on 2026-12-10 and scanned for `event` handlers, `hook`s, `NOTICE()`
calls and framework use. Test, doc and build directories were skipped. Event names were
resolved against the built-in event list from the Zeek source tree (909 events from `.bif`,
`.evt` and `scripts/`). Counts are static-analysis counts, not a judgement of quality.

### 1.1 What is in the registry

| Kind | Packages | Relevance to Arkime |
|---|---:|---|
| Detection (raises a `NOTICE`) | 107 | This document |
| New log or extra log fields | 53 | Arkime fields / parsers, not detections |
| Protocol or file analyzer (Spicy, binpac) | 40 | Would be Arkime parsers (ICS protocols, QUIC, WireGuard, STUN, ...) |
| Utility, config, library | 37 | Mostly not applicable |
| I/O plugin (packet source, log writer) | 31 | Arkime readers / writers already cover this |
| Other native plugin | 24 | Case by case |
| Fingerprints added to logs (JA3, JA4, HASSH, ...) | 9 | Already in Arkime |
| No Zeek code found | 5 | |

Of the 107 detection packages, 97 are script only (no compiled code); 4 bundle a Spicy
analyzer for one malware protocol and 6 need C++. Median size is about 130 lines of Zeek.
Together they define about 500 notice types across 379 `NOTICE()` call sites.

By subject: single-CVE detectors (about 35, mostly HTTP, TLS certificate or one odd packet),
scan / brute-force / volume detectors (about 20), malware C2 detectors (about 12, mostly a
payload signature), DNS anomaly and tunnelling (about 8), Windows lateral movement
(BZAR, Zerologon, PrintNightmare, EternalSafety, SMB file copy), data exposure (credit card,
SSN, clear-text passwords), intel / blocklist matching, and long or odd connections.

### 1.2 Protocol hooks the detection packages use

Number of detection packages that handle at least one event in the family:

| Family | Pkgs | Zeek events seen (most used first) | Arkime today | Gap |
|---|---:|---|---|---|
| HTTP | 31 | `http_header` 16, `http_request` 15, `http_message_done` 14, `http_reply` 10, `http_entity_data` 8, `http_all_headers` 4, `http_end_entity` 4 | Prototype events cover request, response, header, done | Body chunk events (`http.request.body`, `http.response.body`); HTTP/2 fires nothing |
| Session lifecycle | 30 | `connection_state_remove` 25, `connection_established` 6, `new_connection` 5, `connection_attempt` 3, `connection_rejected` 3, `connection_reset` 2 | Plugin callbacks (new, pre-save, save) exist, not as events | `session.new`, `session.established`, `session.close` with a Zeek-like state (attempt / rejected / reset / established) derived from the TCP flag counters |
| Payload signature | 22 ship `.sig` files, 8 handle `signature_match` | regex on the first bytes of a stream, plus port / proto / direction conditions | Classifiers match fixed bytes; rules and YARA exist | A `payload` hook: regex over the first N bytes per direction, C-side prefilter |
| Files | 13 | `file_sniff` 4, `file_over_new_connection` 4, `file_state_remove` 4, `file_new` 3, hashes, stream data | No file framework. HTTP bodies and SMTP attachments get magic + hashes, SMB gets file names | One `file.seen` event (source protocol, name, mime, size, hashes) and the body chunk events above |
| TLS / X.509 | 12 | `x509_certificate` 5, `ssl_established` 5, `ssl_extension_server_name` 2, hello / ticket / extension events | Parser has all of it | `tls.client_hello`, `tls.server_hello`, `tls.certificate`, `tls.established`. A few CVE checks need the raw DER certificate |
| DNS | 10 | `dns_request` 8, `dns_A_reply` 4, `dns_AAAA_reply` 3, `dns_message` 2, CNAME / TXT / MX replies | Parser has all of it | `dns.query`, `dns.answer` |
| ICMP | 9 | `icmp_echo_request` 5, `icmp_router_advertisement` 3, `icmp_echo_reply` 2 | Type and code only | `icmp.message` with payload; ICMPv6 RA options for the "Bad Neighbor" detectors |
| SMB / DCE-RPC / Kerberos | 8 | `smb1_*`, `smb2_*`, `dce_rpc_request` / `_response` / `_request_stub`, `krb_as_*`, `krb_tgs_*`, `krb_error` | SMB and krb5 parsers extract fields; DCE-RPC is classification only | Largest parser gap: DCE-RPC endpoint and operation, SMB command level events |
| UDP payload | 6 | `udp_contents` 3, `udp_request` 3, `udp_reply` 2, `raw_packet` 2 | UDP parsers see the payload | `udp.payload` (first packets, each direction) |
| Intel framework | 5 | `Intel::match` 4, `Intel::log_intel` 2 | WISE, shortcuts, tagger | Likely nothing: use WISE fields as event filters |
| Long tail | 1 to 3 each | SMTP 3, SSH 2, MIME 2, FTP, SIP, NTP, Modbus, QUIC, DHCP, Redis | Parsers exist for most | Add an event when a package needs it |

Coverage if the families are added in this order (103 packages use at least one built-in
protocol event; the other 4 are driven only by logs or their own analyzer):

| Hooks available | Packages fully covered |
|---|---:|
| HTTP only (the prototype today) | 12 |
| + session lifecycle | 30 |
| + DNS, TLS | 44 |
| + ICMP, payload signature, UDP payload | 71 |
| + files | 79 |
| + SMB / DCE-RPC / Kerberos | 86 |
| + intel | 91 |

"Covered" means every protocol event the package handles has an Arkime equivalent. It says
nothing about the state services below, which matter just as much.

### 1.3 Services the packages lean on besides events

| Need | Pkgs of 107 | What it is in Zeek | Arkime equivalent to provide |
|---|---:|---|---|
| Nothing: stateless, one session | 51 | | Works with events alone |
| State across sessions | 39 | Tables with `&create_expire` / `&read_expire`, SumStats | A shared expiring counter / set keyed by IP or string. Arkime sessions from one source land on different packet threads, so this must be a locked or sharded C table, not a per-interpreter dict |
| Cluster messaging | 34 | Worker to manager events so counts are site-wide | Within one capture process the shared table is enough. Across capture nodes there is no equivalent; see dedup (section 5) for what the DB can do |
| Feeds and lists | 16 | Input framework, Intel framework | WISE, shortcuts (`$name` network sets already prototyped), a file-backed set loader |
| Timers | 15 | `schedule` | A per-thread timer API (the Lua/Python layers have none today) |
| Async lookups, outbound calls | 11 | `when (lookup_addr())`, `Exec::run`, ActiveHTTP | Keep out of the packet path. Enrichment belongs in the viewer or a SOAR |
| Per-connection scratch state | 14 | `redef record connection +=` | Session attributes (`get_attr` / `set_attr`), already used by the ports |

### 1.4 What a notice carries

This is the part that drives the record design.

| `NOTICE` argument | Call sites (of 379) | Packages (of 97 with literal calls) | Meaning |
|---|---:|---:|---|
| `$note`, `$msg` | 379 | 97 | Rule id and human message |
| `$conn` (or `$id` / `$uid`) | 195 (+47, +31) | 62 | Tied to one connection |
| `$identifier` | 174 | 67 | Dedup key chosen by the author |
| `$sub` | 156 | 45 | Free-form evidence string |
| `$src` without a connection | 109 | 28 | Tied to a host, not a session (scanners, brute force, volume) |
| `$suppress_for` | 106 | 30 | Dedup window (Zeek default is 1 hour) |
| `$n` | 25 | 5 | A count |

Three consequences:

- A detection is not always about one session. 28 packages raise host-level notices, so the
  store cannot be "fields on a session" alone.
- Dedup is the norm, not an extra: two thirds of packages pick an explicit dedup key.
- The evidence is free-form per rule. Modelling it as session fields is what forced six new
  mapped fields for two small ports; it does not scale to hundreds of rules.

---

## 2. What EveBox needs

Read from the EveBox source at v0.33.0-dev (MIT licence).

- Stores: Elasticsearch 7.10+, OpenSearch 2.6+, or embedded SQLite.
- It reads `{index}-*` (default `logstash-*`), relies on dynamic mapping, and ships no real
  template.
- Inbox query: `event_type == "alert"`, grouped by `alert.signature_id` then `src_ip` then
  `dest_ip`; the count shown is the bucket size. So:
  - `alert.signature_id` must be an **integer** and present, or the alert is invisible.
  - `alert.signature` (string), `alert.severity` (1 to 3), `timestamp`, `@timestamp`,
    `src_ip`, `dest_ip` are needed for display and sort. `host` (a string) is the sensor name.
  - Category, gid, rev, ports, proto, `flow_id`, `community_id` are detail-view only.
- Its "ECS mode" is the Filebeat Suricata module shape: `source.address`, `destination.address`,
  `network.transport`, `agent.name`, and everything else under `suricata.eve.*`. It is not
  generic ECS; a plain ECS alert document does not show up.
- Triage state is written **into the event documents**: `tags` gets `evebox.archived` /
  `evebox.escalated`, and `evebox.history[]` gets entries, via `_update_by_query`. EveBox
  therefore needs write access to whatever index it reads.
- It can ingest an eve.json file itself (server `input:` or `evebox agent`), writing its own
  `{index}-YYYY.MM.DD` documents or SQLite rows.
- Related events are found by `flow_id` within a time window. Custom pivot links
  (`event-services`) only substitute the whole raw event, not single fields.
- No dedup at ingest; grouping is at query time.

Conclusion: compatibility is realistic and cheap **through the file**, not by pointing EveBox
at Arkime's table. If Arkime writes Suricata-shaped `alert` records to an eve.json, EveBox
(and every other Suricata consumer) ingests them into its own store and keeps its triage
state there. Pointing EveBox straight at an Arkime index would require the Suricata shape as
the stored shape, a `-*` index name, and letting EveBox rewrite Arkime's documents.

A sessions pivot from EveBox back to Arkime works through `community_id` (shown as a search
link) once the records carry it.

---

## 3. The detection record

One C call produces one record; where it goes is configuration, not code in the rule.

### 3.1 Rule and call

A rule is declared once at load. A detection is one call.

```python
RULE = arkime.detection_define(
    "iis2bleed.inverted-range",            # stable string id
    name="IIS2Bleed Content-Range with its end below its start",
    severity="high",                       # high | medium | low | info
    category="attempted-recon",
    cve="CVE-2026-145705", mitre="T1190",
    reference="https://iis2bleed.com/",
    scope="session",                       # session | src | dst | pair | global
    suppress=3600)                         # dedup window, seconds

arkime_session.detect(session, RULE, "Reply Content-Range ends below its start", {"content_range": value})
arkime.detect_host(RULE, ip, "40 failed logins in 60s", {"count": 40})   # no session
```

- Same shape in Lua (`Arkime.detection_define{...}`, `session:detect(rule, msg, evidence)`) and
  C (`arkime_detection_define()`, `arkime_detection_add(session, rule, msg, evidence)`,
  `arkime_detection_add_host()`).
- It keeps the opaque session handle pattern: `RULE` is an int, nothing is allocated per event
  unless a detection actually fires.
- A RulesV2 action `detect: <rule id>` lets a YAML rule raise a detection with no script. Rules
  today can only set fields and log, so this is the cheap route for the signature-style packages.
- Evidence is a small free-form map. It lives in the record, not in new session fields, so a
  detection rule needs no `db.pl` mapping, no `.detail.jade`, no `.i18n.json`.

### 3.2 Stored shape: ECS

Arkime's `sessions3` is already ECS-shaped (`source.ip`, `destination.port`,
`network.community_id`, `@timestamp`), so the stored record uses the same names. The viewer's
expression parser and field definitions then work on detections too.

```json
{
  "@timestamp": "2026-12-10T14:03:22.123Z",
  "event": { "kind": "alert", "category": ["intrusion_detection"], "module": "arkime",
             "dataset": "arkime.detection", "id": "d-2650-Zk3...", "severity": 1,
             "start": "2026-12-10T14:03:22.123Z", "end": "2026-12-10T14:03:22.123Z" },
  "rule": { "id": "iis2bleed.inverted-range", "name": "IIS2Bleed Content-Range with its end below its start",
            "ruleset": "iis2bleed", "category": "attempted-recon",
            "reference": "https://iis2bleed.com/" },
  "message": "Reply Content-Range bytes 256-254/5000 ends below its start",
  "source": { "ip": "203.0.113.9", "port": 51514 },
  "destination": { "ip": "192.0.2.50", "port": 80 },
  "network": { "transport": "tcp", "protocol": "http", "community_id": "1:Fc54..." },
  "observer": { "name": "node1", "hostname": "cap1.example.com", "product": "Arkime", "type": "sensor" },
  "vulnerability": { "id": ["CVE-2026-145705"] },
  "threat": { "technique": { "id": ["T1190"] } },
  "tags": [],
  "arkime": { "scope": "session", "key": "k-9f2c...", "sid": 4012345678, "count": 1,
              "evidence": { "content_range": "bytes 256-254/5000", "writeup_shape": true },
              "status": "new", "history": [] }
}
```

- `event.id` is the detection id (per node). `arkime.key` is the dedup group id (same on every
  node, see section 5).
- `arkime.sid` is the integer Suricata-style id that eve consumers need. A rule may set it;
  otherwise it is a stable hash of `rule.id` placed in a high range (4,000,000,000 and up).
  Whether any public ruleset uses that range still needs checking.
- `arkime.evidence` is mapped as one flattened field (`flattened` in Elasticsearch,
  `flat_object` in OpenSearch) so rules cannot grow the mapping.
- Host-scoped detections omit `destination` and `network.community_id`.
- Severity is stored as 1 (high) to 4 (info), the same direction as Suricata, so the eve
  rendering needs no translation table.

### 3.3 eve rendering

A pure function of the stored record, used for files (capture and central). It is a Suricata
`alert` record with one extra `arkime` object, which eve consumers ignore:

```json
{"timestamp":"2026-12-10T14:03:22.123456+0000","flow_id":1234567890123456,"event_type":"alert",
 "src_ip":"203.0.113.9","src_port":51514,"dest_ip":"192.0.2.50","dest_port":80,"proto":"TCP",
 "community_id":"1:Fc54...","app_proto":"http","host":"node1",
 "alert":{"action":"allowed","gid":1,"signature_id":4012345678,"rev":1,
          "signature":"IIS2Bleed Content-Range with its end below its start","category":"attempted-recon","severity":1,
          "metadata":{"arkime_rule":["iis2bleed.inverted-range"],"cve":["CVE-2026-145705"],"mitre_technique_id":["T1190"]}},
 "arkime":{"id":"d-2650-Zk3...","key":"k-9f2c...","count":1,
           "evidence":{"content_range":"bytes 256-254/5000","writeup_shape":true}}}
```

`flow_id` is derived from the session hash so all detections on one session share it, which
is what EveBox uses to relate events.

---

## 4. Where a detection goes

```
 rule (C / Lua / Python / RulesV2)
        |
  arkime_detection_add()          capture process
        |
     dedup table  -- suppressed --> count only
        |
        +--> (a) local file        eve or ECS JSON lines
        +--> (b) DB table          ECS, weekly index
        +--> (d) session fields    detection.id, detection.rule, detection.severity
                      |
                 primary viewer
                      +--> Detections UI, API
                      +--> (c) central file / syslog / webhook / notifiers
```

Each output is switched on by config, with a minimum severity per output.

### (a) Local file on the capture box

- Reuses the zeeklog writer model: the packet thread builds the line in a per-thread buffer and
  writes under one mutex; a 1 second main-thread timer flushes and rotates.
- Settings (names are proposals): `detectionsFile`, `detectionsFileFormat=eve|ecs`,
  `detectionsFileRotateSeconds`.
- Written immediately, not at session save, so a shipper sees it within about a second.
- Works with no database at all, including offline pcap runs.

### (b) DB table

- New cluster table `detections`, added to `clusterTables[]` in capture and
  `COLLECTION_OPTIONS` in the viewer so the Postgres backend gets it too.
- Time-based like history: `detections_v1-YYwWW`, with `db.pl expire --detections N` and the
  ILM / ISM policy. Needs the usual `db.pl` create, upgrade branch, repair list and version bump.
- Capture writes with the cluster `put`, and `update` when a count changes. On
  OpenSearch/Elasticsearch both go into a `_bulk` sent every 2 seconds or at 1000 commands,
  one bulk in flight at a time so an update never gets there before its create. Volume is
  also bounded by dedup plus a per-process rate cap (`detectionsMaxPerSecond`), with drops
  counted in stats and logged. esProxy checks each bulk command like the one-document paths
  and turns an index into a create.
- Linking sessions and detections needs no session id up front. The session id does not
  exist until save, so instead the detection id is computed in capture and written to the
  session as `detection.id`. From a detection, its sessions are
  `sessions?expression=detection.id == "<id>"`; from a session, its detections are a fetch by
  id. Session fields persist across mid-saves, so later segments carry the id too.

### (c) Central file and forwarding, from the viewer

- Runs on the primary viewer beside cron queries and hunts, every 60 seconds, with a persisted
  cursor and the same flush delay cron queries use.
- Reads new documents from the table and sends each once per `arkime.key` to the configured
  outputs:
  - a single central file (eve or ECS lines);
  - syslog (JSON, optional CEF);
  - a generic webhook, which does not exist as a notifier type today and is what most SOARs want;
  - the existing notifiers (Slack, Teams, email, ...) above a severity.
- The viewer has no scheduled file writer today, so the file output is new code; the cursor
  and primary-viewer election are reused.

### (d) Fields on the session

One generic set, defined once in core with its `db.pl` mapping, jade and translations:

| Field | Type | Purpose |
|---|---|---|
| `detection.id` | keyword list | Link to the records |
| `detection.rule` | keyword list | Search, SPI view, a sessions column |
| `detection.severity` | int | Highest severity on the session |
| `detection.idCnt`, `detection.ruleCnt` | int | Counts, the normal `Cnt` fields |

A rule can opt out (`session=false`) or also add a tag. Per-rule session fields stay possible
through the normal field API but are no longer the way results are reported.

### SIEM / SOAR paths this gives

| Consumer | Path |
|---|---|
| Splunk | Forwarder on the eve file (existing Suricata add-on), or HEC through the webhook |
| Elastic Security | Filebeat Suricata module on the eve file, or read the detections index directly (ECS, `event.kind: alert`) |
| OpenSearch Security Analytics, Wazuh, Security Onion, Graylog, QRadar, Chronicle, Sentinel | eve file or syslog. Suricata eve support in each is from memory, not checked for this document |
| EveBox | `evebox agent` or server `input:` on the eve file (local or central) |
| SOAR (Tines, XSOAR, Shuffle, TheHive) | Webhook push, or pull from `GET /api/detections?since=` |

---

## 5. Deduplication

Three layers, each simple.

1. **In capture, before any output.** A locked hash keyed by rule plus scope value:
   - `session`: once per rule per session;
   - `src`, `dst`, `pair`: once per rule per address (pair) per window;
   - `global`: once per rule per window;
   - or a string the rule supplies, like Zeek's `$identifier`.
   A repeat inside the window only increments a count. When the window ends, the DB record is
   updated with the final count and last-seen time. The file is not rewritten; a summary line
   at window end is optional. Table size is capped.
2. **Across capture nodes, by key not by merge.** The group id `arkime.key` is a hash of rule,
   scope value and window start, so every node computes the same value. Each node still writes
   its own document (id includes the node). Nothing needs a scripted upsert, which the cluster
   db interface does not have, and there is no write race. Fixed window boundaries mean a burst
   that straddles one gives two groups; that is accepted.
3. **At read.** The UI and the central forwarder group on `arkime.key`: one row, one forwarded
   event, counts summed, nodes listed. EveBox does its own grouping on signature, source and
   destination.

Zeek's defaults are a useful starting point: dedup on by default, one hour window, key chosen
by the rule author.

---

## 6. Viewer UI

**Detections page** (new route and nav entry, hidden by a `hideDetections`-style permission)

- Time range and histogram stacked by severity.
- List grouped by `arkime.key`: severity, rule, source, destination, count, first and last
  seen, nodes, status. Filters for severity, rule, status, and the normal expression box on the
  ECS field names.
- Expanding a row shows the message, evidence, CVE and ATT&CK links, and buttons: open the
  sessions (`detection.id == [...]`), open sessions from this source, send to Cont3xt.
- Triage: acknowledge, escalate, close, comment. Stored on the record (`arkime.status`,
  `arkime.history[]`), same idea as EveBox and the existing featherprint alert ack.

**Sessions**

- `detection.rule` as a column and in SPI view.
- A Detections section in session detail listing the linked records.

**API**

- `GET /api/detections` (search, group, `since` cursor), `GET /api/detection/:id`,
  `POST /api/detection/:id/status`. Also worth exposing through the MCP endpoint.

All new strings need every locale.

---

## 7. What changes in the prototype

- **Kept:** the event layer as the input side, the network sets with `$shortcut`s, the
  positional-argument handler pattern.
- **Replaced:** scripts call `detect()` instead of adding tags and per-package session fields,
  so a detection needs no `db.pl`, jade or translation work.
- **Added to the event layer**, in the order section 1.2 gives: session lifecycle, DNS, TLS,
  payload signature and ICMP, files; then a shared expiring counter and a timer API for the
  39 packages that keep state across sessions.
- **Candidates to converge later:** the Suricata plugin already reads eve alerts and could
  write them into the same table so one UI shows both; featherprint alerts are a second,
  separate alert stack today.

---

## 8. Open decisions

1. **Stored shape.** ECS in the table with eve rendered on output (recommended above), or eve
   as the stored shape so EveBox can read the index directly. The second means EveBox rewrites
   Arkime's documents and the table stops matching `sessions3` naming.
2. **Built-in C detections on by default or opt-in.** Decided: opt-in, since a detection now
   produces alerts somewhere, not just a tag. They ship as samples an admin turns on.
3. **Triage in Arkime or not.** If EveBox or the SIEM owns triage, the Arkime page can be
   read-only and much smaller.
4. **Signature id allocation.** Hashed into a reserved range, or a registry file that assigns
   them.
5. **Summary line in files** when a dedup window closes with a count above one.
6. **Fold Suricata and featherprint alerts in**, or leave them separate.
7. **Postgres.** The table is simple there (`id`, `doc JSONB`), but nothing in this prototype
   has been run against Postgres yet.

---

## 9. Suggested build order

1. Record, rule define / detect API in C, Lua, Python; dedup table; local eve / ECS file.
   The two ports switch over. EveBox and file-based SIEM ingestion work at this point.
2. The four `detection.*` session fields.
3. The DB table: capture writes, `db.pl`, expiry, Postgres.
4. Viewer API, Detections page, session detail section.
5. Central forwarder: file, syslog, webhook.
6. More hooks in inventory order; shared counters and timers.
7. RulesV2 `detect` action; Suricata plugin feeding the table.

---

## 10. What was built

### Capture

- `capture/detections.c`: rules (`arkime_detection_define`, at most 10000; Suricata falls back to
  one shared `suricata.alert` rule near the cap), `arkime_detection_add`, evidence builders, dedup,
  the local file, the table writes and the session fields. Detections save from the session save
  callback, so `session.close` handlers and pre-save plugins can still raise them.
- Ids are `YYwWW-<uuid>`, the table is weekly `detections_v1-YYwWW` indices. Capture writes
  `seen {first,last,count,updated}` and the initial `triage {status:"new"}`; a repeat updates
  the whole `seen` object, since the Postgres update is a shallow merge.
- Settings: `detectionsDb`, `detectionsDbMinSeverity`, `detectionsFile`, `detectionsFileFormat`
  (eve, ecs), `detectionsFileMinSeverity`, `detectionsFileRotateSeconds`, `detectionsSessionFields`,
  `detectionsMaxPerSecond` (500), `detectionsMaxGroups` (100000).
- `detectionsDir` (default `etc/detections` under the install dir): every `.so`, `.py`, `.lua`
  and `.rules.yml` in it loads without being listed, the first directory with a file name wins,
  `disableDetections` turns files off. The detections in `capture/detections/samples` install in
  `share/detections/samples` and are off by default, an admin symlinks one into `etc/detections`
  (the directory Docker mounts) or adds the samples directory to `detectionsDir`. Their entry point is
  `arkime_detection_init` (a parser `.so` there is refused, and a C detection in parsersDir). A file with
  an extension nothing registered a loader for is warned about once startup is done.
- Capture doesn't save detections to an OpenSearch/Elasticsearch cluster db older than schema 91
  (it logs once, the file still works). The viewer's detection APIs answer 503 and the forwarder
  stays idle below 91, using the cached cluster schema version so an upgrade needs no restart.
- Eve `flow_id` matches Suricata's form and is also in `arkime.session.flowId`.
- Counters (`arkime_counter_define`, `_add`, `_add_unique`): fixed windows of packet time, one
  lock per counter, a key cap with a sweep of expired keys. No timer API yet.
- Event arguments that hold a session field's value are named after it, the expression without
  the protocol and with `_` for `.` (`uri_path`, `host_http`, `query_type`). Subscribers name
  the arguments they want and `events.c` checks and resolves them at start up.
- Events added: `dns.query`, `dns.answer`, `dns.response`, `tls.client_hello`,
  `tls.server_hello`, `tls.certificate`, `session.new`, `session.close`. Not done: ICMP, payload
  signature, files.
- Rules files: a rule can have `detect:` (id, message, and any spec key) with or without `ops:`.
- Suricata plugin: every matched eve alert is also a detection, one rule for each `gid:sid`
  (`suricata.<gid>.<sid>`), turned off with `suricataDetections=false` (decision 6: Suricata yes,
  featherprint left separate).
- Python: `arkime.detection()`, `arkime.detection_define()`, `arkime.counter()`,
  `arkime_session.detect()`, `count()`, `count_unique()`. Lua: `Arkime.detection_define`,
  `Arkime.counter`, `session:detect`, `session:count`, `session:count_unique`.
- IIS2Bleed (CVE-2026-145705) is the sample C pack `iis2bleed.so` with the same rules in
  `capture/detections/samples/iis2bleed.py`, NemesIIS (CVE-2026-142748) is
  `capture/detections/samples/nemesiis.lua`, both written from the vulnerability write-ups.

### DB

- `db.pl` version 91: the `detections_v1` template, ILM/ISM policies, `--detections <weeks>`
  expiry (default 13), wipe, backup and restore, and the `detection.*` session mappings.
- Postgres: the same collection through ArkimeDb, not yet run against a real Postgres.

### Viewer

- `GET /api/detections`, `GET /api/detections/rules`, `GET /api/detection/:id`,
  `POST /api/detections/triage` (status new, escalated, archived, plus a comment; history kept
  to 50 entries; roles from `detectionsTriageRoles`, default `arkimeUser`).
- Detections page (list and by-rule views, expanded evidence, triage, links to the sessions)
  and a Detections line in session detail. The search box takes expressions over short field
  names (`rule`, `severity`, `ip`, `ip.src`, `port`, `status`, `node`, ...) that
  `viewer/detectionExpression.js` turns into a db where, with autocomplete from
  `GET /api/detections/values`. No histogram yet.
- Forwarder on the primary viewer, every 60 seconds, each output with its own cursor on
  `seen.updated` and the notifier with one on `event.created`:
  `detectionsForwardFile`, `detectionsForwardFormat`, `detectionsForwardSyslog`,
  `detectionsForwardWebhook`, `detectionsForwardWebhookAuthorization`,
  `detectionsForwardMinSeverity`, `detectionsForwardLag`, `detectionsForwardFromStart`,
  `detectionsNotifier`, `detectionsNotifierMinSeverity`, `detectionsNotifierMaxPerRun` (default 20
  alerts a run, the rest are one alert counted by rule). A record goes out again when its count
  changes; consumers dedup on `arkime.id`. Both times are capture's wall clock compared with the
  viewer's, so a capture node whose clock is behind the viewer's by more than
  `detectionsForwardLag` has its records skipped; keep the clocks in sync with NTP.
- `disableDetectionsUI=true` hides the page, the session detail link and the APIs; it defaults to
  on when the viewer's own config has `detectionsDb=false`. The forwarder is set up on its own.
- Multiviewer: searches and by-rule merge every cluster, records carry their `cluster`, and
  triage updates each record in its own cluster. Postgres clusters answer detections too.
- esProxy: capture may create its own node's records (rewritten to `_create`, `triage` must be
  `new`) and update only `seen` on records its node owns, and read `lookups` for `$shortcuts`.
  Capture sends the last `seen` counts from a can-quit so they go out before shutdown.

### Tests

- `tests/python.t`, `tests/lua.t`: rules, evidence, identifiers, counters, and the DNS, TLS and
  close events.
- `tests/detections.t`: a rules `detect:`, the eve file, and Suricata alerts.
- `tests/esProxy.t`: detection creates and updates, allowed and refused.
- No viewer API test yet; the API was checked by hand against a private ES prefix.
