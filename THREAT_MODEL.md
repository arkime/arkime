# Arkime Threat Model

**Applies to Arkime 7.0.0 and later.** Arkime 6.x and earlier behave differently in places.
For reporting issues, see [SECURITY.md](SECURITY.md).

This document records what Arkime's security controls are meant to stop and what they are not meant to stop.
Use it to triage reports and scan findings. Before treating something as a vulnerability, check whether it only defeats a control that was never meant to be a security boundary.

## Data flow and trust boundaries

Red is untrusted, yellow is semi-trusted, green is trusted. Every arrow that leaves a red or yellow box crosses a trust boundary. The data on it must be checked, and rendered safely, by whoever receives it.

```mermaid
flowchart TB
  subgraph inputs["Untrusted inputs"]
    traffic["Network traffic"]
    remote["Remote pcap<br/>S3, SQS, pcap-over-ip"]
  end

  subgraph sensor["Sensor host"]
    suricata["Suricata"]
    eve[("eve file")]
    capture["capture<br/>parsers, rules, plugins"]
    pcap[("pcap files")]
    sviewer["viewer<br/>serves pcap"]
  end

  esproxy["esProxy"]
  db[("Elasticsearch, OpenSearch<br/>or ClickHouse")]

  subgraph central["Central Arkime services"]
    viewer["Viewer"]
    multies["multies"]
    wise["WISE"]
    cont3xt["Cont3xt"]
    parliament["Parliament"]
  end

  subgraph external["External services"]
    feeds["Threat feeds and<br/>third-party APIs"]
    clusters["Other Arkime clusters"]
    notifiers["Notifiers<br/>Slack, email, ..."]
  end

  subgraph browsers["Browsers"]
    analyst["Users<br/>arkimeUser, cont3xtUser, ..."]
    admin["Admins"]
  end

  traffic -->|"hostile packets"| capture
  traffic --> suricata
  suricata --> eve
  eve -->|"alert text from traffic"| capture
  remote -->|"hostile packets"| capture
  capture --> pcap
  sviewer --> pcap
  capture -->|"limited writes"| esproxy
  esproxy --> db
  capture -.->|"or direct, fully trusted"| db
  capture -->|"lookups, no login"| wise

  viewer --> db
  viewer --> multies
  multies --> db
  viewer -->|"S2S secret"| sviewer
  viewer -->|"lookups"| wise
  feeds -->|"untrusted data"| wise
  cont3xt <-->|"user's indicator out,<br/>untrusted results back"| feeds
  parliament <-->|"polls, semi-trusted<br/>stats back"| clusters
  viewer -->|"alerts, detections"| notifiers
  parliament -->|"issue alerts"| notifiers

  analyst -->|"login, roles, settings"| central
  admin -->|"config, users, sources"| central

  classDef untrusted fill:#f8d7da,stroke:#b02a37,color:#000
  classDef semi fill:#fff3cd,stroke:#997404,color:#000
  classDef trusted fill:#d1e7dd,stroke:#146c43,color:#000
  class traffic,remote,feeds,eve untrusted
  class analyst,clusters,esproxy semi
  class admin,capture,suricata,pcap,sviewer,db,viewer,multies,wise,cont3xt,parliament,notifiers trusted
```

