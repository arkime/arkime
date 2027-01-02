/******************************************************************************/
/* reader-scheme.c
 *
 * Copyright 2023 All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "arkime.h"
#include "pcap.h"


LOCAL struct bpf_program     bpf;
LOCAL pcap_t                *deadPcap;

extern ArkimeConfig_t        config;

typedef struct {
    char              *name;
    ArkimeReaderExit   exit;
    ArkimeSchemeLoad   load;
} ArkimeScheme_t;

typedef struct ArkimeSchemeLater {
    struct ArkimeSchemeLater *next;
    char                     *uri;
    ArkimeSchemeFlags         flags;
    ArkimeSchemeAction_t     *actions;
} ArkimeSchemeLater_t;

LOCAL ArkimeSchemeLater_t *laterHead;
LOCAL ArkimeSchemeLater_t *laterTail;
ARKIME_COND_DEFINE(laterLock);
ARKIME_LOCK_DEFINE(laterLock);
LOCAL char *currentProcessingUri;
LOCAL GThread *schemeThread;
LOCAL int      schemeThreadRunning;

LOCAL  ArkimeStringHashStd_t  schemesHash;
LOCAL  ArkimeScheme_t        *fileScheme;

LOCAL uint64_t packets;
LOCAL uint64_t dropped;

enum ArkimeSchemeMode {
    ARKIME_SCHEME_FILEHEADER,

    ARKIME_SCHEME_PACKET_HEADER,
    ARKIME_SCHEME_PACKET,
    ARKIME_SCHEME_PACKET_SKIP,

    ARKIME_SCHEME_NG_HEADER,
    ARKIME_SCHEME_NG_INTERFACE,
    ARKIME_SCHEME_NG_PACKET_HEADER,
    ARKIME_SCHEME_NG_PACKET,
    ARKIME_SCHEME_NG_SKIP,
    ARKIME_SCHEME_NG_SPB_HEADER
};

LOCAL int                    offlineDispatchAfter;

extern ArkimeFileInfo_t   fileInfo[256];
extern ARKIME_LOCK_EXTERN(fileInfoLock);

extern ArkimeFieldOps_t     readerFieldOps[256];
ArkimeSchemeAction_t       *schemeActions[256];
extern ArkimeFilenameOps_t  readerFilenameOps[256];
extern int                  readerFilenameOpsNum;

#define SWAP32(x) ((((x)&0xff000000) >> 24) | (((x)&0x00ff0000) >> 8) | (((x)&0x0000ff00) << 8) | (((x)&0x000000ff) << 24))
#define SWAP16(x) ((((x)&0xff00) >> 8) | (((x)&0x00ff) << 8))


LOCAL struct {
    int                    needSwap;
    int                    isNanosecond;
    int                    isPcapNG;
    int                    fileHeaderLen;
    uint64_t               startPos;
    uint64_t               nextStartPos;
    uint8_t                readerPos;
    enum ArkimeSchemeMode  state;
    ArkimePacket_t        *packet;
    uint32_t               pktlen;
    uint8_t                tmpBuffer[0xffff];
    int                    tmpBufferLen;
    int32_t                blockSize;
    int                    haveInterface;
    uint64_t               tsresol[ARKIME_MAX_INTERFACES_PER_FILE];
    int                    gotHeader; // current load claimed readerPos
    int                    quitStopped; // process stopped the current load because of quitting
    int                    sections;  // slots the current load claimed, pcapng has one per section
    int                    endedPos;  // last earlier section slot that batched and was ended, or -1
} readerState;

LOCAL void reader_scheme_pause();
LOCAL gboolean arkime_reader_scheme_enqueue(const char *uri, ArkimeSchemeFlags flags, ArkimeSchemeAction_t *actions);

/******************************************************************************/
void arkime_reader_scheme_actions_ref(ArkimeSchemeAction_t *actions)
{
    if (!actions)
        return;

    // actions are shared between the main thread (monitor watches, enqueue) and the scheme thread
    ARKIME_THREAD_INCR(actions->refs);
}
/******************************************************************************/
void arkime_reader_scheme_actions_deref(ArkimeSchemeAction_t *actions)
{
    if (!actions)
        return;

    if (ARKIME_THREAD_DECRNEW(actions->refs))
        return;

    arkime_field_ops_free(&actions->ops);
    if (actions->notifyClientRef)
        arkime_command_client_decref(actions->notifyClientRef);
    ARKIME_TYPE_FREE(ArkimeSchemeAction_t, actions);
}
/******************************************************************************/
LOCAL ArkimeScheme_t *uri2scheme(const char *uri)
{
    ArkimeString_t *str;

    const char *colonslashslash = strstr(uri, "://");
    if (colonslashslash) {
        char scheme[30];
        if (colonslashslash - uri > 29) {
            LOGEXIT("ERROR - Scheme too long for %s", uri);
        }
        memcpy(scheme, uri, colonslashslash - uri);
        scheme[colonslashslash - uri] = 0;
        HASH_FIND(s_, schemesHash, scheme, str);
    } else {
        return fileScheme;
    }
    return str ? str->uw : NULL;
}
/******************************************************************************/
/******************************************************************************/
/* Tracks recursion depth of load_thread on the scheme thread. depth==1 means
 * the outermost call (i.e. add-file/add-dir top level). Nested calls happen
 * when reading a directory: outer load_thread(DIRHINT) -> readerScheme->load
 * -> arkime_reader_scheme_load(file) -> inner load_thread(no DIRHINT). */
