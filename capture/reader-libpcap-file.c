/******************************************************************************/
/* reader-libpcap-file.c  -- Reader using libpcap to a file
 *
 * Copyright 2012-2017 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#define _FILE_OFFSET_BITS 64
#include "arkime.h"
#include <errno.h>
#include <sys/stat.h>
#include "pcap.h"
#include "arkimeconfig.h"
#include <pwd.h>
#include <grp.h>
#include <sys/stat.h>


extern ArkimeConfig_t        config;

LOCAL  pcap_t               *pcap;
LOCAL  FILE                 *offlineFile = 0;

LOCAL  ArkimeStringHead_t    monitorQ;

LOCAL  char                  offlinePcapFilename[PATH_MAX + 1];
LOCAL  struct stat           offlineStat;      // file found by a directory walk or monitor, else zeroed
LOCAL  int                   pktsToRead;

LOCAL void reader_libpcapfile_opened();

LOCAL ArkimePacketBatch_t   batch;
LOCAL uint8_t               readerPos;

extern ArkimeFileInfo_t  fileInfo[256];
extern ArkimeFieldOps_t     readerFieldOps[256];

LOCAL  int                  offlineDispatchAfter;

extern ArkimeFilenameOps_t  readerFilenameOps[256];
extern int                  readerFilenameOpsNum;


#ifdef HAVE_SYS_INOTIFY_H
#include <sys/inotify.h>
LOCAL int         monitorFd;
LOCAL GHashTable *wdHashTable;

LOCAL void reader_libpcapfile_monitor_dir(char *dirname);

LOCAL void reader_libpcapfile_monitor_do(struct inotify_event *event)
{
    const gchar *dirname = g_hash_table_lookup(wdHashTable, (void *)(long)event->wd);
    if (!dirname)
        return;
    gchar *fullfilename = g_build_filename(dirname, event->name, NULL);

    if (config.pcapRecursive &&
        (event->mask & IN_CREATE) &&
        arkime_readers_is_dir(fullfilename, config.pcapFollowLinks)) {

        reader_libpcapfile_monitor_dir(fullfilename);
        g_free(fullfilename);
        return;
    }

    if ((event->mask & IN_CLOSE_WRITE) == 0) {
        g_free(fullfilename);
        return;
    }

    if (!g_regex_match(config.offlineRegex, fullfilename, 0, NULL)) {
        g_free(fullfilename);
        return;
    }

    ArkimeString_t *string = ARKIME_TYPE_ALLOC0(ArkimeString_t);
    string->str = fullfilename;

    if (config.debug)
        LOG("Monitor enqueuing %s", string->str);
    DLL_PUSH_TAIL(s_, &monitorQ, string);
    return;
}
/******************************************************************************/
LOCAL gboolean reader_libpcapfile_monitor_read()
{
    char buf[20 * (sizeof(struct inotify_event) + NAME_MAX + 1)] __attribute__((aligned(8)));

    int rc = read(monitorFd, buf, sizeof(buf));
    if (rc == 0)
        return TRUE;
    if (rc == -1)
        LOGEXIT("ERROR - Monitor read failed - %s", strerror(errno));
    if (rc < (int)sizeof(buf))
        buf[rc] = 0;

    for (char *p = buf; p < buf + rc;) {
        struct inotify_event *event = (struct inotify_event *) p;
        reader_libpcapfile_monitor_do(event);
        p += sizeof(struct inotify_event) + event->len;
    }
    return TRUE;
}
/******************************************************************************/
LOCAL void reader_libpcapfile_monitor_dir(char *dirname)
{
    if (config.debug)
        LOG("Monitoring %s", dirname);

    int rc = inotify_add_watch(monitorFd, dirname, IN_CLOSE_WRITE | IN_CREATE | (config.pcapFollowLinks ? 0 : IN_DONT_FOLLOW));
    if (rc == -1) {
        LOG("WARNING - Couldn't watch %s %s", dirname, strerror(errno));
        return;
    } else {
        g_hash_table_insert(wdHashTable, (void *)(long)rc, g_strdup(dirname));
    }

    if (!config.pcapRecursive)
        return;

    GError   *error = NULL;
    GDir     *dir = g_dir_open(dirname, 0, &error);

    if (error)
        LOGEXIT("ERROR - Couldn't open pcap directory %s: Receive Error: %s", dirname, arkime_gerror_message(error));

    while (1) {
        const gchar *filename = g_dir_read_name(dir);

        // No more files, stop processing this directory
        if (!filename) {
            break;
        }

        // Skip hidden files/directories
        if (filename[0] == '.')
            continue;

        gchar *fullfilename = g_build_filename(dirname, filename, NULL);

        if (arkime_readers_is_dir(fullfilename, config.pcapFollowLinks)) {
            reader_libpcapfile_monitor_dir(fullfilename);
        }
        g_free(fullfilename);
    }
    g_dir_close(dir);
}
/******************************************************************************/
LOCAL void reader_libpcapfile_init_monitor()
{
    monitorFd = inotify_init1(IN_NONBLOCK);

    if (monitorFd < 0)
        LOGEXIT("ERROR - Couldn't init inotify %s", strerror(errno));

    wdHashTable = g_hash_table_new(g_direct_hash, g_direct_equal);
    arkime_watch_fd(monitorFd, ARKIME_GIO_READ_COND, reader_libpcapfile_monitor_read, NULL);

    for (int dir = 0; config.pcapReadDirs[dir] && config.pcapReadDirs[dir][0]; dir++) {
        reader_libpcapfile_monitor_dir(config.pcapReadDirs[dir]);
    }
}
#else
LOCAL void reader_libpcapfile_init_monitor()
{
    if (config.commandSocket || config.commandList)
        LOG("ERROR - Monitoring not supported on this OS");
    else
        LOGEXIT("ERROR - Monitoring not supported on this OS");
}
#endif
/******************************************************************************/
LOCAL int reader_libpcapfile_process(char *filename, gboolean inDir)
{
    char         errbuf[1024];
    int          fd = -1;

    memset(&offlineStat, 0, sizeof(offlineStat));

    if (strcmp(filename, "-") == 0) {
        goto process;
    }

    if (!realpath(filename, offlinePcapFilename)) {
        LOG("ERROR - pcap open failed - Couldn't realpath file: '%s' with %s (%d)", filename, strerror(errno), errno);
        return 1;
    }

    if (config.pcapSkip && arkime_db_file_exists(offlinePcapFilename, NULL)) {
        if (config.debug)
            LOG("Skipping %s", filename);
        return 1;
    }

    if (config.pcapReprocess && !arkime_db_file_exists(offlinePcapFilename, NULL)) {
        LOG("Can't reprocess %s", filename);
        return 1;
    }

    // A file found in a directory must be that entry itself, not what a link points to
    if (inDir && !config.pcapFollowLinks) {
        fd = arkime_readers_open_nofollow(filename, &offlineStat);
        if (fd < 0) {
            memset(&offlineStat, 0, sizeof(offlineStat));
            return 1;
        }
    }

    // check to see if viewer might have access issues to non-copied pcap file
    if (config.copyPcap == 0) {
        arkime_check_file_permissions(filename);
    }

process:
    errbuf[0] = 0;
    LOG("Processing %s", filename);
    pktsToRead = config.pktsToRead;
    if (fd >= 0) {
        FILE *fp = fdopen(fd, "r");
        if (!fp) {
            LOG("Couldn't process '%s' error '%s'", filename, strerror(errno));
            close(fd);
            return 1;
        }
        pcap = pcap_fopen_offline(fp, errbuf);
        if (!pcap)
            fclose(fp);
    } else {
        pcap = pcap_open_offline(filename, errbuf);
    }

    if (!pcap) {
        LOG("Couldn't process '%s' error '%s'", filename, errbuf);
        return 1;
    }

    reader_libpcapfile_opened();
    return 0;
}
/******************************************************************************/
LOCAL int reader_libpcapfile_next()
{
    gchar       *fullfilename;

    pcap = 0;

    // don't open any more files once quitting
    if (config.quitting)
        return 0;

    if (config.pcapReadFiles) {
        static int pcapFilePos = 0;

        fullfilename = config.pcapReadFiles[pcapFilePos];

        if (!fullfilename) {
            goto filesDone;
        }
        pcapFilePos++;

        if (reader_libpcapfile_process(fullfilename, FALSE)) {
            return reader_libpcapfile_next();
        }

        return 1;
    }

filesDone:
    if (config.pcapFileLists) {
        static int pcapFileListsPos;
        static FILE *file;
        char line[PATH_MAX];

        if (!file && !config.pcapFileLists[pcapFileListsPos]) {
            goto fileListsDone;
        }

        if (!file) {
            if (strcmp(config.pcapFileLists[pcapFileListsPos], "-") == 0)
                file = stdin;
            else
                file = fopen(config.pcapFileLists[pcapFileListsPos], "r");
            pcapFileListsPos++;
            if (!file) {
                LOG("ERROR - Couldn't open %s", config.pcapFileLists[pcapFileListsPos - 1]);
                return reader_libpcapfile_next();
            }
        }

        if (feof(file)) {
            if (file != stdin)
                fclose(file);
            file = NULL;
            return reader_libpcapfile_next();
        }

        if (!fgets(line, sizeof(line), file)) {
            if (file != stdin)
                fclose(file);
            file = NULL;
            return reader_libpcapfile_next();
        }

        int lineLen = strlen(line);
        if (lineLen > 0 && line[lineLen - 1] == '\n') {
            line[lineLen - 1] = 0;
        }

        g_strstrip(line);
        if (!line[0] || line[0] == '#')
            return reader_libpcapfile_next();

        if (reader_libpcapfile_process(line, FALSE)) {
            return reader_libpcapfile_next();
        }

        return 1;
    }


fileListsDone:
    if (config.pcapReadDirs) {
        static int   pcapDirPos = 0;
        static GDir *pcapGDir[21];
        static char *pcapBase[21];
        static int   pcapGDirLevel = -1;
        GError      *error = 0;

        if (pcapGDirLevel == -2) {
            goto dirsDone;
        }

        if (pcapGDirLevel == -1) {
            pcapGDirLevel = 0;
            pcapBase[0] = config.pcapReadDirs[pcapDirPos];
            if (!pcapBase[0]) {
                pcapGDirLevel = -2;
                goto dirsDone;
            }
        }

        if (!pcapGDir[pcapGDirLevel]) {
            pcapGDir[pcapGDirLevel] = g_dir_open(pcapBase[pcapGDirLevel], 0, &error);
            if (error) {
                LOGEXIT("ERROR - Couldn't open pcap directory: Receive Error: %s", arkime_gerror_message(error));
            }
        }
        while (1) {
            const gchar *filename = g_dir_read_name(pcapGDir[pcapGDirLevel]);

            // No more files, stop processing this directory
            if (!filename) {
                break;
            }

            // Skip hidden files/directories
            if (filename[0] == '.')
                continue;

            fullfilename = g_build_filename(pcapBase[pcapGDirLevel], filename, NULL);

            // If recursive option and a directory then process all the files in that dir
            if (config.pcapRecursive && arkime_readers_is_dir(fullfilename, config.pcapFollowLinks)) {
                if (pcapGDirLevel >= 20) {
                    g_free(fullfilename);
                    continue;
                }
                pcapBase[pcapGDirLevel + 1] = fullfilename;
                pcapGDirLevel++;
                return reader_libpcapfile_next();
            }

            if (!g_regex_match(config.offlineRegex, filename, 0, NULL)) {
                g_free(fullfilename);
                continue;
            }

            if (reader_libpcapfile_process(fullfilename, TRUE)) {
                g_free(fullfilename);
                continue;
            }

            g_free(fullfilename);
            return 1;
        }
        g_dir_close(pcapGDir[pcapGDirLevel]);
        pcapGDir[pcapGDirLevel] = 0;

        if (pcapGDirLevel > 0) {
            g_free(pcapBase[pcapGDirLevel]);
            pcapBase[pcapGDirLevel] = 0;
            pcapGDirLevel--;
            return reader_libpcapfile_next();
        } else {
            pcapDirPos++;
            pcapGDirLevel = -1;
            return reader_libpcapfile_next();
        }

    }

dirsDone:
    while (DLL_COUNT(s_, &monitorQ) > 0) {
        ArkimeString_t *string;
        DLL_POP_HEAD(s_, &monitorQ, string);
        fullfilename = string->str;
        ARKIME_TYPE_FREE(ArkimeString_t, string);

        if (reader_libpcapfile_process(fullfilename, TRUE)) {
            g_free(fullfilename);
            continue;
        }

        g_free(fullfilename);
        return 1;
    }
    return 0;
}
/******************************************************************************/
LOCAL gboolean reader_libpcapfile_monitor_gfunc(gpointer UNUSED(user_data))
{
    if (config.quitting)
        return G_SOURCE_REMOVE;

    if (DLL_COUNT(s_, &monitorQ) == 0)
        return G_SOURCE_CONTINUE;

    if (reader_libpcapfile_next()) {
        return G_SOURCE_REMOVE;
    }

    return G_SOURCE_CONTINUE;
}
/******************************************************************************/
LOCAL int reader_libpcapfile_stats(ArkimeReaderStats_t *stats)
{
    struct pcap_stat ps;
    if (!pcap) {
        stats->dropped = 0;
        stats->total = 0;
        return 1;
    }

    int rc = pcap_stats(pcap, &ps);
    if (rc)
        return rc;
    stats->dropped = ps.ps_drop;
    stats->total = ps.ps_recv;
    return 0;
}
/******************************************************************************/
LOCAL void reader_libpcapfile_pcap_cb(u_char *UNUSED(user), const struct pcap_pkthdr *h, const u_char *bytes)
{
    if (unlikely(h->caplen != h->len) && !config.readTruncatedPackets && !config.ignoreErrors) {
        LOGEXIT("ERROR - Arkime requires full packet captures caplen: %d pktlen: %d. "
                "If using tcpdump use the \"-s0\" option, or set readTruncatedPackets in ini file",
                h->caplen, h->len);
    }

    if (unlikely(h->caplen > ARKIME_PACKET_MAX_LEN)) {
        return;
    }

    ArkimePacket_t *packet = arkime_packet_alloc();

    fileInfo[readerPos].lastPackets++;
    fileInfo[readerPos].lastPacketTime = h->ts;

    packet->pktlen        = h->caplen;
    packet->pkt           = (u_char *)bytes;
    /* libpcap casts to int32_t which sign extends, undo that */
    packet->ts.tv_sec     = (uint32_t)h->ts.tv_sec;
    packet->ts.tv_usec    = h->ts.tv_usec;
    packet->readerFilePos = ftell(offlineFile) - 16 - h->caplen;
    packet->readerPos     = readerPos;

    fileInfo[readerPos].lastBytes += packet->pktlen + 16;

    arkime_packet_batch(&batch, packet);
}
/******************************************************************************/
LOCAL gboolean reader_libpcapfile_read()
{
    // stop reading once quitting, the rest of this file is skipped and it isn't deleted
    // since it wasn't fully processed. This also keeps packets from reaching reader
    // callbacks after the reader exit hook has run.
    if (config.quitting) {
        const char *name = offlinePcapFilename[0] ? offlinePcapFilename : "-";
        // Before the file's end is queued, so the packets flushed are still part of it
        const int flushed = arkime_packet_frags_flush(FALSE);
        if (!config.dryRun && !config.copyPcap && (fileInfo[readerPos].lastPackets > 0 || flushed > 0)) {
            // The files record is created when the first packet is written, so once packets
            // have been read it exists and --skip would skip this file next time
            LOG("Quitting, skipping rest of %s - it is recorded as processed, use --reprocess to read it again", name);
            arkime_packet_batch_end_of_file(readerPos);
        } else {
            LOG("Quitting, skipping rest of %s", name);
        }
        pcap_close(pcap);
        pcap = 0;
        return G_SOURCE_REMOVE;
    }

    // pause reading if too many waiting disk operations
    if (arkime_writer_queue_length() > 10) {
        if (config.debug)
            LOG("Waiting to process more packets, write q: %u", arkime_writer_queue_length());
        return G_SOURCE_CONTINUE;
    }

    // pause reading if too many waiting db operations
    if (arkime_db_queue_length() > 30 || arkime_db_queue_length_best() > 0) {
        if (config.debug)
            LOG("Waiting to process more packets, db q: %d best q: %d", arkime_db_queue_length(), arkime_db_queue_length_best());
        return G_SOURCE_CONTINUE;
    }

    // pause reading if too many packets are waiting to be processed
    if (arkime_packet_outstanding() > (int)(config.maxPacketsInQueue - offlineDispatchAfter)) {
        if (config.debug)
            LOG("Waiting to process more packets, packet q: %d allow %d, try increasing maxPacketsInQueue (%u)", arkime_packet_outstanding(), (int)(config.maxPacketsInQueue - offlineDispatchAfter), config.maxPacketsInQueue);
        return G_SOURCE_CONTINUE;
    }

    int r;
    if (pktsToRead > 0) {
        r = pcap_dispatch(pcap, MIN(pktsToRead, offlineDispatchAfter), reader_libpcapfile_pcap_cb, NULL);

        if (r > 0)
            pktsToRead -= r;

        if (pktsToRead == 0)
            r = 0;
    } else {
        r = pcap_dispatch(pcap, offlineDispatchAfter, reader_libpcapfile_pcap_cb, NULL);
    }
    arkime_packet_batch_flush(&batch);

    // Some kind of failure, move to the next file or quit
    if (r <= 0) {
        arkime_packet_frags_flush(FALSE);
        if (config.pcapDelete && r == 0) {
            arkime_readers_delete(offlinePcapFilename, &offlineStat);
        } else if (r < 0) {
            LOG("Failed pcap_dispatch on file %s: '%s'", offlinePcapFilename, pcap_geterr(pcap));
            if (config.pcapDelete && config.ignoreErrors) {
                LOG("Force deleting %s", offlinePcapFilename);
                arkime_readers_delete(offlinePcapFilename, &offlineStat);
            }
        }
        if (!config.dryRun && !config.copyPcap) {
            arkime_packet_batch_end_of_file(readerPos);
        }
        pcap_close(pcap);
        if (reader_libpcapfile_next()) {
            return G_SOURCE_REMOVE;
        }

        if (config.pcapMonitor)
            g_timeout_add(25, reader_libpcapfile_monitor_gfunc, 0);
        else {
            arkime_quit();
        }
        return G_SOURCE_REMOVE;
    }

    return G_SOURCE_CONTINUE;
}
/******************************************************************************/
LOCAL void reader_libpcapfile_opened()
{
    int arkime_db_can_quit();

    if (config.flushBetween) {
        arkime_session_flush();
        g_main_context_iteration(NULL, FALSE);
        int rc[4];

        // Pause until all packets and commands are done
        while ((rc[0] = arkime_session_cmd_outstanding()) + (rc[1] = arkime_session_close_outstanding()) + (rc[2] = arkime_packet_outstanding()) + (rc[3] = arkime_session_monitoring()) > 0) {
            if (config.debug) {
                LOG("Waiting next file %d %d %d %d", rc[0], rc[1], rc[2], rc[3]);
            }
            usleep(5000);
            g_main_context_iteration(NULL, FALSE);
        }
    }

    offlineFile = pcap_file(pcap);

    if (config.bpf && pcap_datalink(pcap) != DLT_NFLOG) {
        struct bpf_program   bpf;

        if (pcap_compile(pcap, &bpf, config.bpf, 1, PCAP_NETMASK_UNKNOWN) == -1) {
            LOGEXIT("ERROR - Couldn't compile bpf filter: '%s' with %s", config.bpf, pcap_geterr(pcap));
        }

        if (pcap_setfilter(pcap, &bpf) == -1) {
            LOGEXIT("ERROR - Couldn't set bpf filter: '%s' with %s", config.bpf, pcap_geterr(pcap));
        }
        pcap_freecode(&bpf);
    }

    readerPos++;
    // We've wrapped around all 256 reader items, clear the previous file information
    if (fileInfo[readerPos].filename) {
        g_free(fileInfo[readerPos].filename);
        g_free(fileInfo[readerPos].extra);
        memset(&fileInfo[readerPos], 0, sizeof(ArkimeFileInfo_t));
    }
    fileInfo[readerPos].filename = g_strdup(offlinePcapFilename);
    arkime_packet_set_interface(readerPos, 0, pcap_datalink(pcap), pcap_snapshot(pcap));

    struct stat st;
    if (stat(offlinePcapFilename, &st) == 0)
        fileInfo[readerPos].size = st.st_size;

    int fd = pcap_fileno(pcap);
    if (fd == -1) {
        g_timeout_add(25, reader_libpcapfile_read, NULL);
    } else {
        arkime_watch_fd(fd, ARKIME_GIO_READ_COND, reader_libpcapfile_read, NULL);
    }

    if (readerFilenameOpsNum > 0) {

        // Free any previously allocated
        if (readerFieldOps[readerPos].size > 0)
            arkime_field_ops_free(&readerFieldOps[readerPos]);

        arkime_field_ops_init(&readerFieldOps[readerPos], readerFilenameOpsNum, ARKIME_FIELD_OPS_FLAGS_COPY);

        // Go thru all the filename ops looking for matches and then expand the value string
        for (int i = 0; i < readerFilenameOpsNum; i++) {
            GMatchInfo *match_info = 0;
            g_regex_match(readerFilenameOps[i].regex, offlinePcapFilename, 0, &match_info);
            if (g_match_info_matches(match_info)) {
                GError *error = 0;
                char *expand = g_match_info_expand_references(match_info, readerFilenameOps[i].expand, &error);
                if (error) {
                    LOG("Error expanding '%s' with '%s' - %s", offlinePcapFilename, readerFilenameOps[i].expand, arkime_gerror_message(error));
                    g_error_free(error);
                }
                if (expand) {
                    arkime_field_ops_add(&readerFieldOps[readerPos], readerFilenameOps[i].field, expand, -1);
                    g_free(expand);
                }
            }
            g_match_info_free(match_info);
        }
    }

    fileInfo[readerPos].lastBytes = 24;
}