Notes on the diagram:
- **esProxy is the boundary for a sensor.** Writes through it are limited (see [esProxy sensors](#esproxy-sensors)). A sensor that writes straight to the database is fully trusted.
- **Users are semi-trusted.** They are held to their roles and settings, which are described under [Per-user restrictions](#per-user-restrictions).
- **Suricata is trusted code, but its eve output is not.** Its alert text comes from traffic.
- **Notifiers are trusted destinations, but what is sent to them is not.** Text from traffic, sensors and clusters can reach them, so it must not inject into a notifier's format.

## Who we trust

| Actor | Trust | Notes |
|---|---|---|
| Captured network traffic | **Untrusted** | This is the main attacker. Any packet, protocol field, file, certificate or DNS name can be hostile. It must not crash capture, corrupt memory, or lead to XSS or injection when shown in the viewer. Either side of a connection, or a third party on the wire, can craft it. |
| Remote pcap sources (pcap-over-ip, S3, SQS, URLs given to capture) | Untrusted content, trusted location | The operator picks where to read from. The bytes that come back are treated like captured traffic. |
| Suricata eve files read by `plugins/suricata.c` | Untrusted content, trusted location | The operator picks the file, but Suricata writes it from traffic, so every alert field (signature text, hosts, payload strings) is as hostile as the traffic. |
| Anonymous / unauthenticated web clients | Untrusted | See [What needs no login](#what-needs-no-login). |
| `arkimeUser` and the other per-app user roles (`cont3xtUser`, `wiseUser`, `parliamentUser`, `mcpUser`) | Partly trusted | Authenticated analysts. They are kept within their roles and settings (below), but those settings are mostly *limits*, not hard isolation. |
| Custom `role:` roles | Same as the roles and settings they carry | A custom role only grants the system roles and settings put in it, and adds its own forced expression and time limit. Users in a role's `roleAssigners` can add and remove users from it, so they are trusted to hand out what the role grants. |
| Editors of a shared item (in its `editRoles` / `editUsers`) | Trusted for that item | They can change everything about it except admin-only flags. Editing doesn't change the owner, so for a **periodic query** that means searching with its creator's access (see [Things that are by design](#things-that-are-by-design)). For a **system shortcut** that includes its values, which feed capture's rules (see [Detections and rules](#detections-and-rules)). |
| `arkimeAdmin`, `usersAdmin`, `cont3xtAdmin`, `wiseAdmin`, `parliamentAdmin`, `dbAdmin` | Trusted for their area | They can change config, users, notifiers, sources and the database. Pointing these at bad or dangerous URLs is not a vulnerability. |
| `superAdmin` | Trusted | Has every role. Restrictions that come **from roles** don't apply to it, but its **own** forced expression, time limit and hide settings still do. |
| Config files, command-line options, environment variables | Fully trusted | Bad config that crashes or misbehaves at startup is out of scope. |
| Rules files (rules, rulesv2, Sigma, YARA), and capture plugins and parsers in C (`.so`), Lua or Python | Fully trusted | Code and rules the operator installs. A rule or plugin that crashes capture or does something dangerous is not a vulnerability. Rule *matching* on hostile traffic must still be safe. |
| Elasticsearch / OpenSearch / ClickHouse | Fully trusted | Anyone with direct database access can read and change everything. Arkime does no per-user filtering in the database. |
| Other Arkime nodes talking to each other with the S2S secret (`serverSecret`/`passwordSecret`) | Trusted | Holding the secret means full trust. |
| A sensor writing through **esProxy** | Semi-trusted | See [esProxy sensors](#esproxy-sensors). Without esProxy, a sensor writes straight to the database and is fully trusted. |

### esProxy sensors
esProxy exists so that a compromised sensor can't take over the cluster. A sensor authenticates with its own password and IP list. Treat it as an attacker that already has those credentials.

A sensor **may**:
- Write session documents, but only for its own node.
- Add new fields, until there are 5,000. Those fields can't take a database name, ECS name or alias that another field already uses.
- Change the display keys of a field: `category`, `friendlyName`, `help`.
- Write its own stats, sequence and file documents.
- Create new detections for its own node, and update only the `seen` counts of detections it created (with the detections work).
- Read what capture needs, such as `lookups` for shortcuts.

A sensor **may not**:
- Redefine or delete an existing field, or change its aliases. Field definitions control how every viewer compiles queries, including forced expressions.
- Write sessions for another node, replace one of another node's by its id, or pin or version session documents.
- Change another sensor's documents, change triage on any detection, or replace an existing detection.
- Read or write users, hunts, views, settings or other user data.

What a compromised sensor *can* still do is lie: fake sessions, fake fields and fake detections for its own node. That can reach users' screens, and it can reach the detections notifier. So everything it writes must be rendered as safely as captured traffic. Any way a sensor gets past the limits above is in scope.

### What needs no login
- **Viewer, Cont3xt, Parliament:** health checks, the login page and static assets.
- **WISE:** everything except the config editor. That includes the lookup API (`/get`, `/:source/:type/:value`, `/:type/:value`) and `/fields`, `/views`, `/valueActions`, `/fieldActions`, `/sources`, `/types`, `/stats`, `/config/defs`, `/i18n`. Capture and viewer call these. Protect WISE with network placement. Leaking WISE *data* through these routes is expected. Leaking WISE *secrets* is in scope.

### Auth modes
- `anonymous`: test and single-user setups. Most issues are out of scope.
- `basic`, `digest`, `form`, `oidc`: normal modes.
- `header`, `headerOnly`, `header+digest`, `header+basic`: Arkime trusts the configured user header. Securing the proxy in front, and `userAuthIps`, is the operator's job.
- `header-jwt`: the user comes from a JWT in a header. With `headerJwtVerify` off, the JWT is not checked, so this is the same trust as `header`. With it on, a JWT that passes with a bad signature, issuer or audience is in scope.
- `s2s`: only callers holding the S2S secret, for example a viewer that sits behind another Arkime app.
- `regressionTests`: lets the caller pick any user. It is refused unless the app runs with `--regressionTests`. Never use it in production.

## Per-user restrictions

These settings can be set on a user or on a role. If a user has several roles, every forced expression must match (they are ANDed), and the smallest time limit wins. A `superAdmin` ignores what comes from roles, but its own settings still apply.

### Which queries they apply to
Forced expression and time limit apply only to **session searches**: sessions, SPI view, SPI graph, connections, unique, summary, hunts, periodic queries, exports run as a query, Featherprint's session lookup (`/api/featherprint/lookup`), and the MCP tools.

They do **not** filter **derived stores**, which have their own data and are not session searches. A user who can reach one of these sees everything in it. Keep restricted users off them with a hide setting instead:

| Store | What a user sees | Hide it with |
|---|---|---|
| Detections (`/api/detections*`, `/api/detection/:id`, triage) | Every detection: rule, severity, hosts, IPs | `hideDetections` |
| Featherprint devices (`/api/featherprint/ip/:ip`, `/search`, `/history/:ip`, `/state`) | Every tracked device: IP, MAC, hostnames, device type | `hideFeatherprint` |
| Stats | Capture node and database health, and who is running searches, but the query text only with `dbAdmin` | `hideStats` |
| Files | Pcap file names and paths | `hideFiles` |

Opening the sessions behind a detection or a device *is* a session search, so the user's restrictions apply there. A user with a forced expression usually needs `hideDetections` and `hideFeatherprint` set on the same role. Featherprint's device changes are raised as detections, so `hideFeatherprint` alone does not hide them. Getting past a hide setting is in scope. A user without one seeing the whole store is by design.

### Email search (`emailSearch`)
- **Purpose:** stop a user from *searching by* email fields. The usual case is finding mail to or from the CEO by sender or receiver.
- **What it blocks:** using fields marked `requiredRight: emailSearch` (the `email.*` fields from the SMTP parser: src, dst, subject, filename, message-id, etc.) in a query expression.
- **Not a boundary:** if the user finds one of those sessions another way (by IP, by time, by session id, by browsing) and sees the email fields in the session detail, that is fine. Seeing email metadata on a session is not a bypass.

### Time limit (`timeLimit`)
- **Purpose:** stop users you don't fully trust from running huge session queries that slow down the database.
- **What it blocks:** session searches (see [Which queries they apply to](#which-queries-they-apply-to)) whose time range is wider than the limit.
- **Not a security control.** Getting past it is a performance or quality bug, not a vulnerability. It does not apply to other queries, and it does not need to.

### Forced expression (`expression`)
- **Purpose:** limit which sessions a user can *find with searches*. For example, `node == sensor1`.
- **What it blocks:** the forced expression is ANDed into every session search (see [Which queries they apply to](#which-queries-they-apply-to)).
- **Not a boundary:** opening a session directly by its id (for example `/api/session/:node/:id/...`), or reaching it another way (a link someone sent, a hunt result, a session you already knew about), is fine.
- **In scope:** getting *search* results that the forced expression should have removed. See SECURITY.md.

### Disable PCAP download (`disablePcapDownload`)
- **Purpose:** make it harder to download pcap. It is a speed bump.
- **What it blocks:** the `.pcap` / `.pcapng` download endpoints (per-session, multi-session and "entire"), body-hash file download, and CyberChef.
- **Not a boundary:** the user can still *view* packets and decoded bodies in the session detail. They could probably rebuild a pcap from that. That is accepted.

### Hide PCAP (`hidePcap`)
- **Purpose:** don't show packets in the browser. The session detail shows only metadata (SPI): no packets, no decoded bodies, no tshark view.
- **What it blocks:** the packets, tshark, body, body-png and body-hash endpoints, and CyberChef.
- **Not a boundary:** it does **not** block pcap download. The user can still download the `.pcap` / `.pcapng` and open it in another tool. This is by design.

### Viewing and downloading are separate
`hidePcap` controls viewing and `disablePcapDownload` controls downloading. Each works on its own:

| `hidePcap` | `disablePcapDownload` | User can |
|---|---|---|
| off | off | view and download pcap |
| off | on | view packets, not download (a speed bump, see above) |
| on | off | download pcap, not view it in the browser |
| on | on | **metadata only**: no packets at all |

For a metadata-only user, set **both**. Body-hash download and CyberChef are partly viewing and partly downloading, so either setting blocks them.

### Other settings
| Setting | Meant to stop | Notes |
|---|---|---|
| `packetSearch` | Creating or managing hunts (packet search) | Hunts run with the creator's forced expression. Seeing another user's hunt results is out of scope (SECURITY.md). |
| `removeEnabled` | Removing tags, scrubbing pcap, deleting sessions | A data-integrity control. |
| `hideStats` | The Stats pages | Hides capture node and ES health. Not a data boundary. |
| `hideFiles` | The Files page | Hides pcap file names and paths. Not a data boundary. |
| `hideDetections` | The Detections page and its APIs | A data boundary: detections are not filtered by the forced expression. Triage also needs one of `detectionsTriageRoles` (viewer config, default `arkimeAdmin`). |
| `hideFeatherprint` | The Featherprint page and its device APIs | A data boundary: devices are not filtered by the forced expression. `/config` and `/tick` are `arkimeAdmin` only either way. |
| `disableCron` | Creating periodic queries | |
| `webEnabled` | Using the web UI | API-only users can still use the API. |

## Things that are by design

These come up often in reports and scans. They are not vulnerabilities.

- **Session id access.** Anyone who has a session id can open that session and its packets (subject to `hidePcap`/`disablePcapDownload`). Session ids are not secrets, and there is no per-session ACL.
- **No per-user field ACL.** Except for `emailSearch`, every user can query, aggregate and see every field.
- **Periodic query editors search as the creator.** A periodic query always runs as its creator, with the creator's forced expressions, shortcuts and `emailSearch`. Editing one doesn't change its owner, so its editors can run any search with the creator's access and see how many sessions matched. Only give edit roles to users trusted with that. Changing the owner does turn the query off and clears its edit roles.
- **The default `serverSecret`.** With neither `serverSecret` nor `passwordSecret` set, nodes sign their requests to each other with a well known default. Setting one is the operator's job.
- **Cluster selection.** In multi-viewer, a missing `cluster` parameter means all clusters. There is no per-user cluster ACL.
- **multies has no per-user auth.** It is meant to run on localhost or behind `multiESBasicAuth`. It is a database proxy, so treat it like the database.
- **Packet portal nodes can read users.** With `packetPortalUsers=true`, a node that passes the portal's checks can read every user, view and shortcut, never `passStore`, `totpSecret` or `cont3xt`, and that request can change none of them. It can also send any text through any notifier whose id it knows, 60 a minute, but never sees a notifier's settings. What it sees of a user is what esProxy lets a sensor see. `packetPortalUsers` won't start without a `[packetportal-nodes]` (or `[esproxy-sensors]`) section.
- **A portal node still holds the `serverSecret`.** Where it can reach the viewer's own port, which `packetPortalListen=true` needs, it can act as any user there, as with any node. A multi viewer also passes `multies` requests made with the secret on to every node. `packetPortalPort` with the viewer's port firewalled from the nodes leaves a node only the portal and the users requests.
- **multiES clusters are trusted for field definitions.** A multi viewer uses one definition of each field, for forced expressions too. The first cluster in `multiESNodes` wins, portal clusters last, and a different one is logged. So a compromised cluster can change what a field means where it is first, list the most trusted one first. A portal cluster can only add fields that share no name with an earlier cluster's, with a simple `regex`, once every cluster that isn't a portal has answered. When all of them are portals the first one decides.
- **A portal node's answers aren't trusted, its data is.** Its answers are checked and limited in size, so a bad one should only fail that node. It can still make up sessions, packets and counts of its own, and a user who opens them sees what it sent.
- **Much of WISE needs no login.** See [What needs no login](#what-needs-no-login). `/dump` is out of scope.
- **Anonymous and header auth.** See [Auth modes](#auth-modes).
- **Shareables (dashboards, views, etc.).** The `data` an author stores is only shape-checked. What a viewer sees comes from the author. Rendering it must still be XSS safe.
- **The URL carries search state.** Expression, dates and view live in the URL on purpose. Opening a link runs that search as *your* user, with your own restrictions.
- **Admins configure URLs.** Notifiers, WISE sources, Cont3xt integrations, Parliament clusters and value actions can all point anywhere an admin chooses. SSRF by an admin is not a finding. SSRF that a *non-admin* or *captured traffic* can trigger is a finding.
- **Auth strength.** Brute force, no rate limiting, digest/MD5 weaknesses and OSC52 are out of scope (SECURITY.md).

## Detections and rules
Applies to detections, capture rules and the system shortcuts they use.

- **Traffic that makes a detection fire is expected, not a vulnerability.** Either side of a connection can send traffic that matches a rule, or that fills a detection's fields (hosts, URLs, signature text from Suricata) with whatever it likes. Detections are evidence to triage, not proof. What is in scope: that crafted traffic crashing capture, breaking rule matching for *other* sessions, injecting into the viewer or the notifier text, or making a rule match something the rule does not say.
- **Hiding from a rule is a detection quality issue, not a vulnerability.** For example, splitting a payload so a rule misses it. Report it as a bug.
- **Rules and detector code are trusted.** Rules files, Sigma and YARA rules, and detectors in C, Lua or Python come from the operator. A YARA match's evidence is the matched bytes, so it is as hostile as the traffic.
- **Featherprint's devices come from traffic.** It builds devices from ARP, DHCP, DNS, mDNS, NetBIOS and the like, and raises a detection when one changes. Any host on the wire can claim a name, a MAC or an IP, so a spoofed device or a detection for a fake change is expected. Crediting a name or service to the wrong device is a quality bug.
- **Arkime's detections ship as opt-in samples.** The detections Arkime includes (IIS2Bleed, TCP IPv4 options, weak TLS ciphers, Kerberos RC4 tickets, and the Lua and Python samples) are installed in `share/detections/samples` but don't run until an operator turns them on, by linking one into `etc/detections` or adding that folder to `detectionsDir`. A sample that is noisy, misses attacks, or that either side of a connection can make fire is a detection quality bug, not a vulnerability. A sample that crashes capture or reads out of bounds on hostile traffic is in scope, even though it is opt-in.
- **System shortcuts feed capture's rules.** Capture reads only shortcuts flagged `system`, and only an `arkimeAdmin` can set that flag. But users in a system shortcut's `editRoles` can change its values, and that changes what capture's rules match: they can add or remove IPs from a rule's list. An admin should only give edit rights on a system shortcut to roles trusted to change those rules.
- **Who sees and triages detections.** Any user without `hideDetections` sees every detection. Triage is shared: any of those users who also has one of the `detectionsTriageRoles` (default `arkimeAdmin`) can change the triage status of any detection. Sensors can't.
- **Who raises detections from the viewer.** Turning on or changing detections on a hunt or periodic query needs one of the `detectionsCreateRoles` (default `arkimeAdmin`). Its owner can turn them off. Everyone who can see detections sees the hunt's search text or the query's expression in the rule definition, so it isn't private to the hunt's or query's sharing. A hunt or query keeps raising detections only while its creator still has one of those roles.
- **The notifier sends detection text outside Arkime.** Text from traffic or from a sensor reaches the configured notifier. Making the notifier say something misleading is expected. Injecting into the notifier's format, or getting past `detectionsNotifierMaxPerRun` to flood it, is in scope.

## Cont3xt
- **Who can use it.** Every route after login needs `cont3xtUser`. Admin pieces (banner, other users' audits) need `cont3xtAdmin`. Each integration can also have `viewRoles`. Calling an integration without one of those roles is in scope.
- **Queries go to third parties.** Searching sends the indicator (IP, domain, email, hash, ...) to every enabled integration's service. That is the point of Cont3xt, not a leak. Turning integrations off per user, or with `viewRoles`, is how an admin limits it.
- **Integration results are untrusted.** VirusTotal, Shodan, WHOIS and the rest return data that an attacker can shape, for example by registering a domain with hostile WHOIS text. It must render without XSS, and links built from it must not run script.
- **API keys.**
  - Global keys come from config, which is trusted. They are never sent to a browser.
  - Per-user keys are stored encrypted with `passwordSecret`. Only their owner gets them back, on their own settings page.
  - A key leaking to another user, into logs, or in an error message is in scope.
- **Shared cache.** Each integration has a `cachePolicy`, set in its section or for all of Cont3xt:
  - `shared` (the default): results are cached once and shared by every user. A user with their own key gets a cache of their own, *unless* that key gives the same results for everyone. Such keys are marked `sameResults` in the integration, as VirusTotal's is, and results fetched with them stay in the shared cache to save rate limit.
  - `user`: every user has their own cache.
  - `none`: nothing is cached.

  Seeing a result another user's search fetched into the shared cache is by design. That includes a VirusTotal result fetched with someone's own key. Seeing a result from another user's own cache is in scope. So is a key not marked `sameResults` that lands its results in the shared cache.
- **Views, link groups and overviews.** These are shared by `viewRoles`/`viewUsers`, and only the creator or an editor can change them. Their content comes from users: render it safely. A link's URL is a template the author chose, so a link going somewhere bad is like an admin-configured URL. A `javascript:` URL running in another user's browser is in scope.
- **Audit history.** Each user sees their own searches. A `cont3xtAdmin` can choose to see everyone's.

## WISE
- **Mostly no login.** The lookup API, and the field, view, value action and source lists, need no login (see [What needs no login](#what-needs-no-login)). Capture and the viewer depend on that. Put WISE where only Arkime hosts can reach it.
- **Web config is optional.** The UI and its APIs only exist with `--webconfig`:
  - Reading the config needs `wiseUser`, and passwords are masked.
  - Changing a source needs `wiseAdmin`.
  - Saving the whole config, or a source's file, needs `wiseAdmin` **plus** a config code: the `--webcode` PIN, or the user's TOTP. Both have an attempt limit.
  - Getting past the config code is in scope.
- **The web config is not root.** Even a `wiseAdmin` with the config code is limited to what the trust file allows (`--webconfig-trust`, default `/opt/arkime/etc/wise.webconfig.yml`, set only on the command line):
  - A new or changed url or host must be a host the trust file lists. Without the file that is localhost.
  - A new or changed file path must be absolute, have no `..`, and be in a directory the trust file lists. Without the file that is `/opt/arkime/etc/wise`. Files linked into that directory work.
  - The page can never view or save a file that really is in the Arkime code directories or the `sourcePath` directory, or is the WISE config file or the trust file, even one the config file names.
  - The auth settings, the users db and its TLS settings, and `sourcePath` can only change in the config file. The other `wiseService` paths, like `keyFile`, and the `cache` hosts and paths are checked like a source's.
  - A source's hidden secret is never refilled for a new host, it has to be typed again. A new CA or client cert, or turning off certificate checks, needs every host of the source trusted.
  - Values already in the config file are trusted, someone with access to the server wrote them. So is anything the operator puts in the trust file, including `*` or `/`.
  - Reading or writing a file, reaching a host, running code or changing auth through the web config past these limits is in scope.
- **Source data is untrusted.** Threat feeds, URL sources, Redis and Elasticsearch sources are outside data. Their values end up in session fields and on the viewer's screen, so they must render safely and must not inject into queries. An admin pointing a source at a bad feed is not a vulnerability.
- **Lookup values come from traffic.** A value capture looks up must not change what a source asks its backend, for example a `*` wildcard in a Splunk search or a `/` in a URL API's path. Reading other data from a source's backend that way is in scope.
- **Special ops only act on the session's own IPs.** WISE and tagger matches on an IP that traffic chose, such as one in `X-Forwarded-For`, an HTTP Host or a DNS name, still add tags and fields. They don't run ops like `_dontSaveSPI` or `_dropByDst`. Traffic that gets one of those ops run on a host it named is in scope.
- **Source credentials and client certs stay with their source.** A source's TLS client cert, CA and API key are for that source's own host. Sending them to another host, for example by following a redirect or a scraped link, is in scope.
- **Value actions and views.** WISE serves these to the viewer. They come from config, so a value action URL going somewhere bad is an admin choice. Hostile data filling in one of those URL templates must still be escaped.

## Parliament
- **Who can do what.**
  - Any logged-in user can see the dashboard and the issues list.
  - `parliamentUser` can acknowledge, ignore and remove issues. Those actions are shared by everyone.
  - `parliamentAdmin` can change clusters, groups, settings and notifiers.
- **Cluster URLs.** Only admins add clusters. A cluster's `localUrl` is the polling URL and may hold credentials, so it is removed from the data non-admins get. Leaking it is in scope. Pointing a cluster at a bad URL is an admin choice, and so is testing one with the cluster form's Test button, which only an admin can do.
- **Remote clusters are semi-trusted.** Parliament polls each cluster's viewer for stats and health. A compromised or fake cluster can lie about its own numbers, and that is expected. What it sends must not cause XSS in Parliament's UI, crash Parliament, or affect other clusters' data.
- **Notifiers.** Issue alerts go to admin-configured notifiers. Text from a cluster (node names, error messages) reaches them. Injecting into the notifier's format is in scope.

## Prototype pollution is always important

Treat prototype pollution, and lookups that land on the prototype, as **high severity even with no known gadget**. Do not close these as "theoretical".

Why it matters more in Arkime than in many apps:
- **Captured traffic picks object keys.** HTTP header names, DNS names, cookie names, field values and aggregation bucket keys all come from the wire. When that data is used as a key on a plain `{}`, a packet can say `__proto__`, `constructor` or `toString`. That attacker needs no account at all.
- **One long-running, shared process.** The viewer, Cont3xt, WISE and Parliament each serve every user from one Node process. Polluting `Object.prototype` once changes behavior for every request from every user until a restart.
- **Permission checks read properties that may be missing.** Role settings, user settings, config sections and lookups by name (`obj[name]`) all assume "missing means default". A polluted or inherited property can flip a check. For example, an inherited `hidePcap`, `webEnabled` or role entry can turn a restriction on or off without anyone touching the user.
- **Reads count too, not just writes.** `obj[userKey]` on a plain object returns `Object.prototype.toString` for `toString`. That value is truthy, so "is this a known integration / source / section / node?" answers yes for something that does not exist.

How Arkime code should handle it:
- Key data-driven collections with `Map`/`Set`, or `Object.create(null)`. Never use a plain `{}` when the keys come from users, traffic, config or the database.
- Check for an own property with `Object.hasOwn(obj, key)`, never `obj[key]` or `key in obj`.
- Never deep-merge, `Object.assign` or spread an untrusted object into a trusted one. Copy the named fields you expect.
- Keep the shared defenses on and use them:
  - `ArkimeUtil.jsonParser` for every JSON body. It rejects `"__proto__":` / `"constructor":` and deep nesting.
  - The auth layer's `#ppChecker` for URL paths and query strings.
  - `ArkimeUtil.isPP` / `ArkimeUtil.isProtoKey` for keys that come from anywhere else.

A route that parses JSON without `ArkimeUtil.jsonParser` is itself a finding.

## Things that are always in scope

- Memory safety in capture (crashes, overflows, use-after-free) from captured traffic or remote pcap content.
- Crafted traffic that makes capture or the viewer use unbounded memory or CPU, or hang. Examples are a gzip bomb in a session body, many small TCP gaps to zero fill, or a protocol message repeated to burn CPU.
- Stored or reflected XSS in any UI. This includes data from captured traffic, field values, shareables, notifier names, Cont3xt results and WISE values.
- Missing or wrong role or permission checks on an API route. This includes routes that skip the CSRF token check where other routes like them check it.
- Search results that include sessions the forced expression should have removed.
- Using a search with email fields while `emailSearch` is off.
- A non-admin reading or changing another user's settings, views, notifiers, API keys, Cont3xt keys or history. Each user sees only their own history. An `arkimeAdmin` sees everyone's, including their search expressions, by design.
- Secrets (passwords, API keys, client key passphrases) that leak in logs, `/api/viewconfig`-style dumps or error messages.
- Prototype pollution, or a lookup by key that finds something on the prototype, from any input (see above).
- Injection into ES, OpenSearch or ClickHouse queries from user input or captured traffic.
- SSRF or file read/write that a non-admin user or captured traffic can trigger.
- Reaching a derived store (detections, Featherprint devices, stats, files) while its hide setting is on.
- A sensor behind esProxy doing anything on the "may not" list in [esProxy sensors](#esproxy-sensors).
- Detection or Suricata eve text that injects into the viewer or the notifier.

## Open questions

Add rows here as new questions come up, then move them into a section above once decided.

| Question | Status |
|---|---|
| Are users in a system shortcut's `editRoles` trusted to change what capture's rules match, or should changing a system shortcut's values be admin-only? | Today editors can change the values. |
| Should Parliament's dashboard and issues need `parliamentUser`? Today any logged-in user can read them, whatever their roles. | Today: any login. |
