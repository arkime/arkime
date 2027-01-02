/******************************************************************************/
/* apiStats.js -- api calls for stats tab
 *
 * Copyright Yahoo Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const Config = require('./config.js');
const Db = require('./db.js');
const RE2 = require('re2');
const util = require('util');
const ArkimeUtil = require('../common/arkimeUtil');
const internals = require('./internals');
const ViewerUtils = require('./viewerUtils');

class StatsAPIs {
  static #previousNodesStats = [];
  // the #captureStarts answers, cluster -> { time, starts }
  static #captureStartsCache = new Map();

  // --------------------------------------------------------------------------
  // APIs
  // --------------------------------------------------------------------------
  // ES HEALTH APIS -----------------------------------------------------------
  /**
   * The OpenSearch/Elasticsearch cluster health status and information.
   * @typedef ESHealth
   * @type {object}
   * @property {number} active_primary_shards - The number of active primary shards.
   * @property {number} active_shards - The total number of active primary and replica shards.
   * @property {number} active_shards_percent_as_number - The ratio of active shards in the cluster expressed as a percentage.
   * @property {string} cluster_name - The name of the arkime cluster
   * @property {number} delayed_unassigned_shards - The number of shards whose allocation has been delayed by the timeout settings.
   * @property {number} initializing_shards - The number of shards that are under initialization.
   * @property {number} molochDbVersion - The arkime database version
   * @property {number} number_of_data_nodes - The number of nodes that are dedicated data nodes.
   * @property {number} number_of_in_flight_fetch - The number of unfinished fetches.
   * @property {number} number_of_nodes - The number of nodes within the cluster.
   * @property {number} number_of_pending_tasks - The number of cluster-level changes that have not yet been executed.
   * @property {number} relocating_shards - The number of shards that are under relocation.
   * @property {string} status - Health status of the cluster, based on the state of its primary and replica shards. Statuses are:
      "green" - All shards are assigned.
      "yellow" - All primary shards are assigned, but one or more replica shards are unassigned. If a node in the cluster fails, some data could be unavailable until that node is repaired.
      "red" - One or more primary shards are unassigned, so some data is unavailable. This can occur briefly during cluster startup as primary shards are assigned.
   * @property {number} task_max_waiting_in_queue_millis - The time expressed in milliseconds since the earliest initiated task is waiting for being performed.
   * @property {boolean} timed_out - If false the response returned within the period of time that is specified by the timeout parameter (30s by default).
   * @property {number} unassigned_shards - The number of shards that are not allocated.
   * @property {string} version - the elasticsearch version number
   * @property {number} _timeStamp - timestamps in ms from unix epoch
   */

  // --------------------------------------------------------------------------
  /**
   * GET - /api/eshealth
   *
   * Retrieve OpenSearch/Elasticsearch health and stats
   * There is no auth necessary to retrieve eshealth
   * @name /eshealth
   * @returns {ESHealth} health - The elasticsearch cluster health status and info
   */
  static async getESHealth (req, res) {
    try {
      const health = await Db.healthCache(req.query.cluster);
      return res.send(health);
    } catch (err) {
      return ViewerUtils.sendDbError(res, 500, err);
    }
  }

  // STATS APIS ---------------------------------------------------------------
  // { nodeName: [startTime, ...] } every capture start the dstats still hold, about the last 10 days.
  // Each node that restarted takes its own search and /api/stats is polled, so each cluster's answer is kept for a minute
  static #captureStarts (cluster) {
    const cache = StatsAPIs.#captureStartsCache;
    const now = Date.now();
    cluster = String(cluster ?? '');
    const cached = cache.get(cluster);
    if (cached && now - cached.time < 60000) { return cached.starts; }

    // cluster comes from the request, so the answers that have expired are dropped and the rest capped, oldest first
    for (const [key, entry] of cache) {
      if (now - entry.time >= 60000 || cache.size >= 100) { cache.delete(key); }
    }

    const starts = (async () => {
      const byNode = Object.create(null);
      const nodes = await Db.aggregateDStats({
        groupBy: 'nodeName',
        metrics: { first: { min: 'startTime' }, last: { max: 'startTime' } },
        size: 10000
      }, cluster || undefined);

      const restarted = [];
      for (const node of nodes) {
        if (node.last === null) { continue; }
        if (node.first === node.last) {
          byNode[node.key] = [node.last];
        } else {
          restarted.push(node.key);
        }
      }

      for (let i = 0; i < restarted.length; i += 20) {
        await Promise.all(restarted.slice(i, i + 20).map(async (nodeName) => {
          // dstats holds 1440 docs for each of a node's 3 intervals, so 5000 is every start it has. They come
          // back biggest first, and it is the newest 1000 that are kept
          const buckets = await Db.aggregateDStats({ where: { nodeName }, groupBy: 'startTime', size: 5000 }, cluster || undefined);
          byNode[nodeName] = buckets.map(bucket => +bucket.key).sort((a, b) => a - b).slice(-1000);
        }));
      }
      return byNode;
    })().catch((err) => {
      console.log('ERROR - capture start times', util.inspect(err, false, 50));
      return Object.create(null);
    });

    cache.set(cluster, { time: now, starts });
    return starts;
  }

  /**
   * GET - /api/stats
   *
   * Fetches a list of stats for each node in the cluster.
   * @name /stats
   * @param {string} filter - Search text to filter the list of nodes by.
   * @param {number} length=500 - The number of nodes to return. Defaults to 500.
   * @param {number} start=0 - The entry to start at. Defaults to 0.
   * @param {string} sortField=nodeName - The field to sort the node list by.
   * @param {string} desc=false - Whether to return the results in descending order. Defaults to "false".
   * @param {string} hide - Which nodes to exclude from the results. Options include:
     none - show all nodes.
     old - hide out of date nodes (nodes whose current time is behind by at least 5 minutes).
     nosession - hide nodes without sessions.
     both - hide out of date nodes and nodes without sessions.
   * @returns {array} data - List of nodes with their corresponding stats. Each node's startTimes lists every time it started that the detailed stats still hold (about the last 10 days), oldest first, ending with its startTime.
   * @returns {number} recordsTotal - The total number of nodes.
   * @returns {number} recordsFiltered - The number of nodes returned in this result.
   */
  static getStats (req, res) {
    const now = Math.floor(Date.now() / 1000);
    const and = [{ hide: { $ne: true } }];

    if (ArkimeUtil.isString(req.query.filter) && req.query.filter !== '') {
      const names = [];
      for (let n of req.query.filter.split(',')) {
        n = n.trim();
        if (n !== '') {
          if (n.endsWith('$')) { n = n.slice(0, -1); } else { n += '.*'; }
          names.push({ nodeName: { $regex: n } });
        }
      }
      if (names.length) { and.push({ $or: names }); }
    }

    if (req.query.hide !== undefined && req.query.hide !== 'none') {
      if (req.query.hide === 'old' || req.query.hide === 'both') {
        and.push({ currentTime: { $gte: now - 5 * 60 } });
      }
      if (req.query.hide === 'nosession' || req.query.hide === 'both') {
        and.push({ monitoring: { $gte: 1 } });
      }
    }
    const where = { $and: and };

    Promise.all([
      Db.searchStats({ where, size: 10000 }, req.query.cluster),
      Db.countStats(req.query.cluster),
      Db.filesRetention(req.query.cluster),
      StatsAPIs.#captureStarts(req.query.cluster)
    ]).then(([stats, total, retentionBuckets, starts]) => {
      const retention = Object.create(null);
      for (const bucket of retentionBuckets) {
        retention[bucket.key] = bucket.first;
      }

      const results = { total: stats.total, results: [] };

      for (const hit of stats.data) {
        const fields = hit.doc;
        fields.id = hit.id;

        if (retention[fields.id] !== undefined && retention[fields.id] !== null) {
          fields.retention = now - retention[fields.id];
        } else {
          fields.retention = 0;
        }

        fields.deltaBytesPerSec = Math.floor(fields.deltaBytes * 1000.0 / fields.deltaMS);
        fields.deltaWrittenBytesPerSec = Math.floor(fields.deltaWrittenBytes * 1000.0 / fields.deltaMS);
        fields.deltaUnwrittenBytesPerSec = Math.floor(fields.deltaUnwrittenBytes * 1000.0 / fields.deltaMS);
        fields.deltaBitsPerSec = Math.floor(fields.deltaBytes * 1000.0 / fields.deltaMS * 8);
        fields.deltaPacketsPerSec = Math.floor(fields.deltaPackets * 1000.0 / fields.deltaMS);
        fields.deltaSessionsPerSec = Math.floor(fields.deltaSessions * 1000.0 / fields.deltaMS);
        fields.deltaSessionBytesPerSec = Math.floor(fields.deltaSessionBytes * 1000.0 / fields.deltaMS);
        fields.sessionSizePerSec = Math.floor(fields.deltaSessionBytes / fields.deltaSessions) || 0;
        fields.deltaDroppedPerSec = Math.floor(fields.deltaDropped * 1000.0 / fields.deltaMS);
        fields.deltaFragsDroppedPerSec = Math.floor(fields.deltaFragsDropped * 1000.0 / fields.deltaMS);
        fields.deltaOverloadDroppedPerSec = Math.floor(fields.deltaOverloadDropped * 1000.0 / fields.deltaMS);
        fields.deltaESDroppedPerSec = Math.floor(fields.deltaESDropped * 1000.0 / fields.deltaMS);
        fields.deltaDupDroppedPerSec = Math.floor(fields.deltaDupDropped * 1000.0 / fields.deltaMS) || 0;
        fields.deltaTotalDroppedPerSec = Math.floor((fields.deltaDropped + fields.deltaOverloadDropped) * 1000.0 / fields.deltaMS);
        fields.runningTime = fields.currentTime - fields.startTime;
        // a capture that just started can be in stats before dstats, so its startTime is always included
        fields.startTimes = [...new Set([...(starts[fields.nodeName] ?? []), fields.startTime])]
          .filter(Number.isFinite).sort((a, b) => a - b);
        // authoritative (server-clock) liveness so the dashboard dot doesn't
        // depend on each browser's clock; matches the hide=old now-5m rule
        fields.outOfDate = (now - fields.currentTime) > 300;

        // each node's free-space recycle target as a percent, so the UI can
        // color disk relative to the node's own target (freeSpaceG may be a
        // percent like '5%' or an absolute GB value)
        const fsg = Config.getFull(fields.nodeName, 'freeSpaceG', '5%');
        if (typeof fsg === 'string' && fsg.endsWith('%')) {
          fields.freeSpaceTargetP = parseFloat(fsg);
        } else {
          // GB target → percent. Use the node's exact statvfs-based total
          // (freeSpaceM / freeSpaceP), since usedSpaceM is 0 when pcapDirTemplate
          // is set and otherwise omits non-Arkime data. Fall back to used+free
          // only when freeSpaceP is 0 (a full disk).
          const totalSpaceM = fields.freeSpaceP > 0
            ? fields.freeSpaceM * 100 / fields.freeSpaceP
            : (fields.usedSpaceM || 0) + (fields.freeSpaceM || 0);
          fields.freeSpaceTargetP = totalSpaceM > 0 ? (parseFloat(fsg) * 1000) / totalSpaceM * 100 : 0;
        }

        results.results.push(fields);
      }

      // sort after all the results are aggregated
      req.query.sortField = req.query.sortField || 'nodeName';
      const sortSample = results.results[0]?.[req.query.sortField];
      if (sortSample !== undefined && !Array.isArray(sortSample)) { // make sure the field exists and isn't a list like startTimes
        results.results = results.results.sort((a, b) => {
          if (req.query.desc === 'true') {
            if (!isNaN(a[req.query.sortField])) {
              return b[req.query.sortField] - a[req.query.sortField];
            } else {
              return b[req.query.sortField].localeCompare(a[req.query.sortField]);
            }
          } else {
            if (!isNaN(a[req.query.sortField])) {
              return a[req.query.sortField] - b[req.query.sortField];
            } else {
              return a[req.query.sortField].localeCompare(b[req.query.sortField]);
            }
          }
        });
      }

      const from = +req.query.start || 0;
      const stopLen = from + (+req.query.length || 500);

      res.send({
        recordsTotal: total,
        recordsFiltered: results.results.length,
        data: results.results.slice(from, stopLen)
      });
    }).catch((err) => {
      console.log(`ERROR - ${req.method} /api/stats`, JSON.stringify(where), util.inspect(err, false, 50));
      res.send({ recordsTotal: 0, recordsFiltered: 0, data: [] });
    });
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/dstats
   *
   * Fetches a list of detailed stats for different fields pertaining to a node to populate a cubism graph.
   * <a href="https://github.com/square/cubism">Cubism GitHub</a>
   * @name /dstats
   * @param {string} nodeName - The name of the node to get the detailed stats for.
   * @param {string} name - The name of the field to get the detailed stats for.
   * @param {number} start - The start time of data to return. Format is seconds since Unix EPOCH.
   * @param {number} stop  - The stop time of data to return. Format is seconds since Unix EPOCH.
   * @param {number} step - The context step of the cubism graph in seconds.
   * @param {number} interval=60 - The time interval to search for.
   * @param {number} size=1440 - The size of the cubism graph. Defaults to 1440.
   * @returns {array} List of values to populate the cubism graph.
   */
  static async getDetailedStats (req, res) {
    if (req.query.name === undefined) {
      return res.send('{}');
    }

    const nodeName = req.query.nodeName;

    const params = {
      where: {
        currentTime: { $gte: +req.query.start, $lte: +req.query.stop },
        interval: +(req.query.interval || 60)
      }
    };

    if (nodeName !== undefined && nodeName !== 'Total' && nodeName !== 'Average') {
      params.sort = { currentTime: 'desc' };
      params.size = +req.query.size || 1440;
      params.where.nodeName = nodeName;
    } else {
      params.size = 100000;
    }

    const mapping = {
      deltaBits: { _source: ['deltaBytes'], func: function (item) { return Math.floor(item.deltaBytes * 8.0); } },
      deltaTotalDropped: { _source: ['deltaDropped', 'deltaOverloadDropped'], func: function (item) { return Math.floor(item.deltaDropped + item.deltaOverloadDropped); } },
      deltaBytesPerSec: { _source: ['deltaBytes', 'deltaMS'], func: function (item) { return Math.floor(item.deltaBytes * 1000.0 / item.deltaMS); } },
      deltaBitsPerSec: { _source: ['deltaBytes', 'deltaMS'], func: function (item) { return Math.floor(item.deltaBytes * 1000.0 / item.deltaMS * 8); } },
      deltaWrittenBytesPerSec: { _source: ['deltaWrittenBytes', 'deltaMS'], func: function (item) { return Math.floor(item.deltaWrittenBytes * 1000.0 / item.deltaMS); } },
      deltaUnwrittenBytesPerSec: { _source: ['deltaUnwrittenBytes', 'deltaMS'], func: function (item) { return Math.floor(item.deltaUnwrittenBytes * 1000.0 / item.deltaMS); } },
      deltaPacketsPerSec: { _source: ['deltaPackets', 'deltaMS'], func: function (item) { return Math.floor(item.deltaPackets * 1000.0 / item.deltaMS); } },
      deltaSessionsPerSec: { _source: ['deltaSessions', 'deltaMS'], func: function (item) { return Math.floor(item.deltaSessions * 1000.0 / item.deltaMS); } },
      deltaSessionBytesPerSec: { _source: ['deltaSessionBytes', 'deltaMS'], func: function (item) { return Math.floor(item.deltaSessionBytes * 1000.0 / item.deltaMS); } },
      sessionSizePerSec: { _source: ['deltaSessionBytes', 'deltaSessions'], func: function (item) { return Math.floor(item.deltaSessionBytes / item.deltaSessions); } },
      deltaDroppedPerSec: { _source: ['deltaDropped', 'deltaMS'], func: function (item) { return Math.floor(item.deltaDropped * 1000.0 / item.deltaMS); } },
      deltaFragsDroppedPerSec: { _source: ['deltaFragsDropped', 'deltaMS'], func: function (item) { return Math.floor(item.deltaFragsDropped * 1000.0 / item.deltaMS); } },
      deltaOverloadDroppedPerSec: { _source: ['deltaOverloadDropped', 'deltaMS'], func: function (item) { return Math.floor(item.deltaOverloadDropped * 1000.0 / item.deltaMS); } },
      deltaESDroppedPerSec: { _source: ['deltaESDropped', 'deltaMS'], func: function (item) { return Math.floor(item.deltaESDropped * 1000.0 / item.deltaMS); } },
      deltaDupDroppedPerSec: { _source: ['deltaDupDropped', 'deltaMS'], func: function (item) { return Math.floor(item.deltaDupDropped * 1000.0 / item.deltaMS); } },
      deltaTotalDroppedPerSec: { _source: ['deltaDropped', 'deltaOverloadDropped', 'deltaMS'], func: function (item) { return Math.floor((item.deltaDropped + item.deltaOverloadDropped) * 1000.0 / item.deltaMS); } },
      cpu: { _source: ['cpu'], func: function (item) { return item.cpu * 0.01; } }
    };

    params.fields = mapping[req.query.name] ? [...mapping[req.query.name]._source] : [req.query.name];
    params.fields.push('nodeName', 'currentTime');

    const func = mapping[req.query.name] ? mapping[req.query.name].func : function (item) { return item[req.query.name]; };

    try {
      const result = await Db.searchDStats(params);

      let i, ilen;
      // Keyed by nodeName, which sensors write
      const data = Object.create(null);
      const num = Math.min(Math.floor((req.query.stop - req.query.start) / req.query.step), 100000);

      let mult = 1;
      if (req.query.name === 'freeSpaceM' || req.query.name === 'usedSpaceM') {
        mult = 1000000;
      }

      if (Config.debug > 2) {
        console.log('/api/dstats result', util.inspect(result, false, 50));
      }

      if (result?.data) {
        for (i = 0, ilen = result.data.length; i < ilen; i++) {
          const fields = result.data[i].doc;
          const pos = Math.floor((fields.currentTime - req.query.start) / req.query.step);

          if (data[fields.nodeName] === undefined) {
            data[fields.nodeName] = Array(num).fill(0);
          }
          if (!(pos >= 0 && pos < num)) { continue; }
          data[fields.nodeName][pos] = mult * func(fields);
        }
      }

      if (nodeName === undefined) {
        res.send(data);
      } else {
        if (data[nodeName] === undefined) {
          data[nodeName] = Array(num).fill(0);
        }
        if (nodeName === 'Total' || nodeName === 'Average') {
          delete data[nodeName];
          const data2 = Array(num).fill(0);
          let cnt = 0;
          for (const key in data) {
            for (i = 0; i < num; i++) {
              data2[i] += data[key][i];
            }
            cnt++;
          }
          if (nodeName === 'Average') {
            for (i = 0; i < num; i++) {
              data2[i] /= cnt;
            }
          }
          res.send(data2);
        } else {
          res.send(data[req.query.nodeName]);
        }
      }
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/dstats`, JSON.stringify(params), util.inspect(err, false, 50));
      res.send({});
    }
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/esstats
   *
   * Fetches a list of stats for each OpenSearch/Elasticsearch cluster.
   * @name /esstats
   * @param {string} filter - Search text to filter the list of OpenSearch/Elasticsearch clusters by.
   * @param {string} sortField=nodeName - The field to sort the OpenSearch/Elasticsearch clusters list by.
   * @param {string} desc=false - Whether to return the results in descending order. Defaults to "false".
   * @returns {array} data - List of ES clusters with their corresponding stats.
   * @returns {number} recordsTotal - The total number of ES clusters.
   * @returns {number} recordsFiltered - The number of ES clusters returned in this result.
   */
  static getESStats (req, res) {
    let stats = [];

    Promise.all([
      Db.nodesStatsCache(req.query.cluster),
      Db.nodesInfoCache(req.query.cluster),
      Db.masterCache(req.query.cluster),
      Db.allocation(req.query.cluster),
      Db.getClusterSettingsCache({ flat_settings: true, cluster: req.query.cluster })
    ]).then(([nodesStats, nodesInfo, master, { body: allocation }, { body: settings }]) => {
      const shards = new Map(allocation.map(i => [i.node, parseInt(i.shards, 10)]));

      let ipExcludes = [];
      if (settings.persistent['cluster.routing.allocation.exclude._ip']) {
        ipExcludes = settings.persistent['cluster.routing.allocation.exclude._ip'].split(',');
      }

      let nodeExcludes = [];
      if (settings.persistent['cluster.routing.allocation.exclude._name']) {
        nodeExcludes = settings.persistent['cluster.routing.allocation.exclude._name'].split(',');
      }

      const now = new Date().getTime();
      while (StatsAPIs.#previousNodesStats.length > 1 && StatsAPIs.#previousNodesStats[1].timestamp + 10000 < now) {
        StatsAPIs.#previousNodesStats.shift();
      }

      let regex;
      if (req.query.filter !== undefined) {
        try {
          regex = new RE2(req.query.filter);
        } catch (e) {
          return res.serverError(500, `Regex Error: ${e}`, 'api.stats.regexError', { error: String(e) });
        }
      }

      const nodeKeys = Object.keys(nodesStats.nodes);
      for (let n = 0, nlen = nodeKeys.length; n < nlen; n++) {
        const node = nodesStats.nodes[nodeKeys[n]];

        if (nodeKeys[n] === 'timestamp' || (regex && !node.name.match(regex))) { continue; }

        let read = 0;
        let write = 0;
        let rejected = 0;
        let completed = 0;

        const writeInfo = node.thread_pool.bulk || node.thread_pool.write;

        const oldnode = StatsAPIs.#previousNodesStats[0]?.[nodeKeys[n]];
        if (oldnode !== undefined && node.fs.io_stats !== undefined && oldnode.fs.io_stats !== undefined && 'total' in node.fs.io_stats) {
          const timediffsec = (node.timestamp - oldnode.timestamp) / 1000.0;
          read = Math.max(0, Math.ceil((node.fs.io_stats.total.read_kilobytes - oldnode.fs.io_stats.total.read_kilobytes) / timediffsec * 1024));
          write = Math.max(0, Math.ceil((node.fs.io_stats.total.write_kilobytes - oldnode.fs.io_stats.total.write_kilobytes) / timediffsec * 1024));

          const writeInfoOld = oldnode.thread_pool.bulk || oldnode.thread_pool.write;

          completed = Math.max(0, Math.ceil((writeInfo.completed - writeInfoOld.completed) / timediffsec));
          rejected = Math.max(0, Math.ceil((writeInfo.rejected - writeInfoOld.rejected) / timediffsec));
        }

        const ip = (node.ip ? node.ip.split(':')[0] : node.host);

        let threadpoolInfo;
        let version = '';
        let molochtype;
        let molochzone;
        if (nodesInfo.nodes[nodeKeys[n]]) {
          threadpoolInfo = nodesInfo.nodes[nodeKeys[n]].thread_pool.bulk || nodesInfo.nodes[nodeKeys[n]].thread_pool.write;
          version = nodesInfo.nodes[nodeKeys[n]].version;
          if (nodesInfo.nodes[nodeKeys[n]].attributes) {
            molochtype = nodesInfo.nodes[nodeKeys[n]].attributes.molochtype;
            molochzone = nodesInfo.nodes[nodeKeys[n]].attributes.molochzone;
          }
        } else {
          threadpoolInfo = { queue_size: 0 };
        }

        stats.push({
          name: node.name,
          ip,
          ipExcluded: ipExcludes.includes(ip),
          nodeExcluded: nodeExcludes.includes(node.name),
          storeSize: node.indices.store.size_in_bytes,
          freeSize: node.roles.some(str => str.startsWith('data')) ? node.fs.total.available_in_bytes : 0,
          diskTotal: node.roles.some(str => str.startsWith('data')) ? node.fs.total.total_in_bytes : 0,
          docs: node.indices.docs.count,
          scrolls: node.indices.search.scroll_current,
          searches: node.indices.search.query_current,
          searchesTime: node.indices.search.query_time_in_millis,
          heapSize: node.jvm.mem.heap_used_in_bytes,
          heapMax: node.jvm.mem.heap_max_in_bytes,
          nonHeapSize: node.jvm.mem.non_heap_used_in_bytes,
          uptime: Math.floor(node.jvm.uptime_in_millis / (1000 * 60)),
          cpu: node.process.cpu.percent,
          read,
          write,
          writesRejected: writeInfo.rejected,
          writesCompleted: writeInfo.completed,
          writesRejectedDelta: rejected,
          writesCompletedDelta: completed,
          writesQueueSize: threadpoolInfo.queue_size,
          load: node.os.cpu.load_average['5m'] ?? node.os.cpu.load_average['1m'],
          version,
          molochtype,
          molochzone,
          roles: node.roles,
          isMaster: (master.length > 0 && node.name === master[0].node),
          shards: shards.get(node.name) || 0,
          segments: node.indices.segments.count || 0
        });
      }

      if (req.query.sortField && stats.length > 1) {
        const field = req.query.sortField === 'nodeName' ? 'name' : req.query.sortField;
        if (typeof (stats[0][field]) === 'string') {
          if (req.query.desc === 'true') {
            stats = stats.sort((a, b) => { return b[field].localeCompare(a[field]); });
          } else {
            stats = stats.sort((a, b) => { return a[field].localeCompare(b[field]); });
          }
        } else {
          if (req.query.desc === 'true') {
            stats = stats.sort((a, b) => { return b[field] - a[field]; });
          } else {
            stats = stats.sort((a, b) => { return a[field] - b[field]; });
          }
        }
      }

      // Copy so the shared Db.nodesStats cache entry isn't polluted with a
      // bogus "timestamp" pseudo-node for other consumers
      StatsAPIs.#previousNodesStats.push({ ...nodesStats.nodes, timestamp: new Date().getTime() });

      res.send({
        data: stats,
        recordsFiltered: stats.length,
        recordsTotal: (nodeKeys.includes('timestamp')) ? nodeKeys.length - 1 : nodeKeys.length
      });
    }).catch((err) => {
      console.log(`ERROR - ${req.method} /api/esstats`, util.inspect(err, false, 50));
      return res.send({
        data: [],
        recordsTotal: 0,
        recordsFiltered: 0
      });
    });
  }

  // ES INDICES APIS ----------------------------------------------------------
  /**
   * GET - /api/esindices
   *
   * Fetches a list of OpenSearch/Elasticsearch indices.
   * @name /esindices
   * @param {string} filter - Search text to filter the list of OpenSearch/Elasticsearch indices by.
   * @param {string} sortField=index - The field to sort the OpenSearch/Elasticsearch indices list by.
   * @param {string} desc=false - Whether to return the results in descending order. Defaults to "false".
   * @returns {array} data - List of ES indices with their corresponding stats.
   * @returns {number} recordsTotal - The total number of ES indices.
   * @returns {number} recordsFiltered - The number of ES indices returned in this result.
   */
  static async getESIndices (req, res) {
    if (req.query.sortField !== undefined && typeof req.query.sortField !== 'string') {
      return res.serverError(403, 'Invalid value for sortField');
    }

    try {
      const [indices, indicesSettings] = await Promise.all([
        Db.indicesCache(req.query.cluster),
        Db.indicesSettingsCache(req.query.cluster)
      ]);

      if (!Array.isArray(indices)) {
        return res.serverError(500, 'No results', 'api.stats.noResults');
      }

      let findices = [];

      // filtering
      if (req.query.filter !== undefined) {
        try {
          const regex = new RE2(req.query.filter);
          for (const index of indices) {
            if (!index.index.match(regex)) { continue; }
            findices.push(index);
          }
        } catch (e) {
          return res.serverError(500, `Regex Error: ${e}`, 'api.stats.regexError', { error: String(e) });
        }
      } else {
        findices = indices;
      }

      // Add more fields from indicesSettings
      for (const index of findices) {
        if (!indicesSettings[index.index]) { continue; }

        if (indicesSettings[index.index].settings['index.routing.allocation.require.molochtype']) {
          index.molochtype = indicesSettings[index.index].settings['index.routing.allocation.require.molochtype'];
        }

        if (indicesSettings[index.index].settings['index.routing.allocation.total_shards_per_node']) {
          index.shardsPerNode = indicesSettings[index.index].settings['index.routing.allocation.total_shards_per_node'];
        }

        index.codec = indicesSettings[index.index].settings['index.codec'] || 'default';

        index.creationDate = parseInt(indicesSettings[index.index].settings['index.creation_date']);
        index.versionCreated = parseInt(indicesSettings[index.index].settings['index.version.created']);
        index.docSize = index['docs.count'] === '0' ? 0 : Math.ceil(parseInt(index['store.size']) / parseInt(index['docs.count']));
      }

      // sorting
      const sortField = req.query.sortField || 'index';
      if (sortField === 'index' || sortField === 'status' || sortField === 'health' || sortField === 'codec') {
        if (req.query.desc === 'true') {
          findices = findices.sort((a, b) => { return (b[sortField] ?? '').localeCompare(a[sortField] ?? ''); });
        } else {
          findices = findices.sort((a, b) => { return (a[sortField] ?? '').localeCompare(b[sortField] ?? ''); });
        }
      } else {
        if (req.query.desc === 'true') {
          findices = findices.sort((a, b) => { return b[sortField] - a[sortField]; });
        } else {
          findices = findices.sort((a, b) => { return a[sortField] - b[sortField]; });
        }
      }

      // send result
      return res.send({
        recordsTotal: indices.length,
        recordsFiltered: findices.length,
        data: findices
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/esindices`, util.inspect(err, false, 50));
      return res.send({
        recordsTotal: 0,
        recordsFiltered: 0,
        data: []
      });
    }
  }

  // --------------------------------------------------------------------------
  /**
   * DELETE - /api/esindices/:index
   *
   * Deletes an OpenSearch/Elasticsearch index (admin and remove access only).
   * @name /esindices/:index
   * @returns {boolean} success - Whether the delete index operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async deleteESIndex (req, res) {
    try {
      await Db.deleteIndex([req.params.index], { cluster: req.query.cluster });
      return res.json({ success: true });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/esindices/%s`, ArkimeUtil.sanitizeStr(req.params.index), util.inspect(err, false, 50));
      res.status(404);
      return res.json({ success: false, text: 'Error deleting index', i18n: 'api.stats.errorDeletingIndex' });
    }
  }

  // --------------------------------------------------------------------------
  /**
   * POST - /api/esindices/:index/optimize
   *
   * Optimizes an OpenSearch/Elasticsearch index (admin only).
   * @name /esindices/:index/optimize
   * @returns {boolean} success - Always true, the optimizeIndex function might block. Check the logs for errors.
   */
  static optimizeESIndex (req, res) {
    Db.optimizeIndex([req.params.index], { cluster: req.query.cluster }).catch((err) => {
      console.log(`ERROR - ${req.method} /api/esindices/%s/optimize`, ArkimeUtil.sanitizeStr(req.params.index), util.inspect(err, false, 50));
    });

    // always return successfully right away, optimizeIndex might block
    return res.json({ success: true });
  }

  // --------------------------------------------------------------------------
  /**
   * POST - /api/esindices/:index/close
   *
   * Closes an OpenSearch/Elasticsearch index (admin only).
   * @name /esindices/:index/close
   * @returns {boolean} success - Whether the close index operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async closeESIndex (req, res) {
    if (internals.multiES && req.query.cluster === undefined) {
      return res.serverError(401, 'Not supported in multies', 'api.stats.notSupportedInMulties');
    }

    try {
      await Db.closeIndex([req.params.index], { cluster: req.query.cluster });
      return res.json({ success: true });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/esindices/%s/close`, ArkimeUtil.sanitizeStr(req.params.index), util.inspect(err, false, 50));
      res.status(404);
      return res.json({ success: false, text: 'Error closing index', i18n: 'api.stats.errorClosingIndex' });
    }
  }

  // --------------------------------------------------------------------------
  /**
   * POST - /api/esindices/:index/open
   *
   * Opens an OpenSearch/Elasticsearch index (admin only).
   * @name /esindices/:index/open
   * @returns {boolean} success - Always true, the openIndex function might block. Check the logs for errors.
   */
  static openESIndex (req, res) {
    if (internals.multiES && req.query.cluster === undefined) {
      return res.serverError(401, 'Not supported in multies', 'api.stats.notSupportedInMulties');
    }

    Db.openIndex([req.params.index], { cluster: req.query.cluster }).catch((err) => {
      console.log(`ERROR - ${req.method} /api/esindices/%s/open`, ArkimeUtil.sanitizeStr(req.params.index), util.inspect(err, false, 50));
    });

    // always return successfully right away, openIndex might block
    return res.json({ success: true });
  }

  // --------------------------------------------------------------------------
  /**
   * POST - /api/esindices/:index/shrink
   *
   * Shrinks an OpenSearch/Elasticsearch index (admin only).
   * @name /esindices/:index/shrink
   * @param {string} target - The index name to shrink the index to.
   * @param {number} numShards - The number of shards to shrink the index to.
   * @returns {boolean} success - Whether the shrink operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async shrinkESIndex (req, res) {
    if (internals.multiES && req.query.cluster === undefined) {
      return res.serverError(401, 'Not supported in multies', 'api.stats.notSupportedInMulties');
    }

    if (!req.body) {
      return res.serverError(403, 'Missing body', 'api.stats.missingBody');
    }

    if (!ArkimeUtil.isString(req.body.target)) {
      return res.serverError(403, 'Missing target', 'api.stats.missingTarget');
    }

    const settingsParams = {
      body: {
        'index.routing.allocation.total_shards_per_node': null,
        'index.routing.allocation.require._name': req.body.target,
        'index.blocks.write': true
      },
      cluster: req.query.cluster
    };

    try {
      await Db.setIndexSettings(req.params.index, settingsParams);
      const shrinkParams = {
        body: {
          settings: {
            'index.routing.allocation.require._name': null,
            'index.blocks.write': null,
            'index.codec': 'best_compression',
            'index.number_of_shards': req.body.numShards || 1
          }
        },
        cluster: req.query.cluster
      };

      // wait for no more relocating shards, but give up after ~2 hours so a stuck
      // relocation or repeatedly failing health check doesn't leak the interval forever
      let shrinkCheckAttempts = 0;
      const shrinkCheckMaxAttempts = 720; // 720 * 10s = ~2 hours
      const shrinkCheckInterval = setInterval(() => {
        if (++shrinkCheckAttempts > shrinkCheckMaxAttempts) {
          clearInterval(shrinkCheckInterval);
          console.log(`ERROR - ${req.method} /api/esindices/%s/shrink gave up waiting for relocating shards`, ArkimeUtil.sanitizeStr(req.params.index));
          // roll back the write block and allocation requirement so the index isn't left stuck read-only
          Db.setIndexSettings(req.params.index, {
            body: {
              'index.blocks.write': null,
              'index.routing.allocation.require._name': null
            },
            cluster: req.query.cluster
          }).catch((err) => {
            console.log(`ERROR - ${req.method} /api/esindices/%s/shrink rollback`, ArkimeUtil.sanitizeStr(req.params.index), util.inspect(err, false, 50));
          });
          return;
        }
        Db.healthCache(req.query.cluster).then(async (result) => {
          if (result.relocating_shards === 0) {
            clearInterval(shrinkCheckInterval);
            try {
              await Db.shrinkIndex(req.params.index, shrinkParams);

              const { body: indexResult } = await Db.indices(`${req.params.index}-shrink,${req.params.index}`, req.query.cluster);
              if (indexResult[0] && indexResult[1] &&
                indexResult[0]['docs.count'] === indexResult[1]['docs.count']) {
                await Db.deleteIndex([req.params.index], { cluster: req.query.cluster });
              }
            } catch (err) {
              console.log(`ERROR - ${req.method} /api/esindices/%s/shrink`, ArkimeUtil.sanitizeStr(req.params.index), util.inspect(err, false, 50));
            }
          }
        }).catch((err) => {
          console.log(`ERROR - ${req.method} /api/esindices/%s/shrink healthCache`, ArkimeUtil.sanitizeStr(req.params.index), util.inspect(err, false, 50));
        });
      }, 10000);

      // always return right away, shrinking might take a while
      return res.json({ success: true });
    } catch (err) {
      return res.json({
        success: false,
        text: ArkimeUtil.safeStr(err.message)
      });
    }
  }

  // ES TASK APIS -------------------------------------------------------------
  /**
   * GET - /api/estasks
   *
   * Fetches OpenSearch/Elasticsearch tasks. Their description and headers are only returned to dbAdmin users.
   * @name /estasks
   * @param {string} filter - Search text to filter the list of ES tasks by.
   * @param {string} cancellable=false - Whether to return only cancellable tasks. Default is "false".
   * @param {string} sortField=action - The field to sort the ES task list by.
   * @param {string} desc=false - Whether to return the results in descending order. Defaults to "false".
   * @param {number} size=1000 - The number of ES tasks to return. Defaults to 1000.
   * @returns {array} data - List of ES tasks with their corresponding stats.
   * @returns {number} recordsTotal - The total number of ES tasks.
   * @returns {number} recordsFiltered - The number of ES tasks returned in this result.
   */
  static async getESTasks (req, res) {
    const options = ViewerUtils.addCluster(req.query.cluster);
    try {
      const { body: { tasks } } = await Db.tasks(options);

      let regex;
      if (req.query.filter !== undefined) {
        try {
          regex = new RE2(req.query.filter);
        } catch (e) {
          return res.serverError(500, `Regex Error: ${e}`, 'api.stats.regexError', { error: String(e) });
        }
      }

      const isDbAdmin = req.user.hasRole('dbAdmin');
      let rtasks = [];
      for (const key in tasks) {
        const task = tasks[key];

        task.taskId = key;
        if (task.children) {
          task.childrenCount = task.children.length;
        } else {
          task.childrenCount = 0;
        }
        delete task.children;

        if (req.query.cancellable && req.query.cancellable === 'true') {
          if (!task.cancellable) { continue; }
        }

        if (task.headers['X-Opaque-Id']) {
          const parts = ArkimeUtil.splitRemain(task.headers['X-Opaque-Id'], '::', 1);
          task.user = (parts.length === 1 ? '' : parts[0]);
        } else {
          task.user = '';
        }

        // the query text, same as getDbQueries
        if (!isDbAdmin) {
          delete task.description;
          delete task.headers;
        }

        if (regex && (!task.action.match(regex) && !task.user.match(regex))) { continue; }

        rtasks.push(task);
      }

      const sortField = req.query.sortField || 'action';
      if (sortField === 'action' || sortField === 'user') {
        if (req.query.desc === 'true') {
          rtasks = rtasks.sort((a, b) => { return b[sortField].localeCompare(a[sortField]); });
        } else {
          rtasks = rtasks.sort((a, b) => { return a[sortField].localeCompare(b[sortField]); });
        }
      } else {
        if (req.query.desc === 'true') {
          rtasks = rtasks.sort((a, b) => { return b[sortField] - a[sortField]; });
        } else {
          rtasks = rtasks.sort((a, b) => { return a[sortField] - b[sortField]; });
        }
      }

      const size = parseInt(req.query.size) || 1000;
      if (rtasks.length > size) {
        rtasks = rtasks.slice(0, size);
      }

      return res.send({
        recordsTotal: Object.keys(tasks).length,
        recordsFiltered: rtasks.length,
        data: rtasks
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/estasks`, util.inspect(err, false, 50));
      return res.send({
        data: [],
        recordsTotal: 0,
        recordsFiltered: 0
      });
    }
  }

  // --------------------------------------------------------------------------
  /**
   * POST - /api/estasks/:id/cancel
   *
   * Cancels an OpenSearch/Elasticsearch task (admin only).
   * @name /estasks/:id/cancel
   * @returns {boolean} success - Whether the cancel task operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async cancelESTask (req, res) {
    let taskId;
    if (req.params.id) {
      taskId = req.params.id;
    } else if (req.body && ArkimeUtil.isString(req.body.taskId)) {
      taskId = req.body.taskId;
    } else {
      return res.serverError(403, 'Missing ID of task to cancel', 'api.stats.missingTaskId');
    }

    try {
      const { body: result } = await Db.taskCancel(taskId, req.query.cluster);
      return res.json({ success: true, text: result });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/estasks/%s/cancel`, ArkimeUtil.sanitizeStr(taskId), util.inspect(err, false, 50));
      return ViewerUtils.sendDbError(res, 500, err);
    }
  }

  // --------------------------------------------------------------------------
  /**
   * POST - /api/estasks/:id/cancelwith
   *
   * Cancels an OpenSearch/Elasticsearch task by opaque id. Used to cancel running tasks
   * that a user has created allowing a user to cancel their own tasks.
   * @name /estasks/:id/cancelwith
   * @returns {boolean} success - Whether the cancel task operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async cancelUserESTask (req, res) {
    let cancelId;
    if (req.params.id) {
      cancelId = req.params.id;
    } else if (req.body && ArkimeUtil.isString(req.body.cancelId)) {
      cancelId = req.body.cancelId;
    } else {
      return res.serverError(403, 'Missing ID of task to cancel', 'api.stats.missingTaskId');
    }

    try {
      const { body: result } = await Db.cancelByOpaqueId(`${req.user.userId}::${cancelId}`, req.query.cluster);
      return res.json({ success: true, text: result });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/estasks/%s/cancelwith`, ArkimeUtil.sanitizeStr(cancelId), util.inspect(err, false, 50));
      return ViewerUtils.sendDbError(res, 500, err);
    }
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/db/:db/queries
   *
   * Lists the queries running on a non OpenSearch/Elasticsearch db, like ClickHouse for the sessions. For arkstore they are
   * this viewer's searches.
   * With show it is instead the last or slowest queries this viewer finished since it started, for OpenSearch/Elasticsearch,
   * ClickHouse and arkstore sessions.
   * The query text and error are only returned to dbAdmin users.
   * @name /db/:db/queries
   * @param {string} db - The db, sessions, cluster or users.
   * @param {string} show=running - Which queries: running, recent (the last 100) or slowest (the slowest 25).
   * @param {string} filter - A regex to filter the user, db user, query or error by.
   * @param {string} sortField=elapsed - The field to sort by.
   * @param {boolean} desc=true - Sort descending.
   * @returns {Array} data - The queries: id, user, dbUser, app, state, elapsed, rowsRead, bytesRead, memory, indices, cancelled, query, each backend fills what it can. Finished ones also have time (when it started, ms since epoch), responseBytes and error, and their state is finished, failed or cancelled. OpenSearch/Elasticsearch ones have took (seconds), hits, shards, shardsFailed and timedOut.
   * @returns {number} recordsTotal - The number of queries before the filter.
   * @returns {number} recordsFiltered - The number of queries returned.
   */
  static async getDbQueries (req, res) {
    const finished = ['recent', 'slowest'].includes(req.query.show);
    const impl = finished ? Db.queryLogDb(req.params.db) : Db.adminDb(req.params.db);
    if (!impl || (!finished && typeof impl.adminQueries !== 'function')) { return res.serverError(404, 'Unknown db', 'api.stats.unknownDb'); }

    let regex;
    if (ArkimeUtil.isString(req.query.filter) && req.query.filter !== '') {
      try {
        regex = new RE2(req.query.filter);
      } catch (e) {
        return res.serverError(400, `Regex Error: ${e}`, 'api.stats.regexError', { error: String(e) });
      }
    }

    try {
      const queries = finished ? impl.adminQueryLog(req.query.show) : await impl.adminQueries();
      const isDbAdmin = req.user.hasRole('dbAdmin');
      let data = queries.filter(q => !regex || regex.test(q.user ?? '') || regex.test(q.dbUser ?? '') || regex.test(q.app ?? '') || (isDbAdmin && (regex.test(q.query ?? '') || regex.test(q.error ?? ''))));
      if (!isDbAdmin) { data.forEach((q) => { delete q.query; delete q.error; }); }

      const sortField = (finished ? impl.adminLogFields : impl.adminFields)?.includes(req.query.sortField) ? req.query.sortField : 'elapsed';
      const dir = req.query.desc === 'false' ? 1 : -1;
      data.sort((a, b) => dir * (typeof a[sortField] === 'string' ? a[sortField].localeCompare(b[sortField] ?? '') : (a[sortField] ?? 0) - (b[sortField] ?? 0)));
      data = data.slice(0, Math.min(Math.max(parseInt(req.query.size) || 500, 1), 10000));

      return res.send({ recordsTotal: queries.length, recordsFiltered: data.length, data });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/db/%s/queries`, ArkimeUtil.sanitizeStr(req.params.db), util.inspect(err, false, 50));
      return ViewerUtils.sendDbError(res, 500, err);
    }
  }

  // --------------------------------------------------------------------------
  /**
   * POST - /api/db/:db/queries/:id/kill
   *
   * Kills a query running on a non OpenSearch/Elasticsearch db (dbAdmin only).
   * @name /db/:db/queries/:id/kill
   * @param {string} db - The db, sessions, cluster or users.
   * @param {string} id - The query id from /api/db/:db/queries.
   * @returns {boolean} success - Whether the query was found and killed.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async killDbQuery (req, res) {
    const impl = Db.adminDb(req.params.db);
    if (typeof impl?.adminKillQuery !== 'function') { return res.serverError(404, 'Unknown db', 'api.stats.unknownDb'); }
    if (!ArkimeUtil.isString(req.params.id) || req.params.id.length > 1000) {
      return res.serverError(400, 'Missing ID of query to kill', 'api.stats.missingQueryId');
    }

    try {
      if (!await impl.adminKillQuery(req.params.id)) {
        return res.serverError(404, 'Query not found', 'api.stats.queryNotFound');
      }
      return res.json({ success: true, text: 'Query killed', i18n: 'api.stats.queryKilled' });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/db/%s/queries/%s/kill`, ArkimeUtil.sanitizeStr(req.params.db), ArkimeUtil.sanitizeStr(req.params.id), util.inspect(err, false, 50));
      return ViewerUtils.sendDbError(res, 500, err);
    }
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/db/:db/tables
   *
   * Lists the tables, or for ClickHouse the table partitions and for arkstore the indices, of a non OpenSearch/Elasticsearch db.
   * @name /db/:db/tables
   * @param {string} db - The db, sessions, cluster or users.
   * @param {string} filter - A regex to filter the table or partition by.
   * @param {string} sortField=table - The field to sort by.
   * @param {boolean} desc=false - Sort descending.
   * @returns {Array} data - The tables, each backend fills the fields it has: id, table, partition, rows, parts,
   *   patchParts, dead, bytes, compressed, uncompressed, tableBytes, indexBytes, memory, cached, first, last, modified,
   *   lastVacuum, lastAnalyze, sessions, deleted, segments, bytesPerSession, error.
   * @returns {number} recordsTotal - The number of tables.
   * @returns {number} recordsFiltered - The number of tables returned.
   */
  static async getDbTables (req, res) {
    const impl = Db.adminDb(req.params.db);
    if (typeof impl?.adminTables !== 'function') { return res.serverError(404, 'Unknown db', 'api.stats.unknownDb'); }

    let regex;
    if (ArkimeUtil.isString(req.query.filter) && req.query.filter !== '') {
      try {
        regex = new RE2(req.query.filter);
      } catch (e) {
        return res.serverError(400, `Regex Error: ${e}`, 'api.stats.regexError', { error: String(e) });
      }
    }

    try {
      const tables = await impl.adminTables();
      let data = tables.filter(t => !regex || regex.test(t.table) || regex.test(t.partition ?? ''));
      const sortField = impl.adminTableFields?.includes(req.query.sortField) ? req.query.sortField : 'table';
      const dir = req.query.desc === 'true' ? -1 : 1;
      data.sort((a, b) => {
        const av = a[sortField] ?? (typeof b[sortField] === 'string' ? '' : 0);
        const bv = b[sortField] ?? (typeof a[sortField] === 'string' ? '' : 0);
        const cmp = typeof av === 'string' ? av.localeCompare(bv) : av - bv;
        return dir * (cmp || (a.partition ?? '').localeCompare(b.partition ?? ''));
      });
      data = data.slice(0, Math.min(Math.max(parseInt(req.query.size) || 10000, 1), 10000));

      return res.send({ recordsTotal: tables.length, recordsFiltered: data.length, data });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/db/%s/tables`, ArkimeUtil.sanitizeStr(req.params.db), util.inspect(err, false, 50));
      return ViewerUtils.sendDbError(res, 500, err);
    }
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/db/:db/stats
   *
   * How a non OpenSearch/Elasticsearch db is doing, arkstore for the sessions and SQLite for the cluster and users have
   * this. arkstore's memory, searches and caches are for the viewer answering, each one has its own.
   * @name /db/:db/stats
   * @param {string} db - The db, sessions, cluster or users.
   * @returns {number} since - arkstore: when the counts started, in ms.
   * @returns {object} storage - bytes, diskFree, diskTotal. arkstore adds indices, badIndices, segments, sessions, first, last, and dir for dbAdmin users.
   *   SQLite adds unused, wal, and file for dbAdmin users.
   * @returns {object} memory - arkstore: rss, limit, heapUsed, caches, cachesMax, reserved, in bytes.
   * @returns {object} searches - arkstore: running, queued, waiting, threads, finished, failed, cancelled, avgMs, maxMs.
   * @returns {Array} caches - arkstore: each cache's name, bytes, max, entries, hits, misses, evictions.
   * @returns {object} database - SQLite: version, journalMode, pageSize, pages, modified.
   * @returns {Array} tables - SQLite: each table's name, rows, tableBytes, indexBytes, biggest first, null if they couldn't be counted.
   * @returns {number} tablesAt - SQLite: when the tables were counted, in ms, a count is reused for a minute or more.
   */
  static async getDbStats (req, res) {
    const impl = Db.adminDb(req.params.db);
    if (typeof impl?.adminStats !== 'function') { return res.serverError(404, 'Unknown db', 'api.stats.unknownDb'); }

    try {
      const stats = await impl.adminStats();
      if (!req.user.hasRole('dbAdmin')) {
        delete stats.storage.dir;
        delete stats.storage.file;
      }
      return res.send(stats);
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/db/%s/stats`, ArkimeUtil.sanitizeStr(req.params.db), util.inspect(err, false, 50));
      return ViewerUtils.sendDbError(res, 500, err);
    }
  }

  // --------------------------------------------------------------------------
  /**
   * POST - /api/db/:db/tables/:id/:action
   * DELETE - /api/db/:db/tables/:id
   *
   * Runs an action on a table or partition of a non OpenSearch/Elasticsearch db (dbAdmin only), the DELETE drops it
   * and also needs removeEnabled. ClickHouse can optimize and drop partitions, arkstore can drop indices, Postgres
   * can vacuum tables.
   * @name /db/:db/tables/:id/:action
   * @param {string} db - The db, sessions, cluster or users.
   * @param {string} id - The table id from /api/db/:db/tables.
   * @param {string} action - optimize or vacuum, the ones the db supports.
   * @returns {boolean} success - Whether the action ran (an optimize or vacuum is only started).
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async dbTableAction (req, res) {
    // Only the DELETE route, which also needs removeEnabled, drops
    const action = req.method === 'DELETE' ? 'drop' : req.params.action;
    const impl = Db.adminDb(req.params.db);
    if ((req.method !== 'DELETE' && action === 'drop') || !impl?.adminTableActions?.includes(action)) { return res.serverError(404, 'Unknown db or action', 'api.stats.unknownDbOrAction'); }
    if (!ArkimeUtil.isString(req.params.id) || req.params.id.length > 2000) {
      return res.serverError(400, 'Missing table id', 'api.stats.missingTableId');
    }

    try {
      if (!await impl.adminTableAction(req.params.id, action)) {
        return res.serverError(404, 'Table not found', 'api.stats.tableNotFound');
      }
      return res.json({
        success: true,
        text: `${action} ${action === 'drop' ? 'done' : 'started'}`,
        i18n: action === 'drop' ? 'api.stats.tableActionDone' : 'api.stats.tableActionStarted',
        i18nParams: { action }
      });
    } catch (err) {
      if (err.statusCode === 409) { return res.serverError(409, err.message, err.i18n, err.i18nParams); }
      console.log(`ERROR - ${req.method} /api/db/%s/tables/%s %s`, ArkimeUtil.sanitizeStr(req.params.db), ArkimeUtil.sanitizeStr(req.params.id), action, util.inspect(err, false, 50));
      return ViewerUtils.sendDbError(res, 500, err);
    }
  }

  // --------------------------------------------------------------------------
  /**
   * POST - /api/estasks/cancelall
   *
   * Cancels all running OpenSearch/Elasticsearch tasks (admin only).
   * @name /estasks/cancelall
   * @returns {boolean} success - Whether the cancel all tasks operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async cancelAllESTasks (req, res) {
    try {
      const { body: result } = await Db.taskCancel(undefined, req.query.cluster);
      return res.json({ success: true, text: result });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/estasks/cancelall`, util.inspect(err, false, 50));
      return ViewerUtils.sendDbError(res, 500, err);
    }
  }

  // ES ADMIN APIS ------------------------------------------------------------
  /**
   * GET - /api/esadmin
   *
   * Fetches all OpenSearch/Elasticsearch settings that a user can change (requires the dbAdmin role).
   * @name /esadmin
   * @returns {array} settings - List of ES settings that a user can change
   */
  static async getESAdminSettings (req, res) {
    let prefix = internals.prefix;
    if (req.query.cluster) {
      const details = await Db.getClusterDetails();
      prefix = details.body?.prefix[req.query.cluster];
    }

    Promise.all([
      Db.getClusterSettings({ flat_settings: true, include_defaults: true, cluster: req.query.cluster }),
      Db.getILMPolicy(req.query.cluster),
      Db.getTemplate('sessions3_template', req.query.cluster)
    ]).then(([{ body: settings }, ilm, { body: template }]) => {
      const rsettings = [];

      function getValue (key) {
        return settings.transient[key] || settings.persistent[key] || settings.defaults[key];
      }

      function addSetting (key, type, settingName, url, regex, current) {
        if (current === undefined) { current = getValue(key); }
        if (current === undefined) { return; }
        rsettings.push({ key, current, name: settingName, type, url, regex });
      }

      addSetting('search.max_buckets', 'Integer',
        'Max Aggregation Size',
        'https://www.elastic.co/guide/en/elasticsearch/reference/current/search-aggregations-bucket.html',
        '^(|null|\\d+)$');

      addSetting('search.max_open_scroll_context', 'Integer',
        'Max Number of Scrolls',
        'https://www.elastic.co/docs/reference/elasticsearch/rest-apis/paginate-search-results',
        '^(|null|\\d+)$');

      addSetting('arkime.disk.watermarks', '3 Percent or Byte Values',
        'Disk Watermark Low,High,Flood',
        'https://www.elastic.co/guide/en/elasticsearch/reference/current/disk-allocator.html',
        '^(|null|\\d*\\.?\\d+(%|b|kb|mb|gb|tb|pb),\\d*\\.?\\d+(%|b|kb|mb|gb|tb|pb),\\d*\\.?\\d+(%|b|kb|mb|gb|tb|pb))$',
        getValue('cluster.routing.allocation.disk.watermark.low') + ',' +
        getValue('cluster.routing.allocation.disk.watermark.high') + ',' +
        getValue('cluster.routing.allocation.disk.watermark.flood_stage')
      );

      addSetting('cluster.routing.allocation.enable', 'Mode',
        'Allocation Mode',
        'https://www.elastic.co/guide/en/elasticsearch/reference/current/shards-allocation.html',
        '^(all|primaries|new_primaries|none)$');

      addSetting('cluster.routing.allocation.cluster_concurrent_rebalance', 'Integer',
        'Concurrent Rebalances',
        'https://www.elastic.co/guide/en/elasticsearch/reference/current/shards-allocation.html',
        '^(|null|\\d+)$');

      addSetting('cluster.routing.allocation.node_concurrent_recoveries', 'Integer',
        'Concurrent Recoveries',
        'https://www.elastic.co/guide/en/elasticsearch/reference/current/shards-allocation.html',
        '^(|null|\\d+)$');

      addSetting('cluster.routing.allocation.node_initial_primaries_recoveries', 'Integer',
        'Initial Primaries Recoveries',
        'https://www.elastic.co/guide/en/elasticsearch/reference/current/shards-allocation.html',
        '^(|null|\\d+)$');

      addSetting('cluster.max_shards_per_node', 'Integer',
        'Max Shards per Node',
        'https://www.elastic.co/guide/en/elasticsearch/reference/master/misc-cluster.html',
        '^(|null|\\d+)$');

      addSetting('indices.recovery.max_bytes_per_sec', 'Byte Value',
        'Recovery Max Bytes per Second',
        'https://www.elastic.co/guide/en/elasticsearch/reference/current/recovery.html',
        '^(|null|\\d+(b|kb|mb|gb|tb|pb))$');

      addSetting('cluster.routing.allocation.awareness.attributes', 'List of Attributes',
        'Shard Allocation Awareness',
        'https://www.elastic.co/guide/en/elasticsearch/reference/current/allocation-awareness.html',
        '^(|null|[a-z0-9_,-]+)$');

      addSetting('indices.breaker.total.limit', 'Percent',
        'Breaker - Total Limit',
        'https://www.elastic.co/guide/en/elasticsearch/reference/current/circuit-breaker.html',
        '^(|null|\\d+%)$');

      addSetting('indices.breaker.fielddata.limit', 'Percent',
        'Breaker - Field data',
        'https://www.elastic.co/guide/en/elasticsearch/reference/current/circuit-breaker.html',
        '^(|null|\\d+%)$');

      addSetting('arkime.sessions.shards', 'Integer',
        'Sessions - Number of shards for FUTURE sessions3 indices',
        'https://www.elastic.co/guide/en/elasticsearch/reference/current/index-modules.html#index-number-of-shards',
        '^\\d+$',
        template[`${prefix}sessions3_template`].settings['index.number_of_shards']);

      addSetting('arkime.sessions.replicas', 'Integer',
        'Sessions - Number of replicas for FUTURE sessions3 indices',
        'https://www.elastic.co/guide/en/elasticsearch/reference/current/index-modules.html#index-number-of-replicas',
        '^\\d+$',
        template[`${prefix}sessions3_template`].settings['index.number_of_replicas'] || 0);

      addSetting('arkime.sessions.shards_per_node', 'Empty or Integer',
        'Sessions - Number of shards_per_node for FUTURE sessions3 indices',
        'https://www.elastic.co/guide/en/elasticsearch/reference/current/allocation-total-shards.html',
        '^(|\\d+)$',
        template[`${prefix}sessions3_template`].settings['index.routing.allocation.total_shards_per_node'] || '');

      function addIlm (key, current, ilmName, type, regex) {
        rsettings.push({ key, current, name: ilmName, type, url: 'https://arkime.com/faq#ilm', regex });
      }

      if (ilm[`${prefix}molochsessions`]) {
        const silm = ilm[`${prefix}molochsessions`];
        addIlm('arkime.ilm.sessions.forceTime', silm.policy.phases.warm.min_age,
          'ILM - Move to warm after', 'Time String', '^\\d+[hd]$');
        addIlm('arkime.ilm.sessions.replicas', silm.policy.phases.warm.actions.allocate.number_of_replicas,
          'ILM - Number of replicas after setting to warm', 'Integer', '^\\d$');
        addIlm('arkime.ilm.sessions.segments', silm.policy.phases.warm.actions.forcemerge.max_num_segments,
          'ILM - Number of segments after setting to warm', 'Integer', '^\\d$');
        addIlm('arkime.ilm.sessions.deleteTime', silm.policy.phases.delete.min_age,
          'ILM - Delete session index after', 'Time String', '^\\d+[hd]$');
      }

      if (ilm[`${prefix}molochhistory`]) {
        const hilm = ilm[`${prefix}molochhistory`];
        addIlm('arkime.ilm.history.deleteTime', hilm.policy.phases.delete.min_age,
          'ILM - Delete History index after', 'Time String', '^\\d+[hd]$');
      }

      return res.send(rsettings);
    });
  }

  // --------------------------------------------------------------------------
  /**
   * POST - /api/esadmin/set
   *
   * Sets OpenSearch/Elasticsearch settings (requires the dbAdmin role).
   * @name /esadmin/set
   * @returns {boolean} success - Whether saving the settings was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async setESAdminSettings (req, res) {
    if (!ArkimeUtil.isString(req.body.key)) { return res.serverError(500, 'Missing key', 'api.stats.missingKey'); }
    if (!ArkimeUtil.isString(req.body.value, 0)) { return res.serverError(500, 'Missing value', 'api.stats.missingValue'); }

    let prefix = internals.prefix;
    if (req.query.cluster) {
      const details = await Db.getClusterDetails();
      prefix = details.body?.prefix[req.query.cluster];
    }

    // Convert null string to null
    if (req.body.value === 'null') { req.body.value = null; }

    // Must set all 3 at once because of ES bug/feature
    if (req.body.key === 'arkime.disk.watermarks') {
      const query = { body: { persistent: {} }, cluster: req.query.cluster };
      if (req.body.value === '' || req.body.value === null) {
        query.body.persistent['cluster.routing.allocation.disk.watermark.low'] = null;
        query.body.persistent['cluster.routing.allocation.disk.watermark.high'] = null;
        query.body.persistent['cluster.routing.allocation.disk.watermark.flood_stage'] = null;
      } else {
        const parts = req.body.value.split(',');
        if (parts.length !== 3) {
          return res.serverError(500, 'Must be 3 pieces of info', 'api.stats.mustBeThreePieces');
        }

        query.body.persistent['cluster.routing.allocation.disk.watermark.low'] = parts[0];
        query.body.persistent['cluster.routing.allocation.disk.watermark.high'] = parts[1];
        query.body.persistent['cluster.routing.allocation.disk.watermark.flood_stage'] = parts[2];
      }

      try {
        await Db.putClusterSettings(query);
        return res.json({
          success: true,
          text: 'Successfully set settings',
          i18n: 'api.stats.settingsSet'
        });
      } catch (err) {
        console.log(`ERROR - ${req.method} /api/esadmin/set`, util.inspect(err, false, 50));
        return res.serverError(500, 'Set failed', 'api.stats.setFailed');
      }
    }

    if (req.body.key.startsWith('arkime.ilm')) {
      try {
        const [ilm] = await Promise.all([Db.getILMPolicy(req.query.cluster)]);
        const silm = ilm[`${prefix}molochsessions`];
        const hilm = ilm[`${prefix}molochhistory`];

        if (silm === undefined || hilm === undefined) {
          return res.serverError(500, `ILM isn't configured`, 'api.stats.ilmNotConfigured');
        }

        switch (req.body.key) {
        case 'arkime.ilm.sessions.forceTime':
          silm.policy.phases.warm.min_age = req.body.value;
          break;
        case 'arkime.ilm.sessions.replicas':
          silm.policy.phases.warm.actions.allocate.number_of_replicas = parseInt(req.body.value || 0, 10);
          break;
        case 'arkime.ilm.sessions.segments':
          silm.policy.phases.warm.actions.forcemerge.max_num_segments = parseInt(req.body.value || 0, 10);
          break;
        case 'arkime.ilm.sessions.deleteTime':
          silm.policy.phases.delete.min_age = req.body.value;
          break;
        case 'arkime.ilm.history.deleteTime':
          hilm.policy.phases.delete.min_age = req.body.value;
          break;
        default:
          return res.serverError(500, 'Unknown field', 'api.stats.unknownField');
        }
        if (req.body.key.startsWith('arkime.ilm.history')) {
          await Db.setILMPolicy(`${prefix}molochhistory`, hilm, req.query.cluster);
        } else {
          await Db.setILMPolicy(`${prefix}molochsessions`, silm, req.query.cluster);
        }
        return res.json({ success: true, text: 'Set', i18n: 'api.stats.set' });
      } catch (err) {
        console.log(`ERROR - ${req.method} /api/esadmin/set (ilm)`, util.inspect(err, false, 50));
        return res.serverError(500, 'Set failed', 'api.stats.setFailed');
      }
    }

    if (req.body.key.startsWith('arkime.sessions')) {
      try {
        const [{ body: template }] = await Promise.all([Db.getTemplate('sessions3_template', req.query.cluster)]);
        switch (req.body.key) {
        case 'arkime.sessions.shards':
          template[`${prefix}sessions3_template`].settings['index.number_of_shards'] = req.body.value;
          break;
        case 'arkime.sessions.replicas':
          template[`${prefix}sessions3_template`].settings['index.number_of_replicas'] = req.body.value;
          break;
        case 'arkime.sessions.shards_per_node':
          if (req.body.value === '') {
            delete template[`${prefix}sessions3_template`].settings['index.routing.allocation.total_shards_per_node'];
          } else {
            template[`${prefix}sessions3_template`].settings['index.routing.allocation.total_shards_per_node'] = req.body.value;
          }
          break;
        default:
          return res.serverError(500, 'Unknown field', 'api.stats.unknownField');
        }
        await Db.putTemplate('sessions3_template', template[`${prefix}sessions3_template`], req.query.cluster);
        return res.json({ success: true, text: 'Successfully set settings', i18n: 'api.stats.settingsSet' });
      } catch (err) {
        console.log(`ERROR - ${req.method} /api/esadmin/set (sessions)`, util.inspect(err, false, 50));
        return res.serverError(500, 'Set failed', 'api.stats.setFailed');
      }
    }

    const clusterQuery = { body: { persistent: {} }, cluster: req.query.cluster };
    clusterQuery.body.persistent[req.body.key] = req.body.value || null;

    try {
      await Db.putClusterSettings(clusterQuery);
      return res.send({
        success: true,
        text: 'Successfully set settings',
        i18n: 'api.stats.settingsSet'
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/esadmin/set`, util.inspect(err, false, 50));
      return res.serverError(500, 'Set failed', 'api.stats.setFailed');
    }
  }

  // --------------------------------------------------------------------------
  /**
   * POST - /api/esadmin/reroute
   *
   * Try to restart any shard migrations that have failed or paused (requires the dbAdmin role).
   * @name /esadmin/reroute
   * @returns {boolean} success - Whether the reroute was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async rerouteES (req, res) {
    try {
      await Db.reroute(req.query.cluster);
      return res.json({ success: true, text: 'Reroute successful', i18n: 'api.stats.rerouteSuccessful' });
    } catch (err) {
      return res.json({ success: false, text: 'Reroute failed', i18n: 'api.stats.rerouteFailed' });
    }
  }

  // --------------------------------------------------------------------------
  /**
   * POST - /api/esadmin/flush
   *
   * Flush and refresh any data waiting in OpenSearch/Elasticsearch to disk (requires the dbAdmin role).
   * @name /esadmin/flush
   * @returns {boolean} success - Always true
   * @returns {string} text - The success message to (optionally) display to the user.
   */
  static flushES (req, res) {
    Db.refresh('*', req.query.cluster).catch((err) => {
      console.log(`ERROR - ${req.method} /api/esadmin/flush (refresh)`, util.inspect(err, false, 50));
    });
    Db.flush('*', req.query.cluster).catch((err) => {
      console.log(`ERROR - ${req.method} /api/esadmin/flush (flush)`, util.inspect(err, false, 50));
    });
    return res.json({ success: true, text: 'Flushed', i18n: 'api.stats.flushed' });
  }

  // --------------------------------------------------------------------------
  /**
   * POST - /api/esadmin/unflood
   *
   * Try and clear any indices marked as flooded (requires the dbAdmin role).
   * @name /esadmin/unflood
   * @returns {boolean} success - Always true
   * @returns {string} text - The success message to (optionally) display to the user.
   */
  static unfloodES (req, res) {
    Db.setIndexSettings('*', {
      body: { 'index.blocks.read_only_allow_delete': null },
      cluster: req.query.cluster
    }).catch((err) => {
      console.log(`ERROR - ${req.method} /api/esadmin/unflood`, util.inspect(err, false, 50));
    });
    return res.json({ success: true, text: 'Unflooded', i18n: 'api.stats.unflooded' });
  }

  // --------------------------------------------------------------------------
  /**
   * POST - /api/esadmin/clearcache
   *
   * Try and clear the cache for all indices (requires the dbAdmin role).
   * @name /esadmin/clearcache
   * @returns {boolean} success - Whether clearing the cache was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async clearCacheES (req, res) {
    try {
      const { body: data } = await Db.clearCache(req.query.cluster);
      return res.json({
        success: true,
        text: `Cache cleared: ${data._shards.successful} of ${data._shards.total} shards successful, with ${data._shards.failed} failing`,
        i18n: 'api.stats.cacheCleared',
        i18nParams: { successful: data._shards.successful, total: data._shards.total, failed: data._shards.failed }
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/esadmin/clearcache`, util.inspect(err, false, 50));
      return ViewerUtils.sendDbError(res, 500, err);
    }
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/esadmin/allocation
   *
   * Provides an explanation for shard allocation in the cluster (requires the dbAdmin role).
   * Returns details about why shards are assigned or unassigned.
   * @name /esadmin/allocation
   * @param {string} index - Optional specific index name to explain
   * @param {number} shard - Optional specific shard number to explain
   * @param {boolean} primary - Optional whether the shard is primary (true) or replica (false)
   * @returns {object} allocation - The cluster allocation explanation including node decisions and shard state
   */
  static async getAllocationExplain (req, res) {
    try {
      const { body: data } = await Db.allocationExplain(
        req.query.cluster,
        req.query.index,
        req.query.shard,
        req.query.primary
      );
      return res.send(data);
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/esadmin/allocation`, util.inspect(err, false, 50));
      return ViewerUtils.sendDbError(res, 500, err);
    }
  }

  // ES SHARD APIS ------------------------------------------------------------
  /**
   * GET - /api/esshards
   *
   * Fetches all OpenSearch/Elasticsearch shards
   * @name /esshards
   * @param {string} filter - Search text to filter the list of OpenSearch/Elasticsearch shards by.
   * @param {string} show=all - Which types of shard to show. Options include:
     all - show all shards.
     notstarted - show unstarted shards.
     INITIALIZING - show initializing shards.
     RELOCATING - show relocating shards.
     UNASSIGNED - show unassigned shards.
   * @param {string} desc=false - Whether to return the results in descending order. Defaults to "false".
   * @returns {array} nodes - List of ES data nodes.
   * @returns {array} indices - List of ES indices.
   * @returns {array} nodeExcludes - List of node names that disallow the allocation of shards.
   * @returns {array} ipExcludes - List of node ips that disallow the allocation of shards.
   */
  static getESShards (req, res) {
    const options = ViewerUtils.addCluster(req.query.cluster, { flat_settings: true });
    Promise.all([
      Db.shards(options.cluster ? { cluster: options.cluster } : undefined),
      Db.getClusterSettingsCache(options),
      Db.loadESId2Info(options.cluster)
    ]).then(([{ body: shards }, { body: settings }]) => {
      if (!Array.isArray(shards)) {
        return res.serverError(500, 'No results', 'api.stats.noResults');
      }
      let ipExcludes = [];
      if (settings.persistent['cluster.routing.allocation.exclude._ip']) {
        ipExcludes = settings.persistent['cluster.routing.allocation.exclude._ip'].split(',');
      }

      let nodeExcludes = [];
      if (settings.persistent['cluster.routing.allocation.exclude._name']) {
        nodeExcludes = settings.persistent['cluster.routing.allocation.exclude._name'].split(',');
      }

      let regex;
      if (req.query.filter !== undefined) {
        try {
          regex = new RE2(req.query.filter.toLowerCase());
        } catch (e) {
          return res.serverError(500, `Regex Error: ${e}`, 'api.stats.regexError', { error: String(e) });
        }
      }

      const result = {};
      const nodes = {};

      for (const shard of shards) {
        if (shard.node === null || shard.node === 'null') {
          if (shard.ud && shard.ud.startsWith('node_left [')) {
            shard.oldNode = Db.getESId2Node(shard.ud.substring(11, shard.ud.length - 1), options.cluster);
          }
          shard.node = 'Unassigned';
        }

        if (!(req.query.show === 'all' ||
          shard.state === req.query.show || //  Show only matching stage
          (shard.state !== 'STARTED' && req.query.show === 'notstarted'))) {
          continue;
        }

        if (regex && !shard.index.toLowerCase().match(regex) && !shard.node.toLowerCase().match(regex)) { continue; }

        if (result[shard.index] === undefined) {
          result[shard.index] = { name: shard.index, nodes: {} };
        }
        if (result[shard.index].nodes[shard.node] === undefined) {
          result[shard.index].nodes[shard.node] = [];
        }
        result[shard.index].nodes[shard.node].push(shard);
        nodes[shard.node] = { ip: shard.ip, ipExcluded: ipExcludes.includes(shard.ip), nodeExcluded: nodeExcludes.includes(shard.node) };

        result[shard.index].nodes[shard.node]
          .sort((a, b) => {
            return a.shard - b.shard;
          });

        delete shard.node;
        delete shard.index;
      }

      let indices = Object.keys(result).map((k) => result[k]);
      if (req.query.desc === 'true') {
        indices = indices.sort((a, b) => {
          return b.name.localeCompare(a.name);
        });
      } else {
        indices = indices.sort((a, b) => {
          return a.name.localeCompare(b.name);
        });
      }

      res.send({
        nodes,
        indices,
        nodeExcludes,
        ipExcludes
      });
    });
  }

  // --------------------------------------------------------------------------
  /**
   * POST - /api/esshards/:type/:value/exclude
   *
   * Exclude OpenSearch/Elasticsearch node by ip or name (admin only).
   * @name /esshards/:type/:value/exclude
   * @returns {boolean} success - Whether exclude node operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async excludeESShard (req, res) {
    if (internals.multiES && req.query.cluster === undefined) {
      return res.serverError(401, 'Not supported in multies', 'api.stats.notSupportedInMulties');
    }

    try {
      const { body: settings } = await Db.getClusterSettings({ flat_settings: true, cluster: req.query.cluster });
      let exclude = [];
      let settingName;

      if (req.params.type === 'ip') {
        settingName = 'cluster.routing.allocation.exclude._ip';
      } else if (req.params.type === 'name') {
        settingName = 'cluster.routing.allocation.exclude._name';
      } else {
        return res.serverError(403, 'Unknown exclude type', 'api.stats.unknownExcludeType');
      }

      if (settings.persistent[settingName]) {
        exclude = settings.persistent[settingName].split(',');
      }

      if (!exclude.includes(req.params.value)) {
        exclude.push(req.params.value);
      }

      const query = { body: { persistent: {} }, cluster: req.query.cluster };
      query.body.persistent[settingName] = exclude.join(',');

      await Db.putClusterSettings(query);
      return res.json({
        success: true,
        text: 'Successfully excluded node',
        i18n: 'api.stats.nodeExcluded'
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/esshards/%s/%s/exclude`, ArkimeUtil.sanitizeStr(req.params.type), ArkimeUtil.sanitizeStr(req.params.value), util.inspect(err, false, 50));
      return res.serverError(500, 'Node exclusion failed', 'api.stats.nodeExclusionFailed');
    }
  }

  // --------------------------------------------------------------------------
  /**
   * POST - /api/esshards/:type/:value/include
   *
   * Include OpenSearch/Elasticsearch node by ip or name (admin only).
   * @name /esshards/:type/:value/include
   * @returns {boolean} success - Whether include node operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async includeESShard (req, res) {
    if (internals.multiES && req.query.cluster === undefined) {
      return res.serverError(401, 'Not supported in multies', 'api.stats.notSupportedInMulties');
    }

    try {
      const { body: settings } = await Db.getClusterSettings({ flat_settings: true, cluster: req.query.cluster });
      let exclude = [];
      let settingName;

      if (req.params.type === 'ip') {
        settingName = 'cluster.routing.allocation.exclude._ip';
      } else if (req.params.type === 'name') {
        settingName = 'cluster.routing.allocation.exclude._name';
      } else {
        return res.serverError(403, 'Unknown include type', 'api.stats.unknownIncludeType');
      }

      if (settings.persistent[settingName]) {
        exclude = settings.persistent[settingName].split(',');
      }

      const pos = exclude.indexOf(req.params.value);
      if (pos > -1) {
        exclude.splice(pos, 1);
      }

      const query = { body: { persistent: {} }, cluster: req.query.cluster };
      query.body.persistent[settingName] = exclude.join(',');

      await Db.putClusterSettings(query);
      return res.json({
        success: true,
        text: 'Successfully included node',
        i18n: 'api.stats.nodeIncluded'
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/esshards/%s/%s/include`, ArkimeUtil.sanitizeStr(req.params.type), ArkimeUtil.sanitizeStr(req.params.value), util.inspect(err, false, 50));
      return res.serverError(500, 'Node inclusion failed', 'api.stats.nodeInclusionFailed');
    }
  }

  // --------------------------------------------------------------------------
  /**
   * POST - /api/esshards/:index/:shard/delete
   *
   * Deletes an OpenSearch/Elasticsearch shard (admin only).
   * @name /esshards/:index/:shard/delete
   * @returns {boolean} success - Whether the delete shard operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async deleteESShard (req, res) {
    if (internals.multiES && req.query.cluster === undefined) {
      return res.serverError(401, 'Missing cluster in multiES mode', 'api.stats.missingCluster');
    }

    try {
      const shardNum = parseInt(req.params.shard, 10);
      if (isNaN(shardNum)) {
        return res.serverError(400, `Invalid shard number: ${ArkimeUtil.sanitizeStr(req.params.shard)}`, 'api.stats.invalidShard', { shard: ArkimeUtil.sanitizeStr(req.params.shard) });
      }

      // Get shard routing state to determine if it's unassigned
      const shards = await Db.shards({ cluster: req.query.cluster });
      // Ensure shards.body is an array
      const shardsArray = Array.isArray(shards.body) ? shards.body : [];
      const shardInfo = shardsArray.find(s => s.index === req.params.index && parseInt(s.shard, 10) === shardNum);

      const nodesStats = await Db.nodesStatsCache(req.query.cluster);
      let nodename;
      for (const [, node] of Object.entries(nodesStats.nodes)) {
        if (node.roles.includes('data')) {
          nodename = node.name;
          break;
        }
      }
      if (!nodename) {
        return res.serverError(500, 'No data nodes found in cluster', 'api.stats.noDataNodes');
      }

      // Check if shard is truly unassigned
      // Match logic in getESShards: shards with node === null || node === 'null' are shown as Unassigned
      // Also check state field for UNASSIGNED, INITIALIZING, or RELOCATING states
      const isUnassigned = !shardInfo || (
        shardInfo.node === 'null' ||
        !shardInfo.node ||
        shardInfo.state === 'UNASSIGNED'
      );

      // Check if shard is in a transitional state (might still be deletable)
      const isTransitional = shardInfo && (
        shardInfo.state === 'INITIALIZING' ||
        shardInfo.state === 'RELOCATING'
      );

      let commands;
      if (isUnassigned) {
        // For unassigned primary shards, use allocate_empty_primary to force-allocate an empty shard
        // For unassigned replica shards, use cancel to cancel pending allocation
        const isPrimary = shardInfo?.prirep === 'p';

        if (isPrimary) {
          // Primary shards need allocate_empty_primary to create an empty shard
          // This will result in data loss for this shard, but removes the unassigned state
          commands = [{ allocate_empty_primary: { index: req.params.index, shard: shardNum, node: nodename, accept_data_loss: true } }];
        } else {
          // Replica shards can be cancelled
          const targetNode = shardInfo?.node && shardInfo.node !== 'Unassigned' && shardInfo.node !== 'null' ? shardInfo.node : nodename;
          commands = [{ cancel: { index: req.params.index, shard: shardNum, node: targetNode, allow_primary: false } }];
        }
      } else if (isTransitional) {
        // For transitional states (INITIALIZING, RELOCATING), try cancel
        const targetNode = shardInfo.node || nodename;
        const isPrimary = shardInfo?.prirep === 'p';
        commands = [{ cancel: { index: req.params.index, shard: shardNum, node: targetNode, allow_primary: isPrimary } }];
        // Note: If cancel fails, the shard is likely in a state where we can't delete it
        // We'll let the error propagate rather than trying allocate_empty_primary which will also fail
      } else {
        // Shard is assigned and started - we can't delete it via reroute API
        // The allocate_empty_primary command only works for unassigned primary shards
        return res.serverError(400, `Shard ${ArkimeUtil.sanitizeStr(req.params.index)}:${shardNum} is assigned to node ${shardInfo.node} with state ${shardInfo.state}. Cannot delete assigned shards via this API.`,
          'api.stats.shardAssigned', { index: ArkimeUtil.sanitizeStr(req.params.index), shard: shardNum, node: shardInfo.node, state: shardInfo.state });
      }

      await Db.reroute(req.query.cluster, commands);
      return res.json({ success: true });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/esshards/%s/%s/delete`, ArkimeUtil.sanitizeStr(req.params.index), ArkimeUtil.sanitizeStr(req.params.shard), util.inspect(err, false, 50));
      return res.serverError(500, `Deleting shard ${ArkimeUtil.sanitizeStr(req.params.index)}:${ArkimeUtil.sanitizeStr(req.params.shard)} failed`,
        'api.stats.shardDeleteFailed', { index: ArkimeUtil.sanitizeStr(req.params.index), shard: ArkimeUtil.sanitizeStr(req.params.shard) });
    }
  }

  // ES RECOVERY APIS ---------------------------------------------------------
  /**
   * GET - /api/esrecovery
   *
   * Returns information about ongoing and completed shard recoveries for indices.
   * @name /esrecovery
   * @param {string} filter - Search text to filter the list of indices by.
   * @param {string} sortField=index - The field to sort the indices by.
   * @param {string} desc=false - Whether to return the results in descending order. Defaults to "false".
   * @param {string} show=active - Whether to show "all" or "active" recovering indices.
   * @returns {array} data - List of indices with their corresponding stats.
   * @returns {number} recordsTotal - The total number of indices.
   * @returns {number} recordsFiltered - The number of indices returned in this result.
   */
  static async getESRecovery (req, res) {
    const sortField = (req.query.sortField || 'index') + (req.query.desc === 'true' ? ':desc' : '');
    const options = ViewerUtils.addCluster(req.query.cluster);

    try {
      const { body: recoveries } = await Db.recovery(sortField, req.query.show !== 'all', options.cluster);
      let regex;
      if (req.query.filter !== undefined) {
        try {
          regex = new RE2(req.query.filter);
        } catch (e) {
          return res.serverError(500, `Regex Error: ${e}`, 'api.stats.regexError', { error: String(e) });
        }
      }

      let result = [];

      for (const recovery of recoveries) {
        // filtering
        if (regex && !recovery.index.match(regex) &&
          !recovery.target_node.match(regex) &&
          !recovery.source_node.match(regex)) {
          continue;
        }

        result.push(recovery);
      }

      // Work around for https://github.com/elastic/elasticsearch/issues/48070
      if (req.query.sortField && req.query.sortField.endsWith('_percent')) {
        const sf = req.query.sortField;
        if (req.query.desc === 'true') {
          result = result.sort((a, b) => { return parseFloat(b[sf]) - parseFloat(a[sf]); });
        } else {
          result = result.sort((a, b) => { return parseFloat(a[sf]) - parseFloat(b[sf]); });
        }
      }

      res.send({
        data: result,
        recordsFiltered: result.length,
        recordsTotal: recoveries.length
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/esrecovery`, util.inspect(err, false, 50));
      return res.send({
        data: [],
        recordsTotal: 0,
        recordsFiltered: 0
      });
    }
  }

  // PARLIAMENT APIs ----------------------------------------------------------
  /**
   * GET - /api/parliament
   *
   * Returns information all the Arkime clusters configured in your Parliament.
   * See the parliament definition <a href="https://github.com/arkime/arkime/tree/main/parliament#parliament-definition">here</a> (subject to change).
   * @name /parliament
   * @returns {array} data - List of fields that describe the cluster stats.
   * @returns {number} recordsTotal - The total number of stats.
   * @returns {number} recordsFiltered - The number of stats returned in this result.
   */
  static getParliament (req, res) {
    const params = {
      where: { hide: { $ne: true } },
      size: 1000,
      fields: [
        'ver', 'nodeName', 'currentTime', 'monitoring', 'deltaBytes',
        'deltaPackets', 'deltaMS', 'deltaESDropped', 'deltaDropped',
        'deltaOverloadDropped', 'freeSpaceM', 'freeSpaceP'
      ]
    };

    Promise.all([
      Db.searchStats(params),
      Db.countStats(),
      // With no OpenSearch/Elasticsearch there are only the capture nodes
      Db.hasEs() ? Db.nodesStatsCache() : undefined
    ]).then(([stats, total, nodesStats]) => {
      const results = { total: stats.total, results: [] };

      for (const stat of stats.data) {
        // only ES applies the fields hint
        const fields = Object.fromEntries([...params.fields, 'cluster'].filter(f => stat.doc[f] !== undefined).map(f => [f, stat.doc[f]]));
        fields.id = stat.id;

        // make sure necessary fields are not undefined
        const keys = ['deltaOverloadDropped', 'monitoring', 'deltaESDropped'];
        for (const key of keys) {
          fields[key] = fields[key] || 0;
        }

        fields.deltaBytesPerSec = Math.floor(fields.deltaBytes * 1000.0 / fields.deltaMS);
        fields.deltaPacketsPerSec = Math.floor(fields.deltaPackets * 1000.0 / fields.deltaMS);
        fields.deltaESDroppedPerSec = Math.floor(fields.deltaESDropped * 1000.0 / fields.deltaMS);
        fields.deltaTotalDroppedPerSec = Math.floor((fields.deltaDropped + fields.deltaOverloadDropped) * 1000.0 / fields.deltaMS);

        results.results.push(fields);
      }

      // add es nodes to the parliament response
      const esNodes = [];
      if (nodesStats?.nodes) {
        for (const node of Object.values(nodesStats.nodes)) {
          const freeSize = node.roles?.some(str => str.startsWith('data')) ? node.fs.total.available_in_bytes : 0;
          const totalSize = node.roles?.some(str => str.startsWith('data')) ? node.fs.total.total_in_bytes : 0;
          const freeSpaceM = freeSize / 1000000;
          const freeSpaceP = totalSize > 0 ? (freeSize / totalSize) * 100 : 0;

          esNodes.push({
            nodeName: node.name,
            freeSpaceM,
            freeSpaceP,
            roles: node.roles || []
          });
        }
      }

      const r = {
        data: results.results,
        recordsTotal: total,
        recordsFiltered: results.total,
        esNodes
      };

      res.send(r);
    }).catch((err) => {
      console.log(`ERROR - ${req.method} /api/parliament`, util.inspect(err, false, 50));
      res.send({ recordsTotal: 0, recordsFiltered: 0, data: [] });
    });
  }

  // --------------------------------------------------------------------------
  static async initialize () {
    if (!Db.hasEs()) { return; }
    try {
      const { body: info } = await Db.nodesStats({
        metric: 'jvm,process,fs,os,indices,thread_pool'
      });
      StatsAPIs.#previousNodesStats.push({ ...info.nodes, timestamp: new Date().getTime() });
    } catch (err) {
      console.log('ERROR - fetching OpenSearch/Elasticsearch nodes stats', err);
    }
  }
}

module.exports = StatsAPIs;