/******************************************************************************/
LOCAL void reader_libpcapfile_start()
{
    int initFunc = arkime_get_named_func("arkime_reader_thread_init");
    arkime_call_named_func(initFunc, 0, NULL);

    reader_libpcapfile_next();
    if (!pcap) {
        if (config.pcapMonitor) {
            g_timeout_add(25, reader_libpcapfile_monitor_gfunc, 0);
        } else {
            arkime_quit();
        }
    }
}
/******************************************************************************/
LOCAL void reader_libpcapfile_stop()
{
    int exitFunc = arkime_get_named_func("arkime_reader_thread_exit");
    arkime_call_named_func(exitFunc, 0, NULL);
}
/******************************************************************************/
void reader_libpcapfile_init(const char *UNUSED(name))
{
    offlineDispatchAfter        = arkime_config_int(NULL, "offlineDispatchAfter", 2500, 1, 0x7fff);

    if (offlineDispatchAfter > (int)(config.maxPacketsInQueue + 1000)) {
        CONFIGEXIT("offlineDispatchAfter (%d) must be less than maxPacketsInQueue (%u) + 1000", offlineDispatchAfter, config.maxPacketsInQueue);
    }

    arkime_reader_start         = reader_libpcapfile_start;
    arkime_reader_stop          = reader_libpcapfile_stop;
    arkime_reader_stats         = reader_libpcapfile_stats;

    // Walk from real paths, so a link below them shows up when a file is opened
    for (int i = 0; !config.pcapFollowLinks && config.pcapReadDirs && config.pcapReadDirs[i]; i++) {
        char real[PATH_MAX + 1];
        if (config.pcapReadDirs[i][0] && realpath(config.pcapReadDirs[i], real)) {
            g_free(config.pcapReadDirs[i]);
            config.pcapReadDirs[i] = g_strdup(real);
        }
    }

    if (config.pcapMonitor)
        reader_libpcapfile_init_monitor();

    DLL_INIT(s_, &monitorQ);
    arkime_packet_batch_init(&batch);
}