LOCAL int loadThreadDepth;
LOCAL gboolean lastLoadBatched; // Did the most recent load_thread call hand any packets to the packet threads
/* Actually call the scheme load function. This is guaranteed to be on the scheme thread */
LOCAL void arkime_reader_scheme_load_thread(const char *uri, ArkimeSchemeFlags flags, ArkimeSchemeAction_t *actions)
{
    loadThreadDepth++;
    lastLoadBatched = FALSE;

    // Don't start any new files once quitting, this also covers files from s3 listings and sqs.
    // Still tell a --notify client so it gets an explicit error instead of just EOF.
    if (config.quitting) {
        if (!(flags & ARKIME_SCHEME_FLAG_DIRHINT) && actions && actions->notifyClientRef)
            arkime_command_notify_file_error(actions->notifyClientRef, uri);
        goto cleanup;
    }

    reader_scheme_pause();

    LOG("Processing %s", uri);
    ArkimeScheme_t *readerScheme = uri2scheme(uri);
    if (!readerScheme) {
        LOG("ERROR - Unknown scheme for %s", uri);
        if (actions && actions->notifyClientRef)
            arkime_command_notify_file_error(actions->notifyClientRef, uri);
        goto cleanup;
    }

    readerState.startPos = 0;
    readerState.state = ARKIME_SCHEME_FILEHEADER;
    readerState.tmpBufferLen = 0;
    readerState.fileHeaderLen = 24;
    readerState.isPcapNG = 0;
    readerState.haveInterface = -1;
    readerState.gotHeader = 0;
    readerState.quitStopped = 0;
    readerState.sections = 0;
    readerState.endedPos = -1;
    if (readerState.packet) {
        arkime_packet_free(readerState.packet);
        readerState.packet = 0;
    }

    int rcl = readerScheme->load(uri, flags, actions);
    // Before the file's end is queued, so the packets flushed are still part of it, and the
    // file did queue packets even if those are all it had
    if (arkime_packet_frags_flush(FALSE) > 0 && readerState.gotHeader)
        fileInfo[readerState.readerPos].didBatch = 1;
    const gboolean lastDidBatch = readerState.gotHeader && fileInfo[readerState.readerPos].didBatch;
    lastLoadBatched = lastDidBatch || readerState.endedPos >= 0;

    // Totals over every section's slot, for --notify
    uint64_t loadBytes = 0, loadPackets = 0;
    for (int i = 0; readerState.gotHeader && i < MIN(readerState.sections, 256); i++) {
        loadBytes += fileInfo[(uint8_t)(readerState.readerPos - i)].lastBytes;
        loadPackets += fileInfo[(uint8_t)(readerState.readerPos - i)].lastPackets;
    }

    // Stopped mid file because of quitting. Like libpcap-file the packets read so far are kept,
    // the loaders don't delete the file, and a --notify client gets an error. Cleared here so a
    // nested load (directory, sqs) doesn't make its parent look stopped too.
    if (readerState.quitStopped) {
        readerState.quitStopped = 0;
        if (lastLoadBatched && !config.dryRun && !config.copyPcap) {
            // The files record already exists so --skip would skip this file next time
            LOG("Quitting, skipping rest of %s - it is recorded as processed, use --reprocess to read it again", uri);
        } else {
            LOG("Quitting, skipping rest of %s", uri);
        }
        rcl = 1;
    }

    // The rest of the file couldn't be read, the packets before that are kept and the slot must
    // drain before it can be reused
    if (rcl != 0 && lastDidBatch)
        arkime_packet_batch_end_of_file(readerState.readerPos);

    gboolean notifyHandedOff = FALSE;
    // An empty or header-less file never claims a slot, readerPos is still the previous file's
    if (rcl == 0 && lastDidBatch) {
        // Stash an async file-done notification on the fileInfo slot. The
        // packet thread will fire file-done + decref when the last packet of
        // this file has been processed.
        if (!(flags & ARKIME_SCHEME_FLAG_DIRHINT) && actions && actions->notifyClientRef) {
            arkime_command_client_incref(actions->notifyClientRef);
            fileInfo[readerState.readerPos].notifyClientRef = actions->notifyClientRef;
            fileInfo[readerState.readerPos].notifyFilename = g_strdup(uri);
            fileInfo[readerState.readerPos].notifyBytes = loadBytes;
            fileInfo[readerState.readerPos].notifyPackets = loadPackets;
            notifyHandedOff = TRUE;
        }
        arkime_packet_batch_end_of_file(readerState.readerPos);
    }

    if (config.flushBetween) {
        arkime_session_flush();
        int rc[4];

        // Pause until all packets and commands are done
        while ((rc[0] = arkime_session_cmd_outstanding()) + (rc[1] = arkime_session_close_outstanding()) + (rc[2] = arkime_packet_outstanding()) + (rc[3] = arkime_session_monitoring()) > 0) {
            if (config.debug) {
                LOG("Waiting before next %d %d %d %d", rc[0], rc[1], rc[2], rc[3]);
            }
            usleep(5000);
        }
    }

    // Synchronous notification path: load failed or no packets batched. The
    // packet thread won't fire FILE_DONE so we notify inline. We don't touch
    // actions->notifyClientRef — for add-dir it's shared across files.
    if (!(flags & ARKIME_SCHEME_FLAG_DIRHINT) && actions && actions->notifyClientRef && !notifyHandedOff) {
        if (rcl != 0) {
            arkime_command_notify_file_error(actions->notifyClientRef, uri);
        } else {
            // Only earlier pcapng sections had packets, wait until they are processed
            ARKIME_LOCK(fileInfoLock);
            while (readerState.endedPos >= 0 && fileInfo[readerState.endedPos].finishWaiting > 0 && !config.quitting) {
                ARKIME_UNLOCK(fileInfoLock);
                usleep(5000);
                ARKIME_LOCK(fileInfoLock);
            }
            ARKIME_UNLOCK(fileInfoLock);
            arkime_command_notify_file_done(actions->notifyClientRef, uri, loadBytes, loadPackets);
        }
    }

cleanup:
    // Outermost load_thread call (depth==1 going to 0): release the client ref
    // that was attached to actions when --notify was specified. Per-file
    // notifications already incref'd their own copy onto fileInfo, so it's
    // safe to drop the actions-held ref here. Done at outermost depth so that
    // recursive directory iteration can continue using actions->notifyClientRef.
    if (loadThreadDepth == 1 && actions && actions->notifyClientRef) {
        arkime_command_client_decref(actions->notifyClientRef);
        actions->notifyClientRef = NULL;
    }
    loadThreadDepth--;
}
/******************************************************************************/
// Whether the most recent load handed packets to the packet threads, so a caller like sqs can
// tell a load that was stopped mid object (recorded as processed) from one that never started
gboolean arkime_reader_scheme_last_load_batched()
{
    return lastLoadBatched;
}
/******************************************************************************/
void arkime_reader_scheme_load(const char *uri, ArkimeSchemeFlags flags, ArkimeSchemeAction_t *actions)
{
    static int depth;
    // if on the scheme thread and stack isn't too deep just process right away
    if (g_thread_self() == schemeThread && depth < 20) {
        depth++;
        // A nested load (directory, sqs) claims its own slot, don't let the parent see it as its own
        int gotHeader = readerState.gotHeader;
        arkime_reader_scheme_load_thread(uri, flags, actions);
        readerState.gotHeader = gotHeader;
        depth--;
        return;
    }

    arkime_reader_scheme_enqueue(uri, flags, actions);
}
/******************************************************************************/
LOCAL gboolean arkime_reader_scheme_enqueue(const char *uri, ArkimeSchemeFlags flags, ArkimeSchemeAction_t *actions)
{
    ArkimeSchemeLater_t *item = ARKIME_TYPE_ALLOC(ArkimeSchemeLater_t);
    item->next = 0;
    item->uri = g_strdup(uri);
    item->flags = flags;
    item->actions = actions;
    arkime_reader_scheme_actions_ref(actions);
    ARKIME_LOCK(laterLock);
    // Once quitting the scheme thread has drained the queue and won't look at it again,
    // checked under the lock so nothing can slip in between the drain and the quit
    if (config.quitting) {
        ARKIME_UNLOCK(laterLock);
        // Only the scheme thread may read actions->notifyClientRef, it drops and frees that
        // client ref at the end of the outer load. Monitor events get here on the main thread
        // with actions shared with that load, and cmd_add reports its own reject.
        if (g_thread_self() == schemeThread && !(flags & ARKIME_SCHEME_FLAG_DIRHINT) && actions && actions->notifyClientRef)
            arkime_command_notify_file_error(actions->notifyClientRef, uri);
        g_free(item->uri);
        arkime_reader_scheme_actions_deref(actions);
        ARKIME_TYPE_FREE(ArkimeSchemeLater_t, item);
        return FALSE;
    }
    if (laterHead) {
        laterTail->next = item;
        laterTail = item;
    } else {
        laterHead = laterTail = item;
    }
    ARKIME_COND_SIGNAL(laterLock);
    ARKIME_UNLOCK(laterLock);
    return TRUE;
}
/******************************************************************************/
LOCAL int reader_scheme_header_common(const char *uri, int dlt, int snaplen, const char *extraInfo, ArkimeSchemeAction_t *actions)
{
    uint8_t nextPos = readerState.readerPos + 1;

    // readerPos is uint8_t (wraps at 256). Before reusing a slot, wait until
    // the prior file occupying it has been fully drained: packet threads
    // have processed FILE_DONE (finishWaiting==0) AND the FILE_DONE handler
    // has released the lock. Hold fileInfoLock across the wait + cleanup
    // so we can't race with the FILE_DONE handler in arkime_packet_thread,
    // which also touches notifyClientRef/notifyFilename under this lock and
    // does a slow arkime_db_update_file before the decref.
    ARKIME_LOCK(fileInfoLock);
    while (fileInfo[nextPos].finishWaiting > 0) {
        // Once quitting don't wait, but don't claim a slot that is still draining either since
        // its pending FILE_DONEs would decrement the new file's count. Treat the load as quit
        // stopped, the same as arkime_reader_scheme_process does.
        if (config.quitting) {
            ARKIME_UNLOCK(fileInfoLock);
            readerState.quitStopped = 1;
            return 1;
        }
        ARKIME_UNLOCK(fileInfoLock);
        LOG_RATE(5, "Waiting for reader slot %u to drain, finishWaiting=%u",
                 nextPos, fileInfo[nextPos].finishWaiting);
        usleep(5000);
        ARKIME_LOCK(fileInfoLock);
    }

    readerState.readerPos = nextPos;
    readerState.gotHeader = 1;
    readerState.sections++;
    // We've wrapped around all 256 reader items, clear the previous file information
    if (fileInfo[readerState.readerPos].filename) {
        g_free(fileInfo[readerState.readerPos].filename);
        g_free(fileInfo[readerState.readerPos].extra);
        if (fileInfo[readerState.readerPos].notifyFilename) {
            g_free(fileInfo[readerState.readerPos].notifyFilename);
        }
        if (fileInfo[readerState.readerPos].notifyClientRef) {
            arkime_command_client_decref(fileInfo[readerState.readerPos].notifyClientRef);
        }
        memset(&fileInfo[readerState.readerPos], 0, sizeof(ArkimeFileInfo_t));
    }
    ARKIME_UNLOCK(fileInfoLock);
    fileInfo[readerState.readerPos].filename = g_strdup(uri);

    ArkimeScheme_t *readerScheme = uri2scheme(uri);
    fileInfo[readerState.readerPos].scheme = readerScheme->name;
    fileInfo[readerState.readerPos].extra = g_strdup(extraInfo);

    if (schemeActions[readerState.readerPos])
        arkime_reader_scheme_actions_deref(schemeActions[readerState.readerPos]);

    schemeActions[readerState.readerPos] = actions;
    arkime_reader_scheme_actions_ref(actions);

    if (readerFilenameOpsNum > 0) {
        // Free any previously allocated
        if (readerFieldOps[readerState.readerPos].size > 0)
            arkime_field_ops_free(&readerFieldOps[readerState.readerPos]);

        arkime_field_ops_init(&readerFieldOps[readerState.readerPos], readerFilenameOpsNum, ARKIME_FIELD_OPS_FLAGS_COPY);

        // Go through all the filename ops looking for matches and then expand the value string
        for (int i = 0; i < readerFilenameOpsNum; i++) {
            GMatchInfo *match_info = 0;
            g_regex_match(readerFilenameOps[i].regex, uri, 0, &match_info);
            if (g_match_info_matches(match_info)) {
                GError *error = 0;
                char *expand = g_match_info_expand_references(match_info, readerFilenameOps[i].expand, &error);
                if (error) {
                    LOG("Error expanding '%s' with '%s' - %s", uri, readerFilenameOps[i].expand, arkime_gerror_message(error));
                    g_error_free(error);
                }
                if (expand) {
                    arkime_field_ops_add(&readerFieldOps[readerState.readerPos], readerFilenameOps[i].field, expand, -1);
                    g_free(expand);
                }
            }
            g_match_info_free(match_info);
        }
    }

    arkime_packet_set_interface(readerState.readerPos, 0, dlt, snaplen);

    if (config.bpf && dlt != DLT_NFLOG) {
        if (deadPcap) {
            pcap_freecode(&bpf);
            pcap_close(deadPcap);
        }
        deadPcap = pcap_open_dead(dlt, fileInfo[readerState.readerPos].interfaces[0].snaplen);
        if (pcap_compile(deadPcap, &bpf, config.bpf, 1, PCAP_NETMASK_UNKNOWN) == -1) {
            CONFIGEXIT("Couldn't compile bpf filter: '%s' with %s", config.bpf, pcap_geterr(deadPcap));
        }
    }

    return 0;
}
/******************************************************************************/
LOCAL int reader_scheme_header(const char *uri, const uint8_t *header, const char *extraInfo, ArkimeSchemeAction_t *actions)
{
    const ArkimePcapFileHdr_t *h = (const ArkimePcapFileHdr_t *)header;
    if (h->magic != 0xa1b2c3d4 && h->magic != 0xd4c3b2a1 &&
        h->magic != 0xa1b23c4d && h->magic != 0x4d3cb2a1) {

        if (arkime_readers_skip_bad_file(uri)) {
#ifndef SFUZZLOCH
            LOG("ERROR - Unknown magic %x in %s", h->magic, uri);
#endif
            return 1;
        } else {
            LOGEXIT("ERROR - Unknown magic %x in %s", h->magic, uri);
        }
    }

    readerState.needSwap = (h->magic == 0xd4c3b2a1 || h->magic == 0x4d3cb2a1);
    readerState.isNanosecond = (h->magic == 0xa1b23c4d || h->magic == 0x4d3cb2a1);

    uint32_t snaplen;
    uint32_t dlt;
    if (readerState.needSwap) {
        snaplen = SWAP32(h->snaplen);
        dlt = SWAP32(h->dlt);
    } else {
        snaplen = h->snaplen;
        dlt = h->dlt;
    }

    return reader_scheme_header_common(uri, dlt, snaplen, extraInfo, actions);
}
/******************************************************************************/
LOCAL void *reader_scheme_thread(void *UNUSED(arg))
{
    int initFunc = arkime_get_named_func("arkime_reader_thread_init");
    arkime_call_named_func(initFunc, 0, NULL);

    ArkimeSchemeFlags flags = ARKIME_SCHEME_FLAG_NONE;
    if (config.pcapMonitor) {
        flags |= ARKIME_SCHEME_FLAG_MONITOR;
    }
    if (config.pcapRecursive) {
        flags |= ARKIME_SCHEME_FLAG_RECURSIVE;
    }
    if (config.pcapSkip) {
        flags |= ARKIME_SCHEME_FLAG_SKIP;
    }
    if (config.pcapDelete) {
        flags |= ARKIME_SCHEME_FLAG_DELETE;
    }
    if (config.pcapSorted) {
        flags |= ARKIME_SCHEME_FLAG_SORTED;
    }
    if (config.pcapFollowLinks) {
        flags |= ARKIME_SCHEME_FLAG_FOLLOWLINKS;
    }

    // Load files
    for (int i = 0; config.pcapReadFiles && config.pcapReadFiles[i]; i++) {
        arkime_reader_scheme_load_thread(config.pcapReadFiles[i], flags, NULL);
    }

    // Load list of files
    for (int i = 0; !config.quitting && config.pcapFileLists && config.pcapFileLists[i]; i++) {
        FILE *file;
        char line[PATH_MAX];

        if (strcmp(config.pcapFileLists[i], "-") == 0)
            file = stdin;
        else
            file = fopen(config.pcapFileLists[i], "r");
        if (!file) {
            LOG("ERROR - Couldn't open %s", config.pcapFileLists[i]);
            continue;
        }

        while (!config.quitting && !feof(file)) {
            if (!fgets(line, sizeof(line), file)) {
                if (file != stdin)
                    fclose(file);
                file = NULL;
                break;
            }

            int lineLen = strlen(line);
            if (lineLen > 0 && line[lineLen - 1] == '\n') {
                line[lineLen - 1] = 0;
            }

            g_strstrip(line);
            if (!line[0] || line[0] == '#')
                continue;
            arkime_reader_scheme_load_thread(line, flags, NULL);
        }
        if (file && file != stdin) {
            fclose(file);
        }
    }

    for (int i = 0; config.pcapReadDirs && config.pcapReadDirs[i]; i++) {
        arkime_reader_scheme_load_thread(config.pcapReadDirs[i], flags | ARKIME_SCHEME_FLAG_DIRHINT, NULL);
    }

    while (!config.quitting && (config.commandWait || config.pcapMonitor || laterHead)) {
        ARKIME_LOCK(laterLock);
        while (!laterHead) {
            struct timespec ts;
            clock_gettime(CLOCK_REALTIME_COARSE, &ts);
            ts.tv_sec++;
            ARKIME_COND_TIMEDWAIT(laterLock, ts);
            if (unlikely(config.quitting)) {
                ARKIME_UNLOCK(laterLock);
                goto quitting;
            }
        }
        ArkimeSchemeLater_t *item = laterHead;
        laterHead = laterHead->next;
        currentProcessingUri = item->uri;
        ARKIME_UNLOCK(laterLock);
        arkime_reader_scheme_load_thread(item->uri, item->flags, item->actions);
        ARKIME_LOCK(laterLock);
        currentProcessingUri = NULL;
        ARKIME_UNLOCK(laterLock);
        g_free(item->uri);
        arkime_reader_scheme_actions_deref(item->actions);
        ARKIME_TYPE_FREE(ArkimeSchemeLater_t, item);
    }

quitting:
    // Set quitting before draining so an enqueue that takes laterLock after the drain is rejected
    arkime_quit();

    // Queued files will never be processed, tell any --notify client instead of leaving it waiting for EOF.
    // Directories never produce their own notification, matching the load_thread paths.
    // Detach the queue under the lock but notify and free outside it.
    ARKIME_LOCK(laterLock);
    ArkimeSchemeLater_t *later = laterHead;
    laterHead = laterTail = NULL;
    ARKIME_UNLOCK(laterLock);
    while (later) {
        ArkimeSchemeLater_t *item = later;
        later = later->next;
        if (!(item->flags & ARKIME_SCHEME_FLAG_DIRHINT) && item->actions && item->actions->notifyClientRef)
            arkime_command_notify_file_error(item->actions->notifyClientRef, item->uri);
        g_free(item->uri);
        arkime_reader_scheme_actions_deref(item->actions);
        ARKIME_TYPE_FREE(ArkimeSchemeLater_t, item);
    }

    int exitFunc = arkime_get_named_func("arkime_reader_thread_exit");
    arkime_call_named_func(exitFunc, 0, NULL);
    ARKIME_THREAD_ATOMIC_STORE_RELAXED(schemeThreadRunning, 0);
    return NULL;
}

