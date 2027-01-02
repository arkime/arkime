/******************************************************************************/
/* viewerUtils.js -- shared util functions
 *
 * Copyright Yahoo Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const Config = require('./config.js');
const Db = require('./db.js');
const http = require('http');
const https = require('https');
const util = require('util');
const ArkimeUtil = require('../common/arkimeUtil');
const Locales = require('../common/locales');
const Auth = require('../common/auth');
const User = require('../common/user');
const internals = require('./internals');
const PacketPortal = require('./packetPortal');

// What makeRequest asks for is small, a hunt's result or a config
const MAX_NODE_ANSWER = 4 * 1024 * 1024;

class ViewerUtils {
  // --------------------------------------------------------------------------
  // What a user can save. Shortcuts only hold lists of values, so they get more room: OpenSearch
  // looks up at most 65,536 from one in a search, and the request can be 1MB.
  static MAX_SAVED = 100; // of each kind
  static MAX_SAVED_BYTES = 256 * 1024; // a layout, dashboard or view
  static MAX_SHORTCUT_VALUES = 65536;

  static #saving = new Map();
  // --------------------------------------------------------------------------
  /**
   * Save a new item when its user has fewer than MAX_SAVED, one at a time for each user so many at once can't get past it
   * @ignore
   * @param {object} req - the request, an arkimeAdmin has no limit
   * @param {string} key - the user and kind of item
   * @param {function} count - resolves with how many the user has
   * @param {function} save - saves it
   * @returns {Promise} - what save resolves with, or undefined when the user has too many
   */
  static async saveNew (req, key, count, save) {
    if (req.user.hasRole('arkimeAdmin')) { return save(); }
    const before = ViewerUtils.#saving.get(key);
    const mine = (async () => {
      await before?.catch(() => {});
      return await count() < ViewerUtils.MAX_SAVED ? save() : undefined;
    })();
    ViewerUtils.#saving.set(key, mine);
    try {
      return await mine;
    } finally {
      if (ViewerUtils.#saving.get(key) === mine) { ViewerUtils.#saving.delete(key); }
    }
  }

  // --------------------------------------------------------------------------
  /**
   * Save an item that may have a new owner, who has to have room for it like they would to create it
   * @ignore
   * @param {object} req - the request, an arkimeAdmin has no limit
   * @param {string} kind - the kind of item, the same one saveNew's key has
   * @param {string} owner - who owns it now
   * @param {string} oldOwner - who did
   * @param {function} count - resolves with how many a user has
   * @param {function} save - saves it
   * @returns {Promise<boolean>} - false when it wasn't saved, the new owner has too many
   */
  static async saveOwned (req, kind, owner, oldOwner, count, save) {
    const saveIt = async () => { await save(); return true; };
    if (owner === oldOwner) { return saveIt(); }
    return await ViewerUtils.saveNew(req, `${kind} ${owner}`, () => count(owner), saveIt) ?? false;
  }

  // --------------------------------------------------------------------------
  /**
   * The pages of a database iterator, always with the next one being read. A scroll expires when it
   * isn't read for 2 minutes, so while a page takes long to handle more are read.
   * @ignore
   * @param {AsyncIterator} iterator - what to read
   * @param {number} ms - how long a page can take before another is read
   */
  static async * readAhead (iterator, ms = 45 * 1000) {
    const pages = [];
    let reading = false;
    const readMore = () => {
      reading = true;
      const page = iterator.next().finally(() => { reading = false; });
      page.catch(() => {}); // whoever gets to this page sees the error
      pages.push(page);
    };
    readMore();
    const timer = setInterval(() => { if (!reading) { readMore(); } }, ms);
    try {
      while (true) {
        const page = await pages.shift();
        if (page.done) { return; }
        if (!pages.length) { readMore(); }
        yield page.value;
      }
    } finally {
      clearInterval(timer);
    }
  }

  // --------------------------------------------------------------------------
  // Whether an item is too big to save, one that already was can still be changed when it doesn't grow
  static tooBigToSave (item, old) {
    const size = Buffer.byteLength(JSON.stringify(item) ?? '');
    return size > ViewerUtils.MAX_SAVED_BYTES && (old === undefined || size > Buffer.byteLength(JSON.stringify(old) ?? ''));
  }

  // a percentile's metricAgg name -> the percent it asks for (p50 is the median)
  static PERCENTILE_AGGS = { p50: 50, p90: 90, p95: 95, p99: 99 };
  static METRIC_AGGS = ['sum', 'avg', 'min', 'max', 'cardinality', ...Object.keys(ViewerUtils.PERCENTILE_AGGS)];
  static #oldDBFields = new Map();
  static #caTrustCerts = new Map();
  static #hostnameRE = /^(?:[a-zA-Z0-9._-]+|\[[0-9a-fA-F:]+\])$/;

  // ----------------------------------------------------------------------------
  static addCaTrust (options, node) {
    if (!Config.isHTTPS(node)) {
      return;
    }

    let certs = ViewerUtils.#caTrustCerts.get(node);
    if (certs === null) { return; }
    if (!certs) {
      const caTrustFile = Config.getFull(node, 'caTrustFile');
      if (!caTrustFile) {
        ViewerUtils.#caTrustCerts.set(node, null);
        return;
      }
      certs = ArkimeUtil.certificateFileToArray(caTrustFile);
      ViewerUtils.#caTrustCerts.set(node, certs);
    }

    if (certs && certs.length > 0) {
      options.ca = certs;
    }
  }

  // ----------------------------------------------------------------------------
  static queryValueToArray (val) {
    if (val === undefined || val === null) {
      return [];
    }
    if (!Array.isArray(val)) {
      val = [val];
    }
    return val.join(',').split(',');
  }

  // ----------------------------------------------------------------------------
  static mapMerge (aggregations) {
    const map = { src: {}, dst: {}, xffGeo: {} };

    if (!aggregations || !aggregations.mapG1) {
      return {};
    }

    for (const item of aggregations.mapG1.buckets) {
      map.src[item.key] = item.doc_count;
    }

    for (const item of aggregations.mapG2.buckets) {
      map.dst[item.key] = item.doc_count;
    }

    for (const item of aggregations.mapG3.buckets) {
      map.xffGeo[item.key] = item.doc_count;
    }

    return map;
  }

  // ----------------------------------------------------------------------------
  // Resolve a dashboard metric field exp to its dbField, but only when it names a
  // numeric (integer or float) field whose per-value aggregate is meaningful —
  // matching the metric set the widget editor offers. Returns undefined for
  // 'sessions', unknown, or non-numeric fields so callers fall back to a
  // session-count metric instead of building an invalid sum aggregation.
  // A cardinality (unique count) aggregation is meaningful on any field, so that
  // agg accepts every field with a dbField.
  static metricDbField (metricExp, agg) {
    if (!ArkimeUtil.isString(metricExp) || metricExp === 'sessions') { return undefined; }
    const field = Config.getFieldsMap()[metricExp];
    if (!field?.dbField) { return undefined; }
    if (agg === 'cardinality') { return field.dbField; }
    return ViewerUtils.isNumericType(field.type) ? field.dbField : undefined;
  }

  // ----------------------------------------------------------------------------
  // True for the field types a dashboard metric can sum, average or take a
  // percentile of: integer and float (rtp.mos, rtp.jitter, ...)
  static isNumericType (type) {
    return type === 'integer' || type === 'float';
  }

  // ----------------------------------------------------------------------------
  // The aggregation a dashboard metric uses per bucket; anything unknown is a sum.
  static metricAgg (agg) {
    return ViewerUtils.METRIC_AGGS.includes(agg) ? agg : 'sum';
  }

  // ----------------------------------------------------------------------------
  // The percent a percentile metricAgg (p50, p95, ...) asks for, else undefined.
  static metricPercent (agg) {
    return Object.hasOwn(ViewerUtils.PERCENTILE_AGGS, agg) ? ViewerUtils.PERCENTILE_AGGS[agg] : undefined;
  }

  // ----------------------------------------------------------------------------
  // The aggregation for one or more percentiles of a field, as one digest.
  // Every backend answers it as ES does ({ values: { '95.0': n, ... } }) or,
  // for ClickHouse and a single percent, as a single value. ES and OpenSearch
  // use an HDR histogram rather than their default t-digest: several times
  // faster on a large search, each value within 1% (2 significant digits;
  // 4 trips the request circuit breaker on a few million sessions). Its
  // values are bucket bounds, so readers clamp them to the bucket's min and
  // max (percentileAggs adds them), which keeps one session's value exact.
  static PERCENTILE_HDR_DIGITS = 2;
  // A ranking's candidates (see PERCENTILE_RANK_CANDIDATES) each get a digest
  // on every shard, and there a t-digest is the one to use: many HDR
  // histograms take GBs the request circuit breaker doesn't count (2000
  // candidates over 94 daily indices tripped the parent breaker of a 12 GB
  // heap), a t-digest's memory is counted and several times less. At the
  // default compression (100) its p95 of a long tailed field was 8 to 34% too
  // high, at 300 within 2%, as the HDR histogram is.
  static PERCENTILE_TDIGEST_COMPRESSION = 300;
  static percentileAgg (field, percents, tdigest = false) {
    return {
      percentiles: {
        field,
        percents: [...new Set([].concat(percents))],
        ...(tdigest
          ? { tdigest: { compression: ViewerUtils.PERCENTILE_TDIGEST_COMPRESSION } }
          : { hdr: { number_of_significant_value_digits: ViewerUtils.PERCENTILE_HDR_DIGITS } })
      }
    };
  }

  // ----------------------------------------------------------------------------
  // A percentile aggregation named aggName, plus the min and max of the field
  // (aggName + 'Mn', aggName + 'Mx') that percentileIn clamps it with.
  static percentileAggs (aggName, field, percents, tdigest = false) {
    return {
      [aggName]: ViewerUtils.percentileAgg(field, percents, tdigest),
      [`${aggName}Mn`]: { min: { field } },
      [`${aggName}Mx`]: { max: { field } }
    };
  }

  // ----------------------------------------------------------------------------
  // The terms/histogram order path of a percentile aggregation (ES's
  // multi-value metric syntax, name[95.0]).
  static percentileOrderKey (aggName, percent) {
    return `${aggName}[${Number(percent).toFixed(1)}]`;
  }

  // ----------------------------------------------------------------------------
  // A ranking by a percentile looks at the values with the most sessions and
  // ranks those here, rather than having the database order by the percentile:
  // that keeps a digest for every value of the field on every shard (GBs for
  // a field like an ip, and minutes), and the values that win are mostly the
  // ones with a session or two, whose percentile is that session's own
  static PERCENTILE_RANK_CANDIDATES = 1000;

  // ----------------------------------------------------------------------------
  // Terms buckets (each with the percentile aggregation aggName built by
  // percentileAggs) ranked by that percentile, clamped as percentileIn does;
  // the ones with no value keep their order, after the rest
  static rankByPercentile (buckets, aggName, percent, order = 'desc') {
    const dir = order === 'asc' ? 1 : -1;
    const ranked = [];
    const unranked = [];
    for (const bucket of buckets ?? []) {
      (ViewerUtils.percentileHasValue(bucket[aggName], percent) ? ranked : unranked).push(bucket);
    }
    const value = new Map(ranked.map(bucket => [bucket, ViewerUtils.percentileIn(bucket, aggName, percent)]));
    ranked.sort((a, b) => dir * (value.get(a) - value.get(b)));
    return [...ranked, ...unranked];
  }

  // ----------------------------------------------------------------------------
  // What a percentile aggregation answered for a percent, as the backend gave it
  static #percentileRaw (result, percent) {
    if (!result?.values) { return result?.value; }
    const key = percent === undefined ? undefined : Number(percent).toFixed(1);
    return key !== undefined && Object.hasOwn(result.values, key) ? result.values[key] : Object.values(result.values)[0];
  }

  // ----------------------------------------------------------------------------
  // True when a percentile aggregation has a value: a bucket none of whose
  // sessions has the field answers null (percentileValue makes that 0).
  static percentileHasValue (result, percent) {
    const v = ViewerUtils.#percentileRaw(result, percent);
    return typeof v === 'number' && Number.isFinite(v);
  }

  // ----------------------------------------------------------------------------
  // A percentile aggregation's value: ES's values map (null for a bucket with
  // no values), or a plain value; 0 when there is none. percent picks one of
  // several (the first when not given). min and max, when finite, bound it:
  // an HDR value is its bucket's bound, which can fall just outside them.
  static percentileValue (result, percent, min, max) {
    let v = ViewerUtils.#percentileRaw(result, percent);
    if (typeof v !== 'number' || !Number.isFinite(v)) { return 0; }
    if (typeof min === 'number' && Number.isFinite(min) && v < min) { v = min; }
    if (typeof max === 'number' && Number.isFinite(max) && v > max) { v = max; }
    return v;
  }

  // ----------------------------------------------------------------------------
  // A percentile of the aggregation aggName in a bucket (or aggregations) built
  // by percentileAggs, clamped to its min and max.
  static percentileIn (container, aggName, percent) {
    return ViewerUtils.percentileValue(container?.[aggName], percent, container?.[`${aggName}Mn`]?.value, container?.[`${aggName}Mx`]?.value);
  }

  // ----------------------------------------------------------------------------
  // The top destination ip and port pairs out of a two level terms
  // aggregation: the top ipSize addresses (ipBuckets, ranked by value, the
  // database may answer more or fewer), each with its top ports in
  // bucket.port.buckets ranked the same way. value(bucket) is what both levels
  // are ranked by, most first; it must be one a pair can't have more of than
  // its address does (sessions, or a sum of a field that is never negative).
  // more says the database has addresses it didn't answer.
  // Returns the top count pairs as buckets keyed ip_port (pair: [ip, port],
  // the two values apart), ties by key as a
  // terms aggregation breaks them, and complete: true when no pair of an
  // address that wasn't looked at can belong among them, because every
  // address was looked at or the last one has less than the last pair kept.
  static ipPortPairs (ipBuckets, ipSize, count, value, more = false) {
    const ips = (ipBuckets ?? []).slice(0, ipSize);
    const pairs = [];
    for (const ip of ips) {
      for (const port of (ip.port?.buckets ?? []).slice(0, count)) {
        pairs.push({ ...port, key: `${ip.key}_${port.key}`, pair: [ip.key, port.key] });
      }
    }
    pairs.sort((a, b) => (value(b) - value(a)) || (a.key < b.key ? -1 : (a.key > b.key ? 1 : 0)));
    const buckets = pairs.slice(0, count);
    const unseen = more || (ipBuckets ?? []).length > ipSize;
    const complete = !unseen || (buckets.length === count && value(ips[ips.length - 1]) < value(buckets[buckets.length - 1]));
    return { buckets, complete };
  }

  // ----------------------------------------------------------------------------
  // Pairs from ipPortPairs with what a later search says of each, by its two
  // values: their joined key can be another pair's too (a and b_c, a_b and c).
  static addPairSums (pairs, ipBuckets) {
    const byIp = new Map((ipBuckets ?? []).map(ip => [ip.key, new Map((ip.port?.buckets ?? []).map(port => [port.key, port]))]));
    return pairs.map(b => ({ ...b, ...byIp.get(b.pair[0])?.get(b.pair[1]), key: b.key }));
  }

  // ----------------------------------------------------------------------------
  // A terms bucket's value as a search or an include takes it: a boolean's key
  // is 0 or 1, which they refuse, its key_as_string is false or true
  static bucketValue (bucket) {
    return bucket.key_as_string ?? bucket.key;
  }

  // ----------------------------------------------------------------------------
  // A requested count (eg a terms size) as an integer from 1 to max (if given);
  // anything else is the fallback. A fractional size reaches array lengths in
  // multies.
  static clampInt (val, fallback, max = Infinity) {
    const n = parseInt(val);
    if (!Number.isFinite(n) || n <= 0) { return fallback; }
    return Math.min(n, max);
  }

  // ----------------------------------------------------------------------------
  // A dashboard widget can request an extra metric field (already resolved to a
  // dbField via metricDbField); append it to the timeline data filters so its
  // per-bucket sum / <dbField>Histo series is built alongside the user's filters.
  static withMetricField (filters, reqQuery) {
    const metricField = reqQuery?.metricField;
    if (metricField && !filters.includes(metricField)) {
      return [...filters, metricField];
    }
    return filters;
  }

  // ----------------------------------------------------------------------------
  /**
   * The series a request's timeline carries besides sessions: the user's
   * timeline data filters (old names made new) and the metric field, or with
   * metricOnly (a dashboard widget, which draws only its metric) just the
   * metric field. Each is a sum per time bucket, so a series not drawn costs
   * the database work and the response bytes of one, per bucket, per value.
   * @param {object} req - the request (its user's settings)
   * @param {object} [reqQuery] - the query it runs (req.query by default)
   * @returns {string[]}
   */
  static timelineFilters (req, reqQuery = req.query) {
    const filterNameMap = { totPackets: 'network.packets', totBytes: 'network.bytes' };
    const metricOnly = reqQuery?.metricOnly === true || reqQuery?.metricOnly === 'true';
    const filters = metricOnly ? [] : (req.user?.settings?.timelineDataFilters || internals.settingDefaults.timelineDataFilters);
    return ViewerUtils.withMetricField(filters.map(x => filterNameMap[x] ?? x), reqQuery);
  }

  // ----------------------------------------------------------------------------
  // the hour of week fold (interval=hourOfWeek): a weekday and hour reader per
  // timezone, made once and kept (keyed by the zone's canonical name, so the
  // map is bounded by the zones the runtime knows)
  static #hourOfWeekFormats = new Map();
  static #WEEKDAYS = ['Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat', 'Sun'];

  /**
   * The timezone an hour of week fold places buckets in: the request's IANA
   * zone name when the runtime can use it, else UTC. Checked by making a
   * formatter rather than against Intl.supportedValuesOf, which only lists one
   * name per zone (Asia/Calcutta but not Asia/Kolkata, which browsers send).
   * @param {string} timezone - the request's timezone parameter
   * @returns {string}
   */
  static hourOfWeekTimezone (timezone) {
    if (!ArkimeUtil.isString(timezone) || timezone.length > 64) { return 'UTC'; }
    if (/^(utc|gmt|etc\/utc|etc\/gmt)$/i.test(timezone)) { return 'UTC'; }
    try {
      return new Intl.DateTimeFormat('en-US', { timeZone: timezone }).resolvedOptions().timeZone;
    } catch (err) {
      return 'UTC';
    }
  }

  /**
   * How far past UTC's hours a timezone's hours start, in ms (0 .. 1 hour), so
   * hour buckets can start on its hours: 30 minutes for Asia/Kolkata (+05:30,
   * its 16:00 is 10:30 UTC) or America/St_Johns (-03:30), 15 for
   * Asia/Kathmandu (+05:45), 0 for most zones. Taken
   * at one time; the few zones whose part hour changes with DST
   * (Australia/Lord_Howe) are off by it for part of the year.
   * @param {string} timezone - a zone hourOfWeekTimezone returned
   * @param {number} ms - the time to take the offset at
   * @returns {number}
   */
  static hourOfWeekOffsetMs (timezone, ms) {
    const fmt = new Intl.DateTimeFormat('en-US', { timeZone: timezone, timeZoneName: 'longOffset' });
    const offsetName = fmt.formatToParts(new Date(ms)).find(p => p.type === 'timeZoneName')?.value ?? '';
    const m = offsetName.match(/([+-])(\d{2}):(\d{2})/); // GMT+05:30, plain GMT for UTC
    if (!m) { return 0; }
    const minutes = (m[1] === '-' ? -1 : 1) * (parseInt(m[2], 10) * 60 + parseInt(m[3], 10));
    // local hh:00 is UTC hh:00 minus the offset
    return (((-minutes % 60) + 60) % 60) * 60 * 1000;
  }

  /**
   * The hour of week slot (0 = Monday 00:00 .. 167 = Sunday 23:00) a time
   * falls in, in a timezone.
   * @param {number} ms - the time
   * @param {string} timezone - a zone hourOfWeekTimezone returned
   * @returns {number}
   */
  static hourOfWeekSlot (ms, timezone) {
    let fmt = ViewerUtils.#hourOfWeekFormats.get(timezone);
    if (!fmt) {
      fmt = new Intl.DateTimeFormat('en-US', { timeZone: timezone, weekday: 'short', hour: 'numeric', hourCycle: 'h23' });
      ViewerUtils.#hourOfWeekFormats.set(timezone, fmt);
    }
    const parts = fmt.formatToParts(new Date(ms));
    const day = ViewerUtils.#WEEKDAYS.indexOf(parts.find(p => p.type === 'weekday')?.value);
    const hour = parseInt(parts.find(p => p.type === 'hour')?.value, 10) % 24;
    return Math.max(0, day) * 24 + hour;
  }

  /**
   * Folds a graph's hour buckets into a week: every <name>Histo series
   * becomes [[slot, value], ...] by slot (0 = Monday 00:00 .. 167 = Sunday
   * 23:00) in the timezone, values summed, and the graph is marked
   * hourOfWeek. hourOfWeekHours is [[slot, hours], ...], the hours with
   * sessions folded into each slot. The totals are left as they are, and
   * missing bounds (an all time search) are taken from the buckets before they
   * are folded, so they stay times rather than slots.
   * @param {object} graph - a graphMerge graph (hour interval)
   * @param {string} timezone - the request's timezone parameter
   * @param {Map} [slotCache] - bucket time -> slot, shared by the graphs of
   *   one request so each bucket is only placed once
   */
  static foldHourOfWeek (graph, timezone, slotCache = new Map()) {
    const tz = ViewerUtils.hourOfWeekTimezone(timezone);
    let min = Infinity;
    let max = -Infinity;
    for (const key of Object.keys(graph)) {
      if (!key.endsWith('Histo') || !Array.isArray(graph[key])) { continue; }
      const slots = new Map();
      const hours = new Map();
      for (const [ms, value] of graph[key]) {
        if (ms < min) { min = ms; }
        if (ms > max) { max = ms; }
        let slot = slotCache.get(ms);
        if (slot === undefined) {
          slot = ViewerUtils.hourOfWeekSlot(ms, tz);
          slotCache.set(ms, slot);
        }
        slots.set(slot, (slots.get(slot) || 0) + value);
        hours.set(slot, (hours.get(slot) || 0) + 1);
      }
      graph[key] = [...slots.entries()].sort((a, b) => a[0] - b[0]);
      // every bucket has sessions (min_doc_count 1), so sessionsHisto has one per hour
      if (key === 'sessionsHisto') { graph.hourOfWeekHours = [...hours.entries()].sort((a, b) => a[0] - b[0]); }
    }
    if (graph.xmin === null && min !== Infinity) { graph.xmin = min; }
    if (graph.xmax === null && max !== -Infinity) { graph.xmax = max; }
    graph.hourOfWeek = true;
    // the zone as the request named it (Asia/Kolkata, not the runtime's
    // Asia/Calcutta), UTC when the request's wasn't one
    graph.timezone = tz === 'UTC' ? 'UTC' : timezone;
  }

  // ----------------------------------------------------------------------------
  static graphMerge (req, query, aggregations) {
    const filters = ViewerUtils.timelineFilters(req);

    const graph = {
      xmin: req.query.startTime * 1000 || null,
      xmax: req.query.stopTime * 1000 || null,
      interval: query?.aggregations?.dbHisto ? query.aggregations.dbHisto.histogram.interval / 1000 || 60 : 60,
      sessionsHisto: [],
      sessionsTotal: 0
    };

    // allowed tot* data map
    const filtersMap = {
      totPackets: ['source.packets', 'destination.packets'],
      'network.packets': ['source.packets', 'destination.packets'],
      totBytes: ['source.bytes', 'destination.bytes'],
      'network.bytes': ['source.bytes', 'destination.bytes'],
      totDataBytes: ['client.bytes', 'server.bytes']
    };

    for (const filter of filters) {
      if (filtersMap[filter] !== undefined) {
        for (const j of filtersMap[filter]) {
          graph[j + 'Histo'] = [];
        }
      } else {
        graph[filter + 'Histo'] = [];
      }

      graph[filter + 'Total'] = 0;
    }

    // a SPI Graph percentile: its own series, and a total that is the
    // percentile over the whole range (from the query's top level aggregation)
    const pct = req.metricPercentile;
    if (pct) {
      graph[pct.key + 'Histo'] = [];
      graph[pct.key + 'Total'] = ViewerUtils.percentileIn(aggregations, pct.key, pct.percent);
    }

    // the hour of week fold: hour buckets become a week of slots, placed once
    // per request (a SPI Graph request merges a graph per value)
    const hourOfWeek = req.query.interval === 'hourOfWeek';
    if (hourOfWeek) { req.hourOfWeekSlots ??= new Map(); }

    if (!aggregations || !aggregations.dbHisto) {
      if (hourOfWeek) { ViewerUtils.foldHourOfWeek(graph, req.query.timezone, req.hourOfWeekSlots); }
      return graph;
    }

    for (const item of aggregations.dbHisto.buckets) {
      const key = item.key;

      // always add session information
      graph.sessionsHisto.push([key, item.doc_count]);
      graph.sessionsTotal += item.doc_count;
      if (pct) { graph[pct.key + 'Histo'].push([key, ViewerUtils.percentileIn(item, pct.key, pct.percent)]); }

      for (const prop in item) {
        // excluding every item prop that isn't a summed up aggregate collection (ie. es keys)
        // tot* filters are exceptions: they will pass src/dst histo [], but keep a *Total count for filtered total
        // ie. totPackets selected filter => {srcPacketsHisto: [], dstPacketsHisto:[], totPacketsTotal: n, ...}
        if (filters.includes(prop) ||
          prop === 'source.packets' || prop === 'destination.packets' || prop === 'source.bytes' ||
          prop === 'destination.bytes' || prop === 'client.bytes' || prop === 'server.bytes') {
          // Note: prop will never be one of the chosen tot* exceptions
          graph[prop + 'Histo'].push([key, item[prop].value]);

          // Need to specify for when src/dst AND tot* filters are chosen
          if (filters.includes(prop)) {
            graph[prop + 'Total'] += item[prop].value;
          }

          // Add src/dst to tot* counters.
          if ((prop === 'source.packets' || prop === 'destination.packets') && filters.includes('network.packets')) {
            graph['network.packetsTotal'] += item[prop].value;
          } else if ((prop === 'source.bytes' || prop === 'destination.bytes') && filters.includes('network.bytes')) {
            graph['network.bytesTotal'] += item[prop].value;
          } else if ((prop === 'client.bytes' || prop === 'server.bytes') && filters.includes('totDataBytes')) {
            graph.totDataBytesTotal += item[prop].value;
          }
        }
      }
    }

    if (hourOfWeek) { ViewerUtils.foldHourOfWeek(graph, req.query.timezone, req.hourOfWeekSlots); }
    return graph;
  }

  // ----------------------------------------------------------------------------
  /**
   * Put a search expression error's key beside its English text in error, so
   * the page can show it in the user's language
   * @param {object} response - The response body, given errorI18n and errorI18nParams
   * @param {*} err - The error, a QueryError from the parser has i18n
   * @returns {object} The response
   */
  static addErrorI18n (response, err) {
    if (err?.i18n) {
      response.errorI18n = err.i18n;
      if (err.i18nParams) { response.errorI18nParams = err.i18nParams; }
    }
    return response;
  }

  // ----------------------------------------------------------------------------
  /**
   * The text of a keyed error, like a bad search expression, in the user's
   * language, for replies that are plain text. undefined when it has no key.
   */
  static translateError (req, err) {
    return err?.i18n ? Locales.translate(req, err.i18n, err.i18nParams) : undefined;
  }

  // ----------------------------------------------------------------------------
  /**
   * Replies with a database error: the db's own text, which stays English,
   * behind a translated "Database error:"
   */
  static sendDbError (res, resStatus, err) {
    const error = String(err?.message ?? err);
    return res.serverError(resStatus, String(err), 'api.viewer.dbError', { error });
  }

  // ----------------------------------------------------------------------------
  static errorString (err, result) {
    return ViewerUtils.errorInfo(err, result).text;
  }

  // ----------------------------------------------------------------------------
  /**
   * A database error, as errorString words it, with its locale key
   * @returns {object} { text, i18n, i18nParams }
   */
  static errorInfo (err, result) {
    let str;
    if (err && typeof err === 'string') {
      str = err;
    } else if (err && typeof err.message === 'string') {
      str = err.message;
    } else if (result && result.error) {
      str = result.error;
    } else {
      str = 'Unknown issue, check logs';
      console.log(err, result);
    }

    if (str.includes('IndexMissingException')) {
      return { text: "Arkime's OpenSearch/Elasticsearch database has no matching session indices for the timeframe selected.", i18n: 'api.sessions.noIndices' };
    } else {
      return { text: 'OpenSearch/Elasticsearch error: ' + str, i18n: 'api.sessions.dbError', i18nParams: { error: str } };
    }
  }

  // ----------------------------------------------------------------------------
  static #lastFields = { fieldsMap: '{}', fieldsArr: [] };
  static async loadFields () {
    try {
      // Config takes { _id, _source } field docs
      let data = (await Db.loadFields()).map(h => ({ _id: h.id, _source: h.doc }));
      // Field docs can be written by sensors, drop a bad one before anything reads it
      data = data.filter((field) => {
        if (Config.isValidFieldDoc(field)) { return true; }
        console.log('WARNING - skipping invalid field definition', ArkimeUtil.sanitizeStr(JSON.stringify(field?._id)));
        return false;
      });

      // Everything will use fieldECS or dbField2 as dbField
      for (let i = 0, ilen = data.length; i < ilen; i++) {
        if (data[i]._source.fieldECS) {
          ViewerUtils.#oldDBFields.set(data[i]._source.dbField, data[i]._source);
          ViewerUtils.#oldDBFields.set(data[i]._source.dbField2, data[i]._source);
          data[i]._source.dbField = data[i]._source.fieldECS;
        } else {
          ViewerUtils.#oldDBFields.set(data[i]._source.dbField, data[i]._source);
          data[i]._source.dbField = data[i]._source.dbField2;
        }

        if (data[i]._source.portFieldECS) {
          data[i]._source.portField = data[i]._source.portFieldECS;
        } else if (data[i]._source.portField2) {
          data[i]._source.portField = data[i]._source.portField2;
        } else {
          delete data[i]._source.portField;
        }
        delete data[i]._source.rawField;
      }

      Config.loadFields(data);

      ViewerUtils.#lastFields = {
        fieldsMap: JSON.stringify(Config.getFieldsMap()),
        fieldsArr: Config.getFields().sort((a, b) => {
          return a.exp.localeCompare(b.exp);
        })
      };
      return ViewerUtils.#lastFields;
    } catch (err) {
      console.log('ERROR - loading fields', util.inspect(err, false, 50));
      // This runs every few minutes, a failed reload shouldn't lose the fields
      return ViewerUtils.#lastFields;
    }
  }

  // ----------------------------------------------------------------------------
  static oldDB2newDB (x) {
    const old = ViewerUtils.#oldDBFields.get(x);

    if (old === undefined) { return x; }
    return old.fieldECS ?? old.dbField2;
  }

  // ----------------------------------------------------------------------------
  static mergeUnarray (to, from) {
    for (const key in from) {
      if (!Object.prototype.hasOwnProperty.call(from, key)) { continue; }
      if (Array.isArray(from[key])) {
        to[key] = from[key][0];
      } else {
        to[key] = from[key];
      }
    }
  }

  // ----------------------------------------------------------------------------
  // https://medium.com/dailyjs/rewriting-javascript-converting-an-array-of-objects-to-an-object-ec579cafbfc7
  static arrayToObject (array, key) {
    return array.reduce((obj, item) => {
      obj[item[key]] = item;
      return obj;
    }, {});
  }

  // ----------------------------------------------------------------------------
  static async getViewUrl (node) {
    if (Array.isArray(node)) {
      node = node[0];
    }

    const url = Config.getFull(node, 'viewUrl');
    let isHttps, client;
    if (url) {
      if (Config.debug > 1) {
        console.log(`DEBUG: node:${node} is using ${url} because viewUrl was set for ${node} in config file`);
      }
      isHttps = url.startsWith('https');
      client = isHttps ? https : http;
      return { viewUrl: url, client };
    }

    const stat = await Db.arkimeNodeStatsCache(node);

    if (Config.debug > 1) {
      console.log(`DEBUG: node:${node} is using ${stat.hostname} from OpenSearch/Elasticsearch stats index`);
    }

    if (!stat.hostname || !ViewerUtils.#hostnameRE.test(stat.hostname)) {
      throw new Error(`Invalid hostname for node ${ArkimeUtil.sanitizeStr(node)} from stats index: ${ArkimeUtil.sanitizeStr(stat.hostname)}`);
    }

    isHttps = Config.isHTTPS(node);
    const protocol = isHttps ? 'https' : 'http';
    client = isHttps ? https : http;
    const result = protocol + '://' + stat.hostname + ':' + Config.getFull(node, 'viewPort', '8005');
    return { viewUrl: result, client };
  }

  // ----------------------------------------------------------------------------
  static getClusterSecret (cluster) {
    if (cluster && internals.remoteClusters) {
      const sobj = internals.remoteClusters[cluster];
      if (sobj) {
        return sobj.serverSecret || sobj.passwordSecret;
      }
    }
    return undefined;
  }

  // ----------------------------------------------------------------------------
  // When a packet portal to node is live, route the request over it instead of
  // dialing the node directly. Returns { viewUrl, client, options } ready to use,
  // or null when the caller should getViewUrl() as usual.
  //
  // A node that has connected via packet portal is behind NAT and cannot be
  // dialed directly, so if its portal is momentarily down we wait up to
  // packetPortalWaitSeconds for it to come back rather than falling back to a
  // (doomed) direct connection; if it never comes back we throw a clear error.
  static async portalRequest (node) {
    let session = PacketPortal.get(node);
    if (!session && PacketPortal.isReverse(node)) {
      const waitSecs = +Config.get('packetPortalWaitSeconds', 5);
      const waitMs = (isNaN(waitSecs) || waitSecs < 0 ? 5 : waitSecs) * 1000;
      session = await PacketPortal.getOrWait(node, waitMs);
      if (!session) {
        const err = new Error(`Packet portal to node '${node}' is not connected`);
        err.portalUnreachable = true;
        throw err;
      }
    }
    if (!session) { return null; }
    return {
      viewUrl: 'http://arkime-portal.invalid/',
      client: http, // inner protocol carried over the portal is plaintext HTTP/1.1
      options: {
        timeout: 20 * 60 * 1000,
        agent: PacketPortal.agent,
        packetPortalSession: session
      }
    };
  }

  // ----------------------------------------------------------------------------
  // new URL() collapses dot segments (also %2e, \ and tab/newline forms), so the
  // path we sign for the peer would not be the one routed here, never allow them
  static #hasDotSegment (path) {
    return path.replace(/[\t\n\r]/g, '').split('?')[0].split(/[/\\]/).some((segment) => {
      segment = segment.toLowerCase().replaceAll('%2e', '.');
      return segment === '.' || segment === '..';
    });
  }

  // ----------------------------------------------------------------------------
  // Session ids and node names come from sensor written docs, only allow ones
  // that can't change the structure of the s2s path or body they are put in
  static isSafeSegment (str) {
    return typeof str === 'string' && /^[A-Za-z0-9_.:@+=-]+$/.test(str) && str !== '.' && str !== '..';
  }

  // ----------------------------------------------------------------------------
  // URL for path on the node, or null unless path is origin-form, has no dot
  // segments or fragment (new URL() drops it unsigned) and stays on the node's
  // origin (absolute-form, /// or /\\ won't)
  static #nodeUrl (path, viewUrl) {
    if (!path.startsWith('/') || path.includes('#') || ViewerUtils.#hasDotSegment(path)) { return null; }
    const url = new URL(path.substring(1), viewUrl);
    return url.origin === new URL(viewUrl).origin ? url : null;
  }

  // ----------------------------------------------------------------------------
  static async makeRequest (node, path, user, cb, cluster) {
    try {
      let viewUrl, client, options;
      const portal = await ViewerUtils.portalRequest(node);
      if (portal) {
        ({ viewUrl, client, options } = portal);
      } else {
        ({ viewUrl, client } = await ViewerUtils.getViewUrl(node));
        options = {
          timeout: 20 * 60 * 1000,
          agent: client === http ? internals.httpAgent : internals.httpsAgent
        };
      }

      const url = ViewerUtils.#nodeUrl(encodeURI(path), viewUrl);
      if (!url) {
        throw new Error(`Bad path ${path}`);
      }

      // Sign the path exactly as the remote node will see it in req.url, query
      // string included, otherwise any call with parameters fails s2s auth
      Auth.addS2SAuth(options, user, node, url.pathname + (url.search ?? ''), ViewerUtils.getClusterSecret(cluster));
      if (!portal) { ViewerUtils.addCaTrust(options, node); }

      // An error can also come in the middle of an answer, or after it
      let done = false;
      const finish = (err, response) => {
        if (done) { return; }
        done = true;
        cb(err, response);
      };

      const send = (retry) => {
        let answered = false;
        const failed = (err) => {
          if (done) { return; }
          if (retry && !answered) {
            console.log(`Retry ${url.pathname}${url.search} on remote viewer: ${err}`);
            return send(false);
          }
          console.log(`Error with ${url.pathname}${url.search} on remote viewer: ${err}`);
          finish(err);
        };
        const preq = client.request(url, options, (pres) => {
          answered = true;
          const chunks = [];
          let size = 0;
          pres.on('data', (chunk) => {
            size += chunk.length;
            if (size > MAX_NODE_ANSWER) { return preq.destroy(new Error('the answer is too large')); }
            chunks.push(chunk);
          });
          pres.on('error', failed);
          pres.on('end', () => finish(null, Buffer.concat(chunks).toString()));
        });
        preq.on('error', failed);
        preq.end();
      };
      send(true);
    } catch (err) {
      cb(err);
    }
  }

  // --------------------------------------------------------------------------
  // Like makeRequest but invokes onResponse(IncomingMessage) so the caller can
  // stream/pipe the body instead of buffering. No retry on error. An aborted signal ends it, also before it is sent.
  static async makeStreamRequest (node, path, user, onResponse, onError, cluster, signal) {
    try {
      let viewUrl, client, options;
      const portal = await ViewerUtils.portalRequest(node);
      if (portal) {
        ({ viewUrl, client, options } = portal);
      } else {
        ({ viewUrl, client } = await ViewerUtils.getViewUrl(node));
        options = {
          timeout: 20 * 60 * 1000,
          agent: client === http ? internals.httpAgent : internals.httpsAgent
        };
      }
      const url = ViewerUtils.#nodeUrl(encodeURI(path), viewUrl);
      if (!url) {
        throw new Error(`Bad path ${path}`);
      }
      Auth.addS2SAuth(options, user, node, url.pathname + (url.search ?? ''), ViewerUtils.getClusterSecret(cluster));
      if (!portal) { ViewerUtils.addCaTrust(options, node); }
      if (signal) { options.signal = signal; }
      const preq = client.request(url, options, onResponse);
      preq.on('error', (err) => onError(err));
      preq.end();
    } catch (err) {
      onError(err);
    }
  }

  // --------------------------------------------------------------------------
  static async proxyRequest (req, res) {
    ArkimeUtil.noCache(req, res);

    try {
      let viewUrl, client, options;
      const portal = await ViewerUtils.portalRequest(req.params.nodeName);
      if (portal) {
        ({ viewUrl, client, options } = portal);
      } else {
        ({ viewUrl, client } = await ViewerUtils.getViewUrl(req.params.nodeName));
        options = {
          timeout: 20 * 60 * 1000,
          agent: client === http ? internals.httpAgent : internals.httpsAgent
        };
      }

      const url = ViewerUtils.#nodeUrl(req.url, viewUrl);
      if (!url) {
        console.log('ERROR - proxyRequest bad path', ArkimeUtil.sanitizeStr(req.url));
        return res.status(400).send('Bad path');
      }

      const urlPath = url.pathname + (url.search ?? '');
      Auth.addS2SAuth(options, req.user, req.params.nodeName, urlPath, ViewerUtils.getClusterSecret(req.query.cluster));
      // the node writes its own errors in the user's language
      options.headers['x-arkime-lang'] = Locales.requestLang(req);
      if (!portal) { ViewerUtils.addCaTrust(options, req.params.nodeName); }

      const preq = client.request(url, options, (pres) => {
        if (pres.headers['content-type']) {
          res.setHeader('content-type', pres.headers['content-type']);
        }
        if (pres.headers['content-disposition']) {
          res.setHeader('content-disposition', pres.headers['content-disposition']);
        }
        pres.on('error', failed);
        pres.pipe(res);
      });

      const failed = (e) => {
        if (res.destroyed || res.writableEnded) { return; }
        // Part of the answer is already sent, so it has to look cut off
        if (res.headersSent) {
          console.log(`ERROR - the answer to ${url.pathname} was cut off:`, ArkimeUtil.sanitizeLine(e.message));
          return res.destroy();
        }
        console.log("ERROR - Couldn't proxy request=", url, '\nerror=', util.inspect(e, false, 50), '\nYou might want to run viewer with two --debug for more info');
        res.send(Locales.translate(req, 'api.sessions.nodeUnreachable', { node: ArkimeUtil.safeStr(req.params.nodeName), host: ArkimeUtil.safeStr(url.host), viewer: ArkimeUtil.safeStr(Config.hostName()) }));
      };
      preq.on('error', failed);
      res.on('close', () => { if (!res.writableFinished) { preq.destroy(); } });
      preq.end();
    } catch (err) {
      if (err?.portalUnreachable) {
        console.log('ERROR - packet portal not connected for node:', req.params.nodeName);
        return res.send(Locales.translate(req, 'api.sessions.portalNotConnected', { node: ArkimeUtil.safeStr(req.params.nodeName) }));
      }
      console.log('ERROR - getViewUrl in proxyRequest - node:', req.params.nodeName, 'err:', util.inspect(err, false, 50));
      res.send(Locales.translate(req, 'api.sessions.noViewUrl', { node: ArkimeUtil.safeStr(req.params.nodeName), viewer: ArkimeUtil.safeStr(Config.hostName()) }));
    }
  }

  // ----------------------------------------------------------------------------
  // True when a search's results are merged from several clusters, so not when cluster= names just one
  static mergesClusters (cluster) {
    if (!Config.getBool('multiES', false)) { return false; }
    const names = Array.isArray(cluster) ? cluster : ArkimeUtil.isString(cluster) ? cluster.split(',') : [];
    return new Set(names).size !== 1;
  }

  static addCluster (cluster, options = {}) {
    if (cluster && Config.getBool('multiES', false)) {
      options.cluster = cluster;
    }
    return options;
  }

  // ----------------------------------------------------------------------------
  // check for anonymous mode before fetching user cache and return anonymous
  // user or the user requested by the userId
  static async getUserCacheIncAnon (userId) {
    if (Auth.isAnonymousMode()) { // user is anonymous
      const anonUser = await User.getUserCache('anonymous');
      const anon = Object.assign(new User(), internals.anonymousUser);

      if (anonUser) {
        anon.settings = anonUser.settings || {};
      }

      await anon.expandFromRoles();

      return anon;
    } else {
      return await User.getUserCache(userId);
    }
  }

  // --------------------------------------------------------------------------
  static async isLocalView (node, yesCb, noCb) {
    if (internals.isLocalViewRegExp && node.match(internals.isLocalViewRegExp)) {
      if (Config.debug > 1) {
        console.log(`DEBUG: node:${node} is local view because matches ${internals.isLocalViewRegExp}`);
      }
      return yesCb ? yesCb() : true;
    }

    const pcapWriteMethod = Config.getFull(node, 'pcapWriteMethod');
    const writer = internals.writers.get(pcapWriteMethod);
    if (writer && writer.localNode === false) {
      if (Config.debug > 1) {
        console.log(`DEBUG: node:${node} is local view because of writer`);
      }
      return yesCb ? yesCb() : true;
    }

    if (await Db.isLocalView(node)) {
      return yesCb ? yesCb() : true;
    } else {
      return noCb ? noCb() : false;
    }
  }
}

module.exports = ViewerUtils;
