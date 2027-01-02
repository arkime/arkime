/******************************************************************************/
/* apiFeatherprint.js -- api calls + engine for the viewer-resident
 *                       featherprint passive IP fingerprint subsystem.
 *
 * Architecture: poll Arkime sessions ES on a schedule (monitor mode) or on
 * demand (lookup mode), extract device records via the in-module classifier,
 * persist to featherprint.db.js and raise detections (apiDetections.js) on
 * changes, which also go to the featherprintNotifier. No capture
 * push, no spool, no wise dependency.
 *
 * Also home for [featherprint-defaults] + [featherprint-subnet] config
 * parsing, the longest-prefix-match PolicyTree used to filter sessions, and
 * the per-IP signal extraction / device-classification logic (rule data
 * loaded from *.featherprint.yml files).
 *
 * Copyright Yahoo Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const fs = require('fs');
const net = require('net');
const path = require('path');
const yaml = require('js-yaml');
const Db = require('./db.js');
const Config = require('./config.js');
const Notifier = require('../common/notifier');
const ArkimeConfig = require('../common/arkimeConfig');
const ArkimeUtil = require('../common/arkimeUtil');
const version = require('../common/version');
const iptrie = require('arkime-iptrie');
const BuildQuery = require('./buildQuery');
const internals = require('./internals');

const FeatherprintDb = require('./featherprint.db.js');
const DetectionAPIs = require('./apiDetections');
const DetectionWriter = require('./detectionWriter');

// ============================================================================
// Config / policy
// ============================================================================

// ----------------------------------------------------------------------------
// PolicyTree: longest-prefix lookup with per-flag merge semantics, backed
// by arkime-iptrie.
//
//  * Defaults are applied first.
//  * Each matching subnet from shortest to longest prefix overrides the
//    flags it explicitly sets. We pre-compute the merged "resolved" flags
//    at construction time and store them as the iptrie value, so each
//    lookup() is a single longest-prefix-match probe.
//  * The pseudo-flag `ignore` is auto-cleared if a longer-prefix subnet
//    matches without itself setting `ignore` -- so e.g.
//      10/8    = ignore
//      10.1/16 = +alertOnNewIp
//    means 10.1.0.0/16 is watched, 10.0.0.0/8 minus 10.1.0.0/16 is not.
class PolicyTree {
  constructor (defaults, subnets) {
    this.defaults = defaults;
    // Sort shortest-prefix first so each add() can find its parent already
    // present in the trie and inherit resolved flags.
    this.subnets = [...subnets].sort((a, b) => a.cidr.bits - b.cidr.bits);
    this.trie = new iptrie.IPTrie();

    for (const s of this.subnets) {
      const par = this.trie.find(s.cidr.ip);
      s.parent = par ? par.subnet : null;
      const explicitIgnore = Object.prototype.hasOwnProperty.call(s.flags, 'ignore');
      const resolved = { ...defaults, ...(s.parent?.resolvedFlags ?? {}), ...s.flags };
      // Auto-unignore: longer prefix without explicit ignore clears an
      // inherited ignore.
      if (!explicitIgnore && s.parent?.resolvedFlags.ignore) resolved.ignore = false;
      s.resolvedFlags = resolved;
      this.trie.add(s.cidr.ip, s.cidr.bits, { cidr: s.cidr.text, flags: resolved, subnet: s });
    }
  }

  lookup (ip) {
    if (typeof ip !== 'string') return { flags: { ...this.defaults }, matched: [] };
    const hit = this.trie.find(ip);
    if (!hit) return { flags: { ...this.defaults }, matched: [] };
    return { flags: { ...hit.flags }, matched: [hit.cidr] };
  }

  // Build an ES bool filter that matches sessions touching any in-scope
  // subnet. This is only a coarse fetch prefilter; per-IP ignore filtering
  // happens in #relevantIpsForSession. We deliberately do NOT must_not the
  // ignored ranges here -- a session can carry both an ignored IP and an
  // in-scope one (e.g. a DHCP OFFER relayed through an ignored-range server
  // to an in-scope client), and excluding at the session level would drop
  // the in-scope signals too.
  //
  // Returns { bool: {...} } or null if no scope.
  compileEsFilter (ipFields) {
    ipFields = ipFields || FeatherprintAPIs.IP_FIELDS;
    const includeCidrs = this.subnets
      .filter(s => !s.resolvedFlags.ignore)
      .map(s => s.cidr.text);

    if (includeCidrs.length === 0) return null;

    // One `terms` per field (all CIDRs at once), not one `term` per
    // (field, cidr) -- otherwise the should list is 6 x subnets and trips ES's
    // indices.query.bool.max_clause_count (1024 on ES7, 4096 on ES8/OS2)
    // around 170 / 680 subnets, stalling the monitor. terms accepts CIDR
    // values on ES, arkimedb (>= 0.1.26) and the ClickHouse backend.
    const should = ipFields.map(field => ({ terms: { [field]: includeCidrs } }));
    return { bool: { should, minimum_should_match: 1 } };
  }
}

// ============================================================================
// Classifier -- per-IP signal extraction + device classification.
//
// Rule data (MAC source ranking, device classification heuristics) comes from
// *.featherprint.yml / *.featherprint.yaml files, loaded once at startup. The
// featherprintRulesFiles setting lists files and/or directories (default
// /opt/arkime/etc;/opt/arkime/share). Arkime ships default.featherprint.yml in
// share; add your own file in etc to extend or override it: classify rules are first match
// wins, so every other file is consulted before default.*, and a macSourceRank
// entry in another file beats the default one.
// ============================================================================

const RULES_SUFFIXES = ['.featherprint.yml', '.featherprint.yaml'];

// Expand files and directories into just files. Directories contribute the files
// in them with a rules suffix, sorted by name. default.* files are moved to the
// end so user files get first match. Missing entries are logged and skipped.
function expandRulesFiles (entries) {
  const out = [];
  for (const entry of entries) {
    let st;
    try {
      st = fs.statSync(entry);
    } catch (e) {
      console.log(`FEATHERPRINT - can't read rules entry ${entry}: ${e.message}`);
      continue;
    }
    if (!st.isDirectory()) {
      if (st.isFile()) {
        out.push(entry);
      } else {
        console.log(`FEATHERPRINT - skipping rules entry ${entry}, it isn't a file or directory`);
      }
      continue;
    }
    let all;
    try {
      all = fs.readdirSync(entry);
    } catch (e) {
      console.log(`FEATHERPRINT - can't read rules directory ${entry}: ${e.message}`);
      continue;
    }
    // TODO, remove in 7.1
    // featherprint.rules.yaml was the override file before featherprint was released
    if (all.includes('featherprint.rules.yaml')) {
      console.log(`FEATHERPRINT - ignoring ${path.join(entry, 'featherprint.rules.yaml')}, it isn't used anymore and should be deleted`);
    }
    const names = all
      .filter(n => !n.startsWith('.') && RULES_SUFFIXES.some(suf => n.endsWith(suf)))
      .sort();
    for (const n of names) {
      const full = path.join(entry, n);
      try {
        if (fs.statSync(full).isFile()) { out.push(full); }
      } catch (_) { /* vanished */ }
    }
  }
  // default.* files go last whichever entry they came from, so every other file is consulted first
  const isDefault = f => path.basename(f).startsWith('default.');
  return [...out.filter(f => !isDefault(f)), ...out.filter(isDefault)];
}

function findRulesFiles () {
  const explicit = Config.getArray('featherprintRulesFiles');
  let files = expandRulesFiles(explicit ?? [`${version.config_prefix}/etc`, `${version.config_prefix}/share`]);
  // Not installed (dev/tests): use the copy in the source tree
  if (files.length === 0 && explicit === undefined) {
    files = expandRulesFiles([path.join(__dirname, '..', 'release')]);
  }
  return files;
}

const isMapping = v => v !== null && typeof v === 'object' && !Array.isArray(v);

function loadRules () {
  const files = findRulesFiles();
  if (files.length === 0) {
    console.log('FEATHERPRINT - no rules files found; classifier disabled');
    return { macSourceRank: {}, classify: [] };
  }
  const rules = { macSourceRank: {}, classify: [] };
  for (const file of files) {
    try {
      const doc = yaml.load(fs.readFileSync(file, 'utf8')) || {};
      console.log(`FEATHERPRINT - loaded rules from ${file}`);
      // Earlier files win: their classify rules come first and their ranks stick
      if (isMapping(doc.macSourceRank)) {
        rules.macSourceRank = { ...doc.macSourceRank, ...rules.macSourceRank };
      }
      for (const rule of Array.isArray(doc.classify) ? doc.classify : []) {
        // compileClause and clauseMatches expect every rule and anyOf entry to be a mapping
        if (isMapping(rule) && (rule.anyOf === undefined || (Array.isArray(rule.anyOf) && rule.anyOf.every(isMapping)))) {
          rules.classify.push(rule);
        } else {
          console.log(`FEATHERPRINT - ${file}: skipping classify entry that isn't a mapping: ${JSON.stringify(rule)}`);
        }
      }
    } catch (e) {
      console.log(`FEATHERPRINT - failed to load rules from ${file}: ${e.message}`);
    }
  }
  return rules;
}

// Loaded in FeatherprintAPIs.initialize(), not at require time: Config isn't
// initialized until premain(), so findRulesFiles() can't read the
// featherprintRulesFiles ini setting any earlier.
let RULES = { macSourceRank: {}, classify: [] };

// Caps so a noisy/hostile device can't grow a record unbounded (every SSDP
// USN/SERVER header is a name, every DNS answer naming an IP is a name, one
// UPnP device advertises a distinct USN per NT). Newest are kept, generated
// names go first.
const MAX_NAMES = 100;
const MAX_SERVICES = 100;
// The mDNS multicast groups, an answer sent to one is the sender's own
const MDNS_GROUPS = new Set(['224.0.0.251', 'ff02::fb']);
// Names nobody gave the device, Apple's random UUID hostnames and SSDP
// USNs, are the first to go when a record has too many
const GENERATED_NAME = /^(uuid:|[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}(\.|$))/i;
// Bumped when the signals a record keeps change meaning, see upgradeRecord
const SIGNALS_VERSION = 2;
// Bound on mac.history / mac ipHistory, set from featherprintHistoryLimit in
// initialize(). Module-level (single engine per process) so the classifier's
// static methods can read it.
let historyLimit = 50;

// Clause keys ending in "Matches" hold user-supplied regexes, precompiled
// once. The values entry names the ctx array the regex is tested against.
const REGEX_CLAUSES = {
  nameMatches: 'nameStrs',
  dhcpVendorClassMatches: 'vendorClasses',
  ssdpServerMatches: 'ssdpServers',
  ssdpUsnMatches: 'ssdpUsns'
};

function compileClause (clause) {
  clause._res = {};
  for (const key of Object.keys(REGEX_CLAUSES)) {
    if (typeof clause[key] !== 'string') continue;
    try {
      clause._res[key] = new RegExp(clause[key], 'i');
    } catch (e) {
      console.log(`WARNING - featherprint: bad ${key} regex "${clause[key]}": ${e.message}`);
    }
  }
}

function initRules () {
  RULES = loadRules();
  for (const r of RULES.classify) {
    compileClause(r);
    if (Array.isArray(r.anyOf)) r.anyOf.forEach(compileClause);
  }
}