/******************************************************************************/
// Keep the main loop and packet threads alive until the scheme thread has stopped, a load
// stopped mid file still has packets and a FILE_DONE to hand to the packet threads.
// Don't wait forever though, a stuck thread would otherwise block the writer exit.
#define SCHEME_THREAD_WAIT_SECS 10
LOCAL int reader_scheme_outstanding()
{
    LOCAL int ticks; // arkime_quit_gfunc runs every 100ms

    if (!ARKIME_THREAD_ATOMIC_LOAD_RELAXED(schemeThreadRunning)) {
        return 0;
    }

    if (ticks < SCHEME_THREAD_WAIT_SECS * 10) {
        ticks++;
        return 1;
    }

    if (ticks == SCHEME_THREAD_WAIT_SECS * 10) {
        ticks++;
        LOG("WARNING - scheme reader thread still running after %d seconds, continuing shutdown without it", SCHEME_THREAD_WAIT_SECS);
    }
    return 0;
}
/******************************************************************************/
LOCAL void reader_scheme_start()
{
    // Set before the thread exists so the can quit never sees a gap
    ARKIME_THREAD_ATOMIC_STORE_RELAXED(schemeThreadRunning, 1);
    g_thread_unref((schemeThread = g_thread_new("arkime-scheme", &reader_scheme_thread, NULL)));
}

