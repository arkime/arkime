/******************************************************************************/
/* apiHunts.js -- api calls for hunts tab
 *
 * Copyright Yahoo Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const Config = require('./config.js');
const Db = require('./db.js');
const async = require('async');
const RE2 = require('re2');
const util = require('util');
const ipaddr = require('ipaddr.js');
const Pcap = require('./pcap.js');
const ArkimeUtil = require('../common/arkimeUtil');
const Notifier = require('../common/notifier');
const User = require('../common/user');
const internals = require('./internals');
const ViewerUtils = require('./viewerUtils');
const SessionAPIs = require('./apiSessions');
const CronAPIs = require('./apiCrons');
const ArkimeConfig = require('../common/arkimeConfig');
const BuildQuery = require('./buildQuery');
const { QueryError } = require('./arkimeparser.js');
const DetectionAPIs = require('./apiDetections');
const DetectionWriter = require('./detectionWriter');

let huntThrottleMs;
ArkimeConfig.loaded(() => {
  huntThrottleMs = Config.get('huntThrottleMs', 0);
});

// The live hunt settings, read when used so a config reload takes effect
function liveConfig () {
  return {
    max: Config.getInt('huntLiveMax', 20),
    maxPerUser: Config.getInt('huntLiveMaxPerUser', 5),
    minInterval: Config.getInt('huntLiveMinInterval', 1),
    maxSessions: Config.getInt('huntLiveMaxSessions', 10000),
    maxMinutes: Config.getInt('huntLiveMaxMinutes', 10),
    maxBehindHours: Config.getInt('huntLiveMaxBehindHours', 24)
  };
}

class HuntAPIs {
  // --------------------------------------------------------------------------
  static #runningHuntJob;
  static #publicSortFields = new Set(['created', 'name', 'status', 'size', 'started', 'lastUpdated', 'lastPacketTime', 'totalSessions', 'searchedSessions', 'matchedSessions']);
  // All a hunt shows someone who can't see it, an allow list so a field added later isn't shown by default
  static #publicFields = [...HuntAPIs.#publicSortFields, 'removed', 'unrunnable', 'live', 'interval', 'caughtUp'];
  static #statuses = ['queued', 'paused', 'running', 'waiting'];
  // The live hunt that last gave up its turn, so another queued hunt goes next
  static #yielded;
  // Live hunt match notices, at most one every 10 minutes per hunt
  static #liveNotified = new Map();
  static isHuntJobRunning () {
    return HuntAPIs.#runningHuntJob !== undefined;
  }

  // --------------------------------------------------------------------------
  // HELPERS
  // --------------------------------------------------------------------------
  static #packetSearch (packet, options) {
    let found = false;

    switch (options.searchType) {
    case 'asciicase':
      if (packet.toString().includes(options.search)) {
        found = true;
      }
      break;
    case 'ascii':
      if (packet.toString().toLowerCase().includes(options.search.toLowerCase())) {
        found = true;
      }
      break;
    case 'regex':
      if (options.regex && packet.toString().match(options.regex)) {
        found = true;
      }
      break;
    case 'hex':
      if (packet.toString('hex').includes(options.search)) {
        found = true;
      }
      break;
    case 'hexregex':
      if (options.regex && packet.toString('hex').match(options.regex)) {
        found = true;
      }
      break;
    default:
      console.log('ERROR - packetSearch: Invalid hunt search type.');
    }

    return found;
  }

  // --------------------------------------------------------------------------
  static async #sessionHunt (sessionId, options, cb) {
    if (options.type === 'reassembled') {
      try {
        const { packets } = await SessionAPIs.processSessionIdAndDecode(sessionId, options.size || 10000);
        let i = 0;
        let increment = 1;
        const len = packets.length;

        if (options.src && !options.dst) {
          increment = 2;
        } else if (options.dst && !options.src) {
          i = 1;
          increment = 2;
        }

        for (i; i < len; i += increment) {
          if (HuntAPIs.#packetSearch(packets[i].data, options)) { return cb(null, true); }
        }
      } catch (err) {
      }
      return cb(null, false);
    } else if (options.type === 'raw') {
      const packets = [];
      SessionAPIs.processSessionId(sessionId, false, null, (pcap, buffer, processSessionIdCb, i) => {
        if (options.src === options.dst) {
          // strip the 16 byte pcap record header, only packet data should be searched
          packets.push(buffer.slice(16));
        } else {
          // A packet that can't be decoded is still searched, it just has no side
          const packet = {};
          try {
            pcap.decode(buffer, packet);
          } catch (e) {
            delete packet.ip;
          }
          packet.data = buffer.slice(16);
          packets.push(packet);
        }
        processSessionIdCb(null);
      }, (err, session) => {
        if (err) {
          return cb(null, false);
        }

        const len = packets.length;
        if (options.src === options.dst) {
          // If search both src/dst don't need to check key
          for (let i = 0; i < len; i++) {
            if (HuntAPIs.#packetSearch(packets[i], options)) { return cb(null, true); }
          }
        } else {
          // If searching src OR dst (not both) need to check key
          const skey = Pcap.keyFromSession(session);
          const srcIp = session.source?.ip ? ipaddr.parse(session.source.ip).toString() : undefined;
          const dstIp = session.destination?.ip ? ipaddr.parse(session.destination.ip).toString() : undefined;
          for (let i = 0; i < len; i++) {
            let isSrc, isDst;
            if (!packets[i].ip) {
              isSrc = isDst = true;
            } else if (packets[i].ip.frag) {
              // An ip fragment has no ports, the raw search is still per packet so go by ip. The
              // outer fragment of a tunnel has neither of the session's ips, it could be either side.
              const addr = ipaddr.parse(packets[i].ip.addr1).toString();
              isSrc = addr === srcIp || addr !== dstIp;
              isDst = addr === dstIp || addr !== srcIp;
            } else {
              isSrc = Pcap.key(packets[i]) === skey;
              isDst = !isSrc;
            }
            if ((options.src && isSrc) || (options.dst && isDst)) {
              if (HuntAPIs.#packetSearch(packets[i].data, options)) { return cb(null, true); }
            }
          }
        }
        return cb(null, false);
      },
      options.size || 10000, 10);
    }
  }

  // --------------------------------------------------------------------------
  static async #updateHuntInfo (huntId, hunt) {
    await Db.updateHunt(huntId, {
      status: hunt.status,
      matchedSessions: hunt.matchedSessions,
      searchedSessions: hunt.searchedSessions,
      totalSessions: hunt.totalSessions,
      lastPacketTime: hunt.lastPacketTime,
      lastUpdated: hunt.lastUpdated,
      errors: hunt.errors,
      unrunnable: hunt.unrunnable,
      failedSessionIds: hunt.failedSessionIds,
      caughtUp: hunt.caughtUp
    });
  }

  // --------------------------------------------------------------------------
  static async #pauseHuntJobWithError (huntId, hunt, error, node) {
    // the error is from a run that was already stopped
    if (!HuntAPIs.#isRunning(hunt)) { return 'paused'; }

    let errorMsg = `${hunt.name} (${huntId}) hunt ERROR: ${error.value}.`;
    if (node) {
      errorMsg += ` On ${node} node`;
      error.node = node;
    }

    if (Config.debug) {
      console.log('HUNT - pauseHuntJobWithError', errorMsg);
    }

    error.time = Math.floor(Date.now() / 1000);

    hunt.status = 'paused';

    if (error.unrunnable) {
      delete error.unrunnable;
      hunt.unrunnable = true;
    }

    if (!hunt.errors) {
      hunt.errors = [error];
    } else {
      hunt.errors.push(error);
    }

    // Update DB
    try {
      await HuntAPIs.#updateHuntInfo(huntId, hunt);
      if (Config.debug) {
        console.log('HUNT - pauseHuntJobWithError - cleared running');
      }
      HuntAPIs.#runEnded(hunt);
      HuntAPIs.processHuntJobs();
    } catch (err) {
      console.log('ERROR - pauseHuntJobWithError - could not update hunt with errors:', util.inspect(err, false, 50));
    }

    // Send notifier alert if configured
    if (hunt.notifier) {
      const message = `
*${ArkimeUtil.safeStr(hunt.name)}* hunt job paused with error: *${ArkimeUtil.safeStr(error.value)}*
*${hunt.matchedSessions}* matched sessions out of *${hunt.searchedSessions}* searched sessions.
${Config.arkimeWebURL()}hunt
      `;

      Notifier.issueAlerts(hunt.notifier, message);
    }
  }

  // --------------------------------------------------------------------------
  // Each run of a hunt has its own hunt object. One that was paused, deleted or played again while it was still
  // going isn't the running one anymore, it has to stop and leave the hunt to the new run.
  static #isRunning (hunt) {
    return HuntAPIs.#runningHuntJob === hunt;
  }

  static #runEnded (hunt) {
    if (HuntAPIs.#isRunning(hunt)) { HuntAPIs.#runningHuntJob = undefined; }
  }

  // --------------------------------------------------------------------------
  static async #updateHuntStats (hunt, huntId, session, searchedSessions) {
    if (!HuntAPIs.#isRunning(hunt)) { return 'paused'; }

    // Configurable throttle for testing hunt progress in dev environments
    if (huntThrottleMs > 0) {
      await ArkimeUtil.yield(huntThrottleMs);
    }

    // update the hunt with number of matchedSessions and searchedSessions
    // and the date of the last packet of the last searched session
    const lastPacketTime = DetectionWriter.toMs(session.lastPacket) ?? session.lastPacket;
    const now = Math.floor(Date.now() / 1000);

    if ((now - hunt.lastUpdated) >= 2) { // only update every 2 seconds
      // Claim the slot before awaiting: every node's sessions run at once and
      // would all pass the check above, then collide updating the hunt doc
      hunt.lastUpdated = now;
      try {
        const huntDoc = await Db.getHunt(huntId);

        if (!huntDoc) { return 'undefined'; }
        if (!HuntAPIs.#isRunning(hunt)) { return 'paused'; }

        hunt.status = huntDoc.status;
        hunt.searchedSessions = searchedSessions || hunt.searchedSessions;
        // Retried sessions are older than where the hunt got to
        if (!hunt.retrying) { hunt.lastPacketTime = lastPacketTime; }
        hunt.errors = huntDoc.errors;

        await HuntAPIs.#updateHuntInfo(huntId, hunt);

        if (hunt.status === 'paused' || hunt.status === 'finished') {
          return 'paused';
        } else {
          return null;
        }
      } catch (err) {
        const errorText = `Error finding hunt: ${hunt.name} (${huntId}): ${err}`;
        HuntAPIs.#pauseHuntJobWithError(huntId, hunt, { value: errorText });
        return { success: false, text: errorText };
      }
    } else {
      return null;
    }
  }

  // --------------------------------------------------------------------------
  static async #updateSessionWithHunt (session, sessionId, hunt, huntId) {
    try {
      await Db.addHuntToSession(Db.sid2Index(sessionId), Db.sid2Id(sessionId), huntId, hunt.name);
    } catch (err) {
      console.log('ERROR - updateSessionWithHunt - could not add hunt info to session:', session, util.inspect(err, false, 50));
    }
  }

  // --------------------------------------------------------------------------
  static async #raiseDetection (hunt, huntId, sessionId, session) {
    if (!hunt.raising) { return; }
    await DetectionAPIs.raise({
      kind: 'hunt',
      sourceId: huntId,
      source: hunt,
      definition: { expression: hunt.query?.expression ?? '', search: hunt.search, searchType: hunt.searchType, type: hunt.type, src: hunt.src, dst: hunt.dst },
      evidence: { search: hunt.search, searchType: hunt.searchType, src: !!hunt.src, dst: !!hunt.dst },
      hits: [{ sessionId, session }]
    });
  }

  // --------------------------------------------------------------------------
  static #buildHuntOptions (huntId, hunt) {
    const options = {
      src: hunt.src,
      dst: hunt.dst,
      size: hunt.size,
      type: hunt.type,
      search: hunt.search,
      searchType: hunt.searchType
    };

    if (hunt.searchType === 'regex' || hunt.searchType === 'hexregex') {
      try {
        options.regex = new RE2(hunt.search);
      } catch (e) {
        HuntAPIs.#pauseHuntJobWithError(huntId, hunt, {
          value: `Fatal Error: Regex parse error. Fix this issue with your regex and create a new hunt: ${e}`,
          unrunnable: true
        });
      }
    }

    return options;
  }

  // --------------------------------------------------------------------------
  // if we couldn't retrieve the session, skip it but add it to failedSessionIds
  // so that we can go back and search for it at the end of the hunt
  static async #continueHuntSkipSession (hunt, huntId, session, sessionId, searchedSessions) {
    if (!HuntAPIs.#isRunning(hunt)) { return 'paused'; }

    if (!hunt.failedSessionIds) {
      hunt.failedSessionIds = [sessionId];
    } else {
      // pause the hunt if there are more than 10k failed sessions
      if (hunt.failedSessionIds.length > 10000) {
        return HuntAPIs.#pauseHuntJobWithError(huntId, hunt, {
          value: 'Error hunting: Too many sessions are unreachable. Please contact your administrator.'
        });
      }
      // make sure the session id is not already in the array
      // if it's not the first pass and a node is still down, this could be a duplicate
      if (!hunt.failedSessionIds.includes(sessionId)) {
        hunt.failedSessionIds.push(sessionId);
      }
    }

    return HuntAPIs.#updateHuntStats(hunt, huntId, session, searchedSessions);
  }

  // --------------------------------------------------------------------------
  static async #updateHuntStatus (req, res, huntStatus, successText, errorText, successI18n, errorI18n) {
    try {
      const hunt = await Db.getHunt(req.params.id, req.query.cluster);
      // playing a hunt that is already going would start it again
      if (huntStatus === 'queued' && (hunt.status === 'running' || hunt.status === 'queued')) {
        return res.serverError(403, 'This hunt is already running or queued.', 'api.hunts.alreadyRunning');
      }

      // if hunt is finished, don't allow pause
      if (hunt.status === 'finished' && huntStatus === 'paused') {
        return res.serverError(403, 'You cannot pause a completed hunt.', 'api.hunts.cannotPauseCompleted');
      }

      // stop the running hunt job if this is it, and let no other start until the new status is saved
      const wasRunning = HuntAPIs.#runningHuntJob?.id === req.params.id;
      if (wasRunning) { HuntAPIs.#runningHuntJob = true; }

      try {
        const fields = { status: huntStatus };
        // A live hunt that fell behind gets to catch up before it is checked again
        if (huntStatus === 'queued' && hunt.live) { fields.caughtUp = 0; }
        try {
          await Db.updateHunt(req.params.id, fields, req.query.cluster);
        } finally {
          if (wasRunning) { HuntAPIs.#runningHuntJob = undefined; }
        }
        res.json({ success: true, text: successText, i18n: successI18n });
        HuntAPIs.processHuntJobs();
      } catch (err) {
        console.log('ERROR - updateHuntStatus -', errorText, util.inspect(err, false, 50));
        return res.serverError(500, errorText, errorI18n);
      }
    } catch (err) {
      console.log('ERROR - updateHuntStatus -', errorText, util.inspect(err, false, 50));
      return res.serverError(500, errorText, errorI18n);
    }
  }

  // --------------------------------------------------------------------------
  // if there are failed sessions, go through them one by one and do a packet search
  // if there are no failed sessions left at the end then the hunt is done
  // if there are still failed sessions, but some sessions were searched during the last pass, try again
  // if there are still failed sessions, but no new sessions could be searched, pause the job with an error
  static #huntFailedSessions (hunt, huntId, options, searchedSessions, user) {
    if (!hunt.failedSessionIds || !hunt.failedSessionIds.length) { return; }

    let changesSearchingFailedSessions = false;

    options.searchingFailedSessions = true;
    hunt.retrying = true;
    // copy the failed session ids so we can remove them from the hunt
    // but still loop through them iteratively
    const failedSessions = JSON.parse(JSON.stringify(hunt.failedSessionIds));
    // we don't need to search the db for session, we just need to search each session in failedSessionIds
    async.forEachLimit(failedSessions, 3, (sessionId, cb) => {
      const fields = ['node', 'huntName', 'huntId', 'lastPacket', 'fileId', ...(hunt.raising ? DetectionWriter.SESSION_FIELDS : [])];
      Db.getSession(sessionId, { arkime_unflatten: true, _source: false, fields }, async (err, session) => {
        if (err) {
          // session is undefined on error, pass a stub so #updateHuntStats doesn't throw
          const result = await HuntAPIs.#continueHuntSkipSession(hunt, huntId, {}, sessionId, searchedSessions);
          return cb(result);
        }

        session = session.fields;

        const huntRemotePath = `/api/hunt/${session.node}/${huntId}/remote/${sessionId}`;

        if (Config.debug > 1) {
          console.log('HUNT - failed remote', huntRemotePath);
        }
        ViewerUtils.makeRequest(session.node, huntRemotePath, user, async (err, response) => {
          if (Config.debug > 1) {
            console.log('HUNT - failed remote response', huntRemotePath, err, response);
          }
          if (err) {
            const updateResult = await HuntAPIs.#continueHuntSkipSession(hunt, huntId, session, sessionId, searchedSessions);
            return cb(updateResult);
          }

          let json;
          try {
            json = JSON.parse(response);
            if (!ArkimeUtil.isPlainObject(json)) { throw new Error('not an object'); }
          } catch (e) {
            console.log('ERROR - huntFailedSessions - could not parse response from', huntRemotePath, ArkimeUtil.sanitizeLine(response.slice(0, 200)));
            const updateResult = await HuntAPIs.#continueHuntSkipSession(hunt, huntId, session, sessionId, searchedSessions);
            return cb(updateResult);
          }

          if (json.error) {
            console.log(`ERROR - huntFailedSessions - hunting on remote viewer: ${huntRemotePath}`, util.inspect(json.error, false, 50));
            const updateResult = await HuntAPIs.#continueHuntSkipSession(hunt, huntId, session, sessionId, searchedSessions);
            return cb(updateResult);
          }

          // remove from failedSessionIds if it was found
          hunt.failedSessionIds = hunt.failedSessionIds.filter(id => id !== sessionId);
          // there were changes to this hunt; we're making progress
          changesSearchingFailedSessions = true;

          if (json.matched) {
            hunt.matchedSessions++;
            await HuntAPIs.#raiseDetection(hunt, huntId, sessionId, session);
          }
          const result = await HuntAPIs.#updateHuntStats(hunt, huntId, session, searchedSessions);
          return cb(result);
        });
      });
    }, (err) => { // done running a pass of the failed sessions
      delete hunt.retrying;
      if (!HuntAPIs.#isRunning(hunt)) { return; }
      async function continueProcess () {
        try {
          await HuntAPIs.#updateHuntInfo(huntId, hunt);
          if (Config.debug) {
            console.log('HUNT - huntFailedSessions - cleared running');
          }
          HuntAPIs.#runEnded(hunt);
          HuntAPIs.processHuntJobs(); // start new hunt
        } catch (err) {
          console.log(`ERROR - huntFailedSessions - could not update hunt (${huntId})`, util.inspect(err, false, 50));
        }
      }

      if (hunt.live) {
        // A live hunt tries what's left again after its next pass
        options.searchingFailedSessions = false;
        return HuntAPIs.#liveCaughtUp(hunt, huntId).then(continueProcess);
      } else if (hunt.failedSessionIds && hunt.failedSessionIds.length === 0) {
        options.searchingFailedSessions = false; // no longer searching failed sessions
        // we had failed sessions but we're done searching through them
        // so we're completely done with this hunt (initial search and failed sessions)
        hunt.status = 'finished';

        if (hunt.notifier) {
          const message = `
*${ArkimeUtil.safeStr(hunt.name)}* hunt job finished:
*${hunt.matchedSessions}* matched sessions out of *${hunt.searchedSessions}* searched sessions.
${Config.arkimeWebURL()}sessions?expression=huntId==${huntId}&stopTime=${hunt.query.stopTime}&startTime=${hunt.query.startTime}
          `;
          Notifier.issueAlerts(hunt.notifier, message);
          continueProcess();
        } else {
          return continueProcess();
        }
      } else if (hunt.failedSessionIds && hunt.failedSessionIds.length > 0 && changesSearchingFailedSessions) {
        // there are still failed sessions, but there were also changes,
        // so keep going
        return continueProcess();
      } else if (!changesSearchingFailedSessions) {
        options.searchingFailedSessions = false; // no longer searching failed sessions
        // there were no changes, we're still struggling to connect to one or
        // more remote nodes, so error out
        return HuntAPIs.#pauseHuntJobWithError(huntId, hunt, {
          value: 'Error hunting previously unreachable sessions. There is likely a node down. Please contact your administrator.'
        });
      }
    });
  }

  // --------------------------------------------------------------------------
  // Actually do the search against ES and process the results.
  static #runHuntJob (huntId, hunt, query, user) {
    const options = HuntAPIs.#buildHuntOptions(huntId, hunt);
    let searchedSessions;

    const turnStart = Date.now();
    let turnSessions = 0;
    let searchedThrough; // the latest lastPacket this turn searched, ms

    // look for failed sessions if we're done searching sessions normally
    if (!hunt.live && !options.searchingFailedSessions && hunt.searchedSessions === hunt.totalSessions && hunt.failedSessionIds && hunt.failedSessionIds.length) {
      options.searchingFailedSessions = true;
      return HuntAPIs.#huntFailedSessions(hunt, huntId, options, searchedSessions, user);
    }

    Db.searchSessions(Db.getSessionIndices(true), query, { scroll: internals.esScrollTimeout }, function getMoreUntilDone (err, result) {
      if (!HuntAPIs.#isRunning(hunt)) {
        if (result?._scroll_id) { Db.clearScroll({ body: { scroll_id: result._scroll_id } }); }
        return;
      }
      if (err || result.error) {
        HuntAPIs.#pauseHuntJobWithError(huntId, hunt, { value: `Hunt error searching sessions: ${err}` });
        return;
      }

      const hits = result.hits.hits;
      if (searchedSessions === undefined) {
        searchedSessions = hunt.searchedSessions || 0;
        // if the session query results length is not equal to the total sessions that the hunt
        // job is searching, update the hunt total sessions so that the percent works correctly
        if (!options.searchingFailedSessions && hunt.totalSessions !== (result.hits.total + searchedSessions)) {
          hunt.totalSessions = result.hits.total + searchedSessions;
        }
      }

      // A live hunt's turn is capped so other hunts get to run. It goes back in the queue starting at this batch,
      // only when that's a clean time boundary: every searched session is before it, so none is searched twice
      if (hunt.live && hits.length) {
        const cfg = liveConfig();
        const first = DetectionWriter.toMs(hits[0]._source?.lastPacket);
        if ((turnSessions >= cfg.maxSessions || Date.now() - turnStart >= cfg.maxMinutes * 60000) &&
            first !== undefined && (searchedThrough === undefined || first > searchedThrough)) {
          return HuntAPIs.#liveYield(huntId, hunt, result, searchedSessions, first);
        }
        searchedThrough = DetectionWriter.toMs(hits.at(-1)._source?.lastPacket) ?? searchedThrough;
      }

      // Gather all the hits by node, sensors write node
      const hitsByNode = Object.create(null);
      for (const hit of hits) {
        (hitsByNode[hit._source.node] ??= []).push(hit);
      }

      // Run all nodes in parallel, with 2 hits per node at once
      async.forEach(hitsByNode, (nodehits, nodeCb) => {
        async.forEachLimit(nodehits, 2, (hit, cb) => {
          searchedSessions++;
          turnSessions++;
          const session = hit._source;
          const sessionId = Db.session2Sid(hit);
          const node = session.node;

          // There are no files, this is a fake session, don't hunt it
          if (session.fileId === undefined || session.fileId.length === 0) {
            return HuntAPIs.#updateHuntStats(hunt, huntId, session, searchedSessions).then(statsResult => cb(statsResult));
          }

          ViewerUtils.isLocalView(node, () => {
            HuntAPIs.#sessionHunt(sessionId, options, async (err, matched) => {
              if (err) {
                return HuntAPIs.#pauseHuntJobWithError(huntId, hunt, { value: `Hunt error searching session (${sessionId}): ${err}` }, node);
              }

              if (matched) {
                hunt.matchedSessions++;
                await HuntAPIs.#updateSessionWithHunt(session, sessionId, hunt, huntId);
                await HuntAPIs.#raiseDetection(hunt, huntId, sessionId, session);
              }

              const statsResult = await HuntAPIs.#updateHuntStats(hunt, huntId, session, searchedSessions);
              cb(statsResult);
            });
          }, () => { // Check Remotely
            const huntRemotePath = `/api/hunt/${node}/${huntId}/remote/${sessionId}`;

            if (Config.debug > 1) {
              console.log('HUNT - remote', huntRemotePath);
            }
            ViewerUtils.makeRequest(node, huntRemotePath, user, async (err, response) => {
              if (Config.debug > 1) {
                console.log('HUNT - remote response', huntRemotePath, err, response);
              }
              if (err) {
                const skipResult = await HuntAPIs.#continueHuntSkipSession(hunt, huntId, session, sessionId, searchedSessions);
                return cb(skipResult);
              }
              let json;
              try {
                json = JSON.parse(response);
                if (!ArkimeUtil.isPlainObject(json)) { throw new Error('not an object'); }
              } catch (e) {
                console.log('ERROR - runHuntJob - could not parse response from', huntRemotePath, ArkimeUtil.sanitizeLine(response.slice(0, 200)));
                const skipResult = await HuntAPIs.#continueHuntSkipSession(hunt, huntId, session, sessionId, searchedSessions);
                return cb(skipResult);
              }
              if (json.error) {
                console.log(`ERROR - runHuntJob - hunting on remote viewer: ${huntRemotePath}`, util.inspect(json.error, false, 50));
                return HuntAPIs.#pauseHuntJobWithError(huntId, hunt, { value: `Error hunting on remote viewer: ${json.error}` }, node);
              }
              if (json.matched) {
                hunt.matchedSessions++;
                await HuntAPIs.#raiseDetection(hunt, huntId, sessionId, session);
              }
              const statsResult = await HuntAPIs.#updateHuntStats(hunt, huntId, session, searchedSessions);
              return cb(statsResult);
            });
          });
        }, nodeCb);
      }, async (err) => { // done running this section of hunt job
        // Some kind of error, stop now
        if (err === 'paused' || err === 'undefined') {
          if (result && result._scroll_id) {
            Db.clearScroll({ body: { scroll_id: result._scroll_id } });
          }
          if (Config.debug) {
            console.log('HUNT - runHuntJob - cleared running', huntId, hunt.name);
          }
          HuntAPIs.#runEnded(hunt);
          return;
        }

        // There might be more, issue another scroll
        if (result.hits.hits.length !== 0) {
          try {
            const { body: results } = await Db.scroll({
              body: { scroll_id: result._scroll_id }, scroll: internals.esScrollTimeout
            });
            return getMoreUntilDone(null, results);
          } catch (err) {
            console.log('ERROR - runHuntJob - issuing scroll for hunt job', util.inspect(err, false, 50));
            return getMoreUntilDone(err, {});
          }
        }

        Db.clearScroll({ body: { scroll_id: result._scroll_id } });

        if (!HuntAPIs.#isRunning(hunt)) { return; }

        hunt.searchedSessions = hunt.totalSessions;

        // A live hunt has caught up, it retries the sessions it couldn't reach then waits for its interval
        if (hunt.live) {
          hunt.lastPacketTime = hunt.passEnd ?? hunt.lastPacketTime;
          if (hunt.failedSessionIds?.length) {
            return HuntAPIs.#huntFailedSessions(hunt, huntId, options, searchedSessions, user);
          }
          await HuntAPIs.#liveCaughtUp(hunt, huntId);
          try {
            await HuntAPIs.#updateHuntInfo(huntId, hunt);
          } catch (err) {
            console.log(`ERROR - runHuntJob - updating hunt (${huntId})`, util.inspect(err, false, 50));
          }
          HuntAPIs.#runEnded(hunt);
          await Db.refresh('sessions*');
          HuntAPIs.processHuntJobs();
          return;
        }

        async function continueProcess () {
          try {
            await HuntAPIs.#updateHuntInfo(huntId, hunt);
          } catch (err) {
            console.log(`ERROR - runHuntJob - updating hunt (${huntId})`, util.inspect(err, false, 50));
          }

          HuntAPIs.#runEnded(hunt);
          if (Config.debug) {
            console.log('HUNT - runHuntJob - cleared running', huntId, hunt.name);
          }
          await Db.refresh('sessions*');
          HuntAPIs.processHuntJobs(); // start new hunt or go back over failedSessionIds
        }

        // the hunt is not actually finished, need to go through the failed session ids
        if (hunt.failedSessionIds && hunt.failedSessionIds.length) {
          return continueProcess();
        }

        // We are totally done with this hunt
        hunt.status = 'finished';

        if (hunt.notifier) {
          const message = `
*${ArkimeUtil.safeStr(hunt.name)}* hunt job finished:
*${hunt.matchedSessions}* matched sessions out of *${hunt.searchedSessions}* searched sessions.
${Config.arkimeWebURL()}sessions?expression=huntId==${huntId}&stopTime=${hunt.query.stopTime}&startTime=${hunt.query.startTime}
          `;

          Notifier.issueAlerts(hunt.notifier, message);
        }

        return continueProcess();
      });
    });
  }

  // --------------------------------------------------------------------------
  // Build the sessions query a hunt searches, as the hunt's user
  static async #buildHuntQuery (hunt, user) {
    // A live hunt searches up to what's had time to be written, like periodic queries
    let stopMs = hunt.live ? HuntAPIs.#liveEnd() * 1000 : hunt.query.stopTime * 1000;
    const startMs = hunt.lastPacketTime || hunt.query.startTime * 1000;

    // buildPromise only checks the default window, the hunt's own window replaces it below
    const timeLimit = user.getTimeLimit();
    // A running live hunt further behind than its user's time limit catches up one time limit a pass
    hunt.passShort = !!(hunt.live && hunt.id && timeLimit && stopMs - startMs > timeLimit * 3600000);
    if (hunt.passShort) {
      stopMs = startMs + timeLimit * 3600000;
    } else if (timeLimit && ((hunt.live ? stopMs - startMs : (hunt.query.stopTime - hunt.query.startTime) * 1000) / 3600000) > timeLimit) {
      throw new QueryError(`User time limit (${timeLimit} hours) exceeded`, 'timeLimit', { hours: timeLimit });
    }
    hunt.passEnd = stopMs;

    const fakeReq = {
      user,
      query: {
        from: 0,
        size: 100, // only fetch 100 items at a time
        _source: ['_id', 'node'],
        order: 'lastPacket:asc'
      }
    };

    if (hunt.query.expression) {
      fakeReq.query.expression = hunt.query.expression;
    }

    if (hunt.query.view) {
      fakeReq.query.view = hunt.query.view;
    }

    const { query } = await BuildQuery.buildPromise(fakeReq);

    await BuildQuery.lookupQueryItems(query.query.bool.filter);
    query.query.bool.filter[0] = {
      range: {
        lastPacket: {
          gte: startMs,
          lt: stopMs
        }
      }
    };

    return query;
  }

  // --------------------------------------------------------------------------
  static async #liveYield (huntId, hunt, result, searchedSessions, resumeAt) {
    Db.clearScroll({ body: { scroll_id: result._scroll_id } });
    hunt.status = 'queued';
    hunt.lastUpdated = Math.floor(Date.now() / 1000);
    hunt.searchedSessions = searchedSessions;
    hunt.lastPacketTime = resumeAt;
    try {
      await HuntAPIs.#updateHuntInfo(huntId, hunt);
    } catch (err) {
      console.log(`ERROR - runHuntJob - updating hunt (${huntId})`, util.inspect(err, false, 50));
    }
    HuntAPIs.#yielded = huntId;
    HuntAPIs.#runEnded(hunt);
    HuntAPIs.processHuntJobs();
  }

  // --------------------------------------------------------------------------
  static #liveEnd () {
    return Math.floor(Date.now() / 1000) - internals.cronTimeout;
  }

  // --------------------------------------------------------------------------
  // A live hunt reached the end of what's been written, it waits for its interval
  static async #liveCaughtUp (hunt, huntId) {
    if (hunt.passShort) {
      hunt.status = 'queued';
      hunt.lastUpdated = Math.floor(Date.now() / 1000);
      HuntAPIs.#yielded = huntId;
      return;
    }
    hunt.status = 'waiting';
    hunt.caughtUp = Math.floor(Date.now() / 1000);
    hunt.lastUpdated = hunt.caughtUp;

    if (!hunt.notifier) { return; }
    const last = HuntAPIs.#liveNotified.get(huntId) ?? { time: 0, matched: hunt.matchedSessions };
    const newMatches = hunt.matchedSessions - last.matched;
    if (newMatches > 0 && Date.now() - last.time >= 10 * 60 * 1000) {
      HuntAPIs.#liveNotified.set(huntId, { time: Date.now(), matched: hunt.matchedSessions });
      const message = `
*${ArkimeUtil.safeStr(hunt.name)}* recurring hunt:
*${newMatches} new* matches, *${hunt.matchedSessions}* matched sessions out of *${hunt.searchedSessions}* searched sessions.
${Config.arkimeWebURL()}sessions?expression=huntId==${huntId}&startTime=${hunt.query.startTime}&stopTime=${hunt.caughtUp}
      `;
      Notifier.issueAlerts(hunt.notifier, message);
    } else if (!HuntAPIs.#liveNotified.has(huntId)) {
      HuntAPIs.#liveNotified.set(huntId, last);
    }
  }

  // --------------------------------------------------------------------------
  // Do the house keeping before actually running the hunt job
  static async #processHuntJob (hunt) {
    HuntAPIs.#runningHuntJob = hunt;

    const now = Math.floor(Date.now() / 1000);

    hunt.lastUpdated = now;
    if (!hunt.started) { hunt.started = now; }

    try {
      await HuntAPIs.#updateHuntInfo(hunt.id, hunt);
    } catch (err) {
      HuntAPIs.#pauseHuntJobWithError(hunt.id, hunt, { value: `Error starting hunt job: ${err}` });
      return;
    }

    // Configurable throttle for testing hunt status transitions in dev environments
    if (huntThrottleMs > 0) {
      await ArkimeUtil.yield(huntThrottleMs);
    }

    let user;
    try {
      user = await ViewerUtils.getUserCacheIncAnon(hunt.userId);
    } catch (err) {
      HuntAPIs.#pauseHuntJobWithError(hunt.id, hunt, { value: err });
      return;
    }
    if (!user) {
      HuntAPIs.#pauseHuntJobWithError(hunt.id, hunt, { value: `User ${hunt.userId} doesn't exist` });
      return;
    }
    if (!user.enabled) {
      HuntAPIs.#pauseHuntJobWithError(hunt.id, hunt, { value: `User ${hunt.userId} is not enabled` });
      return;
    }

    delete hunt.raising;
    if (hunt.detection?.enabled) {
      if (!await DetectionAPIs.raiseSupported()) {
        HuntAPIs.#pauseHuntJobWithError(hunt.id, hunt, { value: `Raising detections needs database version ${DetectionWriter.DB_VERSION}, run 'db/db.pl <host:port> upgrade'` });
        return;
      }
      if (!DetectionAPIs.canRaise(user)) {
        HuntAPIs.#pauseHuntJobWithError(hunt.id, hunt, { value: `User ${hunt.userId} can no longer raise detections (detectionsCreateRoles)` });
        return;
      }
      hunt.raising = true;
    }

    if (hunt.live && hunt.caughtUp && hunt.lastPacketTime &&
        HuntAPIs.#liveEnd() * 1000 - hunt.lastPacketTime > liveConfig().maxBehindHours * 3600000) {
      HuntAPIs.#pauseHuntJobWithError(hunt.id, hunt, { value: `Recurring hunt fell more than ${liveConfig().maxBehindHours} hours behind, narrow its search or play it to catch up` });
      return;
    }

    try {
      const query = await HuntAPIs.#buildHuntQuery(hunt, user);

      query._source = ['lastPacket', 'node', 'huntId', 'huntName', 'fileId', ...(hunt.raising ? DetectionWriter.SESSION_FIELDS : [])];

      if (Config.debug > 2) {
        console.log('HUNT -', hunt.name, hunt.userId, '- start:', new Date(hunt.lastPacketTime || hunt.query.startTime * 1000), 'stop:', new Date(hunt.query.stopTime * 1000));
      }

      if (!HuntAPIs.#isRunning(hunt)) { return; }

      // do sessions query
      HuntAPIs.#runHuntJob(hunt.id, hunt, query, user);
    } catch (err) {
      HuntAPIs.#pauseHuntJobWithError(hunt.id, hunt, {
        value: `Fatal Error: ${err?.message ?? err}. Fix your search and create a new hunt.`,
        unrunnable: true
      });
    }
  }

  // --------------------------------------------------------------------------
  // Kick off the process of running a hunt job. It runs outside any request that started it, and so does every
  // job it chains to, so a client going away can't stop it.
  static processHuntJobs () {
    return Db.asApp(() => HuntAPIs.#processHuntJobs());
  }

  static async #processHuntJobs () {
    if (!CronAPIs.isPrimaryViewer()) {
      return;
    }

    if (HuntAPIs.#runningHuntJob) {
      if (Config.debug) {
        console.log('HUNT - processing hunt jobs already', HuntAPIs.#runningHuntJob?.name);
      }
      return;
    }
    HuntAPIs.#runningHuntJob = true;

    if (Config.debug) {
      console.log('HUNT - processing hunt jobs');
    }

    try {
      const { data: hunts } = await Db.searchHunts({
        where: { status: { $in: HuntAPIs.#statuses } },
        sort: { created: 'asc' },
        size: 10000
      });

      const active = new Set(hunts.map(h => h.id));
      for (const id of HuntAPIs.#liveNotified.keys()) {
        if (!active.has(id)) { HuntAPIs.#liveNotified.delete(id); }
      }

      // A waiting live hunt goes back in the queue once its interval has passed
      const now = Math.floor(Date.now() / 1000);
      for (const hit of hunts) {
        const hunt = hit.doc;
        if (hunt.status !== 'waiting') { continue; }
        const interval = Math.max(hunt.interval || 5, liveConfig().minInterval);
        if (now - (hunt.caughtUp || 0) >= interval * 60) {
          hunt.status = 'queued';
          try {
            await Db.updateHunt(hit.id, { status: 'queued' });
          } catch (err) {
            console.log('ERROR - processHuntJobs - queueing live hunt', hit.id, util.inspect(err, false, 50));
          }
        }
      }

      // The live hunt that just gave up its turn goes after the other queued hunts
      const yielded = HuntAPIs.#yielded;
      HuntAPIs.#yielded = undefined;
      if (yielded && hunts.some(h => h.doc.status === 'queued' && h.id !== yielded)) {
        const i = hunts.findIndex(h => h.id === yielded);
        if (i >= 0) { hunts.push(...hunts.splice(i, 1)); }
      }

      for (const hit of hunts) {
        const hunt = hit.doc;
        hunt.id = hit.id;

        if (hunt.status === 'running') {
          // nothing is running, so restart the abandoned or incomplete hunt
          Db.asJob('hunt', hunt.userId, () => HuntAPIs.#processHuntJob(hunt));
          return;
        } else if (hunt.status === 'queued') { // get the first queued hunt
          hunt.status = 'running'; // update the hunt job
          Db.asJob('hunt', hunt.userId, () => HuntAPIs.#processHuntJob(hunt));
          return;
        }
      }

      // Made to the end without starting a job
      HuntAPIs.#runningHuntJob = undefined;
    } catch (err) {
      console.log('ERROR - processHuntJobs - fetching hunt jobs', util.inspect(err, false, 50));
      if (HuntAPIs.#runningHuntJob === true) { HuntAPIs.#runningHuntJob = undefined; }
    }
  }

  // --------------------------------------------------------------------------
  // APIs
  // --------------------------------------------------------------------------
  /**
   * A packet search job that allows users to search within session packets for text.
   * @typedef Hunt
   * @type {object}
   * @param {SessionsQuery} See_List - This API supports a common set of parameters documented in the SessionsQuery section
   * @property {string} userId - The ID of the user that created the hunt.
   * @property {string} status - The status of the hunt. Options include:
     queued - The hunt is queued to search packets once the currently running hunt has finished.
     running - The hunt is currently searching packets.
     paused - The hunt is paused, either by a user or by error.
     finished - The hunt has searched all requested sessions.
   * @property {string} name - The name of the hunt (not unique).
   * @property {number} size - The number of packets to search within each session.
   * @property {string} search - The search text to search for within packets.
   * @property {string} searchType - What type of search the text is. Options include:
     ascii - search for case insensitive ascii text.
     asciicase - search for case sensitive ascii text.
     hex - search for hex text.
     regex - search for text using <a href="https://github.com/google/re2/wiki/Syntax">safe regex</a>.
     hexregex - search for text using <a href="https://github.com/google/re2/wiki/Syntax">safe hex regex</a>.
   * @property {boolean} src - Whether to search the source packets. Must search src or dst or both.
   * @property {boolean} dst - Whether to search the destination packets. Must search src or dst or both.
   * @property {string} type - Whether to search raw or reassembled packets.
   * @property {number} matchedSessions - How many sessions contain packets that match the search text.
   * @property {number} searchedSessions - How many sessions have had their packets searched.
   * @property {number} totalSessions - The number of sessions to search.
   * @property {number} lastPacketTime - The date of the last packet of the last searched session. Used to query for the next chunk of sessions to search. Format is milliseconds since Unix EPOCH.
   * @property {number} created - The time that the hunt was created. Format is seconds since Unix EPOCH.
   * @property {number} lastUpdated - The time that the hunt was last updated in the DB. Used to only update every 2 seconds. Format is seconds since Unix EPOCH.
   * @property {number} started - The time that the hunt was started (put into running state). Format is seconds since Unix EPOCH.
   * @property {array} errors - The list of errors that a hunt encountered. A hunt error includes:
     value - The error text to display to the user.
     time - The time the error was encountered.
     node - The Arkime node that the hunt was searching sessions for when the error occurred.
   * @property {string} notifier - The optional notifier name to fire when there is an error, or there are matches (every 10 minutes), or when the hunt is complete.
   * @property {boolean} unrunnable - Whether an error has rendered the hunt unrunnable.
   * @property {array} failedSessionIds - The list of sessions that have failed to be searched. Used to run the search against them again once the rest of the hunt is complete.
   * @property {array} users - The list of users to be added to the hunt so they can view the results.
   * @property {boolean} removed - Whether the hunt name and ID fields have been removed from the matched sessions.
   */

  // --------------------------------------------------------------------------
  /**
   * POST - /api/hunt
   *
   * Creates a new hunt.
   * @name /hunt
   * @param {SessionsQuery} See_List - This API supports a common set of parameters documented in the SessionsQuery section
   * @param {number} totalSessions - The number of sessions to search.
   * @param {string} name - The name of the hunt (not unique).
   * @param {number} size - The number of packets to search within each session.
   * @param {boolean} src - Whether to search the source packets. Must search src or dst or both.
   * @param {boolean} dst - Whether to search the destination packets. Must search src or dst or both.
   * @param {string} type - Whether to search raw or reassembled packets.
   * @param {string} search - The search text to search for within packets.
   * @param {string} searchType - What type of search the text is. Options include:
     ascii - search for case insensitive ascii text.
     asciicase - search for case sensitive ascii text.
     hex - search for hex text.
     regex - search for text using <a href="https://github.com/google/re2/wiki/Syntax">safe regex</a>.
     hexregex - search for text using <a href="https://github.com/google/re2/wiki/Syntax">safe hex regex</a>.
   * @param {string[]} notifier - An array of notifier IDs to alert when there is an error or when the hunt is complete.
   * @param {string} users - The comma separated list of users to be added to the hunt so they can view the results.
   * @returns {boolean} success - Whether the creation of the hunt was successful.
   * @returns {Hunt} hunt - The newly created hunt object.
   * @returns {array} invalidUsers - The list of users that could not be added to the hunt because they were invalid or nonexistent.
   */
  static async createHunt (req, res) {
    const live = req.body.live === true || req.body.live === 'true';
    // make sure all the necessary data is included in the post body
    if (!live && !req.body.totalSessions) { return res.serverError(403, 'This hunt does not apply to any sessions', 'api.hunts.noSessions'); }
    if (!ArkimeUtil.isString(req.body.name)) { return res.serverError(403, 'Missing hunt name', 'api.hunts.missingName'); }
    // An array or non-integer size used to wedge the hunt worker in reassembly
    if (req.body.size === undefined || req.body.size === '') { return res.serverError(403, 'Missing max number of packets to examine per session', 'api.hunts.missingSize'); }
    const size = (typeof req.body.size === 'number' || (ArkimeUtil.isString(req.body.size) && /^\d+$/.test(req.body.size))) ? Number(req.body.size) : NaN;
    if (!Number.isSafeInteger(size) || size < 1) { return res.serverError(403, 'Invalid max number of packets to examine per session', 'api.hunts.invalidSize'); }
    if (!ArkimeUtil.isString(req.body.search)) { return res.serverError(403, 'Missing packet search text', 'api.hunts.missingSearch'); }
    if (!req.body.src && !req.body.dst) {
      return res.serverError(403, 'The hunt must search source or destination packets (or both)', 'api.hunts.missingSrcOrDst');
    }
    if (!req.body.query) { return res.serverError(403, 'Missing query', 'api.hunts.missingQuery'); }
    // replayed into Db.getViewByIdOrName, which only looks up a string
    if (req.body.query.view !== undefined && !ArkimeUtil.isString(req.body.query.view, 0)) {
      return res.serverError(403, 'View must be a string', 'api.hunts.viewMustBeString');
    }
    // Number() alone would accept "", null, false and [] as 0
    const toSeconds = (v) => (typeof v === 'number' || (typeof v === 'string' && /^-?\d+$/.test(v))) ? Number(v) : NaN;
    const startTime = toSeconds(req.body.query.startTime);
    const stopTime = toSeconds(req.body.query.stopTime);
    if (req.body.query.startTime === undefined || req.body.query.stopTime === undefined ||
        !Number.isFinite(startTime) || !Number.isFinite(stopTime) || stopTime < startTime) {
      return res.serverError(403, 'Missing fully formed query (must include start time and stop time)', 'api.hunts.missingFullQuery');
    }

    const searchTypes = ['ascii', 'asciicase', 'hex', 'regex', 'hexregex'];
    if (!ArkimeUtil.isString(req.body.searchType)) {
      return res.serverError(403, 'Missing packet search text type', 'api.hunts.missingSearchType');
    } else if (searchTypes.indexOf(req.body.searchType) === -1) {
      return res.serverError(403, 'Improper packet search text type. Must be "ascii", "asciicase", "hex", "hexregex", or "regex"', 'api.hunts.improperSearchType');
    }

    if (!ArkimeUtil.isString(req.body.type)) {
      return res.serverError(403, 'Missing packet search type (raw or reassembled packets)', 'api.hunts.missingPacketType');
    } else if (req.body.type !== 'raw' && req.body.type !== 'reassembled') {
      return res.serverError(403, 'Improper packet search type. Must be "raw" or "reassembled"', 'api.hunts.improperPacketType');
    }

    const limit = req.user.hasRole('arkimeAdmin') ? Config.get('huntAdminLimit', 10000000) : Config.get('huntLimit', 1000000);
    if (parseInt(req.body.totalSessions) > limit) {
      return res.serverError(403, `This hunt applies to too many sessions. Narrow down your session search to less than ${limit} first.`, 'api.hunts.tooManySessions', { limit });
    }

    if (req.body.roles !== undefined && !ArkimeUtil.isStringArray(req.body.roles)) {
      return res.serverError(403, 'Roles field must be an array of strings', 'api.hunts.rolesMustBeArray');
    }

    if (req.body.notifier === '') {
      delete req.body.notifier;
    }

    if (req.body.notifier !== undefined && !ArkimeUtil.isStringArray(req.body.notifier)) {
      return res.serverError(403, 'Notifier field must be an array of strings', 'api.hunts.notifierMustBeArray');
    }

    if (!await Notifier.canUseNotifiers(req.user, req.body.notifier)) {
      return res.serverError(403, "You don't have access to one or more of these notifiers", 'api.hunts.notifierNotAllowed');
    }

    if (req.body.users !== undefined && !ArkimeUtil.isString(req.body.users, 0)) {
      return res.serverError(403, 'Users field must be a string', 'api.hunts.usersMustBeString');
    }

    if (req.body.description !== undefined && !ArkimeUtil.isString(req.body.description, 0)) {
      return res.serverError(403, 'Description must be a string', 'api.hunts.descriptionMustBeString');
    }

    let interval;
    if (live) {
      const cfg = liveConfig();
      if (!ArkimeUtil.isString(req.body.query.expression) || !req.body.query.expression.trim()) {
        return res.serverError(403, 'A recurring hunt needs a search expression', 'api.hunts.liveNeedsExpression');
      }
      interval = req.body.interval === undefined || req.body.interval === '' ? 5 : Number(req.body.interval);
      if (!Number.isInteger(interval) || interval < cfg.minInterval || interval > 1440) {
        return res.serverError(403, `A recurring hunt's interval must be ${cfg.minInterval} to 1440 minutes`, 'api.hunts.liveBadInterval', { min: cfg.minInterval });
      }
      try {
        const { data } = await Db.searchHunts({ where: { $and: [{ live: true }, { status: { $in: HuntAPIs.#statuses } }] }, size: 10000 }, req.query.cluster);
        if (data.length >= cfg.max) {
          return res.serverError(403, `There can only be ${cfg.max} recurring hunts`, 'api.hunts.liveTooMany', { max: cfg.max });
        }
        if (data.filter(h => h.doc.userId === req.user.userId).length >= cfg.maxPerUser) {
          return res.serverError(403, `You can only have ${cfg.maxPerUser} recurring hunts`, 'api.hunts.liveTooManyForUser', { max: cfg.maxPerUser });
        }
      } catch (err) {
        console.log(`ERROR - ${req.method} /api/hunt live count`, util.inspect(err, false, 50));
        return res.serverError(500, 'Error creating hunt', 'api.hunts.errorCreating');
      }
    }

    const detection = await DetectionAPIs.raiseSettings(req, res);
    if (detection === false) { return; }
    if (live && !(await DetectionAPIs.liveSupported())) {
      return res.serverError(503, `Recurring hunts need database version ${DetectionWriter.DB_VERSION}, run 'db/db.pl <host:port> upgrade'`, 'api.hunts.liveNeedsUpgrade', { version: DetectionWriter.DB_VERSION });
    }

    const now = Math.floor(Date.now() / 1000);

    req.body.name = req.body.name.replace(/[^-a-zA-Z0-9_: ]/g, '');

    const hunt = {
      name: req.body.name,
      size,
      search: req.body.search,
      searchType: req.body.searchType,
      type: req.body.type,
      src: req.body.src,
      dst: req.body.dst,
      totalSessions: req.body.totalSessions,
      created: now,
      status: 'queued', // always starts as queued
      userId: req.user.userId,
      matchedSessions: 0, // start with no matches
      searchedSessions: 0, // start with no sessions searched
      query: { // only use the necessary query items
        expression: req.body.query.expression,
        startTime,
        stopTime,
        view: req.body.query.view
      },
      description: req.body.description,
      roles: req.body.roles
    };
    if (live) {
      hunt.live = true;
      hunt.interval = interval;
    }
    if (detection) { hunt.detection = detection; }

    // Convert notifier array to comma-separated string for storage
    if (ArkimeUtil.isStringArray(req.body.notifier)) {
      hunt.notifier = [...new Set(req.body.notifier)].join(',');
    }

    let query;
    try {
      query = await HuntAPIs.#buildHuntQuery(hunt, req.user);
      delete hunt.passEnd;
      delete hunt.passShort;
    } catch (err) {
      return res.serverError(400, err?.message ?? String(err), err?.i18n, err?.i18nParams);
    }

    try {
      query.size = 0;
      query.track_total_hits = true;
      delete query.sort;
      const result = await Db.searchSessions(Db.getSessionIndices(true), query, ViewerUtils.addCluster(req.query.cluster));
      hunt.totalSessions = result.hits.total;
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/hunt count`, util.inspect(err, false, 50));
      return res.serverError(500, 'Error creating hunt', 'api.hunts.errorCreating');
    }

    if (hunt.totalSessions > limit) {
      return res.serverError(403, `This hunt applies to too many sessions. Narrow down your session search to less than ${limit} first.`, 'api.hunts.tooManySessions', { limit });
    }

    const response = { success: true, hunt };

    if (req.body.users && req.body.users.length) {
      try {
        const reqUsers = ArkimeUtil.commaOrNewlineStringToArray(req.body.users);
        const users = await User.validateUserIds(reqUsers);
        hunt.users = users.validUsers;
        // dedupe the array of users
        hunt.users = [...new Set(hunt.users)];
        response.invalidUsers = users.invalidUsers;
      } catch (err) {
        return res.serverError(500, 'Unable to validate user IDs provided', 'api.hunts.unableToValidateUsers');
      }
    }

    try {
      hunt.id = await Db.createHunt(hunt, req.query.cluster);
      await HuntAPIs.processHuntJobs();
      return res.json(response);
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/hunt`, util.inspect(err, false, 50));
      return res.serverError(500, 'Error creating hunt', 'api.hunts.errorCreating');
    }
  }

  // --------------------------------------------------------------------------
  /**
   * GET - /api/hunts
   *
   * Retrieves a list of hunts.
   * @name /hunts
   * @param {string} searchTerm - The search text to search hunt results for.
   * @param {number} length=10000 - The number of items to return. Defaults to 10000.
   * @param {number} start=0 - The entry to start at. Defaults to 0
   * @param {string} sortField=created - The field to sort the hunt results by. Defaults to "created".
   * @param {string} desc=false - Whether to sort the results in descending order. Default is ascending.
   * @param {string} history=false - Whether to return only finished hunts. Default is to return queued, paused, and running hunts.
   * @returns {Hunt} runningJob - If there is a hunt running, returns the currently running hunt object.
   * @returns {Hunt[]} data - The list of hunts (either finished or queued/paused/running).
   * @returns {number} recordsTotal - The total number of hunts Arkime has.
   * @returns {number} recordsFiltered - The number of hunts returned in this result.
   */
  static getHunts (req, res) {
    // Non-admins get some hunts with search and userId blanked, so they can't sort or search on those
    const isAdmin = req.user.hasRole('arkimeAdmin');
    const sortOk = isAdmin ? /^[A-Za-z_][A-Za-z0-9_.]*$/.test(req.query.sortField ?? '') : HuntAPIs.#publicSortFields.has(req.query.sortField);
    const sortField = sortOk ? req.query.sortField : 'created';
    const params = {
      sort: { [sortField]: req.query.desc === 'true' ? 'desc' : 'asc' },
      from: parseInt(req.query.start) || 0,
      size: Math.min(Math.max(parseInt(req.query.length) || 10000, 0), 10000)
    };

    const and = [];
    if (req.query.history) { // only get finished jobs
      and.push({ status: 'finished' });
      if (ArkimeUtil.isString(req.query.searchTerm)) { // apply search term across whitelisted fields only
        and.push({ $or: (isAdmin ? ['name', 'userId'] : ['name']).map(field => ({ [field]: { $contains: req.query.searchTerm } })) });
      }
    } else { // get queued, paused, running jobs
      params.from = 0;
      params.size = 1000;
      if (req.query.all === undefined) {
        and.push({ status: { $in: HuntAPIs.#statuses } });
      }
    }
    params.where = { $and: and };

    if (Config.debug) {
      console.log('Hunt query:', JSON.stringify(params, null, 2));
    }

    Promise.all([
      Db.searchHunts(params, req.query.cluster),
      Db.countHunts(null, req.query.cluster),
      Db.getQueriesNode()
    ]).then(([hunts, total, nodeInfo]) => {
      let runningJob;

      const results = { total: hunts.total, results: [] };
      for (let i = 0, ilen = hunts.data.length; i < ilen; i++) {
        const hit = hunts.data[i];
        let hunt = hit.doc;
        hunt.id = hit.id;
        hunt.index = hit.index;
        hunt.users = hunt.users || [];

        // Convert comma-separated notifier string to array for client
        if (ArkimeUtil.isString(hunt.notifier)) {
          hunt.notifier = hunt.notifier.split(',');
        }

        // only the public fields for users who don't have access to that hunt
        // if the user is not an admin and didn't create the hunt and isn't part of the user's list
        if (!isAdmin && req.user.userId !== hunt.userId && !hunt.users.includes(req.user.userId)) {
          if (!hunt.roles || !hunt.roles.length || !req.user.hasRole(hunt.roles)) {
            const shown = { id: '', userId: '', search: '', searchType: '', users: [] };
            for (const field of HuntAPIs.#publicFields) {
              if (hunt[field] !== undefined) { shown[field] = hunt[field]; }
            }
            hunt = shown;
          }
        }

        // don't add the running job to the queue
        if (hunt.status === 'running' && (!CronAPIs.isPrimaryViewer() || HuntAPIs.#runningHuntJob)) {
          runningJob = hunt;
          if (req.query.all !== undefined) {
            continue;
          }
        }
        results.results.push(hunt);
      }

      res.send({
        recordsTotal: total,
        recordsFiltered: results.total,
        data: results.results,
        runningJob,
        nodeInfo
      });
    }).catch(err => {
      console.log(`ERROR - ${req.method} /api/hunts`, util.inspect(err, false, 50));
      return res.serverError(500, 'Error retrieving hunts', 'api.hunts.retrieveFailed');
    });
  }

  // --------------------------------------------------------------------------
  /**
   * DELETE - /api/hunt/:id
   *
   * Delete a hunt.
   * @name /hunt/:id
   * @returns {boolean} success - Whether the delete hunt operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async deleteHunt (req, res) {
    // Make sure we are not deleting the currently running hunt job
    if (HuntAPIs.#runningHuntJob && HuntAPIs.#runningHuntJob?.id === req.params.id) {
      return res.serverError(500, 'Can not delete running hunt, cancel first', 'api.hunts.cannotDeleteRunning');
    }

    try {
      await Db.deleteHunt(req.params.id, req.query.cluster);
      return res.json({
        success: true,
        text: 'Deleted hunt successfully',
        i18n: 'api.hunts.deleted'
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/hunt/%s`, ArkimeUtil.sanitizeStr(req.params.id), util.inspect(err, false, 50));
      return res.serverError(500, 'Error deleting hunt', 'api.hunts.errorDeleting');
    }
  }

  // --------------------------------------------------------------------------
  /**
   * PUT - /api/hunt/:id/cancel
   *
   * Cancel a hunt. Finishes the hunt and puts it into the hunt history.
   * @name /hunt/:id/cancel
   * @returns {boolean} success - Whether the cancel hunt operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async cancelHunt (req, res) {
    try {
      const hunt = await Db.getHunt(req.params.id, req.query.cluster);

      const error = { // save that the user canceled the hunt
        time: Math.floor(Date.now() / 1000),
        value: `${req.user.userId} canceled hunt.`
      };

      if (!hunt.errors) {
        hunt.errors = [error];
      } else {
        hunt.errors.push(error);
      }

      await Db.updateHunt(req.params.id, { status: 'finished', errors: hunt.errors }, req.query.cluster);

      // Make sure we are canceling the currently running hunt job
      if (HuntAPIs.#runningHuntJob && HuntAPIs.#runningHuntJob?.id === req.params.id) {
        HuntAPIs.#runningHuntJob = undefined;
        HuntAPIs.processHuntJobs();
      }
      return res.json({ success: true, text: 'Canceled hunt successfully', i18n: 'api.hunts.canceled' });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/hunt/%s/cancel`, ArkimeUtil.sanitizeStr(req.params.id), util.inspect(err, false, 50));
      return res.serverError(500, 'Error canceling hunt', 'api.hunts.errorCanceling');
    }
  }

  // --------------------------------------------------------------------------
  /**
   * PUT - /api/hunt/:id/pause
   *
   * Pause a hunt.
   * @name /hunt/:id/pause
   * @returns {boolean} success - Whether the pause hunt operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static pauseHunt (req, res) {
    HuntAPIs.#updateHuntStatus(req, res, 'paused', 'Paused hunt successfully', 'Error pausing hunt', 'api.hunts.pausedSuccessfully', 'api.hunts.errorPausing');
  }

  // --------------------------------------------------------------------------
  /**
   * PUT - /api/hunt/:id/play
   *
   * Play a hunt.
   * @name /hunt/:id/play
   * @returns {boolean} success - Whether the play hunt operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static playHunt (req, res) {
    HuntAPIs.#updateHuntStatus(req, res, 'queued', 'Queued hunt successfully', 'Error starting hunt', 'api.hunts.queuedSuccessfully', 'api.hunts.errorStarting');
  }

  // --------------------------------------------------------------------------
  /**
   * PUT - /api/hunt/:id/removefromsessions
   *
   * Remove the hunt ID and name from matched sessions.
   * @name /hunt/:id/removefromsessions
   * @returns {boolean} success - Whether the operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async removeFromSessions (req, res) {
    try {
      const hunt = await Db.getHunt(req.params.id);

      if (!hunt.matchedSessions) {
        return res.serverError(202, 'Nothing to do: this hunt has not matched any sessions.', 'api.hunts.nothingToRemove');
      }

      const fakeReq = {
        user: req.user,
        query: {
          from: 0,
          size: hunt.matchedSessions, // only fetch number of sessions that matched the hunt
          _source: ['_id', 'node', 'huntId', 'huntName']
        }
      };

      fakeReq.query.expression = `huntId == ${req.params.id}`;

      BuildQuery.build(fakeReq, (err, query, indices) => {
        if (err) {
          return res.serverError(500, 'Unable to build sessions query to fetch sessions that matched this hunt.', 'api.hunts.unableToBuildQuery');
        }

        query.query.bool.filter[0] = {
          range: {
            lastPacket: {
              gte: hunt.query.startTime * 1000,
              lt: hunt.query.stopTime * 1000
            }
          }
        };

        Db.searchSessions(indices, query, {}, async (err, result) => {
          if (err) {
            return res.serverError(500, 'Unable to fetch sessions that matched this hunt.', 'api.hunts.unableToFetchSessions');
          }

          // iterate through sessions and remove hunt stuff from each one
          for (const hit of result.hits.hits) {
            await Db.removeHuntFromSession(hit._index, hit._id, req.params.id, hunt.name);
          }

          await Db.updateHunt(req.params.id, { removed: true });

          return res.send({ success: true, text: 'Successfully removed the hunt name and ID from the matched sessions.', i18n: 'api.hunts.removedFromSessions' });
        });
      });
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/hunt/%s/removefromsessions`, ArkimeUtil.sanitizeStr(req.params.id), util.inspect(err, false, 50));
      return res.serverError(500, 'Unable to remove hunt name and ID from the matched sessions.', 'api.hunts.unableToRemoveFromSessions');
    }
  }

  // --------------------------------------------------------------------------
  /**
   * PUT - /api/hunt/:id
   *
   * Update a hunt - can only update description & roles
   * @name /hunt/:id
   * @param {Hunt} hunt - The new hunt data
   * @returns {boolean} success - Whether the operation was successful.
   * @returns {string} text - The success/error message to (optionally) display to the user.
   */
  static async updateHunt (req, res) {
    try {
      const hunt = await Db.getHunt(req.params.id, req.query.cluster);

      // update properties
      if (ArkimeUtil.isString(req.body.description)) {
        hunt.description = req.body.description;
      }

      if (ArkimeUtil.isStringArray(req.body.roles)) {
        hunt.roles = req.body.roles;
      }

      const fields = { description: hunt.description, roles: hunt.roles };

      if (req.body.detection !== undefined) {
        const detection = await DetectionAPIs.raiseSettings(req, res, hunt.detection);
        if (detection === false) { return; }
        if (detection) { fields.detection = detection; }
      }

      if (hunt.live && req.body.interval !== undefined) {
        const interval = Number(req.body.interval);
        const min = liveConfig().minInterval;
        if (!Number.isInteger(interval) || interval < min || interval > 1440) {
          return res.serverError(403, `A recurring hunt's interval must be ${min} to 1440 minutes`, 'api.hunts.liveBadInterval', { min });
        }
        fields.interval = interval;
      }

      try {
        await Db.updateHunt(req.params.id, fields, req.query.cluster);
        res.json({
          success: true,
          text: 'Updated Hunt Successfully!',
          i18n: 'api.hunts.updated'
        });
      } catch (err) {
        console.log(`ERROR - ${req.method} /api/hunt/%s (setHunt)`, ArkimeUtil.sanitizeStr(req.params.id), util.inspect(err, false, 50));
        return res.serverError(500, 'Unable to update hunt', 'api.hunts.errorUpdating');
      }
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/hunt/%s (updateHunt)`, ArkimeUtil.sanitizeStr(req.params.id), util.inspect(err, false, 50));
      return res.serverError(500, 'Unable to update hunt', 'api.hunts.errorUpdating');
    }
  }

  // --------------------------------------------------------------------------
  /**
   * POST - /api/hunt/:id/users
   *
   * Add user(s) to a hunt.
   * @name /hunt/:id/users
   * @param {string} users - Comma separated list of user ids to add to the hunt.
   * @returns {boolean} success - Whether the add users operation was successful.
   * @returns {array} users - The list of users that were added to the hunt.
   * @returns {array} invalidUsers - The list of users that could not be added to the hunt because they were invalid or nonexistent.
   */
  static async addUsers (req, res) {
    if (!ArkimeUtil.isString(req.body.users)) {
      return res.serverError(403, 'You must provide users in a comma separated string', 'api.hunts.usersMustBeCommaSeparated');
    }

    try {
      const hunt = await Db.getHunt(req.params.id, req.query.cluster);

      const reqUsers = ArkimeUtil.commaOrNewlineStringToArray(req.body.users);

      try {
        const users = await User.validateUserIds(reqUsers);
        if (!users.validUsers.length) {
          return res.serverError(404, 'Unable to validate user IDs provided', 'api.hunts.unableToValidateUsers');
        }

        if (!hunt.users) {
          hunt.users = users.validUsers;
        } else {
          hunt.users = hunt.users.concat(users.validUsers);
        }

        // dedupe the array of users
        hunt.users = [...new Set(hunt.users)];

        try {
          await Db.updateHunt(req.params.id, { users: hunt.users });
          res.send({
            success: true,
            users: hunt.users,
            invalidUsers: users.invalidUsers
          });
        } catch (err) {
          console.log(`ERROR - ${req.method} /api/hunt/%s/users (updateHunt)`, ArkimeUtil.sanitizeStr(req.params.id), util.inspect(err, false, 50));
          return res.serverError(500, 'Unable to add user(s)', 'api.hunts.unableToAddUsers');
        }
      } catch (err) {
        console.log(`ERROR - ${req.method} /api/hunt/%s/users (validateUserIds)`, ArkimeUtil.sanitizeStr(req.params.id), util.inspect(err, false, 50));
        return res.serverError(500, 'Unable to validate user IDs provided', 'api.hunts.unableToValidateUsers');
      }
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/hunt/%s/users (getHunt)`, ArkimeUtil.sanitizeStr(req.params.id), util.inspect(err, false, 50));
      return res.serverError(500, 'Unable to add user(s)', 'api.hunts.unableToAddUsers');
    }
  }

  // --------------------------------------------------------------------------
  /**
   * DELETE - /api/hunt/:id/user/:user
   *
   * Remove user(s) from a hunt.
   * @name /hunt/:id/user/:user
   * @returns {boolean} success - Whether the remove users operation was successful.
   * @returns {array} users - The list of users who have access to the hunt.
   * @returns {array} invalidUsers - The list of users that could not be removed from the hunt because they were invalid or nonexistent.
   */
  static async removeUsers (req, res) {
    try {
      const hunt = await Db.getHunt(req.params.id);

      if (!hunt.users || !hunt.users.length) {
        return res.serverError(404, 'There are no users that have access to view this hunt', 'api.hunts.noUsersWithAccess');
      }

      if (!hunt.users.includes(req.params.user)) {
        return res.serverError(404, 'That user does not have access to this hunt', 'api.hunts.userNoAccess');
      }

      hunt.users = hunt.users.filter(userId => userId !== req.params.user);

      try {
        await Db.updateHunt(req.params.id, { users: hunt.users });
        res.json({ success: true, users: hunt.users });
      } catch (err) {
        console.log(`ERROR - ${req.method} /api/hunt/%s/user/%s (updateHunt)`, ArkimeUtil.sanitizeStr(req.params.id), ArkimeUtil.sanitizeStr(req.params.user), util.inspect(err, false, 50));
        return res.serverError(500, 'Unable to remove user', 'api.hunts.unableToRemoveUser');
      }
    } catch (err) {
      console.log(`ERROR - ${req.method} /api/hunt/%s/user/%s (getHunt)`, ArkimeUtil.sanitizeStr(req.params.id), ArkimeUtil.sanitizeStr(req.params.user), util.inspect(err, false, 50));
      return res.serverError(500, 'Unable to remove user', 'api.hunts.unableToRemoveUser');
    }
  }

  // --------------------------------------------------------------------------
  /**
   * @ignore
   * GET - /api/hunt/:nodeName/:huntId/remote/:sessionId
   *
   * Searches a session on a remote node.
   * @name /hunt/:nodeName/:huntId/remote/:sessionId
   * @returns {boolean} matched - Whether searching the session packets resulted in a match with the search text.
   * @returns {string} error - If an error occurred, describes the error.
   */
  static async remoteHunt (req, res) {
    const huntId = req.params.huntId;
    const sessionId = req.params.sessionId;

    if (Config.debug > 1) {
      console.log('HUNT - incoming', huntId, sessionId);
    }

    // fetch hunt and session
    Promise.all([
      Db.getHunt(huntId),
      Db.getSession(sessionId, { _source: false, fields: ['node'] })
    ]).then(([hunt, session]) => {
      if (!hunt || session.error) {
        console.log('HUNT - remoteHunt error', hunt ? session.error : 'hunt not found');
        if (!res.headersSent) { res.send({ matched: false }); }
        return;
      }

      session = session.fields;

      const options = HuntAPIs.#buildHuntOptions(huntId, hunt);

      HuntAPIs.#sessionHunt(sessionId, options, async (err, matched) => {
        try {
          if (Config.debug > 1) {
            console.log('HUNT - result', huntId, sessionId, err, matched);
          }
          if (err) {
            if (!res.headersSent) { res.send({ matched: false, error: String(err?.message ?? err) }); }
            return;
          }

          if (matched) {
            await HuntAPIs.#updateSessionWithHunt(session, sessionId, hunt, huntId);
          }

          if (!res.headersSent) { res.send({ matched }); }
        } catch (cbErr) {
          console.log(`ERROR - remoteHunt callback %s/%s`, ArkimeUtil.sanitizeStr(huntId), ArkimeUtil.sanitizeStr(sessionId), util.inspect(cbErr, false, 50));
          if (!res.headersSent) { res.send({ matched: false, error: cbErr.message || 'callback error' }); }
        }
      });
    }).catch((err) => {
      console.log(`ERROR - ${req.method} /api/hunt/%s/%s/remote/%s`, ArkimeUtil.sanitizeStr(req.params.nodeName), ArkimeUtil.sanitizeStr(req.params.huntId), ArkimeUtil.sanitizeStr(req.params.sessionId), util.inspect(err, false, 50));
      if (!res.headersSent) { res.send({ matched: false, error: String(err?.message ?? err) }); }
    });
  }
}

module.exports = HuntAPIs;
