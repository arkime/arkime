/******************************************************************************/
/* apiSessions.js -- api calls for sessions tab
 *
 * Copyright Yahoo Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const Config = require('./config.js');
const Db = require('./db.js');
const DbESImpl = require('./db.es.js');
const async = require('async');
const { spawn, spawnSync } = require('child_process');
const contentDisposition = require('content-disposition');
const fs = require('fs');
const http = require('http');
const net = require('net');
const path = require('path');
const PNG = require('pngjs').PNG;
const pug = require('pug');
const sax = require('sax');
const util = require('util');
const decode = require('./decode.js');
const ArkimeUtil = require('../common/arkimeUtil');
const ArkimeConfig = require('../common/arkimeConfig');
const Locales = require('../common/locales');
const Auth = require('../common/auth');
const Pcap = require('./pcap.js');
const internals = require('./internals');
const schemes = require('./schemes');
const ViewerUtils = require('./viewerUtils');
const ipaddr = require('ipaddr.js');
const { LRUCache } = require('lru-cache');
const sanitizeHtml = require('sanitize-html');
const RE2 = require('re2');
const BuildQuery = require('./buildQuery');
const { cutToSize } = require('./multiesAggs');
const { pdmlTreeBuilder, TSHARK_COLUMN_FILTER } = require('./tsharkPdml');

// Replace pug's escape with the same algorithm plus {. Detail HTML must be
// sanitized with decodeEntities:false so the &#123; survives to the client.
const pugRuntime = require('pug-runtime');
const DetectionAPIs = require('./apiDetections');
const pugMatchHtmlVue = /["&<>{]/;
pugRuntime.escape = function pugEscapeVue (_html) {
  const html = '' + _html;
  const regexResult = pugMatchHtmlVue.exec(html);
  if (!regexResult) return _html;

  let result = '';
  let i, lastIndex, esc;
  for (i = regexResult.index, lastIndex = 0; i < html.length; i++) {
    switch (html.charCodeAt(i)) {
    case 34: esc = '&quot;'; break;
    case 38: esc = '&amp;'; break;
    case 60: esc = '&lt;'; break;
    case 62: esc = '&gt;'; break;
    case 123: esc = '&#123;'; break;
    default: continue;
    }
    if (lastIndex !== i) result += html.substring(lastIndex, i);
    lastIndex = i + 1;
    result += esc;
  }
  if (lastIndex !== i) return result + html.substring(lastIndex, i);
  else return result;
};

const headerlru = new LRUCache({ max: 100 });

const SEGMENTS_REGEX = /^(time|all)$/;

// Development-only: artificial delay between summary chunks for testing progressive display
let summaryChunkDelay = 0;
ArkimeConfig.loaded(() => {
  const configuredDelay = Config.get('summaryChunkDelay', 0);
  if (configuredDelay > 0) {
    if (process.env.NODE_ENV === 'development') {
      summaryChunkDelay = configuredDelay;
    } else {
      console.log('WARNING - summaryChunkDelay is configured but ignored in production mode');
    }
  }
});

// Sink for classic pcap exports. Every record must share the file header's
// link type, so output is held back until deferLimit bytes have been produced:
// a conflict found before that can still be reported to the client as a JSON
// error instead of a silently wrong file, after that the caller can only abort
// the stream. Records are written exactly as read: a classic source keeps its
// on-disk header and byte order, and the only synthesized header is for a
// pcapng source (which has no classic file header), built from the packets'
// link type as little-endian microseconds to match what readPacketNg emits.
class PcapOutput {
  static deferLimit = 1024 * 1024;

  #res;
  #writeHeader;
  #pending = [];
  #pendingBytes = 0;
  #headerBytes;   // classic source header to copy through, when known
  #headerSet = false;
  #pcapng = false; // first source was pcapng, so synthesize the header
  committed = false;
  linkType;

  constructor (res, writeHeader) {
    this.#res = res;
    this.#writeHeader = writeHeader;
  }

  // Learn the file header from the first source. A classic file's header is
  // copied through verbatim (byte order and snaplen preserved); a pcapng file
  // has no classic header, so mark it for synthesis at commit time.
  useSourceHeader (pcap, header) {
    if (this.#headerSet) { return; }
    this.#headerSet = true;
    if (pcap.isPcapNG) {
      this.#pcapng = true;
    } else if (header && header.length >= 24) {
      this.#headerBytes = Buffer.from(header.subarray(0, 24));
    }
  }

  // A complete classic pcap fetched from another node: keep its 24-byte header
  // as this export's header if we don't already have one.
  useHeaderBytes (buf) {
    if (this.#headerSet) { return; }
    this.#headerSet = true;
    if (buf && buf.length >= 24) {
      this.#headerBytes = Buffer.from(buf.subarray(0, 24));
    }
  }

  // Returns an Error when linkType can't be represented in this export
  check (linkType) {
    if (this.linkType === undefined) {
      this.linkType = linkType;
      return undefined;
    }
    if (linkType === this.linkType) {
      return undefined;
    }
    return PcapOutput.formatError([this.linkType, linkType]);
  }

  static formatError (linkTypes) {
    const names = linkTypes.map(lt => Pcap.linkTypeName(lt)).join(', ');
    const err = new Error(`Sessions span multiple link types (${names}), download as pcapng instead`);
    err.i18n = 'api.sessions.pcapngRequired';
    err.i18nParams = { linkTypes: names };
    err.linkTypes = linkTypes;
    return err;
  }

  write (chunk, cb) {
    if (this.committed) {
      return this.#res.write(chunk, cb);
    }
    // Copy so callers can recycle their buffer right away
    this.#pending.push(Buffer.from(chunk));
    this.#pendingBytes += chunk.length;
    if (cb) { cb(); }
    if (this.#pendingBytes >= PcapOutput.deferLimit) {
      this.commit();
    }
  }

  commit () {
    if (this.committed) { return; }
    this.committed = true;
    if (this.#writeHeader) {
      if (this.#headerBytes) {
        this.#res.write(this.#headerBytes);
      } else if (this.#pcapng && this.linkType !== undefined) {
        this.#res.write(Pcap.makeHeaderPcap(this.linkType));
      }
    }
    for (const chunk of this.#pending) {
      this.#res.write(chunk);
    }
    this.#pending = [];
    this.#pendingBytes = 0;
  }
}

class SessionAPIs {
  // spigraph runs a query per value, so cap how many values one request asks for
  static #spigraphMaxSize = 10000;
  // how many of a summary request's widget searches run at once
  static #summaryWidgetConcurrency = 4;

  static #scriptAggs = {
    'ip.dst:port': {
      script: DbESImpl.SEARCH_SCRIPTS.ipDstPort,
      dbField: 'destination.ip'
    }
  };

  // --------------------------------------------------------------------------
  // INTERNAL HELPERS
  // --------------------------------------------------------------------------

  /**
   * Fetch list of sessions in chunks based on query and call callbacks
   * @ignore
   * This method calls the chunkCb multiple times for each chunk of sessions retrieved.
   * It prefetches the next chunk while processing the current chunk to improve performance.
   */
  static async #sessionsListFromQueryChunky (req, res, fields, startCb, chunkCb, endCb) {
    if (req.query.length === undefined) {
      req.query.length = 1000000;
    }

    if (req.query.segments && SEGMENTS_REGEX.test(req.query.segments) && !fields.includes('rootId')) {
      fields.push('rootId');
    }

    let total = 0;
    try {
      const { query, indices } = await BuildQuery.buildPromise(req);

      query._source = false;
      query.fields = fields;
      if (Config.debug) {
        console.log('sessionsListFromQueryChunky query', JSON.stringify(query, null, 1));
      }
      const options = ViewerUtils.addCluster(req.query.cluster);
      options.arkime_unflatten = false;

      for await (const result of ViewerUtils.readAhead(Db.searchSessionsIterator(indices, query, options))) {
        const list = result.hits.hits;

        if (startCb) {
          startCb();
          startCb = undefined;
        }

        total += list.length;
        await chunkCb(null, list);

        // If segments are requested, fetch and process them, could probably optimize more, but we warned you in the UI
        if (req.query.segments && SEGMENTS_REGEX.test(req.query.segments)) {
          const segList = await SessionAPIs.#sessionsListAddSegments(req, indices, query, list);
          if (segList.length > 0) {
            total += segList.length;
            await chunkCb(null, segList);
          }
        }
      }

      if (endCb) {
        endCb(null, total);
      }
    } catch (err) {
      console.log('ERROR - Could not fetch list of sessions:', util.inspect(err, false, 50));
      if (endCb) {
        endCb(err, total);
      }
    }
  }

  // --------------------------------------------------------------------------
  static #csvListWriter (req, res, what, list, fields) {
    if (what.includes('start')) {
      if (fields) {
        const fieldObjects = Config.getDBFieldsMap();
        const columnHeaders = [];
        for (let i = 0; i < fields.length; ++i) {
          if (fieldObjects[fields[i]] !== undefined) {
            columnHeaders.push(fieldObjects[fields[i]].friendlyName);
          }
        }
        res.write(columnHeaders.join(', '));
        res.write('\r\n');
      }
    }

    if (what.includes('data')) {
      if (list.length > 0 && list[0].fields) {
        list = list.sort((a, b) => a.fields.lastPacket - b.fields.lastPacket);
      }
      for (let j = 0; j < list.length; j++) {
        const sessionData = list[j].fields;
        sessionData._id = list[j]._id;

        if (!fields) { continue; }

        const values = [];
        for (let k = 0; k < fields.length; ++k) {
          let value = sessionData[fields[k]];
          if (fields[k] === 'ipProtocol' && value) {
            value = Pcap.protocol2Name(value);
          }

          if (Array.isArray(value)) {
            const singleValue = '"' + value.map(v => ArkimeUtil.csvSafeStr(String(v)).replace(/"/g, '""')).join(', ') + '"';
            values.push(singleValue);
          } else {
            if (value === undefined) {
              value = '';
            } else if (typeof (value) === 'string') {
              value = ArkimeUtil.csvSafeStr(value);
              if (value.includes(',') || value.includes('"') || value.includes('\n') || value.includes('\r')) {
                value = '"' + value.replace(/"/g, '""') + '"';
              }
            }
            values.push(value);
          }
        }

        res.write(values.join(','));
        res.write('\r\n');
      }
    }

    if (what.includes('end')) {
      res.end();
    }
  }

  // --------------------------------------------------------------------------
  static async #sessionsListAddSegments (req, indices, query, list) {
    req.arkimeSegmentOptions ??= { haveIds: new Set(), processedRo: new Set() };

    const rootIdsToSearch = [];

    for (const item of list) {
      req.arkimeSegmentOptions.haveIds.add(item._id);
      const fields = item.fields;
      if (fields.rootId && !req.arkimeSegmentOptions.processedRo.has(fields.rootId)) {
        rootIdsToSearch.push(fields.rootId);
        req.arkimeSegmentOptions.processedRo.add(fields.rootId);
      }
    }

    if (rootIdsToSearch.length === 0) {
      return list;
    }

    delete query.aggregations;

    // Query for all rootIds at once using OR filter
    const searchQuery = JSON.parse(JSON.stringify(query));
    searchQuery.query.bool.filter.push({
      bool: {
        should: rootIdsToSearch.map(rootId => ({ term: { rootId } })),
        minimum_should_match: 1
      }
    });

    const options = ViewerUtils.addCluster(req.query.cluster);
    try {
      const result = await Db.searchSessions(indices, searchQuery, options);
      if (result?.hits?.hits) {
        for (const subItem of result.hits.hits) {
          if (!req.arkimeSegmentOptions.haveIds.has(subItem._id)) {
            req.arkimeSegmentOptions.haveIds.add(subItem._id);
            list.push(subItem);
          }
        }
      }
    } catch (err) {
      console.log('ERROR - fetching matching sessions in sessionsListAddSegments', util.inspect(err, false, 50));
    }

    return list;
  }

  // --------------------------------------------------------------------------
  static #sortFields (session) {
    if (session.tags) {
      session.tags = session.tags.sort();
    }
    if (session.http) {
      if (session.http.requestHeader) {
        session.http.requestHeader = session.http.requestHeader.sort();
      }
      if (session.http.responseHeader) {
        session.http.responseHeader = session.http.responseHeader.sort();
      }
    }
    if (session.email && session.email.headers) {
      session.email.headers = session.email.headers.sort();
    }
    if (session.ipProtocol) {
      session.ipProtocol = Pcap.protocol2Name(session.ipProtocol);
    }
  }

  // --------------------------------------------------------------------------
  static async #reqGetRawBody (req, cb) {
    try {
      const { session, packets } = await SessionAPIs.processSessionIdAndDecode(req.params.id, 10000);

      if (packets.length === 0) {
        return cb(null, null);
      }

      const options = {
        id: session.id,
        nodeName: req.params.nodeName,
        order: [],
        'ITEM-HTTP': {
          order: []
        },
        'ITEM-SMTP': {
          order: ['BODY-UNBASE64']
        },
        'ITEM-CB': {
        },
        'ITEM-RAWBODY': {
          bodyNumber: +req.params.bodyNum
        }
      };

      if (req.query.needgzip) {
        options['ITEM-HTTP'].order.push('BODY-UNCOMPRESS');
        options['ITEM-SMTP'].order.push('BODY-UNCOMPRESS');
      }

      options.order.push('ITEM-HTTP');
      options.order.push('ITEM-SMTP');

      options.order.push('ITEM-RAWBODY');
      options.order.push('ITEM-CB');
      options['ITEM-CB'].cb = (err, items) => {
        if (err) {
          return cb(err);
        }
        if (items === undefined || items.length === 0) {
          return cb(`No match for ${req.params.id}`);
        }
        cb(err, items[0].data);
      };

      decode.createPipeline(options, options.order, new decode.Pcap2ItemStream(options, packets));
    } catch (err) {
      return cb(err);
    }
  }

  // --------------------------------------------------------------------------
  static #localSessionDetailReturnFull (req, res, session, incoming) {
    if (req.packetsOnly) { // only return packets
      res.render('sessionPackets.pug', {
        filename: 'sessionPackets',
        cache: internals.isProduction,
        compileDebug: !internals.isProduction,
        user: req.user,
        session,
        data: incoming,
        reqPackets: req.query.packets,
        bodiesTruncated: incoming.some(item => item.truncated) ? Locales.translate(req, 'api.sessions.bodiesTruncated') : undefined,
        query: req.query,
        basedir: '/',
        reqFields: Config.headers('headers-http-request'),
        resFields: Config.headers('headers-http-response'),
        emailFields: Config.headers('headers-email'),
        showFrames: req.query.showFrames
      }, (err, data) => {
        if (err) {
          console.trace('ERROR - rendering localSession detail - ', util.inspect(err, false, 50));
          return req.next(err);
        }
        res.send(data);
      });
    } else { // return SPI data and packets
      console.trace('Unexpected code path in localSessionDetail');
      return res.serverError(500, 'Internal error: unexpected code path', 'api.sessions.internalError');
    }
  }

  // --------------------------------------------------------------------------
  // searchType matches hunt's vocabulary; regex types pre-compile with RE2.
  static #buildFindOptions (search, searchType) {
    if (!search) { return undefined; }
    searchType = searchType || 'ascii';
    const findOpts = { search, searchType };
    if (searchType === 'regex' || searchType === 'hexregex') {
      try {
        findOpts.regex = new RE2(search, searchType === 'regex' ? 'gi' : 'g');
      } catch (e) {
        return undefined; // invalid regex -> no highlighting
      }
    }
    return findOpts;
  }

  // --------------------------------------------------------------------------
  static #localSessionDetailReturn (req, res, session, incoming) {
    // console.log("ALW", JSON.stringify(incoming));
    const numPackets = req.query.packets || 200;
    if (incoming.length > numPackets) {
      incoming.length = numPackets;
    }

    if (incoming.length === 0) {
      return SessionAPIs.#localSessionDetailReturnFull(req, res, session, []);
    }

    const options = {
      id: session.id,
      nodeName: req.params.nodeName,
      order: [],
      'ITEM-HTTP': {
        order: []
      },
      'ITEM-SMTP': {
        order: []
      },
      'ITEM-CB': {
      }
    };

    const findOpts = SessionAPIs.#buildFindOptions(req.query.search, req.query.searchType);
    if (findOpts) { options.find = findOpts; }

    if (req.query.needgzip) {
      options['ITEM-HTTP'].order.push('BODY-UNCOMPRESS');
      options['ITEM-SMTP'].order.push('BODY-UNBASE64');
      options['ITEM-SMTP'].order.push('BODY-UNCOMPRESS');
    }

    options.order.push('ITEM-HTTP');
    options.order.push('ITEM-SMTP');

    let decodeOptions;
    try {
      decodeOptions = JSON.parse(req.query.decode || '{}');
    } catch (e) {
      return res.serverError(400, 'Invalid decode parameter', 'api.sessions.invalidDecodeParam');
    }
    if (typeof decodeOptions !== 'object' || decodeOptions === null || Array.isArray(decodeOptions)) {
      return res.serverError(400, 'Invalid decode parameter', 'api.sessions.invalidDecodeParam');
    }
    for (const key of Object.keys(decodeOptions)) {
      const userOptions = decode.userOptions(key, decodeOptions[key]);
      if (userOptions === undefined) {
        return res.serverError(400, 'Invalid decode parameter', 'api.sessions.invalidDecodeParam');
      }
      options['ITEM-HTTP'].order.push(key);
      options['ITEM-SMTP'].order.push(key);
      options[key] = userOptions;
    }

    if (req.query.needgzip) {
      options['ITEM-HTTP'].order.push('BODY-UNCOMPRESS');
      options['ITEM-SMTP'].order.push('BODY-UNCOMPRESS');
    }

    options.order.push('ITEM-BYTES');
    options.order.push('ITEM-SORTER');
    if (req.query.needimage) {
      options.order.push('ITEM-LINKBODY');
    }
    if (req.query.base === 'hex') {
      options.order.push('ITEM-HEX');
      options['ITEM-HEX'] = { showOffsets: req.query.line === 'true' };
    } else if (req.query.base === 'ascii') {
      options.order.push('ITEM-ASCII');
    } else if (req.query.base === 'utf8') {
      options.order.push('ITEM-UTF8');
    } else {
      options.order.push('ITEM-NATURAL');
    }
    options.order.push('ITEM-CB');
    options['ITEM-CB'].cb = (err, outgoing) => {
      SessionAPIs.#localSessionDetailReturnFull(req, res, session, outgoing);
    };

    if (Config.debug) {
      console.log('Pipeline options', options);
    }

    decode.createPipeline(options, options.order, new decode.Pcap2ItemStream(options, incoming));
  }

  // --------------------------------------------------------------------------
  static #localSessionDetail (req, res) {
    if (!req.query) {
      req.query = { gzip: false, line: false, base: 'natural', packets: 200 };
    }

    req.query.needgzip = req.query.gzip === 'true' || false;
    req.query.needimage = req.query.image === 'true' || false;
    req.query.line = req.query.line || false;
    req.query.base = req.query.base || 'ascii';
    req.query.showFrames = req.query.showFrames === 'true' || false;

    // a fractional count becomes an array length in reassembly and throws there
    req.query.packets = ViewerUtils.clampInt(req.query.packets, 200, 10000);
    if (req.query.needimage || req.query.needgzip) {
      // displaying images & uncompressing require all packets from a session
      req.query.packets = 10000;
    }

    if (Config.debug > 1) {
      console.log('localSessionDetail query', req.query);
    }

    let packets = [];
    let decodeErrors = 0;
    SessionAPIs.processSessionId(req.params.id, !req.packetsOnly, null, (pcap, buffer, cb, i) => {
      // A packet that can't be decoded is left out, the rest of the session can still be shown
      if (buffer.length > 16) {
        try {
          const obj = {};
          pcap.decode(buffer, obj);
          packets[i] = obj;
        } catch (e) {
          if (!decodeErrors++) {
            console.log('ERROR - localSessionDetail decode', ArkimeUtil.sanitizeStr(e.stack));
          }
        }
      }
      cb(null);
    }, async (err, session, cutOff) => {
      if (err) {
        return res.type('text/plain').end(Locales.translate(req, 'api.sessions.packetsLoadFailed', { id: ArkimeUtil.safeStr(req.params.id), error: ArkimeUtil.safeStr(err) }));
      }
      // A throw in here would leave the request waiting forever
      try {
        session.id = req.params.id;
        SessionAPIs.#sortFields(session);
        packets = Pcap.defrag(packets.filter(Boolean), cutOff);

        if (session.source?.ip) {
          const sep = session.source.ip.includes(':') ? '.' : ':';
          session.sourceKey = `${session.source.ip}${sep}${session.source.port}`;
          session.destinationKey = `${session.destination.ip}${sep}${session.destination.port}`;
        } else {
          session.sourceKey = 'Fix 1';
          session.destinationKey = 'Fix 2';
        }

        if (req.query.showFrames && packets.length !== 0) {
          const { dKey, sKey, results } = Pcap.packetFlow(session, packets, +req.query.packets || 200);
          session.sourceKey = sKey;
          session.destinationKey = dKey;
          SessionAPIs.#localSessionDetailReturn(req, res, session, results || []);
        } else if (packets.length === 0) {
          session._err = 'No pcap data found';
          SessionAPIs.#localSessionDetailReturn(req, res, session, []);
        } else if (packets[0].ether !== undefined && packets[0].ether.data !== undefined) {
          const { err, results } = Pcap.reassemble_generic_ether(packets, +req.query.packets || 200);
          session._err = err;
          SessionAPIs.#localSessionDetailReturn(req, res, session, results || []);
        } else if (packets[0].ip === undefined) {
          session._err = "Couldn't decode pcap file, check viewer log";
          SessionAPIs.#localSessionDetailReturn(req, res, session, []);
        } else if (packets[0].ip.p === 1) {
          const { err, results } = Pcap.reassemble_icmp(packets, +req.query.packets || 200);
          session._err = err;
          SessionAPIs.#localSessionDetailReturn(req, res, session, results || []);
        } else if (packets[0].ip.p === 6) {
          // Check if any packets are fragments (p=0 due to pcap.js fragment handling)
          const hasFragments = packets.some(p => !p.tcp);
          if (hasFragments) {
            const { err, results } = Pcap.reassemble_generic_ip(packets, +req.query.packets || 200);
            session._err = err;
            SessionAPIs.#localSessionDetailReturn(req, res, session, results || []);
          } else {
            const key = ipaddr.parse(session.source.ip).toString();
            const { err, results } = await Pcap.reassemble_tcp(packets, +req.query.packets || 200, key + ':' + session.source.port);
            session._err = err;
            SessionAPIs.#localSessionDetailReturn(req, res, session, results || []);
          }
        } else if (packets[0].ip.p === 17) {
          const { err, results } = Pcap.reassemble_udp(packets, +req.query.packets || 200);
          session._err = err;
          SessionAPIs.#localSessionDetailReturn(req, res, session, results || []);
        } else if (packets[0].ip.p === 132) {
          const { err, results } = Pcap.reassemble_sctp(packets, +req.query.packets || 200);
          session._err = err;
          SessionAPIs.#localSessionDetailReturn(req, res, session, results || []);
        } else if (packets[0].ip.p === 50) {
          const { err, results } = Pcap.reassemble_esp(packets, +req.query.packets || 200);
          session._err = err;
          SessionAPIs.#localSessionDetailReturn(req, res, session, results || []);
        } else if (packets[0].ip.p === 58) {
          const { err, results } = Pcap.reassemble_icmp(packets, +req.query.packets || 200);
          session._err = err;
          SessionAPIs.#localSessionDetailReturn(req, res, session, results || []);
        } else if (packets[0].ip.data !== undefined) {
          const { err, results } = Pcap.reassemble_generic_ip(packets, +req.query.packets || 200);
          session._err = err;
          SessionAPIs.#localSessionDetailReturn(req, res, session, results || []);
        } else {
          session._err = 'Unknown ip.p=' + packets[0].ip.p;
          SessionAPIs.#localSessionDetailReturn(req, res, session, []);
        }
      } catch (e) {
        console.log('ERROR - localSessionDetail', util.inspect(e, false, 50));
        if (!res.headersSent) {
          res.type('text/plain').end(Locales.translate(req, 'api.sessions.packetsDecodeFailed', { id: ArkimeUtil.safeStr(req.params.id) }));
        }
      }
    },
    // *2 because the packets can be out of order, we truncate again
    // (using req.query.packets) in the reassemble call
    +req.query.packets * 2, 10);
  }

  // --------------------------------------------------------------------------
  static #processSessionIdDisk (session, headerCb, packetCb, endCb, limit) {
    async function processFile (pcap, pos, i, nextCb) {
      pcap.ref();

      if (Config.debug > 2) {
        console.log('readPacket', pos);
      }
      const packet = await pcap.readPacket(pos);
      switch (packet) {
      case null:
        const msg1 = util.format(session._id, 'in file', pcap.filename, "couldn't read packet at", pos, 'packet #', i, 'of', fields.packetPos.length);
        console.log('ERROR - processSessionIdDisk -', msg1);
        endCb(msg1, null);
        break;
      case undefined:
        nextCb('Error');
        break;
      default:
        // processFile isn't awaited, a throw here would leave the session waiting forever
        try {
          packetCb(pcap, packet, nextCb, i);
        } catch (err) {
          console.log('ERROR - processSessionIdDisk -', util.inspect(err, false, 50));
          nextCb(err);
        }
        break;
      }
      pcap.unref();
    }

    const fields = session.fields;

    let fileNum;
    let itemPos = 0;
    async.eachLimit(fields.packetPos, limit || 1, async (pos) => {
      if (pos < 0) {
        fileNum = pos * -1;
        return;
      }

      const pcap = await SessionAPIs.#openPcap(fields.node, fileNum);
      if (headerCb) {
        headerCb(pcap, pcap.readHeader());
        headerCb = null;
      }
      return new Promise((resolve, reject) => {
        processFile(pcap, pos, itemPos++, (err) => {
          if (err) reject(err);
          else resolve();
        });
      });
    }, (pcapErr, results) => {
      endCb(pcapErr, fields);
    });
  }

  // --------------------------------------------------------------------------
  // Get the pcap file for this node and filenum, if it isn't opened then do the
  // filename lookup and open it. Throws when the file is gone or unreadable.
  static #lastOpenMsg;
  static async #openPcap (node, fileNum) {
    const opcap = Pcap.get(node + ':' + fileNum);
    if (opcap.isCorrupt()) {
      throw new Error('Only have SPI data, PCAP file no longer available for ' + node + '-' + fileNum);
    }
    if (opcap.isOpen()) {
      return opcap;
    }

    const file = await Db.fileIdToFile(node, fileNum);
    if (!file) {
      const msg = util.format("WARNING - Only have SPI data, PCAP file no longer available.  Couldn't look up %s-%s in files index", node, fileNum);
      if (SessionAPIs.#lastOpenMsg !== msg) {
        SessionAPIs.#lastOpenMsg = msg;
        console.log(msg);
      }
      throw new Error('Only have SPI data, PCAP file no longer available for ' + node + '-' + fileNum);
    }
    if (file.kekId) {
      file.kek = Config.sectionGet('keks', file.kekId, undefined);
      if (file.kek === undefined) {
        console.log("ERROR - Couldn't find kek", file.kekId, 'in keks section');
        throw new Error("Couldn't find kek " + file.kekId + ' in keks section');
      }
    } else {
      // Only ever from our config, a sensor that picks the key can make any file decrypt to a pcap
      delete file.kek;
    }

    const ipcap = Pcap.get(node + ':' + file.num);

    try {
      ipcap.open(file);
    } catch (err) {
      console.log("ERROR - Couldn't open file ", util.inspect(err, false, 50));
      if (err.code === 'EACCES') {
        // Find all the directories to check
        const checks = [];
        let dir = path.resolve(file.name);
        while ((dir = path.dirname(dir)) !== '/') {
          checks.push(dir);
        }

        // Check them in reverse order, smallest to largest
        let i = checks.length - 1;
        for (i; i >= 0; i--) {
          try {
            fs.accessSync(checks[i], fs.constants.X_OK);
          } catch (e) {
            console.log(`NOTE - Directory permissions issue, possible fix "chmod a+x '${checks[i]}'"`);
            break;
          }
        }

        // No directory issue, check the file itself
        if (i === -1) {
          try {
            fs.accessSync(file.name, fs.constants.R_OK);
          } catch (e) {
            console.log(`NOTE - File permissions issue, possible fix "chmod a+r '${file.name}'"`);
          }
        }
      }
      throw new Error("Couldn't open file " + err);
    }

    return ipcap;
  }

  // --------------------------------------------------------------------------
  static async #getHeader (node, fileNum, getBlock) {
    const info = await Db.fileIdToFile(node, fileNum);
    const key = `${node}:${fileNum}`;
    let obj = headerlru.get(key);
    if (obj) {
      return obj;
    }

    const block = await getBlock(info, 0);
    // A pcapng file has no fixed classic header; keep the whole first block so
    // Pcap.make can parse its Section Header + Interface Description Blocks.
    const isNg = block.length >= 4 && block.readUInt32LE(0) === 0x0a0d0d0a;
    obj = { info, header: isNg ? block : block.slice(0, 24) };
    headerlru.set(key, obj);
    return obj;
  }

  // --------------------------------------------------------------------------
  static async #getPacket (pcap, info, pos, getBlock) {
    if (pcap.isPcapNG) {
      return SessionAPIs.#getPacketNg(pcap, info, pos, getBlock);
    }

    let block = await getBlock(info, pos);
    if (block.length < 16) {
      const block2 = await getBlock(info, pos + block.length);
      block = Buffer.concat([block, block2]);
    }
    const len = (pcap.bigEndian ? block.readUInt32BE(8) : block.readUInt32LE(8)) + 16;

    if (block.length < len) {
      const block2 = await getBlock(info, pos + block.length);
      block = Buffer.concat([block, block2]);
    }

    return Pcap.ownPacket(block.subarray(0, len));
  }

  // --------------------------------------------------------------------------
  // Read one pcapng packet block from a scheme (http/s3) file and return it in
  // the classic 16-byte-header form, fetching more blocks if it straddles a
  // block boundary. Mirrors the disk readPacketNg via the shared decoder.
  static async #getPacketNg (pcap, info, pos, getBlock) {
    let block = await getBlock(info, pos);
    if (!block || block.length === 0) { return null; }

    let dec = Pcap.decodeNgBlock(block, pcap.ngInterfaces, pcap.linkType);
    while (dec && !Buffer.isBuffer(dec) && dec.need > block.length) {
      const more = await getBlock(info, pos + block.length);
      if (!more || more.length === 0) { break; }
      block = Buffer.concat([block, more]);
      dec = Pcap.decodeNgBlock(block, pcap.ngInterfaces, pcap.linkType);
    }

    return Buffer.isBuffer(dec) ? dec : null;
  }

  // --------------------------------------------------------------------------
  static async #processSessionIdBlock (session, headerCb, packetCb, endCb, limit, getBlock) {
    const fields = session.fields;

    let pcap;
    let packetNum = 0;
    let h;
    async.eachLimit(fields.packetPos, 1, async (pos) => {
      if (pos > 0) {
        const packet = await SessionAPIs.#getPacket(pcap, h.info, pos, getBlock);
        if (packetCb) {
          const promise = new Promise((resolve, reject) => {
            packetCb(pcap, packet, (err) => { if (err) { reject(err); } else { resolve(); } }, packetNum++);
          });
          await promise;
        }
        return;
      }

      try {
        h = await SessionAPIs.#getHeader(fields.node, -pos, getBlock);
      } catch (e) {
        console.log('Failure fetching header', e.response ?? e);
        return endCb('Only have SPI data, PCAP file no longer available for ' + e.response?.config?.url);
      }
      pcap = Pcap.make(h.info.name, h.header, h.info.interfaceOffsets);
      if (headerCb) {
        headerCb(pcap, h.header);
        headerCb = null;
      }
    }, (pcapErr, results) => {
      endCb(pcapErr, fields);
    });
  }

  // --------------------------------------------------------------------------
  static async #sessionsPcapList (req, res, list, pcapWriter, extension) {
    if (list.length > 0 && list[0].fields) {
      list = list.sort((a, b) => {
        return a.fields.lastPacket - b.fields.lastPacket;
      });
    }

    const postPcapFetch = Config.get('postPcapFetch');
    const check = extension === 'pcap' && req.query.check === 'true';

    const writerOptions = req.arkimeWriterOptions ??= { writeHeader: true, nodes: new Map(), check: SessionAPIs.#newLinkTypeAcc() };

    if (extension === 'pcap') {
      await SessionAPIs.#pcapLinkTypeCheck(req, list, writerOptions.check);
      if (!check && writerOptions.check.linkTypes.size > 1) {
        writerOptions.error ??= PcapOutput.formatError([...writerOptions.check.linkTypes]);
      }
    }

    await async.eachLimit(list, 10, async (item) => {
      const fields = item.fields;

      if (writerOptions.error || res.destroyed) { return; }

      if (await ViewerUtils.isLocalView(fields.node)) {
        if (check) { return; }
        // Get from our DISK
        await new Promise((resolve) => {
          pcapWriter(res, item, writerOptions, (err) => {
            if (err?.i18n) { writerOptions.error ??= err; }
            resolve();
          });
        });
      } else {
        // Get from remote DISK
        const sid = Db.session2Sid(item);
        if (!ViewerUtils.isSafeSegment(fields.node) || !ViewerUtils.isSafeSegment(sid)) {
          console.log('ERROR - sessionsPcapList skipping session with a bad node or id');
          return;
        }
        try {
          // A node with a live packet portal cannot be dialed directly, so go
          // over the portal. Not cached: the portal session must be current.
          const portal = await ViewerUtils.portalRequest(fields.node);
          let result = portal ?? req.arkimeWriterOptions.nodes.get(fields.node);
          if (!result) {
            result = await ViewerUtils.getViewUrl(fields.node);
            req.arkimeWriterOptions.nodes.set(fields.node, result);
            ViewerUtils.addCaTrust(result, fields.node);
          }
          const { viewUrl, client, ca } = result;

          const sessionPath = '/api/session/' + fields.node + '/' + sid + '.' + extension + (check ? '?check=true' : '');
          let options;
          if (postPcapFetch) {
            options = {
              method: 'POST',
              headers: {
                'Content-Type': 'application/json'
              }
            };
          } else {
            options = {};
          }
          if (portal) {
            Object.assign(options, portal.options);
          } else {
            options.agent = client === http ? internals.httpAgent : internals.httpsAgent;
          }

          let url;
          if (sessionPath.startsWith('/')) {
            url = new URL(sessionPath.substring(1), viewUrl);
          } else {
            url = new URL(sessionPath, viewUrl);
          }

          Auth.addS2SAuth(options, req.user, fields.node, url.pathname, ViewerUtils.getClusterSecret(req.query.cluster));
          if (!portal) { options.ca = ca; }

          // A keep-alive socket to the peer can be reset, so try a second time on errors
          const fetchPcap = (retry) => new Promise((resolve) => {
            const chunks = [];
            const preq = client.request(url, options, (pres) => {
              pres.on('data', (chunk) => {
                chunks.push(chunk);
              });
              pres.on('end', () => {
                const buffer = Buffer.concat(chunks);
                if ((check || pres.statusCode !== 200) && buffer.length > 1024 * 1024) {
                  console.log(`ERROR - node ${ArkimeUtil.sanitizeStr(fields.node)} answered ${pres.statusCode} with too much for ${ArkimeUtil.sanitizeStr(sessionPath)}`);
                } else if (pres.statusCode !== 200) {
                  SessionAPIs.#remotePcapError(fields.node, sessionPath, pres.statusCode, buffer, writerOptions);
                } else if (check) {
                  SessionAPIs.#mergeLinkTypeCheck(buffer, writerOptions.check);
                } else if (extension === 'pcapng') {
                  SessionAPIs.#writeRemotePcapNg(res, buffer, writerOptions);
                } else {
                  SessionAPIs.#writeRemotePcap(res, buffer, writerOptions);
                }
                SessionAPIs.#whenRead(res, resolve);
              });
            });
            preq.on('error', (e) => {
              if (retry) {
                console.log('Retry %s pcap request to fetch sessions pcap list: %s', url.pathname, String(e));
                return fetchPcap(false).then(resolve);
              }
              console.log("ERROR - Couldn't proxy pcap request to fetch sessions pcap list =", url, '\nerror =', util.inspect(e, false, 50));
              resolve();
            });
            if (postPcapFetch) {
              preq.write(JSON.stringify(item));
            }
            preq.end();
          });
          await fetchPcap(true);
        } catch (err) {
          console.log("ERROR - Couldn't get view url for node", fields.node, '\nerror =', util.inspect(err, false, 50));
        }
      }
    });
  }

  // --------------------------------------------------------------------------
  // String errors are our own messages, an Error can have server paths so only log it
  static #itemByHashErrorMsg (req, err) {
    if (typeof err === 'string') { return err; }
    console.log(`ERROR - ${req.method} %s`, ArkimeUtil.sanitizeStr(req.path), util.inspect(err, false, 50));
    return 'Error retrieving item';
  }

  // --------------------------------------------------------------------------
  static async #localGetItemByHash (nodeName, sessionID, hash, cb) {
    try {
      const { packets } = await SessionAPIs.processSessionIdAndDecode(sessionID, 10000);

      if (packets.length === 0) {
        return cb(null, null);
      }

      const findItem = (httpOrder, done) => {
        const options = {
          id: sessionID,
          nodeName,
          order: ['ITEM-HTTP', 'ITEM-SMTP', 'ITEM-HASH', 'ITEM-CB'],
          'ITEM-HTTP': {
            order: httpOrder
          },
          'ITEM-SMTP': {
            order: ['BODY-UNBASE64']
          },
          'ITEM-HASH': {
            hash
          },
          'ITEM-CB': {
            cb: (err, items) => done(err, items?.[0])
          }
        };

        decode.createPipeline(options, options.order, new decode.Pcap2ItemStream(options, packets));
      };

      // The hash can be of a HTTP body as it was sent, or of what it decompresses to
      findItem([], (err, item) => {
        if (err) { return cb(err, null); }
        if (item) { return cb(null, item); }

        findItem(['BODY-UNCOMPRESS'], (uerr, uitem) => {
          if (uerr) { return cb(uerr, null); }
          return uitem ? cb(null, uitem) : cb('No match', null);
        });
      });
    } catch (err) {
      return cb(err);
    }
  }

  // --------------------------------------------------------------------------
  static async #sendSessionsList (req, res, list) {
    if (!list) { return res.serverError(200, 'Missing list of sessions', 'api.sessions.missingList'); }

    const saveId = Config.nodeName() + '-' + new Date().getTime().toString(36);

    const cluster = req.body.remoteCluster;

    await async.eachLimit(list, 10, async (item) => {
      const fields = item.fields;
      const sid = Db.session2Sid(item);
      if (await ViewerUtils.isLocalView(fields.node)) {
        const options = {
          user: req.user,
          cluster,
          id: sid,
          saveId,
          tags: req.body.tags,
          nodeName: fields.node
        };

        // Get from our DISK
        await internals.sendSessionQueue.push(options);
      } else {
        if (!ViewerUtils.isSafeSegment(fields.node) || !ViewerUtils.isSafeSegment(sid)) {
          console.log('ERROR - sendSessionsList skipping session with a bad node or id');
          return;
        }
        let sendPath = `/api/session/${fields.node}/${sid}/send?saveId=${saveId}&remoteCluster=${cluster}`;
        if (ArkimeUtil.isString(req.body.tags)) {
          sendPath += `&tags=${encodeURIComponent(req.body.tags)}`;
        }

        await new Promise((resolve) => {
          ViewerUtils.makeRequest(fields.node, sendPath, req.user, (err, response) => {
            resolve();
          });
        });
      }
    });
  }

  // --------------------------------------------------------------------------
  static #sessionsPcap (req, res, pcapWriter, extension) {
    const check = extension === 'pcap' && req.query.check === 'true';
    ArkimeUtil.noCache(req, res, check ? 'application/json' : SessionAPIs.#pcapMime(extension));

    const fields = ['lastPacket', 'node', 'network.bytes', 'network.packets', 'rootId', 'packetPos'];

    function sendResult(total) {
      if (total === 0) {
        res.status(404);
        return res.end(JSON.stringify({ success: false, text: 'no sessions found', i18n: 'api.sessions.noSessionsFound' }));
      }
      if (check) {
        return res.send(SessionAPIs.#linkTypeCheckResult(req.arkimeWriterOptions?.check));
      }
      SessionAPIs.#endPcap(res, req.arkimeWriterOptions, req.arkimeWriterOptions?.error);
    }

    if (req.query.ids) {
      const ids = ViewerUtils.queryValueToArray(req.query.ids);
      SessionAPIs.sessionsListFromIds(req, ids, fields, async (err, list) => {
        if (list) {
          await SessionAPIs.#sessionsPcapList(req, res, list, pcapWriter, extension);
        }
        sendResult(list ? list.length : 0);
      });
    } else {
      SessionAPIs.#sessionsListFromQueryChunky(req, res, fields, null,
        async (err, list) => {
          await SessionAPIs.#sessionsPcapList(req, res, list, pcapWriter, extension);
        }, (err, total) => {
          if (!err) { return sendResult(total); }
          // Part of the list is missing, so a download that has started has to look cut off
          if (res.headersSent || req.arkimeWriterOptions?.out?.committed) {
            console.log('ERROR - aborting pcap download already in progress, could not fetch all the sessions');
            return res.destroy();
          }
          const text = err.message ?? String(err);
          return err.i18n
            ? res.serverError(400, text, err.i18n, err.i18nParams)
            : res.serverError(400, text, 'api.sessions.cantBuildQuery', { error: String(err) });
        });
    }
  }

  // --------------------------------------------------------------------------
  static #writePcapPool = [];
  static #getWritePcapBuffer () {
    let mem = SessionAPIs.#writePcapPool.pop();
    if (!mem) {
      mem = Buffer.alloc(0x10000); // 64k
    }
    return mem;
  }

  static #putWritePcapBuffer (buf) {
    if (SessionAPIs.#writePcapPool.length < 30) {
      SessionAPIs.#writePcapPool.push(buf);
    }
  }

  // --------------------------------------------------------------------------
  // Call cb when a download's client has read enough for more to be written, at once unless it is far behind
  static #MAX_UNREAD = 8 * 1024 * 1024;
  static #unread = new WeakMap(); // res => the cbs waiting for its client
  static #whenRead (res, cb) {
    if (res.destroyed || !(res.writableLength > SessionAPIs.#MAX_UNREAD)) { return cb(null); }
    const waiting = SessionAPIs.#unread.get(res);
    if (waiting) { return waiting.push(cb); }

    const cbs = [cb];
    SessionAPIs.#unread.set(res, cbs);
    const go = () => {
      res.removeListener('drain', go);
      res.removeListener('close', go);
      SessionAPIs.#unread.delete(res);
      for (const waitingCb of cbs) { waitingCb(null); }
    };
    res.on('drain', go);
    res.on('close', go);
  }

  // --------------------------------------------------------------------------
  static #pcapMime (extension) {
    return extension === 'pcapng' ? 'application/x-pcapng' : 'application/vnd.tcpdump.pcap';
  }

  // --------------------------------------------------------------------------
  // Finish a classic pcap export. A link type conflict is a JSON 400 while
  // nothing has been streamed yet; after that the only honest option is to
  // abort the download so the client doesn't keep a silently wrong file.
  static #endPcap (res, writerOptions, err) {
    const out = writerOptions?.out;
    if (err?.i18n) {
      if (out?.committed) {
        console.log('ERROR - aborting pcap download already in progress -', err.message);
        return res.destroy();
      }
      return res.serverError(400, err.message, err.i18n, err.i18nParams);
    }
    out?.commit();
    res.end();
  }

  // --------------------------------------------------------------------------
  static #newLinkTypeAcc () {
    return { linkTypes: new Set(), possible: new Set(), multi: false };
  }

  // --------------------------------------------------------------------------
  static #linkTypeCheckResult (acc) {
    const linkTypes = acc ? [...acc.linkTypes] : [];
    const result = {
      success: true,
      needsPcapng: linkTypes.length > 1,
      mayNeedPcapng: acc?.multi === true,
      linkTypes,
      possibleLinkTypes: acc ? [...acc.possible] : []
    };
    if (result.needsPcapng) {
      const err = PcapOutput.formatError(linkTypes);
      result.text = err.message;
      result.i18n = err.i18n;
      result.i18nParams = err.i18nParams;
    }
    return result;
  }

  // --------------------------------------------------------------------------
  static #mergeLinkTypeCheck (buffer, acc) {
    try {
      const json = JSON.parse(buffer.toString());
      for (const lt of json.linkTypes ?? []) { acc.linkTypes.add(lt); }
      for (const lt of json.possibleLinkTypes ?? []) { acc.possible.add(lt); }
      if (json.mayNeedPcapng) { acc.multi = true; }
    } catch (err) {
      console.log('ERROR - bad pcap check response', util.inspect(err, false, 50));
    }
  }

  // --------------------------------------------------------------------------
  // Cheap file-level look at the link types a classic pcap export of items
  // would contain, without reading any packets. Exact for classic pcap files
  // (one link type per file); a pcapng file with several link types only
  // records them as possible, since which interfaces a session used isn't
  // known until its packets are read. Remote nodes are skipped, they check
  // their own files. Items are session ids, list entries, or search hits.
  static async #pcapLinkTypeCheck (req, items, acc) {
    const seen = new Set();
    for (const item of items) {
      let fields = item?.fields;
      if (!fields?.packetPos || !fields?.node) {
        try {
          const options = ViewerUtils.addCluster(req.query?.cluster, { _source: false, fields: ['node', 'packetPos'] });
          const session = await Db.getSession(typeof item === 'string' ? item : Db.session2Sid(item), options);
          if (!session.found) { continue; }
          fields = session.fields;
        } catch (err) {
          continue;
        }
      }
      if (!fields?.packetPos || !await ViewerUtils.isLocalView(fields.node)) { continue; }
      if (internals.writers.get(Config.getFull(fields.node, 'pcapWriteMethod'))?.processSessionId) { continue; }

      for (const pos of fields.packetPos) {
        const key = `${fields.node}:${-pos}`;
        if (pos >= 0 || seen.has(key)) { continue; }
        seen.add(key);
        try {
          const file = await Db.fileIdToFile(fields.node, -pos);
          if (!file || schemes.get(file.scheme)?.getBlock) { continue; }
          const pcap = await SessionAPIs.#openPcap(fields.node, -pos);
          pcap.ref();
          const linkTypes = new Set(pcap.isPcapNG ? pcap.ngInterfaces.map(i => i.linkType) : [pcap.linkType]);
          pcap.unref();
          if (linkTypes.size === 1) {
            acc.linkTypes.add([...linkTypes][0]);
          } else {
            acc.multi = true;
            for (const lt of linkTypes) { acc.possible.add(lt); }
          }
        } catch (err) {
          // The export itself reports unreadable files
        }
      }
    }
    return acc;
  }

  // --------------------------------------------------------------------------
  static #remotePcapError (node, sessionPath, statusCode, buffer, writerOptions) {
    let json;
    try {
      json = JSON.parse(buffer.toString());
    } catch (err) {
    }
    if (json?.i18n) {
      const err = new Error(json.text);
      err.i18n = json.i18n;
      err.i18nParams = json.i18nParams;
      writerOptions.error ??= err;
    } else {
      console.log(`ERROR - node ${ArkimeUtil.sanitizeStr(node)} returned ${statusCode} for ${ArkimeUtil.sanitizeStr(sessionPath)}`);
    }
  }

  // --------------------------------------------------------------------------
  // Append a complete classic pcap fetched from another node to this export
  static #writeRemotePcap (res, buffer, writerOptions) {
    if (buffer.length < 24) { return; }
    const out = writerOptions.out ??= new PcapOutput(res, writerOptions.writeHeader !== false);
    const magic = buffer.readUInt32LE(0);
    let linkType;
    if (magic === 0xa1b2c3d4 || magic === 0xa1b23c4d) {
      linkType = buffer.readUInt32LE(20);
    } else if (magic === 0xd4c3b2a1 || magic === 0x4d3cb2a1) {
      linkType = buffer.readUInt32BE(20);
    } else {
      console.log('ERROR - remote pcap response is missing its file header');
      return;
    }
    const err = out.check(linkType);
    if (err) {
      writerOptions.error ??= err;
      return;
    }
    out.useHeaderBytes(buffer);
    out.write(buffer.subarray(24));
  }

  // --------------------------------------------------------------------------
  // Merge a complete pcapng fetched from another node into this export: drop
  // its Section Header Block, fold its Interface Description Blocks into the
  // export-wide link type -> interface id map (emitting an IDB only for link
  // types not seen before) and rewrite each Enhanced Packet Block's
  // interface_id to the merged id. Other blocks pass through untouched.
  static #writeRemotePcapNg (res, buffer, writerOptions) {
    const ngInterfaces = writerOptions.ngInterfaces ??= new Map();
    const remoteIds = [];
    let pos = 0;
    let start = 0;
    const flush = (end) => {
      if (end > start) { res.write(buffer.subarray(start, end)); }
    };

    while (pos + 12 <= buffer.length) {
      const blockType = buffer.readUInt32LE(pos);
      const blockLen = buffer.readUInt32LE(pos + 4);
      if (blockLen < 12 || blockLen % 4 !== 0 || pos + blockLen > buffer.length) { break; }

      if (blockType === 0x0A0D0D0A) { // Section Header Block
        if (buffer.readUInt32LE(pos + 8) !== 0x1A2B3C4D) {
          console.log('ERROR - remote pcapng response is not little-endian, skipping');
          return;
        }
        flush(pos);
        start = pos + blockLen;
        if (writerOptions.writeHeader) {
          res.write(Pcap.makeShbNg());
          writerOptions.writeHeader = false;
        }
      } else if (blockType === 0x00000001 && blockLen >= 20) { // Interface Description Block
        flush(pos);
        start = pos + blockLen;
        const linkType = buffer.readUInt16LE(pos + 8);
        let id = ngInterfaces.get(linkType);
        if (id === undefined) {
          id = ngInterfaces.size;
          ngInterfaces.set(linkType, id);
          res.write(Pcap.makeIdbNg(linkType, buffer.readUInt32LE(pos + 12)));
        }
        remoteIds.push(id);
      } else if (blockType === 0x00000006) { // Enhanced Packet Block
        buffer.writeUInt32LE(remoteIds[buffer.readUInt32LE(pos + 8)] ?? 0, pos + 8);
      }
      pos += blockLen;
    }
    flush(pos);
  }

  // --------------------------------------------------------------------------
  static #writePcap (res, id, writerOptions, doneCb) {
    const out = writerOptions.out ??= new PcapOutput(res, writerOptions.writeHeader !== false);
    let writePos = 0;
    let boffset = 0;
    const packets = new Map();
    let formatErr;

    let b = SessionAPIs.#getWritePcapBuffer();

    // Retrieve all the packets in parallel (10) and chunk
    // them when sending them
    SessionAPIs.processSessionId(id, false, (pcap, header) => {
      out.useSourceHeader(pcap, header);
    }, (pcap, packet, cb, pos) => {
      if (res.destroyed) { return cb('client left'); }
      if (formatErr) { return cb(formatErr); }
      formatErr = out.check(Pcap.packetLinkType(pcap, packet));
      if (formatErr) { return cb(formatErr); }

      // Save this packet in its spot, byte-for-byte as read from the source
      packets.set(pos, packet);

      // Send any packets we have in order
      while (packets.has(writePos)) {
        packet = packets.get(writePos);
        packets.delete(writePos);
        writePos++;

        if (boffset + packet.length > b.length) {
          const bToReturn = b;
          out.write(b.slice(0, boffset), () => {
            SessionAPIs.#putWritePcapBuffer(bToReturn);
          });
          boffset = 0;
          b = SessionAPIs.#getWritePcapBuffer();
        }
        packet.copy(b, boffset, 0, packet.length);
        boffset += packet.length;
      }
      SessionAPIs.#whenRead(res, cb);
    }, (err, session) => {
      if (res.destroyed) {
        SessionAPIs.#putWritePcapBuffer(b);
        return doneCb(null);
      }
      // processSessionId drops per packet errors once it has the session
      // fields, so the link type conflict has to be carried out by hand
      err = formatErr ?? err;
      if (err) {
        if (!err.i18n) {
          res.status(500);
          if (!ArkimeConfig.regressionTests) {
            console.trace('writePcap', err);
          }
        }
        SessionAPIs.#putWritePcapBuffer(b);
        return doneCb(err);
      }
      out.write(b.slice(0, boffset), () => {
        SessionAPIs.#putWritePcapBuffer(b);
        // Wait til this buffer is written to call doneCb
        doneCb(null);
      });
    }, undefined, 10);
  }

  // --------------------------------------------------------------------------
  static #writePcapNg (res, id, writerOptions, doneCb) {
    // One buffered EPB must fit entirely: a max-length packet (16-byte pcap
    // record header + up to ARKIME_PACKET_MAX_LEN=0x10000 bytes of frame) plus
    // the EPB header, padding, and trailing block length. 0x10100 leaves room.
    const ngBufSize = 0x10100;
    let b = Buffer.alloc(ngBufSize);
    let boffset = 0;

    // Map of link type -> interface id, shared across every session/file in this
    // export (writerOptions persists for the whole download). This merges and
    // dedups interfaces from multiple pcapng/pcap files: each distinct link type
    // gets exactly one Interface Description Block, and each packet's EPB
    // interface_id is remapped to it.
    writerOptions.ngInterfaces ??= new Map();
    const ngInterfaces = writerOptions.ngInterfaces;

    // Emit one IDB (lazily) the first time a link type is seen. IDBs go straight
    // to res, flushing any buffered EPBs first so they precede the EPBs that
    // reference them.
    const interfaceIdFor = (pcap, buffer) => {
      const linkType = (buffer.ngLinkType !== undefined) ? buffer.ngLinkType : pcap.linkType;
      let ifaceId = ngInterfaces.get(linkType);
      if (ifaceId === undefined) {
        ifaceId = ngInterfaces.size;
        if (boffset > 0) {
          res.write(b.slice(0, boffset));
          boffset = 0;
          b = Buffer.alloc(ngBufSize);
        }
        res.write(Pcap.makeIdbNg(linkType, 262144));
        ngInterfaces.set(linkType, ifaceId);
      }
      return ifaceId;
    };

    SessionAPIs.processSessionId(id, true, (pcap, buffer) => {
      if (writerOptions.writeHeader) {
        res.write(Pcap.makeShbNg());
        writerOptions.writeHeader = false;
      }
    }, (pcap, buffer, cb) => {
      if (res.destroyed) { return cb('client left'); }
      buffer = Pcap.exportRecord(pcap, buffer);
      const interfaceId = interfaceIdFor(pcap, buffer);

      if (boffset + buffer.length + 20 > b.length) {
        res.write(b.slice(0, boffset));
        boffset = 0;
        b = Buffer.alloc(ngBufSize);
      }

      /* Need to write the ng block, and convert the old timestamp */
      b.writeUInt32LE(0x00000006, boffset); // Block Type
      const len = ((buffer.length + 20 + 3) >> 2) << 2;
      b.writeUInt32LE(len, boffset + 4); // Block Len 1
      b.writeUInt32LE(interfaceId, boffset + 8); // Interface Id

      // exportRecord made the header little-endian microseconds
      // js has 53 bit numbers, this will overflow on Jun 05 2255
      const time = buffer.readUInt32LE(0) * 1000000 + buffer.readUInt32LE(4);
      b.writeUInt32LE(Math.floor(time / 0x100000000), boffset + 12); // Timestamp High
      b.writeUInt32LE(time % 0x100000000, boffset + 16); // Timestamp Low

      buffer.copy(b, boffset + 20, 8, buffer.length); // cap_len, packet_len, frame
      b.fill(0, boffset + 12 + buffer.length, boffset + 12 + buffer.length + (4 - (buffer.length % 4)) % 4); // padding
      boffset += len - 8;

      b.writeUInt32LE(0, boffset); // Options
      b.writeUInt32LE(len, boffset + 4); // Block Len 2
      boffset += 8;

      SessionAPIs.#whenRead(res, cb);
    }, (err) => {
      if (res.destroyed) { return doneCb(null); }
      if (err) {
        console.log('ERROR - writePcapNg', util.inspect(err, false, 50));
        return doneCb(err);
      }
      // Wait til this buffer is written to call doneCb, so a slow client slows the export instead of it all being buffered
      res.write(b.slice(0, boffset), () => {
        doneCb(null);
      });
    });
  }

  // --------------------------------------------------------------------------
  static #scrubbingBuffers;
  static async #pcapScrub (req, res, sid, whatToRemove) {
    if (SessionAPIs.#scrubbingBuffers === undefined) {
      // Sized to the max packet incl_len readPacket allows (65535)
      SessionAPIs.#scrubbingBuffers = [Buffer.alloc(65535), Buffer.alloc(65535), Buffer.alloc(65535)];
      SessionAPIs.#scrubbingBuffers[0].fill(0);
      SessionAPIs.#scrubbingBuffers[1].fill(1);
      const str = 'Scrubbed! Hoot! ';
      for (let i = 0; i < 65535 - str.length;) {
        i += SessionAPIs.#scrubbingBuffers[2].write(str, i);
      }
    }

    async function processFile (pcap, pos, i) {
      pcap.ref();
      try {
        const packet = await pcap.readPacket(pos);
        if (packet.length > 16) {
          try {
            const obj = {};
            try {
              pcap.decode(packet, obj);
            } catch (e) {
              // Without knowing where its headers end all of the packet is scrubbed
              console.log(`ERROR - Couldn't decode packet at ${pos}, scrubbing all of it -`, util.inspect(e, false, 50));
              delete obj.ip;
            }
            pcap.scrubPacket(obj, pos, SessionAPIs.#scrubbingBuffers[0], whatToRemove === 'all');
            pcap.scrubPacket(obj, pos, SessionAPIs.#scrubbingBuffers[1], whatToRemove === 'all');
            pcap.scrubPacket(obj, pos, SessionAPIs.#scrubbingBuffers[2], whatToRemove === 'all');
          } catch (e) {
            console.log(`ERROR - Couldn't scrub packet at ${pos} -`, util.inspect(e, false, 50));
          }
        } else {
          console.log(`ERROR - Couldn't scrub packet at ${pos}. Packet length <= 16.`);
        }
      } catch (err) {
        // Ignore error
      }
      pcap.unref();
    }

    const session = await Db.getSession(sid, { _source: false, fields: ['node', 'ipProtocol', 'packetPos'] });
    let fileNum;
    let itemPos = 0;
    let noScrubs = false; // best name ever
    const fields = session.fields;

    if (whatToRemove === 'spi') { // just removing es data for session
      await Db.deleteDocument(session._index, session._id);
      return fields;
    }

    // The node in the url was checked, but the session's own node picks the file to write
    if (!await ViewerUtils.isLocalView(fields.node)) {
      throw new Error('Session is on another node');
    }

    // scrub the pcap
    try {
      await async.eachLimit(fields.packetPos, 10, async (pos) => {
        if (pos < 0) {
          fileNum = pos * -1;
          return;
        }

        // Get the pcap file for this node and filenum, if it isn't opened then do the filename lookup and open it
        const opcap = Pcap.get(`write:${fields.node}:${fileNum}`);
        if (opcap.isCorrupt()) {
          throw new Error('Corrupt');
        }

        // Already open, just process
        if (opcap.isOpen()) {
          await processFile(opcap, pos, itemPos++);
          return;
        }

        // Do the filename lookup and open it
        let file;
        try {
          file = await Db.fileIdToFile(fields.node, fileNum);
          if (!file) {
            throw 'Missing file';
          }
        } catch (err) {
          console.log(`WARNING - Only have SPI data, PCAP file no longer available.  Couldn't look up in file table ${fields.node}-${fileNum}`);
          throw new Error(`Only have SPI data, PCAP file no longer available for ${fields.node}-${fileNum}`);
        }

        if (whatToRemove === 'pcap' && (file.uncompressedBits !== undefined || file.encoding !== undefined)) {
          noScrubs = true;
          return;
        }

        const ipcap = Pcap.get(`write:${fields.node}:${file.num}`);

        try {
          ipcap.openReadWrite(file);
        } catch (err) {
          console.log("ERROR - Couldn't open file during pcapScrub:", util.inspect(err, false, 50));
          throw new Error(`Couldn't open file for scrubbing pcap: ${err}`);
        }
        await processFile(ipcap, pos, itemPos++);
      });
    } catch (err) {
      if (whatToRemove === 'all') {
        try {
          await Db.deleteDocument(session._index, session._id);
        } catch (docErr) {
          // ignore
        }
      }
      throw err;
    }

    if (whatToRemove === 'all') { // also remove the session data
      await Db.deleteDocument(session._index, session._id);
    } else { // just set who/when scrubbed the pcap
      // Do the ES update
      const doc = {
        doc: {
          scrubby: req.user.userId || '-',
          scrubat: new Date().getTime()
        }
      };
      if (noScrubs) {
        doc.doc.packetLen = [];
        doc.doc.packetPos = [];
        doc.doc.fileId = [];
      }
      try {
        await Db.updateSession(session._index, session._id, doc);
      } catch (err) {
        // log error but continue
      }
    }

    return fields;
  }

  // --------------------------------------------------------------------------
  static async #scrubList (req, res, whatToRemove, list) {
    await async.eachLimit(list, 10, async (item) => {
      const fields = item.fields;

      if (await ViewerUtils.isLocalView(fields.node)) {
        // Get from our DISK
        await SessionAPIs.#pcapScrub(req, res, Db.session2Sid(item), whatToRemove);
      } else {
        // Get from remote DISK
        const sid = Db.session2Sid(item);
        if (!ViewerUtils.isSafeSegment(fields.node) || !ViewerUtils.isSafeSegment(sid)) {
          console.log('ERROR - scrubList skipping session with a bad node or id');
          return;
        }
        const scrubPath = `/api/session/${fields.node}/${sid}/scrub/${whatToRemove}`;
        // makeRequest is callback based, awaiting it without one throws in the
        // response handler, which is an uncaught exception, not a rejection
        await new Promise((resolve) => {
          ViewerUtils.makeRequest(fields.node, scrubPath, req.user, () => resolve());
        });
      }
    });
  }

  // --------------------------------------------------------------------------
  // EXPOSED HELPERS
  // --------------------------------------------------------------------------
  static async processSessionId (idOrSession, fullSession, headerCb, packetCb, endCb, maxPackets, limit) {
    // endCb must fire exactly once: psid helpers can call it directly on an error
    // path and again via their async.eachLimit completion callback
    const origEndCb = endCb;
    let endCbCalled = false;
    endCb = (err, fields, cutOff) => {
      if (endCbCalled) { return undefined; }
      endCbCalled = true;
      return origEndCb(err, fields, cutOff);
    };

    let extra;
    let options;
    if (!fullSession) {
      options = { _source: false, fields: 'node,network.packets,packetPos,source.ip,source.port,destination.ip,destination.port,ipProtocol,packetLen'.split(',') };
    }

    try {
      let session;
      if (typeof idOrSession === 'object') {
        const packetPos = idOrSession.fields?.packetPos;
        if (Array.isArray(packetPos) && packetPos.every(Number.isInteger) && ArkimeUtil.isString(idOrSession.fields.node)) {
          session = idOrSession;
        } else {
          session = await Db.getSession(Db.session2Sid(idOrSession), options);
        }
      } else {
        session = await Db.getSession(idOrSession, options);
        if (!session.found) {
          console.log('ERROR - session get error in processSessionId', 'Session not found');
          return endCb('Session not found', null);
        }
      }

      const fields = session.fields;

      if (!fields.packetPos) {
        return endCb(null, fields);
      }

      // The node in the url was checked, but the session's own node picks the file to read
      if (!await ViewerUtils.isLocalView(fields.node)) {
        console.log('ERROR - session in processSessionId is on another node', ArkimeUtil.sanitizeStr(fields.node));
        return endCb('Session is on another node', null);
      }

      // endCb is told when not all the packets were read, the last datagram can be missing fragments
      let cutOff = false;
      if (maxPackets && fields.packetPos.length > maxPackets) {
        fields.packetPos.length = maxPackets;
        cutOff = true;
      }

      /* Go through the list of packets and prefetch the id to file name mapping */
      let afileInfo;
      for (let i = 0, ilen = fields.packetPos.length; i < ilen; i++) {
        if (fields.packetPos[i] < 0) {
          afileInfo ??= await Db.fileIdToFile(fields.node, -1 * fields.packetPos[i]);
        }
      }

      /* Figure out which decoder to use */
      let psid;
      if (afileInfo?.scheme && schemes.has(afileInfo.scheme)) {
        const scheme = schemes.get(afileInfo.scheme);
        if (scheme && scheme.getBlock) {
          psid ??= SessionAPIs.#processSessionIdBlock;
          extra = scheme.getBlock;
        }
      } else {
        const pcapWriteMethod = Config.getFull(fields.node, 'pcapWriteMethod');
        const writer = internals.writers.get(pcapWriteMethod);
        if (writer && writer.processSessionId) {
          psid ??= writer.processSessionId;
        }
      }

      psid ??= SessionAPIs.#processSessionIdDisk;

      /* Decode the packets */
      psid(session, headerCb, packetCb, (err, psidFields) => {
        if (!psidFields) {
          return endCb(err, psidFields);
        }

        if (!psidFields.tags) {
          psidFields.tags = [];
        }

        return endCb(null, psidFields, cutOff);
      }, limit, extra);
    } catch (err) {
      console.log('ERROR - session get error in processSessionId', util.inspect(err, false, 50));
      return endCb(err, null);
    }
  }

  // --------------------------------------------------------------------------
  /**
   * Many Arkime Session requests support a standard set of query parameters.
   * These parameters can be used to filter and sort the returned data.
   * For large queries, prefer the POST method to avoid URL length limits, which allows you to include parameters in the request body (these override any URL duplicates).
   * Ensure parameters with special characters are URL encoded when placed in the URL.
   *
   * @typedef SessionsQuery
   * @type {object}
   * @param {number} date=1 - Perform the search from a specified number of hours ago until the present moment, where '-1' indicates searching all available data.
   * @param {string} expression - The search expression string, ensure URL encoded
   * @param {number} facets=0 - 1 = include the aggregation information for maps and timeline graphs.
   * @param {string} interval=auto - The timeline graph's bucket size: 'second', 'minute', 'hour', 'day', 'week', or 'auto' to pick one from the time range.
     'hourOfWeek' buckets by the hour and folds the buckets into a week, so each <name>Histo series is [[slot, value], ...] with slot 0 = Monday 00:00 .. 167 = Sunday 23:00 in the timezone parameter's zone, and the graph carries hourOfWeek: true.
   * @param {string} timezone=UTC - With interval=hourOfWeek, the IANA zone name (eg America/New_York) the hours are folded in; an unknown zone is UTC.
   * @param {number} length=100 - The number of items to return, beginning at start parameter, max is 2,000,000
   * @param {number} start=0 - The entry to start at for pagination purposes.
   * @param {number} startTime - If the date parameter is not set, this is the start time of data to return. Format is seconds since Unix EPOCH.
   * @param {number} stopTime  - If the date parameter is not set, this is the stop time of data to return. Format is seconds since Unix EPOCH.
   * @param {string} view - The Arkime view name to apply before the expression.
   * @param {string} order - Comma separated list of db field names to sort on. Data is sorted in order of the list supplied. Optionally can be followed by :asc or :desc for ascending or descending sorting.
   * @param {string} fields - Comma separated list of db field names to return.
     Default is ipProtocol, rootId, totDataBytes, client.bytes, server.bytes, firstPacket, lastPacket, source.ip, source.port, destination.ip, destination.port, network.packets, source.packets, destination.packets, network.bytes, source.bytes, destination.bytes, node, http.uri, source.geo.country_iso_code, destination.geo.country_iso_code, email.subject, email.src, email.dst, email.filename, dns.host, cert, irc.channel, http.xffGEO
   * @param {string} bounding=last - Query sessions based on different aspects of a session's time. Options include:
     'first' - First Packet: the timestamp of the first packet received for the session.
     'last' - Last Packet: The timestamp of the last packet received for the session.
     'both' - Bounded: Both the first and last packet timestamps for the session must be inside the time window.
     'either' - Session Overlaps: The timestamp of the first packet must be before the end of the time window AND the timestamp of the last packet must be after the start of the time window.
     'database' - Database: The timestamp the session was written to the database. This can be up to several minutes AFTER the last packet was received.
   * @param {boolean} strictly=false - When set the entire session must be inside the date range to be observed, otherwise if it overlaps it is displayed. Overwrites the bounding parameter, sets bounding to 'both'
   */

  // --------------------------------------------------------------------------
  static sessionsListFromIds (req, ids, fields, cb) {
    let processSegments = false;
    if (req?.query && ArkimeUtil.isString(req.query.segments) && SEGMENTS_REGEX.test(req.query.segments)) {
      if (!fields.includes('rootId')) { fields.push('rootId'); }
      processSegments = true;
    }

    const list = [];
    const nonArrayFields = ['ipProtocol', 'firstPacket', 'lastPacket', 'source.ip', 'source.port', 'source.geo.country_iso_code', 'destination.ip', 'destination.port', 'destination.geo.country_iso_code', 'network.bytes', 'totDataBytes', 'network.packets', 'node', 'rootId', 'http.xffGEO'];
    const fixFields = nonArrayFields.filter(x => fields.includes(x));

    const options = ViewerUtils.addCluster(req ? req.query.cluster : undefined, { _source: false, fields });
    options.arkime_unflatten = false;
    async.eachLimit(ids, 10, (id, nextCb) => {
      Db.getSession(id, options, (err, session) => {
        if (err) {
          return nextCb(null);
        }

        for (let i = 0; i < fixFields.length; i++) {
          const field = fixFields[i];
          if (session.fields[field] && Array.isArray(session.fields[field])) {
            session.fields[field] = session.fields[field][0];
          }
        }

        list.push(session);
        nextCb(null);
      });
    }, (err) => {
      if (processSegments) {
        BuildQuery.build(req, (err, query, indices) => {
          if (err) {
            console.log('ERROR - sessionsListFromIds', util.inspect(err, false, 50));
            return cb(err);
          }

          query.fields = fields;
          query._source = false;
          SessionAPIs.#sessionsListAddSegments(req, indices, query, list).then(addSegmentsList => {
            cb(null, addSegmentsList);
          }).catch(err => {
            cb(err);
          });
        });
      } else {
        cb(err, list);
      }
    });
  }

  // --------------------------------------------------------------------------
  static async addTagsList (allTagNames, sessionList, doneCb) {
    if (!sessionList.length) {
      console.log(`No sessions to add tags (${allTagNames}) to`);
      return doneCb ? doneCb(null) : null;
    }

    try {
      await async.eachLimit(sessionList, 10, async (session) => {
        if (!session.fields) {
          console.log('No Fields in addTagsList', session);
          return;
        }

        const cluster = (Config.getBool('multiES', false) && session.cluster) ? session.cluster : undefined;

        try {
          await Db.addTagsToSession(session._index, session._id, allTagNames, cluster);
        } catch (err) {
          console.log('ERROR - addTagsList', session, util.inspect(err, false, 50));
        }
      });
    } catch (err) {
      if (doneCb) { return doneCb(err); }
      throw err;
    }
    if (doneCb) { return doneCb(null); }
  }

  // --------------------------------------------------------------------------
  static async #removeTagsList (allTagNames, sessionList, doneCb) {
    if (!sessionList.length) {
      console.log(`No sessions to remove tags (${allTagNames}) from`);
      return doneCb ? doneCb(null) : null;
    }

    try {
      await async.eachLimit(sessionList, 10, async (session) => {
        if (!session.fields) {
          console.log('No Fields in removeTagsList', session);
          return;
        }

        const cluster = (Config.getBool('multiES', false) && session.cluster) ? session.cluster : undefined;

        try {
          await Db.removeTagsFromSession(session._index, session._id, allTagNames, cluster);
        } catch (err) {
          console.log('ERROR - removeTagsList', session, util.inspect(err, false, 50));
        }
      });
    } catch (err) {
      if (doneCb) { return doneCb(err); }
      throw err;
    }
    if (doneCb) { return doneCb(null); }
  }

  // --------------------------------------------------------------------------
  static async processSessionIdAndDecode (id, numPackets) {
    return new Promise((resolve, reject) => {
      let packets = [];
      // fullSession=false: decode/reassembly only reads ipProtocol and
      // source ip/port, all of which are in processSessionId's narrow field
      // list; the full-field fetch is expensive per session
      let decodeErrors = 0;
      SessionAPIs.processSessionId(id, false, null, (pcap, buffer, cb, i) => {
        // A packet that can't be decoded is left out, filtered below
        if (buffer.length > 16) {
          try {
            const obj = {};
            pcap.decode(buffer, obj);
            packets[i] = obj;
          } catch (e) {
            if (!decodeErrors++) {
              console.log('ERROR - processSessionIdAndDecode decode', ArkimeUtil.sanitizeStr(e.stack));
            }
          }
        }
        cb(null);
      }, async (err, session, cutOff) => {
        // A throw in here would leave the promise pending forever
        try {
          if (err) {
            console.log('ERROR - processSessionIdAndDecode', util.inspect(err, false, 50));
            return reject(err);
          }
          packets = Pcap.defrag(packets.filter(Boolean), cutOff);
          if (packets.length === 0) {
            return resolve({ session, packets: [] });
          } else if (packets[0].ip === undefined) {
            return resolve({ session, packets: [] });
          } else if (packets[0].ip.p === 1) {
            const { err: reassembleErr, results } = Pcap.reassemble_icmp(packets, numPackets);
            if (reassembleErr) return reject(reassembleErr);
            return resolve({ session, packets: results });
          } else if (packets[0].ip.p === 6) {
            // Check if any packets are fragments (p=0 due to pcap.js fragment handling)
            const hasFragments = packets.some(p => !p.tcp);
            if (hasFragments) {
              const { err: reassembleErr, results } = Pcap.reassemble_generic_ip(packets, numPackets);
              if (reassembleErr) return reject(reassembleErr);
              return resolve({ session, packets: results });
            } else {
              const key = ipaddr.parse(session.source.ip).toString();
              const { err, results } = await Pcap.reassemble_tcp(packets, numPackets, key + ':' + session.source.port);
              if (err) return reject(err);
              return resolve({ session, packets: results });
            }
          } else if (packets[0].ip.p === 17) {
            const { err: reassembleErr, results } = Pcap.reassemble_udp(packets, numPackets);
            if (reassembleErr) return reject(reassembleErr);
            return resolve({ session, packets: results });
          } else if (packets[0].ip.p === 132) {
            const { err: reassembleErr, results } = Pcap.reassemble_sctp(packets, numPackets);
            if (reassembleErr) return reject(reassembleErr);
            return resolve({ session, packets: results });
          } else {
            return resolve({ session, packets: [] });
          }
        } catch (e) {
          console.log('ERROR - processSessionIdAndDecode', util.inspect(e, false, 50));
          return reject(e);
        }
      }, numPackets, 10);
    });
  }

  // --------------------------------------------------------------------------
  // APIs
  // --------------------------------------------------------------------------
  /**
   * POST/GET - /api/buildquery
   *
   * This API allows you to build the query that Arkime viewer would use so you can use yourself against OpenSearch/Elasticsearch.
   *
   * @name /buildquery
   * @param {SessionsQuery} See_List - This API supports a common set of parameters documented in the SessionsQuery section
   * @returns {object} query - The elasticsearch query
   * @returns {object} indices - The elasticsearch indices that contain sessions in this query
   * @example
   *   Returns the OpenSearch/Elasticsearch query for all the sessions with the source IP of 1.2.3.4
   *   curl -v 'http://localhost:8005/api/buildquery?date=-1&expression=ip.src%3D%3D1.2.3.4'
   */
  static async getQuery (req, res) {
    try {
      const { query, indices } = await BuildQuery.buildPromise(req);

      if (req.query.fields) {
        query._source = false;
        query.fields = ViewerUtils.queryValueToArray(req.query.fields);
      }

      res.send({ esquery: query, indices });
    } catch (bsqErr) {
      return res.send(ViewerUtils.addErrorI18n({
        recordsTotal: 0,
        recordsFiltered: 0,
        error: bsqErr.toString()
      }, bsqErr));
    }
  }

  // --------------------------------------------------------------------------
  /**
   * POST/GET - /api/sessions OR /sessions.json
   *
   * Return all the JSON formatted session data based on the query parameters.
   *
   * @name /sessions
   * @param {SessionsQuery} See_List - This API supports a common set of parameters documented in the SessionsQuery section
   * @param {boolean} metricOnly=false - The graph carries only sessions and the metric's series, not the user's timeline data filters (each a sum per time bucket). The Sessions page sets it, the timeline draws one series at a time.
   * @param {string} metric - Optional numeric (integer) field exp whose sum per time bucket the graph also carries, the <dbField>Histo series. 'sessions' and non-numeric fields are ignored.
   * @param {boolean} graphOnly=false - Only the graph: no sessions (data is empty) and no map, one search with no hits. The Sessions page sets it when its graph type changes to one whose series it doesn't have.
   * @returns {object} map - The data to populate the sessions map
   * @returns {object} graph - The data to populate the sessions timeline graph
   * @returns {array} data - The list of sessions with the requested fields
   * @returns {number} recordsTotal - The total number of sessions Arkime knows about
   * @returns {number} recordsFiltered - The number of sessions matching query
   * @example
   *   Returns all the sessions with the source IP of 1.2.3.4
   *   curl -v 'http://localhost:8005/api/sessions?date=-1&expression=ip.src%3D%3D1.2.3.4'
   */
  static async getSessions (req, res) {
    let map = {}; // eslint-disable-line no-useless-assignment
    let graph = {};

    // The graph's extra series is the metric's, a numeric field resolved to its dbField so
    // buildQuery sums it and graphMerge emits it (see timelineFilters)
    req.query.metricField = ViewerUtils.metricDbField(req.query.metric);

    // just the graph, which needs the facets and nothing else
    const graphOnly = req.query.graphOnly === true || req.query.graphOnly === 'true';
    if (graphOnly) {
      req.query.facets = 1;
      req.query.map = false;
    }

    let options = {};
    if (req.query.cancelId) {
      options.cancelId = `${req.user.userId}::${req.query.cancelId}`;
    }
    options = ViewerUtils.addCluster(req.query.cluster, options);
    options.arkime_unflatten = parseInt(req.query.flatten) !== 1;

    const response = {
      data: [],
      map: {},
      graph: {},
      recordsTotal: 0,
      recordsFiltered: 0
    };

    try {
      const { query, indices } = await BuildQuery.buildPromise(req);

      let addMissing = false;
      if (req.query.fields) {
        query._source = false;
        query.fields = ViewerUtils.queryValueToArray(req.query.fields);
        for (const item of ['node', 'source.ip', 'source.port', 'destination.ip', 'destination.port']) {
          if (!query.fields.includes(item)) {
            query.fields.push(item);
          }
        }
      } else {
        addMissing = true;
        query._source = false;
        query.fields = [
          'ipProtocol', 'rootId', 'totDataBytes', 'client.bytes',
          'server.bytes', 'firstPacket', 'lastPacket', 'source.ip', 'source.port',
          'destination.ip', 'destination.port', 'network.packets', 'source.packets', 'destination.packets',
          'network.bytes', 'source.bytes', 'destination.bytes', 'node', 'http.uri', 'source.geo.country_iso_code',
          'destination.geo.country_iso_code', 'email.subject', 'email.src', 'email.dst', 'email.filename',
          'dns.host', 'cert', 'irc.channel', 'http.xffGEO'
        ];
      }

      // no hits, so it is one aggregations search
      if (graphOnly) {
        query.size = 0;
        for (const key of ['from', 'sort', 'fields', '_source']) { delete query[key]; }
      }

      if (query.aggregations && query.aggregations.dbHisto) {
        graph.interval = query.aggregations.dbHisto.histogram.interval;
      }

      if (Config.debug) {
        console.log(`/api/sessions ${indices} query`, JSON.stringify(query, null, 1));
      }

      let hideTags = req.user.settings.hideTags?.split(',').map(tag => tag.trim()).filter(tag => tag.length > 0);
      if (hideTags?.length === 0) {
        hideTags = undefined;
      }

      const [sessions, total] = await Promise.all([
        Db.searchSessions(indices, query, options),
        Db.numberOfDocuments(Db.getSessionIndices(), options.cluster ? { cluster: options.cluster } : {})
      ]);

      if (Config.debug) {
        console.log('/api/sessions result', util.inspect(sessions, false, 50));
      }

      if (sessions.error) { throw sessions.error; }

      map = ViewerUtils.mapMerge(sessions.aggregations);
      graph = ViewerUtils.graphMerge(req, query, sessions.aggregations);

      const results = { total: sessions.hits.total, results: [] };
      for (const hit of sessions.hits.hits) {
        const fields = hit.fields;
        if (fields === undefined) {
          continue;
        }

        if (hideTags && fields.tags) {
          // remove all entries from hideTags
          fields.tags = fields.tags.filter((tag) => !hideTags.includes(tag));
        }

        fields.id = Db.session2Sid(hit);

        if (addMissing) {
          if (options.arkime_unflatten) {
            for (const item of [['source', 'packets'], ['destination', 'packets'], ['source', 'bytes'], ['destination', 'bytes'], ['client', 'bytes'], ['server', 'bytes']]) {
              if (fields[item[0]] === undefined) {
                fields[item[0]] = {};
              }
              if (fields[item[0]][item[1]] === undefined) {
                fields[item[0]][item[1]] = -1;
              }
            }
          } else {
            for (const item of ['source.packets', 'destination.packets', 'source.bytes', 'destination.bytes', 'client.bytes', 'server.bytes']) {
              if (fields[item] === undefined) {
                fields[item] = -1;
              }
            }
          }
        }
        results.results.push(fields);
      }

      response.map = map;
      response.graph = graph;
      response.data = results.results;
      response.recordsTotal = total.count;
      response.recordsFiltered = results.total;
      res.logCounts(response.data.length, response.recordsFiltered, response.recordsTotal);
      return res.send(response);
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/sessions`, util.inspect(err, false, 50));
      response.error = err.message || err.toString();
      ViewerUtils.addErrorI18n(response, err);
      return res.send(response);
    }
  }

  // --------------------------------------------------------------------------
  /**
   * POST/GET - /api/sessions/csv OR /sessions.csv
   *
   * Return all the CSV formatted session data based on the query parameters.
   * @name /sessions/csv
   * @param {string} ids - Comma separated list of sessions to retrieve
   * @param {SessionsQuery} See_List - This API supports a common set of parameters documented in the SessionsQuery section
   * @returns {csv} csv - The csv with the sessions requested
   * @example
   *   Returns all the sessions with the source IP of 1.2.3.4
   *   curl -v 'http://localhost:8005/api/sessions/csv?date=-1&expression=ip.src%3D%3D1.2.3.4'
   */
  static getSessionsCSV (req, res) {
    ArkimeUtil.noCache(req, res, 'text/csv');

    // default fields to display in csv
    let fields = [
      'ipProtocol', 'firstPacket', 'lastPacket', 'source.ip', 'source.port', 'source.geo.country_iso_code',
      'destination.ip', 'destination.port', 'destination.geo.country_iso_code', 'network.bytes', 'totDataBytes', 'network.packets', 'node'
    ];

    // save requested fields because sessionsListFromQuery returns fields with
    // "rootId" appended onto the end
    let reqFields = fields;

    if (req.query.fields) {
      fields = reqFields = ViewerUtils.queryValueToArray(req.query.fields);
    }

    if (req.query.ids) {
      const ids = ViewerUtils.queryValueToArray(req.query.ids);
      SessionAPIs.sessionsListFromIds(req, ids, fields, (err, list) => {
        if (err) {
          console.log('ERROR - getSessionsCSV', util.inspect(err, false, 50));
          return res.end(JSON.stringify({ success: false, text: 'Can\'t get sessions from IDs', i18n: 'api.sessions.cantGetSessions' }));
        }
        SessionAPIs.#csvListWriter(req, res, ['start', 'data', 'end'], list, reqFields);
      });
    } else {
      SessionAPIs.#sessionsListFromQueryChunky(req, res, fields, () => {
        SessionAPIs.#csvListWriter(req, res, ['start'], null, reqFields);
      }, (err, chunk) => {
        SessionAPIs.#csvListWriter(req, res, ['data'], chunk, reqFields);
      }, (err) => {
        if (err) {
          console.log('ERROR - Could not build query for CSV', err);
          return res.type('text/plain').send('Could not build query. Err: ' + err);
        } else {
          SessionAPIs.#csvListWriter(req, res, ['end'], null, reqFields);
        }
      });
    }
  }

  // --------------------------------------------------------------------------
  /**
   * POST/GET - /api/spiview
   *
   * Builds an elasticsearch session query. Gets a list of field values with counts and returns them to the client.
   * @name /spiview
   * @param {SessionsQuery} See_List - This API supports a common set of parameters documented in the SessionsQuery section
   * @param {string} spi - Comma separated list of db fields to return. Optionally can be followed by :{count} to specify the number of values returned for the field (defaults to 100).
   * @returns {object} map - The data to populate the sessions map
   * @returns {object} graph - The data to populate the sessions timeline graph
   * @returns {object} spi - The list of spi fields with values and counts
   * @returns {object} protocols - The list of protocols with counts
   * @returns {number} recordsTotal - The total number of sessions Arkime knows about
   * @returns {number} recordsFiltered - The number of sessions matching query
   * @example
   *   Returns first 100 unique values for the destination.ip field for last 10 hours
   *   curl -v 'http://localhost:8005/api/spiview?spi=destination.ip:200&date=10
   */
  static getSPIView (req, res) {
    if (req.query.spi === undefined) {
      return res.send({ spi: {}, recordsTotal: 0, recordsFiltered: 0 });
    }

    const spiDataMaxIndices = +Config.get('spiDataMaxIndices', 4);

    if (parseFloat(req.query.date) === -1 && spiDataMaxIndices !== -1) {
      return res.send({ spi: {}, error: { text: "'All' date range not allowed for spiview query", i18n: 'api.sessions.allDateNotAllowedSpiview' } });
    }

    const response = { spi: {} };

    BuildQuery.build(req, (bsqErr, query, indices) => {
      if (bsqErr) {
        response.error = bsqErr.toString();
        ViewerUtils.addErrorI18n(response, bsqErr);
        return res.send(response);
      }

      delete query.sort;

      if (!query.aggregations) {
        query.aggregations = {};
      }

      if (parseInt(req.query.facets) === 1) {
        query.aggregations.protocols = {
          terms: { field: 'protocol', size: 1000 }
        };
      }

      for (const item of ViewerUtils.queryValueToArray(req.query.spi)) {
        const parts = item.split(':');
        if (parts[0] === 'fileand') {
          query.aggregations[parts[0]] = { terms: { field: 'node', size: 1000 }, aggregations: { fileId: { terms: { field: 'fileId', size: parts.length > 1 ? parseInt(parts[1], 10) : 10 } } } };
        } else {
          query.aggregations[parts[0]] = { terms: { field: parts[0] } };

          if (parts.length > 1) {
            query.aggregations[parts[0]].terms.size = parseInt(parts[1], 10);
          }
        }
      }

      query.size = 0;

      if (Config.debug) {
        console.log('/api/spiview query', JSON.stringify(query), 'indices', indices);
      }

      let map;
      let graph;

      const indicesa = indices.split(',');
      if (spiDataMaxIndices !== -1 && indicesa.length > spiDataMaxIndices) {
        indices = indicesa.slice(-spiDataMaxIndices).join(',');
        bsqErr = {
          message: `To save OpenSearch/Elasticsearch from blowing up, Arkime is reducing the number of spi data indices searched from ${indicesa.length} to ${spiDataMaxIndices} for this query.  The Arkime admin can increase the number of searched indices for future queries by setting spiDataMaxIndices to a larger value in the config file.  Indices being searched: ${indices}`,
          i18n: 'api.sessions.spiIndicesReduced',
          i18nParams: { from: indicesa.length, to: spiDataMaxIndices, indices }
        };
      }

      let protocols;
      let recordsFiltered = 0;
      let options = {};
      if (req.query.cancelId) {
        options.cancelId = `${req.user.userId}::${req.query.cancelId}`;
      }
      options = ViewerUtils.addCluster(req.query.cluster, options);

      Promise.all([Db.searchSessions(indices, query, options),
        Db.numberOfDocuments(Db.getSessionIndices(), options.cluster ? { cluster: options.cluster } : {})
      ]).then(async ([sessions, total]) => {
        if (Config.debug) {
          console.log('/api/spiview result', util.inspect(sessions, false, 50));
        }

        if (sessions.error) {
          const info = ViewerUtils.errorInfo(null, sessions);
          bsqErr = { message: info.text, i18n: info.i18n, i18nParams: info.i18nParams };
          console.log(`ERROR - ${req.method} /api/spiview`, util.inspect(sessions ? sessions.error : null, false, 50));
          sendResult();
          return;
        }

        recordsFiltered = sessions.hits.total;

        if (!sessions.aggregations) {
          sessions.aggregations = {};
          for (const spi in query.aggregations) {
            sessions.aggregations[spi] = { sum_other_doc_count: 0, buckets: [] };
          }
        }

        if (sessions.aggregations.ipProtocol) {
          for (const item of sessions.aggregations.ipProtocol.buckets) {
            item.key = Pcap.protocol2Name(item.key);
          }
        }

        if (parseInt(req.query.facets) === 1) {
          protocols = {};
          map = ViewerUtils.mapMerge(sessions.aggregations);
          graph = ViewerUtils.graphMerge(req, query, sessions.aggregations);
          for (const item of sessions.aggregations.protocols.buckets) {
            protocols[item.key] = item.doc_count;
          }

          delete sessions.aggregations.mapG1;
          delete sessions.aggregations.mapG2;
          delete sessions.aggregations.mapG3;
          delete sessions.aggregations.dbHisto;
          delete sessions.aggregations.byHisto;
          delete sessions.aggregations.protocols;
        }

        function sendResult () {
          try {
            response.map = map;
            response.graph = graph;
            response.error = bsqErr ? bsqErr.message : bsqErr;
            ViewerUtils.addErrorI18n(response, bsqErr);
            response.protocols = protocols;
            response.recordsTotal = total.count;
            response.spi = sessions.aggregations;
            response.recordsFiltered = recordsFiltered;
            res.logCounts(response.spi.count, response.recordsFiltered, response.recordsTotal);
            return res.send(response);
          } catch (e) {
            console.trace('fetch spiview error', ArkimeUtil.sanitizeStr(e.stack));
            response.error = e.toString();
            return res.send(response);
          }
        }

        if (!sessions.aggregations.fileand) {
          return sendResult();
        }

        let sodc = 0;
        let nresults = [];
        await Promise.all(sessions.aggregations.fileand.buckets.map(async (nobucket) => {
          sodc += nobucket.fileId.sum_other_doc_count;
          await Promise.all(nobucket.fileId.buckets.map(async (fsitem) => {
            try {
              const file = await Db.fileIdToFile(nobucket.key, fsitem.key);
              if (file && file.name) {
                nresults.push({ key: file.name, doc_count: fsitem.doc_count });
              }
            } catch (err) {
              // Ignore error
            }
          }));
        }));
        nresults = nresults.sort((a, b) => {
          if (a.doc_count === b.doc_count) {
            return a.key.localeCompare(b.key);
          }
          return b.doc_count - a.doc_count;
        });
        sessions.aggregations.fileand = { doc_count_error_upper_bound: 0, sum_other_doc_count: sodc, buckets: nresults };
        return sendResult();
      }).catch((err) => {
        console.log(`ERROR - ${req.method} /api/spiview`, util.inspect(err, false, 50));
        return res.serverError(500, 'Error retrieving spiview data', 'api.sessions.spiviewFetchError');
      });
    });
  }

  // --------------------------------------------------------------------------
  /**
   * POST/GET - /api/spigraph
   *
   * Builds an elasticsearch session query. Gets a list of values for a field with counts and graph data and returns them to the client.
   * @name /spigraph
   * @param {SessionsQuery} See_List - This API supports a common set of parameters documented in the SessionsQuery section
   * @param {string} exp - The expression field to return data for. Either exp or field is required, field is given priority if both are present.
   * @param {string} field=node - The database field to return data for. Either exp or field is required, field is given priority if both are present.
   * @param {string} metric - Optional numeric (integer) field exp (dashboard widgets). When set, its per-value sum is added as a <dbField>Histo timeline series and per-item total (drives heatmap intensity / treemap size). 'sessions' and non-numeric fields are ignored (doc_count is used).
   * @param {string} metricAgg - Optional percentile of the metric instead of its sum: 'p50' (the median), 'p90', 'p95' or 'p99'. The graph and each item then carry a <dbField>:p<N>Histo series, the percentile of each time bucket, and the item's <dbField>:p<N>Histo total is the percentile over the whole time range (sort by it to rank the values: the 1000 with the most sessions, or twice size when that is more, are ranked). Not with interval=hourOfWeek, and refused by a multi viewer.
   * @param {boolean} graphOnly=false - Only the search's own graph and map: no per-value items (items is empty), so no search per value
   * @param {boolean} metricOnly=false - The graphs carry only sessions and the metric's series, not the user's timeline data filters (each a sum per time bucket and value)
   * @returns {object} map - The data to populate the main/aggregate spigraph sessions map
   * @returns {object} graph - The data to populate the main/aggregate spigraph sessions timeline graph
   * @returns {array} items - The list of field values with their corresponding timeline graph and map data
   * @returns {number} recordsTotal - The total number of sessions Arkime knows about
   * @returns {number} recordsFiltered - The number of sessions matching query
   */
  static getSPIGraph (req, res) {
    req.query.facets = 1;

    // req.query.exp -> req.query.field by viewer.js:expToField

    if (req.query.field !== undefined && !ArkimeUtil.isString(req.query.field, 0)) {
      return res.serverError(403, `Bad 'field' parameter`, 'api.sessions.badFieldParam');
    }

    // Optional metric (dashboard widgets): a numeric field exp whose per-value
    // sum drives heatmap intensity / treemap size. Resolve it to a dbField and
    // stash it so buildQuery sums it and graphMerge emits a <dbField>Histo series
    // (reusing the timeline-data-filter machinery). 'sessions' and non-numeric
    // fields resolve to undefined and are ignored (doc_count is used instead).
    const metricDbField = ViewerUtils.metricDbField(req.query.metric);
    // a percentile can't be summed into the timeline data filters (or folded
    // into a week), so it gets its own series, <dbField>:p<N>Histo, from a
    // percentiles aggregation per time bucket and one over the whole range
    const percent = req.query.interval === 'hourOfWeek' ? undefined : ViewerUtils.metricPercent(req.query.metricAgg);
    req.metricPercentile = undefined;
    if (metricDbField && percent) {
      if (ViewerUtils.mergesClusters(req.query.cluster)) {
        return res.serverError(400, 'Percentiles are not supported across clusters', 'api.sessions.percentilesMultiES');
      }
      req.metricPercentile = { field: metricDbField, percent, key: `${metricDbField}:p${percent}` };
    } else if (metricDbField) {
      req.query.metricField = metricDbField;
    }
    const pct = req.metricPercentile;
    // a sort by a percentile series the items won't carry (an hour of week fold
    // sums instead, or another percentile than metricAgg's) ranks by the
    // field's sum, the <dbField>Histo series they do carry
    const pctSort = /^(.+):p\d+Histo$/.exec(req.query.sort || '');
    if (pctSort && !(pct && req.query.sort === `${pct.key}Histo`)) {
      req.query.sort = `${pctSort[1]}Histo`;
    }

    BuildQuery.build(req, (bsqErr, query, indices) => {
      const results = { items: [], graph: {}, map: {} };
      if (bsqErr) {
        return res.serverError(403, bsqErr.toString(), bsqErr.i18n, bsqErr.i18nParams);
      }

      let options = {};
      if (req.query.cancelId) {
        options.cancelId = `${req.user.userId}::${req.query.cancelId}`;
      }
      options = ViewerUtils.addCluster(req.query.cluster, options);

      delete query.sort;
      query.size = 0;
      const size = ViewerUtils.clampInt(req.query.size, 20, SessionAPIs.#spigraphMaxSize);

      let field = req.query.field || 'node';

      if (req.query.exp === 'ip.dst:port') { field = 'ip.dst:port'; }

      // just the search's own graph (a dashboard timeline or sparkline): no
      // values to rank, so no terms aggregation and no search per value
      const graphOnly = req.query.graphOnly === true || req.query.graphOnly === 'true';
      if (!graphOnly) {
        if (field === 'ip.dst:port') {
          query.aggregations.field = { terms: { field: 'destination.ip', size }, aggregations: { sub: { terms: { field: 'destination.port', size } } } };
        } else if (field === 'fileand') {
          query.aggregations.field = { terms: { field: 'node', size: 1000 }, aggregations: { sub: { terms: { field: 'fileId', size } } } };
        } else {
          query.aggregations.field = { terms: { field, size: size * 2 } };
        }
      }

      // Rank the candidate Top-N pool by the sort metric. Without this the terms agg
      // returns the top size*2 BY SESSION COUNT (ES default) before the metric sort
      // runs, dropping high-metric/low-count values. Order by the <dbField>Histo sum.
      const sortPercentile = !graphOnly && pct && req.query.sort === `${pct.key}Histo`;

      // the search's percentile over the whole range (its total): the same digest whatever
      // the sort, so the graph says the same as a graphOnly one
      if (pct) { Object.assign(query.aggregations, ViewerUtils.percentileAggs(pct.key, pct.field, pct.percent)); }
      const sortMetricField = !graphOnly && !sortPercentile && /Histo$/.test(req.query.sort || '') && req.query.sort !== 'sessionsHisto'
        ? req.query.sort.replace(/Histo$/, '')
        : undefined;
      // A percentile ranks the values with the most sessions (ES's default order), see
      // ViewerUtils.PERCENTILE_RANK_CANDIDATES
      const rankPercentile = sortPercentile && !query.aggregations.field.aggregations;
      if (rankPercentile) {
        query.aggregations.field.aggregations = ViewerUtils.percentileAggs('metricValue', pct.field, pct.percent, true);
        query.aggregations.field.terms.size = Math.max(size * 2, ViewerUtils.PERCENTILE_RANK_CANDIDATES);
      } else if (sortMetricField && !query.aggregations.field.aggregations) {
        query.aggregations.field.aggregations = { metricValue: { sum: { field: sortMetricField } } };
        query.aggregations.field.terms.order = { metricValue: 'desc' };
      }

      Promise.all([
        Db.numberOfDocuments(Db.getSessionIndices(), options.cluster ? { cluster: options.cluster } : {}),
        Db.searchSessions(indices, query, options)
      ]).then(([total, result]) => {
        if (result.error) { throw result.error; }

        results.recordsTotal = total.count;
        results.recordsFiltered = result.hits.total;

        results.graph = ViewerUtils.graphMerge(req, query, result.aggregations);
        results.map = ViewerUtils.mapMerge(result.aggregations);

        if (graphOnly) { return res.send(results); }

        if (!result.aggregations) {
          result.aggregations = { field: { buckets: [] } };
        }

        const aggs = rankPercentile
          ? ViewerUtils.rankByPercentile(result.aggregations.field.buckets, 'metricValue', pct.percent).slice(0, size * 2)
          : result.aggregations.field.buckets;
        const filter = { term: {} };
        const sfilter = { term: {} };
        query.query.bool.filter.push(filter);

        if (field === 'ip.dst:port' || field === 'fileand') {
          query.query.bool.filter.push(sfilter);
        }

        delete query.aggregations.field;

        // each value's own search follows. Ranked by the percentile, a value's total is the
        // t-digest the candidates were ranked by, so the values shown are the ones ranked first
        // (ip.dst:port and fileand aren't ranked by it, their totals stay the HDR one)
        if (rankPercentile) { Object.assign(query.aggregations, ViewerUtils.percentileAggs(pct.key, pct.field, pct.percent, true)); }

        let queriesInfo = [];
        async function endCb () {
          queriesInfo = queriesInfo.sort((a, b) => b.doc_count - a.doc_count).slice(0, size * 2);
          const queries = queriesInfo.map((item) => { return item.query; });
          // nothing matched, the send below only runs per response
          if (queries.length === 0) { return res.send(results); }

          try {
            const { body: searchResult } = await Db.msearchSessions(indices, queries, options);

            for (let i = 0; i < searchResult.responses.length; i++) {
              const item = searchResult.responses[i];
              const response = {
                name: queriesInfo[i].key,
                count: queriesInfo[i].doc_count
              };

              response.graph = ViewerUtils.graphMerge(req, query, item.aggregations);

              const histoKeys = Object.keys(results.graph).filter(j => j.toLowerCase().includes('histo'));
              const xMinName = histoKeys.reduce((prev, curr) => results.graph[prev][0][0] < results.graph[curr][0][0] ? prev : curr);
              const histoXMin = results.graph[xMinName][0][0];
              const xMaxName = histoKeys.reduce((prev, curr) => {
                return results.graph[prev][results.graph[prev].length - 1][0] > results.graph[curr][results.graph[curr].length - 1][0] ? prev : curr;
              });
              const histoXMax = results.graph[xMaxName][results.graph[xMaxName].length - 1][0];

              if (response.graph.xmin === null) {
                response.graph.xmin = results.graph.xmin || histoXMin;
              }

              if (response.graph.xmax === null) {
                response.graph.xmax = results.graph.xmax || histoXMax;
              }

              response.map = ViewerUtils.mapMerge(item.aggregations);

              results.items.push(response);
              for (const key of histoKeys) {
                response[key] = 0.0;
              }

              const graph = response.graph;
              for (let j = 0; j < histoKeys.length; j++) {
                const histoKey = histoKeys[j];
                for (let k = 0; k < graph[histoKey].length; k++) {
                  response[histoKey] += graph[histoKey][k][1];
                }
              }

              if (graph['network.packetsTotal'] !== undefined) {
                response['network.packetsHisto'] = graph['network.packetsTotal'];
              }
              if (graph.totDataBytesTotal !== undefined) {
                response.totDataBytesHisto = graph.totDataBytesTotal;
              }
              if (graph['network.bytesTotal'] !== undefined) {
                response['network.bytesHisto'] = graph['network.bytesTotal'];
              }
              // a percentile's total isn't its buckets added up
              if (pct) { response[`${pct.key}Histo`] = graph[`${pct.key}Total`]; }

              if (results.items.length === searchResult.responses.length) {
                const s = req.query.sort || 'sessionsHisto';
                results.items = results.items.sort((a, b) => {
                  let sortResult;
                  if (s === 'name') {
                    sortResult = a.name.localeCompare(b.name);
                  } else {
                    sortResult = b[s] - a[s];
                  }
                  return sortResult;
                }).slice(0, size);
                return res.send(results);
              }
            }
          } catch (err) {
            console.log(`ERROR - ${req.method} /api/spigraph`, util.inspect(err, false, 50));
            return res.send(results);
          }
        }

        const intermediateResults = [];
        async function findFileNames () {
          await Promise.all(intermediateResults.map(async (fsitem) => {
            const split = fsitem.key.split(':');
            const node = split[0];
            const fileId = split[1];
            try {
              const file = await Db.fileIdToFile(node, fileId);
              if (file && file.name) {
                queriesInfo.push({ key: file.name, doc_count: fsitem.doc_count, query: fsitem.query });
              }
            } catch (err) {
              // Ignore error
            }
          }));
          endCb();
        }

        for (const item of aggs) {
          if (field === 'ip.dst:port') {
            filter.term['destination.ip'] = item.key;
            const sep = (item.key.indexOf(':') === -1) ? ':' : '.';
            for (const sitem of item.sub.buckets) {
              sfilter.term['destination.port'] = sitem.key;
              queriesInfo.push({ key: item.key + sep + sitem.key, doc_count: sitem.doc_count, query: JSON.stringify(query) });
            }
          } else if (field === 'fileand') {
            filter.term.node = item.key;
            for (const sitem of item.sub.buckets) {
              sfilter.term.fileId = sitem.key;
              intermediateResults.push({ key: filter.term.node + ':' + sitem.key, doc_count: sitem.doc_count, query: JSON.stringify(query) });
            }
          } else {
            filter.term[field] = item.key;
            queriesInfo.push({ key: item.key, doc_count: item.doc_count, query: JSON.stringify(query) });
          }
        }

        if (field === 'fileand') { return findFileNames(); }

        return endCb();
      }).catch((err) => {
        console.log(`ERROR - ${req.method} /api/spigraph`, util.inspect(err, false, 50));
        const info = ViewerUtils.errorInfo(err);
        return res.serverError(403, info.text, info.i18n, info.i18nParams);
      });
    });
  }

  // --------------------------------------------------------------------------
  // Whether a field's values, as an aggregation answers them, can be searched
  // for by name: a date's can't without its format
  static #canNameValues (field) {
    return !!field?.dbField && field.type !== 'seconds' && field.type !== 'date';
  }

  // Limit a search, and a terms aggregation of it, to these values of the
  // aggregation's field, as ViewerUtils.bucketValue names them. The filter
  // leaves out the sessions without any of them, include the other values of
  // the sessions that have several.
  // filter false leaves the filter out: every session is searched and counted
  // in the total, the aggregation is the same.
  static #onlyValues (query, terms, values, filter = true) {
    if (filter) {
      query.query.bool.filter = [...[].concat(query.query.bool.filter ?? []), { terms: { [terms.field]: values } }];
    }
    terms.include = values;
    terms.size = values.length;
  }

  // --------------------------------------------------------------------------
  /**
   * POST/GET - /api/spigraphhierarchy
   *
   * Builds an elasticsearch session query. Gets a list of values for each field with counts and returns them to the client.
   * @name /spigraphhierarchy
   * @param {SessionsQuery} See_List - This API supports a common set of parameters documented in the SessionsQuery section
   * @param {string} exp - Comma separated list of db fields to populate the graph/table.
   * @param {number} size=20 - The number of values to return for each field
   * @param {string} sizes - Comma separated per-field sizes, overriding size for the fields they line up with
   * @param {boolean} other=false - When set each level gets an "Other" child holding the sessions outside its top values
   * @param {string} mode - 'unique' returns each field's own top values (independent lists, like /unique per field, not combinations like /multiunique) in columns instead of the nested results
   * @param {boolean} ipCounts=true - When false the unique source and destination ip counts of each value (srcips, dstips) are left out, a much lighter search for nested fields
   * @param {boolean} strictly=false - When set the entire session must be inside the date range to be observed, otherwise if it overlaps it is displayed. Overwrites the bounding parameter, sets bounding to 'both'
   * @returns {object} hierarchicalResults - The nested data to populate the treemap or pie (an "Other" child carries other: true)
   * @returns {array} tableResults - The list data to populate the table
   * @returns {array} columns - With mode=unique only (and instead of the two above): one { exp, values: [{ name, size, srcips, dstips }] } per field, in exp order
   */
  static getSPIGraphHierarchy (req, res) {
    if (req.query.exp === undefined) {
      return res.serverError(403, 'Missing exp parameter', 'api.sessions.missingExpParam');
    }

    const fields = [];
    const parts = req.query.exp.split(',');
    for (let i = 0; i < parts.length; i++) {
      if (Object.hasOwn(SessionAPIs.#scriptAggs, parts[i])) {
        fields.push(SessionAPIs.#scriptAggs[parts[i]]);
        continue;
      }
      const field = Config.getFieldsMap()[parts[i]];
      if (!field) {
        return res.serverError(403, `Unknown expression ${parts[i]}\n`, 'api.sessions.unknownExpression', { expression: parts[i] });
      }
      fields.push(field);
    }

    BuildQuery.build(req, (err, query, indices) => {
      if (err) {
        console.log(`ERROR - ${req.method} /api/spigraphhierarchy`, util.inspect(err, false, 50));
        return res.serverError(403, err.message ?? String(err), err.i18n, err.i18nParams);
      }

      query.size = 0; // Don't need any real results, just aggregations
      delete query.sort;
      delete query.aggregations;
      const size = ViewerUtils.clampInt(req.query.size, 20, SessionAPIs.#spigraphMaxSize);
      // a per-field size wins over the shared one (eg a split pie: a few pies
      // of many slices each)
      const sizes = ArkimeUtil.isString(req.query.sizes) ? req.query.sizes.split(',') : [];
      const levelSizes = fields.map((field, i) => ViewerUtils.clampInt(sizes[i], size, SessionAPIs.#spigraphMaxSize));
      const other = req.query.other === true || req.query.other === 'true';
      // unique: each field's own top values, not their combinations
      const unique = req.query.mode === 'unique';
      // The unique ip counts are two sketches for every value of every level on every shard,
      // most of a nested search's memory, so a caller that doesn't show them leaves them out
      const ipCounts = req.query.ipCounts !== false && req.query.ipCounts !== 'false';

      // Only our own scriptAggs supply painless, never a field doc
      const termsAgg = (i) => {
        const agg = {
          terms: Object.hasOwn(SessionAPIs.#scriptAggs, parts[i])
            ? { script: { lang: 'painless', source: SessionAPIs.#scriptAggs[parts[i]].script }, size: levelSizes[i] }
            : { field: fields[i].dbField, size: levelSizes[i] }
        };
        if (ipCounts) {
          agg.aggregations = {
            srcip: { cardinality: { field: 'source.ip' } },
            dstip: { cardinality: { field: 'destination.ip' } }
          };
        }
        return agg;
      };

      if (!query.query.bool.filter) {
        query.query.bool.filter = [];
      }

      if (unique) {
        // sibling aggregations of one search: a session counts in a field's
        // list when it has that field, whatever the others
        query.aggregations = {};
        for (let i = 0; i < fields.length; i++) {
          query.aggregations[`field${i}`] = termsAgg(i);
        }
      } else {
        let lastQ = query;
        for (let i = 0; i < fields.length; i++) {
          // Require that each field exists
          query.query.bool.filter.push({ exists: { field: fields[i].dbField } });
          lastQ.aggregations ??= { };
          lastQ.aggregations.field = termsAgg(i);
          lastQ = lastQ.aggregations.field;
        }
      }

      if (Config.debug > 2) {
        console.log('/api/spigraphhierarchy aggregations', indices, JSON.stringify(query, false, 2));
      }

      const options = ViewerUtils.addCluster(req.query.cluster);
      // so a request the page abandons (a newer one replaced it, the page
      // closed) cancels its search rather than running it to completion
      if (req.query.cancelId) {
        options.cancelId = `${req.user.userId}::${req.query.cancelId}`;
      }

      // Counting every value of the first field with its nested ones, to show
      // only the top few, is most of a search three or more fields deep, so
      // OpenSearch/Elasticsearch is asked for the first field's top values, then
      // for what is under those. With two fields the extra search costs as much
      // as it saves.
      const search = async () => {
        const firstField = query.aggregations.field?.terms.field;
        if (unique || fields.length < 3 || !firstField || !Db.sessionsOnEs() || !SessionAPIs.#canNameValues(fields[0])) {
          return Db.searchSessions(indices, query, options);
        }
        const first = await Db.searchSessions(indices, { ...query, aggregations: { field: { terms: query.aggregations.field.terms } } }, options);
        const topValues = first.aggregations?.field;
        // a multi viewer merges more values than were asked for
        cutToSize(topValues, levelSizes[0]);
        // no values, or all of them are shown
        if (!topValues?.buckets?.length) { return first; }
        if (!(topValues.sum_other_doc_count > 0)) { return Db.searchSessions(indices, query, options); }

        const nested = structuredClone(query);
        SessionAPIs.#onlyValues(nested, nested.aggregations.field.terms, topValues.buckets.map(ViewerUtils.bucketValue));
        const result = await Db.searchSessions(indices, nested, options);
        const agg = result.aggregations?.field;
        if (agg) {
          // the rest: what the first search left out, less what its counts missed of the top values
          const sessions = (buckets) => buckets.reduce((sum, b) => sum + b.doc_count, 0);
          agg.sum_other_doc_count = Math.max(0, topValues.sum_other_doc_count + sessions(topValues.buckets) - sessions(agg.buckets));
        }
        return result;
      };

      const answer = (err, result) => {
        if (err) {
          console.log(`ERROR - ${req.method} /api/spigraphhierarchy`, util.inspect(err, false, 50));
          const info = ViewerUtils.errorInfo(err);
          return res.serverError(400, info.text, info.i18n, info.i18nParams);
        }

        if (Config.debug > 2) {
          console.log('/api/spigraphhierarchy result', JSON.stringify(result, false, 2));
        }

        // a multi viewer merges more values than were asked for, so each list
        // is cut back to its size
        if (unique) {
          const columns = fields.map((field, i) => ({
            exp: parts[i],
            values: (result.aggregations?.[`field${i}`]?.buckets ?? []).slice(0, levelSizes[i]).map(bucket => ({
              name: bucket.key,
              size: bucket.doc_count,
              srcips: bucket.srcip?.value,
              dstips: bucket.dstip?.value
            }))
          }));
          return res.send({ success: true, columns });
        }
        // the nested levels are cut by the merge itself; the first one here,
        // its cut values folded into the level's "Other" as the merge does
        cutToSize(result.aggregations?.field, levelSizes[0]);

        // format the data for the pie graph
        const hierarchicalResults = { name: 'Top Talkers', children: [] };
        function addDataToPie (agg, addTo) {
          const buckets = agg.buckets;
          for (let i = 0; i < buckets.length; i++) {
            const bucket = buckets[i];
            const obj = {
              name: bucket.key,
              size: bucket.doc_count
            };
            if (bucket.srcip !== undefined) {
              obj.srcips = bucket.srcip.value;
              obj.dstips = bucket.dstip.value;
            }
            addTo.push(obj);
            if (bucket.field) {
              addTo[i].children = [];
              addTo[i].size = undefined; // size is interpreted from children
              addTo[i].sizeValue = bucket.doc_count; // keep sizeValue for display
              if (bucket.srcip !== undefined) {
                obj.srcips = bucket.srcip.value;
                obj.dstips = bucket.dstip.value;
              }
              addDataToPie(bucket.field, addTo[i].children);
            }
          }
          // the sessions outside this level's top values, as one leaf
          if (other && agg.sum_other_doc_count > 0) {
            addTo.push({ name: 'Other', other: true, size: agg.sum_other_doc_count });
          }
        }

        // There is 1 entry per row, the entry is determined by the leaves, with an array of parents.
        // This uses a depth first search.
        const tableResults = [];
        function addDataToTable (parents, buckets) {
          for (const bucket of buckets) {
            if (bucket.field) {
              // Not leaf - add this one to parents list, recurse, and remove from parents list
              parents.push({
                name: bucket.key,
                size: bucket.doc_count
              });
              // Make a copy of parents since the callee saves and we modified after calling
              addDataToTable(JSON.parse(JSON.stringify(parents)), bucket.field.buckets);
              parents.pop();
            } else {
              // Leaf - add an entry to tableResults
              tableResults.push({
                name: bucket.key,
                size: bucket.doc_count,
                parents
              });
            }
          }
        }

        // a search with no aggregations (nothing matched the indices) is an empty hierarchy
        const topAgg = result.aggregations?.field ?? { buckets: [] };
        addDataToPie(topAgg, hierarchicalResults.children);
        addDataToTable([], topAgg.buckets);

        return res.send({
          success: true,
          tableResults,
          hierarchicalResults
        });
      };
      search().then(result => answer(null, result), err => answer(err));
    });
  }

  // --------------------------------------------------------------------------
  /**
   * POST/GET - /api/unique
   *
   * Builds an elasticsearch session query. Gets a list of unique field values (with or without counts) and sends them to the client.
   * @name /unique
   * @param {SessionsQuery} See_List - This API supports a common set of parameters documented in the SessionsQuery section
   * @param {number} counts=0 - Whether to return counts with the list of unique field values. Defaults to 0. 0 = no counts, 1 - counts.
   * @param {string} exp - The expression field to return unique data for. Either exp or field is required, field is given priority if both are present.
   * @param {string} field - The database field to return unique data for. Either exp or field is required, field is given priority if both are present.
   * @returns {string} The list of unique fields (with counts if requested)
   */
  static getUnique (req, res) {
    if (req.query.autocomplete !== undefined) {
      // we want a json array returned when providing the autocomplete options in the search typeahead
      ArkimeUtil.noCache(req, res, 'application/json; charset=utf-8');
    } else {
      ArkimeUtil.noCache(req, res, 'text/plain; charset=utf-8');
    }

    // req.query.exp -> req.query.field by viewer.js:expToField

    if (!ArkimeUtil.isString(req.query.field)) {
      return res.send('Missing field or exp parameter');
    }

    /* How should the results be written.  Use setImmediate to not blow stack frame */
    let writeCb;
    let doneCb;
    const items = [];
    let aggSize = +Config.get('maxAggSize', 10000);

    if (req.query.autocomplete !== undefined) {
      if (!Config.getBool('valueAutoComplete', !Config.getBool('multiES', false))) {
        res.send([]);
        return;
      }

      const spiDataMaxIndices = +Config.get('spiDataMaxIndices', 4);
      if (spiDataMaxIndices !== -1) {
        if (req.query.date === '-1' ||
            (req.query.date !== undefined && +req.query.date > spiDataMaxIndices)) {
          console.log(`INFO For autocomplete replacing date=${ArkimeUtil.safeStr(req.query.date)} with ${spiDataMaxIndices}`);
          req.query.date = spiDataMaxIndices;
        }
      }

      aggSize = 1000; // lower agg size for autocomplete
      doneCb = () => {
        res.send(items);
      };

      writeCb = (item) => {
        items.push(item.key);
      };
    } else if (parseInt(req.query.counts, 10) || 0) {
      writeCb = (item) => {
        res.write(`${item.key}, ${item.doc_count}\n`);
      };
    } else {
      writeCb = (item) => {
        res.write(`${item.key}\n`);
      };
    }

    /* How should each item be processed. */
    let eachCb = writeCb;

    if (req.query.field.match(/(ip.src:port.src|a1:p1|srcIp:srcPort|ip.src:srcPort|ip.dst:port.dst|a2:p2|dstIp:dstPort|ip.dst:dstPort|source.ip:source.port|ip.src:source.port|destination.ip:destination.port|ip.dst:destination.port)/)) {
      eachCb = (item) => {
        const sep = (item.key.indexOf(':') === -1) ? ':' : '.';
        for (const item2 of item.field2.buckets) {
          item2.key = item.key + sep + item2.key;
          writeCb(item2);
        }
      };
    }

    BuildQuery.build(req, (err, query, indices) => {
      if (err) {
        // the expression typeahead shows the error itself and translates its key,
        // an export opened in a tab shows the text as it is
        if (req.query.autocomplete !== undefined) {
          return res.serverError(403, err.toString(), err.i18n, err.i18nParams);
        }
        res.status(403);

        return res.type('text/plain').send(ViewerUtils.translateError(req, err) ?? err.toString());
      }

      const fieldDef = Config.getFieldsMap()[req.query.field];
      if (req.query.autocomplete !== undefined && fieldDef && fieldDef.type === 'integer') {
        query.query.bool.filter.push({
          script: {
            script: {
              source: DbESImpl.SEARCH_SCRIPTS.fieldStartsWith,
              params: { field: req.query.field, prefix: req.query.autocomplete }
            }
          }
        });
      }

      delete query.sort;
      delete query.aggregations;

      if (req.query.field.match(/(ip.src:port.src|a1:p1|srcIp:srcPort|ip.src:srcPort|source.ip:source.port|ip.src:source.port)/)) {
        query.aggregations = { field: { terms: { field: 'source.ip', size: aggSize }, aggregations: { field2: { terms: { field: 'source.port', size: 100 } } } } };
      } else if (req.query.field.match(/(ip.dst:port.dst|a2:p2|dstIp:dstPort|ip.dst:dstPort|destination.ip:destination.port|ip.dst:destination.port)/)) {
        query.aggregations = { field: { terms: { field: 'destination.ip', size: aggSize }, aggregations: { field2: { terms: { field: 'destination.port', size: 100 } } } } };
      } else if (req.query.field === 'fileand') {
        query.aggregations = { field: { terms: { field: 'node', size: aggSize }, aggregations: { field2: { terms: { field: 'fileId', size: 100 } } } } };
      } else {
        query.aggregations = { field: { terms: { field: req.query.field, size: aggSize } } };
      }

      query.size = 0;
      if (Config.debug) {
        console.log('/api/unique aggregations', indices, JSON.stringify(query));
      }

      async function findFileNames (result) {
        const intermediateResults = [];
        const aggs = result.aggregations.field.buckets;
        for (const item of aggs) {
          for (const sitem of item.field2.buckets) {
            intermediateResults.push({ key: item.key + ':' + sitem.key, doc_count: sitem.doc_count });
          }
        }

        await Promise.all(intermediateResults.map(async (fsitem) => {
          const split = fsitem.key.split(':');
          const node = split[0];
          const fileId = split[1];
          try {
            const file = await Db.fileIdToFile(node, fileId);
            if (file && file.name) {
              eachCb({ key: file.name, doc_count: fsitem.doc_count });
            }
          } catch (err) {
            // Ignore error
          }
        }));
        return res.end();
      }

      const options = ViewerUtils.addCluster(req.query.cluster);
      Db.searchSessions(indices, query, options, (err, result) => {
        let msg;
        if (err) {
          const esError = err.meta?.body?.error;
          msg = String(esError?.root_cause?.[0]?.reason ?? esError?.reason ?? err.message ?? err);
        } else if (result?._shards?.failed > 0) {
          const reason = result._shards.failures?.[0]?.reason;
          const failure = `${result._shards.failed} of ${result._shards.total} shards failed: ${reason?.reason ?? reason?.type ?? 'unknown reason'}`;
          // No values from the shards that answered can't be told apart from a
          // field with no values, so it is an error. Values are a partial answer,
          // often just an empty index mapped differently, so they are kept.
          if (!result.aggregations?.field?.buckets?.length) {
            msg = failure;
          } else {
            console.log(`WARNING - ${req.method} /api/unique partial result,`, failure);
          }
        }
        if (msg !== undefined) {
          console.log(`ERROR - ${req.method} /api/unique`, msg);
          if (req.query.autocomplete !== undefined) {
            return res.serverError(400, msg, 'api.viewer.dbError', { error: msg });
          }
          res.status(400);
          return res.type('text/plain').end(Locales.translate(req, 'api.viewer.dbError', { error: msg }));
        }
        if (Config.debug) {
          console.log('/api/unique result', util.inspect(result, false, 50));
        }
        if (!result.aggregations || !result.aggregations.field) {
          return doneCb ? doneCb() : res.end();
        }

        if (req.query.field === 'fileand') {
          return findFileNames(result);
        }

        const ilen = result.aggregations.field.buckets.length;
        for (let i = 0; i < ilen; i++) {
          eachCb(result.aggregations.field.buckets[i]);
        }

        return doneCb ? doneCb() : res.end();
      });
    });
  }

  // --------------------------------------------------------------------------
  /**
   * POST/GET - /api/multiunique
   *
   * Builds an elasticsearch session query. Gets an intersection of unique field values (with or without counts) and sends them to the client.
   * @name /multiunique
   * @param {SessionsQuery} See_List - This API supports a common set of parameters documented in the SessionsQuery section
   * @param {number} counts=0 - Whether to return counts with the list of unique field values. Defaults to 0. 0 = no counts, 1 - counts.
   * @param {string} exp - Comma separated list of expression fields to return unique data for.
   * @returns {string} The list of an intersection of unique fields (with counts if requested)
   */
  static getMultiunique (req, res) {
    ArkimeUtil.noCache(req, res, 'text/plain; charset=utf-8');

    if (!ArkimeUtil.isString(req.query.exp)) {
      return res.send('Missing exp parameter');
    }

    const fields = [];
    const parts = req.query.exp.split(',');
    for (let i = 0; i < parts.length; i++) {
      const field = Config.getFieldsMap()[parts[i]];
      if (!field) {
        return res.type('text/plain').send(`Unknown expression ${parts[i]}\n`);
      }
      fields.push(field);
    }

    const separator = req.query.separator || ', ';
    if (!ArkimeUtil.isString(separator) || separator.length > 10) {
      return res.type('text/plain').send('Invalid separator parameter\n');
    }
    const doCounts = parseInt(req.query.counts, 10) || 0;

    let results = [];
    function printUnique (buckets, line) {
      for (let i = 0; i < buckets.length; i++) {
        if (buckets[i].field) {
          printUnique(buckets[i].field.buckets, line + buckets[i].key + separator);
        } else {
          results.push({ line: line + buckets[i].key, count: buckets[i].doc_count });
        }
      }
    }

    BuildQuery.build(req, (err, query, indices) => {
      if (err) {
        console.log(`ERROR - ${req.method} /api/multiunique`, util.inspect(err, false, 50));
        res.status(400);
        return res.type('text/plain').end(ViewerUtils.translateError(req, err) ?? String(err.message ?? err));
      }

      delete query.sort;
      delete query.aggregations;
      query.size = 0;

      if (!query.query.bool.filter) {
        query.query.bool.filter = [];
      }

      let lastQ = query;
      for (let i = 0; i < fields.length; i++) {
        query.query.bool.filter.push({ exists: { field: fields[i].dbField } });
        lastQ.aggregations = { field: { terms: { field: fields[i].dbField, size: +Config.get('maxAggSize', 10000) } } };
        lastQ = lastQ.aggregations.field;
      }

      if (Config.debug > 2) {
        console.log('/api/multiunique aggregations', indices, JSON.stringify(query, false, 2));
      }

      const options = ViewerUtils.addCluster(req.query.cluster);
      Db.searchSessions(indices, query, options, (err, result) => {
        if (err) {
          console.log(`ERROR - ${req.method} /api/multiunique`, util.inspect(err, false, 50));
          res.status(400);
          return res.type('text/plain').end(String(err.message ?? err));
        }

        if (Config.debug > 2) {
          console.log('/api/multiunique result', JSON.stringify(result, false, 2));
        }
        printUnique(result.aggregations.field.buckets, '');

        if (req.query.sort !== 'field') {
          results = results.sort((a, b) => b.count - a.count);
        }

        if (doCounts) {
          for (let i = 0; i < results.length; i++) {
            res.write(results[i].line + separator + results[i].count + '\n');
          }
        } else {
          for (let i = 0; i < results.length; i++) {
            res.write(results[i].line + '\n');
          }
        }
        return res.end();
      });
    });
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/session/:id
   *
   * Gets all the fields for a session as JSON.
   * @name /session/:id
   * @param {string} id - The ID of the session to retrieve
   * @returns {object} The session fields as a JSON object
   */
  static getSessionById (req, res) {
    const options = ViewerUtils.addCluster(req.query.cluster);
    options._source = [...Db.SESSION_OBJECT_FIELDS];
    options.fields = ['*'];
    options.arkime_unflatten = parseInt(req.query.flatten) !== 1;
    Db.getSession(req.params.id, options, (err, session) => {
      if (err || !session.found) {
        return res.serverError(500, 'Session not found', 'api.sessions.sessionNotFound');
      }

      session = session.fields;
      session.id = req.params.id;
      return res.json(session);
    });
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/session/:nodeName/:id/detail
   *
   * Gets SPI data for a session.
   * @name /session/:nodeName/:id/detail
   * @returns {object} { html, info } - the detail html plus the session
   * fields the client row may not carry (rootId, communityId, packets, etc.)
   */
  // A session's detections for its detail card, most severe first, with the record each
  // rule raised when it can be read. A session from before the detection array has lists.
  static async #detailDetections (session, noRecords, cluster) {
    const det = session.detection;
    const list = Array.isArray(det)
      ? det.filter(o => o && typeof o === 'object' && !Array.isArray(o))
      : [det.rule ?? []].flat().map(rule => ({ rule, severity: [det.severity].flat()[0] }));
    const records = noRecords ? undefined : await DetectionAPIs.forSession(det.id, cluster);
    const byId = new Map((records ?? []).map(r => [r.id, r]));
    const byRule = new Map((records ?? []).map(r => [r.ruleId, r]));
    return list.map(o => ({ rule: String(o.rule ?? ''), severity: Number(o.severity) || undefined, record: o.id ? byId.get(o.id) : byRule.get(o.rule) }))
      .filter(d => d.rule)
      .sort((a, b) => (a.severity ?? 5) - (b.severity ?? 5) ||
        (a.record?.ruleName ?? a.rule).localeCompare(b.record?.ruleName ?? b.rule));
  }

  // --------------------------------------------------------------------------
  static getDetail (req, res) {
    const options = ViewerUtils.addCluster(req.query.cluster);
    options._source = [...Db.SESSION_OBJECT_FIELDS];
    options.fields = ['*'];
    Db.getSession(req.params.id, options, async (err, session) => {
      if (err || !session.found) {
        console.log("Couldn't look up detail data, error for session %s Error: ", ArkimeUtil.safeStr(req.params.id), err);
        return res.serverError(500, "Couldn't look up detail data for session " + ArkimeUtil.safeStr(req.params.id), 'api.sessions.detailLookupFailed', { id: ArkimeUtil.safeStr(req.params.id) });
      }

      session = session.fields;

      session.id = req.params.id;

      SessionAPIs.#sortFields(session);

      const hidePackets = (session.packetPos === undefined || session.packetPos.length === 0) ? 'true' : 'false';
      const locals = {
        filename: 'sessionDetail',
        cache: internals.isProduction,
        compileDebug: !internals.isProduction,
        user: req.user,
        session,
        sep: session.source.ip?.includes(':') ? '.' : ':',
        Db,
        query: req.query,
        basedir: '/',
        hidePackets,
        customViews: internals.customViews,
        disableDetectionsUI: internals.disableDetectionsUI || req.user.getPermission('hideDetections') === true,
        detections: undefined,
        reqFields: Config.headers('headers-http-request'),
        resFields: Config.headers('headers-http-response'),
        emailFields: Config.headers('headers-email')
      };

      if (session.detection) {
        locals.detections = await SessionAPIs.#detailDetections(session, locals.disableDetectionsUI, req.query.cluster);
      }

      // Plugin (WISE) views render by themselves, so one that throws only loses its own card.
      // They get their own copy of session since arrayList changes it.
      const pluginLocals = internals.pluginViews.length ? { ...locals, session: structuredClone(session) } : undefined;
      locals.pluginViewsHtml = internals.pluginViews.map((render) => {
        try {
          return render(pluginLocals);
        } catch (err) {
          if (Config.debug) {
            console.log('WARNING - plugin view failed to render for session %s', ArkimeUtil.sanitizeStr(req.params.id), err.message);
          }
          return '';
        }
      });

      pug.render(internals.sessionDetailNew, locals, (err, data) => {
        if (err) {
          console.trace(`ERROR - ${req.method} /api/session/%s/%s/detail`, ArkimeUtil.sanitizeStr(req.params.nodeName), ArkimeUtil.sanitizeStr(req.params.id), util.inspect(err, false, 50));
          return req.next(err);
        }
        if (Config.debug > 1) {
          console.log('/api/session/%s/%s/detail rendering', ArkimeUtil.sanitizeStr(req.params.nodeName), ArkimeUtil.sanitizeStr(req.params.id), data.replace(/>/g, '>\n'));
        }
        const html = sanitizeHtml(data, {
          parser: { decodeEntities: false }, // keep &#123; from pugEscapeVue so it survives to the client
          allowedTags: [
            // Standard HTML
            'h3', 'h4', 'h5', 'h6', 'a', 'b', 'i', 'strong', 'em', 'div',
            'pre', 'span', 'br', 'img', 'ul', 'li', 'dl', 'dt', 'dd',
            'template', 'button',
            // Vuetify components used in the pug session-detail
            'v-menu', 'v-list', 'v-list-item', 'v-divider', 'v-btn',
            'v-alert', 'v-icon', 'v-chip',
            // Arkime / app components
            'arkime-toast', 'arkime-session-field', 'arkime-tag-sessions',
            'arkime-export-pcap', 'arkime-remove-data',
            'arkime-send-sessions', 'field-actions'
          ],
          allowedClasses: {
            '*': [
              // App-specific
              'ts-value', 'text-theme-quaternary', 'file',
              'sessionsrc', 'sessiondst', 'session-detail-ts',
              'session-detail', 'session-detail-cards', 'session-detail-card',
              'session-options', 'session-options-btn',
              'src-col-tip', 'dst-col-tip', 'dstcol', 'srccol',
              'clickable-label', 'clickable-label-menu', 'detail-field',
              'tag-list', 'session-card-title', 'no-wrap', 'str', 'bytes',
              'session-detection', 'session-detection-head', 'session-detection-name',
              'session-detection-sev', 'session-detection-body',
              'session-detection-message', 'session-detection-rule',
              // Vuetify spacing/utility classes used inside the pug
              'cursor-pointer',
              'mb-2', 'mt-1', 'mt-2', 'me-1', 'me-5', 'ms-1', 'ms-auto',
              'float-end', 'small',
              // Shared toolbar styling -- matches the .arkime-pcap-toolbar
              // bar used by the Packets + tshark toolbars in SessionDetail.vue
              'arkime-pcap-toolbar',
              // Inline-HTML add-tag button (rendered by pug arrayList helper)
              'arkime-tag-add-btn',
              // Material Design Icons (sessionPackets.pug renders via v-html
              // so it can't use <v-icon>; must use raw <i class="mdi ..."> form)
              'mdi', 'mdi-information', 'mdi-24px', 'mdi-plus-circle'
            ]
          },
          allowedAttributes: {
            img: ['src'],
            '*': [
              // Standard HTML / Vue
              'class', 'style', 'title', 'value', 'target', 'href',
              'download', 'type', 'disabled',
              // Vue directives / bindings (incl. slot props for v-menu's
              // #activator slot which uses v-bind="activatorProps")
              'v-if', 'v-for', 'v-bind', 'v-on', 'v-text',
              'v-has-permission', 'key', ':key',
              ':href', ':download', '@click', '@done',
              '#activator', '#default', '#button-content',
              // Component custom props / slots used across the template
              'sessionid', 'hidepackets', 'pull-left',
              'expr', ':expr', ':separator', ':field',
              ':sessions', ':cluster', ':single',
              ':message', ':type', ':done', ':add',
              'text', ':text', 'suffix', 'columns',
              // Vuetify component props (v-btn, v-menu, v-list, v-alert, v-icon)
              'variant', 'size', 'density', 'activator', 'location',
              'icon', 'prepend-icon', 'append-icon', 'color'
            ]
          }
        });
        // getDetail returns scalar fields, but be tolerant of array-shaped ones
        const netPackets = session.network?.packets;
        const info = {
          id: session.id,
          node: session.node,
          cluster: session.cluster,
          rootId: session.rootId,
          communityId: session.network?.community_id,
          firstPacket: session.firstPacket,
          lastPacket: session.lastPacket,
          packets: Array.isArray(netPackets) ? netPackets[0] : netPackets,
          hasPackets: !!(session.packetPos && session.packetPos.length > 0)
        };
        res.send({ html, info });
      });
    });
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/session/:nodeName/:id/packets
   *
   * Gets packets for a session.
   * @name /session/:nodeName/:id/packets
   * @returns {html} The html to display as session packets
   */
  static async getPackets (req, res) {
    if (await ViewerUtils.isLocalView(req.params.nodeName)) {
      ArkimeUtil.noCache(req, res);
      req.packetsOnly = true;
      SessionAPIs.#localSessionDetail(req, res);
    } else {
      return ViewerUtils.proxyRequest(req, res);
    }
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/session/:nodeName/:id/tshark
   *
   * Runs tshark against the session's pcap and streams a converted PDML
   * dissection as NDJSON (one JSON object per packet per line). Always
   * dispatched on the *central* viewer that received the request; the pcap is
   * fetched from the owning node when needed.
   *
   * Each emitted line looks like:
   *   {"layers":[
   *     {"name":"frame","label":"Frame 1: ...","fields":[
   *       {"name":"frame.len","label":"Frame Length: 197","show":"197","pos":0,"size":0},
   *       ...]
   *     },
   *     {"name":"eth","label":"Ethernet II, ...","fields":[
   *       {"name":"eth.dst","label":"Destination: ...","show":"...","value":"<hex>","pos":0,"size":6,
   *        "fields":[...]}
   *     ]},
   *     ...
   *   ],
   *    "protocol":"<Wireshark's Protocol column>",
   *    "info":"<Wireshark's Info column>",
   *    "bytes":"<hex of the raw frame>"}
   *
   * @name /session/:nodeName/:id/tshark
   * @param {string} hidden=false - "true" to include fields tshark marks hide="yes"
   * @param {string} payload=false - "true" to include the raw "data" proto layer
   *   for unparsed payload bytes (otherwise passes `--disable-protocol data`
   *   to tshark)
   * @param {string} bytes=true - "false" to omit the "bytes" hex of each frame
   *   ("bytes" carries at most the first 16KB of a frame; frame.cap_len has the
   *   real captured length)
   * @param {number} length - number of packets to dissect, capped at the
   *   `tsharkMaxPackets` config value (which is also the default)
   * @returns {ndjson} One JSON-encoded packet per line
   */
  static async getTshark (req, res) {
    ArkimeUtil.noCache(req, res, 'application/x-ndjson');

    if (!internals.tsharkPath) {
      res.status(503);
      return res.end(JSON.stringify({ success: false, text: 'tshark not configured on this viewer', i18n: 'api.sessions.tsharkNotConfigured' }));
    }

    // Express decodes %2F/%23/%3F in params; on the remote path they would turn
    // the s2s pcap fetch into a request for some other s2s-only route
    if (/[/\\?#]/.test(req.params.nodeName) || /[/\\?#]/.test(req.params.id)) {
      res.status(400);
      return res.end(JSON.stringify({ success: false, text: 'Bad session id', i18n: 'api.sessions.badSessionId' }));
    }

    // Each request forks a dissector; without a ceiling a single user can fork
    // the viewer host to death. Reject rather than queue so the client finds
    // out now instead of holding a connection open behind the timeout.
    if (internals.tsharkRunning >= internals.tsharkMaxConcurrent) {
      res.status(503);
      res.set('Retry-After', '2');
      return res.end(JSON.stringify({ success: false, text: `too many tshark requests in flight, max ${internals.tsharkMaxConcurrent}`, i18n: 'api.sessions.tsharkBusy', i18nParams: { max: internals.tsharkMaxConcurrent } }));
    }
    internals.tsharkRunning++;
    let slotHeld = true;

    const includeHidden = req.query.hidden === 'true';
    const includePayload = req.query.payload === 'true';
    const includeBytes = req.query.bytes !== 'false';

    // tshark refuses non-regular stdin (S_ISSOCK / S_ISFIFO can both trip it
    // depending on version/build); Node's stdio 'pipe' is a socketpair on
    // macOS and on some Linux configurations. Always go through a mkfifo'd
    // named pipe so tshark sees a real openable path.
    const useStdin = false;

    let finished = false;
    let child;
    let writeStream;
    let fifoPath;
    const remote = new AbortController(); // the request to the node that has the packets

    const cleanup = () => {
      remote.abort();
      if (writeStream && !writeStream.destroyed) { try { writeStream.destroy(); } catch (e) { /* ignore */ } }
      if (fifoPath) { fs.unlink(fifoPath, () => {}); fifoPath = undefined; }
    };
    const finish = (errStatus, errText) => {
      if (finished) { return; }
      finished = true;
      clearTimeout(timer);
      if (child) { try { child.kill('SIGKILL'); } catch (e) { /* already exited */ } }
      cleanup();
      if (slotHeld) { slotHeld = false; internals.tsharkRunning--; }
      if (errStatus && !res.headersSent) {
        res.status(errStatus);
        res.end(JSON.stringify({ success: false, text: errText }));
      } else if (!res.writableEnded) {
        try { res.end(); } catch (e) { /* ignore */ }
      }
    };
    const timer = setTimeout(() => {
      finish(504, `tshark timed out after ${internals.tsharkTimeoutMs}ms`);
    }, internals.tsharkTimeoutMs);
    res.on('close', () => finish());

    let pktLen = parseInt(req.query.length);
    if (!Number.isFinite(pktLen) || pktLen <= 0) { pktLen = internals.tsharkMaxPackets; }
    if (pktLen > internals.tsharkMaxPackets) { pktLen = internals.tsharkMaxPackets; }

    const tsharkArgs = ['-T', 'pdml', '-n', '-c', String(pktLen), '-Y', TSHARK_COLUMN_FILTER];
    if (!includePayload) {
      tsharkArgs.push('--disable-protocol', 'data');
    }
    if (useStdin) {
      tsharkArgs.unshift('-r', '-');
      try {
        const cmd = internals.tsharkCommand(tsharkArgs);
        child = spawn(cmd.cmd, cmd.args, { stdio: ['pipe', 'pipe', 'pipe'], env: internals.tsharkEnv });
      } catch (e) {
        return finish(500, 'failed to spawn tshark: ' + ArkimeUtil.safeStr(e.message));
      }
      writeStream = child.stdin;
    } else {
      fifoPath = path.join(internals.tsharkDir, `${process.pid}-${Date.now()}-${Math.random().toString(36).slice(2, 10)}.fifo`);
      const mk = spawnSync('mkfifo', ['-m', '600', fifoPath]);
      if (mk.status !== 0) {
        fifoPath = undefined;
        return finish(500, 'mkfifo failed: ' + ArkimeUtil.safeStr((mk.stderr || '').toString().trim() || ('exit ' + mk.status)));
      }
      tsharkArgs.unshift('-r', fifoPath);
      try {
        const cmd = internals.tsharkCommand(tsharkArgs);
        child = spawn(cmd.cmd, cmd.args, { stdio: ['ignore', 'pipe', 'pipe'], env: internals.tsharkEnv });
      } catch (e) {
        return finish(500, 'failed to spawn tshark: ' + ArkimeUtil.safeStr(e.message));
      }
    }

    let stderrBuf = '';
    child.stderr.on('data', (b) => {
      if (stderrBuf.length < 8192) { stderrBuf += b.toString().slice(0, 8192 - stderrBuf.length); }
    });

    // --- raw frame tap -------------------------------------------------------
    // PDML carries per-field hex but never the whole frame, so the hex pane in
    // the UI would have nothing to show. Sniff the same classic-pcap byte
    // stream we hand tshark, split it into records, and stash each frame's hex
    // keyed by its 1-based number. tshark reads the fifo we just wrote, so a
    // frame is always tapped before its </packet> comes back out.
    // Matches the hex pane's own render cap -- sending more would be bytes the
    // UI can never show. SharkBytes.vue reports how much was left off, using
    // frame.cap_len rather than this truncated length.
    const TAP_MAX_PACKET = 16384;   // per frame
    const TAP_MAX_PENDING = 1 << 24; // total hex chars held waiting for tshark
    const rawFrames = new Map();
    let rawPending = 0;
    let rawCount = 0;
    let tapBuf = Buffer.alloc(0);
    let tapHeader = true;
    let tapLE = true;
    let tapOff = !includeBytes;

    const tapFeed = (chunk) => {
      if (tapOff) { return; }
      tapBuf = tapBuf.length ? Buffer.concat([tapBuf, chunk]) : Buffer.from(chunk);
      for (;;) {
        if (tapHeader) {
          if (tapBuf.length < 24) { return; }
          const magic = tapBuf.readUInt32LE(0);
          if (magic === 0xa1b2c3d4 || magic === 0xa1b23c4d) {
            tapLE = true;
          } else if (magic === 0xd4c3b2a1 || magic === 0x4d3cb2a1) {
            tapLE = false;
          } else { // not classic pcap -- give up, the UI just shows no hex
            tapOff = true;
            tapBuf = Buffer.alloc(0);
            return;
          }
          tapBuf = Buffer.from(tapBuf.subarray(24));
          tapHeader = false;
        }
        if (tapBuf.length < 16) { return; }
        const inclLen = tapLE ? tapBuf.readUInt32LE(8) : tapBuf.readUInt32BE(8);
        if (inclLen > 0x400000) { // not a pcap record after all
          tapOff = true;
          tapBuf = Buffer.alloc(0);
          return;
        }
        if (tapBuf.length < 16 + inclLen) { return; }
        rawCount++;
        if (rawCount >= pktLen) { tapOff = true; } // tshark stops at -c pktLen; the pump does not
        if (rawPending < TAP_MAX_PENDING) {
          const hex = tapBuf.subarray(16, 16 + Math.min(inclLen, TAP_MAX_PACKET)).toString('hex');
          rawPending += hex.length;
          rawFrames.set(rawCount, hex);
        }
        tapBuf = Buffer.from(tapBuf.subarray(16 + inclLen));
      }
    };

    const takeRawFrame = (num) => {
      const hex = rawFrames.get(num);
      if (hex === undefined) { return undefined; }
      rawFrames.delete(num);
      rawPending -= hex.length;
      return hex;
    };

    // --- PDML -> NDJSON streaming converter ---------------------------------
    // SAX-stream tshark's PDML output. Build one packet at a time as a stack
    // of proto/field nodes; on </packet> serialize a compact JSON line. We
    // never buffer more than one packet at a time.
    const parser = sax.createStream(true, { trim: false, normalize: false, lowercase: true });
    let pdmlCount = 0;          // 1-based packet number, matches the raw frame tap
    const tree = pdmlTreeBuilder(includeHidden, (packet) => {
      pdmlCount++;
      const raw = takeRawFrame(pdmlCount);
      if (raw !== undefined) { packet.bytes = raw; }
      if (!res.writableEnded) {
        res.write(JSON.stringify(packet));
        res.write('\n');
      }
    });
    parser.on('opentag', tree.opentag);
    parser.on('closetag', tree.closetag);
    parser.on('error', (err) => {
      // Don't kill the response on bad XML — log and keep going if possible.
      console.log('tshark pdml parse error:', err.message);
      try { parser._parser.error = null; parser._parser.resume(); } catch (e) { /* ignore */ }
    });

    child.stdout.pipe(parser);
    child.on('error', (err) => finish(500, 'tshark process error: ' + ArkimeUtil.safeStr(err.message)));
    child.on('close', (code) => {
      if (code !== 0 && !res.headersSent) {
        finish(500, 'tshark exited ' + code + ': ' + ArkimeUtil.safeStr(stderrBuf.trim()));
      } else {
        finish();
      }
    });

    const wireWriteStream = () => {
      writeStream.on('error', (err) => {
        if (err.code !== 'EPIPE') { finish(500, 'pcap stream error: ' + ArkimeUtil.safeStr(err.message)); }
      });
    };

    const startPcapPump = async () => {
      if (await ViewerUtils.isLocalView(req.params.nodeName)) {
        const sink = {
          write: (chunk, cb) => {
            tapFeed(chunk);
            if (!writeStream || !writeStream.writable) { if (cb) { setImmediate(cb); } return false; }
            return writeStream.write(chunk, cb);
          },
          status: () => sink
        };
        const writerOptions = { writeHeader: true };
        SessionAPIs.#writePcap(sink, req.params.id, writerOptions, (err) => {
          if (err && !finished) {
            return finish(500, 'failed to read local pcap: ' + ArkimeUtil.safeStr(err.message || err));
          }
          writerOptions.out?.commit();
          if (writeStream && writeStream.writable) { writeStream.end(); }
        });
      } else {
        // makeStreamRequest already encodeURI()s the path; encodeURIComponent on the id would double-encode '@' (%40 -> %2540) and 500 the owning node
        const remotePath = `/api/session/${req.params.nodeName}/${req.params.id}/pcap`;
        ViewerUtils.makeStreamRequest(req.params.nodeName, remotePath, req.user, (pres) => {
          if (pres.statusCode !== 200) {
            finish(502, 'remote node returned status ' + pres.statusCode);
            pres.resume();
            return;
          }
          pres.on('error', (err) => finish(502, 'error streaming remote pcap: ' + ArkimeUtil.safeStr(err.message)));
          pres.pipe(writeStream);
          pres.on('data', tapFeed);
        }, (err) => {
          finish(502, 'error contacting remote node: ' + ArkimeUtil.safeStr(err.message || err));
        }, req.query.cluster, remote.signal);
      }
    };

    if (useStdin) {
      wireWriteStream();
      startPcapPump();
    } else {
      // Opening the write end of a fifo BLOCKS until a reader shows up, and
      // fs.open runs on the libuv threadpool (4 threads by default). If tshark
      // never gets as far as opening the fifo -- it died, or the client hung up
      // and we SIGKILLed it -- that thread stays pinned forever, and unlinking
      // the fifo does not release it; a handful of aborted requests would wedge
      // every file read in the process. Open non-blocking instead and retry:
      // ENXIO just means tshark has not opened its end yet. net.Socket rather
      // than fs.createWriteStream because the fd stays non-blocking and only
      // libuv's pipe handling deals with EAGAIN correctly.
      const openDeadline = Date.now() + internals.tsharkTimeoutMs;
      const openFifo = () => {
        if (finished) { return; }
        fs.open(fifoPath, fs.constants.O_WRONLY | fs.constants.O_NONBLOCK, (openErr, fd) => { // eslint-disable-line no-bitwise
          if (finished) { if (!openErr) { try { fs.closeSync(fd); } catch (e) { /* ignore */ } } return; }
          if (openErr) {
            if (openErr.code === 'ENXIO' && Date.now() < openDeadline) { return setTimeout(openFifo, 10); }
            return finish(500, 'failed to open fifo: ' + ArkimeUtil.safeStr(openErr.message));
          }
          writeStream = new net.Socket({ fd, readable: false, writable: true });
          wireWriteStream();
          startPcapPump();
        });
      };
      openFifo();
    }
  }

  // --------------------------------------------------------------------------
  /**
   * POST - /api/sessions/addtags
   *
   * Add tag(s) to individual session(s) by id or by query.
   * @name /sessions/addtags
   * @param {string} tags - Comma separated list of tags to add to session(s)
   * @param {string} ids - Comma separated list of sessions to add tag(s) to
   * @param {SessionsQuery} See_List - This API supports a common set of parameters documented in the SessionsQuery section
   * @param {string} segments=no - Whether to add tags to linked session segments. Default is no. Options include:
     no - Don't add tags to linked segments
     all - Add tags to all linked segments
     time - Add tags to segments occurring in the same time period
   * @returns {boolean} success - Whether the add tags operation was successful
   * @returns {string} text - The success/error message to (optionally) display to the user
   */
  static addTags (req, res) {
    let tags = [];
    if (ArkimeUtil.isString(req.body.tags)) {
      tags = req.body.tags.replace(/[^-a-zA-Z0-9_:,]/g, '').split(',');
    }

    if (tags.length === 0) {
      return res.serverError(200, 'No tags specified', 'api.sessions.noTagsSpecified');
    }
    // arkstore refuses an update of more, and a session's own update failing is only logged
    if (tags.length > 1000) {
      return res.serverError(400, 'At most 1,000 tags can be added or removed at once', 'api.sessions.tooManyTags');
    }

    if (req.body.ids) {
      const ids = ViewerUtils.queryValueToArray(req.body.ids);

      SessionAPIs.sessionsListFromIds(req, ids, ['tags', 'node'], (err, list) => {
        if (!list.length) {
          return res.serverError(200, 'No sessions to add tags to', 'api.sessions.noSessionsToAddTags');
        }
        SessionAPIs.addTagsList(tags, list, async () => {
          await Db.flush('sessions*');
          await Db.refresh('sessions*');
          return res.json({
            success: true,
            text: 'Tags added successfully',
            i18n: 'api.sessions.tagsAdded'
          });
        });
      });
    } else {
      // runs to the end like on ES, a client that goes away doesn't leave it part done
      Db.outsideRequest(() => SessionAPIs.#sessionsListFromQueryChunky(req, res, ['tags', 'node'], null,
        async (err, list) => {
          await SessionAPIs.addTagsList(tags, list);
        }, async (err, total) => {
          if (err) {
            console.log('ERROR - Could not build query for addTags', err);
            // JSON, never HTML, as the error can echo the request; a bad search
            // expression has its own key, so the page says what is wrong with it
            const text = `Could not build query. Err: ${err}`;
            return err.i18n
              ? res.serverError(400, text, err.i18n, err.i18nParams)
              : res.serverError(400, text, 'api.sessions.cantBuildQuery', { error: String(err) });
          }
          if (!total) {
            return res.serverError(200, 'No sessions to add tags to', 'api.sessions.noSessionsToAddTags');
          }
          await Db.flush('sessions*');
          await Db.refresh('sessions*');
          return res.json({
            success: true,
            text: 'Tags added successfully',
            i18n: 'api.sessions.tagsAdded'
          });
        }));
    }
  }

  // --------------------------------------------------------------------------
  /**
   * POST - /api/sessions/removetags
   *
   * Removes tag(s) from individual session(s) by id or by query.
   * @name /sessions/removetags
   * @param {string} tags - Comma separated list of tags to remove from session(s)
   * @param {string} ids - Comma separated list of sessions to remove tag(s) from
   * @param {SessionsQuery} See_List - This API supports a common set of parameters documented in the SessionsQuery section
   * @param {string} segments=no - Whether to remove tags from linked session segments. Default is no. Options include:
     no - Don't remove tags from linked segments
     all - Remove tags from all linked segments
     time - Remove tags from segments occurring in the same time period
   * @returns {boolean} success - Whether the remove tags operation was successful
   * @returns {string} text - The success/error message to (optionally) display to the user
   */
  static removeTags (req, res) {
    let tags = [];
    if (ArkimeUtil.isString(req.body.tags)) {
      tags = req.body.tags.replace(/[^-a-zA-Z0-9_:,]/g, '').split(',');
    }

    if (tags.length === 0) {
      return res.serverError(200, 'No tags specified', 'api.sessions.noTagsSpecified');
    }
    // arkstore refuses an update of more, and a session's own update failing is only logged
    if (tags.length > 1000) {
      return res.serverError(400, 'At most 1,000 tags can be added or removed at once', 'api.sessions.tooManyTags');
    }

    if (req.body.ids) {
      const ids = ViewerUtils.queryValueToArray(req.body.ids);

      SessionAPIs.sessionsListFromIds(req, ids, ['tags', 'node'], (err, list) => {
        if (!list.length) {
          return res.serverError(200, 'No sessions to remove tags from', 'api.sessions.noSessionsToRemoveTags');
        }
        SessionAPIs.#removeTagsList(tags, list, async () => {
          await Db.refresh('sessions*');
          return res.json({
            success: true,
            text: 'Tags removed successfully',
            i18n: 'api.sessions.tagsRemoved'
          });
        });
      });
    } else {
      // runs to the end like on ES, a client that goes away doesn't leave it part done
      Db.outsideRequest(() => SessionAPIs.#sessionsListFromQueryChunky(req, res, ['tags', 'node'], null,
        async (err, list) => {
          await SessionAPIs.#removeTagsList(tags, list);
        }, async (err, total) => {
          if (err) {
            console.log('ERROR - Could not build query for removeTags', err);
            // JSON, never HTML, as the error can echo the request; a bad search
            // expression has its own key, so the page says what is wrong with it
            const text = `Could not build query. Err: ${err}`;
            return err.i18n
              ? res.serverError(400, text, err.i18n, err.i18nParams)
              : res.serverError(400, text, 'api.sessions.cantBuildQuery', { error: String(err) });
          }
          if (!total) {
            return res.serverError(200, 'No sessions to remove tags from', 'api.sessions.noSessionsToRemoveTags');
          }
          await Db.refresh('sessions*');
          return res.json({
            success: true,
            text: 'Tags removed successfully',
            i18n: 'api.sessions.tagsRemoved'
          });
        }));
    }
  }

  // --------------------------------------------------------------------------
  /**
   * POST/GET - /api/sessions/summary
   *
   * Backs the Arkime tab modular dashboard. Streams a JSON array whose first
   * element is the top-level stats/map/graph chunk (omitted when noStats is set),
   * followed by one chunk per requested widget, terminated by an empty object.
   * @name /sessions/summary
   * @param {SessionsQuery} See_List - This API supports a common set of parameters documented in the SessionsQuery section
   * @param {object[]} widgets - Per-widget aggregation specs. Each: { id (stable widget id), field (Arkime field exp; may be omitted with total:true), total (when true, aggregate the metrics over the whole result set instead of per field value — a single data item), length (top/bottom N, clamped 1-1000), order ('asc'|'desc'), orderBy ('value' default: the Top/Bottom N by the sort metric or session count; 'key': by the field's own value, so asc is the N smallest values or names), metricType ('sessions' or a numeric field exp aggregated per value), metrics (array of field exps, each aggregated per value — the multi-metric table's columns; falls back to [metricType]), metricAgg ('sum' default, 'avg', 'min', 'max', 'cardinality', or a percentile 'p50' (the median), 'p90', 'p95' or 'p99'; cardinality accepts any field, the others numeric fields only; in a multi viewer a cardinality is the largest cluster's count, a lower bound, and a percentile is refused), sortMetric (which of metrics orders the Top/Bottom N; 'sessions' or unset orders by session count), splitField (optional second field exp; each value's top splitLength sub-values are returned in data[].split for stacked/grouped bars), splitLength (sub-values per value, clamped 1-50, default 5), bucketInterval (numeric fields only: bucket the field's values into ranges of this width instead of one bucket per value; each data[] item is then a range, item '<start>-<end>' with range: [start, end]), pair (a second field exp: the top pairs of the two fields instead of the field's top values, ranked by sessions or a summed sort metric, top first; each data[] item's item is the field's value and pair the second field's, with conversation: { bytesSrc, bytesDst, packetsSrc, packetsDst, firstSeen, lastSeen } over the pair's sessions in the time range), other (when true and the metric is the session count or a sum, also return what falls outside the top N), box (when true, also return the spread of the first numeric metric over each value's sessions, for a box plot; refused by a multi viewer), expression (local filter ANDed with the global search) }. An empty array yields a stats-only response. At most 100 widgets.
   * @param {string} fields - Legacy alternative to widgets: a comma-separated string of field exps (each becomes a default widget), at most 100. One of widgets or fields is required.
   * @param {boolean} noStats - When true, skip the top-level stats/map/graph chunk (incremental single-widget fetches that don't change the dashboard totals).
   * @param {boolean} noValueTotals - When true, data[] items leave out bytes and packets: summing them for every value is most of a count only widget's search, and the dashboard doesn't show them.
   * @param {number} length - Default top/bottom N for widgets that don't set their own. Default: 20
   * @param {string} order - Default sort order ('asc'|'desc') for widgets that don't set their own. Default: desc
   * @returns {array} summary - A streamed JSON array: [ {stats/map/graph}, {widget}, ..., {} ]. Each widget chunk carries { id, field, viewMode, metricType, metricAgg, length, order, orderBy, expression, data[] } or { id, field, error } on per-widget failure; a widget asking for other also carries other: { sessions, value } for the sessions outside its top N; a widget ranked by a percentile ranks the 1000 values with the most sessions (its length when that is more) and carries rankedAmong, that count, when the field has more values than that. Each data[] item carries { item, sessions, bytes, packets (both left out with noValueTotals), value (the sort metric's aggregate, or session count), metricValues (each requested metric's aggregate keyed by exp, + 'sessions'), split (only with splitField: [{ item, sessions, value, metricValues }] for the value's top sub-values), box (only with box: { count (how many values of the metric, one per session that has a single valued one), min, q1, median, q3, max, mean } of the metric over the value's sessions, just { count: 0 } when none has it) }.
   *
   */
  static summary (req, res) {
    // Clamp a requested top/bottom N to a sane range
    const clampLength = (val, fallback) => ViewerUtils.clampInt(val, fallback, 1000);

    // Global limit/order are defaults for widgets that don't set their own
    const defaultTopNum = clampLength(req.query.length, 20);
    // from req.query like length: a POST body is merged into it by fillQueryFromBody
    const defaultOrder = req.query.order === 'asc' ? 'asc' : 'desc';
    // each value's bytes and packets, unless the caller has no use for them:
    // the sums take a count only terms search off the database's fast path
    // (4 to 10 times slower), and the dashboard shows neither
    const valueTotals = !(req.query.noValueTotals === true || req.query.noValueTotals === 'true');

    // Field metadata configuration with default viewMode and metricType for each field
    const fieldMetadata = {
      ip: { viewMode: 'bar', metricType: 'sessions' },
      'ip.srcdst': { viewMode: 'bar', metricType: 'sessions' },
      'ip.dst:port': { viewMode: 'table', metricType: 'sessions' },
      protocols: { viewMode: 'pie', metricType: 'sessions' },
      tags: { viewMode: 'pie', metricType: 'sessions' },
      'ip.src': { viewMode: 'bar', metricType: 'sessions' },
      'ip.dst': { viewMode: 'bar', metricType: 'sessions' },
      'port.dst': { viewMode: 'bar', metricType: 'sessions' },
      'port.src': { viewMode: 'bar', metricType: 'sessions' },
      'host.http': { viewMode: 'table', metricType: 'sessions' },
      'dns.query.host': { viewMode: 'table', metricType: 'sessions' }
    };

    // Get fields map for dynamic field lookup
    const fieldsMap = Config.getFieldsMap();

    // Special fields that don't have a direct database field mapping
    // ip.srcdst is a session's two endpoints; a widget's ip (saved before
    // ip.srcdst) has always counted the same, not every IP field as a search does
    const SRCDST_IP_FIELDS = ['ip.srcdst', 'ip'];
    const specialFields = [...SRCDST_IP_FIELDS, 'ip.dst:port'];

    // Build the list of widgets to aggregate. The modular dashboard sends a
    // `widgets` array of per-widget specs ({id, field, length, order, expression,
    // viewMode, metricType}); the legacy summary page sends a comma-separated
    // `fields` string with a single global length/order. Both are supported.
    let rawWidgets;
    if (Array.isArray(req.body.widgets)) {
      rawWidgets = req.body.widgets; // may be empty -> stats-only response
    } else if (req.body.fields && ArkimeUtil.isString(req.body.fields)) {
      rawWidgets = req.body.fields
        .split(',').map(f => f.trim()).filter(f => f.length > 0)
        .map(f => ({ field: f }));
      // an all-whitespace/comma fields string carries no field names
      if (rawWidgets.length === 0) {
        return res.status(400).send({ error: 'Fields parameter cannot be empty' });
      }
    } else {
      return res.status(400).send({ error: 'Missing or invalid widgets/fields parameter in request body' });
    }

    // Each widget is its own aggregation, up to 1000 values with splits, so
    // bound the request; the largest system dashboard has under 20
    const MAX_WIDGETS = 100;
    if (rawWidgets.length > MAX_WIDGETS) {
      return res.status(400).send({ error: `Too many widgets/fields, the limit is ${MAX_WIDGETS}` });
    }
    // a bucketInterval widget's histogram has no size (ES builds every range
    // in the field's span), so a widget whose span/width is past this fails
    const MAX_HISTOGRAM_BUCKETS = 10000;
    // a box plot's quartiles
    const BOX_PERCENTS = [25, 50, 75];

    // Normalize each requested widget into an aggregation spec
    const widgetSpecs = [];
    for (let i = 0; i < rawWidgets.length; i++) {
      const w = rawWidgets[i] || {};
      // a total widget aggregates the whole result set and needs no field
      const total = w.total === true || w.total === 'true';
      const fieldExp = total ? (ArkimeUtil.isString(w.field) ? w.field : '') : w.field;
      if (!ArkimeUtil.isString(fieldExp, total ? 0 : 1)) { continue; }

      const metadata = fieldMetadata[fieldExp] ?? { viewMode: 'bar', metricType: 'sessions' };
      const spec = {
        id: ArkimeUtil.isString(w.id) ? w.id : `w${i}`,
        field: fieldExp,
        total,
        aggName: `agg${i}`,
        metricAgg: ViewerUtils.metricAgg(w.metricAgg),
        percent: ViewerUtils.metricPercent(w.metricAgg),
        length: clampLength(w.length, defaultTopNum),
        order: w.order === 'asc' ? 'asc' : (w.order === 'desc' ? 'desc' : defaultOrder),
        orderBy: w.orderBy === 'key' ? 'key' : 'value',
        expression: ArkimeUtil.isString(w.expression) && w.expression.length > 0 ? w.expression : undefined,
        dashboardExpression: ArkimeUtil.isString(w.dashboardExpression) && w.dashboardExpression.length > 0 ? w.dashboardExpression : undefined,
        // viewMode/metricType are owned by the client; the response only echoes
        // sensible field-based defaults for the legacy fields-string callers.
        viewMode: metadata.viewMode,
        metricType: (ArkimeUtil.isString(w.metricType) && w.metricType.length > 0) ? w.metricType : metadata.metricType
      };

      if (total) {
        // nothing to resolve: no terms aggregation
      } else if (specialFields.includes(fieldExp)) {
        spec.isSpecial = true;
      } else {
        const field = fieldsMap[fieldExp];
        if (!field) {
          console.log(`Warning: Unknown field expression '${fieldExp}' in summary widgets`);
          spec.unknown = true;
          spec.unknownFields = [fieldExp];
        } else {
          spec.dbField = field.dbField;
        }
      }

      // numeric fields can be bucketed into ranges of a fixed width (a
      // histogram aggregation) instead of one bucket per distinct value
      if (!total && !spec.isSpecial && spec.dbField && fieldsMap[fieldExp]?.type === 'integer') {
        const interval = parseInt(w.bucketInterval);
        if (Number.isFinite(interval) && interval > 0) { spec.bucketInterval = interval; }
      }

      // optional second level under each value (stacked/grouped bars)
      if (!total && ArkimeUtil.isString(w.splitField) && w.splitField.length > 0) {
        const splitField = fieldsMap[w.splitField];
        if (!splitField?.dbField || specialFields.includes(w.splitField)) {
          console.log(`Warning: Unknown split field expression '${w.splitField}' in summary widgets`);
          spec.unknown = true;
          spec.unknownFields = [...(spec.unknownFields ?? []), w.splitField];
        } else {
          spec.splitField = w.splitField;
          spec.splitDbField = splitField.dbField;
          let n = parseInt(w.splitLength);
          if (!Number.isFinite(n) || n <= 0) { n = 5; }
          spec.splitLength = Math.min(n, 50);
        }
      }

      // a conversation table: the top pairs of the field and a second one,
      // each with its bytes and packets each way and its first and last
      // session in the time range (see searchPairLevels)
      if (!total && !spec.isSpecial && spec.dbField && ArkimeUtil.isString(w.pair) && w.pair.length > 0) {
        const pairField = fieldsMap[w.pair];
        if (!pairField?.dbField || specialFields.includes(w.pair)) {
          console.log(`Warning: Unknown pair field expression '${w.pair}' in summary widgets`);
          spec.unknown = true;
          spec.unknownFields = [...(spec.unknownFields ?? []), w.pair];
        } else {
          spec.pairField = w.pair;
          spec.pairDbField = pairField.dbField;
        }
      }

      // numeric field exps summed per bucket. Tables send metrics[]; charts send
      // one metricType. Non-numeric dropped; sortMetric orders Top-N (else count).
      const requestedMetrics = (Array.isArray(w.metrics) && w.metrics.length)
        ? w.metrics
        : (spec.metricType && spec.metricType !== 'sessions' ? [spec.metricType] : []);
      spec.metrics = [];
      for (const exp of requestedMetrics) {
        if (!ArkimeUtil.isString(exp) || exp === 'sessions') { continue; }
        const dbField = ViewerUtils.metricDbField(exp, spec.metricAgg);
        if (dbField && !spec.metrics.some(m => m.exp === exp)) {
          spec.metrics.push({ exp, dbField, aggKey: `m${spec.metrics.length}` });
        }
      }
      const sortExp = ArkimeUtil.isString(w.sortMetric) ? w.sortMetric : spec.metrics[0]?.exp;
      spec.sortAggKey = spec.metrics.find(m => m.exp === sortExp)?.aggKey;
      spec.sortExp = spec.sortAggKey ? sortExp : undefined;
      // an average is fetched as sum + count so multi-viewer can recombine it
      // exactly; the terms order still needs a single-value agg, so an extra
      // avg agg (<key>o) ranks the buckets
      // a percentile ranks by its one value (name[95.0])
      if (!spec.sortAggKey) {
        spec.orderAggKey = undefined;
      } else if (spec.metricAgg === 'avg') {
        spec.orderAggKey = `${spec.sortAggKey}o`;
      } else if (spec.percent) {
        spec.orderAggKey = ViewerUtils.percentileOrderKey(spec.sortAggKey, spec.percent);
      } else {
        spec.orderAggKey = spec.sortAggKey;
      }
      // a percentile ranks the values with the most sessions, here rather than
      // in the database (see ViewerUtils.PERCENTILE_RANK_CANDIDATES); ranges of
      // a number are few enough for the database to order
      spec.rankCandidates = spec.percent && spec.orderAggKey && spec.orderBy !== 'key' && !total && !spec.bucketInterval
        ? Math.max(spec.length, ViewerUtils.PERCENTILE_RANK_CANDIDATES)
        : 0;
      // a box plot: the spread of the first metric (a numeric field) over
      // each value's sessions, its quartiles are percentiles too
      if ((w.box === true || w.box === 'true') && !total && spec.metrics.length) {
        const boxDbField = ViewerUtils.metricDbField(spec.metrics[0].exp, 'sum');
        if (boxDbField) { spec.boxDbField = boxDbField; }
      }
      // several clusters' percentiles can't be combined into one
      if ((spec.percent || spec.boxDbField) && spec.metrics.length && ViewerUtils.mergesClusters(req.query.cluster)) {
        spec.unsupported = 'Percentiles are not supported across clusters';
      }
      // a pair's ranking is exact only top first, by sessions or a sum (a pair
      // can't have more of either than its first value has)
      if (spec.pairDbField && (spec.splitDbField || spec.bucketInterval || spec.percent || spec.boxDbField ||
          spec.order === 'asc' || spec.orderBy === 'key' || (spec.sortAggKey && spec.metricAgg !== 'sum'))) {
        spec.unsupported = 'A conversation table ranks its pairs by sessions or a sum, top first';
      }
      // "Other" only adds up for a count (whatever metricAgg a saved widget
      // carries) or a sum, and a script field has no db field to total it over
      spec.other = (w.other === true || w.other === 'true') && !total && !!spec.dbField && !spec.pairDbField && (!spec.sortAggKey || spec.metricAgg === 'sum');

      widgetSpecs.push(spec);
    }

    // `value` = the sort metric's sum (or session count). `metricValues` holds
    // each requested metric keyed by exp (+ 'sessions') for the table's columns.
    function bucketMetrics (bucket, spec) {
      const metricValues = { sessions: bucket.doc_count };
      for (const m of (spec.metrics || [])) {
        if (spec.metricAgg === 'avg') {
          const count = bucket[`${m.aggKey}c`]?.value ?? 0;
          metricValues[m.exp] = count ? (bucket[m.aggKey]?.value ?? 0) / count : 0;
        } else if (spec.percent) {
          metricValues[m.exp] = ViewerUtils.percentileIn(bucket, m.aggKey, spec.percent);
        } else {
          metricValues[m.exp] = bucket[m.aggKey]?.value ?? 0;
        }
      }
      return metricValues;
    }

    // the aggregation that holds a box plot's quartiles: the ranking
    // percentile's own when it is of the same field, so one digest serves both
    function boxPctKey (spec) {
      return spec.percent && spec.metrics[0]?.dbField === spec.boxDbField ? spec.metrics[0].aggKey : 'bxq';
    }

    // a box plot's aggregations per bucket: the metric's extremes, mean and
    // count, and its quartiles from one digest (with the ranking percentile
    // when it can share it, see metricAggsFor)
    function boxAggsFor (spec) {
      if (!spec.boxDbField) { return {}; }
      const field = spec.boxDbField;
      const aggs = {
        bxmin: { min: { field } },
        bxmax: { max: { field } },
        bxavg: { avg: { field } },
        bxcnt: { value_count: { field } }
      };
      if (boxPctKey(spec) === 'bxq') { aggs.bxq = ViewerUtils.percentileAgg(field, BOX_PERCENTS, !!spec.rankCandidates); }
      return aggs;
    }

    // a bucket's box: { count: 0 } when none of its sessions has the metric
    function bucketBox (bucket, spec) {
      const count = bucket.bxcnt?.value ?? 0;
      if (!count) { return { count: 0 }; }
      const num = (r) => (typeof r?.value === 'number' && Number.isFinite(r.value) ? r.value : 0);
      const min = num(bucket.bxmin);
      const max = num(bucket.bxmax);
      const pcts = bucket[boxPctKey(spec)];
      return {
        count,
        min,
        q1: ViewerUtils.percentileValue(pcts, 25, min, max),
        median: ViewerUtils.percentileValue(pcts, 50, min, max),
        q3: ViewerUtils.percentileValue(pcts, 75, min, max),
        max,
        mean: num(bucket.bxavg)
      };
    }

    // the aggregations one bucket needs for a widget's metrics (per metricAgg)
    function metricAggsFor (spec) {
      const aggs = {};
      for (const m of spec.metrics) {
        if (spec.metricAgg === 'avg') {
          aggs[m.aggKey] = { sum: { field: m.dbField } };
          aggs[`${m.aggKey}c`] = { value_count: { field: m.dbField } };
          if (m.aggKey === spec.sortAggKey) { aggs[`${m.aggKey}o`] = { avg: { field: m.dbField } }; }
        } else if (spec.percent) {
          // the box plot's quartiles ride along on the first metric's digest
          const percents = m === spec.metrics[0] && boxPctKey(spec) === m.aggKey ? [spec.percent, ...BOX_PERCENTS] : spec.percent;
          Object.assign(aggs, ViewerUtils.percentileAggs(m.aggKey, m.dbField, percents, !!spec.rankCandidates));
        } else {
          aggs[m.aggKey] = { [spec.metricAgg]: { field: m.dbField } };
        }
      }
      return aggs;
    }

    function convert (agg, limit, spec) {
      if (!agg || !agg.buckets) {
        return [];
      }

      // A percentile is clamped to each value's min and max after the database
      // answers, so the values are ranked here by the clamped one (the ones
      // with no percentile last: as 0 they would lead a bottom N). With
      // rankCandidates every bucket is a candidate, else the database ordered
      // them and only the first limit are ranked again
      const rerank = !!(spec.percent && spec.orderAggKey && spec.orderBy !== 'key');
      let buckets = spec.rankCandidates ? agg.buckets : agg.buckets.slice(0, limit);
      if (rerank) { buckets = ViewerUtils.rankByPercentile(buckets, spec.sortAggKey, spec.percent, spec.order).slice(0, limit); }
      const results = [];
      for (const bucket of buckets) {
        const metricValues = bucketMetrics(bucket, spec);
        const split = spec.splitField
          ? (bucket.split?.buckets ?? []).map(sb => {
            const mv = bucketMetrics(sb, spec);
            return { item: sb.key, sessions: sb.doc_count, value: spec.sortExp ? mv[spec.sortExp] : sb.doc_count, metricValues: mv };
          })
          : undefined;
        // a histogram bucket's key is the range's lower bound
        const range = spec.bucketInterval ? [bucket.key, bucket.key + spec.bucketInterval - 1] : undefined;
        // a conversation: the pair's two values, and its traffic each way
        // and its first and last session in the time range
        const pair = spec.pairDbField && Array.isArray(bucket.pair) ? bucket.pair : undefined;
        results.push({
          item: range ? (spec.bucketInterval > 1 ? `${range[0]}-${range[1]}` : String(range[0])) : (pair ? pair[0] : bucket.key),
          ...(pair
            ? {
              pair: pair[1],
              conversation: {
                bytesSrc: bucket.cvBytesSrc?.value ?? 0,
                bytesDst: bucket.cvBytesDst?.value ?? 0,
                packetsSrc: bucket.cvPacketsSrc?.value ?? 0,
                packetsDst: bucket.cvPacketsDst?.value ?? 0,
                firstSeen: bucket.cvFirstMin?.value ?? null,
                lastSeen: bucket.cvLastMax?.value ?? null
              }
            }
            : {}),
          ...(range ? { range } : {}),
          sessions: bucket.doc_count,
          ...(valueTotals ? { bytes: bucket.bytes?.value ?? 0, packets: bucket.packets?.value ?? 0 } : {}),
          value: spec.sortExp ? metricValues[spec.sortExp] : bucket.doc_count,
          metricValues,
          ...(split ? { split } : {}),
          ...(spec.boxDbField ? { box: bucketBox(bucket, spec) } : {})
        });
      }
      return results;
    }

    // what falls outside a widget's top N: ES's sum_other_doc_count plus any
    // bucket past the limit (a multi viewer merges more than it asked for). A
    // summed metric is its total less what the top N holds, floored at 0 since
    // a multi-valued field can count one session under several values
    function otherBucket (aggs, spec) {
      const agg = aggs?.[spec.aggName];
      if (!agg?.buckets) { return undefined; }
      let sessions = agg.sum_other_doc_count ?? 0;
      for (const bucket of agg.buckets.slice(spec.length)) { sessions += bucket.doc_count; }
      let value = sessions;
      if (spec.sortAggKey) {
        const inTop = agg.buckets.slice(0, spec.length).reduce((sum, bucket) => sum + (bucket[spec.sortAggKey]?.value ?? 0), 0);
        value = Math.max(0, (aggs.othertotal?.total?.value ?? 0) - inTop);
      }
      return { sessions, value };
    }

    // ip.srcdst (and a widget's ip) is each session's two addresses. Its script builds them
    // for every session, which is slow on OpenSearch/Elasticsearch (ClickHouse
    // reads both columns, so it keeps it). A widget whose ranking and metrics
    // add up across the two sides is instead searched twice: each side's own
    // top values, ranked the widget's way, name the candidates, then just the
    // candidates are counted on both sides and the sides added together, less
    // the sessions with the one address on both sides (so they count once, as
    // the script's do). The values shown have exact totals; a value only
    // middling on both sides can miss the candidates. The script is no check
    // on that: its terms are each shard's own top values, so over many
    // indices its totals can come up short, which these never do.
    const IP_SIDES = ['source.ip', 'destination.ip'];
    // the candidates (at most 6 * length) are counted by pair, source by
    // destination: 14,400 buckets at the most, under the database's limit
    const IP_BOTH_SIDES_MAX_LENGTH = 20;
    function ipBothSides (spec) {
      return !spec.total && SRCDST_IP_FIELDS.includes(spec.field) && Db.sessionsOnEs() && spec.orderBy !== 'key' && spec.order === 'desc' &&
        spec.length <= IP_BOTH_SIDES_MAX_LENGTH && !spec.splitDbField && !spec.boxDbField && !spec.percent &&
        ['sum', 'avg', 'min', 'max'].includes(spec.metricAgg);
    }

    // a sub aggregation's value over two sets of sessions (op 1: the sets
    // joined, -1: the second taken out of the first), by its kind: sums and
    // counts add (an average is recomputed from them, see bucketMetrics); a
    // min or max over a join is the smaller or larger, and taking out sessions
    // the first holds twice leaves it as it was
    function combineSides (def, a, b, op) {
      if (!a) { return op > 0 ? b : a; }
      if (!b) { return a; }
      const num = (r) => (typeof r?.value === 'number' && Number.isFinite(r.value) ? r.value : undefined);
      const [x, y] = [num(a), num(b)];
      if (def.min || def.max) {
        if (op < 0) { return a; }
        if (x === undefined || y === undefined) { return { value: x ?? y ?? null }; }
        return { value: def.min ? Math.min(x, y) : Math.max(x, y) };
      }
      return { value: (x ?? 0) + op * (y ?? 0) };
    }

    async function searchIpBothSides (indices, options, wquery, spec, widgetAggs, termsOrder) {
      const perSide = spec.length * 3;
      const sideAggs = (terms, sub = {}) => Object.fromEntries(IP_SIDES.map((field, i) => [
        `side${i}`, { terms: { field, order: termsOrder, ...terms }, aggs: { ...widgetAggs, ...(i === 0 ? sub : {}) } }
      ]));
      const first = await Db.searchSessions(indices, { ...wquery, aggregations: sideAggs({ size: perSide }) }, options);
      // a multi viewer returns every value its clusters did, ranked: each
      // side's top ones are the candidates there too
      const sides = IP_SIDES.map((f, i) => (first.aggregations?.[`side${i}`]?.buckets ?? []).slice(0, perSide));
      const candidates = [...new Set(sides.flatMap(side => side.map(b => String(b.key))))];
      if (!candidates.length) { return { ...first, aggregations: { [spec.aggName]: { buckets: [] } } }; }

      const only = { size: candidates.length, include: candidates };
      // each source's sessions by destination, for the ones to itself. A
      // filter of a src and dst clause per candidate counts the same sessions
      // but is much slower: it runs every candidate's two term queries
      const pairs = { pair: { terms: { field: IP_SIDES[1], ...only }, aggs: widgetAggs } };
      const exact = await Db.searchSessions(indices, { ...wquery, aggregations: sideAggs(only, pairs) }, options);
      const byKey = new Map();
      const combine = (into, bucket, op) => {
        into.doc_count += op * bucket.doc_count;
        for (const [aggKey, def] of Object.entries(widgetAggs)) { into[aggKey] = combineSides(def, into[aggKey], bucket[aggKey], op); }
      };
      for (let i = 0; i < IP_SIDES.length; i++) {
        for (const bucket of exact.aggregations?.[`side${i}`]?.buckets ?? []) {
          const key = String(bucket.key);
          const { pair, ...side } = bucket;
          if (byKey.has(key)) { combine(byKey.get(key), side, 1); } else { byKey.set(key, { ...side, key }); }
          // the sessions from this address to itself, now counted on both sides
          const self = pair?.buckets?.find(p => String(p.key) === key);
          if (self) { byKey.get(key).self = self; }
        }
      }
      for (const bucket of byKey.values()) {
        if (bucket.self) { combine(bucket, bucket.self, -1); }
        delete bucket.self;
      }
      // ranked as the script's terms were: by the widget's value, ties by
      // sessions then key
      const rank = (bucket) => (spec.sortExp ? bucketMetrics(bucket, spec)[spec.sortExp] : bucket.doc_count);
      const buckets = [...byKey.values()].sort((a, b) => (rank(b) - rank(a)) || (b.doc_count - a.doc_count) || (a.key < b.key ? -1 : (a.key > b.key ? 1 : 0)));
      return { ...exact, aggregations: { [spec.aggName]: { buckets: buckets.slice(0, spec.length) } } };
    }

    // ip.dst:port is each session's destination address and port as one value.
    // Its script builds that string for every session, most of such a
    // widget's time on OpenSearch/Elasticsearch. A widget ranked by its
    // sessions or by a sum, top values first, is instead searched by its two
    // fields: the top addresses (3 for every value wanted), each with its top
    // ports, and the pairs are ranked here. A pair can't have more than its
    // address has, so no pair was missed when the last address fetched has
    // less than the last pair shown (see ViewerUtils.ipPortPairs). When it
    // doesn't, more addresses are fetched (12 for every value wanted), and
    // failing that the script runs as before.
    const IP_DST_PORT_MAX_PAIRS = 12000; // pair buckets asked for, well under the database's limit
    function ipDstPortLevels (spec) {
      return !spec.total && spec.field === 'ip.dst:port' && Db.sessionsOnEs() && spec.orderBy !== 'key' && spec.order === 'desc' &&
        !spec.splitDbField && !spec.boxDbField && !spec.percent && !spec.other && (!spec.sortAggKey || spec.metricAgg === 'sum') &&
        spec.length * 3 * spec.length <= IP_DST_PORT_MAX_PAIRS;
    }

    // undefined when the pairs can't be told complete: the caller runs the script
    async function searchIpDstPortLevels (indices, options, wquery, spec, widgetAggs, termsOrder) {
      const rank = (bucket) => (spec.sortExp ? bucketMetrics(bucket, spec)[spec.sortExp] : bucket.doc_count);
      const maxIps = Math.floor(IP_DST_PORT_MAX_PAIRS / spec.length);
      const ipSizes = [...new Set([spec.length * 3, Math.min(spec.length * 12, maxIps)])];
      for (const ipSize of ipSizes) {
        const aggregations = {
          ips: {
            terms: { field: 'destination.ip', size: ipSize, order: termsOrder },
            aggs: { ...widgetAggs, port: { terms: { field: 'destination.port', size: spec.length, order: termsOrder }, aggs: widgetAggs } }
          }
        };
        const result = await Db.searchSessions(indices, { ...wquery, aggregations }, { ...options });
        const ips = result.aggregations?.ips;
        const { buckets, complete } = ViewerUtils.ipPortPairs(ips?.buckets, ipSize, spec.length, rank, (ips?.sum_other_doc_count ?? 0) > 0);
        if (complete) { return { ...result, aggregations: { [spec.aggName]: { buckets } } }; }
      }
      return undefined;
    }

    // A conversation table's pairs: the field's top values (3, then 12, for
    // every pair wanted), each with the pair field's top values, ranked here
    // by ViewerUtils.ipPortPairs. A pair can't have more sessions (or of a
    // sum) than its first value has, so once the last value fetched has less
    // than the last pair kept, no pair was missed; failing that the 12 per
    // pair answer is used as it is. Each pair also sums its bytes and packets
    // each way and keeps its first and last session in the time range
    const PAIR_AGGS = {
      cvBytesSrc: { sum: { field: 'source.bytes' } },
      cvBytesDst: { sum: { field: 'destination.bytes' } },
      cvPacketsSrc: { sum: { field: 'source.packets' } },
      cvPacketsDst: { sum: { field: 'destination.packets' } },
      cvFirstMin: { min: { field: 'firstPacket' } },
      cvLastMax: { max: { field: 'lastPacket' } }
    };
    async function searchPairLevels (indices, options, wquery, spec, widgetAggs, termsOrder) {
      if (Db.sessionsInSteps() && [spec.field, spec.pairField].every(exp => SessionAPIs.#canNameValues(fieldsMap[exp]))) {
        return searchPairsInSteps(indices, options, wquery, spec, widgetAggs, termsOrder);
      }
      const rank = (bucket) => (spec.sortExp ? bucketMetrics(bucket, spec)[spec.sortExp] : bucket.doc_count);
      const maxFirst = Math.floor(IP_DST_PORT_MAX_PAIRS / spec.length);
      const sizes = [...new Set([spec.length * 3, Math.min(spec.length * 12, maxFirst)])];
      let answer;
      for (const size of sizes) {
        const aggregations = {
          ips: {
            terms: { field: spec.dbField, size, order: termsOrder },
            aggs: { ...widgetAggs, port: { terms: { field: spec.pairDbField, size: spec.length, order: termsOrder }, aggs: { ...widgetAggs, ...PAIR_AGGS } } }
          }
        };
        const result = await Db.searchSessions(indices, { ...wquery, aggregations }, { ...options });
        const ips = result.aggregations?.ips;
        const { buckets, complete } = ViewerUtils.ipPortPairs(ips?.buckets, size, spec.length, rank, (ips?.sum_other_doc_count ?? 0) > 0);
        answer = { ...result, aggregations: { [spec.aggName]: { buckets } } };
        if (complete) { break; }
      }
      return answer;
    }

    // The same pairs, asking for less at a time: the field's top values alone
    // (12 for every pair wanted), the pairs of the first of those (3 for every
    // pair wanted), then the pairs of the others that have as much as the last
    // pair found. On OpenSearch/Elasticsearch the sums of every pair, to show
    // only a few, are most of the time, so there they are searched for at the
    // end, for just the pairs shown.
    async function searchPairsInSteps (indices, options, wquery, spec, widgetAggs, termsOrder) {
      const [field, pairField] = [spec.dbField, spec.pairDbField];
      const rank = (bucket) => (spec.sortExp ? bucketMetrics(bucket, spec)[spec.sortExp] : bucket.doc_count);
      const firstSize = spec.length * 3;
      const maxSize = Math.max(firstSize, Math.min(spec.length * 12, Math.floor(IP_DST_PORT_MAX_PAIRS / spec.length)));
      const sortAggs = spec.sortAggKey ? { [spec.sortAggKey]: widgetAggs[spec.sortAggKey] } : {};
      const allAggs = { ...widgetAggs, ...PAIR_AGGS };
      // the pairs shown are searched as their first values by their second ones
      // arkstore keeps what each segment adds to these, by the query: with the
      // values in it, one new to the list would have them all searched again
      const filter = Db.sessionsOnEs() || Object.values(allAggs).some(agg => agg.cardinality || agg.percentiles);
      const sumsLast = Db.sessionsOnEs() && spec.length * spec.length <= IP_DST_PORT_MAX_PAIRS && Object.keys(allAggs).length > Object.keys(sortAggs).length;

      const topValues = await Db.searchSessions(indices, {
        ...wquery, aggregations: { ips: { terms: { field, size: maxSize, order: termsOrder }, aggs: sortAggs } }
      }, { ...options });
      const topAgg = topValues.aggregations?.ips;
      const values = (topAgg?.buckets ?? []).slice(0, maxSize);
      const more = (topAgg?.sum_other_doc_count ?? 0) > 0 || (topAgg?.buckets?.length ?? 0) > maxSize;
      if (!values.length) { return { ...topValues, aggregations: { [spec.aggName]: { buckets: [] } } }; }

      const pairsOf = async (some) => {
        const search = structuredClone({
          ...wquery,
          aggregations: {
            ips: {
              terms: { field, size: some.length, order: termsOrder },
              aggs: { ...sortAggs, port: { terms: { field: pairField, size: spec.length, order: termsOrder }, aggs: sumsLast ? sortAggs : allAggs } }
            }
          }
        });
        if (more || some.length < values.length) { SessionAPIs.#onlyValues(search, search.aggregations.ips.terms, some.map(ViewerUtils.bucketValue), filter); }
        return (await Db.searchSessions(indices, search, { ...options })).aggregations?.ips?.buckets ?? [];
      };

      const found = await pairsOf(values.slice(0, firstSize));
      let { buckets } = ViewerUtils.ipPortPairs(found, found.length, spec.length, rank);
      const least = () => (buckets.length === spec.length ? rank(buckets[buckets.length - 1]) : -Infinity);
      const others = values.slice(firstSize).filter(b => rank(b) >= least());
      if (others.length) {
        found.push(...await pairsOf(others));
        buckets = ViewerUtils.ipPortPairs(found, found.length, spec.length, rank).buckets;
      }

      if (sumsLast && buckets.length) {
        const sums = structuredClone({
          ...wquery,
          aggregations: { ips: { terms: { field }, aggs: { port: { terms: { field: pairField }, aggs: allAggs } } } }
        });
        const { ips } = sums.aggregations;
        const firsts = new Set(buckets.map(b => b.pair[0]));
        SessionAPIs.#onlyValues(sums, ips.terms, found.filter(b => firsts.has(b.key)).map(ViewerUtils.bucketValue));
        // a pair is its second value's bucket, but for the key
        SessionAPIs.#onlyValues(sums, ips.aggs.port.terms, [...new Set(buckets.map(b => ViewerUtils.bucketValue({ ...b, key: b.pair[1] })))]);
        const answer = await Db.searchSessions(indices, sums, { ...options });
        buckets = ViewerUtils.addPairSums(buckets, answer.aggregations?.ips?.buckets)
          .sort((a, b) => (rank(b) - rank(a)) || (a.key < b.key ? -1 : (a.key > b.key ? 1 : 0)));
      }
      return { ...topValues, aggregations: { [spec.aggName]: { buckets } } };
    }

    // A bottom N (fewest sessions, or least of a metric: the fewest distinct
    // hosts, say) on OpenSearch/Elasticsearch. Each shard sends only its own
    // bottom values, and a value is counted from the shards that sent it, so
    // one common on most daily indices but rare on one comes back counted
    // from that one alone and ranks as rare. The bottom values of every shard
    // (5 for every value wanted) are searched again by name, which every
    // shard answers in full for each of them, and the database ranks them
    // again by their whole counts
    function bottomExact (spec) {
      return !spec.total && Db.sessionsOnEs() && spec.order === 'asc' && spec.orderBy !== 'key' && !!spec.dbField &&
        !spec.rankCandidates && !spec.bucketInterval && !spec.isSpecial && !spec.pairDbField && !spec.other;
    }

    async function searchBottomExact (indices, options, wquery, spec, metricAggs, widgetAggs, termsOrder) {
      const size = spec.length * 5;
      const first = await Db.searchSessions(indices, {
        ...wquery, aggregations: { [spec.aggName]: { terms: { field: spec.dbField, size, order: termsOrder }, aggs: metricAggs } }
      }, options);
      const candidates = [...new Set((first.aggregations?.[spec.aggName]?.buckets ?? []).map(b => b.key))];
      if (!candidates.length) { return first; }
      const exact = await Db.searchSessions(indices, {
        ...wquery, aggregations: { [spec.aggName]: { terms: { field: spec.dbField, size: candidates.length, include: candidates, order: termsOrder }, aggs: widgetAggs } }
      }, options);
      const buckets = exact.aggregations?.[spec.aggName]?.buckets ?? [];
      return { ...exact, aggregations: { [spec.aggName]: { buckets: buckets.slice(0, spec.length) } } };
    }

    function ipDstPortProcessor(ipPortItem) {
      if (ipPortItem.item.indexOf(':') === -1) {
        // IPv4: replace _ with :
        ipPortItem.item = ipPortItem.item.replace('_', ':');
      } else {
        // IPv6: replace _ with .
        ipPortItem.item = ipPortItem.item.replace('_', '.');
      }
      return ipPortItem;
    }

    let isFirst = true;

    async function send (msg, isLast) {
      if (res.destroyed) return;
      if (isFirst) {
        res.write('[');
        isFirst = false;
      } else {
        res.write(',');
      }
      res.write(JSON.stringify(msg));
      res.write('\n');
      if (res.flush) res.flush();
      if (isLast) {
        res.write(']');
        res.end();
      } else if (summaryChunkDelay > 0) {
        await ArkimeUtil.yield(summaryChunkDelay);
      }
    }

    BuildQuery.build(req, async (bsqErr, query, indices) => {
      let clientDisconnected = false;
      req.on('close', () => { clientDisconnected = true; });

      // Delay before first chunk to allow skeleton UI to display
      if (summaryChunkDelay > 0) {
        await ArkimeUtil.yield(summaryChunkDelay);
      }

      if (bsqErr) {
        return await send(bsqErr.i18n ? { bsqErr: bsqErr.toString(), i18n: bsqErr.i18n, i18nParams: bsqErr.i18nParams } : { bsqErr: bsqErr.toString() }, true);
      }

      query._source = false;
      query.size = 0;
      delete query.sort;

      if (Config.debug) {
        console.log('summary query', JSON.stringify(query, null, 1));
      }

      // each value's bytes and packets (see valueTotals)
      const extraAggs = valueTotals
        ? { bytes: { sum: { field: 'network.bytes' } }, packets: { sum: { field: 'network.packets' } } }
        : {};

      const options = ViewerUtils.addCluster(req.query.cluster);
      if (req.query.cancelId) {
        options.cancelId = `${req.user.userId}::${req.query.cancelId}`;
      }

      /******************************/
      /* Phase 1, top level and map */

      // Phase 1 (top-level stats + map + graph) is skipped for incremental
      // single-widget fetches (noStats): the dashboard stats/viz don't change
      // when adding/editing/retrying one widget, so the client omits them and
      // ignores the stats chunk — recomputing them here would be wasted work.
      const noStats = req.query.noStats === true || req.query.noStats === 'true';

      // The stats search runs beside the widgets' (Phase 2), on its own copy
      // of the query. The stats chunk still goes first: a widget's chunk
      // waits for it, and none goes out once the stream has ended (no data,
      // or the stats search failed).
      let ended = false;
      const statsSent = noStats
        ? Promise.resolve()
        : (async () => {
          try {
            // Top level aggregations
            const statsQuery = structuredClone(query);
            statsQuery.aggregations = {
              ...statsQuery.aggregations,
              firstPacket: { min: { field: 'firstPacket' } },
              lastPacket: { max: { field: 'lastPacket' } },
              bytes: { sum: { field: 'network.bytes' } },
              dataBytes: { sum: { field: 'totDataBytes' } },
              packets: { sum: { field: 'network.packets' } }
            };

            const phase1 = await Db.searchSessions(indices, statsQuery, options);

            // Handle case where there's no data
            if (!phase1.aggregations) {
              ended = true;
              return await send({ firstPacket: 0, lastPacket: 0, sessions: 0, bytes: 0, dataBytes: 0, packets: 0, downloadBytes: 0 }, true);
            }

            const response = {
              firstPacket: phase1.aggregations.firstPacket.value,
              lastPacket: phase1.aggregations.lastPacket.value,
              sessions: phase1.hits.total,
              bytes: phase1.aggregations.bytes.value,
              dataBytes: phase1.aggregations.dataBytes.value,
              packets: phase1.aggregations.packets.value,
              map: ViewerUtils.mapMerge(phase1.aggregations),
              graph: ViewerUtils.graphMerge(req, statsQuery, phase1.aggregations)
            };
            response.downloadBytes = 24 + response.bytes + 16 * response.packets; // pcap global header is 24 bytes
            await send(response, false);
          } catch (err) {
            ended = true;
            const info = ViewerUtils.errorInfo(err);
            await send({ bsqErr: info.text, i18n: info.i18n, i18nParams: info.i18nParams }, true);
          }
        })();

      // A widget's chunk goes out after the stats chunk, in the order the
      // widgets finish, while the stream is open. Its search doesn't wait for
      // that (the stats search may still be running), so the next one starts.
      let chunksSent = statsSent;
      const sendWidget = (msg) => {
        chunksSent = chunksSent.then(async () => {
          if (ended || res.destroyed) { return; }
          await send(msg, false);
        });
      };

      /*****************************************/
      /* Phase 2 Requested widget aggregations */

      // Per-widget local expressions are ANDed with the global search. Build (and
      // cache) one base query per distinct combined expression so widgets that share
      // a filter — or use none — don't rebuild the query.
      const queryCache = new Map();
      const and = (a, b) => a && b ? `(${a}) && (${b})` : (a || b);

      // the base query (shared, never changed) for a widget's local filter;
      // widgets with the same filter share one build. A dashboard's widget
      // filters only use system shortcuts, like its own filter
      const widgetBaseQuery = (spec) => {
        if (!spec.expression && !spec.dashboardExpression) { return query; } // reuse the global base query
        const expression = and(req.query.expression, spec.expression);
        const dashboardExpression = and(req.query.dashboardExpression, spec.dashboardExpression);
        const key = JSON.stringify([expression, dashboardExpression]);
        if (!queryCache.has(key)) {
          const override = { ...req.query, expression, dashboardExpression };
          queryCache.set(key, BuildQuery.buildPromise(req, override).then(built => built.query));
        }
        return queryCache.get(key);
      };

      // A widget asked for twice (the same search but for its id: a ${var}
      // widget with nothing picked is its unfiltered twin) is searched once,
      // its chunk going to each id; the twins' copies say shared, so a footer
      // adds its time once
      const twins = new Map(); // the spec less its names -> [spec, ...]
      for (const spec of widgetSpecs) {
        const search = { ...spec };
        delete search.id;
        delete search.aggName;
        const key = JSON.stringify(search);
        if (twins.has(key)) { twins.get(key).push(spec); } else { twins.set(key, [spec]); }
      }
      const sendSpec = (spec, msg) => {
        for (const [i, twin] of twins.get(spec.twinKey).entries()) {
          sendWidget(i === 0 ? msg : { ...msg, id: twin.id, shared: true });
        }
      };
      const searchedSpecs = [...twins.entries()].map(([key, specs]) => Object.assign(specs[0], { twinKey: key }));

      // A few widget searches run at once (and beside the stats search), each
      // on its own copy of its base query; their chunks go out as they finish.
      await async.eachLimit(searchedSpecs, SessionAPIs.#summaryWidgetConcurrency, async (spec) => {
        if (clientDisconnected || res.destroyed || ended) { return; }
        const specStart = Date.now();
        try {
          if (spec.unknown) {
            sendSpec(spec, { id: spec.id, field: spec.field, error: `Unknown field: ${spec.unknownFields.join(', ')}`, errorI18n: 'api.sessions.unknownFields', errorI18nParams: { fields: spec.unknownFields.join(', ') }, took: Date.now() - specStart });
            return;
          }
          if (spec.unsupported) {
            sendSpec(spec, { id: spec.id, field: spec.field, error: spec.unsupported, took: Date.now() - specStart });
            return;
          }

          const wquery = structuredClone(await widgetBaseQuery(spec));
          wquery._source = false;
          wquery.size = 0;
          delete wquery.sort;
          if (!spec.total) { wquery.track_total_hits = false; } // only a widget that is one total uses the count
          wquery.aggregations = {};

          // Per-widget metric: when a numeric field is selected, sum it per
          // bucket and order Top/Bottom N by that sum; otherwise order by count.
          const metricAggs = metricAggsFor(spec);
          // by the sort metric (or count), or by the bucket's own key (the field value)
          // a percentile's candidates are the values with the most sessions,
          // whichever end of the ranking is wanted (convert ranks them)
          const byCount = !spec.orderAggKey || spec.rankCandidates;
          // a metric's ties go to the value with more sessions: of the many
          // values seen from just one host, the one it used most comes first,
          // not the first from A to Z
          const termsOrder = spec.orderBy === 'key'
            ? { _key: spec.order }
            : (byCount ? { _count: spec.rankCandidates ? 'desc' : spec.order } : [{ [spec.orderAggKey]: spec.order }, { _count: 'desc' }]);
          const termsSize = spec.rankCandidates || spec.length;

          const widgetAggs = { ...extraAggs, ...metricAggs, ...boxAggsFor(spec) };
          if (spec.splitDbField) {
            // a bar is always split by its top sub-values, whichever end of
            // the ranking the bars themselves come from
            const splitOrder = byCount ? { _count: 'desc' } : { [spec.orderAggKey]: 'desc' };
            widgetAggs.split = {
              terms: { field: spec.splitDbField, size: spec.splitLength, order: splitOrder },
              aggs: metricAggs
            };
          }

          if (spec.total) {
            // whole result set: the metric aggregations alone, as one item
            wquery.aggregations = widgetAggs;
          } else if (ipBothSides(spec)) {
            // searchIpBothSides builds its own aggregations
          } else if (spec.isSpecial) {
            // Special fields use Painless scripts (no direct dbField mapping)
            const source = SRCDST_IP_FIELDS.includes(spec.field)
              ? DbESImpl.SEARCH_SCRIPTS.ipSrcDst
              : DbESImpl.SEARCH_SCRIPTS.ipDstPortValues;
            wquery.aggregations[spec.aggName] = {
              terms: {
                script: { source, lang: 'painless' },
                size: termsSize,
                order: termsOrder
              },
              aggs: widgetAggs
            };
          } else if (spec.bucketInterval) {
            // ranges of a fixed width; a histogram has no size, so the limit
            // is applied to its (ordered) buckets in convert. ES builds a
            // bucket (with every sub aggregation) for each range in the
            // field's span, so bound that from the span first
            const span = await Db.searchSessions(indices, { ...wquery, aggregations: { lo: { min: { field: spec.dbField } }, hi: { max: { field: spec.dbField } } } }, options);
            const lo = span.aggregations?.lo?.value;
            const hi = span.aggregations?.hi?.value;
            if (typeof lo === 'number' && typeof hi === 'number' && (hi - lo) / spec.bucketInterval > MAX_HISTOGRAM_BUCKETS) {
              throw new Error(`Bucket width ${spec.bucketInterval} makes more than ${MAX_HISTOGRAM_BUCKETS} ranges over ${lo}-${hi}, use a wider one`);
            }
            wquery.aggregations[spec.aggName] = {
              histogram: {
                field: spec.dbField,
                interval: spec.bucketInterval,
                min_doc_count: 1,
                order: termsOrder
              },
              aggs: widgetAggs
            };
          } else {
            // Regular field aggregations
            wquery.aggregations[spec.aggName] = {
              terms: {
                field: spec.dbField,
                size: termsSize,
                order: termsOrder
              },
              aggs: widgetAggs
            };
          }
          // a summed metric's "Other" needs its total over every session with the field
          if (spec.other && spec.sortAggKey) {
            const sortDbField = spec.metrics.find(m => m.aggKey === spec.sortAggKey).dbField;
            wquery.aggregations.othertotal = { filter: { exists: { field: spec.dbField } }, aggs: { total: { sum: { field: sortDbField } } } };
          }

          // A percentile's ranking keeps a t-digest of each of its candidates
          // on every shard: over a month of daily indices that one answer is
          // larger than the database's whole request cache (1% of heap), so
          // caching it would push out every other widget's. It isn't cached,
          // and the rest of the dashboard stays cached for its next load
          const searchOptions = spec.rankCandidates ? { ...options, request_cache: false } : options;
          let phase2;
          if (spec.pairDbField) {
            phase2 = await searchPairLevels(indices, options, wquery, spec, widgetAggs, termsOrder);
          } else if (ipBothSides(spec)) {
            phase2 = await searchIpBothSides(indices, options, wquery, spec, widgetAggs, termsOrder);
          } else if (bottomExact(spec)) {
            phase2 = await searchBottomExact(indices, searchOptions, wquery, spec, metricAggs, widgetAggs, termsOrder);
          } else {
            if (ipDstPortLevels(spec)) { phase2 = await searchIpDstPortLevels(indices, options, wquery, spec, widgetAggs, termsOrder); }
            phase2 ??= await Db.searchSessions(indices, wquery, searchOptions);
          }
          const field = {
            id: spec.id,
            field: spec.field,
            viewMode: spec.viewMode,
            metricType: spec.metricType,
            metricAgg: spec.metricAgg,
            length: spec.length,
            order: spec.order,
            orderBy: spec.orderBy,
            bucketInterval: spec.bucketInterval,
            expression: spec.expression,
            title: undefined, // TODO this will come from the user configuration
            description: undefined // TODO this will come from the user configuration
          };
          let data;
          if (spec.total) {
            const aggs = phase2.aggregations ?? {};
            const bucket = { ...aggs, doc_count: phase2.hits?.total ?? 0 };
            const metricValues = bucketMetrics(bucket, spec);
            data = [{
              item: '',
              sessions: bucket.doc_count,
              ...(valueTotals ? { bytes: aggs.bytes?.value ?? 0, packets: aggs.packets?.value ?? 0 } : {}),
              value: spec.sortExp ? metricValues[spec.sortExp] : bucket.doc_count,
              metricValues
            }];
          } else {
            data = convert(phase2.aggregations[spec.aggName], spec.length, spec);
          }
          if (spec.field === 'ip.dst:port') {
            data = data.map(ipDstPortProcessor);
          }
          field.data = data;
          // the field has more values than the percentile ranking looked at
          if (spec.rankCandidates && phase2.aggregations?.[spec.aggName]?.sum_other_doc_count > 0) { field.rankedAmong = spec.rankCandidates; }
          if (spec.other) { field.other = otherBucket(phase2.aggregations, spec); }
          field.took = Date.now() - specStart;
          sendSpec(spec, field);
        } catch (fieldErr) {
          // Send error for this specific widget, continue with others
          sendSpec(spec, ViewerUtils.addErrorI18n({ id: spec.id, field: spec.field, error: fieldErr.message || String(fieldErr), took: Date.now() - specStart }, fieldErr));
        }
      });
      await chunksSent;
      if (!ended && !res.destroyed) {
        await send({}, true);
      }
    });
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/session/:nodeName/:id/body/:bodyType/:bodyNum/:bodyName
   *
   * Retrieves a file that was transferred in a session.
   * @name /session/:nodeName/:id/body/:bodyType/:bodyNum/:bodyName
   * @returns {file} file - The file in the session
   */
  static getRawBody (req, res) {
    SessionAPIs.#reqGetRawBody(req, (err, data) => {
      if (err) {
        console.trace(err);
        return res.end('Error');
      }

      res.setHeader('Content-Type', 'application/force-download');
      res.setHeader('content-disposition', contentDisposition(req.params.bodyName));

      return res.end(data);
    });
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/session/:nodeName/:id/bodypng/:bodyType/:bodyNum/:bodyName
   *
   * Retrieves a bitmap image representation of the bytes in a file.
   * @name /session/:nodeName/:id/bodypng/:bodyType/:bodyNum/:bodyName
   * @returns {image/png} image - The bitmap image.
   */
  static getFilePNG (req, res) {
    SessionAPIs.#reqGetRawBody(req, (err, data) => {
      if (err || data === null || data.length === 0) {
        return res.send(internals.emptyPNG);
      }

      res.setHeader('Content-Type', 'image/png');

      const png = new PNG({
        width: internals.PNG_LINE_WIDTH,
        height: Math.ceil(data.length / internals.PNG_LINE_WIDTH)
      });

      png.data = data;

      res.send(PNG.sync.write(png, { inputColorType: 0, colorType: 0, bitDepth: 8, inputHasAlpha: false }));
    });
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/sessions/pcap OR /api/sessions.pcap
   *
   * Retrieve the raw session data in pcap format.
   * @name /sessions/pcap
   * @param {string} ids - The list of ids to return sessions for
   * @param {SessionsQuery} See_List - This API supports a common set of parameters documented in the SessionsQuery section
   * @param {boolean} segments=false - When set return linked segments
   * @param {boolean} check=false - When set don't download anything, instead return JSON describing whether the sessions span more than one link type (needsPcapng) and so can only be downloaded as pcapng
   * @returns {pcap} A PCAP file with the sessions requested. A 400 JSON error with i18n api.sessions.pcapngRequired is returned instead when the sessions span more than one link type.
   * @example
   *   Returns pcap for sessions with the source IP of 1.2.3.4
   *   curl -v 'http://localhost:8005/api/sessions/pcap/anyfilename.pcap?date=-1&expression=ip.src%3D%3D1.2.3.4'
   */
  static getPCAP (req, res) {
    return SessionAPIs.#sessionsPcap(req, res, SessionAPIs.#writePcap, 'pcap');
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/sessions/pcapng OR /api/sessions.pcapng
   *
   * Retrieve the raw session data in pcapng format.
   * @name /sessions/pcapng
   * @param {string} ids - The list of ids to return sessions for
   * @param {SessionsQuery} See_List - This API supports a common set of parameters documented in the SessionsQuery section
   * @param {boolean} segments=false - When set return linked segments
   * @returns {pcap} A PCAPNG file with the sessions requested
   */
  static getPCAPNG (req, res) {
    return SessionAPIs.#sessionsPcap(req, res, SessionAPIs.#writePcapNg, 'pcapng');
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/session/:nodeName/:id/pcap OR /api/session/:nodeName/:id.pcap
   *
   * Retrieve the raw session data in pcap format from a specific node.
   * @ignore
   * @name /session/:nodeName/:id/pcap
   * @returns {pcap} A PCAP file with the session requested
   */
  static getPCAPFromNode (req, res) {
    return SessionAPIs.#nodePcap(req, res, req.params.id, SessionAPIs.#writePcap, 'pcap');
  }

  // --------------------------------------------------------------------------
  static postPCAPFromNode (req, res) {
    return SessionAPIs.#nodePcap(req, res, req.body, SessionAPIs.#writePcap, 'pcap');
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/session/:nodeName/:id/pcapng OR /api/session/:nodeName/:id.pcapng
   *
   * Retrieve the raw session data in pcapng format from a specific node.
   * @ignore
   * @name /session/:nodeName/:id/pcapng
   * @returns {pcap} A PCAPNG file with the session requested
   */
  static getPCAPNGFromNode (req, res) {
    return SessionAPIs.#nodePcap(req, res, req.params.id, SessionAPIs.#writePcapNg, 'pcapng');
  }

  // --------------------------------------------------------------------------
  static postPCAPNGFromNode (req, res) {
    return SessionAPIs.#nodePcap(req, res, req.body, SessionAPIs.#writePcapNg, 'pcapng');
  }

  // --------------------------------------------------------------------------
  // Single session download served by the node that owns its pcap files.
  // check=true on a pcap request answers the link type question only.
  static async #nodePcap (req, res, idOrSession, pcapWriter, extension) {
    const check = extension === 'pcap' && req.query?.check === 'true';
    ArkimeUtil.noCache(req, res, check ? 'application/json' : SessionAPIs.#pcapMime(extension));

    if (check) {
      const acc = await SessionAPIs.#pcapLinkTypeCheck(req, [idOrSession], SessionAPIs.#newLinkTypeAcc());
      return res.send(SessionAPIs.#linkTypeCheckResult(acc));
    }

    const writerOptions = { writeHeader: req.query?.noHeader !== 'true' };
    pcapWriter(res, idOrSession, writerOptions, (err) => {
      SessionAPIs.#endPcap(res, writerOptions, err);
    });
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/session/entire/:nodeName/:id/pcap OR /api/session/entire/:nodeName/:id.pcap
   *
   * Retrieve the pcap for a session given the session id and node name.
   * @name /session/entire/:nodeName/:id/pcap
   * @param {boolean} check=false - When set don't download anything, instead return JSON describing whether the session spans more than one link type (needsPcapng) and so can only be downloaded as pcapng
   * @returns {pcap} A PCAP file with the session requested. A 400 JSON error with i18n api.sessions.pcapngRequired is returned instead when the session spans more than one link type.
   */
  static getEntirePCAP (req, res) {
    return SessionAPIs.#entirePcap(req, res, SessionAPIs.#writePcap, 'pcap');
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/session/entire/:nodeName/:id/pcapng OR /api/session/entire/:nodeName/:id.pcapng
   *
   * Retrieve the pcapng for a session given the session id and node name.
   * @name /session/entire/:nodeName/:id/pcapng
   * @returns {pcap} A PCAPNG file with the session requested
   */
  static getEntirePCAPNG (req, res) {
    return SessionAPIs.#entirePcap(req, res, SessionAPIs.#writePcapNg, 'pcapng');
  }

  // --------------------------------------------------------------------------
  static async #entirePcap (req, res, pcapWriter, extension) {
    const check = extension === 'pcap' && req.query.check === 'true';
    ArkimeUtil.noCache(req, res, check ? 'application/json' : SessionAPIs.#pcapMime(extension));

    const writerOptions = { writeHeader: true };

    // esProxy's searchRootIdFilter only passes this exact query shape from sensor viewers
    const filter = [{ term: { rootId: req.params.id } }];

    // Unlike the other pcap endpoints this one turns a single id into every
    // linked session, so the forced expression has to be applied here or the
    // rootId of an allowed session hands out the ones it excludes.
    try {
      const userExpression = await BuildQuery.userExpressionQuery(req);
      if (userExpression) { filter.push(userExpression); }
    } catch (err) {
      console.log('ERROR - Forced expression (%s) doesn\'t compile -', req.user.getExpression(), util.inspect(err, false, 50));
      return res.status(403).end();
    }

    const query = {
      size: 1000,
      _source: ['rootId'],
      sort: { lastPacket: { order: 'asc' } },
      query: { bool: { filter } }
    };

    if (Config.debug) {
      console.log('/api/session/entire/%s/%s/%s query', ArkimeUtil.sanitizeStr(req.params.nodeName), ArkimeUtil.sanitizeStr(req.params.id), extension, JSON.stringify(query, false, 2));
    }

    Db.searchSessions(Db.getSessionIndices(true), query, null, async (err, data) => {
      if (err || !data?.hits?.hits) {
        console.log('ERROR - /api/session/entire query', util.inspect(err, false, 50));
        return res.status(500).end();
      }

      if (extension === 'pcap') {
        const acc = await SessionAPIs.#pcapLinkTypeCheck(req, data.hits.hits, SessionAPIs.#newLinkTypeAcc());
        if (check) {
          return res.send(SessionAPIs.#linkTypeCheckResult(acc));
        }
        if (acc.linkTypes.size > 1) {
          return SessionAPIs.#endPcap(res, writerOptions, PcapOutput.formatError([...acc.linkTypes]));
        }
      }

      async.forEachSeries(data.hits.hits, (item, nextCb) => {
        pcapWriter(res, Db.session2Sid(item), writerOptions, nextCb);
      }, (err) => {
        SessionAPIs.#endPcap(res, writerOptions, err);
      });
    });
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/session/raw/:nodeName/:id/png OR /api/session/raw/:nodeName/:id.png
   *
   * Retrieve a bitmap image representation of packets in a session given the session id and node name.
   * @name /session/raw/:nodeName/:id/png
   * @param {string} type=src - Whether to retrieve the src (source) or dst (destination) packets bitmap image. Defaults to src.
   * @returns {image/png} image - The bitmap image.
   */
  static async getPacketPNG (req, res) {
    ArkimeUtil.noCache(req, res, 'image/png');

    try {
      const { packets } = await SessionAPIs.processSessionIdAndDecode(req.params.id, 10000);

      let size = 0;
      let i = (req.query.type !== 'dst' ? 0 : 1);
      for (let ilen = packets.length; i < ilen; i += 2) {
        size += packets[i].data.length + 2 * internals.PNG_LINE_WIDTH - (packets[i].data.length % internals.PNG_LINE_WIDTH);
      }

      const buffer = Buffer.alloc(size, 0);
      let pos = 0;
      if (size === 0) {
        return res.send(internals.emptyPNG);
      }

      for (let j = (req.query.type !== 'dst' ? 0 : 1); j < packets.length; j += 2) {
        packets[j].data.copy(buffer, pos);
        pos += packets[j].data.length;
        const fillpos = pos;
        pos += 2 * internals.PNG_LINE_WIDTH - (packets[j].data.length % internals.PNG_LINE_WIDTH);
        buffer.fill(0xff, fillpos, pos);
      }

      const png = new PNG({ width: internals.PNG_LINE_WIDTH, height: (size / internals.PNG_LINE_WIDTH) - 1 });
      png.data = buffer;
      res.send(PNG.sync.write(
        png,
        {
          inputColorType: 0,
          colorType: 0,
          bitDepth: 8,
          inputHasAlpha: false
        }
      ));
    } catch (err) {
      return res.send(internals.emptyPNG);
    }
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/session/raw/:nodeName/:id
   *
   * Retrieve raw packets for a session given the session id and node name.
   * @name /session/raw/:nodeName/:id
   * @param {string} type=src - Whether to retrieve the src (source) or dst (destination) raw packets. Defaults to src.
   * @returns {string} The source or destination packet text.
   */
  static async getRawPackets (req, res) {
    ArkimeUtil.noCache(req, res, 'application/vnd.tcpdump.pcap');

    try {
      const { packets } = await SessionAPIs.processSessionIdAndDecode(req.params.id, 10000);

      for (let i = (req.query.type !== 'dst' ? 0 : 1); i < packets.length; i += 2) {
        res.write(packets[i].data);
      }

      res.end();
    } catch (err) {
      return res.send('Error');
    }
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/sessions/bodyhash/:hash
   *
   * Retrieve a file given a hash of that file.
   * @name /sessions/bodyhash/:hash
   * @param {SessionsQuery} See_List - This API supports a common set of parameters documented in the SessionsQuery section
   * @returns {file} file - The file that matches the hash
   */
  static getBodyHash (req, res) {
    let hash = null;
    let nodeName = null;
    let sessionID = null;

    BuildQuery.build(req, (bsqErr, query, indices) => {
      if (bsqErr) {
        res.status(400);
        console.log('ERROR - Build session query: ', ArkimeUtil.sanitizeStr(bsqErr));
        return res.end('Session Query Error');
      }

      query.size = 1;
      query.sort = { lastPacket: { order: 'desc' } };
      query._source = false;
      query.fields = ['node'];

      if (Config.debug) {
        console.log(`/api/sessions/bodyhash/%s ${indices} query`, ArkimeUtil.sanitizeStr(req.params.hash), JSON.stringify(query, null, 2));
      }

      Db.searchSessions(indices, query, {}, async (err, sessions) => {
        if (err) {
          console.log(`ERROR - ${req.method} /api/sessions/bodyhash/%s`, ArkimeUtil.sanitizeStr(req.params.hash), util.inspect(err, false, 50));
          res.status(400);
          res.type('text/plain').end(err);
        } else if (sessions.error) {
          console.log(`ERROR - ${req.method} /api/sessions/bodyhash/%s`, ArkimeUtil.sanitizeStr(req.params.hash), util.inspect(sessions.error, false, 50));
          res.status(400);
          res.type('text/plain').end(sessions.error);
        } else {
          if (Config.debug) {
            console.log('/api/sessions/bodyhash/%s result', ArkimeUtil.sanitizeStr(req.params.hash), util.inspect(sessions, false, 50));
          }

          if (sessions.hits.hits.length > 0) {
            nodeName = sessions.hits.hits[0].fields.node;
            sessionID = Db.session2Sid(sessions.hits.hits[0]);
            hash = req.params.hash;

            if (await ViewerUtils.isLocalView(nodeName)) {
              // get file from the local disk
              SessionAPIs.#localGetItemByHash(nodeName, sessionID, hash, (err, item) => {
                if (err) {
                  res.status(400);
                  return res.type('text/plain').end(SessionAPIs.#itemByHashErrorMsg(req, err));
                } else if (item) {
                  ArkimeUtil.noCache(req, res, 'application/force-download');
                  res.setHeader('content-disposition', contentDisposition(item.bodyName + '.pellet'));
                  return res.end(item.data);
                } else {
                  res.status(400);
                  return res.end('No Match');
                }
              });
            } else {
              // get file from the remote disk
              if (!ViewerUtils.isSafeSegment(nodeName) || !ViewerUtils.isSafeSegment(sessionID)) {
                res.status(400);
                return res.end('Bad session');
              }
              const preq = Object.assign({}, req);
              preq.params.nodeName = nodeName;
              preq.params.id = sessionID;
              preq.params.hash = hash;
              preq.url = `/api/session/${nodeName}/${sessionID}/bodyhash/${encodeURIComponent(hash)}`;
              return ViewerUtils.proxyRequest(preq, res);
            }
          } else {
            res.status(400);
            res.end('No Match Found');
          }
        }
      });
    });
  }

  // --------------------------------------------------------------------------
  /**
   * @ignore
   * POST - /api/sessions/decodings
   *
   * Retrieve decodings.
   * @name /sessions/decodings
   */
  static getDecodings (req, res) {
    res.json(decode.settings());
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/session/:nodeName/:id/bodyhash/:hash
   *
   * Retrieve a file from a specific node given a hash of that file.
   * @name /session/:nodeName/:id/bodyhash/:hash
   * @param {SessionsQuery} See_List - This API supports a common set of parameters documented in the SessionsQuery section
   * @returns {file} file - The file that matches the hash
   */
  static getBodyHashFromNode (req, res) {
    SessionAPIs.#localGetItemByHash(req.params.nodeName, req.params.id, req.params.hash, (err, item) => {
      if (err) {
        res.status(400);
        return res.type('text/plain').end(SessionAPIs.#itemByHashErrorMsg(req, err));
      } else if (item) {
        ArkimeUtil.noCache(req, res, 'application/force-download');
        res.setHeader('content-disposition', contentDisposition(item.bodyName + '.pellet'));
        return res.end(item.data);
      } else {
        res.status(400);
        return res.end('No Match');
      }
    });
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/delete
   *
   * Delete SPI and/or scrub PCAP data (remove permission required).
   * @name /delete
   * @param {string} ids - Comma separated list of sessions to delete
   * @param {SessionsQuery} See_List - This API supports a common set of parameters documented in the SessionsQuery section
   * @param {string} removeSpi=false - Whether to remove the SPI data.
   * @param {string} removePcap=true - Whether to remove the PCAP data.
   * @returns {boolean} success - Whether the operation was successful
   * @returns {string} text - The success/error message to (optionally) display to the user
   */
  static deleteData (req, res) {
    if (req.query.removeSpi !== 'true' && req.query.removePcap !== 'true') {
      return res.serverError(403, `You can't delete nothing`, 'api.sessions.cantDeleteNothing');
    }

    let whatToRemove;
    if (req.query.removeSpi === 'true' && req.query.removePcap === 'true') {
      whatToRemove = 'all';
    } else if (req.query.removeSpi === 'true') {
      whatToRemove = 'spi';
    } else {
      whatToRemove = 'pcap';
    }

    if (!req.body.ids && !req.query.expression) {
      return res.serverError(403, `Error: Missing expression. An expression is required so you don't delete everything.`, 'api.sessions.missingDeleteExpression');
    }

    function sendResult(total) {
      Db.refresh('sessions*');
      let text;
      let i18n;
      if (whatToRemove === 'all') {
        text = `Deletion PCAP and SPI of ${total} sessions complete. Give OpenSearch/Elasticsearch 60 seconds to complete SPI deletion.`;
        i18n = 'api.sessions.deleteAllComplete';
      } else if (whatToRemove === 'spi') {
        text = `Deletion SPI of ${total} sessions complete. Give OpenSearch/Elasticsearch 60 seconds to complete SPI deletion.`;
        i18n = 'api.sessions.deleteSpiComplete';
      } else {
        text = `Scrubbing PCAP of ${total} sessions complete`;
        i18n = 'api.sessions.scrubComplete';
      }
      res.end(JSON.stringify({ success: true, text, i18n, i18nParams: { count: total } }));
    }

    if (req.body.ids) {
      const ids = ViewerUtils.queryValueToArray(req.body.ids);
      SessionAPIs.sessionsListFromIds(req, ids, ['node'], async (err, list) => {
        if (list) {
          await SessionAPIs.#scrubList(req, res, whatToRemove, list);
        }
        sendResult(list ? list.length : 0);
      });
    } else if (req.query.expression) {
      // runs to the end like on ES, a client that goes away doesn't leave it part done
      Db.outsideRequest(() => SessionAPIs.#sessionsListFromQueryChunky(req, res, ['node'], null,
        async (err, list) => {
          await SessionAPIs.#scrubList(req, res, whatToRemove, list);
        }, (err, count) => {
          sendResult(count);
        }));
    }
  }

  // --------------------------------------------------------------------------
  /**
   * @ignore
   * GET - /api/session/:nodeName/:id/scrub/:what
   *
   * Scrubs/deletes a session's PCAP on the node that holds it.
   * s2s only, used by SessionAPIs.#scrubList when the session isn't local.
   * @name /session/:nodeName/:id/scrub/:what
   */
  static async scrubSessionOnNode (req, res) {
    if (!['all', 'spi', 'pcap'].includes(req.params.what)) {
      return res.serverError(403, 'Bad scrub type', 'api.sessions.badScrubType');
    }

    try {
      await SessionAPIs.#pcapScrub(req, res, req.params.id, req.params.what);
      return res.send({ success: true });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/session/%s/%s/scrub/%s`, ArkimeUtil.sanitizeStr(req.params.nodeName), ArkimeUtil.sanitizeStr(req.params.id), ArkimeUtil.sanitizeStr(req.params.what), util.inspect(err, false, 50));
      return res.serverError(500, 'Error scrubbing session', 'api.sessions.scrubFailed');
    }
  }

  // --------------------------------------------------------------------------
  /**
   * @ignore
   * GET - /api/session/:nodeName/:id/send
   *
   * Sends a session to a node.
   * @name /session/:nodeName/:id/send
   */
  static sendSessionToNode (req, res) {
    ArkimeUtil.noCache(req, res);
    res.statusCode = 200;

    const cluster = req.query.remoteCluster;

    if (!ArkimeUtil.isString(req.query.saveId)) { return res.serverError(200, 'Missing saveId', 'api.sessions.missingSaveId'); }
    if (!ArkimeUtil.isString(cluster)) { return res.serverError(200, 'Missing cluster', 'api.sessions.missingCluster'); }
    if (!internals.remoteClusters || !internals.remoteClusters[cluster]) { return res.serverError(200, 'Unknown cluster', 'api.sessions.unknownCluster'); }
    if (req.query.tags !== undefined && !ArkimeUtil.isString(req.query.tags, 0)) { return res.serverError(200, 'When present tags must be a string', 'api.sessions.tagsMustBeString'); }

    const options = {
      user: req.user,
      cluster,
      id: req.params.id,
      saveId: req.query.saveId,
      tags: req.query.tags,
      nodeName: req.params.nodeName
    };

    internals.sendSessionQueue.push(options, () => {
      res.end();
    });
  }

  // --------------------------------------------------------------------------
  /**
   * @ignore
   * POST - /api/sessions/:nodeName/send
   *
   * Sends sessions to a node.
   * @name /sessions/:nodeName/send
   * @param {SessionsQuery} See_List - This API supports a common set of parameters documented in the SessionsQuery section
   * @param {string} ids - Comma separated list of session ids.
   * @param {string} tags - Comma separated list of tags to tag the sent sessions with.
   * @param {string} cluster - The name of the Arkime cluster to send the sessions.
   * @param {string} saveId - The sessionId to use on the remote side.
   */
  static sendSessionsToNode (req, res) {
    ArkimeUtil.noCache(req, res);
    res.statusCode = 200;

    const cluster = req.query.remoteCluster;

    if (!ArkimeUtil.isString(req.query.saveId)) { return res.serverError(200, 'Missing saveId', 'api.sessions.missingSaveId'); }
    if (!ArkimeUtil.isString(cluster)) { return res.serverError(200, 'Missing cluster', 'api.sessions.missingCluster'); }
    if (!internals.remoteClusters || !internals.remoteClusters[cluster]) { return res.serverError(200, 'Unknown cluster', 'api.sessions.unknownCluster'); }
    if (req.body.tags !== undefined && !ArkimeUtil.isString(req.body.tags, 0)) { return res.serverError(200, 'When present tags must be a string', 'api.sessions.tagsMustBeString'); }
    if (req.body.ids === undefined) { return res.serverError(200, 'Missing ids', 'api.sessions.missingIds'); }

    let count = 0;
    const ids = ViewerUtils.queryValueToArray(req.body.ids);
    for (const id of ids) {
      const options = {
        user: req.user,
        cluster,
        id,
        saveId: req.query.saveId,
        tags: req.body.tags,
        nodeName: req.params.nodeName
      };

      count++;
      internals.sendSessionQueue.push(options, () => {
        count--;
        if (count === 0) {
          return res.end();
        }
      });
    }
  }

  // --------------------------------------------------------------------------
  /**
   * @ignore
   * POST - /api/sessions/send
   *
   * Sends sessions.
   * @name /sessions/send
   * @param {string} ids - Comma separated list of session ids.
   * @param {SessionsQuery} See_List - This API supports a common set of parameters documented in the SessionsQuery section
   */
  static sendSessions (req, res) {
    const cluster = req.body.remoteCluster;

    if (!ArkimeUtil.isString(cluster)) { return res.serverError(200, 'Missing cluster', 'api.sessions.missingCluster'); }
    if (!internals.remoteClusters || !internals.remoteClusters[cluster]) { return res.serverError(200, 'Unknown cluster', 'api.sessions.unknownCluster'); }
    if (req.body.tags !== undefined && !ArkimeUtil.isString(req.body.tags, 0)) { return res.serverError(200, 'When present tags must be a string', 'api.sessions.tagsMustBeString'); }

    function sendResult(total) {
      return res.end(JSON.stringify({
        success: true,
        text: 'Sending of ' + total + ' sessions complete',
        i18n: 'api.sessions.sendComplete',
        i18nParams: { count: total }
      }));
    }

    if (req.body.ids) {
      const ids = ViewerUtils.queryValueToArray(req.body.ids);

      SessionAPIs.sessionsListFromIds(req, ids, ['node'], async (err, list) => {
        if (list) {
          await SessionAPIs.#sendSessionsList(req, res, list);
        }
        sendResult(list ? list.length : 0);
      });
    } else {
      // runs to the end like on ES, a client that goes away doesn't leave it part done
      Db.outsideRequest(() => SessionAPIs.#sessionsListFromQueryChunky(req, res, ['node'], null,
        async (err, list) => {
          await SessionAPIs.#sendSessionsList(req, res, list);
        }, (err, count) => {
          sendResult(count);
        }));
    }
  }

  // --------------------------------------------------------------------------
  /**
   * @ignore
   * POST - /api/sessions/receive
   *
   * Receive sessions.
   * @name /sessions/receive
   * @param {string} saveId - The sessionId to save the session.
   */
  // A Map, so a saveId like toString can't find an inherited builtin
  static #saveIds = new Map();
  static receiveSession (req, res) {
    if (!ArkimeUtil.isString(req.query.saveId)) { return res.serverError(200, 'Missing saveId', 'api.sessions.missingSaveId'); }

    req.query.saveId = req.query.saveId.replace(/[^-a-zA-Z0-9_]/g, '');

    if (req.query.saveId.length === 0 || ArkimeUtil.isPP(req.query.saveId)) { return res.serverError(200, 'Bad saveId', 'api.sessions.badSaveId'); }

    let saveId = SessionAPIs.#saveIds.get(req.query.saveId);
    if (!saveId) {
      saveId = { start: 0 };
      SessionAPIs.#saveIds.set(req.query.saveId, saveId);
    }

    let sessionlen = -1;
    let filelen = -1;
    let written = 0;
    let session = null;
    let buffer;
    let file;
    let writeHeader;
    let ended = false;
    let creatingFile = false;
    let savedNoPcap;

    async function makeFilename (cb) {
      if (saveId.filename) {
        return cb(saveId.filename);
      }

      // Just keep calling ourselves every 100 ms until we have a filename
      if (saveId.inProgress) {
        return setTimeout(makeFilename, 100, cb);
      }

      saveId.inProgress = 1;
      try {
        const seq = await Db.getSequenceNumber('fn-' + Config.nodeName());

        const filename = Config.get('pcapDir', '/opt/arkime/raw') + '/' + Config.nodeName() + '-' + seq + '-' + req.query.saveId + '.pcap';
        saveId.seq = seq;
        const options = { num: saveId.seq, name: filename, first: session.firstPacket, node: Config.nodeName(), filesize: -1, locked: 1 };

        await Db.putFile(Config.nodeName() + '-' + saveId.seq, options);

        cb(filename);
        saveId.filename = filename; // Don't set the saveId.filename until after the first request completes
      } catch (err) {
        console.log(`ERROR - ${req.method} /api/sessions/receive ${saveId}`, util.inspect(err, false, 50));
        saveId.inProgress = 0;
        req.resume();
        if (!res.headersSent) { res.send({ success: false, text: 'Error creating pcap', i18n: 'api.sessions.errorCreatingPcap' }); }
      }
    }

    async function saveSession () {
      const id = session.id;
      delete session.id;
      try {
        await Db.indexNow(Db.sid2Index(id), Db.sid2Id(id), session);
        return true;
      } catch (err) {
        console.log(`ERROR - ${req.method} /api/sessions/receive`, util.inspect(err, false, 50));
        return false;
      }
    }

    function chunkWrite (chunk) {
      // Write full chunk if first packet and writeHeader or not first packet
      if (writeHeader || written !== 0) {
        writeHeader = false;
        file.write(chunk);
      } else {
        file.write(chunk.slice(24));
      }
      written += chunk.length; // Pretend we wrote it all
    }

    req.on('data', (chunk) => {
      // Already answered, an error making the file, nothing more to do
      if (res.headersSent) { return; }

      // If the file is open, just write the current chunk
      if (file) {
        return chunkWrite(chunk);
      }

      // If no file is open, then save the current chunk to the end of the buffer.
      if (!buffer) {
        buffer = chunk;
      } else {
        buffer = Buffer.concat([buffer, chunk]);
      }

      // Found the lengths
      if (sessionlen === -1 && (buffer.length >= 12)) {
        sessionlen = buffer.readUInt32BE(0);
        filelen = buffer.readUInt32BE(8);
        buffer = buffer.slice(12);
      }

      // If we know the session len and haven't read the session
      if (sessionlen !== -1 && !session && buffer.length >= sessionlen) {
        try {
          session = JSON.parse(buffer.toString('utf8', 0, sessionlen));
        } catch (e) {
          console.log('ERROR - could not parse session data in receiveSession', e);
          return req.destroy();
        }
        session.srcNode = session.node; // Save original node
        session.node = Config.nodeName();
        buffer = buffer.slice(sessionlen);

        if (filelen > 0) {
          req.pause();

          creatingFile = true;
          makeFilename((filename) => {
            req.resume();
            session.packetPos[0] = -saveId.seq;
            session.fileId = [saveId.seq];

            if (saveId.start === 0) {
              file = fs.createWriteStream(filename, { flags: 'w' });
            } else {
              file = fs.createWriteStream(filename, { start: saveId.start, flags: 'r+' });
            }
            // Without a listener a write error would exit the viewer
            file.on('error', (err) => {
              console.log('ERROR - receiveSession writing', filename, err);
              // Start a new file for the next chunk instead of failing to reopen this one forever
              if (SessionAPIs.#saveIds.get(req.query.saveId) === saveId) {
                SessionAPIs.#saveIds.delete(req.query.saveId);
              }
            });
            writeHeader = saveId.start === 0;

            // Adjust packet location based on where we start writing
            if (saveId.start > 0) {
              for (let p = 1; p < session.packetPos.length; p++) {
                session.packetPos[p] += (saveId.start - 24);
              }
            }

            // Filelen always includes header, if we don't write header subtract it
            saveId.start += filelen;
            if (!writeHeader) {
              saveId.start -= 24;
            }

            // Still more data in buffer, start of pcap
            if (buffer.length > 0) {
              chunkWrite(buffer);
            }

            // A small body can end before the file was ready
            if (ended) { finish(); }
          });
        } else {
          savedNoPcap = saveSession();
        }
      }
    });

    // Only index the session once its packets are on disk, and tell the sender if they aren't
    async function finish () {
      if (res.headersSent) { return; }
      if (!file) {
        return res.send({ success: savedNoPcap ? await savedNoPcap : true });
      }
      file.end(async (err) => {
        if (err) {
          return res.send({ success: false, text: 'Error writing pcap', i18n: 'api.sessions.errorWritingPcap' });
        }
        return res.send({ success: await saveSession() });
      });
    }

    req.on('end', (chunk) => {
      ended = true;
      // makeFilename is still running, its callback will finish
      if (creatingFile && !file) { return; }
      finish();
    });
  }
}

module.exports = SessionAPIs;