/******************************************************************************/
LOCAL int reader_scheme_stats(ArkimeReaderStats_t *stats)
{
    stats->dropped = dropped;
    stats->total = packets;
    return 0;
}
/******************************************************************************/
// Pause the reading thread if we are getting too far ahead of the processing
LOCAL void reader_scheme_pause()
{
    // If we are the main thread don't pause for write or ES queues since
    // we would block http calls
    gboolean isMainThread = arkime_is_main_thread();

    while (1) {
        // pause reading if too many waiting disk operations
        if (!isMainThread && arkime_writer_queue_length() > 10) {
            if (config.debug) {
                static uint8_t msgcnt;
                if (msgcnt++ % 10 == 0)
                    LOG("Waiting to process more packets, write q: %u", arkime_writer_queue_length());
            }
            while (arkime_writer_queue_length() > 10) {
                usleep(5000);
            }
            continue;
        }

        // pause reading if too many waiting ES operations
        if (!isMainThread && arkime_db_queue_length() > 30) {
            if (config.debug) {
                static uint8_t msgcnt;
                if (msgcnt++ % 10 == 0)
                    LOG("Waiting to process more packets, db q: %d", arkime_db_queue_length());
            }
            while (arkime_db_queue_length() > 30) {
                usleep(5000);
            }
            continue;
        }

        // pause reading if too many packets are waiting to be processed
        int m = config.maxPacketsInQueue - offlineDispatchAfter;
        if (arkime_packet_outstanding() > m) {
            while (arkime_packet_outstanding() > m) {
                usleep(5000);
            }
            continue;
        }
        break;
    }
}

/******************************************************************************/
typedef struct {
    uint32_t block_type;
    uint32_t block_total_length;
} ArkimePcapNGBlockHeader_t;

/**
 * Process a buffer of data, it can be called on any thread including main.
 * Returns 0 on success or 1 on error
 */