function clauseMatches (clause, ctx) {
  if (clause.hasService !== undefined && !ctx.serviceTypes.has(clause.hasService)) return false;
  // ctx.nameStrs are lowercased; lowercase the needle too so nameContains is
  // case-insensitive as documented in default.featherprint.yml.
  if (clause.nameContains !== undefined &&
      !ctx.nameStrs.some(n => n.includes(String(clause.nameContains).toLowerCase()))) return false;
  for (const [key, ctxKey] of Object.entries(REGEX_CLAUSES)) {
    if (clause[key] === undefined) continue;
    const re = clause._res[key];
    if (!re) return false; // regex failed to compile -- never match
    if (!ctx[ctxKey].some(v => v && re.test(v))) return false;
  }
  if (clause.macPrefixIn) {
    const mac = (ctx.macValue || '').toLowerCase();
    if (!clause.macPrefixIn.some(p => mac.startsWith(String(p).toLowerCase()))) return false;
  }
  return true;
}

// Normalise a value to an array: null/undefined -> [], scalar -> [v],
// array -> v. ES session fields may be single- or multi-valued depending
// on session content.
function toArray (v) {
  if (v === undefined || v === null) return [];
  return Array.isArray(v) ? v : [v];
}

// DNS TTLs are 32 bit unsigned but names.ttl is an integer field, a bigger one
// would fail the write and stop the monitor from advancing
const MAX_TTL = 2147483647;
function clampTtl (ttl) {
  if (typeof ttl !== 'number' || !Number.isFinite(ttl)) { return undefined; }
  return Math.min(Math.max(Math.trunc(ttl), 0), MAX_TTL);
}

function firstOf (v) {
  return toArray(v)[0];
}

// Epoch ms, ClickHouse returns session dates as ISO strings
function toMs (v) {
  if (typeof v === 'string') return Date.parse(v) || 0;
  return v || 0;
}

// "_airplay._tcp.local" -> "_airplay._tcp" (lowercase, .local stripped).
function normalizeServiceType (svcName) {
  return String(svcName).toLowerCase().replace(/\.local\.?$/, '');
}

// "Living Room._airplay._tcp.local" -> "_airplay._tcp": the service type is
// the labels from the first underscore-label onward.
function serviceTypeFromInstance (instanceName) {
  const labels = String(instanceName).split('.');
  const i = labels.findIndex(l => l.startsWith('_'));
  if (i === -1) return null;
  return normalizeServiceType(labels.slice(i).join('.'));
}

// How a service is told apart from another on one device
function serviceKey (s) {
  return `${s.type ?? ''}|${s.proto}`;
}

function serviceProto (type) {
  if (type.endsWith('._udp')) return 'udp';
  if (type.endsWith('._tcp')) return 'tcp';
  return 'tcp';
}

// Flatten a session's dns answers into an array of answer objects. The dns
// field is an array of per-query objects, each carrying its own answers[].
// ES returns each answer as an object; the ClickHouse backend serializes
// nested object-arrays as JSON strings, so parse those back.
function dnsAnswers (src) {
  const out = [];
  for (const d of toArray(src?.dns)) {
    for (const a of toArray(d?.answers)) {
      if (typeof a === 'string') {
        try { out.push(JSON.parse(a)); } catch (_) { /* skip unparseable */ }
      } else if (a) {
        out.push(a);
      }
    }
  }
  return out;
}