SUPPRESS_ALIGNMENT
LOCAL int arkime_reader_scheme_processNG(const char *uri, uint8_t *data, int len, const char *extraInfo, ArkimeSchemeAction_t *actions)
{
    ArkimePacketBatch_t   batch;
    arkime_packet_batch_init(&batch);
    int rc = 0;

    reader_scheme_pause();

    while (len > 0) {
        switch (readerState.state) {
        case ARKIME_SCHEME_FILEHEADER: {

            // Always copy header into tmpBuffer
            int need = readerState.fileHeaderLen - readerState.tmpBufferLen;
            if (len < need) {
                memcpy(readerState.tmpBuffer + readerState.tmpBufferLen, data, len);
                readerState.tmpBufferLen += len;
                goto processNG;
            }
            memcpy(readerState.tmpBuffer + readerState.tmpBufferLen, data, need);
            readerState.tmpBufferLen += need;
            data += need;
            len -= need;

            const ArkimePcapNGFileHdr_t *h = (ArkimePcapNGFileHdr_t *)readerState.tmpBuffer;

            if (h->byte_order_magic != 0x1A2B3C4D && h->byte_order_magic != 0x4D3C2B1A) {
                LOG("ERROR - Invalid pcapNG byte_order_magic 0x%08x in '%s'", h->byte_order_magic, uri);
                return 1;
            }

            readerState.needSwap = h->byte_order_magic != 0x1A2B3C4D;

            if (readerState.needSwap) {
                readerState.fileHeaderLen = SWAP32(h->block_total_length);
            } else {
                readerState.fileHeaderLen = h->block_total_length;
            }

            if ((size_t)readerState.fileHeaderLen > sizeof(readerState.tmpBuffer)) {
                LOG("ERROR - pcapNG block_total_length %d exceeds maximum %zu", readerState.fileHeaderLen, sizeof(readerState.tmpBuffer));
                return 1;
            }

            if (readerState.tmpBufferLen < readerState.fileHeaderLen) {
                continue;
            }

            readerState.nextStartPos = readerState.fileHeaderLen;
            readerState.tmpBufferLen = 0;
            readerState.state = ARKIME_SCHEME_NG_HEADER;
            continue;
        }
        case ARKIME_SCHEME_NG_HEADER: {
            readerState.startPos = readerState.nextStartPos;
            int need = 8 - readerState.tmpBufferLen;
            if (len < need) {
                memcpy(readerState.tmpBuffer + readerState.tmpBufferLen, data, len);
                readerState.tmpBufferLen += len;
                goto processNG;
            }

            memcpy(readerState.tmpBuffer + readerState.tmpBufferLen, data, need);
            data += need;
            len -= need;

            ArkimePcapNGBlockHeader_t *blockHeader = (ArkimePcapNGBlockHeader_t *)readerState.tmpBuffer;
            if (readerState.needSwap) {
                blockHeader->block_type = SWAP32(blockHeader->block_type);
                blockHeader->block_total_length = SWAP32(blockHeader->block_total_length);
            }

            readerState.tmpBufferLen = 0;

            if (unlikely(blockHeader->block_total_length < 12)) {
                LOG("ERROR - Invalid block_total_length %u in pcapNG file '%s'", blockHeader->block_total_length, uri);
                rc = 1;
                goto processNG;
            }

            // A single block larger than INT32_MAX is never legitimate; treat the
            // file as corrupt rather than skip it (block_total_length - 8 would
            // otherwise overflow the signed blockSize and corrupt the parser).
            if (unlikely(blockHeader->block_total_length > INT32_MAX)) {
                LOG("ERROR - block_total_length %u too large in pcapNG file '%s'", blockHeader->block_total_length, uri);
                rc = 1;
                goto processNG;
            }

            readerState.blockSize = blockHeader->block_total_length - 8;

            if ((size_t)readerState.blockSize > sizeof(readerState.tmpBuffer)) {
                LOG("WARNING - pcapNG block size %d exceeds maximum %zu, skipping block", readerState.blockSize, sizeof(readerState.tmpBuffer));
                readerState.nextStartPos = readerState.startPos + blockHeader->block_total_length;
                readerState.state = ARKIME_SCHEME_NG_SKIP;
                continue;
            }

            readerState.nextStartPos = readerState.startPos + blockHeader->block_total_length;
            if (blockHeader->block_type == 6) {
                if (readerState.blockSize < 24) {
                    LOG("ERROR - Invalid EPB block size %d in pcapNG file '%s'", readerState.blockSize, uri);
                    rc = 1;
                    goto processNG;
                }
                readerState.state = ARKIME_SCHEME_NG_PACKET_HEADER;
            } else if (blockHeader->block_type == 3) {
                readerState.state = ARKIME_SCHEME_NG_SPB_HEADER;
            } else if (blockHeader->block_type == 1) {
                if (readerState.blockSize < 8) {
                    LOG("ERROR - Invalid IDB block size %d in pcapNG file '%s'", readerState.blockSize, uri);
                    rc = 1;
                    goto processNG;
                }
                readerState.state = ARKIME_SCHEME_NG_INTERFACE;
            } else if (blockHeader->block_type == 0x0A0D0D0A) {
                // New Section Header Block - restart interface numbering. The
                // next IDB opens a fresh fileInfo slot via header_common.
                readerState.haveInterface = -1;
                readerState.state = ARKIME_SCHEME_NG_SKIP;
            } else {
                readerState.state = ARKIME_SCHEME_NG_SKIP;
            }
            continue;
        }
        case ARKIME_SCHEME_NG_INTERFACE: {
            int need = readerState.blockSize - readerState.tmpBufferLen;
            if (len < need) {
                memcpy(readerState.tmpBuffer + readerState.tmpBufferLen, data, len);
                readerState.tmpBufferLen += len;
                goto processNG;
            }

            memcpy(readerState.tmpBuffer + readerState.tmpBufferLen, data, need);
            data += need;
            len -= need;
            readerState.tmpBufferLen = readerState.blockSize;

            uint16_t linkType;
            uint32_t snaplen;
            memcpy(&linkType, readerState.tmpBuffer, sizeof(linkType));
            memcpy(&snaplen, readerState.tmpBuffer + 4, sizeof(snaplen));
            if (readerState.needSwap) {
                linkType = SWAP16(linkType);
                snaplen = SWAP32(snaplen);
            }

            // The interface index for this IDB within the current section. The
            // first IDB (index 0) opens the fileInfo slot via header_common, the
            // rest are registered as additional interfaces. EPB interface_id
            // selects between them.
            const int ifaceIndex = readerState.haveInterface + 1;

            uint64_t tsresol = 1000000; // default microsecond resolution
            uint8_t *options = readerState.tmpBuffer + 8;
            const uint8_t *optionsEnd = options + readerState.tmpBufferLen - 8 - 4; // exclude trailing block_total_length

            while (options + 4 <= optionsEnd) {
                uint16_t otype = 0, olen = 0;
                memcpy(&otype, options, 2);
                options += 2;

                memcpy(&olen, options, 2);
                options += 2;

                if (otype == 0 && olen == 0) {
                    break; // end of options
                }

                if (readerState.needSwap) {
                    otype = SWAP16(otype);
                    olen = SWAP16(olen);
                }

                if (options + olen > optionsEnd) {
                    break; // malformed options
                }

                if (otype == 9) {
                    if (olen < 1) {
                        options += olen;
                        options += (4 - (olen & 3)) & 3;
                        continue;
                    }
                    if (options[0] & 0x80) {
                        tsresol = 1ULL << MIN((options[0] & 0x7F), 63);
                    } else {
                        tsresol = 1;
                        const int exp = MIN(options[0], 19);
                        for (int i = 0; i < exp; i++)
                            tsresol *= 10;
                    }
                }

                options += olen;
                options += (4 - (olen & 3)) & 3; // align to 32 bits
            }

            if (ifaceIndex >= ARKIME_MAX_INTERFACES_PER_FILE) {
                LOG("WARNING - pcapNG file '%s' has more than %d interfaces, ignoring interface %d",
                    uri, ARKIME_MAX_INTERFACES_PER_FILE, ifaceIndex);
            } else if (ifaceIndex == 0) {
                // First interface of the section sets up the fileInfo slot
                const int newSection = readerState.gotHeader;
                const uint8_t prevPos = readerState.readerPos;
                if (reader_scheme_header_common(uri, arkime_packet_linktype_to_dlt(linkType), snaplen, extraInfo, actions)) {
                    // Keep the packets batched from an earlier section, and record that this slot got them
                    if (batch.count > 0) {
                        fileInfo[readerState.readerPos].didBatch = 1;
                        arkime_packet_batch_flush(&batch);
                    }
                    return 1;
                }
                // End the previous section's slot so it must drain before it can be reused
                if (newSection) {
                    if (batch.count > 0) {
                        fileInfo[prevPos].didBatch = 1;
                        arkime_packet_batch_flush(&batch);
                    }
                    if (fileInfo[prevPos].didBatch) {
                        arkime_packet_batch_end_of_file(prevPos);
                        readerState.endedPos = prevPos;
                    }
                }
                readerState.tsresol[0] = tsresol;
                fileInfo[readerState.readerPos].isPcapNG = 1;
            } else {
                // Additional interface within the same file/section
                arkime_packet_set_interface(readerState.readerPos, ifaceIndex, arkime_packet_linktype_to_dlt(linkType), snaplen);
                readerState.tsresol[ifaceIndex] = tsresol;
            }

            // Record this interface's IDB file offset so read-back can find it
            // without rescanning, and export can copy the IDB verbatim.
            if (ifaceIndex < ARKIME_MAX_INTERFACES_PER_FILE)
                fileInfo[readerState.readerPos].interfaces[ifaceIndex].blockOffset = readerState.startPos;

            readerState.haveInterface = ifaceIndex;
            readerState.state = ARKIME_SCHEME_NG_HEADER;
            readerState.tmpBufferLen = 0;
            continue;
        }
        case ARKIME_SCHEME_NG_SPB_HEADER: {
            // Simple Packet Block: 4 bytes original packet length, then packet data
            int need = 4 - readerState.tmpBufferLen;
            if (len < need) {
                memcpy(readerState.tmpBuffer + readerState.tmpBufferLen, data, len);
                readerState.tmpBufferLen += len;
                readerState.blockSize -= len;
                goto processNG;
            }

            memcpy(readerState.tmpBuffer + readerState.tmpBufferLen, data, need);
            data += need;
            len -= need;
            readerState.blockSize -= need;
            readerState.tmpBufferLen = 0; // header fully buffered, reset before any skip below

            // The block holds (blockSize - 4) bytes of 32-bit-padded packet data
            // (blockSize already had 8 subtracted, subtract the trailing block length).
            // Need at least the trailing length left; anything less is malformed.
            if (unlikely(readerState.blockSize < 4)) {
                readerState.state = ARKIME_SCHEME_NG_SKIP;
                continue;
            }

            uint32_t origLen;
            memcpy(&origLen, readerState.tmpBuffer, sizeof(origLen));
            if (readerState.needSwap) {
                origLen = SWAP32(origLen);
            }

            // Captured length is min(originalLength, paddedLength) so the trailing
            // 0-3 alignment padding bytes are not treated as captured packet data.
            const uint32_t paddedLen = readerState.blockSize - 4;
            readerState.pktlen = MIN(origLen, paddedLen);
            if (unlikely(readerState.pktlen > ARKIME_PACKET_MAX_LEN)) {
                readerState.state = ARKIME_SCHEME_NG_SKIP;
                continue;
            }

            readerState.packet = arkime_packet_alloc();
            readerState.packet->pktlen = readerState.pktlen;
            readerState.packet->readerFilePos = readerState.startPos;
            readerState.packet->readerPos = readerState.readerPos;

            // SPB has no timestamp
            readerState.packet->ts.tv_sec = 0;
            readerState.packet->ts.tv_usec = 0;

            readerState.state = ARKIME_SCHEME_NG_PACKET;
            continue;
        }
        case ARKIME_SCHEME_NG_PACKET_HEADER: {
            int need = 20 - readerState.tmpBufferLen;
            if (len < need) {
                memcpy(readerState.tmpBuffer + readerState.tmpBufferLen, data, len);
                readerState.tmpBufferLen += len;
                readerState.blockSize -= len;
                goto processNG;
            }

            memcpy(readerState.tmpBuffer + readerState.tmpBufferLen, data, need);
            data += need;
            len -= need;
            readerState.blockSize -= need;
            readerState.tmpBufferLen = 0; // header fully buffered, reset before any skip below

            memcpy(&readerState.pktlen, readerState.tmpBuffer + 12, sizeof(readerState.pktlen));
            if (readerState.needSwap) {
                readerState.pktlen = SWAP32(readerState.pktlen);
            }

            // caplen must fit in the remaining block (data + options + 4 byte trailing length);
            // it is an independent field in EPB so a bad value would underflow blockSize
            if (unlikely(readerState.pktlen > ARKIME_PACKET_MAX_LEN || readerState.pktlen > (uint32_t)(readerState.blockSize - 4))) {
                readerState.state = ARKIME_SCHEME_NG_SKIP;
                continue;
            }

            readerState.packet = arkime_packet_alloc();
            readerState.packet->pktlen = readerState.pktlen;
            readerState.packet->readerFilePos = readerState.startPos;
            readerState.packet->readerPos = readerState.readerPos;

            // EPB interface_id selects which interface (IDB) the packet was
            // captured on; it indexes fileInfo[readerPos].interfaces[].
            uint32_t interfaceId;
            memcpy(&interfaceId, readerState.tmpBuffer, 4);
            if (readerState.needSwap) {
                interfaceId = SWAP32(interfaceId);
            }
            if (interfaceId >= fileInfo[readerState.readerPos].numInterfaces) {
                // Reference to an interface we never saw an IDB for; skip.
                arkime_packet_free(readerState.packet);
                readerState.packet = 0;
                readerState.state = ARKIME_SCHEME_NG_SKIP;
                continue;
            }
            readerState.packet->interfaceIndex = interfaceId;

            uint32_t tsh, tsl;
            memcpy(&tsh, readerState.tmpBuffer + 4, 4);
            memcpy(&tsl, readerState.tmpBuffer + 8, 4);

            if (readerState.needSwap) {
                tsh = SWAP32(tsh);
                tsl = SWAP32(tsl);
            }

            uint64_t ts = ((uint64_t)tsh << 32) | tsl;

            uint64_t tsresol = readerState.tsresol[interfaceId];
            if (tsresol == 0)
                tsresol = 1000000;
            // Packet times are 32 bits of seconds everywhere else, like in a pcap file
            readerState.packet->ts.tv_sec = MIN(ts / tsresol, UINT32_MAX);
            readerState.packet->ts.tv_usec = (ts % tsresol) * 1000000 / tsresol;

            readerState.state = ARKIME_SCHEME_NG_PACKET;
            continue;
        }
        case ARKIME_SCHEME_NG_PACKET: {
            if (readerState.tmpBufferLen == 0) {
                if ((uint32_t)len < readerState.pktlen) {
                    memcpy(readerState.tmpBuffer, data, len);
                    readerState.tmpBufferLen = len;
                    readerState.blockSize -= len;
                    goto processNG;
                }
                readerState.packet->pkt = data;
                data += readerState.pktlen;
                len -= readerState.pktlen;
                readerState.blockSize -= readerState.pktlen;
            } else {
                int need = readerState.pktlen - readerState.tmpBufferLen;
                if (len < need) {
                    memcpy(readerState.tmpBuffer + readerState.tmpBufferLen, data, len);
                    readerState.tmpBufferLen += len;
                    readerState.blockSize -= len;
                    goto processNG;
                }
                memcpy(readerState.tmpBuffer + readerState.tmpBufferLen, data, need);
                readerState.packet->pkt = readerState.tmpBuffer;
                data += need;
                len -= need;
                readerState.blockSize -= need;
                readerState.tmpBufferLen = 0;
            }
            packets++;
            fileInfo[readerState.readerPos].lastPackets++;
            fileInfo[readerState.readerPos].lastPacketTime = readerState.packet->ts;
            if (deadPcap && !pcap_offline_filter(&bpf, &(struct pcap_pkthdr){.caplen = readerState.pktlen, .len = readerState.pktlen}, readerState.packet->pkt)) {
                arkime_packet_free(readerState.packet);
            } else {
                arkime_packet_batch(&batch, readerState.packet);
            }
            readerState.packet = 0;
            readerState.state = ARKIME_SCHEME_NG_SKIP; // skip options and 2nd block length
            continue;
        }
        case ARKIME_SCHEME_NG_SKIP: {
            if (len < readerState.blockSize) {
                readerState.blockSize -= len;
                goto processNG;
            } else {
                data += readerState.blockSize;
                len -= readerState.blockSize;
                readerState.state = ARKIME_SCHEME_NG_HEADER;
            }
            continue;
        }
        default:
            LOGEXIT("ERROR - Unknown readerState %d", readerState.state);
        } /* switch */
    } /* while */

processNG:
    // Record if any packets were batched
    if (batch.count > 0) {
        fileInfo[readerState.readerPos].didBatch = 1;
        arkime_packet_batch_flush(&batch);
    }
    return rc;
}
/******************************************************************************/
SUPPRESS_ALIGNMENT
int arkime_reader_scheme_process(const char *uri, uint8_t *data, int len, const char *extraInfo, ArkimeSchemeAction_t *actions)
{
    // Stop mid file once quitting, the file and http/s3 loaders all stop on a non zero return
    // and load_thread handles the partial file
    if (config.quitting) {
        readerState.quitStopped = 1;
        return 1;
    }

    // Counted here once, processNG is also called after a pcapng header is found below
    // HACK: If state is ARKIME_SCHEME_FILEHEADER we haven't actually incremented readerPos yet, so do here
    if (readerState.state == ARKIME_SCHEME_FILEHEADER) {
        fileInfo[(readerState.readerPos + 1) & 0xff].lastBytes += len;
    } else {
        fileInfo[readerState.readerPos].lastBytes += len;
    }

    if (readerState.isPcapNG) {
        return arkime_reader_scheme_processNG(uri, data, len, extraInfo, actions);
    }

    ArkimePacketBatch_t   batch;
    arkime_packet_batch_init(&batch);

    reader_scheme_pause();

    while (len > 0) {
        if (readerState.state == ARKIME_SCHEME_FILEHEADER) {
            const uint8_t *header;
            if (readerState.tmpBufferLen == 0) {
                if (len < readerState.fileHeaderLen) {
                    memcpy(readerState.tmpBuffer, data, len);
                    readerState.tmpBufferLen = len;
                    return 0;
                }
                header = data;

                if (memcmp(header, "\x0a\x0d\x0d\x0a", 4) == 0) {
                    readerState.isPcapNG = 1;
                    return arkime_reader_scheme_processNG(uri, data, len, extraInfo, actions);
                }

                data += readerState.fileHeaderLen;
                len -= readerState.fileHeaderLen;
            } else {
                int need = readerState.fileHeaderLen - readerState.tmpBufferLen;
                if (len < need) {
                    memcpy(readerState.tmpBuffer + readerState.tmpBufferLen, data, len);
                    readerState.tmpBufferLen += len;
                    return 0;
                }
                memcpy(readerState.tmpBuffer + readerState.tmpBufferLen, data, need);
                readerState.tmpBufferLen += need;
                header = readerState.tmpBuffer;

                data += need;
                len -= need;

                if (memcmp(header, "\x0a\x0d\x0d\x0a", 4) == 0) {
                    readerState.isPcapNG = 1;
                    // The SHB start is already buffered in tmpBuffer (it spanned a
                    // chunk boundary); tmpBufferLen is left intact so processNG picks
                    // up from the buffer instead of re-reading the advanced data.
                    return arkime_reader_scheme_processNG(uri, data, len, extraInfo, actions);
                }
                readerState.tmpBufferLen = 0;
            }
            if (reader_scheme_header(uri, header, extraInfo, actions)) {
                readerState.tmpBufferLen = 0;
                return 1;
            }
            readerState.startPos = readerState.fileHeaderLen;
            readerState.state = ARKIME_SCHEME_PACKET_HEADER;
            continue;
        }
        if (readerState.state == ARKIME_SCHEME_PACKET_HEADER) {
            uint8_t *pheader;
            if (readerState.tmpBufferLen == 0) {
                if (len < 16) {
                    memcpy(readerState.tmpBuffer, data, len);
                    readerState.tmpBufferLen = len;
                    goto process;
                }
                pheader = data;
                data += 16;
                len -= 16;
            } else {
                int need = 16 - readerState.tmpBufferLen;
                if (len < need) {
                    memcpy(readerState.tmpBuffer + readerState.tmpBufferLen, data, len);
                    readerState.tmpBufferLen += len;
                    goto process;
                }
                memcpy(readerState.tmpBuffer + readerState.tmpBufferLen, data, need);
                pheader = readerState.tmpBuffer;
                data += need;
                len -= need;
                readerState.tmpBufferLen = 0;
            }
            readerState.state = ARKIME_SCHEME_PACKET;
            readerState.packet = arkime_packet_alloc();
            struct arkime_pcap_sf_pkthdr *h = (struct arkime_pcap_sf_pkthdr *)pheader;
            if (unlikely(h->caplen != h->pktlen) && !config.readTruncatedPackets && !config.ignoreErrors) {
                LOGEXIT("ERROR - Arkime requires full packet captures caplen: %u pktlen: %u. "
                        "If using tcpdump use the \"-s0\" option, or set readTruncatedPackets in ini file",
                        readerState.needSwap ? SWAP32(h->caplen) : h->caplen,
                        readerState.needSwap ? SWAP32(h->pktlen) : h->pktlen);
            }
            if (readerState.needSwap) {
                readerState.pktlen = SWAP32(h->caplen);
                readerState.packet->ts.tv_sec = SWAP32(h->ts.tv_sec);
                readerState.packet->ts.tv_usec = SWAP32(h->ts.tv_usec);
            } else {
                readerState.pktlen = h->caplen;
                readerState.packet->ts.tv_sec = h->ts.tv_sec;
                readerState.packet->ts.tv_usec = h->ts.tv_usec;
            }

            if (readerState.isNanosecond)
                readerState.packet->ts.tv_usec = readerState.packet->ts.tv_usec / 1000;

            readerState.packet->readerFilePos = readerState.startPos;
            readerState.packet->readerPos = readerState.readerPos;
            readerState.startPos += readerState.pktlen + 16;

            if (unlikely(readerState.pktlen > ARKIME_PACKET_MAX_LEN)) {
                readerState.state = ARKIME_SCHEME_PACKET_SKIP;
            } else {
                readerState.packet->pktlen = readerState.pktlen;
            }
        }
        if (readerState.state == ARKIME_SCHEME_PACKET) {
            if (readerState.tmpBufferLen == 0) {
                if ((uint32_t)len < readerState.pktlen) {
                    memcpy(readerState.tmpBuffer, data, len);
                    readerState.tmpBufferLen = len;
                    goto process;
                }
                readerState.packet->pkt = data;
                data += readerState.pktlen;
                len -= readerState.pktlen;
            } else {
                int need = readerState.pktlen - readerState.tmpBufferLen;
                if (len < need) {
                    memcpy(readerState.tmpBuffer + readerState.tmpBufferLen, data, len);
                    readerState.tmpBufferLen += len;
                    goto process;
                }
                memcpy(readerState.tmpBuffer + readerState.tmpBufferLen, data, need);
                readerState.packet->pkt = readerState.tmpBuffer;
                data += need;
                len -= need;
                readerState.tmpBufferLen = 0;
            }
            packets++;
            fileInfo[readerState.readerPos].lastPackets++;
            fileInfo[readerState.readerPos].lastPacketTime = readerState.packet->ts;
            if (deadPcap && !pcap_offline_filter(&bpf, &(struct pcap_pkthdr){.caplen = readerState.pktlen, .len = readerState.pktlen}, readerState.packet->pkt)) {
                arkime_packet_free(readerState.packet);
            } else {
                arkime_packet_batch(&batch, readerState.packet);
            }
            readerState.packet = 0;
            readerState.state = ARKIME_SCHEME_PACKET_HEADER;
        }
        if (readerState.state == ARKIME_SCHEME_PACKET_SKIP) {
            if (readerState.packet) {
                arkime_packet_free(readerState.packet);
                readerState.packet = 0;
            }
            if ((uint32_t)len < readerState.pktlen) {
                data += len;
                readerState.pktlen -= len;
                goto process;
            } else {
                data += readerState.pktlen;
                len -= readerState.pktlen;
                readerState.pktlen = 0;
                readerState.state = ARKIME_SCHEME_PACKET_HEADER;
            }
        }
    }
process:
    // Record if any packets were batched
    if (batch.count > 0) {
        fileInfo[readerState.readerPos].didBatch = 1;
        arkime_packet_batch_flush(&batch);
    }
    return 0;
}
/******************************************************************************/
void arkime_reader_scheme_register(char *name, ArkimeSchemeLoad load, ArkimeSchemeExit exit)
{
    ArkimeScheme_t *readerScheme = ARKIME_TYPE_ALLOC0(ArkimeScheme_t);
    readerScheme->name = name;
    readerScheme->load = load;
    readerScheme->exit = exit;
    arkime_string_add(&schemesHash, name, readerScheme, TRUE);
    if (strcmp(name, "file") == 0) {
        fileScheme = readerScheme;
    }
}
/******************************************************************************/
LOCAL int arkime_scheme_cmd_add(int argc, char **argv, gpointer cc, ArkimeSchemeFlags flags)
{
    int opsNum = 0;
    char *ops[11];
    gboolean notify = FALSE;

    // Nothing queued now would be processed
    if (config.quitting) {
        arkime_command_respond(cc, "Quitting, not adding\n", -1);
        return 1;
    }

    if (config.pcapMonitor) {
        flags |= ARKIME_SCHEME_FLAG_MONITOR;
    }
    if (config.pcapRecursive) {
        flags |= ARKIME_SCHEME_FLAG_RECURSIVE;
    }
    if (config.pcapSkip) {
        flags |= ARKIME_SCHEME_FLAG_SKIP;
    }
    if (config.pcapDelete) {
        flags |= ARKIME_SCHEME_FLAG_DELETE;
    }
    if (config.pcapSorted) {
        flags |= ARKIME_SCHEME_FLAG_SORTED;
    }
    if (config.pcapFollowLinks) {
        flags |= ARKIME_SCHEME_FLAG_FOLLOWLINKS;
    }

    for (int i = 1; i < argc - 1; i++) {
        const char *cmp = argv[i];
        if (*cmp == '-' && cmp[1] == '-') {
            cmp++;
        }

        if (strcmp(cmp, "-monitor") == 0) {
            flags |= ARKIME_SCHEME_FLAG_MONITOR;
        } else if (strcmp(cmp, "-nomonitor") == 0) {
            flags &= (ArkimeSchemeFlags)(~ARKIME_SCHEME_FLAG_MONITOR);
        } else if (strcmp(cmp, "-recursive") == 0) {
            flags |= ARKIME_SCHEME_FLAG_RECURSIVE;
        } else if (strcmp(cmp, "-norecursive") == 0) {
            flags &= (ArkimeSchemeFlags)(~ARKIME_SCHEME_FLAG_RECURSIVE);
        } else if (strcmp(cmp, "-skip") == 0) {
            flags |= ARKIME_SCHEME_FLAG_SKIP;
        } else if (strcmp(cmp, "-noskip") == 0) {
            flags &= (ArkimeSchemeFlags)(~ARKIME_SCHEME_FLAG_SKIP);
        } else if (strcmp(cmp, "-delete") == 0) {
            flags |= ARKIME_SCHEME_FLAG_DELETE;
        } else if (strcmp(cmp, "-nodelete") == 0) {
            flags &= (ArkimeSchemeFlags)(~ARKIME_SCHEME_FLAG_DELETE);
        } else if (strcmp(cmp, "-sorted") == 0) {
            flags |= ARKIME_SCHEME_FLAG_SORTED;
        } else if (strcmp(cmp, "-nosorted") == 0) {
            flags &= (ArkimeSchemeFlags)(~ARKIME_SCHEME_FLAG_SORTED);
        } else if (strcmp(cmp, "-followlinks") == 0) {
            flags |= ARKIME_SCHEME_FLAG_FOLLOWLINKS;
        } else if (strcmp(cmp, "-nofollowlinks") == 0) {
            flags &= (ArkimeSchemeFlags)(~ARKIME_SCHEME_FLAG_FOLLOWLINKS);
        } else if (strcmp(cmp, "-notify") == 0) {
            notify = TRUE;
        } else if (strcmp(cmp, "-nonotify") == 0) {
            notify = FALSE;
        } else if (strcmp(cmp, "-op") == 0) {
            if (opsNum >= 10) {
                arkime_command_respond(cc, "Too many ops\n", -1);
                return 1;
            }
            if (i == argc - 2) {
                arkime_command_respond(cc, "Missing argument to -op\n", -1);
                return 1;
            }
            ops[opsNum++] = argv[++i];
        } else if (cmp[0] == '-') {
            char err[1000];
            snprintf(err, sizeof(err), "Unknown option %s\n", argv[i]);
            arkime_command_respond(cc, err, -1);
            return 1;
        }
    }

    if ((flags & ARKIME_SCHEME_FLAG_SORTED) && (flags & ARKIME_SCHEME_FLAG_MONITOR)) {
        arkime_command_respond(cc, "--sorted cannot be used with --monitor\n", -1);
        return 1;
    }

    ArkimeSchemeAction_t *actions = NULL;
    if (opsNum > 0 || notify) {
        actions = ARKIME_TYPE_ALLOC0(ArkimeSchemeAction_t);
    }

    if (opsNum > 0) {
        ops[opsNum] = 0;
        char *error = arkime_field_ops_parse(&actions->ops, ARKIME_FIELD_OPS_FLAGS_COPY, ops);
        if (error) {
            // ops_parse allocates the ops array and copies any ops parsed before the error
            arkime_field_ops_free(&actions->ops);
            ARKIME_TYPE_FREE(ArkimeSchemeAction_t, actions);
            arkime_command_respond(cc, error, -1);
            arkime_command_respond(cc, "\n", -1);
            g_free(error);
            return 1;
        }
    }

    // Attach async notification client ref if --notify was specified
    if (notify && cc) {
        arkime_command_client_incref(cc);
        actions->notifyClientRef = cc;
    }

    if (!arkime_reader_scheme_enqueue(argv[argc - 1], flags, actions)) {
        // Quitting started after the check above, cc is this live connection
        arkime_command_respond(cc, "Quitting, not adding\n", -1);
        return 1;
    }
    return 0;
}