class FeatherprintClassify {
  // --------------------------------------------------------------------------
  static #pickBetterMac (current, candidate) {
    if (!current) return candidate;
    if (!candidate) return current;
    const cr = RULES.macSourceRank[current.source] ?? 0;
    const nr = RULES.macSourceRank[candidate.source] ?? 0;
    if (nr > cr) return candidate;
    if (nr < cr) return current;
    // Same source: prefer the most recent observation.
    return candidate.ts > current.ts ? candidate : current;
  }

  // --------------------------------------------------------------------------
  // Rule-driven classifier. Walks the configured classify list, first match
  // wins. Each rule's clauses must all hold (AND), except clauses listed in
  // `anyOf` where any may match (OR).
  static classifyDevice (record) {
    const ctx = {
      serviceTypes: new Set((record.services ?? []).map(s => s.type).filter(Boolean)),
      nameStrs: (record.names ?? []).map(n => (n.name || '').toLowerCase()),
      vendorClasses: record.dhcp?.vendorClass ? [record.dhcp.vendorClass] : [],
      ssdpServers: record.ssdp?.server ?? [],
      ssdpUsns: record.ssdp?.usn ?? [],
      macValue: record.mac?.value
    };
    for (const rule of RULES.classify) {
      if (Array.isArray(rule.anyOf)) {
        if (!rule.anyOf.some(sub => clauseMatches(sub, ctx))) continue;
      }
      // Top-level clauses (besides anyOf and class) must all hold.
      if (!clauseMatches(rule, ctx)) continue;
      return rule.class;
    }
    return 'unknown';
  }

  // --------------------------------------------------------------------------
  // Whether a session's DHCP traffic is about this IP: null when not, else
  // { weak } -- weak when it can't show the client holds the IP. Broadcast
  // DISCOVER/REQUESTs come from 0.0.0.0 and OFFER/ACKs from the server, so bind
  // by the server-assigned yiaddr or the requested IP. Only when the session
  // carries neither (a unicast renewal from the leased address) do we fall back
  // to source.ip -- otherwise an ACK *sent by* the DHCP server would absorb the
  // client's mac/host/classId onto the server's own IP. The `dhcp` policy flag
  // (default true) can turn this off per subnet.
  //
  // DHCP sessions are keyed by client MAC, so one session holds every exchange
  // that client had in it. Weak: only the client asked for this IP (a returning
  // client re-requesting its old lease is NAKed once the IP moved on), or
  // servers offered it several IPs and it may have turned this one down.
  static #dhcpBinding (ip, src, flags) {
    if (!src?.dhcp || flags?.dhcp === false) return null;
    const yiaddr = toArray(src.dhcp.yiaddrIp);
    const requestIp = toArray(src.dhcp.requestIp);
    if (yiaddr.includes(ip)) return { weak: yiaddr.length > 1 };
    if (requestIp.includes(ip)) return { weak: true };
    if (yiaddr.length === 0 && requestIp.length === 0 && src?.source?.ip === ip) return { weak: false };
    return null;
  }

  // --------------------------------------------------------------------------
  // The MACs a session ties to this IP, for working out who owns it: strong
  // ones (arp, a firm dhcp binding) ranked above srcMac, which on routed
  // traffic is the gateway's, and weak dhcp ones, see #dhcpBinding.
  static #ownerEvidence (ip, src, flags) {
    const srcMacRank = RULES.macSourceRank.srcMac ?? 0;
    const strong = [];
    const weak = [];
    const add = (list, value, source) => {
      if (!value) return;
      const v = String(value).toLowerCase();
      if (!list.some(m => m.value === v)) list.push({ value: v, source });
    };
    const arpIps = toArray(src?.arp?.ip);
    if (arpIps.length === 1 && arpIps[0] === ip) {
      for (const m of toArray(src.arp.mac)) add(strong, m, 'arp');
    }
    const binding = FeatherprintClassify.#dhcpBinding(ip, src, flags);
    if (binding) {
      for (const m of toArray(src.dhcp.mac)) add(binding.weak ? weak : strong, m, 'dhcp');
    }
    return {
      strong: strong.filter(m => (RULES.macSourceRank[m.source] ?? 0) > srcMacRank),
      weak
    };
  }

  // --------------------------------------------------------------------------
  // Whose an mDNS answer is. An SRV's target host, or the host of the
  // instance a PTR names, resolves through the A/AAAA answers beside it, and
  // the answer is the IP's when the host resolves to it. Otherwise, as when
  // the answers only give the host an address of the other family, only an
  // answer sent to the mDNS group is the sender's own, one in a unicast
  // session may have come from either side.
  static #mdnsOwner (ip, src, answers) {
    const v6 = ip.includes(':');
    const hostIps = new Map();
    const instanceHosts = new Map();
    for (const a of answers) {
      if (typeof a?.name !== 'string') continue;
      const rrname = a.name.toLowerCase();
      if (a.ip) {
        if (String(a.ip).includes(':') !== v6) continue;
        if (!hostIps.has(rrname)) hostIps.set(rrname, new Set());
        hostIps.get(rrname).add(a.ip);
      } else if (a.type === 'SRV' && typeof a.srv === 'string') {
        instanceHosts.set(rrname, a.srv.toLowerCase());
      }
    }
    const multicastSender = src?.source?.ip === ip &&
      toArray(src?.destination?.ip).some(d => MDNS_GROUPS.has(String(d).toLowerCase()));
    return ({ host, instance } = {}) => {
      if (instance !== undefined) host = typeof instance === 'string' ? instanceHosts.get(instance.toLowerCase()) : undefined;
      const ips = typeof host === 'string' ? hostIps.get(host.toLowerCase()) : undefined;
      return ips ? ips.has(ip) : multicastSender;
    };
  }

  // --------------------------------------------------------------------------
  // Walk a session _source extracting per-protocol signals for one IP.
  // `flags` is the resolved policy flag bag for this IP.
  static #extractFromSession (ip, src, signals, flags) {
    const ts = toMs(src.lastPacket) || toMs(src.firstPacket);
    const protocols = toArray(src.protocol);

    // ARP: source.ip == arp.ip (we populated both for replies in capture/parsers/arp.c).
    // A session about a single IP may still carry several sender MACs (re-announcements
    // with a changed MAC merge into one session) -- every one is an observation.
    // Multi-IP arp sessions (merged request+reply) can't be attributed, skip those.
    const arpIps = toArray(src?.arp?.ip);
    const arpMacs = toArray(src?.arp?.mac);
    if (arpIps.length === 1 && arpIps[0] === ip) {
      for (const m of arpMacs) {
        signals.macs.push({ value: m, source: 'arp', ts });
      }
    }

    // DHCP: #dhcpBinding says when a session's DHCP traffic is about this IP.
    if (FeatherprintClassify.#dhcpBinding(ip, src, flags)) {
      for (const h of toArray(src.dhcp.host)) {
        signals.names.push({ name: h, source: 'dhcp', ts });
      }
      for (const m of toArray(src.dhcp.mac)) {
        signals.macs.push({ value: m, source: 'dhcp', ts });
      }
      if (src.dhcp.classId) {
        signals.dhcp.vendorClass = firstOf(src.dhcp.classId);
      }
      if (src.dhcp.paramReqList) {
        signals.dhcp.paramReqList = firstOf(src.dhcp.paramReqList);
      }
    }

    const answers = dnsAnswers(src);

    // DNS A/AAAA answers (mDNS rides the same parser): bind answer.name to
    // answer.ip regardless of who asked.
    for (const a of answers) {
      if (a?.ip === ip && a?.name) {
        signals.names.push({ name: a.name, source: 'dns', ts, ttl: clampTtl(a.ttl) });
      }
    }

    // mDNS/DNS-SD service discovery: PTR answers on "_x._tcp" names and SRV
    // answers on instance names describe the answering device's services.
    // A unicast question and its answer are one session whose source is
    // whoever spoke first, often the asker, so the answers themselves say
    // whose they are, see #mdnsOwner.
    if (protocols.includes('mdns')) {
      const owner = FeatherprintClassify.#mdnsOwner(ip, src, answers);
      for (const a of answers) {
        if (typeof a?.name !== 'string') continue;
        if (a.type === 'PTR' && a.name[0] === '_') {
          // For "_services._dns-sd._udp" enumeration answers the rdata is the
          // advertised service type; otherwise the rrname is the type itself
          // and the rdata the instance offering it.
          const enumeration = a.name.startsWith('_services._dns-sd._udp');
          if (!owner(enumeration ? undefined : { instance: a.ptr })) continue;
          const raw = (enumeration && a.ptr) ? a.ptr : a.name;
          const type = normalizeServiceType(raw);
          signals.services.push({ type, proto: serviceProto(type), ts });
        } else if (a.type === 'SRV') {
          if (!owner({ host: a.srv })) continue;
          const type = serviceTypeFromInstance(a.name);
          if (type) {
            signals.services.push({ type, proto: serviceProto(type), port: a.port, ts });
          }
          if (a.srv) { // SRV target is the device's hostname
            signals.names.push({ name: a.srv, source: 'mdns', ts, ttl: clampTtl(a.ttl) });
          }
        }
      }
    }

    // NBNS: a response or registration names the address its names belong
    // to, a node status answer has none and comes from whoever was asked,
    // which needn't be source.ip
    if (toArray(src?.nbns?.ip).includes(ip)) {
      for (const n of toArray(src?.nbns?.host)) {
        signals.names.push({ name: n, source: 'nbns', ts });
      }
    }

    // SSDP is announced by source.ip.
    if (src?.source?.ip === ip) {
      for (const u of toArray(src?.ssdp?.usn)) {
        signals.names.push({ name: u, source: 'ssdp', ts });
        signals.ssdp.usn.add(u);
      }
      for (const s of toArray(src?.ssdp?.server)) {
        signals.names.push({ name: s, source: 'ssdp-server', ts });
        signals.ssdp.server.add(s);
      }
      for (const n of toArray(src?.ssdp?.nt)) {
        signals.ssdp.nt.add(n);
        if (typeof n === 'string' && n.startsWith('urn:')) { // UPnP device/service type URNs
          signals.services.push({ type: n, proto: 'ssdp', ts });
        }
      }
      for (const s of toArray(src?.ssdp?.st)) {
        signals.ssdp.st.add(s);
      }
      for (const l of toArray(src?.ssdp?.location)) {
        signals.ssdp.location.add(l);
      }

      // Fallback MAC source: source.mac on a session originated by this IP.
      for (const m of toArray(src?.source?.mac)) {
        signals.macs.push({ value: m, source: 'srcMac', ts });
      }
    }
  }

  // --------------------------------------------------------------------------
  static #dedupNames (names) {
    // Collapse on (name, source). Keep earliest firstSeen, latest lastSeen.
    // Entries carried over from a previous record already have firstSeen/
    // lastSeen; freshly-observed signals only have ts -- fall back to it so a
    // reprocessing window never ratchets a stored firstSeen forward.
    const seen = new Map();
    for (const n of names) {
      if (!n.name || typeof n.name !== 'string') continue;
      const k = `${n.name}|${n.source}`;
      const first = n.firstSeen ?? n.ts;
      const last = n.lastSeen ?? n.ts;
      const cur = seen.get(k);
      if (!cur) {
        seen.set(k, { name: n.name, source: n.source, firstSeen: first, lastSeen: last, ttl: n.ttl });
      } else {
        if (first < cur.firstSeen) cur.firstSeen = first;
        if (last > cur.lastSeen) cur.lastSeen = last;
        if (n.ttl !== undefined) cur.ttl = n.ttl;
      }
    }
    const generated = (n) => GENERATED_NAME.test(n.name) ? 1 : 0;
    return Array.from(seen.values())
      .sort((a, b) => generated(a) - generated(b) || b.lastSeen - a.lastSeen)
      .slice(0, MAX_NAMES);
  }

  static #dedupServices (services) {
    const seen = new Map();
    for (const s of services) {
      const k = `${s.type ?? ''}|${s.proto}|${s.port ?? ''}`;
      const first = s.firstSeen ?? s.ts;
      const last = s.lastSeen ?? s.ts;
      const cur = seen.get(k);
      if (!cur) {
        seen.set(k, { ...s, firstSeen: first, lastSeen: last });
      } else {
        if (first < cur.firstSeen) cur.firstSeen = first;
        if (last > cur.lastSeen) cur.lastSeen = last;
      }
    }
    const out = Array.from(seen.values());
    // A PTR sighting records the type without a port; drop it once an SRV
    // sighting supplies the ported entry for the same type+proto.
    const ported = new Set(out.filter(s => s.port !== undefined).map(s => `${s.type ?? ''}|${s.proto}`));
    const deduped = out.filter(s => s.port !== undefined || !ported.has(`${s.type ?? ''}|${s.proto}`));
    return deduped.sort((a, b) => b.lastSeen - a.lastSeen).slice(0, MAX_SERVICES);
  }

  // Merge previous + newly observed SSDP attributes; Sets in, arrays out.
  static #mergeSsdp (previous, sets) {
    const out = {};
    for (const key of ['server', 'usn', 'nt', 'st', 'location']) {
      const merged = new Set([...(previous?.[key] ?? []), ...(sets?.[key] ?? [])]);
      if (merged.size) out[key] = Array.from(merged).slice(-20);
    }
    return Object.keys(out).length ? out : undefined;
  }

  // --------------------------------------------------------------------------
  // IPs get reassigned, so a window can hold traffic from more than one device.
  // Walk the sessions newest first. Per source (see #ownerEvidence), the newest
  // MAC is the owner's: ARP and DHCP can disagree for one device (a bridge
  // doing MAC NAT, proxy ARP), so a MAC is only compared with the owner's MAC
  // from the same source. The first older session showing only another MAC
  // from a source is where the IP last belonged to another device: it and
  // everything older are dropped. If that MAC was taken as the owner's from
  // another source, it was the earlier device's there too, so the cut moves up
  // to where it was first seen.
  //
  // ARP sessions are keyed by IP, so one session can hold the MACs of two
  // devices that answered close together, in no particular order. A session
  // also holding the owner's MAC is a clash (an ARP spoof, an IP conflict),
  // not a handover: the other MAC is reported and the walk goes on. When such
  // a session is the newest from its source, the owner is the MAC the next
  // older session from that source doesn't show.
  //
  // Sessions whose only tie to the IP is a weak dhcp binding from a MAC that
  // isn't an owner's are dropped too, their hostname and vendor class aren't
  // the owner's. Only the MACs are read, classifyIp does the rest.
  //
  // Returns { sessions, owners, previousOwner, conflictOwner }: owners a Set of
  // the owner's MACs (null if no session identifies one); previousOwner the
  // earlier device's { mac, source, lastSeen } (lastSeen: the latest it was
  // surely still answering), null when the whole window belongs to one device;
  // conflictOwner a MAC that answered alongside the owner's, { mac, source,
  // firstSeen, lastSeen } of the session they shared, or null.
  static newestOwner (ip, sessions, flags) {
    const firstTs = (s) => { const src = s._source ?? s; return toMs(src.firstPacket) || toMs(src.lastPacket); };
    const lastTs = (s) => { const src = s._source ?? s; return toMs(src.lastPacket) || toMs(src.firstPacket); };
    const sorted = [...sessions].sort((a, b) => lastTs(b) - lastTs(a));
    const evidence = sorted.map(s => FeatherprintClassify.#ownerEvidence(ip, s._source ?? s, flags));

    const owners = new Map(); // source -> { value, at }
    let conflict = null;
    let handover = null;
    let cut = sorted.length;
    for (let n = 0; n < sorted.length && !handover; n++) {
      const bySource = new Map();
      for (const m of evidence[n].strong) {
        if (!bySource.has(m.source)) bySource.set(m.source, []);
        bySource.get(m.source).push(m.value);
      }
      for (const [source, macs] of bySource) {
        const own = owners.get(source);
        if (!own) {
          let value = macs[0];
          if (macs.length > 1) {
            const older = evidence.slice(n + 1).find(e => e.strong.some(m => m.source === source));
            value = macs.find(v => !older?.strong.some(o => o.source === source && o.value === v)) ?? macs[macs.length - 1];
          }
          owners.set(source, { value, at: n });
          const clash = macs.find(v => v !== value);
          if (clash && !conflict) conflict = { mac: clash, source, firstSeen: firstTs(sorted[n]), lastSeen: lastTs(sorted[n]), at: n };
          continue;
        }
        const other = macs.find(v => v !== own.value);
        if (!other) continue;
        if (macs.includes(own.value)) {
          if (!conflict) conflict = { mac: other, source, firstSeen: firstTs(sorted[n]), lastSeen: lastTs(sorted[n]), at: n };
          continue;
        }
        cut = n;
        for (const [s2, o2] of owners) {
          if (s2 !== source && o2.value === other) {
            cut = Math.min(cut, o2.at);
            owners.delete(s2);
          }
        }
        // A newer clash with the same MAC shows it was still answering then
        let lastSeen = lastTs(sorted[n]);
        if (conflict?.mac === other) lastSeen = Math.max(lastSeen, conflict.firstSeen);
        handover = { mac: other, source, lastSeen };
        break;
      }
    }

    const ownerMacs = new Set([...owners.values()].map(o => o.value));
    const kept = sorted.slice(0, cut).filter((s, n) => {
      const { strong, weak } = evidence[n];
      return ownerMacs.size === 0 || strong.length > 0 || weak.length === 0 || weak.some(m => ownerMacs.has(m.value));
    });
    let conflictOwner = null;
    if (conflict && conflict.at < cut && conflict.mac !== handover?.mac && !ownerMacs.has(conflict.mac)) {
      conflictOwner = { mac: conflict.mac, source: conflict.source, firstSeen: conflict.firstSeen, lastSeen: conflict.lastSeen };
    }
    return { sessions: kept, owners: ownerMacs.size ? ownerMacs : null, previousOwner: handover, conflictOwner };
  }

  // --------------------------------------------------------------------------
  // ownerMacs (lookup): the owner's MACs newestOwner found, so a session
  // holding another device's MAC too can't make that the device's MAC.
  static #emptySignals () {
    return {
      macs: [],
      names: [],
      services: [],
      dhcp: {},
      ssdp: { server: new Set(), usn: new Set(), nt: new Set(), st: new Set(), location: new Set() }
    };
  }

  // --------------------------------------------------------------------------
  // The newest session that shows an event's new value, so the event's
  // detection points at the traffic behind it. An event about the whole
  // record (newIp, changeDevice), or one whose value no session shows, gets
  // the newest session. undefined when there are no sessions.
  static evidenceSession (ip, sessions, ev, flags) {
    const lastTs = (s) => { const src = s._source ?? s; return src.lastPacket || src.firstPacket || 0; };
    const sorted = [...sessions].sort((a, b) => lastTs(b) - lastTs(a));
    const after = ev.after ?? {};
    const same = (a, b) => typeof a === 'string' && typeof b === 'string' && a.toLowerCase() === b.toLowerCase();
    let shows;
    switch (ev.kind) {
    case 'newMac':
    case 'changeMac':
      shows = (sig) => sig.macs.some(m => same(m.value, after.value));
      break;
    case 'changeIp':
      shows = (sig) => sig.macs.some(m => same(m.value, after.mac));
      break;
    case 'newName':
    case 'changeName':
      shows = (sig) => sig.names.some(n => n.source === after.source && same(n.name, after.name));
      break;
    case 'newService':
      shows = (sig) => sig.services.some(sv => (sv.type ?? '') === (after.type ?? '') && sv.proto === after.proto);
      break;
    }
    if (shows) {
      for (const sess of sorted) {
        const signals = FeatherprintClassify.#emptySignals();
        FeatherprintClassify.#extractFromSession(ip, sess._source ?? sess, signals, flags);
        if (shows(signals)) return sess;
      }
    }
    return sorted[0];
  }

  // --------------------------------------------------------------------------
  // Records saved before version 2 credited the mDNS and NetBIOS answers in
  // a session to its source, often the asker, not the device that answered.
  // An mDNS name stays when the record's DNS answers resolve it to this IP,
  // a NetBIOS one when it's the first label of a DHCP or DNS name, and only
  // SSDP services stay. What goes is kept in retired, so relearning it isn't
  // reported as new, nor is a return to the old classification.
  static upgradeRecord (record) {
    if (!record || (record.signalsVersion ?? 1) >= SIGNALS_VERSION) return record;
    const lower = (s) => String(s).toLowerCase();
    const names = record.names ?? [];
    const services = record.services ?? [];
    const dnsNames = new Set(names.filter(n => n.source === 'dns').map(n => lower(n.name)));
    const hostLabels = new Set(names.filter(n => n.source === 'dns' || n.source === 'dhcp').map(n => lower(n.name).split('.')[0]));
    const keep = (n) => {
      if (n.source === 'mdns') return dnsNames.has(lower(n.name));
      if (n.source === 'nbns') return hostLabels.has(lower(n.name));
      return true;
    };
    const upgraded = {
      ...record,
      signalsVersion: SIGNALS_VERSION,
      names: names.filter(keep),
      services: services.filter(s => s.proto === 'ssdp'),
      retired: {
        names: [...new Set(names.filter(n => !keep(n)).map(n => n.name))],
        services: [...new Set(services.filter(s => s.proto !== 'ssdp').map(serviceKey))],
        classification: record.classification
      }
    };
    upgraded.classification = FeatherprintClassify.classifyDevice(upgraded);
    return upgraded;
  }

  // retired, less what the record has learned again
  static #carryRetired (retired, record) {
    if (!retired) return undefined;
    const names = new Set(record.names.map(n => n.name));
    const services = new Set(record.services.map(serviceKey));
    return {
      names: retired.names?.filter(n => !names.has(n)) ?? [],
      services: retired.services?.filter(s => !services.has(s)) ?? [],
      classification: retired.classification
    };
  }

  // --------------------------------------------------------------------------
  static classifyIp (ip, sessions, previous, flags, ownerMacs = null) {
    const signals = FeatherprintClassify.#emptySignals();

    let firstSeen = previous?.firstSeen ?? Number.MAX_SAFE_INTEGER;
    let lastSeen = previous?.lastSeen ?? 0;

    for (const sess of sessions) {
      const src = sess._source ?? sess;
      const first = toMs(src.firstPacket);
      const last = toMs(src.lastPacket);
      if (first && first < firstSeen) firstSeen = first;
      if (last && last > lastSeen) lastSeen = last;
      FeatherprintClassify.#extractFromSession(ip, src, signals, flags);
    }

    if (firstSeen === Number.MAX_SAFE_INTEGER) firstSeen = lastSeen || Date.now();
    if (lastSeen === 0) lastSeen = firstSeen;

    // Best MAC by source rank, then recency.
    const srcMacRank = RULES.macSourceRank.srcMac ?? 0;
    let bestMac = null;
    for (const m of signals.macs) {
      if (!m.value || typeof m.value !== 'string') continue;
      const candidate = { value: m.value.toLowerCase(), source: m.source, ts: m.ts };
      if (ownerMacs && !ownerMacs.has(candidate.value) && (RULES.macSourceRank[candidate.source] ?? 0) > srcMacRank) continue;
      bestMac = FeatherprintClassify.#pickBetterMac(bestMac, candidate);
    }
    // Cross-window guard: a lower-ranked source (e.g. srcMac picking up the
    // gateway MAC on routed traffic) never displaces a higher-ranked stored
    // MAC -- without this a window with only routed sessions would fire a
    // bogus changeMac.
    if (bestMac && previous?.mac?.value && bestMac.value !== previous.mac.value &&
        (RULES.macSourceRank[bestMac.source] ?? 0) < (RULES.macSourceRank[previous.mac.source] ?? 0)) {
      bestMac = null;
    }
    let macHistory = previous?.mac?.history ?? [];
    if (bestMac && !macHistory.some(h => h.mac === bestMac.value)) {
      macHistory.push({ mac: bestMac.value, ts: bestMac.ts, source: bestMac.source });
      if (macHistory.length > historyLimit) macHistory = macHistory.slice(-historyLimit);
    }

    const prevFirst = previous?.firstSeen;
    const record = {
      ip,
      firstSeen: prevFirst ? Math.min(prevFirst, firstSeen) : firstSeen,
      lastSeen,
      mac: bestMac
        ? {
          value: bestMac.value,
          source: bestMac.source,
          // First sighting of THIS mac, not macHistory[0] (the oldest mac ever,
          // a different value once the binding has changed).
          firstSeen: macHistory.find(h => h.mac === bestMac.value)?.ts ?? bestMac.ts,
          lastSeen: bestMac.ts,
          history: macHistory
        }
        : (previous?.mac ?? null),
      names: FeatherprintClassify.#dedupNames([
        ...(previous?.names ?? []),
        ...signals.names
      ]),
      services: FeatherprintClassify.#dedupServices([
        ...(previous?.services ?? []),
        ...signals.services
      ]),
      dhcp: Object.keys(signals.dhcp).length
        ? { ...previous?.dhcp, ...signals.dhcp }
        : previous?.dhcp,
      ssdp: FeatherprintClassify.#mergeSsdp(previous?.ssdp, signals.ssdp),
      signalsVersion: SIGNALS_VERSION
    };
    const retired = FeatherprintClassify.#carryRetired(previous?.retired, record);
    if (retired) record.retired = retired;

    record.classification = FeatherprintClassify.classifyDevice(record);
    return record;
  }
}

// ============================================================================
// Engine
// ============================================================================

class FeatherprintAPIs {
  static #internals = null;

  // db.pl schema version that creates the featherprint indices. Below this the
  // monitor stays idle rather than letting a write auto-create an unmapped
  // index; lookup is unaffected (it never touches these indices).
  static DB_VERSION = 89;

  // Cached for 10s inside Db, so an upgrade takes effect without a restart.
  // undefined means "couldn't tell", which callers treat as too old.
  static async dbVersion () {
    try {
      return await Db.clusterSchemaVersion();
    } catch {
      return undefined;
    }
  }

  // --------------------------------------------------------------------------
  // Constants
  // --------------------------------------------------------------------------

  // Recognised flag names. Anything else is rejected with a warning.
  // `dhcp` (default true) gates DHCP-derived signal collection per subnet;
  // `ignore` drops the subnet from monitoring entirely.
  static KNOWN_FLAGS = new Set([
    'alertOnNewIp',
    'alertOnNewMac',
    'alertOnChangeMac',
    'alertOnChangeIp',
    'alertOnNewName',
    'alertOnChangeName',
    'alertOnNewService',
    'alertOnChangeDevice',
    'dhcp',
    'ignore'
  ]);

  // alertAll is shorthand for every alert* flag.
  static ALERT_FLAGS = [
    'alertOnNewIp',
    'alertOnNewMac',
    'alertOnChangeMac',
    'alertOnChangeIp',
    'alertOnNewName',
    'alertOnChangeName',
    'alertOnNewService',
    'alertOnChangeDevice'
  ];

  // Event kind -> alert flag name.
  static EVENT_KIND_TO_FLAG = Object.freeze({
    newIp: 'alertOnNewIp',
    newMac: 'alertOnNewMac',
    changeMac: 'alertOnChangeMac',
    changeIp: 'alertOnChangeIp',
    newName: 'alertOnNewName',
    changeName: 'alertOnChangeName',
    newService: 'alertOnNewService',
    changeDevice: 'alertOnChangeDevice'
  });

  static IP_FIELDS = ['source.ip', 'destination.ip', 'arp.ip', 'dns.ip', 'dhcp.yiaddrIp', 'dhcp.requestIp'];

  // --------------------------------------------------------------------------
  // Config parsing
  // --------------------------------------------------------------------------

  static parseFlagList (str) {
    const result = {};
    if (!str || typeof str !== 'string') return result;
    for (let tok of str.split(',')) {
      tok = tok.trim();
      if (!tok) continue;
      let val = true;
      if (tok[0] === '+') {
        tok = tok.slice(1);
      } else if (tok[0] === '-') {
        val = false;
        tok = tok.slice(1);
      }
      if (tok === 'alertAll') {
        for (const f of FeatherprintAPIs.ALERT_FLAGS) result[f] = val;
        continue;
      }
      if (!FeatherprintAPIs.KNOWN_FLAGS.has(tok)) {
        console.log(`WARNING - featherprint: unknown flag "${tok}" ignored`);
        continue;
      }
      result[tok] = val;
    }
    return result;
  }

  // Minimal CIDR parser. iptrie validates the IP itself; we just split on /
  // and capture (text, ip, bits, family).
  static parseCidr (s) {
    s = String(s).trim();
    const slash = s.indexOf('/');
    const ip = slash >= 0 ? s.slice(0, slash) : s;
    // Validate the address, not just the prefix -- otherwise a typo like
    // "10.0.0/8" or "10.0.0.256/24" slips past the caller's invalid-CIDR skip
    // and throws inside iptrie.add(), hanging viewer startup (loadConfig runs
    // synchronously in premain with no catch).
    const family = net.isIP(ip);
    if (family === 0) return null;
    const maxBits = family === 6 ? 128 : 32;
    let bits;
    if (slash >= 0) {
      bits = parseInt(s.slice(slash + 1), 10);
      if (isNaN(bits) || bits < 0 || bits > maxBits) return null;
    } else {
      bits = maxBits;
    }
    return { text: s, ip, bits, family };
  }