/******************************************************************************/
LOCAL void arkime_scheme_cmd_add_file(int argc, char **argv, gpointer cc)
{
    if (argc < 2) {
        arkime_command_respond(cc, "Usage: add-file [<file options>] <file>\n", -1);
        return;
    }

    if (!arkime_scheme_cmd_add(argc, argv, cc, ARKIME_SCHEME_FLAG_NONE))
        arkime_command_respond(cc, "Added file\n", -1);
}
/******************************************************************************/
LOCAL void arkime_scheme_cmd_add_dir(int argc, char **argv, gpointer cc)
{
    if (argc < 2) {
        arkime_command_respond(cc, "Usage: add-dir [<dir options>] [<file options>] <dir>\n", -1);
        return;
    }

    if (!arkime_scheme_cmd_add(argc, argv, cc, ARKIME_SCHEME_FLAG_DIRHINT))
        arkime_command_respond(cc, "Added directory\n", -1);
}
/******************************************************************************/
LOCAL void arkime_scheme_file_status_append(GString *output, const char *uri)
{
    char *filename = arkime_escape_control(uri);
    g_string_append_printf(output, "file-status filename=%s\n", filename);
    g_free(filename);
}
/******************************************************************************/
LOCAL void arkime_scheme_file_status(int UNUSED(argc), char UNUSED(**argv), gpointer cc)
{
    GString *output = g_string_new(NULL);

    ARKIME_LOCK(laterLock);
    if (currentProcessingUri) {
        arkime_scheme_file_status_append(output, currentProcessingUri);
    }
    ArkimeSchemeLater_t *item = laterHead;
    while (item) {
        arkime_scheme_file_status_append(output, item->uri);
        item = item->next;
    }
    ARKIME_UNLOCK(laterLock);

    if (output->len > 0) {
        arkime_command_respond(cc, output->str, output->len);
    }
    arkime_command_respond(cc, "file-status done\n", -1);
    g_string_free(output, TRUE);
}
/******************************************************************************/
void arkime_reader_scheme_init()
{
    HASH_INIT(s_, schemesHash, arkime_string_hash, arkime_string_cmp);

    arkime_reader_start         = reader_scheme_start;
    arkime_reader_stats         = reader_scheme_stats;

    arkime_add_can_quit(reader_scheme_outstanding, "scheme reader thread");

    offlineDispatchAfter        = arkime_config_int(NULL, "offlineDispatchAfter", 2500, 1, 0x7fff);

    if (offlineDispatchAfter > (int)(config.maxPacketsInQueue + 1000)) {
        CONFIGEXIT("offlineDispatchAfter (%d) must be less than maxPacketsInQueue (%u) + 1000", offlineDispatchAfter, config.maxPacketsInQueue);
    }

    void arkime_reader_scheme_file_init();
    arkime_reader_scheme_file_init();

    void arkime_reader_scheme_http_init();
    arkime_reader_scheme_http_init();

    void arkime_reader_scheme_s3_init();
    arkime_reader_scheme_s3_init();

    void arkime_reader_scheme_sqs_init();
    arkime_reader_scheme_sqs_init();

    arkime_command_register("file-status", arkime_scheme_file_status, "Show outstanding file processing items");

    arkime_command_register_opts("add-file", arkime_scheme_cmd_add_file, "Add a file to process",
                                 "[--delete|--nodelete]", "Override command line delete files after processing",
                                 "[--followlinks|--nofollowlinks]", "Override command line follow symlinks when the file is a directory",
                                 "[--notify|--nonotify]", "Send async completion notification (file-done/file-error) on this connection",
                                 "[--op <field>=<value>]", "Can be multiple, override command line op option",
                                 "[--skip|--noskip]", "Override command line skip files already processed",
                                 "<file>", "File to process",
                                 NULL);
    arkime_command_register_opts("add-dir", arkime_scheme_cmd_add_dir, "Add a directory to process",
                                 "[--delete|--nodelete]", "Override command line delete files after processing",
                                 "[--followlinks|--nofollowlinks]", "Override command line follow symlinks found in the directory",
                                 "[--notify|--nonotify]", "Send async completion notification (file-done/file-error) for each file",
                                 "[--op <field>=<value>]", "Can be multiple, override command line op option",
                                 "[--skip|--noskip]", "Override command line skip files already processed",
                                 "[--monitor|--nomonitor]", "Override command line monitor the directory for new files option",
                                 "[--recursive|--norecursive]", "Override command line Recurse subdirectories option",
                                 "[--sorted|--nosorted]", "Override command line sort files alphabetically before processing (incompatible with --monitor)",
                                 "<dir>", "Directory to process",
                                 NULL);
}