  // Parse a positive-integer config value, falling back to dflt on a
  // missing / non-numeric / out-of-range value (min defaults to 1). Guards
  // the tick loop against a typo'd chunkSec=0/negative (spins forever) or a
  // non-numeric interval (setInterval(NaN) busy-fires).
  static #posInt (key, dflt, min = 1) {
    const n = parseInt(Config.get(key, dflt), 10);
    if (!Number.isFinite(n) || n < min) {
      if (Config.get(key, undefined) !== undefined) {
        console.log(`WARNING - featherprint: ${key} must be an integer >= ${min}; using ${dflt}`);
      }
      return dflt;
    }
    return n;
  }

  static loadConfig () {
    const intervalSec = FeatherprintAPIs.#posInt('featherprintInterval', 300, 30);
    const settings = {
      monitorEnabled: Config.get('featherprintMonitorEnabled', true),
      intervalSec,
      notifier: Config.get('featherprintNotifier', undefined),
      historyLimit: FeatherprintAPIs.#posInt('featherprintHistoryLimit', 50),
      lookupLimit: FeatherprintAPIs.#posInt('featherprintLookupLimit', 10000),
      // Safety lag: how far in the past to treat as "indexed" to avoid racing
      // ES refresh + capture's dbFlushTimeout. Mirrors cron's formula.
      safetyLagSec: FeatherprintAPIs.#posInt('featherprintSafetyLag',
        (+Config.get('dbFlushTimeout', 5)) + 60 + 20, 0),
      // Cold-start lookback in days. -1 means "all data": query min(@timestamp)
      // and start there. Combined with the empty-chunk fast-forward (chunks
      // double up to 24h on 0-session results), -1 is cheap even across years
      // of mostly-empty range.
      initialLookbackDays: FeatherprintAPIs.#posInt('featherprintInitialLookbackDays', 7, -1),
      chunkSec: FeatherprintAPIs.#posInt('featherprintChunkSec', intervalSec),
      maxChunksPerTick: FeatherprintAPIs.#posInt('featherprintMaxChunksPerTick', 12)
    };

    const defaultsSection = ArkimeConfig.getSection('featherprint-defaults') ?? {};
    const defaults = {};
    for (const k of Object.keys(defaultsSection)) {
      if (!FeatherprintAPIs.KNOWN_FLAGS.has(k)) {
        console.log(`WARNING - featherprint: unknown default flag "${k}" ignored`);
        continue;
      }
      const raw = defaultsSection[k];
      defaults[k] = raw === true || raw === 'true' || raw === '1';
    }
    for (const f of [...FeatherprintAPIs.ALERT_FLAGS, 'ignore']) {
      if (defaults[f] === undefined) defaults[f] = false;
    }
    // DHCP signal collection is on unless explicitly disabled.
    if (defaults.dhcp === undefined) defaults.dhcp = true;

    const subnetsSection = ArkimeConfig.getSection('featherprint-subnet') ?? {};
    const subnets = [];
    for (const cidrText of Object.keys(subnetsSection)) {
      const cidr = FeatherprintAPIs.parseCidr(cidrText);
      if (!cidr) {
        console.log(`WARNING - featherprint: invalid CIDR "${cidrText}" in [featherprint-subnet]`);
        continue;
      }
      const flags = FeatherprintAPIs.parseFlagList(subnetsSection[cidrText]);
      subnets.push({ cidr, flags });
    }

    const policy = new PolicyTree(defaults, subnets);
    return { settings, defaults, subnets, policy };
  }

  // --------------------------------------------------------------------------
  static initialize (options = {}) {
    initRules(); // Config is available now; load rules so featherprintRulesFiles applies
    const cfg = FeatherprintAPIs.loadConfig();
    historyLimit = cfg.settings.historyLimit;
    FeatherprintAPIs.#internals = {
      ...cfg,
      isPrimaryViewer: options.isPrimaryViewer ?? (() => false),
      timer: null,
      running: false,
      state: null,
      wasPrimary: null,
      dbVersionWarned: false
    };
    const i = FeatherprintAPIs.#internals;

    if (!i.settings.monitorEnabled) {
      console.log('featherprint: monitor disabled (featherprintMonitorEnabled=false); lookup-only mode');
      return;
    }
    if (i.subnets.length === 0) {
      console.log('featherprint: no [featherprint-subnet] entries configured; monitor will idle');
    }

    const intervalMs = Math.max(30, i.settings.intervalSec) * 1000;
    i.timer = setInterval(FeatherprintAPIs.tick, intervalMs);
    console.log(`featherprint: monitor scheduled every ${intervalMs / 1000}s ` +
      `(safetyLag=${i.settings.safetyLagSec}s, chunk=${i.settings.chunkSec}s, ` +
      `maxChunks/tick=${i.settings.maxChunksPerTick}, ` +
      `initialLookbackDays=${i.settings.initialLookbackDays}); this node ` +
      `${i.isPrimaryViewer() ? 'IS' : 'is NOT'} currently primary`);
    // Kick off an immediate first tick after a short delay so cron-leader
    // election and ES connections have a moment to settle.
    setTimeout(FeatherprintAPIs.tick, 5000);
  }

  // --------------------------------------------------------------------------
  // Load persisted monitor state. On cold start, seed lpValue at
  // (now - initialLookbackSec) and persist it so future restarts resume here.
  static async #ensureState () {
    const i = FeatherprintAPIs.#internals;
    if (i.state) return i.state;
    const nowSec = Math.floor(Date.now() / 1000);
    // getState() returns null only when the state doc is genuinely absent
    // (404); any thrown error is a transport failure. Never treat that as a
    // cold start -- reseeding would overwrite the persisted cursor and rewind
    // the monitor. Let it propagate so tick() skips this run and retries.
    let s = await FeatherprintDb.getState();
    if (s) {
      console.log(`featherprint: resumed at lpValue=${new Date(s.lpValue * 1000).toISOString()}`);
      i.state = s;
      return s;
    }

    let lp;
    let reason;
    if (i.settings.initialLookbackDays === -1) {
      // Query the oldest @timestamp across all session indices so the very
      // first tick starts at the actual beginning of the data, then the
      // chunk loop (with adaptive growth on empty chunks) walks forward.
      // Use searchSessions (not Db.search) so this hits whichever backend
      // holds sessions -- with a ClickHouse sessionsDbUrl the session data
      // is not in ES, and Db.search would throw index_not_found.
      try {
        const r = await Db.searchSessions(Db.getSessionIndices(true), {
          size: 0,
          aggs: { minTs: { min: { field: '@timestamp' } } }
        }, {});
        const minMs = r?.aggregations?.minTs?.value;
        if (minMs && Number.isFinite(minMs)) {
          lp = Math.floor(minMs / 1000) - 60;
          reason = `initialLookbackDays=-1, min(@timestamp)=${new Date(minMs).toISOString()}`;
        } else {
          reason = 'initialLookbackDays=-1 but min(@timestamp) returned no data';
        }
      } catch (e) {
        console.log('featherprint: min(@timestamp) probe failed:', e?.message || e);
      }
    }
    if (lp === undefined) {
      const days = Math.max(0, i.settings.initialLookbackDays);
      lp = nowSec - days * 24 * 60 * 60;
      reason = reason || (days === 0
        ? 'initialLookbackDays=0 (only data from now forward)'
        : `initialLookbackDays=${days}`);
    }
    s = {
      lpValue: lp,
      firstProcessedTs: lp * 1000,
      lastProcessedTs: lp * 1000,
      lastTickAt: 0,
      lastChunkSessions: 0,
      lastChunkAlerts: 0
    };
    try {
      await FeatherprintDb.saveState(s);
      console.log(`featherprint: cold start: seeding lpValue=${new Date(lp * 1000).toISOString()} (${reason})`);
    } catch (e) {
      console.log('featherprint: saveState failed on cold start:', e?.message || e);
    }
    i.state = s;
    return s;
  }

  // --------------------------------------------------------------------------
  // One scheduled poll. Idempotent and safe to re-run; only the cron-leader
  // actually queries ES. Walks in chunks (chunkSec) up to maxChunksPerTick so
  // long backfills are bounded and progress is persisted after each chunk.
  static tick () {
    return Db.asJob('featherprint', undefined, FeatherprintAPIs.#tick);
  }

  static async #tick () {
    const i = FeatherprintAPIs.#internals;
    if (!i) return;
    const isP = !!i.isPrimaryViewer();
    if (isP !== i.wasPrimary) {
      if (isP) {
        console.log('featherprint: this node is now PRIMARY; resuming monitor');
        i.state = null; // force re-read of persisted lpValue
      } else {
        console.log('featherprint: this node is no longer PRIMARY; monitor idle');
      }
      i.wasPrimary = isP;
    }
    if (!isP || i.running) return;

    const dbVersion = await FeatherprintAPIs.dbVersion();
    if (!(dbVersion >= FeatherprintAPIs.DB_VERSION)) {
      if (i.dbVersionWarned !== dbVersion) {
        i.dbVersionWarned = dbVersion;
        console.log(`featherprint: monitor idle, database version ${dbVersion ?? 'unknown'} < ` +
          `${FeatherprintAPIs.DB_VERSION}; run 'db/db.pl <host:port> upgrade'`);
      }
      return;
    }
    i.dbVersionWarned = false;

    i.running = true;
    try {
      const state = await FeatherprintAPIs.#ensureState();
      const settings = i.settings;
      const nowSec = Math.floor(Date.now() / 1000);
      // Apply safety lag so ES has time to refresh + capture flush.
      const endSec = nowSec - settings.safetyLagSec;
      if (endSec <= state.lpValue) return;

      let remaining = settings.maxChunksPerTick;
      let totalDevices = 0;
      let totalAlerts = 0;
      let totalSessions = 0;
      let currentChunkSec = settings.chunkSec;
      // Empty chunks fast-forward through sparse / cold-start backfill by
      // doubling. Grown chunks that later hit a dense region are made safe by
      // the truncation retry below, so the cap only needs to bound a single
      // empty probe; 1yr keeps the fast-forward logarithmic (a decade of empty
      // range is ~a few dozen probes, not thousands).
      const maxChunkSec = 365 * 24 * 60 * 60;
      const minChunkSec = Math.max(1, Math.min(settings.chunkSec, 60));
      // Hard cap on chunks (empty + non-empty) per tick so a huge empty range
      // or a pathological retry loop can't issue an unbounded number of ES
      // queries in one tick -- progress is persisted, the next tick resumes.
      let iterations = 0;
      const maxIterations = Math.max(settings.maxChunksPerTick, 500);

      while (remaining > 0 && state.lpValue < endSec && iterations < maxIterations) {
        iterations++;
        const chunkEnd = Math.min(state.lpValue + currentChunkSec, endSec);
        const startMs = state.lpValue * 1000;
        const endMs = chunkEnd * 1000;
        let result;
        // A window that fails every time would stop the monitor for good. After a few ticks leave out the
        // devices that fail, as long as the db still saves the state, so it isn't the db that is down.
        if (i.failing?.lpValue !== state.lpValue) { i.failing = { lpValue: state.lpValue, count: 0 }; }
        const skipFailed = i.failing.count >= 5 ? () => FeatherprintDb.saveState(state) : undefined;
        try {
          result = await FeatherprintAPIs.aggregate({
            timeRange: { start: startMs, end: endMs },
            mode: 'persist',
            notify: true,
            skipFailed
          });
        } catch (e) {
          i.failing.count++;
          console.log('featherprint: tick chunk error:', e?.message || e);
          break;
        }

        // Truncated scan: the window held more than featherprintLookupLimit
        // sessions. Don't advance past the unexamined ones -- halve and retry
        // the same start with a narrower window. Only give up (and advance,
        // with a warning) once the window is already at the floor.
        if (result.truncated && currentChunkSec > minChunkSec) {
          currentChunkSec = Math.max(minChunkSec, Math.floor(currentChunkSec / 2));
          continue;
        }
        if (result.truncated) {
          console.log(`WARNING - featherprint: >${settings.lookupLimit} sessions in a ${minChunkSec}s window; ` +
            'some sessions were not examined (raise featherprintLookupLimit)');
        }

        totalDevices += result.devicesTouched;
        totalAlerts += result.alerts;
        totalSessions += result.sessionsScanned;

        state.lpValue = chunkEnd;
        state.lastProcessedTs = endMs;
        state.lastTickAt = Date.now();
        state.lastChunkSessions = result.sessionsScanned;
        state.lastChunkAlerts = result.alerts;
        try {
          await FeatherprintDb.saveState(state);
        } catch (e) {
          console.log('featherprint: saveState failed:', e?.message || e);
        }

        if (result.sessionsScanned === 0) {
          // Empty chunk: don't burn a work-budget slot, grow the next window.
          currentChunkSec = Math.min(currentChunkSec * 2, maxChunkSec);
        } else {
          remaining--;
          currentChunkSec = settings.chunkSec;
        }
      }
      console.log(`featherprint: tick totals: ${totalDevices} devices, ` +
        `${totalAlerts} alerts, ${totalSessions} sessions`);
    } catch (e) {
      console.log('featherprint: tick error:', e?.message || e);
    } finally {
      i.running = false;
    }
  }

  // --------------------------------------------------------------------------
  // Core engine -- shared by monitor (persist+notify), lookup (transient),
  // and backfill (persist no notify).
  //
  //   aggregate({timeRange:{start,end}, ipFilter?, policy?, mode, notify, user}) ->
  //     { devices:[record...], devicesTouched, alerts, sessionsScanned, elapsedMs }
  //
  //   mode: 'persist' | 'transient'
  //   newestOwner: (on-demand lookup) fetch the newest sessions first and keep
  //         only those since the IP last belonged to another device, see
  //         FeatherprintClassify.newestOwner. The record gets previousOwner
  //         and conflictOwner.
  //   user: when set (on-demand lookup), the caller's forced expression is
  //         ANDed into the session query so a user restricted by an admin
  //         `user.expression` cannot read session data outside their scope.
  //         The background monitor passes no user (it is scoped by the admin's
  //         [featherprint-subnet] config instead).
  //   skipFailed: when set an IP that fails is logged and left out, unless this
  //         async check throws too.
  static async aggregate ({ timeRange, ipFilter, policy, mode = 'transient', notify = false, timeField = '@timestamp', newestOwner = false, user, skipFailed } = {}) {
    const i = FeatherprintAPIs.#internals;
    if (!i) throw new Error('featherprint not initialized');
    const t0 = Date.now();
    const effectivePolicy = policy ?? i.policy;

    const query = FeatherprintAPIs.#buildEsQuery({ timeRange, ipFilter, policy: effectivePolicy, timeField });
    // The lookup limit then drops the oldest sessions, not arbitrary ones
    if (query && newestOwner) query.sort = [{ lastPacket: { order: 'desc' } }];
    if (!query) {
      return { devices: [], devicesTouched: 0, alerts: 0, sessionsScanned: 0, elapsedMs: Date.now() - t0 };
    }
    await FeatherprintAPIs.#applyUserExpression(query.query.bool.must, user);

    const sessions = await FeatherprintAPIs.#scrollSessions(query, i.settings.lookupLimit);

    // Bucket sessions by IP. Each session may contribute to multiple IPs
    // (source.ip, destination.ip, arp.ip, dns.answers[*].ip) -- fan out only
    // for in-scope IPs.
    const byIp = new Map();
    for (const sess of sessions) {
      const src = sess._source ?? sess;
      for (const ip of FeatherprintAPIs.#relevantIpsForSession(src, effectivePolicy, ipFilter)) {
        if (!byIp.has(ip)) byIp.set(ip, []);
        byIp.get(ip).push(sess);
      }
    }

    const out = [];
    let alerts = 0;
    const doIp = async (ip, allSessions) => {
      const previous = mode === 'persist' ? FeatherprintClassify.upgradeRecord(await FeatherprintDb.getIp(ip)) : null;
      const { flags } = effectivePolicy.lookup(ip);
      let ipSessions = allSessions;
      let owners = null;
      let previousOwner = null;
      let conflictOwner = null;
      if (newestOwner) {
        ({ sessions: ipSessions, owners, previousOwner, conflictOwner } = FeatherprintClassify.newestOwner(ip, allSessions, flags));
      }
      const record = FeatherprintClassify.classifyIp(ip, ipSessions, previous, flags, owners);
      if (previousOwner) record.previousOwner = previousOwner;
      if (conflictOwner) record.conflictOwner = conflictOwner;

      if (mode === 'persist') {
        const events = FeatherprintAPIs.#diffEvents(previous, record);
        if (events.length === 0 && previous) {
          record.lastSeen = Math.max(previous.lastSeen ?? 0, record.lastSeen);
        }
        await FeatherprintDb.upsertDevice(record);
        const macEvents = await FeatherprintAPIs.#trackMacForIp(ip, record, record.lastSeen);
        for (const ev of macEvents) events.push(ev);
        // Each event alerts right after its history is written, a re-run of
        // a window finds that history there and doesn't notify again
        const alerting = notify ? await FeatherprintAPIs.#alerting(ip, events, effectivePolicy) : undefined;
        for (const ev of events) {
          const { created } = await FeatherprintDb.appendHistory({
            ip, kind: ev.kind, ts: record.lastSeen, before: ev.before, after: ev.after
          });
          if (alerting) {
            alerts += await FeatherprintAPIs.#alertEvent(alerting, ev, created, record.lastSeen, ipSessions);
          }
        }
      }
      out.push(record);
    };
    for (const [ip, allSessions] of byIp.entries()) {
      try {
        await doIp(ip, allSessions);
      } catch (e) {
        if (!skipFailed) { throw e; }
        await skipFailed();
        console.log(`WARNING - featherprint: skipping ${ip} for this window, it keeps failing:`, e?.message || e);
      }
    }

    return {
      devices: out,
      devicesTouched: out.length,
      alerts,
      sessionsScanned: sessions.length,
      // The scan hit featherprintLookupLimit -- some sessions in this window
      // were not examined. The monitor uses this to narrow-and-retry instead
      // of advancing the cursor past unexamined data.
      truncated: sessions.length >= i.settings.lookupLimit,
      elapsedMs: Date.now() - t0
    };
  }

  // --------------------------------------------------------------------------
  // Direct-IP lookup: convenience wrapper around aggregate. Used by
  // GET /api/featherprint/lookup. `user` (the requesting user) scopes the
  // underlying session query to the user's forced expression + time limit.
  // Throws an Error whose .timeLimit is set when the window is too wide.
  static async lookup (ip, { start, stop, user } = {}) {
    const i = FeatherprintAPIs.#internals;
    const now = Date.now();
    const range = { start: start ?? (now - 24 * 60 * 60 * 1000), end: stop ?? now };
    const limit = user?.getTimeLimit?.();
    const tlErr = FeatherprintAPIs.#timeLimitError(limit, range.start, range.end);
    if (tlErr) {
      const e = new Error(tlErr);
      e.timeLimit = limit;
      throw e;
    }
    // Lookup overrides subnet policy -- operator typed the IP explicitly.
    // parseCidr with no /bits applies the full host mask (v4 and v6).
    const lookupPolicy = new PolicyTree(i.defaults, [
      { cidr: FeatherprintAPIs.parseCidr(ip), flags: {} }
    ]);
    const r = await FeatherprintAPIs.aggregate({
      timeRange: range,
      ipFilter: [ip],
      policy: lookupPolicy,
      mode: 'transient',
      timeField: 'lastPacket',
      newestOwner: true,
      user
    });
    return r.devices[0] || { ip, notFound: true };
  }

  // --------------------------------------------------------------------------
  // Admin: resolved policy snapshot for UI inspection.
  static getResolvedConfig () {
    const i = FeatherprintAPIs.#internals;
    if (!i) return null;
    return {
      settings: i.settings,
      defaults: i.defaults,
      subnets: i.subnets.map(s => ({ cidr: s.cidr.text, flags: s.flags }))
    };
  }

  // --------------------------------------------------------------------------
  // Admin: force an immediate tick. Re-entrancy guard in tick() prevents a
  // duplicate scan if one is already in flight.
  static async runTickNow () {
    const i = FeatherprintAPIs.#internals;
    if (!i) throw new Error('featherprint not initialized');
    if (!i.settings.monitorEnabled) return { triggered: false, monitorDisabled: true };
    if (!i.isPrimaryViewer()) return { triggered: false, notPrimary: true };
    if (i.running) return { triggered: false, alreadyRunning: true };
    if (!((await FeatherprintAPIs.dbVersion()) >= FeatherprintAPIs.DB_VERSION)) {
      return { triggered: false, dbUpgradeNeeded: true, requiredDbVersion: FeatherprintAPIs.DB_VERSION };
    }
    await FeatherprintAPIs.tick();
    return { triggered: true };
  }

  // --------------------------------------------------------------------------
  // Regression tests: drain everything synchronously. Bypasses primary/lag
  // checks, runs ticks back-to-back with a large per-tick budget and no
  // safety lag until lpValue catches up to now. Returns totals. replayFrom
  // (seconds) first moves the cursor back, the way a lost saveState would.
  static async processAll ({ replayFrom } = {}) {
    const i = FeatherprintAPIs.#internals;
    if (!i) throw new Error('featherprint not initialized');
    while (i.running) {
      await new Promise(r => setTimeout(r, 50));
    }
    if (replayFrom !== undefined) {
      (await FeatherprintAPIs.#ensureState()).lpValue = replayFrom;
    }
    const saved = {
      safetyLagSec: i.settings.safetyLagSec,
      maxChunksPerTick: i.settings.maxChunksPerTick,
      monitorEnabled: i.settings.monitorEnabled,
      isPrimaryViewer: i.isPrimaryViewer
    };
    i.settings.safetyLagSec = 0;
    i.settings.maxChunksPerTick = 1000000;
    i.settings.monitorEnabled = true;
    i.isPrimaryViewer = () => true;
    let iterations = 0;
    try {
      while (iterations < 20) {
        iterations++;
        const before = i.state ? i.state.lpValue : 0;
        await FeatherprintAPIs.tick();
        const after = i.state ? i.state.lpValue : 0;
        if (after <= before) break;
      }
    } finally {
      i.settings.safetyLagSec = saved.safetyLagSec;
      i.settings.maxChunksPerTick = saved.maxChunksPerTick;
      i.settings.monitorEnabled = saved.monitorEnabled;
      i.isPrimaryViewer = saved.isPrimaryViewer;
    }
    return { iterations, lpValue: i.state?.lpValue };
  }

  // ==========================================================================
  // Internals
  // ==========================================================================

  static #buildEsQuery ({ timeRange, ipFilter, policy, timeField = '@timestamp' }) {
    const must = [{
      range: { [timeField]: { gte: timeRange.start, lt: timeRange.end } }
    }];

    if (Array.isArray(ipFilter) && ipFilter.length) {
      const ipShould = [];
      for (const ip of ipFilter) {
        for (const f of FeatherprintAPIs.IP_FIELDS) ipShould.push({ term: { [f]: ip } });
      }
      must.push({ bool: { should: ipShould, minimum_should_match: 1 } });
    } else {
      const subnetFilter = policy.compileEsFilter(FeatherprintAPIs.IP_FIELDS);
      if (!subnetFilter) return null;
      must.push(subnetFilter);
    }

    // Limit to sessions that carry featherprint-relevant signals. The mdns
    // protocol term matters: PTR/SRV-only service announcements have no
    // dns.ip, so an exists clause alone would skip them.
    must.push({
      bool: {
        should: [
          { exists: { field: 'arp.mac' } },
          { exists: { field: 'dhcp.host' } },
          { exists: { field: 'dhcp.mac' } },
          { exists: { field: 'dns.ip' } },
          { term: { protocol: 'mdns' } },
          { exists: { field: 'nbns.host' } },
          { exists: { field: 'ssdp.usn' } },
          { exists: { field: 'ssdp.server' } }
        ],
        minimum_should_match: 1
      }
    });

    return {
      query: { bool: { must } },
      _source: [
        'source.ip', 'source.mac', 'destination.ip',
        'firstPacket', 'lastPacket', 'protocol',
        // what a detection record keeps of its session
        'node', 'ipProtocol', 'source.port', 'destination.port', 'communityId',
        'arp.ip', 'arp.mac',
        'dhcp.host', 'dhcp.mac', 'dhcp.classId', 'dhcp.yiaddrIp', 'dhcp.requestIp', 'dhcp.paramReqList',
        'dns.ip', 'dns.answers',
        'nbns.host', 'nbns.ip',
        'ssdp.usn', 'ssdp.server', 'ssdp.nt', 'ssdp.st', 'ssdp.location'
      ]
    };
  }

  // AND the caller's admin-forced expression into the session query's `must`
  // array (mirrors buildQuery.js and apiCrons.js). A no-op when there is no
  // user or no forced expression. Resolves any $shortcut references the
  // expression uses.
  static async #applyUserExpression (must, user) {
    if (!user || typeof user.getExpressions !== 'function' || user.getExpressions().length === 0) return;
    let shortcuts;
    try {
      shortcuts = await Db.getShortcutsCache(user);
    } catch (e) {
      console.log('featherprint: shortcuts cache fetch failed:', e?.message || e);
    }
    must.push(...BuildQuery.parseForced(user, {
      fieldsMap: Config.getFieldsMap(),
      dbFieldsMap: Config.getDBFieldsMap(),
      prefix: internals.prefix,
      shortcuts: shortcuts || {},
      defaultShortcuts: internals.defaultShortcuts,
      shortcutTypeMap: internals.shortcutTypeMap
    }));
    await BuildQuery.lookupQueryItems(must);
  }

  // Reject a lookup window wider than the caller's role-aggregated time limit
  // (hours). Returns an error string or null. Mirrors buildQuery.js.
  static #timeLimitError (limit, startMs, stopMs) {
    if (!limit) return null;
    if (!Number.isFinite(startMs) || !Number.isFinite(stopMs) || (stopMs - startMs) / 3600000 > limit) {
      return `User time limit (${limit} hours) exceeded`;
    }
    return null;
  }

  static async #scrollSessions (query, limit) {
    // Db.searchScroll (under searchSessions) does a plain search up to the ES
    // 10k window and scrolls beyond it, so pass the real limit through.
    query.size = limit;
    // @timestamp is session start, but sessions rotate on lastPacket, so a
    // session falling in our window may live in a later/earlier index. Match
    // cron: search across all session indices each time.
    const r = await Db.searchSessions(Db.getSessionIndices(true), query, {});
    const hits = r?.hits?.hits ?? [];
    if (hits.length >= limit) {
      console.log(`WARNING - featherprint: window scan hit featherprintLookupLimit (${limit}); some sessions were not examined`);
    }
    return hits;
  }

  // Addresses that never identify a device: unspecified, broadcast,
  // multicast (224/4, ff00::/8).
  static #isTrackableIp (ip) {
    if (typeof ip !== 'string' || !ip) return false;
    if (ip === '0.0.0.0' || ip === '255.255.255.255' || ip === '::') return false;
    if (ip.includes(':')) {
      return !(ip.length > 1 && (ip[0] === 'f' || ip[0] === 'F') && (ip[1] === 'f' || ip[1] === 'F'));
    }
    return parseInt(ip, 10) < 224;
  }

  static #relevantIpsForSession (src, policy, ipFilter) {
    const out = new Set();
    const add = (ip) => {
      if (!FeatherprintAPIs.#isTrackableIp(ip)) return;
      if (Array.isArray(ipFilter)) {
        if (!ipFilter.includes(ip)) return;
      } else {
        // Only track IPs that fall inside a configured subnet. Without the
        // matched-length gate, an in-scope client's DNS answers (external
        // resolver IPs, CDN ranges) and out-of-scope destination IPs would
        // be persisted as devices with newIp history just for co-occurring
        // in a fetched session.
        const { flags, matched } = policy.lookup(ip);
        if (matched.length === 0 || flags.ignore) return;
      }
      out.add(ip);
    };

    toArray(src?.source?.ip).forEach(add);
    toArray(src?.destination?.ip).forEach(add);
    toArray(src?.arp?.ip).forEach(add);
    toArray(src?.dhcp?.yiaddrIp).forEach(add);
    toArray(src?.dhcp?.requestIp).forEach(add);
    for (const a of dnsAnswers(src)) {
      if (a?.ip) add(a.ip);
    }
    return out;
  }

  // --------------------------------------------------------------------------
  // Diff old vs new device record into an event list.
  static #diffEvents (prev, curr) {
    const events = [];
    if (!prev) {
      events.push({
        kind: 'newIp', before: null,
        after: { ip: curr.ip, classification: curr.classification }
      });
      if (curr.mac) events.push({ kind: 'newMac', before: null, after: curr.mac });
      return events;
    }
    if (curr.mac && prev.mac && curr.mac.value !== prev.mac.value) {
      events.push({ kind: 'changeMac', before: prev.mac, after: curr.mac });
    } else if (curr.mac && !prev.mac) {
      events.push({ kind: 'newMac', before: null, after: curr.mac });
    }
    // What an older record held that upgradeRecord set aside isn't new
    const prevNames = new Set([...(prev.names ?? []).map(n => n.name), ...(prev.retired?.names ?? [])]);
    for (const n of curr.names ?? []) {
      if (!prevNames.has(n.name)) {
        events.push({ kind: 'newName', before: null, after: { name: n.name, source: n.source } });
      }
    }
    const prevSvcs = new Set([...(prev.services ?? []).map(serviceKey), ...(prev.retired?.services ?? [])]);
    for (const s of curr.services ?? []) {
      if (!prevSvcs.has(serviceKey(s))) {
        events.push({ kind: 'newService', before: null, after: s });
      }
    }
    // changeName: the newest self-announced name (dhcp/nbns) was replaced by
    // a different one from the same source.
    for (const source of ['dhcp', 'nbns']) {
      const newest = (names) => (names ?? [])
        .filter(n => n.source === source)
        .reduce((a, b) => (!a || b.lastSeen > a.lastSeen ? b : a), null);
      const prevTop = newest(prev.names);
      const currTop = newest(curr.names);
      if (prevTop && currTop && prevTop.name !== currTop.name) {
        events.push({
          kind: 'changeName',
          before: { name: prevTop.name, source },
          after: { name: currTop.name, source }
        });
      }
    }
    // changeDevice: classification moved between two known classes.
    if (prev.classification && prev.classification !== 'unknown' &&
        curr.classification !== prev.classification &&
        curr.classification !== prev.retired?.classification) {
      events.push({
        kind: 'changeDevice',
        before: { classification: prev.classification },
        after: { classification: curr.classification }
      });
    }
    return events;
  }

  // --------------------------------------------------------------------------
  // MAC-perspective tracking: emits changeIp (this MAC was previously seen on
  // a different IP). Only meaningful for MACs that actually identify one
  // device: a low-ranked srcMac observation is typically the last-hop router
  // MAC shared by every IP on a routed segment, so tracking it would emit a
  // bogus changeIp each time a different IP behind that gateway is processed.
  static async #trackMacForIp (ip, curr, ts) {
    if (!curr.mac?.value) return [];
    const srcMacRank = RULES.macSourceRank.srcMac ?? 0;
    if ((RULES.macSourceRank[curr.mac.source] ?? 0) <= srcMacRank) return [];
    const macVal = curr.mac.value;
    let macDoc;
    try {
      macDoc = await FeatherprintDb.getMac(macVal);
    } catch (e) {
      console.log('featherprint: getMac failed:', e?.message);
      return [];
    }
    const events = [];
    const nowTs = ts ?? Date.now();
    if (!macDoc) {
      macDoc = {
        kind: 'mac',
        mac: { value: macVal },
        currentIp: ip,
        firstSeen: nowTs,
        lastSeen: nowTs,
        ipHistory: [{ ip, ts: nowTs, source: curr.mac.source }]
      };
    } else if (macDoc.currentIp && macDoc.currentIp !== ip) {
      events.push({
        kind: 'changeIp',
        before: { ip: macDoc.currentIp, mac: macVal },
        after: { ip, mac: macVal }
      });
      macDoc.currentIp = ip;
      macDoc.lastSeen = nowTs;
      macDoc.ipHistory = macDoc.ipHistory ?? [];
      macDoc.ipHistory.push({ ip, ts: nowTs, source: curr.mac.source });
      if (macDoc.ipHistory.length > historyLimit) macDoc.ipHistory = macDoc.ipHistory.slice(-historyLimit);
    } else {
      macDoc.lastSeen = nowTs;
      if (!macDoc.currentIp) macDoc.currentIp = ip;
    }
    try {
      await FeatherprintDb.upsertMac(macDoc);
    } catch (e) {
      console.log('featherprint: upsertMac failed:', e?.message);
    }
    return events;
  }

  // --------------------------------------------------------------------------
  // Each event kind is a detection rule, featherprint.<kind>, raised at this
  // severity when the IP's [featherprint-subnet] alertOn* flag is set.
  static DETECTION_RULES = {
    newIp: { severity: 'info', name: 'Featherprint: new IP' },
    newMac: { severity: 'info', name: 'Featherprint: new MAC' },
    changeMac: { severity: 'medium', name: 'Featherprint: IP moved to another MAC' },
    changeIp: { severity: 'low', name: 'Featherprint: MAC moved to another IP' },
    newName: { severity: 'info', name: 'Featherprint: new name' },
    changeName: { severity: 'low', name: 'Featherprint: name changed' },
    newService: { severity: 'info', name: 'Featherprint: new service' },
    changeDevice: { severity: 'medium', name: 'Featherprint: device type changed' }
  };

  // What a detection's message says about an event
  static #eventMessage (ip, ev) {
    const b = ev.before ?? {};
    const a = ev.after ?? {};
    switch (ev.kind) {
    case 'newIp': return `${ip} seen for the first time, ${a.classification ?? 'unknown'}`;
    case 'newMac': return `${ip} is on MAC ${a.value} (via ${a.source})`;
    case 'changeMac': return `${ip} moved from MAC ${b.value} to ${a.value} (via ${a.source})`;
    case 'changeIp': return `MAC ${a.mac} moved from ${b.ip} to ${ip}`;
    case 'newName': return `${ip} is named ${a.name} (via ${a.source})`;
    case 'changeName': return `${ip} changed its ${a.source} name from ${b.name} to ${a.name}`;
    case 'newService': return `${ip} offers ${a.type || a.proto}${a.port ? ` on port ${a.port}` : ''}`;
    case 'changeDevice': return `${ip} changed from ${b.classification} to ${a.classification}`;
    }
    return `${ip} ${ev.kind}`;
  }

  // A mac's history can be long, the detection only needs the mac
  static #eventValue (v) {
    if (!v || typeof v !== 'object' || !('history' in v)) return v;
    const rest = { ...v };
    delete rest.history;
    return rest;
  }

  // --------------------------------------------------------------------------
  // What alerting an IP's events needs, undefined when no alertOn* flag picks
  // any of them. Without detections only the featherprintNotifier hears.
  static async #alerting (ip, events, policy) {
    const { flags } = policy.lookup(ip);
    if (!events.some(ev => flags[FeatherprintAPIs.EVENT_KIND_TO_FLAG[ev.kind]])) return undefined;
    const canRaise = await DetectionAPIs.raiseSupported();
    if (!canRaise && !FeatherprintAPIs.#warnedNoDetections) {
      FeatherprintAPIs.#warnedNoDetections = true;
      console.log(`featherprint: raising detections needs detectionsDb and database version ${DetectionWriter.DB_VERSION}, only the featherprintNotifier hears about changes`);
    }
    return { ip, flags, canRaise, notifierId: FeatherprintAPIs.#internals.settings.notifier };
  }

  // --------------------------------------------------------------------------
  // Alert one event if its alertOn* flag is set: tell the featherprintNotifier
  // when the event is fresh (its history is new), then raise a detection on
  // the newest session that shows it. The detection id comes from the event,
  // like the history id, so re-processing a window (failed saveState,
  // restart, cron-leader change) finds the detection it raised before instead
  // of raising it again, and doesn't undo its triage. Returns 1 when it alerted.
  static async #alertEvent ({ ip, flags, canRaise, notifierId }, ev, fresh, eventTs, sessions) {
    if (!flags[FeatherprintAPIs.EVENT_KIND_TO_FLAG[ev.kind]]) return 0;
    const message = FeatherprintAPIs.#eventMessage(ip, ev);
    if (fresh && notifierId) {
      try {
        Notifier.issueAlert(notifierId, `featherprint: ${message}`, () => {});
      } catch (e) {
        console.log('featherprint: issueAlert failed:', e?.message);
      }
    }
    const raised = canRaise ? await FeatherprintAPIs.#raiseDetection(ip, ev, message, eventTs ?? Date.now(), sessions, flags) : 0;
    return fresh ? 1 : raised;
  }

  // One event's detection, 1 when it was raised, 0 when it was raised before or couldn't be
  static async #raiseDetection (ip, ev, message, ts, sessions, flags) {
    const sess = FeatherprintClassify.evidenceSession(ip, sessions, ev, flags);
    if (!sess?._id) return 0;
    const rule = FeatherprintAPIs.DETECTION_RULES[ev.kind] ?? { severity: 'info', name: `Featherprint: ${ev.kind}` };
    const before = FeatherprintAPIs.#eventValue(ev.before);
    const after = FeatherprintAPIs.#eventValue(ev.after);
    try {
      return await DetectionAPIs.raise({
        kind: 'featherprint',
        sourceId: ev.kind,
        source: { name: rule.name, detection: { enabled: true, severity: rule.severity, category: 'featherprint', message } },
        definition: `${FeatherprintAPIs.EVENT_KIND_TO_FLAG[ev.kind]} in [featherprint-subnet]`,
        evidence: { ip, before, after, ts },
        hits: [{
          sessionId: sess._id,
          session: sess._source ?? sess,
          index: sess._index,
          idSeed: `featherprint|${ip}|${ev.kind}|${ts}|${JSON.stringify(before)}|${JSON.stringify(after)}`
        }]
      });
    } catch (e) {
      console.log('featherprint: raising a detection failed:', e?.message);
      return 0;
    }
  }

  static #warnedNoDetections = false;

  // ==========================================================================
  // HTTP handlers
  // ==========================================================================

  // --------------------------------------------------------------------------
  /**
   * GET - /api/featherprint/ip/:ip
   *
   * Fetch the persisted featherprint device record for a single IP.
   * @name /featherprint/ip/:ip
   * @param {string} :ip - The IPv4 / IPv6 address whose device record to fetch.
   * @returns {boolean} success - True on hit, false on miss.
   * @returns {object} device - The persisted device record (mac, names, services, classification, ...).
   */
  // Exact IPv4/IPv6 address, or a CIDR over one.
  static #isIpOrCidr (s) {
    if (typeof s !== 'string') return false;
    const slash = s.indexOf('/');
    const ip = slash === -1 ? s : s.slice(0, slash);
    if (net.isIP(ip) === 0) return false;
    if (slash === -1) return true;
    const bits = +s.slice(slash + 1);
    return Number.isInteger(bits) && bits >= 0 && bits <= (net.isIP(ip) === 6 ? 128 : 32);
  }

  // The persisted endpoints read indices db.pl only creates at DB_VERSION.
  // Answer with a clear 503 rather than letting ES surface index_not_found.
  // Lookup is exempt: it is transient and reads the sessions indices.
  static async #dbGate (res) {
    if ((await FeatherprintAPIs.dbVersion()) >= FeatherprintAPIs.DB_VERSION) return false;
    res.serverError(503, `featherprint requires database version ${FeatherprintAPIs.DB_VERSION}, ` +
      "run 'db/db.pl <host:port> upgrade'", 'api.featherprint.dbVersionRequired', { version: FeatherprintAPIs.DB_VERSION });
    return true;
  }

  static #limitParam (v, dflt, max) {
    const n = parseInt(v ?? dflt, 10);
    if (isNaN(n) || n < 1) return dflt;
    return Math.min(n, max);
  }

  static async apiGetIp (req, res) {
    try {
      if (await FeatherprintAPIs.#dbGate(res)) return;
      if (net.isIP(req.params.ip) === 0) {
        return res.serverError(400, 'Invalid ip', 'api.featherprint.invalidIp');
      }
      const doc = await FeatherprintDb.getIp(req.params.ip);
      if (!doc) return res.status(404).send({ success: false, text: 'Not found', i18n: 'api.featherprint.notFound' });
      return res.send({ success: true, device: doc });
    } catch (e) {
      return res.serverError(500, `featherprint getIp: ${e.message}`, 'api.featherprint.requestFailed', { error: e.message });
    }
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/featherprint/search
   *
   * Search persisted featherprint device records by IP / MAC / name. All
   * filters are optional and combine as AND. MAC and name are substring
   * matches; ip must be an exact IP or CIDR (ES ip fields don't support
   * wildcards).
   * @name /featherprint/search
   * @param {string} ip - Exact IP or CIDR.
   * @param {string} mac - Substring of a MAC address (case insensitive).
   * @param {string} name - Substring of a discovered name (DNS/NBNS/DHCP/SSDP).
   * @param {number} limit=200 - Max records to return.
   * @returns {boolean} success - Whether the search succeeded.
   * @returns {array} devices - Matching device records, sorted by lastSeen desc.
   * @returns {number} total - How many records match, which is more than devices holds when limit cut it short.
   */
  static async apiSearch (req, res) {
    try {
      if (await FeatherprintAPIs.#dbGate(res)) return;
      if (req.query.ip !== undefined && !FeatherprintAPIs.#isIpOrCidr(req.query.ip)) {
        return res.serverError(400, 'ip must be an exact IP or CIDR', 'api.featherprint.ipOrCidr');
      }
      const { devices, total } = await FeatherprintDb.searchDevices({
        ip: req.query.ip,
        mac: ArkimeUtil.isString(req.query.mac) ? req.query.mac : undefined,
        name: ArkimeUtil.isString(req.query.name) ? req.query.name : undefined,
        limit: FeatherprintAPIs.#limitParam(req.query.limit, 200, 10000)
      });
      return res.send({ success: true, devices, total });
    } catch (e) {
      return res.serverError(500, `featherprint search: ${e.message}`, 'api.featherprint.requestFailed', { error: e.message });
    }
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/featherprint/history/:ip
   *
   * Return the recent change history for one IP (newIp, newMac, changeMac,
   * changeIp, newName, newService, ...). Sorted by ts desc.
   * @name /featherprint/history/:ip
   * @param {string} :ip - The IP whose history to fetch.
   * @param {number} limit=50 - Max history entries to return.
   * @returns {boolean} success - Whether the lookup succeeded.
   * @returns {array} history - Event log entries.
   */
  static async apiGetHistory (req, res) {
    try {
      if (await FeatherprintAPIs.#dbGate(res)) return;
      if (net.isIP(req.params.ip) === 0) {
        return res.serverError(400, 'Invalid ip', 'api.featherprint.invalidIp');
      }
      const out = await FeatherprintDb.listHistory(
        req.params.ip,
        FeatherprintAPIs.#limitParam(req.query.limit, 50, 1000)
      );
      return res.send({ success: true, history: out });
    } catch (e) {
      return res.serverError(500, `featherprint history: ${e.message}`, 'api.featherprint.requestFailed', { error: e.message });
    }
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/featherprint/lookup
   *
   * Transient on-demand fingerprint for an IP. Reads sessions ES directly,
   * never persists, never fires notifiers, and works on any viewer node
   * (no cron-leader requirement). Subnet policy is bypassed -- the operator
   * typed the IP explicitly. Sessions are read newest first, and only those
   * since the IP last belonged to a different MAC (from the same source, ARP
   * or DHCP) are fingerprinted, IPs get reassigned.
   * @name /featherprint/lookup
   * @param {string} ip - The IP to fingerprint (also accepted as :ip route param).
   * @param {number} start - Window start (seconds since epoch). Default: now - 24h.
   * @param {number} stop - Window end (seconds since epoch). Default: now.
   * @returns {boolean} success - Whether the lookup succeeded.
   * @returns {object} device - The transient device record (or {ip, notFound:true}).
   * @returns {object} device.previousOwner - When older sessions in the window show the IP on another device, that device's {mac, source, lastSeen}; those sessions are left out.
   * @returns {object} device.conflictOwner - When another MAC answered for the IP in a session alongside the owner's, such as an ARP spoof, its {mac, source, firstSeen, lastSeen} of that session.
   */
  static async apiLookup (req, res) {
    try {
      const ip = req.query.ip || req.params.ip;
      if (!ip) return res.serverError(400, 'ip required', 'api.featherprint.ipRequired');
      if (net.isIP(ip) === 0) return res.serverError(400, 'Invalid ip', 'api.featherprint.invalidIp');
      const start = req.query.start ? parseInt(req.query.start, 10) * 1000 : undefined;
      const stop = req.query.stop ? parseInt(req.query.stop, 10) * 1000 : undefined;
      const device = await FeatherprintAPIs.lookup(ip, {
        start: isNaN(start) ? undefined : start,
        stop: isNaN(stop) ? undefined : stop,
        user: req.user
      });
      return res.send({ success: true, device });
    } catch (e) {
      if (e.timeLimit) return res.serverError(403, e.message, 'api.query.timeLimit', { hours: e.timeLimit });
      return res.serverError(500, `featherprint lookup: ${e.message}`, 'api.featherprint.requestFailed', { error: e.message });
    }
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/featherprint/state
   *
   * Return the persisted monitor cursor (lpValue, lastProcessedTs, ...) plus
   * the schema-version gate. Used by the UI status row to show how far the
   * monitor has caught up, and to hide the monitor-backed tabs on an old
   * database (lookup still works -- it never reads these indices).
   * @name /featherprint/state
   * @returns {boolean} success - Whether the state lookup succeeded.
   * @returns {object} state - The persisted monitor state (or null if uninitialized).
   * @returns {boolean} dbUpgradeNeeded - True if the database predates the featherprint indices.
   * @returns {number} dbVersion - The current database version (undefined if unknown).
   * @returns {number} requiredDbVersion - The version that adds the featherprint indices.
   */
  static async apiGetMonitorState (req, res) {
    try {
      const dbVersion = await FeatherprintAPIs.dbVersion();
      const dbUpgradeNeeded = !(dbVersion >= FeatherprintAPIs.DB_VERSION);
      const state = dbUpgradeNeeded ? null : await FeatherprintDb.getState();
      return res.send({
        success: true,
        state: state || null,
        dbUpgradeNeeded,
        dbVersion,
        requiredDbVersion: FeatherprintAPIs.DB_VERSION
      });
    } catch (e) {
      return res.serverError(500, `featherprint state: ${e.message}`, 'api.featherprint.requestFailed', { error: e.message });
    }
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/featherprint/config
   *
   * Admin: snapshot of the resolved policy (settings + defaults + per-subnet
   * flag bags). Reflects [featherprint-defaults] and [featherprint-subnet]
   * as parsed at viewer start.
   * @name /featherprint/config
   * @returns {boolean} success - Always true.
   * @returns {object} config - {settings, defaults, subnets:[{cidr, flags}]}.
   */
  static async apiGetConfig (req, res) {
    try {
      return res.send({ success: true, config: FeatherprintAPIs.getResolvedConfig() });
    } catch (e) {
      return res.serverError(500, `featherprint config: ${e.message}`, 'api.featherprint.requestFailed', { error: e.message });
    }
  }

  // --------------------------------------------------------------------------
  /**
   * POST - /api/featherprint/tick
   *
   * Admin: force an immediate monitor tick. If a tick is already running, the
   * existing run owns the work; the re-entrancy guard in tick() prevents a
   * duplicate scan. Returns status flags so the UI can show why the tick
   * was skipped (notPrimary, alreadyRunning, monitorDisabled).
   * @name /featherprint/tick
   * @returns {boolean} success - Whether the request was processed.
   * @returns {boolean} triggered - Whether a new tick actually started.
   * @returns {boolean} alreadyRunning - True if a tick was already in flight.
   * @returns {boolean} notPrimary - True if this node is not the cron leader.
   * @returns {boolean} monitorDisabled - True if featherprintMonitorEnabled=false.
   * @returns {boolean} dbUpgradeNeeded - True if the database predates the featherprint indices.
   */
  static async apiRunTickNow (req, res) {
    try {
      const result = await FeatherprintAPIs.runTickNow();
      return res.send({ success: true, ...result });
    } catch (e) {
      return res.serverError(500, `featherprint tick: ${e.message}`, 'api.featherprint.requestFailed', { error: e.message });
    }
  }
}

// The classifier, for the unit tests
FeatherprintAPIs.Classify = FeatherprintClassify;

module.exports = FeatherprintAPIs;
